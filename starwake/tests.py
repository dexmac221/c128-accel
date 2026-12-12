#!/usr/bin/env python3
"""STARWAKE tests, without an emulator: the 6502 program runs in c128sim.py
with a joystick and keys, ref.py flies the same flight, and each frame the
flight's state (every object's position and axes, the player's rates and
speed) and the VDC's bitmap are compared, the bitmap byte for byte.

  tests.py           all tests
  tests.py --cycles  also the cycles a frame of the scripted flight
"""
import random
import sys
import time

import gen
import ref
from c128sim import C128

VW, VH = gen.VIEWW, gen.VIEWH
KINJ = 0x033C
N = gen.NOBJ


def machine(mode=0, cull=1):
    m = C128()
    m.boot()
    m.poke("mode", mode)
    m.poke("cull", cull)
    return m


def step(m, joy, keys):
    m.joy = joy
    m.mem.ram[0][KINJ] = keys
    m.frames(1)


def state(m):
    lo, hi = m.peek("VL", 12 * N), m.peek("VH", 12 * N)
    v = [[0] * 12 for _ in range(N)]
    for c in range(12):
        for i in range(N):
            w = lo[c * N + i] | hi[c * N + i] << 8
            v[i][c] = w - 65536 if w >= 32768 else w
    sb = lambda b: b - 256 if b >= 128 else b
    return v, (sb(m.peek("roll")), sb(m.peek("pitch")), m.peek("speed"))


def compare(m, sc, f):
    v, rates = state(m)
    if rates != (sc.roll, sc.pitch, sc.speed):
        return f"frame {f}: rates {rates}, want {(sc.roll, sc.pitch, sc.speed)}"
    got = (m.peek("energy"), m.peek("kills") | m.peek("kills", 2)[1] << 8, m.peek("lcool"),
           m.peek("dead"), m.peek("OHP", N), m.peek("OEXP", N), m.peek("OCOOL", N))
    want = (sc.energy, sc.kills, sc.lcool, sc.dead, sc.hp, sc.exp, sc.cool)
    if got != want:
        return f"frame {f}: combat {got}, want {want}"
    for i in range(N):
        if v[i] != sc.v[i]:
            bad = [c for c in range(12) if v[i][c] != sc.v[i][c]]
            return f"frame {f}: object {i} components {bad}: {v[i]} want {sc.v[i]}"
    return None


def view(m):
    """The view's window of the VDC's bitmap, VIEWW bytes a row."""
    ram = m.vdc.ram
    return b"".join(bytes(ram[(gen.VIEWY + y) * 80 + gen.VIEWX:(gen.VIEWY + y) * 80 + gen.VIEWX + VW])
                    for y in range(VH))


def bad_bytes(m, want):
    got = view(m)
    return sum(1 for i in range(VW * VH) if got[i] != want[i])


def script(n, seed=None):
    """ref.demo's flight, then (seed) random stick and keys."""
    s = ref.demo(min(n, 120))
    rnd = random.Random(seed)
    sticks = [0, 0, ref.UP, ref.DOWN, ref.LEFT, ref.RIGHT, ref.UP | ref.LEFT,
              ref.DOWN | ref.RIGHT, ref.LEFT | ref.RIGHT, ref.FIRE]
    held = (0, 0)
    while len(s) < n:
        if rnd.random() < 0.15:
            held = (rnd.choice(sticks), rnd.choice([0, 0, 0, ref.KEY_A, ref.KEY_Z]))
        s.append(held)
    return s


def fly(n, seed=None, cull=1):
    """n frames sent at once (WAIT): the state and the VDC equal the
    reference's each frame."""
    m, sc = machine(0, cull), ref.Scene(bool(cull))
    for f, (joy, keys) in enumerate(script(n, seed)):
        step(m, joy, keys)
        want = sc.frame(joy, keys)
        err = compare(m, sc, f + 1)
        if err:
            return err
        bad = bad_bytes(m, want)
        if bad:
            return f"frame {f + 1}: {bad} bytes differ"
    return None


def respawns(n):
    """Full speed straight ahead until every object that does not hunt has
    started again ahead at least once (the state compared each frame); the
    hunters turn and follow."""
    m, sc = machine(0), ref.Scene()
    started = [False] * N
    for f in range(n):
        keys = ref.KEY_A
        before = [list(v) for v in sc.v]
        step(m, 0, keys)
        want = sc.frame(0, keys)
        for i in range(N):
            if sc.v[i][2] > before[i][2] + 1000:
                started[i] = True
        err = compare(m, sc, f + 1)
        if err:
            return err
        bad = bad_bytes(m, want)
        if bad:
            return f"frame {f + 1}: {bad} bytes differ"
    calm = [started[i] for i in range(N) if not gen.GAME[i][13]]
    return None if all(calm) else f"not all started again: {started}"


def fight(n, energy=None, after=0, firing=True):
    """ref.aim flies, firing at the nearest hunter: shots, hits taken,
    explosions, kills. energy: the player's to start with (in both);
    after: frames more with FIRE held once wrecked (flying again);
    firing: whether ref.aim fires."""
    m, sc = machine(0), ref.Scene()
    if energy is not None:
        m.poke("energy", energy)
        sc.energy = energy
    hit = wrecked = again = False
    f = 0
    while f < n + after:
        joy = ref.FIRE if sc.dead else ref.aim(sc) & (~0 if firing else ~ref.FIRE)
        keys = ref.KEY_Z if sc.speed > 4 else 0
        e, d = sc.energy, sc.dead
        step(m, joy, keys)
        want = sc.frame(joy, keys)
        f += 1
        hit |= sc.energy < e
        wrecked |= sc.dead and not d
        again |= d and not sc.dead
        err = compare(m, sc, f)
        if err:
            return err
        bad = bad_bytes(m, want)
        if bad:
            return f"frame {f}: {bad} bytes differ"
        if f >= n and not (sc.dead or wrecked) and after:
            break
    if firing and not sc.kills:
        return "no kills"
    if not hit:
        return "never hit"
    if after and not (wrecked and again):
        return f"wrecked {wrecked}, flying again {again}"
    return None


def blank(n):
    """n frames sent in the vertical blanks, then one at once: the VDC must
    equal the reference's last frame."""
    m, sc = machine(1), ref.Scene()
    s = script(n + 1, 5)
    for joy, keys in s[:n]:
        step(m, joy, keys)
        sc.frame(joy, keys)
    m.poke("mode", 0)
    step(m, *s[n])
    want = sc.frame(*s[n])
    bad = bad_bytes(m, want)
    return f"{bad} bytes differ" if bad else None


def hud():
    """The panel is on the screen outside the view, as gen.py drew it; the
    fields and bars show their values (energy 100: three characters, a full
    bar)."""
    m = C128()
    m.boot()
    m.frames(2)
    panel = gen.decor_bytes()
    ram = m.vdc.ram
    fields = set()
    for name, col, row, w in gen.FIELDS:
        fields |= {(r, c) for r in range(row, row + 8) for c in range(col, col + w)}
    for name, col, row, nb in gen.BARS:
        fields |= {(r, c) for r in range(row, row + 4) for c in range(col, col + nb)}
    bad = [(y, c) for y in range(200) for c in range(80)
           if not (gen.VIEWY <= y < gen.VIEWY + VH and gen.VIEWX <= c < gen.VIEWX + VW)
           and (y, c) not in fields and ram[y * 80 + c] != panel[y * 80 + c]]
    if bad:
        return f"{len(bad)} panel bytes differ, first {bad[:3]}"
    name, col, row, w = gen.FIELDS[1]                    # ENERGY
    if sum(1 for r in range(row, row + 8) for c in range(col, col + w) if ram[r * 80 + c]) < 8:
        return "no energy value"
    name, col, row, nb = gen.BARS[1]
    if any(ram[(row + r) * 80 + col + c] != (0xFF if c < 12 else 0xF0)
           for r in range(4) for c in range(nb)):
        return "the energy bar is not 100 pixels"
    return None


TESTS = [
    ("the scripted flight", lambda: fly(120)),
    ("a random flight", lambda: fly(200, seed=1)),
    ("hidden lines off", lambda: fly(40, seed=2, cull=0)),
    ("objects start again ahead", lambda: respawns(700)),
    ("a fight", lambda: fight(320)),
    ("wrecked, then flying again", lambda: fight(150, energy=7, after=60, firing=False)),
    ("blank mode", lambda: blank(20)),
    ("hud", hud),
]


def main():
    fails = 0
    only = [a for a in sys.argv[1:] if not a.startswith("--")]
    for name, fn in TESTS:
        if only and not any(o in name for o in only):
            continue
        t = time.time()
        err = fn()
        fails += bool(err)
        print(f"  {'FAIL' if err else 'ok  '} {name}{': ' + err if err else ''} "
              f"({time.time() - t:.1f} s)")
    if "--cycles" in sys.argv:
        m = machine(0)
        c, s = m.clk, script(120)
        for joy, keys in s:
            step(m, joy, keys)
        print(f"  scripted flight: {(m.clk - c) // len(s)} cycles a frame")
    print("all passed" if not fails else f"{fails} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
