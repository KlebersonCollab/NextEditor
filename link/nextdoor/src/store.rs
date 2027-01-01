use std::fs::{self, File};
use std::io::{ErrorKind, Write};
use std::path::{Path, PathBuf};

use chain::{Chain, Change, Hash};
use door_talk::Code;
use serde::{Deserialize, Serialize};

use crate::Failure;
use crate::network::{Network, OpenCode};

/// The folder of the door: `password`, `networks/<name of the network>.json`, `restart-relay`,
/// which is written when the relay has to look again who may connect, and `relay-waits` until then.
pub struct Store {
    folder: PathBuf,
    /// So that two doors never write the same files.
    _lock: File,
}

#[derive(Serialize)]
struct Written<'a> {
    changes: &'a [Change],
    code: &'a Option<OpenCode>,
}

#[derive(Deserialize)]
struct Read {
    changes: Vec<Change>,
    code: Option<OpenCode>,
}

impl Store {
    pub fn open(folder: &Path) -> Result<Store, Failure> {
        let say = |why: &dyn std::fmt::Display| format!("{}: {why}", folder.display());
        fs::create_dir_all(folder.join("networks")).map_err(|why| say(&why))?;
        let lock = File::create(folder.join("lock")).map_err(|why| say(&why))?;
        lock.try_lock()
            .map_err(|_| say(&"another nextdoor has this folder"))?;
        Ok(Store {
            folder: folder.into(),
            _lock: lock,
        })
    }

    /// The hash of the password that makes networks. Read each time, so a new one counts at once.
    pub fn password(&self) -> Result<Option<Hash>, Failure> {
        let file = self.folder.join("password");
        match fs::read_to_string(&file) {
            Ok(text) => Ok(Some(
                Hash::read(text.trim()).ok_or_else(|| format!("{} is broken", file.display()))?,
            )),
            Err(why) if why.kind() == ErrorKind::NotFound => Ok(None),
            Err(why) => Err(format!("{}: {why}", file.display()).into()),
        }
    }

    /// Every network, checked from its first change. One that is broken stops the start: without it
    /// the door would say that its members are strangers.
    pub fn networks(&self) -> Result<Vec<Network>, Failure> {
        let mut networks = Vec::new();
        for entry in fs::read_dir(self.folder.join("networks"))? {
            let file = entry?.path();
            if file.extension().is_none_or(|end| end != "json") {
                continue;
            }
            let network = read(&file)
                .map_err(|why| format!("{}: {why}. Put its backup in its place", file.display()))?;
            networks.push(network);
        }
        Ok(networks)
    }

    pub fn put(&self, network: &Network) -> std::io::Result<()> {
        let written = Written {
            changes: network.chain.changes(),
            code: &network.code,
        };
        let name = format!("{}.json", network.chain.network());
        let text = serde_json::to_vec(&written)?;
        write_whole(&self.folder.join("networks").join(name), &text)
    }

    /// What starts the relay again looks at this file. What is in it says nothing.
    pub fn restart_relay(&self) -> std::io::Result<()> {
        fs::write(self.folder.join("restart-relay"), "again\n")?;
        match fs::remove_file(self.folder.join("relay-waits")) {
            Err(why) if why.kind() != ErrorKind::NotFound => Err(why),
            _ => Ok(()),
        }
    }

    /// The relay has to start again, but maybe not yet. Kept in a file, so that it is not forgotten
    /// when the door ends before that.
    pub fn relay_waits(&self) -> std::io::Result<()> {
        write_whole(&self.folder.join("relay-waits"), b"")
    }

    pub fn does_relay_wait(&self) -> bool {
        self.folder.join("relay-waits").exists()
    }
}

fn read(file: &Path) -> Result<Network, Failure> {
    let name = file
        .file_stem()
        .and_then(|name| name.to_str())
        .and_then(Hash::read)
        .ok_or("this is not the name of a network")?;
    let read: Read = serde_json::from_slice(&fs::read(file)?)?;
    Ok(Network {
        chain: Chain::read(&read.changes, Some(name))?,
        code: read.code,
    })
}

/// Makes the password that makes networks, and keeps only its hash. A door that runs takes it at
/// once.
pub fn new_password(folder: &Path) -> Result<String, Failure> {
    fs::create_dir_all(folder)?;
    let password = Code::new();
    write_whole(
        &folder.join("password"),
        password.name().to_string().as_bytes(),
    )?;
    Ok(password.to_string())
}

/// The file is the old one or the new one, also when the power goes in the middle.
fn write_whole(file: &Path, text: &[u8]) -> std::io::Result<()> {
    let new = file.with_extension("new");
    let mut out = File::create(&new)?;
    out.write_all(text)?;
    out.sync_all()?;
    drop(out);
    fs::rename(&new, file)?;
    // On Linux the new name is only kept when the folder is.
    #[cfg(unix)]
    if let Some(folder) = file.parent() {
        File::open(folder)?.sync_all()?;
    }
    Ok(())
}
