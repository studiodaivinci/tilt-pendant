# tilt-pendant

A necklace pendant with a round screen the size of a dime that knows which way is down. Lean, and the liquid inside
leans with you. Tap it twice for the next of thirteen animations. Plug it in and it shows itself filling with light.

There's no liquid in it, and it isn't for sale: it was made as a gift in November and December 2026 by someone who
had never soldered before, asking Claude (Anthropic's AI) at every step. These are the plans: the parts with their
prices, the case to print, the firmware, how to learn the soldering, the build, and every mistake on the way, so your
build starts where ours ended.

**First try to first light: 24 days.** It works, and two pendants were finished out of three. What's still unproven
is marked where it comes up.

## What it does

- **A sea on a screen.** A FLIP fluid simulation, in fixed-point maths on a small chip with no floating-point unit,
  follows gravity 24 times a second. Small leans are doubled, because a person wearing a pendant barely leans.
- **Thirteen animations:** fluid, rain on a night window, fireflies, a level sea at dusk, a snow globe, sand, paper
  lanterns on a pond, a pendulum of light, a carved relief, a lava lamp, a gem, star flight, and the fluid as loose pixels.
  Each one answers the lean. 24 more were tried and cut; their code is included.
- **Double tap the case** for the next animation. **Lay it face down, then pick it up** for the next colour (lagoon,
  ember, violet).
- **A charging screen**: a vessel filling with the pendant's own light, level whichever way it leans, with how full it
  is and how long to go.

## What it costs

| | |
|---|---|
| The parts inside one pendant | **$35.85** (screen board $19.99, sensor $5.95, battery $7.60, switch, resistor, two printed shells about $2.12), plus a cord and clasp and shipping |
| One pendant bought on its own | about **$74**, with whole packs of switches and resistors and two orders' shipping |
| Tools, from zero | about **$350** for everything a first-timer bought: iron and hot-air station, microscope, meter, tweezers, helping hands, supplies |

Prices are November 2026, US dollars. Itemised in [docs/PARTS.md](docs/PARTS.md).

## What you need

| Part | |
|---|---|
| Waveshare ESP32-C3-LCD-0.71 | The screen board: 18 mm round LCD, 160 x 160, ESP32-C3, USB-C, a LiPo charger |
| SparkFun Micro LIS3DH (SEN-29529) | The motion sensor, wired straight to its test pads |
| SparkFun 110 mAh LiPo (PRT-13853) | The battery, with its own protection circuit |
| A mini slide switch (MSK-12C02) and a 10 kΩ 0402 resistor | The board's two problems need them ([docs/HARDWARE.md](docs/HARDWARE.md)) |
| The printed case | [`case/print/`](case/print/), printed in black nylon by a print service |
| A soldering iron, a microscope, a multimeter | And the rest of [the tool list](docs/PARTS.md#tools-if-youre-starting-from-zero) |

Software: Python 3 and PlatformIO (`pip install -r requirements.txt`). Built and tested on Windows 11; the firmware
builds anywhere PlatformIO runs.

## Where to start

1. **Read [docs/MISTAKES.md](docs/MISTAKES.md).** Every mistake, in order, with its fix. Most of them you can skip.
2. **Order the parts** ([docs/PARTS.md](docs/PARTS.md)) and **print the case** ([case/README.md](case/README.md)).
   Add a spare sensor.
3. **Learn to solder** while they ship: [docs/PRACTICE.md](docs/PRACTICE.md), three lessons on a practice board, each
   exercise a joint the pendant needs.
4. **Decide about R6** before the boards arrive: one resistor on the board, 0.6 mm long, has to change. A local phone
   or board repair shop can do it ([docs/HARDWARE.md](docs/HARDWARE.md#issue-2-the-charger-is-set-too-fast-for-a-small-battery)).
5. **Build it**: [docs/BUILD.md](docs/BUILD.md), with the meter checks first.
6. **Install the firmware and calibrate it**: [firmware/README.md](firmware/README.md).

## From the video

If you came here from our video, this is where each line of it lives:

| In the video | In the repo |
|---|---|
| "There's no liquid in this." | The fluid simulation: [`firmware/pendant/src/fluid.h`](firmware/pendant/src/fluid.h) and its drawing, [`render.h`](firmware/pendant/src/render.h) |
| "It's a screen the size of a dime. And it knows which way is down." | An 18 mm round LCD (a US dime is 17.9 mm) and a LIS3DH motion sensor: [docs/HARDWARE.md](docs/HARDWARE.md) |
| "Tap it twice, and it changes." | [`firmware/pendant/MODES.md`, "Test it on the pendant"](firmware/pendant/MODES.md#test-it-on-the-pendant), and the double tap that never fired: [docs/MISTAKES.md](docs/MISTAKES.md#8-the-double-tap-that-never-fired) |
| "Fireflies. A ruby. Sand. The stars." | The modes [`fireflies`](firmware/pendant/src/modes/fireflies_mode.h), [`gem`](firmware/pendant/src/modes/gem_mode.h) (in the ember colours), [`sand`](firmware/pendant/src/modes/sand_mode.h), [`stars`](firmware/pendant/src/modes/stars_mode.h); all thirteen in [firmware/README.md](firmware/README.md#the-modes) |
| "It's not for sale. You'd have to make it." | [Where to start](#where-to-start) |
| "So you take a photo, and ask Claude your silliest question." | The photo checks in [docs/HARDWARE.md, "The pads"](docs/HARDWARE.md#the-pads), and the glossary for a first-timer in [docs/PRACTICE.md, "What's what"](docs/PRACTICE.md#lesson-1-in-detail-added-2026-11-11) |
| "It draws the next step. You try it." | The steps, joint by joint: [docs/BUILD.md](docs/BUILD.md); every wire's path is drawn in the case model, [`case/shore.py`](case/shore.py) |
| "It gets small down there." | [docs/PRACTICE.md, lesson 2](docs/PRACTICE.md#lesson-2-tiny-parts-microscope-from-0603-down) |
| "You'll melt something. Wire cutters fix it." | [docs/MISTAKES.md, 1](docs/MISTAKES.md#1-hot-air-melted-the-sensors-socket) |
| "You'll meet a part the size of a grain of sand. Let a repair shop have that one." | [docs/MISTAKES.md, 2](docs/MISTAKES.md#2-a-part-the-size-of-a-grain-of-sand) |
| "The case comes in the mail. The lid won't close. Wire cutters. Again." | [docs/MISTAKES.md, 3](docs/MISTAKES.md#3-the-lid-wouldnt-close) and [case/README.md](case/README.md) |
| "The sea might be sideways. Or a storm. Ask again." | [docs/MISTAKES.md, 4](docs/MISTAKES.md#4-the-sea-was-sideways-and-then-a-storm) |
| "First try to first light: twenty-four days." | [The timeline](docs/MISTAKES.md#the-timeline): Nov 11 to Dec 5, 2026 |
| "Plans are free. So are the mistakes." | All of it, under the MIT licence. The mistakes: [docs/MISTAKES.md](docs/MISTAKES.md) |
| "About $40 in parts, plus tools." | [docs/PARTS.md](docs/PARTS.md): $35.85 inside one pendant, plus a cord and shipping |

## What's here

| Path | What it is |
|---|---|
| [docs/MISTAKES.md](docs/MISTAKES.md) | The timeline and every mistake, with its fix |
| [docs/PARTS.md](docs/PARTS.md) | Parts, prices, sources, tools |
| [docs/HARDWARE.md](docs/HARDWARE.md) | The board's two problems (an always-on backlight, a charger set too fast), the pads, the wiring, measured parts, power and heat |
| [docs/PRACTICE.md](docs/PRACTICE.md) | Soldering practice for a first-timer, three lessons |
| [docs/BUILD.md](docs/BUILD.md) | The meter checks and the build, step by step |
| [docs/BUILD_TIPS.md](docs/BUILD_TIPS.md) | Small tricks (glue streaks on black nylon) |
| `docs/photos/` | Build photos |
| [case/](case/) | The case as code (build123d), its audit, and the files as printed |
| [firmware/](firmware/) | The pendant's firmware (PlatformIO), the PC harness, and tools |

## Credits

The idea of a fluid pendant comes from mitxela's FLIP fluid simulation pendant, an LED version. The fluid follows Matthias Müller's Ten Minute Physics FLIP demo (MIT; notice in [THIRD_PARTY.md](THIRD_PARTY.md)). The screen's start-up table comes from Waveshare's demo and TFT_eSPI. Waveshare and SparkFun publish the schematics and design files this build was checked against. The charging screen's
lettering is Josefin Sans (SIL Open Font License, `firmware/pendant/host/fonts/`).

## License

MIT, see [LICENSE](LICENSE): the code, the case, the docs and the photos. Waveshare, SparkFun, LIS3DH and the other
product names are their owners'; this project isn't affiliated with any of them.
