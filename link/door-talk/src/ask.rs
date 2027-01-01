use chain::{Change, Hash, Hex, Key, Signature, SigningKey, is_key};
use ed25519_dalek::{Signer, VerifyingKey};
use serde::{Deserialize, Serialize};

use crate::Sealed;
use crate::code::random;

const FORM: &[u8] = b"next-team ask 1\n";

/// `POST /make`: a new network, for who has the password of the server.
#[derive(Serialize, Deserialize)]
pub struct Make {
    pub password: String,
    pub change: Change,
}

/// `POST /invitation`, with [`crate::Code::name`].
#[derive(Serialize, Deserialize)]
pub struct GetInvitation {
    pub code: Hash,
}

#[derive(Serialize, Deserialize)]
pub struct SealedInvitation {
    pub sealed: Sealed,
}

/// `POST /knock`. The same one again is the same knock.
#[derive(Serialize, Deserialize)]
pub struct PutKnock {
    pub code: Hash,
    pub sealed: Sealed,
}

#[derive(Serialize, Deserialize)]
pub struct Knocked {
    pub knock: Hash,
}

/// `POST /look`: what became of a knock.
#[derive(Serialize, Deserialize)]
pub struct LookKnock {
    pub knock: Hash,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum Answered {
    Waits,
    Yes,
    No,
}

/// `Yes` is only a hint: who is in the list is in the list.
#[derive(Serialize, Deserialize)]
pub struct MayEnter {
    pub is: Answered,
}

/// What a computer of the list can ask, as the text of a [`Signed`]. All but the first two are for
/// owners and second owners.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "ask", rename_all = "kebab-case")]
pub enum Ask {
    /// The changes after this number. Gives [`Changes`].
    Chain {
        after: u64,
    },
    /// The change that comes next. Its own signature says if it counts, so everybody of the list may
    /// bring one, and a door with an old copy gets back what it lost. Gives [`Kept`].
    Change {
        change: Change,
    },
    /// A new code. It stops the one before, with its knocks. Gives [`Kept`], as the next one does.
    Code {
        name: Hash,
        sealed: Sealed,
    },
    NoCode,
    /// Gives [`OpenKnocks`].
    Knocks,
    /// Gives [`Kept`].
    Answer {
        knock: Hash,
        yes: bool,
    },
}

/// `POST /ask`.
#[derive(Clone, Serialize, Deserialize)]
pub struct Signed {
    pub network: Hash,
    pub by: Key,
    /// Seconds since 1970 by the clock of the door, which says it when this one is too far away.
    pub time: u64,
    /// So that two equal asks in one second are two.
    pub once: Hex<16>,
    /// The JSON of an [`Ask`]. A text, so that both sides sign and check the same bytes.
    pub ask: String,
    pub sign: Signature,
}

impl Signed {
    pub fn new(key: &SigningKey, network: Hash, time: u64, ask: &Ask) -> Signed {
        let mut signed = Signed {
            network,
            by: Hex(key.verifying_key().to_bytes()),
            time,
            once: Hex(random()),
            ask: serde_json::to_string(ask).expect("texts and numbers are JSON"),
            sign: Hex([0; 64]),
        };
        signed.sign = Hex(key.sign(&signed.signed_bytes()).to_bytes());
        signed
    }

    fn signed_bytes(&self) -> Vec<u8> {
        let mut bytes = FORM.to_vec();
        bytes.extend(self.network.0);
        bytes.extend(self.by.0);
        bytes.extend(self.time.to_be_bytes());
        bytes.extend(self.once.0);
        // The last field, so its length cannot be mistaken for another one.
        bytes.extend(self.ask.as_bytes());
        bytes
    }

    /// Did the one with the key `by` sign it? Says nothing about the list or the time.
    pub fn is_signed(&self) -> bool {
        let sign = ed25519_dalek::Signature::from_bytes(&self.sign.0);
        is_key(&self.by)
            && VerifyingKey::from_bytes(&self.by.0)
                .is_ok_and(|key| key.verify_strict(&self.signed_bytes(), &sign).is_ok())
    }
}

#[derive(Serialize, Deserialize)]
pub struct Changes {
    /// The number of the last change at the door. When it is under the one that is known here, the
    /// door has an old copy, and the changes that it does not have can be brought to it.
    pub last: u64,
    pub changes: Vec<Change>,
}

#[derive(Serialize, Deserialize)]
pub struct Kept {
    /// The number of the last change at the door.
    pub last: u64,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct OpenKnock {
    pub knock: Hash,
    pub sealed: Sealed,
    /// When it came, in seconds since 1970 by the clock of the door.
    pub time: u64,
}

#[derive(Serialize, Deserialize)]
pub struct OpenKnocks {
    pub knocks: Vec<OpenKnock>,
}

/// Every answer that is not 200. The words are those of [`chain::Refusal`] and of `nextdoor`.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct No {
    pub why: String,
    /// The clock of the door, with `clock`.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub time: Option<u64>,
    /// In how many seconds it can be asked again, with `too-often`.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub again: Option<u64>,
    /// The number of the last change at the door, with `taken` and `missing-number`.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub last: Option<u64>,
}
