//! Which piece of one file is asked of which PC. It has no connection and no clock of its own, so
//! each case can be tried.

use std::collections::HashMap;
use std::sync::Arc;
use std::time::{Duration, Instant};

use iroh::EndpointId;

use super::list::Bits;
use super::pace::{Pcs, Slot};

/// The shortest time after which a piece is asked for elsewhere too.
const LATE: Duration = Duration::from_secs(10);
/// The same for the last pieces of a file, when there is nothing else to ask for. It is not zero, or
/// each file of one piece would come twice.
const LAST: Duration = Duration::from_millis(500);

/// How long a PC is left alone that said `slow` or whose stream ended. The last one stays.
const PAUSES: [Duration; 4] = [
    Duration::from_secs(1),
    Duration::from_secs(2),
    Duration::from_secs(4),
    Duration::from_secs(8),
];

/// So many streams may end without a piece, while the PC is on.
const FAILURES: usize = 6;

/// Without anybody who could give a piece it goes on for this time, because a PC may come back.
const NOBODY: Duration = Duration::from_secs(30);
/// Without any piece, although somebody could give one.
const NO_PIECE: Duration = Duration::from_secs(600);

/// How many pieces are looked at to find the one that the fewest others have.
const LOOKED_AT: usize = 64;

/// Why a stream to a PC ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum End {
    /// It does not have this file any more.
    Gone,
    /// Too much is open there.
    Slow,
    /// The stream or the connection broke.
    Lost,
    /// Bytes that are not of this file, or an answer that nobody asked for.
    Wrong,
}

enum State {
    /// Not asked before `again`. `is_slow`: it said that it will give later.
    Waits {
        again: Instant,
        is_slow: bool,
    },
    Asked,
    On,
    /// For this file it is not asked any more.
    Out(End),
}

struct Open {
    since: Instant,
    /// It was given to the others too.
    is_late: bool,
    _slot: Slot,
}

struct Giver {
    id: EndpointId,
    state: State,
    is_relay: bool,
    has: Bits,
    /// Pieces to ask for. Each one that is missing, that nobody was asked for and that this PC has is
    /// in here. Others can be in here too and are taken out when they are seen.
    can: Vec<u32>,
    open: HashMap<u32, Open>,
    pause: Option<Instant>,
    /// How often it said `slow`, and how often it failed, since its last piece.
    slows: usize,
    failures: usize,
    got: u32,
}

impl Giver {
    fn is_on(&self) -> bool {
        matches!(self.state, State::On)
    }
}

pub struct Plan {
    have: Bits,
    givers: Vec<Giver>,
    /// How many PCs were asked for a piece and are not late with it.
    asked: HashMap<u32, u32>,
    random: u64,
    last_piece: Instant,
    last_hope: Instant,
}

fn pause(count: usize) -> Duration {
    PAUSES[count.min(PAUSES.len() - 1)]
}

impl Plan {
    /// `seed` is another one for each file and PC, so two that begin together get different pieces.
    pub fn new(have: Bits, seed: u64, now: Instant) -> Plan {
        Plan {
            have,
            givers: Vec::new(),
            asked: HashMap::new(),
            random: seed,
            last_piece: now,
            last_hope: now,
        }
    }

    /// Splitmix64.
    fn random(&mut self, below: usize) -> usize {
        self.random = self.random.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let mut z = self.random;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        ((z ^ (z >> 31)) % below.max(1) as u64) as usize
    }

    /// These were found on the disk. Before anybody is on.
    pub fn found(&mut self, have: Bits, now: Instant) {
        self.have = have;
        self.last_piece = now;
        self.last_hope = now;
    }

    // Who gives.

    /// A PC that may have the file. One that did not have it is asked again. `None` when there is
    /// nothing new.
    pub fn add(&mut self, id: EndpointId, now: Instant) -> Option<usize> {
        let waits = State::Waits {
            again: now,
            is_slow: false,
        };
        if let Some(at) = self.givers.iter().position(|giver| giver.id == id) {
            let giver = &mut self.givers[at];
            if !matches!(giver.state, State::Out(End::Gone | End::Lost)) {
                return None;
            }
            giver.state = waits;
            giver.failures = 0;
            return Some(at);
        }
        self.givers.push(Giver {
            id,
            state: waits,
            is_relay: false,
            has: Bits::none(self.have.count()),
            can: Vec::new(),
            open: HashMap::new(),
            pause: None,
            slows: 0,
            failures: 0,
            got: 0,
        });
        Some(self.givers.len() - 1)
    }

    /// Those that can be asked for the file now.
    pub fn due(&self, now: Instant) -> Vec<(usize, EndpointId)> {
        let is_due =
            |giver: &Giver| matches!(giver.state, State::Waits { again, .. } if again <= now);
        let givers = self.givers.iter().enumerate();
        givers
            .filter(|(_, giver)| is_due(giver))
            .map(|(at, giver)| (at, giver.id))
            .collect()
    }

    pub fn ask(&mut self, at: usize) {
        self.givers[at].state = State::Asked;
    }

    /// It is off, which is no failure.
    pub fn is_off(&mut self, at: usize, now: Instant) {
        self.givers[at].state = State::Waits {
            again: now + PAUSES[0],
            is_slow: false,
        };
    }

    pub fn shut(&mut self, at: usize) {
        self.givers[at].state = State::Out(End::Wrong);
    }

    /// Its list is right and it has these pieces.
    pub fn began(&mut self, at: usize, has: Bits, is_relay: bool) {
        let mut can = has.more_than(&self.have);
        can.retain(|piece| !self.asked.contains_key(piece));
        for last in (1..can.len()).rev() {
            let other = self.random(last + 1);
            can.swap(last, other);
        }
        let giver = &mut self.givers[at];
        giver.state = State::On;
        giver.is_relay = is_relay;
        giver.has = has;
        giver.can = can;
        giver.pause = None;
    }

    /// A connection often begins through the server and becomes direct.
    pub fn way(&mut self, at: usize, is_relay: bool) {
        self.givers[at].is_relay = is_relay;
    }

    pub fn has(&mut self, at: usize, piece: u32) {
        if self.givers[at].has.set(piece)
            && !self.have.has(piece)
            && !self.asked.contains_key(&piece)
        {
            self.put_in(at, piece);
        }
    }

    pub fn ended(&mut self, at: usize, end: End, now: Instant) {
        let giver = &mut self.givers[at];
        giver.can = Vec::new();
        let open: Vec<(u32, Open)> = giver.open.drain().collect();
        giver.state = match end {
            End::Gone | End::Wrong => State::Out(end),
            End::Slow => {
                giver.slows += 1;
                State::Waits {
                    again: now + pause(giver.slows - 1),
                    is_slow: true,
                }
            }
            End::Lost => {
                giver.failures += 1;
                if giver.failures >= FAILURES {
                    State::Out(end)
                } else {
                    State::Waits {
                        again: now + pause(giver.failures - 1),
                        is_slow: false,
                    }
                }
            }
        };
        for (piece, open) in open {
            self.let_go(piece, open.is_late);
        }
    }

    // The pieces.

    /// Puts a piece anywhere into those that a PC can be asked for.
    fn put_in(&mut self, at: usize, piece: u32) {
        let place = self.random(self.givers[at].can.len() + 1);
        let can = &mut self.givers[at].can;
        can.push(piece);
        let last = can.len() - 1;
        can.swap(place, last);
    }

    /// Somebody who was asked does not bring this piece, or is late.
    fn let_go(&mut self, piece: u32, was_late: bool) {
        if was_late {
            return;
        }
        if let Some(count) = self.asked.get_mut(&piece) {
            *count -= 1;
            if *count > 0 {
                return;
            }
            self.asked.remove(&piece);
        }
        if self.have.has(piece) {
            return;
        }
        for at in 0..self.givers.len() {
            let giver = &self.givers[at];
            if giver.is_on() && giver.has.has(piece) && !giver.open.contains_key(&piece) {
                self.put_in(at, piece);
            }
        }
    }

    /// The next question, when somebody has a place for one more. It counts as asked.
    pub fn next(&mut self, pcs: &Arc<Pcs>, now: Instant) -> Option<(usize, u32)> {
        let mut free: Vec<(bool, f64, usize)> = Vec::new();
        for (at, giver) in self.givers.iter_mut().enumerate() {
            if giver.pause.is_some_and(|until| until <= now) {
                giver.pause = None;
            }
            if giver.is_on()
                && giver.pause.is_none()
                && let Some(wait) = pcs.wait(&giver.id)
            {
                free.push((giver.is_relay, wait, at));
            }
        }
        // The direct ones first, and then who is the soonest.
        free.sort_by(|a, b| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1)));
        for (_, _, at) in free {
            let found = self.pick(at).or_else(|| self.pick_last(at, pcs, now));
            if let Some(piece) = found {
                let Some(slot) = pcs.take(self.givers[at].id) else {
                    // Another file took the last place in this moment.
                    if !self.asked.contains_key(&piece) {
                        self.put_in(at, piece);
                    }
                    continue;
                };
                *self.asked.entry(piece).or_default() += 1;
                let open = Open {
                    since: now,
                    is_late: false,
                    _slot: slot,
                };
                self.givers[at].open.insert(piece, open);
                return Some((at, piece));
            }
        }
        None
    }

    /// A piece that nobody was asked for: of some, the one that the fewest others have. So a PC that
    /// has the whole file sends each piece about once, and the others give it to each other.
    fn pick(&mut self, at: usize) -> Option<u32> {
        let mut can = std::mem::take(&mut self.givers[at].can);
        let mut best: Option<(usize, usize)> = None;
        let mut place = can.len();
        let mut left = LOOKED_AT;
        while place > 0 && left > 0 {
            place -= 1;
            let piece = can[place];
            if self.have.has(piece) || self.asked.contains_key(&piece) {
                // The last one takes its place. It was looked at before.
                can.swap_remove(place);
                if let Some((_, best)) = &mut best
                    && *best == can.len()
                {
                    *best = place;
                }
                continue;
            }
            left -= 1;
            let others = self
                .givers
                .iter()
                .enumerate()
                .filter(|(other, giver)| *other != at && giver.is_on() && giver.has.has(piece));
            let (mut count, mut is_direct) = (0, false);
            for (_, other) in others {
                count += 1;
                is_direct |=
                    !other.is_relay && other.pause.is_none() && !other.open.contains_key(&piece);
            }
            // The server is only for what comes no other way.
            if self.givers[at].is_relay && is_direct {
                continue;
            }
            if best.is_none_or(|(fewest, _)| count < fewest) {
                best = Some((count, place));
            }
        }
        let piece = best.map(|(_, place)| can.swap_remove(place));
        self.givers[at].can = can;
        piece
    }

    /// There is nothing else to ask this PC for: a piece that another one takes too long for.
    fn pick_last(&self, at: usize, pcs: &Pcs, now: Instant) -> Option<u32> {
        let giver = &self.givers[at];
        let mut oldest: Option<(Instant, u32)> = None;
        for other in &self.givers {
            let limit = (pcs.usual(&other.id) * 2).max(LAST);
            for (piece, open) in &other.open {
                if now.saturating_duration_since(open.since) >= limit
                    && self.asked.get(piece).is_some_and(|count| *count < 2)
                    && giver.has.has(*piece)
                    && !giver.open.contains_key(piece)
                    && !self.have.has(*piece)
                    && oldest.is_none_or(|(since, _)| open.since < since)
                {
                    oldest = Some((open.since, *piece));
                }
            }
        }
        oldest.map(|(_, piece)| piece)
    }

    /// A piece is here, checked and written. False when it was here before.
    pub fn came(&mut self, at: usize, piece: u32, size: usize, pcs: &Pcs, now: Instant) -> bool {
        let giver = &mut self.givers[at];
        giver.slows = 0;
        giver.failures = 0;
        let open = giver.open.remove(&piece);
        if let Some(open) = &open {
            pcs.came(&giver.id, open.since, now, size);
        }
        let is_new = self.have.set(piece);
        if is_new {
            self.givers[at].got += 1;
            self.last_piece = now;
        }
        if let Some(open) = open {
            self.let_go(piece, open.is_late);
        }
        is_new
    }

    /// Too much is open there for this piece.
    pub fn slow(&mut self, at: usize, piece: u32, now: Instant) {
        let giver = &mut self.givers[at];
        giver.pause = Some(now + pause(giver.slows));
        giver.slows += 1;
        if let Some(open) = giver.open.remove(&piece) {
            self.let_go(piece, open.is_late);
        }
    }

    /// Pieces that take too long are for the others too.
    pub fn look_for_late(&mut self, pcs: &Pcs, now: Instant) {
        for at in 0..self.givers.len() {
            let limit = (pcs.usual(&self.givers[at].id) * 3).max(LATE);
            let late: Vec<u32> = self.givers[at]
                .open
                .iter()
                .filter(|(_, open)| {
                    !open.is_late && now.saturating_duration_since(open.since) >= limit
                })
                .map(|(piece, _)| *piece)
                .collect();
            for piece in late {
                // It stays open there, so its place is not free and it can still be the first.
                if let Some(open) = self.givers[at].open.get_mut(&piece) {
                    open.is_late = true;
                }
                self.let_go(piece, false);
            }
        }
    }

    pub fn have(&self) -> &Bits {
        &self.have
    }

    /// Who brought how many pieces.
    pub fn shares(&self) -> impl Iterator<Item = (EndpointId, u32)> {
        self.givers.iter().map(|giver| (giver.id, giver.got))
    }

    /// Whether it makes no sense to go on, and why.
    pub fn is_hopeless(&mut self, now: Instant) -> Option<&'static str> {
        if self
            .givers
            .iter()
            .all(|giver| matches!(giver.state, State::Out(_)))
        {
            return Some("nobody-has-it");
        }
        let is_hope = self.givers.iter().any(|giver| match giver.state {
            State::Asked => true,
            State::Waits { is_slow, .. } => is_slow,
            State::On => !giver.can.is_empty() || !giver.open.is_empty() || giver.pause.is_some(),
            State::Out(_) => false,
        });
        if is_hope {
            self.last_hope = now;
        }
        let since = |moment| now.saturating_duration_since(moment);
        (since(self.last_hope) >= NOBODY || since(self.last_piece) >= NO_PIECE)
            .then_some("nobody-gives")
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Some PCs, and a clock that goes on when a test says so.
    struct Try {
        plan: Plan,
        pcs: Arc<Pcs>,
        now: Instant,
    }

    impl Try {
        fn new(count: u32, pcs: usize) -> Try {
            let now = Instant::now();
            let mut plan = Plan::new(Bits::none(count), 7, now);
            for at in 0..pcs {
                let id = iroh::SecretKey::generate().public();
                assert_eq!(plan.add(id, now), Some(at));
                assert_eq!(plan.add(id, now), None);
            }
            let pcs = Pcs::new();
            Try { plan, pcs, now }
        }

        fn began(&mut self, at: usize, has: impl Iterator<Item = u32>) {
            let mut bits = Bits::none(self.plan.have.count());
            for piece in has {
                bits.set(piece);
            }
            self.plan.ask(at);
            self.plan.began(at, bits, false);
        }

        fn later(&mut self, seconds: f64) {
            self.now += Duration::from_secs_f64(seconds);
        }

        /// All that is asked now.
        fn asks(&mut self) -> Vec<(usize, u32)> {
            std::iter::from_fn(|| self.plan.next(&self.pcs, self.now)).collect()
        }

        fn came(&mut self, at: usize, piece: u32) -> bool {
            self.plan.came(at, piece, 1 << 20, &self.pcs, self.now)
        }

        fn due(&self) -> Vec<usize> {
            self.plan.due(self.now).iter().map(|(at, _)| *at).collect()
        }
    }

    #[test]
    fn the_server_is_only_for_what_comes_no_other_way() {
        let mut one = Try::new(20, 2);
        one.began(0, 0..20);
        one.plan.way(0, true);
        one.began(1, 0..19);
        let asks = one.asks();
        assert_eq!(asks.iter().filter(|(at, _)| *at == 1).count(), 4);
        let by_server: Vec<u32> = asks
            .iter()
            .filter(|ask| ask.0 == 0)
            .map(|ask| ask.1)
            .collect();
        assert_eq!(by_server, [19]);
        one.plan.ended(1, End::Lost, one.now);
        assert_eq!(one.asks().len(), 3);
    }

    #[test]
    fn the_last_pieces_are_asked_of_another_one_too() {
        let mut one = Try::new(1, 3);
        for at in 0..3 {
            one.began(at, 0..1);
        }
        let first = one.asks();
        assert_eq!(first.len(), 1);
        one.later(0.4);
        assert_eq!(one.asks(), []);
        one.later(0.2);
        let second = one.asks();
        assert_eq!(second.len(), 1);
        assert_ne!(first[0].0, second[0].0);
        // Two are enough.
        one.later(5.0);
        assert_eq!(one.asks(), []);
        assert!(one.came(second[0].0, 0));
        assert!(!one.came(first[0].0, 0));
        assert_eq!(one.plan.shares().map(|(_, got)| got).sum::<u32>(), 1);
        assert!(one.plan.have().is_whole());
    }

    #[test]
    fn late_pieces_are_free_for_others() {
        let mut one = Try::new(40, 2);
        one.began(0, 0..40);
        let open = one.asks();
        assert_eq!(open.len(), 4);
        one.later(9.9);
        one.plan.look_for_late(&one.pcs, one.now);
        assert_eq!(one.plan.asked.len(), 4);
        one.later(0.2);
        one.plan.look_for_late(&one.pcs, one.now);
        assert_eq!(one.plan.asked.len(), 0);
        // Its places are not free, and who comes now can be asked for all.
        assert_eq!(one.asks(), []);
        one.began(1, 0..40);
        for _ in 0..10 {
            for (at, piece) in one.asks() {
                assert_eq!(at, 1);
                one.came(at, piece);
            }
        }
        assert!(one.plan.have().is_whole());

        // A PC that is always slow gets three times its usual time.
        let mut one = Try::new(40, 1);
        one.began(0, 0..40);
        let open = one.asks();
        one.later(20.0);
        one.came(0, open[0].1);
        one.asks();
        one.later(30.0);
        one.plan.look_for_late(&one.pcs, one.now);
        assert_eq!(one.plan.asked.len(), 4, "the usual time is 20 s");
        one.later(31.0);
        one.plan.look_for_late(&one.pcs, one.now);
        assert_eq!(one.plan.asked.len(), 0);
    }

    #[test]
    fn slow_is_a_pause_that_grows() {
        let mut one = Try::new(1, 1);
        one.began(0, 0..1);
        for pause in [1.0, 2.0, 4.0, 8.0, 8.0] {
            assert_eq!(one.asks(), [(0, 0)]);
            one.plan.slow(0, 0, one.now);
            one.later(pause - 0.1);
            assert_eq!(one.asks(), []);
            one.later(0.1);
        }
        // For the whole file.
        one.plan.ended(0, End::Slow, one.now);
        assert!(one.due().is_empty());
        one.later(8.0);
        assert_eq!(one.due(), [0]);
    }

    #[test]
    fn who_is_not_asked_again() {
        let mut one = Try::new(2, 3);
        assert_eq!(one.due(), [0, 1, 2]);
        one.plan.ended(0, End::Gone, one.now);
        one.plan.ended(1, End::Wrong, one.now);
        for _ in 0..FAILURES {
            assert_eq!(one.plan.is_hopeless(one.now), None);
            one.later(5.0);
            one.plan.ended(2, End::Lost, one.now);
        }
        one.later(60.0);
        assert!(one.due().is_empty());
        assert_eq!(one.plan.is_hopeless(one.now), Some("nobody-has-it"));
        // It may have the file now. Who lied does not get a second time.
        let ids: Vec<EndpointId> = one.plan.givers.iter().map(|giver| giver.id).collect();
        assert_eq!(one.plan.add(ids[1], one.now), None);
        assert_eq!(one.plan.add(ids[0], one.now), Some(0));
        assert_eq!(one.plan.add(ids[2], one.now), Some(2));
        assert_eq!(one.due(), [0, 2]);
    }

    #[test]
    fn when_it_makes_no_sense_to_go_on() {
        let mut one = Try::new(5, 1);
        for _ in 0..29 {
            one.plan.is_off(0, one.now);
            one.later(1.0);
            assert_eq!(one.plan.is_hopeless(one.now), None);
        }
        one.later(1.0);
        assert_eq!(one.plan.is_hopeless(one.now), Some("nobody-gives"));
        // One that says `slow` is a hope, but not for ever.
        for _ in 0..59 {
            one.plan.ended(0, End::Slow, one.now);
            assert!(
                one.now - one.plan.last_piece >= NO_PIECE
                    || one.plan.is_hopeless(one.now).is_none()
            );
            one.later(10.0);
        }
        assert_eq!(one.plan.is_hopeless(one.now), Some("nobody-gives"));
    }

    #[test]
    fn what_few_have_comes_first() {
        let mut one = Try::new(60, 3);
        one.began(1, 0..50);
        one.began(2, 0..40);
        // All the places of these two are in use by another file.
        let ids = [one.plan.givers[1].id, one.plan.givers[2].id];
        let _places: Vec<_> = (0..8).map(|at| one.pcs.take(ids[at % 2])).collect();
        one.began(0, 0..60);
        let mut came = Vec::new();
        while let Some((at, piece)) = one.plan.next(&one.pcs, one.now) {
            one.came(at, piece);
            came.push(piece);
        }
        came[..10].sort_unstable();
        assert_eq!(came[..10], (50..60).collect::<Vec<u32>>());
        came[10..20].sort_unstable();
        assert_eq!(came[10..20], (40..50).collect::<Vec<u32>>());
        assert_eq!(came.len(), 60);
    }

    /// Anything happens in any order. The first PC has all and is only sometimes off.
    #[test]
    fn it_always_ends_whole() {
        for run in 0..300 {
            let mut one = Try::new(1 + run % 90, 5);
            one.plan.random = run.into();
            let mut dice = Plan::new(Bits::none(0), u64::from(run) + 1000, one.now);
            let mut open: Vec<(usize, u32)> = Vec::new();
            let mut steps = 0;
            while !one.plan.have().is_whole() {
                steps += 1;
                assert!(steps < 20_000, "run {run}");
                one.later(dice.random(30) as f64 / 10.0);
                let now = one.now;
                one.plan.look_for_late(&one.pcs, now);
                for at in one.due() {
                    if dice.random(3) == 0 {
                        one.plan.is_off(at, now);
                    } else {
                        one.plan.ask(at);
                    }
                }
                let at = dice.random(5);
                let is_asked = matches!(one.plan.givers[at].state, State::Asked);
                let is_on = one.plan.givers[at].is_on();
                match dice.random(10) {
                    0..5 if is_asked => {
                        let count = one.plan.have().count();
                        let most = if at == 0 { 1 } else { 2 };
                        let has: Vec<u32> = (0..count).filter(|_| dice.random(most) == 0).collect();
                        one.began(at, has.into_iter());
                        one.plan.way(at, dice.random(2) == 0);
                    }
                    0..3 if is_on => {
                        let piece = dice.random(one.plan.have().count() as usize + 2) as u32;
                        one.plan.has(at, piece);
                    }
                    3 if is_on || is_asked => {
                        let ends = [End::Slow, End::Lost, End::Gone, End::Wrong];
                        let many = if at == 0 { 1 } else { 4 };
                        one.plan.ended(at, ends[dice.random(many)], now);
                        open.retain(|(other, _)| *other != at);
                    }
                    _ => {}
                }
                for (at, piece) in one.asks() {
                    assert!(one.plan.givers[at].has.has(piece) && !one.plan.have().has(piece));
                    assert!(!open.contains(&(at, piece)), "asked twice");
                    open.push((at, piece));
                }
                let mut left = Vec::new();
                for (at, piece) in open {
                    match dice.random(4) {
                        0 | 1 => {
                            let is_new = !one.plan.have().has(piece);
                            assert_eq!(one.came(at, piece), is_new);
                        }
                        2 => one.plan.slow(at, piece, now),
                        _ => left.push((at, piece)),
                    }
                }
                open = left;
                assert!(one.pcs_open() == open.len());
                for giver in one.plan.givers.iter().filter(|giver| giver.is_on()) {
                    for piece in giver.has.more_than(one.plan.have()) {
                        let is_known =
                            one.plan.asked.contains_key(&piece) || giver.can.contains(&piece);
                        assert!(
                            is_known || giver.open.contains_key(&piece),
                            "run {run}: lost"
                        );
                    }
                }
            }
        }
    }

    impl Try {
        fn pcs_open(&self) -> usize {
            self.plan.givers.iter().map(|giver| giver.open.len()).sum()
        }
    }
}
