"""Talk to the pendant over USB: serial_cmd.py [seconds] [command ...]. Prints what it says."""
import sys, time, serial
def pendant_port():
    """The pendant's COM port: $PENDANT_PORT, else the first Espressif USB device (VID 303A)."""
    import os
    from serial.tools import list_ports
    if os.environ.get("PENDANT_PORT"): return os.environ["PENDANT_PORT"]
    for p in list_ports.comports():
        if p.vid == 0x303A: return p.device
    sys.exit("no pendant on USB (no Espressif 303A device); plug it in or set PENDANT_PORT")
secs = float(sys.argv[1]) if len(sys.argv) > 1 else 5
cmds = sys.argv[2:]
s = serial.Serial(pendant_port(), 115200, timeout=0.2)
s.dtr = True
time.sleep(0.3)
for c in cmds:
    s.write((c + "\n").encode()); time.sleep(0.6)
end = time.time() + secs
while time.time() < end:
    line = s.readline()
    if line: print(line.decode(errors="replace").rstrip())
s.close()
