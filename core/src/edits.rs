// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! Edit history applied to a bitmap; steps fold into one state, computed once from original
use crate::most::{Size, Status};

#[derive(Debug, Clone, Copy, PartialEq)]
enum Step {
    Turn(u8),
    Flip(bool),
    Crop(u32, u32, u32, u32),
    Light(i32, i32),
}

pub struct Edits {
    breadth: u32,
    tallness: u32,
    steps: Vec<Step>,
    kde: usize,
}

pub fn new_edits(breadth: u32, tallness: u32) -> Box<Edits> {
    Box::new(Edits { breadth, tallness, steps: Vec::new(), kde: 0 })
}

impl Edits {
    fn add(&mut self, k: Step) {
        self.steps.truncate(self.kde);
        self.steps.push(k);
        self.kde += 1;
    }
    pub fn turn(&mut self, quarter_turns: i32) {
        let c = quarter_turns.rem_euclid(4) as u8;
        if c != 0 {
            self.add(Step::Turn(c));
        }
    }
    pub fn flip(&mut self, vertical: bool) {
        self.add(Step::Flip(vertical));
    }
    pub fn crop_to(&mut self, x: u32, y: u32, w: u32, h: u32) {
        let r = result(&self.status());
        let (x, y) = (x.min(r.w.saturating_sub(1)), y.min(r.h.saturating_sub(1)));
        let (w, h) = (w.clamp(1, (r.w - x).max(1)), h.clamp(1, (r.h - y).max(1)));
        if (x, y, w, h) != (0, 0, r.w, r.h) {
            self.add(Step::Crop(x, y, w, h));
        }
    }
    /// chain: dragging a slider is one step
    pub fn light(&mut self, brightness: i32, contrast: i32, chain: bool) {
        let k = Step::Light(brightness.clamp(-100, 100), contrast.clamp(-100, 100));
        if chain && self.kde == self.steps.len() && matches!(self.steps.last(), Some(Step::Light(..))) {
            *self.steps.last_mut().unwrap() = k;
        } else {
            self.add(k);
        }
    }
    pub fn back(&mut self) {
        self.kde = self.kde.saturating_sub(1);
    }
    pub fn again(&mut self) {
        self.kde = (self.kde + 1).min(self.steps.len());
    }
    pub fn can_undo(&self) -> bool {
        self.kde > 0
    }
    pub fn can_redo(&self) -> bool {
        self.kde < self.steps.len()
    }
    pub fn changed(&self) -> bool {
        self.status() != untouched(self.breadth, self.tallness)
    }
    pub fn status(&self) -> Status {
        let mut s = untouched(self.breadth, self.tallness);
        for k in &self.steps[..self.kde] {
            match *k {
                Step::Turn(c) => s.quarter_turns = (s.quarter_turns + c) % 4,
                // Mirror comes before rotation, so rotation changes its direction
                Step::Flip(vertical) => {
                    s.quarter_turns = (4 - s.quarter_turns + if vertical { 2 } else { 0 }) % 4;
                    s.mirrored = !s.mirrored;
                }
                Step::Crop(x, y, w, h) => {
                    let (a, b) = (to_source(&s, x, y), to_source(&s, x + w - 1, y + h - 1));
                    (s.x, s.y) = (a.0.min(b.0), a.1.min(b.1));
                    (s.w, s.h) = (a.0.abs_diff(b.0) + 1, a.1.abs_diff(b.1) + 1);
                }
                Step::Light(j, k) => (s.brightness, s.contrast) = (j, k),
            }
        }
        s
    }
}

fn untouched(breadth: u32, tallness: u32) -> Status {
    Status { breadth, tallness, x: 0, y: 0, w: breadth, h: tallness, mirrored: false, quarter_turns: 0, brightness: 0, contrast: 0 }
}
fn result(s: &Status) -> Size {
    if s.quarter_turns % 2 == 1 { Size { w: s.h, h: s.w } } else { Size { w: s.w, h: s.h } }
}
fn to_source(s: &Status, x: u32, y: u32) -> (u32, u32) {
    let (sx, sy) = match s.quarter_turns {
        0 => (x, y),
        1 => (y, s.h - 1 - x),
        2 => (s.w - 1 - x, s.h - 1 - y),
        _ => (s.w - 1 - y, x),
    };
    (s.x + if s.mirrored { s.w - 1 - sx } else { sx }, s.y + sy)
}
fn for_dimensions(s: &Status, breadth: u32, tallness: u32) -> Status {
    if (breadth, tallness) == (s.breadth, s.tallness) || s.breadth == 0 || s.tallness == 0 {
        return *s;
    }
    let axis = |od: u32, how_many: u32, entire: u32, fresh: u32| {
        let k = fresh as f64 / entire as f64;
        let a = ((od as f64 * k).round() as u32).min(fresh.saturating_sub(1));
        let b = (((od + how_many) as f64 * k).round() as u32).clamp(a + 1, fresh.max(a + 1));
        (a, b - a)
    };
    let ((x, w), (y, h)) = (axis(s.x, s.w, s.breadth, breadth), axis(s.y, s.h, s.tallness, tallness));
    Status { breadth, tallness, x, y, w, h, ..*s }
}
pub fn dimensions_after(status: &Status, breadth: u32, tallness: u32) -> Size {
    result(&for_dimensions(status, breadth, tallness))
}

/// Brightness moves midtones and keeps black and white; contrast is the slope around the middle
fn conversion(brightness: i32, contrast: i32) -> [u8; 256] {
    let (g, k) = (2f64.powf(-brightness as f64 / 100.0), 2f64.powf(contrast as f64 / 100.0));
    std::array::from_fn(|i| ((((i as f64 / 255.0).powf(g) - 0.5) * k + 0.5) * 255.0).round().clamp(0.0, 255.0) as u8)
}

/// 4 bytes per pixel, alpha kept; dst must have the size from `dimensions_after`
pub fn use_it(status: &Status, sourceRef: &[u8], breadth: u32, tallness: u32, step: usize, goal: &mut [u8], target_step: usize) -> bool {
    let s = for_dimensions(status, breadth, tallness);
    let r = result(&s);
    let line = r.w as usize * 4;
    if r.w == 0 || r.h == 0 || step < breadth as usize * 4 || target_step < line || sourceRef.len() < step * tallness as usize || goal.len() < target_step * r.h as usize {
        return false;
    }
    let tab = (s.brightness != 0 || s.contrast != 0).then(|| conversion(s.brightness, s.contrast));
    let spot = |x, y| {
        let (a, b) = to_source(&s, x, y);
        (b as usize * step + a as usize * 4) as isize
    };
    let po = if r.w > 1 { spot(1, 0) - spot(0, 0) } else { 0 };
    let thread_count = if r.w as u64 * (r.h as u64) < 200_000 { 1 } else { std::thread::available_parallelism().map_or(2, |n| n.get()).clamp(1, 8) };
    let band = (r.h as usize).div_ceil(thread_count);
    std::thread::scope(|v| {
        for (n, cast) in goal[..target_step * r.h as usize].chunks_mut(target_step * band).enumerate() {
            let (tab, spot) = (&tab, &spot);
            v.spawn(move || {
                for (i, r) in cast.chunks_mut(target_step).enumerate() {
                    let (r, beginning) = (&mut r[..line], spot(0, (n * band + i) as u32));
                    if po == 4 {
                        r.copy_from_slice(&sourceRef[beginning as usize..][..line]);
                    } else {
                        let mut z = beginning;
                        for p in r.chunks_exact_mut(4) {
                            p.copy_from_slice(&sourceRef[z as usize..][..4]);
                            z += po;
                        }
                    }
                    if let Some(t) = tab {
                        for p in r.chunks_exact_mut(4) {
                            for b in &mut p[..3] {
                                *b = t[*b as usize];
                            }
                        }
                    }
                }
            });
        }
    });
    true
}

#[cfg(test)]
mod tests {
    use super::*;
    /// Test image: each pixel has its number in the first byte
    fn proved(u: &Edits, w: u32, h: u32) -> (u32, u32, Vec<u8>) {
        let z: Vec<u8> = (0..w * h).flat_map(|i| [i as u8, 0, 0, 200]).collect();
        let s = u.status();
        let r = dimensions_after(&s, w, h);
        let mut c = vec![0; (r.w * r.h * 4) as usize];
        assert!(use_it(&s, &z, w, h, w as usize * 4, &mut c, r.w as usize * 4));
        assert!(c.chunks(4).all(|p| p[3] == 200));
        (r.w, r.h, c.chunks(4).map(|p| p[0]).collect())
    }
    #[test]
    fn turning_and_flipping() {
        // Pixels 0 1 2 / 3 4 5
        let mut u = new_edits(3, 2);
        u.turn(1);
        assert_eq!(proved(&u, 3, 2), (2, 3, vec![3, 0, 4, 1, 5, 2]));
        u.flip(false);
        assert_eq!(proved(&u, 3, 2), (2, 3, vec![0, 3, 1, 4, 2, 5]));
        u.flip(true);
        assert_eq!(proved(&u, 3, 2), (2, 3, vec![2, 5, 1, 4, 0, 3]));
        u.turn(-1);
        assert_eq!(proved(&u, 3, 2), (3, 2, vec![5, 4, 3, 2, 1, 0]));
        let mut u = new_edits(3, 2);
        u.turn(-1);
        assert_eq!(proved(&u, 3, 2), (2, 3, vec![2, 5, 1, 4, 0, 3]));
        u.turn(3);
        assert_eq!(proved(&u, 3, 2), (3, 2, vec![5, 4, 3, 2, 1, 0]));
    }
    #[test]
    fn crop_after_turn() {
        let mut u = new_edits(4, 3);
        u.turn(1);
        u.flip(false);
        let (w, _, entire) = proved(&u, 4, 3);
        u.crop_to(1, 1, 2, 3);
        let expected_pixels: Vec<u8> = (1..4).flat_map(|y| (1..3).map(move |x| (x, y))).map(|(x, y)| entire[(y * w + x) as usize]).collect();
        assert_eq!(proved(&u, 4, 3), (2, 3, expected_pixels.clone()));
        u.crop_to(1, 0, 1, 2);
        assert_eq!(proved(&u, 4, 3), (1, 2, vec![expected_pixels[1], expected_pixels[3]]));
    }
    #[test]
    fn outside_crop_is_clamped() {
        let mut u = new_edits(10, 10);
        u.crop_to(0, 0, 10, 10);
        assert!(!u.can_undo());
        u.crop_to(8, 8, 50, 50);
        assert_eq!(proved(&u, 10, 10).2, [88, 89, 98, 99]);
        u.crop_to(100, 100, 0, 0);
        assert_eq!(proved(&u, 10, 10).2, [99]);
    }
    #[test]
    fn history() {
        let mut u = new_edits(4, 4);
        assert!(!u.changed() && !u.can_undo() && !u.can_redo());
        for _ in 0..4 {
            u.turn(1);
        }
        assert!(!u.changed() && u.can_undo());
        u.light(10, 0, true);
        u.light(20, 0, true);
        u.light(20, 30, false);
        assert_eq!((u.status().brightness, u.status().contrast), (20, 30));
        u.back();
        assert_eq!((u.status().brightness, u.status().contrast), (20, 0));
        // No merging after undo, or a step no longer in effect would be overwritten
        u.light(40, 0, true);
        assert!(!u.can_redo());
        u.back();
        assert_eq!(u.status().brightness, 20);
        u.back();
        assert_eq!(u.status().brightness, 0);
        u.again();
        assert_eq!(u.status().brightness, 20);
        for _ in 0..20 {
            u.back();
        }
        assert!(!u.changed() && u.can_redo());
    }
    #[test]
    fn light_keeps_extremes() {
        assert!(conversion(0, 0).iter().enumerate().all(|(i, v)| i == *v as usize));
        let s = conversion(60, 0);
        assert_eq!((s[0], s[255]), (0, 255));
        assert!(s[128] > 150 && conversion(-60, 0)[128] < 100);
        let k = conversion(0, 100);
        assert_eq!((k[0], k[255]), (0, 255));
        assert!(k[100] < 100 && k[160] > 160 && conversion(0, -100)[0] > 50);
    }
    #[test]
    fn thumbnail_has_same_cutout() {
        let mut u = new_edits(12000, 9000);
        u.crop_to(6000, 0, 6000, 9000);
        u.turn(1);
        let r = dimensions_after(&u.status(), 1200, 900);
        assert_eq!((r.w, r.h), (900, 600));
        // A narrow crop must not vanish on the downscaled copy
        let mut u = new_edits(12000, 9000);
        u.crop_to(11999, 8999, 1, 1);
        let r = dimensions_after(&u.status(), 100, 75);
        assert_eq!((r.w, r.h), (1, 1));
    }
    #[test]
    fn rejects_bad_dimensions() {
        let s = new_edits(4, 4).status();
        assert!(!use_it(&s, &[0; 10], 4, 4, 16, &mut [0; 64], 16));
        assert!(!use_it(&s, &[0; 64], 4, 4, 16, &mut [0; 10], 16));
    }
    #[test]
    fn big_picture_in_threads() {
        let (w, h) = (900u32, 700u32);
        let z: Vec<u8> = (0..w * h).flat_map(|i| i.to_le_bytes()).collect();
        let mut u = new_edits(w, h);
        u.turn(1);
        let mut c = vec![0; z.len()];
        assert!(use_it(&u.status(), &z, w, h, w as usize * 4, &mut c, h as usize * 4));
        let pt = |x: u32, y: u32| u32::from_le_bytes(c[((y * h + x) * 4) as usize..][..4].try_into().unwrap());
        assert_eq!((pt(0, 0), pt(h - 1, 0), pt(0, w - 1)), ((h - 1) * w, 0, w * h - 1));
    }
}
