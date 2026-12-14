//! Game art read at run time from the player's own `nxeart` (an STFS package on the disc).
//! The launcher ships no game art; without the file every caller falls back to plain art.

use std::path::Path;

pub struct Art {
    /// 64x64 PNG: the gold header square and the window icon.
    pub icon: Option<Vec<u8>>,
    /// 1920x1080 JPEG for the Home card.
    pub hero: Option<Vec<u8>>,
}

pub fn load(game: &Path) -> Art {
    let d = std::fs::read(game.join("nxeart")).unwrap_or_default();
    Art { icon: title_icon(&d), hero: stfs_file(&d, "nxebg.jpg") }
}

fn be32(d: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_be_bytes(d.get(at..at + 4)?.try_into().ok()?))
}

fn le(d: &[u8], at: usize, n: usize) -> Option<usize> {
    Some(d.get(at..at + n)?.iter().rev().fold(0, |a, b| a << 8 | *b as usize))
}

fn is_stfs(d: &[u8]) -> bool {
    matches!(d.get(..4), Some(b"PIRS" | b"LIVE" | b"CON "))
}

/// The title thumbnail in the STFS header: length at 0x1716, PNG at 0x571A (at most 0x4000 bytes).
pub fn title_icon(d: &[u8]) -> Option<Vec<u8>> {
    if !is_stfs(d) {
        return None;
    }
    let len = be32(d, 0x1716)? as usize;
    let png = d.get(0x571A..0x571A + len.min(0x4000))?;
    png.starts_with(b"\x89PNG").then(|| png.to_vec())
}

/// One file from the package's root folder.
pub fn stfs_file(d: &[u8], name: &str) -> Option<Vec<u8>> {
    if !is_stfs(d) {
        return None;
    }
    let first = (be32(d, 0x340)? as usize + 0xFFF) & !0xFFF;
    let tables = if d.get(0x37B)? & 1 == 1 { 1 } else { 2 };
    let table_blocks = le(d, 0x37C, 2)?;
    let table_first = le(d, 0x37E, 3)?;
    // Every 170 data blocks (and every 28 900) a hash table sits in between.
    let offset = |b: usize| {
        let mut base = (b / 170 + 1) * tables;
        if b >= 170 {
            base += (b / 28_900 + 1) * tables;
            if b >= 28_900 {
                base += tables;
            }
        }
        first + (b + base) * 0x1000
    };
    for t in 0..table_blocks {
        let table = offset(table_first + t);
        for i in 0..64 {
            let e = table + i * 0x40;
            let flags = *d.get(e + 0x28)?;
            let len = (flags & 0x3F) as usize;
            if len == 0 || d.get(e..e + len)? != name.as_bytes() {
                continue;
            }
            // shortcut: reads only files stored in consecutive blocks (all of nxeart's are); others fall back to plain art.
            if flags & 0x40 == 0 {
                return None;
            }
            let (start, size) = (le(d, e + 0x2F, 3)?, be32(d, e + 0x34)? as usize);
            if size > d.len() {
                return None;
            }
            let mut out = Vec::with_capacity(size);
            let mut block = start;
            while out.len() < size {
                let at = offset(block);
                out.extend_from_slice(d.get(at..at + (size - out.len()).min(0x1000))?);
                block += 1;
            }
            return Some(out);
        }
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A tiny PIRS package with one file over two blocks and a title thumbnail.
    fn package(file: &[u8]) -> Vec<u8> {
        let first = 0xA000;
        let mut d = vec![0u8; first + 0x5000];
        d[..4].copy_from_slice(b"PIRS");
        d[0x340..0x344].copy_from_slice(&0x971Au32.to_be_bytes());
        d[0x37B] = 1;
        d[0x37C] = 1;
        let png = b"\x89PNG\r\n\x1a\nicon";
        d[0x1716..0x171A].copy_from_slice(&(png.len() as u32).to_be_bytes());
        d[0x571A..0x571A + png.len()].copy_from_slice(png);
        // Block 0 holds the file table; blocks 1 and 2 hold the data.
        let e = first + 0x1000;
        d[e..e + 9].copy_from_slice(b"nxebg.jpg");
        d[e + 0x28] = 9 | 0x40;
        d[e + 0x2F] = 1;
        d[e + 0x34..e + 0x38].copy_from_slice(&(file.len() as u32).to_be_bytes());
        d[first + 0x2000..first + 0x2000 + file.len()].copy_from_slice(file);
        d
    }

    #[test]
    fn reads_file_and_icon() {
        let file: Vec<u8> = (0..0x1800u32).map(|i| i as u8).collect();
        let d = package(&file);
        assert_eq!(stfs_file(&d, "nxebg.jpg").unwrap(), file);
        assert_eq!(stfs_file(&d, "nxeslot.jpg"), None);
        assert_eq!(title_icon(&d).unwrap(), b"\x89PNG\r\n\x1a\nicon");
    }

    #[test]
    fn bad_input_gives_none() {
        let file = vec![7u8; 100];
        let mut d = package(&file);
        d.truncate(0xB000 + 50);
        assert_eq!(stfs_file(&d, "nxebg.jpg"), None, "file cut short");
        d[..4].copy_from_slice(b"XXXX");
        assert_eq!(title_icon(&d), None);
        assert_eq!(stfs_file(&[], "nxebg.jpg"), None);
        let mut d = package(&file);
        d[0xB000 + 0x28] = 9;
        assert_eq!(stfs_file(&d, "nxebg.jpg"), None, "blocks not consecutive");
        let mut d = package(&file);
        d[0xB000 + 0x34..0xB000 + 0x38].copy_from_slice(&0xFFFF_FFF0u32.to_be_bytes());
        assert_eq!(stfs_file(&d, "nxebg.jpg"), None, "size larger than the package");
    }
}
