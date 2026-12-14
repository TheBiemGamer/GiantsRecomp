use crate::progress::Progress;
use sha2::{Digest, Sha256};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};

const USER_AGENT: &str = concat!("giantsrecomp-launcher/", env!("CARGO_PKG_VERSION"));

fn file_url_path(url: &str) -> Option<PathBuf> {
    url.strip_prefix("file://").map(PathBuf::from)
}

/// Reads a small text resource (release.json, SHA256SUMS) from https:// or file://.
pub fn get_text(url: &str) -> Result<String, String> {
    if let Some(p) = file_url_path(url) {
        return std::fs::read_to_string(&p).map_err(|e| format!("{}: {e}", p.display()));
    }
    ureq::get(url)
        .header("User-Agent", USER_AGENT)
        .call()
        .map_err(|e| format!("{url}: {e}"))?
        .body_mut()
        .read_to_string()
        .map_err(|e| format!("{url}: {e}"))
}

/// Downloads `url` to `dest` and checks its SHA-256. A matching file already at `dest` is kept.
pub fn download(url: &str, dest: &Path, sha256: &str, progress: &Progress) -> Result<(), String> {
    if dest.is_file() {
        if let Ok(h) = crate::disc::sha256_file(dest) {
            if h.eq_ignore_ascii_case(sha256) {
                progress.log(format!("Already downloaded: {}", dest.display()));
                return Ok(());
            }
        }
    }
    std::fs::create_dir_all(dest.parent().unwrap()).map_err(|e| e.to_string())?;
    let part = dest.with_extension("part");
    let name = dest.file_name().unwrap().to_string_lossy().to_string();
    progress.set(0.0, format!("Downloading {name}"));
    progress.log(format!("Downloading {url}"));

    let (mut reader, total): (Box<dyn Read>, u64) = if let Some(p) = file_url_path(url) {
        let f = std::fs::File::open(&p).map_err(|e| format!("{}: {e}", p.display()))?;
        let len = f.metadata().map(|m| m.len()).unwrap_or(0);
        (Box::new(f), len)
    } else {
        let resp = ureq::get(url).header("User-Agent", USER_AGENT).call().map_err(|e| format!("{url}: {e}"))?;
        let len = resp
            .headers()
            .get("content-length")
            .and_then(|v| v.to_str().ok())
            .and_then(|v| v.parse().ok())
            .unwrap_or(0);
        (Box::new(resp.into_body().into_reader()), len)
    };

    let mut out = std::fs::File::create(&part).map_err(|e| e.to_string())?;
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    let mut got = 0u64;
    loop {
        progress.check_cancel()?;
        let n = reader.read(&mut buf).map_err(|e| format!("{url}: {e}"))?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
        out.write_all(&buf[..n]).map_err(|e| e.to_string())?;
        got += n as u64;
        if total > 0 {
            progress.set(got as f32 / total as f32, format!("Downloading {name}: {} / {} MB", got >> 20, total >> 20));
        }
    }
    out.flush().map_err(|e| e.to_string())?;
    let actual = crate::disc::hex(&h.finalize());
    if !actual.eq_ignore_ascii_case(sha256) {
        let _ = std::fs::remove_file(&part);
        return Err(format!("{name} has the wrong SHA-256 ({actual}, expected {sha256}). The download was deleted."));
    }
    std::fs::rename(&part, dest).map_err(|e| e.to_string())?;
    Ok(())
}

/// Unpacks a .tar.gz, .tar.zst or .zip. `keep` filters entries by their path inside the archive.
pub fn unpack(archive: &Path, dest: &Path, strip: usize, keep: &dyn Fn(&str) -> bool, progress: &Progress) -> Result<(), String> {
    std::fs::create_dir_all(dest).map_err(|e| e.to_string())?;
    let name = archive.to_string_lossy().to_string();
    let file = std::fs::File::open(archive).map_err(|e| e.to_string())?;
    let total = file.metadata().map(|m| m.len()).unwrap_or(1).max(1);
    let counted = CountingReader { inner: file, read: 0, total, progress: progress.clone() };
    if name.ends_with(".zip") {
        let mut zip = zip::ZipArchive::new(counted).map_err(|e| e.to_string())?;
        for i in 0..zip.len() {
            let mut entry = zip.by_index(i).map_err(|e| e.to_string())?;
            let Some(rel) = entry.enclosed_name() else { continue };
            let rel_s = rel.to_string_lossy().replace('\\', "/");
            let Some(out_rel) = strip_path(&rel_s, strip) else { continue };
            if !keep(&rel_s) {
                continue;
            }
            let out = dest.join(out_rel);
            if entry.is_dir() {
                std::fs::create_dir_all(&out).map_err(|e| e.to_string())?;
                continue;
            }
            std::fs::create_dir_all(out.parent().unwrap()).map_err(|e| e.to_string())?;
            let mut f = std::fs::File::create(&out).map_err(|e| e.to_string())?;
            std::io::copy(&mut entry, &mut f).map_err(|e| e.to_string())?;
            #[cfg(unix)]
            if let Some(mode) = entry.unix_mode() {
                use std::os::unix::fs::PermissionsExt;
                let _ = std::fs::set_permissions(&out, std::fs::Permissions::from_mode(mode));
            }
        }
        return Ok(());
    }
    let decoder: Box<dyn Read> = if name.ends_with(".zst") {
        let mut d = zstd::stream::read::Decoder::new(counted).map_err(|e| e.to_string())?;
        // LLVM's archives use long-distance matching (--long=31).
        d.window_log_max(31).map_err(|e| e.to_string())?;
        Box::new(d)
    } else {
        Box::new(flate2::read::GzDecoder::new(counted))
    };
    let mut tar = tar::Archive::new(decoder);
    tar.set_preserve_permissions(true);
    for entry in tar.entries().map_err(|e| e.to_string())? {
        progress.check_cancel()?;
        let mut entry = entry.map_err(|e| e.to_string())?;
        let rel = entry.path().map_err(|e| e.to_string())?.to_string_lossy().to_string();
        let Some(out_rel) = strip_path(&rel, strip) else { continue };
        if out_rel.is_empty() || !keep(&rel) {
            continue;
        }
        // Entry::unpack resolves hard links against the process cwd, and no archive here ships one.
        if entry.header().entry_type().is_hard_link() {
            return Err(format!("{rel}: hard links are not allowed"));
        }
        if let Some(target) = entry.link_name().map_err(|e| e.to_string())? {
            if !stays_inside(out_rel.matches('/').count(), &target) {
                return Err(format!("{rel}: link to {} leaves the folder", target.display()));
            }
        }
        // Chained links (x -> ., then x/y -> ..) pass the check above; never write through an existing link.
        if through_link(dest, &out_rel) {
            return Err(format!("{rel}: path goes through a link"));
        }
        let out = dest.join(&out_rel);
        if let Some(parent) = out.parent() {
            std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
        }
        entry.unpack(&out).map_err(|e| format!("{rel}: {e}"))?;
    }
    Ok(())
}

/// True when dest/rel or any folder on the way to it already exists as a symlink.
fn through_link(dest: &Path, rel: &str) -> bool {
    let mut p = dest.to_path_buf();
    rel.split('/').any(|part| {
        p.push(part);
        p.symlink_metadata().is_ok_and(|m| m.file_type().is_symlink())
    })
}

/// `..` only at the start: after a name, `..` would step back out of that name, which may itself be a link.
fn stays_inside(mut depth: usize, target: &std::path::Path) -> bool {
    use std::path::Component;
    let mut named = false;
    target.components().all(|c| match c {
        Component::Normal(_) => { named = true; depth += 1; true }
        Component::CurDir => true,
        Component::ParentDir => !named && depth.checked_sub(1).map(|d| depth = d).is_some(),
        _ => false,
    })
}

fn strip_path(path: &str, strip: usize) -> Option<String> {
    let parts: Vec<&str> = path.trim_start_matches("./").split('/').filter(|s| !s.is_empty() && *s != ".").collect();
    if parts.len() < strip || parts.contains(&"..") {
        return None;
    }
    Some(parts[strip..].join("/"))
}

struct CountingReader<R> {
    inner: R,
    read: u64,
    total: u64,
    progress: Progress,
}

impl<R: Read> Read for CountingReader<R> {
    fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
        let n = self.inner.read(buf)?;
        self.read += n as u64;
        self.progress.fraction(self.read as f32 / self.total as f32);
        Ok(n)
    }
}

impl<R: std::io::Seek> std::io::Seek for CountingReader<R> {
    fn seek(&mut self, pos: std::io::SeekFrom) -> std::io::Result<u64> {
        self.inner.seek(pos)
    }
}

#[cfg(test)]
mod unpack_tests {
    use super::{stays_inside, strip_path, unpack};
    use std::path::{Path, PathBuf};

    /// Writes a .tar.gz with (path, link target or None for a file) entries, unpacks it, returns the result.
    fn unpack_tar(name: &str, entries: &[(&str, Option<&str>, tar::EntryType)]) -> (PathBuf, Result<(), String>) {
        // Under target/, on the same file system as the crate's Cargo.toml, so a hard link to it can succeed.
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("target").join(format!("gr-unpack-{name}"));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(&root).unwrap();
        let archive = root.join("a.tar.gz");
        let mut b = tar::Builder::new(flate2::write::GzEncoder::new(std::fs::File::create(&archive).unwrap(), Default::default()));
        for (path, target, kind) in entries {
            let mut h = tar::Header::new_gnu();
            h.set_entry_type(*kind);
            h.set_mode(0o644);
            h.set_size(if target.is_some() { 0 } else { 5 });
            match target {
                Some(t) => b.append_link(&mut h, path, t).unwrap(),
                None => b.append_data(&mut h, path, &b"owned"[..]).unwrap(),
            }
        }
        b.into_inner().unwrap().finish().unwrap();
        let dest = root.join("box").join("dest");
        let r = unpack(&archive, &dest, 1, &|_| true, &crate::progress::Progress::new());
        (root, r)
    }

    #[test]
    fn chained_symlinks_stay_inside() {
        use tar::EntryType::{Regular, Symlink};
        let (root, r) = unpack_tar("chain", &[("kit/x", Some("."), Symlink), ("kit/x/y", Some(".."), Symlink), ("kit/y/ESCAPED.txt", None, Regular)]);
        assert!(r.is_err(), "{r:?}");
        assert!(!root.join("box/ESCAPED.txt").exists() && !root.join("box/dest/ESCAPED.txt").exists());
    }

    #[test]
    fn hard_links_rejected() {
        use tar::EntryType::Link;
        let (root, r) = unpack_tar("hard", &[("kit/h", Some("Cargo.toml"), Link)]);
        assert!(r.is_err(), "{r:?}");
        assert!(!root.join("box/dest/h").exists());
    }

    #[test]
    fn link_through_link_rejected() {
        use tar::EntryType::Symlink;
        let (root, r) = unpack_tar("via", &[("kit/x", Some("."), Symlink), ("kit/y", Some("x/.."), Symlink)]);
        assert!(r.is_err(), "{r:?}");
        assert!(!root.join("box/dest/y").exists());
    }

    #[test]
    fn plain_symlinks_still_unpack() {
        use tar::EntryType::{Regular, Symlink};
        let (root, r) = unpack_tar("plain", &[("kit/bin/clang", None, Regular), ("kit/bin/clang++", Some("clang"), Symlink), ("kit/lib/x", Some("../bin/clang"), Symlink)]);
        assert!(r.is_ok(), "{r:?}");
        assert_eq!(std::fs::read(root.join("box/dest/bin/clang++")).unwrap(), b"owned");
        assert_eq!(std::fs::read(root.join("box/dest/lib/x")).unwrap(), b"owned");
    }

    #[test]
    fn archive_paths() {
        assert!(stays_inside(1, Path::new("../lib/x.so")));
        assert!(stays_inside(0, Path::new("clang")));
        assert!(!stays_inside(0, Path::new("../x")));
        assert!(!stays_inside(1, Path::new("a/../../../x")));
        assert!(!stays_inside(2, Path::new("/etc/passwd")));
        assert!(!stays_inside(0, Path::new("x/..")), "y -> x/.. after x -> . points at dest's parent");
        assert!(!stays_inside(2, Path::new("a/../b")));
        assert!(stays_inside(1, Path::new("../bin/clang")), "lib/x -> ../bin/clang");
        assert_eq!(strip_path("kit/a/../../x", 1), None);
        assert_eq!(strip_path("./kit/./a/b", 1).as_deref(), Some("a/b"));
    }
}
