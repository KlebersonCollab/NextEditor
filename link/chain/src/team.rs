use std::collections::{BTreeMap, BTreeSet};

use crate::{Action, Change, Key, Refusal};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Role {
    Owner,
    Second,
    Member,
}

impl Role {
    pub fn word(self) -> &'static str {
        match self {
            Role::Owner => "owner",
            Role::Second => "second",
            Role::Member => "member",
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Person {
    pub name: String,
    pub role: Role,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Pc {
    /// The id of its person.
    pub person: String,
    pub name: String,
    /// Of the change that let it in, so no two PCs have the same one, and one that comes back gets
    /// another. It is the same on every PC.
    pub number: u64,
}

/// Who is in the team after some change. There is always one owner, with one PC or more.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Team {
    persons: BTreeMap<String, Person>,
    pcs: BTreeMap<Key, Pc>,
    out: BTreeSet<Key>,
}

impl Team {
    pub(crate) fn make(change: &Change) -> Result<Team, Refusal> {
        let Action::Make { person, name, pc } = &change.action else {
            return Err(Refusal::NotTheFirst);
        };
        let owner = Person {
            name: name.clone(),
            role: Role::Owner,
        };
        let pc = Pc {
            person: person.clone(),
            name: pc.clone(),
            number: change.number,
        };
        Ok(Team {
            persons: BTreeMap::from([(person.clone(), owner)]),
            pcs: BTreeMap::from([(change.by, pc)]),
            out: BTreeSet::new(),
        })
    }

    pub fn persons(&self) -> &BTreeMap<String, Person> {
        &self.persons
    }

    pub fn pcs(&self) -> &BTreeMap<Key, Pc> {
        &self.pcs
    }

    /// The keys that were taken out. They never count again.
    pub fn out(&self) -> &BTreeSet<Key> {
        &self.out
    }

    pub fn role_of(&self, key: &Key) -> Option<Role> {
        let pc = self.pcs.get(key)?;
        Some(self.persons.get(&pc.person)?.role)
    }

    fn pcs_of(&self, person: &str) -> usize {
        self.pcs.values().filter(|pc| pc.person == person).count()
    }

    /// Does a change whose signature was checked, or nothing at all when it is refused.
    pub(crate) fn apply(&mut self, change: &Change) -> Result<(), Refusal> {
        let role = self.role_of(&change.by).ok_or(Refusal::NotAMember)?;
        let signer = &self.pcs.get(&change.by).ok_or(Refusal::NotAMember)?.person;
        // A second owner is over the members and over their own PCs. Over the owner there is only
        // `takes-over`, and a PC more of the owner would be a way around that.
        let is_over = |person: &str| match role {
            Role::Owner => true,
            Role::Second => {
                person == signer
                    || self
                        .persons
                        .get(person)
                        .is_none_or(|one| one.role == Role::Member)
            }
            Role::Member => false,
        };
        match &change.action {
            Action::Make { .. } => return Err(Refusal::OnlyTheFirst),
            Action::Add {
                key,
                person,
                name,
                pc,
            } => {
                if !is_over(person) {
                    return Err(Refusal::NoRight);
                }
                if self.out.contains(key) {
                    return Err(Refusal::KeyIsOut);
                }
                if self.pcs.contains_key(key) {
                    return Err(Refusal::KeyIsKnown);
                }
                match self.persons.get(person) {
                    Some(known) if known.name != *name => return Err(Refusal::OtherName),
                    Some(_) => {}
                    None => {
                        let new = Person {
                            name: name.clone(),
                            role: Role::Member,
                        };
                        self.persons.insert(person.clone(), new);
                    }
                }
                let pc = Pc {
                    person: person.clone(),
                    name: pc.clone(),
                    number: change.number,
                };
                self.pcs.insert(*key, pc);
            }
            Action::Remove { key } => {
                if role == Role::Member {
                    return Err(Refusal::NoRight);
                }
                let person = &self.pcs.get(key).ok_or(Refusal::NoSuchKey)?.person;
                if !is_over(person) {
                    return Err(Refusal::NoRight);
                }
                let is_last = self.pcs_of(person) == 1;
                if is_last && self.persons.get(person).map(|one| one.role) == Some(Role::Owner) {
                    return Err(Refusal::LastPcOfTheOwner);
                }
                if is_last {
                    self.persons.remove(&person.clone());
                }
                self.pcs.remove(key);
                self.out.insert(*key);
            }
            Action::Second { person } | Action::NotSecond { person } => {
                if role != Role::Owner {
                    return Err(Refusal::NoRight);
                }
                let known = self.persons.get_mut(person).ok_or(Refusal::NoSuchPerson)?;
                let gets_it = matches!(change.action, Action::Second { .. });
                known.role = match (gets_it, known.role) {
                    (_, Role::Owner) => return Err(Refusal::NoRight),
                    (true, Role::Member) => Role::Second,
                    (true, Role::Second) => return Err(Refusal::IsSecond),
                    (false, Role::Second) => Role::Member,
                    (false, Role::Member) => return Err(Refusal::IsNotSecond),
                };
            }
            Action::TakesOver => {
                if role != Role::Second {
                    return Err(Refusal::NoRight);
                }
                let signer = signer.clone();
                self.persons.retain(|_, one| one.role != Role::Owner);
                let persons = &self.persons;
                let out = &mut self.out;
                self.pcs.retain(|key, pc| {
                    let stays = persons.contains_key(&pc.person);
                    if !stays {
                        out.insert(*key);
                    }
                    stays
                });
                if let Some(person) = self.persons.get_mut(&signer) {
                    person.role = Role::Owner;
                }
            }
            Action::Rename { person, name } => {
                if role == Role::Member {
                    return Err(Refusal::NoRight);
                }
                let is_theirs = is_over(person);
                let known = self.persons.get_mut(person).ok_or(Refusal::NoSuchPerson)?;
                if !is_theirs {
                    return Err(Refusal::NoRight);
                }
                known.name = name.clone();
            }
        }
        Ok(())
    }
}
