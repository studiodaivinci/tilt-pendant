# Adding a mode to the pendant

The pendant runs one animation ("mode") at a time. The final set (2026-12-10) is 13, in `anim`
order: fluid, horizon, snow, pendulum, sand, lava, pond, gem, relief, fireflies, rain, stars, pixels (`anim 0`-`anim 12`); the
double tap walks them as fluid, rain, fireflies, horizon, snow, sand, pond, pendulum, relief, lava, gem, stars, pixels.
Each mode's comments cite the maker's design notes by section ("batch 2, section 15"); those notes aren't
published. The 24 modes cut from the final set (22 on 2026-12-07, moire and enso on 2026-12-09) are in
`src/modes/cut/`, out of the build. Serial `anim <name>` reaches every mode; the double tap walks only the playlist (`PLAYLIST` in
`modes.h`). `level_mode.h` (a spirit-level bubble, the switching test) is out of the registry and stays as a small
example. This page is for whoever adds the next one.

Files:

| File | What it is |
|---|---|
| `src/mode.h` | The interface: `anim::Mode`, `anim::Input`, `anim::Setup`, and `anim::InputShaper` (sensor -> Input) |
| `src/modes.h` | The registry: `{name, factory}` per mode, and `PLAYLIST`, the double tap's cycle |
| `src/modes/*_mode.h` | One header per mode; `src/modes/cut/` holds the 24 cut on 2026-12-07 (out of the build). |
| `src/gfx.h` | Drawing helpers: `pack()`, round mask, palettes, fixed-point trig, the software dome |
| `src/switchfx.h` | The fade-in and mode dots after a switch (you don't call it; the firmware does) |
| `src/wearlog.h`, `src/tapcap.h` | The wear recorder and the tap capture (`WEAR_TEST.md`): tilt at 10 Hz into flash, 1 s bursts at 400 Hz around jolts. The LIS3DH runs at 400 Hz, +-4 g; its FIFO only while they're on |
| `src/motion.h` | GravityFilter (tilt boost), ShakeMeter, FaceDownGesture (the colour switch; the double tap is in `main.cpp`) |
| `host/host.cpp` | PC harness: runs any mode through a 24 s motion script and measures it |
| `host/clip.py`, `host/keyframes.py` | Review videos (24 fps MP4 + poster per mode and colourway, into `host/review/`) and a grid of key frames from them |

## The interface

```cpp
class MyMode : public anim::Mode {
 public:
  const char* name() const override { return "mine"; }      // same as its registry name
  void setup(const anim::Setup& s) override;                 // creation, and colour/orientation changes
  void step(const anim::Input& in) override;                 // simulate (overlaps the SPI send)
  void draw(uint16_t* fb) override;                          // write the whole 160x160 frame
  // optional: bool ok() const; int profile(char* out, int cap, uint32_t frames);
};
```

Each frame the firmware does: read the sensor -> `in = shaper.update(...)` -> `mode->step(in)` ->
`waitFrame()` (the last frame's DMA send ends) -> `mode->draw(fb)` -> the switch overlay -> `sendFrame()`.

`anim::Input`, filled once per frame by shared code (the harness uses the same code):

| Field | Meaning |
|---|---|
| `gx, gy` | "Which way is down", in g, screen axes (x right, y down). Smoothed (~0.25 s) and tilt-boosted, so a 5-10 degree body lean moves twice as far. Hanging straight it points at the USB-C end with length ~1. **Use this for down.** |
| `rawX, rawY` | The sensor's in-plane gravity, in g, unsmoothed and unboosted. For modes that filter it their own way. |
| `rawZ` | Gravity along the screen normal, in g: +1 lying face up, -1 face down, ~0 worn. |
| `shake` | Jolt energy, 0 to about 1 (max 2). ~0 when still or swaying gently, ~0.95 for the harness's brisk shake, decays over ~1 s. |
| `dt` | Seconds since the last frame (~0.042-0.045 on the pendant, 1/24 in the harness). Use it for time-based motion. |
| `t`, `frame` | Time and frame count since this mode started. |

`anim::Setup`: `colorway` (index; `gfx::palette(colorway)` gives 0-255 RGB), the pendant's `up` and `right` as
axis-aligned screen unit vectors (they change with `top` and `mirror`), `downX/downY` (gravity right now, so a new
mode can start settled), and `clock` (a microsecond clock for profiling, or nullptr).

`setup()` is called once after construction and **again** whenever the colour or orientation changes. On a
re-setup rebuild colour and orientation tables but keep the animation's state (see `started` in `level_mode.h`).

## Memory

- **Only the active mode exists.** The firmware makes it with `new (std::nothrow)` when it is chosen and deletes it
  when it is left (the old one is freed before the new one is made). If the memory isn't there, it prints an error
  and falls back to the fluid.
- Put big buffers in the class as members: one allocation, freed with the mode. If you need several large
  blocks (the fluid allocates its 67 KB Sim and 90 KB Renderer separately, which is easier for the heap to place),
  allocate them in the constructor with `new (std::nothrow)`, free them in the destructor, and return false from
  `ok()` if any is missing.
- Never plain `new` (exceptions are on: a failure aborts) and never `static`/global buffers in a mode (they would
  cost RAM all the time, in every mode). No allocation in `step()` or `draw()`.
- Budget: `info` prints the free heap and the largest free block. See the table below; leave ~20 KB free for the
  system and serial. The fluid is the biggest mode at ~157 KB.

Measured on a pendant (2026-12-09, `host/devtest.py 8`: `anim <name>`, then the `free heap` line and the fps lines while
lying still; lagoon). "Switch" is from the serial command to the mode's first frame (the double tap's is the same).

| mode | free heap | fps | step / draw ms | switch |
|---|---|---|---|---|
| fluid | 47-48 KB (the mode is ~157 KB: Sim + Renderer, two blocks) | 20.2-20.6 | 29 / 19-20 | 0.9-1.0 s |
| horizon | 156 KB | 23.3 | 2 / 40 | 0.4 s |
| snow | 156 KB | 24 | 4 / 14 | 0.7 s |
| pendulum | 121 KB | 24 | 3 / 16 | 0.5 s |
| sand | 95 KB | 24 | 1 / 11 | 0.2 s |
| lava | 194 KB | 24 | 2 / 16 | 0.2 s |
| pond | 133 KB | 21.1-21.4 | 3 / 43 | 0.4 s |
| gem | 148 KB | 24 | 7 / 9 | 0.1 s |
| relief | 102 KB | 24 | 2 / 16-17 | 1.2 s (was 5.3 s: the carving is now a table, `relief_carving.h`) |
| fireflies | 162 KB | 24 | 4 / 18-20 | 0.55 s (was 24 s: the grass mask, see below) |
| rain | 133 KB | 24 | 5 / 9 | 0.45 s |
| stars (2026-12-10) | 121 KB | 24 | 4 / 8-10 | 0.8 s |
| pixels (2026-12-10) | 80 KB (Sim 67 KB + mode, two blocks) | 24 | 27 / 1.5-4 | 0.8 s |

**Setup time is the PC harness's blind spot.** The C3 has no FPU: soft float runs `sinf`/`expf`/`atan2f` at
thousands of cycles each, so a constructor or `setup()` that is instant on the PC can freeze the pendant for
seconds at a switch (fireflies' grass mask was ~7 M float tests: 24 s). Time a new mode's switch on the pendant;
bake anything heavy on the PC into a `const` table in flash (as `host/bake_relief.cpp` does) or loop over spans
instead of testing every sample against everything.

## Timing

- The loop holds 24 fps: a 41.7 ms period. The previous frame's DMA send takes ~15 ms and runs during the sensor
  read + `step()`. `draw()` starts after it ends.
- Roughly, frame time = max(step, 15 ms) + draw + overlay. To hold 24 fps keep step <= ~15 ms and draw <= ~25 ms,
  or step + draw <= ~40 ms. The fluid itself runs at ~22 fps (step 26-29 ms, draw ~16 ms); that is accepted.
- For 0.5 s after a switch the fade costs a few ms more per frame.
- The serial line every 2 s shows `fps`, `sim` (sensor + input + step) and `draw` (draw + overlay) in ms, plus the
  mode's own `profile()` text if it has one.

## Fixed point

The ESP32-C3 (160 MHz RISC-V) has **no FPU**: every float operation is a software call, roughly 50-100x slower than
an integer one.

- Per frame, a few hundred float operations are fine (the level mode's spring is float).
- Per pixel or per particle (thousands per frame) use integers: Q4/Q8 pixel positions, Q14 for unit vectors and
  sines, Q16 for simulation state. Squared distances avoid square roots; tables indexed by squared distance avoid
  `exp`/`pow` (see `level_mode.h`).
- No division in inner loops; use a reciprocal or a table. 32x32->64-bit multiplies are fine, 64-bit divides are not.
- `setup()` runs once: float, `expf`, `sqrtf` and big table builds are fine there.
- Mark the hottest function `MODE_HOT` (puts it in IRAM; the code otherwise runs from a 16 KB flash cache). IRAM on
  the C3 comes out of the heap, so `modes.h` turns `MODE_HOT` off for the batch files (the batch's hot code was
  ~33 KB); one mode's draw loop fits the cache. If a picked mode measures slow on the pendant, include its header
  above that block to put it back in IRAM.

## Helpers (`src/gfx.h`)

- `gfx::pack(r, g, b, x, y)`: 8-bit RGB to the panel's RGB565, ordered-dithered (smooth gradients, no shimmer),
  clamped. `gfx::unpack(px, r, g, b)` goes back.
- `gfx::mask()`: per row `L[y]..R[y]`, the visible circle's pixels. Write 0 outside it.
- `gfx::palette(cw)`: `field` (dark background), `deep` (dark tint), `bright` (glow) as 0-255 RGB.
  `gfx::COLORWAYS` has the float originals and names.
- `gfx::isin(a)`, `gfx::icos(a)`: angle `a` is uint16 (65536 = a turn), result Q14. `gfx::isqrt(n)`.
- `gfx::Dome`: the virtual glass every mode sits under, the fluid's soft highlight at 10-11 o'clock and darker rim.
  `setup(upX, upY, rtX, rtY)` in your `setup()`; then `apply(r, g, b, x, y)` on a lit colour, or `shade(x, y)` and
  `hl(x, y)` separately. `background(cw, buf)` fills a 160x160 buffer with the fluid's empty field (setup only).
- `gfx::scaleFrame(fb, k)`: brightness 0..256, used by the fade.

## Drawing rules

- `draw()` must write all 25,600 pixels every frame: `fb` is not cleared, and it holds the last frame's fade and
  dots overlay. A precomputed background + `memcpy` + a small dirty box is a cheap pattern (`level_mode.h`).
- Sit under the dome: start from `Dome::background`, or run lit colours through `Dome::apply`.
- The look: calm and relaxing, never frenetic; but small leans must visibly move things. Use `in.gx/gy`.
- Colours come from the palette; there are three colorways (lagoon, ember, violet).

## Register a mode

1. Write `src/modes/<name>_mode.h` with the class (plain C++, no Arduino calls, so the harness can run it).
2. In `src/modes.h`, `#include "modes/<name>_mode.h"` and add `{"<name>", make<YourMode>},` to `REGISTRY`.
   The firmware saves the mode by name (NVS key `anim`), so the order is free; `fluid` stays first (the fallback).
3. `anim <name>` and `anim next` reach it at once. The double tap and its dots walk only `PLAYLIST` in
   `modes.h` (up to 16 shown as dots): add the name there to put it in the tap's cycle.

## Test it on the PC

```
clang -O2 -std=c++17 host/host.cpp -o <scratch>/host.exe
<scratch>/host.exe <outdir> 1 <name>          # colorway 0 lagoon, 1 ember, 2 violet; mode by name or index
python host/sheet.py <outdir> <out.png>        # contact sheet of the saved frames
<scratch>/host.exe <outdir> 1 <name> anim     # also every 2nd frame of the whole script into <outdir>/anim
python host/gif.py <outdir>/anim <out.gif> 2   # an animated preview at 2x, real speed (12 fps)
<scratch>/host.exe <outdir> 1 <name> anim 1   # every frame (24 fps), then a review video and poster:
python host/clip.py <outdir>/anim host/review/<name>_ember.mp4 24 2
```

Every mode's clips play the same 24 s motion script, so modes can be compared side by side
(`python host/keyframes.py <out.png> <mode> ...` lays six moments of each in a row).

It prints, with targets (ember; the fluid's numbers are the reference):

| Metric | Fluid | Level | Horizon | Snow | Kaleido | Pendulum | Target |
|---|---|---|---|---|---|---|---|
| flicker, settled / after swaying (mean px change per frame while still, 0-255) | 0.53 / 0.55 | 0.10 / 0.13 | 0.17 / 0.22 | 0.99 / 1.15 | 0.30 / 0.33 | 0.15 / 0.36 | <= ~0.6 (snow: <= ~1.0) |
| flicker, 2 s after a quick tilt / a shake | 0.93 / 1.51 | 0.06 / 0.11 | 0.70 / 1.09 | 1.47 / 2.39 | 0.69 / 1.19 | 0.22 / 0.19 | settling is fine |
| sway response (mean px diff, +8 vs -8 degree sway peaks) | 15.1 | 5.7 | 11.6 | 8.7 | 18.5 | 2.3 | clearly above ~2; a lean must show |
| shake input: peak in the shake / max swaying / max still | 0.94 / 0.00 / 0.00 | same | same | same | same | same | (shared code) |
| gesture switches: in the script / face down 2 s then up | 0 / 1 | same | same | same | same | same | 0 / 1 |
| host step / draw ms per frame | 0.35 / 0.14 | 0.00 / 0.02 | 0.01 / 0.15 | 0.01 / 0.09 | 0.08 / 0.02 | 0.00 / 0.04 | the C3 is ~100x slower |

Pendulum: the sway-response metric undersells it. The figure is a symmetric rosette, so the +8 and -8 peak frames
look alike; what the sway does is grow the figure from a ~15 px breathing rosette to ~120 px-wide precessing
ellipses (contact sheet frames 30-72 against 144-216). A metric of the trail's extent would show it. Known issue: a
hard shake draws sharp zigzag corners rather than curves. Smoothing the rest point (0.3-1 s) didn't remove them and
shrank the sway figure, so it was reverted; suspects are the speed cap `VHARD` and the soft limit `KLIM`.

Snow: falling snow is moving light, so its still flicker sits above the others by nature (lagoon 0.98 / 1.09, violet
0.98 / 1.17). The after-swaying window includes ~0.2 from the jewel flake. Of its sway response, ~4.0 is the snowfall
itself (two still frames the same 1.4 s apart); the lean adds the rest. In the sitting that measured snow, the fluid
was 0.25 / 0.07 ms and horizon 0.01 / 0.10 ms.

Kaleido: its still flicker is the slow churn itself (the cell's wall turns once in 4 minutes; the pile rides with it
and slips in small avalanches): over a 2-minute still hang it runs 0.23-0.58 per 4 s, with an avalanche lifting a
4 s block to ~0.9-1.2 now and then. Lagoon 0.25 / 0.27, 1.36 / 1.59, sway 16.3; violet 0.36 / 0.17, 1.64 / 2.23,
sway 14.0. Its shading runs in `step()` (host: physics ~0.03 ms, shading ~0.05 ms), so `draw()` is only the mirror,
highlight and dither. In the sitting that measured it, horizon was 0.01 / 0.10 ms and snow 0.02 / 0.09 ms.
`-DKALEIDO_SEGS=8` builds the 8-segment variant (sway ~14; kept 12 for the rounder rings).

The 2026-12-06 modes, ember, all measured in one sitting with the final code (the first five's numbers in that
sitting matched the table above):

| Mode | flicker settled / after swaying | 2 s after tilt / shake | sway response | host step / draw ms | memory KB (one block unless noted) |
|---|---|---|---|---|---|
| sand | 0.06 / 0.08 | 1.42 / 0.09 | 6.3 | 0.04 / 0.07 | 24 |
| lava | 0.29 / 0.23 | 0.24 / 0.21 | 7.4 | 0.00 / 0.08 | 17 |
| ink | 0.20 / 0.12 | 0.14 / 0.27 | 5.5 | 0.05 / 0.06 | 71 |
| pond | 0.05 / 0.14 | 1.59 / 1.58 | 7.9 | 0.01 / 0.17 | 70 |
| coral | 0.15 / 0.11 | 0.56 / 0.24 | 8.6 | 0.06 / 0.05 | 72 |
| gem | 0.17 / 0.28 | 0.09 / 0.44 | 20.2 | 0.03 / 0.04 | 63 |
| opal | 0.26 / 0.33 | 0.08 / 0.46 | 20.6 | 0.00 / 0.08 | 72 |
| relief | 0.08 / 0.09 | 0.01 / 0.08 | 8.0 | 0.00 / 0.11 | 86 (3 blocks, largest 51) |
| moire | 0.37 / 0.49 | 0.35 / 1.67 | 41.3 | 0.00 / 0.06 | 8 |
| film | 0.16 / 0.20 | 0.89 / 2.67 | 6.8 | 0.04 / 0.05 | 35 |
| fireflies | 0.60 / 0.88 | 0.82 / 0.93 | 6.2 | 0.01 / 0.09 | 47 |
| kelp | 0.58 / 0.81 | 2.48 / 2.61 | 14.9 | 0.13 / 0.10 | 35 |
| mobile | 0.23 / 0.83 | 0.67 / 1.51 | 9.7 | 0.02 / 0.07 | 38 |
| aurora | 0.44 / 0.65 | 0.89 / 0.76 | 11.5 | 0.01 / 0.15 | 23 |
| silk | 0.84 / 0.67 | 0.41 / 0.68 | 11.9 | 0.02 / 0.05 | 52 |
| rain | 0.28 / 0.45 | 0.39 / 0.37 | 6.2 | 0.03 / 0.03 | 78 |
| flame | 0.20 / 0.21 | 0.19 / 0.29 | 7.9 | 0.00 / 0.07 | 43 |
| galaxy | 0.31 / 0.36 | 0.18 / 0.66 | 4.9 | 0.01 / 0.10 | 75 |
| zen | 0.03 / 0.06 | 0.38 / 0.07 | 5.4 | 0.00 / 0.08 | 70 |
| diorama | 0.39 / 0.48 | 0.29 / 0.85 | 6.3 | 0.00 / 0.14 | 41 |

Notes: sand's 1.42 after the tilt is its avalanche still running; pond's and kelp's after-tilt/shake numbers are
ripples and blades still settling (gone by ~3 s); film's 2.67 is its re-dip after a shake (~8 s to re-form); mobile's
0.83 after swaying is the slow turn the design asks for. Galaxy's sway number undersells a large change of shape on a
dark ground, as the pendulum's does. Each new mode needs (233 minus its memory) KB free; relief, the biggest, leaves
~147 KB. None is measured on the pendant yet.

The evening's ten (batch 3), ember, measured with the final code (ferro re-measured after a bounds
fix):

| Mode | flicker settled / after swaying | 2 s after tilt / shake | sway response | host step / draw ms | memory KB (one block) |
|---|---|---|---|---|---|
| jellyfish | 0.22 / 0.27 | 0.95 / 0.87 | 5.1 | 0.02 / 0.05 | 38 |
| scarf | 0.46 / 0.63 | 1.52 / 1.70 | 21.3 | 0.03 / 0.17 | 21 |
| bubbles | 0.91 / 1.02 | 1.11 / 1.96 | 8.0 | 0.01 / 0.06 | 52 |
| ferro | 0.11 / 0.14 | 0.07 / 0.91 | 4.0 | 0.00 / 0.11 | 17 |
| enso | 0.22 / 0.06 | 0.00 / 0.09 | 5.4 | 0.02 / 0.12 | 81 |
| sapphire | 0.38 / 0.44 | 0.03 / 0.60 | 21.6 | 0.00 / 0.11 | 64 |
| prism | 0.17 / 0.21 | 0.00 / 0.18 | 7.9 | 0.00 / 0.10 | 39 |
| filings | 0.13 / 0.18 | 0.52 / 0.62 | 6.2 | 0.02 / 0.07 | 70 |
| armillary | 0.11 / 0.78 | 1.17 / 1.30 | 6.9 | 0.00 / 0.07 | 31 |
| watch | 0.63 / 0.63 | 0.57 / 3.10 | 16.4 | 0.00 / 0.12 | 66 |

Notes: bubbles and watch move all the time by design (streams; the beating balance and stepping train), so their
still flicker sits near 1.0 and 0.6 (bubbles in violet 1.13 / 1.27). Scarf's after-tilt numbers are the cloth still
settling (gone by ~4 s); armillary's 0.78 after swaying is its rings rocking ~8 s, as the design asks; watch's 3.1
after the shake is the rotor's spin winding down (stops by ~3 s). Ferro's 4.0 is under the sway target: its crown is
at its low ebb during the harness sway. Filings computes ~3000 `__builtin_clz` a frame, which is software on the C3's
RV32IMC: time it on the pendant. Enso's full 40 s cycle (rest, fade, next circle) runs past the 24 s script.

Saved frames include `f0030` (the switch dots), `f0182` (the +8 degree sway peak) and `f0216` (the -8 peak).
Host times vary ~40% from run to run. Compare modes in one sitting: the fluid's draw (~16 ms on the pendant) is
the yardstick. The host scripts write previews of the modes into `host/previews/` (not kept in the repo).

The two of 2026-12-10 (ember for stars, violet for pixels):

| Mode | flicker settled / after swaying | 2 s after tilt / shake | sway response | host step / draw ms |
|---|---|---|---|---|
| stars | 2.71 / 2.71 | 2.78 / 3.49 | 8.2 | 0.00 / 0.06 |
| pixels | 1.35 / 1.81 | 9.10 / 20.25 | 25.2 | 0.18 / 0.01 |

Notes: stars flies all the time by design, so its still number isn't a calm target. Pixels' number counts hard-edged squares
stepping a pixel, so it reads high for little motion. In a separate particle test with the harness's hand tremor, a still
particle drifted 0.14 px a frame (the fluid's own step: 1.9); that test used 740 particles and fixed FLIP 0.75, before the
final 620 and the changing FLIP.

## Test it on the pendant

```
cd firmware/pendant && pio run -t upload
python host/serial_cmd.py 8 "anim <name>" info
```

Check the `anim <name>  free heap N` line, the fps/sim/draw lines, then `anim fluid` to leave it on the fluid.
`anim` alone lists the modes. Without a computer (since 2026-12-07):

- **Double tap the case: next mode** in `PLAYLIST` (fade-in, one dot per playlist entry). The LIS3DH's own
  double-click detector does it, at 400 Hz on high-passed data (click path only; the output data stay raw): each tap past the
  threshold (1200 mg, serial `tap <mg>`, `tap off`, `tap on`; NVS key `tap`) and over within 15 ms, the second 125-525 ms after
  the first, any axis. **LIR_Click must stay off**: latched, a read of `CLICK_SRC` between the taps makes the sensor forget the
  first, and the loop reads it once a frame. Ignored for 1 s after any switch, while the shake level is over 0.8, and during
  `cal auto`. Tuned 2026-12-10 on the maker's taps (`host/tap_tune.py`). `lis pulse 8 300 2 2` after `lis 3a 04` tests it with no hand.
  - A check that the pendant stays put after the second tap was written and dropped the same day (too restrictive). Knocks while
    walking can still pass as a double tap now and then: 1 in ~70 min of wear.
- **Face down and still for 1.5 s, then pick it up: next colour** (lagoon, ember, violet; saved in `cfg`; the mode
  keeps running and fades in with three dots). The gesture arms at a face-down dot below -0.80 with |a| within
  0.88-1.12 g for 1.5 s, fires when the dot rises above -0.20, gives up if left face down over 30 s, and is off
  during `cal auto`.

## Power and the charging screen (2026-12-10)

- **`src/power.h`** reads everything from the battery's voltage (there is no USB-power pin): `Sense` (charger in or not, from the
  110-150 mV jump), `Gauge` (% and minutes, from a place on the charge curve in `src/charge_curve.h`), `low()` (3.30 V under load).
  Plain C++.
- **`src/modes/charge_mode.h`** is the screen. Not in the registry: `showCharge()` in `main.cpp` puts it
  in the animation's place 0.4 s after the charger goes in, unplugging puts the animation back, a double tap sends it away until
  the next plug-in. Serial `charge 45 50` (then `full`, `low`, `switch`, `off`) shows it with made-up numbers for 30 s.
  `python host/charge_test.py <scratch> [colorway]` draws every state on the PC. Lettering: `host/bake_type.py`.
- **A computer counts as a charger**, so the charging screen comes up whenever a pendant is plugged in for work; any `anim` command
  sends it away.
- **`src/charge_curve.h`** is baked by `host/bake_charge.py` from one discharge and one charge. `bat` prints what the sense makes of it;
  `bat hold <mv>` stores what that pendant's pin reads while its charger holds 4.2 V (they differ by ~1 %).
- **On the battery the chip light-sleeps between frames** (`restUntil()`): the panel shows its last frame by itself. Never with a charger or
  computer in, because the chip's USB stops; 1.5 s after a cable goes in it takes itself off USB and back on (`usbFrame()`), so the
  computer finds it again. If one still doesn't show up, switch it off and on: it stays awake for its first seconds.
  The sleep sits between `step()` and `draw()`, so the step runs alongside the last picture's send and both are out of the way.
  Asleep on one pendant (2026-12-10, `host/sleep_test.py`; same fps as awake): rain 40 %, gem 39, stars 38, sand and pixels 34, snow 29, pendulum and
  relief 23, lava 21, fireflies 17; **fluid, horizon and pond 0** (they need more than the whole frame). What that saves in mA isn't measured
  yet (`power test` with a USB meter); the backlight can't be dimmed or switched.
- **The wear recorder no longer runs the tap capture** (the 400 Hz reading cost ~3 ms a frame: the fluid fell from 21 to 19.8 fps).
  `tap capture` on top of it still keeps the bursts.
- **Empty:** at 3.30 V it shows "low / charge me", fades, and deep-sleeps, looking every 5 s for the charger. The backlight stays on
  until the pendant's own switch is off.
