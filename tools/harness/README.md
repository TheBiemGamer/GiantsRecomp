# Harness scripts

Scripts that drive or measure the game through `src/harness/`. Start with these two:

| Command | Answers |
|---|---|
| `check.py` | Is this build good? Boots to the title, loads Level 213 with the walk/attack input and checks boot, title time, level load, input, frame rate, crash or hang, and the title and idle frames against references. One PASS/FAIL table; exits 1 on a failure. About 2 minutes of game time in two functional runs, plus the wait for a slot. |
| `perf.py --label <name> [--scale 2] [--runs 2]` | How fast is it? Frame time avg, p1, p50, p99 over 1300 frames of Level 213 walking, CPU per thread, GPU busy and a GPU- or CPU-bound hint. Writes `out/perf/<name>/perf.json`. A timing run (runs alone). |

```sh
python3 tools/harness/check.py --make-ref out/base/giantsrecompiled   # once per reference binary, into out/harness-ref/
python3 tools/harness/check.py [--bin <binary>] [--extra "--name=value ..."]
python3 tools/harness/perf.py --label s1 --runs 2
python3 tools/harness/perf.py --table out/perf/s1/perf.json out/perf/s2/perf.json
```

- `check.py` runs at 1280x720, `resolution_scale` 1 and 30 Hz on the host clock, whatever the binary's toml says (lockstep is too slow on a shared machine). The idle frames must be within 2.5 of the reference: two runs of one binary differ by 0.4 to 1.8 (waterfall, plants, idle animation), `--anisotropic_override=0` scores 3.1 to 3.5, so a change smaller than that can pass. The title background moves, so only the logo is compared (tolerance 8). On a failure, sheets land in `out/check/<label>/cmp-*`.
- `perf.py` runs on the host clock, uncapped, as a player does; lockstep would cap the frame rate. The default window, guest frames 8500 to 9800 with `gfx1_walk.txt` as input, is Spyro walking in the courtyard with the HUD up (the GFX1 window). `--frames first:last` picks another window (guest frames from boot), `--extra` passes more options. With `--limit 30` the guest thread sleeps between frames, so CPU% x 33.3 ms is its work per frame (the GFX1 method). `--harness_frametimes=<file>` is the game option behind it (host ns per guest frame, written when the harness exits).

## Other scripts

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `common.py`: shared helpers for scripts: game slots (`lock()`, `lock(timing=True)`, the protocol of `gamelock.sh`), a headless muted launch, kill by PID, the control socket client, script clock and player reads, PNG files and pixel differences. `python3 common.py` runs its self-check.
- `capture.py --out <dir> [--bin <binary>] [--frames 2250:7560:450] [--script <file>]`: runs the game once in lockstep and saves those frames of the level timeline (see below) as PNG, with `frames.json` (guest frame, script clock, player position). `--free` runs on the host clock instead; `--boot-timeline` counts from boot (needed for `--front-end`). Each run gets a fresh `out/userdata/<run>`; `--seed-save <dir>` copies a save in.
- `compare.py --out <dir> --before <binary> --after <binary>`: captures the same frames from both, scores each frame and writes `sheet.png` (before | after | difference). `--after-extra "<options>"` compares option sets on one binary; `--dirs <a> <b>` scores two finished captures.
- `level213_walk_attack.txt`: input for Level 213: waits 72 s, then walks in squares and attacks for 3 minutes. The default script of `capture.py`.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 2 functional runs share the machine; `--timing` waits until no game runs and then runs alone.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
- `input_latency.sh figure.dump out-dir fps [button ...]`: runs Level 213 at a frame rate with a control socket and calls `input_latency.py`. Its own save folder; a functional run.
- `input_latency.py socket out-dir wait-frame [button ...]`: at gameplay, pauses, injects each pad input (default `cright a`, or axis values such as `rx=0.3`) and steps one guest frame at a time, printing the frame-to-frame pixel difference; the first frame above the idle noise is the response frame.
- `input_trace_patch.py`: patches the SDK sources (uncommitted) so a run with `INPUT1_TRACE=1` prints a line per pad poll, rumble call and frame swap, with time and thread. Undo with the `git checkout` line in the script.
- `tsap1_run.sh <log> [game options...]`: runs the game headless and muted in a game slot; `GIANTS_BIN` picks a baseline binary.
- `tsap1_sock.py <socket> <command...>`: sends one command to a running game's `--harness_socket`.
- `tsap1_fe_newgame.sh <out-dir> [game options...]`: front end to a new game on a fresh save (needs `out/fe/rom`), with shots of the title, the difficulty menu and 10 s and 20 s after it.
- `tsap1_pair_frames.py <ref-glob> <other-glob>...`: pairs frames from runs with different timing by structure and prints their mean brightness.

## GFX1 probe tools

Scripts that drive the recomp headless and muted under the machine-wide game lock. They work from any folder and write into `out/gfx1/`.

| Script | Does |
|---|---|
| `gfx_shots.py` | Runs paused on the control socket, steps to chosen guest frames, saves the guest output (`*_guest.ppm`) and the final window picture from gamescope (`*_win.png`). |
| `gfx1_matrix_b.py` | The GFX1 AA image set: the same Level 213 frames under each AA option at 1440p, through `gfx_shots.py`. |
| `crop_sheet.py` | Side-by-side crop sheet of the same regions from several images. |
| `draw_order.py` | Per-frame summary of a `draw_log.txt`: hash order, render target sizes, copies between passes. Needs `patches/sdk-draw-log.patch` applied to the SDK. |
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

## Repeatable runs

`--harness_lockstep` makes guest time advance by exactly 1 / `--harness_fps` per guest frame instead of following the host clock. Script, shot and memdump times count whole guest frames: `f1800:shot.ppm` or `a:6f` give frames directly; seconds are rounded to frames. Boot and level loads hang if time stands still, so while no frame arrives for `--harness_lockstep_stall_ms`, threads other than the game's frame thread see host time pass; they then wait until the frame clock catches up. The socket's `status` reports that time as `stall_ticks`.

`capture.py` adds two things on top:

- **Level timeline.** Loads end a varying number of frames after boot (over 150 frames apart in tests), so frames and input are counted from the level start, read from the level's script clock. The script clock then matches to the tick at every saved frame.
- **Pinned RNG.** Every frame until the player spawns gets the same state in the game's script RNG, so random actors (birds, loot) start the level alike.

> [!WARNING]
> Two runs of one binary still differ. With no input, frames differ by a mean pixel difference of about 2 (0-255): the waterfall, wind-blown plants and leaf particles follow a timer that also counts load frames. With movement, the player's position differs in the last float bit two frames after the first input and the paths drift apart; frames then differ by 1 to 30. The cause is the load: actors load in a different order and at different addresses from run to run. Turning anisotropic filtering off scores about 3.4 against 2 for the same binary on idle frames, so compare a change against a same-binary pair, and on the idle script (`--script=`) for graphics changes.

`capture.py --trace <first:last>` logs the player position every frame, to find where two runs part.
