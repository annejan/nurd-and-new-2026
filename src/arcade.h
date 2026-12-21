// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The arcade machine's game, our own: a bottle runs along a road, jumps over
// crates (one or two high) and catches the caps. The machine plays it by
// itself on its screen (src/set.c, arcade_attract); in the flight one can
// play it, full screen (arcade_start).
//
// The game is a small simulation with a fixed step inside (60 a second): the
// same inputs give the same game. Three lives; a crate that hits costs one.
// The best five with three letters are kept in a small text file.

#pragma once

#include <stdint.h>

// The buttons that are down now: arcade_input's `held`
enum { ARC_LEFT = 1, ARC_RIGHT = 2, ARC_UP = 4, ARC_DOWN = 8, ARC_JUMP = 16 };

// The best five: read from `path` now (a bad or missing file: an empty list),
// and written there whole after a game that makes the list. NULL: none
void arcade_scores_file(const char* path);

void arcade_start(void);  // a new game, full screen
void arcade_stop(void);   // back to the flight
int  arcade_active(void);
// Once a picture, before arcade_step: the buttons that are down, and a key
// that was typed since the last call (a letter or a digit, 8 back, 13 enter; 0
// none). Typed keys count only while arcade_typing()
void arcade_input(unsigned held, int typed);
// 1 while three letters are typed after a game: give the keys' letters as
// `typed` then, and not W, A, S, D or space as buttons
int  arcade_typing(void);
void arcade_step(float dt);  // seconds since the last call
// The picture, DEMO_W x DEMO_H (src/demo.h), RGB565: the play field with the
// machine's colours round it, the score and the best on top
void arcade_draw(uint16_t* fb);
// The badge's six LEDs while it plays: a flash on a cap, red on a hit
void     arcade_leds(uint8_t rgb[6][3]);
// LED i of the six (0 to 5) near the machine while it plays itself, `ms` on any
// clock: its stripes' colours, a light that runs to and fro
void     arcade_glow(uint8_t rgb[3], int i, uint32_t ms);
uint32_t arcade_ms(void);  // since arcade_start
// What to say under it: 0 nothing, 1 how to play (before a run), 2 how to type
// the letters, 3 how to play again
int arcade_hint(void);

// For the machine's own screen in src/set.c: where the game's chunky pixels go.
// box() fills a rectangle (cut to the inside of a dark edge one wide) in one
// of the colours below; w x h with the edge
enum {
    ARC_SKY, ARC_HILL, ARC_STAR, ARC_GROUND, ARC_GROUND2, ARC_WOOD, ARC_WOOD_DARK, ARC_YELLOW, ARC_AMBER, ARC_WHITE, ARC_WHITE_DIM, ARC_NAVY,
    ARC_RED, ARC_CYAN, ARC_PINK, ARC_LIME, ARC_ORANGE, ARC_PURPLE, ARC_BLACK, ARC_COLOURS
};
typedef struct {
    void (*box)(void* to, int x, int y, int w, int h, int colour);
    void* to;
    int   w, h;
} arcade_canvas_t;
// The game as it plays itself, step n (12 a second): it follows from n alone.
// With arcade_show_scores(1), now and then the best five instead
void arcade_attract(const arcade_canvas_t* c, int n);
void arcade_show_scores(int on);
