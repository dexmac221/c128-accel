#!/usr/bin/env python3
"""Films of SKGAME in the C128 model: the client runs on the model's 6502,
the Pi is the kernel's C++ (build/host/lib*.so, as game.sh builds them),
and the picture is what the model's VDC would show at the start of each of
its frames (50 a second): the registers, the screen, the attributes and the
character set the Pi sent, read from the VDC's memory.

  pifilm.py demo OUT.mp4      VDC3D (walking, turning, firing), then
                              STARWAKE filled, wire (F1), filled
  pifilm.py turn OUT.mp4      VDC3D turning on the spot: SKMAZE 1 (each
                              frame drawn for the moment it was built) above,
                              SKGAME 2 (drawn for its blank, held to it) below
  pifilm.py maze SECS OUT.mp4 VDC3D alone, a bot playing (walks, turns when
                              stuck, spins round now and then, fires)
  pifilm.py star SECS OUT.mp4 STARWAKE alone, the test pilot flying, filled
                              (wire for ten seconds a third of the way in)
  pifilm.py star2 OUT.mp4     the same, the test pilot's two busy minutes of
                              its first five (0:00-1:00 and 4:00-5:00)

The registers the model leaves at 0 and the C128's KERNAL sets are taken
as the KERNAL leaves them: the character set at $2000, the bitmap white on
black.
"""
import ctypes
import math
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
SK = os.path.join(HERE, "..", "..", "skaccel")
sys.path.insert(0, HERE)
sys.path.insert(0, SK)

# VDC3D's gen and ref first (mazetest keeps them), then STARWAKE's for
# gametest: the two games' modules have the same names
import mazetest                         # noqa: E402
for _m in ("gen", "ref", "c128sim"):
    sys.modules.pop(_m, None)
sys.path[:] = [p for p in sys.path if os.path.basename(os.path.normpath(p)) != "vdc3d"]
import gametest                         # noqa: E402
from sidekick import Machine            # noqa: E402

FRAME = 40000                           # the model's VDC frame: 20 ms at 2 MHz
PAL = np.array([(0, 0, 0), (85, 85, 85), (0, 0, 170), (85, 85, 255), (0, 170, 0), (85, 255, 85),
                (0, 170, 170), (85, 255, 255), (170, 0, 0), (255, 85, 85), (170, 0, 170),
                (255, 85, 255), (170, 85, 0), (255, 255, 85), (170, 170, 170), (255, 255, 255)],
               dtype=np.uint8)
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def text_screen(vdc):
    """The VDC in text mode with attributes: 640x200 RGB."""
    r = vdc.regs
    ram = np.frombuffer(bytes(vdc.ram), dtype=np.uint8)
    scr = r[12] << 8 | r[13]
    att = r[20] << 8 | r[21]
    cs = (r[28] & 0xE0) << 8 or 0x2000
    codes = ram[(scr + np.arange(2000)) & 0x3FFF].astype(np.int32)
    attrs = ram[(att + np.arange(2000)) & 0x3FFF].astype(np.int32)
    glyphs = ram[(cs + np.arange(512 * 16)) & 0x3FFF].reshape(512, 16)[:, :8]
    rows = glyphs[codes + ((attrs >> 7) & 1) * 256]                 # 2000 x 8
    bits = np.unpackbits(rows[:, :, None], axis=2).astype(np.int32)  # 2000 x 8 x 8
    bits ^= ((attrs >> 6) & 1)[:, None, None]                        # reverse
    idx = np.where(bits == 1, (attrs & 15)[:, None, None], r[26] & 15)
    idx = idx.reshape(25, 80, 8, 8).transpose(0, 2, 1, 3).reshape(200, 640)
    return PAL[idx]


def bitmap_screen(vdc):
    """The VDC's bitmap (no attributes): 640x200 RGB."""
    r = vdc.regs
    ram = np.frombuffer(bytes(vdc.ram), dtype=np.uint8)
    base = r[12] << 8 | r[13]
    bits = np.unpackbits(ram[(base + np.arange(16000)) & 0x3FFF]).reshape(200, 640)
    if r[24] & 0x40:                    # the screen reversed (STARWAKE's hit flash)
        bits = 1 - bits
    fg, bg = r[26] >> 4, r[26] & 15
    if fg == bg:
        fg, bg = 15, 0
    return PAL[np.where(bits == 1, fg, bg)]


def scale(rgb, sx, sy):
    return np.repeat(np.repeat(rgb, sy, axis=0), sx, axis=1)


def caption(width, text, height=40):
    im = Image.new("RGB", (width, height), (24, 24, 24))
    d = ImageDraw.Draw(im)
    d.text((12, 8), text, fill=(220, 220, 220), font=ImageFont.truetype(FONT, 20))
    return np.asarray(im)


class Film:
    def __init__(self, path, w, h):
        self.w, self.h = w, h
        self.p = subprocess.Popen(
            ["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24",
             "-s", f"{w}x{h}", "-r", "50", "-i", "-", "-c:v", "libx264", "-preset", "medium",
             "-crf", "16", "-pix_fmt", "yuv420p", "-movflags", "+faststart", path],
            stdin=subprocess.PIPE)
        self.n = 0

    def add(self, rgb):
        assert rgb.shape == (self.h, self.w, 3), rgb.shape
        self.p.stdin.write(np.ascontiguousarray(rgb, dtype=np.uint8).tobytes())
        self.n += 1

    def close(self):
        self.p.stdin.close()
        self.p.wait()


def run_to(m, t):
    cpu = m.cpu
    while cpu.processorCycles < t:
        cpu.step()


def maze_machine(clocked):
    prg, lbl = mazetest.client_prg()
    fw = mazetest.MazeFirmware(clocked=clocked)
    m = Machine(prg, lbl, fw, "real")
    m.boot()
    return m, fw


class Numbers:
    """The HUD's numbers, as the kernel sets them once a second: frames a
    second and the C128's time on a frame (the Pi's own time, RAYS, can't
    be had in the model: 0)."""

    def __init__(self, m, fw):
        self.m, self.fw = m, fw
        self.c0, self.f0 = m.cpu.processorCycles, fw.frames

    def tick(self):
        c, f = self.m.cpu.processorCycles, self.fw.frames
        if c - self.c0 >= 2_000_000:
            fps = round((f - self.f0) / ((c - self.c0) / 2e6))
            us = (c - self.c0) // 2 // max(1, f - self.f0)
            mazetest.LIB.mz_pi_set(self.fw.pi, fps, 0, us)
            self.c0, self.f0 = c, f


def maze_joy(fw, secs, script):
    """The stick: fire now and then on the title (to start) and after a
    death, else the script's (from, to, bits) for this moment."""
    g = mazetest.LIB.mz_pi_game(fw.pi).contents
    if g.state != 0:
        return 16 if secs > 1.5 and int(secs * 5) % 2 == 0 else 0
    for a, b, bits in script:
        if a <= secs < b:
            return bits
    return 0


class Bot:
    """Plays VDC3D for the films: walks; when it stops moving turns for a
    while (a random side and time); now and then spins round on the spot,
    or walks in a curve; fires every couple of seconds; starts again after
    a death. Random but repeatable."""

    def __init__(self, seed=7):
        import random
        self.r = random.Random(seed)
        self.mode, self.until, self.dir = "walk", 3.0, 8
        self.hist = []
        self.next_spin, self.next_fire = 12.0, 4.0

    def joy(self, fw, secs):
        g = mazetest.LIB.mz_pi_game(fw.pi).contents
        if g.state != 0:
            self.hist = []
            return 16 if secs > 1.5 and int(secs * 5) % 2 == 0 else 0
        r = self.r
        self.hist = (self.hist + [(secs, g.px, g.py)])[-30:]
        stuck = (len(self.hist) == 30 and self.mode == "walk"
                 and abs(self.hist[0][1] - g.px) + abs(self.hist[0][2] - g.py) < 3000)
        if secs >= self.until or stuck:
            self.dir = r.choice((4, 8))
            if stuck:
                self.mode, self.until = "turn", secs + r.uniform(0.4, 1.2)
            elif secs >= self.next_spin:
                self.mode, self.until = "turn", secs + r.uniform(2.0, 4.0)
                self.next_spin = secs + r.uniform(12, 20)
            elif self.mode == "walk" and r.random() < 0.4:
                self.mode, self.until = "curve", secs + r.uniform(1.0, 2.5)
            else:
                self.mode, self.until = "walk", secs + r.uniform(1.5, 4.0)
            self.hist = []
        j = {"walk": 1, "turn": self.dir, "curve": 1 | self.dir}[self.mode]
        if secs >= self.next_fire:
            if secs < self.next_fire + 0.25:
                j |= 16
            else:
                self.next_fire = secs + r.uniform(1.5, 3.0)
        return j


class MObj(ctypes.Structure):
    _fields_ = [(n, ctypes.c_int32) for n in ("x", "y", "t", "awake", "tm")]


class MGameFull(ctypes.Structure):
    """skmaze.h's MzGame, all of it (mazetest's MGame stops at ticks)."""
    _fields_ = [(n, ctypes.c_int32) for n in "px py ang state health ammo left cool flash hurt swph lastspc "
                "fired msg floor".split()] \
        + [("rnd", ctypes.c_uint32), ("ticks", ctypes.c_uint32), ("obj", MObj * 16),
           ("hp", ctypes.c_int32 * 16), ("prevx", ctypes.c_int32 * 16), ("prevy", ctypes.c_int32 * 16),
           ("sounds", ctypes.c_uint32), ("bg", ctypes.c_int32), ("secs", ctypes.c_int32),
           ("secAcc", ctypes.c_int64)]


TURN_UNITS = 2048 * 256                 # MzGame.ang a whole turn (right: up)


class AimBot(Bot):
    """Bot, and when a drone is in sight (no wall between, nine cells at
    most) turns to it and fires once it is in front, walking closer if it
    is far; no shots otherwise."""

    def joy(self, fw, secs):
        g = ctypes.cast(mazetest.LIB.mz_pi_game(fw.pi), ctypes.POINTER(MGameFull)).contents
        if g.state != 0:
            return Bot.joy(self, fw, secs)
        px, py = g.px / 65536, g.py / 65536
        best = None
        for o in g.obj:
            if o.t not in (1, 3):
                continue
            ox, oy = o.x / 256, o.y / 256
            d = math.hypot(ox - px, oy - py)
            if d < 9 and (best is None or d < best[0]) and self.sight(px, py, ox, oy):
                best = (d, ox, oy)
        if best is None:
            return Bot.joy(self, fw, secs) & ~16        # (no shots at walls)
        d, ox, oy = best
        want = math.atan2(oy - py, ox - px) / (2 * math.pi) * TURN_UNITS
        off = (want - g.ang + TURN_UNITS / 2) % TURN_UNITS - TURN_UNITS / 2
        self.hist = []
        if abs(off) > 4000:             # about 3 degrees
            return 8 if off > 0 else 4
        j = 1 if d > 3.5 else 0
        return j | (16 if int(secs * 10) % 2 == 0 else 0)

    @staticmethod
    def sight(x0, y0, x1, y1):
        n = int(max(abs(x1 - x0), abs(y1 - y0)) * 8) + 1
        for i in range(1, n):
            x, y = x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n
            if mazetest.gen.MAP[(int(y) & 31) * 32 + (int(x) & 31)]:
                return False
        return True


def maze_film(secs_total, path):
    W, H = 1280, 840
    film = Film(path, W, H)
    m, fw = maze_machine(True)
    cap = caption(W, "VDC3D, run by the Sidekick's Raspberry Pi (SKGAME 2) - C128 model, one picture per VDC frame")
    bot = AimBot()
    t0 = (m.cpu.processorCycles // FRAME + 1) * FRAME
    hud = Numbers(m, fw)
    for k in range(int(secs_total * 50)):
        secs = k / 50
        m.joy = bot.joy(fw, secs)
        run_to(m, t0 + k * FRAME)
        hud.tick()
        film.add(np.vstack([scale(text_screen(m.vdc), 2, 4), cap]))
    film.close()
    g = mazetest.LIB.mz_pi_game(fw.pi).contents
    print(f"  {film.n} pictures, {film.n / 50:.1f} s: {path}; the game: health {g.health}, ammo {g.ammo}, "
          f"drones left {g.left}, state {g.state}")


def star_film(secs_total, path, skip=20, wire=None, parts=None):
    """parts: the stretches of flight filmed, [(from, to), ...] in seconds
    from the start (the test pilot's flight has long empty stretches: the
    ships it shot come back far ahead); else skip..skip + secs_total."""
    W, H = 1280, 840
    film = Film(path, W, H)
    import bench
    bench.build()
    sfw = gametest.PiFirmware(pilot=True, fill=1)
    m = Machine(os.path.join(SK, "client.prg"), os.path.join(SK, "client.lbl"), sfw, "real")
    m.boot()
    m.poke("mode", 2)
    t0 = (m.cpu.processorCycles // FRAME + 1) * FRAME
    f0, c0 = sfw.frames, m.cpu.processorCycles
    parts = parts or [(skip, skip + secs_total)]
    wire = wire or (parts[0][0] + secs_total / 3, parts[0][0] + secs_total / 3 + 10)
    fill, cap, part = 1, None, -1
    for k in range(int(parts[-1][1] * 50)):
        secs = k / 50
        want = 0 if wire[0] <= secs < wire[1] else 1
        if want != fill:
            fill = want
            gametest.LIB.sk_pi_set_fill(sfw.pi, fill)       # (as F1 does)
            cap = None
        if k % 50 == 49:
            gametest.LIB.sk_pi_set_fps(sfw.pi, int((sfw.frames - f0) / ((m.cpu.processorCycles - c0) / 2e6)))
        run_to(m, t0 + k * FRAME)
        now = [i for i, (a, b) in enumerate(parts) if a <= secs < b]
        if not now:
            continue
        if now[0] != part:
            part, cap = now[0], None
        if cap is None or k % 50 == 0:   # (the time in it: once a second)
            cap = caption(W, ("STARWAKE, filled faces (SKGAME 2)" if fill else "STARWAKE, wire view (F1)")
                          + f": the test pilot flies, {int(secs) // 60}:{int(secs) % 60:02d} into the flight"
                          + " - C128 model")
        film.add(np.vstack([scale(bitmap_screen(m.vdc), 2, 4), cap]))
    film.close()
    sc = gametest.LIB.sk_pi_scene(sfw.pi).contents
    print(f"  {film.n} pictures, {film.n / 50:.1f} s: {path}; the pilot: {sc.kills} kills, energy {sc.energy}")


MAZE_DEMO = [(2.5, 7.0, 8), (7.0, 9.5, 1), (9.5, 10.5, 9), (10.5, 13.5, 4 | 16),
             (13.5, 16.0, 1 | 8), (16.0, 18.0, 8 | 16)]


def demo(path):
    W, H = 1280, 840
    film = Film(path, W, H)
    # VDC3D
    m, fw = maze_machine(True)
    cap = caption(W, "VDC3D, run by the Sidekick's Raspberry Pi (SKGAME 2) - C128 model, one picture per VDC frame")
    t0 = (m.cpu.processorCycles // FRAME + 1) * FRAME
    hud = Numbers(m, fw)
    for k in range(int(18.5 * 50)):
        secs = k / 50
        m.joy = maze_joy(fw, secs, MAZE_DEMO)
        run_to(m, t0 + k * FRAME)
        hud.tick()
        film.add(np.vstack([scale(text_screen(m.vdc), 2, 4), cap]))
    print(f"  VDC3D: {film.n} pictures")
    # STARWAKE, the test pilot flying: filled, wire (F1), filled
    import bench
    bench.build()
    sfw = gametest.PiFirmware(pilot=True, fill=1)
    m = Machine(os.path.join(SK, "client.prg"), os.path.join(SK, "client.lbl"), sfw, "real")
    m.boot()
    m.poke("mode", 2)
    t0 = (m.cpu.processorCycles // FRAME + 1) * FRAME
    f0, c0 = sfw.frames, m.cpu.processorCycles
    fill = 1
    SKIP = 44                           # seconds of flight not filmed: the ships are far at first
    for k in range(int((SKIP + 20) * 50)):
        secs = k / 50 - SKIP
        want = 0 if 8 <= secs < 13 else 1
        if want != fill:
            fill = want
            gametest.LIB.sk_pi_set_fill(sfw.pi, fill)       # (as F1 does)
        if k % 50 == 49:
            gametest.LIB.sk_pi_set_fps(sfw.pi, int((sfw.frames - f0) / ((m.cpu.processorCycles - c0) / 2e6)))
        run_to(m, t0 + k * FRAME)
        if secs < 0:
            continue
        text = ("STARWAKE, filled faces (SKGAME 2): the test pilot flies" if fill else
                "STARWAKE, wire view (F1): the test pilot flies")
        if k % 25 == 0:
            cap = caption(W, text + " - C128 model, one picture per VDC frame")
        film.add(np.vstack([scale(bitmap_screen(m.vdc), 2, 4), cap]))
    film.close()
    print(f"  {film.n} pictures, {film.n / 50:.1f} s: {path}")


TURN = [(2.5, 7.5, 8), (7.5, 11.5, 4), (11.5, 13.0, 8)]


def turn(path):
    W = 1280
    views = []
    for clocked in (False, True):
        m, fw = maze_machine(clocked)
        views.append((m, fw, Numbers(m, fw)))
    caps = [caption(W, "SKMAZE 1: each frame drawn for the moment it was built"),
            caption(W, "SKGAME 2: each frame drawn for the blank it will show at, and held to it")]
    film = Film(path, W, 2 * (640 + 40))
    t0 = max((m.cpu.processorCycles // FRAME + 1) * FRAME for m, _, _ in views)
    for k in range(13 * 50):
        secs = k / 50
        parts = []
        for (m, fw, hud), cap in zip(views, caps):
            m.joy = maze_joy(fw, secs, TURN)
            run_to(m, t0 + k * FRAME)
            hud.tick()
            parts += [cap, scale(text_screen(m.vdc)[:160], 2, 4)]
        film.add(np.vstack(parts))
    film.close()
    print(f"  {film.n} pictures, {film.n / 50:.1f} s: {path}")


if __name__ == "__main__":
    if sys.argv[1] == "star2":          # the two busy minutes of the test pilot's first five
        star_film(120, sys.argv[2], parts=[(0, 60), (240, 300)], wire=(35, 45))
    elif sys.argv[1] in ("maze", "star"):
        {"maze": maze_film, "star": star_film}[sys.argv[1]](float(sys.argv[2]), sys.argv[3])
    else:
        {"demo": demo, "turn": turn}[sys.argv[1]](sys.argv[2])
