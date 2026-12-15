# Battle level, no figure: player 1's prompt opens the element grid by itself for player 1 (the header says so);
# pick; then player 2's prompt opens it for player 2, pad 2 drives it (Earth, then a pick), the copyright text
# is hidden while it is open, and A on player 2's pad starts the battle.
import glob
g = boot(run, [*extra, "--harness_pad2"], 330, rom=os.environ.get("PICKER_ROM"), figures=os.environ.get("PICKER_FIGURES"))
m = Mem(g)
t0 = time.time(); res = []


def say(s):
    s = f"{time.time()-t0:6.1f}s {s}"; print(s, flush=True); res.append(s)


def page():
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    d = m.path(root, ["current menu", "menu def"])
    return m.text(m.path(d, ["title"])) or m.name(m.path(d, ["title"]))


def wait(titles, secs):
    t = time.time()
    while time.time() - t < secs:
        if page() in titles:
            return True
        time.sleep(0.3)
    return False


def avs():
    n = 0
    for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
        if os.path.getmtime(f) >= t0:
            n += sum(1 for line in open(f, errors="replace") if "access violation" in line.lower())
    return n


def header():
    """The text of the menu header (framing control's title text sprite)."""
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    fc = m.member(root, "framing control")
    fc = fc if m.u(fc) == 0x820E1038 else m.target(fc)  # a structure member, not a reference
    sprite = m.target(m.member(fc, "title text sprite"))
    return m.text(m.u(sprite + 0xD4)) if sprite else ""


def focus():
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    return m.text(m.path(root, ["input scratch", "selection cur", "item def", "title"]))


def check(what, ok):
    say(f"CHECK {'PASS' if ok else 'FAIL'}: {what} (page '{page()}', AV {avs()})")


check("player 1's prompt opens the grid", wait(("skylanders",), 120))
time.sleep(1.5)
png(g, out, "b01_p1_grid")
check(f"the grid is for player 1 (header {header()!r})", header().startswith("Player 1"))
g.cmd("input a 6")
wait(("My Skylanders",), 10)
time.sleep(2)
png(g, out, "b02_p1_carousel")
check(f"the carousel is for player 1 (header {header()!r})", header().endswith("Player 1"))
g.cmd("input a 6")
time.sleep(4)
png(g, out, "b03_p1_picked")
time.sleep(4)
png(g, out, "b04_p1_prompt")
g.cmd("input a 6")  # "Player 1: Press A to use this Skylander"
check("player 2's prompt opens the grid", wait(("skylanders",), 20))
time.sleep(1.5)
png(g, out, "b05_p2_grid")
check(f"the grid is for player 2 (header {header()!r})", header().startswith("Player 2"))
# Pad 2 drives the grid at player 2's prompt.
before = focus()
g.cmd("input2 right 6")
time.sleep(1)
check(f"pad 2 moves the focus ({before!r} -> {focus()!r})", focus() != before)
g.cmd("input2 a 6")
check("pad 2 opens a carousel for player 2", wait(("My Skylanders",), 10))
time.sleep(1)
png(g, out, "b06_p2_carousel")
check(f"the carousel is for player 2 (header {header()!r})", header().endswith("Player 2"))
g.cmd("input2 a 6")
time.sleep(4)
png(g, out, "b07_p2_picked")
time.sleep(4)
png(g, out, "b08_p2_prompt")
g.cmd("input2 a 6")  # "Player 2: Press A to use this Skylander"
time.sleep(12)
png(g, out, "b09_battle")
check("the battle starts", page() == "")
time.sleep(8)
png(g, out, "b10_battle_later")
check("no access violations", avs() == 0)
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
