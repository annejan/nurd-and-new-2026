// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// What the story needs to know of its song (data/story/music.wav): the beat,
// the moments things happen on, the words and when they are sung. Seconds.
// Made by tools/space/song.py from take a1: change it there.
// Both choruses are sung over lighter music: it is at its loudest from T_DROP
// and from T_DROP2, without words. T_MIDNIGHT is the first bar line of the last
// chorus, one step after "One".
// The kick is on every beat for 8 bars from T_BELL and for 8 bars from T_BAR, on
// every second beat under the countdown, once or twice a bar in the choruses
// and the drops. Hardly a kick from T_VERSE to T_BELL, from T_WEEK to T_BAR and
// from T_OUTRO to T_CARD.

#pragma once

#define BPM 139.995f
#define BAR (240.0f / BPM)
#define SONG_T0 5.788f  // the first bar line

#define T_TITLE      5.79f     // the title comes
#define T_VERSE      12.58f    // the first line; the nurd walks up
#define T_BELL       26.27f    // "Rings at the doorbell"
#define T_KNOCK      33.08f    // "knock on the window"
#define T_DOOR       41.76f    // "a key in the door"
#define T_SPACE      46.93f    // the first chorus: inside, the music fuller
#define T_DROP       62.36f    // the first drop: no words
#define T_WEEK       76.18f    // verse 2: "Twenty-nine: sleep"
#define T_BAR        89.79f    // the word "bar" of "The bar is a rainbow": the kick comes in
#define T_COUNT      103.51f   // "Ten"
#define T_COUNT_STEP 0.8572f   // seconds between two numbers
#define T_MIDNIGHT   112.08f   // the last chorus: the first fireworks
#define T_DROP2      127.51f   // the last drop: no words, the music at its loudest
#define T_OUTRO      141.10f   // "First of the month: sleep"
#define T_CARD       151.51f   // the end card
#define T_END        166.00f   // black

// Beats since the first bar line: a whole number on each beat of the music, a
// multiple of four on each bar line
static inline float song_beat(float t) {
    return (t - SONG_T0) * (BPM / 60.0f);
}

// Where each word of the countdown begins, from ten to one: an s begins early.
// The beat under number n is at T_COUNT + n * T_COUNT_STEP: show the numbers there
static const float song_count[10] = {103.46f, 104.29f, 105.18f, 105.91f, 106.78f, 107.74f, 108.60f, 109.44f, 110.29f, 111.15f};

// The countdown is not in the words: the story shows its numbers
static const struct {
    float       from, to;
    const char* text;
    int         loud;
} song_words[] = {
    {12.58f, 16.16f, "Frost on the Vergersweg, late in December", 0},
    {19.48f, 23.08f, "One little nurd with a bag to remember", 0},
    {26.27f, 30.08f, "Rings at the doorbell, the doorbell is dead", 0},
    {32.78f, 37.08f, "So knock on the window, that's what they said", 0},
    {39.84f, 43.14f, "A light in the curtain, a key in the door", 0},
    {43.24f, 46.28f, "There's solder and mate and a bed on the floor", 0},
    {46.38f, 49.80f, "Nurd and New, Nurd and New", 1},
    {49.90f, 53.16f, "Bring your own chaos, we're waiting for you", 1},
    {53.26f, 56.62f, "Nurd and New, the old year is through", 1},
    {56.72f, 61.72f, "The space is wide open, there's room for you too", 1},
    {76.18f, 79.68f, "Twenty-nine: sleep. Thirty: sleep a bit more", 0},
    {82.81f, 86.90f, "Thirty-one: wake up, there's a year at the door", 0},
    {89.58f, 94.58f, "The bar is a rainbow, the tap's running cold", 0},
    {96.56f, 101.56f, "Somebody buy drinks, or so we are told", 0},
    {111.60f, 114.96f, "Nurd and New, Nurd and New", 1},
    {115.06f, 118.26f, "Bring your own chaos, we're waiting for you", 1},
    {118.36f, 121.64f, "Nurd and New, twenty twenty-seven is new", 1},
    {121.74f, 126.74f, "Now asbestos free, and there's room for you too", 1},
    {141.10f, 145.54f, "First of the month: sleep. Second: the same", 0},
    {147.95f, 152.50f, "Third of the month: yolo. See you again", 0},
};
#define WORDS ((int)(sizeof(song_words) / sizeof(song_words[0])))
