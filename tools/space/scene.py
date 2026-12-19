# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""Het Volkshuis on a winter night, and the space inside it, built in Blender
by code. bake.py lights it with Cycles and writes the pictures for pack.py;
preview.py renders it as it is.

Axes: Blender's (x east, y north, z up), in metres, as in places.py: every
place comes from there. The demo has y up and z north.

Four zones, in a row, each with an opening to the next: the street, the hall,
the bar's room, the desk room. A part says from which zones it is seen
(Z_STREET and so on, src/set.c). Each part goes to one atlas (a texture of the
set): "street", "room" (all that is inside) or "bar" (what the LEDs under the
bar's edge light). Three groups of light, each rendered alone:
  base   the sky, the moon, the street lamp, the curtains, the lamps inside
  party  the fireworks' flash outside; inside the coloured lamps over the
         floor and a small one in the desk room
  led    the strip under the bar's edge, three times: its colours turned
         0, 120 and 240 degrees (led_hue). Its light on the bar's front is
         painted (pic_bar_glow); lamps along the strip light the stools'
         seats and the floor
The door's leaf is an actor. When the light is baked a plug stands in the
hole, so that no group lights the other side of the wall.
"""

import colorsys
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from PIL import Image, ImageDraw, ImageFilter, ImageFont

import places as P

OPAQUE, GROUND, CUTOUT = 0, 1, 2
FINE = 5.0  # text gets so many times the texels of a wall
MOST = 10.0  # metres: a longer piece of a sheet is cut, to fit in the atlas
BRICK_TEXELS = 40  # a metre: a course of bricks is 4 texels, a joint is 1
# Text. src/stage.c takes the level of a texture where its texels are 0.87 to
# 1.74 to a pixel, and takes one texel for a pixel: small letters break up at
# the far end of that. So pack.py softens each level of what is `fine`, and
# with this number the change of level is at 3.6 m and at 1.8 m (focal 1.0):
# from 3 m the letters are as sharp as they get.
TEXT_TEXELS = 193
Z_STREET, Z_HALL, Z_BAR, Z_DESK, Z_ROOF = 1, 2, 4, 8, 16  # who sees a part: src/set.c
ZONE = [Z_BAR]  # of the inside's parts that do not say it

BX0, BX1, BY0, BY1 = P.BUILDING
HX0, HX1, HY0, HY1 = P.HALL
OX0, OX1, OH = P.HALL_OPENING
MX0, MX1, MY0, MY1 = P.ROOM  # the middle of the building: the bar's room
EX0, EX1, EY0, EY1 = P.ROOM_WEST
KX0, KX1, KY0, KY1 = P.DESK_ROOM
GY0, GY1, GH = P.DESK_DOOR
NX0, NX1, NY0, NY1 = P.BLOCK
BACK = P.BACK_WALL_Y
IX0, IX1, IY0, IY1 = KX0, MX1, HY0, BACK  # all that is inside
CZ = P.CEILING_Z
DX0, DX1 = P.DOOR_X
DZ = P.DOOR_Z
WZ0, WZ1 = P.WINDOW_Z
F0, F1 = P.FASCIA_Z
FR = 0.06  # a door frame's width
QX0, QX1 = P.DOOR22_X
WP0, WP1 = P.WINDOWS[0][1], P.WINDOWS[3][0]  # between the two windows beside the door all is white boards
NICHE = 0.27  # how deep the curtains hang behind the wall's face: well behind the glass, so that it reads as glass
FRAME = 0.11  # how deep the window frames are
GX0, GX1 = -17.0, 24.0  # the street's ends
FAR_Y = P.ROAD_Y - 2.1  # the far pavement's end
KERB = 0.14
PATCH = (MX0, MX1, GY1, P.BAR[2])  # the floor before the bar: the LEDs light it
MOON_DIR = Vector((-0.50, 0.75, 0.42)).normalized()  # towards the moon
BAR_GLOW = 0.10  # how strong the LEDs' painted light on the bar's front is
BULB_COLOURS = [(1.0, 0.55, 0.2), (1.0, 0.25, 0.3), (0.35, 1.0, 0.45), (0.3, 0.6, 1.0), (1.0, 0.8, 0.3)]
WARM = (1.0, 0.70, 0.40)
SKY_LIGHT = 0.007  # the night air
DESK_PARTY = (-2.4, 3.0, 2.45)  # the small coloured lamp of the desk room
SOFA_LAMP = (P.SOFA[1] + 0.40, P.SOFA[2] + 0.55, 0.78)  # on the low table beside the sofa

# Where sheets that meet are cut alike, so that no gap opens between them
STREET_XS = sorted({BX0, BX1, DX0 - FR, DX1 + FR, QX0 - FR, QX1 + FR, *[x for w in P.WINDOWS for x in w]})
HALL_XS = [HX0, OX0, DX0 - FR, OX1, DX1 + FR, HX1]
HALL_YS = [HY0, (HY0 + HY1) / 2, HY1]
BAR_XS = [MX0, 0.55, NX1, EX1, OX0, OX1, MX1]
SHUT = [(4.55, 3.65, (0.20, 0.24, 0.26)), (9.75, 8.90, (0.35, 0.10, 0.07))]  # doors in the east wall that stay shut: from, to, colour
AT_DOOR = [GY0 - 0.07, GY1 + 0.07]  # the outside of its frame
BAR_YS = [EY0, (EY0 + EY1) / 2, MY0, GY0, PATCH[2], (PATCH[2] + PATCH[3]) / 2, PATCH[3], NY0, (NY0 + BACK) / 2, BACK, *AT_DOOR, *[v for f, t, _ in SHUT for v in (t - 0.07, f + 0.07)]]
DESK_XS = [KX0 + (KX1 - KX0) * i / 5 for i in range(6)]
DESK_YS = [KY0, 1.6, 2.85, GY0, GY1, 6.2, 7.5, 8.8, KY1, *AT_DOOR]
WALL_ZS = [DZ / 2, DZ]

rng = random.Random(2026)
EMIT = []  # (socket, strength, group): what glows by itself
PICS = {}  # name: PIL picture, for the cut-outs' holes


# ---------------------------------------------------------------- helpers

def coll(name):
    c = bpy.data.collections.get(name)
    if c is None:
        c = bpy.data.collections.new(name)
        bpy.context.scene.collection.children.link(c)
    return c


def cuts(a, b, cell, extra=()):
    """From a to b in steps of at most `cell`, and at each of `extra`."""
    pts = sorted({a, b, *[e for e in extra if a + 1e-6 < e < b - 1e-6]})
    out = [pts[0]]
    for p, q in zip(pts, pts[1:]):
        n = max(1, math.ceil((q - p) / cell - 1e-6))
        out += [p + (q - p) * (i + 1) / n for i in range(n)]
    return out


# ---------------------------------------------------------------- materials

def _new(name, rough=0.85, spec=0.2, metal=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Roughness"].default_value = rough
    bsdf.inputs["Specular IOR Level"].default_value = spec
    bsdf.inputs["Metallic"].default_value = metal
    nt.links.new(bsdf.outputs[0], out.inputs["Surface"])
    return m, nt, bsdf, out


def _glow(nt, bsdf, src, colour, emit, group):
    if not emit:
        return
    if src is not None:
        nt.links.new(src, bsdf.inputs["Emission Color"])
    else:
        bsdf.inputs["Emission Color"].default_value = tuple(colour) + (1.0,)
    bsdf.inputs["Emission Strength"].default_value = emit
    EMIT.append((bsdf.inputs["Emission Strength"], emit, group))


def _frost(nt, src, colour, frost):
    """White on what lies open to the sky: more of it in patches."""
    pos = nt.nodes.new("ShaderNodeNewGeometry")
    n = nt.nodes.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = 55
    n.inputs["Detail"].default_value = 5
    nt.links.new(pos.outputs["Position"], n.inputs["Vector"])
    n2 = nt.nodes.new("ShaderNodeTexNoise")
    n2.inputs["Scale"].default_value = 0.9
    n2.inputs["Detail"].default_value = 3
    nt.links.new(pos.outputs["Position"], n2.inputs["Vector"])
    add = nt.nodes.new("ShaderNodeMath")
    add.operation = "ADD"
    nt.links.new(n.outputs["Fac"], add.inputs[0])
    nt.links.new(n2.outputs["Fac"], add.inputs[1])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    half = nt.nodes.new("ShaderNodeMath")  # a ramp goes from 0 to 1
    half.operation = "MULTIPLY"
    half.inputs[1].default_value = 0.5
    nt.links.new(add.outputs[0], half.inputs[0])
    ramp.color_ramp.elements[0].position = 0.60 - 0.12 * frost
    ramp.color_ramp.elements[1].position = 0.74 - 0.12 * frost
    k = 0.3 + 0.5 * frost
    ramp.color_ramp.elements[1].color = (k, k, k, 1)
    nt.links.new(half.outputs[0], ramp.inputs["Fac"])
    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    if src is not None:
        nt.links.new(src, mix.inputs["A"])
    else:
        mix.inputs["A"].default_value = tuple(colour) + (1.0,)
    mix.inputs["B"].default_value = (0.62, 0.72, 0.86, 1)
    nt.links.new(ramp.outputs["Color"], mix.inputs["Factor"])
    return mix.outputs["Result"]


def mat(name, colour, colour2=None, rough=0.85, noise=0.0, scale=8.0, stretch=(1, 1, 1), bands=0.0, axis=(1, 1, 0), sharp=0.0,
        frost=0.0, emit=0.0, group="base", translucent=0.0, metal=0.0, spec=0.2):
    """A colour, mixed with a second one by noise or in bands (so many a metre
    along `axis`), at its place in the world."""
    m = bpy.data.materials.get(name)
    if m:
        return m
    m, nt, bsdf, out = _new(name, rough, spec, metal)
    col = tuple(colour) + (1.0,)
    bsdf.inputs["Base Color"].default_value = col
    src = None
    if noise > 0 or bands > 0:
        c2 = tuple(colour2 or [c * (1 - noise) for c in colour]) + (1.0,)
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.inputs["A"].default_value = col
        mix.inputs["B"].default_value = c2
        pos = nt.nodes.new("ShaderNodeNewGeometry")
        ramp = nt.nodes.new("ShaderNodeValToRGB")
        if bands > 0:
            dot = nt.nodes.new("ShaderNodeVectorMath")
            dot.operation = "DOT_PRODUCT"
            dot.inputs[1].default_value = axis
            nt.links.new(pos.outputs["Position"], dot.inputs[0])
            comb = nt.nodes.new("ShaderNodeCombineXYZ")
            nt.links.new(dot.outputs["Value"], comb.inputs["X"])
            w = nt.nodes.new("ShaderNodeTexWave")
            w.inputs["Scale"].default_value = bands * 2 * math.pi / 20
            w.bands_direction = "X"
            nt.links.new(comb.outputs[0], w.inputs["Vector"])
            ramp.color_ramp.elements[0].position = 0.5 * sharp
            ramp.color_ramp.elements[1].position = 1 - 0.5 * sharp
            nt.links.new(w.outputs["Fac"], ramp.inputs["Fac"])
        else:
            mp = nt.nodes.new("ShaderNodeMapping")
            mp.inputs["Scale"].default_value = stretch
            nt.links.new(pos.outputs["Position"], mp.inputs["Vector"])
            n = nt.nodes.new("ShaderNodeTexNoise")
            n.inputs["Scale"].default_value = scale
            n.inputs["Detail"].default_value = 6
            nt.links.new(mp.outputs["Vector"], n.inputs["Vector"])
            ramp.color_ramp.elements[0].position = 0.35
            ramp.color_ramp.elements[1].position = 0.65
            nt.links.new(n.outputs["Fac"], ramp.inputs["Fac"])
        nt.links.new(ramp.outputs["Color"], mix.inputs["Factor"])
        src = mix.outputs["Result"]
    if frost:
        src = _frost(nt, src, colour, frost)
    if src is not None:
        nt.links.new(src, bsdf.inputs["Base Color"])
    _glow(nt, bsdf, src, colour, emit, group)
    if translucent:
        tr = nt.nodes.new("ShaderNodeBsdfTranslucent")
        tr.inputs["Color"].default_value = col
        mx = nt.nodes.new("ShaderNodeMixShader")
        mx.inputs[0].default_value = translucent
        nt.links.new(bsdf.outputs[0], mx.inputs[1])
        nt.links.new(tr.outputs[0], mx.inputs[2])
        nt.links.new(mx.outputs[0], out.inputs["Surface"])
    return m


def bricks(name, c1, c2, mortar, width, height, gap, plane="xz", frost=0.0, rough=0.9):
    """Bricks in a wall (plane "xz": along x or y, and up) or on the ground.
    A joint is 2 * gap wide and ends where a brick starts: with BRICK_TEXELS
    texels a metre and a gap of half a texel it fills one row of texels."""
    m = bpy.data.materials.get(name)
    if m:
        return m
    m, nt, bsdf, out = _new(name, rough, 0.1)
    pos = nt.nodes.new("ShaderNodeNewGeometry")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(pos.outputs["Position"], sep.inputs[0])
    comb = nt.nodes.new("ShaderNodeCombineXYZ")
    if plane == "xz":
        add = nt.nodes.new("ShaderNodeMath")
        add.operation = "ADD"
        nt.links.new(sep.outputs["X"], add.inputs[0])
        nt.links.new(sep.outputs["Y"], add.inputs[1])
        nt.links.new(add.outputs[0], comb.inputs["X"])
        nt.links.new(sep.outputs["Z"], comb.inputs["Y"])
    else:
        nt.links.new(sep.outputs[plane[0].upper()], comb.inputs["X"])
        nt.links.new(sep.outputs[plane[1].upper()], comb.inputs["Y"])
    shift = nt.nodes.new("ShaderNodeVectorMath")
    shift.operation = "ADD"
    shift.inputs[1].default_value = (gap, gap, 0)
    nt.links.new(comb.outputs[0], shift.inputs[0])
    comb = shift
    b = nt.nodes.new("ShaderNodeTexBrick")
    b.offset = 0.5
    for k, v in (("Color1", c1), ("Color2", c2), ("Mortar", mortar)):
        b.inputs[k].default_value = tuple(v) + (1.0,)
    b.inputs["Scale"].default_value = 1.0
    b.inputs["Mortar Size"].default_value = gap
    b.inputs["Mortar Smooth"].default_value = 0.1
    b.inputs["Bias"].default_value = 0.0
    b.inputs["Brick Width"].default_value = width
    b.inputs["Row Height"].default_value = height
    nt.links.new(comb.outputs[0], b.inputs["Vector"])
    # stains: darker and lighter in large patches
    n = nt.nodes.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = 1.7
    n.inputs["Detail"].default_value = 5
    nt.links.new(pos.outputs["Position"], n.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.3
    ramp.color_ramp.elements[0].color = (0.62, 0.62, 0.62, 1)
    ramp.color_ramp.elements[1].position = 0.7
    ramp.color_ramp.elements[1].color = (1.15, 1.15, 1.15, 1)
    nt.links.new(n.outputs["Fac"], ramp.inputs["Fac"])
    mul = nt.nodes.new("ShaderNodeMix")
    mul.data_type = "RGBA"
    mul.blend_type = "MULTIPLY"
    mul.inputs["Factor"].default_value = 1.0
    nt.links.new(b.outputs["Color"], mul.inputs["A"])
    nt.links.new(ramp.outputs["Color"], mul.inputs["B"])
    src = mul.outputs["Result"]
    if frost:
        src = _frost(nt, src, c1, frost)
    nt.links.new(src, bsdf.inputs["Base Color"])
    return m


def to_image(name, im):
    im = im.convert("RGBA")
    w, h = im.size
    img = bpy.data.images.get(name)  # again: new pixels in the same picture
    if img is None:
        img = bpy.data.images.new(name, w, h, alpha=True)
    img.alpha_mode = "STRAIGHT"
    a = np.asarray(im, np.float32)[::-1] / 255.0
    img.pixels.foreach_set(a.ravel())
    img.update()
    return img


def pic(name, im, rough=0.8, emit=0.0, group="base", alpha=False, repeat=False, spec=0.1):
    """A picture over a part's own UVs ("tex"); `alpha`: with holes."""
    m = bpy.data.materials.get(name)
    if m:
        return m
    m, nt, bsdf, out = _new(name, rough, spec)
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = to_image(name, im)
    tex.extension = "REPEAT" if repeat else "EXTEND"
    nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    _glow(nt, bsdf, tex.outputs["Color"], None, emit, group)
    if alpha:
        nt.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])
        PICS[name] = im.convert("RGBA")
        m["cut"] = name
    return m


def lit_pic(name, im, glow, emit, group, rough=0.8, spec=0.1):
    """A picture with light painted on it: `glow` (the picture `name`_glow)
    shines by itself when `group` is on."""
    m = bpy.data.materials.get(name)
    if m:
        return m
    m, nt, bsdf, out = _new(name, rough, spec)
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = to_image(name, im)
    tex.extension = "EXTEND"
    nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    g = nt.nodes.new("ShaderNodeTexImage")
    g.image = to_image(name + "_glow", glow)
    g.extension = "EXTEND"
    _glow(nt, bsdf, g.outputs["Color"], None, emit, group)
    return m


# ---------------------------------------------------------------- pictures

def font(size, name="DejaVuSansCondensed-Bold.ttf"):
    for d in ("/usr/share/fonts/truetype/", "/usr/share/fonts/truetype/dejavu/", "/usr/share/fonts/dejavu/", "/usr/share/fonts/TTF/",
              "/usr/share/fonts/dejavu-sans-fonts/"):
        if os.path.exists(d + name):
            return ImageFont.truetype(d + name, size)
    return ImageFont.load_default(size)


def rgb(c):
    return tuple(int(max(0, min(1, v)) * 255 + 0.5) for v in c)


def words(im, text, box, colour, name="DejaVuSansCondensed-Bold.ttf", track=0.0):
    """Text, stretched to fill the box x0, y0, x1, y1. `track`: room between
    the letters, in letter heights: small text reads better with some."""
    f = font(240, name)
    l, t, r, b = f.getbbox(text)
    gap = int(track * 240)
    tmp = Image.new("L", (r - l + gap * (len(text) - 1), b - t), 0)
    d, x = ImageDraw.Draw(tmp), -l
    for ch in text:
        d.text((x, -t), ch, 255, font=f)
        x += f.getlength(ch) + gap
    x0, y0, x1, y1 = box
    tmp = tmp.resize((x1 - x0, y1 - y0), Image.LANCZOS)
    im.paste(Image.new("RGBA", tmp.size, rgb(colour) + (255,)), (x0, y0), tmp)


def grain(w, h, seed, coarse=8, amount=0.12):
    """Noise in a few sizes, 1 +- amount."""
    g = np.random.default_rng(seed)
    out = np.zeros((h, w), np.float32)
    k = 0.5
    s = coarse
    while s >= 1:
        t = Image.fromarray((g.random((h // s + 2, w // s + 2)) * 255).astype(np.uint8)).resize((w, h), Image.BICUBIC)
        out += (np.asarray(t, np.float32) / 255 - 0.5) * k
        k *= 0.6
        s //= 2
    return 1 + out * 2 * amount


def shade(im, k):
    a = np.asarray(im.convert("RGB"), np.float32) * k[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))


BOARD_SIZE = P.BOARD_SIZE
NUMBER_SIZE = (0.34, 0.28)


def pic_board():
    """NOW ASBESTOS FREE. On the 400 x 240 picture a letter of the long word
    is under five pixels wide from 3 m: so it is tall, and has room."""
    w, h = 480, int(480 * (BOARD_SIZE[1] - 0.03) / BOARD_SIZE[0])
    im = Image.new("RGBA", (w, h), rgb((0.95, 0.94, 0.90)) + (255,))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, w - 1, h - 1), outline=rgb((0.55, 0.36, 0.18)), width=8)
    y = lambda k: int(h * k)
    words(im, "NOW", (76, y(0.045), w - 76, y(0.24)), (0.80, 0.03, 0.03), track=0.04)
    words(im, "ASBESTOS", (16, y(0.29), w - 16, y(0.71)), (0.0, 0.0, 0.0), track=0.05)
    words(im, "FREE", (60, y(0.76), w - 60, y(0.955)), (0.0, 0.0, 0.0), track=0.04)
    return im


def pic_transom():
    """The sign in the window over door 22, a strip of the orange curtain under it."""
    w, h = 360, 180
    im = Image.new("RGBA", (w, h), rgb((0.88, 0.33, 0.08)) + (255,))
    x = np.arange(w)
    fold = 0.82 + 0.18 * np.sin(x / 7.0)
    im = shade(im, np.tile(fold, (h, 1)).astype(np.float32)).convert("RGBA")
    d = ImageDraw.Draw(im)
    d.rectangle((5, 5, w - 6, 146), fill=rgb((0.97, 0.96, 0.91)), outline=rgb((0.2, 0.2, 0.2)), width=3)
    words(im, "'t VOLKSHUIS", (15, 17, w - 16, 134), (0.0, 0.0, 0.0), track=0.04)
    return im


def pic_number():
    w, h = 144, int(144 * NUMBER_SIZE[1] / NUMBER_SIZE[0])
    im = Image.new("RGBA", (w, h), rgb((0.94, 0.94, 0.92)) + (255,))
    ImageDraw.Draw(im).rectangle((0, 0, w - 1, h - 1), outline=rgb((0.05, 0.05, 0.05)), width=5)
    words(im, "22", (22, 15, w - 22, h - 15), (0.0, 0.0, 0.0), "DejaVuSans-Bold.ttf", track=0.05)
    return im


NOTE_SIZE = (0.18, 0.27)


def pic_note():
    """A yellow paper taped beside the bell: the wiki of 2019, "doorbell is
    unreliable ... knock on some windows"."""
    w, h = 180, 270
    im = Image.new("RGBA", (w, h), rgb((0.95, 0.80, 0.16)) + (255,))
    for i, s in enumerate(("BELL", "DEAD", "KNOCK")):
        y = 22 + i * 80
        words(im, s, (12, y, w - 12, y + 64), (0.0, 0.0, 0.0), track=0.06)
    return im


def pic_bike(colour, flip=False):
    """A city bicycle from the side: 1.75 x 1.05 m, 200 px a metre."""
    S = 2
    im = Image.new("RGBA", (350 * S, 210 * S), rgb(colour) + (0,))
    d = ImageDraw.Draw(im)
    tyre, steel, c = rgb((0.02, 0.02, 0.02)) + (255,), rgb((0.45, 0.46, 0.48)) + (255,), rgb(colour) + (255,)

    def line(pts, fill, w):
        d.line([(x * S, y * S) for x, y in pts], fill=fill, width=w * S, joint="curve")

    for cx in (72, 278):
        cy, r = 140, 66
        for a in range(0, 180, 20):
            dx, dy = r * math.cos(math.radians(a)), r * math.sin(math.radians(a))
            line([(cx - dx, cy - dy), (cx + dx, cy + dy)], steel, 1)
        d.ellipse(((cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S), outline=tyre, width=6 * S)
        d.arc(((cx - r - 7) * S, (cy - r - 7) * S, (cx + r + 7) * S, (cy + r + 7) * S), 180 + 20, 360 + 10, fill=c, width=4 * S)
    seat, crank, head, rear, front = (128, 62), (150, 142), (238, 58), (72, 140), (278, 140)
    line([rear, crank, seat, head, crank], c, 6)
    line([rear, seat], c, 4)
    line([head, front], c, 5)
    line([head, (232, 30), (214, 26)], steel, 4)  # the handlebar
    line([(214, 26), (200, 30)], tyre, 6)
    line([seat, (124, 46)], steel, 4)
    line([(102, 44), (146, 44)], tyre, 9)  # the saddle
    line([(40, 78), (118, 78)], steel, 4)  # the carrier
    line([(60, 78), rear], steel, 3)
    line([rear, crank], tyre, 9)  # the chain's case
    d.ellipse(((crank[0] - 12) * S, (crank[1] - 12) * S, (crank[0] + 12) * S, (crank[1] + 12) * S), fill=tyre)
    line([crank, (166, 158)], steel, 3)
    line([(160, 158), (176, 158)], tyre, 5)
    line([(130, 150), (112, 204)], steel, 3)  # the stand
    d.ellipse((284 * S, 60 * S, 300 * S, 76 * S), fill=rgb((0.75, 0.75, 0.70)) + (255,))  # the lamp
    im = im.resize((350, 210), Image.LANCZOS)
    return im.transpose(Image.FLIP_LEFT_RIGHT) if flip else im


def pic_branches(w, h, seed, trunk, spread, levels, base=None, frost=True):
    """Bare branches from the middle of the foot, frost on their tops."""
    S = 2
    im = Image.new("RGBA", (w * S, h * S), (38, 30, 26, 0))
    d = ImageDraw.Draw(im)
    r = random.Random(seed)
    bark, white = (38, 30, 26, 255), (190, 205, 225, 255)

    def grow(x, y, a, length, width, lv):
        n = 3
        for _ in range(n):
            a += r.uniform(-0.22, 0.22)
            x1, y1 = x + math.sin(a) * length / n, y - math.cos(a) * length / n
            d.line((x, y, x1, y1), fill=bark, width=max(S, int(width)))
            if frost and width < 5 * S:
                d.line((x, y - S, x1, y1 - S), fill=white, width=S)
            x, y = x1, y1
        if lv == 0:
            return
        for i in range(r.randint(2, 3)):
            grow(x, y, a + r.uniform(-spread, spread), length * r.uniform(0.6, 0.8), width * 0.62, lv - 1)

    for x0, a0 in base or [(0.5, 0.0)]:
        grow(w * S * x0, h * S - 1, a0, h * S * trunk, w * S * 0.035, levels)
    return im.resize((w, h), Image.LANCZOS)


def pic_plant():
    """Long leaves on stems: 1.1 x 1.35 m."""
    S = 2
    w, h = 220 * S, 270 * S
    im = Image.new("RGBA", (w, h), (30, 70, 28, 0))
    d = ImageDraw.Draw(im)
    r = random.Random(5)
    for i in range(46):
        a = r.uniform(-1.25, 1.25)
        l = r.uniform(0.35, 0.98) * h * (1 - 0.35 * abs(a))
        x0, y0 = w / 2 + r.uniform(-8, 8) * S, h - 1 - r.uniform(0, 0.25) * h
        x1, y1 = x0 + math.sin(a) * l, max(4, y0 - math.cos(a) * l)
        bend = r.uniform(-0.25, 0.25) * l
        mx, my = (x0 + x1) / 2 + bend * math.cos(a), (y0 + y1) / 2 + bend * math.sin(a)
        g = r.uniform(0.6, 1.25)
        col = rgb((0.10 * g, 0.34 * g, 0.09 * g)) + (255,)
        wd = r.uniform(7, 13) * S
        nx, ny = math.cos(a) * wd, math.sin(a) * wd
        d.polygon([(x0, y0), (mx - nx, my - ny), (x1, y1), (mx + nx, my + ny)], fill=col)
        d.line((x0, y0, mx, my, x1, y1), fill=rgb((0.16 * g, 0.42 * g, 0.12 * g)) + (255,), width=S)
    return im.resize((w // S, h // S), Image.LANCZOS)


def pic_blobs():
    """The white wall: painted bricks, large dark red shapes. 200 px a metre,
    from the street wall (left) to the back wall."""
    w, h = int((KY1 - KY0) * 200), int(CZ * 200)
    S = 2
    red = Image.new("L", (w * S, h * S), 0)
    d = ImageDraw.Draw(red)

    def oval(cx, cy, rx, ry, turn, val=255):
        pts = []
        for i in range(48):
            a = 2 * math.pi * i / 48
            x, y = rx * math.cos(a), ry * math.sin(a) * (1 - 0.35 * math.cos(a))
            pts.append(((cx + x * math.cos(turn) - y * math.sin(turn)) * S, (cy + x * math.sin(turn) + y * math.cos(turn)) * S))
        d.polygon(pts, fill=val)

    oval(150, 120, 170, 60, 0.3)
    oval(400, 300, 230, 62, -1.35)
    oval(590, 110, 190, 66, 0.22)
    oval(640, 420, 190, 70, -0.35)
    oval(880, 250, 235, 64, -1.15)
    oval(1120, 95, 260, 74, 0.10)
    oval(1170, 350, 120, 120, 0.0)  # a crescent
    oval(1205, 322, 118, 104, 0.0, 0)
    oval(1430, 300, 245, 70, 1.20)
    oval(1660, 120, 170, 62, -0.30)
    oval(1780, 400, 200, 66, 0.45)
    red = red.resize((w, h), Image.LANCZOS)
    a = np.asarray(red, np.float32)[..., None] / 255
    white, dark = np.array([0.88, 0.87, 0.83], np.float32), np.array([0.40, 0.035, 0.045], np.float32)
    img = white * (1 - a) + dark * a
    joint = np.ones((h, w), np.float32)
    joint[::13] *= 0.80
    for row in range(h // 13 + 1):
        joint[row * 13:row * 13 + 13, (row % 2) * 22::44] *= 0.84
    img = img * (joint * grain(w, h, 3, 16, 0.05))[..., None]
    return Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8))


def pic_floor():
    """Bare concrete, stains, a worn red line: the floor of all rooms. 100 px
    a metre."""
    w, h = int((IX1 - IX0) * 100), int((IY1 - IY0) * 100)
    k = grain(w, h, 11, 64, 0.16) * grain(w, h, 12, 4, 0.05)
    img = np.array([0.40, 0.36, 0.30], np.float32) * k[..., None]
    g = np.random.default_rng(13)
    stain = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(stain)
    for _ in range(42):
        x, y, r = g.integers(0, w), g.integers(0, h), g.integers(8, 46)
        d.ellipse((x - r, y - r * 0.7, x + r, y + r * 0.7), fill=int(g.integers(30, 90)))
    for _ in range(11):  # cracks
        x, y = g.integers(0, w), g.integers(0, h)
        pts = [(x, y)]
        for _ in range(12):
            x, y = x + g.integers(-30, 60), y + g.integers(-25, 25)
            pts.append((x, y))
        d.line(pts, fill=110, width=1)
    stain = np.asarray(stain.filter(ImageFilter.GaussianBlur(1.5)), np.float32) / 255
    img *= (1 - 0.55 * stain)[..., None]
    line = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(line)

    def px(x, y):  # metres to the picture
        return ((x - IX0) * 100, (IY1 - y) * 100)

    # round the desks; and across the bar's room, from the hall to the bar
    a0, a1, b0, b1 = P.DESKS[0] - 1.15, P.DESKS[1] + 1.15, P.DESKS[2] - 1.35, P.DESKS[3] + 0.95
    d.line([px(a0, b1), px(a0, b0), px(a1, b0), px(a1, b1), px(a0, b1)], fill=255, width=9, joint="curve")
    d.line([px(MX0, 3.75), px(OX1 + 0.25, 3.75), px(OX1 + 0.25, P.BAR[2] - 0.2)], fill=255, width=9, joint="curve")
    worn = np.clip((grain(w, h, 14, 8, 0.5) - 0.72) * 2.6, 0, 1)
    a = np.asarray(line.filter(ImageFilter.GaussianBlur(0.8)), np.float32) / 255 * worn
    img = img * (1 - a[..., None]) + np.array([0.62, 0.13, 0.10], np.float32) * k[..., None] * a[..., None]
    return Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8))


def pic_ceiling():
    """A system ceiling: tiles of 0.6 m, a few gone. 100 px a metre."""
    w, h = int((IX1 - IX0) * 100), int((IY1 - IY0) * 100)
    img = np.ones((h, w, 3), np.float32) * np.array([0.70, 0.68, 0.62], np.float32) * grain(w, h, 21, 2, 0.05)[..., None]
    g = np.random.default_rng(22)
    for j in range(h // 60 + 1):
        for i in range(w // 60 + 1):
            v = g.random()
            k = 0.06 if v < 0.035 else 0.78 if v < 0.10 else 1.0 + 0.06 * (g.random() - 0.5)
            img[j * 60:j * 60 + 60, i * 60:i * 60 + 60] *= k
    img[::60] *= 0.55
    img[1::60] *= 0.8
    img[:, ::60] *= 0.55
    img[:, 1::60] *= 0.8
    return Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8))


def pic_ghost():
    """The blue one's skin: a body, two eyes that look to the door."""
    w, h = 112, 132
    im = Image.new("RGB", (w, h), rgb((0.07, 0.30, 0.85)))
    d = ImageDraw.Draw(im)
    for cx in (36, 80):
        d.ellipse((cx - 15, 34, cx + 15, 74), fill=rgb((0.95, 0.95, 0.95)))
        d.ellipse((cx - 1, 48, cx + 14, 68), fill=rgb((0.02, 0.03, 0.12)))
    return im


def pic_orange():
    """The curtain behind the glass of door 22."""
    w, h = 144, 240
    x = np.arange(w)
    fold = 0.74 + 0.20 * np.sin(x / 6.5) + 0.06 * np.sin(x / 2.1)
    return shade(Image.new("RGB", (w, h), rgb((0.92, 0.27, 0.05))), np.tile(fold, (h, 1)).astype(np.float32))


def pic_poster(kind):
    """For the walls: 0.6 x 0.85 m."""
    w, h = 180, 255
    if kind == 0:
        im = Image.new("RGB", (w, h), rgb((0.93, 0.80, 0.12)))
        words(im, "YO", (22, 26, w - 22, 118), (0.05, 0.05, 0.05))
        words(im, "LO", (22, 136, w - 22, 228), (0.05, 0.05, 0.05))
    elif kind == 1:
        im = Image.new("RGB", (w, h), rgb((0.90, 0.88, 0.80)))
        d = ImageDraw.Draw(im)
        d.ellipse((24, 30, w - 24, 162), fill=rgb((0.75, 0.06, 0.06)))
        for i in range(4):
            d.rectangle((24, 178 + i * 16, w - 24 - i * 26, 186 + i * 16), fill=rgb((0.08, 0.08, 0.10)))
    elif kind == 3:
        im = Image.new("RGB", (w, h), rgb((0.04, 0.03, 0.09)))
        d = ImageDraw.Draw(im)
        for i in range(9):
            c = colorsys.hsv_to_rgb(i / 9, 0.75, 0.95)
            r = 84 - i * 9
            d.ellipse((w // 2 - r + i * 3, 110 - r, w // 2 + r + i * 3, 110 + r), outline=rgb(c), width=5)
        d.rectangle((24, 214, w - 24, 222), fill=rgb((0.9, 0.9, 0.9)))
        d.rectangle((48, 230, w - 48, 236), fill=rgb((0.9, 0.9, 0.9)))
    else:
        im = Image.new("RGB", (w, h), rgb((0.02, 0.16, 0.10)))
        d = ImageDraw.Draw(im)
        r = random.Random(8)
        for i in range(15):
            x, y = r.randrange(16, w - 16, 12), r.randrange(16, h - 16, 12)
            x1, y1 = r.randrange(16, w - 16, 12), r.randrange(16, h - 16, 12)
            m = min(abs(x1 - x), abs(y1 - y))
            q = (x + (m if x1 > x else -m), y + (m if y1 > y else -m))
            d.line([(x, y), q, (x1, y1)], fill=rgb((0.20, 0.75, 0.40)), width=4)
            for cx, cy in ((x, y), (x1, y1)):
                d.ellipse((cx - 6, cy - 6, cx + 6, cy + 6), fill=rgb((0.85, 0.70, 0.25)))
        d.rectangle((62, 96, 118, 152), fill=rgb((0.03, 0.03, 0.03)))
    return im


def pic_dartboard():
    im = Image.new("RGB", (120, 120), rgb((0.03, 0.03, 0.03)))
    d = ImageDraw.Draw(im)
    for r, c in ((46, ((0.05, 0.35, 0.12), (0.70, 0.06, 0.05))), (42, ((0.85, 0.80, 0.62), (0.05, 0.05, 0.05))),
                 (27, ((0.05, 0.35, 0.12), (0.70, 0.06, 0.05))), (23, ((0.85, 0.80, 0.62), (0.05, 0.05, 0.05)))):
        for i in range(20):
            d.pieslice((60 - r, 60 - r, 60 + r, 60 + r), i * 18 - 9, i * 18 + 9, fill=rgb(c[i % 2]))
    d.ellipse((54, 54, 66, 66), fill=rgb((0.05, 0.35, 0.12)))
    d.ellipse((57, 57, 63, 63), fill=rgb((0.70, 0.06, 0.05)))
    return im


def pic_coat(kind, colour):
    """A coat on its hook, spread out: sleeves at the sides, a collar, folds."""
    w, h = 96, 200
    x, y = np.arange(w) / w, np.arange(h)[:, None] / h
    r = np.random.default_rng(50 + kind)
    k = 0.80 + 0.20 * np.sin(x * 23 + kind + 1.5 * np.sin(y * 3 + kind)) * np.clip(y * 1.6, 0.2, 1)
    k = k * grain(w, h, 51 + kind, 8, 0.10)
    for s in (0.20, 0.80):  # where a sleeve hangs against the body
        k = k * (1 - 0.65 * np.exp(-((x - s - 0.02 * np.sin(y * 5)) / 0.018) ** 2) * (y > 0.10))
    im = shade(Image.new("RGB", (w, h), rgb(colour)), k.astype(np.float32))
    d = ImageDraw.Draw(im)
    light, dark = rgb([min(1, c * 1.8 + 0.05) for c in colour]), rgb([c * 0.35 for c in colour])
    d.polygon([(30, 0), (66, 0), (58, 26), (48, 14), (38, 26)], fill=dark)  # the collar
    d.line((48, 16, 48, h), fill=dark, width=2)
    if kind == 0:  # buttons, pockets
        for yy in range(36, h - 20, 34):
            d.ellipse((51, yy, 56, yy + 5), fill=light)
        for a, b in ((26, 42), (56, 72)):
            d.rectangle((a, 120, b, 124), fill=dark)
    elif kind == 1:  # quilted
        for yy in range(30, h, 22):
            d.line((20, yy, 76, yy), fill=dark, width=2)
            d.line((20, yy + 2, 76, yy + 2), fill=light, width=1)
    else:  # a hood's string, a band below, a print on the back
        d.ellipse((28, 2, 68, 44), outline=dark, width=3)
        d.line((42, 30, 42, 66), fill=light, width=2)
        d.line((54, 30, 54, 60), fill=light, width=2)
        d.rectangle((20, h - 16, 76, h), fill=dark)
    return im


def pic_pegboard():
    """Tools on a board: 2.4 x 0.9 m."""
    w, h = 480, 180
    im = Image.new("RGB", (w, h), rgb((0.50, 0.38, 0.24)))
    d = ImageDraw.Draw(im)
    for y in range(8, h, 12):
        for x in range(8, w, 12):
            d.point((x, y), fill=rgb((0.2, 0.14, 0.08)))
    r = random.Random(17)
    x = 16
    while x < w - 30:
        k, l = r.choice("wspchr"), r.randint(60, 120)
        c = rgb(r.choice(((0.75, 0.08, 0.05), (0.90, 0.70, 0.05), (0.08, 0.20, 0.60), (0.06, 0.06, 0.07))))
        steel = rgb((0.62, 0.64, 0.66))
        if k in "sp":  # a screwdriver
            d.rectangle((x, 20, x + 9, 20 + l // 2), fill=c)
            d.rectangle((x + 3, 20 + l // 2, x + 6, 20 + l), fill=steel)
            x += 20
        elif k == "w":  # a spanner
            d.rectangle((x + 5, 26, x + 11, 20 + l), fill=steel)
            d.ellipse((x, 16, x + 16, 32), fill=steel)
            d.ellipse((x + 1, 12 + l, x + 15, 26 + l), fill=steel)
            x += 26
        elif k == "c":  # pliers
            d.polygon([(x + 10, 20), (x + 16, 46), (x + 8, 46)], fill=steel)
            d.line((x + 12, 44, x + 2, 20 + l), fill=c, width=6)
            d.line((x + 12, 44, x + 22, 20 + l), fill=c, width=6)
            x += 34
        elif k == "h":  # a hammer
            d.rectangle((x + 14, 28, x + 20, 20 + l), fill=rgb((0.60, 0.38, 0.18)))
            d.rectangle((x, 18, x + 34, 32), fill=steel)
            x += 44
        else:  # a roll of wire
            d.ellipse((x, 24, x + 46, 70), outline=c, width=10)
            d.ellipse((x + 2, 88, x + 44, 130), outline=rgb((0.75, 0.40, 0.12)), width=9)
            x += 56
    return im


def pic_cabinet(drawers, colour):
    """The front of a filing cabinet, 0.46 m wide."""
    w, h = 92, 260
    im = Image.new("RGB", (w, h), rgb(colour))
    d = ImageDraw.Draw(im)
    dh = (h - 12) // drawers
    for i in range(drawers):
        y = 6 + i * dh
        d.rectangle((4, y, w - 5, y + dh - 5), outline=rgb([c * 0.45 for c in colour]), width=2)
        d.rectangle((w // 2 - 16, y + 10, w // 2 + 16, y + 15), fill=rgb((0.10, 0.10, 0.11)))
        d.rectangle((w // 2 - 14, y + 20, w // 2 + 14, y + 31), fill=rgb((0.90, 0.89, 0.82)))
    return im


def pic_arcade(part):
    """Our own machine, of no make: blocks and a small boat among the stars;
    stripes over it. The picture on its screen only lights the machine: the
    demo shows the game of src/set.c."""
    if part == "marquee":
        im = Image.new("RGB", (180, 64))
        d = ImageDraw.Draw(im)
        for i in range(9):
            c = colorsys.hsv_to_rgb(0.50 + i * 0.055, 0.9, 1.0)
            d.polygon([(i * 24 - 24, 64), (i * 24 + 8, 0), (i * 24 + 32, 0), (i * 24, 64)], fill=rgb(c))
        return im
    if part == "side":
        im = Image.new("RGB", (160, 420), rgb((0.05, 0.04, 0.12)))
        d = ImageDraw.Draw(im)
        for i, c in enumerate(((0.95, 0.15, 0.45), (1.0, 0.55, 0.10), (0.15, 0.70, 0.95))):
            d.line([(0, 330 - i * 34), (60, 270 - i * 34), (60, 190 - i * 34), (160, 90 - i * 34)], fill=rgb(c), width=18, joint="curve")
        return im
    im = Image.new("RGB", (150, 120), rgb((0.01, 0.01, 0.05)))
    d = ImageDraw.Draw(im)
    r = random.Random(12)
    for _ in range(40):
        x, y = r.randrange(150), r.randrange(120)
        d.point((x, y), fill=rgb((0.7, 0.7, 0.9)))
    for j in range(3):
        for i in range(8):
            if r.random() < 0.8:
                d.rectangle((10 + i * 17, 18 + j * 11, 22 + i * 17, 24 + j * 11), fill=rgb(colorsys.hsv_to_rgb(j * 0.17 + 0.02, 0.85, 1.0)))
    d.polygon([(70, 108), (78, 92), (86, 108)], fill=rgb((0.3, 1.0, 0.9)))
    d.rectangle((77, 66, 79, 80), fill=rgb((1.0, 1.0, 0.4)))
    d.rectangle((6, 4, 46, 9), fill=rgb((1.0, 0.3, 0.3)))
    d.rectangle((104, 4, 144, 9), fill=rgb((0.9, 0.9, 0.9)))
    return im


def pic_fridge():
    """A glass door, the light on, rows of mate: 0.65 x 1.7 m."""
    w, h = 130, 340
    im = Image.new("RGB", (w, h), rgb((0.60, 0.72, 0.80)))
    d = ImageDraw.Draw(im)
    for j in range(5):
        y = 62 + j * 64
        for i in range(8):
            x = 9 + i * 14
            d.rectangle((x, y - 30, x + 10, y), fill=rgb((0.55, 0.25, 0.04)))
            d.rectangle((x + 3, y - 46, x + 7, y - 30), fill=rgb((0.55, 0.25, 0.04)))
            d.rectangle((x, y - 22, x + 10, y - 8), fill=rgb((0.97, 0.76, 0.10)))
            d.rectangle((x + 3, y - 18, x + 7, y - 12), fill=rgb((0.05, 0.07, 0.32)))
        d.rectangle((4, y + 1, w - 5, y + 5), fill=rgb((0.85, 0.88, 0.90)))
    d.rectangle((0, 0, w - 1, h - 1), outline=rgb((0.05, 0.05, 0.06)), width=5)
    return im


def pic_drawers(seed):
    """A shelf unit with small drawers for parts: 1.4 x 2.2 m."""
    w, h = 280, 440
    r = random.Random(seed)
    im = Image.new("RGB", (w, h), rgb((0.20, 0.21, 0.23)))
    d = ImageDraw.Draw(im)
    y = 6
    while y < h - 30:
        kind = r.choice("ddddbs")
        rows = {"d": r.choice((40, 60)), "b": 54, "s": 70}[kind]
        if y + rows > h - 6:
            rows = h - 6 - y
        if kind == "d":  # small drawers, a clear front with something in it
            cw, ch = r.choice((14, 20, 28)), 10
            tint = r.choice(((0.55, 0.62, 0.70), (0.62, 0.60, 0.52), (0.45, 0.55, 0.68)))
            for yy in range(y, y + rows - ch + 1, ch):
                for xx in range(6, w - 6 - cw + 1, cw):
                    g = r.uniform(0.55, 1.1)
                    d.rectangle((xx, yy, xx + cw - 2, yy + ch - 2), fill=rgb([c * g for c in tint]))
                    d.line((xx + cw // 2 - 2, yy + ch - 3, xx + cw // 2 + 1, yy + ch - 3), fill=rgb((0.1, 0.1, 0.1)))
        elif kind == "b":  # open bins: red, yellow, blue
            cw = 34
            for xx in range(6, w - 6 - cw + 1, cw):
                c = r.choice(((0.70, 0.08, 0.06), (0.85, 0.65, 0.05), (0.08, 0.22, 0.60), (0.12, 0.42, 0.16)))
                d.rectangle((xx, y + 14, xx + cw - 3, y + rows - 4), fill=rgb(c))
                d.rectangle((xx + 3, y + 14, xx + cw - 6, y + 26), fill=rgb([v * 0.35 for v in c]))
        else:  # a shelf with boxes
            xx = 8
            d.rectangle((6, y, w - 7, y + rows - 4), fill=rgb((0.07, 0.07, 0.08)))
            while xx < w - 40:
                bw, bh = r.randint(24, 60), r.randint(max(8, rows // 2), max(9, rows - 10))
                c = r.choice(((0.55, 0.40, 0.24), (0.62, 0.46, 0.28), (0.80, 0.80, 0.76), (0.15, 0.25, 0.5), (0.5, 0.1, 0.1)))
                d.rectangle((xx, y + rows - 4 - bh, min(w - 8, xx + bw), y + rows - 5), fill=rgb(c))
                xx += bw + r.randint(2, 8)
        y += rows + 4
    return im


def pic_screen(kind, seed=0):
    """What a monitor shows: 216 x 132. It lights the desk and the one who sits
    there in the bake; the demo shows what src/set.c draws in its place
    (pack.py, screen_places(): change the screens' places there too)."""
    w, h = 216, 132
    r = random.Random(seed)
    if kind == "terminal":
        im = Image.new("RGB", (w, h), rgb((0.01, 0.03, 0.02)))
        d = ImageDraw.Draw(im)
        for y in range(6, h - 6, 7):
            x = 6
            for _ in range(r.randint(1, 6)):
                l = r.randint(6, 40)
                d.rectangle((x, y, x + l, y + 3), fill=rgb((0.15, 0.95, 0.30) if r.random() < 0.8 else (0.9, 0.9, 0.5)))
                x += l + 5
                if x > w - 50:
                    break
    elif kind == "code":
        im = Image.new("RGB", (w, h), rgb((0.05, 0.06, 0.13)))
        d = ImageDraw.Draw(im)
        d.rectangle((0, 0, 40, h), fill=rgb((0.08, 0.09, 0.18)))
        ind = 0
        for y in range(6, h - 6, 7):
            ind = max(0, min(4, ind + r.choice((-1, 0, 0, 1))))
            x = 46 + ind * 10
            for _ in range(r.randint(1, 5)):
                l = r.randint(5, 30)
                d.rectangle((x, y, x + l, y + 3), fill=rgb(r.choice(((0.95, 0.45, 0.25), (0.45, 0.75, 1.0), (0.85, 0.85, 0.90), (0.65, 0.95, 0.45), (0.85, 0.5, 0.95)))))
                x += l + 4
                if x > w - 40:
                    break
    elif kind == "scope":
        im = Image.new("RGB", (w, h), rgb((0.0, 0.02, 0.03)))
        d = ImageDraw.Draw(im)
        for x in range(0, w, 27):
            d.line((x, 0, x, h), fill=rgb((0.05, 0.18, 0.16)))
        for y in range(0, h, 22):
            d.line((0, y, w, y), fill=rgb((0.05, 0.18, 0.16)))
        d.line([(x, h / 2 - 38 * math.sin(x / 11.0) * math.exp(-((x - 108) / 90.0) ** 2)) for x in range(w)], fill=rgb((0.95, 0.9, 0.2)), width=2)
        d.line([(x, h / 2 + 30 + 9 * (1 if (x // 24) % 2 else -1)) for x in range(w)], fill=rgb((0.2, 0.9, 0.95)), width=2)
    else:  # a desktop
        g = np.linspace(0, 1, w, dtype=np.float32)[None, :, None] * np.ones((h, 1, 1), np.float32)
        a = np.array([0.20, 0.10, 0.45], np.float32) * (1 - g) + np.array([0.05, 0.35, 0.55], np.float32) * g
        im = Image.fromarray((a * 255).astype(np.uint8))
        d = ImageDraw.Draw(im)
        d.rectangle((20, 16, 120, 86), fill=rgb((0.90, 0.90, 0.88)), outline=rgb((0.2, 0.2, 0.3)))
        d.rectangle((20, 16, 120, 24), fill=rgb((0.25, 0.3, 0.6)))
        d.rectangle((96, 50, 196, 116), fill=rgb((0.06, 0.06, 0.08)), outline=rgb((0.4, 0.4, 0.5)))
        for y in range(58, 110, 7):
            d.rectangle((102, y, 102 + r.randint(10, 80), y + 3), fill=rgb((0.3, 0.9, 0.4)))
    return im


def pic_keys():
    im = Image.new("RGB", (176, 60), rgb((0.05, 0.05, 0.06)))
    d = ImageDraw.Draw(im)
    for j in range(5):
        for i in range(15):
            d.rectangle((6 + i * 11, 5 + j * 10, 14 + i * 11, 12 + j * 10), fill=rgb((0.22, 0.22, 0.24)))
    d.rectangle((50, 45, 116, 52), fill=rgb((0.22, 0.22, 0.24)))
    return im


def pic_purple():
    """The screen that hangs from the ceiling: purple, glowing."""
    w, h = 300, 180
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    r = np.hypot((x - 150) / 190, (y - 80) / 120)
    a = np.clip(1.15 - r, 0.25, 1)[..., None]
    img = np.array([0.62, 0.22, 1.0], np.float32) * a + np.array([0.9, 0.5, 1.0], np.float32) * np.clip(0.4 - r, 0, 1)[..., None]
    im = Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(im)
    for i in range(5):
        d.rectangle((40, 40 + i * 20, 40 + (190, 120, 160, 90, 140)[i], 48 + i * 20), fill=rgb((0.95, 0.80, 1.0)))
    return im


def pic_planning():
    """The whiteboard: the week, as the wiki of 2017 had it. 1.5 x 1.0 m."""
    w, h = 600, 400
    im = Image.new("RGBA", (w, h), rgb((0.93, 0.94, 0.93)) + (255,))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, w - 1, h - 1), outline=rgb((0.55, 0.56, 0.58)), width=8)
    hand = "DejaVuSans-BoldOblique.ttf"
    words(im, "NURD & NEW", (40, 24, 400, 84), (0.05, 0.15, 0.6), hand)
    d.line((40, 92, 410, 96), fill=rgb((0.05, 0.15, 0.6)), width=4)
    rows = ["29  sleep", "30  sleep", "31  sleep & wakeup", " 1  sleep", " 2  sleep", " 3  yolo"]
    for i, s in enumerate(rows):
        red = "yolo" in s or "wakeup" in s
        words(im, s, (50, 112 + i * 46, 50 + len(s) * 24, 148 + i * 46), (0.75, 0.05, 0.05) if red else (0.06, 0.06, 0.08), hand)
    d.ellipse((470, 150, 560, 240), outline=rgb((0.1, 0.5, 0.15)), width=5)
    d.line((490, 195, 510, 218, 545, 170), fill=rgb((0.1, 0.5, 0.15)), width=6)
    return im


def pic_label():
    """Round a bottle of mate: yellow, a dark blue oval, twice."""
    w, h = 160, 48
    im = Image.new("RGB", (w, h), rgb((0.97, 0.74, 0.10)))
    d = ImageDraw.Draw(im)
    blue = rgb((0.05, 0.07, 0.32))
    d.rectangle((0, 0, w, 4), fill=blue)
    d.rectangle((0, h - 5, w, h), fill=blue)
    for cx in (40, 120):
        d.ellipse((cx - 22, 9, cx + 22, h - 10), fill=blue)
        d.ellipse((cx - 9, 16, cx + 9, h - 17), fill=rgb((0.95, 0.93, 0.85)))
    return im


def pic_crate(top):
    """A crate of mate: its side, or from above: empty, but for one bottle."""
    blue, light = (0.06, 0.12, 0.42), (0.95, 0.75, 0.12)
    if top:
        im = Image.new("RGB", (160, 120), rgb((0.10, 0.22, 0.70)))
        d = ImageDraw.Draw(im)
        for j in range(3):
            for i in range(4):
                x, y = 9 + i * 37, 9 + j * 35
                d.rectangle((x, y, x + 30, y + 31), fill=rgb((0.004, 0.005, 0.012)))
                d.rectangle((x, y, x + 30, y + 6), fill=rgb((0.03, 0.06, 0.22)))  # the far side of the hole
        return im
    im = Image.new("RGB", (160, 108), rgb(blue))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, 159, 107), outline=rgb((0.03, 0.06, 0.22)), width=3)
    d.rectangle((14, 52, 146, 94), fill=rgb(light))
    d.ellipse((58, 58, 102, 88), fill=rgb(blue))
    d.rounded_rectangle((52, 14, 108, 34), 8, fill=rgb((0.01, 0.01, 0.03)))
    return im


def pic_bottles(seed):
    """A row of bottles on a shelf, with gaps: 1.4 x 0.32 m."""
    S = 3
    w, h = 280 * S, 64 * S
    im = Image.new("RGBA", (w, h), (40, 30, 10, 0))
    d = ImageDraw.Draw(im)
    r = random.Random(seed)
    x = 6 * S
    while x < w - 22 * S:
        bw, bh = r.randint(11, 16) * S, r.randint(40, 60) * S
        c = r.choice(((0.10, 0.32, 0.10), (0.36, 0.17, 0.04), (0.55, 0.30, 0.05), (0.70, 0.72, 0.70), (0.05, 0.10, 0.30), (0.50, 0.05, 0.08)))
        neck = bw // 3
        d.rectangle((x, h - int(bh * 0.62), x + bw, h - 1), fill=rgb(c) + (255,))
        d.polygon([(x, h - int(bh * 0.62)), (x + bw // 2 - neck // 2, h - int(bh * 0.80)), (x + bw // 2 + neck // 2, h - int(bh * 0.80)),
                   (x + bw, h - int(bh * 0.62))], fill=rgb(c) + (255,))
        d.rectangle((x + bw // 2 - neck // 2, h - bh, x + bw // 2 + neck // 2, h - int(bh * 0.80)), fill=rgb(c) + (255,))
        d.rectangle((x + bw // 2 - neck // 2, h - bh, x + bw // 2 + neck // 2, h - bh + 3 * S), fill=rgb((0.8, 0.7, 0.2)) + (255,))
        lab = r.choice(((0.95, 0.75, 0.12), (0.9, 0.9, 0.85), (0.8, 0.15, 0.1), None))
        if lab:
            d.rectangle((x, h - int(bh * 0.45), x + bw, h - int(bh * 0.16)), fill=rgb(lab) + (255,))
        d.line((x + S, h - int(bh * 0.60), x + S, h - 2 * S), fill=rgb([min(1, v * 1.8 + 0.1) for v in c]) + (255,), width=S)
        x += bw + r.randint(2, 9) * S
    return im.resize((w // S, h // S), Image.LANCZOS)


def pic_rainbow():
    im = Image.new("RGB", (256, 4))
    for x in range(256):
        c = colorsys.hsv_to_rgb(x / 256.0, 1.0, 1.0)
        for y in range(4):
            im.putpixel((x, y), rgb(c))
    return im


BAR_PX = 128  # a metre, for the two pictures of the bar's front


def pic_bar_wood(length, height):
    """Upright planks of 10 cm, each its own brown, a dark joint between them."""
    w, h = int(length * BAR_PX), int(height * BAR_PX)
    g = np.random.default_rng(31)
    x = np.arange(w) / BAR_PX
    plank = np.floor(x / 0.10).astype(int)
    tone = g.uniform(0.78, 1.0, plank.max() + 1)[plank]
    joint = np.where((x / 0.10) % 1.0 < 0.08, 0.45, 1.0)
    k = (tone * joint)[None, :] * grain(w, h, 32, 4, 0.06)
    img = np.array([0.50, 0.35, 0.27], np.float32) * k[..., None]
    return Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8))


def pic_bar_glow(length, height, turn=0):
    """The LEDs' light on the bar's front, as ref/bar-rainbow-leds.gif has
    it: each LED throws a streak of its own colour down the wood, strongest
    under the counter. Lamps so near a wall light only its top, so this is
    painted. `turn`: the colours 120 degrees further a step."""
    w, h = int(length * BAR_PX), int(height * BAR_PX)
    g = np.random.default_rng(33)
    u = (np.arange(w) + 0.5) / w
    hue = np.array([colorsys.hsv_to_rgb((v + turn / 3.0) % 1.0, 1.0, 1.0) for v in u], np.float32)
    led = np.floor(np.arange(w) / (BAR_PX / 30.0)).astype(int)  # 30 LEDs a metre
    streak = g.uniform(0.55, 1.0, led.max() + 1)[led]
    v = 1.0 - (np.arange(h) + 0.5) / h  # 1 under the counter, 0 at the floor
    down = 0.14 + 0.86 * v ** 2.0
    wood = np.asarray(pic_bar_wood(length, height).convert("L"), np.float32) / 255
    k = down[:, None] * streak[None, :] * (0.45 + 0.55 * wood / wood.max())
    img = hue[None, :, :] * k[..., None]
    return Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8))


# ---------------------------------------------------------------- parts

PIECES = [0]


def new_piece():
    PIECES[0] += 1
    return PIECES[0]


class Part:
    """Faces gathered into one object. Every face is wound against the clock
    as seen from where it shows; sheets are cut into pieces of at most `cell`
    metres, because the demo's renderer wants no huge triangles."""

    def __init__(self, name, atlas, dens=1.0, mode=OPAQUE, two=0, cell=2.0, fine=0, group=None, texels=0):
        """`texels`: so many texels a metre whatever the atlas' size, and the
        texels lie on a grid from each sheet's first corner: for bricks and
        for text. `fine`: text; chunks of its own, and pack.py softens it."""
        self.name, self.atlas, self.dens, self.mode, self.two, self.cell, self.fine = name, atlas, dens, mode, two, cell, fine
        self.texels = texels
        self.group = (Z_STREET if atlas == "street" else ZONE[0]) if group is None else group  # fine: FINE times as many texels
        self.v, self.f, self.uv, self.fm, self.mats = [], [], [], [], []
        self.lm, self.pc = [], []  # where each face lies in its piece of the atlas, in metres; which piece

    def face(self, pts, material, uvs=None, lm=None, piece=None):
        """`lm`, `piece`: for faces that share a piece; without them the face
        is flat and a piece by itself."""
        pts = [Vector(p) for p in pts]
        if lm is None:
            n = len(pts)
            ex = max((pts[(i + 1) % n] - pts[i] for i in range(n)), key=lambda e: e.length).normalized()
            up = sum(((pts[i] - pts[0]).cross(pts[i + 1] - pts[0]) for i in range(1, n - 1)), Vector())
            ey = up.normalized().cross(ex)
            lm = [((q - pts[0]).dot(ex), (q - pts[0]).dot(ey)) for q in pts]
        b = len(self.v)
        self.v += pts
        self.f.append(tuple(range(b, b + len(pts))))
        self.uv.append(list(uvs) if uvs else [(0.0, 0.0)] * len(pts))
        self.lm.append(list(lm))
        self.pc.append(new_piece() if piece is None else piece)
        if material not in self.mats:
            self.mats.append(material)
        self.fm.append(self.mats.index(material))

    def sheet(self, p0, du, dv, material, cell=None, holes=(), uv=(0, 0, 1, 1), more_u=(), more_v=()):
        """A flat rectangle from p0 along du and dv, seen from du x dv; `holes`
        (a0, a1, b0, b1 in metres along du and dv) stay open; the picture's
        part `uv` goes over all of it."""
        p0, du, dv = Vector(p0), Vector(du), Vector(dv)
        lu, lv = du.length, dv.length
        cell = cell or self.cell
        us = cuts(0, lu, cell, [h[0] for h in holes] + [h[1] for h in holes] + list(more_u))
        vs = cuts(0, lv, cell, [h[2] for h in holes] + [h[3] for h in holes] + list(more_v))
        below = {}  # the runs of the row before: with the same ends they are one piece
        for j in range(len(vs) - 1):
            b = (vs[j] + vs[j + 1]) / 2
            there = [not any(h[0] < (us[i] + us[i + 1]) / 2 < h[1] and h[2] < b < h[3] for h in holes) for i in range(len(us) - 1)]
            runs, i = {}, 0
            while i < len(there):
                if not there[i]:
                    i += 1
                    continue
                i0 = i
                while i < len(there) and there[i] and us[i + 1] - us[i0] <= MOST + 1e-6:
                    i += 1
                i = max(i, i0 + 1)
                runs[(i0, i)] = below[(i0, i)] if (i0, i) in below else new_piece()
            below = runs
            for (i0, i1), piece in runs.items():
                for i in range(i0, i1):
                    c = [(us[i], vs[j]), (us[i + 1], vs[j]), (us[i + 1], vs[j + 1]), (us[i], vs[j + 1])]
                    self.face([p0 + du * (s / lu) + dv * (t / lv) for s, t in c], material,
                              [(uv[0] + (uv[2] - uv[0]) * s / lu, uv[1] + (uv[3] - uv[1]) * t / lv) for s, t in c], c, piece)

    def box(self, x0, x1, y0, y1, z0, z1, material, faces="xXyYzZ", pics=None, cell=None):
        """Small letters: the faces that look to -x, -y, -z; capitals: to +."""
        dx, dy, dz = x1 - x0, y1 - y0, z1 - z0
        how = {
            "Z": ((x0, y0, z1), (dx, 0, 0), (0, dy, 0)), "z": ((x0, y1, z0), (dx, 0, 0), (0, -dy, 0)),
            "y": ((x0, y0, z0), (dx, 0, 0), (0, 0, dz)), "Y": ((x1, y1, z0), (-dx, 0, 0), (0, 0, dz)),
            "x": ((x0, y1, z0), (0, -dy, 0), (0, 0, dz)), "X": ((x1, y0, z0), (0, dy, 0), (0, 0, dz)),
        }
        for k in faces:
            self.sheet(*how[k], (pics or {}).get(k, material), cell)

    def rod(self, a, b, r0, r1, material, sides=6, caps=True):
        """Its skin is one piece, rolled out."""
        a, b = Vector(a), Vector(b)
        length = (b - a).length
        n = max(1, math.ceil(length / self.cell - 1e-6))
        d = (b - a).normalized()
        s = d.orthogonal().normalized()
        t = d.cross(s)
        ring = lambda p, r: [p + (s * math.cos(2 * math.pi * i / sides) + t * math.sin(2 * math.pi * i / sides)) * r for i in range(sides)]
        piece, c = new_piece(), 2 * max(r0, r1) * math.sin(math.pi / sides)
        for k in range(n):
            lo, hi = ring(a.lerp(b, k / n), r0 + (r1 - r0) * k / n), ring(a.lerp(b, (k + 1) / n), r0 + (r1 - r0) * (k + 1) / n)
            y0, y1 = length * k / n, length * (k + 1) / n
            for i in range(sides):
                j = (i + 1) % sides
                self.face([lo[i], lo[j], hi[j], hi[i]], material, [(i / sides, 0), ((i + 1) / sides, 0), ((i + 1) / sides, 1), (i / sides, 1)],
                          [(i * c, y0), (i * c + c, y0), (i * c + c, y1), (i * c, y1)], piece)
        if caps:
            self.face(ring(a, r0)[::-1], material)
            self.face(ring(b, r1), material)

    def lathe(self, profile, sides, at, materials, turn=0.0, top=None, bottom=None):
        """(radius, z) turned round `at`; a material for each band, or one for
        all. Its skin is one piece, rolled out."""
        at = Vector(at)
        ring = lambda r, z: [at + Vector((math.cos(turn + 2 * math.pi * i / sides) * r, math.sin(turn + 2 * math.pi * i / sides) * r, z)) for i in range(sides)]
        rings = [ring(r, z) for r, z in profile]
        piece, c = new_piece(), 2 * max(r for r, z in profile) * math.sin(math.pi / sides)
        y0 = 0.0
        for k in range(len(profile) - 1):
            m = materials[k] if isinstance(materials, (list, tuple)) else materials
            y1 = y0 + max(1e-3, math.hypot(profile[k + 1][0] - profile[k][0], profile[k + 1][1] - profile[k][1]))
            for i in range(sides):
                j = (i + 1) % sides
                self.face([rings[k][i], rings[k][j], rings[k + 1][j], rings[k + 1][i]], m,
                          [(i / sides, 0), ((i + 1) / sides, 0), ((i + 1) / sides, 1), (i / sides, 1)],
                          [(i * c, y0), (i * c + c, y0), (i * c + c, y1), (i * c, y1)], piece)
            y0 = y1
        if top:
            self.face(rings[-1], top)
        if bottom:
            self.face(rings[0][::-1], bottom)

    def done(self, at=(0, 0, 0), rot=0.0):
        me = bpy.data.meshes.new(self.name)
        M = Matrix.Translation(at) @ Matrix.Rotation(rot, 4, "Z")
        me.from_pydata([tuple(M @ p) for p in self.v], [], self.f)
        for m in self.mats:
            me.materials.append(m)
        me.polygons.foreach_set("material_index", self.fm)
        uv = me.uv_layers.new(name="tex")
        uv.data.foreach_set("uv", [c for f in self.uv for p in f for c in p])
        lm = me.uv_layers.new(name="lm0")
        lm.data.foreach_set("uv", [c for f in self.lm for p in f for c in p])
        me.attributes.new("piece", "INT", "FACE").data.foreach_set("value", self.pc)
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=2e-5)
        bm.to_mesh(me)
        bm.free()
        me.update()
        o = bpy.data.objects.new(self.name, me)
        coll("A_" + self.atlas).objects.link(o)
        o["atlas"], o["dens"], o["mode"], o["two"], o["fine"], o["group"] = self.atlas, self.dens, self.mode, self.two, self.fine, self.group
        o["texels"] = self.texels
        return o


# ---------------------------------------------------------------- walls

def wall(p, a, b, material, z0=0.0, z1=None, holes=(), lines=(), uv=(0, 0, 1, 1), zs=WALL_ZS, cell=99.0):
    """An upright sheet from a to b (x, y); who looks at it has b on the right:
    to the east it is seen from the south. `holes` (from, to, z0, z1) and
    `lines`, where it is cut, are places on the axis it runs along."""
    z1 = CZ if z1 is None else z1
    k = 0 if abs(b[0] - a[0]) > abs(b[1] - a[1]) else 1
    s = 1 if b[k] > a[k] else -1
    at = lambda v: (v - a[k]) * s
    hs = [(*sorted((at(h[0]), at(h[1]))), h[2] - z0, h[3] - z0) for h in holes]
    p.sheet((a[0], a[1], z0), (b[0] - a[0], b[1] - a[1], 0), (0, 0, z1 - z0), material, cell, hs, uv, [at(v) for v in lines], [v - z0 for v in zs])


def level(p, x0, x1, y0, y1, z, material, up=True, holes=(), xs=(), ys=(), over=None, cell=99.0):
    """A flat sheet, seen from above (`up`) or from below. `over`: the
    rectangle that the material's picture covers."""
    o = over or (x0, x1, y0, y1)
    u = lambda x: (x - o[0]) / (o[1] - o[0])
    v = lambda y: (y - o[2]) / (o[3] - o[2])
    mx = [x - x0 for x in xs]
    if up:
        hs = [(h[0] - x0, h[1] - x0, h[2] - y0, h[3] - y0) for h in holes]
        p.sheet((x0, y0, z), (x1 - x0, 0, 0), (0, y1 - y0, 0), material, cell, hs, (u(x0), v(y0), u(x1), v(y1)), mx, [y - y0 for y in ys])
    else:
        hs = [(h[0] - x0, h[1] - x0, y1 - h[3], y1 - h[2]) for h in holes]
        p.sheet((x0, y1, z), (x1 - x0, 0, 0), (0, y0 - y1, 0), material, cell, hs, (u(x0), v(y1), u(x1), v(y0)), mx, [y1 - y for y in ys])


# ---------------------------------------------------------------- the street

PANES, POST, CROSS = P.PANES, P.POST, P.CROSS


def window(p, x0, x1, panes, white, dark, sill, brick, glow, sill_x=None, y_of=lambda x, y: (x, y), head=True):
    """A niche in a wall with white posts, dark frames in the small panes and
    a curtain; `y_of` turns it to another wall. `head`: the white board over
    it, up to the fascia."""
    turned = y_of is not _front

    def bx(a0, a1, b0, b1, z0, z1, m, faces):
        (ax, ay), (bx_, by) = y_of(a0, b0), y_of(a1, b1)
        if turned:  # the east wall: x and y change places
            faces = faces.translate(str.maketrans("xXyY", "yYXx"))
        p.box(min(ax, bx_), max(ax, bx_), min(ay, by), max(ay, by), z0, z1, m, faces)

    w, f0, f1 = POST, 0.0, FRAME  # the frames lie in the wall's face: a step of 2 cm is less than a pixel, it flickers
    bx(x0 - 0.002, x0, f1, NICHE, WZ0, WZ1, white, "X")  # the niche's sides behind the frames: on the hole's edges, no slit
    bx(x1, x1 + 0.002, f1, NICHE, WZ0, WZ1, white, "x")
    bx(x0, x1, f1, NICHE, WZ0 - 0.002, WZ0, white, "Z")  # its floor and its ceiling
    bx(x0, x1, f1, NICHE, WZ1, WZ1 + 0.002, white, "z")
    if head:
        bx(x0, x1, 0, NICHE, WZ1, F0, white, "y")
    s0, s1 = sill_x or (x0 - 0.04, x1 + 0.04)
    bx(s0, s1, -0.045, 0, WZ0 - 0.06, WZ0, sill, "yZxXz")  # no further than the wall: what is under the frames would be black at the edge
    # the curtain: wider than the hole, so that a crack between two faces shows curtain and not the sky
    bx(x0 - 0.04, x1 + 0.04, NICHE, NICHE + 0.002, WZ0 - 0.04, WZ1 + 0.04, glow, "y")
    bx(x0, x0 + w, f0, f1, WZ0, WZ1, white, "yX")
    bx(x1 - w, x1, f0, f1, WZ0, WZ1, white, "yx")
    bx(x0 + w, x1 - w, f0, f1, WZ1 - w, WZ1, white, "yz")
    bx(x0 + w, x1 - w, f0, f1, WZ0, WZ0 + w, white, "yZ")
    wide = (x1 - x0) - sum(q for _, q in panes)
    a = x0
    for i, (kind, q) in enumerate(panes):
        b = a + (q or wide)
        l, r = a + (w if i == 0 else w / 2), b - (w if i == len(panes) - 1 else w / 2)
        if i:
            bx(a - w / 2, a + w / 2, f0, f1, WZ0 + w, WZ1 - w, white, "yxX")
        if kind:
            bx(l, r, f0, f1, CROSS, CROSS + w, white, "yzZ")
            for which, z0, z1 in ((0, CROSS + w, WZ1 - w), (1, WZ0 + w, CROSS)):
                if kind[which] == "d":
                    t, y0, y1 = 0.05, f0 + 0.02, f1
                    bx(l, l + t, y0, y1, z0, z1, dark, "yX")
                    bx(r - t, r, y0, y1, z0, z1, dark, "yx")
                    bx(l + t, r - t, y0, y1, z1 - t, z1, dark, "yz")
                    bx(l + t, r - t, y0, y1, z0, z0 + t, dark, "yZ")
        a = b


def _front(x, y):
    return (x, y)


def jambs(p, x0, x1, y0, y1, material, inner, ends):
    """The two posts of a door between x0 and x1. `inner`: the parts of their
    sides in the doorway that show."""
    for a, b, inside, outside in ((x0 - FR, x0, "X", "x"), (x1, x1 + FR, "x", "X")):
        p.box(a, b, y0, y1, 0, F0, material, ends)
        p.box(a, b, y0, BY0, 0, F0, material, outside)
        p.box(a, b, BY0, BY0 + 0.06, 0, F0, behind(), outside)
        for c, d in inner:
            p.box(a, b, c, d, 0, F0, material, inside)


def build_street():
    half = 0.5 / BRICK_TEXELS
    brick = bricks("brick", (0.19, 0.085, 0.065), (0.27, 0.12, 0.085), (0.31, 0.27, 0.23), 0.30, 0.10, half)
    white = mat("white", (0.80, 0.80, 0.76), noise=0.12, scale=14)
    black = mat("black", (0.015, 0.015, 0.017), rough=0.45, spec=0.4)
    dark = mat("dark_green", (0.014, 0.030, 0.026), rough=0.45, spec=0.4)
    sill = mat("sill", (0.20, 0.20, 0.205), noise=0.2, scale=20, frost=0.5)
    glow = mat("curtain_out", (0.80, 0.70, 0.50), (0.62, 0.50, 0.30), bands=9, axis=(1, 1, 0), emit=0.075)
    glow2 = mat("curtain_side", (0.70, 0.60, 0.42), (0.52, 0.42, 0.26), bands=9, axis=(1, 1, 0), emit=0.018)
    glow3 = mat("curtain_east", (0.76, 0.60, 0.50), (0.56, 0.40, 0.32), bands=7, axis=(1, 1, 0), emit=0.045)
    grey = mat("zinc", (0.30, 0.31, 0.32), rough=0.5, noise=0.2, scale=6, stretch=(1, 1, 0.1))
    beige = mat("step", (0.38, 0.37, 0.35), noise=0.2)

    # the walls from outside: over a window all is white up to the fascia
    p = Part("walls", "street", texels=BRICK_TEXELS)
    holes = [(x0, x1, WZ0, F0) for x0, x1 in P.WINDOWS] + [(WP0, DX0 - FR, WZ0, F0), (DX1 + FR, WP1, WZ0, F0), (P.WINDOWS[5][1], QX0 - FR, WZ0, F0)]
    holes += [(DX0 - FR, DX1 + FR, 0, F0), (QX0 - FR, QX1 + FR, 0, F0)]
    wall(p, (BX0, BY0), (BX1, BY0), brick, 0, F0, holes, STREET_XS, zs=(WZ1,), cell=2.0)
    p.done()
    side = (1.6, 4.4)  # the window in the east wall
    p = Part("wall_east", "street", texels=BRICK_TEXELS / 2)
    wall(p, (BX1, BY0), (BX1, BY1), brick, 0, F0, [(side[0], side[1], WZ0, WZ1)], zs=(), cell=2.0)
    p.done()
    p = Part("walls_far", "street", dens=0.45, cell=2.5)
    wall(p, (BX0, BY1), (BX0, BY0), brick, 0, F0, zs=(), cell=2.5)
    wall(p, (BX1, BY1), (BX0, BY1), brick, 0, F1, lines=STREET_XS, zs=(), cell=2.5)
    p.done()

    p = Part("windows", "street", dens=1.4)
    for i, (x0, x1) in enumerate(P.WINDOWS):
        ends = {0: (x0 - 0.04, DX0 - FR), 3: (DX1 + FR, x1 + 0.04), 5: (x0 - 0.04, QX0 - FR)}.get(i)  # the ledge goes on to the door
        window(p, x0, x1, PANES[i], white, dark, sill, brick, glow3 if i == 5 else glow, ends, _front)
    window(p, side[0], side[1], [("", 0)], white, dark, sill, brick, glow2, None, lambda a, b: (BX1 - b, a), head=False)
    # the white boards between the windows and the doors
    for a, b in ((WP0, DX0 - FR), (DX1 + FR, WP1), (P.WINDOWS[5][1], QX0 - FR)):
        wall(p, (a, BY0), (b, BY0), white, WZ0, F0, zs=())
    p.done()

    # those in the windows: the blue ghost, the dark one, the yellow one. They glow a little
    p = Part("ghost", "street", dens=2.2)
    cx, cy, cz = P.GHOST
    gw, gh = 0.30, 0.34  # half its width, half its height
    pts = [(-1, -0.72)]
    for i in range(3):  # its hem
        pts += [(-1 + (i * 2 + 1) / 3, -1.0), (-1 + (i * 2 + 2) / 3, -0.72)]
    pts += [(math.cos(a), 0.16 + 0.84 * math.sin(a)) for a in [math.pi * k / 8 for k in range(9)]]
    p.face([(cx + x * gw, cy, cz + z * gh) for x, z in pts], pic("ghost", pic_ghost(), emit=0.10), [((x + 1) / 2, (z + 1) / 2) for x, z in pts])
    p.done()
    p = Part("pacman", "street", dens=2.0)
    cx, cy, cz = P.PACMAN
    r = 0.42
    pts = [(cx, cy, cz)] + [(cx + r * math.cos(a), cy, cz + r * math.sin(a)) for a in [math.radians(34 + i * 292 / 15) for i in range(16)]]
    p.face(pts, mat("pacman", (0.95, 0.72, 0.04), emit=0.11))
    cx, cy, cz = P.INVADER
    grid = ["..X....X..", "..XX..XX..", ".XXXXXXXX.", "XXXXXXXXXX", "XXXXXXXXXX", "XXXXXXXXXX", ".XX.XX.XX.", ".X......X."]
    q = 0.094
    for j, row in enumerate(grid):
        z = cz + (len(grid) / 2 - j - 1) * q
        i = 0
        while i < len(row):
            n = 0
            while i + n < len(row) and row[i + n] == "X":
                n += 1
            if n:
                p.sheet((cx + (i - len(row) / 2) * q, cy, z), (n * q, 0, 0), (0, 0, q), mat("invader", (0.035, 0.06, 0.075)))
            i += max(n, 1)
    for s in (-1, 1):  # its eyes
        p.sheet((cx + s * 0.17 - 0.045, cy - 0.012, cz - 0.01), (0.09, 0, 0), (0, 0, 0.075), mat("invader_eye", (0.75, 0.62, 0.35), emit=0.07))
    p.done()

    # the fascia, the roof
    p = Part("fascia", "street", dens=1.0)
    board = mat("fascia", (0.80, 0.80, 0.77), (0.56, 0.56, 0.53), noise=1, scale=1.6, stretch=(3.0, 1, 0.5), frost=0.25)
    p.box(BX0 - 0.12, BX1 + 0.12, BY0 - 0.12, BY0, F0, F1, board, "yzxXZ")
    p.box(BX1, BX1 + 0.12, BY0, BY1, F0, F1, board, "XzZ")
    p.box(BX0 - 0.12, BX0, BY0, BY1, F0, F1, board, "xzZ")
    p.done()
    p = Part("roof", "street", dens=0.3, cell=3.5, group=Z_STREET | Z_ROOF)
    level(p, BX0, BX1, BY0, BY1, F1, mat("roof", (0.07, 0.07, 0.08), noise=0.3, scale=3, frost=0.9), cell=3.5)
    p.done()

    # the space's door: white posts, a plain pane over it. The leaf is an
    # actor: shut it is at y 0.11 to 0.15, and open it goes 10 degrees past
    # the square, so that nothing stands behind its hinge edge
    x0, x1, z0, z1 = P.TRANSOM
    both = Z_STREET | Z_HALL
    p = Part("frame", "street", dens=2.0, group=both)
    h0, h1 = BY0 - 0.02, P.DOOR_HINGE[1]
    s0, s1 = 0.070, 0.108  # the stop strips; no face under them, nor in the wall: it would be black at its edges
    jambs(p, DX0, DX1, h0, h1, white, ((h0, s0), (s1, h1)), "yY")
    p.box(DX0, DX1, h0, h1, DZ, z0, white, "yzZY")
    p.box(DX0, DX1, h0, h1, z1, F0, white, "yzY")
    p.box(DX0, DX0 + 0.02, s0, s1, 0, DZ, white, "yXY")
    p.box(DX1 - 0.02, DX1, s0, s1, 0, DZ, white, "yxY")
    p.box(DX0 + 0.02, DX1 - 0.02, s0, s1, DZ - 0.02, DZ, white, "yzY")
    p.box(DX0, DX1, BY0, s1, 0, 0.02, beige, "yZY")
    p.sheet((x0, 0.06, z0), (x1 - x0, 0, 0), (0, 0, z1 - z0), mat("pane_hall", (0.62, 0.52, 0.36), noise=0.25, scale=2, emit=0.03))
    # what is seen from the hall: the wall's thickness, the pane
    cream = mat("wall", (0.66, 0.60, 0.46), noise=0.10, scale=2.5)
    wall(p, (DX0 - FR, h1), (DX0 - FR, HY0), cream, 0, CZ)
    wall(p, (DX1 + FR, HY0), (DX1 + FR, h1), cream, 0, CZ)
    level(p, DX0 - FR, DX1 + FR, h1, HY0, CZ, cream, up=False)
    p.sheet((x1, 0.12, z0), (x0 - x1, 0, 0), (0, 0, z1 - z0), mat("glass_night", (0.03, 0.04, 0.07), rough=0.9, spec=0.1))
    p.done()
    p = Part("threshold", "street", dens=1.5, mode=GROUND, group=both)
    level(p, DX0, DX1, s1, h1, 0, beige)
    level(p, DX0 - FR, DX1 + FR, h1, HY0, 0, beige)
    p.done()

    # door 22: shut, black, an orange curtain behind its glass, the sign over it
    x0, x1, z0, z1 = P.DOOR22_SIGN
    p = Part("door22", "street", dens=2.0)
    jambs(p, QX0, QX1, h0, 0.10, white, ((h0, 0.05),), "y")
    p.box(QX0, QX1, h0, 0.10, DZ, z0, white, "yzZ")
    p.box(QX0, QX1, h0, 0.10, z1, F0, white, "yz")
    p.box(QX0, QX1, BY0, 0.10, 0, 0.03, beige, "yZ")
    wall(p, (QX0, 0.05), (QX1, 0.05), black, 0.03, DZ, [(QX0 + 0.13, QX1 - 0.13, 0.62, 1.90)], zs=())
    # wider than its hole: one who looks along the wall sees no end of it
    wall(p, (QX0 + 0.01, 0.08), (QX1 - 0.01, 0.08), pic("orange", pic_orange(), emit=0.11), 0.50, 2.02, zs=())
    p.box(QX0 + 0.28, QX1 - 0.28, 0.035, 0.05, 0.42, 0.49, mat("letters", (0.62, 0.60, 0.55), rough=0.5), "yZz")
    p.box(QX1 - 0.09, QX1 - 0.04, 0.0, 0.05, 1.00, 1.16, mat("letters", (0.62, 0.60, 0.55), rough=0.5), "yxXZ")
    p.done()
    p = Part("sign22", "street", fine=1, texels=TEXT_TEXELS)
    p.sheet((x0, 0.04, z0), (x1 - x0, 0, 0), (0, 0, z1 - z0), pic("transom", pic_transom(), emit=0.13))
    p.done()

    # the rain pipes, the bell, the lamp by the door, the number
    p = Part("pipes", "street", dens=1.2)
    for px in P.RAIN_PIPES:
        p.rod((px, -0.12, 0), (px, -0.12, F1 - 0.06), 0.045, 0.045, grey, 6, caps=False)
        p.box(px - 0.10, px + 0.10, -0.24, -0.07, F1 - 0.16, F1 + 0.05, grey, "yxXzZ")
        for z in (0.5, 2.2):
            p.box(px - 0.06, px + 0.06, -0.12, 0, z, z + 0.03, grey, "xXzZ")
    bx, by, bz = P.BELL
    p.box(bx - 0.035, bx + 0.035, by, 0, bz - 0.055, bz + 0.055, mat("bell", (0.62, 0.60, 0.55), rough=0.5), "yxXzZ")
    p.box(bx - 0.012, bx + 0.012, by - 0.006, by, bz - 0.012, bz + 0.012, black, "yxXzZ")
    ex, ey, ez = P.DOOR_LAMP
    p.box(ex - 0.07, ex + 0.07, ey - 0.06, 0, ez, ez + 0.07, black, "yxXZ")
    p.box(ex - 0.07, ex + 0.07, ey - 0.06, 0, ez - 0.035, ez, mat("door_lens", (1.0, 0.80, 0.50), emit=0.6), "yxXz")
    p.done()
    nx, ny, nz = P.NUMBER
    p = Part("number", "street", fine=1, texels=TEXT_TEXELS)
    nw, nh = NUMBER_SIZE
    p.sheet((nx - nw / 2, ny, nz - nh / 2), (nw, 0, 0), (0, 0, nh), pic("number", pic_number()))
    p.done()
    p = Part("note", "street", fine=1, texels=TEXT_TEXELS)  # between the door's post and the narrow window
    nw, nh = NOTE_SIZE
    p.sheet((bx + 0.06 - nw / 2, by + 0.012, bz + 0.13), (nw, 0, 0), (0, 0, nh), pic("note", pic_note()))
    p.done()

    # the ground: all of it at z = 0, as the actors' shadows want it
    xs = [x - GX0 for x in STREET_XS]
    sx = [GX1 - x for x in STREET_XS]  # for the sheets that start at the east end, on the bricks' grid
    pav = bricks("pavers", (0.30, 0.17, 0.13), (0.36, 0.22, 0.17), (0.20, 0.19, 0.18), 0.20, 0.10, half, "xy", frost=0.62)
    road = bricks("road", (0.13, 0.11, 0.10), (0.16, 0.13, 0.12), (0.09, 0.09, 0.09), 0.10, 0.20, half, "xy", frost=0.55)
    kerb = bricks("kerb", (0.36, 0.36, 0.35), (0.42, 0.42, 0.40), (0.14, 0.14, 0.14), 1.0, 0.5, 0.012, "xy", frost=0.6)
    grass = mat("grass", (0.07, 0.10, 0.05), (0.12, 0.13, 0.08), noise=1, scale=2.5, frost=0.95)
    p = Part("pavement", "street", mode=GROUND, texels=BRICK_TEXELS)
    p.sheet((GX1, BY0, 0), (GX0 - GX1, 0, 0), (0, P.PAVEMENT_Y + KERB - BY0, 0), pav, more_u=sx)
    p.done()
    p = Part("kerb", "street", dens=1.0, mode=GROUND)
    p.sheet((GX0, P.PAVEMENT_Y, 0), (GX1 - GX0, 0, 0), (0, KERB, 0), kerb, more_u=xs)
    p.done()
    p = Part("road", "street", mode=GROUND, texels=BRICK_TEXELS / 2)
    p.sheet((GX1, P.PAVEMENT_Y, 0), (GX0 - GX1, 0, 0), (0, P.ROAD_Y - P.PAVEMENT_Y, 0), road, more_u=sx)
    p.done()
    p = Part("far_side", "street", dens=0.4, mode=GROUND)
    p.sheet((GX0, FAR_Y, 0), (GX1 - GX0, 0, 0), (0, P.ROAD_Y - FAR_Y, 0), pav, more_u=xs)
    p.done()
    end = BY1 + 2.6
    p = Part("yard", "street", dens=0.3, mode=GROUND)
    p.sheet((BX1, BY0, 0), (GX1 - BX1, 0, 0), (0, end, 0), grass, more_v=[BY1])
    p.sheet((GX0, BY0, 0), (BX0 - GX0, 0, 0), (0, end, 0), grass, more_v=[BY1])
    p.sheet((BX0, BY1, 0), (BX1 - BX0, 0, 0), (0, end - BY1, 0), grass, more_u=[x - BX0 for x in STREET_XS])
    p.done()

    # what closes the view: a hedge over the road, a fence to the west, a hedge to the east
    hedge = mat("hedge", (0.025, 0.05, 0.02), (0.05, 0.08, 0.035), noise=1, scale=22, frost=0.8)
    plank = mat("plank", (0.24, 0.15, 0.08), (0.13, 0.08, 0.045), bands=7.2, axis=(1, 0, 0), sharp=0.86, frost=0.2)
    p = Part("far_hedge", "street", dens=0.4)
    p.box(GX0, GX1, FAR_Y - 0.6, FAR_Y, 0, 1.45, hedge, "YZ")
    p.done()
    p = Part("fence", "street", dens=0.9)
    p.box(GX0, BX0, BY0, BY0 + 0.03, 0, 1.80, plank, "yZ")
    for i in range(int((BX0 - GX0) / 1.7)):
        x = BX0 - 0.1 - i * 1.7
        p.box(x - 0.045, x + 0.045, BY0 - 0.06, BY0, 0, 1.88, mat("post", (0.17, 0.10, 0.055), noise=0.3, frost=0.3), "yxXZ")
    p.box(BX1 + 2.2, GX1, BY0 + 0.2, BY0 + 0.9, 0, 1.5, hedge, "yZx")
    p.done()

    # the street lamp: its post on the pavement, an arm over the road
    lx, ly, lz = P.STREET_LAMP
    steel = mat("lamp_post", (0.11, 0.13, 0.12), rough=0.5, noise=0.2)
    p = Part("lamp", "street", dens=0.8)
    post = P.PAVEMENT_Y + 0.25
    p.rod((lx, post, 0), (lx, post, lz - 0.25), 0.075, 0.05, steel, 6, caps=False)
    p.rod((lx, post, lz - 0.25), (lx, ly + 0.2, lz + 0.06), 0.035, 0.035, steel, 4, caps=False)
    p.box(lx - 0.10, lx + 0.10, ly - 0.30, ly + 0.30, lz, lz + 0.10, steel, "xXyYZ")
    p.box(lx - 0.10, lx + 0.10, ly - 0.30, ly + 0.30, lz, lz + 0.10, mat("lamp_lens", (1.0, 0.78, 0.46), emit=0.5), "z")
    p.done()

    # bicycles against the wall, clear of the walk to the door: pictures with
    # holes, a handlebar and a saddle
    a, b = P.WINDOWS[5]
    for i, (x, colour, flip) in enumerate(((a + 0.10, (0.30, 0.05, 0.05), True), (P.WINDOWS[2][0] + 0.35, (0.05, 0.22, 0.30), False), (a + 1.35, (0.05, 0.22, 0.30), False))):
        k = 1 if i == 0 else 0
        m = pic("bike%d" % k, pic_bike(colour, flip), alpha=True)
        p = Part("bike%d" % i, "street", dens=2.0, mode=CUTOUT, two=1)
        y = -0.36 - (0.13 if i == 2 else 0)
        p.sheet((x, y, 0), (1.75, 0.05, 0), (0, 0.20, 1.03), m)
        p.done()
        p = Part("bike%d_bar" % i, "street", dens=1.5)
        hx = x + (1.75 - 1.09 if flip else 1.09)  # where the handlebar is in the picture
        sx = x + (1.75 - 0.62 if flip else 0.62)
        p.box(hx - 0.02, hx + 0.02, y - 0.02, y + 0.36, 0.90, 0.93, mat("rubber", (0.02, 0.02, 0.02)), "xXyzZ")
        p.box(sx - 0.12, sx + 0.12, y + 0.10, y + 0.24, 0.80, 0.85, mat("rubber", (0.02, 0.02, 0.02)), "xXyYzZ")
        p.done()

    # the board on the pavement
    bx, by, _ = P.BOARD
    face = pic("board", pic_board(), rough=0.6)
    wood = mat("board_wood", (0.42, 0.27, 0.13), noise=0.3, scale=30, stretch=(1, 1, 0.1))
    lean, hw, hgt = 0.22, BOARD_SIZE[0] / 2, BOARD_SIZE[1] - 0.06
    p = Part("board", "street", fine=1, texels=TEXT_TEXELS)
    p.sheet((bx - hw, by - lean, 0.03), (2 * hw, 0, 0), (0, lean - 0.02, hgt), face)
    p.done()
    p = Part("board_back", "street", fine=1, texels=TEXT_TEXELS / 2)  # the side to the door
    p.sheet((bx + hw, by + lean, 0.03), (-2 * hw, 0, 0), (0, -lean + 0.02, hgt), face)
    p.done()
    p = Part("board_frame", "street", dens=1.5)
    for s in (-1, 1):  # the back of each side, its edges, its feet
        f, t = Vector((0, s * lean, 0.03)), Vector((0, s * 0.02, 0.03 + hgt))
        b = Vector((0, -s * 0.025, 0))
        l, r = Vector((bx - hw, by, 0)), Vector((bx + hw, by, 0))
        back = [l + f + b, r + f + b, r + t + b, l + t + b]
        p.face(back[::-1] if s < 0 else back, wood)
        for e, q in ((l, 1), (r, -1)):
            edge = [e + f, e + f + b, e + t + b, e + t]
            p.face(edge if s * q > 0 else edge[::-1], wood)
            p.box(e.x - 0.02 * (q < 0), e.x + 0.02 * (q > 0), by + s * lean - 0.02, by + s * lean + 0.02, 0, 0.03, wood, "xXyY")
    p.box(bx - hw, bx + hw, by - 0.03, by + 0.03, hgt + 0.03, hgt + 0.06, wood, "xXyYZ")
    p.done()

    # the bush at the east corner, trees behind the fence: no leaves
    twig = pic("twigs", pic_branches(300, 260, 4, 0.20, 0.75, 5, base=[(0.3, -0.5), (0.45, -0.1), (0.55, 0.2), (0.7, 0.55)]), alpha=True)
    p = Part("bush", "street", dens=1.4, mode=CUTOUT, two=1)
    c = Vector((BX1 + 0.95, BY0 + 0.45, 0))
    for a in (0.2, 1.25, 2.3):
        d = Vector((math.cos(a), math.sin(a), 0)) * 0.8
        p.sheet(c - d, d * 2, (0, 0, 1.4), twig)
    p.done()
    tree = pic("tree", pic_branches(320, 420, 9, 0.30, 0.6, 6), alpha=True)
    p = Part("trees", "street", dens=0.6, mode=CUTOUT, two=1, cell=2.3)
    for c, turn in ((Vector((BX0 - 3.6, 3.2, 0)), 0.0), (Vector((BX1 + 5.0, 4.2, 0)), 0.8)):
        for a in (0.3 + turn, 1.9 + turn):
            d = Vector((math.cos(a), math.sin(a), 0)) * 2.6
            p.sheet(c - d, d * 2, (0, 0, 6.8), tree)
    p.done()

    # ---- light
    w = bpy.data.worlds.new("night")
    bpy.context.scene.world = w
    w.use_nodes = True
    w.node_tree.nodes["Background"].inputs[0].default_value = (0.10, 0.16, 0.40, 1)
    w.node_tree.nodes["Background"].inputs[1].default_value = SKY_LIGHT
    moon = lamp("moon", "SUN", 0.012, (0.55, 0.70, 1.0), (0, 0, 20), "base")
    moon.data.angle = math.radians(2.0)
    moon.rotation_euler = (-MOON_DIR).to_track_quat("-Z", "Y").to_euler()
    lamp("street", "SPOT", 230, (1.0, 0.72, 0.40), (lx, ly, lz - 0.04), "base", 0.12, aim=(0, 0, -1), cone=165)
    # the next lamps of the street: their posts are out of the picture
    for x, e in ((GX1 - 5.5, 150), (GX0 + 0.5, 90)):
        lamp("street_next", "SPOT", e, (1.0, 0.72, 0.40), (x, ly - 4.0, lz), "base", 0.12, aim=(0, 0, -1), cone=165)
    lamp("door_lamp", "SPOT", 5.5, (1.0, 0.74, 0.44), (ex, ey - 0.16, ez - 0.05), "base", 0.05, aim=(0.35, -0.45, -1), cone=160)
    lamp("flash", "POINT", 2200, (1.0, 0.88, 0.80), P.FLASH, "party", 0.8)


# ---------------------------------------------------------------- the space

def sag(a, b, u, drop):
    q = Vector(a).lerp(Vector(b), u)
    q.z -= drop * 4 * u * (1 - u)
    return q


def fairy_spans(loop):
    return list(zip(loop, loop[1:] + loop[:1]))


def bulbs():
    """Every small bulb on the two wires: (place, colour 0 to 4)."""
    out = []
    k = 0
    for loop, step in ((P.FAIRY, 0.46), (P.FAIRY_DESKS, 0.56)):
        for a, b in fairy_spans(loop):
            n = max(3, int((Vector(b) - Vector(a)).length / step))
            for i in range(n):
                q = sag(a, b, (i + 0.5) / n, 0.16)
                q.z -= 0.035
                out.append((q, k % len(BULB_COLOURS)))
                k += 1
    return out


def lanterns():
    """The lamps with a glow of their own: the desks', the sofa's, the street's, the door's."""
    return [tuple(q) for q in P.DESK_LAMPS] + [SOFA_LAMP, (P.STREET_LAMP[0], P.STREET_LAMP[1], P.STREET_LAMP[2] - 0.02),
                                               (P.DOOR_LAMP[0], P.DOOR_LAMP[1] - 0.03, P.DOOR_LAMP[2] - 0.04)]


def tube(p, x, y, z0, z1, r, sides, material, top=None, turn=0.0):
    p.lathe([(r, z0), (r, z1)], sides, (x, y, 0), material, turn, top=top)


def bottle(p, x, y, z, turn):
    """Half a litre of mate."""
    amber = mat("mate", (0.36, 0.15, 0.025), rough=0.25, spec=0.5, emit=0.02)
    label = pic("label", pic_label(), rough=0.5)
    prof = [(0.031, 0), (0.031, 0.055), (0.031, 0.125), (0.016, 0.185), (0.014, 0.255)]
    p.lathe([(r, z + h) for r, h in prof], 5, (x, y, 0), [amber, label, amber, amber], turn, top=mat("cap", (0.75, 0.62, 0.15), rough=0.4))


def can(p, x, y, z, c):
    tin = mat("tin", (0.70, 0.70, 0.72), rough=0.35, spec=0.5)
    tube(p, x, y, z, z + 0.12, 0.033, 5, mat("can_%02x%02x%02x" % rgb(c), c, rough=0.4, spec=0.4), top=tin, turn=x)


def chair(x, y, yaw, cloth, i):
    """An office chair; who sits on it looks along `yaw`."""
    black = mat("chair_black", (0.03, 0.03, 0.035), rough=0.6)
    p = Part("chair%d" % i, "room", dens=1.1)
    p.box(-0.23, 0.23, -0.22, 0.22, P.SEAT_Z - 0.07, P.SEAT_Z, cloth, "xXyYZ")
    p.box(-0.21, 0.21, -0.27, -0.22, 0.60, 1.03, cloth, "xXyYZ")
    p.box(-0.03, 0.03, -0.26, -0.23, P.SEAT_Z - 0.07, 0.60, black, "yxX")
    p.rod((0, 0, 0.09), (0, 0, P.SEAT_Z - 0.07), 0.03, 0.03, black, 4, caps=False)
    for k in range(5):  # the star it rolls on: each leg a small roof
        a = 2 * math.pi * k / 5 + 0.3
        d, s = Vector((math.cos(a), math.sin(a), 0)), Vector((-math.sin(a), math.cos(a), 0))
        hub, tip = Vector((0, 0, 0.10)), d * 0.30 + Vector((0, 0, 0.07))
        p.face([hub, tip, tip + s * 0.025 - Vector((0, 0, 0.04)), d * 0.04 + s * 0.03 + Vector((0, 0, 0.05))], black)
        p.face([hub, d * 0.04 - s * 0.03 + Vector((0, 0, 0.05)), tip - s * 0.025 - Vector((0, 0, 0.04)), tip], black)
    return p.done((x, y, 0), -yaw)


def plain_chair(x, y, yaw, colour, i):
    """Four legs, a seat, a back."""
    m, leg = mat("plain_%02x%02x%02x" % rgb(colour), colour, rough=0.6), mat("stool_leg", (0.05, 0.05, 0.055), rough=0.5)
    p = Part("plain%d" % i, "room", dens=0.9)
    p.box(-0.20, 0.20, -0.20, 0.20, 0.43, 0.46, m, "xXyYZ")
    p.box(-0.19, 0.19, -0.22, -0.20, 0.62, 0.86, m, "xXyYZ")
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.rod((sx * 0.18, sy * 0.18, 0), (sx * 0.17, sy * 0.18, 0.43 if sy > 0 else 0.86), 0.013, 0.013, leg, 3, caps=False)
    return p.done((x, y, 0), -yaw)


def stool(x, y, i):
    steel = mat("stool_steel", (0.62, 0.62, 0.64), rough=0.45, metal=0.0, spec=0.3)
    dark = mat("stool_leg", (0.05, 0.05, 0.055), rough=0.5)
    p = Part("stool%d" % i, "bar", dens=1.3)
    z = P.STOOL_Z
    p.lathe([(0.17, z - 0.04), (0.17, z)], 8, (0, 0, 0), steel, top=steel, bottom=dark)  # a low camera sees it from below
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.rod((sx * 0.105, sy * 0.105, z - 0.04), (sx * 0.19, sy * 0.19, 0), 0.013, 0.013, dark, 3, caps=False)
    p.done((x, y, 0), 0.3 * i)
    p = Part("stool%d_ring" % i, "bar", dens=1.3, two=1)
    ring = P.STOOL_RING_Z  # its upper edge: where the feet rest
    r = (0.105 + 0.085 * (z - 0.04 - ring + 0.015) / (z - 0.04)) * math.sqrt(2)
    p.lathe([(r, ring - 0.03), (r, ring)], 8, (0, 0, 0), dark, math.pi / 4)
    p.done((x, y, 0), 0.3 * i)


def coat(p, x, y, side, kind, colour, length):
    """On a hook: round before, flat against the wall. `side`: -1, 1: the wall
    is to the west, to the east."""
    m = pic("coat%d_%02x%02x%02x" % (kind, *rgb(colour)), pic_coat(kind, colour), rough=0.9)
    top, foot = 1.66, 1.66 - length
    rows = [(top, 0.05, 0.05), (top - 0.10, 0.17, 0.10), (top - 0.45, 0.20, 0.15), (foot, 0.22, 0.13)]  # height, half its width, how far from the wall
    ring = lambda z, w, d: [(x - side * f * d, y - side * e * w, z) for e, f in ((1, 0.1), (0.62, 1), (-0.62, 1), (-1, 0.1))]
    us = (0.0, 0.2, 0.8, 1.0)
    for r1, r0 in zip(rows, rows[1:]):
        hi, lo = ring(*r1), ring(*r0)
        v1, v0 = (r1[0] - foot) / length, (r0[0] - foot) / length
        for k in range(3):
            p.face([lo[k + 1], lo[k], hi[k], hi[k + 1]], m, [(us[k + 1], v0), (us[k], v0), (us[k], v1), (us[k + 1], v1)])


def shelves(p, q, x0, x1, y, zs, first, depth=0.22):
    """Boards on the wall behind the bar, at y, with a row of bottles on each."""
    board = mat("shelf", (0.16, 0.09, 0.05), noise=0.3)
    n = max(1, round((x1 - x0) / 1.25))
    for k, z in enumerate(zs):
        p.box(x0, x1, y - depth, y, z - 0.03, z, board, "yZzxX")
        for j in range(n):
            a, b = x0 + (x1 - x0) * j / n + 0.02, x0 + (x1 - x0) * (j + 1) / n - 0.02
            kind = (first + k * 2 + j) % 6
            u = (b - a) / 1.4  # the picture is 1.4 m wide
            q.sheet((a, y - depth / 2, z), (b - a, 0, 0), (0, 0, 0.32), pic("bottles%d" % kind, pic_bottles(60 + kind), alpha=True, rough=0.3), uv=(0, 0, u, 1))


def behind():
    """What lies in a wall behind the seam of a frame and the hole it stands
    in: a pixel that falls between the two gets this, not nothing."""
    return mat("behind", (0.5, 0.45, 0.4), emit=0.06)


def shut_door(p, a, b, colour):
    """A door that stays shut, before a hole of its size and its frame's in a
    wall: from a to b as wall() has it."""
    paint = mat("shut_%02x%02x%02x" % rgb(colour), colour, rough=0.6, noise=0.1)
    trim = mat("trim", (0.55, 0.52, 0.45), noise=0.1)
    d = (Vector(b) - Vector(a)).normalized()
    n = Vector((d.y, -d.x)) * 0.02
    for m, off in ((trim, n), (behind(), n * -2)):
        q = [Vector(a) - d * 0.07, Vector(b) + d * 0.07]
        q += [v + off for v in q]
        p.box(min(v.x for v in q), max(v.x for v in q), min(v.y for v in q), max(v.y for v in q), 0, DZ + 0.07, m, "xXZ" if abs(d.x) > 0.5 else "yYZ")
    wall(p, Vector(a) - d * 0.07 - n * 2, Vector(b) + d * 0.07 - n * 2, behind(), 0, DZ, zs=())
    a, b = Vector(a) + n, Vector(b) + n
    wall(p, a, b, paint, 0, DZ, zs=())
    wall(p, a - d * 0.07, a, trim, 0, DZ + 0.07, zs=(DZ,))
    wall(p, b, b + d * 0.07, trim, 0, DZ + 0.07, zs=(DZ,))
    wall(p, a, b, trim, DZ, DZ + 0.07, zs=())
    h = b - d * 0.10
    wall(p, h + n * 0.5, h + d * 0.05 + n * 0.5, mat("chrome", (0.55, 0.55, 0.58), rough=0.35, spec=0.5), 1.00, 1.14, zs=())


def wire_run(p, pts, drop, parts=4):
    """A cable from one point to the next, round enough from everywhere."""
    wire = mat("wire", (0.13, 0.11, 0.08))
    for a, b in zip(pts, pts[1:]):
        q = [sag(a, b, i / parts, drop) for i in range(parts + 1)]
        along = (Vector(b) - Vector(a)).normalized()
        w1 = along.orthogonal().normalized() * 0.011
        for w in (w1, along.cross(w1)):
            for s, t in zip(q, q[1:]):
                p.face([s - w, t - w, t + w, s + w], wire)


def fairy(p, loop):
    wire = mat("wire", (0.13, 0.11, 0.08))
    for a, b in fairy_spans(loop):
        pts = [sag(a, b, i / 4, 0.16) for i in range(5)]
        for s, t in zip(pts, pts[1:]):
            p.face([s, t, t + Vector((0, 0, 0.022)), s + Vector((0, 0, 0.022))], wire)


def ceiling_lamp(p, x, y, power, along_x=True):
    """A tube behind a pane, 1.2 x 0.3 m."""
    w, d = (0.6, 0.15) if along_x else (0.15, 0.6)
    level(p, x - w, x + w, y - d, y + d, CZ - 0.012, mat("tube", (1.0, 0.85, 0.62), emit=0.55), up=False)
    lamp("ceil", "AREA", power, (1.0, 0.82, 0.58), (x, y, CZ - 0.03), "base", size=(2 * w, 2 * d), aim=(0, 0, -1))


CARD = [(0.55, 0.40, 0.24), (0.62, 0.47, 0.29), (0.48, 0.34, 0.20), (0.80, 0.80, 0.76), (0.10, 0.22, 0.50), (0.50, 0.10, 0.08)]


def box_mat(i):
    return mat("box%d" % (i % len(CARD)), CARD[i % len(CARD)], noise=0.18, scale=6)


def build_inside():
    build_shell()
    build_hall()
    build_bar_room()
    build_bar()
    build_desk_room()
    build_desks()


def build_shell():
    """The floors, the ceilings, the walls and the openings in them."""
    cream = mat("wall", (0.66, 0.60, 0.46), noise=0.10, scale=2.5)
    floor, above = pic("floor", pic_floor(), rough=0.9), pic("ceiling", pic_ceiling())
    over = (IX0, IX1, IY0, IY1)
    closet = (NX0 - 0.1, NX1, NY0, BACK)  # it and what is behind it: nobody looks there

    ZONE[0] = Z_HALL
    p = Part("hall_floor", "room", dens=1.0, mode=GROUND)
    level(p, HX0, HX1, HY0, HY1, 0, floor, xs=HALL_XS, ys=HALL_YS, over=over)
    p.done()
    p = Part("hall_ceiling", "room", dens=0.7)
    level(p, HX0, HX1, HY0, HY1, CZ, above, False, xs=HALL_XS, ys=HALL_YS, over=over)
    p.done()
    p = Part("hall_walls", "room", dens=1.0)
    wall(p, (HX0, HY0), (HX0, HY1), cream, lines=HALL_YS)
    wall(p, (HX1, HY1), (HX1, HY0), cream, lines=HALL_YS)
    wall(p, (HX1, HY0), (HX0, HY0), cream, holes=[(DX0 - FR, DX1 + FR, 0, CZ)], lines=HALL_XS)
    wall(p, (HX0, HY1), (HX1, HY1), cream, holes=[(OX0, OX1, 0, OH)], lines=HALL_XS)
    p.done()

    ZONE[0] = Z_HALL | Z_BAR
    p = Part("opening_floor", "room", dens=1.0, mode=GROUND)
    level(p, OX0, OX1, HY1, MY0, 0, floor, over=over)
    p.done()
    p = Part("opening", "room", dens=1.2)
    wall(p, (OX0, HY1), (OX0, MY0), cream, 0, OH)
    wall(p, (OX1, MY0), (OX1, HY1), cream, 0, OH)
    level(p, OX0, OX1, HY1, MY0, OH, cream, up=False)
    p.done()

    ZONE[0] = Z_BAR
    x0, x1, y0, y1 = PATCH
    p = Part("bar_floor", "room", dens=1.0, mode=GROUND)
    level(p, EX0, EX1, EY0, EY1, 0, floor, xs=BAR_XS, ys=BAR_YS, over=over)
    level(p, MX0, MX1, MY0, y0, 0, floor, xs=BAR_XS, ys=BAR_YS, over=over)
    level(p, MX0, MX1, y1, BACK, 0, floor, holes=[closet], xs=BAR_XS, ys=BAR_YS, over=over)
    p.done()
    p = Part("floor_bar", "bar", dens=1.0, mode=GROUND)
    level(p, x0, x1, y0, y1, 0, floor, xs=BAR_XS, ys=BAR_YS, over=over)
    p.done()
    p = Part("bar_ceiling", "room", dens=0.55)
    level(p, EX0, EX1, EY0, EY1, CZ, above, False, xs=BAR_XS, ys=BAR_YS, over=over)
    level(p, MX0, MX1, MY0, BACK, CZ, above, False, holes=[closet], xs=BAR_XS, ys=BAR_YS, over=over)
    p.done()
    p = Part("bar_walls", "room", dens=0.9)
    wall(p, (MX0, EY0), (MX0, NY0), cream, holes=[(GY0 - 0.07, GY1 + 0.07, 0, GH)], lines=BAR_YS)  # none under the frame: it would be black, and show at its edge
    wall(p, (EX1, EY0), (MX0, EY0), cream, lines=BAR_XS)
    wall(p, (EX1, MY0), (EX1, EY0), cream, lines=BAR_YS)
    wall(p, (MX1, MY0), (EX1, MY0), cream, holes=[(OX0, OX1, 0, OH)], lines=BAR_XS)
    wall(p, (MX1, BACK), (MX1, MY0), cream, holes=[(t - 0.07, f + 0.07, 0, DZ) for f, t, _ in SHUT], lines=BAR_YS)
    wall(p, (NX1, BACK), (MX1, BACK), cream, lines=BAR_XS)
    planks = mat("closet", (0.30, 0.19, 0.12), (0.17, 0.10, 0.065), bands=6, axis=(1, 1, 0), sharp=0.8)
    wall(p, (MX0, NY0), (NX1, NY0), planks, lines=BAR_XS)
    wall(p, (NX1, NY0), (NX1, BACK), planks, lines=BAR_YS)
    p.done()

    ZONE[0] = Z_BAR | Z_DESK
    p = Part("desk_door_floor", "room", dens=1.0, mode=GROUND)
    level(p, KX1, MX0, GY0, GY1, 0, floor, over=over)
    p.done()
    p = Part("desk_door", "room", dens=1.5)
    trim = mat("trim", (0.55, 0.52, 0.45), noise=0.1)
    a, b = KX1 - 0.015, MX0 + 0.015  # a frame that stands out of the wall on both sides
    p.box(a, b, GY0 - 0.07, GY0, 0, GH + 0.07, trim, "xXY")
    p.box(a, b, GY1, GY1 + 0.07, 0, GH + 0.07, trim, "xXy")
    p.box(a, b, GY0, GY1, GH, GH + 0.07, trim, "xXz")
    for c, d in ((a, KX1), (MX0, b)):  # its outer edge, only what stands out: what is in the wall is black
        p.box(c, d, GY0 - 0.07, GY1 + 0.07, 0, GH + 0.07, trim, "yYZ")
    p.box(KX1, MX0, GY0 - 0.07, GY1 + 0.07, 0, GH, behind(), "yYZ")
    p.done()

    ZONE[0] = Z_DESK
    p = Part("desk_floor", "room", dens=1.0, mode=GROUND)
    level(p, KX0, KX1, KY0, KY1, 0, floor, xs=DESK_XS, ys=DESK_YS, over=over)
    p.done()
    p = Part("desk_ceiling", "room", dens=0.55)
    level(p, KX0, KX1, KY0, KY1, CZ, above, False, xs=DESK_XS, ys=DESK_YS, over=over)
    p.done()
    p = Part("desk_walls", "room", dens=0.8)
    wall(p, (KX1, KY0), (KX0, KY0), cream, lines=DESK_XS)
    wall(p, (KX0, KY1), (KX1, KY1), cream, lines=DESK_XS)
    wall(p, (KX1, KY1), (KX1, KY0), cream, holes=[(GY0 - 0.07, GY1 + 0.07, 0, GH)], lines=DESK_YS)
    p.done()
    p = Part("blob_wall", "room", dens=1.15)
    wall(p, (P.BLOB_WALL_X, KY0), (P.BLOB_WALL_X, KY1), pic("blobs", pic_blobs()), lines=DESK_YS)
    p.done()


def curtains(name, spans):
    """Before the street windows, to the floor: x0, x1 of each."""
    cream = mat("curtain", (0.74, 0.66, 0.46), (0.52, 0.44, 0.28), bands=8, axis=(1, 0, 0))
    p = Part(name, "room", dens=0.9, cell=1.6)
    for a, b in spans:
        p.sheet((b, HY0 + 0.07, 0.12), (a - b, 0, 0), (0, 0, 2.43), cream)
        p.box(a, b, HY0, HY0 + 0.09, 2.55, 2.60, mat("rail", (0.75, 0.74, 0.70)), "Yz")
    p.done()


def build_hall():
    ZONE[0] = Z_HALL
    black = mat("black", (0.015, 0.015, 0.017), rough=0.45, spec=0.4)
    rail = mat("shelf", (0.16, 0.09, 0.05), noise=0.3)
    p = Part("coats", "room", dens=1.5)
    hooks = 1.62
    east = [(0, (0.10, 0.14, 0.32), 0.98), (2, (0.46, 0.07, 0.06), 0.74), (1, (0.13, 0.26, 0.14), 0.80), (0, (0.09, 0.09, 0.10), 1.08)]
    ys = [1.02 + 0.50 * i for i in range(4)]
    p.box(HX1 - 0.025, HX1, ys[0] - 0.25, ys[-1] + 0.25, hooks - 0.05, hooks + 0.07, rail, "xyYzZ")
    for (k, c, l), y in zip(east, ys):
        coat(p, HX1 - 0.02, y, 1, k, c, l)
    west = [(1, (0.55, 0.40, 0.10), 0.74), (2, (0.25, 0.27, 0.31), 0.78), (0, (0.30, 0.20, 0.12), 0.95)]
    ys = [1.42 + 0.48 * i for i in range(3)]  # behind where the door's leaf comes to rest
    p.box(HX0, HX0 + 0.025, ys[0] - 0.25, ys[-1] + 0.25, hooks - 0.05, hooks + 0.07, rail, "XyYzZ")
    for (k, c, l), y in zip(west, ys):
        coat(p, HX0 + 0.02, y, -1, k, c, l)
    p.done()
    p = Part("hall_things", "room", dens=1.2)
    for i, (x, y, c) in enumerate(((HX1 - 0.16, 0.95, (0.05, 0.05, 0.05)), (HX1 - 0.15, 1.40, (0.30, 0.16, 0.07)), (HX1 - 0.17, 2.05, (0.60, 0.60, 0.58)),
                                   (HX0 + 0.17, 1.75, (0.12, 0.12, 0.35)), (HX0 + 0.16, 2.30, (0.08, 0.06, 0.05)))):  # shoes, in pairs
        m = mat("shoe%d" % i, c, rough=0.6)
        for d in (-0.06, 0.06):
            p.box(x - 0.13, x + 0.13, y + d - 0.045, y + d + 0.045, 0, 0.055, m, "xXyYZ")
            s = 1 if x > (HX0 + HX1) / 2 else -1
            p.box(*sorted((x, x + s * 0.13)), y + d - 0.04, y + d + 0.04, 0.055, 0.12, m, "xXyYZ")
    p.box(DX0 + 0.03, DX1 - 0.03, HY0 + 0.22, HY0 + 0.80, 0, 0.012, mat("mat", (0.12, 0.09, 0.07), noise=0.4, scale=60), "Z")
    p.box(HX0, HX0 + 0.06, 0.55, 0.80, 1.35, 1.85, mat("meter", (0.70, 0.70, 0.66), rough=0.5), "XyYzZ")  # the meter's box
    p.box((HX0 + HX1) / 2 - 0.13, (HX0 + HX1) / 2 + 0.13, 1.50, 1.76, CZ - 0.09, CZ, mat("hall_lamp", (1.0, 0.82, 0.56), emit=0.45), "xXyYz")
    p.done()
    # a red curtain, drawn to the west of the opening
    red = mat("red_curtain", (0.42, 0.03, 0.03), (0.22, 0.012, 0.015), bands=14, axis=(1, 0, 0))
    p = Part("red_curtain", "room", dens=1.0, two=1)
    n, x0, x1 = 8, HX0 + 0.05, OX0 + 0.04
    pts = [(x0 + (x1 - x0) * i / n, HY1 - 0.07 - 0.07 * (i % 2)) for i in range(n + 1)]
    for a, b in zip(pts, pts[1:]):
        p.sheet((a[0], a[1], 0.04), (b[0] - a[0], b[1] - a[1], 0), (0, 0, 2.11), red)
    p.done()
    p = Part("red_rail", "room", dens=1.0)
    p.rod((HX0, HY1 - 0.10, 2.18), (HX1, HY1 - 0.10, 2.18), 0.014, 0.014, black, 4, caps=False)
    p.done()
    lamp("hall", "POINT", 7.0, (1.0, 0.76, 0.46), ((HX0 + HX1) / 2, 1.63, CZ - 0.16), "base", 0.10)


def build_bar_room():
    ZONE[0] = Z_BAR
    black = mat("black", (0.015, 0.015, 0.017), rough=0.45, spec=0.4)
    a, b = P.WINDOWS[0]
    curtains("curtains_bar", [(max(EX0 + 0.02, a - 0.2), min(EX1 - 0.02, b + 0.2))])

    # the part beside the hall: a round table, chairs, boxes
    tx, ty = (EX0 + EX1) / 2 + 0.25, 1.65
    p = Part("table", "room", dens=1.0)
    top, leg = mat("table", (0.46, 0.30, 0.17), noise=0.2, scale=5, stretch=(0.3, 3, 1)), mat("stool_leg", (0.05, 0.05, 0.055), rough=0.5)
    p.lathe([(0.48, 0.71), (0.48, 0.74)], 10, (tx, ty, 0), top, top=top, bottom=leg)
    p.rod((tx, ty, 0.02), (tx, ty, 0.71), 0.04, 0.04, leg, 5, caps=False)
    p.lathe([(0.26, 0), (0.24, 0.025)], 6, (tx, ty, 0), leg, top=leg)
    p.done()
    plain_chair(tx - 0.72, ty + 0.05, P.E, (0.55, 0.10, 0.06), 0)
    plain_chair(tx + 0.62, ty - 0.45, P.W + 0.5, (0.08, 0.25, 0.42), 1)
    plain_chair(tx + 0.25, ty + 0.75, P.S, (0.60, 0.50, 0.10), 2)
    p = Part("table_things", "room", dens=2.0)
    bottle(p, tx + 0.18, ty + 0.10, 0.74, 1.0)
    bottle(p, tx - 0.22, ty - 0.16, 0.74, 2.0)
    can(p, tx + 0.05, ty - 0.28, 0.74, (0.75, 0.05, 0.05))
    p.box(tx - 0.20, tx + 0.10, ty + 0.02, ty + 0.30, 0.74, 0.775, mat("pizza", (0.72, 0.60, 0.42), noise=0.2), "xXyYZ")
    p.done()
    p = Part("boxes_bar", "room", dens=0.9)
    for i, (x, y, w, d, z, h) in enumerate(((EX0 + 0.05, 0.50, 0.50, 0.42, 0, 0.36), (EX0 + 0.08, 0.52, 0.40, 0.36, 0.36, 0.28), (EX0 + 0.05, 1.00, 0.42, 0.50, 0, 0.42),
                                            (EX1 - 0.52, 0.55, 0.46, 0.40, 0, 0.30), (EX1 - 0.48, 0.58, 0.38, 0.34, 0.30, 0.34))):
        p.box(x, x + w, y, y + d, z, z + h, box_mat(i * 5 + 1), "xXyYZ")
    p.done()

    # on the walls: posters, shut doors to the rest of the house, a fire extinguisher
    p = Part("posters_bar", "room", dens=1.7)
    for k, q, z in ((0, ((MX0 + 0.012, 3.30), (MX0 + 0.012, 3.86)), 1.05), (2, ((EX1 - 0.012, 2.60), (EX1 - 0.012, 2.05)), 1.05), (1, ((MX1 - 0.17, MY0 + 0.012), (MX1 - 0.75, MY0 + 0.012)), 1.02),
                    (3, ((MX1 - 0.012, 6.75), (MX1 - 0.012, 6.15)), 1.10)):
        wall(p, *q, pic("poster%d" % k, pic_poster(k)), z, z + 0.82, zs=())
    p.done()
    p = Part("dartboard", "room", dens=2.0)
    q, r = Vector((MX1 - 0.03, 7.75, 1.60)), 0.23
    pts = [(math.cos(2 * math.pi * i / 12), math.sin(2 * math.pi * i / 12)) for i in range(12)]
    p.face([q + Vector((0, -u * r, v * r)) for u, v in pts], pic("dartboard", pic_dartboard()), [(0.5 + u * 0.48, 0.5 + v * 0.48) for u, v in pts])
    p.done()
    p = Part("doors_bar", "room", dens=0.9)
    for f, t, colour in SHUT:
        shut_door(p, (MX1, f), (MX1, t), colour)
    red = mat("extinguisher", (0.65, 0.03, 0.025), rough=0.35, spec=0.4)
    ex, ey = MX1 - 0.09, 5.10
    p.lathe([(0.065, 0.62), (0.065, 1.02), (0.03, 1.10)], 6, (ex, ey, 0), red, top=black, bottom=red)
    p.box(ex - 0.02, ex + 0.02, ey - 0.06, ey + 0.02, 1.10, 1.16, black, "xXyYZ")
    p.done()

    # the arcade machine: its outline from the side, its back to the wall
    cx, cy = P.ARCADE[:2]
    x0, y0, y1 = MX0 + 0.02, cy - 0.33, cy + 0.33
    s = (cx - x0) * 2 / 0.70  # its middle stays where places.py has it
    out = [(0, 0), (0.58, 0), (0.58, 0.82), (0.70, 0.92), (0.69, 1.00), (0.42, 1.08), (0.30, 1.52), (0.52, 1.60), (0.50, 1.82), (0, 1.82)]
    out = [(x0 + u * s, z) for u, z in out]
    cab = mat("arcade", (0.05, 0.04, 0.12), rough=0.5)
    side = pic("arcade_side", pic_arcade("side"), rough=0.5)
    uv = [((x - x0) / 0.72, z / 1.85) for x, z in out]
    p = Part("arcade", "room", dens=1.8)
    # the outline has hollows: cut into three pieces that have none
    for idx in ((0, 1, 2, 3, 4, 5), (0, 5, 6, 9), (6, 7, 8, 9)):
        p.face([(out[i][0], y0, out[i][1]) for i in idx], side, [uv[i] for i in idx])
        p.face([(out[i][0], y1, out[i][1]) for i in idx][::-1], side, [uv[i] for i in idx][::-1])
    shows = {4: cab, 5: pic("arcade_screen", pic_arcade("screen"), emit=1.0, rough=0.3), 7: pic("arcade_marquee", pic_arcade("marquee"), emit=0.5)}
    for i in range(1, 9):
        (xa, za), (xb, zb) = out[i], out[i + 1]
        p.sheet((xa, y0, za), (0, y1 - y0, 0), (xb - xa, 0, zb - za), shows.get(i, cab))
    (xa, za), (xb, zb) = out[4], out[5]
    put = lambda u, v: Vector((xa + (xb - xa) * v, y0 + (y1 - y0) * u, za + (zb - za) * v))
    p.rod(put(0.25, 0.45), put(0.25, 0.45) + Vector((0, 0, 0.09)), 0.009, 0.009, mat("chrome", (0.55, 0.55, 0.58), rough=0.35, spec=0.5), 4, caps=False)
    ball = put(0.25, 0.45) + Vector((0, 0, 0.09))
    red2 = mat("button_red", (0.85, 0.04, 0.03), emit=0.08)
    p.lathe([(0.012, -0.015), (0.024, 0.0), (0.012, 0.018)], 6, ball, red2, top=red2)
    for k, c in enumerate(((0.85, 0.04, 0.03), (0.95, 0.75, 0.05), (0.05, 0.35, 0.85))):
        q = put(0.52 + 0.13 * k, 0.45 + 0.12 * (k % 2))
        m = mat("button%d" % k, c, emit=0.10)
        p.lathe([(0.024, 0.0), (0.022, 0.016)], 6, q, m, top=m)
    p.done()

    # under the ceiling
    p = Part("wires_bar", "room", dens=0.5, two=1)
    fairy(p, P.FAIRY)
    lx, ly, lz = P.PARTY_LIGHT
    wire_run(p, [(lx, ly, CZ - 0.01), (MX0 + 0.01, GY1 + 0.5, CZ - 0.05)], 0.16)
    p.done()
    p = Part("lamps_bar", "room", dens=1.0)
    ceiling_lamp(p, 0.95, 1.55, 2.2)
    ceiling_lamp(p, 1.05, 4.10, 2.2)
    ceiling_lamp(p, 3.75, 5.75, 2.2)
    p.box(lx - 0.12, lx + 0.12, ly - 0.12, ly + 0.12, lz, CZ, black, "xXyYz")
    p.done()

    # the party: beams of colour down on the floor, on the walls, through both openings, and a wash
    beams = [((1.0, 0.1, 0.6), (0.7, 4.0, 0)), ((0.1, 0.5, 1.0), (2.9, 4.1, 0)), ((1.0, 0.75, 0.05), (1.5, 5.5, 0)), ((0.1, 1.0, 0.3), (3.6, 5.5, 0)),
             ((1.0, 0.15, 0.1), (4.5, 4.3, 0)), ((0.6, 0.2, 1.0), (1.3, 2.0, 0)), ((0.2, 0.9, 1.0), (3.55, 2.1, 0)), ((1.0, 0.2, 0.8), (-3.2, 4.6, 0)),
             ((0.2, 0.7, 1.0), (P.DESKS[1], 4.75, 0.8))]
    for c, (x, y, z) in beams:
        lamp("beam", "SPOT", 150, c, (lx, ly, lz - 0.02), "party", 0.03, aim=(x - lx, y - ly, z - lz), cone=34)
    lamp("wash", "POINT", 14, (0.75, 0.25, 1.0), (lx, ly, lz - 0.25), "party", 0.2)


def build_bar():
    ZONE[0] = Z_BAR
    black = mat("black", (0.015, 0.015, 0.017), rough=0.45, spec=0.4)
    chrome = mat("chrome", (0.55, 0.55, 0.58), rough=0.35, spec=0.5)
    ax0, ax1, ay0, ay1 = P.BAR
    e0, e1 = P.BAR_EDGE
    az = P.BAR_Z
    wood = pic("bar_wood", pic_bar_wood(ay1 - ay0, az - 0.04), rough=0.5, spec=0.3)
    # the front: the same wood, and the LEDs' light on it (led_hue turns it)
    front = lit_pic("bar_front", pic_bar_wood(ax1 - ax0, az - 0.04), pic_bar_glow(ax1 - ax0, az - 0.04), BAR_GLOW, "led", rough=0.5, spec=0.3)
    topm = mat("bar_top", (0.10, 0.05, 0.03), noise=0.3, scale=4, stretch=(0.2, 3, 1), rough=0.35, spec=0.4)
    p = Part("bar_front", "bar", dens=1.5)
    p.sheet((ax0, ay0, 0), (ax1 - ax0, 0, 0), (0, 0, az - 0.04), front)
    p.sheet((ax1, ay0, 0), (0, ay1 - ay0, 0), (0, 0, az - 0.04), wood)
    p.box(MX0, ax1 + 0.05, e0, ay0, az - 0.04, az, topm, "yz")  # the counter's edge hangs over the strip
    (l0, ly, lz), (l1, _, _) = P.LED_STRIP
    p.box(l0, l1, ly - 0.012, ly + 0.012, lz, lz + 0.03, pic("leds", pic_rainbow(), emit=1.2, group="led"), "yz")
    p.rod((ax0, ay0 - 0.20, 0.20), (ax1, ay0 - 0.20, 0.20), 0.024, 0.024, chrome, 5)
    for i in range(5):
        x = ax0 + 0.15 + (ax1 - ax0 - 0.3) * i / 4
        p.rod((x, ay0 - 0.20, 0.20), (x, ay0, 0.20), 0.014, 0.014, chrome, 3, caps=False)
    p.done()
    p = Part("bar_top", "room", dens=1.2)
    p.box(MX0, ax1 + 0.05, e0, e1, az - 0.04, az, topm, "ZXY")
    p.sheet((ax1, ay1, 0), (ax0 - ax1, 0, 0), (0, 0, az - 0.04), mat("bar_back", (0.07, 0.04, 0.03), noise=0.3))
    tx, ty, tz = P.TAP
    for dx in (-0.09, 0.09):  # two taps on one pipe
        tube(p, tx + dx, ty, tz, tz + 0.34, 0.030, 5, chrome)
        p.box(tx + dx - 0.015, tx + dx + 0.015, ty + 0.03, ty + 0.13, tz + 0.24, tz + 0.27, chrome, "xXYzZ")
        p.box(tx + dx - 0.014, tx + dx + 0.014, ty - 0.014, ty + 0.014, tz + 0.40, tz + 0.54, black, "xXyYZ")
    p.box(tx - 0.16, tx + 0.16, ty - 0.035, ty + 0.035, tz + 0.34, tz + 0.40, chrome, "xXyYzZ")
    p.done()
    for i, (x, y) in enumerate(P.STOOLS):
        stool(x, y, i)
    p = Part("bar_things", "room", dens=2.2)
    for x, y in ((-0.30, 7.28), (-0.36, 7.50), (-0.42, 7.36), (3.72, 7.28), (-0.22, 7.36)):
        bottle(p, x, y, az, rng.uniform(0, 6.3))
    glass = mat("beer", (0.75, 0.42, 0.06), rough=0.2, spec=0.5, emit=0.03)
    foam = mat("foam", (0.92, 0.90, 0.84))
    for x, y in ((2.62, 7.32), (tx + 0.09, ty + 0.12)):  # the second one stands under the tap
        tube(p, x, y, az, az + 0.13, 0.034, 6, glass, top=foam)
    p.box(-0.10, 0.12, 7.34, 7.56, az, az + 0.16, mat("till", (0.13, 0.13, 0.14), rough=0.5), "xXyYZ")
    p.done()

    # behind it: bottles at the closet and at the back wall, a fridge, crates of mate
    p = Part("bar_shelves", "room", dens=1.0)
    q = Part("bar_bottles", "room", dens=2.0, mode=CUTOUT, two=1)
    shelves(p, q, MX0 + 0.10, NX1 - 0.06, NY0, (1.22, 1.60, 1.98), 0)
    shelves(p, q, NX1 + 0.15, 3.95, BACK, (1.22, 1.60, 1.98), 3, 0.28)
    p.box(NX1 + 0.15, 3.95, BACK - 0.55, BACK, 0.82, 0.88, mat("bar_top", (0.10, 0.05, 0.03)), "yxXZz")  # a low counter
    p.box(NX1 + 0.15, 3.95, BACK - 0.50, BACK, 0, 0.82, mat("closet", (0.30, 0.19, 0.12)), "yX")
    fx0, fx1, fy = 4.12, 4.78, BACK - 0.62
    p.box(fx0, fx1, fy, BACK, 0, 1.80, mat("fridge", (0.06, 0.06, 0.065), rough=0.5), "xXyZ")
    p.sheet((fx0 + 0.03, fy - 0.012, 0.08), (fx1 - fx0 - 0.06, 0, 0), (0, 0, 1.66), pic("fridge_front", pic_fridge(), emit=0.22))
    p.done()
    q.done()
    cx, cy = P.CRATES
    side, capm = pic("crate", pic_crate(False), repeat=True), pic("crate_top", pic_crate(True))
    p = Part("crates", "room", dens=1.6)
    for x, y, n in ((cx, cy, 3), (cx + 0.03, cy + 0.34, 4), (cx - 0.01, cy + 0.68, 2)):
        h = 0.27 * n
        for p0, du in (((x - 0.20, y - 0.15, 0), (0.40, 0, 0)), ((x - 0.20, y + 0.15, 0), (0, -0.30, 0)), ((x + 0.20, y + 0.15, 0), (-0.40, 0, 0)),
                       ((x + 0.20, y - 0.15, 0), (0, 0.30, 0))):
            p.sheet(p0, du, (0, 0, h), side, uv=(0, 0, 1, n), cell=2.5)
        p.sheet((x - 0.20, y - 0.15, h), (0.40, 0, 0), (0, 0.30, 0), capm)
    bottle(p, cx - 0.047, cy, 0.27 * 3 - 0.10, 0.4)  # the last one, in its hole
    p.done()

    lamp("bar_back", "AREA", 1.4, (1.0, 0.80, 0.55), ((MX0 + NX1) / 2, NY0 - 0.35, 2.45), "base", size=(1.8, 0.1), aim=(0, 0.5, -1))
    lamp("bar_back", "AREA", 2.0, (1.0, 0.80, 0.55), (2.85, BACK - 0.50, 2.45), "base", size=(2.0, 0.1), aim=(0, 0.4, -1))
    # the strip under the bar's edge: the rainbow along its length. Narrow
    # beams out and down, so that each stool's seat and the floor before it
    # get the colour of the LEDs above them, not a mix of all
    n = 26
    (sx0, sy, sz), (sx1, _, _) = P.LED_STRIP
    for i in range(n):
        u = (i + 0.5) / n
        o = lamp("led", "SPOT", 3.0, colorsys.hsv_to_rgb(u, 1.0, 1.0), (sx0 + (sx1 - sx0) * u, sy, sz - 0.035), "led", 0.012, aim=(0, -0.8, -0.6), cone=60)
        o["u"] = u


def build_desk_room():
    ZONE[0] = Z_DESK
    black = mat("black", (0.015, 0.015, 0.017), rough=0.45, spec=0.4)
    plastic = mat("plastic", (0.04, 0.04, 0.045), rough=0.5)
    steel = mat("cabinet", (0.24, 0.25, 0.27), rough=0.5)
    (a0, a1), (b0, b1) = P.WINDOWS[2], P.WINDOWS[1]
    curtains("curtains_desks", [(max(KX0 + 0.02, a0 - 0.2), a1 + 0.2), (b0 - 0.2, b1 + 0.2)])

    # the plant
    px, py = P.PLANT
    p = Part("pot", "room", dens=1.2)
    p.lathe([(0.17, 0), (0.23, 0.42)], 6, (px, py, 0), mat("pot", (0.36, 0.17, 0.10), noise=0.15), top=mat("soil", (0.05, 0.035, 0.025)))
    p.rod((px, py, 0.42), (px, py, 0.80), 0.03, 0.02, mat("stem", (0.16, 0.22, 0.09)), 4, caps=False)
    p.done()
    leaf = pic("plant", pic_plant(), alpha=True, rough=0.55)
    p = Part("plant", "room", dens=1.5, mode=CUTOUT, two=1)
    for a in (0.2, 1.0, 1.8, 2.6):
        d = Vector((math.cos(a), math.sin(a), 0)) * 0.55
        p.sheet(Vector((px, py, 0.50)) - d, d * 2, (0, 0, 1.33), leaf)
    p.done()

    # the sofa, its back to the curtains; the bed on the floor
    x0, x1, y0, y1 = P.SOFA
    sz = P.SOFA_SEAT[2]
    leather = mat("sofa", (0.09, 0.075, 0.10), rough=0.5, noise=0.2, scale=30, spec=0.3)
    p = Part("sofa", "room", dens=1.0)
    p.box(x0 + 0.2, x1 - 0.2, y0 + 0.25, y1, 0.10, sz, leather, "YZ")
    p.box(x0, x1, y0, y0 + 0.25, 0.10, 0.88, leather, "YZxX")
    for a, b in ((x0, x0 + 0.2), (x1 - 0.2, x1)):
        p.box(a, b, y0 + 0.25, y1, 0.10, 0.62, leather, "YZxX")
    p.box(x1 - 1.05, x1 - 0.40, y0 + 0.01, y0 + 0.27, 0.885, 0.92, mat("blanket", (0.55, 0.10, 0.08), (0.75, 0.70, 0.55), bands=11, axis=(1, 0, 0), sharp=0.8), "YZxX")
    p.sheet((x1 - 0.40, y0 + 0.265, 0.60), (-0.65, 0, 0), (0, 0, 0.29), mat("blanket", (0.55, 0.10, 0.08)))
    p.done()
    fx, fy, fz, _ = P.FLOOR_BED  # who lies there has the head to the west
    p = Part("bed", "room", dens=1.0)
    tick = mat("mattress", (0.70, 0.70, 0.66), (0.20, 0.28, 0.48), bands=9, axis=(0, 1, 0), sharp=0.85)
    p.box(fx - 1.15, fx + 1.0, fy - 0.45, fy + 0.45, 0, fz, tick, "xXyYZ")
    p.box(fx - 1.14, fx - 0.84, fy - 0.30, fy + 0.30, fz, fz + 0.02, mat("pillow", (0.82, 0.82, 0.78)), "xXyYZ")
    p.rod((fx + 1.18, fy - 0.35, 0.11), (fx + 1.18, fy + 0.35, 0.11), 0.11, 0.11, mat("bag", (0.10, 0.30, 0.16), noise=0.2), 6)
    p.done()
    # beside the sofa: a low table with mate on it
    p = Part("low_table", "room", dens=1.3)
    lx0, ly0 = x1 + 0.12, y0 + 0.35
    wood = mat("table", (0.46, 0.30, 0.17), noise=0.2, scale=5, stretch=(0.3, 3, 1))
    p.box(lx0, lx0 + 0.5, ly0, ly0 + 0.5, 0.40, 0.43, wood, "xXyYZ")
    for dx in (0.02, 0.45):
        for dy in (0.02, 0.45):
            p.box(lx0 + dx, lx0 + dx + 0.03, ly0 + dy, ly0 + dy + 0.03, 0, 0.40, wood, "xXyY")
    bottle(p, lx0 + 0.15, ly0 + 0.30, 0.43, 0.5)
    can(p, lx0 + 0.38, ly0 + 0.36, 0.43, (0.10, 0.25, 0.65))
    lx, ly, lz = SOFA_LAMP
    tube(p, lx, ly, 0.43, lz - 0.10, 0.05, 6, mat("lamp_foot", (0.10, 0.28, 0.30), rough=0.3, spec=0.4))
    p.done()
    p = Part("sofa_lamp", "room", dens=1.5, two=1)
    p.lathe([(0.15, lz - 0.10), (0.09, lz + 0.09)], 8, (lx, ly, 0), mat("shade_sofa", (0.80, 0.45, 0.20), translucent=0.55, emit=0.13))
    p.done()
    lamp("sofa", "POINT", 3.5, (1.0, 0.62, 0.32), SOFA_LAMP, "base", 0.035)

    # the week's planning on the wall beside the door; the purple screen
    p = Part("whiteboard", "room", dens=0.6, fine=1)
    wall(p, (KX1 - 0.02, 3.25), (KX1 - 0.02, 1.75), pic("planning", pic_planning(), rough=0.4), 1.0, 2.0, zs=())
    p.done()
    x0, x1, z0, z1 = P.SCREEN
    sy = P.SCREEN_Y
    p = Part("purple", "room", dens=1.3)
    wall(p, (x1, sy), (x0, sy), pic("purple", pic_purple(), emit=1.5), z0, z1, zs=())
    p.box(x0, x1, sy - 0.03, sy, z0, z1, plastic, "xXyzZ")
    for x in (x0 + 0.2, x1 - 0.2):
        p.rod((x, sy - 0.015, z1), (x, sy - 0.015, CZ), 0.012, 0.012, plastic, 3, caps=False)
    p.done()

    # the drawers with parts in the corner, boxes on them
    hx0, hx1, hy0, hy1 = P.SHELVES
    p = Part("drawers", "room", dens=1.7)
    n = 3
    for i in range(n):
        a, b = hx0 + (hx1 - hx0) * i / n, hx0 + (hx1 - hx0) * (i + 1) / n
        w = (b - a) / 1.4  # the picture is 1.4 m wide
        wall(p, (b, hy1), (a, hy1), pic("drawers%d" % i, pic_drawers(40 + i)), 0, 2.2, uv=(0.5 - w / 2, 0, 0.5 + w / 2, 1), zs=())
    p.done()
    p = Part("drawers_box", "room", dens=0.9)
    p.box(hx0, hx1, hy0, hy1, 0, 2.2, steel, "XZ", cell=2.5)
    for i, (x, w, h) in enumerate(((0.10, 0.5, 0.28), (0.75, 0.4, 0.22), (1.25, 0.5, 0.30))):
        p.box(hx0 + x, hx0 + x + w, hy0 + 0.05, hy1 - 0.03, 2.2, 2.2 + h, box_mat(i), "xXYZ")
    p.done()

    # metal racks with boxes at the north end of the white wall
    rx0, rx1, ry0, ry1 = P.RACKS
    zinc = mat("rack", (0.42, 0.43, 0.45), rough=0.45, spec=0.4)
    p = Part("racks", "room", dens=1.0)
    k = 0
    half = (ry0 + ry1) / 2
    for a, b in ((ry0, half - 0.02), (half + 0.02, ry1)):
        for x in (rx0, rx1 - 0.035):
            for y in (a, b - 0.035):
                p.box(x, x + 0.035, y, y + 0.035, 0, 2.0, zinc, "XyY" if x != rx0 else "yY")
        for z in (0.10, 0.62, 1.14, 1.66):
            p.box(rx0, rx1, a, b, z, z + 0.03, zinc, "XZz")
            y = a + 0.06
            while y < b - 0.25:
                w, h, d = rng.uniform(0.22, 0.46), rng.uniform(0.16, 0.42), rng.uniform(0.30, 0.46)
                w = min(w, b - 0.05 - y)
                p.box(rx1 - 0.04 - d, rx1 - 0.04, y, y + w, z + 0.03, z + 0.03 + h, box_mat(k), "XyYZ")
                k += 1
                y += w + rng.uniform(0.03, 0.14)
    p.done()

    # filing cabinets at the east wall, the printer on them
    cx0, cx1, cy0, cy1 = P.CABINETS
    p = Part("cabinets", "room", dens=1.2)
    n = 5
    greys = [(0.42, 0.43, 0.42), (0.50, 0.47, 0.38), (0.42, 0.43, 0.42), (0.16, 0.22, 0.30), (0.42, 0.43, 0.42)]
    high = 1.32
    for i in range(n):
        a, b = cy0 + (cy1 - cy0) * i / n, cy0 + (cy1 - cy0) * (i + 1) / n
        wall(p, (cx0, b - 0.005), (cx0, a + 0.005), pic("cabinet%d" % (i % 4), pic_cabinet(4 if i != 3 else 2, greys[i])), 0, high, zs=())
    p.box(cx0 + 0.004, cx1 + 0.05, cy0, cy1, 0, high, steel, "yYZ")
    y = cy0 + 0.65
    p.box(cx0 + 0.04, cx1, y, y + 0.50, high, high + 0.30, mat("printer", (0.72, 0.72, 0.69), rough=0.5), "xyYZ")
    p.box(cx0 - 0.10, cx0 + 0.04, y + 0.08, y + 0.42, high + 0.06, high + 0.075, mat("paper", (0.88, 0.88, 0.84)), "xyYZ")
    for i, (dy, w, h) in enumerate(((0.08, 0.42, 0.26), (1.35, 0.36, 0.20), (1.80, 0.40, 0.34))):
        p.box(cx0 + 0.08, cx1, cy0 + dy, cy0 + dy + w, high, high + h, box_mat(i * 2 + 1), "xyYZ")
    p.done()

    # at the back wall, which has no window: a bench with tools over it, a 3D printer on it
    x0, x1, y = P.DESKS[0] - 0.75, P.DESKS[1] + 0.75, KY1 - 0.65
    top = mat("desk", (0.62, 0.53, 0.38), noise=0.10, scale=5, stretch=(0.3, 3, 1))
    p = Part("bench", "room", dens=1.1, cell=1.6)
    p.box(x0, x1, y, KY1, 0.84, 0.88, top, "yxXZ")
    for x in (x0 + 0.05, (x0 + x1) / 2, x1 - 0.10):
        p.box(x, x + 0.05, y + 0.03, KY1, 0, 0.84, mat("desk_leg", (0.30, 0.30, 0.31), rough=0.5), "yxX")
    for i, (x, w, h) in enumerate(((0.20, 0.55, 0.40), (1.75, 0.42, 0.30), (2.30, 0.50, 0.46))):
        p.box(x0 + x, x0 + x + w, y + 0.15, KY1 - 0.05, 0, h, box_mat(i * 3 + 2), "yxXZ")
    q = (x0 + x1) / 2
    wall(p, (q - 1.2, KY1 - 0.02), (q + 1.2, KY1 - 0.02), pic("pegboard", pic_pegboard()), 1.12, 2.02, zs=())
    bx0, by0, r = x0 + 0.25, y + 0.12, 0.42  # the 3D printer: a frame of rods, a bed, a roll of plastic
    orange = mat("printer3d", (0.85, 0.28, 0.03), rough=0.5)
    for dx in (0, r):
        for dy in (0, r - 0.02):
            p.box(bx0 + dx, bx0 + dx + 0.022, by0 + dy, by0 + dy + 0.022, 0.88, 1.36, black, "yxXY")
        p.box(bx0 + dx, bx0 + dx + 0.022, by0, by0 + r, 1.34, 1.362, black, "xXzZ")
    p.box(bx0, bx0 + r, by0, by0 + 0.022, 1.34, 1.362, black, "yzZ")
    p.box(bx0, bx0 + r, by0 + 0.18, by0 + 0.20, 1.12, 1.14, mat("chrome", (0.55, 0.55, 0.58), rough=0.35, spec=0.5), "yzZ")
    p.box(bx0 + 0.16, bx0 + 0.24, by0 + 0.14, by0 + 0.21, 1.07, 1.17, orange, "xXyzZ")
    p.box(bx0 + 0.05, bx0 + r - 0.05, by0 + 0.05, by0 + r - 0.05, 0.92, 0.935, mat("print_bed", (0.12, 0.25, 0.55), rough=0.4), "xXyZ")
    p.box(bx0 + 0.15, bx0 + 0.25, by0 + 0.13, by0 + 0.23, 0.935, 1.06, mat("printed", (0.10, 0.65, 0.45)), "xXyZ")
    p.rod((bx0 + r + 0.12, by0 + 0.2, 1.03), (bx0 + r + 0.20, by0 + 0.2, 1.03), 0.11, 0.11, orange, 8)
    p.done()

    # under the ceiling: the wire of the small bulbs, cables, the lamps, the small coloured one
    p = Part("wires_desks", "room", dens=0.5, two=1)
    fairy(p, P.FAIRY_DESKS)
    mid = (P.DESKS[0] + P.DESKS[1]) / 2
    ys = [q[1] for q in P.DESK_LAMPS]
    for a, b in zip(ys, ys[1:]):
        wire_run(p, [(mid, (a + b) / 2, CZ), (mid, (a + b) / 2, P.DESK_Z)], 0.0, 1)
    wire_run(p, [(mid, (ys[0] + ys[1]) / 2, CZ - 0.01), (P.SCREEN[1] - 0.3, P.SCREEN_Y, P.SCREEN[3])], 0.10)
    wire_run(p, [(mid, (ys[1] + ys[2]) / 2, CZ - 0.01), (P.RACKS[1], 8.4, CZ - 0.06)], 0.22)
    p.done()
    p = Part("lamps_desks", "room", dens=1.0)
    ceiling_lamp(p, -3.1, 2.05, 2.6)
    ceiling_lamp(p, -2.3, 6.2, 2.6, False)
    ceiling_lamp(p, -4.6, 9.15, 3.0)
    ceiling_lamp(p, KX0 + 1.15, 5.4, 4.0, False)  # before the white wall: its red shapes are what one knows the place by
    lx, ly, lz = DESK_PARTY
    p.box(lx - 0.08, lx + 0.08, ly - 0.08, ly + 0.08, lz, CZ, black, "xXyYz")
    p.done()
    # the party's light reaches this room through its door; this lamp helps it
    beams = [((1.0, 0.15, 0.6), 60, (-3.1, 0.9, 0.5)), ((0.1, 0.5, 1.0), 60, (-1.4, 2.4, 0.0)), ((1.0, 0.6, 0.05), 130, (-7.5, 4.6, 1.3)),
             ((0.15, 1.0, 0.4), 60, (-2.0, 4.6, 0.0)), ((0.6, 0.2, 1.0), 110, (-4.4, 6.0, 0.9)), ((1.0, 0.1, 0.2), 130, (-2.4, 8.2, 0.0))]
    for c, e, (x, y, z) in beams:
        lamp("beam_desks", "SPOT", e, c, (lx, ly, lz - 0.02), "party", 0.03, aim=(x - lx, y - ly, z - lz), cone=38)
    lamp("wash_desks", "POINT", 7, (0.45, 0.30, 1.0), (lx, ly, lz - 0.25), "party", 0.2)


def build_desks():
    """Two rows back to back along the room's length, one top: who sits there
    looks east or west."""
    ZONE[0] = Z_DESK
    x0, x1, y0, y1 = P.DESKS
    mid, z = (x0 + x1) / 2, P.DESK_Z
    top = mat("desk", (0.62, 0.53, 0.38), noise=0.10, scale=5, stretch=(0.3, 3, 1))
    leg = mat("desk_leg", (0.30, 0.30, 0.31), rough=0.5)
    plastic = mat("plastic", (0.04, 0.04, 0.045), rough=0.5)
    ys = sorted({s[1] for s in P.SEATS})
    between = [(a + b) / 2 for a, b in zip(ys, ys[1:])]
    p = Part("desks", "room", dens=1.15, cell=1.6)
    p.box(x0, x1, y0, y1, z - 0.03, z, top, "ZxXyY")
    for y in [y0 + 0.03] + between + [y1 - 0.06]:
        p.box(x0 + 0.06, x1 - 0.06, y, y + 0.03, 0, z - 0.03, leg, "xXyY")
    p.done()
    # the top from below, for a camera near the floor: few texels will do
    p = Part("desks_under", "room", dens=0.3, cell=1.6)
    p.box(x0, x1, y0, y1, z - 0.03, z, leg, "z")
    p.done()

    # at each seat a screen, a keyboard, a mouse
    kinds = ["code", "terminal", "desktop", "scope", "code", "terminal"]
    keys = pic("keys", pic_keys())
    p = Part("screens", "room", dens=1.6)
    q = Part("keyboards", "room", dens=2.0)
    for i, (sx, y, yaw) in enumerate(P.SEATS):
        s = -1 if sx < mid else 1  # which side of the middle
        shows = pic("screen%d" % i, pic_screen(kinds[i], i), emit=1.1, rough=0.3)
        near, far = "xX" if s < 0 else "Xx"  # the face to who sits there, the back
        a, b = sorted((mid + s * 0.21, mid + s * 0.25))
        zz = z + 0.11
        p.box(a, b, y - 0.27, y + 0.27, zz, zz + 0.33, plastic, "yYZ" + far)
        p.box(a, b, y - 0.27, y + 0.27, zz, zz + 0.33, shows, near)
        a, b = sorted((mid + s * 0.17, mid + s * 0.21))
        p.box(a, b, y - 0.03, y + 0.03, z, zz + 0.1, plastic, "yY" + far)
        a, b = sorted((mid + s * 0.10, mid + s * 0.28))
        p.box(a, b, y - 0.11, y + 0.11, z, z + 0.012, plastic, "ZyY" + near)
        k = (x0 if s < 0 else x1) - s * P.KEYS  # the middle of the keys
        q.box(k - 0.075, k + 0.075, y - 0.22, y + 0.22, z, z + 0.022, plastic, "yY" + near, cell=1)
        q.sheet((k + s * 0.075, y - s * 0.22, z + 0.022), (0, s * 0.44, 0), (-s * 0.15, 0, 0), keys)
        my = y + s * 0.33  # at the right hand
        q.box(k - 0.05, k + 0.05, my - 0.03, my + 0.03, z, z + 0.03, plastic, "xXyYZ")
    p.done()
    q.done()

    # the lamps on the desks: a foot, a stem, a shade that glows
    shades = [((0.82, 0.74, 0.55), 8), ((0.55, 0.10, 0.06), 8), ((0.85, 0.85, 0.80), 8)]
    p = Part("lamp_feet", "room", dens=1.5)
    q = Part("lamp_shades", "room", dens=1.8, two=1)
    brass = mat("brass", (0.35, 0.25, 0.10), rough=0.4)
    for i, (x, y, lz) in enumerate(P.DESK_LAMPS):
        p.lathe([(0.085, z), (0.075, z + 0.02)], 6, (x, y, 0), brass, top=brass)
        p.rod((x, y, z + 0.02), (x, y, lz - 0.04), 0.012, 0.012, brass, 4, caps=False)
        colour, sides = shades[i % 3]
        m = mat("shade%d" % i, colour, translucent=0.55, emit=0.20 if i != 1 else 0.09)
        q.lathe([(0.165, lz - 0.12), (0.10, lz + 0.11)], sides, (x, y, 0), m)
        lamp("desk%d" % i, "POINT", 5.0, WARM, (x, y, lz), "base", 0.035)
    p.done()
    q.done()

    # mate, cans, small things: from the desks' middle, x across and y along,
    # clear of the keys and of the hands on them
    p = Part("bottles", "room", dens=2.6)
    for dx, y in ((-0.60, ys[0] - 0.55), (0.52, ys[0] + 0.62), (-0.48, between[0] - 0.05), (0.62, between[1] + 0.02), (-0.55, ys[2] + 0.50), (0.05, between[0] + 0.12)):
        bottle(p, mid + dx, y, z, rng.uniform(0, 6.3))
    p.done()
    p = Part("desk_things", "room", dens=2.0)
    for dx, y, col in ((-0.66, between[0] + 0.12, (0.75, 0.05, 0.05)), (0.58, ys[0] - 0.50, (0.10, 0.25, 0.65)), (0.40, between[0] - 0.14, (0.10, 0.50, 0.15)),
                       (-0.42, between[1] + 0.10, (0.75, 0.05, 0.05)), (0.66, ys[2] + 0.52, (0.80, 0.80, 0.82)), (0.10, ys[2] + 0.48, (0.9, 0.55, 0.05))):
        can(p, mid + dx, y, z, col)
    small = [  # x from the middle, y, size x, y, z, colour
        (-0.35, ys[0] - 0.52, 0.15, 0.08, 0.04, (0.85, 0.62, 0.05)),       # a meter
        (0.24, ys[0] - 0.50, 0.16, 0.14, 0.10, (0.06, 0.12, 0.35)),        # the soldering iron's box
        (-0.55, between[1] - 0.12, 0.06, 0.17, 0.012, (0.85, 0.85, 0.82)), # a breadboard
        (0.28, between[1] - 0.06, 0.24, 0.22, 0.11, (0.10, 0.10, 0.11)),   # a power supply
        (0.0, between[0] - 0.10, 0.07, 0.26, 0.035, (0.80, 0.80, 0.78)),   # a socket strip
        (-0.62, between[0] - 0.14, 0.22, 0.14, 0.012, (0.88, 0.88, 0.84)), # paper
        (0.62, between[0] + 0.10, 0.16, 0.11, 0.05, (0.45, 0.08, 0.08)),
        (-0.10, ys[2] + 0.52, 0.12, 0.10, 0.07, (0.08, 0.30, 0.12)),
        (0.36, ys[2] + 0.54, 0.16, 0.12, 0.06, (0.55, 0.40, 0.24)),
    ]
    for dx, y, sx, sy, sz, col in small:
        x = mid + dx
        p.box(x - sx / 2, x + sx / 2, y - sy / 2, y + sy / 2, z, z + sz, mat("thing_%02x%02x%02x" % rgb(col), col, rough=0.6, noise=0.1), "xXyYZ", cell=1)
    tube(p, mid - 0.34, ys[1] + 0.38, z, z + 0.095, 0.042, 6, mat("mug", (0.85, 0.84, 0.80)), top=mat("coffee", (0.05, 0.03, 0.02)))
    x, y = mid + 0.44, ys[1] + 0.40  # a badge with its screen on
    p.box(x - 0.04, x + 0.04, y - 0.03, y + 0.03, z, z + 0.012, plastic, "xXyY")
    p.sheet((x - 0.04, y - 0.03, z + 0.012), (0.08, 0, 0), (0, 0.06, 0), mat("badge", (0.3, 1.0, 0.5), emit=0.9))
    p.done()

    cloths = [(0.50, 0.05, 0.05), (0.06, 0.13, 0.42), (0.035, 0.035, 0.04)]
    for i, (x, y, yaw) in enumerate(P.SEATS):
        k = (i + (i // 3)) % 3
        chair(x, y, yaw, mat("cloth%d" % k, cloths[k], noise=0.15, scale=40), i)


# ---------------------------------------------------------------- light

def lamp(name, kind, energy, colour, loc, group, radius=0.05, aim=None, cone=None, size=None):
    d = bpy.data.lights.new(name, kind)
    d.energy = energy
    d.color = colour
    if kind in ("POINT", "SPOT"):
        d.shadow_soft_size = radius
    if kind == "SPOT":
        d.spot_size = math.radians(cone)
        d.spot_blend = 0.35
    if kind == "AREA":
        d.shape = "RECTANGLE"
        d.size, d.size_y = size
    o = bpy.data.objects.new(name, d)
    o.location = loc
    if aim is not None:
        o.rotation_euler = Vector(aim).to_track_quat("-Z", "Y").to_euler()
    coll("L_" + group).objects.link(o)
    return o


GROUPS = ("base", "party", "led")


def light_group(*names):
    """Only these groups of light are on."""
    for g in GROUPS:
        for o in coll("L_" + g).objects:
            o.hide_render = g not in names
    for socket, strength, g in EMIT:
        socket.default_value = strength if g in names else 0.0
    bpy.context.scene.world.node_tree.nodes["Background"].inputs[1].default_value = SKY_LIGHT if "base" in names else 0.0


def led_hue(n):
    """Turns the colours of the strip under the bar by n * 120 degrees."""
    for o in coll("L_led").objects:
        o.data.color = colorsys.hsv_to_rgb((o["u"] + n / 3.0) % 1.0, 1.0, 1.0)
    to_image("leds", Image.fromarray(np.roll(np.asarray(pic_rainbow()), -int(round(256 * n / 3.0)), axis=1)))
    to_image("bar_front_glow", pic_bar_glow(P.BAR[1] - P.BAR[0], P.BAR_Z - 0.04, n))


def plug(on):
    """Something in the door's hole, where the leaf is when it is shut."""
    o = bpy.data.objects.get("plug")
    if o is None:
        me = bpy.data.meshes.new("plug")
        y = P.DOOR_HINGE[1] - 0.001  # where the floor is cut: no texel of it is on both sides; a plane without thickness: what it stands on stays lit on both sides of it
        me.from_pydata([(DX0, y, 0), (DX1, y, 0), (DX1, y, DZ), (DX0, y, DZ)], [], [(0, 1, 2, 3)])
        me.materials.append(mat("plug", (0.02, 0.02, 0.02)))
        o = bpy.data.objects.new("plug", me)
        coll("aux").objects.link(o)
    o.hide_render = not on


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    EMIT.clear()
    PICS.clear()
    for g in GROUPS:
        coll("L_" + g)
    build_street()
    build_inside()
    plug(True)
    light_group("base")


def cycles(samples, width, height_px, gpu=False):
    """With gpu=True, run it under the lock: see NOTES.md."""
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.samples = samples
    s.cycles.use_denoising = True
    s.cycles.max_bounces = 6
    s.cycles.sample_clamp_indirect = 4.0
    s.render.resolution_x = width
    s.render.resolution_y = height_px
    s.render.resolution_percentage = 100
    s.cycles.device = "CPU"
    if gpu:
        p = bpy.context.preferences.addons["cycles"].preferences
        try:
            p.compute_device_type = "HIP"
            p.get_devices()
            for d in p.devices:
                d.use = d.type == "HIP"
            s.cycles.device = "GPU"
        except Exception as e:  # no such GPU: the CPU does it
            print("no GPU:", e)
    s.view_settings.view_transform = "Standard"
