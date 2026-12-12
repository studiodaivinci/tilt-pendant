"""The charging screen on the PC: stills of every state, a bounds-checked run, and a 34 s story as a GIF-ready folder.
Run from firmware/pendant:  python host/charge_test.py <scratch dir> [colorway 0-2]"""
import sys, os, subprocess, glob
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__)); S = sys.argv[1]; cw = sys.argv[2] if len(sys.argv) > 2 else "1"
src = os.path.join(HERE, "charge_test.cpp"); exe = os.path.join(S, "charge_test.exe"); san = os.path.join(S, "charge_san.exe")
subprocess.run(["clang", "-O2", "-std=c++17", src, "-o", exe], check=True)
subprocess.run(["clang", "-O1", "-std=c++17", "-fsanitize=undefined", "-fsanitize-trap=all", src, "-o", san], check=True)
for d in ("stills", "film"):
    p = os.path.join(S, "charge_" + d); os.makedirs(p, exist_ok=True)
    for f in glob.glob(p + "/*.ppm"): os.remove(f)
    subprocess.run([san, p, cw, d], check=True, stdout=subprocess.DEVNULL)     # traps on any out-of-range read or overflow
    print(subprocess.run([exe, p, cw, d], check=True, capture_output=True, text=True).stdout, end="")
fs = sorted(glob.glob(os.path.join(S, "charge_stills", "*.ppm"))); W = 384
sh = Image.new("RGB", (5 * (W + 10) + 10, -(-len(fs) // 5) * (W + 28) + 8), (40, 40, 44)); d = ImageDraw.Draw(sh)
for i, f in enumerate(fs):
    x, y = 10 + (i % 5) * (W + 10), (i // 5) * (W + 28) + 20
    sh.paste(Image.open(f).resize((W, W), Image.LANCZOS), (x, y)); d.text((x, y - 14), os.path.basename(f)[:-4], fill=(230, 230, 230))
sh.save(os.path.join(S, "charge_stills.png")); print("->", os.path.join(S, "charge_stills.png"))
