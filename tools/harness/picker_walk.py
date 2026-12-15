# picker_game.py script: in Level 213, picks a figure from the pause-menu library (Collection look), walks,
# swaps to other figures through the library and walks again, then attacks and walks again. Prints walk
# speeds; shots and result.txt go to out/picker/<run>/. PICKER_WALK=Magic,Tech,Life sets the elements picked
# in order (one figure each in PICKER_FIGURES); PICKER_STICK=0.5 walks with the stick half way.
import math, struct
_boot = boot
boot = lambda run, extra, exit_after, **k: _boot(run, extra, 100000, **k)  # harness seconds count 30 Hz frames
exec(open(os.path.join(ROOT, "tools/harness/picker_look.py")).read().split("\nt0 = time.time()\n")[0])


def player_pos():
    lst = m.u(m.u(0x82671848) + 0x1C)
    if not m.u(lst + 8):
        return None
    return struct.unpack(">3f", g.peek(m.u(m.u(lst + 0x14)) + 0x3C, 12))


def walks(tag, n=4):
    for i in range(n):
        v = float(os.environ.get("PICKER_STICK", "1"))  # stick deflection
        d = f"ly={v if i % 2 == 0 else -v}"
        a, f0, t0 = player_pos(), g.cmd("status")["frame"], time.monotonic()
        g.cmd(f"input {d}"); time.sleep(1.0)
        b, f1, t1 = player_pos(), g.cmd("status")["frame"], time.monotonic()
        g.cmd("input none"); time.sleep(0.8)
        sp = math.dist((a[0], a[2]), (b[0], b[2])) / (t1 - t0) if a and b else float("nan")
        say(f"{tag} walk {d}: {sp:.2f} m/s at {(f1 - f0) / (t1 - t0):.0f} FPS")


t0 = time.time()
while time.time() - t0 < 300:
    time.sleep(2)
    ref, root = refs()
    if root and m.name(m.path(root, ["current menu", "menu def", "title"])) == "PortalPrompt_AtoJoin":
        break
state(f"{time.time() - t0:.0f}s prompt")
time.sleep(3)
for n, element in enumerate(os.environ.get("PICKER_WALK", "Magic,Tech").split(",")):
    open_grid()
    pick(element, "")
    press("b", 4)
    for _ in range(10):  # "visiting from another adventure" asks before an older figure plays
        time.sleep(3)
        if page()[0].startswith("This Skylander is visiting"):
            press("a", 3)
    time.sleep(10)
    state(f"playing {element}")
    shot(f"play_{element.lower()}")
    walks(f"{n}:{element}")
g.cmd("input x 6"); time.sleep(2)
walks("after attack")
shot("end")
open(os.path.join(out, "result.txt"), "w").write("\n".join(res) + "\n")
g.cmd("quit")
