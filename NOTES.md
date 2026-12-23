# NURD AND NEW 2026: the invitation

A real-time 3D demo for the Tanmatsu badge (ESP32-P4, no GPU), and a video of
it: the invitation to NURD AND NEW 2026, the new year's week of NURDspace,
28 December 2026 to 3 January 2027, in Het Volkshuis, Vergersweg 22-24,
6707 HT Wageningen. It must be ready before 28 December 2026.

It is made with the engine of `~/Projects/ponycamp-demo-2027` ("The Shy
Pony", v0.2.36): read that project's `NOTES.md` and `README.md` first, they
hold what the renderer can do and what it cost to get 29 fps. This
repository began as a copy of its sources on 2026-12-19; the first show
(`show.c`, `r3d.c`, small3dlib) was left out.

## The human's words (2026-12-19)

- "take a look at ponycamp-demo-2027 and https://nurdspace.nl/NURD_AND_NEW_2026
  and the historic ..." (the wiki pages of 2015 to 2023), then: "and yes the
  idea is an invite".
- Pictures: the building from outside, the bar's rainbow LEDs, the space in
  2014, a LEGO picture of the space ("lego interpretation of the space"),
  and a bottle of Club-Mate before the white wall with the red shapes. They
  are in `ref/`. "doesn't need to have lego": the LEGO picture shows the
  room's layout, not the look.
- "feel free to add 'Now asbestos free' somewhere".
- "you have ultracode": sub-agents and workflows are allowed.

- On the plan (the story below, six song takes in two styles to choose from
  by ear, the wiki's names on the end card, the author's name in the
  metadata for now): "sounds like a plan".

- On the song's takes: "a1".
- On the place: the drawing, "it's the green door", "dark very dark green",
  "there's windows on the other side too", "no windows on the back": see
  "The space's own 3D model" below.

## What the wiki says

- 2026: "New year starts in NURDspace because regular life is boring and we
  have better toys. Come for the end of 2026, stay for the start of 2027.
  It's going to be chaotic, technical, and loud. Don't let Harksma Rakemeniet
  ruin it by forgetting to buy drinks. Bring your own chaos." Signed up:
  buZz, dreamer, bigmac, nooitaf (probably), surrounder (maybe), Anus, rbt,
  bavrogar & dáin.
- 2015: fireworks from the top floor, oliebollen. 2017: "on the floor", and
  the planning "29 sleep, 30 sleep, 31 sleep&wakeup, 1 sleep, 2 sleep, 3 yolo,
  4 yolo"; many "fresh from Leipzig" (the Congress). 2018: the "Very
  Important Party". 2019: "Doorbell is unreliable, so check IRC or knock on
  some windows"; pea soup. 2021: "New Folder". 2022: MATE-MATE, the tap.
  2023: "yay the year is over".

## The story (about 2:40, one song)

1. **The street.** A night late in December, frost, the Vergersweg. Het
   Volkshuis: a long low brick building, a white board under the flat roof,
   big windows with cream curtains and light behind them on both sides of a
   very dark green door with a pale pane. A blue ghost in the window west of
   it, the yellow Pac-Man in the one east of it. Far east the other door,
   22, "'t VOLKSHUIS" over it: it stays shut. A board at the kerb says NOW
   ASBESTOS FREE. The title.
2. **The bell.** One nurd with a backpack walks up from the west and rings.
   Nothing: the doorbell does not work. Rings again. Then goes back to the
   window west of the door and knocks.
3. **The door.** The door opens, a warm glow in the doorway. Through the hall,
   straight on: the bar's rainbow at the end of it.
4. **The space** (chorus). The desk room: desks with screens and lamps, the
   plant, the white wall with the red shapes, bulbs on a wire. Everybody
   hacks, and nods along. At `T_DROP` the first dance, on the open floor
   before the bar.
5. **The week** (verse 2). "29: sleep. 30: sleep." Somebody on the sofa,
   somebody on the floor. Club-Mate. The bar's LEDs go round the rainbow,
   four stools, the tap.
6. **The countdown.** 31 December: ten to one, large, on the beat. All
   outside.
7. **Midnight** (the last chorus). The first fireworks over the roof, all look
   up and cheer; 2027. At `T_DROP2`, the loudest music: the largest
   fireworks, everybody dances in the street, the flashes on the wall.
8. **The card.** NURD AND NEW 2026, 28 December - 3 January, Het Volkshuis,
   Vergersweg 22-24, Wageningen. "Bring your own chaos." The names as the
   wiki has them: buZz, dreamer, bigmac, nooitaf, surrounder, Anus, rbt,
   bavrogar & dáin. "1: sleep. 2: sleep. 3: yolo."

## The song

The human chose take a1 (2026-12-19). ACE-Step 1.5, LM seed 7101, 139.995
bpm, 166 s as cut. The other takes and their measurements:
`data/takes/README.md`. `python3 tools/space/song.py cut NAME` changes the
take. Both choruses are sung over lighter music; the music is at its fullest
at `T_DROP` and `T_DROP2`, without words. The words on the screen must carry
"Vergersweg", "yolo" and "asbestos": a recogniser mishears them.

## The song's words

    [Verse 1]
    Frost on the Vergersweg, late in December
    One little nurd with a bag to remember
    Rings at the doorbell, the doorbell is dead
    So knock on the window, that's what they said

    [Pre-Chorus]
    A light in the curtain, a key in the door
    There's solder and mate and a bed on the floor

    [Chorus]
    Nurd and New, Nurd and New
    Bring your own chaos, we're waiting for you
    Nurd and New, the old year is through
    The space is wide open, there's room for you too

    [Verse 2]
    Twenty-nine: sleep. Thirty: sleep a bit more
    Thirty-one: wake up, there's a year at the door
    The bar is a rainbow, the tap's running cold
    Somebody buy drinks, or so we are told

    [Bridge, spoken, a crowd]
    Ten, nine, eight, seven, six
    Five, four, three, two, one!

    [Chorus]
    Nurd and New, Nurd and New
    Bring your own chaos, we're waiting for you
    Nurd and New, twenty twenty-seven is new
    Now asbestos free, and there's room for you too

    [Outro]
    First of the month: sleep. Second: the same
    Third of the month: yolo. See you again

Style: "chaotic, technical, and loud". A party, not country.

## The cues

`src/story_song.h` gives these, in seconds, from the song as it is cut:

| Name | What happens |
|---|---|
| `T_TITLE` | the title comes |
| `T_VERSE` | the first line; the nurd walks up |
| `T_BELL` | rings ("Rings at the doorbell") |
| `T_KNOCK` | knocks ("So knock on the window") |
| `T_DOOR` | the door opens ("a key in the door") |
| `T_SPACE` | the first chorus: inside, the music fuller |
| `T_DROP` | the first drop: no words, the music at full |
| `T_WEEK` | verse 2: sleep, the sofa |
| `T_BAR` | the word "bar" of "The bar is a rainbow": the kick comes in (the line begins 0.2 s before it) |
| `T_COUNT` | "Ten"; `T_COUNT_STEP`: seconds between two numbers |
| `T_MIDNIGHT` | the last chorus: the first fireworks |
| `T_DROP2` | the last drop: no words, the loudest music: the largest pictures go here |
| `T_OUTRO` | the outro's first line |
| `T_CARD` | the end card |
| `T_END` | black |

`T_TITLE` is the first kick (5.79 s), after 5 s of street alone.
`T_MIDNIGHT` is `T_COUNT` + 10 * `T_COUNT_STEP`. `T_CARD` (151.51) comes
while the last line is still sung (to 152.50). `SONG_T0` is the first bar
line; `song_count[10]` is where each word of the countdown begins.

Also `BPM`, `BAR`, `song_beat(t)` and `song_words[]` (from, to, text, loud),
as in the pony project's `src/story_song.h` (here still, as an example).

## The place

`tools/space/places.py` is the one source of every coordinate: the building,
the door, the windows, the desks and seats, the sofa, the bar and its stools,
where people stand. `src/places.h` is made from it. Change a place there, not
in a copy.

## The renderer's rules (src/stage.c)

- A texel holds two pictures: A, the light that is always there, and B, a
  second group of lights. A pixel is `A * ka + B * kb`, one number each for
  the whole picture (`ka[0]`, `kb[0]`; `ka + kb` at most 30/16, `kb` at most
  22/16). Here A is "base" (lamps, the sky, the street lamp, the windows)
  and B is "party": outside the flash of the fireworks, inside the light
  that follows the beat and the bar's LEDs.
- Colours of B cannot change while it plays. For the LEDs that go round the
  rainbow: the same bar surfaces in three (or more) textures with the hue of
  B turned, and the story swaps the chunk's texture on the beat.
- At most 7 textures in a set (the 8th is the actors'), a texture's width a
  power of two; 96 chunks, at most 1500 vertices a chunk (`STAGE_VERTS`); 160 items a frame;
  8000 triangles set up a frame.
- Actors' shadows fall from one point (`shadow_from`) on what is drawn as
  `STAGE_GROUND` at y = 0, and darken B only.
- `STAGE_SKY`: a 16-bit panorama that comes along with the camera, drawn
  where nothing else is.
- Actors: at most 16 a frame, 18 bones, 1500 vertices a mesh, 5 meshes from
  fine to coarse, one 512x256 texture for all.
- Speed: the pony story takes 0.77 ms a frame on this desktop
  (`story --bench`, 2861 triangles, 86 859 pixels) and 32.6 ms on the badge
  in the probe: about 42 times. The badge must hold 25 fps: 40 ms. So a
  desktop bench of the whole picture (set and actors) must stay under 0.8 ms
  on average and under 1.2 ms in the worst shot. Crowded shots may be drawn
  at 320x192.
- The near plane is 0.25 m: keep the camera that far from every surface.
- Actors have no light of their own (no glowing pane). kb is one number for
  the picture: at midnight the flash outside and the party light inside rise
  together.
- An overlay picture that stands one pixel over the panel's edge is not drawn
  at all on the badge. `desktop/story` warns about it.
- `set_sees(eye, centre, radius, what)` says if an actor, bulb or spark shows
  in this zone or through the openings. `set.bin` and `src/set.c` change
  together.
- The story loads logo.ov, title.ov, set.bin and crew.bin in that order,
  after `overlay_set_alloc`.
- `src/stage.c`, `draw_tiles`, clears the tile's colour too (2026-12-19):
  undrawn seam pixels showed another tile's old colour. The pony project has
  the same fault. It writes 192 KB of internal RAM a picture.
- Version 2 has, all in `src/stage.c` unless said: panes that mirror
  (`draw_glass`, `sheen`), shadows behind the curtain (`behind`), a wet street
  worked out on the finished picture (`wet_street`), snow (`src/story.c`),
  screens that move (`set_screens`, `src/set.c`), the space's cat (`CAT`,
  `move_cat_*`), the six LEDs (`story_leds`) and the light behind the keyboard
  (`story_keylight`, not yet seen on the badge), and the encore after the card,
  where each key is a rocket (`story_key`). At most 16 pictures over the
  scene: the card with its badge extras uses all 16.
- The hidden flight (2.2.0): F at any time (from 3.0.0 Z flies down; C is the carbide), `story_fly()`. The eye stays in
  `air[]`, boxes that overlap (`src/story.c`); `who_fly()` puts the party in
  every room at once. USB starts with the first flight only (`fly_step()`,
  `main/main.c`): a mouse turns, its buttons go ahead and back; a gamepad's
  sticks fly, its triggers climb and sink, Start lands.
- New Year's Eve (3.0.0): from half an hour before midnight on, the app takes
  the time from the internet (`exact_time()`, `main/main.c`: Wi-Fi only then,
  the radio off after), the time zone from the launcher (NVS `system`, `tz`),
  and waits with a clock so that the film's countdown ends at 00:00:00; after
  the film the party goes on by itself. `story_new_year()` does the sums, for
  the badge and the PC alike. A test: a file `nye.txt` with the seconds to a
  midnight of its own, beside the story's files.
- The arcade machine plays (branch `v3-arcade`): `src/arcade.c`. In the
  flight, within 1.3 m of its screen and looking at it, "E: play" shows
  (`story_at_arcade()`); E, gamepad A or a click starts the game, full screen
  (`story_render` draws `arcade_draw` then, `story_leds` takes `arcade_leds`).
  Esc, F, gamepad Start or B: back to the flight at the machine. A bottle runs,
  jumps crates one or two high (from 60 game pixels a second also two low ones
  close together), catches caps; three lives; faster to 110 game pixels a
  second. Whole numbers, 60 steps a second: the same inputs, the same game.
  The best five with three letters in `arcade.txt` (the app's folder; on the
  PC `data/arcade.txt`), written to `arcade.txt.tmp` first. The machine's own
  screen (`set.c`'s `draw_game`) is `arcade_attract()`: the same drawing, the
  same texels as before in the film (checked byte for byte); in the flight it
  shows the best five 5 s of every 17. Sounds: `sfx_play` (`src/sfx.h`),
  sounded by `src/sfx.c`.
  `desktop/story --fly ... --arcade "LETTERS"` plays a script (a letter each
  0.1 s, `play_script`); `desktop/arcade_test.c` has the bots and writes such
  scripts (`--script SECONDS`). The game costs 0.01 ms a picture on the PC.
- `desktop/story --party`: full screen for the screen behind the bar, the film
  and four minutes of party, again and again; on New Year's Eve by this PC's
  clock. `--nye SECONDS` tries it.
- Glass may stand east or west too (`stage_glass_t.across`): the desks' screens
  (the row that faces the eye) and the arcade machine's screen mirror, the
  arcade's only when it is in the picture.
- Version 3, the night of 2026-12-20 (the human: "make it more awesome",
  away until 07:30): four critics (film, sound, play, party) reviewed v3 on
  the PC, a judge made four packages, each built in its own worktree and
  checked by a second agent, merged without conflicts:
  - The finale (`v3-finale-v`): the film fires the churn on T_DROP2's
    downbeat (`T_CARB_FILM`; 8 puffs, 4 s of smoke); midnight is a low
    close-up beside HOLDER from B(61) to T_MIDNIGHT + BEAT, the pop, the foam
    and the first burst together, "2027" (font_big_hi, y 296) comes with the
    cut to the sky; a crane from B(77.25) to B(79), up to y 6.5 on bar 78's
    three bursts.
  - New Year's Eve that a key cannot break (`v3-nyebugs-v`): keys in the wait
    and the film do not start the encore; landing after the film goes to the
    encore, not to the launcher; a late start plays at once; the party's
    rockets on a shared 1.1 s grid of the wall clock, so badges in one room
    fire together; the wait LEDs pulse on the wall-clock second. `--party` on
    the PC really has the party now. `nye.txt` may be negative (a midnight
    just past).
  - Sound that lands (`v3-sound2-v`): the film's bangs on the beat (0 to 15 ms
    after it, `BANG_ON_BEAT`), the duck only under young near bangs, a cork
    you hear (5.9 dB over the music), a carbide that rings (three modes), waka
    and march for the Pac-Man and the invader, three ticks of the dead bell,
    the door's latch.
  - Finding the toys (`v3-toys-v`): the card says "C: carbid!", the days line
    says when to start it on the 31st ("start me at 23:30"), the encore's hint
    names I, P and C; a "2027" firework in stars on the drop's seventh bar;
    the arcade's "E: play" from 2 m and its LEDs from 4 m, harder after its
    top speed, a 2027 banner; the bell close-ups turned east; no black void
    under the street in the flight.
- Measured on the badge before the four packages (7c03821, 2026-12-21,
  unattended, fake midnight 200 s away): the restart, the wait and the film on
  time, 28.7 fps over 300 s, 0 underruns, `BENCH sfx` 2.03 % of a core, the
  worst second 66 ms (6.6 %).
- Measured on the badge after the merge (2026-12-21, unattended, fake midnight
  200 s away): the film on time, 28.7 fps over 300 s, 0 underruns, 0 PPA
  failures, `BENCH sfx` 2.11 % of a core, the worst second 71 ms (7.1 %).
- PIE, the vector instructions: not used. PonyCamp measured 32.57 to 32.44 ms
  (its branch `pie`, NOTES.md there): the fetch of a texel is what costs.
- Memory on the badge: the pony story loaded 25 MB (set 19.6, the dark 4,
  the cast 1.3). Stay under that: `set.bin` at most 21 MB.

## The sound effects (src/sfx.c)

- Made by code, no files: `src/sfx.h` (shared by every feature: `sfx_play(id,
  delay_ms, gain, pan)`, exactly the same on every branch) and
  `src/sfx_mix.h` (`sfx_init`, `sfx_mix`, `sfx_play_ex` with a size and a
  seed, `SFX_KNOCK`). 32 voices; when all are in use the quietest goes. The
  render side (one producer at a time: the task that calls `story_render`)
  puts requests in a lock-free ring; the audio callback takes them in at the
  start of each `sfx_mix` and starts each to the sample. 9.4 KB, in PSRAM on
  the badge; 64 bytes of internal RAM.
- Voices add integers into one buffer: the sum does not depend on which slot
  a sound got, so the same requests give the same file, to the bit. The
  bangs' low parts are made at an eighth of the rate, rockets and crackle at
  half, and drawn straight between. The music ducks 32 % under the loudest
  bangs; a limiter keeps the sum under 30500.
- The effects are made 128 frames at a time (`SFX_CHUNK`) into a buffer and
  given out from there, whatever blocks the audio side asks for: the badge's
  512, SDL's 1024 and the WAV's 882 (50 pictures a second) give the same
  sound, to the bit. A request's delay counts from after what is made
  already. `--from` first mixes nothing for as many frames as put the chunks
  where they fall from 0.
- The film's sounds come from the burst list and the time (`sounds()`,
  `src/story.c`): each picture queues what starts from the last picture's
  time to 120 ms past its own, with the exact delay. A jump in time queues
  nothing of before it. The camera at the burst's time hears it: pan from
  where it is in the picture, loudness and delay from the distance, the sky
  taken four times as far as it looks (`SKY_SCALE`): a bang comes 0.3 to 0.4 s
  after the flash, those over the houses across the road 0.4 to 0.55 s, the
  card's 0.7 s. Rockets that go up within 0.25 s of each other: only the
  largest whistles. The encore's and the flight's rockets: once each
  (`burst_t.heard`). Indoors in the flight: muffled. The nine TOKs knock.
- `desktop/story --sfx-wav out.wav` (the effects alone) and `--mix-wav`
  (music and effects as the badge mixes them): the film stepped at 50 pictures
  a second, mixed offline; `--keys`, `--fly` and `--party` work with them.
  Twice the same file, and a render from 100 s on is the same as that span of
  one from 0. `STORY_SOUNDS=1` prints every sound queued and every burst's
  flash and bang. `ffmpeg -i video -ss 108 -t 32 -i mix.wav ...` for a clip.
- Cost: the whole film's effects 105 us a second of sound on this PC (Ryzen AI
  7 PRO 350), 0.67 ms in the busiest second (129 s); 10 million x86
  instructions a second there (callgrind), 2.4 million on average. The badge
  logs its own: `BENCH sfx` (us a second of sound, the worst second).

## New Year's Eve the Dutch way (branch v3-carbide)

The human, 2026-12-21: "yes but no cat sneaking oliebollen . . that's a bit
much . . yes for CARBID". So no cat at the bowl.

- Three new actors in `crew.bin` (`tools/space/crew.py`, after the cat, in the
  strip of the texture at y 224 that was empty): `BOWL`, eight oliebollen in a
  blue enamel bowl 0.25 m across (364 vertices at its finest); `BUBBLY`, a
  green bottle with gold foil whose cork is a bone of its own; `CHURN`, a milk
  churn on its side with a red ball in its mouth, also a bone. The eleven old
  actors are byte for byte the same; the file went from 1 008 300 to
  1 054 696 bytes. `desktop/castview --thing bowl|bubbly|churn`, `--move pop`.
- The bowl stands at the bar's east end (`BOWL_X`, `src/story.c`) in the bar
  shots from B(49), the crates' shots and the flight.
- `HOLDER` (N_TALL) has the bubbly from the walk out on and pops it at
  `T_MIDNIGHT` (`move_pop`, `src/moves.c`): the cork flies (its bone moved by
  hand after `crew_add`, as `pack_down` does), foam sprays for a second and
  drips (`foam()`), `SFX_POP` is sent 0.6 s ahead (`film_sounds`).
- The churn lies in the street from the countdown on. C fires it ("C for carbid", the human) in the
  encore (no rocket on C any more) and in the flight (`story_key` takes C
  while flying; `main/main.c` passes it): a flash that lights the street and
  blooms, 14 particles of smoke that roll and hang 9 s, the ball bounces 18 m
  down the street, the picture shakes for a second, the LEDs go white then
  orange, the keyboard flashes and glows on, `SFX_CARBIDE`. Again after `CARB_RELOAD` (3 s). In the encore the
  camera looks down at it for 5 s, the ground being at the picture's edge.
- The smoke and the foam take their particles from the snow, not from the
  fireworks: `snow(t, less)`.
- Cost on this PC, quickest of three `--bench`: the film 0.442 to 0.445 ms;
  the bar shots (89.7 to 94.9 s) 0.548 to 0.565; midnight (112 to 115.5 s)
  0.431 to 0.436; the encore after a B 0.408 to 0.475 (`--bench --keys qb`).
  At 70 times: +1.2 ms in the bar shots, +0.4 at midnight, +4.6 for the 5 s
  after a carbide shot.

## The tour of the effects (branch v3.1, 2026-12-22)

After PonyCamp's (its branch `tour`). T starts it from the film (until the
card) or in the flight; T again is the next step; who steers takes over.

- The steps are a table, `tour[]` in `src/story.c`: seconds, eye, target, what
  to show (`HOW_...`), two lines of text. 120 s in all.
- `view` in `stage_frame_t` shows something else in place of the picture: the
  tiles by core, the depth, only what the glass mirrors, the street's water.
- Between rooms it cuts, within one it glides (`zone_of`).
- The house from above is `SET_ALL | SET_NO_ROOF`: 4685 of 8000 triangles.
- A video: `./desktop/story --fly "t......" --video 30 --from 45.213 --to 165.2`
  (as many dots as tenths of a second), its sound `--mix-wav` with the same.
  `--bench --fly t` times each step.
- On the badge (2026-12-22, debug build): the whole tour, 0 underruns, 0 sounds
  dropped. Slowest is the depth, 24.6 fps; the window 25.8 to 28.4, the bar 28,
  the street 30 to 37, the fireworks and the carbide 42 to 46, the house from
  above 28.4. Internal RAM while flying: 16.7 KB free. "tour" in autorun.txt
  runs it, and gives figures for each step.
- Released as 3.2.0, revision 9: 3.1.0, revision 8, in the store is only the
  light behind the keyboard.

## 3.2.1 (2026-12-23)

- The shadow behind the curtain (`shadow_of`) came and went inside the window,
  at 6.6 and 11.5 s: his walk was too short. Now from behind the bricks to
  behind the plaster.
- The end card is drawn at 320x192: 50.5 to 39.7 ms a picture on the badge.
- New Year's Eve rehearsed on the badge with the released 3.2.0 and `nye.txt`
  (240 s): the restart, the clock, the film, midnight, the party. The badge
  remembers a test midnight for an hour: `nye.txt` with 99999999 ends it.
- Random keys on the desktop for hours of film, flight, arcade and New Year's
  Eve, with ASan and UBSan: no memory errors. UBSan reports the wrapping sums of
  the planes in `src/stage.c`; they cancel out.
- `NURDNEW_RELEASE` is not defined by any build: release builds read
  `autorun.txt` and `nye.txt` too.

## Who owns which file

| Part | Files |
|---|---|
| The set | `tools/space/scene.py`, `bake.py`, `pack.py`, `preview.py`; `src/set.c`, `src/set.h`; `desktop/setview.c`; `data/bake/`, `data/story/set.bin`, `data/preview/set-*` |
| The cast | `tools/space/crew.py`; `src/crew.c`, `crew.h`, `moves.c`, `moves.h`; `desktop/castview.c`; `data/story/crew.bin`, `data/preview/cast-*` |
| The song | `tools/space/song.py`; `src/story_song.h`; `data/takes/`, `data/story/music.wav`, `music.flac` |
| The look | `tools/fonts/`, `tools/font2c.py`, `tools/img2ov.py`, `src/font_*.h`, `src/text.c`, `src/text.h`; `data/story/logo.ov`, `title.ov`; `tools/look.py`, `data/look/`; `metadata/icon*.png`; `data/preview/look-*` |
| The story | `src/story.c`, `story.h`; `desktop/story.c`; `data/preview/story-*` |
| The sound effects | `src/sfx.c`, `src/sfx_mix.h`; `src/sfx.h` (shared, never changed) |
| The arcade | `src/arcade.c`, `arcade.h`; `desktop/arcade_test.c` |
| The badge (later) | `main/`, `Makefile`, `metadata/`, `sdkconfigs/` |

`tools/space/places.py`, `src/places.h`, `src/stage.c`, `src/stage.h`,
`desktop/Makefile` and this file belong to the producer session: ask for a
change in your report, do not make it.

`data/` is not in git. No commits, no pushes. Nobody touches the badge until
the producer session says so. The GPU (one integrated Radeon) is shared: with
other sessions too: run every job that uses it as
`nice flock ~/Projects/music/code/renders/.gpu.lock <command>` (the lock the
music sessions use; see `~/Projects/music/code/renders/ace/ponycamp_story/run.sh`).

## The badge (from the broker session, 2026-12-19 15:58; check again before use)

- AppFS was full then: 8128K of 8128K (C64, GTA 3, Half-Life, Quake III,
  PonyCamp build 36). The PonyCamp session said its slot may go, the same
  build is on the card. Deleting another session's app is the human's call.
  The human, 2026-12-19: "you can remove C64 or something from the badge".
  So: delete the C64 app (1163K) when an install needs the room, and tell
  the broker session.
- Later the same day the broker corrected it: 29 pages of 64K free (6272K of
  8128K used; C64 1163K, Quake III 2175K, Half-Life 1720K, PonyCamp 1105K),
  the badge in BadgeLink mode, the claim free. This demo fits without a
  delete while its binary stays under 1856K (PonyCamp's is 1105K).
- `badge_claim` before any upload; upload with `fs_upload` and
  `appfs_install` only, never with `badgelink.sh` from a script. The
  Quake III session may hold the badge.
- `port-kit` is at 1c01064 since 2026-12-19, not yet built with this app. New
  in it: `tpk_display_present_async_sized(picture, width, height, stride)`,
  which could replace the `--wrap` of `ppa_do_scale_rotate_mirror` in
  `main/ppa_overlay.c` (tested on the badge by its session, but not together
  with an overlay: keep the wrap for the first build, change it after the
  first good run); and a start after a stall goes to the launcher
  (`CONFIG_TPK_CRASHLOG_STALL_TO_LAUNCHER`). An sdkconfig made before the
  update needs `make reconfigure` once.
- First install 2026-12-19 19:22: 12 pages were free (Graceloader had come),
  the app takes 12 (756 576 bytes). Nothing was deleted. No page is left: a
  build over 786 432 bytes needs the C64 app's room.
- Measured on the badge 2026-12-19, the first build that ran: the probe 28.55 ms
  a picture (worst 40.10; all large 29.58, worst 44.61; all small 23.13). The
  whole film: 33.5 fps, 0 underruns of the music, 0 PPA failures, 206 of 5552
  pictures replaced before they were shown. Loading set.bin takes 8.2 s. The
  desktop's 0.41 ms is 70 times less, not 42. The host's camera gave
  black pictures. The release build runs on the badge too, started by the
  human from the launcher.
- Version 0.2.0, with the mirroring windows, the same evening: the probe
  30.67 ms (worst 43.80), the whole film 30.8 fps on the panel, 0 underruns,
  0 PPA failures. The panes cost about 1.2 ms a picture on each core (the
  meter's "after"), the mirrored actors about 1 ms, the lights in the panes
  the rest. A mirrored actor is drawn by the same loops into a small second
  picture that is open only where a pane shows (`draw_glass`, `src/stage.c`).
- From 2.1.0 on the files come along in the app's folder,
  `/sd/apps/com.annejan.nurdandnew2026/`: the store's `assets`. `/sd/nurdnew/`
  still works when that folder has no `set.bin`. An update from the store
  deletes the app's folder first.
- AppFS: 32 pages of 64K free (the broker, earlier that day). The badge server
  has `fs_mkdir` from 0.8.8.

## The space's own 3D model

The human, 2026-12-19: "we have 3D model of space
https://github.com/NURDspace/nurdspace-vr". A Unity project of 2020 (commit
aaec1e6, "a VR navigatable representation of the NURDspace.nl building"), no
licence file. Its scene `Assets/Scenes/Main.unity` is binary;
`ref/nurdspace-vr/uscene.py` (UnityPy) reads it: `main.obj` (the walls in
world space), `main.txt` and `main.json` (each wall's box, each piece of
furniture's place), `plan.png` (from above).

- The outer shape: 22.5 m by 13.2 m, 2.5 m high (x -10.0 to 12.49, z -7.02 to
  6.20 in Unity's axes).
- The main room: the east end, 6.9 m by 10.0 m (x 5.6 to 12.5, z -3.85 to
  6.2), a door in its south wall at x 10 to 11, desks and chairs in it,
  racks and filing cabinets along the walls.
- Between that wall and the outer wall: a strip 3.2 m deep. Three small
  rooms at the north-west, blocks in the middle. No bar, no outside.
- The furniture's meshes are bought packs (ModernOfficePack and others):
  their places are of use, the meshes are not ours to ship.

The human drew on the plan (`ref/nurdspace-vr/plan-aj.png`, 2026-12-19):
"yellow is outside door . . blue is the bar and stools". Measured from the
drawing, in Unity's axes:

- The outside door: in the outer wall at z 6.2, x 0.6 to 2.0. Behind it a
  hall 1.9 m wide and 3 m deep (walls at x 0.37 and 2.23), then an opening
  (x 0.83 to 1.90, z 3.1) into the middle of the building.
- The bar: x 0.8 to 5.5, z -1.95 to -0.95 (a thick stroke: the bar itself is
  narrower), its east end against the main room's wall. Four stools on the
  door's side of it, at z -0.55, x 1.45, 2.05, 2.85 and 3.8. From the hall
  you walk 3.5 m straight on and stand at the bar's west end.
- So the street is at z 6.2 and above. The room with the desks is the room
  behind the windows left of the door, seen from the street.

To this project's axes (x east, y north, the street wall at y 0): turn the
plan half round. x = 4.95 - unity_x, y = 6.2 - unity_z. That keeps the door
where `places.py` has it (x 3.2 to 4.1) and gives:

- hall: x 2.72 to 4.58, y 0 to 3.0; its inner opening x 3.05 to 4.12
- bar: x -0.55 to 4.15, y 7.15 to 8.15; stools at y 6.75, x 3.5, 2.9, 2.1, 1.15
- the block behind the bar: x -0.49 to 1.59, y 8.36 to 9.17
- wall of the desk room: x -0.65 to -0.55, y 0 to 10.05, its door at
  y 4.06 to 4.85; the desk room is x -7.54 to -0.65
- back wall of the space: y 10.05

The human, on the street photo of 2018 (`ref/volkshuis-front-streetview-2018.png`):
the outside door is "the green door", the dark door at the photo's left, not
the red door 22 at its right end. So, seen from the street:

- The green door is the space's door. Its colour, the human: "dark very dark
  green", near black. Next to it on its right a narrow tall window, then a
  drainpipe.
- Right of it (this project's east, x above 4.6): the windows of the photo,
  about 10 m of them. First a window group with the yellow Pac-Man in it,
  then a wide window with closed curtains, then the red door 22 with the
  sign "'t VOLKSHUIS" over it, then the building's corner (x 14.95). Behind
  these windows: the small rooms of the model, not the bar.
- Left of it (west, x below 2.7): the photo has one more window before its
  edge; behind it the open area before the desk room, then the desk room.
  The human: "there's windows on the other side too". Read as: the wall
  left of the green door has windows as well, along the desk room, out of
  the photo. The human confirmed: "no windows on the back". The back wall
  (y 10.05) is a closed wall.
- A white band along the roof's edge, brown brick under the windows up to
  about 0.85 m, the windows white-framed up to the band.

The very first set (2026-12-19, gone) was an invented plan:
one room behind the street wall, 11 m by 7.2 m, the bar at its back wall,
the Pac-Man windows west of the door. Its door stands at the right place;
its windows are on the wrong side of the door and its inside is not the
space's. The second round of the set moves `places.py` to these measures:
the building from x -7.54 to 14.95, the Pac-Man windows and door 22 east of
the green door.

`tools/space/places.py` has these measures since 17:30 that day
(`ref/nurdspace-vr/plan-v2.png` shows them over the model's walls).
From the photo, enlarged: the
green door has a pale pane in its upper half, its handle at the east (so the
hinge is west), a plain pane above it, no sign; a blue ghost stands in the
window west of it, a dark figure beside the Pac-Man in the window east of it.
The sign "'t VOLKSHUIS" and "22" belong to the other door. Inferred, not told:
the white wall with the red shapes is the desk room's west wall.

## Open: the song after a reboot

The GPU reset twice on 2026-12-19 (16:13 and 16:23), both times in the
split of take b20's voice from its music (`~/Projects/music/code/sep.py`,
`audiocpp_cli` on Vulkan: `ErrorDeviceLost`). The other five takes have
their voice track (`~/Projects/music/code/renders/ace/nurdnew/*_vox.wav`).
The human: "we can try some more of the vocal stuff after a reboot later
on". So: b20's split, and any new takes, after the reboot. A reboot empties
the scratchpad in `/tmp`; what must last is in `data/` and in
`~/Projects/music/code/renders/ace/nurdnew/`.

## Lessons for the skill

One bullet each: what, the source, "Badge: yes/no", "Belongs: <file>".

- A new folder under /sd: `fs_upload` fails with "Requested file/resource not
  found". Without `fs_mkdir`, start the app once: it makes its own folder.
  Source: the first install here. Badge: yes. Belongs: the badge tools' notes.
- An `fs_upload` can time out half way ("Receive timed out"), and the next one
  then fails with "Invalid sync"; the one after works. Check the sizes with
  `fs_list`. Source: the first install here. Badge: yes. Belongs: the same.
- An overlay picture that stands one pixel over the panel's edge is left out
  by `ppa_overlay.c`, without a word. Let the desktop build warn. Source:
  `desktop/story.c`. Badge: no. Belongs: the overlay's notes.
- The PC bench as a budget: the ratio to the badge is the project's own, not a
  constant. PonyCamp's story: 0.77 ms on the desktop, 32.6 on the badge, 42
  times. This one: 0.41 and 28.55, 70 times; 0.46 and 33.9 with all of
  version 2, 74 times. Measure it once on the badge, then use it. Source: the
  probes of 2026-12-19. Badge: yes. Belongs: diagnostics.md.
- A wet street as a pass over the finished picture (`wet_street`,
  `src/stage.c`): 1.5 ms a core at 400x240, 0.9 at 320x192. Where the ground
  is seen comes from the depth: it is the plane y = 0. Source: the probe of
  version 2. Badge: yes. Belongs: display.md.
- The near plane's corners: a flying camera 0.25 m before the near plane and
  90 degrees wide sees through a wall at 0.32 m. 0.43 m off is enough. Source:
  `air[]`, `src/story.c`. Badge: played. Belongs: display.md.
- A store app that brings its data: the files come to the app's own folder, so
  look there first. Test that layout before the pull request. Source: 2.1.0.
  Badge: yes. Belongs: packaging.md.
- Sound that follows a film made of time only: queue each picture what starts
  in [last picture + lookahead, this picture + lookahead) with its exact delay,
  mix with integer sums, and reset nothing but on a jump. Then an offline
  render at a fixed picture rate is the same to the bit twice and from any
  start, if the effects are made in chunks of their own and not in the
  caller's blocks (a short block made the bangs' slow points run on past its
  end: 882-frame blocks gave bangs 0.7 % fast with a step each 20 ms). Two
  traps found by numbers, not ears: envelopes that decay by
  multiplying go into denormal floats and cost 10 times more (flush them per
  block), and `fmaxf`, `fminf` and `lrintf` without -ffast-math are calls into
  libm. Source: `src/sfx.c`, callgrind. Badge: not yet measured (`BENCH sfx`).
  Belongs: audio.md.
- FAT on the badge does not rename onto a name that exists (FatFs
  `f_rename` gives FR_EXIST), so "write a temp file, rename it over the old
  one" is not atomic there: rename, and if that fails remove and rename, and
  on reading take the `.tmp` when the real file is missing. Source:
  `save_scores`, `src/arcade.c`. Badge: not yet tried. Belongs: storage.md.
- A 3 x 5 pixel font: M, N and W need 4 or 5 dots of width, else "GAME OVER"
  reads "GAHE OUER" and "NEW" "NEH". Look at the picture, not the bitmap.
  Source: `glyph`, `src/arcade.c`. Badge: no. Belongs: display.md.
- Thin additive smoke in RGB565 turns green: at a low strength the 6 bits of
  green outlast the 5 of red and blue. Give such a colour less green than
  grey (0.84, 0.75, 0.87). Source: the carbide's smoke, `src/story.c`. Badge:
  no. Belongs: display.md.
