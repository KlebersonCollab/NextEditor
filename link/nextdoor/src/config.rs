use std::net::SocketAddr;
use std::path::{Path, PathBuf};
use std::time::Duration;

use serde::Deserialize;

use crate::Failure;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Config {
    /// Where the computers of the teams ask.
    pub listen: SocketAddr,
    /// The files that certbot writes. Without them the door speaks plain HTTP, only to this computer.
    pub certificate: Option<PathBuf>,
    pub key: Option<PathBuf>,
    /// The folder with the password and the networks.
    pub store: PathBuf,
    /// Where the relay of this computer asks who may connect: plain HTTP, so only on this computer.
    pub relay_asks: Option<SocketAddr>,
    /// How often the files of the certificate are read again.
    #[serde(skip, default = "hour")]
    pub reads_again: Duration,
}

fn hour() -> Duration {
    Duration::from_secs(60 * 60)
}

impl Config {
    pub fn read(file: &Path) -> Result<Config, Failure> {
        let text =
            std::fs::read_to_string(file).map_err(|why| format!("{}: {why}", file.display()))?;
        let config: Config =
            toml::from_str(&text).map_err(|why| format!("{}: {why}", file.display()))?;
        if config.certificate.is_some() != config.key.is_some() {
            return Err("certificate and key go together".into());
        }
        if config.certificate.is_none() && !config.listen.ip().is_loopback() {
            return Err("without a certificate the door listens only on 127.0.0.1".into());
        }
        if config.relay_asks.is_some_and(|at| !at.ip().is_loopback()) {
            return Err("relay_asks has no certificate, so it is only on 127.0.0.1".into());
        }
        Ok(config)
    }
}
