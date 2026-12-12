# SKBENCH

A bus test for a Sidekick64 (or any EasyFlash) on a Commodore 128. It is
the first step of the "STARWAKE + Pi" idea: a Raspberry Pi on the cartridge
port builds each frame, and the C128 only copies the bytes to the VDC. Before
writing any Pi firmware, three things have to be measured on the real
machine:

1. **Does the cartridge answer the CPU's reads at 2 MHz?** The Sidekick's
   README says its EasyFlash emulation supports reads in the C128's 2 MHz
   mode. SKBENCH checks it on 64 KB of known data.
2. **Which addresses does the C128 slow down at 2 MHz?** The C128 stretches
   the clock to 1 MHz for most I/O chips. Whether that applies to the
   cartridge's I/O1/I/O2 and to the VDC decides which window the Pi should
   use, and how fast the VDC can be fed.
3. **How fast do bytes reach the VDC?** VICE makes the CPU wait for the VDC's
   ready bit, and STARWAKE's test model does not. The real chip decides how
   many changed bytes a frame can carry.

## Running it

| Where | How |
|---|---|
| Sidekick64 on a C128 | copy `skbench.crt` to the SD card's folder for C64 cartridges, and start it from the menu. The C128 starts in C64 mode. |
| Any EasyFlash on a C128 | flash `skbench.crt` |
| VICE | `x128 -cartcrt skbench.crt` (or `x64sc`, without the 2 MHz and VDC parts) |

The test takes about 15 seconds. The screen stays blank meanwhile, so the
VIC-II steals no cycles. Then the results are shown on the 40-column screen
and copied to the middle of the 80-column one. SPACE runs the test again.
Take a photo of the screen.

## What it shows

**READS: TIMER TICKS FOR 1024.** The time of 1024 reads of each address
(four `lda` an iteration, 256 iterations), in ticks of CIA 2's timer (the
1 MHz clock, about 1 µs). The rows are RAM, cartridge ROML `$8000`, I/O1
`$DE00`, I/O2 `$DF00`, VDC `$D600`, VIC-II `$D020`, CIA `$DC02` and SID
`$D41B`. There is a column for 1 MHz and one for 2 MHz. The third column
is the extra 2 MHz cycles a read costs compared with RAM. About 0 means the
address is read at full speed; 1 or more means the C128 stretches it to
1 MHz.

**ROML 1MHZ / 2MHZ.** The cartridge's ROML banks 0-7 read back and compared
with the pattern. That is 2 passes at 1 MHz and 8 at 2 MHz. Any error shows
its first occurrence: speed, bank, address, the byte read and the byte
wanted.

**IO2 ERR.** The EasyFlash's 256 bytes of RAM at `$DF00`, written and read
at each speed: W1R1 means written at 1 MHz and read at 1 MHz, and so on.

**TO VDC.** 16 KB sent to the VDC's `$1000-$1FFF` by STARWAKE's kind of
loop. The loop reads a byte, waits for the ready bit and writes it:
19 cycles a byte when nothing waits, that is 19 µs at 1 MHz and 9.5 µs at
2 MHz. The sources are RAM at 1 and 2 MHz, ROML at 2 MHz and I/O2 at
2 MHz. Each row shows the ticks, the microseconds a byte, and the errors
found when the 4 KB are read back from the VDC.

In VICE 3.7.1 (`x128`, PAL), for comparison:

| Row | 1 MHz | 2 MHz | +cyc |
|---|---|---|---|
| RAM | 5382 | 2803 | 0.0 |
| ROML | 5382 | 2803 | 0.0 |
| I/O1, I/O2, VDC, VIC, CIA, SID | 5382 | 2932-2936 | 0.2 |

The 2 MHz figure for RAM, 2803 ticks, is 4% over the 2688 a true 2 MHz would
take. No errors. To the VDC, in µs a byte: RAM 1 MHz 32.7, RAM 2 MHz 21.3,
ROML 21.2, I/O2 21.3. VICE's VDC makes the loop wait, about 12 µs a byte at
2 MHz whatever the source.

## How it works

`skbench.crt` is an EasyFlash cartridge (CRT type 32):
- **ROMH, bank 0.** The program, and in its last page the boot code and the
  vectors. The EasyFlash starts in Ultimax mode with that page at `$FF00`.
  The boot code puts a stub on the stack page; the stub switches to 16K
  mode, lets the KERNAL set the machine up (as the EasyFlash's own start-up
  code does) and copies the program from `$A000` to `$1000`.
- **ROML, banks 0-7.** The pattern: byte (bank b, page p, offset y) =
  `T[y] ^ (p + 32 b)`, where `T` is 256 shuffled bytes (`table.inc`).
- **ROMH, banks 1-7.** Empty.

On a C128 in C64 mode the program sets the VDC's registers as the C128
KERNAL does (C64 mode leaves them unset) and loads the character ROM into
it, as STARWAKE's C64-mode build does. On a C64 (`$D030` reads `$FF`) it
skips the 2 MHz and VDC parts.

| File | What |
|---|---|
| `skbench.s` | the program and the boot code |
| `skbench.cfg` | ld65: the program at `$1000`, the boot page at `$FF00` |
| `mkcrt.py` | `table.inc` (the pattern's bytes) and `skbench.crt` |
| `build.sh` | builds it all (cc65, Python 3, VICE's `cartconv` to list the result) |
