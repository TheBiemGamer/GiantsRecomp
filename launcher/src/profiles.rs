//! Profile folders under data/profiles: create, rename, duplicate, delete and back up.
//! The folder name is the profile name, so every name must be a safe folder name on Windows and Linux.

use crate::paths::{Paths, copy_tree};
use std::path::{Path, PathBuf};

const MAX_LEN: usize = 40;

/// Every profile folder, sorted by name.
pub fn list(paths: &Paths) -> Vec<String> {
    let mut out: Vec<String> = std::fs::read_dir(paths.profiles())
        .map(|rd| rd.flatten().filter(|e| e.path().is_dir()).map(|e| e.file_name().to_string_lossy().to_string()).collect())
        .unwrap_or_default();
    out.sort_by_key(|n| n.to_lowercase());
    out
}

/// Checks a new name and returns it trimmed. `old` is the profile being renamed, which may keep its name in other case.
pub fn check_name(paths: &Paths, name: &str, old: Option<&str>) -> Result<String, String> {
    let name = name.trim();
    if name.is_empty() {
        return Err("Type a name for the profile.".into());
    }
    if name.chars().count() > MAX_LEN {
        return Err(format!("Use {MAX_LEN} characters or fewer."));
    }
    if let Some(c) = name.chars().find(|c| c.is_control() || "<>:\"/\\|?*".contains(*c)) {
        let c = if c.is_control() { "a control character".to_string() } else { format!("\"{c}\"") };
        return Err(format!("A name can't have {c} in it."));
    }
    if name.ends_with('.') || name.starts_with('.') {
        return Err("A name can't start or end with a dot.".into());
    }
    // Windows keeps these names for devices, also with an extension (con.txt).
    let stem = name.split('.').next().unwrap_or(name).trim_end().to_uppercase();
    let reserved = ["CON", "PRN", "AUX", "NUL"].contains(&stem.as_str())
        || ((stem.starts_with("COM") || stem.starts_with("LPT")) && stem.len() == 4 && stem.as_bytes()[3].is_ascii_digit());
    if reserved {
        return Err(format!("Windows keeps the name \"{name}\" for itself. Choose another name."));
    }
    // Windows folders ignore case, so "Kids" and "kids" are the same profile there.
    let taken = list(paths).into_iter().any(|n| n.eq_ignore_ascii_case(name) && Some(n.as_str()) != old);
    if taken {
        return Err(format!("There is already a profile called \"{name}\"."));
    }
    Ok(name.to_string())
}

/// Makes a new, empty profile. Its settings come from the installed version's template.
pub fn create(paths: &Paths, name: &str, version: Option<&str>) -> Result<String, String> {
    let name = check_name(paths, name, None)?;
    crate::game::ensure_profile(paths, &name, version)?;
    Ok(name)
}

pub fn rename(paths: &Paths, old: &str, new: &str) -> Result<String, String> {
    let new = check_name(paths, new, Some(old))?;
    std::fs::rename(paths.profile(old), paths.profile(&new)).map_err(|e| format!("Could not rename {old}: {e}"))?;
    Ok(new)
}

/// Copies a profile with its saves, figures and settings.
pub fn duplicate(paths: &Paths, from: &str, to: &str) -> Result<String, String> {
    let to = check_name(paths, to, None)?;
    let dst = paths.profile(&to);
    if let Err(e) = copy_tree(&paths.profile(from), &dst) {
        // A half copy would look like a whole profile.
        let _ = std::fs::remove_dir_all(&dst);
        return Err(format!("Could not copy {from}: {e}"));
    }
    Ok(to)
}

/// Copies the profile to profile-backups/<name> backup <date>. Returns the new folder.
pub fn backup(paths: &Paths, name: &str) -> Result<PathBuf, String> {
    let dst = free_slot(&paths.profile_backups(), &format!("{name} backup {}", today()));
    if let Err(e) = copy_tree(&paths.profile(name), &dst) {
        let _ = std::fs::remove_dir_all(&dst);
        return Err(format!("Could not back up {name}: {e}"));
    }
    Ok(dst)
}

/// Moves the profile to profile-backups/<name> deleted <date>, so it can come back. Returns the new folder.
pub fn delete(paths: &Paths, name: &str) -> Result<PathBuf, String> {
    let dst = free_slot(&paths.profile_backups(), &format!("{name} deleted {}", today()));
    std::fs::create_dir_all(paths.profile_backups()).map_err(|e| e.to_string())?;
    std::fs::rename(paths.profile(name), &dst).map_err(|e| format!("Could not delete {name}: {e}"))?;
    Ok(dst)
}

/// `base`, or `base (2)`, `base (3)`… when that folder exists.
fn free_slot(dir: &Path, base: &str) -> PathBuf {
    (1..).map(|i| dir.join(if i == 1 { base.to_string() } else { format!("{base} ({i})") })).find(|p| !p.exists()).unwrap()
}

/// YYYY-MM-DD.
// shortcut: UTC date, so a backup made near midnight may show the next or previous day; use local time if players report it.
fn today() -> String {
    let days = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs() / 86_400).unwrap_or(0) as i64;
    let (y, m, d) = civil(days);
    format!("{y:04}-{m:02}-{d:02}")
}

/// Days since 1970-01-01 to a calendar date (Howard Hinnant's civil_from_days).
fn civil(days: i64) -> (i64, u32, u32) {
    let z = days + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z.rem_euclid(146_097);
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = (doy - (153 * mp + 2) / 5 + 1) as u32;
    let m = if mp < 10 { mp + 3 } else { mp - 9 } as u32;
    (yoe + era * 400 + (m <= 2) as i64, m, d)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn root(tag: &str) -> Paths {
        let root = std::env::temp_dir().join(format!("gr-profiles-{tag}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let paths = Paths { root, portable: false };
        paths.ensure().unwrap();
        paths
    }

    fn save(paths: &Paths, name: &str) -> PathBuf {
        paths.profile(name).join("userdata/figures/Spyro.sky")
    }

    #[test]
    fn names() {
        let p = root("names");
        create(&p, "Kids", None).unwrap();
        for bad in ["", "   ", "a/b", "a\\b", "what?", "x:y", "tab\there", "CON", "nul.txt", "com1", "LPT9", "end.", ".hidden", &"x".repeat(41)] {
            assert!(check_name(&p, bad, None).is_err(), "{bad:?} must be refused");
        }
        assert!(check_name(&p, "kids", None).unwrap_err().contains("already"));
        assert_eq!(check_name(&p, "  Noah 2  ", None).unwrap(), "Noah 2");
        assert_eq!(check_name(&p, "Console", None).unwrap(), "Console");
        assert_eq!(check_name(&p, "COM10", None).unwrap(), "COM10");
        // Renaming to the same name in other case is allowed.
        assert_eq!(check_name(&p, "KIDS", Some("Kids")).unwrap(), "KIDS");
        std::fs::remove_dir_all(&p.root).unwrap();
    }

    #[test]
    fn create_rename_duplicate() {
        let p = root("ops");
        create(&p, "Noah", None).unwrap();
        assert!(p.profile("Noah").join("userdata").is_dir());
        std::fs::create_dir_all(save(&p, "Noah").parent().unwrap()).unwrap();
        std::fs::write(save(&p, "Noah"), b"fig").unwrap();

        assert_eq!(duplicate(&p, "Noah", "Copy").unwrap(), "Copy");
        assert_eq!(std::fs::read(save(&p, "Copy")).unwrap(), b"fig");
        assert!(duplicate(&p, "Noah", "copy").is_err());

        assert_eq!(rename(&p, "Copy", "Sam").unwrap(), "Sam");
        assert!(!p.profile("Copy").exists());
        assert_eq!(std::fs::read(save(&p, "Sam")).unwrap(), b"fig");
        assert!(rename(&p, "Sam", "noah").is_err(), "a taken name is refused");
        assert!(p.profile("Sam").is_dir());
        assert_eq!(list(&p), ["Noah", "Sam"]);
        std::fs::remove_dir_all(&p.root).unwrap();
    }

    #[test]
    fn delete_and_backup_keep_the_data() {
        let p = root("backup");
        create(&p, "Noah", None).unwrap();
        std::fs::create_dir_all(save(&p, "Noah").parent().unwrap()).unwrap();
        std::fs::write(save(&p, "Noah"), b"fig").unwrap();

        let b1 = backup(&p, "Noah").unwrap();
        let b2 = backup(&p, "Noah").unwrap();
        assert_ne!(b1, b2, "a second backup on one day gets its own folder");
        assert!(b2.file_name().unwrap().to_string_lossy().ends_with("(2)"));
        assert_eq!(std::fs::read(b1.join("userdata/figures/Spyro.sky")).unwrap(), b"fig");
        assert!(save(&p, "Noah").is_file(), "a backup leaves the profile alone");

        let gone = delete(&p, "Noah").unwrap();
        assert!(!p.profile("Noah").exists());
        assert!(gone.starts_with(p.profile_backups()));
        assert!(gone.file_name().unwrap().to_string_lossy().starts_with("Noah deleted "));
        assert_eq!(std::fs::read(gone.join("userdata/figures/Spyro.sky")).unwrap(), b"fig");
        assert!(list(&p).is_empty(), "backups are not profiles");
        assert!(delete(&p, "Noah").is_err());
        std::fs::remove_dir_all(&p.root).unwrap();
    }

    #[test]
    fn dates() {
        assert_eq!(civil(0), (1970, 1, 1));
        assert_eq!(civil(11_016), (2000, 2, 29));
        assert_eq!(civil(20_802), (2026, 12, 15));
    }
}
