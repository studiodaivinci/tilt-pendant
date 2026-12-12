"""Each animation for 6 s with the chip asleep between frames, as it is on the battery, though a computer is in:
fps, and how much of the time it slept. Run from firmware/pendant:  python host/sleep_test.py"""
import sys, time, serial
from serial.tools import list_ports


def port():
    return next((p.device for p in list_ports.comports() if p.vid == 0x303A), None)


def opened():
    s = serial.Serial(); s.port = port(); s.baudrate = 115200; s.timeout = 0.3
    s.dtr = True; s.rts = True          # opened like this the chip isn't restarted
    s.open(); return s


s = opened(); time.sleep(2.5)
s.write(b"sleep test\n"); t0 = time.time(); ok = True
while time.time() - t0 < 86:
    try:
        l = s.readline().decode(errors="replace").rstrip()
        if l.startswith(("sleep", "gesture", "tap")) or "ERROR" in l or "restart" in l: print(l)
    except serial.SerialException:
        ok = False; s.close(); break
if not ok:
    print("USB dropped out, as expected"); time.sleep(max(0, 90 - (time.time() - t0)))


def ask(cmd, want, secs):
    """The answer's lines. It takes itself off USB and back on once it's awake (main.cpp usbFrame), so try again."""
    global s
    for _ in range(8):
        try:
            if not s.is_open:
                while not port(): time.sleep(1)
                s = opened(); time.sleep(0.5)
            s.write(cmd + b"\n"); t1 = time.time(); got = []
            while time.time() - t1 < secs:
                l = s.readline().decode(errors="replace").rstrip()
                if l.startswith(want): got.append(l)
            if got: return got
        except (serial.SerialException, OSError):
            s.close()
        time.sleep(2)
    return ["no answer to " + cmd.decode()]


print("\n".join(ask(b"sleep results", ("sleep ",), 2) + ask(b"info", ("last", "bat"), 2)))
s.close()
