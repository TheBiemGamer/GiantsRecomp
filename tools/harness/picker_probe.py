# picker_game.py script: waits for the portal prompt page, then dumps it (out/picker/<run>/prompt.txt).
g = boot(run, extra, 400, figures=os.environ.get("PICKER_FIGURES"))
m = Mem(g)


def dump(o, depth, ind, lines, seen):
    if not o:
        return
    vt = m.u(o)
    kind = {0x820E1038: "struct", 0x820DF750: "ref", 0x820DF2A8: "set", 0x820DF500: "val", 0x820DD548: "str"}.get(vt, f"{vt:08X}")
    line = f"{ind}{o:08X} {kind} '{m.name(o)}'"
    if kind == "val":
        line += f" = {m.u(o + 0x20):08X}"
    elif kind == "str":
        line += f" '{m.text(o)}'"
    elif kind == "set":
        line += f" count {len(m.set_items(o))}"
    elif vt == 0x820E06E8:
        import struct
        line += " = " + " ".join(f"{struct.unpack('>f', struct.pack('>I', m.u(o + 0x20 + 4 * k)))[0]:g}" for k in range(4))
    lines.append(line)
    if depth <= 0 or o in seen:
        return
    seen.add(o)
    if kind == "struct":
        for x in reversed(m.members(o)):
            dump(x, depth - 1, ind + "  ", lines, seen)
    elif kind == "ref":
        dump(m.target(o), depth - 1, ind + "  ", lines, seen)
    elif kind == "set":
        for x in m.set_items(o)[:16]:
            dump(x, depth - 1, ind + "  ", lines, seen)


t0 = time.time()
last = None
seen_prompt = 0
while time.time() - t0 < 330:
    time.sleep(2)
    root = log_root(run, r"game_ui: menu control data \w+ -> (\w+)")
    cur = m.path(root, ["current menu"])
    title = m.name(m.path(cur, ["menu def", "title"]))
    if title != last:
        print(f"{time.time() - t0:6.1f}s current menu {cur:08X} '{title}'", flush=True)
        last = title
    if title == "PortalPrompt_AtoJoin":
        seen_prompt += 1
        if seen_prompt == 3:
            png(g, out, "prompt")
            lines = []
            dump(cur, int(os.environ.get("PICKER_DEPTH", "5")), "", lines, set())
            lines.append("---- current menus")
            for p in m.set_items(m.member(root, "current menus")):
                lines.append(f"{p:08X} '{m.name(m.path(p, ['menu def', 'title']))}'")
            for setname in ("menu page definitions", "permanent menu page definitions"):
                lines.append(f"---- {setname}")
                for p in m.set_items(m.member(root, setname)):
                    opts = m.set_items(m.member(p, "menu options"))
                    lines.append(f"{p:08X} '{m.name(m.path(p, ['title']))}' items {len(opts)}: "
                                 + ", ".join(m.name(m.path(o, ['title'])) for o in opts[:8]))
            open(os.path.join(out, "prompt.txt"), "w").write("\n".join(lines) + "\n")
            print(f"dumped {len(lines)} lines", flush=True)
            break
g.close()
