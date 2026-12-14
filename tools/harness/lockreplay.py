#!/usr/bin/env python3
"""Replays a queue of game runs against a gamelock.sh in a private lock folder, with sleeps for
games and --tick seconds standing for one minute, and prints each run's wait and the makespan.

  lockreplay.py <gamelock.sh> [--scale 0.25] [--levels-yield]

The workload is the queue seen at 11:40 on 2026-12-14: two runs in progress, then functional
runs and timing runs arriving. --scale multiplies functional run lengths (lockstep runs are shorter).
"""
import argparse, os, subprocess, sys, tempfile, threading, time

# (arrival min, kind, minutes, name). levels = a levels.py thread that holds a slot in 6-min chunks.
QUEUE = [
    (0, "levels", 12, "levels-a"), (0, "levels", 12, "levels-b"),
    (1, "timing", 4, "perf-1"),
    (2, "func", 3.5, "check-1"), (3, "func", 3.5, "check-2"), (4, "func", 2, "capture-1"),
    (5, "func", 2, "capture-2"), (6, "timing", 4, "perf-2"), (8, "func", 3.5, "check-3"),
    (10, "func", 2, "capture-3"),
]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("gamelock")
    p.add_argument("--scale", type=float, default=1.0)
    p.add_argument("--tick", type=float, default=6, help="seconds that stand for one minute")
    p.add_argument("--levels-yield", action="store_true",
                   help="levels threads leave between levels (2-min levels) while a timing run waits")
    a = p.parse_args()
    run = tempfile.mkdtemp(prefix="lockreplay-")
    env = dict(os.environ, XDG_RUNTIME_DIR=run)
    gate = os.path.join(run, "giants-recomp.lock.gate")
    open(gate, "a").close()
    t0 = time.time()
    res = {}

    def job(arrive, kind, minutes, name):
        k = a.tick
        time.sleep(max(0, arrive * k - (time.time() - t0)))
        start = time.time()
        if kind == "levels":
            # 2-minute levels in 6-minute slot chunks, as levels.py --hold 360 does.
            waited, left = 0.0, minutes
            while left > 0:
                chunk = 6
                if a.levels_yield:
                    # Give up after the current level if the gate is taken (a timing run waits).
                    script = (f"n=0; while [ $n -lt 3 ]; do sleep {2 * k}; n=$((n+1)); "
                              f"flock -n -E 9 -x {gate} true || break; done; echo $n")
                else:
                    script = f"sleep {6 * k}; echo 3"
                t = time.time()
                out = subprocess.run([a.gamelock, "sh", "-c", script], env=env, capture_output=True, text=True).stdout
                levels = int(out.strip() or 3)
                waited += max(0, (time.time() - t) / k - levels * 2)
                left -= levels * 2
            res[name] = (waited, (time.time() - t0) / k)
            return
        mins = minutes * (a.scale if kind == "func" else 1)
        cmd = [a.gamelock] + (["--timing"] if kind == "timing" else []) + ["sleep", str(mins * k)]
        subprocess.run(cmd, env=env)
        res[name] = ((time.time() - start) / k - mins, (time.time() - t0) / k)

    threads = [threading.Thread(target=job, args=q) for q in QUEUE]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    for _, kind, _, name in QUEUE:
        print(f"{name:10} {kind:7} waited {res[name][0]:5.1f} min  done at {res[name][1]:5.1f}")
    fw = [res[q[3]][0] for q in QUEUE if q[1] == "func"]
    tw = [res[q[3]][0] for q in QUEUE if q[1] == "timing"]
    print(f"functional wait mean {sum(fw) / len(fw):.1f} max {max(fw):.1f} min; timing wait mean "
          f"{sum(tw) / len(tw):.1f} max {max(tw):.1f} min; all done at {max(r[1] for r in res.values()):.1f} min")


if __name__ == "__main__":
    sys.exit(main())
