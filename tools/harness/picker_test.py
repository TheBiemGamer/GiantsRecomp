# picker_game.py script: waits for the portal picker, shoots it, then PICKER_ACTION=pick|back|none.
# Writes shots and result.txt to out/picker/<run>/.
action = os.environ.get("PICKER_ACTION", "pick")
g = boot(run, extra, 300, figures=os.environ.get("PICKER_FIGURES"))
m = Mem(g)
res = []


def say(s):
    print(s, flush=True)
    res.append(s)


def current():
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    page = m.path(root, ["current menu"])
    d = m.path(page, ["menu def"])
    opts = m.set_items(m.member(d, "menu options"))
    return root, page, m.name(m.path(d, ["title"])), [m.text(m.path(o, ["title"])) for o in opts]


def wait_for(pred, secs):
    t = time.time()
    while time.time() - t < secs:
        c = current()
        if pred(c):
            return c
        time.sleep(1)
    return None


def focused(root):
    return m.text(m.path(root, ["input scratch", "selection cur", "item def", "title"]))


t0 = time.time()
c = wait_for(lambda c: c[2] == "PortalPrompt_AtoJoin", 200)
say(f"{time.time() - t0:.0f}s prompt page: {c and (c[2], c[3])}")
time.sleep(4)
png(g, out, "0_prompt")
if action != "none":
    g.cmd("input a 6")
    time.sleep(3)
c = current()
say(f"page after A: {c[2]} items {c[3]} focus '{focused(c[0])}'")
png(g, out, "1_picker")
if action == "pick":
    g.cmd("input down 6")
    time.sleep(1.5)
    say(f"focus after down: '{focused(c[0])}'")
    png(g, out, "2_down")
    g.cmd("input a 6")
    time.sleep(3)
    say(f"after accept: {current()[2:]}")
    png(g, out, "3_after_accept")
    time.sleep(12)
    png(g, out, "4_reveal")
    time.sleep(20)
    say(f"later: {current()[2:]}")
    g.cmd("input lx=0.0,ly=1.0 60")
    time.sleep(3)
    png(g, out, "5_gameplay")
elif action == "back":
    g.cmd("input b 6")
    time.sleep(3)
    say(f"after back: {current()[2:]}")
    png(g, out, "2_after_back")
    time.sleep(10)
    say(f"later: {current()[2:]}")
    png(g, out, "3_later")
else:
    time.sleep(10)
    png(g, out, "2_later")
log = sorted(__import__("glob").glob(os.path.join(ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime)[-1]
for line in open(log, errors="replace"):
    if "portal picker" in line or "access violation" in line.lower() or "Portal:" in line:
        res.append("log: " + line.strip()[-200:])
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
