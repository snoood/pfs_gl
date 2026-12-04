#!/usr/bin/env python3
"""Compose the walk demo's background music: a short, seamlessly looping
chiptune (original), rendered to WAV and encoded to OGG Vorbis.

    python3 make_music.py          # writes theme.ogg (needs oggenc)

Square-wave lead, triangle bass, noise hi-hats, 112 BPM, 8 bars.
The loop length is an exact number of samples so it repeats cleanly.
"""
import math, os, random, struct, subprocess, wave

HERE = os.path.dirname(os.path.abspath(__file__))
RATE = 44100
BPM = 112
STEP = 60.0 / BPM / 4                     # sixteenth note
STEPS = 8 * 16                            # 8 bars
N = int(round(STEPS * STEP * RATE))

def hz(note):                             # MIDI note -> Hz
    return 440.0 * 2 ** ((note - 69) / 12)

# Chords per bar (root MIDI note, minor?), arpeggiated by the lead.
CHORDS = [(57, True), (53, False), (48, False), (55, False),
          (57, True), (53, False), (55, False), (52, False)]   # Am F C G Am F G E
MELODY = [  # (step, midi, length in steps) - a simple hook over the chords
    (0, 76, 3), (3, 74, 1), (4, 72, 2), (6, 74, 2), (8, 76, 4), (12, 79, 4),
    (16, 77, 3), (19, 76, 1), (20, 74, 4), (24, 72, 4), (28, 69, 4),
    (32, 72, 3), (35, 74, 1), (36, 76, 2), (38, 79, 2), (40, 76, 6), (46, 74, 2),
    (48, 74, 3), (51, 72, 1), (52, 71, 4), (56, 67, 4), (60, 71, 4),
]
MELODY = MELODY + [(s + 64, n, l) for s, n, l in MELODY[:-3]] + [(112, 76, 4), (116, 75, 4), (120, 71, 8)]

buf = [0.0] * N
rng = random.Random(7)

def add_note(start_step, length_steps, freq, wave_fn, vol, decay):
    s0 = int(start_step * STEP * RATE)
    n = int(length_steps * STEP * RATE)
    ph = 0.0
    for i in range(n):
        idx = (s0 + i) % N                 # wrap: tails fold into the loop start
        t = i / RATE
        env = math.exp(-t * decay) * min(1.0, i / 60.0) * min(1.0, (n - i) / 200.0)
        buf[idx] += wave_fn(ph) * vol * env
        ph = (ph + freq / RATE) % 1.0

square = lambda p: 1.0 if p < 0.5 else -1.0
pulse25 = lambda p: 1.0 if p < 0.25 else -1.0
triangle = lambda p: 4 * abs(p - 0.5) - 1

for bar, (root, minor) in enumerate(CHORDS):
    third = 3 if minor else 4
    arp = [root + 12, root + 12 + third, root + 19, root + 24]
    for k in range(16):                    # arpeggio, sixteenths
        add_note(bar * 16 + k, 1, hz(arp[k % 4]), pulse25, 0.05, 9.0)
    for k in (0, 6, 8, 14):                # bass
        add_note(bar * 16 + k, 2, hz(root - 12), triangle, 0.28, 2.0)
    for k in range(0, 16, 2):              # hi-hat
        s0 = int((bar * 16 + k) * STEP * RATE)
        for i in range(int(0.03 * RATE)):
            buf[(s0 + i) % N] += (rng.random() * 2 - 1) * 0.05 * math.exp(-i / 300.0)

for step, note, length in MELODY:
    add_note(step, length, hz(note), square, 0.09, 1.2)

peak = max(abs(v) for v in buf) or 1.0
wav_path = os.path.join(HERE, "theme.wav")
with wave.open(wav_path, "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(b"".join(struct.pack("<h", int(v / peak * 0.8 * 32767)) for v in buf))
print(f"rendered {N} samples ({N / RATE:.2f}s)")

ogg_path = os.path.join(HERE, "theme.ogg")
subprocess.run(["oggenc", "-Q", "-q", "4", "-o", ogg_path, wav_path], check=True)
os.remove(wav_path)
print("wrote", ogg_path)
