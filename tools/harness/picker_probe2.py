# picker_game.py script: at the portal prompt, dumps the menu input state (out/picker/<run>/input.txt).
exec(open(os.path.join(ROOT, "tools/harness/picker_probe.py")).read().split("t0 = time.time()")[0].replace("g = boot", "g = boot", 1))
t0 = time.time()
while time.time() - t0 < 250:
    time.sleep(2)
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    cur = m.path(root, ["current menu"])
    if m.name(m.path(cur, ["menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
time.sleep(5)
lines = []
for name in ("input controllers", "items available", "items selected", "input scratch", "control disabled",
             "control disabled timer", "menu pause debounce state", "toggled portal", "menu stack"):
    dump(m.member(root, name), 3, "", lines, set())
dump(m.member(cur, "items"), 3, "", lines, set())
g.cmd("input a 6")
time.sleep(2)
lines.append("---- after A")
dump(m.member(root, "input scratch"), 2, "", lines, set())
dump(m.member(root, "current menu"), 1, "", lines, set())
open(os.path.join(out, "input.txt"), "w").write("\n".join(lines) + "\n")
print(len(lines), flush=True)
g.close()
