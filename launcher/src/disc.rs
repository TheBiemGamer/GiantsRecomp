use crate::progress::Progress;
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};

/// The SHA-256 the game itself checks at startup (src/app/xex_verify.cpp reads the same file).
pub const XEX_SHA256: &str = env!("GIANTSRECOMP_XEX_SHA256");

#[derive(Clone, Debug, PartialEq)]
pub enum DiscKind {
    Folder,
    Iso,
}

#[derive(Clone, Debug)]
pub struct DiscCheck {
    pub kind: DiscKind,
    pub path: PathBuf,
    pub xex_sha256: String,
}

impl DiscCheck {
    pub fn matches(&self) -> bool {
        self.xex_sha256.eq_ignore_ascii_case(XEX_SHA256)
    }
}

pub fn sha256_reader(mut r: impl Read) -> std::io::Result<String> {
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let n = r.read(&mut buf)?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(hex(&h.finalize()))
}

pub fn sha256_file(path: &Path) -> std::io::Result<String> {
    sha256_reader(File::open(path)?)
}

pub fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

/// Checks a disc folder or ISO without changing anything. Hashes default.xex like the game does.
pub fn check(path: &Path) -> Result<DiscCheck, String> {
    if path.is_dir() {
        let xex = path.join("default.xex");
        if !xex.is_file() {
            return Err(format!("{} has no default.xex. Choose the folder that holds the game files.", path.display()));
        }
        let sha = sha256_file(&xex).map_err(|e| format!("Could not read {}: {e}", xex.display()))?;
        return Ok(DiscCheck { kind: DiscKind::Folder, path: path.into(), xex_sha256: sha });
    }
    let mut iso = IsoImage::open(path)?;
    let entry = iso
        .files()?
        .into_iter()
        .find(|f| f.path.eq_ignore_ascii_case("default.xex"))
        .ok_or("The image has no default.xex at its root.")?;
    let mut h = Sha256::new();
    iso.read_file(&entry, |chunk| {
        h.update(chunk);
        Ok(())
    })?;
    Ok(DiscCheck { kind: DiscKind::Iso, path: path.into(), xex_sha256: hex(&h.finalize()) })
}

/// Puts the game files into `dest`: copies a folder (a reflink on btrfs and XFS) or extracts an ISO.
pub fn import(check: &DiscCheck, dest: &Path, progress: &Progress) -> Result<(), String> {
    let tmp = dest.with_extension("partial");
    let _ = std::fs::remove_dir_all(&tmp);
    std::fs::create_dir_all(&tmp).map_err(|e| e.to_string())?;
    match check.kind {
        DiscKind::Folder => copy_folder(&check.path, &tmp, progress)?,
        DiscKind::Iso => extract_iso(&check.path, &tmp, progress)?,
    }
    let xex = sha256_file(&tmp.join("default.xex")).map_err(|e| e.to_string())?;
    if !xex.eq_ignore_ascii_case(XEX_SHA256) {
        return Err("default.xex changed while it was copied. Try again.".into());
    }
    let _ = std::fs::remove_dir_all(dest);
    std::fs::rename(&tmp, dest).map_err(|e| e.to_string())?;
    Ok(())
}

fn list_files(root: &Path, rel: &Path, out: &mut Vec<(PathBuf, u64)>) -> std::io::Result<()> {
    for e in std::fs::read_dir(root.join(rel))? {
        let e = e?;
        let r = rel.join(e.file_name());
        let md = e.metadata()?; // DirEntry metadata does not follow links
        if md.is_symlink() {
            continue;
        } else if md.is_dir() {
            list_files(root, &r, out)?;
        } else {
            out.push((r, md.len()));
        }
    }
    Ok(())
}

fn copy_folder(src: &Path, dst: &Path, progress: &Progress) -> Result<(), String> {
    let mut files = vec![];
    list_files(src, Path::new(""), &mut files).map_err(|e| e.to_string())?;
    let total: u64 = files.iter().map(|f| f.1).sum();
    let mut done = 0u64;
    for (i, (rel, size)) in files.iter().enumerate() {
        progress.set(done as f32 / total.max(1) as f32, format!("Copying {} ({}/{})", rel.display(), i + 1, files.len()));
        let to = dst.join(rel);
        std::fs::create_dir_all(to.parent().unwrap()).map_err(|e| e.to_string())?;
        std::fs::copy(src.join(rel), &to).map_err(|e| format!("{}: {e}", rel.display()))?;
        done += size;
        progress.check_cancel()?;
    }
    progress.log(format!("Copied {} files ({} MB)", files.len(), total >> 20));
    Ok(())
}

fn extract_iso(iso_path: &Path, dst: &Path, progress: &Progress) -> Result<(), String> {
    let mut iso = IsoImage::open(iso_path)?;
    progress.log(format!("Game partition at byte offset {}", iso.partition_offset()));
    let files = iso.files()?;
    let total: u64 = files.iter().map(|f| f.size as u64).sum();
    let mut done = 0u64;
    for (i, f) in files.iter().enumerate() {
        progress.set(done as f32 / total.max(1) as f32, format!("Extracting {} ({}/{})", f.path, i + 1, files.len()));
        let to = dst.join(iso_rel_path(&f.path).ok_or_else(|| format!("The disc has an unsafe file name: {:?}", f.path))?);
        std::fs::create_dir_all(to.parent().unwrap()).map_err(|e| e.to_string())?;
        let mut out = std::io::BufWriter::new(File::create(&to).map_err(|e| e.to_string())?);
        iso.read_file(f, |chunk| out.write_all(chunk).map_err(|e| e.to_string()))?;
        out.flush().map_err(|e| e.to_string())?;
        done += f.size as u64;
        progress.check_cancel()?;
    }
    progress.log(format!("Extracted {} files ({} MB)", files.len(), total >> 20));
    Ok(())
}

/// A disc entry name as a relative path; None when a part could leave the target folder.
fn iso_rel_path(name: &str) -> Option<PathBuf> {
    let parts: Vec<&str> = name.split('/').collect();
    let bad = |p: &str| p.is_empty() || p == "." || p == ".." || p.contains(['\\', ':', '\0']);
    (!parts.iter().any(|p| bad(p))).then(|| parts.iter().collect())
}

struct FileDev(File);

impl xdvdfs::blockdev::BlockDeviceRead<std::io::Error> for FileDev {
    fn read(&mut self, offset: u64, buffer: &mut [u8]) -> Result<(), std::io::Error> {
        self.0.seek(SeekFrom::Start(offset))?;
        // Reads past the end come back short; the volume probe at an absent offset must fail, not panic.
        let mut filled = 0;
        while filled < buffer.len() {
            let n = Read::read(&mut self.0, &mut buffer[filled..])?;
            if n == 0 {
                return Err(std::io::ErrorKind::UnexpectedEof.into());
            }
            filled += n;
        }
        Ok(())
    }
}

pub struct IsoFile {
    pub path: String,
    pub size: u32,
    sector: u32,
}

/// An Xbox or Xbox 360 disc image. xdvdfs finds the game partition (raw XISO, XGD1, XGD2, XGD3).
pub struct IsoImage {
    dev: xdvdfs::blockdev::OffsetWrapper<FileDev, std::io::Error>,
    volume: xdvdfs::layout::VolumeDescriptor,
}

impl IsoImage {
    pub fn open(path: &Path) -> Result<IsoImage, String> {
        let f = File::open(path).map_err(|e| format!("Could not open {}: {e}", path.display()))?;
        let mut dev = xdvdfs::blockdev::OffsetWrapper::new(FileDev(f))
            .map_err(|_| format!("{} is not an Xbox 360 disc image (no XDVDFS volume found).", path.display()))?;
        let volume = xdvdfs::read::read_volume(&mut dev).map_err(|e| format!("{e:?}"))?;
        Ok(IsoImage { dev, volume })
    }

    pub fn partition_offset(&self) -> u64 {
        // OffsetWrapper keeps its offset private; read it back by probing the same table it uses.
        let mut probe = 0;
        for off in [0u64, 405798912, 265879552, 34078720] {
            let mut f = FileDev(self.dev.get_ref().0.try_clone().unwrap());
            let mut buf = [0u8; 20];
            if xdvdfs::blockdev::BlockDeviceRead::read(&mut f, off + 32 * 2048, &mut buf).is_ok() && &buf == b"MICROSOFT*XBOX*MEDIA" {
                probe = off;
                break;
            }
        }
        probe
    }

    pub fn files(&mut self) -> Result<Vec<IsoFile>, String> {
        let tree = self.volume.root_table.file_tree(&mut self.dev).map_err(|e| format!("Could not read the disc's file table: {e:?}"))?;
        let mut out = vec![];
        for (parent, node) in tree {
            if node.node.dirent.is_directory() {
                continue;
            }
            let name = node.name_str::<std::io::Error>().map_err(|e| format!("{e:?}"))?;
            let path = format!("{}/{}", parent, name).trim_start_matches('/').to_string();
            out.push(IsoFile { path, size: node.node.dirent.data.size, sector: node.node.dirent.data.sector });
        }
        out.sort_by_key(|f| f.sector);
        Ok(out)
    }

    pub fn read_file(&mut self, f: &IsoFile, mut sink: impl FnMut(&[u8]) -> Result<(), String>) -> Result<(), String> {
        use xdvdfs::blockdev::BlockDeviceRead;
        let base = f.sector as u64 * 2048;
        let mut buf = vec![0u8; 4 << 20];
        let mut pos = 0u64;
        while pos < f.size as u64 {
            let n = ((f.size as u64 - pos) as usize).min(buf.len());
            self.dev.read(base + pos, &mut buf[..n]).map_err(|e| format!("{}: {e}", f.path))?;
            sink(&buf[..n])?;
            pos += n as u64;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::iso_rel_path;
    use std::path::PathBuf;

    #[test]
    fn iso_paths() {
        assert_eq!(iso_rel_path("default.xex"), Some(PathBuf::from("default.xex")));
        assert_eq!(iso_rel_path("level/a/b.arc"), Some(PathBuf::from("level/a/b.arc")));
        for bad in ["", "/etc/passwd", "../x", "a/../../x", "a/./b", "a//b", "..", "a\\..\\b", "C:/x", "C:x", "a/"] {
            assert_eq!(iso_rel_path(bad), None, "{bad:?}");
        }
    }
}
