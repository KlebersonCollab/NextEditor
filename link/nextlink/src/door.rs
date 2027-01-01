//! What this PC says to the door on the server. One ask at a time, so a change is signed after the
//! one before it is in the list.
//!
//! The letters of a code are in no line but `code`, the password is in none, and no error has them.

use std::sync::Arc;
use std::time::Duration;

use chain::{Action, Chain, Change, Hash, Key, MAX_NAME, MAX_PC, is_name};
use door_talk::{Answered, Ask, Code, Door, Failed, Invitation, Kept, Knock, number_of};
use iroh::RelayUrl;
use serde_json::{Value, json};
use tokio::sync::mpsc;
use tokio::time::{Instant, sleep_until, timeout};

use crate::members::Members;
use crate::net::Net;
use crate::orders::AtDoor;
use crate::out::Out;

/// So long the connections of the start wait for the newest list.
const START: Duration = Duration::from_secs(5);
/// The door did not give the list, so it is asked again.
const AGAIN: Duration = Duration::from_secs(30);

/// Who waits, and an owner who looks for knocks, ask often only at first: then somebody is looking
/// at the screen. An address may ask 120 times in a minute.
const SOON: Duration = Duration::from_secs(5);
const LATER: Duration = Duration::from_secs(30);
const AT_FIRST: Duration = Duration::from_secs(10 * 60);

/// The "yes" can be lost when the list has this PC already, so each so many times the list is asked
/// for too.
const LIST_EVERY: u32 = 6;

/// Why an order was not done.
struct Not {
    why: String,
    /// In how many seconds it can be said again.
    again: Option<u64>,
}

impl From<&str> for Not {
    fn from(why: &str) -> Not {
        Not {
            why: why.into(),
            again: None,
        }
    }
}

impl From<Failed> for Not {
    fn from(failed: Failed) -> Not {
        Not {
            why: failed.word().into(),
            again: match &failed {
                Failed::No(no) => no.again,
                _ => None,
            },
        }
    }
}

/// Something that is asked again and again.
struct Turns {
    since: Instant,
    at: Instant,
    count: u32,
}

impl Turns {
    fn new() -> Turns {
        let now = Instant::now();
        Turns {
            since: now,
            at: now,
            count: 0,
        }
    }

    fn next(&mut self) {
        let is_first = self.since.elapsed() < AT_FIRST;
        self.at = Instant::now() + if is_first { SOON } else { LATER };
        self.count += 1;
    }
}

/// An owner looks who knocks with this code.
struct Looks {
    code: Code,
    /// The door said if it knows this code. Another owner may have stopped it while this PC was off.
    is_asked: bool,
    turns: Turns,
    open: Vec<Open>,
    said: Option<Value>,
}

/// Who knocks, with all the knocks of that PC: one whose answer was lost knocks twice.
struct Open {
    names: Vec<Hash>,
    knock: Knock,
    number: String,
    time: u64,
}

struct Desk {
    door: Door,
    members: Arc<Members>,
    net: Arc<Net>,
    out: Out,
    /// The door is asked for the list again then.
    list_at: Option<Instant>,
    /// What was said of the door, and why it gives no list.
    said_on: Option<bool>,
    said_list: Option<String>,
    looks: Option<Looks>,
    /// This PC knocked, and waits for the answer.
    waits: Option<(Hash, Turns)>,
    /// The network that was made when the answer was lost. The door takes the same one again.
    made: Option<Change>,
}

/// The orders go to the one that is given back.
pub fn start(
    door: Door,
    members: Arc<Members>,
    net: Arc<Net>,
    out: Out,
) -> mpsc::UnboundedSender<AtDoor> {
    let (sender, orders) = mpsc::unbounded_channel();
    let desk = Desk {
        door,
        members,
        net,
        out,
        list_at: None,
        said_on: None,
        said_list: None,
        looks: None,
        waits: None,
        made: None,
    };
    tokio::spawn(desk.run(orders));
    sender
}

pub fn failed(what: &str, why: &str) -> Value {
    json!({"is": "failed", "what": what, "why": why})
}

impl Desk {
    async fn run(mut self, mut orders: mpsc::UnboundedReceiver<AtDoor>) {
        let net = self.net.clone();
        loop {
            let turns = [
                self.list_at,
                self.looks.as_ref().map(|looks| looks.turns.at),
                self.waits.as_ref().map(|(_, turns)| turns.at),
            ];
            let next = turns.into_iter().flatten().min();
            tokio::select! {
                order = orders.recv() => match order {
                    Some(order) => self.follow(order).await,
                    None => return,
                },
                () = net.look.notified() => self.list().await,
                () = sleep_until(next.unwrap_or_else(Instant::now)), if next.is_some() => {
                    self.take_turns().await;
                }
            }
            if self.members.is_out() {
                (self.list_at, self.looks, self.waits) = (None, None, None);
            }
        }
    }

    async fn take_turns(&mut self) {
        let now = Instant::now();
        if self.list_at.is_some_and(|at| at <= now) {
            self.list().await;
        }
        if self.looks.as_ref().is_some_and(|one| one.turns.at <= now) {
            self.look_for_knocks().await;
        }
        if self.waits.as_ref().is_some_and(|(_, one)| one.at <= now) {
            self.look_for_answer().await;
        }
    }

    async fn follow(&mut self, order: AtDoor) {
        let what = order.word();
        let done = if self.members.is_out() {
            Err("taken-out".into())
        } else {
            match order {
                AtDoor::Make {
                    password,
                    person,
                    name,
                    pc,
                } => self.make(password, Action::Make { person, name, pc }).await,
                AtDoor::NewCode => self.new_code().await,
                AtDoor::StopCode => self.stop_code().await,
                AtDoor::Enter { letters, name, pc } => self.enter(&letters, name, pc).await,
                AtDoor::Wait { knock } => {
                    self.waits = Some((knock, Turns::new()));
                    return;
                }
                AtDoor::Knocks { letters } => self.knocks(letters.as_deref()),
                AtDoor::Answer { knock, person } => self.answer(knock, person).await,
                AtDoor::Change(action) => self
                    .change(action)
                    .await
                    .map(|()| Some(json!({"is": "changed"}))),
            }
        };
        match done {
            Ok(Some(said)) => self.out.say(said),
            Ok(None) => {}
            Err(not) => {
                let mut said = failed(what, &not.why);
                if let Some(again) = not.again {
                    said["again"] = json!(again);
                }
                self.out.say(said);
            }
        }
    }

    /// Each answer of the door comes by here: it says if the door is on, and if this PC is out.
    fn saw<T>(&mut self, answer: Result<T, Failed>) -> Result<T, Failed> {
        let is_on = !matches!(answer, Err(Failed::Off(_)));
        if self.said_on != Some(is_on) {
            self.said_on = Some(is_on);
            self.out.say(json!({"is": "door", "on": is_on}));
        }
        if !is_on && self.members.is_asked() {
            self.list_at.get_or_insert_with(|| Instant::now() + AGAIN);
        }
        if let Err(Failed::No(no)) = &answer
            && no.why == "taken-out"
        {
            self.members.taken_out();
        }
        answer
    }

    fn network(&self) -> Result<Hash, Not> {
        self.members.network().ok_or("no-members-yet".into())
    }

    // The list.

    /// Brings the list here up to date, and the one at the door when that is an old copy.
    async fn bring(&self, network: Hash, chain: &mut Option<Chain>) -> Result<(), Failed> {
        let key = self.members.key();
        let last = self.door.chain(key, network, chain).await?;
        let ours = chain.as_ref().map(Chain::changes).unwrap_or_default();
        let start = usize::try_from(last).unwrap_or(usize::MAX);
        for change in ours.get(start..).unwrap_or_default() {
            self.door.change(key, network, change.clone()).await?;
        }
        Ok(())
    }

    async fn list(&mut self) {
        let Some(network) = self.members.network() else {
            return;
        };
        if !self.members.is_asked() || self.members.is_out() {
            return;
        }
        self.list_at = None;
        let mut chain = self.members.chain();
        let got = if self.members.is_ready() {
            self.bring(network, &mut chain).await
        } else {
            let got = timeout(START, self.bring(network, &mut chain)).await;
            got.unwrap_or_else(|_| Err(Failed::Off("it is too slow".into())))
        };
        let mut why = self.saw(got).err().map(|failed| failed.word().to_owned());
        if self.members.is_out() {
            return;
        }
        // Also after a failure: what came until then counts, and the start waits no longer.
        if let Some(chain) = &chain
            && let Err(refusal) = self.members.take_from_door(chain)
        {
            why = Some(refusal.word().into());
        }
        if why.is_some() {
            self.list_at = Some(Instant::now() + AGAIN);
        }
        if why != self.said_list {
            if let Some(why) = &why
                && why != "door-is-off"
            {
                self.out.say(failed("list", why));
            }
            self.said_list = why;
        }
    }

    /// The door takes a change first, and only then it is in the list here.
    async fn change(&mut self, action: Action) -> Result<(), Not> {
        let network = self.network()?;
        let mut is_second = false;
        loop {
            let change = self.members.sign(action.clone())?;
            let key = self.members.key();
            let got = self.door.change(key, network, change.clone()).await;
            match self.saw(got) {
                Ok(_) => return self.count(change),
                // Another owner was sooner. Who pressed has to see what that one did.
                Err(Failed::No(no)) if no.why == "taken" => {
                    self.list().await;
                    return Err("look-again".into());
                }
                // The door has an old copy. It gets what it lost, and then this change.
                Err(Failed::No(no)) if no.why == "missing-number" && !is_second => {
                    self.list().await;
                    is_second = true;
                }
                Err(failed) => return Err(failed.into()),
            }
        }
    }

    fn count(&self, change: Change) -> Result<(), Not> {
        let chain = match self.members.chain() {
            Some(mut chain) => chain.join(&[change]).map(|_| chain),
            None => Chain::read(&[change], None),
        };
        let chain = chain.map_err(|refusal| refusal.word())?;
        let done = self.members.take_from_door(&chain);
        done.map_err(|refusal| refusal.word().into())
    }

    async fn make(&mut self, password: String, action: Action) -> Result<Option<Value>, Not> {
        if self.members.network().is_some() {
            return Err("already-in".into());
        }
        let change = match self.made.take() {
            Some(made) if made.action == action => made,
            _ => self.members.sign(action)?,
        };
        let got = self.door.make(password, change.clone()).await;
        if let Err(failed) = self.saw(got) {
            self.made = Some(change);
            return Err(failed.into());
        }
        self.count(change)?;
        Ok(Some(json!({"is": "made"})))
    }

    // The code, and who knocks with it.

    async fn new_code(&mut self) -> Result<Option<Value>, Not> {
        let network = self.network()?;
        let chain = self.members.chain().ok_or("no-members-yet")?;
        let (team, me) = (chain.team(), self.members.me());
        let pc = team.pcs().get(&me).ok_or("not-a-member")?;
        let person = team.persons().get(&pc.person).ok_or("not-a-member")?;
        let invitation = Invitation {
            network,
            by: me,
            name: person.name.clone(),
            relay: self.members.relay().ok_or("no-relay")?.to_string(),
        };
        let code = Code::new();
        let key = self.members.key();
        let got = self.door.put_code(key, &code, &invitation).await;
        self.saw(got)?;
        Ok(Some(json!({"is": "code", "letters": code.to_string()})))
    }

    async fn stop_code(&mut self) -> Result<Option<Value>, Not> {
        let network = self.network()?;
        let key = self.members.key();
        let got: Result<Kept, Failed> = self.door.ask(key, network, &Ask::NoCode).await;
        self.saw(got)?;
        self.looks = None;
        Ok(Some(json!({"is": "no-code"})))
    }

    fn knocks(&mut self, letters: Option<&str>) -> Result<Option<Value>, Not> {
        self.looks = match letters {
            Some(letters) => Some(Looks {
                code: Code::read(letters).ok_or("no-such-code")?,
                is_asked: false,
                turns: Turns::new(),
                open: Vec::new(),
                said: None,
            }),
            None => None,
        };
        Ok(None)
    }

    async fn look_for_knocks(&mut self) {
        let Some(network) = self.members.network() else {
            self.looks = None;
            return self.out.say(failed("knocks", "no-members-yet"));
        };
        if let Some(looks) = self.looks.as_ref().filter(|looks| !looks.is_asked) {
            let got = self.door.invitation(&looks.code).await;
            let is_gone = match self.saw(got) {
                Ok(_) => Some(false),
                Err(Failed::No(no)) if no.why == "no-such-code" => Some(true),
                Err(_) => None, // it is asked again with the next look
            };
            if is_gone == Some(true) {
                self.out.say(failed("knocks", "no-such-code"));
            }
            self.looks
                .iter_mut()
                .for_each(|looks| looks.is_asked = is_gone.is_some());
        }
        let got = self.door.knocks(self.members.key(), network).await;
        let got = self.saw(got);
        let Some(looks) = &mut self.looks else { return };
        looks.turns.next();
        let got = match got {
            Ok(got) => got,
            Err(Failed::No(no)) if matches!(&*no.why, "no-right" | "not-a-member") => {
                self.looks = None;
                return self.out.say(failed("knocks", &no.why));
            }
            Err(_) => return,
        };
        let (mut open, mut others): (Vec<Open>, usize) = (Vec::new(), 0);
        for one in got {
            let Some(knock) = looks.code.open_knock(&one.sealed) else {
                others += 1;
                continue;
            };
            if let Some(known) = open.iter_mut().find(|open| open.knock.key == knock.key) {
                known.names.push(one.knock);
                continue;
            }
            open.push(Open {
                names: vec![one.knock],
                number: number_of(&looks.code, &knock.key),
                knock,
                time: one.time,
            });
        }
        let knocks: Vec<Value> = open
            .iter()
            .map(|one| {
                json!({
                    "knock": one.names[0], "id": one.knock.key, "name": one.knock.name,
                    "pc": one.knock.pc, "number": one.number, "time": one.time,
                })
            })
            .collect();
        looks.open = open;
        let said = json!({"is": "knocks", "knocks": knocks, "others": others});
        if looks.said.as_ref() != Some(&said) {
            self.out.say(said.clone());
            looks.said = Some(said);
        }
    }

    fn opened(&self, name: &Hash) -> Option<(Vec<Hash>, Knock)> {
        let open = &self.looks.as_ref()?.open;
        let one = open.iter().find(|one| one.names.contains(name))?;
        Some((one.names.clone(), one.knock.clone()))
    }

    /// Lets in who knocks as a PC of `person`, or says no when there is none.
    async fn answer(&mut self, name: Hash, person: Option<String>) -> Result<Option<Value>, Not> {
        let network = self.network()?;
        let yes = person.is_some();
        let (names, knock) = self.opened(&name).ok_or("gone")?;
        if let Some(person) = person {
            self.let_in(knock, person).await?;
        }
        for one in names {
            let ask = Ask::Answer { knock: one, yes };
            let key = self.members.key();
            let got: Result<Kept, Failed> = self.door.ask(key, network, &ask).await;
            // The list has them, and who waits asks for it too. So only a lost "no" is a failure.
            if let Err(failed) = self.saw(got)
                && !yes
            {
                return Err(failed.into());
            }
        }
        if let Some(looks) = &mut self.looks {
            looks.turns.at = Instant::now();
        }
        Ok(Some(json!({"is": "answered", "knock": name, "yes": yes})))
    }

    fn is_in(&self, key: &Key) -> bool {
        let chain = self.members.chain();
        chain.is_some_and(|chain| chain.team().pcs().contains_key(key))
    }

    async fn let_in(&mut self, knock: Knock, person: String) -> Result<(), Not> {
        if self.is_in(&knock.key) {
            return Ok(());
        }
        let chain = self.members.chain().ok_or("no-members-yet")?;
        let known = chain.team().persons().get(&person);
        let action = Action::Add {
            key: knock.key,
            name: known.map_or(knock.name, |known| known.name.clone()),
            person,
            pc: knock.pc,
        };
        match self.change(action).await {
            // Another owner let the same PC in.
            Err(_) if self.is_in(&knock.key) => Ok(()),
            done => done,
        }
    }

    // A new member.

    async fn enter(
        &mut self,
        letters: &str,
        name: String,
        pc: String,
    ) -> Result<Option<Value>, Not> {
        let code = Code::read(letters).ok_or("no-such-code")?;
        // The owner could not open such a knock, and would never see it.
        if !is_name(&name, MAX_NAME) || !is_name(&pc, MAX_PC) {
            return Err("bad-text".into());
        }
        let got = self.door.invitation(&code).await;
        let invitation = self.saw(got)?;
        let relay: RelayUrl = invitation.relay.parse().map_err(|_| "bad-invitation")?;
        self.members.enter(invitation.network, relay)?;
        let knock = Knock::new(&code, self.members.key(), name, pc);
        let got = self.door.knock(&code, &knock).await;
        let name = self.saw(got)?;
        let mut turns = Turns::new();
        turns.next();
        self.waits = Some((name, turns));
        Ok(Some(json!({
            "is": "knocked", "knock": name, "number": number_of(&code, &knock.key),
            "network": invitation.network, "relay": invitation.relay,
            "by": invitation.by, "name": invitation.name,
        })))
    }

    async fn look_for_answer(&mut self) {
        let Some((knock, turns)) = &mut self.waits else {
            return;
        };
        let (knock, is_turn_of_list) = (*knock, turns.count.is_multiple_of(LIST_EVERY));
        turns.next();
        let Some(network) = self.members.network() else {
            self.waits = None;
            return self.out.say(failed("wait", "no-network"));
        };
        let got = self.door.look(knock).await;
        let is = match self.saw(got) {
            Ok(Answered::No) => return self.not_let_in(knock, "no"),
            Ok(is) => Some(is),
            Err(Failed::No(no)) if no.why == "gone" => None,
            Err(_) => return,
        };
        if is == Some(Answered::Waits) && !is_turn_of_list {
            return;
        }
        let mut chain = self.members.chain();
        let got = self.bring(network, &mut chain).await;
        match self.saw(got) {
            Ok(()) => {
                self.waits = None;
                if let Some(chain) = &chain
                    && let Err(refusal) = self.members.take_from_door(chain)
                {
                    self.out.say(failed("wait", refusal.word()));
                }
            }
            // The code was stopped or is too old, and nobody let this PC in.
            Err(Failed::No(no)) if no.why == "not-a-member" && is.is_none() => {
                self.not_let_in(knock, "gone");
            }
            Err(_) => {}
        }
    }

    fn not_let_in(&mut self, knock: Hash, why: &str) {
        self.waits = None;
        self.out
            .say(json!({"is": "not-let-in", "knock": knock, "why": why}));
    }
}
