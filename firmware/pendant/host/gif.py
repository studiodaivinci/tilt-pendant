"""Animated preview from the harness's every-2nd-frame folder: gif.py <dir> <out.gif> [scale]

Make the frames with the harness's optional 4th argument:  host.exe <outdir> <colorway> <mode> anim
then:  python host/gif.py <outdir>/anim <out.gif> 2

The frames are 12 fps (every 2nd of the harness's 24); the GIF plays at that speed (8, 8, 9 centiseconds per frame,
so 83.3 ms on average). One shared palette for the whole clip (no flicker between frames) and no extra dithering:
the frames are already ordered-dithered RGB565, as the panel shows them. Pixels that don't change from one frame to
the next are left transparent, which keeps the file small.
"""
import sys, glob, os
import numpy as np
from PIL import Image

d, out = sys.argv[1], sys.argv[2]
sc = int(sys.argv[3]) if len(sys.argv) > 3 else 2
files = sorted(glob.glob(os.path.join(d, "f*.ppm")))
if not files:
    sys.exit("no f*.ppm frames in " + d)
frames = [Image.open(f).convert("RGB") for f in files]

# one palette for the clip, from a mosaic of frames spread over it (255 colours; index 255 = transparent)
pick = frames[:: max(1, len(frames) // 16)]
w, h = frames[0].size
mosaic = Image.new("RGB", (w * len(pick), h))
for i, im in enumerate(pick):
    mosaic.paste(im, (i * w, 0))
pal = mosaic.quantize(colors=255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)

TRANSP = 255
palette = pal.getpalette()[: 256 * 3]
palette += [0] * (768 - len(palette))
out_frames, prev = [], None
for im in frames:
    idx = np.asarray(im.quantize(palette=pal, dither=Image.Dither.NONE), dtype=np.uint8)
    shown = idx.copy()
    if prev is not None:
        shown[idx == prev] = TRANSP          # unchanged since the last frame: let it show through
    prev = idx
    q = Image.fromarray(shown, "P")
    q.putpalette(palette)
    if sc != 1:
        q = q.resize((w * sc, h * sc), Image.NEAREST)
    out_frames.append(q)

durations = [(80, 80, 90)[i % 3] for i in range(len(out_frames))]
out_frames[0].save(out, save_all=True, append_images=out_frames[1:], duration=durations, loop=0,
                   transparency=TRANSP, disposal=1, optimize=False)
print(out, f"{len(out_frames)} frames, {sum(durations) / 1000:.1f} s, {os.path.getsize(out) / 1e6:.2f} MB")
