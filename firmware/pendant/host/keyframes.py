"""Key-frame grid for checking a batch of modes at a glance: keyframes.py <out.png> <mode> [<mode> ...]

One row per mode, six frames from its review clip (host/review/<mode>_ember.mp4) at the same moments of the
harness script: settled (2 s), the +8 and -8 degree sway peaks (4.7, 6.1 s), the -40 degree hold (18.5 s), the
shake (21.6 s) and after (23.5 s). Run from firmware/pendant; needs ffmpeg on PATH. Five modes make one ~970x750
image, cheap to look at.
"""
import sys, subprocess, shutil, io
from PIL import Image, ImageDraw
ff = shutil.which("ffmpeg"); out = sys.argv[1]; names = sys.argv[2:]
T = [2.0, 4.7, 6.1, 18.5, 21.6, 23.5]
cell = 150
G = Image.new("RGB", (cell * len(T) + 70, cell * len(names)), (20, 20, 20)); d = ImageDraw.Draw(G)
for r, n in enumerate(names):
    for c, t in enumerate(T):
        b = subprocess.run([ff, "-loglevel", "error", "-ss", str(t), "-i", f"host/review/{n}_ember.mp4", "-frames:v", "1", "-f", "image2pipe", "-vcodec", "png", "-"], capture_output=True).stdout
        im = Image.open(io.BytesIO(b)).convert("RGB").resize((cell, cell), Image.LANCZOS)
        G.paste(im, (70 + c * cell, r * cell))
    d.text((4, r * cell + 70), n, fill=(230, 230, 230))
G.save(out); print(out, G.size)
