# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `common.py`: shared helpers for scripts: game slots (`lock()`, `lock(timing=True)`, the protocol of `gamelock.sh`), a headless muted launch, kill by PID, the control socket client, script clock and player reads, PNG files and pixel differences. `python3 common.py` runs its self-check.
- `capture.py --out <dir> [--bin <binary>] [--frames 2250:7560:450] [--script <file>]`: runs the game once in lockstep and saves those frames of the level timeline (see below) as PNG, with `frames.json` (guest frame, script clock, player position). `--free` runs on the host clock instead; `--boot-timeline` counts from boot (needed for `--front-end`). Each run gets a fresh `out/userdata/<run>`; `--seed-save <dir>` copies a save in.
- `compare.py --out <dir> --before <binary> --after <binary>`: captures the same frames from both, scores each frame and writes `sheet.png` (before | after | difference). `--after-extra "<options>"` compares option sets on one binary; `--dirs <a> <b>` scores two finished captures.
- `level213_walk_attack.txt`: input for Level 213: waits 72 s, then walks in squares and attacks for 3 minutes. The default script of `capture.py`.
- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 3 functional runs share the machine; `--timing` waits until no game runs and then runs alone.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s with the game windowed, resized from w x h to new_w x new_h after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
- `tsap1_run.sh <log> [game options...]`: runs the game headless and muted in a game slot; `GIANTS_BIN` picks a baseline binary.
- `tsap1_sock.py <socket> <command...>`: sends one command to a running game's `--harness_socket`.
- `tsap1_fe_newgame.sh <out-dir> [game options...]`: front end to a new game on a fresh save (needs `out/fe/rom`), with shots of the title, the difficulty menu and 10 s and 20 s after it.
- `tsap1_pair_frames.py <ref-glob> <other-glob>...`: pairs frames from runs with different timing by structure and prints their mean brightness.

## Repeatable runs

`--harness_lockstep` makes guest time advance by exactly 1 / `--harness_fps` per guest frame instead of following the host clock. Script, shot and memdump times count whole guest frames: `f1800:shot.ppm` or `a:6f` give frames directly; seconds are rounded to frames. Boot and level loads hang if time stands still, so while no frame arrives for `--harness_lockstep_stall_ms`, threads other than the game's frame thread see host time pass; they then wait until the frame clock catches up. The socket's `status` reports that time as `stall_ticks`.

`capture.py` adds two things on top:

- **Level timeline.** Loads end a varying number of frames after boot (over 150 frames apart in tests), so frames and input are counted from the level start, read from the level's script clock. The script clock then matches to the tick at every saved frame.
- **Pinned RNG.** Every frame until the player spawns gets the same state in the game's script RNG, so random actors (birds, loot) start the level alike.

> [!WARNING]
> Two runs of one binary still differ. With no input, frames differ by a mean pixel difference of about 2 (0-255): the waterfall, wind-blown plants and leaf particles follow a timer that also counts load frames. With movement, the player's position differs in the last float bit two frames after the first input and the paths drift apart; frames then differ by 1 to 30. The cause is the load: actors load in a different order and at different addresses from run to run. Turning anisotropic filtering off scores about 3.4 against 2 for the same binary on idle frames, so compare a change against a same-binary pair, and on the idle script (`--script=`) for graphics changes.

`capture.py --trace <first:last>` logs the player position every frame, to find where two runs part.
