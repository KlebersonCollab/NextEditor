//! nextlink: the connections between the computers of a team, for the host of NextEditor.
//!
//! Lines of JSON in: `open`, `members`, `sign`, `send`, and for files `hash`, `offer`, `withdraw`,
//! `fetch`, `stop`, `limit`. Lines of JSON out: `is-open`, `relay`, `members`, `signed`, `is-on`,
//! `way`, `came`, `is-off`, `failed`, `bad-command`, and for files `hashed`, `piece-count`, `whole`,
//! `gone`, `gave`, `wrong-piece`. The fields of the first ones are in `orders.rs`. It ends when its
//! input ends.
//!
//! The key of this PC comes only with `open`, and no error says what was in a line.

mod lines;
mod net;
mod orders;
mod out;
mod pieces;
mod streams;
mod why;

use std::process::ExitCode;
use std::sync::Arc;
use std::time::{SystemTime, UNIX_EPOCH};

use chain::{Action, Chain, Change, Hash, Refusal, SigningKey};
use serde_json::{Value, json};
use tokio::io::BufReader;

use lines::Line;
use net::Net;
use orders::{Open, Order};
use out::Out;

/// 10 thousand changes, each with the longest names.
const ORDER_LIMIT: usize = 8 << 20;

/// What is there after `open`.
struct Link {
    net: Arc<Net>,
    key: SigningKey,
    network: Option<Hash>,
    chain: Option<Chain>,
}

impl Link {
    async fn open(open: Open, out: &Out) -> Result<Link, String> {
        let key = SigningKey::from_bytes(&open.key.0);
        let network = open.network;
        let net = Net::open(open, out.clone()).await?;
        Ok(Link {
            net,
            key,
            network,
            chain: None,
        })
    }

    fn members(&mut self, changes: Vec<Value>) -> Result<Value, &'static str> {
        let changes: Vec<Change> = changes
            .into_iter()
            .map(serde_json::from_value)
            .collect::<Result<_, _>>()
            .map_err(|_| "not-a-change")?;
        match &mut self.chain {
            Some(chain) => {
                chain.join(&changes).map_err(Refusal::word)?;
            }
            None => {
                let chain = Chain::read(&changes, self.network).map_err(Refusal::word)?;
                self.chain = Some(chain);
            }
        }
        let chain = self.chain.as_ref().ok_or("nothing")?;
        self.net.set_members(chain.team().pcs().keys());
        Ok(self.told(chain))
    }

    fn told(&self, chain: &Chain) -> Value {
        let team = chain.team();
        let me = chain::Hex(self.key.verifying_key().to_bytes());
        let persons: Vec<Value> = team
            .persons()
            .iter()
            .map(|(id, person)| {
                let pcs: Vec<Value> = team
                    .pcs()
                    .iter()
                    .filter(|(_, pc)| pc.person == *id)
                    .map(|(key, pc)| json!({"id": key, "pc": pc.name}))
                    .collect();
                json!({"person": id, "name": person.name, "role": person.role.word(), "pcs": pcs})
            })
            .collect();
        json!({
            "is": "members", "network": chain.network(), "number": chain.changes().len(),
            "me": team.pcs().get(&me).map(|pc| &pc.person), "persons": persons,
        })
    }

    fn sign(&self, action: Action) -> Result<Value, &'static str> {
        let time = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map_or(0, |time| time.as_secs());
        let change = match (&self.chain, action) {
            (Some(chain), action) => chain.next(&self.key, action, time),
            (None, Action::Make { person, name, pc }) if self.network.is_none() => {
                Chain::make(&self.key, person, name, pc, time)
            }
            (None, _) => return Err("no-members-yet"),
        };
        let change = change.map_err(Refusal::word)?;
        Ok(json!({"is": "signed", "change": change}))
    }

    fn follow(&mut self, order: Order, out: &Out) {
        let (what, done) = match order {
            Order::Open(_) => return out.say(json!({"is": "bad-command", "why": "already-open"})),
            Order::Members { changes } => ("members", self.members(changes)),
            Order::Sign(action) => ("sign", self.sign(action)),
            Order::Send { to, line } => {
                if let Err(why) = self.net.send(&to, &line) {
                    out.say(json!({"is": "failed", "what": "send", "id": to, "why": why}));
                }
                return;
            }
            Order::Hash(path) => return self.net.pieces().hash(path),
            Order::Offer(file, path) => return self.net.pieces().offer(file, path),
            Order::Withdraw(file, path) => return self.net.pieces().withdraw(file, &path),
            Order::Fetch(fetch) => return self.net.pieces().fetch(&self.net, fetch),
            Order::Stop(file) => return self.net.pieces().stop(&file),
            Order::Limit(upload) => return self.net.pieces().limit(upload),
        };
        out.say(done.unwrap_or_else(|why| json!({"is": "failed", "what": what, "why": why})));
    }
}

#[tokio::main]
async fn main() -> ExitCode {
    let mut is_check = false;
    for arg in std::env::args().skip(1) {
        if arg != "--check" {
            eprintln!("nextlink is started by NextEditor and takes no arguments");
            return ExitCode::from(2);
        }
        is_check = true;
    }
    let out = Out::start();
    let mut input = BufReader::new(tokio::io::stdin());
    let mut link: Option<Link> = None;
    loop {
        let line = match lines::next(&mut input, ORDER_LIMIT).await {
            Ok(Line::Text(line)) => line,
            Ok(Line::TooLong) => {
                out.say(json!({"is": "bad-command", "why": "too-long"}));
                if lines::skip(&mut input).await.is_err() {
                    break;
                }
                continue;
            }
            Ok(Line::End) | Err(_) => break,
        };
        match (orders::read(&line, is_check), &mut link) {
            (Err(why), _) => out.say(json!({"is": "bad-command", "why": why})),
            (Ok(order), Some(link)) => link.follow(order, &out),
            (Ok(Order::Open(open)), None) => match Link::open(open, &out).await {
                Ok(opened) => link = Some(opened),
                Err(why) => out.say(json!({"is": "failed", "what": "open", "why": why})),
            },
            (Ok(_), None) => out.say(json!({"is": "bad-command", "why": "not-open"})),
        }
    }
    if let Some(link) = link {
        link.net.close().await;
    }
    out.end().await;
    ExitCode::SUCCESS
}
