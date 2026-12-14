#!/usr/bin/env python3
"""Walk speed right after the level load, before and after the first attack, at one frame rate.

  fps_walk_after_load.py <exe-dir> <rate> <out.json> [walks=6] [key=value ...]   (keys as fps_check.py)

Puts the player on the hub spawn and holds up for 1 s, again and again from the moment the player exists,
prints the speed of each walk,
then taps X once and walks again. Run it from the repository root under gamelock.sh.
"""
import json, math, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fps_check  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402

STEP = 0x826F8B94


def main(exe_dir, rate, out, opts):
    if "fig" in opts: fps_check.FIGURE = Path(opts["fig"]).resolve()
    work = fps_check.ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, log = fps_check.launch(Path(exe_dir).resolve(), rate, opts, work, out)
    res = {"rate": rate, "opts": opts, "walks": []}
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))

        def walk(tag):
            g(f"poke {g.player() + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.01, SPAWN[2]).hex()); time.sleep(0.5)
            f0 = g("status")["frame"]; p0 = pos(); t0 = time.monotonic(); g("input up"); time.sleep(1.0)
            p1 = pos(); t1 = time.monotonic(); f1 = g("status")["frame"]; g("input none"); time.sleep(0.6)
            n = 30 * struct.unpack(">f", g.read(STEP, 4))[0]
            w = {"tag": tag, "speed": math.dist((p0[0], p0[2]), (p1[0], p1[2])) / (t1 - t0), "fps": (f1 - f0) / (t1 - t0), "n": n}
            res["walks"].append(w); print(tag, [round(v, 2) for v in p1], f"speed={w['speed']:.2f} m/s fps={w['fps']:.0f} n={n:.3f}", flush=True)

        t0 = time.monotonic()
        moved = 0
        while time.monotonic() - t0 < 200 and moved < int(opts.get("walks", "6")):
            walk("before")
            if res["walks"][-1]["speed"] > 0.2: moved += 1
        g("input x"); time.sleep(0.1); g("input none"); time.sleep(1.5)
        for _ in range(3): walk("after")
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: proc.kill()
    json.dump(res, open(out, "w")); print("done", out, res.get("error", "ok"))


if __name__ == "__main__":
    pos_args = [a for a in sys.argv[2:] if "=" not in a]
    main(sys.argv[1], int(pos_args[0]), pos_args[1], dict(a.split("=", 1) for a in sys.argv[2:] if "=" in a))
