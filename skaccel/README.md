# SKACCEL — a Sidekick64 as STARWAKE's accelerator, in a model

The idea: the Raspberry Pi on a Sidekick64 runs the game and builds each
frame, and the C128 only carries the changed bytes to the VDC. Before
writing any Pi firmware, this folder tries it in a C128 model: STARWAKE's
`c128sim.py` with a simulated Sidekick on the cartridge port and a VDC that
takes time, as the real one does.

## The parts

| File | What |
|---|---|
| `vdctime.py` | the timed VDC: busy for a while after each access to its memory; three models (below) |
| `sidekick.py` | the C128 model with the cartridge's I/O1 (`$DE00`) and I/O2 (`$DF00`) answered by a firmware object |
| `pifw.py` | the Pi's side: STARWAKE's game (`ref.py`, which computes the same frames as the 6502 program) and its panel's numbers, the difference from what the VDC holds, the stream; `SmoothPi`: the same game at the same speed with five frames drawn between each two |
| `client.s`, `client.cfg` | the C128's side: no game, it reads the stream and writes the VDC, waiting for ready before each access; mode 0 any time, 1 in the blank only, 2 also a frame a blank at most |
| `bench.py` | STARWAKE alone against STARWAKE + Pi, under each VDC model, checking every frame byte for byte |
| `film.py` | a film of the two side by side, the same flight at the same speed (below) |

## The stream

The C128 reads it from `$DF00`, the next byte at each read. Each frame it
writes its joystick to `$DE00` and its keys to `$DE01`; the write to
`$DE01` asks the Pi for the next frame.

| Bytes | Meaning |
|---|---|
| `$00` | end of the frame |
| `$01-$7F` n, then n bytes | bytes written at the VDC's address, which runs on |
| `$80-$FC` c, then a byte | a block fill of c − `$7E` bytes (2-126) |
| `$FD` lo | the low byte of the VDC's address (the high one stays) |
| `$FE` hi lo | the VDC's address |
| `$FF` reg val | a VDC register (the screen reversed for a frame when hit) |

The Pi counts VDC accesses, the dear part: setting the address costs two
(one when the high byte stays), so it sends a short gap of unchanged
bytes again when that costs no more; three equal bytes or more are a block
fill (two accesses). The client's loop for plain bytes is 19 cycles, with
13 from a write to the next look at ready (vdcgfx found 13 safe on the
real chip).

## The VDC models

| Model | Busy after an access: visible rows / blank | A write while busy | What it stands for |
|---|---|---|---|
| `vice` | 43 µs / 4 µs | done | x128 3.7.1 (`src/vdc/vdc-mem.c`) |
| `real` | 43 µs / 6 µs | lost | the bench C128 as measured so far (vdcgfx): waiting is always right, not waiting fails in the visible rows even at 32 µs a byte, and in the blank 13 cycles a byte is fine, 8 is not |
| `slow` | 128 µs / 6.5 µs, and a blank 2/3 as long | lost | a pessimistic case: skbench's doubtful figure for the visible rows |

Block fill and copy take x128's times in all three (0.73 and 1.26 µs a
byte). The visible-row figure of `real` is x128's until `vdcbench` is
photographed on the real machine.

## Results

`bench.py 60`: the fight of STARWAKE's tests (the test pilot `ref.aim`
flies and fires), 60 frames. Frames a second at 2 MHz in the model.

| | `vice` | `real` | `slow` |
|---|---|---|---|
| STARWAKE alone, WAIT | 7.9 | 7.9 | 7.0 |
| STARWAKE alone, BLANK | 8.3 | 8.3 | 7.3 |
| STARWAKE + Pi, any time | 95.7 | 94.7 | 53.5 |
| STARWAKE + Pi, blank only | 49.3 | 49.9 | 33.0 |

No byte was ever wrong. A frame changes about 200 bytes (the view and the
panel's numbers) on average; the Pi sends about 210, with 100 address
changes (83 of them the low byte only). The C128 needs about 21,000 cycles
a frame for that, against about 245,000 when it computes the frame itself. Above 50 a second means
in practice a frame every PAL frame: "blank only" draws without tearing,
and the C128 can keep up with the 50 Hz display, six times STARWAKE's rate
now. In the `slow` case some frames need two blanks: 33 a second.

## The film

`film.py OUT.mp4 SECONDS` shows the two side by side at 50 frames a
second, in the `real` model: on the left `starwake.prg` in its BLANK mode,
on the right `client.prg` in mode 2 with `SmoothPi`. The Pi advances the
game a STARWAKE frame every 1/8.3 s of the C128's clock (the left's rate)
and draws the frames between by blending the positions, axes and stars,
so the flight is the same, at the same speed, on both sides: about 8.3
frames a second on the left, about 45 on the right (a few frames need two
blanks). Between two of STARWAKE's frames little moves, so a frame changes
about 60 bytes.

## What the model leaves out

- **The bus.** On the bench C128 the Sidekick's cartridge reads were not
  all right (skbench, 2026-12-12: bit errors in ROML at 2 MHz and in the
  program copied at start). The stream needs every byte; that comes first.
- The C128 stretching I/O reads at 2 MHz (about 0.2 cycles a read).
- The Pi's own time: it builds frame n + 1 while the C128 sends frame n.

## Running it

```
python3 bench.py [N] [--png DIR]    (cc65 to build client.prg; py65)
python3 film.py OUT.mp4 [SECONDS]   (also numpy, Pillow, ffmpeg)
```
