#!/usr/bin/env python3
"""STARWAKE reference: the 6502's pipeline in Python, integer for integer.

Scene().frame() advances the scene one frame and returns the view as the
VDC should show it: VIEWH rows of VIEWW bytes, a bit a pixel (the view's
window in the VDC's bitmap). The 6502 must
produce the same bytes (tests.py compares them).

  ref.py OUT.png [FRAMES]   frame FRAMES of the scripted flight (demo())
"""
import sys

import gen
from gen import CX, CY, VIEWH, ZNEAR, SIN, RZ, RY

W = gen.W
VW = gen.VIEWW                  # the view's bytes a row


def asr(v, n):
    return v >> n               # Python's >> on negatives is the 6502's arithmetic shift


def smul(a, b):
    """Signed 8x8 -> 16 (the 6502 uses quarter squares; the product is exact)."""
    return a * b


def tmul(a, b):
    """The fast product: both operands -64..63 (quarter squares of the signed
    sum and difference, which then fit in a byte)."""
    assert -64 <= a <= 63 and -64 <= b <= 63, (a, b)
    return gen.TQ[(a + b) & 255] - gen.TQ[(b - a) & 255]


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def matrix(a, b, c):
    """Rz(c) Rx(b) Ry(a) with entries -64..63 (64 = 1)."""
    sa, ca = SIN[a], SIN[a + 64]
    sb, cb = SIN[b], SIN[b + 64]
    sc, cc = SIN[c], SIN[c + 64]
    t1 = asr(smul(sb, sa), 7)
    t2 = asr(smul(sb, ca), 7)
    t3 = asr(smul(cb, sa), 7)
    t4 = asr(smul(cb, ca), 7)
    m = [[asr(smul(cc, ca) - smul(sc, t1), 7), asr(-smul(sc, cb), 7),
          asr(smul(cc, sa) + smul(sc, t2), 7)],
         [asr(smul(sc, ca) + smul(cc, t1), 7), asr(smul(cc, cb), 7),
          asr(smul(sc, sa) - smul(cc, t2), 7)],
         [-t3, sb, t4]]
    return [[asr(clamp(v, -127, 127), 1) for v in row] for row in m]


def project(cx, cy, cz):
    """Screen x, y of a point in camera space (quarter units), or None when
    it is too near or too far to the side."""
    if cz < ZNEAR:
        return None
    s, zz = 0, cz
    while zz >= 256:
        zz >>= 1
        s += 1
    ax, ay = abs(cx) >> s, abs(cy) >> s
    if ax >= 1024 or ay >= 1024:
        return None
    xo = (ax * RZ[zz - 128]) >> 7
    yo = (ay * RY[zz - 128]) >> 7
    return (CX + xo if cx >= 0 else CX - xo, CY - yo if cy >= 0 else CY + yo)


def code(x, y):
    return (x < 0) | (x > W - 1) << 1 | (y < 0) << 2 | (y > VIEWH - 1) << 3


def search(lx, ly, hx, hy):
    """From an inside point towards an outside one: the last inside point."""
    while True:
        mx, my = (lx + hx) >> 1, (ly + hy) >> 1
        if (mx == lx and my == ly) or (mx == hx and my == hy):
            return lx, ly
        if code(mx, my) == 0:
            lx, ly = mx, my
        else:
            hx, hy = mx, my


def clip(x1, y1, x2, y2):
    c1, c2 = code(x1, y1), code(x2, y2)
    if c1 & c2:
        return None
    if c1 == 0 and c2 == 0:
        return x1, y1, x2, y2
    if c1 == 0:
        ix, iy = x1, y1
    elif c2 == 0:
        ix, iy = x2, y2
    else:                       # both outside: find a point inside, if any
        ax, ay, bx, by = x1, y1, x2, y2
        while True:
            mx, my = (ax + bx) >> 1, (ay + by) >> 1
            cm = code(mx, my)
            if cm == 0:
                ix, iy = mx, my
                break
            if (mx == ax and my == ay) or (mx == bx and my == by):
                return None
            if cm & code(ax, ay):
                ax, ay = mx, my
            else:
                bx, by = mx, my
    if c1:
        x1, y1 = search(ix, iy, x1, y1)
    if c2:
        x2, y2 = search(ix, iy, x2, y2)
    return x1, y1, x2, y2


def plot(buf, x, y):
    buf[y * VW + (x >> 3)] |= 0x80 >> (x & 7)


def line(buf, x1, y1, x2, y2):
    if x1 > x2:
        x1, y1, x2, y2 = x2, y2, x1, y1
    dx = x2 - x1
    if dx > 255:
        mx, my = (x1 + x2) >> 1, (y1 + y2) >> 1
        line(buf, x1, y1, mx, my)
        line(buf, mx, my, x2, y2)
        return
    dy = y2 - y1
    sy = 1 if dy >= 0 else -1
    ady = abs(dy)
    x, y = x1, y1
    if dx >= ady:
        err = dx >> 1
        for _ in range(dx + 1):
            plot(buf, x, y)
            err -= ady
            if err < 0:
                y += sy
                err += dx
            x += 1
    else:
        err = ady >> 1
        for _ in range(ady + 1):
            plot(buf, x, y)
            err -= dx
            if err < 0:
                x += 1
                err += ady
            y += sy


class Rng:
    """16-bit xorshift (7, 9, 8)."""

    def __init__(self, seed=0xACE1):
        self.s = seed

    def next(self):
        s = self.s
        s ^= (s << 7) & 0xFFFF
        s ^= s >> 9
        s ^= (s << 8) & 0xFFFF
        self.s = s
        return s




UP, DOWN, LEFT, RIGHT, FIRE = 1, 2, 4, 8, 16       # the joystick's bits
KEY_A, KEY_Z = 4, 8                                 # the keys' bits (see main.s)
U = gen.U


def ms(a, v):
    """a * v >> 8: a small angle or speed (a byte) times a 16-bit value.
    The 6502 does a * (v >> 8) by quarter squares of the signed sum and
    difference, which must fit a signed byte."""
    assert -128 <= (v >> 8) + a <= 127 and -128 <= (v >> 8) - a <= 127, (a, v)
    return (a * v) >> 8


def ax8(v):
    """An axis component as a matrix entry, -64..63 (64 = 1)."""
    return clamp(v >> 8, -64, 63)


def sh14(s):
    assert -(1 << 29) <= s < (1 << 29), s
    return s >> 14


def ramp(v, toward, step, top):
    """A rate following the stick: up or down by step, or back to 0."""
    if toward > 0:
        return min(v + step, top)
    if toward < 0:
        return max(v - step, -top)
    return max(v - step, 0) if v > 0 else min(v + step, 0)


class Scene:
    """The flight. Per object, 12 components (position, side, roof, nose,
    each x y z) in the camera's space, a speed along its nose, its own roll
    and pitch. frame(joy, keys) advances one frame and draws it."""

    def __init__(self, cull=True):
        self.cull = cull
        self.rng = Rng()
        self.lasnow = 0
        self.restart()
        self.stars = [self.newstar() for _ in range(gen.NSTARS)]

    def restart(self):
        """The flight's start (the random numbers go on)."""
        self.v = [[o[1], o[2], o[3]] + [c for axis in o[4] for c in axis] for o in gen.GAME]
        self.spd = [o[5] for o in gen.GAME]
        self.ra = [o[6] for o in gen.GAME]
        self.rb = [o[7] for o in gen.GAME]
        self.hp = [o[11] for o in gen.GAME]
        self.exp = [0] * gen.NOBJ           # exploding: its frame 1..EXPN
        self.cool = [0] * gen.NOBJ          # frames before it may fire again
        self.roll = self.pitch = 0
        self.speed = gen.SPEED0
        self.tidyi = self.tick = 0
        self.energy, self.kills = gen.ENERGY0, 0
        self.lcool = self.regen = 0
        self.dead = self.deadt = 0

    # --- the flight ---------------------------------------------------------
    def controls(self, joy, keys):
        self.roll = ramp(self.roll, (joy & RIGHT and 1) - (joy & LEFT and 1), gen.RSTEP, gen.RMAX)
        self.pitch = ramp(self.pitch, (joy & DOWN and 1) - (joy & UP and 1), gen.RSTEP, gen.PMAX)
        if keys & KEY_A:
            self.speed = min(self.speed + 1, gen.SMAX)
        elif keys & KEY_Z:
            self.speed = max(self.speed - 1, 0)

    @staticmethod
    def minsky(v, p, q, a):
        """Turn components p, q by a (1/256 rad): p -= a q, then q += a p."""
        v[p] -= ms(a, v[q])
        v[q] += ms(a, v[p])

    def shoot(self, joy):
        """FIRE: the laser hits the nearest object straight ahead (its
        centre within its size of the view's axis)."""
        if self.lcool:
            self.lcool -= 1
        if not (joy & FIRE and self.lcool == 0):
            return
        self.lasnow, self.lcool = 1, gen.LCOOL
        best = None
        for i in range(gen.NOBJ):
            px, py, pz = self.v[i][0:3]
            r = gen.GAME[i][12]
            if (self.exp[i] == 0 and 0 < pz < gen.LRANGE and abs(px) < r and abs(py) < r
                    and (best is None or pz < self.v[best][2])):
                best = i
        if best is not None and self.hp[best]:
            self.hp[best] -= 1
            if self.hp[best] == 0:
                self.exp[best] = 1
                self.kills = min(self.kills + 1, 999)

    def pilot(self, i):
        """An enemy turns its nose to the camera: roll to bring it above,
        pitch to bring it ahead; it fires when it is nearly ahead and near."""
        o, v = gen.GAME[i], self.v[i]
        p = v[0:3]
        k, big = 0, max(abs(c) for c in p)
        while big >> k > 63:
            k += 1
        ps = [asr(c, k) for c in p]
        # where the camera is, along its side, roof and nose (-pos . axis)
        s, r, n = (-sum(ax8(v[3 + 3 * a + c]) * ps[c] for c in range(3)) for a in range(3))
        self.ra[i] = o[13] if s > gen.DZ else -o[13] if s < -gen.DZ else 0
        if r > gen.DZ or (-gen.DZ <= r and n < 0):
            self.rb[i] = o[14]
        elif r < -gen.DZ:
            self.rb[i] = -o[14]
        else:
            self.rb[i] = 0
        if (n > 0 and abs(s) <= gen.DZF and abs(r) <= gen.DZF and big < gen.FIRERANGE
                and self.cool[i] == 0):
            self.cool[i] = gen.COOL0
            self.energy = max(self.energy - gen.DMG, 0)

    def move(self, i):
        v = self.v[i]
        if self.cool[i]:
            self.cool[i] -= 1
        if self.roll:                               # the world turns the other way
            for b in (0, 3, 6, 9):
                self.minsky(v, b, b + 1, self.roll)
        if self.pitch:
            for b in (0, 3, 6, 9):
                self.minsky(v, b + 1, b + 2, self.pitch)
        v[2] -= self.speed
        if self.spd[i]:
            for c in range(3):
                v[c] += (ax8(v[9 + c]) * self.spd[i]) >> 6
        if self.exp[i] == 0 and gen.GAME[i][13]:
            self.pilot(i)
        if self.ra[i]:                              # its own roll: side and roof
            for c in range(3):
                self.minsky(v, 3 + c, 6 + c, self.ra[i])
        if self.rb[i]:                              # its own pitch: roof and nose
            for c in range(3):
                self.minsky(v, 6 + c, 9 + c, self.rb[i])
        if self.exp[i]:
            self.exp[i] += 1
            if self.exp[i] > gen.EXPN:
                self.respawn(i)
                return
        if any(abs(v[c]) > gen.LIM for c in range(3)):
            self.respawn(i)

    def respawn(self, i):
        """Again ahead, facing the camera; maybe new rates and speed."""
        o, v = gen.GAME[i], self.v[i]
        v[0] = (self.rng.next() & 0x7FF) - 1024
        v[1] = (self.rng.next() & 0x3FF) - 512
        v[2] = 5000 + (self.rng.next() & 0x7FF)
        v[3:12] = [c for axis in gen.FACING for c in axis]
        self.hp[i], self.exp[i], self.cool[i] = o[11], 0, 0
        if o[8]:
            r = self.rng.next()
            self.ra[i] = (r & 7) - 3
            self.rb[i] = (r >> 3 & 7) - 3
            self.spd[i] = o[9] + (r >> 8 & o[10])

    def tidy(self, i):
        """The axes square and of length U again: the nose by a Newton step,
        the roof made square to it and the same, the side their product."""
        v = self.v[i]
        n = v[9:12]
        f = (3 * U - sh14(sum(c * c for c in n))) >> 1
        n = [sh14(c * f) for c in n]
        r = v[6:9]
        d = sh14(sum(r[c] * n[c] for c in range(3)))
        r = [r[c] - sh14(n[c] * d) for c in range(3)]
        g = (3 * U - sh14(sum(c * c for c in r))) >> 1
        r = [sh14(c * g) for c in r]
        s = [sh14(r[1] * n[2] - r[2] * n[1]), sh14(r[2] * n[0] - r[0] * n[2]),
             sh14(r[0] * n[1] - r[1] * n[0])]
        v[3:12] = s + r + n

    def advance(self, joy, keys):
        self.lasnow = 0
        if self.dead:
            self.deadt = min(self.deadt + 1, 255)
            if self.deadt >= gen.DEADWAIT and joy & FIRE:
                self.restart()
            return
        self.controls(joy, keys)
        self.shoot(joy)
        for i in range(gen.NOBJ):
            self.move(i)
        self.tick ^= 1                  # an object tidied every other frame
        if self.tick:
            self.tidy(self.tidyi)
            self.tidyi = (self.tidyi + 1) % gen.NOBJ
        if self.energy == 0:
            self.dead, self.deadt = 1, 0
            self.roll = self.pitch = self.speed = 0
        else:
            self.regen += 1
            if self.regen == gen.REGEN:
                self.regen = 0
                self.energy = min(self.energy + 1, gen.ENERGY0)
        for comp in self.v:
            assert all(-32768 <= c < 32768 for c in comp), comp

    # --- drawing ------------------------------------------------------------
    def draw_object(self, buf, i):
        """The faces that look at the camera first; then only the vertices
        of the edges to draw are projected. None (nothing drawn) when the
        object is too far or one of them is too near or too far to the side."""
        o, v = gen.GAME[i], self.v[i]
        m = gen.MODELS[o[0]]
        px, py, pz = v[0:3]
        if any(abs(c) >= gen.DRAWLIM for c in (px, py, pz)):
            return None
        mt = [[ax8(v[3 + 3 * k + row]) for k in range(3)] for row in range(3)]
        f = gen.EXPA[self.exp[i]]
        # the camera's direction in the model's space: pm = M^T ps >> 7, with
        # ps the position brought within -64..63 (>> k); a face looks at the
        # camera when pm . n + (d >> (k + 1)) < 0
        k, big = 0, max(abs(px), abs(py), abs(pz))
        while big >> k > 63:
            k += 1
        ps = (asr(px, k), asr(py, k), asr(pz, k))
        pm = [asr(sum(smul(mt[i][j], ps[i]) for i in range(3)), 7) for j in range(3)]
        vis = []
        for n, d in m.faces:
            dot = sum(tmul(pm[j], n[j]) for j in range(3)) + asr(d << m.sh, k + 1)
            vis.append(dot < 0 or not self.cull or f)
        edges = [e for e in m.edges if vis[e[2]] or vis[e[3]]]
        need = sorted({e[0] for e in edges} | {e[1] for e in edges})
        shift = 4 - m.sh
        pts = {}
        for vi in need:
            vv = m.verts[vi]
            r = [asr(sum(tmul(mt[row][k], vv[k]) for k in range(3)), shift) for row in range(3)]
            if f:                                   # exploding: farther out
                r = [ms(f, c) << 3 for c in r]
            p = project(4 * px + r[0], 4 * py + r[1], 4 * pz + r[2])
            if p is None:
                return None
            pts[vi] = p
        for a, b, f1, f2 in edges:
            (ax_, ay_), (bx_, by_) = pts[a], pts[b]
            if f:                                   # exploding: the middle quarter
                dx, dy = bx_ - ax_, by_ - ay_
                ax_, ay_, bx_, by_ = (ax_ + ((3 * dx) >> 3), ay_ + ((3 * dy) >> 3),
                                      ax_ + ((5 * dx) >> 3), ay_ + ((5 * dy) >> 3))
            c = clip(ax_, ay_, bx_, by_)
            if c:
                line(buf, *c)
        return pts

    # --- the stars -------------------------------------------------------------
    def newstar(self):
        """In eighths of a pixel from the centre, y down and in x's pixels
        (the screen's rows are 115/256 of that): near the centre when the
        ship is moving, anywhere in the view when it is nearly still."""
        if self.speed >= 4:
            r = self.rng.next()
            x = (r & 0x7F) + 16
            if r & 0x80:
                x = -x
            r = self.rng.next()
            y = (r & 0x7F) + 16
            if r & 0x80:
                y = -y
        else:
            x = (self.rng.next() & 0x7FF) - 1024
            y = (self.rng.next() & 0x3FF) - 512
        return [x, y]

    def spos(self, st):
        t = st[1] >> 4
        if not -96 <= t <= 95:
            return None
        x, y = CX + (st[0] >> 3), CY + ((t * gen.STARY) >> 7)
        return None if code(x, y) else (x, y)

    def draw_stars(self, buf, moving=True):
        """Dust: turned by the roll and moved by the pitch as the objects
        are, and flying out of the centre with the speed."""
        for st in self.stars:
            if moving:
                if self.roll:
                    st[0] += ms(self.roll, st[1])
                    st[1] -= ms(self.roll, st[0])
                if self.pitch:
                    st[1] += (gen.KX * self.pitch) >> 5
                if self.speed:
                    st[0] += ms(self.speed, st[0])
                    st[1] += ms(self.speed, st[1])
            p = self.spos(st)
            if p is None:
                st[:] = self.newstar()
                p = self.spos(st)
            plot(buf, *p)

    def frame(self, joy=0, keys=0):
        self.advance(joy, keys)
        buf = bytearray(VW * VIEWH)
        for i in range(gen.NOBJ):
            self.draw_object(buf, i)
        self.draw_stars(buf)
        for c, r, b in gen.CROSS:
            buf[r * VW + c] |= b
        if self.lasnow:
            for ln in gen.LASER:
                line(buf, *ln)
        return buf


def image(buf, rows=VIEWH):
    from PIL import Image
    img = Image.new("1", (W, rows))
    px = img.load()
    for y in range(rows):
        for c in range(VW):
            b = buf[y * VW + c]
            if b:
                for k in range(8):
                    if b & (0x80 >> k):
                        px[c * 8 + k, y] = 1
    return img.resize((W, rows * 2))


def demo(n):
    """A scripted flight for the pictures and the tests: frame k's joystick
    and keys."""
    script = []
    for k in range(n):
        joy = keys = 0
        if 10 <= k < 30:
            keys = KEY_A
        if 20 <= k < 45:
            joy |= RIGHT
        if 50 <= k < 70:
            joy |= DOWN
        if 80 <= k < 95:
            joy |= LEFT | UP
        if 100 <= k < 110:
            keys = KEY_Z
        if 112 <= k < 140:
            joy |= FIRE
        script.append((joy, keys))
    return script


def aim(sc):
    """A test pilot: the joystick that brings the nearest hunting enemy
    ahead (roll it above the centre, then climb to it), firing."""
    best = None
    for i, o in enumerate(gen.GAME):
        if o[13] and not sc.exp[i] and sc.v[i][2] > 0:
            if best is None or sc.v[i][2] < sc.v[best][2]:
                best = i
    if best is None:
        return FIRE
    px, py, pz = sc.v[best][0:3]
    joy = FIRE
    if py < -abs(px) // 4 or abs(px) > max(abs(py) // 4, 24):
        joy |= RIGHT if px >= 0 else LEFT
    elif py > 24:
        joy |= DOWN
    return joy


if __name__ == "__main__":
    out = sys.argv[1]
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    sc = Scene()
    for joy, keys in demo(n):
        buf = sc.frame(joy, keys)
    image(buf).save(out)
    print(out, sum(bin(b).count("1") for b in buf), "pixels", sum(1 for b in buf if b), "bytes")
