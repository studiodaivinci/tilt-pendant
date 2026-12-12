# Parts and what they cost

Prices are what was paid in November 2026, in US dollars, before sales tax. Three pendants were built from one order.

## What goes in one pendant

| Part | Pick | Each | From | Notes |
|---|---|---|---|---|
| Screen board | **Waveshare ESP32-C3-LCD-0.71** (the bare board, not the -B kit) | $19.99 | Amazon (B0DPW1KRVG, sold by Waveshare) | 18 mm round IPS LCD, 160 x 160 (GC9D01), ESP32-C3, USB-C, a LiPo charger. The only programmable round screen board found small enough for a 25 mm pendant. Waveshare's own store was $13.99 plus courier shipping and import duty. |
| Motion sensor | **SparkFun Micro LIS3DH** (SEN-29529) | $5.95 | DigiKey (1568-SEN-29529-ND) | 19 x 7.6 mm, the smallest accelerometer board found. I2C at 0x19, pull-ups on board. Its Qwiic socket comes off. |
| Battery | **SparkFun Lithium Ion Battery 110 mAh** (PRT-13853) | $7.60 | DigiKey (1568-13853-ND) | Protection circuit built in. Lithium cells ship by ground only, and shouldn't be air-shipped from overseas. |
| On/off switch | Mini SMD slide switch, MSK-12C02 type | $0.19 | Amazon (B0FF98TWXX, $9.59 for 50) | Needed because the screen's light is wired always-on ([HARDWARE.md](HARDWARE.md#issue-1-the-backlight-is-always-on-so-the-pendant-gets-a-switch)). |
| Charge resistor | **10 kΩ**, 0402 (or 0201) | pennies | Amazon (B0CTJB89GW, $12.99 for an 80-value 0402 kit) | Replaces R6 so the board charges at about 100 mA ([HARDWARE.md](HARDWARE.md#issue-2-the-charger-is-set-too-fast-for-a-small-battery)). |
| Case | Two printed shells, [`case/print/`](../case/print/) | about $2.12 | JLC3DP, MJF nylon (PA12), dyed black | $12.73 for 12 shells (three pendants, both fits). Express shipping, duty, fees and tax came to about $29 more, after a $10 first-order coupon; their slowest shipping was quoted at about $7, with duty paid at delivery. |
| Wire | 30 AWG silicone wire, 7 short lengths | pennies | Amazon (B01M70EDCW, $10.48 for 10 colours) | |
| Cord and clasp | 3 mm round black leather cord, 27 in, glue-in magnetic end caps with a 3 mm hole | not recorded | Amazon | The case's cord tunnel is 3.8 mm. A breakaway clasp (releases at about 5 lb) is the safe choice, and a must for children. |

**One pendant's parts: $35.85** (board, sensor, battery, switch, resistor, two shells), plus a cord and clasp, and
shipping. That's the "about $40 in parts" from the video.

Buying for **one** pendant costs more, because the switch, resistor and wire come in packs and every order has its own
shipping: about **$74** (the parts above with whole packs, $8.49 DigiKey ground shipping and the cheapest case
shipping), before tax, duty, the cord and a spare sensor. Ordering a spare sensor ($5.95) is worth it: the socket
removal is risky, and it's the practice piece for [PRACTICE.md](PRACTICE.md) exercise 11.

The **repair shop** that swapped R6 on three boards ([MISTAKES.md](MISTAKES.md#2-a-part-the-size-of-a-grain-of-sand))
isn't in these totals; its price wasn't recorded.

## Supplies used up

From the same Amazon order: Chip Quik SMD291 tacky flux, 10 cc ($15.95); TOWOT solder wick, 10 ft ($5.99);
63/37 rosin-core solder, 0.6 mm, 50 g ($8.99); polyimide (Kapton) heat tape, 10 mm, two rolls ($7.99); E6000 jewelry
glue with precision tips ($9.62; black E6000 is better for the lid, see [MISTAKES.md](MISTAKES.md#5-glue-on-the-seam));
2-3 mm double-sided tape ($8.69, two strips hold the battery); 99% isopropyl alcohol ($7.16); a black Sharpie.

## Tools, if you're starting from zero

"Plus tools," as the video says. This is everything that was bought for a first-timer; the total with the supplies
and the wire above was **$352.85**.

| Tool | Paid | Needed? |
|---|---|---|
| WEP 882D soldering iron + hot-air station (5 tips, 3 nozzles, tweezers) | $58.99 | Yes (the iron). The hot air melted a socket; see [MISTAKES.md](MISTAKES.md). |
| Elikliv 4.3" LCD microscope | $37.89 | Yes, for the 0.75 mm test pads and to see R6 |
| KOTTO fume extractor | $39.99 | Optional: an open window and a desk fan also work |
| KOTTO helping hands, 4 arms | $25.99 | Very useful |
| Digital calipers, 6" | $19.98 | Only to measure parts for a case of your own |
| TM-510 multimeter (continuity beep, Ω, DC volts) | $16.99 | Yes: every check in [BUILD.md](BUILD.md) uses it |
| YOJOCK USB-C power meter | $16.97 | Useful: the first power-up and the charge current |
| XOOL ESD tweezers, 9 pieces | $13.99 | Yes |
| NoCry safety glasses | $13.99 | Yes |
| IGAN-170 flush cutters | $8.97 | Yes: they fixed two mistakes |
| Gikfun SMD soldering practice board | $8.25 | Yes: there's no spare screen board |
| DOWELL 22-30 AWG wire stripper | $7.99 | Yes |
| Kaisi S130 silicone soldering mat | $7.99 | Useful (but nothing sticks to it, tape included) |

Also assumed at home: a USB-C cable and a phone charger. A 3D printer isn't needed; the case was printed by a
service.

## Why these sources

- SparkFun publishes the sensor's schematic and design files and the battery's datasheet, and everything was checked
  against the board's schematic ([HARDWARE.md](HARDWARE.md#will-it-all-work-together)). DigiKey sells the same SparkFun
  parts at the same prices and shipped the sensors and cells by ground for $8.49, where SparkFun asked $27.03.
- The boards came from Amazon's US stock: no import duty, easy returns.
- The battery shouldn't come from just anywhere: a cell with a known datasheet and a built-in protection circuit.
