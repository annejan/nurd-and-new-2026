// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The story of the invitation: who is where and does what, the cameras, the
// light on the beat, the fireworks, the words. What stands still comes from
// set.bin (src/set.c), who moves from crew.bin (src/crew.c, src/moves.c).
//
// The film is a list of shots, shots[] below. Each has a camera, a light and
// a function that puts the people there. All of it depends on the time only:
// any picture can be drawn without the one before it.

#include "story.h"

#include "fastmath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arcade.h"
#include "crew.h"
#include "meter.h"
#include "moves.h"
#include "overlay.h"
#include "places.h"
#include "render.h"
#include "set.h"
#include "sfx_mix.h"
#include "stage.h"
#include "story_song.h"  // when the song does what: T_..., and its words
// SLOW_RAM: an array that the badge keeps in PSRAM, so internal RAM stays free for the USB host
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#include "esp_attr.h"
#define SLOW_RAM EXT_RAM_BSS_ATTR
#else
#define SLOW_RAM
#endif

#define PI 3.14159265f
#define B(n) (SONG_T0 + (n) * BAR)  // when bar n begins
#define BEAT (BAR / 4)

static char        error[96];
const char* story_error(void) {
    return error;
}
static int fail(const char* why) {
    snprintf(error, sizeof(error), "%s", why);
    return -1;
}

// ---------------------------------------------------------------- small maths

static float maxf(float a, float b) {  // fmaxf is a call into the library
    return a > b ? a : b;
}
static float minf(float a, float b) {
    return a < b ? a : b;
}
static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}
static float smooth(float a, float b, float x) {
    const float t = clampf((x - a) / (b - a), 0, 1);
    return t * t * (3 - 2 * t);
}
static float mixf(float a, float b, float t) {
    return a + (b - a) * t;
}
static float frand(uint32_t i, uint32_t salt) {
    uint32_t h = i * 2654435761u ^ salt * 2246822519u;
    h          = (h ^ (h >> 15)) * 2246822519u;
    return ((h ^ (h >> 13)) & 0xFFFF) / 65535.0f;
}
static uint16_t rgbf(float r, float g, float b) {
    r = clampf(r, 0, 1), g = clampf(g, 0, 1), b = clampf(b, 0, 1);
    return (uint16_t)((uint16_t)(r * 31 + 0.5f) << 11 | (uint16_t)(g * 63 + 0.5f) << 5 | (uint16_t)(b * 31 + 0.5f));
}
// The yaw of somebody at x, z who looks at tx, tz
static float facing(float x, float z, float tx, float tz) {
    return atan2f(tx - x, tz - z);
}

// ------------------------------------------------------------ what there is now

// Worked out once a picture, before anything is drawn
static struct {
    float t, b;     // seconds, beats
    float ft;       // the fireworks' own clock: t, but for the encore
    uint32_t t_ms_encore;
    float kick;     // 1 on the beat, then falls
    float fade;     // the whole picture
    float eye[3];
    int   what;     // for set_show and set_sees
    float door;     // 0 shut, 1 open
    float flash;    // the fireworks' light, 0 to 1
    float lamps;    // the bulbs on the wire
    int   party;    // the light goes with the beat
    int   outside;  // the eye is in the street
    float ahead[2];  // where it looks, on the ground: x, z
    float look[3], half_view;  // which way the eye looks, and half its view's width (radians)
} N;

// New Year's Eve the Dutch way: oliebollen on the bar, bubbly at midnight, and
// carbide. The film fires the churn once, on the last drop's downbeat; C in
// the encore or in the flight fires it again, on that one's clock
#define CARB_RELOAD 3.0f     // seconds before it can fire again
#define CARB_SHOWN  6.0f     // seconds the ball lies in the street: until the encore's camera is back with the crowd
#define T_CARB_FILM T_DROP2  // the film's shot (film_sounds sends SFX_CARBIDE then)
static struct {
    int      mode;  // 0 not fired, 1 in the encore, 2 in the flight
    uint32_t at;    // ms, on the clock of story_render
} carb;
static float carb_age = -1;  // seconds since the shot, in this picture; -1: none
static int   carb_here;      // the encore or the flight: the churn is there (the film has it from T_COUNT - 3)
static void  carbide(uint32_t t_ms);

// B in the encore: the one with the bubbly pops another one. pop_u: seconds
// from the pop, below 0 before it; far below: there is none
#define POP_NONE  (-99.0f)
#define POP_LEAD  1.7f  // seconds from the key to the pop: MOVE_POP_READY - 0.5
static uint32_t pop_at;  // ms, of the key; 0: none
static float    pop_u = POP_NONE;
// E near the cat, in the flight: it is petted
#define PET_S 5.5f
static uint32_t pet_at;  // ms; 0: not yet
static float    pet_age = -1;  // seconds, in this picture; -1: not petted now
// Who has a sparkler in this picture, and how well it burns
static struct {
    int   who;
    float k;
} sparkler[4];
static int nsparkler;

// The tour of the effects (T in the flight): what its step shows, seconds into it
enum { HOW_NONE, HOW_ALL, HOW_TILES, HOW_DEPTH, HOW_LAMPS, HOW_PARTY, HOW_PURR, HOW_NO_GLASS, HOW_MIRROR, HOW_GLASS, HOW_ME, HOW_BODY, HOW_DRY, HOW_PUDDLE, HOW_WET, HOW_STARS, HOW_YEAR, HOW_CARBIDE, HOW_HOUSE };
static int   how;
static float how_s;

static float door_at(float t) {  // how far the green door is open
    if (t < T_COUNT) return smooth(T_DOOR, T_DOOR + 1.3f, t) * (t < T_DROP);
    return 1;
}

// ---------------------------------------------------------------- the people

static const float bell_w[3] = {P_BELL}, hinge_w[2] = {P_DOOR_HINGE}, ring_w[2] = {P_RING}, knock_w[2] = {P_KNOCK}, board_w[3] = {P_BOARD}, zero[3];
#define DOOR_X      ((P_DOOR_X0 + P_DOOR_X1) * 0.5f)
#define DESK_DOOR_Z ((P_DESK_DOOR_Z0 + P_DESK_DOOR_Z1) * 0.5f)
#define SEAT_TO_DESK (P_DESK_X0 - p_seats[0][0])
#define STOOL_TO_BAR (P_BAR_EDGE0 - p_stools[0][1])
#define TEND_TO_BAR  (p_bartender[1] - P_BAR_EDGE1)
#define SOFA_EDGE    (P_SOFA_Z1 - p_sofa[2])

// Who was put there for this picture, in the order of crew_actors
static int put_who[CREW_COUNT], nput;
static void put(int who, float x, float y, float z, float yaw, const pose_t* p) {
    if (nput >= CREW_COUNT) return;
    put_who[nput++] = who;
    crew_add(who, x, y, z, yaw, p);
}

// The space's cat. It lies and sits where it likes and has no opinion on the new year
static void cat_at(float x, float y, float z, float yaw, pose_t* p, const float* look, float k) {
    if (look != NULL && k > 0) {
        float at[3];
        crew_local(x, y, z, yaw, look, at);
        move_cat_look(p, at, k);
    }
    put(CAT, x, y, z, yaw, p);
}
static void cat_on_sill(void);

static void churn_on_street(void);
static int leaf_there;
static void leaf(void) {  // the green door, as far open as it is now
    if (!leaf_there && N.outside) cat_on_sill();
    if (!leaf_there) churn_on_street();
    if (!leaf_there) put(DOOR, hinge_w[0], 0, hinge_w[1], DOOR_OPEN * N.door, NULL);
    leaf_there = 1;
}

static float speed_of(int who) {  // a step on each beat
    return move_speed(who, BPM / 60);
}

// The arms of one pose on another: to count while you walk
static void take_arms(pose_t* p, const pose_t* from, float k) {
    for (int i = B_ARM_L; i <= B_FORE_R; i++)
        for (int n = 0; n < 3; n++) p->j[i].a[n] = mixf(p->j[i].a[n], from->j[i].a[n], k);
}

// N_NEW's backpack goes from the back to a place on the floor. To be called
// right after N_NEW's crew_add: the pack stays a part of N_NEW.
static void pack_down(float k, const float to[3], float yaw) {
    stage_actor_t* const* all;
    const int             n = crew_actors(&all);
    if (n == 0 || k <= 0) return;
    stage_actor_t* a = all[n - 1];
    float          there[3];
    crew_local(a->pos[0], a->pos[1], a->pos[2], a->yaw, to, there);
    const float s = sinf(yaw - a->yaw), c = cosf(yaw - a->yaw);
    const float R[3][3] = {{c, 0, s}, {0, 1, 0}, {-s, 0, c}};
    float(*M)[4]        = a->M[B_PACK];
    for (int r = 0; r < 3; r++)
        for (int j = 0; j < 3; j++) M[r][j] = mixf(M[r][j], R[r][j], k);
    // off the back first and round the side, then down: not through the body
    const float side = smooth(0.1f, 0.65f, k), down = smooth(0.4f, 1, k);
    M[0][3] = mixf(M[0][3], there[0], side) - 0.12f * sinf(PI * k);
    M[1][3] = mixf(M[1][3], there[1], down);
    M[2][3] = mixf(M[2][3], there[2], side) - 0.30f * sinf(PI * k);
}

// ---- New Year's Eve: the bowl, the bubbly, the churn
#define BOWL_X 3.95f  // at the bar's east end: beside the last stool from the floor, before the tap from behind the bar
#define BOWL_Z 7.30f
static void bowl_on_bar(void) {
    put(BOWL, BOWL_X, P_BAR_H, BOWL_Z, 0.4f, NULL);
}

// One of the crowd has a bottle of bubbly from the countdown on, and pops it
// on the stroke of midnight
#define HOLDER N_TALL  // in the first row seen from behind, at the right: the shot at midnight sees the pop
static struct {
    int   on;
    float u;          // seconds from the pop
    float mouth[3], axis[3], cork[3];  // the world's
    float m0[3], d0[3];                // the mouth at the pop, and the way the cork goes
} bub;
static void cork_at(float u, float out[3]) {  // u seconds after the pop
    for (int i = 0; i < 3; i++) out[i] = bub.m0[i] + bub.d0[i] * 9.0f * u - (i == 1) * 4.9f * u * u;
}
static float pop_k(float u) {  // how much of the pop's own pose there is
    return smooth(MOVE_POP_READY - 0.5f, MOVE_POP_READY, u) * (1 - smooth(MOVE_POP_HIGH, MOVE_POP_HIGH + 0.5f, u));
}
static float holder_u(float t) {
    return pop_u > POP_NONE ? pop_u : t - T_MIDNIGHT;
}
static void holder_pose(pose_t* p, float t) {
    const float u = holder_u(t), k = pop_k(u);
    pose_t      q;
    if (k <= 0) return;
    move_pop(&q, HOLDER, u);
    pose_mix(p, p, &q, k);
}
static void to_world(float yaw, const float l[3], float w[3]) {  // a way of the actor in the world
    const float s = sinf(yaw), c = cosf(yaw);
    w[0] = c * l[0] + s * l[2], w[1] = l[1], w[2] = -s * l[0] + c * l[2];
}
// To be called right after the holder's put: the bottle in its right hand
static void bubbly_in_hand(float x, float z, float yaw, float t) {
    const float u = holder_u(t), k = pop_k(u);
    float       a[3], w[3], grip[3];
    bub.on = 0;
    move_pop_bottle(HOLDER, u, NULL, a);
    for (int i = 0; i < 3; i++) a[i] = (i == 1) + (a[i] - (i == 1)) * k;  // upright, but for the pop
    const float l = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    for (int i = 0; i < 3; i++) a[i] /= l;
    to_world(yaw, a, w);
    crew_point(HOLDER, B_FORE_R, crew_bone(HOLDER, B_MATE), grip);
    pose_t      q;
    const float yaw_b = atan2f(w[0], w[2]);
    memset(&q, 0, sizeof(q));
    q.j[BUB_ROOT].a[0] = acosf(clampf(w[1], -1, 1));
    if (u >= 0) q.scale[BUB_CORK] = 0.001f;  // gone; it flies by itself below
    put(BUBBLY, grip[0], grip[1], grip[2], yaw_b, &q);
    stage_actor_t* const* all;
    const int             n = crew_actors(&all);
    if (n == 0 || put_who[n - 1] != BUBBLY) return;  // no crew.bin, or no room
    stage_actor_t* b = all[n - 1];
    b->radius        = 0.25f;  // as crew_load has it
    bub.on = u > -0.5f && u < 3.0f, bub.u = u;
    const float neck[3] = {0, BUBBLY_CORK, 0};
    crew_point(BUBBLY, BUB_ROOT, neck, bub.mouth);
    memcpy(bub.axis, w, sizeof(w));
    if (u < 0 || u > 1.2f) return;
    // the cork: from where the mouth was at the pop, along the neck, and down
    float g0[3], a0[3], d0[3], m0[3];
    move_pop_bottle(HOLDER, 0, g0, a0);
    for (int i = 0; i < 3; i++) g0[i] += a0[i] * BUBBLY_CORK;
    to_world(yaw, g0, m0), to_world(yaw, a0, d0);
    m0[0] += x, m0[2] += z;
    memcpy(bub.m0, m0, sizeof(m0)), memcpy(bub.d0, d0, sizeof(d0));
    cork_at(u, bub.cork);
    float at[3];
    crew_local(b->pos[0], b->pos[1], b->pos[2], b->yaw, bub.cork, at);
    b->radius = 0.30f + sqrtf(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]);  // the cork is seen, though the bottle is not
    const float sp = sinf(u * 47), cp = cosf(u * 47);  // it tumbles
    const float R[3][3] = {{1, 0, 0}, {0, cp, -sp}, {0, sp, cp}};
    for (int r = 0; r < 3; r++) memcpy(b->M[BUB_CORK][r], R[r], sizeof(R[r])), b->M[BUB_CORK][r][3] = at[r];
}

// The churn lies in the street from the countdown on, its mouth to the west,
// down the street. When it fires, the ball in its mouth flies off and bounces
#define CHURN_X   (-1.2f)
#define CHURN_Z   (-2.9f)
#define CHURN_YAW (-PI / 2)
static float lid_way(float a, float* high) {  // metres along the street, and how high, `a` seconds after the shot
    float vh = 15.0f, vy = 3.2f, y = CHURN_MID, way = 0;
    const float r = 0.10f, g = 9.81f;
    for (int n = 0; n < 4; n++) {
        const float land = (vy + sqrtf(vy * vy + 2 * g * (y - r))) / g;
        if (a < land) {
            *high = y + vy * a - 0.5f * g * a * a;
            return way + vh * a;
        }
        a -= land, way += vh * land, y = r, vy *= 0.42f, vh *= 0.68f;
    }
    *high = r;
    return way + vh * (1 - expf(-a * 1.5f)) / 1.5f;  // it rolls out
}
static void churn_mouth(float out[3]) {
    out[0] = CHURN_X + sinf(CHURN_YAW) * CHURN_MOUTH, out[1] = CHURN_MID, out[2] = CHURN_Z + cosf(CHURN_YAW) * CHURN_MOUTH;
}
static void churn_on_street(void) {
    if (!carb_here && N.t < T_COUNT - 3) return;
    put(CHURN, CHURN_X, 0, CHURN_Z, CHURN_YAW, NULL);
    stage_actor_t* const* all;
    const int             n = crew_actors(&all);
    if (n == 0 || put_who[n - 1] != CHURN) return;
    stage_actor_t* c = all[n - 1];
    c->radius        = 0.45f;  // as crew_load has it
    if (carb_age < 0 || carb_age >= CARB_SHOWN) return;  // loaded, and the ball of the last shot picked up
    float       high;
    const float way = lid_way(carb_age, &high), turn = way / 0.10f, sr = sinf(turn), cr = cosf(turn);
    c->radius       = 0.45f + way + CHURN_MOUTH;  // the ball far down the street is seen, though the churn is not
    const float           R[3][3] = {{1, 0, 0}, {0, cr, sr}, {0, -sr, cr}}, at[3] = {0, high, CHURN_MOUTH + way};
    for (int r = 0; r < 3; r++) memcpy(c->M[CH_LID][r], R[r], sizeof(R[r])), c->M[CH_LID][r][3] = at[r];
}

// ---- The one who arrives: from the west along the windows, to the bell, to
// the window, to the door, and in
#define T_WALK   B(4)                      // the first step, on a bar line
#define T_RING   (T_WALK + 12.94f)         // stands at the bell; presses it on the word "Rings"
#define T_READ   (T_RING + 3.95f)          // after the second time: the paper beside it
#define T_LEAVE  B(14.25f)                 // gives up on the bell
#define T_KNOCKS (T_LEAVE + 2.65f)         // at the window, on the word "knock"
#define QUICK    1.40f                     // how fast he goes there: it is cold
#define T_LIGHT  39.60f                    // "a light in the curtain"
#define T_BACK   B(20.0f)                  // to the door
#define T_ENTER  B(22.0f)                  // goes in
#define P_WAIT   P_DOOR_X0 - 0.40f, -1.05f
#define YAW_WAIT 0.75f

static const float q_window[2][2] = {{P_RING}, {P_KNOCK}};
static const float q_back[2][2]   = {{P_KNOCK}, {P_WAIT}};
static const float q_in[6][2]     = {{P_WAIT}, {P_DOOR_X1 - 0.30f, -0.45f}, {P_DOOR_X1 - 0.26f, 0.45f}, {P_HALL_X1 - 0.60f, 1.5f}, {DOOR_X + 0.02f, P_HALL_Z1}, {P_ROOM_X0 + 3.0f, P_ROOM_Z0 + 1.6f}};
static move_place_t new_at;  // where N_NEW is: the camera can go along

static void newcomer_place(float t) {
    if (t < T_LEAVE) {
        const move_path_t path = {p_arrive, 3, speed_of(N_NEW), MOVE_ALONG, 0};
        move_path_at(&path, N_NEW, t - T_WALK, &new_at);
    } else if (t < T_BACK) {
        const move_path_t path = {q_window, 2, QUICK, 0, 0};
        move_path_at(&path, N_NEW, t - T_LEAVE, &new_at);
    } else if (t < T_ENTER) {
        const move_path_t path = {q_back, 2, speed_of(N_NEW), 0, YAW_WAIT};
        move_path_at(&path, N_NEW, t - T_BACK, &new_at);
    } else {
        const move_path_t path = {q_in, 6, speed_of(N_NEW), YAW_WAIT, MOVE_ALONG};
        move_path_at(&path, N_NEW, t - T_ENTER, &new_at);
    }
}

#define OPENER N_BEANIE
// Behind the glass of the ghost's window. It watches the one who knocks; when
// the light goes on it has seen enough. At midnight it washes
#define SILL_X 0.98f
static void cat_on_sill(void) {
    const float t = N.t, nose[3] = {new_at.x, 1.40f, new_at.z};
    pose_t      p;
    if (t > T_MIDNIGHT) move_cat_wash(&p, t);
    else move_cat_sit(&p, t);
    cat_at(t > T_MIDNIGHT ? 1.25f : SILL_X, P_SILL, 0.20f, -PI / 2, &p, t < T_DROP ? nose : NULL,
           smooth(T_LEAVE + 0.8f, T_LEAVE + 1.6f, t) * (1 - smooth(T_LIGHT + 0.2f, T_LIGHT + 0.9f, t)));
}
static void who_street(float t) {
    pose_t       p, q;
    float        bell[3];
    const float  glass[3] = {0.05f, 1.42f, P_GLASS_Z - knock_w[1]};  // the knuckles land on the glass and meet the mirrored ones
    move_place_t at = {0};
    leaf();
    if (t < T_LEAVE) {
        const move_path_t path = {p_arrive, 3, speed_of(N_NEW), MOVE_ALONG, 0};
        move_path(&p, &path, N_NEW, t - T_WALK, &at);
        if (t > T_RING - 0.25f) {
            crew_local(ring_w[0], 0, ring_w[1], 0, bell_w, bell);
            move_ring(&q, N_NEW, t - T_RING, bell);
            pose_mix(&p, &p, &q, smooth(T_RING - 0.25f, T_RING + 0.15f, t) * (1 - smooth(T_READ - 0.05f, T_READ + 0.3f, t)));
            const float note[3] = {bell_w[0] + 0.06f, bell_w[1] + 0.26f, bell_w[2]};
            pose_look(&p, N_NEW, at.x, 0, at.z, at.yaw, note, smooth(T_READ - 0.1f, T_READ + 0.15f, t) * (1 - smooth(T_LEAVE - 0.1f, T_LEAVE + 0.15f, t)));
        } else {  // a look at the ghost in the window
            const float ghost[3] = {P_GHOST}, by = T_WALK + (ghost[0] - p_arrive[0][0]) / speed_of(N_NEW);
            pose_look(&p, N_NEW, at.x, 0, at.z, at.yaw, ghost, smooth(by - 2.6f, by - 2.0f, t) * (1 - smooth(by - 0.7f, by - 0.1f, t)));
        }
    } else if (t < T_BACK) {
        const move_path_t path = {q_window, 2, QUICK, 0, 0};
        move_path(&p, &path, N_NEW, t - T_LEAVE, &at);
        if (t > T_KNOCKS) {
            move_knock(&q, N_NEW, t - T_KNOCKS, glass);
            pose_mix(&p, &p, &q, smooth(T_KNOCKS, T_KNOCKS + 0.2f, t) * (1 - smooth(T_LIGHT - 0.2f, T_LIGHT + 0.1f, t)));
        }
        const float door[3] = {DOOR_X, 1.4f, 0};
        pose_look(&p, N_NEW, at.x, 0, at.z, at.yaw, door, smooth(T_LIGHT + 0.1f, T_LIGHT + 0.4f, t));
    } else if (t < T_ENTER) {
        const move_path_t path = {q_back, 2, speed_of(N_NEW), 0, YAW_WAIT};
        move_path(&p, &path, N_NEW, t - T_BACK, &at);
        const float face[3] = {DOOR_X, 1.5f, 0.6f};  // the door moves: a start, then a look at who is there
        move_startle(&q, N_NEW, t - T_DOOR);
        pose_mix(&p, &p, &q, 0.6f * smooth(T_DOOR + 0.1f, T_DOOR + 0.35f, t) * (1 - smooth(T_DOOR + 0.8f, T_DOOR + 1.1f, t)));
        pose_look(&p, N_NEW, at.x, 0, at.z, at.yaw, face, smooth(T_DOOR, T_DOOR + 0.4f, t));
    } else {
        const move_path_t path = {q_in, 6, speed_of(N_NEW), YAW_WAIT, MOVE_ALONG};
        move_path(&p, &path, N_NEW, t - T_ENTER, &at);
    }
    put(N_NEW, at.x, 0, at.z, at.yaw, &p);
    if (t < T_DOOR) return;
    // who opens
    move_place_t host;
    float        h[3], door[3];
    const float  m = smooth(T_DOOR + 1.25f, T_DOOR + 1.55f, t);
    move_door(&p, OPENER, N.door, &host);
    if (m > 0) {
        crew_point(DOOR, D_HANDLE, zero, h);
        crew_local(host.x, 0, host.z, host.yaw, h, door);
        move_wave_in(&q, OPENER, t - T_DOOR - 1.25f, door);
        pose_mix(&p, &p, &q, m);
        const float face[3] = {at.x, 1.45f, at.z};
        pose_look(&p, OPENER, host.x, 0, host.z, host.yaw, face, m);
    }
    put(OPENER, host.x, 0, host.z, host.yaw, &p);
}

// Behind the curtains somebody walks by: only the shadow shows
static int  shadow_there;
static void shadow_of(int who, float from, float to, float t0, float t) {
    const float      p[2][2] = {{from, 0.62f}, {to, 0.62f}};
    const move_path_t path = {p, 2, speed_of(who), MOVE_ALONG, 0};
    move_place_t     at;
    pose_t           q;
    if (t < t0 || t > t0 + fabsf(to - from) / speed_of(who)) return;
    move_path(&q, &path, who, t - t0, &at);
    put(who, at.x, 0, at.z, at.yaw, &q);
    shadow_there = 1;
}
static void who_nobody(float t) {
    leaf();
    shadow_of(N_TALL, -4.7f, 3.4f, T_TITLE + 0.8f - 0.9f / speed_of(N_TALL), t);  // from behind the bricks to behind the plaster
}

// ---- The space
static void on_stool(int who, int stool, float t, const float* look, float k, float mate) {
    pose_t p;
    move_sit_stool(&p, who, t, STOOL_TO_BAR);
    if (who == N_NEW) pose_pack(&p, 0);
    if (mate > 0) pose_mate(&p, who, mate, 0.15f);
    if (look) pose_look(&p, who, p_stools[stool][0], 0, p_stools[stool][1], 0, look, k);
    put(who, p_stools[stool][0], 0, p_stools[stool][1], 0, &p);
}
static void tender(float t, float x, const float* look, float k) {
    pose_t p;
    move_tend(&p, N_TAIL, t, TEND_TO_BAR);
    if (look) pose_look(&p, N_TAIL, x, 0, p_bartender[1], p_bartender[2], look, k);
    put(N_TAIL, x, 0, p_bartender[1], p_bartender[2], &p);
}

// Coming in: the bar, and who sits there looks round
static void who_come_in(float t) {
    who_street(t);
    const float face[3] = {new_at.x, 1.5f, new_at.z}, k = smooth(T_SPACE + 0.3f, T_SPACE + 0.8f, t);
    on_stool(N_BEARD, 1, t, face, k, 0);
    on_stool(N_BLUE, 2, t + 3, face, k * 0.8f, 0);
    tender(t - T_SPACE + 5.6f, p_bartender[0] - 1.0f, face, k);
}

// All at the desks; the newcomer in the doorway
// Who sits where. The one who opens the door leaves his chair; two are at the bar
static const int8_t at_desk[6] = {OPENER, N_PHONES, N_SHORT, -1, N_TALL, -1};
static void desk(int seat, float t, const float* look, float k) {
    pose_t       p, q;
    const float* s = p_seats[seat];
    const int    who = at_desk[seat];
    if (who < 0 || (who == OPENER && t > T_DOOR)) return;
    move_sit_type(&p, who, t, N.b, SEAT_TO_DESK, P_KEYS);
    if (look) {
        if (who != OPENER) move_cheer(&q, who, N.b);  // hello!
        else move_startle(&q, who, 0.45f);            // what was that?
        take_arms(&p, &q, k * (who == OPENER ? 0.6f : 0.9f));
        pose_look(&p, who, s[0], 0, s[1], s[2], look, k);
    }
    put(who, s[0], 0, s[1], s[2], &p);
}
#define T_HELLO B(26)
static void who_desks_guest(float t) {
    static const float q[2][2] = {{P_ROOM_X0 + 0.8f, DESK_DOOR_Z}, {P_DESK_ROOM_X1 - 0.55f, DESK_DOOR_Z}};
    const move_path_t  path = {q, 2, speed_of(N_NEW), MOVE_ALONG, -PI / 2};
    move_place_t       at;
    pose_t             p, r;
    move_path(&p, &path, N_NEW, t - T_HELLO + 0.5f, &at);
    move_wave_in(&r, N_NEW, t - T_HELLO, NULL);
    pose_mix(&p, &p, &r, smooth(T_HELLO + 1.0f, T_HELLO + 1.4f, t));
    put(N_NEW, at.x, 0, at.z, at.yaw, &p);
    const float face[3] = {at.x, 1.45f, at.z};
    for (int i = 0; i < 6; i++) desk(i, t, face, smooth(T_HELLO + 1.1f + 0.12f * i, T_HELLO + 1.5f + 0.12f * i, t));
}
static void who_desks(float t) {
    for (int i = 0; i < 6; i++) desk(i, t, NULL, 0);
}
// Inside, while somebody knocks: one hears it. The one beside him has headphones on
static void who_hears(float t) {
    const float window[3] = {knock_w[0], 1.5f, 0}, rap = T_KNOCKS + MOVE_KNOCK_PERIOD + 0.35f;
    for (int i = 0; i < 6; i++)
        if (at_desk[i] == OPENER) desk(i, t, window, smooth(rap, rap + 0.2f, t));
        else desk(i, t, NULL, 0);
}

// The backpack goes down, a mate comes along the bar
#define T_PACK  B(30.0f)
#define T_SLIDE B(30.6f)  // the bottle leaves the bartender's hand
#define T_CATCH (T_SLIDE + 1.45f)
static void who_mate(float t) {
    pose_t      p, q;
    const float x0 = p_stools[0][0], z0 = p_stools[0][1], side = x0 - 0.62f;
    const float down[3] = {side - 0.05f, 0.24f, z0 - 0.05f};
    const float tend_x = p_bartender[0] + 0.72f;
    if (t < T_PACK + 0.02f) {  // stands before the stool and lets it slide off the back
        const float k = smooth(T_PACK - 1.25f, T_PACK - 0.45f, t);
        move_stand(&p, N_NEW, t);
        p.j[B_TORSO].a[0] += 0.35f * sinf(PI * k), p.j[B_TORSO].a[1] += 0.5f * sinf(PI * k);
        p.j[B_ARM_L].a[0] -= 0.5f * sinf(PI * k), p.j[B_ARM_L].a[2] -= 0.6f * sinf(PI * k);
        p.j[B_HEAD].a[0] += 0.4f * sinf(PI * k), p.j[B_HEAD].a[1] -= 0.4f * sinf(PI * k);
        put(N_NEW, x0 - 0.12f, 0, z0 - 0.42f, 0.25f, &p);
        pack_down(k, down, 0.5f);
    } else {
        move_sit_stool(&p, N_NEW, t, STOOL_TO_BAR);
        pose_pack(&p, 1);
        // the right hand waits on the bar, takes the bottle, up with it
        const float up = smooth(T_CATCH + 0.15f, T_CATCH + 0.75f, t);
        move_cheer(&q, N_NEW, 0);
        const float eye[3] = {tend_x, 1.5f, p_bartender[1]};
        pose_look(&p, N_NEW, x0, 0, z0, 0, eye, 1 - up);
        for (int n = 0; n < 3; n++) p.j[B_ARM_R].a[n] = mixf(p.j[B_ARM_R].a[n], q.j[B_ARM_R].a[n], up), p.j[B_FORE_R].a[n] = mixf(p.j[B_FORE_R].a[n], q.j[B_FORE_R].a[n], up);
        pose_mate(&p, N_NEW, t >= T_CATCH, 0);
        put(N_NEW, x0, 0, z0, 0, &p);
        pack_down(1, down, 0.5f);
    }
    const float tt = t - T_SLIDE + MOVE_TEND_SLIDE;
    const float eye[3] = {x0, 1.5f, z0};
    tender(tt, tend_x, eye, smooth(MOVE_TEND_SLIDE - 0.9f, MOVE_TEND_SLIDE - 0.5f, tt));
    const float free = T_SLIDE + MOVE_TEND_FREE - MOVE_TEND_SLIDE;
    if (t >= free && t < T_CATCH) {
        const float u = (t - free) / (T_CATCH - free), k = 1 - (1 - u) * (1 - u);
        const float a[2] = {tend_x - 0.62f, P_BAR_EDGE1 - 0.34f}, b[2] = {x0 + 0.22f, P_BAR_EDGE0 + 0.16f};
        put(BOTTLE, mixf(a[0], b[0], k), P_BAR_H, mixf(a[1], b[1], k) + 0.15f * sinf(PI * k), u * 5, NULL);  // round the elbows
    }
    // the two beside him raise theirs with him
    for (int i = 0; i < 2; i++) {
        const int   who = i ? N_BLUE : N_BEARD, stool = 1 + i;
        const float up = smooth(T_CATCH + 0.55f + 0.2f * i, T_CATCH + 1.0f + 0.2f * i, t), new_w[3] = {x0, 1.4f, z0};
        move_sit_stool(&p, who, up > 0 ? 1.0f : t + 4 * i, STOOL_TO_BAR);
        move_cheer(&q, who, 0);
        for (int n = 0; n < 3; n++) p.j[B_ARM_R].a[n] = mixf(p.j[B_ARM_R].a[n], q.j[B_ARM_R].a[n], up), p.j[B_FORE_R].a[n] = mixf(p.j[B_FORE_R].a[n], q.j[B_FORE_R].a[n], up);
        pose_mate(&p, who, 1, 0);
        pose_look(&p, who, p_stools[stool][0], 0, p_stools[stool][1], 0, new_w, smooth(T_CATCH, T_CATCH + 0.3f, t) * (1 - 0.5f * up));
        put(who, p_stools[stool][0], 0, p_stools[stool][1], 0, &p);
    }
}

// The floor before the bar, everybody
static void who_dance(float t) {
    // whom they dance for: the camera of each shot
    static const struct {
        float bar, x, z;
    } front[6] = {{33, 4.5f, 3.0f}, {34, 2.3f, 7.2f}, {35, 2.6f, 8.2f}, {36.5f, 3.2f, 3.2f}, {38, 2.35f, 4.75f}, {39.5f, 4.8f, 7.0f}};
    int look = 5;
    while (look > 0 && t < B(front[look].bar)) look--;
    pose_t    p, q;
    const int part = (int)floorf((t - T_DROP) / (2 * BAR) + 0.01f);
    for (int i = 0; i < PEOPLE; i++) {
        // the one we came with has the front at first
        const int   spot = t >= B(35) ? i : i == N_NEW ? N_BEARD : i == N_BEARD ? N_NEW : i;
        const float x = p_floor_spots[spot][0], z = p_floor_spots[spot][1];
        const int   again = part % 3 == 2;  // every third time all know the same step
        const int   style = again ? 0 : (i + part * 2) % MOVE_DANCES, before = part == 0 ? style : (part - 1) % 3 == 2 ? 0 : (i + (part - 1) * 2) % MOVE_DANCES;
        move_dance(&p, i, style, N.b);
        const float k = smooth(0, 0.35f, t - T_DROP - part * 2 * BAR);
        if (k < 1 && before != style) move_dance(&q, i, before, N.b), pose_mix(&p, &q, &p, k);
        pose_pack(&p, 0);
        const float yaw = facing(x, z, front[look].x, front[look].z) + (i & 1 ? 0.3f : -0.25f) + 0.45f * sinf(N.b * PI / 8 + i);
        put(i, x, 0, z, yaw, &p);
    }
}

// ---- The week
static void sleeper(int who, float t, const float at[4], int where, int hat) {
    pose_t p;
    move_sleep(&p, who, t, where);
    if (hat) pose_hat(&p, 1);
    put(who, at[0], at[1], at[2], at[3], &p);
}
static void at_keyboard(int who, int seat, float t) {  // asleep on the keyboard
    pose_t p;
    move_sit_type(&p, who, 1.0f, 0, SEAT_TO_DESK, P_KEYS);
    p.j[B_TORSO].a[0] += 0.62f + 0.012f * sinf(t * 1.3f), p.j[B_HEAD].a[0] = 0.55f, p.j[B_HEAD].a[1] = 0.5f;
    p.j[B_ARM_L].a[0] -= 0.45f, p.j[B_ARM_R].a[0] -= 0.45f;
    p.scale[B_LIDS] = 1;
    put(who, p_seats[seat][0], 0, p_seats[seat][1], p_seats[seat][2], &p);
}
static void who_sofa(float t) {
    sleeper(N_TAIL, t, p_sofa, MOVE_SOFA, 0);
}
static void cat_asleep(float x, float y, float z, float yaw, float t) {
    pose_t p;
    move_cat_loaf(&p, t);
    cat_at(x, y, z, yaw, &p, NULL, 0);
}
static void who_bed(float t) {
    sleeper(N_NEW, t, p_floor_bed, MOVE_FLOOR, 0);
    at_keyboard(N_TALL, 0, t);
    if (t >= B(43.25f) - 0.01f) cat_asleep(P_DESK_X0 + 0.43f, P_DESK_H, p_seats[0][1] - 0.34f, -2.6f, t);
}
#define T_WAKE B(44.75f)
static void who_wake(float t) {
    pose_t p;
    if (t < T_WAKE) move_sleep(&p, N_NEW, t, MOVE_FLOOR);
    else move_wake(&p, N_NEW, t - T_WAKE, MOVE_FLOOR, 0, 0);
    put(N_NEW, p_floor_bed[0], p_floor_bed[1], p_floor_bed[2], p_floor_bed[3], &p);
}
// "there's a year at the door": taps on the week's plan on the wall
static void who_plan(float t) {
    pose_t      p;
    const float x = P_DESK_ROOM_X1 - 0.48f, z = 1.86f, spot[3] = {P_DESK_ROOM_X1 - 0.03f, 1.43f, 2.28f};
    float       at[3];
    crew_local(x, 0, z, PI / 2, spot, at);
    move_ring(&p, N_SHORT, fmodf(t - B(47.2f), 1.3f) + 0.1f, at);
    put(N_SHORT, x, 0, z, PI / 2, &p);
}

// ---- The bar is a rainbow
static const float tap_w[3] = {P_TAP};
#define SPOUT_X (tap_w[0] + 0.09f)  // the glass stands under the second tap: scene.py
#define SPOUT_Z (tap_w[2] + 0.12f)
static void who_bar(float t) {
    static const int who[4] = {N_BEARD, N_SHORT, N_BLUE, N_NEW};
    const float      glass[3] = {SPOUT_X, P_BAR_H + 0.1f, SPOUT_Z}, k = smooth(B(50.4f), B(50.6f), t);
    for (int i = 0; i < 4; i++) on_stool(who[i], i, t + i * 2, i >= 2 ? glass : NULL, k, 0);
    tender(t - B(50.5f) + (t < B(50.5f) ? 1.2f : MOVE_TEND_FREE + 0.15f), 2.9f, glass, k);
    bowl_on_bar();
}
// "Somebody buy drinks": two look at the crates
static void who_crates(float t) {
    static const float crates[2] = {P_CRATES};
    pose_t             p, q;
    const float        look[3] = {crates[0], 0.6f, crates[1]}, k = smooth(B(53.2f), B(53.4f), t);
    const float us = smooth(B(54.1f), B(54.25f), t);  // into the crates, at each other, at us
    for (int i = 0; i < 2; i++) {
        const int   who = i ? N_NEW : N_TALL;
        const float x = i ? P_ROOM_X1 - 0.62f : P_BAR_X1 - 0.35f, z = i ? crates[1] - 1.02f : P_BAR_EDGE0 - 0.6f;
        const float yaw = facing(x, z, look[0], look[2]);
        move_stand(&p, who, t);
        pose_look(&p, who, x, 0, z, yaw, look, 1 - k);
        move_startle(&q, who, 0.45f + 0.2f * sinf(t * 2));
        pose_mix(&p, &p, &q, k * (i ? 1 : 0.9f));
        if (i) pose_pack(&p, 0);
        const float other[3] = {i ? P_BAR_X1 - 0.35f : P_ROOM_X1 - 0.62f, i ? 1.7f : 1.4f, i ? P_BAR_EDGE0 - 0.6f : crates[1] - 1.0f};
        pose_look(&p, who, x, 0, z, yaw, other, k * 0.8f * (1 - us));
        pose_look(&p, who, x, 0, z, yaw, N.eye, us);
        put(who, x, 0, z, yaw, &p);
    }
    bowl_on_bar();
}

// Round the floor before the bar, faces to the hall. Hats: one after the other
static const float q_group[PEOPLE][2] = {{2.75f, 4.75f}, {1.75f, 4.85f}, {3.55f, 5.35f}, {2.25f, 5.55f}, {1.25f, 5.65f}, {3.0f, 6.0f}, {2.35f, 4.45f}, {3.35f, 4.7f}};
static float hat(int who, float t) {
    const float at = B(55) + BEAT * (1 + (who * 3) % 8 * 0.75f), k = clampf((t - at) / 0.25f, 0, 1);
    return k <= 0 ? 0 : 1 + 0.7f * sinf(PI * k) * (k < 1);
}
static void who_hats(float t) {
    pose_t p, q;
    for (int i = 0; i < PEOPLE; i++) {
        const float x = q_group[i][0], z = q_group[i][1], yaw = facing(x, z, DOOR_X - 0.5f, 2.2f);
        const float h = hat(i, t);
        if (t < T_COUNT) {
            move_stand(&p, i, t);
            move_dance(&q, i, 1, N.b);
            pose_mix(&p, &p, &q, 0.6f);
            if (h > 1) p.lift[1] += 0.12f * (h - 1);
        } else {
            move_count(&p, i, (t - T_COUNT) / T_COUNT_STEP);
        }
        pose_pack(&p, 0);
        if (CREW_HAS_MATE(i)) pose_mate(&p, i, 1, 0);
        pose_hat(&p, h);
        put(i, x, 0, z, yaw, &p);
    }
}

// Out: through the hall and the green door to their places in the street.
// Who goes west goes round the board, on the road's side of it
static void who_out(float t) {
    leaf();
    for (int n = 0; n < PEOPLE; n++) {
        static const uint8_t order[PEOPLE] = {N_NEW, N_SHORT, N_TALL, N_PHONES, N_BLUE, N_BEARD, N_TAIL, N_BEANIE};
        static float         q_out[PEOPLE][6][2];  // made anew each time, the same each time
        const int            who = order[n];
        const float          lane = n & 1 ? 0.16f : -0.10f, *spot = p_street_spots[who];
        const int            west = spot[0] < board_w[0] + 0.2f;
        const float          way[6][2] = {{3.35f, 6.3f}, {DOOR_X - 0.1f + lane, P_ROOM_Z0 + 0.7f}, {DOOR_X + lane, 0.4f}, {DOOR_X + lane * 2, -1.1f}, {board_w[0] + 0.95f, board_w[2] - 1.0f}, {spot[0], spot[1]}};
        memcpy(q_out[n], way, sizeof(way));
        if (!west) memcpy(q_out[n][4], spot, sizeof(q_out[n][4]));
        const move_path_t path = {(const float(*)[2])q_out[n], west ? 6 : 5, 1.9f, MOVE_ALONG, 0};
        move_place_t      at;
        pose_t            p, q;
        const float       start = T_COUNT - 2.0f + 0.36f * n;
        move_path(&p, &path, who, t - start, &at);
        move_count(&q, who, (t - T_COUNT) / T_COUNT_STEP);
        take_arms(&p, &q, 0.85f);
        pose_pack(&p, 0);
        pose_hat(&p, 1);
        put(who, at.x, 0, at.z, at.yaw, &p);
        if (who == HOLDER) bubbly_in_hand(at.x, at.z, at.yaw, t);
    }
}

// ---- The street at midnight
// In p_street_spots' order; yaw: 0 looks at the house and the fireworks over it
static int   burst_best;  // the brightest burst ahead of the eye now, or -1
static float burst_rgb[3];  // the colour all of them give the street
// A sparkler in the right hand, that arm up and swinging. k: how well it burns.
// After the pose; sparkler_lit() after the put
static void sparkler_arm(pose_t* p, int who, float t, float k) {
    const float s = sinf(t * 4.1f + who), c = cosf(t * 4.1f + who);
    const float arm[2][3] = {{-2.35f + 0.22f * c, 0, -0.30f - 0.28f * s}, {-0.35f, 0, -0.30f * s}};
    for (int b = 0; b < 2; b++)
        for (int n = 0; n < 3; n++) p->j[B_ARM_R + b].a[n] = mixf(p->j[B_ARM_R + b].a[n], arm[b][n], k);
}
static void sparkler_lit(int who, float k) {
    if (k > 0.01f && nsparkler < 4) sparkler[nsparkler].who = who, sparkler[nsparkler++].k = k;
}
// Three of the crowd light one after midnight, each a little after the other
static float crowd_sparkler(int who, float t) {
    const int i = who == N_PHONES ? 0 : who == N_TAIL ? 1 : who == N_SHORT ? 2 : -1;
    if (i < 0) return 0;
    return smooth(0, 0.5f, t - (T_MIDNIGHT + 1.6f + 0.8f * i)) * (1 - smooth(0, 0.8f, t - (B(79) + 0.7f * i)));
}
static void crowd(float t, int hats, float turned, void (*pose)(pose_t* p, int i, float t)) {
    leaf();
    for (int i = 0; i < PEOPLE; i++) {
        const float x = p_street_spots[i][0], z = p_street_spots[i][1];
        const float yaw = turned + facing(x, z, 2.2f, 6.0f) * 0.7f;
        pose_t      p;
        pose(&p, i, t);
        if (i == HOLDER) holder_pose(&p, t);
        const float burns = crowd_sparkler(i, t);
        sparkler_arm(&p, i, t, burns);
        pose_pack(&p, 0);
        if (hats) pose_hat(&p, 1);
        put(i, x, 0, z, yaw, &p);
        if (i == HOLDER) bubbly_in_hand(x, z, yaw, t);
        sparkler_lit(i, burns);
    }
}
static void p_count(pose_t* p, int i, float t) {
    move_count(p, i, (t - T_COUNT) / T_COUNT_STEP);
}
static void who_crowd_count(float t) {
    crowd(t, 1, 0, p_count);
}
static void p_cheer(pose_t* p, int i, float t) {
    pose_t    q;
    const int bar = (int)floorf((N.b + i * 2) / 8);  // two bars cheering, two looking
    const float f = (N.b + i * 2) / 8 - bar, first = t < T_MIDNIGHT + 2 * BAR ? 1 : 0;
    const float k = maxf(first, (bar & 1) ? smooth(0, 0.08f, f) * (1 - smooth(0.92f, 1, f)) : 0);
    move_look_up(p, i, t + i);
    if (k > 0) move_cheer(&q, i, N.b), pose_mix(p, p, &q, k);
    if (CREW_HAS_MATE(i)) pose_mate(p, i, 1, 0);
}
static void who_midnight(float t) {
    crowd(t, 1, 0, p_cheer);
}
static void p_street_dance(pose_t* p, int i, float t) {
    pose_t    q;
    const int part = (int)floorf((t - T_DROP2) / (2 * BAR) + 0.01f), again = part & 1;
    const int style = again ? 2 : (i * 2 + part) % MOVE_DANCES, before = part == 0 ? -1 : again ? (i * 2 + part - 1) % MOVE_DANCES : 2;
    move_dance(p, i, style, N.b);
    const float k = smooth(0, 0.35f, t - T_DROP2 - part * 2 * BAR);
    if (k < 1) {
        if (before < 0) move_cheer(&q, i, N.b);
        else move_dance(&q, i, before, N.b);
        pose_mix(p, &q, p, k);
    }
    if (CREW_HAS_MATE(i)) pose_mate(p, i, 1, 0);
}
static void who_street_dance(float t) {
    crowd(t, 1, 0.5f * sinf(N.b * PI / 16), p_street_dance);
}
// The same with faces to the road: for cameras there
static void who_street_dance_south(float t) {
    crowd(t, 1, PI + 0.4f * sinf(N.b * PI / 16), p_street_dance);
}
// Beside the board, when its words are sung
static void who_board(float t) {
    (void)t;
    static const struct {
        int   who;
        float dx, dz;
    } s[4] = {{N_NEW, -0.98f, 0.10f}, {N_SHORT, 0.95f, 0.0f}, {N_BLUE, 1.75f, 0.75f}, {N_BEARD, -1.75f, 0.7f}};
    pose_t p;
    leaf();
    for (int i = 0; i < 4; i++) {
        const float x = board_w[0] + s[i].dx, z = board_w[2] + s[i].dz;
        const float yaw = PI + (s[i].dx < 0 ? -0.35f : 0.35f);
        if (i < 2) {
            pose_t q;
            move_cheer(&p, s[i].who, N.b);
            move_dance(&q, s[i].who, 1, N.b);
            pose_mix(&p, &p, &q, 0.5f + 0.5f * sinf(N.b * PI / 8 + i));
        } else move_dance(&p, s[i].who, 0, N.b);
        pose_pack(&p, 0);
        pose_hat(&p, 1);
        const float look[3] = {board_w[0], 0.9f, board_w[2] - 0.3f};
        if (i < 2) pose_look(&p, s[i].who, x, 0, z, yaw, look, 0.5f + 0.5f * sinf(N.b * PI / 4 + i * 2));
        put(s[i].who, x, 0, z, yaw, &p);
    }
}
// The last sparks: they stand and look
static void p_after(pose_t* p, int i, float t) {
    pose_t q;
    move_look_up(p, i, t * 0.7f + i);
    move_stand(&q, i, t);
    pose_mix(p, p, &q, 0.35f);
    if (CREW_HAS_MATE(i)) pose_mate(p, i, 1, 0);
}
static void who_after(float t) {
    crowd(t, 1, 0, p_after);
}
static void who_new_year(float t) {  // the first of January, the second
    sleeper(N_BLUE, t, p_sofa, MOVE_SOFA, 1);
    sleeper(N_BEARD, t, p_floor_bed, MOVE_FLOOR, 1);
    at_keyboard(N_TALL, 0, t);
    at_keyboard(N_SHORT, 3, t + 2);
    if (t >= B(81.5f)) cat_asleep(p_floor_bed[0] + 0.33f, p_floor_bed[1] + 0.17f, p_floor_bed[2] + 0.06f, 0.5f, t);  // a warm place
}
static void who_yolo(float t) {  // the third: alone
    pose_t p, q;
    move_dance(&p, N_NEW, 0, N.b);
    move_cheer(&q, N_NEW, N.b);
    pose_mix(&p, &p, &q, smooth(B(83.4f), B(83.6f), t));
    pose_pack(&p, 0);
    pose_hat(&p, 1);
    put(N_NEW, P_ROOM_X0 + 0.85f, 0, P_ROOM_WEST_Z1 - 0.35f, PI / 2 + 0.15f, &p);
}
static void who_yolo_all(float t) {  // and all of them
    pose_t p;
    for (int i = 0; i < PEOPLE; i++) {
        const int   spot = i == N_NEW ? N_BLUE : i == N_BLUE ? N_NEW : i;  // he stands in front
        const float x = q_group[spot][0], z = q_group[spot][1];
        if (i == N_NEW || i == N_BLUE) move_cheer(&p, i, N.b);
        else move_dance(&p, i, 2, N.b);
        pose_pack(&p, 0);
        if (CREW_HAS_MATE(i)) pose_mate(&p, i, 1, 0);
        pose_hat(&p, 1);
        put(i, x, 0, z, facing(x, z, N.eye[0], N.eye[2]), &p);
    }
}
// Flying: the party is in every room at once, and who is near looks at you
static float near_eye(float x, float z) {
    const float dx = x - N.eye[0], dz = z - N.eye[2];
    return 1 - smooth(1.6f, 3.0f, sqrtf(dx * dx + dz * dz));
}
// A cork that hit somebody: 1, then less. That one looks up, or says hello
static float  hit_k[CREW_COUNT];
static float  notices(int who, float x, float z) {
    return maxf(near_eye(x, z), minf(1, hit_k[who] * 2));
}
static void drone(void);
// In the flight the cat sits on the bar when the eye is inside: its window sill
// is behind the curtain there. Petted, it turns to the hand, shuts its eyes and
// pushes its head up against it
#define CAT_BAR_X 0.45f
#define CAT_BAR_Z 7.24f
static void cat_on_bar(float t) {
    const float rest = PI + 0.25f;
    pose_t      p, q;
    float       yaw = rest;
    move_cat_wash(&p, t);
    if (pet_age >= 0) {
        const float k = smooth(0, 0.5f, pet_age) * (1 - smooth(PET_S - 0.7f, PET_S, pet_age)), rub = sinf(pet_age * 3.4f);
        const float at[3] = {N.eye[0] + 0.25f * rub, N.eye[1] + 0.25f, N.eye[2]};
        float       turn = facing(CAT_BAR_X, CAT_BAR_Z, N.eye[0], N.eye[2]) - rest, local[3];
        turn -= 2 * PI * floorf((turn + PI) / (2 * PI));
        yaw += turn * k;
        move_cat_sit(&q, t);
        crew_local(CAT_BAR_X, P_BAR_H, CAT_BAR_Z, yaw, at, local);
        move_cat_look(&q, local, 1);
        q.j[CAT_HEAD].a[2] += 0.35f * rub;
        pose_cat_eyes(&q, 0.05f);
        pose_mix(&p, &p, &q, k);
    }
    cat_at(CAT_BAR_X, P_BAR_H, CAT_BAR_Z, yaw, &p, NULL, 0);
}
static void who_fly(float t) {
    pose_t p, q;
    leaf();
    drone();
    if (!N.outside) cat_on_bar(t);
    // the desks: two at work, one asleep
    static const int8_t sits[3] = {1, 2, 0};
    for (int i = 0; i < 2; i++) {
        const float* s = p_seats[sits[i]];
        const int    who = at_desk[sits[i]];
        move_sit_type(&p, who, t, N.b, SEAT_TO_DESK, P_KEYS);
        pose_look(&p, who, s[0], 0, s[1], s[2], N.eye, notices(who, s[0], s[1]));
        put(who, s[0], 0, s[1], s[2], &p);
    }
    at_keyboard(N_TALL, sits[2], t);
    // the bar
    const float at_bar = notices(N_BEARD, p_stools[1][0], p_stools[1][1]);
    on_stool(N_BEARD, 1, t, N.eye, at_bar, 1);
    tender(t, p_bartender[0], N.eye, notices(N_TAIL, p_bartender[0], p_bartender[1]));
    bowl_on_bar();
    // the floor, and the street
    static const struct {
        int   who, style;
        float x, z;
    } inside[3] = {{N_NEW, 0, 2.5f, 4.9f}, {N_BLUE, 3, 1.3f, 4.5f}, {N_BEANIE, 1, 4.9f, -3.1f}},
      window[3] = {{N_NEW, 0, 2.5f, 4.9f}, {N_BLUE, 3, 0.35f, -0.90f}, {N_BEANIE, 1, 1.25f, -0.85f}};  // the tour: before the glass
    const typeof(inside[0])* d = how >= HOW_NO_GLASS && how <= HOW_GLASS ? window : inside;
    for (int i = 0; i < 3; i++) {
        const float k = notices(d[i].who, d[i].x, d[i].z), to_eye = facing(d[i].x, d[i].z, N.eye[0], N.eye[2]);
        const float yaw = i == 2 ? PI + 0.5f * sinf(N.b * PI / 16) : 0.6f * sinf(N.b * PI / 8 + i * 2) + (i ? 2.2f : 3.4f);
        float       turn = to_eye - yaw;
        turn -= 2 * PI * floorf((turn + PI) / (2 * PI));
        move_dance(&p, d[i].who, d[i].style, N.b);
        move_cheer(&q, d[i].who, N.b);  // hello!
        pose_mix(&p, &p, &q, k);
        pose_pack(&p, 0);
        pose_hat(&p, 1);
        if (CREW_HAS_MATE(d[i].who)) pose_mate(&p, d[i].who, 1, 0);
        if (i == 2) sparkler_arm(&p, d[i].who, t, 1);
        put(d[i].who, d[i].x, 0, d[i].z, yaw + turn * k, &p);
        if (i == 2 && N.outside) sparkler_lit(d[i].who, 1);
    }
}

// The card: the door is open, somebody waves you in
static void who_card(float t) {
    pose_t p;
    leaf();
    move_wave_in(&p, N_NEW, t - T_CARD, NULL);
    pose_pack(&p, 0);
    pose_hat(&p, 1);
    const float yaw = facing(DOOR_X, -0.35f, N.eye[0], N.eye[2]) + 0.15f;
    pose_look(&p, N_NEW, DOOR_X, 0, -0.35f, yaw, N.eye, smooth(0.8f, 1.6f, t - T_CARD));
    put(N_NEW, DOOR_X, 0, -0.35f, yaw, &p);
}

// ---------------------------------------------------------------- the light

enum { L_NIGHT, L_LAMPS, L_HALL, L_PARTY, L_DESKS, L_SLEEP, L_BAR, L_COUNT, L_STREET_COUNT, L_FIRE, L_AFTER, L_CARD };
typedef struct {
    float ka, kb, beat;        // the set: base, party, and what the beat adds to it
    float ambient, sun, fire;  // the actors: from all sides, from the camera's side, the party's
    int   mood;                // their colours: dress()
    float from[3];             // where the party's light comes from, for shadows
} light_t;
#define UP_BAR   {2.3f, 3.7f, 4.6f}
#define UP_DESKS {-3.4f, 3.6f, 4.2f}
#define UP_SKY   {P_FLASH}
static const light_t lights[] = {
    [L_NIGHT]        = {1.00f, 0.16f, 0.00f, 0.42f, 0.56f, 0.10f, 1, UP_SKY},
    [L_LAMPS]        = {1.30f, 0.12f, 0.10f, 0.40f, 0.52f, 0.10f, 0, UP_DESKS},
    [L_HALL]         = {1.00f, 0.10f, 0.00f, 0.40f, 0.52f, 0.10f, 0, UP_BAR},
    [L_PARTY]        = {0.92f, 0.70f, 0.50f, 0.40f, 0.50f, 0.95f, 0, UP_BAR},
    [L_DESKS]        = {1.20f, 0.25f, 0.30f, 0.44f, 0.56f, 0.35f, 0, UP_DESKS},
    [L_SLEEP]        = {1.40f, 0.12f, 0.00f, 0.42f, 0.52f, 0.08f, 0, UP_DESKS},
    [L_BAR]          = {0.62f, 1.00f, 0.25f, 0.36f, 0.46f, 0.80f, 0, UP_BAR},
    [L_COUNT]        = {0.80f, 0.35f, 0.60f, 0.36f, 0.48f, 0.80f, 0, UP_BAR},
    [L_STREET_COUNT] = {1.00f, 0.16f, 0.10f, 0.44f, 0.58f, 0.15f, 1, UP_SKY},
    [L_FIRE]         = {0.85f, 0.10f, 0.00f, 0.46f, 0.60f, 1.00f, 1, UP_SKY},
    [L_AFTER]        = {0.95f, 0.12f, 0.00f, 0.32f, 0.44f, 1.00f, 1, UP_SKY},
    [L_CARD]         = {1.05f, 0.16f, 0.00f, 0.46f, 0.62f, 0.60f, 1, UP_SKY},
};

// ---------------------------------------------------------------- the shots

typedef struct {
    float u, pos[3], at[3], focal;  // u: 0 the shot's start, 1 its end. focal 1: 90 degrees across
} key_t_;
typedef struct {
    float         t;
    void (*who)(float t);
    const key_t_* key;
    int           keys, light;
    int           how;
} shot_t;
enum {
    SMALL  = 1,  // crowded: drawn at 320x192
    ALONG  = 2,  // the camera goes along with N_NEW: x and z are from there
    STEADY = 4,  // at one speed, also when it is long
    DARK   = 8,  // no bulbs
};
#define K(u, px, py, pz, ax, ay, az, f) {u, {px, py, pz}, {ax, ay, az}, f}
#define KEYS(...) (const key_t_[]){__VA_ARGS__}, (int)(sizeof((const key_t_[]){__VA_ARGS__}) / sizeof(key_t_))

static const shot_t shots[] = {
    // ---- the street
    {0, who_nobody, KEYS(K(0, -5.2f, 1.5f, -8.8f, 0.5f, 3.6f, 0, 1.0f), K(1, -2.6f, 1.5f, -8.4f, 1.9f, 2.9f, 0, 1.0f)), L_NIGHT, 0},
    {T_TITLE, who_nobody, KEYS(K(0, 3.65f, 1.6f, -9.6f, 3.65f, 3.1f, 0, 1.0f), K(1, 3.65f, 1.6f, -8.9f, 3.65f, 3.1f, 0, 1.0f)), L_NIGHT, 0},
    {B(2.5f), who_nobody, KEYS(K(0, 2.75f, 1.15f, -5.2f, 2.35f, 0.62f, -1.9f, 1.25f), K(1, 2.35f, 1.1f, -4.6f, 2.3f, 0.60f, -1.9f, 1.25f)), L_NIGHT, 0},
    {T_WALK, who_street, KEYS(K(0, 2.0f, 1.4f, -2.1f, -0.1f, 1.08f, 0, 1.1f), K(1, 1.3f, 1.4f, -1.75f, -0.15f, 1.12f, 0, 1.1f)), L_NIGHT, ALONG},
    {B(7.5f), who_street, KEYS(K(0, -1.75f, 1.6f, -0.75f, 1.5f, 1.15f, 0.15f, 1.0f), K(1, -1.45f, 1.6f, -0.6f, 1.5f, 1.2f, 0.15f, 1.0f)), L_NIGHT, ALONG},
    {B(9.75f), who_street, KEYS(K(0, 5.9f, 1.5f, -1.8f, 2.0f, 1.15f, -0.95f, 1.1f), K(1, 6.1f, 1.5f, -1.75f, 3.6f, 1.2f, -0.7f, 1.1f)), L_NIGHT, 0},
    // ---- the bell: he rings; nothing; he rings again, and reads
    {B(11.75f), who_street, KEYS(K(0, 3.25f, 1.5f, -1.25f, 4.9f, 1.28f, -0.28f, 1.1f), K(1, 3.30f, 1.5f, -1.22f, 4.9f, 1.3f, -0.28f, 1.1f)), L_NIGHT, 0},  // the pale pane cut by the edge
    {B(12.75f), who_street, KEYS(K(0, 3.2f, 1.4f, -6.4f, 3.9f, 1.9f, 0, 1.0f), K(1, 3.2f, 1.4f, -6.2f, 3.9f, 1.9f, 0, 1.0f)), L_NIGHT, 0},
    {B(13.25f), who_street, KEYS(K(0, 3.45f, 1.48f, -1.05f, 4.85f, 1.33f, -0.1f, 1.15f), K(1, 3.50f, 1.48f, -1.0f, 4.85f, 1.36f, -0.1f, 1.2f)), L_NIGHT, 0},
    {B(14.4f), who_street, KEYS(K(0, -1.75f, 1.45f, -0.80f, 0.1f, 1.22f, 0, 1.0f), K(1, -2.1f, 1.45f, -0.95f, 0.1f, 1.15f, 0, 1.0f)), L_NIGHT, ALONG},
    // ---- the window
    {B(15.75f), who_street, KEYS(K(0, 2.9f, 1.55f, -0.75f, 1.6f, 1.4f, -0.15f, 1.1f), K(1, 2.8f, 1.53f, -0.75f, 1.6f, 1.4f, -0.15f, 1.15f)), L_NIGHT, 0},
    {B(17), who_hears, KEYS(K(0, -4.25f, 1.45f, 5.25f, -5.7f, 1.08f, 5.15f, 0.95f), K(1, -4.35f, 1.45f, 5.22f, -5.7f, 1.08f, 5.05f, 1.0f)), L_DESKS, 0},
    {B(18.25f), who_street, KEYS(K(0, -0.42f, 1.42f, -0.95f, 1.15f, 1.38f, -0.15f, 1.0f), K(1, -0.30f, 1.42f, -0.95f, 1.25f, 1.40f, -0.15f, 1.0f)), L_NIGHT, 0},
    {B(20), who_street, KEYS(K(0, 4.9f, 1.55f, -2.6f, 2.5f, 1.2f, 0, 1.05f), K(1, 4.8f, 1.55f, -2.7f, 2.9f, 1.2f, 0, 1.1f)), L_NIGHT, 0},
    {B(21), who_street, KEYS(K(0, 4.7f, 1.55f, -3.0f, 3.25f, 1.15f, 0, 1.15f), K(0.55f, 4.5f, 1.55f, -2.5f, 3.4f, 1.22f, 0.2f, 1.35f), K(1, 4.45f, 1.55f, -2.2f, 3.5f, 1.22f, 0.5f, 1.35f)), L_NIGHT, 0},
    {B(23), who_come_in, KEYS(K(0, 3.92f, 1.6f, -0.75f, 3.7f, 1.2f, 3.0f, 0.95f), K(1, 3.95f, 1.65f, 0.75f, 3.45f, 1.2f, 5.0f, 0.95f)), L_HALL, STEADY},
    {T_SPACE, who_come_in, KEYS(K(0, 4.75f, 1.7f, 3.7f, 1.6f, 0.95f, 7.1f, 0.95f), K(1, 4.65f, 1.7f, 3.75f, 1.7f, 0.95f, 7.1f, 0.95f)), L_HALL, 0},
    // ---- the space
    {B(26), who_desks_guest, KEYS(K(0, -2.75f, 1.5f, 3.75f, -1.15f, 1.22f, 4.5f, 0.95f), K(1, -2.55f, 1.5f, 3.8f, -1.15f, 1.25f, 4.5f, 1.0f)), L_DESKS, 0},
    {B(27), who_desks_guest, KEYS(K(0, -1.55f, 1.6f, 3.7f, -4.5f, 0.85f, 5.7f, 1.0f), K(1, -1.85f, 1.6f, 3.8f, -4.5f, 0.88f, 5.7f, 1.05f)), L_DESKS, 0},
    {B(28), who_desks, KEYS(K(0, -4.3f, 1.35f, 5.2f, -5.7f, 1.05f, 6.1f, 1.0f), K(1, -4.35f, 1.35f, 5.1f, -5.7f, 1.05f, 6.0f, 1.05f)), L_DESKS, 0},
    {B(29), who_mate, KEYS(K(0, 0.35f, 1.4f, 4.35f, 0.95f, 0.85f, 6.5f, 1.0f), K(1, 0.45f, 1.35f, 4.6f, 0.95f, 0.85f, 6.5f, 1.05f)), L_PARTY, 0},
    {B(30.02f), who_mate, KEYS(K(0, 0.05f, 1.55f, 7.8f, 2.3f, 1.14f, 7.2f, 1.0f), K(1, 0.25f, 1.5f, 7.7f, 2.1f, 1.14f, 7.1f, 1.1f)), L_PARTY, 0},
    {B(31.5f), who_mate, KEYS(K(0, 1.95f, 1.45f, 8.1f, 1.95f, 1.36f, 6.7f, 0.80f), K(1, 1.95f, 1.45f, 7.95f, 1.95f, 1.36f, 6.7f, 0.80f)), L_PARTY, 0},
    // ---- the first dance
    {T_DROP, who_dance, KEYS(K(0, 4.75f, 2.2f, 3.40f, 1.9f, 0.9f, 5.2f, 0.85f), K(1, 4.5f, 2.0f, 3.40f, 2.1f, 1.0f, 5.2f, 0.9f)), L_PARTY, SMALL},
    {B(34), who_dance, KEYS(K(0, 1.7f, 1.1f, 6.95f, 1.75f, 1.35f, 4.6f, 0.80f), K(1, 2.9f, 1.0f, 6.95f, 2.3f, 1.35f, 4.6f, 0.80f)), L_PARTY, SMALL},
    {B(35), who_dance, KEYS(K(0, 2.3f, 1.9f, 8.0f, 2.2f, 1.1f, 4.6f, 0.95f), K(1, 3.0f, 1.8f, 8.0f, 2.2f, 1.1f, 4.6f, 1.0f)), L_PARTY, SMALL},
    {B(36.5f), who_dance, KEYS(K(0, 1.65f, 1.4f, 3.32f, 0.9f, 1.15f, 4.4f, 0.80f), K(1, 1.55f, 1.4f, 3.36f, 0.95f, 1.2f, 4.5f, 0.80f)), L_PARTY, SMALL},
    {B(38), who_dance, KEYS(K(0, 2.35f, 2.3f, 4.75f, 1.2f, 1.0f, 5.9f, 0.8f), K(1, 2.35f, 2.3f, 4.75f, 3.6f, 1.0f, 5.9f, 0.8f)), L_PARTY, SMALL},
    {B(39.5f), who_dance, KEYS(K(0, 4.6f, 1.2f, 6.6f, 2.2f, 1.1f, 4.6f, 1.0f), K(1, 4.4f, 1.9f, 6.8f, 2.2f, 1.0f, 4.6f, 0.9f)), L_PARTY, SMALL},
    // ---- the week
    {B(41), who_sofa, KEYS(K(0, -4.0f, 1.45f, 2.9f, -2.9f, 0.6f, 0.9f, 1.15f), K(1, -3.9f, 1.4f, 2.75f, -2.9f, 0.6f, 0.9f, 1.2f)), L_SLEEP, 0},
    {B(42), who_bed, KEYS(K(0, -4.55f, 1.65f, 2.75f, -6.55f, 0.35f, 2.3f, 1.05f), K(1, -4.7f, 1.6f, 2.7f, -6.55f, 0.35f, 2.3f, 1.1f)), L_SLEEP, 0},
    {B(43.25f), who_bed, KEYS(K(0, -5.6f, 1.35f, 3.3f, -5.5f, 0.90f, 4.5f, 1.0f), K(1, -5.6f, 1.35f, 3.4f, -5.5f, 0.90f, 4.5f, 1.05f)), L_SLEEP, 0},
    {B(44.5f), who_wake, KEYS(K(0, -4.8f, 1.2f, 2.75f, -6.5f, 0.65f, 2.22f, 1.05f), K(1, -4.95f, 1.2f, 2.7f, -6.6f, 0.75f, 2.22f, 1.05f)), L_LAMPS, 0},
    {B(47), who_plan, KEYS(K(0, -2.35f, 1.5f, 3.0f, -0.7f, 1.4f, 2.45f, 1.05f), K(1, -2.2f, 1.5f, 2.9f, -0.7f, 1.42f, 2.45f, 1.05f)), L_LAMPS, 0},
    // ---- the bar
    {B(49), who_bar, KEYS(K(0, 4.7f, 1.6f, 4.7f, 2.1f, 0.85f, 7.1f, 1.05f), K(1, 3.6f, 1.5f, 4.4f, 2.1f, 0.85f, 7.1f, 1.05f)), L_BAR, 0},
    {B(50.5f), who_bar, KEYS(K(0, 4.10f, 1.78f, 8.15f, 3.2f, 1.2f, 7.35f, 0.98f), K(1, 4.05f, 1.74f, 8.08f, 3.2f, 1.2f, 7.35f, 1.04f)), L_BAR, 0},
    {B(52), who_crates, KEYS(K(0, 3.75f, 1.75f, 8.75f, 4.6f, 0.75f, 7.5f, 0.80f), K(1, 3.75f, 1.65f, 8.65f, 4.6f, 0.80f, 7.5f, 0.85f)), L_PARTY, 0},
    {B(53.5f), who_crates, KEYS(K(0, 3.9f, 1.5f, 8.45f, 4.5f, 1.05f, 7.2f, 0.95f), K(1, 3.95f, 1.5f, 8.35f, 4.5f, 1.1f, 7.2f, 1.0f)), L_PARTY, 0},
    {B(55), who_hats, KEYS(K(0, 3.6f, 1.75f, 3.25f, 2.4f, 1.15f, 5.6f, 0.92f), K(1, 3.45f, 1.75f, 3.3f, 2.4f, 1.2f, 5.6f, 0.95f)), L_PARTY, SMALL},
    // ---- ten to one
    {T_COUNT - 0.02f, who_hats, KEYS(K(0, 3.35f, 1.6f, 3.25f, 2.4f, 2.0f, 5.6f, 0.82f), K(1, 3.25f, 1.6f, 3.3f, 2.4f, 2.0f, 5.6f, 0.86f)), L_COUNT, SMALL},
    {B(58), who_out, KEYS(K(0, 5.0f, 1.5f, -2.4f, 3.75f, 1.65f, 0.4f, 1.0f), K(1, 5.2f, 1.5f, -2.8f, 3.75f, 1.65f, 0.2f, 1.0f)), L_STREET_COUNT, 0},
    {B(59), who_out, KEYS(K(0, 8.2f, 1.5f, -4.3f, 3.2f, 2.4f, -1.6f, 1.05f), K(1, 8.4f, 1.5f, -4.7f, 3.0f, 2.4f, -1.8f, 1.05f)), L_STREET_COUNT, 0},
    {B(60), who_crowd_count, KEYS(K(0, 0.7f, 1.4f, -1.0f, 2.1f, 2.3f, -4.6f, 0.85f), K(1, 1.1f, 1.4f, -1.2f, 2.2f, 2.3f, -4.6f, 0.85f)), L_STREET_COUNT, 0},
    // "two, one": close to the one with the bubbly, low, the roof and the sky over his shoulder. One line on to
    // a beat after midnight (the same speed in both rows): the cork and the foam, and the first burst over the roof
    {B(61), who_crowd_count, KEYS(K(0, 6.7f, 0.78f, -5.0f, 3.2f, 3.05f, -3.0f, 0.85f), K(1, 6.305f, 0.748f, -4.605f, 3.2f, 3.105f, -3.0f, 0.85f)), L_STREET_COUNT, SMALL},
    // ---- midnight
    {T_MIDNIGHT - 0.02f, who_midnight, KEYS(K(0, 6.305f, 0.748f, -4.605f, 3.2f, 3.105f, -3.0f, 0.85f), K(1, 6.2f, 0.74f, -4.5f, 3.2f, 3.12f, -3.0f, 0.85f)), L_FIRE, SMALL},
    {T_MIDNIGHT + BEAT, who_midnight, KEYS(K(0, 2.4f, 1.287f, -10.27f, 2.4f, 5.426f, 0, 0.90f), K(1, 2.4f, 1.2f, -9.4f, 2.4f, 5.6f, 0, 0.90f)), L_FIRE, SMALL},  // from behind, all of the sky
    {B(64), who_midnight, KEYS(K(0, 0.1f, 1.35f, -1.0f, 0.7f, 2.1f, -4.6f, 0.85f), K(1, 0.6f, 1.35f, -1.2f, 0.8f, 2.2f, -4.6f, 0.85f)), L_FIRE, SMALL},
    {B(65), who_midnight, KEYS(K(0, 0.4f, 0.7f, -7.2f, 2.2f, 4.2f, 0, 0.85f), K(1, 1.7f, 0.8f, -7.4f, 2.6f, 5.0f, 0, 0.85f)), L_FIRE, SMALL},
    {B(67.5f), who_board, KEYS(K(0, 2.6f, 1.25f, -5.7f, 2.3f, 1.25f, -1.9f, 1.15f), K(1, 2.3f, 1.15f, -4.9f, 2.3f, 1.2f, -1.9f, 1.15f)), L_FIRE, SMALL},
    {B(69.5f), who_midnight, KEYS(K(0, 4.6f, 1.3f, -9.6f, 3.2f, 5.2f, 0, 0.88f), K(1, 4.0f, 1.2f, -9.9f, 2.8f, 6.0f, 0, 0.85f)), L_FIRE, SMALL},
    // ---- the largest
    {T_CARB_FILM, who_street_dance_south, KEYS(K(0, -3.4f, 0.65f, -7.4f, 0.2f, 2.8f, -0.8f, 0.78f), K(1, -2.8f, 0.6f, -7.6f, 0.8f, 2.9f, -0.8f, 0.78f)), L_FIRE, SMALL},  // the churn fires at the left, the largest go up over the roof
    {B(72.5f), who_street_dance, KEYS(K(0, 5.3f, 1.2f, -1.5f, 3.6f, 2.0f, -4.6f, 0.85f), K(1, 4.6f, 1.2f, -1.3f, 3.4f, 2.1f, -4.6f, 0.85f)), L_FIRE, SMALL},
    {B(73.5f) - BEAT, who_street_dance_south, KEYS(K(0, -0.4f, 0.6f, -7.9f, 1.9f, 4.6f, -1.0f, 0.8f), K(1, 1.0f, 0.6f, -8.2f, 2.3f, 4.8f, -1.0f, 0.8f)), L_FIRE, SMALL},
    {B(75) - BEAT, who_street_dance, KEYS(K(0, -1.0f, 1.3f, -10.2f, -1.0f, 6.4f, 0, 0.82f), K(1, -1.0f, 1.3f, -9.7f, -1.0f, 6.6f, 0, 0.82f)), L_FIRE, SMALL},
    {B(76), who_street_dance, KEYS(K(0, 3.4f, 1.2f, -10.2f, 3.4f, 6.4f, 0, 0.82f), K(1, 4.0f, 1.2f, -10.0f, 4.0f, 6.4f, 0, 0.82f)), L_FIRE, SMALL},
    // the crane: up out of the crowd, past the white band of the roof, at the top on the three of bar 78; then it hangs over the street
    {B(77.25f), who_street_dance, KEYS(K(0, 2.6f, 1.2f, -6.4f, 2.2f, 2.6f, 0, 0.80f), K(0.22f, 2.5f, 3.0f, -8.0f, 2.2f, 3.6f, 3.0f, 0.76f), K(0.43f, 2.2f, 6.5f, -11.5f, 2.2f, 5.0f, 6.0f, 0.72f), K(1, 2.1f, 6.8f, -12.0f, 2.2f, 5.1f, 6.0f, 0.72f)), L_FIRE, SMALL},
    // ---- the first days of the year
    {B(79), who_after, KEYS(K(0, 2.6f, 1.5f, -8.2f, 2.4f, 4.2f, 0, 0.95f), K(1, 2.8f, 1.6f, -8.9f, 2.4f, 4.2f, 0, 0.95f)), L_AFTER, 0},
    {B(80.5f), who_new_year, KEYS(K(0, -3.95f, 1.45f, 2.85f, -2.9f, 0.6f, 0.9f, 1.15f), K(1, -3.85f, 1.45f, 2.8f, -2.9f, 0.6f, 0.9f, 1.15f)), L_SLEEP, 0},
    {B(81.5f), who_new_year, KEYS(K(0, -6.1f, 1.45f, 3.55f, -6.85f, 0.40f, 2.25f, 1.0f), K(1, -6.2f, 1.40f, 3.45f, -6.85f, 0.40f, 2.25f, 1.05f)), L_SLEEP, 0},
    {B(83), who_yolo, KEYS(K(0, 2.6f, 1.45f, 3.6f, -0.2f, 1.25f, 3.1f, 1.0f), K(1, 2.3f, 1.4f, 3.6f, -0.2f, 1.25f, 3.1f, 1.0f)), L_PARTY, 0},
    {B(84), who_yolo_all, KEYS(K(0, 4.3f, 1.7f, 3.35f, 2.2f, 1.2f, 5.4f, 0.9f), K(1, 3.9f, 1.6f, 3.35f, 2.2f, 1.25f, 5.4f, 0.95f)), L_PARTY, SMALL},
    // ---- the card
    {T_CARD, who_card, KEYS(K(0, 4.85f, 1.45f, -3.85f, 2.0f, 1.70f, -1.5f, 0.88f), K(1, 4.55f, 1.45f, -3.35f, 1.95f, 1.70f, -1.4f, 0.86f)), L_CARD, STEADY | SMALL},
};
// The hidden one: the camera is in your hands
static const shot_t flying = {0, who_fly, KEYS(K(0, 0, 0, 0, 0, 0, 1, 0.85f), K(1, 0, 0, 0, 0, 0, 1, 0.85f)), L_PARTY, SMALL};
// After the film, on the badge: the sky is the keyboard's
static const shot_t encore = {0, who_midnight, KEYS(K(0, 2.4f, 1.3f, -10.2f, 2.4f, 5.8f, 0, 0.86f)), L_FIRE, SMALL};
#define SHOTS ((int)(sizeof(shots) / sizeof(shots[0])))

// Between keys: a smooth line through all of them
static float through(const key_t_* k, int n, int i, float u, int f) {
#define V(j) (((const float*)&k[j])[1 + f])
    const float a = V(i), b = V(i + 1), w = k[i + 1].u - k[i].u;
    const float ma = i > 0 ? (b - V(i - 1)) / (k[i + 1].u - k[i - 1].u) * w : b - a, mb = i + 2 < n ? (V(i + 2) - a) / (k[i + 2].u - k[i].u) * w : b - a;
    const float s = (u - k[i].u) / w, s2 = s * s, s3 = s2 * s;
    return a * (2 * s3 - 3 * s2 + 1) + ma * (s3 - 2 * s2 + s) + b * (3 * s2 - 2 * s3) + mb * (s3 - s2);
#undef V
}
static const shot_t* camera(float t, float pos[3], float at[3], float* focal) {
    int k = 0;
    while (k < SHOTS - 1 && t >= shots[k + 1].t) k++;
    const shot_t* s   = &shots[k];
    const float   end = k < SHOTS - 1 ? shots[k + 1].t : T_END;
    float         u   = clampf((t - s->t) / (end - s->t), 0, 1);
    if (end - s->t > 4 && !(s->how & STEADY)) u = mixf(u, smooth(0, 1, u), 0.6f);  // a long one starts and stops softly
    int i = 0;
    while (i < s->keys - 2 && u >= s->key[i + 1].u) i++;
    float v[7];
    for (int f = 0; f < 7; f++) v[f] = through(s->key, s->keys, i, u, f);
    memcpy(pos, v, 12), memcpy(at, v + 3, 12), *focal = v[6];
    if (s->how & ALONG) pos[0] += new_at.x, pos[2] += new_at.z, at[0] += new_at.x, at[2] += new_at.z;
    return s;
}

// The sizes: 2 and 2.5 times to the panel. The words are always 800x480.
#define SMALL_W 320
#define SMALL_H 192
static int size_rule;
static struct {
    const uint16_t* fb;
    int             w, h;
} sizes[4];  // of the last pictures
static int nsizes;

void story_set_size(int which) {
    size_rule = which;
}
void story_size(const uint16_t* fb, int* w, int* h) {
    *w = DEMO_W, *h = DEMO_H;
    for (int i = 0; i < 4; i++)
        if (sizes[i].fb == fb && sizes[i].w > 0) *w = sizes[i].w, *h = sizes[i].h;
}
static void choose_size(const uint16_t* fb, int crowded, int* w, int* h) {  // crowded < 0: large, whatever the rule
    const int small = crowded >= 0 && (size_rule == STORY_SMALL || (size_rule == STORY_AS_PLANNED && crowded));
    int       i     = 0;
    while (i < 4 && sizes[i].fb != fb) i++;
    if (i == 4) i = nsizes++ & 3;
    *w = sizes[i].w = small ? SMALL_W : DEMO_W, *h = sizes[i].h = small ? SMALL_H : DEMO_H;
    sizes[i].fb = fb;
}

// ---------------------------------------------------------------- what glows

#define MAX_P 620
#define FIRE_SHOWN 500  // src/stage.c shows 512 of them
static render_particle_t parts[MAX_P];
static int               np;

static void part(float x, float y, float z, float size, uint16_t colour, float strength) {
    if (np >= MAX_P || strength <= 0.012f) return;
    render_particle_t* p = &parts[np++];
    p->pos[0] = x, p->pos[1] = y, p->pos[2] = z;
    p->size     = size;
    p->colour   = colour;
    p->strength = (uint8_t)(minf(strength, 1) * 255);
}

// ---- The fireworks. Each burst is a line in a table that is made once; where
// its stars are is worked out from its age alone.
enum { F_PEONY, F_CHRYS, F_WILLOW, F_RING, F_PALM, F_CRACKLE, F_INVADER, F_PAC, F_2027, F_KINDS };
enum { C_RED, C_GOLD, C_GREEN, C_BLUE, C_PINK, C_CYAN, C_WHITE, C_ORANGE, C_COLOURS };
static const float fire_c[C_COLOURS][3] = {{1, 0.22f, 0.16f}, {1, 0.72f, 0.25f}, {0.30f, 1, 0.35f}, {0.35f, 0.50f, 1}, {1, 0.32f, 0.80f}, {0.25f, 0.95f, 1}, {1, 0.96f, 0.88f}, {1, 0.48f, 0.12f}};
typedef struct {
    float   t, pos[3], r;  // when and where it bursts, how wide it gets (metres)
    uint8_t kind, c, c2;
    uint8_t heard;  // the encore's and the flight's: its sounds are queued
    float   light;  // on the street
} burst_t;
#define MAX_BURST 96
SLOW_RAM static burst_t film_burst[MAX_BURST];
static int     film_bursts;
static burst_t *burst = film_burst;  // the film's, or the encore's
static int     nburst;
// The encore: after the card, as long as somebody presses keys
#define OWN_MAX 24
static struct {
    int      on, n, by_itself, rockets;
    uint32_t start, last;  // ms
    burst_t  own[OWN_MAX];
} play;
static uint32_t waiting, wait_ms;  // to midnight, while the film waits for it: whole seconds (the clock), ms (the LEDs)
static uint32_t party_ms;          // story_party's time: its rockets keep to a grid from there, the same on every badge
// A rocket of one's own, `now` seconds on the encore's or the flight's clock
static void rocket(float now, int key);
static struct {
    int      on, rockets;
    uint32_t start, last;        // ms
    float    pos[3], yaw, pitch;  // the eye
    float    v[5];               // how fast it goes: it glides
    float    mix;                // 0 to 1: from the light of the room before to this one's
    int      light, before;
    int      at_arcade;          // one can play: story_at_arcade()
    int      near_arcade;        // within 4 m of the machine, before it: the LEDs play its lights
    int      at_cat;             // one can pet it: story_at_cat()
    int      tour, cut;          // the tour's step, from 1; 0: none. It began with a cut, not a glide
    float    from[5];            // where the eye was when the step began: x, y, z, yaw, pitch
    float    step_time;          // seconds into the tour's step
    float    crackle;            // seconds to the next crackle of the sparkler in the street
} fly;
// ---- The tour: how the effects work, one thing at a time
#define CARB_AT 2.5f  // seconds into the step: the shot
#define SKY_AT 1.2f  // seconds into the step: the slow burst
typedef struct {
    float       s, eye[3], at[3];
    int         how;
    const char *what, *why;
} step_t;
#define SEE_ROOM   {4.30f, 1.80f, 3.70f}, {1.60f, 0.95f, 6.60f}
#define SEE_CAT    {0.55f, 1.55f, 6.20f}, {0.45f, 1.25f, 7.24f}
#define SEE_WINDOW {2.90f, 1.60f, -2.60f}, {1.10f, 1.40f, 0.00f}
#define SEE_STREET {2.40f, 1.10f, -7.60f}, {2.90f, 0.75f, -2.00f}
#define SEE_SKY    {2.40f, 1.40f, -7.80f}, {2.40f, 9.20f, 3.00f}
static const step_t tour[] = {
    {6, SEE_ROOM, HOW_ALL, "How it all works", "No GPU: two cores draw every pixel"},
    {6, SEE_ROOM, HOW_TILES, "Tiles", "Orange: core 1. Blue: core 2"},
    {5, SEE_ROOM, HOW_DEPTH, "Depth", "Light is near, dark is far away"},
    {5, SEE_ROOM, HOW_LAMPS, "Light, part 1", "The lamps, baked in Blender"},
    {5, SEE_ROOM, HOW_PARTY, "Light, part 2", "The party, baked on its own: it can beat"},
    {4, SEE_ROOM, HOW_ALL, "Light, together", "The two are added for each pixel"},
    {6.5f, SEE_CAT, HOW_PURR, "The purr is a formula", "The song is a file. All other sounds are code"},
    {5, SEE_WINDOW, HOW_NO_GLASS, "A window without a mirror", "Only a curtain"},
    {6, SEE_WINDOW, HOW_MIRROR, "What the glass adds", "Nurds, drawn again behind the wall"},
    {5, SEE_WINDOW, HOW_GLASS, "A window", "The two, mixed for each pixel"},
    {6, {1.35f, 1.55f, -0.50f}, {1.35f, 1.52f, 0}, HOW_ME, "And this is you", "Only the mirrors know that you are a drone"},
    {6, {0.55f, 1.85f, -1.60f}, {1.45f, 1.45f, -0.20f}, HOW_BODY, "Your body", "Nobody sees it, but for this tour"},
    {5, SEE_STREET, HOW_DRY, "A dry street", "It was a bit dull"},
    {5, SEE_STREET, HOW_PUDDLE, "Pink: water", "Found with the depth of each pixel"},
    {6, SEE_STREET, HOW_WET, "A wet street", "It mirrors the finished picture"},
    {8, SEE_SKY, HOW_STARS, "Fireworks: 90 points", "Their age says where they are"},
    {8, SEE_SKY, HOW_YEAR, "41 points", "And that is a year"},
    {8, {-2.4f, 1.2f, -6.4f}, {-2.0f, 0.70f, -2.9f}, HOW_CARBIDE, "Carbid", "A milk churn, water and a formula"},
    {9, {0.40f, 11.0f, -2.60f}, {-0.70f, 0, 4.60f}, HOW_HOUSE, "The whole house", "No roof, and nothing behind it"},
    {5, SEE_ROOM, HOW_ALL, "That is how", "Now fly on: WASD. Or F: land"},
};
#define STEPS ((int)(sizeof(tour) / sizeof(tour[0])))
static const float ME_AT[3] = {1.35f, 1.55f, -0.50f};  // the tour: before the window
// The eye is a small drone. Nobody sees it but the mirrors, and its shadow
static void drone(void) {
    const float s = sinf(fly.yaw), c = cosf(fly.yaw), back = 0.12f;
    pose_t      p;
    memset(&p, 0, sizeof(p));
    p.j[DR_ROOT].a[0] = 0.11f * fly.v[0], p.j[DR_ROOT].a[2] = -0.13f * fly.v[1];  // it leans the way it goes
    for (int i = 0; i < 4; i++) p.j[DR_PROP + i].a[1] = (i == 0 || i == 3 ? 1 : -1) * fmodf(N.ft * 61, 2 * PI) + i;
    if (how == HOW_BODY) {  // the tour: seen from outside, where the eye was one step ago
        p.j[DR_ROOT].a[0] = 0.06f * sinf(N.ft * 1.7f), p.j[DR_ROOT].a[2] = 0.10f * sinf(N.ft * 1.1f);
        put(DRONE, ME_AT[0] + 0.05f * sinf(N.ft * 1.1f), ME_AT[1] + 0.03f * sinf(N.ft * 2.3f), ME_AT[2], 0, &p);
        return;
    }
    put(DRONE, fly.pos[0] - s * back, fly.pos[1] - 0.015f, fly.pos[2] - c * back, fly.yaw, &p);
}
// Corks: the drone shoots them (B). They bounce off walls, floors and nurds
#define CORKS 6
static struct {
    float p[3], v[3], age;  // age: seconds; below 0: none
} cork[CORKS] = {{.age = -1}, {.age = -1}, {.age = -1}, {.age = -1}, {.age = -1}, {.age = -1}};
static int cork_next;
#define STARS 90
SLOW_RAM static float star[STARS][4];  // a direction, and how fast
static float life_of(int kind) {
    static const float l[F_KINDS] = {2.0f, 2.6f, 4.4f, 2.0f, 2.8f, 2.3f, 1.9f, 2.3f, 3.4f};
    return l[kind];
}
static void add_burst(float t, float x, float y, float z, float r, int kind, int c, int c2, float light) {
    if (burst == film_burst && nburst >= MAX_BURST) return;
    burst[nburst++] = (burst_t){t, {x, y, z}, r, (uint8_t)kind, (uint8_t)c, (uint8_t)c2, 0, light};
}
static int by_time(const void* a, const void* b) {
    const float d = ((const burst_t*)a)->t - ((const burst_t*)b)->t;
    return d < 0 ? -1 : d > 0;
}
static void fireworks_init(void) {
    for (int i = 0; i < STARS; i++) {  // spread evenly over a ball
        const float y = 1 - 2 * (i + 0.5f) / STARS, r = sqrtf(1 - y * y), a = i * 2.39996f;
        star[i][0] = r * cosf(a), star[i][1] = y, star[i][2] = r * sinf(a), star[i][3] = 0.86f + 0.28f * frand((uint32_t)i, 3);
    }
    nburst = 0;
    const float mx = (P_FIREWORKS_X0 + P_FIREWORKS_X1) * 0.5f, mz = P_FIREWORKS_Z0 + 1;
    // the first volley: one large on the stroke, behind the 2027. Then the sky is free
    add_burst(T_MIDNIGHT, mx, 19.0f, mz, 15.5f, F_CHRYS, C_PINK, C_CYAN, 1.0f);
    add_burst(B(62.5f), mx - 10, 18.0f, mz + 2, 10.0f, F_PEONY, C_RED, C_WHITE, 0.6f);
    add_burst(B(62.75f), mx + 10, 18.5f, mz + 2, 10.0f, F_PEONY, C_GREEN, C_CYAN, 0.6f);
    add_burst(B(63), mx - 1, 20.0f, mz, 14.5f, F_CHRYS, C_GOLD, C_ORANGE, 1.0f);
    add_burst(B(63.5f), mx + 8, 18.5f, mz, 12.0f, F_PEONY, C_BLUE, C_PINK, 0.7f);
    add_burst(B(63.5f) + BEAT, mx - 8, 19.0f, mz, 10.0f, F_RING, C_PINK, C_WHITE, 0.5f);
    // over the houses across the road, for who looks at the faces
    for (int i = 0; i < 8; i++) {
        static const struct {
            float   bar, x, y;
            uint8_t kind, c, c2;
        } f[8] = {{63.7f, 3, 17, F_PEONY, C_CYAN, C_WHITE}, {64, -2, 18, F_CHRYS, C_GOLD, C_ORANGE}, {64.25f, 6, 16, F_PEONY, C_PINK, C_RED}, {64.6f, 1, 18, F_PEONY, C_GREEN, C_CYAN},
                  {72.35f, 2, 18, F_CHRYS, C_GOLD, C_RED}, {72.6f, -5, 17, F_PEONY, C_CYAN, C_BLUE}, {72.85f, 7, 17, F_PEONY, C_PINK, C_ORANGE}, {73.0f, 0, 19, F_CHRYS, C_GREEN, C_WHITE}};
        add_burst(B(f[i].bar), f[i].x, f[i].y, -27.0f, 9.0f, f[i].kind, f[i].c, f[i].c2, 0.5f);
    }
    // the chorus: one every beat and a half
    static const uint8_t kinds[10] = {F_PEONY, F_CHRYS, F_RING, F_CRACKLE, F_PEONY, F_WILLOW, F_PALM, F_PEONY, F_CRACKLE, F_RING};
    for (int i = 2; i < 19; i++) {
        const uint32_t s = (uint32_t)i;
        const int      c = (i * 3 + 1) % C_COLOURS;
        add_burst(B(64 + i * 0.375f), mx + (i & 1 ? 1 : -1) * (2 + 8 * frand(s, 21)), 16.0f + 6 * frand(s, 22), mz + 4 * frand(s, 23), 9.0f + 4 * frand(s, 24), kinds[i % 10], c, (c + 2) % C_COLOURS, 0.65f + 0.2f * (i % 2 == 0));
    }
    // the largest: three at once on each bar line, over all of the sky, others
    // on the beats between. Three bars have a picture instead
    for (int bar = 0; bar < 8; bar++) {
        const float t = B(71 + bar);
        static const uint8_t big[8] = {F_CHRYS, F_PEONY, F_CHRYS, F_WILLOW, F_INVADER, F_PAC, F_2027, F_WILLOW}, col[8] = {C_GOLD, C_PINK, C_CYAN, C_GOLD, C_GREEN, C_GOLD, C_GOLD, C_GOLD};
        static const uint8_t left[8] = {C_RED, C_CYAN, C_GOLD, C_GOLD, 0, 0, 0, C_GOLD}, right[8] = {C_GREEN, C_GOLD, C_PINK, C_GOLD, 0, 0, 0, C_GOLD};
        const int   flat = big[bar] >= F_INVADER;
        const float fx   = big[bar] == F_PAC ? 1.0f : big[bar] == F_2027 ? 0.3f : -3.0f;
        add_burst(t + (flat ? 0 : 0.06f), mx + (flat ? fx : 0), flat ? (big[bar] == F_2027 ? 11.0f : 19.0f) : 20.0f, mz, flat ? (big[bar] == F_2027 ? 9.5f : 13.0f) : 17.0f, big[bar], col[bar], flat ? C_WHITE : (bar * 3 + 4) % C_COLOURS, 1.0f);
        if (!flat) {
            const int k = big[bar] == F_WILLOW ? F_WILLOW : F_PEONY;
            add_burst(t, mx - 14, 18.0f, mz + 2, 12.6f, k, left[bar], C_WHITE, 0.4f);
            add_burst(t + 0.03f, mx + 14, 18.0f, mz + 2, 12.6f, k, right[bar], C_WHITE, 0.4f);
        }
        if (bar == 7) continue;
        for (int i = 1; i < 4; i++) {
            const uint32_t s = (uint32_t)(bar * 4 + i);
            const int      k = kinds[(s * 3) % 10];
            if ((flat && i < 3) || (bar == 3 && i > 1)) continue;  // the picture is looked at: nothing over it
            add_burst(t + i * BEAT, mx + (s & 1 ? -1 : 1) * (flat || bar == 3 ? 16 : 5 + 7 * frand(s, 31)), 16.0f + 6 * frand(s, 32), mz + 4 * frand(s, 33), 9.5f + 3 * frand(s, 34), k == F_WILLOW ? F_PEONY : k, (int)(s * 5) % C_COLOURS,
                      (int)(s * 5 + 3) % C_COLOURS, 0.6f);
            if (i == 2 && !flat) add_burst(t + i * BEAT + 0.02f, mx + (s & 1 ? 1 : -1) * 10, 17.0f + 3 * frand(s, 35), mz, 11.0f, F_PEONY, (int)(s * 5 + 2) % C_COLOURS, (int)(s * 5 + 4) % C_COLOURS, 0.4f);
        }
    }
    // the last ones, slow and gold
    add_burst(B(79.25f), mx - 4, 19.0f, mz, 12.0f, F_WILLOW, C_GOLD, C_GOLD, 0.4f);
    add_burst(B(79.75f), mx + 7, 17.0f, mz + 2, 9.0f, F_WILLOW, C_GOLD, C_GOLD, 0.3f);
    // while the card is there: behind the eye, only their light comes by
    for (int i = 0; i < 5; i++) add_burst(T_CARD + 0.9f + 2.6f * i, 0, 17, -40, 9.0f, F_WILLOW, (int)((uint8_t[5]){C_GOLD, C_CYAN, C_PINK, C_GREEN, C_GOLD}[i]), C_WHITE, 0.28f);
    qsort(burst, (size_t)nburst, sizeof(burst[0]), by_time);
    film_bursts = nburst;
}

// The light of all of them on the street now, and the brightest
static int behind(const float* o) {  // the houses across the road have fireworks too
    return (o[0] - N.eye[0]) * N.ahead[0] + (o[2] - N.eye[2]) * N.ahead[1] < 0;
}
static float fire_light(float t) {
    float sum = 0, best = 0;
    burst_best = -1;
    memset(burst_rgb, 0, sizeof(burst_rgb));
    for (int i = 0; i < nburst; i++) {
        const float a = t - burst[i].t;
        if (a < 0 || a > 2.5f) continue;
        const float quick = burst[i].kind == F_WILLOW || burst[i].kind == F_PALM ? 1.8f : 2.8f;
        float       k = burst[i].light * smooth(-0.001f, 0.05f, a) * expf(-a * quick);
        if (burst[i].kind == F_CRACKLE && a > 0.8f) k += burst[i].light * 0.35f * frand((uint32_t)(t * 25), 91) * (1 - smooth(1.5f, 2.2f, a));
        sum += k;
        if (k > best && !behind(burst[i].pos)) best = k, burst_best = i;
        for (int j = 0; j < 3; j++) burst_rgb[j] += k * (0.45f + 0.55f * fire_c[burst[i].c][j]);
    }
    return sum;
}

// Pictures of stars, seen from the street: a nurd's fireworks
static const char* const invader_px[8] = {"..#.....#..", "...#...#...", "..#######..", ".##.###.##.", "###########", "#.#######.#", "#.#.....#.#", "...##.##..."};
static const char* const pac_px[9] = {"..#####..", ".#######.", "####.####", "######...", "####.....", "######...", "#########", ".#######.", "..#####.."};
static const char* const year_px[5] = {"###.###.###.###", "..#.#.#...#...#", "###.#.#.###..#.", "#...#.#.#....#.", "###.###.###..#."};  // 41 stars

static void one_burst(const burst_t* f, float a) {
    const float life = life_of(f->kind), old = a / life;
    const float *c = fire_c[f->c], *c2 = fire_c[f->c2];
    const float young = expf(-a * 5);  // white hot at first
    const uint16_t head = rgbf(c[0] + young, c[1] + young, c[2] + young), tail = rgbf(c[0] * 0.85f, c[1] * 0.7f, c[2] * 0.7f), other = rgbf(c2[0] + young, c2[1] + young, c2[2] + young);
    const float fade = 1 - smooth(f->kind >= F_INVADER ? 0.7f : 0.42f, 1, old);
    const float *o = f->pos;
    if (a < 0.5f) {  // the flash itself
        part(o[0], o[1], o[2], f->r * (0.35f + a), rgbf(0.3f + 0.7f * c[0], 0.3f + 0.7f * c[1], 0.3f + 0.7f * c[2]), 0.75f * expf(-a * 9));
        part(o[0], o[1], o[2], f->r * 0.12f, 0xFFFF, expf(-a * 12));
    }
    if (f->kind >= F_INVADER) {  // a picture of stars
        if (np > FIRE_SHOWN - (f->kind == F_2027 ? 45 : 100)) return;  // it fades, and new ones want the place
        const int          shut = f->kind == F_PAC && fmodf(a, 0.45f) < 0.16f;  // he eats
        const int          year = f->kind == F_2027;  // the year: it must read within the bar, so it opens fast and falls slowly
        const char* const* px = f->kind == F_PAC ? pac_px : year ? year_px : invader_px;
        const int          rows = f->kind == F_PAC ? 9 : year ? 5 : 8, cols = f->kind == F_PAC ? 9 : year ? 15 : 11;
        const float        e = 1 - expf(-a * (year ? 7.0f : 3.2f)), step = f->r * 2 / (year ? 14 : 11) * e, fall = (year ? 0.12f : 0.25f) * a * a;
        for (int r = 0; r < rows; r++)
            for (int i = 0; i < cols; i++) {
                if (px[r][i] != '#' && !(shut && r >= 2 && r <= 6 && i > 4 && i < 9 && i + abs(r - 4) / 2 < 9)) continue;
                const float w = 0.85f + 0.15f * sinf(a * 14 + r * 3 + i * 5);
                part(o[0] + (i - (cols - 1) * 0.5f) * step, o[1] + ((rows - 1) * 0.5f - r) * step - fall, o[2], (0.5f + 0.6f * e) * (year ? 0.8f : 1), head, fade * w);
            }
        for (int i = 0; f->kind == F_PAC && i < 3; i++)  // what he eats next
            if (a < 0.9f + i * 0.45f) part(o[0] + (6.2f + i * 2.6f - a * 2.2f) * step, o[1] - fall, o[2], 0.9f, 0xFFFF, smooth(0.2f, 0.5f, a));
        return;
    }
    // Trails: where each star was a little while ago. Few when there is much already.
    int trail = f->kind == F_CHRYS ? (a > 1.1f ? 2 : 4) : f->kind == F_WILLOW ? 5 : f->kind == F_PALM ? 7 : 2;
    int every = f->kind == F_WILLOW ? 2 : f->kind == F_PALM ? 9 : f->kind == F_CHRYS ? (f->r > 12 ? 1 : 2) : f->r < 12.5f && f->t > T_DROP2 - 0.1f ? 2 : 1;
    // The stage shows 512 at most. What does not fit gets thinner, all round,
    // the older ones first: they come last
    if (f->kind == F_CHRYS && f->r > 16) trail = 2;
    while (np + (STARS + every - 1) / every * trail > FIRE_SHOWN) {
        if (trail > 1) trail--;
        else if (++every > 3) return;
    }
    const float drag = f->kind == F_WILLOW ? 1.5f : f->kind == F_PALM ? 1.7f : 2.4f, g = f->kind == F_WILLOW ? 1.9f : f->kind == F_PALM ? 2.4f : 1.3f;
    const float back = f->kind == F_WILLOW ? 0.14f : f->kind == F_PALM ? 0.06f : 0.07f;
    float e[7], fall[7], k[7];
    for (int n = 0; n < trail; n++) {
        const float b = maxf(0, a - n * back);
        e[n] = f->r * (1 - expf(-b * drag)), fall[n] = g * (b - (1 - expf(-b * 1.2f)) / 1.2f) * 1.5f;
        k[n] = fade * (1 - n / (float)trail) * (n ? 0.7f : 1);
        if (a < 0.16f) k[n] *= n ? 0 : 0.25f + a * 4.7f;  // the flash is enough
    }
    const uint32_t seed = (uint32_t)(f->t * 16);
    for (int i = 0; i < STARS; i += every) {
        const float* d = star[(i + seed) % STARS];
        float        x = d[0], y = d[1], z = d[2], s = d[3];
        uint16_t     col = head;
        float        size = f->r > 14.6f ? 0.66f : f->r > 12 ? 0.58f : 0.42f, kk = 1;
        if (f->kind == F_RING) {
            if (i < 56) {  // a ring, tilted
                const float q = i * (2 * PI / 56), u = 0.35f + 0.6f * frand(seed, 5), v = 0.5f * frand(seed, 6);
                x = cosf(q), y = sinf(q) * u + x * v, z = sinf(q) * 0.5f, s = 1;
            } else s *= 0.42f, col = other;
        } else if (f->kind == F_PEONY && i % (3 * every) == 0) s *= 0.5f, col = other;
        else if (f->kind == F_CHRYS && old > 0.5f) kk = 0.75f + 0.5f * sinf(a * 34 + i * 2.4f);
        else if (f->kind == F_PALM) {
            const float q = i * (2 * PI / STARS) + seed;
            x = cosf(q), y = 0.60f + 0.3f * d[1], z = sinf(q) * 0.6f, s = 1, size = 0.70f;
        } else if (f->kind == F_CRACKLE && old > 0.45f) {
            kk = frand((uint32_t)(i * 31) + (uint32_t)(a * 25), seed) > 0.70f ? 2.5f : 0.10f, col = 0xFFFF;
        } else if (f->kind == F_PEONY && old > 0.6f) kk = 0.6f + 0.6f * sinf(a * 40 + i * 2.4f);
        for (int n = 0; n < trail; n++)
            part(o[0] + x * s * e[n], o[1] + y * s * e[n] - fall[n], o[2] + z * s * e[n], n ? size * (f->kind == F_PALM ? 1 - n * 0.1f : 0.62f) : size, n ? tail : col, k[n] * kk);
    }
}
static float sky_t;  // the fireworks' clock: N.ft; in the tour's slow ones another
static void fireworks(float t) {
    // the newest first: when there are too many, the old ones lose
    for (int i = nburst - 1; i >= 0; i--) {
        const burst_t* f = &burst[i];
        const float    a = t - f->t;
        if (a >= life_of(f->kind) || behind(f->pos)) continue;
        if (a >= 0) {
            one_burst(f, a);
            continue;
        }
        const float up = 1.25f;  // the rocket, from behind the house
        if (a < -up) continue;
        const float x0 = f->pos[0] * 0.8f + 0.8f;
        for (int n = 0; n < 7; n++) {
            const float u = (a + up) / up - n * 0.035f;
            if (u < 0) break;
            const float h = 1 - (1 - u) * (1 - u) * 0.9f - 0.1f * (1 - u);
            part(mixf(x0, f->pos[0], u) + (n ? 0.10f * sinf(n * 9 + t * 30) : 0), f->pos[1] * h, f->pos[2], n ? 0.15f : 0.26f, n ? rgbf(1, 0.55f, 0.2f) : rgbf(1, 0.9f, 0.7f), 1 - n * 0.13f);
        }
    }
    // the smoke they leave, lit by the next ones
    const float smoke = play.on || fly.on ? 0.6f : smooth(T_MIDNIGHT + 2, T_MIDNIGHT + 8, t) * (1 - 0.8f * smooth(T_CARD, T_END, t));
    for (int i = 0; i < 5 && smoke > 0; i++) {
        const float k = smoke * (0.07f + 0.10f * N.flash), drift = fmodf(t * 0.35f + i * 5.3f, 26) - 13;
        part(2 + drift, 12.5f + 2.5f * sinf(i * 2.1f + t * 0.1f), 16, 4.2f, rgbf(0.55f, 0.52f, 0.60f), k * (1 - fabsf(drift) / 13));
    }
}

static const float bulb_c[5][3] = {{1.0f, 0.62f, 0.25f}, {1.0f, 0.22f, 0.30f}, {0.30f, 1.0f, 0.42f}, {0.30f, 0.58f, 1.0f}, {1.0f, 0.86f, 0.35f}};
static void bulbs(void) {
    const float(*bulb)[4];
    const int   n = set_bulbs(&bulb), beat = (int)floorf(N.b);
    for (int i = 0; i < n; i++) {
        const float* b = bulb[i];
        const float* c = bulb_c[(int)b[3] % 5];
        const float  dx = b[0] - N.eye[0], dy = b[1] - N.eye[1], dz = b[2] - N.eye[2];
        if (dx * dx + dy * dy + dz * dz < 1.2f || !set_sees(N.eye, b, 0.05f, N.what)) continue;  // not on the lens
        const float on = N.lamps * N.fade, k = N.party && (i + beat) % 4 == 0 ? 0.55f + 0.45f * N.kick : 0.45f;
        part(b[0], b[1], b[2], 0.026f, rgbf(1, 0.95f, 0.85f), on);
        part(b[0], b[1], b[2], 0.13f, rgbf(c[0], c[1], c[2]), k * on);
    }
}
static void lanterns(void) {
    const float(*at)[3];
    const int   n = set_lanterns(&at);
    for (int i = 0; i < n; i++) {
        if (!set_sees(N.eye, at[i], 0.05f, N.what)) continue;
        const float big = i == 4 ? 0.9f : i == 5 ? 0.45f : 0.32f;
        part(at[i][0], at[i][1], at[i][2], big, i == 4 ? rgbf(0.75f, 0.80f, 1) : rgbf(1, 0.66f, 0.30f), 0.34f * N.fade);
    }
}

// Breath in the cold
static void breath(int who, float t, float k) {
    static const float mouth[3] = {0, 0.07f, 0.16f};
    float              m[3], f[3];
    const float        ahead[3] = {0, 0.05f, 0.55f};
    crew_point(who, B_HEAD, mouth, m), crew_point(who, B_HEAD, ahead, f);
    const float a = fmodf(t + frand((uint32_t)who, 8) * 2.4f, 2.4f) / 1.3f;
    if (a > 1) return;
    for (int i = 0; i < 2; i++) {
        const float u = clampf(a - i * 0.12f, 0, 1);
        part(mixf(m[0], f[0], u * 0.8f), mixf(m[1], f[1], u) + 0.10f * u, mixf(m[2], f[2], u * 0.8f), 0.05f + 0.11f * u, rgbf(0.75f, 0.80f, 0.95f), k * 0.30f * smooth(0, 0.15f, u) * (1 - u));
    }
}
static stage_actor_t* here[STAGE_ACTORS];
static int            nhere, who_here[STAGE_ACTORS];
static int            cold;  // they are in the street

// A little snow, in a block of air that goes along with the eye. A flake's
// place depends on the time only
#define SNOW_BOX 11.0f
static float wrapped(float v, float from) {  // v in from .. from + SNOW_BOX
    const float u = (v - from) / SNOW_BOX;
    return from + (u - floorf(u)) * SNOW_BOX;
}
static void snow(float t, int less) {
    const int   n = (N.t > T_MIDNIGHT - 1 && N.t < T_CARD ? 44 : 120) - less;  // the fireworks want the places; so do the smoke and the foam
    const float x0 = N.eye[0] + N.ahead[0] * 4.6f - SNOW_BOX / 2, z0 = N.eye[2] + N.ahead[1] * 4.6f - SNOW_BOX / 2;
    for (int i = 0; i < n; i++) {
        const float sway = 0.22f * sinf(t * (0.6f + frand((uint32_t)i, 41)) + i), down = 0.55f + 0.35f * frand((uint32_t)i, 42);
        const float x = wrapped(frand((uint32_t)i, 43) * SNOW_BOX + 0.35f * t + sway, x0), z = wrapped(frand((uint32_t)i, 44) * SNOW_BOX + 0.12f * t, z0);
        float       y = frand((uint32_t)i, 45) * 6.5f - down * t;
        y -= floorf(y / 6.5f) * 6.5f;
        const float dx = x - N.eye[0], dy = y - N.eye[1], dz = z - N.eye[2], far = sqrtf(dx * dx + dy * dy + dz * dz);
        if (z > -0.15f || far < 0.9f) continue;
        part(x, y, z, 0.021f, rgbf(0.88f, 0.92f, 1), N.fade * minf(1, 4.2f / far));
    }
}

// The bubbly: a puff at the pop, a second of spray out of the neck, then
// drops that run down the bottle and fall; the cork's trail
static void foam(void) {
    if (!bub.on || !N.outside) return;
    const float    u = bub.u, *m = bub.mouth, *a = bub.axis;
    const uint16_t white = rgbf(1, 0.97f, 0.86f);
    if (u >= 0 && u < 0.3f) part(m[0] + a[0] * 0.08f, m[1] + a[1] * 0.08f, m[2] + a[2] * 0.08f, 0.18f + 0.8f * u, white, 1 - u / 0.3f);
    for (int i = 0; i < 16 && u >= 0 && u < 1.15f; i++) {  // a stream, bent down by its weight
        const float d = fmodf(u * 3.2f + i / 16.0f, 1) * 0.5f, sp = 2.6f + 1.4f * frand((uint32_t)i, 61);
        const float jx = (frand((uint32_t)i, 62) - 0.5f) * 0.7f * d, jz = (frand((uint32_t)i, 63) - 0.5f) * 0.7f * d;
        part(m[0] + a[0] * sp * d + jx, m[1] + a[1] * sp * d - 4.9f * d * d, m[2] + a[2] * sp * d + jz, 0.045f + 0.10f * d, white, 0.8f * (1 - d / 0.5f) * (1 - smooth(0.85f, 1.15f, u)));
    }
    for (int i = 0; i < 5 && u > 0.5f && u < 3.0f; i++) {  // drops
        const float c = fmodf(u * 0.9f + i * 0.2f, 1), k = 0.55f * (1 - smooth(2.2f, 3.0f, u)) * smooth(0.5f, 0.7f, u);
        float       p[3];
        for (int j = 0; j < 3; j++) p[j] = m[j] - a[j] * 0.26f * minf(c, 0.6f) / 0.6f;
        if (c > 0.6f) p[1] -= 4.9f * (c - 0.6f) * (c - 0.6f) * 4;
        part(p[0], p[1], p[2], 0.016f, white, k);
    }
    for (int n = 0; n < 4 && u >= 0 && u < 0.9f; n++) {  // where the cork was
        float c[3];
        cork_at(maxf(0, u - n * 0.03f), c);
        part(c[0], c[1], c[2], n ? 0.025f : 0.035f, rgbf(1, 0.92f, 0.75f), (n ? 0.35f : 0.6f) * (1 - smooth(0.5f, 0.9f, u)));
    }
}
// The drone's corks, each with a short trail
static void corks(void) {
    for (int i = 0; i < CORKS; i++) {
        if (cork[i].age < 0) continue;
        const float *p = cork[i].p, *v = cork[i].v, k = 1 - smooth(5, 6, cork[i].age), sp = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        part(p[0], p[1], p[2], 0.022f, rgbf(1, 0.80f, 0.55f), k);
        for (int n = 1; n < 4 && sp > 1.5f; n++) part(p[0] - v[0] * 0.012f * n, p[1] - v[1] * 0.012f * n, p[2] - v[2] * 0.012f * n, 0.016f, rgbf(1, 0.88f, 0.70f), 0.4f * k / n);
        if (cork[i].age < 0.25f) part(p[0] - v[0] * cork[i].age, p[1] - v[1] * cork[i].age, p[2] - v[2] * cork[i].age, 0.06f + 0.5f * cork[i].age, rgbf(1, 0.97f, 0.86f), 0.5f * (1 - cork[i].age * 4));
    }
}
// A sparkler: a white hot tip on a wire that glows, sparks that fly off it and
// branch, and a warm glow on who holds it
static void sparkler_sparks(int who, float t, float k) {
    const float* hand = crew_bone(who, B_MATE);
    if (hand == NULL) return;
    const float end[3] = {hand[0], hand[1] - 0.25f, hand[2] - 0.08f};
    float       a[3], b[3];
    crew_point(who, B_FORE_R, hand, a), crew_point(who, B_FORE_R, end, b);
    const uint32_t tick = (uint32_t)(int32_t)(t * 25) + (uint32_t)who * 977;
    const float    flick = 0.75f + 0.25f * frand(tick, 101);
    part(b[0], b[1], b[2], 0.55f, rgbf(1, 0.70f, 0.32f), 0.26f * flick * k * N.fade);
    part(b[0], b[1], b[2], 0.10f, rgbf(1, 0.88f, 0.60f), 0.8f * flick * k * N.fade);
    part(b[0], b[1], b[2], 0.035f, 0xFFFF, k * N.fade);
    for (int i = 1; i < 4; i++) part(mixf(a[0], b[0], i * 0.25f), mixf(a[1], b[1], i * 0.25f), mixf(a[2], b[2], i * 0.25f), 0.010f, rgbf(0.75f, 0.45f, 0.30f), 0.45f * k * N.fade);
    for (int i = 0; i < 12; i++) {  // each spark lives a fifth of a second, then flies another way
        const float    c = t * 5.0f + i / 12.0f, n = floorf(c), u = c - n;
        const uint32_t s = (uint32_t)(int32_t)n * 31 + (uint32_t)(i * 7 + who * 131);
        const float    y = 1 - 2 * frand(s, 102), r = sqrtf(maxf(0, 1 - y * y)), q = 2 * PI * frand(s, 103), out = (0.10f + 0.16f * frand(s, 104)) * (1 - (1 - u) * (1 - u));
        part(b[0] + r * cosf(q) * out, b[1] + y * out - 0.05f * u * u, b[2] + r * sinf(q) * out, 0.015f, rgbf(1, 0.92f - 0.25f * u, 0.70f - 0.45f * u), (1.1f - u) * k * N.fade);
    }
}
// The churn fires: a flash as large as a car, then a shock of smoke that rolls
// out of the mouth and hangs over the street: white in the flash, then a dull
// grey, thin, that lights nothing. The film's is shorter and has fewer puffs
static void carbide_sparks(void) {
    const float a = carb_age, hang = carb_here ? 9.0f : 4.0f;
    const int   puffs = carb_here ? 14 : 8;
    if (a < 0 || a > hang || !N.outside) return;
    float m[3];
    churn_mouth(m);
    const float dx = sinf(CHURN_YAW), dz = cosf(CHURN_YAW);
    if (a < 0.35f) {
        const float k = expf(-a * 11);
        part(m[0] + dx * 0.7f, m[1] + 0.15f, m[2] + dz * 0.7f, 1.3f + 5 * a, rgbf(1, 0.86f - a, 0.62f - a), k);
        part(m[0] + dx * 0.2f, m[1], m[2] + dz * 0.2f, 0.55f, 0xFFFF, minf(1, 1.3f * k));
        part(m[0] + dx * 1.8f, m[1] + 0.25f, m[2] + dz * 1.8f, 1.0f + 2 * a, rgbf(1, 0.55f, 0.2f), 0.8f * k);
    }
    for (int j = 0; j < 3 && a < 1.3f; j++) {  // the ball draws a thin line of smoke behind it: one sees where it went
        float       high;
        const float b = maxf(0, a - 0.05f - j * 0.07f), way = CHURN_MOUTH + lid_way(b, &high);
        part(CHURN_X + dx * way, high, CHURN_Z + dz * way, 0.10f + 0.12f * b + 0.04f * j, rgbf(0.84f, 0.75f, 0.87f), 0.45f * (1 - a / 1.3f) * smooth(0, 0.06f, a));
    }
    const float w = expf(-a * 7);  // lit by the flash at first; from 0.3 s on hardly
    const uint16_t smoke = rgbf(0.84f + 0.16f * w, 0.75f + 0.11f * w, 0.87f - 0.32f * w);  // less green than grey: thin, 6 bits of green outlast 5 of red and blue
    for (int i = 0; i < puffs; i++) {
        const uint32_t n = (uint32_t)(carb_here ? i : i * 7 / 4);  // the film's: a spread of the same puffs
        const float    f = frand(n, 71), g = frand(n, 72), h = frand(n, 73);
        const float    out = (1.0f + 3.4f * f) * (1 - expf(-a * (3.0f + 2.5f * g)));
        const float    side = (g - 0.5f) * 1.8f * (1 - expf(-a * 1.2f)) + 0.15f * sinf(a * 0.8f + i);
        const float    roll = 0.22f * sinf(a * 1.1f + i * 2.3f) * (1 - expf(-a * 2));  // it rolls round itself
        const float    rise = 0.10f + (0.25f + 0.75f * h) * (1 - expf(-a * 0.55f)) + roll;  // it stays low, over the street
        const float    size = 0.30f + (0.75f + 0.8f * h) * (1 - expf(-a * 1.6f)) + 0.08f * a;
        const float    k = smooth(0, 0.05f, a) * ((carb_here ? 0.09f : 0.17f) + 0.05f * g + 0.36f * w) * (1 - smooth(hang / 3, hang, a));  // the film's fewer: a little more each
        part(m[0] + dx * out - dz * side + 0.10f * a, m[1] + rise, m[2] + dz * out + dx * side + roll * 0.4f, size, smoke, k);
    }
}

static int stars_from;  // where the fireworks begin in parts
static int all_sparks(void) {
    np = 0;
    const float t = N.t;
    if (N.lamps > 0) bulbs();
    lanterns();
    if (N.door > 0 && t < T_SPACE && N.outside) {  // the warm air in the doorway
        part(DOOR_X, 1.1f, P_HALL_Z0, 0.75f, rgbf(1, 0.62f, 0.26f), 0.16f * N.door);
        part(DOOR_X, 0.6f, P_HALL_Z0, 0.6f, rgbf(1, 0.58f, 0.22f), 0.14f * N.door);
    }
    if (t > T_DOOR - 1.0f && t < T_DOOR + 1 && N.outside)  // the hall's lamp goes on, behind the door's pane (the curtain's light: glints)
        part(DOOR_X, 1.50f, -0.04f, 0.40f, rgbf(1, 0.72f, 0.36f), 0.42f * smooth(T_DOOR - 1.0f, T_DOOR - 0.85f, t) * (1 - smooth(T_DOOR, T_DOOR + 0.5f, t)));
    for (int i = 0; cold && i < nhere; i++)
        if (who_here[i] < PEOPLE) breath(who_here[i], t, N.fade);
    if (t > B(50.4f) && t < B(52)) {  // the tap runs
        for (int i = 0; i < 12; i++) {
            const float u = (i + fmodf(t * 9, 1)) / 12;
            part(SPOUT_X + 0.002f * sinf(i * 4 + t * 20), mixf(P_BAR_H + 0.25f, P_BAR_H + 0.12f, u), SPOUT_Z, 0.013f, rgbf(1, 0.72f, 0.20f), 0.9f);
        }
    }
    // the fireworks last: there can be more of them than the stage shows
    if (play.on && play.by_itself) {  // the party after midnight: a rocket every few beats, more on the beat
        const float now = (N.t_ms_encore - play.start) / 1000.0f, at = (int32_t)(party_ms - play.start) / 1000.0f, behind = now - at - play.rockets * 1.1f;
        // back from the flight: not all that were missed at once; nor a long wait when a landing in the encore set the clock back
        if (behind > 2 || behind < -2) play.rockets = now > at ? (int)((now - at) / 1.1f) : 0;
        while (now > at + play.rockets * 1.1f) rocket(at + play.rockets * 1.1f, "qpwoeirutyalskdj z mnbvc"[(play.rockets * 5) % 24]), play.rockets++;
    }
    if (fly.on) corks();
    const int mine = np;
    for (int i = 0; i < nsparkler && N.outside; i++) sparkler_sparks(sparkler[i].who, t, sparkler[i].k);
    foam();
    carbide_sparks();
    if (N.outside) snow(play.on || fly.on || waiting ? 170 + N.ft : t, (np - mine) * 2 / 3);
    stars_from = np;
    if (N.outside && t > T_MIDNIGHT - 1.4f) fireworks(sky_t);
    return np;
}

// ---- What the windows mirror: the people, and lights. The panes are in one
// plane, so that a mirrored light is one behind the house.
#define GLINTS 160  // src/stage.c shows no more
SLOW_RAM static render_particle_t glint[GLINTS];
static int               nglint;
static void              glint_at(float x, float y, float z, float size, uint16_t colour, float k) {
    if (nglint >= GLINTS || k <= 0.01f) return;
    render_particle_t* p = &glint[nglint++];
    p->pos[0] = x, p->pos[1] = y, p->pos[2] = z;
    p->size = size, p->colour = colour, p->strength = (uint16_t)(minf(k, 1) * 256);
}
// The drone's lights in the mirror: white before, red behind. axis: 0 the
// mirror stands at x = at, 2 at z = at
static void drone_glints(int axis, float at) {
    if (!fly.on) return;
    for (int i = 0; i < 4; i++) {
        const float led[3] = {(i & 1 ? 1 : -1) * DRONE_ARM, -0.018f, (i < 2 ? 1 : -1) * (DRONE_ARM + 0.02f)};
        float       w[3];
        crew_point(DRONE, DR_ROOT, led, w);
        w[axis] = 2 * at - w[axis];
        glint_at(w[0], w[1], w[2], 0.022f, i < 2 ? rgbf(0.85f, 1, 0.95f) : rgbf(1, 0.12f, 0.08f), 0.9f * N.fade);
        glint_at(w[0], w[1], w[2], 0.055f, i < 2 ? rgbf(0.25f, 0.95f, 0.75f) : rgbf(1, 0.10f, 0.06f), 0.35f * N.fade);
    }
}
static int all_glints(void) {
    static const float lamp[3] = {P_STREET_LAMP};
    const float        t = N.t;
    nglint = 0;
    // The fireworks stand over the roof and too high for a true mirror: as if
    // low ones went off across the road
    const int stars = np - stars_from, step = stars / (GLINTS - 10) + 1;
    for (int i = stars_from; i < np; i += step) {
        const render_particle_t* p = &parts[i];
        if (p->pos[1] < 9) continue;
        glint_at(p->pos[0], 1.7f + (p->pos[1] - 18) * 0.24f, fabsf(p->pos[2]), p->size * 1.1f, p->colour, p->strength * (0.9f / 256) * N.fade);
    }
    glint_at(lamp[0], 2.4f, 2 * P_GLASS_Z - lamp[2], 0.45f, rgbf(0.85f, 0.90f, 1), (t < T_LIGHT || t > T_SPACE ? 0.30f : 0.0f) * N.fade);
    drone_glints(2, P_GLASS_Z);
    if (t > T_LIGHT && t < T_DOOR + 1) {  // a light in the curtain: somebody comes. Many soft ones: one alone is a ball
        const float k = 0.17f * smooth(T_LIGHT, T_LIGHT + 0.12f, t) * (1 - smooth(T_DOOR - 0.6f, T_DOOR, t));
        for (int i = 0; i < 8; i++) {
            glint_at(0.95f + 0.45f * (i % 4), 1.20f + 0.75f * (i / 4), P_GLASS_Z + 0.03f, 0.95f, rgbf(1, 0.80f, 0.42f), k);
            if (k > 0.01f) glint[nglint - 1].strength |= STAGE_LIT;
        }
    }
    return nglint;
}

static float glass_x, glass_side;  // the screens' plane now
static const stage_actor_t* passer;  // who walks by behind the curtain
SLOW_RAM static float pane_v[(int)(sizeof(p_panes) / sizeof(p_panes[0])) * 4][5];
static uint16_t pane_q[sizeof(p_panes) / sizeof(p_panes[0]) * 4];
static int      windows(stage_glass_t* g, const stage_tex_t* tex, float strength) {
    const int n = (int)(sizeof(p_panes) / sizeof(p_panes[0]));
    for (int i = 0; i < n * 4; i++) {
        const float* q = p_panes[i / 4];
        const int    c = i & 3;
        pane_v[i][0] = q[c == 1 || c == 2], pane_v[i][1] = q[2 + (c >> 1)], pane_v[i][2] = P_GLASS_Z, pane_q[i] = (uint16_t)i;
    }
    *g = (stage_glass_t){.z = P_GLASS_Z, .strength = strength, .sheen = 0.20f * N.fade, .glints = glint, .nglints = all_glints};
    g->panes = (stage_chunk_t){.verts = pane_v[0], .quads = pane_q, .nv = (uint16_t)(n * 4), .nq = (uint16_t)n, .tex = tex, .density = 1, .mode = STAGE_GLASS, .two_sided = 1};
    for (int i = 0; i < nhere; i++)
        if (here[i]->pos[2] < P_GLASS_Z && (who_here[i] < PEOPLE || who_here[i] == DRONE)) g->mirrors |= 1u << i;
        else if (here[i] == passer) g->behind |= 1u << i;
    return 1;
}

// The desks' screens: the row that faces the eye, as one plane. Who sits before
// them is in them, and the bulbs and the lamps
#define SCREEN_MID ((P_DESK_X0 + P_DESK_X1) * 0.5f)
static float    screen_v[12][5];
static uint16_t screen_q[12];
static int      screen_glints(void) {
    const float(*bulb)[4];
    const int    n = set_bulbs(&bulb);
    const float  x = 2 * glass_x;
    nglint       = 0;
    for (int i = 0; i < n; i++) {
        const float* b = bulb[i];
        const float* c = bulb_c[(int)b[3] % 5];
        if ((b[0] - glass_x) * glass_side < 0.3f) continue;  // only those before the screens
        glint_at(x - b[0], b[1], b[2], 0.10f, rgbf(c[0], c[1], c[2]), 0.55f * N.lamps * N.fade);
    }
    const float(*at)[3];
    const int m = set_lanterns(&at);
    for (int i = 0; i < m && i < 4; i++)
        if ((at[i][0] - glass_x) * glass_side > 0.3f) glint_at(x - at[i][0], at[i][1], at[i][2], 0.22f, rgbf(1, 0.75f, 0.45f), 0.5f * N.fade);
    drone_glints(0, glass_x);
    return nglint;
}
// The arcade machine's screen, leaning back a little: as pack.py's
// screen_places() has it. It mirrors the three who are nearest to it
static int arcade(stage_glass_t* g, const stage_tex_t* tex, float strength) {
    static const float at[2] = {P_ARCADE};
    const float        x0 = P_ROOM_X0 + 0.02f, k = (at[0] - x0) * 2 / 0.70f, bx = x0 + 0.42f * k + 0.006f, z0 = at[1] - 0.33f;
    if (N.eye[0] < bx + 0.3f) return 0;
    {  // only when its screen is in the picture, and near enough to matter
        const float mid[3] = {bx - 0.06f * k, 1.30f, at[1]}, dx = mid[0] - N.eye[0], dy = mid[1] - N.eye[1], dz = mid[2] - N.eye[2];
        const float d = sqrtf(dx * dx + dy * dy + dz * dz), ahead = (dx * N.look[0] + dy * N.look[1] + dz * N.look[2]) / (d + 1e-3f);
        if (d > 4.5f || ahead < cosf(N.half_view) || !set_sees(N.eye, mid, 0.4f, N.what)) return 0;
    }
    const float c[4][3] = {{bx, 1.08f, z0}, {bx, 1.08f, z0 + 0.66f}, {bx - 0.12f * k, 1.52f, z0 + 0.66f}, {bx - 0.12f * k, 1.52f, z0}};
    for (int i = 0; i < 4; i++) memcpy(screen_v[i], c[i], sizeof(c[i])), screen_v[i][3] = screen_v[i][4] = 0, screen_q[i] = (uint16_t)i;
    glass_side = 1, glass_x = bx - 0.06f * k;
    *g       = (stage_glass_t){.z = glass_x, .across = 1, .facing = 1, .period = 0.5f, .strength = strength * 1.7f, .sheen = 0.22f * N.fade, .glints = glint, .nglints = screen_glints};
    g->panes = (stage_chunk_t){.verts = screen_v[0], .quads = screen_q, .nv = 4, .nq = 1, .tex = tex, .density = 1, .mode = STAGE_GLASS, .two_sided = 1};
    float near[3] = {9, 9, 9};
    int   who[3]  = {-1, -1, -1};
    for (int i = 0; i < nhere; i++) {
        if (who_here[i] >= PEOPLE || here[i]->pos[0] < glass_x) continue;
        const float dx = here[i]->pos[0] - glass_x, dz = here[i]->pos[2] - at[1], d = dx * dx + dz * dz;
        for (int j = 0; j < 3; j++)
            if (d < near[j]) {
                for (int m = 2; m > j; m--) near[m] = near[m - 1], who[m] = who[m - 1];
                near[j] = d, who[j] = i;
                break;
            }
    }
    for (int j = 0; j < 3; j++)
        if (who[j] >= 0 && near[j] < 9) g->mirrors |= 1u << who[j];
    for (int i = 0; i < nhere; i++)
        if (who_here[i] == DRONE) g->mirrors |= 1u << i;
    return 1;
}
static int screens(stage_glass_t* g, const stage_tex_t* tex, float strength) {
    if (set_zones(N.eye) & SET_BAR_ROOM) return arcade(g, tex, strength);
    if (!(set_zones(N.eye) & SET_DESK_ROOM)) return 0;
    const int side = N.eye[0] > SCREEN_MID ? 1 : -1;  // the east row faces east
    glass_side = (float)side, glass_x = SCREEN_MID + side * 0.255f;
    int n = 0;
    for (int s = 0; s < 6; s++) {
        if ((p_seats[s][0] > SCREEN_MID ? 1 : -1) != side) continue;
        const float y0 = P_DESK_H + 0.11f, z0 = p_seats[s][1] - side * 0.27f, w = 0.54f;
        for (int c = 0; c < 4; c++, n++) {
            screen_v[n][0] = glass_x, screen_v[n][1] = y0 + (c >> 1) * 0.33f, screen_v[n][2] = z0 + side * w * (c == 1 || c == 2), screen_q[n] = (uint16_t)n;
        }
    }
    *g       = (stage_glass_t){.z = glass_x, .across = 1, .facing = (int8_t)side, .period = 0.45f, .strength = strength * 1.7f, .sheen = 0.20f * N.fade, .glints = glint, .nglints = screen_glints};
    g->panes = (stage_chunk_t){.verts = screen_v[0], .quads = screen_q, .nv = (uint16_t)n, .nq = (uint16_t)(n / 4), .tex = tex, .density = 1, .mode = STAGE_GLASS, .two_sided = 1};
    for (int i = 0; i < nhere; i++)
        if ((who_here[i] < PEOPLE || who_here[i] == DRONE) && (here[i]->pos[0] - glass_x) * side > 0) g->mirrors |= 1u << i;
    return 1;
}


// The bloom of the brightest burst: a soft round picture, added
#define BLOOM 48
SLOW_RAM static uint16_t bloom_px[BLOOM * BLOOM];
static float    bloom_c[3];
static void bloom(void) {
    for (int y = 0; y < BLOOM; y++)
        for (int x = 0; x < BLOOM; x++) {
            const float u = (x + 0.5f) * 2 / BLOOM - 1, v = (y + 0.5f) * 2 / BLOOM - 1, k = maxf(0, 1 - u * u - v * v);
            bloom_px[y * BLOOM + x] = rgbf(bloom_c[0] * k * k, bloom_c[1] * k * k, bloom_c[2] * k * k);
        }
}

// ---------------------------------------------------------------- the picture

// ---- What is heard: each burst bangs, each rocket whistles as it rises, each
// TOK knocks (src/sfx.c makes the sounds). The film's come from the burst list
// and the time, as its pictures do: each picture queues what starts from the
// last picture's time on to SND_AHEAD ms after its own, with the exact delay. A
// jump in time queues nothing of before it. The encore's and the flight's own
// rockets are queued once each, when they are new (burst_t.heard).
#define SND_AHEAD 120    // ms: a picture comes at least this often
#define SKY_SCALE 4.0f   // the sky in the picture is nearer than real fireworks: for the sound, distances are this much longer
#define SOUND_MS  343.0f // metres a second: a burst 150 m away is heard 0.44 s after its flash
#define BANG_ON_BEAT 1   // the film's bangs on the song's beats, the next after the distance's (0: where the distance puts them)
static struct {
    int      mode;  // 0 the film, 1 the encore, 2 the flight, 3 waiting for midnight
    uint32_t last;  // ms, of the last picture
} heard = {-1, 0};
typedef struct {
    float eye[3], ahead[2], focal;
    int   outside;
} ear_t;
static void ear_at(ear_t* e, const float eye[3], const float at[3], float focal) {
    const float dx = at[0] - eye[0], dz = at[2] - eye[2], l = sqrtf(dx * dx + dz * dz) + 1e-3f;
    memcpy(e->eye, eye, sizeof(e->eye));
    e->ahead[0] = dx / l, e->ahead[1] = dz / l, e->focal = focal;
    e->outside = (set_zones(eye) & SET_STREET) != 0;
}
// How a sound from `o` comes: its pan from where it is in the picture, its
// loudness from how far it is; returns its delay in seconds
static float hear(const ear_t* e, const float o[3], float scale, float* pan, float* gain) {
    const float dx = o[0] - e->eye[0], dy = o[1] - e->eye[1], dz = o[2] - e->eye[2];
    const float d = sqrtf(dx * dx + dy * dy + dz * dz) + 0.1f, ahead = dx * e->ahead[0] + dz * e->ahead[1], right = dx * e->ahead[1] - dz * e->ahead[0];
    *pan  = 0.85f * clampf(ahead > 0.2f * fabsf(right) ? e->focal * right / ahead : right > 0 ? 1 : -1, -1, 1);
    *gain = clampf(30 / d, 0.25f, 1.4f);
    return d * scale / SOUND_MS;
}
#ifndef ESP_PLATFORM
static const char* const sound_name[SFX_ALL] = {"rocket", "bang", "bang far", "crackle", "carbide", "pop", "jump", "catch", "hit", "score", "knock", "waka", "march", "snap", "fall", "purr"};
#endif
// One sound at `when` (ms on the bursts' clock), if it starts in [from, to); now: that clock's time
static void sound_at(int id, int64_t when, int64_t from, int64_t to, int64_t now, float gain, float pan, float size, uint32_t seed) {
    if (when < from || when >= to) return;
    sfx_play_ex(id, when > now ? (uint32_t)(when - now) : 0, gain, pan, size, seed);  // late only when pictures come slower than SND_AHEAD
#ifndef ESP_PLATFORM
    if (getenv("STORY_SOUNDS")) printf("SOUND %9.3f %-8s at %9.3f gain %.2f pan %+.2f size %.2f\n", now / 1000.0, sound_name[id], when / 1000.0, gain, pan, size);
#endif
}
static int64_t ms_of(float s) {
    return (int64_t)floorf(s * 1000 + 0.5f);
}
// The sounds of one burst that start in [from, to). own: the whistle starts no
// sooner than now, when the key was pressed (the rocket shows half way up). The
// film's bang falls on the next beat after the distance's (BANG_ON_BEAT), a few
// ms after it, and its rocket and crackle move with it; the encore's and the
// flight's come as the distance has them, and the higher a key's row, the
// larger the bang
static void burst_sounds(const burst_t* f, const ear_t* e, int64_t from, int64_t to, int64_t now, int own, int whistles) {
    const int      across = f->pos[2] < P_ROAD_Z, muffled = across || !e->outside;  // over the houses across the road; or heard indoors
    const uint32_t seed   = (uint32_t)ms_of(f->t) * 2654435761u + f->kind * 97u + f->c;
    float          pan, g, rpan, rg;
    const float    delay = hear(e, f->pos, across ? SKY_SCALE * 1.5f : SKY_SCALE, &pan, &g);
    const float    mid[3] = {f->pos[0] * 0.9f + 0.4f, f->pos[1] * 0.5f, f->pos[2]};  // the rocket half way up
    const float    rdelay = hear(e, mid, SKY_SCALE, &rpan, &rg);
    const float    big = own && f->r < 16 ? clampf(0.6f + 0.16f * (f->pos[1] - 16.3f), 0.55f, 1.35f) : clampf(f->r / 13.0f, 0.55f, 1.35f);  // rows at y 20.5 - 1.4 row
    const float    soft = f->kind == F_WILLOW || f->kind == F_PALM ? 0.8f : 1, gb = g * big * soft * (muffled ? 0.8f : 1);
    int64_t        bang = ms_of(f->t + delay), off = 0;
#if BANG_ON_BEAT
    if (!own) {  // one beat after the flash for the near ones, two for the far
        const int64_t on = ms_of(SONG_T0 + BEAT * ceilf((f->t + delay - SONG_T0) / BEAT - 0.25f)) + 1 + (int64_t)((seed >> 11) % 12);
        off = on - bang, bang = on;
    }
#endif
    int64_t        up = ms_of(f->t - 1.25f + rdelay) + off;
    const int64_t  end = ms_of(f->t + rdelay) + off;
    if (own && up < now) up = now;
#ifndef ESP_PLATFORM
    if (getenv("STORY_SOUNDS") && bang >= from && bang < to)
        printf("BURST flash %9.3f kind %d r %5.1f %s bang at %9.3f (%.0f ms later) gain %.2f pan %+.2f\n", f->t, f->kind, f->r, muffled ? "far " : "near", bang / 1000.0, (double)(bang - ms_of(f->t)), gb, pan);
#endif
    if (whistles && end - up > 150) sound_at(SFX_ROCKET, up, from, to, now, rg * (muffled ? 0.12f : 0.32f), rpan, (end - up) / 1250.0f, seed);
    sound_at(muffled ? SFX_BANG_FAR : f->kind == F_RING ? SFX_SNAP : SFX_BANG, bang, from, to, now, gb, pan, big, seed + 1);
    switch (f->kind) {  // the jokes about 6 dB under their bang
        case F_CRACKLE: sound_at(SFX_CRACKLE, ms_of(f->t + 1.0f + delay) + off, from, to, now, g * (muffled ? 0.2f : 0.5f), pan, 1, seed + 2); break;
        case F_WILLOW: if (whistles) sound_at(SFX_FALL, bang + 120, from, to, now, gb * (muffled ? 0.5f : 0.9f), pan, 1, seed + 3); break;
        case F_PAC: sound_at(SFX_WAKA, ms_of(f->t + 0.45f), from, to, now, gb * 0.3f, pan, 1, seed + 4); break;  // in time with his mouth, from his second bite
        case F_INVADER: sound_at(SFX_MARCH, bang, from, to, now, gb * 0.4f, pan, 1, seed + 5); break;
        default: break;
    }
}
static void sounds(uint32_t t_ms) {
    const int mode = fly.on ? 2 : play.on ? 1 : waiting ? 3 : 0;
    const int jump = mode != heard.mode || t_ms < heard.last || t_ms - heard.last > 1000;
    ear_t     e;
    if (mode == 0) {
        const int64_t now = t_ms, from = jump ? now : (int64_t)heard.last + SND_AHEAD, to = now + SND_AHEAD;
        for (int i = 0; i < film_bursts && to > from; i++) {
            const burst_t* f = &film_burst[i];
            const int64_t  at = ms_of(f->t);
            if (at + 3000 < from || at - 1500 > to) continue;  // its sounds are from 1.4 s before to 2.5 s after
            float pos[3], look[3], focal;
            camera(f->t, pos, look, &focal);  // who hears it: the camera, when it bursts
            ear_at(&e, pos, look, focal);
            // rockets that go up together: one whistles, the largest
            int whistles = 1;
            for (int j = i - 1; j >= 0 && f->t - film_burst[j].t < 0.25f; j--) whistles &= film_burst[j].r < f->r;
            for (int j = i + 1; j < film_bursts && film_burst[j].t - f->t < 0.25f; j++) whistles &= film_burst[j].r <= f->r;
            burst_sounds(f, &e, from, to, now, 0, whistles);
        }
        static const int16_t tok_x[9] = {480, 580, 500, 330, 400, 310, 540, 590, 520};  // where story_overlay() shows each TOK
        for (int n = 0; n < 9 && to > from; n++)
            sound_at(SFX_KNOCK, ms_of(T_KNOCKS + (n / 3) * MOVE_KNOCK_PERIOD + 0.3f + 0.25f * (n % 3)), from, to, now, n % 3 == 1 ? 0.6f : 0.5f, (tok_x[n] - 340) / 400.0f, 1, (uint32_t)n + 1);
    } else if (mode == 1 || mode == 2) {
        const int64_t now = mode == 2 ? t_ms - fly.start : t_ms - play.start;
        if (mode == 2) {
            const float at[3] = {fly.pos[0] + sinf(fly.yaw), fly.pos[1], fly.pos[2] + cosf(fly.yaw)};
            ear_at(&e, fly.pos, at, 0.95f);
        } else {
            float pos[3];
            memcpy(pos, encore.key->pos, sizeof(pos));
            pos[0] += 1.2f * sinf(now * 0.00015f);
            ear_at(&e, pos, encore.key->at, encore.key->focal);
        }
        for (int i = 0; i < play.n; i++)
            if (!play.own[i].heard) burst_sounds(&play.own[i], &e, INT64_MIN, INT64_MAX, now, 1, 1), play.own[i].heard = 1;
    }
    heard.mode = mode, heard.last = t_ms;
}

static uint64_t (*clock_us)(void);
static uint32_t setup_us;
void story_set_clock(uint64_t (*now_us)(void)) {
    clock_us = now_us;
}
uint32_t story_setup_us(void) {
    return setup_us;
}
uint32_t story_length_ms(void) {
    return (uint32_t)(T_END * 1000);
}

static void state(float t, float ft) {
    N.ft = ft;
    N.t = t, N.b = song_beat(t);
    N.door = door_at(t);
    N.kick = expf(-(N.b - floorf(N.b)) * 4.0f);
    N.fade = smooth(0.2f, 2.4f, t) * (1 - smooth(T_END - 1.6f, T_END - 0.1f, t));
    // who sleeps: from one bed to the other, eyes shut
    static const float shut[3] = {B(42), B(44.5f), B(81.5f)};
    for (int i = 0; i < 3; i++) N.fade *= smooth(0.02f, 0.26f, fabsf(t - shut[i]));
    if (t >= B(79) - 0.02f) N.lamps = t < T_CARD;
    else N.lamps = t < B(41) || t >= B(49) ? 1 : 0.5f;
}

// How loud and from which side something at p is heard from an eye at e that
// looks along `ahead` (x, z, of length 1)
static void heard_from(const float e[3], const float ahead[2], const float p[3], float most, float* gain, float* pan) {
    const float dx = p[0] - e[0], dz = p[2] - e[2], d = sqrtf(dx * dx + dz * dz) + 1e-3f;
    *pan  = clampf(1.3f * (dx * ahead[1] - dz * ahead[0]) / d, -1, 1);
    *gain = most * minf(1, 6 / (d + 2));
}
static void heard_here(const float p[3], float most, float* gain, float* pan) {  // from the eye of the last picture
    heard_from(N.eye, N.ahead, p, most, gain, pan);
}
// The film's own sounds: each is sent once, a little ahead, as the film comes
// by it; after a jump back it is sent again. The dead doorbell: a plastic tick
// at each press, and nothing after; the door's latch; the cork, as loud as it
// goes and in the middle; the carbide on the last drop
static void film_sounds(float t) {
    enum { BELL1, BELL2, BELL3, LATCH, LATCH2, CORK, CARB, CUES };
    static const float when[CUES] = {T_RING + 0.62f, T_RING + 3.52f, T_RING + 3.84f, T_DOOR, T_DOOR + 0.11f, T_MIDNIGHT, T_DROP2};  // the presses: move_ring's push
    static uint8_t     sent[CUES];
    for (int i = 0; i < CUES; i++) {
        if (t < when[i] - 0.6f) sent[i] = 0;
        if (sent[i] || t < when[i] - 0.6f || t > when[i] + 0.05f) continue;
        float at[3] = {bell_w[0], bell_w[1], bell_w[2]}, gain, pan, e[3], look[3], focal, size = 1;
        if (i == LATCH || i == LATCH2) at[0] = DOOR_X, at[1] = 1.0f, at[2] = P_GLASS_Z;
        if (i == CORK) at[0] = p_street_spots[HOLDER][0], at[1] = 1.6f, at[2] = p_street_spots[HOLDER][1];
        if (i == CARB) churn_mouth(at);
        camera(when[i] + 0.01f, e, look, &focal);  // as the shot of that moment hears it
        const float dx = look[0] - e[0], dz = look[2] - e[2], l = sqrtf(dx * dx + dz * dz) + 1e-6f, ahead[2] = {dx / l, dz / l};
        heard_from(e, ahead, at, 1.0f, &gain, &pan);
        const uint32_t ms = (uint32_t)(maxf(0, when[i] - t) * 1000 + 0.5f);
        int            id = SFX_KNOCK;
        if (i == CORK) id = SFX_POP, gain = 1.5f, pan = 0, sfx_play(id, ms, gain, pan);
        else if (i == CARB) id = SFX_CARBIDE, gain = maxf(gain, 0.6f), sfx_play(id, ms, gain, pan);
        else {
            size = i == LATCH ? 1.6f : i == LATCH2 ? 1.3f : 0.3f, gain *= i == LATCH ? 0.8f : i == LATCH2 ? 0.5f : 0.4f;
            sfx_play_ex(id, ms, gain, pan, size, 20u + (uint32_t)i);
        }
#ifndef ESP_PLATFORM
        if (getenv("STORY_SOUNDS")) printf("SOUND %9.3f %-8s at %9.3f gain %.2f pan %+.2f size %.2f\n", t, sound_name[id], when[i], gain, pan, size);
#endif
        sent[i] = 1;
    }
}

void story_render(uint16_t* fb, uint32_t t_ms) {
    const uint64_t t0 = clock_us != NULL ? clock_us() : 0;
    meter_lap(M_NONE);
    if (arcade_active()) {  // the arcade machine's game, the whole picture
        int w, h;
        choose_size(fb, -1, &w, &h);
        setup_us = 0;
        arcade_draw(fb);
        return;
    }
    float t = t_ms / 1000.0f, ft = t;
    burst = play.on ? play.own : film_burst, nburst = play.on ? play.n : film_bursts;
    if (fly.on) burst = play.own, nburst = play.n;
    if (fly.on) ft = (t_ms - fly.start) / 1000.0f, t = B(66) + fmodf(ft, 8 * BAR);
    else if (waiting) ft = t_ms / 1000.0f, t = T_TITLE + 0.3f + fmodf(ft, B(2.5f) - T_TITLE - 0.6f);  // the street at night, the title shot
    else if (play.on) ft = (t_ms - play.start) / 1000.0f, t = B(66) + fmodf(ft, 8 * BAR);  // eight bars of the crowd, again and again
    how = fly.on && fly.tour ? tour[fly.tour - 1].how : HOW_NONE, how_s = fly.step_time;
    state(t, ft);
    if (how && fly.cut) N.fade *= smooth(0, 0.4f, how_s);
    sounds(t_ms);
    sky_t = ft;
    if (how == HOW_STARS || how == HOW_YEAR) {  // one burst, slowly
        static const burst_t slow[2] = {{1, {2.4f, 19, 15}, 12, F_PEONY, C_PINK, C_CYAN, 1, 0.8f}, {1, {2.4f, 19, 15}, 10, F_2027, C_GOLD, C_WHITE, 1, 0.8f}};
        static burst_t       now;
        now = slow[how == HOW_YEAR], burst = &now, nburst = 1;
        sky_t = 1 + (how_s - SKY_AT) * (how == HOW_YEAR ? 0.42f : 0.27f);
    }
    N.t_ms_encore = t_ms;
    carb_here = fly.on || play.on;
    carb_age  = carb.mode != 0 && carb.mode == (fly.on ? 2 : play.on ? 1 : 0) && t_ms >= carb.at ? (t_ms - carb.at) / 1000.0f : -1;
    if (!fly.on && !play.on && !waiting && t >= T_CARB_FILM && t < T_CARB_FILM + 9) carb_age = t - T_CARB_FILM;  // the film's own: a function of the time
    pop_u   = play.on && pop_at && t_ms >= pop_at && t_ms - pop_at < 6000 ? (t_ms - pop_at) / 1000.0f - POP_LEAD : POP_NONE;
    pet_age = fly.on && pet_at && t_ms >= pet_at && t_ms - pet_at < (uint32_t)(PET_S * 1000) ? (t_ms - pet_at) / 1000.0f : -1;
    if (t < T_DROP) newcomer_place(t);
    float         pos[3], at[3], focal;
    const shot_t* shot = camera(t, pos, at, &focal);
    if (play.on) {
        shot = &encore;
        memcpy(pos, encore.key->pos, 12), memcpy(at, encore.key->at, 12), focal = encore.key->focal;
        pos[0] += 1.2f * sinf(ft * 0.15f), pos[1] += 0.15f * sinf(ft * 0.23f);
        if (carb_age >= 0 && carb_age < CARB_SHOWN) {  // the churn fired: a cut to it and the ball's way, a pan with the ball, and up to the sky
            float       mouth[3], high;
            const float a = carb_age, k = 1 - smooth(2.6f, 5.5f, a), way = lid_way(a, &high), with = smooth(0.3f, 1.6f, a);
            churn_mouth(mouth);
            const float aim[3] = {mouth[0] - 2.0f - with * (way - 2.0f), mixf(0.45f, high, with), CHURN_Z}, eye[3] = {-2.0f, 1.2f, -7.6f};  // the churn left of the crowd
            for (int i = 0; i < 3; i++) at[i] = mixf(at[i], aim[i], 0.9f * k), pos[i] = mixf(pos[i], eye[i], k);
            focal = mixf(focal, 3.4f, with * k);  // closer to the ball as it goes far
        } else if (pop_u > POP_NONE) {  // a cut to the one with the bubbly, as at midnight, and up again
            static const float eye[3] = {6.25f, 0.76f, -4.55f}, aim[3] = {3.2f, 3.1f, -3.0f};
            const float        k = 1 - smooth(1.8f, 3.4f, pop_u);
            for (int i = 0; i < 3; i++) at[i] = mixf(at[i], aim[i], k), pos[i] = mixf(pos[i], eye[i], k);
        }
    }
    if (fly.on) {
        shot = &flying;
        const float c = cosf(fly.pitch);
        memcpy(pos, fly.pos, 12), focal = 0.95f;
        if (how == HOW_CARBIDE) focal = mixf(focal, 3.0f, smooth(0.3f, 1.6f, how_s - CARB_AT));  // closer to the lid as it goes far
        at[0] = pos[0] + sinf(fly.yaw) * c, at[1] = pos[1] + sinf(fly.pitch), at[2] = pos[2] + cosf(fly.yaw) * c;
    }
    if (carb_age >= 0 && carb_age < 1.2f) {  // the churn's shot: the picture shakes, hardest at first
        const float a = carb_age, k = 0.07f * expf(-a * 3.5f) * (1 - smooth(0.9f, 1.2f, a));
        pos[0] += k * sinf(a * 71), pos[1] += 0.8f * k * sinf(a * 53 + 1);
        at[0] += 4 * k * sinf(a * 61 + 2), at[1] += 3 * k * sinf(a * 47 + 3);
        focal *= 1 + 0.10f * expf(-a * 8);
    }
    // a blow on the great moments: the picture jumps at you
    static const float blow[3] = {T_DROP, T_MIDNIGHT, T_DROP2};
    for (int i = 0; i < 3; i++)
        if (!fly.on && t >= blow[i] && t < blow[i] + 1) focal *= 1 + 0.16f * expf(-(t - blow[i]) * 7);
#ifndef ESP_PLATFORM
    const char* look = getenv("STORY_LOOK");  // x,y,z,x,y,z[,focal]: a camera by hand
    if (look) sscanf(look, "%f,%f,%f,%f,%f,%f,%f", &pos[0], &pos[1], &pos[2], &at[0], &at[1], &at[2], &focal);
#endif
    memcpy(N.eye, pos, sizeof(N.eye));
    N.what    = N.door > 0 ? SET_DOOR_OPEN : 0;
    N.outside = (set_zones(pos) & SET_STREET) != 0;
    if (how == HOW_HOUSE) N.what = SET_ALL | SET_NO_ROOF | SET_DOOR_OPEN, N.outside = 0;
    const float dx = at[0] - pos[0], dy = at[1] - pos[1], dz = at[2] - pos[2], level = sqrtf(dx * dx + dz * dz) + 1e-3f;
    N.ahead[0] = dx / level, N.ahead[1] = dz / level;
    {
        const float l = sqrtf(dx * dx + dy * dy + dz * dz) + 1e-6f;
        N.look[0] = dx / l, N.look[1] = dy / l, N.look[2] = dz / l, N.half_view = atanf(1.0f / focal) + 0.15f;
    }
    fly.at_arcade = fly.near_arcade = fly.at_cat = 0;
    if (fly.on) {  // near the arcade machine's screen, and looking at it: one can play
        static const float at[2] = {P_ARCADE};
        const float        x0 = P_ROOM_X0 + 0.02f, k = (at[0] - x0) * 2 / 0.70f, mid[3] = {x0 + 0.36f * k + 0.006f, 1.30f, at[1]};
        const float        sx = mid[0] - pos[0], sy = mid[1] - pos[1], sz = mid[2] - pos[2], d = sqrtf(sx * sx + sy * sy + sz * sz) + 1e-3f;
        fly.at_arcade   = d < 2.0f && pos[0] > mid[0] + 0.2f && (sx * N.look[0] + sy * N.look[1] + sz * N.look[2]) / d > 0.7f;
        fly.near_arcade = d < 4.0f && pos[0] > mid[0] + 0.2f;
        const float cx = CAT_BAR_X - pos[0], cy = P_BAR_H + 0.15f - pos[1], cz = CAT_BAR_Z - pos[2], cd = sqrtf(cx * cx + cy * cy + cz * cz) + 1e-3f;
        fly.at_cat = cd < 1.5f && pos[2] > P_ROOM_Z0 && (cx * N.look[0] + cy * N.look[1] + cz * N.look[2]) / cd > 0.7f;
    }
    arcade_show_scores(fly.on);  // the machine shows the best five now and then; not in the film
    N.flash = fire_light(sky_t);
    float carb_flash = 0;
    if (carb_age >= 0 && carb_age < 2 && N.outside) {  // the churn lights the street
        carb_flash = 1.6f * expf(-carb_age * 9) + 0.12f * expf(-carb_age * 1.5f);
        N.flash += carb_flash;
        for (int j = 0; j < 3; j++) burst_rgb[j] += carb_flash * (j == 0 ? 1.0f : j == 1 ? 0.80f : 0.52f);
    }
    if (!fly.on && !play.on && !waiting) film_sounds(t);
    int     lit = shot->light;
    light_t L;
    if (fly.on) {  // each room its own; from one to the other softly
        const int z = set_zones(pos);
        lit = z & SET_STREET ? L_FIRE : z & SET_HALL ? L_HALL : z & SET_BAR_ROOM ? L_PARTY : L_DESKS;
        if (how == HOW_HOUSE) lit = L_PARTY;
        if (fly.cut && how_s < 0.2f) fly.light = fly.before = lit;
        if (lit != fly.light) fly.before = fly.light, fly.light = lit, fly.mix = 0;
        const light_t *a = &lights[fly.before], *b = &lights[lit];
        const float    k = smooth(0, 1, fly.mix);
        L    = *b;
        L.ka = mixf(a->ka, b->ka, k), L.kb = mixf(a->kb, b->kb, k), L.beat = mixf(a->beat, b->beat, k), L.ambient = mixf(a->ambient, b->ambient, k), L.sun = mixf(a->sun, b->sun, k);
    } else L = lights[lit];
    if (shot->who == who_come_in) {  // the party's light comes up as N_NEW steps into the room, on the chorus
        const light_t* P = &lights[L_PARTY];
        const float    k = smooth(T_SPACE - 0.10f, T_SPACE + 0.15f, t);
        L.ka = mixf(L.ka, P->ka, k), L.kb = mixf(L.kb, P->kb, k), L.beat = P->beat * k, L.fire = mixf(L.fire, P->fire, k);
    }
    N.party = L.beat > 0.2f;
    const stage_cam_t cam = {.pos = {pos[0], pos[1], pos[2]}, .yaw = atan2f(dx, dz), .pitch = atan2f(dy, level), .focal = focal * (1 + (N.party ? 0.018f * N.kick : 0))};

    // who is there, and of them who can be seen from here
    meter_lap(M_SCENE);
    crew_begin();
    leaf_there = nput = shadow_there = bub.on = nsparkler = 0;  // the bubbly sprays only where its holder is put
    shot->who(t);
    leaf();  // a doorway without it is a hole
    stage_actor_t* const* all;
    const int             n = crew_actors(&all);
    nhere = 0, passer = NULL;
    for (int i = 0; i < n && nhere < STAGE_ACTORS; i++) {
        if (put_who[i] == DRONE) {  // the eye is in it
            if (how == HOW_BODY) all[i]->unseen = 0;
            who_here[nhere] = DRONE, here[nhere++] = all[i];
            continue;
        }
        if (N.outside && put_who[i] == CAT && pos[2] < 0) {  // in the window: before the rooms that are not looked into
            who_here[nhere] = CAT, here[nhere++] = all[i];
            continue;
        }
        if (shadow_there && N.outside && all[i]->pos[2] == 0.62f) {  // his shadow on the curtain shows, though he does not
            passer = all[i], who_here[nhere] = put_who[i], here[nhere++] = all[i];
            continue;
        }
        const float mid[3] = {all[i]->pos[0], all[i]->pos[1] + all[i]->centre, all[i]->pos[2]};
        if (!set_sees(pos, mid, all[i]->radius * 0.8f, N.what)) continue;
        who_here[nhere] = put_who[i], here[nhere++] = all[i];
    }
    meter_lap(M_CREW);
    // the LEDs go round on the beat, in the loud parts on every one
    const int loud = fly.on || (t >= T_DROP && t < T_WEEK) || (t >= T_BAR && t < T_COUNT);
    set_bar_hue((int)floorf(loud ? N.b : N.b / 4));

    stage_set_t set = {.shadow_from = {L.from[0], L.from[1], L.from[2]}, .shadow = 0.75f, .t = t};
    set_show(&set, pos, N.what);
    set_screens(fly.on ? ft : t, pos, N.what);
    const int   fire = lit == L_FIRE || lit == L_AFTER || lit == L_CARD;
    const float num = t >= T_COUNT && t < T_MIDNIGHT ? expf(-fmodf(t - T_COUNT, T_COUNT_STEP) * 5) : N.kick;
    const float kb  = L.kb + L.beat * num + (lit == L_NIGHT ? 0.10f * N.door : 0);
    for (int k = 0; k < 3; k++) {
        set.ka[k]  = N.fade * L.ka;
        set.kb[k]  = N.fade * minf(kb + (fire ? 1.1f * burst_rgb[k] : 0), 1.25f);
        set.sky[k] = N.fade * (lit == L_FIRE ? 0.72f + 0.9f * minf(burst_rgb[k], 1) : 1);  // a darker sky: more colour in the stars; it lights up with them
    }
    for (int k = 0; k < 3; k++) {
        if (how == HOW_LAMPS) set.kb[k] = 0;
        if (how == HOW_PARTY) set.ka[k] = 0;
    }
    stage_glow_t glow = {{0}, {0, 0}, BLOOM, BLOOM, bloom_px};
    if (fire && N.flash > 0.12f && burst_best >= 0) {
        const burst_t* b = &burst[burst_best];
        const float k = minf(N.flash, 1) * (t >= T_DROP2 && t < B(79) ? 0.70f : 0.48f) * N.fade;
        for (int j = 0; j < 3; j++) bloom_c[j] = k * (0.25f + 0.75f * fire_c[b->c][j]);
        glow.size[0] = glow.size[1] = 20;
        glow.pos[0] = b->pos[0], glow.pos[1] = b->pos[1] - 10, glow.pos[2] = b->pos[2] + 1;
    }
    if (fire && carb_flash > 0.25f) {  // the churn's flash is the brightest now
        const float k = minf(carb_flash, 1) * 0.8f * N.fade;
        bloom_c[0] = k, bloom_c[1] = 0.82f * k, bloom_c[2] = 0.55f * k;
        churn_mouth(glow.pos);
        glow.size[0] = glow.size[1] = 5;
    }

    // What moves is lit here. The lamps come from above and from the camera's
    // side, so that faces show; the party's or the fireworks' light from L.from
    float         mirror_k = 0.19f, wet_k = 0.9f;
#ifndef ESP_PLATFORM
    if (getenv("STORY_WET")) wet_k = (float)atof(getenv("STORY_WET"));
    if (getenv("STORY_GLASS")) mirror_k = (float)atof(getenv("STORY_GLASS"));
#endif
    if (how >= HOW_NO_GLASS && how <= HOW_GLASS) mirror_k = 0.38f;  // for the tour
    else if (fly.on && N.outside) mirror_k += 0.24f * (1 - smooth(0.6f, 3.2f, P_GLASS_Z - pos[2]));  // close by, the drone sees itself
    const float   fx = -N.ahead[0], fz = -N.ahead[1];
    stage_glass_t glass;
    const int     panes = N.outside ? windows(&glass, set.tex, mirror_k) : screens(&glass, set.tex, mirror_k);
    // the street is wet; it has the fireworks' colour where the sky is out of the picture
    const stage_wet_t wet = {.amount = N.fade * wet_k, .kerb = P_PAVEMENT_Z, .north = {0, 3.1f}, .south = {P_ROAD_Z - 2.5f, 5.5f},
                             .sky = rgbf(N.fade * (0.05f + 0.30f * burst_rgb[0] * fire), N.fade * (0.06f + 0.30f * burst_rgb[1] * fire), N.fade * (0.13f + 0.30f * burst_rgb[2] * fire))};
    stage_frame_t f = {
        .cam = cam, .set = &set, .glow = glow.size[0] > 0 ? &glow : NULL, .glass = panes ? &glass : NULL, .wet = N.outside ? &wet : NULL, .flame = bloom, .parts = parts, .sparks = all_sparks, .actors = here, .nactors = nhere,
        .light = {.mood = L.mood, .ambient = L.ambient * N.fade, .sun = {L.sun * N.fade * (0.45f * fx + 0.3f * fz), L.sun * N.fade * 0.75f, L.sun * N.fade * (0.45f * fz - 0.3f * fx)},
                  .fire_pos = {L.from[0], L.from[1], L.from[2]}, .fire = N.fade * L.fire * (fire ? 2.6f * minf(N.flash, 1.1f) : kb), .fire_radius = fire || L.mood == 1 ? 30 : 9},
    };
    switch (how) {
        case HOW_TILES: f.view = STAGE_TILES; break;
        case HOW_DEPTH: f.view = STAGE_DEPTH, f.glass = NULL, f.glow = NULL, f.sparks = NULL; break;
        case HOW_LAMPS: f.light.fire = 0; break;  // and kb: above
        case HOW_PARTY: f.light.ambient = 0, f.light.sun[0] = f.light.sun[1] = f.light.sun[2] = 0; break;
        case HOW_NO_GLASS: f.glass = NULL; break;
        case HOW_MIRROR: f.view = STAGE_MIRROR, f.wet = NULL; break;
        case HOW_DRY: f.wet = NULL; break;
        case HOW_PUDDLE: f.view = STAGE_PUDDLE; break;
        case HOW_HOUSE: f.glass = NULL; break;
        default: break;
    }
    cold = L.mood == 1;
    choose_size(fb, shot->how & SMALL, &f.w, &f.h);
    setup_us = clock_us != NULL ? (uint32_t)(clock_us() - t0) : 0;
    stage_draw(fb, &f);
}

// ---------------------------------------------------------------- the words

// Every word's picture is made while the story loads: nothing is allocated
// while it plays. Two each: the letters, and a soft dark edge under them.
typedef struct {
    ov_image_t *img, *halo;
    int         r;
} word_t;
enum {
    W_PRESENTS = WORDS, W_2026, W_STARTS, W_2027, W_D29, W_D30, W_D31, W_D1, W_D2, W_D3,
    W_DOTS, W_TOK, W_DAYS, W_HINT, W_HINT2, W_HINT3, W_HINT_C, W_HINT_ARCADE, W_HINT_PAD, W_HINT_CORK, W_CAT, W_CAT_SAYS, W_TILL, W_COLON, W_DIGIT0, W_DIGIT9 = W_DIGIT0 + 9, W_CARD, W_CARD_END = W_CARD + 8, W_COUNT10 = W_CARD_END,
    W_TOUR = W_COUNT10 + 10, W_PLAY = W_TOUR + 2 * STEPS, W_PLAY_HOW, W_PLAY_NAME, W_PLAY_AGAIN, W_ALL
};
SLOW_RAM static word_t word[W_ALL];
static ov_image_t *logo, *title, *shade;

static const struct {
    const text_font_t* font;
    const char*        s;
    int                y;
    uint32_t           rgb;
} card[W_CARD_END - W_CARD] = {
    {&font_big, "28 December 2026 – 3 January 2027", 116, 0xFFCF3F},
    {&font_small_hi, "Het Volkshuis, Vergersweg 22-24", 170, 0xFFF4DC},
    {&font_small_hi, "6707 HT Wageningen", 206, 0xFFF4DC},
    {&font_big, "Bring your own chaos.", 256, 0xFF5A4A},
    {&font_small_hi, "Signed up: buZz, dreamer, bigmac,", 312, 0xFFF4DC},
    {&font_small_hi, "nooitaf, surrounder, Anus, rbt,", 348, 0xFFF4DC},
    {&font_small_hi, "bavrogar & dáin", 384, 0xFFF4DC},
    {&font_small_hi, "nurdspace.nl/NURD_AND_NEW_2026", 434, 0xFFCF3F},
};

// The card's dark side, under its words: as dark as it gets to the left, gone
// at its right edge, where somebody waves
#define SHADE_W 580
static void make_shade(void) {
    shade = overlay_image_alloc_a8(SHADE_W, OV_H);
    for (int x = 0; shade != NULL && x < SHADE_W; x++) memset(shade->a8 + x * OV_H, (int)(185 * (1 - smooth(370, SHADE_W, (float)x))), OV_H);
}

// The letters as alpha, column by column from the bottom up, as the PPA takes them
static ov_image_t* letters(const text_font_t* font, const char* s) {
    ov_image_t* img = overlay_image_alloc_a8((text_width(font, s) + 5) & ~1, text_height(font));
    int         x   = 2;
    while (img != NULL && *s) {
        const text_glyph_t* g = text_next(font, &s);
        if (g == NULL) continue;
        for (int col = 0; col < g->w * font->cell; col++) {
            const int px = x + g->xoff * font->cell + col;
            if (px < 0 || px >= img->w) continue;
            uint8_t* to = img->a8 + px * img->h + img->h - 1;
            for (int row = 0; row < img->h; row++, to--) {
                const uint8_t a = text_alpha(font, g, col, row);
                if (a > *to) *to = a;
            }
        }
        x += g->adv * font->cell;
    }
    return img;
}
static void make(int id, const text_font_t* font, const char* s, int r) {
    word_t* w = &word[id];
    if ((w->img = letters(font, s)) == NULL || r == 0) return;
    w->r    = r;
    w->halo = overlay_image_alloc_a8(w->img->w + 2 * r, w->img->h + 2 * r);
    // kept by columns: its height is the width of a row
    if (w->halo != NULL && !text_halo(w->img->a8, w->img->h, w->img->w, r, w->halo->a8)) overlay_image_free(w->halo), w->halo = NULL;
}
static char days_left[40];
static int  hints_on;
void        story_set_now(int64_t unix_s, int hints) {
    const int days = 20815 - (int)((unix_s + 3600) / 86400);  // 28 December 2026, by the clock of Wageningen
    hints_on = hints;
    if (days > 1 && days < 60) snprintf(days_left, sizeof(days_left), "%d days to go!", days);
    else if (days == 1) snprintf(days_left, sizeof(days_left), "Tomorrow!");
    else if (days <= 0 && days > -3) snprintf(days_left, sizeof(days_left), "31st: start me at 23:30!");  // its countdown ends at midnight. As wide as the card has room for
    else if (days == -3) snprintf(days_left, sizeof(days_left), "Tonight: start at 23:30!");
    else if (days <= -4 && days > -7) snprintf(days_left, sizeof(days_left), "Happy 2027!");
}
static void make_words(void) {
    static int done;
    if (done++) return;
    for (int i = 0; i < WORDS; i++) make(i, &font_small_hi, song_words[i].text, 6);
    make(W_PRESENTS, &font_small_hi, "NURDspace presents", 6);
    make(W_2026, &font_big_hi, "2026", 8);
    make(W_STARTS, &font_small_hi, "The new year starts at NURDspace", 6);
    make(W_2027, &font_big_hi, "2027", 8);  // low, over the roof: the first burst over it is seen
    make(W_DOTS, &font_big_hi, "...", 8);
    make(W_TOK, &font_big_hi, "TOK", 8);
    make_shade();
    make(W_TILL, &font_small_hi, "until 2027: the countdown starts by itself", 6), make(W_COLON, &font_big_hi, ":", 8);
    for (int i = 0; i < 10; i++) {
        const char d[2] = {(char)('0' + i), 0};
        make(W_DIGIT0 + i, &font_big_hi, d, 8);
    }
    if (days_left[0]) make(W_DAYS, &font_big, days_left, 0);
    make(W_PLAY, &font_big_hi, "E: play", 8);  // the arcade machine
    make(W_CAT, &font_big, "E: pet the cat", 6), make(W_CAT_SAYS, &font_small_hi, "It still has no opinion on the new year.", 6);
    make(W_PLAY_HOW, &font_small_hi, "Left, right: run. Up, space: jump. Esc: back", 6);
    make(W_PLAY_NAME, &font_small_hi, "Type three letters - or up, down and A", 6);
    make(W_PLAY_AGAIN, &font_small_hi, "Space or A: again. Esc: back", 6);
    if (hints_on) {
        make(W_HINT, &font_small_hi, "Press a key!", 0), make(W_HINT_C, &font_small_hi, "C: carbid!", 0);
        make(W_HINT2, &font_small_hi, "Keys are rockets: try I, P. B: bubbly! C: carbid! Esc: out", 6);
        make(W_HINT3, &font_small_hi, "Fly: WASD, arrows, E/Q look, space up, Z down. F: land", 6);
        make(W_HINT_PAD, &font_small_hi, "T: how it all works. Mouse, gamepad fly too. F: land", 6);
        for (int i = 0; i < STEPS; i++) make(W_TOUR + 2 * i, &font_small_hi, tour[i].what, 6), make(W_TOUR + 2 * i + 1, &font_small_hi, tour[i].why, 6);
        make(W_HINT_CORK, &font_small_hi, "You are a drone. B shoots a cork", 6);
        make(W_HINT_ARCADE, &font_small_hi, "Through the hall, then left: the arcade machine. E: play", 6);
    }
    static const char* const days[6] = {"29", "30", "31", "1", "2", "3"};
    for (int i = 0; i < 6; i++) make(W_D29 + i, &font_huge_hi, days[i], 12);
    for (int i = 0; i < W_CARD_END - W_CARD; i++) make(W_CARD + i, card[i].font, card[i].s, i == 0 ? 6 : 0);
    for (int i = 0; i < 10; i++) {
        char s[4];
        snprintf(s, sizeof(s), "%d", 10 - i);
        make(W_COUNT10 + i, &font_huge_hi, s, 12);
    }
}

static void show(ov_frame_t* f, int id, int x, int y, float k, uint32_t rgb) {  // x < 0: in the middle
    const word_t* w = &word[id];
    if (k <= 0.01f || w->img == NULL) return;
    const int a = (int)(clampf(k, 0, 1) * 255);
    if (x < 0) x = (OV_W - w->img->w) / 2;
    if (w->halo != NULL) overlay_add_a8(f, w->halo, x - w->r, y - w->r, w->halo->w, w->halo->h, a * 5 / 6, 0x0B0C22);
    overlay_add_a8(f, w->img, x, y, w->img->w, w->img->h, a, rgb);
}
static float shown(float t, float from, float to, float soft) {  // in, stay, out
    return smooth(from, from + soft, t) * (1 - smooth(to - soft, to, t));
}

void story_overlay(struct ov_frame_s* f, uint32_t t_ms) {
    const float    t     = t_ms / 1000.0f;
    const uint32_t cream = 0xFFF4DC, yellow = 0xFFCF3F;
    if (waiting) {  // the clock to midnight: minutes and seconds, a picture for each sign
        char s[8];
        snprintf(s, sizeof(s), "%02u:%02u", (unsigned)(waiting / 60 % 100), (unsigned)(waiting % 60));
        int w = 0;
        for (const char* c = s; *c; c++) w += word[*c == ':' ? W_COLON : W_DIGIT0 + *c - '0'].img->w + 4;
        int x = (OV_W - w) / 2;
        for (const char* c = s; *c; c++) {
            const int id = *c == ':' ? W_COLON : W_DIGIT0 + *c - '0';
            show(f, id, x, 168, 1, waiting <= 10 ? 0xFF5A4A : 0xFFCF3F);
            x += word[id].img->w + 4;
        }
        if (title != NULL) overlay_add(f, title, (OV_W - title->w) / 2, 10, title->w, title->h, 255, false);
        show(f, W_TILL, -1, 330, 1, 0xFFF4DC);
        return;
    }
    if (arcade_active()) {
        const int hint = arcade_hint();
        if (hint) show(f, W_PLAY_HOW + hint - 1, -1, 436, minf(1, arcade_ms() / 300.0f), cream);
        return;
    }
    if (fly.on) {
        if (fly.tour) {
            const int   i = fly.tour - 1;
            const float k = shown(fly.step_time, 0.15f, tour[i].s, 0.25f);
            show(f, W_TOUR + 2 * i, -1, 380, k, yellow), show(f, W_TOUR + 2 * i + 1, -1, 426, k, cream);
        } else if (fly.at_arcade) show(f, W_PLAY, -1, 34, 1, yellow);  // over the machine, not on its screen
        else if (pet_age >= 0) show(f, W_CAT_SAYS, -1, 426, shown(pet_age, 1.8f, PET_S, 0.3f), cream);
        else if (fly.at_cat) show(f, W_CAT, -1, 34, 1, yellow);
        else {  // how to fly; then where the arcade machine is. One at a time: they share a place
            const float a = (t_ms - fly.start) / 1000.0f;
            if (a < 7.5f) show(f, W_HINT3, -1, 426, shown(a, 0.2f, 7, 0.4f), cream);
            else if (a < 15.5f) show(f, W_HINT_ARCADE, -1, 426, shown(a, 8, 15, 0.4f), cream);
            else if (a < 21.5f) show(f, W_HINT_CORK, -1, 426, shown(a, 16, 21, 0.4f), cream);
            else show(f, W_HINT_PAD, -1, 426, shown(a, 22, 27, 0.4f), cream);
        }
        return;
    }
    if (play.on) {
        show(f, W_HINT2, -1, 426, shown((t_ms - play.start) / 1000.0f, 0.2f, 5, 0.4f), cream);
        return;
    }
    if (logo != NULL && t < T_TITLE) {
        const float k = shown(t, -1, T_TITLE - 0.15f, 0.5f);
        if (k > 0.01f) overlay_add(f, logo, (OV_W - logo->w) / 2, 60, logo->w, logo->h, (int)(k * 255), false);
        show(f, W_PRESENTS, -1, 360, shown(t, 1.0f, T_TITLE - 0.15f, 0.5f), cream);
    }
    if (title != NULL && t >= T_TITLE && t < B(2.5f)) {  // it lands on the first kick
        const float out = 1 - smooth(B(2.5f) - 0.3f, B(2.5f), t), in = 1 - smooth(0, 0.22f, t - T_TITLE);
        const float s = 1 - 0.375f * in;
        const int   w = overlay_scaled(title->w, s), h = overlay_scaled(title->h, s);
        overlay_add(f, title, (OV_W - w) / 2, 24 + (title->h - h) / 2, w, h, (int)(255 * out * minf(1, (t - T_TITLE) * 12)), false);
        show(f, W_2026, -1, 150, smooth(T_TITLE + 2 * BEAT, T_TITLE + 2 * BEAT + 0.1f, t) * out, yellow);
        show(f, W_STARTS, -1, 424, smooth(T_TITLE + BAR, T_TITLE + BAR + 0.4f, t) * out, cream);
    }
    const float end = 1 - smooth(T_END - 1.4f, T_END - 0.3f, t), k = smooth(T_CARD, T_CARD + 0.5f, t) * end;
    if (t >= T_CARD) overlay_add_a8(f, shade, 0, 0, SHADE_W, OV_H, (int)(255 * k), 0x07081A);  // under all words
    for (int i = 0; i < WORDS; i++) {
        // one line at a time: gone before the next comes
        float to = song_words[i].to + 0.3f;
        if (i + 1 < WORDS && to > song_words[i + 1].from - 0.2f) to = song_words[i + 1].from - 0.2f;
        if (i == WORDS - 1) to = T_CARD + 1.0f;
        if (t >= song_words[i].from - 0.2f && t < to) show(f, i, -1, 426, shown(t, song_words[i].from - 0.2f, to, 0.2f), song_words[i].loud ? yellow : cream);
    }
    // what is heard, and what is not
    show(f, W_DOTS, 407, 64, shown(t, B(12.85f), B(13.25f), 0.05f), cream);
    for (int i = 0; i < 9 && t > T_KNOCKS && t < T_LIGHT; i++) {
        const float rap = T_KNOCKS + (i / 3) * MOVE_KNOCK_PERIOD + 0.3f + 0.25f * (i % 3);
        static const int16_t at[3][3][2] = {{{480, 20}, {580, 80}, {500, 150}}, {{330, 10}, {400, 70}, {310, 130}}, {{540, 30}, {590, 80}, {520, 130}}};
        show(f, W_TOK, at[i / 3][i % 3][0], at[i / 3][i % 3][1], smooth(rap - 0.03f, rap + 0.02f, t) * (1 - smooth(rap + 0.35f, rap + 0.5f, t)), i % 3 == 1 ? yellow : 0xFF5A4A);
    }
    // the days
    static const struct {
        float from, to;
    } day[6] = {{B(41), B(42)}, {B(42), B(44.5f)}, {B(44.5f), B(47)}, {B(80.5f), B(81.5f)}, {B(81.5f), B(83)}, {B(83), B(85)}};
    for (int i = 0; i < 6; i++)
        if (t >= day[i].from && t < day[i].to) show(f, W_D29 + i, 30, 24, shown(t, day[i].from - 0.1f, day[i].to + 0.1f, 0.2f), yellow);
    // ten to one
    static const uint32_t hot[10] = {0xFF5A4A, 0xFF8A2E, 0xFFC23A, 0xB8E63C, 0x4BE06E, 0x35E0C8, 0x45B4FF, 0x8A8CFF, 0xC878FF, 0xFF6FC8};
    if (t >= T_COUNT - 0.02f && t < T_MIDNIGHT - 0.02f) {
        const float u = (t + 0.02f - T_COUNT) / T_COUNT_STEP;
        const int   n = (int)u;
        static const int16_t at[10] = {-1, -1, 560, 560, 60, 60, -1, -1, -1, -1};  // beside the door and the house
        if (n < 10) show(f, W_COUNT10 + n, at[n], 28, 1 - smooth(0.86f, 1.0f, u - n), hot[n]);
    }
    show(f, W_2027, -1, 296, smooth(T_MIDNIGHT + BEAT - 0.02f, T_MIDNIGHT + BEAT + 0.03f, t) * (1 - smooth(B(62.65f), B(62.8f), t)), yellow);  // with the cut to the sky: in the close-up it would hide the bottle
    if (t < T_CARD) return;
    // the card: what and where at once, the rest after the last line is sung
    const float later = smooth(T_CARD + 1.1f, T_CARD + 1.7f, t) * end;
    if (title != NULL) overlay_add(f, title, 15, 16, overlay_scaled(title->w, 11 / 16.0f), overlay_scaled(title->h, 11 / 16.0f), (int)(255 * k), false);
    show(f, W_2026, 540, 8, k, yellow);  // with its halo just inside: the PPA leaves out what stands over the edge
    for (int i = 0; i < W_CARD_END - W_CARD; i++) show(f, W_CARD + i, 21, card[i].y, i < 4 ? k : later, card[i].rgb);
    show(f, W_DAYS, 345, 203, k, 0x35E0C8);
    const float two = fmodf(N.b, 8);  // two bars "Press a key!", two "C: carbid!"
    show(f, (int)(N.b / 8) & 1 ? W_HINT_C : W_HINT, 452, 384, later * (0.6f + 0.4f * N.kick) * smooth(0, 0.15f, two) * (1 - smooth(7.7f, 8, two)), yellow);
    if (logo != NULL) overlay_add(f, logo, 706, 400, overlay_scaled(logo->w, 4 / 16.0f), overlay_scaled(logo->h, 4 / 16.0f), (int)(255 * k), false);
}

// ---------------------------------------------------------------- the files

// The actors' colours in the light of a mood: 0 the lamps inside and the
// party's light, 1 the street at night and the fireworks
static void dress(void) {
    static const float night[2][3] = {{1.08f, 0.98f, 0.86f}, {1.04f, 0.93f, 0.90f}};
    static const float fire[2][3]  = {{1.25f, 0.62f, 1.05f}, {1.30f, 1.12f, 0.92f}};
    for (int m = 0; m < 2; m++) stage_actor_texture(m, crew_texture(), night[m], fire[m]);
}

int story_load(int what, uint8_t* b, size_t size) {
    make_words();
    if (what == STORY_LOGO) return (logo = overlay_image_load(b, (uint32_t)size)) != NULL ? 0 : fail("not an image");
    if (what == STORY_TITLE) return (title = overlay_image_load(b, (uint32_t)size)) != NULL ? 0 : fail("not an image");
    if (what == STORY_SET) {
        fireworks_init();
        return set_load(b, size) == 0 ? 0 : fail(set_error());
    }
    if (what != STORY_CREW) return fail("what is this?");
    if (crew_load(b, size) != 0) return fail(crew_error());
    dress();
    return 0;
}

// ------------------------------------------------------------- on the badge

int story_playing(void) {
    return play.on;
}
// Where one can fly: boxes that overlap, well inside the walls: the near plane's corners are 0.4 m from the eye. x, y, z from and to
#define AIR  0.43f
#define SIDE 0.30f  // in a doorway, which one goes through looking ahead
static const float air[][6] = {
    {-7.4f, 14.8f, 0.45f, 3.0f, -5.0f, -AIR},                                                                 // the street: so high, and
    {-7.4f, 14.8f, 0.45f, 2.2f, -8.2f, -4.8f},                                                                // lower near the hedge: no dark ground behind it
    {P_DOOR_X0 + SIDE, P_DOOR_X1 - SIDE, 0.4f, P_DOOR_H - 0.28f, -0.8f, P_HALL_Z0 + 0.9f},                         // the green door
    {P_HALL_X0 + 0.62f, P_HALL_X1 - AIR, 0.4f, P_CEILING - 0.3f, P_HALL_Z0 + 0.3f, P_HALL_Z1 - AIR},              // the hall, but for the open leaf
    {P_HALL_DOOR_X0 + SIDE, P_HALL_DOOR_X1 - SIDE, 0.4f, P_HALL_DOOR_H - 0.28f, P_HALL_Z1 - 0.8f, P_ROOM_Z0 + 0.8f},
    {P_ROOM_X0 + AIR, P_ROOM_X1 - AIR, 0.35f, P_CEILING - 0.35f, P_ROOM_Z0 + AIR, P_BAR_EDGE0 - AIR},            // before the bar
    {P_ROOM_X0 + AIR, P_ROOM_X1 - AIR, P_BAR_H + 0.3f, P_CEILING - 0.35f, P_BAR_EDGE0 - 0.5f, P_ROOM_Z1 - AIR},  // over it, and behind
    {P_ROOM_WEST_X0 + AIR, P_ROOM_WEST_X1 - AIR, 0.35f, P_CEILING - 0.35f, P_ROOM_WEST_Z0 + AIR, P_ROOM_Z0 + 0.8f},
    {P_DESK_ROOM_X1 - 0.8f, P_ROOM_X0 + 0.8f, 0.4f, P_DESK_DOOR_H - 0.28f, P_DESK_DOOR_Z0 + SIDE, P_DESK_DOOR_Z1 - SIDE},
    {P_DESK_ROOM_X0 + AIR, P_DESK_ROOM_X1 - AIR, 0.95f, P_CEILING - 0.35f, P_DESK_ROOM_Z0 + AIR, P_DESK_ROOM_Z1 - AIR},
};
static int in_air(const float p[3]) {
    static const float arcade[2] = {P_ARCADE};
    if (p[1] < 2.2f && fabsf(p[0] - arcade[0]) < 0.75f && fabsf(p[2] - arcade[1]) < 0.75f) return 0;
    for (int i = 0; i < (int)(sizeof(air) / sizeof(air[0])); i++) {
        const float* a = air[i];
        if (p[0] >= a[0] && p[0] <= a[1] && p[1] >= a[2] && p[1] <= a[3] && p[2] >= a[4] && p[2] <= a[5]) return 1;
    }
    return 0;
}
int story_flying(void) {
    return fly.on;
}
int story_at_arcade(void) {
    return fly.on && fly.at_arcade && !arcade_active();
}
int story_at_cat(void) {
    return fly.on && fly.at_cat && pet_age < 0 && !arcade_active();
}
void story_pet(uint32_t t_ms) {
    if (!story_at_cat()) return;
    pet_at = t_ms > 0 ? t_ms : 1;
    const float at[3] = {CAT_BAR_X, P_BAR_H + 0.1f, CAT_BAR_Z};
    float       gain, pan;
    heard_here(at, 1.0f, &gain, &pan);
    sfx_play_ex(SFX_PURR, 350, 1.2f, pan * 0.5f, 1, t_ms);
}
// Where a cork can be: the street and the rooms to their walls. Above the
// street's wall there is only sky
static int cork_room(const float p[3]) {
    static const float R = 0.02f;
    static const float room[][6] = {
        {P_BUILDING_X0 - 20, P_BUILDING_X1 + 20, 0, 60, -30, -0.02f},
        {P_BUILDING_X0 - 20, P_BUILDING_X1 + 20, 3.4f, 60, -1, 60},
        {P_DOOR_X0, P_DOOR_X1, 0, P_DOOR_H, -0.5f, P_HALL_Z0 + 0.1f},
        {P_HALL_X0, P_HALL_X1, 0, P_CEILING, P_HALL_Z0, P_HALL_Z1},
        {P_HALL_DOOR_X0, P_HALL_DOOR_X1, 0, P_HALL_DOOR_H, P_HALL_Z1 - 0.1f, P_ROOM_Z0 + 0.1f},
        {P_ROOM_X0, P_ROOM_X1, 0, P_CEILING, P_ROOM_Z0, P_ROOM_Z1},
        {P_ROOM_WEST_X0, P_ROOM_WEST_X1, 0, P_CEILING, P_ROOM_WEST_Z0, P_ROOM_WEST_Z1 + 0.1f},
        {P_DESK_ROOM_X1 - 0.1f, P_ROOM_X0 + 0.1f, 0, P_DESK_DOOR_H, P_DESK_DOOR_Z0, P_DESK_DOOR_Z1},
        {P_DESK_ROOM_X0, P_DESK_ROOM_X1, 0, P_CEILING, P_DESK_ROOM_Z0, P_DESK_ROOM_Z1},
    };
    static const float full[][5] = {{P_BAR_X0, P_BAR_X1, P_BAR_H, P_BAR_EDGE0, P_BAR_EDGE1}, {P_DESK_X0, P_DESK_X1, P_DESK_H, P_DESK_Z0, P_DESK_Z1}};  // the bar, the desks: x, how high, z
    for (int i = 0; i < 2; i++)
        if (p[0] > full[i][0] && p[0] < full[i][1] && p[1] < full[i][2] + R && p[2] > full[i][3] && p[2] < full[i][4]) return 0;
    for (int i = 0; i < (int)(sizeof(room) / sizeof(room[0])); i++) {
        const float* a = room[i];
        if (p[0] >= a[0] + R * (i > 1) && p[0] <= a[1] - R * (i > 1) && p[1] >= a[2] + R && p[1] <= a[3] && p[2] >= a[4] && p[2] <= a[5]) return 1;
    }
    return 0;
}
static void shoot_cork(void) {
    const float c = cosf(fly.pitch), way[3] = {sinf(fly.yaw) * c, sinf(fly.pitch) + 0.10f, cosf(fly.yaw) * c};
    const int   i = cork_next++ % CORKS;
    for (int n = 0; n < 3; n++) cork[i].p[n] = fly.pos[n] + way[n] * 0.15f - (n == 1) * 0.05f, cork[i].v[n] = way[n] * 9;
    cork[i].age = 0;
    sfx_play_ex(SFX_POP, 0, 0.8f, 0, 1, (uint32_t)cork_next * 97);
}
static void cork_sound(const float p[3], float gain, float size) {
    float g, pan;
    heard_here(p, gain, &g, &pan);
    sfx_play_ex(SFX_KNOCK, 0, g, pan, size, (uint32_t)(int32_t)(p[0] * 1000) ^ (uint32_t)cork_next);
}
static void step_corks(float dt) {
    for (int i = 0; i < CREW_COUNT; i++) hit_k[i] = maxf(0, hit_k[i] - dt * 0.6f);
    for (int i = 0; i < CORKS; i++) {
        if (cork[i].age < 0) continue;
        cork[i].age += dt;
        if (cork[i].age > 6) cork[i].age = -1;
        float *p = cork[i].p, *v = cork[i].v;
        for (int s = 0; s < 4 && cork[i].age >= 0; s++) {  // small steps: 9 m a second is 0.3 m a picture
            const float h = dt / 4;
            v[1] -= 9.81f * h;
            for (int n = 0; n < 3; n++) {
                const float was = p[n], fast = fabsf(v[n]);
                p[n] += v[n] * h;
                if (cork_room(p)) continue;
                p[n] = was, v[n] *= n == 1 ? -0.45f : -0.55f;
                if (n == 1) v[0] *= 0.75f, v[2] *= 0.75f;
                if (fast < 0.6f) {
                    if (n == 1) v[1] = 0;
                    continue;
                }
                const int glass = n == 2 && p[2] < 0 && p[2] > -0.5f && p[1] > 0.92f && p[1] < 2.38f;
                cork_sound(p, minf(0.7f, 0.12f * fast), glass ? 1.0f : 0.4f);
            }
            for (int j = 0; j < nput; j++) {  // the people of the last picture
                stage_actor_t* const* all;
                const int             m = crew_actors(&all), who = put_who[j];
                if (j >= m || who >= PEOPLE || hit_k[who] > 0.8f) continue;
                const float dx = p[0] - all[j]->pos[0], dz = p[2] - all[j]->pos[2], d2 = dx * dx + dz * dz;
                if (d2 > 0.25f * 0.25f || p[1] < 0.1f || p[1] > 1.75f) continue;
                const float d = sqrtf(d2) + 1e-3f, in = v[0] * dx / d + v[2] * dz / d;
                if (in >= 0) continue;  // it flies away from there
                v[0] -= 1.4f * in * dx / d, v[2] -= 1.4f * in * dz / d, v[1] += 1.2f;
                hit_k[who] = 1.3f;
                cork_sound(p, 0.6f, 1.5f);
            }
        }
    }
}
void story_fly(int on, uint32_t t_ms) {
    if (!on) arcade_stop();
    if (on == fly.on) return;
    memset(&fly, 0, sizeof(fly));
    play.on = play.n = 0, carb.mode = 0, pop_at = pet_at = 0;
    for (int i = 0; i < CORKS; i++) cork[i].age = -1;
    memset(hit_k, 0, sizeof(hit_k));
    if (!on) return;
    fly.on = 1, fly.start = fly.last = t_ms, fly.mix = 1, fly.light = fly.before = L_FIRE;
    fly.pos[0] = DOOR_X, fly.pos[1] = 1.6f, fly.pos[2] = -6.0f;  // before the open door: the bar shines at its end
#ifndef ESP_PLATFORM
    if (getenv("STORY_FLY")) sscanf(getenv("STORY_FLY"), "%f,%f,%f,%f,%f", &fly.pos[0], &fly.pos[1], &fly.pos[2], &fly.yaw, &fly.pitch);  // x, y, z, yaw, pitch
#endif
}
static int zone_of(const float p[3]) {  // rooms that one can glide between
    const int z = set_zones(p);
    return p[1] > 3.2f ? 0 : z & SET_STREET ? SET_STREET : z & SET_BAR_ROOM ? SET_BAR_ROOM : z;
}
static void tour_step(int n) {
    fly.tour = n > STEPS ? 0 : n, fly.step_time = 0, fly.cut = 0;
    memcpy(fly.from, fly.pos, sizeof(fly.pos));
    fly.from[3] = fly.yaw, fly.from[4] = fly.pitch;
    if (!fly.tour) return;
    const step_t* s = &tour[fly.tour - 1];
    fly.cut = s->how == HOW_BODY || (s->how != HOW_HOUSE && zone_of(fly.pos) != zone_of(s->eye));  // not through a wall; but up from the street one sees where one goes
    const uint32_t ms = fly.last > 0 ? fly.last : 1;
    if (s->how == HOW_PURR) pet_at = ms + 900, sfx_play_ex(SFX_PURR, 1250, 1.2f, 0, 1, ms);
    else pet_at = 0;
    if (s->how == HOW_CARBIDE) carb.mode = 2, carb.at = ms + (uint32_t)(CARB_AT * 1000), sfx_play(SFX_CARBIDE, (uint32_t)(CARB_AT * 1000), 0.8f, 0);
    if (s->how == HOW_STARS || s->how == HOW_YEAR) sfx_play_ex(SFX_BANG, (uint32_t)(SKY_AT * 1000), 0.8f, 0, 1, ms);
}
void story_tour(uint32_t t_ms) {
    if (!fly.on || arcade_active()) return;
    fly.last = t_ms;
    tour_step(fly.tour + 1);
}
int story_touring(void) {
    return fly.tour;
}
// Somebody steers. Where one cannot fly: back to where the tour began
static void tour_end(void) {
    if (!fly.tour) return;
    fly.tour = 0, pet_at = 0;
    if (in_air(fly.pos)) return;
    memcpy(fly.pos, tour[0].eye, sizeof(fly.pos));
    fly.yaw = atan2f(tour[0].at[0] - tour[0].eye[0], tour[0].at[2] - tour[0].eye[2]), fly.pitch = 0;
}
// The eye glides from where it was to where the step looks from
static void tour_go(float dt) {
    fly.step_time += dt;
    const float over = fly.step_time - tour[fly.tour - 1].s;
    if (over >= 0) tour_step(fly.tour + 1), fly.step_time = over;  // so that it takes as long at any pace
    if (!fly.tour) return;
    const step_t* s = &tour[fly.tour - 1];
    float         eye[3], at[3];
    for (int i = 0; i < 3; i++) eye[i] = s->eye[i], at[i] = s->at[i];
    if (s->how == HOW_CARBIDE) {  // the lid flies: the eye goes along with it
        float high;
        const float a = maxf(0, fly.step_time - CARB_AT), way = lid_way(a, &high), k = smooth(0.3f, 1.6f, a);
        at[0] -= k * (way - 0.8f), at[1] = mixf(at[1], high, k);
    }
    const float d[3] = {at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]}, u = fly.cut ? 1 : smooth(0, s->how == HOW_HOUSE ? 3.0f : 1.8f, fly.step_time);
    const float turn = fmodf(atan2f(d[0], d[2]) - fly.from[3] + 9 * PI, 2 * PI) - PI;
    for (int i = 0; i < 3; i++) fly.pos[i] = mixf(fly.from[i], eye[i], u);
    fly.yaw = fly.from[3] + turn * u, fly.pitch = mixf(fly.from[4], atan2f(d[1], sqrtf(d[0] * d[0] + d[2] * d[2])), u);
    memset(fly.v, 0, sizeof(fly.v));
}
void story_fly_look(float yaw, float pitch) {
    if (fabsf(yaw) + fabsf(pitch) > 0.01f) tour_end();  // not for a table that shakes
    else if (fly.tour) return;
    fly.yaw += yaw, fly.pitch = clampf(fly.pitch + pitch, -1.1f, 1.1f);
}
void story_fly_move(uint32_t t_ms, float ahead, float right, float up, float turn, float look) {
    float       dt = (t_ms - fly.last) / 1000.0f;
    const float now = (t_ms - fly.start) / 1000.0f, want[5] = {ahead * 2.6f, right * 2.0f, up * 1.6f, turn * 1.7f, look * 1.1f};
    fly.last = t_ms;
    if (dt > 0.1f) dt = 0.1f;
    if (fabsf(ahead) + fabsf(right) + fabsf(up) + fabsf(turn) + fabsf(look) > 0.2f) tour_end();
    if (fly.tour) tour_go(dt);
    for (int i = 0; i < 5; i++) fly.v[i] += (want[i] - fly.v[i]) * (1 - expf(-dt * 7));
    fly.yaw += fly.v[3] * dt;
    fly.pitch = clampf(fly.pitch + fly.v[4] * dt, -1.1f, 1.1f);
    fly.mix   = minf(1, fly.mix + dt * 2.5f);
    const float s = sinf(fly.yaw), c = cosf(fly.yaw), go[3] = {(s * fly.v[0] + c * fly.v[1]) * dt, fly.v[2] * dt, (c * fly.v[0] - s * fly.v[1]) * dt};
    for (int i = 0; i < 3 && !fly.tour; i++) {  // each way on its own: along a wall, not stuck to it
        const float was = fly.pos[i];
        fly.pos[i] += go[i];
        if (!in_air(fly.pos)) fly.pos[i] = was;
    }
    step_corks(dt);
    fly.crackle -= dt;
    if (fly.crackle <= 0) {  // the sparkler in the street
        const float dx = fly.pos[0] - 4.9f, dz = fly.pos[2] + 3.1f, d = sqrtf(dx * dx + dz * dz), at[3] = {4.9f, 1.6f, -3.1f};
        fly.crackle = 0.9f;
        if (d < 7 && fly.pos[2] < 0) {
            float gain, pan;
            heard_here(at, 1, &gain, &pan);
            sfx_play_ex(SFX_CRACKLE, 0, 0.30f * (1 - d / 7), pan, 1, t_ms);
        }
    }
    if (now - fly.rockets * 0.85f > 2) fly.rockets = (int)(now / 0.85f);  // back from the arcade: not all that were missed at once
    if (how >= HOW_STARS) return;  // the tour's own ones, or none
    while (now > fly.rockets * 0.85f) rocket(fly.rockets * 0.85f, "qpwoeirutyalskdj z"[(fly.rockets * 7) % 18]), fly.rockets++;
}

int story_key(uint32_t t_ms, int key) {
    const int carbid = key == 'c' || key == 'C';  // hidden: the churn, not a rocket (C for carbid)
    const int bubbly = key == 'b' || key == 'B';  // a cork
    if (fly.on) {
        if (carbid) carbide(t_ms);
        if (bubbly) shoot_cork();
        return carbid || bubbly;
    }
    if (waiting) return 0;  // the clock to midnight: no key starts anything
    if (!play.on) {
        if (t_ms < (uint32_t)(T_CARD * 1000)) return 0;
        play.on = 1, play.n = 0, play.start = t_ms, carb.mode = 0, pop_at = 0;
    }
    play.last = t_ms;
    if (carbid) carbide(t_ms);
    else if (bubbly) {
        if (pop_at && t_ms >= pop_at && t_ms - pop_at < 4000) return 1;  // the next bottle
        pop_at = t_ms > 0 ? t_ms : 1;
        sfx_play(SFX_POP, (uint32_t)(POP_LEAD * 1000), 1.5f, 0);
    } else rocket((t_ms - play.start) / 1000.0f, key);
    return 1;
}
static void carbide(uint32_t t_ms) {
    const int mode = fly.on ? 2 : 1;
    if (carb.mode == mode && t_ms >= carb.at && t_ms - carb.at < (uint32_t)(CARB_RELOAD * 1000)) return;  // it reloads
    carb.mode = mode, carb.at = t_ms;
    float m[3], gain, pan;
    churn_mouth(m);
    heard_here(m, 1.0f, &gain, &pan);
    sfx_play(SFX_CARBIDE, 0, maxf(gain, 0.5f), pan);
#ifndef ESP_PLATFORM
    if (getenv("STORY_SOUNDS")) printf("SOUND %9.3f %-8s at %9.3f gain %.2f pan %+.2f size %.2f\n", t_ms / 1000.0, sound_name[SFX_CARBIDE], t_ms / 1000.0, maxf(gain, 0.5f), pan, 1.0);
#endif
}
static void rocket(float now, int key) {
    // who is burnt out makes room; then the oldest
    int n = 0;
    for (int i = 0; i < play.n; i++)
        if (now - play.own[i].t < life_of(play.own[i].kind)) play.own[n++] = play.own[i];
    play.n = n;
    if (n >= OWN_MAX) memmove(play.own, play.own + 1, sizeof(play.own[0]) * (size_t)--play.n);
    // the same key is the same rocket: left to right as on the keyboard
    static const char rows[] = "1234567890qwertyuiopasdfghjkl;zxcvbnm,./";
    const int         low = key >= 'A' && key <= 'Z' ? key + 32 : key;
    const char*       at = low > 0 && low < 127 ? strchr(rows, low) : NULL;
    const int         i = at ? (int)(at - rows) : (int)((unsigned)key % 40), col = i % 10, row = i / 10;
    static const uint8_t kinds[6] = {F_PEONY, F_CHRYS, F_RING, F_CRACKLE, F_WILLOW, F_PALM};
    const int kind = low == 'i' ? F_INVADER : low == 'p' ? F_PAC : low == ' ' ? F_CHRYS : kinds[(i * 7 + row) % 6];
    const int c = (i * 3 + row) % C_COLOURS;
    burst = play.own, nburst = play.n;
    add_burst(now + 0.75f, 2.4f + (low == ' ' ? 0 : (col - 4.5f) * 3.0f), low == ' ' ? 20.0f : 20.5f - row * 1.4f, 15, low == ' ' ? 17.0f : 10.5f, kind, c, (c + 2) % C_COLOURS, low == ' ' ? 1.0f : 0.6f);
    play.n = nburst;
}

static void led(uint8_t to[3], float r, float g, float b) {
    to[0] = (uint8_t)(clampf(r, 0, 1) * 255), to[1] = (uint8_t)(clampf(g, 0, 1) * 255), to[2] = (uint8_t)(clampf(b, 0, 1) * 255);
}
static void led_hue(uint8_t to[3], float h, float k) {
    h -= floorf(h);
    led(to, k * clampf(fabsf(h * 6 - 3) - 1, 0, 1), k * clampf(2 - fabsf(h * 6 - 2), 0, 1), k * clampf(2 - fabsf(h * 6 - 4), 0, 1));
}
static float carb_glow(float a, float phase) {  // the churn's glow after the flash: it flickers and dies
    return (1 - smooth(1.6f, 3.2f, a)) * (0.5f + 0.5f * expf(-a * 1.5f)) * (0.85f + 0.15f * sinf(a * 23 + phase));
}
void story_leds(uint32_t t_ms, uint8_t rgb[6][3]) {
    const float t = t_ms / 1000.0f, dark = N.fade;
    if (arcade_active()) {
        arcade_leds(rgb);
        return;
    }
    if (waiting) {  // the wait for midnight: amber that pulses on each wall second, the same on every badge; one LED for each 5 minutes
        const uint32_t film = (uint32_t)(T_MIDNIGHT * 1000), to_film = wait_ms > film ? wait_ms - film : 0;
        const int      last = to_film < 120000, every = last ? 500 : 1000;  // the last 2 minutes before the film: red, twice as fast
        const float    k = expf(-(float)((every - wait_ms % every) % every) / 150.0f);
        const int      lit = (int)minf(6, to_film / 300000 + 1);
        for (int i = 0; i < 6; i++)
            if (i < lit) led(rgb[i], 0.06f + 0.94f * k, last ? 0.02f : 0.03f + 0.42f * k, last ? 0 : 0.04f * k);
            else led(rgb[i], 0, 0, 0);
        return;
    }
    for (int i = 0; i < 6; i++) {
        uint8_t* o = rgb[i];
        if (carb_age >= 0 && carb_age < 3.2f) {  // the churn: all white, then an orange glow that dies
            const float w = expf(-carb_age * 10), k = carb_glow(carb_age, i * 1.7f);
            led(o, w + k, w + 0.36f * k, w + 0.05f * k);
        } else if ((fly.on && N.outside) || (!fly.on && play.on) || (!fly.on && t >= T_MIDNIGHT && t < B(80.5f))) {  // the sky's light, each a little of its own
            const float own = 0.55f + 0.45f * sinf(N.ft * 9 + i * 2.1f), k = minf(1, N.flash * 1.3f) * own;
            led(o, 0.01f + k * burst_rgb[0], 0.01f + k * burst_rgb[1], 0.03f + k * burst_rgb[2]);
        } else if (fly.on && fly.near_arcade) arcade_glow(o, i, t_ms);  // the machine's own lights
        else if (fly.on) led_hue(o, i / 6.0f + floorf(N.b) / 3, 0.25f + 0.6f * N.kick);
        else if (t < T_TITLE) led(o, 0, 0, 0.05f * dark);
        else if (t < B(2.5f)) led_hue(o, i / 6.0f, 0.35f);
        else if (t >= T_COUNT) {  // ten to one: as many as are left, from six on
            const float u = (t - T_COUNT) / T_COUNT_STEP;
            const int   left = 10 - (int)u;
            const float k = expf(-(u - floorf(u)) * 2.2f);
            if (t < T_MIDNIGHT) led(o, i < left ? 0.15f + 0.85f * k : 0, i < left && left > 3 ? 0.25f * k : 0, 0);
            else if (t < B(83)) led(o, 0.02f, 0.02f, 0.08f + 0.05f * sinf(t * 1.6f));
            else led_hue(o, i / 6.0f + t * (t < T_CARD ? 0.6f : 0.12f), (t < T_CARD ? 0.35f + 0.5f * N.kick : 0.3f) * dark);
        } else if (t < T_SPACE) {
            float k = 0;  // the knocks: white. Then the curtain's light, the door's
            for (int n = 0; n < 9 && t > T_KNOCKS && t < T_LIGHT; n++) {
                const float a = t - (T_KNOCKS + (n / 3) * MOVE_KNOCK_PERIOD + 0.3f + 0.25f * (n % 3));
                if (a >= 0) k = maxf(k, expf(-a * 14));
            }
            const float warm = 0.45f * smooth(T_LIGHT, T_LIGHT + 0.2f, t);
            led(o, k + warm, k * 0.9f + warm * 0.55f, k * 0.8f + warm * 0.15f + 0.04f * (1 - warm));
        } else if (t >= B(41) && t < B(47)) led(o, 0.02f, 0.02f, 0.08f + 0.05f * sinf(t * 1.6f));  // they sleep
        else led_hue(o, i / 6.0f + floorf(N.b) / 3, 0.25f + 0.6f * N.kick);  // the bar's rainbow, on the beat
    }
}

uint8_t story_keylight(const uint8_t rgb[6][3]) {
    int most = 0;  // as bright as the brightest LED: the knocks, the beat, the countdown, the fireworks, the game's flashes
    for (int i = 0; i < 18; i++) most = rgb[i / 3][i % 3] > most ? rgb[i / 3][i % 3] : most;
    float     k    = most / 255.0f;
    const int game = arcade_active();
    if (!game && !waiting) {
        if (carb_age >= 0 && carb_age < 3.2f) k = maxf(expf(-maxf(carb_age - 0.1f, 0) * 10), 0.4f * carb_glow(carb_age, 0));  // one colour only: the flash must stand out by its light, and last long enough for a slow bus to show it
        else if (fly.on && fly.near_arcade && !N.outside) k = 0.25f + 0.6f * N.kick;  // there one LED is always at its brightest
        else if (!fly.on && !play.on && N.t >= T_CARD) k = (0.15f + 0.45f * N.kick) * N.fade;  // "Press a key!"
    }
    if (game || fly.on || play.on) k = maxf(k, 0.15f);  // the keys are played: they can be found in the dark
    return (uint8_t)(clampf(k, 0, 1) * 100 + 0.5f);
}

void story_wait_ms(uint32_t ms_left) {
    waiting = (ms_left + 999) / 1000, wait_ms = ms_left;
}
float story_midnight_s(void) {
    return T_MIDNIGHT;
}
uint32_t story_card_ms(void) {
    return (uint32_t)(T_CARD * 1000);
}
void story_party(uint32_t t_ms) {
    if (play.on && play.by_itself) return;  // once: the first call's t_ms is where its rockets count from
    if (!play.on) story_key(t_ms, ' ');
    play.by_itself = 1, play.rockets = 0, party_ms = t_ms;
}
void story_party_stop(void) {
    play.on = play.n = play.by_itself = play.rockets = 0, carb.mode = 0;
}
int story_new_year(double now, double midnight, double before, uint32_t* left, uint32_t* t_ms) {
    const double start = midnight - T_MIDNIGHT;  // the film starts here, so that its countdown ends there
    if (now < midnight - before || now > midnight + 3600) return 0;
    if (now < start) {
        *left = (uint32_t)(midnight - now + 0.999);
        return 1;
    }
    *t_ms = (uint32_t)((now - start) * 1000);
    return now - start < T_END ? 2 : 3;
}
