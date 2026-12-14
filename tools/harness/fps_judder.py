#!/usr/bin/env python3
"""Samples every frame by the harness frame counter, without pausing, while the player walks. Records
per frame how far the camera eye and the player moved and the movement controller's speed
(controller +0x58), to show how smooth the camera is (script_tick_30hz moves the script camera only
on frames with a script pass).

  fps_judder.py <exe-dir> <rate> <out.json> <frames> [key=value ...]

Keys as fps_check.py, plus shots=N (save the first N sampled frames as out/probe/judder-<name>-NN.ppm;
a shot can make the sampler miss frames) and watch=1 (write watch on the eye for one frame;
symbolise the rips with nm -C on the executable). Run from the repository root under gamelock.sh.
"""
import json, math, os, struct, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fps_check import ROOT, launch, eye, REGISTRY, VIEWPORT_META  # noqa: E402
from fps_probe import POS, SPAWN  # noqa: E402


def eye_addr(g):
    lst = g.u32(g.u32(REGISTRY) + 0x34)
    vps = g.u32(g.u32(lst + 0x14) + 4 * g.u32(g.u32(VIEWPORT_META) + 0x48))
    vp = g.items(g.u32(vps + 0x08))[0]
    return g.u32(g.u32(vp + 0x1C) + 0x30) + 0xE0 + 48


def main(exe_dir, rate, out, frames, opts):
    work = ROOT / "out/probe"; work.mkdir(parents=True, exist_ok=True)
    proc, g, _ = launch(Path(exe_dir).resolve(), rate, opts, work, out)
    res = {"rate": rate, "opts": opts, "frames": []}
    try:
        while True:
            try:
                if g.items(g.sets()[0]): break
            except Exception:
                pass
            time.sleep(0.5)
        pos = lambda: struct.unpack(">3f", g.read(g.player() + POS, 12))
        t0 = time.monotonic()
        while True:  # control starts when the intro ends
            p0 = pos(); g("input up"); time.sleep(1.5); p1 = pos(); g("input none"); time.sleep(0.5)
            if math.dist(p0, p1) > 0.2: break
            if time.monotonic() - t0 > 150: raise RuntimeError("no control")
            time.sleep(1.5)
        step = float(opts.get("step", "1"))
        if step != 1: g(f"set game_step_scale {step}")
        g("input none")
        g(f"poke {g.player() + POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex())
        time.sleep(1.5 / step)
        g("input up"); time.sleep(1.5 / step)
        if opts.get("watch"):
            g("pause"); g(f"watch {eye_addr(g):x} 12"); g("step 1"); res["hits"] = g("hits"); g("unwatch"); g("resume")
            time.sleep(0.5 / step)
        shots = int(opts.get("shots", "0"))
        per = {}  # frame -> first sample read in that frame
        t0 = time.monotonic()
        while len(per) < frames + 1 and time.monotonic() - t0 < 10:
            f = g("status")["frame"]
            if f in per: continue
            v = struct.unpack(">3f", g.read(g.u32(g.player() + 0xF4) + 0x58, 12))
            if g("status")["frame"] != f: continue  # the frame changed while reading
            per[f] = (eye(g), pos(), math.hypot(v[0], v[2]))
            if len(per) <= shots:
                g(f"shot {work}/judder-{Path(out).stem}-{len(per) - 1:02d}.ppm 640")
        ks = sorted(per)
        for a_, b_ in zip(ks, ks[1:]):
            if b_ == a_ + 1:
                res["frames"].append([math.dist(per[b_][0], per[a_][0]), math.dist(per[b_][1], per[a_][1]), per[b_][2]])
            else:
                res["frames"].append([None, None, None])
        g("input none")
    except Exception as e:
        res["error"] = repr(e)
    finally:
        try: g("quit")
        except Exception: pass
        try: proc.wait(20)
        except Exception: os.killpg(proc.pid, 9)
    json.dump(res, open(out, "w"))
    for i, name in enumerate(["eye m/frame", "player m/frame", "ctl speed m/s"]):
        print(f"{name:15}", " ".join("-" if f[i] is None else f"{f[i]:.3f}" for f in res["frames"]))
    print("done", out, res.get("error", "ok"), res.get("hits", ""))


if __name__ == "__main__":
    pos = [a for a in sys.argv[1:] if "=" not in a]
    main(pos[0], int(pos[1]), pos[2], int(pos[3]), dict(a.split("=", 1) for a in sys.argv[1:] if "=" in a))
