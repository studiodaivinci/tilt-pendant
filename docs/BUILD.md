# Build it

The order the pendants were built in, with what was learned along the way folded in. Do the soldering practice in
[PRACTICE.md](PRACTICE.md) first: every exercise there is a joint in here. Pads, wire colours and lengths are in
[HARDWARE.md](HARDWARE.md#wiring). Iron at 610 °F (about 320 °C) on the smallest chisel tip, flux on every joint.

## Before anything is soldered

1. **Print the case** ([case/README.md](../case/README.md)). While it ships, everything up to step 5 can be done.
2. **Light each board up on USB.** It arrives with a demo on it. Nothing else is connected.
3. **Find R6 and read it** ([HARDWARE.md, "Finding R6"](HARDWARE.md#finding-r6)). About 1 kΩ: it gets swapped for
   10 kΩ, by you or by a repair shop, before a battery goes anywhere near the board. This is the board's first job,
   while it lies flat with nothing hanging off it.
4. **Meter checks 1-5** below, on every board, sensor and battery. Parts can differ, and drawings can be wrong (one
   here was mirrored).

## Meter checks

No USB cable and no battery on anything for checks 1-4: a probe that slips can't harm anything. Touch the probes
together first to hear the beep. A steady beep counts; a short chirp that stops is a capacitor charging and doesn't.
Pads are counted from the USB-C end ([HARDWARE.md, "The pads"](HARDWARE.md#the-pads)). Legs A and B are the charger
chip's two legs facing the USB-C; C and D are the two end legs on its far side.

1. **5V or 3V3** (each board). Red probe on leg A. Pad 3 on the 5V side beeps; pad 2 is silent. So the red wire's pad
   is 3V3, and its neighbour is 5V, which would kill the sensor. Stop if it's the other way round.
2. **Ground** (each board). Black probe on pad 2 of the VBAT side. Pad 1 on the 5V side and pad 1 on the VBAT side
   both beep: all three are ground.
3. **VBAT** (each board). Black probe on pad 3 of the VBAT side. Pad 2 beside it is silent; leg C or leg D beeps (the
   charger's battery output). If neither beeps, stop.
4. **The sensor's pads** (each sensor). Back side up, round hole on the left. Black probe on the ring of the hole marked
   GND: of the four test pads, the top one (pad 1) beeps. Then Ω: pad 2 reads about 2.2 kΩ to pads 3 and 4 (the
   pull-ups), and pad 3 to pad 4 reads about double. So pad 2 is 3V3. Ground to any other pad climbs and never settles:
   that's a capacitor, not a short.
5. **Which battery wire is +** (each battery, before its plug is cut: the plug holds the wire ends apart). DC volts,
   red probe into the red wire's slot, black into black's: 3.0 to 4.2 V is right. A minus sign means the colours are
   swapped: stop. The battery is live: never let the tips touch.
6. **First power-up** (each pendant, after the sensor is wired, before the battery). USB through the USB meter: about
   45-60 mA is normal and the screen lights. Much more, climbing, or anything warm: unplug at once.

## The steps

![A sensor with its four wires on](photos/sensor_wired.jpg)

1. **Prepare the case.** Feel the two cord mouths on the back. If an edge catches a fingernail, round it with a needle
   file or 400-600 grit paper (filed nylon shows grey: a black marker covers it). **Then fix the lid's end before
   anything else**: as printed, its rim lands on the board's tip at the USB-C end and the lid won't close
   ([MISTAKES.md](MISTAKES.md#3-the-lid-wouldnt-close)). Clip or file a notch in the lid's rim over the port opening,
   as wide as the back shell's opening (9.7 mm), and check with a bare board inside that the lid sits closed by itself.
2. **The sensor** (can be done before the boards arrive). Take off its socket: flush cutters for the plastic, then the
   iron one leg at a time, never hot air ([MISTAKES.md](MISTAKES.md#1-hot-air-melted-the-sensors-socket)). Wick the
   pads flat and check no two neighbours beep. Tin the four test pads, then solder the wires: black on pad 1, red on 2,
   blue on 3, yellow on 4. All four lie flat on the pad face. Black leaves over the edge away from the GND hole,
   yellow over the edge by it, red and blue straight off the socket end, then red turns toward black's side and blue
   toward yellow's. Nothing crosses. Cut them a little long for now (yellow 30, blue 29, red 46, black 47 mm), to trim
   at the board end. Once the meter passes them, a 4 x 7 mm piece of Kapton across the pad end,
   pressed round each joint (no wider than 4 mm: past that the glue in step 6 lands on Kapton, which it grips poorly).
3. **Sensor wires to the board**, after R6 is done.
   - Board screen down on a soft cloth (its protective film still on), USB-C toward you: the 5V-side pads are on the
     left edge. Lay a strip of Kapton about 1.5 mm wide over pad 3 (5V), from the edge inward, stopping short of the
     button. It stays on for good.
   - Cut each wire so this much insulation runs from the sensor joint: **blue 22, yellow 23, red 39, black 40 mm**.
     Strip 2 mm, twist, tin, trim the tinned end to 1 mm. Tin pads 1, 2, 4 and 6.
   - Lay the sensor where it sits in the case: wired side up, socket end toward the board, about 4 mm past its round
     edge, on the centre line. Prop it about 3.5 mm up under its chip (a piece of corrugated card) so it doesn't hang
     off its wires.
   - In this order: **blue** down beside the left edge onto pad 6, its end pointing toward you. **Yellow** the same
     way, over blue's joint and pad 5 without touching them, onto pad 4; keep this joint low (it ends up within 0.2 mm
     of the case wall). **Black** across the board's back diagonally from the right, inside the right-hand post, to
     pad 1. **Red** the same way, over black's joint, onto pad 2. Red and black keep a loose loop: they need it to dip
     under the board in the case. A strip of Kapton holds each wire while you work.
   - Beep each board pad to its wire's joint on the sensor. Pad 3 to pads 2 and 4: silent. Pads 4-5 and 5-6: silent.
     Then meter check 6. Optionally prove the sensor with [`firmware/sensor_check.py`](../firmware/sensor_check.py)
     (MicroPython): it finds the LIS3DH at 0x19 and reads the battery pin.
4. **The switch.** Clip all four little metal legs flush with the body's ends (they only hold it to a circuit board;
   here they'd hit the pocket). Check it still clicks. White wire from the end pin that stands apart from the other two
   to the board's VBAT pad. The third pin stays empty. The switch goes in with the white wire's pin on the left, seen
   from the screen side.
5. **The battery, last.** Switch OFF. One wire at a time, so the two can never touch: **black** (cut 36 mm from the
   tape, bare tip included) to pad 1 on the VBAT side, then **red** (9 mm) to the switch's middle pin. Tin the switch
   pin first so red's joint is quick: it's 7 mm from the battery. Lay black along its route before you cut it (round
   the switch's end, in over the board's top edge inside the post, down past the button, out to the pad). Beep VBAT to
   G: silent. Then switch ON: the screen lights. Switch OFF: dark.
6. **Lay it all in**, from above; every part lowers straight in. Put a second piece of Kapton (18 x 7 mm) over the
   sensor's chip side first: it insulates it from the battery 0.4 mm above. Sensor into its trough, pads down, on a dab
   of E6000 (a loose motion sensor reads badly). Switch into its pocket, lever through the slot, a dab of E6000 at each
   end of the pocket and none near the lever; a cap of glue over its pin side, bonded to the case on both sides, holds
   it even if the glue doesn't grip the switch. Battery onto the two rails on strips of double-sided tape. Then the
   board, straight down, onto a small pea of E6000 on each of the two bosses and the pad under the USB-C. With a
   toothpick on the socket's open face, push the board toward the cord end until the socket touches the stop behind
   it. Set the lid on dry to check the screen is centred in its window.
7. **Test, then close.** Install the firmware and calibrate it ([firmware/README.md](../firmware/README.md)). With
   the lid on dry, charge for 30 minutes through the USB meter (about 150 mA in all), then feel the back: warm is
   right; too hot to keep a finger on means stop. Peel the screen's protective film. Then the lid: small dots of
   (black) E6000 on the back shell's inner wall, within its top 1 mm, along the stretches the lid's tongue lands on;
   never on the rim faces or the tongue ([MISTAKES.md](MISTAKES.md#5-glue-on-the-seam)). Masking tape along both sides
   of the seam, peeled while wet. Lay it face down while the glue sets (the well keeps the screen off the table).
   E6000 can be cut later for a repair.
8. **The cord.** 3 mm round leather through the 3.8 mm tunnel, with glue-in magnetic end caps glued on after
   threading. A breakaway clasp is the safe choice, and a must for children.

The switch lever sits just inside its slot: slide it with a toothpick. ON is toward the white wire's pin.

## Living with it

- **Double tap** the case: the next animation. **Lay it face down and still for 1.5 s, then pick it up:** the next
  colour (lagoon, ember, violet).
- **Plug it in** (switch ON): the charging screen, a vessel filling with light, with the percentage and time to go. A
  double tap brings the animation back.
- **Switch it off** when it's put away: the screen's light can't be turned off any other way.
- About 70 minutes of wear per charge, about 85 minutes to charge ([HARDWARE.md, "Power"](HARDWARE.md#power)).
