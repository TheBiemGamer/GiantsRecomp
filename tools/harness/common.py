"""Shared helpers for harness scripts: game lock, headless launch, control socket, game state,
PNG files and pixel differences. Python standard library only.

Import it from a script in tools/harness/ with `import common`.
"""
import contextlib
import fcntl
import json
import os
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import time
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BIN = os.path.join(ROOT, "out/build/rel/giantsrecompiled")
LOCK = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "giants-recomp.lock")


def slot_count():
    """Functional game slots on this machine: GIANTS_GAME_SLOTS, else the number in
    ~/.config/giantsrecomp/game-slots, else 2. gamelock.sh reads the same."""
    v = os.environ.get("GIANTS_GAME_SLOTS")
    if not v:
        with contextlib.suppress(OSError):
            v = "".join(c for c in open(os.path.expanduser("~/.config/giantsrecomp/game-slots")).read(8) if c.isdigit())
    return int(v) if v else 2


@contextlib.contextmanager
def lock(timing=False):
    """Holds a game slot, as tools/harness/gamelock.sh does: up to slot_count() functional runs, or
    with timing=True one run alone (frame times, load times). Waits for a free slot. Every run
    appends its wait and hold time to the lock log (log_lock). With GAME_SLOT_HELD=1 the caller
    already holds the slot and this takes nothing."""
    if os.environ.get("GAME_SLOT_HELD") == "1":
        yield
        return
    files, asked, got = [], time.time(), None

    def take(suffix, mode):
        f = open(LOCK + suffix, "a")
        files.append(f)
        fcntl.flock(f, mode)
        return f

    try:
        if timing:
            # As gamelock.sh: wait for an idle machine without blocking anyone, then after
            # GAMELOCK_PATIENCE seconds hold the gate (shared, so queued timing runs share one drain).
            main = open(LOCK, "a")
            files.append(main)
            patience = float(os.environ.get("GAMELOCK_PATIENCE", 600))
            while True:
                try:
                    fcntl.flock(main, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    if time.time() - asked >= patience:
                        take(".gate", fcntl.LOCK_SH)
                        fcntl.flock(main, fcntl.LOCK_EX)
                        break
                    time.sleep(2)
        else:
            fcntl.flock(take(".gate", fcntl.LOCK_EX), fcntl.LOCK_UN)
            take("", fcntl.LOCK_SH)
            while True:
                for i in range(slot_count()):
                    f = open(f"{LOCK}.slot{i}", "a")
                    try:
                        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                        files.append(f)
                        break
                    except BlockingIOError:
                        f.close()
                else:
                    time.sleep(2)
                    continue
                break
        got = time.time()
        yield
    finally:
        for f in reversed(files):
            f.close()
        now = time.time()
        log_lock("timing" if timing else "functional", (got or now) - asked, now - got if got else 0,
                 "" if got else "gave up")


def log_lock(kind, waited, held, rc=""):
    """One line in the lock log, in gamelock.sh's format."""
    cmd = " ".join(os.path.basename(x) if i == 0 else x for i, x in enumerate(sys.argv))
    with contextlib.suppress(OSError), open(LOCK + ".log", "a") as f:
        f.write(f"{time.time():.0f}\t{kind}\t{waited:.0f}\t{held:.0f}\t{rc}\t{os.path.basename(ROOT)}\t{cmd}"[:300] + "\n")


def timing_waiting():
    """True while a timing run holds or waits for the gate: a long functional job should give up
    its slot at its next break."""
    with open(LOCK + ".gate", "a") as f:
        try:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            fcntl.flock(f, fcntl.LOCK_UN)
            return False
        except BlockingIOError:
            return True


def software_portal(argv):
    """argv with --portal_mode=software unless it names a portal mode: a real portal plugged into the
    machine must not join a test run (or have its figure written to). Never add a second --portal_mode:
    a repeated option can make the parser read a separated "--portal_mode usb" as two arguments."""
    return list(argv) if any(str(a).startswith("--portal_mode") for a in argv) else [*argv, "--portal_mode=software"]


def front_end_rom():
    """A copy of rom/ that boots to the title screen; returns its path for --game_data_root."""
    rom = os.path.join(ROOT, "out/fe/rom")
    if not os.path.exists(os.path.join(rom, "default.xex")):
        os.makedirs(os.path.dirname(rom), exist_ok=True)
        subprocess.run(["cp", "-a", "--reflink=auto", os.path.join(ROOT, "rom"), rom], check=True)
    xml = os.path.join(rom, "alchemy.xml")
    text = re.sub(r'startLevel = "[^"]*"', 'startLevel = "Title"', open(xml).read())
    # Replace the file instead of writing into it: the copy shares blocks with rom/.
    with open(xml + ".new", "w") as f:
        f.write(text)
    os.replace(xml + ".new", xml)
    return rom


class Game:
    """One headless, muted game run under gamescope. Use inside lock().

    The SDK libraries load from the binary's folder, then the SDK's out folder, unless libs is given.
    """

    def __init__(self, args, log_path, binary=BIN, libs=None, size=(1280, 720)):
        self.binary = os.path.realpath(binary)
        # The clone's build keeps librexruntime.so in the SDK's out folder; a copied binary keeps
        # its libraries next to it, and that folder comes first.
        libs = libs or os.path.dirname(self.binary) + ":" + os.path.join(ROOT, "thirdparty/rexglue-sdk/out/linux-amd64")
        env = dict(os.environ, SDL_VIDEODRIVER="x11", LD_LIBRARY_PATH=libs)
        # The game saves menu settings next to its binary, not in the user data: undone in stop().
        self.config = os.path.join(os.path.dirname(self.binary), "giantsrecomp.toml")
        self.config_before = read_bytes(self.config)
        self.log = open(log_path, "w")
        self.proc = subprocess.Popen(
            ["systemd-run", "--user", "--scope", "-q", "-p", "MemoryMax=8G",
             "gamescope", "--backend", "headless", "-W", str(size[0]), "-H", str(size[1]), "--",
             self.binary, "--audio_mute", "--physical_input=false", *software_portal(args)],
            cwd=ROOT, env=env, stdout=self.log, stderr=subprocess.STDOUT, start_new_session=True)

    def game_pid(self):
        """The game process this run started: our binary path, running in this clone."""
        for d in os.listdir("/proc"):
            if not d.isdigit():
                continue
            try:
                # A rebuild during the run replaces the file; the link then ends in " (deleted)".
                if (os.readlink(f"/proc/{d}/exe").removesuffix(" (deleted)") == self.binary
                        and os.readlink(f"/proc/{d}/cwd") == ROOT
                        and os.getsid(int(d)) == self.proc.pid):
                    return int(d)
            except OSError:
                pass
        return None

    def alive(self):
        return self.proc.poll() is None

    def stop(self):
        """Stops the game and gamescope by PID; never by name, other agents run the same binary."""
        pid = self.game_pid()
        for p, sig in ((pid, signal.SIGTERM), (self.proc.pid, signal.SIGTERM)):
            if p:
                with contextlib.suppress(OSError):
                    os.kill(p, sig)
        try:
            self.proc.wait(10)
        except subprocess.TimeoutExpired:
            with contextlib.suppress(OSError):
                os.killpg(self.proc.pid, signal.SIGKILL)
            self.proc.wait(10)
        self.log.close()
        self.restore_config()

    def restore_config(self):
        if read_bytes(self.config) != self.config_before:
            if self.config_before is None:
                os.remove(self.config)
            else:
                with open(self.config, "wb") as f:
                    f.write(self.config_before)


def read_bytes(path):
    """The file's bytes, or None if it does not exist."""
    try:
        with open(path, "rb") as f:
            return f.read()
    except FileNotFoundError:
        return None


class Ctl:
    """Client for --harness_socket. cmd() returns the reply as a dict and raises on an error."""

    def __init__(self, path, game=None, wait=120):
        deadline = time.time() + wait
        while True:
            try:
                self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.s.connect(path)
                break
            except OSError:
                self.s.close()
                if time.time() > deadline or (game and game.game_pid() is None and time.time() > deadline - wait + 15):
                    raise
                time.sleep(0.2)
        self.f = self.s.makefile("rb")

    def cmd(self, line, timeout=60):
        self.s.settimeout(timeout)
        self.s.sendall((line + "\n").encode())
        reply = json.loads(self.f.readline())
        if not reply.get("ok"):
            raise RuntimeError(f"{line}: {reply.get('error')}")
        return reply

    def run_to(self, frame, timeout=600):
        """Runs the guest to exactly this frame and leaves it paused there."""
        deadline = time.time() + timeout
        while True:
            now = self.cmd("status")["frame"]
            if now >= frame:
                return self.cmd("pause")
            n = frame - now
            try:
                reply = self.cmd(f"step {n}", timeout=15 + n / 10)
                if reply["frame"] >= frame:
                    return reply
            except RuntimeError:
                pass  # A load stops frames for longer than step waits; the guest still stops at the target.
            if time.time() > deadline:
                raise TimeoutError(f"guest did not reach frame {frame}: {self.cmd('status')}")

    def peek(self, addr, n):
        return bytes.fromhex(self.cmd(f"peek {addr:x} {n}")["hex"])

    def u32(self, addr):
        return struct.unpack(">I", self.peek(addr, 4))[0]


# Game state. Layouts from giantsremake tools/gamectl/recomp.py, checked against the running game.
ACTOR_SETS_ROOT = 0x82671848
ACTOR_NAME, ACTOR_POS, ACTOR_SCRIPT_TIMER = 0x08, 0x3C, 0xB4


def _list_items(ctl, lst):
    _, _, count, _, _, data = struct.unpack(">6I", ctl.peek(lst, 24))
    if count == 0 or count > 100000:
        return []
    return list(struct.unpack(f">{count}I", ctl.peek(data, 4 * count)))


def _cstr(ctl, addr):
    try:
        return ctl.peek(addr, 64).split(b"\0")[0].decode("latin1") if addr else ""
    except RuntimeError:
        return ""


def game_state(ctl, clock_actor="CutsceneHandler"):
    """Script clock (seconds of level script time) and the first player's position, or None
    where the game has not made them yet."""
    out = {"script_clock": None, "player": None}
    try:
        table = ctl.u32(ACTOR_SETS_ROOT) + 0x1C
        sets = [ctl.u32(table + 4 * i) for i in range(4)]
        players = _list_items(ctl, sets[0])
        if players:
            out["player"] = [round(v, 4) for v in struct.unpack(">3f", ctl.peek(players[0] + ACTOR_POS, 12))]
        for lst in sets:
            for a in _list_items(ctl, lst):
                if _cstr(ctl, ctl.u32(a + ACTOR_NAME)) == clock_actor:
                    out["script_clock"] = round(struct.unpack(">f", ctl.peek(a + ACTOR_SCRIPT_TIMER, 4))[0], 4)
                    return out
    except (RuntimeError, struct.error):
        pass
    return out


def player_position(ctl):
    """The first player's position, or None: four peeks, cheap enough for every frame."""
    try:
        lst = ctl.u32(ctl.u32(ACTOR_SETS_ROOT) + 0x1C)
        players = _list_items(ctl, lst)
        return list(struct.unpack(">3f", ctl.peek(players[0] + ACTOR_POS, 12))) if players else None
    except (RuntimeError, struct.error):
        return None


# The game's script RNG: a Mersenne Twister object (index at +0x8, 624 state words after it),
# seeded once at boot (sub_8223C248) and drawn through vtable +0x44 by script random values.
RNG_POINTER, RNG_STATE, MT_N = 0x82673510, 0x08, 624


def _mt_state(seed=5489):
    mt = [seed]
    for i in range(1, MT_N):
        mt.append((1812433253 * (mt[-1] ^ (mt[-1] >> 30)) + i) & 0xFFFFFFFF)
    return struct.pack(">I", MT_N) + struct.pack(f">{MT_N}I", *mt)


FIXED_RNG_STATE = _mt_state()


def set_rng(ctl, state=FIXED_RNG_STATE):
    """Writes a fixed state into the game's RNG. Returns False before the game made it."""
    p = ctl.u32(RNG_POINTER)
    if not p:
        return False
    ctl.cmd(f"poke {p + RNG_STATE:x} {state.hex()}")
    return True


# Images: 8-bit RGB as (width, height, bytes).

def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    if not m:
        raise ValueError(f"{path}: only 8-bit P6 is supported")
    w, h = int(m[1]), int(m[2])
    return w, h, data[m.end():m.end() + w * h * 3]


def write_png(path, w, h, rgb):
    rows = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def read_png(path):
    """Reads the PNGs write_png makes (8-bit RGB, no interlace, any row filter)."""
    data = open(path, "rb").read()
    pos, idat, w, h = 8, b"", 0, 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if (depth, color, interlace) != (8, 2, 0):
                raise ValueError(f"{path}: only 8-bit RGB PNG is supported")
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw, stride, out = zlib.decompress(idat), w * 3, bytearray()
    prev = bytearray(stride)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if f == 1:
            for i in range(3, stride):
                line[i] = (line[i] + line[i - 3]) & 255
        elif f == 2:
            line = bytearray((a + b) & 255 for a, b in zip(line, prev))
        elif f in (3, 4):
            for i in range(stride):
                a, b = line[i - 3] if i >= 3 else 0, prev[i]
                if f == 3:
                    line[i] = (line[i] + (a + b) // 2) & 255
                else:
                    c = prev[i - 3] if i >= 3 else 0
                    p = a + b - c
                    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                    line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out += line
        prev = line
    return w, h, bytes(out)


def read_image(path):
    return read_png(path) if path.endswith(".png") else read_ppm(path)


def mean_diff(a, b):
    """Mean absolute difference per channel, 0-255: the unit of frame_diff.py."""
    if a[:2] != b[:2]:
        raise ValueError(f"size differs: {a[0]}x{a[1]} vs {b[0]}x{b[1]}")
    pa, pb = a[2], b[2]
    # Summing over int-converted bytes in chunks keeps a 4K frame to a few seconds.
    total = 0
    for i in range(0, len(pa), 1 << 20):
        total += sum(map(abs, map(int.__sub__, pa[i:i + (1 << 20)], pb[i:i + (1 << 20)])))
    return total / len(pa)


def shrink(img, width):
    """Nearest-pixel downscale to at most this width."""
    w, h, rgb = img
    step = max(1, -(-w // width))
    nw, nh = w // step, h // step
    out = bytearray(nw * nh * 3)
    for y in range(nh):
        row = rgb[y * step * w * 3:(y * step * w + nw * step) * 3]
        for c in range(3):
            out[y * nw * 3 + c:(y + 1) * nw * 3:3] = row[c::3 * step]
    return nw, nh, bytes(out)


def diff_image(a, b, gain=4):
    """Per-pixel absolute difference, brightened by gain."""
    table = bytes(min(255, d * gain) for d in range(256))
    return a[0], a[1], bytes(abs(x - y) for x, y in zip(a[2], b[2])).translate(table)


def side_by_side(images, gap=8):
    h = max(i[1] for i in images)
    w = sum(i[0] for i in images) + gap * (len(images) - 1)
    out = bytearray(w * h * 3)
    x = 0
    for iw, ih, rgb in images:
        for y in range(ih):
            out[(y * w + x) * 3:(y * w + x + iw) * 3] = rgb[y * iw * 3:(y + 1) * iw * 3]
        x += iw + gap
    return w, h, bytes(out)


def stack(images, gap=8):
    w = max(i[0] for i in images)
    rows = []
    for iw, ih, rgb in images:
        pad = bytes((w - iw) * 3)
        rows.append(b"".join(rgb[y * iw * 3:(y + 1) * iw * 3] + pad for y in range(ih)))
    return w, sum(i[1] for i in images) + gap * (len(images) - 1), (bytes(w * 3 * gap)).join(rows)


def user_data(run_name, seed=None):
    """A fresh out/userdata/<run_name> for --user_data_root, so concurrent runs never share saves.
    seed is a user data folder copied in first, for a run that needs a save."""
    path = os.path.join(ROOT, "out/userdata", run_name)
    shutil.rmtree(path, ignore_errors=True)
    if seed:
        shutil.copytree(seed, path)
    else:
        os.makedirs(path)
    return path


def fresh_dir(path):
    shutil.rmtree(path, ignore_errors=True)
    os.makedirs(path)
    return path


if __name__ == "__main__":
    # Self-check of the image helpers.
    import tempfile
    img = (3, 2, bytes([0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255, 10, 20, 30, 40, 50, 60]))
    with tempfile.TemporaryDirectory() as d:
        write_png(os.path.join(d, "a.png"), *img)
        assert read_png(os.path.join(d, "a.png")) == img
        g = Game.__new__(Game)  # settings the game saved during a run are undone
        g.config, g.config_before = os.path.join(d, "giantsrecomp.toml"), None
        open(g.config, "w").write("x")
        g.restore_config()
        assert not os.path.exists(g.config)
        g.config_before = b"a"
        open(g.config, "w").write("b")
        g.restore_config()
        assert read_bytes(g.config) == b"a"
    black = (3, 2, bytes(18))
    assert abs(mean_diff(img, black) - sum(img[2]) / 18) < 1e-9
    assert shrink((4, 2, bytes(range(24))), 2) == (2, 1, bytes([0, 1, 2, 6, 7, 8]))
    assert side_by_side([img, img], gap=1)[:2] == (7, 2)
    assert stack([img, (2, 1, bytes(6))], gap=1)[:2] == (3, 4)
    print("ok")
