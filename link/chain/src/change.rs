use ed25519_dalek::{Signer, SigningKey, VerifyingKey};
use serde::{Deserialize, Serialize};

use crate::{Hash, Hex, Key, Refusal, Signature};

/// The most bytes of the id of a person, of a name and of the name of a PC.
pub const MAX_PERSON: usize = 32;
pub const MAX_NAME: usize = 128;
pub const MAX_PC: usize = 64;

/// The number at the end is the form of the bytes. Another form gets another number, so a signature
/// of one form never counts for the other.
const FORM: &[u8] = b"next-team change 1\n";

/// What a change does. The key of `Make` is the one that signs.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Action {
    Make {
        person: String,
        name: String,
        pc: String,
    },
    /// A PC of a new person, or one more of a person who is in the list, with the name they have.
    Add {
        key: Key,
        person: String,
        name: String,
        pc: String,
    },
    Remove {
        key: Key,
    },
    Second {
        person: String,
    },
    NotSecond {
        person: String,
    },
    TakesOver,
    Rename {
        person: String,
        name: String,
    },
}

/// The fields of an action, as they are in JSON and in the bytes that are signed.
#[derive(Default)]
struct Fields<'a> {
    key: Option<&'a Key>,
    person: Option<&'a str>,
    name: Option<&'a str>,
    pc: Option<&'a str>,
}

impl Action {
    /// Nothing when the word is not known, or when a field is missing or is one too many.
    pub fn from_fields(
        word: &str,
        key: Option<Key>,
        person: Option<String>,
        name: Option<String>,
        pc: Option<String>,
    ) -> Option<Action> {
        Some(match (word, key, person, name, pc) {
            ("make", None, Some(person), Some(name), Some(pc)) => Action::Make { person, name, pc },
            ("add", Some(key), Some(person), Some(name), Some(pc)) => Action::Add {
                key,
                person,
                name,
                pc,
            },
            ("remove", Some(key), None, None, None) => Action::Remove { key },
            ("second", None, Some(person), None, None) => Action::Second { person },
            ("not-second", None, Some(person), None, None) => Action::NotSecond { person },
            ("takes-over", None, None, None, None) => Action::TakesOver,
            ("rename", None, Some(person), Some(name), None) => Action::Rename { person, name },
            _ => return None,
        })
    }

    pub fn word(&self) -> &'static str {
        match self {
            Action::Make { .. } => "make",
            Action::Add { .. } => "add",
            Action::Remove { .. } => "remove",
            Action::Second { .. } => "second",
            Action::NotSecond { .. } => "not-second",
            Action::TakesOver => "takes-over",
            Action::Rename { .. } => "rename",
        }
    }

    fn fields(&self) -> Fields<'_> {
        let mut fields = Fields::default();
        match self {
            Action::Make { person, name, pc } => {
                fields.person = Some(person);
                fields.name = Some(name);
                fields.pc = Some(pc);
            }
            Action::Add {
                key,
                person,
                name,
                pc,
            } => {
                fields.key = Some(key);
                fields.person = Some(person);
                fields.name = Some(name);
                fields.pc = Some(pc);
            }
            Action::Remove { key } => fields.key = Some(key),
            Action::Second { person } | Action::NotSecond { person } => {
                fields.person = Some(person);
            }
            Action::TakesOver => {}
            Action::Rename { person, name } => {
                fields.person = Some(person);
                fields.name = Some(name);
            }
        }
        fields
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(try_from = "Line", into = "Line")]
pub struct Change {
    pub number: u64,
    pub before: Hash,
    pub action: Action,
    pub by: Key,
    /// Seconds since 1970, by the clock of who signed. Only to be shown: clocks are wrong.
    pub time: u64,
    pub sign: Signature,
}

/// A change as one line of JSON. A field that is not known is refused, because no signature would
/// cover it.
#[derive(Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct Line {
    number: u64,
    before: Hash,
    change: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    key: Option<Key>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    person: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    name: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pc: Option<String>,
    by: Key,
    time: u64,
    sign: Signature,
}

impl TryFrom<Line> for Change {
    type Error = &'static str;

    fn try_from(line: Line) -> Result<Change, Self::Error> {
        let action = Action::from_fields(&line.change, line.key, line.person, line.name, line.pc)
            .ok_or("not a change that is known, or not with its fields")?;
        Ok(Change {
            number: line.number,
            before: line.before,
            action,
            by: line.by,
            time: line.time,
            sign: line.sign,
        })
    }
}

impl From<Change> for Line {
    fn from(change: Change) -> Line {
        let fields = change.action.fields();
        Line {
            number: change.number,
            before: change.before,
            change: change.action.word().into(),
            key: fields.key.copied(),
            person: fields.person.map(Into::into),
            name: fields.name.map(Into::into),
            pc: fields.pc.map(Into::into),
            by: change.by,
            time: change.time,
            sign: change.sign,
        }
    }
}

impl Change {
    pub(crate) fn sign(
        key: &SigningKey,
        number: u64,
        before: Hash,
        action: Action,
        time: u64,
    ) -> Change {
        let mut change = Change {
            number,
            before,
            action,
            by: Hex(key.verifying_key().to_bytes()),
            time,
            sign: Hex([0; 64]),
        };
        change.sign = Hex(key.sign(&change.signed_bytes()).to_bytes());
        change
    }

    /// All but the signature. Every field is always there, in this order, and each text and the key
    /// have their length before them (0 when absent), so two different changes never give the same
    /// bytes. Numbers have their large byte first.
    pub fn signed_bytes(&self) -> Vec<u8> {
        let fields = self.action.fields();
        let mut bytes = FORM.to_vec();
        bytes.extend(self.number.to_be_bytes());
        bytes.extend(self.before.0);
        for part in [
            self.action.word().as_bytes(),
            fields.key.map_or(&[], |key| &key.0[..]),
            fields.person.unwrap_or_default().as_bytes(),
            fields.name.unwrap_or_default().as_bytes(),
            fields.pc.unwrap_or_default().as_bytes(),
        ] {
            bytes.extend((part.len() as u32).to_be_bytes());
            bytes.extend(part);
        }
        bytes.extend(self.by.0);
        bytes.extend(self.time.to_be_bytes());
        bytes
    }

    /// The hash has no signature in it, so the same change is the same one when it is signed twice.
    pub fn hash(&self) -> Hash {
        Hex(*blake3::hash(&self.signed_bytes()).as_bytes())
    }

    /// What can be seen without the list: texts, keys and the signature.
    pub(crate) fn check(&self) -> Result<(), Refusal> {
        let fields = self.action.fields();
        if !fields.person.is_none_or(is_person)
            || !fields.name.is_none_or(|text| is_name(text, MAX_NAME))
            || !fields.pc.is_none_or(|text| is_name(text, MAX_PC))
        {
            return Err(Refusal::BadText);
        }
        if fields.key.is_some_and(|key| !is_key(key)) {
            return Err(Refusal::BadKey);
        }
        let key = VerifyingKey::from_bytes(&self.by.0).map_err(|_| Refusal::BadKey)?;
        let sign = ed25519_dalek::Signature::from_bytes(&self.sign.0);
        key.verify_strict(&self.signed_bytes(), &sign)
            .map_err(|_| Refusal::BadSign)
    }
}

/// A key that somebody can have the secret half of.
pub fn is_key(key: &Key) -> bool {
    VerifyingKey::from_bytes(&key.0).is_ok_and(|key| !key.is_weak())
}

/// The id of a person: small letters, digits and `-`.
fn is_person(text: &str) -> bool {
    (1..=MAX_PERSON).contains(&text.len())
        && text
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-')
}

/// A name that a page can show in one line, and that does not turn the text around it.
pub fn is_name(text: &str, most: usize) -> bool {
    (1..=most).contains(&text.len())
        && text.trim() == text
        && !text.chars().any(|c| {
            c.is_control()
                || matches!(c, '\u{200b}'..='\u{200f}' | '\u{2028}'..='\u{202e}' | '\u{2060}'..='\u{206f}' | '\u{feff}')
        })
}
