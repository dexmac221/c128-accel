#!/bin/sh
# Build SKSTREAM: the client for the boot ROM (skaccel/client.s at $2000,
# mode 2), the boot ROM, the recorded flight (checked in the C128 model),
# and the kernel, which goes to sd/kernel_skstream.img. Run setup.sh first.
# SLOW=1: the client stays at 1 MHz, into sd/kernel_skstream_1mhz.img.
#   FRAMES=1500 CHECK=1 SLOW=0 ./build.sh
set -e
cd "$(dirname "$0")"
D=deps/circle/app/sidekick
[ -d $D ] || { echo "run setup.sh first" >&2; exit 1; }
C=""
[ "${CHECK:-1}" = 1 ] && C=--check
mkdir -p build sd
IMG=kernel_skstream.img
MHZ2=1
[ "${SLOW:-0}" = 1 ] && { IMG=kernel_skstream_1mhz.img; MHZ2=0; }
ca65 -D ROM=1 -D DEFMODE=2 -D MHZ2=$MHZ2 -D MARKERS=1 -o build/client_rom.o ../skaccel/client.s
ld65 -C rom/client_rom.cfg -o build/client_rom.bin build/client_rom.o
ca65 --bin-include-dir build -o build/boot.o rom/boot.s
ld65 -C rom/rom.cfg -o build/boot.bin build/boot.o
python3 tools/mkdata.py build/boot.bin build/skstream_data.h "${FRAMES:-1500}" $C
echo "#define SK_MHZ2 $MHZ2" > build/skstream_cfg.h
cp src/kernel_stream.cpp src/kernel_stream.h build/skstream_data.h build/skstream_cfg.h $D/
make -C $D kernel=stream -j8 > build/make.log 2>&1 || { tail -20 build/make.log; exit 1; }
cp $D/kernel8.img sd/$IMG
ls -l sd/$IMG
