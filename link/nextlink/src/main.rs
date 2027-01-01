//! nextlink: the connections between the computers of a team, for the host of NextEditor.
//!
//! Lines of JSON in: `open`, `members`, `sign`, `send`, for the door on the server `make`,
//! `new-code`, `stop-code`, `enter`, `wait`, `knocks`, `answer`, `change`, for records of assets
//! `sign-records` and `check-records`, and for files `hash`, `offer`, `withdraw`, `fetch`, `stop`,
//! `limit`. Lines of JSON out: `is-open`, `relay`, `members`,
//! `signed`, `signed-records`, `checked-records`, `is-on`, `way`, `came`, `is-off`, `failed`, `bad-command`, of the door `door`, `made`,
//! `code`, `no-code`, `knocked`, `not-let-in`, `knocks`, `answered`, `changed`, `taken-out`, and for
//! files `hashed`, `piece-count`, `whole`, `gone`, `gave`, `wrong-piece`. The fields of the first
//! ones are in `orders.rs`. It ends when its input ends.
//!
//! The key of this PC comes only with `open`, and no error says what was in a line.

mod door;
mod lines;
mod members;
mod net;
mod orders;
mod out;
mod pieces;
mod records;
mod streams;
mod why;

use std::process::ExitCode;
use std::sync::Arc;

use chain::SigningKey;
use door_talk::Door;
use serde_json::json;
use tokio::io::BufReader;
use tokio::sync::mpsc;

use door::failed;
use lines::Line;
use members::Members;
use net::Net;
use orders::{AtDoor, Open, Order};
use out::Out;
use records::Records;

/// 10 thousand changes, each with the longest names.
const ORDER_LIMIT: usize = 8 << 20;

/// What is there after `open`.
struct Link {
    net: Arc<Net>,
    members: Arc<Members>,
    records: Records,
    door: Option<mpsc::UnboundedSender<AtDoor>>,
}

impl Link {
    async fn open(open: Open, out: &Out) -> Result<Link, String> {
        let key = SigningKey::from_bytes(&open.key.0);
        let (network, relay) = (open.network, open.relay_url()?);
        let roots: Vec<_> = open.root_of_door()?.into_iter().map(Into::into).collect();
        let door = open.door.as_ref().map(|url| Door::new(url, roots, None));
        let door = door.transpose().map_err(|_| "bad-door")?;
        let net = Net::open(open, out.clone()).await?;
        let members = Arc::new(Members::new(
            net.clone(),
            out.clone(),
            key,
            network,
            relay,
            door.is_some(),
        ));
        let door = door.map(|door| door::start(door, members.clone(), net.clone(), out.clone()));
        let records = Records::start(members.clone(), out.clone());
        Ok(Link {
            net,
            members,
            records,
            door,
        })
    }

    fn follow(&self, order: Order, out: &Out) {
        match order {
            Order::Open(_) => out.say(json!({"is": "bad-command", "why": "already-open"})),
            Order::Members { changes } => {
                if let Err(why) = self.members.take_from_host(changes) {
                    out.say(failed("members", why));
                }
            }
            Order::Sign(action) => out.say(match self.members.sign(action) {
                Ok(change) => json!({"is": "signed", "change": change}),
                Err(why) => failed("sign", why),
            }),
            Order::Door(ask) => {
                let what = ask.word();
                let done = self
                    .door
                    .as_ref()
                    .is_some_and(|door| door.send(ask).is_ok());
                if !done {
                    out.say(failed(what, "no-door"));
                }
            }
            Order::Records(ask) => self.records.ask(ask),
            Order::Send { to, line } => {
                if let Err(why) = self.net.send(&to, &line) {
                    out.say(json!({"is": "failed", "what": "send", "id": to, "why": why}));
                }
            }
            Order::Hash(path) => self.net.pieces().hash(path),
            Order::Offer(file, path, to) => self.net.pieces().offer(file, path, to),
            Order::Withdraw(file, path) => self.net.pieces().withdraw(file, &path),
            Order::Fetch(fetch) => self.net.pieces().fetch(&self.net, fetch),
            Order::Stop(file, part) => self.net.pieces().stop(&file, part.as_deref()),
            Order::Limit(upload) => self.net.pieces().limit(upload),
        }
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
        match (orders::read(&line, is_check), &link) {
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
