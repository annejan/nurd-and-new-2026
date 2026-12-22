// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The renderer of the story: a set whose light was worked out before
// (stage_set_t, tools/space), and actors on skeletons in front of it.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "render.h"

// ---- The baked set (tools/space): surfaces whose light Cycles worked out.
// A texel holds two pictures, one for each group of lights: the night's blue
// at bit 0 (5 bits), red at 11 (5), green at 21 (6), the camp fire's in the
// gaps at 5, 16 and 27 (5 each); a pixel is night * ka + fire * kb. A texel of 0 is a hole (STAGE_CUTOUT).
#define STAGE_LEVELS 6
typedef struct {
    uint16_t    w, h;  // level 0; w a power of two
    uint8_t     levels;
    uint8_t     first;  // the levels before it are not there
    const void* level[STAGE_LEVELS];  // uint32_t, or uint16_t for STAGE_SKY
} stage_tex_t;

enum { STAGE_OPAQUE, STAGE_GROUND, STAGE_CUTOUT, STAGE_SKY, STAGE_WATER, STAGE_GLASS };

typedef struct {
    const float*        verts;  // x, y, z in metres, u, v in texels
    const uint16_t*     quads;  // 4 numbers each, then the triangles, 3 each (stage_pair)
    uint16_t            nv, nq, nt;
    float               sphere[4];  // metres
    const stage_tex_t* tex;
    float               density;  // texels a metre, to choose the level
    uint8_t             mode;
    uint8_t             two_sided;
} stage_chunk_t;

// A picture that stands on the ground and turns to the camera: grass, reeds
typedef struct {
    float pos[3];
    float w, h, spare;  // metres
    float u0, v0, u1, v1;
    float k[6];  // RGB for the night's half, RGB for the fire's
} stage_card_t;

typedef struct {
    const stage_chunk_t* chunks;
    int                   nchunks;
    const stage_tex_t*    tex;  // all there are
    int                   ntex;
    const stage_tex_t*   card_tex;
    const stage_card_t*  cards;
    int                   ncards;
    float                 ka[3], kb[3];  // the two groups' light now, 1.0 = as baked
    float                 sky[3];
    // the fire's shadows: from this point on to the ground at y = 0; 0 none, 1 all
    float                 shadow_from[3], shadow;
    float                 t;  // seconds, for the ripples and the wind
    float                 pond[3];  // its middle: what is nearer than this is not mirrored
} stage_set_t;

// A picture added to what is behind it, upright, turned to the camera: fire.
// `w` x `h` RGB565, row 0 at the top.
typedef struct {
    float           pos[3];  // the middle of its foot
    float           size[2];
    int             w, h;
    const uint16_t* px;
} stage_glow_t;

// ---- Those who move
#define STAGE_BONES  18
#define STAGE_ACTORS 16
#define STAGE_LODS   5  // fine to coarse; the last one throws the shadow
#define STAGE_VERTS  1500  // of one mesh

typedef struct {
    float    p[3];  // metres, in the bone's frame
    int8_t   n[3];
    uint8_t  bone;
    uint16_t u, v;
} stage_vtx_t;

// Stiff parts on bones
typedef struct {
    const stage_vtx_t* v;
    const uint16_t*    quads;  // 4 numbers each, then the triangles, 3 each (stage_pair)
    uint16_t           nv, nq, nt;
} stage_mesh_t;

typedef struct {
    stage_mesh_t mesh[STAGE_LODS];  // fine to coarse
    int          nbones;
    float        M[STAGE_BONES][3][4];  // from each bone to the actor
    float        pos[3], yaw;
    float        centre, radius;  // of the sphere round it: its height, its size
    uint8_t      shadow;
    uint8_t      unseen;  // the eye is in it: only its shadow and mirrors show it
} stage_actor_t;

// The light on the actors. Colours are in the actors' texture
// (stage_actor_texture), here is only how much: 1 is the texture as it is.
typedef struct {
    int   mood;  // which of stage_actor_texture's
    float ambient;
    float sun[3];  // towards it, as long as it is strong
    float fire_pos[3], fire, fire_radius;
} stage_light_t;

typedef struct {
    float pos[3];
    float yaw, pitch;  // radians; 0, 0: to the north (+z), level
    float focal;       // 1: 90 degrees across
} stage_cam_t;

// In a glint's strength: from behind the glass, so added to what hangs there.
// The others are mirrored, and drawn over it: added to a pale curtain, a
// colour would be lost
#define STAGE_LIT 0x8000
// A wet street: the ground at y = 0 south of z = 0 mirrors what the picture
// shows of a wall before the eye, and the sky over it. Worked out on the
// finished picture, so that lights, sparks and people are in it too
typedef struct {
    float    amount;             // 0 to 1
    float    kerb;               // the road, south of this z, is wetter than the pavement
    float    north[2], south[2]; // the walls that are mirrored, on both sides of the street: z, height
    uint16_t sky;                // where the picture does not go: RGB565
} stage_wet_t;

// Glass that mirrors a little: windows, screens, all in one plane
typedef struct {
    float         z;         // where the plane is: z, or x when `across`
    uint8_t       across;    // 0: the plane faces south, the eye is south of it; 1: it faces east or west
    int8_t        facing;    // with `across`: 1 it faces east, -1 west
    float         period;    // of the streaks, metres; 0: 1.55
    stage_chunk_t panes;     // STAGE_GLASS, in front of what hangs behind them; only where they are seen is there a mirror
    float         strength;  // how much of the mirrored actors shows, 0 to 1
    float         sheen;     // of two slanting streaks, which go along with the eye; 0 to 1
    uint32_t      mirrors;   // a bit for each of the frame's actors: this one is mirrored
    uint32_t      behind;    // this one is behind the curtain: only a shadow in the panes
    const render_particle_t* glints;  // lights in the panes, placed behind the plane; filled by nglints()
    int (*nglints)(void);    // called after sparks(), on the same core; at most 160 show
} stage_glass_t;

// How the picture is made, for the tour of the effects (`view`)
enum {
    STAGE_PICTURE,
    STAGE_TILES,   // which core drew which tile
    STAGE_DEPTH,   // near is light
    STAGE_MIRROR,  // what the glass mirrors, on its own; the rest is dark
    STAGE_PUDDLE,  // the street's water in pink, in place of what it mirrors
};

typedef struct {
    stage_cam_t              cam;
    const stage_set_t*      set;
    const stage_glow_t*     glow;  // or NULL
    const stage_glass_t*    glass;  // or NULL
    const stage_wet_t*      wet;    // or NULL
    void (*flame)(void);             // draws glow->px, or NULL; called on either core when it is in sight
    const render_particle_t* parts;  // filled by sparks(), which returns how many; on either core
    int (*sparks)(void);
    stage_actor_t* const*    actors;
    int                      nactors;
    stage_light_t            light;
    int                      view;  // STAGE_...: 0 is the picture
    int                      w, h;  // of the picture, its lines without a gap; 0: DEMO_W x DEMO_H, the most
} stage_frame_t;

// Takes the memory it needs; -1: there is not enough
int  stage_init(void);
// The actors' texture (RGB565, 512 x 256) in the colour of the night's light
// and of the fire's, for one mood (stage_light_t); -1: no memory
#define STAGE_MOODS 3
int  stage_actor_texture(int mood, const uint16_t* px, const float night[3], const float fire[3]);
void stage_draw(uint16_t* fb, const stage_frame_t* f);
// For the loaders: makes quads of the triangles that are halves of one
int  stage_pair(uint16_t* tris, int nt, const float (*place)[5], float bend, float slip);

void stage_set_clock(uint64_t (*now_us)(void));
void stage_set_worker(void (*start)(void (*fn)(void)), void (*join)(void));

// About the last picture
render_stats_t stage_stats(int core);
uint32_t       stage_core_us(int core);
uint32_t       stage_mirror_us(void);
uint32_t       stage_pixels(void);
uint32_t       stage_triangles(void);
