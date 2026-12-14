#!/usr/bin/env python3
"""Portal picker runs: boots Level 213 directly (software portal, no figure) with a control socket.

Run under gamelock.sh with GAME_SLOT_HELD=1. Usage:
  picker_game.py <run name> <script.py> [game options...]
The script runs with `g` (a ui1_game.Game), `run` (run name), `out` (out/picker/<run>/) and helpers below."""
import glob, os, re, shutil, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ppm2png
import ui1_game
from ui1_game import ROOT

VT_STRUCT, VT_REF, VT_SET, VT_VAL, VT_STR = 0x820E1038, 0x820DF750, 0x820DF2A8, 0x820DF500, 0x820DD548


def boot(run, extra, exit_after, rom=None, figures=None):
    """figures: folder of .dump files copied into the run's user data `figures` folder."""
    ud = os.path.join(ROOT, "out", "userdata", run)
    shutil.rmtree(ud, ignore_errors=True)
    os.makedirs(os.path.join(ud, "figures"))
    if figures:
        for f in glob.glob(os.path.join(figures, "*.dump")):
            shutil.copy(f, os.path.join(ud, "figures"))
    if os.environ.get("PICKER_SAVE"):  # a save folder (profile dirs) copied in, for unlocked chapters
        shutil.copytree(os.environ["PICKER_SAVE"], ud, dirs_exist_ok=True)
    os.environ["UI_RUN_NAME"] = run
    os.environ["UI_NO_SKIP_INTRO_FLAG"] = "1"
    rom = rom or os.environ.get("PICKER_ROM")  # a rom copy with another startLevel (levels.py rom_farm)
    ui1_game.make_fe_rom = lambda: rom or os.path.join(ROOT, "rom")
    os.makedirs(os.path.join(ROOT, "out", "ui1"), exist_ok=True)
    return ui1_game.Game(extra=extra, exit_after=exit_after, log=f"out/picker/{run}/game.log")


class Mem:
    def __init__(self, g):
        self.g = g

    def u(self, a):
        try:
            return self.g.u32(a) if a else 0
        except RuntimeError:
            return 0

    def name(self, o):
        p = self.u(o + 8) if o else 0
        try:
            return self.g.cstr(p) if p else ""
        except RuntimeError:
            return ""

    def members(self, s):
        if not s or self.u(s) != VT_STRUCT:
            return []
        lst = self.u(s + 0x18)
        n, arr = self.u(lst + 8), self.u(lst + 0x14)
        return [self.u(arr + 4 * i) for i in range(min(n, 256))]

    def member(self, s, name):
        for m in self.members(s):
            if self.name(m) == name:
                return m
        return 0

    def target(self, ref):
        return self.u(ref + 0x1C) if ref else 0

    def path(self, s, names):
        for n in names:
            s = self.target(self.member(s, n))
        return s

    def set_items(self, st):
        lst = self.u(st + 0x18) if st else 0
        n = self.u(lst + 8)
        return [self.u(self.u(lst + 0x14) + 4 * i) for i in range(min(n, 256))]

    def text(self, string_info):
        p = self.u(string_info + 0x18)
        try:
            return self.g.peek(p, 96).decode("utf-16-be", "replace").split("\0")[0] if p else ""
        except RuntimeError:
            return ""


def log_root(run, pattern):
    """Last address logged by a line matching `pattern` with one hex group."""
    logs = sorted(glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime)
    val = 0
    for line in open(logs[-1], errors="replace") if logs else []:
        m = re.search(pattern, line)
        if m:
            val = int(m[1], 16)
    return val


def png(g, out, name):
    p = os.path.join(out, name + ".ppm")
    g.cmd(f"shot {p} 640")
    for _ in range(50):
        if os.path.exists(p) and os.path.getsize(p) > 0:
            break
        time.sleep(0.1)
    time.sleep(0.3)
    ppm2png.convert(p, p[:-4] + ".png")
    os.unlink(p)
    return p[:-4] + ".png"


if __name__ == "__main__":
    run, script, *extra = sys.argv[1:]
    out = os.path.join(ROOT, "out", "picker", run)
    os.makedirs(out, exist_ok=True)
    env = {"run": run, "out": out, "Mem": Mem, "png": png, "log_root": log_root, "boot": boot,
           "extra": extra, "ROOT": ROOT, "time": time, "os": os}
    exec(open(script).read(), env)
