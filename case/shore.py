"""The Shore bar: the case to build. Shell split and wiring pass, 2026-11-13.

Coordinates as everywhere in case/: origin = screen centre, +y toward the cord, +z toward the viewer, LCD glass
front at z = 0, mm. The outside is the Shore route of case/bar.py (design pass 3), unchanged in shape; it sits
0.3 mm lower against the screen so the wall under the board's tab is thicker.

Two shells, split on the plane where the edge band ends (z = -1.45):
  back shell  (the deep one): holds everything. Switch in a floor pocket (lever through the back), sensor in a trough,
              battery on two rails above it, board on two bosses with its USB-C in the foot slot. The cord tunnel
              runs through its solid top end, so the cord carries the shell that carries the parts.
  front shell (the lid): the face, the well and the edge band. No glass (the maker, 2026-11-13: "pure screen"): the
              bare LCD is the floor of the well, 1.5 mm below the rim's low side. A tongue under its
              rim locates it in the back shell; E6000 closes it.
Part sizes come from case/measured.py.

Audit pass, 2026-11-20 (case/shore_audit.py measures all of this):
  the board is drawn as the teardrop it is; the bar is 23.2 wide so the board has 0.3 of room at its waist and the
  walls there stay 1.0; the foot ends 0.29 past the USB-C socket's face (the USB-C spec's limit for a plug to seat is
  about 0.3), so the port is a notch in the back shell that the lid closes; the back is fuller under the board so
  the posts clear the floor; the lid's tongue is joined to the lid (it was four loose strips); the cord mouths are
  cut back to where the back is 0.6 thick; nothing is thinner than 0.8 except the lid's lip on the screen.

The maker's four readings, 2026-11-20 evening (case/measured.py): the socket is 7.43 long, so the stop behind it moved
  0.08; the screen's side tab stands 0.11 proud (0.3 was drawn) and gets the board's 0.3 of room; the screen's length
  is as drawn. The posts: that reading puts them 0.72 nearer the foot than Waveshare's file does, so each glue pad is
  long enough for a post at either place, and `--posts-low` builds the model with the posts at that reading to check
  that nothing else is in their way.

    python case/shore.py            # builds, checks, writes case/out/shore/ and case/out/routes/shore/
    python case/shore.py --loose    # the loose fit variant for a test print: 0.1 more room round the
                                                  # board, switch, sensor, battery and tongue; writes case/out/shore_loose/
    python case/shore_audit.py      # what the check here doesn't measure: gaps, wall thickness, loose bodies
"""
from pathlib import Path
import math, sys, json
from shapely.geometry import Polygon, LineString, Point, box as sbox
from shapely.geometry.polygon import orient
from shapely.ops import unary_union
from build123d import (Vector, Wire, Face, Solid, Plane, Box, Cylinder, Cone, Sphere, Pos, Rot, extrude, revolve,
                       export_stl, export_step, Axis, Compound, loft, fillet)
import bar
import measured as M
from routes import LIP_R

# ------------------------------------------------------------------ the outside (Shore, as approved)
# 2026-11-20, the real board (case/measured.py): 4.25 from the screen to the board's back (pass 3 drew 2.61), posts
# 3.27 tall, 20.6 across, USB-C face 12.81 from the screen centre. The maker chose "taper + shallower well": the outside
# sits 1.0 lower against the screen than pass 3 drew (DZ), so the screen is about 0.5 below the rim's low side
# instead of 1.5; and the back is deeper only under the board, easing back to pass 3's depth by the battery. The edge
# band eases the same way, so the board's rim keeps a wall beside it.
LOOSE = 0.1 if "--loose" in sys.argv else 0.0   # fit variant for a test print; the outside is the same either way
POSTS_LOW = "--posts-low" in sys.argv           # a check, not a variant: the model's posts at the maker's reading
SO_Y = M.SO_Y_CAL if POSTS_LOW else M.SO_Y      # (the shells are the same either way)
GAP_R = 0.30 + LOOSE                       # room round the board's rim (a print is within about +/-0.2)
WALL = 1.0
W = 11.7                                   # half width: the round board (10.3), 0.3 of room, a full wall each side,
                                           # and 0.1 more (2026-11-20, for nylon) so the back's wall beside the
                                           # board's waist stays 0.8 where the back curves in under the edge band
USB_IN = 0.15                              # the socket's face sits this far inside the foot (0.29 until the board's
                                           # place along the bar was pinned to the stop behind the socket: a socket
                                           # 0.15 shorter than drawn still ends within the limit). USB-C spec: the case's
                                           # outside may be at most 6.5 from the socket's inner stop, and the socket
                                           # is 6.2 +/-0.2 long, so about 0.3; a nominal plug's body touches at 0.45
Y_BOT = -M.USB_END - USB_IN                # foot end face -12.96
Y_TOP = 40.16                              # cord end face -> 53.12 mm long
bar.Y_BOT, bar.W = Y_BOT, W                # bar.py's shape functions read these
DZ = -0.85                                 # the outside against the screen, from pass 3. -1.0 until the maker took the
                                           # thicker lip (2026-11-20): the screen sits 0.15 deeper, the foot is 0.15
                                           # thicker, and the lid's lip over the screen's border gains 0.15
F, F_LOW, LAND_LEN = 2.95 + DZ, 1.55 + DZ, 20.0   # face height on the land and at the foot; length of the flat land
ZC_TOP, ZC_BOARD = -7.9 + DZ, -9.7         # back land height: from the battery on (pass 3), under the board
LAND = LAND_BOARD = 5.0                    # land half width, the same all along (pass 3 drew 3.0). The back is fuller
                                           # so the floor clears the posts' outer edges (they touched it). Widening it
                                           # only under the board put a hip on the back; one section reads as a drawn bar
Z_E_TOP = -1.45 + DZ                       # the edge band ends here, and the shells part here
Z_E_BOARD = Z_E_TOP                        # the same under the board (it dipped to -3.1 from 2026-11-20 until the
                                           # audit; the fuller back keeps the wall beside the board without it, the
                                           # edge is 3.0 at the foot as approved, and the seam stays on the band's line)
TAPER = (8.5, 18.5)                        # the back eases between these y: past the posts, onto the battery
Y_R = Y_TOP - LAND_LEN                     # the crease
K = (F - F_LOW) / (Y_R - Y_BOT)            # slope of the tipped face (2.4 deg)
R_TOP, R_FOOT = 3.0, 1.6                   # the spine rolls up at the two ends
CORNER = (5.5, 3.0)                        # plan corners: foot, cord end
Z_SPLIT = Z_E_TOP                          # the shells part where the edge band ends at the cord end
TUN_R = bar.TUN_R
BOARD_TOP = M.BOARD_R                      # the board's round edge, toward the cord
WELL_Z = 1.55 + DZ                         # the well's straight wall runs from the screen up to here, then the cone
PCB_BACK = -M.BOARD_T_RIM                  # the board's back face
ROOM_R = M.BOARD_R + GAP_R                 # room round the screen and the board's rim = the cavity's own width
LEDGE_Z = 0.0                              # the lid's ledge rests on the screen's border. It stood 0.10 off for a ring
                                           # of double-sided tape until 2026-11-20: a 2 mm tape off a roll cannot follow
                                           # a 1.5 mm wide ring (the maker), so the ring is gone and the lip is 0.1 thicker.
                                           # A thin tape there still works: the glue bed under the board gives
BED = 0.35                                 # glue bed under the posts and the USB-C: the lid sets the board's height,
                                           # E6000 fills what is left (boards and prints differ by about 0.3)
LCD_BACK = PCB_BACK + 0.8                  # the screen module's back = the PCB's front
USB_Y1 = -M.USB_END                        # the USB-C's outer face
USB_Z0 = PCB_BACK - M.USB_H                # the USB-C's back face
USB_ZC = (PCB_BACK + USB_Z0) / 2

def face_at(y):
    return F - K * max(0.0, Y_R - y)

def ease(y):
    u = min(1.0, max(0.0, (y - TAPER[0]) / (TAPER[1] - TAPER[0])))
    return (1 - math.cos(math.pi * u)) / 2          # 0 under the board, 1 from the battery on
def zc_at(y):
    return ZC_BOARD + (ZC_TOP - ZC_BOARD) * ease(y)
def land_at(y):
    return LAND_BOARD + (LAND - LAND_BOARD) * ease(y)
def ze_at(y):
    return Z_E_BOARD + (Z_E_TOP - Z_E_BOARD) * ease(y)

# ------------------------------------------------------------------ the layout along the bar
BAT_Y0 = 13.96                             # the battery's circuit (PCM) end, where pass 3 had it
BAY = BAT_Y0 - BOARD_TOP                   # wiring bay between the board and the battery: switch, battery leads
BF = face_at(BAT_Y0) - WALL - 0.05         # battery front face
BAT_BACK = BF - M.BAT_T_ENV
SHELF_Z = BAT_BACK - 0.05                  # top of the rails and of the solid cord end: the battery rests here
TUN_Y = Y_TOP - 1.2 - TUN_R - 0.86
TUN_Z = BAT_BACK - 0.87 - TUN_R            # 0.82 of wall to the battery shelf, 0.87 to the back
BLOCK_Y = TUN_Y - TUN_R - 0.8              # the back shell is solid from here to the cord end
S_Y0 = BLOCK_Y - 0.25 - M.SEN_L            # sensor: pad end toward the bay, chip toward the battery, pads down
S_TOP = SHELF_Z - 0.4 - M.SEN_CHIP_H       # the board's chip-side face
S_BOT = S_TOP - M.SEN_T                    # the board's pad-side face (down)
S_YC = S_Y0 + M.SEN_L / 2
S_PAD_Y = S_Y0 + 1.016
TP = {"SCL": 2.858, "SDA": 0.953, "3V3": -0.952, "GND": -2.857}     # x of the test pads (SparkFun KiCad, via v2)
SW_Y = 12.0                                # switch: stands on its lever side in a floor pocket (where pass 3 had it)
LEVER_TIP = zc_at(SW_Y) + 0.3              # the lever ends 0.3 inside the back plane
SW_Z0 = LEVER_TIP + M.SW_LEVER             # the body's lever-side face
SW_PIN_Y = SW_Y + 0.55                     # the pins are on the battery side of the body
SW_PIN_Z = SW_Z0 + M.SW_W + M.SW_PIN / 2
WIRE_D = M.WIRE_D

# ------------------------------------------------------------------ sections (shapely) and the cavity
def sec_pts(y, top=9.0, wide=0.0):
    """The cross-section at y: edge band down to ze_at(y), quarter-ellipse shoulders, flat land at zc_at(y). The
    same number of points at every y, so the sections loft."""
    zc, ze, ld = zc_at(y), ze_at(y), land_at(y)
    a_ = W + 0.02 - ld
    arc = [(ld + a_ * math.cos(t), ze - (ze - zc) * math.sin(t)) for t in [math.pi / 2 * i / 48 for i in range(49)]]
    xe = W + wide
    return [(xe, top), (xe, ze)] + arc + [(-x, z) for x, z in reversed(arc)] + [(-xe, ze), (-xe, top)]

def section(y, w=0.0):
    p = Polygon(sec_pts(y))
    return p.buffer(-w, quad_segs=8) if w else p

STATIONS = [Y_BOT - 3] + [TAPER[0] + (TAPER[1] - TAPER[0]) * i / 8 for i in range(9)] + [Y_TOP + 3]

def ring(poly, n=240):
    """A section's outline as n points evenly spaced along it, clockwise from its top-right corner, so that
    sections taken at different y match point for point."""
    c = list(orient(poly, sign=-1.0).exterior.coords)[:-1]
    k = max(range(len(c)), key=lambda i: c[i][0] + c[i][1])
    line = LineString(c[k:] + c[:k] + [c[k]])
    return [line.interpolate(line.length * i / n).coords[0] for i in range(n)]

def loft_y(fn):
    """Loft the cross-sections fn(y) (lists of (x, z)) through the stations along y, ruled between them."""
    return loft([Face(Wire.make_polygon([Vector(x, y, z) for x, z in fn(y)], close=True)) for y in STATIONS], ruled=True)

def taper_pts(z_off=0.0, n=60):
    """The back's spine from the cord end's roll to the foot's roll: (y, z) with y falling."""
    y0, y1 = Y_TOP - R_TOP, Y_BOT + R_FOOT
    return [(y, zc_at(y) + z_off) for y in [y0 - (y0 - y1) * i / n for i in range(1, n)]]

def side(w=0.0):
    q = [math.pi / 2 * i / 16 for i in range(17)]
    pts = [(Y_BOT, F_LOW), (Y_R, F), (Y_TOP, F)]
    pts += [(Y_TOP - R_TOP * (1 - math.cos(t)), ZC_TOP + R_TOP * (1 - math.sin(t))) for t in q]
    pts += taper_pts()
    pts += [(Y_BOT + R_FOOT * (1 - math.sin(t)), ZC_BOARD + R_FOOT * (1 - math.cos(t))) for t in q]
    p = Polygon(pts)
    return p.buffer(-w, quad_segs=8) if w else p

def plan(w=0.0):
    p = bar.plan_outline(Y_TOP, CORNER)
    return (p.buffer(-w, quad_segs=12) if w else p).simplify(0.004)

def _pts(poly):
    return list(poly.exterior.coords)[:-1]

def prism_z(poly, z0, z1):
    zm = (z0 + z1) / 2                      # both ways from the middle: the face's normal may point either way
    return extrude(Face(Wire.make_polygon([Vector(x, y, zm) for x, y in _pts(poly)], close=True)), (z1 - z0) / 2, both=True)

def cavity(w):
    return loft_y(lambda y: ring(section(y, w))) & prism_z(plan(w), -20, 20) & bar.yz_prism(_pts(side(w)))

_floor_secs = {}
def floor(x, y):
    """z of the back shell's inner surface at (x, y)."""
    key = round(zc_at(y), 3)
    if key not in _floor_secs:
        _floor_secs[key] = section(y, WALL)
    c = _floor_secs[key].intersection(LineString([(abs(x), -20), (abs(x), 20)]))
    return min(p[1] for p in c.coords)
def fz(x, y, r=WIRE_D / 2):
    return floor(x, y) + r + 0.08

def box(x0, x1, y0, y1, z0, z1):
    return Pos((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2) * Box(x1 - x0, y1 - y0, z1 - z0)

def cyl_z(x, y, z0, z1, r):
    return Pos(x, y, (z0 + z1) / 2) * Cylinder(r, z1 - z0)

# ------------------------------------------------------------------ the board's outline (a teardrop, measured.py)
_neck = M.BOARD_NECK
PCB_O = unary_union([Point(0, 0).buffer(M.BOARD_R, quad_segs=48),
                     Polygon(_neck + [(-x, y) for x, y in reversed(_neck)])])
LCD_O = PCB_O.intersection(sbox(-20, M.LCD_NECK_Y - 0.2, 20, 20))          # the screen module: the same, cut short
FLEX_O = PCB_O.buffer(0.4, quad_segs=8).intersection(sbox(-4.9, _neck[-1][1] + 0.2, 4.9, M.LCD_NECK_Y + 0.2))
EAR_O = sbox(-(M.BOARD_R + M.LCD_EAR + GAP_R), -2.8, M.BOARD_R + M.LCD_EAR + GAP_R, 3.9)   # room for the module's side tab
assert W - WALL >= M.BOARD_R + 0.3 - 1e-9
def room(o, gap=GAP_R):
    return o.buffer(gap, quad_segs=12).simplify(0.003)

# ------------------------------------------------------------------ the outer solid
_base = bar.shore(bar.slab(F, ZC_BOARD, Y_TOP, corner=CORNER, front_r=None), F, Y_R, F_LOW, 0.5)
_q = [math.pi / 2 * i / 16 for i in range(17)]
_side_out = ([(Y_BOT - 0.01, F + 3)]
             + [(Y_BOT - 0.01 + R_FOOT * (1 - math.cos(t)), ZC_BOARD - 0.01 + R_FOOT * (1 - math.sin(t))) for t in _q]
             + list(reversed(taper_pts(-0.01)))
             + [(Y_TOP + 0.01 - R_TOP * (1 - math.sin(t)), ZC_TOP - 0.01 + R_TOP * (1 - math.cos(t))) for t in _q]
             + [(Y_TOP + 0.01, F + 3)])
outer = _base & loft_y(lambda y: sec_pts(y, top=F + 3, wide=2)) & bar.yz_prism(_side_out)
HI = box(-50, 50, -100, 100, Z_SPLIT, 60)
LO = box(-50, 50, -100, 100, -60, Z_SPLIT)
cav = cavity(WALL)

# ------------------------------------------------------------------ front shell (the lid)
SLOPE = 22.0
_rise = F + 0.3 - WELL_Z
_prof = [(0, -0.1), (LIP_R, -0.1), (LIP_R, WELL_Z), (LIP_R + _rise / math.tan(math.radians(SLOPE)), F + 0.3), (0, F + 0.3)]
well_cut = Rot(0, 0, -90) * revolve(Face(Wire.make_polygon([Vector(x, 0, z) for x, z in _prof], close=True)), Axis.Z, 360)
well_cut = well_cut + prism_z(room(LCD_O), -4.5, LEDGE_Z)          # the screen's pocket (a teardrop); its border meets the ledge
ear_room = prism_z(EAR_O, LCD_BACK - 0.2, LEDGE_Z)                 # both shells: 0.2 more at the waist for the module's side tab
def _zg(r):                                 # the lid stays 0.9 mm thick under the well's cone
    return WELL_Z + (r - LIP_R) * math.tan(math.radians(SLOPE)) - 0.97
_rg = ROOM_R + 0.3                          # past the cavity's wall at the waist: a tangent step meshes badly
_g = [(0, LEDGE_Z), (_rg, LEDGE_Z), (_rg, _zg(_rg)), (13.8, _zg(13.8)), (13.8, 9), (0, 9)]
guard = revolve(Face(Wire.make_polygon([Vector(x, 0, z) for x, z in _g], close=True)), Axis.Z, 360)

# tongue: a ring under the lid's rim that enters the back shell. Left out where the board and the USB-C need the
# room, and at the cord end (the tunnel runs just under the rim there).
TONGUE_H, TONGUE_GAP, TONGUE_T = 1.0, 0.2 + LOOSE, 0.85 - LOOSE
_tmask = (box(-20, 20, 5.2, BLOCK_Y - 0.5, -9, 9)
          + box(-20, -7.4, Y_BOT - 5, -5.2, -9, 9) + box(7.4, 20, Y_BOT - 5, -5.2, -9, 9))
# Above the split the tongue is one piece with the lid's wall (root); below it stands TONGUE_GAP clear of the back
# shell's wall. (Until 2026-11-20 the whole tongue stood 0.15 off the lid's own wall too: four loose strips.)
_tin = cavity(WALL + TONGUE_GAP + TONGUE_T)
tongue = (((cavity(WALL - 0.05) - _tin) & box(-20, 20, -60, 60, Z_SPLIT, Z_SPLIT + 0.8))      # root 0.8 thick (was 0.55)
          + ((cavity(WALL + TONGUE_GAP) - _tin) & box(-20, 20, -60, 60, Z_SPLIT - TONGUE_H, Z_SPLIT + 0.01))) & _tmask
tongue_room = ((cav - cavity(WALL + TONGUE_GAP + TONGUE_T + 0.2))
               & box(-20, 20, -60, 60, Z_SPLIT - TONGUE_H - 0.15, Z_SPLIT + 0.01) & _tmask)

front = (outer & HI) - (cav - guard) - well_cut - ear_room + tongue

# ------------------------------------------------------------------ back shell
BIG = -30
feat = box(-20, 20, BLOCK_Y, Y_TOP + 5, BIG, SHELF_Z)                                  # solid cord end
for sx in (-1, 1):
    x0, x1 = sorted((sx * (M.SEN_W / 2 + 0.2 + LOOSE), sx * (M.SEN_W / 2 + 0.2 + 2.0)))
    feat = feat + box(x0, x1, 16.5, BLOCK_Y + 0.1, BIG, SHELF_Z)                       # rails: the battery rests on them
    l0, l1 = sorted((sx * (M.SEN_W / 2 - 0.3), sx * (M.SEN_W / 2 + 0.3)))
    feat = feat + box(l0, l1, 18.5, BLOCK_Y + 0.1, BIG, S_BOT - 0.03)                  # ledges: the sensor rests on them
    # pads under the posts: long enough for a post at Waveshare's place or at the maker's reading (measured.py, SO_Y_CAL)
    px0, px1 = sorted((sx * M.SO_X_STEP, sx * M.SO_X))
    _pad = sbox(px0, M.SO_Y_CAL, px1, M.SO_Y).buffer(M.SO_D / 2 + 0.2, quad_segs=12)
    feat = feat + prism_z(_pad, BIG, -M.BOARD_T - BED)
    f0, f1 = sorted((sx * (M.BAT_W_ENV / 2 + 0.1 + LOOSE), sx * (M.BAT_W_ENV / 2 + 1.6)))
    w0, w1 = sorted((sx * (M.BAT_W_ENV / 2 + 0.1 + LOOSE), sx * 20))
    for y0 in (19.0, 31.0):
        feat = feat + box(f0, f1, y0, y0 + 1.5, BIG, -0.9 + DZ)                        # fins: keep the battery centred;
        feat = feat + box(w0, w1, y0, y0 + 1.5, BIG, Z_SPLIT - TONGUE_H - 0.3)         # each a rib off the wall
feat = feat + box(-4.6, 4.6, -11.2, -5.6, BIG, USB_Z0 - BED)                           # pad under the USB-C shell
# a stop behind the socket: pushing a plug in (up to 20 N) presses the socket's rear on it, not on the glue. The
# stop also sets where the board sits along the bar: the build pushes the board back against it (plug a cable in
# while the glue is wet). The seats in the foot corners, 0.25 from the board's slanted edges, limit a pull-out.
# The shell is 7.43 long (calipers, 2026-11-20 evening; the usual part is 7.35)
_st = USB_Y1 + M.USB_LEN + 0.05
feat = feat + box(-2.5, 2.5, -5.7, _st + 1.0, BIG, USB_Z0 - BED) + box(-2.5, 2.5, _st, _st + 1.0, BIG, USB_Z0 + 1.2)
# seats for the board's two slanted edges, in the foot corners: they stop the board when a cable is pulled out
_seat = sbox(-20, -20, 20, -7.2).difference(room(PCB_O, 0.25)).difference(sbox(-5.45, -20, 5.45, 0))
feat = feat + prism_z(_seat.geoms[0], BIG, LCD_BACK - 0.15) + prism_z(_seat.geoms[1], BIG, LCD_BACK - 0.15)
SWP = (M.SW_L / 2 + 0.2 + LOOSE, M.SW_T / 2 + 0.2 + LOOSE)                             # pocket half sizes
feat = feat + cyl_z(0, SW_Y, BIG, zc_at(SW_Y) + WALL + 0.45, 2.7)                      # the back stays 0.8 under the dimple
feat = feat + box(-SWP[0] - 0.8, SWP[0] + 0.8, SW_Y - SWP[1] - 0.8, SW_Y + SWP[1] + 0.8, BIG, SW_Z0 + 1.57)   # switch boss

tunnel = Pos(0, TUN_Y, TUN_Z) * Rot(0, 90, 0) * Cylinder(TUN_R, 40)
# The port: the socket's face is only USB_IN inside the foot, so the board's tip and the screen's cable come
# through the foot wall with it. A notch from under the socket up to the split; the lid's wall closes its top.
PORT_W, PORT_Z0 = 9.7, USB_Z0 - 0.4
_slot = Box(PORT_W, 6.0, 4.2); _slot = fillet(_slot.edges().filter_by(Axis.Y), 1.2)
cuts = tunnel + Pos(0, Y_BOT - 0.4, PORT_Z0 + 2.1) * _slot
cuts = cuts + box(-PORT_W / 2, PORT_W / 2, Y_BOT - 3.4, Y_BOT + 2.6, PORT_Z0 + 2.1, Z_SPLIT + 0.01)
cuts = cuts + prism_z(room(PCB_O.union(FLEX_O)), PCB_BACK - 0.24, Z_SPLIT + 0.01)      # room round the board's edge
cuts = cuts + ear_room
cuts = cuts + box(-SWP[0], SWP[0], SW_Y - SWP[1], SW_Y + SWP[1], SW_Z0, SW_Z0 + 1.67)  # switch pocket
cuts = cuts + box(-1.8, 1.8, SW_Y - 0.65, SW_Y + 0.65, zc_at(SW_Y) - 1, SW_Z0 + 0.01)  # lever slot
cuts = cuts + Pos(0, SW_Y, zc_at(SW_Y) - 3.3) * Sphere(4.0)                                     # fingernail dimple
# The cord mouths. The tunnel leaves through the back's rounded shoulders, so the back under it thins to nothing
# toward each mouth. Cut each mouth back to where that skin is MOUTH_SKIN thick: a round-ended slot, no feather edge.
MOUTH_SKIN = 0.8                                 # 0.6 until the drawing was set for nylon (2026-11-20)
def _skin(x):                                    # the back's thickness under the tunnel at x
    a_ = W + 0.02 - LAND
    z = ZC_TOP if x <= LAND else Z_E_TOP - (Z_E_TOP - ZC_TOP) * math.sqrt(max(0.0, 1 - ((x - LAND) / a_) ** 2))
    return (TUN_Z - TUN_R) - z
MOUTH_X = next(x / 100 for x in range(int(LAND * 100), int(W * 100)) if _skin(x / 100) < MOUTH_SKIN)
for sx in (-1, 1):
    xm = sx * (MOUTH_X + TUN_R)
    cuts = cuts + cyl_z(xm, TUN_Y, -20, TUN_Z, TUN_R) + box(*sorted((xm, sx * 20)), TUN_Y - TUN_R, TUN_Y + TUN_R, -20, TUN_Z)

back = ((outer & LO) - cav) + (feat & outer & cav) - cuts - tongue_room

# ------------------------------------------------------------------ parts
# The board as measured 2026-11-20 (case/measured.py). The PCB is taken as 0.8 thick (Waveshare's STEP); the screen
# module is the rest of the 4.25 stack. Both are teardrops; the screen's flex cable lies on the front of the board's
# tip and rises to the screen's edge (its height there is a guess: drawn up to 0.6 under the screen's front).
def board():
    p = {}
    p["LCD"] = prism_z(LCD_O, LCD_BACK, 0) + box(-M.BOARD_R - M.LCD_EAR, -M.BOARD_R + 1.0, -1.8, 2.9, LCD_BACK, 0)   # + side tab
    p["PCB"] = prism_z(PCB_O, PCB_BACK, LCD_BACK)
    p["screen flex"] = prism_z(FLEX_O, LCD_BACK, LCD_BACK + 0.5)
    p["screen flex rise"] = box(-4.9, 4.9, M.LCD_NECK_Y - 0.9, M.LCD_NECK_Y - 0.2, LCD_BACK, -0.6)
    _u = box(-4.47, 4.47, USB_Y1, USB_Y1 + M.USB_LEN, USB_Z0, PCB_BACK)
    p["USB-C"] = fillet(_u.edges().filter_by(Axis.Y), 1.0)             # the shell's corners are round (about 1.2)
    p["back parts"] = cyl_z(0, 0, PCB_BACK - 1.45, PCB_BACK, 9.0) - box(-5, 5, -14, -4.5, -20, 20)
    for k, sx in (("L", -1), ("R", 1)):
        p[f"standoff {k}"] = cyl_z(sx * M.SO_X, SO_Y, -M.BOARD_T, PCB_BACK, M.SO_D / 2)
        p[f"button {k}"] = box(sx * 6.6 - 1.5, sx * 6.6 + 1.5, 1.35 - 1.55, 1.35 + 1.55, PCB_BACK - 2.4, PCB_BACK)
    return p

parts = board()
parts["battery"] = box(-M.BAT_W / 2, M.BAT_W / 2, BAT_Y0, BAT_Y0 + M.BAT_L, BAT_BACK, BF)
parts["sensor PCB"] = box(-M.SEN_W / 2, M.SEN_W / 2, S_Y0, S_Y0 + M.SEN_L, S_BOT, S_TOP)
parts["sensor chip"] = Pos(0, S_YC + 0.635, S_TOP + M.SEN_CHIP_H / 2) * Box(3.0, 3.0, M.SEN_CHIP_H)
parts["sensor parts"] = Pos(0, S_YC - 0.35, S_TOP + 0.3) * Box(6.4, 6.4, 0.6)
parts["sensor socket stubs"] = Pos(0, S_Y0 + 3.0, S_TOP + 0.2) * Box(7.2, 6.0, 0.4)
parts["switch"] = box(-M.SW_L / 2, M.SW_L / 2, SW_Y - M.SW_T / 2, SW_Y + M.SW_T / 2, SW_Z0, SW_Z0 + M.SW_W)
# The switch goes in with its lone end pin on the left (seen from the screen side); the lever is drawn slid to that
# end, which is ON for this wiring.
_lx = -M.SW_LEVER_OFF
parts["switch lever"] = box(_lx - M.SW_LEVER_W / 2, _lx + M.SW_LEVER_W / 2, SW_Y - 0.4, SW_Y + 0.4, LEVER_TIP, SW_Z0)
parts["switch pins"] = [box(x - M.SW_PIN_W / 2, x + M.SW_PIN_W / 2, SW_PIN_Y - 0.1, SW_PIN_Y + 0.1,
                            SW_Z0 + M.SW_W, SW_Z0 + M.SW_W + M.SW_PIN) for x in M.SW_PIN_X]
# All four metal legs are clipped flush before the switch goes in (build step 4), so none are drawn. (2026-11-13:
# drawn at the measured 0.81 mm, the lever-side pair hit the pocket and the left pin-side leg sat 0.02 mm from the
# white VBAT wire. They only hold the switch to a circuit board, which this case doesn't have.)
if "--legs" in sys.argv:
    _ly = SW_Y + M.SW_T / 2
    parts["switch legs"] = [box(*sorted((sx * M.SW_L / 2, sx * (M.SW_L / 2 + M.SW_LEG))), _ly - M.SW_LEG_T, _ly,
                                SW_Z0 + M.SW_W - M.SW_LEG_W, SW_Z0 + M.SW_W) for sx in (-1, 1)]

# board pads (Waveshare photo, scaled, as v2): seen from the screen side, right edge 0, 2, 3, 5V, 3V3, G and left
# edge 21, 20, 10, VBAT, G, G, top to bottom, on a 9.5 mm radius.
PAD_R, PAD_STEP = 9.5, 11.2
PAD_A = {}
for k, name in enumerate(["0", "2", "3", "5V", "3V3", "G right"]):
    PAD_A[name] = 2.0 + PAD_STEP * (2.5 - k)
for k, name in enumerate(["21", "20", "10", "VBAT", "G left", "G left 2"]):
    PAD_A[name] = 178.0 - PAD_STEP * (2.5 - k)
def polar(r, a, z):
    return (r * math.cos(math.radians(a)), r * math.sin(math.radians(a)), z)
PAD_Z = PCB_BACK - WIRE_D / 2 - 0.03          # a wire's centre where it lies on a pad
def pad(name, z=None):
    return polar(PAD_R, PAD_A[name], PAD_Z if z is None else z)

USED = ("0", "3", "3V3", "G right", "VBAT", "G left 2")
joints = {}
for name, x in TP.items():
    joints[f"joint TP {name}"] = Pos(x, S_PAD_Y, S_BOT - 0.3) * Box(1.1, 1.1, 0.6)
for p in USED:
    x, y, _ = pad(p); joints[f"joint pad {p}"] = cyl_z(x, y, PCB_BACK - 0.7, PCB_BACK, 0.5)
PIN = {"L": (M.SW_PIN_X[0], SW_PIN_Y, SW_PIN_Z), "M": (M.SW_PIN_X[1], SW_PIN_Y, SW_PIN_Z)}   # lone end pin, common
for k, (x, y, z) in PIN.items():
    joints[f"joint switch {k}"] = cyl_z(x, y, z - 0.4, z + 0.4, 0.55)

# ------------------------------------------------------------------ wires
def tube(points, d):
    """A wire as a list of separate pieces (a ball at each point, a cylinder between). Not fused: fusing 20 pieces
    silently dropped one on 2026-11-13, which made the check blind to that stretch."""
    r = d / 2
    out = [Pos(*points[0]) * Sphere(r)]
    for a_, b_ in zip(points, points[1:]):
        va, vb = Vector(*a_), Vector(*b_)
        L = (vb - va).length
        if L > 1e-6:
            out += [Solid.make_cylinder(r, L, Plane(origin=va, z_dir=vb - va)), Pos(*b_) * Sphere(r)]
    return out

def length(points):
    return sum((Vector(*b_) - Vector(*a_)).length for a_, b_ in zip(points, points[1:]))

def rim(a0, a1, z0, z1, r=9.55, step=4.0):
    """Along the board's rim, just outside the pads' circle, from angle a0 to a1, z changing evenly."""
    n = max(2, int(abs(a1 - a0) / step) + 1)
    return [polar(r, a0 + (a1 - a0) * i / (n - 1), z0 + (z1 - z0) * i / (n - 1)) for i in range(n)]

def zm(y, z):
    """A pass-3 wire height, moved with what it runs past: the board's back (1.64 deeper) up to y 10.5, the battery
    and sensor (DZ) from y 14.5, eased between."""
    u = min(1.0, max(0.0, (y - 10.5) / 4.0))
    return z + (PCB_BACK + 2.61) * (1 - u) + DZ * u

TPZ = S_BOT - 0.45            # wire centre under a test pad
HIGH, LOW = PCB_BACK - 0.42, PCB_BACK - 1.34   # the two lanes in the gaps between the round board and the straight walls
UNDER = PCB_BACK - 3.34       # wires under the middle of the board: below the back parts and the buttons
BD = M.BAT_LEAD_D
WIRES = {}
# sensor data, to the right-edge pads: out from under the sensor, across the bay floor, down the upper right gap
WIRES["SDA"] = [(TP["SDA"], S_PAD_Y, TPZ), (TP["SDA"], 14.2, TPZ), (5.0, 14.2, zm(14.2, -5.7)), (6.6, 13.2, zm(13.2, -3.7)),
                (9.45, 10.6, HIGH), (9.45, 5.9, HIGH), pad("0")]
WIRES["SCL"] = [(TP["SCL"], S_PAD_Y, TPZ), (5.3, 15.2, fz(5.3, 15.2)), (7.6, 13.0, fz(7.6, 13.0)), (8.95, 10.2, LOW),
                (8.95, 5.7, LOW)] + rim(30.0, 14.0, LOW, PAD_Z) + [pad("3")]
# sensor power, to the lower right pads: round the left of the switch, under the middle of the board, out to the
# lower right gap
WIRES["3V3"] = [(TP["3V3"], S_PAD_Y, TPZ), (TP["3V3"], 14.35, TPZ), (-4.95, 14.2, zm(14.2, -5.95)), (-4.95, 10.3, UNDER),
                (-2.2, 7.8, UNDER), (-2.0, 4.2, UNDER), (3.0, 0.5, UNDER), (6.6, -2.6, fz(6.6, -2.6)), (8.05, -5.0, zm(-5.0, -4.9))]                + rim(-32.0, -26.0, LOW, LOW) + rim(-26.0, -17.5, LOW, PAD_Z)[1:] + [pad("3V3")]
WIRES["GND"] = [(TP["GND"], S_PAD_Y, TPZ), (-5.9, 15.0, fz(5.9, 15.0)), (-5.9, 9.0, fz(5.9, 9.0)), (-3.4, 7.6, UNDER),
                (-3.2, 3.6, UNDER), (2.2, -0.8, UNDER), (6.2, -4.2, fz(6.2, -4.2)), (7.6, -6.2, fz(7.6, -6.2)), (9.2, -6.1, HIGH),
                pad("G right")]
_LEAD_C = -(M.BAT_W / 2 - M.BAT_LEAD_EDGE)            # the pair's centre: 0.78 left of the centre line
LEAD_BLACK, LEAD_RED = _LEAD_C - BD / 2, _LEAD_C + BD / 2
_mx, _lx2 = PIN["M"][0], PIN["L"][0]
WIRES["BAT+"] = [(LEAD_RED, BAT_Y0, zm(BAT_Y0, -0.3)), (2.6, BAT_Y0 - 0.7, zm(BAT_Y0 - 0.7, -0.7)),
                 (3.0, SW_PIN_Y + 0.5, zm(SW_PIN_Y + 0.5, -1.2)), (_mx + 0.9, SW_PIN_Y + 0.4, zm(SW_PIN_Y + 0.4, -1.4)),
                 (_mx, SW_PIN_Y + 0.3, zm(SW_PIN_Y + 0.3, -1.6)), PIN["M"]]
WIRES["VBAT"] = [PIN["L"], (_lx2, SW_PIN_Y + 0.8, zm(SW_PIN_Y + 0.8, -2.95)), (-4.3, 13.1, zm(13.1, -3.0)),
                 (-5.6, 12.3, zm(12.3, -3.0)), (-9.45, 11.0, HIGH), (-9.45, 5.9, HIGH)]                 + rim(150.0, 180.0, PAD_Z, PAD_Z) + [pad("VBAT")]
# 2026-11-20: the real posts and buttons fill pass 3's straight run at x -7.95, so the black lead now passes inside
# the left post, under the middle of the board, and out below the left button to the lower gap.
_BU = PCB_BACK - 2.0          # the black lead's height under the board: below the back parts
WIRES["BAT-"] = [(LEAD_BLACK, BAT_Y0, zm(BAT_Y0, -0.3)), (-2.8, BAT_Y0 - 0.6, zm(BAT_Y0 - 0.6, -0.6)),
                 (-6.0, BAT_Y0 - 0.5, zm(BAT_Y0 - 0.5, -1.0)), (-7.2, 13.2, zm(13.2, -4.2)), (-5.6, 9.8, _BU),
                 (-3.4, 8.6, _BU), (-3.4, -0.9, _BU), (-7.4, -4.0, _BU), (-8.3, -4.9, _BU), (-9.2, -6.0, PCB_BACK - 0.54),
                 pad("G left 2", PCB_BACK - 0.54)]
DIA = {n: (BD if n in ("BAT+", "BAT-") else WIRE_D) for n in WIRES}
wires = {f"wire {n}": tube(p, DIA[n]) for n, p in WIRES.items()}
ENDS = {"SDA": ("joint TP SDA", "joint pad 0"), "SCL": ("joint TP SCL", "joint pad 3"),
        "3V3": ("joint TP 3V3", "joint pad 3V3"), "GND": ("joint TP GND", "joint pad G right"),
        "BAT+": ("joint switch M",), "VBAT": ("joint switch L", "joint pad VBAT"), "BAT-": ("joint pad G left 2",)}

# ------------------------------------------------------------------ check and export
def clash(a_, b_, tol=0.02):
    """Overlap volume of two things; each may be one solid or a list of pieces (a wire)."""
    v = 0.0
    for x in (a_ if isinstance(a_, list) else [a_]):
        A = x.bounding_box()
        for y in (b_ if isinstance(b_, list) else [b_]):
            B = y.bounding_box()
            if (A.min.X > B.max.X or B.min.X > A.max.X or A.min.Y > B.max.Y or B.min.Y > A.max.Y
                    or A.min.Z > B.max.Z or B.min.Z > A.max.Z):
                continue
            c = x & y
            v += c.volume if c is not None else 0.0
    return v if v > tol else 0.0

def one(x):
    return Compound(x) if isinstance(x, list) else x

if __name__ == "__main__":
    bb = (front + back).bounding_box()
    print("Shore bar %.1f x %.2f x %.1f mm   front shell %.2f cm3, back shell %.2f cm3"
          % (bb.size.X, bb.size.Y, bb.size.Z, front.volume / 1000, back.volume / 1000))
    print("battery front %.2f back %.2f | tunnel y %.2f z %.2f: %.2f to the battery shelf, %.2f to the back, %.2f to the end"
          % (BF, BAT_BACK, TUN_Y, TUN_Z, SHELF_Z - TUN_Z - TUN_R, TUN_Z - TUN_R - ZC_TOP, Y_TOP - TUN_Y - TUN_R))
    print("sensor y %.2f..%.2f z %.2f..%.2f | switch y %.2f, lever tip %.2f, pins to %.2f"
          % (S_Y0, S_Y0 + M.SEN_L, S_BOT, S_TOP, SW_Y, LEVER_TIP, SW_Z0 + M.SW_W + M.SW_PIN))
    bad = []
    def chk(an, a_, bn, b_, tol=0.02):
        v = clash(a_, b_, tol)
        if v:
            bad.append(f"{an} x {bn}: {v:.2f} mm3")
    chk("front shell", front, "back shell", back)
    everything = {**parts, **joints, **wires}
    for n, p in everything.items():
        if n in ("switch lever",):
            chk(n, p, "front shell", front); continue        # the lever passes through the back shell's slot
        chk(n, p, "front shell", front); chk(n, p, "back shell", back)
    chk("switch lever", parts["switch lever"], "back shell", back)
    board_set = {"LCD", "PCB", "screen flex", "screen flex rise", "USB-C", "back parts", "standoff L", "standoff R",
                 "button L", "button R"}
    sensor_set = {"sensor PCB", "sensor chip", "sensor parts", "sensor socket stubs"}
    switch_set = {"switch", "switch lever", "switch pins", "switch legs"}
    names = list(parts)
    for i, an in enumerate(names):
        for bn in names[i + 1:]:
            if any({an, bn} <= s for s in (board_set, sensor_set, switch_set)):
                continue
            chk(an, parts[an], bn, parts[bn])
    for wn, w in wires.items():
        key = wn[5:]
        for pn, p in parts.items():
            if pn == "switch pins" and key in ("BAT+", "VBAT"): continue
            if pn == "battery" and key in ("BAT+", "BAT-"): continue
            chk(wn, w, pn, p)
        for jn, j in joints.items():
            if jn in ENDS[key]: continue
            chk(wn, w, jn, j)
        for on, o in wires.items():
            if on > wn: chk(wn, w, on, o)
    for jn, j in joints.items():
        for pn, p in parts.items():
            if "switch" in jn and pn == "switch pins": continue
            chk(jn, j, pn, p)
    for n, pts in WIRES.items():                      # every stretch of every wire must be there
        want = math.pi * (DIA[n] / 2) ** 2 * length(pts)
        got = sum(x.volume for x in wires[f"wire {n}"][1::2])        # the cylinders
        if got < 0.99 * want:
            bad.append(f"wire {n} solid is incomplete: {got:.2f} of {want:.2f} mm3")
    _zr = PCB_BACK - 0.14
    _rim = min(LineString([(0, _zr), (20, _zr)]).intersection(section(y)).bounds[2] for y in (-6, -3, 0, 3, 6)) - ROOM_R
    print("thinnest wall beside the board's rim: %.2f mm | back %.2f under the board, %.2f from the battery on; "
          "%.2f thick at the foot, %.2f at the cord end" % (_rim, ZC_BOARD, ZC_TOP, F_LOW - ZC_BOARD, F - ZC_TOP))
    print("interference check:", "clean" if not bad else f"{len(bad)} clashes")
    for b_ in bad: print("  CLASH", b_)
    print("wire paths in the case (cut each about 8 mm longer: 2 mm stripped at each end, a little slack):")
    for n, p in WIRES.items():
        print(f"  {n:5s} {length(p):5.1f} mm")
    if "--check" in sys.argv:
        sys.exit()
    resin = (front.volume + back.volume) / 1000 * 1.2
    print("weight estimate: resin %.1f g (at 1.2 g/cm3) + board 3.2 + battery 2.6 + sensor 0.4 = about %.0f g"
          % (resin, resin + 3.2 + 2.6 + 0.4))

    OUT = Path(__file__).parent / "out" / ("shore_loose" if LOOSE else "shore"); OUT.mkdir(parents=True, exist_ok=True)
    for f in OUT.glob("*.stl"): f.unlink()
    for name, s in (("front_shell", front), ("back_shell", back)):
        export_step(s, str(OUT / f"{name}.step")); export_stl(s, str(OUT / f"{name}.stl"), tolerance=0.01, angular_tolerance=0.06)
    for name, p in everything.items():
        export_stl(one(p), str(OUT / f"part_{name.replace(' ', '_')}.stl"), tolerance=0.02)
    keep = box(-50, 0, -100, 100, -50, 50)            # cutaway: the x > 0 half removed
    export_stl(front & keep, str(OUT / "cut_front_shell.stl"), tolerance=0.01, angular_tolerance=0.06)
    export_stl(back & keep, str(OUT / "cut_back_shell.stl"), tolerance=0.01, angular_tolerance=0.06)
    for name, p in everything.items():
        c = [x & keep for x in (p if isinstance(p, list) else [p])]
        c = [x for x in c if x is not None and x.volume > 0.005]
        if c:
            export_stl(one(c) if len(c) > 1 else c[0], str(OUT / f"cut_part_{name.replace(' ', '_')}.stl"), tolerance=0.02)
    if LOOSE:
        print("written to", OUT); sys.exit()
    # the same solids for the beauty renders (case/bar_render.py --route shore)
    R = Path(__file__).parent / "out" / "routes" / "shore"; R.mkdir(parents=True, exist_ok=True)
    for f in R.glob("*.stl"): f.unlink()
    export_stl(back, str(R / "body.stl"), tolerance=0.01, angular_tolerance=0.06)
    export_stl(front, str(R / "body2.stl"), tolerance=0.01, angular_tolerance=0.06)
    export_stl(parts["switch lever"], str(R / "lever.stl"), tolerance=0.02)
    _uy = USB_Y1 + M.USB_LEN / 2
    export_stl(Pos(0, _uy, USB_ZC) * Box(8.94, M.USB_LEN, M.USB_H) - Pos(0, _uy - 1.6, USB_ZC) * Box(8.3, M.USB_LEN, M.USB_H - 0.66), str(R / "usb.stl"), tolerance=0.02)
    _tip = box(-8, 8, -20, -9.0, -20, 20)             # what shows in the port: the board's tip and the screen's cable
    export_stl((parts["PCB"] & _tip) + (parts["screen flex"] & _tip), str(R / "tip.stl"), tolerance=0.02)
    meta = {"hang": "tunnel", "tunnel": [0, TUN_Y, TUN_Z], "halfwidth": W, "y_top": Y_TOP, "F": F, "back": ZC_TOP, "back_board": ZC_BOARD,
            "edge": F - Z_E_TOP, "crease": Y_R, "foot": F_LOW, "size": [round(bb.size.X, 1), round(bb.size.Y, 1), round(bb.size.Z, 1)],
            "problems": bad}
    (R / "meta.json").write_text(json.dumps(meta, indent=1))
    print("written to", OUT, "and", R)
