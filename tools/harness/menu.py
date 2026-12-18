"""Menu helpers for a running game: read the open menu page and its items, press buttons, and walk
to the pages UI checks need (pause menu, Settings > General, Settings > Graphics). Standard library only.

`ctl` is a common.Ctl (or anything with cmd()); `log` is the run's --log_file, where game_ui logs the
address of the "menu control data" structure (UI2 report). Layouts from ui1_page.py and ui2_dump.py.
"""
import os
import re
import shutil
import struct
import time

VT_STRUCT, VT_REF, VT_SET = 0x820E1038, 0x820DF750, 0x820DF2A8
BUTTONS = {"a": "a", "b": "b", "x": "x", "y": "y", "start": "start", "back": "back",
           "left": "dleft", "right": "dright", "up": "dup", "down": "ddown"}
# The story save of the shared default user data folder (a slot 1 save past the opening).
STORY_SAVE = os.path.expanduser("~/.local/share/giantsrecomp/B13EBABEBABEBABE")


def seed_save(user_data_dir, source=STORY_SAVE):
    """Copies a save (a profile folder such as B13EBABEBABEBABE) into a run's --user_data_root."""
    dst = os.path.join(user_data_dir, os.path.basename(source.rstrip("/")))
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(source, dst)
    return dst


class Menu:
    def __init__(self, ctl, log):
        self.ctl, self.log, self._root = ctl, log, 0

    # Guest reads.
    def u32(self, a):
        if not a:
            return 0
        return struct.unpack(">I", bytes.fromhex(self.ctl.cmd(f"peek {a:x} 4")["hex"]))[0]

    def peek(self, a, n):
        return bytes.fromhex(self.ctl.cmd(f"peek {a:x} {n}")["hex"])

    def cstr(self, a):
        return self.peek(a, 96).split(b"\0")[0].decode("latin1") if a else ""

    def name(self, o):
        return self.cstr(self.u32(o + 8)) if o else ""

    def members(self, s):
        lst = self.u32(s + 0x18)
        n, arr = self.u32(lst + 8), self.u32(lst + 0x14)
        raw = self.peek(arr, 4 * n) if n else b""
        return [int.from_bytes(raw[i:i + 4], "big") for i in range(0, len(raw), 4)]

    def member(self, s, name):
        if not s or self.u32(s) != VT_STRUCT:
            return 0
        return next((m for m in self.members(s) if self.name(m) == name), 0)

    def target(self, o):
        """A reference's target; other objects as they are."""
        return self.u32(o + 0x1C) if o and self.u32(o) == VT_REF else o

    def get(self, s, *path):
        for p in path:
            s = self.target(self.member(s, p))
        return s

    def set_items(self, s):
        if not s or self.u32(s) != VT_SET:
            return []
        lst = self.u32(s + 0x18)
        n, arr = self.u32(lst + 8), self.u32(lst + 0x14)
        return [self.target(self.u32(arr + 4 * i)) for i in range(min(n, 64))]

    def root(self):
        if self._root and self.u32(self._root) == VT_STRUCT:
            return self._root
        for line in open(self.log, errors="replace") if self.log and os.path.exists(self.log) else []:
            m = re.search(r"game_ui: menu control data \w+ -> (\w+)", line)
            if m:
                self._root = int(m[1], 16)
        if self._root:
            return self._root
        return 0

    # Reading the open menu.
    def item_key(self, item_def):
        return self.name(self.get(item_def, "title"))

    def item_text(self, item_def):
        t = self.get(item_def, "title")
        raw = self.peek(self.u32(t + 0x18), 96) if t else b""
        return raw.decode("utf-16-be", "replace").split("\0")[0]

    def page_def(self):
        return self.get(self.root(), "current menu", "menu def")

    def state(self):
        """The open page's title key, the focused item's key and its text. Empty before a menu opens."""
        if not self.root():
            return {"page": "", "focus": "", "focus_text": ""}
        focus = self.get(self.root(), "input scratch", "selection cur", "item def")
        return {"page": self.item_key(self.page_def()), "focus": self.item_key(focus),
                "focus_text": self.item_text(focus)}

    def items(self):
        """Key and text of each item of the open page, in the page's order."""
        return [{"key": self.item_key(i), "text": self.item_text(i)}
                for i in self.set_items(self.member(self.page_def(), "menu options"))]

    # Input. Waits count guest frames, so a slow shared machine does not change the timing.
    def wait(self, frames, timeout=120):
        end = self.ctl.cmd("status")["frame"] + frames
        deadline = time.time() + timeout
        while self.ctl.cmd("status")["frame"] < end and time.time() < deadline:
            time.sleep(0.05)

    def press(self, button, wait=45, hold=4):
        # The hold counts pad reads, not frames: with logic_30hz_interp a 4-frame press at 120 FPS is one read.
        reads = self.ctl.cmd("status")["pad_reads"][0] + hold
        self.ctl.cmd(f"input {BUTTONS.get(button, button)} {hold}r")
        deadline = time.time() + 10
        while self.ctl.cmd("status")["pad_reads"][0] < reads and time.time() < deadline:
            time.sleep(0.02)
        self.wait(wait)
        return self.state()

    def focus(self, text, button, tries=10):
        """Presses button until the focused item's key or text contains text."""
        for _ in range(tries):
            s = self.state()
            if text in s["focus"] or text in s["focus_text"]:
                return s
            self.press(button, wait=30)
        raise RuntimeError(f"no item {text!r} reached with {button}: {self.state()}")

    def open(self, page, tries=6):
        """Presses A until the page with this title key is open."""
        for _ in range(tries):
            s = self.state()
            if s["page"] == page:
                return s
            self.press("a", wait=60)
        raise RuntimeError(f"page {page!r} did not open: {self.state()}")

    # Pages.
    def title_menu(self, tries=40):
        """From boot to the title screen's main menu (past the attract screen and the autosave note)."""
        for _ in range(tries):
            if self.state()["page"] == "Choose_Play_Title":
                return self.state()
            self.press("a", wait=50)
        raise RuntimeError(f"title menu not reached: {self.state()}")

    def story(self, slot=1):
        """From the title main menu into gameplay on a save slot (seed a save first, or a new game starts)."""
        self.focus("Story", "left", tries=4)
        self.open("Choose_Save_Game_Slot_Title")
        self.focus(f"SG_Slot_({slot})", "down", tries=4)
        return self.press("a", wait=60)

    def pause_menu(self, tries=30):
        """In gameplay: presses start until the pause menu is open. Start also skips opening scenes.
        Each press waits 120 frames, so a level still loading takes several tries."""
        for _ in range(tries):
            s = self.state()
            if "Paused" in s["page"] or "Paused" in s["focus"]:
                return s
            self.press("start", wait=120)
        raise RuntimeError(f"pause menu did not open: {self.state()}")

    def settings(self):
        """From the title main menu or the pause menu to the Settings page."""
        if self.state()["page"] != "Options_PlayMenu_Title":
            try:
                self.focus("UI_Paused_Options", "right", tries=6)
            except RuntimeError:
                self.focus("UI_Paused_Options", "down", tries=8)
        return self.open("Options_PlayMenu_Title")

    def general(self):
        """Settings > General, from the title main menu or the pause menu."""
        self.settings()
        self.focus("Options_Item_General", "up", tries=8)
        return self.open("Options_Item_General")

    def graphics(self):
        """Settings > Graphics if the Settings page has that tile; otherwise present is False."""
        self.settings()
        tile = [i for i in self.items() if i["text"] == "Graphics"]
        if not tile:
            return {"present": False, "settings_items": self.items()}
        self.focus(tile[0]["text"], "down", tries=12)
        self.press("a", wait=60)
        return {"present": True, **self.state()}
