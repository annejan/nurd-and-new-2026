# NURD AND NEW 2026

A real-time 3D demo for the Tanmatsu badge (ESP32-P4, no GPU). It is the
invitation to [NURD AND NEW 2026](https://nurdspace.nl/NURD_AND_NEW_2026),
28 December 2026 - 3 January 2027, at NURDspace, Het Volkshuis, Vergersweg
22-24, Wageningen. One nurd with a backpack finds a doorbell that does not
work, a door that opens and a bar that is a rainbow: 2 minutes and 46 seconds,
one song. Bring your own chaos.

[![Live on the badge: midnight, with the LEDs in the fireworks' colour](https://i.ytimg.com/vi/-QjLJ6drFfU/hqdefault.jpg)](https://youtu.be/-QjLJ6drFfU)

Watch it live on the badge: <https://youtu.be/-QjLJ6drFfU>

## What is in it

- The space to its real floor plan, from its own
  [3D model](https://github.com/NURDspace/nurdspace-vr) and a street photo,
  with light baked by Blender's Cycles. Each texel holds two pictures of the
  light: the lamps, and the party or the flash of the fireworks.
- Eight people and a cat on skeletons, drawn and moved by code. The cat has no
  opinion on the new year.
- Windows that mirror who knocks on them, a wet street, snow, screens that
  move, an arcade game that plays itself.
- The badge's six LEDs and the light behind its keyboard play along: the
  knocks, the rainbow bar, the countdown, the fireworks, the carbide.
- The card counts the days that are left. Press keys there: every key is a
  rocket. C: carbid. On New Year's Eve start it after 23:30: every badge
  counts down to the real midnight together.
- About 29 pictures a second on the badge, with the renderer of the PonyCamp
  demo 2027 (`src/stage.c`): both cores, tiles
  in internal RAM. The picture is 400x240 or 320x192; the PPA scales it to the
  800x480 panel and puts the words on top at full resolution.
- A song made with ACE-Step 1.5, streamed from the SD card (IMA ADPCM).

## New in 3.2

- Three of the crowd light sparklers after midnight.
- In the flight (F) you are a small FPV drone: the windows, the desk screens
  and the arcade machine mirror you.
- B shoots a cork from the drone. It bounces, and who is hit says hello. After
  the film, B opens another bottle of bubbly.
- The cat sits on the bar. Go to it and press E.
- Press T, in the film or in the flight, for a tour of how the effects work.
  T again is the next step. Steer, and you fly on from there.

## New in 3.0.0

- On New Year's Eve, start it between 23:30 and midnight. The badge gets the
  time over Wi-Fi, waits with a clock and starts the film so that the
  countdown ends at the real midnight. Every badge in the room does the same.
  After midnight the badges fire party rockets together.
- Fireworks you can hear: whistles, bangs on the beat, crackle. Also the
  doorbell, the door latch, the knocks, the cork of the bubbly.
- Carbide: it goes off in the film, and C fires it yourself.
- Oliebollen on the bar, the bubbly in close-up at midnight, a camera over the
  roof and "2027" in fireworks.
- The desk screens and the arcade mirror the room.
- The arcade machine is a game. Press F to fly, go to the machine, press E.
  Arrows and space to play, Esc back to the flight. The high scores stay on
  the card.
- `./desktop/story --party`: the party, full screen, for the screen at the bar.

## Build

The badge (ESP-IDF 6.0.2, badge-bsp 2.0.3):

    git submodule update --init
    make build DEVICE=tanmatsu
    make install DEVICE=tanmatsu

The desktop (SDL2), same C code:

    make -C desktop
    ./desktop/story               # Esc quits
    ./desktop/story --badge       # with the LEDs, the keyboard's light, the days to go and the rockets
    ./desktop/story --bench
    ./desktop/story --shot 155 card.ppm

The video:

    ./desktop/story --large --video 25 | ffmpeg -f rawvideo -pix_fmt rgb24 -s 800x480 -r 25 -i - \
        -i data/story/music.flac -c:v libx264 -crf 20 -pix_fmt yuv420p -c:a aac -b:a 192k -t 166 story.mp4

## Data

The data is not in this repository. Download
[nurdnew2026.zip](https://annejan.com/media/nurdnew2026.zip) (11 MB):

- The badge: install the app from the store, its data comes along. Or unzip the
  download in the root of the SD card: all is in `/sd/apps/com.annejan.nurdandnew2026/`.
- The desktop: put its `set.bin`, `crew.bin`, `logo.ov`, `title.ov` and
  `music.wav` in `data/story/`.

Or make it yourself, in `data/story/`:

| File | From |
|---|---|
| `set.bin` | `blender -b --factory-startup --python tools/space/bake.py -- $PWD/data/bake all 1 0` (about 5 minutes on 16 cores), then `python3 tools/space/pack.py data/bake data/story` |
| `crew.bin` | `python3 tools/space/crew.py data/story/crew.bin` |
| `logo.ov`, `title.ov` | `tools/look.py` makes the pictures, `tools/img2ov.py` packs them |
| `music.wav`, `music.flac` | `python3 tools/space/song.py cut a1` |

`make zip` makes the download from `data/story/` and a release build.

All places are in `tools/space/places.py`; it makes `src/places.h`.

## Licence

Code MIT, fonts OFL-1.1 (Jersey 10, Barlow Semi Condensed), small files
CC0-1.0. See `REUSE.toml`.
