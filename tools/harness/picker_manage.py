# picker_game.py script for managing figures (FIG3): "On the portal" with an empty portal at the prompt;
# Eruptor on P1, play; its slot page restores a backup; Delete (Yes/No page) moves the file to
# Backups/Deleted; Spyro on P1; "Restore Eruptor" on the portal page brings the file back; Eruptor on P1
# again and 30 s of play. Shots, dumps and result.txt go to out/picker/<run>/ (PICKER_OUT_DIR overrides, e.g. out/fig3).
import glob, re
exec(open(os.path.join(ROOT, "tools/harness/picker_look.py")).read().split("\nt0 = time.time()\n")[0])
if os.environ.get("PICKER_OUT_DIR"):
    out = os.environ["PICKER_OUT_DIR"]
    os.makedirs(out, exist_ok=True)
UD = os.path.join(ROOT, "out", "userdata", run)


def files(sub):
    d = os.path.join(UD, sub)
    return sorted(os.path.relpath(f, d) for f in glob.glob(os.path.join(d, "**", "*.dump"), recursive=True))


def tree(what):
    say(f"{what}: figures {files('figures')} | deleted {files('Backups/Deleted')} | backups {files('Backups/Figures')}")


def open_portal_page():
    open_grid()
    card("On the portal")
    press("a", 3)
    state("portal page")


def slot_page(name):
    seek(text_starts(name), keys=("right",), n=8)
    press("a", 3)
    state(f"{name} slot page")


def close_all():
    """B until the menus are closed (a delete or restore resumes play by itself once "Game Paused" is back)."""
    for _ in range(4):
        if m.name(m.path(root, ["current menu", "menu def", "title"])) in ("", "PortalPrompt_AtoJoin"):
            break
        press("b", 3)
    time.sleep(2)
    state("closed")


def members(obj, label):
    lines = [f"{label} {obj:08X}"]
    for mm in m.members(obj):
        lines.append(f"  {m.name(mm)!r} vt {m.u(mm):08X} +20 {m.u(mm + 0x20):08X} -> {m.name(m.target(mm))!r}")
    res.extend(lines)
    open(os.path.join(out, "members.txt"), "a").write("\n".join(lines) + "\n")


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
state(f"{time.time() - t0:.0f}s prompt")
tree("start")
# The centre card with nothing on the portal must do nothing (it flooded access violations before FIG2).
open_grid()
card("On the portal")
press("a", 3)
state("On the portal, empty portal")
shot("empty_portal_card")
# Eruptor on P1; the game's first save makes its first backup.
pick("Fire", "Collection_MinionIcon_009")
press("b", 4)
play(15)
state("play with Eruptor")
tree("after play")
# Backups page: restore the newest backup.
open_portal_page()
shot("portal_page")
slot_page("P1")
shot("slot_page")
dump("slot_page")
seek(text_starts("Backups"), keys=("right",), n=4)
press("a", 3)
state("backups page")
shot("backups_page")
dump("backups_page")
press("a", 3)
state("after restore")
close_all()
play(8)
tree("after restore")
# Delete: the Yes/No page starts on No.
open_portal_page()
slot_page("P1")
seek(text_starts("Delete"), keys=("right",), n=4)
press("a", 3)
state("delete page")
shot("delete_confirm")
dump("delete_confirm")
seek(text_starts("Yes"), keys=("left", "right"), n=2)
shot("delete_yes_focus")
press("a", 3)
state("after Yes")
close_all()
time.sleep(4)
state("after delete")
shot("after_delete")
tree("after delete")
# Spyro on P1, then the portal page lists "Restore Eruptor".
open_grid()
shot("grid_after_delete")
pick("Magic", "Collection_MinionIcon_016")
press("b", 4)
play(8)
open_portal_page()
seek(text_starts("Restore"), keys=("right",), n=10)
state("restore focus")
shot("portal_page_restore")
dump("portal_page_restore")
press("a", 3)
state("after Restore")
close_all()
tree("after undelete")
# The restored Eruptor on P1 and 30 s of play.
open_grid()
shot("grid_after_undelete")
card("Fire")
press("a", 4)
seek(image_is("Collection_MinionIcon_009"), "input", ("right", "left"), 6)
state("Fire carousel, Eruptor")
shot("carousel_fire_badge")
it = focus_item()
members(it, "focused carousel item")
for e in m.set_items(m.member(it, "extra def data")):
    members(e, "  extra def data entry")
press("a", 3)
state("picked the restored Eruptor")
press("b", 4)
for i in range(3):
    time.sleep(8)
    g.cmd("input lx=0.0,ly=1.0 60")
    time.sleep(2)
    state(f"play {10 * (i + 1)}s")
    shot(f"play_{10 * (i + 1)}s")
tree("end")
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker" in line or "Portal:" in line:
            res.append("log: " + line.strip()[-260:])
res.append(f"access violations: {av}")
print(res[-1])
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
