// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! Photos core without Qt: folder listing, EXIF, month groups, thumbnails, edits

mod animation;
mod exif_data;
mod previews;
mod memory;
mod folder;
mod files;
mod edits;

use animation::{open_animation, Animation};
use exif_data::{exif_for_save, details, insert_exif};
use previews::{preview_location, failure_location, uri};
use memory::{new_memory, plan, Memory};
use folder::{subfolders, lines, serad_podle_data, listing};
use files::{load_bitmap, more_pages, encode};
use edits::{new_edits, use_it, dimensions_after, Edits};

#[cxx::bridge(namespace = "core")]
mod most {
    #[derive(Debug, Clone, Default, PartialEq)]
    struct Photo {
        path: String,
        label: String,
        changed: i64,
        extent: u64,
        /// Local capture time as YYYYMMDDhhmmss, file mtime without EXIF
        taken_at: i64,
    }
    /// Grid row; count 0 = month heading, else photos od..od+count
    #[derive(Debug, Clone, PartialEq)]
    struct Line {
        year: i32,
        month: i32,
        od: usize,
        count: usize,
    }
    /// Photo info; empty text or zero = missing
    #[derive(Debug, Clone, Default, PartialEq)]
    struct Details {
        taken_at: i64,
        camera: String,
        lens: String,
        exposure: f64,
        aperture: f64,
        iso: u32,
        focal_distance: f64,
        has_location: bool,
        breadth: f64,
        len: f64,
    }
    /// All edits combined: crop in the original, mirror, clockwise quarter turns, light
    #[derive(Debug, Clone, Copy, PartialEq)]
    struct Status {
        breadth: u32,
        tallness: u32,
        x: u32,
        y: u32,
        w: u32,
        h: u32,
        mirrored: bool,
        quarter_turns: u8,
        brightness: i32,
        contrast: i32,
    }
    struct Size {
        w: u32,
        h: u32,
    }
    /// RGBA by rows without padding, already rotated per EXIF
    struct Bitmap {
        breadth: u32,
        tallness: u32,
        data: Vec<u8>,
        icc: Vec<u8>,
    }

    extern "Rust" {
        fn listing(folder: &str, with_date: bool) -> Result<Vec<Photo>>;
        fn subfolders(folder: &str) -> Vec<String>;
        fn serad_podle_data(photos: &mut Vec<Photo>);
        fn lines(photos: &Vec<Photo>, column_count: usize) -> Vec<Line>;

        fn details(path: &str) -> Details;
        fn exif_for_save(path: &str, breadth: u32, tallness: u32) -> Vec<u8>;
        fn insert_exif(suffix: &str, picture: &[u8], exif: &[u8]) -> Vec<u8>;

        fn uri(path: &str) -> String;
        fn preview_location(cache: &str, path: &str, side: u32) -> String;
        fn failure_location(cache: &str, path: &str) -> String;

        type Memory;
        fn new_memory(ceiling: u64) -> Box<Memory>;
        fn used(self: &mut Memory, key: &str);
        fn insert(self: &mut Memory, key: &str, byte_count: u64) -> Vec<String>;
        fn evict(self: &mut Memory, key: &str);
        fn total(self: &Memory) -> u64;
        fn plan(kde: usize, count: usize, back: bool) -> Vec<usize>;

        type Edits;
        fn new_edits(breadth: u32, tallness: u32) -> Box<Edits>;
        fn turn(self: &mut Edits, quarter_turns: i32);
        fn flip(self: &mut Edits, vertical: bool);
        fn crop_to(self: &mut Edits, x: u32, y: u32, w: u32, h: u32);
        fn light(self: &mut Edits, brightness: i32, contrast: i32, chain: bool);
        fn back(self: &mut Edits);
        fn again(self: &mut Edits);
        fn can_undo(self: &Edits) -> bool;
        fn can_redo(self: &Edits) -> bool;
        fn changed(self: &Edits) -> bool;
        fn status(self: &Edits) -> Status;
        fn dimensions_after(status: &Status, breadth: u32, tallness: u32) -> Size;
        fn use_it(status: &Status, sourceRef: &[u8], breadth: u32, tallness: u32, step: usize, goal: &mut [u8], target_step: usize) -> bool;

        fn load_bitmap(path: &str) -> Result<Bitmap>;
        fn more_pages(path: &str) -> bool;
        fn encode(suffix: &str, data: &[u8], breadth: u32, tallness: u32, exif: &[u8], icc: &[u8]) -> Result<Vec<u8>>;

        type Animation;
        fn open_animation(path: &str) -> Result<Box<Animation>>;
        fn following(self: &mut Animation) -> Result<bool>;
        fn delay(self: &Animation) -> u32;
        fn breadth(self: &Animation) -> u32;
        fn tallness(self: &Animation) -> u32;
        fn data(self: &Animation) -> &[u8];
    }
}

#[cfg(test)]
pub(crate) mod trial {
    use std::path::{Path, PathBuf};
    use std::sync::atomic::{AtomicU32, Ordering};
    pub struct Folder(pub PathBuf);
    impl Folder {
        pub fn fresh_one() -> Self {
            static N: AtomicU32 = AtomicU32::new(0);
            let c = std::env::temp_dir().join(format!("photos-trial-{}-{}", std::process::id(), N.fetch_add(1, Ordering::Relaxed)));
            std::fs::create_dir_all(&c).unwrap();
            Folder(c)
        }
        pub fn file(&self, name: &str, data: &[u8]) -> String {
            let c = self.0.join(name);
            std::fs::write(&c, data).unwrap();
            c.to_str().unwrap().to_owned()
        }
        pub fn path(&self) -> &str {
            Path::to_str(&self.0).unwrap()
        }
    }
    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }
}
