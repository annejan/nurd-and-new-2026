# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""Where everything is: Het Volkshuis, its street and the space inside.

The one source for the set (scene.py), the cast (crew.py) and the story
(src/story.c, through src/places.h):

    python3 tools/space/places.py > src/places.h

Axes here are Blender's: x east, y north, z up, in metres. The street wall's
outer face is y = 0, the street is south of it (y < 0), the floor and the
pavement are z = 0. The demo has y up and z north: (x, y, z) here is
(x, z, y) there, and places.h is written in the demo's axes.

A yaw is in radians as the demo wants it: 0 looks north, pi / 2 looks east.
"""

import math

N, E, S, W = 0.0, math.pi / 2, math.pi, -math.pi / 2

# Sources: the human's drawing on the plan of the space's own 3D model
# (ref/nurdspace-vr/plan-aj.png) and the street photo of 2018; NOTES.md has the
# measures. "Placed" below means: not in a source, put where it is of use.

# ---------------------------------------------------------------- the building
WALL = 0.30
BUILDING = (-7.84, 15.25, 0.0, 10.35)  # x0, x1, y0, y1: the outer faces
ROOF_Z = 3.10
FASCIA_Z = (2.65, 3.10)  # the white board under the flat roof
# The space's door: very dark green, near black. A pale pane in its upper half,
# dark boards below, white posts beside it, a small pane above it, no sign.
DOOR_X = (3.2, 4.1)
DOOR_Z = 2.05
DOOR_HINGE = (3.2, 0.15)  # x, y: the west edge (the handle is at the east); it swings in, to the north
TRANSOM = (3.2, 4.1, 2.12, 2.55)  # x0, x1, z0, z1: a plain pane
BELL = (4.20, -0.03, 1.15)  # the doorbell that does not work, on the east post
RING = (4.40, -0.50)  # where one stands to ring
DOOR_LAMP = (2.85, -0.10, 2.25)  # the small lamp on the white board west of the door
# Windows in the street wall: x0, x1, z0, z1; white frames, cream curtains, light behind them
WINDOW_Z = (0.85, 2.45)
WINDOWS = [
    (-0.4, 2.5), (-4.0, -1.0), (-7.3, -4.5),  # west of the door: the bar's side, then two at the desks
    (4.35, 4.75), (5.45, 8.65), (9.15, 12.3),  # east of it: the narrow one, the Pac-Man's, the closed curtains
]
# The street windows from west to east, as the photo of 2018 has them: panes
# from west to east and how wide. "dd": two small panes, one over the other,
# both in a dark frame; "dw", "wd": only the upper, the lower one; "": one large pane
PANES = [
    [("dd", 0.42), ("", 0)],
    [("dw", 0.55), ("", 0), ("wd", 0.55)],
    [("", 0), ("dd", 0.55)],
    [("dd", 0)],
    [("dd", 0.55), ("", 0), ("wd", 0.58)],
    [("dw", 0.62), ("", 0)],
]
POST = 0.07  # a white post between two panes
CROSS = WINDOW_Z[1] - 0.56  # the bar between the two small panes
DARK_FRAME = 0.05  # round a small pane
GLASS_Y = 0.06  # where the glass is: before the ghost, well before the curtains
GHOST = (0.35, 0.10, 1.25)  # the blue one, low in the window west of the door
INVADER = (6.65, 0.10, 1.25)  # the dark one in the Pac-Man's window
PACMAN = (7.60, 0.10, 1.35)  # the yellow one
RAIN_PIPES = [5.10, 13.62]
KNOCK = (1.75, -0.45)  # where one stands to knock on the first window
# The other door, at the east end: black, an orange curtain, "'t VOLKSHUIS" over it. It stays shut
DOOR22_X = (12.55, 13.45)
DOOR22_SIGN = (12.55, 13.45, 2.12, 2.55)
NUMBER = (14.0, -0.01, 1.60)  # "22"
# The board on the pavement: "NOW ASBESTOS FREE"
BOARD = (2.3, -1.90, 0.0)  # its foot; faces south, at the kerb's side of the walk
BOARD_SIZE = (0.9, 1.2)  # wide, high
# The street: pavement, kerb, road
PAVEMENT_Y = -2.2
ROAD_Y = -8.5
STREET_LAMP = (-2.0, -2.5, 5.2)
ARRIVE = [(-10.0, -1.1), (3.4, -1.1), (4.40, -0.50)]  # the walk to the door
STREET_PARTY = (2.2, -4.2)  # the middle of the crowd at midnight
STREET_SPOTS = [(0.0, -3.5), (0.9, -4.7), (1.9, -3.2), (2.9, -4.8), (3.7, -3.6), (4.6, -4.6), (-0.8, -4.6), (1.9, -5.6)]
FIREWORKS = (-10.0, 14.0, 12.0, 21.0, 13.0, 26.0)  # x0, x1, y0, y1, z0, z1: where they burst
FLASH = (2.0, -6.0, 12.0)  # the light of the fireworks on the street and the wall

# ---------------------------------------------------------------- the space
CEILING_Z = 2.60
# The hall behind the door, and the opening in its back wall
HALL = (2.72, 4.58, 0.3, 3.0)  # x0, x1, y0, y1: the inner faces
HALL_OPENING = (3.05, 4.12, 2.05)  # x0, x1, high: in the wall at y 3.0 to 3.1
INSIDE = (3.6, 1.3)  # the first step in
# The bar's room: the open middle. It goes round the hall's west side to the street wall
ROOM = (-0.55, 5.10, 3.1, 8.36)  # x0, x1, y0, y1; behind the bar it goes on to y 10.05
ROOM_WEST = (-0.55, 2.62, 0.3, 3.1)  # the part beside the hall, with a window on the street
BACK_WALL_Y = 10.05  # closed, no windows
BLOCK = (-0.49, 1.59, 8.36, 9.17)  # the closet behind the bar: the bottles stand before it
# The bar: the counter, the LEDs under its edge, four stools on the door's side
BAR = (-0.50, 4.15, 7.15, 7.65)  # x0, x1, y0, y1 of the counter's body
BAR_EDGE = (7.05, 7.70)  # y of the counter top's edges: the stools', the bartender's
BAR_Z = 1.10
LED_STRIP = ((-0.50, 7.10, 1.03), (4.15, 7.10, 1.03))  # from, to
STOOLS = [(1.15, 6.68), (2.10, 6.68), (2.90, 6.68), (3.50, 6.68)]
STOOL_Z = 0.76
STOOL_RING_Z = 0.285
BARTENDER = (2.4, 8.08, S)
TAP = (3.3, 7.40, 1.10)
CRATES = (4.65, 8.0)  # mate; placed
ARCADE = (-0.20, 5.35, E)  # the arcade machine, its back to the desk room's wall
# The open floor between the hall and the bar: where they dance
FLOOR = (2.3, 4.7)
FLOOR_SPOTS = [(0.8, 4.0), (1.6, 5.4), (2.5, 4.1), (3.2, 5.5), (3.9, 4.2), (0.9, 5.2), (2.4, 5.6), (4.4, 5.2)]
PARTY_LIGHT = (2.3, 4.8, 2.45)  # the light that follows the beat; placed

# The desk room, west: through a door in the wall at x -0.65 to -0.55
DESK_ROOM = (-7.54, -0.65, 0.3, 10.05)
DESK_DOOR = (4.06, 4.85, 2.05)  # y0, y1, high
# The desks: two rows back to back, north to south, six seats
DESKS = (-5.25, -3.65, 3.8, 8.2)  # x0, x1, y0, y1; the top is at 0.74
DESK_Z = 0.74
KEYS = 0.12  # from a desk's edge to the middle of a keyboard
SEATS = [  # x, y, yaw: on an office chair, at a screen
    (-5.65, 4.5, E), (-5.65, 6.0, E), (-5.65, 7.5, E),
    (-3.25, 4.5, W), (-3.25, 6.0, W), (-3.25, 7.5, W),
]
SEAT_Z = 0.47
DESK_LAMPS = [(-4.45, 4.5, 1.20), (-4.45, 6.0, 1.20), (-4.45, 7.5, 1.20)]
PLANT = (-4.45, 3.35)  # 1.8 m of it, in a pot; placed
# The long white wall with the red shapes, west, with the racks at its north
# end; the sofa under the curtains of the street wall (from the LEGO picture,
# where the two walls meet in a corner)
BLOB_WALL_X = -7.54
RACKS = (-7.49, -6.94, 8.0, 9.9)
CABINETS = (-1.25, -0.70, 5.5, 7.8)  # filing cabinets and the printer, at the east wall
SOFA = (-4.2, -2.0, 0.40, 1.30)
SOFA_SEAT = (-3.1, 0.85, 0.42, N)  # x, y, z, yaw of who lies there: the sofa's front is north
FLOOR_BED = (-6.3, 2.5, 0.12, E)
SCREEN = (-6.4, -4.9, 1.75, 2.35)  # x0, x1, z0, z1; purple, hangs from the ceiling at y 1.4; faces north
SCREEN_Y = 1.4
SHELVES = (-7.49, -5.6, 0.40, 0.85)  # the drawers with parts, to 2.2 high
# Small bulbs on a wire under the ceiling: one wire in each room
FAIRY = [(-0.3, 3.4, 2.35), (1.6, 4.6, 2.25), (4.8, 3.4, 2.35), (4.8, 6.4, 2.30), (2.4, 5.8, 2.25), (-0.3, 6.6, 2.35)]
FAIRY_DESKS = [(-7.2, 1.8, 2.35), (-4.4, 3.2, 2.25), (-0.9, 1.8, 2.35), (-0.9, 8.8, 2.35), (-4.4, 8.6, 2.25), (-7.2, 7.6, 2.35)]


def panes():
    """The glass between the frames, as scene.window() builds them: x0, x1, z0, z1."""
    out, w, d = [], POST, DARK_FRAME
    for (x0, x1), row in zip(WINDOWS, PANES):
        wide, a = (x1 - x0) - sum(q for _, q in row), x0
        for i, (kind, q) in enumerate(row):
            b = a + (q or wide)
            l, r = a + (w if i == 0 else w / 2), b - (w if i == len(row) - 1 else w / 2)
            if not kind:
                out.append((l, r, WINDOW_Z[0] + w, WINDOW_Z[1] - w))
            else:
                for k, z0, z1 in ((kind[0], CROSS + w, WINDOW_Z[1] - w), (kind[1], WINDOW_Z[0] + w, CROSS)):
                    e = d if k == "d" else 0
                    out.append((l + e, r - e, z0 + e, z1 - e))
            a = b
    return out


def header():
    def v3(p):  # to the demo's axes
        return "{%.3ff, %.3ff, %.3ff}" % (p[0], p[2], p[1])

    def v2(p):
        return "{%.3ff, %.3ff}" % (p[0], p[1])

    o = ["// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer", "// SPDX-License-Identifier: MIT", "//", "// Made by tools/space/places.py: do not edit. The demo's axes: x east, y up, z north.", "", "#pragma once", ""]
    one = dict(DOOR_LAMP=DOOR_LAMP, GHOST=GHOST, BELL=BELL, NUMBER=NUMBER, PACMAN=PACMAN, BOARD=BOARD, STREET_LAMP=STREET_LAMP, FLASH=FLASH, PARTY_LIGHT=PARTY_LIGHT, TAP=TAP)
    for k, p in one.items():
        o.append("#define P_%s %s" % (k, v3(p)[1:-1]))
    flat = dict(RING=RING, ARCADE=ARCADE[:2], DOOR_HINGE=DOOR_HINGE, KNOCK=KNOCK, STREET_PARTY=STREET_PARTY, INSIDE=INSIDE, PLANT=PLANT, FLOOR=FLOOR, CRATES=CRATES)
    for k, p in flat.items():
        o.append("#define P_%s %.3ff, %.3ff" % (k, p[0], p[1]))
    o.append("#define P_DOOR_X0 %.3ff\n#define P_DOOR_X1 %.3ff\n#define P_DOOR_H %.3ff" % (DOOR_X[0], DOOR_X[1], DOOR_Z))
    o.append("#define P_CEILING %.3ff\n#define P_DESK_H %.3ff\n#define P_SEAT_H %.3ff\n#define P_STOOL_H %.3ff\n#define P_BAR_H %.3ff" % (CEILING_Z, DESK_Z, SEAT_Z, STOOL_Z, BAR_Z))
    o.append("#define P_STOOL_RING_H %.3ff\n#define P_KEYS %.3ff" % (STOOL_RING_Z, KEYS))
    # A box on the ground: P_NAME_X0, _X1, _Z0, _Z1
    boxes = dict(BUILDING=BUILDING, HALL=HALL, ROOM=ROOM, ROOM_WEST=ROOM_WEST, DESK_ROOM=DESK_ROOM, DESK=DESKS, BAR=BAR, SOFA=SOFA)
    for k, b in boxes.items():
        o.append("\n".join("#define P_%s_%s %.3ff" % (k, n, v) for n, v in zip(("X0", "X1", "Z0", "Z1"), b)))
    o.append("#define P_BOARD_W %.3ff\n#define P_BOARD_H %.3ff" % BOARD_SIZE)
    o.append("#define P_BAR_EDGE0 %.3ff\n#define P_BAR_EDGE1 %.3ff" % BAR_EDGE)
    o.append("#define P_DESK_DOOR_Z0 %.3ff\n#define P_DESK_DOOR_Z1 %.3ff\n#define P_DESK_DOOR_H %.3ff" % DESK_DOOR)
    o.append("#define P_PAVEMENT_Z %.3ff\n#define P_ROAD_Z %.3ff" % (PAVEMENT_Y, ROAD_Y))
    o.append("#define P_FIREWORKS_X0 %.1ff\n#define P_FIREWORKS_X1 %.1ff\n#define P_FIREWORKS_Z0 %.1ff\n#define P_FIREWORKS_Z1 %.1ff\n#define P_FIREWORKS_Y0 %.1ff\n#define P_FIREWORKS_Y1 %.1ff" % FIREWORKS)
    lists = dict(ARRIVE=ARRIVE, STREET_SPOTS=STREET_SPOTS, STOOLS=STOOLS, FLOOR_SPOTS=FLOOR_SPOTS)
    for k, l in lists.items():
        o.append("static const float p_%s[%d][2] = {%s};" % (k.lower(), len(l), ", ".join(v2(p) for p in l)))
    o.append("static const float p_seats[%d][3] = {%s};  // x, z, yaw" % (len(SEATS), ", ".join("{%.3ff, %.3ff, %.4ff}" % s for s in SEATS)))
    o.append("static const float p_desk_lamps[%d][3] = {%s};" % (len(DESK_LAMPS), ", ".join(v3(p) for p in DESK_LAMPS)))
    o.append("static const float p_led_strip[2][3] = {%s, %s};" % (v3(LED_STRIP[0]), v3(LED_STRIP[1])))
    o.append("static const float p_sofa[4] = {%.3ff, %.3ff, %.3ff, %.4ff};  // x, y, z, yaw" % (SOFA_SEAT[0], SOFA_SEAT[2], SOFA_SEAT[1], SOFA_SEAT[3]))
    o.append("static const float p_floor_bed[4] = {%.3ff, %.3ff, %.3ff, %.4ff};" % (FLOOR_BED[0], FLOOR_BED[2], FLOOR_BED[1], FLOOR_BED[3]))
    o.append("static const float p_bartender[3] = {%.3ff, %.3ff, %.4ff};  // x, z, yaw" % BARTENDER)
    o.append("#define P_HALL_DOOR_X0 %.3ff\n#define P_HALL_DOOR_X1 %.3ff\n#define P_HALL_DOOR_H %.3ff" % HALL_OPENING)
    o.append("#define P_SILL %.3ff" % WINDOW_Z[0])
    o.append("#define P_GLASS_Z %.3ff" % GLASS_Y)
    o.append("static const float p_panes[%d][4] = {%s};  // x0, x1, y0, y1" % (len(panes()), ", ".join("{%.3ff, %.3ff, %.3ff, %.3ff}" % q for q in panes())))
    return "\n".join(o) + "\n"


if __name__ == "__main__":
    print(header(), end="")
