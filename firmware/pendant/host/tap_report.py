"""What a double tap looks like, and the settings that catch it (WEAR_TEST.md). Reads the tap-capture bursts of the
guided study (host/tap_study.py: labelled) and, optionally, of a day's wear (host/wear_pull.py's _bursts.csv:
unlabelled, so they count as "wear": any double tap found there is a false one unless it was meant):

  python host/tap_report.py wear/<date>_taps_bursts.csv [wear/<date>_wear_bursts.csv ...]

For each label: how many bursts, what the sensor's own detector said at the time (as configured then), the jolts'
size, how long a tap stays up, and the gap between the two taps of a double. Then a search over two detectors:
  - the LIS3DH's click engine, emulated (8 Hz high-pass per axis, threshold, time limit, latency, window): its
    registers can simply be set to the winner;
  - a software detector on the 400 Hz stream (needs the FIFO on all the time, ~3 ms a frame): two short jolts past
    a threshold, a gap in a range, nothing big just before or after.
The score: double taps caught (all "*-double*" labels) minus 3x the doubles found in everything else.
"""
import sys, csv, math, itertools
from collections import defaultdict
import numpy as np

RATE = 400.0
TRIG_I = 128


def load(paths):
    B = {}
    for p in paths:
        with open(p, encoding="utf8") as f:
            for r in csv.DictReader(f):
                k = (p, int(r["burst"]))
                if k not in B:
                    B[k] = {"label": r["label"] or "wear", "clicks": int(r["clicks"]), "s": []}
                B[k]["s"].append((float(r["ax"]), float(r["ay"]), float(r["az"])))
    out = []
    for b in B.values():
        b["s"] = np.array(b["s"])
        out.append(b)
    return out


def jolt(s):
    """|a - its 0.16 s running average|, as the firmware's trigger sees it (g)"""
    avg = s[0].copy()
    j = np.zeros(len(s))
    for i in range(len(s)):
        h = s[i] - avg
        avg += (s[i] - avg) / 64.0
        j[i] = math.sqrt(float(h @ h))
    return j


def peaks(j, th=0.25, sep=16):
    """local maxima past th, at least sep samples apart: (index, value)"""
    out = []
    i = 0
    while i < len(j):
        if j[i] > th:
            k = i
            while k + 1 < len(j) and j[k + 1] > th * 0.5:
                k += 1
            m = i + int(np.argmax(j[i:k + 1]))
            if not out or m - out[-1][0] >= sep:
                out.append((m, j[m]))
            i = k + 1
        else:
            i += 1
    return out


def width_ms(j, idx, frac=0.5):
    th = j[idx] * frac
    a = idx
    while a > 0 and j[a - 1] > th: a -= 1
    b = idx
    while b + 1 < len(j) and j[b + 1] > th: b += 1
    return (b - a + 1) / RATE * 1000


def hp_axes(s, fc=8.0):
    """first-order high-pass per axis (the LIS3DH's click filter, roughly)"""
    rc = 1.0 / (2 * math.pi * fc); dt = 1.0 / RATE; al = rc / (rc + dt)
    y = np.zeros_like(s)
    for i in range(1, len(s)):
        y[i] = al * (y[i - 1] + s[i] - s[i - 1])
    return y


def lis_double(hp, ths, limit, latency, window):
    """the click engine's double click, emulated: a click is |hp| on any axis crossing ths and back under it within
    `limit` samples; the second must start after `latency` and within `window` after that"""
    over = np.any(np.abs(hp) > ths, axis=1)
    clicks, i, n = [], 0, len(over)
    while i < n:
        if over[i]:
            k = i
            while k < n and over[k]: k += 1
            if k - i <= limit: clicks.append(i)
            i = k
        else:
            i += 1
    for a, b in zip(clicks, clicks[1:]):
        if latency <= b - a <= latency + window:
            return True
    return False


def sw_double(j, th, wmax, gmin, gmax, quiet):
    """two jolts past th, each under wmax ms wide (at half height), gmin-gmax ms apart, and no other jolt past th
    within `quiet` ms before the first or after the second"""
    p = [(i, v) for i, v in peaks(j, th) if width_ms(j, i) <= wmax]
    allp = peaks(j, th)
    for (a, _), (b, _) in zip(p, p[1:]):
        g = (b - a) / RATE * 1000
        if gmin <= g <= gmax:
            q = quiet / 1000 * RATE
            if not any(a - q <= i < a or b < i <= b + q for i, _ in allp):
                return True
    return False


def main():
    bs = load(sys.argv[1:])
    if not bs:
        sys.exit("no bursts")
    for b in bs:
        b["j"] = jolt(b["s"])
        b["hp"] = hp_axes(b["s"])
        b["p"] = peaks(b["j"])
    by = defaultdict(list)
    for b in bs:
        by[b["label"]].append(b)
    is_double = lambda lab: "double" in lab
    print(f"{len(bs)} bursts\n")
    print(f"{'label':18s} {'n':>3s} {'detector then':>14s} {'peak g (med, 10-90 %)':>24s} {'tap width ms':>13s} {'2-tap gap ms':>16s}")
    for lab, g in sorted(by.items()):
        det = sum(1 for b in g if b["clicks"] & 2)
        pk = [b["p"][0][1] for b in g if b["p"]]
        wd = [width_ms(b["j"], b["p"][0][0]) for b in g if b["p"]]
        gaps = [(b["p"][1][0] - b["p"][0][0]) / RATE * 1000 for b in g if len(b["p"]) >= 2]
        f = lambda x: f"{np.median(x):.2f} ({np.percentile(x, 10):.2f}-{np.percentile(x, 90):.2f})" if x else "-"
        print(f"{lab:18s} {len(g):3d} {det:5d} doubles  {f(pk):>24s} {f(wd):>13s} {f(gaps):>16s}")

    def score(fn):
        hit = sum(fn(b) for b in bs if is_double(b["label"]))
        nd = sum(1 for b in bs if is_double(b["label"]))
        fa = sum(fn(b) for b in bs if not is_double(b["label"]))
        return hit - 3 * fa, hit, nd, fa

    print("\nThe sensor's click engine (emulated), best settings:")
    res = []
    for mg, lim, lat, win in itertools.product(range(250, 1501, 125), (12, 20, 28, 40), (24, 40, 60), (100, 160, 220)):
        sc = score(lambda b: lis_double(b["hp"], mg / 1000, lim, lat, win))
        res.append((sc, (mg, lim, lat, win)))
    res.sort(key=lambda r: -r[0][0])
    for (sc, hit, nd, fa), (mg, lim, lat, win) in res[:5]:
        print(f"  {mg:5d} mg, limit {lim / RATE * 1000:3.0f} ms, latency {lat / RATE * 1000:3.0f} ms, window {win / RATE * 1000:3.0f} ms: "
              f"caught {hit}/{nd} doubles, {fa} false")
    print("\nA software detector on the 400 Hz stream, best settings:")
    res = []
    for th, wm, gmn, gmx, q in itertools.product((0.3, 0.4, 0.5, 0.6, 0.8, 1.0), (30, 60, 100), (60, 90), (350, 500), (0, 150)):
        sc = score(lambda b: sw_double(b["j"], th, wm, gmn, gmx, q))
        res.append((sc, (th, wm, gmn, gmx, q)))
    res.sort(key=lambda r: -r[0][0])
    for (sc, hit, nd, fa), (th, wm, gmn, gmx, q) in res[:5]:
        print(f"  {th:.1f} g, taps under {wm} ms wide, {gmn}-{gmx} ms apart, quiet {q} ms around: caught {hit}/{nd} doubles, {fa} false")


if __name__ == "__main__":
    main()
