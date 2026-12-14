use crate::config::{Channel, Config, ThemeChoice};
use crate::hw;
use crate::paths::Paths;
use crate::progress::{Progress, Snapshot};
use crate::settings::{self, SETTINGS};
use crate::toolchain::Toolchain;
use iced::widget::{button, checkbox, column, container, pick_list, progress_bar, row, scrollable, space, text};
use iced::{Alignment, Border, Color, Element, Font, Length, Subscription, Task, Theme};
use std::collections::HashMap;
use std::path::PathBuf;
use std::time::Duration;

pub fn run(start_on_uninstall: bool) -> Result<(), String> {
    iced::application(move || App::boot(start_on_uninstall), App::update, App::view)
        .title("GiantsRecomp")
        .theme(App::theme)
        .subscription(App::subscription)
        .window_size((880.0, 760.0))
        .run()
        .map_err(|e| e.to_string())
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Screen {
    Home,
    Settings,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Tab {
    Game,
    Launcher,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum JobKind {
    Import,
    Build,
    Update,
    Play,
}

struct Job {
    kind: JobKind,
    progress: Progress,
    snap: Snapshot,
}

#[derive(Debug, Clone)]
enum Message {
    PickIso,
    PickFolder,
    Picked(Option<PathBuf>),
    Recheck,
    Build,
    Update,
    Play,
    Cancel,
    Tick,
    OpenSettings,
    Back,
    Tab(Tab),
    Page(&'static str),
    SetSetting(usize, String),
    Channel(Channel),
    Theme(ThemeChoice),
    InstallUser,
    MakePortable,
    OpenFolder,
    DeleteProfiles(bool),
    Uninstall,
    ConfirmUninstall,
    CancelUninstall,
    UpdateChecked(Result<Option<String>, String>),
    Shot(String, iced::window::Screenshot),
}

/// Drives the window through every screen and saves a screenshot of each (for tests and docs).
struct Autopilot {
    disc: PathBuf,
    shots: PathBuf,
    stage: usize,
    waiting: bool,
    started: std::time::Instant,
    pending: Option<(String, std::time::Instant)>,
}

struct App {
    paths: Paths,
    cfg: Config,
    screen: Screen,
    tab: Tab,
    page: &'static str,
    values: HashMap<String, String>,
    checks: Vec<hw::Item>,
    job: Option<Job>,
    message: Option<(bool, String)>,
    update_available: Option<String>,
    confirm_uninstall: bool,
    delete_profiles: bool,
    uninstalled: bool,
    autopilot: Option<Autopilot>,
}

const GOLD_DARK: Color = Color::from_rgb8(0xE8, 0xB0, 0x3A);
const GOLD_LIGHT: Color = Color::from_rgb8(0x8A, 0x5A, 0x00);

impl App {
    fn boot(start_on_uninstall: bool) -> (App, Task<Message>) {
        let paths = Paths::detect();
        let _ = paths.ensure();
        let cfg = Config::load(&paths);
        let mut app = App {
            values: HashMap::new(),
            page: settings::pages().first().copied().unwrap_or("kGeneral"),
            screen: if start_on_uninstall { Screen::Settings } else { Screen::Home },
            tab: if start_on_uninstall { Tab::Launcher } else { Tab::Game },
            checks: vec![],
            job: None,
            message: None,
            update_available: None,
            confirm_uninstall: start_on_uninstall,
            delete_profiles: false,
            uninstalled: false,
            autopilot: std::env::var_os("GIANTSRECOMP_AUTOPILOT").map(|d| Autopilot {
                disc: PathBuf::from(d),
                shots: std::env::var_os("GIANTSRECOMP_SHOTS").map(PathBuf::from).unwrap_or_else(|| PathBuf::from(".")),
                stage: 0,
                waiting: false,
                started: std::time::Instant::now(),
                pending: None,
            }),
            paths,
            cfg,
        };
        app.refresh_checks();
        app.reload_values();
        let task = if app.cfg.installed_version.is_some() { app.check_update_task() } else { Task::none() };
        (app, task)
    }

    fn check_update_task(&self) -> Task<Message> {
        let cfg = self.cfg.clone();
        Task::perform(async move { crate::jobs::check_update(&cfg) }, Message::UpdateChecked)
    }

    fn theme(&self) -> Theme {
        match self.cfg.theme {
            ThemeChoice::Dark => Theme::custom(
                "GiantsRecomp dark",
                iced::theme::Palette {
                    background: Color::from_rgb8(0x16, 0x18, 0x1D),
                    text: Color::from_rgb8(0xEC, 0xEA, 0xE4),
                    primary: GOLD_DARK,
                    success: Color::from_rgb8(0x5C, 0xC2, 0x8A),
                    warning: Color::from_rgb8(0xE8, 0xB0, 0x3A),
                    danger: Color::from_rgb8(0xF0, 0x6A, 0x5E),
                },
            ),
            ThemeChoice::Light => Theme::custom(
                "GiantsRecomp light",
                iced::theme::Palette {
                    background: Color::from_rgb8(0xF7, 0xF5, 0xF0),
                    text: Color::from_rgb8(0x1C, 0x1E, 0x23),
                    primary: GOLD_LIGHT,
                    success: Color::from_rgb8(0x1F, 0x6E, 0x43),
                    warning: Color::from_rgb8(0x8A, 0x5A, 0x00),
                    danger: Color::from_rgb8(0xB0, 0x24, 0x1B),
                },
            ),
        }
    }

    fn accent(&self) -> Color {
        if self.cfg.theme == ThemeChoice::Dark { GOLD_DARK } else { GOLD_LIGHT }
    }

    fn subscription(&self) -> Subscription<Message> {
        if self.job.is_some() || self.autopilot.is_some() {
            iced::time::every(Duration::from_millis(100)).map(|_| Message::Tick)
        } else {
            Subscription::none()
        }
    }

    fn refresh_checks(&mut self) {
        let tc = Toolchain::for_paths(&self.paths);
        let need = hw::needed_gb(self.cfg.game_imported, tc.ready(), 8 << 30);
        self.checks = hw::check_all(&self.paths.root, need);
    }

    fn reload_values(&mut self) {
        self.values = settings::read_values(&crate::game::profile_toml(&self.paths, &self.cfg.profile));
    }

    fn start(&mut self, kind: JobKind) {
        let progress = Progress::with_log_file(&self.paths.logs().join("launcher.log"));
        let (paths, mut cfg, p) = (self.paths.clone(), self.cfg.clone(), progress.clone());
        let disc = match kind {
            JobKind::Import => self.cfg.disc_source.clone(),
            _ => None,
        };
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
        self.message = None;
        self.job = Some(Job { kind, progress, snap: Snapshot::default() });
    }

    fn update(&mut self, message: Message) -> Task<Message> {
        match message {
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
                    async {
                        rfd::AsyncFileDialog::new()
                            .set_title("Choose the folder with default.xex")
                            .pick_folder()
                            .await
                            .map(|f| f.path().to_path_buf())
                    },
                    Message::Picked,
                );
            }
            Message::Picked(Some(path)) => {
                self.cfg.disc_source = Some(path.display().to_string());
                self.start(JobKind::Import);
            }
            Message::Picked(None) => {}
            Message::Recheck => self.refresh_checks(),
            Message::Build => self.start(JobKind::Build),
            Message::Update => self.start(JobKind::Update),
            Message::Play => self.start(JobKind::Play),
            Message::Cancel => {
                if let Some(j) = &self.job {
                    j.progress.cancel();
                }
            }
            Message::Tick => {
                if let Some(job) = &mut self.job {
                    job.snap = job.progress.snapshot();
                    if let Some(result) = job.snap.finished.clone() {
                        let kind = job.kind;
                        self.job = None;
                        self.cfg = Config::load(&self.paths);
                        self.refresh_checks();
                        self.reload_values();
                        self.message = Some(match (&result, kind) {
                            (Ok(()), JobKind::Import) => (true, "Game files are ready.".into()),
                            (Ok(()), JobKind::Build) | (Ok(()), JobKind::Update) => {
                                self.update_available = None;
                                (true, format!("Version {} is ready to play.", self.cfg.installed_version.clone().unwrap_or_default()))
                            }
                            (Ok(()), JobKind::Play) => (true, "The game closed. Settings were saved to your profile.".into()),
                            (Err(e), _) => (false, e.clone()),
                        });
                    }
                }
                return self.autopilot_step();
            }
            Message::OpenSettings => {
                self.reload_values();
                self.screen = Screen::Settings;
            }
            Message::Back => {
                self.screen = Screen::Home;
                self.confirm_uninstall = false;
            }
            Message::Tab(t) => self.tab = t,
            Message::Page(p) => self.page = p,
            // The game's own copy is copied back over the profile on exit, so a change now would be lost.
            Message::SetSetting(..) if self.playing() => {
                self.message = Some((false, "Close the game first: it saves its own settings when it exits.".into()));
            }
            Message::SetSetting(i, value) => {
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
            Message::Channel(c) => {
                self.cfg.channel = c;
                let _ = self.cfg.save(&self.paths);
                self.update_available = None;
                if self.cfg.installed_version.is_some() {
                    return self.check_update_task();
                }
            }
            Message::Theme(t) => {
                self.cfg.theme = t;
                let _ = self.cfg.save(&self.paths);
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
            Message::OpenFolder => {
                let opener = if cfg!(windows) { "explorer" } else { "xdg-open" };
                let _ = std::process::Command::new(opener).arg(&self.paths.root).spawn();
            }
            Message::DeleteProfiles(b) => self.delete_profiles = b,
            Message::Uninstall => self.confirm_uninstall = true,
            Message::CancelUninstall => self.confirm_uninstall = false,
            Message::ConfirmUninstall => {
                match crate::install::uninstall(&self.paths, self.delete_profiles) {
                    // The detached removal can only delete the launcher's own file once this window is gone.
                    Ok((_, true)) => return iced::exit(),
                    Ok((kept, false)) => {
                        self.uninstalled = true;
                        let note = if kept.is_empty() { String::new() } else { format!(" Your profiles stay in {}.", kept[0].display()) };
                        self.message = Some((true, format!("GiantsRecomp was removed.{note} You can close this window.")));
                    }
                    Err(e) => self.message = Some((false, format!("Some files could not be removed:\n{e}"))),
                }
                self.confirm_uninstall = false;
            }
            Message::UpdateChecked(Ok(v)) => self.update_available = v,
            Message::UpdateChecked(Err(_)) => {}
            Message::Shot(name, shot) => {
                if let Some(a) = &mut self.autopilot {
                    let _ = std::fs::create_dir_all(&a.shots);
                    let path = a.shots.join(format!("{name}.ppm"));
                    let mut data = format!("P6\n{} {}\n255\n", shot.size.width, shot.size.height).into_bytes();
                    for px in shot.rgba.chunks_exact(4) {
                        data.extend_from_slice(&px[..3]);
                    }
                    let _ = std::fs::write(path, data);
                    a.waiting = false;
                    a.stage += 1;
                }
            }
        }
        Task::none()
    }

    fn shot(&mut self, name: &str) -> Task<Message> {
        if let Some(a) = &mut self.autopilot {
            a.pending = Some((name.to_string(), std::time::Instant::now()));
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
            if at.elapsed() < Duration::from_millis(800) {
                a.pending = Some((name, at));
                return Task::none();
            }
            a.waiting = true;
            return iced::window::latest().and_then(iced::window::screenshot).map(move |s| Message::Shot(name.clone(), s));
        }
        let stage = a.stage;
        let disc = a.disc.clone();
        let running = self.job.as_ref().map(|j| (j.kind, j.snap.fraction, j.snap.status.clone()));
        let advance = |app: &mut App| {
            if let Some(a) = &mut app.autopilot {
                a.stage += 1;
            }
        };
        match stage {
            0 => return self.shot("1-home"),
            1 => {
                advance(self);
                return self.update(Message::Picked(Some(disc)));
            }
            2 => {
                if matches!(running, Some((JobKind::Import, f, _)) if f > 0.15) {
                    return self.shot("2-disc-importing");
                }
                if running.is_none() {
                    advance(self);
                }
            }
            3 if running.is_none() => {
                if self.message.as_ref().is_some_and(|m| !m.0) {
                    let t = self.shot("3-error");
                    self.autopilot.as_mut().unwrap().stage = 100;
                    return t;
                }
                return self.shot("3-disc-ready");
            }
            4 => {
                advance(self);
                return self.update(Message::Build);
            }
            5 => {
                if matches!(&running, Some((JobKind::Build, _, s)) if s.starts_with("Downloading")) {
                    return self.shot("4-build-downloading");
                }
                if matches!(&running, Some((JobKind::Build, f, s)) if s.starts_with("Compiling") && *f > 0.3) || running.is_none() {
                    advance(self);
                }
            }
            6 => {
                if matches!(&running, Some((JobKind::Build, f, s)) if s.starts_with("Compiling") && *f > 0.3) {
                    return self.shot("5-build-compiling");
                }
                if running.is_none() {
                    advance(self);
                }
            }
            7 if running.is_none() => {
                if self.message.as_ref().is_some_and(|m| !m.0) {
                    let t = self.shot("6-error");
                    self.autopilot.as_mut().unwrap().stage = 100;
                    return t;
                }
                return self.shot("6-ready-to-play");
            }
            8 => {
                let _ = self.update(Message::OpenSettings);
                return self.shot("7-settings-game");
            }
            9 => {
                let _ = self.update(Message::Page("kControls"));
                return self.shot("8-settings-game-controls");
            }
            10 => {
                let _ = self.update(Message::Tab(Tab::Launcher));
                return self.shot("9-settings-launcher");
            }
            11 => {
                let _ = self.update(Message::Uninstall);
                return self.shot("10-uninstall-confirm");
            }
            12 => {
                let _ = self.update(Message::CancelUninstall);
                let _ = self.update(Message::Back);
                advance(self);
                return self.update(Message::Play);
            }
            13 => {
                if matches!(running, Some((JobKind::Play, _, _))) {
                    return self.shot("11-playing");
                }
                advance(self);
            }
            14 if running.is_none() => return self.shot("12-after-play"),
            15 | 101.. => return iced::exit(),
            100 => advance(self),
            _ => {}
        }
        Task::none()
    }

    fn view(&self) -> Element<'_, Message> {
        let accent = self.accent();
        let header = row![
            text("GiantsRecomp").size(26).font(Font { weight: iced::font::Weight::Bold, ..Font::DEFAULT }),
            space::horizontal(),
            text(format!(
                "{} channel  ·  {}",
                self.cfg.channel,
                self.cfg.installed_version.as_deref().map(|v| format!("version {v}")).unwrap_or_else(|| "not built yet".into())
            ))
            .size(14),
            match self.screen {
                Screen::Home => button(text("Settings")).on_press(Message::OpenSettings).style(secondary),
                Screen::Settings => button(text("Back")).on_press(Message::Back).style(secondary),
            }
        ]
        .spacing(16)
        .align_y(Alignment::Center);

        let body: Element<_> = match self.screen {
            Screen::Home => self.home(),
            Screen::Settings => self.settings_view(),
        };

        let mut page = column![header].spacing(18);
        if let Some(v) = &self.update_available {
            if self.screen == Screen::Home && self.job.is_none() {
                page = page.push(
                    container(
                        row![
                            text(format!("Version {v} is available on the {} channel. Your saves and settings are kept.", self.cfg.channel)).size(15),
                            space::horizontal(),
                            button(text(format!("Update to {v}"))).on_press(Message::Update),
                        ]
                        .spacing(12)
                        .align_y(Alignment::Center),
                    )
                    .padding(12)
                    .style(move |t: &Theme| card(t, Some(accent))),
                );
            }
        }
        if let Some((ok, msg)) = &self.message {
            let p = self.theme().palette();
            page = page.push(text(msg.clone()).size(15).color(if *ok { p.success } else { p.danger }));
        }
        page = page.push(body);
        container(scrollable(page.padding(24)).height(Length::Fill)).into()
    }

    fn step<'a>(&self, n: u8, title: &'a str, done: bool, active: bool, content: Element<'a, Message>) -> Element<'a, Message> {
        let accent = self.accent();
        let p = self.theme().palette();
        let badge_color = if done { p.success } else if active { accent } else { Color { a: 0.45, ..p.text } };
        let badge = container(text(if done { "✓".to_string() } else { n.to_string() }).size(16).color(Color::WHITE))
            .width(32)
            .height(32)
            .center_x(32)
            .center_y(32)
            .style(move |_t: &Theme| container::Style {
                background: Some(badge_color.into()),
                border: Border { radius: 16.0.into(), ..Border::default() },
                ..container::Style::default()
            });
        container(
            row![badge, column![text(title).size(19).font(Font { weight: iced::font::Weight::Semibold, ..Font::DEFAULT }), content].spacing(10)]
                .spacing(16),
        )
        .padding(16)
        .width(Length::Fill)
        .style(move |t: &Theme| card(t, active.then_some(accent)))
        .into()
    }

    fn job_view(&self, kind: JobKind) -> Option<Element<'_, Message>> {
        let job = self.job.as_ref().filter(|j| j.kind == kind)?;
        let log: String = job.snap.log.iter().rev().take(14).rev().cloned().collect::<Vec<_>>().join("\n");
        let mut col = column![text(job.snap.status.clone()).size(15)].spacing(8);
        if kind != JobKind::Play {
            col = col.push(progress_bar(0.0..=1.0, job.snap.fraction).girth(10));
        }
        col = col.push(
            container(text(log).font(Font::MONOSPACE).size(12))
                .padding(10)
                .width(Length::Fill)
                .style(|t: &Theme| container::Style { background: Some(t.extended_palette().background.weak.color.into()), ..container::Style::default() }),
        );
        if kind != JobKind::Play {
            col = col.push(button(text("Stop")).on_press(Message::Cancel).style(secondary));
        }
        Some(col.into())
    }

    fn home(&self) -> Element<'_, Message> {
        let busy = self.job.is_some();
        let imported = self.cfg.game_imported;
        let built = self.cfg.installed_version.is_some();
        let checks_ok = self.checks.iter().all(|c| c.ok);

        let disc: Element<_> = self.job_view(JobKind::Import).unwrap_or_else(|| {
            let mut c = column![].spacing(10);
            if let Some(src) = &self.cfg.disc_source {
                c = c.push(text(if imported { format!("Game files from {src}") } else { format!("Selected: {src}") }).size(14));
            } else {
                c = c.push(text("Choose a disc image (.iso) or a folder with the extracted game files. The launcher checks that default.xex is the supported version.").size(14));
            }
            c.push(
                row![
                    button(text("Choose disc image…")).on_press_maybe((!busy).then_some(Message::PickIso)).style(if imported { secondary } else { button::primary }),
                    button(text("Choose folder…")).on_press_maybe((!busy).then_some(Message::PickFolder)).style(secondary),
                ]
                .spacing(10),
            )
            .into()
        });

        let p = self.theme().palette();
        let mut checks = column![].spacing(4);
        for item in &self.checks {
            checks = checks.push(
                row![
                    text(if item.ok { "OK" } else { "Problem" }).size(13).width(64).color(if item.ok { p.success } else { p.danger }),
                    text(item.name).size(14).width(110),
                    text(item.detail.clone()).size(14)
                ]
                .spacing(8),
            );
        }
        let checks = checks.push(button(text("Check again")).on_press_maybe((!busy).then_some(Message::Recheck)).style(secondary));

        let build: Element<_> = self
            .job_view(JobKind::Build)
            .or_else(|| self.job_view(JobKind::Update))
            .unwrap_or_else(|| {
                let tc_ready = Toolchain::for_paths(&self.paths).ready();
                let explain = if built {
                    format!("Version {} is built. Rebuild it if something went wrong.", self.cfg.installed_version.clone().unwrap_or_default())
                } else if tc_ready {
                    "Recompiles the game from your default.xex on this PC. Takes a few minutes.".to_string()
                } else {
                    "Downloads the build tools once (about 1.3 GB), then recompiles the game from your default.xex on this PC.".to_string()
                };
                column![
                    text(explain).size(14),
                    button(text(if built { "Rebuild" } else { "Build the game" }))
                        .on_press_maybe((!busy && imported && checks_ok).then_some(Message::Build))
                        .style(if built { secondary } else { button::primary }),
                ]
                .spacing(10)
                .into()
            });

        let play: Element<_> = self.job_view(JobKind::Play).unwrap_or_else(|| {
            column![
                button(text("Play").size(22)).padding([12, 40]).on_press_maybe((!busy && built).then_some(Message::Play)),
                text(format!("Profile: {}  ·  saves and settings stay in this profile across updates", self.cfg.profile)).size(13),
            ]
            .spacing(8)
            .into()
        });

        column![
            self.step(1, "Game disc", imported, !imported, disc),
            self.step(2, "Check this PC", imported && checks_ok, imported && !checks_ok, checks.into()),
            self.step(3, "Build", built, imported && checks_ok && !built, build),
            self.step(4, "Play", false, built, play),
        ]
        .spacing(12)
        .into()
    }

    fn settings_view(&self) -> Element<'_, Message> {
        let tab_btn = |label: &'static str, t: Tab| {
            button(text(label)).on_press(Message::Tab(t)).style(if self.tab == t { button::primary } else { secondary })
        };
        let tabs = row![tab_btn("Game settings", Tab::Game), tab_btn("Launcher", Tab::Launcher)].spacing(8);
        let body: Element<_> = match self.tab {
            Tab::Game => self.game_settings(),
            Tab::Launcher => self.launcher_settings(),
        };
        column![tabs, body].spacing(16).into()
    }

    fn playing(&self) -> bool {
        matches!(&self.job, Some(j) if j.kind == JobKind::Play)
    }

    fn game_settings(&self) -> Element<'_, Message> {
        let accent = self.accent();
        let mut pages = row![].spacing(6);
        for id in settings::pages() {
            pages = pages.push(
                button(text(settings::page_title(id)).size(14))
                    .on_press(Message::Page(id))
                    .style(if self.page == id { button::primary } else { button::text }),
            );
        }
        let mut rows = column![].spacing(2);
        for (i, def) in SETTINGS.iter().enumerate().filter(|(_, d)| d.page == self.page) {
            let current = settings::value_of(&self.values, def);
            let labels: Vec<String> = def.offered(&current).iter().map(|c| c.text.to_string()).collect();
            let selected = def.choice_index(&current).map(|i| def.choices[i].text.to_string());
            let picker = pick_list(labels.clone(), selected.or(Some(format!("{current} (custom)"))), move |label: String| {
                let def = &SETTINGS[i];
                let idx = def.choices.iter().position(|c| c.text == label).unwrap_or(0);
                Message::SetSetting(i, def.choices[idx].value.to_string())
            })
            .width(180);
            rows = rows.push(
                container(
                    row![
                        text(def.plain_label()).size(15).width(Length::Fill),
                        picker
                    ]
                    .spacing(16)
                    .align_y(Alignment::Center),
                )
                .padding([10, 4]),
            );
        }
        column![
            text("The same settings as the General, Audio, Controls and Graphics tiles in the game's Settings menu. Changes save to your profile right away; the game reads them at start.").size(14),
            pages,
            container(rows).padding(12).width(Length::Fill).style(move |t: &Theme| card(t, Some(accent)))
        ]
        .spacing(12)
        .into()
    }

    fn launcher_settings(&self) -> Element<'_, Message> {
        let p = self.theme().palette();
        let label = |s: &'static str| text(s).size(15).width(170);
        let mode = if self.paths.portable {
            "Portable: data lives next to the launcher".to_string()
        } else if crate::install::is_installed(&self.paths) {
            "Installed for this user, with a menu entry".to_string()
        } else {
            "Not installed: running from the downloaded file".to_string()
        };
        let mut install_row = row![label("Install"), text(mode).size(14)].spacing(12).align_y(Alignment::Center);
        if !self.paths.portable && !crate::install::is_installed(&self.paths) {
            install_row = install_row
                .push(button(text("Install for this user")).on_press(Message::InstallUser))
                .push(button(text("Make portable")).on_press(Message::MakePortable).style(secondary));
        }

        let uninstall: Element<_> = if self.uninstalled {
            text("Removed.").size(14).into()
        } else if self.confirm_uninstall {
            column![
                text("Remove the game versions, game files, build tools, backups and logs?").size(15),
                checkbox(self.delete_profiles).label("Also delete profiles (saves and settings)").on_toggle(Message::DeleteProfiles),
                row![
                    button(text("Remove GiantsRecomp")).on_press(Message::ConfirmUninstall).style(button::danger),
                    button(text("Keep it")).on_press(Message::CancelUninstall).style(secondary),
                ]
                .spacing(10)
            ]
            .spacing(10)
            .into()
        } else {
            row![
                text("Profiles stay unless you choose to delete them.").size(14),
                space::horizontal(),
                button(text("Uninstall…")).on_press_maybe(self.job.is_none().then_some(Message::Uninstall)).style(button::danger)
            ]
            .align_y(Alignment::Center)
            .into()
        };

        column![
            row![label("Update channel"), pick_list(Channel::ALL, Some(self.cfg.channel), Message::Channel).width(160),
                text("Stable: tested releases. Nightly: daily builds of next. Main: every change to main.").size(13)]
                .spacing(12)
                .align_y(Alignment::Center),
            row![label("Theme"), pick_list([ThemeChoice::Dark, ThemeChoice::Light], Some(self.cfg.theme), Message::Theme).width(160)]
                .spacing(12)
                .align_y(Alignment::Center),
            install_row,
            row![label("Data folder"), text(self.paths.root.display().to_string()).size(14).font(Font::MONOSPACE),
                button(text("Open")).on_press(Message::OpenFolder).style(secondary)]
                .spacing(12)
                .align_y(Alignment::Center),
            text("data/profiles keeps saves and settings, data/versions the built game, cache the build tools, save-backups a copy of your profiles from before each update.")
                .size(13)
                .color(p.text),
            container(uninstall).padding(14).width(Length::Fill).style(|t: &Theme| card(t, Some(t.palette().danger))),
        ]
        .spacing(16)
        .into()
    }
}

fn card(theme: &Theme, edge: Option<Color>) -> container::Style {
    let ext = theme.extended_palette();
    container::Style {
        background: Some(ext.background.weak.color.scale_alpha(0.55).into()),
        border: Border { radius: 8.0.into(), width: 1.0, color: edge.unwrap_or(ext.background.strong.color).scale_alpha(if edge.is_some() { 0.8 } else { 0.5 }) },
        ..container::Style::default()
    }
}

// iced's stock secondary button is 4.4:1 in the dark theme, below WCAG AA.
fn secondary(theme: &Theme, status: button::Status) -> button::Style {
    let dark = theme.extended_palette().is_dark;
    let (bg, hover, fg) = if dark {
        (Color::from_rgb8(0x3A, 0x3D, 0x45), Color::from_rgb8(0x48, 0x4C, 0x56), Color::from_rgb8(0xEC, 0xEA, 0xE4))
    } else {
        (Color::from_rgb8(0xDC, 0xD8, 0xCF), Color::from_rgb8(0xCD, 0xC8, 0xBD), Color::from_rgb8(0x1C, 0x1E, 0x23))
    };
    let base = button::Style { background: Some(bg.into()), text_color: fg, border: Border { radius: 4.0.into(), ..Border::default() }, ..button::Style::default() };
    match status {
        button::Status::Hovered | button::Status::Pressed => button::Style { background: Some(hover.into()), ..base },
        button::Status::Disabled => button::Style { background: Some(bg.scale_alpha(0.5).into()), text_color: fg.scale_alpha(0.45), ..base },
        button::Status::Active => base,
    }
}
