use crate::paths::Paths;
use crate::progress::Progress;
use std::path::{Path, PathBuf};
use std::process::Command;

const EXE: &str = if cfg!(windows) { ".exe" } else { "" };

pub fn profile_toml(paths: &Paths, profile: &str) -> PathBuf {
    paths.profile(profile).join("giantsrecomp.toml")
}

fn modified(p: &Path) -> Option<std::time::SystemTime> {
    std::fs::metadata(p).and_then(|m| m.modified()).ok()
}

/// Makes the profile's settings file exist, seeded from the version's template.
pub fn ensure_profile(paths: &Paths, profile: &str, version: Option<&str>) -> Result<PathBuf, String> {
    let dir = paths.profile(profile);
    std::fs::create_dir_all(dir.join("userdata")).map_err(|e| e.to_string())?;
    let toml = profile_toml(paths, profile);
    if !toml.exists() {
        if let Some(v) = version {
            let example = paths.version(v).join("giantsrecomp.toml.example");
            if example.is_file() {
                std::fs::copy(example, &toml).map_err(|e| e.to_string())?;
            }
        }
    }
    Ok(toml)
}

/// The game reads and writes giantsrecomp.toml next to its binary (with an atomic rename, so no
/// symlink). The profile keeps the real copy; it goes in before Play and comes back after.
fn copy_settings_in(paths: &Paths, profile: &str, version: &str) -> Result<(), String> {
    let prof = profile_toml(paths, profile);
    let game = paths.version(version).join("giantsrecomp.toml");
    // Names the profile the game copy belongs to, so a switch of profile never takes another one's settings.
    let owner = paths.version(version).join("giantsrecomp.toml.profile");
    // The launcher may have been closed while the game ran: a newer game copy of this profile wins.
    if let (Some(g), Some(p)) = (modified(&game), modified(&prof)) {
        if g > p && std::fs::read_to_string(&owner).is_ok_and(|o| o == profile) {
            std::fs::copy(&game, &prof).map_err(|e| e.to_string())?;
        }
    }
    if prof.is_file() {
        std::fs::copy(&prof, &game).map_err(|e| e.to_string())?;
    } else {
        let _ = std::fs::remove_file(&game);
    }
    std::fs::write(&owner, profile).map_err(|e| e.to_string())?;
    Ok(())
}

fn copy_settings_back(paths: &Paths, profile: &str, version: &str) -> Result<(), String> {
    let game = paths.version(version).join("giantsrecomp.toml");
    if game.is_file() {
        std::fs::copy(&game, profile_toml(paths, profile)).map_err(|e| e.to_string())?;
    }
    Ok(())
}

/// Starts the game and waits for it to exit.
pub fn play(paths: &Paths, profile: &str, version: &str, progress: &Progress) -> Result<(), String> {
    ensure_profile(paths, profile, Some(version))?;
    copy_settings_in(paths, profile, version)?;
    let dir = paths.version(version);
    let exe = dir.join(format!("giantsrecompiled{EXE}"));
    // Test runs can start the game through a wrapper (the harness's game-slot lock).
    let mut cmd = match std::env::var("GIANTSRECOMP_GAME_WRAPPER") {
        Ok(w) if !w.is_empty() => {
            let mut c = Command::new(w);
            c.arg(&exe);
            c
        }
        _ => Command::new(&exe),
    };
    cmd.current_dir(&dir)
        .arg(format!("--game_data_root={}", paths.game().display()))
        .arg(format!("--user_data_root={}", paths.profile(profile).join("userdata").display()));
    // Test runs pass extra game options (headless shots, a timed exit) through the environment.
    if let Ok(extra) = std::env::var("GIANTSRECOMP_GAME_ARGS") {
        cmd.args(extra.split_whitespace());
    }
    progress.log(format!("> {cmd:?}"));
    progress.set(0.0, format!("Version {version} is running. Saves and settings copy back when you close the game."));
    let status = cmd.status().map_err(|e| format!("Could not start {}: {e}", exe.display()));
    let back = copy_settings_back(paths, profile, version);
    let status = status?;
    back?;
    progress.log(format!("The game exited ({status})"));
    if status.success() { Ok(()) } else { Err(format!("The game exited with {status}. See {}", paths.profile(profile).join("userdata").display())) }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn write(p: &Path, s: &str) {
        std::thread::sleep(std::time::Duration::from_millis(20));
        std::fs::write(p, s).unwrap();
    }

    #[test]
    fn settings_stay_in_their_profile() {
        let root = std::env::temp_dir().join(format!("gr-settings-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let paths = Paths { root: root.clone(), portable: false };
        let game = paths.version("v1").join("giantsrecomp.toml");
        std::fs::create_dir_all(game.parent().unwrap()).unwrap();
        for p in ["a", "b"] {
            ensure_profile(&paths, p, None).unwrap();
        }
        write(&profile_toml(&paths, "b"), "vsync = true\n");
        write(&profile_toml(&paths, "a"), "vsync = true\n");

        // Play a: the game's menu changes a setting, which comes back to a.
        copy_settings_in(&paths, "a", "v1").unwrap();
        write(&game, "vsync = false\n");
        copy_settings_back(&paths, "a", "v1").unwrap();
        assert_eq!(std::fs::read_to_string(profile_toml(&paths, "a")).unwrap(), "vsync = false\n");

        // Play b: a's change must not reach b.
        copy_settings_in(&paths, "b", "v1").unwrap();
        assert_eq!(std::fs::read_to_string(profile_toml(&paths, "b")).unwrap(), "vsync = true\n");
        assert_eq!(std::fs::read_to_string(&game).unwrap(), "vsync = true\n");

        // The launcher closed while b ran: b's change comes back on b's next Play.
        write(&game, "vsync = 2\n");
        copy_settings_in(&paths, "b", "v1").unwrap();
        assert_eq!(std::fs::read_to_string(profile_toml(&paths, "b")).unwrap(), "vsync = 2\n");
        let _ = std::fs::remove_dir_all(&root);
    }
}
