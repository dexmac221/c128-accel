"""A C128 with a simulated Sidekick64 on its cartridge port.

STARWAKE's c128sim (py65's 6502, the MMU, the VDC, the CIAs), with:
- the timed VDC of vdctime.py ("vice" or "real");
- the cartridge's I/O1 ($DE00-$DEFF) and I/O2 ($DF00-$DFFF) answered by a
  firmware object (io_read(address), io_write(address, value)), as the
  Sidekick's Raspberry Pi answers them on the bus.

Not modelled: the C128 stretching I/O reads at 2 MHz (skbench, real and
x128: about 0.2 cycles a read), and the Pi's own time (it builds frame
n + 1 while the C128 sends frame n, and a Pi 3 draws a wireframe view in
far less time than the C128 needs to send it).
"""
import os

from vdctime import c128sim, timed

HERE = os.path.dirname(os.path.abspath(__file__))


class Machine(c128sim.C128):
    def __init__(self, prg, lbl, firmware=None, model="vice"):
        super().__init__(prg, lbl)
        timed(self, model)
        self.fw = firmware
        if firmware is not None and hasattr(firmware, "clock"):
            firmware.clock = lambda: self.cpu.processorCycles

    def ioread(self, a):
        if a >= 0xDE00 and self.fw:
            return self.fw.io_read(a)
        return super().ioread(a)

    def iowrite(self, a, v):
        if a >= 0xDE00 and self.fw:
            self.fw.io_write(a, v)
        else:
            super().iowrite(a, v)
