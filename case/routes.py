"""Casing routes, second design pass (2026-11-12). Concept-level bodies around the fixed parts, at true scale.

Coordinates as case/pendant.py: origin = screen centre, +z toward the viewer, LCD glass front at z = 0, mm.
New inner layout ("side by side"): the sensor lies beside the battery in one layer instead of between the board and
the battery. Canonical frame: USB-C tab down (-y), battery across the top, sensor across the bottom behind the USB-C.
Routes that hang tall rotate the whole assembly +90 deg (USB-C to the right, battery left, PCM end up).

    python case/routes.py            # builds every route, prints sizes and the fit check
Writes case/out/routes/<route>/*.stl for case/routes_render.py.
"""
from pathlib import Path
import math, sys, json
import numpy as np
from shapely.geometry import Polygon, Point, box as sbox
from shapely.ops import unary_union
from build123d import (Vector, Edge, Wire, Face, Solid, Box, Cylinder, Cone, Sphere, Torus, Pos, Rot, Plane, loft,
                       extrude, revolve, fillet, chamfer, export_stl, Axis, Compound)

OUT = Path(__file__).parent / "out" / "routes"

# ------------------------------------------------------------------ the fixed parts (canonical frame, USB-C down)
PCB_BACK = -2.61
BAT_FRONT = -5.26                # just behind the brass standoffs (they end at -5.11)
BAT_T = 4.0
SENSOR_T, CHIP_H = 1.6, 1.0
SEN_BACK = -5.96                 # sensor's pad side, just behind the USB-C shell (ends at -5.81)
IN_H = 0.3 + 15.0 + 0.4 + 7.62 + 0.3          # inner height: battery over sensor
Y_IN_TOP = IN_H / 2
BAT_Y0 = Y_IN_TOP - 0.3 - 15.0   # battery spans BAT_Y0 .. BAT_Y0 + 15
SEN_Y1 = -Y_IN_TOP + 0.3 + 7.62  # sensor spans -Y_IN_TOP + 0.3 .. SEN_Y1
GLASS_R, GLASS_EDGE, GLASS_MID = 9.5, 1.0, 3.0     # flat-back domed mineral crystal, 19.0 mm (Esslinger sells 0.5 mm steps)
LIP_R = 8.8                      # opening in front of the glass: hides the LCD border, holds the glass in
RIM_Z = 0.05 + GLASS_EDGE + 0.8  # front face of the bezel (table)

def prism(poly, z0, z1):
    zm = (z0 + z1) / 2          # both ways from the middle: the face's normal can point either way (fixed 2026-11-13:
    pts = [Vector(x, y, zm) for x, y in list(poly.exterior.coords)[:-1]]     # the PCB used to come out 0.8 mm too low)
    return extrude(Face(Wire.make_polygon(pts, close=True)), (z1 - z0) / 2, both=True)

def parts_canonical():
    p = {
        "LCD": Pos(0, 0, -0.905) * Cylinder(10.06, 1.81),
        "PCB": prism(unary_union([Point(0, 0).buffer(10.06, quad_segs=24), sbox(-6.6, -12.0, 6.6, -5)]), -2.61, -1.81),
        "USB-C": Pos(0, -8.565, -4.21) * Box(8.94, 7.35, 3.2),
        "back parts": Pos(0, 0, PCB_BACK - 0.725) * Cylinder(9.0, 1.45) - Pos(0, -9, -3.3) * Box(10, 9, 2),
        "standoff L": Pos(-5.795, 5.71, -3.86) * Cylinder(1.5, 2.5),
        "standoff R": Pos(5.795, 5.71, -3.86) * Cylinder(1.5, 2.5),
        "button L": Pos(-5.795, 0.8, -3.51) * Box(3.4, 2.9, 1.8),
        "button R": Pos(5.795, 0.8, -3.51) * Box(3.4, 2.9, 1.8),
        "battery cell": Pos(-1.5, BAT_Y0 + 7.5, BAT_FRONT - BAT_T / 2) * Box(25.3, 15.0, BAT_T),
        "battery PCM": Pos(12.65, BAT_Y0 + 7.5, BAT_FRONT - BAT_T / 2) * Box(3.0, 12.5, BAT_T),
        "sensor PCB": Pos(0, SEN_Y1 - 3.81, SEN_BACK - SENSOR_T / 2) * Box(19.05, 7.62, SENSOR_T),
        "sensor chip": Pos(-0.6, SEN_Y1 - 3.81, SEN_BACK - SENSOR_T - CHIP_H / 2) * Box(3.0, 3.0, CHIP_H),
    }
    return p

def rot90(s):          # canonical -> tall: USB-C to the right, battery left, PCM end up
    return Rot(0, 0, 90) * s

# ------------------------------------------------------------------ shared front: glass, bezel, screen opening
def glass():
    sag = GLASS_MID - GLASS_EDGE
    R = (GLASS_R ** 2 + sag ** 2) / (2 * sag)
    cap = Pos(0, 0, 0.05 + GLASS_MID - R) * Sphere(R) & Pos(0, 0, 0.05 + GLASS_EDGE + 10) * Cylinder(GLASS_R, 20)
    return Pos(0, 0, 0.05 + GLASS_EDGE / 2) * Cylinder(GLASS_R, GLASS_EDGE) + cap

def dome_z(r):
    sag = GLASS_MID - GLASS_EDGE
    R = (GLASS_R ** 2 + sag ** 2) / (2 * sag)
    return 0.05 + GLASS_MID - R + math.sqrt(R * R - r * r)

def bezel(outer_r=10.6, top=RIM_Z):
    """Polished ring: holds the glass edge down and puts a bright hairline round the liquid."""
    z0 = dome_z(LIP_R) + 0.03
    if outer_r <= GLASS_R:      # hairline: a chamfered ring that sits on the glass inside the stone's table
        pts = [(LIP_R, z0), (LIP_R + 0.75, top), (outer_r, top), (outer_r, dome_z(outer_r) + 0.03)]
    else:
        pts = [(LIP_R, z0), (LIP_R + 0.75, top), (outer_r, top), (outer_r, 0.05 + GLASS_EDGE), (GLASS_R + 0.02, 0.05 + GLASS_EDGE),
               (GLASS_R + 0.02, dome_z(GLASS_R - 0.2))]
    w = Wire.make_polygon([Vector(x, 0, z) for x, z in pts], close=True)
    return revolve(Face(w), Axis.Z, 360)

def front_cut(outer_r=10.6):
    """Remove the body where the glass, the bezel and the screen go."""
    return (Pos(0, 0, 10) * Cylinder(outer_r, 20.0 + 0.1) + Pos(0, 0, -1) * Cylinder(10.3, 3)
            + Pos(0, 0, 0.55) * Cylinder(GLASS_R + 0.06, 1.1))

# ------------------------------------------------------------------ outlines
def superellipse(a, b, n, m=None, k=220):
    m = m or n
    pts = []
    for t in np.linspace(0, 2 * np.pi, k, endpoint=False):
        c, s = np.cos(t), np.sin(t)
        pts.append((a * np.sign(c) * abs(c) ** (2 / n), b * np.sign(s) * abs(s) ** (2 / m)))
    return Polygon(pts).buffer(0)

def octagon(a, b, c):
    return Polygon([(a - c, -b), (a, -b + c), (a, b - c), (a - c, b), (-a + c, b), (-a, b - c), (-a, -b + c), (-a + c, -b)])

def resample(poly, n=120):
    ring = poly.exterior
    if not ring.is_ccw:
        ring = Polygon(list(ring.coords)[::-1]).exterior
    L = ring.length
    best = min(np.linspace(0, L, 1500), key=lambda d: (abs(ring.interpolate(d).x) + (ring.interpolate(d).y > 0) * 99))
    return [ring.interpolate((best + L * i / n) % L).coords[0] for i in range(n)]

def smooth_loft(plan, profile):
    faces = []
    for z, inset in profile:
        sec = plan.buffer(-inset, join_style=1, quad_segs=32)
        faces.append(Face(Wire([Edge.make_spline([Vector(x, y, z) for x, y in resample(sec)], periodic=True)])))
    return loft(faces, ruled=False)

def facet_loft(sections):
    """sections: [(z, (a, b, c))] octagons, front to back. Flat facets between them."""
    faces = [Face(Wire.make_polygon([Vector(x, y, z) for x, y in list(octagon(*abc).exterior.coords)[:-1]], close=True))
             for z, abc in sections]
    return loft(faces, ruled=True)

def dome_trim(r0, k, top=RIM_Z):
    """A front that is flat to r0 and falls away beyond it (keeps the bezel seat flat and the shoulders soft)."""
    curve = [Vector(r, 0, top - k * (r - r0) ** 2) for r in np.linspace(r0, 40, 40)]
    w = Wire([Edge.make_line(Vector(0, 0, -30), Vector(0, 0, top)), Edge.make_line(Vector(0, 0, top), curve[0]),
              Edge.make_spline(curve), Edge.make_line(curve[-1], Vector(40, 0, -30)),
              Edge.make_line(Vector(40, 0, -30), Vector(0, 0, -30))])
    return revolve(Face(w), Axis.Z, 360)

def tube_x(y, z, r, length=60):
    return Pos(0, y, z) * Rot(0, 90, 0) * Cylinder(r, length)

def usb_cut(side):
    """USB-C opening with a counterbore for the plug's overmold. side: 'down' (canonical) or 'right' (tall routes)."""
    o = Box(9.7, 6.0, 3.8); o = fillet(o.edges().filter_by(Axis.Y), 1.2)
    c = Box(11.8, 3.0, 6.2); c = fillet(c.edges().filter_by(Axis.Y), 2.4)
    s = Pos(0, -13.2, -4.2) * o + Pos(0, -14.3, -4.2) * c
    return rot90(s) if side == "right" else s

# ------------------------------------------------------------------ fit check
def fit_report(name, outer, parts, wall=0.9):
    bad = []
    for pn, p in parts.items():
        bb = p.bounding_box()
        _c = (bb.min + bb.max) * 0.5; grown = Pos(_c.X, _c.Y, _c.Z) * Box(bb.size.X + 2 * wall, bb.size.Y + 2 * wall, bb.size.Z + 2 * wall)
        if pn in ("LCD", "PCB", "USB-C"):       # these meet the surface on purpose (screen, port)
            grown = p
        v = (grown - outer).volume
        if v > 0.5:
            bad.append(f"{pn} {v:.1f}")
    bb = outer.bounding_box()
    print(f"{name:10s} {bb.size.X:5.1f} x {bb.size.Y:5.1f} x {bb.size.Z:5.1f} mm  (+{0.05 + GLASS_MID - RIM_Z:.1f} glass crown)  "
          f"volume {outer.volume / 1000:.2f} cm3   fit: {'ok' if not bad else 'TIGHT ' + ', '.join(bad)}")
    return {"size": [round(bb.size.X, 1), round(bb.size.Y, 1), round(bb.size.Z, 1)], "volume_cm3": round(outer.volume / 1000, 2),
            "tight": bad}

def write(name, solids, meta):
    d = OUT / name; d.mkdir(parents=True, exist_ok=True)
    for f in d.glob("*.stl"):
        f.unlink()
    for k, s in solids.items():
        export_stl(s, str(d / f"{k}.stl"), tolerance=0.01, angular_tolerance=0.08)
    (d / "meta.json").write_text(json.dumps(meta, indent=1))

# ------------------------------------------------------------------ routes
A_T, B_T = 17.25, 12.95          # half-length, half-width of the stone (the parts set these)
GIRDLE_Z = -4.6                  # where the stone ends and its setting begins (the battery layer starts at -5.26)
BACK_Z = BAT_FRONT - BAT_T - 1.2

def tube(points, r):
    pieces = [Pos(*p) * Sphere(r) for p in points]
    for p0, p1 in zip(points, points[1:]):
        va, vb = Vector(*p0), Vector(*p1)
        if (vb - va).length > 1e-6:
            pieces.append(Solid.make_cylinder(r, (vb - va).length, Plane(origin=va, z_dir=vb - va)))
    out = pieces[0]
    for q in pieces[1:]:
        out = out + q
    return out

CROWN = [(RIM_Z, (11.9, 11.3, 4.6)),             # table
         (0.95, (14.3, 11.85, 3.6)),            # first step: shallow
         (-1.2, (16.0, 12.4, 2.7)),             # second step: steeper
         (GIRDLE_Z, (A_T, B_T, 1.9))]           # girdle
LEDGE = 0.3                                     # the setting stands this far proud of the stone's girdle
HAIR_R = LIP_R + 0.78                           # the bezel is only a bright hairline; the stone's table holds the glass
MOUNT = [(GIRDLE_Z, (A_T + LEDGE, B_T + LEDGE, 2.0)), (-8.9, (A_T + LEDGE, B_T + LEDGE, 2.0)),
         (BACK_Z, (A_T - 1.5, B_T - 1.5, 2.3))]

def stone_and_mount(claws=True):
    """Canonical frame (long axis along x). The stone is the black front shell; the mount is the back cover, read as
    the metal setting; four round claws climb the cut corners, as on any emerald-cut stone."""
    stone = facet_loft(CROWN)
    mount = facet_loft(MOUNT)
    cl = None
    if claws:
        def mid(abc):
            a, b, c = abc; return (a - c / 2, b - c / 2)
        g, s2, s1, tb = mid(CROWN[3][1]), mid(CROWN[2][1]), mid(CROWN[1][1]), mid(CROWN[0][1])
        z2, z1 = CROWN[2][0], CROWN[1][0]
        tip = (s1[0] + 0.45 * (tb[0] - s1[0]), s1[1] + 0.45 * (tb[1] - s1[1]))
        for sx in (-1, 1):
            for sy in (-1, 1):
                o = 0.42
                pts = [(sx * (g[0] + o), sy * (g[1] + o), -8.4), (sx * (g[0] + o), sy * (g[1] + o), GIRDLE_Z + 0.1),
                       (sx * (s2[0] + o), sy * (s2[1] + o), z2 + 0.3), (sx * (s1[0] + o * 0.8), sy * (s1[1] + o * 0.8), z1 + 0.35),
                       (sx * tip[0], sy * tip[1], z1 + 0.45 * (RIM_Z - z1) + 0.3)]
                c = tube(pts, 0.85)
                cl = c if cl is None else cl + c
    return stone, mount, cl

def route_cut():
    """SOLITAIRE: an emerald-cut black stone in a four-claw setting. The glass is the stone's table; step facets fall
    away to the girdle; the back cover is the setting. Hangs tall: USB-C on the right, chain through the top step."""
    stone, mount, claws = stone_and_mount()
    outer = rot90(stone + mount)
    stone = stone - front_cut(HAIR_R)
    stone = stone - Pos(13.0, 0, -2.45) * Rot(90, 0, 0) * Cylinder(1.9, 60)       # chain tunnel
    for sy in (-1, 1):
        stone = stone - Pos(13.0, sy * 12.0, -2.45) * Rot(90 * sy, 0, 0) * Cone(1.9, 2.7, 1.4)
    stone = rot90(stone) - usb_cut("right"); mount = rot90(mount) - usb_cut("right")
    parts = {k: rot90(v) for k, v in parts_canonical().items()}
    return {"body": stone, "mount": mount, "claws": rot90(claws), "bezel": bezel(HAIR_R)}, parts, outer, \
        {"hang": "tunnel", "tunnel": [0, 13.0, -2.45], "tunnel_halfwidth": 12.6, "tall": True}

def route_spin():
    """SPIN: the same stone lying east-west between two polished trunnions. The chain's end rings ride on them, so the
    stone turns between the chain ends and settles face out (battery low)."""
    stone, mount, _ = stone_and_mount(claws=False)
    stone, mount = Rot(0, 0, 180) * stone, Rot(0, 0, 180) * mount
    outer = stone + mount
    stone = stone - front_cut()
    o = Box(9.7, 6.0, 3.8); o = fillet(o.edges().filter_by(Axis.Y), 1.2)
    stone = stone - Pos(0, 13.2, -4.2) * o; mount = mount - Pos(0, 13.2, -4.2) * o      # USB-C on the top edge
    parts = {k: Rot(0, 0, 180) * v for k, v in parts_canonical().items()}
    ax_y, ax_z = 2.6, -6.6
    studs = None
    for sx in (-1, 1):
        s = Pos(sx * (A_T + 1.3), ax_y, ax_z) * Rot(0, 90, 0) * Cylinder(1.0, 3.0) + \
            Pos(sx * (A_T + 2.9), ax_y, ax_z) * Rot(0, 90, 0) * Cylinder(2.1, 0.9) + \
            Pos(sx * (A_T + 0.25), ax_y, ax_z) * Rot(0, 90, 0) * Cylinder(2.1, 0.5)
        studs = s if studs is None else studs + s
    return {"body": stone, "mount": mount, "studs": studs}, parts, outer, \
        {"hang": "studs", "studs": [[-(A_T + 1.5), ax_y, ax_z], [A_T + 1.5, ax_y, ax_z]], "tall": False}

def route_v2():
    """CABOCHON: the approved v2 body, untouched; only the front changes: a real glass dome in a polished bezel."""
    src = Path(__file__).parent / "out"
    solids = {"body": src / "front_shell.stl", "back": src / "back_cover.stl", "lever": src / "part_switch_lever.stl"}
    skirt = Pos(0, 0, 0.72 + 0.55) * (Cylinder(10.6, 1.1) - Cylinder(GLASS_R + 0.02, 1.2))    # bezel reaches down into the dish
    solids["skirt"] = skirt
    return solids, {}, None, {"hang": "tunnel", "tunnel": [0, 18.0, -3.3], "tunnel_halfwidth": 9.3, "tall": True,
                              "front_dz": 0.72}

ROUTES = {"cut": route_cut, "spin": route_spin}   # route_v2 needs the earlier STLs, which aren't in this repo

if __name__ == "__main__":
    import shutil
    which = sys.argv[1:] or list(ROUTES)
    for name in which:
        solids, parts, outer, meta = ROUTES[name]()
        dz = meta.get("front_dz", 0.0)
        solids = {"bezel": Pos(0, 0, dz) * bezel(), **solids, "glass": Pos(0, 0, dz) * glass()}
        if outer is not None:
            meta.update(fit_report(name, outer, parts))
        d = OUT / name; d.mkdir(parents=True, exist_ok=True)
        for f in d.glob("*.stl"):
            f.unlink()
        for k, s in solids.items():
            if isinstance(s, Path): shutil.copy(s, d / f"{k}.stl")
            else: export_stl(s, str(d / f"{k}.stl"), tolerance=0.01, angular_tolerance=0.08)
        (d / "meta.json").write_text(json.dumps(meta, indent=1))
        print("wrote", d)
