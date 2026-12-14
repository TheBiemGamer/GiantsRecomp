#!/usr/bin/env python3
"""Front-end probe client: boots the recomp headless into the Title level and drives the control socket."""
import fcntl, json, os, socket, struct, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOCK = os.path.join(ROOT, "out", "ui1", "harness.sock")
LOCK = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "giants-recomp.lock")


def make_fe_rom():
    """out/fe/rom: a reflink copy of rom/ with startLevel="Title", so the game boots the front end.
    Symlinked folders break the game's case-insensitive path lookup, so the files are copied (copy-on-write)."""
    import re
    dst = os.path.join(ROOT, "out", "fe", "rom")
    if not os.path.isdir(dst):
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        subprocess.run(["cp", "-a", "--reflink=always", os.path.join(ROOT, "rom"), dst], check=True)
        xml = open(os.path.join(dst, "alchemy.xml")).read()
        os.unlink(os.path.join(dst, "alchemy.xml"))
        open(os.path.join(dst, "alchemy.xml"), "w").write(re.sub(r'startLevel = "[^"]*"', 'startLevel = "Title"', xml))
    return dst


class Game:
    def __init__(self, extra=(), exit_after=900, log="out/ui1/game.log"):
        # UI_LEVEL=1 boots rom/ as it is (Level 213, portal prompt) instead of the front end.
        rom = os.path.join(ROOT, "rom") if os.environ.get("UI_LEVEL") else make_fe_rom()
        self.slot = None
        if not os.environ.get("GAME_SLOT_HELD"):  # set when started under gamelock.sh
            # A functional slot; the old exclusive lock counted as a timing run and stalled other agents.
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import common
            self.slot = common.lock()
            self.slot.__enter__()
        if os.path.exists(SOCK):
            os.unlink(SOCK)
        env = dict(os.environ, SDL_VIDEODRIVER="x11",
                   LD_LIBRARY_PATH=os.path.join(ROOT, "thirdparty/rexglue-sdk/out/linux-amd64"))
        cmd = ["gamescope", "--backend", "headless", "-W", "1280", "-H", "720", "--",
               os.environ.get("GIANTS_BIN", os.path.join(ROOT, "out/build/rel/giantsrecompiled")), "--audio_mute", "--physical_input=false", "--portal_mode=software",
               "--game_data_root", rom, *([] if os.environ.get("UI_NO_SKIP_INTRO_FLAG") else ["--skip_intro=false"]),
               "--harness_socket", SOCK,
               "--user_data_root", os.path.join(ROOT, "out", "userdata", os.environ.get("UI_RUN_NAME", "ui_session")),
               "--harness_exit", str(exit_after), *extra]
        self.proc = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=open(os.path.join(ROOT, log), "w"),
                                     stderr=subprocess.STDOUT)
        for _ in range(600):
            if os.path.exists(SOCK):
                break
            time.sleep(0.1)
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(SOCK)
        self.f = self.s.makefile("rw")

    def cmd(self, line):
        self.f.write(line + "\n")
        self.f.flush()
        return json.loads(self.f.readline())

    def peek(self, addr, n):
        r = self.cmd(f"peek {addr:x} {n}")
        if not r.get("ok"):
            raise RuntimeError(r)
        return bytes.fromhex(r["hex"])

    def u32(self, addr):
        return struct.unpack(">I", self.peek(addr, 4))[0]

    def cstr(self, addr, n=96):
        b = self.peek(addr, n)
        return b.split(b"\0")[0].decode("latin1")

    def press(self, button, hold=6, wait=30):
        self.cmd(f"input {button} {hold}")
        self.cmd(f"step {hold + wait}")

    def close(self):
        try:
            self.cmd("quit")
        except Exception:
            pass
        try:
            self.proc.wait(20)
        except subprocess.TimeoutExpired:
            self.proc.kill()
        if self.slot:
            self.slot.__exit__(None, None, None)
