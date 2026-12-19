# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""Pictures of the set from Cycles, to judge it before it is baked.

    blender -b --factory-startup --python tools/space/preview.py -- out_dir [views] [samples] [party]

views: names with commas between them, or all. The door is open: no plug, no
leaf. Each picture gets the exposure that pack.py gives the baked light, so
it shows about what the demo will. With the word party the second group of
lights (the flash, the coloured lamps, the LEDs) is added.
"""

import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy
import numpy as np
from mathutils import Vector
from PIL import Image

import pack
import places as P
import scene

args = sys.argv[sys.argv.index("--") + 1:]
out = args[0]
which = args[1] if len(args) > 1 else "all"
samples = int(args[2]) if len(args) > 2 else 48
party = len(args) > 3 and args[3] == "party"
t0 = time.time()

DOOR = (P.DOOR_X[0] + P.DOOR_X[1]) / 2
BX, BY = P.BOARD[0], P.BOARD[1]
SX, SY = P.STOOLS[0][0], P.LED_STRIP[0][1]
KX, KY = (P.DESKS[0] + P.DESKS[1]) / 2, (P.DESKS[2] + P.DESKS[3]) / 2
MX, MY = (P.BUILDING[0] + P.BUILDING[1]) / 2, (P.BUILDING[2] + P.BUILDING[3]) / 2
VIEWS = {  # from, at: Blender's axes. desktop/setview.c has more, of the baked set
    "street-wide": ((DOOR, -9.5, 1.6), (DOOR, 0.0, 1.7)),
    "street-photo": ((P.BUILDING[1] + 1.2, -5.6, 1.9), (P.BUILDING[1] - 6.0, 0.0, 1.45)),
    "door": ((DOOR - 0.4, -3.0, 1.6), (DOOR, 0.0, 1.35)),
    "board": ((BX, BY - 3.0, 1.2), (BX, BY, 0.9)),
    "through-door": ((DOOR + 0.15, -1.2, 1.55), (DOOR - 0.1, P.HALL[3], 1.2)),
    "hall": ((DOOR, P.HALL[2] + 0.1, 1.6), (DOOR - 0.1, SY, 1.25)),
    "bar": ((SX - 0.2, SY - 2.3, 2.0), (SX + 1.5, SY, 0.6)),
    "desks": ((P.DESKS[1] + 1.55, P.DESKS[2] + 0.1, 1.65), (KX + 0.15, KY + 0.2, 0.75)),
    "sofa": ((P.SOFA_SEAT[0] - 1.25, P.SOFA_SEAT[1] + 2.0, 1.5), (P.SOFA_SEAT[0] + 1.05, P.SOFA_SEAT[1] + 0.15, 0.85)),
    "blob-wall": ((P.DESKS[1] + 1.0, P.PLANT[1] + 1.2, 1.85), (P.BLOB_WALL_X, KY - 1.3, 1.35)),
    "plan": ((MX, MY - 1.4, 23.0), (MX, MY - 1.2, 0.0)),
}

os.makedirs(out, exist_ok=True)
scene.build()
scene.plug(False)
scene.cycles(samples, 800, 480)
S = bpy.context.scene
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
S.collection.objects.link(cam)
S.camera = cam
cam.data.angle = 1.5708
cam.data.clip_start = 0.05
S.render.image_settings.file_format = "OPEN_EXR"
S.render.image_settings.color_depth = "16"


def render(tmp):
    S.render.filepath = tmp
    bpy.ops.render.render(write_still=True)
    img = bpy.data.images.load(tmp)
    img.colorspace_settings.name = "Linear Rec.709"
    w, h = img.size
    a = np.empty(w * h * 4, np.float32)
    img.pixels.foreach_get(a)
    bpy.data.images.remove(img)
    os.remove(tmp)
    return a.reshape(h, w, 4)[::-1, :, :3]


for n, (p, a) in VIEWS.items():
    if which != "all" and n not in which.split(","):
        continue
    cam.location = p
    cam.rotation_euler = (Vector(a) - Vector(p)).to_track_quat("-Z", "Y").to_euler()
    if n == "plan":
        for name in ("roof", "hall_ceiling", "bar_ceiling", "desk_ceiling", "fascia"):  # look in from above
            bpy.data.objects[name].hide_render = True
    inside = p[1] > 0 and n != "plan"
    e = pack.EXPOSE["room" if inside else "street"]
    scene.light_group("base")
    c = pack.show(render(os.path.join(out, "tmp.exr")), e[0])
    if party:  # the LEDs apart: pack.py makes them stronger than the party's other light
        scene.light_group("party")
        b = render(os.path.join(out, "tmp.exr"))
        scene.light_group("led")
        b = b + render(os.path.join(out, "tmp.exr")) * pack.LED
        c = np.clip(c * 0.85 + pack.show(b, e[1]) * 1.0, 0, 1)
    Image.fromarray((c * 255 + 0.5).astype(np.uint8)).save(os.path.join(out, "%s%s.png" % (n, "-party" if party else "")))
    print("PREVIEW", n, round(time.time() - t0, 1), "s", flush=True)
