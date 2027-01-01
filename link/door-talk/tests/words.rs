use chain::{Hash, Hex, SigningKey};
use door_talk::{Ask, Code, Invitation, Knock, Sealed, Signed, number_of};

fn key(number: u8) -> SigningKey {
    SigningKey::from_bytes(&[number; 32])
}

fn invitation() -> Invitation {
    Invitation {
        network: Hex([7; 32]),
        by: Hex(key(1).verifying_key().to_bytes()),
        name: "Rui".into(),
        relay: "https://relay.example.com".into(),
    }
}

/// The same bytes with one letter of the text changed.
fn changed(sealed: &Sealed, at: usize) -> Sealed {
    let text: String = serde_json::from_value(serde_json::to_value(sealed).unwrap()).unwrap();
    let mut text = text.into_bytes();
    text[at] = if text[at] == b'A' { b'B' } else { b'A' };
    serde_json::from_value(String::from_utf8(text).unwrap().into()).unwrap()
}

#[test]
fn a_code_is_read_as_a_person_writes_it() {
    let code = Code::read("K7QM-4TZP-9XWD-20N1").unwrap();
    assert_eq!(code.to_string(), "K7QM-4TZP-9XWD-20N1");
    for text in [
        "k7qm4tzp9xwd2oni",
        " K7QM 4TZP 9XWD 2ONL ",
        "K7QM4TZP9XWD20N1",
    ] {
        assert_eq!(Code::read(text), Some(code.clone()), "{text}");
    }
    for text in [
        "",
        "K7QM-4TZP-9XWD-20N",
        "K7QM-4TZP-9XWD-20N12",
        "K7QM-4TZP-9XWD-20NU",
    ] {
        assert_eq!(Code::read(text), None, "{text}");
    }
    let one = Code::new();
    assert_eq!(Code::read(&one.to_string()), Some(one.clone()));
    assert_ne!(one, Code::new());
    // A log can have the code in it, but never its letters.
    assert!(!format!("{code:?}").contains("K7QM"));
}

#[test]
fn only_the_code_opens_the_invitation() {
    let code = Code::new();
    let sealed = code.seal_invitation(&invitation());
    assert_eq!(code.open_invitation(&sealed), Some(invitation()));
    assert_eq!(Code::new().open_invitation(&sealed), None);
    assert_ne!(sealed, code.seal_invitation(&invitation()));
    let length = serde_json::to_string(&sealed).unwrap().len() - 2;
    // The last letter can have bits that are no bits of the bytes.
    for at in 0..length - 1 {
        assert_eq!(code.open_invitation(&changed(&sealed, at)), None, "{at}");
    }
}

#[test]
fn a_knock_is_of_who_has_the_key() {
    let code = Code::new();
    let knock = Knock::new(&code, &key(2), "Bia".into(), "STUDIO-02".into());
    let sealed = code.seal_knock(&knock);
    assert_eq!(code.open_knock(&sealed), Some(knock.clone()));
    // An invitation is no knock, and a knock no invitation.
    assert_eq!(code.open_invitation(&sealed), None);
    assert_eq!(code.open_knock(&code.seal_invitation(&invitation())), None);
    // Somebody who has the code gives the key of another one, or takes the knock to another code.
    let mut other = knock.clone();
    other.key = Hex(key(3).verifying_key().to_bytes());
    assert_eq!(code.open_knock(&code.seal_knock(&other)), None);
    let next = Code::new();
    assert_eq!(next.open_knock(&next.seal_knock(&knock)), None);
    // A name that turns the text of the page around.
    let name = "Bia\u{202e}".to_string();
    let bad = Knock::new(&code, &key(2), name, "B".into());
    assert_eq!(code.open_knock(&code.seal_knock(&bad)), None);
}

#[test]
fn the_number_comes_from_the_key_and_the_code() {
    let (code, bia) = (Code::new(), Hex(key(2).verifying_key().to_bytes()));
    let number = number_of(&code, &bia);
    assert_eq!(number, number_of(&code, &bia));
    assert_eq!(number.len(), 7, "{number}");
    let others = (3..9).map(|other| number_of(&code, &Hex(key(other).verifying_key().to_bytes())));
    assert!(others.filter(|other| *other == number).count() < 2);
    // Fixed, because two builds have to show the same one.
    let code = Code::read("K7QM-4TZP-9XWD-2HNC").unwrap();
    assert_eq!(number_of(&code, &bia), NUMBER);
    assert_eq!(code.name().to_string(), NAME);
}

const NUMBER: &str = "301 433";
const NAME: &str = "3969529f075d0808299e03a0ba120bf3becab35f9320b2c2761ccf1057453740";

#[test]
fn a_signed_ask_is_of_one_network_and_one_time() {
    let network: Hash = Hex([1; 32]);
    let ask = Ask::Chain { after: 3 };
    let signed = Signed::new(&key(1), network, 1000, &ask);
    assert!(signed.is_signed());
    assert_eq!(serde_json::from_str::<Ask>(&signed.ask).unwrap(), ask);
    let change = |what: &dyn Fn(&mut Signed)| {
        let mut other = signed.clone();
        what(&mut other);
        assert!(!other.is_signed());
    };
    change(&|one| one.network = Hex([2; 32]));
    change(&|one| one.by = Hex(key(2).verifying_key().to_bytes()));
    change(&|one| one.time += 1);
    change(&|one| one.once = Hex([0; 16]));
    change(&|one| one.ask = one.ask.replace('3', "0"));
    // The same ask again is another one.
    assert_ne!(signed.sign, Signed::new(&key(1), network, 1000, &ask).sign);
}
