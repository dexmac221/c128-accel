#!/bin/sh
# Build SKGAME: a menu at power-on, then VDC3D, STARWAKE or RINGRUNNER run by the
# Sidekick's Raspberry Pi, or the Sidekick64's own kernel (kernel_sk64.img on
# the card, started unchanged). The client and the boot ROM (as for
# SKSTREAM), the games' tables (tools/mkgame.py, tools/mkmaze.py), the tests
# on this PC (the C++ games against the Python ones, and the whole Pi in the
# C128 model: tools/gametest.py, tools/mazetest.py, tools/menutest.py), then
# the kernel, sd/kernel_skgame.img. Run setup.sh first.
#   FIRST=maze|starwake|race  that game at power-on instead of the menu
#   TESTCHAIN=1  straight to the Sidekick's kernel (QEMU's test of the chain
#                boot: sd/kernel_skgame_testchain.img)
#   TESTNOT128=1  as if no C128 read the ROM: the Sidekick's kernel after the
#                first run (QEMU's test: sd/kernel_skgame_testnot128.img)
#   SLOW=1   the client at 1 MHz (sd/kernel_skgame_1mhz.img)
#   PILOT=1  STARWAKE's test pilot always flies (sd/kernel_skgame_pilot.img)
#   TEST=0   no tests
set -e
cd "$(dirname "$0")"
D=deps/circle/app/sidekick
[ -d $D ] || { echo "run setup.sh first" >&2; exit 1; }
mkdir -p build/host sd
IMG=kernel_skgame
MHZ2=1
PILOT=${PILOT:-0}
case "${FIRST:-menu}" in maze) SKFIRST=0;; starwake) SKFIRST=1;; race) SKFIRST=2;; *) SKFIRST=3;; esac
TESTCHAIN=${TESTCHAIN:-0}
[ "$TESTCHAIN" = 1 ] && IMG=${IMG}_testchain
TESTNOT128=${TESTNOT128:-0}
[ "$TESTNOT128" = 1 ] && IMG=${IMG}_testnot128
[ "${SLOW:-0}" = 1 ] && { IMG=${IMG}_1mhz; MHZ2=0; }
[ "$PILOT" = 1 ] && IMG=${IMG}_pilot
ca65 -D ROM=1 -D DEFMODE=2 -D MHZ2=$MHZ2 -D MARKERS=1 -o build/client_rom.o ../skaccel/client.s
ld65 -C rom/client_rom.cfg -o build/client_rom.bin build/client_rom.o
ca65 --bin-include-dir build -o build/boot.o rom/boot.s
ld65 -C rom/rom.cfg -o build/boot.bin build/boot.o
# the probe: an 8K C64 cartridge put over the ROM's first bytes when nothing read it
ca65 -o build/probe.o rom/probe.s
ld65 -C rom/probe.cfg -o build/probe.bin build/probe.o
python3 - <<'PY'
rom = open("build/boot.bin", "rb").read()
probe = open("build/probe.bin", "rb").read()
assert len(rom) == 32768 and len(probe) == 64
with open("build/skgame_rom.h", "w") as out:
    out.write("// made by game.sh: the boot ROM with the client (not const: the probe goes over it)\n")
    out.write(f"static u8 ROM[ {len(rom) + 64} ] AAA = {{\n")
    for i in range(0, len(rom), 24):
        out.write("\t" + ",".join(str(b) for b in rom[i:i + 24]) + ",\n")
    out.write("};\n")
    out.write("// rom/probe.s\n")
    out.write(f"static const u8 PROBE[ {len(probe)} ] = {{\n")
    for i in range(0, len(probe), 24):
        out.write("\t" + ",".join(str(b) for b in probe[i:i + 24]) + ",\n")
    out.write("};\n")
PY
python3 tools/mkgame.py build/skgame_data.h
python3 tools/mkmaze.py build/skmaze_data.h
python3 tools/mkrace.py build/skrace_data.h
printf '#define SK_MHZ2 %s\n#define SK_PILOT %s\n#define SK_FIRST %s\n#define SK_TEST_CHAIN %s\n#define SK_TEST_NOT128 %s\n' \
    $MHZ2 $PILOT $SKFIRST $TESTCHAIN $TESTNOT128 > build/skgame_cfg.h
if [ "${TEST:-1}" = 1 ]; then
    g++ -O2 -Wall -fPIC -shared -DSKGAME_HOST -Ibuild -o build/host/libskgame.so src/skgame.cpp
    python3 tools/gametest.py --frames 300
    g++ -O2 -Wall -fPIC -shared -DSKGAME_HOST -Ibuild -o build/host/libskmaze.so src/skmaze.cpp src/skgame.cpp
    python3 tools/mazetest.py 2000 --frames 300
    g++ -O2 -Wall -fPIC -shared -DSKGAME_HOST -Ibuild -o build/host/libskmenu.so src/skmenu.cpp src/skmaze.cpp src/skgame.cpp
    python3 tools/menutest.py
    python3 tools/probetest.py build/probe.bin
    g++ -O2 -Wall -fPIC -shared -DSKGAME_HOST -Ibuild -o build/host/libskrace.so src/skrace.cpp
    python3 tools/racetest.py pace 3000
    python3 tools/racetest.py model 1500
fi
# the Sidekick64's own menu (choice 4) on a C128's VDC too: its C64 side, SD:C64/menu.bin,
# patched by tools/menuvdc.py from the original (0.51d, the card's C64/menu.bin; not in
# this repository: MENU=path/to/menu.bin, or a copy in logs/sd_2026-12-16/)
MENU=${MENU:-logs/sd_2026-12-16/menu.bin}
if [ -f "$MENU" ]; then
    mkdir -p sd/C64
    python3 tools/menuvdc.py make "$MENU" sd/C64/menu.bin
    [ "${TEST:-1}" = 1 ] && python3 tools/menuvdc.py test "$MENU" sd/C64/menu.bin
else
    echo "no $MENU: sd/C64/menu.bin not made (the Sidekick's menu then starts on the 40-column screen)"
fi
cp src/kernel_game.cpp src/kernel_game.h src/skgame.cpp src/skgame.h src/skmaze.cpp src/skmaze.h src/sktypes.h \
   src/skmenu.cpp src/skmenu.h src/skrace.cpp src/skrace.h build/skrace_data.h \
   build/skgame_data.h build/skmaze_data.h build/skgame_rom.h build/skgame_cfg.h $D/
make -C $D kernel=game -j8 > build/make_game.log 2>&1 || { tail -20 build/make_game.log; exit 1; }
# the FIQ handler must fit in what Run() preloads into the instruction cache
FIQ=$(aarch64-linux-gnu-nm -S -C $D/kernel8.elf | awk '/CKernelGame::FIQHandler\(void\*\)$/ {print strtonum("0x" $2)}')
PRE=$(sed -n 's/^#define FIQ_PRELOAD[ \t]*//p' src/kernel_game.cpp)
echo "FIQ handler $FIQ bytes, $PRE preloaded"
[ "$FIQ" -le "$PRE" ] || { echo "the FIQ handler is larger than FIQ_PRELOAD" >&2; exit 1; }
cp $D/kernel8.img sd/$IMG.img
ls -l sd/$IMG.img
