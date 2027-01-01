use std::collections::{HashMap, VecDeque};
use std::net::{IpAddr, Ipv6Addr};
use std::time::{Duration, Instant};

/// The addresses that are remembered. When there are more, all are forgotten: who has so many can
/// go around a limit for an address anyway, and nobody else is shut out by them.
const ADDRESSES: usize = 10_000;

/// One house: an address of IPv4, or the first half of one of IPv6, because a house gets all of
/// the second half.
#[derive(Clone, Copy, PartialEq, Eq, Hash)]
pub struct House(IpAddr);

impl House {
    pub fn of(address: IpAddr) -> House {
        House(match address.to_canonical() {
            IpAddr::V6(address) => {
                let half = u128::from(address) >> 64 << 64;
                IpAddr::V6(Ipv6Addr::from(half))
            }
            address => address,
        })
    }
}

/// How often something may be done from one house. Only in memory, so no address is in a file.
pub struct Often {
    most: usize,
    time: Duration,
    seen: HashMap<House, VecDeque<Instant>>,
}

impl Often {
    pub fn new(most: usize, time: Duration) -> Often {
        Often {
            most,
            time,
            seen: HashMap::new(),
        }
    }

    /// The seconds to wait when it was done too often.
    pub fn wait(&mut self, house: House, now: Instant) -> Option<u64> {
        let times = self.seen.get_mut(&house)?;
        while times
            .front()
            .is_some_and(|time| now.duration_since(*time) >= self.time)
        {
            times.pop_front();
        }
        if times.len() < self.most {
            return None;
        }
        let first = times.front()?;
        Some((self.time - now.duration_since(*first)).as_secs() + 1)
    }

    pub fn add(&mut self, house: House, now: Instant) {
        if self.seen.len() >= ADDRESSES && !self.seen.contains_key(&house) {
            self.seen.clear();
        }
        self.seen.entry(house).or_default().push_back(now);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn house(address: &str) -> House {
        House::of(address.parse().unwrap())
    }

    #[test]
    fn five_in_an_hour() {
        let hour = Duration::from_secs(3600);
        let mut knocks = Often::new(5, hour);
        let start = Instant::now();
        let bia = house("203.0.113.5");
        for minute in 0..5 {
            let now = start + Duration::from_secs(60 * minute);
            assert_eq!(knocks.wait(bia, now), None);
            knocks.add(bia, now);
        }
        let now = start + Duration::from_secs(300);
        assert_eq!(knocks.wait(bia, now), Some(3301));
        assert_eq!(knocks.wait(house("203.0.113.6"), now), None);
        // The first of the five is an hour old, the second is not.
        let now = start + hour;
        assert_eq!(knocks.wait(bia, now), None);
        knocks.add(bia, now);
        assert_eq!(knocks.wait(bia, now), Some(61));
    }

    #[test]
    fn the_half_of_an_address_is_a_house() {
        assert!(house("2001:db8:1:2::1") == house("2001:db8:1:2:ffff:ffff:ffff:ffff"));
        assert!(house("2001:db8:1:2::1") != house("2001:db8:1:3::1"));
        assert!(house("::ffff:203.0.113.5") == house("203.0.113.5"));
        assert!(house("::ffff:203.0.113.5") != house("::ffff:203.0.113.6"));
    }

    #[test]
    fn many_addresses_do_not_fill_the_memory() {
        let mut often = Often::new(1, Duration::from_secs(60));
        let now = Instant::now();
        for number in 0..25_000_u32 {
            often.add(House::of(IpAddr::V4(number.into())), now);
            assert!(often.seen.len() <= ADDRESSES);
        }
    }
}
