#!/usr/bin/env python3
"""Smoke test of the player paths that broke in play: one command, a PASS/FAIL table, about 6-8 minutes.

    smoke.py [--bin <binary>] [--figures <dir>] [--out <dir>] [--only step,...] [-- game options]

Steps: boot to the title; new save into Level 213 (the portal prompt opens the figure library); pick a
figure in the library; Skylander Info pages incl. Hats; swap to a second figure; walk speed after the swap
at 30 FPS and at 120 FPS (FAIL when 120 is over 10 % slower per game second); Create a Skylander (Earth);
pause > Settings and each of its pages, opened with one A and closed with one B; back to play.

Every step runs under health.Health: an access-violation flood, a frame stall or a crash fails the step;
the game is then killed by PID, the last 200 log lines and a shot are saved, and the next steps run on a
fresh game that boots Level 213 and picks the figure (recovery). Each game gets its own --user_data_root
with copies of the figure files, the software portal and an empty portal. Takes a functional game slot per
game. Writes <out>/results.json, shots and logs (default out/smoke/<time>/); exits 1 on a FAIL.
"""
import argparse
import contextlib
import glob
import json
import math
import os
import shutil
import signal
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import blank_figure  # noqa: E402
import common  # noqa: E402
import health  # noqa: E402
import menu  # noqa: E402

GRID_PAGE, CAROUSEL_PAGE, PAUSE_PAGE = "Sky2CollectionMenu_Title", "Sky2CollectionMenu_TitleAll", "Game Paused"
SETTINGS_PAGE, INFO_PAGE = "Options_PlayMenu_Title", "Title_Statsmenu"
SPAWN = (10.191351890563965, 43.37944030761719, -93.39361572265625)  # Level 213 player start (fps_probe.py)
IN_PLAY = ("", "PortalPrompt_AtoJoin")  # no page, or player 2's join prompt


class Menu(menu.Menu):
    """menu.Menu that waits through the watchdog and takes the menu root from it (the log rotates)."""

    def __init__(self, s):
        super().__init__(s.ctl, None)
        self.h = s.h

    def root(self):
        self._root = self._root or self.h.menu_root
        return super().root()

    def wait(self, frames, timeout=120):
        self.h.wait(frames, timeout)

    def seek(self, text, keys=("right", "down", "left", "up"), n=5, exact=True):
        """Moves focus until the focused item's key or text is text (contains it unless exact)."""
        for k in (None, *keys):
            for _ in range(n if k else 1):
                if k:
                    self.press(k, wait=20)
                s = self.state()
                if text in (s["focus"], s["focus_text"]) or not exact and text in s["focus_text"]:
                    return s
        raise AssertionError(f"no item {text!r} on page {self.state()['page']!r}")

    def expect(self, button, page, wait=60):
        """One press must reach this page: a menu that needs a second press fails here."""
        s = self.press(button, wait=wait)
        if s["page"] != page:
            # Give a slow load 3 s more before calling it a missed press.
            self.h.sleep(3)
            s = self.state()
        if s["page"] != page:
            raise AssertionError(f"{button} gave page {s['page']!r}, want {page!r}")
        return s


class Session:
    """One game: a slot, a private user data folder with copies of the figure files, the watchdog."""

    def __init__(self, a, name, rom=None, extra=()):
        """rom: a game data folder (default rom/, which boots Level 213)."""
        self.a, self.name = a, name
        self.dir = common.fresh_dir(os.path.join(a.out, name))
        self.user = common.user_data(f"smoke-{os.path.basename(a.out)}-{name}")
        shutil.copytree(a.figures, os.path.join(self.user, "figures"))
        self.log = os.path.join(self.dir, "game.log")
        self.stack = contextlib.ExitStack()
        self.stack.enter_context(common.lock())
        args = ["--harness_socket", os.path.join(self.dir, "ctl.sock"), "--user_data_root", self.user,
                f"--log_file={self.log}", "--harness_exit", "900", "--portal_mode", "software", *extra, *a.game_args]
        if rom:
            args += ["--game_data_root", rom]
        self.game = common.Game(args, os.path.join(self.dir, "game.out"), binary=a.bin)
        try:
            self.ctl = common.Ctl(os.path.join(self.dir, "ctl.sock"), self.game)
        except Exception:
            self.game.stop()
            self.stack.close()
            raise
        self.h = health.Health(self.ctl, self.log, self.game, av_limit=a.av_limit, stall_s=a.stall)
        self.m = Menu(self)

    def shot(self, name):
        return health.shot(self.ctl, os.path.join(self.dir, name + ".png"))

    def close(self):
        with contextlib.suppress(Exception):
            self.h.kill()
        self.stack.close()

    def figures(self):
        return sorted(os.path.relpath(f, self.user) for f in glob.glob(os.path.join(self.user, "figures", "**", "*.dump"), recursive=True))

    # Library.
    def grid_to(self, element):
        """Moves focus on the library's 3x3 element grid to the card whose text starts with element."""
        texts = [i["text"] for i in self.m.items()]
        for _ in range(6):
            cur = next((i for i, t in enumerate(texts) if t == self.m.state()["focus_text"]), -1)
            want = next(i for i, t in enumerate(texts) if t.startswith(element))
            if cur == want:
                return
            if cur < 0:
                raise AssertionError(f"focus {self.m.state()} is not on the grid {texts}")
            k = "down" if want // 3 > cur // 3 else "up" if want // 3 < cur // 3 else "right" if want > cur else "left"
            self.m.press(k, wait=20)
        raise AssertionError(f"grid card {element!r} not reached")

    def carousel_pick(self, element, figure):
        self.grid_to(element)
        self.m.expect("a", CAROUSEL_PAGE)
        self.m.seek(figure, ("right",), 12, exact=False)
        self.m.expect("a", GRID_PAGE)

    def centre(self):
        return next((i["text"] for i in self.m.items() if i["key"] == "Sky2CollectionMenu_ItemTotal"), None)

    def to_play(self):
        """Closes menus with B (and Start on the pause menu) until none is open."""
        for _ in range(5):
            page = self.m.state()["page"]
            if page in IN_PLAY:
                return
            self.m.press("start" if page == PAUSE_PAGE else "b", wait=60)
        raise AssertionError(f"menus did not close: {self.m.state()}")

    def pause_item(self, text, page):
        if self.m.state()["page"] != PAUSE_PAGE:
            self.m.expect("start", PAUSE_PAGE, wait=90)
        self.m.seek(text, ("right", "left"), 8)
        return self.m.expect("a", page, wait=90)

    # Player.
    def player(self):
        lst = self.ctl.u32(self.ctl.u32(common.ACTOR_SETS_ROOT) + 0x1C)
        players = common._list_items(self.ctl, lst)
        return players[0] if players else 0

    def walk(self, frames):
        """Holds the stick forward and returns how far the player moved."""
        p0 = common.player_position(self.ctl)
        self.ctl.cmd(f"input ly=1.0 {frames}")
        self.h.wait(frames + 5)
        p1 = common.player_position(self.ctl)
        return math.dist(p0, p1) if p0 and p1 else 0.0


def clock_actor(ctl):
    """Address of the CutsceneHandler actor, whose +0xB4 is the level script clock (game seconds)."""
    table = ctl.u32(common.ACTOR_SETS_ROOT) + 0x1C
    for i in range(4):
        for a in common._list_items(ctl, ctl.u32(table + 4 * i)):
            if common._cstr(ctl, ctl.u32(a + common.ACTOR_NAME)) == "CutsceneHandler":
                return a
    raise AssertionError("no CutsceneHandler actor")


def speed(samples):
    """Least-squares slope of distance from the first sample against game seconds."""
    t = [c for c, _ in samples]
    d = [math.dist(samples[0][1], p) for _, p in samples]
    mt, md = sum(t) / len(t), sum(d) / len(d)
    den = sum((x - mt) ** 2 for x in t)
    return sum((x - mt) * (y - md) for x, y in zip(t, d)) / den if den else 0.0


def walk_speed(s, rate, reps=2):
    """Walk speed in units per game second at a frame rate limit, from the spawn point, and the FPS."""
    ctl = s.ctl
    ctl.cmd(f"set frame_rate_limit {rate}")
    s.h.sleep(2)
    f0, t0 = s.h.poll()["frame"], time.time()
    s.h.sleep(2)
    fps = (s.h.poll()["frame"] - f0) / (time.time() - t0)
    clk, out = clock_actor(ctl), []
    for _ in range(reps):
        pl = s.player()
        ctl.cmd(f"poke {pl + common.ACTOR_POS:x} " + struct.pack(">3f", SPAWN[0], SPAWN[1] + 0.3, SPAWN[2]).hex())
        s.h.sleep(1.2)
        ctl.cmd(f"input ly=1.0 {int(1.6 * max(30, min(rate, fps * 1.2)))}")
        samples, end = [], time.time() + 1.4
        while time.time() < end:
            c = struct.unpack(">f", ctl.peek(clk + common.ACTOR_SCRIPT_TIMER, 4))[0]
            samples.append((c, common.player_position(ctl)))
            time.sleep(0.01)
        ctl.cmd("input none")
        c0 = samples[0][0]
        # Skip the first 0.3 game seconds (speeding up) and stop before the hold ends.
        out.append(speed([x for x in samples if c0 + 0.3 <= x[0] <= c0 + 1.1]))
        s.h.sleep(0.5)
    return sum(out) / len(out), fps


# Steps. Each returns a detail string or raises (AssertionError, health.Unhealthy).
def step_boot(s):
    st = s.m.title_menu()
    return f"title menu at frame {s.h.poll()['frame']}, focus {st['focus_text']!r}"


def step_new_save(s):
    s.m.seek("Story", ("left",), 4)
    s.m.expect("a", "Choose_Save_Game_Slot_Title")
    s.m.seek("SG_Slot_(1)", ("up",), 4)
    s.m.expect("a", "UI_Difficulty_Title")
    s.m.press("a", wait=60)
    end = time.time() + s.a.load_wait
    while time.time() < end:  # A skips the opening movie and moves the level intro on
        if s.m.state()["page"] == GRID_PAGE:
            return f"library open at the portal prompt, frame {s.h.poll()['frame']}"
        s.ctl.cmd("input a 6")
        s.h.sleep(8)
    raise AssertionError(f"no figure library at the portal prompt after {s.a.load_wait:.0f} s: {s.m.state()}")


def step_pick(s):
    end = time.time() + 20
    while s.m.state()["page"] != GRID_PAGE or not s.m.state()["focus_text"]:  # the grid takes focus a few s after it shows
        if time.time() > end:
            raise AssertionError(f"library not open: {s.m.state()}")
        s.h.sleep(1)
    s.carousel_pick("Fire", "Eruptor")
    s.m.expect("b", "PortalPrompt_AtoJoin", wait=90)
    s.h.sleep(8)
    d = s.walk(45)
    if d < 1:
        raise AssertionError(f"player moved {d:.2f} after the pick")
    return f"Eruptor picked, walked {d:.1f}"


def step_info(s):
    s.to_play()
    s.m.expect("back", INFO_PAGE, wait=90)
    opened = []
    for key in [i["key"] for i in s.m.items()]:
        s.m.seek(key)
        st = s.m.press("a", wait=60)
        if st["page"] == INFO_PAGE:
            raise AssertionError(f"A on {key} did not open a page")
        s.shot(f"info_{key.split('_')[-1].lower()}")
        s.m.expect("b", INFO_PAGE)
        opened.append(f"{key.split('_')[-1]}>{st['page']}")
    s.m.press("b", wait=60)
    s.to_play()
    return ", ".join(opened)


def step_swap(s):
    s.to_play()
    s.pause_item("Skylanders", GRID_PAGE)
    before = s.centre()
    s.carousel_pick("Magic", "Spyro")
    after = s.centre()
    s.to_play()
    s.h.sleep(6)
    d = s.walk(45)
    if after != "Spyro" or d < 1:
        raise AssertionError(f"portal card {before!r} -> {after!r}, walked {d:.2f}")
    return f"portal card {before!r} -> {after!r}, walked {d:.1f}"


def step_walk_speed(s):
    s.to_play()
    v30, f30 = walk_speed(s, 30)
    vhi, fhi = walk_speed(s, s.a.high_fps)
    s.ctl.cmd("set frame_rate_limit 0")
    detail = f"30 FPS: {v30:.2f}/s at {f30:.0f} FPS; {s.a.high_fps} FPS: {vhi:.2f}/s at {fhi:.0f} FPS ({vhi / v30 - 1:+.0%})"
    if v30 < 1 or vhi < 0.9 * v30:
        raise AssertionError(detail)
    return detail


def step_create(s):
    s.to_play()
    files = s.figures()
    s.pause_item("Create a Skylander", GRID_PAGE)
    if s.centre() != "Create a Skylander":
        raise AssertionError(f"Create opened the grid with centre {s.centre()!r}")
    s.grid_to("Earth")
    s.m.expect("a", CAROUSEL_PAGE)
    name = s.m.state()["focus_text"].lstrip("0")
    s.m.expect("a", GRID_PAGE)
    s.to_play()
    s.h.sleep(6)
    new = sorted(set(s.figures()) - set(files))
    d = s.walk(45)
    if not new or d < 1:
        raise AssertionError(f"created {name}: new files {new}, walked {d:.2f}")
    return f"created {name} ({', '.join(new)}), walked {d:.1f}"


def step_settings(s):
    s.to_play()
    s.pause_item("Settings", SETTINGS_PAGE)
    top = s.m.items()
    seen = []

    def visit(item, parent_items):
        s.m.seek(item["key"] if item["text"] == "" else item["text"])
        st = s.m.press("a", wait=60)
        items = s.m.items()
        if items == parent_items:
            raise AssertionError(f"A on {item['text']!r} did not open its page")
        s.shot("settings_" + item["text"].lower().replace(" ", "_"))
        seen.append(item["text"])
        return st, items

    for it in top:
        _, items = visit(it, top)
        if it["text"] == "PC Settings":
            for sub in items:
                visit(sub, items)
                s.m.press("b", wait=60)
                if s.m.items() != items:
                    raise AssertionError(f"B on PC Settings > {sub['text']} did not go back")
        s.m.press("b", wait=60)
        if s.m.state()["page"] != SETTINGS_PAGE:
            raise AssertionError(f"B on {it['text']} did not go back to Settings: {s.m.state()}")
    return "opened and closed " + ", ".join(seen)


def step_play(s):
    s.m.press("b", wait=60)
    if s.m.state()["page"] == PAUSE_PAGE:
        s.m.press("start", wait=60)
    if s.m.state()["page"] not in IN_PLAY:
        raise AssertionError(f"menus still open: {s.m.state()}")
    f0 = s.h.poll()["frame"]
    d = s.walk(60)
    s.h.sleep(5)
    if d < 1:
        raise AssertionError(f"player moved {d:.2f}")
    return f"in play, walked {d:.1f}, {s.h.poll()['frame'] - f0} frames"


# (name, function, needs a game booted to the title rather than one in play)
STEPS = [("boot to title", step_boot, True), ("new save to Level 213", step_new_save, True),
         ("library pick", step_pick, False), ("Skylander Info pages", step_info, False),
         ("swap figure", step_swap, False), ("walk speed after swap", step_walk_speed, False),
         ("create figure", step_create, False), ("settings pages", step_settings, False),
         ("back to play", step_play, False)]


def recover(a, n, cur):
    """A fresh game in Level 213 with Eruptor picked from the library, for the steps after a failure.
    cur[0] holds it as soon as it starts, so a failed recovery is still closed."""
    s = cur[0] = Session(a, f"recover{n}")
    end = time.time() + a.load_wait
    while s.m.state()["page"] != GRID_PAGE:
        if time.time() > end:
            raise health.Unhealthy(f"recovery: no library at the prompt: {s.m.state()}")
        s.h.sleep(3)
    s.h.sleep(2)
    step_pick(s)
    return s


def make_figures(path):
    """Spyro from out/figure.src.dump and a blank Eruptor: two figures in two elements."""
    common.fresh_dir(path)
    shutil.copyfile(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(path, "spyro.dump"))
    open(os.path.join(path, "eruptor.dump"), "wb").write(blank_figure.blank(9))
    return path


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", default=common.BIN)
    ap.add_argument("--figures", help="folder of figure dumps for the library (default: Spyro and Eruptor)")
    ap.add_argument("--out", default=os.path.join(common.ROOT, "out/smoke", time.strftime("%Y%m%d-%H%M%S")))
    ap.add_argument("--only", help="comma list of step numbers to run (1-based); recovery covers the rest")
    ap.add_argument("--av-limit", type=int, default=50, help="access violations that fail a step")
    ap.add_argument("--stall", type=float, default=25, help="seconds without a new frame that fail a step")
    ap.add_argument("--high-fps", type=int, default=120)
    ap.add_argument("--load-wait", type=float, default=240, help="seconds to reach the portal prompt")
    argv = sys.argv[1:]
    cut = argv.index("--") if "--" in argv else len(argv)
    a = ap.parse_args(argv[:cut])
    a.game_args = argv[cut + 1:]
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    a.figures = a.figures or make_figures(os.path.join(a.out, "figures"))
    only = {int(x) for x in a.only.split(",")} if a.only else None

    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so the finally below stops the game
    results, cur = [], [None]
    try:
        run_steps(a, only, results, cur)
    finally:
        if cur[0]:
            cur[0].close()
    print(f"\n{'step':<26} result  time   AVs")
    for r in results:
        print(f"{r['step']:>2} {r['name']:<23} {r['result']:<6} {r['seconds']:>4}s {r['avs']:>6}")
    fails = sum(r["result"] == "FAIL" for r in results)
    print(f"{'FAIL' if fails else 'PASS'}: {fails} of {len(results)} steps failed; {a.out}")
    sys.exit(1 if fails else 0)



def run_steps(a, only, results, cur):
    """Runs the steps; cur[0] holds the open Session, so main can close it on any exit."""
    recoveries, s = 0, None
    for n, (name, fn, title) in enumerate(STEPS, 1):
        if only and n not in only:
            continue
        r = {"step": n, "name": name, "result": "PASS", "detail": "", "seconds": 0, "avs": 0}
        t0 = time.time()
        try:
            if s is None:
                if title:
                    s = cur[0] = Session(a, "main", common.front_end_rom())
                else:
                    recoveries += 1
                    r["detail"] = f"(recovery game {recoveries}) "
                    s = recover(a, recoveries, cur)
            av0 = s.h.avs
            r["detail"] += fn(s)
            s.shot(f"{n:02d}_{fn.__name__[5:]}")
            r["avs"] = s.h.avs - av0
        except Exception as e:  # noqa: BLE001 - every failure is a FAIL row, the run goes on
            r["result"], r["detail"] = "FAIL", r["detail"] + f"{type(e).__name__}: {e}"
            s = cur[0]
            if s:
                r["avs"] = s.h.avs
                r["log"] = s.h.dump(s.dir, f"{n:02d}_fail")
                # A hang needs a new game; so does a front-end step, which left the game somewhere unknown.
                keep = not title and fn is not step_pick and not isinstance(e, health.Unhealthy)
                try:
                    if keep:
                        s.to_play()
                        s.h.poll()
                except Exception:  # noqa: BLE001
                    keep = False
                if not keep:
                    s.close()
                    s = cur[0] = None
        r["seconds"] = round(time.time() - t0)
        results.append(r)
        print(f"{n:>2} {r['result']:4} {r['seconds']:>4}s AV {r['avs']:>6}  {name}: {r['detail']}", flush=True)
        json.dump(results, open(os.path.join(a.out, "results.json"), "w"), indent=1)


def selftest():
    # speed(): 2 units per game second along a line, whatever the sample spacing.
    assert abs(speed([(t, (2 * t, 0, 0)) for t in (0, 0.1, 0.35, 0.5, 1.0)]) - 2) < 1e-9
    assert speed([(1.0, (0, 0, 0))]) == 0.0
    print("ok")


if __name__ == "__main__":
    selftest() if sys.argv[1:] == ["--selftest"] else main()
