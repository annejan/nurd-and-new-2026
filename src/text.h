// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Anti-aliased bitmap text on the RGB565 picture (fonts from tools/font2c.py).
// Strings are UTF-8: characters 32 to 126 and those of EXTRA in font2c.py
// (the "á" of "dáin"). A character that a font does not have is left out.

#pragma once

#include <stdbool.h>
#include <stdint.h>

// In the font's own cells: text_font_t.cell pixels each
typedef struct {
    uint32_t offset;  // into the font's alpha bytes
    uint8_t  w;
    int8_t   xoff;
    uint8_t  adv;
} text_glyph_t;

typedef struct {
    const uint8_t*      alpha;
    const text_glyph_t* glyphs;          // characters 32 to 126, then text_extra's
    int                 height, ascent;  // in cells: text_height() has the pixels
    int                 cell;            // pixels a cell: 1, or more for the pixel font
    int                 top;             // rows of the data above the line that are left out
} text_font_t;

// Two families. The pixel font (Jersey 10; big, mid, huge) is for the title,
// the countdown and headings: one set of cells at four sizes. The clear one
// (Barlow Semi Condensed; small) is for the song's words and the card.
extern const text_font_t font_big, font_small;        // for the 400x240 scene
extern const text_font_t font_big_hi, font_small_hi;  // for the 800x480 overlay
extern const text_font_t font_mid_hi;                 // capitals 40 high
extern const text_font_t font_huge_hi;                // the countdown: digits, 240 high, no room around them

// The line's height in pixels
static inline int text_height(const text_font_t* font) {
    return font->height * font->cell;
}

// The glyph of the next character of `*s`, which moves on; NULL when the font
// has none. Not at the end of the string.
const text_glyph_t* text_next(const text_font_t* font, const char** s);

// The alpha of pixel x, y of a glyph of g->w * font->cell by text_height()
static inline uint8_t text_alpha(const text_font_t* font, const text_glyph_t* g, int x, int y) {
    if (font->cell > 1) x /= font->cell, y /= font->cell;
    return font->alpha[g->offset + (uint32_t)(y + font->top) * g->w + (uint32_t)x];
}

int text_width(const text_font_t* font, const char* s);
// Draws `s` with its top left at x, y; `opacity` 0..256 scales the alpha.
// `wave` > 0 bobs each letter by up to that many pixels, phase from `t_ms`.
void text_draw(uint16_t* fb, const text_font_t* font, const char* s, int x, int y, uint16_t colour,
               int opacity, int wave, uint32_t t_ms);
// Into any RGB565 buffer of w x h (stride w), no wave.
void text_draw_into(uint16_t* buf, int w, int h, const text_font_t* font, const char* s, int x, int y,
                    uint16_t colour, int opacity);
// The same, centred on x, with a dark drop shadow.
void text_draw_centred(uint16_t* fb, const text_font_t* font, const char* s, int x, int y, uint16_t colour,
                       int opacity, int wave, uint32_t t_ms);

// A soft dark edge for words over any picture: `in` (w x h of alpha, rows of
// w) grown by about `r` pixels on all sides and blurred, into `out`, which is
// (w + 2r) x (h + 2r). An a8 image is kept column by column: give its h as w
// and its w as h. False when there is no memory.
bool text_halo(const uint8_t* in, int w, int h, int r, uint8_t* out);
