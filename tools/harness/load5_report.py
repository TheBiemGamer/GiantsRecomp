#!/usr/bin/env python3
"""Load spans of load5_run.py runs: wall time, MB and read calls, CPU, guest frames, idle time.

Usage: load5_report.py <run dir>... [--json]
A span starts when the player count drops to 0, or at the first level file open of a run, and ends at
the next frame with a player. Idle time counts 100 ms bins with under 0.25 cores busy and under 1 MB read.
"""
import csv
import json
import os
import statistics
import sys


def load(run):
    ev = list(csv.DictReader(open(os.path.join(run, "events.csv"))))
    tl = list(csv.DictReader(open(os.path.join(run, "timeline.csv"))))
    return ev, tl


def spans(ev):
    """Load spans: from a flow's "go" or "pick" (or a level file opening with no player) to the next
    level script start or player."""
    out, start, players, files, why = [], None, 0, [], ""
    for e in ev:
        t, k, d = float(e["t"]), e["kind"], e["detail"]
        if k == "flow" and (d == "go" or d.startswith("pick") or d == "press_new_game"):
            start, files, why = t, [], d.split()[0]
        elif k == "open" and "level/" in d:
            if start is None and players <= 0:
                start, files, why = t, [], "open"
            if start is not None:
                files.append(d.split("/")[-1])
        elif k == "players":
            players = int(d)
        if start is not None and why != "pick" and (k == "script_clock" or (k == "players" and players > 0)) and files:
            out.append({"start": start, "end": t, "by": why, "end_by": k, "files": sorted(set(files))})
            start = None
        if start is not None and why == "pick" and k == "close" and "character/" in d and d.endswith(".bld"):
            out.append({"start": start, "end": t, "by": why, "end_by": "character loaded", "files": [d]})
            start = None
    return out


def measure(tl, s):
    rows = [r for r in tl if s["start"] <= float(r["t"]) <= s["end"] and r["rchar"]]
    if len(rows) < 2:
        return s
    f0, f1 = rows[0], rows[-1]
    s["wall_s"] = round(s["end"] - s["start"], 2)
    s["mb_read"] = round((int(f1["rchar"]) - int(f0["rchar"])) / 1e6, 1)
    s["read_calls"] = int(f1["syscr"]) - int(f0["syscr"])
    s["frames"] = int(f1["frame"]) - int(f0["frame"])
    cpu = [r for r in rows if r["cpu_total"]]
    if len(cpu) >= 2:
        dt = float(cpu[-1]["t"]) - float(cpu[0]["t"])
        s["cores_busy"] = round((int(cpu[-1]["cpu_total"]) - int(cpu[0]["cpu_total"])) / 100 / dt, 2)
        s["main_busy"] = round((int(cpu[-1]["cpu_main"]) - int(cpu[0]["cpu_main"])) / 100 / dt, 2)
        idle = 0.0
        for a, b in zip(cpu, cpu[1:]):
            d = float(b["t"]) - float(a["t"])
            busy = (int(b["cpu_total"]) - int(a["cpu_total"])) / 100 / d if d else 0
            mb = (int(b["rchar"]) - int(a["rchar"])) / 1e6
            if busy < 0.25 and mb < 1:
                idle += d
        s["idle_s"] = round(idle, 2)
    return s


def main():
    runs = [a for a in sys.argv[1:] if not a.startswith("--")]
    allr = {}
    for run in runs:
        ev, tl = load(run)
        allr[run] = [measure(tl, s) for s in spans(ev)]
    if "--json" in sys.argv:
        print(json.dumps(allr, indent=1))
        return
    for run, ss in allr.items():
        for i, s in enumerate(ss):
            print(f"{os.path.basename(run.rstrip('/'))}#{i} {s.get('wall_s')} s  {s.get('mb_read')} MB "
                  f"{s.get('read_calls')} reads  cores {s.get('cores_busy')} main {s.get('main_busy')} "
                  f"idle {s.get('idle_s')} s  frames {s.get('frames')}  {' '.join(s['files'])[:90]}")
    by = {}
    for run, ss in allr.items():
        key = os.path.basename(run.rstrip("/")).rsplit("-", 1)[0]
        for i, s in enumerate(ss):
            by.setdefault((key, i), []).append(s.get("wall_s"))
    for (k, i), v in sorted(by.items()):
        v = [x for x in v if x is not None]
        if v:
            print(f"median {k}#{i}: {statistics.median(v):.2f} s over {len(v)} ({' '.join(map(str, v))})")


if __name__ == "__main__":
    main()
