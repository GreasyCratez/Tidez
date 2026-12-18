"""bent_spec.py - Tidez's BENT page: the tremolo pedal's control board after a circuit bender got to it (drawn by
tools/bent_board.py, the family's shared board; this file only says what is on Tidez's board).

The board is a small stereo tremolo: a microcontroller runs both LFOs, the presets and the clock, a crystal clocks
it, a DAC turns its numbers into the gain control voltage, a dual VCA chip does the tremolo, an EEPROM keeps the four
presets, a regulator feeds the VCA's rail and an op-amp buffers EXP OUT. The bends:
  XTAL     a trimpot across the crystal                    -> every rate sags and wanders
  BLEED    a cap from the CV line into the audio           -> the control voltage leaks in: thump and tick
  BIT ROT  low DAC data lines lifted                       -> fewer steps on the gain: a staircase tremolo
  STARVE   the VCA's rail regulator turned down            -> troughs sputter, peaks squash
  X-FM     EXP OUT patched back into the rate CV           -> the LFO frequency-modulates the tremolo
  GLITCH   the watchdog cap pulled                         -> firmware stalls: phase skips, held gains
  CORE     three taped jumpers on the clock lines          -> Stock, Overclock, Brownout
  BEND     the toggle that switches all of it in (down = the stock pedal)
Navy solder mask, a tide in the copper (a record for a moon over three swells), REV GC-89.

Q-Links in COLUMNS (the house direction): left column (bank 1) Xtal, Bleed, Bit Rot, Starve; right column (bank 2)
X-FM, Glitch, Core, BEND. The two-column layout and the tide mascot are registered here at import, so bent_board.py
stays identical to the master.
"""

import math

import bent_board as bb

# ---- Tidez's own mascot (added to the shared board's tables at import); the navy mask is the board's own
_mascot_mask = bb.mascot_mask


def _tide_mask(kind, x, y, s=1.0):
    """A tide: a 45 for a moon (grooves, the big centre hole) over three swells of water, a little pier."""
    if kind != "tide":
        return _mascot_mask(kind, x, y, s)
    from PIL import Image, ImageDraw
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    extras, dots = [], []

    def T(px, py):
        return (x + px * s, y + py * s)

    def ell(cx, cy, rx, ry, fill=255):
        a_ = T(cx, cy)
        bb._ell(d, a_[0], a_[1], rx * s, ry * s, fill)

    ell(150, 52, 50, 50)                                  # the moon: a 45
    for r in (44, 36, 28):
        ell(150, 52, r, r, 0)
        ell(150, 52, r - 2, r - 2)
    ell(150, 52, 16, 16, 0)                               # the 45's big hole
    for row, (y0, amp) in enumerate(((122, 9), (146, 8), (168, 7))):
        pts = []
        for k in range(61):
            px = k * 250 / 60
            pts.append(T(px, y0 + amp * math.sin(px / 250 * 2 * math.pi * (2 + row * 0.5) + row)))
        extras.append((pts, 3.4 - row * 0.6))
    for k in range(5):                                    # the pier's posts (gold)
        p = T(18 + k * 10, 110)
        dots.append((p[0], p[1], 2.0 * s))
    extras.append(([T(12, 104), T(70, 104)], 3.0))        # the pier's deck
    return m, extras, dots


bb.mascot_mask = _tide_mask

# ---- the two-column layout (registered into the shared board at import) --------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


_control_layout = bb.control_layout


def _layout_48(ctl, row, col):
    """The CORE segments at 50 px tall (the shared board draws them 40 px, under the 48 px touch minimum)."""
    out = _control_layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":
            wd["y"] -= 3
            wd["h"] = 50
    return out


bb.control_layout = _layout_48


def qlink_columns(spec):
    """The two Q-Link banks as columns, top to bottom (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts -------------------------------------------------------------------------------------------------
MCU = (500, 100)         # the microcontroller: both LFOs, presets, the clock
DAC = (720, 104)         # the CV DAC (BIT ROT on its low data lines)
VCA = (500, 214)         # the dual VCA: the tremolo itself
XTAL = (660, 214)        # the MCU's crystal (XTAL)
ROM = (720, 300)         # the preset EEPROM
REG = (420, 334)         # the VCA rail regulator (STARVE)
OPA = (560, 350)         # the EXP OUT buffer (X-FM patches it back into the rate CV)
WDOG = (446, 428)        # the watchdog cap (GLITCH): pulled
XTP = (620, 252)         # XTAL's trimpot across the crystal
LEAK = (364, 214)        # BLEED's cap from the CV line into the audio


def parts(d, lyr):
    _ = lyr
    bb.dip(d, MCU[0], MCU[1], 14, 140, 48, ["MCU", "FLOW"], print_size=14)
    bb.silk_text(d, (MCU[0] - 92, MCU[1] - 14), "U1", 14)
    bb.dip(d, VCA[0], VCA[1], 14, 120, 44, ["VCA x2", "TREM"], print_size=14)
    bb.silk_text(d, (VCA[0] - 82, VCA[1] - 14), "U2", 14)
    bb.dip(d, DAC[0], DAC[1], 8, 96, 40, ["DAC", "CV"], print_size=13)
    bb.silk_text(d, (DAC[0] + 56, DAC[1] - 14), "U3", 14)
    bb.crystal(d, XTAL[0], XTAL[1], "16.000")
    bb.silk_text(d, (XTAL[0] - 30, XTAL[1] - 34), "Y1", 13)
    bb.dip(d, ROM[0], ROM[1], 8, 96, 40, ["EEPROM"], print_size=13)
    bb.silk_text(d, (ROM[0] + 56, ROM[1] - 14), "U4", 14)
    bb.electrolytic(d, REG[0], REG[1], 20, "100u", col=(30, 40, 110))
    bb.silk_text(d, (REG[0] + 26, REG[1] - 18), "RAIL", 12)
    bb.dip(d, OPA[0], OPA[1], 8, 80, 36, ["EXP BUF"], print_size=12)
    bb.silk_text(d, (OPA[0] + 48, OPA[1] - 6), "U5", 13)
    bb.dip(d, WDOG[0], WDOG[1], 4, 44, 24, ["WDT"], print_size=11)
    bb.silk_text(d, (WDOG[0] - 76, WDOG[1] - 8), "WDOG", 12)
    bb.trimpot(d, XTP[0], XTP[1], 24, 30)
    bb.silk_text(d, (XTP[0] - 18, XTP[1] + 20), "XTAL", 12)
    bb.ceramic(d, LEAK[0], LEAK[1], 8, "473")
    bb.silk_text(d, (LEAK[0] - 14, LEAK[1] + 18), "LEAK", 12)
    bb.resistor(d, 380, 470, 520)
    bb.silk_text(d, (482, 512), "R9", 13)
    bb.ceramic(d, WDOG[0] + 50, WDOG[1], 8, "104")


def on_tape(d, lyr):
    _ = lyr
    # CORE: three taped jumpers on the clock lines (Stock, Overclock, Brownout)
    for x, label, col in ((640, "STK", (30, 60, 140)), (724, "OVR", (220, 110, 40)), (808, "BRN", (200, 60, 50))):
        bb.film_box(d, x, 540, 46, 24, label, col)
        bb.leads(d, (x - 12, 552), (x - 16, 564), 2)
        bb.leads(d, (x + 12, 552), (x + 16, 564), 2)


PRODUCT = "Tidez"
TABS = ["PEDAL", "BENT"]
ACTIVE = 1
DEMO = {"Xtal": (0.3, "30 %"), "Bleed": (0.0, "Off"), "Bit Rot": (0.25, "25 %"), "Starve": (0.2, "20 %"),
        "X-FM": (0.35, "35 %"), "Glitch": (0.0, "Off"), "Core": (0, ""), "Bend": (1, "")}

SPEC = dict(
    mask="navy",
    title="TIDEZ",
    rev="REV GC-89",
    mascot=("tide", 618, 376, 0.70),
    seed=89,
    top=[
        dict(kind="knob", param="Xtal", name="Xtal", pad_dx=LPAD, to=(XTP[0] - 16, XTP[1] + 6),
             path=bb.route_hv(lpad(0), (XTP[0] - 16, XTP[1] + 6))),
        dict(kind="knob", param="Bleed", name="Bleed", pad_dx=LPAD, to=(LEAK[0] - 8, LEAK[1] + 4),
             path=bb.route_hv(lpad(1), (LEAK[0] - 8, LEAK[1] + 4))),
        dict(kind="knob", param="Bit Rot", name="Bit Rot", pad_dx=LPAD, to=(DAC[0] - 40, DAC[1] + 26),
             path=bb.route_hv(lpad(2), (DAC[0] - 40, DAC[1] + 26))),
        dict(kind="knob", param="Starve", name="Starve", pad_dx=LPAD, to=(REG[0] - 10, REG[1] + 22),
             path=bb.route_hv(lpad(3), (REG[0] - 10, REG[1] + 22))),
    ],
    bottom=[
        dict(kind="knob", param="X-FM", name="X-FM", pad_dx=RPAD, to=(OPA[0] + 44, OPA[1] + 10),
             path=bb.route_hv(rpad(0), (OPA[0] + 44, OPA[1] + 10))),
        dict(kind="knob", param="Glitch", name="Glitch", pad_dx=RPAD, to=(ROM[0] + 54, ROM[1] + 10),
             path=bb.route_hv(rpad(1), (ROM[0] + 54, ROM[1] + 10))),
        dict(kind="seg", param="Core", name="Core", options=["Stock", "Overclk", "Brownout"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(MCU[0] + 72, MCU[1]), (DAC[0] - 50, DAC[1])],                                  # MCU -> DAC
        [(VCA[0] + 62, VCA[1] - 8), (600, VCA[1] - 8), (600, MCU[1] + 14), (MCU[0] + 72, MCU[1] + 14)],   # CV -> VCA
        [(XTAL[0] - 30, XTAL[1]), (VCA[0] + 62, VCA[1] + 8)],
        [(ROM[0] - 50, ROM[1]), (640, ROM[1]), (640, XTP[1] + 20)],
        [(OPA[0] + 42, OPA[1]), (ROM[0] - 50, ROM[1] + 12)],
        [(MCU[0] - 72, MCU[1] + 8), (420, MCU[1] + 8), (420, VCA[1] - 8), (VCA[0] - 62, VCA[1] - 8)],
        [(WDOG[0] + 24, WDOG[1]), (OPA[0] - 42, WDOG[1]), (OPA[0] - 42, OPA[1] + 12)],
    ],
    parts=parts,
    tape=[(724, 544, 262, 46, 0.8, 89), (REG[0] + 10, REG[1] + 30, 84, 24, -4.0, 18)],
    on_tape=on_tape,
    wires=[
        ((DAC[0] - 30, DAC[1] + 22), (690, 160), (770, 160), (DAC[0] + 26, DAC[1] + 22), (226, 60, 60)),   # BIT ROT: data lines lifted
        ((LEAK[0] + 8, LEAK[1] + 6), (380, 290), (480, 330), (VCA[0] - 30, VCA[1] + 10), (240, 200, 40)),  # BLEED: CV into audio
        ((OPA[0] + 30, OPA[1] - 16), (690, 260), (700, 230), (MCU[0] + 60, MCU[1] + 24), (236, 236, 236)),   # X-FM: EXP back to rate
    ],
    leads=[],
    glue=[(XTP[0], XTP[1] + 2, 30, 24), (LEAK[0], LEAK[1], 24, 20)],
    kapton=[(DAC[0] + 30, DAC[1] + 34, 56, 14, 6, 21)],
    notes=[
        (640, 40, "low bits lifted", 19, -2),
        (780, 196, "clock drifts", 19, 3),
        (334, 256, "cv leaks in", 19, 3),
        (330, 380, "rail starved", 19, -3),
        (400, 486, "watchdog pulled", 19, -2),
        (800, 140, "exp into rate", 19, 2),
        (616, 500, "clock jumpers", 19, -3, bb.PAINT_RED),
        (866, 566, "ride the tide", 20, -5),
    ],
    arrows=[[(904, 578), (926, 568), (950, 556)]],
    skulls=[(1150, 120, 10)],
    stars=[(372, 52), (944, 440)],
    tag=(856, 330),
    legend=(360, 570),
)
