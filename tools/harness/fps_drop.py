#!/usr/bin/env python3
"""Time from a drop to the first movement and to the landing, as after a figure swap, at one frame rate.

  fps_drop.py <exe-dir> <rate> <out.json> [height=1] [drops=5] [key=value ...]   (keys as fps_check.py)

Puts the player `height` m above the hub spawn with the stick held up, and records when it has moved 0.15 m
sideways and when it is back within 0.05 m of the floor. Run it from the repository root under gamelock.sh.
"""
import json, math, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fps_check  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402


def main(exe_dir, rate, out, opts):
    if "fig" in opts: fps_check.FIGURE = Path(opts["fig"]).resolve()
    work = fps_check.ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, log = fps_check.launch(Path(exe_dir).resolve(), rate, opts, work, out)
    res = {"rate": rate, "opts": opts, "drops": []}
    h = float(opts.get("height", "1"))
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))
        put = lambda dy: g(f"poke {g.player() + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + dy, SPAWN[2]).hex())
        t0 = time.monotonic()
        while time.monotonic() - t0 < 300:  # wait until the player answers the stick
            put(0.01); time.sleep(0.5); p0 = pos(); g("input up"); time.sleep(0.5); g("input none")
            if math.dist((p0[0], p0[2]), (pos()[0], pos()[2])) > 0.3: break
            time.sleep(1)
        put(0.01); time.sleep(1.0); floor = pos()[1]
        for _ in range(int(opts.get("drops", "5"))):
            put(h); g("input up"); t0 = time.monotonic(); f0 = g("status")["frame"]
            moved = landed = None
            while time.monotonic() - t0 < 15 and (moved is None or landed is None):
                p = pos(); t = time.monotonic() - t0
                if moved is None and math.dist((p[0], p[2]), (SPAWN[0], SPAWN[2])) > 0.15: moved = t
                if landed is None and p[1] < floor + 0.05: landed = t
                time.sleep(0.01)
            fps = (g("status")["frame"] - f0) / (time.monotonic() - t0)
            g("input none"); time.sleep(0.5)
            d = {"moved": moved, "landed": landed, "fps": fps}
            res["drops"].append(d); print(d, flush=True)
            put(0.01); time.sleep(1.0)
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
