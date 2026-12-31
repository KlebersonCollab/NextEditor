use std::fmt;

/// Why a change or a chain does not count.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Refusal {
    Nothing,
    MissingNumber,
    OtherBefore,
    OtherNetwork,
    BadSign,
    NotAMember,
    NoRight,
    OnlyTheFirst,
    NotTheFirst,
    BadKey,
    KeyIsKnown,
    KeyIsOut,
    NoSuchKey,
    NoSuchPerson,
    OtherName,
    IsSecond,
    IsNotSecond,
    LastPcOfTheOwner,
    BadText,
    TooMany,
    Older,
    Different,
}

impl Refusal {
    /// The word that other programs get.
    pub fn word(self) -> &'static str {
        match self {
            Refusal::Nothing => "nothing",
            Refusal::MissingNumber => "missing-number",
            Refusal::OtherBefore => "other-before",
            Refusal::OtherNetwork => "other-network",
            Refusal::BadSign => "bad-sign",
            Refusal::NotAMember => "not-a-member",
            Refusal::NoRight => "no-right",
            Refusal::OnlyTheFirst => "only-the-first",
            Refusal::NotTheFirst => "not-the-first",
            Refusal::BadKey => "bad-key",
            Refusal::KeyIsKnown => "key-is-known",
            Refusal::KeyIsOut => "key-is-out",
            Refusal::NoSuchKey => "no-such-key",
            Refusal::NoSuchPerson => "no-such-person",
            Refusal::OtherName => "other-name",
            Refusal::IsSecond => "is-second",
            Refusal::IsNotSecond => "is-not-second",
            Refusal::LastPcOfTheOwner => "last-pc-of-the-owner",
            Refusal::BadText => "bad-text",
            Refusal::TooMany => "too-many",
            Refusal::Older => "older",
            Refusal::Different => "different",
        }
    }
}

impl fmt::Display for Refusal {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.word())
    }
}

impl std::error::Error for Refusal {}
