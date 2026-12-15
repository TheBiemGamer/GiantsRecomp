#!/usr/bin/env python3
"""Is this build good? Boots the front end to the title screen, then loads Level 213 and plays the
walk/attack input, and checks the result against references from a reference binary.

  check.py --make-ref out/base/giantsrecompiled   # once: references in out/harness-ref/
  check.py                                        # this clone's release build
  check.py --bin other/giantsrecompiled --extra "--resolution_scale=2"

Prints one PASS/FAIL table, writes out/check/<label>/check.json and exits 1 on any failure.
Two game runs in one functional game slot (common.lock).
"""
import argparse
import json
import math
import os
import signal
import subprocess
import sys
import time

import capture
import common

HERE = os.path.dirname(os.path.abspath(__file__))
REF = os.path.join(common.ROOT, "out/harness-ref")
# Fixed so the shots are small and every binary renders the same size, whatever its toml says.
SETTINGS = "--resolution=1280x720 --resolution_scale=1"
# The level run plays at the console's 30 Hz on the host clock: in lockstep the figure-read dialogue
# (host time) landed on the idle frames in 2 of 3 runs. The front end runs in lockstep, uncapped,
# unless --front-end-clock host: 9 s instead of 22 s to the title frame (HARN4).
HOST_CLOCK = "--frame_rate_limit=30"
# Guest frames after the title screen first shows (frame 180 in lockstep on an idle machine, so
# the shot lands near frame 600); the logo has settled 60 frames after it shows. Under load or with
# the native renderer the title shows later, so a fixed boot frame could still be black.
TITLE_FRAME = 420
TITLE_LIMIT = 3000           # Guest frames from boot by which the title must show.
# The title background moves; the logo does not (frames 300-2700 of one run: 1.4 to 6.2).
LOGO = (0.15, 0.1, 0.85, 0.6)
IDLE = [2000, 2075, 2150]    # After the chapter intro (gone by 1900), before the first input at 2160.
WALK = [2400, 2700]          # Walking and attacking.


def run_capture(out, args, timeout):
    """capture.py in a subprocess, stopped if the game runs longer than timeout seconds (the wait
    for a game slot does not count). Returns (exit code, shot rows, hung, timing)."""
    stdout = out + ".stdout"
    with open(stdout, "w") as f:
        proc = subprocess.Popen([sys.executable, os.path.join(HERE, "capture.py"), "--out", out, *args],
                                stdout=f, stderr=subprocess.STDOUT)
    started, hung = None, False
    while proc.poll() is None:
        time.sleep(1)
        if started is None and os.path.exists(os.path.join(out, "log.txt")):
            started = time.time()
        if started and time.time() - started > timeout:
            hung = True
            proc.terminate()  # capture.py stops the game on SIGTERM.
            proc.wait()
    rows, timing = {}, {}
    for line in open(stdout):
        if line.startswith("{"):
            r = json.loads(line)
            if "timing" in r:
                timing = r["timing"]
            else:
                rows[r["timeline_frame"]] = r
    return proc.returncode, rows, hung, timing


def capture_all(binary, out, extra, timeouts, fe_clock):
    script = []
    for pad, n in capture.parse_script(open(capture.DEFAULT_SCRIPT).read().strip(), 30):
        script.append(f"{pad}:{n}f")
        if sum(int(s.split(":")[1][:-1]) for s in script) > WALK[-1]:
            break
    os.makedirs(out, exist_ok=True)
    walk = os.path.join(out, "walk.txt")
    open(walk, "w").write(",".join(script))
    host = f"--extra={SETTINGS} {HOST_CLOCK} {extra}".strip()
    fe_opts = ["--free", host] if fe_clock == "host" else [f"--extra={SETTINGS} {extra}".strip()]
    # One slot for both runs, so the check queues once.
    asked = time.time()
    with common.lock():
        waited = round(time.time() - asked, 1)
        os.environ["GAME_SLOT_HELD"] = "1"
        try:
            fe = run_capture(os.path.join(out, "fe"), ["--bin", binary, "--front-end", "--frames", str(TITLE_FRAME),
                                                       "--after-lit", str(TITLE_LIMIT),
                                                       "--no-state", "--figure=", "--script=", *fe_opts], timeouts[0])
            level = run_capture(os.path.join(out, "level"), ["--bin", binary, "--free", "--frames",
                                                             ",".join(map(str, IDLE + WALK)), "--script", walk, host],
                                timeouts[1])
        finally:
            del os.environ["GAME_SLOT_HELD"]
    return fe, level, waited


def crop(img, box):
    w, h, rgb = img
    x0, y0, x1, y1 = int(w * box[0]), int(h * box[1]), int(w * box[2]), int(h * box[3])
    return x1 - x0, y1 - y0, b"".join(rgb[(y * w + x0) * 3:(y * w + x1) * 3] for y in range(y0, y1))


def score(a, b, box=(0, 0, 1, 1)):
    try:
        ia, ib = common.read_png(a), common.read_png(b)
        if ia[:2] != ib[:2]:
            return math.inf
        return round(common.mean_diff(crop(ia, box), crop(ib, box)), 2)
    except (OSError, ValueError):
        return math.inf  # Missing frame or another size.


def ref_title():
    """The reference title shot: older references were taken at boot frame 600, without --after-lit."""
    shots = json.load(open(os.path.join(REF, "fe", "frames.json")))["frames"]
    return os.path.join(REF, "fe", shots[0]["name"])


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--bin", default=common.BIN, help="Binary to check (default: this clone's release build).")
    p.add_argument("--make-ref", metavar="BINARY", help="Write references from this binary to out/harness-ref/.")
    p.add_argument("--extra", default="", help="Extra game options for the checked binary, as --name=value.")
    p.add_argument("--label", default="latest", help="Run folder: out/check/<label>/.")
    p.add_argument("--front-end-clock", choices=["lockstep", "host"], default="lockstep",
                   help="lockstep (default): 1/30 s of guest time per frame, uncapped, about 2.5x "
                        "faster. host: real time at 30 Hz, as a player sees it.")
    p.add_argument("--tolerance", type=float, default=2.5,
                   help="Largest mean pixel difference (0-255) to the reference shot. Two runs of one "
                        "binary differ by 0.4 to 2.0 on these frames (waterfall, plants, idle "
                        "animation); anisotropic_override=0 scores 3.1 to 3.5.")
    p.add_argument("--title-tolerance", type=float, default=8.0,
                   help="Largest mean pixel difference of the title logo to the reference.")
    p.add_argument("--title-limit", type=float, default=120, help="Seconds from launch to the title menu.")
    p.add_argument("--min-fps", type=float, default=25,
                   help="Lowest guest frames per second over the level (capped at 30).")
    a = p.parse_args()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    binary = a.make_ref or a.bin
    out = REF if a.make_ref else os.path.join(common.ROOT, "out/check", a.label)
    if not a.make_ref and not os.path.exists(os.path.join(REF, "ref.json")):
        sys.exit(f"no references in {REF}; run check.py --make-ref <binary> first")
    t0 = time.time()
    if a.make_ref:
        a.front_end_clock = "host"  # References serve both clocks; the host clock is the player's view.
    (fe_rc, fe, fe_hung, fe_t), (lv_rc, lv, lv_hung, lv_t), waited = capture_all(
        binary, out, "" if a.make_ref else a.extra, (120, 240), a.front_end_clock)

    rows = []
    def check(name, ok, detail):
        rows.append({"check": name, "pass": bool(ok), "detail": detail})

    title = fe.get(TITLE_FRAME)
    lit = fe_t.get("lit_frame")
    check("boots", fe or lv, f"front end: {len(fe)} shots, level: {len(lv)} shots")
    check("title in time", title and title["wall"] <= a.title_limit,
          f"frame {title['frame']} ({TITLE_FRAME} after the title showed at {lit}) at {title['wall']} s "
          f"(limit {a.title_limit} s)" if title else
          f"title not shown by frame {TITLE_LIMIT}" if fe_t and lit is None else "title frame not reached")
    first = lv.get(IDLE[0])
    check("level loads", first, f"frame {IDLE[0]} at {first['wall']} s" if first else "no level frame")
    pa, pb = (lv.get(f, {}).get("player") for f in WALK)
    moved = math.dist(pa, pb) if pa and pb else 0
    check("input moves player", moved > 1, f"{moved:.1f} m between frames {WALK[0]} and {WALK[-1]}")
    last = lv.get(WALK[-1])
    fps = (last["frame"] - first["frame"]) / (last["wall"] - first["wall"]) if first and last else 0
    check("frame rate", fps >= a.min_fps, f"{fps:.1f} guest fps over the level (floor {a.min_fps})")
    if fe_t and lit is None:
        fe_rc = 0  # capture.py exits 1 when the title never shows; "title in time" reports that.
    check("no crash or hang", fe_rc == 0 and lv_rc == 0 and not fe_hung and not lv_hung,
          f"exit codes {fe_rc}/{lv_rc}" + (", hung (stopped)" if fe_hung or lv_hung else ""))
    if not a.make_ref:
        png = lambda d, f: (os.path.join(REF, d, f"f{f:06d}.png"), os.path.join(out, d, f"f{f:06d}.png"))
        logo = score(ref_title(), os.path.join(out, "fe", title["name"]), LOGO) if title else math.inf
        idle = [score(*png("level", f)) for f in IDLE]
        check("title image", logo <= a.title_tolerance, f"logo {logo} (tolerance {a.title_tolerance})")
        check("idle frames", max(idle) <= a.tolerance, f"{', '.join(map(str, idle))} (tolerance {a.tolerance})")
        if logo > a.title_tolerance or max(idle) > a.tolerance:
            for d in ("fe", "level"):
                subprocess.run([sys.executable, os.path.join(HERE, "compare.py"), "--out", os.path.join(out, "cmp-" + d),
                                "--dirs", os.path.join(REF, d), os.path.join(out, d)], stdout=subprocess.DEVNULL)

    ok = all(r["pass"] for r in rows)
    result = {"binary": os.path.realpath(binary), "extra": a.extra, "front_end_clock": a.front_end_clock, "pass": ok,
              "seconds": round(time.time() - t0), "timing": {"slot_wait_s": waited, "fe": fe_t, "level": lv_t}, "checks": rows,
              "reference": REF}
    json.dump(result, open(os.path.join(out, "ref.json" if a.make_ref else "check.json"), "w"), indent=1)
    w = max(len(r["check"]) for r in rows)
    for r in rows:
        print(f"{'PASS' if r['pass'] else 'FAIL'}  {r['check']:{w}}  {r['detail']}")
    print(f"{'PASS' if ok else 'FAIL'}: {os.path.realpath(binary)} in {result['seconds']} s ({waited:.0f} s "
          f"waiting for a slot); details in {out}"
          + ("" if ok or a.make_ref else f"; sheets in {out}/cmp-*"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
