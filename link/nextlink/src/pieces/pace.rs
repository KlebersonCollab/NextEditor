//! How fast each PC is and what is asked of it, and how much goes out of the house.

use std::collections::HashMap;
use std::sync::{Arc, Mutex, MutexGuard};
use std::time::{Duration, Instant};

use iroh::EndpointId;
use tokio::sync::watch;

use super::list::PIECE;

/// Pieces that are asked of one PC and did not come yet, for all files.
pub const OPEN: usize = 4;
/// The same for all PCs together.
pub const ALL_OPEN: usize = 32;

/// After so many wrong pieces a PC is not asked for anything any more.
pub const MOST_WRONG: u32 = 3;

/// A smaller piece says more about the way than about the speed.
const TELLS_SPEED: usize = PIECE / 4;

#[derive(Default)]
struct Pc {
    open: usize,
    /// Bytes for each second.
    speed: Option<f64>,
    /// Seconds from the question to the piece.
    usual: Option<f64>,
    last: Option<Instant>,
    wrong: u32,
}

#[derive(Default)]
struct All {
    pcs: HashMap<EndpointId, Pc>,
    open: usize,
}

/// The other PCs, as those who give pieces, for all files that are on their way.
pub struct Pcs {
    all: Mutex<All>,
    freed: watch::Sender<()>,
}

/// The place of one piece that was asked for. It is free again when this is dropped.
pub struct Slot {
    pcs: Arc<Pcs>,
    id: EndpointId,
}

impl Drop for Slot {
    fn drop(&mut self) {
        let mut all = self.pcs.lock();
        all.open = all.open.saturating_sub(1);
        if let Some(pc) = all.pcs.get_mut(&self.id) {
            pc.open = pc.open.saturating_sub(1);
        }
        drop(all);
        self.pcs.freed.send_replace(());
    }
}

/// Newer ones count more.
fn mix(old: Option<f64>, new: f64) -> Option<f64> {
    Some(old.map_or(new, |old| old * 0.7 + new * 0.3))
}

impl Pcs {
    pub fn new() -> Arc<Pcs> {
        Arc::new(Pcs {
            all: Mutex::default(),
            freed: watch::channel(()).0,
        })
    }

    fn lock(&self) -> MutexGuard<'_, All> {
        self.all.lock().unwrap_or_else(|broken| broken.into_inner())
    }

    /// Changes each time when a place becomes free.
    pub fn freed(&self) -> watch::Receiver<()> {
        self.freed.subscribe()
    }

    pub fn take(self: &Arc<Pcs>, id: EndpointId) -> Option<Slot> {
        let mut all = self.lock();
        if all.open >= ALL_OPEN {
            return None;
        }
        let pc = all.pcs.entry(id).or_default();
        if pc.open >= OPEN {
            return None;
        }
        pc.open += 1;
        all.open += 1;
        Some(Slot {
            pcs: self.clone(),
            id,
        })
    }

    /// The seconds until one more piece would be here, or nothing when no more may be asked. Who was
    /// never asked is tried first.
    pub fn wait(&self, id: &EndpointId) -> Option<f64> {
        let all = self.lock();
        if all.open >= ALL_OPEN {
            return None;
        }
        let Some(pc) = all.pcs.get(id) else {
            return Some(0.0);
        };
        (pc.open < OPEN).then(|| {
            pc.speed
                .map_or(0.0, |speed| ((pc.open + 1) * PIECE) as f64 / speed)
        })
    }

    pub fn came(&self, id: &EndpointId, asked: Instant, now: Instant, size: usize) {
        let mut all = self.lock();
        let pc = all.pcs.entry(*id).or_default();
        pc.usual = mix(pc.usual, now.saturating_duration_since(asked).as_secs_f64());
        if size >= TELLS_SPEED {
            // It began when the one before had come, or when it was asked for.
            let began = pc.last.map_or(asked, |last| last.max(asked));
            let seconds = now.saturating_duration_since(began).as_secs_f64();
            pc.speed = mix(pc.speed, size as f64 / seconds.max(1e-4));
        }
        pc.last = Some(now);
    }

    /// The usual time from the question to the piece.
    pub fn usual(&self, id: &EndpointId) -> Duration {
        let seconds = self.lock().pcs.get(id).and_then(|pc| pc.usual);
        Duration::from_secs_f64(seconds.unwrap_or(0.0).clamp(0.0, 3600.0))
    }

    /// A wrong piece came. Says how many it were until now.
    pub fn wrong(&self, id: &EndpointId) -> u32 {
        let mut all = self.lock();
        let pc = all.pcs.entry(*id).or_default();
        pc.wrong = pc.wrong.saturating_add(1);
        pc.wrong
    }

    pub fn is_shut(&self, id: &EndpointId) -> bool {
        self.lock()
            .pcs
            .get(id)
            .is_some_and(|pc| pc.wrong >= MOST_WRONG)
    }
}

/// What goes to PCs outside of the house, all of them together.
pub struct Upload(Mutex<Going>);

struct Going {
    /// Bytes for each second, 0 for no limit.
    most: u64,
    /// When all that was let through before is out.
    free: Instant,
}

/// When a piece may begin to go out, and how long it takes.
#[derive(Debug, PartialEq)]
pub struct Turn {
    pub begin: Instant,
    pub takes: Duration,
}

impl Upload {
    pub fn new(most: u64) -> Upload {
        Upload(Mutex::new(Going {
            most,
            free: Instant::now(),
        }))
    }

    fn lock(&self) -> MutexGuard<'_, Going> {
        self.0.lock().unwrap_or_else(|broken| broken.into_inner())
    }

    pub fn limit(&self, most: u64) {
        self.lock().most = most;
    }

    /// A turn for so many bytes, or nothing when it would only begin after `longest`.
    pub fn turn(&self, size: usize, now: Instant, longest: Duration) -> Option<Turn> {
        let mut going = self.lock();
        if going.most == 0 {
            let takes = Duration::ZERO;
            return Some(Turn { begin: now, takes });
        }
        let begin = going.free.max(now);
        if begin - now > longest {
            return None;
        }
        // A limit of a few bytes is an hour for a piece and not for ever.
        let seconds = (size as f64 / going.most as f64).min(3600.0);
        let takes = Duration::from_secs_f64(seconds);
        going.free = begin + takes;
        Some(Turn { begin, takes })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn someone() -> EndpointId {
        iroh::SecretKey::generate().public()
    }

    #[test]
    fn a_pc_has_four_places_and_all_have_thirty_two() {
        let pcs = Pcs::new();
        let ana = someone();
        let mut slots: Vec<Slot> = (0..OPEN).filter_map(|_| pcs.take(ana)).collect();
        assert_eq!(slots.len(), OPEN);
        assert!(pcs.take(ana).is_none());
        assert_eq!(pcs.wait(&ana), None);
        slots.pop();
        assert_eq!(pcs.wait(&ana), Some(0.0));
        for _ in 0..20 {
            let one = someone();
            slots.extend((0..OPEN).filter_map(|_| pcs.take(one)));
        }
        assert_eq!(slots.len(), ALL_OPEN);
        assert_eq!(pcs.wait(&someone()), None);
        drop(slots);
        assert_eq!(pcs.lock().open, 0);
        assert!(pcs.take(ana).is_some());
    }

    #[test]
    fn the_wait_is_from_the_speed_and_what_is_open() {
        let pcs = Pcs::new();
        let (fast, slow) = (someone(), someone());
        let begin = Instant::now();
        pcs.came(&fast, begin, begin + Duration::from_millis(10), PIECE);
        pcs.came(&slow, begin, begin + Duration::from_secs(1), PIECE);
        let _open: Vec<_> = (0..3).map(|_| pcs.take(fast)).collect();
        let (one, other) = (pcs.wait(&fast), pcs.wait(&slow));
        assert!((one.unwrap() - 0.04).abs() < 1e-6);
        assert!((other.unwrap() - 1.0).abs() < 1e-6);
        assert_eq!(pcs.usual(&slow), Duration::from_secs(1));
        assert_eq!(pcs.usual(&someone()), Duration::ZERO);
        // The clock and the order of two pieces are no reason to fail.
        pcs.came(&fast, begin + Duration::from_secs(9), begin, PIECE);
        assert!(pcs.wait(&fast).unwrap().is_finite());
    }

    #[test]
    fn three_wrong_pieces_shut_a_pc() {
        let pcs = Pcs::new();
        let one = someone();
        for count in 1..=3 {
            assert!(!pcs.is_shut(&one));
            assert_eq!(pcs.wrong(&one), count);
        }
        assert!(pcs.is_shut(&one));
        assert!(!pcs.is_shut(&someone()));
    }

    #[test]
    fn the_upload_has_a_limit() {
        let upload = Upload::new(1 << 20);
        let now = Instant::now();
        let longest = Duration::from_secs(5);
        let second = Duration::from_secs(1);
        let began: Vec<_> = (0..8).map(|_| upload.turn(PIECE, now, longest)).collect();
        for (at, turn) in began.iter().enumerate() {
            let want = (at < 6).then(|| Turn {
                begin: upload.lock().free - second * (6 - at as u32),
                takes: second,
            });
            assert_eq!(turn, &want, "{at}");
        }
        assert!(upload.turn(PIECE, now + second * 3, longest).is_some());
        upload.limit(0);
        let turn = upload.turn(PIECE, now, longest).unwrap();
        assert_eq!((turn.begin, turn.takes), (now, Duration::ZERO));
        upload.limit(1);
        assert!(upload.turn(PIECE, now + second * 60, longest).is_some());
    }
}
