// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! Animated GIF and WebP, decoded one frame at a time to save memory
use image::codecs::{gif::GifDecoder, webp::WebPDecoder};
use image::{AnimationDecoder, Frames, ImageDecoder, Limits};
use std::io::Cursor;
use std::sync::Arc;

#[derive(Clone)]
struct Data(Arc<Vec<u8>>);
impl AsRef<[u8]> for Data {
    fn as_ref(&self) -> &[u8] {
        &self.0
    }
}

pub struct Animation {
    data: Data,
    frames: Option<Frames<'static>>,
    image: Vec<u8>,
    size: (u32, u32),
    delay: u32,
}

fn frames(d: &Data) -> Result<Frames<'static>, Box<dyn std::error::Error>> {
    let c = Cursor::new(d.clone());
    let mut bounds = Limits::default();
    bounds.max_alloc = Some(512 << 20);
    Ok(if d.0.starts_with(b"GIF8") {
        let mut g = GifDecoder::new(c)?;
        g.set_limits(bounds)?;
        g.into_frames()
    } else {
        let w = WebPDecoder::new(c)?;
        if !w.has_animation() {
            return Err("not animated".into());
        }
        w.into_frames()
    })
}

/// Also an error when the file has only one frame: then it is a plain image
pub fn open_animation(path: &str) -> Result<Box<Animation>, Box<dyn std::error::Error>> {
    let data = Data(Arc::new(std::fs::read(path)?));
    let mut two = frames(&data)?;
    if !(matches!(two.next(), Some(Ok(_))) && matches!(two.next(), Some(Ok(_)))) {
        return Err("not animated".into());
    }
    Ok(Box::new(Animation { data, frames: None, image: Vec::new(), size: (0, 0), delay: 100 }))
}

impl Animation {
    /// Prepares the next frame, loops after the last; false = cannot continue
    pub fn following(&mut self) -> Result<bool, Box<dyn std::error::Error>> {
        for _ in 0..2 {
            if self.frames.is_none() {
                self.frames = Some(frames(&self.data)?);
            }
            // Damaged file end: keep playing what could be read
            if let Some(Ok(s)) = self.frames.as_mut().and_then(|s| s.next()) {
                let (c, d) = s.delay().numer_denom_ms();
                // Zero and 10 ms mean normal speed, as in browsers
                self.delay = match c / d.max(1) {
                    0..=10 => 100,
                    x => x.min(60_000),
                };
                let b = s.into_buffer();
                self.size = b.dimensions();
                self.image = b.into_raw();
                return Ok(true);
            }
            self.frames = None;
        }
        Ok(false)
    }
    pub fn delay(&self) -> u32 {
        self.delay
    }
    pub fn breadth(&self) -> u32 {
        self.size.0
    }
    pub fn tallness(&self) -> u32 {
        self.size.1
    }
    pub fn data(&self) -> &[u8] {
        &self.image
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::trial::Folder;
    use image::{codecs::gif::GifEncoder, Delay, Frame, Rgba, RgbaImage};
    fn gif(colors: &[u8], ms: u32) -> Vec<u8> {
        let mut v = Vec::new();
        let mut e = GifEncoder::new(&mut v);
        for b in colors {
            e.encode_frame(Frame::from_parts(RgbaImage::from_pixel(4, 2, Rgba([*b, 0, 0, 255])), 0, 0, Delay::from_numer_denom_ms(ms, 1))).unwrap();
        }
        drop(e);
        v
    }
    #[test]
    fn loops_around() {
        let s = Folder::fresh_one();
        let mut a = open_animation(&s.file("a.gif", &gif(&[10, 200], 50))).unwrap();
        let seen: Vec<u8> = (0..5).map(|_| { assert!(a.following().unwrap()); a.data()[0] }).collect();
        assert_eq!(seen, [10, 200, 10, 200, 10]);
        assert_eq!((a.breadth(), a.tallness(), a.delay(), a.data().len()), (4, 2, 50, 32));
        let mut a = open_animation(&s.file("b.gif", &gif(&[1, 2], 0))).unwrap();
        a.following().unwrap();
        assert_eq!(a.delay(), 100);
    }
    #[test]
    fn single_shot_not_animation() {
        let s = Folder::fresh_one();
        assert!(open_animation(&s.file("a.gif", &gif(&[10], 50))).is_err());
        assert!(open_animation(&s.file("a.webp", &crate::files::encode("webp", &[9; 16], 2, 2, &[], &[]).unwrap())).is_err());
        assert!(open_animation(&s.file("b.gif", b"GIF89a")).is_err());
        assert!(open_animation("/neni.gif").is_err());
    }
}
