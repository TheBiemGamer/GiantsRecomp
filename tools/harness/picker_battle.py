# Battle level, no figure: player 1's prompt opens the element grid by itself; pick; player 2's prompt stays the game's.
g = boot(run, [*extra, "--harness_pad2"], 330, rom=os.environ.get("PICKER_ROM"), figures=os.environ.get("PICKER_FIGURES"))
m = Mem(g)
t0 = time.time(); res = []
def say(s):
    s = f"{time.time()-t0:6.1f}s {s}"; print(s, flush=True); res.append(s)
def page():
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    d = m.path(root, ["current menu", "menu def"])
    return m.text(m.path(d, ["title"])) or m.name(m.path(d, ["title"])), root
last = None; step = 0; t_prompt = None
while time.time() - t0 < 300:
    time.sleep(0.5)
    title, root = page()
    if title != last:
        say(f"page '{title}'"); last = title
    if step == 0 and title in ("PortalPrompt_AtoJoin", "< Join Game"):
        t_prompt = time.time(); step = 1; png(g, out, "b01_prompt")
    elif step == 1 and title in ("skylanders", "Sky2CollectionMenu_Title"):
        say(f"grid by itself {time.time()-t_prompt:.1f}s after the battle prompt"); time.sleep(1.5)
        png(g, out, "b02_grid_auto"); g.cmd("input a 6"); time.sleep(2.5); step = 2
    elif step == 2 and title in ("My Skylanders", "Sky2CollectionMenu_TitleAll"):
        png(g, out, "b03_carousel"); g.cmd("input a 6"); time.sleep(2.5); step = 3
    elif step == 3:
        png(g, out, "b04_after_pick"); g.cmd("input b 6"); time.sleep(4); step = 4
    elif step == 4:
        time.sleep(4); png(g, out, "b05_after_b"); say(f"after B '{page()[0]}'")
        g.cmd("input a 6"); time.sleep(4); png(g, out, "b06_after_a"); say(f"after A '{page()[0]}'")
        time.sleep(6); png(g, out, "b07_later"); say(f"later '{page()[0]}'"); step = 5
    elif step == 5:
        # Player 2's prompt keeps the game's own screen: no grid opens by itself.
        time.sleep(15); png(g, out, "b08_p2_prompt"); say(f"P2 prompt after 15 s '{page()[0]}'"); break
    if step == 1 and time.time() - t_prompt > 25:
        png(g, out, "b02_no_grid"); say("grid did not open"); break
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
