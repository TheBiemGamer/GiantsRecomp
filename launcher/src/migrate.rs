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

/// Copies the old folder into the profile's userdata. Never moves or deletes, and never overwrites a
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
            } else if ft.is_file() && !dst.exists() {
                std::fs::copy(e.path(), &dst)?;
                *n += 1;
            }
        }
        Ok(())
    }
    let mut n = 0;
    walk(old, userdata, true, &mut n).map_err(|e| format!("Could not copy {}: {e}", old.display()))?;
    Ok(n)
}

#[cfg(test)]
mod tests {
    use super::*;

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
}
