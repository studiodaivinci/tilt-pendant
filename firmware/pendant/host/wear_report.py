"""Summarise a wear recording (WEAR_TEST.md): how the pendant tilts while worn, so the modes' input can be tuned to
it. Run with a Python that has numpy (matplotlib too for the plot):

  python host/wear_report.py wear/<file>.csv

Prints, for the time it was worn (hanging within 75 degrees of straight, not lying flat) and split into still and
moving: the resting angles (the medians), how far side and face tilt stray from them (percentiles, and the range
within each 1 s and 10 s), how often they pass 3/5/10/20 degrees, the main sway frequencies, the tap detector's
clicks (and double clicks while moving: false double taps), and the battery. Writes <file>.png: the timeline and
the two angles' histograms.
"""
import sys, csv, math
import numpy as np

path = sys.argv[1]
cols = {}
with open(path, encoding="utf8") as f:
    rd = csv.DictReader(f)
    rows = list(rd)
if not rows:
    sys.exit("no samples")
sess = np.array([int(r["session"]) for r in rows])
t = np.array([float(r["t_s"]) for r in rows])
side = np.array([float(r["side_deg"]) for r in rows])
face = np.array([float(r["face_deg"]) for r in rows])
tilt = np.array([float(r["tilt_deg"]) for r in rows])
shake = np.array([float(r["shake"]) for r in rows])
bat = np.array([float(r["battery_v"]) for r in rows])
clk = [r["clicks"] for r in rows]
mode = [r["mode"] for r in rows]
N = len(rows)
if np.all(np.isnan(side)):
    sys.exit("no tilt in this file: it was recorded uncalibrated; decode again with wear_pull.py --from ... --cal-up/--cal-face")

worn = (tilt < 75) & (np.abs(face) < 70)
# still: the tilt barely changes over the surrounding 30 s (set down, hung on a hook, or the wearer motionless)
win = 300
still = np.zeros(N, bool)
for s in np.unique(sess):
    idx = np.where(sess == s)[0]
    x = tilt[idx]
    for j in range(0, len(idx), 50):
        a, b = max(0, j - win // 2), min(len(idx), j + win // 2)
        if b - a > 50 and np.nanstd(x[a:b]) < 0.6:
            still[idx[j:j + 50]] = True
moving = worn & ~still
hours = N / 36000.0
print(f"{path}\n{N} samples, {hours:.2f} h in {len(np.unique(sess))} session(s); worn {worn.mean() * 100:.0f} % "
      f"({(worn & ~still).sum() / 36000:.2f} h moving, {(worn & still).sum() / 36000:.2f} h still); "
      f"lying flat or upside down {(~worn).mean() * 100:.0f} %")


def pct(x, p=(5, 25, 50, 75, 95)):
    return " ".join(f"{v:+6.1f}" for v in np.nanpercentile(x, p))


def ranges(x, n):   # max - min within consecutive windows of n samples (one session's stretch at a time)
    out = []
    for s in np.unique(sess):
        y = x[(sess == s)]
        for j in range(0, len(y) - n, n):
            w = y[j:j + n]
            if np.all(np.isfinite(w)):
                out.append(w.max() - w.min())
    return np.array(out) if out else np.array([np.nan])


for name, m in (("worn, moving", moving), ("worn, still", worn & still)):
    if m.sum() < 100:
        print(f"\n{name}: too little data ({m.sum()} samples)")
        continue
    print(f"\n== {name}: {m.sum() / 36000:.2f} h")
    for label, x in (("side", side), ("face", face)):
        rest = np.nanmedian(x[m])
        d = x[m] - rest
        print(f"  {label}: rests at {rest:+.1f} deg; strays (5/25/50/75/95 %): {pct(d)}")
        print(f"        |stray| > 3: {np.mean(np.abs(d) > 3) * 100:4.1f} %   > 5: {np.mean(np.abs(d) > 5) * 100:4.1f} %   "
              f"> 10: {np.mean(np.abs(d) > 10) * 100:4.1f} %   > 20: {np.mean(np.abs(d) > 20) * 100:4.1f} %")
        xm = np.where(m, x, np.nan)
        for n, lab in ((10, "1 s"), (100, "10 s")):
            r = ranges(xm, n)
            print(f"        range within {lab} (25/50/75/95 %): {pct(r, (25, 50, 75, 95))}")
    # the main sway frequencies: the longest moving stretch, both angles
    best, cur, start = (0, 0), 0, 0
    for i in range(N):
        if moving[i] and (i == 0 or sess[i] == sess[i - 1]):
            if cur == 0: start = i
            cur += 1
            if cur > best[1]: best = (start, cur)
        else:
            cur = 0
    a, n = best
    if name.startswith("worn, moving") and n >= 256:
        for label, x in (("side", side), ("face", face)):
            y = x[a:a + n] - np.mean(x[a:a + n])
            sp = np.abs(np.fft.rfft(y * np.hanning(n))) ** 2
            fr = np.fft.rfftfreq(n, 0.1)
            k = np.argsort(sp[1:])[::-1][:3] + 1
            print(f"  {label} sway peaks (longest moving stretch, {n / 600:.1f} min): " +
                  ", ".join(f"{fr[i]:.2f} Hz" for i in k))
    print(f"  shake (5/50/95 %): {pct(shake[m], (5, 50, 95))}")

singles = sum(c.count("s") for c in clk)
doubles = [i for i, c in enumerate(clk) if "D" in c]
false_d = [i for i in doubles if moving[i]]
print(f"\ntap detector: {singles} single clicks ({singles / max(hours, 1e-6):.0f}/h), {len(doubles)} double clicks, "
      f"{len(false_d)} of them while worn and moving (check these against when you tapped on purpose)")
for s in np.unique(sess):
    b = bat[(sess == s) & np.isfinite(bat)]
    if len(b) > 1:
        dur = (t[sess == s].max() - t[sess == s].min()) / 3600
        print(f"battery, session {s}: {b[0]:.2f} -> {b[-1]:.2f} V over {dur:.2f} h")
switches = sum(1 for i in range(1, N) if mode[i] != mode[i - 1] and mode[i] and mode[i - 1])
print(f"mode switches: {switches}")

try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig = plt.figure(figsize=(14, 8))
    ax = fig.add_subplot(2, 1, 1)
    x = np.arange(N) / 600.0
    ax.plot(x, side, lw=0.5, label="side tilt (deg, + right side low)")
    ax.plot(x, face, lw=0.5, label="face tilt (deg, + face up)")
    ax.plot(x, shake * 20, lw=0.5, alpha=0.5, label="shake x 20")
    ax.set_xlabel("minutes (all sessions end to end)"); ax.set_ylim(-60, 90); ax.legend(loc="upper right"); ax.grid(alpha=0.3)
    for i, (lab, y) in enumerate((("side", side), ("face", face))):
        a2 = fig.add_subplot(2, 2, 3 + i)
        for nm, m, c in (("moving", moving, "C0"), ("still", worn & still, "C1")):
            if m.sum() > 10:
                a2.hist(y[m] - np.nanmedian(y[m]), bins=np.arange(-40, 41, 1), alpha=0.6, label=nm, color=c, density=True)
        a2.set_title(f"{lab} tilt, worn: from its resting angle (deg)"); a2.legend(); a2.grid(alpha=0.3)
    fig.tight_layout()
    out = path.rsplit(".", 1)[0] + ".png"
    fig.savefig(out, dpi=110)
    print(f"plot: {out}")
except ImportError:
    print("(no matplotlib: no plot)")
