#!/usr/bin/env python3
"""SKGAME's tables: STARWAKE's numbers (starwake/gen.py) as the C header
that src/skgame.cpp is built with, so that the C++ game and the Python
one (starwake/ref.py, skaccel/pifw.py) start from the same data.

  mkgame.py OUT.h
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "skaccel"))

import pifw                             # noqa: E402 (puts starwake on the path)
import gen                              # noqa: E402

CONSTS = ("VIEWX VIEWY VIEWW VIEWH W CX CY ZNEAR NSTARS U RMAX PMAX RSTEP SMAX SPEED0 LIM "
          "DRAWLIM EXPN LCOOL LRANGE ENERGY0 DMG REGEN COOL0 FIRERANGE DZ DZF DEADWAIT "
          "NOBJ STARY KX").split()
GLYPHS = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"


def arr(out, ctype, name, data, per=16):
    data = list(data)
    out.append(f"static const {ctype} {name}[ {len(data)} ] = {{")
    for i in range(0, len(data), per):
        out.append("\t" + ", ".join(str(x) for x in data[i:i + per]) + ",")
    out.append("};")


def main():
    out = ["// made by tools/mkgame.py from STARWAKE's gen.py: the game's tables", ""]
    for c in CONSTS:
        out.append(f"#define G_{c} {getattr(gen, c)}")
    out.append(f"#define G_NMODELS {len(gen.MODELS)}")
    out.append("")
    arr(out, "s16", "G_SIN", gen.SIN)
    arr(out, "s32", "G_TQ", gen.TQ)
    arr(out, "s32", "G_RZ", gen.RZ)
    arr(out, "s32", "G_RY", gen.RY)
    arr(out, "s32", "G_EXPA", gen.EXPA)
    # the models: vertices (x, y, z), edges (a, b, face 1, face 2), faces (nx, ny, nz, d)
    verts, edges, faces, mi = [], [], [], []
    for m in gen.MODELS:
        mi += [len(verts) // 3, len(m.verts), len(edges) // 4, len(m.edges),
               len(faces) // 4, len(m.faces), m.sh]
        verts += [c for v in m.verts for c in v]
        edges += [c for e in m.edges for c in e]
        faces += [c for n, d in m.faces for c in (n[0], n[1], n[2], d)]
    arr(out, "s32", "G_MODEL", mi, 7)         # first vertex, count, first edge, count, first face, count, sh
    arr(out, "s32", "G_VERT", verts, 15)
    arr(out, "s32", "G_EDGE", edges, 16)
    arr(out, "s32", "G_FACE", faces, 16)
    # each face's outline for the filled view: (first, count) into G_POLY, the
    # model's vertex numbers in order round the face (chained from its edges;
    # a decal, an edge with the same face on both sides, is no side)
    poly, fpoly = [], []
    for m in gen.MODELS:
        for fi in range(len(m.faces)):
            sides = [(a, b) for a, b, f1, f2 in m.edges if f1 != f2 and fi in (f1, f2)]
            ring = list(sides[0])
            sides = sides[1:]
            while sides:
                for k, (a, b) in enumerate(sides):
                    if a == ring[-1] or b == ring[-1]:
                        ring.append(b if a == ring[-1] else a)
                        del sides[k]
                        break
                else:
                    raise SystemExit(f"{m.name}: face {fi} is not one loop")
            assert ring[-1] == ring[0] and len(ring) >= 4, (m.name, fi, ring)
            fpoly += [len(poly), len(ring) - 1]
            poly += ring[:-1]
    out.append(f"#define G_MAXPOLY {max(fpoly[1::2])}")
    arr(out, "s32", "G_FPOLY", fpoly, 16)
    arr(out, "u8", "G_POLY", poly, 24)
    # the objects: model, x, y, z, 9 axis components, spd, roll, pitch, rnd, base,
    # mask, hp, rad, air, aip
    game = []
    for o in gen.GAME:
        game += [o[0], o[1], o[2], o[3]] + [c for axis in o[4] for c in axis] + list(o[5:15])
    arr(out, "s32", "G_GAME", game, 23)
    arr(out, "s32", "G_FACING", [c for axis in gen.FACING for c in axis])
    arr(out, "s32", "G_CROSS", [c for t in gen.CROSS for c in t], 12)
    arr(out, "s32", "G_LASER", [c for t in gen.LASER for c in t], 8)
    # the panel: the picture round the view, the fields and bars, the glyphs used
    arr(out, "u8", "G_DECOR", gen.decor_bytes(pi=True), 32)
    names = [f[0] for f in gen.FIELDS]
    for i, n in enumerate(names):
        out.append(f"#define F_{n} {i}")
    arr(out, "s32", "G_FIELD", [c for f in gen.FIELDS for c in f[1:]], 12)
    bars = [b[0] for b in gen.BARS]
    for i, n in enumerate(bars):
        out.append(f"#define B_{n} {i}")
    arr(out, "s32", "G_BAR", [c for b in gen.BARS for c in b[1:]], 12)
    out.append(f'#define G_GLYPHS "{GLYPHS}"')
    font = []
    for ch in GLYPHS:
        s = gen.scr(ch) * 8
        font += list(pifw.FONT[s:s + 8])
    arr(out, "u8", "G_FONT", font, 8)
    open(sys.argv[1], "w").write("\n".join(out) + "\n")


if __name__ == "__main__":
    main()
