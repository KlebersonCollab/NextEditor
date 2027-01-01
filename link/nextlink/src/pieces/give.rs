//! Gives the pieces of one file to one PC that asked for it.

use std::collections::HashMap;
use std::io;
use std::sync::{Arc, Mutex};
use std::time::Duration;

use chain::Hash;
use iroh::EndpointId;
use iroh::endpoint::{Connection, SendStream};
use serde_json::{Map, Value, json};
use tokio::io::AsyncBufRead;
use tokio::sync::{OwnedSemaphorePermit, Semaphore, mpsc};
use tokio::time::{Instant, sleep_until, timeout};

use super::fetch::Fetch;
use super::list::{Bits, List, length_of};
use super::pace::{ALL_OPEN, OPEN, Turn};
use super::{Found, Pieces, Read};
use crate::net::{Net, hex};
use crate::streams::{self, Reader};

/// A piece that would wait longer than this is not promised.
const LONGEST: Duration = Duration::from_secs(5);

/// How long one piece may take on its way out, besides what the limit takes.
const WAY_OUT: Duration = Duration::from_secs(120);

/// What goes out at once, so that the limit is a steady stream.
const PART: usize = 64 << 10;

/// The streams of one PC. It asks for 16 files at once, and old streams may still be ending.
const STREAMS: usize = 32;

/// One PC and one file.
struct Giving {
    pieces: Arc<Pieces>,
    net: Arc<Net>,
    conn: Connection,
    id: Hash,
    list: Arc<List>,
}

/// The stream `pieces`, after its first line.
pub async fn give(
    net: Arc<Net>,
    conn: Connection,
    first: &Map<String, Value>,
    send: SendStream,
    reader: Reader,
) -> io::Result<()> {
    let id = first.get("id").and_then(Value::as_str);
    let id = id.and_then(Hash::read).ok_or(io::ErrorKind::InvalidData)?;
    let who = conn.remote_id();
    let pieces = net.pieces().clone();
    // The questions of the host and of other files go before the pieces.
    let _ = send.set_priority(-1);

    let Some(_stream) = pieces.givings.stream(who) else {
        return say_and_end(send, &json!({"say": "slow"})).await;
    };
    let (list, part) = match pieces.find(&id, who).await {
        Found::Whole(list) => (list, None),
        Found::Part(list, fetch) => (list, Some(fetch)),
        Found::NotYet => return say_and_end(send, &json!({"say": "slow"})).await,
        Found::Nothing => return say_and_end(send, &json!({"say": "gone"})).await,
    };
    let giving = Giving {
        pieces,
        net,
        conn,
        id,
        list,
    };
    let mut gave = 0;
    let result = giving.talk(send, reader, part, &mut gave).await;
    if gave > 0 {
        giving.pieces.out.say(json!({
            "is": "gave", "id": hex(&who), "file": id, "pieces": gave,
        }));
    }
    result
}

async fn say_and_end(mut send: SendStream, line: &Value) -> io::Result<()> {
    streams::write(&mut send, line).await?;
    let _ = send.finish();
    Ok(())
}

impl Giving {
    async fn talk(
        &self,
        mut send: SendStream,
        reader: Reader,
        part: Option<Arc<Fetch>>,
        gave: &mut u32,
    ) -> io::Result<()> {
        // Before the bits are read, so that no change after them is missed.
        let mut changed = part.as_ref().map(|part| part.changed());
        let mut told = part.as_ref().map(|part| part.have());
        let count = self.list.hashes.len();
        let is_whole = told.is_none();
        let line = json!({"say": "list", "count": count, "whole": is_whole});
        streams::write(&mut send, &line).await?;
        send.write_all(self.list.hashes.as_flattened()).await?;
        if let Some(told) = &told {
            send.write_all(&told.bytes()).await?;
        }

        let (asks, mut asked) = mpsc::channel(OPEN);
        let answer = async {
            loop {
                let is_changed = async {
                    match &mut changed {
                        Some(changed) => changed.changed().await.is_ok(),
                        None => std::future::pending().await,
                    }
                };
                tokio::select! {
                    piece = asked.recv() => {
                        let Some(piece) = piece else { break };
                        if !self.answer(&mut send, piece, gave).await? {
                            break;
                        }
                    }
                    _ = is_changed => {
                        if let (Some(part), Some(told)) = (&part, &mut told) {
                            if !self.tell_new(&mut send, part, told).await? {
                                break;
                            }
                            if told.is_whole() {
                                changed = None;
                            }
                        }
                    }
                }
            }
            let _ = send.finish();
            io::Result::Ok(())
        };
        tokio::select! {
            done = answer => done,
            Err(why) = read_asks(reader, count, asks) => Err(why),
        }
    }

    /// False when this version is not here any more.
    async fn answer(&self, send: &mut SendStream, piece: u32, gave: &mut u32) -> io::Result<bool> {
        let slow = json!({"say": "slow", "piece": piece});
        let size = length_of(self.list.size, piece);
        let turn = if self.net.is_outside(&self.conn) {
            let now = std::time::Instant::now();
            match self.pieces.upload.turn(size, now, LONGEST) {
                Some(turn) => Some(turn),
                None => {
                    streams::write(send, &slow).await?;
                    return Ok(true);
                }
            }
        } else {
            None
        };
        if let Some(turn) = &turn {
            sleep_until(Instant::from_std(turn.begin)).await;
        }
        let who = self.conn.remote_id();
        let Ok(Ok(place)) = timeout(LONGEST, self.pieces.givings.place(who)).await else {
            streams::write(send, &slow).await?;
            return Ok(true);
        };
        let mut bytes = match self.pieces.read(&self.id, &self.list, piece, &who).await {
            Read::Here(bytes) => bytes,
            Read::NotNow => {
                streams::write(send, &slow).await?;
                return Ok(true);
            }
            Read::Gone => {
                streams::write(send, &json!({"say": "gone"})).await?;
                return Ok(false);
            }
        };
        if self.pieces.check.wrong_pieces.contains(&piece) {
            bytes.iter_mut().take(1).for_each(|byte| *byte ^= 1);
        }
        if self.pieces.check.gives.is_some_and(|most| *gave >= most) {
            std::future::pending::<()>().await;
        }
        let limit = WAY_OUT + turn.as_ref().map_or(Duration::ZERO, |turn| turn.takes);
        let is_out = timeout(limit, self.write_piece(send, piece, &bytes, turn, place))
            .await
            .map_err(|_| io::ErrorKind::TimedOut)??;
        *gave = gave.saturating_add(is_out.into());
        Ok(is_out)
    }

    /// `_place` is held until the bytes are out. False when the PC may not have them any more: then
    /// what is on its way is cut too.
    async fn write_piece(
        &self,
        send: &mut SendStream,
        piece: u32,
        bytes: &[u8],
        turn: Option<Turn>,
        _place: [OwnedSemaphorePermit; 2],
    ) -> io::Result<bool> {
        let who = self.conn.remote_id();
        streams::write(send, &json!({"say": "piece", "piece": piece})).await?;
        let mut done = 0;
        for part in bytes.chunks(PART) {
            if let Some(turn) = &turn {
                let share = done as f64 / bytes.len() as f64;
                sleep_until(Instant::from_std(turn.begin + turn.takes.mul_f64(share))).await;
            }
            if self.pieces.is_refused(&self.id, &who) {
                let _ = send.reset(0u8.into());
                return Ok(false);
            }
            send.write_all(part).await?;
            done += part.len();
        }
        Ok(true)
    }

    /// Tells which pieces came here meanwhile. False when they will not come any more, or not for
    /// this PC.
    async fn tell_new(
        &self,
        send: &mut SendStream,
        part: &Fetch,
        told: &mut Bits,
    ) -> io::Result<bool> {
        let who = self.conn.remote_id();
        let may_have = part.may_have(&who);
        if part.is_given_up() || !may_have {
            // Who may have it from another place here asks again when the stream only ends.
            if may_have || !self.pieces.may_have(&self.id, &who) {
                streams::write(send, &json!({"say": "gone"})).await?;
            }
            return Ok(false);
        }
        for piece in part.more_than(told) {
            told.set(piece);
            streams::write(send, &json!({"say": "has", "piece": piece})).await?;
        }
        Ok(true)
    }
}

/// The numbers that the other PC asks for. It ends when that one has all that it wants.
async fn read_asks<R: AsyncBufRead + Unpin>(
    mut reader: R,
    count: usize,
    asks: mpsc::Sender<u32>,
) -> io::Result<()> {
    while let Some(line) = streams::read(&mut reader).await? {
        if line.get("say").and_then(Value::as_str) != Some("get") {
            continue;
        }
        let piece = line.get("piece").and_then(Value::as_u64);
        let piece = piece
            .and_then(|piece| u32::try_from(piece).ok())
            .filter(|piece| (*piece as usize) < count)
            .ok_or(io::ErrorKind::InvalidData)?;
        if asks.send(piece).await.is_err() {
            break;
        }
    }
    Ok(())
}

/// How much is given at once. A PC that does not read what it asked for holds only its own places.
pub struct Givings {
    all: Arc<Semaphore>,
    pcs: Mutex<HashMap<EndpointId, OfOne>>,
}

struct OfOne {
    streams: Arc<Semaphore>,
    places: Arc<Semaphore>,
}

impl Givings {
    pub fn new() -> Givings {
        Givings {
            all: Arc::new(Semaphore::new(ALL_OPEN)),
            pcs: Mutex::default(),
        }
    }

    fn of<T>(&self, who: EndpointId, get: impl FnOnce(&OfOne) -> T) -> T {
        let mut pcs = self.pcs.lock().unwrap_or_else(|broken| broken.into_inner());
        get(pcs.entry(who).or_insert_with(|| OfOne {
            streams: Arc::new(Semaphore::new(STREAMS)),
            places: Arc::new(Semaphore::new(OPEN)),
        }))
    }

    /// The right to one more stream, or nothing when this PC has too many.
    fn stream(&self, who: EndpointId) -> Option<OwnedSemaphorePermit> {
        self.of(who, |one| one.streams.clone())
            .try_acquire_owned()
            .ok()
    }

    /// The room in memory for one piece. The one of the PC comes first, so that who waits for it
    /// holds no room of the others.
    async fn place(&self, who: EndpointId) -> io::Result<[OwnedSemaphorePermit; 2]> {
        let places = self.of(who, |one| one.places.clone());
        let ended = |_| io::Error::from(io::ErrorKind::Other);
        let own = places.acquire_owned().await.map_err(ended)?;
        let of_all = self.all.clone().acquire_owned().await.map_err(ended)?;
        Ok([own, of_all])
    }
}
