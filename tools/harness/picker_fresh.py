# picker_game.py script for a fresh install (empty figures folder), played as a player with two pads. The
# prompt opens the element grid by itself for player 1; an element without figures shows its create carousel;
# A on a character makes the figure and resumes play. Then: the centre card names the figure; a carousel lists
# the figures and ends with "+ New Skylander"; B steps back one page and START resumes play from any page; Y on
# a figure opens its page (Delete > Yes moves the file to Backups/Deleted, the carousel then restores it); RB
# chooses player 2, whose new figure joins; the centre card's actions remove player 2's figure and the prompt
# stays a prompt; pad 2's START opens the grid for player 2 and pad 2 picks; "Player 2: Swap" on player 1's
# card chooses player 2. Each step prints CHECK PASS or CHECK FAIL. Shots, dumps and result.txt go to
# out/picker/<run>/ (PICKER_OUT_DIR overrides). Set PICKER_EXIT=900: the run takes about 10 minutes.
import glob, re, struct
exec(open(os.path.join(ROOT, "tools/harness/picker_create.py")).read().split("\nt0 = time.time()\n")[0])
OURS = ("Skylanders",)
UD = os.path.join(ROOT, "out", "userdata", run)


def where():
    return m.name(m.path(root, ["current menu", "menu def", "title"])) or page()[0]


def check(what, ok):
    say(f"CHECK {'PASS' if ok else 'FAIL'}: {what} (menu '{where()}' page '{page()[0]}')")
    return ok


def in_play():
    return page()[0] in ("< Join Game", "") and where() not in ("Game Paused", "Sky2CollectionMenu_Title",
                                                                "Sky2CollectionMenu_TitleAll")


def header():
    """The menu header's text (the framing control's title text sprite)."""
    fc = m.member(root, "framing control")
    fc = fc if m.u(fc) == 0x820E1038 else m.target(fc)  # a structure member, not a reference
    sprite = m.target(m.member(fc, "title text sprite"))
    return m.text(m.u(sprite + 0xD4)) if sprite else ""


def log_lines(pattern):
    logs = sorted(glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")), key=os.path.getmtime)
    return [mm for line in open(logs[-1], errors="replace") if (mm := re.search(pattern, line))] if logs else []


def card_text():
    """What the centre card shows, from the picker's log."""
    found = log_lines(r"centre card for player (\d): '(.*)'")
    return f"P{found[-1][1]} {found[-1][2]}" if found else ""


def options():
    return [m.text(m.path(o, ["title"])) for o in m.set_items(m.member(m.path(root, ["current menu", "menu def"]), "menu options"))]


def wait_play(secs=8):
    for _ in range(int(secs / 0.25)):
        if in_play():
            return True
        time.sleep(0.25)
    return in_play()


def wait_where(title, secs=8):
    for _ in range(int(secs / 0.25)):
        if where() == title:
            return True
        time.sleep(0.25)
    return where() == title


def open_library(pad="input"):
    """START opens the pause menu; its Skylanders item opens the grid."""
    for _ in range(2):
        if where() != "Game Paused":
            g.cmd(f"{pad} start 6")
            time.sleep(3)
        seek(lambda: focus() in OURS, pad, ("left", "right"), 8)
        g.cmd(f"{pad} a 6")
        if wait_page("Sky2CollectionMenu_Title") >= 0:
            break
    time.sleep(2)


def to_last(pad="input"):
    """Moves the carousel focus to its last item ("+ New Skylander")."""
    last = (m.set_items(m.member(m.path(root, ["current menu", "menu def"]), "menu options")) or [0])[-1]
    for _ in range(10):
        if focus_item() == last:
            return True
        g.cmd(f"{pad} right 6")
        time.sleep(0.8)
    return focus_item() == last


def create_in(element, image, pad="input"):
    """A on an element without figures shows its create carousel; A on the character makes it and plays."""
    card_in(GRID, element, pad)
    g.cmd(f"{pad} a 6")
    ok = wait_where("Sky2CollectionMenu_TitleAll", 6)
    time.sleep(1.5)
    check(f"{element} without figures shows its create carousel (header {header()!r})", ok and header().startswith("New "))
    shot(f"create_{element.lower()}")
    seek(image_is(image), pad, ("right", "left"), 8)
    g.cmd(f"{pad} a 6")
    check(f"A on {image} makes it and lands in play", wait_play())


def choose_in(element, image, pad="input"):
    card_in(GRID, element, pad)
    g.cmd(f"{pad} a 6")
    wait_where("Sky2CollectionMenu_TitleAll", 6)
    time.sleep(1.5)
    seek(image_is(image), pad, ("right", "left"), 6)
    shot(f"choose_{element.lower()}")
    g.cmd(f"{pad} a 6")
    check(f"A on {image} places it and lands in play", wait_play())


def deleted():
    return sorted(os.path.relpath(f, UD) for f in glob.glob(os.path.join(UD, "Backups", "Deleted", "**", "*.dump"), recursive=True))


t0 = time.time()
while time.time() - t0 < 220:
    time.sleep(2)
    ref, root = refs()
    if root and where() in ("PortalPrompt_AtoJoin", "Sky2CollectionMenu_Title"):
        break
state(f"{time.time() - t0:.0f}s prompt")
# 1. The prompt opens the grid by itself, for player 1, with no figure.
check("the prompt opens the grid", wait_page("Sky2CollectionMenu_Title", 10) >= 0)
time.sleep(2)
shot("grid_fresh")
check(f"the grid is for player 1 (header {header()!r})", header().startswith("Player 1"))
check(f"the centre card says there is no figure ({card_text()!r})", card_text() == "P1 No Skylander")
# 2. B shows the prompt; START opens the pause menu with one library item, first.
press("b", 4)
check("B on the grid shows the prompt", where() == "PortalPrompt_AtoJoin")
press("start", 3)
shot("pause_at_prompt")
check(f"the pause menu has one Skylanders item, focused ({page()[1]})",
      page()[1].count("Skylanders") == 1 and "Create a Skylander" not in page()[1] and focus() == "Skylanders")
press("a", 1)
check("A opens the grid", wait_page("Sky2CollectionMenu_Title", 6) >= 0)
time.sleep(1.5)
# 3. Fresh install: an element without figures goes straight to creating one.
create_in("Fire", "Collection_MinionIcon_105")
time.sleep(6)
shot("play_hot_dog")
# 4. The centre card names the figure.
open_library()
shot("grid_one")
check(f"the centre card shows Hot Dog ({card_text()!r})", card_text() == "P1 Hot Dog")
# 5. A carousel lists the figures, then "+ New Skylander", which shows the create carousel; B goes back one page.
card_in(GRID, "Fire")
press("a", 3)
time.sleep(1)
shot("carousel_fire")
check(f"the carousel is for player 1 (header {header()!r})", header() == "Fire - Player 1")
check(f"the carousel lists Hot Dog and + New Skylander ({options()})", len(options()) == 2)
to_last()
time.sleep(1.5)
shot("carousel_new")
press("a", 1)
ok = False
for _ in range(24):
    time.sleep(0.25)
    if where() == "Sky2CollectionMenu_TitleAll" and header().startswith("New Fire"):
        ok = True
        break
time.sleep(1.5)
check(f"+ New Skylander shows the create carousel (header {header()!r})", ok)
shot("create_from_new")
press("b", 3)
check("B on the create carousel goes back to the grid", where() == "Sky2CollectionMenu_Title")
press("b", 3)
check("B on the grid goes back to the pause menu", where() == "Game Paused")
press("start", 4)
check("START on the pause menu resumes play", wait_play())
# 6. START on a carousel resumes play.
open_library()
card_in(GRID, "Fire")
press("a", 3)
press("start", 1)
check("START on a carousel resumes play", wait_play())
# 7. Create replaces player 1's figure; choose picks the first back.
open_library()
create_in("Life", "Collection_MinionIcon_112")
time.sleep(8)
open_library()
choose_in("Fire", "Collection_MinionIcon_105")
time.sleep(8)
# 8. Y opens a figure's page; Delete asks; Yes moves the file and resumes play; the carousel restores it.
open_library()
card_in(GRID, "Life")
press("a", 3)
time.sleep(1)
press("y", 1)
check("Y on a figure opens its page", wait_page("Tree Rex", 6) >= 0)
time.sleep(1)
shot("figure_page")
check(f"the figure page has Rename and Delete ({options()})", options()[:2] == ["Rename", "Delete"])
seek(text_starts("Delete"), keys=("right",), n=3)
press("a", 3)
shot("delete_ask")
check(f"Delete asks, No focused (page {page()[0]!r}, focus {focus()!r})", page()[0] == "Delete Tree Rex?" and focus() == "No")
press("b", 3)
check("B on the question goes back to the figure page", page()[0] == "Tree Rex")
press("a", 3)
seek(text_starts("Yes"), keys=("left", "right"), n=2)
press("a", 1)
check("Yes moves the file and resumes play", wait_play())
check(f"the file is in Backups/Deleted ({deleted()})", any("Tree Rex" in f for f in deleted()))
open_library()
card_in(GRID, "Life")
press("a", 3)
time.sleep(1)
shot("carousel_deleted")
check(f"the Life carousel lists the deleted figure and + New Skylander ({options()})", len(options()) == 2)
press("a", 1)
check("A on the deleted figure restores it and lands in play", wait_play())
check(f"the file is back ({deleted()})", not any("Tree Rex" in f for f in deleted()))
time.sleep(8)
# 9. RB chooses player 2; its new figure goes to a free slot and player 2 joins.
open_library()
press("rb", 2)
shot("grid_player2")
check(f"RB chooses player 2 (header {header()!r})", header().startswith("Player 2"))
check(f"the centre card shows player 2 has none ({card_text()!r})", card_text() == "P2 No Skylander")
press("lb", 2)
check(f"LB chooses player 1 (header {header()!r})", header().startswith("Player 1"))
press("rb", 2)
create_in("Magic", "Collection_MinionIcon_016")
time.sleep(4)
shot("p2_added")
g.cmd("input2 a 6")
time.sleep(8)
shot("p2_joined")
# 10. Player 2's card: actions; Remove from portal resumes play.
open_library()
press("rb", 2)
check(f"player 2's card shows Spyro ({card_text()!r})", card_text() == "P2 Spyro")
card("On the portal")
press("a", 3)
shot("actions_p2")
check(f"A on the card opens its actions (page {page()[0]!r}, {options()})",
      page()[0] == "Spyro" and options()[1:] == ["Remove from portal", "Player 1: Swap"])
press("b", 3)
check("B on the actions goes back to the grid", where() == "Sky2CollectionMenu_Title")
press("a", 3)
seek(text_starts("Remove"), keys=("right", "left"), n=3)
press("a", 1)
check("Remove from portal resumes play", wait_play())
time.sleep(6)
shot("p2_removed")
# 11. After Remove the prompt stays a prompt; pad 2's START > Skylanders opens the grid for player 2.
time.sleep(2)
check("after Remove the prompt shows, not the grid", where() != "Sky2CollectionMenu_Title")
open_library("input2")
shot("p2_pad_grid")
check(f"pad 2 opens the grid for player 2 (header {header()!r})", header().startswith("Player 2"))
choose_in("Fire", "Collection_MinionIcon_105", "input2")
time.sleep(8)
shot("play_p2_hot_dog")
# 12. Player 1's card: "Player 2: Swap" goes back to the grid for player 2.
open_library()
check(f"player 1's card shows Tree Rex ({card_text()!r})", card_text() == "P1 Tree Rex")
card("On the portal")
press("a", 3)
shot("actions_p1")
check(f"player 1's actions ({options()})", options() == ["Rename", "Remove from portal", "Player 2: Swap"])
seek(text_starts("Player 2"), keys=("right",), n=3)
press("a", 3)
check(f"Player 2: Swap goes back to the grid for player 2 (header {header()!r})",
      where() == "Sky2CollectionMenu_Title" and header().startswith("Player 2"))
shot("grid_after_swap_choice")
press("start", 1)
check("START on the grid resumes play", wait_play())
av = 0
for f in glob.glob(os.path.join(ROOT, "out/build/rel/logs/*.log")):
    if os.path.getmtime(f) < T_START:
        continue
    for line in open(f, errors="replace"):
        if "access violation" in line.lower():
            av += 1
        elif "portal picker" in line and any(k in line for k in ("placed", "created", "centre", "WARN", "moved", "removed")):
            res.append("log: " + line.strip()[-260:])
check(f"no access violations ({av})", av == 0)
res.extend("file at the end: " + f for f in files())
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.close()
