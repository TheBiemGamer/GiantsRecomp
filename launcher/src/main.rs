#![cfg_attr(windows, windows_subsystem = "windows")]

mod art;
mod builder;
mod config;
mod disc;
mod game;
mod hw;
mod install;
mod jobs;
mod look;
mod migrate;
mod music;
mod net;
mod paths;
mod portal;
mod profiles;
mod progress;
mod release;
mod settings;
mod toolchain;
mod ui;

use config::Config;
use paths::Paths;
use progress::Progress;

fn main() -> std::process::ExitCode {
    // ring has no post-quantum key exchange yet; GitHub downloads do not need it.
    #[allow(deprecated)]
    let _ = rustls::crypto::ring::default_provider().install_default();
    let args: Vec<String> = std::env::args().skip(1).collect();
    match args.first().map(String::as_str) {
        // The Windows app list starts the launcher with this; the window opens on the uninstall dialog.
        Some("--uninstall") => run_window(true),
        Some("--headless") => match headless(&args[1..]) {
            Ok(()) => std::process::ExitCode::SUCCESS,
            Err(e) => {
                eprintln!("error: {e}");
                std::process::ExitCode::FAILURE
            }
        },
        Some("--help") => {
            println!("{HELP}");
            std::process::ExitCode::SUCCESS
        }
        _ => run_window(false),
    }
}

const HELP: &str = "GiantsRecomp launcher

Without options it opens the launcher window.

  --headless import <iso-or-folder>   check the disc and copy or extract the game files
  --headless import-saves             copy saves and figures from the version before the launcher
  --headless check                    hardware and disk-space checks
  --headless music                    convert the title themes from the game files to WAV
  --headless build                    download what is missing and build the channel's newest version
  --headless update                   back up saves, build the newest version, update the launcher file
  --headless play                     start the installed version
  --headless set <cvar> <value>       change one game setting in the current profile
  --headless channel <stable|nightly|main>
  --headless install | portable       per-user install with a menu entry, or portable mode
  --headless uninstall [--delete-profiles]
  --headless status                   print folders, channel and installed version";

fn run_window(uninstall: bool) -> std::process::ExitCode {
    #[cfg(unix)]
    progress::kill_build_on_signals();
    match ui::run(uninstall) {
        Ok(()) => std::process::ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("error: {e}");
            std::process::ExitCode::FAILURE
        }
    }
}

fn headless(args: &[String]) -> Result<(), String> {
    let paths = Paths::detect();
    paths.ensure().map_err(|e| e.to_string())?;
    let mut cfg = Config::load(&paths);
    let progress = Progress::with_log_file(&paths.logs().join("launcher.log"));
    #[cfg(unix)]
    progress::stop_on_signals();
    // SAFETY: no other thread runs yet.
    unsafe { std::env::set_var("GIANTSRECOMP_LAUNCHER_ECHO", "1") };
    let arg = |i: usize| args.get(i).cloned().ok_or_else(|| "missing argument; see --help".to_string());
    match args.first().map(String::as_str) {
        Some("import") => jobs::import_disc(&paths, &mut cfg, std::path::Path::new(&arg(1)?), &progress),
        Some("import-saves") => {
            let old = migrate::old_user_dir().filter(|d| d.is_dir()).ok_or("No saves from an older version found")?;
            let n = migrate::copy(&old, &paths.profile(&cfg.profile).join("userdata"))?;
            println!("copied {n} files from {}", old.display());
            cfg.old_saves_done = true;
            cfg.save(&paths)
        }
        Some("check") => {
            let tc = toolchain::Toolchain::for_paths(&paths);
            let need = hw::needed_gb(cfg.game_imported, tc.ready(), 8 << 30);
            let mut ok = true;
            for item in hw::check_all(&paths.root, need) {
                println!("{} {}: {}", if item.ok { "OK  " } else { "FAIL" }, item.name, item.detail);
                ok &= item.ok;
            }
            if ok { Ok(()) } else { Err("a check failed".into()) }
        }
        Some("music") => music::convert(&paths, &progress),
        Some("build") => jobs::build_latest(&paths, &mut cfg, &progress).map(|v| println!("built {v}")),
        Some("update") => match jobs::check_update(&cfg)? {
            Some(v) => jobs::update(&paths, &mut cfg, &progress).map(|_| println!("updated to {v}")),
            None => {
                println!("up to date ({})", cfg.installed_version.unwrap_or_default());
                Ok(())
            }
        },
        Some("play") => {
            let v = cfg.installed_version.clone().ok_or("nothing is built yet")?;
            game::play(&paths, &cfg.profile, &v, &progress)
        }
        Some("set") => {
            let (cvar, value) = (arg(1)?, arg(2)?);
            let def = settings::SETTINGS
                .iter()
                .find(|s| s.cvar == cvar)
                .ok_or_else(|| format!("{cvar} is not in the game's settings list"))?;
            let toml = game::ensure_profile(&paths, &cfg.profile, cfg.installed_version.as_deref())?;
            settings::save(&toml, def, &value).map_err(|e| e.to_string())
        }
        Some("channel") => {
            cfg.channel = match arg(1)?.as_str() {
                "stable" => config::Channel::Stable,
                "nightly" => config::Channel::Nightly,
                "main" => config::Channel::Main,
                other => return Err(format!("unknown channel {other}")),
            };
            cfg.save(&paths)
        }
        Some("install") => install::install_per_user(&paths).map(|p| println!("installed {}", p.display())),
        Some("portable") => install::make_portable().map(|p| println!("data goes to {}", p.display())),
        Some("uninstall") => {
            for kept in install::uninstall(&paths, args.iter().any(|a| a == "--delete-profiles"))?.0 {
                println!("kept {}", kept.display());
            }
            if let Some(note) = install::portal_rule_note() {
                println!("{note}");
            }
            Ok(())
        }
        Some("status") => {
            println!("root: {}{}", paths.root.display(), if paths.portable { " (portable)" } else { "" });
            println!("channel: {}", cfg.channel);
            println!("installed: {}", cfg.installed_version.as_deref().unwrap_or("none"));
            println!("game files: {}", if cfg.game_imported { "yes" } else { "no" });
            Ok(())
        }
        _ => Err("unknown command; see --help".into()),
    }
}
