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
| clang, lld, cmake, ninja | upstream, pinned in `launcher/toolchain.toml` (release kits are built with the same pins) | downloaded once |
| vgmstream-cli (menu music) | upstream r2168, pinned in `launcher/toolchain.toml` | downloaded once, after the disc step |

`player/CMakeLists.txt` runs codegen at configure time, so one configure and one build make the game. It finds only the kit's SDK (`CMAKE_FIND_USE_PACKAGE_REGISTRY OFF`).

The launcher's game settings page comes from `src/game_ui/settings_table.h` and the cvars' `REXCVAR_DEFINE_*` lines, read by `launcher/build.rs`. A row that build.rs cannot parse fails the launcher build.

## Folders

One root per user: `~/.local/share/giantsrecomp-launcher` on Linux, `%LOCALAPPDATA%\GiantsRecomp` on Windows. A `portable.txt` next to the launcher puts it in `GiantsRecomp-data` beside the launcher.

| Folder | Holds |
|---|---|
| `data/game/` | The game files, copied from the folder or extracted from the ISO (`xdvdfs` finds the XGD2 and XGD3 game partition). |
| `data/profiles/<name>/` | `giantsrecomp.toml` and `userdata/` (saves, figures, caches). Kept by updates and by uninstall unless the player asks. |
| `data/profile-backups/` | Copies from **Back up now** and deleted profiles (see [Profiles](#profiles)). Uninstall removes it only with the profiles. |
| `data/versions/<version>/` | The built game. The installed version and the one before it stay. |
| `data/music/` | The menu music tracks as WAV, converted from the player's game files. |
| `cache/` | Build tools, vgmstream, downloads, build trees. |
| `save-backups/` | A copy of `data/profiles` from before each update; the five newest stay. |
| `logs/` | `launcher.log`, with the full build output. |

The game reads `giantsrecomp.toml` next to its binary. The launcher copies the profile's file there before Play and copies it back after the game exits. `giantsrecomp.toml.profile` next to it names the profile that copy belongs to: when the launcher was closed while the game ran, only that profile takes the newer copy at its next Play. `giantsrecomp.toml.base` keeps the profile's file as it went in. When the profile's file changed while the game ran (a second launcher, or one opened again, edited it), the copy back keeps those settings on top of the game's copy instead of losing them. The launcher that started the game locks its settings pages until the game exits.

### Profiles

The **Profiles** tab (also the people button next to the profile list on Home) lists the folders in `data/profiles/`. The profile marked **Playing** is `profile` in `launcher.toml`; Play uses it. `launcher/src/profiles.rs` does the file work.

| Action | Does |
|---|---|
| New profile | Makes `data/profiles/<name>/` with `userdata/` and the installed version's `giantsrecomp.toml.example` as its settings. |
| Play with this profile | Sets `profile` in `launcher.toml`. |
| Rename | Renames the folder. Renaming the Playing profile also updates `launcher.toml`. |
| Duplicate | Copies the folder with saves, figures and settings. A failed copy removes the half copy. |
| Back up now | Copies the folder to `data/profile-backups/<name> backup <date>`. |
| Restore | Shows under **Backups** for the three newest backups and deleted copies of the profile; older ones stay in the backup folder. After a confirm, it backs up the profile first, then replaces the folder with a copy of the backup. To undo, restore that new backup. |
| Delete | After a confirm, moves the folder to `data/profile-backups/<name> deleted <date>`. The Playing profile can't be deleted. |
| Open folder | Opens the profile folder in the file manager. |

- The date is the local date (`YYYY-MM-DD`). A second backup on one day gets ` (2)`, ` (3)` and so on.
- The folder name is the profile name, so a name must be a safe folder name on Windows and Linux. The launcher refuses an empty name, more than 40 characters, `< > : " / \ | ? *` and control characters, a leading or trailing dot, the Windows device names (`CON`, `PRN`, `AUX`, `NUL`, `COM1`–`COM9`, `LPT1`–`LPT9`, also with an extension), and a name that differs from another profile only in case.
- Changes are blocked while the game or an update runs, because both use the profile folders.
- **Restore** works on a profile that exists. To get a deleted profile back, copy its folder from `data/profile-backups/` into `data/profiles/` and give it a free name.
- Update backups (`save-backups/`) are separate and keep their five-newest rule.

### Saves from the old version

Before the launcher, the game kept saves, figures and its shader cache in `Documents\giantsrecomp` on Windows (the installer build) and in `~/.local/share/giantsrecomp` (`$XDG_DATA_HOME/giantsrecomp`) on Linux (a source build). When that folder has data and the current profile's `userdata/` has none, Welcome and Home show **Copy saves**:

- It copies the folder into `data/profiles/<profile>/userdata/`. The old folder stays as it is.
- It skips `cache/` (the game rebuilds it) and never overwrites a file that is already in the profile.
- **Copy saves** and **Skip** both set `old_saves_done` in `launcher.toml`, so the offer shows once.
- `--headless import-saves` does the same copy without a window.

The old installer's game files (`%LOCALAPPDATA%\Programs\Giants Recompiled\rom`) work as a disc folder on the Disc step. Its `giantsrecomp.toml` is not copied.

## Make a release

The **release** workflow builds everything and publishes it. Its file is `tools/release/release.yml`; GitHub runs it only as `.github/workflows/release.yml` on the default branch (`main`), and pushing that path needs a token with the `workflow` permission. Start it from the Actions tab (**release** › **Run workflow**) or with `gh workflow run release.yml -f channel=<channel> ...`.

| Input | Does |
|---|---|
| `channel` | `stable`: a **draft** release `v<version>`, which you publish by hand. `nightly`: the prerelease tag `nightly`. `main`: the prerelease tag `main-latest`. |
| `ref` | The game source to build. Empty means `main` for Stable and Main, `next` for Nightly. |
| `version` | Required for Stable, such as `0.2.0`. Nightly and Main use `<version or 0>-<channel>.<UTC date and time>.<commit>`. |
| `launcher_ref` | Where `launcher/` and `tools/release/` come from. Empty means the same commit as the game. |

| Job | Runner | Makes |
|---|---|---|
| `kit-linux` | ubuntu-22.04 | `giantsrecomp-kit-<version>-linux-x64.tar.gz` |
| `kit-windows` | windows-latest, Git Bash, Visual Studio | `giantsrecomp-kit-<version>-windows-x64.zip` |
| `launcher-linux` | ubuntu-22.04 | `GiantsRecomp-Launcher-x86_64.AppImage` (glibc 2.35 and newer) |
| `launcher-windows` | windows-latest | `GiantsRecomp-Launcher.exe` |
| `publish` | ubuntu-24.04 | `release.json` and `SHA256SUMS` (`write_manifest.sh`), then the release |

- Both kit jobs install the pinned clang, CMake and Ninja with `tools/release/ci_toolchain.sh`, so kits and players use one compiler.
- A rolling tag (`nightly`, `main-latest`) is deleted and made again at the new commit on each run. `release.json` is uploaded last, so the launcher never reads a manifest whose files are not there yet.
- The workflow uses only `GITHUB_TOKEN`. It creates no tag for Stable: GitHub makes the tag when you publish the draft.

### Channels

- **Stable** is the newest published release that is not a prerelease and has a `release.json` asset. The launcher lists the releases through the GitHub API; it does not use `releases/latest`, which is 404 while only prereleases exist. Never publish a rolling tag as a full release.
- **Nightly** reads tag `nightly`, **Main** reads tag `main-latest`.

### By hand (Linux only)

```sh
tools/release/make_kit.sh <version> out/release      # giantsrecomp-kit-<version>-linux-x64.tar.gz
tools/release/make_appimage.sh out/release           # GiantsRecomp-Launcher-x86_64.AppImage
tools/release/write_manifest.sh <version> out/release
```

`make_kit.sh` builds the checkout it is in, or `KIT_SRC=<dir>`. It uses `clang` and `clang++` from `PATH` (or `CC` and `CXX`) and `ccache` when it is installed. On Windows it runs in Git Bash with Visual Studio Build Tools installed and makes the `.zip` kit.

> [!WARNING]
> The kit's SDK libraries and the AppImage link the build machine's glibc and libstdc++, so a player's system must be at least as new: Ubuntu 22.04 when the workflow builds them. The player's own compiler also needs libstdc++ 12 or newer (the SDK headers use `<expected>`); the PC check tests for it.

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
| `GIANTSRECOMP_AUTOPILOT=profiles` with `GIANTSRECOMP_SHOTS=<dir>` | Needs no disc. Tries two refused names, then duplicates, deletes, backs up and restores a profile on the Profiles screen and saves `launch3_*.ppm` and `launch4_*.ppm` of each state. Start it on a root whose `launcher.toml` has `game_imported = true` and an `installed_version`, with the profiles `default` and `Kids`. It does no music conversion and no update check. |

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
| Title theme (default) | `mu_title_main_loop` | `level/Title.arc` | 54.9 s | `mu_title_main_loop.wav` |
| Versus theme | `mu_title_pvp_loop` | `level/Title.arc` | 54.9 s | `mu_title_pvp_loop.wav` |
| The Dread-Yacht | `mu_hub_straight_ahead_synth_mockup` | `permanent/global.arc` | 75.8 s | `mu_hub_straight_ahead_synth_mockup.wav` |
| Arena battle | `mu_arena_fight_stage1_loop` | `permanent/global.arc` | 26.7 s | `mu_arena_fight_stage1_loop.wav` |
| Dragon's Peak | `mu_dragons_peak_puzzle_loop_fin001` | `level/Level_046_Dragon_Expansion.arc` | 44.3 s | `mu_dragons_peak_puzzle_loop_fin001.wav` |
| End credits | `mu_credits_giants` | `level/Credits_Giants.arc` | 96.3 s | `mu_credits_giants.wav` |

The banks have no loop points, so rodio loops the whole file. Each track was picked for a clean seam: at the end-to-start join, the click energy is no higher than in the rest of the track. Some well-known loops failed that test, such as `mu_dragons_peak_exploration_loop_fin001` and `mu_210_explore`. The credits track has about 0.9 s of silence at the join.

Each WAV is named after its sound. When a track switches to another sound, the launcher converts it again at the next start and deletes WAV files that no track uses.

The Dread-Yacht has seven arrangements of one song in `permanent/global.arc`, all 75.8 s long. On the ship the game plays `synth_mockup`, despite its name: a recording of the hub fits that arrangement alone. `orchestral` is the quietest and dullest of the seven.

Each archive is an IGA v8 archive. The launcher finds each sound by its name in the archive's name table and copies the uncompressed FSB5 bank (XMA2, 48 kHz stereo) to `cache/music/`. The pinned `vgmstream-cli` converts the bank to WAV. rodio plays the chosen track in a loop on its own thread. The music stops while the game runs. Without a sound device the launcher stays silent.

Settings › Music and look turns the music on or off and sets the track and the volume. The default volume is 20 %. `launcher.toml` saves the choices as `music`, `music_track` and `music_volume`. `music_track` is the track id (`title`, `versus`, `ship`, `arena`, `dragon`, `credits`) or `shuffle`.

**Shuffle** plays each converted track once, then a random other one; the same track never plays twice in a row. The music chip in the header turns the music on or off. The arrow next to it skips: in Shuffle to another random track, otherwise to the next track in the list, which then becomes the saved choice.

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

The workflow builds the Windows launcher and kit, but neither has run on a Windows PC yet. Check these on the first test:

- the player's PC needs Visual Studio Build Tools with "Desktop development with C++" (MSVC STL and Windows SDK, about 6 GB); the PC check step names it when the test compile fails;
- the kit is built with the newest Visual Studio on `windows-latest`, and its libraries need an MSVC STL at least that new on the player's PC;
- folders, ISO import, the toolchain unpack, the build, Stop, Play, the self-update, the Start menu entry and uninstall;
- **Copy saves** from `Documents\giantsrecomp`;
- SmartScreen warns about the unsigned `.exe`.
