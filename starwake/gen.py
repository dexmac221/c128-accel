#!/usr/bin/env python3
"""STARWAKE tables: the ships, the multiplication tables, the projection's
reciprocals, the screen's row addresses. Writes tables.s (data) and
tables.inc (constants) for the 6502, and is imported by ref.py, so both
sides use the same numbers.

The ships are point clouds: each model's faces and edges are its convex
hull, worked out here. A face keeps its outward normal (length 63) and the
plane's offset, which is all the hidden-line test needs. "Decals" are extra
lines lying on one face (engine ports, a docking slot), drawn when that
face is.
"""
import itertools
import math
import os
import random

HERE = os.path.dirname(os.path.abspath(__file__))

# --- the screen -------------------------------------------------------------
# The 3D view is a window in the 640x200 bitmap, the rest a still panel
# drawn once (decor()).
VIEWX, VIEWY = 16, 10           # the view's first byte column and pixel row on the VDC
VIEWW, VIEWH = 48, 112          # its width in bytes (384 pixels) and rows
W = VIEWW * 8
CX, CY = W // 2, VIEWH // 2     # the view's centre
BUFP = 0x80                     # the RAM bitmap: page BUFP + c holds 8-pixel column c,
                                # rows at offsets 0-127 for one frame, 128-255 for the other
KX = 192                        # x scale (pixels a unit at depth 1): 45 degrees each side
KY = 86                         # y scale (VDC pixels are ~0.45 as wide as tall)
ZNEAR = 128                     # nearest depth, in quarter units
NSTARS = 16

# --- the ships ----------------------------------------------------------------


def hull(points):
    """Faces of the convex hull: (outward normal, the face's points in
    order around it), coplanar triangles merged."""
    faces = {}
    n = len(points)
    for i, j, k in itertools.combinations(range(n), 3):
        a, b, c = points[i], points[j], points[k]
        u = [b[t] - a[t] for t in range(3)]
        v = [c[t] - a[t] for t in range(3)]
        nrm = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if nrm == (0, 0, 0):
            continue
        side = [sum(nrm[t] * (p[t] - a[t]) for t in range(3)) for p in points]
        if all(s <= 0 for s in side):
            out = nrm
        elif all(s >= 0 for s in side):
            out = tuple(-x for x in nrm)
        else:
            continue
        on = frozenset(m for m in range(n) if side[m] == 0)
        faces[on] = out
    result = []
    for on, nrm in faces.items():
        result.append((nrm, order(points, list(on), nrm)))
    return result


def order(points, idx, nrm):
    """The face's corner points, counter-clockwise seen from outside
    (points inside the face or on its sides are dropped)."""
    cx = [sum(points[i][t] for i in idx) / len(idx) for t in range(3)]
    ln = math.sqrt(sum(x * x for x in nrm))
    nz = [x / ln for x in nrm]
    ref = [points[idx[0]][t] - cx[t] for t in range(3)]
    if sum(x * x for x in ref) < 1e-9:
        ref = [points[idx[1]][t] - cx[t] for t in range(3)]
    e1 = norm3(ref)
    e2 = cross(nz, e1)
    pts2 = {i: (dot([points[i][t] - cx[t] for t in range(3)], e1),
                dot([points[i][t] - cx[t] for t in range(3)], e2)) for i in idx}
    # 2D convex hull (monotone chain), counter-clockwise
    srt = sorted(idx, key=lambda i: pts2[i])

    def turn(o, a, b):
        return ((pts2[a][0] - pts2[o][0]) * (pts2[b][1] - pts2[o][1])
                - (pts2[a][1] - pts2[o][1]) * (pts2[b][0] - pts2[o][0]))
    lower, upper = [], []
    for i in srt:
        while len(lower) >= 2 and turn(lower[-2], lower[-1], i) <= 1e-9:
            lower.pop()
        lower.append(i)
    for i in reversed(srt):
        while len(upper) >= 2 and turn(upper[-2], upper[-1], i) <= 1e-9:
            upper.pop()
        upper.append(i)
    return lower[:-1] + upper[:-1]


def norm3(v):
    ln = math.sqrt(sum(x * x for x in v))
    return [x / ln for x in v]


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


class Model:
    def __init__(self, name, points, sh, decals=()):
        """points: the hull's points (each -63..63); sh: the model's scale,
        a unit being 2**sh world units; decals: (face's outward direction,
        [(a, b), ...] lines between extra points lying on that face)."""
        self.name, self.sh = name, sh
        faces = hull(points)
        used = sorted({i for _, f in faces for i in f})
        remap = {i: k for k, i in enumerate(used)}
        self.verts = [tuple(points[i]) for i in used]
        self.faces, self.edges = [], []
        edge_faces = {}
        for fi, (nrm, poly) in enumerate(faces):
            ln = math.sqrt(sum(x * x for x in nrm))
            n63 = tuple(max(-63, min(63, round(63 * x / ln))) for x in nrm)
            ctr = [sum(points[i][t] for i in poly) / len(poly) for t in range(3)]
            d = round(sum(n63[t] * ctr[t] for t in range(3)))
            self.faces.append((n63, d))
            for a, b in zip(poly, poly[1:] + poly[:1]):
                key = (min(remap[a], remap[b]), max(remap[a], remap[b]))
                edge_faces.setdefault(key, []).append(fi)
        for (a, b), fs in sorted(edge_faces.items()):
            assert len(fs) == 2, (name, a, b, fs)
            self.edges.append((a, b, fs[0], fs[1]))
        for direction, lines in decals:
            fi = max(range(len(self.faces)),
                     key=lambda k: dot(norm3(self.faces[k][0]), norm3(direction)))
            for p, q in lines:
                ia, ib = self._vert(p), self._vert(q)
                self.edges.append((ia, ib, fi, fi))
        assert all(-63 <= c <= 63 for v in self.verts for c in v), name
        assert len(self.verts) <= 32 and len(self.edges) <= 64 and len(self.faces) <= 32, name

    def _vert(self, p):
        p = tuple(p)
        if p not in self.verts:
            self.verts.append(p)
        return self.verts.index(p)


def ring(n, r, z, phase=0.0, sx=1.0, sy=1.0):
    return [(round(sx * r * math.cos(phase + 2 * math.pi * k / n)),
             round(sy * r * math.sin(phase + 2 * math.pi * k / n)), z) for k in range(n)]


def rect(x0, y0, x1, y1, z):
    """The four sides of a rectangle on the plane z (x, y given)."""
    a, b, c, d = (x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)
    return [(a, b), (b, c), (c, d), (d, a)]


HEX = [(16, 8), (0, 16), (-16, 8), (-16, -8), (0, -16), (16, -8)]


def rock_points():
    rnd = random.Random(7)
    pts = []
    while len(pts) < 14:
        u, v = rnd.uniform(-1, 1), rnd.uniform(0, 2 * math.pi)
        r = rnd.uniform(44, 60)
        s = math.sqrt(1 - u * u)
        p = (round(r * s * math.cos(v)), round(r * s * math.sin(v) * 0.8), round(r * u))
        if all(sum((p[t] - q[t]) ** 2 for t in range(3)) > 30 ** 2 for q in pts):
            pts.append(p)
    return pts


MODELS = [
    # a light fighter: a kite seen from above, its wings swept forward
    Model("KITE", [(0, 0, 60), (-60, -2, 6), (60, -2, 6), (-20, 0, -44), (20, 0, -44),
                   (0, 14, -20), (0, -10, -14), (0, 20, -44)], 0,
          decals=[((0, 0, -1), [])]),
    # an interceptor: a needle between two hexagonal rings
    Model("SPIRE", [(0, 0, 62)] + [(x, y, -6) for x, y in HEX]
          + [(x // 2, y // 2, -52) for x, y in HEX], 0),
    # a hauler: a long box with a chamfered nose, two engine ports
    Model("BARGE", [(x, y, -50) for x in (-26, 26) for y in (-18, 18)]
          + [(x, y, 22) for x in (-26, 26) for y in (-18, 18)]
          + [(x, y, 46) for x in (-15, 15) for y in (-9, 9)], 1,
          decals=[((0, 0, -1), rect(-21, -11, -6, 11, -50) + rect(6, -11, 21, 11, -50))]),
    # a rock
    Model("ROCK", rock_points(), 1),
    # a station: an octagonal drum, its docking slot facing ahead
    Model("DRUM", ring(8, 58, 30, math.pi / 8) + ring(8, 58, -30, math.pi / 8), 2,
          decals=[((0, 0, 1), rect(-20, -6, 20, 6, 30))]),
]

# --- the flight ---------------------------------------------------------------
# Everything is kept in the camera's space, as the pilot sees it: a position
# (world units) and three axes, the model's x, y, z (side, roof, nose), each
# a vector of length U. The player's roll and pitch turn them all; the
# player's speed moves them towards the camera.
U = 16384
FACING = ((-U, 0, 0), (0, U, 0), (0, 0, -U))    # the nose towards the camera
AHEAD = ((U, 0, 0), (0, U, 0), (0, 0, U))
TO_RIGHT = ((0, 0, -U), (0, U, 0), (U, 0, 0))
TO_LEFT = ((0, 0, U), (0, U, 0), (-U, 0, 0))
RMAX, PMAX, RSTEP = 10, 8, 2    # the player's roll and pitch rates (1/256 rad a frame)
SMAX = 24                       # the player's top speed (world units a frame)
SPEED0 = 6
LIM = 12000                     # an object farther on any axis starts again ahead
DRAWLIM = 7000                  # and is drawn only nearer than this on every axis

# The combat
EXPA = [0, 32, 44, 56, 68, 80, 92, 104, 116]    # an explosion's frame k: the size * EXPA/32
EXPN = len(EXPA) - 1
LCOOL = 4                       # frames between the player's shots
LRANGE = 6000                   # the laser's reach
ENERGY0 = 100                   # the player's energy; a hit takes DMG
DMG = 6
REGEN = 16                      # a point of energy back every REGEN frames
COOL0 = 24                      # frames between an enemy's shots
FIRERANGE = 2500                # an enemy fires nearer than this on every axis
DZ, DZF = 300, 600              # an enemy's aim: steering dead zone, firing cone
DEADWAIT = 25                   # frames wrecked before FIRE flies again
LASER = [(CX - 96, VIEWH - 1, CX - 3, CY + 3), (CX + 96, VIEWH - 1, CX + 3, CY + 3)]


def sight():
    """The sight: (column, row, byte) ORed into the view; a horizontal bar
    with a gap at the centre and a vertical one."""
    px = ([(x, CY) for x in list(range(CX - 10, CX - 3)) + list(range(CX + 4, CX + 11))]
          + [(CX, CY + d) for d in (-5, -4, -3, -2, 2, 3, 4, 5)])
    cells = {}
    for x, y in px:
        cells[(x >> 3, y)] = cells.get((x >> 3, y), 0) | 0x80 >> (x & 7)
    return sorted((c, r, b) for (c, r), b in cells.items())


CROSS = sight()

# The objects at the start: model, position, orientation, speed along the
# nose, own roll and pitch (1/256 rad a frame); for a new start ahead: new
# random roll and pitch (1) or the same (0), the speed's base and random
# mask; the hits it takes (0: none, it cannot be destroyed), its size for
# the laser (world units, each side of its centre); and an enemy's roll and
# pitch rates (0: it does not hunt).
#        model  x     y     z    axes      spd roll pitch  rnd base mask  hp rad  air aip
GAME = [(4,     0,  150, 3000, FACING,     0,  1,   0,     0,  0,   0,    0, 232,  0,  0),
        (0,  -400,   60,  900, TO_RIGHT,   8,  0,   2,     1,  4,   7,    2,  60, 12,  8),
        (1,   500, -120, 1600, FACING,    10,  3,   0,     1,  4,   7,    2,  62, 14, 10),
        (2,   300,  250, 2200, TO_LEFT,    5,  0,   0,     1,  3,   3,    4, 100,  0,  0),
        (3,  -600, -200, 1700, AHEAD,      0,  4,   3,     1,  0,   0,    3, 110,  0,  0)]
SCENE = GAME
NOBJ = len(SCENE)
NVERT = sum(len(m.verts) for m in MODELS)
NFACE = sum(len(m.faces) for m in MODELS)

# --- the panel round the view ------------------------------------------------
# Fields: text the program writes (column, pixel row on the VDC, width);
# bars: (column, pixel row, bytes), 4 rows tall. decor() leaves them blank.
FIELDS = [("SPEED", 10, 16, 3), ("ENERGY", 10, 44, 3), ("KILLS", 10, 72, 3),
          ("STATUS", 2, 102, 7),
          ("FPS", 75, 24, 3), ("DRAW", 73, 36, 5), ("DIFF", 73, 48, 5), ("SEND", 73, 60, 5),
          ("WAIT", 73, 72, 5), ("BYTES", 73, 84, 5), ("MODE", 73, 100, 5), ("CULL", 75, 112, 3),
          ("FULL", 75, 4, 4)]
BARS = [("SPEEDBAR", 1, 29, 13), ("ENERGYBAR", 1, 57, 13)]


def rom_font():
    return open("/usr/share/vice/C128/chargen", "rb").read()[:2048]


def scr(ch):
    """A character's screen code (the upper case set)."""
    if "A" <= ch <= "Z":
        return ord(ch) - 64
    return {"@": 0}.get(ch, ord(ch) if 32 <= ord(ch) < 64 else 32)


def decor(pi=False):
    """The still picture round the view, 640x200: the view's frame, the two
    side panels with their labels, the console below with the title and the
    keys. A numpy array of booleans. pi: SKGAME's (the game run by a
    Sidekick's Raspberry Pi: no transfer timings, F1 switches the view
    between filled faces and wire)."""
    import numpy as np
    img = np.zeros((200, 640), dtype=bool)
    font = rom_font()

    def text(x, y, s, sx=1, sy=1):
        for i, ch in enumerate(s):
            g = font[scr(ch) * 8:scr(ch) * 8 + 8]
            for r in range(8):
                for b in range(8):
                    if g[r] >> (7 - b) & 1:
                        img[y + r * sy:y + (r + 1) * sy,
                            x + (i * 8 + b) * sx:x + (i * 8 + b + 1) * sx] = True

    def hline(x0, x1, y):
        img[y, x0:x1 + 1] = True

    def vline(x, y0, y1, w=2):
        img[y0:y1 + 1, x:x + w] = True

    def frame(x0, y0, x1, y1, cut=4):
        """A box with its corners cut at 45 degrees (in pixels on the VDC,
        whose x are narrow: the cut is 2 rows to cut x pixels)."""
        hline(x0 + cut, x1 - cut, y0)
        hline(x0 + cut, x1 - cut, y1)
        vline(x0, y0 + cut // 2, y1 - cut // 2)
        vline(x1 - 1, y0 + cut // 2, y1 - cut // 2)
        for k in range(cut // 2):
            img[y0 + k, x0 + cut - 2 * k - 2:x0 + cut - 2 * k] = True
            img[y0 + k, x1 - cut + 2 * k + 1:x1 - cut + 2 * k + 3] = True
            img[y1 - k, x0 + cut - 2 * k - 2:x0 + cut - 2 * k] = True
            img[y1 - k, x1 - cut + 2 * k + 1:x1 - cut + 2 * k + 3] = True

    vx0, vx1 = VIEWX * 8, (VIEWX + VIEWW) * 8 - 1
    vy0, vy1 = VIEWY, VIEWY + VIEWH - 1
    # the view: a double frame, ticks at the middle of each side
    frame(vx0 - 6, vy0 - 4, vx1 + 6, vy1 + 4, 8)
    hline(vx0 - 3, vx1 + 3, vy0 - 2)
    hline(vx0 - 3, vx1 + 3, vy1 + 2)
    vline(vx0 - 3, vy0 - 2, vy1 + 2, 1)
    vline(vx1 + 3, vy0 - 2, vy1 + 2, 1)
    for x in (CX + vx0,):
        img[vy0 - 4:vy0 - 2, x - 1:x + 1] = True
        img[vy1 + 3:vy1 + 5, x - 1:x + 1] = True
    img[CY + vy0 - 1:CY + vy0 + 1, vx0 - 6:vx0 - 3] = True
    img[CY + vy0 - 1:CY + vy0 + 1, vx1 + 4:vx1 + 7] = True
    # the left panel: the ship
    frame(0, 0, 117, 127, 8)
    text(16, 4, "SHIP")
    hline(8, 109, 13)
    text(8, 16, "SPEED")
    text(8, 44, "ENERGY")
    text(8, 72, "KILLS")
    for name, col, row, nb in BARS:
        frame(col * 8 - 3, row - 3, (col + nb) * 8 + 2, row + 6, 4)
    hline(8, 109, 90)
    # the right panel: the system
    frame(522, 0, 639, 127, 8)
    text(528, 4, "SYSTEM")
    hline(528, 631, 13)
    labels = (("FPS", 24), ("DRAW", 36), ("DIFF", 48), ("SEND", 60), ("WAIT", 72),
              ("BYTES", 84), ("F1", 100), ("F3", 112))
    if pi:
        labels = (("FPS", 24), ("PILOT", 36), ("BYTES", 84), ("F1", 100), ("F3", 112))
    for label, row in labels:
        text(528, row, label)
    hline(528, 631, 94)
    # the console
    frame(0, 132, 639, 199, 8)
    text(24, 146, "STARWAKE", 2, 2)
    text(24, 170, "C128  80 COLUMNS")
    text(24, 180, "SIDEKICK64  PI 3" if pi else "VDC 640X200  2 MHZ")
    vline(208, 140, 191)
    for i, (k, what) in enumerate((("STICK", "FLY"), ("FIRE", "LASER"), ("A  Z", "FASTER  SLOWER"),
                                   ("F1", "FILL OR WIRE" if pi else "SEND MODE"), ("F3", "HIDDEN LINES"),
                                   ("SPACE", "PAUSE"))):
        x, y = (232, 142 + 16 * i) if i < 3 else (440, 142 + 16 * (i - 3))
        text(x, y, k)
        text(x + 56, y, what)
    # nothing in the view, the fields or the bars
    assert not img[vy0:vy1 + 1, vx0:vx1 + 1].any()
    for name, col, row, w in FIELDS:
        assert not img[row:row + 8, col * 8:(col + w) * 8].any(), name
    for name, col, row, nb in BARS:
        assert not img[row:row + 4, col * 8:(col + nb) * 8].any(), name
    return img


def decor_bytes(pi=False):
    import numpy as np
    return bytes(np.packbits(decor(pi), axis=1).reshape(-1))


def pack(data):
    """The decor by rows of 80 bytes: $FF repeats the row above; otherwise
    $01-$7F is that many zero bytes and $80-$FE that many minus $7F bytes
    that follow, until the row's 80 are given."""
    out, prev = [], None
    for y in range(0, len(data), 80):
        row = data[y:y + 80]
        if row == prev:
            out.append(0xFF)
            continue
        prev, i = row, 0
        while i < 80:
            j = i
            if row[i] == 0:
                while j < 80 and row[j] == 0 and j - i < 127:
                    j += 1
                out.append(j - i)
            else:
                while j < 80 and j - i < 127 and (row[j] or (j + 1 < 80 and row[j + 1])):
                    j += 1
                out += [0x7F + j - i] + list(row[i:j])
            i = j
    return out


def unpack(packed):
    out, prev, k = bytearray(), bytearray(80), 0
    while len(out) < 16000:
        if packed[k] == 0xFF:
            out += prev
            k += 1
            continue
        row = bytearray()
        while len(row) < 80:
            t = packed[k]
            k += 1
            if t < 0x80:
                row += bytes(t)
            else:
                row += bytes(packed[k:k + t - 0x7F])
                k += t - 0x7F
        prev = row
        out += row
    return bytes(out)


# --- tables -------------------------------------------------------------------


def sbyte(v):
    return v - 256 if v >= 128 else v


SIN = [round(127 * math.sin(2 * math.pi * i / 256)) for i in range(320)]
TQ = [(sbyte(i & 255) ** 2) // 4 for i in range(512)]          # signed: index n & 255
SQ1 = [(i * i) // 4 for i in range(512)]                        # unsigned: f(i)
SQ2 = [((i - 255) ** 2) // 4 for i in range(512)]               # unsigned: f(i - 255)
RZ = [min(255, round(KX * 128 / z)) for z in range(128, 256)]
RY = [round(KY * 128 / z) for z in range(128, 256)]
STARY = 115                     # a star's row: y >> 4 times STARY/128 (y in x's eighths)
STAR = [0] * 256                # by t = y >> 4, -96..95 (index t & 255)
for t in range(-96, 96):
    STAR[t & 255] = (t * STARY) >> 7


def model_arrays():
    vx, vy, vz, e1, e2, ef1, ef2, nx, ny, nz, dl = ([] for _ in range(11))
    info = []
    for m in MODELS:
        info.append((len(vx), len(m.verts), len(e1), len(m.edges), len(nx), len(m.faces), m.sh))
        for v in m.verts:
            vx.append(v[0])
            vy.append(v[1])
            vz.append(v[2])
        base_v, base_f = info[-1][0], info[-1][4]
        for a, b, f1, f2 in m.edges:
            e1.append(a + base_v)
            e2.append(b + base_v)
            ef1.append(f1 + base_f)
            ef2.append(f2 + base_f)
        for (n, d) in m.faces:
            nx.append(n[0])
            ny.append(n[1])
            nz.append(n[2])
            dl.append(d << m.sh)
    # d >> s for s = 1..8 (the faces' test, k + 1 in ref.py): block s - 1 of
    # NFACE entries each; k <= 7 as nothing at DRAWLIM or farther is drawn
    assert (DRAWLIM - 1) >> 7 <= 63
    ds = [d >> s for s in range(1, 9) for d in dl]
    return info, dict(VX=vx, VY=vy, VZ=vz, E1=e1, E2=e2, EF1=ef1, EF2=ef2,
                      NX=nx, NY=ny, NZ=nz, FDSL=[d & 255 for d in ds],
                      FDSH=[d >> 8 & 255 for d in ds])


def emit():
    info, arr = model_arrays()
    out = ["; generated by gen.py - do not edit", '        .segment "TABLES"', ""]

    def table(name, data, align=False):
        if align:
            out.append("        .align 256")
        out.append(f"{name}:")
        for i in range(0, len(data), 16):
            out.append("        .byte " + ", ".join(f"${v & 255:02X}" for v in data[i:i + 16]))
    table("TQL", [v & 255 for v in TQ], True)
    table("TQH", [v >> 8 for v in TQ], True)
    table("SQ1L", [v & 255 for v in SQ1], True)
    table("SQ1H", [v >> 8 for v in SQ1], True)
    table("SQ2L", [v & 255 for v in SQ2], True)
    table("SQ2H", [v >> 8 for v in SQ2], True)
    table("SIN", SIN, True)
    table("RZ", RZ)
    table("RY", RY)
    table("STAR", STAR)
    table("NSH", [i.bit_length() for i in range(128)])                # shifts to bring z < 256
    table("VROWL", [(80 * y) & 255 for y in range(200)], True)
    table("VROWH", [(80 * y) >> 8 for y in range(200)])
    for name, data in arr.items():
        table(name, data)
    for k, field in enumerate(("MVB", "MNV", "MEB", "MNE", "MFB", "MNF", "MSH")):
        table(field, [m[k] for m in info])
    # the start: 12 components an object (position, side, roof, nose; x y z
    # each), component c of object i at c * NOBJ + i
    comps = [[o[1], o[2], o[3]] + [v for axis in o[4] for v in axis] for o in GAME]
    start = [comps[i][c] for c in range(12) for i in range(NOBJ)]
    table("V0L", [v & 255 for v in start])
    table("V0H", [v >> 8 & 255 for v in start])
    for name, k in (("OMOD", 0), ("OSPD0", 5), ("OROLL0", 6), ("OPITCH0", 7), ("ORND", 8),
                    ("OSB", 9), ("OSM", 10), ("OHP0", 11), ("ORAD", 12), ("OAIR", 13),
                    ("OAIP", 14)):
        table(name, [o[k] for o in GAME])
    table("EXPA", EXPA)
    # the panel's fields and bars; rows relative to the view's (the queue's
    # row markers add VIEWY)
    offs = [sum(f[3] for f in FIELDS[:k]) for k in range(len(FIELDS))]
    table("FLDC", [f[1] for f in FIELDS])
    table("FLDR", [(f[2] - VIEWY) & 255 for f in FIELDS])
    table("FLDW", [f[3] for f in FIELDS])
    table("FLDO", offs)
    table("BARC", [b[1] for b in BARS])
    table("BARR", [(b[2] - VIEWY) & 255 for b in BARS])
    table("BARN", [b[3] for b in BARS])
    table("BARB", [(0xFF00 >> n) & 0xFF for n in range(9)])
    table("CRC", [c for c, r, b in CROSS])
    table("CRR", [r for c, r, b in CROSS])
    table("CRB", [b for c, r, b in CROSS])
    open(os.path.join(HERE, "tables.s"), "w").write("\n".join(out) + "\n")
    packed = pack(decor_bytes())
    dec = ["; generated by gen.py - do not edit: the panel, packed (see pack())",
           '        .segment "DECOR"', "DECOR:"]
    for i in range(0, len(packed), 16):
        dec.append("        .byte " + ", ".join(f"${v:02X}" for v in packed[i:i + 16]))
    open(os.path.join(HERE, "decor.s"), "w").write("\n".join(dec) + "\n")
    offs = [sum(f[3] for f in FIELDS[:k]) for k in range(len(FIELDS))]
    crc = [c for c, r, b in CROSS]
    inc = [f"VIEWH = {VIEWH}", f"CX = {CX}", f"CY = {CY}", f"BUFP = ${BUFP:02X}",
           f"VIEWX = {VIEWX}", f"VIEWY = {VIEWY}", f"VIEWW = {VIEWW}", f"VIEWPX = {W}",
           f"CRC0 = {min(crc)}", f"CRC1 = {max(crc)}", f"NFIELDS = {len(FIELDS)}",
           f"FTSIZE = {sum(f[3] for f in FIELDS)}", f"NBARS = {len(BARS)}"]
    inc += [f"F_{f[0]} = {k}" for k, f in enumerate(FIELDS)]
    inc += [f"FO_{f[0]} = {offs[k]}" for k, f in enumerate(FIELDS)]
    inc += [f"B_{b[0]} = {k}" for k, b in enumerate(BARS)]
    inc += [f"ZNEAR = {ZNEAR}", f"NOBJ = {NOBJ}", f"NSTARS = {NSTARS}", f"NVERT = {NVERT}",
           f"NFACE = {NFACE}", f"RMAX = {RMAX}", f"PMAX = {PMAX}", f"RSTEP = {RSTEP}",
           f"SMAX = {SMAX}", f"SPEED0 = {SPEED0}", f"LIM = {LIM}", f"DRAWLIM = {DRAWLIM}",
           f"EXPN = {EXPN}", f"LCOOL = {LCOOL}", f"LRANGE = {LRANGE}", f"ENERGY0 = {ENERGY0}",
           f"DMG = {DMG}", f"REGEN = {REGEN}", f"COOL0 = {COOL0}", f"FIRERANGE = {FIRERANGE}",
           f"DZ = {DZ}", f"DZF = {DZF}", f"DEADWAIT = {DEADWAIT}", f"NCROSS = {len(CROSS)}",
           f"LAX0 = {LASER[0][0]}", f"LAX1 = {LASER[1][0]}", f"LAY0 = {LASER[0][1]}",
           f"LBX0 = {LASER[0][2]}", f"LBX1 = {LASER[1][2]}", f"LBY0 = {LASER[0][3]}",
           f"MAXV = {max(len(m.verts) for m in MODELS)}",
           f"MAXF = {max(len(m.faces) for m in MODELS)}",
           f"MAXE = {max(len(m.edges) for m in MODELS)}"]
    open(os.path.join(HERE, "tables.inc"), "w").write("\n".join(inc) + "\n")


if __name__ == "__main__":
    emit()
    for m in MODELS:
        print(f"{m.name:6} sh {m.sh}: {len(m.verts)} vertices, {len(m.edges)} edges, "
              f"{len(m.faces)} faces")
