use std::collections::HashMap;
use std::net::{IpAddr, SocketAddr};
use std::path::PathBuf;

use chain::{Action, Hash, Hex, Key};
use iroh::RelayUrl;
use serde::{Deserialize, Deserializer};
use serde_json::{Map, Value};

use crate::records;

/// The secret half of the key of this PC. It has no `Debug`, so no text can be made of it.
#[derive(Deserialize)]
#[serde(transparent)]
pub struct Secret(Hex<32>);

impl std::ops::Deref for Secret {
    type Target = Hex<32>;

    fn deref(&self) -> &Hex<32> {
        &self.0
    }
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
pub struct Open {
    pub key: Secret,
    /// Absent only for who makes a network, or enters one with a code.
    pub network: Option<Hash>,
    pub relay: Option<String>,
    /// The address of the door on the server, `https://relay.example.com:8443`.
    pub door: Option<String>,
    /// Where to listen, `["0.0.0.0", "::"]` for all networks. There is no usual value, so that a test
    /// never listens to more than it says.
    pub listen: Vec<IpAddr>,
    /// The port of the last time, or 0 for a free one. `is-open` says which one it is.
    #[serde(default)]
    pub port: u16,
    /// Ask the modem to let connections in to the port.
    #[serde(default)]
    pub ask_modem: bool,
    /// The last addresses of others, as `is-on` and `way` said them.
    #[serde(default)]
    pub addresses: HashMap<Key, Vec<SocketAddr>>,
    /// Only with `--check`.
    #[serde(default)]
    pub check: Option<Check>,
}

impl Open {
    pub fn relay_url(&self) -> Result<Option<RelayUrl>, &'static str> {
        let url = self.relay.as_ref().map(|url| url.parse());
        url.transpose().map_err(|_| "bad-relay")
    }

    /// The certificate of a test that the door may have beside the ones that are known in public. Only
    /// for a door on this computer.
    pub fn root_of_door(&self) -> Result<Option<Vec<u8>>, &'static str> {
        let Some(root) = self.check.as_ref().and_then(|check| check.root.as_ref()) else {
            return Ok(None);
        };
        let port = self.door.as_ref().and_then(|url| url.strip_prefix(HERE));
        if !port.is_some_and(|port| port.parse::<u16>().is_ok()) {
            return Err("bad-door");
        }
        std::fs::read(root).map(Some).map_err(|_| "bad-door")
    }
}

/// Only a port may come after it.
const HERE: &str = "https://127.0.0.1:";

/// What only a test asks for.
#[derive(Default, Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
pub struct Check {
    pub protocol: Option<String>,
    #[serde(default)]
    pub relay_only: bool,
    /// Every PC counts as outside of the house, so the limit of the upload is for it too.
    #[serde(default)]
    pub outside: bool,
    /// These pieces go out with one wrong byte.
    #[serde(default)]
    pub wrong_pieces: Vec<u32>,
    /// After so many pieces a stream gives nothing more and says nothing.
    pub gives: Option<u32>,
    /// A download stands still for so many milliseconds before it does anything, as on a PC with
    /// much to do.
    #[serde(default)]
    pub begins_late: u64,
    /// The file of a certificate (DER) that a door on `https://127.0.0.1` may have.
    pub root: Option<PathBuf>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Members {
    changes: Vec<Value>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Sign {
    change: String,
    key: Option<Key>,
    person: Option<String>,
    name: Option<String>,
    pc: Option<String>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Send {
    to: Key,
    line: Map<String, Value>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ToHash {
    path: PathBuf,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Offer {
    file: Hash,
    path: PathBuf,
    #[serde(default, deserialize_with = "not_null")]
    to: Option<Vec<Key>>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Withdraw {
    file: Hash,
    path: PathBuf,
}

/// An empty field is no right for everybody.
fn not_null<'de, D: Deserializer<'de>>(from: D) -> Result<Option<Vec<Key>>, D::Error> {
    Vec::deserialize(from).map(Some)
}

/// The size comes from the host, who has it from a signed record.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Fetch {
    pub file: Hash,
    pub size: u64,
    /// Where it is put together. What is there of the last time is used.
    pub part: PathBuf,
    pub from: Vec<Key>,
    /// An older version, of which the equal pieces are taken. It is only read.
    pub old: Option<PathBuf>,
    /// The PCs that may have what is here of it, while it comes and from `part`. None is all members.
    #[serde(default, deserialize_with = "not_null")]
    pub to: Option<Vec<Key>>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Stop {
    file: Hash,
    part: Option<PathBuf>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Limit {
    upload: u64,
}

/// What the door is asked for. No `Debug` here either: a password and letters are in it.
#[derive(Deserialize)]
#[serde(tag = "do", rename_all = "kebab-case", deny_unknown_fields)]
pub enum AtDoor {
    Make {
        password: String,
        person: String,
        name: String,
        pc: String,
    },
    NewCode,
    StopCode,
    Enter {
        letters: String,
        name: String,
        pc: String,
    },
    /// After a start: this PC knocked before it.
    Wait {
        knock: Hash,
    },
    /// Says who knocks with these letters, from now on. No letters end it.
    Knocks {
        letters: Option<String>,
    },
    /// Lets in who knocks, as a PC of this person. Without a person it is a no.
    Answer {
        knock: Hash,
        person: Option<String>,
    },
    /// The fields are those of `sign`.
    #[serde(skip)]
    Change(Action),
}

impl AtDoor {
    pub fn word(&self) -> &'static str {
        match self {
            AtDoor::Make { .. } => "make",
            AtDoor::NewCode => "new-code",
            AtDoor::StopCode => "stop-code",
            AtDoor::Enter { .. } => "enter",
            AtDoor::Wait { .. } => "wait",
            AtDoor::Knocks { .. } => "knocks",
            AtDoor::Answer { .. } => "answer",
            AtDoor::Change(_) => "change",
        }
    }
}

pub enum Order {
    Open(Open),
    Door(AtDoor),
    /// The whole chain, or what comes after the changes that are known.
    Members {
        changes: Vec<Value>,
    },
    /// Signs the next change and gives it back. It counts only after it came with `members`.
    Sign(Action),
    /// Signs or checks the bytes of records of assets.
    Records(records::Ask),
    /// One line for another PC, on the stream `team`.
    Send {
        to: Key,
        line: Map<String, Value>,
    },
    /// Says the id of a file.
    Hash(PathBuf),
    /// These PCs may get this file, or all members. It is at this path.
    Offer(Hash, PathBuf, Option<Vec<Key>>),
    Withdraw(Hash, PathBuf),
    Fetch(Fetch),
    /// The download into this `part`, or each one of the file.
    Stop(Hash, Option<PathBuf>),
    /// Bytes for each second that go out of the house, 0 for no limit.
    Limit(u64),
}

/// The error is a word of ours and never the text of serde, which has parts of the line in it.
pub fn read(line: &[u8], is_check: bool) -> Result<Order, &'static str> {
    let mut fields: Map<String, Value> = serde_json::from_slice(line).map_err(|_| "not-json")?;
    let Some(Value::String(what)) = fields.remove("do") else {
        return Err("not-known");
    };
    let fields = Value::Object(fields);
    match what.as_str() {
        "open" => {
            let open: Open = serde_json::from_value(fields).map_err(|_| "bad-open")?;
            if open.listen.is_empty() || (open.check.is_some() && !is_check) {
                return Err("bad-open");
            }
            Ok(Order::Open(open))
        }
        "members" => {
            let Members { changes } = serde_json::from_value(fields).map_err(|_| "bad-members")?;
            Ok(Order::Members { changes })
        }
        "sign" | "change" => {
            let sign: Sign = serde_json::from_value(fields).map_err(|_| "bad-sign")?;
            let action =
                Action::from_fields(&sign.change, sign.key, sign.person, sign.name, sign.pc)
                    .ok_or("bad-sign")?;
            Ok(if what == "sign" {
                Order::Sign(action)
            } else {
                Order::Door(AtDoor::Change(action))
            })
        }
        "make" | "new-code" | "stop-code" | "enter" | "wait" | "knocks" | "answer" => {
            let mut fields = fields;
            fields["do"] = Value::String(what);
            let ask = serde_json::from_value(fields).map_err(|_| "bad-ask")?;
            Ok(Order::Door(ask))
        }
        "sign-records" => {
            let sign = serde_json::from_value(fields).map_err(|_| "bad-records")?;
            Ok(Order::Records(records::Ask::Sign(sign)))
        }
        "check-records" => {
            let check = serde_json::from_value(fields).map_err(|_| "bad-records")?;
            Ok(Order::Records(records::Ask::Check(check)))
        }
        "send" => {
            let Send { to, line } = serde_json::from_value(fields).map_err(|_| "bad-send")?;
            Ok(Order::Send { to, line })
        }
        "hash" => {
            let ToHash { path } = serde_json::from_value(fields).map_err(|_| "bad-hash")?;
            let order = path.is_absolute().then_some(Order::Hash(path));
            order.ok_or("bad-hash")
        }
        "offer" => {
            let Offer { file, path, to } =
                serde_json::from_value(fields).map_err(|_| "bad-offer")?;
            let order = path.is_absolute().then_some(Order::Offer(file, path, to));
            order.ok_or("bad-offer")
        }
        "withdraw" => {
            let Withdraw { file, path } =
                serde_json::from_value(fields).map_err(|_| "bad-offer")?;
            let order = path.is_absolute().then_some(Order::Withdraw(file, path));
            order.ok_or("bad-offer")
        }
        "fetch" => {
            let fetch: Fetch = serde_json::from_value(fields).map_err(|_| "bad-fetch")?;
            let mut paths = std::iter::once(&fetch.part).chain(&fetch.old);
            let is_right = paths.all(|path| path.is_absolute());
            is_right.then_some(Order::Fetch(fetch)).ok_or("bad-fetch")
        }
        "stop" => {
            let Stop { file, part } = serde_json::from_value(fields).map_err(|_| "bad-stop")?;
            Ok(Order::Stop(file, part))
        }
        "limit" => {
            let Limit { upload } = serde_json::from_value(fields).map_err(|_| "bad-limit")?;
            Ok(Order::Limit(upload))
        }
        _ => Err("not-known"),
    }
}
