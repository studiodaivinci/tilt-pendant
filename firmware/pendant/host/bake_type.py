"""Bakes the charging screen's lettering (Josefin Sans, SIL Open Font License: host/fonts/OFL.txt) into
src/modes/charge_type.h as 8-bit alpha bitmaps. Run from firmware/pendant:  python host/bake_type.py
Phrases are baked whole, so their letters keep the font's own kerning; only the digits are set one by one."""
import os
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
REG, SEMI = (os.path.join(HERE, "fonts", f"JosefinSans-{w}.ttf") for w in ("Regular", "SemiBold"))
BIG, WORD, SMALL, PCT = 58, 52, 18, 20          # px
Q = 8                                           # supersampling
TRACK = 0.4                                     # small text a little open: it is ~1.3 mm tall, light on dark

glyphs, data = [], bytearray()                  # (name, w, h, left bearing, top above the baseline, advance, offset)


def add(name, text, font, track=0.0):
    """Set at 8x and scaled down, so letters sit at fractions of a pixel and the spacing stays even."""
    W, H, BASE, X = 200 * Q, 100 * Q, 70 * Q, 20 * Q
    im = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(im)
    x = X
    for i, ch in enumerate(text):               # letter by letter, with the pair's kerning plus the tracking
        d.text((round(x), BASE), ch, font=font, fill=255, anchor="ls")
        if i + 1 < len(text):
            x += font.getlength(text[i:i + 2]) - font.getlength(text[i + 1]) + track * Q
        else:
            x += font.getlength(ch)
    im = im.resize((W // Q, H // Q), Image.BOX)
    box = im.getbbox()
    crop = im.crop(box)
    glyphs.append((name, crop.width, crop.height, box[0] - 20, 70 - box[1], round((x - X) / Q), len(data)))
    data.extend(crop.tobytes())


big, word, small, pct = (ImageFont.truetype(f, s * Q) for f, s in ((REG, BIG), (REG, WORD), (SEMI, SMALL), (SEMI, PCT)))
for c in "0123456789":
    add("B" + c, c, big)
for c in "0123456789":
    add("S" + c, c, small)
add("PCT", "%", pct)
add("FULL", "full", word)
add("LOW", "low", word)
add("OFF", "off", word)
for n, t in (("FULL_IN", "full in"), ("MIN", "min"), ("H", "h"), ("CHARGING", "charging"), ("ALMOST", "almost full"),
             ("CHARGE_ME", "charge me"), ("SWITCH_ON", "switch me on")):
    add(n, t, small, TRACK)

out = os.path.join(HERE, "..", "src", "modes", "charge_type.h")
with open(out, "w", encoding="utf8", newline="\n") as f:
    f.write("// Baked by host/bake_type.py: the charging screen's lettering, 8-bit alpha. Josefin Sans, Copyright 2010 The\n"
            "// Josefin Sans Project Authors, SIL Open Font License 1.1 (host/fonts/OFL.txt). Don't edit by hand.\n"
            "#pragma once\n#include <stdint.h>\nnamespace ctype {\n"
            "struct Glyph { uint8_t w, h; int8_t left; uint8_t top, adv; uint16_t at; };   // top: rows above the baseline\n")
    f.write("enum { " + ", ".join("G_" + g[0] for g in glyphs) + " };\n")   # G_: B0, LOW, MIN are Arduino macros
    f.write("static const Glyph GLYPH[] = {\n" + "".join(f"  {{{g[1]}, {g[2]}, {g[3]}, {g[4]}, {g[5]}, {g[6]}}},   // {g[0]}\n" for g in glyphs) + "};\n")
    f.write(f"static const uint8_t ALPHA[{len(data)}] = {{\n")
    for i in range(0, len(data), 32):
        f.write(" " + ",".join(str(b) for b in data[i:i + 32]) + ",\n")
    f.write("};\n}  // namespace ctype\n")
print(f"{len(glyphs)} glyphs, {len(data)} bytes ->", os.path.normpath(out))
