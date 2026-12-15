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
    // The launcher may have been closed while the game ran: a newer game copy wins.
    if let (Some(g), Some(p)) = (modified(&game), modified(&prof)) {
        if g > p {
            std::fs::copy(&game, &prof).map_err(|e| e.to_string())?;
        }
    }
    if prof.is_file() {
        std::fs::copy(&prof, &game).map_err(|e| e.to_string())?;
    }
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
