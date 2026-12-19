// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Loads set.bin (tools/space/pack.py has the layout) and says each frame
// which of its chunks the eye can see: those of the zone it is in, and what
// shows of the others through the openings between.

#include "set.h"

#include <math.h>
#include <string.h>

#include "places.h"

#define MAX_CHUNK 96
enum { SET_ROOF = 16 };  // pack.py has the other bits of a chunk's group: the SET_STREET of set.h and so on

static struct {
    stage_tex_t   tex[SET_TEXTURES];
    stage_chunk_t chunk[MAX_CHUNK];
    uint8_t       group[MAX_CHUNK], bar[MAX_CHUNK];
    stage_chunk_t shown[MAX_CHUNK];
    int           ntex, nchunk, nbulb, nlantern, hue, ready;
    const float (*bulb)[4];
    const float (*lantern)[3];
} T;

// An opening in the wall between a zone and the next
enum { ZONES = 4 };
typedef struct {
    int   axis;          // the wall stands across this one: 0: x, 2: z
    float near, far;     // its face to the zone before, its face to the zone after; `far` may be the lesser
    float a0, a1, high;  // the opening along the wall; from the floor up
} portal_t;
static portal_t portals[ZONES - 1];

// What the eye sees of each zone
enum { CORNERS = 12 };
typedef struct {
    int   seen;  // can anything of it be seen
    int   n;     // planes: 0 in the eye's own zone
    float plane[CORNERS][3];  // through the eye, of length 1, inwards
} view_t;
static struct {
    float  eye[3];
    int    open, ready;
    view_t zone[ZONES];
} V;

static const char* error = "";
static int         fail(const char* why) {
    error = why;
    return -1;
}
const char* set_error(void) {
    return error;
}
int set_ready(void) {
    return T.ready;
}

static float minf(float a, float b) {  // fminf is a call into the library on the badge
    return a < b ? a : b;
}
static float maxf(float a, float b) {
    return a > b ? a : b;
}

static uint32_t u32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int load_textures(stage_tex_t* out, int n, const uint8_t* b, const uint8_t* p, size_t size) {
    for (int i = 0; i < n; i++, p += 40) {
        stage_tex_t* t = &out[i];
        memset(t, 0, sizeof(*t));
        t->w = (uint16_t)u32(p), t->h = (uint16_t)u32(p + 4), t->levels = (uint8_t)u32(p + 8);
        const uint32_t bytes = u32(p + 12) / 8;
        if (t->levels > STAGE_LEVELS) return fail("too many levels");
        if (t->w == 0 || (t->w & (t->w - 1)) != 0) return fail("a texture's width is not a power of two");
        for (int l = 0; l < t->levels; l++) {
            const uint32_t at = u32(p + 16 + l * 4);
            if (at != 0 && at + (size_t)(t->w >> l) * (t->h >> l) * bytes > size) return fail("a texture is cut off");
            t->level[l] = at ? b + at : NULL;
            if (!at) t->first = (uint8_t)(l + 1);
        }
    }
    return 0;
}

int set_load(uint8_t* b, size_t size) {
    memset(&T, 0, sizeof(T));
    V.ready = 0;
    if (size < 24 || memcmp(b, "PCS3", 4) != 0) return fail("not a PCS3 file");
    T.ntex = (int)u32(b + 4), T.nchunk = (int)u32(b + 8), T.nbulb = (int)u32(b + 16), T.nlantern = (int)u32(b + 20);
    const uint32_t ncard = u32(b + 12);
    if (T.ntex != SET_TEXTURES) return fail("not the textures of this set");
    if ((unsigned)T.nchunk > MAX_CHUNK || ncard > 4096 || (unsigned)T.nbulb > SET_BULBS || (unsigned)T.nlantern > SET_LANTERNS) return fail("too many parts");
    const uint8_t* p = b + 24;
    if (24 + (size_t)T.ntex * 40 + (size_t)T.nchunk * 48 + (size_t)ncard * 64 + (size_t)T.nbulb * 16 + (size_t)T.nlantern * 12 + (ZONES - 1) * 24 > size) return fail("cut off");
    if (load_textures(T.tex, T.ntex, b, p, size) != 0) return -1;
    p += T.ntex * 40;
    for (int i = 0; i < T.nchunk; i++, p += 48) {
        stage_chunk_t* c = &T.chunk[i];
        const uint32_t v = u32(p), t = u32(p + 4), nv = u32(p + 8), nt = u32(p + 12), tex = u32(p + 16), flags = u32(p + 24);
        if (v + (size_t)nv * 20 > size || t + (size_t)nt * 6 > size || tex >= (uint32_t)T.ntex) return fail("a chunk is cut off");
        if (nv > STAGE_VERTS) return fail("a chunk has too many vertices");
        c->verts = (const float*)(b + v), c->quads = (const uint16_t*)(b + t);
        c->nv = (uint16_t)nv, c->nt = (uint16_t)nt, c->tex = &T.tex[tex];
        c->mode = (uint8_t)u32(p + 20), c->two_sided = (uint8_t)(flags & 1);
        T.group[i] = (uint8_t)(flags >> 8), T.bar[i] = tex >= SET_TEX_BAR && tex <= SET_TEX_BAR_2;
        c->nq = (uint16_t)stage_pair((uint16_t*)(b + t), (int)nt, (const float (*)[5])(b + v), 0.03f, 1.0f);
        c->nt = (uint16_t)(nt - c->nq * 2u);
        memcpy(&c->density, p + 28, 4);
        memcpy(c->sphere, p + 32, 16);
    }
    p += ncard * 64;  // no cards in this set
    T.bulb = (const float (*)[4])p, p += T.nbulb * 16;
    T.lantern = (const float (*)[3])p, p += T.nlantern * 12;
    for (int i = 0; i < ZONES - 1; i++, p += 24) {  // pack.py has them from places.py
        float q[6];
        memcpy(q, p, sizeof(q));
        portals[i] = (portal_t){(int)q[0], q[1], q[2], q[3], q[4], q[5]};
    }
    T.ready   = 1;
    return 0;
}

int set_bulbs(const float (**bulbs)[4]) {
    *bulbs = T.bulb;
    return T.nbulb;
}
int set_lanterns(const float (**lanterns)[3]) {
    *lanterns = T.lantern;
    return T.nlantern;
}
void set_bar_hue(int n) {
    T.hue = ((n % SET_HUES) + SET_HUES) % SET_HUES;
}

// ---------------------------------------------------------------- the openings
// The zones stand in a row: the street, the hall, the bar's room, the desk
// room. Between two of them is one opening in a wall: a box, its sides and top
// at [0] and [1], its ends on the two faces of the wall. What lies in another
// zone is seen only through every opening between: inside the pyramid from
// the eye through what the nearer ones leave free of this one.

// In which zones a place is: its own, and two in an opening
int set_zones(const float p[3]) {
    const float slack = 0.02f;
    for (int i = 0; i < ZONES - 1; i++) {
        const portal_t* o = &portals[i];
        const float     d = p[o->axis], a = p[2 - o->axis], lo = minf(o->near, o->far), hi = maxf(o->near, o->far);
        if (d > lo - slack && d < hi + slack && a > o->a0 && a < o->a1 && p[1] < o->high) return 3 << i;
    }
    if (p[2] < P_HALL_Z0 * 0.5f || p[2] > P_BUILDING_Z1 || p[0] < P_BUILDING_X0 || p[0] > P_BUILDING_X1) return SET_STREET;
    if (p[0] < (P_DESK_ROOM_X1 + P_ROOM_X0) * 0.5f) return SET_DESK_ROOM;
    if (p[2] < (P_HALL_Z1 + P_ROOM_Z0) * 0.5f && p[0] > (P_HALL_X0 + P_ROOM_WEST_X1) * 0.5f) return SET_HALL;
    return SET_BAR_ROOM;
}

static void face_of(const portal_t* o, float d, float q[4][3]) {
    for (int i = 0; i < 4; i++) {
        q[i][o->axis]     = d;
        q[i][2 - o->axis] = (i == 1 || i == 2) ? o->a1 : o->a0;
        q[i][1]           = i >= 2 ? o->high : 0;
    }
}

// The planes from the eye through the sides of a polygon; returns how many
static int planes_of(const float eye[3], const float (*q)[3], int n, float (*out)[3]) {
    float mid[3] = {0, 0, 0};
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 3; k++) mid[k] += (q[i][k] - eye[k]) / (float)n;
    int m = 0;
    for (int i = 0; i < n; i++) {
        const float *a = q[i], *b = q[(i + 1) % n];
        const float  u[3] = {a[0] - eye[0], a[1] - eye[1], a[2] - eye[2]}, v[3] = {b[0] - eye[0], b[1] - eye[1], b[2] - eye[2]};
        const float  c[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        float        len  = sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
        if (len < 1e-7f) continue;
        if (c[0] * mid[0] + c[1] * mid[1] + c[2] * mid[2] < 0) len = -len;
        for (int k = 0; k < 3; k++) out[m][k] = c[k] / len;
        m++;
    }
    return m;
}

// Cuts a polygon to the inside of planes through the eye; returns its corners, 0: nothing is left
static int clip(const float eye[3], float (*q)[3], int n, const float (*plane)[3], int planes) {
    for (int p = 0; p < planes && n > 0; p++) {
        float out[CORNERS][3], d[CORNERS];
        int   m = 0;
        for (int i = 0; i < n; i++) d[i] = plane[p][0] * (q[i][0] - eye[0]) + plane[p][1] * (q[i][1] - eye[1]) + plane[p][2] * (q[i][2] - eye[2]);
        for (int i = 0; i < n && m < CORNERS - 1; i++) {
            const int j = (i + 1) % n;
            if (d[i] >= 0) memcpy(out[m++], q[i], sizeof(out[0]));
            if ((d[i] >= 0) != (d[j] >= 0)) {
                const float t = d[i] / (d[i] - d[j]);
                for (int k = 0; k < 3; k++) out[m][k] = q[i][k] + (q[j][k] - q[i][k]) * t;
                m++;
            }
        }
        n = m < 3 ? 0 : m;
        memcpy(q, out, (size_t)n * sizeof(out[0]));
    }
    return n;
}

// From zone `from` on to the next one (way 1) or the one before (way -1), and so on
static void look_on(int from, int way) {
    for (int z = from; z + way >= 0 && z + way < ZONES; z += way) {
        const portal_t* o    = &portals[way > 0 ? z : z - 1];
        const float     here = way > 0 ? o->near : o->far, there = way > 0 ? o->far : o->near;
        view_t*         to   = &V.zone[z + way];
        if (o == &portals[0] && !V.open) return;
        if ((V.eye[o->axis] - here) * (there - here) >= 0) return;  // the eye does not stand before this wall
        float q[CORNERS][3], far[4][3], plane[4][3];
        face_of(o, here, q);
        face_of(o, there, far);
        int n = clip(V.eye, q, 4, (const float (*)[3])V.zone[z].plane, V.zone[z].n);
        n     = clip(V.eye, q, n, (const float (*)[3])plane, planes_of(V.eye, (const float (*)[3])far, 4, plane));
        if (n == 0) return;
        to->seen = 1, to->n = planes_of(V.eye, (const float (*)[3])q, n, to->plane);
    }
}

static void look_from(const float eye[3], int what) {
    const int open = (what & SET_DOOR_OPEN) != 0;
    if (V.ready && V.open == open && memcmp(V.eye, eye, sizeof(V.eye)) == 0) return;
    memset(&V, 0, sizeof(V));
    memcpy(V.eye, eye, sizeof(V.eye));
    V.open = open, V.ready = 1;
    const int in = set_zones(eye);
    int       lo = ZONES, hi = 0;
    for (int z = 0; z < ZONES; z++)
        if (in >> z & 1) V.zone[z].seen = 1, lo = z < lo ? z : lo, hi = z;
    look_on(hi, 1);
    look_on(lo, -1);
}

static int sees(int zones, const float c[3], float r) {
    for (int z = 0; z < ZONES; z++) {
        const view_t* v = &V.zone[z];
        if (!(zones >> z & 1) || !v->seen) continue;
        int i = 0;
        while (i < v->n && v->plane[i][0] * (c[0] - V.eye[0]) + v->plane[i][1] * (c[1] - V.eye[1]) + v->plane[i][2] * (c[2] - V.eye[2]) >= -r) i++;
        if (i == v->n) return 1;
    }
    return 0;
}

int set_sees(const float eye[3], const float c[3], float r, int what) {
    if (what & SET_ALL) return 1;
    look_from(eye, what);
    int zones = set_zones(c);
    for (int i = 0; i < ZONES - 1; i++) {  // near an opening a part of it may be in the other zone
        const portal_t* o = &portals[i];
        const float     d = c[o->axis], a = c[2 - o->axis], lo = minf(o->near, o->far), hi = maxf(o->near, o->far);
        if (d + r > lo && d - r < hi && a + r > o->a0 && a - r < o->a1) zones |= 3 << i;
    }
    return sees(zones, c, r);
}

int set_through_door(const float eye[3], const float c[3], float r) {
    return set_sees(eye, c, r, SET_DOOR_OPEN);
}

void set_show(stage_set_t* s, const float eye[3], int what) {
    int n = 0;
    look_from(eye, what);
    for (int i = 0; i < T.nchunk; i++) {
        const stage_chunk_t* c = &T.chunk[i];
        const int            g = T.group[i];
        if ((g & SET_ROOF) && (what & SET_NO_ROOF)) continue;
        // the sky comes along with the eye: any of it may be in the doorway
        if (!(what & SET_ALL) && !(c->mode == STAGE_SKY ? V.zone[0].seen : sees(g, c->sphere, c->sphere[3]))) continue;
        T.shown[n] = *c;
        if (T.bar[i]) T.shown[n].tex = &T.tex[SET_TEX_BAR + T.hue];
        n++;
    }
    s->chunks = T.shown, s->nchunks = n;
    s->tex = T.tex, s->ntex = T.ntex;
    s->card_tex = T.tex, s->cards = NULL, s->ncards = 0;
}
