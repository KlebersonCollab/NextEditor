use std::collections::HashMap;
use std::convert::Infallible;
use std::net::IpAddr;
use std::sync::{Arc, Mutex, PoisonError};
use std::time::Duration;

use http_body_util::{BodyExt, Full, Limited};
use hyper::body::{Bytes, Incoming};
use hyper::header::{CACHE_CONTROL, CONTENT_TYPE, HeaderValue};
use hyper::server::conn::http1;
use hyper::service::service_fn;
use hyper::{Method, Request, Response, StatusCode};
use hyper_util::rt::{TokioIo, TokioTimer};
use tokio::io::{AsyncRead, AsyncWrite};
use tokio::net::{TcpListener, TcpStream};
use tokio::time::{sleep, timeout};
use tokio_rustls::TlsAcceptor;

use door_talk::MAX_ASK;

use crate::door::{self, Answer, Door};
use crate::often::House;
use crate::{Config, Failure, say, tls};

/// Connections at once, of all and of one house. A slow one only takes a place of its own house.
const CONNECTIONS: usize = 256;
const OF_A_HOUSE: usize = 16;
/// The whole life of a connection. An honest one has the largest answer long before.
const LIFE: Duration = Duration::from_secs(30);
const HANDSHAKE: Duration = Duration::from_secs(10);
/// The relay cannot start again more often. Who has the password can take out keys of a network of
/// their own, and everybody else would lose their connection each time.
const BETWEEN_RESTARTS: Duration = Duration::from_secs(60);

/// The first time that an ask may have is a minute and a second after the start, and no ask may be
/// more than a minute ahead. After this both are possible, with a second to spare.
const START: Duration = Duration::from_secs(2);

/// The header in which the relay names the key that connects.
const KEY_AT_RELAY: &str = "x-iroh-endpoint-id";

/// Runs until the process ends. Every file is whole at each moment, so it can be stopped at any.
pub async fn run(config: Config) -> Result<(), Failure> {
    let door = Arc::new(door::open(&config.store)?);
    let acceptor = match (config.certificate, config.key) {
        (Some(certificate), Some(key)) => {
            Some(tls::acceptor(certificate, key, config.reads_again)?)
        }
        _ => None,
    };
    let listen = async |at| {
        TcpListener::bind(at)
            .await
            .map_err(|why| format!("{at}: {why}"))
    };
    let listener = listen(config.listen).await?;
    if let Some(at) = config.relay_asks {
        let listener = listen(at).await?;
        let door = door.clone();
        tokio::spawn(async move {
            let places = Places::new(CONNECTIONS);
            loop {
                let Some((stream, place)) = places.next(&listener).await else {
                    continue;
                };
                tokio::spawn(answer_relay(stream, place, door.clone()));
            }
        });
    }
    tokio::spawn({
        let door = door.clone();
        async move {
            loop {
                door.taken_out.notified().await;
                let door = door.clone();
                let _ = tokio::task::spawn_blocking(move || door.restart_relay()).await;
                sleep(BETWEEN_RESTARTS).await;
            }
        }
    });
    // Who asks already waits in the queue of the listener.
    sleep(START).await;
    say!("the door listens at {}", config.listen);
    let places = Places::new(OF_A_HOUSE);
    loop {
        if let Some((stream, place)) = places.next(&listener).await {
            tokio::spawn(answer_all(stream, place, acceptor.clone(), door.clone()));
        }
    }
}

/// Who is connected.
#[derive(Clone)]
struct Places {
    of_a_house: usize,
    taken: Arc<Mutex<HashMap<House, usize>>>,
}

/// One place, free again when this is dropped.
struct Place {
    places: Places,
    house: House,
    from: IpAddr,
}

impl Places {
    fn new(of_a_house: usize) -> Places {
        Places {
            of_a_house,
            taken: Arc::default(),
        }
    }

    /// The next connection, or nothing when it found no place and was closed.
    async fn next(&self, listener: &TcpListener) -> Option<(TcpStream, Place)> {
        let (stream, from) = match listener.accept().await {
            Ok(got) => got,
            Err(_) => {
                // No memory or no numbers for files: it gets better when a connection ends.
                sleep(Duration::from_millis(100)).await;
                return None;
            }
        };
        let place = self.take(from.ip())?;
        Some((stream, place))
    }

    fn take(&self, from: IpAddr) -> Option<Place> {
        let house = House::of(from);
        let mut taken = self.taken.lock().unwrap_or_else(PoisonError::into_inner);
        let count = taken.get(&house).copied().unwrap_or(0);
        if count >= self.of_a_house || taken.values().sum::<usize>() >= CONNECTIONS {
            return None;
        }
        taken.insert(house, count + 1);
        Some(Place {
            places: self.clone(),
            house,
            from,
        })
    }
}

impl Drop for Place {
    fn drop(&mut self) {
        let taken = &self.places.taken;
        let mut taken = taken.lock().unwrap_or_else(PoisonError::into_inner);
        if let Some(count) = taken.get_mut(&self.house) {
            *count -= 1;
            if *count == 0 {
                taken.remove(&self.house);
            }
        }
    }
}

async fn answer_all(
    stream: TcpStream,
    place: Place,
    acceptor: Option<TlsAcceptor>,
    door: Arc<Door>,
) {
    let from = place.from;
    let answer = move |request| answer(request, from, door.clone());
    let _ = timeout(LIFE, async {
        match acceptor {
            Some(acceptor) => {
                if let Ok(Ok(stream)) = timeout(HANDSHAKE, acceptor.accept(stream)).await {
                    serve(stream, answer).await;
                }
            }
            None => serve(stream, answer).await,
        }
    })
    .await;
    drop(place);
}

async fn answer_relay(stream: TcpStream, place: Place, door: Arc<Door>) {
    let answer = move |request: Request<Incoming>| {
        let door = door.clone();
        async move {
            let key = request.headers().get(KEY_AT_RELAY);
            let is_ask = request.method() == Method::POST && request.uri().path() == "/relay";
            let may = is_ask
                && key
                    .and_then(|key| key.to_str().ok())
                    .is_some_and(|key| door.may_use_relay(key));
            // Exactly this text, and only with 200, lets somebody in.
            (200, if may { "true" } else { "false" }.into())
        }
    };
    let _ = timeout(LIFE, serve(stream, answer)).await;
    drop(place);
}

/// Speaks HTTP 1.1 with one connection, for one ask: a second one could come just when the time of
/// the connection ends, and would be lost.
async fn serve<S, F>(stream: S, answer: impl Fn(Request<Incoming>) -> F)
where
    S: AsyncRead + AsyncWrite + Unpin,
    F: Future<Output = Answer>,
{
    let service = service_fn(|request| {
        let answer = answer(request);
        async {
            let (status, text) = answer.await;
            let mut response = Response::new(Full::new(Bytes::from(text)));
            *response.status_mut() = StatusCode::from_u16(status).unwrap_or_default();
            let headers = response.headers_mut();
            headers.insert(CONTENT_TYPE, HeaderValue::from_static("application/json"));
            headers.insert(CACHE_CONTROL, HeaderValue::from_static("no-store"));
            Ok::<_, Infallible>(response)
        }
    });
    let _ = http1::Builder::new()
        .keep_alive(false)
        .timer(TokioTimer::new())
        .header_read_timeout(HANDSHAKE)
        .max_buf_size(16 * 1024)
        .serve_connection(TokioIo::new(stream), service)
        .await;
}

async fn answer(request: Request<Incoming>, from: IpAddr, door: Arc<Door>) -> Answer {
    let bad = |status, why: &str| (status, format!("{{\"why\":\"{why}\"}}").into_bytes());
    if request.method() != Method::POST {
        return bad(405, "bad-ask");
    }
    let what = request.uri().path().to_owned();
    let body = match Limited::new(request.into_body(), MAX_ASK).collect().await {
        Ok(body) => body.to_bytes(),
        Err(_) => return bad(413, "too-long"),
    };
    tokio::task::spawn_blocking(move || door.answer(&what, &body, from))
        .await
        .unwrap_or_else(|_| bad(500, "not-kept"))
}
