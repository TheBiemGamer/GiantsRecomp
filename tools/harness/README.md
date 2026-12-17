# Harness scripts

Scripts that drive or measure the game through `src/harness/`. Start with these two:

| Command | Answers |
|---|---|
| `check.py` | Is this build good? Boots to the title, loads Level 213 with the walk/attack input and checks boot, title time, level load, input, frame rate, crash or hang, and the title and idle frames against references. One PASS/FAIL table; exits 1 on a failure. About 100 s of game time in one functional slot, plus the wait for it. |
| `perf.py --label <name> [--scale 2] [--runs 2]` | How fast is it? Frame time avg, p1, p50, p99, 1% low (mean of the slowest 1%) over 1300 frames of Level 213 walking, CPU per thread, GPU busy and a GPU- or CPU-bound hint. Writes `out/perf/<name>/perf.json`. A timing run (runs alone). |

```sh
python3 tools/harness/check.py --make-ref out/base/giantsrecompiled   # once per reference binary, into out/harness-ref/
python3 tools/harness/check.py [--bin <binary>] [--extra "--name=value ..."] [--front-end-clock host]
python3 tools/harness/perf.py --label s1 --runs 2
python3 tools/harness/perf.py --table out/perf/s1/perf.json out/perf/s2/perf.json
```

- `check.py`, `capture.py` and `compare.py` place the figure dump `out/figure.src.dump` on the software portal. Copy a figure dump there first, or the level run fails.
- `check.py` runs at 1280x720 and `resolution_scale` 1, whatever the binary's toml says, and holds one slot for both runs. The level run plays at 30 Hz on the host clock: in uncapped lockstep the dialogue after the figure read (which follows host time) covered the idle frames in 2 of 3 runs. The front-end run is in uncapped lockstep (title frame after 9 s instead of 22 s; the logo scores 0.4 to 0.8 against the host-clock reference); `--front-end-clock host` runs it at 30 Hz on the host clock. `--make-ref` always uses the host clock. The idle frames must be within 2.5 of the reference: two runs of one binary differ by 0.4 to 2.0 (waterfall, plants, idle animation), `--anisotropic_override=0` scores 3.1 to 3.5, so a change smaller than that can pass. The title shot is taken 420 guest frames after the title screen first shows (the first shot that is not black, probed every 30 frames), not at a fixed boot frame: the title shows later under load, and 60 frames later with the native renderer on an idle machine. If the title has not shown by guest frame 3000, "title in time" and "title image" fail. The title background moves, so only the logo is compared (tolerance 8). On a failure, sheets land in `out/check/<label>/cmp-*`.
- `perf.py` runs on the host clock, uncapped, as a player does; lockstep would cap the frame rate. The default window, guest frames 8500 to 9800 with `gfx1_walk.txt` as input, is Spyro walking in the courtyard with the HUD up (the GFX1 window). `--frames first:last` picks another window (guest frames from boot), `--extra` passes more options. GPU busy comes from the card the game has open, so a machine with an iGPU reports the GPU the game renders on. With `--limit 30` the guest thread sleeps between frames, so CPU% x 33.3 ms is its work per frame (the GFX1 method). `--harness_frametimes=<file>` is the game option behind it (host ns per guest frame, written when the harness exits).

## Smoke test and crash hunt

`check.py` boots a level with a figure on the portal. These two play the paths players broke the game on: the figure library, Skylander Info, swaps, Create and the menus.

| Command | Covers | Run it |
|---|---|---|
| `smoke.py [--bin <binary>] [--only 3,4]` | Title, new save into Level 213, library pick, Skylander Info pages incl. Hats, one Start after the pick opens the pause menu, swap at 120 FPS, walk speed after it at 120 and 30 FPS (FAIL when 120 is over 10 % slower per game second, or per wall second when the machine held 120 FPS), Create (Earth), every Settings and PC Settings page opened with one A and closed with one B, back to play. About 6 minutes, one functional slot per game. | Before every merge of a gameplay or UI change, next to `check.py`. |
| `crash_hunt.py --minutes 30 [--seed N] [--levels 'Level_*,PvP_*']` | Seeded random pad input (stick, buttons, Start, Back, D-pad in menus; pad 2 joins and works the library, 30 % of inputs in battle levels) on the title screen and story, battle, heroic challenge and arena levels (`--levels`), in sessions of 3 to 6 minutes. In a level, player 1 first picks a figure at the portal prompt; in a battle level player 2 then opens its library. | Nightly, or when the machine is idle. |

```sh
python3 tools/harness/smoke.py                       # PASS/FAIL table; exits 1 on a FAIL
python3 tools/harness/crash_hunt.py --minutes 30     # out/crash_hunt/<time>/summary.md
python3 tools/harness/crash_hunt.py --replay out/crash_hunt/<time>/summary.json:<session>
```

- Every step and session runs under `health.py`: more than 50 access violations (`--av-limit`), no new frame for 25 s (`--stall`) or an exited game fails it. The game is then killed by PID, because a game in an access-violation loop ignores `--harness_exit`. `<step>_fail.log.txt` holds the last 200 log lines and `<step>_fail.png` the screen.
- After a failure, smoke runs the next steps on a new game: Level 213 booted directly, Eruptor picked at the portal prompt. The row says "(recovery game N)". "Start after the pick" always gets such a new game: it needs a game that has had no Start press since its pick.
- Each game gets its own `out/userdata/smoke-*` folder with copies of the figure files (Spyro from `out/figure.src.dump` and a blank Eruptor, or `--figures <dir>`), `--portal_mode software` and an empty portal.
- A crash-hunt session draws from its own seed, the same number of random values per input whatever the game shows. A replay presses the same inputs in the same order, but the game's timing still differs, so it can miss a rare failure. `summary.md` lists each failure with its last 10 inputs and the replay command.
- Other scripts can use the watchdog: `h = health.Health(ctl, log_file, game)`, then `h.poll()`, `h.wait(frames)` or `h.sleep(s)` raise `health.Unhealthy`; `h.dump(dir)` and `h.kill()` clean up. It reads the SDK's collapsed `(repeated N more times)` lines and rotated logs.

`ctest` also runs checks that need no game: `settings_file_test` (how a menu change is written into `giantsrecomp.toml`), `tools/settings_check.py` (each setting in `giantsrecomp.toml.example` and each PC Settings row has a row in `docs/settings.md`, with the code's default and the example file's value) and the self-checks of `health.py`, `common.py`, `levels.py`, `smoke.py`, `crash_hunt.py` and `skylander_sweep.py`.

## Input isolation

Every script here starts the game with `--physical_input=false`: it opens no controller, keyboard or mouse device, so a pad plugged into the machine cannot drive a test run while someone plays. Only `--harness_script`, `--harness_socket` and `--harness_pad2` press buttons. With it, `portal_mode` defaults to `software`, so a harness game leaves a real Portal of Power on the machine alone (a `giantsrecomp.toml` next to the binary still sets it, so delete that file after each build); pass `--portal_mode usb` or `hybrid` to test one. A new launcher must pass the option too; `common.Game` already does.

The game saves a setting changed in its menus to `giantsrecomp.toml` next to the binary, not to the user data, so it would carry over to every later run. `common.Game` puts that file back as it was when it stops the game. Shell launchers and scripts that start the game without `common.Game` do not: delete the file after such a run.

- `no_pads_check.sh [seconds]`: in one game slot, runs the game with physical input on and off and lists every `/dev/input`, `/dev/hidraw` and `/dev/uinput` device it opens (an `LD_PRELOAD` shim, built with gcc). The `false` run must list none. Writes `out/no_pads/`.

## Other scripts

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `common.py`: shared helpers for scripts: game slots (`lock()`, `lock(timing=True)`, the protocol of `gamelock.sh`; none with `GAME_SLOT_HELD=1`), the lock log (`log_lock()`), `timing_waiting()` for long jobs that should leave between steps, a headless muted launch, kill by PID, the control socket client, script clock and player reads, PNG files and pixel differences. `python3 common.py` runs its self-check.
- `capture.py --out <dir> [--bin <binary>] [--frames 2250:7560:450] [--script <file>]`: runs the game once in lockstep and saves those frames of the level timeline (see below) as PNG, with `frames.json` (guest frame, script clock, player position). `--free` runs on the host clock instead; `--boot-timeline` counts from boot (needed for `--front-end`); `--after-lit <limit>` counts from the first frame that is not black instead, and fails when none is lit by guest frame `<limit>`. Each run gets a fresh `out/userdata/<run>`; `--seed-save <dir>` copies a save in. Front-end and `--boot-timeline` runs in lockstep go uncapped (`frame_rate_limit` 1000, `harness_lockstep_stall_ms` 20); level-timeline runs keep the game's defaults, because faster load frames move every frame of the level. `frames.json` and the last stdout line hold the run's timing: slot wait, level start, game seconds.
- `compare.py --out <dir> --before <binary> --after <binary>`: captures the same frames from both, scores each frame and writes `sheet.png` (before | after | difference). `--after-extra "<options>"` compares option sets on one binary; `--dirs <a> <b>` scores two finished captures.
- `level213_walk_attack.txt`: input for Level 213: waits 72 s, then walks in squares and attacks for 3 minutes. The default script of `capture.py`.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Functional runs share the machine's game slots; `--timing` first waits for a moment with no game running without blocking anyone; after `GAMELOCK_PATIENCE` seconds (default 600) it holds the gate, so no new functional run starts until it ran. Timing runs hold the gate shared, so timing runs queued together run back to back after one drain. Each run appends `end time, kind, waited s, held s, exit code, clone, command` to `$XDG_RUNTIME_DIR/giants-recomp.lock.log` (`common.lock()` and `levels.py` too).
- **Game slots per machine.** `gamelock.sh`, `common.lock()` and `levels.py` allow as many functional runs at once as `GIANTS_GAME_SLOTS` says, else the number in `~/.config/giantsrecomp/game-slots`, else 2. Set it on a machine whose games all hold 30 fps at that count (check `slots_probe.py` or `check.py` in each slot). A slot that another process holds on purpose, such as `giants-slot2-block` holding `giants-recomp.lock.slot2`, stays closed whatever the count.
- `lockwatch.py [--every 5] >> file`: samples who holds and waits for each lock, with the clone; `--summary file` prints each clone's waits and holds.
- `lockreplay.py <gamelock.sh> [--scale 0.25] [--levels-yield]`: replays a queue of runs (the 11:40 queue of 2026-12-14) against a `gamelock.sh` with sleeps in a private lock folder, and prints each run's wait.
- `slots_probe.py [--scenarios host:2,host:3,lockstep:1,lockstep:2,lockstep:3]`: in one timing slot, runs 1 to 3 Level 213 games side by side and prints each game's fps, frame-time p99 and frames over 40 ms, and machine CPU busy. Answers whether a third slot fits.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw2_movies.py --size WxH --out <dir> [--bin <binary>]`: window shots of the logo movies, the opening movie and a Skylander movie (pause > Collections > Skylanders > Camo) at one window size, in one functional slot.
- `uw3_portal.py --size WxH --out <dir> [--bin <binary>]`: window shots of the portal screens at one window size: the Story intro up to the portal prompt, the library's element grid and carousel, then gameplay, the pause menu and Settings, in one functional slot.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
- `levels.py [level or glob ...] --figure fig.dump [--jobs 2]`: boots each level of `rom/level` on its own (a copy-on-write `rom/` with `startLevel` changed; an arena challenge also loads its `Arena_Mesh_*` level, as the arena menu does), waits until the player walks under the stick, walks, attacks and turns the camera, and writes `out/compat/<run>/results.json` (reached gameplay, crash with log line, hang, frames, FPS, warning bursts) and contact sheets of 4 frames per level. It taps A every few seconds while no player is in yet (after 30 s) or the game is paused (after 40 s), to accept the figure and move dialogue on. It runs on the host clock (its waits and taps are in seconds) and leaves its slot between levels while a timing run waits.
  Game options go after `--`: `levels.py --figure fig.dump 'PvP_*' -- --log_max_file_size_mb 100`. levels.py stops a level when its log rotates, so raise the limit for a level that logs a lot.
- Game log options: `--log_file <path>`, `--log_level trace|debug|info|warn|error`, `--log_max_file_size_mb <n>` (rotates at 5 MB by default) and `--log_max_files <n>` (20). The first part of a rotated log stays as `<name>-start.log`. A warning or error repeated with the same text is written 10 times, then as one `(repeated N more times)` line per second.
- `input_latency.sh figure.dump out-dir fps [button ...]`: runs Level 213 at a frame rate with a control socket and calls `input_latency.py`. Its own save folder; a functional run.
- `input_latency.py socket out-dir wait-frame [button ...]`: at gameplay, pauses, injects each pad input (default `cright a`, or axis values such as `rx=0.3`) and steps one guest frame at a time, printing the frame-to-frame pixel difference; the first frame above the idle noise is the response frame.
- `input2_probe.py figure.dump out-dir watch|move|rumble [buttons=x,a] [options]`: Level 213 checks through the control socket. `watch` write-watches the game's stick deadzones from boot through 150 s of gameplay; `move` holds stick and button inputs for 30 frames each and prints the player's displacement and direction; `rumble` plays `level213_walk_attack.txt` with debug logging so `game.log` lists each rumble call.
- `input_trace_patch.py`: patches the SDK sources (uncommitted) so a run with `INPUT1_TRACE=1` prints a line per pad poll, rumble call and frame swap, with time and thread. Undo with the `git checkout` line in the script.
- `tsap1_run.sh <log> [game options...]`: runs the game headless and muted in a game slot; `GIANTS_BIN` picks a baseline binary.
- `tsap1_sock.py <socket> <command...>`: sends one command to a running game's `--harness_socket`.
- `tsap1_fe_newgame.sh <out-dir> [game options...]`: front end to a new game on a fresh save (needs `out/fe/rom`), with shots of the title, the difficulty menu and 10 s and 20 s after it.
- `tsap1_pair_frames.py <ref-glob> <other-glob>...`: pairs frames from runs with different timing by structure and prints their mean brightness.
- `fps_probe.py run <exe-dir> <rates> <out.json> [reps] [resolution] [step-scale]`: game clock speed, walk speed and fall time at several `frame_rate_limit` values in one launch; `report` prints the table. A step scale below 1 (`game_step_scale`) stands in for a frame rate the machine cannot reach, in slow motion.
- `fps_check.py run <exe-dir> <rate> <out.json> [key=value ...]`: camera follow, melee lunge, pause menu fade, the First Vista cutscene and frame-time percentiles at one frame rate; `report` prints one line per run. `motion=false` turns off `frame_rate_motion_fix`; `step=<scale>` emulates a higher frame rate in slow motion (`game_step_scale`), with all times in game seconds.
- `fps_swap.py <out.json> <rate>:<Element>/<Figure>,... [reps=3] [-- game options]`: swaps the figure through the pause menu's library at each rate and times, from the A that closes the menus, how long until player 2's join prompt is gone (`prompt_s`) and until the new figure walks 1 m (wall seconds, frames, level-clock seconds), with a trace of the menu page and position. Example: `165:Earth/Crusher,30:Earth/Crusher`. The game exits after 27,000 frames (`--harness_exit 900`), so a run at 165 FPS fits about three rates.
- `fps_press.py <exe-dir> <rate> <out.json> <frames,...> <taps> [key=value ...]`: taps X for each number of frames, again and again, and counts the taps the game takes (the player moves).
- `fps_judder.py <exe-dir> <rate> <out.json> <frames> [key=value ...]`: samples each frame while the player walks and prints how far the camera eye and the player moved per frame, to show camera judder.
- `fps_follow.py <exe-dir> <rate> <out.json> [key=value ...]`: walks 2 s and stops, twice, and prints per 0.1 s how far the player, each camera follow actor (`Generic_FollowActor`) and the eye are from where they settle.
- `fps_lunge_watch.py <exe-dir> <rate> <out.json> [key=value ...]`: write-watches the player's ground-controller velocity during two X taps and prints each writer (host function and guest lr). `dump=<hex addr> <hex len> <path>` also saves guest memory once the player has control.
- `fps_push.py run <exe-dir> <out.json> fig=<dump> [moves=...] [modes=...] [reps=3]`: how far each attack (and a walk and a jump) moves one figure at several frame rates, with `frame_rate_motion_fix` off and on, in one launch; `report` prints each distance against 30 FPS with the fix off.
- `blank_figure.py <toy-id> <out.dump> [variant]`: writes a blank figure dump for any character (toy id = the number of its file in `character/`), for runs that need a figure other than Spyro.
- `fps_pace_probe.patch`: temporary SDK patch (apply in `thirdparty/rexglue-sdk`, never commit) that logs the frame limiter every 5 s: how late frames reach it, sleep overshoot and frame-interval percentiles.
- `fps_writers.py <exe-dir> <out.json> <button> <ticks> <spec>...`: steps the game one tick at a time around a button tap and lists which recompiled functions write the given guest ranges (player offsets, a struct the player points to, or absolute) on each tick. Symbolise the rips with `nm` on the executable.
- `fps_lunge_velocity.py <exe-dir> <out.json> <rates> [fix=true] [step_scale=1]`: samples the player's movement controller (velocity at +0x58) and position during an X tap at each rate, in one launch.
- `fps_ops.py <exe-dir> <out.json> fig=<dump> [rates=30,165] [move=wa] [watch=vel|pos]`: steps one move in lockstep like `fps_trace.py` and lists, per frame, which script op (script and op index, as grtool prints it) and which recompiled function wrote the player's movement velocity or position; `report` prints it.
- `fps_trace.py run <exe-dir> <out.json> fig=<dump> [rates=...] [moves=x,hx,a,fall,cam] [motion=true] [at=here] [extra=...]`: traces a move frame by frame in lockstep at exact 1/rate steps (`game_step_scale`), so frame rates compare without host-clock jitter; `report` prints distance, peak speed and end time against 30 FPS. Besides button taps (`x`) and holds (`hx`): `cam`/`cam1` (walk 2 s or 1 s, then camera settle), `c<button>` (taps at 0, 0.2 and 0.7 s), `w<button>` (tap with the stick held: time until the player walks), `p<button>` (hold 2 s and follow the actors it spawns), `brk` (lunge into a barrel, gourd or pot and follow what drops), `npc` (speed of the actors within 40 m), `clk` (cutscene clock against the summed steps) and `hud` (a shot about every 1/30 s of game time, for the challenge timer). `at=here` starts each move where the player stands, for other levels (`extra=--game_data_root=<levels.py rom copy>`). `hz=<rate>` runs the lockstep clock at that rate (step scale `hz/rate`). Distances start at the position before the first step, which can already move the player. There is no jump in this game: B is a locked third attack.
- `skylander_sweep.py run [--figures 16,112] [--rates 30,165,30] [--moves ...] [--mode step|real] [--extra "..."]`: every Skylander (a blank figure per character id) plays the same moves in Level 213 at each rate, through `fps_trace.py` in lockstep, one launch per Skylander in a functional slot (`--jobs`, default one less than the slot count, so other runs get a slot). Writes `out/sweep1/raw/`, `sweep.csv` (distance, end time and the spawn time, count, range and life of spawned actors per move and rate, against the first rate) and `sweep.md` (the measures over `--threshold` %, default 2, largest first). A rate listed twice gives the noise of a repeat in the same boot. A Skylander with a complete raw file is skipped, so a run that stopped resumes. A rate whose last warm-up walk (`--warmup`, default 2) does not move is left out and listed under Errors. `--mode real` boots once per rate with the lockstep clock at that rate instead of `game_step_scale`, for builds that run the logic at a fixed rate. `report` rebuilds the tables from `raw/`; `test` runs its self-check. About 9 minutes per Skylander.
- `fps_hover.py <exe-dir> <out.json> <rate> [height=3] [frames=8] [motion=true]`: puts the player in the air at an exact frame rate and lists each write to its controller velocity per frame (host rip, guest lr).
- `fps_drop.py <exe-dir> <rate> <out.json> [height=1] [drops=5] [key=value ...]`: drops the player from `height` m with the stick held, as after a figure swap, and records when it first moves and when it lands.
- `fps_walk_after_load.py <exe-dir> <rate> <out.json> [walks=6] [key=value ...]`: walk speed from the moment the player exists, then again after one X tap.
- `load1_run.py --out <dir> [--front-end] [--cache <dir> --cold-cache] [--press ...] [--shot-every s] [--bin <saved build>/giantsrecompiled]`: runs the game once as a timing run and logs guest frames, file reads and thread CPU every 5 ms, with scripted pad presses and small shots. `--bin` runs a build copied elsewhere (with its `.so` files and `giantsrecomp.toml`), to time two commits from one clone.
- `load1_batch.sh <warm cache> <runs> [out]`: repeats `load1_run.py` for the direct Level 213 boot and the front-end path to gameplay, with a cold and a warm shader cache.
- `load1_milestones.py <run>...`: first frame, title screen, gameplay HUD, load spans and frames over 50 ms in the first 60 s of gameplay, with medians per run group.
- `load1_bins.py <run> [bin_s] [from] [to]`: frames, longest frame, reads, MB read and CPU per time bin of one run.
- `load1_sheet.py <run> [every_n]`: contact sheet of a run's shots.
- `load1_run.py --functional`: the same run in a shared game slot, for checks that need no wall-clock numbers.
- `load2_probe.py --out <dir> [--front-end] --events 400:press:y,460:shot --until <frame>`: a functional run in lockstep with presses and shots at guest frames, so a busy machine cannot move them; writes `frames.csv` (script clock, player position).
- `load2_batch.sh <warm cache> <runs> [out]`: LOAD1's direct and front-end timelines with LOAD1's presses and with the fast presses (Y skips the Level 213 intro, A skips FMV01), plus FMV01 A-press runs with and without shots.
- `load3_watch.py --out <dir> --addr <hex> [--front-end] [--from f] [--to f]`: finds the writer of a guest address with the socket write watch. The socket `hits` command reports, per write, the host instruction, the guest frame and the writer's guest LR and stack pointer.
- `load5_run.py --out <dir> [--level <name>] [--front-end] [--flow new_game|story|chapter|swap] [--figures <dir>] [--perf] [--timing]`: one run that logs, every 5 ms, the guest frame, the player count and actor, the open `level/` and `character/` files, read bytes and calls, and CPU per thread, while a flow drives the menus (`chapter`: Game Paused > Chapter Select > Go; `swap`: the Skylanders page picks the first Tech figure from `--figures`; `new_game`: title > Story > slot 1). `--level` boots that level from a copy-on-write `rom/` (`out/load5/rom-<level>`); `--perf` adds `perf record -g`. `--burst <s>` saves back-to-back 320 px shots, named `<time>_<guest frame>.ppm`, for that many seconds after Go, a level file opening and a level's script clock starting.
- `load5_report.py <run>...`: load spans of `load5_run.py` runs: from Go, a pick or a level file opening to the level's script clock starting or a player appearing (a figure: its character file read), with MB and read calls, cores busy, idle time and guest frames; medians per run group.
- `load5_batch.sh <reps> [out] [binary]`: LOAD5 timing batch: four direct level loads, a Chapter Select reload and a new game, with `native_decompress` off and on, interleaved; rep 0 warms the shader cache.
- `patches/sdk-load5-readlog.patch`: probe-only SDK patch: with `LOAD5_READLOG=<file>` every guest file read is logged (time, thread, path, offset, size, µs). Not for merging.
- `load3_watch.py --out <dir> --addr <hex> [--front-end] [--from f] [--to f]`: finds the writer of a guest address with the socket write watch. The socket `hits` command reports, per write, the host instruction, the guest frame, the writer's guest LR and stack pointer, and `callers`: code addresses found on the host stack (executable offsets for `nm`), which name the guest callers when LR is 0.
- `input3_shots.sh`: on a live `ui1_session.py` with a story save, shots of the title screen, Settings > Controls, the save slot page, the intro and the pause menu, for checking the button icons (`--button_prompts`). `INPUT3_CYCLE=1` also steps the "Button icons" row through its values.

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


## GFX2 3D resolution tools

| Script | Does |
|---|---|
| `gfx2_matrix.sh WxH out [configs] [frames]` | Captures the same idle Level 213 frames (lockstep, level timeline 4500 and 4650) under A console 1x, B console 2x, C native 1x and D native 2x (`scene_resolution`, `resolution_scale`). Two functional runs at a time are fine. |
| `gfx2_sheet.py out WxH [--frame f004500] [--zoom 2]` | Crop sheet of a `gfx2_matrix.sh` run: each frame scaled to the window as the presenter does, four regions side by side. |
| `gfx2_walk.txt` | `gfx1_walk.txt` with a 330 s wait and the walk three times, for `perf.py --frames 11000:12300` on builds where the figure is read late. |

`capture.py --size WxH` and `levels.py --size WxH` set the window size (default 1280x720); `capture.py` also passes `--resolution`.

## GFXP probe tools

| Script | Does |
|---|---|
| `gfxp_run.sh <name> <guest s> [--opt=value...]` | Functional Level 213 run in a game slot, with its own save folder and Spyro on the portal. Writes `out/gfxp/<name>/`. Copies a newer SDK GPU plugin next to the binary first, because the build leaves that copy stale. |
| `gfxp_camera.py <socket>` | The render camera from a running game's `--harness_socket`: view, projection, near, far, field of view. |
| `gfxp_frame.py <draw_log> [swap]` | One frame of an extended draw log as passes: target, depth state, shaders, textures and every copy with its destination. |
| `gfxp_draw.py <draw_log> <ps hash> [n] [p\|v\|pv]` | Every draw of one pixel shader with state, textures and constants. |
| `gfxp_consts.py <consts.txt> <ps hash>` | Non-zero constants of one shader from a `--capture_shader_constants` file. |
| `gfx3_sheet.py <out.png> <capture dir>...` | One column per `capture.py` run of the same frames, for example colour grading presets side by side. |
| `gfx5_ao_check.sh [out-dir]` | Four idle Level 213 captures: two with the game's depth-of-field shader, one with the ambient occlusion override at strength 0 and one with it on. Score them with `static_diff.py`. |
| `gfx5_menu.sh` | On a live `ui1_session.py`: shots of Settings > Graphics pages 1 and 3, then Ambient occlusion set to Yes, in `out/gfx5/menu/`. |
| `gfx5_checks.sh [out-dir]` | The Graphics settings pages, the pause-menu background with and without the colour grade, and idle and walking Level 213 captures with each effect on. Runs the games one at a time under idle CPU priority. |
| `static_diff.py <ref run> <run>...` | Mean pixel difference between `capture.py` runs, on all pixels and on the pixels that stay still in the reference run. A shader override that compiles at level start moves the timer-driven animation (waterfall, plants, leaves), so compare overrides on the still pixels. |
| `gpu_busy.py <card> <command...>` | Mean busy percent of one GPU (`card1`, ...) while a command runs, for machines where `perf.py`'s `card0` is not the game's GPU. |

## Repeatable runs

`--harness_lockstep` makes guest time advance by exactly 1 / `--harness_fps` per guest frame instead of following the host clock. Script, shot and memdump times count whole guest frames: `f1800:shot.ppm` or `a:6f` give frames directly; seconds are rounded to frames. Boot and level loads hang if time stands still, so while no frame arrives for `--harness_lockstep_stall_ms`, threads other than the game's frame thread see host time pass; they then wait until the frame clock catches up. The socket's `status` reports that time as `stall_ticks`. With `logic_30hz_interp` on, the game logic follows guest time too, so a lockstep run steps it at the same frames every time; `status` reports the logic steps so far as `logic_ticks` and their total time in seconds as `logic_s`.

`capture.py` adds two things on top:

- **Level timeline.** Loads end a varying number of frames after boot (over 150 frames apart in tests), so frames and input are counted from the level start, read from the level's script clock. The script clock then matches to the tick at every saved frame.
- **Pinned RNG.** Every frame until the player spawns gets the same state in the game's script RNG, so random actors (birds, loot) start the level alike.

> [!WARNING]
> Two runs of one binary still differ. With no input, frames differ by a mean pixel difference of about 2 (0-255): the waterfall, wind-blown plants and leaf particles follow a timer that also counts load frames. With movement, the player's position differs in the last float bit two frames after the first input and the paths drift apart; frames then differ by 1 to 30. The cause is the load: actors load in a different order and at different addresses from run to run. Turning anisotropic filtering off scores about 3.4 against 2 for the same binary on idle frames, so compare a change against a same-binary pair, and on the idle script (`--script=`) for graphics changes.

`capture.py --trace <first:last>` logs the player position every frame, to find where two runs part.

## Driving a running game (gamectl)

`gamectl.py` starts a game in a slot and keeps it running, so each step is one short command (or MCP tool call) instead of a hand-written script. The run quits by itself after `--exit` seconds (default 600).

```sh
G="python3 tools/harness/gamectl.py --run my-run"
$G start [--level] [--seed-save [dir]] [--figure dump] [--exit s] [-- game options]
$G menu title                  # boot to the title screen's main menu
$G menu general                # Settings > General (from the title main menu or the pause menu)
$G menu items                  # key and text of each item on the open page
$G shot out/my.png --width 640
$G stop
```

| Command | Does |
|---|---|
| `start` | Takes a functional slot in a background process and boots the title screen (`--level`: the level in `rom/alchemy.xml`). Fresh `out/userdata/<run>`; `--seed-save` copies the story save from `~/.local/share/giantsrecomp` in. `out/figure.src.dump` goes on the portal unless `--figure ''`. Files in `out/gamectl/<run>/`, the game log in `game.log`. |
| `stop` | Quits the game and frees the slot. |
| `status`, `pause`, `resume`, `step n`, `input spec [frames]`, `input2 spec [frames]` (the second pad, with `--harness_pad2`; a count such as `4r` counts the game's pad reads instead of frames), `peek`, `poke`, `watch`, `hits`, `unwatch`, `set cvar value` | The `--harness_socket` commands as they are. |
| `run-to frame`, `shot [path]`, `read addr [type] [count]`, `write addr type values...`, `state` | Pause at a frame, PNG of the last frame, typed big-endian reads and writes, script clock and player position. |
| `menu state` | Open page, focused item and its text. Empty while no menu is open. |
| `menu items` | Items of the open page. Our native toggles share the key of the item they are cloned from; tell them apart by text. |
| `menu title`, `story [slot]`, `pause`, `settings`, `general`, `graphics` | Title main menu; into gameplay on a save slot (seed a save, or a new game starts); the pause menu; Settings; Settings > General; Settings > Graphics (returns `present: false` while the Settings page has no Graphics tile). |
| `menu press a\|b\|left\|right\|up\|down\|start`, `menu focus text button` | One press, then 45 guest frames; press until the focused item's key or text contains the text. |

- `gamectl.py mcp` serves the same commands as MCP tools on stdin/stdout; each tool takes an optional `run`. Add it to an agent with `claude mcp add gamectl -- python3 <clone>/tools/harness/gamectl.py mcp`.
- `menu.py` holds the menu helpers as a `Menu(ctl, log)` class for scripts that use `common.Ctl` directly, and `seed_save(user_data_dir)`.
- `gamectl_demo.py [cli|mcp|pause]`: start, title, Settings > General, items, shot, stop; `pause` goes through the story save and the pause menu. Prints PASS or FAIL.
- Menu reads need a build with game_ui: the page address comes from its `game_ui: menu control data` log line.

## Menu scripts

- `ui1_session.py <seconds> [game args]`: starts one game run and keeps it open; runs one command per line from `out/ui1/cmd.fifo` and writes the reply to `out/ui1/session.out`.
- `ui1_send.sh '<command>'`: sends one command to a running session and prints the reply. Commands: harness socket commands, `sleep <s>`, `exec <file.py>`, `png <name>`, `end`.
- `ui1_to_general.sh`: drives a fresh session from the title screen to the in-game pause menu > Settings > General page.
- `ui1_page.py`: `exec` script: returns the current menu page and the focused item (key and shown text). Needs a build with game_ui or `--ui1_probe=true`.
- `ui1_game.py`: the `Game` class the scripts above use: lock, launch, socket client; `GIANTS_BIN` picks another binary.
- `ui1_igz.py`: lists objects, script ops and their variable paths in an extracted `.bld` (uses `grtool at`).
- `ui1_mem.py`: reads guest memory dumps saved by the harness: values, strings, references, objects by name.
- `ui3_check.sh`: on a fresh `ui1_session` run, opens the Settings tiles on the title screen, changes one item of each kind, turns Show performance on and opens the game's own General page; shots in `out/ui3/`. Start the session with `UI_NO_SKIP_INTRO_FLAG=1`.
- `ui3_pause.sh`: on a fresh `ui1_session` run (story save in slot 1), opens the Settings tiles in the pause menu, turns the glow off and to full in play, uses the game's own General items and plays a minute.
- `ui3_restart.sh`: on a fresh `ui1_session` run, shows the title screen's Settings pages, to check that a restart shows the saved values.
- `ui7_pages.sh`: on a fresh `ui1_session` run with the shipped `giantsrecomp.toml`, opens the four Settings tiles (General, Audio, Controls, Graphics) and every page of each, changes one row per page, checks the page flips (down past the last row, up past the first) and that each **B** goes up one level (`CHECK PASS` / `CHECK FAIL` lines), opens the game's controller picture from Controls, and re-opens Audio to show a volume change was kept; shots in `out/ui7/` (`UI3_OUT`).
- `ui7_pause.sh`: on a fresh `ui1_session` run started with `UI_LEVEL=1` (boots `rom/` into Level 213 instead of the front end), counts the button presses from the pause menu to change Rumble in Settings > Controls and back to play (`PRESSES IN` / `PRESSES OUT`), and shows the four tiles and the first page of General, Audio and Graphics in the pause menu; shots in `out/ui7/pause/`.
- `ui5_labels.sh`: on a fresh `ui1_session` run with the shipped `giantsrecomp.toml`, shows every Settings tile page with its first and last row in focus and the longest values, to check that no label or value is squeezed; shots in `out/ui5/` (`UI3_OUT`).
- `ui3_lib.sh`: shell steps the `ui3_*` checks share (state, press, shot, open a page, focus an item, open a Settings tile with `group`, reach the title or pause Settings page).
- `ui3_dump.py`: `exec` script: appends the open page's item defs, grid rows and item infos to `out/ui3/dump.txt`.
- `ui4_check.sh`: on a fresh `ui1_session` run with the shipped `giantsrecomp.toml`, shows the Settings tiles and the Graphics page, sets the frame rate limit to Off and changes the new movie and startup rows; shots in `out/ui3/` (`UI3_OUT`). `ui4_restart.sh` on the next run shows the values come back and the frame rate readout.
- `ui2_intro.sh`: boots the title screen with the current `giantsrecomp.toml` and prints `skip_intro` and the logo movies cut, and saves the frame at 8 s.
- `ui2_dump.py`: `exec` script: appends the open menu page, its item infos and their members as a tree to `out/ui2/dump.txt`.
- `perfhud_run.py <name> <seconds> [--from s] [--every s] [--shots s,...] [--timing] [game options]`: Level 213 run that reads the perf readout text from guest memory and the harness frame count every few seconds and compares their FPS; writes `out/perfhud/<name>/result.json` and shots. Readout on with `--perf_overlay=true`.
- `live1_check.sh`: on a fresh `ui1_session` run in Level 213 (`UI_LEVEL=1`, a figure on the portal, windowed), changes each live row of Settings > Graphics and Audio in the pause menu and plays on, then sets each live cvar 10 times over the socket; prints frame rate, RSS, VRAM and the window size after each step (`live1_stats.py`, an `exec` script). `LIVE1_PART=video` or `audio` runs one half, to fit one game slot. Shots in `out/live1/`.
- `portal_switch_check.py <figure.dump> <out-dir>`: in Level 213 play, switches `portal_mode` software → hybrid → software over the socket and checks after each switch that the Skylander still walks. Shots and `game.log` go in `<out-dir>`.
- `perfhud_menu.sh`: on a fresh `ui1_session` run with `--perf_overlay=true`, turns "Show performance" off and on in the title screen's Settings > Graphics; shots in `out/perfhud/menu/`.
- `ppm2png.py <in.ppm>...`: converts harness frames to PNG next to them.

The `ui1_*` scripts take the machine-wide game lock (or none with `GAME_SLOT_HELD=1`, when started under `gamelock.sh`); `UI_NO_SKIP_INTRO_FLAG=1` leaves out `--skip_intro=false` so `giantsrecomp.toml` decides. They use a reflinked copy of `rom/` in `out/fe/rom` that starts at the title screen; `UI_LEVEL=1` boots `rom/` itself (Level 213).
- `figure_nick.py <file.dump>...`: prints each figure file's nickname and the sequence bytes of its two save areas.
- `hats_probe.py` (a `picker_game.py` script): a figure joins (`HATS_FIG=library` picks Fire > Eruptor in the figure library, `portal` joins the figure from `--portal_figure`), plays, then Back > Skylander Info opens each item in `HATS_ITEMS` (default `HATS`) and backs out; `HATS_FLOW=equip` also browses and equips a hat and plays 30 s with it. `HATS_WATCH=<hex>` write-watches that address and lists the heap words that point at it. Counts access violations. A game stuck in an access-violation loop outlives the run: stop it by PID afterwards.
- `picker_game.py <run> <script.py> [game options]`: boots Level 213 directly with a control socket and its own save folder (figures from `PICKER_FIGURES` copied into its `figures` folder), then runs a script: `picker_flow.py` drives the pause-menu Skylander picker from the portal prompt (`PICKER_FLOW=full` picks, plays and swaps; `back` opens the picker and backs out; `absent` checks the item is missing, for `--portal_mode usb`; `hitch` picks, then opens and closes the pause menu 5 times and reports the worst frame after each Start, run it with `gamelock.sh --timing`; `level` picks, reloads the level through Chapter Select with the keys in `PICKER_LEVEL_KEYS` (`a,left,a` = chapter 1, Go), then picks and swaps there; `PICKER_SAVE=<dir>` copies a save folder in), `picker_pause_dump.py` dumps the "Game Paused" page def at the prompt, `picker_probe.py` dumps the portal prompt page and the page defs, `picker_fig.py` drives the figure library with two players (pick at the prompt, player 2 joins on the second pad with `--harness_pad2`, picks, then swap and remove player 2's figure; `PICKER_FLOW=back` only opens and backs out), `picker_look.py` and `picker_create.py` hold helpers for the scripts below and do nothing on their own, `picker_fresh.py` plays a fresh install with an empty figures folder (the prompt opens the grid by itself for player 1 and B shows the prompt; the pause menu has one **Skylanders** item, focused; an element without figures shows its create carousel and A on a character makes the figure and resumes play; the centre card names player 1's figure; the Fire carousel lists Hot Dog and **+ New Skylander**, which shows the create carousel; B steps back one page; START on a carousel or the grid resumes play; Y on Tree Rex opens its figure page, Delete asks with No focused, Yes moves the file to `Backups/Deleted` and the Life carousel restores it; RB and LB choose the player; player 2 creates Spyro and joins with pad 2; player 2's card > Remove takes the figure off the portal and resumes play and the prompt stays a prompt; pad 2's START opens the grid for player 2 and picks Hot Dog; player 1's card > Player 2: Swap chooses player 2; each step prints `CHECK PASS` or `CHECK FAIL`; set `PICKER_EXIT=900`), `picker_rename.py` renames on a fresh install (player 1's centre card > Rename opens the game's nickname keyboard, the old name is deleted, `spark` typed, and Done saves it to the file and returns to play; Y on the figure in its carousel > Rename saves `ember`; player 2's card > Rename saves `zap`; each nickname is read from the file; set `PICKER_EXIT=800`; last, START on the keyboard shows a pause menu without Skylanders, and B on the keyboard (Yes to its question) returns to play), `picker_auto.py` waits for the portal prompt to open the element grid by itself, picks the focused figure, closes with B and plays (with `--portal_open_figures=false` it reports that the grid did not open), `picker_walk.py` swaps figures through the Collection library (elements in `PICKER_WALK`, stick deflection in `PICKER_STICK`) and prints the walk speed after each swap and after an attack, `picker_battle.py` picks at a battle level's player 1 prompt (`PICKER_ROM` = a rom copy of a `PvP_Level_*` level from `levels.py`'s `rom_farm`), the headers name the player, then player 2's prompt opens the grid for player 2, pad 2 moves the focus, opens Earth and picks, the copyright text is hidden while the grid is open, and A on pad 2 starts the battle; each step prints `CHECK PASS` or `CHECK FAIL`. Run under `gamelock.sh` with `GAME_SLOT_HELD=1`.
- `save1_fe.sh <out-dir> <seconds> [game options]`: fresh save folder, front end (or Level 213 with `SAVE1_ROM=rom`) with Spyro on the portal, A every 5 s, shots every 20 s; logs every file event in the save folder to `events.log`. `SAVE1_SEED=<dir>` copies a save folder in first; `SAVE1_KILL="DELETE Save_Slot_1.xsg"` kills the game at that event, to test a crash mid-save. Takes its own game slot.
- `save1_watch.py <dir> <log> [<event> <path part>]`: the inotify logger behind `save1_fe.sh`, with ms timestamps; optionally SIGKILLs the game at the first matching event.
- `coll1_collection.py <run> <out dir>`: on a running `gamectl.py --run <run> start --seed-save` game, walks pause > Collections > Skylanders > two element pages, dumps each page (layout, items, image sprite, action) to `report.json`, saves shots, then checks whether the streamed portrait sprites are freed after the screens close.
- `interp2_shots.py <out> <start_frame> <modes> [frames] [input] [fps]`: for each mode in `<modes>` (`0` `logic_30hz_interp` off, `1` on without blending, `3` on), boots Level 213 in lockstep at `fps` (default 60), walks with `input` (`left` or `none`) and saves 24 shots and `rows.json` with the drawn player position, view and moving actors per frame (from `--logic_interp_log`; mode 0 writes no rows). Env: `INTERP_NEAR`, `INTERP_WAIT`, `INTERP_LEAD`, `INTERP_TELE`, `INTERP_FIG`, `INTERP_EXTRA` (see the script head).
- `interp2_actor.py <name-prefix|player> <rows.json>...`: per-frame step and jitter of an actor (or the player) against the camera, from `interp2_shots.py` rows.
- `interp2_pose.py <run-dir>...`: pixel change around a standing player 1 and 2 frames apart; a pose that flips every frame shows a larger 1-frame change.
- `interp2_strip.py <out.png> <first> <count> <run-dir>...`: one strip of crops around the player per run (mode 0 runs: crops at the screen centre).
- `interp2_spawn.py <out> <mode> [from_frame]`: shots of the frames around the player's spawn, to check that the first frame does not blend from the origin.
- `interp2_watch.py <out> <frame> <hex-addr:len>[,...] [steps]`: write watch on guest ranges while the player walks.
- `interp3_state.py <out> <variants> [start_frame] [fps]`: boots Level 213 with `logic_30hz_interp` on and blending off, then at `start_frame` fixes the RNG, switches to a variant (`base` no blend, `on` as shipped; `_2` and similar suffixes repeat one) and plays a fixed input. Writes Spyro's path (`track.json`), actor lists and memory dumps at two checkpoints. `INTERP3_NODUMP=1` skips the dumps.
- `interp5_clock.py <out> <case>[,...]`: game speed with `logic_30hz_interp` on the host clock: frames, logic steps and logic seconds per wall second at a frame rate limit, or with the limit swinging between 50 and 144 (`swing`).
- `interp7_pose.py <mode-dir>... [--last N]`: how evenly the player's skeleton pose changes per drawn frame in an `interp2_shots.py` run (from the `INTERP_POSE` lines of `--logic_interp_log`, logged in every mode): mean bone move, spread, frame-to-frame jitter and the share of frames without a pose change.
- `interp7_video.py <out-dir> [fps] [start-frame]`: lockstep side-by-side capture of one scripted walk, turn and attack in three modes (native, 30 Hz without blending, 30 Hz with pose blending), encoded at real and quarter speed with a 12-frame sheet; prints the per-frame player-position difference between the columns.
- `interp3_diff.py <run-a> <run-b> [top]`: actor and memory differences between two `interp3_state.py` runs at each checkpoint.
