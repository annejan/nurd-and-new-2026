// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The mixer behind sfx.h: what the audio side and the story need besides
// sfx_play(). A fixed pool of voices, each a small synthesizer; requests come
// from the render side through a lock-free ring (one producer at a time: the
// render task), the audio callback takes them in at the start of each
// sfx_mix() and starts each to the sample, `delay_ms` after that.

#pragma once

#include <stdint.h>

#include "sfx.h"

// The effects are made SFX_CHUNK frames at a time, whatever blocks sfx_mix()
// is given: the same requests, the same sound
#define SFX_CHUNK 128

// Sounds of the story's own, after the shared ones. SFX_KNOCK's size: 1 a
// knuckle on the glass, under 0.5 a dry plastic tick (the dead doorbell),
// over 1 larger and lower (the door's latch). SFX_WAKA: Pac-Man eats, two
// notes a 0.45 s (his mouth). SFX_MARCH: the invaders' four falling notes,
// one each 0.214 s (half a beat). SFX_SNAP: a bang with a sharper crack and a
// shorter tail (the ring). SFX_FALL: a whoosh that falls (the willow), size 1
// about 2.6 s. SFX_PURR: a cat, close by, 5 s
enum { SFX_KNOCK = SFX_COUNT, SFX_WAKA, SFX_MARCH, SFX_SNAP, SFX_FALL, SFX_PURR, SFX_ALL };

// Readies the mixer for `rate` frames a second: voices and queue in PSRAM on
// the badge (11.3 KB). Before it, sfx_play() does nothing. 0, or -1
int sfx_init(uint32_t rate);
// As sfx_play(), with `size`: 1 as designed. A bang's: bigger is deeper,
// louder and longer; a rocket's: how long it rises, 1 is 1.25 s. `seed` picks
// the variations (a whistle or a whoosh, the echo): the same seed, the same sound
void sfx_play_ex(int id, uint32_t delay_ms, float gain, float pan, float size, uint32_t seed);
// The audio side. `io` holds `frames` interleaved stereo int16 frames of music
// (or silence); the effects are added, the music a little lower under a big
// bang, and the sum goes through a limiter so that a full sky does not clip
void sfx_mix(int16_t* io, int frames);
// Counts: voices sounding or waiting now, requests dropped (full ring or pool),
// the most voices at once
int      sfx_voices(void);
uint32_t sfx_dropped(void);
int      sfx_most(void);
