#!/usr/bin/env python3
"""Finds which code writes a guest address: a functional run with a socket write watch.

Usage: load3_watch.py --out <dir> --addr <hex> [--front-end] [--from <frame>] [--to <frame>] [--every <n>]
Runs paused to --from, watches 4 bytes at --addr, then steps --every frames at a time to --to and prints
each write: the host instruction (symbolise with `nm` on the binary), the guest frame, and the guest
LR and stack pointer from the writer's context (the caller of a leaf setter such as sub_821F7C10).
A write that follows the guest clock moves between runs on a busy machine: start early.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--out", required=True)
    p.add_argument("--addr", required=True)
    p.add_argument("--front-end", action="store_true")
    p.add_argument("--from", dest="start", type=int, default=30)
    p.add_argument("--to", type=int, default=600)
    p.add_argument("--every", type=int, default=15)
    p.add_argument("--extra", default="")
    a = p.parse_args()
    out = common.fresh_dir(os.path.abspath(a.out))
    user = os.path.join(out, "user")
    os.makedirs(user)
    sock = os.path.join(out, "ctl.sock")
    data = common.front_end_rom() if a.front_end else os.path.join(common.ROOT, "rom")
    args = [f"--game_data_root={data}", f"--user_data_root={user}", f"--harness_socket={sock}",
            "--harness_start_paused", f"--log_file={os.path.join(out, 'log.txt')}"] + a.extra.split()
    addr = int(a.addr, 16)
    with common.lock():
        game = common.Game(args, os.path.join(out, "stdout.txt"))
        try:
            ctl = common.Ctl(sock, game)
            ctl.run_to(a.start)
            print(f"frame {a.start}: {ctl.peek(addr, 4).hex()}")
            ctl.cmd(f"watch {addr:x} 4")
            for frame in range(a.start + a.every, a.to + 1, a.every):
                ctl.run_to(frame)
                for h in ctl.cmd("hits")["hits"]:
                    print(f"write at frame {h['frame']}: rip {h['rip']} lr {h['lr']} sp {h['sp']} "
                          f"now {ctl.peek(addr, 4).hex()}")
        finally:
            game.stop()


if __name__ == "__main__":
    main()
