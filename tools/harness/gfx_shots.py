#!/usr/bin/env python3
"""Run the game paused on the harness socket, step to chosen guest frames and save two images each:
<name>_guest.ppm (the guest output, before the presenter scales it) and <name>_win.png (the final
window picture from gamescope, after CAS/FSR/bilinear scaling).

Example:
  gfx_shots.py --label cas_1440 --scale 1 --out 2560x1440 --effect cas \
      --script 'none:20,up:6' --frames 700,730
"""
import argparse, fcntl, glob, os, shutil, signal, socket, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import common  # noqa: E402

CLONE = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LOCK = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), "giants-recomp.lock")


def game_pid(deadline):
    while time.time() < deadline:
        for d in glob.glob("/proc/[0-9]*"):
            try:
                if os.readlink(d + "/cwd").startswith(CLONE) and os.path.basename(os.readlink(d + "/exe")) == "giantsrecompiled":
                    return int(d.split("/")[-1])
            except OSError:
                pass
        time.sleep(0.2)


def call(sock_path, line, timeout=120):
    s = socket.socket(socket.AF_UNIX)
    s.settimeout(timeout)
    s.connect(sock_path)
    s.sendall((line + "\n").encode())
    data = b""
    while not data.endswith(b"\n"):
        chunk = s.recv(4096)
        if not chunk:
            break
        data += chunk
    s.close()
    return data.decode().strip()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", required=True)
    ap.add_argument("--scale", type=int, default=1)
    ap.add_argument("--out", default="1280x720")
    ap.add_argument("--effect", default="bilinear")
    ap.add_argument("--fxaa", default="none")
    ap.add_argument("--limit", type=int, default=1000)
    ap.add_argument("--script", default="")
    ap.add_argument("--frames", required=True, help="guest frame numbers to capture, comma separated")
    ap.add_argument("--build", default="out/build/ffx")
    ap.add_argument("--figure", default=os.path.join(CLONE, "out/gfx1/fig/spyro.src.dump"),
                    help="figure dump for the virtual portal (copied per run, the game writes to it)")
    ap.add_argument("--extra", default="")
    ap.add_argument("--outroot", default=os.path.join(CLONE, "out/gfx1/shots"))
    a = ap.parse_args()

    odir = os.path.join(a.outroot, a.label)
    os.makedirs(odir, exist_ok=True)
    w, h = a.out.split("x")
    sock = f"/tmp/gfx1_{os.getpid()}.sock"
    opts = {"game_data_root": os.path.join(CLONE, "rom"), "resolution": a.out, "resolution_scale": a.scale,
            "present_effect": a.effect, "swap_post_effect": a.fxaa, "frame_rate_limit": a.limit,
            "harness_socket": sock, "harness_start_paused": "true"}
    if a.figure:
        shutil.copyfile(a.figure, odir + "/figure.dump")
        opts["portal_figure"] = odir + "/figure.dump"
    if a.script:
        opts["harness_script"] = a.script
    # "--name value" is not parsed for late-registered cvars, so every option uses "--name=value".
    game = [os.path.join(CLONE, a.build, "giantsrecompiled"), "--audio_mute", "--physical_input=false"]
    game += [f"--{k}={v}" for k, v in opts.items()] + a.extra.split()
    cmd = ["gamescope", "--backend", "headless", "-W", w, "-H", h, "--"] + common.software_portal(game)
    env = dict(os.environ, SDL_VIDEODRIVER="x11",
               LD_LIBRARY_PATH=os.path.join(CLONE, "thirdparty/rexglue-sdk/out/linux-amd64"))
    lock = open(LOCK, "a")
    t0 = time.time()
    fcntl.flock(lock, fcntl.LOCK_EX)
    print(f"[{a.label}] lock after {time.time() - t0:.0f}s", flush=True)
    log = open(odir + "/log.txt", "w")
    proc = subprocess.Popen(cmd, cwd=CLONE, env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
    try:
        pid = game_pid(time.time() + 60)
        genv = {}
        for kv in open(f"/proc/{pid}/environ", "rb").read().split(b"\0"):
            if b"=" in kv:
                k, v = kv.decode(errors="ignore").split("=", 1)
                genv[k] = v
        # The control socket appears once the game boots; the first frame can take a while.
        for _ in range(600):
            if os.path.exists(sock):
                try:
                    if '"ok":true' in call(sock, "status", 5):
                        break
                except OSError:
                    pass
            time.sleep(0.5)
        cur = 0
        for target in [int(x) for x in a.frames.split(",")]:
            st = call(sock, f"step {max(1, target - cur)}", 600)
            cur = target
            time.sleep(0.5)  # lets the presenter repaint the window with the paused frame
            g = f"{odir}/f{target}_guest.ppm"
            print(call(sock, f"shot {g}"), flush=True)
            r = subprocess.run(["gamescopectl", "screenshot", f"{odir}/f{target}_win.png"],
                               env=dict(genv, PATH=os.environ["PATH"]), capture_output=True, text=True, timeout=30)
            print((r.stdout + r.stderr).strip()[:200], flush=True)
            time.sleep(1.0)
        try:
            call(sock, "quit", 5)
        except OSError:
            pass
    finally:
        time.sleep(1)
        try:
            os.killpg(proc.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        proc.wait(timeout=30)
        if os.path.exists(sock):
            os.unlink(sock)
        fcntl.flock(lock, fcntl.LOCK_UN)


if __name__ == "__main__":
    main()
