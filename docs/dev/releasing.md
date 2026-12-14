# Releasing

How to cut a release: build the binary, package the Windows installer, and publish it. No CI is
involved — every step here runs on the maintainer's own machine, against their own legally-owned
copy of the game. The installer never bundles game data; it extracts it from the user's own ISO/XEX.

The launcher release (a build kit per platform, the launcher, `release.json` and `SHA256SUMS`) has
its own steps in [launcher.md](launcher.md#make-a-release).

## Build and package

```
just package-installer
```

This builds the release binary with `-DGIANTSRECOMP_EXE_ICON=OFF`, stages it with the installer's other
inputs, and compiles `installer/GiantsRecomp.iss` with Inno Setup, producing
`installer/Output/GiantsRecompSetup.exe`. See `installer/GiantsRecomp.iss` and the `package-installer`
recipe in `justfile` for what it does under the hood. Needs Inno Setup 6 installed (download from
jrsoftware.org, or `winget install JRSoftware.InnoSetup`) — the recipe checks both of its common
install locations and reports clearly if it can't find `ISCC.exe`.

A normal build puts the logo from `rom/nxeart` into the exe as its icon. That is the disc's art, so
the recipe turns it off, and the option stays off in that build folder until you set it to `ON`
again. The installed game still shows the logo in its window and taskbar: it reads it from the
player's own `rom/` when it starts.

The installer writes `giantsrecomp.toml` from `giantsrecomp.toml.example`. It replaces the values on
the lines `portal_mode = "software"`, `resolution = "1920x1080"` and `resolution_scale = 1` with the
player's choices, so change those lines in both files together.

## Before publishing, verify

- Fresh, clean Windows VM (no Visual Studio/CMake/Ninja installed) — install with a real ISO, and
  separately with an already-extracted folder; confirm the game launches both ways.
- A wrong-version `default.xex` is rejected with a clear message -- before any copying for an
  already-extracted folder; after the (unavoidable) full extraction for an ISO, since extract-xiso
  has no way to check the version without extracting first.
- Re-running the installer over an existing install preserves `rom/`, `giantsrecomp.toml`, and
  saves, and only replaces the binary.
- Uninstalling leaves `rom/` and the toml in place unless the opt-in prompt is answered "Yes";
  `unins000.exe /VERYSILENT` never prompts and defaults to leaving them.
- The Start Menu shortcut launches the game, and an "Uninstall GiantsRecomp" entry appears in both
  the Start Menu and Windows' Add/Remove Programs.

## Publish

Upload `installer/Output/GiantsRecompSetup.exe` to a new GitHub Release. Note in the release
description which exact game version/region the installer was built and tested against.

## Bump the version

`installer/GiantsRecomp.iss`'s `MyAppVersion` define should match the release tag before compiling.
