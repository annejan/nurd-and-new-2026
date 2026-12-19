// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// What the renderer (src/stage.c) shares with those who use it.

#pragma once

#include <stdint.h>

#include "demo.h"

// A glow that is added to the picture, hidden where something is nearer
typedef struct {
    float    pos[3];  // metres
    float    size;    // radius in metres
    uint16_t colour;  // RGB565 at full strength
    uint8_t  strength;
} render_particle_t;

// Where each core's time went in the last picture, in microseconds
typedef struct {
    uint32_t vert_us, tri_us, bin_us;             // set-up: vertices, triangles, tiles
    uint32_t bg_us, raster_us, part_us, copy_us;  // the tiles it drew
    uint32_t verts, tris;                         // vertices worked, triangles set up
} render_stats_t;
