"""The guided tap session (WEAR_TEST.md, part 2): about 10 minutes with the pendant on USB. It walks you through
real double taps (worn, gentle, in the hand) and things that must not count (single taps, pats, bumps, walking),
records every jolt as a 1 s burst at 400 Hz with what the sensor's own detector made of it, and labels each burst
by the step it happened in. host/tap_report.py then tunes the double tap from them.

  python host/tap_study.py            (from firmware/pendant; Enter moves through the steps)

--worn (2026-12-10, use this one: a USB cable weighs the pendant down and changes how a tap moves it) does the same
with the pendant UNPLUGGED on its cord: it records the jolts into its own flash, this script only prompts and times
the steps (the two clocks are matched before unplugging), then pulls the log once it's plugged back in and labels it.

Saves wear/<date>_taps_bursts.csv. While it runs the pendant doesn't switch modes on a double tap (so the bursts
stay whole); it says what its detector saw after each one.
"""
import os, sys, time, datetime, msvcrt

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from wear_pull import write_bursts, pull, decode, OUT   # noqa: E402

STEPS = [
    ("worn-double", 10, "WEAR it (cord round your neck, the USB cable slack), stand as usual. DOUBLE TAP it the way "
                        "you naturally would, 10 times, a few seconds apart."),
    ("worn-double-soft", 10, "Still wearing it: the GENTLEST double tap you'd expect to work, 10 times."),
    ("worn-double-firm", 6, "Still wearing it: a FIRM double tap, 6 times."),
    ("hand-double", 10, "HOLD it in your hand, looking at the screen: double tap 10 times."),
    ("worn-single", 10, "Wearing it: SINGLE taps, 10 times, a few seconds apart (these must not count)."),
    ("not-taps", 12, "Wearing it, things that must NOT count, about a dozen: pat your chest beside it, adjust your shirt, "
                     "pick it up and let it drop back against you, brush it with your arm, lean on a table."),
    ("moving", 0, "Wearing it: walk around as far as the cable lets you, sit down and stand up, bend down, turn "
                  "quickly - about a minute."),
]
CL = {0: "nothing", 1: "single", 2: "DOUBLE", 3: "single + DOUBLE"}


def wait_enter():
    while not msvcrt.kbhit():
        time.sleep(0.02)
    msvcrt.getwch()


def worn(selftest=False):
    """The same steps with the pendant unplugged. selftest: no unplugging or Enter, a 5 mg trigger, 5 s a step."""
    import json, re, serial
    from serial.tools import list_ports
    find = lambda: next((p for p in list_ports.comports() if p.vid == 0x303A), None)
    dev = find()
    if not dev:
        sys.exit("no pendant on USB: plug it in, switch ON, and start again")
    s = serial.Serial(dev.device, 115200, timeout=0.1); s.dtr = True
    print("getting the pendant ready (about 10 seconds) ...")
    time.sleep(3.0); s.reset_input_buffer()

    def ask(cmd, pat, secs=5.0):
        s.write((cmd + "\n").encode()); t0 = time.time()
        while time.time() - t0 < secs:
            l = s.readline().decode(errors="replace").strip()
            m = re.search(pat, l)
            if m:
                return m
        sys.exit(f'the pendant didn\'t answer "{cmd}" as expected')

    st = ask("rec", r"rec (ON|off)(.*)")
    used = re.search(r"(\d+) of \d+ KB", st[0])
    if used and int(used[1]) > 0 and "--erase" not in sys.argv:
        sys.exit(f"the pendant holds {used[1]} KB of recordings. Pull them (wear_pull.py), then run this with --erase")
    ask("rec erase", r"rec erase: done", 60)
    ask("rec on", r"rec ON")
    if selftest:
        ask("tap trig 5", r"tap trig 5")
    m = ask("tap capture", r"tap capture (on|off).*clock (\d+)")
    if m[1] == "off":
        m = ask("tap capture", r"tap capture (on).*clock (\d+)")
    t0 = time.time() - int(m[2]) / 1000.0                  # the PC time at which the pendant's clock was 0
    if not selftest:
        bat = ask("info", r"battery ([\d.]+) V")
        print(f"ready (battery {bat[1]} V).\n\nNow UNPLUG the pendant and leave its switch ON. Put it on.")
        while find():                                      # the port must stay open until it's gone: closing it restarts the pendant
            time.sleep(0.3)
        try:
            s.close()
        except Exception:
            pass
        print("unplugged, and it's recording by itself.")
    os.makedirs(OUT, exist_ok=True)
    base = os.path.join(OUT, datetime.datetime.now().strftime("%Y-%m-%d_%H%M_taps"))
    print("\nThe tap study: 7 short steps. Press Enter to start a step, do it, press Enter when done.\n"
          "The animation won't change on a double tap during this: that's on purpose. Leave ~2 seconds between taps.\n")
    spans = []
    for i, (lab, n, text) in enumerate(STEPS):
        text = text.replace("cord round your neck, the USB cable slack", "cord round your neck").replace(
            "walk around as far as the cable lets you", "walk around")
        print(f"Step {i + 1}/{len(STEPS)}: {text}")
        if not selftest:
            print("  (Enter to start)"); wait_enter()
        a = time.time() - t0
        print("  recording ... (Enter when done)")
        if selftest:
            time.sleep(5)
        else:
            wait_enter()
        spans.append((lab, a, time.time() - t0 + 1.2))     # a burst is stamped when it ends, ~0.7 s after the tap
        json.dump(spans, open(base + "_steps.json", "w"))  # kept as we go
        time.sleep(1.3); print("  done\n")
    print("All steps done. Wait a moment ...")
    time.sleep(9)                                          # the log's last few seconds reach the flash
    if selftest:
        s.close()
    else:
        print("\nPlug the pendant back in (any time, switch ON).")
        while not find():
            time.sleep(0.5)
        time.sleep(3)
    label(base, spans, pull())


def label(base, spans, data):
    """decode a pulled log, label its bursts by the steps' times, save them and print the counts"""
    open(base + ".bin", "wb").write(data)
    _, sessions, bursts = decode(data)
    on = [x["session"] for x in sessions if "rec_on" in x]
    out = []
    for b in bursts:
        lab = next((l for l, a, z in spans if a <= b["t_s"] <= z), None)
        if on and b["session"] == on[-1] and lab:
            b["label"] = lab; out.append(b)
    write_bursts(base + "_bursts.csv", out)
    print()
    for (lab, a, z), (_, n, _t) in zip(spans, STEPS):
        got = [b for b in out if b["label"] == lab]
        print(f"  {lab:18s} {len(got):3d} jolts{f' (asked for {n})' if n else '':16s} detector said double: {sum(1 for b in got if b['clicks'] & 2)}")
    print(f"\n{len(out)} of {len(bursts)} bursts labelled -> {base}_bursts.csv")


def main():
    if "--relabel" in sys.argv:                            # --relabel wear/<date>_taps_steps.json: pull and label again
        import json
        p = sys.argv[sys.argv.index("--relabel") + 1]
        return label(p.replace("_steps.json", ""), json.load(open(p)), pull())
    if "--worn" in sys.argv or "--selftest" in sys.argv:
        return worn("--selftest" in sys.argv)
    import serial
    from serial.tools import list_ports
    port = os.environ.get("PENDANT_PORT") or next((p.device for p in list_ports.comports() if p.vid == 0x303A), None)
    if not port:
        sys.exit("no pendant on USB")
    s = serial.Serial(port, 115200, timeout=0.05)
    s.dtr = True
    print("connecting (the pendant restarts) ...")
    time.sleep(3.0)
    s.reset_input_buffer()
    s.write(b"tap capture\n")
    bursts, label, cur, hexbuf = [], None, None, []
    buf = b""

    def poll():
        nonlocal buf, cur, hexbuf
        buf += s.read(4096)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            line = line.decode(errors="replace").strip()
            if line.startswith("tap capture"):
                print("  pendant: " + line)
            elif line.startswith("tb end") and cur is not None:
                raw = bytes.fromhex("".join(hexbuf))
                n = len(raw) // 6
                cur["s"] = [tuple(int.from_bytes(raw[6 * i + 2 * k:6 * i + 2 * k + 2], "little", signed=True) / 1000.0
                                  for k in range(3)) for i in range(n)]
                if label:
                    cur["label"] = label
                    bursts.append(cur)
                    got = sum(1 for b in bursts if b["label"] == label)
                    print(f"  jolt {got}: peak {cur['peak_mg'] / 1000:.2f} g, the detector saw {CL[cur['clicks'] & 3]}")
                cur, hexbuf = None, []
            elif line.startswith("tbd ") and cur is not None:
                hexbuf.append(line[4:])
            elif line.startswith("tb "):
                p = line.split()
                cur = {"session": 0, "t_s": int(p[2]) / 1000.0, "clicks": int(p[4]), "peak_mg": int(p[5])}
                hexbuf = []

    t_end = time.time() + 1.0
    while time.time() < t_end:
        poll()
    print("\nThe tap study: 7 short steps. Read each one, press Enter to start it, do it, press Enter when done.\n")
    for i, (lab, n, text) in enumerate(STEPS):
        print(f"Step {i + 1}/{len(STEPS)}: {text}")
        print("  (Enter to start)")
        while not msvcrt.kbhit():
            poll(); time.sleep(0.02)
        msvcrt.getwch()
        label = lab
        print("  recording ... (Enter when done)")
        while not msvcrt.kbhit():
            poll(); time.sleep(0.02)
        msvcrt.getwch()
        t_end = time.time() + 1.2          # a burst still being captured
        while time.time() < t_end:
            poll()
        label = None
        got = [b for b in bursts if b["label"] == lab]
        d = sum(1 for b in got if b["clicks"] & 2)
        print(f"  step done: {len(got)} jolts, the detector called {d} of them a double tap\n")
    s.write(b"tap capture\n")
    s.close()
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, datetime.datetime.now().strftime("%Y-%m-%d_%H%M_taps_bursts.csv"))
    write_bursts(path, bursts)
    print(f"{len(bursts)} bursts -> {path}\nNext: python host/tap_report.py {path}")


if __name__ == "__main__":
    main()
