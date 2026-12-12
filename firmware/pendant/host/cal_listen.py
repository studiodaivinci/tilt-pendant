"""Keep the USB port open, run "cal auto" (re-armed every 110 s) until the pendant reports it is calibrated,
then print a few status lines. Usage: cal_listen.py <logfile> [minutes]"""
import sys, time, serial
def pendant_port():
    """The pendant's COM port: $PENDANT_PORT, else the first Espressif USB device (VID 303A)."""
    import os
    from serial.tools import list_ports
    if os.environ.get("PENDANT_PORT"): return os.environ["PENDANT_PORT"]
    for p in list_ports.comports():
        if p.vid == 0x303A: return p.device
    sys.exit("no pendant on USB (no Espressif 303A device); plug it in or set PENDANT_PORT")
log = open(sys.argv[1], "w", buffering=1, encoding="utf8")
mins = float(sys.argv[2]) if len(sys.argv) > 2 else 12
s = serial.Serial(pendant_port(), 115200, timeout=0.2)
s.dtr = True
time.sleep(0.3)
end = time.time() + mins * 60
armed = 0
done_at = None
while time.time() < end:
    if done_at is None and time.time() - armed > 110:
        s.write(b"cal auto\n"); armed = time.time()
    line = s.readline().decode(errors="replace").rstrip()
    if not line: continue
    if line.startswith("  "): continue
    log.write(time.strftime("%H:%M:%S ") + line + "\n")
    if "cal auto: done" in line and done_at is None:
        done_at = time.time(); s.write(b"info\n")
    if done_at and time.time() - done_at > 6: break
s.close()
log.write("listener finished\n")
