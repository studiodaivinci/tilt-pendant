# The case: the Shore bar

A slim black bar, 23.4 x 53.1 mm, 10.4 mm thick at the foot and 10.85 at the cord end. Two shells: the **back shell**
holds everything (switch pocket, sensor trough, battery rails, the board on two bosses with its USB-C in the foot) and
has the cord tunnel (3.8 mm) through its solid top; the **front shell** is the lid: the face, the screen's well and the
edge band, with a tongue under its rim that drops into the back shell. E6000 closes it. There's no glass: the bare LCD
is the floor of the well.

## Print it

[`print/`](print/) holds the shells **exactly as they were printed**, in two fits:

| Folder | What |
|---|---|
| `print/fit/` | The designed fit: 0.3 mm round the board |
| `print/loose/` | 0.1 mm more room round the board, switch, sensor, battery and the lid's tongue |
| `print/audit.txt` | The audit of those files (below) |

They were printed by JLC3DP in **MJF nylon (PA12-HP), dyed black**, both fits in one order, three of each shell. Both
fits worked; which pair ended up in which pendant wasn't recorded. Their nylon arrives matte and slightly rough. The
quote page flagged "thin walls" on the lids (the lip that rests on the screen is 0.70 mm, under the 0.8-1.0 mm the
service asks for); their file review approved all four anyway. The dye is skin-deep: filed or scraped nylon shows
grey, and a black marker covers it.

**Known fault: the lid won't close as printed.** Its rim at the USB-C end lands on the board's tip (the screen
ribbon and the USB-C socket's legs). Clip or file a 9.7 mm notch in the lid's rim over the port opening before you
glue anything ([../docs/MISTAKES.md](../docs/MISTAKES.md#3-the-lid-wouldnt-close)). The files haven't been changed,
because a corrected lid was never printed.

## Rebuild it

The case is code: [build123d](https://github.com/gumyr/build123d) and shapely, at true scale, with every part, wire
and joint modelled and checked for overlaps.

```
pip install -r requirements.txt
python case/shore.py            # builds, checks, writes case/out/shore/ (STEP + STL)
python case/shore.py --loose    # the loose fit, into case/out/shore_loose/
python case/shore.py --check    # the check only, about a minute
python case/shore_audit.py      # what the check can't see: gaps, straight drop-in, wall thickness, weight (about 4 min)
```

| File | What it is |
|---|---|
| `shore.py` | The case. Its header lists every change of the audit pass and why. |
| `measured.py` | Every part size the case uses, from calipers (one of each part). Use it, not datasheets. |
| `shore_audit.py` | An independent audit: room round each part, whether each lowers straight in, one watertight body per shell, wall thickness by ray casting, weight and how it hangs. |
| `bar.py`, `routes.py` | Earlier design studies. `shore.py` builds its outside from them. Their docstrings mention files from those passes (an older case, render scripts) that aren't included. |

Coordinates everywhere: origin at the screen's centre, +y toward the cord, +z toward the viewer, the LCD's front at
z = 0, millimetres.

The audit of the printed files: both shells one watertight body; about 10.7 g all up in nylon with wires and glue;
hanging free, the face tips up about 7°. The thinnest walls are the lid's lip on the screen (0.70 mm, by design) and
a small corner of the lid's tongue. The model doesn't include the USB-C socket's mounting legs on the board's front,
which is how the lid fault got past it.
