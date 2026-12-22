// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// NURD AND NEW 2026: the story of the invitation. A night on the Vergersweg,
// a doorbell that does not work, the space, the bar, the countdown and the
// fireworks. In step with one song, music.wav (src/story_song.h).

#pragma once

#include <stddef.h>
#include <stdint.h>

struct ov_frame_s;

// What it is made of, and the names of the files. Only the set is a must;
// each blob stays in memory, 64-byte aligned (the logo and the title are
// copied). The first call also makes the pictures of all words: call
// overlay_set_alloc before it.
enum { STORY_SET, STORY_CREW, STORY_LOGO, STORY_TITLE, STORY_FILES };
#define STORY_FILE_NAMES {"set.bin", "crew.bin", "logo.ov", "title.ov"}
// 0, or -1 with a message in story_error()
int         story_load(int what, uint8_t* blob, size_t size);
const char* story_error(void);
// The time before the renderer starts: who is where, the bones
void     story_set_clock(uint64_t (*now_us)(void));
uint32_t story_setup_us(void);
uint32_t story_length_ms(void);
// Draws into fb, which has room for DEMO_W x DEMO_H. The crowded shots are
// drawn smaller, to keep the pace: story_size() is for who shows the picture.
void story_render(uint16_t* fb, uint32_t t_ms);
void story_size(const uint16_t* fb, int* w, int* h);
enum { STORY_AS_PLANNED, STORY_LARGE, STORY_SMALL };
void story_set_size(int which);  // for measurements
// On the badge only. Before the first story_load(): the date (seconds since
// 1970), for "9 days to go!" on the card; hints: say that keys do something
void story_set_now(int64_t unix_s, int hints);
// A key was pressed, at the time t_ms of the same clock as story_render's. On
// the card it starts the encore: the street at midnight, where each key sends
// up a rocket. It goes on past story_length_ms(). 1: the key was used
int  story_key(uint32_t t_ms, int key);
int  story_playing(void);
// Hidden: out of the film, and fly through the place by hand. The party goes
// on in every room, rockets go up over the street. on 0: back to the film
void story_fly(int on, uint32_t t_ms);
int  story_flying(void);
// Once a picture while flying: how the stick stands, each -1 to 1: ahead, to
// the right, up, turn right, look up
void story_fly_look(float yaw, float pitch);  // at once, radians: a mouse
void story_fly_move(uint32_t t_ms, float ahead, float right, float up, float turn, float look);
// Flying, near the arcade machine and looking at its screen: "E: play" shows,
// and arcade_start() (src/arcade.h) plays its game. While it plays,
// story_render() draws the game and story_leds() its lights
int story_at_arcade(void);
// The same near the cat on the bar: "E: pet the cat" shows, and
// story_pet() pets it, at the time of the flight's clock
int  story_at_cat(void);
void story_pet(uint32_t t_ms);
// Flying: a tour of how the effects work starts, or goes to its next step. Who
// steers takes over. story_touring(): the step, from 1, or 0
void story_tour(uint32_t t_ms);
int  story_touring(void);
// The badge's six LEDs at this time: the bar, the knocks, the countdown, the
// fireworks. Call it after story_render() of the same time
void story_leds(uint32_t t_ms, uint8_t rgb[6][3]);
// The light behind the keyboard, 0 to 100, to go with what story_leds() just
// gave: the carbide's flash, the fireworks, the beat; "Press a key!" on the card
uint8_t story_keylight(const uint8_t rgb[6][3]);
// New Year's Eve: before the film starts, so that its countdown ends at the
// real midnight. While ms_left > 0 (to midnight, from the wall clock),
// story_render() shows the street at night, story_overlay() a clock that
// counts down to 2027 (t_ms: this wait's own clock) and story_leds() a pulse on
// each wall second. 0: done. Midnight is at T_MIDNIGHT of the film.
void     story_wait_ms(uint32_t ms_left);
float    story_midnight_s(void);
uint32_t story_card_ms(void);  // the end card, where the encore starts
// After the film, the encore with a rocket every 1.1 s by itself, counted from
// the first call's t_ms (later calls change nothing while it plays), so that
// badges with the same clock fire together
void story_party(uint32_t t_ms);
void story_party_stop(void);  // and back to the film
// Where New Year's Eve stands at `now` (seconds since 1970, with fractions),
// for a midnight at `midnight`: 1 wait (*left: whole seconds to midnight), 2
// the film (*t_ms), 3 the party after it (*t_ms), 0 not near midnight: more
// than `before` seconds before it, or an hour after
int story_new_year(double now, double midnight, double before, uint32_t* left, uint32_t* t_ms);
// The words, at OV_W x OV_H (src/overlay.h)
void story_overlay(struct ov_frame_s* f, uint32_t t_ms);
