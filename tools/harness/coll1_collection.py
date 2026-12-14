#!/usr/bin/env python3
"""Walks the pause menu's Collections > Toys screens on a running gamectl run, dumps each page's items
(title key, text, image sprite) and saves shots. Usage: coll1_collection.py <run> <out dir>.
Start the run first: gamectl.py --run <run> start --seed-save --exit 540."""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gamectl  # noqa: E402
import menu  # noqa: E402

run, out = sys.argv[1], os.path.abspath(sys.argv[2])
os.makedirs(out, exist_ok=True)
report = {}


def sprite_of(m, holder):
    """Name and address of the sprite a sprite variable (or a sprite) holds."""
    s = m.u32(holder + 0x1C) if holder and m.u32(holder) == 0x820DF7C0 else holder
    return {"addr": hex(s), "name": m.name(s)} if s else None


def dump(m, tag):
    page = m.page_def()
    items = []
    for i in m.set_items(m.member(page, "menu options")):
        items.append({"key": m.item_key(i), "text": m.item_text(i), "def": hex(i),
                      "image": sprite_of(m, m.member(i, "image")),
                      "layout": [m.name(x) for x in m.set_items(m.member(i, "item layout macros"))],
                      "action": [m.name(x) for x in m.set_items(m.member(i, "button action macros"))]})
    page_info = {"state": m.state(), "page_def": hex(page),
                 "layout": [m.name(x) for x in m.set_items(m.member(page, "layout macros"))],
                 "extra": [m.name(x) or hex(x) for x in m.set_items(m.member(page, "extra def data"))],
                 "items": items}
    report[tag] = page_info
    return page_info


def shot(tag):
    # One socket client at a time: reuse the open connection, not gamectl.shot().
    ppm = os.path.join(out, "shot.ppm")
    ctl.cmd(f"shot {ppm} 1280", 60)
    gamectl.common.write_png(os.path.join(out, f"{tag}.png"), *gamectl.common.read_ppm(ppm))
    os.unlink(ppm)


with gamectl.connect(run) as ctl:
    m = menu.Menu(ctl, gamectl.paths(run)["log"])
    m.title_menu()
    m.story(1)
    m.pause_menu()
    dump(m, "0_pause"); shot("0_pause")
    m.focus("UI_Paused_Collection", "right", tries=8)
    m.open("UI_Paused_Collection")
    dump(m, "1_collections"); shot("1_collections")
    m.focus("UI_Collections_(1)_Toys", "left", tries=8)
    m.press("a", wait=60)
    for _ in range(20):  # the Toys page streams misc/UI_Collection_Champions first
        if m.state()["page"] == "Sky2CollectionMenu_Title":
            break
        m.wait(60)
    m.wait(60)
    dump(m, "2_elements"); shot("2_elements")
    m.press("a", wait=60)
    for _ in range(10):
        if m.state()["page"] == "Sky2CollectionMenu_TitleAll":
            break
        m.wait(60)
    m.wait(60)
    dump(m, "3_toys"); shot("3_toys")
    for n in range(1, 4):
        m.press("right", wait=30)
        report[f"3_toys_right{n}"] = m.state()
        shot(f"3_toys_right{n}")
    m.press("b", wait=60)
    m.press("down", wait=30); m.press("a", wait=90)  # a second element: the next row of the grid
    for _ in range(10):
        if m.state()["page"] == "Sky2CollectionMenu_TitleAll":
            break
        m.wait(60)
    dump(m, "4_toys_b"); shot("4_toys_b")
    sprites = [it["image"] for it in report["3_toys"]["items"] + report["4_toys_b"]["items"] if it["image"]]
    m.press("b", wait=60); m.press("b", wait=60); m.press("b", wait=60); m.press("b", wait=60)
    m.wait(240)
    report["5_closed"] = m.state()
    shot("5_closed")
    # Is the streamed icon archive still mapped after the screens close?
    report["5_sprites_after_close"] = [{**s, "now": m.name(int(s["addr"], 16))} for s in sprites[:6]]

json.dump(report, open(os.path.join(out, "report.json"), "w"), indent=1)
print(json.dumps({k: (v["state"] if isinstance(v, dict) and "state" in v else v) for k, v in report.items()}, indent=1))
