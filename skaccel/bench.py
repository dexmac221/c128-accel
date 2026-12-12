#!/usr/bin/env python3
"""STARWAKE alone against STARWAKE + Pi, in the C128 model with a timed VDC.

The same fight in both (tests.py's: ref.aim flies, firing, Z above speed
4), N frames after the first:
- STARWAKE alone: starwake.prg does everything, in its WAIT and BLANK
  modes;
- STARWAKE + Pi: the Pi (pifw.py) runs the game and the C128 (client.prg)
  only copies its stream to the VDC, any time (mode 0) or in the blank
  only (mode 1).
Each under the VDC models of vdctime.py. Every frame the VDC's view is
checked against the reference's, byte for byte.

  bench.py [N] [--png DIR]
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
import swpath                           # noqa: E402,F401 (STARWAKE on the path)

import pifw                             # noqa: E402
import vdctime                          # noqa: E402
from sidekick import Machine            # noqa: E402

import ref                              # noqa: E402
import tests as swtests                 # noqa: E402

CPU_HZ = 2_000_000


def build():
    subprocess.run(["ca65", "-o", "client.o", "client.s"], cwd=HERE, check=True)
    subprocess.run(["ld65", "-C", "client.cfg", "-Ln", "client.lbl", "-o", "client.prg", "client.o"],
                   cwd=HERE, check=True)


def pilot(sc):
    joy = ref.FIRE if sc.dead else ref.aim(sc)
    keys = ref.KEY_Z if sc.speed > 4 else 0
    return joy, keys


def alone(model, mode, n):
    """STARWAKE by itself: cycles a frame, wrong view bytes."""
    m = swtests.machine(mode)
    vdctime.timed(m, model)
    sc = ref.Scene()
    cyc, bad = [], 0
    for f in range(n + 1):
        joy, keys = pilot(sc)
        c = m.clk
        swtests.step(m, joy, keys)
        want = sc.frame(joy, keys)
        if f:
            cyc.append(m.clk - c)
        if mode == 0:                   # (BLANK shows a frame a few frames later)
            bad += swtests.bad_bytes(m, want)
    return cyc, bad, m.vdc.lost, None


def with_pi(model, mode, n, png=None):
    fw = pifw.StarwakePi(max_lit=16 if mode else 127)
    m = Machine(os.path.join(HERE, "client.prg"), os.path.join(HERE, "client.lbl"), fw, model)
    m.boot()
    m.poke("mode", mode)
    m.frames(1)                         # the first frame: the whole screen
    first = m.clk
    cyc, bad = [], 0
    for f in range(n):
        c = m.clk
        m.frames(1)
        cyc.append(m.clk - c)
        bad += sum(1 for a in range(16000) if m.vdc.ram[a] != fw.shadow[a])
        for r in range(pifw.VH):
            a = pifw.view_addr(r)
            if bytes(m.vdc.ram[a:a + pifw.VW]) != bytes(fw.view[r * pifw.VW:(r + 1) * pifw.VW]):
                bad += 1
    if png:
        import film
        film.picture(m.vdc.ram, m.vdc.regs[24] & 0x40).save(png)
    return cyc, bad, m.vdc.lost, (fw, first)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    n = int(args[0]) if args else 60
    pngdir = sys.argv[sys.argv.index("--png") + 1] if "--png" in sys.argv else None
    build()
    print(f"the fight, {n} frames; fps at 2 MHz in the model; wrong = view bytes not as the reference\n")
    print(f"{'':28}{'VDC model':10}{'cycles/frame':>13}{'fps':>7}{'wrong':>7}{'lost':>7}")
    for model in ("vice", "real", "slow"):
        for name, fn, mode in (("STARWAKE alone, WAIT", alone, 0), ("STARWAKE alone, BLANK", alone, 1),
                               ("STARWAKE + Pi, any time", with_pi, 0),
                               ("STARWAKE + Pi, blank only", with_pi, 1)):
            png = os.path.join(pngdir, f"pi_{model}_{mode}.png") if pngdir and fn is with_pi else None
            kw = {"png": png} if fn is with_pi else {}
            cyc, bad, lost, extra = fn(model, mode, n, **kw)
            avg = sum(cyc) / len(cyc)
            print(f"{name:28}{model:10}{avg:13,.0f}{CPU_HZ / avg:7.1f}{bad:7}{lost:7}")
            if extra and model == "vice" and mode == 0:
                fw, first = extra
                st = fw.stats[1:]
                k = len(st)
                print(f"{'':4}first frame (all the screen): {fw.stats[0]['stream']} stream bytes; then a frame on average:"
                      f" {sum(s['changed'] for s in st) / k:.0f} bytes changed, {sum(s['sent'] for s in st) / k:.0f} sent,"
                      f" {sum(s['addr'] for s in st) / k:.0f} + {sum(s['addr_lo'] for s in st) / k:.0f} addresses (both bytes + low only),"
                      f" {sum(s['fills'] for s in st) / k:.0f} fills"
                      f" ({sum(s['fill_bytes'] for s in st) / k:.0f} bytes), {sum(s['lit'] for s in st) / k:.0f} bytes one by one,"
                      f" {sum(s['stream'] for s in st) / k:.0f} stream bytes")


if __name__ == "__main__":
    main()
