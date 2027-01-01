use std::collections::HashMap;
use std::net::{IpAddr, SocketAddr};
use std::path::PathBuf;

use chain::{Action, Hash, Hex, Key};
use serde::Deserialize;
use serde_json::{Map, Value};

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
    /// Absent only for who makes a network.
    pub network: Option<Hash>,
    pub relay: Option<String>,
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
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Stop {
    file: Hash,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Limit {
    upload: u64,
}

pub enum Order {
    Open(Open),
    /// The whole chain, or what comes after the changes that are known.
    Members {
        changes: Vec<Value>,
    },
    /// Signs the next change and gives it back. It counts only after it came with `members`.
    Sign(Action),
    /// One line for another PC, on the stream `team`.
    Send {
        to: Key,
        line: Map<String, Value>,
    },
    /// Says the id of a file.
    Hash(PathBuf),
    /// Others may get this file. It is at this path.
    Offer(Hash, PathBuf),
    Withdraw(Hash, PathBuf),
    Fetch(Fetch),
    Stop(Hash),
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
        "sign" => {
            let sign: Sign = serde_json::from_value(fields).map_err(|_| "bad-sign")?;
            Action::from_fields(&sign.change, sign.key, sign.person, sign.name, sign.pc)
                .map(Order::Sign)
                .ok_or("bad-sign")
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
        "offer" | "withdraw" => {
            let Offer { file, path } = serde_json::from_value(fields).map_err(|_| "bad-offer")?;
            if !path.is_absolute() {
                return Err("bad-offer");
            }
            Ok(if what == "offer" {
                Order::Offer(file, path)
            } else {
                Order::Withdraw(file, path)
            })
        }
        "fetch" => {
            let fetch: Fetch = serde_json::from_value(fields).map_err(|_| "bad-fetch")?;
            let mut paths = std::iter::once(&fetch.part).chain(&fetch.old);
            let is_right = paths.all(|path| path.is_absolute());
            is_right.then_some(Order::Fetch(fetch)).ok_or("bad-fetch")
        }
        "stop" => {
            let Stop { file } = serde_json::from_value(fields).map_err(|_| "bad-stop")?;
            Ok(Order::Stop(file))
        }
        "limit" => {
            let Limit { upload } = serde_json::from_value(fields).map_err(|_| "bad-limit")?;
            Ok(Order::Limit(upload))
        }
        _ => Err("not-known"),
    }
}
