use std::fmt;
use std::net::IpAddr;
use std::sync::Arc;
use std::sync::atomic::{AtomicI64, Ordering};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use chain::{Chain, Change, Hash, Refusal, SigningKey};
use reqwest::{Client, Response, StatusCode, redirect};
use rustls::pki_types::CertificateDer;
use rustls::{ClientConfig, RootCertStore};
use serde::Serialize;
use serde::de::DeserializeOwned;

use crate::{
    Answered, Ask, Changes, Code, GetInvitation, Invitation, Kept, Knock, Knocked, LookKnock, Make,
    MayEnter, No, OpenKnock, OpenKnocks, PutKnock, SealedInvitation, Signed,
};

/// The door says who may come in, so it has to answer before the first connection of a member.
const TIME: Duration = Duration::from_secs(5);
/// The first answer of the network can have 500 changes, over a slow line.
const LONG_TIME: Duration = Duration::from_secs(30);
/// An answer of 500 changes of the longest names has about 600 KB.
const MAX_ANSWER: usize = 1024 * 1024;

#[derive(Debug)]
pub enum Failed {
    /// The door answered, and this is why not.
    No(No),
    /// The door is off, or something that is not the door answered.
    Off(String),
    /// The list that the door gave does not count.
    BadList(Refusal),
    /// The invitation was not sealed with this code.
    BadInvitation,
}

impl Failed {
    /// One word for the host.
    pub fn word(&self) -> &str {
        match self {
            Failed::No(no) => &no.why,
            Failed::Off(_) => "door-is-off",
            Failed::BadList(refusal) => refusal.word(),
            Failed::BadInvitation => "bad-invitation",
        }
    }
}

impl fmt::Display for Failed {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Failed::Off(why) => write!(f, "door-is-off: {why}"),
            other => f.write_str(other.word()),
        }
    }
}

impl std::error::Error for Failed {}

/// The connection of one computer to the door of its network.
pub struct Door {
    client: Client,
    url: String,
    /// How far the clock of the door is before ours, in seconds. Clocks of computers are wrong, and
    /// the ones of a signature and of the door have to be near.
    clock: AtomicI64,
}

impl Door {
    /// `url` is `https://relay.example.com:8443`. `http://` is only for a door on this computer. The
    /// certificate has to come from one of the roots that are known in public, or from `roots`.
    /// `from` is the address of this computer, for the tests.
    pub fn new(
        url: &str,
        roots: Vec<CertificateDer<'static>>,
        from: Option<IpAddr>,
    ) -> Result<Door, Failed> {
        let off = |why: &dyn fmt::Display| Failed::Off(why.to_string());
        let address = reqwest::Url::parse(url).map_err(|error| off(&error))?;
        let is_here = address
            .host_str()
            .is_some_and(|host| matches!(host, "127.0.0.1" | "[::1]"));
        if address.scheme() != "https" && !(address.scheme() == "http" && is_here) {
            return Err(off(&"the address is not https"));
        }
        let mut known = RootCertStore::from_iter(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
        for root in roots {
            known.add(root).map_err(|error| off(&error))?;
        }
        // It only says that ring has no keys against the computers of quantum physics. iroh has the same.
        #[allow(deprecated)]
        let provider = Arc::new(rustls::crypto::ring::default_provider());
        let tls = ClientConfig::builder_with_provider(provider)
            .with_safe_default_protocol_versions()
            .map_err(|error| off(&error))?
            .with_root_certificates(known)
            .with_no_client_auth();
        let client = Client::builder()
            .tls_backend_preconfigured(tls)
            // The door sends nobody elsewhere, and a proxy of the environment would see nothing
            // but could hold the asks back.
            .redirect(redirect::Policy::none())
            .no_proxy()
            .connect_timeout(TIME)
            .local_address(from)
            .build()
            .map_err(|error| off(&error))?;
        Ok(Door {
            client,
            url: url.trim_end_matches('/').into(),
            clock: AtomicI64::new(0),
        })
    }

    /// Makes the network of this first change. The same change again is no failure.
    pub async fn make(&self, password: String, change: Change) -> Result<Kept, Failed> {
        self.post("make", &Make { password, change }, TIME).await
    }

    pub async fn invitation(&self, code: &Code) -> Result<Invitation, Failed> {
        let ask = GetInvitation { code: code.name() };
        let got: SealedInvitation = self.post("invitation", &ask, TIME).await?;
        code.open_invitation(&got.sealed)
            .ok_or(Failed::BadInvitation)
    }

    /// Gives the name of the knock, to look what became of it.
    pub async fn knock(&self, code: &Code, knock: &Knock) -> Result<Hash, Failed> {
        let ask = PutKnock {
            code: code.name(),
            sealed: code.seal_knock(knock),
        };
        let got: Knocked = self.post("knock", &ask, TIME).await?;
        Ok(got.knock)
    }

    pub async fn look(&self, knock: Hash) -> Result<Answered, Failed> {
        let got: MayEnter = self.post("look", &LookKnock { knock }, TIME).await?;
        Ok(got.is)
    }

    /// Brings `chain` up to date, or gets the whole one of `network` when there is none yet. Gives
    /// the number of the last change at the door, which is under ours when the door has an old copy.
    pub async fn chain(
        &self,
        key: &SigningKey,
        network: Hash,
        chain: &mut Option<Chain>,
    ) -> Result<u64, Failed> {
        loop {
            let known = chain.as_ref().map_or(0, |chain| chain.changes().len()) as u64;
            let ask = Ask::Chain { after: known };
            let got: Changes = self.ask_in(key, network, &ask, LONG_TIME).await?;
            if got.changes.is_empty() {
                return Ok(got.last);
            }
            match chain {
                Some(chain) => {
                    chain.join(&got.changes).map_err(Failed::BadList)?;
                }
                None => {
                    let read = Chain::read(&got.changes, Some(network));
                    *chain = Some(read.map_err(Failed::BadList)?);
                }
            }
            // A door that gives the same changes again and again would hold us here.
            let now = chain.as_ref().map_or(0, |chain| chain.changes().len()) as u64;
            if now >= got.last || now == known {
                return Ok(got.last);
            }
        }
    }

    /// One signed ask, with the time of the door.
    pub async fn ask<T: DeserializeOwned>(
        &self,
        key: &SigningKey,
        network: Hash,
        ask: &Ask,
    ) -> Result<T, Failed> {
        self.ask_in(key, network, ask, TIME).await
    }

    pub async fn change(
        &self,
        key: &SigningKey,
        network: Hash,
        change: Change,
    ) -> Result<Kept, Failed> {
        self.ask(key, network, &Ask::Change { change }).await
    }

    pub async fn put_code(
        &self,
        key: &SigningKey,
        code: &Code,
        invitation: &Invitation,
    ) -> Result<Kept, Failed> {
        let ask = Ask::Code {
            name: code.name(),
            sealed: code.seal_invitation(invitation),
        };
        self.ask(key, invitation.network, &ask).await
    }

    pub async fn knocks(&self, key: &SigningKey, network: Hash) -> Result<Vec<OpenKnock>, Failed> {
        let got: OpenKnocks = self.ask(key, network, &Ask::Knocks).await?;
        Ok(got.knocks)
    }

    async fn ask_in<T: DeserializeOwned>(
        &self,
        key: &SigningKey,
        network: Hash,
        ask: &Ask,
        most: Duration,
    ) -> Result<T, Failed> {
        let mut is_second = false;
        loop {
            let time = seconds().saturating_add_signed(self.clock.load(Ordering::Relaxed));
            let signed = Signed::new(key, network, time, ask);
            match self.post("ask", &signed, most).await {
                Err(Failed::No(no)) if no.why == "clock" && !is_second => {
                    // The time of now and not the one before the ask: a door that starts lets it
                    // wait, and then the next one would be so much too far ahead.
                    let ours = seconds();
                    let theirs = no.time.unwrap_or(ours);
                    self.clock
                        .store(theirs.wrapping_sub(ours).cast_signed(), Ordering::Relaxed);
                    is_second = true;
                }
                other => return other,
            }
        }
    }

    async fn post<T: DeserializeOwned>(
        &self,
        what: &str,
        body: &impl Serialize,
        most: Duration,
    ) -> Result<T, Failed> {
        let off = |error: &dyn fmt::Display| Failed::Off(error.to_string());
        let body = serde_json::to_vec(body).map_err(|error| off(&error))?;
        let answer = self
            .client
            .post(format!("{}/{what}", self.url))
            .timeout(most)
            .body(body)
            .send()
            .await
            .map_err(|error| off(&error))?;
        let is_good = answer.status() == StatusCode::OK;
        let text = read(answer).await?;
        if is_good {
            serde_json::from_slice(&text).map_err(|error| off(&error))
        } else {
            let no = serde_json::from_slice(&text).map_err(|error| off(&error))?;
            Err(Failed::No(no))
        }
    }
}

async fn read(mut answer: Response) -> Result<Vec<u8>, Failed> {
    let mut text = Vec::new();
    while let Some(part) = answer
        .chunk()
        .await
        .map_err(|error| Failed::Off(error.to_string()))?
    {
        if text.len() + part.len() > MAX_ANSWER {
            return Err(Failed::Off("the answer is too long".into()));
        }
        text.extend_from_slice(&part);
    }
    Ok(text)
}

fn seconds() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |time| time.as_secs())
}
