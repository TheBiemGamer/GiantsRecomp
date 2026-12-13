# Harness tools

Scripts that drive the recomp headless and muted (under the machine-wide game lock) to check a change against a baseline build. Run them from anywhere; they work from the clone root. Set `GIANTS_BIN` to run another binary, such as a baseline copy in `out/baseline/`. The SDK libraries load from the binary's folder unless `GIANTS_LIBS` names another.

| Script | Does |
|---|---|
| `run.sh [options]` | Runs the game headless and muted under the lock, with the given game options. |
| `gameplay.sh <figure.dump> <out-dir>` | Level 213: boots with the figure on the portal, then walks and attacks for 3 minutes (`walk_attack.txt`), with frames every 15 harness seconds. |
| `perf.sh <figure.dump> <out-dir>` | Level 213 with no frame cap: average and 1% low frame time over 60 s of gameplay. |
| `frontend.sh <out-dir>` | Boots a copy of `rom/` at the title screen with the intro movies on, for 60 harness seconds. |
| `socket_check.sh <figure.dump> <out-dir>` | Level 213 with the control socket: checks pause, step, shot, peek, poke, resume and quit. |
| `figure_time.sh <figure.dump> <out-dir>` | Level 213: seconds from portal start until the game first writes the figure (reads it in). |
| `frametimes.py <socket> <start-frame> <seconds>` | Measures guest frame times through the control socket. |
| `imgdiff.py <dir-a> <dir-b> [diff-dir]` | Mean absolute pixel difference between frames of the same name. |
| `sheet.py <dir> <out.png>` | Contact sheet of the frames in a folder. |

The game writes to the figure it is given, so `gameplay.sh` and `perf.sh` give each run a fresh copy of it.
