//! What a computer of a team and `nextdoor` say to each other: the code of a new member, what is
//! sealed with it, and the asks that are signed with the key of the computer.
//!
//! With the feature `client` there is [`Door`], which has the connection too.

mod ask;
mod code;
#[cfg(feature = "client")]
mod door;

pub use ask::{
    Answered, Ask, Changes, GetInvitation, Kept, Knocked, LookKnock, Make, MayEnter, No, OpenKnock,
    OpenKnocks, PutKnock, SealedInvitation, Signed,
};
pub use code::{Code, Invitation, Knock, Sealed, number_of};
#[cfg(feature = "client")]
pub use door::{Door, Failed};

/// The most bytes of a request, and of a sealed text in it.
pub const MAX_ASK: usize = 8 * 1024;
pub const MAX_SEALED: usize = 2048;

/// The most changes in one answer. The one who asks goes on after the last of them.
pub const MAX_CHANGES_AT_ONCE: usize = 500;

/// How far the time of a signed ask may be from the clock of the door, in seconds.
pub const CLOCK: u64 = 60;
