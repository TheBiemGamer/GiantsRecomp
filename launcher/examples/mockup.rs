//! Design mockups of the launcher screens with sample data.
//! `MOCKUP_SHOTS=<dir>` saves every screen in light and dark as PPM and exits.
//! `MOCKUP_ART=<jpg>` shows that picture behind Home (the launcher would read it from the player's disc).

#[path = "../src/look.rs"]
mod look;

use iced::widget::{Space, button, checkbox, column, container, image, pick_list, progress_bar, row, scrollable, slider, stack, text, toggler};
use iced::{Alignment, Border, Color, Element, Length, Padding, Task, Theme};
use look::{BOLD, DISPLAY, Pal, XBOLD, ic, icon};
use std::path::PathBuf;
use std::time::{Duration, Instant};

#[derive(Clone, Copy, Debug, PartialEq)]
enum Screen {
    Welcome,
    Disc,
    Check,
    CheckReady,
    Download,
    Build,
    Done,
    Failed,
    Home,
    HomeNoArt,
    HomeUpdate,
    SettingsGame,
    SettingsLauncher,
    SettingsPortal,
    SettingsPortalFailed,
    Profiles,
}

const ORDER: [(Screen, &str); 16] = [
    (Screen::Welcome, "01-welcome"),
    (Screen::Disc, "02-disc"),
    (Screen::Check, "03-pc-check"),
    (Screen::CheckReady, "03b-pc-check-portal-ready"),
    (Screen::Download, "04-download"),
    (Screen::Build, "05-build"),
    (Screen::Done, "06-done"),
    (Screen::Failed, "07-build-failed"),
    (Screen::Home, "08-home"),
    (Screen::HomeNoArt, "08b-home-art-missing"),
    (Screen::HomeUpdate, "09-home-update"),
    (Screen::SettingsGame, "10-settings-game"),
    (Screen::SettingsLauncher, "11-settings-launcher"),
    (Screen::SettingsPortal, "13-settings-portal-none"),
    (Screen::SettingsPortalFailed, "14-settings-portal-failed"),
    (Screen::Profiles, "12-profiles"),
];

// The sample screens ignore input; the payloads only satisfy the widgets.
#[allow(dead_code)]
#[derive(Debug, Clone)]
enum Msg {
    Tick,
    Shot(iced::window::Screenshot),
    Nop,
    Pick(String),
    Toggle(bool),
    Slide(f32),
}

struct Mock {
    index: usize,
    dark: bool,
    shots: Option<PathBuf>,
    changed: Instant,
    waiting: bool,
    art: Option<image::Handle>,
    logo: Option<image::Handle>,
    backs: [image::Handle; 2],
}

type El<'a> = Element<'a, Msg>;

fn main() -> iced::Result {
    let mut app = iced::application(Mock::boot, Mock::update, Mock::view)
        .title("GiantsRecomp")
        .theme(|m: &Mock| if m.dark { Theme::Dark } else { Theme::Light })
        .subscription(|_| iced::time::every(Duration::from_millis(250)).map(|_| Msg::Tick))
        .window_size((1280.0, 800.0))
        .resizable(false)
        .default_font(look::BODY);
    // The disc's dashboard icon once the game files are in; our own plain icon before that.
    let icon_file = std::env::var_os("MOCKUP_ICON").map(PathBuf::from).unwrap_or_else(|| PathBuf::from("packaging/giantsrecomp-launcher.png"));
    if let Some(icon) = std::fs::read(icon_file).ok().and_then(|b| iced::window::icon::from_file_data(&b, None).ok()) {
        app = app.window(iced::window::Settings { size: iced::Size::new(1280.0, 800.0), resizable: false, icon: Some(icon), ..Default::default() });
    }
    for f in look::FONTS {
        app = app.font(f);
    }
    app.run()
}

impl Mock {
    fn boot() -> Mock {
        let start = std::env::var("MOCKUP_SCREEN").ok().and_then(|s| ORDER.iter().position(|o| o.1.contains(&s))).unwrap_or(0);
        Mock {
            index: start,
            dark: std::env::var_os("MOCKUP_DARK").is_some(),
            shots: std::env::var_os("MOCKUP_SHOTS").map(PathBuf::from),
            changed: Instant::now(),
            waiting: false,
            art: std::env::var_os("MOCKUP_ART").map(|p| image::Handle::from_path(PathBuf::from(p))),
            logo: std::env::var_os("MOCKUP_LOGO").map(|p| image::Handle::from_path(PathBuf::from(p))),
            backs: {
                let kind = match std::env::var("MOCKUP_BACKDROP").as_deref() {
                    Ok("horizon") => look::Backdrop::Horizon,
                    Ok("rays") => look::Backdrop::Rays,
                    _ => look::Backdrop::Ridges,
                };
                [look::LIGHT, look::DARK].map(|p| image::Handle::from_rgba(1280, 800, look::backdrop(p, kind, 1280, 800)))
            },
        }
    }

    fn update(&mut self, msg: Msg) -> Task<Msg> {
        match msg {
            Msg::Tick => {
                // Give the window time to draw the new screen before the screenshot.
                if self.shots.is_some() && !self.waiting && self.changed.elapsed() > Duration::from_millis(900) {
                    self.waiting = true;
                    return iced::window::latest().and_then(iced::window::screenshot).map(Msg::Shot);
                }
            }
            Msg::Shot(shot) => {
                let dir = self.shots.clone().unwrap();
                let _ = std::fs::create_dir_all(&dir);
                let name = format!("{}-{}.ppm", ORDER[self.index].1, if self.dark { "dark" } else { "light" });
                let mut data = format!("P6\n{} {}\n255\n", shot.size.width, shot.size.height).into_bytes();
                for px in shot.rgba.chunks_exact(4) {
                    data.extend_from_slice(&px[..3]);
                }
                let _ = std::fs::write(dir.join(name), data);
                self.waiting = false;
                self.changed = Instant::now();
                if !self.dark {
                    self.dark = true;
                } else {
                    self.dark = false;
                    self.index += 1;
                    if self.index == ORDER.len() || std::env::var_os("MOCKUP_SCREEN").is_some() {
                        return iced::exit();
                    }
                }
            }
            _ => {}
        }
        Task::none()
    }

    fn pal(&self) -> Pal {
        if self.dark { look::DARK } else { look::LIGHT }
    }

    fn view(&self) -> El<'_> {
        let p = self.pal();
        let screen = ORDER[self.index].0;
        let body = match screen {
            Screen::Welcome => welcome(p),
            Screen::Disc => disc(p),
            Screen::Check => check(p, Portal::NeedsAccess),
            Screen::CheckReady => check(p, Portal::Ready),
            Screen::Download => download(p),
            Screen::Build => build(p),
            Screen::Done => done(p),
            Screen::Failed => failed(p),
            Screen::Home => home(p, self.art.clone(), false),
            Screen::HomeNoArt => home(p, None, false),
            Screen::HomeUpdate => home(p, self.art.clone(), true),
            Screen::SettingsGame => settings_game(p),
            Screen::SettingsLauncher => settings_launcher(p),
            Screen::SettingsPortal => settings_portal(p, Portal::NotPlugged),
            Screen::SettingsPortalFailed => settings_portal(p, Portal::Failed),
            Screen::Profiles => profiles(p),
        };
        let wizard = (screen as usize) <= Screen::Failed as usize;
        // Before the disc step the game files are not on this PC yet, so the header shows our own mark.
        // HomeNoArt stands for an unreadable nxeart, which holds the logo too.
        let logo = if matches!(screen, Screen::Welcome | Screen::Disc | Screen::HomeNoArt) { None } else { self.logo.clone() };
        let page = column![top_bar(p, screen, wizard, logo), body].height(Length::Fill);
        let back = image(self.backs[p.dark as usize].clone()).width(Length::Fill).height(Length::Fill).content_fit(iced::ContentFit::Fill);
        stack![back, page].into()
    }
}

// ---------- shared pieces ----------

fn top_bar(p: Pal, screen: Screen, wizard: bool, logo: Option<image::Handle>) -> El<'static> {
    let plain = container(text("G").font(DISPLAY).size(34).color(p.on_gold))
        .center(54)
        .style(move |_| container::Style {
            background: Some(p.gold.into()),
            border: Border { radius: 12.0.into(), width: 2.0, color: p.gold_edge },
            ..Default::default()
        });
    // nxeslot.jpg is 420x320 with the logo in the middle; the crop drops the empty sky above and below.
    let mark: El = match logo {
        Some(h) => container(image(h).crop(iced::Rectangle { x: 10, y: 52, width: 400, height: 206 }).width(97).height(50).border_radius(10.0))
            .padding(2)
            .style(move |_| container::Style { border: Border { radius: 12.0.into(), width: 2.0, color: p.gold_edge }, ..Default::default() })
            .into(),
        None => plain.into(),
    };
    let brand = row![mark, text("GiantsRecomp").font(DISPLAY).size(28).color(p.on_sky)].spacing(12).align_y(Alignment::Center);
    let music_on = !matches!(screen, Screen::Welcome | Screen::Disc);
    let music = container(
        row![
            icon(if music_on { ic::MUSIC } else { ic::MUTE }, 16, if music_on { p.text } else { p.muted }),
            text(if music_on { "Title theme" } else { "Music after the disc step" }).size(14).font(BOLD).color(if music_on { p.text } else { p.muted }),
        ]
        .spacing(8)
        .align_y(Alignment::Center),
    )
    .padding([7, 14])
    .style(move |_| container::Style {
        background: Some(Color { a: 0.85, ..p.panel }.into()),
        border: Border { radius: 20.0.into(), width: 2.0, color: p.panel_edge },
        ..Default::default()
    });
    let mut bar = row![brand].spacing(16).align_y(Alignment::Center);
    if !wizard {
        let tab = |label: &'static str, ico: char, on: bool| -> El<'static> {
            let content = row![icon(ico, 17, if on { p.on_gold } else { p.on_sky }), text(label).font(XBOLD).size(16)].spacing(8).align_y(Alignment::Center);
            let b = button(content).padding([9, 18]).on_press(Msg::Nop);
            if on { b.style(look::gold(p)).into() } else { b.style(look::quiet(p, p.on_sky)).into() }
        };
        let on = |s: &[Screen]| s.contains(&screen);
        bar = bar.push(Space::new().width(24)).push(
            row![
                tab("Play", ic::PLAY, on(&[Screen::Home, Screen::HomeNoArt, Screen::HomeUpdate])),
                tab("Profiles", ic::USERS, on(&[Screen::Profiles])),
                tab("Settings", ic::SETTINGS, on(&[Screen::SettingsGame, Screen::SettingsLauncher, Screen::SettingsPortal, Screen::SettingsPortalFailed])),
            ]
            .spacing(6),
        );
    }
    bar = bar.push(Space::new().width(Length::Fill)).push(music);
    bar = bar.push(text(if wizard { "Setup" } else { "Stable · 0.3.0" }).size(14).font(BOLD).color(p.on_sky_muted));
    container(bar).padding(Padding { top: 14.0, right: 32.0, bottom: 8.0, left: 32.0 }).width(Length::Fill).into()
}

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
        let dot = container(glyph).center(30).style(move |_| container::Style {
            background: Some(dot_bg.into()),
            border: Border { radius: 15.0.into(), width: 2.0, color: edge },
            ..Default::default()
        });
        let label = text(*name).size(15).font(if now { XBOLD } else { BOLD }).color(if now || done { p.on_sky } else { p.on_sky_muted });
        r = r.push(row![dot, label].spacing(8).align_y(Alignment::Center));
        if i + 1 < STEPS.len() {
            let c = if done { p.ok } else { Color { a: 0.45, ..p.on_sky_muted } };
            r = r.push(container(Space::new()).width(Length::Fill).height(3).style(move |_| look::fill(c, 2.0)));
        }
    }
    container(r).padding([0, 32]).width(Length::Fill).into()
}

fn heading<'a>(p: Pal, title: &'a str, sub: &'a str) -> El<'a> {
    column![
        text(title).font(DISPLAY).size(52).color(p.on_sky).line_height(1.05),
        text(sub).size(18).color(p.on_sky_muted).line_height(1.4).width(Length::Fixed(700.0)),
    ]
    .spacing(10)
    .into()
}

fn card<'a>(p: Pal, content: impl Into<El<'a>>) -> container::Container<'a, Msg> {
    container(content).padding(22).width(Length::Fill).style(move |_| look::panel(p))
}

fn section<'a>(p: Pal, label: &'a str) -> El<'a> {
    text(label.to_uppercase()).font(XBOLD).size(13).color(p.muted).into()
}

#[derive(Clone, Copy)]
enum St {
    Ok,
    Busy,
    Wait,
    Bad,
}

fn status_row<'a>(p: Pal, ico: char, label: &'a str, value: &'a str, st: St) -> El<'a> {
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

/// The right-hand panel of every setup step: what is ready, and the next action.
fn side<'a>(p: Pal, rows: [(char, &'a str, &'a str, St); 5], action: El<'a>, under: El<'a>) -> El<'a> {
    let mut list = column![].spacing(16);
    for (ico, l, v, st) in rows {
        list = list.push(status_row(p, ico, l, v, st));
    }
    banner_panel(p, "Your setup", column![list, Space::new().height(Length::Fill), action, under].spacing(14).align_x(Alignment::Center).into())
}

/// A panel with a gold title band on top, like the game's menu boxes.
fn banner_panel<'a>(p: Pal, title: &'a str, body: El<'a>) -> El<'a> {
    let band = container(text(title).font(DISPLAY).size(28).color(p.on_gold)).padding([10, 24]).width(Length::Fill).style(move |_| look::band(p));
    container(column![band, container(body).padding(Padding { top: 20.0, right: 24.0, bottom: 24.0, left: 24.0 }).height(Length::Fill)])
        .padding(2)
        .width(380)
        .height(Length::Fill)
        .style(move |_| look::panel(p))
        .into()
}

fn gold_btn<'a>(p: Pal, label: &'a str, ico: char, size: f32, enabled: bool) -> El<'a> {
    let content = row![text(label).font(XBOLD).size(size), icon(ico, size, if enabled { p.on_gold } else { p.muted })]
        .spacing(10)
        .align_y(Alignment::Center);
    button(container(content).center_x(Length::Fill))
        .padding([(size * 0.75) as u16, 24])
        .width(Length::Fill)
        .on_press_maybe(enabled.then_some(Msg::Nop))
        .style(look::gold(p))
        .into()
}

fn second_btn<'a>(p: Pal, label: &'a str, ico: char) -> button::Button<'a, Msg> {
    button(row![icon(ico, 16, p.text), text(label).font(BOLD).size(15)].spacing(8).align_y(Alignment::Center))
        .padding([9, 16])
        .on_press(Msg::Nop)
        .style(look::second(p))
}

fn tick<'a>(p: Pal, on: bool, label: &'a str) -> El<'a> {
    checkbox(on)
        .label(label)
        .on_toggle(Msg::Toggle)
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

fn link<'a>(p: Pal, label: &'a str) -> El<'a> {
    button(text(label).font(BOLD).size(15)).padding([6, 12]).on_press(Msg::Nop).style(look::quiet(p, p.link)).into()
}

fn bar<'a>(p: Pal, v: f32, h: f32) -> El<'a> {
    progress_bar(0.0..=1.0, v)
        .girth(h)
        .style(move |_| progress_bar::Style {
            background: p.track.into(),
            bar: p.link.into(),
            border: Border { radius: (h / 2.0).into(), ..Border::default() },
        })
        .into()
}

fn wizard<'a>(p: Pal, step: usize, failed: bool, left: El<'a>, right: El<'a>) -> El<'a> {
    column![
        steps(p, step, failed),
        row![container(scrollable(left).spacing(6)).width(Length::Fill).height(Length::Fill), right]
            .spacing(32)
            .padding(Padding { top: 24.0, right: 32.0, bottom: 32.0, left: 32.0 })
            .height(Length::Fill),
    ]
    .spacing(6)
    .into()
}

// ---------- setup steps ----------

fn welcome(p: Pal) -> El<'static> {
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
    let point = |ok: bool, t: &'static str| -> El<'static> {
        row![icon(if ok { ic::CHECK } else { ic::X }, 17, if ok { p.ok } else { p.bad }), text(t).size(15)].spacing(10).align_y(Alignment::Center).into()
    };
    let left = column![
        heading(p, "Let's build your game.", "GiantsRecomp turns your own Skylanders Giants disc into a PC game. Your PC does the build, so no game files are downloaded."),
        card(p, column![
            section(p, "How it works"),
            how("1", "Pick your disc", "An ISO file or a folder with the game files."),
            how("2", "Let your PC build it", "A few minutes. You can keep using your PC."),
            how("3", "Play", "Saves and settings stay safe across updates."),
        ].spacing(16)),
        row![
            card(p, column![section(p, "What it is"), point(true, "A PC version of the disc you own"), point(true, "Free and open source"), point(true, "Works with your portal")].spacing(10)),
            card(p, column![section(p, "What it isn't"), point(false, "The game itself: bring your disc"), point(false, "Official: it is a fan project"), point(false, "A download of game files")].spacing(10)),
        ]
        .spacing(20),
    ]
    .spacing(22);
    let choice = |title: &'static str, d: &'static str, on: bool| -> El<'static> {
        let edge = if on { p.gold_edge } else { p.panel_edge };
        container(
            row![
                container(if on { container(Space::new()).center(10).style(move |_| look::fill(p.gold_edge, 5.0)) } else { container(Space::new()) })
                    .center(20)
                    .style(move |_| look::ring(edge, 10.0)),
                column![text(title).font(XBOLD).size(15), text(d).size(13).color(p.muted)].spacing(2),
            ]
            .spacing(12)
            .align_y(Alignment::Center),
        )
        .padding(12)
        .width(Length::Fill)
        .style(move |_| container::Style {
            background: Some(if on { p.inset } else { Color::TRANSPARENT }.into()),
            border: Border { radius: 14.0.into(), width: 2.0, color: edge },
            ..Default::default()
        })
        .into()
    };
    let need = |ico: char, t: &'static str| -> El<'static> {
        row![icon(ico, 16, p.muted), text(t).size(14).color(p.muted)].spacing(10).align_y(Alignment::Center).into()
    };
    let right = banner_panel(
        p,
        "Where it goes",
        column![
            choice("Install for me", "Adds a menu entry. Recommended.", true),
            choice("Portable", "Keeps everything next to the launcher.", false),
            Space::new().height(4),
            section(p, "You need"),
            need(ic::DISC, "Your Skylanders Giants disc, as ISO or folder"),
            need(ic::DRIVE, "About 14 GB of free space"),
            need(ic::CLOUD_DOWN, "Internet once, for 1.3 GB of build tools"),
            Space::new().height(Length::Fill),
            gold_btn(p, "Get started", ic::ARROW, 20.0, true),
            container(link(p, "I already have it set up")).center_x(Length::Fill),
        ]
        .spacing(12)
        .into(),
    );
    wizard(p, 0, false, left.into(), right.into())
}

fn disc(p: Pal) -> El<'static> {
    let drop = container(
        column![
            icon(ic::DISC, 44, p.link),
            text("Drop an ISO file or game folder here").font(XBOLD).size(18),
            row![second_btn(p, "Choose ISO file…", ic::FILE), second_btn(p, "Choose folder…", ic::FOLDER_OPEN), second_btn(p, "Search again", ic::REFRESH)].spacing(10),
        ]
        .spacing(12)
        .align_x(Alignment::Center),
    )
    .padding(22)
    .center_x(Length::Fill)
    .style(move |_| container::Style { border: Border { radius: 16.0.into(), width: 2.0, color: p.panel_edge }, background: Some(p.inset.into()), ..Default::default() });
    let found = container(
        column![
            row![
                icon(ic::DISC, 22, p.text),
                column![text("giants-xgd2.iso").font(XBOLD).size(16), text("~/Games/Xbox 360 · 7.8 GB").size(14).color(p.muted)].spacing(1).width(Length::Fill),
                text("Copying game files… 64 %").font(BOLD).size(14).color(p.link),
            ]
            .spacing(12)
            .align_y(Alignment::Center),
            bar(p, 0.64, 10.0),
            text("level/Chapter05_Mesh.bld · 412 of 1 027 files").size(13).color(p.muted),
        ]
        .spacing(10),
    )
    .padding(16)
    .style(move |_| container::Style { border: Border { radius: 16.0.into(), width: 3.0, color: p.gold }, background: Some(p.panel.into()), ..Default::default() });
    let other = container(
        row![
            icon(ic::FOLDER, 22, p.muted),
            column![text("Skylanders Giants (folder)").font(BOLD).size(16), text("/mnt/usb/games/giants · not checked").size(14).color(p.muted)].spacing(1).width(Length::Fill),
            icon(ic::CHEVRON, 18, p.muted),
        ]
        .spacing(12)
        .align_y(Alignment::Center),
    )
    .padding(16)
    .style(move |_| look::inset(p));
    let left = column![
        heading(p, "Your copy of the game.", "Pick a disc image (.iso) or a folder with default.xex. It never leaves this PC."),
        card(p, column![section(p, "Game disc"), drop, section(p, "Found on this PC"), found, other].spacing(14)),
    ]
    .spacing(22);
    let right = side(
        p,
        [
            (ic::DISC, "Game disc", "Copying… 64 %", St::Busy),
            (ic::SHIELD, "Disc check", "default.xex matches the known release", St::Ok),
            (ic::DRIVE, "Disk space", "959 GB free, 14 GB needed", St::Ok),
            (ic::CPU, "This PC", "Not checked yet", St::Wait),
            (ic::HAMMER, "Game build", "Waiting", St::Wait),
        ],
        gold_btn(p, "Next: check this PC", ic::ARROW, 18.0, false),
        link(p, "Back"),
    );
    wizard(p, 1, false, left.into(), right)
}

fn check(p: Pal, portal: Portal) -> El<'static> {
    let item = |ico: char, t: &'static str, v: &'static str, note: &'static str, st: St| -> El<'static> {
        let (c, word) = match st {
            St::Ok => (p.ok, "Ready"),
            St::Wait => (p.muted, "Not needed"),
            St::Bad => (p.bad, "Problem"),
            St::Busy => (p.warn, "Slow"),
        };
        container(
            row![
                container(icon(ico, 22, p.text)).center(44).style(move |_| look::fill(p.inset, 14.0)),
                column![
                    row![text(t).font(XBOLD).size(17).width(Length::Fill), chip(p, c, word)].align_y(Alignment::Center),
                    text(v).font(BOLD).size(15),
                    text(note).size(13).color(p.muted),
                ]
                .spacing(2),
            ]
            .spacing(14),
        )
        .padding(16)
        .width(Length::Fill)
        .style(move |_| look::panel(p))
        .into()
    };
    let left = column![
        heading(p, "Checking your PC.", "Checked again before each build, so an update never stops halfway for lack of space."),
        row![
            item(ic::CPU, "Processor", "AMD Ryzen 5 7600 · 12 threads", "Builds in about 2½ minutes here.", St::Ok),
            item(ic::MEMORY, "Memory", "32 GB", "8 GB needed.", St::Ok)
        ]
        .spacing(16),
        row![
            item(ic::MONITOR, "Graphics", "AMD Radeon RX 7600 · Vulkan 1.3", "Vulkan 1.2 or newer needed.", St::Ok),
            item(ic::DRIVE, "Disk space", "959 GB free on /home", "14 GB for the game, tools and build.", St::Ok)
        ]
        .spacing(16),
        row![
            item(ic::WRENCH, "Build helper", "Not needed on Linux", "On Windows: Visual Studio Build Tools.", St::Wait),
            item(ic::CLOUD_DOWN, "Internet", "github.com reachable", "Only for tools and updates.", St::Ok)
        ]
        .spacing(16),
        portal_card(p, portal),
    ]
    .spacing(16);
    let right = side(
        p,
        [
            (ic::DISC, "Game disc", "Skylanders Giants · verified", St::Ok),
            (ic::CPU, "This PC", "Ready to build", St::Ok),
            (ic::DRIVE, "Disk space", "959 GB free, 14 GB needed", St::Ok),
            (ic::DOWNLOAD, "Build tools", "1.3 GB to download", St::Wait),
            (ic::HAMMER, "Game build", "Waiting", St::Wait),
        ],
        gold_btn(p, "Next: download tools", ic::ARROW, 18.0, true),
        link(p, "Check again"),
    );
    wizard(p, 2, false, left.into(), right)
}

/// What the launcher knows about a Portal of Power on Linux. Windows needs no rule, so it shows none of this.
#[derive(Clone, Copy, PartialEq)]
enum Portal {
    NotPlugged,
    NeedsAccess,
    Ready,
    Failed,
}

fn chip<'a>(p: Pal, c: Color, word: &'a str) -> El<'a> {
    container(text(word).font(XBOLD).size(13).color(c))
        .padding([2, 10])
        .style(move |_| container::Style { background: Some(p.panel.into()), border: Border { radius: 10.0.into(), width: 2.0, color: c }, ..Default::default() })
        .into()
}

fn portal_card(p: Pal, st: Portal) -> El<'static> {
    let (c, word, title, note) = match st {
        Portal::NeedsAccess => (p.warn, "Needs access", "Portal found, but the game can't use it yet", "Linux needs a permission rule once. You type your password one time."),
        Portal::Ready => (p.ok, "Ready", "Xbox 360 portal is ready", "The access rule is installed and the game can open the portal."),
        Portal::NotPlugged => (p.muted, "Not plugged in", "No portal plugged in", "Set it up now, so a portal works as soon as you plug it in."),
        Portal::Failed => (p.bad, "Failed", "Portal access was not set up", "The password window did not open: no polkit agent is running."),
    };
    let action: El = match st {
        Portal::NeedsAccess => button(row![icon(ic::SHIELD, 17, p.on_gold), text("Allow portal access").font(XBOLD).size(16)].spacing(8).align_y(Alignment::Center))
            .padding([12, 20])
            .on_press(Msg::Nop)
            .style(look::gold(p))
            .into(),
        Portal::NotPlugged => second_btn(p, "Allow portal access", ic::SHIELD).into(),
        Portal::Ready => link(p, "Check again"),
        Portal::Failed => button(row![icon(ic::REFRESH, 17, p.on_gold), text("Try again").font(XBOLD).size(16)].spacing(8).align_y(Alignment::Center))
            .padding([12, 20])
            .on_press(Msg::Nop)
            .style(look::gold(p))
            .into(),
    };
    let head = row![
        container(icon(ic::DISC, 22, p.text)).center(44).style(move |_| look::fill(p.inset, 14.0)),
        column![
            row![text("Portal of Power").font(XBOLD).size(17), chip(p, c, word)].spacing(10).align_y(Alignment::Center),
            text(title).font(BOLD).size(15),
            text(note).size(13).color(p.muted),
        ]
        .spacing(2)
        .width(Length::Fill),
        action,
    ]
    .spacing(14)
    .align_y(Alignment::Center);
    let mut body = column![head].spacing(12);
    if st == Portal::Failed {
        let mono = |t: &'static str| text(t).font(iced::Font::MONOSPACE).size(13);
        body = body.push(
            container(column![
                text("Or run these commands in a terminal:").size(14).color(p.muted),
                mono("cd ~/.local/share/giantsrecomp-launcher/cache"),
                mono("sudo install -m 0644 70-skylanders-portal.rules /etc/udev/rules.d/"),
                mono("sudo udevadm control --reload"),
                mono("sudo udevadm trigger --action=change --subsystem-match=usb --subsystem-match=hidraw"),
            ].spacing(5))
            .padding(14)
            .width(Length::Fill)
            .style(move |_| look::inset(p)),
        );
        body = body.push(row![second_btn(p, "Copy commands", ic::COPY), second_btn(p, "Show the rule file", ic::FILE)].spacing(10));
    }
    let rim = match st {
        Portal::NeedsAccess => Some(p.gold),
        Portal::Failed => Some(p.bad),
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

fn download(p: Pal) -> El<'static> {
    let item = |name: &'static str, what: &'static str, size: &'static str, v: f32| -> El<'static> {
        let state: El = if v >= 1.0 {
            row![icon(ic::CHECK, 16, p.ok), text("Done").font(BOLD).size(14).color(p.ok)].spacing(6).align_y(Alignment::Center).into()
        } else if v > 0.0 {
            text(format!("{:.0} %", v * 100.0)).font(BOLD).size(14).color(p.link).into()
        } else {
            text("Waiting").font(BOLD).size(14).color(p.muted).into()
        };
        column![
            row![
                container(icon(ic::PACKAGE, 18, p.text)).center(36).style(move |_| look::fill(p.inset, 12.0)),
                column![text(name).font(XBOLD).size(16), text(what).size(14).color(p.muted)].spacing(1).width(Length::Fill),
                text(size).size(14).color(p.muted),
                container(state).width(80).align_x(Alignment::End),
            ]
            .spacing(12)
            .align_y(Alignment::Center),
            bar(p, v, 6.0),
        ]
        .spacing(8)
        .into()
    };
    let left = column![
        heading(p, "Getting the build tools.", "Downloaded once and shared by every update. Each file is checked against a fixed checksum before use."),
        card(p, column![
            row![
                text("540 of 1 288 MB").font(DISPLAY).size(30).width(Length::Fill),
                text("24 MB/s · about 30 s left").font(BOLD).size(15).color(p.muted),
            ].align_y(Alignment::Center),
            bar(p, 0.42, 14.0),
        ].spacing(12)),
        card(p, column![
            item("Game kit", "GiantsRecomp 0.3.0 for Linux: engine and launcher parts", "20 MB", 1.0),
            item("Compiler", "LLVM 23.1.7: clang and the lld linker", "1 201 MB", 0.45),
            item("Build system", "CMake 4.5.1", "67 MB", 0.0),
            item("Build runner", "Ninja 1.13.2", "0.1 MB", 0.0),
        ].spacing(18)),
    ]
    .spacing(22);
    let right = side(
        p,
        [
            (ic::DISC, "Game disc", "Skylanders Giants · verified", St::Ok),
            (ic::CPU, "This PC", "Ready to build", St::Ok),
            (ic::DRIVE, "Disk space", "959 GB free, 14 GB needed", St::Ok),
            (ic::DOWNLOAD, "Build tools", "Downloading… 42 %", St::Busy),
            (ic::HAMMER, "Game build", "Waiting", St::Wait),
        ],
        gold_btn(p, "Next: build", ic::ARROW, 18.0, false),
        link(p, "Pause download"),
    );
    wizard(p, 3, false, left.into(), right)
}

fn stage<'a>(p: Pal, t: &'a str, d: &'a str, st: St) -> El<'a> {
    let (c, mark) = match st {
        St::Ok => (p.ok, ic::CHECK),
        St::Busy => (p.link, ic::REFRESH),
        St::Bad => (p.bad, ic::X),
        St::Wait => (p.muted, ic::CIRCLE),
    };
    let dot_bg = match st {
        St::Ok => p.ok,
        St::Bad => p.bad,
        _ => Color::TRANSPARENT,
    };
    let fg = match st {
        St::Ok => p.on_ok,
        St::Bad => if p.dark { p.on_ok } else { Color::WHITE },
        _ => c,
    };
    row![
        container(if matches!(st, St::Wait) { icon(' ', 15, fg) } else { icon(mark, 15, fg) }).center(28).style(move |_| container::Style {
            background: Some(dot_bg.into()),
            border: Border { radius: 14.0.into(), width: 2.0, color: c },
            ..Default::default()
        }),
        text(t).font(if matches!(st, St::Busy | St::Bad) { XBOLD } else { BOLD }).size(16).color(if matches!(st, St::Wait) { p.muted } else { p.text }).width(Length::Fill),
        text(d).size(14).color(if matches!(st, St::Busy) { p.link } else if matches!(st, St::Bad) { p.bad } else { p.muted }),
    ]
    .spacing(12)
    .align_y(Alignment::Center)
    .into()
}

fn build(p: Pal) -> El<'static> {
    let left = column![
        heading(p, "Building your game.", "About 2½ minutes on this PC (12 threads). You can keep using it meanwhile."),
        card(p, column![
            row![
                text("61 %").font(DISPLAY).size(56).width(Length::Fill),
                column![text("About 1 minute left").font(XBOLD).size(17), text("Started 21:04").size(14).color(p.muted)].align_x(Alignment::End),
            ].align_y(Alignment::Center),
            bar(p, 0.61, 16.0),
        ].spacing(12)),
        card(p, column![
            stage(p, "Reading your game files", "default.xex", St::Ok),
            stage(p, "Translating the game to PC code", "1 043 parts", St::Ok),
            stage(p, "Compiling", "812 of 1 043", St::Busy),
            stage(p, "Putting it together", "", St::Wait),
            stage(p, "Final checks", "", St::Wait),
            container(text("[812/1043] Building CXX object generated/default/default_recomp.42.cpp.o").font(iced::Font::MONOSPACE).size(13).color(p.muted))
                .padding(12).width(Length::Fill).style(move |_| look::inset(p)),
            row![link(p, "Show full build log"), Space::new().width(Length::Fill), tick(p, true, "Play when it's done")].align_y(Alignment::Center),
        ].spacing(14)),
    ]
    .spacing(22);
    let right = side(
        p,
        [
            (ic::DISC, "Game disc", "Skylanders Giants · verified", St::Ok),
            (ic::CPU, "This PC", "Ready to build", St::Ok),
            (ic::DRIVE, "Disk space", "945 GB free", St::Ok),
            (ic::DOWNLOAD, "Build tools", "Installed", St::Ok),
            (ic::HAMMER, "Game build", "Compiling… 61 %", St::Busy),
        ],
        button(container(text("Stop the build").font(XBOLD).size(17)).center_x(Length::Fill)).padding([14, 24]).width(Length::Fill).on_press(Msg::Nop).style(look::second(p)).into(),
        text("You can start it again later; finished parts are kept.").size(13).color(p.muted).into(),
    );
    wizard(p, 4, false, left.into(), right)
}

fn done(p: Pal) -> El<'static> {
    let medal = container(icon(ic::CHECK, 52, p.on_ok)).center(104).style(move |_| container::Style {
        background: Some(p.ok.into()),
        border: Border { radius: 52.0.into(), width: 5.0, color: p.gold },
        shadow: iced::Shadow { color: p.gold_edge, offset: iced::Vector::new(0.0, 6.0), blur_radius: 0.0 },
        ..Default::default()
    });
    let left = column![
        row![
            medal,
            heading(p, "Your game is ready!", "Version 0.3.0 is built and installed. Saves and settings live in the profile Default."),
        ].spacing(28).align_y(Alignment::Center),
        card(p, column![
            section(p, "Before you play"),
            tick(p, true, "Add GiantsRecomp to the app menu"),
            tick(p, false, "Add a desktop shortcut"),
            row![icon(ic::GAMEPAD, 18, p.muted), text("Controller found: Xbox Wireless Controller").size(15).color(p.muted)].spacing(8).align_y(Alignment::Center),
            row![icon(ic::DISC, 18, p.muted), text("Portal of Power: not connected. Use the virtual portal or plug it in.").size(15).color(p.muted)].spacing(8).align_y(Alignment::Center),
        ].spacing(14)),
        row![
            tip(p, ic::USERS, "Profiles", "Give each player their own saves and figures."),
            tip(p, ic::SETTINGS, "Settings", "Change graphics and controls here or in the game."),
            tip(p, ic::CLOUD_DOWN, "Updates", "The launcher rebuilds new versions for you."),
        ].spacing(20),
    ]
    .spacing(28);
    let right = side(
        p,
        [
            (ic::DISC, "Game disc", "Skylanders Giants · verified", St::Ok),
            (ic::CPU, "This PC", "Ready", St::Ok),
            (ic::DRIVE, "Disk space", "946 GB free", St::Ok),
            (ic::DOWNLOAD, "Build tools", "Installed", St::Ok),
            (ic::HAMMER, "Game build", "Version 0.3.0 · built in 2 min 31 s", St::Ok),
        ],
        gold_btn(p, "Play", ic::PLAY, 26.0, true),
        link(p, "Go to Home"),
    );
    wizard(p, 5, false, left.into(), right)
}

fn failed(p: Pal) -> El<'static> {
    let err = container(
        column![
            row![icon(ic::ALERT, 22, p.bad), text("Compiling stopped at part 812 of 1 043").font(XBOLD).size(19).color(p.text)].spacing(10).align_y(Alignment::Center),
            text("The compiler ran out of memory. Close other programs, or lower \"Build jobs\" in Settings › Launcher, then try again. Finished parts are kept.").size(15).line_height(1.4),
            container(column![
                text("clang++: error: unable to execute command: Killed").font(iced::Font::MONOSPACE).size(13),
                text("clang++: error: clang frontend command failed due to signal").font(iced::Font::MONOSPACE).size(13),
                text("ninja: build stopped: subcommand failed.").font(iced::Font::MONOSPACE).size(13),
            ].spacing(4)).padding(14).width(Length::Fill).style(move |_| look::inset(p)),
            row![second_btn(p, "Copy log", ic::COPY), second_btn(p, "Open log folder", ic::FOLDER_OPEN), second_btn(p, "Report this problem", ic::LINK)].spacing(10),
        ]
        .spacing(14),
    )
    .padding(22)
    .width(Length::Fill)
    .style(move |_| look::panel_rim(p, p.bad));
    let left = column![
        heading(p, "The build stopped.", "Nothing is lost: your disc files, tools and saves are still here."),
        err,
        card(p, column![
            stage(p, "Reading your game files", "", St::Ok),
            stage(p, "Translating the game to PC code", "", St::Ok),
            stage(p, "Compiling", "Stopped at 812 of 1 043", St::Bad),
        ].spacing(12)),
    ]
    .spacing(22);
    let right = side(
        p,
        [
            (ic::DISC, "Game disc", "Skylanders Giants · verified", St::Ok),
            (ic::CPU, "This PC", "Memory ran out during the build", St::Bad),
            (ic::DRIVE, "Disk space", "945 GB free", St::Ok),
            (ic::DOWNLOAD, "Build tools", "Installed", St::Ok),
            (ic::HAMMER, "Game build", "Stopped", St::Bad),
        ],
        gold_btn(p, "Try again", ic::REFRESH, 18.0, true),
        link(p, "Change build settings"),
    );
    wizard(p, 4, true, left.into(), right)
}

fn tip<'a>(p: Pal, ico: char, t: &'a str, d: &'a str) -> El<'a> {
    card(p, column![
        container(icon(ico, 22, p.on_gold)).center(44).style(move |_| container::Style {
            background: Some(p.gold.into()),
            border: Border { radius: 14.0.into(), width: 2.0, color: p.gold_edge },
            ..Default::default()
        }),
        text(t).font(XBOLD).size(17),
        text(d).size(14).color(p.muted).line_height(1.35),
    ].spacing(8))
    .into()
}

// ---------- after setup ----------

fn home(p: Pal, art: Option<image::Handle>, update: bool) -> El<'static> {
    let play = button(row![icon(ic::PLAY, 30, p.on_gold), text("Play").font(DISPLAY).size(40)].spacing(14).align_y(Alignment::Center))
        .padding([16, 44])
        .on_press(Msg::Nop)
        .style(look::gold(p));
    let profile = pick_list(["Noah", "Kids", "Speedrun"].map(String::from).to_vec(), Some("Noah".to_string()), Msg::Pick)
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
    let stat = |ico: char, label: &'static str, v: &'static str| -> El<'static> {
        row![
            container(icon(ico, 18, p.text)).center(36).style(move |_| look::fill(p.inset, 12.0)),
            column![text(label.to_uppercase()).font(XBOLD).size(12).color(p.muted), text(v).font(BOLD).size(16)].spacing(1),
        ]
        .spacing(10)
        .align_y(Alignment::Center)
        .width(Length::Fill)
        .into()
    };
    let stats = card(p, row![stat(ic::CLOCK, "Last played", "Today, 20:12"), stat(ic::SHIELD, "Saves", "3 slots · backed up"), stat(ic::DISC, "Portal", "Both · none plugged in")].spacing(16)).padding([16, 20]);
    let installed = row![icon(ic::CHECK, 16, p.on_sky_muted), text("Installed · version 0.3.0 · Stable").font(BOLD).size(15).color(p.on_sky_muted)].spacing(8).align_y(Alignment::Center);
    let actions = row![play, column![text("PROFILE").font(XBOLD).size(13).color(p.on_sky_muted), profile].spacing(4)].spacing(24).align_y(Alignment::End);
    // The hero shows the art from the player's disc; without it, a plain sky card with the title keeps the space calm.
    let hero: El = match art {
        Some(handle) => image(handle).width(Length::Fill).height(Length::Fill).content_fit(iced::ContentFit::Cover).border_radius(18.0).into(),
        None => container(
            column![
                text("Ready to play.").font(DISPLAY).size(72).color(p.on_sky),
                row![icon(ic::INFO, 15, p.on_sky_muted), text("No picture from your disc, so this plain one shows.").size(14).color(p.on_sky_muted)]
                    .spacing(8)
                    .align_y(Alignment::Center),
            ]
            .spacing(8)
            .align_x(Alignment::Center),
        )
        .center(Length::Fill)
        .style(move |_| container::Style { border: Border { radius: 18.0.into(), ..Border::default() }, ..look::sky(p) })
        .into(),
    };
    let left = column![
        installed,
        container(hero).padding(4).height(Length::Fill).style(move |_| look::panel_rim(p, p.gold)),
        Space::new().height(2),
        actions,
        Space::new().height(2),
        stats,
    ]
    .spacing(16);
    let right: El = if update {
        let body = column![
            text("Version 0.4.0 · Stable").font(BOLD).size(15).color(p.muted),
            container(column![
                text("• Portal works with more USB readers").size(15),
                text("• Fixes the freeze on the Chapter 8 boss").size(15),
                text("• Faster loading of big levels").size(15),
            ].spacing(8)).padding(14).width(Length::Fill).style(move |_| look::inset(p)),
            row![icon(ic::SHIELD, 16, p.ok), text("Your saves are backed up first.").size(14).color(p.muted)].spacing(8).align_y(Alignment::Center),
            row![icon(ic::CLOCK, 16, p.muted), text("The rebuild takes a few minutes.").size(14).color(p.muted)].spacing(8).align_y(Alignment::Center),
            Space::new().height(Length::Fill),
            gold_btn(p, "Update now", ic::DOWNLOAD, 18.0, true),
            container(link(p, "Later")).center_x(Length::Fill),
        ]
        .spacing(14);
        banner_panel(p, "Update ready", body.into())
    } else {
        let body = column![
            status_row(p, ic::CHECK, "Up to date", "0.3.0 is the newest Stable version", St::Ok),
            status_row(p, ic::USER, "Profile Noah", "3 save slots · 14 figures", St::Ok),
            status_row(p, ic::SHIELD, "Backups", "5 kept · newest 2 days ago", St::Ok),
            status_row(p, ic::GAMEPAD, "Controller", "Xbox Wireless Controller", St::Ok),
            Space::new().height(2),
            section(p, "New in 0.3.0"),
            container(column![
                text("• The portal works with more USB readers").size(14),
                text("• Fix for the freeze at the Chapter 8 boss").size(14),
                text("• Big levels load faster").size(14),
            ].spacing(6)).padding(12).width(Length::Fill).style(move |_| look::inset(p)),
            Space::new().height(Length::Fill),
            button(container(row![icon(ic::REFRESH, 16, p.text), text("Check for updates").font(BOLD).size(15)].spacing(8).align_y(Alignment::Center)).center_x(Length::Fill))
                .width(Length::Fill)
                .padding([10, 16])
                .on_press(Msg::Nop)
                .style(look::second(p)),
            container(link(p, "Open the game folder")).center_x(Length::Fill),
        ]
        .spacing(16);
        banner_panel(p, "Your game", body.into())
    };
    row![container(left).width(Length::Fill).height(Length::Fill), right]
        .spacing(32)
        .padding(Padding { top: 16.0, right: 32.0, bottom: 32.0, left: 40.0 })
        .height(Length::Fill)
        .into()
}

fn settings_shell<'a>(p: Pal, active: &'a str, title: &'a str, sub: &'a str, rows: El<'a>) -> El<'a> {
    let item = |label: &'a str, ico: char| -> El<'a> {
        let on = label == active;
        button(row![icon(ico, 17, if on { p.on_gold } else { p.text }), text(label).font(if on { XBOLD } else { BOLD }).size(15)].spacing(10).align_y(Alignment::Center))
            .width(Length::Fill)
            .padding([9, 14])
            .on_press(Msg::Nop)
            .style(if on { Box::new(look::gold(p)) as Box<dyn Fn(&Theme, button::Status) -> button::Style> } else { Box::new(look::quiet(p, p.text)) })
            .into()
    };
    let nav = container(
        column![
            section(p, "Game · profile Noah"),
            item("General", ic::SETTINGS),
            item("Graphics", ic::MONITOR),
            item("Controls", ic::GAMEPAD),
            item("Sound and portal", ic::VOLUME),
            Space::new().height(8),
            section(p, "Launcher"),
            item("Updates", ic::CLOUD_DOWN),
            item("Music and look", ic::MUSIC),
            item("Folders", ic::FOLDER),
            item("Remove", ic::TRASH),
        ]
        .spacing(6),
    )
    .padding(18)
    .width(260)
    .height(Length::Fill)
    .style(move |_| look::panel(p));
    let content = container(
        column![
            text(title).font(DISPLAY).size(36),
            text(sub).size(15).color(p.muted),
            Space::new().height(8),
            scrollable(rows).spacing(6).height(Length::Fill),
        ]
        .spacing(6),
    )
    .padding(28)
    .width(Length::Fill)
    .height(Length::Fill)
    .style(move |_| look::panel(p));
    row![nav, content].spacing(24).padding(Padding { top: 16.0, right: 32.0, bottom: 32.0, left: 32.0 }).height(Length::Fill).into()
}

fn setting<'a>(p: Pal, label: &'a str, help: &'a str, control: El<'a>) -> El<'a> {
    column![
        row![column![text(label).font(XBOLD).size(16), text(help).size(14).color(p.muted)].spacing(2).width(Length::Fill), control]
            .spacing(16)
            .align_y(Alignment::Center),
        container(Space::new()).width(Length::Fill).height(2).style(move |_| look::fill(p.inset, 1.0)),
    ]
    .spacing(12)
    .into()
}

fn choice<'a>(p: Pal, opts: &[&'a str], pick: &'a str) -> El<'a> {
    pick_list(opts.iter().map(|s| s.to_string()).collect::<Vec<_>>(), Some(pick.to_string()), Msg::Pick)
        .width(170)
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

fn switch<'a>(p: Pal, on: bool) -> El<'a> {
    toggler(on)
        .on_toggle(Msg::Toggle)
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

fn settings_game(p: Pal) -> El<'static> {
    let rows = column![
        setting(p, "Render scale", "Draws the game at a multiple of 720p. Needs a restart.", choice(p, &["1x", "2x", "3x", "4x"], "2x")),
        setting(p, "FPS limit", "Caps the frame rate. 60 matches the console.", choice(p, &["30", "60", "120", "144", "Off"], "60")),
        setting(p, "Window size", "Size of the game window when not full screen.", choice(p, &["Auto", "720p", "1080p", "1440p", "4K"], "1080p")),
        setting(p, "Full screen", "Starts the game in full screen.", switch(p, true)),
        setting(p, "VSync", "Stops tearing; can add a little input lag.", switch(p, true)),
        setting(p, "Fit picture to window", "Uses the window's shape instead of 16:9 bars.", switch(p, false)),
    ]
    .spacing(14);
    settings_shell(p, "Graphics", "Graphics", "Saved in this profile and used from the next Play. The game's own menu shows the same settings.", rows.into())
}

fn settings_launcher(p: Pal) -> El<'static> {
    let vol = row![
        slider(0.0..=1.0, 0.6, Msg::Slide).width(170).style(move |_, _| slider::Style {
            rail: slider::Rail {
                backgrounds: (p.gold.into(), p.track.into()),
                width: 8.0,
                border: Border { radius: 4.0.into(), ..Border::default() },
            },
            handle: slider::Handle { shape: slider::HandleShape::Circle { radius: 11.0 }, background: p.gold.into(), border_width: 3.0, border_color: p.gold_edge },
        }),
        text("60 %").font(BOLD).size(15).width(44),
    ]
    .spacing(10)
    .align_y(Alignment::Center);
    let src = container(
        row![
            icon(ic::DISC, 20, p.text),
            column![
                text("Music comes from your own game files").font(XBOLD).size(15),
                text("level/Title.arc · title theme and versus theme. The launcher ships no game audio.").size(14).color(p.muted),
            ]
            .spacing(2),
        ]
        .spacing(12)
        .align_y(Alignment::Center),
    )
    .padding(14)
    .width(Length::Fill)
    .style(move |_| look::inset(p));
    let rows = column![
        src,
        setting(p, "Menu music", "Plays while the launcher is open. Stops when the game starts.", switch(p, true)),
        setting(p, "Track", "Which theme from your disc to play.", choice(p, &["Title theme", "Versus theme", "Shuffle"], "Title theme")),
        setting(p, "Volume", "Launcher music only; the game has its own volume.", vol.into()),
        setting(p, "Look", "Follows your system unless you pick one.", choice(p, &["System", "Light", "Dark"], "System")),
        setting(p, "Background art", "Shows the dashboard art from your disc on Home.", switch(p, true)),
    ]
    .spacing(14);
    settings_shell(p, "Music and look", "Music and look", "Launcher settings are the same for every profile.", rows.into())
}

fn settings_portal(p: Pal, st: Portal) -> El<'static> {
    let rows = column![
        portal_card(p, st),
        Space::new().height(6),
        setting(p, "Portal", "Both uses a real portal when one is plugged in, else the virtual one.", choice(p, &["Both", "Virtual", "Real", "Off"], "Both")),
        setting(p, "Portal sound", "Plays figure sounds through the portal's speaker.", choice(p, &["On", "Off"], "On")),
        setting(p, "Portal volume", "Volume of the portal's speaker.", choice(p, &["Off", "25", "50", "75", "100"], "75")),
    ]
    .spacing(14);
    settings_shell(p, "Sound and portal", "Sound and portal", "Saved in this profile. Portal access is for this PC and every profile.", rows.into())
}

fn profiles(p: Pal) -> El<'static> {
    let colors = [Color::from_rgb8(0xE5, 0x6B, 0x2E), Color::from_rgb8(0x3D, 0x9B, 0xE9), Color::from_rgb8(0x5C, 0xB8, 0x4A)];
    let prof = |name: &'static str, initial: &'static str, c: Color, line1: &'static str, line2: &'static str, active: bool| -> El<'static> {
        let avatar = container(text(initial).font(DISPLAY).size(30).color(Color::WHITE)).center(64).style(move |_| container::Style {
            background: Some(c.into()),
            border: Border { radius: 32.0.into(), width: 3.0, color: Color { a: 0.35, ..Color::BLACK } },
            ..Default::default()
        });
        let tag: El = if active {
            container(text("Playing").font(XBOLD).size(13).color(p.on_gold)).padding([3, 10]).style(move |_| look::fill(p.gold, 10.0)).into()
        } else {
            Space::new().into()
        };
        let actions: El = if active {
            row![second_btn(p, "Back up", ic::SHIELD), second_btn(p, "Rename", ic::WRENCH)].spacing(8).into()
        } else {
            row![
                button(text("Use").font(XBOLD).size(15)).padding([9, 18]).on_press(Msg::Nop).style(look::gold(p)),
                second_btn(p, "Back up", ic::SHIELD)
            ]
            .spacing(8)
            .into()
        };
        container(
            column![
                row![avatar, column![row![text(name).font(DISPLAY).size(28), tag].spacing(10).align_y(Alignment::Center), text(line1).size(14).color(p.muted)].spacing(2)]
                    .spacing(16)
                    .align_y(Alignment::Center),
                text(line2).size(14).color(p.muted),
                actions,
            ]
            .spacing(14),
        )
        .padding(22)
        .width(Length::Fill)
        .height(Length::Fill)
        .style(move |_| if active { look::panel_rim(p, p.gold) } else { look::panel(p) })
        .into()
    };
    let new = container(
        column![
            container(icon(ic::USER, 28, p.on_sky)).center(64).style(move |_| look::ring(p.on_sky_muted, 32.0)),
            text("New profile").font(DISPLAY).size(24).color(p.on_sky),
            text("Own saves, figures and settings").size(14).color(p.on_sky_muted),
        ]
        .spacing(8)
        .align_x(Alignment::Center),
    )
    .center_x(Length::Fill)
    .center_y(Length::Fill)
    .style(move |_| container::Style { border: Border { radius: 22.0.into(), width: 2.0, color: p.on_sky_muted }, ..Default::default() });
    let left = column![
        heading(p, "Profiles.", "Each profile has its own saves, figures on the virtual portal, and game settings. Updates keep them all."),
        row![
            prof("Noah", "N", colors[0], "Last played today, 20:12", "3 save slots · 14 figures · backed up 2 days ago", true),
            prof("Kids", "K", colors[1], "Last played Sunday", "2 save slots · 31 figures · backed up 2 days ago", false),
        ]
        .spacing(24)
        .height(200),
        row![prof("Speedrun", "S", colors[2], "Last played 12 Nov", "1 save slot · 4 figures · never backed up", false), new].spacing(24).height(200),
    ]
    .spacing(24);
    container(left).padding(Padding { top: 16.0, right: 32.0, bottom: 32.0, left: 40.0 }).into()
}
