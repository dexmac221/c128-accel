# SKSTREAM — the accelerator's first test on a real Sidekick64

A Sidekick64 kernel that plays back a recorded STARWAKE flight as the
stream of `skaccel`: the C128 starts the client from a function ROM the
Sidekick serves, and the client copies what it reads from `$DF00` to the
VDC. It tests, on the real machine, what the model can't: the cartridge
port carrying the stream at the C128's 2 MHz, the client keeping up, the
VDC drawing at up to 50 frames a second. The game doesn't run on the Pi
yet; that comes once the path works.

Private test firmware. `src/kernel_stream.*` is derived from Sidekick64's
kernels (Carsten Dachsbacher, GPL 3), so it is GPL 3 too: fine for trying
the idea, not for a product (see `../README.md`).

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
3. Switch on. If the C128 shows BASIC (the Pi may start after the C128
   has looked for ROMs), press its reset button.

What to look at: the flight on the 80-column screen; the time of a loop
(30 s means 50 frames a second, 34 s means 44); wrong pixels, and whether
they stay or are gone at the next frame; the Sidekick's LEDs blinking with
the reads and writes.
