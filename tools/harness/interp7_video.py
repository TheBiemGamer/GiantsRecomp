#!/usr/bin/env python3
"""INTERP7: side-by-side video of native, 30 Hz without blending, and 30 Hz with blending, frame by frame.
interp7_video.py <out> [fps] [start_frame]   (fps default 165; start_frame in 60 Hz frames, default 6000)
Each variant boots as logic_30hz_interp without blending (so loading is the same), then at start_frame fixes
the RNG and switches: native = setting off, steps = setting on without blending, blend = as shipped. After a
short pre-roll it plays one input script (idle, walk, turn, attack, idle; about 8 s) in lockstep, one frame
per step, and saves a crop around the screen centre plus the player position per frame. Then it builds three
labelled columns, encodes <out>/interp7_<fps>fps.mp4 (real speed) and interp7_quarter.mp4 (each frame 4/fps s),
and a 12-frame sheet of the walk. Needs Pillow and ffmpeg."""
import json, os, shutil, subprocess, sys
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, os.path.dirname(__file__))
import common

out = sys.argv[1]
fps = int(sys.argv[2]) if len(sys.argv) > 2 else 165
start = int(sys.argv[3]) if len(sys.argv) > 3 else 6000
VARIANTS = [("native", f"Native {fps} FPS"), ("steps", "30 Hz, no blending"), ("blend", "30 Hz + pose blend")]
SCRIPT = [(1.5, None), (2.0, "left"), (1.0, "up"), (0.4, "x"), (1.1, None), (2.0, None)]  # seconds, pad
PREROLL = 30
CW, CH = 600, 450  # crop of the 1920x1080 shot, around the player
os.makedirs(out, exist_ok=True)

for v, _ in VARIANTS:
    d = os.path.join(out, v)
    if os.path.exists(os.path.join(d, "track.json")): continue  # captured already
    common.fresh_dir(d); os.makedirs(os.path.join(d, "crop"))
    sock = os.path.join(d, "ctl.sock")
    shutil.copy(os.path.join(common.ROOT, "out/figure.src.dump"), os.path.join(d, "figure.dump"))
    args = [f"--harness_socket={sock}", f"--user_data_root={common.user_data(f'interp7_video_{v}')}",
            f"--portal_figure={os.path.join(d, 'figure.dump')}", "--harness_lockstep", "--harness_start_paused",
            f"--harness_fps={fps}", "--frame_rate_limit=1000", "--harness_lockstep_stall_ms=20",
            "--logic_30hz_interp=true", "--logic_interp_blend=false"]
    with common.lock():
        g = common.Game(args, os.path.join(d, "log.txt"))
        try:
            c = common.Ctl(sock, g)
            c.run_to(start * fps // 60)
            assert common.set_rng(c), "no RNG yet"
            if v == "native": c.cmd("set logic_30hz_interp false")
            if v == "blend": c.cmd("set logic_interp_blend true")
            c.cmd(f"step {PREROLL}")
            track, i, tmp = [], 0, os.path.join(d, "shot.ppm")
            for secs, pad in SCRIPT:
                n = round(secs * fps)
                if pad: c.cmd(f"input {pad} {n}")
                for _ in range(n):
                    c.cmd("step 1")
                    c.cmd(f"shot {tmp}")
                    im = Image.open(tmp)
                    x, y = int(im.width * 0.48), int(im.height * 0.58)
                    im.crop((x - CW // 2, y - CH // 2, x + CW // 2, y + CH // 2)).save(os.path.join(d, "crop", f"{i:05d}.png"))
                    track.append(common.player_position(c))
                    i += 1
            os.remove(tmp)
            json.dump(track, open(os.path.join(d, "track.json"), "w"))
        finally:
            g.stop()
    print(v, "frames", i, flush=True)

tracks = {v: json.load(open(os.path.join(out, v, "track.json"))) for v, _ in VARIANTS}
n = min(len(t) for t in tracks.values())
for a, b in [("steps", "blend"), ("native", "blend"), ("native", "steps")]:
    dist = [sum((p - q) ** 2 for p, q in zip(tracks[a][i], tracks[b][i])) ** .5 * 100 for i in range(n)]
    print(f"player position {a} vs {b}: max {max(dist):.2f} cm, mean {sum(dist) / n:.2f} cm over {n} frames")

font = ImageFont.load_default(size=26)
frames = os.path.join(out, "frames"); common.fresh_dir(frames)
LH = 40
for i in range(n):
    s = Image.new("RGB", (CW * 3, CH + LH), "black"); dr = ImageDraw.Draw(s)
    for k, (v, label) in enumerate(VARIANTS):
        s.paste(Image.open(os.path.join(out, v, "crop", f"{i:05d}.png")), (k * CW, LH))
        dr.text((k * CW + 10, 6), label, fill="white", font=font)
    s.save(os.path.join(frames, f"{i:05d}.png"))
enc = ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", "-an"]
subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-framerate", str(fps), "-i", os.path.join(frames, "%05d.png"), *enc,
                "-r", str(fps), os.path.join(out, f"interp7_{fps}fps.mp4")], check=True)
# Quarter speed: the same frames at fps/4 (41.25), each shown for exactly 4/fps s; no frame dropped or blended.
subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-framerate", f"{fps / 4}", "-i", os.path.join(frames, "%05d.png"), *enc,
                os.path.join(out, "interp7_quarter.mp4")], check=True)
walk0 = round((SCRIPT[0][0] + 1.0) * fps)  # 1 s into the walk
sheet = Image.new("RGB", (CW * 3, (CH + LH) * 12))
for r in range(12): sheet.paste(Image.open(os.path.join(frames, f"{walk0 + r:05d}.png")), (0, r * (CH + LH)))
sheet.save(os.path.join(out, "interp7_video_sheet.png"))
print("frames per column", n)
