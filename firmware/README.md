# SKGAME — VDC3D, STARWAKE and RINGRUNNER run by a Sidekick64's Raspberry Pi

GNU GPL version 3 (`LICENSE`): the kernel is derived from the Sidekick64's
kernels (Carsten Dachsbacher) and links Circle (Rene Stange), both GPL 3.
To install it, see the [front page](../README.md); this file is the diary
of how it was built and tried, version by version.

SKSTREAM (below) proved the path on a real C128 on 2026-12-13: a recorded
flight at 44 frames a second, every byte of 2315 frames read exactly. SKGAME
puts the games themselves on the Pi, with the same boot ROM and client.

SKGAME 3 (2026-12-13) keeps the Sidekick64 as it was and adds the
accelerator in front of it. At power-on the Pi shows a menu on the 80-column
screen (`src/skmenu.cpp`: text with attributes, the C128's font put in the
alternate set by the Pi): **1 VDC3D, 2 STARWAKE (run by the Pi), 3 the
Sidekick64's own menu.** Keys 1, 2, 3, RETURN, SPACE, CRSR DOWN, or the
joystick (up, down, fire); with no input the Sidekick's menu starts by
itself after 20 s. A game starts with a reset the Pi gives; in a game the
Sidekick's button (not its reset) comes back to the menu, the C128's reset
starts the game again. Choice 3 loads the official `kernel_sk64.img` from
the card and starts it with Circle's chain boot (the image copied to
0x80000 and started there, as the Pi's firmware would, with the same
config.txt settings): the Sidekick then works exactly as always, games on
the 8502 included, until the power goes off. Rebuilding the Sidekick's
menu with the accelerator inside was tried and given up: its sources
(v0.51d, the card's version) need a `ConvertSample` that no public Circle
has, and a menu built by another compiler could change the timing of its
FIQ handlers. In QEMU (`TESTCHAIN=1`) the chain boot reads the 741,792
bytes and the Pi runs the Sidekick's kernel: its code at 0x80000, the CPU
in it.

SKGAME 3.1 (2026-12-15) also works in a C64, or in a C128 started in C64
mode: there nothing reads our function ROM (a C128 in 128 mode reads it
about 16,550 times at each start), so after 3 s without a ROM read the Pi
starts the Sidekick64's own kernel as choice 3 does. The log gives the time
of the first ROM read after each reset. In QEMU (`TESTNOT128=1`, the rule
at once) the log says so and the chain boot follows.

On the real C128 (2026-12-15, SKGAME 3): the menu, STARWAKE filled at 44-45
frames a second on average (21 to 50 over a second), the button back to the
menu, choice 3 into the Sidekick's menu; no hang in about 20 minutes.

SKGAME 4 (2026-12-15, checked in the model and QEMU; on the card since
2026-12-16, not yet run on the real C128; 3.1 kept in logs/sd_2026-12-16/)
adds a third game, RINGRUNNER (working
title), so the menu is now **1 VDC3D, 2 STARWAKE, 3 RINGRUNNER, 4 the
Sidekick64's own menu** (key 4 added; with no input, the Sidekick's menu
after 20 s as before).

SKGAME 4.1 (2026-12-16) asks before it gives up on a C128. On the real
C128 SKGAME 4 started the Sidekick's menu at every power-on: its log
(`logs/sd_2026-12-16/SKGAME_4.TXT`) has four starts, each "3.000 s until
no ROM read", no ROM read, nothing on the bus; the C64 went where it should,
the C128 into C64 mode with nothing on its 80-column screen. Why the C128
read nothing is not known (the FIQ handler's ROM path is the same work as
in SKGAME 3; the 12-15 log has two power-ons of SKGAME 3 with nothing logged
before the one that worked). Now 3 s without a ROM read start the probe
(`rom/probe.s`): 64 bytes of an 8K C64 cartridge, copied over the boot
ROM's first bytes (the FIQ handler serves them as it serves the ROM;
nothing changed there), EXROM low, a reset. The C64 KERNAL, or a C128 sent
to C64 mode by EXROM, starts it; it tests `$D030` as the Sidekick64's menu
does (a C64 reads `$FF`; a C128 has two bits there) and writes `$80` (a
C128) or `$40` (a C64) to `$DE02`, a marker. The Pi puts the ROM back,
EXROM up: a C128 is reset into 128 mode (the menu, and the log says how
long after the reset it read the ROM); a C64, no answer in 1 s, or a C128
that reads nothing again get the Sidekick64's kernel. In a C64 it costs a
few milliseconds. `tools/probetest.py` runs the probe on py65 through the
C64 KERNAL's reset: `$40` for a C64, `$80` for a C128 at 1 MHz, 2 MHz and
with both bits set. The FIQ handler is the same 768 instructions as
SKGAME 4's. In QEMU the kernel starts and waits for the C128 (PC in
`Run()`); `TESTNOT128=1` logs the run without a ROM read and chain-boots
(the probe needs the C128's clock, so that test skips it). On the card
since 2026-12-16 midday, with the patched `C64/menu.bin` (below); SKGAME
4, its profile and its log kept in `logs/sd_2026-12-16/`. Not yet run on
the real C128.

The Sidekick64's own menu on the 80-column screen too (2026-12-16): that
menu runs in C64 mode and starts on the VIC alone, so a C128 with only its
80-column output on a monitor showed nothing after choice 4. The menu can
show itself on the VDC as well (key "arrow up" cycles VIC, VIC + VDC, VDC;
`SKIN_ENABLE_VDC_OUTPUT 1` on the card); `tools/menuvdc.py` patches its C64
side, `SD:C64/menu.bin` (`sd/C64/menu.bin`, made from the card's original,
kept in `logs/sd_2026-12-16/menu.bin`), so that the first menu after the
Pi's boot, in a C128, finds one "arrow up" in the keyboard buffer: the Pi's
code, `kernel_sk64.img` unchanged, then turns VIC + VDC on as if the key
had been pressed. In a C64 the new code is never reached (it sits behind
the Pi's C128 flag). 18 bytes in space the menu leaves empty and the Pi
never writes ($9780), and a `jsr` redirected at $84B2. `menuvdc.py test`
runs the menu's start on py65 with the C64 KERNAL and a stand-in for the
Pi: in a C128 it sends key 2 (the first screen) and then "arrow up", in a
C64, in a later menu, or with the original file only key 2.

SKGAME 4.1 on the real C128 (2026-12-16 afternoon): the menu came up on
the 80-column screen, the games ran, and RINGRUNNER stopped after about
ten minutes of play. The race model does not stop: 45,000 fields (15
minutes) of the ROM's client on the C128 model with the C++ Pi, about 47
frames a second all the way, no write lost, no gate more than 53 ms ahead;
and the Pi alone through 150,000 frames (about 50 minutes) of random play
with SPACE, F1 and idle spells, three times, every gate and every frame's
end within 20 fields. What the model leaves out is the Pi's own timing.
In 4.1 a gate passed (the C128 reading the byte after its no-op on time)
loaded the next gate from `gpos` and `gat`, two tables in two cache lines,
before the byte went on the bus; with the C128 profile the handler has
about 250 ARM cycles between the address and the data, and a Pi 3 read
that misses both caches costs 100-150 ns. The main loop, drawing the next
frame through some 300 KB, can push those lines out; STARWAKE and VDC3D
never read them (STARWAKE ran 20 minutes without a stop). One late byte
puts the client out of step with the stream: register writes to the VDC
from the bitmap's bytes, a picture lost, or a wait for a blank that does
not come. SKGAME 4.2 therefore loads the next gate after the byte is on
the bus and the bus released (`gateNext`, checked in the disassembly), and
every FIQ prefetches it in the wait before the address (as it already does
for the stream). The FIQ handler is 3216 bytes (4096 preloaded). The log
adds the seconds with no frame asked for and when the first frame not read
exactly (cut short or read past its end) ended: a client out of step
shows there. This is a likely cause, not a proven one; the 4.1 log of that
afternoon, if the run ended with a reset, will say more. All tests pass;
in QEMU it waits for the C128 in `Run()`.

The 4.1 log of that afternoon (`logs/sd_2026-12-17/SKGAME_41.TXT`) did
not show the race stopping: a race of 573 s on the title (the pilot
driving all of it: no stick seen in that run) ended with the reset, every
one of its 25,286 frames read exactly, never fewer than 18 frames a
second. It showed something else: after a race, in the same power-on, the
menu had seconds with no frame at all, and STARWAKE after it never ended
its first frame (one frame sent, 213,628 reads of it in 10 s, until the
reset). The gate tables (`gcount`, `gpos`, `gat`) were never cleared
between runs: the menu or a game after a race took the race's last gates
for its own, the FIQ held the C128 at a stale gate until its old time
(seconds) and gave it again and again 3 bytes that are not a no-op, and
the client fell out of step. VDC3D chosen after a race (earlier that day,
not in the log: no reset before the power went off) would have met the
same. SKGAME 4.3 clears the tables at every start. Also in that log: the
race's measured VDC frame drifted to 20.101 ms in the long run (20.020 in
the others; the gates then come a little late or early between two
measures: tearing, not a stop), and three power-ons ended with "no ROM
read" and a probe with no answer (a C64 then? the probe should answer
$40 in a C64); both open.

SKGAME 4.3 (2026-12-17) is 4.2 with that fix: the gate tables cleared
whenever a game or the menu starts. The fix ran on the real C128 on
2026-12-17, in a build that also had a fourth choice (to come): races,
the menu and the other games after them, no stop. 4.3 itself is checked
in the model (all of `game.sh`'s tests) and in QEMU (the log, then the
wait for the C128 in `Run()`). The menu is SKMENU 2.1: 1 VDC3D, 2
STARWAKE, 3 RINGRUNNER, 4 the Sidekick64's own menu.

## STARWAKE

- `src/skgame.cpp`: STARWAKE's `ref.py` in C++, integer for integer, and
  `pifw.py`'s Pi side: a game step every 120 ms by the C128's clock (as fast
  as STARWAKE alone), the frames between blended, each frame the difference
  with what the VDC holds, encoded as the stream.
- **Filled view (SKGAME 2, the default; F1 switches to the wire view and
  back):** each face seen is filled with ordered dots (a 4x4 Bayer matrix,
  dots two pixels wide as the VDC's pixels are narrow, anchored to the
  screen) in one of six greys, from a fixed light (from the left, above and
  a little behind the pilot; it wraps a little round the dark side). The
  edges between two faces seen are drawn dark, the outline lit, so faces
  part and the ship stands out from space. Ships are drawn far to near
  over the stars; one exploding stays wire. The face outlines come from
  `gen.py`'s edges (`tools/mkgame.py`, `G_POLY`). It costs no more than the
  wire view: a dotted row is one byte repeated, so it goes as VDC block
  fills (190 stream bytes a frame on average against 199 for wire, 6000
  frames of the test pilot).
- The panel (`gen.decor(pi=True)`): FPS, PILOT (AUTO while the test pilot
  flies: until the first stick or key, and after a minute without any; PI
  otherwise), BYTES, F1 (FILL or WIRE), F3 (hidden lines, for the wire
  view); the console says "F1 FILL OR WIRE" and "SIDEKICK64 PI 3".
- The client reads the keys too (F1, F3, A, Z, SPACE, as STARWAKE does)
  and keeps the VDC's horizontal scroll (with 0 there the real C128 showed
  the picture 7 pixels left and junk at the right).

## VDC3D

- `src/skmaze.cpp`: `vdc3d/ref.py`'s renderer in C++, step for step, and
  `engine.s`'s rules (states, the player's collisions, the trigger and the
  shot across the middle column, the drones' wake-up, chase and fire with
  engine.s's LFSR, damage, explosions, palette animation, the gun's sway,
  the title). The rules step every 90 ms, as VDC3D's frames go by itself
  (about 11 a second); the player turns and walks every frame, the step's
  amount scaled to the time, so the view is smooth; the drones are drawn
  between their last two places.
- The VDC in text mode with attributes, VDC3D's layout: screens at $0000
  and $1000, attributes at $0800 and $1800, the character sets at $2000
  (sent by the Pi in the first frame: VDC3D's 3D characters, mosaics,
  floor, trim and the HUD's font). The Pi draws into the screen not shown
  and flips at the next blank (`$FC`, then R12 and R20). The walls'
  colours are one row written and copied down 19 rows by the VDC (block
  copy), as engine.s does; blank 3D characters are all one, so runs of them
  are block fills. The background flashes red when hurt (R26).
- **Each frame is drawn for the blank it will show at (SKGAME 2).** SKMAZE
  1 drew it for the moment it was built. Turning on the spot a frame is
  about 680 stream bytes, about one VDC frame of copying, so frames showed
  for 20 or 40 ms at random, and a frame shown 40 ms with 20 ms of turn,
  the next 20 ms with 40, made the turn jerk (on the real C128: "problemi
  di refresh quando giro su me stesso"). Now (`MzClock` in skmaze.cpp) the
  Pi sees the C128 read each frame's `$FC` (its copy done) and the byte
  after it (the blank begun); from those it measures the VDC's frame, its
  phase and the C128's time a byte, and works out the frame's target blank
  (the copy now under way, of known size, then the new one, about as big
  as the last, an eighth more for safety). A `$FC` read before the blank
  before the target gets `$FC` again instead of the next byte, so the
  client waits a blank more: a frame never shows early. In the C128 model,
  turning on the spot for 150 frames: the turn per millisecond between
  flips was uneven 16 times before, 4 times now (0 turning while walking),
  at about 38 frames a second instead of 43.
- Sounds: `$FF` with a register from `$40` writes the SID (engine.s's four
  blips). Keys (the client reads the table the Pi gives at `$DF06`): W/S,
  A/D, Q/E, SPACE, F3 (the floor); the joystick in port 2.

## RINGRUNNER (working title)

An anti-gravity race round a ringed planet, on the VDC's bitmap at 640x176
with a panel below: a track floating in space (a segment road: bends, hills,
boost pads, rails), five rivals, three laps of about 28 s, a countdown, the
place, lap times, sounds on the SID (the engine's pitch, knocks, beeps).
Joystick: left and right, fire or up to accelerate, down to brake; F1 the
track's bands on and off (they give the speed but cost bytes), SPACE pause;
the pilot drives on the title and when nobody plays. `src/skrace.cpp`, the
pictures and the track from `tools/mkrace.py`.

The VDC's 16 KB hold one 640x200 bitmap and no second one, so each frame is
written where the beam shows it. Each row is written after the beam has
shown it in one field and before it shows it in the next: that field shows
the frame before, the next one this frame, never half and half. The Pi
keeps the C128 behind the beam with gates: a no-op in the stream ($FF $3F
$00) and a time; the FIQ gives the C128 that no-op again until the time
(the hold VDC3D's $FC uses, to the row). The Pi knows the beam from the
blanks (now and then a frame starts with $FC; the byte after it is read as
a blank begins) and the C128's time on the stream from a model of the
client's paths and the VDC's busy time (in the C128 model it is right to a
few percent). A frame too much for one field is drawn a field later; a
frame still too much (a hill with the pack around) is the one case left
that tears. Each frame is drawn for the moment it shows. The track's look
was chosen for its cost: a camera on the track's middle (steering moves the
ship, not the track), bands a byte wide away from the rails, narrow rails,
the ship on a black backing to the bytes' edges, rivals in byte steps and
size steps, no rival drawn behind the player.

The client (`skaccel/client.s`) got shorter paths for the address (no
subroutine) and a jump that skips the mode test in mode 0; VDC3D, STARWAKE
and the menu go as before (their tests the same).

In the C128 model (`tools/racetest.py model 1500`, a bot racing): 42.5
frames a second copied, a new frame on show in 35 fields a second of 50,
5.8% of the fields torn, every one but 4 foreseen by the Pi, the VDC as the
Pi thinks after every frame, no write lost. `racetest.py pace` runs the Pi
alone at the pace its time model gives (a whole race in a second), `quick`
without the C128 at all, `film SECS OUT.mp4` films the model field by field
as the beam shows it (the title, a race, the bands off for the last fifth).
Not known until the real C128: the VDC's time an access in the visible rows
(43 us here, x128's figure); VDC3D's log line "copying N cycles a byte"
measures it.

## Checked without the hardware

`./game.sh` runs it all. `tools/gametest.py` builds `skgame.cpp` for the PC
and compares it with the Python: the game frame by frame (18,200 frames:
the scripted flight, the test pilot, random sticks and keys, with deaths
and new starts; every view byte and every number the same), the encoder on
300 random screens (the same commands), and the whole Pi in the C128 model,
wire and filled (the client reads the C++ Pi's frames: after each one the
VDC holds what the Pi thinks it holds; 46 frames a second).
`tools/mazetest.py` compares the renderer with `ref.frame()` on 2000 random
views (every floor mode, the flash, drones awake and asleep, explosions of
every age: all the same), and runs the whole Pi in the C128 model with the
ROM's client as the kernel does (two buffers, the clock, the hold; a bot
starts a game, walks, turns, fires): after every frame the VDC holds what
the Pi had for it; 50 frames a second (VDC3D alone: about 11 in the same
model). In QEMU the kernel starts, builds the first frame, lets the C128
start and writes its log. Not checked without the hardware: the button and
the reset the Pi gives (the same path as the C128's own reset, which the
real machine has taken).

```
./game.sh             # sd/kernel_skgame.img (FIRST=maze|starwake|race, SLOW=1, PILOT=1, TEST=0, TESTCHAIN=1, TESTNOT128=1, MENU=menu.bin)
```

Films from the C128 model (the client on the model's 6502, the kernel's
C++ as the Pi, one picture per VDC frame read from the VDC's memory, 50 a
second): `tools/pifilm.py demo OUT.mp4` (VDC3D, then STARWAKE filled, wire,
filled), `tools/pifilm.py turn OUT.mp4` (VDC3D turning on the spot, SKMAZE
1 above, SKGAME 2 below).

On the card: `kernel_skgame.img`, `sidekick64_rpi3_c128_skgame.txt` and
`C64/menu.bin` (the Sidekick's menu on the VDC too, above), and in
`config.txt` `include sidekick64_rpi3_c128_skgame.txt` in place of
`include sidekick64_rpi3_c128.txt` (the Sidekick's own `kernel_sk64.img`
stays on the card: the menu's choice 4 starts it). `C64/menu.bin` is the
Sidekick's own (GPL 3, by its author), patched: it is not in this
repository; `game.sh` makes it from the card's original when it finds it
(`MENU=path`, or `logs/sd_2026-12-16/menu.bin`). Log: `SKGAME.TXT` (per
run: the game, how it ended, frames sent and read exactly, empty frames,
the time to build a frame, frames a second, the stick and keys seen; for
VDC3D the VDC's frame, the C128's time a byte, flips after their target,
`$FC` given again).

# SKSTREAM — the accelerator's first test on a real Sidekick64

A Sidekick64 kernel that plays back a recorded STARWAKE flight as the
stream of `skaccel`: the C128 starts the client from a function ROM the
Sidekick serves, and the client copies what it reads from `$DF00` to the
VDC. It tests, on the real machine, what the model can't: the cartridge
port carrying the stream at the C128's 2 MHz, the client keeping up, the
VDC drawing at up to 50 frames a second. The game doesn't run on the Pi
yet; that comes once the path works.

`src/kernel_stream.*` is derived from Sidekick64's kernels (Carsten
Dachsbacher, GPL 3), so it is GPL 3 too.

## How it works

| Where | What |
|---|---|
| ROML/ROMH | `rom/boot.s`: a C128 external function ROM (header and set-up as the Sidekick's own C128 launcher). At reset the KERNAL starts it; it copies the client to `$2000` and runs it |
| `$DF00` read | the next byte of the current frame (`$00` past its end) |
| `$DF01`-`$DF04` read | 1 (ready), then `S`, `K`, 1 (this firmware, version 1) |
| `$DE00` write | the joystick (kept, not used yet) |
| `$DE01` write | the next frame: the stream jumps to its start, so a byte lost or read twice spoils one frame at most |

The client (`../skaccel/client.s` built for `$2000`) runs in mode 2: a
frame starts at the start of a vertical blank and is sent within blanks,
one frame a blank at most. The flight is 1500 frames of `SmoothPi` (the
game a step every 6 frames, the frames between blended), then a frame back
to the picture after frame 0, then again from frame 1: 30 seconds a loop at
50 frames a second. Accesses are served in both halves of the 1 MHz clock,
as the Sidekick's EasyFlash and C128 kernels do for the 2 MHz mode. GAME
and EXROM stay inactive, so the C128 starts in its own mode.

## What was checked without the hardware

- `tools/mkdata.py --check`: the client in the C128 model (with the `real`
  VDC model) plays the recording by the kernel's rules, 1541 frames, past
  the loop: the VDC held the recorded picture after every frame, 43.8
  frames a second.
- x128 with `build/boot.bin` as the external function ROM (`-cartfrom`):
  the KERNAL starts it at reset, the client is at `$2000` and running, the
  VDC in bitmap mode (x128 has no stream at `$DF00`, so it stops there).
- The stock GeoRAM kernel and ours build with Ubuntu's `aarch64-linux-gnu`
  gcc 13 (the Sidekick's author uses ARM's gcc 10 `aarch64-none-elf`);
  the FIQ handler is 1492 bytes, within the 2536 its set-up preloads.

## Build

```
./setup.sh            # once: Circle 44.3 and the Sidekick64 sources in deps/, libraries built
./build.sh            # sd/kernel_skstream.img (FRAMES, CHECK=1 for the model check)
SLOW=1 ./build.sh     # sd/kernel_skstream_1mhz.img: the client at 1 MHz
```

## On the Sidekick's SD card

1. Copy `sd/kernel_skstream.img`, `sd/kernel_skstream_1mhz.img`,
   `sd/sidekick64_rpi3_c128_skstream.txt` and `..._skstream1.txt` to the
   card's root.
2. In `config.txt`, the line `include sidekick64_rpi3_c128.txt` becomes
   `include sidekick64_rpi3_c128_skstream.txt` (or `..._skstream1.txt` for
   the 1 MHz client). Put it back for the normal Sidekick menu.
3. Switch on. The kernel keeps the C128 in reset while it gets ready
   (LEDs 0 and 1 on), then lets it start.

The log, `SKSTREAM.TXT` in the card's root (appended, never cleared): a
line when the kernel starts; then, each time the C128's reset button is
pressed, what the bus did since the last start: ROM reads, stream reads,
$DExx/$DFxx writes, frames asked for, and the markers the boot ROM and the
client write to $DE02 (B1 the ROM started, B2 KERNAL set-up done, B3 off
to the client, C1 the client started, C2 the VDC set up) and $DE03 (the
wrong bytes in each copy of the client). The C128 is held in reset while
the log is written (LEDs 0 and 1 on), then starts again. No line at all
means the kernel never ran; LED 0 blinking alone means its set-up failed.
Since diag 2 it also counts the $DF00 reads seen in the other half of the
clock and how many of them were accesses of their own, the frames read
exactly to their end, and the resets with nothing on the bus (a button
held down) in one line instead of a run each.

What the first log said (diag 1, `logs/2026-12-13_diag1.txt`, client at
2 MHz): the boot ROM and the client ran (B1 B2, copy 0 wrong, B3 C1 C2),
36 frames were asked for in 8.9 s, but only 5758 stream bytes went out
where those frames hold about 15,000, and 2626 of them went out in the
other half of the clock. Every $DExx write came in the CPU's half. The
C128 stretches I/O at 2 MHz into the CPU's half, with the address often on
the bus in the half before, so diag 1 moved the stream on twice for one
read and the client lost close to half the bytes. Diag 2 serves the other half
without moving on (see the top of `src/kernel_stream.cpp`).

Before a round on the C128, the kernel can be tried in QEMU's Raspberry
Pi 3 model, which runs it as far as the wait for the C128 and writes the
log onto an SD image:

    qemu-system-aarch64 -M raspi3b -kernel sd/kernel_skstream.img \
        -drive file=sd.img,if=sd,format=raw -display none \
        -monitor unix:mon.sock,server,nowait

(`sd.img`: 64 MB, an MBR partition at sector 2048, FAT32; the monitor's
`info registers` gives the PC, and `aarch64-linux-gnu-addr2line -e
deps/circle/app/sidekick/kernel8.elf` the line.) It found diag 1's first
build stuck in `gpioInit()`, called before the ARM cycle counter ran.

What to look at: the flight on the 80-column screen; the time of a loop
(30 s means 50 frames a second, 34 s means 44); wrong pixels, and whether
they stay or are gone at the next frame; the Sidekick's LEDs blinking with
the reads and writes.
