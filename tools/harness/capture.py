#!/usr/bin/env python3
"""Runs the game once with an input script and saves the given frames.

Writes <out>/f<frame>.png, <out>/frames.json (per frame: guest frame, script clock, player
position) and <out>/log.txt. Holds a functional game slot (common.lock) for the run.

By default the run is in lockstep and on the level timeline: frame numbers and script times count
level script time (the script clock times --fps), starting when the level's scripts start. Level
loads end a few frames earlier or later from run to run; the level timeline takes that out, so two
runs of one binary give the same frames. Input goes through the control socket.

--boot-timeline counts frames from boot instead (needed for the front end, which has no player).
--free runs on the host clock, as a player does, with the input script inside the game.
--after-lit counts frames from the first lit frame instead, so a title that fades in late under
load still gets its shots at the same point of its animation.
"""
import argparse
import json
import os
import re
import shutil
import signal
import sys
import time

import common

DEFAULT_SCRIPT = os.path.join(os.path.dirname(__file__), "level213_walk_attack.txt")
DEFAULT_FIGURE = os.path.join(common.ROOT, "out/figure.src.dump")
# Boot-timeline lockstep runs go uncapped (the game also raises its guest vblank to this rate) with
# a short stall: the front end waits on threads that only move while guest time flows, and ran at
# 12 fps with the 250 ms default, 70 fps with 20 ms. Level-timeline runs keep both: their clock
# runs during the load, so more load frames move every frame, and the figure-read dialogue follows
# host time, so it showed on the idle frames in 2 of 3 uncapped runs (HARN4).
LOCKSTEP_LIMIT = 1000
LOCKSTEP_STALL_MS = 20
# The title fades in from black (mean 0 to 1) to a mean of about 170 within 30 frames.
LIT_MEAN = 16
LIT_STEP = 30


def parse_args(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--out", required=True, help="Run folder, emptied first.")
    p.add_argument("--bin", default=common.BIN, help="Game binary (default: this clone's release build).")
    p.add_argument("--frames", default="2250:7560:450",
                   help="Guest frames to save: a list (900,1800) or first:last:step. "
                        "Default: every 15 s of Level 213 gameplay, 75 s to 252 s.")
    p.add_argument("--script", default=DEFAULT_SCRIPT,
                   help="File with a --harness_script value; empty for no input.")
    p.add_argument("--figure", default=DEFAULT_FIGURE,
                   help="Figure dump for the portal; the run gets its own copy. Empty for none.")
    p.add_argument("--seed-save", default=None,
                   help="User data folder copied into the run's fresh out/userdata/<run> first.")
    p.add_argument("--fps", type=float, default=30, help="Guest frames per script second.")
    p.add_argument("--free", action="store_true",
                   help="No lockstep: guest time follows the host clock. Each saved frame then "
                        "pauses the game for about a second, which later frames see.")
    p.add_argument("--front-end", action="store_true",
                   help="Boot the title screen instead of Level 213 (implies --boot-timeline).")
    p.add_argument("--boot-timeline", action="store_true",
                   help="Count frames and script times from boot, not from the level start.")
    p.add_argument("--after-lit", type=int, metavar="LIMIT",
                   help="Boot timeline only: count frames from the first lit frame (mean brightness "
                        f"over {LIT_MEAN}, probed every {LIT_STEP} guest frames) instead of from boot. "
                        "Fails if no frame is lit by guest frame LIMIT.")
    p.add_argument("--trace", default="",
                   help="first:last timeline frames at which to log the player position every "
                        "frame, into trace.json; finds the first frame where two runs part.")
    p.add_argument("--free-rng", action="store_true",
                   help="Leave the game's RNG alone during boot and the level load.")
    p.add_argument("--no-state", action="store_true", help="Skip the script clock and player reads.")
    p.add_argument("--extra", default="", help="Extra game options, space separated.")
    p.add_argument("--size", default="1280x720", help="Window size, WxH.")
    return p.parse_args(argv)


def frame_list(spec):
    if spec.count(":") == 2:
        a, b, s = map(int, spec.split(":"))
        return list(range(a, b + 1, s))
    return sorted(int(f) for f in spec.split(","))


def parse_script(text, fps):
    """[(buttons, frames)] from a --harness_script value: seconds, or frames with an f suffix."""
    steps = []
    for item in filter(None, text.split(",")):
        pad, t = item.rsplit(":", 1)
        steps.append((pad, int(t.strip("f")) if "f" in t else round(float(t) * fps)))
    return steps


def level_start(ctl, fps, pin_rng=True):
    """Guest frame at which the level clock read 0: found once the player exists and the clock
    runs one tick per frame.

    With pin_rng, every frame until the player exists gets the same RNG state, so the level starts
    from it however many frames the load took."""
    while common.player_position(ctl) is None:
        if pin_rng:
            common.set_rng(ctl)
        ctl.run_to(ctl.cmd("status")["frame"] + (1 if pin_rng else 30))
    prev = None
    while True:
        st = common.game_state(ctl)
        if st["player"] is not None and st["script_clock"] is not None:
            frame = ctl.cmd("status")["frame"]
            if prev and abs((st["script_clock"] - prev[1]) * fps - (frame - prev[0])) < 0.01:
                return frame - round(st["script_clock"] * fps)
            prev = (frame, st["script_clock"])
        ctl.run_to(ctl.cmd("status")["frame"] + 30)


def first_lit(ctl, path, limit, free):
    """First guest frame, in steps of LIT_STEP, whose shot is not black; None if none by limit."""
    for f in range(LIT_STEP, limit + 1, LIT_STEP):
        frame = ctl.run_to(f)["frame"]
        ctl.cmd(f"shot {path}")
        if free:
            ctl.cmd("resume")
        rgb = common.read_ppm(path)[2]
        os.remove(path)
        if sum(rgb) / len(rgb) > LIT_MEAN:
            return frame
    return None


def main(argv=None):
    a = parse_args(argv)
    out = common.fresh_dir(os.path.abspath(a.out))
    frames = frame_list(a.frames)
    sock = os.path.join(out, "ctl.sock")
    # Parent folder in the name: compare.py runs land in <out>/before and <out>/after.
    user = common.user_data(f"{os.path.basename(os.path.dirname(out))}-{os.path.basename(out)}", a.seed_save)
    args = [f"--harness_socket={sock}", f"--harness_fps={a.fps}", f"--user_data_root={user}",
            f"--cache_root={os.path.join(common.ROOT, 'out/shader-cache')}"]
    level = not (a.free or a.boot_timeline or a.front_end)
    if a.after_lit and level:
        sys.exit("--after-lit needs the boot timeline (--front-end, --boot-timeline or --free)")
    steps = parse_script(open(a.script).read().strip(), a.fps) if a.script else []
    if a.script and not level:
        script = open(a.script).read().strip()
        if a.free:
            # Older binaries know only seconds.
            script = re.sub(r"(\d+)f\b", lambda m: f"{int(m[1]) / a.fps:.6f}", script)
        args.append(f"--harness_script={script}")
    if a.figure:
        shutil.copy(a.figure, os.path.join(out, "figure.dump"))
        args.append(f"--portal_figure={os.path.join(out, 'figure.dump')}")
    if not a.free:
        args += ["--harness_lockstep", "--harness_start_paused"]
        if not level and "harness_lockstep_stall_ms" not in a.extra:
            args += [f"--frame_rate_limit={LOCKSTEP_LIMIT}", f"--harness_lockstep_stall_ms={LOCKSTEP_STALL_MS}"]
    if a.front_end:
        args.append(f"--game_data_root={common.front_end_rom()}")
    args += a.extra.split()
    if a.size != "1280x720":
        args.append(f"--resolution={a.size}")

    rows, ppms, timing = [], [], {}
    # A plain SIGTERM would skip the finally below and leave the game running.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    asked = time.time()
    with common.lock():
        game = common.Game(args, os.path.join(out, "log.txt"), a.bin,
                           size=tuple(map(int, a.size.split("x"))))
        start = time.time()
        timing["slot_wait_s"] = round(start - asked, 1)
        try:
            ctl = common.Ctl(sock, game)
            timing["socket_s"] = round(time.time() - start, 1)
            base = level_start(ctl, a.fps, not a.free_rng) if level else 0
            if level:
                timing["level_start_s"] = round(time.time() - start, 1)
            if a.after_lit:
                base = first_lit(ctl, os.path.join(out, "lit.ppm"), a.after_lit, a.free)
                timing["lit_frame"] = base
                timing["lit_s"] = round(time.time() - start, 1)
                if base is None:
                    print(f"no lit frame by guest frame {a.after_lit}", file=sys.stderr)
                    frames, a.trace = [], ""
            # Events on the timeline: input changes (the pad holds until the next one) and shots.
            events, t = [], 0
            for pad, n in (steps if level else []):
                events.append((t, 0, pad))
                t += n
            if steps and level:
                events.append((t, 0, "none"))
            events += [(f, 1, None) for f in frames]
            trace = {}
            if a.trace:
                first, last = map(int, a.trace.split(":"))
                events += [(f, 2, None) for f in range(first, last + 1)]
            for f, kind, pad in sorted(events, key=lambda e: e[:2]):
                st = ctl.run_to(base + f)
                # On the host clock the guest may run a frame past the target before it pauses.
                if level and st["frame"] != base + f and (kind == 1 or pad != "none"):
                    raise RuntimeError(f"timeline frame {f} is before the level start was found "
                                       f"(guest frame {st['frame']}); move it later")
                if kind == 0:
                    ctl.cmd(f"input {pad}")
                    continue
                if kind == 2:
                    trace[f] = common.player_position(ctl)
                    continue
                ppm = os.path.join(out, f"f{f:06d}.ppm")
                shot = ctl.cmd(f"shot {ppm}")
                row = {"name": os.path.basename(ppm)[:-4] + ".png", "timeline_frame": f,
                       "frame": st["frame"], "level_start": base if level else None,
                       "lit_frame": base if a.after_lit else None,
                       "gpu_frame": shot["gpu_frame"],
                       "guest_ticks": st.get("guest_ticks"), "stall_ticks": st.get("stall_ticks"),
                       "pad_reads": st.get("pad_reads"),
                       "wall": round(time.time() - start, 2)}
                if not a.no_state:
                    row.update(common.game_state(ctl))
                rows.append(row)
                print(json.dumps(row), flush=True)
                if a.free:
                    ctl.cmd("resume")
                ppms.append(ppm)
            timing["frames_s"] = round(time.time() - start, 1)
        finally:
            game.stop()
            timing["game_s"] = round(time.time() - start, 1)
    # Converted after the slot is free: in lockstep the game would sit paused while this runs.
    for ppm in ppms:
        common.write_png(ppm[:-4] + ".png", *common.read_ppm(ppm))
        os.remove(ppm)
    print(json.dumps({"timing": timing}), flush=True)
    json.dump({"binary": os.path.realpath(a.bin), "args": args, "frames": rows, "timing": timing},
              open(os.path.join(out, "frames.json"), "w"), indent=1)
    if trace:
        json.dump(trace, open(os.path.join(out, "trace.json"), "w"))
    return 0 if rows and len(rows) == len(frames) else 1


if __name__ == "__main__":
    sys.exit(main())
