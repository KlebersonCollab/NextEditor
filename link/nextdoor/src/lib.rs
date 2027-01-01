//! The door of the networks of teams. It keeps the list of members of each network and takes one
//! change for each number, holds the sealed invitation and the sealed knocks of new members, and
//! tells the relay who may connect. It cannot write a change, and it cannot read what is sealed.

mod config;
mod door;
mod network;
mod often;
mod serve;
mod store;
mod tls;

pub use config::Config;
pub use serve::run;
pub use store::new_password;

/// A word that goes back to who asked, or that says at the start what is wrong.
pub type Failure = Box<dyn std::error::Error + Send + Sync>;

/// A line of the log. It has no name of a person and no address, and a log that is gone does not
/// stop the door.
macro_rules! say {
    ($($text:tt)*) => {{
        use std::io::Write;
        let _ = writeln!(std::io::stderr(), $($text)*);
    }};
}
use say;
