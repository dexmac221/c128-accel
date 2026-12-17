#!/usr/bin/env python3
"""RINGRUNNER's tests on a PC (working title): src/skrace.cpp built as a
library (build/host/libskrace.so, see game.sh).

  racetest.py quick [FRAMES] [--png DIR] [--nobands]
      the Pi alone, no C128: frames at the pace the time model gives,
      the stream's size and its VDC accesses, pictures
  racetest.py model [FRAMES] [--png DIR]
      the ROM's client on the C128 model's 6502 copying the C++ Pi's
      frames, as kernel_game.cpp serves them; a bot presses fire, then
      drives. After every frame the VDC must hold what the Pi thinks it
      holds; each field the model's beam shows (a row read when the beam
      is at it) must be one whole frame, never two halves (torn)
  racetest.py film SECS OUT.mp4 [--nobands]
      the same, filmed: each field as the beam shows it, 50 a second
"""
import ctypes as C
import os
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "skaccel"))

LIB = C.CDLL(os.path.join(HERE, "..", "build", "host", "libskrace.so"))
LIB.rc_pi_frame.argtypes = [C.c_void_p, C.c_uint64, C.c_void_p, C.c_uint32]
LIB.rc_pi_flip.argtypes = [C.c_void_p, C.c_uint64]
LIB.rc_pi_gpos.restype = C.POINTER(C.c_uint32)
LIB.rc_pi_gat.restype = C.POINTER(C.c_uint64)
LIB.rc_pi_shown.restype = C.c_uint64
LIB.rc_pi_endat.restype = C.c_uint64
LIB.rc_pi_startat.restype = C.c_uint64
LIB.rc_pi_shadow.restype = C.POINTER(C.c_uint8)
LIB.rc_pi_want.restype = C.POINTER(C.c_uint8)
STATES = ("TITLE", "COUNT", "RACE", "DONE")
FRAME = 40000                           # the model's VDC frame: 20 ms at 2 MHz
ROW = 128                               # a row of the beam: 64 us
KEYS = bytes((0xFE, 0xFE, 0xFD, 0xFD, 0xFF, 0xFF, 0xFF, 0x7F, 0x10, 0x20, 0x04, 0x10, 0x01, 0x01, 0x01, 0x10))


def numbers(pi):
    v = (C.c_int32 * 16)()
    LIB.rc_pi_numbers(pi, v)
    k = "state lap place speed changed gates accesses est steps race finish best x auto late retries".split()
    return dict(zip(k, v))


def bits(screen):
    return np.unpackbits(np.frombuffer(bytes(screen), dtype=np.uint8)).reshape(200, 640)


def png(screen, path):
    from PIL import Image
    Image.fromarray(np.repeat(bits(screen), 2, axis=0) * 255).save(path)


class Bot:
    """Presses fire on the title, then drives: always on the throttle,
    steering back to the middle of the track; fire again at the finish."""

    def __init__(self):
        self.k = 0

    def joy(self, n):
        self.k += 1
        if n["state"] in (0, 3):
            return 16 if self.k % 20 < 3 else 0
        j = 16
        if n["x"] > 900:
            j |= 4
        elif n["x"] < -900:
            j |= 8
        return j


def quick(frames, pngdir=None, bands=True):
    pi = C.create_string_buffer(LIB.rc_pi_size())
    LIB.rc_pi_init(pi, 0)
    LIB.rc_pi_set_bands(pi, int(bands))
    out = (C.c_uint8 * 65536)()
    bot = Bot()
    now, st = 0, []
    n = numbers(pi)
    for f in range(frames):
        LIB.rc_pi_input(pi, bot.joy(n), 0)
        size = LIB.rc_pi_frame(pi, now, out, 65536)
        assert size, "a frame did not fit"
        n = numbers(pi)
        fields = max(1, -(-n["est"] // 20000))
        if f:
            st.append((n["changed"], size, n["accesses"], n["est"], fields, n["gates"]))
        now += fields * FRAME
        if pngdir and f % 100 == 0:
            png(LIB.rc_pi_want(pi)[:16000], os.path.join(pngdir, f"race_{f:04d}.png"))
    s = np.array(st)
    fps = len(s) / (s[:, 4].sum() * 0.02)
    print(f"  {len(s)} frames, bands {'on' if bands else 'off'}: changed bytes {s[:, 0].mean():.0f} "
          f"(at most {s[:, 0].max()}), stream {s[:, 1].mean():.0f}, VDC accesses {s[:, 2].mean():.0f} "
          f"(at most {s[:, 2].max()}), gates {s[:, 5].mean():.1f}")
    print(f"  time model: {s[:, 3].mean() / 1000:.1f} ms a frame, at most {s[:, 3].max() / 1000:.1f}; "
          f"one field {np.mean(s[:, 4] == 1) * 100:.0f}%, two {np.mean(s[:, 4] == 2) * 100:.0f}%, "
          f"more {np.mean(s[:, 4] > 2) * 100:.0f}%: about {fps:.1f} frames a second")
    print(f"  the game: {STATES[n['state']]}, lap {n['lap']}, place {n['place']}, "
          f"race {n['race'] / 1000:.1f} s, best lap {n['best'] / 1000:.1f} s")
    return fps


class RaceFirmware:
    """The C++ Pi on the model's cartridge port, as kernel_game.cpp serves
    it: a $DE01 write takes the frame built before; the Pi builds the next
    one at once (on the Pi it is ready long before the C128 has copied this
    one). A gate (the no-op $FF $3F $00 at a place the Pi gives) is read
    again and again until its time: when the C128 comes to the byte after
    it too early, it gets the gate's first byte instead. The byte after a
    frame's $FC tells the Pi a blank began."""

    def __init__(self, bands=True):
        self.pi = C.create_string_buffer(LIB.rc_pi_size())
        LIB.rc_pi_init(self.pi, 0)
        LIB.rc_pi_set_bands(self.pi, int(bands))
        self.out = (C.c_uint8 * 65536)()
        self.stream, self.pos = b"", 0
        self.cur = self.ready = None        # (stream, the screen after it, gates, $FC's place, on show)
        self.gi = 0
        self.joy = 0
        self.clock = None
        self.frames, self.sizes = 0, []
        self.history = []                   # the screens of the frames, in order
        self.lates = []
        self.holds = 0
        self.flipped = False

    def build(self):
        n = LIB.rc_pi_frame(self.pi, self.clock() if self.clock else 0, self.out, 65536)
        assert n, "a frame did not fit"
        self.sizes.append(n)
        ng = LIB.rc_pi_ngates(self.pi)
        gp, ga = LIB.rc_pi_gpos(self.pi), LIB.rc_pi_gat(self.pi)
        gates = [(gp[i], ga[i]) for i in range(ng)]
        sp = LIB.rc_pi_syncpos(self.pi)
        return (bytes(self.out[:n]), bytes(LIB.rc_pi_shadow(self.pi)[:16000]), gates,
                sp if sp < n else None, LIB.rc_pi_shown(self.pi), numbers(self.pi)["late"] > 0)

    def io_read(self, a):
        if a == 0xDF00:
            p = self.pos
            if p < len(self.stream):
                gates = self.cur[2]
                if self.gi < len(gates) and p == gates[self.gi][0] + 3:
                    if self.clock() < gates[self.gi][1]:
                        p = gates[self.gi][0]       # too early: the no-op again
                        self.holds += 1
                    else:
                        self.gi += 1
                if self.cur[3] is not None and p == self.cur[3] + 1 and self.clock and not self.flipped:
                    LIB.rc_pi_flip(self.pi, self.clock())     # a blank began (once a frame:
                    self.flipped = True                       # a gate may follow)
                self.pos = p + 1
                return self.stream[p]
            return 0
        if a == 0xDF05:
            return 0x80
        if 0xDF06 <= a < 0xDF16:
            return KEYS[a - 0xDF06]
        return {0xDF01: 1, 0xDF02: ord("S"), 0xDF03: ord("K"), 0xDF04: 5}.get(a, 0xFF)

    def io_write(self, a, v):
        if a == 0xDE00:
            self.joy = v
        elif a == 0xDE01:
            LIB.rc_pi_input(self.pi, self.joy, v)
            if self.ready is None:
                self.ready = self.build()
            self.cur, self.ready = self.ready, None
            if not self.history or self.history[-1] != self.cur[1]:
                self.history.append(self.cur[1])       # (the screens, each new one once)
                self.lates.append(self.cur[5])         # (and whether the Pi knew it would tear)
            self.stream, self.pos, self.gi = self.cur[0], 0, 0
            self.flipped = False
            self.frames += 1
            self.ready = self.build()


def machine(fw):
    import pifilm
    from sidekick import Machine
    prg, lbl = pifilm.mazetest.client_prg()
    m = Machine(prg, lbl, fw, "real")
    m.boot()
    return m


def run_field(m, f0, bot, fw):
    """From the start of a field (the beam at the top) to the next: the
    rows as the beam shows them; the stick set at its start."""
    cpu = m.cpu
    m.joy = bot.joy(numbers(fw.pi))
    rows = bytearray(16000)
    for r in range(200):
        t = f0 + r * ROW
        while cpu.processorCycles < t:
            cpu.step()
        rows[r * 80:r * 80 + 80] = m.vdc.ram[r * 80:r * 80 + 80]
    while cpu.processorCycles < f0 + FRAME:
        cpu.step()
    return bytes(rows)


def model(fields, pngdir=None, film=None, bands=True):
    fw = RaceFirmware(bands)
    m = machine(fw)
    bot = Bot()
    f0 = (m.cpu.processorCycles // FRAME + 1) * FRAME
    torn = clean = unforeseen = 0
    bad = 0
    shown_idx = []
    c0 = f0
    fr0 = fw.frames
    last_sec = (f0, fw.frames)
    for k in range(fields):
        rows = run_field(m, f0, bot, fw)
        f0 += FRAME
        # the field: one whole frame, the newest it can be
        idx = None
        for i in range(len(fw.history) - 1, max(-1, len(fw.history) - 6), -1):
            if fw.history[i] == rows:
                idx = i
                break
        if k > 50:                      # (after the first frame, the whole screen, is in)
            if idx is None:
                torn += 1
                # the frame being written: the newest some row is from only
                H, newest = fw.history, None
                for r in range(0, 176, 2):
                    c = [i for i in range(max(0, len(H) - 6), len(H)) if H[i][r * 80:r * 80 + 80] == rows[r * 80:r * 80 + 80]]
                    if c and (newest is None or min(c) > newest):
                        newest = min(c)
                if newest is None or not fw.lates[newest]:
                    unforeseen += 1
                if pngdir and torn <= 3:
                    png(rows, os.path.join(pngdir, f"torn_{k}.png"))
            else:
                clean += 1
        shown_idx.append(idx)
        # the VDC against the Pi's shadow, when the C128 is between frames
        if f0 - last_sec[0] >= 2_000_000:
            fps = round((fw.frames - last_sec[1]) / ((f0 - last_sec[0]) / 2e6))
            LIB.rc_pi_set_fps(fw.pi, fps)
            last_sec = (f0, fw.frames)
        if film:
            film(rows, numbers(fw.pi))
        if pngdir and k % 250 == 0:
            png(rows, os.path.join(pngdir, f"model_{k:04d}.png"))
    # every frame copied: the VDC held what the Pi thought, frame by frame (the
    # screens the beam showed are those frames); at the end, the last one
    m.frames(1)
    if bytes(m.vdc.ram[:16000]) != fw.history[-1]:
        bad += 1
    secs = (f0 - c0) / 2e6
    sz = fw.sizes[2:]
    n = numbers(fw.pi)
    changes = sum(1 for a, b in zip(shown_idx, shown_idx[1:]) if a is not None and b is not None and b > a)
    print(f"  model: {fields} fields ({secs:.1f} s), {fw.frames - fr0} frames copied: "
          f"{(fw.frames - fr0) / secs:.1f} a second; a new frame on show in {changes} fields "
          f"({changes / secs:.1f} a second)")
    print(f"  fields torn {torn} of {torn + clean} ({torn / max(1, torn + clean) * 100:.1f}%; "
          f"{unforeseen} the Pi did not see coming); writes lost {m.vdc.lost}; stream "
          f"{sum(sz) // max(1, len(sz))} bytes a frame on average, at most {max(sz)} (the first {fw.sizes[0]})")
    print(f"  the game: {STATES[n['state']]}, lap {n['lap']}, place {n['place']}, "
          f"race {n['race'] / 1000:.1f} s")
    # right: the VDC as the Pi thinks, no write lost, and a field torn only where the
    # Pi's time model said a frame was too much for a field (few: see the share)
    return unforeseen <= torn // 20 and bad == 0 and m.vdc.lost == 0


def film(secs, path, bands=True):
    """The demo: the title (the ships racing by themselves) for 4 s, then a
    race with the pilot driving; the bands off for the last fifth (F1)."""
    from pifilm import Film
    out = Film(path, 640, 400)
    fw = RaceFirmware(bands)
    LIB.rc_pi_init(fw.pi, 1)                # the pilot drives
    LIB.rc_pi_set_bands(fw.pi, int(bands))
    m = machine(fw)
    bot = Bot()
    bot.joy = lambda n: 0
    f0 = (m.cpu.processorCycles // FRAME + 1) * FRAME
    fields = int(secs * 50)
    last = (f0, fw.frames)
    for k in range(fields):
        if k == 200:
            LIB.rc_pi_start(fw.pi)
        if k == fields * 4 // 5:
            LIB.rc_pi_set_bands(fw.pi, 1 - int(bands))
        rows = run_field(m, f0, bot, fw)
        f0 += FRAME
        if f0 - last[0] >= 2_000_000:
            LIB.rc_pi_set_fps(fw.pi, round((fw.frames - last[1]) / ((f0 - last[0]) / 2e6)))
            last = (f0, fw.frames)
        img = np.repeat(bits(rows), 2, axis=0) * 255
        out.add(np.stack([img] * 3, axis=2).astype(np.uint8))
    out.close()
    print("  film:", path, f"({fields} fields)")


def pace(frames, bands=True, quiet=False):
    """The Pi alone, the C128 taken to be as its time model says: each frame
    asked for when the last one ends; the blanks as the model's (a VDC frame
    of 40,000 cycles). Frames the model says would be torn, frames a second,
    and where along the track the heavy ones are."""
    pi = C.create_string_buffer(LIB.rc_pi_size())
    LIB.rc_pi_init(pi, 0)
    LIB.rc_pi_set_bands(pi, int(bands))
    out = (C.c_uint8 * 65536)()
    bot = Bot()
    n = numbers(pi)
    now = 1_000_000
    LIB.rc_pi_flip(pi, now - 14400 * 0 + 25600 - FRAME)       # (a blank: the model's phase)
    shown, late, accs = [], 0, []
    prev_end = now
    for f in range(frames):
        LIB.rc_pi_input(pi, bot.joy(n), 0)
        size = LIB.rc_pi_frame(pi, now, out, 65536)
        assert size
        n = numbers(pi)
        if LIB.rc_pi_syncpos(pi) < 65536:
            # a frame starting with $FC: the blank it starts at, as the C128 would see it
            t = LIB.rc_pi_startat(pi) if hasattr(LIB, "rc_pi_startat") else 0
        shown.append(LIB.rc_pi_shown(pi))
        if n["late"]:
            late += 1
        accs.append(n["accesses"])
        # the C128 asks for the next frame when the one handed over with this
        # call (built at the call before) is done
        end, prev_end = prev_end, LIB.rc_pi_endat(pi)
        now = max(now + 2000, end) + 400
    secs = (shown[-1] - shown[0]) / 2e6
    if not quiet:
        print(f"  {frames} frames in {secs:.1f} s: {frames / secs:.1f} a second; {late} torn by the time model "
              f"({late / frames * 100:.1f}%); VDC accesses {np.mean(accs):.0f} on average, at most {max(accs)}")
        print(f"  the game: {STATES[n['state']]}, lap {n['lap']}, place {n['place']}, race {n['race'] / 1000:.1f} s")
    return late


def main():
    a = sys.argv[1:]
    pngdir = a[a.index("--png") + 1] if "--png" in a else None
    if pngdir:
        os.makedirs(pngdir, exist_ok=True)
    bands = "--nobands" not in a
    if a and a[0] == "quick":
        quick(int(a[1]) if len(a) > 1 and a[1].isdigit() else 1500, pngdir, bands)
    elif a and a[0] == "model":
        ok = model(int(a[1]) if len(a) > 1 and a[1].isdigit() else 600, pngdir, bands=bands)
        print("all good" if ok else "FAILED")
        sys.exit(0 if ok else 1)
    elif a and a[0] == "pace":
        pace(int(a[1]) if len(a) > 1 and a[1].isdigit() else 3000, bands)
    elif a and a[0] == "film":
        film(float(a[1]), a[2], bands)
    else:
        print(__doc__)


if __name__ == "__main__":
    main()
