//! Signs and checks the records of the host, many at once, on a thread of its own: 100 thousand of
//! them take seconds, and the connections go on meanwhile. The answers come in the order of the asks.

use std::sync::{Arc, mpsc};

use chain::{Bytes, Hex, Key, is_record_of, sign_record};
use serde::Deserialize;
use serde_json::{Value, json};

use crate::members::Members;
use crate::out::Out;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Sign {
    /// The host finds the answer by it.
    batch: u64,
    records: Vec<Bytes>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Check {
    batch: u64,
    records: Vec<Signed>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Signed {
    /// Of the PC that the host has in the list under the number in the record.
    key: Key,
    bytes: Bytes,
    /// From another PC, so it can be anything.
    sign: String,
}

pub enum Ask {
    Sign(Sign),
    Check(Check),
}

pub struct Records(mpsc::Sender<Ask>);

impl Records {
    pub fn start(members: Arc<Members>, out: Out) -> Records {
        let (sender, asks) = mpsc::channel();
        std::thread::spawn(move || {
            for ask in asks {
                out.say(answer(ask, members.key()));
            }
        });
        Records(sender)
    }

    pub fn ask(&self, ask: Ask) {
        let _ = self.0.send(ask);
    }
}

fn answer(ask: Ask, key: &chain::SigningKey) -> Value {
    match ask {
        Ask::Sign(Sign { batch, records }) => {
            let signs: Vec<_> = records.iter().map(|one| sign_record(key, &one.0)).collect();
            json!({"is": "signed-records", "batch": batch, "signs": signs})
        }
        Ask::Check(Check { batch, records }) => {
            let good: Vec<bool> = records
                .iter()
                .map(|one| {
                    Hex::read(&one.sign)
                        .is_some_and(|sign| is_record_of(&one.key, &one.bytes.0, &sign))
                })
                .collect();
            json!({"is": "checked-records", "batch": batch, "good": good})
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::orders::{Order, read};

    fn said(order: Value, key: &chain::SigningKey) -> Value {
        match read(order.to_string().as_bytes(), false) {
            Ok(Order::Records(ask)) => answer(ask, key),
            _ => panic!("it was not read"),
        }
    }

    #[test]
    fn what_was_signed_is_good_and_one_wrong_spoils_no_other() {
        let key = chain::SigningKey::from_bytes(&[1; 32]);
        let public = Hex(key.verifying_key().to_bytes());
        let order = json!({"do": "sign-records", "batch": 7, "records": ["00ff", "", "aa"]});
        let signed = said(order, &key);
        assert_eq!(signed["is"], "signed-records");
        assert_eq!(signed["batch"], 7);
        let signs = signed["signs"].as_array().unwrap();
        assert_eq!(signs.len(), 3);
        let one = |bytes: &str, sign: &Value| json!({"key": public, "bytes": bytes, "sign": sign});
        let records = [
            one("00ff", &signs[0]),
            one("00fe", &signs[0]),
            one("", &signs[1]),
            one("aa", &json!("no hex")),
            one("aa", &signs[2]),
        ];
        let checked = said(
            json!({"do": "check-records", "batch": 8, "records": records}),
            &key,
        );
        assert_eq!(
            checked,
            json!({"is": "checked-records", "batch": 8, "good": [true, false, true, false, true]})
        );
    }

    #[test]
    fn what_is_not_bytes_is_refused_whole() {
        for records in [json!(["0"]), json!(["0G"]), json!([1]), json!("00")] {
            let order = json!({"do": "sign-records", "batch": 1, "records": records});
            assert!(read(order.to_string().as_bytes(), false).is_err());
        }
    }
}
