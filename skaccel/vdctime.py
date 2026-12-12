"""A VDC with time, for c128sim: when it is busy, and what happens to a
write made while it is busy.

c128sim's VDC is always ready. This one says "busy" (status bit 7 clear)
for a while after each access to its memory, as x128's does
(src/vdc/vdc-mem.c): a write or read of R31, setting the address (R18,
R19), and a block fill or copy (R30), which also takes a time for each
byte. The time depends on whether the VDC is drawing the visible rows or is
in its vertical blank.

Two models:
- "vice": x128 3.7.1. 43 us busy in the visible rows, 4 us in the blank;
  a write made while busy is done all the same (vdcbench in x128: 1000
  writes without waiting, 0 wrong).
- "real": the C128 on the bench, as far as it has been measured
  (vdcgfx, 2026-12-12): writes that wait for ready are never wrong, a
  write made while busy is lost (writes without waiting fail in the
  visible rows even one every 64 cycles), and in the blank one every 13
  cycles is fine but one every 8 (VDC3D's BLANK+) is not. So: 43 us in
  the visible rows (more than 32), 6 us in the blank (between 4 and 6.5).
  The block fill and copy times are x128's until vdcbench's photo gives
  the real ones.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
import swpath                           # noqa: E402,F401 (STARWAKE on the path)

import c128sim                          # noqa: E402
from c128sim import FRAME, BLANK        # noqa: E402

US = 2                                  # CPU cycles a microsecond (2 MHz)

MODELS = {
    "vice": dict(busy_disp=43 * US, busy_blank=4 * US, fill=0.73 * US, copy=1.26 * US,
                 lose=False),
    "real": dict(busy_disp=43 * US, busy_blank=6 * US, fill=0.73 * US, copy=1.26 * US,
                 lose=True),
    # the real chip if it is as slow as skbench's suspect number says (128 us
    # an access in the visible rows) and status bit 5 is up for only 2/3 of
    # the 7.2 ms that x128 gives it
    "slow": dict(busy_disp=128 * US, busy_blank=6.5 * US, fill=0.73 * US, copy=1.26 * US,
                 lose=True, blank=BLANK * 2 // 3),
}


class TimedVDC(c128sim.VDC):
    def __init__(self, clock, model):
        super().__init__()
        self.clock = clock              # the CPU's cycle count, a function
        self.m = MODELS[model] if isinstance(model, str) else model
        self.busy_until = 0
        self.lost = 0                   # writes made while busy (lost in "real")
        self.accesses = 0

    def blank(self, clk):
        return clk % FRAME >= FRAME - self.m.get("blank", BLANK)

    def status(self, clk):
        s = 0x22 if self.blank(clk) else 0x02
        return s | 0x80 if clk >= self.busy_until else s

    def _busy(self, clk, extra=0.0):
        t = self.m["busy_blank"] if self.blank(clk) else self.m["busy_disp"]
        self.busy_until = clk + int(t + extra)
        self.accesses += 1

    def write(self, v):
        clk, r = self.clock(), self.sel
        if r in (30, 31) and clk < self.busy_until:
            self.lost += 1
            if self.m["lose"]:
                return
        super().write(v)
        if r in (18, 19, 31):
            self._busy(clk)
        elif r == 30:
            n = v or 256
            self._busy(clk, n * (self.m["copy"] if self.regs[24] & 0x80 else self.m["fill"]))

    def read(self):
        if self.sel == 31:
            self._busy(self.clock())
        return super().read()


def timed(machine, model):
    """Give a c128sim machine (STARWAKE's or VDC3D's) the timed VDC, keeping
    what its VDC holds."""
    old = machine.vdc
    machine.vdc = TimedVDC(lambda: machine.cpu.processorCycles, model)
    machine.vdc.ram[:] = old.ram
    machine.vdc.regs[:] = old.regs
    return machine
