# Giants Recompiled

An unofficial PC port of the Xbox 360 version of Skylanders Giants, made by static recompilation with [ReXGlue](https://github.com/rexglue/rexglue-sdk). It supports both a real Portal of Power and a virtual one, so you can play without the toy hardware.

This repository contains **no game data**. You need your own copy of the game.


This is a solo, for-fun project to see whether a static recompilation of Skylanders Giants was possible. It's early but playable. It isn't meant to compete with playing the game on Cemu, and realistically it may never surpass that experience. The point was the challenge, not replacing an existing emulator.


## Getting started

Windows is the main target. You'll need a 64-bit PC running Windows 10 or 11, with a graphics card that supports DirectX 12. You'll also need your own copy of the Xbox 360 disc of *Skylanders: Giants*, **version 1.0**, either as an ISO file or already extracted to a folder. The game checks your copy when it starts and won't run any other version.

Once you have that:

1. Download `GiantsRecompSetup.exe` from [Releases](https://github.com/TheBiemGamer/GiantsRecomp/releases).
2. Run it and point it at your ISO or extracted folder.
3. Choose your Portal of Power mode and display resolution.
4. Launch **Giants Recompiled** from the Start Menu.

Anything else can be changed later in the game's own menus, under **Settings > PC Settings**.

**Linux:** it's possible to build and run it on Linux with a Vulkan 1.x capable GPU, but it's experimental, so use it at your own risk. There's no installer, so you'll need to build it yourself (see [Building from source](#building-from-source)).

---

## Portal of Power

Pick how you want to use the portal with `portal_mode`. You can set it in the installer, in the game under **Settings > PC Settings > Sound and portal**, or in `giantsrecomp.toml`.

| Mode | What it does |
| --- | --- |
| `"hybrid"` (default) | The virtual portal, plus a real Portal of Power as soon as you plug one in. Without a real portal it works like `"software"`. |
| `"software"` | A virtual portal with your own figures, up to 16 at once. Pick figures in the pause menu under **Skylanders**, and make new ones under **Create a Skylander**, which puts the new figure on the portal. When the game asks for a Skylander, the figure library opens by itself (`portal_open_figures`). |
| `"usb"` | Uses only a real Portal of Power over USB. Just plug it in, no driver changes needed. Tested with a Wii U Traptanium portal. |
| `"none"` | No portal at all. |

> [!NOTE]
> **Linux:** a real portal needs a udev rule, or the game can't open it (the log says `opening 1430:0150 failed: ... LIBUSB_ERROR_ACCESS`). Install the rule once, then plug the portal in again:
>
> ```sh
> sudo cp packaging/linux/70-skylanders-portal.rules /etc/udev/rules.d/
> sudo udevadm control --reload && sudo udevadm trigger
> ```

**Want to use your real figures without the toy?** In `"hybrid"` mode, each figure you put on a real portal is copied to the `real` folder in your figures folder, and the game's progress is saved both to the toy and to that copy. Use the copy later in `"software"` mode, from the pause menu's **Skylanders** page. `"usb"` mode makes no copies.

Before the game first saves over a figure file in a session, and every 30 minutes after that, it keeps a backup (the newest 10 per figure). To restore one, put the figure on the portal, open its page (pause menu, **Skylanders**, the middle card, which names the figures on the portal, then the figure) and choose **Backups**. **Delete** on that page lifts the figure off and moves its file to `Backups/Deleted` next to your figures folder; **Restore <name>** at the end of the middle card's page brings it back.

**Rename** on that page gives a figure in play a nickname. It opens the game's own nickname keyboard; **Done!** saves the name to the figure file. The game shows the same screen when you press Back in play and choose **Manage**, **Nickname**. For a figure from another save, the game may first ask whether to show visiting nicknames.

Game saves survive a crash: if the game stops in the middle of a save, the next start puts the previous save back. The 3 saves before the current one of each slot stay in `Backups/Saves` in your save folder. To restore one, quit the game and copy the files from its `package` folder over the slot's folder (for example `Save_Slot_1`).

---

## Controls

These keys work no matter what you're playing with:

| Key | What it does |
| --- | --- |
| **F3** | Shows FPS and frame time |
| **F7** | Achievements |

### Playing with keyboard and mouse

With `mnk_mode = true` (on in the settings file you get), your keyboard works as a controller. You can rebind any key with its own `keybind_*` setting, for example `keybind_a = "LMB,Space"`. A comma-separated list means either key works.

| Controller | Default key(s) |
| --- | --- |
| A (attack 1, accept) | Left mouse button or `Space` |
| B (attack 3, back in menus) | Middle mouse button or `Backspace` |
| X (attack 2) | Right mouse button |
| Y | `E` |
| Left trigger | `Q` |
| Right trigger | `R` |
| Left shoulder | `1` |
| Right shoulder | `3` |
| Left stick | `W` `A` `S` `D` |
| Left stick press | `F` |
| Right stick | Arrow keys |
| Right stick press | `K` |
| D-pad | `Shift` + arrow keys |
| Back | `Tab` |
| Start (pause) | `Escape` or `Return` |
| Guide | Not bound |

---

## Settings

The easiest way to change settings is in the game's own menus, under **Settings > PC Settings** on the title screen or in the pause menu. Everything is saved in `giantsrecomp.toml`, which lives next to `giantsrecompiled.exe`:

- **If you used the installer:** `%LOCALAPPDATA%\Programs\Giants Recompiled`
- **If you built from source:** in your build folder (for example `out\build\win-amd64-release`). CMake creates it when you configure the build, as a copy of [`giantsrecomp.toml.example`](giantsrecomp.toml.example), and an existing file is never overwritten.

[`docs/settings.md`](docs/settings.md) lists every setting, with its default and what it does.

---

## Something not working?

| Problem | What to try |
| --- | --- |
| The game won't start and says it's the wrong version | Only Skylanders Giants **v1.0 (USA/EU)** works. |
| You need the log for a bug report | The game prints the log file's path when it starts. By default it is `logs/giantsrecomp_NNN.log` in the game's folder, next to the executable. When the log grows past 5 MB it rolls over into `.1.log`, `.2.log` and so on; the start of the run stays in `-start.log`. |
| Parts of the screen, or all of it, are blank | Check that `gpu_allow_invalid_fetch_constants` is not set to `false` in your settings file. |
| F3 or F7 overlay text is too small | Raise `ui_scale` in `giantsrecomp.toml`. |
| It's slow or stuttery | Use the **Release** build. Some stutter the first time an effect shows up is normal and gets better the second time. Cutscenes are the heaviest part. |
| Ultrawide: cutscene movies look stretched | Known limit for now. The game itself fits any window shape. |
| Linux: the screen has a red tint | Known bug, and it isn't fixed yet. It shows up from the title screen onward. |
| Linux laptop: it runs slowly | The automatic GPU pick can land on the integrated GPU. Set `vulkan_device` to your discrete GPU's index. |

---

## Where things stand

**Works today**
- The game starts, renders, plays sound, and you can play through **Story mode** with a controller
- Virtual portal with up to 16 figures, and a real USB portal
- Dumping your own figures
- Keyboard and mouse controls
- Ultrawide resolutions, with a wider camera and the HUD at the screen edges
- Skipping the startup logo movies

**Not there yet**
- It can be slow, especially in the Debug build
- Modes other than Story haven't been tested
- **Linux** builds and runs, but it's rougher than Windows: noticeably slower on the same hardware, plus the red tint bug above

---

## Building from source

You only need this if you're developing or would rather not use a prebuilt binary. The full guide is in [`docs/dev/development.md`](docs/dev/development.md).

- **Windows:** Visual Studio 2022 (with the C++ tools), CMake, Ninja and Git
- **Linux:** clang 20+, CMake, Ninja and Git

Extract your game into `rom\` so that `rom\default.xex` exists (tools like `extract-xiso` or `xdvdfs` work for this). Then run:

```
just play-release
```

That builds the game if needed and launches it. Use `just play-debug` for the Debug build. You can also run the executable directly:

```
out\build\win-amd64-release\giantsrecompiled.exe   # Windows
out/build/linux-amd64-release/giantsrecompiled     # Linux
```

---

## A note on AI

I used Claude a lot while making this. It's my first static recompilation, and having an AI to work through problems with sped things up enormously. I wouldn't have gotten this far, this fast, without it.

I know AI is a sore subject for some people, and that's a completely fair position. For me, this project was about learning how recompilation works, and Claude was a tool that helped me get there faster, not a replacement for understanding what the code does.

## Credits

This project stands on other people's work.

- **[DimensionsRecomp](https://github.com/NeverCookFirst/DimensionsRecomp)** by NeverCookFirst inspired this project, and I looked at its code and approach. It brought LEGO Dimensions to PC with a virtual toy pad and real-portal support, built on ReXGlue.
- **[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)** by Tom Clay is the recompiler and runtime everything here is built on. It comes from the [Xenia](https://xenia.jp) emulator (Ben Vanik and contributors) and is inspired by [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) by hedge-dev. It's included as a submodule, as a fork with a few changes ([list](docs/dev/architecture.md#sdk-fork)), and keeps its own license (`thirdparty/rexglue-sdk/LICENSE`).
- **[Cemu](https://github.com/cemu-project/Cemu)** and **[RPCS3](https://github.com/RPCS3/rpcs3)** already emulate the Portal of Power. I read how they handle it to learn the commands, the Xbox 360 message format, and the figure layout. No code was copied, and each project has its own license.
- **[Skylanders Ultimate NFC Pack V15](https://skylandersnfc.github.io/Skylanders-Ultimate-NFC-Pack/)** provided the figure dumps used to build the built-in Skylander name/id catalog for the figure creator and picker.
- **[extract-xiso](https://github.com/XboxDev/extract-xiso)** is included (prebuilt, unmodified) in `installer/` to unpack an Xbox 360 ISO during installation. It keeps its own license (`installer/extract-xiso.LICENSE.txt`).
- Figure save-data decoding (level, gold, nickname) builds on public reverse-engineering of the Skylanders NFC format: **[SkyReader](https://github.com/reedstrm/SkyReader)** and Marijn Kneppers' **["Reverse engineering Skylanders' Toys-to-life mechanics"](https://marijnkneppers.dev/posts/reverse-engineering-skylanders-toys-to-life-mechanics/)**.
- Everyone who documented the Portal of Power and its figures, and made the dumping tools that let people keep their own figures.

## License and legal

The code and documentation in this repository are released under the [MIT license](LICENSE). That doesn't cover the game or its data, which you need to own and supply yourself, or the third-party components in `thirdparty/`, which keep their own licenses.

This is an unofficial fan project. It isn't affiliated with, endorsed by, or connected to Activision, Toys for Bob, or the owners of Skylanders. Skylanders and related names are trademarks of their owners. No game data is distributed here, and release binaries contain recompiled code only.