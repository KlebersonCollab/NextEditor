//! One computer that speaks with a door: for the tests, and to try a server by hand. A line of JSON
//! in, a line of JSON out. The fields of each `do` are in [`Do`].

use std::error::Error;
use std::io::{BufRead, Write};
use std::net::IpAddr;
use std::time::{SystemTime, UNIX_EPOCH};

use chain::{Action, Chain, Change, Hash, Hex, Key, SigningKey};
use door_talk::{Answered, Ask, Code, Door, Failed, Invitation, Kept, Knock, Signed, number_of};
use serde::Deserialize;
use serde_json::{Value, json};

#[derive(Deserialize)]
#[serde(tag = "do", rename_all = "kebab-case")]
enum Do {
    /// Who this computer is. `from` is the address that it calls from.
    Open {
        door: String,
        key: Hex<32>,
        from: Option<IpAddr>,
    },
    Make {
        password: String,
        person: String,
        name: String,
        pc: String,
    },
    NewCode {
        name: String,
        relay: String,
    },
    NoCode,
    Invitation {
        code: String,
    },
    Knock {
        code: String,
        name: String,
        pc: String,
    },
    Look {
        knock: Hash,
    },
    /// Those that the code of the last `new-code` opens, and the count of the others.
    Knocks,
    Answer {
        knock: Hash,
        yes: bool,
    },
    /// Gets the list, of `network` when it is the first time.
    Chain {
        network: Option<Hash>,
    },
    /// Signs what comes next in the list as it is known here. It is not sent.
    Sign {
        change: String,
        key: Option<Key>,
        person: Option<String>,
        name: Option<String>,
        pc: Option<String>,
    },
    Put {
        change: Change,
    },
    /// The body of a signed ask, so that a test can send it in its own way.
    Signed {
        ask: Ask,
        network: Option<Hash>,
        time: Option<u64>,
    },
}

#[derive(Default)]
struct Pc {
    door: Option<Door>,
    key: Option<SigningKey>,
    network: Option<Hash>,
    chain: Option<Chain>,
    code: Option<Code>,
}

type Said = Result<Value, Box<dyn Error>>;

impl Pc {
    async fn say(&mut self, line: &str) -> Said {
        let what = serde_json::from_str(line)?;
        if let Do::Open { door, key, from } = &what {
            let key = SigningKey::from_bytes(&key.0);
            let id: Key = Hex(key.verifying_key().to_bytes());
            self.door = Some(Door::new(door, Vec::new(), *from)?);
            self.key = Some(key);
            return Ok(json!({ "id": id }));
        }
        let door = self.door.as_ref().ok_or("not open")?;
        let key = self.key.as_ref().ok_or("not open")?;
        let network = || self.network.ok_or("no network");
        match what {
            Do::Open { .. } => {}
            Do::Make {
                password,
                person,
                name,
                pc,
            } => {
                let change = Chain::make(key, person, name, pc, now())?;
                door.make(password, change.clone()).await?;
                let chain = Chain::read(&[change], None)?;
                self.network = Some(chain.network());
                self.chain = Some(chain);
                return Ok(json!({ "network": self.network }));
            }
            Do::NewCode { name, relay } => {
                let invitation = Invitation {
                    network: network()?,
                    by: Hex(key.verifying_key().to_bytes()),
                    name,
                    relay,
                };
                let code = Code::new();
                door.put_code(key, &code, &invitation).await?;
                let said = json!({ "code": code.to_string(), "name": code.name() });
                self.code = Some(code);
                return Ok(said);
            }
            Do::NoCode => {
                let _: Kept = door.ask(key, network()?, &Ask::NoCode).await?;
            }
            Do::Invitation { code } => {
                let code = Code::read(&code).ok_or("no-such-code")?;
                let invitation = door.invitation(&code).await?;
                self.network = Some(invitation.network);
                return Ok(serde_json::to_value(invitation)?);
            }
            Do::Knock { code, name, pc } => {
                let code = Code::read(&code).ok_or("no-such-code")?;
                let knock = Knock::new(&code, key, name, pc);
                let name = door.knock(&code, &knock).await?;
                return Ok(json!({ "knock": name, "number": number_of(&code, &knock.key) }));
            }
            Do::Look { knock } => {
                let is: Answered = door.look(knock).await?;
                return Ok(json!({ "is": is }));
            }
            Do::Knocks => {
                let got = door.knocks(key, network()?).await?;
                let code = self.code.as_ref().ok_or("no code")?;
                let count = got.len();
                let knocks: Vec<_> = got
                    .iter()
                    .filter_map(|one| {
                        let knock = code.open_knock(&one.sealed)?;
                        Some(json!({
                            "knock": one.knock, "key": knock.key, "name": knock.name,
                            "pc": knock.pc, "number": number_of(code, &knock.key),
                        }))
                    })
                    .collect();
                return Ok(json!({ "others": count - knocks.len(), "knocks": knocks }));
            }
            Do::Answer { knock, yes } => {
                let ask = Ask::Answer { knock, yes };
                let _: Kept = door.ask(key, network()?, &ask).await?;
            }
            Do::Chain { network: named } => {
                let network = named.map_or_else(network, Ok)?;
                let last = door.chain(key, network, &mut self.chain).await?;
                self.network = Some(network);
                let changes = self.chain.as_ref().map(Chain::changes);
                return Ok(json!({ "last": last, "changes": changes }));
            }
            Do::Sign {
                change,
                key: other,
                person,
                name,
                pc,
            } => {
                let action = Action::from_fields(&change, other, person, name, pc)
                    .ok_or("not a change with its fields")?;
                let chain = self.chain.as_ref().ok_or("no list")?;
                return Ok(json!({ "change": chain.next(key, action, now())? }));
            }
            Do::Put { change } => {
                return Ok(json!({ "last": door.change(key, network()?, change).await?.last }));
            }
            Do::Signed {
                ask,
                network: named,
                time,
            } => {
                let network = named.map_or_else(network, Ok)?;
                let signed = Signed::new(key, network, time.unwrap_or_else(now), &ask);
                return Ok(serde_json::to_value(signed)?);
            }
        }
        Ok(json!({}))
    }
}

fn now() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |time| time.as_secs())
}

#[tokio::main(flavor = "current_thread")]
async fn main() -> Result<(), Box<dyn Error>> {
    let mut pc = Pc::default();
    for line in std::io::stdin().lock().lines() {
        let said =
            pc.say(&line?)
                .await
                .unwrap_or_else(|error| match error.downcast_ref::<Failed>() {
                    Some(Failed::No(no)) => json!(no),
                    Some(failed) => json!({ "why": failed.word(), "text": failed.to_string() }),
                    None => json!({ "why": error.to_string() }),
                });
        let mut out = std::io::stdout().lock();
        writeln!(out, "{said}")?;
        out.flush()?;
    }
    Ok(())
}
