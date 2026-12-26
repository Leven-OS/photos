// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! Reading and writing WebP and TIFF, without relying on Qt plugins
use crate::most::Bitmap;
use image::codecs::{tiff::TiffEncoder, webp::WebPEncoder};
use image::{DynamicImage, ExtendedColorType, ImageDecoder, ImageEncoder, ImageReader, Limits};
use std::fs::File;
use std::io::{Cursor, Read, Seek, SeekFrom};

pub fn load_bitmap(path: &str) -> Result<Bitmap, Box<dyn std::error::Error>> {
    let mut r = ImageReader::open(path)?.with_guessed_format()?;
    let mut bounds = Limits::default();
    // Same limit as Qt, so fake dimensions cannot eat memory
    bounds.max_alloc = Some(2 << 30);
    r.limits(bounds);
    let mut d = r.into_decoder()?;
    let (orientation, icc) = (d.orientation()?, d.icc_profile()?.unwrap_or_default());
    let mut o = DynamicImage::from_decoder(d)?;
    o.apply_orientation(orientation);
    let o = o.into_rgba8();
    Ok(Bitmap { breadth: o.width(), tallness: o.height(), data: o.into_raw(), icc })
}

/// Multipage TIFF (scanned document)? We can write only one page
pub fn more_pages(path: &str) -> bool {
    fn following(path: &str) -> Option<u32> {
        let mut f = File::open(path).ok()?;
        let mut h = [0; 8];
        f.read_exact(&mut h).ok()?;
        let big = match &h[..4] { b"II*\0" => false, b"MM\0*" => true, _ => return None };
        let c32 = |b: [u8; 4]| if big { u32::from_be_bytes(b) } else { u32::from_le_bytes(b) };
        let first = c32(h[4..].try_into().unwrap()) as u64;
        let mut n = [0; 2];
        f.seek(SeekFrom::Start(first)).ok()?;
        f.read_exact(&mut n).ok()?;
        let entry_count = if big { u16::from_be_bytes(n) } else { u16::from_le_bytes(n) } as u64;
        let mut d = [0; 4];
        f.seek(SeekFrom::Start(first + 2 + 12 * entry_count)).ok()?;
        f.read_exact(&mut d).ok()?;
        Some(c32(d))
    }
    following(path).is_some_and(|d| d != 0)
}

/// Lossless WebP and TIFF; input is RGBA without row padding
pub fn encode(suffix: &str, data: &[u8], breadth: u32, tallness: u32, exif: &[u8], icc: &[u8]) -> Result<Vec<u8>, Box<dyn std::error::Error>> {
    if data.len() != breadth as usize * tallness as usize * 4 {
        return Err("size does not match".into());
    }
    let mut v = Vec::new();
    match suffix {
        "webp" => {
            let mut e = WebPEncoder::new_lossless(&mut v);
            if !exif.is_empty() {
                e.set_exif_metadata(exif.to_vec())?;
            }
            if !icc.is_empty() {
                e.set_icc_profile(icc.to_vec())?;
            }
            e.write_image(data, breadth, tallness, ExtendedColorType::Rgba8)?;
        }
        "tif" | "tiff" => TiffEncoder::new(Cursor::new(&mut v)).write_image(data, breadth, tallness, ExtendedColorType::Rgba8)?,
        _ => return Err("unknown format".into()),
    }
    Ok(v)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{exif_data, trial::Folder};
    #[test]
    fn round_trip() {
        let s = Folder::fresh_one();
        let d: Vec<u8> = (0..5 * 3 * 4).map(|i| (i * 4) as u8 | 1).collect();
        for p in ["webp", "tiff"] {
            let c = s.file(&format!("a.{p}"), &encode(p, &d, 5, 3, &[], &[]).unwrap());
            let b = load_bitmap(&c).unwrap();
            assert_eq!((b.breadth, b.tallness, &b.data), (5, 3, &d), "{p}");
        }
        assert!(encode("webp", &d, 6, 3, &[], &[]).is_err());
        assert!(encode("xyz", &d, 5, 3, &[], &[]).is_err());
    }
    #[test]
    fn webp_keeps_exif_rotation() {
        let s = Folder::fresh_one();
        let c = s.file("a.webp", &encode("webp", &[255; 5 * 3 * 4], 5, 3, &exif_data::tests::sample(false), &[]).unwrap());
        let b = load_bitmap(&c).unwrap();
        assert_eq!((b.breadth, b.tallness), (3, 5));
        assert_eq!(exif_data::details(&c).camera, "Kamera X");
    }
    #[test]
    fn multipage_tiff_detected() {
        let s = Folder::fresh_one();
        let mut d = encode("tiff", &[9; 2 * 2 * 4], 2, 2, &[], &[]).unwrap();
        assert!(!more_pages(&s.file("a.tiff", &d)));
        // Appends a second page: the link at the end of the first points to its copy
        let c = |d: &[u8], i: usize| u32::from_le_bytes(d[i..i + 4].try_into().unwrap()) as usize;
        let first = c(&d, 4);
        let end = first + 2 + 12 * u16::from_le_bytes([d[first], d[first + 1]]) as usize;
        let page = d[first..end + 4].to_vec();
        let kde = d.len() as u32;
        d[end..end + 4].copy_from_slice(&kde.to_le_bytes());
        d.extend(page);
        assert!(more_pages(&s.file("b.tiff", &d)));
        assert!(!more_pages(&s.file("c.tiff", b"II*\0")) && !more_pages("/neni.tiff"));
    }
    #[test]
    fn damaged_is_error() {
        let s = Folder::fresh_one();
        let entire = encode("webp", &[7; 40 * 40 * 4], 40, 40, &[], &[]).unwrap();
        assert!(load_bitmap(&s.file("a.webp", &entire[..entire.len() / 2])).is_err());
        assert!(load_bitmap(&s.file("b.webp", b"RIFFxxxxWEBP")).is_err());
        assert!(load_bitmap("/neni.webp").is_err());
    }
}
