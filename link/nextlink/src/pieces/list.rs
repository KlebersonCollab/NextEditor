//! What a file is made of: the hashes of its pieces, and its id, which is the hash of these.

use std::collections::{HashMap, VecDeque};
use std::sync::Arc;

use chain::{Hash, Hex};

pub const PIECE: usize = 1 << 20;

/// The most pieces of a file, which is then 1 TB. Its list has 32 MB.
pub const MOST_PIECES: u64 = 1 << 20;

/// The most pieces of all lists that are remembered.
const REMEMBERED: usize = 1 << 20;

/// How many pieces a file of this size has, when it is not too large.
pub fn count_of(size: u64) -> Option<u32> {
    let count = size.div_ceil(PIECE as u64);
    (count <= MOST_PIECES).then_some(count as u32)
}

/// `piece` is one that the file has.
pub fn length_of(size: u64, piece: u32) -> usize {
    size.saturating_sub(begin_of(piece)).min(PIECE as u64) as usize
}

pub fn begin_of(piece: u32) -> u64 {
    u64::from(piece) * PIECE as u64
}

pub struct List {
    pub size: u64,
    pub hashes: Vec<[u8; 32]>,
}

impl List {
    pub fn id(&self) -> Hash {
        let mut hasher = blake3::Hasher::new();
        hasher.update(&self.size.to_le_bytes());
        hasher.update(self.hashes.as_flattened());
        Hex(*hasher.finalize().as_bytes())
    }

    pub fn is_right(&self, piece: u32, bytes: &[u8]) -> bool {
        self.hashes
            .get(piece as usize)
            .is_some_and(|hash| blake3::hash(bytes).as_bytes() == hash)
    }
}

/// The lists that were read lately, so that a file which was hashed is not read again when it is
/// offered. The oldest ones go first.
#[derive(Default)]
pub struct Lists {
    known: HashMap<Hash, Arc<List>>,
    order: VecDeque<Hash>,
    pieces: usize,
}

impl Lists {
    pub fn get(&self, id: &Hash) -> Option<Arc<List>> {
        self.known.get(id).cloned()
    }

    pub fn put(&mut self, id: Hash, list: Arc<List>) {
        let weight = |list: &List| list.hashes.len() + 4;
        self.pieces += weight(&list);
        if let Some(old) = self.known.insert(id, list) {
            self.pieces -= weight(&old);
        } else {
            self.order.push_back(id);
        }
        while self.pieces > REMEMBERED && self.order.len() > 1 {
            if let Some(old) = self.order.pop_front().and_then(|id| self.known.remove(&id)) {
                self.pieces -= weight(&old);
            }
        }
    }
}

/// Which pieces are there.
#[derive(Clone)]
pub struct Bits {
    words: Vec<u64>,
    count: u32,
    set: u32,
}

impl Bits {
    pub fn none(count: u32) -> Bits {
        Bits {
            words: vec![0; count.div_ceil(64) as usize],
            count,
            set: 0,
        }
    }

    pub fn all(count: u32) -> Bits {
        let mut bits = Bits::none(count);
        for piece in 0..count {
            bits.set(piece);
        }
        bits
    }

    /// Bits after the last piece are not looked at.
    pub fn read(count: u32, bytes: &[u8]) -> Bits {
        let mut bits = Bits::none(count);
        for (at, byte) in bytes.iter().enumerate() {
            for bit in (0..8).filter(|bit| byte & (1 << bit) != 0) {
                if let Ok(piece) = u32::try_from(at * 8 + bit) {
                    bits.set(piece);
                }
            }
        }
        bits
    }

    pub fn bytes(&self) -> Vec<u8> {
        let mut bytes: Vec<u8> = self
            .words
            .iter()
            .flat_map(|word| word.to_le_bytes())
            .collect();
        bytes.truncate(bytes_of(self.count));
        bytes
    }

    pub fn has(&self, piece: u32) -> bool {
        self.words
            .get(piece as usize / 64)
            .is_some_and(|word| word & (1 << (piece % 64)) != 0)
    }

    /// False when it was there, or when there is no such piece.
    pub fn set(&mut self, piece: u32) -> bool {
        if piece >= self.count || self.has(piece) {
            return false;
        }
        self.words[piece as usize / 64] |= 1 << (piece % 64);
        self.set += 1;
        true
    }

    pub fn len(&self) -> u32 {
        self.set
    }

    pub fn count(&self) -> u32 {
        self.count
    }

    pub fn is_whole(&self) -> bool {
        self.set == self.count
    }

    /// The pieces that are here and not in `other`, which has the same count.
    pub fn more_than(&self, other: &Bits) -> Vec<u32> {
        let mut more = Vec::new();
        for (at, (word, old)) in self.words.iter().zip(&other.words).enumerate() {
            let mut new = word & !old;
            while new != 0 {
                more.push(at as u32 * 64 + new.trailing_zeros());
                new &= new - 1;
            }
        }
        more
    }
}

/// How many bytes the bits of so many pieces have between two PCs.
pub fn bytes_of(count: u32) -> usize {
    count.div_ceil(8) as usize
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sizes_and_counts() {
        const MB: u64 = PIECE as u64;
        for (size, count, last) in [
            (1, 1, 1),
            (MB - 1, 1, PIECE - 1),
            (MB, 1, PIECE),
            (MB + 1, 2, 1),
        ] {
            assert_eq!(count_of(size), Some(count), "{size}");
            assert_eq!(length_of(size, count - 1), last, "{size}");
        }
        assert_eq!(count_of(0), Some(0));
        assert_eq!(count_of(MOST_PIECES * MB), Some(1 << 20));
        assert_eq!(count_of(MOST_PIECES * MB + 1), None);
        assert_eq!(count_of(u64::MAX), None);
        assert_eq!(length_of(5, u32::MAX), 0);
    }

    /// Another build has to come to the same id for ever.
    #[test]
    fn the_id_is_of_the_size_and_the_hashes() {
        let hash = *blake3::hash(b"abc").as_bytes();
        let list = List {
            size: 3,
            hashes: vec![hash],
        };
        let mut all = 3u64.to_le_bytes().to_vec();
        all.extend(hash);
        assert_eq!(list.id().0, *blake3::hash(&all).as_bytes());
        assert_eq!(
            list.id().to_string(),
            "0fa2a4fe85bef99a627bc106d796c90000f590e6f6b44580e9923fa51776c344"
        );
        let other = List {
            size: 4,
            hashes: vec![hash],
        };
        assert_ne!(other.id(), list.id());
        assert!(list.is_right(0, b"abc"));
        assert!(!list.is_right(0, b"abx"));
        assert!(!list.is_right(1, b"abc"));
    }

    #[test]
    fn bits_go_out_and_come_back() {
        for count in [0, 1, 7, 8, 63, 64, 65, 200] {
            let mut bits = Bits::none(count);
            for piece in (0..count).step_by(3) {
                assert!(bits.set(piece));
                assert!(!bits.set(piece));
            }
            assert!(!bits.set(count));
            assert_eq!(bits.bytes().len(), bytes_of(count));
            let back = Bits::read(count, &bits.bytes());
            assert_eq!(back.len(), bits.len());
            assert!(back.more_than(&bits).is_empty());
            let want: Vec<u32> = (0..count).step_by(3).collect();
            assert_eq!(back.more_than(&Bits::none(count)), want);
            assert!(Bits::all(count).is_whole());
            // Too many bits and too many bytes from another PC.
            assert!(Bits::read(count, &[255; 100]).len() <= count);
        }
        assert!(!Bits::none(3).has(u32::MAX));
    }

    #[test]
    fn old_lists_are_forgotten() {
        let mut lists = Lists::default();
        let ids: Vec<Hash> = (0..5).map(|n| Hex([n; 32])).collect();
        for id in &ids {
            let hashes = vec![[0; 32]; REMEMBERED / 3];
            lists.put(*id, Arc::new(List { size: 0, hashes }));
        }
        let kept: Vec<bool> = ids.iter().map(|id| lists.get(id).is_some()).collect();
        assert_eq!(kept, [false, false, false, true, true]);
    }
}
