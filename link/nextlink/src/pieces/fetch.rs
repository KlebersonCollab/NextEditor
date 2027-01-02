//! Gets one file from several PCs at once.
//!
//! One task has the plan and decides, and one task for each PC talks. Nothing that comes from
//! outside is kept before it is checked: the list against the id, each piece against the list.

use std::collections::{HashMap, HashSet};
use std::io;
use std::path::PathBuf;
use std::sync::{Arc, Mutex, OnceLock};
use std::time::{Duration, Instant};

use chain::Hash;
use iroh::EndpointId;
use iroh::endpoint::{Connection, SendStream};
use serde_json::{Map, Value, json};
use tokio::io::{AsyncBufRead, AsyncRead, AsyncReadExt, BufReader};
use tokio::sync::{Notify, Semaphore, mpsc, watch};
use tokio::task::{JoinSet, block_in_place, yield_now};
use tokio::time::{MissedTickBehavior, interval, timeout};

use super::disk::{self, Part};
use super::list::{Bits, List, PIECE, bytes_of, length_of};
use super::plan::{End, Plan};
use super::{Pieces, To, lock};
use crate::net::{Net, hex, is_by_relay};
use crate::streams;

const TICK: Duration = Duration::from_millis(200);
const SAY_EVERY: Duration = Duration::from_millis(500);

/// How long the answer to the first line may take, and how many hashes come in a second at least.
const ANSWER: Duration = Duration::from_secs(10);
const HASHES: u32 = 2000;

/// What the talks said and nobody looked at yet. A PC that says much is read slower.
const EVENTS: usize = 256;

/// The lists that are read at once, until one is right.
const LISTS: usize = 2;

/// The bytes of a list that are read at once.
const LIST_PART: usize = 64 << 10;

#[derive(Clone, Copy, PartialEq)]
pub enum Stage {
    /// Others come first.
    Waits,
    Runs,
    GivenUp,
}

struct Now {
    stage: Stage,
    /// The list is right, and what was on the disk is known.
    is_ready: bool,
    have: Bits,
}

/// One file that is on its way.
pub struct Fetch {
    pub id: Hash,
    size: u64,
    count: u32,
    pub part: PathBuf,
    old: Option<PathBuf>,
    to: Mutex<To>,
    givers: mpsc::UnboundedSender<EndpointId>,
    stop: Notify,
    first: Semaphore,
    list: OnceLock<Arc<List>>,
    file: Mutex<Option<Part>>,
    now: Mutex<Now>,
    changed: watch::Sender<()>,
}

impl Fetch {
    pub fn new(
        id: Hash,
        size: u64,
        count: u32,
        part: PathBuf,
        old: Option<PathBuf>,
        to: To,
    ) -> (Arc<Fetch>, mpsc::UnboundedReceiver<EndpointId>) {
        let (givers, added) = mpsc::unbounded_channel();
        let fetch = Fetch {
            id,
            size,
            count,
            part,
            old,
            to: Mutex::new(to),
            givers,
            stop: Notify::new(),
            first: Semaphore::new(LISTS),
            list: OnceLock::new(),
            file: Mutex::new(None),
            now: Mutex::new(Now {
                stage: Stage::Waits,
                is_ready: false,
                have: Bits::none(count),
            }),
            changed: watch::channel(()).0,
        };
        (Arc::new(fetch), added)
    }

    pub fn may_give(&self, id: EndpointId) {
        let _ = self.givers.send(id);
    }

    pub fn stop(&self) {
        self.stop.notify_one();
    }

    pub(super) fn to(&self) -> To {
        lock(&self.to).clone()
    }

    /// The PCs that get pieces of it now look if they still may.
    pub(super) fn set_to(&self, to: To) {
        *lock(&self.to) = to;
        self.changed.send_replace(());
    }

    pub fn may_have(&self, who: &EndpointId) -> bool {
        lock(&self.to).has(who)
    }

    pub fn stage(&self) -> Stage {
        lock(&self.now).stage
    }

    /// From when on pieces can be given.
    pub fn list(&self) -> Option<Arc<List>> {
        let is_ready = lock(&self.now).is_ready;
        self.list.get().filter(|_| is_ready).cloned()
    }

    pub fn has(&self, piece: u32) -> bool {
        lock(&self.now).have.has(piece)
    }

    // For the PCs that get pieces of it meanwhile.

    /// Changes with each piece that comes, when it is given up, and with who may have it.
    pub fn changed(&self) -> watch::Receiver<()> {
        self.changed.subscribe()
    }

    pub fn have(&self) -> Bits {
        lock(&self.now).have.clone()
    }

    pub fn more_than(&self, told: &Bits) -> Vec<u32> {
        lock(&self.now).have.more_than(told)
    }

    pub fn is_given_up(&self) -> bool {
        self.stage() == Stage::GivenUp
    }

    fn change(&self, change: impl FnOnce(&mut Now)) {
        change(&mut lock(&self.now));
        self.changed.send_replace(());
    }
}

/// One PC that is asked for this file.
struct Talk {
    number: u64,
    conn: Connection,
    asks: mpsc::UnboundedSender<u32>,
}

enum What {
    /// The list is right.
    Began(Bits),
    Has(u32),
    Came(u32, usize),
    Slow(u32),
    /// With the piece, when a wrong one came.
    Ended(End, Option<u32>),
    /// The disk does not take it.
    Failed(&'static str),
}

struct Event {
    at: usize,
    number: u64,
    what: What,
}

struct Work {
    fetch: Arc<Fetch>,
    pieces: Arc<Pieces>,
    net: Arc<Net>,
    plan: Plan,
    talks: HashMap<usize, Talk>,
    tasks: JoinSet<()>,
    events: mpsc::Sender<Event>,
    /// Of the last talk. What an older one still said is not for the new one.
    number: u64,
    is_ready: bool,
    /// Pieces that did not have to come.
    had: u32,
    said: (u32, Instant),
}

pub async fn run(
    pieces: Arc<Pieces>,
    net: Arc<Net>,
    fetch: Arc<Fetch>,
    givers: mpsc::UnboundedReceiver<EndpointId>,
) {
    let (events, happened) = mpsc::channel(EVENTS);
    let now = Instant::now();
    let mut start = [0; 8];
    start.copy_from_slice(&fetch.id.0[..8]);
    let seed = u64::from_le_bytes(start) ^ net.run();
    let mut work = Work {
        plan: Plan::new(Bits::none(fetch.count), seed, now),
        fetch: fetch.clone(),
        pieces: pieces.clone(),
        net,
        talks: HashMap::new(),
        tasks: JoinSet::new(),
        events,
        number: 0,
        is_ready: false,
        had: 0,
        said: (0, now),
    };
    let result = tokio::select! {
        result = work.get(givers, happened) => result,
        () = fetch.stop.notified() => Err("stopped"),
    };
    // Nobody writes into the file after this.
    work.tasks.shutdown().await;
    let file = lock(&fetch.file).take();
    let result = result.and_then(|()| {
        let file = file.ok_or("disk")?;
        block_in_place(|| file.finish()).map_err(|why| disk::word(&why))
    });
    if let Err(why) = result {
        fetch.change(|now| now.stage = Stage::GivenUp);
        pieces.end_fetch(&fetch, false);
        return pieces.say_failed(&fetch.id, &fetch.part, why);
    }
    if let Some(list) = fetch.list.get() {
        lock(&pieces.lists).put(fetch.id, list.clone());
    }
    pieces.end_fetch(&fetch, true);
    let from: Map<String, Value> = work
        .plan
        .shares()
        .filter(|(_, got)| *got > 0)
        .map(|(id, got)| (hex(&id).to_string(), got.into()))
        .collect();
    pieces.say(json!({
        "is": "whole", "file": fetch.id, "part": fetch.part, "size": fetch.size, "had": work.had,
        "from": from,
    }));
}

impl Work {
    async fn get(
        &mut self,
        mut givers: mpsc::UnboundedReceiver<EndpointId>,
        mut happened: mpsc::Receiver<Event>,
    ) -> Result<(), &'static str> {
        let pieces = self.pieces.clone();
        let _turn = pieces.files.acquire().await.map_err(|_| "ended")?;
        self.fetch.change(|now| now.stage = Stage::Runs);
        if self.fetch.count == 0 {
            // Nobody has to be asked for nothing.
            let hashes = Vec::new();
            let list = List { size: 0, hashes };
            if list.id() != self.fetch.id {
                return Err("not-this-size");
            }
            let _ = self.fetch.list.set(Arc::new(list));
            return self.look_at_disk().await;
        }

        let mut freed = self.pieces.pcs.freed();
        let mut tick = interval(TICK);
        tick.set_missed_tick_behavior(MissedTickBehavior::Delay);
        if pieces.check.begins_late > 0 {
            let late = Duration::from_millis(pieces.check.begins_late);
            block_in_place(|| std::thread::sleep(late));
        }
        loop {
            tokio::select! {
                Some(id) = givers.recv() => {
                    self.plan.add(id, Instant::now());
                }
                Some(event) = happened.recv() => self.follow(event).await?,
                Some(_) = self.tasks.join_next() => {}
                _ = freed.changed() => {}
                _ = tick.tick() => {
                    // Else a PC that was named and not looked at yet counts as nobody.
                    while let Ok(id) = givers.try_recv() {
                        self.plan.add(id, Instant::now());
                    }
                    self.look()?;
                }
            }
            if self.is_ready && self.plan.have().is_whole() {
                return Ok(());
            }
            self.ask();
        }
    }

    /// What changes without anybody saying it.
    fn look(&mut self) -> Result<(), &'static str> {
        let now = Instant::now();
        let shut: Vec<usize> = self
            .talks
            .iter()
            .filter(|(_, talk)| self.pieces.pcs.is_shut(&talk.conn.remote_id()))
            .map(|(at, _)| *at)
            .collect();
        for at in shut {
            self.talks.remove(&at);
            self.plan.ended(at, End::Wrong, now);
        }
        for (at, talk) in &self.talks {
            self.plan.way(*at, is_by_relay(&talk.conn));
        }
        self.plan.look_for_late(&self.pieces.pcs, now);
        self.say_count(now, SAY_EVERY);
        self.plan.is_hopeless(now).map_or(Ok(()), Err)
    }

    fn say_count(&mut self, now: Instant, after: Duration) {
        let have = self.plan.have().len();
        let (said, at) = self.said;
        if self.is_ready && (after.is_zero() || (have != said && now - at >= after)) {
            self.said = (have, now);
            self.pieces.say(json!({
                "is": "piece-count", "file": self.fetch.id, "part": self.fetch.part,
                "have": have, "of": self.fetch.count,
            }));
        }
    }

    /// Asks each PC for the file, and then for all the pieces that there is a place for.
    fn ask(&mut self) {
        let now = Instant::now();
        for (at, id) in self.plan.due(now) {
            if self.pieces.pcs.is_shut(&id) {
                self.plan.shut(at);
                continue;
            }
            let Some(conn) = self.net.connection(&id) else {
                self.plan.is_off(at, now);
                continue;
            };
            self.plan.ask(at);
            self.number += 1;
            let number = self.number;
            let (asks, asked) = mpsc::unbounded_channel();
            let (fetch, events) = (self.fetch.clone(), self.events.clone());
            let say = Say { at, number, events };
            self.tasks.spawn(talk(fetch, conn.clone(), asked, say));
            self.talks.insert(at, Talk { number, conn, asks });
        }
        while self.is_ready
            && let Some((at, piece)) = self.plan.next(&self.pieces.pcs, now)
        {
            // Who ended meanwhile says so next, and then the piece is free again.
            if let Some(talk) = self.talks.get(&at) {
                let _ = talk.asks.send(piece);
            }
        }
    }

    async fn follow(&mut self, event: Event) -> Result<(), &'static str> {
        let Event { at, number, what } = event;
        let now = Instant::now();
        let Some(talk) = self.talks.get(&at).filter(|talk| talk.number == number) else {
            return Ok(());
        };
        let who = talk.conn.remote_id();
        match what {
            What::Began(has) => {
                let is_relay = is_by_relay(&talk.conn);
                if !self.is_ready {
                    self.look_at_disk().await?;
                }
                self.plan.began(at, has, is_relay);
            }
            What::Has(piece) => self.plan.has(at, piece),
            What::Came(piece, size) => {
                if self.plan.came(at, piece, size, &self.pieces.pcs, now) {
                    self.fetch.change(|now| {
                        now.have.set(piece);
                    });
                }
            }
            What::Slow(piece) => self.plan.slow(at, piece, now),
            What::Ended(end, piece) => {
                self.talks.remove(&at);
                self.plan.ended(at, end, now);
                let (id, file) = (hex(&who), self.fetch.id);
                match end {
                    End::Gone => self
                        .pieces
                        .say(json!({"is": "gone", "file": file, "id": id})),
                    End::Wrong => {
                        let count = self.pieces.pcs.wrong(&who);
                        self.pieces.say(json!({
                            "is": "wrong-piece", "id": id, "file": file, "piece": piece,
                            "count": count,
                        }));
                    }
                    End::Slow | End::Lost => {}
                }
            }
            What::Failed(why) => return Err(why),
        }
        Ok(())
    }

    /// Takes what is here already: pieces of the last time, and equal ones of an older version.
    async fn look_at_disk(&mut self) -> Result<(), &'static str> {
        let fetch = self.fetch.clone();
        let list = fetch.list.get().ok_or("no-list")?;
        let pieces = self.pieces.clone();
        let _turn = pieces.hashing.acquire().await.map_err(|_| "ended")?;
        let word = |why| disk::word(&why);
        let is_new = !fetch.part.exists();
        let mut part = block_in_place(|| Part::open(&fetch.part, fetch.size)).map_err(word)?;
        // One that cannot be read only saves nothing.
        let mut old = fetch
            .old
            .as_ref()
            .and_then(|old| disk::open(old).ok())
            .map(|(file, _)| Part::of_old(file));
        let mut have = Bits::none(fetch.count);
        let mut bytes = vec![0; PIECE];
        if !is_new || old.is_some() {
            for piece in 0..fetch.count {
                let bytes = &mut bytes[..length_of(fetch.size, piece)];
                let is_here = block_in_place(|| {
                    if !is_new && is_right(&mut part, list, piece, bytes) {
                        return Ok(true);
                    }
                    if !old
                        .as_mut()
                        .is_some_and(|old| is_right(old, list, piece, bytes))
                    {
                        return Ok(false);
                    }
                    part.write(piece, bytes).map(|()| true)
                });
                if is_here.map_err(word)? {
                    have.set(piece);
                }
                yield_now().await;
            }
        }
        let now = Instant::now();
        self.had = have.len();
        *lock(&fetch.file) = Some(part);
        self.plan.found(have.clone(), now);
        fetch.change(|now| {
            now.have = have;
            now.is_ready = true;
        });
        self.is_ready = true;
        // From here on the old file is not read any more.
        self.say_count(now, Duration::ZERO);
        Ok(())
    }
}

fn is_right(file: &mut Part, list: &List, piece: u32, bytes: &mut [u8]) -> bool {
    file.read(piece, bytes)
        .is_ok_and(|filled| filled == bytes.len())
        && list.is_right(piece, bytes)
}

struct Say {
    at: usize,
    number: u64,
    events: mpsc::Sender<Event>,
}

impl Say {
    async fn say(&self, what: What) {
        let (at, number) = (self.at, self.number);
        let _ = self.events.send(Event { at, number, what }).await;
    }
}

/// One stream to one PC, until it ends.
async fn talk(fetch: Arc<Fetch>, conn: Connection, asks: mpsc::UnboundedReceiver<u32>, say: Say) {
    let asked = Mutex::new(HashSet::new());
    let result = async {
        let (mut send, recv) = conn.open_bi().await?;
        let _ = send.set_priority(-1);
        let first = json!({"stream": "pieces", "id": fetch.id});
        streams::write(&mut send, &first).await?;
        let reader = BufReader::with_capacity(LIST_PART, recv);
        // What is asked goes out also while a piece comes in.
        tokio::select! {
            end = listen(&fetch, reader, &asked, &say) => end,
            why = write_asks(send, asks, &asked) => Err(why),
        }
    };
    let (end, piece) = result.await.unwrap_or_else(|why: io::Error| {
        let is_wrong = why.kind() == io::ErrorKind::InvalidData;
        (if is_wrong { End::Wrong } else { End::Lost }, None)
    });
    say.say(What::Ended(end, piece)).await;
}

/// Ends only with an error. The stream ends when the file does not want more, and then this task is
/// stopped.
async fn write_asks(
    mut send: SendStream,
    mut asks: mpsc::UnboundedReceiver<u32>,
    asked: &Mutex<HashSet<u32>>,
) -> io::Error {
    while let Some(piece) = asks.recv().await {
        lock(asked).insert(piece);
        let line = json!({"say": "get", "piece": piece});
        if let Err(why) = streams::write(&mut send, &line).await {
            return why;
        }
    }
    io::ErrorKind::BrokenPipe.into()
}

async fn listen<R: AsyncBufRead + Unpin>(
    fetch: &Fetch,
    mut reader: R,
    asked: &Mutex<HashSet<u32>>,
    say: &Say,
) -> io::Result<(End, Option<u32>)> {
    let wrong = || io::Error::from(io::ErrorKind::InvalidData);
    let first = timeout(ANSWER, streams::read(&mut reader)).await??;
    let first = first.ok_or(io::ErrorKind::UnexpectedEof)?;
    match first.get("say").and_then(Value::as_str) {
        Some("list") => {}
        Some("gone") => return Ok((End::Gone, None)),
        Some("slow") => return Ok((End::Slow, None)),
        _ => return Err(wrong()),
    }
    // The size is the one that the host said, so nothing is made as large as another PC wants it.
    if first.get("count").and_then(Value::as_u64) != Some(fetch.count.into()) {
        return Err(wrong());
    }
    read_list(fetch, &mut reader).await?;
    let has = if first.get("whole").and_then(Value::as_bool) == Some(true) {
        Bits::all(fetch.count)
    } else {
        let mut bytes = vec![0; bytes_of(fetch.count)];
        timeout(ANSWER, reader.read_exact(&mut bytes)).await??;
        Bits::read(fetch.count, &bytes)
    };
    say.say(What::Began(has)).await;

    let list = fetch.list.get().ok_or_else(wrong)?;
    while let Some(line) = streams::read(&mut reader).await? {
        let piece = || {
            let piece = line.get("piece").and_then(Value::as_u64);
            piece
                .and_then(|piece| u32::try_from(piece).ok())
                .filter(|piece| *piece < fetch.count)
                .ok_or_else(wrong)
        };
        match line.get("say").and_then(Value::as_str) {
            Some("piece") => {
                let piece = piece()?;
                if !lock(asked).remove(&piece) {
                    return Err(wrong());
                }
                let mut bytes = vec![0; length_of(fetch.size, piece)];
                reader.read_exact(&mut bytes).await?;
                if !block_in_place(|| list.is_right(piece, &bytes)) {
                    return Ok((End::Wrong, Some(piece)));
                }
                let written = block_in_place(|| match lock(&fetch.file).as_mut() {
                    Some(file) => file.write(piece, &bytes),
                    None => Err(io::ErrorKind::NotFound.into()),
                });
                let size = bytes.len();
                drop(bytes);
                say.say(match written {
                    Ok(()) => What::Came(piece, size),
                    Err(why) => What::Failed(disk::word(&why)),
                })
                .await;
            }
            Some("has") => say.say(What::Has(piece()?)).await,
            Some("slow") => {
                let piece = piece()?;
                if lock(asked).remove(&piece) {
                    say.say(What::Slow(piece)).await;
                }
            }
            Some("gone") => return Ok((End::Gone, None)),
            _ => {}
        }
    }
    Ok((End::Lost, None))
}

/// The hashes of all pieces. The first list that is right is kept, and another one has to be equal.
async fn read_list<R: AsyncRead + Unpin>(fetch: &Fetch, reader: &mut R) -> io::Result<()> {
    let wrong = || io::Error::from(io::ErrorKind::InvalidData);
    let ended = |_| io::Error::from(io::ErrorKind::BrokenPipe);
    let _turn = match fetch.list.get() {
        Some(_) => None,
        None => Some(fetch.first.acquire().await.map_err(ended)?),
    };
    let limit = ANSWER + Duration::from_secs((fetch.count / HASHES).into());
    let read = async {
        let size = fetch.count as usize * 32;
        let mut part = vec![0; LIST_PART.min(size)];
        if let Some(list) = fetch.list.get() {
            for known in list.hashes.as_flattened().chunks(LIST_PART) {
                let part = &mut part[..known.len()];
                reader.read_exact(part).await?;
                if part != known {
                    return Err(wrong());
                }
            }
            return Ok(());
        }
        // It grows with what came.
        let mut hashes: Vec<[u8; 32]> = Vec::new();
        while hashes.len() < fetch.count as usize {
            let left = size - hashes.len() * 32;
            let part = &mut part[..LIST_PART.min(left)];
            reader.read_exact(part).await?;
            hashes.extend(part.as_chunks::<32>().0);
        }
        let size = fetch.size;
        let list = List { size, hashes };
        if list.id() != fetch.id {
            return Err(wrong());
        }
        let _ = fetch.list.set(Arc::new(list));
        Ok(())
    };
    timeout(limit, read).await?
}

#[cfg(test)]
mod tests {
    use super::*;

    /// What a PC says that has the whole file, and that was asked for its second piece and its last.
    fn right(data: &[u8]) -> (Arc<Fetch>, Vec<u8>) {
        let hashes: Vec<[u8; 32]> = data
            .chunks(PIECE)
            .map(|piece| *blake3::hash(piece).as_bytes())
            .collect();
        let size = data.len() as u64;
        let list = List { size, hashes };
        let count = list.hashes.len() as u32;
        let mut said =
            format!("{{\"say\":\"list\",\"count\":{count},\"whole\":false}}\n").into_bytes();
        said.extend(list.hashes.as_flattened());
        said.push(0b110);
        said.extend(b"{\"say\":\"has\",\"piece\":0}\n{\"say\":\"new\"}\n");
        for piece in [2, 1] {
            said.extend(format!("{{\"say\":\"piece\",\"piece\":{piece}}}\n").into_bytes());
            let begin = piece as usize * PIECE;
            said.extend(&data[begin..begin + length_of(size, piece)]);
        }
        said.extend(b"{\"say\":\"slow\",\"piece\":0}\n");
        let (fetch, _) = Fetch::new(list.id(), size, count, PathBuf::new(), None, To(None));
        (fetch, said)
    }

    async fn hear(fetch: &Fetch, said: &[u8]) -> (io::Result<(End, Option<u32>)>, Vec<What>) {
        let asked = Mutex::new(HashSet::from([0, 1, 2]));
        let (events, mut happened) = mpsc::channel(EVENTS);
        let (at, number) = (0, 0);
        let say = Say { at, number, events };
        let end = listen(fetch, said, &asked, &say).await;
        drop(say);
        let mut told = Vec::new();
        while let Some(event) = happened.recv().await {
            told.push(event.what);
        }
        (end, told)
    }

    fn data() -> Vec<u8> {
        (0..2 * PIECE + 100).map(|at| (at / 999) as u8).collect()
    }

    /// A file for a test, which is gone when it ends.
    struct Place(PathBuf);

    impl Place {
        fn new(fetch: &Fetch, name: &str) -> Place {
            let program = std::env::current_exe().unwrap();
            let path = program.with_file_name(format!("{name}-{}", std::process::id()));
            *lock(&fetch.file) = Some(Part::open(&path, fetch.size).unwrap());
            Place(path)
        }
    }

    impl Drop for Place {
        fn drop(&mut self) {
            let _ = std::fs::remove_file(&self.0);
        }
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn a_pc_that_says_what_is_right() {
        let data = data();
        let (fetch, said) = right(&data);
        let place = Place::new(&fetch, "right");
        let (end, told) = hear(&fetch, &said).await;
        assert_eq!(end.unwrap(), (End::Lost, None));
        let [
            What::Began(bits),
            What::Has(0),
            What::Came(2, 100),
            What::Came(1, PIECE),
            What::Slow(0),
        ] = &told[..]
        else {
            panic!("{} events", told.len());
        };
        assert_eq!((bits.has(0), bits.has(1), bits.has(2)), (false, true, true));
        assert!(std::fs::read(&place.0).unwrap()[PIECE..] == data[PIECE..]);

        // Another one has to have the same list.
        let mut other = said.clone();
        let hashes = said.iter().position(|byte| *byte == b'\n').unwrap() + 1;
        other[hashes + 40] ^= 1;
        let (end, told) = hear(&fetch, &other).await;
        assert_eq!(end.unwrap_err().kind(), io::ErrorKind::InvalidData);
        assert!(told.is_empty());
    }

    #[tokio::test(flavor = "multi_thread")]
    async fn a_pc_that_lies() {
        let data = data();
        let (fetch, said) = right(&data);
        let _place = Place::new(&fetch, "lies");
        let begin = said.iter().position(|byte| *byte == b'\n').unwrap() + 1;
        let talk = &said[..begin + 3 * 32 + 1];
        let list = |line: &str| [line.as_bytes(), &said[begin..]].concat();
        let after = |line: &str| [talk, line.as_bytes(), &[7; 200]].concat();
        let wrong: [Vec<u8>; 9] = [
            list("{\"say\":\"list\",\"count\":4,\"whole\":true}\n"),
            list("{\"say\":\"list\",\"count\":1e99}\n"),
            list("{\"say\":\"piece\",\"piece\":0}\n"),
            list("[]\n"),
            after("{\"say\":\"piece\",\"piece\":3}\n"),
            after("{\"say\":\"piece\",\"piece\":-1}\n"),
            after("{\"say\":\"piece\"}\n"),
            after("{\"say\":\"has\",\"piece\":4294967296}\n"),
            [after(
                "{\"say\":\"slow\",\"piece\":2}\n{\"say\":\"piece\",\"piece\":2}\n",
            )]
            .concat(),
        ];
        for (at, said) in wrong.iter().enumerate() {
            let (end, told) = hear(&fetch, said).await;
            assert_eq!(end.unwrap_err().kind(), io::ErrorKind::InvalidData, "{at}");
            assert!(!told.iter().any(|what| matches!(what, What::Came(..))));
        }
        let (end, _) = hear(&fetch, &after("{\"say\":\"piece\",\"piece\":2}\n")).await;
        assert_eq!(end.unwrap(), (End::Wrong, Some(2)));
    }

    /// Nothing that comes ends the program, and no wrong byte gets to the disk.
    #[tokio::test(flavor = "multi_thread")]
    async fn anything_can_come() {
        let data = data();
        let (fetch, said) = right(&data);
        let place = Place::new(&fetch, "anything");
        let lines = said.len() - PIECE;
        let mut dice = blake3::Hasher::new().update(b"anything").finalize_xof();
        let mut number = |below: usize| {
            let mut bytes = [0; 8];
            dice.fill(&mut bytes);
            (u64::from_le_bytes(bytes) % below as u64) as usize
        };
        for _ in 0..400 {
            let mut said = said.clone();
            for _ in 0..=number(4) {
                // Most of it in the lines and not in the bytes of the pieces.
                let most = if number(4) == 0 { said.len() } else { 400 };
                let at = number(most);
                match number(4) {
                    0 => said[at] = number(256) as u8,
                    1 => drop(said.remove(at)),
                    2 => said.insert(at, b"\n\"{}0"[number(5)]),
                    _ => said.truncate(said.len() - number(lines)),
                }
            }
            let _ = hear(&fetch, &said).await;
        }
        let there = std::fs::read(&place.0).unwrap();
        for (is, should) in there.chunks(PIECE).zip(data.chunks(PIECE)) {
            assert!(is == should || is.iter().all(|byte| *byte == 0));
        }
    }

    #[tokio::test]
    async fn the_end_of_the_program_is_no_piece() {
        let (fetch, said) = right(&data());
        for (line, end) in [("gone", End::Gone), ("slow", End::Slow)] {
            let (got, _) = hear(&fetch, format!("{{\"say\":\"{line}\"}}\n").as_bytes()).await;
            assert_eq!(got.unwrap(), (end, None));
        }
        let (got, told) = hear(&fetch, &said[..60]).await;
        assert_eq!(got.unwrap_err().kind(), io::ErrorKind::UnexpectedEof);
        assert!(told.is_empty());
    }
}
