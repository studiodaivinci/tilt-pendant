"""The bar: casing design pass 3 (2026-11-13). A slim in-line pendant with no metal in the design.

Coordinates as case/pendant.py: origin = screen centre, +z toward the viewer, LCD glass front at z = 0, mm.
In-line layout: the board sits at the foot with its USB-C in the bottom end face; the battery lies above it (PCM end
down, next to the board); the sensor lies lengthwise behind the battery; the switch sits against the left wall.
The cord runs through the body behind the battery's top end, so the hanging adds no length.

    python case/bar.py            # builds every variant, prints sizes and the fit check
Writes case/out/routes/<name>/*.stl + meta.json for case/bar_render.py.
"""
from pathlib import Path
import math, sys, json
from shapely.geometry import Polygon
from build123d import (Vector, Wire, Face, Box, Cylinder, Pos, Rot, extrude, revolve, fillet, scale, export_stl, Axis)
from shapely.geometry import box as sbox
from shapely.ops import unary_union
from build123d import loft, Sphere, Cone
from routes import parts_canonical, tube, resample, OUT, GLASS_R, LIP_R, BAT_FRONT
from routes import glass as dome_glass

W = 11.3                 # half width: the board (20.12) + 0.24 clearance + 1.0 walls
Y_BOT = -12.5            # bottom end face: the USB-C shell (ends at -12.24) sits 0.26 inside it
BOARD_TOP = 10.06
GLASS_T = 1.0            # flat 19.0 mm mineral crystal, loaded from behind, held by a 0.5 mm lip
BAT_LEN = 3.0 + 0.3 + 25.3
SW_Y = 14.4              # the switch sits beside the battery's narrow PCM end
BX = 0.5                 # battery sits 0.5 right of centre: room for the switch on the left

def board_parts():
    keep = ("LCD", "PCB", "USB-C", "back parts", "standoff L", "standoff R", "button L", "button R")
    return {k: v for k, v in parts_canonical().items() if k in keep}

TUN_R = 1.9
SWB_Y, SWB_Z = 3.0, -5.65     # back switch: stands on its long edge behind the board, lever toward the back

def inline_parts(bf, switch="side"):
    """bf = z of the battery's front face."""
    y0 = BOARD_TOP + 0.6
    p = board_parts()
    p["battery PCM"] = Pos(BX, y0 + 1.5, bf - 2.0) * Box(12.5, 3.0, 4.0)
    p["battery cell"] = Pos(BX, y0 + 3.3 + 12.65, bf - 2.0) * Box(15.0, 25.3, 4.0)
    sz = bf - 4.0 - 0.2
    p["sensor PCB"] = Pos(0, y0 + 0.6 + 9.525, sz - 0.8) * Box(7.62, 19.05, 1.6)
    p["sensor chip"] = Pos(0, y0 + 0.6 + 8.8, sz - 1.6 - 0.5) * Box(3.0, 3.0, 1.0)
    if switch == "back":
        p["switch"] = Pos(0, SWB_Y, SWB_Z) * Box(6.7, 1.4, 2.7)
    else:
        p["switch"] = Pos(-W + 1.5 + 1.35, SW_Y, bf - 1.6) * Box(2.7, 6.7, 1.4)
    return p, y0 + BAT_LEN

def lapped_parts():
    """The thick, short alternative: the battery lies behind the board (as in Solitaire), lengthwise."""
    p = board_parts()
    y0 = -4.6                                   # just above the USB-C shell
    p["battery cell"] = Pos(0, y0 + 12.65, BAT_FRONT - 2.0) * Box(15.0, 25.3, 4.0)
    p["battery PCM"] = Pos(0, y0 + 25.6 + 1.5, BAT_FRONT - 2.0) * Box(12.5, 3.0, 4.0)
    p["sensor PCB"] = Pos(0, BOARD_TOP + 0.6 + 3.81, -2.2) * Box(19.05, 7.62, 1.6)       # above the board, in its layer
    p["sensor chip"] = Pos(0, BOARD_TOP + 0.6 + 3.81, -3.5) * Box(3.0, 3.0, 1.0)
    p["switch"] = Pos(-W + 1.0 + 1.35, 6.0, -7.0) * Box(2.7, 6.7, 1.4)      # beside the battery
    return p, y0 + BAT_LEN

# ------------------------------------------------------------------ bodies
def yz_prism(pts):
    return extrude(Face(Wire.make_polygon([Vector(0, y, z) for y, z in pts], close=True)), 40, both=True)

def slab(F, zc, y_top, corner=(5.5, 3.0), front_r=0.5, back_r=None):
    """corner = (bottom radius, top radius). The bottom pair echoes the round screen."""
    L, T = y_top - Y_BOT, F - zc
    b = Pos(0, (y_top + Y_BOT) / 2, (F + zc) / 2) * Box(2 * W, L, T)
    b = fillet([e for e in b.edges().filter_by(Axis.Z) if e.center().Y < 0], corner[0])
    b = fillet([e for e in b.edges().filter_by(Axis.Z) if e.center().Y > y_top - 0.01 and abs(e.center().X) > W - 0.01], corner[1])
    if front_r:
        b = fillet(b.faces().sort_by(Axis.Z)[-1].edges(), front_r)
    if back_r:
        b = fillet(b.faces().sort_by(Axis.Z)[0].edges(), back_r)
    return b

def shore(b, F, y_r, F_low, front_r=0.5):
    """The inkstone move: above y_r the face is a flat land at F; below it the face tips in one plane down to F_low
    at the foot. One crisp line crosses the bar, and the round well ends up deepest on its uphill side."""
    k = (F - F_low) / (y_r - Y_BOT)
    b = b - yz_prism([(y_r, F), (Y_BOT - 2, F - k * (y_r - Y_BOT + 2)), (Y_BOT - 2, F + 5), (y_r, F + 5)])
    tops = [f for f in b.faces() if f.normal_at(f.center()).Z > 0.9 and f.center().Z > 0]
    seen = {}
    for f in tops:
        for e in f.edges():
            c = e.center(); key = (round(c.X, 3), round(c.Y, 3), round(c.Z, 3))
            seen.setdefault(key, []).append(e)
    rim = [v[0] for v in seen.values() if len(v) == 1]          # the outline; the shared crease stays crisp
    return fillet(rim, front_r)

def half_width(y, y_top, w_top, y0=14.0):
    """Tapered outline: full width round the screen, easing in to w_top at the cord end."""
    if y <= y0: return W
    t = (y - y0) / (y_top - y0)
    return W - (W - w_top) * (1 - math.cos(math.pi * t)) / 2

def tapered(F, zc, y_top, w_top, corner=(5.5, 2.4), front_r=0.5, n=420):
    """Same construction as slab(), for an outline that narrows toward the top: lofted offset sections."""
    ys = [Y_BOT + (y_top - Y_BOT) * i / 160 for i in range(161)]
    raw = Polygon([(half_width(y, y_top, w_top), y) for y in ys] + [(-half_width(y, y_top, w_top), y) for y in reversed(ys)])
    low = raw.intersection(sbox(-20, Y_BOT - 1, 20, 4)).buffer(-corner[0], quad_segs=24).buffer(corner[0], quad_segs=24)
    high = raw.intersection(sbox(-20, -4, 20, y_top + 1)).buffer(-corner[1], quad_segs=24).buffer(corner[1], quad_segs=24)
    plan = unary_union([low, high])
    secs = [(F - front_r * (1 - math.cos(t)), front_r * (1 - math.sin(t))) for t in [math.radians(a_) for a_ in (0, 22, 45, 68, 90)]]
    secs.append((zc, 0.0))
    faces = []
    for z, inset in secs:
        sec = plan.buffer(-inset, join_style=1, quad_segs=24) if inset > 1e-6 else plan
        faces.append(Face(Wire.make_polygon([Vector(x, y, z) for x, y in resample(sec, n)], close=True)))
    return loft(faces, ruled=True)

def xz_prism(pts, ym, half):
    return extrude(Face(Wire.make_polygon([Vector(x, ym, z) for x, z in pts], close=True)), half, both=True)

def lens_back(b, F, zc, z_e, y_top, land=0.0, r_top=1.2, r_foot=1.2):
    """Keep the flat face; belly the back. Cross-section: a straight edge band from the face down to z_e, then a
    quarter-ellipse shoulder each side down to a flat land (half width `land`) at zc, so the bar sits true on the
    chest. Constant along the length, like a drawn bar; the spine rolls up at the two ends (r_top, r_foot)."""
    L = y_top - Y_BOT; ym = (y_top + Y_BOT) / 2; a_ = W + 0.02 - land
    arc = [(land + a_ * math.cos(t), z_e - (z_e - zc) * math.sin(t)) for t in [math.pi / 2 * i / 40 for i in range(41)]]
    sec = [(W + 2, F + 3), (W + 2, z_e)] + arc + [(-x, z) for x, z in reversed(arc)] + [(-W - 2, z_e), (-W - 2, F + 3)]
    b = b & xz_prism(sec, ym, L / 2 + 3)
    side = [(Y_BOT - 0.01, F + 3)]
    side += [(Y_BOT - 0.01 + r_foot * (1 - math.cos(t)), zc - 0.01 + r_foot * (1 - math.sin(t))) for t in [math.pi / 2 * i / 16 for i in range(17)]]
    side += [(y_top + 0.01 - r_top * (1 - math.sin(t)), zc - 0.01 + r_top * (1 - math.cos(t))) for t in [math.pi / 2 * i / 16 for i in range(17)]]
    side += [(y_top + 0.01, F + 3)]
    return b & yz_prism(side)

def back_lever(zc):
    """Back switch: a slot through the back land and a shallow fingernail dimple; the lever ends below the surface."""
    slot = Pos(0, SWB_Y, zc + 0.6) * Box(3.6, 1.3, 1.6) + Pos(0, SWB_Y, zc - 3.3) * Sphere(4.0)
    lever = Pos(-0.9, SWB_Y, zc + 0.85) * Box(1.2, 0.9, 1.1)
    return slot, lever

def plan_outline(y_top, corner):
    raw = sbox(-W, Y_BOT, W, y_top)
    low = raw.intersection(sbox(-20, Y_BOT - 1, 20, 4)).buffer(-corner[0], quad_segs=32).buffer(corner[0], quad_segs=32)
    high = raw.intersection(sbox(-20, -4, 20, y_top + 1)).buffer(-corner[1], quad_segs=32).buffer(corner[1], quad_segs=32)
    return unary_union([low, high])

def almond(Fe, h, zc, edge, y_top, land=3.0, corner=(5.5, 3.0), arris=0.45, r_top=3.0, r_foot=1.6, r_front=0.6):
    """A drawn bar with an almond section: the face is crowned across its width (Fe at the edges, Fe + h on the
    centre line), the back bellies down to a flat land, and the two meet in a thin edge band. Cut to the plan
    outline; the spine rolls over at both ends."""
    ym = (y_top + Y_BOT) / 2; L = y_top - Y_BOT; z_e = Fe - edge; a_ = W - land
    crown = [(-W + 2 * W * i / 80, Fe + h * (1 - ((-W + 2 * W * i / 80) / W) ** 2)) for i in range(81)]
    arc = [(land + a_ * math.cos(t), z_e - (z_e - zc) * math.sin(t)) for t in [math.pi / 2 * i / 40 for i in range(41)]]
    sec = Polygon(crown + arc + [(-x, z) for x, z in reversed(arc)])
    sec = sec.buffer(-arris, quad_segs=10).buffer(arris, quad_segs=10)
    b = xz_prism(list(sec.exterior.coords)[:-1], ym, L / 2 + 3)
    pl = plan_outline(y_top, corner)
    b = b & extrude(Face(Wire.make_polygon([Vector(x, y, 0) for x, y in list(pl.exterior.coords)[:-1]], close=True)), 30, both=True)
    T = Fe + h
    q = [math.pi / 2 * i / 16 for i in range(17)]
    side = [(Y_BOT - 0.01 + r_front * (1 - math.sin(t)), T + 0.01 - r_front * (1 - math.cos(t))) for t in q]
    side += [(Y_BOT - 0.01 + r_foot * (1 - math.cos(t)), zc - 0.01 + r_foot * (1 - math.sin(t))) for t in q]
    side += [(y_top + 0.01 - r_top * (1 - math.sin(t)), zc - 0.01 + r_top * (1 - math.cos(t))) for t in q]
    side += [(y_top + 0.01 - r_front * (1 - math.cos(t)), T + 0.01 - r_front * (1 - math.sin(t))) for t in q]
    return b & yz_prism(side)

def well(F, rim_r):
    """Everything removed at the screen: LCD pocket, glass seat, the opening, and the sloped flange up to the face."""
    prof = [(0, 1.0), (LIP_R, 1.0), (LIP_R, GLASS_T + 0.55), (rim_r, F), (rim_r, F + 2), (0, F + 2)]
    flange = revolve(Face(Wire.make_polygon([Vector(x, 0, z) for x, z in prof], close=True)), Axis.Z, 360)
    return flange + Pos(0, 0, -1.5) * Cylinder(10.3, 3.04) + Pos(0, 0, 0.54) * Cylinder(GLASS_R + 0.06, 1.08)

def usb_slot():
    o = Box(9.7, 6.0, 3.8); o = fillet(o.edges().filter_by(Axis.Y), 1.2)
    return Pos(0, -13.2, -4.2) * o

def flat_glass():
    return Pos(0, 0, 0.05 + GLASS_T / 2) * Cylinder(GLASS_R, GLASS_T)

def u_tunnel(y_top, zt, half=3.2, r=1.3):
    """The cord goes in one hole in the top end, round a bend inside the body and out of the other."""
    yu = y_top - 2.0
    pts = [(half, y_top + 2, zt), (half, yu, zt)]
    pts += [(half * math.cos(a), yu - half * math.sin(a), zt) for a in [math.pi * i / 14 for i in range(1, 14)]]
    pts += [(-half, yu, zt), (-half, y_top + 2, zt)]
    return tube(pts, r)

def lever_parts(y, z, wx=W):
    """The lever ends flush with the edge, inside a fingernail dimple, so nothing breaks the outline."""
    slot = Pos(-wx + 0.6, y, z) * Box(2.4, 3.4, 1.3) + Pos(-wx - 2.4, y, z) * Sphere(3.0)
    lever = Pos(-wx + 0.75, y - 0.8, z) * Box(1.5, 1.1, 0.8)
    return slot, lever

def point_hole(y_top, zt):
    """Both strands of the cord leave through one hole in the middle of the top end; inside they loop round a post."""
    return Pos(0, y_top - 2.0, zt) * Rot(90, 0, 0) * Cylinder(1.5, 6.0) + Pos(0, y_top - 4.6, zt) * Sphere(2.1)

# ------------------------------------------------------------------ fit check
WALL = {"LCD": None, "PCB": None, "USB-C": None, "switch": 0.0, "standoff L": 0.6, "standoff R": 0.6}

def fit(name, outer, parts, extra=None, glass_over=0.0):
    bad = []
    for pn, p in parts.items():
        w = WALL.get(pn, 0.9)
        if w is None or w == 0.0:
            grown = p
        else:
            bb = p.bounding_box(); c = (bb.min + bb.max) * 0.5
            grown = Pos(c.X, c.Y, c.Z) * Box(bb.size.X + 2 * w, bb.size.Y + 2 * w, bb.size.Z + 2 * w)
        v = (grown - outer).volume
        if v > 0.5:
            bad.append(f"{pn} pokes out {v:.1f} mm3")
    names = list(parts)
    for i, a_ in enumerate(names):                    # parts must not overlap each other
        for b_ in names[i + 1:]:
            if {a_, b_} <= {"LCD", "PCB", "USB-C", "back parts", "standoff L", "standoff R", "button L", "button R"}:
                continue
            v = (parts[a_] & parts[b_]).volume
            if v > 0.05:
                bad.append(f"{a_} hits {b_} {v:.1f} mm3")
    for en, e in (extra or {}).items():               # the cord tunnel must clear every part and stay inside the body
        for pn, p in parts.items():
            v = (e & p).volume
            if v > 0.05:
                bad.append(f"{en} hits {pn} {v:.1f} mm3")
    bb = outer.bounding_box()
    size = [round(bb.size.X, 1), round(bb.size.Y, 1), round(bb.size.Z, 1)]
    print(f"{name:8s} {size[0]:5.1f} x {size[1]:5.1f} x {size[2]:5.1f} mm   volume {outer.volume / 1000:5.2f} cm3   "
          f"fit: {'ok' if not bad else '; '.join(bad)}")
    return {"size": size, "volume_cm3": round(outer.volume / 1000, 2), "problems": bad}

# ------------------------------------------------------------------ the variants
def v_stick():
    """INK STICK (safe): a flat slab, crisp small radii, the well at the foot, the cord through a cross tunnel."""
    F = 1.55; bf = F - 0.9
    parts, bat_top = inline_parts(bf)
    y_top = bat_top + 1.2; zc = -7.45
    outer = slab(F, zc, y_top, corner=(2.0, 2.0), front_r=0.45, back_r=1.0)
    ty, tz = y_top - 3.0, bf - 4.0 - 0.3 - 1.5
    tun = Pos(0, ty, tz) * Rot(0, 90, 0) * Cylinder(1.5, 40)
    slot, lever = lever_parts(SW_Y, bf - 1.6)
    body = outer - well(F, LIP_R + 0.3) - usb_slot() - tun - slot
    meta = {"hang": "tunnel", "tunnel": [0, ty, tz], "halfwidth": W, "y_top": y_top, "F": F, "back": zc}
    return {"body": body, "glass": flat_glass(), "lever": lever}, parts, outer, {"tunnel": tun}, meta

def lens_route(F, zc=-7.9, edge=3.7, land=3.0, front_r=0.5, w_top=None, r_top=3.0, r_foot=1.6, corner=(5.5, 3.0), ramp=None, bf=None, hang="point"):
    bf = F - 0.95 if bf is None else bf
    parts, bat_top = inline_parts(bf, switch="back")
    y_top = bat_top + (1.2 if w_top is None else 1.6)
    if ramp:
        base = shore(slab(F, zc, y_top, corner=corner, front_r=None), F, y_top - ramp[0], ramp[1], front_r)
    else:
        base = slab(F, zc, y_top, corner=corner, front_r=front_r) if w_top is None else tapered(F, zc, y_top, w_top, front_r=front_r)
    outer = lens_back(base, F, zc, F - edge, y_top, land=land, r_top=r_top, r_foot=r_foot)
    slot, lever = back_lever(zc)
    if hang == "tunnel":
        # Side-to-side tunnel behind the top of the battery (the sensor ends 9 mm lower). 3.8 mm bore, as on v2, so
        # a cord, a band or a fine chain's end ring passes. Its mouths open on the back shoulders, below the edge
        # band, so the face and the edge stay unbroken.
        ty, tz = y_top - 1.2 - TUN_R - 0.86, bf - 4.0 - 0.6 - TUN_R
        tun = Pos(0, ty, tz) * Rot(0, 90, 0) * Cylinder(TUN_R, 40)
        meta = {"hang": "tunnel", "tunnel": [0, ty, tz], "halfwidth": W, "y_top": y_top, "F": F, "back": zc, "edge": edge}
    else:
        zt = bf - 4.0 - 0.6 - 2.1
        tun = point_hole(y_top, zt)
        meta = {"hang": "point", "exit": [0, y_top, zt], "y_top": y_top, "F": F, "back": zc, "edge": edge}
    return outer, parts, tun, slot, lever, meta

def v_ink(F=2.25, **kw):
    """INKSTONE (bold): flat honed face, bellied back with a thin edge, a sloped flange down to the glass; the cord
    enters the top."""
    outer, parts, tun, slot, lever, meta = lens_route(F, **kw)
    body = outer - well(F, 10.3) - usb_slot() - tun - slot
    return {"body": body, "glass": flat_glass(), "lever": lever}, parts, outer, {"tunnel": tun}, meta

def v_shore(F=2.95, land_len=20.0, F_low=1.55, slope=22.0, **kw):
    """INKSTONE, with the shore: the top 20 mm of the face is a flat land; one line crosses the bar and the rest tips
    down toward the foot, so the well is deepest uphill and almost flush at the bottom. Thick end up, thin end down."""
    y_top = BOARD_TOP + 0.6 + BAT_LEN + 1.2; y_r = y_top - land_len
    k = (F - F_low) / (y_r - Y_BOT)
    bf = F - k * (y_r - (BOARD_TOP + 0.6)) - 0.97          # 0.95 of wall over the battery's low end
    outer, parts, tun, slot, lever, meta = lens_route(F, edge=F + 1.45, ramp=(land_len, F_low), bf=bf, hang="tunnel", **kw)
    meta["crease"] = y_r
    rise = F + 0.3 - (GLASS_T + 0.55)
    prof = [(0, 1.0), (LIP_R, 1.0), (LIP_R, GLASS_T + 0.55), (LIP_R + rise / math.tan(math.radians(slope)), F + 0.3), (0, F + 0.3)]
    cut = Rot(0, 0, -90) * revolve(Face(Wire.make_polygon([Vector(x, 0, z) for x, z in prof], close=True)), Axis.Z, 360)   # seam at 6 o'clock
    cut = cut + Pos(0, 0, -1.5) * Cylinder(10.3, 3.04) + Pos(0, 0, 0.54) * Cylinder(GLASS_R + 0.06, 1.08)
    body = outer - cut - usb_slot() - tun - slot
    meta["foot"] = F_low
    return {"body": body, "glass": flat_glass(), "lever": lever}, parts, outer, {"tunnel": tun}, meta

def v_full():
    """INKSTONE, fuller: the same face and edge, 1.3 mm more belly. The thick in-line version."""
    return v_ink(zc=-9.2, land=2.0)

def v_flush():
    """Same section, the crystal flush with the face (no well): 1.2 mm slimmer. The glass goes in from the front."""
    F = 0.05 + GLASS_T
    outer, parts, tun, slot, lever, meta = lens_route(F, zc=-7.9, edge=3.5)
    body = outer - Pos(0, 0, -1.5) * Cylinder(10.3, 3.04) - Pos(0, 0, 1.0) * Cylinder(GLASS_R + 0.06, 2.0) - usb_slot() - tun - slot
    return {"body": body, "glass": flat_glass(), "lever": lever}, parts, outer, {"tunnel": tun}, meta

def v_dome():
    """Same section, a domed crystal standing proud of the face: a drop on the stone."""
    F = 1.75
    outer, parts, tun, slot, lever, meta = lens_route(F, zc=-7.9, edge=3.7)
    g = dome_glass()
    opening = Pos(0, 0, F + 1.5 - 0.35) * Cylinder(LIP_R, 3.0) + Pos(0, 0, F) * Cone(LIP_R, LIP_R + 0.35, 0.35 * 2)
    body = outer - Pos(0, 0, -1.5) * Cylinder(10.3, 3.04) - Pos(0, 0, 0.03) * g - Pos(0, 0, 0.54) * Cylinder(GLASS_R + 0.06, 1.08) - opening - usb_slot() - tun - slot
    return {"body": body, "glass": g, "lever": lever}, parts, outer, {"tunnel": tun}, meta

def v_almond(Fe=1.55, h=1.2, zc=-7.9, edge=3.0, face="well", **kw):
    """BATON (the crowned alternative): an almond-section bar. The round well meets the crowned face in a saddle
    rim: deep at the top and bottom of the circle, shallow at the sides. Switch on the back; nothing on the edges."""
    bf = Fe + h * (1 - (8.0 / W) ** 2) - 1.1
    parts, bat_top = inline_parts(bf, switch="back")
    y_top = bat_top + 1.2
    outer = almond(Fe, h, zc, edge, y_top, **kw)
    zt = bf - 4.0 - 0.6 - 2.1
    tun = point_hole(y_top, zt)
    slot, lever = back_lever(zc)
    F = Fe + h
    if face == "dome":
        g = dome_glass()
        cut = (Pos(0, 0, -1.5) * Cylinder(10.3, 3.04) + Pos(0, 0, 0.03) * g + Pos(0, 0, 0.54) * Cylinder(GLASS_R + 0.06, 1.08)
               + Pos(0, 0, 5.0) * Cylinder(LIP_R, 7.2) + Pos(0, 0, 1.75 + 2.0) * Cone(LIP_R, LIP_R + 4.0, 4.0))
    else:
        g = flat_glass(); cut = well(F, 10.3)
    body = outer - cut - usb_slot() - tun - slot
    meta = {"hang": "point", "exit": [0, y_top, zt], "y_top": y_top, "F": F, "back": zc, "edge": edge}
    return {"body": body, "glass": g, "lever": lever}, parts, outer, {"tunnel": tun}, meta

def v_drop():
    """BATON with a domed crystal standing proud of the face: a drop on the stone."""
    return v_almond(face="dome")

def v_glass():
    """NIGHT GLASS (wild): the whole face is one smoked sheet; the body is a tray with a hairline rim."""
    F = 0.05 + GLASS_T
    outer, parts, tun, slot, lever, meta = lens_route(F, front_r=0.25, zc=-7.9, edge=3.5)
    y_top = meta["y_top"]; ym = (y_top + Y_BOT) / 2; L = y_top - Y_BOT
    def sheet(inset, z0, z1):
        s = Pos(0, ym, (z0 + z1) / 2) * Box(2 * (W - inset), L - 2 * inset, z1 - z0)
        s = fillet([e for e in s.edges().filter_by(Axis.Z) if e.center().Y < 0], 5.5 - inset)
        return fillet([e for e in s.edges().filter_by(Axis.Z) if e.center().Y > y_top - 1 and abs(e.center().X) > W - 1], 3.0 - inset)
    body = outer - sheet(0.6, 0.05, F + 1) - Pos(0, 0, -1.5) * Cylinder(10.3, 3.2) - usb_slot() - tun - slot
    plate = sheet(0.64, 0.07, F)
    mask = Pos(0, 0, 0.035) * (Cylinder(10.6, 0.03) - Cylinder(LIP_R, 0.1))
    return {"body": body, "plate": plate, "mask": mask, "lever": lever}, parts, outer, {"tunnel": tun}, meta

def v_short():
    """SHORT (the thick alternative): battery behind the board. Flat back with soft edges; a lens back cannot hold
    the battery's corners."""
    F = 2.25
    parts, bat_top = lapped_parts()
    y_top = bat_top + 2.0; zc = BAT_FRONT - 4.0 - 1.2
    outer = slab(F, zc, y_top, corner=(5.5, 3.0), front_r=0.5, back_r=2.0)
    zt = -2.2
    tun = Pos(0, y_top - 2.6, zt) * Rot(0, 90, 0) * Cylinder(1.4, 40)
    slot, lever = lever_parts(6.0, -7.0)
    body = outer - well(F, 10.3) - usb_slot() - tun - slot
    meta = {"hang": "tunnel", "tunnel": [0, y_top - 2.6, zt], "halfwidth": W, "y_top": y_top, "F": F, "back": zc}
    return {"body": body, "glass": flat_glass(), "lever": lever}, parts, outer, {"tunnel": tun}, meta

def v_toki(F=2.25):
    """INKSTONE, tapered: the same section, but the outline narrows from 22.6 at the screen to 18.8 at the cord."""
    outer, parts, tun, slot, lever, meta = lens_route(F, w_top=9.4)
    body = outer - well(F, 10.3) - usb_slot() - tun - slot
    return {"body": body, "glass": flat_glass(), "lever": lever}, parts, outer, {"tunnel": tun}, meta

VARIANTS = {"stick": v_stick, "ink": v_ink, "shore": v_shore, "full": v_full, "flush": v_flush, "dome": v_dome, "toki": v_toki, "almond": v_almond, "drop": v_drop,
            "glass": v_glass, "short": v_short}

if __name__ == "__main__":
    # 'shore' is the chosen case: case/shore.py builds the real shells into the same folder, so it is skipped here
    # unless asked for by name (which would overwrite the real shells with this design-study version).
    for name in (sys.argv[1:] or [n for n in VARIANTS if n != "shore"]):
        solids, parts, outer, extra, meta = VARIANTS[name]()
        meta.update(fit(name, outer, parts, extra))
        d = OUT / name; d.mkdir(parents=True, exist_ok=True)
        for f in d.glob("*.stl"):
            f.unlink()
        solids["usb"] = Pos(0, -8.9, -4.21) * Box(8.94, 6.6, 3.2) - Pos(0, -10.5, -4.21) * Box(8.3, 6.6, 2.5)
        core = None                                   # what shows through a translucent body: the parts, as dark blocks
        for pn in ("battery cell", "battery PCM", "sensor PCB", "PCB", "back parts", "USB-C", "switch"):
            core = parts[pn] if core is None else core + parts[pn]
        solids["core"] = core
        for k, s in solids.items():
            export_stl(s, str(d / f"{k}.stl"), tolerance=0.01, angular_tolerance=0.06)
        (d / "meta.json").write_text(json.dumps(meta, indent=1))
