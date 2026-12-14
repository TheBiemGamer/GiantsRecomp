#!/usr/bin/env python3
"""Repeatable gamectl check: start a game in a slot, boot to the title menu, open Settings > General,
read its items, save a shot and quit. `cli` (default) calls gamectl.py commands, `mcp` drives the same
steps through `gamectl.py mcp` over stdio, `pause` also loads the story save and reads the pause
menu's Settings > General. Exits 1 if a step fails or General lacks Visiting Nicknames."""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAMECTL = [sys.executable, os.path.join(HERE, "gamectl.py")]
mode = sys.argv[1] if len(sys.argv) > 1 else "cli"
run = f"demo-{mode}"


def cli(*args):
    r = subprocess.run([*GAMECTL, "--run", run, *args], capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(f"{' '.join(args)}: {r.stderr.strip()}")
    return json.loads(r.stdout)


class Mcp:
    def __init__(self):
        self.p = subprocess.Popen([*GAMECTL, "mcp"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.n = 0
        self.rpc("initialize", {"protocolVersion": "2025-06-18"})
        self.tools = [t["name"] for t in self.rpc("tools/list")["tools"]]

    def rpc(self, method, params=None):
        self.n += 1
        self.p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params or {}}) + "\n")
        self.p.stdin.flush()
        return json.loads(self.p.stdout.readline())["result"]

    def call(self, name, **args):
        r = self.rpc("tools/call", {"name": name, "arguments": {"run": run, **args}})
        text = next(c["text"] for c in r["content"] if c["type"] == "text")
        if r.get("isError"):
            raise RuntimeError(f"{name}: {text}")
        return json.loads(text), [c for c in r["content"] if c["type"] == "image"]


def main():
    out = {}
    if mode == "mcp":
        m = Mcp()
        print("mcp tools:", " ".join(m.tools))
        step = lambda name, **a: m.call(name, **a)[0]  # noqa: E731
        menu = lambda action, *a: step("menu", action=action, **dict(zip(("arg", "arg2"), a)))  # noqa: E731
    else:
        step = None
        menu = lambda action, *a: cli("menu", action, *a)  # noqa: E731
    try:
        out["start"] = step("start", exit_s=300, **({"seed_save": "story"} if mode == "pause" else {})) if step \
            else cli("start", "--exit", "300", *(["--seed-save"] if mode == "pause" else []))
        out["title"] = menu("title")
        if mode == "pause":
            out["story"] = menu("story")
            out["pause"] = menu("pause")
            out["pause_items"] = menu("items")
        out["general"] = menu("general")
        out["items"] = menu("items")
        if step:
            res, images = m.call("shot", width=640)
            out["shot"] = {**res, "mcp_image_bytes": len(images[0]["data"]) if images else 0}
        else:
            out["shot"] = cli("shot", "--width", "640")
    finally:
        out["stop"] = step("stop") if step else cli("stop")
    print(json.dumps(out, indent=1))
    texts = [i["text"] for i in out["items"]]
    ok = out["general"]["page"] == "Options_Item_General" and "Visiting Nicknames" in texts
    print("PASS" if ok else "FAIL", texts)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
