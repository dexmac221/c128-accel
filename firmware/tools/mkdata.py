#!/usr/bin/env python3
"""SKSTREAM's data: a recorded STARWAKE flight and the boot ROM, as the C
header the kernel is built with.

- The flight: skaccel's SmoothPi (the game advancing every 6 frames, the
  frames between blended), N frames; frame 0 draws the whole screen. Then
  one more frame takes the screen back to the picture after frame 0, so
  that playing goes on from frame 1 (LOOP_FRAME) after the last.
- The check: the client (client.prg, mode 2) runs in the C128 model with a
  firmware that plays the recording by the kernel's rules (a $DE01 write
  starts the next frame, $DF00 reads it byte by byte, the loop), past the
  loop, and the VDC must hold the recorded picture after every frame.

  mkdata.py BOOT.bin OUT.h [N] [--check]
"""
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SK = os.path.join(HERE, "..", "..", "skaccel")
sys.path.insert(0, SK)

import pifw                             # noqa: E402

LOOP_FRAME = 1


def h(data):
    return hashlib.sha1(bytes(data[:16000])).hexdigest()


def record(n):
    fw = pifw.SmoothPi(n=6, max_lit=16)
    frames, want = [], []
    for k in range(n):
        fw.next_frame()
        frames.append(fw.stream)
        want.append(h(fw.shadow))
        if k == 0:
            after0 = bytes(fw.shadow[:16000])
    out = bytearray()                   # back to the picture after frame 0
    if fw.flash:
        out += bytes((0xFF, 24, pifw.R24))
    fw.encode({a: after0[a] for a in range(16000)}, out)
    out.append(0)
    frames.append(bytes(out))
    want.append(h(fw.shadow))
    assert want[-1] == want[0]
    return frames, want


def fps_commands(fps):
    """The commands the kernel puts before a frame to draw the frames a
    second into the panel's FPS field (drawFps in kernel_stream.cpp)."""
    col, row, w = pifw.FIELD["FPS"]
    text = str(min(fps, 999)).rjust(w)[:w]
    out = bytearray()
    for r in range(8):
        a = (row + r) * 80 + col
        out += bytes((0xFE, a >> 8, a & 255, w))
        for ch in text:
            s = pifw.gen.scr(ch) * 8
            out.append(pifw.FONT[s + r])
    return bytes(out)


def fps_field(ram):
    col, row, w = pifw.FIELD["FPS"]
    return [ram[(row + r) * 80 + col + i] for r in range(8) for i in range(w)]


KEYS = [0xFE, 0xFE, 0xFD, 0xFD, 0xFF, 0xFF, 0xFF, 0x7F, 0x10, 0x20, 0x04, 0x10, 0x01, 0x01, 0x01, 0x10]


class Replay:
    """The kernel's rules, in Python, for the check: the FPS commands, when
    one is ready, go before the next frame's own."""

    def __init__(self, stream, ofs):
        self.stream, self.ofs = stream, ofs
        self.frame, self.pos, self.end = -1, 0, 0
        self.ready, self.inj = None, b""         # FPS commands: ready, being read

    def io_read(self, a):
        if a == 0xDF00:
            if self.inj:
                b, self.inj = self.inj[0], self.inj[1:]
                return b
            if self.pos < self.end:
                self.pos += 1
                return self.stream[self.pos - 1]
            return 0
        return {0xDF01: 1, 0xDF02: ord("S"), 0xDF03: ord("K"), 0xDF04: 1, 0xDF05: 0x82}.get(a, KEYS[a - 0xDF06] if 0xDF06 <= a < 0xDF16 else 0xFF)

    def io_write(self, a, v):
        if a == 0xDE01:
            f = self.frame + 1
            if f >= len(self.ofs) - 1:
                f = LOOP_FRAME
            self.frame, self.pos, self.end = f, self.ofs[f], self.ofs[f + 1]
            if self.ready:
                self.inj, self.ready = self.ready, None


def check(stream, ofs, want, extra=40):
    import bench
    from sidekick import Machine
    bench.build()
    fw = Replay(stream, ofs)
    m = Machine(os.path.join(SK, "client.prg"), os.path.join(SK, "client.lbl"), fw, "real")
    m.boot()
    m.poke("mode", 2)
    nf = len(ofs) - 1
    bad, c0, total = [], None, nf + extra
    shown = None                                # the frames a second on the panel
    blank = fps_field(bytes(16000))
    for k in range(total):
        if k % 50 == 7:                         # a new number now and then
            fps = (k * 7) % 1000
            fw.ready = fps_commands(fps)
        m.frames(1)
        if k == 1:
            c0 = m.clk
        if fw.ready is None and not fw.inj and k % 50 == 7:
            shown = fps
        f = fw.frame
        ram = bytearray(m.vdc.ram[:16000])
        col, row, w = pifw.FIELD["FPS"]
        got = fps_field(ram)
        for r in range(8):                      # the field is blank in the recording
            for i in range(w):
                ram[(row + r) * 80 + col + i] = 0
        exp = blank if shown is None else fps_field(
            {(row + r) * 80 + col + i: b for r in range(8) for i, b in
             enumerate(fps_commands(shown)[r * (4 + w) + 4:(r + 1) * (4 + w)])})
        if h(ram) != want[f] or got != exp:
            bad.append((k, f))
    secs = (m.clk - c0) / 2_000_000
    print(f"check: {total} frames played ({nf} recorded, past the loop), {len(bad)} wrong;"
          f" {(total - 1) / secs:.1f} frames a second in the model; {m.vdc.lost} writes lost")
    return not bad


def header(path, frames, rom):
    ofs, stream = [0], bytearray()
    for f in frames:
        stream += f
        ofs.append(len(stream))
    with open(path, "w") as out:
        out.write("// made by tools/mkdata.py: a recorded STARWAKE flight and the boot ROM\n")
        out.write(f"#define NFRAMES {len(frames)}\n#define LOOP_FRAME {LOOP_FRAME}\n")
        # the panel's FPS field, for the frames a second the Pi draws there:
        # its column, pixel row and width, and the glyphs of 0-9 and a space
        col, row, w = pifw.FIELD["FPS"]
        out.write(f"#define FPS_COL {col}\n#define FPS_ROW {row}\n#define FPS_W {w}\n")
        out.write("static const u8 GLYPH[ 11 ][ 8 ] = {\n")
        for ch in "0123456789 ":
            s = pifw.gen.scr(ch) * 8
            out.write("\t{ " + ", ".join(str(b) for b in pifw.FONT[s:s + 8]) + " },\n")
        out.write("};\n")
        out.write(f"static const u32 FRAME_OFS[ {len(ofs)} ] = {{\n")
        for i in range(0, len(ofs), 12):
            out.write("\t" + ", ".join(str(x) for x in ofs[i:i + 12]) + ",\n")
        out.write("};\n")
        for name, data in (("STREAM", stream), ("ROM", rom)):
            out.write(f"static const u8 {name}[ {len(data) + 64} ] AAA = {{\n")
            for i in range(0, len(data), 24):
                out.write("\t" + ",".join(str(b) for b in data[i:i + 24]) + ",\n")
            out.write("};\n")
    return bytes(stream), ofs


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    boot, out = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 1500
    rom = open(boot, "rb").read()
    assert len(rom) == 32768
    frames, want = record(n)
    stream, ofs = header(out, frames, rom)
    sizes = [len(f) for f in frames]
    print(f"{out}: {len(frames)} frames ({n} + the way back), {len(stream)} stream bytes;"
          f" frame 0 {sizes[0]}, then {sum(sizes[1:-1]) / (len(sizes) - 2):.0f} on average, at most {max(sizes[1:-1])};"
          f" the way back {sizes[-1]}")
    if "--check" in sys.argv and not check(stream, ofs, want):
        sys.exit("the check failed")


if __name__ == "__main__":
    main()
