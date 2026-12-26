// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! LRU memory budget for images; the caller holds the images, this only keeps account

pub struct Memory {
    ceiling: u64,
    total: u64,
    queue: Vec<(String, u64)>,
}

pub fn new_memory(ceiling: u64) -> Box<Memory> {
    Box::new(Memory { ceiling, total: 0, queue: Vec::new() })
}

impl Memory {
    pub fn used(&mut self, key: &str) {
        if let Some(i) = self.queue.iter().position(|x| x.0 == key) {
            let x = self.queue.remove(i);
            self.queue.push(x);
        }
    }
    /// Returns keys to drop, never the one just inserted even if over the limit
    pub fn insert(&mut self, key: &str, byte_count: u64) -> Vec<String> {
        self.evict(key);
        self.queue.push((key.to_owned(), byte_count));
        self.total += byte_count;
        let mut gone = Vec::new();
        while self.total > self.ceiling && self.queue.len() > 1 {
            let (k, b) = self.queue.remove(0);
            self.total -= b;
            gone.push(k);
        }
        gone
    }
    pub fn evict(&mut self, key: &str) {
        if let Some(i) = self.queue.iter().position(|x| x.0 == key) {
            self.total -= self.queue.remove(i).1;
        }
    }
    pub fn total(&self) -> u64 {
        self.total
    }
}

/// What to preload, by priority: current, next in direction, previous, one further
pub fn plan(kde: usize, count: usize, back: bool) -> Vec<usize> {
    let s = if back { -1 } else { 1 };
    [0, s, -s, 2 * s].iter().filter_map(|d| usize::try_from(kde as i64 + d).ok()).filter(|i| *i < count).collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn oldest_goes_first() {
        let mut p = new_memory(100);
        assert!(p.insert("a", 40).is_empty());
        assert!(p.insert("b", 40).is_empty());
        p.used("a");
        assert_eq!(p.insert("c", 40), ["b"]);
        assert_eq!(p.insert("obr", 500), ["a", "c"]);
        assert_eq!(p.total(), 500);
        assert_eq!(p.insert("d", 1), ["obr"]);
        assert!(p.insert("d", 2).is_empty());
        assert_eq!(p.total(), 2);
        p.evict("d");
        p.evict("missing");
        assert_eq!(p.total(), 0);
    }
    #[test]
    fn neighbor_plan() {
        assert_eq!(plan(5, 10, false), [5, 6, 4, 7]);
        assert_eq!(plan(5, 10, true), [5, 4, 6, 3]);
        assert_eq!(plan(0, 1, false), [0]);
        assert_eq!(plan(9, 10, false), [9, 8]);
        assert!(plan(0, 0, false).is_empty());
    }
}
