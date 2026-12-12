#!/usr/bin/env python3
"""SKBENCH's cartridge.

  mkcrt.py table   table.inc: T, the 256 bytes the pattern is made of
  mkcrt.py         skbench.crt: an EasyFlash cartridge (CRT type 32) from
                   skbench_prog.bin and skbench_boot.bin (ld65's output)

The cartridge: bank 0's ROMH holds the program (copied to $1000 at the
start) and, in its last page, the boot code and the vectors (seen at $FF00
in Ultimax mode); ROML banks 0-7 hold the pattern, byte (bank b, page p,
offset y) = T[y] ^ (p + 32 b); ROMH banks 1-7 are empty ($FF).
"""
import os
import random
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
NBANK = 8
T = random.Random(128).sample(range(256), 256)      # every byte once


def pattern(bank):
    return bytes(T[y] ^ ((p + 32 * bank) & 255) for p in range(32) for y in range(256))


def chip(bank, addr, data):
    assert len(data) == 0x2000
    # type 2 (flash), as cartconv writes EasyFlash images
    return b"CHIP" + struct.pack(">IHHHH", 0x10 + len(data), 2, bank, addr, len(data)) + data


def crt():
    prog = open(os.path.join(HERE, "skbench_prog.bin"), "rb").read()
    boot = open(os.path.join(HERE, "skbench_boot.bin"), "rb").read()
    assert len(prog) <= 0x1E00 and len(boot) == 0x100, (len(prog), len(boot))
    romh0 = prog + b"\xFF" * (0x1F00 - len(prog)) + boot
    name = b"SKBENCH".ljust(32, b"\0")
    # EXROM inactive (1), GAME active (0): Ultimax at the start
    head = b"C64 CARTRIDGE   " + struct.pack(">IHHBB", 0x40, 0x0100, 32, 1, 0) + b"\0" * 6 + name
    out = head
    for b in range(NBANK):
        out += chip(b, 0x8000, pattern(b))
        out += chip(b, 0xA000, romh0 if b == 0 else b"\xFF" * 0x2000)
    open(os.path.join(HERE, "skbench.crt"), "wb").write(out)
    print(f"skbench.crt: {len(out)} bytes, program {len(prog)} bytes")


def table():
    lines = ["; made by mkcrt.py - do not edit", '        .segment "RODATA"', "T:"]
    for i in range(0, 256, 16):
        lines.append("        .byte " + ", ".join(f"${v:02X}" for v in T[i:i + 16]))
    open(os.path.join(HERE, "table.inc"), "w").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    table() if sys.argv[1:] == ["table"] else crt()
