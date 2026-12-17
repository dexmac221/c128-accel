# STARWAKE — a space flight on the C128's VDC (working title)

<img src="starwake_demo.gif" alt="STARWAKE: the 3D window framed by the ship's and the system's panels and a console; a fight near the station" width="640">

The first steps of a space game in the C128's 80-column mode, built on the
[VDCWIRE](https://github.com/dexmac221/C64AIToolChain/tree/main/vdcwire) wireframe engine. You fly with the joystick among
original ships, a rock, and an octagonal station with a docking slot, and
you fight: two of the ships hunt you and fire when they have you ahead.
Docking and trading are still to come.

As in the games of the time, the 3D view is a window (384 x 112 pixels) in
a still panel: the ship's readouts on the left, the system's on the right,
a console below.

The film above is the program itself in the C128 model the tests use
(`film.py`): a test pilot that turns to the nearest hunter and fires has
the joystick. The model's VDC is always ready, so the rates are the
model's, not the real chip's.

## Running it

| Where | What |
|---|---|
| A C128 from disk (1541/1571, SD2IEC), or TeensyROM, Sidekick64 (PRG128) | `starwake.prg` in C128 mode: `RUN"STARWAKE"` from `starwake.d64` |
| A C128 with a C64 cartridge (Kung Fu Flash) | `starwake64.prg`, which runs in C64 mode and sets the VDC up itself |
| VICE, C128 mode | `x128 -autostart starwake.prg` |
| VICE, C64 mode | `x128 -go64 -autostart starwake64.prg` |

The picture is on the 80-column (RGBI) output.

Controls:
- joystick in port 2: left and right roll, up dives, down climbs, fire the
  laser;
- `A` faster, `Z` slower (held);
- `F1`: how frames go to the VDC, as in VDCWIRE (`BLANK` the default);
- `F3`: hidden lines on or off;
- `SPACE`: pause.

The left panel shows the speed and the energy (a number and a bar) and the
ships you have destroyed, and `PAUSED` or `WRECKED`. The right panel shows
frames a second, VDCWIRE's time a frame by phase (`DRAW`, `DIFF`, `SEND`,
`WAIT`, microseconds), the queue's entries a frame (`BYTES`), the `F1` and
`F3` settings, and `FULL` when a frame overflowed the queue. These are
still the numbers to note on a real C128.

## The screen

- **The window.** The view is 48 bytes (384 pixels) wide and 112 rows
  tall, at column 16, row 10 of the VDC's bitmap. The projection's scale
  is 192 pixels a unit at depth 1, so the view spans 45 degrees each side.
  The RAM bitmap has a page per byte column of the window (`$8000-$AFFF`),
  the diff's chains have 48 elements, and the queue's row markers and
  columns add the window's place on the screen.
- **The panel** is drawn by `gen.py` (frames with cut corners, the labels
  in the C128's font, the title twice as large), packed by rows (a row
  like the one above is one byte; zeros and literal bytes otherwise:
  3.6 KB), and sent to the VDC once at the start. It is linked at the end
  of the program, where the first queue and the RAM bitmap go afterwards,
  so it takes no memory while the game runs.
- **Fields and bars.** A field's characters are drawn through the queue
  only when they change; a bar redraws only the bytes between its old
  length and its new one.

With the smaller window a fight went from 307,500 cycles a frame to
280,000 (6.5 to 7.1 frames a second): less to send, queue and compare.
The work for each vertex and face is the same as before.

## How the flight works

**Everything is kept as the pilot sees it.** Each object has a position
and three axes (the model's side, roof and nose), all in the camera's
space; an axis is a vector of length `$4000`. There are no world
coordinates and no camera matrix. The axes' high bytes are the matrix the
VDCWIRE engine draws with.

**Turning.** The player's roll turns every vector the other way around the
view's axis, and the pitch around the horizontal one. Each turn is a pair
of updates, `x -= a·y` then `y += a·x` with the new `x`, which keeps the
lengths from growing (a byte for the angle, 1/256 of a radian). The
objects' own roll and pitch turn their axes among themselves the same way.
The speed moves the positions towards the camera; a ship also moves along
its own nose.

**Tidying.** Rounding bends the axes slowly. Every other frame one object
gets its axes squared up again: the nose scaled to length 1 by a Newton step,
the roof made square to the nose and scaled the same way, and the side
made from the two. That takes 24 products of 16 by 16 bits. Over 3000
frames of random flying the axes stay within 1.4% of square and of length
1, less than a step of the 8-bit matrix (1/64).

**The stars** are 2D dust: turned by the roll, moved by the pitch, and
flying out of the centre at the ship's speed.

## How the combat works

- **The laser** fires every 4 frames while `FIRE` is held: two beams from
  the bottom of the view to the sight. It hits the nearest object straight
  ahead: the one whose centre is within its size of the view's axis (in
  front, nearer than 6000).
- **Hits.** The fighter and the interceptor take 2 hits, the hauler 4, the
  rock 3. The station takes none.
- **Explosions.** A destroyed ship breaks up for 8 frames: its vertices go
  farther out each frame, and only the middle quarter of each edge is
  drawn, so it flies apart in pieces. Then it comes back from far ahead.
- **The hunters** turn their nose to you. They roll to bring you above,
  then pitch towards you, or pull round if you are behind them. They fire
  when you are within about 8° of their nose and nearer than 2500, at most
  every 24 frames. A hit takes 6 of your 100 energy and reverses the screen
  for a frame (VDC register 24, bit 6: one register write).
- **Energy** comes back a point every 16 frames. At 0 the ship is wrecked:
  everything stops, the panel says `WRECKED`, and `FIRE` flies again after a
  second.
- **The sight** is drawn into each frame, and its few bytes are always part
  of the diff, as is the laser's area in the frame it fires and the next.

**Memory.** The flight's code (4.5 KB) is linked after the tables, and in
C128 mode the program copies it to `$0800` at the start, where the C128
keeps BASIC's and the KERNAL's work areas, unused once the program has the
machine; about 550 bytes are still free there. The C64-mode build runs it
where it is loaded. The main code ends 1.6 KB before the first queue
(`$6C00`). The shift tables, made at the start, take `$B000-$C2FF`;
`$C300-$CFFF` (3.25 KB) is free. The zero page is nearly full.

## Tests

`tests.py` runs the 6502 program in `c128sim.py` with a joystick and keys,
and flies the same flight in `ref.py`. Each frame it compares the flight's
state (every object's position and axes, the player's rates and speed) and
the VDC's bitmap, byte for byte:
- the scripted flight (`ref.demo`, 120 frames);
- a random flight (200 frames);
- hidden lines off;
- full speed until every object that does not hunt has come back from
  ahead (700 frames);
- a fight: the test pilot shoots, gets hit, destroys ships (320 frames);
- wrecked, then flying again (energy 7 at the start, no firing);
- `BLANK` mode;
- the panel: as drawn outside the view, the fields and bars showing their values.

The scripted flight takes about 186,000 cycles a frame in the model. A
fight (`ref.aim` flying, 80 frames) takes about 235,000, 8.5 frames a
second; where its time goes:

| Part | Cycles a frame |
|---|---|
| turning, placing and projecting the vertices (`xform`, `verts`, `project`) | 49,600 |
| lines (set-up, clipping, the loops, the sight and laser) | 38,600 |
| sending to the VDC (`pump`) | 32,500 |
| the flight (turns, pilots, tidying) | 26,300 |
| the diff (the chain, its rectangles) | 25,900 |
| hidden faces (`cullset`, `faces`, `marks`) | 22,600 |
| queueing the changes (`emit`) | 17,900 |
| stars | 6,900 |
| products shared by the rest (`umul`, `smul`) | 5,900 |
| the panel's fields and bars, the clock | 5,500 |
| the rest | about 3,400 |

In three parts: the calculation (vertices, faces, flight, products, clipping)
is 46%, the pixels in RAM (lines, stars, diff, queue) 37%, sending to the
VDC 14%. The model's VDC is always ready, as VICE's is: on a real C128 the
`SEND` field shows whether the chip makes the CPU wait.

**Optimizations of 2026-12-11** (the fight from 355,600 cycles a frame to
307,500, -13.5%; the tests unchanged):
- `pump` is called only when the VDC is in its vertical blank (a check in
  line instead of a call that returns at once, 350 times a frame);
- `raster` swaps a line's ends in line;
- the flight's products (`mshift`) have their factor set up once for a
  group of turns (`mset`) and are done in line;
- the HUD redraws only the characters that changed;
- an object's axes are tidied every other frame;
- `verts` scales in line, and checks for an explosion once;
- `faces` gets `d >> s` from a few byte shifts instead of `s` 16-bit
  ones.

**Second round, the calculation** (the fight from 280,000 cycles a frame,
with the cockpit window, to 235,000, -16%: 7.1 to 8.5 frames a second;
the calculation alone -28%; `ref.py` unchanged but for a check):
- **Shift tables.** Made at the start at `$B000`: `v >> s` and
  `(v << (8 - s)) & 255` for every byte and `s` = 0..7, and the signed
  high byte `>> 2..4`. A 16-bit value shifted by `s` is three table reads
  instead of `s` rounds of two shifts. They place the vertices
  (`r >> (4 - sh)`), bring `z`, `|x|` and `|y|` within a byte before the
  projection, bring the position within -64..63 for the hidden faces,
  and place the stars and the columns (`COL3`).
- **The projection** multiplies in line by quarter squares when the point
  is in front (`|x| >> s` under 256), and patches its shift tables only
  when `s` changes.
- **Hidden faces.** `d >> s` for each face and `s` = 1..8 is a table made
  by `gen.py` (1 KB); the camera's direction in the model's space is nine
  products of quarter squares of the signed sum and difference (both
  -64..63), not nine signed products; `marks` lists the edges to draw,
  and `edges` takes them from the list.
- **The turns** (`mshift`): `a × hi` by quarter squares of the signed sum
  and difference and `|a| × lo >> 8` by umul's, with no signs to take off
  and put back. It is exact while `hi ± a` fits a signed byte; `ref.ms`
  asserts it, and 96,000 frames of random flights and fights keep within
  it (positions stay within 12,000, the axes within `$4100`).
- **The stars** are turned, then moved, then drawn, each in a pass, so each
  factor is set once a frame, not twice a star; a star's row comes from a
  table.

## Files

| File | What |
|---|---|
| `main.s` | the program, both builds (VDCWIRE's engine: drawing, diff, queues; the panel) |
| `flight.s` | the flight, the combat, the stars, each object's place and matrix |
| `gen.py` | the ships, the tables, the objects' start, the panel → `tables.s`, `tables.inc`, `decor.s` |
| `ref.py` | the same integer arithmetic in Python, and the test pilot (`aim`); `ref.py OUT.png N` draws frame N of the scripted flight |
| `c128sim.py` | a C128 for the tests (py65, the MMU, the VDC, the CIAs, the character ROM) |
| `tests.py` | the tests above (`--cycles` for the cycles a frame) |
| `film.py` | the GIF above |
| `build.sh` | tables, both programs, `starwake.d64` |
| `starwake.cfg`, `starwake64.cfg` | the memory maps of the two builds |
