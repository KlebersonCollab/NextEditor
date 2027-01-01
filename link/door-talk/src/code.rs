use std::fmt;

use chain::{Hash, Hex, Key, MAX_NAME, MAX_PC, Signature, SigningKey, is_key, is_name};
use data_encoding::BASE64URL_NOPAD;
use ed25519_dalek::{Signer, VerifyingKey};
use ring::aead::{Aad, CHACHA20_POLY1305, LessSafeKey, NONCE_LEN, Nonce, UnboundKey};
use ring::rand::{SecureRandom, SystemRandom};
use serde::de::{self, DeserializeOwned};
use serde::{Deserialize, Deserializer, Serialize, Serializer};

use crate::MAX_SEALED;

/// No I, L, O and U, so nobody reads one letter as another.
const LETTERS: &[u8; 32] = b"0123456789ABCDEFGHJKMNPQRSTVWXYZ";
const COUNT: usize = 16;

/// The number at the end is the form of what is sealed or signed. Another form gets another number.
const NAME: &str = "next-team code 1: the name that the door knows";
const INVITATION: &str = "next-team code 1: the key of the invitation";
const KNOCK: &str = "next-team code 1: the key of the knocks";
const NUMBER: &str = "next-team code 1: the number on the screen";
const KNOCK_FORM: &[u8] = b"next-team knock 1\n";

pub(crate) fn random<const N: usize>() -> [u8; N] {
    let mut bytes = [0; N];
    // Without random numbers there is no secret, and nothing here may go on.
    SystemRandom::new()
        .fill(&mut bytes)
        .expect("the system gives random numbers");
    bytes
}

/// The 16 letters that the owner gives to a new member: 80 random bits. The door only gets
/// [`Code::name`], from which nobody gets back to the letters.
#[derive(Clone, PartialEq, Eq)]
pub struct Code([u8; COUNT]);

impl Code {
    #[allow(clippy::new_without_default)]
    pub fn new() -> Code {
        Code(random::<COUNT>().map(|byte| LETTERS[usize::from(byte % 32)]))
    }

    /// As a person writes it: small letters, with or without the lines between, O for 0 and I or L
    /// for 1.
    pub fn read(text: &str) -> Option<Code> {
        let mut letters = [0; COUNT];
        let mut count = 0;
        for byte in text.bytes().filter(|byte| !matches!(byte, b'-' | b' ')) {
            let letter = match byte.to_ascii_uppercase() {
                b'O' => b'0',
                b'I' | b'L' => b'1',
                other => other,
            };
            if count == COUNT || !LETTERS.contains(&letter) {
                return None;
            }
            letters[count] = letter;
            count += 1;
        }
        (count == COUNT).then_some(Code(letters))
    }

    /// What the door knows of the code.
    pub fn name(&self) -> Hash {
        Hex(blake3::derive_key(NAME, &self.0))
    }

    pub fn seal_invitation(&self, invitation: &Invitation) -> Sealed {
        self.seal(INVITATION, invitation)
    }

    /// Nothing when it was not sealed with this code.
    pub fn open_invitation(&self, sealed: &Sealed) -> Option<Invitation> {
        let invitation: Invitation = self.open(INVITATION, sealed)?;
        is_name(&invitation.name, MAX_NAME).then_some(invitation)
    }

    pub fn seal_knock(&self, knock: &Knock) -> Sealed {
        self.seal(KNOCK, knock)
    }

    /// Nothing when it was not sealed with this code, or when who knocks does not have the key or
    /// has a name that no list takes.
    pub fn open_knock(&self, sealed: &Sealed) -> Option<Knock> {
        let knock: Knock = self.open(KNOCK, sealed)?;
        let sign = ed25519_dalek::Signature::from_bytes(&knock.sign.0);
        let is_good = is_key(&knock.key)
            && is_name(&knock.name, MAX_NAME)
            && is_name(&knock.pc, MAX_PC)
            && VerifyingKey::from_bytes(&knock.key.0)
                .is_ok_and(|key| key.verify_strict(&knock.signed_bytes(self), &sign).is_ok());
        is_good.then_some(knock)
    }

    fn key(&self, what: &str) -> LessSafeKey {
        let key = UnboundKey::new(&CHACHA20_POLY1305, &blake3::derive_key(what, &self.0));
        LessSafeKey::new(key.expect("the key has 32 bytes"))
    }

    fn seal(&self, what: &str, text: &impl Serialize) -> Sealed {
        let mut bytes = serde_json::to_vec(text).expect("texts and numbers are JSON");
        let nonce: [u8; NONCE_LEN] = random();
        self.key(what)
            .seal_in_place_append_tag(
                Nonce::assume_unique_for_key(nonce),
                Aad::from(self.name().0),
                &mut bytes,
            )
            .expect("the text is short");
        Sealed([&nonce[..], &bytes].concat())
    }

    fn open<T: DeserializeOwned>(&self, what: &str, sealed: &Sealed) -> Option<T> {
        let (nonce, bytes) = sealed.0.split_first_chunk::<NONCE_LEN>()?;
        let mut bytes = bytes.to_vec();
        let nonce = Nonce::assume_unique_for_key(*nonce);
        let text = self
            .key(what)
            .open_in_place(nonce, Aad::from(self.name().0), &mut bytes)
            .ok()?;
        serde_json::from_slice(text).ok()
    }
}

/// As the owner reads it out: `K7QM-4TZP-9XWD-2HNC`.
impl fmt::Display for Code {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        for (at, letter) in self.0.iter().enumerate() {
            if at > 0 && at % 4 == 0 {
                f.write_str("-")?;
            }
            write!(f, "{}", char::from(*letter))?;
        }
        Ok(())
    }
}

/// The letters are a secret, so they are in no log.
impl fmt::Debug for Code {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Code({})", self.name())
    }
}

/// The six digits that the new member and the owner compare. They come from the key of the new
/// computer and from the code, so another computer that knocks has another number.
pub fn number_of(code: &Code, key: &Key) -> String {
    let hash = blake3::derive_key(NUMBER, &[&code.0[..], &key.0].concat());
    let number = u64::from_be_bytes(*hash.first_chunk().expect("32 bytes")) % 1_000_000;
    format!("{:03} {:03}", number / 1000, number % 1000)
}

/// What the owner tells somebody who has the code. The list of members has to be the one of this
/// network, so the door cannot give another one.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Invitation {
    pub network: Hash,
    /// The computer that invites, and the name of its person: `Waits for Rui`.
    pub by: Key,
    pub name: String,
    /// The address of the relay.
    pub relay: String,
}

/// What a new member tells the owner.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct Knock {
    pub key: Key,
    pub name: String,
    pub pc: String,
    pub sign: Signature,
}

impl Knock {
    pub fn new(code: &Code, key: &SigningKey, name: String, pc: String) -> Knock {
        let mut knock = Knock {
            key: Hex(key.verifying_key().to_bytes()),
            name,
            pc,
            sign: Hex([0; 64]),
        };
        knock.sign = Hex(key.sign(&knock.signed_bytes(code)).to_bytes());
        knock
    }

    fn signed_bytes(&self, code: &Code) -> Vec<u8> {
        let mut bytes = KNOCK_FORM.to_vec();
        bytes.extend(code.name().0);
        bytes.extend(self.key.0);
        for text in [&self.name, &self.pc] {
            bytes.extend((text.len() as u32).to_be_bytes());
            bytes.extend(text.as_bytes());
        }
        bytes
    }
}

/// Bytes that only who has the code can read: 12 random ones, the text and 16 that prove it.
#[derive(Clone, PartialEq, Eq)]
pub struct Sealed(Vec<u8>);

impl Sealed {
    /// The name of a knock at the door. Nobody can guess it who does not have the bytes.
    pub fn hash(&self) -> Hash {
        Hex(*blake3::hash(&self.0).as_bytes())
    }
}

impl fmt::Debug for Sealed {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Sealed({} bytes)", self.0.len())
    }
}

impl Serialize for Sealed {
    fn serialize<S: Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        serializer.serialize_str(&BASE64URL_NOPAD.encode(&self.0))
    }
}

impl<'de> Deserialize<'de> for Sealed {
    fn deserialize<D: Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        let text = String::deserialize(deserializer)?;
        BASE64URL_NOPAD
            .decode(text.as_bytes())
            .ok()
            .filter(|bytes| bytes.len() <= MAX_SEALED)
            .map(Sealed)
            .ok_or_else(|| de::Error::custom("not sealed bytes, or too many"))
    }
}
