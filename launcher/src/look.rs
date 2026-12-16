//! Colours, fonts and widget styles of the launcher.
#![allow(dead_code)]

use iced::widget::{button, container, text};
use iced::{Background, Border, Color, Font, Shadow, Vector, font, gradient};

pub const DISPLAY: Font = Font::with_name("Lilita One");
pub const BODY: Font = Font::with_name("Nunito");
pub const BOLD: Font = Font { weight: font::Weight::Bold, ..BODY };
pub const XBOLD: Font = Font { weight: font::Weight::ExtraBold, ..BODY };
pub const ICONS: Font = Font::with_name("lucide");

pub const FONTS: [&[u8]; 5] = [
    include_bytes!("../assets/fonts/LilitaOne-Regular.ttf"),
    include_bytes!("../assets/fonts/Nunito-Regular.ttf"),
    include_bytes!("../assets/fonts/Nunito-Bold.ttf"),
    include_bytes!("../assets/fonts/Nunito-ExtraBold.ttf"),
    include_bytes!("../assets/fonts/LucideSubset.ttf"),
];

/// Lucide code points; LucideSubset.ttf holds only these.
pub mod ic {
    pub const CHECK: char = '\u{e070}';
    pub const X: char = '\u{e1b2}';
    pub const PLAY: char = '\u{e140}';
    pub const SETTINGS: char = '\u{e158}';
    pub const MUSIC: char = '\u{e126}';
    pub const VOLUME: char = '\u{e1ab}';
    pub const MUTE: char = '\u{e1ac}';
    pub const DISC: char = '\u{e499}';
    pub const CPU: char = '\u{e0ad}';
    pub const DRIVE: char = '\u{e0f0}';
    pub const DOWNLOAD: char = '\u{e0b6}';
    pub const HAMMER: char = '\u{e0ef}';
    pub const FOLDER_OPEN: char = '\u{e247}';
    pub const FILE: char = '\u{e0c4}';
    pub const REFRESH: char = '\u{e149}';
    pub const CHEVRON: char = '\u{e073}';
    pub const ALERT: char = '\u{e07b}';
    pub const WARN: char = '\u{e193}';
    pub const USERS: char = '\u{e1a4}';
    pub const USER: char = '\u{e19f}';
    pub const SPARKLES: char = '\u{e417}';
    pub const ARROW: char = '\u{e04d}';
    pub const BACK: char = '\u{e04c}';
    pub const MONITOR: char = '\u{e121}';
    pub const MEMORY: char = '\u{e44a}';
    pub const PACKAGE: char = '\u{e12d}';
    pub const CIRCLE: char = '\u{e07a}';
    pub const INFO: char = '\u{e0fe}';
    pub const HOME: char = '\u{e0f8}';
    pub const LINK: char = '\u{e0bd}';
    pub const TERMINAL: char = '\u{e185}';
    pub const CLOCK: char = '\u{e08b}';
    pub const SHIELD: char = '\u{e1ff}';
    pub const WRENCH: char = '\u{e1b1}';
    pub const GAMEPAD: char = '\u{e0e2}';
    pub const GAUGE: char = '\u{e1bf}';
    pub const TRASH: char = '\u{e18e}';
    pub const SUN: char = '\u{e17c}';
    pub const MOON: char = '\u{e122}';
    pub const FOLDER: char = '\u{e0dc}';
    pub const COPY: char = '\u{e0a2}';
    pub const PENCIL: char = '\u{e1f9}';
    pub const HISTORY: char = '\u{e1f5}';
    pub const CLOUD_DOWN: char = '\u{e08d}';
}

/// One theme's colours. Every text colour meets 4.5:1 on the surface it is drawn on.
#[derive(Clone, Copy, Debug)]
pub struct Pal {
    pub dark: bool,
    pub sky_top: Color,
    pub sky_bottom: Color,
    /// Text drawn straight on the sky.
    pub on_sky: Color,
    pub on_sky_muted: Color,
    pub panel: Color,
    pub panel_edge: Color,
    pub panel_shadow: Color,
    pub inset: Color,
    pub text: Color,
    pub muted: Color,
    pub gold: Color,
    pub gold_hover: Color,
    pub gold_edge: Color,
    pub on_gold: Color,
    pub link: Color,
    pub ok: Color,
    pub on_ok: Color,
    pub warn: Color,
    pub bad: Color,
    pub track: Color,
    pub second: Color,
    pub second_hover: Color,
}

const fn hex(v: u32) -> Color {
    Color::from_rgb8((v >> 16) as u8, (v >> 8) as u8, v as u8)
}

pub const LIGHT: Pal = Pal {
    dark: false,
    sky_top: hex(0x7EC8F7),
    sky_bottom: hex(0xE4F4FF),
    on_sky: hex(0x0E2742),
    on_sky_muted: hex(0x2F4B68),
    panel: hex(0xFFF8E8),
    panel_edge: hex(0xE2C78C),
    panel_shadow: hex(0xC9A866),
    inset: hex(0xF4E9CF),
    text: hex(0x2B1B0B),
    muted: hex(0x67533A),
    gold: hex(0xFFC23D),
    gold_hover: hex(0xFFD066),
    gold_edge: hex(0xC07E12),
    on_gold: hex(0x3A2200),
    link: hex(0x1460A8),
    ok: hex(0x2E7D32),
    on_ok: hex(0xFFFFFF),
    warn: hex(0x8A5400),
    bad: hex(0xB3261E),
    track: hex(0xE8DAB8),
    second: hex(0xFFFFFF),
    second_hover: hex(0xFFF1CF),
};

pub const DARK: Pal = Pal {
    dark: true,
    sky_top: hex(0x0A1530),
    sky_bottom: hex(0x352C5C),
    on_sky: hex(0xF4EBDD),
    on_sky_muted: hex(0xB8C4DA),
    panel: hex(0x1D2236),
    panel_edge: hex(0x3C4262),
    panel_shadow: hex(0x070B16),
    inset: hex(0x131A2B),
    text: hex(0xF4EBDD),
    muted: hex(0xAEB8CC),
    gold: hex(0xFFC23D),
    gold_hover: hex(0xFFD066),
    gold_edge: hex(0xA86A0A),
    on_gold: hex(0x3A2200),
    link: hex(0x7CCBFF),
    ok: hex(0x7BD88F),
    on_ok: hex(0x0B2A12),
    warn: hex(0xFFC23D),
    bad: hex(0xFF8A7A),
    track: hex(0x2A3550),
    second: hex(0x2A3550),
    second_hover: hex(0x34426A),
};

pub fn sky(p: Pal) -> container::Style {
    let g = gradient::Linear::new(std::f32::consts::PI).add_stop(0.0, p.sky_top).add_stop(1.0, p.sky_bottom);
    container::Style { background: Some(Background::Gradient(g.into())), text_color: Some(p.on_sky), ..Default::default() }
}

/// A chunky panel: thick rim and a hard drop edge, like a game menu card.
pub fn panel(p: Pal) -> container::Style {
    container::Style {
        background: Some(p.panel.into()),
        text_color: Some(p.text),
        border: Border { radius: 22.0.into(), width: 2.0, color: p.panel_edge },
        shadow: Shadow { color: p.panel_shadow, offset: Vector::new(0.0, 6.0), blur_radius: 0.0 },
        ..Default::default()
    }
}

/// A panel with a coloured rim, for the selected or failed item.
pub fn panel_rim(p: Pal, rim: Color) -> container::Style {
    container::Style { border: Border { radius: 22.0.into(), width: 3.0, color: rim }, ..panel(p) }
}

/// The gold title band at the top of a panel.
pub fn band(p: Pal) -> container::Style {
    container::Style {
        background: Some(p.gold.into()),
        text_color: Some(p.on_gold),
        border: Border { radius: iced::border::Radius::default().top(20.0), width: 0.0, color: Color::TRANSPARENT },
        ..Default::default()
    }
}

pub fn inset(p: Pal) -> container::Style {
    container::Style {
        background: Some(p.inset.into()),
        text_color: Some(p.text),
        border: Border { radius: 14.0.into(), width: 0.0, color: Color::TRANSPARENT },
        ..Default::default()
    }
}

pub fn fill(c: Color, radius: f32) -> container::Style {
    container::Style { background: Some(c.into()), border: Border { radius: radius.into(), ..Border::default() }, ..Default::default() }
}

pub fn ring(c: Color, radius: f32) -> container::Style {
    container::Style { border: Border { radius: radius.into(), width: 2.0, color: c }, ..Default::default() }
}

pub fn gold(p: Pal) -> impl Fn(&iced::Theme, button::Status) -> button::Style {
    move |_, s| {
        let bg = match s {
            button::Status::Hovered => p.gold_hover,
            button::Status::Disabled => p.track,
            _ => p.gold,
        };
        let lift = if matches!(s, button::Status::Pressed) { 2.0 } else { 5.0 };
        button::Style {
            background: Some(bg.into()),
            text_color: if matches!(s, button::Status::Disabled) { p.muted } else { p.on_gold },
            border: Border { radius: 16.0.into(), width: 2.0, color: if matches!(s, button::Status::Disabled) { p.panel_edge } else { p.gold_edge } },
            shadow: if matches!(s, button::Status::Disabled) {
                Shadow::default()
            } else {
                Shadow { color: p.gold_edge, offset: Vector::new(0.0, lift), blur_radius: 0.0 }
            },
            snap: true,
        }
    }
}

pub fn second(p: Pal) -> impl Fn(&iced::Theme, button::Status) -> button::Style {
    move |_, s| button::Style {
        background: Some(if matches!(s, button::Status::Hovered) { p.second_hover } else { p.second }.into()),
        text_color: if matches!(s, button::Status::Disabled) { p.muted } else { p.text },
        border: Border { radius: 14.0.into(), width: 2.0, color: p.panel_edge },
        shadow: Shadow { color: p.panel_edge, offset: Vector::new(0.0, 3.0), blur_radius: 0.0 },
        snap: true,
    }
}

pub fn quiet(p: Pal, color: Color) -> impl Fn(&iced::Theme, button::Status) -> button::Style {
    move |_, s| button::Style {
        background: matches!(s, button::Status::Hovered).then(|| p.track.into()),
        text_color: color,
        border: Border { radius: 12.0.into(), ..Border::default() },
        ..Default::default()
    }
}

pub fn icon<'a>(c: char, size: impl Into<iced::Pixels>, color: Color) -> text::Text<'a> {
    text(c.to_string()).font(ICONS).size(size).color(color).line_height(1.0)
}

/// Ways to finish the sky behind every screen. The launcher draws them itself; no picture files.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Backdrop {
    /// The sky gradient with a warm glow at the horizon.
    Horizon,
    /// The horizon glow with three faint mountain ridges along the bottom.
    Ridges,
    /// The horizon glow with soft light rays from the top left.
    Rays,
}

/// Draws the window background as RGBA pixels.
pub fn backdrop(p: Pal, kind: Backdrop, w: u32, h: u32) -> Vec<u8> {
    let c = |c: Color| [c.r, c.g, c.b];
    let mix = |a: [f32; 3], b: [f32; 3], t: f32| [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
    let smooth = |e0: f32, e1: f32, x: f32| {
        let t = ((x - e0) / (e1 - e0)).clamp(0.0, 1.0);
        t * t * (3.0 - 2.0 * t)
    };
    let (top, bottom) = (c(p.sky_top), c(p.sky_bottom));
    let glow = if p.dark { c(hex(0x5E3B63)) } else { c(hex(0xFFF0D2)) };
    // Far to near; each ridge is a little denser than the one behind it.
    let ridges = if p.dark {
        [c(hex(0x3A3168)), c(hex(0x2E2858)), c(hex(0x231F47))]
    } else {
        [c(hex(0xD5E7F3)), c(hex(0xBFD8EC)), c(hex(0xA7C8E3))]
    };
    let ray = if p.dark { 0.10 } else { 0.30 };
    let (wf, hf) = (w as f32, h as f32);
    let mut out = Vec::with_capacity((w * h * 4) as usize);
    for y in 0..h {
        let t = y as f32 / hf;
        let sky = mix(mix(top, bottom, t), glow, smooth(0.5, 1.0, t) * 0.75);
        for x in 0..w {
            let xf = x as f32;
            let mut px = sky;
            match kind {
                Backdrop::Horizon => {}
                Backdrop::Ridges => {
                    for (i, col) in ridges.iter().enumerate() {
                        let k = i as f32;
                        let u = xf / wf * std::f32::consts::TAU;
                        let crest = hf * (0.80 + 0.055 * k)
                            - hf * (0.06 - 0.012 * k) * (0.55 * (u * (1.3 + 0.4 * k) + 1.7 * k).sin() + 0.3 * (u * (3.1 + k) + 0.6).sin() + 0.15 * (u * 7.3 + 2.0 * k).sin());
                        // One pixel of coverage keeps the ridge edge smooth.
                        let cover = (y as f32 + 0.5 - crest).clamp(0.0, 1.0);
                        px = mix(px, *col, cover);
                    }
                }
                Backdrop::Rays => {
                    let (ox, oy) = (wf * 0.12, -hf * 0.25);
                    let (dx, dy) = (xf - ox, y as f32 - oy);
                    let a = dy.atan2(dx);
                    let band = (0.5 + 0.5 * (a * 22.0).sin()).powf(6.0) * (0.6 + 0.4 * (a * 7.0 + 1.0).sin());
                    let fade = (1.0 - (dx * dx + dy * dy).sqrt() / (wf * 1.1)).clamp(0.0, 1.0);
                    px = mix(px, [1.0, 1.0, 1.0], band * fade * ray);
                }
            }
            // A little noise stops banding in the long gradients.
            let n = (((x.wrapping_mul(73_856_093) ^ y.wrapping_mul(19_349_663)) % 7) as f32 - 3.0) / 255.0 * 0.5;
            out.extend(px.iter().map(|v| ((v + n).clamp(0.0, 1.0) * 255.0).round() as u8));
            out.push(255);
        }
    }
    out
}

/// The GitHub mark (octicons mark-github, 16x16 units), with its one arc written as a cubic.
const GITHUB_MARK: &str = "M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38C13.81 14.49 16 11.44 16 8c0-4.42-3.58-8-8-8z";

/// Points of an SVG path with only M, C and Z commands (absolute or relative), cubics cut into lines.
fn svg_points(d: &str) -> Vec<(f32, f32)> {
    let mut nums = vec![];
    let mut out = vec![];
    let (mut cur, mut cmd) = ((0.0f32, 0.0f32), 'M');
    let flush = |cmd: char, nums: &mut Vec<f32>, cur: &mut (f32, f32), out: &mut Vec<(f32, f32)>| {
        let rel = cmd.is_lowercase();
        let base = |c: (f32, f32), x: f32, y: f32| if rel { (c.0 + x, c.1 + y) } else { (x, y) };
        match cmd.to_ascii_uppercase() {
            'M' => {
                for xy in nums.chunks_exact(2) {
                    *cur = base(*cur, xy[0], xy[1]);
                    out.push(*cur);
                }
            }
            'C' => {
                for c in nums.chunks_exact(6) {
                    let (p0, p1, p2, p3) = (*cur, base(*cur, c[0], c[1]), base(*cur, c[2], c[3]), base(*cur, c[4], c[5]));
                    for i in 1..=8 {
                        let t = i as f32 / 8.0;
                        let u = 1.0 - t;
                        let f = |a: f32, b: f32, c: f32, d: f32| u * u * u * a + 3.0 * u * u * t * b + 3.0 * u * t * t * c + t * t * t * d;
                        out.push((f(p0.0, p1.0, p2.0, p3.0), f(p0.1, p1.1, p2.1, p3.1)));
                    }
                    *cur = p3;
                }
            }
            _ => {}
        }
        nums.clear();
    };
    let mut num = String::new();
    for ch in d.chars().chain(std::iter::once(' ')) {
        let starts_new = ch == '-' && !num.is_empty() && !num.ends_with('e') || ch == '.' && num.contains('.');
        if ch.is_ascii_digit() || ch == '.' || ch == '-' {
            if starts_new {
                nums.push(num.parse().unwrap_or(0.0));
                num.clear();
            }
            num.push(ch);
            continue;
        }
        if !num.is_empty() {
            nums.push(num.parse().unwrap_or(0.0));
            num.clear();
        }
        if ch.is_ascii_alphabetic() {
            flush(cmd, &mut nums, &mut cur, &mut out);
            cmd = ch;
        }
    }
    out
}

/// The GitHub mark as RGBA pixels in one colour.
pub fn github_mark(c: Color, size: u32) -> Vec<u8> {
    fill_polys(&[svg_points(GITHUB_MARK)], c, size)
}

/// A "next track" sign (a triangle and a bar) as RGBA pixels in one colour.
pub fn skip_icon(c: Color, size: u32) -> Vec<u8> {
    fill_polys(&[vec![(3.0, 2.5), (11.0, 8.0), (3.0, 13.5)], vec![(11.5, 2.5), (13.5, 2.5), (13.5, 13.5), (11.5, 13.5)]], c, size)
}

/// Fills polygons in a 16x16 unit box (even-odd), with 4x4 supersampled edges.
fn fill_polys(polys: &[Vec<(f32, f32)>], c: Color, size: u32) -> Vec<u8> {
    let inside = |x: f32, y: f32| {
        let mut odd = false;
        for pts in polys {
            for i in 0..pts.len() {
                let (a, b) = (pts[i], pts[(i + 1) % pts.len()]);
                if (a.1 > y) != (b.1 > y) && x < a.0 + (y - a.1) / (b.1 - a.1) * (b.0 - a.0) {
                    odd = !odd;
                }
            }
        }
        odd
    };
    let scale = 16.0 / size as f32;
    let mut px = Vec::with_capacity((size * size * 4) as usize);
    for y in 0..size {
        for x in 0..size {
            let hits = (0..16).filter(|s| inside((x as f32 + (s % 4) as f32 / 4.0 + 0.125) * scale, (y as f32 + (s / 4) as f32 / 4.0 + 0.125) * scale)).count();
            px.extend_from_slice(&[(c.r * 255.0) as u8, (c.g * 255.0) as u8, (c.b * 255.0) as u8, (hits * 255 / 16) as u8]);
        }
    }
    px
}

#[cfg(test)]
mod tests {
    #[test]
    fn github_mark_is_a_ring_with_a_cat_cut_out() {
        let n = 64;
        let px = super::github_mark(iced::Color::BLACK, n);
        let alpha = |x: f32, y: f32| px[(((y * n as f32 / 16.0) as u32 * n + (x * n as f32 / 16.0) as u32) * 4 + 3) as usize];
        assert_eq!(alpha(1.5, 8.0), 255, "circle");
        assert_eq!(alpha(8.0, 8.0), 0, "cat");
        assert_eq!(alpha(0.3, 0.3), 0, "corner");
        if let Some(out) = std::env::var_os("GITHUB_MARK_OUT") {
            let mut ppm = format!("P5\n{n} {n}\n255\n").into_bytes();
            ppm.extend(px.chunks_exact(4).map(|p| 255 - p[3]));
            std::fs::write(out, ppm).unwrap();
        }
    }
}
