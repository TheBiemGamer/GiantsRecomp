# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `ui1_session.py <seconds> [game args]`: starts one game run and keeps it open; runs one command per line from `out/ui1/cmd.fifo` and writes the reply to `out/ui1/session.out`.
- `ui1_send.sh '<command>'`: sends one command to a running session and prints the reply. Commands: harness socket commands, `sleep <s>`, `exec <file.py>`, `png <name>`, `end`.
- `ui1_to_general.sh`: drives a fresh session from the title screen to the in-game pause menu > Settings > General page.
- `ui1_page.py`: `exec` script: returns the title of the current menu page and the focused item. Needs a build with game_ui or `--ui1_probe=true`.
- `ui1_game.py`: the `Game` class the scripts above use: lock, launch, socket client.
- `ui1_igz.py`: lists objects, script ops and their variable paths in an extracted `.bld` (uses `grtool at`).
- `ui1_mem.py`: reads guest memory dumps saved by the harness: values, strings, references, objects by name.
- `ui2_settings.sh`: on a fresh `ui1_session` run, toggles "Skip intro movies" on the title screen and in the pause menu Settings > General, uses the game's own items and plays a minute; shots in `out/ui2/`. Start the session with `UI_NO_SKIP_INTRO_FLAG=1`.
- `ui2_intro.sh`: boots the title screen with the current `giantsrecomp.toml` and prints `skip_intro`, the logo movies cut and the time to the first menu script.
- `ui2_dump.py`: `exec` script: appends the open menu page, its item infos and their members as a tree to `out/ui2/dump.txt`.
- `ppm2png.py <in.ppm> <out.png>`: converts a harness frame to PNG.

The `ui1_*` scripts take the machine-wide game lock (or none with `GAME_SLOT_HELD=1`, when started under `gamelock.sh`); `UI_NO_SKIP_INTRO_FLAG=1` leaves out `--skip_intro=false` so `giantsrecomp.toml` decides. They use a reflinked copy of `rom/` in `out/fe/rom` that starts at the title screen.
