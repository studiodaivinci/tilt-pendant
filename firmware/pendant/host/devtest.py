"""Run each mode on the pendant for <secs> and print its switch time, fps (min), step/draw ms and free heap.
Usage: devtest.py <secs> [mode ...]   (default: every mode in the registry). Leaves it on fluid."""
import sys, time, re, serial
from serial.tools import list_ports
port = next(p.device for p in list_ports.comports() if p.vid == 0x303A)
modes = sys.argv[2:] or "fluid horizon snow pendulum sand lava pond gem relief fireflies rain stars pixels".split()
secs = float(sys.argv[1])
s = serial.Serial(port, 115200, timeout=0.2); s.dtr = True; time.sleep(0.3)
def cmd(c): s.write((c + "\n").encode())
for m in modes:
    cmd("anim " + m); t0 = time.time(); sw = None; fps = []; sim = []; draw = []; heap = None; other = []
    while time.time() - t0 < secs:
        l = s.readline().decode(errors="replace").rstrip()
        if not l: continue
        h = re.search(r"free heap (\d+)", l)
        if h and heap is None: heap = l.strip(); sw = time.time() - t0
        f = re.match(r"fps ([\d.]+)\s+sim ([\d.]+) ms\s+draw ([\d.]+) ms", l)
        if f and time.time() - t0 > 2.5:
            fps.append(float(f[1])); sim.append(float(f[2])); draw.append(float(f[3]))
        elif not f and not l.startswith("  ") and not h: other.append(l)
    av = lambda a: sum(a) / len(a) if a else float("nan")
    print(f"{m:10s} switch {sw if sw is not None else -1:5.2f} s  fps {av(fps):5.1f} (min {min(fps) if fps else 0:4.1f})  sim {av(sim):5.1f}  draw {av(draw):5.1f}  | {heap}")
    for o in other[:4]: print("    ", o)
cmd("anim fluid"); time.sleep(0.5); s.close()
