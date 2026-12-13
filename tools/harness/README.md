# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 3 functional runs share the machine; `--timing` waits until no game runs and then runs alone.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
- `levels.py [level or glob ...] --figure fig.dump [--jobs 3]`: boots each level of `rom/level` on its own (a copy-on-write `rom/` with `startLevel` changed), waits until the player walks under the stick, walks, attacks and turns the camera, and writes `out/compat/<run>/results.json` (reached gameplay, crash with log line, hang, frames, FPS, warning bursts) and contact sheets of 4 frames per level. It taps A every few seconds while no player is in yet (after 30 s) or the game is paused (after 40 s), to accept the figure and move dialogue on.
