//! Random bytes and random changes, the same ones in each run.

mod common;

use chain::{Action, Chain, Change, Hex, Refusal, Role};
use common::*;

struct Random(u64);

impl Random {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        z ^ (z >> 31)
    }

    fn below(&mut self, end: usize) -> usize {
        (self.next() % end as u64) as usize
    }

    fn pick<'a, T>(&mut self, from: &'a [T]) -> &'a T {
        &from[self.below(from.len())]
    }
}

const PERSONS: [&str; 6] = ["rui", "bia", "caio", "dora", "eva", "BAD PERSON"];
const KEYS: usize = 14;

fn action(random: &mut Random) -> Action {
    let number = random.below(KEYS) as u8 + 1;
    let person = random.pick(&PERSONS);
    match random.below(10) {
        0 => Action::Make {
            person: (*person).into(),
            name: "X".into(),
            pc: "X".into(),
        },
        1..=4 => add(number, person),
        5 => remove(number),
        6 | 7 => second(person),
        8 => not_second(person),
        _ if random.below(4) == 0 => Action::TakesOver,
        _ => rename(person, &person.to_uppercase()),
    }
}

fn has_its_shape(chain: &Chain) {
    let team = chain.team();
    let owners: Vec<_> = team
        .persons()
        .iter()
        .filter(|(_, one)| one.role == Role::Owner)
        .collect();
    assert_eq!(owners.len(), 1);
    for person in team.persons().keys() {
        assert!(team.pcs().values().any(|pc| pc.person == *person));
    }
    for (key, pc) in team.pcs() {
        assert!(team.persons().contains_key(&pc.person));
        assert!(!team.out().contains(key));
    }
}

#[test]
fn random_changes_keep_the_rules() {
    let mut random = Random(1);
    let (mut taken, mut refused, mut takeovers) = (0, 0, 0);
    for _ in 0..60 {
        let mut chain = network();
        for _ in 0..80 {
            // Mostly one of the owners, so that enough of them count.
            let owners: Vec<u8> = (1..=KEYS as u8)
                .filter(|by| !matches!(chain.team().role_of(&id(*by)), None | Some(Role::Member)))
                .collect();
            let by = match random.below(4) {
                0 => random.below(KEYS) as u8 + 1,
                _ => *random.pick(&owners),
            };
            let action = action(&mut random);
            let before = chain.clone();
            let role = before.team().role_of(&id(by));
            let owner_pcs = |chain: &Chain| {
                let team = chain.team();
                team.pcs()
                    .keys()
                    .filter(|key| team.role_of(key) == Some(Role::Owner))
                    .copied()
                    .collect::<Vec<_>>()
            };
            match does(&mut chain, by, action.clone()) {
                Ok(_) => {
                    taken += 1;
                    assert!(matches!(role, Some(Role::Owner | Role::Second)));
                    assert!(before.team().out().is_subset(chain.team().out()));
                    if action == Action::TakesOver {
                        takeovers += 1;
                        assert_eq!(role, Some(Role::Second));
                    } else if role == Some(Role::Second) {
                        assert_eq!(owner_pcs(&before), owner_pcs(&chain));
                    }
                }
                Err(_) => {
                    refused += 1;
                    assert_eq!(before.changes(), chain.changes());
                    assert_eq!(before.team(), chain.team());
                }
            }
            has_its_shape(&chain);
        }
        let read = Chain::read(chain.changes(), Some(chain.network())).unwrap();
        assert_eq!(read.team(), chain.team());
        for count in 1..chain.changes().len() {
            let older = &chain.changes()[..count];
            assert_eq!(chain.clone().join(older), Err(Refusal::Older));
        }
    }
    assert!(
        taken > 500 && refused > 500 && takeovers > 5,
        "{taken} {refused} {takeovers}"
    );
}

#[test]
fn one_wrong_byte_anywhere_is_refused() {
    let mut random = Random(2);
    let chain = team();
    for round in 0..3000 {
        let mut changes = chain.changes().to_vec();
        let at = random.below(changes.len());
        let change = &mut changes[at];
        let bit = 1u8 << random.below(8);
        match round % 6 {
            0 => change.number ^= 1 << random.below(64),
            1 => change.before.0[random.below(32)] ^= bit,
            2 => change.by.0[random.below(32)] ^= bit,
            3 => change.time ^= 1 << random.below(64),
            4 => change.sign.0[random.below(64)] ^= bit,
            _ => match &mut change.action {
                Action::Add { key, .. } => key.0[random.below(32)] ^= bit,
                Action::Second { person } | Action::Make { person, .. } => person.push('x'),
                other => panic!("{other:?}"),
            },
        }
        assert!(Chain::read(&changes, None).is_err(), "{:?}", changes[at]);
    }
}

#[test]
fn random_bytes_do_not_panic() {
    let mut random = Random(3);
    let lines: Vec<Vec<u8>> = team()
        .changes()
        .iter()
        .map(|change| serde_json::to_vec(change).unwrap())
        .collect();
    let mut read = 0;
    for round in 0..40_000 {
        let bytes: Vec<u8> = if round % 4 == 0 {
            (0..random.below(300))
                .map(|_| random.next() as u8)
                .collect()
        } else {
            let mut line = random.pick(&lines).clone();
            for _ in 0..=random.below(3) {
                if line.is_empty() {
                    break;
                }
                let at = random.below(line.len());
                match random.below(4) {
                    0 => line[at] = random.next() as u8,
                    1 => line[at] = *random.pick(b"0123456789abcdef\"\\{}[],:-"),
                    2 => drop(line.remove(at)),
                    _ => line.truncate(at + 1),
                }
            }
            line
        };
        if let Ok(change) = serde_json::from_slice::<Change>(&bytes) {
            read += 1;
            let _ = Chain::read(std::slice::from_ref(&change), None);
            let _ = team().join(&[change]);
        }
    }
    assert!(read > 100, "{read}");
    // Keys and signatures of random bytes in changes that are right in all else.
    for _ in 0..2000 {
        let mut change = team().changes()[random.below(6)].clone();
        change.by = Hex(std::array::from_fn(|_| random.next() as u8));
        change.sign = Hex(std::array::from_fn(|_| random.next() as u8));
        assert!(Chain::read(&[change], None).is_err());
    }
}
