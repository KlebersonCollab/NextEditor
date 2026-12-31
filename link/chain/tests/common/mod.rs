use chain::{Action, Chain, Change, Hex, Key, Refusal, SigningKey};

/// The key of a PC of a test, always the same for a number.
pub fn key(number: u8) -> SigningKey {
    SigningKey::from_bytes(&[number; 32])
}

pub fn id(number: u8) -> Key {
    Hex(key(number).verifying_key().to_bytes())
}

pub fn add(number: u8, person: &str) -> Action {
    Action::Add {
        key: id(number),
        person: person.into(),
        name: person.to_uppercase(),
        pc: format!("PC-{number}"),
    }
}

pub fn remove(number: u8) -> Action {
    Action::Remove { key: id(number) }
}

pub fn second(person: &str) -> Action {
    Action::Second {
        person: person.into(),
    }
}

pub fn not_second(person: &str) -> Action {
    Action::NotSecond {
        person: person.into(),
    }
}

pub fn rename(person: &str, name: &str) -> Action {
    Action::Rename {
        person: person.into(),
        name: name.into(),
    }
}

/// A network of rui, whose PC is number 1.
pub fn network() -> Chain {
    let first = Chain::make(&key(1), "rui".into(), "RUI".into(), "PC-1".into(), 1000).unwrap();
    Chain::read(&[first], None).unwrap()
}

/// The PC with this number signs the next change, and the list takes it.
pub fn does(chain: &mut Chain, by: u8, action: Action) -> Result<Change, Refusal> {
    let change = chain.next(&key(by), action, 2000)?;
    assert_eq!(chain.join(std::slice::from_ref(&change)), Ok(1));
    Ok(change)
}

/// rui (1, owner), bia (2, second owner), caio (3) and dora (4, 5).
pub fn team() -> Chain {
    let mut chain = network();
    for action in [
        add(2, "bia"),
        second("bia"),
        add(3, "caio"),
        add(4, "dora"),
        add(5, "dora"),
    ] {
        does(&mut chain, 1, action).unwrap();
    }
    chain
}
