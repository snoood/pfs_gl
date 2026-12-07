#!/usr/bin/env python3
"""Generate the walk demo's PNG art (sheet.png, ground.png, clouds.png,
observer.png).

Stand-in for an artist: the sprites are pixel art written as strings, the
ground and cloud shadows are procedural. The PNGs are committed; rerun
this only to change the art (needs Pillow):  python3 make_art.py
"""
import math, os, random
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

PAL = {
    'k': (0x1a, 0x1c, 0x2c), 'b': (0x3b, 0x5d, 0xc9), 'l': (0x41, 0xa6, 0xf6),
    'w': (0xf4, 0xf4, 0xf4), 'f': (0x33, 0x3c, 0x57), 'c': (0x73, 0xef, 0xf7),
    'g': (0x38, 0xb7, 0x64), 'G': (0x25, 0x71, 0x79), 'h': (0xa7, 0xf0, 0x70),
    't': (0x8b, 0x5a, 0x3c), 's': (0x94, 0xb0, 0xc2), 'S': (0x56, 0x6c, 0x86),
    'd': (0x29, 0x36, 0x6f),
}

BODY_FRONT = [
    "................", ".....kkkkkk.....", "...kkllllllkk...", "..kllllllllllk..",
    ".kllbbbbbbbbllk.", ".klbbbbbbbbbblk.", "klbbwwbbbbwwbblk", "kbbbwkbbbbwkbbbk",
    "kbbbwkbbbbwkbbbk", "kbbbbbbbbbbbbbbk", "kbbbbbbkkbbbbbbk", ".kbbbbbbbbbbbbk.",
    "..kkbbbbbbbbkk..",
]
BODY_BACK = [
    "................", ".....kkkkkk.....", "...kkllllllkk...", "..kllllllllllk..",
    ".kllbbbbbbbbllk.", ".klbbbbbbbbbblk.", "klbbbbbbbbbbbblk", "kbbbbbffffbbbbbk",
    "kbbbbbffffbbbbbk", "kbbbbbffffbbbbbk", "kbbbbbbbbbbbbbbk", ".kbbbbbbbbbbbbk.",
    "..kkbbbbbbbbkk..",
]
BODY_SIDE = [
    "................", ".....kkkkkk.....", "...kkllllllkk...", "..kllllllllllk..",
    ".kllbbbbbbbbllk.", ".klbbbbbbbbbblk.", "klbbbbbbbbwwbblk", "kbbbbbbbbbwkbbbk",
    "kbbbbbbbbbwkbbbk", "kbbbbbbbbbbbbbbk", "kbbbbbbbbbbbkkbk", ".kbbbbbbbbbbbbk.",
    "..kkbbbbbbbbkk..",
]
FEET = [
    ["...kffk..kffk...", "...kffk..kffk...", "....kk....kk...."],   # stand
    ["...kffk..kffk...", "....kk...kffk...", "..........kk...."],   # step L
    ["...kffk..kffk...", "...kffk...kk....", "....kk.........."],   # step R
]
GEM = [
    ["...kk...", "..kcwk..", ".kccwgk.", "kcccggdk", "kccggddk", ".kcgddk.", "..kgdk..", "...kk..."],
    ["...kk...", "..kwwk..", ".kcwwck.", "kcccggdk", "kccggddk", ".kcgddk.", "..kgdk..", "...kk..."],
]
TREE = [
    "......kkkk......", "....kkhhggkk....", "...khhgggggGk...", "..khggggggggGk..",
    ".khgggggggggGGk.", ".kgghgggggggGGk.", "khgggggggggggGGk", "kgggggghggggGGGk",
    "kggggggggggGGGGk", ".kgggggggggGGGk.", ".kGgggggggGGGGk.", "..kGGggggGGGGk..",
    "...kkGGGGGGkk...", ".....kkttkk.....", "......kttk......", "......kttk......",
    "......kttk......", ".....kttttk.....", "......kkkk......",
]
ROCK = [
    "....kkkk....", "..kkssssk...", ".ksswssssk..", ".kswsssssSk.", "ksssssssSSk.",
    "kssssssSSSSk", "kSssssSSSSSk", "kSSSSSSSSSk.", ".kkSSSSSkk..", "...kkkkk....",
]


def art(img, x0, y0, rows, width):
    for j, row in enumerate(rows):
        assert len(row) == width, f"row {j} is {len(row)} wide, expected {width}: {row!r}"
        for i, ch in enumerate(row):
            if ch in PAL:
                img.putpixel((x0 + i, y0 + j), PAL[ch] + (255,))


def sheet():
    # 16x16 cells: rows front/back/side, columns stand/stepL/stepR;
    # gems at (48,0) and (56,0), tree at (64,0), rock at (80,0).
    img = Image.new("RGBA", (128, 64), (0, 0, 0, 0))
    for row, body in enumerate((BODY_FRONT, BODY_BACK, BODY_SIDE)):
        for col, feet in enumerate(FEET):
            art(img, col * 16, row * 16, body, 16)
            art(img, col * 16, row * 16 + 13, feet, 16)
    art(img, 48, 0, GEM[0], 8)
    art(img, 56, 0, GEM[1], 8)
    art(img, 64, 0, TREE, 16)
    art(img, 80, 0, ROCK, 12)
    return img


def ground(rng, t=96):
    img = Image.new("RGBA", (t, t))
    for y in range(t):
        for x in range(t):
            r = rng.random()
            col = 0x3e7a34 if r < 0.18 else 0x6cbf4f if r < 0.26 else 0x4f9a40
            img.putpixel((x, y), (col >> 16, (col >> 8) & 255, col & 255, 255))
    for i in range(5):
        x, y = rng.randint(3, t - 4), rng.randint(3, t - 4)
        petal = (0xf4, 0x7f, 0xb0, 255) if i & 1 else (0xf4, 0xe0, 0x4d, 255)
        for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            img.putpixel((x + dx, y + dy), petal)
        img.putpixel((x, y), (0xf4, 0xf4, 0xf4, 255))
    return img


def clouds(rng, s=192):
    # Soft blobs that tile seamlessly, quantised to two alpha levels.
    blobs = [(rng.random() * s, rng.random() * s, 18 + rng.random() * 26) for _ in range(7)]
    img = Image.new("RGBA", (s, s))
    for y in range(s):
        for x in range(s):
            v = 0.0
            for bx, by, br in blobs:
                dx, dy = abs(x - bx), abs(y - by)
                dx, dy = min(dx, s - dx), min(dy, s - dy)
                v += math.exp(-(dx * dx + dy * dy) / (2 * br * br))
            a = 48 if v > 0.8 else 26 if v > 0.5 else 0
            img.putpixel((x, y), (0x10, 0x18, 0x30, a))
    return img


FONT3x5 = {   # just enough letters for the observer's greeting
    'H': ["X.X", "X.X", "XXX", "X.X", "X.X"],
    'E': ["XXX", "X..", "XX.", "X..", "XXX"],
    'Y': ["X.X", "X.X", ".X.", ".X.", ".X."],
    '!': [".X.", ".X.", ".X.", "...", ".X."],
}


def observer():
    # The easter egg: a big pale face watching from behind the camera, with
    # a speech bubble on its right so it's obvious it reads the right way
    # round. Hotspot (used by the demo): bottom centre of the face, (20, 39).
    w, h = 64, 40
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    def px(x, y, c):
        if 0 <= x < w and 0 <= y < h:
            img.putpixel((x, y), PAL[c] + (255,))
    cx, cy, r = 20, 21, 18
    for y in range(h):
        for x in range(40):
            d = math.hypot(x - cx + 0.5, y - cy + 0.5)
            if d < r - 1.2:
                px(x, y, 'w' if (x - cx) * 0.6 + (y - cy) < -13 else 's')
            elif d < r:
                px(x, y, 'k')
    for ex in (cx - 7, cx + 7):                 # eyes, looking down at the scene
        for y in range(cy - 8, cy + 2):
            for x in range(ex - 4, ex + 4):
                d = math.hypot(x - ex + 0.5, (y - cy + 3.5) * 0.8)
                if d < 3.4:
                    px(x, y, 'w' if d < 2.6 else 'k')
        for y in range(cy - 2, cy + 1):
            for x in range(ex - 1, ex + 1):
                px(x, y, 'k')
    for x in range(cx - 5, cx + 6):             # grin
        px(x, cy + 8 + (1 if abs(x - cx) < 4 else 0), 'k')
    # speech bubble with "HEY!" to the right
    bx0, by0, bx1, by1 = 41, 2, 63, 12
    for y in range(by0, by1 + 1):
        for x in range(bx0, bx1 + 1):
            edge = x in (bx0, bx1) or y in (by0, by1)
            px(x, y, 'k' if edge else 'w')
    for i in range(3):                          # tail towards the face
        px(bx0 + 2 - i, by1 + 1 + i, 'k')
    x = bx0 + 3
    for ch in "HEY!":
        for j, row in enumerate(FONT3x5[ch]):
            for i, c in enumerate(row):
                if c == 'X':
                    px(x + i, by0 + 3 + j, 'd')
        x += 4
    return img


if __name__ == "__main__":
    rng = random.Random(1234)
    for name, im in (("sheet", sheet()), ("ground", ground(rng)), ("clouds", clouds(rng)),
                     ("observer", observer())):
        path = os.path.join(HERE, name + ".png")
        im.save(path, optimize=True)
        print("wrote", path, im.size)
