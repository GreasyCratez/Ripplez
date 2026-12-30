"""bent_spec.py - Ripplez's BENT page: what goes on its board (drawn by tools/bent_board.py, the family's shared board;
this file only says what is on this plugin's board).

The board is the pedal's workings: the memory, the chopper, the smear chips. The bends:
  SHUFFLE     levels and sides land on the wrong taps   STUCK CHOP  the chopper's clock sticks and stutters
  DRAG        the clock drags: tap times lurch          JAM         the smear jams and rings
  MISSING     taps drop out                             INVERT      the loop and every other tap turn over
  STARVE      the supply sags                           BEND        the toggle that switches all of it in
Brushed-steel solder mask, deep blue print, a pond skater in the copper, REV GC-194.

Q-Links in COLUMNS; bent_board.py stays byte-identical to the family's master (layout registered at run time).
MIT, (c) 2026 GreasyCratez.
"""
from PIL import Image, ImageDraw

import bent_board as bb

bb.MASKS["brushsteel"] = dict(sub=(150, 156, 164), pour=(178, 184, 192), hi=(196, 202, 210), hi2=(140, 150, 170), hatch=(158, 166, 178),
                              panel=(20, 36, 92), line=(18, 32, 86), dim=(36, 54, 108), edge=(92, 100, 116), bevel=(228, 232, 238))

_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "pondskater":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731
    oval = lambda cx, cy, rx, ry, fill=255: d.ellipse([at(cx - rx, cy - ry), at(cx + rx, cy + ry)], fill=fill)  # noqa: E731
    line = lambda pts, wd: d.line([at(*p) for p in pts], fill=255, width=int(bb.P(wd * s)), joint="curve")  # noqa: E731
    oval(70, 74, 13, 46)                                                         # body, head up
    oval(70, 24, 13, 13)
    for side in (-1, 1):
        line([(70 + 8 * side, 16), (70 + 20 * side, 0), (70 + 30 * side, 0)], 2.5)                      # feelers
        line([(70 + 10 * side, 40), (70 + 32 * side, 30), (70 + 38 * side, 10)], 3.5)                   # front legs
        line([(70 + 11 * side, 62), (70 + 62 * side, 40), (70 + 84 * side, 4)], 3.5)                    # rowing legs
        line([(70 + 11 * side, 84), (70 + 58 * side, 106), (70 + 72 * side, 148)], 3.5)                 # hind legs
        oval(70 + 84 * side, 6, 10, 6)
        oval(70 + 72 * side, 148, 10, 6)
        oval(70 + 6 * side, 20, 3.5, 3.5, 0)
    d.line([at(58, 58), at(82, 58)], fill=0, width=int(bb.P(3)))
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout -----------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    """The two Q-Link banks as columns, top to bottom (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts -----------------------------------------------------------------------------------------------------
def parts(d, lyr):
    _ = lyr
    ink = (18, 32, 86, 255)
    d.rounded_rectangle([bb.P(486), bb.P(556), bb.P(954), bb.P(587)], radius=bb.P(10), fill=(20, 36, 92, 255))   # a dark plate under the white rev line
    for i, t in enumerate(("1", "2", "3", "4")):                                   # the memory
        bb.dip(d, 500 + 92 * i, 116, 8, 66, 40, ("RAM", t), socket=False, print_size=13)
    for xy, t in (((640, 162), "64 TAPS, ONE POND"), ((452, 74), "taps move house"), ((494, 512), "stutters!"), ((800, 512), "rings"), ((862, 290), "sagging")):
        bb.silk_text(d, xy, t, 17, fill=ink, bold=True, anchor="mm")
    for k in range(14):                                                            # one hit and its echoes, getting smaller
        r = 8 - .45 * k
        d.ellipse([bb.P(456 + 29 * k - r), bb.P(208 - r), bb.P(456 + 29 * k + r), bb.P(208 + r)], fill=ink)
    bb.dip(d, 494, 470, 8, 80, 34, ("CHOP",), socket=False, print_size=13)
    bb.dip(d, 800, 470, 8, 80, 34, ("SMEAR",), socket=False, print_size=13)
    bb.trimpot(d, 806, 260, 28, 65)
    bb.ceramic(d, 472, 300, 13, "1n")
    bb.glass_diode(d, 470, 380, (206, 110, 44), (30, 30, 30))
    bb.film_box(d, 788, 350, 50, 26, "LOOP")


SPEC = dict(
    mask="brushsteel",
    title="RIPPLEZ",
    rev="REV GC-194",
    mascot=("pondskater", 570, 262, 1.0),
    seed=194,
    top=[
        dict(kind="knob", param="Shuffle", name="Shuffle", pad_dx=LPAD, to=(470, 116), path=[lpad(0), (384, lpad(0)[1]), (384, 132), (400, 116), (470, 116)]),
        dict(kind="knob", param="Stuck Chop", name="Stuck Chop", pad_dx=LPAD, to=(452, 470), path=[lpad(1), (366, lpad(1)[1]), (366, 450), (386, 470), (452, 470)]),
        dict(kind="knob", param="Drag", name="Drag", pad_dx=LPAD, to=(459, 300), path=[lpad(2), (366, lpad(2)[1]), (402, 300), (459, 300)]),
        dict(kind="knob", param="Jam", name="Jam", pad_dx=LPAD, to=(452, 380), path=[lpad(3), (366, lpad(3)[1]), (400, 380), (452, 380)]),
    ],
    bottom=[
        dict(kind="knob", param="Missing", name="Missing", pad_dx=RPAD, to=(806, 246), path=[rpad(0), (906, rpad(0)[1]), (906, 230), (890, 246), (806, 246)]),
        dict(kind="knob", param="Invert", name="Invert", pad_dx=RPAD, to=(813, 350), path=[rpad(1), (920, rpad(1)[1]), (920, 334), (904, 350), (813, 350)]),
        dict(kind="knob", param="Starve", name="Starve", pad_dx=RPAD, to=(838, 470), path=[rpad(2), (936, rpad(2)[1]), (936, 454), (920, 470), (838, 470)]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(532, 116), (560, 116)], [(624, 116), (652, 116)], [(716, 116), (744, 116)],
        [(534, 470), (760, 470)],
        [(486, 300), (540, 300), (560, 320)],
        [(792, 260), (760, 260), (730, 290)],
        [(762, 350), (720, 350)],
    ],
    vias=[(560, 320), (730, 290)],
    parts=parts,
    tape=[],
    wires=[((494, 500), (620, 540), (720, 420), (788, 366), (40, 74, 168))],
    leads=[],
    glue=[],
    kapton=[],
    sticker=(706, 50, 5),
    notes=[],
    arrows=[],
    skulls=[(650, 514, 11)],
    stars=[(560, 52), (930, 560)],
    tag=(744, 512),
    legend=(574, 566),
)

PRODUCT = "Ripplez"
TABS = ["PEDAL", "MORE", "BENT"]
ACTIVE = 2
DEMO = {"Shuffle": (0.35, "35 %"), "Stuck Chop": (0.5, "50 %"), "Drag": (0.15, "15 %"), "Jam": (0.0, "0 %"),
        "Missing": (0.6, "60 %"), "Invert": (0.45, "45 %"), "Starve": (0.2, "20 %"), "Bend": (1, "")}
