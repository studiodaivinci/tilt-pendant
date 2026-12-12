# The wear test

Why: the animations should move with the way a pendant on a necklace actually tilts as its wearer moves, and the
double tap should catch the wearer's real taps and nothing else. This records both. Everything runs on the pendant's own firmware; nothing extra to install on it.

What gets recorded (`src/wearlog.h`, `src/tapcap.h`):

- **Tilt**, 10 times a second: the mean sensor reading of each 100 ms (sensor axes), the shake level, and every
  10 s the battery and the mode. Into the flash area the firmware doesn't otherwise use (1.4 MB): about 5 hours.
  It survives the switch and a battery cut-off, and carries on after every power-on until `rec off`.
- **Every jolt** past 0.3 g, as a 1 s burst at 400 Hz (0.32 s before, 0.72 s after: both taps of a double), with
  what the sensor's own double-tap detector made of it. In the wear log too, at most one per 4 s, while 300 KB is
  left for the tilt.
- Mode and colour switches, every click the tap detector sees (single ones too), each power-on and its reason
  (a brownout shows as BROWNOUT).

Costs while recording: next to nothing since 2026-12-10. The 1 s bursts around jolts are now kept only while `tap
capture` is on as well (double tap is settled); reading the sensor's FIFO for them costs ~3 ms a frame.

## Part 1: before (on USB)

1. Charge it full.
2. Pull anything already in the log:
   `python host/wear_pull.py charge`
3. Calibrate it: `python host/cal_pose.py`, then hold it upright (cord end up, screen facing you) ~8 s
   and lay it face up ~8 s. It only accepts a pose near the right one. Not `cal auto`: that takes a pendant resting on its
   side on the desk as upright, and needs a steadier hand. `info` should show `cal up` near `-0.98 0 0`.
4. Wipe and start: `serial_cmd.py 5 "rec erase" "rec on"`. (`rec erase` is needed once on each pendant before the
   first `rec on`: the area may hold an old MicroPython filesystem.)

## Part 2: the tap study (unplugged, on the cord, ~10 minutes)

`python host/tap_study.py --worn` in a real console window (add `--erase` if the log holds old data you've
pulled). It sets the pendant up on USB, asks for it to be unplugged and worn, then walks through seven steps, Enter to start
and end each: natural, gentle and firm double taps, double taps in the hand, single taps, things that must not count, and
moving about. The pendant records the jolts itself; plugged back in, they're pulled and labelled by step. A double tap doesn't
switch modes meanwhile. `--relabel wear/<date>_taps_steps.json` pulls and labels again. Without `--worn` it runs on the cable,
which weighs the pendant down: not for tuning. Then `python host/tap_tune.py wear/<date>_taps_bursts.csv wear/<date>_taps.bin` (settings search, checked on unseen bursts).
Output: `wear/<date>_taps_bursts.csv`.

## Part 3: wear it (unplugged, as long as the battery lasts)

Wear it as usual, doing ordinary things: sitting, walking, leaning over a table, reaching, stairs, driving. Double
tap it whenever you want another animation; that's data too. If the pendant switches when you didn't mean it to,
or you have to tap more than twice, a rough note of when helps. Charging part way through is fine (it records on).

## Part 4: after (on USB)

```
python host/wear_pull.py day1      # -> wear/<date>_day1.csv, _bursts.csv, .bin
python host/wear_report.py wear/<date>_day1.csv        # tilt while worn (system Python: numpy + matplotlib)
python host/tap_report.py wear/<date>_taps_bursts.csv wear/<date>_day1_bursts.csv
python host/serial_cmd.py 3 "rec off"
```

- `wear_report.py`: the resting side and face angles while worn, how far and how often they stray from them
  (percentiles, past 3/5/10/20 degrees, ranges within 1 s and 10 s), still versus moving, the main sway frequencies,
  clicks and false double taps, the battery per power-on, and a plot (`.png`).
- `tap_report.py`: each label's jolts (size, how long a tap stays up, the gap between two taps), then the best
  settings for the sensor's click engine (emulated) and for a software detector on the 400 Hz stream.

Then: tune the modes' input to the measured tilt (side tilt from clothing friction while it rests on the chest;
face tilt as it swings off it), and set the double tap from the tap report.

## Commands (serial)

`rec` status · `rec on` · `rec off` · `rec erase` · `rec dump` (what wear_pull.py reads) · `tap capture` (bursts live
over serial; no mode switch while on) · `tap trig <mg>` (the burst trigger, default 300) · `fifo` (a check of the
FIFO read) · `info` (shows the last restart's reason).

The FIFO keeps 10-bit samples (8 mg steps at +-4 g); the tilt samples are means of ~40 of them, so finer.
