# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 3 functional runs share the machine; `--timing` waits until no game runs and then runs alone.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
- `tsap1_run.sh <log> [game options...]`: runs the game headless and muted in a game slot; `GIANTS_BIN` picks a baseline binary.
- `tsap1_sock.py <socket> <command...>`: sends one command to a running game's `--harness_socket`.
- `tsap1_fe_newgame.sh <out-dir> [game options...]`: front end to a new game on a fresh save (needs `out/fe/rom`), with shots of the title, the difficulty menu and 10 s and 20 s after it.
- `tsap1_pair_frames.py <ref-glob> <other-glob>...`: pairs frames from runs with different timing by structure and prints their mean brightness.
- `fps_probe.py run <exe-dir> <rates> <out.json> [reps] [resolution] [clock-scale]`: game clock speed, walk speed and fall time at several `frame_rate_limit` values in one launch; `report` prints the table. A clock scale below 1 stands in for a frame rate the machine cannot reach.
- `fps_check.py run <exe-dir> <rate> <out.json> [key=value ...]`: camera follow, melee lunge, pause menu fade, the First Vista cutscene and frame-time percentiles at one frame rate; `report` prints one line per run.
- `fps_pace_probe.patch`: temporary SDK patch (apply in `thirdparty/rexglue-sdk`, never commit) that logs the frame limiter every 5 s: how late frames reach it, sleep overshoot and frame-interval percentiles.
