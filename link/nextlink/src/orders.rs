use std::collections::HashMap;
use std::net::{IpAddr, SocketAddr};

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
        _ => Err("not-known"),
    }
}
