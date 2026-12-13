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
- `tsap1_run.sh <log> [game options...]`: runs the game headless and muted in a game slot; `GIANTS_BIN` picks a baseline binary.
- `tsap1_sock.py <socket> <command...>`: sends one command to a running game's `--harness_socket`.
- `tsap1_fe_newgame.sh <out-dir> [game options...]`: front end to a new game on a fresh save (needs `out/fe/rom`), with shots of the title, the difficulty menu and 10 s and 20 s after it.
- `tsap1_pair_frames.py <ref-glob> <other-glob>...`: pairs frames from runs with different timing by structure and prints their mean brightness.
