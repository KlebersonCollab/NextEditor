//! Why a connection ended or did not begin, as one word for the host.

use iroh::endpoint::{ConnectError, ConnectWithOptsError, ConnectingError, ConnectionError};
use iroh::endpoint::{TransportErrorCode, VarInt};

/// Closes of ours, which the other side can read. A number keeps its meaning for ever.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u32)]
pub enum Close {
    Ended = 0,
    NotAMember = 1,
    TakenOut = 2,
    /// Both called at once, or one called again: another connection is used.
    CalledTwice = 3,
    NoAnswer = 4,
    BadLine = 5,
}

/// The kind of a stream is not known here. The code of the end of a stream, not of a connection.
pub const NOT_KNOWN: u32 = 1;

impl Close {
    const ALL: [Close; 6] = [
        Close::Ended,
        Close::NotAMember,
        Close::TakenOut,
        Close::CalledTwice,
        Close::NoAnswer,
        Close::BadLine,
    ];

    pub fn word(self) -> &'static str {
        match self {
            Close::Ended => "ended",
            Close::NotAMember => "not-a-member",
            Close::TakenOut => "taken-out",
            Close::CalledTwice => "called-twice",
            Close::NoAnswer => "no-answer",
            Close::BadLine => "bad-line",
        }
    }

    pub fn code(self) -> VarInt {
        VarInt::from_u32(self as u32)
    }
}

/// The alert of TLS when the two sides have no protocol in common.
const NO_COMMON_PROTOCOL: u8 = 120;

pub fn of_connection(why: &ConnectionError) -> &'static str {
    match why {
        ConnectionError::ApplicationClosed(close) => Close::ALL
            .into_iter()
            .find(|one| one.code() == close.error_code)
            .map_or("ended", Close::word),
        ConnectionError::ConnectionClosed(close) => of_code(close.error_code),
        ConnectionError::TransportError(error) => of_code(error.code),
        ConnectionError::TimedOut => "no-answer",
        ConnectionError::LocallyClosed => "ended",
        _ => "lost",
    }
}

fn of_code(code: TransportErrorCode) -> &'static str {
    if code == TransportErrorCode::crypto(NO_COMMON_PROTOCOL) {
        "other-version"
    } else if code == TransportErrorCode::CONNECTION_REFUSED {
        "refused"
    } else {
        "lost"
    }
}

pub fn of_connect(why: &ConnectError) -> &'static str {
    match why {
        ConnectError::Connection { source, .. }
        | ConnectError::Connecting {
            source: ConnectingError::ConnectionError { source, .. },
            ..
        } => of_connection(source),
        ConnectError::Connect {
            source: ConnectWithOptsError::NoAddress { .. },
            ..
        } => "no-address",
        _ => "lost",
    }
}
