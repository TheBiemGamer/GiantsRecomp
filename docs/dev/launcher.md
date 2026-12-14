# Launcher

This page explains how the launcher (`launcher/`, Rust and iced) builds GiantsRecomp on a player's PC, how to make a release for it, and how to test it.

## How the player build works

The player's PC makes everything that comes from the game: codegen from the player's own `default.xex`, the compile of `generated/` and the link. Everything else comes prebuilt in a release **kit**. A release never holds game data or generated code.

| Part | Made by | Shipped in |
|---|---|---|
| ReXGlue SDK (runtime libraries, headers, CMake config, `rexglue` codegen tool) | `tools/release/make_kit.sh` | kit `sdk/` |
| App, portal, hidapi and verify libraries | `make_kit.sh` (`-DGIANTSRECOMP_KIT=ON`) | kit `lib/` |
| `src/main.cpp`, `src/app/giantsrecomp_app.cpp` (they include generated headers) and `src/**.h` | source | kit `src/` |
| Codegen, compile of `generated/`, link | the launcher, with `player/CMakeLists.txt` | never shipped |
| clang, lld, cmake, ninja | upstream, pinned in `launcher/toolchain.toml` | downloaded once |
| vgmstream-cli (menu music) | upstream r2168, pinned in `launcher/toolchain.toml` | downloaded once, after the disc step |

`player/CMakeLists.txt` runs codegen at configure time, so one configure and one build make the game. It finds only the kit's SDK (`CMAKE_FIND_USE_PACKAGE_REGISTRY OFF`).

The launcher's game settings page comes from `src/game_ui/settings_table.h` and the cvars' `REXCVAR_DEFINE_*` lines, read by `launcher/build.rs`. A row that build.rs cannot parse fails the launcher build.

## Folders

One root per user: `~/.local/share/giantsrecomp-launcher` on Linux, `%LOCALAPPDATA%\GiantsRecomp` on Windows. A `portable.txt` next to the launcher puts it in `GiantsRecomp-data` beside the launcher.

| Folder | Holds |
|---|---|
| `data/game/` | The game files, copied from the folder or extracted from the ISO (`xdvdfs` finds the XGD2 and XGD3 game partition). |
| `data/profiles/<name>/` | `giantsrecomp.toml` and `userdata/` (saves, figures, caches). Kept by updates and by uninstall unless the player asks. |
| `data/versions/<version>/` | The built game. The installed version and the one before it stay. |
| `data/music/` | The menu music tracks as WAV, converted from the player's game files. |
| `cache/` | Build tools, vgmstream, downloads, build trees. |
| `save-backups/` | A copy of `data/profiles` from before each update; the five newest stay. |
| `logs/` | `launcher.log`, with the full build output. |

The game reads `giantsrecomp.toml` next to its binary. The launcher copies the profile's file there before Play and copies it back after the game exits.

## Make a release

```sh
tools/release/make_kit.sh <version> out/release      # giantsrecomp-kit-<version>-linux-x64.tar.gz
tools/release/make_appimage.sh out/release           # GiantsRecomp-Launcher-x86_64.AppImage
tools/release/write_manifest.sh <version> out/release
```

Upload every file in `out/release` (kit, AppImage, `release.json`, `SHA256SUMS`) to the release tag. Stable is the newest non-prerelease release; Nightly reads tag `nightly`, Main reads tag `main-latest`.

> [!WARNING]
> Build release kits and the AppImage on an old Linux baseline (for example a Debian 12 container). The kit's libraries and the launcher link the build machine's glibc and libstdc++, and a player's system must be at least as new.

## Test without a release

| Variable | Does |
|---|---|
| `GIANTSRECOMP_RELEASES=file:///dir` | Reads releases from `dir/stable`, `dir/nightly` and `dir/main` instead of GitHub. |
| `GIANTSRECOMP_LAUNCHER_ROOT=<dir>` | Uses another root folder. |
| `GIANTSRECOMP_BUILD_JOBS=<n>` | Sets the build's parallel jobs. |
| `GIANTSRECOMP_KEEP_BUILD=1` | Keeps the build tree in `cache/build` after a build. |
| `GIANTSRECOMP_GAME_ARGS="..."` | Adds game options on Play, such as `--harness_exit=30`. Test runs on a desk with a real portal also pass `--portal_mode=software`. |
| `GIANTSRECOMP_GAME_WRAPPER=<cmd>` | Starts the game through a command, such as `tools/harness/gamelock.sh`. |
| `GIANTSRECOMP_AUTOPILOT=<disc>` with `GIANTSRECOMP_SHOTS=<dir>` | Walks the window through the setup steps, Play, Home and Settings, and saves a screenshot of each screen as PPM. It skips the install choice, so it adds no menu entry. |

`giantsrecomp-launcher --headless <command>` runs the same steps without a window; `--help` lists them.

## Design mockups

`launcher/examples/mockup.rs` draws each planned screen with sample data, in the colours and fonts of `launcher/src/look.rs`. It saves every screen in light and dark as a PPM file and exits:

```sh
cd launcher
MOCKUP_SHOTS=../out/mock cargo run --release --example mockup
```

| Variable | What it does |
| --- | --- |
| `MOCKUP_SCREEN=<name>` | Saves one screen, such as `05-build`. |
| `MOCKUP_ART=<jpg>` | Shows this picture in the Home hero card (`nxebg.jpg`, see below). |
| `MOCKUP_LOGO=<png>` | Shows this icon in the gold square at the top left (the title thumbnail, see below). |
| `MOCKUP_ICON=<png>` | Sets the window icon. The default is `packaging/giantsrecomp-launcher.png`. |
| `MOCKUP_BACKDROP=horizon\|rays` | Draws another background. The default is `ridges`. |

The window needs a display. On a machine without one, run it inside `kwin_wayland --virtual --width 1600 --height 1000 --exit-with-session <program>`.

The fonts in `launcher/assets/fonts` are Lilita One and Nunito (SIL Open Font License) and a subset of Lucide icons (ISC). Their licence files are next to them. The background is drawn in code by `look::backdrop`; it uses no image files.

### Game art

The launcher shows game art only from the player's own files, read at run time. No game art is in git. Both images come from `nxeart` in the imported game folder. That file is an STFS package (magic `PIRS`).

| Where | Source in `nxeart` | Size | Use |
| --- | --- | --- | --- |
| Home hero card | file `nxebg.jpg` | 1920×1080 JPEG | Scaled to cover the card. |
| Header icon and window icon | title thumbnail in the STFS header, offset `0x571A` (length at `0x1716`) | 64×64 PNG | Fills the gold square at the top left, clipped to its rounded corners; also the window icon. |

The STFS header also has a thumbnail at `0x171A`; in this game it is the same image. Before the disc step, or when `nxeart` is missing or can't be read, the gold square shows a G, the window uses `packaging/giantsrecomp-launcher.png`, and Home shows a plain sky card with "Ready to play.".

## Menu music

After the disc step the launcher converts six tracks from the player's game files to WAV, once, in the background. All six take less than a second to convert, plus the one-time vgmstream download, so the launcher converts them together instead of on demand.

| Track in Settings | Sound | Archive | Length | File in `data/music/` |
|---|---|---|---|---|
| Title theme (default) | `mu_title_main_loop` | `level/Title.arc` | 54.9 s | `title.wav` |
| Versus theme | `mu_title_pvp_loop` | `level/Title.arc` | 54.9 s | `versus.wav` |
| The Dread-Yacht | `mu_hub_straight_ahead_orchestral` | `permanent/global.arc` | 75.8 s | `ship.wav` |
| Arena battle | `mu_arena_fight_stage1_loop` | `permanent/global.arc` | 26.7 s | `arena.wav` |
| Dragon's Peak | `mu_dragons_peak_puzzle_loop_fin001` | `level/Level_046_Dragon_Expansion.arc` | 44.3 s | `dragon.wav` |
| End credits | `mu_credits_giants` | `level/Credits_Giants.arc` | 96.3 s | `credits.wav` |

The banks have no loop points, so rodio loops the whole file. Each track was picked for a clean seam: at the end-to-start join, the click energy is no higher than in the rest of the track. Some well-known loops failed that test, such as `mu_dragons_peak_exploration_loop_fin001` and `mu_210_explore`. The credits track has about 0.9 s of silence at the join.

Each archive is an IGA v8 archive. The launcher finds each sound by its name in the archive's name table and copies the uncompressed FSB5 bank (XMA2, 48 kHz stereo) to `cache/music/`. The pinned `vgmstream-cli` converts the bank to WAV. rodio plays the chosen track in a loop on its own thread. The music stops while the game runs. Without a sound device the launcher stays silent.

Settings › Music and look turns the music on or off and sets the track and the volume. The default volume is 20 %. `launcher.toml` saves the choices as `music`, `music_track` (the file name without `.wav`) and `music_volume`. The music chip in the header turns the music on or off.

`--headless music` runs the conversion without a window.

## Portal access on Linux

The game opens a Portal of Power through libusb, so the user needs write access to its USB device node. `packaging/linux/70-skylanders-portal.rules` gives it to the logged-in user (`TAG+="uaccess"`). The PC check step and Settings › Portal of Power offer to install that rule with one password prompt. Windows needs no rule and shows none of this.

### Detection

- **Portal:** a folder in `/sys/bus/usb/devices/` whose `idVendor` is `1430` and `idProduct` is `0150` or `1f17`. Its node is `/dev/bus/usb/<busnum>/<devnum>`, with both numbers padded to three digits.
- **Access:** `access(node, R_OK | W_OK)` on that node.
- **Rule:** `/etc/udev/rules.d/70-skylanders-portal.rules` exists and matches the launcher's copy.

| State | When | Shows |
|---|---|---|
| Ready | portal plugged in and the node is writable | "Portal connected", no button |
| Needs access | portal plugged in, node not writable | "Portal connected, but the game can't use it yet" and **Allow portal access** |
| Not plugged in | no portal, rule missing | "No portal plugged in" and **Allow portal access**, so the player can set it up ahead of time |
| Set up | no portal, rule installed | "Access set up: your portal will work when you plug it in" |
| Working | the pkexec command runs | "Waiting for your password…" |
| Failed | pkexec failed, or the node is still not writable after it ran | "Portal access was not set up", the error as a details line, **Try again**, and the manual commands |

"Connected" only shows when a portal is plugged in. The access rule alone shows as "Access set up". Settings › Portal of Power also holds the profile's portal settings: Portal (Both, Virtual, Real, Off), Portal sound and Portal volume.

### The command

The launcher builds the rule into its binary (`include_str!("../../packaging/linux/70-skylanders-portal.rules")`), so the rule comes from the same release as the launcher and works before the kit is downloaded. It runs one fixed command and writes the rule text to its stdin:

```sh
pkexec /bin/sh -c 'umask 022 && f=/etc/udev/rules.d/70-skylanders-portal.rules && cat > "$f.new" && mv -f "$f.new" "$f" && udevadm control --reload && udevadm trigger --action=change --subsystem-match=usb --subsystem-match=hidraw && udevadm settle --timeout=10'
```

This runs as root: `sh`, `cat` (writes the fixed path), `mv`, and `udevadm`. pkexec clears the environment and sets a safe `PATH`. The launcher then runs the detection again. If the node is still not writable, the player must unplug the portal and plug it back in.

### Without polkit

The launcher can't run the command when `pkexec` is missing, when it exits with 127 (no authentication agent, or the password was wrong) or with 126 (the player closed the dialog). It then shows the error and these commands, and writes the rule to `cache/70-skylanders-portal.rules` so they can use it:

```sh
cd ~/.local/share/giantsrecomp-launcher/cache
sudo install -m 0644 70-skylanders-portal.rules /etc/udev/rules.d/
sudo udevadm control --reload
sudo udevadm trigger --action=change --subsystem-match=usb --subsystem-match=hidraw
```

### Security

- The root command is a fixed string in the launcher. No path, file name or other player input goes into it.
- Root reads the rule only from stdin and writes only `/etc/udev/rules.d/70-skylanders-portal.rules`. Root never runs a file from the launcher's folders, which the user can write to.
- The rule only adds `uaccess` for the two portal IDs. That gives the user at the seat access to the portal, and nothing else.
- The write goes to a temporary file in the same folder and then a rename, so udev never reads half a file.
- polkit shows the prompt as "run /bin/sh as the super user". A polkit policy file could show a clearer message, but it needs root to install, so it is left out.
- `uaccess` works only for a local seat session, not over SSH.

## Windows

The launcher code has Windows paths (folders, Start menu entry, `HKCU` uninstall entry, replacing the running `.exe`), but none of it has run. A Windows release still needs:

- a Windows kit (`make_kit.sh` runs only on Linux),
- the MSVC STL and Windows SDK on the player's PC for clang: Visual Studio Build Tools with "Desktop development with C++",
- a Windows build of the launcher (cross-compiling needs the same Microsoft headers).
