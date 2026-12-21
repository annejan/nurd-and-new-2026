// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Sound effects over the music: made by code, no files. sfx_play() may be
// called from the render side; the audio side mixes them in (sfx_mix).

#pragma once

#include <stdint.h>

enum { SFX_ROCKET, SFX_BANG, SFX_BANG_FAR, SFX_CRACKLE, SFX_CARBIDE, SFX_POP, SFX_JUMP, SFX_CATCH, SFX_HIT, SFX_SCORE, SFX_COUNT };

// Start sound `id` `delay_ms` from now, loudness 0 to 1, pan -1 (left) to 1 (right)
void sfx_play(int id, uint32_t delay_ms, float gain, float pan);
