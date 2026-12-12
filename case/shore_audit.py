"""Independent audit of the Shore case (case/shore.py). It asks what shore.py's own check doesn't. That check only
proves nothing overlaps (by more than 0.02 mm3); a print comes back within about +/-0.2 mm, so a 0.1 gap is not a
fit yet, a shell can be several loose bodies, and a wall can be paper thin.

    python -X utf8 case/shore_audit.py            # everything, about 4 min (builds the model first)
    python -X utf8 case/shore_audit.py --files    # only the exported files in case/out/shore/: bodies
                                                                # and wall thickness, a few seconds
Run shore.py first so case/out/shore/ holds the current shells. Needs trimesh and rtree in the venv.

What it reports, and the limits it holds the case to (from JLC3DP's design guideline, read 2026-11-20):
  1. room round each part: the smallest gap to each shell. A part that is meant to rest on or be glued to a shell
     may touch it; anything else wants GAP_MIN.
  2. whether each part can be lowered straight in from above (the back shell lies open, screen side up).
  3. the shells as files: one watertight body each (a service prints one model per file).
  4. wall thickness everywhere, by rays through the shell. WALL_MIN is the service's floor for resin.
  5. weight, balance and how it hangs.
"""
import sys, math
from pathlib import Path
import numpy as np

GAP_MIN = 0.20      # JLC3DP: at least 0.2 between assembled resin parts (0.2-0.4 for nylon)
WALL_MIN = 0.80     # the floor this drawing holds. JLC3DP: "thinnest part 0.8"; their resin pages say 0.8 and their
                    # nylon (MJF) pages 1.0. Shapeways lists 0.4-0.5 for natural MJF PA12, Protolabs 0.5
HERE = Path(__file__).parent
problems = []

def files_audit():
    import trimesh
    print("=" * 100); print("THE SHELLS AS FILES (case/out/shore/*.stl)"); print("=" * 100)
    for name in ("front_shell", "back_shell"):
        m = trimesh.load(str(HERE / "out" / "shore" / f"{name}.stl"))
        bodies = m.split(only_watertight=False)
        print(f"  {name}: {len(m.faces)} triangles, watertight {m.is_watertight}, bodies {len(bodies)}, "
              f"volume {m.volume / 1000:.3f} cm3, box {m.extents[0]:.2f} x {m.extents[1]:.2f} x {m.extents[2]:.2f}")
        if not m.is_watertight: problems.append(f"{name} is not watertight")
        if len(bodies) != 1:
            problems.append(f"{name} is {len(bodies)} separate bodies")
            for q in sorted(bodies, key=lambda q: -abs(q.volume))[1:6]:
                print(f"      loose body: {q.volume:8.3f} mm3 at {np.round(q.centroid, 2)}")
    print(); print("=" * 100); print(f"WALL THICKNESS (rays through the shell; floor {WALL_MIN})"); print("=" * 100)
    for name in ("front_shell", "back_shell"):
        m = trimesh.load(str(HERE / "out" / "shore" / f"{name}.stl"))
        pts, fi = trimesh.sample.sample_surface_even(m, 60000, seed=1)
        nrm = m.face_normals[fi]
        org = pts - nrm * 1e-3
        loc, ir, _ = m.ray.intersects_location(org, -nrm, multiple_hits=False)
        t = np.full(len(pts), np.nan); t[ir] = np.linalg.norm(loc - org[ir], axis=1)
        ok = ~np.isnan(t); each = m.area / len(pts)
        print(f"  {name}: " + ", ".join(f"under {lim:.1f}: {each * (ok & (t < lim)).sum():.0f} mm2" for lim in (0.4, 0.6, 0.8, 1.0)))
        thin = np.where(ok & (t < WALL_MIN - 0.005))[0]
        cells = {}
        for i in thin:
            k = tuple(np.round(pts[i] / np.array([3.0, 3.0, 2.5])).astype(int))
            d = cells.setdefault(k, [0, 9.0, None, 0.0]); d[0] += 1; d[3] += t[i]
            if t[i] < d[1]: d[1], d[2] = t[i], pts[i]
        for k, d in sorted(cells.items(), key=lambda kv: -kv[1][0])[:30]:
            if d[0] * each > 0.8:
                print(f"      {d[0] * each:5.1f} mm2 near x {d[2][0]:6.2f} y {d[2][1]:6.2f} z {d[2][2]:6.2f}: "
                      f"thinnest {d[1]:.2f}, typical {d[3] / d[0]:.2f}")
        np.savez(HERE / "out" / "shore" / f"thick_{name}.npz", pts=pts, t=t)

if "--files" in sys.argv:
    files_audit()
    print(); print("PROBLEMS:", "none" if not problems else ""); [print("  -", x) for x in problems]
    sys.exit()

import shore as S
from build123d import extrude, Axis

def solids(x):
    return x if isinstance(x, list) else [x]

def gap(a, b):
    """Smallest distance between two things (each a solid or a list of pieces). 0 if they touch or overlap."""
    best = 1e9
    for p in solids(a):
        A = p.bounding_box()
        for q in solids(b):
            B = q.bounding_box()
            d_bb = max(A.min.X - B.max.X, B.min.X - A.max.X, A.min.Y - B.max.Y, B.min.Y - A.max.Y,
                       A.min.Z - B.max.Z, B.min.Z - A.max.Z, 0.0)
            if d_bb < best:
                best = min(best, p.distance_to(q))
    return best

# what is meant to touch: rests on / is glued to / is held by that shell
RESTS = {("LCD", "front"): "the lid's ledge rests on the screen's border", ("battery", "back"): "lies on the two rails",
         ("USB-C", "back"): "its rear rests against the stop behind it",
         ("battery", "front"): "the case allows a 4.0 pack; the real one is 3.79 (3.57 at this end)",
         ("sensor PCB", "back"): "lies on the two ledges", ("switch", "back"): "stands in its pocket",
         ("switch lever", "back"): "passes through its slot"}

print("=" * 100); print(f"1. ROOM ROUND EACH PART (smallest gap to each shell; wants {GAP_MIN} unless it rests there)"); print("=" * 100)
for n, p in S.parts.items():
    line = f"  {n:20s}"
    for sn, sh in (("front", S.front), ("back", S.back)):
        g = gap(p, sh); why = RESTS.get((n, sn))
        mark = "" if g >= GAP_MIN - 1e-6 else (" (rests)" if why else " <-- TIGHT")
        if mark == " <-- TIGHT": problems.append(f"{n} is {g:.2f} from the {sn} shell")
        line += f"   {sn} {g:6.3f}{mark:10s}"
    print(line)
print("  wires and joints (soft or tiny; a wire may lie on the floor, so only the lid matters):")
for n, p in {**S.joints, **S.wires}.items():
    gf, gb = gap(p, S.front), gap(p, S.back)
    print(f"  {n:20s}   front {gf:6.3f}             back {gb:6.3f}")
    if gf < GAP_MIN: problems.append(f"{n} is {gf:.2f} from the lid")

print(); print("=" * 100); print("2. LOWERED STRAIGHT IN? (each part swept up 30 mm; overlap with the back shell, mm3)"); print("=" * 100)
for n, p in S.parts.items():
    if n in ("switch lever", "sensor parts", "sensor socket stubs"):
        continue
    v = 0.0
    for s_ in solids(p):
        c = (extrude(s_.faces().sort_by(Axis.Z)[-1], 30.0, dir=(0, 0, 1)) + s_) & S.back
        v += c.volume if c is not None else 0.0
    print(f"  {n:20s} {v:7.3f}" + ("  <-- BLOCKED" if v > 0.05 else ""))
    if v > 0.05: problems.append(f"{n} cannot be lowered straight in ({v:.2f} mm3 in the way)")

print(); print("=" * 100); print("3. THE SHELLS AS SOLIDS"); print("=" * 100)
for nm, sh in (("front shell", S.front), ("back shell", S.back)):
    n_ = len(sh.solids()); v_ = sh.is_valid() if callable(sh.is_valid) else sh.is_valid
    print(f"  {nm}: {n_} solid(s), valid {v_}, {sh.volume / 1000:.3f} cm3")
    if n_ != 1: problems.append(f"{nm} is {n_} solids")
    if not v_: problems.append(f"{nm} is not a valid solid")

print(); print("=" * 100); print("5. WEIGHT, BALANCE, HANG"); print("=" * 100)
def mass_c(shape, rho):
    tot, c = 0.0, np.zeros(3)
    for s_ in solids(shape):
        v = s_.volume; q = s_.center(); tot += v * rho; c += v * rho * np.array([q.X, q.Y, q.Z])
    return tot, c
GROUPS = ((["LCD", "PCB", "USB-C", "back parts", "standoff L", "standoff R", "button L", "button R"], 3.2),
          (["battery"], 2.6), (["sensor PCB", "sensor chip"], 0.4), (["switch"], 0.1))
for label, rho in (("SLA resin, 1.20 g/cm3", 1.20e-3), ("MJF PA12, 1.01 g/cm3", 1.01e-3)):
    tot, c = 0.0, np.zeros(3)
    for sh in (S.front, S.back):
        m_, c_ = mass_c(sh, rho); tot += m_; c += c_
    shells = tot
    for names_, grams in GROUPS:
        vol = sum(s_.volume for n in names_ for s_ in solids(S.parts[n]))
        for n in names_:
            for s_ in solids(S.parts[n]):
                q = s_.center(); c += s_.volume / vol * grams * np.array([q.X, q.Y, q.Z])
        tot += grams
    com = c / tot
    tilt = math.degrees(math.atan2(com[2] - S.TUN_Z, S.TUN_Y - com[1]))
    print(f"  {label}: shells {shells:.1f} g, all up about {tot + 0.3:.1f} g with wires and glue; centre of mass "
          f"y {com[1]:.1f} z {com[2]:.2f}; hanging free the face tips {tilt:+.1f} deg (+ = turned up toward the wearer)")

print()
files_audit()
print(); print("PROBLEMS:", "none" if not problems else ""); [print("  -", x) for x in problems]
