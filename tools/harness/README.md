# Harness scripts

Scripts that drive or measure the game through `src/harness/`. One line each.

- `frame_diff.py a.ppm b.ppm ...`: mean pixel difference between pairs of `--harness_shots` frames.
- `uw1_shots.sh bin w h prefix times [options]`: runs the game headless at a window size and saves the game frame and the presented window at the given game times.
- `uw1_resize.sh bin prefix w h new_w new_h`: `uw1_shots.sh` at 20, 45 and 60 s, with the window resized after the 45 s frame.
- `uw1_compare.py a.ppm b.ppm ...`: mean pixel difference between frames of different sizes, after scaling both to the smaller size.
