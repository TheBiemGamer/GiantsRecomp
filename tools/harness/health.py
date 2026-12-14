"""Hang and access-violation watchdog for a running game, shared by smoke.py and crash_hunt.py.

    h = health.Health(ctl, log_path, game)   # common.Ctl, the run's --log_file, common.Game
    h.poll()          # call often; raises health.Unhealthy on a crash, an AV flood or a frame stall
    h.wait(frames)    # waits guest frames while polling
    h.dump(dir)       # last 200 log lines and a shot, after a failure
    h.kill()          # stops the game by PID, also when it ignores --harness_exit

Standard library only. `python3 health.py` runs its self-check.
"""
import collections
import contextlib
import os
import re
import signal
import time

import common

AV = "Unhandled guest access violation"
REPEATED = re.compile(r"\(repeated (\d+) more times\)")  # the SDK collapses a flood of one line
MENU_ROOT = re.compile(r"game_ui: menu control data \w+ -> (\w+)")


def shot(ctl, png, width=640):
    """Saves the last frame as PNG (the socket writes PPM); returns the path, or None if the game did not answer."""
    ppm = png[:-4] + ".ppm"
    try:
        ctl.cmd(f"shot {ppm} {width}", timeout=10)
        common.write_png(png, *common.read_ppm(ppm))
        os.unlink(ppm)
        return png
    except Exception:  # noqa: BLE001 - a hung game gives no shot; the log still goes out
        return None


class Unhealthy(Exception):
    pass


class LogTail:
    """Reads the lines a log gained since the last call. The game rotates game.log into game.1.log
    at 5 MB, so a shrunk file means the rest of the old one is in game.1.log."""

    def __init__(self, path):
        self.path, self.pos, self.ino, self.part = path, 0, None, b""

    def _read(self, path, start):
        with open(path, "rb") as f:
            f.seek(start)
            return f.read()

    def lines(self):
        try:
            st = os.stat(self.path)
        except OSError:
            return []
        data = b""
        if self.ino is not None and (st.st_ino != self.ino or st.st_size < self.pos):
            root, ext = os.path.splitext(self.path)
            with contextlib.suppress(OSError):
                data = self._read(f"{root}.1{ext}", self.pos)
            self.pos = 0
        self.ino = st.st_ino
        new = self._read(self.path, self.pos)
        self.pos += len(new)
        data = self.part + data + new
        *done, self.part = data.split(b"\n")
        return [x.decode("utf-8", "replace") for x in done]


class Health:
    def __init__(self, ctl, log, game=None, av_limit=50, stall_s=25):
        self.ctl, self.game, self.tail = ctl, game, LogTail(log)
        self.av_limit, self.stall_s = av_limit, stall_s
        self.avs, self.av_line, self.menu_root = 0, "", 0
        self.last = collections.deque(maxlen=200)
        self.frame, self.moved, self.paused = -1, time.time(), False

    def read_log(self):
        for line in self.tail.lines():
            self.last.append(line)
            if AV in line:
                m = REPEATED.search(line)
                self.avs += int(m[1]) if m else 1
                self.av_line = self.av_line or line
            else:
                m = MENU_ROOT.search(line)
                if m:
                    self.menu_root = int(m[1], 16)

    def poll(self):
        """Raises Unhealthy when the game exited, logged more than av_limit access violations, or drew
        no new guest frame for stall_s seconds while not paused by the harness."""
        self.read_log()
        if self.game and not self.game.alive():
            raise Unhealthy(f"game exited (code {self.game.proc.returncode})")
        if self.avs > self.av_limit:
            raise Unhealthy(f"{self.avs} access violations: {self.av_line.split('access violation: ', 1)[-1][:220]}")
        try:
            st = self.ctl.cmd("status", timeout=10)
        except (OSError, RuntimeError, ValueError) as e:
            raise Unhealthy(f"control socket does not answer: {e!r}")
        now = time.time()
        if st["frame"] != self.frame or st.get("paused"):
            self.frame, self.moved = st["frame"], now
        elif now - self.moved > self.stall_s:
            raise Unhealthy(f"no new frame for {now - self.moved:.0f} s at frame {self.frame}")
        return st

    def wait(self, frames, timeout=120):
        """Waits this many guest frames, polling; a slow machine does not change the wait."""
        end = self.poll()["frame"] + frames
        deadline = time.time() + timeout
        while self.poll()["frame"] < end:
            if time.time() > deadline:
                raise Unhealthy(f"{frames} frames took over {timeout} s")
            time.sleep(0.2)

    def sleep(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            self.poll()
            time.sleep(min(0.5, max(0, end - time.time())))

    def dump(self, out_dir, name="fail"):
        """Saves the last 200 log lines and, if the game still answers, a shot. Returns the log path."""
        os.makedirs(out_dir, exist_ok=True)
        with contextlib.suppress(Exception):
            self.read_log()
        log = os.path.join(out_dir, f"{name}.log.txt")
        open(log, "w").write("\n".join(self.last) + "\n")
        shot(self.ctl, os.path.join(out_dir, name + ".png"))
        return log

    def kill(self):
        """Stops our game by PID: SIGTERM, then SIGKILL. A game in an access-violation loop ignores
        --harness_exit, so a caller must kill it."""
        if not self.game:
            return
        pid = self.game.game_pid()
        with contextlib.suppress(OSError):
            self.ctl.s.close()
        if pid:
            with contextlib.suppress(OSError):
                os.kill(pid, signal.SIGKILL if self.avs > self.av_limit else signal.SIGTERM)
        self.game.stop()


if __name__ == "__main__":
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "game.log")
        open(p, "w").write("a\n" + AV + " x\nb")
        t = LogTail(p)
        assert t.lines() == ["a", AV + " x"]
        open(p, "a").write("c\nd\n")
        assert t.lines() == ["bc", "d"]
        # Rotation: the rest of the old file is in game.1.log, the new game.log starts empty.
        open(p, "a").write("e\n")
        os.rename(p, os.path.join(d, "game.1.log"))
        open(p, "w").write("f\n")
        assert t.lines() == ["e", "f"], t.lines()

        class FakeCtl:
            frame = 0

            def cmd(self, line, timeout=0):
                return {"frame": self.frame, "paused": False}
        h = Health(FakeCtl(), p, av_limit=1, stall_s=0.1)
        open(p, "a").write(f"{AV}: one\nmenu: game_ui: menu control data B817B584 -> B8657A00\n")
        h.poll()
        assert h.avs == 1 and h.menu_root == 0xB8657A00
        time.sleep(0.2)
        try:
            h.poll()
            raise AssertionError("stall not seen")
        except Unhealthy as e:
            assert "no new frame" in str(e)
        open(p, "a").write(f"(repeated 40 more times) {AV}: read of guest 0x1, in sub_82000000\n")
        try:
            h.poll()
            raise AssertionError("AV flood not seen")
        except Unhealthy as e:
            assert "41 access violations: one" in str(e), e
    print("ok")
