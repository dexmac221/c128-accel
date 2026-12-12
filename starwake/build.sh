#!/bin/sh
# Build STARWAKE: tables (gen.py), the C128-mode program (starwake.prg), the
# C64-mode one (starwake64.prg, for a C128 started in C64 mode, as with a
# Kung Fu Flash), and a disk with both.
set -e
cd "$(dirname "$0")"
python3 gen.py
ca65 -g -o main.o main.s
ld65 -C starwake.cfg -m starwake.map -Ln starwake.lbl -o starwake.prg main.o
ca65 -g -D C64 -o main64.o main.s
ld65 -C starwake64.cfg -m starwake64.map -Ln starwake64.lbl -o starwake64.prg main64.o
ls -l starwake.prg starwake64.prg
rm -f starwake.d64
c1541 -format "starwake,s1" d64 starwake.d64 -write starwake.prg starwake \
      -write starwake64.prg starwake64 >/dev/null
c1541 starwake.d64 -list
