"""The Raspberry Pi's side of the accelerator, for STARWAKE: what its
firmware would do, in Python.

Each frame it runs the game (STARWAKE's ref.py, which computes the same
frames as the 6502 program, byte for byte), compares the view with what
the VDC holds, and turns the difference into a stream of commands that the
C128 reads one byte at a time from $DF00 and copies to the VDC
(client.s). The C128 does no game work at all: it only moves bytes.

The stream:
  $00          end of the frame
  $01-$7F n    n bytes follow, written at the VDC's address (which runs on)
  $80-$FB c    a block fill of c - $7E bytes (2-125); the value follows
  $FC          wait for the start of the next vertical blank
  $FD lo       set the low byte of the VDC's address (the high one stays)
  $FE hi lo    set the VDC's address
  $FF reg val  write a VDC register

What it chooses, for a VDC that is busy for a fixed time after each access
(vdctime.py): setting the address is two accesses, or one when its high
byte stays; a gap of unchanged bytes within a row is sent again when that
costs no more accesses than jumping over it; three equal bytes or more are
a block fill (two accesses).

The C128 tells the Pi its joystick at $DE00 and its keys at $DE01; the
write to $DE01 asks for the next frame. With pilot=True the Pi flies
STARWAKE's test pilot (ref.aim, as in tests.py's fight) instead.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
import swpath                           # noqa: E402,F401 (STARWAKE on the path)

import gen                              # noqa: E402
import ref                              # noqa: E402

VW, VH = gen.VIEWW, gen.VIEWH
SCREEN = 16000                          # the bitmap: 80 bytes x 200 rows
R24 = 0x20                              # the KERNAL's R24 (fill, not copy)


def view_addr(r, c=0):
    return (gen.VIEWY + r) * 80 + gen.VIEWX + c


FONT = gen.rom_font()
FIELD = {f[0]: f[1:] for f in gen.FIELDS}       # name: (column, pixel row, characters)
BAR = {b[0]: b[1:] for b in gen.BARS}           # name: (column, pixel row, bytes)


def panel_bytes(sc, fps=None, nbytes=None):
    """The panel's fields and bars as STARWAKE draws them ({address: byte}):
    the ship's speed, energy, kills, state and bars, and on the system's
    side the frames a second, the bytes changed a frame and the mode."""
    out = {}

    def field(name, text):
        col, row, w = FIELD[name]
        text = text.rjust(w)[:w]
        for i, ch in enumerate(text):
            g = FONT[gen.scr(ch) * 8:gen.scr(ch) * 8 + 8]
            for r in range(8):
                out[(row + r) * 80 + col + i] = g[r]

    def bar(name, length):
        col, row, nb = BAR[name]
        for c in range(nb):
            k = max(0, min(8, length - 8 * c))
            for r in range(4):
                out[(row + r) * 80 + col + c] = (0xFF00 >> k) & 0xFF

    field("SPEED", str(sc.speed))
    field("ENERGY", str(sc.energy))
    field("KILLS", str(sc.kills))
    field("STATUS", "WRECKED" if sc.dead else "")
    field("FPS", "" if fps is None else str(fps))
    for name in ("DRAW", "DIFF", "SEND", "WAIT"):
        field(name, "")
    field("BYTES", "" if nbytes is None else str(nbytes))
    field("MODE", "PI".ljust(5))
    field("CULL", "ON ")
    bar("SPEEDBAR", sc.speed * 4)
    bar("ENERGYBAR", sc.energy)
    return out


class StarwakePi:
    def __init__(self, pilot=True, max_lit=127, bridge=2, min_fill=3):
        self.sc = ref.Scene()
        self.pilot = pilot
        self.max_lit, self.bridge, self.min_fill = max_lit, bridge, min_fill
        self.shadow = bytearray(0x4000)     # the VDC's memory, as the Pi knows it
        self.known = False                  # nothing known before the first frame
        self.addr = None                    # the VDC's address after the last write
        self.stream, self.pos = b"", 0
        self.joy = self.keys = 0
        self.frame_no = -1
        self.view = None                    # the last frame's view (ref's bytes)
        self.flash = False
        self.stats = []                     # a dict a frame
        self.clock = None                   # the C128's cycle count (sidekick.py sets it)
        self.fps, self.sec, self.nsec = None, 0, 0
        self.nbytes = None

    def tick(self):
        """Frames a second, counted over each second of the C128's clock."""
        self.nsec += 1
        if self.clock:
            s = self.clock() // 2_000_000
            if s != self.sec:
                self.fps, self.sec, self.nsec = self.nsec, s, 0
        if self.stats:
            k = self.stats[-50:]
            self.nbytes = sum(x["changed"] for x in k) // len(k) if self.known else None

    # --- the cartridge port ------------------------------------------------
    def io_read(self, a):
        if a == 0xDF00:
            if self.pos < len(self.stream):
                b = self.stream[self.pos]
                self.pos += 1
                return b
            return 0                        # (past the end: "end of frame")
        return 0xFF

    def io_write(self, a, v):
        if a == 0xDE00:
            self.joy = v
        elif a == 0xDE01:
            self.keys = v
            self.next_frame()

    # --- a frame -----------------------------------------------------------
    def next_frame(self):
        sc = self.sc
        if self.pilot:
            joy = ref.FIRE if sc.dead else ref.aim(sc)
            keys = ref.KEY_Z if sc.speed > 4 else 0
        else:
            joy, keys = self.joy, self.keys
        energy = sc.energy
        self.view = sc.frame(joy, keys)
        self.frame_no += 1
        self.tick()
        want = panel_bytes(sc, self.fps, self.nbytes)
        for r in range(VH):
            base = view_addr(r)
            for c in range(VW):
                want[base + c] = self.view[r * VW + c]
        out = bytearray()
        if not self.known:                  # the first frame: all the screen
            panel = gen.decor_bytes()
            full = {a: panel[a] for a in range(SCREEN)}
            full.update(want)
            want = full
            out += bytes((0xFF, 24, R24))
        flash = sc.energy < energy          # a hit: the screen reversed a frame
        if flash != self.flash:
            out += bytes((0xFF, 24, R24 | (0x40 if flash else 0)))
            self.flash = flash
        st = self.encode(want, out)
        out.append(0)
        self.known = True
        self.stream, self.pos = bytes(out), 0
        st["stream"] = len(out)
        self.stats.append(st)

    def encode(self, want, out):
        """The commands that make the VDC hold want ({address: byte}), from
        what it holds now (self.shadow), appended to out."""
        self.addr = None                    # a frame starts by setting the address in full
        if self.known:
            changed = sorted(a for a, b in want.items() if self.shadow[a] != b)
        else:
            changed = sorted(want)
        st = dict(changed=len(changed), addr=0, addr_lo=0, fills=0, fill_bytes=0, lit=0, sent=0)
        # spans: changed bytes, with a gap sent again when that is no dearer
        # than a jump (one access if the address's high byte stays, else two)
        spans, i = [], 0
        while i < len(changed):
            j = i
            while j + 1 < len(changed):
                a, b = changed[j] + 1, changed[j + 1]
                jump = 1 if a >> 8 == b >> 8 else 2
                if b - a > min(jump, self.bridge) or not all(x in want for x in range(a, b)):
                    break
                j += 1
            spans.append((changed[i], changed[j]))
            i = j + 1
        for lo, hi in spans:
            if self.addr != lo:
                if self.addr is not None and self.addr >> 8 == lo >> 8:
                    out += bytes((0xFD, lo & 255))
                    st["addr_lo"] += 1
                else:
                    out += bytes((0xFE, lo >> 8, lo & 255))
                    st["addr"] += 1
            data = [want[a] for a in range(lo, hi + 1)]
            k = 0
            lit = []
            while k < len(data):
                run = 1
                while k + run < len(data) and data[k + run] == data[k] and run < 125:
                    run += 1
                if run >= self.min_fill:
                    self._lit(out, lit, st)
                    lit = []
                    out += bytes((0x7E + run, data[k]))
                    st["fills"] += 1
                    st["fill_bytes"] += run
                    k += run
                else:
                    lit.append(data[k])
                    if len(lit) == self.max_lit:
                        self._lit(out, lit, st)
                        lit = []
                    k += 1
            self._lit(out, lit, st)
            for a in range(lo, hi + 1):
                self.shadow[a] = want[a]
            st["sent"] += hi + 1 - lo
            self.addr = hi + 1
        return st

    @staticmethod
    def _lit(out, lit, st):
        if lit:
            out.append(len(lit))
            out += bytes(lit)
            st["lit"] += len(lit)


class SmoothPi(StarwakePi):
    """The same game at the same speed, drawn more often: the scene advances
    one of STARWAKE's frames every `n` frames sent, and the frames between
    draw it part way from the last state to the new one (positions, axes and
    stars blended; whatever jumps - a ship coming back from ahead, a star
    starting again - is drawn where it is). With n = 6 and a frame every
    PAL frame, the game goes at STARWAKE's 8.3 frames a second, drawn at 50.
    With period (CPU cycles) it steps by the C128's clock instead, so a
    frame that takes two blanks doesn't slow the game down."""

    def __init__(self, n=6, period=None, **kw):
        super().__init__(**kw)
        self.n, self.sub = n, 0
        self.period = period                # if set: a game step every `period` cycles
        self.tnext = None
        self.games = 0
        self.prev = self.cur = None

    def next_frame(self):
        import copy
        sc = self.sc
        if self.period and self.clock:      # by the clock: the same speed if frames are late
            now = self.clock()
            if self.tnext is None:
                self.tnext = now
            step = self.cur is None or now >= self.tnext
            if step:
                self.tlast, self.tnext = self.tnext, self.tnext + self.period
                if now >= self.tnext:       # (far behind: start again from now)
                    self.tlast, self.tnext = now, now + self.period
        else:
            step = self.cur is None or self.sub == self.n
        if step:
            self.sub = 0
            if self.cur is None:                    # the first state, before a step
                self.cur = copy.deepcopy(sc)
            self.prev = self.cur
            joy = ref.FIRE if sc.dead else ref.aim(sc)
            keys = ref.KEY_Z if sc.speed > 4 else 0
            self.energy0 = sc.energy
            sc.frame(joy, keys)                     # (the stars move as they draw)
            self.games += 1
            self.cur = copy.deepcopy(sc)
        self.sub += 1
        if self.period and self.clock:
            t = min(1.0, max(0.0, (self.clock() - self.tlast) / self.period + 1 / self.n))
        else:
            t = self.sub / self.n
        self.view = self.blend(self.prev, self.cur, t)
        self.frame_no += 1
        self.tick()
        want = panel_bytes(self.cur, self.fps, self.nbytes)
        for r in range(VH):
            base = view_addr(r)
            for c in range(VW):
                want[base + c] = self.view[r * VW + c]
        out = bytearray()
        if not self.known:
            panel = gen.decor_bytes()
            full = {a: panel[a] for a in range(SCREEN)}
            full.update(want)
            want = full
            out += bytes((0xFF, 24, R24))
        flash = self.cur.energy < self.energy0 and self.sub <= 2
        if flash != self.flash:
            out += bytes((0xFF, 24, R24 | (0x40 if flash else 0)))
            self.flash = flash
        st = self.encode(want, out)
        out.append(0)
        self.known = True
        self.stream, self.pos = bytes(out), 0
        st["stream"] = len(out)
        self.stats.append(st)

    @staticmethod
    def blend(a, b, t):
        import copy
        mid = copy.copy(b)
        mid.v = []
        for va, vb in zip(a.v, b.v):
            if max(abs(vb[k] - va[k]) for k in range(3)) > 1500:      # it jumped
                mid.v.append(list(vb))
            else:
                mid.v.append([round(x + (y - x) * t) for x, y in zip(va, vb)])
        buf = bytearray(VW * VH)
        for i in range(gen.NOBJ):
            ref.Scene.draw_object(mid, buf, i)
        for sa, sb in zip(a.stars, b.stars):
            if abs(sb[0] - sa[0]) > 400 or abs(sb[1] - sa[1]) > 400:
                st = sb
            else:
                st = [round(sa[0] + (sb[0] - sa[0]) * t), round(sa[1] + (sb[1] - sa[1]) * t)]
            p = b.spos(st)
            if p:
                ref.plot(buf, *p)
        for c, r, bb in gen.CROSS:
            buf[r * VW + c] |= bb
        if b.lasnow and t <= 0.5:
            for ln in gen.LASER:
                ref.line(buf, *ln)
        return buf
