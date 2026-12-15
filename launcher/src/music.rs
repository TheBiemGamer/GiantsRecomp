//! Menu music: themes from the player's own game files, converted once to WAV with the pinned
//! vgmstream, then played with rodio. The launcher ships no game audio.

use crate::paths::Paths;
use crate::progress::Progress;
use std::path::PathBuf;
use std::sync::mpsc::{Sender, channel};

pub struct Track {
    /// Saved in launcher.toml.
    pub id: &'static str,
    pub name: &'static str,
    arc: &'static str,
    sound: &'static str,
}

/// Sorted by archive, so convert reads each archive once. Chosen for clean loop points.
pub const TRACKS: [Track; 6] = [
    Track { id: "title", name: "Title theme", arc: "level/Title.arc", sound: "mu_title_main_loop" },
    Track { id: "versus", name: "Versus theme", arc: "level/Title.arc", sound: "mu_title_pvp_loop" },
    Track { id: "ship", name: "The Dread-Yacht", arc: "permanent/global.arc", sound: "mu_hub_straight_ahead_synth_mockup" },
    Track { id: "arena", name: "Arena battle", arc: "permanent/global.arc", sound: "mu_arena_fight_stage1_loop" },
    Track { id: "dragon", name: "Dragon's Peak", arc: "level/Level_046_Dragon_Expansion.arc", sound: "mu_dragons_peak_puzzle_loop_fin001" },
    Track { id: "credits", name: "End credits", arc: "level/Credits_Giants.arc", sound: "mu_credits_giants" },
];

pub fn track(id: &str) -> &'static Track {
    TRACKS.iter().find(|t| t.id == id).unwrap_or(&TRACKS[0])
}

/// Named after the sound, so a track that switches to another sound is converted again.
pub fn wav(paths: &Paths, id: &str) -> PathBuf {
    paths.music().join(format!("{}.wav", track(id).sound))
}

pub fn converted(paths: &Paths) -> bool {
    TRACKS.iter().all(|t| wav(paths, t.id).is_file())
}

/// One uncompressed entry of an IGA v8 archive (`IGA\x1a`), found by its sound name.
pub fn iga_sound<'a>(d: &'a [u8], sound: &str) -> Option<&'a [u8]> {
    let u32_at = |at: usize| Some(u32::from_le_bytes(d.get(at..at + 4)?.try_into().ok()?) as usize);
    if d.get(..4)? != b"IGA\x1a" || u32_at(4)? != 8 {
        return None;
    }
    let n = u32_at(12)?;
    let names = u32_at(0x1C)?;
    let needle = format!("/{sound}.wav/");
    for i in 0..n.min(4096) {
        let name_at = names.checked_add(u32_at(names + 4 * i)?)?;
        let name = d.get(name_at..)?.split(|b| *b == 0).next()?;
        if !name.windows(needle.len()).any(|w| w == needle.as_bytes()) {
            continue;
        }
        let e = 0x34 + 4 * n + 12 * i;
        let (off, size, mode) = (u32_at(e)?, u32_at(e + 4)?, u32_at(e + 8)?);
        // 0xFFFFFFFF marks an entry stored without compression.
        if mode != 0xFFFF_FFFF {
            return None;
        }
        let data = d.get(off..off.checked_add(size)?)?;
        return data.starts_with(b"FSB5").then_some(data);
    }
    None
}

/// Downloads vgmstream (once) and converts every missing track into data/music.
pub fn convert(paths: &Paths, progress: &Progress) -> Result<(), String> {
    if converted(paths) {
        return Ok(());
    }
    let cli = crate::toolchain::install_vgmstream(paths, progress)?;
    std::fs::create_dir_all(paths.music()).map_err(|e| e.to_string())?;
    let work = paths.cache().join("music");
    std::fs::create_dir_all(&work).map_err(|e| e.to_string())?;
    let mut arc: (&str, Vec<u8>) = ("", vec![]);
    for t in TRACKS.iter().filter(|t| !wav(paths, t.id).is_file()) {
        if arc.0 != t.arc {
            arc = (t.arc, std::fs::read(paths.game().join(t.arc)).map_err(|e| format!("{}: {e}", t.arc))?);
        }
        let fsb = iga_sound(&arc.1, t.sound).ok_or_else(|| format!("{} is not in {}", t.sound, t.arc))?;
        let src = work.join(format!("{}.fsb", t.sound));
        std::fs::write(&src, fsb).map_err(|e| e.to_string())?;
        // vgmstream picks the output format from the extension, so the temporary name ends in .wav too.
        let tmp = work.join(format!("{}.part.wav", t.sound));
        let mut cmd = std::process::Command::new(&cli);
        #[cfg(windows)]
        std::os::windows::process::CommandExt::creation_flags(&mut cmd, 0x0800_0000); // CREATE_NO_WINDOW
        let out = cmd.arg("-o").arg(&tmp).arg(&src).output().map_err(|e| format!("Could not run vgmstream: {e}"))?;
        let _ = std::fs::remove_file(&src);
        if !out.status.success() {
            return Err(format!("vgmstream could not convert {}: {}", t.sound, String::from_utf8_lossy(&out.stderr).trim()));
        }
        std::fs::rename(&tmp, wav(paths, t.id)).map_err(|e| e.to_string())?;
        progress.log(format!("Menu music: {} ready", t.name));
    }
    // WAVs of sounds no track uses any more; one that Windows still holds open stays behind.
    for f in std::fs::read_dir(paths.music()).map_err(|e| e.to_string())?.flatten() {
        if f.path().extension().is_some_and(|x| x == "wav") && !TRACKS.iter().any(|t| wav(paths, t.id) == f.path()) {
            let _ = std::fs::remove_file(f.path());
        }
    }
    Ok(())
}

/// The Track setting that plays every converted track in random order.
pub const SHUFFLE: &str = "shuffle";

/// The next shuffle pick out of `n` tracks: never `current` again when there is a choice.
pub fn next_shuffle(n: usize, current: Option<usize>, seed: u64) -> usize {
    match current {
        _ if n <= 1 => 0,
        // Pick among the other n-1 tracks, then skip over the current one.
        Some(c) => {
            let r = (seed % (n as u64 - 1)) as usize;
            if r >= c { r + 1 } else { r }
        }
        None => (seed % n as u64) as usize,
    }
}

/// A new pseudo-random number for each call (splitmix64 over the clock and a counter).
fn random() -> u64 {
    use std::sync::atomic::{AtomicU64, Ordering};
    static CALLS: AtomicU64 = AtomicU64::new(0);
    let nanos = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_nanos() as u64).unwrap_or(0);
    let mut z = nanos ^ CALLS.fetch_add(1, Ordering::Relaxed).wrapping_mul(0x9E37_79B9_7F4A_7C15);
    z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    z ^ (z >> 31)
}

enum Cmd {
    /// One file in a loop, or (shuffle) each file once, in random order.
    Play(Vec<PathBuf>, bool),
    Next,
    Volume(f32),
    Stop,
    /// Stops, closes the sound device and answers once the WAV file is closed.
    StopAndWait(Sender<()>),
}

/// Plays on its own thread, so opening the sound device never holds up the window.
pub struct Music {
    tx: Sender<Cmd>,
    /// Index into the shuffle list of the track that plays now.
    current: std::sync::Arc<std::sync::atomic::AtomicUsize>,
}

impl Music {
    pub fn start() -> Music {
        use std::sync::atomic::Ordering;
        let (tx, rx) = channel::<Cmd>();
        let current = std::sync::Arc::new(std::sync::atomic::AtomicUsize::new(0));
        let now = current.clone();
        std::thread::spawn(move || {
            let mut device: Option<rodio::MixerDeviceSink> = None;
            let mut player: Option<rodio::Player> = None;
            let mut volume = 0.5;
            let (mut list, mut shuffle, mut at): (Vec<PathBuf>, bool, Option<usize>) = (vec![], false, None);
            loop {
                let cmd = match rx.recv_timeout(std::time::Duration::from_millis(250)) {
                    Ok(cmd) => Some(cmd),
                    Err(std::sync::mpsc::RecvTimeoutError::Timeout) => None,
                    Err(std::sync::mpsc::RecvTimeoutError::Disconnected) => break,
                };
                let advance = match cmd {
                    Some(Cmd::Play(files, sh)) => {
                        (list, shuffle, at) = (files, sh, None);
                        true
                    }
                    Some(Cmd::Next) => player.is_some(),
                    // A shuffled track played to its end.
                    None => shuffle && player.as_ref().is_some_and(|p| p.empty()),
                    Some(Cmd::Volume(v)) => {
                        volume = v;
                        if let Some(p) = &player {
                            p.set_volume(v);
                        }
                        false
                    }
                    Some(Cmd::Stop) => {
                        player = None;
                        false
                    }
                    Some(Cmd::StopAndWait(done)) => {
                        // Dropping the player only marks it stopped; dropping the stream joins the
                        // audio thread, which owns the decoder and its open file.
                        player = None;
                        device = None;
                        let _ = done.send(());
                        false
                    }
                };
                if !advance || list.is_empty() {
                    continue;
                }
                let i = if shuffle { next_shuffle(list.len(), at, random()) } else { 0 };
                at = Some(i);
                now.store(i, Ordering::Relaxed);
                if device.is_none() {
                    device = open_sink().map(|mut d| {
                        d.log_on_drop(false);
                        d
                    });
                }
                // No sound device: stay silent.
                let Some(dev) = &device else { continue };
                let p = rodio::Player::connect_new(dev.mixer());
                p.set_volume(volume);
                let Ok(f) = std::fs::File::open(&list[i]) else { continue };
                let f = std::io::BufReader::new(f);
                let ok = if shuffle { rodio::Decoder::new(f).map(|d| p.append(d)).is_ok() } else { rodio::Decoder::new_looped(f).map(|d| p.append(d)).is_ok() };
                player = ok.then_some(p);
            }
        });
        Music { tx, current }
    }

    /// Loops one file.
    pub fn play(&self, path: PathBuf) {
        let _ = self.tx.send(Cmd::Play(vec![path], false));
    }
    /// Plays the files in random order, never the same one twice in a row.
    pub fn shuffle(&self, paths: Vec<PathBuf>) {
        let _ = self.tx.send(Cmd::Play(paths, true));
    }
    /// Shuffle only: skips to another random file.
    pub fn next(&self) {
        let _ = self.tx.send(Cmd::Next);
    }
    /// Index into the list given to `shuffle` of the file that plays now.
    pub fn current(&self) -> usize {
        self.current.load(std::sync::atomic::Ordering::Relaxed)
    }
    pub fn volume(&self, v: f32) {
        let _ = self.tx.send(Cmd::Volume(v));
    }
    pub fn stop(&self) {
        let _ = self.tx.send(Cmd::Stop);
    }
    /// For uninstall: Windows can't delete a WAV file that is still open.
    pub fn stop_and_wait(&self) {
        let (tx, rx) = channel();
        if self.tx.send(Cmd::StopAndWait(tx)).is_ok() {
            let _ = rx.recv_timeout(std::time::Duration::from_secs(3));
        }
    }
}

/// About 170 ms of buffer: rodio's default 50 ms underruns while a build loads every core.
fn open_sink() -> Option<rodio::MixerDeviceSink> {
    rodio::DeviceSinkBuilder::from_default_device()
        .and_then(|b| b.with_buffer_size(rodio::cpal::BufferSize::Fixed(8192)).open_stream())
        .or_else(|_| rodio::DeviceSinkBuilder::open_default_sink())
        .ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// An IGA v8 archive with the given (name, data, mode) entries.
    fn iga(entries: &[(&str, &[u8], u32)]) -> Vec<u8> {
        let n = entries.len();
        let mut d = vec![0u8; 0x34 + 16 * n];
        d[..4].copy_from_slice(b"IGA\x1a");
        d[4..8].copy_from_slice(&8u32.to_le_bytes());
        d[12..16].copy_from_slice(&(n as u32).to_le_bytes());
        let mut table = vec![];
        for (i, (_, data, mode)) in entries.iter().enumerate() {
            let e = 0x34 + 4 * n + 12 * i;
            let off = d.len() as u32;
            d.extend_from_slice(data);
            d[e..e + 4].copy_from_slice(&off.to_le_bytes());
            d[e + 4..e + 8].copy_from_slice(&(data.len() as u32).to_le_bytes());
            d[e + 8..e + 12].copy_from_slice(&mode.to_le_bytes());
        }
        let names = d.len();
        let mut strings = vec![];
        for (name, _, _) in entries {
            table.extend_from_slice(&((4 * n + strings.len()) as u32).to_le_bytes());
            strings.extend_from_slice(name.as_bytes());
            strings.push(0);
        }
        d.extend_from_slice(&table);
        d.extend_from_slice(&strings);
        d[0x1C..0x20].copy_from_slice(&(names as u32).to_le_bytes());
        d
    }

    #[test]
    fn shuffle_never_repeats_and_reaches_every_track() {
        for n in 2..=6 {
            let mut seen = vec![false; n];
            let mut at = None;
            for seed in 0..200u64 {
                let next = next_shuffle(n, at, random() ^ seed);
                assert!(next < n);
                assert_ne!(Some(next), at, "same track twice in a row");
                seen[next] = true;
                at = Some(next);
            }
            assert!(seen.iter().all(|s| *s), "n={n}: {seen:?}");
        }
        // Every seed maps to a valid track; the current one is skipped exactly.
        assert_eq!((0..5).map(|s| next_shuffle(3, Some(1), s)).collect::<Vec<_>>(), [0, 2, 0, 2, 0]);
        assert_eq!(next_shuffle(1, Some(0), 7), 0);
        assert_eq!(next_shuffle(1, None, 7), 0);
        assert!(SHUFFLE != TRACKS[0].id && TRACKS.iter().all(|t| t.id != SHUFFLE));
    }

    #[test]
    fn track_ids_are_unique_and_unknown_falls_back() {
        for (i, t) in TRACKS.iter().enumerate() {
            assert!(TRACKS[i + 1..].iter().all(|o| o.id != t.id && o.sound != t.sound), "{}", t.id);
            // convert reads each archive once, so tracks from one archive must sit together.
            assert!(TRACKS[..i].iter().all(|o| o.arc != t.arc) || TRACKS[i - 1].arc == t.arc, "{}", t.id);
        }
        assert_eq!(track("dragon").sound, "mu_dragons_peak_puzzle_loop_fin001");
        assert_eq!(track("gone").id, "title");
    }

    #[test]
    fn finds_sound_by_name() {
        let d = iga(&[
            ("c:/x/sounds/mu_title_pvp_loop.wav/0x6d02b0d8.wav.hz.wav.enc", b"FSB5pvp", 0xFFFF_FFFF),
            ("c:/x/sounds/mu_title_main_loop.wav/0x5d6ebbbd.wav.hz.wav.enc", b"FSB5main", 0xFFFF_FFFF),
            ("c:/x/sounds/mu_title_main_loop_old.wav/0x1.wav.hz.wav.enc", b"FSB5old", 0xFFFF_FFFF),
        ]);
        assert_eq!(iga_sound(&d, "mu_title_main_loop"), Some(&b"FSB5main"[..]));
        assert_eq!(iga_sound(&d, "mu_title_pvp_loop"), Some(&b"FSB5pvp"[..]));
        assert_eq!(iga_sound(&d, "mu_title_front_bumper"), None);
    }

    #[test]
    fn rejects_compressed_and_broken_entries() {
        let d = iga(&[("a/mu_title_main_loop.wav/x", b"FSB5main", 0x2000_0000)]);
        assert_eq!(iga_sound(&d, "mu_title_main_loop"), None, "compressed");
        let d = iga(&[("a/mu_title_main_loop.wav/x", b"IGZ\x01", 0xFFFF_FFFF)]);
        assert_eq!(iga_sound(&d, "mu_title_main_loop"), None, "not an FSB5 bank");
        let mut d = iga(&[("a/mu_title_main_loop.wav/x", b"FSB5main", 0xFFFF_FFFF)]);
        d[0x34 + 4 + 4..0x34 + 4 + 8].copy_from_slice(&u32::MAX.to_le_bytes());
        assert_eq!(iga_sound(&d, "mu_title_main_loop"), None, "size past the end");
        assert_eq!(iga_sound(b"IGA\x1a", "mu_title_main_loop"), None);
    }
}
