use std::path::PathBuf;
use std::sync::{Arc, PoisonError, RwLock};
use std::time::Duration;

use rustls::ServerConfig;
use rustls::crypto::CryptoProvider;
use rustls::pki_types::pem::PemObject;
use rustls::pki_types::{CertificateDer, PrivateKeyDer};
use rustls::server::{ClientHello, ResolvesServerCert};
use rustls::sign::CertifiedKey;
use tokio_rustls::TlsAcceptor;

use crate::{Failure, say};

/// The certificate of the files, which are read again because certbot writes new ones.
#[derive(Debug)]
struct Files {
    certificate: PathBuf,
    key: PathBuf,
    provider: Arc<CryptoProvider>,
    now: RwLock<Arc<CertifiedKey>>,
}

impl ResolvesServerCert for Files {
    fn resolve(&self, _: ClientHello<'_>) -> Option<Arc<CertifiedKey>> {
        let now = self.now.read().unwrap_or_else(PoisonError::into_inner);
        Some(now.clone())
    }
}

/// Refuses a certificate whose key is another one, which is so for a moment while they are written.
fn read(
    certificate: &PathBuf,
    key: &PathBuf,
    provider: &CryptoProvider,
) -> Result<CertifiedKey, Failure> {
    let say = |file: &PathBuf, why: &dyn std::fmt::Display| format!("{}: {why}", file.display());
    let chain = CertificateDer::pem_file_iter(certificate)
        .and_then(Iterator::collect::<Result<Vec<_>, _>>)
        .map_err(|why| say(certificate, &why))?;
    let secret = PrivateKeyDer::from_pem_file(key).map_err(|why| say(key, &why))?;
    Ok(CertifiedKey::from_der(chain, secret, provider).map_err(|why| say(certificate, &why))?)
}

/// Has to be called in the runtime, because it goes on to read the files.
pub fn acceptor(
    certificate: PathBuf,
    key: PathBuf,
    again: Duration,
) -> Result<TlsAcceptor, Failure> {
    // It only says that ring has no keys against the computers of quantum physics. iroh has the same.
    #[allow(deprecated)]
    let provider = Arc::new(rustls::crypto::ring::default_provider());
    let now = RwLock::new(Arc::new(read(&certificate, &key, &provider)?));
    let files = Arc::new(Files {
        certificate,
        key,
        provider: provider.clone(),
        now,
    });
    let mut config = ServerConfig::builder_with_provider(provider)
        .with_safe_default_protocol_versions()?
        .with_no_client_auth()
        .with_cert_resolver(files.clone());
    config.alpn_protocols = vec![b"http/1.1".to_vec()];
    tokio::spawn(async move {
        loop {
            tokio::time::sleep(again).await;
            match read(&files.certificate, &files.key, &files.provider) {
                Ok(new) => {
                    let mut now = files.now.write().unwrap_or_else(PoisonError::into_inner);
                    if now.cert != new.cert {
                        say!("a new certificate");
                        *now = Arc::new(new);
                    }
                }
                Err(why) => say!("the old certificate stays: {why}"),
            }
        }
    });
    Ok(TlsAcceptor::from(Arc::new(config)))
}
