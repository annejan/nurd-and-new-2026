// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The arcade machine's game (src/arcade.h). The pictures are drawn in "game
// pixels" through a canvas: the machine's screen in the set is 64 x 40 of
// them, a texel each; full screen 78 x 40 of them, 5 x 5 pixels each. Both use
// the same drawing below, so the game looks the same in the machine and on
// the badge's screen.
//
// Everything is in whole numbers, positions in 1/256 of a game pixel, at 60
// steps a second: the same inputs give the same game.

#include "arcade.h"

#include <stdio.h>
#include <string.h>

#include "demo.h"
#include "sfx.h"

// ---------------------------------------------------------------- drawing

enum { FLOOR = 33, ME = 15 };  // the road's top row; where the bottle stands in the attract mode

static uint32_t dice(uint32_t n) {  // any number from a number: as src/set.c has it
    n *= 0x9E3779B1u, n ^= n >> 15, n *= 0x85EBCA77u;
    return n ^ n >> 13;
}
static void box(const arcade_canvas_t* c, int x, int y, int w, int h, int colour) {
    c->box(c->to, x, y, w, h, colour);
}

// Letters and digits of 3 x 5 dots, a row a number, the left dot the highest
// bit; M, N, W are wider (the first number: how wide)
static const uint8_t* glyph(int ch) {
    static const uint8_t digit[10][6] = {{3, 7, 5, 5, 5, 7}, {3, 2, 6, 2, 2, 7}, {3, 7, 1, 7, 4, 7}, {3, 7, 1, 3, 1, 7}, {3, 5, 5, 7, 1, 1},
                                         {3, 7, 4, 7, 1, 7}, {3, 7, 4, 7, 5, 7}, {3, 7, 1, 1, 2, 2}, {3, 7, 5, 7, 5, 7}, {3, 7, 5, 7, 1, 7}};
    static const uint8_t letter[26][6] = {
        {3, 2, 5, 7, 5, 5},      {3, 6, 5, 6, 5, 6}, {3, 3, 4, 4, 4, 3},      {3, 6, 5, 5, 5, 6},     {3, 7, 4, 6, 4, 7}, {3, 7, 4, 6, 4, 4}, {3, 3, 4, 5, 5, 3},
        {3, 5, 5, 7, 5, 5},      {3, 7, 2, 2, 2, 7}, {3, 1, 1, 1, 5, 2},      {3, 5, 5, 6, 5, 5},     {3, 4, 4, 4, 4, 7}, {5, 17, 27, 21, 17, 17}, {4, 9, 13, 11, 9, 9},
        {3, 2, 5, 5, 5, 2},      {3, 6, 5, 6, 4, 4}, {3, 2, 5, 5, 6, 3},      {3, 6, 5, 6, 5, 5},     {3, 3, 4, 2, 1, 6}, {3, 7, 2, 2, 2, 2}, {3, 5, 5, 5, 5, 7},
        {3, 5, 5, 5, 2, 2},      {5, 17, 17, 21, 21, 10}, {3, 5, 5, 2, 5, 5}, {3, 5, 5, 2, 2, 2},     {3, 7, 1, 2, 4, 7}};
    static const uint8_t bang[6] = {1, 1, 1, 1, 0, 1}, dash[6] = {3, 0, 0, 7, 0, 0}, colon[6] = {1, 0, 1, 0, 1, 0}, space[6] = {3, 0, 0, 0, 0, 0};
    if (ch >= '0' && ch <= '9') return digit[ch - '0'];
    if (ch >= 'A' && ch <= 'Z') return letter[ch - 'A'];
    if (ch >= 'a' && ch <= 'z') return letter[ch - 'a'];
    return ch == '!' ? bang : ch == '-' ? dash : ch == ':' ? colon : space;
}
static int sign(const arcade_canvas_t* c, int ch, int x, int y, int size, int colour) {  // returns how wide
    const uint8_t* g = glyph(ch);
    for (int row = 0; row < 5; row++)
        for (int k = 0; k < g[0]; k++)
            if (g[1 + row] >> (g[0] - 1 - k) & 1) box(c, x + k * size, y + row * size, size, size, colour);
    return g[0] * size;
}
static int text_w(const char* s, int size) {
    int w = 0;
    for (; *s; s++) w += (glyph(*s)[0] + 1) * size;
    return w > 0 ? w - size : 0;
}
static void text(const arcade_canvas_t* c, const char* s, int x, int y, int size, int colour) {  // x < 0: in the middle
    if (x < 0) x = (c->w - text_w(s, size) + 1) / 2;
    for (; *s; s++) x += sign(c, *s, x, y, size, colour) + size;
}
// `digits` at least; x: the right end. The same as src/set.c's number()
static void number(const arcade_canvas_t* c, int n, int digits, int x, int y, int size, int colour) {
    for (int i = 0; i < digits || n > 0; i++, n /= 10)
        for (int k = 0; k < 15; k++)
            if (glyph('0' + n % 10)[1 + k / 3] >> (2 - k % 3) & 1) box(c, x - size * (3 + i * 4 - k % 3), y + k / 3 * size, size, size, colour);
}

// The night, the far houses, the road. way: how far it has come; sky: how far the stars have
static void backdrop(const arcade_canvas_t* c, int way, int sky) {
    const int inside = c->w - 2;
    box(c, 0, 0, c->w, c->h, ARC_SKY);
    for (int i = 0; i < 9; i++) {
        const uint32_t d = dice((uint32_t)i + 9);
        box(c, 1 + (int)((d % 62 + 62 * 64 - (unsigned)sky % 62) % 62) * inside / 62, 2 + (int)((d >> 8) % 20), 1, 1, ARC_STAR);
    }
    for (int i = 0, far = way / 4; i <= c->w / 8; i++) {  // houses, far away
        const int id = far / 8 + i, high = 4 + (int)(dice((uint32_t)id + 31) & 7);
        box(c, i * 8 - far % 8, FLOOR - high, 8, high, ARC_HILL);
    }
    box(c, 1, FLOOR, c->w, c->h, ARC_GROUND2);
    box(c, 1, FLOOR, c->w, 1, ARC_GROUND);
    for (int x = -(way % 12); x < c->w; x += 12) box(c, x, FLOOR + 3, 6, 2, ARC_GROUND);
}
static void crate(const arcade_canvas_t* c, int x, int high) {
    for (int k = 0; k < high; k++) {
        const int y = FLOOR - 7 * (k + 1);
        box(c, x - 4, y, 8, 7, ARC_WOOD_DARK), box(c, x - 3, y + 1, 6, 2, ARC_WOOD), box(c, x - 3, y + 4, 6, 2, ARC_WOOD);
    }
}
static void cap(const arcade_canvas_t* c, int x, int y, int n) {  // it turns: n
    if (n & 2) box(c, x - 2, y - 2, 4, 4, ARC_YELLOW), box(c, x - 1, y - 1, 2, 2, ARC_AMBER);
    else box(c, x - 1, y - 2, 2, 4, ARC_YELLOW);
}
// The bottle: a cap, a neck, a body with a label. y: its foot; it runs on the
// ground (step n), its feet together in the air; won: a sparkle
static void bottle(const arcade_canvas_t* c, int x, int y, int air, int n, int won) {
    box(c, x - 1, y - 11, 2, 1, ARC_WHITE);
    box(c, x - 1, y - 10, 2, 3, ARC_AMBER);
    box(c, x - 3, y - 7, 6, 7 - !air, ARC_AMBER);
    box(c, x - 3, y - 5, 6, 3, ARC_YELLOW);
    box(c, x - 1, y - 4, 2, 1, ARC_NAVY);
    if (!air) box(c, x - 3 + (n & 1) * 4, y - 1, 2, 1, ARC_WHITE);
    if (won) box(c, x + 5, y - 12, 1, 5, ARC_WHITE), box(c, x + 3, y - 10, 5, 1, ARC_WHITE);
}

// ---------------------------------------------------------------- the best five

enum { BEST = 5 };
static struct {
    char name[4];
    int  score;
} best[BEST];
static int  nbest;
static char file[100];  // in internal RAM on the badge: as small as the path needs

static int read_scores(const char* path) {
    FILE* f = fopen(path, "r");
    if (f == NULL) return 0;
    char line[40];
    int  ok = 1;
    nbest   = 0;
    while (ok && fgets(line, sizeof(line), f) != NULL) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (n == 0) continue;
        ok = nbest < BEST && n >= 5 && n <= 10 && line[3] == ' ';
        long v = 0;
        for (int i = 0; ok && i < 3; i++) ok = (line[i] >= 'A' && line[i] <= 'Z') || (line[i] >= '0' && line[i] <= '9');
        for (size_t i = 4; ok && i < n; i++) ok = line[i] >= '0' && line[i] <= '9', v = v * 10 + (line[i] - '0');
        if (!ok) break;
        memcpy(best[nbest].name, line, 3), best[nbest].name[3] = 0, best[nbest].score = (int)v, nbest++;
    }
    fclose(f);
    if (!ok) nbest = 0;
    for (int i = 1; i < nbest; i++)  // best first
        for (int j = i; j > 0 && best[j].score > best[j - 1].score; j--) {
            const int  s = best[j].score;
            char       m[4];
            memcpy(m, best[j].name, 4), best[j] = best[j - 1], memcpy(best[j - 1].name, m, 4), best[j - 1].score = s;
        }
    return 1;
}
void arcade_scores_file(const char* path) {
    nbest = 0, file[0] = 0;
    if (path == NULL || strlen(path) + 5 > sizeof(file)) return;
    strcpy(file, path);
    char tmp[sizeof(file) + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", file);
    if (!read_scores(file)) read_scores(tmp);  // a save that stopped half way
}
// Whole, under another name first: FAT renames only to a name that is free
static void save_scores(void) {
    if (!file[0]) return;
    char tmp[sizeof(file) + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", file);
    FILE* f = fopen(tmp, "w");
    if (f == NULL) return;
    int bad = 0;
    for (int i = 0; i < nbest; i++) bad |= fprintf(f, "%s %d\n", best[i].name, best[i].score) < 0;
    bad |= fclose(f) != 0;
    if (bad) {
        remove(tmp);
        return;
    }
    if (rename(tmp, file) != 0) remove(file), rename(tmp, file);
}
static void table(const arcade_canvas_t* c, int mark, int blink) {
    const int at = (c->w - 64) / 2;
    text(c, "BEST FIVE", -1, 2, 1, ARC_YELLOW);
    for (int i = 0; i < nbest; i++) {
        const int y = 9 + 6 * i, colour = i == mark ? (blink ? ARC_PINK : ARC_WHITE) : i == 0 ? ARC_CYAN : ARC_WHITE_DIM;
        sign(c, '1' + i, at + 5, y, 1, colour);
        text(c, best[i].name, at + 15, y, 1, colour);
        number(c, best[i].score, 5, at + 59, y, 1, colour);
    }
    if (nbest == 0) text(c, "NOBODY YET", -1, 17, 1, ARC_WHITE_DIM);
}

// ---------------------------------------------------------------- the attract mode

// It plays itself: everything follows from how far the bottle has come
enum { DEMO_STEP = 3, DEMO_FAR = 48 };
static int crate_at(int i) {
    return i * DEMO_FAR + (int)(dice((uint32_t)i) >> 8 & 7);
}
static int crates_high(int i) {
    return dice((uint32_t)i + 77) % 3 == 0 ? 2 : 1;
}
static void attract_game(const arcade_canvas_t* c, int n) {
    const int way = n * DEMO_STEP, here = way / DEMO_FAR;
    backdrop(c, way, n / 4);
    int jump = 0, caps = 0, over = 0, won = 0;
    for (int i = here > 0 ? here - 1 : 0; i <= here + 2; i++) {
        const int at = crate_at(i), d = at - way, x = ME + d, high = crates_high(i), top = high == 2 ? 18 : 13;
        if (i > 0 && d > -16 && d < 16) jump = top * (256 - d * d) / 256;
        if (i == 0) continue;  // the first one comes a little later
        crate(c, x, high);
        if (d > 0) cap(c, x, FLOOR - top - 5, n + i);
        for (int k = 0; k < 2; k++)
            if (d + 20 + k * 8 > 0) cap(c, x + 20 + k * 8, FLOOR - 5, n + i + k);
        if (d <= 0 && d > -9) won = 1;
        if ((d + 20 <= 0 && d + 20 > -6) || (d + 28 <= 0 && d + 28 > -6)) won = 1;
    }
    for (int i = here > 2 ? here - 2 : 1; i <= here; i++) {  // all before these are behind it
        const int d = crate_at(i) - way;
        over += d <= 0, caps += (d <= 0) + (d + 20 <= 0) + (d + 28 <= 0);
    }
    if (here > 3) over += here - 3, caps += 3 * (here - 3);
    bottle(c, ME, FLOOR - jump, jump != 0, n, won);
    number(c, over * 50 + caps * 10, 4, c->w - 3, 2, 2, ARC_WHITE);
}
static int show_scores;
void arcade_show_scores(int on) {
    show_scores = on;
}
void arcade_attract(const arcade_canvas_t* c, int n) {
    enum { ROUND = 204, GAME = 144 };  // 12 s of the game, 5 of the best
    if (show_scores && nbest > 0 && n % ROUND >= GAME) {
        box(c, 0, 0, c->w, c->h, ARC_NAVY);
        table(c, -1, 0);
        return;
    }
    attract_game(c, n);
}

// ---------------------------------------------------------------- the game

#define FX       256  // a game pixel
#define HZ       60
#define FIELD_W  78   // with its edge
#define LIVES    3
#define JUMP_V   546  // FX a step: about 24 game pixels high, 0.76 s in the air
#define GRAVITY  24
#define WALK     (45 * FX / HZ)
#define CRATES   8
enum { OFF, READY, RUN, OVER, NAME, TABLE };
enum { READY_STEPS = 90, OVER_STEPS = 150, HURT_STEPS = 90, NAME_WAIT = 60 * HZ };

typedef struct {
    int x, high;      // where in the world, in game pixels
    int caps;         // bits: the one over it, the two after it
    int passed, broken;  // broken: the step it broke, + 1
} crate_t;
typedef struct {
    int      mode, steps, run;  // steps: in this mode; run: since the start of the run
    int      way, speed;        // FX
    int      x, y, vy, ground;  // the bottle, FX; ground: it stands on something
    int      lives, score, hurt, want_jump;
    int      caught, hit;  // the step of the last cap, the last hit, + 1
    int      next_score;
    int      year;  // the step it made 2027, + 1
    uint32_t rng, games;
    crate_t  crate[CRATES];
    int      ncrate, last_x, last_high, last_pair;
    unsigned held, was;
    char     typed[8];
    int      ntyped;
    char     name[4];
    int      cursor, mark;
    uint32_t us, all_us;  // what is left of a step; since the start
} G_t;
static G_t G;

static uint32_t roll(void) {  // xorshift
    uint32_t x = G.rng;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return G.rng = x;
}
#define TOP_SPEED_RUN (60 * HZ + (7400 - 4800) * HZ / 25)  // the step it gets no faster
static int speed_now(void) {  // FX a step: faster as it goes on, game pixels a second x 100 first
    const int s = G.run < 60 * HZ ? G.run * 80 / HZ : 4800 + (G.run - 60 * HZ) * 25 / HZ;
    const int v = 3600 + (s > 7400 ? 7400 : s);
    return v * FX / (HZ * 100);
}
// The next crate: a jump and a bit after the last one, so that it can land
// and jump again. Faster, now and then two low ones close together: one jump
// over both. At top speed it still gets harder: less room between them (a game
// pixel less each 10 s, from 30 and 40 at random down to 8 and 18), more pairs
// and more crates two high
static void add_crate(void) {
    const int v     = speed_now() * HZ / FX;  // game pixels a second
    const int tight = G.run > TOP_SPEED_RUN ? (G.run - TOP_SPEED_RUN) / (10 * HZ) : 0, more = tight > 22 ? 22 : tight;
    const int pair  = G.ncrate > 0 && v >= 60 && G.last_high == 1 && !G.last_pair && (tight ? (int)(roll() % 100) < 25 + more * 25 / 22 : roll() % 4 == 0);
    int       x     = pair ? G.last_x + 12 + (int)(roll() % 3) : G.last_x + v * 76 / 100 + 30 - more + (int)(roll() % (uint32_t)(40 - more));
    if (G.ncrate == 0) x = G.way / FX + FIELD_W + 12;
    if (pair) G.crate[G.ncrate - 1].caps &= 1;  // no caps between the two
    crate_t* c = &G.crate[G.ncrate++];
    *c = (crate_t){.x = x, .high = pair || (tight ? (int)(roll() % 100) >= 33 + more * 17 / 22 : roll() % 3 != 0) ? 1 : 2, .caps = pair ? 1 : (int)(roll() % 8) | 2};
    G.last_x = x, G.last_high = c->high, G.last_pair = pair;
}
static float pan_of(int x) {
    return (x / (float)FX - FIELD_W / 2) / (FIELD_W / 2);
}
static void new_game(void) {
    const uint32_t games = G.games + 1;
    memset(&G.mode, 0, (size_t)((char*)&G.held - (char*)&G.mode));
    G.games = games, G.rng = dice(games) | 1;
    G.mode = READY, G.x = ME * FX, G.lives = LIVES, G.next_score = 1000;
    G.speed = speed_now();
}
void arcade_start(void) {
    new_game();
    G.was = ~0u;  // what is down now must be let go first
    G.ntyped = 0, G.us = G.all_us = 0;
}
void arcade_stop(void) {
    G.mode = OFF;
}
int arcade_active(void) {
    return G.mode != OFF;
}
int arcade_typing(void) {
    return G.mode == NAME;
}
uint32_t arcade_ms(void) {
    return G.all_us / 1000;
}
void arcade_input(unsigned held, int typed) {
    G.held = held;  // edges are found at the next step: what was down at arcade_start counts once it is let go
    if (typed && G.mode == NAME && G.ntyped < (int)sizeof(G.typed)) G.typed[G.ntyped++] = (char)typed;
}

static void score(int n) {
    if (G.score < 2027 && G.score + n >= 2027) G.year = G.run + 1, sfx_play(SFX_SCORE, 0, 1, 0);  // the year: a banner and the LEDs
    G.score += n;
    if (G.score >= G.next_score) G.next_score += 1000, sfx_play(SFX_SCORE, 0, 0.8f, 0);
}
static void game_over(void) {
    G.mode = OVER, G.steps = 0, G.mark = -1;
}
static void after_over(void) {
    int rank = nbest;
    while (rank > 0 && G.score > best[rank - 1].score) rank--;
    if (G.score > 0 && rank < BEST) {
        G.mode = NAME, G.steps = 0, G.cursor = 0, G.mark = rank;
        if (!G.name[0]) memcpy(G.name, "AAA", 4);
        sfx_play(SFX_SCORE, 0, 1, 0);
    } else G.mode = TABLE, G.steps = 0, G.mark = -1;
}
static void name_done(void) {
    const int rank = G.mark;
    if (nbest < BEST) nbest++;
    for (int i = nbest - 1; i > rank; i--) best[i] = best[i - 1];
    memcpy(best[rank].name, G.name, 4), best[rank].score = G.score;
    save_scores();
    G.mode = TABLE, G.steps = 0;
}
static void name_step(unsigned press) {
    for (int i = 0; i < G.ntyped; i++) {
        const int ch = G.typed[i];
        if (ch == 13) G.cursor = 3;
        else if (ch == 8) G.cursor -= G.cursor > 0;
        else if (G.cursor < 3 && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')))
            G.name[G.cursor++] = (char)(ch >= 'a' ? ch - 32 : ch);
        G.steps = 0;
    }
    G.ntyped = 0;
    if (G.cursor < 3) {  // a gamepad: up and down go through the letters
        char* l = &G.name[G.cursor];
        if (press & ARC_UP) *l = *l == 'Z' ? '0' : *l == '9' ? 'A' : (char)(*l + 1);
        if (press & ARC_DOWN) *l = *l == 'A' ? '9' : *l == '0' ? 'Z' : (char)(*l - 1);
        if (press & (ARC_RIGHT | ARC_JUMP)) G.cursor++;
        if (press & ARC_LEFT && G.cursor > 0) G.cursor--;
        if (press) G.steps = 0;
    }
    if (G.cursor >= 3 || G.steps > NAME_WAIT) name_done();
}

static void run_step(unsigned press) {
    G.run++;
    G.speed = speed_now();
    G.way += G.speed;
    const int go = ((G.held & ARC_RIGHT) != 0) - ((G.held & ARC_LEFT) != 0);
    G.x += go * WALK;
    if (G.x < 4 * FX) G.x = 4 * FX;
    if (G.x > (FIELD_W - 7) * FX) G.x = (FIELD_W - 7) * FX;
    if (press & (ARC_JUMP | ARC_UP)) G.want_jump = 8;  // a press just before it lands counts too
    if (G.want_jump > 0) G.want_jump--;
    if (G.ground && G.want_jump) G.vy = JUMP_V, G.ground = 0, G.want_jump = 0, sfx_play(SFX_JUMP, 0, 0.7f, pan_of(G.x));
    const int was = G.y;
    G.vy -= GRAVITY, G.y += G.vy;
    int floor = 0;  // what it stands on: the road, or a crate it came down on
    for (int i = 0; i < G.ncrate; i++) {
        const crate_t* c = &G.crate[i];
        const int      d = (c->x * FX - G.way) - G.x, top = 7 * c->high * FX;
        if (!c->broken && d > -5 * FX && d < 5 * FX && was >= top - FX && top > floor) floor = top;
    }
    G.ground = G.y <= floor;
    if (G.ground) G.y = floor, G.vy = 0;
    for (int i = 0; i < G.ncrate; i++) {
        crate_t*  c = &G.crate[i];
        const int cx = c->x * FX - G.way, d = cx - G.x, top = 7 * c->high * FX;
        if (!c->broken && d > -5 * FX && d < 5 * FX && G.y < top - 2 * FX) {  // into its side
            c->broken = G.run + 1;
            if (G.hurt == 0) {
                G.hurt = HURT_STEPS, G.hit = G.run + 1, G.lives--;
                sfx_play(SFX_HIT, 0, 1, pan_of(G.x));
                if (G.lives <= 0) {
                    game_over();
                    return;
                }
            }
        }
        if (!c->passed && cx + 4 * FX < G.x - 3 * FX) {
            c->passed = 1;
            if (!c->broken) score(50);
        }
        for (int k = 0; k < 3; k++) {  // the caps: over it, and two on the road after it
            if (!(c->caps >> k & 1)) continue;
            const int x = cx + (k == 0 ? 0 : 12 + 8 * k) * FX, h = (k == 0 ? 7 * c->high + 8 : 5) * FX;
            if (x - G.x < 5 * FX && G.x - x < 5 * FX && G.y < h + 2 * FX && G.y + 11 * FX > h - 2 * FX) {
                c->caps &= ~(1 << k), G.caught = G.run + 1;
                sfx_play(SFX_CATCH, 0, 0.8f, pan_of(x));
                score(10);
            }
        }
    }
    if (G.hurt > 0) G.hurt--;
    int n = 0;  // gone off the left: make room
    for (int i = 0; i < G.ncrate; i++)
        if (G.crate[i].x * FX - G.way > -40 * FX) G.crate[n++] = G.crate[i];
    G.ncrate = n;
    while (G.ncrate < CRATES && (G.ncrate == 0 || G.last_x * FX - G.way < (FIELD_W + 40) * FX)) add_crate();
}

static void step(void) {
    const unsigned press = G.held & ~G.was;
    G.was = G.held;
    G.steps++;
    switch (G.mode) {
        case READY:
            if (G.steps >= READY_STEPS) G.mode = RUN, G.steps = 0;
            break;
        case RUN: run_step(press); break;
        case OVER:
            if (G.steps >= OVER_STEPS) after_over();
            break;
        case NAME: name_step(press); break;
        case TABLE:
            if (G.steps > 20 && press & (ARC_JUMP | ARC_UP)) new_game();
            break;
    }
}
void arcade_step(float dt) {
    if (G.mode == OFF) return;
    uint32_t us = dt > 0.1f ? 100000 : dt > 0 ? (uint32_t)(dt * 1e6f) : 0;
    G.all_us += us, G.us += us;
    while (G.us >= 1000000 / HZ && G.mode != OFF) G.us -= 1000000 / HZ, step();
}

// ---------------------------------------------------------------- full screen

static const uint16_t rgb565[ARC_COLOURS] = {
#define C(r, g, b) (uint16_t)((r) << 11 | (g) << 5 | (b))
    [ARC_SKY] = C(4, 5, 14),     [ARC_HILL] = C(10, 12, 21),   [ARC_STAR] = C(20, 42, 27),       [ARC_GROUND] = C(6, 44, 22),  [ARC_GROUND2] = C(3, 25, 15),
    [ARC_WOOD] = C(28, 40, 10),  [ARC_WOOD_DARK] = C(16, 20, 5), [ARC_YELLOW] = C(31, 60, 8),    [ARC_AMBER] = C(31, 30, 3),   [ARC_WHITE] = C(30, 61, 31),
    [ARC_WHITE_DIM] = C(19, 39, 20), [ARC_NAVY] = C(2, 7, 11), [ARC_RED] = C(31, 17, 9),         [ARC_CYAN] = C(9, 60, 31),    [ARC_PINK] = C(31, 34, 31),
    [ARC_LIME] = C(22, 62, 15),  [ARC_ORANGE] = C(31, 40, 12), [ARC_PURPLE] = C(19, 18, 31),     [ARC_BLACK] = C(1, 6, 3),
#undef C
};
// The cabinet's own colours: as tools/space/scene.py paints it
enum { CABINET = 0x1064, STRIPE_PINK = 0xE92E, STRIPE_ORANGE = 0xFC63, STRIPE_CYAN = 0x2D9D };
static const uint16_t marquee[9] = {0x1FFF, 0x1D9F, 0x1B5F, 0x18FF, 0x60DF, 0xA8DF, 0xF0DF, 0xF8D6, 0xF8CD};

typedef struct {
    uint16_t* fb;
    int       ox, oy, size;  // the pixel of game pixel 0, 0; pixels a game pixel
} screen_t;
typedef struct {
    screen_t        at;
    arcade_canvas_t c;
} surface_t;
static void screen_box(void* to, int x, int y, int w, int h, int colour) {
    const screen_t*        s = &((const surface_t*)to)->at;
    const arcade_canvas_t* c = &((const surface_t*)to)->c;
    int x1 = x + w, y1 = y + h;
    if (x < 1) x = 1;
    if (y < 1) y = 1;
    if (x1 > c->w - 1) x1 = c->w - 1;
    if (y1 > c->h - 1) y1 = c->h - 1;
    if (x >= x1 || y >= y1) return;
    const uint16_t v = rgb565[colour];
    int            px0 = s->ox + x * s->size, px1 = s->ox + x1 * s->size, py0 = s->oy + y * s->size, py1 = s->oy + y1 * s->size;
    if (px0 < 0) px0 = 0;
    if (py0 < 0) py0 = 0;
    if (px1 > DEMO_W) px1 = DEMO_W;
    if (py1 > DEMO_H) py1 = DEMO_H;
    for (int py = py0; py < py1; py++)
        for (int px = px0; px < px1; px++) s->fb[py * DEMO_W + px] = v;
}
static void surface(surface_t* s, uint16_t* fb, int ox, int oy, int size, int w, int h) {
    s->at = (screen_t){fb, ox, oy, size};
    s->c  = (arcade_canvas_t){screen_box, s, w, h};
}
static void fill(uint16_t* fb, int x0, int y0, int x1, int y1, uint16_t v) {
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) fb[y * DEMO_W + x] = v;
}

static void play_field(const arcade_canvas_t* c) {
    const int way = G.way / FX, run = G.run;
    backdrop(c, way, way / 12);
    for (int i = 0; i < G.ncrate; i++) {
        const crate_t* k = &G.crate[i];
        const int      x = k->x - way;
        if (x < -40 || x > c->w + 40) continue;
        if (!k->broken) crate(c, x, k->high);
        else if (run + 1 - k->broken < 24) {  // it flies apart
            const int a = run + 1 - k->broken;
            for (int p = 0; p < 4 * k->high; p++) {
                const int up = (p % 4) * 3 + 4, y = FLOOR - 4 - up * a / 6 + a * a / 12 - p / 4 * 6;
                box(c, x - 6 + (p % 4) * 4 + (p % 2 ? a : -a) / 3, y, 3, 2, p & 1 ? ARC_WOOD : ARC_WOOD_DARK);
            }
        }
        for (int j = 0; j < 3; j++)
            if (k->caps >> j & 1) cap(c, x + (j == 0 ? 0 : 12 + 8 * j), FLOOR - (j == 0 ? 7 * k->high + 8 : 5), (run / 6 + i + j) & 3);
    }
    const int won = G.caught && run + 1 - G.caught < 10;
    if (G.mode == OVER || !(G.hurt > 0 && (G.hurt >> 2 & 1)))
        bottle(c, (G.x + FX / 2) / FX, FLOOR - (G.y + FX / 2) / FX, !G.ground && G.mode == RUN, run / 4, won);
}

void arcade_draw(uint16_t* fb) {
    const int size = (DEMO_W - 8) / (FIELD_W - 2) < (DEMO_H - 32) / 38 ? (DEMO_W - 8) / (FIELD_W - 2) : (DEMO_H - 32) / 38;
    const int fw = (FIELD_W - 2) * size, fh = 38 * size, fx = (DEMO_W - fw) / 2, fy = DEMO_H - fh - 8, n = (int)(G.all_us / (1000000 / HZ));
    fill(fb, 0, 0, DEMO_W, DEMO_H, CABINET);
    for (int y = 0; y < 6; y++)  // the marquee's slanted stripes
        for (int x = 0; x < DEMO_W; x++) fb[y * DEMO_W + x] = marquee[(unsigned)(x + y * 3 + 24) / 48 % 9];
    static const uint16_t stripe[3] = {STRIPE_PINK, STRIPE_ORANGE, STRIPE_CYAN};
    for (int i = 0; i < 3; i++) {
        const int a = fx - 9 + 3 * i, b = fx + fw + 7 - 3 * i, top = fy - 9 + 3 * i;  // three frames, one in the other
        if (a < 0 || b + 2 > DEMO_W || top < 0) continue;
        fill(fb, a, top, a + 2, DEMO_H, stripe[i]), fill(fb, b, top, b + 2, DEMO_H, stripe[i]), fill(fb, a, top, b + 2, top + 2, stripe[i]);
    }
    fill(fb, fx - 1, fy - 1, fx + fw + 1, fy + fh + 1 < DEMO_H ? fy + fh + 1 : DEMO_H, 0x0000);  // the glass' black edge
    {  // the score, the lives, the best
        surface_t s;
        surface(&s, fb, fx - 3, 10 - 3, 3, DEMO_W, 30);
        char      line[16];
        snprintf(line, sizeof(line), "%05d", G.score > 99999 ? 99999 : G.score);
        text(&s.c, "SC", 1, 1, 1, ARC_CYAN);
        text(&s.c, line, 10, 1, 1, ARC_WHITE);
        const int hi = nbest > 0 && best[0].score > G.score ? best[0].score : G.score;
        snprintf(line, sizeof(line), "HI %05d", hi > 99999 ? 99999 : hi);
        text(&s.c, line, fw / 3 + 1 - text_w(line, 1), 1, 1, ARC_YELLOW);
        surface(&s, fb, DEMO_W / 2 - 22, 7, 2, 24, 14);
        for (int i = 0; i < LIVES; i++)
            if (i < G.lives) bottle(&s.c, 4 + 8 * i, 13, 0, 0, 0);
    }
    surface_t f;
    surface(&f, fb, fx - size, fy - size, size, FIELD_W, 40);
    const arcade_canvas_t* c = &f.c;
    switch (G.mode) {
        case READY:
            play_field(c);
            text(c, G.steps < READY_STEPS - 30 ? "READY" : "GO!", -1, 10, 2, G.steps >> 3 & 1 ? ARC_YELLOW : ARC_WHITE);
            break;
        case RUN:
            play_field(c);
            if (G.year && G.run + 1 - G.year < 2 * HZ) text(c, "2027!", -1, 10, 2, n >> 2 & 1 ? ARC_YELLOW : ARC_PINK);
            break;
        case OVER:
            play_field(c);
            box(c, 1, 8, FIELD_W - 2, 14, ARC_NAVY);  // as wide as the words
            text(c, "GAME OVER", -1, 10, 2, G.steps >> 4 & 1 ? ARC_RED : ARC_PINK);
            break;
        case NAME: {
            backdrop(c, 0, n / 16);
            box(c, 0, 0, FIELD_W, FLOOR, ARC_NAVY);
            text(c, G.mark == 0 ? "NEW BEST!" : "TOP FIVE!", -1, 3, 2, n >> 3 & 1 ? ARC_YELLOW : ARC_ORANGE);
            int digits = 1;
            for (int v = G.score; v >= 10; v /= 10) digits++;
            number(c, G.score, 1, (FIELD_W + 4 * digits - 1) / 2 + 1, 15, 1, ARC_WHITE);
            for (int i = 0; i < 3; i++) {  // a place 10 wide for each: M and W fill it
                const int x = FIELD_W / 2 - 17 + 12 * i;
                sign(c, G.name[i], x + 5 - glyph(G.name[i])[0], 22, 2, i == G.cursor ? ARC_CYAN : ARC_WHITE);
                if (i == G.cursor && n >> 4 & 1) box(c, x, 33, 10, 1, ARC_CYAN);
            }
            break;
        }
        case TABLE:
            box(c, 0, 0, FIELD_W, 40, ARC_NAVY);
            table(c, G.mark, n >> 3 & 1);
            break;
    }
}

int arcade_hint(void) {
    return G.mode == READY ? 1 : G.mode == NAME ? 2 : G.mode == TABLE && G.steps % (10 * HZ) < 3 * HZ ? 3 : 0;  // the list's last line is under it
}

// ---------------------------------------------------------------- the LEDs

static void led(uint8_t to[3], int r, int g, int b) {
    to[0] = (uint8_t)(r > 255 ? 255 : r < 0 ? 0 : r), to[1] = (uint8_t)(g > 255 ? 255 : g < 0 ? 0 : g), to[2] = (uint8_t)(b > 255 ? 255 : b < 0 ? 0 : b);
}
void arcade_glow(uint8_t rgb[3], int i, uint32_t ms) {
    static const uint8_t own[3][3] = {{242, 38, 115}, {255, 140, 26}, {38, 179, 242}};  // the cabinet's stripes
    const int            n = (int)(ms / 83 % 10), at = n < 6 ? n : 10 - n, d = at > i ? at - i : i - at;  // 12 steps a second, as the attract mode
    const int            k = d == 0 ? 255 : d == 1 ? 90 : 30;
    const uint8_t*       o = own[(i < 3 ? i : 5 - i)];
    led(rgb, o[0] * k / 255, o[1] * k / 255, o[2] * k / 255);
}
void arcade_leds(uint8_t rgb[6][3]) {
    static const uint8_t own[3][3] = {{242, 38, 115}, {255, 140, 26}, {38, 179, 242}};  // the cabinet's stripes
    const int            n         = (int)(G.all_us / (1000000 / HZ));
    for (int i = 0; i < 6; i++) {
        const uint8_t* o = own[(i < 3 ? i : 5 - i)];
        int            r = o[0] / 10, g = o[1] / 10, b = o[2] / 10;
        if (G.mode == READY) {
            const int k = n / 15 & 1 ? 120 : 10;
            r = 0, g = k, b = k / 4;
        } else if (G.mode == RUN) {
            const int since = G.caught ? G.run + 1 - G.caught - (i < 3 ? 2 - i : i - 3) * 2 : 99;  // from the middle out
            if (since >= 0 && since < 24) {
                const int k = 255 * (24 - since) / 24;
                r += k, g += k * 9 / 10, b += k / 3;
            }
            const int hit = G.hit ? G.run + 1 - G.hit : 99;
            if (hit < 40) {
                const int k = 255 * (40 - hit) / 40;
                r = r * (40 - hit) / 40 + k, g = g * hit / 40, b = b * hit / 40;
            }
            const int year = G.year ? G.run + 1 - G.year : 999;
            if (year < 2 * HZ) {  // 2027: a rocket's colours, crackling
                static const uint8_t fire[6][3] = {{255, 56, 41}, {255, 184, 64}, {77, 255, 89}, {64, 242, 255}, {255, 82, 204}, {255, 245, 224}};
                const int            k = (2 * HZ - year) * ((year / 3 + i) & 1 ? 255 : 120) / (2 * HZ);
                r = fire[i][0] * k / 255, g = fire[i][1] * k / 255, b = fire[i][2] * k / 255;
            }
        } else if (G.mode == OVER) {
            const int k = 30 + (G.steps * 4 % 120 < 60 ? G.steps * 4 % 120 : 120 - G.steps * 4 % 120) * 3;
            r = k, g = 0, b = 0;
        } else {  // the best: round and round
            const int h = (n * 4 + i * 256) % 1536, k = 140;
            const int f = h % 256;
            const int s = h / 256;
            r = s == 0 || s == 5 ? k : s == 1 ? k * (255 - f) / 255 : s == 4 ? k * f / 255 : 0;
            g = s == 1 || s == 2 ? k : s == 0 ? k * f / 255 : s == 3 ? k * (255 - f) / 255 : 0;
            b = s == 3 || s == 4 ? k : s == 2 ? k * f / 255 : s == 5 ? k * (255 - f) / 255 : 0;
        }
        led(rgb[i], r, g, b);
    }
}
