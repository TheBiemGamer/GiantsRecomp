# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 2 functional runs share the machine; `--timing` waits until no game runs and then runs alone.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
- `input_latency.sh figure.dump out-dir fps [button ...]`: runs Level 213 at a frame rate with a control socket and calls `input_latency.py`. Its own save folder; a functional run.
- `input_latency.py socket out-dir wait-frame [button ...]`: at gameplay, pauses, injects each pad input (default `cright a`, or axis values such as `rx=0.3`) and steps one guest frame at a time, printing the frame-to-frame pixel difference; the first frame above the idle noise is the response frame.
- `input_trace_patch.py`: patches the SDK sources (uncommitted) so a run with `INPUT1_TRACE=1` prints a line per pad poll, rumble call and frame swap, with time and thread. Undo with the `git checkout` line in the script.
- `run.sh [game options...]`: runs the game headless and muted in a game slot with its own save folder; `GIANTS_BIN` picks another binary (libraries load from its folder), `GIANTS_TIMING=1` makes it a timing run.
- `gameplay.sh <figure.dump> <out-dir>`: Level 213 with the figure on the portal; walks and attacks for 3 minutes (`walk_attack.txt`), frames every 15 harness seconds.
- `perf.sh <figure.dump> <out-dir>`: Level 213 with no frame cap; average and 1% low frame time over 60 s of gameplay (`frametimes.py`). A timing run.
- `frontend.sh <out-dir>`: boots a copy of `rom/` at the title screen with the intro movies on, for 60 harness seconds.
- `socket_check.sh <figure.dump> <out-dir>`: Level 213 with the control socket; checks pause, step, shot, peek, poke, resume and quit (`socket_check.py`).
- `figure_time.sh <figure.dump> <out-dir>`: Level 213; guest frame and seconds until the game first writes the figure (reads it in). A timing run.
- `frametimes.py <socket> <start-frame> <seconds>`: guest frame times through the control socket.
- `imgdiff.py <dir-a> <dir-b> [diff-dir]`: mean pixel difference between frames of the same name in two folders.
- `sheet.py <dir> <out.png>`: contact sheet of the frames in a folder.
- `tsap1_run.sh <log> [game options...]`: runs the game headless and muted in a game slot; `GIANTS_BIN` picks a baseline binary.
- `tsap1_sock.py <socket> <command...>`: sends one command to a running game's `--harness_socket`.
- `tsap1_fe_newgame.sh <out-dir> [game options...]`: front end to a new game on a fresh save (needs `out/fe/rom`), with shots of the title, the difficulty menu and 10 s and 20 s after it.
- `tsap1_pair_frames.py <ref-glob> <other-glob>...`: pairs frames from runs with different timing by structure and prints their mean brightness.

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
| `patches/sdk-draw-log.patch` | Probe-only SDK patch: `--draw_log=<file>` writes one line per draw, copy and swap; `--draw_log_start=<swap>` and `--draw_log_frames=<n>` limit it to a window. Each draw also lists depth state, viewport, non-zero shader constants (`K`) and the pixel shader's textures (`T`); each copy lists its source and destination. Not for merging. |

Pass game options as `--name=value`. The `--name value` form is not parsed for cvars that register late (the GPU plugin and presenter ones).

## GFXP probe tools

| Script | Does |
|---|---|
| `gfxp_run.sh <name> <guest s> [--opt=value...]` | Functional Level 213 run in a game slot, with its own save folder and Spyro on the portal. Writes `out/gfxp/<name>/`. Copies a newer SDK GPU plugin next to the binary first, because the build leaves that copy stale. |
| `gfxp_camera.py <socket>` | The render camera from a running game's `--harness_socket`: view, projection, near, far, field of view. |
| `gfxp_frame.py <draw_log> [swap]` | One frame of an extended draw log as passes: target, depth state, shaders, textures and every copy with its destination. |
| `gfxp_draw.py <draw_log> <ps hash> [n] [p\|v\|pv]` | Every draw of one pixel shader with state, textures and constants. |
| `gfxp_consts.py <consts.txt> <ps hash>` | Non-zero constants of one shader from a `--capture_shader_constants` file. |
