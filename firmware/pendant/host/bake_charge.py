"""Turns the recordings into src/charge_curve.h, the tables behind the charging screen's % and minutes (src/power.h).
Usage, from firmware/pendant:
  python host/bake_charge.py <run.bin> <run session> <charge.bin>:<session>:<minutes from empty at its t=0> [more charge parts]
The run: one discharge from full to empty with an animation on. The charge parts: one charge from empty to full.
--guess writes a made-up charge curve, for building before there is a recording."""
import sys, os, struct, math
HERE = os.path.dirname(os.path.abspath(__file__))


def status(path, session):
    """(seconds, mV) of one session's 10-second battery records"""
    d, s, out = open(path, "rb").read(), -1, []
    for o in range(0, len(d) - 7, 8):
        t, a, x, y, z = struct.unpack_from("<BBhhh", d, o)
        if t == 0xFF: break
        if t == 0x10: s += 1
        if t == 0x02 and a != 0xFF and s == session: out.append((((y & 0xFFFF) | ((z & 0xFFFF) << 16)) / 1000.0, x))
    return out


def smooth(v, n=5):
    return [sorted(v[max(0, i - n):i + n + 1])[len(v[max(0, i - n):i + n + 1]) // 2] for i in range(len(v))]


args = [a for a in sys.argv[1:] if a != "--guess"]
guess = "--guess" in sys.argv

# on the battery: from the moment it was unplugged (the first 35 mV drop) to the last reading
run = status(args[0], int(args[1]))
i0 = next(i for i in range(6, len(run)) if run[i][1] < run[i - 6][1] - 35)
run = run[i0:]
T = run[-1][0] - run[0][0]
mv = smooth([r[1] for r in run])
pts = []
for p in (0, 1, 2, 3, 5, 8, 12, 20, 30, 40, 50, 60, 70, 80, 90, 96, 100):
    i = min(range(len(run)), key=lambda k: abs(run[-1][0] - run[k][0] - T * p / 100))
    pts.append((mv[i], p))
pts = [pts[0]] + [b for a, b in zip(pts, pts[1:]) if b[0] > a[0]]
print(f"on the battery: {T / 60:.0f} min, {run[0][1]} -> {run[-1][1]} mV")

if guess:
    chg = [(m, 3300 + 870 * (1 - math.exp(-m / 22)) if m < 70 else 4178) for m in range(0, 111)]
else:
    chg = []
    for part in args[2:]:
        path, sess, off = part.rsplit(":", 2)
        chg += [(float(off) + t / 60, v) for t, v in status(path, int(sess))]
chg.sort()
m = [c[0] for c in chg]; v = smooth([c[1] for c in chg], 3)
hold = max(v)
iH = next(i for i in range(len(v)) if v[i] >= hold - 4)                   # the charger starts holding its final voltage
iF = next((i for i in range(iH, len(v)) if v[i] < hold - 10), len(v) - 1)  # it has stopped: the voltage slips back
mH, mF = m[iH], m[iF]
print(f"charging: holds {hold} mV from minute {mH:.0f}, done at minute {mF:.0f}" + ("" if iF < len(v) - 1 else "  (NOT SEEN TO FINISH)"))
# the cell's charge over time: a constant current, then one falling tenfold by the end (the charger stops at a tenth)
tail = (mF - mH) * (1 - 0.1) / math.log(10)                                 # the same charge at full current, in minutes
def pct(x): return 100 * (x if x <= mH else mH + (mF - mH) * (1 - 10 ** (-(x - mH) / (mF - mH))) / math.log(10)) / (mH + tail)
cur = []
for k in range(0, 25):
    x = mH * k / 24; i = min(range(len(m)), key=lambda j: abs(m[j] - x))
    if not cur or v[i] > cur[-1][0]: cur.append((v[i], x))
pm = [mH * k / 4 for k in range(5)] + [mH + (mF - mH) * k / 8 for k in range(1, 9)]
f = lambda xs, n=1: ", ".join(f"{x:.{n}f}f" for x in xs)
with open(os.path.join(HERE, "..", "src", "charge_curve.h"), "w", encoding="utf8", newline="\n") as o:
    o.write(f"""// Baked by host/bake_charge.py{' --guess: NOT MEASURED' if guess else ' from recordings of pendant B, 2026-12-10'}. Don't edit by hand.
#pragma once
namespace power {{
static const float HOLD_MV_B = {hold}.0f;   // what pendant B reads while its charger holds the final voltage; each pendant has its own (NVS "hold")
static const float HOLD_MIN = {mH:.1f}f, FULL_MIN = {mF:.1f}f;   // minutes from empty: the hold begins; the charger stops
static const float DONE_DROP = 11.0f;     // it has stopped when the voltage slips this far back
static const float NO_CELL_SPREAD = 12.0f;   // mV: readings this restless mean the battery is switched off
// charging: minutes from empty by voltage, up to the hold
static const int CURVE_N = {len(cur)};
static const float CURVE_MV[] = {{{f([c[0] for c in cur], 0).replace('f', '.0f')}}};
static const float CURVE_MIN[] = {{{f([c[1] for c in cur])}}};
// how full by minute
static const int PCT_N = {len(pm)};
static const float PCT_MIN[] = {{{f(pm)}}};
static const float PCT[] = {{{f([pct(x) for x in pm])}}};
// on the battery with an animation running: how full by voltage
static const int RUN_N = {len(pts)};
static const float RUN_MV[] = {{{f([p[0] for p in pts], 0).replace('f', '.0f')}}};
static const float RUN_PCT[] = {{{f([p[1] for p in pts], 0).replace('f', '.0f')}}};
}}  // namespace power
""")
print("-> src/charge_curve.h")
