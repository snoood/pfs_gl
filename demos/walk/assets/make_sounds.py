#!/usr/bin/env python3
"""Make the walk demo's sound effects (original, synthesised).

    python3 make_sounds.py     # writes chime.wav and boom.ogg (needs oggenc)

chime.wav  gem pickup: two quick bell-ish notes, 22050 Hz mono 16-bit WAV.
boom.ogg   explosion: low thump + filtered noise, 44100 Hz mono OGG. Its
           attack peaks near full scale, so the demo uses it to show the
           trigger flag (flag -> screen shake + flash).
"""
import math, os, random, struct, subprocess, wave

HERE = os.path.dirname(os.path.abspath(__file__))

def write_wav(path, rate, samples):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, int(s * 32767)))) for s in samples))

# --- chime ---------------------------------------------------------------
rate = 22050
out = []
for freq, length in ((1318.5, 0.07), (1975.5, 0.22)):      # E6 then B6
    n = int(length * rate)
    for i in range(n):
        t = i / rate
        env = min(1.0, i / 40) * math.exp(-t * 14)
        out.append(0.55 * env * (math.sin(2 * math.pi * freq * t) + 0.3 * math.sin(4 * math.pi * freq * t)))
write_wav(os.path.join(HERE, "chime.wav"), rate, out)

# --- boom ----------------------------------------------------------------
rate = 44100
rng = random.Random(3)
n = int(1.1 * rate)
out, lp = [], 0.0
for i in range(n):
    t = i / rate
    env = min(1.0, i / 60) * math.exp(-t * 4.5)
    thump = math.sin(2 * math.pi * (55 + 90 * math.exp(-t * 18)) * t) * math.exp(-t * 7)
    lp += (rng.uniform(-1, 1) - lp) * (0.25 * math.exp(-t * 3) + 0.03)   # darkening noise
    out.append(0.95 * env * (0.65 * thump + 0.6 * lp * 2.2))
peak = max(abs(s) for s in out)
out = [s * 0.95 / peak for s in out]
tmp = os.path.join(HERE, "boom.tmp.wav")
write_wav(tmp, rate, out)
subprocess.run(["oggenc", "-Q", "-q", "5", "-o", os.path.join(HERE, "boom.ogg"), tmp], check=True)
os.remove(tmp)
print("wrote chime.wav, boom.ogg")
