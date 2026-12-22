// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// NURD AND NEW 2026 on the Tanmatsu: the badge side of src/story.c.
//
// The start follows tanmatsu-port-kit's example: crash record, SD log, build
// stamp. Then the story's files from /sd/nurdnew go to PSRAM and the story
// draws 400x240 or 320x192 pictures, which the PPA scales to the panel.
//
// Every frame's render time goes to the SD log, 16 to a line, with a summary
// at the end.
//
// autorun.txt beside the story's files (debug builds): line 1 "show", "probe", "fly" or "tour", line 2
// the seconds. The run then leaves by itself. Without it the story plays
// once and goes back to the launcher. Esc leaves, the volume keys work.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/input.h"
#include "bsp/led.h"
#include "bsp/power.h"
#include "bsp/rtc.h"
#include "esp_netif_sntp.h"
#include "wifi_connection.h"
#include "wifi_remote.h"
#include "esp_wifi.h"
#include "esp_attr.h"
#include "esp_system.h"
#include <sys/time.h>
#include "bsp/storage.h"
#include "arcade.h"
#include "badge_hid_host.h"
#include "demo.h"
#include "meter.h"
#include "music.h"
#include "ppa_overlay.h"
#include "render.h"
#include "sfx_mix.h"
#include "stage.h"
#include "story.h"
#include "text.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "nvs_flash.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_sdlog.h"

static char const TAG[] = "nurdnew";

#define SD_ROOT  "/sd"
// Its files come along with the app: the store puts them in the app's folder.
// A folder of its own, as version 2.0.0 had it, works too
#define APP_FILES SD_ROOT "/apps/com.annejan.nurdandnew2026"
#define OWN_FILES SD_ROOT "/nurdnew"
static const char* data_dir = OWN_FILES;
static const char* in_data_dir(const char* name) {  // good until the next call
    static char path[96];
    snprintf(path, sizeof(path), "%s/%s", data_dir, name);
    return path;
}

static esp_err_t mount_sd_card(void) {
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < 3; attempt++) {
        err = bsp_storage_mount(BSP_STORAGE_TYPE_SDCARD, SD_ROOT);
        if (err == ESP_OK) {
            return ESP_OK;
        }
        ESP_LOGW(TAG, "SD mount attempt %d failed: %s", attempt + 1, esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    return err;
}

static bool audio_on;
static uint32_t sfx_us, sfx_frames, sfx_worst_us, sfx_second_us, sfx_second_frames;  // what the sound effects cost (fill_or_silence)

// The six LEDs and the light behind the keyboard, 25 times a second from a task
// of its own: they hang on a slow bus, which a picture must not wait for
static volatile uint32_t leds_ms;  // the story's time for them, 0: off
static uint8_t           leds_rgb[6][3];
static volatile uint8_t  leds_keys;  // the keyboard's, 0 to 100
static volatile bool     leds_on;
static void leds_task(void* arg) {
    (void)arg;
    uint8_t shown[18] = {1};
    uint8_t own       = 0;  // the keyboard's light as the launcher had it: back to that at the end
    const bool have_keys = bsp_input_get_backlight_brightness(&own) == ESP_OK;
    uint8_t keys_shown = own;
    bsp_led_set_mode(false);
    while (leds_on) {
        const uint8_t keys = leds_keys;
        if (have_keys && keys != keys_shown && bsp_input_set_backlight_brightness(keys) == ESP_OK) keys_shown = keys;
        uint8_t now[18];
        memcpy(now, leds_rgb, sizeof(now));  // torn now and then: nobody sees it
        if (memcmp(now, shown, sizeof(now)) != 0) {
            for (int i = 0; i < 6; i++) bsp_led_set_pixel_rgb(i, now[i * 3], now[i * 3 + 1], now[i * 3 + 2]);
            if (bsp_led_send() != ESP_OK) break;
            memcpy(shown, now, sizeof(shown));
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    bsp_led_clear();
    bsp_led_set_mode(true);  // the launcher's again
    if (have_keys) bsp_input_set_backlight_brightness(own);
    leds_ms = 0;
    vTaskDeleteWithCaps(NULL);  // its stack is in PSRAM
}

static void leave(void) {
    tpk_crashlog_pause(true);
    ESP_LOGI(TAG, "Leaving");
    if (leds_on) {
        leds_on = false;
        for (int i = 0; i < 30 && leds_ms != 0; i++) vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (audio_on) {
        tpk_audio_stop();  // a restart while I2S plays can leave a light-blue screen
    }
    tpk_sdlog_flush();
    if (!tpk_display_present_wait_ms(500)) {
        ESP_LOGW(TAG, "The last picture did not finish in 500 ms");
    }
    ESP_LOGI(TAG, "To the launcher");
    tpk_sdlog_flush();
    tpk_sdlog_stop();
    bsp_device_restart_to_launcher();
}

static void (*reading)(size_t n);  // is told of every megabyte

static uint8_t* read_blob(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    // on a cache line: whole sectors go straight to it, and a block of texels is one line
    uint8_t* data = heap_caps_aligned_alloc(64, *size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    for (size_t got = 0; data != NULL && got < *size;) {
        const size_t want = *size - got < 1048576 ? *size - got : 1048576, n = fread(data + got, 1, want, f);
        if (n != want) {
            heap_caps_free(data);
            data = NULL;
        }
        got += n;
        if (data != NULL && reading != NULL) reading(n);
    }
    fclose(f);
    return data;
}

// The story's files, and a line that grows while they load
static uint16_t* pictures[3];
static size_t    load_done, load_all;
static bool      loading_overlay;

static void load_progress(size_t n) {
    static int which;
    load_done += n;
    uint16_t* pic = pictures[which++ % 3];
    memset(pic, 0, DEMO_W * DEMO_H * 2);
    const int w = load_all ? (int)((uint64_t)load_done * 240 / load_all) : 0;
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 240; x++) pic[(170 + y) * DEMO_W + 80 + x] = x < w ? (x > w - 6 ? 0xFFFF : y == 1 ? 0xF81F : 0x780F) : 0x1082;
    ov_frame_t* ov = loading_overlay ? ppa_overlay_frame(pic) : NULL;
    if (ov != NULL) {
        ov->count = 0;
        story_overlay(ov, 0);
    }
    tpk_display_present(pic);
    tpk_display_present_wait();
    tpk_crashlog_progress();  // a slow card is not a stall
}

static bool load_story(void) {
    ESP_LOGI(TAG, "Before the story: PSRAM %u free, largest %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    if (stage_init() != 0) {
        ESP_LOGE(TAG, "The renderer has no memory");
        return false;
    }
    static const char* const names[STORY_FILES] = STORY_FILE_NAMES;
    static const int         order[]            = {STORY_LOGO, STORY_TITLE, STORY_SET, STORY_CREW};
    char                     path[96];
    for (int i = 0; i < STORY_FILES; i++) {
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s", data_dir, names[i]);
        if (stat(path, &st) == 0) load_all += (size_t)st.st_size;
    }
    reading = load_progress;
    for (int o = 0; o < STORY_FILES; o++) {
        const int i    = order[o];
        size_t    size = 0;
        snprintf(path, sizeof(path), "%s/%s", data_dir, names[i]);
        const int64_t t0   = esp_timer_get_time();
        uint8_t*      data = read_blob(path, &size);
        const int     r    = data != NULL ? story_load(i, data, size) : -1;
        ESP_LOGI(TAG, "%s: %u bytes in %lu ms, %s", path, (unsigned)size, (unsigned long)((esp_timer_get_time() - t0) / 1000),
                 r == 0 ? "loaded" : data != NULL ? story_error() : size ? "no memory" : "not there");
        if ((r != 0 || i == STORY_LOGO || i == STORY_TITLE) && data != NULL) heap_caps_free(data);  // these two are copies
        // without the crew the story reads bones that are not there
        if (r != 0 && (i == STORY_SET || i == STORY_CREW)) {
            reading = NULL;
            return false;
        }
    }
    reading = NULL;
    return true;
}

#ifndef NURDNEW_RELEASE
// autorun.txt beside the files of the story: line 1 what to run, line 2 the seconds.
static bool autorun_read(char* what, size_t size, unsigned* seconds) {
    FILE* f = fopen(in_data_dir("autorun.txt"), "r");
    if (f == NULL) return false;
    char line[32] = "";
    bool ok       = fgets(what, size, f) != NULL;
    if (ok) what[strcspn(what, "\r\n")] = '\0';
    if (!ok || fgets(line, sizeof(line), f) == NULL || sscanf(line, "%u", seconds) != 1) *seconds = 0;
    fclose(f);
    char done[96], now[96];
    strcpy(done, in_data_dir("autorun-done.txt")), strcpy(now, in_data_dir("autorun.txt"));
    remove(done);
    rename(now, done);  // before the run: no crash loop
    if (ok) ESP_LOGI(TAG, "AUTORUN start: %s, %u s", what, *seconds);
    return ok && what[0] != '\0';
}
#endif

// The second core takes its share of each picture (src/stage.c)
static TaskHandle_t      worker_task;
static SemaphoreHandle_t worker_done;
static void (*volatile worker_fn)(void);

static void worker_loop(void* arg) {
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        worker_fn();
        xSemaphoreGive(worker_done);
    }
}

static void worker_start(void (*fn)(void)) {
    worker_fn = fn;
    xTaskNotifyGive(worker_task);
}

static void worker_join(void) {
    xSemaphoreTake(worker_done, portMAX_DELAY);
}

static bool worker_init(void) {
    worker_done = xSemaphoreCreateBinary();
    return worker_done != NULL &&
           xTaskCreatePinnedToCore(worker_loop, "render1", 6144, NULL, 5, &worker_task, 1) == pdPASS;
}

static uint64_t clock_us(void) {
    return (uint64_t)esp_timer_get_time();
}

// A full screen of one colour, for "no data" and the like
static void fill(uint16_t* pic, uint16_t c) {
    for (int i = 0; i < DEMO_W * DEMO_H; i++) pic[i] = c;
}

// Frame times of the run
typedef struct {
    uint32_t frames;
    uint64_t render_us;
    uint32_t min_us, max_us;
    uint64_t pixels, triangles, setup;
    uint32_t line[16];
    int      line_n;
    // the stage lines: sums over ST_FRAMES frames
    render_stats_t st[2];
    uint64_t       st_render, st_setup, st_core[2];
    uint32_t       st_n, st_t_ms;
    int64_t        start_us;
    tpk_display_stats_t display0;  // last: phase_begin keeps it
} phase_t;

static void phase_begin(phase_t* p) {
    uint32_t us, items, failed;
    ppa_overlay_take_stats(&us, &items, &failed);
    tpk_display_get_stats(&p->display0);
    memset(p, 0, sizeof(*p) - sizeof(p->display0));
    p->min_us   = UINT32_MAX;
    p->start_us = esp_timer_get_time();
}

static void phase_line(phase_t* p) {
    if (p->line_n == 0) return;
    char  buf[16 * 7 + 16];
    char* s = buf;
    for (int i = 0; i < p->line_n; i++) s += sprintf(s, " %lu", (unsigned long)p->line[i]);
    tpk_sdlog_printf("FT%s\n", buf);
    p->line_n = 0;
}

// One "ST" line in the SD log every ST_FRAMES frames: where the frame time
// went, by stage and core (averages, microseconds), and the story's time
#define ST_FRAMES 32
static void stage_add(phase_t* p, uint32_t render_us, uint32_t t_ms, uint32_t setup_us) {
    for (int c = 0; c < 2; c++) {
        const render_stats_t q = stage_stats(c);
        render_stats_t*      a = &p->st[c];
        a->vert_us += q.vert_us, a->tri_us += q.tri_us, a->bin_us += q.bin_us;
        a->bg_us += q.bg_us, a->raster_us += q.raster_us, a->part_us += q.part_us, a->copy_us += q.copy_us;
        a->verts += q.verts, a->tris += q.tris;
        p->st_core[c] += stage_core_us(c);
    }
    p->st_render += render_us;
    p->st_setup += setup_us;
    if (p->st_n++ == 0) p->st_t_ms = t_ms;
    if (p->st_n < ST_FRAMES) return;
    const uint32_t n = p->st_n;
    char           buf[256];
    char*          s = buf;
    s += sprintf(s, "ST t%lu r%lu s%lu", (unsigned long)p->st_t_ms, (unsigned long)(p->st_render / n), (unsigned long)(p->st_setup / n));
    for (int c = 0; c < 2; c++) {
        const render_stats_t* a = &p->st[c];
        s += sprintf(s, " | c%d %lu: v%lu t%lu b%lu g%lu r%lu p%lu c%lu nv%lu nt%lu", c, (unsigned long)(p->st_core[c] / n),
                     (unsigned long)(a->vert_us / n), (unsigned long)(a->tri_us / n), (unsigned long)(a->bin_us / n),
                     (unsigned long)(a->bg_us / n), (unsigned long)(a->raster_us / n), (unsigned long)(a->part_us / n),
                     (unsigned long)(a->copy_us / n), (unsigned long)(a->verts / n), (unsigned long)(a->tris / n));
    }
    tpk_sdlog_printf("%s\n", buf);
    memset(p->st, 0, sizeof(p->st));
    p->st_render = p->st_setup = p->st_core[0] = p->st_core[1] = 0;
    p->st_n                                                  = 0;
}

static void phase_frame(phase_t* p, uint32_t render_us, uint32_t t_ms) {
    p->frames++;
    p->render_us += render_us;
    p->pixels += stage_pixels();
    p->triangles += stage_triangles();
    p->setup += story_setup_us();
    stage_add(p, render_us, t_ms, story_setup_us());
    if (render_us < p->min_us) p->min_us = render_us;
    if (render_us > p->max_us) p->max_us = render_us;
    p->line[p->line_n++] = render_us;
    if (p->line_n == 16) phase_line(p);
}

static void phase_end(phase_t* p) {
    phase_line(p);
    if (p->frames == 0) return;
    if (p->triangles == 0) ESP_LOGE(TAG, "BENCH not a measurement: nothing was drawn");
    const float secs = (esp_timer_get_time() - p->start_us) / 1e6f;
    const float avg  = (float)p->render_us / p->frames;
    ESP_LOGI(TAG,
             "BENCH show: %lu frames in %.1f s = %.1f fps shown-loop; render avg %.2f ms (%.1f fps), min %.2f, max %.2f; "
             "set-up %.2f ms; %lu triangles drawn, %lu pixels a frame",
             (unsigned long)p->frames, secs, p->frames / secs, avg / 1000.0f, 1e6f / avg, p->min_us / 1000.0f, p->max_us / 1000.0f,
             p->setup / 1000.0f / p->frames, (unsigned long)(p->triangles / p->frames), (unsigned long)(p->pixels / p->frames));
    tpk_display_stats_t d;
    tpk_display_get_stats(&d);
    uint32_t us, items, failed;
    ppa_overlay_take_stats(&us, &items, &failed);
    const uint32_t shown = d.presented - p->display0.presented;
    ESP_LOGI(TAG, "BENCH music: %lu ms played, %lu underruns", (unsigned long)music_ms(), (unsigned long)music_underruns());
    ESP_LOGI(TAG, "BENCH sfx: %.1f us a second of sound (%.2f %% of a core), worst second %lu us; at most %d voices, %lu dropped",
             sfx_frames ? sfx_us * (double)TPK_AUDIO_SAMPLE_RATE / sfx_frames : 0.0, sfx_frames ? sfx_us * (double)TPK_AUDIO_SAMPLE_RATE / sfx_frames / 1e4 : 0.0,
             (unsigned long)sfx_worst_us, sfx_most(), (unsigned long)sfx_dropped());
    ESP_LOGI(TAG, "BENCH panel: %lu shown = %.1f fps, %lu replaced; overlay %.2f ms a shown frame, %lu items, %lu PPA failures",
             (unsigned long)shown, shown / secs, (unsigned long)(d.replaced - p->display0.replaced),
             shown ? us / 1000.0f / shown : 0.0f, (unsigned long)items, (unsigned long)failed);
    tpk_sdlog_flush();
}

// The volume the launcher has, for the speaker or for headphones; 75 when it
// was never set (its own settings: nvs, "system")
static int launcher_volume(void) {
    bool         phones = false;
    nvs_handle_t h;
    uint8_t      v = 75;
    bsp_input_read_action(BSP_INPUT_ACTION_TYPE_AUDIO_JACK, &phones);
    if (nvs_open("system", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, phones ? "hp.volume" : "speaker.volume", &v);
        nvs_close(h);
    }
    if (v > 100) v = 100;
    ESP_LOGI(TAG, "Volume %u, as the launcher has it for the %s", v, phones ? "headphones" : "speaker");
    return v;
}

// ---- The hidden flight: F, then WASD and the arrows, a USB mouse, a USB gamepad
enum { GO_W = 1, GO_S = 2, GO_A = 4, GO_D = 8, GO_UP = 16, GO_DOWN = 32, GO_LEFT = 64, GO_RIGHT = 128, GO_SPACE = 256, GO_Z = 512, GO_E = 1024, GO_Q = 2048 };
static unsigned go;  // the keys that are down
static void     fly_key(unsigned code) {
    static const struct {
        uint16_t code, bit;
    } keys[] = {{BSP_INPUT_SCANCODE_W, GO_W}, {BSP_INPUT_SCANCODE_S, GO_S}, {BSP_INPUT_SCANCODE_A, GO_A}, {BSP_INPUT_SCANCODE_D, GO_D},
                {BSP_INPUT_SCANCODE_ESCAPED_GREY_UP, GO_UP}, {BSP_INPUT_SCANCODE_ESCAPED_GREY_DOWN, GO_DOWN}, {BSP_INPUT_SCANCODE_ESCAPED_GREY_LEFT, GO_LEFT},
                {BSP_INPUT_SCANCODE_ESCAPED_GREY_RIGHT, GO_RIGHT}, {BSP_INPUT_SCANCODE_SPACE, GO_SPACE}, {BSP_INPUT_SCANCODE_Z, GO_Z}, {BSP_INPUT_SCANCODE_E, GO_E}, {BSP_INPUT_SCANCODE_Q, GO_Q}};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if ((code & ~BSP_INPUT_SCANCODE_RELEASE_MODIFIER) == keys[i].code) go = code & BSP_INPUT_SCANCODE_RELEASE_MODIFIER ? go & ~keys[i].bit : go | keys[i].bit;
}
static float axis(unsigned more, unsigned less) {
    return (float)((go & more) != 0) - (float)((go & less) != 0);
}
static float stick(uint8_t v) {  // 128 is the middle; the first bit does nothing
    const float f = (v - 127.5f) / 127.5f, a = f < 0 ? -f : f;
    return a < 0.18f ? 0 : (a - 0.18f) / 0.82f * (f < 0 ? -1 : 1);
}
static uint32_t pad_was;  // the gamepad's buttons at the last picture: what is pressed now is new
static int      mx, my;   // where the mouse was
// One picture's way. True: somebody steers. *land: the gamepad wants to go down
static bool fly_step(uint32_t ms, bool* land) {
    static bool usb, mouse;
    if (!usb) {  // USB starts with the first flight: the film does not need it
        usb = true;
        QueueHandle_t queue = NULL;
        bsp_input_get_queue(&queue);
        ESP_LOGI(TAG, "Before USB: internal %u free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        tpk_sdlog_flush();  // a crash in the USB start leaves this line on the card
        if (bsp_power_set_usb_host_boost_enabled(true) != ESP_OK || badge_hid_init(queue) != ESP_OK) ESP_LOGW(TAG, "No USB mouse or gamepad");
        ESP_LOGI(TAG, "Flying: internal %u free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    }
    static badge_hid_state_t st;
    badge_hid_take_state(&st, true, true);
    float ahead = axis(GO_W | GO_UP, GO_S | GO_DOWN), right = axis(GO_D, GO_A), up = axis(GO_SPACE, GO_Z), turn = axis(GO_RIGHT, GO_LEFT), look = axis(GO_E, GO_Q);
    bool  used = go != 0;
    if (st.mouse_seen) {
        if (mouse && (st.mouse_x != mx || st.mouse_y != my)) story_fly_look((st.mouse_x - mx) * 0.0022f, (st.mouse_y - my) * -0.0022f), used = true;
        mouse = true, mx = st.mouse_x, my = st.mouse_y;
        ahead += (float)st.mouse.buttons.button1 - (float)st.mouse.buttons.button2;
        if (st.mouse_pressed & 1 && story_at_arcade()) arcade_start();  // a click on the arcade machine
        else if (st.mouse_pressed & 1 && story_at_cat()) story_pet(ms);
    }
    if (st.gamepad_seen && st.gamepad.valid) {
        const gamepad_report_t* g = &st.gamepad;
        const float lx = stick(g->lx), ly = stick(g->ly), rx = stick(g->rx), ry = stick(g->ry);
        const float climb = (g->rt > 30 ? g->rt / 255.0f : (float)(g->buttons.r1 || g->buttons.r2)) - (g->lt > 30 ? g->lt / 255.0f : (float)(g->buttons.l1 || g->buttons.l2));
        ahead -= ly, right += lx, turn += rx, look -= ry, up += climb;
        ahead += (float)g->dpad_up - (float)g->dpad_down, turn += (float)g->dpad_right - (float)g->dpad_left;
        used |= lx != 0 || ly != 0 || rx != 0 || ry != 0 || climb != 0 || g->buttons.val != 0;
        gamepad_report_t was = {0};
        was.buttons.val = pad_was, pad_was = g->buttons.val;
        *land = g->buttons.start && !was.buttons.start;
        if (g->buttons.a && !was.buttons.a && story_at_arcade()) arcade_start();
        else if (g->buttons.a && !was.buttons.a && story_at_cat()) story_pet(ms);
        if (g->buttons.b && !was.buttons.b) story_key(ms, 'b');  // a cork
    }
#define ONE(v) ((v) < -1 ? -1 : (v) > 1 ? 1 : (v))
    story_fly_move(ms, ONE(ahead), ONE(right), ONE(up), ONE(turn), ONE(look));
    return used;
}

// ---- The arcade machine's game (src/arcade.h): the keys of the flight, the
// gamepad's d-pad, stick and A. Start or B: back to the flight
static int      typed;    // a key typed since the last picture, for the three letters
static uint32_t game_ms;  // the last picture's time, 0: the first
static bool     game_step(uint32_t ms) {
    static badge_hid_state_t st;
    badge_hid_take_state(&st, true, true);
    const bool letters = !arcade_typing();  // then W, A, S, D and space are letters, not buttons
    unsigned   held    = (go & GO_LEFT || (letters && go & GO_A) ? ARC_LEFT : 0) | (go & GO_RIGHT || (letters && go & GO_D) ? ARC_RIGHT : 0) |
                    (go & GO_UP || (letters && go & GO_W) ? ARC_UP : 0) | (go & GO_DOWN || (letters && go & GO_S) ? ARC_DOWN : 0) | (letters && go & GO_SPACE ? ARC_JUMP : 0);
    bool used = go != 0 || typed != 0;
    if (st.mouse_seen) mx = st.mouse_x, my = st.mouse_y;  // the mouse does not play: the flight's view stays where it was
    if (st.gamepad_seen && st.gamepad.valid) {
        const gamepad_report_t* g   = &st.gamepad;
        gamepad_report_t        was = {0};
        was.buttons.val = pad_was, pad_was = g->buttons.val;
        held |= (g->buttons.left ? ARC_LEFT : 0) | (g->buttons.right ? ARC_RIGHT : 0) | (g->buttons.up ? ARC_UP : 0) | (g->buttons.down ? ARC_DOWN : 0) | (g->buttons.a ? ARC_JUMP : 0);
        used |= g->buttons.val != 0;
        if ((g->buttons.start && !was.buttons.start) || (g->buttons.b && !was.buttons.b)) arcade_stop();
    }
    arcade_input(held, typed);
    arcade_step(game_ms ? (ms - game_ms) / 1000.0f : 0);
    typed = 0, game_ms = ms;
    return used;
}

// For a moment after a volume key: how loud it is, at the top of the picture
static void show_volume(uint16_t* pic, int percent) {
    int  w, h;
    char s[24];
    story_size(pic, &w, &h);
    snprintf(s, sizeof(s), "Volume %d%%", percent);
    const int tall = font_small.height, wide = 112, x0 = (w - wide) / 2, full = wide - 12;
    for (int y = 2; y < tall + 12; y++)
        for (int x = x0; x < x0 + wide; x++) pic[y * w + x] = 0x0843;
    text_draw_into(pic, w, h, &font_small, s, (w - text_width(&font_small, s)) / 2, 4, 0xFFBB, 256);
    for (int y = tall + 5; y < tall + 9; y++)
        for (int x = 0; x < full; x++) pic[y * w + x0 + 6 + x] = x < full * percent / 100 ? 0xFE67 : 0x39E9;
}

// The sound starts first, silent: on New Year's Eve the Wi-Fi takes so much
// internal RAM that it could not start after it. The music comes in later,
// from `from_ms` on: decoded and thrown away up to there
static volatile bool music_ready;
static void          music_task(void* arg);
static void          fill_or_silence(int16_t* samples, int frames) {
    if (music_ready) music_fill(samples, frames);
    else memset(samples, 0, (size_t)frames * 4);
    const int64_t t0 = esp_timer_get_time();
    sfx_mix(samples, frames);  // the effects over it (src/sfx.c)
    const uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
    sfx_us += us, sfx_frames += (uint32_t)frames, sfx_second_us += us, sfx_second_frames += (uint32_t)frames;
    if (sfx_second_frames >= TPK_AUDIO_SAMPLE_RATE) {
        if (sfx_second_us > sfx_worst_us) sfx_worst_us = sfx_second_us;
        sfx_second_us = sfx_second_frames = 0;
    }
}
static void begin_sound(void) {
    if (sfx_init(TPK_AUDIO_SAMPLE_RATE) != 0) ESP_LOGW(TAG, "No sound effects: no memory");
    if (// stacks of the slow tasks in PSRAM: internal RAM is for the USB host, which the first flight starts
    xTaskCreatePinnedToCoreWithCaps(music_task, "music", 4096, NULL, 4, NULL, 0, MALLOC_CAP_SPIRAM) == pdPASS && tpk_audio_start(fill_or_silence) == ESP_OK) {
        audio_on = true;
        tpk_audio_set_volume(launcher_volume());
    } else {
        ESP_LOGW(TAG, "No sound");
    }
}
static double film_start_s;  // New Year's Eve: when the film starts by the wall clock (seconds since 1970); 0 not
static double wall_s(void);
static void   start_music(uint32_t from_ms) {
    static bool open;
    if (open) return;
    open = true;
    const int64_t opened_us = esp_timer_get_time();
    if (!music_open(in_data_dir("music.wav"), TPK_AUDIO_SAMPLE_RATE)) {
        ESP_LOGW(TAG, "No music: %s", music_error());
        return;
    }
    const uint32_t length = music_length_ms(), loops = length ? from_ms / length : 0;  // a late start: the song loops, so less than once round
    const uint32_t open_ms = (uint32_t)((esp_timer_get_time() - opened_us) / 1000);
    static int16_t* skip;  // in PSRAM: internal RAM is for the USB host
    if (!skip) skip = heap_caps_malloc(2 * 1024 * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!skip) return;
    for (;;) {  // the reader task waits for music_ready: this is the only reader now
        // New Year's Eve: where the film is by the wall clock now, after the open and the skip so far, the same on every badge
        if (film_start_s > 0) from_ms = (uint32_t)((wall_s() - film_start_s) * 1000);
        const int64_t to = (int64_t)from_ms - (int64_t)loops * length;
        while (music_pump()) {
        }
        if ((int64_t)music_ms() >= to) break;
        music_fill(skip, 1024);
        tpk_crashlog_progress();  // up to a song's length of decoding: not a stall
    }
    music_ready = true;
    ESP_LOGI(TAG, "Music: %lu ms from %lu ms (%lu), opened in %lu ms, ready after %lu ms, %s", (unsigned long)length, (unsigned long)from_ms, (unsigned long)music_ms(),
             (unsigned long)open_ms, (unsigned long)((esp_timer_get_time() - opened_us) / 1000), audio_on ? "playing" : "no sound");
}

static char log[96], old[96];  // the log on the card: its name, and the one before
#define SYNCED 0x4E594530u   // "NYE0": the time was fetched, at synced_at
static RTC_NOINIT_ATTR uint32_t synced_magic, synced_at;
static RTC_NOINIT_ATTR double   test_midnight;  // nye.txt's, through the restart

// ---- New Year's Eve
static double wall_s(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec + tv.tv_usec / 1e6;
}
// The coming 1 January, 00:00 in the launcher's time zone; Wageningen's when it has none
static double next_midnight(double now) {
    nvs_handle_t h;
    char         tz[64] = "CET-1CEST,M3.5.0,M10.5.0/3";
    size_t       n      = sizeof(tz);
    if (nvs_open("system", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_str(h, "tz", tz, &n) != ESP_OK) strcpy(tz, "CET-1CEST,M3.5.0,M10.5.0/3");
        nvs_close(h);
    }
    setenv("TZ", tz, 1), tzset();
    const time_t t = (time_t)now;
    struct tm    lt;
    localtime_r(&t, &lt);
    struct tm m = {.tm_year = lt.tm_year + (lt.tm_mon == 11 ? 1 : 0), .tm_mday = 1, .tm_isdst = -1};
    return (double)mktime(&m);
}
// The clock to the millisecond, from the internet: the badge's own clock keeps
// whole seconds only. The radio goes off again after
static void exact_time(void) {
    tpk_crashlog_pause(true);
    bsp_power_set_radio_state(BSP_POWER_RADIO_STATE_APPLICATION);
    if (wifi_remote_initialize() == ESP_OK && wifi_connection_init_stack() == ESP_OK && wifi_connect_try_all() == ESP_OK) {
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        if (esp_netif_sntp_init(&config) == ESP_OK && esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) == ESP_OK) {
            bsp_rtc_set_time((uint32_t)time(NULL));
            ESP_LOGI(TAG, "The time from the internet: %.3f", wall_s());
        } else {
            ESP_LOGW(TAG, "No time from the internet: the badge's own clock");
        }
        esp_netif_sntp_deinit();
        wifi_connection_disconnect();
        esp_wifi_stop();
        wifi_connection_deinit_driver();  // its RAM back
    } else {
        ESP_LOGW(TAG, "No Wi-Fi: the badge's own clock");
    }
    bsp_power_set_radio_state(BSP_POWER_RADIO_STATE_OFF);
    ESP_LOGI(TAG, "After the Wi-Fi: internal %u free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    tpk_crashlog_pause(false);
}

// The music's reader: keeps the ring of file blocks full, from the card
static void music_task(void* arg) {
    (void)arg;
    for (;;) {
        if (!music_ready || !music_pump()) vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// The story's clock: the music's when there is music, the timer otherwise
static uint32_t show_ms(int64_t start_us) {
    if (audio_on && music_length_ms() > 0) return music_ms();
    return (uint32_t)((esp_timer_get_time() - start_us) / 1000);
}

#ifndef NURDNEW_RELEASE
// What src/meter.h booked over n frames, a frame
static void probe_meter(int n) {
    for (int c = 0; c < 2; c++)
        for (int i = 1; i < M_COUNT; i++) {
            const meter_t* m = meter_of(c, i);
            if (m->cycles / 1000 == 0) continue;
            ESP_LOGI(TAG, "METER c%d %-15s %6.2f ms, %5lu k instructions, %6lu lines from L2, %6lu from PSRAM, %5lu of code", c, meter_name[i],
                     meter_us(m->cycles) / 1000.0f / n, (unsigned long)(m->instructions / 1000 / n), (unsigned long)(m->l1 / n),
                     (unsigned long)(m->l2 / n), (unsigned long)(m->code / n));
        }
}

// Where the time of a frame goes: 120 moments from all of the story,
// rendering only: as it will be shown, all large (400x240), all small (320x192)
static void probe(uint16_t* pic) {
    const uint32_t step = (story_length_ms() - 4000) / 120;
    for (unsigned r = 0; r < 3; r++) {
        const char* name = (const char* const[]){"as shown", "large", "small"}[r];
        story_set_size((int)r);
        meter_deep = 1;
        meter_reset();
        uint64_t  total = 0, setup = 0, b0 = 0, b1 = 0, pixels = 0, tris = 0, rs[2][9] = {{0}};
        uint32_t  worst = 0;
        const int n     = 120;
        uint8_t   times[120];
        for (int i = 0; i < n; i++) {
            const int64_t t0 = esp_timer_get_time();
            story_render(pic, 2000u + (uint32_t)i * step);
            const uint32_t us = (uint32_t)(esp_timer_get_time() - t0);
            total += us;
            times[i] = (uint8_t)(us > 255000 ? 255 : us / 1000);
            if (us > worst) worst = us;
            // shown, so the panel is not black during the probe (not timed)
            if ((i & 3) == 3) {
                tpk_display_present(pic);
                tpk_display_present_wait();
            }
            setup += story_setup_us();
            b0 += stage_core_us(0);
            b1 += stage_core_us(1);
            for (int c = 0; c < 2; c++) {
                const render_stats_t q = stage_stats(c);
                rs[c][0] += q.vert_us, rs[c][1] += q.tri_us, rs[c][2] += q.bin_us, rs[c][3] += q.bg_us;
                rs[c][4] += q.raster_us, rs[c][5] += q.part_us, rs[c][6] += q.copy_us, rs[c][7] += q.verts;
                rs[c][8] += q.tris;
            }
            pixels += stage_pixels();
            tris += stage_triangles();
            if ((i & 15) == 15) vTaskDelay(1);
            tpk_crashlog_progress();
        }
        ESP_LOGI(TAG, "PROBE %-9s render %.2f ms (worst %.2f): set-up %.2f, core 0 %.2f, core 1 %.2f; %llu pixels, %llu triangles a frame", name,
                 total / 1000.0f / n, worst / 1000.0f, setup / 1000.0f / n, b0 / 1000.0f / n, b1 / 1000.0f / n, (unsigned long long)(pixels / n),
                 (unsigned long long)(tris / n));
        for (int c = 0; c < 2; c++)
            ESP_LOGI(TAG,
                     "PROBE   core %d: vertices %.2f ms, triangles %.2f, bins %.2f | sky %.2f, raster %.2f, "
                     "particles %.2f, copy %.2f | %llu vertices, %llu triangles set up",
                     c, rs[c][0] / 1000.0f / n, rs[c][1] / 1000.0f / n, rs[c][2] / 1000.0f / n, rs[c][3] / 1000.0f / n, rs[c][4] / 1000.0f / n,
                     rs[c][5] / 1000.0f / n, rs[c][6] / 1000.0f / n, (unsigned long long)(rs[c][7] / n), (unsigned long long)(rs[c][8] / n));
        char line[16 * 4 + 1];
        for (int i = 0; i < n; i += 15) {
            char* s = line;
            for (int j = i; j < i + 15; j++) s += sprintf(s, "%4d", times[j]);
            ESP_LOGI(TAG, "PROBE ms from %3lu s: %s", (unsigned long)((2000u + (uint32_t)i * step) / 1000), line);
        }
        probe_meter(n);
        tpk_sdlog_flush();
    }
    story_set_size(STORY_AS_PLANNED);
}
#endif

void app_main(void) {
    const bool crashed = tpk_crashlog_pending();
#if !CONFIG_TPK_CRASHLOG
    if (tpk_crashlog_previous_reset_crashed()) {
        bsp_device_restart_to_launcher();
    }
#endif

    esp_err_t res = nvs_flash_init();
    if (res == ESP_ERR_NVS_NO_FREE_PAGES || res == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    const bsp_configuration_t bsp_configuration = {
        .display =
            {
                .requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB,
                .num_fbs                = 2,
            },
    };
    res = bsp_device_initialize(&bsp_configuration);
    if (res != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize the BSP: %s", esp_err_to_name(res));
        return;
    }

    const bool have_card = mount_sd_card() == ESP_OK;
    if (have_card) {
        struct stat st;
        if (stat(APP_FILES "/set.bin", &st) == 0) data_dir = APP_FILES;
        else mkdir(OWN_FILES, 0777);
        strcpy(log, in_data_dir("log.txt")), strcpy(old, in_data_dir("log.old.txt"));
        tpk_sdlog_start(log, old);
        arcade_scores_file(in_data_dir("arcade.txt"));  // the arcade machine's best five
    }

    const esp_app_desc_t* app = esp_app_get_description();
    char                  elf[17];
    esp_app_get_elf_sha256(elf, sizeof(elf));
    ESP_LOGI(TAG, "NURD AND NEW 2026 %s, ELF %s, %dx%d, main on core %d", app->version, elf, DEMO_W, DEMO_H, xPortGetCoreID());

    tpk_crashlog_report();
    tpk_crashlog_report_stall();
    tpk_sdlog_flush();
    if (crashed) {
        tpk_sdlog_stop();
        bsp_device_restart_to_launcher();
        return;
    }
    tpk_crashlog_watch();

    for (int i = 0; i < 3; i++) {
        pictures[i] = tpk_display_alloc_buffer(DEMO_W, DEMO_H);
        if (pictures[i] == NULL) {
            ESP_LOGE(TAG, "No memory for the pictures");
            leave();
        }
    }
    if (tpk_display_init(DEMO_W, DEMO_H) != ESP_OK) {
        ESP_LOGE(TAG, "The display did not start");
        leave();
    }
    // Start the present task now, while there is internal RAM for its
    // stack: the renderer's tiles take it at the first frame, and without
    // the task every present runs on the render thread
    fill(pictures[0], 0);
    tpk_display_present_async(pictures[0]);
    tpk_display_present_wait();

    // The words' pictures go where the PPA reads: before the first of them
    const bool overlay = ppa_overlay_init(560 * 208 * 4);
    if (overlay) tpk_display_set_overlay(ppa_overlay_draw, NULL);
    loading_overlay = overlay;
    // New Year's Eve: from half an hour before midnight on, the film's countdown
    // ends at the real midnight. Then the music waits for the film. First of
    // all: the Wi-Fi needs internal RAM that the renderer and the sound take later
    double midnight = 0;
    int    new_year = 0;
    {
        const double now = wall_s();
        midnight         = next_midnight(now);
        uint32_t left, t;
#ifndef NURDNEW_RELEASE
        FILE* f = fopen(in_data_dir("nye.txt"), "r");  // a test: midnight is this many seconds away, or "@1798758000": at that unix time
        if (f != NULL) {
            char in[24] = "";
            if (fscanf(f, "%23s", in) == 1) midnight = test_midnight = in[0] == '@' ? strtod(in + 1, NULL) : now + atoi(in);
            fclose(f);
            remove(in_data_dir("nye.txt"));
        }
#endif
#ifndef NURDNEW_RELEASE
        if (synced_magic == SYNCED && test_midnight > now - 3600 && test_midnight < now + 1800) midnight = test_midnight;  // also one just past: the party
#endif
        ESP_LOGI(TAG, "The clock: %.3f; the restart mark %s", now, synced_magic == SYNCED ? "is there" : "is not there");
        new_year = story_new_year(now, midnight, 1800, &left, &t);
        if (new_year) {
            if (synced_magic != SYNCED || now - synced_at > 3600 || now < synced_at) {
                // the Wi-Fi keeps internal RAM that the sound needs: fetch the time, then
                // start again without it. The clock goes on through a restart
                exact_time();
                synced_magic = SYNCED, synced_at = (uint32_t)wall_s();
                ESP_LOGI(TAG, "Starting again, without the Wi-Fi");
                tpk_sdlog_flush(), tpk_sdlog_stop();
                esp_restart();
            }
            ESP_LOGI(TAG, "The time was fetched %.0f s ago, before the restart", now - synced_at);
            ESP_LOGI(TAG, "New Year's Eve: midnight in %.1f s", midnight - wall_s());
            film_start_s = midnight - story_midnight_s();
        }
    }
    // The date, for the card: what the clock says, or nothing when it was never set
    bsp_rtc_update_time();
    story_set_now((int64_t)time(NULL), 1);
    // No data: a red screen for 3 s and a line in the log
    if (!have_card || !load_story()) {
        ESP_LOGE(TAG, "No story: %s", have_card ? story_error() : "no SD card");
        fill(pictures[0], 0xF800);
        tpk_display_present(pictures[0]);
        tpk_sdlog_flush();
        vTaskDelay(pdMS_TO_TICKS(3000));
        leave();
    }
    meter_start();
    stage_set_clock(clock_us);
    story_set_clock(clock_us);
    if (worker_init()) {
        stage_set_worker(worker_start, worker_join);
    } else {
        ESP_LOGW(TAG, "No render task on core 1: one core draws");
    }
    begin_sound();
    if (!new_year) start_music(0);
    ESP_LOGI(TAG, "Story: %lu ms", (unsigned long)story_length_ms());

    // Autorun: "show" for `run_s` seconds, or "probe"
    unsigned run_s = 0;
    bool     auto_fly = false;  // autorun "fly": take off at once and steer by itself
    bool     auto_tour = false, timed = false;  // autorun "tour"
    uint32_t cork_ms = 0;       // its last cork
#ifndef NURDNEW_RELEASE
    char what[32];
    if (autorun_read(what, sizeof(what), &run_s)) {
        if (audio_on) tpk_audio_set_volume(15);  // unattended runs: the rule for a shared badge
        if (strcmp(what, "probe") == 0) {
            probe(pictures[0]);
            ESP_LOGI(TAG, "AUTORUN done");
            leave();
        } else if (strcmp(what, "fly") == 0) {
            auto_fly = true;
        } else if (strcmp(what, "tour") == 0) {
            auto_tour = timed = true, run_s = 10;  // after its last step: each step has figures of its own
        } else if (strcmp(what, "show") != 0) {
            ESP_LOGW(TAG, "AUTORUN: unknown '%s'", what);
            run_s = 0;
        }
    }
#endif

    QueueHandle_t input = NULL;
    bsp_input_get_queue(&input);
    ESP_LOGI(TAG, "Internal %u free, PSRAM %u free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    tpk_sdlog_flush();

    leds_on = true, leds_ms = 1;
    if (xTaskCreatePinnedToCoreWithCaps(leds_task, "leds", 3072, NULL, 2, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS) leds_on = false, leds_ms = 0;

    phase_t       phase;
    const int64_t start_us = esp_timer_get_time();
    uint32_t      now_ms = 0, encore_ms = 0, key_ms = 0;  // the encore runs on its own clock, from encore_ms on
    int64_t       encore_us = 0, volume_us = 0, steered_us = 0;
    // New Year's Eve at the last picture, flying or not: 1 the clock waits, 2 the film, 3 the party; its seconds to midnight, the film's ms
    int      nye_was = 0;
    uint32_t nye_left = 0, nye_ms = 0;
    bool     fly_ended = false;  // the flight took off from the encore: it lands there, not in a film that is over
    phase_begin(&phase);
    unsigned frame = 0;

    for (;;) {
        bsp_input_event_t event;
        bool              land = false;  // F, the gamepad's Start, or New Year's countdown: out of the flight
        const float       mid_s = story_midnight_s();
        // New Year's Eve: the clock waits for no key but Esc and the volume; no take-off from 30 s before the film to 10 s after midnight
        const bool clock_waits = nye_was == 1, no_fly = (nye_was == 1 && nye_left <= mid_s + 30) || (nye_was == 2 && nye_ms < (uint32_t)((mid_s + 10) * 1000));
        while (input != NULL && xQueueReceive(input, &event, 0) == pdTRUE) {
            if (event.type == INPUT_EVENT_TYPE_ACTION && event.args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON &&
                event.args_action.state) {
                phase_end(&phase);
                leave();
            }
            if (audio_on && event.type == INPUT_EVENT_TYPE_NAVIGATION && event.args_navigation.state &&
                (event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP ||
                 event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN)) {
                const bool up = event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP;
                int        v  = tpk_audio_get_volume() + (up ? 10 : -10);
                v             = v < 0 ? 0 : v > 100 ? 100 : v;
                tpk_audio_set_volume(v);
                volume_us = esp_timer_get_time();
                ESP_LOGI(TAG, "Volume %d", v);
            }
            if (event.type == INPUT_EVENT_TYPE_NAVIGATION && event.args_navigation.state &&
                event.args_navigation.key == BSP_INPUT_NAVIGATION_KEY_ESC) {
                if (arcade_active()) {
                    arcade_stop();  // back to the flight, at the machine
                    continue;
                }
                phase_end(&phase);
                leave();
            }
            if (event.type == INPUT_EVENT_TYPE_KEYBOARD && arcade_typing() && event.args_keyboard.ascii > 0) {
                const int c = event.args_keyboard.ascii;
                typed       = c == '\n' || c == '\r' ? 13 : c == 127 || c == '\b' ? 8 : c;
            }
            if (event.type == INPUT_EVENT_TYPE_SCANCODE && !clock_waits) {
                const unsigned code = event.args_scancode.scancode;
                if (code == BSP_INPUT_SCANCODE_F && arcade_active()) {
                    if (!arcade_typing()) arcade_stop();  // an F among the three letters is a letter
                } else if (code == BSP_INPUT_SCANCODE_E && story_at_arcade()) {
                    arcade_start(), game_ms = 0, steered_us = esp_timer_get_time();
                    ESP_LOGI(TAG, "Plays the arcade machine");
                } else if (code == BSP_INPUT_SCANCODE_E && story_at_cat()) {
                    story_pet((uint32_t)(esp_timer_get_time() / 1000)), steered_us = esp_timer_get_time();
                } else if (code == BSP_INPUT_SCANCODE_T && now_ms > 0 && !arcade_active() && (story_flying() || (!no_fly && !encore_us && nye_was < 3 && now_ms < story_card_ms()))) {
                    const uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);  // the tour of the effects, from the film too
                    if (!story_flying()) fly_ended = false, story_fly(1, ms);
                    story_tour(ms);
                    go = 0, steered_us = esp_timer_get_time();
                    ESP_LOGI(TAG, "Tour: step %d", story_touring());
                } else if (code == BSP_INPUT_SCANCODE_F && now_ms > 0 && story_flying()) {
                    land = true;
                } else if (code == BSP_INPUT_SCANCODE_F && now_ms > 0 && !no_fly) {
                    fly_ended = encore_us != 0;
                    story_fly(1, (uint32_t)(esp_timer_get_time() / 1000));
                    go = 0, encore_us = 0, steered_us = esp_timer_get_time();
                    ESP_LOGI(TAG, "Takes off");
                } else fly_key(code);
            }
            if (event.type != INPUT_EVENT_TYPE_KEYBOARD || clock_waits) {
            } else if (story_flying() && ((event.args_keyboard.ascii | 32) == 'c' || (event.args_keyboard.ascii | 32) == 'b')) {
                story_key((uint32_t)(esp_timer_get_time() / 1000), event.args_keyboard.ascii | 32);  // the churn (C for carbid) or a cork (B): on the flight's clock
            } else if (nye_was >= 2) {  // New Year's film or party: a rocket or the churn, but no encore and no minute without a key
                if (event.args_keyboard.ascii > 0 && !story_flying() && (event.args_keyboard.ascii | 32) != 'f') story_key(now_ms, event.args_keyboard.ascii);
            } else if (event.type == INPUT_EVENT_TYPE_KEYBOARD && event.args_keyboard.ascii > 0 && now_ms > 0 && !story_flying() && (event.args_keyboard.ascii | 32) != 'f' &&
                story_key(now_ms, event.args_keyboard.ascii)) {
                if (encore_us == 0) {
                    encore_us = esp_timer_get_time(), encore_ms = now_ms;
                    ESP_LOGI(TAG, "Encore at %lu ms", (unsigned long)now_ms);
                }
                key_ms = now_ms;
            }
        }
        tpk_crashlog_progress();
        if (auto_fly && now_ms > 0) {  // the test of the take-off: ahead and to the right, as a hand on the keys would
            auto_fly = false;
            story_fly(1, (uint32_t)(esp_timer_get_time() / 1000));
            go = GO_W | GO_RIGHT, encore_us = 0, steered_us = esp_timer_get_time();
            ESP_LOGI(TAG, "Takes off (autorun)");
            cork_ms = (uint32_t)(esp_timer_get_time() / 1000);
        }
        if (auto_tour && now_ms > 0) {
            auto_tour = false;
            const uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
            story_fly(1, ms), story_tour(ms), steered_us = esp_timer_get_time();
        }
        static int step_was;
        if (timed && story_touring() != step_was) {
            step_was = story_touring();
            phase_end(&phase);
            phase_begin(&phase);
            ESP_LOGI(TAG, "Tour: step %d", step_was);
        }
        if (cork_ms && story_flying() && (uint32_t)(esp_timer_get_time() / 1000) - cork_ms > 1000) {  // and a cork every second
            cork_ms = (uint32_t)(esp_timer_get_time() / 1000);
            story_key(cork_ms, 'b');
        }

        if (run_s && esp_timer_get_time() - phase.start_us >= (int64_t)run_s * 1000000) {
            phase_end(&phase);
            ESP_LOGI(TAG, "AUTORUN done");
            leave();
        }

        uint16_t* pic = NULL;
        for (int i = 0; i < 3 && pic == NULL; i++) {
            uint16_t* candidate = pictures[(frame + i) % 3];
            if (!tpk_display_picture_busy(candidate)) {
                pic = candidate;
            }
        }
        if (pic == NULL) {
            tpk_display_present_wait();
            continue;
        }
        const int64_t  t0   = esp_timer_get_time();
        if (story_flying() && arcade_active()) {
            if (game_step((uint32_t)(t0 / 1000))) steered_us = t0;
            else if (t0 - steered_us > 300000000) phase_end(&phase), leave();  // nobody plays for five minutes
        } else if (story_flying()) {
            bool pad_land = false;
            game_ms = 0;
            if (fly_step((uint32_t)(t0 / 1000), &pad_land) || arcade_active()) steered_us = t0;  // a click or A at the machine plays
            if (pad_land) land = true;
            else if (t0 - steered_us > 300000000) phase_end(&phase), leave();  // five minutes and nobody steers
        }
        // New Year's Eve, flying or not: where the wall clock stands
        uint32_t     ny_left = 0, ny_ms = 0;
        const double wall = new_year ? wall_s() : 0;
        nye_was = new_year ? story_new_year(wall, midnight, 1e9, &ny_left, &ny_ms) : 0;
        nye_left = ny_left, nye_ms = nye_was >= 2 ? ny_ms : 0;
        if (story_flying() && nye_was == 2 && ny_ms > (uint32_t)((mid_s - 14) * 1000) && ny_ms < (uint32_t)((mid_s + 10) * 1000)) land = true;  // the countdown (T_COUNT - 5 s): down to see it
        // the story ends in black by itself; leave before the music would start over
        const uint32_t music = audio_on ? music_length_ms() : 0, total = music > 0 && music < story_length_ms() ? music : story_length_ms();
        if (land && story_flying()) {
            story_fly(0, 0);
            go = 0, steered_us = t0;
            if (!nye_was && (fly_ended || show_ms(start_us) + 40 >= total)) {  // after the film or from the encore: back into the encore, with a rocket
                encore_us = t0, encore_ms = key_ms = story_card_ms() + 2000;
                story_key(encore_ms, ' ');
            }
            ESP_LOGI(TAG, "Lands%s", encore_us ? " in the encore" : "");
        }
        const int ny = !story_flying() && !encore_us ? nye_was : 0;
        if (ny == 1) {
            story_wait_ms((uint32_t)((midnight - wall) * 1000)), ny_ms = (uint32_t)(t0 / 1000);
        } else if (ny) {
            story_wait_ms(0);
            start_music(ny_ms);  // once
            if (ny == 3) story_party(story_length_ms());  // the first call counts: the film's end on the wall clock, the same on every badge
        }
        const uint32_t t_ms = now_ms = ny ? ny_ms : story_flying() ? (uint32_t)(t0 / 1000) : encore_us ? encore_ms + (uint32_t)((t0 - encore_us) / 1000) : show_ms(start_us);
        if (story_flying() || ny) {
        } else if (!encore_us && t_ms + 40 >= total) {  // the film's end without a key: the party, ended by the encore's minute without a key
            story_party(t_ms);
            encore_us = t0, encore_ms = key_ms = t_ms;
            ESP_LOGI(TAG, "The film ended after %lu ms: a minute of party", (unsigned long)t_ms);
        } else if (encore_us && t_ms - key_ms > 60000) {  // the encore: a minute without a key
            ESP_LOGI(TAG, "The story ended after %lu ms", (unsigned long)t_ms);
            phase_end(&phase);
            leave();
        }
        story_render(pic, t_ms);
        story_leds(t_ms, leds_rgb);
        leds_keys = story_keylight(leds_rgb);
        if (volume_us && t0 - volume_us < 1500000) show_volume(pic, tpk_audio_get_volume());
        ov_frame_t* ov = ppa_overlay_frame(pic);
        if (ov != NULL) {
            ov->count = 0;
            story_overlay(ov, t_ms);
        }
        const uint32_t render_us = (uint32_t)(esp_timer_get_time() - t0);
        tpk_display_present_async(pic);
        phase_frame(&phase, render_us, t_ms);
        frame++;
        if (frame == 1) {
            ESP_LOGI(TAG, "After the first frame: PSRAM %u free", (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
            ESP_LOGI(TAG, "After the first frame: internal %u free, largest block %u",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        }
        if ((frame & 63) == 0) {
            vTaskDelay(1);  // let the idle task and the log writer run
        }
    }
}
