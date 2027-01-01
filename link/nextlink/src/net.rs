//! Who is in the team, and one connection to each of them.

use std::collections::{HashMap, HashSet};
use std::net::{IpAddr, SocketAddr, UdpSocket};
use std::sync::{Arc, Mutex, MutexGuard};
use std::time::Duration;

use chain::{Hex, Key};
use iroh::endpoint::{
    AfterHandshakeOutcome, BindOpts, Connection, EndpointHooks, Incoming, IncomingAddr,
    NetReportConfig, PathList, PortmapperConfig, SendStream, presets,
};
use iroh::{
    Endpoint, EndpointAddr, EndpointId, RelayMode, RelayUrl, SecretKey, TransportAddr, Watcher,
};
use serde_json::{Map, Value, json};
use tokio::io::BufReader;
use tokio::sync::{Notify, OwnedSemaphorePermit, Semaphore, mpsc, watch};
use tokio::task::AbortHandle;
use tokio::time::{sleep, timeout};

use crate::orders::{Check, Open};
use crate::out::Out;
use crate::pieces::Pieces;
use crate::streams::{self, FIRST_LINE, LINE_LIMIT, Reader};
use crate::why::{self, Close};

/// The number of the protocol is in its name. A PC of another number gets no line of ours.
const PROTOCOL: &str = "next-team/1";

/// The pauses after a failure. The last one is for all that follow.
const PAUSES: [Duration; 4] = [
    Duration::from_secs(5),
    Duration::from_secs(15),
    Duration::from_secs(60),
    Duration::from_secs(300),
];
const CALL_LIMIT: Duration = Duration::from_secs(20);

/// iroh takes 3 s to choose the relay, also when there is only one.
const RELAY_LIMIT: Duration = Duration::from_secs(10);

/// iroh sees a dead PC only after half a minute, so the program on the other side is asked.
const ASK_EVERY: Duration = Duration::from_secs(3);
const ANSWER_LIMIT: Duration = Duration::from_secs(5);

/// The most bytes that wait for a slow PC, and that came from one PC and wait for the host.
const ROOM: usize = 4 * LINE_LIMIT;

/// The addresses that are remembered of one PC.
const ADDRESSES: usize = 4;

/// Somebody of the team, other than this PC. Who is not in `Team` does not get in.
struct Peer {
    on: Option<On>,
    is_on: watch::Sender<bool>,
    caller: AbortHandle,
}

struct On {
    conn: Connection,
    /// We called.
    ours: bool,
    /// Of the program on the other side: another number is another start of it.
    run: u64,
    lines: mpsc::UnboundedSender<Queued>,
    room: Arc<Semaphore>,
}

struct Queued(Value, Option<OwnedSemaphorePermit>);

#[derive(Default)]
struct Team {
    peers: HashMap<EndpointId, Peer>,
    addresses: HashMap<EndpointId, Vec<SocketAddr>>,
}

type Shared = Arc<Mutex<Team>>;

fn lock(team: &Shared) -> MutexGuard<'_, Team> {
    team.lock().unwrap_or_else(|broken| broken.into_inner())
}

/// Looks at each finished handshake, before any stream of it can be read.
struct Gate(Shared);

impl std::fmt::Debug for Gate {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("Gate")
    }
}

impl EndpointHooks for Gate {
    async fn after_handshake<'a>(&'a self, conn: &'a Connection) -> AfterHandshakeOutcome {
        if lock(&self.0).peers.contains_key(&conn.remote_id()) {
            return AfterHandshakeOutcome::accept();
        }
        AfterHandshakeOutcome::Reject {
            error_code: Close::NotAMember.code(),
            reason: Vec::new(),
        }
    }
}

pub struct Net {
    endpoint: Endpoint,
    protocol: String,
    /// With a door there is none until this PC is in the list.
    relay: Mutex<Option<RelayUrl>>,
    /// Of this start of the program.
    run: u64,
    team: Shared,
    relay_is_back: Notify,
    /// The list at the door can be newer: the relay is back, or somebody says that this PC is out.
    pub look: Notify,
    out: Out,
    pieces: Arc<Pieces>,
    /// All PCs count as outside of the house.
    all_outside: bool,
}

fn pause_after(failures: usize) -> Duration {
    PAUSES[failures.min(PAUSES.len() - 1)]
}

pub fn hex(id: &EndpointId) -> Key {
    Hex(*id.as_bytes())
}

pub fn id_of(key: &Key) -> Option<EndpointId> {
    EndpointId::from_bytes(&key.0).ok()
}

impl Net {
    pub async fn open(open: Open, out: Out) -> Result<Arc<Net>, String> {
        let relay = if open.door.is_none() {
            open.relay_url()?
        } else {
            None
        };
        let check = open.check.unwrap_or_default();
        let addresses = open
            .addresses
            .iter()
            .filter_map(|(key, known)| {
                Some((id_of(key)?, known.iter().copied().take(ADDRESSES).collect()))
            })
            .collect();
        let team = Arc::new(Mutex::new(Team {
            peers: HashMap::new(),
            addresses,
        }));
        let key = SecretKey::from_bytes(&open.key.0);
        let protocol = check.protocol.clone().unwrap_or_else(|| PROTOCOL.into());

        // Another program may have the port of the last time, so then a free one is taken.
        let mut last = String::new();
        let mut found = None;
        for port in [open.port, 0, 0] {
            let builder = Endpoint::builder(presets::Minimal)
                .secret_key(key.clone())
                .alpns(vec![protocol.clone().into_bytes()])
                .hooks(Gate(team.clone()))
                .relay_mode(match &relay {
                    Some(url) => RelayMode::custom([url.clone()]),
                    // `use_relay` adds it, and an endpoint without relays could not take one.
                    None if open.door.is_some() => RelayMode::custom([]),
                    None => RelayMode::Disabled,
                })
                .portmapper_config(if open.ask_modem {
                    PortmapperConfig::default()
                } else {
                    PortmapperConfig::Disabled
                })
                .net_report_config(net_report());
            match bind(builder, &open.listen, port, &check).await {
                Ok(bound) => {
                    found = Some(bound);
                    break;
                }
                Err(why) => last = why,
            }
        }
        let (endpoint, port) = found.ok_or(last)?;

        let mut run = [0; 8];
        run.copy_from_slice(&SecretKey::generate().to_bytes()[..8]);
        let net = Arc::new(Net {
            endpoint,
            protocol,
            relay: Mutex::new(relay.clone()),
            run: u64::from_be_bytes(run),
            team,
            relay_is_back: Notify::new(),
            look: Notify::new(),
            out: out.clone(),
            all_outside: check.outside,
            pieces: Pieces::new(out, check),
        });
        net.out.say(json!({
            "is": "is-open", "id": hex(&net.endpoint.id()), "port": port,
            "version": env!("CARGO_PKG_VERSION"), "protocol": net.protocol,
        }));
        tokio::spawn(net.clone().listen());
        if relay.is_some() {
            tokio::spawn(net.clone().watch_relay());
        }
        Ok(net)
    }

    fn relay(&self) -> MutexGuard<'_, Option<RelayUrl>> {
        self.relay
            .lock()
            .unwrap_or_else(|broken| broken.into_inner())
    }

    /// Connects to the relay, the first time that this is said.
    pub fn use_relay(self: &Arc<Net>, url: &RelayUrl) {
        let mut relay = self.relay();
        if relay.is_some() {
            return;
        }
        *relay = Some(url.clone());
        let (net, url) = (self.clone(), url.clone());
        tokio::spawn(async move {
            let config = Arc::new(url.clone().into());
            net.endpoint.insert_relay(url, config).await;
            net.watch_relay().await;
        });
    }

    pub async fn close(&self) {
        let _ = timeout(Duration::from_secs(3), self.endpoint.close()).await;
    }

    /// Takes the keys of the list. Who is not in it any more is cut off before this returns.
    pub fn set_members<'a>(self: &Arc<Net>, keys: impl Iterator<Item = &'a Key>) {
        let me = self.endpoint.id();
        let mut ids: HashSet<EndpointId> = keys.filter_map(id_of).collect();
        // Who was taken out has no team.
        if !ids.remove(&me) {
            ids.clear();
        }
        let mut team = lock(&self.team);
        let gone: Vec<EndpointId> = team
            .peers
            .keys()
            .filter(|id| !ids.contains(*id))
            .copied()
            .collect();
        for id in gone {
            if let Some(peer) = team.peers.remove(&id) {
                peer.caller.abort();
                if let Some(on) = peer.on {
                    on.conn.close(Close::TakenOut.code(), b"");
                    self.say_off(&id, Close::TakenOut.word());
                }
            }
            team.addresses.remove(&id);
        }
        for id in ids {
            team.peers.entry(id).or_insert_with(|| {
                let (is_on, seen) = watch::channel(false);
                let caller = tokio::spawn(self.clone().keep_calling(id, seen)).abort_handle();
                Peer {
                    on: None,
                    is_on,
                    caller,
                }
            });
        }
    }

    pub fn send(&self, to: &Key, line: &Map<String, Value>) -> Result<(), &'static str> {
        let id = id_of(to).ok_or("is-off")?;
        let line = Value::Object(line.clone());
        let size = line.to_string().len();
        if size > LINE_LIMIT {
            return Err("too-long");
        }
        let team = lock(&self.team);
        let on = team
            .peers
            .get(&id)
            .and_then(|peer| peer.on.as_ref())
            .ok_or("is-off")?;
        let room = on
            .room
            .clone()
            .try_acquire_many_owned(size as u32)
            .map_err(|_| "too-much-waits")?;
        on.lines
            .send(Queued(line, Some(room)))
            .map_err(|_| "is-off")
    }

    pub fn pieces(&self) -> &Arc<Pieces> {
        &self.pieces
    }

    pub fn run(&self) -> u64 {
        self.run
    }

    /// The one that is used, when this PC is on.
    pub fn connection(&self, id: &EndpointId) -> Option<Connection> {
        let team = lock(&self.team);
        let on = team.peers.get(id)?.on.as_ref()?;
        Some(on.conn.clone())
    }

    /// Whether what goes to this PC leaves the house.
    pub fn is_outside(&self, conn: &Connection) -> bool {
        if self.all_outside {
            return true;
        }
        let Some(address) = way_of(&conn.paths()).1 else {
            return true;
        };
        let ours = self.endpoint.addr();
        let ours: Vec<IpAddr> = ours.ip_addrs().map(|one| one.ip()).collect();
        !is_near(address.ip(), &ours)
    }

    fn say_off(&self, id: &EndpointId, why: &str) {
        self.out
            .say(json!({"is": "is-off", "id": hex(id), "why": why}));
    }

    async fn watch_relay(self: Arc<Net>) {
        let mut status = self.endpoint.home_relay_status();
        let mut said = None;
        let mut is_late = false;
        loop {
            // At the start there is nothing to say for a while. After it, a relay that is not
            // connected is off, also when iroh has no cause or has not chosen it yet.
            let is_known = said.is_some() || is_late;
            let now = match status.get().first() {
                Some(relay) if relay.is_connected() => Some((true, None)),
                Some(relay) if relay.auth_denied_reason().is_some() => {
                    Some((false, Some("refused")))
                }
                Some(relay) if relay.is_protocol_incompatible() => {
                    Some((false, Some("other-version")))
                }
                Some(relay) if relay.last_error().is_some() => Some((false, Some("no-answer"))),
                _ => is_known.then_some((false, Some("no-answer"))),
            };
            if let Some((on, why)) = now
                && said != now
            {
                said = now;
                self.out.say(json!({"is": "relay", "on": on, "why": why}));
                if on {
                    self.relay_is_back.notify_waiters();
                    self.look.notify_one();
                }
            }
            if said.is_some() {
                if status.updated().await.is_err() {
                    return;
                }
            } else {
                match timeout(RELAY_LIMIT, status.updated()).await {
                    Ok(Ok(_)) => {}
                    Ok(Err(_)) => return,
                    Err(_) => is_late = true,
                }
            }
        }
    }

    // The connections.

    async fn listen(self: Arc<Net>) {
        while let Some(incoming) = self.endpoint.accept().await {
            // Through the relay the key is known before the handshake, and a stranger learns
            // nothing of this PC.
            if let IncomingAddr::Relay { endpoint_id, .. } = incoming.remote_addr()
                && !lock(&self.team).peers.contains_key(&endpoint_id)
            {
                incoming.refuse();
                continue;
            }
            tokio::spawn(self.clone().let_in(incoming));
        }
    }

    async fn let_in(self: Arc<Net>, incoming: Incoming) {
        let Ok(Ok(conn)) = timeout(FIRST_LINE, incoming).await else {
            return;
        };
        let first = async {
            let (send, recv) = conn.accept_bi().await.ok()?;
            let mut reader = BufReader::new(recv);
            let first = streams::read(&mut reader).await.ok()??;
            let run = run_of(&first, "stream")?;
            Some((run, send, reader))
        };
        match timeout(FIRST_LINE, first).await {
            Ok(Some((run, send, reader))) => self.turn_on(conn, false, run, send, reader),
            _ => conn.close(Close::BadLine.code(), b""),
        }
    }

    async fn call(self: &Arc<Net>, id: EndpointId) -> Result<(), &'static str> {
        let mut address = EndpointAddr::new(id);
        if let Some(relay) = self.relay().clone() {
            address = address.with_relay_url(relay);
        }
        for one in lock(&self.team).addresses.get(&id).into_iter().flatten() {
            address = address.with_ip_addr(*one);
        }
        let talk = async {
            let conn = self
                .endpoint
                .connect(address, self.protocol.as_bytes())
                .await
                .map_err(|why| why::of_connect(&why))?;
            // It counts only when the other program answered: our side of the handshake ends before
            // the other one looks at its list.
            let hello = async {
                let (mut send, recv) = conn.open_bi().await.ok()?;
                let line = json!({"stream": "team", "run": self.run});
                streams::write(&mut send, &line).await.ok()?;
                let mut reader = BufReader::new(recv);
                let first = streams::read(&mut reader).await.ok()??;
                Some((run_of(&first, "say")?, send, reader))
            };
            match hello.await {
                Some((run, send, reader)) => {
                    self.turn_on(conn, true, run, send, reader);
                    Ok(())
                }
                None => Err(conn
                    .close_reason()
                    .map_or(Close::BadLine.word(), |why| why::of_connection(&why))),
            }
        };
        timeout(CALL_LIMIT, talk).await.unwrap_or(Err("no-answer"))
    }

    async fn keep_calling(self: Arc<Net>, id: EndpointId, mut is_on: watch::Receiver<bool>) {
        let mut failures = 0;
        loop {
            let is_already_on = *is_on.borrow();
            let result = if is_already_on {
                Ok(())
            } else {
                self.call(id).await
            };
            // Also after a failure, because the other one can have called meanwhile.
            let is_on_now = *is_on.borrow();
            if is_on_now {
                failures = 0;
                turns(&mut is_on, false).await;
                tokio::select! {
                    () = sleep(PAUSES[0]) => {}
                    () = turns(&mut is_on, true) => {}
                }
                continue;
            }
            let pause = pause_after(failures);
            failures += 1;
            if let Err(why) = result {
                self.out.say(json!({
                    "is": "failed", "what": "call", "id": hex(&id), "why": why,
                    "again": pause.as_secs(),
                }));
            }
            tokio::select! {
                () = sleep(pause) => {}
                () = turns(&mut is_on, true) => {}
                () = self.relay_is_back.notified() => {}
            }
        }
    }

    /// The other program spoke. From here on it is on, or this connection is one too many.
    fn turn_on(
        self: &Arc<Net>,
        conn: Connection,
        ours: bool,
        run: u64,
        send: SendStream,
        reader: Reader,
    ) {
        let id = conn.remote_id();
        let (lines, queued) = mpsc::unbounded_channel();
        if !ours {
            // Before all that the host says.
            let _ = lines.send(Queued(json!({"say": "team", "run": self.run}), None));
        }
        let (way, address) = way_of(&conn.paths());
        {
            let mut team = lock(&self.team);
            let Some(peer) = team.peers.get_mut(&id) else {
                conn.close(Close::TakenOut.code(), b"");
                return;
            };
            if let Some(old) = &peer.on {
                // When both called at once, both sides keep the call of the smaller id. A call from
                // another start of the program, or again from the same side, says that the old
                // connection is dead there.
                let is_crossing = old.run == run && old.ours != ours;
                if is_crossing && old.ours == (self.endpoint.id() < id) {
                    conn.close(Close::CalledTwice.code(), b"");
                    return;
                }
                old.conn.close(Close::CalledTwice.code(), b"");
                self.say_off(&id, Close::CalledTwice.word());
            }
            peer.on = Some(On {
                conn: conn.clone(),
                ours,
                run,
                lines,
                room: Arc::new(Semaphore::new(ROOM)),
            });
            peer.is_on.send_replace(true);
            self.out
                .say(json!({"is": "is-on", "id": hex(&id), "way": way, "address": address}));
            remember(&mut team, id, address);
        }
        tokio::spawn(write_lines(send, queued));
        tokio::spawn(self.clone().read_lines(conn.clone(), reader));
        tokio::spawn(self.clone().ask_if_here(conn.clone()));
        tokio::spawn(self.clone().watch_way(conn.clone(), way, address));
        tokio::spawn(self.clone().serve(conn));
    }

    /// Ends this connection, when it is still the one that is used.
    fn turn_off(&self, conn: &Connection, close: Option<Close>, why: &str) {
        let id = conn.remote_id();
        let mut team = lock(&self.team);
        if let Some(peer) = team.peers.get_mut(&id)
            && let Some(on) = peer
                .on
                .take_if(|on| on.conn.stable_id() == conn.stable_id())
        {
            if let Some(close) = close {
                on.conn.close(close.code(), b"");
            }
            peer.is_on.send_replace(false);
            self.say_off(&id, why);
            if why == Close::TakenOut.word() {
                self.look.notify_one();
            }
        }
    }

    async fn serve(self: Arc<Net>, conn: Connection) {
        let why = loop {
            match conn.accept_bi().await {
                Ok((send, recv)) => {
                    tokio::spawn(streams::answer(self.clone(), conn.clone(), send, recv));
                }
                Err(why) => break why,
            }
        };
        self.turn_off(&conn, None, why::of_connection(&why));
    }

    async fn read_lines(self: Arc<Net>, conn: Connection, mut reader: Reader) {
        let id = conn.remote_id();
        let room = Arc::new(Semaphore::new(ROOM));
        loop {
            // The place is taken before the line is read, so a host that is busy slows the other PC
            // down.
            let Ok(mut place) = room.clone().acquire_many_owned(LINE_LIMIT as u32).await else {
                return;
            };
            let Ok(Some(line)) = streams::read(&mut reader).await else {
                // When the connection ended, `serve` says why.
                if conn.close_reason().is_none() {
                    self.turn_off(&conn, Some(Close::BadLine), Close::BadLine.word());
                }
                return;
            };
            let line = Value::Object(line);
            let size = line.to_string().len().min(LINE_LIMIT);
            drop(place.split(LINE_LIMIT - size));
            let team = lock(&self.team);
            let is_used = team
                .peers
                .get(&id)
                .and_then(|peer| peer.on.as_ref())
                .is_some_and(|on| on.conn.stable_id() == conn.stable_id());
            if !is_used {
                return;
            }
            let came = json!({"is": "came", "id": hex(&id), "line": line});
            self.out.say_with(came, place);
        }
    }

    async fn ask_if_here(self: Arc<Net>, conn: Connection) {
        loop {
            sleep(ASK_EVERY).await;
            match timeout(ANSWER_LIMIT, streams::ask_here(&conn)).await {
                Ok(Ok(true)) => {}
                // An end that iroh saw is for `serve`.
                Ok(_) if conn.close_reason().is_some() => return,
                _ => {
                    let close = Close::NoAnswer;
                    return self.turn_off(&conn, Some(close), close.word());
                }
            }
        }
    }

    /// A connection often begins through the relay and becomes direct.
    async fn watch_way(
        self: Arc<Net>,
        conn: Connection,
        mut way: &'static str,
        mut address: Option<SocketAddr>,
    ) {
        let mut paths = conn.paths_stream();
        let id = conn.remote_id();
        while paths
            .wait_any(|path| path.is_selected() && is_other(path.remote_addr(), way, address))
            .await
            .is_some()
        {
            (way, address) = way_of(&conn.paths());
            let mut team = lock(&self.team);
            let is_used = team
                .peers
                .get(&id)
                .and_then(|peer| peer.on.as_ref())
                .is_some_and(|on| on.conn.stable_id() == conn.stable_id());
            if !is_used {
                return;
            }
            self.out
                .say(json!({"is": "way", "id": hex(&id), "way": way, "address": address}));
            remember(&mut team, id, address);
        }
    }
}

async fn turns(is_on: &mut watch::Receiver<bool>, to: bool) {
    let _ = is_on.wait_for(|on| *on == to).await;
}

async fn write_lines(mut send: SendStream, mut queued: mpsc::UnboundedReceiver<Queued>) {
    while let Some(Queued(line, _room)) = queued.recv().await {
        if streams::write(&mut send, &line).await.is_err() {
            return;
        }
    }
}

/// The first line of the stream `team`, of who calls and of who answers.
fn run_of(line: &Map<String, Value>, field: &str) -> Option<u64> {
    if line.get(field)?.as_str()? != "team" {
        return None;
    }
    line.get("run")?.as_u64()
}

fn remember(team: &mut Team, id: EndpointId, address: Option<SocketAddr>) {
    if let Some(address) = address {
        let known = team.addresses.entry(id).or_default();
        known.retain(|one| *one != address);
        known.insert(0, address);
        known.truncate(ADDRESSES);
    }
}

fn way_of(paths: &PathList<'_>) -> (&'static str, Option<SocketAddr>) {
    paths
        .iter()
        .find(|path| path.is_selected())
        .map_or(("relay", None), |path| way_name(path.remote_addr()))
}

pub fn is_by_relay(conn: &Connection) -> bool {
    way_of(&conn.paths()).1.is_none()
}

/// An address of the same house. With IPv6 each PC has one for the whole internet, and those of a
/// house begin with the same 64 bits.
fn is_near(address: IpAddr, ours: &[IpAddr]) -> bool {
    match address.to_canonical() {
        IpAddr::V4(ip) => ip.is_loopback() || ip.is_private() || ip.is_link_local(),
        IpAddr::V6(ip) => {
            let is_same = |one: &IpAddr| match one {
                IpAddr::V6(one) => one.octets()[..8] == ip.octets()[..8],
                IpAddr::V4(_) => false,
            };
            ip.is_loopback()
                || ip.is_unique_local()
                || ip.is_unicast_link_local()
                || ours.iter().any(is_same)
        }
    }
}

fn way_name(address: &TransportAddr) -> (&'static str, Option<SocketAddr>) {
    match address {
        TransportAddr::Ip(address) => ("direct", Some(*address)),
        _ => ("relay", None),
    }
}

fn is_other(now: &TransportAddr, way: &str, address: Option<SocketAddr>) -> bool {
    way_name(now) != (way, address)
}

fn net_report() -> NetReportConfig {
    let mut config = NetReportConfig::default();
    // It asks servers of others.
    config.captive_portal_check = false;
    config
}

async fn bind(
    builder: iroh::endpoint::Builder,
    listen: &[IpAddr],
    port: u16,
    check: &Check,
) -> Result<(Endpoint, u16), String> {
    // All the addresses get the same port, so a free one is looked for before.
    let port = match port {
        0 => UdpSocket::bind((listen[0], 0))
            .and_then(|socket| socket.local_addr())
            .map_err(|why| why.to_string())?
            .port(),
        port => port,
    };
    let mut builder = builder.clear_ip_transports();
    if !check.relay_only {
        for (at, ip) in listen.iter().enumerate() {
            // A PC without IPv6 is a usual one.
            let options = BindOpts::default().set_is_required(at == 0);
            builder = builder
                .bind_addr_with_opts(SocketAddr::new(*ip, port), options)
                .map_err(|why| why.to_string())?;
        }
    }
    let endpoint = builder.bind().await.map_err(|why| format!("{why:#}"))?;
    Ok((endpoint, port))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn what_is_in_the_house() {
        let ours = ["2001:db8:1:2::5".parse().unwrap()];
        let near = |address: &str| is_near(address.parse().unwrap(), &ours);
        for address in [
            "127.0.0.1",
            "192.168.1.9",
            "10.0.0.1",
            "::ffff:192.168.1.9",
            "fd00::1",
            "fe80::1",
            "2001:db8:1:2:ffff::9",
        ] {
            assert!(near(address), "{address}");
        }
        for address in ["8.8.8.8", "100.64.0.1", "2001:db8:1:3::5", "::ffff:8.8.8.8"] {
            assert!(!near(address), "{address}");
        }
    }

    #[test]
    fn the_pauses_grow_to_five_minutes() {
        let seconds: Vec<u64> = (0..6).map(|n| pause_after(n).as_secs()).collect();
        assert_eq!(seconds, [5, 15, 60, 300, 300, 300]);
    }
}
