# picker_game.py script: at the portal prompt presses Start and dumps the "Game Paused" page def to out/picker/<run>/pause.txt.
exec(open(os.path.join(ROOT, "tools/harness/picker_probe.py")).read().split("t0 = time.time()")[0])
t0 = time.time()
while time.time() - t0 < 250:
    time.sleep(2)
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    if m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
time.sleep(4)
g.cmd("input start 8")
time.sleep(3)
lines = []
d = m.path(root, ["current menu", "menu def"])
dump(d, 4, "", lines, set())
lines.append("focus: " + m.text(m.path(root, ["input scratch", "selection cur", "item def", "title"])))
open(os.path.join(out, "pause.txt"), "w").write("\n".join(lines) + "\n")
png(g, out, "pause")
g.close()
