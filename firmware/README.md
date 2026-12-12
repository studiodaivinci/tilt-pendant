# Firmware

`pendant/` is the pendant's program: PlatformIO, the Arduino core for the ESP32-C3. Thirteen animations ("modes"), a
FLIP liquid simulation in fixed-point maths, the motion sensor's double tap, a face-down gesture for colours, and a
charging screen.

## Install it

```
pip install -r requirements.txt          # PlatformIO, pyserial and the rest
cd firmware/pendant
pio run -t upload
```

PlatformIO finds the board by its USB id (Espressif, 303A), whatever port number the computer gives it. The pendant's
switch can be on or off: USB powers it either way.

## Calibrate it

Each pendant needs this once, because the sensor never sits exactly the same way twice (skip it and the sea is
sideways: [../docs/MISTAKES.md](../docs/MISTAKES.md#4-the-sea-was-sideways-and-then-a-storm)). With the pendant on USB:

```
python host/cal_pose.py
```

Hold it upright (cord end up, screen facing you) for about 8 seconds, then lay it face up for about 8 seconds. It only
accepts poses near the right ones, and stores them in flash. (The serial command `cal auto` does the same without the
script, but it takes the first still pose with the screen vertical as upright, so a pendant resting on its side gets
captured 90° off.)

If the picture is rotated or mirrored on your board, `top 0-3` and `mirror 0|1` fix it.

## Talk to it

`python host/serial_cmd.py <seconds> "<command>" ...` sends commands over USB (115200 baud) and prints the replies.
The useful ones:

| Command | What |
|---|---|
| `info` | Colour, orientation, calibration, the tap threshold, battery voltage, free memory, the last restart's reason |
| `anim` / `anim <name>` / `anim next` | List the modes / switch |
| `color lagoon\|ember\|violet` | The colourway |
| `tap <mg>` / `tap off` / `tap on` | The double tap's threshold (default 1200 mg) |
| `bat` | What the battery sense makes of it |
| `charge 45 50` | Show the charging screen with made-up numbers for 30 s |

The whole list is at the top of [`pendant/src/main.cpp`](pendant/src/main.cpp). Settings live in flash and survive
power-off.

## The modes

In the double tap's order: **fluid, rain, fireflies, horizon, snow, sand, pond, pendulum, relief, lava, gem, stars,
pixels.** Each is one header in `pendant/src/modes/`. 24 more that were tried and cut are in
`pendant/src/modes/cut/`, out of the build (they're working code; bringing one back is three lines).

To write your own, read [`pendant/MODES.md`](pendant/MODES.md): the interface, the memory and timing budgets, the
fixed-point rules (the ESP32-C3 has no floating-point unit), and the PC harness that runs any mode through a 24-second
motion script without a pendant.

## The PC harness and tools (`pendant/host/`)

| File | What |
|---|---|
| `host.cpp` | Runs any mode on a PC through a scripted 24 s of stillness, sways, a tilt and a shake; saves frames and measures flicker, sway response and time. Build with any clang: `clang -O2 -std=c++17 host/host.cpp -o host.exe` |
| `sheet.py`, `gif.py`, `clip.py`, `keyframes.py` | Contact sheets, GIF previews, review videos (needs ffmpeg) and key-frame grids from the harness's frames |
| `serial_cmd.py`, `devtest.py`, `cal_pose.py`, `cal_listen.py` | Talk to a pendant; time every mode on it; calibrate |
| `bake_relief.cpp`, `bake_type.py`, `bake_charge.py` | Bake tables into `src/`: the relief's carving, the charging screen's lettering (Josefin Sans, OFL), the charge curve (from a recorded discharge and charge) |
| `charge_test.py` (+ `.cpp`), `sleep_test.py` | The charging screen on the PC; how long each mode sleeps between frames on the pendant |
| `wear_pull.py`, `wear_report.py`, `tap_study.py`, `tap_tune.py`, `tap_report.py` | The wear test and the tap study: [`pendant/WEAR_TEST.md`](pendant/WEAR_TEST.md) |

## Checking the wiring without this firmware

[`sensor_check.py`](sensor_check.py) is a MicroPython script: with MicroPython on the board it finds the sensor at
0x19 on SDA GPIO0 / SCL GPIO3, reads it, and reads the battery pin. The maker used it to prove all four sensor wires
before closing the first pendant.
