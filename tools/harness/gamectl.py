#!/usr/bin/env python3
"""Start, drive and stop a headless game run, from the command line or as an MCP server (stdio).

    gamectl.py [--run NAME] start [--level] [--seed-save [DIR]] [--figure DUMP] [--exit S] [-- game options]
    gamectl.py [--run NAME] <command> ...     (gamectl.py -h lists them)
    gamectl.py mcp                            (MCP server; every tool takes an optional "run")

`start` takes a game slot (common.lock) in a background process that holds it until the game quits,
so each later command is a short call on the run's --harness_socket. Files: out/gamectl/<run>/.
Standard library only.
"""
import argparse
import base64
import contextlib
import json
import os
import shutil
import signal
import subprocess
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402
import menu  # noqa: E402

RUNS = os.path.join(common.ROOT, "out/gamectl")


class GameError(Exception):
    pass


def paths(run):
    d = os.path.join(RUNS, run)
    return {"dir": d, "sock": os.path.join(d, "ctl.sock"), "out": os.path.join(d, "game.out"),
            "log": os.path.join(d, "game.log"), "state": os.path.join(d, "state.json")}


def serve_pid(run):
    """The background process holding this run's slot, or None."""
    try:
        pid = json.load(open(paths(run)["state"]))["serve_pid"]
        if "gamectl" in open(f"/proc/{pid}/cmdline").read():
            return pid
    except (OSError, ValueError, KeyError):
        pass
    return None


@contextlib.contextmanager
def connect(run, wait=10):
    if not serve_pid(run):
        raise GameError(f"run {run!r} is not running; call start first")
    try:
        ctl = common.Ctl(paths(run)["sock"], wait=wait)
    except OSError as e:
        raise GameError(f"no control socket for run {run!r}: {e}")
    try:
        yield ctl
    finally:
        ctl.s.close()


def send(run, line, timeout=60):
    with connect(run) as ctl:
        try:
            return ctl.cmd(line, timeout)
        except RuntimeError as e:
            raise GameError(str(e))


FIGURE = os.path.join(common.ROOT, "out/figure.src.dump")


def start(run, level=False, seed_save=None, figure=FIGURE, exit_s=600, extra=(), wait=3600):
    """Launches the game for this run and returns its first status. Waits for a free slot first."""
    if serve_pid(run):
        raise GameError(f"run {run!r} is already running; call stop first")
    p = paths(run)
    common.fresh_dir(p["dir"])
    user = common.user_data(run)
    if seed_save:
        menu.seed_save(user, seed_save)
    # --harness_exit keeps a forgotten run inside the 10-minute slot rule.
    args = ["--harness_socket", p["sock"], "--user_data_root", user, "--harness_exit", str(exit_s),
            f"--log_file={p['log']}"]
    if not level:
        args += ["--game_data_root", common.front_end_rom()]
    if figure:
        # The game writes back to the figure, so each run gets its own copy.
        shutil.copyfile(figure, os.path.join(p["dir"], "figure.dump"))
        args += ["--portal_mode", "software", "--portal_figure", os.path.join(p["dir"], "figure.dump")]
    args += list(extra)
    proc = subprocess.Popen([sys.executable, os.path.abspath(__file__), "--run", run, "_serve", json.dumps(args)],
                            cwd=common.ROOT, stdin=subprocess.DEVNULL, start_new_session=True,
                            stdout=open(os.path.join(p["dir"], "serve.log"), "w"), stderr=subprocess.STDOUT)
    json.dump({"serve_pid": proc.pid, "args": args}, open(p["state"], "w"))
    deadline = time.time() + wait
    while time.time() < deadline:
        if proc.poll() is not None:
            raise GameError(f"run ended during start; see {p['dir']}/serve.log and game.log")
        if os.path.exists(p["sock"]):
            with contextlib.suppress(GameError):
                return {"run": run, "dir": p["dir"], **send(run, "status")}
        time.sleep(1)
    stop(run)
    raise GameError("no game slot or no socket in time")


def _serve(run, args):
    """Background process: holds a slot while the game runs, stops the game on SIGTERM."""
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    p = paths(run)
    print("waiting for a game slot", flush=True)
    with common.lock():
        game = common.Game(json.loads(args), p["out"])
        print(f"game started, launcher pid {game.proc.pid}", flush=True)
        try:
            game.proc.wait()
        finally:
            if game.alive():
                game.stop()
            print("game ended", flush=True)


def stop(run):
    pid = serve_pid(run)
    if not pid:
        return {"ok": True, "note": "not running"}
    with contextlib.suppress(GameError, OSError, ValueError):
        send(run, "quit", timeout=10)  # The game exits without a reply.
    for sig in (None, signal.SIGTERM):
        if sig:
            os.kill(pid, sig)
        for _ in range(60):
            if not serve_pid(run):
                return {"ok": True}
            time.sleep(0.5)
    raise GameError(f"serve process {pid} did not stop")


def run_to(run, frame, timeout=600):
    with connect(run) as ctl:
        return ctl.run_to(int(frame), timeout)


def shot(run, path=None, width=0):
    """Saves the last presented frame as PNG and returns its path."""
    d = paths(run)["dir"]
    ppm = os.path.join(d, "shot.ppm")
    reply = send(run, f"shot {ppm} {int(width)}")
    path = os.path.abspath(path or os.path.join(d, f"shot-{reply['gpu_frame']}.png"))
    common.write_png(path, *common.read_ppm(ppm))
    os.unlink(ppm)
    return {"ok": True, "path": path, "gpu_frame": reply["gpu_frame"]}


FORMATS = {"u8": ">B", "u16": ">H", "u32": ">I", "s32": ">i", "f32": ">f", "u64": ">Q"}


def read(run, addr, type="u32", count=1):
    fmt = FORMATS[type]
    size = struct.calcsize(fmt)
    data = bytes.fromhex(send(run, f"peek {addr} {size * int(count)}")["hex"])
    values = [struct.unpack_from(fmt, data, i * size)[0] for i in range(int(count))]
    return {"addr": addr, "type": type, "values": [hex(v) for v in values] if type[0] == "u" else values}


def write(run, addr, type, values):
    fmt = FORMATS[type]
    data = b"".join(struct.pack(fmt, float(v) if type == "f32" else int(str(v), 0)) for v in values)
    return send(run, f"poke {addr} {data.hex()}")


def game_state(run):
    with connect(run) as ctl:
        return {**ctl.cmd("status"), **common.game_state(ctl)}


def menu_do(run, action, *args):
    """state, items, title, story [slot], pause, settings, general, graphics, press <button>, focus <text> <button>."""
    with connect(run) as ctl:
        m = menu.Menu(ctl, paths(run)["log"])
        fn = {"state": m.state, "items": m.items, "title": m.title_menu, "story": m.story, "pause": m.pause_menu,
              "settings": m.settings, "general": m.general, "graphics": m.graphics, "press": m.press,
              "focus": m.focus}[action]
        try:
            return fn(*args)
        except RuntimeError as e:
            raise GameError(str(e))


def seed(run, source=menu.STORY_SAVE):
    """Copies a save into the run's user data folder (out/userdata/<run>). Use before start or on a stopped run."""
    return {"ok": True, "path": menu.seed_save(os.path.join(common.ROOT, "out/userdata", run), source)}


# Socket commands passed through as they are: name, help, argument names.
PASS = [("status", "Frame counter and pause state.", []),
        ("pause", "Pause at the next frame. Fails while the game loads.", []),
        ("resume", "Let the game run.", []),
        ("step", "Run this many guest frames, then pause.", ["frames"]),
        ("input", "Hold pad input: a b x y lb rb lt rt start back dup ddown dleft dright ls rs, "
                  "up down left right (left stick), cup cdown cleft cright, lx= ly= rx= ry= lt= rt=, joined "
                  "with '+'; 'none' releases. Frames: release after that many frames.", ["spec", "frames?"]),
        ("peek", "Raw guest memory as hex.", ["addr", "length"]),
        ("poke", "Write hex bytes to guest memory.", ["addr", "hex"]),
        ("watch", "Record writes to a guest range; read them with hits.", ["addr", "length?"]),
        ("hits", "Writes caught by watch since the last call (host rip, guest lr), then clear.", []),
        ("unwatch", "Remove all watches.", []),
        ("set", "Change a hot-reloadable option (cvar) while the game runs.", ["cvar", "value"])]


def passthrough(run, name, *args):
    return send(run, " ".join([name, *[str(a) for a in args if a not in (None, "")]]))


# MCP tools: name -> (help, {argument: schema}, function(run, args)).
S, I, N = {"type": "string"}, {"type": "integer"}, {"type": "number"}
TOOLS = {
    "start": ("Start the game headless and muted in a game slot (waits for a free slot). Boots the title "
              "screen, or with level=true the level in rom/alchemy.xml. Quits by itself after exit_s seconds.",
              {"level": {"type": "boolean"}, "seed_save": {**S, "description": "Save folder to copy in; 'story' for "
               "the default story save."}, "figure": {**S, "description": "Portal figure dump (default "
               "out/figure.src.dump; empty for none)."},
               "exit_s": I, "extra": {**S, "description": "More game options, space separated."}},
              lambda r, a: start(r, a.get("level", False),
                                 menu.STORY_SAVE if a.get("seed_save") == "story" else a.get("seed_save"),
                                 a.get("figure", FIGURE), a.get("exit_s", 600), (a.get("extra") or "").split())),
    "stop": ("Quit the game and free the slot.", {}, lambda r, a: stop(r)),
    "run_to": ("Run to this guest frame and pause there.", {"frame": I}, lambda r, a: run_to(r, a["frame"])),
    "shot": ("Capture the last presented frame (PNG).", {"width": {**I, "description": "Downscale to this width."}},
             None),
    "read": ("Read big-endian values from guest memory.",
             {"addr": S, "type": {"type": "string", "enum": list(FORMATS)}, "count": I},
             lambda r, a: read(r, a["addr"], a.get("type", "u32"), a.get("count", 1))),
    "write": ("Write big-endian values to guest memory.",
              {"addr": S, "type": {"type": "string", "enum": list(FORMATS)}, "values": {"type": "array"}},
              lambda r, a: write(r, a["addr"], a["type"], a["values"])),
    "state": ("Status, level script clock and the first player's position.", {}, lambda r, a: game_state(r)),
    "menu": ("Menu helper. action: state (open page, focused item and its text), items (items of the open "
             "page), title (boot to the title main menu), story (title main menu into gameplay; arg: save slot, "
             "default 1), pause (open the pause menu in gameplay), settings, "
             "general (Settings > General), graphics (Settings > Graphics, if present), press (arg: a b left right "
             "up down start), focus (arg: text, arg2: button).",
             {"action": S, "arg": S, "arg2": S},
             lambda r, a: menu_do(r, a["action"], *[a[k] for k in ("arg", "arg2") if a.get(k)])),
    "seed_save": ("Copy a save into the run's user data folder before start. Default: the story save.",
                  {"source": S}, lambda r, a: seed(r, a.get("source") or menu.STORY_SAVE)),
}
for _name, _help, _args in PASS:
    TOOLS[_name] = (_help, {x.rstrip("?"): S for x in _args},
                    lambda r, a, n=_name, xs=_args: passthrough(r, n, *[a.get(x.rstrip("?")) for x in xs]))


def mcp():
    def call(name, a):
        run = a.get("run") or os.environ.get("GAMECTL_RUN", "gamectl")
        if name == "shot":
            res = shot(run, None, a.get("width", 960))
            with open(res["path"], "rb") as f:
                png = base64.b64encode(f.read()).decode()
            return [{"type": "image", "data": png, "mimeType": "image/png"}, {"type": "text", "text": json.dumps(res)}]
        return [{"type": "text", "text": json.dumps(TOOLS[name][2](run, a))}]

    for line in sys.stdin:
        msg = json.loads(line) if line.strip() else {}
        if "id" not in msg:
            continue
        method, params = msg.get("method"), msg.get("params") or {}
        if method == "initialize":
            result = {"protocolVersion": params.get("protocolVersion", "2025-06-18"), "capabilities": {"tools": {}},
                      "serverInfo": {"name": "gamectl", "version": "1"}}
        elif method == "ping":
            result = {}
        elif method == "tools/list":
            result = {"tools": [{"name": n, "description": h, "inputSchema": {"type": "object", "properties": {
                "run": {**S, "description": "Run name (default gamectl)."}, **p}}} for n, (h, p, _) in TOOLS.items()]}
        elif method == "tools/call":
            try:
                result = {"content": call(params["name"], params.get("arguments") or {})}
            except (GameError, KeyError, ValueError, OSError, TimeoutError) as e:
                result = {"content": [{"type": "text", "text": f"error: {e}"}], "isError": True}
        else:
            print(json.dumps({"jsonrpc": "2.0", "id": msg["id"],
                              "error": {"code": -32601, "message": f"method not found: {method}"}}), flush=True)
            continue
        print(json.dumps({"jsonrpc": "2.0", "id": msg["id"], "result": result}), flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--run", default=os.environ.get("GAMECTL_RUN", "gamectl"), help="run name (default gamectl)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("start", help=TOOLS["start"][0])
    s.add_argument("--level", action="store_true", help="boot the level in rom/alchemy.xml, not the title screen")
    s.add_argument("--seed-save", nargs="?", const=menu.STORY_SAVE, help="copy a save in (default: the story save)")
    s.add_argument("--figure", default=FIGURE, help="portal figure dump (default out/figure.src.dump; '' for none)")
    s.add_argument("--exit", type=int, default=600, help="quit after this many seconds (default 600)")
    s.add_argument("extra", nargs="*", help="more game options, after --")
    sub.add_parser("stop", help=TOOLS["stop"][0])
    sub.add_parser("_serve").add_argument("args")
    sub.add_parser("mcp", help="run as an MCP server on stdin/stdout")
    sub.add_parser("run-to", help=TOOLS["run_to"][0]).add_argument("frame", type=int)
    s = sub.add_parser("shot", help=TOOLS["shot"][0])
    s.add_argument("path", nargs="?")
    s.add_argument("--width", type=int, default=0)
    s = sub.add_parser("read", help=TOOLS["read"][0])
    s.add_argument("addr")
    s.add_argument("type", nargs="?", default="u32", choices=FORMATS)
    s.add_argument("count", nargs="?", type=int, default=1)
    s = sub.add_parser("write", help=TOOLS["write"][0])
    s.add_argument("addr")
    s.add_argument("type", choices=FORMATS)
    s.add_argument("values", nargs="+")
    sub.add_parser("state", help=TOOLS["state"][0])
    s = sub.add_parser("menu", help=TOOLS["menu"][0])
    s.add_argument("action")
    s.add_argument("args", nargs="*")
    sub.add_parser("seed-save", help=TOOLS["seed_save"][0]).add_argument("source", nargs="?", default=menu.STORY_SAVE)
    for name, help_, args in PASS:
        s = sub.add_parser(name, help=help_)
        for x in args:
            s.add_argument(x.rstrip("?"), nargs="?" if x.endswith("?") else None)
    a = ap.parse_args()

    if a.cmd == "_serve":
        return _serve(a.run, a.args)
    if a.cmd == "mcp":
        return mcp()
    try:
        if a.cmd == "start":
            r = start(a.run, a.level, a.seed_save, a.figure, a.exit, a.extra)
        elif a.cmd == "stop":
            r = stop(a.run)
        elif a.cmd == "run-to":
            r = run_to(a.run, a.frame)
        elif a.cmd == "shot":
            r = shot(a.run, a.path, a.width)
        elif a.cmd == "read":
            r = read(a.run, a.addr, a.type, a.count)
        elif a.cmd == "write":
            r = write(a.run, a.addr, a.type, a.values)
        elif a.cmd == "state":
            r = game_state(a.run)
        elif a.cmd == "menu":
            r = menu_do(a.run, a.action, *a.args)
        elif a.cmd == "seed-save":
            r = seed(a.run, a.source)
        else:
            names = [x.rstrip("?") for n, _, xs in PASS if n == a.cmd for x in xs]
            r = passthrough(a.run, a.cmd, *[getattr(a, x) for x in names])
    except (GameError, TimeoutError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    print(json.dumps(r))


if __name__ == "__main__":
    sys.exit(main())
