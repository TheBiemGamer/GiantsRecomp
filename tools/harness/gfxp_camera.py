#!/usr/bin/env python3
"""Prints the camera the game renders with (view, projection, near, far, fov) from a running game's
--harness_socket, as JSON: gfxp_camera.py <socket>. Chain: game-facts.md "Recomp tools"."""
import json, math, socket, struct, sys

REGISTRY, VIEWPORT_SYSTEM_META = 0x826F429C, 0x82671378


def cmd(path, line):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(path)
    s.sendall((line + "\n").encode())
    buf = b""
    while not buf.endswith(b"\n"):
        part = s.recv(1 << 20)
        if not part:
            break
        buf += part
    return json.loads(buf)


def read(path, addr, n):
    r = cmd(path, f"peek {addr:x} {n}")
    if not r.get("ok"):
        raise RuntimeError(r)
    return bytes.fromhex(r["hex"])


def u32(path, a):
    return struct.unpack(">I", read(path, a, 4))[0]


def mat(path, a):
    m = struct.unpack(">16f", read(path, a, 64))
    return [list(m[i:i + 4]) for i in range(0, 16, 4)]


def main():
    p = sys.argv[1]
    lst = u32(p, u32(p, REGISTRY) + 0x34)
    vps = u32(p, u32(p, lst + 0x14) + 4 * u32(p, u32(p, VIEWPORT_SYSTEM_META) + 0x48))
    active = u32(p, vps + 0x08)
    data = u32(p, active + 0x14)
    viewport = u32(p, data)
    t = u32(p, u32(p, viewport + 0x1C) + 0x30)
    near, far, hfov, aspect = struct.unpack(">4f", read(p, t + 0x2C0, 16))
    proj = mat(p, t + 0x120)
    out = {"traversal": hex(t), "near": near, "far": far, "hfov_deg": hfov, "aspect": aspect,
           "projection_rows": proj, "view_rows": mat(p, t + 0xA0), "camera_world_rows": mat(p, t + 0xE0),
           "vfov_deg": math.degrees(2 * math.atan(1 / proj[1][1])) if proj[1][1] else None}
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
