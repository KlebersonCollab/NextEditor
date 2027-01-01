use std::collections::{HashMap, HashSet, VecDeque};
use std::net::IpAddr;
use std::sync::{Mutex, MutexGuard, PoisonError};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use chain::{Chain, Hash, Key, Signature};
use door_talk::{
    Ask, CLOCK, Changes, Code, GetInvitation, Kept, Knocked, LookKnock, MAX_CHANGES_AT_ONCE, Make,
    MayEnter, No, OpenKnocks, PutKnock, SealedInvitation, Signed,
};
use serde::{Deserialize, Serialize};
use tokio::sync::Notify;

use crate::network::{Network, Took, Why};
use crate::often::{House, Often};
use crate::store::{Store, new_password};
use crate::{Failure, say};

/// Who has the password can fill this many, and no disk.
const NETWORKS: usize = 20;
const HOUR: Duration = Duration::from_secs(60 * 60);
const MINUTE: Duration = Duration::from_secs(60);

/// The answer of the door: the status of HTTP, and the JSON.
pub type Answer = (u16, Vec<u8>);

pub struct Door {
    state: Mutex<State>,
    /// When the door began, by the clock of the server and by one that never goes back. Asks that
    /// were signed before are refused, because the door does not know any more which ones it saw.
    began: u64,
    since: Instant,
    /// Somebody was taken out, so the relay has to look again who is connected.
    pub taken_out: Notify,
}

struct State {
    store: Store,
    networks: HashMap<Hash, Network>,
    asks: Often,
    knocks: Often,
    passwords: Often,
    seen: Seen,
}

/// The signed asks of the last two minutes, so that none counts twice.
#[derive(Default)]
struct Seen {
    signs: HashSet<Signature>,
    order: VecDeque<(u64, Signature)>,
}

impl Seen {
    fn is_new(&mut self, sign: Signature, now: u64) -> bool {
        while let Some((time, old)) = self.order.front()
            && time + 2 * CLOCK < now
        {
            self.signs.remove(old);
            self.order.pop_front();
        }
        let is_new = self.signs.insert(sign);
        if is_new {
            self.order.push_back((now, sign));
        }
        is_new
    }
}

fn no(why: &str) -> No {
    No {
        why: why.into(),
        time: None,
        again: None,
        last: None,
    }
}

fn too_often(again: u64) -> No {
    No {
        again: Some(again),
        ..no("too-often")
    }
}

fn read<'a, T: Deserialize<'a>>(body: &'a [u8]) -> Result<T, No> {
    // Why it cannot be read is not said, because what was sent can be a secret.
    serde_json::from_slice(body).map_err(|_| no("bad-ask"))
}

fn write(answer: &impl Serialize) -> Result<Vec<u8>, No> {
    serde_json::to_vec(answer).map_err(|_| no("not-kept"))
}

/// The clock of the server.
fn wall() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |time| time.as_secs())
}

/// The first letters of a name or key. Nothing else of a network is in the log.
fn short(hash: &Hash) -> String {
    hash.to_string()[..8].into()
}

impl State {
    /// Does something with a network and keeps it. When the disk does not take it, nothing changed.
    fn keep<T>(
        &mut self,
        network: &Hash,
        what: impl FnOnce(&mut Network) -> Result<T, Why>,
    ) -> Result<T, No> {
        let ours = self
            .networks
            .get_mut(network)
            .ok_or_else(|| no("no-such-network"))?;
        let mut next = ours.clone();
        let last = ours.last();
        let done = what(&mut next).map_err(|why| match why {
            Why::Word(word) => no(word),
            Why::Number(word) => No {
                last: Some(last),
                ..no(word)
            },
        })?;
        self.store.put(&next).map_err(|why| {
            say!("network {}: could not be written: {why}", short(network));
            no("not-kept")
        })?;
        *ours = next;
        Ok(done)
    }

    fn of_code(&self, code: &Hash, now: u64) -> Option<&Network> {
        let mut networks = self.networks.values();
        networks.find(|one| one.invitation(code, now).is_some())
    }
}

impl Door {
    pub fn open(store: Store) -> Result<Door, Failure> {
        let networks = store.networks()?;
        for network in &networks {
            say!(
                "network {}: {} changes, {} computers",
                short(&network.chain.network()),
                network.last(),
                network.chain.team().pcs().len()
            );
        }
        let taken_out = Notify::new();
        if store.does_relay_wait() {
            taken_out.notify_one();
        }
        Ok(Door {
            state: Mutex::new(State {
                store,
                networks: networks
                    .into_iter()
                    .map(|network| (network.chain.network(), network))
                    .collect(),
                asks: Often::new(120, MINUTE),
                knocks: Often::new(5, HOUR),
                passwords: Often::new(10, HOUR),
                seen: Seen::default(),
            }),
            began: wall(),
            since: Instant::now(),
            taken_out,
        })
    }

    fn state(&self) -> MutexGuard<'_, State> {
        self.state.lock().unwrap_or_else(PoisonError::into_inner)
    }

    /// The clock that the signed asks are measured by.
    fn now(&self) -> u64 {
        self.began + self.since.elapsed().as_secs()
    }

    /// One ask of a computer. It writes files, so it is not for a thread of the connections.
    pub fn answer(&self, what: &str, body: &[u8], from: IpAddr) -> Answer {
        let house = House::of(from);
        let said = self.is_too_often(house).and_then(|()| match what {
            "/ask" => self.ask(&read(body)?),
            "/make" => self.make(read(body)?, house),
            "/invitation" => self.invitation(&read(body)?),
            "/knock" => self.knock(read(body)?, house),
            "/look" => self.look(&read(body)?),
            _ => Err(no("bad-ask")),
        });
        match said {
            Ok(text) => (200, text),
            Err(no) => {
                let status = match no.why.as_str() {
                    "bad-ask" => 400,
                    "too-often" => 429,
                    "not-kept" => 500,
                    _ => 403,
                };
                (status, write(&no).unwrap_or_default())
            }
        }
    }

    fn is_too_often(&self, house: House) -> Result<(), No> {
        let mut state = self.state();
        let now = Instant::now();
        if let Some(again) = state.asks.wait(house, now) {
            return Err(too_often(again));
        }
        state.asks.add(house, now);
        Ok(())
    }

    /// May this key connect to the relay? The key is as the relay writes it.
    pub fn may_use_relay(&self, key: &str) -> bool {
        Key::read(key).is_some_and(|key| {
            let state = self.state();
            let mut networks = state.networks.values();
            networks.any(|one| one.chain.team().pcs().contains_key(&key))
        })
    }

    pub fn restart_relay(&self) {
        match self.state().store.restart_relay() {
            Ok(()) => say!("the relay has to start again"),
            Err(why) => say!("the relay could not be told to start again: {why}"),
        }
    }

    fn make(&self, make: Make, house: House) -> Result<Vec<u8>, No> {
        let mut state = self.state();
        let now = Instant::now();
        if let Some(again) = state.passwords.wait(house, now) {
            return Err(too_often(again));
        }
        let known = state.store.password().map_err(|why| {
            say!("{why}");
            no("not-kept")
        })?;
        // Two hashes are compared, so how long it takes says nothing about the password.
        let is_right = known.is_some() && Code::read(&make.password).map(|one| one.name()) == known;
        if !is_right {
            state.passwords.add(house, now);
            say!("a wrong password");
            return Err(no("wrong-password"));
        }
        let chain = Chain::read(&[make.change], None).map_err(|refusal| no(refusal.word()))?;
        let network = chain.network();
        if let Some(known) = state.networks.get(&network) {
            return write(&Kept { last: known.last() });
        }
        if state.networks.len() >= NETWORKS {
            return Err(no("too-many-networks"));
        }
        let made = Network { chain, code: None };
        state.store.put(&made).map_err(|why| {
            say!("network {}: could not be written: {why}", short(&network));
            no("not-kept")
        })?;
        state.networks.insert(network, made);
        say!("network {}: made", short(&network));
        write(&Kept { last: 1 })
    }

    fn invitation(&self, ask: &GetInvitation) -> Result<Vec<u8>, No> {
        let state = self.state();
        let now = wall();
        let network = state.of_code(&ask.code, now);
        let sealed = network
            .and_then(|network| network.invitation(&ask.code, now))
            .ok_or_else(|| no("no-such-code"))?;
        write(&SealedInvitation {
            sealed: sealed.clone(),
        })
    }

    fn knock(&self, ask: PutKnock, house: House) -> Result<Vec<u8>, No> {
        let mut state = self.state();
        let (now, wall) = (Instant::now(), wall());
        let network = state
            .of_code(&ask.code, wall)
            .ok_or_else(|| no("no-such-code"))?;
        let knock = ask.sealed.hash();
        if network.look(&knock).is_none() {
            let name = network.chain.network();
            if let Some(again) = state.knocks.wait(house, now) {
                return Err(too_often(again));
            }
            state.keep(&name, |network| {
                network.forget_old(wall);
                network.knock(ask.sealed, wall)
            })?;
            state.knocks.add(house, now);
            say!("network {}: somebody knocks", short(&name));
        }
        write(&Knocked { knock })
    }

    fn look(&self, ask: &LookKnock) -> Result<Vec<u8>, No> {
        let state = self.state();
        let is = state
            .networks
            .values()
            .find_map(|network| network.look(&ask.knock))
            .ok_or_else(|| no("gone"))?;
        write(&MayEnter { is })
    }

    /// An ask of a computer of the list. Who was taken out learns that, and nothing more.
    fn ask(&self, signed: &Signed) -> Result<Vec<u8>, No> {
        let now = self.now();
        // A clock that was ahead could sign until CLOCK after the start of this door for the one
        // before it. So the first minute is signed with a time that no door took before.
        let first = self.began + CLOCK + 1;
        if signed.time.abs_diff(now) > CLOCK || signed.time < first {
            return Err(No {
                time: Some(now.max(first)),
                ..no("clock")
            });
        }
        if !signed.is_signed() {
            return Err(no("bad-sign"));
        }
        let ask: Ask = read(signed.ask.as_bytes())?;
        let mut guard = self.state();
        let state = &mut *guard;
        let name = signed.network;
        let network = state
            .networks
            .get_mut(&name)
            .ok_or_else(|| no("no-such-network"))?;
        let team = network.chain.team();
        if team.out().contains(&signed.by) {
            return Err(no("taken-out"));
        }
        if !team.pcs().contains_key(&signed.by) {
            return Err(no("not-a-member"));
        }
        if !state.seen.is_new(signed.sign, now) {
            return Err(no("said-twice"));
        }
        let wall = wall();
        network.forget_old(wall);
        let is_over_members = network.is_over_members(&signed.by);
        let last = network.last();
        match ask {
            Ask::Chain { after } => {
                let changes = network.chain.changes();
                let start = usize::try_from(after).map_or(changes.len(), |n| n.min(changes.len()));
                let end = changes.len().min(start + MAX_CHANGES_AT_ONCE);
                return write(&Changes {
                    last,
                    changes: changes[start..end].to_vec(),
                });
            }
            Ask::Change { change } => {
                let word = change.action.word();
                let number = change.number;
                let took = state.keep(&name, |network| network.take(change))?;
                let Took::New(out) = took else {
                    return write(&Kept { last });
                };
                say!("network {}: change {number}, {word}", short(&name));
                let networks = &state.networks;
                let is_out = |key: &Key| {
                    let mut networks = networks.values();
                    !networks.any(|one| one.chain.team().pcs().contains_key(key))
                };
                if out.iter().any(is_out) {
                    if let Err(why) = state.store.relay_waits() {
                        say!("that the relay has to start again could not be written: {why}");
                    }
                    self.taken_out.notify_one();
                }
                return write(&Kept { last: number });
            }
            _ if !is_over_members => return Err(no("no-right")),
            Ask::Knocks => {
                return write(&OpenKnocks {
                    knocks: network.waiting(),
                });
            }
            Ask::Code {
                name: code,
                sealed: invitation,
            } => {
                let mut others = state.networks.iter();
                if others.any(|(id, one)| {
                    *id != name && one.code.as_ref().is_some_and(|c| c.name == code)
                }) {
                    return Err(no("code-is-known"));
                }
                state.keep(&name, |network| {
                    network.put_code(code, invitation, wall);
                    Ok(())
                })?;
                say!("network {}: a code", short(&name));
            }
            Ask::NoCode => {
                state.keep(&name, |network| {
                    network.code = None;
                    Ok(())
                })?;
                say!("network {}: no code any more", short(&name));
            }
            Ask::Answer { knock, yes } => {
                state.keep(&name, |network| network.answer(&knock, yes))?;
                say!("network {}: a knock was answered", short(&name));
            }
        }
        write(&Kept { last })
    }
}

/// Opens the store, and makes the password when there is none.
pub fn open(folder: &std::path::Path) -> Result<Door, Failure> {
    let store = Store::open(folder)?;
    if store.password()?.is_none() {
        println!("password: {}", new_password(folder)?);
    }
    Door::open(store)
}
