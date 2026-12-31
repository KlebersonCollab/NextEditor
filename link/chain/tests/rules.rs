mod common;

use chain::{Action, Chain, Change, Hex, MAX_CHANGES, Refusal, Role};
use common::*;
use ed25519_dalek::Signer;

fn role(chain: &Chain, number: u8) -> Option<Role> {
    chain.team().role_of(&id(number))
}

/// A change with a right signature over whatever it says.
fn forged(by: u8, number: u64, before: chain::Hash, action: Action) -> Change {
    let mut change = Change {
        number,
        before,
        action,
        by: id(by),
        time: 0,
        sign: Hex([0; 64]),
    };
    change.sign = Hex(key(by).sign(&change.signed_bytes()).to_bytes());
    change
}

/// The next change by somebody who has no right to it, with a right signature.
fn next_by(chain: &Chain, by: u8, action: Action) -> Change {
    forged(by, chain.changes().len() as u64 + 1, chain.last(), action)
}

#[track_caller]
fn refused(chain: &Chain, by: u8, action: Action, why: Refusal) {
    let change = next_by(chain, by, action.clone());
    assert_eq!(chain.clone().join(&[change]), Err(why));
    assert_eq!(chain.next(&key(by), action, 0), Err(why));
}

#[test]
fn make_gives_a_network_with_one_owner() {
    let chain = network();
    assert_eq!(role(&chain, 1), Some(Role::Owner));
    assert_eq!(chain.network(), chain.changes()[0].hash());
    refused(
        &chain,
        1,
        Action::Make {
            person: "eva".into(),
            name: "Eva".into(),
            pc: "X".into(),
        },
        Refusal::OnlyTheFirst,
    );
}

#[test]
fn the_first_change_has_to_be_make() {
    let zero = Hex([0; 32]);
    let first = forged(1, 1, zero, add(2, "bia"));
    assert_eq!(
        Chain::read(&[first], None).err(),
        Some(Refusal::NotTheFirst)
    );
    let make = network().changes()[0].action.clone();
    let late = forged(1, 2, zero, make.clone());
    assert_eq!(
        Chain::read(&[late], None).err(),
        Some(Refusal::MissingNumber)
    );
    let after = forged(1, 1, Hex([1; 32]), make);
    assert_eq!(
        Chain::read(&[after], None).err(),
        Some(Refusal::OtherBefore)
    );
    assert_eq!(Chain::read(&[], None).err(), Some(Refusal::Nothing));
}

#[test]
fn only_owners_let_in_and_take_out() {
    let mut chain = team();
    refused(&chain, 3, add(9, "eva"), Refusal::NoRight);
    refused(&chain, 3, remove(4), Refusal::NoRight);
    refused(&chain, 3, remove(3), Refusal::NoRight);
    refused(&chain, 9, add(9, "eva"), Refusal::NotAMember);
    does(&mut chain, 2, add(6, "eva")).unwrap();
    does(&mut chain, 2, remove(3)).unwrap();
    assert_eq!(role(&chain, 6), Some(Role::Member));
    assert_eq!(role(&chain, 3), None);
    assert!(!chain.team().persons().contains_key("caio"));
    refused(&chain, 1, remove(3), Refusal::NoSuchKey);
}

#[test]
fn a_person_stays_while_they_have_a_pc() {
    let mut chain = team();
    does(&mut chain, 1, remove(4)).unwrap();
    assert!(chain.team().persons().contains_key("dora"));
    does(&mut chain, 1, remove(5)).unwrap();
    assert!(!chain.team().persons().contains_key("dora"));
}

#[test]
fn a_removed_key_never_counts_again() {
    let mut chain = team();
    let old = chain.next(&key(2), add(6, "eva"), 0).unwrap();
    does(&mut chain, 1, remove(2)).unwrap();
    assert_eq!(chain.join(&[old]), Err(Refusal::Different));
    refused(&chain, 2, add(6, "eva"), Refusal::NotAMember);
    refused(&chain, 1, add(2, "bia"), Refusal::KeyIsOut);
    refused(&chain, 1, add(2, "other"), Refusal::KeyIsOut);
    // With a new key the person is back, as a member.
    does(&mut chain, 1, add(7, "bia")).unwrap();
    assert_eq!(role(&chain, 7), Some(Role::Member));
}

#[test]
fn only_the_owner_names_a_second_one() {
    let mut chain = team();
    refused(&chain, 2, second("caio"), Refusal::NoRight);
    refused(&chain, 2, not_second("bia"), Refusal::NoRight);
    refused(&chain, 3, second("caio"), Refusal::NoRight);
    refused(&chain, 1, second("bia"), Refusal::IsSecond);
    refused(&chain, 1, second("rui"), Refusal::NoRight);
    refused(&chain, 1, not_second("caio"), Refusal::IsNotSecond);
    refused(&chain, 1, second("nobody"), Refusal::NoSuchPerson);
    does(&mut chain, 1, not_second("bia")).unwrap();
    refused(&chain, 2, add(6, "eva"), Refusal::NoRight);
    refused(&chain, 2, Action::TakesOver, Refusal::NoRight);
}

#[test]
fn a_second_owner_reaches_the_owner_only_by_taking_over() {
    let mut chain = team();
    refused(&chain, 2, remove(1), Refusal::NoRight);
    refused(&chain, 2, add(6, "rui"), Refusal::NoRight);
    refused(&chain, 2, rename("rui", "X"), Refusal::NoRight);
    refused(&chain, 1, Action::TakesOver, Refusal::NoRight);
    refused(&chain, 3, Action::TakesOver, Refusal::NoRight);
    does(&mut chain, 1, add(8, "rui")).unwrap();
    does(&mut chain, 1, second("dora")).unwrap();
    // Neither over another second owner.
    refused(&chain, 2, remove(4), Refusal::NoRight);
    refused(&chain, 2, add(6, "dora"), Refusal::NoRight);

    does(&mut chain, 2, Action::TakesOver).unwrap();
    assert_eq!(role(&chain, 2), Some(Role::Owner));
    assert_eq!(role(&chain, 4), Some(Role::Second));
    for old in [1, 8] {
        assert!(chain.team().out().contains(&id(old)));
        refused(&chain, old, add(6, "eva"), Refusal::NotAMember);
        refused(&chain, 2, add(old, "rui"), Refusal::KeyIsOut);
    }
}

#[test]
fn a_second_owner_has_their_own_pcs() {
    let mut chain = team();
    does(&mut chain, 2, add(6, "bia")).unwrap();
    assert_eq!(role(&chain, 6), Some(Role::Second));
    does(&mut chain, 6, remove(2)).unwrap();
    assert_eq!(role(&chain, 6), Some(Role::Second));
}

#[test]
fn the_owner_keeps_one_pc() {
    let mut chain = team();
    refused(&chain, 1, remove(1), Refusal::LastPcOfTheOwner);
    does(&mut chain, 1, add(6, "rui")).unwrap();
    does(&mut chain, 6, remove(1)).unwrap();
    refused(&chain, 6, remove(6), Refusal::LastPcOfTheOwner);
}

#[test]
fn rename_changes_the_name_only() {
    let mut chain = team();
    does(&mut chain, 2, rename("caio", "Caio Ferraz")).unwrap();
    assert_eq!(chain.team().persons()["caio"].name, "Caio Ferraz");
    assert_eq!(role(&chain, 3), Some(Role::Member));
    refused(&chain, 3, rename("caio", "Rui"), Refusal::NoRight);
    refused(&chain, 1, rename("nobody", "X"), Refusal::NoSuchPerson);
    refused(&chain, 1, add(6, "caio"), Refusal::OtherName);
}

#[test]
fn a_key_is_in_the_list_once() {
    let chain = team();
    refused(&chain, 1, add(3, "caio"), Refusal::KeyIsKnown);
    refused(&chain, 1, add(1, "eva"), Refusal::KeyIsKnown);
}

#[test]
fn keys_that_nobody_can_have_are_refused() {
    let chain = network();
    let not_a_point = (0..=255)
        .map(|b| Hex([b; 32]))
        .find(|key| ed25519_dalek::VerifyingKey::from_bytes(&key.0).is_err())
        .unwrap();
    let mut one = [0; 32];
    one[0] = 1;
    for key in [not_a_point, Hex([0; 32]), Hex(one)] {
        let action = Action::Add {
            key,
            person: "eva".into(),
            name: "Eva".into(),
            pc: "X".into(),
        };
        refused(&chain, 1, action, Refusal::BadKey);
    }
}

#[test]
fn number_and_hash_have_to_follow() {
    let chain = team();
    let next = chain.changes().len() as u64 + 1;
    let bad_before = forged(1, next, chain.changes()[2].hash(), remove(3));
    assert_eq!(chain.clone().join(&[bad_before]), Err(Refusal::OtherBefore));
    for number in [0, next + 1, u64::MAX] {
        let change = forged(1, number, chain.last(), remove(3));
        assert_eq!(chain.clone().join(&[change]), Err(Refusal::MissingNumber));
    }
    // A number that is missing in the middle of what came.
    let first = chain.next(&key(1), remove(3), 0).unwrap();
    let third = forged(1, next + 2, first.hash(), remove(4));
    let mut same = chain.clone();
    assert_eq!(same.join(&[first, third]), Err(Refusal::MissingNumber));
    assert_eq!(same.changes(), chain.changes(), "nothing of it was taken");
}

#[test]
fn a_shorter_chain_is_refused() {
    let mut chain = team();
    let before = chain.changes().to_vec();
    does(&mut chain, 1, remove(3)).unwrap();
    for count in 1..=before.len() {
        assert_eq!(chain.join(&before[..count]), Err(Refusal::Older));
    }
    assert_eq!(chain.join(&[]), Err(Refusal::Nothing));
    assert_eq!(role(&chain, 3), None);
}

#[test]
fn a_different_chain_is_refused() {
    let base = team();
    let (mut ours, mut theirs) = (base.clone(), base.clone());
    does(&mut ours, 1, remove(3)).unwrap();
    // The other owner wrote the same number, and more after it.
    does(&mut theirs, 2, add(6, "eva")).unwrap();
    does(&mut theirs, 2, add(7, "eva")).unwrap();
    assert_eq!(ours.join(theirs.changes()), Err(Refusal::Different));
    assert_eq!(ours.join(&theirs.changes()[6..]), Err(Refusal::Different));
    // What follows the other one does not follow ours.
    assert_eq!(ours.join(&theirs.changes()[7..]), Err(Refusal::OtherBefore));

    let other = Chain::make(&key(2), "bia".into(), "BIA".into(), "X".into(), 0).unwrap();
    assert_eq!(
        ours.join(std::slice::from_ref(&other)),
        Err(Refusal::Different)
    );
    assert_eq!(
        Chain::read(&[other], Some(ours.network())).err(),
        Some(Refusal::OtherNetwork)
    );
}

#[test]
fn the_end_alone_and_the_whole_chain_are_both_taken() {
    let mut known = team();
    let mut longer = known.clone();
    does(&mut longer, 1, remove(3)).unwrap();
    does(&mut longer, 1, remove(4)).unwrap();
    let count = known.changes().len();
    let mut other = known.clone();
    assert_eq!(known.join(&longer.changes()[count..]), Ok(2));
    assert_eq!(other.join(longer.changes()), Ok(2));
    assert_eq!(other.join(longer.changes()), Ok(0));
    assert_eq!(known.team(), other.team());
    assert_eq!(known.last(), longer.last());
}

#[test]
fn two_changes_for_one_number_do_not_both_count() {
    let mut chain = team();
    let of_rui = chain.next(&key(1), add(6, "eva"), 0).unwrap();
    let of_bia = chain.next(&key(2), remove(3), 0).unwrap();
    assert_eq!(chain.join(&[of_rui]), Ok(1));
    assert_eq!(chain.join(&[of_bia]), Err(Refusal::Different));
}

#[test]
fn a_changed_field_breaks_the_signature() {
    let chain = network();
    let change = chain.next(&key(1), add(2, "bia"), 5).unwrap();
    let mut time = change.clone();
    time.time = 6;
    let mut action = change.clone();
    action.action = add(3, "bia");
    let mut by = change.clone();
    by.by = id(2);
    let mut sign = change.clone();
    sign.sign.0[0] ^= 1;
    for bad in [time, action, by, sign] {
        assert_eq!(chain.clone().join(&[bad]), Err(Refusal::BadSign));
    }
    assert_eq!(chain.clone().join(&[change]), Ok(1));
}

#[test]
fn texts_have_limits() {
    let chain = network();
    let add = |person: &str, name: &str, pc: &str| Action::Add {
        key: id(2),
        person: person.into(),
        name: name.into(),
        pc: pc.into(),
    };
    let long = |count| "a".repeat(count);
    for bad in [
        add("", "Bia", "PC"),
        add("Bia", "Bia", "PC"),
        add("b/a", "Bia", "PC"),
        add(&long(33), "Bia", "PC"),
        add("bia", "", "PC"),
        add("bia", " Bia", "PC"),
        add("bia", "B\nia", "PC"),
        add("bia", "Bia\u{202e}", "PC"),
        add("bia", "\u{200b}", "PC"),
        add("bia", &long(129), "PC"),
        add("bia", "Bia", ""),
        add("bia", "Bia", &long(65)),
    ] {
        refused(&chain, 1, bad, Refusal::BadText);
    }
    for good in [
        add(&long(32), &long(128), &long(64)),
        add("bia-2", "Beatriz São João 美", "STUDIO-02"),
    ] {
        assert!(chain.next(&key(1), good, 0).is_ok());
    }
    let first = Chain::make(&key(1), "rui".into(), "\t".into(), "PC".into(), 0);
    assert_eq!(first, Err(Refusal::BadText));
}

#[test]
fn a_chain_has_a_limit() {
    let mut chain = network();
    let mut changes = chain.changes().to_vec();
    let mut before = chain.last();
    for number in 2..=MAX_CHANGES as u64 + 1 {
        let change = forged(1, number, before, rename("rui", "Rui"));
        before = change.hash();
        changes.push(change);
    }
    assert_eq!(chain.join(&changes), Err(Refusal::TooMany));
    changes.pop();
    assert_eq!(chain.join(&changes), Ok(MAX_CHANGES - 1));
    assert_eq!(
        chain.next(&key(1), rename("rui", "X"), 0),
        Err(Refusal::TooMany)
    );
}

/// When this fails, the networks that exist can not be read any more.
#[test]
fn the_form_of_the_bytes_stays() {
    let chain = team();
    let change = chain.next(&key(1), add(6, "eva"), 1_700_000_000).unwrap();
    let mut expected = b"next-team change 1\n".to_vec();
    expected.extend([0, 0, 0, 0, 0, 0, 0, 7]);
    expected.extend(chain.last().0);
    expected.extend(b"\0\0\0\x03add");
    expected.extend(b"\0\0\0\x20");
    expected.extend(id(6).0);
    expected.extend(b"\0\0\0\x03eva\0\0\0\x03EVA\0\0\0\x04PC-6");
    expected.extend(id(1).0);
    expected.extend(1_700_000_000u64.to_be_bytes());
    assert_eq!(change.signed_bytes(), expected);
    assert_eq!(network().network().to_string(), GOLDEN_NETWORK);
}

const GOLDEN_NETWORK: &str = "91048406c1518c9be298b4f996a35bd5bb634db8d0b84022c343ff3a6431d55b";

#[test]
fn json_is_one_line_and_comes_back_the_same() {
    let mut chain = team();
    does(&mut chain, 1, rename("caio", "Caio \"C\" \\ é")).unwrap();
    does(&mut chain, 1, not_second("bia")).unwrap();
    does(&mut chain, 1, second("caio")).unwrap();
    does(&mut chain, 1, remove(5)).unwrap();
    does(&mut chain, 3, Action::TakesOver).unwrap();
    let lines: Vec<String> = chain
        .changes()
        .iter()
        .map(|change| serde_json::to_string(change).unwrap())
        .collect();
    assert!(lines.iter().all(|line| !line.contains('\n')));
    let back: Vec<Change> = lines
        .iter()
        .map(|line| serde_json::from_str(line).unwrap())
        .collect();
    assert_eq!(back, chain.changes());
    let read = Chain::read(&back, Some(chain.network())).unwrap();
    assert_eq!(read.team(), chain.team());
}

#[test]
fn json_that_says_more_or_less_is_refused() {
    let line = serde_json::to_string(&team().changes()[1]).unwrap();
    let bad = [
        line.replacen('{', "{\"more\":1,", 1),
        line.replace("\"add\"", "\"remove\""),
        line.replace("\"add\"", "\"dance\""),
        line.replace("\"pc\"", "\"PC\""),
        line.replace("\"number\":2", "\"number\":-2"),
        line.replace("\"number\":2", "\"number\":2,\"number\":2"),
        line.replace(&id(2).to_string(), &id(2).to_string().to_uppercase()),
        line.replace(&id(2).to_string(), "ab"),
    ];
    for bad in bad {
        assert_ne!(bad, line);
        assert!(serde_json::from_str::<Change>(&bad).is_err(), "{bad}");
    }
}
