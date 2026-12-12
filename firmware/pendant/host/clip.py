"""Review video from the harness's frames: clip.py <dir> <out.mp4> [fps] [scale]

Make every frame with the harness's 5th argument (stride 1):  host.exe <outdir> <colorway> <mode> anim 1
then:  python host/clip.py <outdir>/anim <out.mp4> 24 2

H.264 MP4 (plays in every browser, phones included), pixels scaled up without smoothing so the panel's dither shows
as it is, 4:2:0 at 2x keeps the colour at the panel's full resolution. Also writes <out>.jpg, a poster frame from
the +8 degree sway peak (script second 4.7), for the page to show before the video loads.
"""
import sys, glob, os, shutil, subprocess
from PIL import Image

d, out = sys.argv[1], sys.argv[2]
fps = int(sys.argv[3]) if len(sys.argv) > 3 else 24
sc = int(sys.argv[4]) if len(sys.argv) > 4 else 2
files = sorted(glob.glob(os.path.join(d, "f*.ppm")))
if not files:
    sys.exit("no f*.ppm frames in " + d)
ff = shutil.which("ffmpeg")
if not ff:
    sys.exit("ffmpeg not found on PATH")
w, h = Image.open(files[0]).size
W, H = w * sc, h * sc
cmd = [ff, "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(fps),
       "-i", "-", "-c:v", "libx264", "-preset", "slow", "-crf", "20", "-pix_fmt", "yuv420p",
       "-profile:v", "high", "-movflags", "+faststart", "-an", out]
p = subprocess.Popen(cmd, stdin=subprocess.PIPE)
for f in files:
    im = Image.open(f).convert("RGB")
    if sc != 1:
        im = im.resize((W, H), Image.NEAREST)
    p.stdin.write(im.tobytes())
p.stdin.close()
if p.wait() != 0:
    sys.exit("ffmpeg failed")
# poster: the frame nearest script time 4.7 s (the first +8 degree sway peak)
pi = min(len(files) - 1, round(4.7 * fps))
Image.open(files[pi]).convert("RGB").resize((W, H), Image.NEAREST).save(os.path.splitext(out)[0] + ".jpg", quality=88)
print(out, f"{len(files)} frames, {len(files) / fps:.1f} s, {os.path.getsize(out) / 1e6:.2f} MB")
