#!/usr/bin/env python3
"""SKMENU's tests on a PC: src/skmenu.cpp built as a library
(build/host/libskmenu.so, see game.sh), driven by the ROM's client in the
C128 model. After every frame the VDC must hold what the Pi thinks it
holds; the stick and the keys must choose what they should; with no input
the Sidekick's menu must start by itself after SM_AUTO_SECS.

  menutest.py [--png DIR]
"""
import ctypes as C
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pifilm                           # noqa: E402 (the client, the model, the picture)
from sidekick import Machine            # noqa: E402

LIB = C.CDLL(os.path.join(HERE, "..", "build", "host", "libskmenu.so"))
LIB.sm_frame.argtypes = [C.c_void_p, C.c_uint64, C.c_void_p, C.c_uint32]
LIB.sm_shadow.restype = C.POINTER(C.c_uint8)
LIB.sm_keys.restype = C.POINTER(C.c_uint8)
LIB.sm_init_note.argtypes = [C.c_void_p, C.c_int, C.c_int, C.c_char_p]

K_1, K_2, K_3, K_RETURN, K_SPACE, K_DOWN, K_4, K_5 = 1, 2, 4, 8, 16, 32, 64, 128
J_UP, J_DOWN, J_FIRE = 1, 2, 16
NAMES = {-1: "none", 0: "VDC3D", 1: "STARWAKE", 2: "RINGRUNNER", 3: "the Sidekick's menu"}


class MenuFirmware:
    """The menu on the model's cartridge port: a $DE01 write takes the next
    frame. keys: what the test presses (the client's own keyboard reading
    is replaced, the model has no keyboard)."""

    def __init__(self, note=None, auto=1):
        self.m = C.create_string_buffer(LIB.sm_size())
        LIB.sm_init_note(self.m, 0, auto, note.encode() if note else None)
        self.out = (C.c_uint8 * 32768)()
        self.keys_tab = bytes(LIB.sm_keys()[:16])
        self.stream, self.pos = b"", 0
        self.joy = self.keys = 0
        self.clock = None
        self.sizes = []

    def io_read(self, a):
        if a == 0xDF00:
            if self.pos < len(self.stream):
                self.pos += 1
                return self.stream[self.pos - 1]
            return 0
        if a == 0xDF05:
            return 0x40
        if 0xDF06 <= a < 0xDF16:
            return self.keys_tab[a - 0xDF06]
        return {0xDF01: 1, 0xDF02: ord("S"), 0xDF03: ord("K"), 0xDF04: 4}.get(a, 0xFF)

    def io_write(self, a, v):
        if a == 0xDE00:
            pass                        # (the test's stick: self.joy)
        elif a == 0xDE01:
            LIB.sm_input(self.m, self.joy, self.keys)
            n = LIB.sm_frame(self.m, self.clock() if self.clock else 0, self.out, 32768)
            assert n, "a frame did not fit"
            self.stream, self.pos = bytes(self.out[:n]), 0
            self.sizes.append(n)

    def shadow(self):
        return bytes(LIB.sm_shadow(self.m)[:0x4000])

    def choice(self):
        return LIB.sm_choice(self.m)


def machine(fw):
    prg, lbl = pifilm.mazetest.client_prg()
    m = Machine(prg, lbl, fw, "real")
    m.boot()
    return m


# what the menu keeps: the screen, the attributes, its font (codes 128-191 of
# the alternate set); the rest of the VDC's memory it leaves alone
KEPT = [(0x0000, 0x07D0), (0x0800, 0x0FD0), (0x3800, 0x3C00)]


def run(m, fw, frames, bad):
    for _ in range(frames):
        m.frames(1)
        sh, ram = fw.shadow(), bytes(m.vdc.ram[:0x4000])
        if any(sh[a:b] != ram[a:b] for a, b in KEPT):
            bad[0] += 1


def picture(m, path):
    from PIL import Image
    Image.fromarray(pifilm.scale(pifilm.text_screen(m.vdc), 2, 4)).save(path)
    print("  picture:", path)


def main():
    png = sys.argv[sys.argv.index("--png") + 1] if "--png" in sys.argv else None
    ok = True
    bad = [0]
    # the stick: down, down, up, fire -> STARWAKE
    fw = MenuFirmware()
    m = machine(fw)
    run(m, fw, 5, bad)
    if png:
        picture(m, os.path.join(png, "skmenu.png"))
    for joy in (J_DOWN, 0, J_DOWN, 0, J_UP, 0, J_FIRE):
        fw.joy = joy
        run(m, fw, 3, bad)
    c = fw.choice()
    print(f"  the stick (down, down, up, fire): {NAMES[c]}; first frame {fw.sizes[0]} bytes, then "
          f"{max(fw.sizes[1:])} at most")
    ok &= c == 1
    # the keys: 3 -> RINGRUNNER, 4 -> the Sidekick's menu, 5 -> nothing; RETURN on line 1 -> VDC3D
    for keys, want, what in ((K_3, 2, "key 3"), (K_4, 3, "key 4"), (K_5, -1, "key 5"),
                             (K_RETURN, 0, "RETURN on the first line")):
        fw = MenuFirmware()
        m = machine(fw)
        run(m, fw, 3, bad)
        fw.keys = keys
        run(m, fw, 2, bad)
        print(f"  {what}: {NAMES[fw.choice()]}")
        ok &= fw.choice() == want
    # a button held from a game is no press: fire held from the start chooses nothing
    fw = MenuFirmware()
    fw.joy = J_FIRE
    m = machine(fw)
    run(m, fw, 5, bad)
    print(f"  fire held from the start: {NAMES[fw.choice()]}")
    ok &= fw.choice() == -1
    # no input: the Sidekick's menu by itself, after its time
    fw = MenuFirmware(note="THE SIDEKICK64 MENU WAS NOT FOUND ON THE SD CARD")
    m = machine(fw)
    t0 = m.cpu.processorCycles
    shot = False
    while fw.choice() == -1 and m.cpu.processorCycles - t0 < 25 * 2_000_000:
        run(m, fw, 1, bad)
        if png and not shot and m.cpu.processorCycles - t0 > 5 * 2_000_000:
            picture(m, os.path.join(png, "skmenu_note.png"))
            shot = True
    secs = (m.cpu.processorCycles - t0) / 2_000_000
    print(f"  no input: {NAMES[fw.choice()]} after {secs:.1f} s")
    ok &= fw.choice() == 3 and 19 < secs < 21.5
    print(f"  frames with the VDC unlike the Pi's shadow: {bad[0]}")
    ok &= bad[0] == 0
    print("all good" if ok else "FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
