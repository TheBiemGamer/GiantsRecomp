#!/usr/bin/env python3
"""Measures every Skylander's moves at several frame rates and lists where they differ from the first rate.

  skylander_sweep.py run [--bin out/build/rel/giantsrecompiled] [--out out/sweep1] [--figures 9,112,Spyro]
                         [--rates 30,165,30] [--moves cam0.4,x,px,y,py,a,pa,b,pb,fall,ledge] [--jobs N]
                         [--side-moves x,101:pa] [--mode step|real] [--threshold 2] [--extra "--name=value ..."]
  skylander_sweep.py report [--out out/sweep1] [--threshold 2]
  skylander_sweep.py test

Each Skylander (a blank figure of each character id in rom/character, variants left out) gets one launch of
fps_trace.py in Level 213, held in a functional game slot. In that launch every rate plays the same moves from
the same open spot, in lockstep. Mode `step` (default) runs all rates in one boot, with game_step_scale standing
in for the frame rate. Mode `real` boots once per rate with the lockstep clock at that rate and no step scale,
for builds whose logic rate differs from the frame rate (fixed 30 Hz logic). A rate listed twice measures the
noise of a repeat. Moves are fps_trace.py's: a button tapped for 0.1 s (x), held 2 s with the actors it spawns
(px: first spawn time, count, range and life of the actors it spawns), `cam0.4` (walk 0.4 s, then camera settle) and `fall` (15 m drop, the end of
a figure swap's entrance). The game has no jump. `ledge` walks 1 s from a start whose walk ends at a 6 mm ledge, where the
30 FPS distance jumps by about 3.5 % with a few cm of start (FPS20): it is reported, never flagged. --side-moves runs those
moves again from a start 0.4 m to the side (id:move for one Skylander); such a move is flagged only when both starts show the gap. A Skylander whose raw file is complete is skipped, so a stopped sweep resumes where it was.
Writes raw/<id>_<name>.json, sweep.csv and sweep.md into --out.
"""
import argparse, csv, json, math, os, re, signal, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import common, fps_trace  # noqa: E402
from blank_figure import blank  # noqa: E402

ROOT = Path(common.ROOT)
# Level 213's spawn yard: a 0.4 s walk ends over 1 m before the stone ridge (SWEEP2). Higher, the player can stay afloat.
SPOT = "10.5,43.39,-97.3"
# 0.4 m to the right of the walk direction (+15 degrees from +z).
SIDE = "10.886,43.39,-97.404"
LEDGE = "cam1@10.7:43.45:-97.5"
# The first moves after a rate change can stand still for seconds (FPS12, Tree Rex), so walks go first (--warmup).
VARIANT = re.compile(r"_(Legendary|Alt|Dark|Red)$")
# Moves whose time (t_end) is the measure, not the distance: landing after a fall.
TIME_ONLY = {"fall"}


def skylanders(rom):
    """(id, name) for each playable character file, one per id."""
    out = {}
    for f in sorted((rom / "character").glob("*.bld")):
        m = re.match(r"(\d{3})_(.+)$", f.stem)
        if m and not VARIANT.search(m[2]) and int(m[1]) != 99 and int(m[1]) not in out:
            out[int(m[1])] = m[2]
    return sorted(out.items())


def raw_path(out, toy, name):
    return out / "raw" / f"{toy:03d}_{name}.json"


def complete(path, rates, moves, warmup):
    try:
        runs = json.load(open(path))["runs"]
    except (OSError, ValueError, KeyError):
        return False
    return not any("error" in r for r in runs) and len(runs) == len(rates) * (warmup + len(moves))


def stall(extra, hz):
    # Above 60 Hz a lockstep frame waits for the next vblank until the stall watchdog (250 ms) lets time pass,
    # so the game runs at 4 FPS; capture.py's 20 ms keeps it moving.
    return extra if hz <= 60 or "harness_lockstep_stall_ms" in extra else f"{extra} --harness_lockstep_stall_ms=20".strip()


def measure(args, toy, name, stop):
    """One Skylander: fps_trace.py launches in a game slot, merged into one raw file."""
    out = Path(args.out)
    path = raw_path(out, toy, name)
    at = SIDE.replace(",", ":")
    mlist = [LEDGE if mv == "ledge" else mv for mv in args.moves]
    mlist += [f"{mv.split(':')[-1]}@{at}" for mv in args.side_moves if ":" not in mv or mv.split(":")[0] == str(toy)]
    if complete(path, args.rates, mlist, args.warmup):
        return f"{toy:03d} {name}: done before"
    fig = out / "figures" / f"{toy:03d}.dump"
    fig.write_bytes(blank(toy))
    moves = ",".join(["w"] * args.warmup + mlist)
    # step: one boot, every rate. real: one boot per rate, the lockstep clock at that rate.
    boots = [(30, args.rates)] if args.mode == "step" else [(r, [r]) for r in args.rates]
    runs, t0 = [], time.time()
    for i, (hz, rates) in enumerate(boots):
        part = path.with_suffix(f".part{i}.json")
        cmd = [sys.executable, str(HERE / "fps_trace.py"), "run", str(Path(args.bin).resolve().parent), str(part),
               f"fig={fig}", f"rates={','.join(map(str, rates))}", f"moves={moves}", f"at={SPOT}", f"hz={hz}",
               *([f"extra={stall(args.extra, hz)}"] if args.extra or hz > 60 else []), *(["settle=true"] if args.settle else [])]
        if stop.is_set():
            break
        if complete(part, rates, mlist, args.warmup):  # a boot that finished before the sweep stopped
            runs += json.load(open(part))["runs"]
            continue
        with common.lock():
            proc = subprocess.Popen(cmd, cwd=ROOT, stdout=open(part.with_suffix(".log"), "w"), stderr=subprocess.STDOUT)
            try:
                proc.wait(args.timeout)
            except subprocess.TimeoutExpired:
                proc.send_signal(signal.SIGTERM)  # fps_trace quits its game on SIGTERM
                proc.wait(60)
        # Pollers of common.lock() try every 2 s: wait longer, so other runs get this slot between launches.
        time.sleep(5)
        try:
            runs += json.load(open(part))["runs"]
        except (OSError, ValueError):
            runs.append({"rate": hz, "error": f"no result (exit {proc.returncode}), see {part.with_suffix('.log').name}"})
    if not runs:
        return f"{toy:03d} {name}: not started"
    json.dump({"toy": toy, "name": name, "mode": args.mode, "rates": args.rates, "moves": mlist,
               "warmup": args.warmup, "runs": runs},
              open(path, "w"))
    errs = [r["error"] for r in runs if "error" in r]
    return f"{toy:03d} {name}: {time.time() - t0:.0f} s" + (f", error: {errs[0]}" if errs else "")


UNITS = {"d": "m", "t_end": "s", "proj_t0": "s", "proj_n": "actors", "proj_range": "m", "proj_life": "s"}


def measures(r):
    """Player travel and end time; for a p<button> hold also the actors it spawns (projectiles): time of the
    first (start of the frame it appears in), count, mean farthest distance from where the player stood when it
    appeared (a boomerang comes back), and mean life within the trace."""
    held = fps_trace.held(plain(r["move"]))
    m = fps_trace.summary({**r, "move": "x"} if held else r)
    if not held:
        return m
    t, seen = 0.0, {}  # actor -> (first time, [(step, pos)], player position then)
    for x in r["s"]:
        for a, p in x[5].items():
            # Level 213's wind spawns leaf actors at any time, and level actors appear far away.
            if a in seen or ("leaves" not in r.get("spawned", {}).get(a, "").lower() and math.dist(p, x[2:5]) < 10):
                # Not from its first sample: that is a whole step of flight later, 1/30 s at 30 FPS.
                seen.setdefault(a, (t, [], x[2:5]))[1].append((x[1], p))
        t += x[1]
    n = len(seen)
    m.update(proj_t0=min((v[0] for v in seen.values()), default=0.0), proj_n=float(n),
             proj_range=sum(max(math.dist(v[2], p) for _, p in v[1]) for v in seen.values()) / n if n else 0.0,
             proj_life=sum(sum(s for s, _ in v[1]) for v in seen.values()) / n if n else 0.0)
    return m


def plain(mv):
    return mv.partition("@")[0]


def label(mv):
    return "ledge" if mv == LEDGE else f"{plain(mv)} side" if "@" in mv else mv


def rows(res):
    """Per move and rate: distance and end time, and the deviation from the first rate. A rate whose last warm-up
    walk covers less than half the first rate's is left out (the player stood frozen) and named in res["frozen"]."""
    k = res.get("warmup", 2)
    n = k + len(res["moves"])
    ok = [r for r in res["runs"] if "error" not in r]
    blocks = [ok[i:i + n] for i in range(0, len(ok), n)]
    walk = [fps_trace.summary(bl[k - 1])["d"] if k and len(bl) >= k else None for bl in blocks]
    frozen = {b for b, w in enumerate(walk) if w is not None and walk[0] and w < 0.5 * walk[0]}
    res["frozen"] = [res["rates"][b] for b in sorted(frozen)]
    vals = {}  # (move, block index) -> summary
    for b, block in enumerate(blocks):
        if b in frozen:
            continue
        for r in block[k:]:
            if r.get("s"):
                vals[(r["move"], b)] = (r["rate"], measures(r))
    ref_rate = res["rates"][0]
    repeat = next((b for b, rate in enumerate(res["rates"]) if b and rate == ref_rate), None)
    out = []
    for mv in res["moves"]:
        base = vals.get((mv, 0))
        for b, rate in enumerate(res["rates"]):
            if b == 0 or b == repeat or not base or (mv, b) not in vals:
                continue
            m, ref = vals[(mv, b)][1], base[1]
            noise = vals.get((mv, repeat), (0, None))[1] if repeat is not None else None
            still = max(ref.get("d", 0), m.get("d", 0)) < 0.05 and plain(mv) not in TIME_ONLY and not mv.startswith("cam")
            for key, unit in UNITS.items():
                # A move that leaves the player in place has no end time worth comparing (it is the settle).
                if key not in m or (key == "d" and plain(mv) in TIME_ONLY) or (key == "t_end" and still):
                    continue
                a, v = ref[key], m[key]
                dev = 100 * (v / a - 1) if a else 0.0
                nz = 100 * (noise[key] / a - 1) if noise and a else None
                out.append({"toy": res["toy"], "name": res["name"], "move": label(mv), "measure": key, "unit": unit,
                            "rate": rate, "ref": round(a, 4), "value": round(v, 4), "dev_pct": round(dev, 2),
                            "noise_pct": None if nz is None else round(nz, 2)})
    return out


def flagged(r, thr):
    # A 30 Hz time moves in whole 1/30 s frames and short pushes in centimetres: ignore one frame or less.
    floor = {"t_end": 0.034, "proj_t0": 0.034, "proj_life": 0.034, "proj_n": 0.5}.get(r["measure"], 0.03)
    return abs(r["dev_pct"]) > thr and abs(r["value"] - r["ref"]) > floor


def judge(allrows, thr):
    side = {(r["toy"], r["move"][:-5], r["measure"], r["rate"]): r for r in allrows if r["move"].endswith(" side")}
    for r in allrows:
        twin = side.get((r["toy"], r["move"], r["measure"], r["rate"]))
        r["side_pct"] = twin["dev_pct"] if twin else None
        r["flag"] = (flagged(r, thr) and r["move"] != "ledge" and not r["move"].endswith(" side")
                     and (twin is None or flagged(twin, thr)))


def report(out, thr):
    out = Path(out)
    allrows, errors = [], []
    for p in sorted((out / "raw").glob("[0-9][0-9][0-9]_*.json")):
        if ".part" in p.name:
            continue
        res = json.load(open(p))
        allrows += rows(res)
        errors += [f"{res['toy']:03d} {res['name']}: {r['error']}" for r in res["runs"] if "error" in r]
        errors += [f"{res['toy']:03d} {res['name']}: left out {rate} FPS, the player did not walk after the rate change"
                   for rate in res["frozen"]]
    judge(allrows, thr)
    for r in allrows:
        # The repeat of the first rate moved as far as the gap itself: state, not frame rate.
        r["noisy"] = r["noise_pct"] is not None and abs(r["noise_pct"]) >= max(thr, abs(r["dev_pct"]) / 2)
    keys = ["toy", "name", "move", "measure", "unit", "rate", "ref", "value", "dev_pct", "noise_pct", "side_pct", "flag", "noisy"]
    with open(out / "sweep.csv", "w", newline="") as f:
        w = csv.DictWriter(f, keys); w.writeheader(); w.writerows(allrows)
    gaps = sorted((r for r in allrows if r["flag"]), key=lambda r: -abs(r["dev_pct"]))
    figs = sorted({(r["toy"], r["name"]) for r in allrows})
    md = ["# Skylander sweep", "",
          f"{len(figs)} Skylanders, {len(allrows)} measures, {len(gaps)} over {thr} %. "
          "Deviation against the first rate; noise is the repeat of the first rate in the same boot."]
    for title, part in (("Gaps", [r for r in gaps if not r["noisy"]]),
                        ("Noisy: the repeat of the first rate differs as much", [r for r in gaps if r["noisy"]])):
        md += ["", f"## {title}", "", "| # | Skylander | Move | Measure | Rate | Ref | Value | Dev % | Noise % | Side % |",
               "|---|---|---|---|---|---|---|---|---|---|"]
        for i, r in enumerate(part, 1):
            nz = "" if r["noise_pct"] is None else f"{r['noise_pct']:+.1f}"
            sd = "" if r["side_pct"] is None else f"{r['side_pct']:+.1f}"
            md.append(f"| {i} | {r['toy']:03d} {r['name']} | {r['move']} | {r['measure']} ({r['unit']}) | {r['rate']} "
                      f"| {r['ref']:.3f} | {r['value']:.3f} | {r['dev_pct']:+.1f} | {nz} | {sd} |")
    ledge = [r for r in allrows if r["move"] == "ledge" and r["measure"] == "d"]
    if ledge:
        md += ["", "## Ledge walk (not judged)", "", "| Skylander | Rate | Ref | Value | Dev % |", "|---|---|---|---|---|"]
        md += [f"| {r['toy']:03d} {r['name']} | {r['rate']} | {r['ref']:.3f} | {r['value']:.3f} | {r['dev_pct']:+.1f} |" for r in ledge]
    if errors:
        md += ["", "## Errors", ""] + [f"- {e}" for e in errors]
    (out / "sweep.md").write_text("\n".join(md) + "\n")
    print("\n".join(md[:40]))


def selftest():
    def run(rate, mv, dist):  # the player moves dist along x in 1 s, then stands for 1 s
        s = [[f, 1 / rate, dist * min(f + 1, rate) / rate, 0.0, 0.0, 0, 0, 0] for f in range(2 * rate)]
        return {"rate": rate, "move": mv, "rep": 0, "s": s, "p0": [0.0, 0.0, 0.0]}
    res = {"toy": 1, "name": "T", "rates": [30, 165, 30], "moves": ["x"],
           "runs": [run(r, mv, d) for r, d in ((30, 1.0), (165, 1.05), (30, 1.001)) for mv in ["w", "w", "x"]]}
    d = next(r for r in rows(res) if r["measure"] == "d")
    assert d["rate"] == 165 and abs(d["dev_pct"] - 5.0) < 0.01 and abs(d["noise_pct"] - 0.1) < 0.01, d
    assert flagged(d, 2.0) and not flagged({**d, "value": 1.02}, 2.0)
    assert [r["rate"] for r in rows(res)] == [165, 165]
    row = lambda mv, v: {**d, "move": mv, "value": v, "dev_pct": round(100 * (v - 1), 2)}
    rs = [row("x", 1.05), row("x side", 1.01), row("a", 1.05), row("a side", 1.05), row("ledge", 1.05)]
    judge(rs, 2.0)
    assert [r["flag"] for r in rs] == [False, False, True, False, False] and rs[0]["side_pct"] == 1.0
    res["runs"][4] = run(165, "w", 0.0)  # last warm-up walk at 165 stands still: that rate is left out
    assert rows(res) == [] and res["frozen"] == [165]
    print("selftest ok")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=["run", "report", "test"])
    ap.add_argument("--bin", default=common.BIN)
    ap.add_argument("--out", default=str(ROOT / "out/sweep1"))
    ap.add_argument("--figures", default="", help="ids or names, comma separated (default: all)")
    ap.add_argument("--rates", default="30,165,30")
    ap.add_argument("--moves", default="cam0.4,x,px,y,py,a,pa,b,pb,fall,ledge")
    ap.add_argument("--side-moves", default="", help="moves to run again from a start 0.4 m to the side; id:move for one Skylander")
    ap.add_argument("--mode", choices=["step", "real"], default="step")
    ap.add_argument("--warmup", type=int, default=2, help="walks before the moves at each rate")
    ap.add_argument("--jobs", type=int, default=max(1, common.slot_count() - 1), help="default: one slot left for others")
    ap.add_argument("--threshold", type=float, default=2.0)
    ap.add_argument("--timeout", type=int, default=2400, help="seconds per launch")
    ap.add_argument("--extra", default="", help="more game options")
    ap.add_argument("--settle", action="store_true", help="start each move from rest: leave a toggle move (burrow, drift) first")
    args = ap.parse_args()
    args.rates = [int(r) for r in args.rates.split(",")]
    args.moves = args.moves.split(",")
    args.side_moves = [m for m in args.side_moves.split(",") if m]
    out = Path(args.out)
    if args.cmd == "test":
        return selftest()
    if args.cmd == "report":
        return report(out, args.threshold)
    (out / "raw").mkdir(parents=True, exist_ok=True); (out / "figures").mkdir(exist_ok=True)
    want = {w.strip().lower() for w in args.figures.split(",") if w.strip()}
    figs = [(t, n) for t, n in skylanders(ROOT / "rom") if not want or str(t) in want or n.lower() in want]
    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    t0 = time.time()
    with ThreadPoolExecutor(args.jobs) as ex:
        for msg in ex.map(lambda f: measure(args, *f, stop), figs):
            print(msg, flush=True)
    print(f"sweep: {len(figs)} Skylanders in {time.time() - t0:.0f} s", flush=True)
    report(out, args.threshold)


if __name__ == "__main__":
    main()
