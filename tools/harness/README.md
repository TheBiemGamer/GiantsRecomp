# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.

- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 3 functional runs share the machine; `--timing` waits until no game runs and then runs alone.

- `fps_probe.py run <exe-dir> <rates> <out.json> [reps] [resolution] [clock-scale]`: game clock speed, walk speed and fall time at several `frame_rate_limit` values in one launch; `report` prints the table. A clock scale below 1 stands in for a frame rate the machine cannot reach.

- `fps_check.py run <exe-dir> <rate> <out.json> [key=value ...]`: camera follow, melee lunge, pause menu fade, the First Vista cutscene and frame-time percentiles at one frame rate; `report` prints one line per run.
