//! The list of members of a team: small changes, each one signed and each one with the hash of the
//! one before. The first change makes the network, and its hash is the name of the network.
//!
//! A change counts when its signer had the right to it in the list just before it.

mod change;
mod hex;
mod record;
mod refusal;
mod team;

pub use change::{Action, Change, MAX_NAME, MAX_PC, MAX_PERSON, is_key, is_name};
pub use ed25519_dalek::SigningKey;
pub use hex::{Bytes, Hash, Hex, Key, Signature};
pub use record::{is_record_of, sign_record};
pub use refusal::Refusal;
pub use team::{Pc, Person, Role, Team};

/// The changes that one network may have.
pub const MAX_CHANGES: usize = 10_000;

/// A list that was checked from its first change to its last.
#[derive(Clone, Debug)]
pub struct Chain {
    changes: Vec<Change>,
    network: Hash,
    last: Hash,
    team: Team,
}

impl Chain {
    /// The first change of a new network. Who signs it is the owner.
    pub fn make(
        key: &SigningKey,
        person: String,
        name: String,
        pc: String,
        time: u64,
    ) -> Result<Change, Refusal> {
        let action = Action::Make { person, name, pc };
        let change = Change::sign(key, 1, Hex([0; 32]), action, time);
        Chain::read(std::slice::from_ref(&change), None)?;
        Ok(change)
    }

    /// Checks a whole chain. With `network`, it has to be the chain of that network.
    pub fn read(changes: &[Change], network: Option<Hash>) -> Result<Chain, Refusal> {
        let (first, rest) = changes.split_first().ok_or(Refusal::Nothing)?;
        if first.number != 1 {
            return Err(Refusal::MissingNumber);
        }
        let hash = first.hash();
        if network.is_some_and(|network| network != hash) {
            return Err(Refusal::OtherNetwork);
        }
        if first.before != Hex([0; 32]) {
            return Err(Refusal::OtherBefore);
        }
        first.check()?;
        let mut chain = Chain {
            changes: vec![first.clone()],
            network: hash,
            last: hash,
            team: Team::make(first)?,
        };
        for change in rest {
            chain.push(change)?;
        }
        Ok(chain)
    }

    /// Takes what somebody else says is the chain, or its end: it may begin at any number up to the
    /// one after our last. It has to have all that is known here, and nothing different. Gives the
    /// count of new changes. After a refusal the list is as it was.
    pub fn join(&mut self, changes: &[Change]) -> Result<usize, Refusal> {
        let first = changes.first().ok_or(Refusal::Nothing)?.number;
        let known = self.changes.len();
        let start = usize::try_from(first)
            .ok()
            .and_then(|first| first.checked_sub(1))
            .filter(|start| *start <= known)
            .ok_or(Refusal::MissingNumber)?;
        let (old, new) = changes.split_at(changes.len().min(known - start));
        for (ours, theirs) in self.changes[start..].iter().zip(old) {
            if ours.signed_bytes() != theirs.signed_bytes() {
                return Err(Refusal::Different);
            }
        }
        if start + changes.len() < known {
            return Err(Refusal::Older);
        }
        if !new.is_empty() {
            let mut next = self.clone();
            for change in new {
                next.push(change)?;
            }
            *self = next;
        }
        Ok(new.len())
    }

    /// Signs the change that comes next, when `key` has the right to it. It is not in the list yet:
    /// two owners can write one at once, and only one of the two gets the number.
    pub fn next(&self, key: &SigningKey, action: Action, time: u64) -> Result<Change, Refusal> {
        let number = self.changes.len() as u64 + 1;
        let change = Change::sign(key, number, self.last, action, time);
        let mut team = self.team.clone();
        self.check_next(&change)?;
        team.apply(&change)?;
        Ok(change)
    }

    fn check_next(&self, change: &Change) -> Result<(), Refusal> {
        if self.changes.len() >= MAX_CHANGES {
            return Err(Refusal::TooMany);
        }
        if change.number != self.changes.len() as u64 + 1 {
            return Err(Refusal::MissingNumber);
        }
        if change.before != self.last {
            return Err(Refusal::OtherBefore);
        }
        change.check()
    }

    fn push(&mut self, change: &Change) -> Result<(), Refusal> {
        self.check_next(change)?;
        self.team.apply(change)?;
        self.last = change.hash();
        self.changes.push(change.clone());
        Ok(())
    }

    pub fn network(&self) -> Hash {
        self.network
    }

    /// The hash of the last change.
    pub fn last(&self) -> Hash {
        self.last
    }

    pub fn changes(&self) -> &[Change] {
        &self.changes
    }

    pub fn team(&self) -> &Team {
        &self.team
    }
}
