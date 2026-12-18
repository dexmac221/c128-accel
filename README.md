# c128-accel: a Raspberry Pi as the Commodore 128's 80-column graphics engine

<p align="center">
  <img src="media/starwake_pi.gif" alt="STARWAKE run by the Sidekick64's Pi: filled ships in the cockpit window, the test pilot flying" width="640"><br>
  <img src="media/ringrunner.gif" alt="RINGRUNNER: the countdown and the start of a race on a track floating in space, a ringed planet above" width="640"><br>
  <img src="media/vdc3d_pi.gif" alt="VDC3D run by the Pi: coloured corridors of the station, a drone shot down" width="640">
</p>

A [Sidekick64](https://github.com/frntc/Sidekick64) cartridge with a
Raspberry Pi 3 sits in the C128's expansion port. The Pi runs the whole
game and draws each frame. The C128 runs a client of about 500 bytes that copies the
changed bytes to the VDC, the 8563 chip behind the 80-column screen. The
8502 does no game work at all; it only carries bytes.

STARWAKE and VDC3D also run without the Pi, on a stock C128: see
[Without the Pi](#without-the-pi-the-native-versions).

Three games run this way, all original:

- **STARWAKE**: space combat with filled, lit ships in a cockpit window.
  The same game also runs on the 8502 alone (`starwake/`).
- **RINGRUNNER**: anti-gravity racing on a 640×176 bitmap with five
  rivals, three laps and SID sounds. Frames are written behind the beam,
  so they do not tear.
- **VDC3D**: a first-person shooter in a derelict station. Its native
  6502 version is in [C64AIToolChain](https://github.com/dexmac221/C64AIToolChain/tree/main/vdc3d).

The GIFs above come from the C128 model the tests use: the real client on
a 6502 model and the Pi's C++, one picture per VDC frame. On the real
machine there is no capture, only an 80-column monitor and the logs.

## Measured on a real C128

The setup was a PAL C128 with a Sidekick64 and a Raspberry Pi 3, with the
picture on the 80-column output. The kernel writes a log to the SD card
when a run ends with a reset. All of these logs are in `firmware/logs/`.

| Game | Frames a second on the VDC | The same game on the 8502 alone |
|---|---|---|
| STARWAKE, filled ships (the test pilot flying) | 45.3 on average over 79 s (21 to 50) | about 8 in a fight (wireframe, C128 model) |
| RINGRUNNER | 46.9 on average over 79 s (32 to 51); 44.2 over a 573 s run | — |
| VDC3D | played, "fluid"; no logged run yet | 8 to 10 on a real C128; 10 to 13 in x128 |

In those runs the C128 read every frame to its exact end, with no byte
lost or read twice on the bus. The only exception was the last frame of
each run, which the reset cut short. A PAL screen shows 50 frames a
second, so 50 is the ceiling.

## What you need

- A Commodore 128 (tested: PAL) and something to show its 80-column
  (RGBI) output.
- A Sidekick64 with a Raspberry Pi 3, set up with the C128 profile
  (`sidekick64_rpi3_c128.txt`).
- A joystick in port 2.

## Install

1. Copy `firmware/sd/kernel_skgame.img` and
   `firmware/sd/sidekick64_rpi3_c128_skgame.txt` to the root of the
   Sidekick's SD card. Keep the files that are already there:
   `kernel_sk64.img` is still needed.
2. In `config.txt`, replace the line `include sidekick64_rpi3_c128.txt`
   with `include sidekick64_rpi3_c128_skgame.txt`. The file uses CRLF line
   endings; keep them.
3. Optional: the Sidekick's own menu can come up on the 80-column screen
   too. Patch your card's `C64/menu.bin` (version 0.51d) with
   `firmware/tools/menuvdc.py make IN OUT`. This repository does not ship
   the Sidekick's binary.
4. Switch the C128 on.

The Pi's menu comes up on the 80-column screen:

| Key | Choice |
|---|---|
| 1 | VDC3D |
| 2 | STARWAKE |
| 3 | RINGRUNNER |
| 4 | the Sidekick64's own menu, unchanged (it also starts by itself after 20 s with no input) |

To choose with the joystick, use up, down and fire. In a game, the
Sidekick's button (not its reset) returns to the menu, and the C128's
reset starts the game again. Press the C128's reset before switching off:
that writes the run to `SKGAME.TXT`.

In a C64, or a C128 started in C64 mode, the Sidekick64 works as it
always does after 3 s. To go back to the stock Sidekick, put the
`include` line back.

### Controls

- **STARWAKE**: stick to fly, fire for the laser, `A`/`Z` faster or
  slower, `F1` filled or wireframe, `F3` hidden lines, `SPACE` pause. A
  test pilot flies until you touch the stick.
- **RINGRUNNER**: left and right to steer, fire or up to accelerate,
  down to brake, `F1` track bands on or off, `SPACE` pause. A pilot drives
  on the title screen.
- **VDC3D**: stick or `W`/`S`, `A`/`D`, `Q`/`E` to strafe, `SPACE` or
  fire to shoot, `F3` the floor.

## Without the Pi: the native versions

STARWAKE and VDC3D began as 6502 games for a stock C128 at 2 MHz, and
those versions are still here. They are slower, and STARWAKE's ships are
wireframe, but they need nothing in the expansion port: only the C128, an
80-column monitor and a joystick in port 2. RINGRUNNER and the Christmas
demo exist only on the Pi.

One disk holds them: `c128-vdc-native.d64`, in the release
[Native versions](https://github.com/dexmac221/c128-accel/releases/tag/native-1).
The release also has each program as a PRG, for an SD2IEC, a TeensyROM
or the Sidekick64's `PRG128` folder.

| Program | Start it with | On |
|---|---|---|
| `starwake` | `RUN"STARWAKE"` | a C128 in C128 mode |
| `starwake64` | `LOAD"STARWAKE64",8` then `RUN` | a C128 in C64 mode, as when a Kung Fu Flash starts it |
| `vdc3d` | `RUN"VDC3D"` | a C128 in C128 mode |

How fast they are:

- **VDC3D**: 8 to 10 frames a second on a real C128, 10 to 13 in VICE.
- **STARWAKE**: about 8 in a fight in the C128 model the tests use. It
  has run in VICE and in that model, not yet on a real C128.

Controls:

- **STARWAKE**: stick to fly, fire for the laser, `A`/`Z` faster or
  slower, `F1` how frames go to the VDC, `F3` hidden lines, `SPACE`
  pause.
- **VDC3D**: stick or `W`/`S` and `A`/`D`, `Q`/`E` to strafe, `SPACE` or
  fire to shoot, `F1` how frames go to the VDC, `F3` the floor. On a real
  C128, keep `F1` on `BLANK` (the default), `WAIT` or `RUNS`. `NOWAIT`
  and `BLANK+` write to the VDC without checking that it is ready: VICE
  shows them right, a real 8563 does not.

The sources are in [`starwake/`](starwake/) and in
[C64AIToolChain's `vdc3d/`](https://github.com/dexmac221/C64AIToolChain/tree/main/vdc3d).

## How it works

The Pi's Sidekick kernel (`firmware/`, built on
[Circle](https://github.com/rsta2/circle)) serves two things on the
cartridge port:

- **The boot ROM.** It is a C128 function ROM: the KERNAL starts it, and
  it copies the client to `$2000`.
- **A stream of commands at `$DF00`,** one byte per read. The commands
  are runs of bytes, block fills, VDC addresses and registers, SID
  registers, and "wait for the vertical blank".

Each frame, the C128 writes its joystick and keys to `$DE00` and `$DE01`
and reads until the end of the frame. The Pi keeps a copy of the VDC's 16
KB, so it sends only what changed. The real VDC is the limit: a few
hundred bytes per frame in the blank.

Each game's timing is handled on the Pi:

- **VDC3D** flips between two screens. Each of its frames is drawn for
  the blank at which it will be shown.
- **RINGRUNNER** has one bitmap and no room for a second, so the Pi holds
  the C128 back with "gates" until the beam has passed each row.
- **The menu** and the other games use the same client.

The kernel's FIQ handler answers each bus cycle of the C128 at 2 MHz. It
is checked in QEMU's Raspberry Pi 3 model before every hardware round.

Before any firmware existed, the idea was tried in a model:

- `skaccel/` is a C128 model with a timed VDC and the Pi in Python.
- `skbench/` is a bus test cartridge.
- `racer/` is the cost study behind RINGRUNNER.

Each folder has its own README. [`firmware/README.md`](firmware/README.md)
is the full diary, including every bug that the real machine found.

## Building

Clone this repository as `accel/` inside a clone of
[C64AIToolChain](https://github.com/dexmac221/C64AIToolChain): the tests
compare VDC3D's C++ with its Python in `../vdc3d`.

You need:

- cc65;
- `aarch64-linux-gnu-gcc` (tested with 13);
- Python 3 with numpy, Pillow and py65;
- QEMU, for the boot check.

```
cd firmware
./setup.sh      # once: Circle Step 44.3 and the Sidekick64 sources in deps/, libraries built
./game.sh       # the tests, then sd/kernel_skgame.img
```

`game.sh` runs every check first:

- the C++ games against their Python references, frame by frame;
- the whole Pi with the real client in the C128 model;
- the menu's keys, the C64 probe, and the patched Sidekick menu.

## Prior work and credits

- **Sidekick64** by Carsten Dachsbacher (frntc) is the hardware, and the
  kernels this firmware is derived from. Its README already imagines the
  Pi as a coprocessor, and its videos show the Pi drawing for the VIC-II.
- **RAD Expansion Unit and RAD-Doom**, also by frntc, are the closest
  work: a Pi on the expansion port runs Doom at 50 fps on the C64's
  VIC-II screen.
- **The Idun cartridge** (Brian Holdsworth) has a sample in which a Pi
  computes a rotating cube for the VDC.
- **Circle** by Rene Stange is the bare-metal library under the
  Sidekick's firmware.

As far as we know, these are the first complete games whose 3D is
computed by a Pi and shown on the C128's VDC. If you know of earlier
work, please open an issue and we will credit it.

The code, the games and the documentation were written by Claude Code
(Claude Opus 5.5, Anthropic). The project was directed and played on the
real C128 by dexmac221. It grew out of
[C64AIToolChain](https://github.com/dexmac221/C64AIToolChain), an
experiment in AI agents writing software for 8-bit Commodores.

## Licences

- `firmware/` is under the GNU GPL version 3 (`firmware/LICENSE`): it is
  derived from the Sidekick64's kernels and links Circle, both GPL 3.
- Everything else (STARWAKE, the client, the model, the tools) is MIT
  (`LICENSE`).
- The Sidekick64 hardware itself is CC BY-NC-SA 4.0 (non-commercial), as
  its author publishes it.
