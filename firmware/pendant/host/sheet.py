"""Contact sheet of the harness's PPM frames: sheet.py <dir> <out.png> [scale]"""
import sys, glob, os
from PIL import Image, ImageDraw
d, out = sys.argv[1], sys.argv[2]
sc = int(sys.argv[3]) if len(sys.argv) > 3 else 2
files = sorted(glob.glob(os.path.join(d, "f*.ppm")))
cols = 5
rows = (len(files) + cols - 1) // cols
S = 160 * sc
sheet = Image.new("RGB", (cols * (S + 8) + 8, rows * (S + 28) + 8), (40, 40, 44))
dr = ImageDraw.Draw(sheet)
for i, f in enumerate(files):
    im = Image.open(f).resize((S, S), Image.NEAREST)
    x, y = 8 + (i % cols) * (S + 8), 8 + (i // cols) * (S + 28)
    sheet.paste(im, (x, y + 20))
    dr.text((x, y + 4), os.path.basename(f)[1:-4], fill=(220, 220, 220))
sheet.save(out)
print(out, sheet.size)
