use std::path::PathBuf;
use std::process::ExitCode;

use nextdoor::{Config, Failure, new_password, run};

const USE: &str = "nextdoor --config <file> [--new-password]";

fn main() -> ExitCode {
    match start() {
        Ok(()) => ExitCode::SUCCESS,
        Err(why) => {
            eprintln!("nextdoor: {why}");
            ExitCode::FAILURE
        }
    }
}

fn start() -> Result<(), Failure> {
    let mut file = None;
    let mut is_password = false;
    let mut words = std::env::args_os().skip(1);
    while let Some(word) = words.next() {
        match word.to_str() {
            Some("--config") => file = words.next().map(PathBuf::from),
            Some("--new-password") => is_password = true,
            Some("--version") => {
                println!("nextdoor {}", env!("CARGO_PKG_VERSION"));
                return Ok(());
            }
            _ => return Err(USE.into()),
        }
    }
    let config = Config::read(&file.ok_or(USE)?)?;
    if is_password {
        println!("password: {}", new_password(&config.store)?);
        return Ok(());
    }
    tokio::runtime::Builder::new_multi_thread()
        .worker_threads(2)
        .max_blocking_threads(16)
        .enable_all()
        .build()?
        .block_on(run(config))
}
