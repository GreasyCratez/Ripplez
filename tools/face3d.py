"""Ripplez's PEDAL and MORE pages as stomp3d scenes, in flat page positions: a brushed-silver pedal printed in deep blue
and its deep-water deck. make_skin.py --scene exports them, tools/stomp3d/bake.py bakes tools/chassis/ (and chassis_more/).
The pedal's layout (six silver knobs in two rows, the second shifted right, a small key at the top right, two footswitches
with their lamps) follows the pedal it is a study of; lettering, pond skater and its trail are our own.
MIT, (c) 2026 GreasyCratez.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import art      # noqa: E402
import gc_mark  # noqa: E402
import skin     # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
BOLD = os.path.join(HERE, "fonts", "TitilliumWeb-Bold.ttf")

SILVER, INK, DECK_COL = (214, 216, 221), (10, 22, 74), (30, 46, 76)
SKY, BONE, RULE = (170, 204, 244), (236, 240, 248), (84, 112, 158)
GLASS = (6, 11, 22)
PILL, PILL_INK = (214, 228, 248), (16, 30, 70)

PEDAL = (22, 40, 508, 548)
ROW1, ROW2 = 111, 243
TOP = (("Mix", 119, ROW1), ("Taps", 246, ROW1), ("Length", 373, ROW1), ("Feedback", 179, ROW2), ("Spread", 306, ROW2), ("Taper", 439, ROW2))
SYNC = (461, 111)
FOOT_X, FOOT_Y, FOOT_D, LED_Y = (124, 428), 506, 66, 405
LEDS = dict(Engage=(124, LED_Y), Freeze=(428, LED_Y))
KNOB = 60

DECK = (546, 14, 716, 600)
COLS = (662, 898, 1134)
RULES = (780, 1016)
MORE_COLS, MORE_RULES = (262, 640, 1018), (451, 829)
ROWS = (215, 321, 427, 533)
HEAD_Y = 150
DECK_KNOB = 54
KX, VX = -56, 40
WIN_W, WIN_H = 106, 29
DIAL = (566, 30, 676, 92)
WHERE, LOUD = (584, 56, 306, 56), (918, 56, 306, 56)      # the two little pictures: when the taps sit, how loud they are


def styles():
    silver = dict(shape="spun", skirt=(176, 179, 186), cap_color=(202, 205, 212), metal=.95, rough=.34, flutes=64, cuts=7)
    return {"case": dict(silver, height=.27), "deck": dict(silver, height=.24)}


def _pedal(sc):
    pr = sc.print
    d = pr.d
    clean = dict(track=1.0, bold=.25)
    for name, x, y in TOP:
        d.ellipse([x - 40, y - 40, x + 40, y + 40], outline=INK + (130,), width=2)
        pr.text((x, y + 55), name.upper(), SEMI, 21, INK, **clean)
    pr.text((SYNC[0], SYNC[1] + 45), "CLOCK", SEMI, 18, INK, **clean)
    pr.text((276, 350), "RIPPLEZ", BOLD, 54, INK, track=3.0, wide=True)
    art.trail(d, 226, 446, 86, INK + (255,), count=5, spread=24)
    art.skater(d, 306, 446, 1.0, INK + (255,), 2.6)
    # dots that fade where the original keeps its preset lamps: one impulse and its echoes
    for k in range(5):
        r = 7.5 - 1.25 * k
        d.ellipse([74 - r, 214 + 19 * k - r, 74 + r, 214 + 19 * k + r], fill=INK + (255 - 34 * k,))
    pr.text((74, 312), "64 TAPS", SEMI, 18, INK, track=.4, bold=.2)
    for t, x in (("ON / OFF", FOOT_X[0]), ("FREEZE", FOOT_X[1])):
        pr.text((x, 564), t, SEMI, 20, INK, **clean)
    pr.mark(gc_mark, 276, 558, 76, INK)


def _dial(sc):
    pr = sc.print
    d = pr.d
    x, y, w, h = DIAL
    d.rounded_rectangle([x, y, x + w, y + h], radius=9, fill=GLASS + (255,))
    for (bx, by, bw, bh), t in ((WHERE, "WHEN THEY SOUND"), (LOUD, "HOW LOUD")):
        pr.text((bx + bw / 2, 44), t, SEMI, 18, SKY, track=1.6)
    d.line([(904, 40), (904, 112)], fill=(46, 66, 102, 255), width=1)


def _deck(sc, widgets, heads, rules=RULES, cols=COLS):
    pr = sc.print
    for x, t in zip(cols, heads):
        pr.text((x, HEAD_Y), t, BOLD, 20, SKY, track=2.6)
    for x in rules:
        pr.d.line([(x, HEAD_Y - 8), (x, 592)], fill=RULE, width=1.2)
    for c in widgets:
        if c.get("label"):
            pr.text(c["label_at"], c["label"], BOLD, 19, BONE, track=.8)


def _scene(slabs, widgets):
    return stomp3d.Scene(slabs=slabs, styles=styles(), camera=dict(zoom=.985, sy=-.010))


def build(widgets):
    sc = _scene([dict(id="pedal", rect=list(PEDAL), height=.92, radius=20, color=SILVER, finish="brushed", bevel=.07, collars=()),
                 dict(id="deck", rect=list(DECK), height=.40, radius=16, color=DECK_COL, finish="powder", bevel=.07)], widgets)
    _pedal(sc)
    _deck(sc, widgets, ("TAPS", "CHOP", "OUT"))
    _dial(sc)
    x, y, w, h = DIAL
    sc.screen(x + w / 2, y + h / 2, w, h, (150, 154, 162), bezel=5, height=.05, metal=.9, rough=.35, radius=9)
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(120, 146, 188), key=(52, 70, 104))
    return sc


def build_more(widgets):
    sc = _scene([dict(id="more", rect=[24, 22, 1232, 590], height=.40, radius=18, color=DECK_COL, finish="powder", bevel=.07)], widgets)
    pr = sc.print
    pr.text((160, 66), "RIPPLEZ", BOLD, 40, BONE, track=2.8, wide=True)
    art.trail(pr.d, 880, 66, 560, SKY + (255,), count=14, spread=22)
    art.skater(pr.d, 962, 66, .72, BONE + (255,), 2.8)
    pr.mark(gc_mark, 1196, 66, 78, BONE)
    _deck(sc, widgets, ("SHAPE", "PLAY", "BYPASS"), rules=MORE_RULES, cols=MORE_COLS)
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(120, 146, 188), key=(52, 70, 104))
    return sc
