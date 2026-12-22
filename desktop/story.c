// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Desktop build of the story (src/story.c): the same C code as on the badge.
//
//   story [--from T] [--mute]          a window with the music
//   story --party                      full screen, the film and the party, again and again
//   story --nye SECONDS                the same, as if midnight is that far away
//   story --shot T out.ppm             the whole panel, 800x480, words and all
//   story --sheet FROM TO STEP DIR     a picture every STEP seconds: DIR/t0012.50.ppm
//   story --video FPS [--from T] [--to T]   raw RGB 800x480 to stdout, for ffmpeg
//   story --bench [--fps F] [--from T] [--to T]   times it, every 200 ms or F a second
//   story --size                       where the picture is drawn smaller
//   story --sfx-wav out.wav [--from T] [--to T]   the effects alone, 44100 Hz stereo, as the film steps at 50 a second
//   story --mix-wav out.wav [--from T] [--to T]   music and effects, mixed as the badge does
//         (both: --keys and --fly as for --shot, --party: its rockets after the film)
//   story --fly LETTERS --arcade LETTERS --shot 1 out.ppm   the arcade machine's
//       game, played by a script: a letter each 0.1 s (see play_script)
//   story --scores PATH                the arcade's best five (data/arcade.txt)
//
// T, FROM, TO, STEP: seconds. --large, --small: all at one size. --bare: without
// the words. STORY_LOOK=x,y,z,ax,ay,az[,focal]: a camera by hand.

#include <SDL2/SDL.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "arcade.h"
#include "demo.h"
#include "meter.h"
#include "music.h"
#include "overlay.h"
#include "sfx_mix.h"
#include "stage.h"
#include "story.h"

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

static void audio_cb(void* ud, Uint8* stream, int len) {
    (void)ud;
    music_fill((int16_t*)stream, len / 4);
    sfx_mix((int16_t*)stream, len / 4);
}
static void* music_reader(void* arg) {
    (void)arg;
    for (;;) {
        if (!music_pump()) SDL_Delay(10);
    }
    return NULL;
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

static uint16_t   fb[DEMO_W * DEMO_H];
static uint16_t   panel[OV_W * OV_H];
static ov_frame_t ov;
static int        bare;

// To the panel, smoothed, as the badge's PPA does it
static void enlarge(void) {
    int w, h;
    story_size(fb, &w, &h);
    for (int y = 0; y < OV_H; y++)
        for (int x = 0; x < OV_W; x++) {
            const int sx = (2 * x + 1) * w * 128 / OV_W - 128, sy = (2 * y + 1) * h * 128 / OV_H - 128;  // 24.8
            const int x0 = sx < 0 ? 0 : sx >> 8, y0 = sy < 0 ? 0 : sy >> 8, x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
            const int fx = sx < 0 ? 0 : sx & 255, fy = sy < 0 ? 0 : sy & 255;
            const int a = fb[y0 * w + x0], b = fb[y0 * w + x1], c = fb[y1 * w + x0], d = fb[y1 * w + x1];
#define MIX(at, n) ((((a >> at & n) * (256 - fx) + (b >> at & n) * fx) * (256 - fy) + ((c >> at & n) * (256 - fx) + (d >> at & n) * fx) * fy + 32768) >> 16)
            panel[y * OV_W + x] = (uint16_t)(MIX(11, 31) << 11 | MIX(5, 63) << 5 | MIX(0, 31));
        }
}

static int  badge;  // as on the badge: the days to go, the hints, the LEDs, the keyboard's light
static void picture(float t) {
    const uint32_t ms = (uint32_t)(t * 1000 + 0.5f);
    ov.count = 0;
    story_render(fb, ms);
    if (!bare) story_overlay(&ov, ms);
    static int told;
    for (int i = 0; i < ov.count; i++) {  // the PPA leaves it out, here it would only be cut
        const ov_item_t* it = &ov.items[i];
        if ((it->x < 0 || it->y < 0 || it->x + it->w > OV_W || it->y + it->h > OV_H) && told++ < 5)
            fprintf(stderr, "%.2f s: a picture over the edge is not shown on the badge: %d %d, %d x %d\n", ms / 1000.0, it->x, it->y, it->w, it->h);
    }
    enlarge();
    overlay_composite(NULL, &ov, panel);
    if (badge) {  // its six LEDs, along the top, and under them the light behind the keyboard
        uint8_t rgb[6][3];
        story_leds(ms, rgb);
        for (int i = 0; i < 6; i++)
            for (int y = 0; y < 14; y++)
                for (int x = 0; x < 40; x++) panel[y * OV_W + 250 + i * 50 + x] = (uint16_t)(rgb[i][0] >> 3 << 11 | rgb[i][1] >> 2 << 5 | rgb[i][2] >> 3);
        const int k = story_keylight(rgb) * 31 / 100;
        for (int y = 18; y < 24; y++)
            for (int x = 250; x < 540; x++) panel[y * OV_W + x] = (uint16_t)(k << 11 | k << 6 | k);
    }
}
// --keys: pressed one after the other from 155 s on, every 0.3 s
static void press(const char* keys, float t) {
    static int done;
    for (; keys != NULL && keys[done] && 155 + done * 0.3f <= t; done++) story_key((uint32_t)((155 + done * 0.3f) * 1000), keys[done]);
}

// --arcade: the game from where the flight stopped (or at once), a letter each
// 0.1 s: l, r left and right, j jump, h and k jump to the left and the right,
// u, d up and down, A to Z and 0 to 9 typed, > enter, < back, x out; anything
// else: nothing. Returns the time it ends at
static uint32_t play_script(const char* keys, uint32_t ms) {
    arcade_start();
    for (const char* k = keys; *k; k++)
        for (int i = 0; i < 4; i++) {
            const int      c    = *k;
            const unsigned held = (c == 'l' || c == 'h' ? ARC_LEFT : 0) | (c == 'r' || c == 'k' ? ARC_RIGHT : 0) | (c == 'j' || c == 'h' || c == 'k' ? ARC_JUMP : 0) |
                                  (c == 'u' ? ARC_UP : 0) | (c == 'd' ? ARC_DOWN : 0);
            const int typed = i ? 0 : (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : c == '>' ? 13 : c == '<' ? 8 : 0;
            if (c == 'x') arcade_stop();
            arcade_input(held, typed);
            arcade_step(0.025f);
            ms += 25;
        }
    return ms;
}

static void to_rgb(uint8_t* out) {
    for (int i = 0; i < OV_W * OV_H; i++, out += 3) {
        const uint16_t c = panel[i];
        out[0] = (uint8_t)((c >> 11) * 255 / 31), out[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63), out[2] = (uint8_t)((c & 31) * 255 / 31);
    }
}
static uint8_t rgb[OV_W * OV_H * 3];

static int write_ppm(const char* path) {
    FILE* f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "%s: cannot write it\n", path);
        return 1;
    }
    to_rgb(rgb);
    fprintf(f, "P6\n%d %d\n255\n", OV_W, OV_H);
    fwrite(rgb, 1, sizeof(rgb), f);
    fclose(f);
    return 0;
}

static void bench(float from, float to, float step) {
    static float each[20000];
    double       worst = 0, all = 0;
    float        worst_at = 0;
    int          n = 0, over = 0;
    uint64_t     pix = 0, tris = 0;
    uint32_t     most = 0, vmost = 0;
    float        most_at = 0;
    worker_stays = 1;
    pthread_create(&worker, NULL, worker_loop, NULL);
    meter_deep = getenv("STORY_METER") != NULL;
    for (int i = 0; i < 40; i++) story_render(fb, (uint32_t)(from * 1000));  // warm
    meter_reset();
    for (float t = from; t < to && n < 20000; t = from + step * ++n) {
        double ms = 1e9;
        for (int again = 0; again < 3; again++) {  // the quickest of three: others use the machine too
            const uint64_t a = clock_us();
            story_render(fb, (uint32_t)(t * 1000));
            const double one = (clock_us() - a) / 1000.0;
            if (one < ms) ms = one;
        }
        each[n] = (float)ms;
        all += ms, pix += stage_pixels(), tris += stage_triangles(), over += ms > 1.2;
        if (ms > worst) worst = ms, worst_at = t;
        const render_stats_t a0 = stage_stats(0), a1 = stage_stats(1);
        if (a0.tris + a1.tris > most) most = a0.tris + a1.tris, most_at = t;
        if (a0.verts + a1.verts > vmost) vmost = a0.verts + a1.verts;
    }
    printf("BENCH story: %d pictures, %.3f ms a picture on average, worst %.3f at %.2f s, %d over 1.2 ms, %llu triangles drawn, %llu pixels\n", n, all / n, worst, worst_at, over,
           (unsigned long long)(tris / n), (unsigned long long)(pix / n));
    printf("BENCH story: at most %u triangles set up (%.2f s), %u vertices\n", (unsigned)most, most_at, (unsigned)vmost);
    // each second: the mean of it
    const int per = (int)(1 / step + 0.5f);
    for (int s = 0; per > 0 && s * per < n; s++) {
        float m = 0;
        int   k = 0;
        for (int i = s * per; i < n && i < (s + 1) * per; i++, k++) m += each[i];
        printf("%s%5.0f:%.2f", s % 12 ? " " : "\n", from + s * per * step, m / k);
    }
    printf("\n");
    if (meter_deep)
        for (int i = 1; i < M_COUNT; i++)
            printf("  %-16s %7.3f %7.3f ms\n", meter_name[i], meter_us(meter_of(0, i)->cycles) / 3000.0 / n, meter_us(meter_of(1, i)->cycles) / 3000.0 / n);
}

// --sfx-wav, --mix-wav: the sound of the film, stepped at 50 pictures a second
// and mixed offline, so that the same film gives the same file. With music: as
// on the badge; without: the effects alone, for ffmpeg to mix with music.flac
static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}
static int write_wav(const char* path, int with_music, float from, float to, const char* keys, const char* flight, int party) {
    enum { RATE = 44100, STEP = RATE / 50 };
    FILE* f = fopen(path, "wb");
    if (f == NULL || sfx_init(RATE) != 0) return fprintf(stderr, "%s: cannot write it\n", path), 1;
    if (with_music && !music_open("data/story/music.wav", RATE)) return fprintf(stderr, "no music: %s\n", music_error()), 1;
    static int16_t buf[STEP * 2];
    while (with_music && music_ms() < (uint32_t)(from * 1000)) {  // to where it starts
        while (music_pump()) {
        }
        music_fill(buf, STEP);
    }
    uint8_t h[44] = "RIFF____WAVEfmt ";
    put32(h + 16, 16), put32(h + 20, 1 | 2 << 16), put32(h + 24, RATE), put32(h + 28, RATE * 4), put32(h + 32, 4 | 16 << 16), memcpy(h + 36, "data", 4);
    fwrite(h, 1, 44, f);
    uint64_t us = 0, worst = 0, second = 0;
    int32_t  peak = 0, n = 0, clipped = 0;
    uint32_t ms = (uint32_t)(from * 1000 + 0.5f), fly_ms = 0, partied = 0;
    sfx_mix(buf, (int)((uint64_t)ms * RATE / 1000 % SFX_CHUNK));  // nothing yet: the effects' chunks fall where they do from 0
    if (flight) story_fly(1, fly_ms = ms);
    for (; ms < (uint32_t)(to * 1000 + 0.5f); ms += 20, n++) {
        press(keys, ms / 1000.0f);
        if (party && !partied && ms >= story_length_ms()) story_party(ms), partied = 1;
        if (flight) {  // a letter for each 0.1 s, as --fly: z down, c the churn on its first picture
            const uint32_t slot = (ms - fly_ms) / 100;
            const char     c    = flight[slot % strlen(flight)];
            const int  first = ms == fly_ms || (ms - 20 - fly_ms) / 100 != slot;
            if ((c == 'c' || c == 'b') && first) story_key(ms, c);
            if (c == 'e' && first) story_pet(ms);
            if (c == 't' && first) story_tour(ms);
            story_fly_move(ms, (c == 'w') - (c == 's'), (c == 'd') - (c == 'a'), (c == ' ') - (c == 'z'), (c == 'r') - (c == 'l'), (c == 'u') - (c == 'n'));
        }
        story_render(fb, ms);
        if (with_music) {
            while (music_pump()) {
            }
            music_fill(buf, STEP);
        } else memset(buf, 0, sizeof(buf));
        const uint64_t a = clock_us();
        sfx_mix(buf, STEP);
        const uint64_t b = clock_us() - a;
        us += b, second += b;
        if (n % 50 == 49) worst = second > worst ? second : worst, second = 0;
        for (int i = 0; i < STEP * 2; i++) {
            const int32_t v = abs(buf[i]);
            peak = v > peak ? v : peak, clipped += v >= 32767;
        }
        fwrite(buf, 2, STEP * 2, f);
    }
    const uint32_t bytes = (uint32_t)n * STEP * 4;
    fseek(f, 4, SEEK_SET), put32(h, 36 + bytes), fwrite(h, 1, 4, f);
    fseek(f, 40, SEEK_SET), put32(h, bytes), fwrite(h, 1, 4, f);
    fclose(f);
    printf("SOUND %s: %.2f s, peak %d (%.2f dBFS), %d samples at full scale, at most %d voices, %u dropped; the mix %.1f us a second of sound, worst second %.1f us\n", path, n / 50.0, peak,
           20 * log10(peak / 32768.0 + 1e-9), clipped, sfx_most(), (unsigned)sfx_dropped(), us / (n / 50.0), (double)worst);
    return 0;
}

// --party: full screen, for the screen behind the bar. The film, then the
// party with rockets by themselves and from the keys, and again. On New Year's
// Eve the film's countdown ends at the real midnight, by this computer's clock
// (--nye SECONDS: as if midnight is that far away, to try it)
static int    mute;
static double wall(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec + tv.tv_usec / 1e6;
}
static double next_midnight(double now) {  // the coming 1 January, 00:00 here
    time_t     t  = (time_t)now;
    struct tm* lt = localtime(&t);
    struct tm  m  = {.tm_year = lt->tm_year + (lt->tm_mon == 11 ? 1 : 0), .tm_mday = 1, .tm_isdst = -1};
    return (double)mktime(&m);
}
static void start_music(float from) {
    static int open, device;
    if (mute) return;
    if (device) SDL_PauseAudio(1);
    if (!open && !music_open("data/story/music.wav", 44100)) return;
    open = 1;
    static int16_t skip[2048];
    while (music_ms() > (uint32_t)(from * 1000) + 200 || music_ms() + 200 < (uint32_t)(from * 1000)) {
        if (music_ms() > (uint32_t)(from * 1000) + 200) music_open("data/story/music.wav", 44100);
        while (music_pump()) {
        }
        music_fill(skip, 1024);
    }
    if (!device) {
        pthread_t     reader;
        SDL_AudioSpec want = {.freq = 44100, .format = AUDIO_S16SYS, .channels = 2, .samples = 1024, .callback = audio_cb};
        pthread_create(&reader, NULL, music_reader, NULL);
        if (SDL_OpenAudio(&want, NULL) != 0) return;
        device = 1;
    }
    SDL_PauseAudio(0);
}
static int party_loop(double nye_in) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) return 1;
    SDL_Window*   win = SDL_CreateWindow("NURD AND NEW 2026", 0, 0, OV_W, OV_H, nye_in > 0 ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    SDL_Texture*  tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, OV_W, OV_H);
    SDL_RenderSetLogicalSize(ren, OV_W, OV_H);
    SDL_ShowCursor(SDL_DISABLE);
    const double midnight = nye_in > 0 ? wall() + nye_in : next_midnight(wall());
    double       film = wall(), party = 0;  // when the film started; when its party did
    int          was = -1;
    start_music(0);
    for (;;) {
        SDL_Event e;
        const double now = wall();
        uint32_t     left = 0, t_ms = 0;
        const int    nye = story_new_year(now, midnight, 900, &left, &t_ms);
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) return SDL_Quit(), 0;
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym < 128 && party > 0) story_key(story_length_ms() + (uint32_t)((now - party) * 1000), e.key.keysym.sym);
        }
        if (nye == 1) {  // waiting for the film that ends at midnight
            story_wait_ms((uint32_t)((midnight - now) * 1000)), story_party_stop(), party = 0;
            t_ms = (uint32_t)(now * 1000) % 600000;
        } else if (nye == 2 || nye == 3) {
            story_wait_ms(0);
            if (was != nye && nye == 2) start_music(t_ms / 1000.0f);
            // the party on the film's clock from its end, as on the badge: the same on every screen
            if (nye == 3 && party == 0) party = midnight - story_midnight_s() + story_length_ms() / 1000.0, story_party(story_length_ms());
        } else {  // the film, then four minutes of party, then the film again
            const double in = now - film;
            if (in * 1000 < story_length_ms()) t_ms = (uint32_t)(in * 1000);
            else {
                if (party == 0) party = now, story_party(story_length_ms());  // the encore's clock goes on from the film's end (a party from 0 ms would be the film again)
                t_ms = story_length_ms() + (uint32_t)((now - party) * 1000);
                if (now - party > 240) film = now, party = 0, story_party_stop(), start_music(0);
            }
        }
        was = nye;
        picture(t_ms / 1000.0f);
        SDL_UpdateTexture(tex, NULL, panel, OV_W * 2);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
    }
}

int main(int argc, char** argv) {
    const char *keys = NULL, *flight = NULL, *game = NULL, *scores = "data/arcade.txt";
    int         party = 0;
    double      nye_in = 0;
    const char *shot = NULL, *dir = NULL, *wav = NULL;
    int         wav_music = 0;
    float       at = 0, from = 0, to = 0, step = 1, fps = 0, bench_fps = 5;
    int         do_bench = 0, sizes = 0;
    for (int i = 1; i < argc; i++) {
        const int more = argc - i - 1;
        if (strcmp(argv[i], "--shot") == 0 && more >= 2) at = (float)atof(argv[i + 1]), shot = argv[i + 2], i += 2;
        else if (strcmp(argv[i], "--sheet") == 0 && more >= 4)
            from = (float)atof(argv[i + 1]), to = (float)atof(argv[i + 2]), step = (float)atof(argv[i + 3]), dir = argv[i + 4], i += 4;
        else if (strcmp(argv[i], "--from") == 0 && more) from = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--to") == 0 && more) to = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--video") == 0 && more) fps = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--fps") == 0 && more) bench_fps = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--bench") == 0) do_bench = 1;
        else if (strcmp(argv[i], "--sfx-wav") == 0 && more) wav = argv[++i], wav_music = 0;
        else if (strcmp(argv[i], "--mix-wav") == 0 && more) wav = argv[++i], wav_music = 1;
        else if (strcmp(argv[i], "--size") == 0) sizes = 1;
        else if (strcmp(argv[i], "--mute") == 0) mute = 1;
        else if (strcmp(argv[i], "--bare") == 0) bare = 1;
        else if (strcmp(argv[i], "--badge") == 0) badge = 1;
        else if (strcmp(argv[i], "--wait") == 0 && more) story_wait_ms((uint32_t)(atof(argv[++i]) * 1000));  // with --shot: the clock to midnight, s
        else if (strcmp(argv[i], "--party") == 0) party = 1, badge = 1;
        else if (strcmp(argv[i], "--nye") == 0 && more) nye_in = atof(argv[++i]), party = 1, badge = 1;
        else if (strcmp(argv[i], "--fly") == 0 && more) flight = argv[++i], badge = 1;
        else if (strcmp(argv[i], "--keys") == 0 && more) keys = argv[++i], badge = 1;
        else if (strcmp(argv[i], "--arcade") == 0 && more) game = argv[++i], badge = 1;
        else if (strcmp(argv[i], "--scores") == 0 && more) scores = argv[++i];
        else if (strcmp(argv[i], "--small") == 0) story_set_size(STORY_SMALL);
        else if (strcmp(argv[i], "--large") == 0) story_set_size(STORY_LARGE);
        else {
            fprintf(stderr, "story [--from T] [--mute] | --shot T out.ppm | --sheet FROM TO STEP DIR | --video FPS | --bench [--fps F] | --size\n");
            return 1;
        }
    }
    static const char* const names[STORY_FILES] = STORY_FILE_NAMES;
    if (badge) story_set_now((int64_t)time(NULL), 1);
    for (int i = 0; i < STORY_FILES; i++) {
        char   path[64];
        size_t size = 0;
        snprintf(path, sizeof(path), "data/story/%s", names[i]);
        uint8_t* data = read_file(path, &size);
        if (data == NULL || story_load(i, data, size) != 0) {
            fprintf(stderr, "%s: %s\n", path, data ? story_error() : "cannot read it");
            if (i == STORY_SET) return 1;
        }
    }
    arcade_scores_file(scores);
    if (stage_init() != 0) return 1;
    stage_set_clock(clock_us);
    stage_set_worker(worker_start, worker_join);
    meter_start();
    if (to <= 0) to = story_length_ms() / 1000.0f;

    if (shot != NULL) {
        press(keys, at);
        if (flight != NULL) {  // --fly: a letter for each 0.1 s: wasd, space up, z down, l and r turn, u and n look, c the churn, b a cork, e pets the cat
            uint32_t ms = 1000;
            story_fly(1, ms);
            for (const char* f = flight; *f; f++, story_render(fb, ms)) {
                if (*f == 'c' || *f == 'b') story_key(ms, *f);
                if (*f == 'e') story_pet(ms);
                if (*f == 't') story_tour(ms);
                for (int i = 0; i < 4; i++) ms += 25, story_fly_move(ms, (*f == 'w') - (*f == 's'), (*f == 'd') - (*f == 'a'), (*f == ' ') - (*f == 'z'), (*f == 'r') - (*f == 'l'), (*f == 'u') - (*f == 'n'));
            }
            at = ms / 1000.0f;
        }
        if (game != NULL) at = play_script(game, flight != NULL ? (uint32_t)(at * 1000) : 1000) / 1000.0f;
        picture(at);
        printf("%u triangles, %u pixels drawn, %d words and pictures over it\n", (unsigned)stage_triangles(), (unsigned)stage_pixels(), ov.count);
        return write_ppm(shot);
    }
    if (dir != NULL) {
        for (int n = 0; from + n * step < to; n++) {
            char path[512];
            snprintf(path, sizeof(path), "%s/t%07.2f.ppm", dir, from + n * step);
            press(keys, from + n * step);
            picture(from + n * step);
            if (write_ppm(path) != 0) return 1;
        }
        return 0;
    }
    if (sizes) {
        int was = 0;
        for (float t = 0; t < to; t += 0.02f) {
            int w, h;
            story_render(fb, (uint32_t)(t * 1000));
            story_size(fb, &w, &h);
            if (w != was) printf("%7.2f s: %d x %d\n", t, w, h);
            was = w;
        }
        return 0;
    }
    if (fps > 0 && flight != NULL) {  // --video --fly: the flight's letters, as --sfx-wav --fly has them
        static uint8_t rgb[OV_W * OV_H * 3];
        const uint32_t start = (uint32_t)(from * 1000 + 0.5f);
        int            slot = -1;
        story_fly(1, start);
        for (int n = 0; from + n / fps < to; n++) {
            const uint32_t ms = start + (uint32_t)(n * 1000 / fps);
            const int      now = (int)(ms - start) / 100;
            const char     c = flight[now % strlen(flight)];
            if (now != slot && (c == 'c' || c == 'b')) story_key(ms, c);
            if (now != slot && c == 'e') story_pet(ms);
            if (now != slot && c == 't') story_tour(ms);
            slot = now;
            story_fly_move(ms, (c == 'w') - (c == 's'), (c == 'd') - (c == 'a'), (c == ' ') - (c == 'z'), (c == 'r') - (c == 'l'), (c == 'u') - (c == 'n'));
            picture(ms / 1000.0f);
            to_rgb(rgb);
            if (fwrite(rgb, 1, sizeof(rgb), stdout) != sizeof(rgb)) return 1;
        }
        return 0;
    }
    if (fps > 0) {
        for (int f = 0;; f++) {
            const float t = from + f / fps;
            if (t >= to) return 0;
            picture(t);
            to_rgb(rgb);
            if (fwrite(rgb, 1, sizeof(rgb), stdout) != sizeof(rgb)) return 1;
        }
    }
    if (do_bench && flight != NULL) {  // --bench --fly t: how long each step of the tour takes to draw
        uint32_t ms = 1000, n = 0;
        double   sum = 0, most = 0;
        int      was = 1;
        story_fly(1, ms), story_tour(ms);
        do {
            ms += 33, story_fly_move(ms, 0, 0, 0, 0, 0);
            if (story_touring() != was) printf("step %2d: %.3f ms, at most %.3f\n", was, sum / n, most), was = story_touring(), sum = most = n = 0;
            double best = 1e9;
            for (int i = 0; i < 3; i++) {
                const uint64_t a = clock_us();
                story_render(fb, ms);
                const double d = (clock_us() - a) / 1000.0;
                best = d < best ? d : best;
            }
            sum += best, n++, most = best > most ? best : most;
        } while (was);
        return 0;
    }
    if (do_bench) {
        press(keys, to);  // --keys: all of them first, so that the encore is timed (from 155 s on)
        bench(from, to, 1 / bench_fps);
        return 0;
    }

    if (wav != NULL) return write_wav(wav, wav_music, from, to, keys, flight, party);
    sfx_init(44100);
    if (party) return party_loop(nye_in);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) return 1;
    SDL_Window*   win = SDL_CreateWindow("NURD AND NEW 2026", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, OV_W, OV_H, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    SDL_Texture*  tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, OV_W, OV_H);
    int           music = 0;
    if (!mute && music_open("data/story/music.wav", 44100)) {
        static int16_t skip[2048];
        while (music_pump()) {
        }
        while (music_ms() < (uint32_t)(from * 1000)) {  // to where it starts
            music_fill(skip, 1024);
            while (music_pump()) {
            }
        }
        pthread_t     reader;
        SDL_AudioSpec want = {.freq = 44100, .format = AUDIO_S16SYS, .channels = 2, .samples = 1024, .callback = audio_cb};
        pthread_create(&reader, NULL, music_reader, NULL);
        if (SDL_OpenAudio(&want, NULL) == 0) SDL_PauseAudio(0), music = 1;
    }
    const uint32_t start = SDL_GetTicks();
    float          now_s = from, encore = 0;
    uint32_t       game_ms = 0;
    for (;;) {
        SDL_Event e;
        int       typed = 0;
        while (SDL_PollEvent(&e))
            if (arcade_active() && e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_ESCAPE || (e.key.keysym.sym == SDLK_f && !arcade_typing()))) {
                arcade_stop();  // back to the flight, at the machine
            } else if (arcade_active() && e.type == SDL_KEYDOWN) {
                const SDL_Keycode k = e.key.keysym.sym;
                if ((k >= 'a' && k <= 'z') || (k >= '0' && k <= '9')) typed = (int)k;
                else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) typed = 13;
                else if (k == SDLK_BACKSPACE) typed = 8;
            } else if (arcade_active() && e.type != SDL_QUIT) {
            } else if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) {
                SDL_Quit();
                return 0;
            } else if (story_at_arcade() && ((e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_e && !e.key.repeat) || e.type == SDL_MOUSEBUTTONDOWN)) {
                arcade_start(), game_ms = SDL_GetTicks();
            } else if (story_at_cat() && ((e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_e && !e.key.repeat) || e.type == SDL_MOUSEBUTTONDOWN)) {
                story_pet(SDL_GetTicks());
            } else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_t && !e.key.repeat && (story_flying() || (!encore && now_s * 1000 < story_card_ms()))) {
                if (!story_flying()) story_fly(1, SDL_GetTicks()), SDL_SetRelativeMouseMode(SDL_TRUE);
                story_tour(SDL_GetTicks());  // the tour of the effects
            } else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_f && !e.key.repeat) {
                const int landing = story_flying();
                story_fly(!landing, SDL_GetTicks());
                if (landing && (encore || now_s + 0.04f >= to)) {  // after the film or from the encore: back into the encore, with a rocket (as main/main.c)
                    encore = (story_card_ms() + 2000) / 1000.0f - SDL_GetTicks() / 1000.0f;
                    story_key(story_card_ms() + 2000, ' ');
                }
                SDL_SetRelativeMouseMode(story_flying() ? SDL_TRUE : SDL_FALSE);
            } else if (e.type == SDL_MOUSEMOTION && story_flying()) {
                story_fly_look(e.motion.xrel * 0.0022f, e.motion.yrel * -0.0022f);
            } else if (e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_c || e.key.keysym.sym == SDLK_b) && !e.key.repeat && story_flying()) {
                story_key(SDL_GetTicks(), e.key.keysym.sym);  // the churn, also in the flight; a cork
            } else if (e.type == SDL_KEYDOWN && e.key.keysym.sym < 128 && badge && !story_flying()) {
                if (!encore && story_key((uint32_t)(now_s * 1000), e.key.keysym.sym)) encore = now_s - SDL_GetTicks() / 1000.0f;
                else if (encore) story_key((uint32_t)(now_s * 1000), e.key.keysym.sym);
            }
        const float t = now_s = encore ? encore + SDL_GetTicks() / 1000.0f : music ? music_ms() / 1000.0f : (SDL_GetTicks() - start) / 1000.0f + from;
        if (t >= to && !encore && !story_flying()) break;
        if (arcade_active()) {
            const Uint8*   k = SDL_GetKeyboardState(NULL);
            const int      letters = !arcade_typing();  // W, A, S, D and space are buttons too, but for the three letters
            const unsigned held = (k[SDL_SCANCODE_LEFT] || (letters && k[SDL_SCANCODE_A]) ? ARC_LEFT : 0) | (k[SDL_SCANCODE_RIGHT] || (letters && k[SDL_SCANCODE_D]) ? ARC_RIGHT : 0) |
                                  (k[SDL_SCANCODE_UP] || (letters && k[SDL_SCANCODE_W]) ? ARC_UP : 0) | (k[SDL_SCANCODE_DOWN] || (letters && k[SDL_SCANCODE_S]) ? ARC_DOWN : 0) |
                                  (letters && k[SDL_SCANCODE_SPACE] ? ARC_JUMP : 0);
            const uint32_t now = SDL_GetTicks();
            arcade_input(held, typed);
            arcade_step((now - game_ms) / 1000.0f);
            game_ms = now;
            picture(now / 1000.0f);
        } else if (story_flying()) {
            const Uint8* k = SDL_GetKeyboardState(NULL);
#define AXIS(a, b) ((float)k[SDL_SCANCODE_##a] - (float)k[SDL_SCANCODE_##b])
            story_fly_move(SDL_GetTicks(), AXIS(W, S) + AXIS(UP, DOWN), AXIS(D, A), AXIS(SPACE, Z), AXIS(RIGHT, LEFT), AXIS(E, Q));
            picture(SDL_GetTicks() / 1000.0f);
        } else picture(t);
        SDL_UpdateTexture(tex, NULL, panel, OV_W * 2);
        SDL_RenderCopy(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
    }
    SDL_Quit();
    return 0;
}
