// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Bitmap text. The glyphs are Jersey 10 (The Soft Type Project Authors) and
// Barlow Semi Condensed SemiBold (The Barlow Project Authors), both SIL Open
// Font License 1.1, LICENSES/OFL-1.1.txt, rendered by tools/font2c.py.

#include "text.h"

#include <stdlib.h>
#include <string.h>

#include "demo.h"
#include "font_pixel.h"
#include "font_small.h"
#include "font_small_hi.h"

#define PIXEL_FONT(cell) \
    {font_pixel_data_alpha, font_pixel_data_glyphs, FONT_PIXEL_DATA_HEIGHT, FONT_PIXEL_DATA_ASCENT, cell, 0}

const text_font_t font_big     = PIXEL_FONT(3);
const text_font_t font_mid_hi  = PIXEL_FONT(4);
const text_font_t font_big_hi  = PIXEL_FONT(8);
// Digits only: ten rows, without those for accents and tails
const text_font_t font_huge_hi = {font_pixel_data_alpha, font_pixel_data_glyphs, 10, 10, 24,
                                  FONT_PIXEL_DATA_ASCENT - 10};

const text_font_t font_small    = {font_small_data_alpha, font_small_data_glyphs, FONT_SMALL_DATA_HEIGHT,
                                   FONT_SMALL_DATA_ASCENT, 1, 0};
const text_font_t font_small_hi = {font_small_hi_data_alpha, font_small_hi_data_glyphs,
                                   FONT_SMALL_HI_DATA_HEIGHT, FONT_SMALL_HI_DATA_ASCENT, 1, 0};

// The characters after 126, in the order of the fonts' tables: EXTRA in
// tools/font2c.py, sorted
static const uint16_t text_extra[] = {0xE1, 0xE9, 0xEB, 0xEF, 0xF3, 0xF6, 0xFC, 0x2013, 0x2019, 0x2022};
#define EXTRAS ((int)(sizeof(text_extra) / sizeof(text_extra[0])))
_Static_assert(sizeof(font_pixel_data_glyphs) == (95 + EXTRAS) * sizeof(text_glyph_t), "EXTRA in tools/font2c.py");
_Static_assert(sizeof(font_small_data_glyphs) == (95 + EXTRAS) * sizeof(text_glyph_t), "EXTRA in tools/font2c.py");
_Static_assert(sizeof(font_small_hi_data_glyphs) == (95 + EXTRAS) * sizeof(text_glyph_t), "EXTRA in tools/font2c.py");

// A small sine table: 64 steps, -64..64
static const int8_t wave_table[64] = {
    0,   6,   12,  19,  24,  30,  36,  41,  45,  49,  53,  56,  59,  61,  63,  64,  64,  64,  63,  61,  59, 56,
    53,  49,  45,  41,  36,  30,  24,  19,  12,  6,   0,   -6,  -12, -19, -24, -30, -36, -41, -45, -49, -53, -56,
    -59, -61, -63, -64, -64, -64, -63, -61, -59, -56, -53, -49, -45, -41, -36, -30, -24, -19, -12, -6,
};

const text_glyph_t* text_next(const text_font_t* font, const char** s) {
    const unsigned char* p = (const unsigned char*)*s;
    unsigned             c = *p++;
    if (c >= 0xC0) {  // the first byte of two to four: as many bytes more as it says
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        c &= 0x3Fu >> more;
        for (; more > 0 && (*p & 0xC0) == 0x80; more--) c = c << 6 | (*p++ & 0x3F);
    }
    *s = (const char*)p;
    if (c >= 32 && c < 127) return &font->glyphs[c - 32];
    for (int i = 0; i < EXTRAS; i++)
        if (text_extra[i] == c) return &font->glyphs[95 + i];
    return NULL;
}

int text_width(const text_font_t* font, const char* s) {
    int w = 0;
    while (*s) {
        const text_glyph_t* g = text_next(font, &s);
        if (g != NULL) w += g->adv;
    }
    return w * font->cell;
}

static inline uint16_t blend(uint16_t dst, uint16_t src, unsigned a) {  // a: 0..32
    const unsigned d = (dst | (unsigned)dst << 16) & 0x07E0F81F;
    const unsigned s = (src | (unsigned)src << 16) & 0x07E0F81F;
    const unsigned r = (d + (((s - d) * a) >> 5)) & 0x07E0F81F;
    return (uint16_t)(r | r >> 16);
}

static void draw(uint16_t* fb, int fw, int fh, const text_font_t* font, const char* s, int x, int y,
                 uint16_t colour, int opacity, int wave, uint32_t t_ms) {
    if (opacity <= 0) return;
    if (opacity > 256) opacity = 256;
    const int height = text_height(font);
    for (int i = 0; *s; i++) {
        const text_glyph_t* g = text_next(font, &s);
        if (g == NULL) continue;
        int gy = y;
        if (wave > 0) gy += wave * wave_table[(t_ms / 16 + i * 6) & 63] / 64;
        const int gx = x + g->xoff * font->cell, gw = g->w * font->cell;
        for (int row = 0; row < height; row++) {
            const int py = gy + row;
            if (py < 0 || py >= fh) continue;
            uint16_t* out = fb + py * fw;
            for (int col = 0; col < gw; col++) {
                const int px = gx + col;
                if (px < 0 || px >= fw) continue;
                const unsigned a = text_alpha(font, g, col, row);
                if (a == 0) continue;
                const unsigned al = (a * (unsigned)opacity) >> 11;  // 0..32
                out[px]           = blend(out[px], colour, al);
            }
        }
        x += g->adv * font->cell;
    }
}

void text_draw(uint16_t* fb, const text_font_t* font, const char* s, int x, int y, uint16_t colour,
               int opacity, int wave, uint32_t t_ms) {
    draw(fb, DEMO_W, DEMO_H, font, s, x, y, colour, opacity, wave, t_ms);
}

void text_draw_into(uint16_t* buf, int w, int h, const text_font_t* font, const char* s, int x, int y,
                    uint16_t colour, int opacity) {
    draw(buf, w, h, font, s, x, y, colour, opacity, 0, 0);
}

void text_draw_centred(uint16_t* fb, const text_font_t* font, const char* s, int x, int y, uint16_t colour,
                       int opacity, int wave, uint32_t t_ms) {
    const int left = x - text_width(font, s) / 2;
    text_draw(fb, font, s, left + 2, y + 2, 0x0000, opacity * 3 / 4, wave, t_ms);
    text_draw(fb, font, s, left, y, colour, opacity, wave, t_ms);
}

// One pass of the mean over 2r + 1 points along a line of n, `step` bytes
// between two points, from `in` to `out`, times gain / 16
static void mean(const uint8_t* in, uint8_t* out, int n, int step, int r, int gain) {
    unsigned       sum = 0;
    const unsigned k   = (unsigned)gain * 4096u / (unsigned)(2 * r + 1);
    for (int i = 0; i < r && i < n; i++) sum += in[i * step];
    for (int i = 0; i < n; i++) {
        if (i + r < n) sum += in[(i + r) * step];
        const unsigned v = (sum * k) >> 16;
        out[i * step]    = (uint8_t)(v > 255 ? 255 : v);
        if (i >= r) sum -= in[(i - r) * step];
    }
}

bool text_halo(const uint8_t* in, int w, int h, int r, uint8_t* out) {
    const int W = w + 2 * r, H = h + 2 * r, soft = r > 3 ? r / 2 : 1, grow = r - soft;
    uint8_t*  tmp = malloc((size_t)W * (size_t)H);
    if (tmp == NULL) return false;
    memset(out, 0, (size_t)W * (size_t)H);
    for (int y = 0; y < h; y++) memcpy(out + (y + r) * W + r, in + y * w, (size_t)w);
    // Grown: a mean made so much stronger that a corner of it is full
    for (int y = 0; y < H; y++) mean(out + y * W, tmp + y * W, W, 1, grow, 16 * (2 * grow + 1) / 2);
    for (int x = 0; x < W; x++) mean(tmp + x, out + x, H, W, grow, 16 * (2 * grow + 1) / 2);
    // Then softened
    for (int y = 0; y < H; y++) mean(out + y * W, tmp + y * W, W, 1, soft, 16);
    for (int x = 0; x < W; x++) mean(tmp + x, out + x, H, W, soft, 16);
    free(tmp);
    return true;
}
