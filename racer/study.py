#!/usr/bin/env python3
"""A study for the racer on the C128's VDC: what a track at 640x200 costs.

A track floating in space, drawn as a classic segment road (each segment of
the track projected, far ones hidden behind hill tops), on the VDC's bitmap
(one bit a pixel, 16,000 bytes, no room for a second screen in 16 KB). The
Pi would draw each frame and send the difference from what the VDC holds;
here each frame is diffed and encoded as pifw.py's stream, and the time
the C128 needs to carry it out is estimated.

The timing: the frame starts when the VDC's vertical blank ends and is
written top to bottom, so the beam, faster than the writes, is always
ahead of them: a frame done within 20 ms shows whole at the next field,
never torn. In the visible rows the VDC takes 43 us an access, in the blank
6 us (vdctime.py's "real"), and the client needs about 9.5 us a plain byte
(19 cycles), more for a command.

  study.py [--look NAME] [--frames N] [--png DIR] [--mp4 FILE]
"""
import argparse
import math
import os
import subprocess
import sys

import numpy as np

W, H = 640, 200
HUD = 16                                # rows of the panel at the top
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])

# a grey's dots: pattern[level][y][x], dots two pixels wide, fixed to the screen
YY, XX = np.mgrid[0:H, 0:W]
PATTERN = np.array([(BAYER[YY % 4, (XX // 2) % 4] < lv) for lv in range(17)], dtype=np.uint8)

FONT = open("/usr/share/vice/C128/chargen", "rb").read()[:2048]


def scr(ch):
    if "A" <= ch <= "Z":
        return ord(ch) - 64
    return ord(ch) if 32 <= ord(ch) < 64 else 32


# --- the track ------------------------------------------------------------------

SEG = 200                               # a segment's length
ROADW = 1000                            # half the track's width
CAMH = 900                              # the camera above the track
DEPTH = 0.84                            # 1 / tan(half the field of view)
DRAW = 160                              # segments drawn


def build_track():
    """Segments: (curve, height). Straights, bends of both hands, hills."""
    parts = []

    def add(n, curve=0.0, hill=0.0):
        parts.append((n, curve, hill))

    add(60)
    add(80, 2.0, 0)
    add(40, 0, 30)
    add(90, -3.0, -30)
    add(50, 0, 50)
    add(70, 4.0, 0)
    add(40, 0, -50)
    add(100, -1.5, 20)
    add(60, 3.0, -20)
    add(50)
    curve, height = [], []
    y = 0.0
    for n, c, hl in parts:
        for i in range(n):
            # ease the curve in and out over the part
            e = math.sin(math.pi * (i + 0.5) / n)
            curve.append(c * e)
            y += hl * e * 2
            height.append(y)
    # close the loop in height: take the drift off linearly
    n = len(height)
    drift = height[-1]
    height = [h - drift * i / n for i, h in enumerate(height)]
    return np.array(curve), np.array(height)


# --- drawing -----------------------------------------------------------------------

class Look:
    """What is drawn: the knobs the study turns."""

    def __init__(self, name):
        self.name = name
        self.stars = True               # a still starfield behind it all
        self.band = 3                   # segments a band of the track's surface
        self.levels = (5, 9)            # the two bands' greys (0-16)
        self.rail = 0.10                # the rails' width, of the half width
        self.rail_band = 2              # segments of the rails' dashes
        self.lanes = True               # lane dashes
        self.ship = True
        self.horizon_line = False
        if name == "plain":             # one grey, no bands: what curves alone cost
            self.levels = (7, 7)
            self.lanes = False
        elif name == "solid":           # bands of solid black and grey
            self.levels = (0, 8)
        elif name == "lowcontrast":
            self.levels = (6, 8)


def stars():
    rng = np.random.default_rng(3)
    img = np.zeros((H, W), np.uint8)
    for _ in range(220):
        x, y = rng.integers(0, W // 2) * 2, rng.integers(HUD, H)
        img[y, x:x + 2] = 1
    return img


def planet(img):
    cy, cx, r = 52, 520, 30
    for y in range(HUD, 110):
        for x in range(400, 640):
            dx, dy = (x - cx) / 2.4, y - cy
            d = dx * dx + dy * dy
            ring = abs((dx * 0.97 + dy * 0.25) ** 2 / 2.9 + (dy * 0.97 - dx * 0.25) ** 2 * 3.0 - r * r * 1.25)
            if d < r * r:
                lit = max(0.0, min(1.0, (-(dx + 0.6 * dy) / r) * 0.9 + 0.35))
                v = BAYER[y % 4, (x // 2) % 4] < lit * 16
                if ring < r * r * 0.22 and (dy * 0.97 - dx * 0.25) > 0:
                    v = 1
                img[y, x] = v
            elif ring < r * r * 0.22:
                img[y, x] = BAYER[y % 4, (x // 2) % 4] < 9
    return img


STARS = planet(stars())


def hud(img, text, row=4):
    for i, ch in enumerate(text[:80]):
        g = FONT[scr(ch) * 8:scr(ch) * 8 + 8]
        for r in range(8):
            b = g[r]
            for k in range(8):
                img[row + r, i * 8 + k] = (b >> (7 - k)) & 1


SHIP = [
    "......................####......................",
    "....................########....................",
    "..................####....####..................",
    ".................###..####..###.................",
    "...............####.########.####...............",
    ".............######.########.######.............",
    "..........#########..######..#########..........",
    ".......############..........############.......",
    "....##########################################..",
    ".##############################################.",
    "################################################",
    "####..######..####################..######..####",
    ".###.########.####################.########.###.",
    "..##.##....##.....##############.....##....##.#.",
    "....#........#....##############....#........#..",
    "....#........#......##########......#........#..",
    ".....########.........######.........########...",
]
def ship_mask(lean):
    rows = [r.ljust(48, ".") for r in SHIP]
    m = np.array([[c == "#" for c in r] for r in rows], dtype=np.uint8)
    m = np.repeat(m, 2, axis=1)         # the VDC's pixels are narrow
    if lean:                            # banking: shear the rows
        out = np.zeros((m.shape[0], m.shape[1] + 8), np.uint8)
        for y in range(m.shape[0]):
            s = 4 + int(round(lean * (y - m.shape[0] / 2) / 3))
            s = max(0, min(8, s))
            out[y, s:s + m.shape[1]] = m[y]
        return out
    return np.pad(m, ((0, 0), (4, 4)))


class Racer:
    def __init__(self, look):
        self.look = look
        self.curve, self.height = build_track()
        self.n = len(self.curve)
        self.z = 0.0                    # the camera's distance along the track
        self.x = 0.0                    # across, in half widths (-1..1 on the track)
        self.speed = 0.0
        self.t = 0.0
        self.lean = 0.0

    def step(self, dt, steer):
        """dt in seconds; steer -1..1."""
        top = 14000.0
        self.speed = min(top, self.speed + 9000 * dt)
        seg = int(self.z // SEG) % self.n
        # the bend pushes outwards; the pilot steers
        self.x += steer * 2.2 * dt * (self.speed / top) - self.curve[seg] * 0.0021 * self.speed * dt / SEG * 3
        self.x = max(-1.2, min(1.2, self.x))
        self.lean += (steer - self.lean) * min(1, dt * 8)
        self.z = (self.z + self.speed * dt) % (self.n * SEG)
        self.t += dt

    def pilot(self):
        """Keep near a slowly weaving line, against the bends."""
        seg = int(self.z // SEG) % self.n
        ahead = self.curve[(seg + 8) % self.n]
        want = 0.35 * math.sin(self.t * 0.7) - ahead * 0.12
        return max(-1, min(1, (want - self.x) * 3 + ahead * 0.25))

    def frame(self):
        lk = self.look
        img = np.zeros((H, W), np.uint8)
        if lk.stars:
            img[:] = STARS
        base = int(self.z // SEG)
        frac = (self.z % SEG) / SEG
        camy = CAMH + self._height(self.z)
        vh = H - HUD
        horizon = HUD + vh * 0.42       # where the eye level sits on the screen
        maxy = H
        x, dx = 0.0, -self.curve[base % self.n] * frac
        rows = {}
        for i in range(DRAW):
            s = (base + i) % self.n
            z1 = i * SEG - frac * SEG
            z2 = z1 + SEG
            if z2 <= 0:
                x += dx
                dx += self.curve[s]
                continue
            y1w = self._height((base + i) * SEG) if i else self._height(self.z)
            y2w = self._height((base + i + 1) * SEG)
            p1 = self._project(x - self.x * ROADW, y1w - camy, max(z1, 1), horizon, vh)
            p2 = self._project(x + dx - self.x * ROADW, y2w - camy, z2, horizon, vh)
            x += dx
            dx += self.curve[s]
            if z1 <= 0:
                p1 = self._project(x - dx - self.x * ROADW, y1w - camy, 30, horizon, vh)
            if p2[1] >= maxy or p2[1] >= p1[1]:
                continue
            y_top = max(int(math.ceil(p2[1])), HUD)
            y_bot = min(int(math.ceil(p1[1])), maxy)
            for y in range(y_top, y_bot):
                t = (y - p2[1]) / (p1[1] - p2[1])
                cx = p2[0] + (p1[0] - p2[0]) * t
                w = p2[2] + (p1[2] - p2[2]) * t
                rows[y] = (cx, w, base + i)
            maxy = min(maxy, y_top)
        for y, (cx, w, sn) in rows.items():
            self._row(img, y, cx, w, sn)
        if lk.ship:
            m = ship_mask(round(self.lean * 3))
            sy = H - m.shape[0] - 10
            sx = W // 2 - m.shape[1] // 2 + int(self.lean * 10)
            # a black outline, then the ship
            region = img[sy - 1:sy + m.shape[0] + 1, sx - 2:sx + m.shape[1] + 2]
            pad = np.pad(m, ((1, 1), (2, 2)))
            grow = pad | np.roll(pad, 1, 0) | np.roll(pad, -1, 0) | np.roll(pad, 2, 1) | np.roll(pad, -2, 1)
            region[grow == 1] = 0
            region[pad == 1] = 1
        img[:HUD] = 0
        secs = self.t
        hud(img, f"LAP 1/3   TIME {int(secs // 60)}:{secs % 60:05.2f}   SPEED {int(self.speed / 30):3d}"
                 f"   POS 1/6   LOOK {lk.name.upper()}")
        return img

    def _height(self, z):
        i = int(z // SEG)
        f = (z % SEG) / SEG
        a, b = self.height[i % self.n], self.height[(i + 1) % self.n]
        return a + (b - a) * f

    @staticmethod
    def _project(wx, wy, z, horizon, vh):
        sc = DEPTH / z
        # the VDC's pixels are about 2.4 times taller than wide: x spreads more
        sx = W / 2 + sc * wx * (W / 2) / 1.2
        sy = horizon - sc * wy * vh * 0.9
        sw = sc * ROADW * (W / 2) / 1.2
        return sx, sy, sw

    def _row(self, img, y, cx, w, sn):
        lk = self.look
        rw = max(2.0, w * lk.rail)
        lv = lk.levels[(sn // lk.band) % 2]
        a, b = int(round(cx - w)), int(round(cx + w))
        a0, b0 = max(0, a), min(W, b)
        if a0 < b0:
            img[y, a0:b0] = PATTERN[lv, y, a0:b0]
        # the rails: solid, broken into dashes every rail_band segments
        dash = (sn // lk.rail_band) % 2
        for r0, r1 in ((cx - w - rw, cx - w), (cx + w, cx + w + rw)):
            r0, r1 = max(0, int(round(r0))), min(W, int(round(r1)))
            if r0 < r1:
                img[y, r0:r1] = 1 if dash else PATTERN[12, y, r0:r1]
        if lk.lanes and (sn // 2) % 2 == 0:
            lw = max(1.0, w * 0.025)
            for k in (-1, 1):
                l0 = max(0, int(round(cx + k * w / 3 - lw)))
                l1 = min(W, int(round(cx + k * w / 3 + lw)))
                if l0 < l1:
                    img[y, l0:l1] = 1


# --- the stream and its time -------------------------------------------------------

US = 2                                  # cycles a microsecond
VIS_US, BLANK_US = 12.8, 7.2            # ms of the visible rows and the blank
BUSY_VIS, BUSY_BLANK = 43, 6            # us an access


def encode(old, new, known=True, bridge=2, min_fill=3):
    """pifw.py's encoder over two 16,000-byte bitmaps: a list of commands
    ("addr", n_accesses) / ("lit", n) / ("fill", n)."""
    if known:
        changed = np.nonzero(old != new)[0].tolist()
    else:
        changed = list(range(len(new)))
    cmds = []
    spans, i = [], 0
    while i < len(changed):
        j = i
        while j + 1 < len(changed):
            a, b = changed[j] + 1, changed[j + 1]
            jump = 1 if a >> 8 == b >> 8 else 2
            if b - a > min(jump, bridge):
                break
            j += 1
        spans.append((changed[i], changed[j]))
        i = j + 1
    addr = None
    stream = 0
    for lo, hi in spans:
        if addr != lo:
            if addr is not None and addr >> 8 == lo >> 8:
                cmds.append(("addr", 1))
                stream += 2
            else:
                cmds.append(("addr", 2))
                stream += 3
        data = new[lo:hi + 1]
        k, lit = 0, 0
        while k < len(data):
            run = 1
            while k + run < len(data) and data[k + run] == data[k] and run < 125:
                run += 1
            if run >= min_fill:
                if lit:
                    cmds.append(("lit", lit))
                    stream += 1 + lit
                    lit = 0
                cmds.append(("fill", run))
                stream += 2
                k += run
            else:
                lit += 1
                if lit == 127:
                    cmds.append(("lit", lit))
                    stream += 1 + lit
                    lit = 0
                k += 1
        if lit:
            cmds.append(("lit", lit))
            stream += 1 + lit
        addr = hi + 1
    return cmds, len(changed), stream + 1


def frame_time(cmds):
    """Microseconds from the end of a blank to the frame's last access."""
    t = 0.0
    period = (VIS_US + BLANK_US) * 1000

    def access(t, client_us):
        ph = t % period
        busy = BUSY_VIS if ph < VIS_US * 1000 else BUSY_BLANK
        return t + max(busy, client_us)

    for c, n in cmds:
        if c == "addr":
            t += 6                      # the command byte and its decoding
            for _ in range(n):
                t = access(t, 8)
        elif c == "lit":
            t += 4
            for _ in range(n):
                t = access(t, 9.5)
        else:
            t = access(t, 10)           # the byte
            ph = t % period
            busy = BUSY_VIS if ph < VIS_US * 1000 else BUSY_BLANK
            t += max(busy + 0.73 * n, 8)    # R30: the VDC fills on its own
    return t


def to_bytes(img):
    return np.packbits(img, axis=1).reshape(-1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--look", default="bands")
    ap.add_argument("--frames", type=int, default=400)
    ap.add_argument("--png")
    ap.add_argument("--mp4")
    a = ap.parse_args()
    look = Look(a.look)
    rc = Racer(look)
    old = None
    stats = []
    film = None
    if a.mp4:
        film = subprocess.Popen(
            ["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "gray",
             "-s", f"{W}x{H * 2}", "-r", "50", "-i", "-", "-c:v", "libx264", "-crf", "16",
             "-pix_fmt", "yuv420p", a.mp4], stdin=subprocess.PIPE)
    if a.png:
        os.makedirs(a.png, exist_ok=True)
    dt = 0.02
    shown = None
    for f in range(a.frames):
        steer = rc.pilot()
        rc.step(dt, steer)
        img = rc.frame()
        new = to_bytes(img)
        if old is None:
            old = new.copy()
            continue
        cmds, changed, stream = encode(old, new)
        acc = sum(n if c in ("addr", "lit") else 2 for c, n in cmds)
        t = frame_time(cmds)
        fields = max(1, math.ceil(t / 20000))
        stats.append((changed, stream, acc, t, fields))
        old = new
        # the next frame is built for when this one is done
        dt = 0.02 * fields
        if film:
            for _ in range(fields):
                film.stdin.write((np.repeat(img, 2, axis=0) * 255).astype(np.uint8).tobytes())
        if a.png and f % 50 == 0:
            from PIL import Image
            Image.fromarray(np.repeat(img, 2, axis=0) * 255).save(os.path.join(a.png, f"{look.name}_{f:04d}.png"))
    if film:
        film.stdin.close()
        film.wait()
    s = np.array(stats)
    ms = s[:, 3] / 1000
    fps = len(s) / (s[:, 4].sum() * 0.02)
    print(f"look {look.name}: {len(s)} frames")
    print(f"  changed bytes  avg {s[:, 0].mean():6.0f}  max {s[:, 0].max():6.0f}")
    print(f"  stream bytes   avg {s[:, 1].mean():6.0f}  max {s[:, 1].max():6.0f}")
    print(f"  VDC accesses   avg {s[:, 2].mean():6.0f}  max {s[:, 2].max():6.0f}")
    print(f"  time (ms)      avg {ms.mean():6.1f}  max {ms.max():6.1f}")
    print(f"  fields a frame: 1 {np.mean(s[:, 4] == 1) * 100:.0f}%  2 {np.mean(s[:, 4] == 2) * 100:.0f}%"
          f"  3+ {np.mean(s[:, 4] >= 3) * 100:.0f}%   about {fps:.1f} frames a second")


if __name__ == "__main__":
    main()
