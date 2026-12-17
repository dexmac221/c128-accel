#!/usr/bin/env python3
"""SKGAME's tests on a PC: src/skgame.cpp, built as a library
(build/host/libskgame.so, see game.sh), against the Python.

1. The game: the C++ scene and starwake/ref.py's, frame by frame, under
   the scripted flight, the test pilot, and random sticks and keys (with
   deaths and new starts): every view byte and every number of the state.
2. The encoder: the C++ and skaccel/pifw.py's, on random screens.
3. The whole Pi in the C128 model: client.prg (the ROM's client) reads
   the C++ Pi's frames in c128sim, with the real VDC's timing; after every
   frame the VDC must hold what the Pi thinks it holds. The frames a
   second in the model, and pictures.

  gametest.py [--frames N] [--png DIR]
"""
import ctypes as C
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SK = os.path.join(HERE, "..", "..", "skaccel")
sys.path.insert(0, SK)

import pifw                             # noqa: E402 (puts starwake on the path)
import gen                              # noqa: E402
import ref                              # noqa: E402

LIB = C.CDLL(os.path.join(HERE, "..", "build", "host", "libskgame.so"))
I32 = C.c_int32


KEYS = [0xFE, 0xFE, 0xFD, 0xFD, 0xFF, 0xFF, 0xFF, 0x7F, 0x10, 0x20, 0x04, 0x10, 0x01, 0x01, 0x01, 0x10]


class Scene(C.Structure):
    _fields_ = [("v", I32 * 12 * 5)] + [(n, I32 * 5) for n in ("spd", "ra", "rb", "hp", "exp", "cool")] \
        + [(n, I32) for n in "roll pitch speed tidyi tick energy kills lcool regen dead deadt lasnow cull".split()] \
        + [("rng", C.c_uint32), ("stars", I32 * 2 * 16)]


assert C.sizeof(Scene) == LIB.sk_scene_size()
LIB.sk_pi_frame.argtypes = [C.c_void_p, C.c_uint64, C.c_void_p, C.c_uint32]
LIB.sk_pi_shadow.restype = C.POINTER(C.c_uint8)
LIB.sk_pi_scene.restype = C.POINTER(Scene)
for f in ("sk_scene_init", "sk_scene_frame", "sk_aim", "sk_encode", "sk_pi_init", "sk_pi_input", "sk_pi_set_fps",
          "sk_pi_set_fill"):
    getattr(LIB, f).argtypes = None


def state_py(sc):
    return (tuple(tuple(x) for x in sc.v), tuple(sc.spd), tuple(sc.ra), tuple(sc.rb), tuple(sc.hp),
            tuple(sc.exp), tuple(sc.cool), sc.roll, sc.pitch, sc.speed, sc.tidyi, sc.tick, sc.energy,
            sc.kills, sc.lcool, sc.regen, sc.dead, sc.deadt, sc.lasnow, sc.rng.s,
            tuple(tuple(s) for s in sc.stars))


def state_c(s):
    return (tuple(tuple(s.v[i]) for i in range(5)), tuple(s.spd), tuple(s.ra), tuple(s.rb), tuple(s.hp),
            tuple(s.exp), tuple(s.cool), s.roll, s.pitch, s.speed, s.tidyi, s.tick, s.energy,
            s.kills, s.lcool, s.regen, s.dead, s.deadt, s.lasnow, s.rng,
            tuple(tuple(s.stars[i]) for i in range(16)))


def game_test(name, inputs, cull=True):
    """inputs(k, py_scene) -> (joy, keys, cull or None)"""
    py = ref.Scene(cull=cull)
    cs = Scene()
    LIB.sk_scene_init(C.byref(cs), int(cull))
    buf = (C.c_uint8 * (gen.VIEWW * gen.VIEWH))()
    deaths = restarts = shots = 0
    k = 0
    for k, (joy, keys, cl) in enumerate(inputs(py)):
        if cl is not None:
            py.cull = cl
            cs.cull = int(cl)
        dead = py.dead
        want = py.frame(joy, keys)
        LIB.sk_scene_frame(C.byref(cs), joy, keys, buf)
        deaths += py.dead and not dead
        restarts += dead and not py.dead
        shots += py.lasnow
        if bytes(buf) != bytes(want):
            diff = sum(1 for a, b in zip(bytes(buf), want) if a != b)
            print(f"  {name}: frame {k}: the view differs ({diff} bytes)")
            return False
        if state_c(cs) != state_py(py):
            a, b = state_c(cs), state_py(py)
            names = "v spd ra rb hp exp cool roll pitch speed tidyi tick energy kills lcool regen dead deadt lasnow rng stars".split()
            print(f"  {name}: frame {k}: the state differs in",
                  [n for n, x, y in zip(names, a, b) if x != y])
            return False
    print(f"  {name}: {k + 1} frames the same; {shots} shots, {py.kills} kills, {deaths} deaths, {restarts} new starts")
    return True


def scripted(py):
    for joy, keys in ref.demo(200):
        yield joy, keys, None


def pilot(n, z=True):
    def gen_(py):
        for k in range(n):
            joy = ref.FIRE if py.dead else ref.aim(py)
            keys = ref.KEY_Z if z and py.speed > 4 else 0
            yield joy, keys, None
    return gen_


def randomly(n, seed):
    def gen_(py):
        r = random.Random(seed)
        joy = keys = 0
        hold = 0
        for k in range(n):
            if hold == 0:
                joy = r.choice([0, 0, ref.UP, ref.DOWN, ref.LEFT, ref.RIGHT, ref.LEFT | ref.UP,
                                ref.RIGHT | ref.DOWN]) | (ref.FIRE if r.random() < 0.4 else 0)
                keys = r.choice([0, 0, 0, ref.KEY_A, ref.KEY_Z])
                hold = r.randint(1, 30)
            hold -= 1
            cl = (r.random() < 0.5) if r.random() < 0.01 else None
            if py.dead and k % 40 == 0:
                joy |= ref.FIRE
            yield joy, keys, cl
    return gen_


def encoder_test(n=300, seed=1):
    r = random.Random(seed)
    fw = pifw.StarwakePi(pilot=True, max_lit=16)
    for t in range(n):
        want, mask = bytearray(16000), bytearray(16000)
        shadow = bytearray(r.getrandbits(8) for _ in range(16000)) if t % 3 else bytearray(16000)
        for _ in range(r.randint(0, 40)):           # rectangles, some like the shadow
            a, w, h = r.randrange(16000), r.randint(1, 60), r.randint(1, 20)
            v = r.choice([0, 0xFF, None, "shadow"])
            for y in range(h):
                for x in range(w):
                    b = a + y * 80 + x
                    if b < 16000:
                        mask[b] = 1
                        want[b] = (r.getrandbits(8) if v is None else shadow[b] if v == "shadow" else v)
        known = t % 7 != 0
        fw.shadow, fw.known = bytearray(shadow), known
        out_py = bytearray()
        fw.encode({a: want[a] for a in range(16000) if mask[a]}, out_py)
        sh = (C.c_uint8 * 16000).from_buffer_copy(shadow)
        out = (C.c_uint8 * 65536)()
        nb = LIB.sk_encode((C.c_uint8 * 16000).from_buffer_copy(want),
                           (C.c_uint8 * 16000).from_buffer_copy(mask), int(known), sh, out, 65536)
        if bytes(out[:nb]) != bytes(out_py) or bytes(sh) != bytes(fw.shadow):
            print(f"  encoder: case {t} differs ({nb} bytes against {len(out_py)})")
            return False
    print(f"  encoder: {n} random screens, the same commands")
    return True


class PiFirmware:
    """The C++ Pi on the model's cartridge port, as kernel_game.cpp runs it:
    a $DE01 write takes the next frame, built at the C128's clock."""

    def __init__(self, pilot=True, fill=0):
        self.pi = C.create_string_buffer(LIB.sk_pi_size())
        LIB.sk_pi_init(self.pi, int(pilot), 0)
        LIB.sk_pi_set_fill(self.pi, int(fill))
        self.out = (C.c_uint8 * 32768)()
        self.stream, self.pos = b"", 0
        self.joy = self.keys = 0
        self.clock = None
        self.frames = 0
        self.sizes = []

    def io_read(self, a):
        if a == 0xDF00:
            if self.pos < len(self.stream):
                self.pos += 1
                return self.stream[self.pos - 1]
            return 0
        return {0xDF01: 1, 0xDF02: ord("S"), 0xDF03: ord("K"), 0xDF04: 2, 0xDF05: 0x82}.get(a, KEYS[a - 0xDF06] if 0xDF06 <= a < 0xDF16 else 0xFF)

    def io_write(self, a, v):
        if a == 0xDE00:
            self.joy = v
        elif a == 0xDE01:
            self.keys = v
            LIB.sk_pi_input(self.pi, self.joy, self.keys)
            n = LIB.sk_pi_frame(self.pi, self.clock() if self.clock else 0, self.out, 32768)
            assert n, "a frame did not fit"
            self.stream, self.pos = bytes(self.out[:n]), 0
            self.frames += 1
            self.sizes.append(n)

    def shadow(self):
        return bytes(LIB.sk_pi_shadow(self.pi)[:16000])


def model_test(frames, png=None, fill=0):
    import bench
    from sidekick import Machine
    bench.build()
    fw = PiFirmware(pilot=True, fill=fill)
    view = "fill" if fill else "wire"
    m = Machine(os.path.join(SK, "client.prg"), os.path.join(SK, "client.lbl"), fw, "real")
    m.boot()
    m.poke("mode", 2)
    bad, c0, f0 = 0, None, 0
    for k in range(frames):
        if k % 50 == 49 and c0 is not None:     # the frames a second, as the kernel counts them
            secs = (m.clk - c0) / 2_000_000
            LIB.sk_pi_set_fps(fw.pi, int((fw.frames - f0) / secs))
        m.frames(1)
        if k == 1:
            c0, f0 = m.clk, fw.frames
        if bytes(m.vdc.ram[:16000]) != fw.shadow():
            bad += 1
        if png and k in (60, frames - 1):
            picture(m.vdc.ram, os.path.join(png, f"skgame_{view}_{k}.png"))
    secs = (m.clk - c0) / 2_000_000
    sc = LIB.sk_pi_scene(fw.pi).contents
    print(f"  model, {view}: {frames} frames, {bad} with the VDC unlike the Pi's shadow; "
          f"{(fw.frames - f0) / secs:.1f} frames a second; {m.vdc.lost} writes lost; "
          f"stream {sum(fw.sizes[2:]) // max(1, len(fw.sizes) - 2)} bytes a frame on average, "
          f"at most {max(fw.sizes[2:])}; the pilot: {sc.kills} kills, energy {sc.energy}")
    return bad == 0


def picture(ram, path):
    from PIL import Image
    im = Image.new("1", (640, 200))
    px = im.load()
    for y in range(200):
        for xb in range(80):
            b = ram[y * 80 + xb]
            for i in range(8):
                px[xb * 8 + i, y] = (b >> (7 - i)) & 1
    im.resize((1280, 800)).save(path)
    print("  picture:", path)


def main():
    frames = 400
    png = None
    args = sys.argv[1:]
    if "--frames" in args:
        frames = int(args[args.index("--frames") + 1])
    if "--png" in args:
        png = args[args.index("--png") + 1]
    ok = True
    print("the game, C++ against ref.py:")
    ok &= game_test("scripted flight", scripted)
    ok &= game_test("test pilot", pilot(3000))
    ok &= game_test("test pilot, no Z", pilot(2000, z=False))
    ok &= game_test("hidden lines off", pilot(1000), cull=False)
    for seed in (1, 2, 3):
        ok &= game_test(f"random sticks {seed}", randomly(4000, seed))
    print("the encoder, C++ against pifw.py:")
    ok &= encoder_test()
    print("the Pi in the C128 model:")
    ok &= model_test(frames, png, fill=0)
    ok &= model_test(frames, png, fill=1)
    print("all good" if ok else "FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
