# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""Lights the set with Cycles, one atlas after the other, into .npz files for
pack.py:

    blender -b --factory-startup --python tools/space/bake.py -- out_dir [what] [scale] [samples] [gpu]

what:    all, or some of street,room,bar,geo with commas between them
scale:   1 for the real thing; 0.25 for a quick one with small pictures
samples: 0 for the usual number
gpu:     the word gpu: Cycles on the GPU. Then run it under the lock, see
         NOTES.md. Without it Cycles uses the CPU only.

An atlas holds the surfaces of all parts that scene.py gave its name. A part
comes in flat pieces (scene.Part); they get as many texels a metre as the
part asks for and are laid close together, and the whole is made as large as the
picture allows. The bricks and the text have a number of texels of their
own, on a grid (Part's `texels`). Every picture is linear RGBA, row 0 at the
top, once for each group of lights; the bar has the LEDs' light three times,
with the colours turned.
"""

import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy
import numpy as np

import scene

args = sys.argv[sys.argv.index("--") + 1:]
out = args[0]
what = args[1] if len(args) > 1 else "all"
scale = float(args[2]) if len(args) > 2 else 1.0
samples = int(args[3]) if len(args) > 3 else 0
gpu = len(args) > 4 and args[4] == "gpu"
what = ("street", "room", "bar", "geo") if what == "all" else tuple(what.split(","))
t0 = time.time()

SIZE = {"street": (1024, 1024), "room": (2048, 960), "bar": (512, 320)}  # the bar's is packed three times
# led0, led1, led2: the strip under the bar with its colours turned 0, 120 and 240 degrees
LIGHT = {"street": ("base", "party"), "room": ("base", "party"), "bar": ("base", "party", "led0", "led1", "led2")}
SAMPLES = {"street": 128, "room": 192, "bar": 256}
MARGIN = 2  # texels round each piece
GROUND_MARGIN = 8  # round the ground's: one sees it far and flat, in the small levels of the texture, where a neighbour comes in


def pieces_of(o):
    """The part's pieces (scene.Part): for each its loops and their places in
    metres times the part's density, lying down, from 0, 0."""
    me = o.data
    n = len(me.loops)
    lm = np.empty(n * 2, np.float64)
    me.uv_layers["lm0"].data.foreach_get("uv", lm)
    lm = lm.reshape(-1, 2)
    piece = np.empty(len(me.polygons), np.int32)
    me.attributes["piece"].data.foreach_get("value", piece)
    total = np.empty(len(me.polygons), np.int32)
    me.polygons.foreach_get("loop_total", total)
    of_loop = np.repeat(piece, total)
    dens = o["dens"] * (scene.FINE if o["fine"] else 1.0)
    fixed = o["texels"] * scale  # texels a metre whatever the atlas' size, on a grid from the sheet's corner
    out = []
    for k in np.unique(piece):
        loops = np.nonzero(of_loop == k)[0]
        if fixed:
            q = lm[loops] * fixed
            q = q - np.floor(q.min(0) + 1e-3)
            top = np.ceil(q.max(0) - 1e-3)
        else:
            q = (lm[loops] - lm[loops].min(0)) * dens
            top = q.max(0)
        if top[1] > top[0]:  # lay it down
            q = np.stack([q[:, 1], top[0] - q[:, 0]], 1)
        out.append((loops, q, bool(fixed)))
    me.uv_layers.new(name="lm")
    return np.zeros((n, 2)), out


def rows(sizes, fixed, pad, s, w, h):
    """Lays pieces of sizes * s texels (the fixed ones: sizes), with `pad` texels
    round each, in the picture, the highest first, each as far down as it can
    lie on those before it; None when they do not fit."""
    px = np.maximum(2, np.ceil(sizes * np.where(fixed, 1.0, s)[:, None] - 1e-3)).astype(int) + 2 * pad[:, None]
    order = np.argsort(-px[:, 1], kind="stable")
    at = np.zeros((len(sizes), 2), int)
    line = [[0, 0, w]]  # the skyline: x, height, width
    if (px[:, 0] * px[:, 1]).sum() > w * h:
        return None
    for i in order:
        pw, ph = px[i]
        best = None
        for j, (x, _, _) in enumerate(line):
            if x + pw > w:
                break
            y, k, left, under = 0, j, pw, 0
            while left > 0:
                y = max(y, line[k][1])
                left -= line[k][2]
                k += 1
            k, left = j, pw
            while left > 0:  # what would be lost under it
                q = min(left, line[k][2])
                under += (y - line[k][1]) * q
                left -= q
                k += 1
            if y + ph <= h and (best is None or (y + ph, under) < best[:2]):
                best = (y + ph, under, j, x, y)
        if best is None:
            return None
        top, _, j, x, y = best
        at[i] = (x, y)
        new, end = [[x, top, pw]], x + pw
        while j < len(line) and line[j][0] + line[j][2] <= end:
            line.pop(j)
        if j < len(line) and line[j][0] < end:
            line[j] = [end, line[j][1], line[j][0] + line[j][2] - end]
        line[j:j] = new
        k = 1
        while k < len(line):  # neighbours of one height are one
            if line[k][1] == line[k - 1][1]:
                line[k - 1][2] += line[k][2]
                line.pop(k)
            else:
                k += 1
    return at


def atlas(name):
    """Joins the atlas' parts into one mesh with its place in the picture."""
    w, h = (int(v * scale) for v in SIZE[name])
    objs = [o for o in scene.coll("A_" + name).objects]
    todo = []
    for o in objs:
        me = o.data
        for key in ("mode", "two", "fine", "group"):
            a = me.attributes.new(key, "INT", "FACE")
            a.data.foreach_set("value", [int(o[key])] * len(me.polygons))
        cut = me.attributes.new("cut", "INT", "FACE")  # which picture's holes: 1 + its number
        names = sorted(scene.PICS)
        cut.data.foreach_set("value", [names.index(me.materials[p.material_index]["cut"]) + 1 if "cut" in me.materials[p.material_index] else 0
                                       for p in me.polygons])
        uv, pieces = pieces_of(o)
        todo.append((o, uv, pieces))
    sizes = np.array([q.max(0) for _, _, pieces in todo for _, q, _ in pieces])
    fixed = np.array([f for _, _, pieces in todo for _, _, f in pieces])
    pad = np.array([GROUND_MARGIN if o["mode"] == scene.GROUND and name == "street" else MARGIN for o, _, pieces in todo for _ in pieces])
    lo, hi = 0.5, 4000.0
    assert rows(sizes, fixed, pad, lo, w, h) is not None, "the atlas is too small for the parts with fixed texels"
    for _ in range(22):
        mid = (lo + hi) / 2
        if rows(sizes, fixed, pad, mid, w, h) is None:
            hi = mid
        else:
            lo = mid
    at = rows(sizes, fixed, pad, lo, w, h)
    px = np.maximum(2, np.ceil(sizes * np.where(fixed, 1.0, lo)[:, None] - 1e-3))
    print(f"ATLAS {name}: {len(sizes)} pieces of {len(objs)} parts, {lo:.1f} texels a metre at density 1, {px.prod(1).sum() / (w * h) * 100:.0f}% used, "
          f"{px[fixed].prod(1).sum() / (w * h) * 100:.0f}% by the parts with fixed texels", flush=True)
    i = 0
    for o, uv, pieces in todo:
        for loops, q, f in pieces:
            xy = at[i] + pad[i] + q * (1.0 if f else lo)
            uv[loops, 0] = xy[:, 0] / w
            uv[loops, 1] = 1 - xy[:, 1] / h
            i += 1
        o.data.uv_layers["lm"].data.foreach_set("uv", uv.ravel())
    bpy.ops.object.select_all(action="DESELECT")
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.join()
    o = bpy.context.view_layer.objects.active
    o.name = "atlas_" + name
    o.modifiers.new("t", "TRIANGULATE")
    bpy.ops.object.modifier_apply(modifier="t")
    o.data.uv_layers.active = o.data.uv_layers["lm"]
    o.data.uv_layers["tex"].active_render = True
    return o, w, h


def bake(o, name, w, h):
    S = bpy.context.scene
    img = bpy.data.images.new("lm_" + name, w, h, alpha=True, float_buffer=True)
    img.colorspace_settings.name = "Linear Rec.709"
    for slot in o.material_slots:
        nt = slot.material.node_tree
        n = nt.nodes.new("ShaderNodeTexImage")
        n.image = img
        nt.nodes.active = n
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    S.cycles.samples = samples or max(16, int(SAMPLES[name] * min(1.0, scale * 2)))
    S.render.bake.margin = GROUND_MARGIN
    S.render.bake.margin_type = "EXTEND"  # its own colour round each piece; the neighbour's (the default) may be the black of a covered face
    S.render.bake.use_clear = True
    res = {}
    for g in LIGHT[name]:
        if g.startswith("led"):
            scene.led_hue(int(g[3:]))
        scene.light_group(g[:3] if g.startswith("led") else g)
        bpy.ops.object.bake(type="COMBINED", uv_layer="lm")
        a = np.empty(w * h * 4, np.float32)
        img.pixels.foreach_get(a)
        res[g] = a.reshape(h, w, 4)[::-1].astype(np.float16)
        print("BAKE", name, g, round(time.time() - t0, 1), "s", flush=True)
    me = o.data
    n = len(me.polygons)
    co = np.empty(len(me.vertices) * 3, np.float32)
    me.vertices.foreach_get("co", co)
    li = np.empty(len(me.loops), np.int32)
    me.loops.foreach_get("vertex_index", li)
    assert len(li) == n * 3
    uv = np.empty(len(me.loops) * 2, np.float32)
    me.uv_layers["lm"].data.foreach_get("uv", uv)
    tex = np.empty(len(me.loops) * 2, np.float32)
    me.uv_layers["tex"].data.foreach_get("uv", tex)
    for key in ("mode", "two", "fine", "group", "cut"):
        a = np.empty(n, np.int32)
        me.attributes[key].data.foreach_get("value", a)
        res[key] = a
    print("MESH", name, n, "triangles,", len(me.vertices), "vertices", flush=True)
    np.savez(os.path.join(out, name + ".npz"), co=co.reshape(-1, 3), tri=li.reshape(-1, 3), uv=uv.reshape(-1, 3, 2), tex=tex.reshape(-1, 3, 2), **res)


os.makedirs(out, exist_ok=True)
scene.build()
scene.cycles(64, 64, 64, gpu)
made = {name: atlas(name) for name in ("street", "room", "bar")}
if "geo" in what:
    cut = {"cut_" + k: np.asarray(scene.PICS[k], np.uint8)[..., 3] for k in sorted(scene.PICS)}
    np.savez(os.path.join(out, "geo.npz"), bulbs=np.array([(*q, c) for q, c in scene.bulbs()], np.float32),
             lanterns=np.array(scene.lanterns(), np.float32), moon=np.array(scene.MOON_DIR, np.float32), **cut)
for name in ("street", "room", "bar"):
    if name in what:
        bake(*made[name][:1], name, *made[name][1:])
print("BAKE done", round(time.time() - t0, 1), "s")
