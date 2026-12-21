// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// A check of the arcade machine's game (src/arcade.c): bots play some hundred
// games through arcade_input and arcade_step only, as a player would; they
// see what is on the screen through the game's own state. It says how far
// they got, and fails on a stuck game, a crate that cannot be jumped, or a
// game that is too fast too soon. Also: the pictures, the best five's file.
//
//   cc -std=gnu11 -O1 -g -fsanitize=address,undefined -Isrc desktop/arcade_test.c -o /tmp/arcade_test
//   /tmp/arcade_test [GAMES] [DIR]
//   /tmp/arcade_test --script SECONDS [LETTERS]   a script for desktop/story --arcade
//       that plays well for SECONDS, then lets the crates come, then types LETTERS

#include "../src/arcade.c"

#include <stdlib.h>

static int sounds[SFX_COUNT];
void       sfx_play(int id, uint32_t delay_ms, float gain, float pan) {  // counts them, and checks what it is given
    if (id < 0 || id >= SFX_COUNT || gain < 0 || gain > 1 || pan < -1.01f || pan > 1.01f) fprintf(stderr, "sfx_play(%d, %u, %f, %f): out of range\n", id, delay_ms, gain, pan), exit(1);
    sounds[id]++;
}

static uint16_t fb[DEMO_W * DEMO_H];
static int      fails;
#define CHECK(c, ...) \
    if (!(c)) fprintf(stderr, __VA_ARGS__), fprintf(stderr, "\n"), fails++

// The next crate it has not yet passed: how far, how high
static const crate_t* ahead(void) {
    const crate_t* best_c = NULL;
    for (int i = 0; i < G.ncrate; i++) {
        const crate_t* c = &G.crate[i];
        if (c->broken || c->x * FX - G.way + 5 * FX < G.x) continue;
        if (best_c == NULL || c->x < best_c->x) best_c = c;
    }
    return best_c;
}

// A player: it reacts `late` steps after it could, and misjudges by up to `sloppy` game pixels
typedef struct {
    int      late, sloppy, wander;
    uint32_t seed;
    unsigned seen[64];
} bot_t;
static unsigned bot_buttons(bot_t* b) {
    unsigned       want = 0;
    const crate_t* c    = ahead();
    if (c != NULL) {
        int mid = c->x;  // two close together: the middle of both
        for (int i = 0; i < G.ncrate; i++)
            if (G.crate[i].x > c->x && G.crate[i].x - c->x < 20) mid = (c->x + G.crate[i].x) / 2;
        const int v = G.speed * HZ / FX, d = (mid * FX - G.way - G.x) / FX;  // game pixels a second, game pixels to go
        b->seed     = b->seed * 1664525u + 1013904223u;
        const int miss = b->sloppy ? (int)(b->seed >> 16) % (2 * b->sloppy + 1) - b->sloppy : 0;
        if (d > 0 && d <= v * 30 / 100 + 6 + miss) want |= ARC_JUMP;  // at the top of the jump over its middle
    }
    if (b->wander && (c == NULL || c->x * FX - G.way - G.x > 50 * FX)) {  // goes for the caps on the road now and then, when there is time
        const int x = G.x / FX, to = 14 + (int)((G.run / 120) % 4) * 8;
        if (x < to - 1) want |= ARC_RIGHT;
        if (x > to + 1) want |= ARC_LEFT;
    }
    // what it does now is what it saw `late` steps ago
    const int at = G.run % 64;
    b->seen[at]  = want;
    return b->seen[(at + 64 - b->late) % 64];
}

typedef struct {
    int score, seconds, speed, hits, pairs;
} result_t;

static result_t play_one(bot_t* b, int limit_s, const char* name) {
    result_t r = {0};
    arcade_start();
    memset(b->seen, 0, sizeof(b->seen));
    int steps = 0, mode_was = G.mode, in_mode = 0, lives = G.lives;
    while (G.mode != TABLE) {
        unsigned held = 0;
        if (G.mode == RUN) held = bot_buttons(b);
        if (G.mode == NAME) {  // the gamepad's way: down, right, down, right, right
            static const unsigned pad[6] = {ARC_DOWN, 0, ARC_RIGHT, 0, ARC_UP, 0};
            held = pad[(steps / 3) % 6];
            if (G.steps > 200) held = 0;  // then let it wait: it must finish by itself
        }
        arcade_input(held, 0);
        arcade_step(1.0f / HZ);
        steps++;
        in_mode = G.mode == mode_was ? in_mode + 1 : 0, mode_was = G.mode;
        CHECK(in_mode < (G.mode == RUN ? 1000000 : G.mode == NAME ? NAME_WAIT + 300 : 400), "%s: stuck in mode %d for %d steps", name, G.mode, in_mode);
        if (G.mode != RUN && in_mode > NAME_WAIT + 400) break;
        if (G.mode == RUN) {
            const crate_t* c = ahead();
            if (G.lives < lives) {
                r.hits++;
                if (r.hits == 1 && G.run < limit_s * HZ && b->sloppy == 0 && b->late <= 9)
                    fprintf(stderr, "%s: a careful bot was hit at %.1f s, speed %d, crate %d high\n", name, G.run / (float)HZ, G.speed * HZ / FX, c ? c->high : -1);
            }
            lives = G.lives;
            r.seconds = G.run / HZ, r.speed = G.speed * HZ / FX;
            for (int i = 0; i + 1 < G.ncrate; i++) {  // room to land and jump again: the next crate is a jump and a bit away
                const int gap = G.crate[i + 1].x - G.crate[i].x, pair = gap < 20;
                CHECK(pair ? G.crate[i].high == 1 && G.crate[i + 1].high == 1 && (i + 2 >= G.ncrate || G.crate[i + 2].x - G.crate[i + 1].x >= 40) : gap >= r.speed * 76 / 100 + 8,
                      "%s: crates %d apart at %d a second", name, gap, r.speed);
                r.pairs += pair && G.crate[i].x * FX - G.way > (FIELD_W - 1) * FX && G.crate[i].x * FX - G.way <= (FIELD_W - 1) * FX + G.speed;
            }
            CHECK(G.x >= 4 * FX && G.x <= (FIELD_W - 7) * FX && G.y >= 0 && G.y < 40 * FX, "%s: the bottle is out of the field: %d %d", name, G.x, G.y);
            if (G.run > 10 * 60 * HZ) break;  // ten minutes: enough
        }
        if (fails > 20) exit(1);
    }
    r.score = G.score;
    CHECK(G.score < 2027 || G.year, "%s: %d points without the 2027 banner", name, G.score);
    return r;
}

static int save_ppm(const char* path) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) return 1;
    fprintf(f, "P6\n%d %d\n255\n", DEMO_W, DEMO_H);
    for (int i = 0; i < DEMO_W * DEMO_H; i++) {
        const uint16_t c = fb[i];
        fputc((c >> 11) * 255 / 31, f), fputc((c >> 5 & 63) * 255 / 63, f), fputc((c & 31) * 255 / 31, f);
    }
    return fclose(f);
}

static uint8_t little[40][64];
static void    little_box(void* to, int x, int y, int w, int h, int colour) {
    (void)to;
    for (int j = y < 1 ? 1 : y; j < y + h && j < 39; j++)
        for (int i = x < 1 ? 1 : x; i < x + w && i < 63; i++) little[j][i] = (uint8_t)colour;
}

// One letter of desktop/story's --arcade: the same calls
static void slot(int c) {
    for (int i = 0; i < 4; i++) {
        const unsigned held = (c == 'j' || c == 'h' || c == 'k' ? ARC_JUMP : 0) | (c == 'r' || c == 'k' ? ARC_RIGHT : 0) | (c == 'l' || c == 'h' ? ARC_LEFT : 0);
        const int      typed = i ? 0 : (c >= 'A' && c <= 'Z') ? c : c == '>' ? 13 : 0;
        arcade_input(held, typed);
        arcade_step(0.025f);
    }
}
static int hit_within(int letters, int first) {  // would it be hit in so many letters, after `first`
    const int lives = G.lives;
    slot(first);
    for (int i = 0; i < letters && G.mode == RUN; i++) slot('.');
    return G.lives < lives || G.mode != RUN;
}
static int script(int seconds, const char* name) {
    static char out[20000];
    int         n = 0, named = 0, wait = 0;
    arcade_start();
    while (G.mode != TABLE && n < (int)sizeof(out) - 2) {
        int c = '.';
        if (G.mode == RUN && G.run < seconds * HZ) {
            G_t keep = G;
            const int calm = !hit_within(6, '.');
            G = keep;
            if (!calm) {  // jump now if that clears it, else wait for a better moment
                static const char tries[3] = {'j', 'k', 'h'};
                for (int i = 0; i < 3 && c == '.'; i++) {
                    if (n > 0 && strchr("jkh", out[n - 1]) != NULL) break;  // let go first
                    if (!hit_within(9, tries[i])) c = tries[i];
                    G = keep;
                }
            } else if (ahead() != NULL && ahead()->x * FX - G.way - G.x < 60 * FX) c = '.';
            else c = G.x < 24 * FX && G.run % 200 < 100 ? 'r' : G.x > 12 * FX && G.run % 200 >= 100 ? 'l' : '.';
        }
        if (G.mode == NAME && ++wait > 8) c = name[named] ? name[named++] : '>';
        const int lives = G.lives;
        slot(c), out[n++] = (char)c;
        if (G.lives < lives && G.run < seconds * HZ) fprintf(stderr, "the script is hit at %.1f s\n", G.run / (float)HZ);
    }
    out[n] = 0;
    printf("%s\n", out);
    fprintf(stderr, "score %d after %d letters\n", G.score, n);
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 2 && strcmp(argv[1], "--script") == 0) return script(atoi(argv[2]), argc > 3 ? argv[3] : "NRD");
    const int   games = argc > 1 ? atoi(argv[1]) : 300;
    const char* dir   = argc > 2 ? argv[2] : "/tmp";
    char        path[512], tmp[600];

    // the file: missing, bad, good, written and read again
    snprintf(path, sizeof(path), "%s/arcade-test.txt", dir);
    remove(path);
    arcade_scores_file(path);
    CHECK(nbest == 0, "a missing file gives %d", nbest);
    static const char* const bad[] = {"ABC 12\nDEF x\n", "AB 12\n", "abc 12\n", "ABC 12\nABC 12\nABC 12\nABC 12\nABC 12\nABC 12\n", "ABC 99999999999\n", "ABC12\n", "\xff\xfe\n"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        FILE* f = fopen(path, "w");
        fputs(bad[i], f), fclose(f);
        arcade_scores_file(path);
        CHECK(nbest == 0, "bad file %zu gives %d", i, nbest);
    }
    FILE* f = fopen(path, "w");
    fputs("AAA 100\r\nZZZ 900\n\nM0M 500\n", f), fclose(f);
    arcade_scores_file(path);
    CHECK(nbest == 3 && best[0].score == 900 && best[1].score == 500 && strcmp(best[2].name, "AAA") == 0, "a good file: %d", nbest);
    save_scores();
    arcade_scores_file(path);
    CHECK(nbest == 3 && best[0].score == 900, "written and read again: %d", nbest);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    rename(path, tmp);  // a save that stopped between the two names
    arcade_scores_file(path);
    CHECK(nbest == 3, "from the .tmp: %d", nbest);
    remove(tmp), remove(path);
    arcade_scores_file(path);

    // the attract mode: every step of a while, with and without the best five
    for (int show = 0; show < 2; show++) {
        arcade_show_scores(show);
        const arcade_canvas_t c = {little_box, NULL, 64, 40};
        for (int n = 0; n < 5000; n += 7) arcade_attract(&c, n);
    }

    // the bots
    static const struct {
        const char* name;
        int         late, sloppy, wander, n;
    } kinds[] = {{"careful", 6, 0, 0, 1}, {"wanders", 9, 0, 1, 1}, {"slow", 15, 2, 1, 2}, {"sloppy", 8, 7, 1, 3}, {"bad", 14, 12, 0, 3}};
    for (size_t k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++) {
        const int n = games * kinds[k].n / 10 > 0 ? games * kinds[k].n / 10 : 1;
        long      score = 0, secs = 0, crates_hit = 0, pairs = 0;
        int       best_s = 0, worst_s = 1 << 30, under60 = 0, top_speed = 0;
        for (int g = 0; g < n; g++) {
            bot_t b = {.late = kinds[k].late, .sloppy = kinds[k].sloppy, .wander = kinds[k].wander, .seed = (uint32_t)(g * 7919 + k)};
            const result_t r = play_one(&b, 60, kinds[k].name);
            score += r.score, secs += r.seconds, crates_hit += r.hits, pairs += r.pairs;
            if (r.seconds > best_s) best_s = r.seconds;
            if (r.seconds < worst_s) worst_s = r.seconds;
            if (r.speed > top_speed) top_speed = r.speed;
            under60 += r.seconds < 60;
            if (g % 10 == 0) {  // the pictures of the end of it, now and then
                arcade_draw(fb);
            }
        }
        printf("%-8s %3d games: score %6ld on average, %3ld s (%d to %d), %2d%% over before 60 s, %ld hits, %ld pairs, top speed %d game pixels a second\n", kinds[k].name, n, score / n, secs / n, worst_s, best_s,
               100 * under60 / n, crates_hit, pairs, top_speed);
        if (k == 0) CHECK(under60 == 0, "the careful bot did not reach 60 s in %d games", under60);
    }

    // the same inputs, the same game
    G.games = 0;
    bot_t c1 = {.late = 8, .sloppy = 5, .wander = 1, .seed = 42}, c2 = c1;
    const result_t s1 = play_one(&c1, 60, "same");
    G.games = 0;
    const result_t s2 = play_one(&c2, 60, "same");
    CHECK(s1.score == s2.score && s1.seconds == s2.seconds, "the same inputs gave %d and %d", s1.score, s2.score);

    // a picture of each mode, and the list after the games
    printf("best five:");
    for (int i = 0; i < nbest; i++) printf(" %s %d", best[i].name, best[i].score);
    printf("\nsounds: jump %d, catch %d, hit %d, score %d\n", sounds[SFX_JUMP], sounds[SFX_CATCH], sounds[SFX_HIT], sounds[SFX_SCORE]);
    arcade_draw(fb);
    snprintf(path, sizeof(path), "%s/arcade-test.ppm", dir);
    save_ppm(path);
    uint8_t leds[6][3];
    for (int m = READY; m <= TABLE; m++) G.mode = m, arcade_draw(fb), arcade_leds(leds);
    snprintf(path, sizeof(path), "%s/arcade-test.txt", dir);
    remove(path);
    printf("%s\n", fails ? "FAILED" : "all good");
    return fails != 0;
}
