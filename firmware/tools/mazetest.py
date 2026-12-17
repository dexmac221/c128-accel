#!/usr/bin/env python3
"""SKMAZE's tests on a PC: src/skmaze.cpp, built as a library
(build/host/libskmaze.so, see maze.sh), against VDC3D's Python.

1. The renderer: the C++ view and vdc3d/ref.py's frame(), byte for byte
   (screen codes and attributes), for random places and angles in the map,
   every floor mode, with and without the gun's flash, with drones awake
   and asleep and explosions at every age around the player.

  mazetest.py [N]
"""
import ctypes as C
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
VDC3D = os.path.join(HERE, "..", "..", "..", "vdc3d")
sys.path.insert(0, VDC3D)
_cwd = os.getcwd()
os.chdir(VDC3D)
import gen                              # noqa: E402
import ref                              # noqa: E402
os.chdir(_cwd)

LIB = C.CDLL(os.path.join(HERE, "..", "build", "host", "libskmaze.so"))
LIB.mz_clock_when.restype = C.c_uint64
LIB.mz_clock_when.argtypes = [C.c_void_p, C.c_uint64, C.c_uint64, C.c_uint32, C.c_uint64, C.c_uint32]
LIB.mz_clock_period.restype = C.c_uint64
LIB.mz_clock_flip.argtypes = [C.c_void_p, C.c_uint64]
LIB.mz_clock_copy.argtypes = [C.c_void_p, C.c_uint64, C.c_uint32]
LIB.mz_keys.restype = C.POINTER(C.c_uint8)
LIB.mz_pi_shadow.restype = C.POINTER(C.c_uint8)
LIB.mz_pi_frame.argtypes = [C.c_void_p, C.c_uint64, C.c_void_p, C.c_uint32]
VIEW = gen.VW * gen.VH


def free_cells():
    return [(x, y) for y in range(32) for x in range(32) if not gen.MAP[y * 32 + x]]


def render_test(n, seed=1):
    r = random.Random(seed)
    cells = free_cells()
    codes, attrs = (C.c_uint8 * VIEW)(), (C.c_uint8 * VIEW)()
    for k in range(n):
        cx, cy = r.choice(cells)
        px = cx * 256 + r.randint(gen.RADIUS, 255 - gen.RADIUS)
        py = cy * 256 + r.randint(gen.RADIUS, 255 - gen.RADIUS)
        if k % 10 == 0:                 # on a cell's edge (ref.py moves it by 1)
            px = cx * 256 + (0 if k % 20 else 128)
        ang = r.randrange(gen.ANG)
        floor = k % 4
        firing = r.random() < 0.3
        anim = r.randrange(32)
        swph = r.randrange(16)
        objs = []
        for _ in range(r.randint(0, 10)):
            ox, oy = r.choice(cells)
            if r.random() < 0.5:        # near the player, so they are big
                ox, oy = cx + r.randint(-3, 3), cy + r.randint(-3, 3)
            t = r.choice([1, 1, 2, 3])
            objs.append((ox * 256 + r.randint(0, 255), oy * 256 + r.randint(0, 255), t,
                         r.randint(0, 1), r.randint(0, gen.BOOM_TIME)))
        want_c, want_a = ref.frame(px, py, ang, objs, firing, anim, swph, floor)
        flat = (C.c_int32 * (5 * max(1, len(objs))))(*[v for o in objs for v in o])
        LIB.mz_frame(px, py, ang, flat, len(objs), int(firing), anim, swph, floor, codes, attrs)
        if list(codes) != want_c or list(attrs) != want_a:
            dc = sum(1 for a, b in zip(codes, want_c) if a != b)
            da = sum(1 for a, b in zip(attrs, want_a) if a != b)
            print(f"  renderer: case {k} differs: {dc} codes, {da} attributes "
                  f"(x {px} y {py} angle {ang} floor {floor} firing {firing}, {len(objs)} objects)")
            return False
    print(f"  renderer: {n} views the same (every floor mode, flashes, drones, explosions)")
    return True


class MGame(C.Structure):
    _fields_ = [(n, C.c_int32) for n in "px py ang state health ammo left cool flash hurt swph lastspc fired msg floor".split()] \
        + [("rnd", C.c_uint32), ("ticks", C.c_uint32)]


LIB.mz_pi_game.restype = C.POINTER(MGame)


NOFC = 0xFFFFFF00


class MazeFirmware:
    """The C++ maze Pi on the model's cartridge port, as kernel_game.cpp
    runs it: a $DE01 write takes the frame built before (the Pi builds the
    next one while the C128 copies this one), each frame drawn for the
    blank it will show at, and held to it (MzClock: the Pi sees the C128
    read each frame's $FC and the byte after it; a $FC read too early gets
    $FC again). clocked=False: drawn for the moment it is built, as SKMAZE
    1 did."""

    def __init__(self, clocked=True):
        self.pi = C.create_string_buffer(LIB.mz_pi_size())
        LIB.mz_pi_init(self.pi, 0)
        self.mc = C.create_string_buffer(LIB.mz_clock_size())
        LIB.mz_clock_init(self.mc)
        self.clocked = clocked
        self.out = (C.c_uint8 * 32768)()
        self.keys_tab = bytes(LIB.mz_keys()[:16])
        self.stream, self.pos = b"", 0
        self.cur = self.ready = None        # (stream, $FC's place, shadow after it, angle, target)
        self.swap_at, self.fc_at, self.last_fc = 0, None, 0
        self.joy = 0
        self.clock = None
        self.frames, self.sizes = 0, []
        self.flips = []                     # (when, the angle the frame shown was drawn with)

    def now(self):
        return self.clock() if self.clock else 0

    def build(self, now, queued, prev):
        when = LIB.mz_clock_when(self.mc, now, self.swap_at, queued, prev, self.last_fc) if self.clocked else now
        n = LIB.mz_pi_frame(self.pi, when, self.out, 32768)
        assert n, "a frame did not fit"
        fc = LIB.mz_pi_fcpos(self.pi)
        if fc < n:
            self.last_fc = fc
        self.sizes.append(n)
        return bytes(self.out[:n]), fc, self.shadow_now(), LIB.mz_pi_game(self.pi).contents.ang, when

    def io_read(self, a):
        if a == 0xDF00:
            if self.pos < len(self.stream):
                p = self.pos
                self.pos += 1
                if p == self.cur[1]:
                    if self.fc_at is None:
                        self.fc_at = self.now()     # its copy done
                    if self.clocked and self.now() + LIB.mz_clock_period(self.mc) < self.cur[4]:
                        self.pos = p                # too early: a blank more
                        return 0xFC
                elif p == self.cur[1] + 1:
                    LIB.mz_clock_flip(self.mc, self.now())
                    self.flips.append((self.now(), self.cur[3]))
                return self.stream[p]
            return 0
        if a == 0xDF05:
            return 0x40
        if 0xDF06 <= a < 0xDF16:
            return self.keys_tab[a - 0xDF06]
        return {0xDF01: 1, 0xDF02: ord("S"), 0xDF03: ord("K"), 0xDF04: 3}.get(a, 0xFF)

    def io_write(self, a, v):
        if a == 0xDE00:
            self.joy = v
        elif a == 0xDE01:
            now = self.now()
            # the frame just copied: the C128's time on it, up to its $FC
            if self.cur and self.fc_at is not None and self.cur[1] < len(self.cur[0]):
                LIB.mz_clock_copy(self.mc, self.fc_at - self.swap_at, self.cur[1])
            self.fc_at = None
            LIB.mz_pi_input(self.pi, self.joy, v)
            if self.ready is None:          # (the first frame, built before the C128 starts)
                self.ready = self.build(now, 0, 0)
            self.cur, self.ready = self.ready, None
            self.stream, self.pos = self.cur[0], 0
            self.swap_at = now
            self.frames += 1
            # the next frame, while the C128 copies this one
            has = self.cur[1] < len(self.cur[0])
            self.ready = self.build(now, self.cur[1] if has else 0, self.cur[4] if has else 0)

    def shadow_now(self):
        return bytes(LIB.mz_pi_shadow(self.pi)[:0x4000])

    def shadow(self):
        """What the VDC should hold once the frame being copied is done."""
        return self.cur[2]


def client_prg():
    """The ROM's client (as game.sh builds it, mode from the Pi) as a PRG at
    $2000 for the model, with its labels."""
    import subprocess
    b = os.path.join(HERE, "..", "build")
    sk = os.path.join(HERE, "..", "..", "skaccel")
    subprocess.run(["ca65", "-D", "ROM=1", "-D", "DEFMODE=0", "-D", "MHZ2=1", "-D", "MARKERS=1",
                    "-o", os.path.join(b, "client_model.o"), os.path.join(sk, "client.s")], check=True)
    subprocess.run(["ld65", "-C", os.path.join(HERE, "..", "rom", "client_rom.cfg"),
                    "-Ln", os.path.join(b, "client_model.lbl"),
                    "-o", os.path.join(b, "client_model.bin"), os.path.join(b, "client_model.o")], check=True)
    data = open(os.path.join(b, "client_model.bin"), "rb").read()
    open(os.path.join(b, "client_model.prg"), "wb").write(bytes((0x00, 0x20)) + data)
    return os.path.join(b, "client_model.prg"), os.path.join(b, "client_model.lbl")


def model_test(frames, png=None):
    sys.path.insert(0, os.path.join(HERE, "..", "..", "skaccel"))
    from sidekick import Machine
    prg, lbl = client_prg()
    fw = MazeFirmware()
    m = Machine(prg, lbl, fw, "real")
    m.boot()
    bad, c0, f0 = 0, None, 0
    shots = []
    for k in range(frames):
        # the bot: fire to start, then turn right while walking, firing now and then
        g = LIB.mz_pi_game(fw.pi).contents
        if g.state != 0:
            m.joy = 16 if (k // 8) % 2 == 0 else 0
        else:
            m.joy = (8 if (k // 40) % 3 else 0) | (1 if (k // 25) % 4 != 3 else 0) | (16 if k % 11 < 2 else 0)
        if k and k % 50 == 0 and c0 is not None:
            secs = (m.clk - c0) / 2_000_000
            LIB.mz_pi_set(fw.pi, int((fw.frames - f0) / secs), 0, 0)
        m.frames(1)
        if k == 3:
            c0, f0 = m.clk, fw.frames
        if bytes(m.vdc.ram[:0x4000]) != fw.shadow():
            bad += 1
            if bad < 4:
                diff = [i for i in range(0x4000) if m.vdc.ram[i] != fw.shadow()[i]]
                print(f"  frame {k}: {len(diff)} VDC bytes unlike the shadow, first at ${diff[0]:04X}")
        if png and k in (2, 60, frames // 2, frames - 1):
            picture(m, os.path.join(png, f"skmaze_{k}.png"))
    secs = (m.clk - c0) / 2_000_000
    g = LIB.mz_pi_game(fw.pi).contents
    sz = fw.sizes[3:]
    print(f"  model: {frames} frames, {bad} with the VDC unlike the Pi's shadow; "
          f"{(fw.frames - f0) / secs:.1f} frames a second; {m.vdc.lost} writes lost; "
          f"stream {sum(sz) // max(1, len(sz))} bytes a frame on average, at most {max(sz)} "
          f"(the first {fw.sizes[0]}); the game: state {g.state}, health {g.health}, ammo {g.ammo}, "
          f"drones left {g.left}")
    return bad == 0


def picture(m, path):
    s, a = m.vdc.regs[12] << 8, m.vdc.regs[20] << 8
    ref.preview(list(m.vdc.ram[s:s + 2000]), list(m.vdc.ram[a:a + 2000]), path)
    print("  picture:", path)


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1].isdigit() else 2000
    png = None
    if "--png" in sys.argv:
        png = sys.argv[sys.argv.index("--png") + 1]
    frames = 300
    if "--frames" in sys.argv:
        frames = int(sys.argv[sys.argv.index("--frames") + 1])
    ok = True
    print("the renderer, C++ against vdc3d/ref.py:")
    ok &= render_test(n)
    print("the maze Pi in the C128 model:")
    ok &= model_test(frames, png)
    print("all good" if ok else "FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
