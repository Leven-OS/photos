// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! Images in a folder, natural sorting and month groups
use crate::exif_data;
use crate::most::{Photo, Line};
use std::cmp::Ordering;
use std::os::unix::fs::MetadataExt;
use std::path::Path;
use unicode_normalization::{char::is_combining_mark, UnicodeNormalization};

const SUFFIXES: &[&str] = &["jpg", "jpeg", "jpe", "jfif", "png", "gif", "webp", "bmp", "svg", "svgz", "tif", "tiff", "ico", "avif", "heic", "heif", "jxl", "pbm", "pgm", "ppm"];

pub fn is_picture(name: &str) -> bool {
    !name.starts_with('.') && Path::new(name).extension().and_then(|p| p.to_str()).is_some_and(|p| SUFFIXES.contains(&p.to_ascii_lowercase().as_str()))
}

#[derive(PartialEq, Eq, PartialOrd, Ord)]
enum Piece {
    /// Without leading zeros: longer number is larger, then by digits
    Number(usize, String),
    Text(String),
}
type Key = (Vec<Piece>, String);

/// 2 sorts before 10; case and diacritics only break ties
fn key(name: &str) -> Key {
    let base: Vec<char> = name.nfd().filter(|z| !is_combining_mark(*z)).flat_map(char::to_lowercase).collect();
    let mut v = Vec::new();
    for piece in base.chunk_by(|a, b| a.is_ascii_digit() == b.is_ascii_digit()) {
        let s: String = piece.iter().collect();
        v.push(if piece[0].is_ascii_digit() {
            let s = s.trim_start_matches('0').to_owned();
            Piece::Number(s.len(), s)
        } else {
            Piece::Text(s)
        });
    }
    (v, name.to_owned())
}

fn local_time(seconds: i64) -> i64 {
    // SAFETY: localtime_r only writes into our struct
    let t = unsafe {
        let mut t: libc::tm = std::mem::zeroed();
        libc::localtime_r(&seconds, &mut t);
        t
    };
    [t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec].iter().fold(t.tm_year as i64 + 1900, |c, x| c * 100 + *x as i64)
}

/// Images in a folder by name; with date also reads EXIF, slow for big folders
pub fn listing(folder: &str, with_date: bool) -> std::io::Result<Vec<Photo>> {
    let mut v: Vec<(Key, Photo)> = Vec::new();
    for z in std::fs::read_dir(folder)?.flatten() {
        let (Ok(label), c) = (z.file_name().into_string(), z.path()) else { continue };
        if !is_picture(&label) {
            continue;
        }
        // metadata() follows links: a link to an image counts as an image
        let Ok(m) = std::fs::metadata(&c) else { continue };
        let Some(path) = c.to_str().filter(|_| m.is_file()) else { continue };
        v.push((key(&label), Photo { path: path.to_owned(), label, changed: m.mtime(), extent: m.size(), taken_at: local_time(m.mtime()) }));
    }
    v.sort_by(|a, b| a.0.cmp(&b.0));
    let mut v: Vec<Photo> = v.into_iter().map(|x| x.1).collect();
    if with_date && !v.is_empty() {
        let thread_count = std::thread::available_parallelism().map_or(2, |n| n.get()).clamp(1, 6);
        let band = v.len().div_ceil(thread_count);
        std::thread::scope(|s| {
            for cast in v.chunks_mut(band) {
                s.spawn(move || cast.iter_mut().for_each(|f| if let Some(p) = exif_data::taken_at(&f.path) { f.taken_at = p }));
            }
        });
    }
    Ok(v)
}

pub fn subfolders(folder: &str) -> Vec<String> {
    let mut v: Vec<Key> = std::fs::read_dir(folder).into_iter().flatten().flatten()
        .filter(|z| std::fs::metadata(z.path()).is_ok_and(|m| m.is_dir()))
        .filter_map(|z| z.file_name().into_string().ok())
        .filter(|j| !j.starts_with('.')).map(|j| key(&j)).collect();
    v.sort();
    v.into_iter().map(|k| k.1).collect()
}

pub fn serad_podle_data(photos: &mut Vec<Photo>) {
    let mut v: Vec<(Key, Photo)> = photos.drain(..).map(|f| (key(&f.label), f)).collect();
    v.sort_by(|a, b| match b.1.taken_at.cmp(&a.1.taken_at) {
        Ordering::Equal => a.0.cmp(&b.0),
        r => r,
    });
    photos.extend(v.into_iter().map(|x| x.1));
}

/// Grid rows for date-sorted photos: month heading followed by photos in columns
pub fn lines(photos: &Vec<Photo>, column_count: usize) -> Vec<Line> {
    let (column_count, mut v, mut od) = (column_count.max(1), Vec::new(), 0);
    let month = |f: &Photo| f.taken_at / 100_000_000;
    for group in photos.chunk_by(|a, b| month(a) == month(b)) {
        let m = month(&group[0]);
        let (year, month) = ((m / 100) as i32, (m % 100) as i32);
        v.push(Line { year, month, od, count: 0 });
        for r in group.chunks(column_count) {
            v.push(Line { year, month, od, count: r.len() });
            od += r.len();
        }
    }
    v
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::trial::Folder;

    #[test]
    fn natural_order() {
        let s = Folder::fresh_one();
        for j in ["IMG_10.jpg", "img_2.JPG", "IMG_1.png", "Čáp.webp", "cap 2.gif", "007.bmp", "7a.png", ".skryty.jpg", "text.txt", "bez"] {
            s.file(j, b"x");
        }
        std::fs::create_dir(s.0.join("slozka.jpg")).unwrap();
        let v: Vec<String> = listing(s.path(), true).unwrap().into_iter().map(|f| f.label).collect();
        assert_eq!(v, ["007.bmp", "7a.png", "cap 2.gif", "Čáp.webp", "IMG_1.png", "img_2.JPG", "IMG_10.jpg"]);
        assert_eq!(subfolders(s.path()), ["slozka.jpg"]);
    }
    #[test]
    fn long_numbers_no_overflow() {
        assert!(key("99999999999999999999998.jpg") < key("99999999999999999999999.jpg"));
        assert!(key("0010.jpg") > key("9.jpg"));
    }
    #[test]
    fn folder_missing() {
        assert!(listing("/neni/tu/nic", false).is_err());
    }
    #[test]
    fn groups_by_month() {
        let f = |n: &str, p| Photo { label: n.into(), taken_at: p, ..Default::default() };
        let mut v = vec![f("a", 20260105_120000), f("b", 20261224_180000), f("c", 20261201_080000), f("d", 20261224_180000), f("e", 20251231_235959)];
        serad_podle_data(&mut v);
        assert_eq!(v.iter().map(|f| f.label.as_str()).collect::<String>(), "bdcae");
        let r: Vec<_> = lines(&v, 2).iter().map(|r| (r.year, r.month, r.od, r.count)).collect();
        assert_eq!(r, [(2026, 12, 0, 0), (2026, 12, 0, 2), (2026, 12, 2, 1), (2026, 1, 3, 0), (2026, 1, 3, 1), (2025, 12, 4, 0), (2025, 12, 4, 1)]);
        assert!(lines(&Vec::new(), 0).is_empty());
    }
}
