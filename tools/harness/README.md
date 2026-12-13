# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.

- `gamelock.sh [--timing] <command>`: runs a command while it holds a game slot. Up to 3 functional runs share the machine; `--timing` waits until no game runs and then runs alone.

- `load1_run.py --out <dir> [--front-end] [--cache <dir> --cold-cache] [--press ...] [--shot-every s]`: runs the game once as a timing run and logs guest frames, file reads and thread CPU every 5 ms, with scripted pad presses and small shots.

- `load1_batch.sh <warm cache> <runs> [out]`: repeats `load1_run.py` for the direct Level 213 boot and the front-end path to gameplay, with a cold and a warm shader cache.

- `load1_milestones.py <run>...`: first frame, title screen, gameplay HUD, load spans and frames over 50 ms in the first 60 s of gameplay, with medians per run group.

- `load1_bins.py <run> [bin_s] [from] [to]`: frames, longest frame, reads, MB read and CPU per time bin of one run.

- `load1_sheet.py <run> [every_n]`: contact sheet of a run's shots.
