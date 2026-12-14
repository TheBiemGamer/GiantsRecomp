# Battle level, no figure: player 1's prompt opens the element grid by itself; pick; then player 2's prompt opens
# it too, player 2 picks from Earth, A on player 2's pad starts the battle.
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


def check(what, ok):
    say(f"CHECK {'PASS' if ok else 'FAIL'}: {what} (page '{page()}', AV {avs()})")


check("player 1's prompt opens the grid", wait(("skylanders",), 120))
time.sleep(1.5)
png(g, out, "b01_p1_grid")
g.cmd("input a 6")
wait(("My Skylanders",), 10)
time.sleep(2)
png(g, out, "b02_p1_carousel")
g.cmd("input a 6")
time.sleep(4)
png(g, out, "b03_p1_picked")
time.sleep(4)
png(g, out, "b04_p1_prompt")
g.cmd("input a 6")  # "Player 1: Press A to use this Skylander"
check("player 2's prompt opens the grid", wait(("skylanders",), 20))
time.sleep(1.5)
png(g, out, "b05_p2_grid")
# The grid takes pad 1's input, also for player 2.
g.cmd("input right 6")
time.sleep(1)
g.cmd("input a 6")
check("Earth carousel for player 2", wait(("My Skylanders",), 10))
time.sleep(1)
png(g, out, "b06_p2_carousel")
g.cmd("input a 6")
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
