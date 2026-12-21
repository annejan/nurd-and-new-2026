// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// No sound effects yet: sfx_play() for the builds of the carbide branch only.
// The sound engine (src/sfx.c of the sound branch) replaces this file; it is
// weak, so both can be built for a while. On the PC, SFX_LOG=1 prints each call.

#include "sfx.h"

#ifndef ESP_PLATFORM
#include <stdio.h>
#include <stdlib.h>
#endif

__attribute__((weak)) void sfx_play(int id, uint32_t delay_ms, float gain, float pan) {
#ifndef ESP_PLATFORM
    if (getenv("SFX_LOG")) fprintf(stderr, "SFX %d in %u ms, gain %.2f, pan %.2f\n", id, (unsigned)delay_ms, gain, pan);
#else
    (void)id, (void)delay_ms, (void)gain, (void)pan;
#endif
}
