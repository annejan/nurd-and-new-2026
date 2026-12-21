# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
idf_component_register(
	SRCS
		"main.c"
		"../src/stage.c"
		"../src/meter.c"
		"../src/text.c"
		"../src/overlay.c"
		"../src/music.c"
		"../src/sfx.c"
		"../src/story.c"
		"../src/set.c"
		"../src/crew.c"
		"../src/moves.c"
		"../src/arcade.c"
		"ppa_overlay.c"
	PRIV_REQUIRES
		esp_app_format
		esp_timer
		fatfs
		nvs_flash
		badge-bsp
		tpk_badge_hid
		tpk_display
		tpk_audio
		esp_driver_ppa
		tpk_sdlog
		tpk_crashlog
		esp_wifi
		esp_netif
		tanmatsu-wifi
	INCLUDE_DIRS
		"."
		"../src"
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-function)

target_compile_definitions(${COMPONENT_LIB} PRIVATE RENDER_PROBE)

# The renderer: float math without errno or strict IEEE order, so floorf,
# ceilf, sqrtf and fminf are instructions, not library calls
set_source_files_properties("../src/stage.c" "../src/story.c" "../src/set.c" "../src/crew.c" "../src/moves.c" PROPERTIES COMPILE_OPTIONS "-O3;-ffast-math;-fno-finite-math-only")
# The sound effects: in the audio task, every block; no library calls for fabsf and expf
set_source_files_properties("../src/sfx.c" PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math;-fno-finite-math-only")

# The 3D picture's size: NURDNEW_W and NURDNEW_H in the environment at
# build time (default 400x240, which the PPA scales 2x to the panel)
if(DEFINED ENV{NURDNEW_W} AND DEFINED ENV{NURDNEW_H})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE DEMO_W=$ENV{NURDNEW_W} DEMO_H=$ENV{NURDNEW_H})
endif()

# Pictures of the story's own size: main/ppa_overlay.c
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=ppa_do_scale_rotate_mirror")
