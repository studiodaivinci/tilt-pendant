# Soldering practice

Written 2026-11-11 for a maker who had never soldered. Three lessons of about an hour. Every exercise is a joint the pendant needs. Move on when you hit "Pass when".

## Setup
Temperatures are in °F, as the station used here shows them: 610 °F is about 320 °C, 625 °F about 330 °C,
660 °F about 350 °C, 700 °F about 370 °C.
- Mat down, glasses on, window open or extractor on (filter side toward the work). Leaded solder: no food at the bench, wash hands after.
- **Iron:** smallest chisel tip (flat screwdriver shape, not the needle point), **610 °F**. Go to 660 °F only
  if solder takes more than 2 s to melt.
- **Hot air:** 625 °F, low airflow (2-3). The nozzle stays hot for minutes after it's off. Aim for the solder
  to melt in about 15-30 s. If it isn't shiny after about 45 s, lift the nozzle away, go to 660 °F and try again;
  never above 700 °F. Moderately hot and short beats cool and long: long heat soaks through the whole board.
- The iron lives in its stand, never on the mat.

## Four rules
1. **Heat the metal, not the solder.** The tip touches pad and part together; solder flows to whatever is hot.
2. **Flux fixes most problems.** Solder that balls up, spikes or won't stick needs flux, not more solder.
3. **Keep the tip shiny.** Wipe it in the brass wool and melt a little solder on it before each joint and before it
   goes back in the stand.
4. **In and out in 2-3 seconds**, then hold the part still for 2 s while it sets.

**Good joint:** shiny, smooth, a small ramp onto both surfaces. **Bad:** a ball sitting on top (pad wasn't hot), dull
and grainy (it moved while setting), or a bridge to the neighbour.

**The only electronics you need today:** a joint is an electrical connection; a bridge (short) is a connection that
shouldn't exist. The multimeter's continuity mode (sound-wave symbol) beeps when two points are connected. Use it to
prove joints and find bridges.

## Lesson 1: iron and wire

| # | Do | Reps | Pass when |
|---|---|---|---|
| 1 | **Tin the tip.** Melt solder onto it, wipe, repeat. | 3 | The working end is all silver, no black. |
| 2 | **Strip and tin wire.** Cut 30 mm of 30 AWG, strip 2 mm (the "30" slot), twist the strands, dab of flux, touch with a tip carrying a little solder. | 10 | The strands are one silver pin and none were cut off. |
| 3 | **Wire to wire.** Two tinned ends side by side in the helping hands, touch the iron. | 5 | It survives a firm tug. |
| 4 | **Wire to pad** (the main skill in the build). Tin an empty pad on the practice board to a small dome. Add flux. Hold the tinned wire on the dome with tweezers, touch the iron 1 s, iron away, hold still. Start on 1206 pads and work down to 0603 (the size of the sensor's test pads). | 10, the last 4 on neighbouring pads | Tug test passes; the meter is silent between neighbours. |

### Lesson 1 in detail (added 2026-11-11)

**What's what**

| Term | On the table | What it is |
|---|---|---|
| Soldering iron | Blue-handled pen in the spring stand, wired to the black WEP box | Heats the joint. All of its metal is hot; hold the blue grip only. |
| Tip | The metal point on the end of the iron. Spares: the five gold-coloured points in a small bag. | The only part that touches the work. |
| Hot-air gun | The big black handle | Not used in lesson 1. Leave it off, in its cradle. |
| Solder | Small clear spool labelled MAIYUM | Soft metal wire. Melts at 361 °F and hardens into the joint. |
| Flux | Already inside the solder ("rosin core"). The separate syringe is extra. | Cleans metal so solder sticks. The smoke is flux burning, not metal. |
| Brass wool | Gold tin of curly shavings | Cleans the tip: stab the tip in twice. |
| 30 AWG wire | BNTECHGO bag of coloured wires | AWG = American Wire Gauge, a thickness number; a bigger number is thinner. 30 AWG is 0.25 mm of copper, about 0.8 mm with its coating. |
| Insulation, strands | — | The coloured rubber coating; the hair-thin copper wires inside it. |
| Strip | — | Pull the insulation off the end of a wire. |
| Wire stripper | Yellow DOWELL tool | Strips without cutting the copper. Notches are marked by AWG number. |
| Flush cutters | Red-handled IGAN tool | Cuts wire. |
| Helping hands | Orange plate with four bendy arms | Holds the work so both hands are free. |
| Pad | On the practice board (silver bag) | A small bare metal rectangle where a wire or part is soldered. |
| Tin (verb) | — | Coat with a thin layer of solder. Two tinned things join easily. |
| Multimeter | TESMEN box | Today it only beeps when two points are electrically connected. |

Not needed in lesson 1: microscope, calipers, USB meter, double-sided tape, pump, wick, nozzles.

**Bench setup**
1. Mat in front of you. Station at the back right (for a right-handed maker; mirror it if you're left-handed). The iron's cord runs down the right side
   of the mat to your hand, never across your lap or the work; wall plugs go off the back of the table; no loop
   hanging off the front edge.
2. Fume extractor 15-20 cm behind the work, on. It sucks: the filter side (intake) faces the work and the grille
   side (exhaust) points away from you. A tissue sticks to the intake side.
3. Iron cold: check the tip. You want the narrowest one shaped like a flat-head screwdriver. To swap, unscrew the
   collar, slide the sleeve off, change the tip, tighten by hand.
4. Pull out about 10 cm of solder and hold the spool like a pencil.
5. Glasses on. Switch on the IRON side only; set 610 °F. It's ready in under a minute.

**Exercise 1: tin the tip (5 min).** The moment it's hot, touch solder to the tip's flat faces until they're coated
silver. Stab the brass wool twice. Repeat 3 times. A new iron may smoke briefly. From now on: wipe, then a touch of
fresh solder, before every joint.

**Exercise 2: strip and tin wire (20 min, 10 ends).**
1. Cut 30 mm of wire with the red cutters (the mat has a ruler on its edge).
2. Lay the wire in the stripper notch marked 30 (the smallest), 2 mm from the end (the thickness of a nickel).
   Squeeze, pull the scrap straight off.
3. Look: a full tuft of fine strands, none missing. They are already silver-coloured (this wire is tinned
   copper), not copper-coloured. If some were cut, snip the end and redo.
4. Twist the strands between your fingertips into one point.
5. Clip the wire in a helping hand with the bare end in the air.
6. Tip against the strands near the cut end. Touch the solder where the tip meets the wire. It runs up the
   strands in under a second; stop just short of the insulation. Slide the iron off the end.
   (NASA hand-soldering workbook, procedure 2B.)
7. Pass: bright and smooth all over, the same thickness as before, and you can still see the twist of the
   strands. A ball or a smooth blob that hides the strands is too much solder: touch it with a clean, wiped tip
   to take some away.

**Exercise 3: wire to wire (10 min, 5 joints).** Two clips, two tinned ends lying side by side, overlapping 2 mm and
touching. Iron on both for 1 s: their solder melts together. Add a touch more only if they don't join. Iron away,
count 2 s without moving anything. Tug firmly.

**Exercise 4: wire to pad (25 min, 10 joints).**
1. Tape the practice board to the mat with the amber (Kapton) tape. Find the largest empty pads. (The Gikfun board has 0805 and 0603 resistor pads, 3216 (1206) diode pads, SOT-23, SO-16 and two
   PQFP44 chip footprints. No 0402 pads.)
2. Tin a pad: tip flat on the pad for 1 s, touch solder where tip meets pad, stop when there's a low dome. Solder
   away, then iron.
3. Hold a tinned wire in tweezers, its bare end lying flat on the dome.
4. Iron on the dome for 1 s: the wire sinks in. Iron away. Hold still 2 s.
5. Tug gently. It should hold, and the solder should ramp up onto the wire, not sit under it.
6. Move to smaller pads. Do the last 4 on pads next to each other.
7. Bridge check: multimeter probes on two neighbouring pads. No beep is a pass. (Touch the probes together first to
   hear the beep.)

**Shutdown.** Melt a blob of solder onto the tip and leave it there (it protects the tip). Iron in the stand, power
off, wash your hands.

## Lesson 2: tiny parts (microscope from 0603 down)

| # | Do | Reps | Pass when |
|---|---|---|---|
| 5 | **Place a resistor.** Tin one pad. Hold the part in tweezers, remelt that pad, slide the part in flat, iron away. Then solder the other end. | 0402s on neighbouring PQFP44 pads (see Lesson 2 in detail) | Flat, centred, both ends wetted. The meter in Ω mode shows a value, not "OL". |
| 6 | **Remove it.** (a) Iron: flux, then a solder blob that touches both ends at once; the part comes off on the tip. (b) Hot air: flux, circle 1 cm above for 5-10 s, lift with tweezers. | 3 each way, 0402 | The pads are still on the board. Note which way felt more controlled. |
| 7 | **Clean the pads and replace.** Flux, lay wick on the pad, iron on the wick, lift both together (dragging a cold wick tears pads). Solder on a fresh 0402. This is the R6 swap. | 5 | Five good ones in a row under the microscope. |
| 8 | **Bridge and fix.** Solder a chip (SOP) down, bridge two legs on purpose, add flux, wipe with a clean tip or wick. | 3 | The meter is silent between neighbouring legs. |

Hot air loosens every part near the nozzle. On the real board, Kapton tape shields the neighbours.

### Lesson 2 in detail: the R6 rehearsal (added 2026-11-13)

**Optional if a repair shop does R6** (see [MISTAKES.md](MISTAKES.md)). Two lessons from the maker's first try on the
PQFP44 pads, for anyone who does try: never feed solder wire onto a pad this small (the 0.6 mm wire puts on ten
times too much); and the real swap needs almost no new solder, because the old solder stays on R6's pads. Flux,
set the part in it, touch each end with a clean tip.

**What it's for.** R6 is a tiny resistor on the back of each Waveshare board, next to the charger chip. It sets how
fast the board charges the battery. As built (1 kΩ) it pushes roughly 300-500 mA into a battery rated for 110 mA,
so on each board it comes off and a **10 kΩ** from the 0402 kit goes on (about 100 mA). There is
no spare board: that is why it's rehearsed here, on the Gikfun practice board, until it's boring.

**Find the 10 kΩ strip first.** The resistors carry no printing (too small), so go by the strip. Look for a value
on its paper: "10K" or the code "103". If the strips aren't labelled, solder one resistor from a strip onto the
practice board (step A below) and read it with the meter in Ω mode: 9.5-10.5 kΩ is 10k. Put a flag of tape on that
strip marked 10k and keep it apart. **Practise with any other value** (there are 80 strips of 50).

**Setup.** Practice board taped down under the microscope, iron at 610 °F on the smallest chisel tip, flux syringe,
fine pointed tweezers, wick, multimeter. Work over the mat: dropped parts are hard to find, so expect to lose a few.
To get parts out, peel the clear cover tape back 1-2 cm and lift one out of its pocket with the tweezers.
Hold a part by its long sides, gently: squeezed hard, it shoots off.

**Where to practise: the chip pads, not the resistor pads.** The Gikfun board's smallest resistor pads are 0603,
far too big for an 0402. Use two **neighbouring pads of a PQFP44** footprint instead (the two squares with pads on
all four sides): they're about 0.5 mm wide with a 0.3 mm gap, which is the size of R6's pads, or a little
bigger if R6 turns out to be 0201. Lay the resistor across the two pads, at right angles to them, one metal end on
each pad. Every pad is its own spot: 44 per square, two squares.
- **Check the spot first:** meter on the two pads. "OL" means they aren't joined: a clean spot. A beep means a trace
  joins them; skip that pair. (The R25-R34 and R45-R51 rows look wired side by side, in parallel, so a part
  on one of them shows up on every pair in that row: another reason to use the chip pads.)
- **Warm-up, if you like:** an 0402 laid across the gap of one 0603 pair (R45-R51), if it reaches both pads under
  the microscope.
- A resistor has no right way round. The black side goes up by convention.

**A. Put one on (exercise 5).**
1. Flux on both pads.
2. Tin **one** pad: tip on the pad 1 s, a touch of solder, a small dome. Leave the other pad bare.
3. Pick up a resistor in the tweezers, lying flat.
4. Iron on the tinned pad. While it's melted, slide the part in flat until one end sits in the solder and the
   other end lies on the bare pad. Iron away; keep the tweezers still for 2 s.
5. Microscope: flat, square, both ends on their pads? If not, remelt that end and nudge it.
6. Second end: flux, then the tip with a tiny bit of solder on the pad and the part's end together, 1 s.
7. Back to the first end: a dab of flux and a 1 s touch, so it reflows smooth.
8. Pass: a small shiny ramp at each end, the part flat, no solder joining the two ends. **Test it:** meter in
   Ω mode, probes on the two pads (they're easier to hit than the part). It should read the strip's value within
   5% (a 10k reads 9.5-10.5 kΩ). "OL" means one end isn't joined; close to 0 means solder is bridging the part.

**B. Take it off (exercise 6).** Do it both ways, 3 times each, and note which felt more controlled.
- **Iron:** flux over the part. Load the tip with a blob of solder big enough to touch **both** ends at once
  (or lay the flat of the chisel across the whole part). Hold 2-3 s: both ends melt, and the part slides off or
  sticks to the tip. Wipe it off in the brass wool. If only one end melts, add solder or go to 660 °F.
- **Hot air:** Kapton tape round the part, flux on it, smallest nozzle, 625 °F, airflow 2-3. Nozzle 1 cm above,
  small circles for 5-10 s. When the solder at both ends goes shiny, nudge the part away with the tweezers; never
  pull before it has melted (that rips pads). Turn the hot air off: the nozzle stays hot for minutes.
- Pass: both pads still there.

**C. Clean the pads and put a new one on (exercise 7).** This is the swap itself.
1. Flux on the pads.
2. Lay the end of the wick on a pad, iron on top of the wick, 2-3 s: the solder soaks into the wick. Lift the iron
   and the wick **together**. Never drag a wick that has cooled: it tears the pad off. Snip off the used end.
3. Microscope: both pads flat and shiny.
4. New resistor on, as in A.
5. Clean the flux off with the alcohol on a cotton swab.
6. Meter reads the value.
7. **Pass: five good ones in a row.** Then you're ready for the real boards.

**On the real board.** R6 is an **0201**, half the size of an 0402 ([photo](photos/r6_marked.jpg); it's the one
under leg B), so the 0402 lies across its pads, a normal repair. No battery connected. Meter on the old R6 first: about 1 kΩ confirms it's the right part.
Kapton over the neighbours. Prefer the iron to remove it: hot air also warms the screen on the other side and loosens
the neighbours. After: the meter reads about 10 kΩ across it. Do one board and test it before the next. If it
goes badly, stop: a phone-repair shop can do this in minutes. The maker's first try scorched the
charger chip beside R6, and a local repair shop did all three ([MISTAKES.md](MISTAKES.md)).

## Lesson 3: dress rehearsal

| # | Do | Pass when |
|---|---|---|
| 9 | **A real switch** (there are 50; use a different one from the switch you measured). First clip all four metal legs flush with the body's ends, as in the build, and check the metal cover is still tight and the lever still clicks. Then, of the three thin pins, solder a white wire to the end pin that stands apart from the other two and a red wire to the middle pin. These are the build's two switch joints; the third pin stays empty. Do 2. | The meter beeps between the two wires with the lever at one end and is silent at the other. **Note which end beeps** (lever toward the lone pin, or away from it): the build assumes "toward", which is how the maker's switches
worked. |
| 10 | **Mock wiring.** Cut four wires to the sensor wires' real lengths (26, 27, 43, 44 mm). Solder them to four neighbouring small pads, then the free ends to four other pads. Kapton tape holds the wires while you work. | 8 joints, all pass the tug test, no bridges. |
| 11 | **Graduation: the spare sensor** (order one spare for this). Take the socket off with hot air: flux on its pins and its two side tabs, circle the nozzle, and lift it with tweezers once everything has melted (don't pry). Wick the pads flat, tin TP5-TP8, then the real wires: yellow on TP5, blue on TP6, red on TP7, black on TP8. Cut each one 3 mm longer than its final length in [HARDWARE.md, "Wiring"](HARDWARE.md#wiring) (yellow 30, blue 29, red 46, black 47), so it can be trimmed at the board end. Kapton over both faces. | It looks like exercise 10, and the meter is silent between neighbouring pads. A short chirp that stops is a capacitor charging; a steady beep is a bridge. **If it's clean, do the other three sensors the same way:** that is build step 2, done before the boards arrive. |

**First try at exercise 11, 2026-11-22 (spare sensor, hot air 625 °F, low airflow; [photo](photos/socket_melted.jpg)):** the socket's plastic melted
and the solder never got close; the Kapton would not hold the sensor to the silicone mat (nothing sticks to
silicone) and it crept out as it got hot. Next try: **cutters first, then the iron, no hot air.** Hold the sensor
by tape on cardboard or wood, or its far end in a helping-hands clip. Nibble the plastic body away with the flush
cutters (cut, never pull or twist: anything still soldered tears its pad). That leaves four thin legs and two side
tabs, each held by one joint, so the iron only ever melts one at a time: flux, a fresh drop of solder on the tip,
2-3 s, lift the piece straight up once it is shiny. The tabs carry the most copper: 700 °F, more solder on the tip.
The socket's pads are not used afterwards and the case leaves 0.4 mm there, so they need to be low, not pretty.
**But the four leg pads are still live** (they are the same GND, 3V3, SDA and SCL as TP5-TP8), so leftover solder
must not bridge two of them: meter between each neighbouring pair (GND-3V3 may chirp once: a capacitor).

**Second try, same day: it worked** ([photo](photos/socket_off.jpg)). Sensor
held by its round-hole end in a helping-hands clip, plastic cut away, metal lifted with the iron, pads wicked. All
six pads still there. The maker's worry for next time: the cutters can wrench the board as they bite through plastic.
Small bites from the board's end, squeeze slowly, the other hand steadying the cutters.

## When it goes wrong

| Symptom | Fix |
|---|---|
| Solder balls up or won't stick | Flux, clean the tip, heat the pad a little longer (not hotter) |
| A spike follows the iron | The flux burned off: add flux and touch again |
| The part stands up or slides | Less solder; hold it down with the tweezers |
| A pad lifts off the board | Too long or too much force: 2-3 s, no pressure |
| A tiny part sticks to the tweezers | Flux on the tips (wipe them with alcohol), a magnetised pair (if the tips lift a staple, use another pair from the set; the part's metal ends contain nickel) or static. Don't let go until the solder holds it; push it with closed tips instead of gripping; or set it in a dab of flux, which holds it better than the tweezers do |
