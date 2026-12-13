# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 3 functional runs share the machine; `--timing` waits until no game runs and then runs alone.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.

## GFX1 probe tools

Scripts that drive the recomp headless and muted under the machine-wide game lock. They work from any folder and write into `out/gfx1/`.

| Script | Does |
|---|---|
| `gfx_run.py` | One uncapped or capped run with frame times (`--harness_frametimes`), per-thread CPU and GPU busy samples, and optional frames. Writes `summary.json`. |
| `gfx_shots.py` | Runs paused on the control socket, steps to chosen guest frames, saves the guest output (`*_guest.ppm`) and the final window picture from gamescope (`*_win.png`). |
| `crop_sheet.py` | Side-by-side crop sheet of the same regions from several images. |
| `draw_order.py` | Per-frame summary of a `draw_log.txt`: hash order, render target sizes, copies between passes. Needs `patches/sdk-draw-log.patch` applied to the SDK. |
| `gfx1_matrix_a.py`, `gfx1_matrix_b.py` | The GFX1 frame-time matrix (scale x output size) and AA image set. `gfx1_walk.txt` is their input script. |
| `gfx1_matrix_c.py` | 30 Hz capped run for CPU work per frame (guest thread sleeps, so CPU% x 33.3 ms is real work). Input `gfx1_walk_30hz.txt`. |
| `perf_table.py` | Table of `summary.json` files from `gfx_run.py`. |
| `patches/sdk-draw-log.patch` | Probe-only SDK patch: `--draw_log=<file>` writes one line per draw, copy and swap. Not for merging. |

Pass game options as `--name=value`. The `--name value` form is not parsed for cvars that register late (the GPU plugin and presenter ones).
