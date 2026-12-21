// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// A look at the cast alone (src/crew.c, src/moves.c, data/story/crew.bin):
// on a plain floor, with boxes where the story has a chair, a desk, the bar,
// a wall. The same stage_draw as the story.
//
//   castview [--who N] --move NAME [--t SEC] [--cam x,y,z,ax,ay,az] [--focal F] --shot out.ppm
//   castview --place NAME [--t SEC] [--cam ...] --shot out.ppm
//   castview --sheet DIR
//   castview --bench
//   castview --feet
//
// Without --who: all eight side by side. The cat has moves of its own, cat-sit,
// cat-loaf, cat-wash and cat-look: with these it is alone (also --who 10). --place: where the story has them
// (src/places.h), with boxes for the walls, the desks, the bar. --cam: from
// where, and at what it looks. --run N,DT: N pictures side by side, DT seconds
// between two. --sheet: a picture of each move, each place, the door, the
// line-up, and three moments of some. --feet: measures how far the soles
// slide. Without --shot: a window. More: --street (the light of the night),
// --hat, --mate, --nopack, --lod N (one mesh for all, 0 to 3), --door YAW (the
// real door), --look x,y,z (all turn their heads to that point), --opener N
// (who opens the green door), --bpm N, --list. For the cat: --yaw RAD, --sill.

#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crew.h"
#include "demo.h"
#include "meter.h"
#include "moves.h"
#include "places.h"
#include "stage.h"

#include <math.h>

#define PI 3.14159265f
static float maxf(float a, float b) {
    return a > b ? a : b;
}

#define P_SOFA_EDGE (P_SOFA_Z1 - p_sofa[2])  // from who lies on it to the seat's front edge

static const float bell_w[3] = {P_BELL}, ring_w[2] = {P_RING}, knock_w[2] = {P_KNOCK}, hinge_w[2] = {P_DOOR_HINGE}, floor_w[2] = {P_FLOOR};

static uint8_t* read_file(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* data = aligned_alloc(64, (*size + 63) & ~(size_t)63);
    if (data != NULL && fread(data, 1, *size, f) != *size) {
        free(data);
        data = NULL;
    }
    fclose(f);
    return data;
}

// The second core. For a picture: a thread for each job. For the bench: one
// thread that stays and waits in a loop, as the badge's second core does, so
// that starting a thread is not in the time.
static pthread_t worker;
static int       worker_stays;
static void (*_Atomic worker_job)(void);
static void* worker_run(void* fn) {
    ((void (*)(void))fn)();
    return NULL;
}
static void* worker_loop(void* none) {
    (void)none;
    for (;;) {
        void (*fn)(void) = atomic_load(&worker_job);
        if (fn == NULL) continue;
        fn();
        atomic_store(&worker_job, NULL);
    }
    return NULL;
}
static void worker_start(void (*fn)(void)) {
    if (worker_stays) atomic_store(&worker_job, fn);
    else pthread_create(&worker, NULL, worker_run, (void*)fn);
}
static void worker_join(void) {
    if (!worker_stays) pthread_join(worker, NULL);
    else
        while (atomic_load(&worker_job) != NULL) {
        }
}
static uint64_t clock_us(void) {
    return SDL_GetPerformanceCounter() * 1000000 / SDL_GetPerformanceFrequency();
}

// ---------------------------------------------------------------- the place

// A texel: the light that is always there, and the party's (src/stage.h)
static uint32_t texel(const float a[3], const float b[3]) {
    uint32_t v[6];
    for (int i = 0; i < 3; i++) {
        const float x = a[i] < 0 ? 0 : a[i] > 1 ? 1 : a[i], y = b[i] < 0 ? 0 : b[i] > 1 ? 1 : b[i];
        v[i] = (uint32_t)(x * (i == 1 ? 63 : 31) + 0.5f), v[3 + i] = (uint32_t)(y * 31 + 0.5f);
    }
    return v[2] | v[0] << 11 | v[1] << 21 | v[5] << 5 | v[3] << 16 | v[4] << 27;
}

// The floor: grey, a line every metre. The party's light falls on it from PARTY.
#define FLOOR_M   20.0f  // its side
#define FLOOR_N   10     // squares along it: a large one goes wrong where it leaves the picture
#define FLOOR_PX  512
static const float PARTY[3] = {1.0f, 3.6f, 2.4f};

static void floor_paint(float x, float z, float a[3], float b[3]) {
    const float gx = fabsf(x - floorf(x + 0.5f)), gz = fabsf(z - floorf(z + 0.5f)), line = gx < 0.02f || gz < 0.02f ? 0.82f : 1;
    const float dx = x - PARTY[0], dz = z - PARTY[2], d2 = dx * dx + dz * dz + PARTY[1] * PARTY[1];
    const float pool = PARTY[1] * PARTY[1] / d2;
    static const float base[3] = {0.30f, 0.29f, 0.32f}, party[3] = {0.62f, 0.42f, 0.56f};
    for (int i = 0; i < 3; i++) a[i] = base[i] * line, b[i] = party[i] * line * pool;
}

// Plain colours for the boxes, eight by eight texels each
enum { C_BACK, C_DESK, C_CHAIR, C_KEYS, C_BAR, C_WALL, C_BRASS, C_GLASS, C_SOFA, C_BED, C_STEEL, C_LEAF, C_COUNT };
static const float colour[C_COUNT][3] = {{0.10f, 0.11f, 0.16f}, {0.62f, 0.50f, 0.34f}, {0.20f, 0.20f, 0.24f}, {0.06f, 0.06f, 0.07f}, {0.36f, 0.22f, 0.14f}, {0.46f, 0.25f, 0.20f},
                                        {0.85f, 0.68f, 0.20f}, {0.55f, 0.68f, 0.78f}, {0.20f, 0.30f, 0.24f}, {0.66f, 0.66f, 0.74f}, {0.60f, 0.62f, 0.66f}, {0.07f, 0.07f, 0.08f}};

static stage_tex_t tex[3];  // the floor, the colours, what is behind it all

static int make_textures(void) {
    // each smaller level is the mean of what it covers
    int n = 0;
    for (int l = 0; l < STAGE_LEVELS; l++) n += (FLOOR_PX >> l) * (FLOOR_PX >> l);
    uint32_t* px = malloc((size_t)n * 4);
    uint32_t* pc = malloc((64 * 64 + 32 * 32 + 16 * 16) * 4);
    if (px == NULL || pc == NULL) return -1;
    tex[0] = (stage_tex_t){.w = FLOOR_PX, .h = FLOOR_PX, .levels = STAGE_LEVELS};
    for (int l = 0; l < STAGE_LEVELS; l++) {
        const int w = FLOOR_PX >> l, s = l > 2 ? 4 : 1 << l;
        tex[0].level[l] = px;
        for (int y = 0; y < w; y++)
            for (int x = 0; x < w; x++) {
                float a[3] = {0}, b[3] = {0}, qa[3], qb[3];
                for (int j = 0; j < s; j++)
                    for (int i = 0; i < s; i++) {
                        floor_paint(((x + (i + 0.5f) / s) / w - 0.5f) * FLOOR_M, ((y + (j + 0.5f) / s) / w - 0.5f) * FLOOR_M, qa, qb);
                        for (int k = 0; k < 3; k++) a[k] += qa[k] / (s * s), b[k] += qb[k] / (s * s);
                    }
                *px++ = texel(a, b);
            }
    }
    // behind it all: dark, a little lighter low down
    static uint16_t sky[64 * 64];
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) sky[y * 64 + x] = (uint16_t)((2 + y / 22) << 11 | (5 + y / 9) << 5 | (5 + y / 13));
    tex[2] = (stage_tex_t){.w = 64, .h = 64, .levels = 1, .level = {sky}};
    tex[1] = (stage_tex_t){.w = 64, .h = 64, .levels = 3};
    for (int l = 0; l < 3; l++) {
        const int w = 64 >> l;
        tex[1].level[l] = pc;
        for (int y = 0; y < w; y++)
            for (int x = 0; x < w; x++) {
                const int   c = ((y << l) / 8 * 8 + (x << l) / 8) % C_COUNT;
                const float b[3] = {colour[c][0] * 0.5f, colour[c][1] * 0.32f, colour[c][2] * 0.46f};
                *pc++ = texel(colour[c], c == C_BACK ? colour[c] : b);
            }
    }
    return 0;
}

#define BOX_V 1440  // in a chunk: stage_draw has room for STAGE_VERTS of them
#define BOX_CHUNKS 4
#define MAX_V (BOX_V * BOX_CHUNKS)
static float         box_v[MAX_V][5];
static uint16_t      box_q[MAX_V][4];
static int           box_nv, box_nq;
static float         floor_v[(FLOOR_N + 1) * (FLOOR_N + 1)][5], back_v[6 * 9][5];
static uint16_t      floor_q[FLOOR_N * FLOOR_N][4], back_q[6 * 4][4];
static stage_chunk_t chunk[2 + BOX_CHUNKS];

static void box_to(float (*v)[5], uint16_t (*q)[4], int* nv, int* nq, float x0, float y0, float z0, float x1, float y1, float z1, int c) {
    static const uint8_t side[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    if (*nv + 24 > MAX_V) return;
    for (int s = 0; s < 6; s++) {
        for (int k = 0; k < 4; k++) {
            const int i = side[s][k];
            float*    o = v[*nv + k];
            o[0] = i & 4 ? x1 : x0, o[1] = i & 2 ? y1 : y0, o[2] = i & 1 ? z1 : z0;
            o[3] = (float)(c % 8 * 8 + 4), o[4] = (float)(c / 8 * 8 + 4);
            q[*nq][k] = (uint16_t)(*nv % BOX_V + k);
        }
        *nv += 4, *nq += 1;
    }
}
static void box(float x0, float y0, float z0, float x1, float y1, float z1, int c) {
    box_to(box_v, box_q, &box_nv, &box_nq, x0, y0, z0, x1, y1, z1, c);
}
// A large one in pieces: a large side goes wrong where it leaves the picture
static void wall(float x0, float y0, float z0, float x1, float y1, float z1, int c) {
    const int nx = (int)ceilf((x1 - x0) / 1.6f), ny = (int)ceilf((y1 - y0) / 1.6f), nz = (int)ceilf((z1 - z0) / 1.6f);
    for (int i = 0; i < nx; i++)
        for (int j = 0; j < ny; j++)
            for (int k = 0; k < nz; k++)
                box(x0 + (x1 - x0) * i / nx, y0 + (y1 - y0) * j / ny, z0 + (z1 - z0) * k / nz, x0 + (x1 - x0) * (i + 1) / nx, y0 + (y1 - y0) * (j + 1) / ny, z0 + (z1 - z0) * (k + 1) / nz, c);
}
// A box beside somebody at x, z who looks along yaw, a multiple of 90 degrees
static struct {
    float x, z, yaw;
} by;
static void near_box(float x0, float y0, float z0, float x1, float y1, float z1, int c) {
    const float s = sinf(by.yaw), k = cosf(by.yaw), ax = by.x + k * x0 + s * z0, az = by.z - s * x0 + k * z0, bx = by.x + k * x1 + s * z1, bz = by.z - s * x1 + k * z1;
    box(ax < bx ? ax : bx, y0, az < bz ? az : bz, ax < bx ? bx : ax, y1, az < bz ? bz : az, c);
}

static void make_place(void) {
    const float h = FLOOR_M / 2;
    const int   m = FLOOR_N + 1;
    for (int j = 0; j < m; j++)
        for (int i = 0; i < m; i++) {
            float* o = floor_v[j * m + i];
            o[0] = -h + FLOOR_M * i / FLOOR_N, o[1] = 0, o[2] = -h + FLOOR_M * j / FLOOR_N;
            o[3] = (float)FLOOR_PX * i / FLOOR_N, o[4] = (float)FLOOR_PX * j / FLOOR_N;
        }
    for (int j = 0; j < FLOOR_N; j++)
        for (int i = 0; i < FLOOR_N; i++) {
            uint16_t* q = floor_q[j * FLOOR_N + i];
            q[0] = (uint16_t)(j * m + i), q[1] = (uint16_t)(j * m + i + 1), q[2] = (uint16_t)(j * m + m + i + 1), q[3] = (uint16_t)(j * m + m + i);
        }
    chunk[0] = (stage_chunk_t){.verts = &floor_v[0][0], .quads = &floor_q[0][0], .nv = (uint16_t)(m * m), .nq = FLOOR_N * FLOOR_N, .sphere = {0, 0, 0, h * 1.5f}, .tex = &tex[0],
                               .density = FLOOR_PX / FLOOR_M, .mode = STAGE_GROUND, .two_sided = 1};
    // a box that comes along with the camera: nothing stays unpainted
    int nv = 0, nq = 0;
    for (int side = 0; side < 6; side++)
        for (int j = 0; j < 3; j++)
            for (int i = 0; i < 3; i++) {
                const float a = i - 1.0f, b = j - 1.0f, c = side & 1 ? 1.0f : -1.0f;
                float*      o = back_v[nv++];
                o[0] = side < 2 ? c : a, o[1] = side < 2 ? a : side < 4 ? c : b, o[2] = side < 4 ? b : c;
                o[3] = 32, o[4] = 32 - 30 * o[1];
                if (i < 2 && j < 2) {
                    const int at = side * 9 + j * 3 + i;
                    uint16_t* q  = back_q[nq++];
                    q[0] = (uint16_t)at, q[1] = (uint16_t)(at + 1), q[2] = (uint16_t)(at + 4), q[3] = (uint16_t)(at + 3);
                }
            }
    chunk[1] = (stage_chunk_t){.verts = &back_v[0][0], .quads = &back_q[0][0], .nv = (uint16_t)nv, .nq = (uint16_t)nq, .sphere = {0, 0, 0, 2}, .tex = &tex[2], .density = 1,
                               .mode = STAGE_SKY, .two_sided = 1};
}

// ---------------------------------------------------------------- the moves

static float beats;     // of the moment shown
static float reach[3];  // what a move reaches for, as the actor has it

// What stands round one of them: 0 nothing
enum { NONE, DESK, STOOL, TEND, BELL, GLASS, SOFA, BED, LEAF, SILL };
#define SILL_H 0.4f
#define SEAT_TO_DESK (P_DESK_X0 - p_seats[0][0])
#define STOOL_TO_BAR (P_BAR_EDGE0 - p_stools[0][1])
#define TEND_TO_BAR  (p_bartender[1] - P_BAR_EDGE1)

// real: the place itself has the desk, the bar, the wall (place_boxes)
static void props(int what, float x, float z, float yaw, int real) {
    by.x = x, by.z = z, by.yaw = yaw;
    const float d = SEAT_TO_DESK, b = STOOL_TO_BAR, e = TEND_TO_BAR, deep = P_BAR_EDGE1 - P_BAR_EDGE0;
    switch (what) {
        case DESK:
            near_box(-0.23f, P_SEAT_H - 0.06f, -0.23f, 0.23f, P_SEAT_H, 0.23f, C_CHAIR);
            near_box(-0.21f, P_SEAT_H + 0.12f, -0.29f, 0.21f, P_SEAT_H + 0.52f, -0.25f, C_CHAIR);
            near_box(-0.03f, 0, -0.03f, 0.03f, P_SEAT_H - 0.06f, 0.03f, C_STEEL);
            near_box(-0.22f, P_DESK_H, d + P_KEYS - 0.075f, 0.22f, P_DESK_H + 0.022f, d + P_KEYS + 0.075f, C_KEYS);
            if (!real) near_box(-0.48f, P_DESK_H - 0.03f, d, 0.48f, P_DESK_H, d + 0.7f, C_DESK);
            break;
        case STOOL:
            near_box(-0.17f, P_STOOL_H - 0.04f, -0.17f, 0.17f, P_STOOL_H, 0.17f, C_CHAIR);
            near_box(-0.025f, 0, -0.025f, 0.025f, P_STOOL_H - 0.04f, 0.025f, C_STEEL);
            near_box(-0.19f, P_STOOL_RING_H - 0.03f, 0.14f, 0.19f, P_STOOL_RING_H, 0.18f, C_STEEL);  // for the feet
            if (real) break;
            near_box(-0.48f, P_BAR_H - 0.04f, b, 0.48f, P_BAR_H, b + deep, C_BAR);
            near_box(-0.48f, 0, b + P_BAR_Z0 - P_BAR_EDGE0, 0.48f, P_BAR_H - 0.04f, b + P_BAR_Z0 - P_BAR_EDGE0 + 0.06f, C_BAR);
            break;
        case TEND:
            near_box(-0.165f, P_BAR_H, e + 0.235f, -0.095f, P_BAR_H + 0.12f, e + 0.305f, C_GLASS);  // the glass it pours in
            if (real) break;
            near_box(-0.75f, P_BAR_H - 0.04f, e, 0.75f, P_BAR_H, e + deep, C_BAR);
            near_box(-0.75f, 0, e + 0.05f, 0.75f, P_BAR_H - 0.04f, e + deep - 0.1f, C_BAR);
            break;
        case BELL:
            near_box(-0.48f, 0, reach[2], 0.48f, 2.5f, reach[2] + 0.06f, C_WALL);
            near_box(reach[0] - 0.03f, reach[1] - 0.045f, reach[2] - 0.012f, reach[0] + 0.03f, reach[1] + 0.045f, reach[2], C_BRASS);
            break;
        case GLASS:
            if (!real) near_box(-0.48f, 0, reach[2], 0.48f, 2.5f, reach[2] + 0.06f, C_WALL);
            near_box(-0.42f, 0.85f, reach[2] - 0.004f, 0.42f, 2.3f, reach[2], C_GLASS);
            break;
        case SOFA: {  // who lies there looks out of it, the head to its left
            const float back = P_SOFA_Z0 - p_sofa[2], front = P_SOFA_EDGE, l = P_SOFA_X0 - p_sofa[0], r = P_SOFA_X1 - p_sofa[0];
            near_box(l + 0.2f, 0.10f, back + 0.25f, r - 0.2f, p_sofa[1], front, C_SOFA);
            near_box(l, 0.10f, back, r, 0.88f, back + 0.25f, C_SOFA);
            near_box(l, 0.10f, back + 0.25f, l + 0.2f, 0.62f, front, C_SOFA);
            near_box(r - 0.2f, 0.10f, back + 0.25f, r, 0.62f, front, C_SOFA);
            break;
        }
        case BED: near_box(-0.45f, 0, -1.0f, 0.45f, p_floor_bed[1], 1.0f, C_BED); break;
        case SILL:  // 0.17 m deep, as the street windows have it
            near_box(-0.4f, SILL_H - 0.04f, -0.085f, 0.4f, SILL_H, 0.085f, C_DESK);
            break;
        case LEAF:  // the edge of a door held open, at the hand. The whole leaf would hide the next one
            near_box(reach[0] + 0.01f, 0, reach[2] - 0.02f, reach[0] + 0.05f, P_DOOR_H, reach[2] + 0.02f, C_LEAF);
            break;
    }
}

static void m_stand(pose_t* p, int who, float t) {
    move_stand(p, who, t);
}
static void m_shiver(pose_t* p, int who, float t) {
    move_shiver(p, who, t);
}
static void m_walk(pose_t* p, int who, float t) {
    move_walk(p, who, t * 1.9f);
}
static void m_ring(pose_t* p, int who, float t) {
    move_ring(p, who, t, reach);
}
static void m_knock(pose_t* p, int who, float t) {
    move_knock(p, who, t, reach);
}
static void m_wave_in(pose_t* p, int who, float t) {
    move_wave_in(p, who, t, reach);
}
static void m_sit_type(pose_t* p, int who, float t) {
    move_sit_type(p, who, t, beats, SEAT_TO_DESK, P_KEYS);
}
static void m_sit_stool(pose_t* p, int who, float t) {
    move_sit_stool(p, who, t, STOOL_TO_BAR);
}
static void m_tend(pose_t* p, int who, float t) {
    move_tend(p, who, t, TEND_TO_BAR);
}
static void m_sleep_sofa(pose_t* p, int who, float t) {
    move_sleep(p, who, t, MOVE_SOFA);
}
static void m_sleep_floor(pose_t* p, int who, float t) {
    move_sleep(p, who, t, MOVE_FLOOR);
}
static void m_wake_sofa(pose_t* p, int who, float t) {
    move_wake(p, who, t, MOVE_SOFA, p_sofa[1], P_SOFA_EDGE);
}
static void m_wake_floor(pose_t* p, int who, float t) {
    move_wake(p, who, t, MOVE_FLOOR, 0, 0);
}
static void m_dance(pose_t* p, int who, float t) {
    move_dance(p, who, who % MOVE_DANCES, beats);
}
static void m_robot(pose_t* p, int who, float t) {
    move_dance(p, who, MOVE_ROBOT, beats);
}
static void m_cheer(pose_t* p, int who, float t) {
    move_cheer(p, who, beats);
}
static void m_pop(pose_t* p, int who, float t) {  // t from the pop
    move_pop(p, who, t);
}
static void m_count(pose_t* p, int who, float t) {
    move_count(p, who, t);
}
static void m_look_up(pose_t* p, int who, float t) {
    move_look_up(p, who, t);
}
static void m_startle(pose_t* p, int who, float t) {
    move_startle(p, who, t);
}

static void m_cat_sit(pose_t* p, int who, float t) {
    move_cat_sit(p, t);
}
static void m_cat_loaf(pose_t* p, int who, float t) {
    move_cat_loaf(p, t);
}
static void m_cat_wash(pose_t* p, int who, float t) {
    move_cat_wash(p, t);
}
static void m_cat_look(pose_t* p, int who, float t) {  // at a fly that goes round
    const float fly[3] = {0.8f * sinf(t * 1.2f), 0.25f + 0.35f * sinf(t * 1.9f), 0.8f};
    move_cat_sit(p, t);
    move_cat_look(p, fly, 1);
}

typedef struct {
    const char* name;
    void (*pose)(pose_t* p, int who, float t);
    float t;         // a moment that shows it
    int   props;
    float gap;       // between two of them, metres
    int   cols;      // in a row; 0: all eight
    float az, el;    // from where: degrees round from the front, and up
    float az1;       // the same for one of them alone, if not 0
    float three[3];  // three moments worth a look, for one of them
    int   one;       // who
    int   party;     // with the hats on
} move_t;

static const move_t moves[] = {
    {"stand", m_stand, .t = 2.0f, .gap = 0.68f, .el = 8},
    {"shiver", m_shiver, .t = 5.0f, .gap = 0.74f, .el = 8},
    {"walk", m_walk, .t = 0.20f, .gap = 0.80f, .az = 55, .el = 8, .az1 = 70, .three = {0.0f, 0.26f, 0.52f}, .one = N_NEW},
    {"ring", m_ring, .t = 0.8f, .props = BELL, .gap = 0.90f, .az = 152, .el = 16, .az1 = 108, .three = {0.8f, 2.4f, 5.8f}, .one = N_NEW},
    {"knock", m_knock, .t = 0.55f, .props = GLASS, .gap = 0.90f, .az = 152, .el = 16, .az1 = 108, .three = {0.425f, 0.55f, 1.7f}, .one = N_NEW},
    {"wave_in", m_wave_in, .t = 0.45f, .props = LEAF, .gap = 0.90f, .az = 20, .el = 8},
    {"sit_type", m_sit_type, .t = 3.0f, .props = DESK, .gap = 0.90f, .az = 28, .el = 30, .three = {3.0f, 10.6f, 11.5f}, .one = N_PHONES},
    {"sit_stool", m_sit_stool, .t = 8.9f, .props = STOOL, .gap = 0.90f, .az = 140, .el = 22},
    {"tend", m_tend, .t = 2.6f, .props = TEND, .gap = 0.90f, .az = 25, .el = 22},
    {"sleep_sofa", m_sleep_sofa, .t = 1.0f, .props = SOFA, .gap = 2.30f, .cols = 4, .el = 32},
    {"sleep_floor", m_sleep_floor, .t = 1.0f, .props = BED, .gap = 0.90f, .az = 20, .el = 40},
    {"wake_sofa", m_wake_sofa, .t = 3.0f, .props = SOFA, .gap = 2.30f, .cols = 4, .el = 24},
    {"wake_floor", m_wake_floor, .t = 3.0f, .props = BED, .gap = 0.90f, .az = 30, .el = 30},
    {"dance", m_dance, .t = 0.30f, .gap = 0.90f, .el = 8, .party = 1},
    {"robot", m_robot, .t = 0.30f, .gap = 0.90f, .el = 8, .party = 1},
    {"cheer", m_cheer, .t = 0.25f, .gap = 0.90f, .el = 8, .party = 1},
    {"count", m_count, .t = 0.10f, .gap = 0.90f, .el = 8, .party = 1},
    {"pop", m_pop, .t = -0.6f, .gap = 0.90f, .az = 35, .el = 10, .three = {-0.6f, 0.15f, 0.6f}, .one = N_PHONES, .party = 1},
    {"look_up", m_look_up, .t = 0.6f, .gap = 0.80f, .el = 8, .party = 1},
    {"startle", m_startle, .t = 0.5f, .gap = 0.80f, .el = 8},
    {"cat-sit", m_cat_sit, .t = 1.5f, .az = 30, .el = 12, .three = {1.5f, 2.95f, 6.5f}, .one = CAT},
    {"cat-loaf", m_cat_loaf, .t = 2.0f, .az = 40, .el = 20, .three = {2.0f, 4.0f, 6.9f}, .one = CAT},
    {"cat-look", m_cat_look, .t = 1.0f, .az = 15, .el = 10, .three = {0.3f, 1.4f, 3.9f}, .one = CAT},
    {"cat-wash", m_cat_wash, .t = 1.4f, .az = 30, .el = 10, .three = {1.4f, 4.0f, 4.35f}, .one = CAT},
};
#define MOVES ((int)(sizeof(moves) / sizeof(moves[0])))

// --------------------------------------------------------------- the places

// Boxes for what the story's place has, where src/places.h has it. The set
// itself is in desktop/setview.c.
static void place_boxes(void) {
    const float high = P_CEILING, in = P_HALL_Z0, t = 0.1f;
    // the street wall, with the doorway and the bell
    wall(P_DESK_ROOM_X0, 0, 0, P_DOOR_X0, high, in, C_WALL);
    wall(P_DOOR_X1, 0, 0, 8.0f, high, in, C_WALL);
    box(P_DOOR_X0, P_DOOR_H, 0, P_DOOR_X1, high, in, C_WALL);
    box(bell_w[0] - 0.035f, bell_w[1] - 0.055f, bell_w[2], bell_w[0] + 0.035f, bell_w[1] + 0.055f, 0, C_BRASS);
    wall(P_HALL_X0 - t, 0, P_HALL_Z0, P_HALL_X0, high, P_HALL_Z1, C_BACK);
    wall(P_HALL_X1, 0, P_HALL_Z0, P_HALL_X1 + t, high, P_HALL_Z1, C_BACK);
    // the desk room's wall with its door, its west wall, the back wall
    wall(P_DESK_ROOM_X1, 0, P_DESK_ROOM_Z0, P_ROOM_X0, high, P_DESK_DOOR_Z0, C_BACK);
    wall(P_DESK_ROOM_X1, 0, P_DESK_DOOR_Z1, P_ROOM_X0, high, P_DESK_ROOM_Z1, C_BACK);
    box(P_DESK_ROOM_X1, P_DESK_DOOR_H, P_DESK_DOOR_Z0, P_ROOM_X0, high, P_DESK_DOOR_Z1, C_BACK);
    wall(P_DESK_ROOM_X0 - t, 0, P_DESK_ROOM_Z0, P_DESK_ROOM_X0, high, P_DESK_ROOM_Z1, C_BACK);
    wall(P_DESK_ROOM_X0, 0, P_DESK_ROOM_Z1, P_ROOM_X1, high, P_DESK_ROOM_Z1 + t, C_BACK);
    wall(P_DESK_X0, P_DESK_H - 0.03f, P_DESK_Z0, P_DESK_X1, P_DESK_H, P_DESK_Z1, C_DESK);
    wall(P_BAR_X0, 0, P_BAR_Z0, P_BAR_X1, P_BAR_H - 0.04f, P_BAR_Z1, C_BAR);
    wall(P_BAR_X0 - 0.05f, P_BAR_H - 0.04f, P_BAR_EDGE0, P_BAR_X1 + 0.05f, P_BAR_H, P_BAR_EDGE1, C_BAR);
    for (int i = 0; i < 6; i++) props(DESK, p_seats[i][0], p_seats[i][1], p_seats[i][2], 1);
    for (int i = 0; i < 4; i++) props(STOOL, p_stools[i][0], p_stools[i][1], 0, 1);
    props(TEND, p_bartender[0], p_bartender[1], p_bartender[2], 1);
    props(SOFA, p_sofa[0], p_sofa[2], p_sofa[3], 1);
    props(BED, p_floor_bed[0], p_floor_bed[2], p_floor_bed[3], 1);
}

static const float  zero[3] = {0, 0, 0};
static float        bpm = 139.995f;  // the song's
static void leaf(float k) {
    crew_add(DOOR, hinge_w[0], 0, hinge_w[1], DOOR_SHUT + (DOOR_OPEN - DOOR_SHUT) * k, NULL);
}

static void at_ring(float t) {
    pose_t p;
    float  bell[3];
    leaf(0);
    crew_local(ring_w[0], 0, ring_w[1], 0, bell_w, bell);
    move_ring(&p, N_NEW, t, bell);
    crew_add(N_NEW, ring_w[0], 0, ring_w[1], 0, &p);
}
static void at_knock(float t) {
    pose_t p;
    leaf(0);
    reach[0] = 0.05f, reach[1] = 1.42f, reach[2] = -knock_w[1];
    props(GLASS, knock_w[0], knock_w[1], 0, 1);
    move_knock(&p, N_NEW, t, reach);
    crew_add(N_NEW, knock_w[0], 0, knock_w[1], 0, &p);
}
static float ease(float a, float b, float x) {
    const float u = x < a ? 0 : x > b ? 1 : (x - a) / (b - a);
    return u * u * (3 - 2 * u);
}
// Opens in 1.6 s, waves from 1.8 s on; the newcomer stands at the bell
static int opener = N_BEANIE;
static void at_door(float t) {
    pose_t       p, q;
    move_place_t at;
    float        h[3], door[3];
    const float  k = ease(0, 1.6f, t), m = ease(1.6f, 1.9f, t);
    leaf(k);
    move_door(&p, opener, k, &at);
    if (m > 0) {
        crew_point(DOOR, D_HANDLE, zero, h);
        crew_local(at.x, 0, at.z, at.yaw, h, door);
        move_wave_in(&q, opener, t - 1.6f, door);
        pose_mix(&p, &p, &q, m);
    }
    crew_add(opener, at.x, 0, at.z, at.yaw, &p);
    move_stand(&p, N_NEW, t);
    const float face[3] = {at.x, 1.5f, at.z};
    pose_look(&p, N_NEW, ring_w[0], 0, ring_w[1], 0, face, ease(0.5f, 0.9f, t));
    crew_add(N_NEW, ring_w[0], 0, ring_w[1], 0, &p);
}
// The newcomer goes in past who holds the door, on the doorway's east side
static void at_enter(float t) {
    static const float q[6][2] = {{P_RING}, {P_DOOR_X1 - 0.26f, -0.15f}, {P_DOOR_X1 - 0.26f, 0.45f}, {P_HALL_X1 - 0.55f, 1.5f}, {3.6f, P_HALL_Z1}, {P_FLOOR}};
    const move_path_t  path = {q, 6, move_speed(N_NEW, bpm / 60), 0, MOVE_ALONG};
    pose_t             p;
    move_place_t       at, new;
    float              h[3], door[3];
    leaf(1);
    move_door(&p, opener, 1, &at);  // for its place
    move_path(&p, &path, N_NEW, t, &new);
    const float face[3] = {new.x, 1.45f, new.z}, host[3] = {at.x, 1.5f, at.z};
    pose_look(&p, N_NEW, new.x, 0, new.z, new.yaw, host, ease(0, 0.4f, t) * (1 - ease(1.7f, 2.2f, t)));
    crew_add(N_NEW, new.x, 0, new.z, new.yaw, &p);
    crew_point(DOOR, D_HANDLE, zero, h);
    crew_local(at.x, 0, at.z, at.yaw, h, door);
    move_wave_in(&p, opener, t, door);
    pose_look(&p, opener, at.x, 0, at.z, at.yaw, face, 1);
    crew_add(opener, at.x, 0, at.z, at.yaw, &p);
}
// From 3 s on they look at who comes in by the desk room's door
static void at_desks(float t) {
    const float guest[3] = {P_DESK_ROOM_X1 - 0.6f, 1.45f, (P_DESK_DOOR_Z0 + P_DESK_DOOR_Z1) * 0.5f};
    const float k = ease(3.0f, 3.4f, t);
    pose_t      p;
    for (int i = 0; i < 6; i++) {
        const float* s = p_seats[i];
        move_sit_type(&p, i + 1, t, beats, SEAT_TO_DESK, P_KEYS);
        pose_look(&p, i + 1, s[0], 0, s[1], s[2], guest, k);
        crew_add(i + 1, s[0], 0, s[1], s[2], &p);
    }
    if (k <= 0) return;
    move_stand(&p, N_NEW, t);
    crew_add(N_NEW, guest[0], 0, guest[2], -PI / 2, &p);
}
static void at_bar(float t) {
    static const int who[4] = {N_BEARD, N_SHORT, N_BLUE, N_TALL};
    pose_t p;
    for (int i = 0; i < 4; i++) {
        move_sit_stool(&p, who[i], t, STOOL_TO_BAR);
        crew_add(who[i], p_stools[i][0], 0, p_stools[i][1], 0, &p);
    }
    move_tend(&p, N_TAIL, t, TEND_TO_BAR);
    crew_add(N_TAIL, p_bartender[0], 0, p_bartender[1], p_bartender[2], &p);
}
static void at_sofa(float t) {
    pose_t p;
    if (t < 2) move_sleep(&p, N_PHONES, t, MOVE_SOFA);
    else move_wake(&p, N_PHONES, t - 2, MOVE_SOFA, p_sofa[1], P_SOFA_EDGE);
    crew_add(N_PHONES, p_sofa[0], p_sofa[1], p_sofa[2], p_sofa[3], &p);
}
static void at_bed(float t) {
    pose_t p;
    if (t < 2) move_sleep(&p, N_BEANIE, t, MOVE_FLOOR);
    else move_wake(&p, N_BEANIE, t - 2, MOVE_FLOOR, 0, 0);
    crew_add(N_BEANIE, p_floor_bed[0], p_floor_bed[1], p_floor_bed[2], p_floor_bed[3], &p);
}
static void at_floor(float t) {
    pose_t p;
    for (int i = 0; i < PEOPLE; i++) {
        move_dance(&p, i, i % MOVE_DANCES, beats);
        crew_add(i, p_floor_spots[i][0], 0, p_floor_spots[i][1], PI + 0.4f * (i - 3.5f), &p);
    }
}
static const float burst[3] = {(P_FIREWORKS_X0 + P_FIREWORKS_X1) * 0.5f, (P_FIREWORKS_Y0 + P_FIREWORKS_Y1) * 0.5f, (P_FIREWORKS_Z0 + P_FIREWORKS_Z1) * 0.5f};
static void at_street(float t) {  // all look at one burst, four of them while they cheer
    pose_t p;
    leaf(1);
    for (int i = 0; i < PEOPLE; i++) {
        const float yaw = 0.35f * (i - 3.5f);
        if (i & 1) move_cheer(&p, i, beats);
        else move_look_up(&p, i, t);
        pose_look(&p, i, p_street_spots[i][0], 0, p_street_spots[i][1], yaw, burst, ease(0.5f, 1.0f, t));
        crew_add(i, p_street_spots[i][0], 0, p_street_spots[i][1], yaw, &p);
    }
}
// The walk to the bell, its last metres; t = 0: it stands at the bell
static move_path_t arrive(void) {
    return (move_path_t){p_arrive, 3, move_speed(N_NEW, bpm / 60), MOVE_ALONG, 0};
}
static void at_arrive(float t) {
    pose_t            p;
    move_place_t      at;
    const move_path_t path = arrive();
    leaf(0);
    move_path_at(&path, N_NEW, 0, &at);
    move_path(&p, &path, N_NEW, at.time + t, &at);
    crew_add(N_NEW, at.x, 0, at.z, at.yaw, &p);
}
// From the bell to the window
static void at_to_window(float t) {
    static const float q[2][2] = {{P_RING}, {P_KNOCK}};
    const move_path_t  path = {q, 2, move_speed(N_NEW, bpm / 60), 0, 0};
    pose_t             p;
    move_place_t       at;
    leaf(0);
    move_path(&p, &path, N_NEW, t, &at);
    crew_add(N_NEW, at.x, 0, at.z, at.yaw, &p);
}
// Out: from a desk round its end, by the desk room's door, the hall, the green door
static void at_out(float t) {
    static const float q[6][2] = {{-3.0f, 3.2f}, {-1.4f, (P_DESK_DOOR_Z0 + P_DESK_DOOR_Z1) * 0.5f}, {0.2f, (P_DESK_DOOR_Z0 + P_DESK_DOOR_Z1) * 0.5f}, {3.65f, 4.2f}, {3.7f, -1.0f}, {2.9f, -3.2f}};
    const move_path_t  path = {q, 6, move_speed(N_TALL, bpm / 60), MOVE_ALONG, 0};
    leaf(1);
    for (int i = 0; i < 4; i++) {
        pose_t       p;
        move_place_t at;
        const int    who = i + N_BEARD;
        move_path(&p, &path, who, t - 1.1f * i, &at);
        crew_add(who, at.x, 0, at.z, at.yaw, &p);
    }
}

typedef struct {
    const char* name;
    void (*people)(float t);
    float cam[6], focal;
    float t, dt;  // three moments for the sheet: t, t + dt, t + 2 dt
    int   street;
} place_t;
static const place_t places[] = {
    {"arrive", at_arrive, {2.6f, 1.5f, -4.4f, 3.4f, 0.9f, -0.8f}, 1.3f, -2.0f, 0.7f, 1},
    {"ring", at_ring, {2.7f, 1.5f, -2.3f, 4.2f, 1.1f, -0.2f}, 1.4f, 0.8f, 1.6f, 1},
    {"to-window", at_to_window, {3.2f, 1.5f, -4.4f, 3.1f, 0.9f, -0.5f}, 1.4f, 0.5f, 1.0f, 1},
    {"knock", at_knock, {3.6f, 1.5f, -2.2f, 1.8f, 1.15f, -0.2f}, 1.4f, 0.425f, 0.64f, 1},
    {"door", at_door, {4.1f, 1.5f, -3.4f, 3.7f, 1.0f, 0.3f}, 1.5f, 0, 0.8f, 1},
    {"door-hall", at_door, {4.35f, 1.7f, 2.9f, 3.45f, 0.95f, 0.4f}, 0.9f, 0, 0.8f, 0},
    {"enter", at_enter, {4.1f, 1.5f, -3.4f, 3.7f, 1.0f, 0.3f}, 1.5f, 0.4f, 0.6f, 1},
    {"enter-hall", at_enter, {2.95f, 1.7f, 3.6f, 3.75f, 0.95f, 0.4f}, 0.9f, 0.8f, 0.6f, 0},
    {"desks", at_desks, {-1.2f, 2.0f, 2.9f, -4.3f, 0.75f, 6.0f}, 1.0f, 2.0f, 2.0f, 0},
    {"desks-west", at_desks, {-7.2f, 1.8f, 3.1f, -4.9f, 0.75f, 5.9f}, 1.0f, 2.0f, 2.0f, 0},
    {"bar", at_bar, {0.4f, 1.7f, 4.5f, 2.4f, 0.95f, 7.1f}, 1.0f, 2.6f, 2.9f, 0},
    {"bar-behind", at_bar, {4.9f, 1.7f, 9.4f, 2.3f, 0.95f, 7.0f}, 1.0f, 2.6f, 2.9f, 0},
    {"sofa", at_sofa, {-1.9f, 1.5f, 3.4f, -3.1f, 0.55f, 0.85f}, 1.3f, 1.0f, 2.0f, 0},
    {"bed", at_bed, {-4.7f, 1.6f, 4.0f, -6.3f, 0.4f, 2.5f}, 1.2f, 1.0f, 2.0f, 0},
    {"floor", at_floor, {-0.3f, 1.9f, 3.35f, 2.8f, 0.8f, 5.0f}, 1.0f, 0.3f, 0.43f, 0},
    {"out", at_out, {-0.2f, 2.3f, 6.6f, 2.4f, 0.8f, 3.9f}, 0.9f, 4.0f, 1.2f, 0},
    {"street", at_street, {3.6f, 1.6f, -8.8f, 2.2f, 1.6f, -4.2f}, 1.1f, 0, 1.2f, 1},
    {"street-faces", at_street, {3.4f, 1.2f, -0.8f, 1.9f, 1.35f, -4.2f}, 1.0f, 0, 1.2f, 1},
};
#define PLACES ((int)(sizeof(places) / sizeof(places[0])))

// ------------------------------------------------------------- the picture

typedef struct {
    const move_t*  m;
    const place_t* place;  // or NULL
    int   who;       // -1: all eight, -2: nobody
    float t, bpm;
    int   has_cam;
    float cam[6], focal;
    int   street, hat, mate, nopack, lod;
    int   door_on;
    float door;      // its yaw
    float far;       // the distance of the line-up, 0: as the move wants
    int   looks;
    float look[3];   // at what all of them look
    float yaw;       // the cat's
    int   sill;      // under the cat
    int   thing;     // BOWL, BUBBLY or CHURN alone, close; 0: none
} view_t;

static uint16_t fb[DEMO_W * DEMO_H];
static stage_actor_t* const* actors;

static void spot(const view_t* v, int i, float* x, float* z) {
    if (v->who >= 0) {
        *x = *z = 0;
        return;
    }
    const int cols = v->m->cols ? v->m->cols : PEOPLE, rows = (PEOPLE + cols - 1) / cols;
    // number 0 at the left of the picture
    *x = (i % cols - (cols - 1) * 0.5f) * v->m->gap * (cosf(v->m->az * PI / 180) > 0 ? -1 : 1);
    *z = ((rows - 1) * 0.5f - i / cols) * 2.4f;
}

static void picture(const view_t* v) {
    const move_t* m = v->m;
    beats = v->t * v->bpm / 60;
    // what the moves reach for
    if (m->props == BELL) crew_local(ring_w[0], 0, ring_w[1], 0, bell_w, reach);
    else if (m->props == GLASS) reach[0] = 0.05f, reach[1] = 1.42f, reach[2] = -knock_w[1];
    else reach[0] = 0.27f, reach[1] = 1.05f, reach[2] = 0.36f;
    box_nv = box_nq = 0;
    crew_begin();
    if (v->place != NULL) place_boxes(), v->place->people(v->t);
    const int   cols = m->cols ? m->cols : PEOPLE, alone = m->one == CAT;
    const float high = m->props == SOFA ? p_sofa[1] : m->props == BED ? p_floor_bed[1] : 0;  // on what it is put
    float       mid[3] = {0, 0.95f, 0}, wide = 1.2f;
    for (int i = 0; i < PEOPLE; i++) {
        if (v->place != NULL || alone || (v->who != -1 && i != v->who)) continue;
        float  x, z;
        pose_t p;
        spot(v, i, &x, &z);
        props(m->props, x, z, 0, 0);
        m->pose(&p, i, v->t);
        if (v->hat) pose_hat(&p, 1);
        if (v->mate && (v->who >= 0 || CREW_HAS_MATE(i))) pose_mate(&p, i, 1, 0.5f);  // in a row: the two who drink it
        if (v->nopack) pose_pack(&p, 0);
        if (v->looks) pose_look(&p, i, x, high, z, 0, v->look, 1);
        crew_add(i, x, high, z, 0, &p);
    }
    if (m->pose == m_pop)  // the bottle in each right hand
        for (int i = 0; i < PEOPLE && v->place == NULL; i++) {
            if (v->who != -1 && i != v->who) continue;
            float x, z, a[3], grip[3];
            spot(v, i, &x, &z);
            move_pop_bottle(i, v->t, NULL, a);
            crew_point(i, B_FORE_R, crew_bone(i, B_MATE), grip);
            pose_t q;
            memset(&q, 0, sizeof(q));
            q.j[BUB_ROOT].a[0] = acosf(a[1]);
            if (v->t >= 0) q.scale[BUB_CORK] = 0.001f;
            if (i == v->who || i == 0) crew_add(BUBBLY, grip[0], grip[1], grip[2], atan2f(a[0], a[2]), &q);  // one of them: each actor once
        }
    if (v->thing) {  // alone, close, turned v->yaw
        stage_actor_t* const* all;
        crew_add(v->thing, 0, 0, 0, v->yaw, NULL);
        crew_actors(&all);
        mid[1] = all[0]->centre, wide = all[0]->radius;
    }
    if (alone && v->place == NULL) {
        pose_t p;
        const float y = v->sill ? SILL_H : 0;
        if (v->sill) props(SILL, 0, 0, 0, 0);
        m->pose(&p, CAT, v->t);
        if (v->looks) {
            float l[3];
            crew_local(0, y, 0, v->yaw, v->look, l);
            move_cat_look(&p, l, 1);
        }
        crew_add(CAT, 0, y, 0, v->yaw, &p);
        mid[1] = y + 0.14f;
    }
    if (v->who < 0 && !v->thing) wide = (cols - 1) * m->gap * 0.5f + 0.75f;
    if (v->door_on) crew_add(DOOR, hinge_w[0], 0, hinge_w[1], v->door, NULL);
    if (v->door_on) {  // the wall round the doorway
        const float th = 2 * hinge_w[1];
        box(P_DOOR_X0 - 1.6f, 0, 0, P_DOOR_X0, 2.7f, th, C_WALL);
        box(P_DOOR_X1, 0, 0, P_DOOR_X1 + 0.7f, 2.7f, th, C_WALL);
        box(P_DOOR_X0, P_DOOR_H, 0, P_DOOR_X1, 2.7f, th, C_WALL);
    }
    int nchunks = 2;
    for (int v0 = 0; v0 < box_nv; v0 += BOX_V) {
        const int nv = box_nv - v0 < BOX_V ? box_nv - v0 : BOX_V;
        chunk[nchunks++] = (stage_chunk_t){.verts = &box_v[v0][0], .quads = &box_q[v0 / 4][0], .nv = (uint16_t)nv, .nq = (uint16_t)(nv / 4), .sphere = {0, 1, 0, 30}, .tex = &tex[1],
                                           .density = 1, .mode = STAGE_OPAQUE, .two_sided = 1};
    }

    float pos[3], at[3] = {mid[0], mid[1] - (high > 0 ? 0.3f : 0), mid[2]}, focal = v->focal;
    if (v->has_cam || v->place != NULL) {
        const float* cam = v->has_cam ? v->cam : v->place->cam;
        memcpy(pos, cam, 12), memcpy(at, cam + 3, 12);
        if (focal <= 0) focal = v->place != NULL ? v->place->focal : 1.3f;
    } else {
        // far enough for all of them, a little from above
        if (focal <= 0) focal = v->who < 0 ? 1.5f : 1.7f;
        const int   rows = v->who < 0 ? (PEOPLE + cols - 1) / cols : 1;
        const float need = v->thing ? wide * 1.5f : alone ? 0.32f : v->who < 0 ? maxf(wide, rows * 1.6f * DEMO_W / DEMO_H * 0.5f) : 1.6f;
        const float d = v->far > 0 ? v->far : need * focal * 1.04f + (rows - 1) * 1.2f, az = (v->who >= 0 && m->az1 != 0 ? m->az1 : m->az) * PI / 180, el = (v->thing ? 30 : v->far > 0 ? 5 : m->el) * PI / 180;
        pos[0] = at[0] + d * sinf(az) * cosf(el), pos[1] = at[1] + d * sinf(el), pos[2] = at[2] + d * cosf(az) * cosf(el);
    }
    const float dx = at[0] - pos[0], dy = at[1] - pos[1], dz = at[2] - pos[2];
    const float pulse = 0.75f + 0.25f * powf(1 - fabsf(sinf(PI * beats)), 2);
    stage_set_t set = {.tex = tex, .ntex = 3, .chunks = chunk, .nchunks = nchunks, .shadow_from = {PARTY[0], PARTY[1], PARTY[2]}, .shadow = 0.8f, .t = v->t};
    for (int k = 0; k < 3; k++) set.ka[k] = v->street ? 0.55f : 1.0f, set.kb[k] = (v->street ? 0.5f : 0.85f) * pulse, set.sky[k] = 1;
    const int     n = crew_actors(&actors);
    stage_frame_t f = {
        .cam     = {.pos = {pos[0], pos[1], pos[2]}, .yaw = atan2f(dx, dz), .pitch = atan2f(dy, sqrtf(dx * dx + dz * dz)), .focal = focal},
        .set     = &set,
        .actors  = actors,
        .nactors = n,
        // What moves is lit here: lamps from above and before them, the
        // party's light from PARTY. The colours are in its texture: dress().
        .light = {.mood = v->street, .ambient = v->street ? 0.30f : 0.42f, .sun = {0.2f, 0.62f, 0.45f}, .fire_pos = {PARTY[0], PARTY[1], PARTY[2]},
                  .fire = (v->street ? 0.6f : 0.8f) * pulse, .fire_radius = 9},
    };
    if (v->street)
        for (int k = 0; k < 3; k++) f.light.sun[k] *= 0.6f;
    static const char* const only[4] = {"0,0,0", "1e9,0,0", "1e9,1e9,0", "1e9,1e9,1e9"};
    setenv("STAGE_LOD", v->lod >= 0 && v->lod < 4 ? only[v->lod] : "260,95,52", 1);
    stage_draw(fb, &f);
}

// The actors' colours in the light of a mood: the lamps inside and the
// party's light, the street at night and the fireworks' flash
static void dress(void) {
    static const float night[2][3] = {{1.02f, 0.96f, 0.86f}, {0.62f, 0.78f, 1.14f}};
    static const float fire[2][3]  = {{1.25f, 0.55f, 1.05f}, {1.30f, 1.10f, 0.80f}};
    for (int m = 0; m < 2; m++) stage_actor_texture(m, crew_texture(), night[m], fire[m]);
}

// `n` pictures side by side into one file
#define MAX_RUN 12
static uint8_t* strip;
static void     strip_put(int i, int n) {
    if (strip == NULL) strip = malloc(DEMO_W * MAX_RUN * DEMO_H * 3);
    for (int y = 0; y < DEMO_H; y++)
        for (int x = 0; x < DEMO_W; x++) {
            const uint16_t c = fb[y * DEMO_W + x];
            uint8_t*       o = strip + ((size_t)y * DEMO_W * n + (size_t)i * DEMO_W + x) * 3;
            o[0] = (uint8_t)((c >> 11) * 255 / 31), o[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63), o[2] = (uint8_t)((c & 31) * 255 / 31);
        }
}
static int strip_write(const char* path, int n) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "%s: cannot write it\n", path);
        return 1;
    }
    fprintf(f, "P6\n%d %d\n255\n", DEMO_W * n, DEMO_H);
    fwrite(strip, 1, (size_t)DEMO_W * n * DEMO_H * 3, f);
    fclose(f);
    return 0;
}

static const move_t* find(const char* name) {
    for (int i = 0; i < MOVES; i++)
        if (strcmp(moves[i].name, name) == 0) return &moves[i];
    return NULL;
}

static int sheet(const char* dir, view_t v) {
    char path[512];
    int  bad = 0;
    v.who = -1, v.has_cam = 0, v.focal = 0, v.door_on = 0;
    for (int i = 0; i < MOVES; i++) {
        v.m = &moves[i], v.t = moves[i].t, v.hat = v.mate = moves[i].party;
        v.nopack = moves[i].props == DESK || moves[i].props == STOOL || moves[i].props == TEND;
        picture(&v);
        strip_put(0, 1);
        snprintf(path, sizeof(path), "%s/cast-%s.ppm", dir, moves[i].name);
        bad |= strip_write(path, 1);
        if (moves[i].three[2] > 0) {  // three moments of one of them, near
            view_t o = v;
            o.who = moves[i].one, o.focal = 1.6f;
            for (int k = 0; k < 3; k++) {
                o.t = moves[i].three[k];
                picture(&o);
                strip_put(k, 3);
            }
            snprintf(path, sizeof(path), "%s/cast-%s-3.ppm", dir, moves[i].name);
            bad |= strip_write(path, 3);
        }
    }
    // the line-up from 4 m and from 10 m, with one lens
    v.m = &moves[0], v.t = 2, v.hat = v.mate = v.nopack = 0, v.focal = 1.33f;
    for (int k = 0; k < 2; k++) {
        v.far = k ? 10 : 4;
        picture(&v);
        strip_put(0, 1);
        snprintf(path, sizeof(path), "%s/cast-%s.ppm", dir, k ? "far" : "lineup");
        bad |= strip_write(path, 1);
    }
    // the door: shut, half, open; from the street, then from the room
    v.far = 0, v.door_on = 1, v.who = -2, v.has_cam = 1, v.focal = 1.5f;
    for (int side = 0; side < 2; side++) {
        const float mid = (P_DOOR_X0 + P_DOOR_X1) * 0.5f;
        const float cam[6] = {mid + 1.3f, 1.5f, side ? 3.4f : -3.0f, mid, 1.05f, hinge_w[1]};  // from the handle's side
        memcpy(v.cam, cam, sizeof(cam));
        for (int k = 0; k < 3; k++) {
            v.door = DOOR_OPEN * k * 0.5f;
            picture(&v);
            strip_put(k, 3);
        }
        snprintf(path, sizeof(path), "%s/cast-door%s.ppm", dir, side ? "-room" : "");
        bad |= strip_write(path, 3);
    }
    // the bowl, the bubbly and the churn, close
    v.door_on = v.has_cam = 0, v.focal = 1.6f, v.who = -2, v.yaw = 0.6f;
    static const int things[3] = {BOWL, BUBBLY, CHURN};
    for (int k = 0; k < 3; k++) {
        v.thing = things[k], v.yaw = k == 2 ? -2.2f : 0.6f;
        picture(&v);
        strip_put(k, 3);
    }
    v.thing = 0, v.yaw = 0;
    snprintf(path, sizeof(path), "%s/cast-things.ppm", dir);
    bad |= strip_write(path, 3);
    // at their places
    v.door_on = v.has_cam = 0, v.focal = 0;
    for (int i = 0; i < PLACES; i++) {
        v.place = &places[i], v.street = places[i].street;
        for (int k = 0; k < 3; k++) {
            v.t = places[i].t + places[i].dt * k;
            picture(&v);
            strip_put(k, 3);
        }
        snprintf(path, sizeof(path), "%s/cast-at-%s.ppm", dir, places[i].name);
        bad |= strip_write(path, 3);
    }
    return bad;
}

// How far the soles slide: for each sample, what of a foot is on the floor
// (its heel or its toes, under 8 mm) and how far that moved since the last one
enum { SAMPLES = 240 };  // a second
typedef struct {
    float was[2][2][3];
    int   down[2][2], some;
    float slid[2], worst, all, low, high;  // metres, of one time on the floor
    int   falls;
} feet_t;
static void feet_sample(feet_t* f, int who) {
    for (int side = 0; side < 2; side++) {
        const int   bone = side ? B_FOOT_R : B_FOOT_L;
        const float size = -crew_bone(who, B_FOOT_L)[1] / 0.37f;  // of a leg as tools/space/crew.py has it
        const float end[2][3] = {{0, -0.08f * size, -0.07f * size}, {0, -0.08f * size, 0.13f * size}};  // heel, ball
        float       least = 1e9f, move = 1e9f;
        for (int e = 0; e < 2; e++) {
            float w[3];
            crew_point(who, bone, end[e], w);
            const int down = w[1] < 0.008f;
            if (down && f->down[side][e]) {
                const float d = hypotf(w[0] - f->was[side][e][0], w[2] - f->was[side][e][2]);
                if (d < move) move = d;  // it turns round the end that moves least
            }
            f->down[side][e] = down;
            memcpy(f->was[side][e], w, sizeof(w));
            if (w[1] < least) least = w[1];
        }
        if (least < f->low) f->low = least;
        if (move < 1e8f) f->slid[side] += move;
        else if (f->slid[side] > 0) {
            f->all += f->slid[side], f->falls++;
            if (f->slid[side] > f->worst) f->worst = f->slid[side];
            f->slid[side] = 0;
        }
    }
    const float both = f->was[0][0][1] < f->was[0][1][1] ? f->was[0][0][1] : f->was[0][1][1], other = f->was[1][0][1] < f->was[1][1][1] ? f->was[1][0][1] : f->was[1][1][1];
    const float nearest = both < other ? both : other;
    if (nearest > f->high) f->high = nearest;  // both feet in the air: it floats
}
static void feet_say(const char* what, int who, const feet_t* f, float speed) {
    printf("FEET %-18s who %d, %.2f m/s: %3d times on the floor, slides %4.1f mm on average, %4.1f mm at worst; lowest %.1f mm, floats %.1f mm\n", what, who, speed, f->falls,
           f->falls ? 1000 * f->all / f->falls : 0, 1000 * f->worst, 1000 * f->low, 1000 * f->high);
}
static void feet(void) {
    static const float  bends[6][2] = {{0, 0}, {3, 0}, {3, 2}, {1, 4}, {1, 6}, {4, 6}};
    pose_t              p;
    move_place_t        at;
    for (int who = 0; who < PEOPLE; who++) {
        feet_t      f = {.low = 1};
        const float v = move_speed(who, bpm / 60);
        for (int n = 0; n < 8 * SAMPLES; n++) {
            const float t = (float)n / SAMPLES;
            crew_begin();
            move_walk(&p, who, t * v / move_step(who));
            crew_add(who, 0, 0, v * t, 0, &p);
            feet_sample(&f, who);
        }
        feet_say("straight", who, &f, v);
    }
    for (int who = 0; who < PEOPLE; who++)
        for (int k = 0; k < 2; k++) {
            feet_t            f = {.low = 1};
            const move_path_t path = k ? (move_path_t){bends, 6, move_speed(who, bpm / 60), PI, PI / 2 + 2} : (move_path_t){p_arrive, 3, move_speed(who, bpm / 60), MOVE_ALONG, 0};
            move_path_at(&path, who, 0, &at);
            const float all = at.time;
            float       x = at.x, z = at.z, yaw = at.yaw, jump = 0, spin = 0;
            for (int n = 0; n < (all + 1) * SAMPLES; n++) {
                crew_begin();
                move_path(&p, &path, who, (float)n / SAMPLES, &at);
                crew_add(who, at.x, 0, at.z, at.yaw, &p);
                feet_sample(&f, who);
                jump = maxf(jump, hypotf(at.x - x, at.z - z) * SAMPLES), spin = maxf(spin, fabsf(remainderf(at.yaw - yaw, 2 * PI)) * SAMPLES);
                x = at.x, z = at.z, yaw = at.yaw;
            }
            feet_say(k ? "a path with bends" : "ARRIVE", who, &f, at.length / (all > 0 ? all : 1));
            printf("     %.2f m in %.2f s, at most %.2f m/s and %.0f degrees a second; ends at %.3f, %.3f, yaw %.3f\n", at.length, all, jump, spin * 180 / PI, x, z, yaw);
        }
}

// Eight dancing, where the story has its dance floor
static int by_time(const void* a, const void* b) {
    return *(const float*)a < *(const float*)b ? -1 : *(const float*)a > *(const float*)b;
}
static void bench(view_t v) {
    enum { FRAMES = 2000 };
    static float each[FRAMES];
    worker_stays = 1;
    pthread_create(&worker, NULL, worker_loop, NULL);
    for (int pass = 0; pass < 2; pass++) {
        const float d = pass ? 3.2f : 5.5f;
        double      all = 0, worst = 0;
        uint64_t    tris = 0, pix = 0;
        uint32_t    most = 0;
        const int   frames = FRAMES;
        double      posing = 0;
        meter_reset();
        for (int n = -50; n < frames; n++) {
            const float t = n * 0.04f, b = t * v.bpm / 60, a = 0.3f * t;
            const uint64_t t1 = clock_us();
            crew_begin();
            for (int i = 0; i < PEOPLE; i++) {
                pose_t p;
                move_dance(&p, i, (i + (int)(b / 16)) % MOVE_DANCES, b);
                pose_hat(&p, 1);
                crew_add(i, p_floor_spots[i][0] - floor_w[0], 0, p_floor_spots[i][1] - floor_w[1], i * 2.4f, &p);
            }
            stage_set_t   set = {.tex = tex, .ntex = 3, .chunks = chunk, .nchunks = 2, .ka = {1, 1, 1}, .kb = {0.8f, 0.8f, 0.8f}, .sky = {1, 1, 1},
                                 .shadow_from = {PARTY[0], PARTY[1], PARTY[2]}, .shadow = 0.8f, .t = t};
            const int     na  = crew_actors(&actors);
            stage_frame_t f   = {.cam = {.pos = {d * sinf(a), 1.5f, d * cosf(a)}, .yaw = a + PI, .pitch = -0.1f, .focal = 1.2f}, .set = &set, .actors = actors, .nactors = na,
                                 .light = {.mood = 0, .ambient = 0.42f, .sun = {0.2f, 0.62f, 0.45f}, .fire_pos = {PARTY[0], PARTY[1], PARTY[2]}, .fire = 0.8f, .fire_radius = 9}};
            const uint64_t t0 = clock_us();
            stage_draw(fb, &f);
            const double ms = (clock_us() - t1) / 1000.0;
            if (n < 0) continue;  // warm
            posing += (t0 - t1) / 1000.0;
            each[n] = (float)ms;
            all += ms, tris += stage_triangles(), pix += stage_pixels();
            if (ms > worst) worst = ms;
            const render_stats_t s0 = stage_stats(0), s1 = stage_stats(1);
            const uint32_t       set_up = s0.tris + s1.tris;
            if (set_up > most) most = set_up;
        }
        qsort(each, frames, sizeof(each[0]), by_time);
        printf("BENCH cast, eight dancing from %.1f m: %.3f ms a frame, half under %.3f, worst %.3f, %llu triangles drawn, at most %u set up, %llu pixels\n", d, all / frames,
               each[frames / 2], worst, (unsigned long long)(tris / frames), (unsigned)most, (unsigned long long)(pix / frames));
        printf("  the poses and bones of it: %.3f ms\n", posing / frames);
        if (getenv("CAST_METER"))
            for (int i = 1; i < M_COUNT; i++)
                printf("  %-16s %7.3f %7.3f ms\n", meter_name[i], meter_us(meter_of(0, i)->cycles) / 1000.0 / frames, meter_us(meter_of(1, i)->cycles) / 1000.0 / frames);
    }
}

int main(int argc, char** argv) {
    view_t      v = {.m = &moves[0], .who = -1, .t = NAN, .bpm = bpm, .lod = -1};
    const char *shot = NULL, *dir = NULL;
    int         do_bench = 0, do_feet = 0, run = 1;
    float       run_dt = 0.1f;
    for (int i = 1; i < argc; i++) {
        const int more = i + 1 < argc;
        if (strcmp(argv[i], "--shot") == 0 && more) shot = argv[++i];
        else if (strcmp(argv[i], "--sheet") == 0 && more) dir = argv[++i];
        else if (strcmp(argv[i], "--who") == 0 && more) v.who = atoi(argv[++i]);
        else if (strcmp(argv[i], "--t") == 0 && more) v.t = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--bpm") == 0 && more) v.bpm = bpm = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--focal") == 0 && more) v.focal = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--far") == 0 && more) v.far = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--opener") == 0 && more) opener = atoi(argv[++i]) % PEOPLE;
        else if (strcmp(argv[i], "--run") == 0 && more) sscanf(argv[++i], "%d,%f", &run, &run_dt);
        else if (strcmp(argv[i], "--feet") == 0) do_feet = 1;
        else if (strcmp(argv[i], "--place") == 0 && more) {
            i++;
            for (int k = 0; k < PLACES; k++)
                if (strcmp(places[k].name, argv[i]) == 0) v.place = &places[k], v.street |= places[k].street;
            if (v.place == NULL) {
                fprintf(stderr, "no place %s\n", argv[i]);
                return 1;
            }
        }
        else if (strcmp(argv[i], "--lod") == 0 && more) v.lod = atoi(argv[++i]);
        else if (strcmp(argv[i], "--door") == 0 && more) v.door_on = 1, v.door = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--cam") == 0 && more) v.has_cam = sscanf(argv[++i], "%f,%f,%f,%f,%f,%f", &v.cam[0], &v.cam[1], &v.cam[2], &v.cam[3], &v.cam[4], &v.cam[5]) == 6;
        else if (strcmp(argv[i], "--look") == 0 && more) v.looks = sscanf(argv[++i], "%f,%f,%f", &v.look[0], &v.look[1], &v.look[2]) == 3;
        else if (strcmp(argv[i], "--yaw") == 0 && more) v.yaw = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--sill") == 0) v.sill = 1;
        else if (strcmp(argv[i], "--thing") == 0 && more) {  // bowl, bubbly or churn
            const char* t = argv[++i];
            v.thing = strcmp(t, "bowl") == 0 ? BOWL : strcmp(t, "bubbly") == 0 ? BUBBLY : strcmp(t, "churn") == 0 ? CHURN : 0, v.who = -2;
            if (!v.thing) return fprintf(stderr, "no thing %s\n", t), 1;
        }
        else if (strcmp(argv[i], "--street") == 0) v.street = 1;
        else if (strcmp(argv[i], "--hat") == 0) v.hat = 1;
        else if (strcmp(argv[i], "--mate") == 0) v.mate = 1;
        else if (strcmp(argv[i], "--nopack") == 0) v.nopack = 1;
        else if (strcmp(argv[i], "--bench") == 0) do_bench = 1;
        else if (strcmp(argv[i], "--move") == 0 && more) {
            if ((v.m = find(argv[++i])) == NULL) {
                fprintf(stderr, "no move %s\n", argv[i]);
                return 1;
            }
        } else if (strcmp(argv[i], "--list") == 0) {
            for (int k = 0; k < MOVES; k++) printf("--move %s\n", moves[k].name);
            for (int k = 0; k < PLACES; k++) printf("--place %s\n", places[k].name);
            return 0;
        } else {
            fprintf(stderr, "castview [--who N] --move NAME | --place NAME [--t SEC] [--run N,DT] [--cam x,y,z,ax,ay,az] [--focal F] --shot out.ppm | --sheet DIR | --bench | --feet | --list\n");
            return 1;
        }
    }
    if (v.who == CAT && v.m->one != CAT) v.m = find("cat-sit");
    if (v.who == CAT) v.who = -1;  // its moves show nobody else
    if (v.who >= PEOPLE || v.who < -2) return 1;
    const int play = isnan(v.t);
    if (play) v.t = v.place != NULL ? v.place->t : v.m->t;
    run = run < 1 ? 1 : run > MAX_RUN ? MAX_RUN : run;
    size_t   size = 0;
    uint8_t* data = read_file("data/story/crew.bin", &size);
    if (data == NULL || crew_load(data, size) != 0) {
        fprintf(stderr, "data/story/crew.bin: %s\n", data ? crew_error() : "cannot read it");
        return 1;
    }
    if (stage_init() != 0 || make_textures() != 0) return 1;
    stage_set_clock(clock_us);
    stage_set_worker(worker_start, worker_join);
    make_place();
    dress();

    if (do_feet) {
        feet();
        return 0;
    }
    if (do_bench) {
        bench(v);
        return 0;
    }
    if (dir != NULL) return sheet(dir, v);
    if (shot != NULL) {
        for (int k = 0; k < run; k++) {
            picture(&v);
            strip_put(k, run);
            v.t += run_dt;
        }
        printf("%u triangles, %u pixels drawn\n", (unsigned)stage_triangles(), (unsigned)stage_pixels());
        return strip_write(shot, run);
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
    SDL_Window*   win = SDL_CreateWindow("the cast", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, DEMO_W * 2, DEMO_H * 2, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    SDL_Texture*  txt = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, DEMO_W, DEMO_H);
    const uint32_t start = SDL_GetTicks();
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e))
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) {
                SDL_Quit();
                return 0;
            }
        if (play) v.t = (v.place != NULL ? v.place->t : 0) + (SDL_GetTicks() - start) / 1000.0f;
        picture(&v);
        SDL_UpdateTexture(txt, NULL, fb, DEMO_W * 2);
        SDL_RenderCopy(ren, txt, NULL, NULL);
        SDL_RenderPresent(ren);
    }
}
