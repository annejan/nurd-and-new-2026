#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""The pictures drawn flat over the 3D: the space's logo and the title.

    python3 tools/look.py logo OUT.png     then tools/img2ov.py OUT.png data/story/logo.ov
    python3 tools/look.py title OUT.png    then tools/img2ov.py OUT.png data/story/title.ov
    python3 tools/look.py icons DIR        icon16.png, icon32.png, icon64.png

The logo is ref/nurdslogo3.png, 160 x 160, traced and made twice as large.
The title is the pixel font with each cell a LED of the bar's rainbow, and
the drips of the logo.
"""

import colorsys
import os
import sys

import numpy as np
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont
from scipy.ndimage import gaussian_filter, zoom

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NIGHT = (14, 16, 40)


def logo(out, scale=2, fine=8):
    """The sketch is the hole in the picture's white square. Its soft edge
    tells where the line runs between two pixels: enlarge it smoothly, cut at
    half, and make that small again."""
    a = np.asarray(Image.open(os.path.join(ROOT, "ref", "nurdslogo3.png")).convert("LA")).astype(float)[..., 1]
    ink = 1 - a / 255
    ys, xs = np.nonzero(ink > 0.25)
    pad = 4
    ink = np.pad(ink[ys.min():ys.max() + 1, xs.min():xs.max() + 1], pad)
    big = gaussian_filter(zoom(ink, scale * fine, order=3, grid_mode=True, mode="grid-constant"), 0.36 * scale * fine)
    # Thin lines lose their height in the blur: cut them lower
    line = (big > 0.47).astype(float)
    h, w = line.shape[0] // fine, line.shape[1] // fine
    line = line.reshape(h, fine, w, fine).mean((1, 3))
    # A soft dark edge, to read over a bright curtain
    halo = np.clip(gaussian_filter(line, 2.5) * 1.6, 0, 1) * 0.55
    alpha = line + halo * (1 - line)
    img = np.zeros((h, w, 4))
    for c in range(3):
        img[..., c] = (255 * line + NIGHT[c] * halo * (1 - line)) / np.maximum(alpha, 1e-6)
    img[..., 3] = alpha * 255
    Image.fromarray(np.round(img).astype(np.uint8), "RGBA").save(out)
    print(out, w, h)


def cells(text, cell=75):
    """Text as a grid of the pixel font's cells."""
    path = os.path.join(ROOT, "tools", "fonts", "Jersey10-Regular.ttf")
    k = 3
    font = ImageFont.truetype(path, TTFont(path)["head"].unitsPerEm * k // cell, layout_engine=ImageFont.Layout.BASIC)
    img = Image.new("L", (int(font.getlength(text)) + k, 2 * sum(font.getmetrics())), 0)
    ImageDraw.Draw(img).text((0, 0), text, font=font, fill=255)
    a = np.asarray(img)[k // 2::k, k // 2::k] > 127
    ys, xs = np.nonzero(a)
    return a[ys.min():ys.max() + 1, :xs.max() + 1]


# Where the title drips: column, cells below the letter
DRIPS = {0: 1, 1: 3, 7: 1, 10: 2, 17: 4, 18: 1, 22: 1, 27: 2, 37: 1, 43: 3, 45: 2, 51: 1, 54: 3, 57: 1, 66: 3, 72: 1,
         76: 1, 78: 2, 84: 2, 89: 1}


def title(out, text="NURD AND NEW", px=8):
    a = cells(text)
    H, W = a.shape
    grid = np.zeros((H + 4, W), bool)
    grid[:H] = a
    for x, n in DRIPS.items():
        if x < W and a[H - 1, x]:
            grid[H:H + n, x] = True
    ss = 4  # points a pixel, each way
    pad = 10
    h, w = grid.shape[0] * px + 2 * pad, W * px + 2 * pad
    c = px * ss
    yy, xx = np.mgrid[0:c, 0:c]
    d = np.maximum(abs(xx - (c - 1) / 2), abs(yy - (c - 1) / 2)) / (c / 2)
    body = d < 0.88  # the LED; the rest is the dark line between two
    r = np.hypot(xx - c * 0.40, yy - c * 0.36) / c
    core = np.clip(1 - r / 0.55, 0, 1) ** 1.5
    rgb = np.zeros((h * ss, w * ss, 3), np.float32)
    lit = np.zeros((h * ss, w * ss), np.float32)
    box = np.zeros((h * ss, w * ss), np.float32)
    for y, x in zip(*np.nonzero(grid)):
        hue = (0.0 + 0.88 * x / W) % 1
        col = np.array(colorsys.hsv_to_rgb(hue, 0.82, 1.0))
        luma = float(col @ (0.30, 0.59, 0.11))
        col += (1 - col) * max(0.0, 0.52 - luma) * 0.9  # blue is dark on a night sky: paler
        col *= 1 if y < H else 0.92 - 0.14 * (y - H)
        oy, ox = (pad + y * px) * ss, (pad + x * px) * ss
        s = (slice(oy, oy + c), slice(ox, ox + c))
        rgb[s] = np.where(body[..., None], col + (1 - col) * 0.62 * core[..., None], col * 0.35)
        lit[s], box[s] = body, 1
    small = lambda m: m.reshape(h, ss, w, ss, *m.shape[2:]).mean((1, 3))
    rgb, box = small(rgb), small(box)
    # Light around the LEDs, over a dark edge that holds it on a bright wall
    glow = np.stack([gaussian_filter(rgb[..., i], 5) for i in range(3)], -1)
    dark = np.clip(gaussian_filter(box, 3.2) * 2.6, 0, 1) * 0.80
    back = np.array(NIGHT) / 255 * 0.6 + glow * 0.55
    alpha = box + dark * (1 - box)
    img = (rgb + back * (dark * (1 - box))[..., None]) / np.maximum(alpha, 1e-6)[..., None]
    img = np.dstack([np.clip(img, 0, 1), alpha])
    Image.fromarray(np.round(img * 255).astype(np.uint8), "RGBA").save(out)
    print(out, w, h, w * h * 4 + 12, "bytes")


# The launcher's icons: a mate bottle, open, and a rainbow that jumps out.
# 16 pixels by hand; 32 and 64 drawn from shapes.
ICON16 = """
.NNNNNNNNNNNNNN.
NNNNYYNNNNGGNNNN
NNNNYYYNNGGGNNNN
NOONNYYNNGGNNBBN
NOOONNNNNNNNBBBN
NNOOONNNNNNBBBNN
RRNNNNWWWWNNNNVV
RRRRNNNAANNNVVVV
NNNNNNNAANNNNNNN
NNNNNNNALNNNNNNN
NNNNNNAALANNNNNN
NNNNNAAALAANNNNN
NNNNNMMMMMMNNNNN
NNNNNMKKKKMNNNNN
NNNNNMMMMMMNNNNN
.NNNNAAALAANNNN.
"""
COLOURS = {"N": (26, 28, 70), "R": (255, 59, 71), "O": (255, 150, 30), "Y": (255, 225, 60), "G": (60, 225, 110),
           "B": (80, 150, 255), "V": (210, 90, 255), "W": (245, 240, 225), "A": (168, 92, 28), "L": (226, 150, 62),
           "M": (255, 207, 63), "K": (26, 28, 70)}


def icons(folder):
    rows = ICON16.split()
    im = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            if c != ".":
                im.putpixel((x, y), COLOURS[c] + (255,))
    im.save(os.path.join(folder, "icon16.png"))
    for n in (32, 64):
        big = 1024
        k = big / 64
        im = Image.new("RGBA", (big, big), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        box = lambda x0, y0, x1, y1, r, c: d.rounded_rectangle([x0 * k, y0 * k, x1 * k - 1, y1 * k - 1], r * k, COLOURS[c] + (255,))
        poly = lambda pts, c: d.polygon([(x * k, y * k) for x, y in pts], COLOURS[c] + (255,))
        box(0, 0, 64, 64, 10, "N")
        for i, c in enumerate("ROYGBV"):  # the fan, from the mouth of the bottle
            m = np.radians(180 - 15 - i * 30)
            at = lambda r, b: (32 + r * np.cos(m + b), 29 - r * np.sin(m + b))
            poly([at(10, -0.13), at(27, -0.17), at(27, 0.17), at(10, 0.13)], c)
        poly([(20, 54), (20, 50), (28, 40), (36, 40), (44, 50), (44, 54)], "A")
        box(20, 49, 44, 70, 2, "A")
        box(28, 27, 36, 46, 0, "A")
        box(32, 30, 34, 42, 0, "L")
        box(26, 24, 38, 28, 1, "W")
        box(20, 50, 44, 60, 0, "M")
        box(24, 54, 40, 56, 0, "K")
        im.resize((n, n), Image.BOX).save(os.path.join(folder, f"icon{n}.png"))


if __name__ == "__main__":
    {"logo": logo, "title": title, "icons": icons}[sys.argv[1]](sys.argv[2])
