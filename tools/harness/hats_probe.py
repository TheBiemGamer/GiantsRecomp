# picker_game.py script: a figure joins at the prompt, plays, Back opens Skylander Info, A on an item.
# HATS_FIG=library (pick Fire > Eruptor in the figure library) | portal (figure already placed by
# --portal_figure; A joins). HATS_ITEMS: comma list of info items to open in turn (default HATS).
# HATS_FLOW=open (open and back out) | equip (browse, equip, back out, play 30 s).
# HATS_WATCH=<hex>: write-watch 8 bytes there from the prompt on; hits (with host callers) go to hits.txt and
# every heap word holding that address to holders.txt (at "picked" and "after B"). HATS_STOP_AFTER_B=1 ends there.
# Output in out/picker/<run>/.
import glob, re
os.environ.setdefault("PICKER_FLOW", "look")
exec(open(os.path.join(ROOT, "tools/harness/picker_look.py")).read().split("\nt0 = time.time()\n")[0])
T0 = time.time()


def avs():
    n = 0
    for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
        if os.path.getmtime(f) >= T0:
            n += sum(1 for l in open(f, errors="replace") if "access violation" in l.lower())
    return n


def cur():
    return m.name(m.path(root, ["current menu", "menu def", "title"]))


WATCH = os.environ.get("HATS_WATCH")  # hex guest address: write-watch 8 bytes there from the prompt on


def collect_hits(w):
    if not WATCH:
        return
    o = int(WATCH, 16)
    if m.u(o) == 0x820E0F50:
        say(f"  watched {o:08X}: name '{m.name(o)}' title '{m.name(m.path(o, ['title']))}' '{m.text(m.path(o, ['title']))}'")
    r = g.cmd("hits")
    with open(os.path.join(out, "hits.txt"), "a") as f:
        for h in r.get("hits", []):
            f.write(f"{w}\t{h['rip']}\t{h.get('callers','')}\t{h['addr']}\t{h['lr']}\t{h['sp']}\t{m.u(int(WATCH, 16)):08X}\t{m.u(int(WATCH, 16) + 4):08X}\n")


def holders(w):
    """Every word in the heap that equals the watched address, with the object around it."""
    if not WATCH:
        return
    want = bytes.fromhex(WATCH.rjust(8, "0"))
    found = []
    for a in range(0xB0000000, 0xC0000000, 0x10000):
        try:
            blk = g.peek(a, 0x10000)
        except RuntimeError:
            continue
        i = blk.find(want)
        while i >= 0:
            if i % 4 == 0:
                found.append(a + i)
            i = blk.find(want, i + 1)
    lines = []
    for h in found:
        ref = h - 0x18
        lines.append(f"{w}: {h:08X} obj {ref:08X} vt {m.u(ref):08X} name '{m.name(ref)}' rc {m.u(ref + 4):08X} "
                     f"words {' '.join(f'{m.u(ref + 4 * k):08X}' for k in range(10))}")
    with open(os.path.join(out, "holders.txt"), "a") as f:
        f.write("\n".join(lines) + "\n")
    say(f"  {len(found)} words hold {WATCH}")


def st(w):
    if w in ("picked", "after B"):
        holders(w)
    collect_hits(w)
    state(w)
    n = avs()
    say(f"  title '{cur()}' options {page()[1]} AV {n}")


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and cur() == "PortalPrompt_AtoJoin":
        break
st("prompt")
if WATCH:
    g.cmd("pause")
    say(f"watch {WATCH}: {g.cmd(f'watch {WATCH} 8')}")
    g.cmd("resume")
if os.environ.get("HATS_FIG", "library") == "library":
    open_grid()
    st("grid")
    pick("Fire", "Collection_MinionIcon_009")
    st("picked")
    press("b", 4)
    st("after B")
    if os.environ.get("HATS_STOP_AFTER_B"):
        g.close()
        raise SystemExit
else:
    press("a", 4)
play(15)
st("play")
for item in os.environ.get("HATS_ITEMS", "HATS").split(","):
    press("back", 5)
    st("info")
    want = ["STATS", "HATS", "UPGRADES", "QUESTS", "MANAGE"].index(item) + 1
    # The info page is a grid: STATS HATS / UPGRADES QUESTS / MANAGE.
    for k in {"HATS": ["right"], "UPGRADES": ["down"], "QUESTS": ["down", "right"], "MANAGE": ["down", "down"]}.get(item, []):
        press(k, 2)
    st(f"focus {item}")
    shot(f"info_{item.lower()}")
    press("a", 5)
    for _ in range(3):  # the focus text is unreliable, so check the page A opened: StatsMenu_Item_(0N)_...
        r = re.search(r"StatsMenu_Item_\(0(\d)\)", cur())
        if not r or int(r[1]) == want:
            break
        press("b", 3)
        for _ in range(abs(int(r[1]) - want)):
            press("down" if want > int(r[1]) else "up", 2)
        press("a", 5)
    st(f"opened {item}")
    shot(f"opened_{item.lower()}")
    dump(f"opened_{item.lower()}")
    if os.environ.get("HATS_FLOW", "open") == "equip" and item == "HATS":
        for i in range(3):
            press("right", 1.5)
            st(f"browse {i}")
            shot(f"browse_{i}")
        press("a", 4)
        st("equip")
        shot("equip")
    for _ in range(4):
        if cur() in ("", "PortalPrompt_AtoJoin"):
            break
        press("b", 3)
    st(f"closed {item}")
    shot(f"closed_{item.lower()}")
if os.environ.get("HATS_FLOW", "open") == "equip":
    for i in range(3):
        g.cmd("input lx=0.0,ly=1.0 120")
        time.sleep(10)
        shot(f"play_hat_{i}")
st("end")
say(f"access violations: {avs()}")
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
