# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
"""The song of the story: measures a take, cuts it to the story, checks it.

    python3 tools/space/song.py measure TAKE.wav [NAME [VOICE.wav]]  the take's numbers, and its block for TAKES
    python3 tools/space/song.py cut [NAME [TAKE.wav]]    data/story/music.wav, music.flac, src/story_song.h
    python3 tools/space/song.py check [NAME [VOICE.wav]] the kick against song_beat, the words against the recogniser

The cut: a few seconds of a winter street (wind, fireworks far away), the
take, and the street again under the end card. NAME is a block of TAKES
below (a0 a1 a2 b0 b1 b2); without it the default, a1. What was set by hand
for a take is in HAND. The takes are
data/takes/nurdnew-NAME.flac, made by
~/Projects/music/code/renders/ace/nurdnew/run.sh (ACE-Step 1.5).

Needs ffmpeg, numpy and scipy. measure and check also need faster-whisper:
run them with ~/Projects/music/code/.venv/bin/python. VOICE.wav is the take's
voice without the band (~/Projects/music/code/sep.py): the recogniser hears
it too, and the better of the two counts.

The words:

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

    [Build, a crowd shouts]
    Ten! Nine! Eight! Seven! Six!
    Five! Four! Three! Two! One!

    [Final Chorus]
    Nurd and New, Nurd and New
    Bring your own chaos, we're waiting for you
    Nurd and New, twenty twenty-seven is new
    Now asbestos free, and there's room for you too

    [Outro]
    First of the month: sleep. Second: the same
    Third of the month: yolo. See you again

Changed from the first version in NOTES.md, for the metre: "sleep a bit
more" (was "sleep some more") and "Third of the month: yolo" (was "Third
day: yolo").
"""

import difflib
import os
import re
import subprocess
import sys

import numpy as np
from scipy import signal

SR = 48000
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# The lines as the screen shows them: text, loud (the chorus), section
LINES = [
    ("Frost on the Vergersweg, late in December", 0, "verse 1"),
    ("One little nurd with a bag to remember", 0, "verse 1"),
    ("Rings at the doorbell, the doorbell is dead", 0, "verse 1"),
    ("So knock on the window, that's what they said", 0, "verse 1"),
    ("A light in the curtain, a key in the door", 0, "pre-chorus"),
    ("There's solder and mate and a bed on the floor", 0, "pre-chorus"),
    ("Nurd and New, Nurd and New", 1, "chorus 1"),
    ("Bring your own chaos, we're waiting for you", 1, "chorus 1"),
    ("Nurd and New, the old year is through", 1, "chorus 1"),
    ("The space is wide open, there's room for you too", 1, "chorus 1"),
    ("Twenty-nine: sleep. Thirty: sleep a bit more", 0, "verse 2"),
    ("Thirty-one: wake up, there's a year at the door", 0, "verse 2"),
    ("The bar is a rainbow, the tap's running cold", 0, "verse 2"),
    ("Somebody buy drinks, or so we are told", 0, "verse 2"),
    ("Ten! Nine! Eight! Seven! Six!", 1, "countdown"),
    ("Five! Four! Three! Two! One!", 1, "countdown"),
    ("Nurd and New, Nurd and New", 1, "chorus 2"),
    ("Bring your own chaos, we're waiting for you", 1, "chorus 2"),
    ("Nurd and New, twenty twenty-seven is new", 1, "chorus 2"),
    ("Now asbestos free, and there's room for you too", 1, "chorus 2"),
    ("First of the month: sleep. Second: the same", 0, "outro"),
    ("Third of the month: yolo. See you again", 0, "outro"),
]
L_VERSE, L_BELL, L_KNOCK, L_DOOR, L_SPACE, L_WEEK, L_BAR, L_COUNT, L_MIDNIGHT, L_OUTRO = 0, 2, 3, 4, 6, 10, 12, 14, 16, 20
# The phrases that must be there, and other ways the recogniser writes them
PHRASES = {
    "the doorbell is dead": [],
    "knock on the window": [],
    "a bed on the floor": [],
    "nurd and new": [],
    "bring your own chaos": [],
    "the bar is a rainbow": [],
    "twenty twenty seven": ["twenty twenty seven's", "two thousand twenty seven"],
    "now asbestos free": ["now as best as free", "now as bestest free", "now asbestos is free", "now as best is free"],
    "yolo": ["yo lo", "you lo"],
}
COUNT = "ten nine eight seven six five four three two one".split()

# ---------------------------------------------------------------- the takes
# TAKES: one block for each take that was measured, as `measure` prints it.
# Seconds in the take. beat: a first beat of a bar. lines: from and to of each
# of LINES, None where the recogniser did not find it. count: the ten numbers.
#
# HAND: what `measure` cannot know, for the takes that were looked at. Each is
# optional:
#   start, stop, fade  the part of the take that is used
#   cuts               [(from, to)] that are left out: whole bars
#   by_hand            {line: (from, to)} where the recogniser was wrong
#   title, verse, bell, knock, key, space, drop, week, rainbow, ten,
#   step_beats, midnight, drop2, outro, card: a cue that is not where its
#                      line begins
#   notes              lines for the header
#   said               {cue: what the header says of it} where it is not the usual
# Without these a cue is where its line begins (T_SPACE and T_MIDNIGHT: the
# bar line nearest to it), and a step of the countdown is as it was heard.
DEFAULT = "a1"
TAKES = {
    "a0": dict(
        bpm=140.018, beat=0.105, length=160.00, sound=(0.00, 157.02),
        lines=[(5.06, 8.40), (11.95, 16.26), (18.78, 23.00), (25.24, 28.80), (28.96, 32.24), (33.68, 37.32), (39.62, 43.45), (43.74, 46.81), (47.06, 50.10), (50.10, 53.80), (66.92, 70.32), (73.77, 77.19), (80.62, 84.16), (86.90, 90.68), (90.68, 94.83), (95.14, 103.04), (103.24, 107.50), (107.78, 111.11), (111.40, 114.51), (114.67, 120.42), (132.92, 136.00), (139.75, 143.69)],
        count=[90.68, 91.74, 92.58, 93.31, 94.15, 95.14, 96.01, 96.83, 97.71, 99.02],
        knock=25.64,
        key=30.86,
    ),
    "a1": dict(
        bpm=139.995, beat=0.071, length=159.60, sound=(0.00, 156.07),
        lines=[(14.30, 16.70), (20.34, 23.62), (27.41, 30.62), (33.92, 37.62), (40.98, 44.18), (44.92, 47.52), (47.52, 51.04), (51.04, 54.40), (54.40, 57.32), (57.86, 63.39), (77.32, 80.22), (83.95, 87.44), (90.16, 95.36), (97.70, 103.70), (104.60, 108.60), (108.88, 112.74), (112.74, 116.20), (116.20, 119.50), (119.50, 122.88), (122.88, 128.08), (142.24, 146.08), (149.09, 153.04)],
        count=[104.60, 105.43, 106.32, 107.05, 107.92, 108.88, 109.74, 110.58, 111.43, 112.29],
        knock=34.22,
        key=42.90,
    ),
    "a2": dict(
        bpm=140.307, beat=0.176, length=159.60, sound=(0.00, 159.60),
        lines=[(14.22, 16.54), (16.54, 20.28), (20.28, 23.40), (23.40, 26.54), (30.16, 33.76), (33.76, 40.23), None, (43.72, 46.76), (48.66, 50.18), (50.76, 56.64), (71.95, 75.04), (75.04, 78.38), (78.38, 81.66), (81.66, 89.08), (89.08, 93.05), (93.38, 97.60), (97.60, 99.90), (100.48, 103.74), (104.36, 105.28), (106.60, 112.30), (128.16, 131.66), (131.93, 135.92)],
        count=[89.08, 89.96, 90.86, 91.61, 92.46, 93.38, 94.24, 95.12, 95.94, 97.08],
        knock=23.86,
        key=32.54,
    ),
    "b0": dict(
        bpm=149.989, beat=0.012, length=159.84, sound=(0.00, 156.79),
        lines=[(6.26, 9.45), (12.70, 15.80), (18.80, 21.90), (22.09, 25.30), (28.58, 31.56), (31.90, 36.80), (41.54, 47.53), (47.97, 51.00), (53.62, 57.03), (57.37, 60.60), (73.52, 76.33), (79.83, 82.59), (86.17, 89.14), (89.43, 92.62), (99.13, 102.78), (103.04, 106.28), (122.38, 124.20), (124.79, 127.78), (127.78, 133.60), (133.96, 137.41), (147.10, 149.85), (150.32, 153.25)],
        count=[99.13, 99.93, 100.78, 101.41, 102.21, 103.04, 103.84, 104.61, 104.74, 106.39],
        knock=22.28,
        key=30.30,
    ),
    "b1": dict(
        bpm=149.675, beat=0.494, length=159.60, sound=(0.00, 157.39),
        lines=[(3.65, 6.66), (10.12, 14.89), (16.52, 19.26), (19.38, 24.02), (24.40, 27.32), (28.22, 33.74), (37.88, 43.08), (43.08, 49.48), (49.66, 54.26), (55.72, 60.06), (76.08, 80.59), (82.17, 86.99), (88.37, 91.36), (91.36, 96.90), (98.16, 101.83), (104.46, 108.68), (110.88, 116.66), (116.66, 121.82), (123.65, 128.14), (129.10, 133.68), (146.08, 149.02), (152.39, 155.44)],
        count=[98.16, 98.92, 99.75, 100.42, 101.20, 104.46, 105.27, 106.14, 106.92, 107.75],
        knock=19.68,
        key=26.20,
    ),
    "b2": dict(
        bpm=149.986, beat=0.072, length=160.00, sound=(0.00, 157.83),
        lines=[(9.04, 12.56), (15.50, 19.10), (21.90, 25.06), (25.06, 28.38), (28.56, 32.34), (32.34, 37.22), (37.22, 43.24), (43.24, 49.86), (49.86, 55.38), (56.06, 63.28), (67.14, 70.40), (73.20, 76.52), (79.32, 82.72), (82.72, 86.00), (87.54, 93.06), (93.72, 100.38), (102.72, 108.66), (108.74, 115.32), (115.32, 119.02), (119.02, 123.20), (141.96, 145.18), (149.00, 151.58)],
        count=[87.54, 88.24, 90.72, 91.46, 92.30, 93.72, 94.72, 95.52, 96.36, 98.98],
        knock=25.44,
        key=31.18,
    ),
}

HAND = {
    "a1": dict(
        # By hand, from the spectrogram, the kicks and the voice alone. Bars are 0.071 + n * 1.71435
        start=6.14,  # a silence of 0.12 s; the four soft bars before it are left out
        title=6.93,  # bar 4: the first kick
        # where the voice comes in. The recogniser was 0.5 s late at lines 0 and 5. At lines 1 and 12 it put the
        # first word in the held last note of the line before, 0.3 and 0.6 s early
        by_hand={0: (13.72, 16.70), 1: (20.62, 23.62), 5: (44.38, 47.52), 12: (90.72, 95.36)},
        space=48.07,  # bar 28
        drop=63.50,  # bar 37: 8 dB up
        rainbow=90.93,  # bar 53: the word "bar", and the kick comes in. "The" is 0.2 s before it
        ten=104.65, step_beats=2,  # bar 61: a kick under each number; the voice is 0.05 s before it
        midnight=113.22,  # bar 66, ten steps after "Ten": "Nurd and NEW" falls on it
        drop2=128.65,  # bar 75: 5 dB up
        card=152.65,  # bar 89: the last eight kicks, under "see you again"
        stop=156.10, fade=0.05,  # the take's own end
        notes=[
            "Both choruses are sung over lighter music: it is at its loudest from T_DROP",
            "and from T_DROP2, without words. T_MIDNIGHT is the first bar line of the last",
            "chorus, one step after \"One\".",
            "The kick is on every beat for 8 bars from T_BELL and for 8 bars from T_BAR, on",
            "every second beat under the countdown, once or twice a bar in the choruses",
            "and the drops. Hardly a kick from T_VERSE to T_BELL, from T_WEEK to T_BAR and",
            "from T_OUTRO to T_CARD.",
        ],
        said={"SPACE": "the first chorus: inside, the music fuller", "BAR": 'the word "bar" of "The bar is a rainbow": the kick comes in'},
    ),
}

# ---------------------------------------------------------------- the cut
LEAD = 5.0  # the street before the first note
TITLE = 1.4  # the title comes, in the lead
CARD = 14.0  # the end card stays this long
OUT = os.path.join(ROOT, "data", "story")
HEADER = os.path.join(ROOT, "src", "story_song.h")


def at(s):
    return int(round(s * SR))


def load(path, sr=SR):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ar", str(sr), "-ac", "2", "-f", "f32le", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).reshape(-1, 2).copy()


# ---------------------------------------------------------------- measuring
def onsets(x, lo, hi):
    """The rise of the log envelope of a band, a number each millisecond."""
    hop = SR // 1000
    band = signal.sosfilt(signal.butter(4, [lo, hi], btype="band", fs=SR, output="sos"), x.mean(1))
    v = np.log(np.sqrt(np.add.reduceat(band**2, np.arange(0, len(band) - hop, hop)) / hop) + 1e-5)
    return np.maximum(np.diff(v), 0)


def tempo(on, near=None):
    """BPM from the autocorrelation of the onsets: the lag of one beat, and of 2, 4 and 8 with it. Then exact:
    the top of the autocorrelation near 8, 32 and 128 beats. With `near`, only the exact part, from there."""
    a = np.convolve(on - on.mean(), np.hanning(9), "same")
    n = 1 << int(np.ceil(np.log2(2 * len(a))))
    f = np.fft.rfft(a, n)
    ac = np.fft.irfft(f * np.conj(f))[: len(a) // 2]
    ac = ac / (len(a) - np.arange(len(ac)))  # a long lag has fewer pairs
    bpm = np.arange(100.0, 200.0, 0.02)
    score = np.zeros(len(bpm))
    for k in (1, 2, 4, 8):
        score += np.interp(k * 60000.0 / bpm, np.arange(len(ac)), ac)
    rough = exact = float(bpm[np.argmax(score)]) if near is None else near
    for k in (8, 32, 128):
        lag = k * 60000.0 / exact
        if lag + 41 >= len(ac):
            break
        i = int(lag) - 40 + int(np.argmax(ac[int(lag) - 40 : int(lag) + 41]))
        y0, y1, y2 = ac[i - 1], ac[i], ac[i + 1]
        exact = k * 60000.0 / (i + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2 + 1e-12))
    return rough, exact


def steady(on, bpm, win=30.0, hop=15.0):
    """The tempo of each 30 s on its own, by the same autocorrelation: how steady the take is."""
    return [tempo(on[int(a * 1000) : int((a + win) * 1000)], bpm)[1] for a in np.arange(0, len(on) / 1000.0 - win + 1, hop)]


def beat_at(on, bpm, a=None, b=None):
    """Seconds of the first beat of the grid: the onsets folded onto one beat, the highest place."""
    beat = 60.0 / bpm
    t = (np.arange(len(on)) + 1) / 1000.0
    m = np.ones(len(on), bool) if a is None else (t >= a) & (t < b)
    hist, edges = np.histogram(t[m] % beat, bins=int(round(beat * 1000)), range=(0, beat), weights=on[m])
    hist = np.convolve(np.r_[hist[-3:], hist, hist[:3]], np.ones(5) / 5, "same")[3:-3]
    return float(edges[np.argmax(hist)] + edges[1] / 2) % beat


def per_beat(x, bpm, first):
    """Loudness in dB of each beat: all of it, and the kick's band."""
    beat = 60.0 / bpm
    lo = signal.sosfilt(signal.butter(4, [35, 150], btype="band", fs=SR, output="sos"), x.mean(1))
    n = int((len(x) / SR - first) / beat)
    db = lambda y: 10 * np.log10(np.mean(y**2) + 1e-10)
    full = np.array([db(x[at(first + k * beat) : at(first + (k + 1) * beat)]) for k in range(n)])
    low = np.array([db(lo[at(first + k * beat) : at(first + (k + 1) * beat)]) for k in range(n)])
    return full, low


def bar_phase(full, low):
    """Which beat of four begins the bars: where the kick or the loudness comes in after two quieter beats."""
    rise = np.zeros(len(full))
    for b in range(2, len(full)):
        rise[b] = max(0.0, low[b] - low[b - 2 : b].mean()) + max(0.0, full[b] - full[b - 2 : b].mean())
    return int(np.argmax([np.sort(rise[k::4])[-6:].sum() for k in range(4)]))


KICK_LATE = 0.001  # what kicks() reads late on a made kick, in seconds: taken off


def kicks(x):
    """Seconds of each kick: where the level of 40 to 110 Hz rises 6 dB or more within 18 ms, to within 18 dB
    of the loudest."""
    hop = SR // 1000
    band = signal.sosfilt(signal.butter(4, [40, 110], btype="band", fs=SR, output="sos"), x.mean(1))
    e = np.add.reduceat(band**2, np.arange(0, len(band) - hop, hop)) / hop
    v = 10 * np.log10(np.convolve(e, np.ones(8) / 8, "same") + 1e-9)
    d = np.zeros(len(v))
    d[6:-12] = v[18:] - v[:-18]
    d[np.roll(v, -20) < v.max() - 18] = 0
    tops, _ = signal.find_peaks(d, height=6, distance=90)
    return tops / 1000.0 - KICK_LATE


def on_grid(t, bpm, first):
    """For each kick near a beat (an eighth of a beat or less): the beat's number, and how late it is in ms."""
    beat = 60.0 / bpm
    n = np.round((t - first) / beat)
    late = (t - first - n * beat) * 1000
    near = np.abs(late) < beat * 125
    return n[near].astype(int), late[near]


def norm(text):
    """The words of a text as they are compared: small letters, numbers as words, nerd as nurd."""
    text = text.lower().replace("-", " ")
    ones = "zero one two three four five six seven eight nine ten".split()
    text = re.sub(r"\b(\d|10)\b", lambda m: ones[int(m.group())], text)
    text = text.replace("2027", "twenty twenty seven").replace("29", "twenty nine").replace("30", "thirty").replace("31", "thirty one")
    w = re.findall(r"[a-z']+", text)
    same = {"nerd": "nurd", "nerds": "nurd", "nurds": "nurd", "nord": "nurd", "matte": "mate"}
    return [same.get(a, a) for a in w]


def hear(x, model="small.en"):
    """[(from, to, word)] of what faster-whisper hears. No prompt: it must not be told the words."""
    import ctranslate2
    from faster_whisper import WhisperModel

    ctranslate2.set_random_seed(2027)  # the same answer each time
    m = WhisperModel(os.environ.get("WHISPER_MODEL", model), device="cpu", compute_type="int8")
    y = signal.resample_poly(x.mean(1), 1, 3).astype(np.float32)
    segs, _ = m.transcribe(y, language="en", vad_filter=False, beam_size=5, condition_on_previous_text=False, temperature=(0.0, 0.2, 0.4, 0.6), word_timestamps=True)
    out = []
    for s in segs:
        for w in s.words or []:
            for a in norm(w.word):
                out.append((float(w.start), float(w.end), a))
    return out


def align(heard):
    """The lines against what was heard: for each line from, to and how many of its words were found."""
    want = [(a, i) for i, (text, _, _) in enumerate(LINES) for a in norm(text)]
    sm = difflib.SequenceMatcher(a=[a for a, _ in want], b=[w for _, _, w in heard], autojunk=False)
    got = {}
    for blk in sm.get_matching_blocks():
        for k in range(blk.size):
            got[blk.a + k] = heard[blk.b + k]
    rows = []
    for i in range(len(LINES)):
        idx = [k for k, (_, li) in enumerate(want) if li == i]
        hit = [got[k] for k in idx if k in got]
        rows.append(dict(n=len(idx), hit=len(hit), t0=max(hit[0][0], hit[0][1] - 1.0) if hit else None, t1=hit[-1][1] if hit else None, first=idx[0] in got, w0=hit[0] if hit else None,
                         words={want[k][0]: got[k] for k in idx if k in got}))
    return rows


class Voice:
    """Where the voice sounds, from the take's voice without the band. The recogniser often begins a line's first
    word too early, in the silence before it: the word's end is right, so the line begins where the voice comes in
    before that end, and not more than a second before it."""

    def __init__(self, v):
        hop = SR // 100
        m = self.m = v.mean(1)
        db = 10 * np.log10(np.add.reduceat(m**2, np.arange(0, len(m) - hop, hop)) / hop + 1e-10)
        on = db > np.percentile(db, 95) - 18
        on = ~self.fill(~self.fill(on, 8), 12)  # a sound under 80 ms is none, a gap under 120 ms is none
        self.on = on

    @staticmethod
    def fill(a, n):
        """Runs of True shorter than n become False."""
        a = a.copy()
        edges = np.flatnonzero(np.diff(np.r_[0, a.astype(int), 0]))
        for i, j in zip(edges[::2], edges[1::2]):
            if j - i < n:
                a[i:j] = False
        return a

    def begin(self, start, end, longest=1.0):
        """The begin of a word that the recogniser puts from start to end."""
        i = min(int(max(end - 0.06, start) * 100), len(self.on) - 1)
        if not self.on[i]:
            near = np.flatnonzero(self.on[max(i - 40, 0) : i + 40])
            if not len(near):
                return start
            i = max(i - 40, 0) + near[np.argmin(np.abs(near - 40))]
        while i > 0 and self.on[i - 1]:
            i -= 1
        return max(i / 100.0, start, end - longest)

    def edge(self, t):
        """Where the voice comes in, nearest to t."""
        e = np.flatnonzero(np.diff(self.on.astype(int)) == 1) + 1
        return float(e[np.argmin(np.abs(e - t * 100))]) / 100.0 if len(e) else t

    def change(self, t, within=0.35):
        """Where the voice changes most quickly, nearest to t: a new syllable, also after a held note. None if
        there is none within `within` seconds. For the lines that were set by hand."""
        if not hasattr(self, "changes"):
            f, tt, z = signal.stft(signal.resample_poly(self.m, 1, 3), SR // 3, nperseg=512, noverlap=512 - 80)  # 5 ms
            mag = np.log1p(50 * np.abs(z[(f > 200) & (f < 5000)]))
            d = np.convolve(np.r_[0, np.maximum(np.diff(mag, axis=1), 0).sum(0)], np.hanning(5) / 2, "same")
            self.changes = tt[signal.find_peaks(d, distance=12, height=np.percentile(d, 90))[0]]
        c = self.changes[np.abs(self.changes - t) <= within]
        return float(c[np.argmin(np.abs(c - t))]) if len(c) else None

    def finish(self, end):
        """The end of a line: where the voice stops, if that is within 1.5 s."""
        i = min(int(end * 100), len(self.on) - 1)
        j = i
        while j < len(self.on) - 1 and self.on[j] and j - i < 150:
            j += 1
        return j / 100.0 if j - i < 150 else end


def find(heard, phrase):
    """Times at which the words of a phrase come one after the other."""
    p = norm(phrase)
    w = [a for _, _, a in heard]
    return [heard[i][0] for i in range(len(w) - len(p) + 1) if w[i : i + len(p)] == p]


def countdown(heard):
    """The longest run of ten, nine ... in order within 30 s: [(number, from, to)]."""
    best = []
    for i, (t, e, w) in enumerate(heard):
        if w not in COUNT:
            continue
        run, k = [(w, t, e)], COUNT.index(w)
        for t2, e2, w2 in heard[i + 1 :]:
            if t2 - t > 30:
                break
            if w2 in COUNT[k + 1 :]:
                k = COUNT.index(w2)
                run.append((w2, t2, e2))
        if len(run) > len(best):
            best = run
    return best


def measure(path, name="take", vox=None):
    """Prints what can be measured of a take: length, tempo, kicks, each bar's loudness, the words, its block."""
    x = load(path)
    secs = len(x) / SR
    thr = 10 ** (-50 / 20)
    loud = np.nonzero(np.abs(x).max(1) > thr)[0]
    on = onsets(x, 40, 8000)
    bpm0, bpm1 = tempo(on)
    bpm = bpm1
    parts = steady(on, bpm)
    b0 = beat_at(on, bpm)
    kt = kicks(x)
    for _ in range(4):  # the kicks say it better: a line through those that are on a beat
        kn, late = on_grid(kt, bpm, b0)
        if len(kn) < 24:
            break
        sel = np.abs(late - np.median(late)) < 40
        fit = np.polyfit(kn[sel], (b0 + kn * 60.0 / bpm + late / 1000)[sel], 1)
        bpm, b0 = 60.0 / fit[0], float(fit[1] % fit[0])
    kn, late = on_grid(kt, bpm, b0)
    beat = 60.0 / bpm
    full, low = per_beat(x, bpm, b0)
    k = bar_phase(full, low)
    down = b0 + k * beat
    m = (len(full) - k) // 4
    fbar = full[k : k + m * 4].reshape(m, 4).mean(1)
    lbar = low[k : k + m * 4].reshape(m, 4).mean(1)
    print(f"{name}: {secs:.2f} s, sound from {loud[0] / SR:.2f} to {loud[-1] / SR:.2f}, peak {20 * np.log10(np.abs(x).max()):.1f} dB, rms {10 * np.log10(np.mean(x**2)):.1f} dB")
    print(f"tempo {bpm0:.2f} by autocorrelation, {bpm1:.3f} by its long lags, {bpm:.3f} by the kicks; each 30 s on its own: {min(parts):.2f} to {max(parts):.2f} ({' '.join(f'{v:.2f}' for v in parts)})")
    print(f"first beat {b0:.3f}, bars begin at {down:.3f} + n * {4 * beat:.4f}")
    if len(kn) >= 8:
        print(f"kicks: {len(kt)} found, {len(kn)} of them on a beat; these are {np.median(late):+.1f} ms from the grid (median), 90 % within {np.percentile(np.abs(late - np.median(late)), 90):.1f} ms of that")
        row, per = [], []
        for i in range(0, m - 7, 8):
            sel = (kn >= k + i * 4) & (kn < k + i * 4 + 32)
            row.append(f"{np.median(late[sel]):+.0f}" if sel.sum() >= 4 else ".")
        for i in range(m):
            per.append(len(set(kn[(kn >= k + i * 4) & (kn < k + i * 4 + 4)])))
        print("the kick against the grid in ms, each 8 bars (. = under 4 kicks): " + " ".join(row))
        print("beats with a kick in each bar: " + "".join(str(v) for v in per))
        print(f"bars with a kick on all four beats: {per.count(4)} of {m}; on one beat or more: {m - per.count(0)}")
    else:
        print(f"kicks: {len(kt)} found, {len(kn)} of them on a beat: too few")
    print("bars: time, loudness dB, kick band dB")
    top = fbar.max()
    for i in range(m):
        print(f"  {i:3d} {down + i * 4 * beat:7.2f} {fbar[i] - top:6.1f} {lbar[i] - lbar.max():6.1f} " + "#" * max(0, int(30 + fbar[i] - top)) + " " + "k" * max(0, int((24 + lbar[i] - lbar.max()) / 2)))
    best = None
    for what, y in [("the take", x)] + ([("the voice alone", load(vox))] if vox else []):
        heard = hear(y)
        print(f"heard in {what}:")
        line, t_last = [], None
        for a, b, w in heard:
            if t_last is not None and a - t_last > 0.6 and line:
                print("  " + " ".join(line))
                line = []
            if not line:
                line.append(f"[{a:6.2f}]")
            line.append(w)
            t_last = b
        print("  " + " ".join(line))
        rows = align(heard)
        hit, n = sum(r["hit"] for r in rows), sum(r["n"] for r in rows)
        print(f"words found in {what}: {hit} of {n} ({100 * hit / n:.0f} %)")
        if best is None or hit > best[0]:
            best = (hit, heard, rows, what)
    hit, heard, rows, what = best
    print(f"the numbers below are of {what}")
    cd = countdown(heard)
    if vox:
        voice = Voice(load(vox))
        for r in rows:
            if r["t0"] is not None:
                r["t0"], r["t1"] = (voice.begin(r["w0"][0], r["w0"][1]) if r["first"] else r["t0"]), voice.finish(r["t1"])
        for key in ("knock", "key"):
            for r in rows:
                if key in r["words"]:
                    a, b, w = r["words"][key]
                    r["words"][key] = (voice.begin(a, b), b, w)
        cd = [(w, voice.begin(t, b, 9.0), b) for w, t, b in cd]  # the last number is held long
        print("the times of the lines and the numbers: where the voice comes in (the voice alone)")
    secn = {}
    for r, (_, _, s) in zip(rows, LINES):
        a = secn.setdefault(s, [0, 0, None])
        a[0] += r["hit"]
        a[1] += r["n"]
        a[2] = r["t0"] if a[2] is None else a[2]
    print("  " + ", ".join(f"{s} {a[0]}/{a[1]}" + (f" at {a[2]:.1f}" if a[2] is not None else "") for s, a in secn.items()))
    for p, others in PHRASES.items():
        f = sorted(t for q in [p] + others for t in find(heard, q))
        print(f'  "{p}": ' + (", ".join(f"{t:.1f}" for t in f) if f else "not found") + ("" if find(heard, p) or not f else " (as another spelling)"))
    print("  countdown: " + (", ".join(f"{w} {t:.2f}" for w, t, _ in cd) if cd else "not found"))
    if len(cd) > 2:
        st = np.diff([t for _, t, _ in cd]) / np.maximum(np.diff([COUNT.index(w) for w, _, _ in cd]), 1)
        print(f"    a step is {np.median(st):.3f} s ({np.median(st) / beat:.2f} beats), from {st.min():.2f} to {st.max():.2f}")
    print(f'    "{name}": dict(')
    print(f"        bpm={bpm:.3f}, beat={down:.3f}, length={secs:.2f}, sound=({loud[0] / SR:.2f}, {loud[-1] / SR:.2f}),")
    for r, nxt in zip(rows, rows[1:]):
        if r["t0"] is not None and nxt["t0"] is not None:
            r["t1"] = min(r["t1"], nxt["t0"])
    print("        lines=[" + ", ".join("None" if r["t0"] is None else f"({r['t0']:.2f}, {r['t1']:.2f})" for r in rows) + "],")
    print("        count=[" + ", ".join(f"{t:.2f}" for _, t, _ in cd) + "],")
    for key, (li, word) in dict(knock=(L_KNOCK, "knock"), key=(L_DOOR, "key")).items():
        if word in rows[li]["words"]:
            print(f"        {key}={rows[li]['words'][word][0]:.2f},")
    print("    ),")


# ---------------------------------------------------------------- the street
def wind(seconds, rng):
    """Wind in a street: two bands of noise, each with gusts of its own."""
    n = at(seconds)
    t = np.arange(n) / SR
    y = np.zeros((n, 2), np.float32)
    both = rng.standard_normal(n)
    for ch in range(2):
        w = 0.7 * both + 0.5 * rng.standard_normal(n)
        for lo, hi, gain, power in ((70, 380, 1.0, 1.0), (500, 1100, 0.22, 2.0)):
            knots = rng.uniform(0.15, 1.0, int(seconds / 1.1) + 3)
            gust = np.interp(t, np.arange(len(knots)) * 1.1, knots)
            gust = signal.sosfiltfilt(signal.butter(2, 1.2, fs=SR, output="sos"), gust)
            y[:, ch] += (signal.sosfilt(signal.butter(2, [lo, hi], btype="band", fs=SR, output="sos"), w) * gain * np.clip(gust, 0, 1) ** power).astype(np.float32)
    return y / np.abs(y).max()


def pops(seconds, rng, gap):
    """Fireworks far away: a dull thump, its echo off the houses, sometimes a crackle after it."""
    y = np.zeros((at(seconds) + SR, 2), np.float32)
    t = rng.uniform(0.3, 0.9)
    while t < seconds - 0.8:
        pan, g = rng.uniform(0.15, 0.85), rng.uniform(0.3, 1.0)
        d = rng.uniform(0.10, 0.22)
        q = np.arange(at(0.9)) / SR
        thump = rng.standard_normal(len(q)) * np.exp(-q / d) * np.minimum(q / 0.004, 1)
        thump = signal.sosfilt(signal.butter(2, [45, rng.uniform(260, 520)], btype="band", fs=SR, output="sos"), thump)
        one = thump / np.abs(thump).max() * g
        if rng.random() < 0.45:  # a crackle: many small ones
            c = np.zeros(len(q))
            for u in rng.uniform(0.18, 0.75, int(rng.integers(12, 40))):
                i = at(u)
                m = min(at(0.012), len(c) - i)
                c[i : i + m] += rng.standard_normal(m) * np.exp(-np.arange(m) / (0.002 * SR)) * rng.uniform(0.2, 1)
            c = signal.sosfilt(signal.butter(2, [1400, 3800], btype="band", fs=SR, output="sos"), c)
            one = one + c / (np.abs(c).max() + 1e-9) * g * 0.22
        i = at(t)
        for delay, eg in ((0.0, 1.0), (rng.uniform(0.21, 0.34), 0.28)):
            j = i + at(delay)
            m = min(len(one), len(y) - j)
            y[j : j + m, 0] += (one[:m] * eg * (1 - pan)).astype(np.float32)
            y[j : j + m, 1] += (one[:m] * eg * pan).astype(np.float32)
        t += rng.uniform(0.35, 1.0) * gap
    return y[: at(seconds)] / np.abs(y).max()


def fade(y, a=0.0, b=0.0):
    y = y.copy()
    if a:
        y[: at(a)] *= np.linspace(0, 1, at(a), dtype=np.float32)[:, None]
    if b:
        y[-at(b) :] *= np.linspace(1, 0, at(b), dtype=np.float32)[:, None]
    return y


def place(out, y, t, gain=1.0):
    i = at(t)
    n = min(len(y), len(out) - i)
    out[i : i + n] += y[:n] * gain


# ---------------------------------------------------------------- the cut
class Plan:
    """A take's block, and its times moved to the song as it is cut."""

    def __init__(self, name):
        self.name, self.t = name, dict(TAKES[name], **HAND.get(name, {}))
        t = self.t
        self.bpm, self.bar = t["bpm"], 240.0 / t["bpm"]
        self.start = t.get("start", 0.0)
        self.stop = t.get("stop", t["sound"][1])
        self.cuts = t.get("cuts", [])  # spans of the take that are left out: whole bars
        self.lines = [t.get("by_hand", {}).get(i, ln) for i, ln in enumerate(t["lines"])]

    def to_song(self, s):
        """A second of the take, in the song."""
        return LEAD + s - self.start - sum(min(b, s) - a for a, b in self.cuts if s > a)

    def bar_line(self, s):
        """The bar line of the take nearest to s."""
        return self.t["beat"] + round((s - self.t["beat"]) / self.bar) * self.bar

    def line(self, i, what):
        got = self.lines[i]
        if got is None:
            raise SystemExit(f"take {self.name}: line {i} ({LINES[i][0]!r}) was not found: give {what}= in HAND")
        return got[0]

    def step(self):
        """Seconds between two numbers of the countdown: whole beats if the block says so, else as it was heard."""
        if "step_beats" in self.t:
            return self.t["step_beats"] * 60.0 / self.bpm
        n = self.t["count"]
        return (n[-1] - n[0]) / max(len(n) - 1, 1)

    def ten(self):
        """ "Ten": with a step of whole beats, the begin that fits all numbers that were heard best."""
        t = self.t
        if "ten" in t:
            return t["ten"]
        if "step_beats" in t and len(t["count"]) == 10:
            return float(np.median([c - i * self.step() for i, c in enumerate(t["count"])]))
        return t["count"][0]

    def counts(self):
        """The ten numbers, in the take: as they were heard, or on the grid if not all ten were."""
        c = self.t["count"]
        return c if len(c) == 10 else [self.ten() + n * self.step() for n in range(10)]

    def cues(self):
        t, ln = self.t, self.lines
        c = {}
        c["VERSE"] = t.get("verse") or self.line(L_VERSE, "verse")
        c["BELL"] = t.get("bell") or self.line(L_BELL, "bell")
        c["KNOCK"] = t.get("knock") or self.line(L_KNOCK, "knock")
        c["DOOR"] = t.get("key") or self.line(L_DOOR, "key") + 0.45 * self.bar
        c["SPACE"] = t.get("space") or self.bar_line(self.line(L_SPACE, "space"))
        c["WEEK"] = t.get("week") or self.line(L_WEEK, "week")
        c["BAR"] = t.get("rainbow") or self.line(L_BAR, "rainbow")
        c["COUNT"] = self.ten()
        c["MIDNIGHT"] = t.get("midnight") or self.bar_line(self.line(L_MIDNIGHT, "midnight"))
        if "title" in t:
            c["TITLE"] = t["title"]
        # a take without drops of its own: the chorus is the drop, so that the story compiles with any take
        c["DROP"] = t.get("drop") or c["SPACE"]
        c["DROP2"] = t.get("drop2") or c["MIDNIGHT"]
        c["OUTRO"] = t.get("outro") or self.line(L_OUTRO, "outro")
        c["CARD"] = t.get("card") or (ln[L_OUTRO + 1][1] if ln[L_OUTRO + 1] else c["OUTRO"] + 4 * self.bar) + 0.5 * self.bar
        return {k: self.to_song(v) for k, v in c.items()}

    def words(self):
        rows = []
        for (text, loud, sect), got in zip(LINES, self.lines):
            if sect == "countdown" or got is None:
                continue
            rows.append([self.to_song(got[0]), self.to_song(got[1]), text, loud])
        for r, nxt in zip(rows, rows[1:] + [None]):
            r[1] = min(max(r[1] + 0.6, r[0] + 2.0), r[0] + 5.0)  # the recogniser holds a line's last word too long
            if nxt:
                r[1] = min(r[1], nxt[0] - 0.10)
        return rows

    def t0(self):
        """The first bar line of the song at or after the first note."""
        b = self.to_song(self.t["beat"])
        return b - np.floor((b - LEAD) / self.bar + 1e-6) * self.bar


def body_of(plan, x):
    """The take from start to stop, without the spans that are cut."""
    parts, a = [], plan.start
    for c0, c1 in plan.cuts + [(plan.stop, plan.stop)]:
        parts.append(fade(x[at(a) : at(c0)], 0.004 if parts else 0.0, 0.004))
        a = c1
    return np.concatenate(parts)


def cut(name, src):
    plan = Plan(name)
    x = load(src)
    body = fade(body_of(plan, x), 0.0, plan.t.get("fade", 0.3))
    cue = plan.cues()
    music_end = LEAD + len(body) / SR
    total = float(np.ceil(max(music_end + 4.0, cue["CARD"] + CARD)))
    out = np.zeros((at(total), 2), np.float32)
    place(out, body, LEAD, 0.89 / np.abs(body).max())
    rng = np.random.default_rng(2027)
    # the street before the first note, and again when the music is over
    place(out, fade(wind(LEAD + 2.5, rng), 0.8, 2.5), 0, 0.050)
    place(out, fade(pops(LEAD - 0.3, rng, 1.6), 0.0, 0.3), 0, 0.16)
    back = music_end - 3.0
    place(out, fade(wind(total - back - 0.3, rng), 3.0, 3.0), back, 0.050)
    place(out, fade(pops(total - back - 0.3, rng, 0.8), 2.5, 3.0), back, 0.20)
    out *= 0.89 / np.abs(out).max()
    os.makedirs(OUT, exist_ok=True)
    wav, flac = os.path.join(OUT, "music.wav"), os.path.join(OUT, "music.flac")
    # the badge's: small; and a good one for the videos
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str(SR), "-ac", "2", "-i", "-", "-ar", "22050", "-ac", "1", "-c:a", "adpcm_ima_wav", wav,
                    "-ar", "48000", "-ac", "2", flac], input=out.astype("<f4").tobytes(), check=True)
    open(HEADER, "w").write(header(plan, cue, total))
    print(f"take {name}: music from {LEAD:.2f} to {music_end:.2f}, length {total:.2f} s; {wav}, {flac}, {HEADER}")
    for k, v in sorted(cue.items(), key=lambda kv: kv[1]):
        print(f"  T_{k:9s}{v:7.2f}")
    print(f"  count step {plan.step():.3f}, grid from {plan.t0():.3f}, bar {plan.bar:.4f}")


SAID = {
    "TITLE": "the title comes",
    "VERSE": "the first line; the nurd walks up",
    "BELL": '"Rings at the doorbell"',
    "KNOCK": '"knock on the window"',
    "DOOR": '"a key in the door"',
    "SPACE": "the first chorus: inside, the music at full",
    "WEEK": 'verse 2: "Twenty-nine: sleep"',
    "BAR": '"The bar is a rainbow"',
    "COUNT": '"Ten"',
    "COUNT_STEP": "seconds between two numbers",
    "MIDNIGHT": "the last chorus: the first fireworks",
    "DROP": "the first drop: no words",
    "DROP2": "the last drop: no words, the music at its loudest",
    "OUTRO": '"First of the month: sleep"',
    "CARD": "the end card",
    "END": "black",
}


def header(plan, cue, total):
    f = lambda v: f"{v:.2f}f"
    said = dict(SAID, **plan.t.get("said", {}))
    for k, same in (("drop", "SPACE"), ("drop2", "MIDNIGHT")):
        if k not in plan.t:
            said[k.upper()] = f"not set for this take: the same as T_{same}"
    val = dict(dict(TITLE=TITLE), **cue, COUNT_STEP=plan.step(), END=total)
    o = ["// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer", "// SPDX-License-Identifier: MIT", "//",
         "// What the story needs to know of its song (data/story/music.wav): the beat,",
         "// the moments things happen on, the words and when they are sung. Seconds.",
         f"// Made by tools/space/song.py from take {plan.name}: change it there."]
    o += ["// " + a for a in plan.t.get("notes", [])]
    o += ["", "#pragma once", "", f"#define BPM {plan.bpm:.3f}f", "#define BAR (240.0f / BPM)", f"#define SONG_T0 {plan.t0():.3f}f  // the first bar line", ""]
    for k in ("TITLE", "VERSE", "BELL", "KNOCK", "DOOR", "SPACE", "DROP", "WEEK", "BAR", "COUNT", "COUNT_STEP", "MIDNIGHT", "DROP2", "OUTRO", "CARD", "END"):
        if k in val:
            o.append(f"#define {'T_' + k:13s}{(f'{val[k]:.4f}f' if k == 'COUNT_STEP' else f(val[k])):9s} // {said[k]}")
    o += ["", "// Beats since the first bar line: a whole number on each beat of the music, a", "// multiple of four on each bar line",
          "static inline float song_beat(float t) {", "    return (t - SONG_T0) * (BPM / 60.0f);", "}", "",
          "// Where each word of the countdown begins, from ten to one: an s begins early."]
    o += ["// The beat under number n is at T_COUNT + n * T_COUNT_STEP: show the numbers there"] if "step_beats" in plan.t else [
          "// The numbers are not on the beat in this take: show them at these times"]
    o += ["static const float song_count[10] = {" + ", ".join(f(plan.to_song(c)) for c in plan.counts()) + "};", "",
          "// The countdown is not in the words: the story shows its numbers", "static const struct {", "    float       from, to;", "    const char* text;", "    int         loud;", "} song_words[] = {"]
    for a, b, text, loud in plan.words():
        o.append(f'    {{{f(a)}, {f(b)}, "{text}", {loud}}},')
    o += ["};", "#define WORDS ((int)(sizeof(song_words) / sizeof(song_words[0])))", ""]
    return "\n".join(o)


# ---------------------------------------------------------------- the check
HARNESS = r"""
#include <stdio.h>
#include "story_song.h"
int main(void) {
    printf("BPM %f\nT0 %f\nEND %f\nCOUNT %f\nSTEP %f\n", BPM, SONG_T0, T_END, T_COUNT, T_COUNT_STEP);
    printf("COUNTS"); for (int i = 0; i < 10; i++) printf(" %f", song_count[i]); printf("\n");
    printf("CUES %f %f %f %f %f %f %f %f %f %f %f %f %f\n", T_TITLE, T_VERSE, T_BELL, T_KNOCK, T_DOOR, T_SPACE, T_WEEK, T_BAR, T_COUNT, T_MIDNIGHT, T_OUTRO, T_CARD, T_END);
    for (int i = 0; i < WORDS; i++) printf("W %f %f %d %s\n", song_words[i].from, song_words[i].to, song_words[i].loud, song_words[i].text);
    float t;
    while (scanf("%f", &t) == 1) printf("B %f\n", song_beat(t));
    return 0;
}
"""


def ask_header(times):
    """What src/story_song.h says, through a C compiler: its numbers, its words, song_beat of each of times."""
    import tempfile

    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, "h.c"), "w").write(HARNESS)
        subprocess.run(["cc", "-Wall", "-Werror", "-I", os.path.dirname(HEADER), "-o", os.path.join(d, "h"), os.path.join(d, "h.c")], check=True)
        r = subprocess.run([os.path.join(d, "h")], input=" ".join(f"{t:.5f}" for t in times), capture_output=True, text=True, check=True).stdout.splitlines()
    num = {a.split()[0]: float(a.split()[1]) for a in r if a.split()[0] not in ("W", "B", "CUES", "COUNTS")}
    num["COUNTS"] = [float(v) for a in r if a.startswith("COUNTS") for v in a.split()[1:]]
    cues = [float(v) for a in r if a.startswith("CUES") for v in a.split()[1:]]
    words = [(float(a.split()[1]), float(a.split()[2]), int(a.split()[3]), a.split(None, 4)[4]) for a in r if a.startswith("W ")]
    beats = [float(a.split()[1]) for a in r if a.startswith("B ")]
    return num, cues, words, beats


def check(name, vox=None):
    """Reads data/story/music.wav and src/story_song.h again, as the badge gets them. With the take's voice
    alone, cut as the take was, a line begins where the voice comes in."""
    x = load(os.path.join(OUT, "music.wav"))
    num, cues, words, _ = ask_header([])
    bad = 0
    print(f"music.wav: {len(x) / SR:.2f} s, T_END {num['END']:.2f}; the last 0.2 s: peak {np.abs(x[-at(0.2):]).max():.4f}")
    bad += abs(len(x) / SR - num["END"]) > 0.2 or np.abs(x[-at(0.2) :]).max() > 0.004
    if cues != sorted(cues):
        bad += 1
        print("the cues are NOT in order")
    for (a, b, _, text), nxt in zip(words, words[1:] + [None]):
        if b <= a or (nxt and nxt[0] < b):
            bad += 1
            print(f"words overlap at {a:.2f}: {text}")
    # the kicks are found without the grid; song_beat of each comes from the header, through the C compiler
    kt = kicks(x)
    beat = 60.0 / num["BPM"]
    sb = np.array(ask_header(kt)[3])
    err = (sb - np.round(sb)) * beat * 1000
    near = np.abs(err) < beat * 125
    bar = np.floor(np.round(sb) / 4).astype(int)
    print(f"the kick against song_beat: {len(kt)} kicks, {near.sum()} within an eighth of a beat of a whole number: these {np.median(err[near]):+.1f} ms (median), 90 % within {np.percentile(np.abs(err[near]), 90):.1f} ms")
    print("five places of four bars, each the one with the most kicks in its fifth of the song:")
    for part in np.array_split(np.arange(bar[near].min(), bar[near].max() + 1), 5):
        count = [int((near & (bar >= i) & (bar < i + 4)).sum()) for i in part]
        i = int(part[int(np.argmax(count))])
        sel = near & (bar >= i) & (bar < i + 4)
        ok = sel.sum() >= 4 and abs(np.median(err[sel])) <= 30
        bad += not ok
        print(f"  bar {i:3d} at {num['T0'] + i * 4 * beat:7.2f} s: {sel.sum():2d} kicks on its 16 beats, {np.median(err[sel]) if sel.any() else 0:+6.1f} ms median, {np.abs(err[sel]).max() if sel.any() else 0:5.1f} ms the worst one{'' if ok else '  NOT GOOD'}")
    # the words: heard again in the cut, the line's begin where the voice comes in
    heard = hear(x)
    rows = align(heard)
    voice = Voice(np.concatenate([np.zeros((at(LEAD), 2), np.float32), body_of(Plan(name), load(vox))])) if vox else None
    hand = Plan(name).t.get("by_hand", {})
    print("the words: the header's time, the recogniser's" + (", where the voice comes in" if vox else "") + ", the difference:")
    k, worst, late = 0, 0.0, []
    for i, (text, _, sect) in enumerate(LINES):
        if sect == "countdown":
            continue
        if k >= len(words) or words[k][3] != text:
            print(f"  not in the header: {text}")
            continue
        a, got = words[k][0], rows[i]
        k += 1
        if i in hand:  # the recogniser was wrong here: the voice itself must say it
            t = voice.change(a) if voice else None
            if t is not None:
                late.append(t - a)
            print(f"  {a:7.2f}      --" + (f" {t:7.2f} {t - a:+6.2f}" if t is not None else "     --") + f"  {text}  (set by hand" + (": the nearest change in the voice)" if voice else ")"))
            bad += bool(voice) and t is None
            continue
        if got["t0"] is None or not got["first"]:
            if voice:  # the voice alone can say it
                t = voice.edge(a)
                late.append(t - a)
            print(f"  {a:7.2f}      --" + (f" {t:7.2f} {t - a:+6.2f}" if voice else "     --") + f"  {text}  (its first word was not heard: {got['hit']}/{got['n']} words)")
            continue
        t = voice.begin(got["w0"][0], got["w0"][1]) if voice else got["t0"]
        late.append(t - a)
        print(f"  {a:7.2f} {got['t0']:7.2f}" + (f" {t:7.2f}" if voice else "") + f" {t - a:+6.2f}  {text}  ({got['hit']}/{got['n']})")
    late = np.abs(late)
    print(f"  {len(late)} of {len(words)} lines: the worst {late.max():.2f} s, {int((late <= 0.3).sum())} within 0.3 s")
    bad += int((late > 1.0).sum())
    cd = countdown(heard)
    if cd:
        print("the countdown: heard, T_COUNT + n * T_COUNT_STEP, the difference; song_count[n], the difference:")
        for w, t, e in cd:
            n = COUNT.index(w)
            t = voice.begin(t, e, 9.0) if voice else t
            print(f"  {w:6s}{t:7.2f} {num['COUNT'] + n * num['STEP']:7.2f} {t - num['COUNT'] - n * num['STEP']:+6.2f}   song_count {num['COUNTS'][n]:7.2f} {t - num['COUNTS'][n]:+6.2f}")
    print("GOOD" if not bad else f"{bad} things NOT GOOD")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    arg = sys.argv[2:] + [None] * 3
    if cmd == "measure" and arg[0]:
        measure(arg[0], arg[1] or os.path.basename(arg[0]).rsplit(".", 1)[0], arg[2])
    elif cmd == "cut":
        cut(arg[0] or DEFAULT, arg[1] or os.path.join(ROOT, "data", "takes", f"nurdnew-{arg[0] or DEFAULT}.flac"))
    elif cmd == "check":
        check(arg[0] or DEFAULT, arg[1])
    else:
        raise SystemExit(__doc__)
