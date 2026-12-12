# The mistakes

Every one of these happened on the build, in this order. Each says what went wrong, what fixed it, and what to do
instead. The maker had never soldered before this project, and asked Claude (Anthropic's AI) at every step, often with
a photo: these are the places where the plan, the parts or the hands didn't agree.

## The timeline

| Date (2026) | What happened |
|---|---|
| Nov 7 | The idea is parked: it needs about seven soldered wires, and the maker had never soldered. |
| Nov 8 | Decided to learn. Parts list drawn up ([PARTS.md](PARTS.md)). |
| Nov 10 | Parts and tools ordered. |
| **Nov 11** | **First try.** The tools arrive; the first wire goes onto a practice pad ([PRACTICE.md](PRACTICE.md), lesson 1). |
| Nov 13 | Parts measured with calipers; the case is drawn around the measurements. First try at tiny parts under the microscope. |
| Nov 20 | The screen boards arrive. The case is ordered (black nylon, printed in China). |
| Nov 22 | The spare sensor's socket: melted on the first try, off cleanly on the second (mistake 1). |
| Nov 23 | Meter checks on every part; the four sensors get their wires. |
| Nov 24 | The first try at R6 scorches the charger chip next to it (mistake 2). |
| Dec 1 | The case arrives. R6 goes to a local repair shop. |
| **Dec 5** | Boards back. The first pendant is wired, the lid is fixed with wire cutters (mistake 3), the first firmware runs, and the sea is sideways (mistake 4). **First light: pendant 1 lights up on its own battery.** |
| Dec 6-10 | Glue on the seam (mistake 5), leads too long (6), thirteen animations, the double tap (8), a wear day (9). |

**First try to first light: 24 days** (Nov 11 to Dec 5).

## 1. Hot air melted the sensor's socket

*"You'll melt something. Wire cutters fix it."*

The motion sensor (SparkFun Micro LIS3DH) comes with a small plastic Qwiic socket on one end. The case has no room for
it, so it has to come off. The first try, on the spare sensor, used the hot-air gun at 625 °F on low airflow. The
socket's plastic melted into a black lump long before the solder under it melted, and the board slid out from under its
Kapton tape (nothing sticks to a silicone mat).

![The spare sensor after hot air: the socket melted into a black lump](photos/socket_melted.jpg)

**The fix, same day: flush cutters first, then the iron.** Hold the sensor by its round-hole end in a helping-hands
clip. Nibble the plastic body away with the flush cutters, in small bites from the board's end; cut, never pull or
twist (anything still soldered tears its pad). That leaves four thin legs and two side tabs, each held by one joint, so
the iron melts one at a time: flux, a fresh drop of solder on the tip, 2-3 s, lift the piece straight up once it's
shiny (the tabs carry the most copper: 700 °F). Then wick the pads flat. All six pads survived.

![The same sensor with the socket gone and all six pads intact](photos/socket_off.jpg)

The four leg pads are still live (they're the same ground, 3.3 V, SDA and SCL as the test pads the wires go on), so
check with the meter that no leftover solder bridges two of them. Details: [PRACTICE.md](PRACTICE.md), exercise 11.

## 2. A part the size of a grain of sand

*"You'll meet a part the size of a grain of sand. Let a repair shop have that one."*

The screen board's charger is set by one resistor, R6. As shipped it's 1 kΩ, which asks for about 1 A (the chip's own
limits hold it nearer 300-500 mA). The battery is rated for 110 mA. So R6 has to become a 10 kΩ ([HARDWARE.md, "Issue 2"](HARDWARE.md#issue-2-the-charger-is-set-too-fast-for-a-small-battery)).
R6 is an 0201: 0.6 x 0.3 mm, half the size of the smallest resistor in the practice kit.

![The smallest resistor in the practice kit (an 0402, 1 mm long) as a speck at the left of the practice board](photos/grain_of_sand.jpg)

*The speck at the left edge is an 0402 from the practice kit, 1 mm long. R6 is half that.*

![R6 under the microscope: the charger chip, its legs A and B, and the two tiny parts below them](photos/r6_marked.jpg)

*R6 is the one under leg B (the leg nearer the board's edge). The meter found it: see [HARDWARE.md](HARDWARE.md#finding-r6).*

The maker practised on the practice board first. On the real board the iron couldn't reach R6 without crowding the
charger chip beside it, and the chip's top melted at that end.

![The charger chip under the microscope, its top melted and rough at one end](photos/charger_chip_scorched.jpg)

Hot air was considered and dropped: the screen sits 0.8 mm of board away, right behind that spot, and the air would
also loosen the neighbours and the USB-C's plastic. **The fix: a local repair shop that does micro-soldering swapped
R6 on all three boards.** The meter read 10.2-10.4 kΩ on each afterwards, which sets about 97 mA.

What to do instead: call a phone or board repair shop that says it does micro-soldering, before you try. Take all the
boards, a strip of 10 kΩ resistors (0402 or 0201) and a photo of where R6 is; tell them the screen is on the other
side. The first shop the maker called said no and sent them to another.

**What it cost later:** one of the three boards never charged after all this. On USB its battery pin stuck at about
3.7 V (most likely a side path through two diodes, not a charge), and with the switch off its charger put out
nothing, while the other two held 4.2 V. Which board had the scorched chip was never written down, so the cause isn't
proven: the scorch, or R6's joint opening later. That board runs everything on USB and became the bench unit for
trying firmware. Two pendants were finished.

## 3. The lid wouldn't close

*"The case comes in the mail. The lid won't close. Wire cutters. Again."*

The case was printed in black nylon (MJF) by a print service, in two fits, three of each. Every part fit on its own.
With the wired board inside, the lid closed only under pressure and sprang up about 0.5 mm at the USB-C end.

The first guess (the lid's inside pressing on the screen's ribbon cable) was wrong. A photo showed the real contact:
the lid's **rim** at the very end comes down on the board's tip, the ribbon and the USB-C socket's small metal legs on
the front of the board, which the model left out.

![The closed case's USB-C end: the seam opens toward the end, where the lid's rim sits on the board's tip](photos/lid_rim_on_board_tip.jpg)

The planned fix was a reprint, or filing a 9.7 mm notch in the lid's rim over the port opening. **The maker clipped
the lids' rims at that end with flush cutters instead.** They now sit closed, with a little pressure left on some.

The files in [`case/print/`](../case/print/) are the case **as printed**, with this fault. Before you print, either
cut the same notch after printing, or change the lid in [`case/shore.py`](../case/shore.py) (raise the lid's rim over
the port window, `PORT_W` 9.7 mm wide, and give the ribbon more room). That change was never made or printed, so it's
untested. Check the lid closes on its own before any glue goes on: a constant push loads the glue and the screen's
edge.

## 4. The sea was sideways (and then a storm)

*"The sea might be sideways. Or a storm. Ask again."*

The first firmware on the first pendant: the liquid stood on its side, its surface running up and down the screen.

![The first pendant held upright in the dark, its blue liquid standing on its side](photos/first_sea_sideways.jpg)

The motion sensor sits turned 90° to the screen inside the case, so "down" for the sensor wasn't "down" for the
picture. **The fix is calibration, once per pendant**: hold it upright and still, then lay it face up and still, and
the firmware stores both poses (`host/cal_pose.py`, or serial `cal auto`; see
[firmware/README.md](../firmware/README.md#calibrate-it)). Each pendant needs its own, because no two sensors sit
exactly alike.

Then the sea was a storm: "sloshing a lot, top really frenetic." The liquid was calmed the same day: more damping, a
smoothed reading of which way is down, and a surface blended over frames. Then a person barely leans side to side
while wearing a pendant, so small leans were doubled (`src/motion.h`, the tilt boost) and the surface still kept calm.

## 5. Glue on the seam

The lid is glued on with E6000. On the first pendant the glue went on the lid's tongue; the back shell's top edge
scraped it up into the seam, and it dried as whitish streaks that showed on the matte black even after picking at it.

![The lid seam with whitish glue streaks](photos/glue_seam.jpg)

**The fix:** black Sharpie, dabbed in dots and tapped with a fingertip while still wet ([BUILD_TIPS.md](BUILD_TIPS.md)).
Not invisible, but much better. **Instead:** small dots of glue on the back shell's inner wall, within its top 1 mm,
never on the rim faces; masking tape along both sides of the seam, peeled while the glue is wet; black E6000, so
anything that escapes is black on black. E6000 is thick and stringy and skins over fast: put a small puddle on foil
and place it with a pin.

## 6. Battery leads cut too long

The first pendant's battery leads were cut to the wiring rule (path plus 8 mm), and were far too long to fit. The rule
counted the stripped ends twice. The cuts are now **red 9 mm and black 36 mm** from the battery's tape, bare tip
included ([HARDWARE.md, "Wiring"](HARDWARE.md#wiring)). Lay a wire along its route before you cut it.

## 7. Smaller ones

- **Practice, Nov 13:** feeding solder wire straight onto 0402-sized pads puts on about ten times too much. Flux, set
  the part in it, and touch each end with a clean tip; the old solder on the pads is nearly enough.
- **A mirrored drawing.** The first drawing of the sensor's back had its pads numbered from the wrong end. The meter
  check on the spare sensor caught it before any wire went on ([BUILD.md, check 4](BUILD.md#meter-checks)). Trust the
  meter on the parts in your hand over any drawing, this one included.
- **The switch's lever sits inside its slot,** as designed, so it takes a toothpick, not a fingernail.
- **The battery estimate was optimistic.** About 2 hours was estimated; worn for a morning, the pendant ran **71
  minutes** from full (with a recorder running). See [HARDWARE.md, "Power"](HARDWARE.md#power).
- **A low battery looks like a bug.** A pendant that shut off after a double tap was simply at 3.5 V; the battery's
  protection latched it off until it was plugged in. Charge before testing unplugged.

## 8. The double tap that never fired

The double tap uses the motion sensor's own tap detector. At first it almost never worked. A tap study (a pendant worn
on its cord, 187 jolts recorded) showed the detector saw **none** of them: the sensor was set to latch its tap
flag, and the firmware read that flag every frame, which made the sensor forget the first tap of every pair. Unlatched
and retuned from the recorded taps (1200 mg, 15 ms, the second tap 125-525 ms after the first), 29 of 30 machine-made
double taps switch the mode. Walking can still fake one now and then: about once in 70 minutes of wear. Details:
[firmware/pendant/MODES.md](../firmware/pendant/MODES.md#test-it-on-the-pendant).

## 9. Fine on the PC, frozen on the pendant

Every animation is first tested in a PC simulator (`firmware/pendant/host/host.cpp`). Two passed there and froze the
pendant when chosen: **fireflies took 24 seconds** to start and relief 5.3. The ESP32-C3 has no floating-point unit,
so set-up code that's instant on a PC (millions of float tests) crawls on the pendant. Fireflies now builds its grass
row by row (0.55 s), and relief's carving is baked on the PC into a table in flash (1.2 s). Time every new mode's switch
on the real pendant.
