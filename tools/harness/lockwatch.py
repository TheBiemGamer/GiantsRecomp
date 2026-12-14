#!/usr/bin/env python3
"""Samples the game slot locks every few seconds and prints one line per sample: holders and
waiters of the gate, the main lock and each slot, with the clone each process runs in.

  lockwatch.py [--every 5] >> out/locks.tsv     # time, lock, state, pid, clone, command
  lockwatch.py --summary out/locks.tsv          # per run: waited and held seconds
"""
import argparse, collections, glob, os, sys, time

LOCK = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "giants-recomp.lock")


def inodes():
    return {os.stat(p).st_ino: os.path.basename(p).replace("giants-recomp.lock", "main").replace("main.", "")
            for p in glob.glob(LOCK + "*") if not p.endswith(".log")}


def who(pid):
    try:
        clone = os.path.basename(os.readlink(f"/proc/{pid}/cwd"))
        cmd = open(f"/proc/{pid}/cmdline", "rb").read().replace(b"\0", b" ").decode(errors="replace").replace("\n", " ").replace("\t", " ")[:100]
        return clone, cmd
    except OSError:
        return "?", "?"


def sample(names):
    rows = []
    for line in open("/proc/locks"):
        f = line.split()
        waiting = f[1] == "->"
        if waiting:
            f = f[1:]
        if len(f) < 6 or f[1] != "FLOCK":
            continue
        ino = int(f[5].split(":")[2])
        if ino in names:
            rows.append((names[ino], "wait" if waiting else "hold", int(f[4])))
    return rows


def summary(path, gap=15):
    """Per clone, one episode per stretch of samples: waited = first seen to first holding a slot
    (or the whole machine), held = first to last seen holding."""
    samples = collections.defaultdict(lambda: collections.defaultdict(set))
    cmds = {}
    for line in open(path):
        t, lock, state, pid, clone, cmd = line.rstrip("\n").split("\t")
        if clone in ("agent", "?"):
            continue
        samples[clone][int(t)].add((lock, state))
        if "flock" not in cmd.split(" ")[0]:
            cmds[clone] = cmd
    for clone, by_t in samples.items():
        eps, cur = [], None
        for t in sorted(by_t):
            s = by_t[t]
            hold = any(l.startswith("slot") and st == "hold" for l, st in s) or {("main", "hold"), ("gate", "hold")} <= s
            timing = ("gate", "hold") in s and not any(l.startswith("slot") for l, _ in s)
            if cur is None or t - cur["last"] > gap:
                cur = {"clone": clone, "first": t, "last": t, "got": None, "end": None, "timing": False}
                eps.append(cur)
            cur["last"] = t
            cur["timing"] |= timing
            if hold:
                cur["got"] = cur["got"] or t
                cur["end"] = t
        for e in eps:
            yield e, cmds.get(clone, "")


def print_summary(path):
    rows = sorted(summary(path), key=lambda x: x[0]["first"])
    for e, cmd in rows:
        waited = (e["got"] or e["last"]) - e["first"]
        held = (e["end"] - e["got"]) if e["got"] else 0
        print(f"{time.strftime('%H:%M', time.localtime(e['first']))}\t{e['clone'][13:]:10}\t{'timing' if e['timing'] else 'func'}"
              f"\twaited {waited:5.0f}s\theld {held:5.0f}s{'' if e['got'] else ' (still waiting or gave up)'}\t{cmd[:60]}")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--every", type=float, default=5)
    p.add_argument("--summary")
    a = p.parse_args()
    if a.summary:
        print_summary(a.summary)
        sys.exit()
    names = inodes()
    while True:
        t = time.time()
        for lock, state, pid in sample(names):
            print(f"{t:.0f}\t{lock}\t{state}\t{pid}\t" + "\t".join(who(pid)), flush=True)
        time.sleep(a.every)
