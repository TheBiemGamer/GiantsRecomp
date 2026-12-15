# Giants Recompiled

Play the Xbox 360 version of *Skylanders: Giants* natively on PC, with a real Portal of Power or none at all.

Giants Recompiled is a static recompilation made with [ReXGlue](https://github.com/rexglue/rexglue-sdk): the game's own code, translated to run on a PC, not an emulator. It is an unofficial fan project and contains **no game data**; you need your own copy of the game.

> [!NOTE]
> Still in progress. Story mode plays well and every level loads, but not every level has been played through yet. Linux has no installer yet.

## What you need

| | Windows | Linux |
| --- | --- | --- |
| System | Windows 10 or 11, 64-bit | x86-64, any recent distribution |
| Graphics | DirectX 12 | Vulkan |
| Game | *Skylanders: Giants* for Xbox 360, **version 1.0** (USA/EU), as an ISO or an extracted folder | same |

The game checks your copy at start and refuses any other version.

## Install

**Windows**

1. Download `GiantsRecompSetup.exe` from [Releases](https://github.com/TheBiemGamer/GiantsRecomp/releases).
2. Run it and point it at your ISO or extracted folder.
3. Pick your portal mode and screen size.
4. Start **Giants Recompiled** from the Start Menu.

**Linux:** build it yourself, see [Building from source](#building-from-source).

## Your Skylanders

You don't need the toy. The game has a **virtual portal** and a **figure library**:

- When the game asks for a Skylander, the library opens by itself. Pick one and you are back in play.
- In the pause menu, **Skylanders** opens the library: one card per element. Pick a figure and you are back in play. **+ New Skylander** at the end of an element makes a new one; an element with no figures goes straight to making one.
- The middle card shows the chosen player's figure. Press A on it to rename it, take it off the portal, or give player 2 a figure.
- Press Y on a figure to rename or delete it, or to roll back to a backup. Deleted figures stay at the end of their element, to restore.
- LB and RB choose player 1 or player 2. The header shows who you pick for. A second player can also open the library with their own pad.

A **real Portal of Power** works too: plug it in and put your figures on it. Each real figure is also copied into the library, so you can play it later without the toy.

| `portal_mode` | What it does |
| --- | --- |
| `"hybrid"` (default) | Virtual portal, plus a real portal as soon as you plug one in |
| `"software"` | Virtual portal only |
| `"usb"` | Real portal only, no copies |
| `"none"` | No portal |

> [!NOTE]
> **Linux:** a real portal needs a udev rule, or the game can't open it (the log then says `LIBUSB_ERROR_ACCESS`). Install the rule once, then plug the portal in again:
>
> ```sh
> sudo cp packaging/linux/70-skylanders-portal.rules /etc/udev/rules.d/
> sudo udevadm control --reload && sudo udevadm trigger
> ```

Your progress is safe: the game keeps backups of every figure and save slot, and a crash during a save puts the previous save back.

<details>
<summary>Backups and how to restore them</summary>

- **Figures:** before the first save over a figure in a session, and every 30 minutes after that, the game keeps a backup (the newest 10 per figure). To restore one, put the figure on the portal, open it from the library's middle card and choose **Backups**. **Delete** moves a figure's file to `Backups/Deleted` next to your figures folder; **Restore** on the middle card brings it back.
- **Save slots:** the 3 saves before the current one stay in `Backups/Saves` in your save folder. To restore one, quit the game and copy the files from its `package` folder over the slot's folder, for example `Save_Slot_1`.

</details>

## Settings

Change settings in the game itself: **Settings** on the title screen or in the pause menu. Everything is also in `giantsrecomp.toml` next to the game (installer: `%LOCALAPPDATA%\Programs\Giants Recompiled`). [docs/settings.md](docs/settings.md) lists every setting.

Highlights:

- **Any frame rate.** Set an FPS limit up to 240 or off; the game keeps its normal speed.
- **Any screen.** Window size, full screen, render scale up to 4x, and ultrawide with a wider view and the HUD at the edges.
- **Sharper and nicer picture.** 3D scene at your screen's resolution, texture filtering, glow strength and colour looks (Vivid, Warm, Cool, or your own `.cube` file).
- **Your controller.** Xbox, PlayStation or Nintendo button icons, rumble strength, stick deadzone, button layout.
- **Less waiting.** Faster startup, skip intro movies and cutscenes.
- **Language.** 12 languages, including Dutch and Latin American Spanish.

## Controls

A controller works out of the box. Keyboard and mouse work as a controller too (`mnk_mode`), and **F3** shows the frame rate, **F7** your achievements.

<details>
<summary>Keyboard and mouse keys</summary>

Change any key in `giantsrecomp.toml` with its `keybind_*` setting, for example `keybind_a = "LMB,Space"` (either key works).

| Controller | Keys |
| --- | --- |
| A (attack 1, accept) | Left mouse button, `Space` |
| B (attack 3, back) | Middle mouse button, `Backspace` |
| X (attack 2) | Right mouse button |
| Y | `E` |
| Left / right trigger | `Q` / `R` |
| Left / right shoulder | `1` / `3` |
| Left stick, press | `W` `A` `S` `D`, `F` |
| Right stick, press | Arrow keys, `K` |
| D-pad | `Shift` + arrow keys |
| Back / Start | `Tab` / `Escape` or `Return` |

</details>

## Something not working?

| Problem | What to try |
| --- | --- |
| "Wrong version" at start | Only version 1.0 (USA/EU) works. |
| Stutter the first time an effect shows | Normal: the graphics card builds its shaders once. It goes away the second time. |
| Cutscene movies stretched on ultrawide | Known limit; the game itself fits any window. |
| Linux: red tint over the picture | Known bug on some graphics cards; not fixed yet. |
| You want to report a bug | Attach the log. The game prints its path at start: `logs/giantsrecomp_NNN.log` next to the game, and `-start.log` holds the start of the run. |

## Building from source

<details>
<summary>Build steps (Windows and Linux)</summary>

You need Git, CMake, Ninja and [just](https://github.com/casey/just), plus Visual Studio 2022 with C++ tools (Windows) or clang 20+ (Linux).

1. Clone with submodules: `git clone --recursive https://github.com/TheBiemGamer/GiantsRecomp.git`
2. Extract your game into `rom/`, so that `rom/default.xex` exists (`extract-xiso` or `xdvdfs` can do this).
3. Build and start: `just play-release`

The full guide, including debug builds and tests, is in [docs/dev/development.md](docs/dev/development.md).

</details>

## Credits

- **[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)** by Tom Clay: the recompiler and runtime. It grew out of the [Xenia](https://xenia.jp) emulator (Ben Vanik and contributors) and [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) by hedge-dev. Included as a fork with a few changes ([list](docs/dev/architecture.md#sdk-fork)); it keeps its own license.
- **[DimensionsRecomp](https://github.com/NeverCookFirst/DimensionsRecomp)** by NeverCookFirst inspired this project.
- **[tsapZ's GiantsRecomp](https://github.com/tsapZ/GiantsRecomp)** and **[skylanders-portal](https://github.com/tsapZ/skylanders-portal)**: portal and figure fixes are ported from there.
- **[Cemu](https://github.com/cemu-project/Cemu)** and **[RPCS3](https://github.com/RPCS3/rpcs3)**: their portal emulation taught the portal commands and figure layout. No code was copied.
- **[SkyReader](https://github.com/reedstrm/SkyReader)** and Marijn Kneppers' [figure reverse-engineering write-up](https://marijnkneppers.dev/posts/reverse-engineering-skylanders-toys-to-life-mechanics/): figure save-data decoding.
- **[Skylanders Ultimate NFC Pack](https://skylandersnfc.github.io/Skylanders-Ultimate-NFC-Pack/)**: the figure name and id list for the library.
- **[extract-xiso](https://github.com/XboxDev/extract-xiso)**: unpacks the ISO in the installer; it keeps its own license.

This project was made with a lot of help from Claude (AI).

## License

The code and docs here are [MIT](LICENSE). The game and its data are not included and not covered; the components in `thirdparty/` keep their own licenses.

Unofficial fan project, not affiliated with or endorsed by Activision or Toys for Bob. Skylanders is a trademark of its owners.
