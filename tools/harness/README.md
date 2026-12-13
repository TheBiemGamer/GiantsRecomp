# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `common.py`: shared helpers for scripts: game slots (`lock()`, `lock(timing=True)`, the protocol of `gamelock.sh`), a headless muted launch, kill by PID, the control socket client, script clock and player reads, PNG files and pixel differences. `python3 common.py` runs its self-check.
- `capture.py --out <dir> [--bin <binary>] [--frames 2250:7560:450] [--script <file>]`: runs the game once in lockstep and saves those frames of the level timeline (see below) as PNG, with `frames.json` (guest frame, script clock, player position). `--free` runs on the host clock instead; `--boot-timeline` counts from boot (needed for `--front-end`). Each run gets a fresh `out/userdata/<run>`; `--seed-save <dir>` copies a save in.
- `compare.py --out <dir> --before <binary> --after <binary>`: captures the same frames from both, scores each frame and writes `sheet.png` (before | after | difference). `--after-extra "<options>"` compares option sets on one binary; `--dirs <a> <b>` scores two finished captures.
- `level213_walk_attack.txt`: input for Level 213: waits 72 s, then walks in squares and attacks for 3 minutes. The default script of `capture.py`.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 2 functional runs share the machine; `--timing` waits until no game runs and then runs alone.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
- `levels.py [level or glob ...] --figure fig.dump [--jobs 2]`: boots each level of `rom/level` on its own (a copy-on-write `rom/` with `startLevel` changed), waits until the player walks under the stick, walks, attacks and turns the camera, and writes `out/compat/<run>/results.json` (reached gameplay, crash with log line, hang, frames, FPS, warning bursts) and contact sheets of 4 frames per level. It taps A every few seconds while no player is in yet (after 30 s) or the game is paused (after 40 s), to accept the figure and move dialogue on.
- `input_latency.sh figure.dump out-dir fps [button ...]`: runs Level 213 at a frame rate with a control socket and calls `input_latency.py`. Its own save folder; a functional run.
- `input_latency.py socket out-dir wait-frame [button ...]`: at gameplay, pauses, injects each pad input (default `cright a`, or axis values such as `rx=0.3`) and steps one guest frame at a time, printing the frame-to-frame pixel difference; the first frame above the idle noise is the response frame.
- `input_trace_patch.py`: patches the SDK sources (uncommitted) so a run with `INPUT1_TRACE=1` prints a line per pad poll, rumble call and frame swap, with time and thread. Undo with the `git checkout` line in the script.
- `tsap1_run.sh <log> [game options...]`: runs the game headless and muted in a game slot; `GIANTS_BIN` picks a baseline binary.
- `tsap1_sock.py <socket> <command...>`: sends one command to a running game's `--harness_socket`.
- `tsap1_fe_newgame.sh <out-dir> [game options...]`: front end to a new game on a fresh save (needs `out/fe/rom`), with shots of the title, the difficulty menu and 10 s and 20 s after it.
- `tsap1_pair_frames.py <ref-glob> <other-glob>...`: pairs frames from runs with different timing by structure and prints their mean brightness.
- `fps_probe.py run <exe-dir> <rates> <out.json> [reps] [resolution] [step-scale]`: game clock speed, walk speed and fall time at several `frame_rate_limit` values in one launch; `report` prints the table. A step scale below 1 (`game_step_scale`) stands in for a frame rate the machine cannot reach, in slow motion.
- `fps_check.py run <exe-dir> <rate> <out.json> [key=value ...]`: camera follow, melee lunge, pause menu fade, the First Vista cutscene and frame-time percentiles at one frame rate; `report` prints one line per run.
- `fps_pace_probe.patch`: temporary SDK patch (apply in `thirdparty/rexglue-sdk`, never commit) that logs the frame limiter every 5 s: how late frames reach it, sleep overshoot and frame-interval percentiles.
- `fps_writers.py <exe-dir> <out.json> <button> <ticks> <spec>...`: steps the game one tick at a time around a button tap and lists which recompiled functions write the given guest ranges (player offsets, a struct the player points to, or absolute) on each tick. Symbolise the rips with `nm` on the executable.
- `fps_lunge_velocity.py <exe-dir> <out.json> <rates> [fix=true] [step_scale=1]`: samples the player's movement controller (velocity at +0x58) and position during an X tap at each rate, in one launch.
- `load1_run.py --out <dir> [--front-end] [--cache <dir> --cold-cache] [--press ...] [--shot-every s]`: runs the game once as a timing run and logs guest frames, file reads and thread CPU every 5 ms, with scripted pad presses and small shots.
- `load1_batch.sh <warm cache> <runs> [out]`: repeats `load1_run.py` for the direct Level 213 boot and the front-end path to gameplay, with a cold and a warm shader cache.
- `load1_milestones.py <run>...`: first frame, title screen, gameplay HUD, load spans and frames over 50 ms in the first 60 s of gameplay, with medians per run group.
- `load1_bins.py <run> [bin_s] [from] [to]`: frames, longest frame, reads, MB read and CPU per time bin of one run.
- `load1_sheet.py <run> [every_n]`: contact sheet of a run's shots.
- `load1_run.py --functional`: the same run in a shared game slot, for checks that need no wall-clock numbers.
- `load2_probe.py --out <dir> [--front-end] --events 400:press:y,460:shot --until <frame>`: a functional run in lockstep with presses and shots at guest frames, so a busy machine cannot move them; writes `frames.csv` (script clock, player position).
- `load2_batch.sh <warm cache> <runs> [out]`: LOAD1's direct and front-end timelines with LOAD1's presses and with the fast presses (Y skips the Level 213 intro, A skips FMV01), plus FMV01 A-press runs with and without shots.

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

## Repeatable runs

`--harness_lockstep` makes guest time advance by exactly 1 / `--harness_fps` per guest frame instead of following the host clock. Script, shot and memdump times count whole guest frames: `f1800:shot.ppm` or `a:6f` give frames directly; seconds are rounded to frames. Boot and level loads hang if time stands still, so while no frame arrives for `--harness_lockstep_stall_ms`, threads other than the game's frame thread see host time pass; they then wait until the frame clock catches up. The socket's `status` reports that time as `stall_ticks`.

`capture.py` adds two things on top:

- **Level timeline.** Loads end a varying number of frames after boot (over 150 frames apart in tests), so frames and input are counted from the level start, read from the level's script clock. The script clock then matches to the tick at every saved frame.
- **Pinned RNG.** Every frame until the player spawns gets the same state in the game's script RNG, so random actors (birds, loot) start the level alike.

> [!WARNING]
> Two runs of one binary still differ. With no input, frames differ by a mean pixel difference of about 2 (0-255): the waterfall, wind-blown plants and leaf particles follow a timer that also counts load frames. With movement, the player's position differs in the last float bit two frames after the first input and the paths drift apart; frames then differ by 1 to 30. The cause is the load: actors load in a different order and at different addresses from run to run. Turning anisotropic filtering off scores about 3.4 against 2 for the same binary on idle frames, so compare a change against a same-binary pair, and on the idle script (`--script=`) for graphics changes.

`capture.py --trace <first:last>` logs the player position every frame, to find where two runs part.

## Menu scripts

- `ui1_session.py <seconds> [game args]`: starts one game run and keeps it open; runs one command per line from `out/ui1/cmd.fifo` and writes the reply to `out/ui1/session.out`.
- `ui1_send.sh '<command>'`: sends one command to a running session and prints the reply. Commands: harness socket commands, `sleep <s>`, `exec <file.py>`, `png <name>`, `end`.
- `ui1_to_general.sh`: drives a fresh session from the title screen to the in-game pause menu > Settings > General page.
- `ui1_page.py`: `exec` script: returns the title of the current menu page and the focused item. Needs a build with game_ui or `--ui1_probe=true`.
- `ui1_game.py`: the `Game` class the scripts above use: lock, launch, socket client.
- `ui1_igz.py`: lists objects, script ops and their variable paths in an extracted `.bld` (uses `grtool at`).
- `ui1_mem.py`: reads guest memory dumps saved by the harness: values, strings, references, objects by name.
- `ui2_settings.sh`: on a fresh `ui1_session` run, toggles "Skip intro movies" on the title screen and in the pause menu Settings > General, uses the game's own items and plays a minute; shots in `out/ui2/`. Start the session with `UI_NO_SKIP_INTRO_FLAG=1`.
- `ui2_intro.sh`: boots the title screen with the current `giantsrecomp.toml` and prints `skip_intro` and the logo movies cut, and saves the frame at 8 s.
- `ui2_dump.py`: `exec` script: appends the open menu page, its item infos and their members as a tree to `out/ui2/dump.txt`.
- `ppm2png.py <in.ppm>...`: converts harness frames to PNG next to them.

The `ui1_*` scripts take the machine-wide game lock (or none with `GAME_SLOT_HELD=1`, when started under `gamelock.sh`); `UI_NO_SKIP_INTRO_FLAG=1` leaves out `--skip_intro=false` so `giantsrecomp.toml` decides. They use a reflinked copy of `rom/` in `out/fe/rom` that starts at the title screen.
