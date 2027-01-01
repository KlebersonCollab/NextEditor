use chain::{Chain, Change, Hash, Key, Role};
use door_talk::{Answered, OpenKnock, Sealed};
use serde::{Deserialize, Serialize};

/// How long a code is good, and how long a knock waits.
pub const WEEK: u64 = 7 * 24 * 60 * 60;
/// The knocks of one code that wait for an answer.
pub const OPEN_KNOCKS: usize = 20;
/// All the knocks of one code, with those that were answered.
const KNOCKS: usize = 100;

/// One network: the list, and the code of the moment. Time is in seconds since 1970, by the clock
/// of the server.
#[derive(Clone)]
pub struct Network {
    pub chain: Chain,
    pub code: Option<OpenCode>,
}

#[derive(Clone, Serialize, Deserialize)]
pub struct OpenCode {
    /// The hash of the letters. The letters are never here.
    pub name: Hash,
    pub sealed: Sealed,
    until: u64,
    knocks: Vec<Knock>,
}

#[derive(Clone, Serialize, Deserialize)]
struct Knock {
    #[serde(flatten)]
    open: OpenKnock,
    is: Answered,
}

/// What came of a change.
pub enum Took {
    /// The keys that it put out.
    New(Vec<Key>),
    Known,
}

/// Why something was not done. The words that are not of [`chain::Refusal`].
#[derive(Debug, PartialEq, Eq)]
pub enum Why {
    Word(&'static str),
    /// The number of this change belongs to another one, or numbers before it are missing.
    Number(&'static str),
}

impl Network {
    pub fn last(&self) -> u64 {
        self.chain.changes().len() as u64
    }

    pub fn is_over_members(&self, key: &Key) -> bool {
        matches!(
            self.chain.team().role_of(key),
            Some(Role::Owner | Role::Second)
        )
    }

    /// Takes the change that comes next. One that is known already is taken again, because an answer
    /// can be lost on its way.
    pub fn take(&mut self, change: Change) -> Result<Took, Why> {
        let last = self.last();
        if change.number > last + 1 {
            return Err(Why::Number("missing-number"));
        }
        if change.number <= last {
            let ours = usize::try_from(change.number)
                .ok()
                .and_then(|number| self.chain.changes().get(number.checked_sub(1)?));
            return if ours.is_some_and(|ours| ours.signed_bytes() == change.signed_bytes()) {
                Ok(Took::Known)
            } else {
                Err(Why::Number("taken"))
            };
        }
        let before = self.chain.team().out().clone();
        self.chain
            .join(&[change])
            .map_err(|refusal| Why::Word(refusal.word()))?;
        let out: Vec<Key> = self
            .chain
            .team()
            .out()
            .difference(&before)
            .copied()
            .collect();
        // Who was taken out can have the code of the team.
        if !out.is_empty() {
            self.code = None;
        }
        Ok(Took::New(out))
    }

    /// A code that is there already gets the new invitation and keeps its time and its knocks.
    pub fn put_code(&mut self, name: Hash, sealed: Sealed, now: u64) {
        match &mut self.code {
            Some(code) if code.name == name => code.sealed = sealed,
            code => {
                *code = Some(OpenCode {
                    name,
                    sealed,
                    until: now + WEEK,
                    knocks: Vec::new(),
                });
            }
        }
    }

    /// The sealed invitation, while the code is good.
    pub fn invitation(&self, name: &Hash, now: u64) -> Option<&Sealed> {
        let code = self.code.as_ref()?;
        (code.name == *name && now < code.until).then_some(&code.sealed)
    }

    /// Somebody who has the code of the moment knocks.
    pub fn knock(&mut self, sealed: Sealed, now: u64) -> Result<(), Why> {
        let code = self.code.as_mut().ok_or(Why::Word("no-such-code"))?;
        let waiting = code
            .knocks
            .iter()
            .filter(|one| one.is == Answered::Waits)
            .count();
        if waiting >= OPEN_KNOCKS {
            return Err(Why::Word("door-is-full"));
        }
        if code.knocks.len() >= KNOCKS
            && let Some(old) = code.knocks.iter().position(|one| one.is != Answered::Waits)
        {
            code.knocks.remove(old);
        }
        let open = OpenKnock {
            knock: sealed.hash(),
            sealed,
            time: now,
        };
        code.knocks.push(Knock {
            open,
            is: Answered::Waits,
        });
        Ok(())
    }

    pub fn look(&self, knock: &Hash) -> Option<Answered> {
        let code = self.code.as_ref()?;
        let one = code.knocks.iter().find(|one| one.open.knock == *knock)?;
        Some(one.is)
    }

    pub fn answer(&mut self, knock: &Hash, yes: bool) -> Result<(), Why> {
        let one = self
            .code
            .as_mut()
            .and_then(|code| code.knocks.iter_mut().find(|one| one.open.knock == *knock))
            .ok_or(Why::Word("gone"))?;
        one.is = if yes { Answered::Yes } else { Answered::No };
        Ok(())
    }

    pub fn waiting(&self) -> Vec<OpenKnock> {
        let knocks = self.code.iter().flat_map(|code| &code.knocks);
        knocks
            .filter(|one| one.is == Answered::Waits)
            .map(|one| one.open.clone())
            .collect()
    }

    /// Drops what is older than a week. A knock of the last day of a code has its own week.
    pub fn forget_old(&mut self, now: u64) {
        if let Some(code) = &mut self.code {
            code.knocks.retain(|one| now < one.open.time + WEEK);
            if now >= code.until && code.knocks.is_empty() {
                self.code = None;
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use chain::{Action, Hex, SigningKey};
    use door_talk::{Code, Invitation};

    use super::*;

    const DAY: u64 = 24 * 60 * 60;

    fn key(number: u8) -> SigningKey {
        SigningKey::from_bytes(&[number; 32])
    }

    fn id(number: u8) -> Key {
        Hex(key(number).verifying_key().to_bytes())
    }

    fn sealed(code: &Code) -> Sealed {
        code.seal_invitation(&Invitation {
            network: Hex([0; 32]),
            by: id(1),
            name: "Rui".into(),
            relay: "https://relay.example.com".into(),
        })
    }

    /// The network of Rui (1), with Bia (2) and a code of the moment 0.
    fn network() -> (Network, Code) {
        let first = Chain::make(&key(1), "rui".into(), "Rui".into(), "A".into(), 0).unwrap();
        let mut network = Network {
            chain: Chain::read(&[first], None).unwrap(),
            code: None,
        };
        let add = Action::Add {
            key: id(2),
            person: "bia".into(),
            name: "Bia".into(),
            pc: "B".into(),
        };
        let add = network.chain.next(&key(1), add, 0).unwrap();
        network.take(add).ok().unwrap();
        let code = Code::new();
        network.put_code(code.name(), sealed(&code), 0);
        (network, code)
    }

    #[test]
    fn a_code_is_good_for_a_week_and_a_knock_for_its_own() {
        let (mut network, code) = network();
        let knock = sealed(&code);
        network.knock(knock.clone(), 6 * DAY).unwrap();
        assert!(network.invitation(&code.name(), WEEK - 1).is_some());
        assert!(network.invitation(&code.name(), WEEK).is_none());
        network.forget_old(WEEK);
        assert_eq!(network.look(&knock.hash()), Some(Answered::Waits));
        network.answer(&knock.hash(), true).unwrap();
        assert_eq!(network.look(&knock.hash()), Some(Answered::Yes));
        network.forget_old(13 * DAY);
        assert!(network.code.is_none());
    }

    #[test]
    fn the_same_code_again_does_not_get_more_time() {
        let (mut network, code) = network();
        network.knock(sealed(&code), 0).unwrap();
        network.put_code(code.name(), sealed(&code), 6 * DAY);
        assert_eq!(network.waiting().len(), 1);
        assert!(network.invitation(&code.name(), WEEK).is_none());
        let other = Code::new();
        network.put_code(other.name(), sealed(&other), 6 * DAY);
        assert!(network.waiting().is_empty());
        assert!(network.invitation(&code.name(), 6 * DAY).is_none());
        assert!(network.invitation(&other.name(), 12 * DAY).is_some());
    }

    #[test]
    fn twenty_wait_and_a_hundred_are_kept() {
        let (mut network, code) = network();
        for _ in 0..OPEN_KNOCKS {
            network.knock(sealed(&code), 0).unwrap();
        }
        let more = network.knock(sealed(&code), 0);
        assert_eq!(more, Err(Why::Word("door-is-full")));
        for _ in 0..200 {
            let first = network.waiting().remove(0).knock;
            network.answer(&first, false).unwrap();
            network.knock(sealed(&code), 0).unwrap();
            assert_eq!(network.waiting().len(), OPEN_KNOCKS);
            assert!(network.code.as_ref().unwrap().knocks.len() <= KNOCKS);
        }
    }

    #[test]
    fn a_removal_stops_the_code() {
        let (mut network, code) = network();
        let knock = sealed(&code);
        network.knock(knock.clone(), 0).unwrap();
        let second = Action::Second {
            person: "bia".into(),
        };
        let second = network.chain.next(&key(1), second, 0).unwrap();
        assert!(matches!(network.take(second), Ok(Took::New(out)) if out.is_empty()));
        assert!(network.code.is_some());
        // Bia takes over, so the computer of Rui is out.
        let over = network.chain.next(&key(2), Action::TakesOver, 0).unwrap();
        assert!(matches!(network.take(over), Ok(Took::New(out)) if out == [id(1)]));
        assert!(network.code.is_none());
        assert_eq!(network.look(&knock.hash()), None);
    }
}
