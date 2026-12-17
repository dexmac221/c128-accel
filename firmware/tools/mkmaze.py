#!/usr/bin/env python3
"""SKMAZE's tables: VDC3D's numbers (vdc3d/gen.py, in the public tree) as
the C header src/skmaze.cpp is built with, so that the C++ renderer and the
Python one (vdc3d/ref.py) start from the same data. Also the character set
the Pi sends to the VDC at the start (VDC3D's 3D characters, mosaics, floor,
trim and the HUD's font).

  mkmaze.py OUT.h
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
VDC3D = os.path.join(HERE, "..", "..", "..", "vdc3d")
sys.path.insert(0, VDC3D)
os.chdir(VDC3D)                         # (gen.py finds its art relative to itself, ref.py the font)

import gen                              # noqa: E402
import ref                              # noqa: E402

CONSTS = ("ANG VW VH HALF HHMAX SEAMMIN TRIMMIN TRIM0 FLOORCH0 FLFAR FLFADE FLOORDEF "
          "BOOM_TIME NPAL P_BAND_A P_BAND_B P_EYE P_CORE P_TIP P_BOOM P_LOGO P_FLASH "
          "LOGO_ROWS SPEED TURN RADIUS DRONE_HP HEAVY_HP MAXOBJ HUD_FPS HUD_RAY HUD_VDC "
          "HUD_MODE HUD_FLOOR HUD_HP HUD_AMMO HUD_LEFT HUD_TIME HUD_MSG").split()


def arr(out, ctype, name, data, per=16):
    data = list(data)
    out.append(f"static const {ctype} {name}[ {len(data)} ] = {{")
    for i in range(0, len(data), per):
        out.append("\t" + ", ".join(str(x) for x in data[i:i + per]) + ",")
    out.append("};")


def charset():
    """The VDC's 512 characters, 16 bytes each (the lower 8 blank): the
    main set (mosaics: 2x4 blocks, bit 2r + c for block row r, column c),
    then the alternate set (3D characters 0-127, the HUD font 128-192, the
    floor 193-208, the trim 224-255)."""
    font = ref.rom_font()
    out = bytearray(512 * 16)
    for code in range(256):
        rows = [(0xF0 if code >> (2 * (r // 2)) & 1 else 0) |
                (0x0F if code >> (2 * (r // 2) + 1) & 1 else 0) for r in range(8)]
        out[code * 16:code * 16 + 8] = bytes(rows)
    for code in range(256):
        if code < 128:
            rows = gen.VCHARS[code * 8:code * 8 + 8]
        elif code >= gen.TRIM0:
            rows = gen.TRIMCH[(code - gen.TRIM0) * 8:(code - gen.TRIM0) * 8 + 8]
        elif code >= gen.FLOORCH0:
            k = code - gen.FLOORCH0
            rows = gen.FLOORCH[k * 8:k * 8 + 8] if k * 8 < len(gen.FLOORCH) else [0] * 8
        else:
            rows = font[(code - 128) * 8:(code - 128) * 8 + 8]
        out[4096 + code * 16:4096 + code * 16 + 8] = bytes(rows)
    return out


def pictures(out, name, pics):
    """Pictures stored column by column: width, height, offset; codes; attributes."""
    offs, o = [], 0
    for w, h, _, _ in pics:
        offs += [w, h, o]
        o += w * h
    arr(out, "s32", name + "_WHO", offs, 12)
    arr(out, "u8", name + "_C", [c for _, _, cs, _ in pics for c in cs], 32)
    arr(out, "u8", name + "_A", [a for _, _, _, at in pics for a in at], 32)


def main():
    out = ["// made by tools/mkmaze.py from VDC3D's gen.py: the maze's tables", ""]
    for c in CONSTS:
        out.append(f"#define M_{c} {getattr(gen, c)}")
    out.append(f"#define M_NSIZES {len(gen.SIZES)}")
    out.append(f"#define M_NOBJ0 {len(gen.OBJ)}")
    out.append(f"#define M_STARTX {gen.START[0]}\n#define M_STARTY {gen.START[1]}\n#define M_STARTA {gen.START[2]}")
    out.append("")
    arr(out, "u8", "M_MAP", gen.MAP, 32)
    arr(out, "u16", "M_DX", gen.DX)
    arr(out, "u16", "M_DY", gen.DY)
    arr(out, "u16", "M_COLANG", gen.COLANG)
    arr(out, "u8", "M_RECIP", gen.RECIP, 32)
    arr(out, "u8", "M_CORR", [v for row in gen.CORR for v in row], 32)
    arr(out, "u8", "M_SHADE", gen.SHADE, 32)
    arr(out, "u8", "M_LIT", gen.LIT, 32)
    arr(out, "u8", "M_TMPL", gen.TMPL, 32)
    arr(out, "u8", "M_COS8", gen.COS8, 32)
    arr(out, "u8", "M_SIZEIDX", gen.SIZEIDX, 32)
    arr(out, "u8", "M_MOVX", gen.MOVX, 32)
    arr(out, "u8", "M_MOVY", gen.MOVY, 32)
    pictures(out, "M_SPR", gen.SPR)
    pictures(out, "M_WPN", gen.WPN)
    pictures(out, "M_TTL", [p for p, _ in gen.TITLE])
    arr(out, "s32", "M_TTLROW", [r for _, r in gen.TITLE])
    arr(out, "s32", "M_SWPIC", gen.SWPIC)
    arr(out, "s32", "M_SWCOL", gen.SWCOL)
    # the colours set once a frame, by anim (0-31): -1 = not set
    pf = []
    for a in range(32):
        p = gen.pal_frame(a)
        pf += [p.get(i, -1) for i in range(gen.NPAL)]
    arr(out, "s8", "M_PALFRAME", pf, gen.NPAL)
    arr(out, "u8", "M_EYES", [c for e in gen.EYES for c in e])
    arr(out, "u8", "M_BOOMFADE", [c for f in gen.BOOM_FADE for c in f], 4)
    arr(out, "u8", "M_HUDS", gen.HUDS, 40)
    arr(out, "u8", "M_HUDA", gen.HUDA, 40)
    arr(out, "u8", "M_MSGS", gen.MSGS, 38)
    arr(out, "u8", "M_FLTXT", [0x80 | c for m in gen.FLMODES for c in gen.sc(m)], 16)
    arr(out, "s32", "M_OBJ0", [c for o in gen.OBJ for c in o], 12)
    arr(out, "u8", "M_CHARSET", charset(), 32)
    open(sys.argv[1] if os.path.isabs(sys.argv[1]) else os.path.join(HERE, "..", sys.argv[1]), "w") \
        .write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
