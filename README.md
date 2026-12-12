# accel — a cartridge accelerator for the C128's VDC (private)

Private work, not for distribution. All rights reserved: no licence is
granted, so that it can be licensed commercially later.

| Folder | What |
|---|---|
| `skbench/` | a bus test cartridge (EasyFlash CRT) for a Sidekick64 on a C128: reads at 1 and 2 MHz, the cartridge's RAM, the speed of sending bytes to the VDC |
| `skaccel/` | the accelerator in a model: STARWAKE run by a "Pi" in Python, the C128 only carrying the changed bytes to a timed VDC; benchmark and side-by-side film |

`skaccel` uses STARWAKE's Python reference and C128 model (`ref.py`,
`gen.py`, `c128sim.py`, `tests.py`) from the public C64AIToolChain
repository, which this one sits inside; `swpath.py` finds them, or set
`$STARWAKE`.

## Licences of what a product would build on

- **Sidekick64** (frntc/Sidekick64): the hardware is CC BY-NC-SA 4.0,
  commercial use forbidden; its software is GPL 3. A firmware derived from
  it would have to be GPL 3, with its source given out.
- **Circle** (rsta2/circle), the bare-metal library the Sidekick's
  firmware uses: GPL 3.
- **TeensyROM** (SensoriumEmbedded/TeensyROM): MIT, which allows commercial
  use with the copyright notice kept.
- **py65** (used only by the model): BSD.
- **STARWAKE and VDCWIRE** are in the public repository under its MIT
  licence once pushed: anyone could reuse that code. Decide before pushing
  whether the game stays public.

So the Sidekick is fine for trying the idea; a product would rather be a
TeensyROM firmware, or our own hardware and firmware written from scratch.
