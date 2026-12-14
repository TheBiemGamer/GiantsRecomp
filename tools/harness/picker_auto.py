# The portal prompt opens the element grid by itself (portal_open_figures); A picks the first file, B closes, play.
g = boot(run, extra, 330, figures=os.environ.get("PICKER_FIGURES"))
m = Mem(g)
t0 = time.time()
res = []
def say(s):
    s = f"{time.time()-t0:6.1f}s {s}"
    print(s, flush=True); res.append(s)
def page():
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    d = m.path(root, ["current menu", "menu def"])
    return m.text(m.path(d, ["title"])) or m.name(m.path(d, ["title"])), root
def focus(root):
    return m.text(m.path(root, ["input scratch", "selection cur", "item def", "title"]))
last = None; step = 0; prompt_t = None
while time.time() - t0 < 310:
    time.sleep(0.5)
    title, root = page()
    if title != last:
        say(f"page '{title}' focus '{focus(root)}'"); last = title
    if step == 0 and title in ("PortalPrompt_AtoJoin", "< Join Game"):
        prompt_t = time.time(); step = 1; png(g, out, "01_prompt")
    elif step == 1 and title == "skylanders":
        say(f"grid by itself {time.time()-prompt_t:.1f}s after the prompt"); time.sleep(1.5)
        png(g, out, "02_grid_auto"); step = 2
        g.cmd("input a 6"); time.sleep(2.5)
    elif step == 2 and title == "My Skylanders":
        png(g, out, "03_carousel"); say(f"carousel focus '{focus(root)}'")
        g.cmd("input a 6"); time.sleep(2.5); step = 3
    elif step == 3:
        png(g, out, "04_after_pick"); say(f"after pick '{title}'")
        g.cmd("input b 6"); time.sleep(3); step = 4
    elif step == 4:
        png(g, out, "05_after_b"); say(f"after B '{title}'")
        time.sleep(10); png(g, out, "06_play"); say(f"10 s later '{page()[0]}'")
        time.sleep(10); png(g, out, "07_play_more"); say(f"20 s later '{page()[0]}'"); step = 6; break
    if step == 1 and time.time() - prompt_t > 25:
        png(g, out, "02_no_grid"); say("grid did not open"); break
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
