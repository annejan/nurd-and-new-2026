// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Loads set.bin (tools/space/pack.py has the layout) and says each frame
// which of its chunks the eye can see: those of the zone it is in, and what
// shows of the others through the openings between. At its end: the pictures
// on the screens, which move.

#include "set.h"

#include <math.h>
#include <string.h>

#include "fastmath.h"
#include "places.h"
#include "story_song.h"

#define MAX_CHUNK 96
enum { SET_ROOF = 16 };  // pack.py has the other bits of a chunk's group: the SET_STREET of set.h and so on

// A screen that moves: its rectangle in its texture, its place. pack.py: screen_places()
enum { SCREENS = 7, SCREEN_W = 64, SCREEN_H = 40, SCREEN_LEVELS = 4, NOT_DRAWN = -0x7fffffff };
typedef struct {
    int   kind, x, y, step;  // step: what is drawn in it now
    float mid[3], face[3];
} screen_t;

static struct {
    stage_tex_t   tex[SET_TEXTURES];
    stage_chunk_t chunk[MAX_CHUNK];
    uint8_t       group[MAX_CHUNK], bar[MAX_CHUNK];
    stage_chunk_t shown[MAX_CHUNK];
    int           ntex, nchunk, nbulb, nlantern, hue, ready;
    const float (*bulb)[4];
    const float (*lantern)[3];
    screen_t screen[SCREENS];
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
    if (24 + (size_t)T.ntex * 40 + (size_t)T.nchunk * 48 + (size_t)ncard * 64 + (size_t)T.nbulb * 16 + (size_t)T.nlantern * 12 + (ZONES - 1) * 24 + 4 + SCREENS * 44 > size) return fail("cut off");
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
    const stage_tex_t* on = &T.tex[SET_TEX_SCREENS];
    if (u32(p) != SCREENS || on->levels != SCREEN_LEVELS || on->first != 0) return fail("not the screens of this set");
    p += 4;
    for (int i = 0; i < SCREENS; i++, p += 44) {
        screen_t* q = &T.screen[i];
        q->kind = (int)u32(p), q->x = (int)u32(p + 4), q->y = (int)u32(p + 8), q->step = NOT_DRAWN;
        if ((unsigned)q->kind >= SCREENS || u32(p + 12) != SCREEN_W || u32(p + 16) != SCREEN_H || q->x < 0 || q->x > on->w - SCREEN_W || q->y < 0 || q->y > on->h - SCREEN_H)
            return fail("a screen is not in its texture");
        memcpy(q->mid, p + 20, 12), memcpy(q->face, p + 32, 12);
    }
    T.ready = 1;
    set_screens(0, NULL, SET_ALL);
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

// ---------------------------------------------------------------- the screens
// Each picture is drawn small and flat with the colours below, a byte a texel,
// then written as texels into the screen's rectangle, with its smaller levels.
// Lines of text stand on even rows and are two high: the next level keeps them
// apart. A dark edge all round: the levels take in a neighbour's edge there.

#define LIT(r, g, b) ((uint32_t)(b) | (uint32_t)(r) << 11 | (uint32_t)(g) << 21)  // the base light only: 31, 63, 31 at most
#define LIT_ALL      LIT(31, 63, 31)
#define LIT_HALF     LIT(2, 2, 2)  // to round a sum of four
#define GLASS        (2u << 5 | 2u << 16 | 2u << 27)  // what a dark screen gives back of the party's light
enum {
    I_EDGE, I_BLACK, I_GREEN, I_GREEN_DIM, I_GREY, I_GREY_LINE, I_GREY_DIM, I_WHITE, I_WHITE_DIM, I_ORANGE, I_ORANGE_DIM, I_BLUE, I_BLUE_DIM, I_LIME, I_LIME_DIM,
    I_PINK, I_PINK_DIM, I_TEAL, I_TEAL_LINE, I_YELLOW, I_CYAN, I_NAVY, I_RED, I_SKY, I_HILL, I_STAR, I_GROUND, I_GROUND2, I_WOOD, I_WOOD_DARK, I_AMBER, I_PURPLE, I_COLOURS
};
static const uint32_t ink_of[I_COLOURS] = {
    [I_EDGE] = LIT(1, 3, 2),        [I_BLACK] = LIT(1, 6, 3),       [I_GREEN] = LIT(12, 62, 14),     [I_GREEN_DIM] = LIT(5, 36, 8),   [I_GREY] = LIT(6, 13, 8),
    [I_GREY_LINE] = LIT(9, 20, 12), [I_GREY_DIM] = LIT(13, 27, 14), [I_WHITE] = LIT(30, 61, 31),     [I_WHITE_DIM] = LIT(19, 39, 20), [I_ORANGE] = LIT(31, 40, 12),
    [I_ORANGE_DIM] = LIT(21, 26, 8), [I_BLUE] = LIT(14, 50, 31),    [I_BLUE_DIM] = LIT(8, 31, 22),   [I_LIME] = LIT(22, 62, 15),      [I_LIME_DIM] = LIT(13, 40, 9),
    [I_PINK] = LIT(31, 34, 31),     [I_PINK_DIM] = LIT(20, 21, 21), [I_TEAL] = LIT(1, 11, 7),        [I_TEAL_LINE] = LIT(4, 25, 13),  [I_YELLOW] = LIT(31, 60, 8),
    [I_CYAN] = LIT(9, 60, 31),      [I_NAVY] = LIT(2, 7, 11),       [I_RED] = LIT(31, 17, 9),        [I_SKY] = LIT(4, 5, 14),         [I_HILL] = LIT(10, 12, 21),
    [I_STAR] = LIT(20, 42, 27),     [I_GROUND] = LIT(6, 44, 22),    [I_GROUND2] = LIT(3, 25, 15),    [I_WOOD] = LIT(28, 40, 10),      [I_WOOD_DARK] = LIT(16, 20, 5),
    [I_AMBER] = LIT(31, 30, 3),     [I_PURPLE] = LIT(19, 18, 31),
};
static uint8_t ink[SCREEN_H][SCREEN_W];

static uint32_t dice(uint32_t n) {  // any number from a number
    n *= 0x9E3779B1u, n ^= n >> 15, n *= 0x85EBCA77u;
    return n ^ n >> 13;
}

// Cut to the inside of the dark edge
static void box(int x, int y, int w, int h, int c) {
    int x1 = x + w, y1 = y + h;
    if (x < 1) x = 1;
    if (y < 1) y = 1;
    if (x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
    if (y1 > SCREEN_H - 1) y1 = SCREEN_H - 1;
    if (x >= x1) return;
    for (; y < y1; y++) memset(&ink[y][x], c, (size_t)(x1 - x));
}

// `size`: texels a dot of the digits' 3 x 5; x: the right end
static void number(int n, int digits, int x, int y, int size, int c) {
    static const uint8_t font[10][5] = {{7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 3, 1, 7}, {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 2, 2}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}};
    for (int i = 0; i < digits || n > 0; i++, n /= 10)
        for (int k = 0; k < 15; k++)
            if (font[n % 10][k / 3] >> (2 - k % 3) & 1) box(x - size * (3 + i * 4 - k % 3), y + k / 3 * size, size, size, c);
}

// One line of something written, from its number: words with lighter and darker
// letters, from x on and to `end` at most. Returns where it ends.
static int written(uint32_t line, int x, int y, int end, const uint8_t (*colour)[2], int colours) {
    uint32_t d = dice(line);
    int      n = 2 + (int)(d & 3);
    while (n-- > 0 && x < end) {
        d                 = dice(d + 1);
        int            w  = 4 + (int)(d >> 4 & 14);
        uint32_t       l  = d ^ d >> 7;
        const uint8_t* c  = colour[(d >> 24) % (unsigned)colours];
        if (x + w > end) w = end - x;
        for (int i = 0; i < w; i++, l = l >> 2 | l << 30) ink[y][x + i] = c[(l & 3) == 0], ink[y + 1][x + i] = c[(l & 5) == 1];
        x += w + 2;
    }
    return x;
}
static int indent(int line) {
    static const uint8_t deep[8] = {0, 1, 2, 2, 3, 2, 1, 1};
    return deep[line & 7] * 4;
}

static void draw_hacker(int n) {  // green on black: a line is typed, then all go up
    static const uint8_t green[4][2] = {{I_GREEN, I_GREEN_DIM}, {I_GREEN, I_GREEN_DIM}, {I_GREEN, I_GREEN_DIM}, {I_LIME, I_GREEN_DIM}};
    const int            line = n / 20, k = n % 20;
    box(0, 0, SCREEN_W, SCREEN_H, I_BLACK);
    for (int i = 0; i < 9; i++) {
        const int id = line + i, x = 3 + indent(id), y = 2 + i * 4;
        int       at = x;
        if (i < 8) written((uint32_t)id, x, y, 60, green, 4);
        else {
            at = written((uint32_t)id, x, y, x + k * 3 < 60 ? x + k * 3 : 60, green, 4);
            if (k & 2 || k < 12) box(at, y - 1, 2, 3, I_WHITE);
        }
    }
}

static void draw_code(int n) {  // an editor: some lines are typed, then it scrolls on through the file
    static const uint8_t colour[5][2] = {{I_ORANGE, I_ORANGE_DIM}, {I_BLUE, I_BLUE_DIM}, {I_WHITE, I_WHITE_DIM}, {I_LIME, I_LIME_DIM}, {I_PINK, I_PINK_DIM}};
    const int            lap = n / 72, k = n % 72, typing = k < 54, step = k % 18;
    const int            top = 100 + lap * 21 + (typing ? k / 18 : k - 51);
    box(0, 0, SCREEN_W, SCREEN_H, I_GREY);
    if (typing) box(1, 17, SCREEN_W, 4, I_GREY_LINE);
    for (int i = 0; i < 9; i++) {
        const int id = top + i, y = 2 + i * 4, now = typing && i == 4, x = 10 + indent(id);
        box(3 + (id % 10 == 0), y, 4, 2, now ? I_WHITE : I_GREY_DIM);  // the line's number
        const int at = written((uint32_t)id, x, y, now && x + step * 4 < 59 ? x + step * 4 : 59, colour, 5);
        if (now) box(at, y - 1, 2, 4, I_WHITE);
    }
    box(60, 3 + top % 24, 2, 9, I_GREY_DIM);  // where it is in the file
}

static void draw_terminal(int n) {  // lines of a long job, and how far it is
    static const uint8_t grey[2][2] = {{I_WHITE_DIM, I_GREY_DIM}, {I_BLUE_DIM, I_GREY_DIM}};
    const int            k = n % 64, done = k >= 52, line = n / 4;
    int                  part = k * 2 - (k > 20 && k < 30 ? (k - 20) * 2 : k >= 30 && k < 40 ? 40 - k + 10 : 0);  // it hangs a while, as they do
    if (part > 100 || done) part = 100;
    box(0, 0, SCREEN_W, SCREEN_H, I_BLACK);
    for (int i = 0; i < 5; i++) {
        const int id = line + i, bad = dice((uint32_t)id) % 9 == 0;
        box(3, 2 + i * 4, 6, 2, bad ? I_RED : I_GREEN);
        written((uint32_t)id + 500, 12, 2 + i * 4, 58, grey, 2);
    }
    box(3, 24, 58, 8, I_WHITE_DIM);
    box(4, 25, 56, 6, I_BLACK);
    box(5, 26, part * 54 / 100, 4, done ? I_LIME : I_CYAN);
    number(part, 1, 61, 33, 1, I_WHITE);
    if (!done || k & 2) box(3, 34, 2 + 2 * (k % 16), 2, done ? I_GREEN : I_GREY_DIM);
}

static void draw_scope(float t, float beat) {
    box(0, 0, SCREEN_W, SCREEN_H, I_TEAL);
    for (int x = 8; x < SCREEN_W - 1; x += 12) box(x, 1, 1, SCREEN_H, I_TEAL_LINE);
    for (int y = 8; y < SCREEN_H - 1; y += 12) box(1, y, SCREEN_W, 1, I_TEAL_LINE);
    for (int x = 1; x < SCREEN_W - 1; x++) ink[((x + (int)(t * 12)) >> 3 & 1) ? 30 : 35][x] = ink[((x + (int)(t * 12)) >> 3 & 1) ? 31 : 36][x] = I_CYAN;
    const float kick = fast_exp(-(beat - floorf(beat)) * 2.0f), high = 5 + 7 * kick;  // the wave is loud on the beat
    int         was = -1;
    for (int x = 1; x < SCREEN_W - 1; x++) {
        const float u = (float)(x - 32) * (1 / 32.0f);
        const int   y = (int)(15.5f - high * fast_turn(x * 0.052f - t * 0.9f) * (1 - 0.6f * u * u) - 2.5f * kick * fast_turn(x * 0.21f + t * 2.3f));
        const int   a = was < 0 ? y : was < y ? was + 1 : y, b = was < 0 ? y : was > y ? was - 1 : y;
        box(x, a, 1, b - a + 2, I_YELLOW);
        was = y;
    }
}

static void line_to(int x0, int y0, int x1, int y1, int c) {  // 24.8, two texels thick
    const int dx = x1 - x0, dy = y1 - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    const int n = (ax > ay ? ax : ay) / 256 + 1, sx = dx / n, sy = dy / n;
    for (int i = 0; i <= n; i++, x0 += sx, y0 += sy) {
        const int x = x0 >> 8, y = y0 >> 8;
        if (x < 1 || y < 1 || x > SCREEN_W - 3 || y > SCREEN_H - 3) continue;
        ink[y][x] = ink[y][x + 1] = ink[y + 1][x] = (uint8_t)c;
    }
}
static void draw_cube(float t) {
    const float ca = fast_cos(t * 1.3f), sa = fast_sin(t * 1.3f), cb = fast_cos(t * 0.8f), sb = fast_sin(t * 0.8f);
    int         at[8][3];
    box(0, 0, SCREEN_W, SCREEN_H, I_NAVY);
    for (int i = 0; i < 8; i++) {
        const float x = i & 1 ? 1 : -1, y = i & 2 ? 1 : -1, z = i & 4 ? 1 : -1;
        const float u = x * ca - z * sa, w = x * sa + z * ca, v = y * cb - w * sb, d = y * sb + w * cb, k = 256 * 44.0f / (4.0f + d);
        at[i][0] = (int)(31.5f * 256 + u * k), at[i][1] = (int)(19.5f * 256 + v * k), at[i][2] = d > 0;
    }
    for (int far = 1; far >= 0; far--)  // the far edges first, darker
        for (int i = 0; i < 8; i++)
            for (int b = 1; b < 8; b <<= 1)
                if (!(i & b) && (at[i][2] && at[i | b][2]) == far) line_to(at[i][0], at[i][1], at[i | b][0], at[i | b][1], far ? I_PURPLE : b == 2 ? I_PINK : I_CYAN);
}

static void draw_nurd(float beat) {  // one letter after the other jumps
    static const uint8_t letter[4][7] = {{33, 49, 57, 45, 39, 35, 33}, {33, 33, 33, 33, 33, 33, 30}, {62, 33, 33, 62, 36, 34, 33}, {62, 33, 33, 33, 33, 33, 62}};
    static const uint8_t colour[6] = {I_YELLOW, I_PINK, I_CYAN, I_LIME, I_ORANGE, I_WHITE};
    const int            bar = (int)floorf(beat * 0.25f);
    box(0, 0, SCREEN_W, SCREEN_H, I_NAVY);
    box(1, 34, SCREEN_W, 2, I_PURPLE);
    for (int i = 0; i < 4; i++) {
        const float u = beat * 0.5f - i * 0.125f, f = u - floorf(u);
        const int   up = (int)(10.9f * 4 * f * (1 - f)), x = 2 + i * 16, c = colour[((bar + i) % 6 + 6) % 6];
        box(x + 2, 34, 8, 2, up < 5 ? I_BLACK : I_NAVY);  // its shadow
        for (int j = 0; j < 7; j++)  // 13 x 21, strokes of three texels
            for (int k = 0; k < 6; k++)
                if (letter[i][j] >> (5 - k) & 1) box(x + k * 2, 12 - up + j * 3, 3, 3, c);
    }
}

// The arcade machine's game, our own: a bottle runs along a road, jumps over
// crates, one or two high, and catches the caps. Everything follows from how far
// the bottle has come.
enum { GAME_STEP = 3, GAME_FAR = 48, GAME_ME = 15, GAME_FLOOR = 33 };
static int crate_at(int i) {
    return i * GAME_FAR + (int)(dice((uint32_t)i) >> 8 & 7);
}
static int crates_high(int i) {
    return dice((uint32_t)i + 77) % 3 == 0 ? 2 : 1;
}
static void cap(int x, int y, int n) {
    if (n & 2) box(x - 2, y - 2, 4, 4, I_YELLOW), box(x - 1, y - 1, 2, 2, I_AMBER);
    else box(x - 1, y - 2, 2, 4, I_YELLOW);
}
static void draw_game(int n) {
    const int way = n * GAME_STEP, here = way / GAME_FAR;
    box(0, 0, SCREEN_W, SCREEN_H, I_SKY);
    for (int i = 0; i < 9; i++) {
        const uint32_t d = dice((uint32_t)i + 9);
        ink[2 + (d >> 8) % 20][1 + (d % 62 + 62 * 64 - (unsigned)(n / 4) % 62) % 62] = I_STAR;
    }
    for (int i = 0, far = way / 4; i < 9; i++) {  // houses, far away
        const int id = far / 8 + i, high = 4 + (int)(dice((uint32_t)id + 31) & 7);
        box(i * 8 - far % 8, GAME_FLOOR - high, 8, high, I_HILL);
    }
    box(1, GAME_FLOOR, SCREEN_W, SCREEN_H, I_GROUND2);
    box(1, GAME_FLOOR, SCREEN_W, 1, I_GROUND);
    for (int x = -(way % 12); x < SCREEN_W; x += 12) box(x, GAME_FLOOR + 3, 6, 2, I_GROUND);

    int jump = 0, caps = 0, over = 0, won = 0;
    for (int i = here > 0 ? here - 1 : 0; i <= here + 2; i++) {
        const int at = crate_at(i), d = at - way, x = GAME_ME + d, high = crates_high(i), top = high == 2 ? 18 : 13;
        if (i > 0 && d > -16 && d < 16) jump = top * (256 - d * d) / 256;
        if (i == 0) continue;  // the first one comes a little later
        for (int k = 0; k < high; k++) {
            const int y = GAME_FLOOR - 7 * (k + 1);
            box(x - 4, y, 8, 7, I_WOOD_DARK), box(x - 3, y + 1, 6, 2, I_WOOD), box(x - 3, y + 4, 6, 2, I_WOOD);
        }
        if (d > 0) cap(x, GAME_FLOOR - top - 5, n + i);
        for (int k = 0; k < 2; k++)
            if (d + 20 + k * 8 > 0) cap(x + 20 + k * 8, GAME_FLOOR - 5, n + i + k);
        if (d <= 0 && d > -9) won = 1;
        if ((d + 20 <= 0 && d + 20 > -6) || (d + 28 <= 0 && d + 28 > -6)) won = 1;
    }
    for (int i = here > 2 ? here - 2 : 1; i <= here; i++) {  // all before these are behind it
        const int d = crate_at(i) - way;
        over += d <= 0, caps += (d <= 0) + (d + 20 <= 0) + (d + 28 <= 0);
    }
    if (here > 3) over += here - 3, caps += 3 * (here - 3);
    const int y = GAME_FLOOR - jump, x = GAME_ME;  // the bottle: a cap, a neck, a body with a label
    box(x - 1, y - 11, 2, 1, I_WHITE);
    box(x - 1, y - 10, 2, 3, I_AMBER);
    box(x - 3, y - 7, 6, 7 - (jump == 0), I_AMBER);
    box(x - 3, y - 5, 6, 3, I_YELLOW);
    box(x - 1, y - 4, 2, 1, I_NAVY);
    if (jump == 0) box(x - 3 + (n & 1) * 4, y - 1, 2, 1, I_WHITE);  // it runs
    if (won) box(x + 5, y - 12, 1, 5, I_WHITE), box(x + 3, y - 10, 5, 1, I_WHITE);
    number(over * 50 + caps * 10, 4, 61, 2, 2, I_WHITE);
}

// The bytes as texels into the rectangle of `s`, level after level. The
// renderer takes one texel for a pixel where up to 1.74 go in a pixel: thin
// strokes fall apart then. So those of the wave, the letters and the cube are
// made softer to the sides
enum { SOFT_FROM = 3, SOFT_TO = 5 };
static void screen_out(const screen_t* s) {
    static uint32_t    half[SCREEN_H / 2][SCREEN_W / 2];
    const stage_tex_t* t = &T.tex[SET_TEX_SCREENS];
    for (int y = 0; y < SCREEN_H; y++) {
        uint32_t*      to = (uint32_t*)t->level[0] + (s->y + y) * t->w + s->x;
        uint32_t*      h  = half[y >> 1];
        const uint8_t* in = ink[y];
        uint32_t       soft[SCREEN_W];
        if (s->kind >= SOFT_FROM && s->kind <= SOFT_TO) {
            uint32_t was = LIT(1, 3, 2), here = was;
            for (int x = 0; x < SCREEN_W - 1; x++) {
                const uint32_t next = ink_of[in[x + 1]];
                soft[x] = (was + 2 * here + next + LIT_HALF) >> 2 & LIT_ALL, was = here, here = next;
            }
            soft[SCREEN_W - 1] = here;
        } else
            for (int x = 0; x < SCREEN_W; x++) soft[x] = ink_of[in[x]];
        for (int x = 0; x < SCREEN_W; x += 2) {
            const uint32_t a = soft[x], b = soft[x + 1];
            to[x] = a | GLASS, to[x + 1] = b | GLASS;
            h[x >> 1] = y & 1 ? (h[x >> 1] + a + b + LIT_HALF) >> 2 & LIT_ALL : a + b;
        }
    }
    for (int l = 1; l < SCREEN_LEVELS; l++) {
        const int w = SCREEN_W >> l, high = SCREEN_H >> l;
        for (int y = 0; y < high; y++) {
            uint32_t* to = (uint32_t*)t->level[l] + ((s->y >> l) + y) * (t->w >> l) + (s->x >> l);
            for (int x = 0; x < w; x++) to[x] = half[y][x] | GLASS;
        }
        for (int y = 0; y < high / 2; y++)
            for (int x = 0; x < w / 2; x++) half[y][x] = (half[2 * y][2 * x] + half[2 * y][2 * x + 1] + half[2 * y + 1][2 * x] + half[2 * y + 1][2 * x + 1] + LIT_HALF) >> 2 & LIT_ALL;
    }
}

int set_screens(float t, const float eye[3], int what) {
    // The desks' steps lie a third of a step apart: where three are seen at
    // once, as a rule one of them is drawn in a picture
    static const struct {
        float rate, phase;  // steps a second
    } pace[SCREENS] = {{10, 0}, {10, 0.333f}, {10, 0.667f}, {12, 0}, {10, 0.333f}, {10, 0.667f}, {12, 0.5f}};
    int drawn = 0;
    if (!T.ready) return 0;
    for (int i = 0; i < SCREENS; i++) {
        screen_t*   s    = &T.screen[i];
        const float rate = pace[s->kind].rate;
        int         step = (int)floorf(t * rate + pace[s->kind].phase);
        if (step < 0) step = 0;
        if (step == s->step) continue;
        if (eye != NULL && ((eye[0] - s->mid[0]) * s->face[0] + (eye[1] - s->mid[1]) * s->face[1] + (eye[2] - s->mid[2]) * s->face[2] <= 0 || !set_sees(eye, s->mid, 0.4f, what))) continue;
        const float at = ((float)step - pace[s->kind].phase) / rate;  // the same for every t of this step
        memset(ink, I_EDGE, sizeof(ink));
        switch (s->kind) {
            case 0: draw_code(step); break;
            case 1: draw_terminal(step); break;
            case 2: draw_hacker(step); break;
            case 3: draw_scope(at, song_beat(at)); break;
            case 4: draw_nurd(song_beat(at)); break;
            case 5: draw_cube(at); break;
            default: draw_game(step); break;
        }
        screen_out(s);
        s->step = step, drawn++;
    }
    return drawn;
}
