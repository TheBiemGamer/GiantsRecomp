use crate::paths::Paths;
use std::path::{Path, PathBuf};

pub const APP_ID: &str = "giantsrecomp-launcher";

/// Where a per-user install keeps its own launcher copy.
pub fn installed_launcher(paths: &Paths) -> PathBuf {
    let name = if cfg!(windows) { "GiantsRecomp-Launcher.exe" } else { "GiantsRecomp-Launcher.AppImage" };
    paths.root.join("launcher").join(name)
}

#[cfg(not(windows))]
fn desktop_file() -> Option<PathBuf> {
    Some(dirs::data_dir()?.join("applications").join(format!("{APP_ID}.desktop")))
}

pub fn is_installed(paths: &Paths) -> bool {
    installed_launcher(paths).is_file()
}

/// Copies the launcher into the root folder and adds a menu entry. No admin rights needed.
pub fn install_per_user(paths: &Paths) -> Result<PathBuf, String> {
    let src = crate::paths::launcher_file().ok_or("Cannot find the launcher file")?;
    let dst = installed_launcher(paths);
    std::fs::create_dir_all(dst.parent().unwrap()).map_err(|e| e.to_string())?;
    if src != dst {
        std::fs::copy(&src, &dst).map_err(|e| format!("Could not copy the launcher: {e}"))?;
    }
    add_menu_entry(&dst)?;
    Ok(dst)
}

/// Portable mode: data lives in GiantsRecomp-data next to the launcher from the next start on.
pub fn make_portable() -> Result<PathBuf, String> {
    let dir = crate::paths::launcher_dir().ok_or("Cannot find the launcher folder")?;
    let marker = dir.join("portable.txt");
    std::fs::write(&marker, "GiantsRecomp keeps its data in the GiantsRecomp-data folder next to this file.\n")
        .map_err(|e| format!("{}: {e}", marker.display()))?;
    Ok(dir.join("GiantsRecomp-data"))
}

#[cfg(not(windows))]
fn add_menu_entry(exe: &Path) -> Result<(), String> {
    let file = desktop_file().ok_or("No applications folder")?;
    std::fs::create_dir_all(file.parent().unwrap()).map_err(|e| e.to_string())?;
    let text = format!(
        "[Desktop Entry]\nType=Application\nName=GiantsRecomp\nComment=Build and play Skylanders Giants from your own disc\nExec=\"{}\"\nIcon=applications-games\nTerminal=false\nCategories=Game;\n",
        exe.display()
    );
    std::fs::write(&file, text).map_err(|e| e.to_string())
}

/// A command without a console window flashing up.
#[cfg(windows)]
fn hidden(program: &str) -> std::process::Command {
    use std::os::windows::process::CommandExt;
    let mut c = std::process::Command::new(program);
    c.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
    c
}

#[cfg(windows)]
fn add_menu_entry(exe: &Path) -> Result<(), String> {
    // A Start menu shortcut needs COM; PowerShell's WScript.Shell does it without extra crates.
    let programs = dirs::data_dir().ok_or("No AppData folder")?.join("Microsoft\\Windows\\Start Menu\\Programs");
    let lnk = programs.join("GiantsRecomp.lnk");
    let script = format!(
        "$s=(New-Object -ComObject WScript.Shell).CreateShortcut('{}');$s.TargetPath='{}';$s.Save()",
        lnk.display().to_string().replace('\'', "''"),
        exe.display().to_string().replace('\'', "''")
    );
    let ok = hidden("powershell").args(["-NoProfile", "-Command", &script]).status().map(|s| s.success()).unwrap_or(false);
    if !ok {
        return Err("Could not create the Start menu shortcut".into());
    }
    let key = format!("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{APP_ID}");
    for (name, value) in [("DisplayName", "GiantsRecomp".to_string()), ("UninstallString", format!("\"{}\" --uninstall", exe.display()))] {
        let _ = hidden("reg").args(["add", &key, "/v", name, "/t", "REG_SZ", "/d", &value, "/f"]).status();
    }
    Ok(())
}

fn remove_menu_entry() {
    #[cfg(not(windows))]
    if let Some(f) = desktop_file() {
        let _ = std::fs::remove_file(f);
    }
    #[cfg(windows)]
    {
        if let Some(d) = dirs::data_dir() {
            let _ = std::fs::remove_file(d.join("Microsoft\\Windows\\Start Menu\\Programs\\GiantsRecomp.lnk"));
        }
        let key = format!("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{APP_ID}");
        let _ = hidden("reg").args(["delete", &key, "/f"]).status();
    }
}

/// The command that removes the portal access rule, when it is installed. Root owns the rule, so uninstall leaves it.
pub fn portal_rule_note() -> Option<String> {
    let installed = cfg!(target_os = "linux") && Path::new(crate::portal::RULE_PATH).exists();
    installed.then(|| format!("The portal access rule stays. To remove it: sudo rm {}", crate::portal::RULE_PATH))
}

/// Removes everything the launcher made. Profiles (saves and settings) stay unless `delete_profiles`.
/// Returns what stayed behind, and true when the launcher must exit now so its own file can go.
pub fn uninstall(paths: &Paths, delete_profiles: bool) -> Result<(Vec<PathBuf>, bool), String> {
    let mut errors = vec![];
    let mut remove = |p: PathBuf| {
        let r = if p.is_dir() { std::fs::remove_dir_all(&p) } else if p.exists() { std::fs::remove_file(&p) } else { Ok(()) };
        if let Err(e) = r {
            errors.push(format!("{}: {e}", p.display()));
        }
    };
    remove(paths.versions());
    remove(paths.game());
    remove(paths.music());
    remove(paths.cache());
    remove(paths.logs());
    remove(paths.save_backups());
    remove(paths.config());
    let launcher_dir = paths.root.join("launcher");
    // Windows cannot delete the running .exe, so a detached command removes it after this process exits.
    let scheduled = cfg!(windows) && crate::paths::launcher_file().is_some_and(|f| f.starts_with(&launcher_dir));
    if !scheduled {
        remove(launcher_dir.clone());
    }
    if delete_profiles {
        remove(paths.profiles());
        remove(paths.profile_backups());
    }
    let data = paths.root.join("data");
    if std::fs::read_dir(&data).map(|mut d| d.next().is_none()).unwrap_or(false) {
        let _ = std::fs::remove_dir(&data);
    }
    let _ = std::fs::remove_dir(&paths.root);
    if paths.portable {
        if let Some(dir) = crate::paths::launcher_dir() {
            let _ = std::fs::remove_file(dir.join("portable.txt"));
        }
    }
    if !errors.is_empty() {
        return Err(errors.join("\n"));
    }
    // Last: once started, the removal deletes the launcher folder whatever happens after.
    if scheduled {
        schedule_removal(&launcher_dir, &paths.root).map_err(|e| format!("{}: {e}", launcher_dir.display()))?;
    }
    // Only now: with files left, the Apps list entry must stay so the player can run uninstall again.
    remove_menu_entry();
    Ok(([paths.profiles(), paths.profile_backups()].into_iter().filter(|p| p.exists()).collect(), scheduled))
}

#[cfg(windows)]
fn schedule_removal(dir: &Path, root: &Path) -> Result<(), String> {
    use std::os::windows::process::CommandExt;
    let d = dir.display();
    // Retries for about 30 s: the exe stays locked until the launcher has exited.
    let line = format!("/C for /L %i in (1,1,30) do (if exist \"{d}\" (rmdir /s /q \"{d}\" & ping -n 2 127.0.0.1 >nul)) & rmdir \"{}\"", root.display());
    // DETACHED_PROCESS | CREATE_NO_WINDOW; raw_arg because cmd does not read Rust's argument quoting.
    // A cwd inside the launcher folder would keep rmdir from removing it.
    std::process::Command::new("cmd").current_dir(std::env::temp_dir()).raw_arg(line).creation_flags(0x0000_0008 | 0x0800_0000).spawn().map(drop).map_err(|e| format!("could not start the removal command: {e}"))
}

#[cfg(not(windows))]
fn schedule_removal(_: &Path, _: &Path) -> Result<(), String> {
    Ok(())
}

/// Copies every profile to save-backups/<unix time>/ before an update.
pub fn backup_profiles(paths: &Paths) -> Result<Option<PathBuf>, String> {
    if !paths.profiles().exists() {
        return Ok(None);
    }
    let stamp = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
    let dest = paths.save_backups().join(stamp.to_string());
    crate::paths::copy_tree(&paths.profiles(), &dest).map_err(|e| e.to_string())?;
    // Keep the five newest backups.
    if let Ok(rd) = std::fs::read_dir(paths.save_backups()) {
        let mut all: Vec<PathBuf> = rd.flatten().map(|e| e.path()).collect();
        all.sort();
        while all.len() > 5 {
            let _ = std::fs::remove_dir_all(all.remove(0));
        }
    }
    Ok(Some(dest))
}
