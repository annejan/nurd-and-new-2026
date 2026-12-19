# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""Packs what bake.py made into data/story/set.bin for src/set.c.

    python3 tools/space/pack.py data/bake data/story

Exposure and colour are settled here, so a change of them needs no new bake.
The sky is painted here too: stars, a small moon, far houses and bare trees.

Layout: the pony project's PCS3 (little endian, everything 64-byte aligned)
with three changes, in a chunk's last whole number and, after the lanterns,
the openings and the screens:
    "PCS3", u32 textures, chunks, cards (none here), bulbs, lanterns
    per texture: u32 w, h, levels, bits, offset[6]
    per chunk:   u32 vertices' offset, triangles' offset, nv, nt, texture,
                 mode, flags; f32 density, sphere[4]
                 flags: bit 0 two-sided; bits 8 to 15 from where it is
                 seen, a bit for each zone: 1 the street, 2 the hall, 4 the
                 bar's room, 8 the desk room; an opening's frame has two.
                 16: the roof, not for who looks into the rooms from above
    bulbs (4 f32: x, y, z, colour 0 to 4), lanterns (3 f32),
    three openings (6 f32 each: the axis the wall stands across, 0 or 2; its
    face to the zone before and to the zone after; from, to; how high): the
    door, the hall's opening, the desk room's door, in the demo's axes
    u32 screens; per screen: u32 what it shows (screen_places()), x, y, w, h: its
                 rectangle in texture 6, in texels of level 0; f32 its
                 middle[3], and [3] the way it faces, in the demo's axes
Textures: 0 the street, 1 all that is inside, 2 3 4 the bar with the hue of its LEDs
turned by 0, 120 and 240 degrees, 5 the sky (16 bits), 6 the screens on the
desks and the arcade machine's: empty here, src/set.c draws in it while the
demo runs. Their surfaces are taken out of the room's chunks; what bake.py made
of them stays in the room's picture, where nothing looks at it.
"""

import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import places as P

# Exposure of the two groups of light, base and party, for each atlas
EXPOSE = {"street": (9.0, 2.1), "room": (5.0, 2.6), "bar": (5.0, 2.6)}
LED = 4.5  # the LEDs' strength against the party's other light
LED_BASE = 0.5  # and so much of their light in the base picture: the bar is a rainbow also without a party
LED_SAT = 1.25  # and more colour in the bar's party light: the rainbow must read
OPAQUE, GROUND, CUTOUT, SKY = range(4)
Z_STREET, Z_ROOF = 1, 16  # scene.py has them all
LEVELS = 6  # all that src/stage.h has: far text is a blur, not a flicker
FEW = 26  # a chunk with less triangles is joined with its like
MOST_VERTS = 1400  # src/stage.c turns a chunk's vertices in a table of STAGE_VERTS (1500)
# The sky's picture, from straight up to under the horizon: degrees, and how
# far down the picture. Most of its rows are for where the houses and trees are.
LAT = ([90.0, 40.0, -3.0, -15.0], [0.0, 0.20, 0.94, 1.0])
SKY_SIZE = (2048, 384)
SCREEN = (64, 40)  # texels of a screen that moves; src/set.c has the same numbers
SCREEN_LEVELS = 4  # the smallest is 8 x 5 a screen


def sky_row(deg, h):
    return np.interp(-np.asarray(deg, np.float64), [-d for d in LAT[0]], LAT[1]) * h
rng = np.random.default_rng(1)


def show(c, e, sat=1.10):
    """Linear light to what the panel gets: a soft shoulder, gamma, a bit more colour."""
    c = np.maximum(c.astype(np.float32), 0) * e
    c = 1 - np.exp(-c)
    c = np.power(c, 1 / 2.2)
    g = c.mean(-1, keepdims=True)
    return np.clip(g + (c - g) * sat, 0, 1)


def under_white(n, f, ka=0.75, knee=0.70):
    """The flash, less of it where the curtains and the white boards are light
    already: so that the sum of both (n * ka + f) goes softly to white and
    their folds and edges stay to be seen. Its colour stays."""
    x = (n * ka + f).max(-1, keepdims=True)
    room = 1 - knee
    soft = np.where(x > knee, knee + room * (1 - np.exp(-(x - knee) / room)), x)
    return f * np.clip(1 + (soft - x) / np.maximum(f.max(-1, keepdims=True), 1e-3), 0.1, 1)


def half(a):
    h, w = a.shape[0] // 2 * 2, a.shape[1] // 2 * 2
    a = a[:h, :w]
    return (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]) / 4


def q565(c):
    """RGB 0..1 to RGB565, dithered by noise."""
    n = rng.random(c.shape, np.float32)
    v = np.floor(c * np.array([31, 63, 31], np.float32) + n).astype(np.uint32)
    v = np.minimum(v, np.array([31, 63, 31], np.uint32))
    return v[..., 0] << 11 | v[..., 1] << 5 | v[..., 2]


def texels(base, party):
    """Two RGB pictures 0..1 in 32 bits, dithered by noise, each colour with
    room above it: src/stage.c lights three colours with one multiplication."""
    def bits(c, top):
        v = np.floor(c * np.array(top, np.float32) + rng.random(c.shape, np.float32)).astype(np.uint32)
        return np.minimum(v, np.array(top, np.uint32))
    n, f = bits(base, (31, 63, 31)), bits(party, (31, 31, 31))
    return n[..., 2] | n[..., 0] << 11 | n[..., 1] << 21 | f[..., 2] << 5 | f[..., 0] << 16 | f[..., 1] << 27


textures, blob = [], bytearray()


def put(b):
    while len(blob) % 64:
        blob.append(0)
    at = len(blob)
    blob.extend(b)
    return at


def soften(c):
    """A quarter of each neighbour's colour, half of its own: both ways."""
    p = np.pad(c, ((1, 1), (1, 1), (0, 0)), mode="edge")
    p = (p[:-2] + 2 * p[1:-1] + p[2:]) / 4
    return (p[:, :-2] + 2 * p[:, 1:-1] + p[:, 2:]) / 4


def texture(base, party=None, alpha=None, levels=3, soft=None):
    """base, party: pictures as the panel gets them, 0..1; alpha: 0 in the
    cut-outs' holes. Without party: 16 bits, for the sky. soft: 1 where the
    text is. The renderer takes one texel for a pixel where up to 1.74
    texels go in a pixel, and thin letters fall apart then: there each level
    is made softer, so that less is lost between two texels."""
    h, w = base.shape[:2]
    off = []
    a = None if alpha is None else alpha.astype(np.float32)[..., None]
    n, f = base.astype(np.float32), None if party is None else party.astype(np.float32)
    if a is not None:
        n, f = n * a, f * a
    s = None if soft is None else soft.astype(np.float32)[..., None]
    for l in range(levels):
        if party is None:
            off.append(put(q565(np.clip(n, 0, 1)).astype("<u2").tobytes()))
        else:
            d = 1.0 if a is None else np.maximum(a, 1e-3)
            ns, fs = (n, f) if s is None else (np.where(s > 0, soften(n), n), np.where(s > 0, soften(f), f))
            t = np.maximum(texels(np.clip(ns / d, 0, 1), np.clip(fs / d, 0, 1)), 1)
            if a is not None:
                t = np.where(a[..., 0] > (0.45 if l == 0 else 0.38), t, 0)
            off.append(put(t.astype("<u4").tobytes()))
        if l + 1 < levels:
            n, f, a, s = half(n), None if f is None else half(f), None if a is None else half(a), None if s is None else half(s)
    textures.append((w, h, levels, 16 if party is None else 32, off))
    return len(textures) - 1


def fill_holes(c, a):
    """What no triangle covers takes the colours round it, for the smaller levels."""
    if min(a.shape) <= 4:
        return np.where(a[..., None] > 0, c / np.maximum(a[..., None], 1e-6), c.mean((0, 1)))
    m = (a > 0.5).astype(np.float32)
    ca = half(c * m[..., None])
    ma = half(m)
    up = fill_holes(ca / np.maximum(ma, 1e-6)[..., None] * (ma > 0)[..., None], (ma > 0).astype(np.float32))
    up = up.repeat(2, 0).repeat(2, 1)
    if up.shape[:2] != c.shape[:2]:  # an odd size: the last row or column again
        up = np.pad(up, ((0, c.shape[0] - up.shape[0]), (0, c.shape[1] - up.shape[1]), (0, 0)), mode="edge")
    return np.where(m[..., None] > 0, c, up)


def holes(Z, G, w, h):
    """1 where a surface is, 0 where a cut-out's picture has a hole; None
    when the atlas has no cut-outs."""
    if not Z["cut"].any():
        return None
    names = sorted(k for k in G.files if k.startswith("cut_"))
    a = np.ones((h, w), np.float32)
    px = Z["uv"].astype(np.float64) * (w, h)
    px[..., 1] = h - px[..., 1]
    for t in np.nonzero(Z["cut"])[0]:
        pic = G[names[Z["cut"][t] - 1]].astype(np.float32) / 255
        A = np.linalg.solve(np.c_[px[t], np.ones(3)], Z["tex"][t].astype(np.float64))  # texel to the picture's u, v
        # as coarse as the texels are
        step = int(max(1, min(np.abs(A[:2, 0]).max() * pic.shape[1], np.abs(A[:2, 1]).max() * pic.shape[0])))
        if step > 1:
            hh, ww = pic.shape[0] // step * step, pic.shape[1] // step * step
            pic = pic[:hh, :ww].reshape(hh // step, step, ww // step, step).mean((1, 3))
        x0, y0 = np.maximum(np.floor(px[t].min(0)).astype(int) - 2, 0)
        x1, y1 = np.minimum(np.ceil(px[t].max(0)).astype(int) + 2, (w, h))
        ys, xs = np.mgrid[y0:y1, x0:x1] + 0.5
        u = xs * A[0, 0] + ys * A[1, 0] + A[2, 0]
        v = xs * A[0, 1] + ys * A[1, 1] + A[2, 1]
        u = u - np.floor(u) if (Z["tex"][t][:, 0].max() > 1.01) else u
        col, row = u * pic.shape[1] - 0.5, (1 - v) * pic.shape[0] - 0.5
        ok = (u >= 0) & (u <= 1) & (v >= 0) & (v <= 1)
        c0, r0 = np.clip(np.floor(col).astype(int), 0, pic.shape[1] - 1), np.clip(np.floor(row).astype(int), 0, pic.shape[0] - 1)
        c1, r1 = np.minimum(c0 + 1, pic.shape[1] - 1), np.minimum(r0 + 1, pic.shape[0] - 1)
        fc, fr = np.clip(col - c0, 0, 1), np.clip(row - r0, 0, 1)
        s = (pic[r0, c0] * (1 - fc) + pic[r0, c1] * fc) * (1 - fr) + (pic[r1, c0] * (1 - fc) + pic[r1, c1] * fc) * fr
        a[y0:y1, x0:x1] = np.where(ok, s, 0)
    return a


def text_mask(Z, w, h):
    """1 on the texels of what scene.py calls fine; None when there is none."""
    if not Z["fine"].any():
        return None
    m = np.zeros((h, w), np.float32)
    px = Z["uv"][Z["fine"] > 0].astype(np.float64) * (w, h)
    px[..., 1] = h - px[..., 1]
    for t in px:  # the halves of rectangles: their boxes will do
        x0, y0 = np.floor(t.min(0)).astype(int) - 1
        x1, y1 = np.ceil(t.max(0)).astype(int) + 1
        m[max(y0, 0):y1, max(x0, 0):x1] = 1
    return m


def fade_ground(Z, w, h, reach=0.7):
    """1 on every texel but the floor's: there 0 at the patch's open edges
    (south, and north beside the bar's end: the room's own floor goes on there,
    without the LEDs' light) to 1 at `reach` metres in. So the LEDs' light
    ends in no line."""
    f = np.ones((h, w), np.float32)
    g = np.nonzero(Z["mode"] == GROUND)[0]
    if len(g) == 0:
        return f
    co = Z["co"][Z["tri"]].astype(np.float64)
    y0, y1 = co[g][..., 1].min(), co[g][..., 1].max()
    px = Z["uv"].astype(np.float64) * (w, h)
    px[..., 1] = h - px[..., 1]
    for t in g:  # the halves of rectangles that lie straight in the atlas: their boxes, with the margin
        A = np.linalg.solve(np.c_[px[t], np.ones(3)], co[t][:, :2])  # texel to metres
        a0, b0 = np.maximum(np.floor(px[t].min(0)).astype(int) - 2, 0)
        a1, b1 = np.minimum(np.ceil(px[t].max(0)).astype(int) + 2, (w, h))
        ys, xs = np.mgrid[b0:b1, a0:a1] + 0.5
        x = xs * A[0, 0] + ys * A[1, 0] + A[2, 0]
        y = xs * A[0, 1] + ys * A[1, 1] + A[2, 1]
        k = np.clip(np.where(x > P.BAR[1], np.minimum(y - y0, y1 - y), y - y0) / reach, 0, 1)
        f[b0:b1, a0:a1] = k * k * (3 - 2 * k)
    return f


chunks = []


def chunk(co, uv, tex, mode, two, group, density):
    """co (m, 3, 3) in Blender's axes and uv (m, 3, 2) in texels, per corner."""
    co = np.round(co.astype(np.float64) * 4096) / 4096  # a quarter of a millimetre: corners that meet are the same number, no light comes between
    flat = np.concatenate([co[:, :, [0, 2, 1]], uv], -1).reshape(-1, 5).astype(np.float32)
    u, ix = np.unique(flat, axis=0, return_inverse=True)
    ix = ix.reshape(-1).astype(np.uint16)
    assert len(u) <= 1500, len(u)
    c = (u[:, :3].min(0) + u[:, :3].max(0)) / 2
    r = np.sqrt(((u[:, :3] - c) ** 2).sum(1)).max()
    chunks.append((put(u.tobytes()), put(ix.tobytes()), len(u), len(ix) // 3, tex, mode, two | group << 8, density, *c, r))


def atlas_chunks(Z, tex, w, h, cells):
    """Split by who sees it, how it is drawn and where it is, so that what is
    out of sight costs nothing."""
    co = Z["co"][Z["tri"]]
    uv = Z["uv"].astype(np.float32).copy()
    uv[..., 1] = 1 - uv[..., 1]
    uv *= (w, h)
    mid = co.mean(1)
    # the halves of a rectangle follow each other: keep them together, so that src/stage.c draws them as one
    flat = np.cross(co[:, 1] - co[:, 0], co[:, 2] - co[:, 0])
    flat /= np.maximum(np.linalg.norm(flat, axis=1, keepdims=True), 1e-12)
    i = 0
    while i + 1 < len(co):
        same = sum(1 for a in co[i] for b in co[i + 1] if np.abs(a - b).max() < 1e-5)
        if same == 2 and (flat[i] * flat[i + 1]).sum() > 0.999 and all(Z[k][i] == Z[k][i + 1] for k in ("group", "mode", "two", "fine")):
            mid[i] = mid[i + 1] = (mid[i] + mid[i + 1]) / 2
            i += 2
        else:
            i += 1
    cx = np.searchsorted(np.array(cells[0]), mid[:, 0])
    cy = np.searchsorted(np.array(cells[1]), mid[:, 1])
    key = (((Z["group"] * 4 + Z["mode"]) * 2 + Z["two"]) * 2 + Z["fine"]) * 64 + cx * 8 + cy
    # a class with few triangles in a cell: those cells together
    for c in np.unique(key // 64):
        of = key // 64 == c
        few = of & (np.array([(key == k).sum() for k in key]) < FEW)
        if few.any():
            key[few] = key[few].min()
    e1, e2 = co[:, 1] - co[:, 0], co[:, 2] - co[:, 0]
    t1, t2 = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    area = np.linalg.norm(np.cross(e1, e2), axis=1)
    texel = np.abs(t1[:, 0] * t2[:, 1] - t1[:, 1] * t2[:, 0])
    n = 0
    for k in np.unique(key):
        s = np.nonzero(key == k)[0]
        dens = float(np.sqrt(texel[s].sum() / max(area[s].sum(), 1e-9)))
        parts = max(1, int(np.ceil(len(s) * 3 / MOST_VERTS)))
        for q in np.array_split(s, parts):
            chunk(co[q], uv[q], tex, int(Z["mode"][q[0]]), int(Z["two"][q[0]]), int(Z["group"][q[0]]), dens)
            n += 1
    return n


# ---------------------------------------------------------------- the sky

def paint_sky(moon, w, h):
    """A winter night round the street, as the panel gets it: longitude 0 is
    north (+y), 90 degrees is east; row 0 is straight up."""
    from PIL import Image, ImageDraw, ImageFilter

    lon = (np.arange(w) + 0.5) / w * 2 * np.pi - np.pi
    lat = np.radians(np.interp((np.arange(h) + 0.5) / h, LAT[1], LAT[0]))
    wide = np.abs(np.gradient(np.degrees(lat)))[:, None] * (w / 360.0)  # how many square degrees a texel is, against one at the horizon
    lon, lat = np.meshgrid(lon, lat)
    d = np.stack([np.cos(lat) * np.sin(lon), np.cos(lat) * np.cos(lon), np.sin(lat)], -1).astype(np.float32)
    ang = np.degrees(np.arccos(np.clip((d * moon).sum(-1), -1, 1)))
    up = np.clip(np.sin(lat), 0, 1)[..., None]
    g = np.random.default_rng(4)

    def noise2(sx, sy, seed, octaves=5):
        """Smooth noise that wraps round in longitude."""
        out = np.zeros((h, w), np.float32)
        gg = np.random.default_rng(seed)
        for o in range(octaves):
            nx, ny = sx * 2 ** o, sy * 2 ** o
            t = gg.random((ny + 2, nx), np.float32)
            x, y = np.arange(w) / w * nx, np.arange(h) / h * ny
            xi, yi = x.astype(int), y.astype(int)
            fx, fy = x - xi, y - yi
            fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
            a = t[np.ix_(yi, xi % nx)] * (1 - fx) + t[np.ix_(yi, (xi + 1) % nx)] * fx
            b = t[np.ix_(yi + 1, xi % nx)] * (1 - fx) + t[np.ix_(yi + 1, (xi + 1) % nx)] * fx
            out += (a * (1 - fy[:, None]) + b * fy[:, None]) * 0.5 ** (o + 1)
        return out

    # the air: the town's glow low down, deep blue above
    sky = np.array([0.050, 0.065, 0.150], np.float32) + np.array([0.20, 0.17, 0.22], np.float32) * (1 - up) ** 5
    sky = sky + np.array([0.05, 0.08, 0.16], np.float32) * (1 - up) ** 1.5
    # stars: none straight up, where the picture is stretched
    star = np.zeros((h, w), np.float32)
    p = g.random((h, w))
    den = 0.0040 * np.cos(lat) * wide
    star[p < den] = g.random((p < den).sum()) ** 3 * 0.85 + 0.15
    for _ in range(70):  # a few bright ones
        y, x = g.integers(int(h * 0.12), int(h * 0.75)), g.integers(0, w - 1)
        star[y, x] = 1.0
        star[y, x + 1] = star[y + 1, x] = 0.45
    tint = np.array([0.9, 0.95, 1.0], np.float32) + (g.random((h, w, 3), np.float32) - 0.5) * 0.25
    sky += star[..., None] * tint * np.clip((np.degrees(lat) - 2) / 14, 0, 1)[..., None] * np.clip((62 - np.degrees(lat)) / 18, 0, 1)[..., None]
    # thin clouds, lit round the moon; the moon, small, and its glow
    thin = np.clip(noise2(10, 6, 9) * 2.2 - 0.95, 0, 1)
    sky += (thin * (0.25 + 0.75 * np.exp(-(ang / 30) ** 2)))[..., None] * np.array([0.10, 0.12, 0.17], np.float32)
    sky += (np.exp(-ang / 3.0) * 0.50 + np.exp(-ang / 12) * 0.14)[..., None] * np.array([0.75, 0.85, 1.0], np.float32)
    disc = np.clip((1.3 - ang) / 0.15, 0, 1)
    # the last quarter, as on this night: its left half is lit
    east = np.degrees(np.arctan2(d[..., 0], d[..., 1]) - np.arctan2(moon[0], moon[1])) * np.cos(lat)
    disc = disc * np.clip(0.08 + (0.1 - east) / 0.2, 0.08, 1)
    sky = sky * (1 - disc[..., None]) + disc[..., None] * np.array([1.0, 0.98, 0.90], np.float32)

    # what stands round the street, drawn flat: x is the longitude, y the height
    S = 2
    im = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0))
    dr = ImageDraw.Draw(im)
    X = lambda deg: (deg + 180.0) / 360.0 * w * S
    Y = lambda deg: float(sky_row(deg, h)) * S
    r = np.random.default_rng(7)

    def tree(at, top, seed):
        rr = np.random.default_rng(seed)

        def grow(x, y, a, length, width, lv):
            for _ in range(3):
                a += rr.uniform(-0.2, 0.2)
                x1, y1 = x + np.sin(a) * length / 3, y - np.cos(a) * length / 3
                dr.line((x, y, x1, y1), fill=(9, 10, 15, 255), width=max(1, int(width)))
                x, y = x1, y1
            if lv:
                for _ in range(rr.integers(2, 4)):
                    grow(x, y, a + rr.uniform(-0.65, 0.65), length * rr.uniform(0.6, 0.8), width * 0.6, lv - 1)

        grow(X(at), Y(-1), 0.0, (Y(-1) - Y(top)) * 0.42, 5 * S, 5)

    def house(a0, a1, eaves, ridge, lit, side=False):
        """A front with a pitched roof; frost on the roof makes it lighter."""
        wall, roof = (11, 12, 17, 255), (24, 29, 42, 255)
        dr.rectangle((X(a0), Y(eaves), X(a1), Y(-4)), fill=wall)
        if side:  # the gable to us
            dr.polygon([(X(a0), Y(eaves)), (X((a0 + a1) / 2), Y(ridge)), (X(a1), Y(eaves))], fill=wall)
            dr.line([(X(a0), Y(eaves)), (X((a0 + a1) / 2), Y(ridge)), (X(a1), Y(eaves))], fill=roof, width=2 * S)
        else:
            dr.polygon([(X(a0) - 2, Y(eaves)), (X(a0 + 0.6), Y(ridge)), (X(a1 - 0.6), Y(ridge)), (X(a1) + 2, Y(eaves))], fill=roof)
        cx = a0 + (a1 - a0) * r.uniform(0.2, 0.8)
        dr.rectangle((X(cx), Y(ridge + 1.6), X(cx + 0.7), Y(ridge - 0.5)), fill=wall)  # the chimney
        n = max(1, int((a1 - a0) / 2.6))
        for i in range(n):
            for row, z in enumerate((eaves * 0.30, eaves * 0.72)):
                if r.random() < lit:
                    c = [(255, 190, 110, 255), (255, 215, 150, 255), (150, 190, 255, 255), (255, 160, 90, 255)][r.integers(0, 4)]
                    x = a0 + (a1 - a0) * (i + 0.3) / n
                    dr.rectangle((X(x), Y(z + 1.3), X(x + 0.9 + 0.5 * r.random()), Y(z)), fill=c)

    # north, behind the roof: tall trees, a gable; then round by the east to the south: the row over the road
    for at, top, seed in ((-64, 23, 1), (-40, 33, 2), (-27, 22, 3), (-9, 30, 4), (14, 26, 5), (33, 34, 6), (52, 21, 7), (71, 27, 8),
                          (-88, 24, 9), (-112, 18, 10), (97, 19, 11), (118, 22, 12), (-150, 30, 13), (160, 31, 14), (-175, 20, 15)):
        tree(at, top, seed)
    house(-22, -4, 15, 23, 0.25, side=True)
    house(20, 46, 11, 17, 0.3)
    house(56, 84, 8, 13, 0.4)
    house(84, 100, 5, 8, 0.4)
    house(-100, -78, 6, 10, 0.4)
    house(-78, -52, 9, 14, 0.3)
    for a0 in range(110, 250, 23):  # the row over the road, to the south
        a = a0 if a0 < 180 else a0 - 360
        far = 0.55 + 0.45 * (abs(a) - 90) / 90  # lower to the sides: further away
        if a + 22 > 180:
            house(a, 180, 13 * far, 21 * far, 0.45)
            house(-180, a + 22 - 360, 13 * far, 21 * far, 0.45)
        else:
            house(a, a + 22, 13 * far, 21 * far, 0.45)
    for a in (-128, -105, 104, 128):  # street lamps far down the street
        dr.line((X(a), Y(-2), X(a), Y(7)), fill=(14, 15, 20, 255), width=S)
        dr.ellipse((X(a) - 3 * S, Y(7) - 2 * S, X(a) + 3 * S, Y(7) + 2 * S), fill=(255, 205, 140, 255))
    # the ground under the horizon: hedges, dark
    dr.rectangle((0, Y(-1.5), w * S, h * S), fill=(8, 10, 12, 255))
    im = im.resize((w, h), Image.LANCZOS)
    a = np.asarray(im, np.float32) / 255
    img = sky * (1 - a[..., 3:]) + a[..., :3] * a[..., 3:]
    glow = np.asarray(im.filter(ImageFilter.GaussianBlur(5)), np.float32) / 255  # light round the windows and lamps
    img += np.clip(glow[..., :3] * glow[..., 3:] - 0.10, 0, 1) * 0.5
    # mist low down
    mist = np.exp(-np.abs(np.degrees(lat) - 0.5) / 4.0) * (0.5 + 0.6 * noise2(14, 18, 21))
    img = img * (1 - 0.30 * mist[..., None]) + np.array([0.09, 0.11, 0.17], np.float32) * 0.30 * mist[..., None]
    return np.clip(img, 0, 1)


def sky_chunks(tex, w, h):
    """The sky: a wall round the camera, a roof on it and a floor under it, in eight parts."""
    n, radius = 32, 30.0
    lats = np.radians([-15, -3, 6, 16, 28, 40, 58, 76])
    lon = np.linspace(-np.pi, np.pi, n + 1)
    for a in range(0, n, n // 8):
        c, u = [], []
        for i in range(a, a + n // 8):
            for j in range(len(lats)):
                top = j == len(lats) - 1
                q, t = [], []
                for ii, jj in ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1)):
                    if top and jj > j:  # the roof: a point straight up
                        q.append((0.0, 0.0, radius * np.tan(lats[j])))
                        t.append(((lon[i] + lon[i + 1] + 2 * np.pi) / (4 * np.pi) * w, 0.5))
                        continue
                    q.append((radius * np.sin(lon[ii]), radius * np.cos(lon[ii]), radius * np.tan(lats[jj])))
                    t.append(((lon[ii] + np.pi) / (2 * np.pi) * w, float(np.clip(sky_row(np.degrees(lats[jj]), h), 0.5, h - 0.5))))
                c += [(q[0], q[1], q[2])] if top else [(q[0], q[1], q[2]), (q[0], q[2], q[3])]
                u += [(t[0], t[1], t[2])] if top else [(t[0], t[1], t[2]), (t[0], t[2], t[3])]
            # the floor under it, in the colour of the picture's last row: for who looks down from high up
            low = radius * np.tan(lats[0])
            mid = (lon[i] + lon[i + 1] + 2 * np.pi) / (4 * np.pi) * w
            c.append(((radius * np.sin(lon[i + 1]), radius * np.cos(lon[i + 1]), low), (radius * np.sin(lon[i]), radius * np.cos(lon[i]), low), (0.0, 0.0, low)))
            u.append((((lon[i + 1] + np.pi) / (2 * np.pi) * w, h - 0.5), ((lon[i] + np.pi) / (2 * np.pi) * w, h - 0.5), (mid, h - 0.5)))
        chunk(np.array(c, np.float32), np.array(u, np.float32), tex, SKY, 1, Z_STREET, 1.0)


# ---------------------------------------------------------------- the screens that move

def screen_places():
    """For each: its lower left corner as who looks at it sees it, the way to
    the right and the way up, as scene.py has them (the parts "screens" and
    "arcade"). The order is what they show: seats 0 to 5, the arcade machine."""
    out = []
    mid, z = (P.DESKS[0] + P.DESKS[1]) / 2, P.DESK_Z + 0.11
    for x, y, _ in P.SEATS:
        s = -1 if x < mid else 1
        out.append(((mid + s * 0.25, y - s * 0.27, z), (0, s * 0.54, 0), (0, 0, 0.33)))
    x0 = P.ROOM[0] + 0.02
    k = (P.ARCADE[0] - x0) * 2 / 0.70
    out.append(((x0 + 0.42 * k, P.ARCADE[1] - 0.33, 1.08), (0, 0.66, 0), (-0.12 * k, 0, 0.44)))
    return np.array(out, np.float64)


def take_screens(Z, tex):
    """Takes the screens' triangles out of the room `Z` and makes chunks of
    them with the texture of the screens; returns the list for the file."""
    co = Z["co"][Z["tri"]].astype(np.float64)
    gone, out, parts = np.zeros(len(co), bool), [], {}
    for i, (o, u, v) in enumerate(screen_places()):
        a, b = (co - o) @ u / (u @ u), (co - o) @ v / (v @ v)
        n = np.cross(u, v)
        n /= np.linalg.norm(n)
        on = (np.abs((co - o) @ n) < 2e-3) & (a > -0.01) & (a < 1.01) & (b > -0.01) & (b < 1.01)
        t = np.nonzero(on.all(1))[0]
        area = np.linalg.norm(np.cross(co[t, 1] - co[t, 0], co[t, 2] - co[t, 0]), axis=1).sum() / 2
        assert abs(area / np.linalg.norm(np.cross(u, v)) - 1) < 0.01, f"screen {i} is not where screen_places() has it"
        assert not Z["cut"][t].any() and not Z["fine"][t].any() and (Z["mode"][t] == OPAQUE).all()
        x, y = i % 2 * SCREEN[0], i // 2 * SCREEN[1]
        uv = np.stack([x + a[t].clip(0, 1) * SCREEN[0], y + (1 - b[t].clip(0, 1)) * SCREEN[1]], -1)
        gone[t] = True
        parts.setdefault((tuple(np.sign(n.round(2))), int(Z["group"][t[0]])), []).append((Z["co"][Z["tri"]][t], uv, SCREEN[0] * SCREEN[1] / area))
        c = o + (u + v) / 2
        out.append((i, x, y, *SCREEN, c[0], c[2], c[1], n[0], n[2], n[1]))
    for (_, group), q in parts.items():  # those that face one way are seen together
        chunk(np.concatenate([p[0] for p in q]), np.concatenate([p[1] for p in q]).astype(np.float32), tex, OPAQUE, 0, group, float(np.sqrt(np.mean([p[2] for p in q]))))
    for k in ("tri", "uv", "tex", "mode", "two", "fine", "group", "cut"):
        Z[k] = Z[k][~gone]
    return out


# ---------------------------------------------------------------- the file

def main(src, dst):
    os.makedirs(dst, exist_ok=True)
    G = np.load(src + "/geo.npz")
    Z = {k: np.load(f"{src}/{k}.npz") for k in ("street", "room", "bar")}
    lit, mask, size = {}, {}, {}
    for k, z in Z.items():
        h, w = z["base"].shape[:2]
        size[k] = (w, h)
        cover = z["base"][..., 3].astype(np.float32)
        mask[k] = holes(z, G, w, h)
        valid = cover if mask[k] is None else cover * (mask[k] > 0.5)
        lit[k] = {g: fill_holes(z[g][..., :3].astype(np.float32), valid) for g in ("base", "party", "led0", "led1", "led2") if g in z.files}
    for k in ("street", "room"):
        e = EXPOSE[k]
        n, f = show(lit[k]["base"], e[0]), show(lit[k]["party"], e[1])
        texture(n, under_white(n, f) if k == "street" else f, mask[k], LEVELS, text_mask(Z[k], *size[k]))
    e = EXPOSE["bar"]
    fade = fade_ground(Z["bar"], *size["bar"])[..., None]
    dice = rng.bit_generator.state
    for turn in range(3):  # the LEDs' colours turned 120 degrees a step: bake.py lit the bar once for each
        rng.bit_generator.state = dice  # the same noise in all three: the rest does not flicker when the hue turns
        led = lit["bar"]["led%d" % turn] * fade
        texture(show(lit["bar"]["base"] + led * LED_BASE, e[0]), show(lit["bar"]["party"] + led * LED, e[1], LED_SAT), mask["bar"], LEVELS)
    tk = texture(paint_sky(G["moon"], *SKY_SIZE), levels=1)
    sw, sh = SCREEN[0] * 2, SCREEN[1] * ((len(screen_places()) + 1) // 2)
    textures.append((sw, sh, SCREEN_LEVELS, 32, [put(bytes((sw >> l) * (sh >> l) * 4)) for l in range(SCREEN_LEVELS)]))
    Z["room"] = {k: Z["room"][k] for k in ("co", "tri", "uv", "tex", "mode", "two", "fine", "group", "cut")}
    screens = take_screens(Z["room"], tk + 1)

    # where the chunks are cut: x, y in Blender's axes
    cells = {"street": ([P.BUILDING[0], P.WINDOWS[0][0] - 0.3, P.RAIN_PIPES[0] + 0.2, P.WINDOWS[5][0] - 0.2, P.BUILDING[1]], [P.PAVEMENT_Y]),
             "room": ([(P.DESKS[0] + P.DESKS[1]) / 2, P.ROOM[0] - 0.05, P.BLOCK[1]], [P.ROOM[2] + 0.1, P.SEATS[1][1] + 0.1]),
             "bar": ([(P.BAR[0] + P.BAR[1]) / 2], [])}
    count = {}
    for i, k in enumerate(("street", "room", "bar")):
        count[k] = atlas_chunks(Z[k], i, *size[k], cells[k])
        z = Z[k]
        co = z["co"][z["tri"]]
        area = np.linalg.norm(np.cross(co[:, 1] - co[:, 0], co[:, 2] - co[:, 0]), axis=1).sum() / 2
        print(f"{k}: {len(z['tri'])} triangles, {area:.0f} m2, {count[k]} chunks, {size[k][0]} x {size[k][1]}")
    sky_chunks(tk, *SKY_SIZE)

    head = struct.pack("<4s5I", b"PCS3", len(textures), len(chunks), 0, len(G["bulbs"]), len(G["lanterns"]))
    body = bytearray()
    n_head = len(head) + len(textures) * 40 + len(chunks) * 48 + len(G["bulbs"]) * 16 + len(G["lanterns"]) * 12 + 3 * 24 + 4 + len(screens) * 44
    base = (n_head + 63) // 64 * 64
    for w_, h_, l, bits, off in textures:
        body += struct.pack("<4I6I", w_, h_, l, bits, *[o + base for o in off], *([0] * (6 - len(off))))
    for q in chunks:
        body += struct.pack("<7I5f", q[0] + base, q[1] + base, *q[2:7], *q[7:])
    for x, y, z, kind in G["bulbs"]:
        body += struct.pack("<4f", x, z, y, kind)
    for x, y, z in G["lanterns"]:
        body += struct.pack("<3f", x, z, y)
    body += struct.pack("<6f", 2, 0.0, P.HALL[2], P.DOOR_X[0], P.DOOR_X[1], P.DOOR_Z)
    body += struct.pack("<6f", 2, P.HALL[3], P.ROOM[2], *P.HALL_OPENING)
    body += struct.pack("<6f", 0, P.ROOM[0], P.DESK_ROOM[1], *P.DESK_DOOR)
    body += struct.pack("<I", len(screens))
    for q in screens:
        body += struct.pack("<5I6f", *q)
    out = head + bytes(body)
    assert len(out) == n_head
    out += bytes(base - n_head) + bytes(blob)
    open(dst + "/set.bin", "wb").write(out)
    tris = sum(q[3] for q in chunks)
    print(f"set.bin: {len(out) / 1e6:.2f} MB, {len(textures)} textures, {len(chunks)} chunks (at most {max(q[2] for q in chunks)} vertices in one), "
          f"{tris} triangles, {len(G['bulbs'])} bulbs, {len(G['lanterns'])} lanterns")
    for g, name in enumerate(("the street", "the hall", "the bar's room", "the desk room")):
        print(f"  {name}: {sum(q[3] for q in chunks if q[6] >> 8 + g & 1 and q[5] != SKY)} triangles")
    print(f"  the sky: {sum(q[3] for q in chunks if q[5] == SKY)} triangles")
    assert len(chunks) <= 96 and len(textures) <= 7 and len(out) <= 21e6


if __name__ == "__main__":
    main(*sys.argv[1:3])
