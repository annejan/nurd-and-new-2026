// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// A look at the set alone (src/set.c, data/story/set.bin), with the same
// stage_draw as the story and nobody in it.
//
//   setview --cam x,y,z,ax,ay,az [--focal 1.1] [--ka 1.0] [--kb 0.0] [--hue 0] [--small] --shot out.ppm
//   setview --view NAME --shot out.ppm
//   setview --sheet DIR
//   setview --bench
//   setview --screens DIR [--time T]
//
// --cam: from where, and at what it looks, in the demo's axes (y up, z to
// the north). --ka, --kb: the two groups of light (src/set.h). --hue: the
// bar's LEDs, 0 to 2. --small: 320 x 192. --view: one of the views of
// --list. --sheet: all of them as set-NAME.ppm. --bench: times them, and
// set_screens. --time T: the screens as they are at T seconds of the film.
// --screens: the screens' texture itself at T, its light as it is, into
// DIR/screens.ppm.
// More: --shut (the door is shut: the other side is not drawn), --all
// (every chunk), --noroof, --set FILE. Without --shot: a window; the arrows
// turn, W A S D walk, R F rise and sink, H the hue, B the party's light,
// O the door, P prints the camera.

#include <SDL2/SDL.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "demo.h"
#include "meter.h"
#include "places.h"
#include "set.h"
#include "stage.h"

typedef struct {
    const char* name;
    float       eye[3], at[3];
    float       focal, ka, kb;
    int         hue, what;
} view_t;

// The views of --sheet and --bench, each from where src/places.h has the
// thing. The board is looked at from 3 m: its words must be read there.
#define VIEWS 22
static view_t views[VIEWS];
static int    nviews;
static void   view(const char* name, float ex, float ey, float ez, float ax, float ay, float az, float kb, int hue, int what) {
    views[nviews++] = (view_t){name, {ex, ey, ez}, {ax, ay, az}, 1.0f, kb > 0 ? 0.75f : 1.0f, kb, hue, what};
}
static void place_views(void) {
    static const float board[3] = {P_BOARD}, pac[3] = {P_PACMAN}, ghost[3] = {P_GHOST}, number[3] = {P_NUMBER}, crowd[2] = {P_STREET_PARTY}, fl[2] = {P_FLOOR};
    static const float arcade[2] = {P_ARCADE}, plant[2] = {P_PLANT};
    const float        door = (P_DOOR_X0 + P_DOOR_X1) * 0.5f, eye = 1.6f;
    const float        bar_x = (p_stools[0][0] + p_stools[3][0]) * 0.5f, bar_z = p_led_strip[0][2];
    const float        desk_x = (P_DESK_X0 + P_DESK_X1) * 0.5f, desk_z = (P_DESK_Z0 + P_DESK_Z1) * 0.5f, desk_door = (P_DESK_DOOR_Z0 + P_DESK_DOOR_Z1) * 0.5f;
    const float        mid_x = (P_BUILDING_X0 + P_BUILDING_X1) * 0.5f, mid_z = (P_BUILDING_Z0 + P_BUILDING_Z1) * 0.5f;
    view("street-wide", door, eye, -9.5f, door, 1.7f, 0, 0, 0, SET_DOOR_OPEN);
    view("street-photo", P_BUILDING_X1 + 1.2f, 1.9f, -5.6f, P_BUILDING_X1 - 6.0f, 1.45f, 0, 0, 0, SET_DOOR_OPEN);
    view("door", door - 0.4f, eye, -3.0f, door, 1.35f, 0, 0, 0, SET_DOOR_OPEN);
    view("board", board[0], 1.2f, board[2] - 3.0f, board[0], 0.9f, board[2], 0, 0, SET_DOOR_OPEN);
    view("window-ghost", ghost[0] + 1.3f, 1.5f, -2.6f, ghost[0] + 0.5f, 1.45f, 0, 0, 0, SET_DOOR_OPEN);
    view("window-pacman", pac[0] - 0.9f, 1.5f, -2.6f, pac[0] - 0.5f, 1.5f, 0, 0, 0, SET_DOOR_OPEN);
    view("door22", number[0] - 1.4f, eye, -3.2f, number[0] - 0.7f, 1.55f, 0, 0, 0, SET_DOOR_OPEN);
    view("through-door", door + 0.15f, 1.55f, -1.2f, door - 0.1f, 1.2f, P_HALL_Z1, 0, 0, SET_DOOR_OPEN);
    view("hall", door, eye, P_HALL_Z0 + 0.1f, door - 0.1f, 1.25f, bar_z, 0, 0, 0);
    view("bar-from-opening", door - 0.05f, eye, P_ROOM_Z0 + 0.1f, bar_x - 0.5f, 0.95f, bar_z, 1, 0, 0);
    view("bar-stools", p_stools[0][0] - 0.2f, 2.0f, bar_z - 2.3f, bar_x + 0.3f, 0.6f, bar_z, 1, 0, 0);
    view("bar-hue1", bar_x - 0.1f, 1.35f, bar_z - 2.9f, bar_x, 0.75f, bar_z, 1, 1, 0);
    view("bar-hue2", bar_x - 0.1f, 1.35f, bar_z - 2.9f, bar_x, 0.75f, bar_z, 1, 2, 0);
    view("floor", P_ROOM_X1 - 0.35f, 2.1f, P_ROOM_Z0 + 0.35f, arcade[0] + 1.2f, 0.5f, fl[1] + 0.9f, 1, 0, 0);
    view("room-west", P_ROOM_X0 + 0.6f, eye, fl[1] + 0.6f, P_ROOM_WEST_X1 - 0.9f, 0.9f, P_ROOM_WEST_Z0, 0, 0, 0);
    view("desk-room-from-door", P_DESK_ROOM_X1 - 0.05f, eye, desk_door, desk_x, 1.0f, desk_z - 0.9f, 0, 0, 0);
    view("desks", P_DESK_X1 + 1.55f, 1.65f, P_DESK_Z0 + 0.1f, desk_x + 0.15f, 0.75f, desk_z + 0.2f, 0, 0, 0);
    view("desks-party", P_DESK_X1 + 0.9f, 1.75f, P_DESK_Z1 + 0.9f, desk_x - 0.2f, 0.8f, desk_z - 0.3f, 1, 0, 0);
    view("sofa", p_sofa[0] - 1.25f, 1.5f, p_sofa[2] + 2.0f, p_sofa[0] + 1.05f, 0.85f, p_sofa[2] + 0.15f, 0, 0, 0);
    view("blob-wall", P_DESK_X1 + 1.0f, 1.85f, plant[1] + 1.2f, P_DESK_ROOM_X0, 1.35f, desk_z - 1.3f, 0, 0, 0);
    view("midnight", crowd[0] + 0.5f, eye, -8.6f, crowd[0] + 0.5f, 2.6f, 0, 1, 0, SET_DOOR_OPEN);
    view("plan", mid_x, 23.0f, mid_z - 1.4f, mid_x, 0, mid_z - 1.2f, 0, 0, SET_ALL | SET_NO_ROOF);
}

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

static pthread_t worker;
static void*     worker_run(void* fn) {
    ((void (*)(void))fn)();
    return NULL;
}
static void worker_start(void (*fn)(void)) {
    pthread_create(&worker, NULL, worker_run, (void*)fn);
}
static void worker_join(void) {
    pthread_join(worker, NULL);
}
static uint64_t clock_us(void) {
    return SDL_GetPerformanceCounter() * 1000000 / SDL_GetPerformanceFrequency();
}

static uint16_t fb[DEMO_W * DEMO_H];
static int      small;
static float    now;  // seconds of the film, for the screens

// `turn`: radians more to the right, for the bench
static void picture(const view_t* v, float turn) {
    const float dx = v->at[0] - v->eye[0], dy = v->at[1] - v->eye[1], dz = v->at[2] - v->eye[2];
    stage_set_t set = {.ka = {v->ka, v->ka, v->ka}, .kb = {v->kb, v->kb, v->kb}, .sky = {1, 1, 1}};
    set_bar_hue(v->hue);
    set_show(&set, v->eye, v->what);
    set_screens(now, v->eye, v->what);
    const stage_frame_t f = {
        .cam = {.pos = {v->eye[0], v->eye[1], v->eye[2]}, .yaw = atan2f(dx, dz) + turn, .pitch = atan2f(dy, sqrtf(dx * dx + dz * dz)), .focal = v->focal},
        .set = &set,
        .w = small ? 320 : 0,
        .h = small ? 192 : 0,
    };
    stage_draw(fb, &f);
}

static int write_screens(const char* dir) {
    static const float at[3] = {0, 0, 0};
    stage_set_t        set = {0};
    char               path[512];
    set_show(&set, at, SET_ALL);
    set_screens(now, NULL, SET_ALL);
    const stage_tex_t* t = &set.tex[SET_TEX_SCREENS];
    snprintf(path, sizeof(path), "%s/screens.ppm", dir);
    FILE* f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "%s: cannot write it\n", path);
        return 1;
    }
    fprintf(f, "P6\n%d %d\n255\n", t->w, t->h);
    for (int i = 0; i < t->w * t->h; i++) {
        const uint32_t c = ((const uint32_t*)t->level[0])[i];
        const uint8_t  o[3] = {(uint8_t)((c >> 11 & 31) * 255 / 31), (uint8_t)((c >> 21 & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
        fwrite(o, 1, 3, f);
    }
    fclose(f);
    return 0;
}

static int write_ppm(const char* path) {
    const int w = small ? 320 : DEMO_W, h = small ? 192 : DEMO_H;
    FILE*     f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "%s: cannot write it\n", path);
        return 1;
    }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++) {
        const uint16_t c = fb[i];
        const uint8_t  o[3] = {(uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
        fwrite(o, 1, 3, f);
    }
    fclose(f);
    return 0;
}

static unsigned set_up(void) {
    return stage_stats(0).tris + stage_stats(1).tris;
}

static int by_size(const void* a, const void* b) {
    const double d = *(const double*)a - *(const double*)b;
    return d < 0 ? -1 : d > 0;
}

// What the moving screens cost: 60 s of film at 30 pictures a second, from
// where the desks' three and the arcade machine are seen, and all seven at once
static void bench_screens(void) {
    static const struct {
        const char* name;
        float       eye[3];
        int         all;
    } from[4] = {{"the desks from the east", {-1.55f, 1.6f, 3.7f}, 0}, {"the desks from the west", {-5.6f, 1.35f, 3.3f}, 0}, {"the dance floor", {2.35f, 1.9f, 4.75f}, 0}, {"all seven", {0, 0, 0}, 1}};
    for (int i = 0; i < 4; i++) {
        enum { PICTURES = 1800, AGAIN = 50 };
        int            drawn = 0, most = 0;
        const uint64_t t0 = clock_us();
        for (int again = 0; again < AGAIN; again++)
            for (int n = 0; n < PICTURES; n++) {
                const int k = set_screens(46 + n / 30.0f, from[i].all ? NULL : from[i].eye, 0);
                drawn += k;
                if (n > 0 && k > most) most = k;
            }
        const double us = (double)(clock_us() - t0);
        printf("BENCH set_screens, %-24s %.2f us a picture, %.2f us a screen, %.2f screens a picture, at most %d\n", from[i].name, us / PICTURES / AGAIN, us / drawn, (double)drawn / PICTURES / AGAIN, most);
    }
}

// Each view for a while, with the camera a little to and fro. The mean is
// what the task asks for; the median says the same when others use the
// machine too. SET_METER=1: where the time goes, for each core.
static void bench(void) {
    enum { FRAMES = 600 };
    static double ms[FRAMES];
    double        sum = 0, sum_mid = 0, worst = 0;
    unsigned      most = 0;
    const int     deep = getenv("SET_METER") != NULL;
    meter_deep = deep;
    for (int i = 0; i < VIEWS; i++) {
        double   all = 0;
        uint64_t tris = 0, pix = 0;
        unsigned up = 0;
        meter_reset();
        for (int n = -40; n < FRAMES; n++) {
            const float    turn = 0.06f * sinf(n * 0.05f);
            now = 60 + n / 30.0f;
            const uint64_t t0 = clock_us();
            picture(&views[i], turn);
            const uint64_t t1 = clock_us();
            if (n < 0) continue;  // warm
            ms[n] = (t1 - t0) / 1000.0;
            all += ms[n], tris += stage_triangles(), pix += stage_pixels();
            if (set_up() > up) up = set_up();
        }
        qsort(ms, FRAMES, sizeof(ms[0]), by_size);
        printf("BENCH %-15s %.3f ms a frame (median %.3f), %4u triangles set up at most, %4llu drawn, %6llu pixels\n", views[i].name, all / FRAMES, ms[FRAMES / 2], up,
               (unsigned long long)(tris / FRAMES), (unsigned long long)(pix / FRAMES));
        if (deep)
            for (int k = 1; k < M_COUNT; k++)
                if (meter_of(0, k)->cycles + meter_of(1, k)->cycles > 0)
                    printf("  %-16s %7.3f %7.3f ms\n", meter_name[k], meter_us(meter_of(0, k)->cycles) / 1000.0 / (FRAMES + 40), meter_us(meter_of(1, k)->cycles) / 1000.0 / (FRAMES + 40));
        sum += all / FRAMES, sum_mid += ms[FRAMES / 2];
        if (ms[FRAMES / 2] > worst) worst = ms[FRAMES / 2];
        if (up > most) most = up;
    }
    printf("BENCH the set alone, %d views at %d x %d: %.3f ms a frame on average (of the medians %.3f, the worst %.3f), at most %u triangles set up\n", VIEWS,
           small ? 320 : DEMO_W, small ? 192 : DEMO_H, sum / VIEWS, sum_mid / VIEWS, worst, most);
}

int main(int argc, char** argv) {
    view_t      v = {"cam", {P_DOOR_X0, 1.6f, -6.0f}, {P_DOOR_X0 - 2.0f, 1.4f, 0}, 1.0f, 1, 0, 0, SET_DOOR_OPEN};
    const char *shot = NULL, *dir = NULL, *screens = NULL, *file = "data/story/set.bin";
    int         do_bench = 0, shut = 0, more = 0;
    place_views();
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        const char* b = i + 1 < argc ? argv[i + 1] : "";
        if (strcmp(a, "--cam") == 0) {
            if (sscanf(b, "%f,%f,%f,%f,%f,%f", &v.eye[0], &v.eye[1], &v.eye[2], &v.at[0], &v.at[1], &v.at[2]) != 6) {
                fprintf(stderr, "--cam x,y,z,ax,ay,az\n");
                return 1;
            }
            i++;
        } else if (strcmp(a, "--view") == 0) {
            int k = 0;
            while (k < VIEWS && strcmp(views[k].name, b) != 0) k++;
            if (k == VIEWS) {
                fprintf(stderr, "no view %s; see --list\n", b);
                return 1;
            }
            v = views[k], i++;
        } else if (strcmp(a, "--focal") == 0) v.focal = (float)atof(b), i++;
        else if (strcmp(a, "--ka") == 0) v.ka = (float)atof(b), i++;
        else if (strcmp(a, "--kb") == 0) v.kb = (float)atof(b), i++;
        else if (strcmp(a, "--hue") == 0) v.hue = atoi(b), i++;
        else if (strcmp(a, "--shot") == 0) shot = b, i++;
        else if (strcmp(a, "--time") == 0) now = (float)atof(b), i++;
        else if (strcmp(a, "--screens") == 0) screens = b, i++;
        else if (strcmp(a, "--sheet") == 0) dir = b, i++;
        else if (strcmp(a, "--set") == 0) file = b, i++;
        else if (strcmp(a, "--small") == 0) small = 1;
        else if (strcmp(a, "--shut") == 0) shut = 1;
        else if (strcmp(a, "--all") == 0) more |= SET_ALL;
        else if (strcmp(a, "--noroof") == 0) more |= SET_ALL | SET_NO_ROOF;
        else if (strcmp(a, "--bench") == 0) do_bench = 1;
        else if (strcmp(a, "--list") == 0) {
            for (int k = 0; k < VIEWS; k++)
                printf("%-15s --cam %.2f,%.2f,%.2f,%.2f,%.2f,%.2f --ka %.2f --kb %.2f --hue %d\n", views[k].name, views[k].eye[0], views[k].eye[1], views[k].eye[2],
                       views[k].at[0], views[k].at[1], views[k].at[2], views[k].ka, views[k].kb, views[k].hue);
            return 0;
        } else {
            fprintf(stderr, "setview --cam x,y,z,ax,ay,az [--focal F] [--ka A] [--kb B] [--hue N] [--small] --shot out.ppm | --view NAME | --sheet DIR | --screens DIR | --bench | --list; with each --time T\n");
            return 1;
        }
    }
    v.what = (shut ? v.what & ~SET_DOOR_OPEN : v.what) | more;

    size_t   size = 0;
    uint8_t* data = read_file(file, &size);
    if (data == NULL || set_load(data, size) != 0) {
        fprintf(stderr, "%s: %s\n", file, data ? set_error() : "cannot read it");
        return 1;
    }
    // stage_draw wants the actors' texture, though nobody is here
    static uint16_t   plain[512 * 256];
    static const float one[3] = {1, 1, 1};
    for (int i = 0; i < 512 * 256; i++) plain[i] = 0x8410;
    if (stage_init() != 0 || stage_actor_texture(0, plain, one, one) != 0) return 1;
    stage_set_clock(clock_us);
    stage_set_worker(worker_start, worker_join);
    meter_start();

    if (do_bench) {
        bench_screens();
        bench();
        return 0;
    }
    if (screens != NULL) return write_screens(screens);
    if (dir != NULL) {
        for (int i = 0; i < VIEWS; i++) {
            char path[512];
            snprintf(path, sizeof(path), "%s/set-%s.ppm", dir, views[i].name);
            picture(&views[i], 0);
            printf("%-15s %4u triangles set up, %4u drawn, %6u pixels\n", views[i].name, set_up(), (unsigned)stage_triangles(), (unsigned)stage_pixels());
            if (write_ppm(path) != 0) return 1;
        }
        return 0;
    }
    if (shot != NULL) {
        picture(&v, 0);
        printf("%u triangles set up, %u drawn, %u pixels\n", set_up(), (unsigned)stage_triangles(), (unsigned)stage_pixels());
        return write_ppm(shot);
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
    const int     w = small ? 320 : DEMO_W, h = small ? 192 : DEMO_H;
    SDL_Window*   win = SDL_CreateWindow("the set", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w * 2, h * 2, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    SDL_Texture*  txt = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, w, h);
    float         yaw = atan2f(v.at[0] - v.eye[0], v.at[2] - v.eye[2]);
    float         pitch = atan2f(v.at[1] - v.eye[1], hypotf(v.at[0] - v.eye[0], v.at[2] - v.eye[2]));
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) {
                SDL_Quit();
                return 0;
            }
            if (e.type != SDL_KEYDOWN) continue;
            switch (e.key.keysym.sym) {
                case SDLK_h: v.hue = (v.hue + 1) % SET_HUES; break;
                case SDLK_b: v.kb = v.kb > 0 ? 0 : 1, v.ka = v.kb > 0 ? 0.75f : 1; break;
                case SDLK_o: v.what ^= SET_DOOR_OPEN; break;
                case SDLK_p: printf("--cam %.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n", v.eye[0], v.eye[1], v.eye[2], v.at[0], v.at[1], v.at[2]); break;
                default: break;
            }
        }
        const uint8_t* key = SDL_GetKeyboardState(NULL);
        const float    step = 0.05f, go = (float)(key[SDL_SCANCODE_W] - key[SDL_SCANCODE_S]), side = (float)(key[SDL_SCANCODE_D] - key[SDL_SCANCODE_A]);
        yaw += 0.03f * (float)(key[SDL_SCANCODE_RIGHT] - key[SDL_SCANCODE_LEFT]);
        pitch += 0.02f * (float)(key[SDL_SCANCODE_UP] - key[SDL_SCANCODE_DOWN]);
        v.eye[0] += step * (go * sinf(yaw) + side * cosf(yaw)), v.eye[2] += step * (go * cosf(yaw) - side * sinf(yaw));
        v.eye[1] += step * (float)(key[SDL_SCANCODE_R] - key[SDL_SCANCODE_F]);
        v.at[0] = v.eye[0] + sinf(yaw) * cosf(pitch), v.at[1] = v.eye[1] + sinf(pitch), v.at[2] = v.eye[2] + cosf(yaw) * cosf(pitch);
        now = SDL_GetTicks() / 1000.0f;
        picture(&v, 0);
        SDL_UpdateTexture(txt, NULL, fb, w * 2);
        SDL_RenderCopy(ren, txt, NULL, NULL);
        SDL_RenderPresent(ren);
    }
}
