#!/usr/bin/env python3
"""A film: STARWAKE alone (left) and STARWAKE + Pi (right), the same flight
at the same speed, side by side, at 50 frames a second.

Both run in the C128 model with the "real" VDC model (vdctime.py), and the
film shows the VDC's bitmap as it stands at the start of each PAL frame:
- left, starwake.prg in its BLANK mode, flown by the test pilot (ref.aim);
- right, client.prg in mode 2 (a frame a blank) fed by pifw.SmoothPi, which
  runs the same flight at the same speed (a game step every 1/8.3 s of the
  C128's clock, the left's rate) and draws the frames between.

  film.py OUT.mp4 [SECONDS]
"""
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
import swpath                           # noqa: E402,F401 (STARWAKE on the path)

import bench                            # noqa: E402
import pifw                             # noqa: E402
import vdctime                          # noqa: E402
from sidekick import Machine            # noqa: E402
from vdctime import FRAME               # noqa: E402

import ref                              # noqa: E402
import tests as swtests                 # noqa: E402

MODEL = "real"
GAMEFPS = 8.3                           # the right side's game steps: the left's rate


def shot(m):
    return bytes(m.vdc.ram[:16000]), bool(m.vdc.regs[24] & 0x40)


def alone(n):
    m = swtests.machine(1)
    vdctime.timed(m, MODEL)
    sc, cpu, main = ref.Scene(), m.cpu, m.L["mainloop"]
    shots, games = [], 0
    nxt = (m.clk // FRAME + 1) * FRAME
    while len(shots) < n:
        if cpu.pc == main:
            joy, keys = bench.pilot(sc)
            sc.frame(joy, keys)
            m.joy, m.mem.ram[0][swtests.KINJ] = joy, keys
            games += 1
        cpu.step()
        if cpu.processorCycles >= nxt:
            shots.append(shot(m))
            nxt += FRAME
    return shots, games


def with_pi(n):
    fw = pifw.SmoothPi(n=6, period=round(2_000_000 / GAMEFPS), max_lit=16)
    m = Machine(os.path.join(HERE, "client.prg"), os.path.join(HERE, "client.lbl"), fw, MODEL)
    m.boot()
    m.poke("mode", 2)
    m.frames(1)                         # the whole screen first
    cpu = m.cpu
    shots, f0 = [], fw.frame_no
    nxt = (m.clk // FRAME + 1) * FRAME
    while len(shots) < n:
        cpu.step()
        if cpu.processorCycles >= nxt:
            shots.append(shot(m))
            nxt += FRAME
    return shots, fw.frame_no - f0, m.vdc.lost, fw.games


def bitmap(data, rev):
    bits = np.unpackbits(np.frombuffer(data, dtype=np.uint8)).reshape(200, 640)
    if rev:
        bits = 1 - bits
    return np.repeat(bits, 2, axis=0).astype(np.uint8) * 255


def font(size):
    for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def changes(shots):
    return sum(1 for a, b in zip(shots, shots[1:]) if a != b)


def main():
    out = sys.argv[1]
    secs = float(sys.argv[2]) if len(sys.argv) > 2 else 20
    n = int(secs * 50)
    bench.build()
    left, games = alone(n)
    right, pframes, lost, pi_games = with_pi(n)
    fl, fr = games / secs, pframes / secs
    print(f"left: {fl:.1f} frames a second ({games}), the picture changed {changes(left) / secs:.1f} times a second")
    print(f"right: {fr:.1f} frames a second ({pframes}), the picture changed {changes(right) / secs:.1f} times a second,"
          f" {lost} writes lost, {pi_games} game steps")
    W, H, TOP, BOT, GAP = 640, 400, 64, 40, 16
    big, small = font(24), font(16)
    head = Image.new("L", (2 * W + GAP, TOP), 0)
    d = ImageDraw.Draw(head)
    d.text((W // 2, 20), "C128 alone", fill=255, font=big, anchor="mm")
    d.text((W // 2, 48), f"about {fl:.0f} frames a second", fill=170, font=small, anchor="mm")
    d.text((W + GAP + W // 2, 20), "C128 + Raspberry Pi (simulated Sidekick)", fill=255, font=big, anchor="mm")
    d.text((W + GAP + W // 2, 48), f"about {fr:.0f} frames a second", fill=170, font=small, anchor="mm")
    foot = Image.new("L", (2 * W + GAP, BOT), 0)
    ImageDraw.Draw(foot).text(
        (W + GAP // 2, BOT // 2),
        "STARWAKE: the same flight at the same speed. A C128 model with the VDC timing measured so far; not real hardware yet.",
        fill=140, font=small, anchor="mm")
    head, foot = np.array(head), np.array(foot)
    gap = np.full((H, GAP), 40, np.uint8)
    size = f"{2 * W + GAP}x{TOP + H + BOT}"
    ff = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "gray",
                           "-s", size, "-r", "50", "-i", "-", "-c:v", "libx264", "-pix_fmt", "yuv420p",
                           "-crf", "18", out], stdin=subprocess.PIPE)
    for (la, lr), (ra, rr) in zip(left, right):
        frame = np.vstack([head, np.hstack([bitmap(la, lr), gap, bitmap(ra, rr)]), foot])
        ff.stdin.write(frame.tobytes())
    ff.stdin.close()
    ff.wait()
    Image.fromarray(frame).save(os.path.splitext(out)[0] + "_last.png")
    print(out)


if __name__ == "__main__":
    main()
