//! nextlink and a door with a certificate, as on a server. All the rest is in
//! `tests/test_door_link.py`.

use std::fs;
use std::io::{BufRead, BufReader, Write};
use std::net::TcpListener;
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::time::Duration;

use nextdoor::{Config, new_password, run};
use rcgen::generate_simple_self_signed;
use serde_json::{Value, json};

struct Link {
    program: Child,
    orders: ChildStdin,
    lines: BufReader<ChildStdout>,
}

impl Link {
    fn start(args: &[&str]) -> Link {
        let mut program = Command::new(env!("CARGO_BIN_EXE_nextlink"))
            .args(args)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .spawn()
            .unwrap();
        Link {
            orders: program.stdin.take().unwrap(),
            lines: BufReader::new(program.stdout.take().unwrap()),
            program,
        }
    }

    /// The next of its lines that is one of `kinds`.
    fn say(&mut self, order: &Value, kinds: &[&str]) -> Value {
        writeln!(self.orders, "{order}").unwrap();
        loop {
            let mut line = String::new();
            assert_ne!(self.lines.read_line(&mut line).unwrap(), 0, "it ended");
            let line: Value = serde_json::from_str(&line).unwrap();
            if kinds.contains(&line["is"].as_str().unwrap()) {
                return line;
            }
        }
    }
}

impl Drop for Link {
    fn drop(&mut self) {
        let _ = self.program.kill();
        let _ = self.program.wait();
    }
}

/// Writes a new certificate for `127.0.0.1`, and gives the file that a client can trust.
fn write(folder: &Path, name: &str) -> PathBuf {
    let made = generate_simple_self_signed(["127.0.0.1".to_string()]).unwrap();
    fs::write(folder.join(format!("{name}.pem")), made.cert.pem()).unwrap();
    let key = made.signing_key.serialize_pem();
    fs::write(folder.join(format!("{name}-key.pem")), key).unwrap();
    let file = folder.join(format!("{name}.der"));
    fs::write(&file, made.cert.der()).unwrap();
    file
}

fn open(door: &str, root: Option<&Path>) -> Value {
    let key = "07".repeat(32);
    let mut order = json!({"do": "open", "key": key, "listen": ["127.0.0.1"], "door": door});
    if let Some(root) = root {
        order["check"] = json!({"root": root});
    }
    order
}

#[test]
fn the_door_has_a_certificate() {
    let folder = PathBuf::from(env!("CARGO_TARGET_TMPDIR")).join("https");
    let _ = fs::remove_dir_all(&folder);
    fs::create_dir_all(&folder).unwrap();
    let (right, other) = (write(&folder, "door"), write(&folder, "other"));
    let listen = TcpListener::bind("127.0.0.1:0")
        .unwrap()
        .local_addr()
        .unwrap();
    let password = new_password(&folder.join("store")).unwrap();
    let runtime = tokio::runtime::Runtime::new().unwrap();
    runtime.spawn(run(Config {
        listen,
        certificate: Some(folder.join("door.pem")),
        key: Some(folder.join("door-key.pem")),
        store: folder.join("store"),
        relay_asks: None,
        reads_again: Duration::from_secs(60),
    }));
    let url = format!("https://{listen}");
    let make =
        json!({"do": "make", "password": password, "person": "ana", "name": "Ana", "pc": "A"});
    let ends = ["made", "failed"];

    let mut link = Link::start(&["--check"]);
    link.say(&open(&url, Some(&right)), &["is-open"]);
    let mut said = link.say(&make, &ends);
    for _ in 0..5 {
        if said["is"] == "made" {
            break;
        }
        std::thread::sleep(Duration::from_millis(500));
        said = link.say(&make, &ends);
    }
    assert_eq!(said["is"], "made", "{said}");
    let rename = json!({"do": "change", "change": "rename", "person": "ana", "name": "Ana B"});
    let said = link.say(&rename, &["changed", "failed"]);
    assert_eq!(said["is"], "changed", "{said}");

    // Nobody in public signed this certificate, and another one is not it.
    for (args, root) in [(&[][..], None), (&["--check"][..], Some(&*other))] {
        let mut link = Link::start(args);
        link.say(&open(&url, root), &["is-open"]);
        let said = link.say(&make, &ends);
        assert_eq!(said["why"], "door-is-off", "{said}");
    }

    // The product takes no certificate from a line, and a test only for a door on this computer.
    let said = Link::start(&[]).say(&open(&url, Some(&right)), &["bad-command", "is-open"]);
    assert_eq!(said["why"], "bad-open", "{said}");
    for elsewhere in [
        "https://relay.example.com:8443",
        "https://127.0.0.1:1@relay.example.com",
        "https://127.0.0.1.example.com:8443",
    ] {
        let order = open(elsewhere, Some(&right));
        let said = Link::start(&["--check"]).say(&order, &["failed", "is-open"]);
        assert_eq!(said["why"], "bad-door", "{said}");
    }
}
