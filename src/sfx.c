// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The sound effects, all made by code: a small synthesizer for each kind, a
// pool of voices, and the mix over the music. See sfx.h and sfx_mix.h.
//
// Each voice adds its samples, as integers, to one buffer: the sum is the same
// whatever voice slot a sound got, so the effects are the same, to the bit, for
// the same requests. Floats inside a voice; no tables.

#include "sfx_mix.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static void* big_alloc(size_t n) {
    return heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
#else
static void* big_alloc(size_t n) {
    return calloc(1, n);
}
#endif

#define VOICES 32
#define RING   64     // requests on their way; a power of two
#define CHUNK  SFX_CHUNK  // frames made at a time
#define LEVEL  0.32f  // the effects' master level, of full scale
#define CEIL   30500  // the limiter keeps the sum under this
#define DUCK   0.15f  // the music this much lower under the loudest near bangs, while they are young
#define DUCK_POP 0.6f // the music's level for the cork's first 80 ms
#define TAU    6.2831853f

typedef struct {
    uint8_t  id;
    uint32_t delay_ms;
    float    gain, pan, size;
    uint32_t seed;
} req_t;

// Damped tones: a knock's wood and glass, the carbide churn's metal
typedef struct {
    float ph[3], inc[3], a[3], d[3];
} modes_t;
// A bang, far or near, and the carbide: noise through two low-pass poles, a
// crack at its start, a thump that drops in pitch, a tail, and the echo off the
// houses on the other side. The carbide's crack is high-passed, its thump
// clipped soft (harmonics a small speaker plays) and the churn rings
typedef struct {
    float   crack, dcrack, kh, hp;  // kh: the crack's high-pass, 0 none
    float   body, dbody, tail, dtail, echo, decho;
    float   lp, lp2, k, elp, ek, norm, enorm;
    float   ph, inc, rinc, thump, dthump, drive;  // drive: the thump's soft clip, 0 none
    int32_t e1, e2;  // the echoes, in SLOW steps
    float   a1, a2;
    int32_t step, cl, cr;  // slow steps made; the last slow point, left and right
    modes_t ring;          // the churn: at half the rate
} boom_t;
// A rocket: a whistle that rises, with a hiss; or only a whoosh. The willow's
// whoosh falls, and fades (amp, damp)
typedef struct {
    float ph, inc, rinc, env, att, rise, lo, bp, f, rf, tone, amp, damp;
    int   whoosh;
} rise_t;
// Crackle, and the fizz after a cork: short ticks of high noise, each to a
// side. The cork: a click of high-passed noise, then the bottle's neck rings
// and rises
typedef struct {
    float l, r, dec, prev, p, dp, body, dbody;
    float ph, inc, rinc, top, pop, dpop;  // the neck's ring, rising to top
    float click, dclick, kh, hp;          // the click, high-passed
} tick_t;
// A knock on the window: wood and glass, three damped tones
typedef struct {
    modes_t m;
    float   click;
} knock_t;
// The arcade's blips and the fireworks' jokes: square waves, a sweep or a few
// notes, each sounding for note_on of its note_len; env0: each note starts there
typedef struct {
    float   ph, inc, rinc, env, denv, duty, noise, env0;
    int32_t note_len, note_age, note_on;
    int     note, notes;
    float   note_inc[8];
} chip_t;

// A cat's purr: a soft thud of low noise some 25 times a second, a little
// faster and louder as it breathes in than out
typedef struct {
    float ph, step, env, denv, lo, bp, f, breath, dbreath, amp;
} purr_t;

typedef struct {
    int      id;  // -1: free
    int32_t  wait, age, len;
    float    gl, gr, el, er;  // direct and echo, left and right, with the level in them
    float    gain, level;     // level: how loud it is now, for who is dropped
    int32_t  cl, cr;          // a voice made at half the rate: its last point
    uint32_t rng;
    union {
        boom_t  b;
        rise_t  w;
        tick_t  t;
        knock_t k;
        chip_t  c;
        purr_t  p;
    } u;
} voice_t;

static struct {
    uint32_t          rate;
    float             inv;
    req_t*            ring;
    volatile uint32_t head, tail;
    voice_t*          v;
    int32_t*          acc;   // CHUNK stereo frames
    int32_t*          slow;  // the bangs' points, every SLOW frames: CHUNK / SLOW + 2
    int32_t*          half;  // the points of the rockets and the crackle, every HALF frames: CHUNK / HALF + 2
    float             duck, lim;
    float             down, up, back;  // for a whole chunk: the music's level down and up, the limiter's back up
    float*            mix;  // CHUNK stereo frames, music and effects, before the limiter
    uint32_t          dropped, full;  // by the audio side; by the render side
    int               most, now;
    int               pos;    // frames of S.acc given out; CHUNK: none left
    float             bangs;  // how young and loud the near bangs are in S.acc
} S;
// Two more of the mix's state after S.mix, in PSRAM with the rest: the bangs of
// the chunk before, and the most the music may be (the cork)
#define LATE  S.mix[2 * CHUNK]
#define FLOOR S.mix[2 * CHUNK + 1]

#define HALF      2  // rockets and crackle: made at half the rate, drawn straight between
#define SLOW_BITS 3
#define SLOW      (1 << SLOW_BITS)  // a bang's low parts are made at an eighth of the rate, and drawn straight between

static inline uint32_t xs(uint32_t* r) {
    uint32_t x = *r;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return *r = x;
}
static inline float noise(uint32_t* r) {  // -1 to 1
    return (float)(int32_t)xs(r) * 4.656613e-10f;
}
static inline float uni(uint32_t* r) {  // 0 to 1
    return (float)(xs(r) >> 8) * 5.9604645e-8f;
}
static float dec(float tau_s) {  // the factor a sample for a fall to 1/e in tau_s
    return expf(-S.inv / tau_s);
}
static float dec2(float tau_s) {  // the same for a voice made at half the rate
    return expf(-HALF * S.inv / tau_s);
}
static float pole(float hz) {  // a one-pole low-pass's factor
    return 1 - expf(-TAU * hz * S.inv);
}
static inline float sine(float ph) {  // ph -1 to 1: about sin(pi ph)
    return 4 * ph * (1 - fabsf(ph));
}
static inline float wrap(float ph) {
    return ph >= 1 ? ph - 2 : ph;
}
static inline int32_t secs(float s) {
    return (int32_t)(s * (float)S.rate);
}

int sfx_init(uint32_t rate) {
    if (S.v != NULL) return 0;
    char* m = big_alloc(sizeof(req_t) * RING + sizeof(voice_t) * VOICES + sizeof(int32_t) * 2 * (CHUNK + CHUNK / SLOW + 2 + CHUNK / HALF + 2) + sizeof(float) * (2 * CHUNK + 2));
    if (m == NULL) return -1;
    voice_t* v = (voice_t*)(m + sizeof(req_t) * RING);
    S.ring     = (req_t*)m;
    S.acc      = (int32_t*)(m + sizeof(req_t) * RING + sizeof(voice_t) * VOICES);
    S.slow     = S.acc + 2 * CHUNK;
    S.half     = S.slow + 2 * (CHUNK / SLOW + 2);
    S.mix      = (float*)(S.half + 2 * (CHUNK / HALF + 2));
    for (int i = 0; i < VOICES; i++) v[i].id = -1;
    S.rate = rate, S.inv = 1.0f / (float)rate, S.duck = 1, S.lim = 1, S.pos = CHUNK, FLOOR = 1;
    S.down = 1 - expf(-CHUNK * S.inv / 0.012f), S.up = 1 - expf(-CHUNK * S.inv / 0.15f), S.back = 1 - expf(-CHUNK * S.inv / 0.05f);
    __atomic_store_n(&S.v, v, __ATOMIC_RELEASE);  // all ready: from here on both sides may use it
    return 0;
}

// ---- the render side: one producer at a time
void sfx_play_ex(int id, uint32_t delay_ms, float gain, float pan, float size, uint32_t seed) {
    if (__atomic_load_n(&S.v, __ATOMIC_ACQUIRE) == NULL || id < 0 || id >= SFX_ALL || !(gain > 0.001f)) return;
    const uint32_t h = S.head;
    if (h - __atomic_load_n(&S.tail, __ATOMIC_ACQUIRE) >= RING) {
        S.full++;
        return;
    }
    S.ring[h % RING] = (req_t){(uint8_t)id, delay_ms, gain > 1.5f ? 1.5f : gain, pan < -1 ? -1 : pan > 1 ? 1 : pan, size > 0.05f ? size : 0.05f, seed | 1};
    __atomic_store_n(&S.head, h + 1, __ATOMIC_RELEASE);
}
void sfx_play(int id, uint32_t delay_ms, float gain, float pan) {
    uint32_t g, p;  // the same request, the same sound
    memcpy(&g, &gain, 4), memcpy(&p, &pan, 4);
    sfx_play_ex(id, delay_ms, gain, pan, 1, (uint32_t)id * 2654435761u ^ delay_ms * 40503u ^ g ^ (p << 7));
}

// ---- the audio side
static void start(voice_t* v, const req_t* q) {
    const float s = q->size, g = q->gain * LEVEL * 32767;
    const float a = (q->pan + 1) * (TAU / 8);  // as loud in the middle as at a side
    memset(&v->u, 0, sizeof(v->u));
    v->id = q->id, v->age = 0, v->rng = q->seed, v->gain = q->gain, v->level = q->gain;
    v->gl = g * cosf(a), v->gr = g * sinf(a), v->el = v->er = 0, v->cl = v->cr = 0;
    const float hi = HALF * S.inv;  // a second, in steps of a voice made at half the rate
    for (int i = 0; i < 3; i++) xs(&v->rng);
    uint32_t* r = &v->rng;
    switch (q->id) {
        case SFX_BANG:
        case SFX_BANG_FAR:
        case SFX_SNAP:
        case SFX_CARBIDE: {
            boom_t*   b    = &v->u.b;
            const int far  = q->id == SFX_BANG_FAR, carb = q->id == SFX_CARBIDE, snap = q->id == SFX_SNAP;
            const float sz = carb ? 1 : s < 0.4f ? 0.4f : s > 1.8f ? 1.8f : s;
            // all but the crack and the ring at an eighth of the rate (SLOW): it is all low
            b->crack = far ? 0.08f : carb ? 1.2f : snap ? 0.9f : 0.55f, b->dcrack = dec(far ? 0.012f : carb ? 0.010f : snap ? 0.003f : 0.004f);
            b->body = 1, b->dbody = dec((1.0f / SLOW) * (carb ? 0.45f * s : 0.10f + 0.14f * sz));
            b->tail = carb ? 0.55f : 0.30f, b->dtail = dec((1.0f / SLOW) * (carb ? 1.6f * s : (0.18f + 0.38f * sz) * (snap ? 0.5f : 1)));
            b->k     = pole(SLOW * (carb ? 450 : far ? 170 / sz : 620 / sz));
            b->ek    = pole(SLOW * (carb ? 160 : far ? 120 / sz : 330 / sz));
            b->norm = 0.9f / sqrtf(b->k), b->enorm = 1.1f / sqrtf(b->ek);  // low-passed noise is quieter: as loud again
            const float hz = carb ? 70 : 80 / sz;
            b->inc = 2 * hz * SLOW * S.inv, b->rinc = expf(logf(0.55f) * SLOW * S.inv / 0.35f);
            b->thump = far ? 0.15f : carb ? 1.3f : 0.8f, b->dthump = dec((1.0f / SLOW) * (carb ? 0.35f : 0.06f + 0.08f * sz));
            const float e1 = carb ? 0.22f + 0.08f * uni(r) : far ? 0.17f + 0.08f * uni(r) : 0.08f + 0.07f * uni(r);
            b->e1 = secs(e1) / SLOW, b->e2 = secs(e1 * 2.3f + 0.03f) / SLOW;
            b->a1 = far ? 0.6f : 0.42f, b->a2 = far ? 0.35f : 0.2f;
            b->decho = dec((1.0f / SLOW) * (carb ? 0.9f * s : 0.16f + 0.25f * sz));
            v->len = secs(carb ? 6.0f * s : ((far ? 0.9f : 0.6f) + 1.6f * sz) * (snap ? 0.7f : 1));
            if (carb) {  // a hard crack, the thump with its harmonics, the churn's ring
                static const float hz3[3] = {410, 980, 1730}, amp[3] = {0.7f, 0.5f, 0.35f}, tau[3] = {0.6f, 0.4f, 0.25f};
                b->kh = pole(1000), b->drive = 2;
                for (int i = 0; i < 3; i++) b->ring.inc[i] = 2 * hz3[i] * (0.95f + 0.1f * uni(r)) * hi, b->ring.a[i] = amp[i], b->ring.d[i] = dec2(tau[i] * s);
            }
            v->el = g * 0.9f * sinf(a), v->er = g * 0.9f * cosf(a);  // the houses send it back from the other side
            break;
        }
        case SFX_ROCKET: {
            rise_t* w = &v->u.w;
            w->rise   = 1.25f * s;
            w->whoosh = (xs(r) % 3) == 0;  // one in three
            const float f0 = 620 + 380 * uni(r), f1 = f0 * (2.6f + 0.9f * uni(r));
            w->inc = 2 * f0 * hi, w->rinc = expf(logf(f1 / f0) * hi / w->rise);
            w->f = 2 * sinf(TAU / 2 * 350 * hi), w->rf = expf(logf(5.0f) * hi / w->rise);
            w->att = 1 - dec2(w->whoosh ? 0.25f : 0.05f), w->tone = 0.7f, w->amp = 0.9f, w->damp = 1;
            v->len = secs(w->rise + 0.06f);
            break;
        }
        case SFX_FALL: {  // the willow's stars come down: a band of noise that falls, and fades
            rise_t* w = &v->u.w;
            w->rise = 2.6f * s, w->whoosh = 1;
            const float f0 = 2600 + 600 * uni(r), f1 = 380 + 120 * uni(r);
            w->f = 2 * sinf(TAU / 2 * f0 * hi), w->rf = expf(logf(f1 / f0) * hi / w->rise);
            w->att = 1 - dec2(0.30f), w->amp = 0.9f, w->damp = dec2(0.9f * s);
            v->len = secs(w->rise + 0.06f);
            break;
        }
        case SFX_PURR: {
            purr_t* p  = &v->u.p;
            p->step    = hi, p->denv = dec2(0.011f), p->dbreath = hi / 1.5f;
            p->f       = 2 * sinf(TAU / 2 * 330 * hi);  // high for a cat: the badge's speaker has no lows
            v->len     = secs(5.0f);
            break;
        }
        case SFX_CRACKLE:
        case SFX_POP: {
            tick_t* t = &v->u.t;
            const int pop = q->id == SFX_POP;
            t->dec  = dec2(pop ? 0.0004f : 0.0003f);
            t->p    = (pop ? 110 : 200) * hi, t->dp = dec2(pop ? 0.35f : 0.7f * s);  // ticks a second, fewer later
            t->body = pop ? 0.14f : 0, t->dbody = dec2(0.25f);                      // the fizz's hiss
            if (pop) {  // the click: 1.5 ms of noise above 800 Hz; the neck rings at 500 to 700 Hz and rises to 900 in 15 ms
                const float f0 = 500 + 200 * uni(r);
                t->click = 1.6f, t->dclick = dec2(0.0004f), t->kh = 1 - expf(-TAU * 800 * hi);
                t->inc = 2 * f0 * hi, t->top = 2 * (880 + 40 * uni(r)) * hi, t->rinc = expf(logf(900 / f0) * hi / 0.015f), t->pop = 0.15f, t->dpop = dec2(0.025f);
            }
            v->len = secs(pop ? 1.2f : 1.4f * s);
            break;
        }
        case SFX_KNOCK: {
            knock_t*           k    = &v->u.k;
            static const float hz[3] = {190, 1350, 3100}, amp[3] = {0.9f, 0.45f, 0.22f}, tau[3] = {0.028f, 0.014f, 0.006f};
            const int          tick = s < 0.5f;  // plastic: only the high partial, dry
            const float        big  = s > 1 ? s : 1;  // larger: lower and longer
            for (int i = 0; i < 3; i++) k->m.inc[i] = 2 * hz[i] / big * (0.94f + 0.12f * uni(r)) * S.inv, k->m.a[i] = tick && i < 2 ? 0 : amp[i], k->m.d[i] = dec(tau[i] * big * (tick ? 0.6f : 1));
            k->click = tick ? 0.3f : 0.5f * big;
            v->len   = secs(tick ? 0.05f : 0.18f * big);
            break;
        }
        default: {  // the arcade: square waves
            chip_t* c = &v->u.c;
            c->duty = 0.5f, c->env = 0.8f, c->notes = 1, c->rinc = 1, c->note_on = INT32_MAX;
            float hz[8] = {440, 0, 0, 0}, len = 0.15f;
            if (q->id == SFX_JUMP) hz[0] = 260, c->rinc = expf(logf(3.0f) * S.inv / 0.14f), len = 0.16f, c->denv = dec(0.12f);
            else if (q->id == SFX_HIT) hz[0] = 330, c->rinc = expf(logf(70 / 330.0f) * S.inv / 0.22f), len = 0.24f, c->denv = dec(0.12f), c->noise = 0.5f, c->duty = 0.35f;
            else if (q->id == SFX_CATCH) hz[0] = 988, hz[1] = 1319, c->notes = 2, len = 0.05f, c->denv = dec(0.12f), c->duty = 0.25f;
            else if (q->id == SFX_WAKA) {  // wa-ka, wa-ka: two pairs a mouth
                for (int i = 0; i < 8; i++) hz[i] = i & 1 ? 440 : 290;
                c->notes = 8, len = 0.1125f, c->denv = dec(0.25f), c->env0 = 0.8f, c->duty = 0.5f;
            } else if (q->id == SFX_MARCH) {  // the invaders: four falling notes, short, on the half beats
                hz[0] = 196, hz[1] = 175, hz[2] = 165, hz[3] = 147;
                c->notes = 4, len = 0.214f, c->note_on = secs(0.09f), c->denv = dec(0.12f), c->env0 = 0.8f, c->duty = 0.4f;
            } else hz[0] = 523, hz[1] = 659, hz[2] = 784, hz[3] = 1047, c->notes = 4, len = 0.065f, c->denv = dec(0.35f);  // the score
            for (int i = 0; i < 8; i++) c->note_inc[i] = hz[i] * S.inv;
            c->inc = c->note_inc[0], c->note_len = secs(len);
            v->len = c->note_len * c->notes + (q->id == SFX_SCORE || q->id == SFX_CATCH ? secs(0.08f) : 0);
            break;
        }
    }
}

// A point of a voice made at half the rate, kept for the next chunk's first
#define POINT(d, e)                                          \
    do {                                                     \
        cl = (int32_t)((d) * gl + (e) * el);                 \
        cr = (int32_t)((d) * gr + (e) * er);                 \
        out[2 * i] += cl, out[2 * i + 1] += cr;              \
    } while (0)
#define PUT(d, e)                                       \
    do {                                                \
        out[2 * i] += (int32_t)((d) * gl + (e) * el);     \
        out[2 * i + 1] += (int32_t)((d) * gr + (e) * er); \
    } while (0)

// Three damped tones added to out, n frames at the full rate
static void out_modes(modes_t* mo, int32_t* out, int n, float gl, float gr) {
    modes_t k = *mo;
    for (int i = 0; i < n; i++) {
        float d = 0;
        for (int j = 0; j < 3; j++) k.ph[j] = wrap(k.ph[j] + k.inc[j]), d += sine(k.ph[j]) * k.a[j], k.a[j] *= k.d[j];
        out[2 * i] += (int32_t)(d * gl), out[2 * i + 1] += (int32_t)(d * gr);
    }
    for (int j = 0; j < 3; j++)
        if (k.a[j] < 1e-5f) k.a[j] = 0;  // never into the denormals
    *mo = k;
}

// skip: where in the chunk it starts; m samples of it; slow: the chunk's slow
// points (n / SLOW + 2), the first the one it ended the last chunk with
static void boom(voice_t* v, int32_t* out, int m, int skip, int n) {
    boom_t      b  = v->u.b;
    const float gl = v->gl, gr = v->gr, el = v->el, er = v->er;
    uint32_t    r  = v->rng;
    int32_t*    sl = S.slow;
    if (b.crack > 0.001f) {  // the crack: all of it, at the full rate
        for (int i = 0; i < m; i++) {
            const float x = noise(&r);
            b.hp += b.kh * (x - b.hp);  // kh 0: the noise as it is
            const float d = (x - b.hp) * b.crack;
            out[2 * i] += (int32_t)(d * gl), out[2 * i + 1] += (int32_t)(d * gr);
            b.crack *= b.dcrack;
        }
    }
    sl[0] += b.cl, sl[1] += b.cr;
    const int last = (n - 1) / SLOW + 1;
    for (int k = (skip + SLOW - 1) / SLOW > 1 ? (skip + SLOW - 1) / SLOW : 1; k <= last; k++) {
        b.lp += b.k * (noise(&r) - b.lp), b.lp2 += b.k * (b.lp - b.lp2), b.elp += b.ek * (b.lp2 - b.elp);
        if (b.step == b.e1) b.echo += b.a1;
        if (b.step == b.e2) b.echo += b.a2;
        b.step++;
        float d = b.lp2 * (b.body + b.tail) * b.norm;
        if (b.thump > 0.001f) {
            b.ph = wrap(b.ph + b.inc), b.inc *= b.rinc;
            if (b.drive > 0) {  // x / (1 + |x|): its harmonics are heard where the low is not
                const float x = b.drive * sine(b.ph) * b.thump;
                d += 1.1f * x / (1 + fabsf(x));
            } else d += sine(b.ph) * b.thump;
            b.thump *= b.dthump;
        }
        const float e = b.elp * b.echo * b.enorm;
        b.cl = (int32_t)(d * gl + e * el), b.cr = (int32_t)(d * gr + e * er);
        sl[2 * k] += b.cl, sl[2 * k + 1] += b.cr;
        b.body *= b.dbody, b.tail *= b.dtail, b.echo *= b.decho;
    }
    v->age += m;
    if (v->len - v->age < secs(0.1f)) b.tail *= 0.7f, b.echo *= 0.7f, b.body *= 0.7f;  // the last 0.1 s: softly out
    v->u.b = b, v->rng = r;
    v->level = v->gain * (b.body + b.tail + b.thump * 0.5f + b.echo * 0.5f);
}

// out: the voice's first point in the half-rate buffer; n points
static void whistle(voice_t* v, int32_t* out, int n) {
    rise_t        w  = v->u.w;
    const float   gl = v->gl, gr = v->gr, el = 0, er = 0;
    int32_t       age = v->age, cl = v->cl, cr = v->cr;
    uint32_t      r   = v->rng;
    const int32_t fade = v->len - secs(0.08f);
    const float   att = w.att, rel = w.att * 8;
    if (w.whoosh) {  // a state-variable filter on noise, its middle rising
        for (int i = 0; i < n; i++, age += HALF) {
            w.env += ((age < fade) - w.env) * (age < fade ? att : rel);
            w.lo += w.f * w.bp;
            w.bp += w.f * (noise(&r) - w.lo - 0.7f * w.bp);
            w.f *= w.rf;
            POINT(w.env * w.amp * w.bp, 0);
            w.amp *= w.damp;
        }
    } else {  // a tone that rises
        for (int i = 0; i < n; i++, age += HALF) {
            w.env += ((age < fade) - w.env) * (age < fade ? att : rel);
            w.ph = wrap(w.ph + w.inc), w.inc *= w.rinc;
            POINT(w.env * w.tone * sine(w.ph), 0);
        }
    }
    v->u.w = w, v->rng = r, v->cl = cl, v->cr = cr, v->level = v->gain * w.env * w.amp * 0.6f;
}

// The churn's ring, n points at half the rate
static void ring(voice_t* v, int32_t* out, int n) {
    modes_t     k  = v->u.b.ring;
    const float gl = v->gl, gr = v->gr, el = 0, er = 0;
    int32_t     cl = v->cl, cr = v->cr;
    int         nm = 3;  // the modes still ringing: the highest goes first
    while (nm > 0 && k.a[nm - 1] == 0) nm--;
    for (int i = 0; i < n; i++) {
        float d = 0;
        for (int j = 0; j < nm; j++) k.ph[j] = wrap(k.ph[j] + k.inc[j]), d += sine(k.ph[j]) * k.a[j], k.a[j] *= k.d[j];
        POINT(d, 0);
    }
    for (int j = 0; j < 3; j++)
        if (k.a[j] < 0.002f) k.a[j] = 0;  // gone (-50 dB): never into the denormals
    v->u.b.ring = k, v->cl = cl, v->cr = cr;
}

// The same: n points at half the rate
static void ticks(voice_t* v, int32_t* out, int n) {
    tick_t      t  = v->u.t;
    const float gl = v->gl, gr = v->gr, el = v->gr, er = v->gl;  // "echo": the other side, for ticks that come from there
    int32_t     age = v->age, cl = v->cl, cr = v->cr;
    uint32_t    r   = v->rng;
    const float in  = 1.0f / (float)secs(0.08f);
    for (int i = 0; i < n; i++, age += HALF) {
        const uint32_t u = xs(&r);  // one number for the noise and for the tick
        const float    x = (float)(int32_t)u * 4.656613e-10f, hp = x - t.prev;
        t.prev = x;
        if ((float)(u & 0xFFFF) * (1 / 65536.0f) < t.p) {  // a tick: how loud, and to which side
            const float k = 0.25f + 0.75f * (float)(u >> 24) * (1 / 255.0f);
            if (u & 0x10000) t.l = k;
            else t.r = k;
        }
        const float soft = age < secs(0.08f) && t.body > 0 ? age * in : 1;  // the fizz comes up after the pop
        float       d = (hp * t.l + t.body * x) * soft, e = hp * t.r * soft;
        if (t.pop > 0.001f) {  // the cork: its click and the neck's ring, from the middle
            t.hp += t.kh * (x - t.hp);
            t.ph = wrap(t.ph + t.inc), t.inc = t.inc < t.top ? t.inc * t.rinc : t.top;
            const float c = (x - t.hp) * t.click + sine(t.ph) * t.pop;
            d += c, e += c, t.pop *= t.dpop, t.click *= t.dclick;
        }
        POINT(d, e);
        t.l *= t.dec, t.r *= t.dec, t.p *= t.dp, t.body *= t.dbody;
    }
    if (t.l < 1e-5f) t.l = 0;  // never into the denormals: they are slow
    if (t.r < 1e-5f) t.r = 0;
    if (t.click < 1e-5f) t.click = 0;
    v->u.t = t, v->rng = r, v->cl = cl, v->cr = cr, v->level = v->gain * (t.p * 75 + t.pop + t.body + t.click);
}

// The same: n points at half the rate
static void purr(voice_t* v, int32_t* out, int n) {
    purr_t        p  = v->u.p;
    const float   gl = v->gl, gr = v->gr, el = 0, er = 0;
    int32_t       age = v->age, cl = v->cl, cr = v->cr;
    uint32_t      r   = v->rng;
    const float   in  = 1.0f / (float)secs(0.35f);
    for (int i = 0; i < n; i++, age += HALF) {
        const int32_t left = v->len - age, end = age < left ? age : left;
        const float   soft = end <= 0 ? 0 : end < secs(0.35f) ? end * in : 1;
        p.breath += p.dbreath;
        if (p.breath >= 2) p.breath -= 2;
        const int   inhale = p.breath < 1;
        const float u = inhale ? p.breath : p.breath - 1, swell = 4 * u * (1 - u);  // between two breaths it is nearly still
        p.ph += (inhale ? 27.0f : 23.0f) * p.step;
        if (p.ph >= 1) p.ph -= 1, p.env = 1, p.amp = (0.25f + 0.75f * swell) * (inhale ? 1.0f : 0.75f);
        p.lo += p.f * p.bp;
        p.bp += p.f * (noise(&r) * p.env * p.amp - p.lo - 0.9f * p.bp);
        p.env *= p.denv;
        POINT(6.0f * soft * p.bp, 0);
    }
    if (p.env < 1e-5f) p.env = 0;
    v->u.p = p, v->rng = r, v->cl = cl, v->cr = cr, v->level = v->gain * 0.4f;
}

static void knock(voice_t* v, int32_t* out, int n) {
    knock_t     k  = v->u.k;
    const float gl = v->gl, gr = v->gr, el = 0, er = 0;
    uint32_t    r  = v->rng;
    for (int i = 0; i < n && k.click > 1e-5f; i++) {
        const float d = noise(&r) * k.click;
        k.click *= 0.93f;
        PUT(d, 0);
    }
    if (k.click < 1e-5f) k.click = 0;
    out_modes(&k.m, out, n, gl, gr);
    v->u.k = k, v->age += n, v->rng = r, v->level = v->gain * (k.m.a[0] + k.m.a[2]);
}

static void chip(voice_t* v, int32_t* out, int n) {
    chip_t      c  = v->u.c;
    const float gl = v->gl, gr = v->gr, el = 0, er = 0;
    uint32_t    r  = v->rng;
    for (int i = 0; i < n; i++) {
        if (++c.note_age >= c.note_len && c.note + 1 < c.notes) c.note_age = 0, c.inc = c.note_inc[++c.note], c.env = c.env0 > 0 ? c.env0 : c.env;
        c.ph += c.inc, c.inc *= c.rinc;
        if (c.ph >= 1) c.ph -= 1;
        float d = c.ph < c.duty ? 1 : -1;
        if (c.noise > 0) d = d * (1 - c.noise) + noise(&r) * c.noise;
        if (c.note_age >= c.note_on) d = 0;
        PUT(d * c.env, 0);
        c.env *= c.denv;
    }
    v->u.c = c, v->age += n, v->rng = r, v->level = v->gain * c.env;
}

// A request into a voice: a free one, or the quietest's when it is quieter.
// ready: frames of effects already made, which it comes after
static void take(const req_t* q, int32_t ready) {
    voice_t* best = NULL;
    for (int i = 0; i < VOICES; i++) {
        voice_t* v = &S.v[i];
        if (v->id < 0) {
            best = v;
            break;
        }
        if (best == NULL || v->level < best->level) best = v;
    }
    if (best->id >= 0 && best->level >= q->gain) {
        S.dropped++;
        return;
    }
    if (best->id >= 0) S.dropped++;
    start(best, q);
    const int32_t wait = (int32_t)((uint64_t)q->delay_ms * S.rate / 1000) - ready;
    best->wait = wait > 0 ? wait : 0;
}

// The effects of the next CHUNK frames into S.acc, always a whole chunk: a
// voice's points then fall the same whatever blocks the audio side asks for
static void render(void) {
    const int n = CHUNK;
    memset(S.acc, 0, sizeof(int32_t) * 2 * CHUNK);
    memset(S.slow, 0, sizeof(int32_t) * 2 * (CHUNK / SLOW + 2 + CHUNK / HALF + 2));  // and S.half
    int   slow = 0, half = 0, now = 0;
    float bangs = 0, low = 1;
    for (int i = 0; i < VOICES; i++) {
        voice_t* v = &S.v[i];
        if (v->id < 0) continue;
        now++;
        // the cork: the music steps aside from 30 ms before it to 80 ms after
        if (v->id == SFX_POP && v->wait < secs(0.03f) && v->age < secs(0.08f)) low = DUCK_POP;
        if (v->wait >= n) {
            v->wait -= n;
            continue;
        }
        const int skip = v->wait, left = v->len - v->age, m = n - skip < left ? n - skip : left;
        v->wait        = 0;
        int32_t* out   = S.acc + 2 * skip;
        switch (v->id) {
            case SFX_BANG:
            case SFX_BANG_FAR:
            case SFX_SNAP:
            case SFX_CARBIDE:
                boom(v, out, m, skip, n), slow = 1;
                if (v->u.b.ring.a[0] > 0) {  // the carbide's churn rings: at half the rate, as the rockets
                    const int k0 = (skip + HALF - 1) / HALF > 1 ? (skip + HALF - 1) / HALF : 1, last = (n - 1) / HALF + 1;
                    S.half[0] += v->cl, S.half[1] += v->cr;
                    ring(v, S.half + 2 * k0, last - k0 + 1), half = 1;
                }
                if (v->id != SFX_BANG_FAR && v->gain > 0.8f) {  // the music under a near, loud bang: only while it is young, the loudest
                    const float young = v->gain * v->u.b.body * v->u.b.body;
                    bangs = young > bangs ? young : bangs;
                }
                break;
            case SFX_PURR:
            case SFX_FALL:
            case SFX_ROCKET:
            case SFX_CRACKLE:
            case SFX_POP: {  // from the point at or after skip to the one after the chunk
                const int k0 = (skip + HALF - 1) / HALF > 1 ? (skip + HALF - 1) / HALF : 1, last = (n - 1) / HALF + 1;
                S.half[0] += v->cl, S.half[1] += v->cr;
                if (v->id == SFX_ROCKET || v->id == SFX_FALL) whistle(v, S.half + 2 * k0, last - k0 + 1);
                else if (v->id == SFX_PURR) purr(v, S.half + 2 * k0, last - k0 + 1);
                else ticks(v, S.half + 2 * k0, last - k0 + 1);
                v->age += m, half = 1;
                break;
            }
            case SFX_KNOCK: knock(v, out, m); break;
            default: chip(v, out, m); break;
        }
        if (v->age >= v->len) v->id = -1;
    }
    // the bangs' slow points into the half-rate ones, those into the chunk:
    // drawn straight between
    for (int j = 0; slow && j <= (n - 1) / HALF + 1; j++) {
        const int32_t* p = S.slow + 2 * (j * HALF >> SLOW_BITS);
        const int      f = j * HALF & (SLOW - 1);
        S.half[2 * j] += p[0] + ((p[2] - p[0]) * f >> SLOW_BITS), S.half[2 * j + 1] += p[1] + ((p[3] - p[1]) * f >> SLOW_BITS);
    }
    for (int i = 0; (half || slow) && i < n; i++) {
        const int32_t* p = S.half + 2 * (i >> 1);  // HALF is 2
        const int      f = i & 1;
        S.acc[2 * i] += p[0] + ((p[2] - p[0]) * f >> 1), S.acc[2 * i + 1] += p[1] + ((p[3] - p[1]) * f >> 1);
    }
    if (now > S.most) S.most = now;
    S.now = now, LATE = S.bangs, S.bangs = bangs, FLOOR = low;  // the duck a chunk late: the kick's attack goes by
}

void sfx_mix(int16_t* io, int frames) {
    if (__atomic_load_n(&S.v, __ATOMIC_ACQUIRE) == NULL) return;
    // what came in since the last time: it starts `delay_ms` from here, after
    // what is made already
    for (uint32_t t = S.tail; t != __atomic_load_n(&S.head, __ATOMIC_ACQUIRE); t++) {
        take(&S.ring[t % RING], CHUNK - S.pos);
        __atomic_store_n(&S.tail, t + 1, __ATOMIC_RELEASE);
    }
    for (int at = 0; at < frames;) {
        if (S.pos == CHUNK) render(), S.pos = 0;
        const int      n   = frames - at < CHUNK - S.pos ? frames - at : CHUNK - S.pos;
        const int32_t* acc = S.acc + 2 * S.pos;
        int16_t*       o   = io + 2 * at;
        at += n, S.pos += n;
        // the music under the bangs, and the limiter: at once down, slowly up
        float duck = 1 - DUCK * (LATE > 1 ? 1 : LATE);
        duck = duck < FLOOR ? duck : FLOOR;
        if (S.now == 0 && S.duck == 1 && S.lim == 1) continue;  // the music as it is
        if (duck == 1 && S.duck == 1 && S.lim == 1) {  // no bang: a plain sum, while it stays under the ceiling
            int over = 0;
            for (int i = 0; i < 2 * n; i++) {
                const int32_t x = o[i] + acc[i];
                over |= x > CEIL || x < -CEIL;
            }
            if (!over) {
                for (int i = 0; i < 2 * n; i++) o[i] = (int16_t)(o[i] + acc[i]);
                continue;
            }
        }
        // a chunk at a time: the music's level goes straight from where it was
        // to where it goes; the limiter's too, but down at once when a peak
        // would pass the ceiling
        const float part = (float)n / CHUNK;  // about right for a short piece
        const float d0 = S.duck, d1 = d0 + (duck - d0) * (duck < d0 ? S.down : S.up) * part;
        const float dd = (d1 - d0) / n;
        if (S.lim == 1) {  // in integers while the sum stays under the ceiling: the music's level in 2.30
            const int32_t q0 = (int32_t)(d0 * 1073741824.0f), dq = (int32_t)(dd * 1073741824.0f);
            int32_t       q = q0, over = 0;
            for (int i = 0; i < 2 * n; i += 2, q += dq) {
                const int32_t k = q >> 15, l = acc[i] + (o[i] * k >> 15), r = acc[i + 1] + (o[i + 1] * k >> 15);
                over |= l > CEIL || l < -CEIL || r > CEIL || r < -CEIL;
            }
            if (!over) {
                q = q0;
                for (int i = 0; i < 2 * n; i += 2, q += dq) {
                    const int32_t k = q >> 15;
                    o[i] = (int16_t)(acc[i] + (o[i] * k >> 15)), o[i + 1] = (int16_t)(acc[i + 1] + (o[i + 1] * k >> 15));
                }
                S.duck = d1 > 0.9999f ? 1 : d1;
                continue;
            }
        }
        float peak = 0, d = d0;
        for (int i = 0; i < 2 * n; i += 2, d += dd) {
            const float l = o[i] * d + (float)acc[i], r = o[i + 1] * d + (float)acc[i + 1];
            S.mix[i] = l, S.mix[i + 1] = r;
            const float al = l < 0 ? -l : l, ar = r < 0 ? -r : r;  // fmaxf and fabsf can be calls into the library
            peak = al > peak ? al : peak, peak = ar > peak ? ar : peak;
        }
        const float g0 = S.lim;
        float       g1 = g0 + (1 - g0) * S.back * part, g = g0;
        if (peak * g1 > CEIL) g1 = CEIL / peak;
        if (g1 < g0) g = g1;  // down: at once
        const float dg = (g1 - g) / n;
        for (int i = 0; i < 2 * n; i += 2, g += dg) {
            // under the ceiling: g at most CEIL / peak all through. Rounded, without a branch
            o[i] = (int16_t)((int32_t)(S.mix[i] * g + 32768.5f) - 32768), o[i + 1] = (int16_t)((int32_t)(S.mix[i + 1] * g + 32768.5f) - 32768);
        }
        S.duck = d1 > 0.9999f ? 1 : d1, S.lim = g1 > 0.9999f ? 1 : g1;
    }
}

int sfx_voices(void) {
    return S.now;
}
uint32_t sfx_dropped(void) {
    return S.dropped + S.full;
}
int sfx_most(void) {
    return S.most;
}
