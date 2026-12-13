# Harness scripts

Scripts that run the game headless and read its menu state through `--harness_socket`. They take the machine-wide game lock and use a reflinked copy of `rom/` in `out/fe/rom` that starts at the title screen.

| Script | What it does |
|---|---|
| `ui1_session.py <seconds> [game args]` | Starts one game run and keeps it open; runs one command per line from `out/ui1/cmd.fifo` and writes the reply to `out/ui1/session.out`. |
| `ui1_send.sh '<command>'` | Sends one command to a running session and prints the reply. Commands: harness socket commands, `sleep <s>`, `exec <file.py>`, `png <name>`, `end`. |
| `ui1_to_general.sh` | Drives a fresh session from the title screen to the in-game pause menu > Settings > General page. |
| `ui1_page.py` | `exec` script: returns the title of the current menu page and the focused item. Needs a build with `--ui1_probe=true`. |
| `ui1_game.py` | The `Game` class the scripts above use: lock, launch, socket client. |
| `ui1_igz.py` | Lists objects, script ops and their variable paths in an extracted `.bld` (uses `grtool at`). |
| `ui1_mem.py` | Reads guest memory dumps saved by the harness: values, strings, references, objects by name. |
| `ppm2png.py <in.ppm> <out.png>` | Converts a harness frame to PNG. |
