"""Guided calibration by hand: cal_pose.py [seconds]. Keeps the port open, watches the live accelerometer, and sends
"cal up" once the pendant is held upright and fairly still, then "cal face" once it lies face up.

Why not "cal auto": it takes the FIRST still pose with the screen vertical as upright, so a pendant resting on its side
on the desk is captured 90 degrees off, and it needs 2 s within 0.05 g, which a hand rarely manages (2026-12-09, 12-10).
Here a pose only counts near where it should be: the sensor sits the same way in every pendant (UP from pendant 1)."""
import re, sys, time, serial
from serial.tools import list_ports
def pendant_port():
    import os
    return os.environ.get("PENDANT_PORT") or next((p.device for p in list_ports.comports() if p.vid == 0x303A), None) or sys.exit("no pendant on USB")
UP, FACE = (-0.97, -0.04, 0.25), (0.0, 0.0, 1.0)
secs = float(sys.argv[1]) if len(sys.argv) > 1 else 240
s = serial.Serial(pendant_port(), 115200, timeout=0.2); s.dtr = True; time.sleep(0.5)
near = lambda a, b: sum(x * y for x, y in zip(a, b)) / (sum(x * x for x in a) ** .5 * sum(x * x for x in b) ** .5) > 0.90   # 26 deg
stage, last, t0, shown, bats = 0, None, time.time(), None, []
while time.time() - t0 < secs and stage < 2:
    l = s.readline().decode(errors="replace").rstrip()
    m = re.search(r"acc ([-+\d.]+) ([-+\d.]+) ([-+\d.]+)", l)
    if not m: continue
    a = tuple(map(float, m.groups()))
    v = re.search(r"bat ([\d.]+) V", l)
    if v: bats.append((time.time() - t0, float(v[1])))
    if shown is None or max(abs(x - y) for x, y in zip(a, shown)) > 0.15: print(f"{time.time()-t0:5.0f} s  acc {a}", flush=True); shown = a
    still = last is not None and max(abs(x - y) for x, y in zip(a, last)) < 0.06
    if still and near(a, (UP, FACE)[stage]):
        s.write((("cal up", "cal face")[stage] + "\n").encode())
        t1 = time.time()
        while time.time() - t1 < 4:
            r = s.readline().decode(errors="replace").rstrip()
            if "saved" in r: print("   ", r, flush=True); stage += 1; break
        last = None
    else: last = a
print("calibrated" if stage == 2 else f"timed out: {('upright', 'face up')[stage]} not captured")
if stage == 2:
    s.write(b"info\n"); t1 = time.time()
    while time.time() - t1 < 3:
        r = s.readline().decode(errors="replace").rstrip()
        if r.startswith(("color", "cal ", "battery")): print(r)
if bats: print(f"battery {bats[0][1]:.2f} V at {bats[0][0]:.0f} s -> {bats[-1][1]:.2f} V at {bats[-1][0]:.0f} s")
s.close()
