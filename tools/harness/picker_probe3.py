# picker_game.py script: at the portal prompt, reads each menu controller's selection, then presses Start.
exec(open(os.path.join(ROOT, "tools/harness/picker_probe.py")).read().split("t0 = time.time()")[0])
t0 = time.time()
while time.time() - t0 < 250:
    time.sleep(2)
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    if m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
time.sleep(5)


def state(tag):
    sel = [m.text(m.path(c, ["selection cur", "item def", "title"])) for c in m.set_items(m.member(root, "input controllers"))]
    t = m.name(m.path(root, ["current menu", "menu def", "title"]))
    print(f"{tag}: menu '{t}' selections {sel} menus {len(m.set_items(m.member(root, 'current menus')))}", flush=True)


state("prompt")
for b in ("a", "start"):
    g.cmd(f"input {b} 8")
    time.sleep(3)
    state(f"after {b}")
    png(g, out, f"after_{b}")
g.close()
