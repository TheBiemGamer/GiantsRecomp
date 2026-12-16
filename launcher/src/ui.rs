use crate::config::{Channel, Config, ThemeChoice};
use crate::look::{self, BOLD, DISPLAY, Pal, XBOLD, ic, icon};
use crate::paths::Paths;
use crate::portal::State as Portal;
use crate::progress::{Progress, Snapshot};
use crate::settings::{self, SETTINGS};
use crate::toolchain::Toolchain;
use crate::{hw, music};
use iced::widget::{Space, button, checkbox, column, container, image, pick_list, progress_bar, row, scrollable, slider, stack, text, text_input, toggler};
use iced::{Alignment, Border, Color, Element, Length, Padding, Subscription, Task, Theme};
use std::collections::HashMap;
use std::path::PathBuf;
use std::time::{Duration, Instant};

const PLAIN_ICON: &[u8] = include_bytes!("../packaging/giantsrecomp-launcher.png");

pub fn run(start_on_uninstall: bool) -> Result<(), String> {
    let mut app = iced::application(move || App::boot(start_on_uninstall), App::update, App::view)
        .title("GiantsRecomp")
        .theme(App::theme)
        .subscription(App::subscription)
        .window(iced::window::Settings {
            size: iced::Size::new(1280.0, 800.0),
            min_size: Some(iced::Size::new(1180.0, 760.0)),
            icon: iced::window::icon::from_file_data(PLAIN_ICON, None).ok(),
            ..Default::default()
        })
        .default_font(look::BODY);
    for f in look::FONTS {
        app = app.font(f);
    }
    app.run().map_err(|e| e.to_string())
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Step {
    Welcome,
    Disc,
    Check,
    Build,
    Done,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Section {
    Game(&'static str),
    Updates,
    Portal,
    Music,
    Folders,
    About,
    Remove,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Screen {
    Setup(Step),
    Home,
    Profiles,
    Settings(Section),
}

/// The form open on the Profiles screen.
#[derive(Clone, Copy, Debug, PartialEq)]
enum Edit {
    New,
    Rename,
    Duplicate,
    Delete,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum JobKind {
    Import,
    Build,
    Update,
    Play,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Place {
    Install,
    Portable,
}

struct Job {
    kind: JobKind,
    progress: Progress,
    snap: Snapshot,
}

#[derive(Debug, Clone)]
enum Message {
    Go(Screen),
    Place(Place),
    GetStarted,
    PickIso,
    PickFolder,
    Picked(Option<PathBuf>),
    Recheck,
    Build,
    Update,
    Play,
    PlayAfterBuild(bool),
    Cancel,
    Tick,
    SetSetting(usize, String),
    Profile(String),
    PickProfile(String),
    EditProfile(Option<Edit>),
    ProfileName(String),
    SaveProfile,
    BackupProfile,
    /// Opens or closes the question before a backup goes back in place of the profile.
    AskRestore(Option<String>),
    RestoreProfile,
    Channel(Channel),
    Theme(ThemeChoice),
    Music(bool),
    Volume(f32),
    Track(TrackChoice),
    NextTrack,
    MusicReady(Result<(), String>),
    ConvertMusic,
    InstallUser,
    MakePortable,
    Open(PathBuf),
    Copy(String),
    DeleteProfiles(bool),
    Uninstall,
    ConfirmUninstall,
    CancelUninstall,
    CheckUpdates,
    UpdateChecked(Result<Option<String>, String>),
    AllowPortal,
    PortalDone(Result<(), String>),
    Shot(String, iced::window::Screenshot),
    CopyOldSaves,
    SkipOldSaves,
    OldSavesCopied(Result<u64, String>),
}

type El<'a> = Element<'a, Message>;

const REPO_URL: &str = "https://github.com/TheBiemGamer/GiantsRecomp";
const TSAPZ_URL: &str = "https://github.com/tsapZ/GiantsRecomp";

/// A menu track for the picker: saved by id, shown by name.
#[derive(Debug, Clone, Copy, PartialEq)]
struct TrackChoice(&'static str);

impl std::fmt::Display for TrackChoice {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(if self.0 == music::SHUFFLE { "Shuffle" } else { music::track(self.0).name })
    }
}

/// Drives the window through every screen and saves a screenshot of each (for tests and docs).
struct Autopilot {
    disc: PathBuf,
    shots: PathBuf,
    stage: usize,
    waiting: bool,
    started: Instant,
    pending: Option<(String, Instant)>,
}

struct App {
    paths: Paths,
    cfg: Config,
    screen: Screen,
    values: HashMap<String, String>,
    checks: Vec<hw::Item>,
    job: Option<Job>,
    /// The last job that failed, kept for the error view.
    failed: Option<(JobKind, Snapshot)>,
    message: Option<(bool, String)>,
    update_available: Option<String>,
    confirm_uninstall: bool,
    delete_profiles: bool,
    uninstalled: bool,
    place: Option<Place>,
    play_after_build: bool,
    hero: Option<image::Handle>,
    icon: Option<image::Handle>,
    backs: [image::Handle; 2],
    /// The GitHub mark for the sky (light, dark), then for panels (light, dark).
    github: [image::Handle; 4],
    /// The "next track" sign for the light and dark music chip.
    skip: [image::Handle; 2],
    /// Track ids in the order given to the music thread for shuffle.
    shuffle_ids: Vec<&'static str>,
    tc_ready: bool,
    /// None where no access rule is needed (Windows).
    portal: Option<Portal>,
    music: music::Music,
    music_playing: bool,
    music_busy: bool,
    music_error: Option<String>,
    autopilot: Option<Autopilot>,
    /// Saves from the version before the launcher, offered once.
    old_saves: Option<PathBuf>,
    /// The profile shown on the Profiles screen, and its open form with the typed name.
    picked: String,
    edit: Option<Edit>,
    name_input: String,
    /// The backup folder waiting for "Restore" to be confirmed.
    restore: Option<String>,
}

fn first_page() -> &'static str {
    settings::pages().first().copied().unwrap_or("kGeneral")
}

impl App {
    fn boot(start_on_uninstall: bool) -> (App, Task<Message>) {
        let paths = Paths::detect();
        let _ = paths.ensure();
        let cfg = Config::load(&paths);
        let screen = if start_on_uninstall {
            Screen::Settings(Section::Remove)
        } else if cfg.installed_version.is_some() && cfg.game_imported {
            Screen::Home
        } else if cfg.game_imported {
            Screen::Setup(Step::Check)
        } else {
            Screen::Setup(Step::Welcome)
        };
        let place = (!paths.portable && !crate::install::is_installed(&paths)).then_some(Place::Install);
        let mut app = App {
            screen,
            values: HashMap::new(),
            checks: vec![],
            job: None,
            failed: None,
            message: None,
            update_available: None,
            confirm_uninstall: start_on_uninstall,
            delete_profiles: false,
            uninstalled: false,
            place,
            play_after_build: false,
            hero: None,
            icon: None,
            backs: [look::LIGHT, look::DARK].map(|p| image::Handle::from_rgba(1280, 800, look::backdrop(p, look::Backdrop::Ridges, 1280, 800))),
            skip: [look::LIGHT.text, look::DARK.text].map(|c| image::Handle::from_rgba(32, 32, look::skip_icon(c, 32))),
            shuffle_ids: vec![],
            github: [look::LIGHT.on_sky, look::DARK.on_sky, look::LIGHT.text, look::DARK.text].map(|c| image::Handle::from_rgba(40, 40, look::github_mark(c, 40))),
            tc_ready: Toolchain::for_paths(&paths).ready(),
            portal: None,
            music: music::Music::start(),
            music_playing: false,
            music_busy: false,
            music_error: None,
            autopilot: std::env::var_os("GIANTSRECOMP_AUTOPILOT").map(|d| Autopilot {
                disc: PathBuf::from(d),
                shots: std::env::var_os("GIANTSRECOMP_SHOTS").map(PathBuf::from).unwrap_or_else(|| PathBuf::from(".")),
                stage: 0,
                waiting: false,
                started: Instant::now(),
                pending: None,
            }),
            old_saves: None,
            picked: cfg.profile.clone(),
            edit: None,
            name_input: String::new(),
            restore: None,
            paths,
            cfg,
        };
        if !app.cfg.old_saves_done && app.autopilot.is_none() {
            app.old_saves = crate::migrate::offer(crate::migrate::old_user_dir(), &app.paths.profile(&app.cfg.profile).join("userdata"));
        }
        if app.autopilot.is_some() {
            // The test run must not add a menu entry or a portable.txt to the real system.
            app.place = None;
        }
        app.refresh_checks();
        app.reload_values();
        // The profiles tour needs no disc, and must not download the music tools or check for updates.
        if let Some(a) = app.autopilot.as_mut().filter(|a| a.disc.as_os_str() == "profiles") {
            a.stage = 30;
            return (app, Task::none());
        }
        let mut tasks = vec![app.load_art(), app.after_import()];
        if app.cfg.installed_version.is_some() {
            tasks.push(app.check_update_task());
        }
        (app, Task::batch(tasks))
    }

    fn pal(&self) -> Pal {
        if self.cfg.theme == ThemeChoice::Dark { look::DARK } else { look::LIGHT }
    }

    fn theme(&self) -> Theme {
        if self.cfg.theme == ThemeChoice::Dark { Theme::Dark } else { Theme::Light }
    }

    fn subscription(&self) -> Subscription<Message> {
        if self.job.is_some() || self.autopilot.is_some() {
            iced::time::every(Duration::from_millis(100)).map(|_| Message::Tick)
        } else if self.music_playing && self.shuffling() {
            // Shuffle moves on by itself; this keeps the track name in the header current.
            iced::time::every(Duration::from_secs(1)).map(|_| Message::Tick)
        } else {
            Subscription::none()
        }
    }

    /// The disc's art and icon, read from nxeart; the plain ones stay when it can't be read.
    fn load_art(&mut self) -> Task<Message> {
        let art = crate::art::load(&self.paths.game());
        self.hero = art.hero.map(image::Handle::from_bytes);
        self.icon = art.icon.clone().map(image::Handle::from_bytes);
        let Some(icon) = art.icon.and_then(|b| iced::window::icon::from_file_data(&b, None).ok()) else { return Task::none() };
        iced::window::latest().and_then(move |id| iced::window::set_icon(id, icon.clone()))
    }

    /// After the disc step: convert the menu music once, in the background.
    fn after_import(&mut self) -> Task<Message> {
        if !self.cfg.game_imported || self.music_busy {
            return Task::none();
        }
        if music::converted(&self.paths) {
            self.sync_music();
            return Task::none();
        }
        self.music_busy = true;
        let paths = self.paths.clone();
        Task::perform(
            async move { music::convert(&paths, &Progress::with_log_file(&paths.logs().join("launcher.log"))) },
            Message::MusicReady,
        )
    }

    fn shuffling(&self) -> bool {
        self.cfg.music_track == music::SHUFFLE
    }

    /// Ids of the tracks converted so far, in the Track list's order.
    fn ready_ids(&self) -> Vec<&'static str> {
        music::TRACKS.iter().map(|t| t.id).filter(|id| music::wav(&self.paths, id).is_file()).collect()
    }

    fn track_ready(&self) -> bool {
        if self.shuffling() { !self.ready_ids().is_empty() } else { music::wav(&self.paths, &self.cfg.music_track).is_file() }
    }

    /// The name of the track that plays now.
    fn track_name(&self) -> &'static str {
        if !self.shuffling() {
            return music::track(&self.cfg.music_track).name;
        }
        self.shuffle_ids.get(self.music.current()).map(|id| music::track(id).name).unwrap_or("Shuffle")
    }

    /// Plays the chosen track when it is on and ready, and stops it while the game runs.
    fn sync_music(&mut self) {
        let want = self.cfg.music && self.track_ready() && !self.job.as_ref().is_some_and(|j| j.kind == JobKind::Play);
        if want && !self.music_playing {
            self.music.volume(self.cfg.music_volume);
            if self.shuffling() {
                self.shuffle_ids = self.ready_ids();
                self.music.shuffle(self.shuffle_ids.iter().map(|id| music::wav(&self.paths, id)).collect());
            } else {
                self.music.play(music::wav(&self.paths, &self.cfg.music_track));
            }
        } else if !want && self.music_playing {
            self.music.stop();
        }
        self.music_playing = want;
    }

    fn check_update_task(&self) -> Task<Message> {
        let cfg = self.cfg.clone();
        Task::perform(async move { crate::jobs::check_update(&cfg) }, Message::UpdateChecked)
    }

    fn refresh_checks(&mut self) {
        self.tc_ready = Toolchain::for_paths(&self.paths).ready();
        let need = hw::needed_gb(self.cfg.game_imported, self.tc_ready, 8 << 30);
        self.checks = hw::check_all(&self.paths.root, need);
        if cfg!(target_os = "linux") && !matches!(self.portal, Some(Portal::Failed(_) | Portal::Working)) {
            self.portal = Some(crate::portal::detect());
        }
    }

    fn reload_values(&mut self) {
        self.values = settings::read_values(&crate::game::profile_toml(&self.paths, &self.cfg.profile));
    }

    fn save_cfg(&mut self) {
        if let Err(e) = self.cfg.save(&self.paths) {
            self.message = Some((false, format!("Could not save launcher.toml: {e}")));
        }
    }

    fn profiles(&self) -> Vec<String> {
        let mut out = crate::profiles::list(&self.paths);
        if !out.contains(&self.cfg.profile) {
            out.push(self.cfg.profile.clone());
            out.sort_by_key(|n| n.to_lowercase());
        }
        out
    }

    fn running(&self, kind: JobKind) -> Option<&Job> {
        self.job.as_ref().filter(|j| j.kind == kind)
    }

    fn start(&mut self, kind: JobKind) {
        if self.job.is_some() {
            return;
        }
        let progress = Progress::with_log_file(&self.paths.logs().join("launcher.log"));
        let (paths, mut cfg, p) = (self.paths.clone(), self.cfg.clone(), progress.clone());
        let disc = self.cfg.disc_source.clone();
        std::thread::spawn(move || {
            let r = match kind {
                JobKind::Import => crate::jobs::import_disc(&paths, &mut cfg, std::path::Path::new(&disc.unwrap_or_default()), &p),
                JobKind::Build => crate::jobs::build_latest(&paths, &mut cfg, &p).map(|_| ()),
                JobKind::Update => crate::jobs::update(&paths, &mut cfg, &p).map(|_| ()),
                JobKind::Play => match cfg.installed_version.clone() {
                    Some(v) => crate::game::play(&paths, &cfg.profile, &v, &p),
                    None => Err("Nothing is built yet.".into()),
                },
            };
            p.finish(r);
        });
        if kind == JobKind::Play {
            self.cfg.last_played = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).ok().map(|d| d.as_secs());
            self.save_cfg();
        }
        self.message = None;
        self.failed = None;
        self.job = Some(Job { kind, progress, snap: Snapshot::default() });
        self.sync_music();
    }

    fn finished(&mut self, kind: JobKind, snap: Snapshot, result: Result<(), String>) -> Task<Message> {
        // The job saved its own copy of the config; keep the music choice made meanwhile.
        let keep = (self.cfg.music, self.cfg.music_volume, self.cfg.theme, self.cfg.music_track.clone());
        self.cfg = Config::load(&self.paths);
        if (self.cfg.music, self.cfg.music_volume, self.cfg.theme, self.cfg.music_track.clone()) != keep {
            (self.cfg.music, self.cfg.music_volume, self.cfg.theme, self.cfg.music_track) = keep;
            self.save_cfg();
        }
        self.refresh_checks();
        self.reload_values();
        self.sync_music();
        match (result, kind) {
            (Ok(()), JobKind::Import) => return Task::batch([self.load_art(), self.after_import()]),
            (Ok(()), JobKind::Build | JobKind::Update) => {
                self.update_available = None;
                if self.screen == Screen::Setup(Step::Build) {
                    self.screen = Screen::Setup(Step::Done);
                    if self.play_after_build {
                        self.start(JobKind::Play);
                    }
                } else {
                    self.message = Some((true, format!("Version {} is ready to play.", self.cfg.installed_version.clone().unwrap_or_default())));
                }
            }
            (Ok(()), JobKind::Play) => self.message = Some((true, "The game closed. Settings and saves are in your profile.".into())),
            (Err(e), _) => {
                if !matches!(self.screen, Screen::Setup(_)) {
                    self.message = Some((false, e));
                }
                self.failed = Some((kind, snap));
            }
        }
        Task::none()
    }

    fn update(&mut self, message: Message) -> Task<Message> {
        match message {
            Message::Go(s) => {
                if let Screen::Settings(_) = s {
                    self.reload_values();
                }
                if matches!(s, Screen::Setup(Step::Check) | Screen::Settings(Section::Portal)) {
                    self.refresh_checks();
                }
                self.confirm_uninstall = false;
                self.message = None;
                if s == Screen::Profiles {
                    self.picked = self.cfg.profile.clone();
                    self.edit = None;
                }
                self.screen = s;
            }
            Message::Place(p) => self.place = Some(p),
            Message::GetStarted => {
                let r = match self.place {
                    Some(Place::Install) => crate::install::install_per_user(&self.paths).map(|_| ()),
                    Some(Place::Portable) => crate::install::make_portable().map(|_| ()),
                    None => Ok(()),
                };
                match r {
                    Ok(()) => self.screen = Screen::Setup(if self.cfg.game_imported { Step::Check } else { Step::Disc }),
                    Err(e) => self.message = Some((false, e)),
                }
            }
            Message::PickIso => {
                return Task::perform(
                    async {
                        rfd::AsyncFileDialog::new()
                            .set_title("Choose your Skylanders Giants disc image")
                            .add_filter("Disc image", &["iso", "xiso"])
                            .pick_file()
                            .await
                            .map(|f| f.path().to_path_buf())
                    },
                    Message::Picked,
                );
            }
            Message::PickFolder => {
                return Task::perform(
                    async { rfd::AsyncFileDialog::new().set_title("Choose the folder with default.xex").pick_folder().await.map(|f| f.path().to_path_buf()) },
                    Message::Picked,
                );
            }
            Message::Picked(Some(path)) => {
                if self.job.is_none() {
                    self.cfg.disc_source = Some(path.display().to_string());
                    self.start(JobKind::Import);
                }
            }
            Message::Picked(None) => {}
            Message::Recheck => {
                if let Some(Portal::Failed(_)) = self.portal {
                    self.portal = None;
                }
                self.refresh_checks();
            }
            Message::Build => {
                self.screen = Screen::Setup(Step::Build);
                self.start(JobKind::Build);
            }
            Message::Update => self.start(JobKind::Update),
            Message::Play => self.start(JobKind::Play),
            Message::PlayAfterBuild(b) => self.play_after_build = b,
            Message::Cancel => {
                if let Some(j) = &self.job {
                    j.progress.cancel();
                }
            }
            Message::Tick => {
                if let Some(job) = &mut self.job {
                    job.snap = job.progress.snapshot();
                    if let Some(result) = job.snap.finished.clone() {
                        let (kind, snap) = (job.kind, job.snap.clone());
                        self.job = None;
                        let t = self.finished(kind, snap, result);
                        return Task::batch([t, self.autopilot_step()]);
                    }
                    if job.kind == JobKind::Build && !self.tc_ready {
                        self.tc_ready = Toolchain::for_paths(&self.paths).ready();
                    }
                }
                return self.autopilot_step();
            }
            Message::SetSetting(i, value) => {
                // The game owns the settings file while it runs; edits now would be lost.
                if self.running(JobKind::Play).is_some() {
                    self.message = Some((false, "Settings are locked while the game runs. Change them in the game or after it closes.".into()));
                    return Task::none();
                }
                let def = &SETTINGS[i];
                match crate::game::ensure_profile(&self.paths, &self.cfg.profile, self.cfg.installed_version.as_deref())
                    .and_then(|toml| settings::save(&toml, def, &value).map_err(|e| e.to_string()))
                {
                    Ok(()) => {
                        self.values.insert(def.cvar.to_string(), value);
                    }
                    Err(e) => self.message = Some((false, format!("Could not save {}: {e}", def.plain_label()))),
                }
            }
            Message::Profile(name) => {
                if self.job.is_none() {
                    self.cfg.profile = name;
                    self.save_cfg();
                    self.reload_values();
                }
            }
            Message::PickProfile(name) => {
                self.picked = name;
                self.edit = None;
                self.restore = None;
                self.message = None;
            }
            Message::EditProfile(e) => {
                self.name_input = match e {
                    Some(Edit::Rename) => self.picked.clone(),
                    Some(Edit::Duplicate) => format!("{} copy", self.picked),
                    _ => String::new(),
                };
                self.edit = e;
                self.restore = None;
                self.message = None;
            }
            Message::ProfileName(t) => self.name_input = t,
            // The game and an update both use the profile folders while they run.
            Message::SaveProfile | Message::BackupProfile | Message::RestoreProfile if self.job.is_some() => {}
            Message::SaveProfile => {
                let (paths, old, typed) = (&self.paths, self.picked.clone(), self.name_input.clone());
                let r = match self.edit {
                    Some(Edit::New) => crate::profiles::create(paths, &typed, self.cfg.installed_version.as_deref()).map(|n| (n.clone(), format!("Profile {n} is ready."))),
                    Some(Edit::Rename) => crate::profiles::rename(paths, &old, &typed).map(|n| (n.clone(), format!("{old} is now called {n}."))),
                    Some(Edit::Duplicate) => crate::profiles::duplicate(paths, &old, &typed).map(|n| (n.clone(), format!("Copied {old} to {n}, with its saves and settings."))),
                    Some(Edit::Delete) if old == self.cfg.profile => Err("Choose another profile to play with first.".into()),
                    Some(Edit::Delete) => crate::profiles::delete(paths, &old).map(|b| {
                        (self.cfg.profile.clone(), format!("{old} was deleted. It is in the backup folder as \"{}\".", folder_name(&b)))
                    }),
                    None => return Task::none(),
                };
                match r {
                    Ok((name, m)) => {
                        if self.edit == Some(Edit::Rename) && old == self.cfg.profile {
                            self.cfg.profile = name.clone();
                            self.save_cfg();
                        }
                        self.picked = name;
                        self.edit = None;
                        self.message = Some((true, m));
                    }
                    Err(e) => self.message = Some((false, e)),
                }
            }
            Message::BackupProfile => {
                self.message = Some(match crate::profiles::backup(&self.paths, &self.picked) {
                    Ok(b) => (true, format!("Backed up. It is in the backup folder as \"{}\".", folder_name(&b))),
                    Err(e) => (false, e),
                });
            }
            Message::AskRestore(folder) => {
                self.restore = folder;
                self.edit = None;
                self.message = None;
            }
            Message::RestoreProfile => {
                let Some(folder) = self.restore.take() else { return Task::none() };
                self.message = Some(match crate::profiles::restore(&self.paths, &self.picked, &folder) {
                    Ok(b) => (true, format!("Restored \"{folder}\". The state before it is in the backup folder as \"{}\".", folder_name(&b))),
                    Err(e) => (false, e),
                });
                if self.picked == self.cfg.profile {
                    self.reload_values();
                }
            }
            Message::Channel(c) => {
                self.cfg.channel = c;
                self.save_cfg();
                self.update_available = None;
                if self.cfg.installed_version.is_some() {
                    return self.check_update_task();
                }
            }
            Message::Theme(t) => {
                self.cfg.theme = t;
                self.save_cfg();
            }
            Message::Music(on) => {
                self.cfg.music = on;
                self.save_cfg();
                self.sync_music();
            }
            Message::Volume(v) => {
                self.cfg.music_volume = v;
                self.music.volume(v);
                self.save_cfg();
            }
            Message::Track(t) => {
                self.cfg.music_track = t.0.to_string();
                self.save_cfg();
                self.music.stop();
                self.music_playing = false;
                self.sync_music();
            }
            Message::NextTrack => {
                if self.shuffling() {
                    self.music.next();
                } else {
                    // One track: move the choice to the next converted track and keep it.
                    let ids = self.ready_ids();
                    if let Some(i) = ids.iter().position(|id| *id == music::track(&self.cfg.music_track).id) {
                        return self.update(Message::Track(TrackChoice(ids[(i + 1) % ids.len()])));
                    }
                }
            }
            Message::ConvertMusic => return self.after_import(),
            Message::MusicReady(r) => {
                self.music_busy = false;
                self.music_error = r.err();
                self.sync_music();
            }
            Message::InstallUser => {
                self.message = Some(match crate::install::install_per_user(&self.paths) {
                    Ok(p) => (true, format!("Installed to {} with a menu entry.", p.display())),
                    Err(e) => (false, e),
                })
            }
            Message::MakePortable => {
                self.message = Some(match crate::install::make_portable() {
                    Ok(p) => (true, format!("Portable mode is on from the next start. Data will go to {}.", p.display())),
                    Err(e) => (false, e),
                })
            }
            Message::Open(path) => {
                let opener = if cfg!(windows) { "explorer" } else { "xdg-open" };
                let _ = std::process::Command::new(opener).arg(path).spawn();
            }
            Message::Copy(t) => return iced::clipboard::write(t),
            Message::CopyOldSaves => {
                let (Some(old), userdata) = (self.old_saves.clone(), self.paths.profile(&self.cfg.profile).join("userdata")) else { return Task::none() };
                return Task::perform(async move { crate::migrate::copy(&old, &userdata) }, Message::OldSavesCopied);
            }
            Message::SkipOldSaves => {
                self.old_saves = None;
                self.cfg.old_saves_done = true;
                self.save_cfg();
            }
            Message::OldSavesCopied(r) => {
                self.message = Some(match r {
                    Ok(n) => {
                        self.old_saves = None;
                        self.cfg.old_saves_done = true;
                        self.save_cfg();
                        (true, format!("Copied {n} files of saves and figures into profile {}.", self.cfg.profile))
                    }
                    Err(e) => (false, e),
                });
            }
            Message::DeleteProfiles(b) => self.delete_profiles = b,
            Message::Uninstall => self.confirm_uninstall = true,
            Message::CancelUninstall => self.confirm_uninstall = false,
            // A running vgmstream conversion would keep files open in data/music.
            Message::ConfirmUninstall if self.music_busy => {}
            Message::ConfirmUninstall => {
                self.music.stop_and_wait();
                self.music_playing = false;
                match crate::install::uninstall(&self.paths, self.delete_profiles) {
                    // The detached removal can only delete the launcher's own file once this window is gone.
                    Ok((_, true)) => return iced::exit(),
                    Ok((kept, false)) => {
                        self.uninstalled = true;
                        let note = if kept.is_empty() { String::new() } else { format!(" Your profiles stay in {}.", kept[0].display()) };
                        let note = match crate::install::portal_rule_note() {
                            Some(rule) => format!("{note} {rule}"),
                            None => note,
                        };
                        self.message = Some((true, format!("GiantsRecomp was removed.{note} You can close this window.")));
                    }
                    Err(e) => self.message = Some((false, format!("Some files could not be removed:\n{e}"))),
                }
                self.confirm_uninstall = false;
            }
            Message::CheckUpdates => return self.check_update_task(),
            Message::UpdateChecked(Ok(v)) => {
                if v.is_none() && matches!(self.screen, Screen::Settings(Section::Updates)) {
                    self.message = Some((true, format!("{} is the newest {} version.", self.cfg.installed_version.clone().unwrap_or_default(), self.cfg.channel)));
                }
                self.update_available = v;
            }
            Message::UpdateChecked(Err(e)) => {
                if matches!(self.screen, Screen::Settings(Section::Updates)) {
                    self.message = Some((false, format!("Could not check for updates: {e}")));
                }
            }
            Message::AllowPortal => {
                self.portal = Some(Portal::Working);
                let cache = self.paths.cache();
                return Task::perform(async move { crate::portal::allow(&cache) }, Message::PortalDone);
            }
            Message::PortalDone(r) => {
                self.portal = Some(match r {
                    Ok(()) => crate::portal::detect(),
                    Err(e) => Portal::Failed(e),
                });
            }
            Message::Shot(name, shot) => {
                if let Some(a) = &mut self.autopilot {
                    let _ = std::fs::create_dir_all(&a.shots);
                    let mut data = format!("P6\n{} {}\n255\n", shot.size.width, shot.size.height).into_bytes();
                    for px in shot.rgba.chunks_exact(4) {
                        data.extend_from_slice(&px[..3]);
                    }
                    let _ = std::fs::write(a.shots.join(format!("{name}.ppm")), data);
                    a.waiting = false;
                    a.stage += 1;
                }
            }
        }
        Task::none()
    }

    fn shot(&mut self, name: &str) -> Task<Message> {
        if let Some(a) = &mut self.autopilot {
            a.pending = Some((name.to_string(), Instant::now()));
        }
        Task::none()
    }

    /// One step of the autopilot per tick; each screenshot advances to the next stage.
    fn autopilot_step(&mut self) -> Task<Message> {
        let Some(a) = &mut self.autopilot else { return Task::none() };
        if a.waiting || a.started.elapsed() < Duration::from_secs(2) {
            return Task::none();
        }
        // A screenshot taken in the same update as a state change shows the previous frame, so wait for redraws.
        if let Some((name, at)) = a.pending.take() {
            if at.elapsed() < Duration::from_millis(900) {
                a.pending = Some((name, at));
                return Task::none();
            }
            a.waiting = true;
            return iced::window::latest().and_then(iced::window::screenshot).map(move |s| Message::Shot(name.clone(), s));
        }
        let stage = a.stage;
        let disc = a.disc.clone();
        let running = self.job.as_ref().map(|j| (j.kind, j.snap.fraction, j.snap.status.clone()));
        let failed = self.failed.is_some();
        let next = |app: &mut App| {
            if let Some(a) = &mut app.autopilot {
                a.stage += 1;
            }
        };
        let stop = |app: &mut App, name: &str| {
            let t = app.shot(name);
            app.autopilot.as_mut().unwrap().stage = 100;
            t
        };
        match stage {
            0 => return self.shot("01-welcome"),
            1 => {
                next(self);
                let _ = self.update(Message::GetStarted);
                return self.update(Message::Picked(Some(disc)));
            }
            2 => {
                if matches!(running, Some((JobKind::Import, f, _)) if f > 0.15) {
                    return self.shot("02-disc-importing");
                }
                if running.is_none() {
                    next(self);
                }
            }
            3 if running.is_none() => return if failed { stop(self, "03-disc-error") } else { self.shot("03-disc-ready") },
            4 => {
                next(self);
                return self.update(Message::Go(Screen::Setup(Step::Check)));
            }
            5 => return self.shot("04-pc-check"),
            6 => {
                next(self);
                return self.update(Message::Build);
            }
            7 => {
                if matches!(&running, Some((JobKind::Build, f, s)) if s.starts_with("Downloading") && *f > 0.2) {
                    return self.shot("05-tools-downloading");
                }
                if self.tc_ready || running.is_none() {
                    next(self);
                }
            }
            8 => {
                if matches!(&running, Some((JobKind::Build, f, s)) if s.starts_with("Compiling") && *f > 0.3) {
                    return self.shot("06-building");
                }
                if running.is_none() {
                    next(self);
                }
            }
            9 if running.is_none() => return if failed { stop(self, "07-build-failed") } else { self.shot("07-done") },
            10 => {
                next(self);
                return self.update(Message::Play);
            }
            11 => {
                if matches!(running, Some((JobKind::Play, _, _))) {
                    return self.shot("08-playing");
                }
                next(self);
            }
            12 if running.is_none() => {
                let _ = self.update(Message::Go(Screen::Home));
                return self.shot("09-home");
            }
            13 => {
                let _ = self.update(Message::Go(Screen::Settings(Section::Game(first_page()))));
                return self.shot("10-settings-game");
            }
            14 => {
                let _ = self.update(Message::Go(Screen::Settings(Section::Portal)));
                return self.shot("11-settings-portal");
            }
            15 => {
                let _ = self.update(Message::Go(Screen::Settings(Section::Music)));
                let _ = self.update(Message::Track(TrackChoice(music::SHUFFLE)));
                return self.shot("12-settings-music");
            }
            // The header chip after the arrow skipped to another shuffled track.
            16 => {
                let _ = self.update(Message::NextTrack);
                return self.shot("12b-music-next");
            }
            17 => {
                let _ = self.update(Message::Go(Screen::Settings(Section::About)));
                return self.shot("13-settings-about");
            }
            18 => {
                let _ = self.update(Message::Go(Screen::Settings(Section::Remove)));
                let _ = self.update(Message::Uninstall);
                return self.shot("14-settings-remove");
            }
            // GIANTSRECOMP_AUTOPILOT=profiles starts here, on Home with profiles "default" and "Kids".
            30 => {
                let _ = self.update(Message::Go(Screen::Profiles));
                return self.shot("launch3_01-profiles");
            }
            31 => {
                let _ = self.update(Message::PickProfile("Kids".into()));
                return self.shot("launch3_02-picked");
            }
            32 => {
                let _ = self.update(Message::EditProfile(Some(Edit::New)));
                let _ = self.update(Message::ProfileName("kids".into()));
                let _ = self.update(Message::SaveProfile);
                return self.shot("launch3_03-new-taken");
            }
            33 => {
                let _ = self.update(Message::ProfileName("Sam: 2".into()));
                let _ = self.update(Message::SaveProfile);
                return self.shot("launch3_04-new-bad-char");
            }
            34 => {
                let _ = self.update(Message::PickProfile("Kids".into()));
                let _ = self.update(Message::EditProfile(Some(Edit::Duplicate)));
                return self.shot("launch3_05-duplicate");
            }
            35 => {
                let _ = self.update(Message::SaveProfile);
                return self.shot("launch3_06-duplicated");
            }
            36 => {
                let _ = self.update(Message::EditProfile(Some(Edit::Delete)));
                return self.shot("launch3_07-delete");
            }
            37 => {
                let _ = self.update(Message::SaveProfile);
                return self.shot("launch3_08-deleted");
            }
            38 => {
                let _ = self.update(Message::PickProfile("Kids".into()));
                let _ = self.update(Message::BackupProfile);
                return self.shot("launch3_09-backed-up");
            }
            39 => {
                let _ = self.update(Message::Go(Screen::Home));
                return self.shot("launch3_10-home");
            }
            40 => {
                let _ = self.update(Message::Theme(ThemeChoice::Light));
                let _ = self.update(Message::Go(Screen::Profiles));
                let _ = self.update(Message::PickProfile("Kids".into()));
                return self.shot("launch3_11-profiles-light");
            }
            41 => {
                let Some(b) = crate::profiles::backups(&self.paths, "Kids").into_iter().next() else { return iced::exit() };
                let _ = self.update(Message::AskRestore(Some(b.folder)));
                return self.shot("launch4_01-restore-ask");
            }
            42 => {
                let _ = self.update(Message::RestoreProfile);
                return self.shot("launch4_02-restored");
            }
            19 | 43 | 101.. => return iced::exit(),
            100 => next(self),
            _ => {}
        }
        Task::none()
    }

    fn view(&self) -> El<'_> {
        let p = self.pal();
        let body = match self.screen {
            Screen::Setup(step) => self.setup(p, step),
            Screen::Home => self.home(p),
            Screen::Profiles => self.profiles_screen(p),
            Screen::Settings(s) => self.settings(p, s),
        };
        let page = column![self.top_bar(p), body].height(Length::Fill);
        let back = image(self.backs[p.dark as usize].clone()).width(Length::Fill).height(Length::Fill).content_fit(iced::ContentFit::Fill);
        stack![back, page].into()
    }

    fn top_bar(&self, p: Pal) -> El<'_> {
        // The gold square stays; once the game files are in, the disc's 64x64 icon fills it.
        let inner: El = match (&self.icon, self.cfg.game_imported) {
            (Some(h), true) => image(h.clone()).width(50).height(50).content_fit(iced::ContentFit::Cover).border_radius(10.0).into(),
            _ => text("G").font(DISPLAY).size(34).color(p.on_gold).into(),
        };
        let mark = container(inner).center(54).style(move |_| container::Style {
            background: Some(p.gold.into()),
            border: Border { radius: 12.0.into(), width: 2.0, color: p.gold_edge },
            ..Default::default()
        });
        let mut bar = row![mark, text("GiantsRecomp").font(DISPLAY).size(28).color(p.on_sky)].spacing(12).align_y(Alignment::Center);
        let setup = matches!(self.screen, Screen::Setup(_));
        if !setup {
            let tab = |label: &'static str, ico: char, on: bool, to: Screen| -> El<'static> {
                let content = row![icon(ico, 17, if on { p.on_gold } else { p.on_sky }), text(label).font(XBOLD).size(16)].spacing(8).align_y(Alignment::Center);
                let b = button(content).padding([9, 18]).on_press(Message::Go(to));
                if on { b.style(look::gold(p)).into() } else { b.style(look::quiet(p, p.on_sky)).into() }
            };
            let in_settings = matches!(self.screen, Screen::Settings(_));
            bar = bar.push(Space::new().width(28)).push(
                row![
                    tab("Play", ic::PLAY, self.screen == Screen::Home, Screen::Home),
                    tab("Profiles", ic::USERS, self.screen == Screen::Profiles, Screen::Profiles),
                    tab("Settings", ic::SETTINGS, in_settings, Screen::Settings(Section::Game(first_page()))),
                ]
                .spacing(6),
            );
        }
        let ready = self.track_ready();
        let (label, on) = if !self.cfg.game_imported {
            ("Music after the disc step".to_string(), false)
        } else if self.music_busy && !ready {
            ("Getting the music ready…".to_string(), false)
        } else if !ready {
            ("No menu music".to_string(), false)
        } else if self.running(JobKind::Play).is_some() {
            ("Music paused while you play".to_string(), false)
        } else if self.cfg.music && self.shuffling() {
            (format!("Shuffle · {}", self.track_name()), true)
        } else if self.cfg.music {
            (self.track_name().to_string(), true)
        } else {
            ("Music off".to_string(), false)
        };
        let chip = button(
            row![icon(if on { ic::MUSIC } else { ic::MUTE }, 16, if on { p.text } else { p.muted }), text(label).size(14).font(BOLD).color(if on { p.text } else { p.muted })]
                .spacing(8)
                .align_y(Alignment::Center),
        )
        .padding([7, 14])
        .on_press_maybe(ready.then_some(Message::Music(!self.cfg.music)))
        .style(move |_, s| button::Style {
            background: Some(Color { a: if matches!(s, button::Status::Hovered) { 1.0 } else { 0.85 }, ..p.panel }.into()),
            border: Border { radius: 20.0.into(), width: 2.0, color: p.panel_edge },
            ..Default::default()
        });
        let next = button(image(self.skip[p.dark as usize].clone()).width(14).height(14).opacity(if on { 1.0_f32 } else { 0.4 }))
            .padding(10)
            .on_press_maybe((on && self.music_playing).then_some(Message::NextTrack))
            .style(move |_, s| button::Style {
                background: Some(Color { a: if matches!(s, button::Status::Hovered) { 1.0 } else { 0.85 }, ..p.panel }.into()),
                border: Border { radius: 20.0.into(), width: 2.0, color: p.panel_edge },
                ..Default::default()
            });
        let chip = row![chip, next].spacing(4).align_y(Alignment::Center);
        let version = if setup {
            "Setup".to_string()
        } else {
            format!("{} · {}", self.cfg.channel, self.cfg.installed_version.as_deref().unwrap_or("not built"))
        };
        bar = bar.push(Space::new().width(Length::Fill)).push(chip).push(text(version).size(14).font(BOLD).color(p.on_sky_muted));
        container(bar.spacing(16)).padding(Padding { top: 14.0, right: 32.0, bottom: 8.0, left: 32.0 }).width(Length::Fill).into()
    }

    // ---------- setup ----------

    fn step_index(&self, step: Step) -> usize {
        match step {
            Step::Welcome => 0,
            Step::Disc => 1,
            Step::Check => 2,
            Step::Build if !self.tc_ready => 3,
            Step::Build => 4,
            Step::Done => 5,
        }
    }

    fn setup(&self, p: Pal, step: Step) -> El<'_> {
        let failed = step == Step::Build && self.job.is_none() && self.failed.as_ref().is_some_and(|f| f.0 == JobKind::Build);
        let (left, right) = match step {
            Step::Welcome => self.welcome(p),
            Step::Disc => self.disc(p),
            Step::Check => self.check(p),
            Step::Build if failed => self.build_failed(p),
            Step::Build => self.build(p),
            Step::Done => self.done(p),
        };
        // Welcome fits the smallest window and keeps its footer at the bottom, so it does not scroll.
        let left: El = if step == Step::Welcome { left } else { scrollable(left).spacing(6).into() };
        column![
            steps(p, self.step_index(step), failed),
            row![container(left).width(Length::Fill).height(Length::Fill), right]
                .spacing(32)
                .padding(Padding { top: 24.0, right: 32.0, bottom: 32.0, left: 32.0 })
                .height(Length::Fill),
        ]
        .spacing(6)
        .into()
    }

    fn welcome(&self, p: Pal) -> (El<'_>, El<'_>) {
        let how = |n: &'static str, t: &'static str, d: &'static str| -> El<'static> {
            row![
                container(text(n).font(DISPLAY).size(22).color(p.on_gold)).center(42).style(move |_| container::Style {
                    background: Some(p.gold.into()),
                    border: Border { radius: 21.0.into(), width: 2.0, color: p.gold_edge },
                    ..Default::default()
                }),
                column![text(t).font(XBOLD).size(17), text(d).size(15).color(p.muted)].spacing(2),
            ]
            .spacing(14)
            .align_y(Alignment::Center)
            .into()
        };
        let left = column![
            heading(p, "Let's build your game.", "GiantsRecomp turns your own Skylanders Giants disc into a PC game. Your PC builds it, so no game files are downloaded."),
            card(p, column![
                section(p, "How it works"),
                how("1", "Pick your disc", "An ISO file or a folder with the game files. Copying takes about a minute."),
                how("2", "Let your PC build it", "Usually 2 to 10 minutes. You can keep using your PC."),
                how("3", "Play", "Your Portal of Power works too. Saves and settings stay safe across updates."),
            ].spacing(16)),
            Space::new().height(Length::Fill),
            footer(p, self.github[p.dark as usize].clone()),
        ]
        .spacing(22)
        .height(Length::Fill);
        let choice = |title: &'static str, d: &'static str, place: Place| -> El<'static> {
            let on = self.place == Some(place);
            let edge = if on { p.gold_edge } else { p.panel_edge };
            button(
                row![
                    container(if on { container(Space::new()).center(10).style(move |_| look::fill(p.gold_edge, 5.0)) } else { container(Space::new()) })
                        .center(20)
                        .style(move |_| look::ring(edge, 10.0)),
                    column![text(title).font(XBOLD).size(15).color(p.text), text(d).size(13).color(p.muted)].spacing(2),
                ]
                .spacing(12)
                .align_y(Alignment::Center),
            )
            .padding(12)
            .width(Length::Fill)
            .on_press(Message::Place(place))
            .style(move |_, _| button::Style {
                background: Some(if on { p.inset } else { Color::TRANSPARENT }.into()),
                border: Border { radius: 14.0.into(), width: 2.0, color: edge },
                ..Default::default()
            })
            .into()
        };
        let need = |ico: char, t: &'static str| -> El<'static> { row![icon(ico, 16, p.muted), text(t).size(14).color(p.muted)].spacing(10).align_y(Alignment::Center).into() };
        let mut body = column![].spacing(12);
        if self.paths.portable {
            body = body.push(note(p, ic::FOLDER, "Portable: everything stays next to the launcher."));
        } else if crate::install::is_installed(&self.paths) {
            body = body.push(note(p, ic::CHECK, "Installed for you, with a menu entry."));
        } else if self.autopilot.is_none() {
            body = body
                .push(choice("Install for me", "Adds a menu entry. Recommended.", Place::Install))
                .push(choice("Portable", "Keeps everything next to the launcher.", Place::Portable));
        }
        if let Some(card) = self.old_saves_card(p) {
            body = body.push(card);
        }
        body = body.push(Space::new().height(4)).push(section(p, "You need"))
            .push(need(ic::DISC, "Your Skylanders Giants disc, as ISO or folder"))
            .push(need(ic::DRIVE, "About 14 GB of free space"))
            .push(need(ic::CLOUD_DOWN, "Internet once, to download about 1.3 GB"))
            .push(Space::new().height(Length::Fill));
        if let Some((ok, m)) = &self.message {
            body = body.push(text(m.clone()).size(14).color(if *ok { p.ok } else { p.bad }));
        }
        body = body.push(gold_btn(p, "Get started", ic::ARROW, 20.0, Some(Message::GetStarted)));
        (left.into(), banner_panel(p, "Where it goes", body.into()))
    }

    /// The right-hand panel of every setup step: what is ready, and the next action.
    fn side(&self, p: Pal, step: usize, action: El<'static>, under: El<'static>) -> El<'static> {
        let pct = |j: &Job| format!("{:.0} %", j.snap.fraction * 100.0);
        let disc = if let Some(j) = self.running(JobKind::Import) {
            (format!("Copying… {}", pct(j)), St::Busy)
        } else if self.cfg.game_imported {
            ("Skylanders Giants · checked".to_string(), St::Ok)
        } else if self.failed.as_ref().is_some_and(|f| f.0 == JobKind::Import) {
            ("Not accepted".to_string(), St::Bad)
        } else {
            ("Not chosen yet".to_string(), St::Wait)
        };
        let checks_ok = self.checks.iter().all(|c| c.ok);
        let pc = if step < 2 {
            ("Not checked yet".to_string(), St::Wait)
        } else if checks_ok {
            ("Ready to build".to_string(), St::Ok)
        } else {
            ("A check needs attention".to_string(), St::Bad)
        };
        let disk = self.checks.iter().find(|c| c.name == "Disk space").map(|c| (c.detail.clone(), if c.ok { St::Ok } else { St::Bad })).unwrap_or(("Unknown".into(), St::Wait));
        let build_job = self.running(JobKind::Build);
        let tools = if self.tc_ready {
            ("Downloaded".to_string(), St::Ok)
        } else if let Some(j) = build_job {
            (format!("Downloading… {}", pct(j)), St::Busy)
        } else {
            ("About 1.3 GB to download".to_string(), St::Wait)
        };
        let build = if let Some(j) = build_job.filter(|_| self.tc_ready) {
            (format!("Building… {}", pct(j)), St::Busy)
        } else if self.failed.as_ref().is_some_and(|f| f.0 == JobKind::Build) {
            ("Stopped".to_string(), St::Bad)
        } else if let Some(v) = &self.cfg.installed_version {
            (format!("Version {v}"), St::Ok)
        } else {
            ("Not built yet".to_string(), St::Wait)
        };
        let mut list = column![].spacing(16);
        for (ico, label, (value, st)) in [(ic::DISC, "Game disc", disc), (ic::CPU, "This PC", pc), (ic::DRIVE, "Disk space", disk), (ic::DOWNLOAD, "Tools for the build", tools), (ic::HAMMER, "Your game", build)] {
            list = list.push(status_row(p, ico, label, value, st));
        }
        banner_panel(p, "Your setup", column![list, Space::new().height(Length::Fill), action, under].spacing(14).align_x(Alignment::Center).into())
    }

    fn disc(&self, p: Pal) -> (El<'_>, El<'_>) {
        let busy = self.job.is_some();
        let pick = container(
            column![
                icon(ic::DISC, 44, p.link),
                text("Choose your disc image or game folder").font(XBOLD).size(18),
                row![
                    second_btn(p, "Choose ISO file…", ic::FILE, (!busy).then_some(Message::PickIso)),
                    second_btn(p, "Choose folder…", ic::FOLDER_OPEN, (!busy).then_some(Message::PickFolder)),
                ]
                .spacing(10),
            ]
            .spacing(12)
            .align_x(Alignment::Center),
        )
        .padding(22)
        .center_x(Length::Fill)
        .style(move |_| container::Style { border: Border { radius: 16.0.into(), width: 2.0, color: p.panel_edge }, background: Some(p.inset.into()), ..Default::default() });
        let mut body = column![section(p, "Game disc"), pick].spacing(14);
        let src = self.cfg.disc_source.clone().unwrap_or_default();
        let name = std::path::Path::new(&src).file_name().map(|n| n.to_string_lossy().to_string()).unwrap_or_else(|| src.clone());
        if let Some(j) = self.running(JobKind::Import) {
            body = body.push(section(p, "Importing")).push(
                container(
                    column![
                        row![
                            icon(ic::DISC, 22, p.text),
                            column![text(name).font(XBOLD).size(16), text(src.clone()).size(13).color(p.muted)].spacing(1).width(Length::Fill),
                            text(format!("{:.0} %", j.snap.fraction * 100.0)).font(BOLD).size(14).color(p.link),
                        ]
                        .spacing(12)
                        .align_y(Alignment::Center),
                        bar(p, j.snap.fraction, 10.0),
                        text(plain(&j.snap.status)).size(13).color(p.muted),
                    ]
                    .spacing(10),
                )
                .padding(16)
                .style(move |_| container::Style { border: Border { radius: 16.0.into(), width: 3.0, color: p.gold }, background: Some(p.panel.into()), ..Default::default() }),
            );
        } else if let Some((JobKind::Import, snap)) = &self.failed {
            let err = match &snap.finished {
                Some(Err(e)) => e.clone(),
                _ => "The import stopped.".into(),
            };
            let why = if err.contains("SHA-256") {
                "This is a different version of the game. GiantsRecomp works with one version of Skylanders Giants for Xbox 360."
            } else {
                "The game files could not be read or copied. Check the disc image or folder and try again."
            };
            body = body.push(
                container(row![icon(ic::ALERT, 20, p.bad), column![text("This disc was not accepted").font(XBOLD).size(16), text(why).size(14), details(p, err)].spacing(4)].spacing(12))
                    .padding(16)
                    .width(Length::Fill)
                    .style(move |_| look::panel_rim(p, p.bad)),
            );
        } else if self.cfg.game_imported {
            body = body.push(section(p, "Ready")).push(
                container(
                    row![
                        icon(ic::CHECK, 22, p.ok),
                        column![text("Game files are in").font(XBOLD).size(16), text(format!("From {src}")).size(13).color(p.muted)].spacing(1).width(Length::Fill),
                    ]
                    .spacing(12)
                    .align_y(Alignment::Center),
                )
                .padding(16)
                .style(move |_| look::inset(p)),
            );
        }
        let left = column![
            heading(p, "Your copy of the game.", "Choose a disc image (.iso) or a folder with the game files (it holds default.xex). The files stay on this PC."),
            card(p, body),
        ]
        .spacing(22);
        let next = (self.cfg.game_imported && !busy).then_some(Message::Go(Screen::Setup(Step::Check)));
        let right = self.side(p, 1, gold_btn(p, "Next: check this PC", ic::ARROW, 18.0, next), link(p, "Back", Some(Message::Go(Screen::Setup(Step::Welcome)))));
        (left.into(), right)
    }

    fn check(&self, p: Pal) -> (El<'_>, El<'_>) {
        let item = |it: &hw::Item| -> El<'static> {
            let ico = match it.name {
                "Processor" => ic::CPU,
                "Memory" => ic::MEMORY,
                "Graphics" => ic::MONITOR,
                _ => ic::DRIVE,
            };
            let (c, word) = if it.ok { (p.ok, "OK") } else { (p.bad, "Problem") };
            container(
                row![
                    container(icon(ico, 22, p.text)).center(44).style(move |_| look::fill(p.inset, 14.0)),
                    column![row![text(it.name).font(XBOLD).size(17).width(Length::Fill), chip(p, c, word)].align_y(Alignment::Center), text(plain_check(it)).font(BOLD).size(15)].spacing(2),
                ]
                .spacing(14),
            )
            .padding(16)
            .width(Length::Fill)
            .style(move |_| look::panel(p))
            .into()
        };
        let mut left = column![heading(p, "Checking your PC.", "This takes a second. It runs again before each update, so an update never stops halfway.")].spacing(16);
        for pair in self.checks.chunks(2) {
            let mut r = row![].spacing(16);
            for it in pair {
                r = r.push(item(it));
            }
            left = left.push(r);
        }
        if let Some(st) = &self.portal {
            left = left.push(self.portal_card(p, st));
        }
        let ok = self.checks.iter().all(|c| c.ok);
        let label = if self.tc_ready { "Next: build" } else { "Next: download tools" };
        let right = self.side(p, 2, gold_btn(p, label, ic::ARROW, 18.0, (ok && self.job.is_none()).then_some(Message::Build)), link(p, "Check again", Some(Message::Recheck)));
        (left.into(), right)
    }

    fn portal_card(&self, p: Pal, st: &Portal) -> El<'static> {
        let (c, word, title, note) = match st {
            Portal::NeedsAccess => (p.warn, "Needs access", "Portal connected, but the game can't use it yet", "Your PC needs your permission once. You type your password one time."),
            Portal::Ready => (p.ok, "Connected", "Portal connected", "The game can use it."),
            Portal::SetUp => (p.ok, "Access set up", "Access set up: your portal will work when you plug it in", "No portal is plugged in right now."),
            Portal::NotPlugged => (p.muted, "Not plugged in", "No portal plugged in", "Set up access now, so your portal works as soon as you plug it in. Without one, the game uses a virtual portal."),
            Portal::Working => (p.link, "Waiting", "Waiting for your password…", "Type your password in the window that opened."),
            Portal::Failed(_) => (p.bad, "Not set up", "Portal access was not set up", "You can try again, or run the commands below yourself."),
        };
        let note = note.to_string();
        let action: El = match st {
            Portal::NeedsAccess => gold_small(p, "Allow portal access", ic::SHIELD, Some(Message::AllowPortal)),
            Portal::NotPlugged => second_btn(p, "Allow portal access", ic::SHIELD, Some(Message::AllowPortal)).into(),
            Portal::Failed(_) => gold_small(p, "Try again", ic::REFRESH, Some(Message::AllowPortal)),
            Portal::Working => Space::new().into(),
            _ => link(p, "Check again", Some(Message::Recheck)),
        };
        let head = row![
            container(icon(ic::DISC, 22, p.text)).center(44).style(move |_| look::fill(p.inset, 14.0)),
            column![
                row![text("Portal of Power").font(XBOLD).size(17), chip(p, c, word)].spacing(10).align_y(Alignment::Center),
                text(title.to_string()).font(BOLD).size(15),
                text(note).size(13).color(p.muted),
            ]
            .spacing(2)
            .width(Length::Fill),
            action,
        ]
        .spacing(14)
        .align_y(Alignment::Center);
        let mut body = column![head].spacing(12);
        if let Portal::Failed(e) = st {
            body = body.push(details(p, e.clone()));
        }
        if matches!(st, Portal::Failed(_)) {
            let cmds = crate::portal::manual_commands(&self.paths.cache());
            let mut lines = column![text("Commands to run in a terminal:").size(14).color(p.muted)].spacing(5);
            for l in cmds.lines() {
                lines = lines.push(text(l.to_string()).font(iced::Font::MONOSPACE).size(13));
            }
            body = body.push(container(lines).padding(14).width(Length::Fill).style(move |_| look::inset(p)));
            body = body.push(row![
                second_btn(p, "Copy commands", ic::COPY, Some(Message::Copy(cmds))),
                second_btn(p, "Check again", ic::REFRESH, Some(Message::Recheck)),
                second_btn(p, "Show the rule file", ic::FILE, Some(Message::Open(self.paths.cache()))),
            ].spacing(10));
        }
        let rim = match st {
            Portal::NeedsAccess => Some(p.gold),
            Portal::Failed(_) => Some(p.bad),
            _ => None,
        };
        container(body)
            .padding(16)
            .width(Length::Fill)
            .style(move |_| match rim {
                Some(r) => look::panel_rim(p, r),
                None => look::panel(p),
            })
            .into()
    }

    fn build(&self, p: Pal) -> (El<'_>, El<'_>) {
        let job = self.running(JobKind::Build);
        let (frac, status) = job.map(|j| (j.snap.fraction, plain(&j.snap.status))).unwrap_or((0.0, "Not started".into()));
        let tail = job.map(|j| j.snap.log.iter().rev().take(4).rev().cloned().collect::<Vec<_>>().join("\n")).unwrap_or_default();
        let (title, sub) = if self.tc_ready {
            ("Building your game.", "Usually 2 to 10 minutes. You can keep using your PC.")
        } else {
            ("Getting what the build needs.", "A one-time download of about 1.3 GB. Updates use it again. With fast internet this takes a few minutes.")
        };
        let left = column![
            heading(p, title, sub),
            card(p, column![
                row![
                    text(format!("{:.0} %", frac * 100.0)).font(DISPLAY).size(56).width(Length::Fill),
                    text(status).font(XBOLD).size(16).width(Length::FillPortion(3)).align_x(Alignment::End),
                ]
                .spacing(16)
                .align_y(Alignment::Center),
                bar(p, frac, 16.0),
            ].spacing(12)),
            card(p, column![
                section(p, "Details"),
                container(text(tail).font(iced::Font::MONOSPACE).size(13).color(p.muted)).padding(12).width(Length::Fill).style(move |_| look::inset(p)),
                row![
                    link(p, "Open the log folder", Some(Message::Open(self.paths.logs()))),
                    Space::new().width(Length::Fill),
                    tick(p, self.play_after_build, "Play when it's done", Message::PlayAfterBuild),
                ]
                .align_y(Alignment::Center),
            ].spacing(14)),
        ]
        .spacing(22);
        let action: El = if job.is_some() {
            button(container(text("Stop").font(XBOLD).size(17)).center_x(Length::Fill)).padding([14, 24]).width(Length::Fill).on_press(Message::Cancel).style(look::second(p)).into()
        } else {
            gold_btn(p, "Start the build", ic::HAMMER, 18.0, Some(Message::Build))
        };
        let step = self.step_index(Step::Build);
        let right = self.side(p, step, action, text("If you stop, you can start again later. Downloads are kept.").size(13).color(p.muted).into());
        (left.into(), right)
    }

    fn build_failed(&self, p: Pal) -> (El<'_>, El<'_>) {
        let snap = self.failed.as_ref().map(|f| f.1.clone()).unwrap_or_default();
        let err = match &snap.finished {
            Some(Err(e)) => e.clone(),
            _ => "The build stopped.".into(),
        };
        let tail = snap.log.iter().rev().take(8).rev().cloned().collect::<Vec<_>>().join("\n");
        let full = snap.log.join("\n");
        let left = column![
            heading(p, "The build stopped.", "Nothing is lost: your game files, downloads and saves are still here. Try again, or send the log if it keeps failing."),
            container(
                column![
                    row![icon(ic::ALERT, 22, p.bad), text(err).font(XBOLD).size(17).color(p.text)].spacing(10),
                    container(text(tail).font(iced::Font::MONOSPACE).size(12)).padding(14).width(Length::Fill).style(move |_| look::inset(p)),
                    row![
                        second_btn(p, "Copy log", ic::COPY, Some(Message::Copy(full))),
                        second_btn(p, "Open log folder", ic::FOLDER_OPEN, Some(Message::Open(self.paths.logs()))),
                    ]
                    .spacing(10),
                ]
                .spacing(14),
            )
            .padding(22)
            .width(Length::Fill)
            .style(move |_| look::panel_rim(p, p.bad)),
        ]
        .spacing(22);
        let right = self.side(p, self.step_index(Step::Build), gold_btn(p, "Try again", ic::REFRESH, 18.0, Some(Message::Build)), link(p, "Back to the PC check", Some(Message::Go(Screen::Setup(Step::Check)))));
        (left.into(), right)
    }

    fn done(&self, p: Pal) -> (El<'_>, El<'_>) {
        let medal = container(icon(ic::CHECK, 52, p.on_ok)).center(104).style(move |_| container::Style {
            background: Some(p.ok.into()),
            border: Border { radius: 52.0.into(), width: 5.0, color: p.gold },
            shadow: iced::Shadow { color: p.gold_edge, offset: iced::Vector::new(0.0, 6.0), blur_radius: 0.0 },
            ..Default::default()
        });
        let v = self.cfg.installed_version.clone().unwrap_or_default();
        let mut facts = column![section(p, "Before you play")].spacing(14);
        if let Some(st) = &self.portal {
            let t = match st {
                Portal::Ready => "Portal of Power: connected.",
                Portal::SetUp => "Portal of Power: access set up. Your portal will work when you plug it in.",
                Portal::NeedsAccess => "Portal of Power: connected, but it needs access. Allow it in Settings › Portal of Power.",
                _ => "Portal of Power: access not set up. The game uses a virtual portal until you do.",
            };
            facts = facts.push(note(p, ic::DISC, t));
        }
        facts = facts.push(note(p, ic::SHIELD, "Saves and settings stay in your profile, also across updates."));
        let left = column![
            row![medal, heading(p, "Your game is ready!", format!("Version {v} is installed. Your saves and settings are in the profile \"{}\".", self.cfg.profile))]
                .spacing(28)
                .align_y(Alignment::Center),
            card(p, facts),
            row![
                tip(p, ic::SETTINGS, "Settings", "Change graphics and controls here or in the game."),
                tip(p, ic::CLOUD_DOWN, "Updates", "The launcher rebuilds new versions for you."),
                tip(p, ic::MUSIC, "Music", "Pick the menu music from your disc in Settings."),
            ]
            .spacing(20),
        ]
        .spacing(28);
        let playing = self.running(JobKind::Play).is_some();
        let right = self.side(
            p,
            5,
            gold_btn(p, if playing { "Playing…" } else { "Play" }, ic::PLAY, 26.0, (!playing && self.job.is_none()).then_some(Message::Play)),
            link(p, "Go to Home", Some(Message::Go(Screen::Home))),
        );
        (left.into(), right)
    }

    // ---------- after setup ----------

    /// The offer to copy saves and figures from the version before the launcher.
    fn old_saves_card(&self, p: Pal) -> Option<El<'static>> {
        let old = self.old_saves.as_ref()?;
        Some(
            card(p, column![
                section(p, "Saves from the old version"),
                text(format!("Found in {}. They are copied; the old folder stays as it is.", old.display())).size(14).color(p.muted),
                row![
                    gold_small(p, "Copy saves", ic::COPY, Some(Message::CopyOldSaves)),
                    second_btn(p, "Skip", ic::X, Some(Message::SkipOldSaves)),
                ]
                .spacing(10),
            ]
            .spacing(10))
            .into(),
        )
    }

    fn home(&self, p: Pal) -> El<'_> {
        let playing = self.running(JobKind::Play).is_some();
        let busy = self.job.is_some();
        let play = button(row![icon(ic::PLAY, 30, p.on_gold), text(if playing { "Playing" } else { "Play" }).font(DISPLAY).size(40)].spacing(14).align_y(Alignment::Center))
            .padding([16, 44])
            .on_press_maybe((!busy && self.cfg.installed_version.is_some()).then_some(Message::Play))
            .style(look::gold(p));
        let profile = pick_list(self.profiles(), Some(self.cfg.profile.clone()), Message::Profile)
            .text_size(17)
            .padding([14, 16])
            .width(200)
            .font(BOLD)
            .style(move |_, _| pick_list::Style {
                text_color: p.text,
                placeholder_color: p.muted,
                handle_color: p.text,
                background: p.panel.into(),
                border: Border { radius: 14.0.into(), width: 2.0, color: p.panel_edge },
            });
        let stat = |ico: char, label: &'static str, v: String| -> El<'static> {
            row![
                container(icon(ico, 18, p.text)).center(36).style(move |_| look::fill(p.inset, 12.0)),
                column![text(label.to_uppercase()).font(XBOLD).size(12).color(p.muted), text(v).font(BOLD).size(16)].spacing(1),
            ]
            .spacing(10)
            .align_y(Alignment::Center)
            .width(Length::Fill)
            .into()
        };
        let backups = std::fs::read_dir(self.paths.save_backups()).map(|rd| rd.count()).unwrap_or(0);
        let mode = SETTINGS
            .iter()
            .find(|d| d.cvar == "portal_mode")
            .map(|d| {
                let v = settings::value_of(&self.values, d);
                d.choice_index(&v).map(|i| d.choices[i].text.to_string()).unwrap_or(v)
            })
            .unwrap_or_default();
        let plugged = match &self.portal {
            Some(Portal::Ready) => " · connected",
            Some(Portal::NeedsAccess) => " · needs access",
            Some(_) => " · not plugged in",
            None => "",
        };
        let stats = card(
            p,
            row![
                stat(ic::CLOCK, "Last played", self.cfg.last_played.map(ago).unwrap_or_else(|| "Not yet".into())),
                stat(ic::SHIELD, "Backups", if backups == 0 { "None yet".into() } else { format!("{backups} kept") }),
                stat(ic::DISC, "Portal", format!("{mode}{plugged}")),
            ]
            .spacing(16),
        )
        .padding([16, 20]);
        let installed = row![
            icon(ic::CHECK, 16, p.on_sky_muted),
            text(format!("Installed · version {} · {}", self.cfg.installed_version.as_deref().unwrap_or("none"), self.cfg.channel)).font(BOLD).size(15).color(p.on_sky_muted)
        ]
        .spacing(8)
        .align_y(Alignment::Center);
        let manage = button(icon(ic::USERS, 18, p.text)).padding(14).on_press(Message::Go(Screen::Profiles)).style(look::second(p));
        let actions = row![play, column![text("PROFILE").font(XBOLD).size(13).color(p.on_sky_muted), row![profile, manage].spacing(6)].spacing(4)].spacing(24).align_y(Alignment::End);
        // The hero shows the art from the player's disc; without it, a plain sky card keeps the space calm.
        let hero: El = match &self.hero {
            Some(h) => image(h.clone()).width(Length::Fill).height(Length::Fill).content_fit(iced::ContentFit::Cover).border_radius(18.0).into(),
            None => container(
                column![
                    text("Ready to play.").font(DISPLAY).size(72).color(p.on_sky),
                    row![icon(ic::INFO, 15, p.on_sky_muted), text("No picture from your disc, so this plain one shows.").size(14).color(p.on_sky_muted)].spacing(8).align_y(Alignment::Center),
                ]
                .spacing(8)
                .align_x(Alignment::Center),
            )
            .center(Length::Fill)
            .style(move |_| container::Style { border: Border { radius: 18.0.into(), ..Border::default() }, ..look::sky(p) })
            .into(),
        };
        let mut left = column![installed, container(hero).padding(4).height(Length::Fill).style(move |_| look::panel_rim(p, p.gold))].spacing(16);
        if let Some((ok, m)) = &self.message {
            left = left.push(text(m.clone()).size(15).font(BOLD).color(if *ok { p.on_sky } else { p.bad }));
        }
        if let Some(j) = self.running(JobKind::Play) {
            left = left.push(text(j.snap.status.clone()).size(15).font(BOLD).color(p.on_sky));
        }
        left = left.push(actions).push(stats);

        let right: El = if let Some(j) = self.running(JobKind::Update) {
            let body = column![
                text(plain(&j.snap.status)).font(BOLD).size(15),
                bar(p, j.snap.fraction, 12.0),
                container(text(j.snap.log.last().cloned().unwrap_or_default()).font(iced::Font::MONOSPACE).size(12).color(p.muted)).padding(12).width(Length::Fill).style(move |_| look::inset(p)),
                Space::new().height(Length::Fill),
                button(container(text("Stop").font(XBOLD).size(16)).center_x(Length::Fill)).padding([12, 20]).width(Length::Fill).on_press(Message::Cancel).style(look::second(p)),
            ]
            .spacing(14);
            banner_panel(p, "Updating", body.into())
        } else if let Some(v) = &self.update_available {
            let body = column![
                text(format!("Version {v} · {}", self.cfg.channel)).font(BOLD).size(15).color(p.muted),
                note(p, ic::SHIELD, "Your saves are backed up first."),
                note(p, ic::CLOCK, "The rebuild takes a few minutes."),
                Space::new().height(Length::Fill),
                gold_btn(p, "Update now", ic::DOWNLOAD, 18.0, (!busy).then_some(Message::Update)),
            ]
            .spacing(14);
            banner_panel(p, "Update ready", body.into())
        } else {
            let mut body = column![
                status_row(p, ic::CHECK, "Version", format!("{} on {}", self.cfg.installed_version.as_deref().unwrap_or("none"), self.cfg.channel), St::Ok),
                status_row(p, ic::USER, "Profile", self.cfg.profile.clone(), St::Ok),
                status_row(p, ic::SHIELD, "Backups", if backups == 0 { "Made before each update".into() } else { format!("{backups} kept, made before each update") }, St::Ok),
            ]
            .spacing(16);
            if let Some(st) = &self.portal {
                let (v, s) = match st {
                    Portal::Ready => ("Connected", St::Ok),
                    Portal::SetUp => ("Access set up · not plugged in", St::Ok),
                    Portal::NeedsAccess => ("Needs access: see Settings", St::Bad),
                    _ => ("Access not set up yet", St::Wait),
                };
                body = body.push(status_row(p, ic::DISC, "Portal", v.to_string(), s));
            }
            if let Some(card) = self.old_saves_card(p) {
                body = body.push(card);
            }
            body = body
                .push(Space::new().height(Length::Fill))
                .push(
                    button(container(row![icon(ic::REFRESH, 16, p.text), text("Check for updates").font(BOLD).size(15)].spacing(8).align_y(Alignment::Center)).center_x(Length::Fill))
                        .width(Length::Fill)
                        .padding([10, 16])
                        .on_press(Message::CheckUpdates)
                        .style(look::second(p)),
                )
                .push(container(link(p, "Open the game folder", Some(Message::Open(self.paths.root.clone())))).center_x(Length::Fill));
            banner_panel(p, "Your game", body.into())
        };
        row![container(left).width(Length::Fill).height(Length::Fill), right]
            .spacing(32)
            .padding(Padding { top: 16.0, right: 32.0, bottom: 32.0, left: 40.0 })
            .height(Length::Fill)
            .into()
    }

    fn profiles_screen(&self, p: Pal) -> El<'_> {
        let busy = self.job.is_some();
        let mut list = column![].spacing(6);
        for name in self.profiles() {
            let on = name == self.picked && self.edit != Some(Edit::New);
            let mut line = row![icon(ic::USER, 17, if on { p.on_gold } else { p.text }), text(name.clone()).font(if on { XBOLD } else { BOLD }).size(16).width(Length::Fill)]
                .spacing(10)
                .align_y(Alignment::Center);
            if name == self.cfg.profile {
                line = line.push(chip(p, p.ok, "Playing"));
            }
            let b = button(line).width(Length::Fill).padding([11, 14]).on_press(Message::PickProfile(name));
            list = list.push(if on { b.style(look::gold(p)) } else { b.style(look::quiet(p, p.text)) });
        }
        let mut left = column![
            text("Profiles").font(DISPLAY).size(36),
            text("Each profile keeps its own saves, figures and game settings. Play uses the profile marked Playing.").size(15).color(p.muted),
        ]
        .spacing(6);
        if let (Some((ok, m)), None) = (&self.message, self.edit) {
            left = left.push(text(m.clone()).size(15).font(BOLD).color(if *ok { p.ok } else { p.bad }));
        }
        left = left
            .push(Space::new().height(8))
            .push(scrollable(list).spacing(6).height(Length::Fill))
            .push(gold_small(p, "New profile", ic::USERS, (!busy).then_some(Message::EditProfile(Some(Edit::New)))));
        let left = container(left.spacing(10)).padding(28).width(Length::Fill).height(Length::Fill).style(move |_| look::panel(p));

        let name = self.picked.clone();
        let active = name == self.cfg.profile;
        let wide = |label: &'static str, ico: char, on: Option<Message>| -> El<'static> {
            button(container(row![icon(ico, 16, p.text), text(label).font(BOLD).size(15)].spacing(8).align_y(Alignment::Center)).center_x(Length::Fill))
                .width(Length::Fill)
                .padding([10, 16])
                .on_press_maybe(on)
                .style(look::second(p))
                .into()
        };
        let idle = |m: Message| (!busy).then_some(m);
        let (title, body): (String, El) = match self.edit {
            None if self.restore.is_some() => {
                let folder = self.restore.clone().unwrap_or_default();
                (
                    name.clone(),
                    column![
                        text(format!("Restore \"{folder}\"?")).font(BOLD).size(16),
                        text(format!("The saves, figures and settings of {name} go back to that backup. What {name} has now is backed up first, so you can undo this.")).size(14).color(p.muted),
                        row![gold_small(p, "Restore", ic::HISTORY, idle(Message::RestoreProfile)), second_btn(p, "Cancel", ic::X, Some(Message::AskRestore(None)))].spacing(10),
                    ]
                    .spacing(14)
                    .into(),
                )
            }
            Some(Edit::Delete) => (
                name.clone(),
                column![
                    text(format!("Delete {name}?")).font(BOLD).size(16),
                    text("It moves to the backup folder with its saves, so you can get it back later.").size(14).color(p.muted),
                    row![danger_btn(p, "Delete", Message::SaveProfile), second_btn(p, "Keep it", ic::X, Some(Message::EditProfile(None)))].spacing(10),
                ]
                .spacing(14)
                .into(),
            ),
            Some(e) => {
                let (title, label, help, ok) = match e {
                    Edit::New => ("New profile".to_string(), "Name", "It starts with no saves and the default settings.", "Create"),
                    Edit::Rename => (name.clone(), "New name", "Saves and settings stay with it.", "Rename"),
                    _ => (name.clone(), "Name of the copy", "The copy gets the saves, figures and settings of this profile.", "Copy"),
                };
                let input = text_input("For example: Kids", &self.name_input)
                    .on_input(Message::ProfileName)
                    .on_submit(Message::SaveProfile)
                    .padding([11, 14])
                    .size(16)
                    .style(move |_, _| text_input::Style {
                        background: p.second.into(),
                        border: Border { radius: 12.0.into(), width: 2.0, color: p.panel_edge },
                        icon: p.muted,
                        placeholder: p.muted,
                        value: p.text,
                        selection: Color { a: 0.4, ..p.gold },
                    });
                let mut form = column![text(label).font(XBOLD).size(16), text(help).size(14).color(p.muted), input].spacing(8);
                if let Some((ok, m)) = &self.message {
                    form = form.push(text(m.clone()).size(14).font(BOLD).color(if *ok { p.ok } else { p.bad }));
                }
                form = form.push(Space::new().height(6)).push(row![gold_small(p, ok, ic::CHECK, idle(Message::SaveProfile)), second_btn(p, "Cancel", ic::X, Some(Message::EditProfile(None)))].spacing(10));
                (title, form.into())
            }
            None => {
                let mut body = column![status_row(
                    p,
                    ic::PLAY,
                    "Play",
                    if active { "Play starts with this profile.".into() } else { "Not in use now.".into() },
                    if active { St::Ok } else { St::Wait },
                )]
                .spacing(10);
                if busy {
                    body = body.push(note(p, ic::INFO, "Profiles can't change while the game or an update runs."));
                }
                let backups = crate::profiles::backups(&self.paths, &name);
                if !backups.is_empty() {
                    body = body.push(text("Backups").font(XBOLD).size(15));
                }
                for b in backups.iter().take(3) {
                    let restore = button(row![icon(ic::HISTORY, 14, p.text), text("Restore").font(BOLD).size(14)].spacing(6).align_y(Alignment::Center))
                        .padding([6, 12])
                        .on_press_maybe(idle(Message::AskRestore(Some(b.folder.clone()))))
                        .style(look::second(p));
                    body = body.push(row![text(capitalized(&b.label)).size(14).width(Length::Fill), restore].spacing(10).align_y(Alignment::Center));
                }
                body = body
                    .push(Space::new().height(Length::Fill))
                    .push(gold_btn(p, "Play with this profile", ic::PLAY, 16.0, (!active).then(|| idle(Message::Profile(name.clone()))).flatten()))
                    .push(wide("Rename", ic::PENCIL, idle(Message::EditProfile(Some(Edit::Rename)))))
                    .push(wide("Duplicate", ic::COPY, idle(Message::EditProfile(Some(Edit::Duplicate)))))
                    .push(wide("Back up now", ic::SHIELD, idle(Message::BackupProfile)))
                    .push(wide("Open folder", ic::FOLDER_OPEN, Some(Message::Open(self.paths.profile(&name)))))
                    .push(wide("Delete", ic::TRASH, (!active).then(|| idle(Message::EditProfile(Some(Edit::Delete)))).flatten()));
                if active {
                    body = body.push(note(p, ic::INFO, "To delete it, play with another profile first."));
                }
                body = body.push(container(link(p, "Open the backup folder", Some(Message::Open(self.paths.profile_backups())))).center_x(Length::Fill));
                (name.clone(), body.into())
            }
        };
        row![left, banner_panel(p, title, body)].spacing(24).padding(Padding { top: 16.0, right: 32.0, bottom: 32.0, left: 32.0 }).height(Length::Fill).into()
    }

    fn settings(&self, p: Pal, section_now: Section) -> El<'_> {
        let item = |label: &'static str, ico: char, s: Section| -> El<'static> {
            let on = s == section_now;
            let b = button(row![icon(ico, 17, if on { p.on_gold } else { p.text }), text(label).font(if on { XBOLD } else { BOLD }).size(15)].spacing(10).align_y(Alignment::Center))
                .width(Length::Fill)
                .padding([9, 14])
                .on_press(Message::Go(Screen::Settings(s)));
            if on { b.style(look::gold(p)).into() } else { b.style(look::quiet(p, p.text)).into() }
        };
        let mut nav = column![section(p, format!("Game · profile {}", self.cfg.profile))].spacing(6);
        for id in settings::pages() {
            let ico = match id {
                "kAudio" => ic::VOLUME,
                "kControls" => ic::GAMEPAD,
                "kGraphics" => ic::MONITOR,
                _ => ic::SETTINGS,
            };
            nav = nav.push(item(settings::page_title(id), ico, Section::Game(id)));
        }
        nav = nav.push(item("Portal of Power", ic::DISC, Section::Portal));
        nav = nav
            .push(Space::new().height(8))
            .push(section(p, "Launcher"))
            .push(item("Updates", ic::CLOUD_DOWN, Section::Updates))
            .push(item("Music and look", ic::MUSIC, Section::Music))
            .push(item("Folders", ic::FOLDER, Section::Folders))
            .push(item("About", ic::INFO, Section::About))
            .push(item("Remove", ic::TRASH, Section::Remove));
        let nav = container(nav).padding(18).width(260).height(Length::Fill).style(move |_| look::panel(p));

        let (title, sub, rows): (String, &str, El) = match section_now {
            Section::Game(id) => (
                settings::page_title(id).to_string(),
                "Saved in this profile and used from the next Play. The game's own menu shows the same settings.",
                self.game_rows(p, id),
            ),
            Section::Portal => ("Portal of Power".into(), "Use a real portal, the virtual one, or both. Saved in this profile.", self.portal_rows(p)),
            Section::Updates => ("Updates".into(), "New versions are built on this PC. Your saves are backed up first.", self.updates_rows(p)),
            Section::Music => ("Music and look".into(), "For the launcher only. The same for every profile.", self.music_rows(p)),
            Section::Folders => ("Folders".into(), "Everything the launcher keeps is in one folder.", self.folder_rows(p)),
            Section::About => ("About".into(), "GiantsRecomp is free and open source.", self.about_rows(p)),
            Section::Remove => ("Remove".into(), "Removes GiantsRecomp from this PC.", self.remove_rows(p)),
        };
        let mut content = column![text(title).font(DISPLAY).size(36), text(sub).size(15).color(p.muted)].spacing(6);
        if let Some((ok, m)) = &self.message {
            content = content.push(text(m.clone()).size(15).font(BOLD).color(if *ok { p.ok } else { p.bad }));
        }
        content = content.push(Space::new().height(8)).push(scrollable(rows).spacing(6).height(Length::Fill));
        let content = container(content).padding(28).width(Length::Fill).height(Length::Fill).style(move |_| look::panel(p));
        row![nav, content].spacing(24).padding(Padding { top: 16.0, right: 32.0, bottom: 32.0, left: 32.0 }).height(Length::Fill).into()
    }

    fn game_rows(&self, p: Pal, page: &'static str) -> El<'_> {
        // Portal settings get their own page.
        self.setting_rows(p, column![].spacing(14), |d| d.page == page && d.category != "Portal")
    }

    fn portal_rows(&self, p: Pal) -> El<'_> {
        let mut rows = column![].spacing(14);
        if let Some(st) = &self.portal {
            rows = rows.push(self.portal_card(p, st)).push(Space::new().height(6));
        }
        self.setting_rows(p, rows, |d| d.category == "Portal")
    }

    fn setting_rows<'a>(&'a self, p: Pal, mut rows: iced::widget::Column<'a, Message>, keep: impl Fn(&settings::SettingDef) -> bool) -> El<'a> {
        if self.running(JobKind::Play).is_some() {
            rows = rows.push(note(p, ic::INFO, "The game is running. Change settings in the game, or here after it closes."));
        }
        for (i, def) in SETTINGS.iter().enumerate().filter(|(_, d)| keep(d)) {
            let current = settings::value_of(&self.values, def);
            let labels: Vec<String> = def.offered(&current).iter().map(|c| c.text.to_string()).collect();
            let selected = def.choice_index(&current).map(|i| def.choices[i].text.to_string()).unwrap_or_else(|| format!("{current} (custom)"));
            let picker = pick_list(labels, Some(selected), move |label: String| {
                let def = &SETTINGS[i];
                let idx = def.choices.iter().position(|c| c.text == label).unwrap_or(0);
                Message::SetSetting(i, def.choices[idx].value.to_string())
            });
            rows = rows.push(setting(p, def.plain_label(), "", choice_style(picker, p)));
        }
        rows.into()
    }

    fn updates_rows(&self, p: Pal) -> El<'_> {
        let mut rows = column![
            setting(p, "Update channel", "Stable: tested versions. Nightly: a test version each day. Main: every change, can break.", choice_style(pick_list(Channel::ALL, Some(self.cfg.channel), Message::Channel), p)),
            setting(
                p,
                "Installed version",
                &format!("{}. The version before it is kept, in case a new one has problems.", self.cfg.installed_version.as_deref().unwrap_or("None yet")),
                second_btn(p, "Check for updates", ic::REFRESH, Some(Message::CheckUpdates)).into()
            ),
        ]
        .spacing(14);
        if let Some(v) = &self.update_available {
            rows = rows.push(setting(p, &format!("Version {v} is ready"), "Your saves are backed up first.", gold_small(p, "Update now", ic::DOWNLOAD, self.job.is_none().then_some(Message::Update))));
        }
        rows.into()
    }

    fn music_rows(&self, p: Pal) -> El<'_> {
        let ready = music::converted(&self.paths);
        let state = if ready {
            "Converted from your disc. The launcher itself has no game music in it.".to_string()
        } else if self.music_busy {
            "Getting the music from your disc. This takes a few seconds.".to_string()
        } else if self.music_error.is_some() {
            "The music could not be read from your disc.".to_string()
        } else {
            "The music is ready after the disc step.".to_string()
        };
        let mut words = column![text("Music from your own game files").font(XBOLD).size(15), text(state).size(14).color(p.muted)].spacing(2);
        if let Some(e) = self.music_error.as_ref().filter(|_| !self.music_busy) {
            words = words.push(details(p, e.clone()));
        }
        let src = container(row![icon(ic::DISC, 20, p.text), words].spacing(12).align_y(Alignment::Center)).padding(14).width(Length::Fill).style(move |_| look::inset(p));
        let vol = row![
            slider(0.0..=1.0, self.cfg.music_volume, Message::Volume).step(0.05_f32).width(170).style(move |_, _| slider::Style {
                rail: slider::Rail { backgrounds: (p.gold.into(), p.track.into()), width: 8.0, border: Border { radius: 4.0.into(), ..Border::default() } },
                handle: slider::Handle { shape: slider::HandleShape::Circle { radius: 11.0 }, background: p.gold.into(), border_width: 3.0, border_color: p.gold_edge },
            }),
            text(format!("{:.0} %", self.cfg.music_volume * 100.0)).font(BOLD).size(15).width(48),
        ]
        .spacing(10)
        .align_y(Alignment::Center);
        let mut tracks: Vec<TrackChoice> = music::TRACKS.iter().map(|t| TrackChoice(t.id)).collect();
        tracks.push(TrackChoice(music::SHUFFLE));
        let chosen = if self.shuffling() { music::SHUFFLE } else { music::track(&self.cfg.music_track).id };
        let pick = pick_list(tracks, Some(TrackChoice(chosen)), Message::Track);
        let mut rows = column![
            src,
            setting(p, "Menu music", "Plays while the launcher is open. Stops when the game starts.", switch(p, self.cfg.music, Message::Music)),
            setting(p, "Track", "One track on repeat, or Shuffle for all of them in random order. The arrow at the top skips to the next one.", choice_style(pick, p)),
            setting(p, "Volume", "For the launcher only. The game has its own volume.", vol.into()),
        ]
        .spacing(14);
        if self.music_error.is_some() && !self.music_busy {
            rows = rows.push(second_btn(p, "Try again", ic::REFRESH, Some(Message::ConvertMusic)));
        }
        rows.push(setting(p, "Look", "Light or dark.", choice_style(pick_list([ThemeChoice::Light, ThemeChoice::Dark], Some(self.cfg.theme), Message::Theme), p))).into()
    }

    fn folder_rows(&self, p: Pal) -> El<'_> {
        let installed = crate::install::is_installed(&self.paths);
        let mode = if self.paths.portable {
            "Portable: data lives next to the launcher."
        } else if installed {
            "Installed for this user, with a menu entry."
        } else {
            "Not installed: running from the downloaded file."
        };
        let install: El = if !self.paths.portable && !installed {
            row![second_btn(p, "Install", ic::DOWNLOAD, Some(Message::InstallUser)), second_btn(p, "Make portable", ic::FOLDER, Some(Message::MakePortable))].spacing(8).into()
        } else {
            Space::new().into()
        };
        column![
            setting(p, "Install", mode, install),
            setting(p, "Data folder", &self.paths.root.display().to_string(), second_btn(p, "Open", ic::FOLDER_OPEN, Some(Message::Open(self.paths.root.clone()))).into()),
            setting(p, "Logs", "A record of every download, build and game start. Useful when you report a problem.", second_btn(p, "Open", ic::FOLDER_OPEN, Some(Message::Open(self.paths.logs()))).into()),
            text("Inside it: data/profiles has your saves and settings, data/versions the built game, data/music the menu music, cache the downloaded tools, and save-backups a copy of your saves from before each update.")
                .size(14)
                .color(p.muted),
        ]
        .spacing(14)
        .into()
    }

    fn about_rows(&self, p: Pal) -> El<'_> {
        let line = |t: &'static str| -> El<'static> { text(t).size(15).color(p.text).into() };
        let repo = button(row![image(self.github[2 + p.dark as usize].clone()).width(18).height(18), text("TheBiemGamer/GiantsRecomp").font(BOLD).size(15)].spacing(8).align_y(Alignment::Center))
            .padding([9, 16])
            .on_press(Message::Open(PathBuf::from(REPO_URL)))
            .style(look::second(p));
        column![
            setting(p, "Source code", "Full credits, bug reports and the license are on GitHub.", repo.into()),
            section(p, "Credits"),
            line("Made by TheBiemGamer. MIT License. A fan project, not official."),
            line("Built on the ReXGlue SDK by Tom Clay, which grew out of Xenia and XenonRecomp."),
            row![
                button(text("tsapZ").font(BOLD).size(15)).padding(0).on_press(Message::Open(PathBuf::from(TSAPZ_URL))).style(look::quiet(p, p.link)),
                text(": several portal and figure fixes from their fork of this project.").size(15).color(p.text),
            ]
            .align_y(Alignment::Center),
            line("DimensionsRecomp inspired the project."),
            line("The launcher uses vgmstream for the menu music, the Lilita One and Nunito fonts, and Lucide icons."),
        ]
        .spacing(12)
        .into()
    }

    fn remove_rows(&self, p: Pal) -> El<'_> {
        let body: El = if self.uninstalled {
            text("Removed.").size(15).into()
        } else if self.confirm_uninstall {
            column![
                text("Remove the built game, the copied game files, the music, the downloads, the backups and the logs?").font(BOLD).size(16),
                tick(p, self.delete_profiles, "Also delete profiles and their backups (saves and settings)", Message::DeleteProfiles),
                row![
                    danger_btn(p, "Remove GiantsRecomp", Message::ConfirmUninstall),
                    second_btn(p, "Keep it", ic::X, Some(Message::CancelUninstall)),
                ]
                .spacing(10),
            ]
            .spacing(14)
            .into()
        } else {
            setting(p, "Uninstall", "Profiles stay unless you choose to delete them.", second_btn(p, "Uninstall…", ic::TRASH, (self.job.is_none() && !self.music_busy).then_some(Message::Uninstall)).into())
        };
        // scrollable stretches its direct child to the viewport; the column keeps the panel at its own height.
        column![container(body).padding(16).width(Length::Fill).style(move |_| look::panel_rim(p, p.bad))].into()
    }
}

fn capitalized(s: &str) -> String {
    let mut c = s.chars();
    c.next().map(|f| f.to_uppercase().chain(c).collect()).unwrap_or_default()
}

fn folder_name(p: &std::path::Path) -> String {
    p.file_name().map(|n| n.to_string_lossy().to_string()).unwrap_or_default()
}

fn ago(t: u64) -> String {
    let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(t);
    match now.saturating_sub(t) {
        s if s < 120 => "Just now".into(),
        s if s < 7200 => format!("{} minutes ago", s / 60),
        s if s < 172_800 => format!("{} hours ago", s / 3600),
        s => format!("{} days ago", s / 86_400),
    }
}

/// A status line from a job, in words for players. The job keeps the original for the log.
fn plain(status: &str) -> String {
    // "(3/120)" at the end of a copy line.
    let count = || {
        let inner = status.rsplit_once('(')?.1.strip_suffix(')')?;
        let (i, n) = inner.split_once('/')?;
        Some(format!(": {i} of {n}"))
    };
    let what = |name: &str| {
        if name.contains("-kit-") {
            "this version"
        } else if name.contains("vgmstream") {
            "the music converter"
        } else {
            "the build tools"
        }
    };
    if status == "Checking default.xex" {
        "Checking your game files…".into()
    } else if status.starts_with("Copying ") || status.starts_with("Extracting ") {
        format!("Copying the game files{}", count().unwrap_or_default())
    } else if status.starts_with("Looking for the newest") {
        "Looking for the newest version…".into()
    } else if let Some(rest) = status.strip_prefix("Downloading ") {
        match rest.split_once(": ") {
            Some((name, mb)) => format!("Downloading {}: {}", what(name), mb.replace(" / ", " of ")),
            None => format!("Downloading {}…", what(rest)),
        }
    } else if status == "Unpacking the build kit" {
        "Unpacking this version…".into()
    } else if status.starts_with("Unpacking ") {
        "Unpacking the build tools…".into()
    } else if status == "Checking the C++ compiler" {
        "Checking that the build tools work…".into()
    } else if status.starts_with("Recompiling") {
        "Preparing the build…".into()
    } else if let Some(n) = status.strip_prefix("Compiling ") {
        format!("Building: part {}", n.replace('/', " of "))
    } else if status == "Compiling" {
        "Building…".into()
    } else if status == "Installing" {
        "Putting the game in place…".into()
    } else {
        status.to_string()
    }
}

/// A PC check line in plain words; problems keep their own advice.
fn plain_check(it: &hw::Item) -> String {
    match (it.name, it.ok) {
        ("Processor", true) => "Fast enough".into(),
        ("Processor", false) => "This processor is too old. The game needs a PC from about 2009 or newer.".into(),
        ("Graphics", true) => "Graphics driver found".into(),
        _ => it.detail.clone(),
    }
}

/// The exact error for the log or a bug report, under a plain message.
fn details(p: Pal, e: String) -> El<'static> {
    text(format!("Details: {e}")).size(12).color(p.muted).into()
}

fn footer(p: Pal, github: image::Handle) -> El<'static> {
    let repo = button(row![image(github).width(20).height(20), text("TheBiemGamer/GiantsRecomp").font(BOLD).size(14)].spacing(8).align_y(Alignment::Center))
        .padding([4, 8])
        .on_press(Message::Open(PathBuf::from(REPO_URL)))
        .style(look::quiet(p, p.on_sky));
    row![repo, text("MIT License · A fan project, not official").size(13).color(p.on_sky_muted)].spacing(8).align_y(Alignment::Center).into()
}

// ---------- shared pieces ----------

const STEPS: [&str; 6] = ["Welcome", "Game disc", "PC check", "Download tools", "Build", "Play"];

fn steps(p: Pal, current: usize, failed: bool) -> El<'static> {
    let mut r = row![].spacing(10).align_y(Alignment::Center);
    for (i, name) in STEPS.iter().enumerate() {
        let done = i < current;
        let now = i == current;
        let dot_bg = if now && failed { p.bad } else if done { p.ok } else if now { p.gold } else { Color::TRANSPARENT };
        let edge = if now && failed { p.bad } else if done { p.ok } else if now { p.gold_edge } else { p.on_sky_muted };
        let glyph: El = if now && failed {
            icon(ic::X, 16, if p.dark { p.on_ok } else { Color::WHITE }).into()
        } else if done {
            icon(ic::CHECK, 16, p.on_ok).into()
        } else {
            text((i + 1).to_string()).font(XBOLD).size(15).color(if now { p.on_gold } else { p.on_sky_muted }).into()
        };
        let dot = container(glyph).center(30).style(move |_| container::Style { background: Some(dot_bg.into()), border: Border { radius: 15.0.into(), width: 2.0, color: edge }, ..Default::default() });
        let label = text(*name).size(15).font(if now { XBOLD } else { BOLD }).color(if now || done { p.on_sky } else { p.on_sky_muted });
        r = r.push(row![dot, label].spacing(8).align_y(Alignment::Center));
        if i + 1 < STEPS.len() {
            let c = if done { p.ok } else { Color { a: 0.45, ..p.on_sky_muted } };
            r = r.push(container(Space::new()).width(Length::Fill).height(3).style(move |_| look::fill(c, 2.0)));
        }
    }
    container(r).padding([0, 32]).width(Length::Fill).into()
}

fn heading(p: Pal, title: &'static str, sub: impl Into<String>) -> El<'static> {
    column![
        text(title).font(DISPLAY).size(52).color(p.on_sky).line_height(1.05),
        text(sub.into()).size(18).color(p.on_sky_muted).line_height(1.4).width(Length::Fixed(700.0)),
    ]
    .spacing(10)
    .into()
}

fn card<'a>(p: Pal, content: impl Into<El<'a>>) -> container::Container<'a, Message> {
    container(content).padding(22).width(Length::Fill).style(move |_| look::panel(p))
}

fn section(p: Pal, label: impl Into<String>) -> El<'static> {
    text(label.into().to_uppercase()).font(XBOLD).size(13).color(p.muted).into()
}

fn note(p: Pal, ico: char, t: &str) -> El<'static> {
    row![icon(ico, 16, p.muted), text(t.to_string()).size(14).color(p.muted)].spacing(10).align_y(Alignment::Center).into()
}

#[derive(Clone, Copy)]
enum St {
    Ok,
    Busy,
    Wait,
    Bad,
}

fn status_row(p: Pal, ico: char, label: &'static str, value: String, st: St) -> El<'static> {
    let (c, mark) = match st {
        St::Ok => (p.ok, ic::CHECK),
        St::Busy => (p.link, ic::REFRESH),
        St::Wait => (p.muted, ic::CIRCLE),
        St::Bad => (p.bad, ic::ALERT),
    };
    row![
        container(icon(ico, 18, p.text)).center(36).style(move |_| look::fill(p.inset, 12.0)),
        column![text(label).font(BOLD).size(15), text(value).size(14).color(c)].spacing(1).width(Length::Fill),
        icon(mark, 18, c),
    ]
    .spacing(12)
    .align_y(Alignment::Center)
    .into()
}

/// A panel with a gold title band on top, like the game's menu boxes.
fn banner_panel<'a>(p: Pal, title: impl Into<String>, body: El<'a>) -> El<'a> {
    let band = container(text(title.into()).font(DISPLAY).size(28).color(p.on_gold)).padding([10, 24]).width(Length::Fill).style(move |_| look::band(p));
    container(column![band, container(body).padding(Padding { top: 20.0, right: 24.0, bottom: 24.0, left: 24.0 }).height(Length::Fill)])
        .padding(2)
        .width(380)
        .height(Length::Fill)
        .style(move |_| look::panel(p))
        .into()
}

fn gold_btn(p: Pal, label: &'static str, ico: char, size: f32, on: Option<Message>) -> El<'static> {
    let enabled = on.is_some();
    let content = row![text(label).font(XBOLD).size(size), icon(ico, size, if enabled { p.on_gold } else { p.muted })].spacing(10).align_y(Alignment::Center);
    button(container(content).center_x(Length::Fill)).padding([(size * 0.75) as u16, 24]).width(Length::Fill).on_press_maybe(on).style(look::gold(p)).into()
}

fn gold_small(p: Pal, label: &'static str, ico: char, on: Option<Message>) -> El<'static> {
    button(row![icon(ico, 17, p.on_gold), text(label).font(XBOLD).size(16)].spacing(8).align_y(Alignment::Center)).padding([12, 20]).on_press_maybe(on).style(look::gold(p)).into()
}

fn second_btn(p: Pal, label: &'static str, ico: char, on: Option<Message>) -> button::Button<'static, Message> {
    button(row![icon(ico, 16, p.text), text(label).font(BOLD).size(15)].spacing(8).align_y(Alignment::Center)).padding([9, 16]).on_press_maybe(on).style(look::second(p))
}

fn danger_btn(p: Pal, label: &'static str, on: Message) -> El<'static> {
    button(text(label).font(XBOLD).size(15))
        .padding([10, 18])
        .on_press(on)
        .style(move |_, _| button::Style {
            background: Some(p.bad.into()),
            text_color: if p.dark { p.on_ok } else { Color::WHITE },
            border: Border { radius: 14.0.into(), ..Border::default() },
            ..Default::default()
        })
        .into()
}

fn tick(p: Pal, on: bool, label: &'static str, msg: fn(bool) -> Message) -> El<'static> {
    checkbox(on)
        .label(label)
        .on_toggle(msg)
        .size(22)
        .text_size(16)
        .spacing(12)
        .style(move |_, _| checkbox::Style {
            background: if on { p.ok.into() } else { p.second.into() },
            icon_color: p.on_ok,
            border: Border { radius: 7.0.into(), width: 2.0, color: if on { p.ok } else { p.panel_edge } },
            text_color: Some(p.text),
        })
        .into()
}

fn link(p: Pal, label: &'static str, on: Option<Message>) -> El<'static> {
    button(text(label).font(BOLD).size(15)).padding([6, 12]).on_press_maybe(on).style(look::quiet(p, p.link)).into()
}

fn chip(p: Pal, c: Color, word: &'static str) -> El<'static> {
    container(text(word).font(XBOLD).size(13).color(c))
        .padding([2, 10])
        .style(move |_| container::Style { background: Some(p.panel.into()), border: Border { radius: 10.0.into(), width: 2.0, color: c }, ..Default::default() })
        .into()
}

fn bar(p: Pal, v: f32, h: f32) -> El<'static> {
    progress_bar(0.0..=1.0, v)
        .girth(h)
        .style(move |_| progress_bar::Style { background: p.track.into(), bar: p.link.into(), border: Border { radius: (h / 2.0).into(), ..Border::default() } })
        .into()
}

fn tip(p: Pal, ico: char, t: &'static str, d: &'static str) -> El<'static> {
    card(
        p,
        column![
            container(icon(ico, 22, p.on_gold)).center(44).style(move |_| container::Style {
                background: Some(p.gold.into()),
                border: Border { radius: 14.0.into(), width: 2.0, color: p.gold_edge },
                ..Default::default()
            }),
            text(t).font(XBOLD).size(17),
            text(d).size(14).color(p.muted).line_height(1.35),
        ]
        .spacing(8),
    )
    .into()
}

fn setting<'a>(p: Pal, label: &str, help: &str, control: El<'a>) -> El<'a> {
    let mut words = column![text(label.to_string()).font(XBOLD).size(16)].spacing(2).width(Length::Fill);
    if !help.is_empty() {
        words = words.push(text(help.to_string()).size(14).color(p.muted));
    }
    column![
        row![words, control].spacing(16).align_y(Alignment::Center),
        container(Space::new()).width(Length::Fill).height(2).style(move |_| look::fill(p.inset, 1.0)),
    ]
    .spacing(12)
    .into()
}

fn choice_style<'a, T, L, V>(list: pick_list::PickList<'a, T, L, V, Message>, p: Pal) -> El<'a>
where
    T: ToString + PartialEq + Clone + 'a,
    L: std::borrow::Borrow<[T]> + 'a,
    V: std::borrow::Borrow<T> + 'a,
{
    list.width(190)
        .padding([9, 14])
        .text_size(15)
        .font(BOLD)
        .style(move |_, _| pick_list::Style {
            text_color: p.text,
            placeholder_color: p.muted,
            handle_color: p.text,
            background: p.second.into(),
            border: Border { radius: 12.0.into(), width: 2.0, color: p.panel_edge },
        })
        .into()
}

fn switch(p: Pal, on: bool, msg: fn(bool) -> Message) -> El<'static> {
    toggler(on)
        .on_toggle(msg)
        .size(26)
        .style(move |_, s| {
            let on = matches!(s, toggler::Status::Active { is_toggled: true } | toggler::Status::Hovered { is_toggled: true });
            toggler::Style {
                background: if on { p.ok.into() } else { p.track.into() },
                background_border_width: 2.0,
                background_border_color: if on { p.ok } else { p.panel_edge },
                foreground: if on { p.on_ok.into() } else { p.panel.into() },
                foreground_border_width: 2.0,
                foreground_border_color: if on { p.on_ok } else { p.panel_edge },
                text_color: None,
                border_radius: None,
                padding_ratio: 0.1,
            }
        })
        .into()
}
