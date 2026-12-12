# Hardware: the board, its two problems, the wiring

What's inside, how it connects, and the two things about the screen board you have to fix. Checked against
Waveshare's schematic, SparkFun's schematic and the battery's datasheet, then against the real parts with a meter.

## What's inside

Seen from the screen side, foot to cord end: the **screen board** with its USB-C in the foot; a 3.9 mm wiring bay
with the **switch** standing in a floor pocket, its lever out through a slot in the back; the **battery** on two rails;
the **sensor** under the battery in a trough, its pads facing the back; the **cord tunnel** through the solid top of
the back shell. The case is two shells, 23.4 x 53.1 mm, 10.4 mm thick at the foot and 10.85 at the cord end, about
11 g closed. There's no glass over the screen: the bare LCD is the floor of a shallow well.

![The back shell with the board and the sensor laid in, before the battery](photos/inside_the_case.jpg)

*The first dry fit, no glue: the screen board screen up in its well at the left (the foot), the sensor chip side up
in its trough under Kapton, yellow and blue looping round to the board, red and black passing under it. The battery
and the switch aren't in yet.*

## Will it all work together?

| Connection | Check | Result |
|---|---|---|
| Sensor power | LIS3DH runs on 1.7-3.6 V; the board's 3V3 pad is the 3.3 V rail (ME6217 regulator) | OK |
| Sensor data | I2C on any ESP32-C3 pin: pads **0 (SDA)** and **3 (SCL)**. Address 0x19. The LCD uses SPI on GPIO 4-8 | OK, no clash |
| Sensor pull-ups | 2.2 kΩ on the sensor board | OK |
| Sensor LED | A red power LED, about 1 mA, facing the battery | Left on (under 1% of the run time). You'll see it glow when the battery is flat and the screen is off. |
| Battery | 3.7 V LiPo, charged to 4.2 V; the board's charger (PL4054) charges to 4.2 V | OK |
| Battery protection | The pack cuts off at about 2.4 V, and at 4.2 V when charging | OK |
| Battery level | BAT_ADC on GPIO1, through a 100k/100k divider | OK: the firmware reads it |
| **Backlight** | LCD backlight wired to 3V3 through a resistor; no pin controls it | **Problem: issue 1** |
| **Charge current** | R6 = 1 kΩ on the charger's PROG pin asks for about 1 A; the cell's limit is 110 mA | **Problem: issue 2** |
| Firmware | The ESP32-C3 has no floating-point unit, so the animations use fixed-point maths | OK |

### Issue 1: the backlight is always on, so the pendant gets a switch

The ESP32 can sleep, but the screen's light stays on (about 20 mA) whenever the battery is connected: a "sleeping"
pendant would be flat in about 5 hours. So a tiny slide switch sits between the battery's + wire and the board's VBAT
pad. Slide it on to wear it, off to put it away. **Charging needs the switch on** (the charging screen shows while it
charges).

### Issue 2: the charger is set too fast for a small battery

R6 (1 kΩ, next to the charger chip) sets the charge current at about 1000 V / R, so the stock part asks for about 1 A;
the chip's own limits and heat hold it nearer 300-500 mA. The 110 mAh cell's maximum is 110 mA. Charging at three or
four times its rate heats it past the 45 °C limit for charging a LiPo (see [Heat](#heat)). **Replace R6 with a
10 kΩ**: about 100 mA. A different battery doesn't avoid it: the stock setting suits about 500 mAh or more, a cell
wider than the whole pendant, and the people wearing these will charge them on any charger, so the limit has to be on
the board.

R6 is an **0201** (0.6 x 0.3 mm). A 10 kΩ 0402 from the kit can be laid across its pads, a normal repair. This is
the hardest joint in the build, and it's the one the maker handed to a repair shop
([MISTAKES.md](MISTAKES.md#2-a-part-the-size-of-a-grain-of-sand)).

#### Finding R6

The board has no part labels. The charger is the 5-legged chip (SOT-23-5) beside the USB-C on the VBAT side. R6 is one
of the two 0201s just past its 2-leg side, one under each leg.

![R6 under the microscope](photos/r6_marked.jpg)

The meter picks which (board unplugged, no battery):

1. Beep mode: of the chip's two legs on that side, the one that beeps to the 5V pad is its power leg (**leg A**,
   nearer the USB-C). The silent one is PROG (**leg B**, nearer the board's edge). R6 is the 0201 under leg B.
2. Ω mode, from leg B to the G pad by VBAT: probing the chip's leg is easier and safer than probing a 0.6 mm part.
   - **About 1 kΩ: the original R6. Swap it.** All three of the maker's boards read 1.009-1.011 kΩ.
   - **About 10 kΩ or more:** Waveshare changed it. Leave it.
3. Check the meter first on a known 10 kΩ from the kit (9.5-10.5 kΩ), then read leg B to G both ways round. A plain
   resistor reads the same both ways.

After the swap, leg B to G should read 9-11 kΩ (the maker's three: 10.2-10.4 kΩ, about 97 mA). **Never charge a
battery on an unmodified board to find out.**

## The pads

![The board's back, its pad names printed along both edges](photos/board_back_pads.jpg)

Board face down, USB-C toward you. **Count the pads from the USB-C end** on each edge (at the far end a post can hide
a pad). Each printed name sits just on the USB-C side of its own pad.

| Edge | Pad | Name | What goes on it |
|---|---|---|---|
| 5V side | 1 | G | sensor black |
| | 2 | 3V3 | sensor red |
| | 3 | 5V | **nothing, ever** (5 V kills the sensor; Kapton goes over it) |
| | 4 | 3 | sensor yellow (SCL) |
| | 5 | 2 | nothing |
| | 6 | 0 | sensor blue (SDA) |
| VBAT side | 1 | G | battery black |
| | 2 | G | nothing |
| | 3 | VBAT | switch white |
| | 4-6 | 10, 20, 21 | nothing |

The sensor's back has no pad names. Back side up, round hole on the left, the four test pads are numbered 1 to 4 from
the top: **1 GND (TP8), 2 3V3 (TP7), 3 SDA (TP6), 4 SCL (TP5)**. Ground's pad is on the far edge from the hole marked
GND on the front. A meter proves 1 and 2 ([BUILD.md, check 4](BUILD.md#meter-checks)); SDA and SCL read the same, so
3 and 4 follow SparkFun's file. If they're swapped, nothing is harmed: it's two pin numbers in the firmware.

![The sensor's back: the round hole on the left, the four test pads along the right end](photos/sensor_back_pads.jpg)

![A sensor with its four wires on: yellow out to the left, blue and red straight down, black out to the right](photos/sensor_wired.jpg)

*Seen here with the round hole at the top: yellow on pad 4, blue on 3, red on 2, black on 1.*

## Wiring

Sides are as seen from the screen side. Cut lengths are each wire's path in the case plus 8 mm (2 mm stripped at each
end, a little slack). All 30 AWG silicone wire except the battery's own leads.

| Wire | From | To | Cut |
|---|---|---|---|
| Blue (SDA) | sensor pad 3 (TP6) | board **0** (5V side, pad 6) | 26 mm |
| Yellow (SCL) | sensor pad 4 (TP5) | board **3** (5V side, pad 4) | 27 mm |
| Red (3V3) | sensor pad 2 (TP7) | board **3V3** (5V side, pad 2) | 43 mm |
| Black (GND) | sensor pad 1 (TP8) | board **G** (5V side, pad 1) | 44 mm |
| White (VBAT) | the switch's end pin that stands apart from the other two | board **VBAT** (VBAT side, pad 3) | 29 mm (or cut 32 and trim at VBAT) |
| Battery + (the pack's red) | battery | the switch's middle pin | **9 mm** from the tape, 2 mm of it bare |
| Battery - (the pack's black) | battery | board **G** (VBAT side, pad 1) | **36 mm** from the tape, 2 mm of it bare; it runs inside the left post |

The battery leads don't follow the +8 rule: their paths already end on the pin or pad, and a 1 mm lead has no room for
a loop ([MISTAKES.md](MISTAKES.md#6-battery-leads-cut-too-long)). The switch's third pin stays empty. **The switch is
ON when its lever is slid toward the pin that carries the white wire.** Not used: the sensor's INT1 (the firmware
polls it) and every other board pad.

Every wire's path is modelled in [`case/shore.py`](../case/shore.py); [BUILD.md](BUILD.md) says which way each one
leaves its joint.

## Measured parts

The case is drawn from these calipers readings (one of each part), not the datasheets. They live in
[`case/measured.py`](../case/measured.py); use that file for anything new.

| Part | Measured | Datasheet | The case allows |
|---|---|---|---|
| Battery, length (taped circuit end included) | 24.64 mm | 28.6 | 25.0 |
| Battery, width | 14.96 mm | 15.0 max | 15.4 |
| Battery, thickness | 3.79 mm (3.57 over the taped end) | 4.0 max | 4.0, room to swell |
| Battery leads | 0.98 mm each, leaving the taped end 6.70 mm from one side, black on the outside | | 1.0 |
| Sensor board | 18.87 x 7.45 mm, 4.65 with its socket (so a 1.6 mm board) | 19.05 x 7.62 | |
| Switch body | 6.88 x 2.77 x 1.39 mm | 6.7 x 2.7 x 1.4 | pocket 1.59 deep |
| Switch lever / pins / legs, out past the body | 1.63 / 1.17 / 0.81 mm | 1.5 / 0.8 / - | legs clipped flush |
| Screen board, across the round part | 20.60 mm | 20.53 (Waveshare's STEP) | 0.3 room each side |
| Screen board, round edge to USB-C face | 23.11 mm | 23.10 | |
| Screen front to the board's back | 4.25 mm | | |
| Screen front to the post ends | 7.52 mm (the posts are the tallest part) | | |
| USB-C socket shell, length | 7.43 mm | 7.35 typical | a stop behind it |

Not settled: the posts' distance from the board's top edge (calipers 6.98, Waveshare's file 6.25). The case's glue
pads take either.

## Power

| | |
|---|---|
| Worn, animating, on the battery | **71 minutes from full** (one pendant, a morning's wear, with a tilt recorder running; it drew about 90 mA). The estimate had been about 2 hours. |
| Charging, empty to full | **85-87 minutes** (53 at full current, then 32 topping off at 4.18 V) |
| Switched off | nothing |
| Nearly empty | At 3.30 V it shows "low / charge me", fades and sleeps until a charger goes in. The pack's own cut-off is about 2.4 V. Running flat is safe; charge it within days. |

On the battery the chip sleeps between frames: 17-40% of the time in ten of the thirteen modes, none in fluid, horizon
and pond (they need the whole frame). What that saves in mA hasn't been measured, and the backlight can't be dimmed. A
computer counts as a charger: plugged in for work, the charging screen comes up; any `anim` command sends it away.

### Heat

An estimate (good to about ±40%), from the closed pendant's outside area: it settles about 25 °C above the room per
watt inside, within 15-20 minutes.

| When | Heat inside | Outside vs. the room |
|---|---|---|
| Worn, on the battery | about 0.2 W estimated; 0.33 W at the 90 mA measured later | about +5 to +8 °C: barely warm |
| Charging after the R6 swap (100 mA, the board running too) | about 0.35-0.45 W | about +10 °C: battery about 33-35 °C in a 22 °C room |
| Charging on the stock R6 (300-500 mA) | about 0.75-1.25 W | about +20-30 °C: the battery past 45 °C while charging at 3-4.5 times its rate |

Most of the heat is made at the USB-C end; the battery sits about 20 mm away at the cord end. Charge it on a table
indoors, not in a pocket, a car or the sun. Check it for real before the lid is glued ([BUILD.md](BUILD.md), step 7).
