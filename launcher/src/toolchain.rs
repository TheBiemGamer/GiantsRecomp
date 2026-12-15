use crate::paths::Paths;
use crate::progress::Progress;
use serde::Deserialize;
use std::path::PathBuf;

#[derive(Deserialize)]
struct Pins {
    id: String,
    linux: Vec<Pin>,
    windows: Vec<Pin>,
    vgmstream: Vgmstream,
}

#[derive(Deserialize)]
struct Vgmstream {
    version: String,
    linux: Pin,
    windows: Pin,
}

#[derive(Deserialize, Clone)]
pub struct Pin {
    #[serde(default)]
    pub name: String,
    pub url: String,
    pub sha256: String,
}

fn pins() -> Pins {
    toml::from_str(include_str!("../toolchain.toml")).expect("toolchain.toml")
}

/// The pinned clang, lld, cmake and ninja, unpacked under cache/toolchain/<id>/.
#[derive(Clone, Debug)]
pub struct Toolchain {
    pub dir: PathBuf,
}

const EXE: &str = if cfg!(windows) { ".exe" } else { "" };

impl Toolchain {
    pub fn for_paths(paths: &Paths) -> Toolchain {
        Toolchain { dir: paths.toolchains().join(pins().id) }
    }
    pub fn clang(&self) -> PathBuf { self.dir.join("llvm/bin").join(format!("clang{EXE}")) }
    pub fn clangxx(&self) -> PathBuf { self.dir.join("llvm/bin").join(format!("clang++{EXE}")) }
    pub fn cmake(&self) -> PathBuf { self.dir.join("cmake/bin").join(format!("cmake{EXE}")) }
    pub fn ninja(&self) -> PathBuf { self.dir.join("ninja").join(format!("ninja{EXE}")) }
    pub fn bin_dirs(&self) -> Vec<PathBuf> {
        vec![self.dir.join("llvm/bin"), self.dir.join("cmake/bin"), self.dir.join("ninja")]
    }

    pub fn ready(&self) -> bool {
        self.dir.join(".complete").is_file()
    }

    /// Downloads and unpacks every pinned archive that is not there yet.
    pub fn install(&self, paths: &Paths, progress: &Progress) -> Result<(), String> {
        if self.ready() {
            progress.log(format!("Build tools ready in {}", self.dir.display()));
            return Ok(());
        }
        let all = pins();
        let list = if cfg!(windows) { all.windows } else { all.linux };
        for pin in &list {
            let file = pin.url.rsplit('/').next().unwrap().replace("%2B", "+");
            let archive = paths.downloads().join(&file);
            crate::net::download(&pin.url, &archive, &pin.sha256, progress)?;
            let dest = self.dir.join(&pin.name);
            let _ = std::fs::remove_dir_all(&dest);
            progress.set(0.0, format!("Unpacking {file}"));
            progress.log(format!("Unpacking {file}"));
            let (strip, keep): (usize, Box<dyn Fn(&str) -> bool>) = match pin.name.as_str() {
                "llvm" => (1, Box::new(keep_llvm)),
                "cmake" => (1, Box::new(|p: &str| !p.contains("/doc/") && !p.contains("/man/"))),
                _ => (0, Box::new(|_: &str| true)),
            };
            crate::net::unpack(&archive, &dest, strip, &*keep, progress)?;
            let _ = std::fs::remove_file(&archive);
        }
        std::fs::write(self.dir.join(".complete"), all.id).map_err(|e| e.to_string())?;
        Ok(())
    }
}

/// Only the compiler, linker, archiver and clang's own headers: about 400 MB of the 5 GB archive.
fn keep_llvm(path: &str) -> bool {
    let rel = path.trim_start_matches("./").splitn(2, '/').nth(1).unwrap_or("");
    if rel.starts_with("lib/clang/") {
        return true;
    }
    let Some(name) = rel.strip_prefix("bin/") else { return false };
    let name = name.trim_end_matches(".exe");
    matches!(
        name,
        "clang" | "clang++" | "clang-cl" | "clang-scan-deps" | "lld" | "ld.lld" | "lld-link" | "llvm-ar" | "llvm-ranlib"
            | "llvm-lib" | "llvm-rc" | "llvm-mt"
    ) || name.starts_with("clang-2")
        || name.ends_with(".dll")
}

/// Downloads and unpacks the pinned vgmstream once; returns the path of vgmstream-cli.
pub fn install_vgmstream(paths: &Paths, progress: &Progress) -> Result<PathBuf, String> {
    let v = pins().vgmstream;
    let dir = paths.cache().join(format!("vgmstream-{}", v.version));
    let cli = dir.join(format!("vgmstream-cli{EXE}"));
    if dir.join(".complete").is_file() {
        return Ok(cli);
    }
    let pin = if cfg!(windows) { v.windows } else { v.linux };
    let archive = paths.downloads().join(format!("vgmstream-{}.zip", v.version));
    crate::net::download(&pin.url, &archive, &pin.sha256, progress)?;
    let _ = std::fs::remove_dir_all(&dir);
    // The Windows exe needs the DLLs next to it.
    crate::net::unpack(&archive, &dir, 0, &|p: &str| !p.contains('/'), progress)?;
    let _ = std::fs::remove_file(&archive);
    if !cli.is_file() {
        return Err(format!("{} has no vgmstream-cli", archive.display()));
    }
    std::fs::write(dir.join(".complete"), &v.version).map_err(|e| e.to_string())?;
    Ok(cli)
}

#[cfg(test)]
mod tests {
    #[test]
    fn pins_are_complete() {
        let p = super::pins();
        for pin in p.linux.iter().chain(&p.windows).chain([&p.vgmstream.linux, &p.vgmstream.windows]) {
            assert!(pin.url.starts_with("https://github.com/"), "{}", pin.url);
            assert!(pin.sha256.len() == 64 && pin.sha256.chars().all(|c| c.is_ascii_hexdigit()), "{}", pin.url);
        }
        assert!(p.vgmstream.linux.url.contains(&format!("/download/{}/", p.vgmstream.version)));
        assert!(p.vgmstream.windows.url.contains(&format!("/download/{}/", p.vgmstream.version)));
    }
}
