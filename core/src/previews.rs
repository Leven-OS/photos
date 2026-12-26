// SPDX-FileCopyrightText: 2026 Leven OS contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//! Thumbnail location per freedesktop Thumbnail Managing Standard, shared with other programs

/// File URI written like GLib and KIO do, or thumbnails would not be shared
pub fn uri(path: &str) -> String {
    let mut s = String::from("file://");
    for b in path.bytes() {
        if b.is_ascii_alphanumeric() || b"/-._~!$&'()*+,:=@".contains(&b) {
            s.push(b as char);
        } else {
            s.push_str(&format!("%{b:02X}"));
        }
    }
    s
}
fn name(path: &str) -> String {
    format!("{:x}.png", md5::compute(uri(path)))
}
pub fn preview_location(cache: &str, path: &str, side: u32) -> String {
    let folder = match side {
        0..=128 => "normal",
        129..=256 => "large",
        257..=512 => "x-large",
        _ => "xx-large",
    };
    format!("{cache}/thumbnails/{folder}/{}", name(path))
}
pub fn failure_location(cache: &str, path: &str) -> String {
    format!("{cache}/thumbnails/fail/leven-photos/{}", name(path))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn per_specification() {
        assert_eq!(preview_location("/c", "/home/jens/photos/me.png", 100), "/c/thumbnails/normal/c6ee772d9e49320e97ec29a7eb5b1697.png");
        assert_eq!(uri("/Obrázky/a b;#1.jpg"), "file:///Obr%C3%A1zky/a%20b%3B%231.jpg");
        assert!(preview_location("/c", "/a", 256).contains("/large/"));
        assert!(preview_location("/c", "/a", 257).contains("/x-large/"));
        assert!(failure_location("/c", "/a").starts_with("/c/thumbnails/fail/"));
    }
}
