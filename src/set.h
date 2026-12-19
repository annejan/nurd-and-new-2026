// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The set: Het Volkshuis from the street and the space inside it, with the
// light that Cycles worked out (tools/space: scene.py, bake.py, pack.py;
// data/story/set.bin). Two groups of light, as src/stage.h has them:
//   A, "base":  the night, the street lamp, the curtains' glow; inside the
//               desk lamps, the ceiling's lamps, the purple screen, the
//               bulbs, and a part of the LEDs' light
//   B, "party": outside the fireworks' flash from P_FLASH; inside the
//               coloured lamp at P_PARTY_LIGHT, a small one in the desk room,
//               and the LEDs under the bar
// The door's leaf is not in the set: it is an actor (src/crew.h).

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "stage.h"

// The textures of set.bin, in this order
enum {
    SET_TEX_STREET,  // the building's outside, the pavement, the road, the board
    SET_TEX_ROOM,    // the space: hall, bar, desk room
    SET_TEX_BAR,     // the bar's front, its stools, the floor before it: what the LEDs light
    SET_TEX_BAR_1,   // the same with the LEDs' hue turned 120 degrees
    SET_TEX_BAR_2,   // and 240 degrees
    SET_TEX_SKY,     // 16 bits: the night sky, far houses, bare trees
    SET_TEX_SCREENS,  // the screens on the desks and the arcade machine's: set_screens() draws in it
    SET_TEXTURES
};
#define SET_HUES     3
#define SET_BULBS    96
#define SET_LANTERNS 8

// The blob stays in memory, 64-byte aligned; it is written to: once here (the
// triangles are paired), and by set_screens() while it plays. 0, or -1 with a
// message in set_error()
int         set_load(uint8_t* blob, size_t size);
const char* set_error(void);
int         set_ready(void);

// What to show. Without SET_DOOR_OPEN the street is not drawn from inside,
// nor the hall from outside: the door's leaf must fill the doorway then.
// The other two openings have no door.
enum {
    SET_DOOR_OPEN = 1,  // the other side shows through the doorway
    SET_ALL       = 2,  // everything, whatever the eye can see
    SET_NO_ROOF   = 4,  // with SET_ALL: a look into the rooms from above
};
// The zones, in a row, with an opening between each two: the door, the
// hall's opening, the desk room's door.
enum {
    SET_STREET    = 1,
    SET_HALL      = 2,
    SET_BAR_ROOM  = 4,
    SET_DESK_ROOM = 8,
};
// The zone a place is in (x, y, z in the demo's axes); in an opening, both
int set_zones(const float p[3]);
// Fills chunks, nchunks, tex and ntex of `s` with what `eye` (x, y, z in the
// demo's axes) can see, and says that it has no cards. The rest of `s` (the
// light, the shadows) is the caller's. The list is good
// until the next call.
void set_show(stage_set_t* s, const float eye[3], int what);
// 1 when a sphere can be seen from `eye`, in the same zone or through the
// openings between: for the actors, the bulbs, the sparks. `what` as for
// set_show: use the same. It does not ask whether the eye looks that way
// (stage_draw does). It is quick: the openings are worked out once for an eye.
int set_sees(const float eye[3], const float centre[3], float radius, int what);
// The same with the door open
int set_through_door(const float eye[3], const float centre[3], float radius);

// What the screens on the desks and the arcade machine show at `t` seconds:
// code, a terminal, an oscilloscope, a wire cube, the letters NURD on the
// song's beat, a game that plays itself. Call it once a picture, on one core,
// before stage_draw, with the eye and `what` of set_show. It draws into the
// screens' texture those that have changed since they were last drawn and that
// can be seen from `eye` (it does not ask whether the eye looks that way): each
// of them changes 10 to 12 times a second, the desks' by turns. The same t
// gives the same picture, also when t jumps. eye NULL: all of them. Without any
// call they show t = 0. Returns how many it has drawn.
int set_screens(float t, const float eye[3], int what);

// The LEDs under the bar's edge: hue 0, 1 or 2 (120 degrees a step). Takes
// hold at the next set_show. Most of their light is in B, a part is in A, so
// that the bar is a rainbow also when there is no party (kb 0). With ka 0.75
// and kb 1.0 it is a rainbow in a lit room, with ka 0.35 and kb 1.3 the dark
// bar of ref/bar-rainbow-leds.gif.
void set_bar_hue(int n);

// The small bulbs on the wire: x, y, z, colour 0 to 4. Returns how many.
int set_bulbs(const float (**bulbs)[4]);
// The three desk lamps' shades, the sofa's lamp, the street lamp, the lamp by the door: x, y, z
int set_lanterns(const float (**lanterns)[3]);
