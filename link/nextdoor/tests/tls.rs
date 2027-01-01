//! The door with a certificate, as on a server. All the rest is in `tests/test_nextdoor.py`.

use std::fs;
use std::net::TcpListener;
use std::path::{Path, PathBuf};
use std::time::Duration;

use chain::{Chain, SigningKey};
use door_talk::{Door, Failed};
use nextdoor::{Config, new_password, run};
use rcgen::generate_simple_self_signed;
use rustls::pki_types::CertificateDer;

/// Writes a new certificate for `127.0.0.1`, and gives what the client has to know of it.
fn write(folder: &Path) -> CertificateDer<'static> {
    let made = generate_simple_self_signed(["127.0.0.1".to_string()]).unwrap();
    fs::write(folder.join("cert.pem"), made.cert.pem()).unwrap();
    fs::write(folder.join("key.pem"), made.signing_key.serialize_pem()).unwrap();
    made.cert.der().clone()
}

#[tokio::test]
async fn https_and_a_new_certificate() {
    let folder = PathBuf::from(env!("CARGO_TARGET_TMPDIR")).join("tls");
    let _ = fs::remove_dir_all(&folder);
    fs::create_dir_all(&folder).unwrap();
    let old = write(&folder);
    let listen = TcpListener::bind("127.0.0.1:0")
        .unwrap()
        .local_addr()
        .unwrap();
    let password = new_password(&folder.join("store")).unwrap();
    tokio::spawn(run(Config {
        listen,
        certificate: Some(folder.join("cert.pem")),
        key: Some(folder.join("key.pem")),
        store: folder.join("store"),
        relay_asks: None,
        reads_again: Duration::from_millis(100),
    }));
    let url = format!("https://{listen}");
    let key = SigningKey::from_bytes(&[1; 32]);
    let first = Chain::make(&key, "rui".into(), "Rui".into(), "A".into(), 0).unwrap();
    let network = first.hash();

    let trusts =
        |root: &CertificateDer<'static>| Door::new(&url, vec![root.clone()], None).unwrap();
    let door = trusts(&old);
    let made = async || door.make(password.clone(), first.clone()).await;
    let mut last = made().await;
    for _ in 0..50 {
        if last.is_ok() {
            break;
        }
        tokio::time::sleep(Duration::from_millis(50)).await;
        last = made().await;
    }
    assert_eq!(last.unwrap().last, 1);
    assert_eq!(door.chain(&key, network, &mut None).await.unwrap(), 1);

    // Nobody in public signed this certificate, and plain HTTP is only for this computer.
    let stranger = Door::new(&url, Vec::new(), None).unwrap();
    let got = stranger.chain(&key, network, &mut None).await;
    assert!(matches!(got, Err(Failed::Off(_))));
    assert!(Door::new("http://relay.example.com:8443", Vec::new(), None).is_err());

    // A key that does not belong to the certificate changes nothing.
    fs::write(folder.join("key.pem"), "broken").unwrap();
    tokio::time::sleep(Duration::from_millis(300)).await;
    assert_eq!(
        trusts(&old).chain(&key, network, &mut None).await.unwrap(),
        1
    );

    let new = write(&folder);
    tokio::time::sleep(Duration::from_millis(500)).await;
    assert_eq!(
        trusts(&new).chain(&key, network, &mut None).await.unwrap(),
        1
    );
    let got = trusts(&old).chain(&key, network, &mut None).await;
    assert!(matches!(got, Err(Failed::Off(_))));
}
