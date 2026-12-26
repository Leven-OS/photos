// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! EXIF: photo info, capture time and transfer into the saved image
use crate::most::Details;
use exif::{Exif, In, Reader, Tag, Value};
use std::fs::File;
use std::io::BufReader;

fn open_up(path: &str) -> Option<Exif> {
    Reader::new().read_from_container(&mut BufReader::new(File::open(path).ok()?)).ok()
}
fn text(e: &Exif, t: Tag) -> String {
    match e.get_field(t, In::PRIMARY).map(|f| &f.value) {
        Some(Value::Ascii(v)) => v.iter().map(|b| String::from_utf8_lossy(b).trim_matches(|z: char| z.is_whitespace() || z == '\0').to_owned()).find(|s| !s.is_empty()).unwrap_or_default(),
        _ => String::new(),
    }
}
fn number(e: &Exif, t: Tag) -> f64 {
    let v = match e.get_field(t, In::PRIMARY).map(|f| &f.value) {
        Some(Value::Rational(v)) => v.first().map(|r| r.to_f64()),
        Some(v) => v.get_uint(0).map(f64::from),
        None => None,
    };
    v.filter(|x| x.is_finite()).unwrap_or(0.0)
}
/// "2026:12:24 18:05:00" to 20261224180500; garbage and zeros give zero
fn time(s: &str) -> i64 {
    let c: Vec<i64> = s.split([':', ' ', '-', 'T']).map_while(|x| x.parse().ok()).collect();
    match c[..] {
        [r, m, d, h, min, s, ..] if (1800..3000).contains(&r) && (1..=12).contains(&m) && (1..=31).contains(&d) && (0..24).contains(&h) && (0..60).contains(&min) && (0..=60).contains(&s) => [m, d, h, min, s].iter().fold(r, |a, x| a * 100 + x),
        _ => 0,
    }
}
fn time_from(e: &Exif) -> i64 {
    [Tag::DateTimeOriginal, Tag::DateTimeDigitized, Tag::DateTime].iter().map(|t| time(&text(e, *t))).find(|c| *c > 0).unwrap_or(0)
}
pub fn taken_at(path: &str) -> Option<i64> {
    let p = path.rsplit('.').next()?.to_ascii_lowercase();
    if !["jpg", "jpeg", "jpe", "jfif", "png", "webp", "tif", "tiff", "heic", "heif", "avif"].contains(&p.as_str()) {
        return None;
    }
    open_up(path).map(|e| time_from(&e)).filter(|c| *c > 0)
}
fn degree(e: &Exif, t: Tag, side: Tag, minus: &str) -> Option<f64> {
    let Value::Rational(v) = &e.get_field(t, In::PRIMARY)?.value else { return None };
    let s = v.iter().take(3).zip([1.0, 60.0, 3600.0]).map(|(r, d)| r.to_f64() / d).sum::<f64>();
    (v.len() >= 3 && s.is_finite() && s <= 180.0).then(|| if text(e, side) == minus { -s } else { s })
}

pub fn details(path: &str) -> Details {
    let Some(e) = open_up(path) else { return Details::default() };
    let (marker, model) = (text(&e, Tag::Make), text(&e, Tag::Model));
    let first = marker.split_whitespace().next().unwrap_or("").to_lowercase();
    let place = degree(&e, Tag::GPSLatitude, Tag::GPSLatitudeRef, "S").zip(degree(&e, Tag::GPSLongitude, Tag::GPSLongitudeRef, "W")).filter(|p| *p != (0.0, 0.0));
    Details {
        taken_at: time_from(&e),
        camera: if model.to_lowercase().starts_with(&first) { model } else { format!("{marker} {model}").trim().to_owned() },
        lens: text(&e, Tag::LensModel),
        exposure: number(&e, Tag::ExposureTime),
        aperture: number(&e, Tag::FNumber),
        iso: number(&e, Tag::PhotographicSensitivity) as u32,
        focal_distance: number(&e, Tag::FocalLength),
        has_location: place.is_some(),
        breadth: place.map_or(0.0, |p| p.0),
        len: place.map_or(0.0, |p| p.1),
    }
}

struct Tiff<'a> {
    d: &'a mut [u8],
    big: bool,
}
impl Tiff<'_> {
    fn u16(&self, m: usize) -> Option<u16> {
        let b = self.d.get(m..m + 2)?.try_into().ok()?;
        Some(if self.big { u16::from_be_bytes(b) } else { u16::from_le_bytes(b) })
    }
    fn u32(&self, m: usize) -> Option<u32> {
        let b = self.d.get(m..m + 4)?.try_into().ok()?;
        Some(if self.big { u32::from_be_bytes(b) } else { u32::from_le_bytes(b) })
    }
    fn write32(&mut self, m: usize, h: u32) {
        if let Some(b) = self.d.get_mut(m..m + 4) {
            b.copy_from_slice(&if self.big { h.to_be_bytes() } else { h.to_le_bytes() });
        }
    }
    /// Value stored inline in the entry: SHORT or LONG
    fn write_out(&mut self, record: usize, h: u32) {
        if self.u16(record + 2) == Some(3) {
            let v = if self.big { (h as u16).to_be_bytes() } else { (h as u16).to_le_bytes() };
            if let Some(b) = self.d.get_mut(record + 8..record + 10) {
                b.copy_from_slice(&v);
            }
        } else {
            self.write32(record + 8, h);
        }
    }
    fn records(&self, ifd: usize) -> Vec<(u16, usize)> {
        let n = self.u16(ifd).unwrap_or(0) as usize;
        (0..n).map(|i| ifd + 2 + 12 * i).map_while(|m| Some((self.u16(m)?, m))).collect()
    }
}

/// Original EXIF for the saved image: rotation reset, new size, old thumbnail removed
pub fn exif_for_save(path: &str, breadth: u32, tallness: u32) -> Vec<u8> {
    // For TIFF the "EXIF" is the whole file including the image
    if path.to_ascii_lowercase().ends_with(".tif") || path.to_ascii_lowercase().ends_with(".tiff") {
        return Vec::new();
    }
    let mut d = open_up(path).map(|e| e.buf().to_vec()).unwrap_or_default();
    if modify(&mut d, breadth, tallness).is_some() { d } else { Vec::new() }
}
fn modify(d: &mut [u8], breadth: u32, tallness: u32) -> Option<()> {
    let big = match d.get(..4)? {
        b"MM\0*" => true,
        b"II*\0" => false,
        _ => return None,
    };
    let mut t = Tiff { d, big };
    let ifd0 = t.u32(4)? as usize;
    let main = t.records(ifd0);
    for (marker, m) in &main {
        match marker {
            0x0100 => t.write_out(*m, breadth),
            0x0101 => t.write_out(*m, tallness),
            0x0112 => t.write_out(*m, 1),
            0x8769 => {
                let exif = t.u32(m + 8)? as usize;
                for (z, m) in t.records(exif) {
                    match z {
                        0xA002 => t.write_out(m, breadth),
                        0xA003 => t.write_out(m, tallness),
                        _ => {}
                    }
                }
            }
            _ => {}
        }
    }
    let end = ifd0 + 2 + 12 * main.len();
    let ifd1 = t.u32(end).unwrap_or(0) as usize;
    if ifd1 != 0 {
        let z = t.records(ifd1);
        let find = |code| z.iter().find(|x| x.0 == code).and_then(|x| t.u32(x.1 + 8)).map(|x| x as usize);
        if let (Some(od), Some(len)) = (find(0x0201), find(0x0202)) {
            let to_ = od.saturating_add(len).min(t.d.len());
            if od < to_ {
                t.d[od..to_].fill(0);
            }
        }
        t.write32(end, 0);
    }
    Some(())
}

fn crc(data: &[u8]) -> u32 {
    !data.iter().fold(!0u32, |c, b| (0..8).fold(c ^ *b as u32, |c, _| if c & 1 == 1 { 0xEDB8_8320 ^ (c >> 1) } else { c >> 1 }))
}
/// Adds EXIF to a finished JPEG or PNG, returns it unchanged if not possible
pub fn insert_exif(suffix: &str, picture: &[u8], exif: &[u8]) -> Vec<u8> {
    let (destination, block) = match suffix {
        _ if exif.is_empty() => return picture.to_vec(),
        "jpg" | "jpeg" | "jpe" | "jfif" if picture.starts_with(&[0xFF, 0xD8]) && exif.len() + 8 <= 0xFFFF => {
            let mut b = vec![0xFF, 0xE1];
            b.extend(((exif.len() + 8) as u16).to_be_bytes());
            b.extend(b"Exif\0\0");
            b.extend(exif);
            (2, b)
        }
        // Right after the signature (8) and IHDR (25)
        "png" if picture.starts_with(b"\x89PNG\r\n\x1a\n") && picture.len() > 33 => {
            let mut b = (exif.len() as u32).to_be_bytes().to_vec();
            b.extend(b"eXIf");
            b.extend(exif);
            b.extend(crc(&b[4..]).to_be_bytes());
            (33, b)
        }
        _ => return picture.to_vec(),
    };
    [&picture[..destination], &block, &picture[destination..]].concat()
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;
    use crate::trial::Folder;

    /// Small EXIF: rotation 6, model, time, size in Exif IFD and a thumbnail in the second IFD
    pub fn sample(big: bool) -> Vec<u8> {
        let (s, l) = (move |h: u16| if big { h.to_be_bytes() } else { h.to_le_bytes() }.to_vec(), move |h: u32| if big { h.to_be_bytes() } else { h.to_le_bytes() }.to_vec());
        let record = |t: u16, typ: u16, n: u32, h: Vec<u8>| [s(t), s(typ), l(n), [h, vec![0; 4]].concat()[..4].to_vec()].concat();
        let (ifd0, model, exif, time, ifd1, preview) = (8u32, 50u32, 60u32, 102u32, 122u32, 152u32);
        let mut d = [if big { b"MM\0*".to_vec() } else { b"II*\0".to_vec() }, l(ifd0)].concat();
        d.extend([s(3), record(0x0110, 2, 9, l(model)), record(0x0112, 3, 1, s(6)), record(0x8769, 4, 1, l(exif)), l(ifd1)].concat());
        d.extend(b"Kamera X\0\0");
        d.extend([s(3), record(0x9003, 2, 20, l(time)), record(0xA002, 4, 1, l(400)), record(0xA003, 3, 1, s(300)), l(0)].concat());
        d.extend(b"2026:12:24 18:05:09\0");
        d.extend([s(2), record(0x0201, 4, 1, l(preview)), record(0x0202, 4, 1, l(6)), l(0)].concat());
        assert_eq!(d.len(), preview as usize);
        d.extend(b"PREVIEW");
        d
    }
    #[test]
    fn reads_and_prepares() {
        for big in [false, true] {
            let s = Folder::fresh_one();
            let c = s.file("a.jpg", &insert_exif("jpg", &[0xFF, 0xD8, 0xFF, 0xD9], &sample(big)));
            let u = details(&c);
            assert_eq!((u.camera.as_str(), u.taken_at, u.has_location), ("Kamera X", 20261224_180509, false));
            assert_eq!(taken_at(&c), Some(20261224_180509));
            let newer = exif_for_save(&c, 111, 222);
            assert!(!newer.windows(6).any(|o| o == b"PREVIEW"));
            let e = Reader::new().read_raw(newer).unwrap();
            let h = |t| e.get_field(t, In::PRIMARY).unwrap().value.get_uint(0);
            assert_eq!((h(Tag::Orientation), h(Tag::PixelXDimension), h(Tag::PixelYDimension)), (Some(1), Some(111), Some(222)));
            assert_eq!(text(&e, Tag::Model), "Kamera X");
            assert!(e.get_field(Tag::JPEGInterchangeFormat, In::THUMBNAIL).is_none());
        }
    }
    #[test]
    fn png_with_exif_readable() {
        let piece = |j: &[u8], d: &[u8]| { let mut b = (d.len() as u32).to_be_bytes().to_vec(); b.extend(j); b.extend(d); let c = crc(&b[4..]); b.extend(c.to_be_bytes()); b };
        let png = [b"\x89PNG\r\n\x1a\n".to_vec(), piece(b"IHDR", &[0, 0, 0, 1, 0, 0, 0, 1, 8, 0, 0, 0, 0]), piece(b"IEND", b"")].concat();
        assert_eq!(png[png.len() - 4..], [0xAE, 0x42, 0x60, 0x82]);
        let s = Folder::fresh_one();
        assert_eq!(details(&s.file("a.png", &insert_exif("png", &png, &sample(true)))).camera, "Kamera X");
    }
    #[test]
    fn time_and_nonsense() {
        assert_eq!(time("2026:12:24 18:05:09"), 20261224_180509);
        for s in ["0000:00:00 00:00:00", "", "2026:13:01 00:00:00", "    :  :     :  :  ", "2026:12:24"] {
            assert_eq!(time(s), 0, "{s}");
        }
    }
    #[test]
    fn odd_input_no_crash() {
        for big in [false, true] {
            let v = sample(big);
            for n in 0..v.len() {
                modify(&mut v[..n].to_vec(), 1, 1);
                let mut p = v.clone();
                p[n] = 0xFF;
                modify(&mut p, 1, 1);
            }
        }
        assert_eq!(details("/missing/tu.jpg"), Details::default());
        assert_eq!(insert_exif("bmp", b"BM", b"x"), b"BM");
        assert_eq!(insert_exif("jpg", &[0xFF, 0xD8, 1], &vec![0; 70000]), [0xFF, 0xD8, 1]);
    }
}
