//! Saves and figures from the version before the launcher (the Windows installer or a source build).

use std::path::{Path, PathBuf};

/// The old game's user folder: Documents\giantsrecomp on Windows, $XDG_DATA_HOME/giantsrecomp
/// (~/.local/share/giantsrecomp) on Linux. The game itself picks the same folders without --user_data_root.
pub fn old_user_dir() -> Option<PathBuf> {
    #[cfg(windows)]
    let base = dirs::document_dir();
    #[cfg(not(windows))]
    let base = dirs::data_dir();
    base.map(|b| b.join("giantsrecomp"))
}

/// The shader cache is rebuilt by the game and belongs to the old build.
fn skipped(name: &std::ffi::OsStr) -> bool {
    name == "cache"
}

fn has_data(dir: &Path) -> bool {
    std::fs::read_dir(dir).is_ok_and(|rd| rd.flatten().any(|e| !skipped(&e.file_name())))
}

/// The old folder to offer, when it holds data and the profile's userdata has none yet.
pub fn offer(old: Option<PathBuf>, userdata: &Path) -> Option<PathBuf> {
    old.filter(|o| has_data(o) && !has_data(userdata))
}

/// Copies the old folder into the profile's userdata. Never moves or deletes old files, and never overwrites a
/// file that is already there. Returns the number of files copied.
pub fn copy(old: &Path, userdata: &Path) -> Result<u64, String> {
    fn walk(from: &Path, to: &Path, top: bool, n: &mut u64) -> std::io::Result<()> {
        std::fs::create_dir_all(to)?;
        for e in std::fs::read_dir(from)? {
            let e = e?;
            if top && skipped(&e.file_name()) {
                continue;
            }
            let dst = to.join(e.file_name());
            let ft = e.file_type()?;
            if ft.is_dir() {
                walk(&e.path(), &dst, false, n)?;
            } else if ft.is_file() {
                if copy_new(&mut std::fs::File::open(e.path())?, &dst)? {
                    *n += 1;
                }
            }
        }
        Ok(())
    }
    // userdata may not exist yet: resolve its deepest existing folder, then add the rest.
    let mut base = userdata.to_path_buf();
    let mut rest = vec![];
    while !base.exists() {
        let Some(name) = base.file_name().map(|n| n.to_owned()) else { break };
        rest.push(name);
        base.pop();
    }
    let resolved = base.canonicalize().map(|b| rest.iter().rev().fold(b, |p, n| p.join(n)));
    if let (Ok(o), Ok(u)) = (old.canonicalize(), resolved) {
        if u.starts_with(&o) {
            return Err(format!("The profile folder {} is inside {}; nothing was copied.", userdata.display(), old.display()));
        }
    }
    let mut n = 0;
    walk(old, userdata, true, &mut n).map_err(|e| format!("Could not copy {}: {e}", old.display()))?;
    Ok(n)
}

/// Copies into a new file; false when `dst` already exists. A failed copy removes `dst`,
/// or every later import would skip the cut-off file as already copied.
fn copy_new(src: &mut impl std::io::Read, dst: &Path) -> std::io::Result<bool> {
    // create_new never follows a link at the destination and never replaces a file.
    let mut out = match std::fs::OpenOptions::new().write(true).create_new(true).open(dst) {
        Ok(f) => f,
        Err(err) if err.kind() == std::io::ErrorKind::AlreadyExists => return Ok(false),
        Err(err) => return Err(err),
    };
    if let Err(err) = std::io::copy(src, &mut out) {
        drop(out);
        let _ = std::fs::remove_file(dst);
        return Err(err);
    }
    Ok(true)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn failed_copy_leaves_no_file() {
        /// Gives 10 bytes, then fails like a full disk.
        struct Breaks(usize);
        impl std::io::Read for Breaks {
            fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
                if self.0 >= 10 {
                    return Err(std::io::Error::other("disk full"));
                }
                let k = buf.len().min(10 - self.0);
                buf[..k].fill(1);
                self.0 += k;
                Ok(k)
            }
        }
        let dir = std::env::temp_dir().join(format!("gr-copy-new-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let dst = dir.join("save.dat");
        assert!(copy_new(&mut Breaks(0), &dst).is_err());
        assert!(!dst.exists(), "the cut-off file must be gone");
        assert!(copy_new(&mut &b"whole"[..], &dst).unwrap());
        assert!(!copy_new(&mut &b"again"[..], &dst).unwrap(), "an existing file stays");
        assert_eq!(std::fs::read(&dst).unwrap(), b"whole");
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn copies_old_saves_once() {
        let t = std::env::temp_dir().join(format!("gr-migrate-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&t);
        let (old, user) = (t.join("Documents/giantsrecomp"), t.join("profiles/default/userdata"));
        std::fs::create_dir_all(old.join("B13EBABEBABEBABE/584108A9")).unwrap();
        std::fs::create_dir_all(old.join("figures")).unwrap();
        std::fs::create_dir_all(old.join("cache/shaders")).unwrap();
        std::fs::write(old.join("B13EBABEBABEBABE/584108A9/save.dat"), b"save").unwrap();
        std::fs::write(old.join("figures/Spyro.sky"), b"fig").unwrap();
        std::fs::write(old.join("cache/shaders/x.bin"), b"cache").unwrap();
        std::fs::create_dir_all(&user).unwrap();

        assert_eq!(offer(Some(old.clone()), &user), Some(old.clone()));
        assert_eq!(copy(&old, &user).unwrap(), 2);
        assert_eq!(std::fs::read(user.join("B13EBABEBABEBABE/584108A9/save.dat")).unwrap(), b"save");
        assert_eq!(std::fs::read(user.join("figures/Spyro.sky")).unwrap(), b"fig");
        assert!(!user.join("cache").exists());
        // Copy, not move.
        assert!(old.join("figures/Spyro.sky").is_file());
        // Once the profile has data, there is nothing to offer, and a second copy keeps newer files.
        assert_eq!(offer(Some(old.clone()), &user), None);
        std::fs::write(user.join("figures/Spyro.sky"), b"newer").unwrap();
        assert_eq!(copy(&old, &user).unwrap(), 0);
        assert_eq!(std::fs::read(user.join("figures/Spyro.sky")).unwrap(), b"newer");
        // Only a cache, or no folder: nothing to offer.
        let only_cache = t.join("only-cache");
        std::fs::create_dir_all(only_cache.join("cache")).unwrap();
        assert_eq!(offer(Some(only_cache), &t.join("empty")), None);
        assert_eq!(offer(Some(t.join("missing")), &t.join("empty")), None);
        std::fs::remove_dir_all(&t).unwrap();
    }

    #[test]
    fn refuses_unsafe_targets() {
        let t = std::env::temp_dir().join(format!("gr-migrate-unsafe-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&t);
        let old = t.join("giantsrecomp");
        std::fs::create_dir_all(old.join("figures")).unwrap();
        std::fs::write(old.join("figures/Spyro.sky"), b"fig").unwrap();
        // A profile inside the old folder would copy into itself; nothing is created there.
        assert!(copy(&old, &old.join("profiles/default/userdata")).unwrap_err().contains("inside"));
        assert!(!old.join("profiles").exists());
        #[cfg(unix)]
        {
            // A dangling link at the destination is not followed.
            let user = t.join("userdata");
            std::fs::create_dir_all(user.join("figures")).unwrap();
            std::os::unix::fs::symlink(t.join("outside.sky"), user.join("figures/Spyro.sky")).unwrap();
            assert_eq!(copy(&old, &user).unwrap(), 0);
            assert!(!t.join("outside.sky").exists());
        }
        std::fs::remove_dir_all(&t).unwrap();
    }
}
