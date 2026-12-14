use crate::paths::Paths;
use serde::{Deserialize, Serialize};

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Channel {
    #[default]
    Stable,
    Nightly,
    Main,
}

impl Channel {
    pub const ALL: [Channel; 3] = [Channel::Stable, Channel::Nightly, Channel::Main];
}

impl std::fmt::Display for Channel {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(match self {
            Channel::Stable => "Stable",
            Channel::Nightly => "Nightly",
            Channel::Main => "Main",
        })
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum ThemeChoice {
    #[default]
    Dark,
    Light,
}

impl std::fmt::Display for ThemeChoice {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(match self {
            ThemeChoice::Dark => "Dark",
            ThemeChoice::Light => "Light",
        })
    }
}

/// launcher.toml in the root folder.
#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(default)]
pub struct Config {
    pub channel: Channel,
    pub theme: ThemeChoice,
    pub profile: String,
    /// Version folder under data/versions that Play starts.
    pub installed_version: Option<String>,
    /// Version that ran once without a crash; kept until the next update proves itself.
    pub previous_version: Option<String>,
    /// Where the disc came from, shown on the Disc step.
    pub disc_source: Option<String>,
    pub game_imported: bool,
    /// Title theme from the player's disc while the launcher is open.
    pub music: bool,
    /// 0.0 to 1.0.
    pub music_volume: f32,
    /// Unix time of the last Play.
    pub last_played: Option<u64>,
    /// The offer to copy saves from the version before the launcher was answered.
    pub old_saves_done: bool,
}

impl Default for Config {
    fn default() -> Config {
        Config {
            channel: Channel::default(),
            theme: ThemeChoice::default(),
            profile: String::new(),
            installed_version: None,
            previous_version: None,
            disc_source: None,
            game_imported: false,
            music: true,
            music_volume: 0.4,
            last_played: None,
            old_saves_done: false,
        }
    }
}

impl Config {
    pub fn load(paths: &Paths) -> Config {
        let mut c: Config = std::fs::read_to_string(paths.config()).ok().and_then(|t| toml::from_str(&t).ok()).unwrap_or_default();
        if c.profile.is_empty() {
            c.profile = "default".into();
        }
        c
    }

    pub fn save(&self, paths: &Paths) -> Result<(), String> {
        std::fs::create_dir_all(&paths.root).map_err(|e| e.to_string())?;
        let text = toml::to_string_pretty(self).map_err(|e| e.to_string())?;
        let tmp = paths.config().with_extension("toml.tmp");
        std::fs::write(&tmp, text).map_err(|e| e.to_string())?;
        std::fs::rename(tmp, paths.config()).map_err(|e| e.to_string())
    }
}
