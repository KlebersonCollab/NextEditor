//! The list of members as it is known here, and who may connect because of it.

use std::sync::{Arc, Mutex, MutexGuard};
use std::time::{SystemTime, UNIX_EPOCH};

use chain::{Action, Chain, Change, Hash, Hex, Key, Refusal, SigningKey};
use iroh::RelayUrl;
use serde_json::{Value, json};

use crate::net::Net;
use crate::out::Out;

pub struct Members {
    net: Arc<Net>,
    out: Out,
    key: SigningKey,
    has_door: bool,
    state: Mutex<State>,
}

#[derive(Default)]
struct State {
    network: Option<Hash>,
    relay: Option<RelayUrl>,
    chain: Option<Chain>,
    /// The host said `members`, with changes or without, or this PC was let in.
    is_asked: bool,
    /// The door was asked for news, or did not answer in time. Before that nobody is connected.
    is_ready: bool,
    is_out: bool,
}

impl Members {
    /// `relay` is only used once this PC is in the list, because the relay of a door refuses others.
    pub fn new(
        net: Arc<Net>,
        out: Out,
        key: SigningKey,
        network: Option<Hash>,
        relay: Option<RelayUrl>,
        has_door: bool,
    ) -> Members {
        let state = State {
            network,
            relay,
            is_ready: !has_door,
            ..State::default()
        };
        Members {
            net,
            out,
            key,
            has_door,
            state: Mutex::new(state),
        }
    }

    fn state(&self) -> MutexGuard<'_, State> {
        self.state
            .lock()
            .unwrap_or_else(|broken| broken.into_inner())
    }

    pub fn key(&self) -> &SigningKey {
        &self.key
    }

    pub fn me(&self) -> Key {
        Hex(self.key.verifying_key().to_bytes())
    }

    pub fn network(&self) -> Option<Hash> {
        self.state().network
    }

    pub fn relay(&self) -> Option<RelayUrl> {
        self.state().relay.clone()
    }

    pub fn chain(&self) -> Option<Chain> {
        self.state().chain.clone()
    }

    pub fn is_asked(&self) -> bool {
        self.state().is_asked
    }

    pub fn is_ready(&self) -> bool {
        self.state().is_ready
    }

    pub fn is_out(&self) -> bool {
        self.state().is_out
    }

    /// The changes that the host has. With a door they only count after it was asked for news.
    pub fn take_from_host(&self, changes: Vec<Value>) -> Result<(), &'static str> {
        let changes: Vec<Change> = changes
            .into_iter()
            .map(serde_json::from_value)
            .collect::<Result<_, _>>()
            .map_err(|_| "not-a-change")?;
        let mut state = self.state();
        if state.is_out {
            return Err("taken-out");
        }
        // A host that has lost its list gets the whole one from the door.
        let is_lost = changes.is_empty() && self.has_door && state.network.is_some();
        if !(is_lost && state.chain.is_none()) {
            state.join(&changes).map_err(Refusal::word)?;
        }
        state.is_asked = true;
        if state.is_ready {
            self.serve(&mut state, &[]);
        } else {
            self.net.look.notify_one();
        }
        Ok(())
    }

    /// The list after the door was asked. What is new in it goes to the host, who keeps it.
    pub fn take_from_door(&self, chain: &Chain) -> Result<(), Refusal> {
        let mut state = self.state();
        if state.is_out {
            return Ok(());
        }
        let known = state.chain.as_ref().map_or(0, |one| one.changes().len());
        let new = chain.changes().get(known..).unwrap_or_default();
        if !new.is_empty() {
            state.join(new)?;
        }
        state.is_asked = true;
        let was_ready = std::mem::replace(&mut state.is_ready, true);
        if !was_ready || !new.is_empty() {
            self.serve(&mut state, new);
        }
        Ok(())
    }

    /// Lets the members of the list connect, and says who they are.
    fn serve(&self, state: &mut State, new: &[Change]) {
        let Some(chain) = &state.chain else { return };
        let (team, me) = (chain.team(), self.me());
        self.net.set_members(team.pcs().keys());
        if let Some(relay) = &state.relay
            && team.pcs().contains_key(&me)
        {
            self.net.use_relay(relay);
        }
        let mut told = self.told(chain);
        if !new.is_empty() {
            told["changes"] = json!(new);
        }
        self.out.say(told);
        if self.has_door && team.out().contains(&me) {
            state.is_out = true;
            self.out.say(json!({"is": "taken-out"}));
        }
    }

    /// The door says that this PC is not in the team any more. It is said once.
    pub fn taken_out(&self) {
        let mut state = self.state();
        if !std::mem::replace(&mut state.is_out, true) {
            self.net.set_members(std::iter::empty());
            self.out.say(json!({"is": "taken-out"}));
        }
    }

    /// The network of an invitation. It can be another one as long as no list came.
    pub fn enter(&self, network: Hash, relay: RelayUrl) -> Result<(), &'static str> {
        let mut state = self.state();
        if state.chain.is_some() {
            return Err("already-in");
        }
        state.network = Some(network);
        state.relay = Some(relay);
        Ok(())
    }

    fn told(&self, chain: &Chain) -> Value {
        let team = chain.team();
        let persons: Vec<Value> = team
            .persons()
            .iter()
            .map(|(id, person)| {
                let pcs: Vec<Value> = team
                    .pcs()
                    .iter()
                    .filter(|(_, pc)| pc.person == *id)
                    .map(|(key, pc)| json!({"id": key, "pc": pc.name, "number": pc.number}))
                    .collect();
                json!({"person": id, "name": person.name, "role": person.role.word(), "pcs": pcs})
            })
            .collect();
        json!({
            "is": "members", "network": chain.network(), "number": chain.changes().len(),
            "me": team.pcs().get(&self.me()).map(|pc| &pc.person), "persons": persons,
        })
    }

    pub fn sign(&self, action: Action) -> Result<Change, &'static str> {
        let time = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map_or(0, |time| time.as_secs());
        let state = self.state();
        let change = match (&state.chain, action) {
            (Some(chain), action) => chain.next(&self.key, action, time),
            (None, Action::Make { person, name, pc }) if state.network.is_none() => {
                Chain::make(&self.key, person, name, pc, time)
            }
            (None, _) => return Err("no-members-yet"),
        };
        change.map_err(Refusal::word)
    }
}

impl State {
    fn join(&mut self, changes: &[Change]) -> Result<(), Refusal> {
        match &mut self.chain {
            Some(chain) => {
                chain.join(changes)?;
            }
            None => {
                let chain = Chain::read(changes, self.network)?;
                self.network = Some(chain.network());
                self.chain = Some(chain);
            }
        }
        Ok(())
    }
}
