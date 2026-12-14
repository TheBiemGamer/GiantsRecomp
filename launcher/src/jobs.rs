//! The launcher's long tasks. The window and the --headless commands call the same functions.

use crate::config::Config;
use crate::paths::Paths;
use crate::progress::Progress;
use crate::release::{is_newer, Release};
use crate::toolchain::Toolchain;
use std::time::Instant;

pub fn import_disc(paths: &Paths, cfg: &mut Config, source: &std::path::Path, progress: &Progress) -> Result<(), String> {
    paths.ensure().map_err(|e| e.to_string())?;
    progress.set(0.0, "Checking default.xex");
    let check = crate::disc::check(source)?;
    if !check.matches() {
        return Err(format!(
            "This default.xex is a different game version (SHA-256 {}). GiantsRecomp needs the one with SHA-256 {}.",
            check.xex_sha256,
            crate::disc::XEX_SHA256
        ));
    }
    progress.log(format!("default.xex verified ({})", check.xex_sha256));
    let start = Instant::now();
    crate::disc::import(&check, &paths.game(), progress)?;
    progress.log(format!("Game files ready in {:.0} s", start.elapsed().as_secs_f32()));
    cfg.disc_source = Some(source.display().to_string());
    cfg.game_imported = true;
    cfg.save(paths)
}

/// Downloads what is missing and builds the channel's newest version. Returns the version built.
pub fn build_latest(paths: &Paths, cfg: &mut Config, progress: &Progress) -> Result<String, String> {
    if !cfg.game_imported || !paths.game().join("default.xex").is_file() {
        return Err("Choose your game disc first.".into());
    }
    let start = Instant::now();
    progress.set(0.0, format!("Looking for the newest {} release", cfg.channel));
    let release = Release::fetch(cfg.channel)?;
    let version = release.info.version.clone();
    progress.log(format!("{} channel: version {version}", cfg.channel));

    let tc = Toolchain::for_paths(paths);
    let t = Instant::now();
    tc.install(paths, progress)?;
    progress.log(format!("Build tools ready after {:.0} s", t.elapsed().as_secs_f32()));
    progress.set(0.0, "Checking the C++ compiler");
    crate::hw::check_system_headers(&tc, &paths.cache().join("probe"))?;

    let kit = release.download_kit(paths, progress)?;
    let jobs = std::env::var("GIANTSRECOMP_BUILD_JOBS")
        .ok()
        .and_then(|j| j.parse().ok())
        .unwrap_or_else(|| crate::builder::default_jobs(crate::hw::ram_gb().unwrap_or(8)));
    progress.log(format!("Building version {version} with {jobs} jobs"));
    let t = Instant::now();
    crate::builder::build_version(paths, &tc, &kit, &version, jobs, progress)?;
    progress.log(format!("Build took {:.0} s", t.elapsed().as_secs_f32()));
    let _ = std::fs::remove_file(&kit);

    if cfg.installed_version.as_deref() != Some(version.as_str()) {
        cfg.previous_version = cfg.installed_version.take();
    }
    cfg.installed_version = Some(version.clone());
    cfg.save(paths)?;
    prune_versions(paths, cfg);
    crate::game::ensure_profile(paths, &cfg.profile, Some(&version))?;
    progress.log(format!("Done in {:.0} s", start.elapsed().as_secs_f32()));
    Ok(version)
}

/// Keeps the installed version and the one before it; removes older version folders.
fn prune_versions(paths: &Paths, cfg: &Config) {
    let keep = [cfg.installed_version.clone(), cfg.previous_version.clone()];
    if let Ok(rd) = std::fs::read_dir(paths.versions()) {
        for e in rd.flatten() {
            let name = e.file_name().to_string_lossy().to_string();
            if !keep.iter().flatten().any(|k| *k == name) {
                let _ = std::fs::remove_dir_all(e.path());
            }
        }
    }
}

/// The newest version on the channel, when it is newer than the installed one.
pub fn check_update(cfg: &Config) -> Result<Option<String>, String> {
    let r = Release::fetch(cfg.channel)?;
    Ok(is_newer(&r.info.version, cfg.installed_version.as_deref()).then_some(r.info.version))
}

/// Backs up profiles, builds the new version, then replaces the launcher file if the release has a new one.
pub fn update(paths: &Paths, cfg: &mut Config, progress: &Progress) -> Result<String, String> {
    if let Some(b) = crate::install::backup_profiles(paths)? {
        progress.log(format!("Saves and settings backed up to {}", b.display()));
    }
    let v = build_latest(paths, cfg, progress)?;
    let release = Release::fetch(cfg.channel)?;
    match release.download_launcher(paths, progress) {
        Ok(Some(p)) => progress.log(format!("New launcher saved to {}; it starts next time.", p.display())),
        Ok(None) => {}
        Err(e) => progress.log(format!("The launcher itself was not updated: {e}")),
    }
    Ok(v)
}
