//! Files in pieces of 1 MB: which ones are here, giving them, and getting them from several PCs at
//! once.
//!
//! Only files that the host named are opened. What comes from another PC is a hash and the number of
//! a piece, never a path.

mod disk;
mod fetch;
mod give;
mod list;
mod pace;
mod plan;

pub use give::give;

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, MutexGuard};
use std::time::Duration;

use chain::Hash;
use iroh::EndpointId;
use serde_json::{Value, json};
use tokio::sync::Semaphore;
use tokio::task::{block_in_place, yield_now};
use tokio::time::{Instant, sleep};

use crate::net::{Net, id_of};
use crate::orders::{self, Check};
use crate::out::Out;
use fetch::{Fetch, Stage};
use give::Givings;
use list::{List, Lists, PIECE, count_of, length_of};
use pace::{Pcs, Upload};

/// Files that come at once. iroh allows 100 streams in a connection, and other questions need some.
const FILES: usize = 16;

/// Files that are read whole at once, to hash them.
const HASHING: usize = 2;

/// Bytes for each second out of the house, until the host says it.
const UPLOAD: u64 = 5_000_000;

/// How long another PC is kept waiting for what may be here in a moment.
const IN_A_MOMENT: Duration = Duration::from_secs(2);
const LOOK_EVERY: Duration = Duration::from_millis(50);

fn lock<T>(one: &Mutex<T>) -> MutexGuard<'_, T> {
    one.lock().unwrap_or_else(|broken| broken.into_inner())
}

#[derive(Clone, PartialEq)]
struct Offer {
    path: PathBuf,
    /// It is the `.part` of a download that became whole. The host moves it, and then offers it at
    /// its new place.
    is_part: bool,
}

pub struct Pieces {
    out: Out,
    check: Check,
    pcs: Arc<Pcs>,
    upload: Upload,
    givings: Givings,
    offers: Mutex<HashMap<Hash, Vec<Offer>>>,
    lists: Mutex<Lists>,
    /// Offers that are hashed now, because their list is not remembered.
    learning: Mutex<HashSet<Hash>>,
    fetches: Mutex<HashMap<Hash, Arc<Fetch>>>,
    files: Semaphore,
    hashing: Semaphore,
}

/// What is here of a file that another PC asks for.
enum Found {
    Whole(Arc<List>),
    Part(Arc<List>, Arc<Fetch>),
    NotYet,
    Nothing,
}

enum Read {
    Here(Vec<u8>),
    NotNow,
    Gone,
}

impl Pieces {
    pub fn new(out: Out, check: Check) -> Arc<Pieces> {
        Arc::new(Pieces {
            out,
            check,
            pcs: Pcs::new(),
            upload: Upload::new(UPLOAD),
            givings: Givings::new(),
            offers: Mutex::default(),
            lists: Mutex::default(),
            learning: Mutex::default(),
            fetches: Mutex::default(),
            files: Semaphore::new(FILES),
            hashing: Semaphore::new(HASHING),
        })
    }

    // What the host says.

    pub fn hash(self: &Arc<Pieces>, path: PathBuf) {
        let pieces = self.clone();
        tokio::spawn(async move {
            let line = match pieces.read_list(&path).await {
                Ok(list) => {
                    let (id, size) = (list.id(), list.size);
                    lock(&pieces.lists).put(id, Arc::new(list));
                    json!({"is": "hashed", "path": path, "file": id, "size": size})
                }
                Err(why) => json!({"is": "failed", "what": "hash", "path": path, "why": why}),
            };
            pieces.out.say(line);
        });
    }

    pub fn offer(&self, id: Hash, path: PathBuf) {
        self.put_offer(id, path, false);
    }

    fn put_offer(&self, id: Hash, path: PathBuf, is_part: bool) {
        let mut offers = lock(&self.offers);
        let offers = offers.entry(id).or_default();
        offers.retain(|offer| offer.path != path);
        offers.push(Offer { path, is_part });
    }

    pub fn withdraw(&self, id: Hash, path: &Path) {
        self.take_offer(&id, path);
    }

    fn take_offer(&self, id: &Hash, path: &Path) -> bool {
        let mut all = lock(&self.offers);
        let Some(offers) = all.get_mut(id) else {
            return false;
        };
        let before = offers.len();
        offers.retain(|offer| offer.path != path);
        let is_taken = offers.len() < before;
        if offers.is_empty() {
            all.remove(id);
        }
        is_taken
    }

    pub fn limit(&self, upload: u64) {
        self.upload.limit(upload);
    }

    /// Said again for the same file, it only adds PCs.
    pub fn fetch(self: &Arc<Pieces>, net: &Arc<Net>, order: orders::Fetch) {
        let file = order.file;
        let Some(count) = count_of(order.size) else {
            return self.say_failed(&file, "too-large");
        };
        let from = order.from.iter().filter_map(id_of);
        let mut fetches = lock(&self.fetches);
        if let Some(known) = fetches.get(&file) {
            from.for_each(|id| known.may_give(id));
            return;
        }
        let (fetch, givers) = Fetch::new(file, order.size, count, order.part, order.old);
        from.for_each(|id| fetch.may_give(id));
        fetches.insert(file, fetch.clone());
        tokio::spawn(fetch::run(self.clone(), net.clone(), fetch, givers));
    }

    pub fn stop(&self, file: &Hash) {
        if let Some(fetch) = lock(&self.fetches).get(file) {
            fetch.stop();
        }
    }

    fn say_failed(&self, file: &Hash, why: &str) {
        self.out
            .say(json!({"is": "failed", "what": "fetch", "file": file, "why": why}));
    }

    // What is here.

    /// Reads a file whole, a piece after the other, and lets others in between.
    async fn read_list(&self, path: &Path) -> Result<List, &'static str> {
        let _turn = self.hashing.acquire().await.map_err(|_| "ended")?;
        let word = |why| disk::word(&why);
        let (mut file, size) = block_in_place(|| disk::open(path)).map_err(word)?;
        let time = disk::changed(&file).map_err(word)?;
        let count = count_of(size).ok_or("too-large")?;
        let mut hashes = Vec::with_capacity(count as usize);
        let mut bytes = vec![0; PIECE];
        for piece in 0..count {
            let bytes = &mut bytes[..length_of(size, piece)];
            let hash = block_in_place(|| {
                let filled = disk::read_up_to(&mut file, bytes)?;
                std::io::Result::Ok((filled == bytes.len()).then(|| blake3::hash(bytes)))
            });
            hashes.push(*hash.map_err(word)?.ok_or("changed")?.as_bytes());
            yield_now().await;
        }
        if disk::changed(&file).map_err(word)? != time {
            return Err("changed");
        }
        Ok(List { size, hashes })
    }

    /// The offers of this file are not remembered: they are read once more.
    fn learn(self: &Arc<Pieces>, id: Hash) {
        if !lock(&self.learning).insert(id) {
            return;
        }
        let pieces = self.clone();
        tokio::spawn(async move {
            for offer in pieces.offers_of(&id) {
                match pieces.read_list(&offer.path).await {
                    Ok(list) if list.id() == id => {
                        lock(&pieces.lists).put(id, Arc::new(list));
                        break;
                    }
                    Ok(_) | Err("not-found" | "no-file") => pieces.is_gone(&id, &offer),
                    Err(_) => {}
                }
            }
            lock(&pieces.learning).remove(&id);
        });
    }

    fn offers_of(&self, id: &Hash) -> Vec<Offer> {
        lock(&self.offers).get(id).cloned().unwrap_or_default()
    }

    /// This version is not at this place any more.
    fn is_gone(&self, id: &Hash, offer: &Offer) {
        if self.take_offer(id, &offer.path) && !offer.is_part {
            self.out
                .say(json!({"is": "gone", "file": id, "path": offer.path}));
        }
    }

    /// `who` wants this file, so it will have pieces of it: it becomes a giver of the download that
    /// runs here. So two that begin at the same time find each other.
    async fn find(self: &Arc<Pieces>, id: &Hash, who: EndpointId) -> Found {
        let until = Instant::now() + IN_A_MOMENT;
        let (mut is_learning, mut is_giver) = (false, false);
        loop {
            if lock(&self.offers).contains_key(id) {
                if let Some(list) = lock(&self.lists).get(id) {
                    return Found::Whole(list);
                }
                if !is_learning {
                    is_learning = true;
                    self.learn(*id);
                }
            } else {
                let Some(fetch) = lock(&self.fetches).get(id).cloned() else {
                    // It became whole between the two looks.
                    if lock(&self.offers).contains_key(id) {
                        continue;
                    }
                    return Found::Nothing;
                };
                match fetch.stage() {
                    Stage::Waits | Stage::GivenUp => return Found::Nothing,
                    Stage::Runs => {
                        if !is_giver {
                            is_giver = true;
                            fetch.may_give(who);
                        }
                        if let Some(list) = fetch.list() {
                            return Found::Part(list, fetch);
                        }
                    }
                }
            }
            if Instant::now() >= until {
                return Found::NotYet;
            }
            sleep(LOOK_EVERY).await;
        }
    }

    async fn read(&self, id: &Hash, list: &List, piece: u32) -> Read {
        let mut until = None;
        loop {
            // Before the offers, because a download becomes an offer when it is whole.
            let fetch = lock(&self.fetches).get(id).cloned();
            let (mut is_busy, mut is_moving) = (false, false);
            for offer in self.offers_of(id) {
                match block_in_place(|| disk::piece(&offer.path, list, piece)) {
                    Ok(Some(bytes)) => return Read::Here(bytes),
                    Err(why) if !matches!(disk::word(&why), "not-found" | "no-file") => {
                        is_busy = true;
                    }
                    Ok(None) | Err(_) => {
                        self.is_gone(id, &offer);
                        is_moving |= offer.is_part;
                    }
                }
            }
            if let Some(fetch) = fetch.filter(|fetch| fetch.has(piece)) {
                match block_in_place(|| disk::piece(&fetch.part, list, piece)) {
                    Ok(Some(bytes)) => return Read::Here(bytes),
                    // It became whole and was moved in this moment, or the disk fails.
                    _ => is_moving = true,
                }
            }
            if is_busy {
                return Read::NotNow;
            }
            let now = Instant::now();
            if is_moving && until.is_none() {
                until = Some(now + IN_A_MOMENT);
            }
            if until.is_none_or(|until| now >= until) {
                return Read::Gone;
            }
            sleep(LOOK_EVERY).await;
        }
    }

    fn say(&self, line: Value) {
        self.out.say(line);
    }
}
