#!/bin/sh
# Build SKBENCH: table.inc, the program and its boot page, skbench.crt.
set -e
cd "$(dirname "$0")"
python3 mkcrt.py table
ca65 -g -o skbench.o skbench.s
ld65 -C skbench.cfg -m skbench.map -Ln skbench.lbl skbench.o
python3 mkcrt.py
cartconv -f skbench.crt | head -8
