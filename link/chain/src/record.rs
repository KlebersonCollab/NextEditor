//! Signatures of bytes that the host gives: the records of the assets of a project. What they mean
//! is not known here.

use ed25519_dalek::{Signer, SigningKey, VerifyingKey};

use crate::{Hex, Key, Signature};

/// In front of the bytes, so that no signature that a host can ask for is one of a change of the
/// list, whatever it gives. The bytes of a change begin with another word.
const FORM: &[u8] = b"next-team record 1\n";

pub fn sign_record(key: &SigningKey, bytes: &[u8]) -> Signature {
    Hex(key.sign(&[FORM, bytes].concat()).to_bytes())
}

/// If the PC with this key signed these bytes as a record.
pub fn is_record_of(key: &Key, bytes: &[u8], sign: &Signature) -> bool {
    let sign = ed25519_dalek::Signature::from_bytes(&sign.0);
    VerifyingKey::from_bytes(&key.0)
        .is_ok_and(|key| key.verify_strict(&[FORM, bytes].concat(), &sign).is_ok())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{Action, Chain, Change};

    fn key(number: u8) -> (SigningKey, Key) {
        let key = SigningKey::from_bytes(&[number; 32]);
        let public = Hex(key.verifying_key().to_bytes());
        (key, public)
    }

    #[test]
    fn only_these_bytes_by_this_key() {
        let ((one, its), (_, other)) = (key(1), key(2));
        let sign = sign_record(&one, b"a door");
        assert!(is_record_of(&its, b"a door", &sign));
        assert!(!is_record_of(&its, b"a wall", &sign));
        assert!(!is_record_of(&other, b"a door", &sign));
        let mut wrong = sign;
        wrong.0[5] ^= 1;
        assert!(!is_record_of(&its, b"a door", &wrong));
        // a key that gives its yes to everything
        let mut weak = [0; 32];
        weak[0] = 1;
        let mut nothing = [0; 64];
        nothing[0] = 1;
        assert!(!is_record_of(&Hex(weak), b"a door", &Hex(nothing)));
    }

    #[test]
    fn a_record_is_never_a_change() {
        let (one, its) = key(1);
        let (person, name, pc) = ("rui".into(), "Rui".into(), "PC".into());
        let first = Chain::make(&one, person, name, pc, 1).unwrap();
        // the signature of a change is none of a record
        assert!(!is_record_of(&its, &first.signed_bytes(), &first.sign));
        // and a host that gives the bytes of a change gets nothing that the list takes
        let action = Action::Rename {
            person: "rui".into(),
            name: "Another".into(),
        };
        let chain = Chain::read(std::slice::from_ref(&first), None).unwrap();
        let change = chain.next(&one, action, 2).unwrap();
        let asked = sign_record(&one, &change.signed_bytes());
        let forged = Change {
            sign: asked,
            ..change.clone()
        };
        assert!(chain.clone().join(&[forged]).is_err());
        assert!(chain.clone().join(&[change]).is_ok());
    }
}
