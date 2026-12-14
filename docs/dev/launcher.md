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

`player/CMakeLists.txt` runs codegen at configure time, so one configure and one build make the game. It finds only the kit's SDK (`CMAKE_FIND_USE_PACKAGE_REGISTRY OFF`).

The launcher's game settings page comes from `src/game_ui/settings_table.h` and the cvars' `REXCVAR_DEFINE_*` lines, read by `launcher/build.rs`. A row that build.rs cannot parse fails the launcher build.

## Folders

One root per user: `~/.local/share/giantsrecomp-launcher` on Linux, `%LOCALAPPDATA%\GiantsRecomp` on Windows. A `portable.txt` next to the launcher puts it in `GiantsRecomp-data` beside the launcher.

| Folder | Holds |
|---|---|
| `data/game/` | The game files, copied from the folder or extracted from the ISO (`xdvdfs` finds the XGD2 and XGD3 game partition). |
| `data/profiles/<name>/` | `giantsrecomp.toml` and `userdata/` (saves, figures, caches). Kept by updates and by uninstall unless the player asks. |
| `data/versions/<version>/` | The built game. The installed version and the one before it stay. |
| `cache/` | Build tools, downloads, build trees. |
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
| `GIANTSRECOMP_AUTOPILOT=<disc>` with `GIANTSRECOMP_SHOTS=<dir>` | Walks the window through disc, build, settings and Play, and saves a screenshot of each screen. |

`giantsrecomp-launcher --headless <command>` runs the same steps without a window; `--help` lists them.

## Design mockups

`launcher/examples/mockup.rs` draws each planned screen with sample data, in the colours and fonts of `launcher/src/look.rs`. It saves every screen in light and dark as a PPM file and exits:

```sh
cd launcher
MOCKUP_SHOTS=../out/mock cargo run --release --example mockup
```

`MOCKUP_SCREEN=<name>` saves one screen, such as `05-build`. `MOCKUP_ART=<jpg>` puts a picture in the Home hero card. The window needs a display; on a machine without one, run it inside `kwin_wayland --virtual --width 1600 --height 1000 --exit-with-session <program>`.

The fonts in `launcher/assets/fonts` are Lilita One and Nunito (SIL Open Font License) and a subset of Lucide icons (ISC). Their licence files are next to them.

## Windows

The launcher code has Windows paths (folders, Start menu entry, `HKCU` uninstall entry, replacing the running `.exe`), but none of it has run. A Windows release still needs:

- a Windows kit (`make_kit.sh` runs only on Linux),
- the MSVC STL and Windows SDK on the player's PC for clang: Visual Studio Build Tools with "Desktop development with C++",
- a Windows build of the launcher (cross-compiling needs the same Microsoft headers).
