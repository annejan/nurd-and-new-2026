# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""Makes those who move in the story: eight nurds, the front door's leaf, a
loose bottle of mate, the space's cat, a bowl of oliebollen, a bottle of
bubbly and a milk churn for carbide, from tubes, balls and boxes, each part stiff on one bone.

    python3 tools/space/crew.py data/story/crew.bin [texture.png]

Nobody here is a portrait of anybody. Axes as in the demo: x to its right,
y up, z forwards; metres. src/crew.c moves the bones, src/moves.c says how.
Layout (little endian): "PCC3", u32 meshes, texture w, h, texture's offset;
per mesh: name[12], u32 bones, nv, nt, offsets of bones, vertices, triangles.
bone: i32 parent, f32 x, y, z from the parent. vertex: f32 x, y, z from its
bone, i8 normal[3], u8 bone, u16 u, v in texels. Five meshes each, fine to
coarse; the last one only throws the shadow.

A limb hangs straight down from its joint, and a bone without vertices marks
a place (the hand, the door's handle): src/moves.c reaches with these.
"""

import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import places  # noqa: E402

W, H = 512, 256
TEX = np.zeros((H, W, 3), np.float32)
rng = np.random.default_rng(3)
cells, cursor = {}, [0, 0, 0]


def cell(name, w, h, fn, edge=0, fine=1, at=None):
    """A rectangle of the texture, painted by fn(u, v) -> rgb. edge: so many
    texels round it repeat the picture's border, for what reads past it: the
    small levels, the dither, a surface near the eye. fine: points a texel,
    across and down, for soft edges. at: its place, for what came later and
    fills a hole: the others stay where they are."""
    if at is None and cursor[0] + w > W:
        cursor[0], cursor[1] = 0, cursor[1] + cursor[2]
        cursor[2] = 0
    x, y = at or cursor[:2]
    if at is None:
        cursor[0] += w
        cursor[2] = max(cursor[2], h)
    assert y + h <= H, "the texture is full"
    assert not TEX[y:y + h, x:x + w].any(), "another cell is there"
    mid = lambda n: np.clip(((np.arange(n * fine) + 0.5) / fine - edge) / (n - 2 * edge), 0.5 / n / fine, 1 - 0.5 / n / fine)
    u, v = np.meshgrid(mid(w), mid(h))
    c = np.empty((h * fine, w * fine, 3), np.float32)
    c[:] = fn(u, v)
    c = c.reshape(h, fine, w, fine, 3).mean((1, 3))
    TEX[y:y + h, x:x + w] = np.clip(c, 0, 1)
    cells[name] = (x, y, w, h)


def rgb(h):
    return np.array([int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)], np.float32)


def plain(h, noise=0.05):
    return lambda u, v: rgb(h) * (1 + noise * (rng.random(u.shape)[..., None] - 0.5) * 2)


def mix(a, b, m):
    m = np.asarray(m, np.float32)
    return a * (1 - m[..., None]) + b * m[..., None]


def stripes(a, b, n=5):
    return lambda u, v: mix(np.broadcast_to(rgb(a), (*u.shape, 3)), rgb(b), ((v * n) % 1 < 0.5))


# Small pictures for a chest: our own, eight by eight
PRINTS = {
    "robot": ".#....#. ..####.. .#.##.#. .######. .#....#. .######. ..#..#.. .##..##.",
    "heart": "........ .##..##. ######## ######## .######. ..####.. ...##... ........",
    "bars": "......#. ..#...#. ..#.#.#. #.#.#.#. #.#.###. #####.## ######## ........",
    "bolt": "....##.. ...##... ..##.... .######. ....##.. ...##... ..##.... .#......",
    "ok": "........ .##.#..# #..##.#. #..###.. #..##.#. .##.#..# ........ ........",
}


def stamp(c, u, v, name, colour, at=(0.5, 0.34), size=(0.14, 0.17)):
    rows = PRINTS[name].split()
    x = np.floor((u - at[0] + size[0]) / (2 * size[0]) * 8).astype(int)
    y = np.floor((v - at[1] + size[1]) / (2 * size[1]) * 8).astype(int)
    ok = (x >= 0) & (x < 8) & (y >= 0) & (y < 8)
    bits = np.array([[ch == "#" for ch in r] for r in rows])
    return mix(c, rgb(colour), ok & bits[np.clip(y, 0, 7), np.clip(x, 0, 7)])


def hoodie(base, mark, chest=None):
    """A hoodie: a pocket and a zip in front (u 0.5), a ring on the back (u 0)."""
    def f(u, v):
        c = plain(base, 0.04)(u, v)
        c = mix(c, rgb(base) * 0.72, (np.abs(u - 0.5) < 0.17) & (np.abs(v - 0.72) < 0.10))
        c = mix(c, rgb(base) * 1.5 + 0.12, np.abs(u - 0.5) < 0.012)
        for s in (-1, 1):  # the cords
            c = mix(c, rgb("f4efe6"), (np.abs(u - 0.5 - s * 0.045) < 0.011) & (v > 0.06) & (v < 0.30))
        b = np.minimum(u, 1 - u) / 0.15
        y = (v - 0.42) / 0.2
        c = mix(c, rgb(mark), (np.hypot(b, y) < 1) & (np.hypot(b, y) > 0.62))
        c = mix(c, rgb(base) * 0.8, v > 0.93)  # the hem
        return stamp(c, u, v, chest, mark, (0.36, 0.36), (0.07, 0.09)) if chest else c
    return f


def tee(base, mark, chest):
    def f(u, v):
        c = plain(base, 0.04)(u, v)
        c = mix(c, rgb(base) * 0.8, (v < 0.07) | (v > 0.94))
        return stamp(c, u, v, chest, mark)
    return f


def coat(base, trim):
    """A winter coat: quilted, a zip, two pockets with flaps."""
    def f(u, v):
        c = plain(base, 0.04)(u, v)
        c = c * (0.88 + 0.12 * np.abs(np.sin(v * np.pi * 5.5)))[..., None]
        c = mix(c, rgb(trim), np.abs(u - 0.5) < 0.016)
        for s in (-1, 1):
            c = mix(c, rgb(base) * 0.66, (np.abs(u - 0.5 - s * 0.15) < 0.075) & (np.abs(v - 0.76) < 0.022))
        return mix(c, rgb(base) * 0.75, v > 0.955)
    return f


FRONT = 0.8  # the part of a face's cell that the front half of the head gets


def round_head(f):
    """Where on the cell a way round the head is: f 0 and 1 are the back, 0.5
    the nose. The front half has most of the texels."""
    back = (1 - FRONT) / 2
    return np.interp(f, (0, 0.25, 0.75, 1), (0, back, 1 - back, 1))


def face(skin, brow, beard=None, glasses=None, mouth="grin"):
    """Eyes, brows and a mouth that are seen from 4 m: no line is thinner
    than two texels, the brows are high and round, the mouth's corners up."""
    def f(u, v):
        c = np.empty((*u.shape, 3), np.float32)
        c[:] = rgb(skin)
        back = (1 - FRONT) / 2
        x = (np.interp(u, (0, back, 1 - back, 1), (0, 0.25, 0.75, 1)) - 0.5) * 2 * np.pi * 0.15  # metres on the head, from the nose
        y = (v - 0.5) * 0.35  # down from its middle
        a = np.abs(x)
        c = mix(c, rgb("e8604a"), np.clip(1 - np.hypot((a - 0.098) / 0.050, (y - 0.046) / 0.034), 0, 1) * 0.6)
        if beard:
            c = mix(c, rgb(beard), (y > 0.026 + 0.36 * np.maximum(0, 0.075 - a)) & (a < 0.21))
        c = mix(c, rgb("ffffff"), np.hypot((a - 0.054) / 0.031, y / 0.037) < 1)
        c = mix(c, rgb("14100e"), np.hypot((a - 0.050) / 0.020, (y - 0.002) / 0.027) < 1)
        c = mix(c, rgb("ffffff"), np.hypot((x - 0.054 * np.sign(x) + 0.005) / 0.008, (y + 0.011) / 0.009) < 1)
        c = mix(c, rgb(brow), (np.abs(a - 0.056) < 0.032) & (np.abs(y + 0.066 - 12 * (a - 0.056) ** 2) < 0.0085))
        lip = 0.066 - 6 * x * x  # the mouth's upper edge: its corners are up
        if mouth == "grin":
            w = 0.052
            down = 0.040 * np.sqrt(np.clip(1 - (x / w) ** 2, 0, 1))
            c = mix(c, rgb("7a1f22"), (a < w) & (y > lip) & (y < lip + down))
            c = mix(c, rgb("ffffff"), (a < w * 0.82) & (y > lip + 0.002) & (y < lip + np.minimum(0.014, down)))
        else:  # "smile": closed
            c = mix(c, rgb("7a1f22"), (a < 0.052) & (np.abs(y - lip - 0.016) < 0.0085))
        if glasses:
            e = np.hypot((a - 0.056) / 0.047, y / 0.044)
            c = mix(c, rgb("ffffff"), (e < 0.8) * 0.18)
            c = mix(c, rgb(glasses), (e > 0.74) & (e < 1.0))
            c = mix(c, rgb(glasses), (a > 0.100) & (a < 0.26) & (np.abs(y + 0.004) < 0.007))
            c = mix(c, rgb(glasses), (a < 0.014) & (np.abs(y + 0.004) < 0.007))
        return c
    return f


def frosted(u, v):
    """The door's pane from the street: frosted, the hall's lamp behind it. No
    actor has a light of its own: it is painted as bright as it must look, and
    warm, because the light of the street is blue."""
    c = np.empty((*u.shape, 3), np.float32)
    c[:] = rgb("f0d08c")
    c = mix(c, rgb("ffe6a4"), np.clip(1.15 - np.hypot((u - 0.5) / 0.75, (v - 0.30) / 0.62), 0, 1))  # the lamp
    c = mix(c, rgb("c8aa74"), 0.55 * np.clip((v - 0.62) / 0.38, 0, 1))  # darker low down
    c = c * (0.985 + 0.015 * np.sin(u * 37 + 2 * np.sin(v * 23)))[..., None]
    edge = np.minimum(np.minimum(u, 1 - u) * 40, np.minimum(v, 1 - v) * 64)
    return c * np.where(edge < 1.5, 0.62, np.where(edge < 3, 0.88, 1))[..., None]


def boards(base, n=6):
    """Dark boards, one over the other, a black gap between two."""
    def f(u, v):
        y = (v * n) % 1
        c = np.empty((*u.shape, 3), np.float32)
        c[:] = rgb(base)
        c = c * np.where(np.floor(v * n) % 2 < 1, 1.0, 0.82)[..., None]
        c = mix(c, rgb(base) * 1.7, y < 0.14)  # the upper edge takes some light
        return mix(c, rgb("040806"), y > 0.86)
    return f


def bottle_paint(u, v):
    c = plain("5a2c0c", 0.04)(u, v)
    c = mix(c, rgb("2456b8"), (v > 0.42) & (v < 0.86))
    c = mix(c, rgb("f4f0e2"), (v > 0.54) & (v < 0.70))
    return mix(c, rgb("e0b040"), v < 0.07)


def pack_paint(u, v):  # u 0 is what the street sees
    b = np.minimum(u, 1 - u)
    c = plain("17807c", 0.05)(u, v)
    c = mix(c, rgb("0e5a58"), (b < 0.2) & (v > 0.48) & (v < 0.86))
    c = mix(c, rgb("e8eef0"), (b < 0.26) & (np.abs(v - 0.44) < 0.035))
    return c


def hat_paint(a, b):
    return lambda u, v: mix(np.broadcast_to(rgb(a), (*u.shape, 3)), rgb(b), ((u * 3 + v * 2.5) % 1 < 0.5))


FACES = [  # skin, brow, the rest
    ("f0b890", "6a3d1c", dict()),
    ("d99a6c", "2a1a12", dict()),
    ("8a5a3c", "1a100c", dict()),
    ("f2c0a0", "a04a1c", dict(glasses="20181c")),
    ("f0b890", "4a2c14", dict(beard="5a3418")),
    ("f4c8a4", "a87c20", dict(glasses="101014", mouth="smile")),
    ("a8703c", "1a100c", dict()),
    ("f0b890", "1c50b0", dict()),
]
for i, (skin_, brow_, k_) in enumerate(FACES):
    cell("f%d" % i, 64, 64, face(skin_, brow_, **k_), edge=2, fine=4)
FACE_CELLS = {"f%d" % i for i in range(len(FACES))}
cell("coat", 64, 64, coat("e8ac18", "3a2a1c"))
cell("green", 64, 64, hoodie("3aa040", "f4f0d0"))
cell("purple", 64, 64, tee("8a46d0", "f4f0ff", "bars"))
cell("pink", 64, 64, tee("ea5a98", "fff4c0", "heart"))
cell("slate", 64, 64, hoodie("3a4058", "ffd020", "robot"))
cell("red", 64, 64, hoodie("d0342c", "f4efe6", "bolt"))
cell("teal", 64, 64, hoodie("14a8a0", "fff2a0", "ok"))
cell("breton", 64, 64, stripes("f4efe6", "1c2a6a", 7))
DOOR_EDGE = 6  # the door is seen from 1 m
cell("pane", 40 + 2 * DOOR_EDGE, 64 + 2 * DOOR_EDGE, frosted, DOOR_EDGE)
cell("boards", 24 + 2 * DOOR_EDGE, 64 + 2 * DOOR_EDGE, boards("142c20"), DOOR_EDGE)
cell("pack", 32, 32, pack_paint)
cell("scarf", 32, 32, stripes("d82c28", "f4efe6", 5))
cell("mate", 16, 32, bottle_paint)
HATS = [("ff3a6a", "ffe040"), ("30c0f0", "f4f4f4"), ("ffd020", "e03030"), ("60e060", "8040e0"), ("ff8020", "2060e0"), ("f060d0", "40e0c0"), ("f4f4f4", "e03030"), ("40e060", "ffe040")]
for i, (a_, b_) in enumerate(HATS):
    cell("hat%d" % i, 16, 16, hat_paint(a_, b_))
PLAIN = dict(denim="3a5078", dark="26242c", khaki="8a7648", ash="6a6e7a", plum="6a3a7a", brown="5a3820", hairbrown="6a4424", blond="e8c860", ginger="d05c1c",
             black="17151a", white="f4efe6", blue="2a60d0", hairblue="2aa8f0", yellow="f0c020", orange="f08020", lime="88d028", cyan="28c0e0", rose="f070a8",
             metal="c8ccd4", brass="b89238", door="10261a", beanie="e03a30", roll="8040c0", strap="2a2622", grey="90909c",
             c_coat="e8ac18", c_green="3aa040", c_purple="8a46d0", c_pink="ea5a98", c_slate="3a4058", c_red="d0342c", c_teal="14a8a0", c_breton="f4efe6")
for n_, c_ in PLAIN.items():
    cell(n_, 16, 16, plain(c_, 0.05))
for i, (skin_, _, _) in enumerate(FACES):
    cell("s%d" % i, 16, 16, plain(skin_, 0.02))
    cell("lid%d" % i, 16, 16, lambda u, v, c=skin_: mix(plain(c, 0.02)(u, v) * 0.93, rgb("3a2418"), v > 0.72))
cell("pane_in", 16, 16, plain("6e7c78", 0.02))  # the same pane from the hall: the night behind it


# The cat, in the hole under the hats. Not quite black: what is black has no shape
FUR, FUR_LIGHT, CAT_WHITE, CAT_EYE = "35333f", "45424f", "f4efe6", "d2ee3a"
CAT_HEAD = (.068, .054, .056)  # half of its size


def cat_face(u, v):
    """Large eyes: from 8 m they are two lights, and all there is to see."""
    c = plain(FUR, 0.05)(u, v)
    back = (1 - FRONT) / 2
    x = (np.interp(u, (0, back, 1 - back, 1), (0, 0.25, 0.75, 1)) - 0.5) * 2 * np.pi * CAT_HEAD[0]  # metres from the nose
    y = (v - 0.5) * np.pi * 0.055  # down from its middle
    a = np.abs(x)
    c = mix(c, rgb(FUR_LIGHT), np.clip(1.3 - np.hypot((a - .030) / .026, (y + .002) / .026), 0, 1) * .8)
    e = np.hypot((a - .031) / .0230, (y + .002 + .25 * (a - .031)) / .0212)  # its outer corner is the higher one
    c = mix(c, rgb("0c0a10"), e < 1.0)
    c = mix(c, rgb(CAT_EYE), e < .92)
    c = mix(c, rgb("9ccc24"), (e < .92) & (y > .006))
    c = mix(c, rgb("08070a"), np.hypot((a - .029) / .0070, (y + .002) / .0165) < 1)
    c = mix(c, rgb("ffffff"), np.hypot((x - .030 * np.sign(x) + .005) / .0042, (y + .009) / .0042) < 1)
    for k in (-1, 1):  # whiskers
        c = mix(c, rgb("a8a4b4"), (a > .030) & (a < .078) & (np.abs(y - .026 - k * .0045 - k * .13 * (a - .030)) < .0011))
    return c


def cat_muzzle(u, v):
    c = plain(FUR_LIGHT, 0.04)(u, v)
    x, y = (u - .5), v - .5
    c = mix(c, rgb("141218"), (np.abs(x) < .016) & (y > .02) | (np.abs(y - .22 + 2.6 * np.abs(np.abs(x) - .11)) < .05) & (np.abs(x) < .2))
    return mix(c, rgb("f08a98"), (y < .04) & (np.abs(x) < .10 - .25 * np.maximum(0, y + .12)) & (y > -.30))


def cat_chest(u, v):  # a white bib in front, wide at the neck
    c = plain(FUR, 0.05)(u, v)
    a = np.abs(u - .5)
    return mix(c, rgb(CAT_WHITE), a < np.interp(v, (0, .25, .5, .8, .92), (.22, .19, .13, .07, 0)) + .012 * np.sin(v * 60))


def cat_ear(u, v):
    return mix(plain(FUR, 0.05)(u, v), rgb("e08c98"), np.abs(u - .5) < .17 * np.clip((v - .12) / .5, 0, 1))


def cat_lid(u, v):  # an eye that is shut: a pale bow on the fur, its ends up
    return mix(plain(FUR, 0.04)(u, v), rgb("b4b090"), (np.abs(v - .87 + 1.1 * (u - .5) ** 2) < .06) & (np.abs(u - .5) < .37))


cell("cat_face", 96, 56, cat_face, edge=2, fine=4, at=(168, 144))
cell("cat_chest", 48, 56, cat_chest, edge=2, fine=3, at=(264, 144))
cell("cat_muzzle", 32, 24, cat_muzzle, edge=2, fine=4, at=(312, 144))
cell("cat_lid", 24, 24, cat_lid, edge=2, fine=4, at=(344, 144))
cell("cat_ear", 24, 24, cat_ear, edge=2, fine=4, at=(368, 144))
cell("cat_fur", 16, 16, plain(FUR, 0.05), at=(312, 168))
cell("cat_white", 16, 16, plain(CAT_WHITE, 0.03), at=(328, 168))
FACE_CELLS.add("cat_face")


# New Year's Eve, the Dutch way: oliebollen, a bottle of bubbly, a churn for carbide. In the
# strip under all the rest, so that nothing else moves


def oliebol(u, v):
    """Dark golden and lumpy, a few raisins, powdered sugar on top (v 0 is the top)."""
    c = plain("b06a24", 0.10)(u, v)
    c = c * (0.86 + 0.14 * np.sin(u * 2 * np.pi * 3 + np.sin(v * 9) * 2) * np.sin(v * 7 + u * 5))[..., None]  # the lumps
    c = mix(c, rgb("5e3010"), np.clip((v - 0.72) / 0.28, 0, 1) * 0.6)  # darker underneath
    for k in range(9):  # raisins: the same nine round each ball, which nobody counts
        cu, cv = rng.random(), 0.25 + 0.6 * rng.random()
        du = np.minimum(np.abs(u - cu), 1 - np.abs(u - cu))
        c = mix(c, rgb("2a120c"), np.hypot(du / 0.045, (v - cv) / 0.07) < 1)
    sugar = np.clip((0.42 - v) / 0.22, 0, 1) * (rng.random(u.shape) > 0.35)
    return mix(c, rgb("f6f2ea"), sugar * 0.9)


def bowl_paint(u, v):
    """Blue enamel, a white rim; the top (v 0) is the paper napkin the bollen lie on."""
    c = plain("2858a8", 0.04)(u, v)
    c = mix(c, rgb("f4f0e6"), (v > 0.30) & (v < 0.40))  # the rim
    c = mix(c, rgb("183c78"), v > 0.92)  # its foot
    return mix(c, rgb("ece4d0") * (0.9 + 0.1 * np.sin(u * 60)[..., None]), v < 0.30)


def bubbly_paint(u, v):
    """Dark green glass, gold foil over the neck, a cream label; v 0 is the cork's end."""
    c = plain("1e5a2c", 0.04)(u, v)
    c = mix(c, rgb("5aa86a"), np.clip(1 - np.abs(u - 0.38) / 0.05, 0, 1) * 0.8)  # the shine
    c = mix(c, rgb("d8b040") * (0.85 + 0.15 * np.sin(u * 90 + v * 30))[..., None], v < 0.26)
    c = mix(c, rgb("f2e8c8"), (v > 0.56) & (v < 0.84) & (np.abs(u - 0.5) < 0.30))
    c = mix(c, rgb("c09030"), (np.abs(v - 0.62) < 0.02) & (np.abs(u - 0.5) < 0.30))
    return mix(c, rgb("8a1c24"), (np.abs(v - 0.72) < 0.05) & (np.abs(u - 0.5) < 0.08))  # a seal of its own


def churn_paint(u, v):
    """Old galvanised steel: rings at the base and the shoulder, streaks, a little rust. v 0 is the mouth."""
    c = plain("aeb4bc", 0.06)(u, v)
    c = c * (0.92 + 0.08 * np.sin(u * 2 * np.pi * 9))[..., None]
    c = mix(c, rgb("6c727c"), (np.abs(v - 0.96) < 0.03) | (np.abs(v - 0.40) < 0.02) | (v < 0.06))
    c = mix(c, rgb("7c5236"), (rng.random(u.shape) > 0.985) * 0.7)
    return mix(c, rgb("d8dce2"), np.clip(1 - np.abs(u - 0.30) / 0.04, 0, 1) * 0.5)


def ball_paint(u, v):  # red, a white band round it
    c = plain("d8302a", 0.04)(u, v)
    return mix(c, rgb("f4efe6"), np.abs(v - 0.5) < 0.09)


cell("oliebol", 48, 24, oliebol, edge=2, fine=2, at=(80, 224))
cell("bowl", 32, 24, bowl_paint, edge=2, at=(128, 224))
cell("bubbly", 32, 32, bubbly_paint, edge=2, fine=2, at=(160, 224))
cell("cork", 16, 16, plain("c8a070", 0.06), at=(192, 224))
cell("churn", 64, 32, churn_paint, edge=2, fine=2, at=(208, 224))
cell("ball", 32, 32, ball_paint, edge=2, fine=2, at=(272, 224))
print("texture used to row", cursor[1] + cursor[2])

# ---------------------------------------------------------------- bodies


class Body:
    def __init__(self, name, q=1.0, size=1.0):
        self.name, self.q, self.size = name, q, size
        self.bones, self.at = [], []
        self.names = {}
        self.fix = {}  # a bone: (the middle, the factor) its parts are sized round
        self.v, self.n, self.b, self.uv, self.t = [], [], [], [], []

    def place(self, bone, p):
        p = np.array(p[:3], np.float32)
        if bone in self.fix:
            o, f = self.fix[bone]
            p = o + (p - o) * f
        return p * self.size

    def wide(self, bone, r):
        return r * self.size * (self.fix[bone][1] if bone in self.fix else 1)

    def bone(self, name, parent, p, like=None):
        if like:
            self.fix[name] = self.fix[like]
        self.names[name] = len(self.bones)
        pi = self.names[parent] if parent else -1
        p = self.place(name, p)
        self.bones.append((pi, p - (self.at[pi] if parent else 0)))
        self.at.append(p)

    def tube(self, bone, path, cellname, segs=8, cap=2, side=(1, 0, 0)):
        """path: (x, y, z, rx[, ry]) per ring; round at both ends when cap. side:
        where the ring's rx points. u 0.5 is at the front (+z) of an upright tube."""
        round_ = segs
        segs = max(4, int(round(segs * self.q)))
        cap = max(1, int(round(cap * self.q))) if cap else 0
        if self.q < 0.4:
            thick = max(max(q[3] for q in path), max(q[4] if len(q) > 4 else 0 for q in path)) > 0.08
            segs, cap = 3 if self.q < (0.25 if not thick else 0.22) else 4 if cap or self.q < 0.25 else 5, 0
        P = np.array([self.place(bone, q) for q in path], np.float32)
        RX = np.array([self.wide(bone, q[3]) for q in path], np.float32)
        RY = np.array([self.wide(bone, q[4] if len(q) > 4 else q[3]) for q in path], np.float32)
        if self.q < 0.7 and len(P) > 3:  # the coarse copy: fewer rings
            widest = 1 + int(np.argmax((RX * RY)[1:-1]))
            keep = {0, widest, len(P) - 1}  # with its widest
            if self.q > 0.25 and RX.max() > 0.08:  # what ends in a point stays round, not a cone
                if RX[-1] < RX.max() * 0.4:
                    keep.add((widest + len(P)) // 2)
                if RX[0] < RX.max() * 0.4:
                    keep.add(widest // 2)
            keep = sorted(keep)
            P, RX, RY = P[keep], RX[keep], RY[keep]
        # fewer corners, as much area: no thinner, and nothing shows through
        wide = np.sqrt((2 * np.pi / segs) / np.sin(2 * np.pi / segs) / ((2 * np.pi / round_) / np.sin(2 * np.pi / round_)))
        RX, RY = RX * wide, RY * wide
        T = np.gradient(P, axis=0) if len(P) > 2 else np.repeat((P[-1] - P[0])[None], len(P), 0)
        T /= np.maximum(np.linalg.norm(T, axis=1, keepdims=True), 1e-6)
        rings = []
        for i in range(len(P)):
            s = np.array(side, np.float32)
            s = s - T[i] * (s @ T[i])
            s /= np.linalg.norm(s)
            f = np.cross(s, T[i])
            rings.append((P[i], s, f, T[i], RX[i], RY[i]))
        full = []
        if cap:
            p, s, f, t, rx, ry = rings[0]
            r = min(rx, ry)
            for k in range(cap):
                a = (k + 0.02) / cap * np.pi / 2
                full.append((p - t * r * np.cos(a), s, f, rx * np.sin(a), ry * np.sin(a)))
        full += [(p, s, f, rx, ry) for p, s, f, t, rx, ry in rings]
        if cap:
            p, s, f, t, rx, ry = rings[-1]
            r = min(rx, ry)
            for k in range(cap - 1, -1, -1):
                a = (k + 0.02) / cap * np.pi / 2
                full.append((p + t * r * np.cos(a), s, f, rx * np.sin(a), ry * np.sin(a)))
        x0, y0, cw, ch = cells[cellname]
        L = np.cumsum([0] + [np.linalg.norm(full[i + 1][0] - full[i][0]) + 1e-4 for i in range(len(full) - 1)])
        L /= L[-1]
        base = sum(len(q) for q in self.v)
        vs, uv = [], []
        for i, (p, s, f, rx, ry) in enumerate(full):
            for j in range(segs + 1):
                a = 2 * np.pi * j / segs + np.pi  # from the back round
                vs.append(p + s * rx * np.sin(a) + f * ry * np.cos(a))
                # two texels in from the cell's edge: the small levels and the dither read past it
                way = float(round_head(j / segs)) if cellname in FACE_CELLS else j / segs
                uv.append((x0 + 2 + (cw - 4) * way, y0 + 2 + (ch - 4) * (1 - L[i])))
        vs = np.array(vs, np.float32)
        tri = []
        m = segs + 1
        for i in range(len(full) - 1):
            for j in range(segs):
                a, b, c, d_ = i * m + j, i * m + j + 1, (i + 1) * m + j + 1, (i + 1) * m + j
                tri += [(a, b, c), (a, c, d_)]
        for ring, rev in ((0, True), (len(full) - 1, False)):  # close the little holes
            for j in range(1, segs - 1):
                q = (ring * m, ring * m + j, ring * m + j + 1)
                tri.append(q[::-1] if rev else q)
        self.add(bone, vs, np.array(uv, np.float32), np.array(tri), base)

    def add(self, bone, vs, uv, tri, base=None):
        base = sum(len(q) for q in self.v) if base is None else base
        e1, e2 = vs[tri[:, 1]] - vs[tri[:, 0]], vs[tri[:, 2]] - vs[tri[:, 0]]
        fn = np.cross(e1, e2)
        # one normal for one place
        key = np.unique(np.round(vs, 4), axis=0, return_inverse=True)[1].reshape(-1)
        acc = np.zeros((key.max() + 1, 3), np.float64)
        for k in range(3):
            np.add.at(acc, key[tri[:, k]], fn)
        n = acc[key]
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
        # outwards
        c = vs.mean(0)
        if (n * (vs - c)).sum() < 0:
            n, tri = -n, tri[:, ::-1]
        bi = self.names[bone]
        self.v.append(vs - self.at[bi])
        self.n.append(n)
        self.b.append(np.full(len(vs), bi))
        self.uv.append(uv)
        self.t.append(tri + base)

    def ball(self, bone, p, r, cellname, segs=8, rings=5, axis=(0, 1, 0), side=(1, 0, 0), small=False):
        """An ellipsoid: r = (rx, along the axis, rz). small: also in the coarsest."""
        if self.q < 0.25 and max(r) < 0.045 and not small:
            return  # too small for a shadow
        big = min(r) > 0.08  # a head, its hair: these keep a shape in every mesh that is drawn
        rings = max(3 if self.q < 0.25 and not (big and self.q > 0.22) else 4, int(round((rings + 1) * self.q)))
        ax = np.array(axis, np.float32) / np.linalg.norm(axis)
        path = []
        for i in range(rings):
            a = np.pi * (0.01 + 0.98 * i / (rings - 1))
            q = np.array(p) - ax * r[1] * np.cos(a)
            path.append((*q, r[0] * np.sin(a), r[2] * np.sin(a)))
        s = self.q
        self.q = max(s, 0.75) if s > 0.4 else 0.5 if s > 0.22 and big else s  # heads stay round
        self.tube(bone, path, cellname, segs, 0, side=side)
        self.q = s

    def quad(self, bone, pts, cellname, part=(0, 0, 1, 1), normal=None):
        """Flat, four corners: anticlockwise seen from where it faces, the first
        one bottom left. part: u0, v0, u1, v1 of the cell, v 0 at the top.
        normal: for the light, when it is not the quad's own."""
        p = np.array([self.place(bone, q) for q in pts], np.float32)
        n = np.cross(p[1] - p[0], p[3] - p[0])
        n /= np.linalg.norm(n)
        if normal is not None:
            n = np.array(normal, np.float32)
        x0, y0, cw, ch = cells[cellname]
        u0, v0, u1, v1 = part
        ux = lambda u: x0 + 2 + (cw - 4) * u
        vy = lambda v: y0 + 2 + (ch - 4) * v
        uv = np.array([(ux(u0), vy(v1)), (ux(u1), vy(v1)), (ux(u1), vy(v0)), (ux(u0), vy(v0))], np.float32)
        base = sum(len(q) for q in self.v)
        bi = self.names[bone]
        self.v.append(p - self.at[bi])
        self.n.append(np.repeat(n[None], 4, 0))
        self.b.append(np.full(4, bi))
        self.uv.append(uv)
        self.t.append(np.array([(0, 1, 2), (0, 2, 3)]) + base)

    def box(self, bone, lo, hi, cellname, skip=""):
        """Six flat sides. skip: letters of the sides left out, of x X y Y z Z."""
        (a, b, c), (d, e, f) = lo, hi
        sides = {
            "z": [(d, b, c), (a, b, c), (a, e, c), (d, e, c)], "Z": [(a, b, f), (d, b, f), (d, e, f), (a, e, f)],
            "x": [(a, b, c), (a, b, f), (a, e, f), (a, e, c)], "X": [(d, b, f), (d, b, c), (d, e, c), (d, e, f)],
            "y": [(a, b, c), (d, b, c), (d, b, f), (a, b, f)], "Y": [(a, e, f), (d, e, f), (d, e, c), (a, e, c)],
        }
        for k, pts in sides.items():
            if k not in skip:
                self.quad(bone, pts, cellname)

    def done(self):
        return (np.concatenate(self.v), np.concatenate(self.n), np.concatenate(self.b), np.concatenate(self.uv), np.concatenate(self.t))


# The skeleton of a person 1.75 m tall. Arms and legs hang straight down.
HIP, WAIST, NECK, SHOULDER, ELBOW, HAND, KNEE, ANKLE = 0.82, 0.92, 1.38, 1.28, 1.03, 0.79, 0.45, 0.08
ARM_X, LEG_X = 0.215, 0.10


def person(name, q, n, top, kind, legs, shoes, size=1.0, slim=1.0, belly=0.0, hair=None, wear=None, sleeves=None, pack=False, scarf=False):
    """Number n of the eight. kind: hoodie, tee or coat. A big head and wide
    shoes: clear from far away."""
    b = Body(name, q, size)
    skin, facecell, lid = "s%d" % n, "f%d" % n, "lid%d" % n
    sleeves = sleeves or "c_" + top
    w = slim
    ax = ARM_X * w
    b.fix["head"] = (np.array((0, NECK, 0), np.float32), size ** -0.5)  # heads differ less than legs
    b.bone("root", None, (0, HIP, 0))
    b.bone("torso", "root", (0, WAIST, 0))
    b.bone("head", "torso", (0, NECK, 0))
    for s, k in ((-1, "L"), (1, "R")):
        b.bone("arm" + k, "torso", (s * ax, SHOULDER, 0))
        b.bone("fore" + k, "arm" + k, (s * ax, ELBOW, 0))
    for s, k in ((-1, "L"), (1, "R")):
        b.bone("leg" + k, "root", (s * LEG_X, HIP, 0))
        b.bone("shin" + k, "leg" + k, (s * LEG_X, KNEE, 0))
        b.bone("foot" + k, "shin" + k, (s * LEG_X, ANKLE, 0))
    b.bone("hat", "head", (0, 1.62, 0), like="head")    # the party hat: hidden in the head until midnight
    b.bone("lids", "head", (0, 1.545, 0), like="head")  # shut eyes
    b.bone("mate", "foreR", (ax, HAND, 0))              # the right hand, and the bottle in it
    b.bone("pack", "torso", (0, 1.15, -0.10))

    fat = 0.014 if kind == "coat" else 0.0
    b.tube("root", [(0, 0.74, 0, .155 * w, .118 + belly * .6), (0, 0.90, 0, .160 * w, .122 + belly * .8)], legs, 10, 1)
    if kind == "coat":  # it hangs over the hips
        b.tube("root", [(0, 0.71, 0, .172 * w + fat, .15 + fat), (0, 0.90, 0, .176 * w + fat, .152 + fat)], sleeves, 10, 0)
    b.tube("torso", [(0, 0.84, 0, .176 * w + fat, .136 + belly + fat), (0, 0.93, .01, .175 * w + belly * .6 + fat, .135 + belly + fat), (0, 1.08, .01, .185 * w + belly * .3 + fat, .14 + belly * .6 + fat),
                     (0, 1.22, 0, .205 * w + fat, .135 + fat), (0, 1.31, 0, .15 * w, .105), (0, 1.375, 0, .075, .075)], top, 10, 0)
    if kind != "tee":  # the hood
        b.tube("torso", [(-.10, 1.335, -.075, .055), (0, 1.315, -.115, .065), (.10, 1.335, -.075, .055)], sleeves, 6, 1, side=(0, 1, 0))
    for s, k in ((-1, "L"), (1, "R")):
        x = s * ax
        if kind == "tee":
            b.tube("arm" + k, [(x, 1.275, 0, .066), (x, 1.19, 0, .062), (x, 1.13, 0, .060)], sleeves, 7, 2)
            b.tube("arm" + k, [(x, 1.14, 0, .050), (x, ELBOW, 0, .047)], skin, 7, 1)
            b.tube("fore" + k, [(x, ELBOW, 0, .047), (x, .855, 0, .041)], skin, 7, 1)
        else:
            b.tube("arm" + k, [(x, 1.275, 0, .068 + fat), (x, 1.15, 0, .062 + fat), (x, ELBOW, 0, .055 + fat)], sleeves, 7, 2)
            b.tube("fore" + k, [(x, ELBOW, 0, .055 + fat), (x, .86, 0, .049 + fat * .7)], sleeves, 7, 1)
        b.ball("fore" + k, (x, HAND, 0), (.05, .062, .05), skin, 7, 4)
    for s, k in ((-1, "L"), (1, "R")):
        x = s * LEG_X
        b.tube("leg" + k, [(x, .80, 0, .098, .105), (x, .62, 0, .085, .09), (x, KNEE, 0, .07, .075)], legs, 8, 1)
        b.tube("shin" + k, [(x, KNEE, 0, .07, .073), (x, .22, 0, .062, .066), (x, .10, 0, .058, .062)], legs, 8, 1)
        b.tube("foot" + k, [(x, .048, -.018, .068, .078), (x, .135, -.008, .066, .072)], shoes, 8, 1)
        b.ball("foot" + k, (x, .05, .078), (.069, .108, .050), shoes, 8, 4, axis=(0, 0, 1))
    b.ball("head", (0, 1.545, .01), (.148, .175, .155), facecell, 12, 7)
    b.ball("head", (0, 1.525, .165), (.026, .030, .028), skin, 5, 3)  # the nose
    for s in (-1, 1):
        b.ball("head", (s * .150, 1.535, 0), (.022, .04, .03), skin, 5, 3)
    # The lids: a patch just before each eye
    for s in (-1, 1):
        if q < 0.22:
            break
        c = np.array((0, 1.545, .01))
        a0, a1, e0, e1 = s * 0.36 - 0.24, s * 0.36 + 0.24, -0.27, 0.27
        on = lambda a, e, g=1.035: tuple(c + g * np.array((.148 * np.sin(a) * np.cos(e), .175 * np.sin(e), .155 * np.cos(a) * np.cos(e))))
        if q > 0.6:  # two flat halves follow the head
            b.quad("lids", [on(a0, e0), on(s * 0.36, e0, 1.05), on(s * 0.36, e1, 1.05), on(a0, e1)], lid, (0, 0, .5, 1))
            b.quad("lids", [on(s * 0.36, e0, 1.05), on(a1, e0), on(a1, e1), on(s * 0.36, e1, 1.05)], lid, (.5, 0, 1, 1))
        else:
            b.quad("lids", [on(a0, e0, 1.06), on(a1, e0, 1.06), on(a1, e1, 1.06), on(a0, e1, 1.06)], lid)
    top_y = 1.745  # where a party hat can stand

    def cap(c):
        """Hair as a helmet: the top of a ball that leans back, so that its rim
        runs from the forehead over the ears to the nape. It stays 17 mm off
        the scalp: a ball that only just covers the head lets it show through."""
        lean = np.radians(40)
        up, mid = np.array((0, np.cos(lean), -np.sin(lean))), np.array((0, 1.552, -.008))
        path = [(*(mid + up * .202 * np.cos(a)), .176 * np.sin(a), .192 * np.sin(a)) for a in np.linspace(np.arccos(.015 / .202), .012 * np.pi, 6)]
        s = b.q
        b.q = max(s, 0.75) if s > 0.4 else 0.5 if s > 0.22 else s  # as round as the head under it (ball)
        b.tube("head", path, c, 12, 0)
        b.q = s

    kind_h, c = hair or (None, None)
    kind_w = (wear or (None,))[0]
    if kind_w == "beanie":  # only what shows under it
        # round the back, from under the band down to the neck; not over the face
        b.tube("head", [(0, 1.600, -.030, .158, .148), (0, 1.520, -.034, .158, .146), (0, 1.440, -.040, .135, .120), (0, 1.395, -.040, .095, .090)], c, 10, 0)
    elif kind_h:
        cap(c)
    if kind_h == "bob":  # to the chin, all round the back
        b.tube("head", [(0, 1.58, -.085, .158, .095), (0, 1.47, -.095, .162, .09), (0, 1.40, -.09, .14, .07)], c, 9, 1)
    elif kind_h == "tail":  # a long one, down the back
        b.ball("head", (0, 1.65, -.20), (.05, .05, .05), c, 6, 3, small=True)
        b.tube("head", [(0, 1.65, -.21, .048), (0, 1.52, -.245, .052), (0, 1.33, -.225, .048), (0, 1.14, -.20, .040), (0, 1.02, -.19, .016)], c, 6, 1)
    elif kind_h == "puffs":
        for s in (-1, 1):
            b.ball("head", (s * .125, 1.725, -.04), (.082, .08, .082), c, 7, 4, small=True)
    elif kind_h == "beard":
        b.tube("head", [(0, 1.46, .085, .125, .075), (0, 1.38, .115, .105, .062), (0, 1.29, .115, .05, .038)], c, 8, 1)
    kind_w, c, c2 = wear or (None, None, None)
    if kind_w == "beanie":
        b.tube("head", [(0, 1.600, -.01, .166, .174), (0, 1.655, -.012, .162, .168), (0, 1.72, -.015, .12, .125), (0, 1.755, -.02, .05, .05)], c, 10, 1)
        b.tube("head", [(0, 1.590, -.01, .174, .182), (0, 1.635, -.01, .174, .182)], c2, 10, 0)
        b.ball("head", (0, 1.80, -.02), (.05, .048, .05), c2, 6, 3, small=True)
        top_y = 1.75
    elif kind_w == "phones":  # the band goes over the hair
        b.tube("head", [(-.172, 1.55, 0, .024), (-.145, 1.705, 0, .024), (0, 1.775, 0, .024), (.145, 1.705, 0, .024), (.172, 1.55, 0, .024)], c, 5, 0, side=(0, 0, 1))
        for s in (-1, 1):
            b.ball("head", (s * .178, 1.535, 0), (.07, .04, .07), c2, 7, 3, axis=(1, 0, 0), side=(0, 1, 0), small=True)
        top_y = 1.775
    # The party hat: a cone with a ball on its point, a little to the back
    b.tube("hat", [(0, top_y - .03, -.01, .082), (0, top_y + .21, -.03, .008)], "hat%d" % n, 8, 0)
    b.ball("hat", (0, top_y + .225, -.03), (.03, .03, .03), "white", 6, 3, small=True)
    # The bottle: round the hand's middle, so that it stays in the fist however
    # it turns. All have one: any of them can stand behind the bar
    b.tube("mate", [(ax, HAND - .10, 0, .038), (ax, HAND + .045, 0, .038), (ax, HAND + .085, 0, .019), (ax, HAND + .155, 0, .016)], "mate", 6, 0)
    if pack:
        b.tube("pack", [(0, .96, -.235, .15, .085), (0, 1.10, -.25, .168, .105), (0, 1.30, -.24, .162, .10), (0, 1.40, -.215, .12, .075)], "pack", 8, 1)
        b.tube("pack", [(-.19, 1.475, -.225, .068), (.19, 1.475, -.225, .068)], "roll", 7, 1, side=(0, 1, 0))  # a bed, rolled up
        if q > 0.28:
            for s in (-1, 1):  # the straps
                b.tube("pack", [(s * .105, 1.36, -.14, .021), (s * .12, 1.405, -.02, .021), (s * .125, 1.30, .135, .021), (s * .14, 1.08, .165, .021), (s * .17, 1.0, -.02, .021)],
                       "strap", 4, 0, side=(1, 0, 0))
    if scarf:
        b.tube("torso", [(0, 1.325, .005, .132, .125), (0, 1.365, .005, .14, .132), (0, 1.41, .005, .128, .122)], "scarf", 9, 1)
        b.tube("torso", [(-.065, 1.36, .12, .05, .024), (-.075, 1.22, .158, .052, .022), (-.07, 1.06, .168, .056, .02)], "scarf", 5, 1)
    # src/moves.c counts on this
    at = b.at
    for k in "LR":
        i, j, l, m, f = (b.names[x + k] for x in ("arm", "fore", "leg", "shin", "foot"))
        assert abs(at[i][0] - at[j][0]) < 1e-6 and abs(at[l][0] - at[m][0]) < 1e-6 and abs(at[m][0] - at[f][0]) < 1e-6
    assert abs(at[b.names["mate"]][0] - at[b.names["foreR"]][0]) < 1e-6
    return b


def door(name, q):
    """The front door's leaf: very dark green, near black. Its origin is the
    foot of its hinge edge, on the hall's side; shut it runs from there to +x,
    the street is at -z. A yaw of -90 degrees swings it into the hall."""
    b = Body(name, q)
    wd, hg, th = places.DOOR_X[1] - places.DOOR_X[0], places.DOOR_Z, 0.04
    b.bone("root", None, (0, 0, 0))
    b.bone("handle", "root", (wd - .13, 1.05, .055))  # where a hand holds it, inside
    x0, x1, y0, y1 = .12, wd - .14, 0.98, hg - .13  # the pane
    b.box("root", (0, 0, -th), (wd, hg, 0), "door", skip="zZ")
    for z, s in ((-th, 1), (0, -1)):  # from the street, from the hall

        def flat(xa, ya, xb, yb, c, normal=None):
            p = [(xb, ya, z), (xa, ya, z), (xa, yb, z), (xb, yb, z)]
            _, _, cw, ch = cells[c]
            e = DOOR_EDGE - 2 if c in ("pane", "boards") else 4  # within the cell's own edge
            part = (e / (cw - 4), e / (ch - 4), 1 - e / (cw - 4), 1 - e / (ch - 4))
            b.quad("root", p if s > 0 else [p[1], p[0], p[3], p[2]], c, part, normal)

        # two stiles, the rail over the pane, the boards under it, the pane
        flat(0, 0, x0, hg, "door")
        flat(x1, 0, wd, hg, "door")
        flat(x0, y1, x1, hg, "door")
        flat(x0, 0, x1, y0, "boards")
        # A normal that is too long and leans up: whatever lamp there is, the
        # pane takes more of it than the wood does
        flat(x0, y0, x1, y1, "pane" if s > 0 else "pane_in", (0, 1, -1) if s > 0 else None)
    if q > 0.4:
        for s in (-1, 1):  # a plate and a lever on each side
            z = -th if s < 0 else 0
            b.box("root", (wd - .095, .94, min(z, z + s * .012)), (wd - .045, 1.16, max(z, z + s * .012)), "metal", skip="Z" if s < 0 else "z")
            b.tube("root", [(wd - .07, 1.05, z, .012), (wd - .07, 1.05, z + s * .055, .012), (wd - .19, 1.05, z + s * .055, .012)], "metal", 5, 1, side=(0, 1, 0))
    else:
        for s in (-1, 1):
            z = -th if s < 0 else 0
            b.box("root", (wd - .19, 1.02, min(z, z + s * .06)), (wd - .045, 1.08, max(z, z + s * .06)), "metal", skip="Z" if s < 0 else "z")
    return b


def bottle(name, q):
    """A bottle of mate that stands by itself: on the bar, on a desk."""
    b = Body(name, q)
    b.bone("root", None, (0, 0, 0))
    b.tube("root", [(0, .004, 0, .038), (0, .15, 0, .038), (0, .19, 0, .019), (0, .26, 0, .016)], "mate", 6, 0)
    return b


def cat(name, q):
    """The space's cat, as it sits: 0.30 m to the tips of its ears, its paws on
    y = 0, its tail round its left side. Its chest hinges on its rump: forwards
    it lies down (src/moves.c), and the front legs go under it."""
    b = Body(name, {1.0: 1.0, 0.5: 0.65, 0.3: 0.39, 0.24: 0.3, 0.2: 0.2}[q])
    fine, coarse = q > 0.6, q < 0.22
    SH, EL = (.028, .140, .043), .074  # a shoulder; an elbow's height
    head = np.array((0, .226, .019))
    b.bone("root", None, (0, .07, -.012))
    b.bone("chest", "root", (0, .07, -.012))
    b.bone("head", "chest", (0, .186, -.006))
    for s, k in ((-1, "L"), (1, "R")):
        b.bone("ear" + k, "head", (s * .042, .262, .013))
    b.bone("lids", "head", head)  # its middle: they go up and down round it
    b.bone("pawL", "chest", (-SH[0], *SH[1:]))
    b.bone("pawR", "chest", SH)
    b.bone("handR", "pawR", (SH[0], EL, SH[2]))
    # the tail: from behind round its left side, the tip beside its paw
    bow = [(-.008, .017, -.064, .0165), (-.042, .017, -.058, .0165), (-.068, .016, -.038, .016), (-.079, .016, -.012, .0155), (-.081, .016, .014, .015),
           (-.083, .018, .040, .014), (-.082, .027, .064, .012)]
    for i in range(3):
        b.bone("tail%d" % (i + 1), "tail%d" % i if i else "root", bow[2 * i])
    for i in range(3):
        b.tube("tail%d" % (i + 1), bow[2 * i:2 * i + 3:2 if coarse else 1], "cat_fur", 5, 1, side=(0, 1, 0))

    low_q, b.q = b.q, b.q if coarse else max(b.q, 0.5)  # the two that make a cat of it stay round
    b.ball("root", (0, .068, -.018), (.075, .069, .061), "cat_fur", 10, 5, small=True)
    b.q = low_q

    def paw(bone, x, z):
        b.tube(bone, [(x, .014, z - .012, .013, .012), (x, .0145, z + .014, .0175, .0145), (x, .010, z + .031, .011, .009)], "cat_white", 6, 0)

    for s in (-1, 1):
        b.ball("root", (s * .050, .046, .010), (.029, .046, .046), "cat_fur", 6, 4, small=True)  # a thigh
        paw("root", s * .054, .050)
    b.tube("chest", [(0, .045, -.006, .060, .052), (0, .085, -.002, .070, .058), (0, .130, .005, .063, .054), (0, .172, .009, .052, .046), (0, .205, .012, .038, .034)], "cat_chest", 10, 0)
    for s, k in ((-1, "L"), (1, "R")):
        x, z = s * SH[0], SH[2]
        low = "handR" if s > 0 else "pawL"
        b.tube("paw" + k, [(x, SH[1], z - .004, .017), (x, EL, z, .0145)], "cat_fur", 5, 1)
        b.tube(low, [(x, EL, z, .0145), (x, .036, z, .0135)], "cat_fur", 5, 0)
        b.tube(low, [(x, .042, z, .0155), (x, .006, z + .002, .0165)], "cat_white", 5, 0)
        paw(low, x, z + .006)
    b.q = low_q if coarse else max(low_q, 0.5)
    b.ball("head", head, CAT_HEAD, "cat_face", 12, 7, small=True)
    b.q = low_q
    b.ball("head", head + (0, -.020, .050), (.026, .016, .018), "cat_muzzle", 7, 4)
    for s, k in ((-1, "L"), (1, "R")):
        b.tube("ear" + k, [(s * .035, .246, .011, .032, .017), (s * .047, .280, .009, .018, .009), (s * .053, .302, .007, .002, .002)], "cat_ear", 6, 0)
    if q > 0.28:  # smaller than that nobody sees if it blinks
        # one band over both eyes: from no side does an eye look past it
        up = .01 if fine else .04  # a head with fewer corners has them further out
        on = lambda a, e, g: tuple(head + (g + up) * np.array(CAT_HEAD) * (np.sin(a) * np.cos(e), np.sin(e), np.cos(a) * np.cos(e)))
        cols, g, u = (-.87, -.46, 0, .46, .87), (1.04, 1.08, 1.06, 1.08, 1.04), ((0, .5), (.5, 1), (0, .5), (.5, 1))
        for e2, e3, g2, g3, v0, v1 in ((-.54, -.04, 0, .03, .5, 1), (-.04, .46, .03, -.04, 0, .5)):
            for i in range(4):
                a0, a1 = cols[i], cols[i + 1]
                b.quad("lids", [on(a0, e2, g[i] + g2), on(a1, e2, g[i + 1] + g2), on(a1, e3, g[i + 1] + g3), on(a0, e3, g[i] + g3)], "cat_lid", (u[i][0], v0, u[i][1], v1))
        for a in (cols[0], cols[-1]):  # and its sides
            for e2, e3, g2, g3 in ((-.54, -.04, 1.04, 1.07), (-.04, .46, 1.07, 1.00)):
                q4 = [on(a, e2, .90), on(a, e2, g2), on(a, e3, g3), on(a, e3, .90)]
                b.quad("lids", q4 if a < 0 else [q4[1], q4[0], q4[3], q4[2]], "cat_fur", normal=(np.sin(a), 0, np.cos(a)))
    # src/moves.c counts on this
    at = b.at
    assert abs(at[b.names["pawR"]][2] - at[b.names["handR"]][2]) < 1e-6
    if fine:
        assert sum(len(q) for q in b.v) < 700
    return b


def bowl(name, q):
    """A bowl of eight oliebollen on the bar: 0.25 m across. Its foot on y = 0.
    The napkin closes the bowl at its rim: the bollen stand in it."""
    b = Body(name, q)
    b.bone("root", None, (0, 0, 0))
    b.tube("root", [(0, .002, 0, .070), (0, .022, 0, .104), (0, .045, 0, .122), (0, .056, 0, .125)], "bowl", 10, 0)
    r = np.random.default_rng(11)  # its own: the texture's stays as it was
    spots = [(.068 * np.sin(a), .060, .068 * np.cos(a)) for a in np.arange(6) * np.pi / 3 + .3] + [(-.022, .096, .012), (.030, .092, -.018)]
    for x, y, z in spots:
        k = .031 + .006 * r.random()
        lean = (r.random() - .5) * .5, (r.random() - .5) * .5
        b.ball("root", (x, y, z), (k * (1 + .08 * r.random()), k * (.86 + .1 * r.random()), k * (1 + .08 * r.random())), "oliebol", 7, 4, small=True,
               axis=(lean[0], 1, lean[1]), side=(np.cos(lean[0] * 9), 0, np.sin(lean[0] * 9)))
    if q == 1.0:
        assert sum(len(v) for v in b.v) < 400
    return b


BUBBLY_CORK = .20  # the cork's bone over the hand's middle


def bubbly(name, q):
    """A bottle of bubbly, 0.30 m: dark green glass, gold foil. Its origin is
    where a hand holds it, 0.10 m over its base; its cork is a bone of its own,
    BUBBLY_CORK higher, that the story sends flying."""
    b = Body(name, q)
    b.bone("root", None, (0, 0, 0))
    b.bone("cork", "root", (0, BUBBLY_CORK, 0))
    b.tube("root", [(0, -.098, 0, .044), (0, .075, 0, .045), (0, .115, 0, .026), (0, .135, 0, .017), (0, .185, 0, .016), (0, .196, 0, .019)], "bubbly", 8, 0)
    b.tube("cork", [(0, .194, 0, .0135), (0, .214, 0, .0165), (0, .224, 0, .012)], "cork", 6, 1)
    return b


CHURN_MID = .165  # the axis over the street: it lies on its side


def churn(name, q):
    """A milk churn on its side, 0.5 m long, its mouth to +z, a ball stuck in
    it: carbidschieten. The origin is on the street under its middle. The ball
    is a bone of its own, at the mouth."""
    b = Body(name, q)
    y = CHURN_MID
    b.bone("root", None, (0, 0, 0))
    b.bone("lid", "root", (0, y, .25))
    b.tube("root", [(0, y, -.25, .150), (0, y, -.235, .165), (0, y, .05, .165), (0, y, .11, .150), (0, y, .17, .100), (0, y, .215, .100), (0, y, .225, .118), (0, y, .25, .118)],
           "churn", 12, 0, side=(0, 1, 0))
    if q > 0.4:
        for s in (-1, 1):  # the handles, one on each side
            b.tube("root", [(s * .150, y, .02, .011), (s * .195, y, .04, .011), (s * .195, y, .10, .011), (s * .140, y, .125, .011)], "churn", 5, 0, side=(0, 1, 0))
    b.ball("lid", (0, y, .25), (.10, .10, .10), "ball", 10, 6, axis=(0, 0, 1), small=True)
    return b


DRONE_ARM = .085  # the motors: so far to the side and to the front


def drone(name, q):
    """A small FPV drone, 0.26 m between its motors, its nose to +z. It is the
    eye of who flies: only mirrors show it. Four propellers turn, each a bone:
    front left, front right, back left, back right."""
    b = Body(name, q, 1.5)
    b.bone("root", None, (0, 0, 0))
    a = DRONE_ARM
    b.box("root", (-.024, -.012, -.055), (.024, .016, .055), "dark")
    b.box("root", (-.017, .016, -.045), (.017, .036, .030), "yellow")  # the battery
    b.box("root", (-.015, .000, .055), (.015, .028, .074), "white")
    b.box("root", (-.008, .006, .074), (.008, .022, .080), "black")  # its lens
    for i, (x, z) in enumerate(((-a, a), (a, a), (-a, -a), (a, -a))):
        b.tube("root", [(x * .15, 0, z * .3, .008), (x, 0, z, .008)], "black", 5, 0, side=(0, 1, 0))
        b.tube("root", [(x, -.010, z, .013), (x, .016, z, .013)], "metal", 6, 0)
        n = "prop%d" % i
        b.bone(n, "root", (x, .021, z))
        b.box(n, (x - .062, .019, z - .008), (x + .062, .023, z + .008), "orange")
    return b


#  0 the one who arrives; the others by what tells them apart
CREW = [
    ("new", dict(top="coat", kind="coat", legs="denim", shoes="brown", hair=("short", "hairbrown"), pack=True, scarf=True, slim=.97)),
    ("beanie", dict(top="green", kind="hoodie", legs="dark", shoes="white", hair=("short", "black"), wear=("beanie", "beanie", "white"))),
    ("phones", dict(top="purple", kind="tee", legs="ash", shoes="lime", hair=("short", "black"), wear=("phones", "black", "cyan"), slim=1.03)),
    ("tail", dict(top="pink", kind="tee", legs="denim", shoes="yellow", hair=("tail", "ginger"), slim=.93)),
    ("beard", dict(top="slate", kind="hoodie", legs="khaki", shoes="brown", hair=("beard", "hairbrown"), belly=.06, slim=1.06)),
    ("tall", dict(top="red", kind="hoodie", legs="dark", shoes="blue", hair=("short", "blond"), size=1.10, slim=.90)),
    ("short", dict(top="teal", kind="hoodie", legs="plum", shoes="orange", hair=("puffs", "black"), size=.88, slim=1.0)),
    ("blue", dict(top="breton", kind="hoodie", legs="denim", shoes="rose", hair=("bob", "hairblue"), slim=.95)),
]
makers = [(n_, lambda q, n_=n_, i=i, k=k: person(n_, q, i, **k)) for i, (n_, k) in enumerate(CREW)]
makers += [("door", lambda q: door("door", q)), ("bottle", lambda q: bottle("bottle", q)), ("cat", lambda q: cat("cat", q))]
makers += [("bowl", lambda q: bowl("bowl", q)), ("bubbly", lambda q: bubbly("bubbly", q)), ("churn", lambda q: churn("churn", q)), ("drone", lambda q: drone("drone", q))]

if __name__ == "__main__":
    blob = bytearray()

    def put(b):
        while len(blob) % 16:
            blob.append(0)
        at = len(blob)
        blob.extend(b)
        return at

    t = np.floor(TEX * np.array([31, 63, 31]) + .5).astype(np.uint16)
    tex_at = put((t[..., 0] << 11 | t[..., 1] << 5 | t[..., 2]).astype("<u2").tobytes())
    heads = []
    for name, fn in makers:
        for suffix, q in (("", 1.0), ("#", 0.5), ("##", 0.3), ("###", 0.24), ("sh", 0.2)):  # the last one only throws the shadow
            b = fn(q)
            v, n, bi, uv, tr = b.done()
            if suffix == "sh":  # a shadow needs places only: one vertex for each
                _, at, back = np.unique(np.column_stack([bi, np.round(v, 3)]), axis=0, return_index=True, return_inverse=True)
                v, n, bi, uv, tr = v[at], n[at], bi[at], uv[at], back.reshape(-1)[tr]
                tr = tr[(tr[:, 0] != tr[:, 1]) & (tr[:, 1] != tr[:, 2]) & (tr[:, 0] != tr[:, 2])]
            assert len(v) <= 1500 and len(b.bones) <= 18, "too much for src/stage.h"
            bones = b"".join(struct.pack("<i3f", p, *o) for p, o in b.bones)
            rec = np.zeros(len(v), np.dtype([("p", "<f4", 3), ("n", "i1", 3), ("b", "u1"), ("uv", "<u2", 2)]))
            rec["p"], rec["n"], rec["b"], rec["uv"] = v, np.round(n * 127), bi, np.clip(np.floor(uv), 0, 511)
            heads.append((name + suffix, len(b.bones), len(v), len(tr), put(bones), put(rec.tobytes()), put(tr[:, ::-1].astype("<u2").tobytes())))
            print(f"{name + suffix}: {len(v)} vertices, {len(tr)} triangles, {len(b.bones)} bones")
    base = (20 + len(heads) * 36 + 63) // 64 * 64
    out = struct.pack("<4s4I", b"PCC3", len(heads), W, H, tex_at + base)
    for h in heads:
        out += struct.pack("<12s6I", h[0].encode(), *h[1:4], *[q + base for q in h[4:]])
    out += bytes(base - len(out)) + bytes(blob)
    open(sys.argv[1], "wb").write(out)
    print(f"{sys.argv[1]}: {len(out) / 1e6:.2f} MB")
    assert len(out) <= 1.5e6, "too large"
    if len(sys.argv) > 2:
        from PIL import Image
        Image.fromarray((TEX * 255).astype(np.uint8)).resize((1536, 768), 0).save(sys.argv[2])
