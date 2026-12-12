"""Pull the wear recorder's log off the pendant and decode it (WEAR_TEST.md).

  python host/wear_pull.py [name] [--cal-up x,y,z --cal-face x,y,z] [--from file.bin]

Saves wear/<date>_<name>.bin (the raw log), .csv (one row per 100 ms sample) and _bursts.csv (the tap capture's
1 s bursts at 400 Hz, one row per sample: for host/tap_report.py) under firmware/pendant/wear/.
Opening the port restarts the pendant; recording carries on as a new session. --from decodes a saved .bin again
(say with a calibration taken later: --cal-up/--cal-face override the one recorded, which is the pendant's own
at each power-on; without a real one the tilt columns are meaningless).

CSV columns: session, t_s (seconds since that power-on), ax, ay, az (sensor axes, g), shake (0-2.5),
side_deg (tilt in the screen's plane from hanging straight, + = the pendant's right side low), face_deg (tilt of the
face from hanging straight, + = face turned up, - = face toward the ground), tilt_deg (total angle from hanging
straight), mode, battery_v (the last 10 s reading), clicks (the tap detector's clicks in this 100 ms: s = single,
D = double).
"""
import os, sys, time, struct, math, datetime, argparse

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(os.path.dirname(HERE), "wear")
MODES = ["fluid", "horizon", "snow", "pendulum", "sand", "lava", "pond", "gem", "relief", "fireflies", "rain", "stars", "pixels"]
REASONS = {1: "power on", 3: "restart", 4: "crash", 5: "watchdog", 6: "watchdog", 7: "watchdog", 8: "deep sleep",
           9: "BROWNOUT", 10: "sdio", 11: "usb"}


def pull():
    import serial
    from serial.tools import list_ports
    port = os.environ.get("PENDANT_PORT") or next((p.device for p in list_ports.comports() if p.vid == 0x303A), None)
    if not port:
        sys.exit("no pendant on USB")
    s = serial.Serial(port, 115200, timeout=0.5)
    s.dtr = True
    time.sleep(3.0)                       # opening the port restarts it: let it boot
    s.reset_input_buffer()
    s.write(b"rec dump\n")
    data, n, t0 = bytearray(), None, time.time()
    got = {}                              # offset -> bytes (firmware since 2026-12-10; "rd" lines are the older one)

    def take(line):
        p = line.split()
        if len(p) == 4 and p[0] == "ro" and p[1].isdigit():
            o = int(p[1]); want = min(64, n - o)
            try:
                b = bytes.fromhex(p[2]); crc = int(p[3], 16)
            except ValueError:
                return
            h = ((2166136261 ^ o) * 16777619) & 0xFFFFFFFF
            for c in b:
                h = ((h ^ c) * 16777619) & 0xFFFFFFFF
            if h == crc and o % 64 == 0 and want > 0 and len(b) >= want:
                got[o] = b[:want]

    while time.time() - t0 < 120:
        line = s.readline().decode(errors="replace").strip()
        if not line:
            continue
        if line.startswith("rec dump end"):
            break
        if line.startswith("rec dump "):
            n = int(line.split()[2])
            print(f"pulling {n / 1024:.0f} KB ...")
        elif line.startswith("rd ") and n is not None:
            data += bytes.fromhex(line[3:])
        elif line.startswith("ro ") and n is not None:
            take(line)
    if got:
        missing = [o for o in range(0, n, 64) if o not in got]
        first = len(missing)
        for _ in range(5):                # ask again for each line that didn't arrive whole
            for o in missing:
                s.write(f"rec read {o}\n".encode()); t1 = time.time()
                while o not in got and time.time() - t1 < 1.0:
                    take(s.readline().decode(errors="replace").strip())
            missing = [o for o in missing if o not in got]
            if not missing:
                break
        if first:
            print(f"{first} lines were dropped on the way; {first - len(missing)} fetched again")
        data = bytearray(b"".join(got.get(o, b"\x00" * min(64, n - o)) for o in range(0, n, 64)))   # a hole keeps the rest aligned
        if missing:
            print(f"warning: {len(missing)} lines (64 bytes each) never arrived")
    s.close()
    if n is None:
        sys.exit("the pendant didn't answer \"rec dump\" (is the wear-recorder firmware on it?)")
    if len(data) != n:
        print(f"warning: got {len(data)} of {n} bytes")
    return bytes(data)


def basis(up, face):
    def norm(v):
        m = math.sqrt(sum(c * c for c in v)) or 1.0
        return [c / m for c in v]
    u = norm(up)                                         # up, in sensor axes
    f = norm(face)                                       # out of the screen (face-up reading)
    d = sum(a * b for a, b in zip(f, u))
    f = norm([a - d * b for a, b in zip(f, u)])          # made square to up
    r = [u[1] * f[2] - u[2] * f[1], u[2] * f[0] - u[0] * f[2], u[0] * f[1] - u[1] * f[0]]   # up x out: the viewer's right
    return u, f, r


def decode(data, cal_up=None, cal_face=None):
    rows, sessions, bursts = [], [], []
    sess, sync, k, mode, bat = -1, 0, 0, -1, float("nan")
    up, face = cal_up, cal_face
    B = None
    clicks = ""
    for o in range(0, len(data) - 7, 8):
        typ, a, x, y, z = struct.unpack_from("<BBhhh", data, o)
        ms = (y & 0xFFFF) | ((z & 0xFFFF) << 16)
        if typ == 0xFF:
            break
        if typ == 0x10:
            sess += 1; sync = ms; k = 0
            sessions.append({"session": sess, "reason": REASONS.get(a, str(a)), "boot": x, "cal_up": None, "cal_face": None})
        elif typ in (0x11, 0x12):
            v = [x / 1000.0, y / 1000.0, z / 1000.0]
            sessions[-1]["cal_up" if typ == 0x11 else "cal_face"] = v
            if typ == 0x11 and cal_up is None: up = v
            if typ == 0x12 and cal_face is None: face = v
            B = basis(up, face) if up and face else None
        elif typ == 0x02:
            sync = ms; k = 0
            if a != 0xFF:
                mode = a; bat = x / 1000.0
        elif typ == 0x03:
            sync = ms; k = 0
            if a == 1:
                clicks += "D" if x & 0x20 else "s"
            elif a == 2:
                mode = x
            elif a == 4 and sessions:
                sessions[-1]["rec_on"] = ms / 1000.0
        elif typ == 0x20:                               # a tap-capture burst: header, then x samples
            sync = ms; k = 0
            bursts.append({"session": sess, "t_s": ms / 1000.0, "clicks": a, "n": x, "s": []})
        elif typ == 0x21 and bursts:
            b = bursts[-1]
            if not b["s"]:
                b["peak_mg"] = a * 16
            b["s"].append((x / 1000.0, y / 1000.0, z / 1000.0))
        elif typ == 0x01:
            g = [x / 1000.0, y / 1000.0, z / 1000.0]
            side = face_deg = tilt = float("nan")
            if B:
                u, f, r = B
                gd = sum(p * q for p, q in zip(g, u))      # along the pendant's up: +1 hanging straight
                gi = sum(p * q for p, q in zip(g, f))      # out of the face: +1 lying face up
                gr = sum(p * q for p, q in zip(g, r))      # the reading is the reaction: gravity's right is -gr
                side = math.degrees(math.atan2(-gr, gd))
                face_deg = math.degrees(math.atan2(gi, gd))
                m = math.sqrt(gd * gd + gi * gi + gr * gr) or 1.0
                tilt = math.degrees(math.acos(max(-1.0, min(1.0, gd / m))))
            rows.append((sess, (sync + 100 * k) / 1000.0, *g, a / 100.0, side, face_deg, tilt,
                         MODES[mode] if 0 <= mode < len(MODES) else "charge" if mode == 0x7E else "", bat, clicks))
            clicks = ""
            k += 1
    return rows, sessions, bursts


def write_bursts(path, bursts, label=""):
    """One row per 400 Hz sample: burst, label, session, t_s (when the burst ended), clicks (1 single, 2 double,
    4 switched the mode), peak_mg, i (sample; the trigger is at 128), ax, ay, az (g)."""
    with open(path, "w", encoding="utf8") as f:
        f.write("burst,label,session,t_s,clicks,peak_mg,i,ax,ay,az\n")
        for bi, b in enumerate(bursts):
            for i, s in enumerate(b["s"]):
                f.write(f"{bi},{b.get('label', label)},{b['session']},{b['t_s']:.2f},{b['clicks']},{b.get('peak_mg', 0)},{i},"
                        f"{s[0]:.3f},{s[1]:.3f},{s[2]:.3f}\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name", nargs="?", default="wear")
    ap.add_argument("--cal-up"); ap.add_argument("--cal-face"); ap.add_argument("--from", dest="src")
    args = ap.parse_args()
    cu = [float(v) for v in args.cal_up.split(",")] if args.cal_up else None
    cf = [float(v) for v in args.cal_face.split(",")] if args.cal_face else None
    os.makedirs(OUT, exist_ok=True)
    if args.src:
        data = open(args.src, "rb").read()
        base = os.path.splitext(args.src)[0]
    else:
        data = pull()
        base = os.path.join(OUT, datetime.datetime.now().strftime("%Y-%m-%d_%H%M_") + args.name)
        open(base + ".bin", "wb").write(data)
    rows, sessions, bursts = decode(data, cu, cf)
    if bursts:
        write_bursts(base + "_bursts.csv", bursts, "wear")
        print(f"{len(bursts)} tap-capture bursts -> {base}_bursts.csv")
    with open(base + ".csv", "w", encoding="utf8") as f:
        f.write("session,t_s,ax,ay,az,shake,side_deg,face_deg,tilt_deg,mode,battery_v,clicks\n")
        for r in rows:
            f.write(f"{r[0]},{r[1]:.1f},{r[2]:.3f},{r[3]:.3f},{r[4]:.3f},{r[5]:.2f},{r[6]:.1f},{r[7]:.1f},{r[8]:.1f},{r[9]},{r[10]:.2f},{r[11]}\n")
    print(f"{len(rows)} samples ({len(rows) / 36000:.2f} h) in {len(sessions)} session(s) -> {base}.csv")
    for s in sessions:
        default = s["cal_up"] == [0.0, 1.0, 0.0]
        print(f"  session {s['session']}: power-on #{s['boot']} ({s['reason']}), cal up {s['cal_up']}, face {s['cal_face']}"
              + ("  <- NOT CALIBRATED: tilt columns are wrong; decode again with --cal-up/--cal-face" if default and not cu else ""))


if __name__ == "__main__":
    main()
