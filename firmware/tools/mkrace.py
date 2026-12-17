#!/usr/bin/env python3
"""RINGRUNNER's tables (working title): the track, the still picture behind
it (stars and the ringed planet), the C128's font for the panel, the ships'
pictures. The C header src/skrace.cpp is built with.

  mkrace.py OUT.h [--png FILE]   (--png: a look at the background and ships)
"""
import math
import sys

import numpy as np

W, H = 640, 200
PANEL = 176                             # the panel's first row (the view above)
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])

# --- the track ----------------------------------------------------------------------
# parts: (segments, curve, hill). curve: how fast the track turns (world units a
# segment, a segment; + right); hill: the climb (+ up). Each part eases its curve
# and climb in and out. Boost pads: (segment, lane -1/0/+1, length).
PARTS = [
    (70, 0, 0),             # the start straight
    (60, 0, 18),
    (90, 2.2, 0),           # a long right
    (40, 0, -40),           # over the top and down
    (50, -3.5, 0),          # a quick left
    (50, 3.5, 0),           # and right: the S
    (80, 0, 35),
    (110, -2.0, -20),       # a long falling left
    (40, 0, 0),
    (60, 5.0, 0),           # the hairpin
    (50, 0, -45),           # the drop
    (70, 0, 45),            # the climb out
    (90, -2.6, 0),
    (40, 2.8, 10),
    (40, -2.8, -10),
    (120, 0, 0),            # the long straight past the planet
    (70, 1.4, 25),          # a rising right
    (60, -4.2, 0),          # a sharp left at the top
    (50, 0, -50),           # the plunge
    (80, 3.0, 20),
    (40, -3.0, 0),
    (40, 3.0, 0),           # a chicane
    (100, -1.8, -15),
    (60, 0, 30),
    (70, 4.4, 0),           # the second hairpin
    (90, 0, -30),
    (80, 1.6, 0),
    (70, 0, 0),             # back to the line
]
PADS = [(40, 0, 6), (260, -1, 5), (420, 1, 5), (620, 0, 6), (860, -1, 5), (1010, 1, 5),
        (1150, 0, 6), (1330, -1, 5), (1520, 1, 5), (1700, 0, 6), (1830, -1, 5)]


def track():
    curve, height = [], []
    y = 0.0
    for n, c, hl in PARTS:
        for i in range(n):
            e = math.sin(math.pi * (i + 0.5) / n)
            curve.append(c * e)
            y += hl * e * 2
            height.append(y)
    n = len(height)
    drift = height[-1]
    height = [h - drift * (i + 1) / n for i, h in enumerate(height)]
    pad = [0] * n
    for s, lane, ln in PADS:
        for k in range(ln):
            pad[(s + k) % n] = lane + 2
    return [round(c * 100) for c in curve], [round(h) for h in height], pad


# --- the still picture: stars and a ringed planet -------------------------------------

def background():
    img = np.zeros((H, W), np.uint8)
    rng = np.random.default_rng(3)
    for _ in range(230):
        x, y = int(rng.integers(0, W // 2)) * 2, int(rng.integers(1, PANEL - 1))
        img[y, x:x + 2] = 1
    for _ in range(14):                 # a few bigger ones
        x, y = int(rng.integers(0, W // 2 - 2)) * 2, int(rng.integers(2, 110))
        img[y, x:x + 4] = 1
        img[y - 1, x + 1:x + 3] = 1
        img[y + 1, x + 1:x + 3] = 1
    cy, cx, r = 40, 520, 30
    for y in range(0, 100):
        for x in range(390, 640):
            dx, dy = (x - cx) / 2.4, y - cy
            d = dx * dx + dy * dy
            u, v = dx * 0.97 + dy * 0.25, dy * 0.97 - dx * 0.25
            ring = abs(u * u / 2.9 + v * v * 3.0 - r * r * 1.25)
            if d < r * r:
                lit = max(0.0, min(1.0, (-(dx + 0.6 * dy) / r) * 0.9 + 0.35))
                # bands of cloud
                lit *= 0.85 + 0.15 * math.sin(dy * 0.5 + dx * 0.05)
                val = BAYER[y % 4, (x // 2) % 4] < lit * 16
                if ring < r * r * 0.22 and v > 0:
                    val = 1
                img[y, x] = val
            elif ring < r * r * 0.22:
                img[y, x] = BAYER[y % 4, (x // 2) % 4] < (9 if v > 0 else 6)
    # the panel below the view: a line, then black
    img[PANEL:] = 0
    img[PANEL + 1, :] = 1
    return img


# --- the ships ------------------------------------------------------------------------
# pixels: . nothing, # white, + grey, - black (drawn), e an engine's glow

# the left halves; the right ones mirror them
SHIP = [
    "...................---",
    ".................--###",
    "...............--##+++",
    ".............--##+++##",
    "...........--###++####",
    ".........--####++##---",
    ".......--######+##----",
    ".....--########+######",
    "...--##########++#####",
    ".--###################",
    "-###++++##############",
    "-##+--++######++++++++",
    "-##-ee-+####++--------",
    ".--.ee.-++++--........",
    "....--..----..........",
]

RIVAL = [
    "..........---",
    "........--###",
    "......--#####",
    "....--###----",
    "..--#########",
    "-############",
    "-############",
    "-#-##-#------",
    ".-.--.-......",
]


def sprite(rows):
    rows = [r + r[::-1] for r in rows]
    w = max(len(r) for r in rows)
    m = np.zeros((len(rows), w), np.uint8)
    code = {".": 0, "-": 1, "#": 2, "+": 3, "e": 4}
    for y, r in enumerate(rows):
        for x, ch in enumerate(r):
            m[y, x] = code[ch]
    # trim the empty columns at the right
    while not m[:, -1].any():
        m = m[:, :-1]
    return np.repeat(m, 2, axis=1)      # the VDC's pixels are narrow


def lean(m, k):
    """The ship banked: its rows sheared, k from -2 to 2."""
    h, w = m.shape
    out = np.zeros((h, w + 24), np.uint8)
    for y in range(h):
        s = 12 + int(round(k * (y - h / 2) * 0.7))
        out[y, s:s + w] = m[y]
    return out


def arr(out, ctype, name, data, per=24):
    data = [int(x) for x in data]
    out.append(f"static const {ctype} {name}[ {len(data)} ] = {{")
    for i in range(0, len(data), per):
        out.append("\t" + ", ".join(str(x) for x in data[i:i + per]) + ",")
    out.append("};")


def main():
    path = sys.argv[1]
    curve, height, pad = track()
    out = ["// made by tools/mkrace.py: RINGRUNNER's tables", ""]
    out.append(f"#define R_NSEG {len(curve)}")
    arr(out, "s16", "R_CURVE", curve)
    arr(out, "s32", "R_HEIGHT", height, 16)
    arr(out, "u8", "R_PAD", pad, 40)
    font = open("/usr/share/vice/C128/chargen", "rb").read()[:512]
    arr(out, "u8", "R_FONT", font)
    back = background()
    arr(out, "u8", "R_BACK", np.packbits(back, axis=1).reshape(-1), 40)
    ship = sprite(SHIP)
    poses = [lean(ship, k) for k in (-2, -1, 0, 1, 2)]
    out.append(f"#define R_SHIP_W {poses[0].shape[1]}")
    out.append(f"#define R_SHIP_H {poses[0].shape[0]}")
    arr(out, "u8", "R_SHIP", np.concatenate([p.reshape(-1) for p in poses]), 64)
    rv = sprite(RIVAL)
    out.append(f"#define R_RIVAL_W {rv.shape[1]}")
    out.append(f"#define R_RIVAL_H {rv.shape[0]}")
    arr(out, "u8", "R_RIVAL", rv.reshape(-1), 64)
    open(path, "w").write("\n".join(out) + "\n")
    if "--png" in sys.argv:
        from PIL import Image
        img = back.copy()
        pal = {0: None, 1: 0, 2: 1, 3: 1, 4: 1}
        for i, p in enumerate(poses):
            for y in range(p.shape[0]):
                for x in range(p.shape[1]):
                    v = pal[p[y, x]]
                    if v is not None:
                        img[150 + y, 20 + i * 120 + x] = v
        for y in range(rv.shape[0]):
            for x in range(rv.shape[1]):
                v = pal[rv[y, x]]
                if v is not None:
                    img[120 + y, 300 + x] = v
        Image.fromarray(np.repeat(img, 2, axis=0) * 255).save(sys.argv[sys.argv.index("--png") + 1])
    print(f"mkrace: {len(curve)} segments, ship {poses[0].shape}, rival {rv.shape}")


if __name__ == "__main__":
    main()
