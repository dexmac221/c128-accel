#!/bin/sh
# SKSTREAM's build environment, in deps/ (not in git): Circle 44.3 with the
# Sidekick64's settings, its libraries built for a Raspberry Pi 3 in 64-bit
# mode, and the Sidekick64's firmware in circle/app/sidekick with the
# "stream" kernel added to its Makefile. Run once; it skips what is there.
# Needs git, make, python3 and an AArch64 gcc: aarch64-linux-gnu- works
# (Ubuntu's gcc-aarch64-linux-gnu); PREFIX64=aarch64-none-elf- for ARM's.
set -e
cd "$(dirname "$0")"
PREFIX64=${PREFIX64:-aarch64-linux-gnu-}
SKCOMMIT=810ef37a9c6237eb2648db9bddcdd59df02a4603      # Sidekick64, 2026-08-12
mkdir -p deps
cd deps
[ -d circle ] || git clone -q --depth 1 --branch Step44.3 https://github.com/rsta2/circle.git circle
[ -d sidekick64 ] || { git clone -q https://github.com/frntc/Sidekick64.git sidekick64 &&
                       git -C sidekick64 checkout -q $SKCOMMIT; }
cd circle
# the Sidekick64's changes to Circle's settings (its Circle/sysconfig.h, on 44.3's)
python3 - <<'PY'
p = "include/circle/sysconfig.h"
t = open(p).read()
t = t.replace("#define KERNEL_MAX_SIZE\t\t(2 * MEGABYTE)", "#define KERNEL_MAX_SIZE\t\t(384 * MEGABYTE)")
t = t.replace("//#define REALTIME", "#define REALTIME").replace("//#define NO_BUSY_WAIT", "#define NO_BUSY_WAIT")
if "#define NO_SD_HIGH_SPEED\n#ifndef NO_SD_HIGH_SPEED" not in t:
    t = t.replace("#ifndef NO_SD_HIGH_SPEED", "#define NO_SD_HIGH_SPEED\n#ifndef NO_SD_HIGH_SPEED", 1)
open(p, "w").write(t)
PY
printf 'AARCH = 64\nRASPPI = 3\nPREFIX64 = %s\n' "$PREFIX64" > Config.mk.new
cmp -s Config.mk.new Config.mk && rm Config.mk.new || mv Config.mk.new Config.mk
for d in lib lib/usb lib/input lib/fs lib/sched addon/SDCard addon/fatfs; do
    make -C $d -j8 >"../make_$(echo $d | tr / _).log" 2>&1 || { echo "failed: $d (deps/make_*.log)" >&2; exit 1; }
done
if [ ! -d app/sidekick ]; then
    cp -r ../sidekick64/Source/Firmware app/sidekick
    find app/sidekick \( -name '*.d' -o -name '*.o' \) -delete    # (built on its author's machine)
fi
grep -q 'kernel), stream' app/sidekick/Makefile || python3 - <<'PY'
p = "app/sidekick/Makefile"
t = open(p).read()
t = t.replace("CFLAGS += -Wno-comment", "ifeq ($(kernel), stream)\nOBJS += kernel_stream.o\nendif\n\nCFLAGS += -Wno-comment", 1)
open(p, "w").write(t)
PY
echo "deps ready"
