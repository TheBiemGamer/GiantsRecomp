# Settings

This page lists every setting a player can change, with its default and what it does.

Change settings in the game's own **Settings** menu (on the title screen and in the pause menu), in `giantsrecomp.toml`, or as a command-line flag such as `--portal_mode usb`. A flag overrides the file. The installer and a source build both create `giantsrecomp.toml` from [`giantsrecomp.toml.example`](../giantsrecomp.toml.example). Some settings in that file differ from the built-in default; the **Settings file** column shows those values.

The game reads `giantsrecomp.toml` from the folder that holds the game binary, and the Settings menu saves to that same file. `--user_data_root` does not move it. The launcher keeps one `giantsrecomp.toml` per profile: it copies that file next to the game before Play and copies it back when the game exits. A menu change to a setting that a flag also sets is saved, but at the next start the flag wins again.

## Settings in the game's menus

The game's **Settings** screen has four tiles: **General**, **Audio**, **Controls** and **Graphics**. General and Audio start with the game's own items. Left and right change a value; the change is saved to `giantsrecomp.toml` at once. Most changes apply at once. Render scale, 3D res. and Language are marked "(restart)": the game sets them up at startup, so they apply after the next start.

A tile with more items than fit on one screen has more pages, shown in the title ("Graphics 1/3"). Press down on the last item to go to the next page, and up on the first item to go back. **B** always returns to the Settings tiles, from any page.

| Tile | Items (setting) |
| --- | --- |
| General | The game's Visiting Nicknames, Language (`language`), Skip intro movies (`skip_intro`), Skip opening movie (`skip_opening_movie`), Faster startup (`fast_boot`), Faster loading screens (`fast_loading_screens`), Nightmare from start (`nightmare_from_start`), Fix speed at high FPS (`game_step_floor_fix`), Fix motion at high FPS (`frame_rate_motion_fix`), Smooth 30 Hz logic (experimental) (`logic_30hz_interp`) |
| Audio | The game's Music, Voice and Effects volume, Surround (`audio_channels`: Auto, or Off for stereo), Portal (`portal_mode`: Both, Virtual, Real or Off), Portal sound (`portal_audio`), Portal volume (`portal_speaker_volume`, Off, 25, 50, 75 or 100) |
| Controls | Button layout (`pad_bind_*`, see below), Rumble (`rumble_strength`, Off to 100%), Stick deadzone (`stick_deadzone`, 0% to 30%), Button icons (`button_prompts`, Auto, Xbox, PlayStation or Nintendo), Movie skip button (`movie_skip_button`, Off, Start, A or Both), A skips story movies (`movie_skip_with_a`), Skip any cutscene (`cutscene_skip_always`), Keyboard as controller (`mnk_mode`), Show controller (the game's picture of the controller) |
| Graphics | Render scale (`resolution_scale`, 1x to 4x), 3D res. (`scene_resolution`, Native or Console), FPS limit (`frame_rate_limit`, 30 to 240 or Off), Window size (`resolution`, Auto, 720p, 1080p, 1440p or 4K), Full screen (`fullscreen`), VSync (`vsync`), Fit picture to window (`present_use_actual_aspect`), Show performance (`perf_overlay`), Filtering (`anisotropic_override`), Glow strength (`bloom_strength`, off to 3.0), Wide view (`ultrawide_fov`), Wide HUD (`ultrawide_hud`), Colour (`color_grade`, Off, Vivid, Warm, Cool or Custom), Ambient occlusion (experimental) (`ambient_occlusion`) |

**Button layout** sets all 14 `pad_bind_*` settings at once: **Standard** maps every button to itself, **Swap A-B** swaps A and B. When `giantsrecomp.toml` holds another mapping, the item shows **Custom**; choosing Custom again after a change brings that mapping back. Map single buttons in the file.

A value in the file that is not one of the menu's choices shows as the nearest choice, and stays in the file until you change it in the menu.

## Portal of Power

| Setting | Default | Settings file | What it does |
| --- | --- | --- | --- |
| `portal_mode` | `"hybrid"` | | `"hybrid"`: the virtual portal, plus a real portal over USB as soon as you plug one in; figures on the real portal appear on the virtual one as copies, marked "(Real)" in the pause menu's **Skylanders** page. `"software"`: a virtual portal only, pick figures in the pause menu under **Skylanders**, and make new ones under **Create a Skylander**. `"usb"`: a real portal over USB only. `"none"`: no portal. The installer asks for this one. A change in the menu switches the portal at once. Between `"hybrid"` and `"software"`, the figures from the pause menu stay on the portal; copies of real figures stay only while the real portal is on. A switch to `"usb"` or `"none"` takes the virtual figures off. |
| `portal_figures_dir` | `""` | | The folder the pause menu's **Skylanders** page lists `.dump` files from, including subfolders. Empty means the `figures` folder in your user data folder. **Create a Skylander** saves new figures here, in a subfolder per game, and puts each new figure on the portal. |
| `portal_open_figures` | `true` | | Open figures when no portal. When the game asks for a Skylander ("Please put a Skylander on the Portal of Power"), the figure library opens by itself, also for player 1 in battle levels. B closes the library and shows the game's prompt again; START opens the pause menu there. The game's own prompt stays for player 2 in a battle level, and with a real portal connected in `"hybrid"` mode. |
| `portal_figure` | `""` | | A figure dump to put on the portal at startup. The game saves its changes back to this file. |
| `portal_audio` | `"auto"` | | Sound from the portal's speaker. `"auto"` plays it on the real portal in `usb` mode and on your PC speakers in `software` and `hybrid` mode. `"off"` mutes it. |
| `portal_speaker_volume` | `1.0` | | Volume of the portal sound on your PC speakers, from `0.0` to `1.0`. |

## Graphics

| Setting | Default | Settings file | What it does |
| --- | --- | --- | --- |
| `resolution` | `""` | `"1920x1080"` | The window size, like `"1920x1080"`, `"1440p"` or `"4k"`. A change resizes a window that is not full screen at once; a full-screen window takes the size when it leaves full screen. The installer asks for this one. |
| `resolution_scale` | `1` | | Renders at 1x to 8x the resolution, then scales down to your window. Sharper, but harder on your GPU. The installer asks for this one. Takes effect after a restart: the GPU caches and shaders are built for one scale. |
| `scene_resolution` | `"native"` | | 3D resolution. `"native"` draws the 3D scene at your window's size divided by `resolution_scale`, with square pixels, up to about 1520x856 (the most the emulated EDRAM holds). `resolution_scale` then draws that scene at 2x, 3x or 4x the pixels. `"console"` draws it at the Xbox 360's 1000x600 and stretches it. A size such as `"1280x720"` also works. Needs a restart: the game makes its 3D render targets once, at startup. `"native"` also keeps the window size the game started with. |
| `frame_rate_limit` | `0` | `60` | The frame rate the game runs and draws at, from `1` to `1000`. `0` means 30 FPS, the speed of the console. `1000` never limits the frame rate; the menu shows it as Off. With `game_step_floor_fix` on, the game keeps its normal speed from 20 FPS up; below 20 FPS it runs in slow motion, as on the console. |
| `ultrawide_fov` | `true` | | On a screen wider than 16:9, shows more of the scene at the sides instead of stretching the picture, and shows movies at 16:9 with black bars at the sides. Follows the window when you resize it. |
| `ultrawide_hud` | `true` | | On a screen wider than 16:9, moves the HUD to the screen edges and keeps menus in proportion. |
| `present_use_actual_aspect` | `true` | | On a screen wider than 16:9, shows the picture at the window's shape, so the ultrawide picture is not squeezed. |
| `present_effect` | `"bilinear"` | | How the picture is scaled to your window: `"bilinear"` (smooth), `"cas"` (sharpened) or `"fsr"` (AMD FSR 1, a sharper upscale when the window is larger than the picture the game draws; it shows colour banding in the sky for now). |
| `present_cas_additional_sharpness` | `0.0` | | Extra sharpness with `"cas"`, from `0.0` to `1.0`. |
| `anisotropic_override` | `5` | | Texture sharpness at a shallow angle: `5` = 16x, `4` = 8x, `3` = 4x, `2` = 2x, `1` = 1x, `0` = off, `-1` = what the game asks for. |
| `gpu_allow_invalid_fetch_constants` | `true` | | Draws textures whose GPU fetch constant has the "invalid" type, as the console does. With it off, those textures are skipped and the log warns once per texture. Keep it on. |
| `bloom_strength` | `1.0` | | Strength of the glow around bright areas, from `0.0` (off) to `3.0`. `1.0` is the game's own. |
| `color_grade` | `"off"` | | Colour grading: the colour look of the 3D scene. The HUD and menus keep their colours. `"vivid"`: more colour and contrast. `"warm"`: golden light. `"cool"`: blue daylight. `"custom"`: the file in `color_grade_file`. **Vulkan only.** |
| `color_grade_file` | `""` | | The colour lookup file `"custom"` uses: a 3D `.cube` file (the format photo and video editors export), up to 64x64x64. A full path, or a file name in the `data/color_grading` folder next to the game. Grade for the picture as it looks on screen. |
| `ambient_occlusion` | `false` | | Ambient occlusion: a soft shade where objects meet the ground and in corners, which gives the scene more depth. It fades out in the distance and close to the camera, where plants in front would let the shade show through. **Vulkan only.** |
| `soft_shadows` | `false` | | Softer edges on the shadows that characters and objects cast. Only in the settings file, not in the menu. **Vulkan only.** |
| `vsync` | `true` | | Waits for the screen's refresh before it shows a frame, so the picture does not tear. |
| `fullscreen` | `true` | | Plays the game in full screen. |
| `vulkan_device` | `-1` | | **Linux only.** The GPU to use, by number. `-1` picks one for you. On a laptop, set your discrete GPU if the game runs slowly. |

## Controls and overlays

| Setting | Default | Settings file | What it does |
| --- | --- | --- | --- |
| `mnk_mode` | `false` | `true` | Lets the keyboard act as a controller. Set to `false` to use only a real controller. |
| `button_prompts` | `"auto"` | | The button icons in menus and hints. `"auto"` matches the first connected controller: PlayStation icons for a PlayStation controller, Nintendo letters for a Switch controller, Xbox icons for anything else. `"xbox"`, `"playstation"` and `"nintendo"` pick one style. Only the A, B, X and Y icons change; the sticks, d-pad, Start and Back icons stay as they are. |
| `keybind_*` | see [Controls](../README.md#playing-with-keyboard-and-mouse) | | The key or keys for one controller button, for example `keybind_a = "LMB,Space"`. |
| `stick_deadzone` | `0.10` | | How far a stick must move from the centre before the game sees it, from `0.0` to `0.5` of full travel. The zone is round, so diagonals keep their direction, and movement starts smoothly at its edge. Raise it if your character creeps on an idle controller. |
| `pad_bind_*` | the same button | | The button the game sees when you press a controller button: `pad_bind_a`, `_b`, `_x`, `_y`, `_lb`, `_rb`, `_back`, `_start`, `_ls`, `_rs`, `_up`, `_down`, `_left`, `_right`. Values are those names, or `"none"` to turn a button off. For example `pad_bind_x = "a"` makes X act as A. The keyboard has its own `keybind_*` settings. The game's Settings > Controls > Button layout sets them all to Standard or Swap A-B. |
| `physical_input` | `true` | | Reads controllers, the keyboard and the mouse. `false` opens no input device: the game sees one idle controller, and only the test harness (`--harness_script`, `--harness_socket`) presses buttons. `portal_mode` then defaults to `"software"`, so the game leaves a real portal alone; a `portal_mode` from the command line or the settings file still applies. Every harness script sets it to `false`, so a test run cannot read a controller someone else is playing with. Command line only. |
| `rumble_strength` | `100` | | Controller rumble strength in percent. `0` turns rumble off. |
| `audio_channels` | `"auto"` | | `"auto"` plays 5.1 surround sound on a surround device and stereo on others. `"stereo"` always mixes down to two channels, for example for headphones on a surround output. A change reopens the sound output at once. |
| `ui_scale` | `1.0` | | The size of the F3 and F7 overlays. Try `1.5` or higher on a big or high-resolution screen. Takes effect after a restart. |

## Game

| Setting | Default | Settings file | What it does |
| --- | --- | --- | --- |
| `skip_intro` | `true` | | Skips the Activision and Toys for Bob logo movies at startup. |
| `fast_boot` | `true` | | Faster startup: the copyright screen closes as soon as the title screen is loaded, instead of staying for 6 seconds. |
| `fast_loading_screens` | `true` | | The level loading card fades in and out three times faster. The loading itself is not skipped, and the card stays until the level is ready. |
| `native_decompress` | `true` | | Faster loading: unpacks the game's compressed data with native PC code instead of the recompiled game code. The unpacked data is the same. |
| `native_decompress_check` | `false` | | For testing `native_decompress`: runs both decoders on every block, logs any difference and keeps the game's own result. Loading is slower. |
| `skip_opening_movie` | `false` | | Skips the opening movie when you start a new game. |
| `game_step_floor_fix` | `true` | | Keeps the game at its normal speed above 120 FPS. The console game never moves time forward by less than 1/120 s per frame, so at a higher frame rate it runs too fast. Turn it off only to get the console behavior back. |
| `frame_rate_motion_fix` | `true` | | Keeps the camera follow, attack lunges, dashes and pushes, projectile range, blowing leaves and arena blades at the console's speed at any frame rate. The game moves them a fixed step per frame or counts their time in whole frames, so above 30 FPS the camera catches up too fast, attacks push the player too far, some dashes stop short, projectiles fly farther, leaves drift faster and arena blades spin faster. Turn it off only to get the console behavior back. |
| `logic_30hz_interp` | `false` | | Experimental. Runs the game logic 30 times per second of real time, as on the console, at any frame rate, and draws the frames in between by blending the camera, the Skylander and other moving objects, and their animation poses, between the last two logic steps. The game then plays exactly as on the console, and motion and animation look smooth at 60 FPS and above. The picture shows the game up to 1/30 s later than it happens. A teleport, a respawn or a camera cut shows at once, without blending. Below 30 FPS each logic step covers the whole frame, as with the setting off. A menu press must last about 0.1 s, as on the console. |
| `movie_skip_button` | `"off"` | | The controller button that ends the movie that is playing: `"off"`, `"start"`, `"a"` or `"start_or_a"`. |
| `perf_overlay` | `false` | | Shows the frame rate, frame time and 1% low frame rate in the top-left corner, in the game's own font. Also in the game's Settings > Graphics as "Show performance"; a change there takes effect at once and is saved to `giantsrecomp.toml`. |
| `movie_skip_with_a` | `true` | | **A** skips a story movie, as **Start** does. The Skylander movies in the menus are not affected. |
| `cutscene_skip_always` | `false` | | Lets **Y**, the game's cutscene skip button, also skip the cutscenes the game marks as unskippable or skippable on a replay only, such as boss-phase scenes. Their skip was not tested by the developers, so a level can break. |
| `nightmare_from_start` | `false` | | Offers Nightmare difficulty for a new game without finishing Story Mode first. Your save is not changed. |
| `language` | `"english"` | | The game's text and voice language: `"english"`, `"french"`, `"german"`, `"italian"`, `"spanish"` (Spain), `"spanish_latam"` (Latin America), `"portuguese"`, `"dutch"`, `"swedish"`, `"norwegian"`, `"danish"` or `"finnish"`. Takes effect after a restart: the game loads its text and voices at startup and has no way to load them again. |

## Folders

| Setting | Default | Settings file | What it does |
| --- | --- | --- | --- |
| `user_data_root` | `""` | | Where saves, achievements, the shader cache and figures go. Empty means `Documents\giantsrecomp` on Windows and `~/.local/share/giantsrecomp` on Linux. |
| `game_data_root` | `"rom"` | | The folder that holds your game files. It works only as a command-line flag, not in the settings file. |
