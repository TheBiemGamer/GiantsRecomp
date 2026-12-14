use crate::config::Channel;
use crate::paths::Paths;
use crate::progress::Progress;
use serde::Deserialize;
use std::collections::HashMap;
use std::path::PathBuf;

const GITHUB_REPO: &str = "TheBiemGamer/GiantsRecomp";

pub const TARGET: &str = if cfg!(windows) { "windows-x64" } else { "linux-x64" };

/// release.json, one per release tag.
#[derive(Clone, Debug, Deserialize)]
pub struct ReleaseInfo {
    pub version: String,
    pub kits: HashMap<String, String>,
    #[serde(default)]
    pub launcher: HashMap<String, String>,
}

#[derive(Clone, Debug)]
pub struct Release {
    pub info: ReleaseInfo,
    base: String,
    sums: HashMap<String, String>,
}

/// Where releases come from: GitHub, or a folder with stable/, nightly/ and main/ (for tests and mirrors).
fn channel_base(channel: Channel) -> Result<String, String> {
    if let Ok(base) = std::env::var("GIANTSRECOMP_RELEASES") {
        let dir = match channel {
            Channel::Stable => "stable",
            Channel::Nightly => "nightly",
            Channel::Main => "main",
        };
        return Ok(format!("{}/{dir}", base.trim_end_matches('/')));
    }
    let tag = match channel {
        Channel::Stable => {
            let json = crate::net::get_text(&format!("https://api.github.com/repos/{GITHUB_REPO}/releases?per_page=50"))?;
            newest_stable_tag(&json)?
        }
        Channel::Nightly => "nightly".into(),
        Channel::Main => "main-latest".into(),
    };
    Ok(format!("https://github.com/{GITHUB_REPO}/releases/download/{tag}"))
}

/// The newest published, non-prerelease release that has a release.json. releases/latest is not used:
/// it is 404 while only prereleases exist, and it can point at an old installer release without a release.json.
fn newest_stable_tag(json: &str) -> Result<String, String> {
    let list: Vec<serde_json::Value> = serde_json::from_str(json).map_err(|e| format!("GitHub releases: {e}"))?;
    list.iter()
        .filter(|r| r["draft"] == false && r["prerelease"] == false)
        .filter(|r| r["assets"].as_array().is_some_and(|a| a.iter().any(|x| x["name"] == "release.json")))
        .find_map(|r| r["tag_name"].as_str().map(str::to_string))
        .ok_or_else(|| "There is no Stable release yet. Choose the Nightly or Main channel in Settings › Updates.".into())
}

impl Release {
    pub fn fetch(channel: Channel) -> Result<Release, String> {
        let base = channel_base(channel)?;
        let info: ReleaseInfo = serde_json::from_str(&crate::net::get_text(&format!("{base}/release.json"))?)
            .map_err(|e| format!("release.json: {e}"))?;
        // The version and asset names become paths under the launcher root, and release.json has no checksum.
        for name in std::iter::once(&info.version).chain(info.kits.values()).chain(info.launcher.values()) {
            if !safe_name(name) {
                return Err(format!("release.json has an unsafe name: {name:?}"));
            }
        }
        let mut sums = HashMap::new();
        for line in crate::net::get_text(&format!("{base}/SHA256SUMS"))?.lines() {
            let mut it = line.split_whitespace();
            if let (Some(h), Some(f)) = (it.next(), it.next()) {
                sums.insert(f.trim_start_matches('*').to_string(), h.to_lowercase());
            }
        }
        Ok(Release { info, base, sums })
    }

    fn asset(&self, file: &str) -> Result<(String, String), String> {
        let sha = self.sums.get(file).ok_or_else(|| format!("SHA256SUMS has no entry for {file}"))?;
        Ok((format!("{}/{file}", self.base), sha.clone()))
    }

    /// Downloads this release's kit for this platform into cache/downloads.
    pub fn download_kit(&self, paths: &Paths, progress: &Progress) -> Result<PathBuf, String> {
        let file = self.info.kits.get(TARGET).ok_or_else(|| format!("Release {} has no {TARGET} kit", self.info.version))?;
        let (url, sha) = self.asset(file)?;
        let dest = paths.downloads().join(file);
        crate::net::download(&url, &dest, &sha, progress)?;
        Ok(dest)
    }

    /// Downloads the new launcher next to the running one. It takes effect on the next start.
    pub fn download_launcher(&self, paths: &Paths, progress: &Progress) -> Result<Option<PathBuf>, String> {
        let Some(file) = self.info.launcher.get(TARGET) else { return Ok(None) };
        let Some(current) = crate::paths::launcher_file() else { return Ok(None) };
        let (url, sha) = self.asset(file)?;
        if crate::disc::sha256_file(&current).map(|h| h.eq_ignore_ascii_case(&sha)).unwrap_or(false) {
            return Ok(None);
        }
        let dest = paths.downloads().join(file);
        crate::net::download(&url, &dest, &sha, progress)?;
        replace_running_launcher(&current, &dest)?;
        Ok(Some(current))
    }
}

/// A plain file or folder name: letters, digits and `._+-`, not starting with a dot.
pub fn safe_name(s: &str) -> bool {
    // Windows drops a trailing dot and maps CON, NUL, COM1 and the like (with any extension) to devices.
    let stem = s.split('.').next().unwrap_or("").to_ascii_uppercase();
    let reserved = ["CON", "PRN", "AUX", "NUL"].contains(&stem.as_str())
        || (stem.len() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && matches!(stem.as_bytes()[3], b'1'..=b'9'));
    !s.is_empty() && !s.starts_with('.') && !s.ends_with('.') && !reserved && s.chars().all(|c| c.is_ascii_alphanumeric() || "._+-".contains(c))
}

/// Linux keeps a running file open after a rename; Windows lets a running .exe be renamed aside.
fn replace_running_launcher(current: &std::path::Path, new: &std::path::Path) -> Result<(), String> {
    let staged = current.with_extension("new");
    std::fs::copy(new, &staged).map_err(|e| e.to_string())?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        std::fs::set_permissions(&staged, std::fs::Permissions::from_mode(0o755)).map_err(|e| e.to_string())?;
    }
    #[cfg(windows)]
    {
        let old = current.with_extension("old.exe");
        let _ = std::fs::remove_file(&old);
        std::fs::rename(current, &old).map_err(|e| e.to_string())?;
        if let Err(e) = std::fs::rename(&staged, current) {
            let _ = std::fs::rename(&old, current);
            return Err(e.to_string());
        }
    }
    #[cfg(unix)]
    std::fs::rename(&staged, current).map_err(|e| e.to_string())?;
    let _ = std::fs::remove_file(new);
    Ok(())
}

/// Compares dotted versions ("0.3.10" > "0.3.9"); a rolling build compares by its full string.
pub fn is_newer(candidate: &str, installed: Option<&str>) -> bool {
    let Some(installed) = installed else { return true };
    let parse = |s: &str| -> Option<Vec<u64>> { s.trim_start_matches('v').split(['.', '-', '+']).map(|p| p.parse().ok()).collect() };
    match (parse(candidate), parse(installed)) {
        (Some(a), Some(b)) => a > b,
        _ => candidate != installed,
    }
}

#[cfg(test)]
mod tests {
    use super::{newest_stable_tag, safe_name};

    #[test]
    fn stable_tag() {
        let rel = |tag: &str, draft: bool, pre: bool, asset: &str| {
            format!(r#"{{"tag_name":"{tag}","draft":{draft},"prerelease":{pre},"assets":[{{"name":"{asset}"}}]}}"#)
        };
        let list = |items: &[String]| format!("[{}]", items.join(","));
        // Newest first, as GitHub lists them.
        let json = list(&[
            rel("v0.3.0", true, false, "release.json"),
            rel("nightly", false, true, "release.json"),
            rel("v0.1-installer", false, false, "Setup.exe"),
            rel("v0.2.0", false, false, "release.json"),
            rel("v0.1.0", false, false, "release.json"),
        ]);
        assert_eq!(newest_stable_tag(&json).unwrap(), "v0.2.0");
        // Today's state: only the installer prerelease.
        assert!(newest_stable_tag(&list(&[rel("0.1", false, true, "GiantsRecomp-Setup.exe")])).unwrap_err().contains("no Stable release"));
        assert!(newest_stable_tag("[]").is_err());
        assert!(newest_stable_tag("{\"message\":\"Not Found\"}").is_err());
    }

    #[test]
    fn release_names() {
        for good in ["0.0.5", "1.2.3-rc1+g12ab", "giantsrecomp-kit-0.0.5-linux-x64.tar.gz", "GiantsRecomp-Launcher-x86_64.AppImage", "COM10", "console", "LPT0"] {
            assert!(safe_name(good), "{good}");
        }
        for bad in ["", ".", "..", "../..", "../x", "a/b", "a\\b", "/etc", "C:x", ".hidden", "a b", "x\0", "0.0.5.", "con", "NUL.tar.gz", "Com1", "lpt9.x", "aux"] {
            assert!(!safe_name(bad), "{bad:?}");
        }
    }
}
