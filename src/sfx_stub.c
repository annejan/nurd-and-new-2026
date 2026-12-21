// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Silence until the sound effects come (src/sfx.h): a weak sfx_play that the
// real one replaces. Drop this file when src/sfx.c is in.

#include "sfx.h"

__attribute__((weak)) void sfx_play(int id, uint32_t delay_ms, float gain, float pan) {
    (void)id, (void)delay_ms, (void)gain, (void)pan;
}
