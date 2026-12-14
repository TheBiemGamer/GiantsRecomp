# Architecture

How Giants Recompiled is put together, and how the game talks to a Portal of Power. See also:
the [portal library docs](https://github.com/TheBiemGamer/skylanders-portal/tree/main/docs) (wire format, figure format and the in-game picker),
`docs/dev/build.md` (codegen fixes and testing), `docs/dev/reverse-engineering.md` (identifying
functions and naming them).

## Repository layout

```
GiantsRecomp/
  rom/                         user's own game dump, git-ignored (except rom/README.md)
  giantsrecomp_manifest.toml   ReXGlue project manifest
  giantsrecomp.toml.example    settings template (build dirs, packages and the installer use it)
  config/default.toml          codegen fixes for default.xex (included by the manifest)
  generated/                   codegen output, git-ignored (rexglue.cmake is tracked)
  src/
    CMakeLists.txt             list of the game executable's own sources
    main.cpp                   entry point
    app/                       app class (startup, fonts, paths, frame stats), language, XEX check
    hooks/                     game hooks, one file per fix (intro skip, ultrawide)
    harness/                   test harness: scripted input, frame capture, memory dumps (not on Windows)
    xexcheck/                  giantsrecomp_xexcheck, the XEX check the installer runs
  tests/                       unit tests for the app (XEX check)
  tools/re/                    Ghidra scripts for naming functions (Windows only)
  installer/                   Inno Setup script and files for the Windows installer
  thirdparty/                  rexglue-sdk and skylanders-portal, as git submodules
  docs/
    settings.md                every player setting
    game/default.xex.sha256    the pinned game executable
    dev/
      architecture.md          this file
      build.md                 codegen fixes and testing
      development.md           building from source
      releasing.md             cutting a release and packaging the installer
      reverse-engineering.md   identifying and naming functions with Ghidra
      task-spec.md             template for agent task specs
```

## SDK fork

`thirdparty/rexglue-sdk` is a fork of ReXGlue v0.10.0
([TheBiemGamer/rexglue-sdk](https://github.com/TheBiemGamer/rexglue-sdk)). Its changes:

- Portal: the `XamInputNonControllerGetRaw`/`SetRaw` exports forward to an app handler.
- Language: `XGetLanguage` and `XamGetLanguage` follow `user_language`; more `XLanguage` values.
- Frame rate: the `frame_rate_limit` setting, guest speed separate from the host frame rate, steady
  frame pacing, and a guest frame counter for the F3 FPS line.
- Display: guest video modes snap to a console resolution; `present_use_actual_aspect`.
- Codegen: GapFill also splits functions after a tail `bctr` and a backward `b`.
- Settings file: TOML strings are escaped, and settings are saved grouped by category.
- Harness: a guest frame hook at the end of `VdSwap`, and `capture_shader_constants`.
- Build: the FidelityFX targets build without the UTF-16 resource script.

## Portal layering

```
Game (guest, PowerPC) ── XamInputNonControllerGetRaw/SetRaw (xam.xex ordinals 1185/1186)
      │
rexglue-sdk (fork)            NonControllerHandler hook (rex/kernel/xam/noncontroller.h)
      ▼
thirdparty/skylanders-portal  skylanders_portal_rex: settings, XAM handler, save-error banner,
      │                                             UsbPortal (hidapi), Xbox 360 portal (WinUSB),
      │                                             SDL speaker audio
      ▼                       skylanders_portal_core: SoftwarePortal, RealPortalBridge (hybrid),
                                                      XamBridge (0B 14 framing), figure files,
                                                      catalog, figure stats
```

The portal emulation lives in the [skylanders-portal](https://github.com/TheBiemGamer/skylanders-portal)
submodule, shared with Trap Team Recompiled. It started as this project's own portal code.

- **`portal::PortalDevice`** (`portal/portal_device.h`): the interface the rest of the portal code
  depends on. A `Report` is a raw 32-byte array with no console-specific framing. A figure
  (`FigureData`) is 64 blocks of 16 bytes (1024 bytes total), matching a real Portal of Power tag.
- **`portal::SoftwarePortal`** (`portal/software/software_portal.cpp`): answers the game's command
  reports and manages up to 16 figure slots. Its control API (`PlaceFigure`, `RemoveFigure`,
  `HasFigure`, `Figure`, `Source`) is thread-safe, so the overlay can drive it from another thread.
- **`portal::UsbPortal`** (`portal/usb/usb_portal.cpp`): opens the first attached device on a small
  VID/PID whitelist via hidapi and relays raw reports both ways. Commands go out through
  `hid_send_output_report()` (a HID `SET_REPORT` control transfer), because the real hardware drops
  interrupt-OUT commands. No driver replacement (WinUSB/Zadig) is needed.
- **`portal::RealPortalBridge`** (`portal/hybrid/real_portal_bridge.cpp`): in `hybrid` mode, reads
  each figure on a real portal into a `SoftwarePortal` slot as a copy and writes the game's changes
  back to the toy. The game only ever talks to the `SoftwarePortal`.
- **`portal::XamBridge`** (`portal/xam_bridge.cpp`): translates the XAM raw reads and writes to a
  `PortalDevice`, adding and removing the Xbox 360 frame header (`0B 14` + 30-byte payload).

Paths above are relative to `thirdparty/skylanders-portal/src/`. See the
[portal library docs](https://github.com/TheBiemGamer/skylanders-portal/tree/main/docs) for the wire format.

## Hooking the game

The game does not import a portal-specific function. At runtime it resolves two undocumented
`xam.xex` exports by ordinal (`XamInputNonControllerGetRaw`/`SetRaw`, ordinals 1185/1186) and calls
them through two small recompiled wrapper functions, `sub_82403BB8` (read) and `sub_82403C28`
(write). The rexglue-sdk fork implements these exports and forwards them to one handler that the
app registers, so no game address is hooked for the portal.

`skylanders::InstallPortal()` (called from `OnPostSetup`) creates the backend selected by the
`portal_mode` cvar (`hybrid`, `software`, `usb` or `none`) and registers the handler. The backend lives for
the whole process, because game threads may still call into it during shutdown. With
`portal_mode = none`, the game's own "Can't find the Portal of Power"
path runs unchanged. `OnCreateDialogs` shows the library's save-error banner; GiantsRecomp does not
register the library's F6 overlay (figures are managed in the pause menu, `src/game_ui/portal_picker.cpp`).

## Settings

Runtime configuration is ReXGlue cvars (`REXCVAR_DEFINE_*`), loaded from `giantsrecomp.toml` next
to the executable and overridable with `--flag` or `REX_*` environment variables. `docs/settings.md`
lists every player setting. `portal_test_figure` is for development only: it puts an all-zero test
figure on the portal, which the game reports as a problem toy.

`gpu_allow_invalid_fetch_constants` is on by default: `GiantsrecompApp::OnFinalizePaths` sets it as a
program default (the SDK's own default is off), so a settings file or `--flag` still overrides it.
ReXGlue's Xenos GPU plugin skips a texture whenever its fetch constant's type is "invalid" unless
this flag is set, and this game binds such textures on most draws (title screen, battle levels).
