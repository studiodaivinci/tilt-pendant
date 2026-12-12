"""Measured part sizes: the single source for every CAD file in this project. All mm.

The maker measured one battery and one sensor board with digital calipers on 2026-11-13 (photos of that
date). Import these instead of typing datasheet numbers. docs/HARDWARE.md, "Measured parts", carries the same table.

Waveshare board: measured 2026-11-20 (see the Waveshare section at the end). Its outline is a teardrop. The maker's four
case readings of that evening (side tab, top edge to posts, socket length, screen length) are in; one of them, the
posts, disagrees with Waveshare's file and is kept as a second position (SO_Y_CAL). USB_PLUG_GAP is still off a photo.
"""

# ---- SparkFun 110 mAh LiPo, PRT-13853 (one of four measured)
BAT_L = 24.64        # overall length, taped circuit (PCM) end included: the maker's photo shows the jaws on both ends
                     # (confirmed 2026-11-13). The datasheet allowed 28.6
BAT_W = 14.96        # width (datasheet max 15.0)
BAT_T = 3.79         # thickness over the cell body (datasheet max 4.0)
BAT_T_PCM = 3.57     # thickness over the taped circuit end, leads lying across it: thinner than the cell body
BAT_T_ENV = 4.0      # thickness the case allows: measured + 0.2 for swelling with age and charge
BAT_L_ENV = 25.0     # length the case allows: measured + 0.36 for cell-to-cell spread
BAT_W_ENV = 15.4     # width the case allows
BAT_LEAD_D = 1.0     # the pack's own red and black wires, outside diameter: measured 0.98, the CAD uses 1.0
BAT_LEAD_EDGE = 6.70 # from the nearer side edge of the pack to where the two leads leave the taped end (measured;
                     # the maker called it approximate). The pack is 14.96 wide, so they leave 0.78 off the centre line.
                     # Soldered at one side of the circuit, they run to the middle and leave there together; in
                     # the maker's photo the black lead is the one nearer that side edge

# ---- SparkFun Micro LIS3DH, SEN-29529 (one of four measured)
SEN_L = 18.87        # board length (nominal 19.05)
SEN_W = 7.45         # board width (nominal 7.62)
SEN_T_WITH_SOCKET = 4.65   # board + Qwiic socket, measured
SEN_SOCKET_H = 2.95  # JST-SH side-entry socket height (datasheet), so the board is 4.65 - 2.95 = 1.7: a 1.6 mm board
SEN_T = 1.6          # board thickness used by the CAD (inferred as above; SparkFun's KiCad stackup also says 1.6)
SEN_CHIP_H = 1.0     # LIS3DH, LGA-16, 3 x 3 x 1.0 (datasheet)

# ---- MSK-12C02 slide switch (fully measured by the maker on 2026-11-13)
SW_L, SW_W, SW_T = 6.88, 2.77, 1.39  # body length, width (lever side to pin side), thickness: measured. The
                                     # thickness is the whole switch: the two round metal dots on the black face
                                     # are flush with it, not raised (the maker, 2026-11-13)
# The rest is read off the maker's close-up photo, scaled to the measured body. Not measured with calipers yet,
# except SW_LEVER, SW_PIN and SW_LEG:
SW_LEVER = 1.63                      # lever length out of one long side: MEASURED 2026-11-13 (calipers; the photo
                                     # read 1.5)
SW_LEVER_W = 1.4                     # lever width along the body
SW_LEVER_OFF = 0.8                   # the lever's centre sits this far either side of the body's centre
SW_PIN = 1.17                        # the three pins stick out this far from the other long side: MEASURED
                                     # 2026-11-13 (calipers; photo read 1.1, the listing said 0.8)
SW_PIN_X = (-2.25, 0.75, 2.25)       # pin positions along the body: a lone end pin, the common pin, the other end
                                     # pin (3.0 and 1.5 apart, which matches the photo). The middle one is the common
SW_PIN_W = 0.4                       # pin width
SW_LEG = 0.81                        # the four metal legs, two at each end, stick out this far past the body's end:
                                     # MEASURED 2026-11-13 at one end (calipers); the other end assumed the same
# Leg positions across the body, read off the maker's side photo (not measured): one leg about 0.6 in from the lever
# side, one flush with the pin side; both at the black face, about 0.5 wide, 0.25 thick. The build clips all four
# flush, so the case model leaves them out (shore.py --legs draws the pin-side pair)
SW_LEG_W, SW_LEG_T = 0.5, 0.25
# ---- still from a listing
WIRE_D = 0.8                         # 30 AWG silicone wire, outside diameter (BNTECHGO lists 0.8; v2 assumed 0.65)

# ---- Waveshare ESP32-C3-LCD-0.71 (one of three, measured by the maker 2026-11-20 with calipers; photos of
# that day). shore.py uses these from 2026-11-20; routes.py / bar.py (older studies) still draw
# the old 20.12 x 22.30 board.
BOARD_W = 20.60      # across the round part: 20.53, 20.60, 20.52 in three directions (calipers, 2026-11-20); an
                     # earlier 20.64, and a 19.99 taken off the widest line. Waveshare's PCB STEP is 20.53; the CAD
                     # drew 20.12
BOARD_L = 23.11      # round edge to the USB-C socket's outer face. The CAD drew 22.30; the PCB STEP is 23.10
BOARD_R = BOARD_W / 2          # 10.30, assuming the screen is centred on the round part
USB_END = BOARD_L - BOARD_R    # 12.81 from the screen centre to the USB-C face (pass 3 drew 12.24)
BOARD_T = 7.52       # screen front (protective film on) to the standoffs' ends: the lowest steady of four readings
                     # (7.40, 7.59, 7.71, 7.52). The CAD drew 5.81, to the USB-C. In a straight side photo the standoffs touch the jaw and the USB-C does not:
                     # the standoffs are the tallest part
BOARD_T_RIM = 4.25   # screen front (film on) to the PCB's back face, jaw tips on the rim (calipers, 2026-11-20).
                     # The CAD has 2.61: the board's back is 1.64 deeper than drawn. The side photo read 4.2
SO_H = BOARD_T - BOARD_T_RIM   # 3.27: standoff height off the PCB's back (the CAD has 2.5)
USB_T = 7.53         # screen front to the USB-C's back face, only the USB-C end in the jaws (calipers): as deep as
                     # the standoffs. The side photo's 6.8 was wrong
USB_H = USB_T - BOARD_T_RIM    # 3.28 off the PCB's back (the CAD has 3.2)
USB_LEN = 7.43       # the socket's metal shell, open face to rear edge (calipers, 2026-11-20 evening; the usual part
                     # is 7.35). The case's stop behind the socket sets where the board sits, so this one matters
SO_D = 3.49          # standoff diameter, over the orange cap on its end (calipers)
SO_SPAN = 15.36      # outside to outside across both standoffs (calipers)
SO_X = (SO_SPAN - SO_D) / 2    # 5.935: each standoff's centre from the middle (pass 3 had 5.795)
SO_Y = 5.79          # standoffs' centre from the screen centre toward the antenna end. From Waveshare's PCB file
                     # (ESP32-C3-LCD-0.71.step, from Waveshare's wiki): the two 2.24 holes are 4.50 from the top edge and 18.60 from
                     # the socket's face, 5.795 either side of the middle; their other file (ESP32C3-0.71.STEP) has
                     # 5.8 and 5.8. The length photo read 5.9
SO_Y_CAL = 5.07      # NOT RESOLVED: the maker's calipers, top edge to the far side of both posts, read 6.98 (2026-11-20
                     # evening). The file gives 6.25 for that, the photo 6.15. 6.98 would put the centres here. A jaw
                     # touching one post, 7 degrees off square, reads this much long; so would a jaw stopped 0.7
                     # short of the posts. shore.py's glue pads take a post at either place and `--posts-low` checks
                     # the case with the posts here. A photo of the calipers in place would settle it
SO_X_STEP = 5.795    # the holes in Waveshare's file; the maker's span and diameter give SO_X 5.935. The pads take both
# ---- the board's outline is a TEARDROP, not a disc with a square tab (audit, 2026-11-20). Waveshare's PCB STEP
# (ESP32-C3-LCD-0.71.step, 20.53 x 23.10 x 0.8) and the maker's back and front photos agree: from the round part
# two straight edges run in to a narrow tip under the USB-C socket, which is wider than the tip and overhangs it on
# both sides. Points are (x, y) from the screen centre, +y toward the antenna, the same on both sides (mirror x):
BOARD_NECK = [(7.95, -6.53), (5.87, -9.32), (3.27, -12.84)]   # where the edge leaves the circle, a bend, the tip's corner
LCD_L = 20.10        # the screen module, top of its round edge to its flat end (calipers, 2026-11-20 evening)
LCD_NECK_Y = -10.0   # the screen module is a teardrop too; its glass ends in a flat edge here, about 10 wide. Its
                     # edges run about 0.2 inside the PCB's, so its top is at about 10.1 and 20.10 of length ends it
                     # at -10.0 (were its top flush with the PCB's, -9.8). The front photo read -10.0 as well. The
                     # CAD lets the module follow the PCB's outline down to y -10.2
LCD_EAR = 0.11       # a small HARD tab on the screen module's side, about 4.7 long at mid height, on the LEFT seen
                     # from the screen side (y about -1.8 to +2.9). Calipers, 2026-11-20 evening: 20.67 across with a
                     # jaw on the tab, 20.56 across plain edge, so it stands 0.11 past the PCB's edge (0.3 past the
                     # module's own edge, as the photos showed). The CAD gives it room on both sides
USB_PLUG_GAP = 1.25  # with a cable fully in, its plastic body stops about this far from the socket's face (read off
                     # the front photo with the maker's white cable in, NOT calipers)
# The right-edge pads (0 2 3 5V 3V3 G) sit on a 9.4-9.8 radius from +29 to -27 degrees in the length photo, which
# matches the CAD's PAD_R 9.5 and angles within the photo's error.
# Screen (lit and unlit front photos, 2026-11-20, no scale in frame): the lit circle is 0.86-0.91 of the glass,
# so about 17.5-18.5 across, as Waveshare's 18 mm. The case's opening (LIP_R 8.8, 17.6 across) frames it as
# designed. The screen's flex cable (blue, about 9 mm wide with a dark stiffener) leaves the glass at the USB-C end
# and lies on the FRONT of the board's tab, from the glass edge to about the USB-C face: the redesign must keep
# room over the tab. 2026-12-05: it comes out of the glass higher than the case allowed: the lid's ceiling past the
# screen pocket (0.2 below the screen's face) lands on it and the lid springs up about 0.5 at the foot (docs/MISTAKES.md).
# Protective film still on (tab on the side opposite the 21/20/10 pads); the thickness readings
# include it.
