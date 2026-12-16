//! Profile folders under data/profiles: create, rename, duplicate, delete, back up and restore.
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

/// One backup folder of a profile.
#[derive(Clone, Debug, PartialEq)]
pub struct Backup {
    pub folder: String,
    /// What the folder name says after the profile name, such as "backup 2026-12-16 (2)".
    pub label: String,
}

/// The profile's backups, newest first. Only folders that `backup` and `delete` named count, so a
/// profile called "Noah backup" does not take the backups of "Noah".
pub fn backups(paths: &Paths, name: &str) -> Vec<Backup> {
    let mut out: Vec<_> = std::fs::read_dir(paths.profile_backups())
        .map(|rd| rd.flatten().filter(|e| e.path().is_dir()).map(|e| e.file_name().to_string_lossy().to_string()).collect::<Vec<_>>())
        .unwrap_or_default()
        .into_iter()
        .filter_map(|folder| {
            let label = folder.strip_prefix(name)?.strip_prefix(' ')?.to_string();
            backup_label(&label).map(|key| (key, Backup { folder, label }))
        })
        .collect();
    out.sort_by(|a, b| b.0.cmp(&a.0));
    out.into_iter().map(|(_, b)| b).collect()
}

/// Sort key (date, number) of "backup|deleted YYYY-MM-DD[ (n)]", or None for any other name.
fn backup_label(label: &str) -> Option<(String, u32)> {
    let (kind, rest) = label.split_once(' ')?;
    if kind != "backup" && kind != "deleted" {
        return None;
    }
    let (date, n) = match rest.split_once(' ') {
        None => (rest, 1),
        Some((d, num)) => (d, num.strip_prefix('(')?.strip_suffix(')')?.parse().ok()?),
    };
    let b = date.as_bytes();
    let shape = b.len() == 10 && b.iter().enumerate().all(|(i, c)| if i == 4 || i == 7 { *c == b'-' } else { c.is_ascii_digit() });
    shape.then(|| (date.to_string(), n))
}

/// Puts a backup back in place of the profile. The profile is backed up first, so the restore can be
/// undone by restoring that backup. Returns the folder of that safety backup.
pub fn restore(paths: &Paths, name: &str, folder: &str) -> Result<PathBuf, String> {
    let src = paths.profile_backups().join(folder);
    if !backups(paths, name).iter().any(|b| b.folder == folder) {
        return Err(format!("\"{folder}\" is not a backup of {name}."));
    }
    let safety = backup(paths, name)?;
    // Copy next to the profile first, so a failed copy leaves the profile as it was.
    let tmp = paths.profile_backups().join(format!(".restoring {name}"));
    let old = paths.profile_backups().join(format!(".replaced {name}"));
    let _ = std::fs::remove_dir_all(&tmp);
    let _ = std::fs::remove_dir_all(&old);
    if let Err(e) = copy_tree(&src, &tmp) {
        let _ = std::fs::remove_dir_all(&tmp);
        return Err(format!("Could not restore {name}: {e}"));
    }
    let dst = paths.profile(name);
    std::fs::rename(&dst, &old).map_err(|e| format!("Could not restore {name}: {e}"))?;
    if let Err(e) = std::fs::rename(&tmp, &dst) {
        let _ = std::fs::rename(&old, &dst);
        return Err(format!("Could not restore {name}: {e}"));
    }
    let _ = std::fs::remove_dir_all(&old);
    Ok(safety)
}

/// `base`, or `base (2)`, `base (3)`… when that folder exists.
fn free_slot(dir: &Path, base: &str) -> PathBuf {
    (1..).map(|i| dir.join(if i == 1 { base.to_string() } else { format!("{base} ({i})") })).find(|p| !p.exists()).unwrap()
}

/// Today's local date as YYYY-MM-DD.
fn today() -> String {
    let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs() as i64).unwrap_or(0);
    date_at(now, local_offset(now))
}

/// The date at `secs` since 1970 UTC, `offset` seconds east of UTC.
fn date_at(secs: i64, offset: i64) -> String {
    let (y, m, d) = civil((secs + offset).div_euclid(86_400));
    format!("{y:04}-{m:02}-{d:02}")
}

/// Seconds east of UTC in the local time zone at `secs`, daylight saving included.
#[cfg(unix)]
fn local_offset(secs: i64) -> i64 {
    let t = secs as libc::time_t;
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    if unsafe { libc::localtime_r(&t, &mut tm) }.is_null() { 0 } else { tm.tm_gmtoff as i64 }
}

/// Seconds east of UTC now, from the local and UTC clocks; `secs` is now, so it is not needed.
#[cfg(windows)]
fn local_offset(_secs: i64) -> i64 {
    use windows_sys::Win32::System::SystemInformation::{GetLocalTime, GetSystemTime};
    let secs_of = |t: &windows_sys::Win32::Foundation::SYSTEMTIME| {
        days_from_civil(t.wYear as i64, t.wMonth as u32, t.wDay as u32) * 86_400 + t.wHour as i64 * 3600 + t.wMinute as i64 * 60 + t.wSecond as i64
    };
    let (mut local, mut utc) = unsafe { (std::mem::zeroed(), std::mem::zeroed()) };
    unsafe {
        GetLocalTime(&mut local);
        GetSystemTime(&mut utc);
    }
    // The two calls are microseconds apart; round to whole minutes so a tick between them does not count.
    ((secs_of(&local) - secs_of(&utc)) as f64 / 60.0).round() as i64 * 60
}

/// A calendar date to days since 1970-01-01 (Howard Hinnant's days_from_civil).
#[cfg(any(windows, test))]
fn days_from_civil(y: i64, m: u32, d: u32) -> i64 {
    let y = if m <= 2 { y - 1 } else { y };
    let era = y.div_euclid(400);
    let yoe = y.rem_euclid(400);
    let mp = (m as i64 + 9) % 12;
    let doy = (153 * mp + 2) / 5 + d as i64 - 1;
    let doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    era * 146_097 + doe - 719_468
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
    fn restore_can_be_undone() {
        let p = root("restore");
        create(&p, "Noah", None).unwrap();
        create(&p, "Noah backup", None).unwrap();
        std::fs::create_dir_all(save(&p, "Noah").parent().unwrap()).unwrap();
        std::fs::write(save(&p, "Noah"), b"old").unwrap();
        let old = folder(&backup(&p, "Noah").unwrap());
        std::fs::write(save(&p, "Noah"), b"new").unwrap();
        std::fs::write(p.profile("Noah").join("userdata/later.sav"), b"x").unwrap();
        // Not backups of Noah: another profile's backup, and a folder the launcher did not name.
        backup(&p, "Noah backup").unwrap();
        std::fs::create_dir_all(p.profile_backups().join("Noah old stuff")).unwrap();

        let list = backups(&p, "Noah");
        assert_eq!(list.iter().map(|b| b.folder.as_str()).collect::<Vec<_>>(), [old.as_str()]);
        assert!(restore(&p, "Noah", "Noah old stuff").is_err());
        let other = backups(&p, "Noah backup");
        assert_eq!(other.len(), 1);
        assert!(restore(&p, "Noah", &other[0].folder).is_err(), "the backup of \"Noah backup\" is not one of Noah");

        let safety = folder(&restore(&p, "Noah", &old).unwrap());
        assert_eq!(std::fs::read(save(&p, "Noah")).unwrap(), b"old");
        assert!(!p.profile("Noah").join("userdata/later.sav").exists(), "files made after the backup go");
        assert!(p.profile_backups().join(&old).is_dir(), "the backup stays");
        assert_eq!(backups(&p, "Noah")[0].folder, safety, "newest first");

        restore(&p, "Noah", &safety).unwrap();
        assert_eq!(std::fs::read(save(&p, "Noah")).unwrap(), b"new");
        assert!(p.profile("Noah").join("userdata/later.sav").is_file());
        assert_eq!(list_hidden(&p), 0, "no temporary folders stay");
        std::fs::remove_dir_all(&p.root).unwrap();
    }

    fn folder(b: &Path) -> String {
        b.file_name().unwrap().to_string_lossy().to_string()
    }

    fn list_hidden(p: &Paths) -> usize {
        std::fs::read_dir(p.profile_backups()).unwrap().flatten().filter(|e| e.file_name().to_string_lossy().starts_with('.')).count()
    }

    #[test]
    fn backup_names() {
        assert_eq!(backup_label("backup 2026-12-16"), Some(("2026-12-16".into(), 1)));
        assert_eq!(backup_label("deleted 2026-12-16 (12)"), Some(("2026-12-16".into(), 12)));
        for bad in ["backup", "backup 2026-12-1", "backup 2026/12/16", "backup 2026-12-16 2", "copy 2026-12-16", "backup 2026-12-16 (x)"] {
            assert_eq!(backup_label(bad), None, "{bad:?}");
        }
        // (10) sorts after (9).
        assert!(backup_label("backup 2026-12-16 (10)") > backup_label("backup 2026-12-16 (9)"));
    }

    #[test]
    fn dates() {
        assert_eq!(civil(0), (1970, 1, 1));
        assert_eq!(civil(11_016), (2000, 2, 29));
        assert_eq!(civil(20_802), (2026, 12, 15));
        for days in [0, 11_016, 20_802, -1, 100_000] {
            let (y, m, d) = civil(days);
            assert_eq!(days_from_civil(y, m, d), days);
        }
        // 2026-12-15 23:30 UTC is already the 16th in Amsterdam (+1) and still the 15th in New York (-5).
        let late = 20_802 * 86_400 + 23 * 3600 + 1800;
        assert_eq!(date_at(late, 0), "2026-12-15");
        assert_eq!(date_at(late, 3600), "2026-12-16");
        assert_eq!(date_at(20_803 * 86_400 + 1800, -5 * 3600), "2026-12-15");
    }

    #[cfg(unix)]
    #[test]
    fn today_is_the_local_date() {
        // The system's date command uses the local time zone, as the backup names must.
        let out = std::process::Command::new("date").arg("+%Y-%m-%d").output().unwrap();
        let want = String::from_utf8(out.stdout).unwrap();
        assert_eq!(today(), want.trim());
    }
}
