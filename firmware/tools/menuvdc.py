#!/usr/bin/env python3
"""
menuvdc.py - the Sidekick64's own menu on a C128's 80-column screen as well

The Sidekick64's menu (kernel_sk64.img on the Pi, SD:C64/menu.bin on the
C64's side) can show itself on a C128's VDC as well as on the VIC: the key
"arrow up" cycles VIC, VIC + VDC, VDC (Sidekick64's README, "Sidekick128 for
C128"; SKIN_ENABLE_VDC_OUTPUT 1 in SD:C64/sidekick64.cfg). It always starts
on the VIC alone, which a C128 with only its 80-column output on a monitor
never shows: SKGAME's choice 4 left that screen black.

The patch puts one "arrow up" in the keyboard buffer when the menu starts in
a C128 (with the VDC output enabled) for the first time after the Pi has
booted; the Pi's own code (kernel_menu.cpp, unchanged) then turns VIC + VDC
on, as if the key had been pressed. In a C64 nothing changes: the code is
only reached when the Pi has found a C128. Pressing the key again goes on as
before (VDC alone, then VIC alone).

On menu.bin of Sidekick64 0.51d (20224 bytes, md5 2d5735c8...):
  $84A7  lda $9FE1        the Pi's flag: a C128, VDC output enabled
         bne / jmp $84B5
         jsr $80F0        initVDCOutput
  $84B2  jsr $8200        copyCharsetVDC        -> jsr $9780
  $9780  (zeros: past the end of the menu's code, ROML space the Pi never writes)
         jsr $8200        as before
         lda $9FF6        the Pi's "first menu after boot" (1 until the first screen)
         beq +
         lda #$5E         arrow up
         sta $0277        the keyboard buffer
         lda #$01
         sta $C6          one key in it
       + rts
The menu's main loop sends that key to the Pi on its first pass.

  menuvdc.py make ORIG OUT       the patched menu.bin from the original
  menuvdc.py test ORIG PATCHED   the menu's start-up in an emulated C64 and C128
                                 (py65, the C64 KERNAL from VICE) with a stand-in
                                 for the Pi: the keys the menu sends it

Derived from Sidekick64's menu (Copyright (c) 2019-2022 Carsten Dachsbacher
<frenetic@dachsbacher.de>, GNU General Public License version 3), and so
under the same licence.
"""
import hashlib
import sys

ORIG_MD5 = "2d5735c8985d0af65d99ed07e599ca94"
ORIG_SIZE = 20224
SITE = 0x84A7
SITE_BYTES = bytes([0xAD, 0xE1, 0x9F, 0xD0, 0x03, 0x4C, 0xB5, 0x84,
                    0x20, 0xF0, 0x80, 0x20, 0x00, 0x82])
CALL = 0x84B2                   # jsr $8200 -> jsr STUB
STUB = 0x9780
KEY_UP = 0x5E
STUB_CODE = bytes([
    0x20, 0x00, 0x82,           # jsr $8200     copyCharsetVDC, as before
    0xAD, 0xF6, 0x9F,           # lda $9FF6     first menu after the Pi's boot?
    0xF0, 0x09,                 # beq done
    0xA9, KEY_UP,               # lda #$5E      arrow up
    0x8D, 0x77, 0x02,           # sta $0277     the keyboard buffer
    0xA9, 0x01,                 # lda #1
    0x85, 0xC6,                 # sta $C6       one key in it
    0x60,                       # done: rts
])
KERNAL = "/usr/share/vice/C64/kernal-901227-03.bin"


def off( addr ):
    return addr - 0x8000


def make( orig ):
    data = bytearray( orig )
    md5 = hashlib.md5( data ).hexdigest()
    if len( data ) != ORIG_SIZE or md5 != ORIG_MD5:
        sys.exit( "not the menu.bin this patch is for: %d bytes, md5 %s" % ( len( data ), md5 ) )
    if data[ off( SITE ):off( SITE ) + len( SITE_BYTES ) ] != SITE_BYTES:
        sys.exit( "the code at $%04X is not as expected" % SITE )
    # the stub's space: zeros up to $9BFF (the Pi writes its tables from $9C00)
    if any( data[ off( STUB ) - 8:0x1C00 ] ):
        sys.exit( "$%04X-$9BFF is not free" % ( STUB - 8 ) )
    data[ off( CALL ) + 1 ] = STUB & 255
    data[ off( CALL ) + 2 ] = STUB >> 8
    data[ off( STUB ):off( STUB ) + len( STUB_CODE ) ] = STUB_CODE
    return bytes( data )


# ---------------------------------------------------------------------------
# the test: a C64 (or a C128 in C64 mode) with the menu as a 16K cartridge,
# and a stand-in for the Pi as kernel_menu.cpp answers: $9D00+x data, $9E00+c
# command c (1: a key, an NMI when done; 2: the charset, an NMI; 11: the C128
# detection, $9FE1 = 1 for a C128), $9FF6 "first menu after boot" (cleared by
# key 2, the first screen), $9FE1 the VDC flag. The speed code at $A000 is
# an RTS.

class Machine:
    def __init__( self, cart, kernal, c128, first ):
        self.ram = bytearray( 65536 )
        self.cart = bytearray( cart[ :0x2000 ] ) + bytearray( [ 0x60 ] * 0x2000 )
        self.cart[ 0x1FE0 ] = 0xFF
        # (not the first menu: the Pi found the C128 in an earlier one)
        self.cart[ 0x1FE1 ] = 1 if ( c128 and not first ) else 0
        self.kernal = kernal
        self.c128 = c128
        self.firstMenu = 1 if first else 0
        self.data = 0
        self.keys = []          # what the menu sent as keys (command 1)
        self.nmi = False
        self.vdcWrites = 0
        self.cycles = lambda: 0

    def raster( self ):
        return ( self.cycles() // 63 ) % 312

    def __getitem__( self, a ):
        if 0x8000 <= a < 0xC000:
            o = a - 0x8000
            if 0x1D00 <= o < 0x1E00:
                self.data = o & 255
            elif 0x1E00 <= o < 0x1F00:
                cmd = o & 255
                if cmd == 1:
                    self.keys.append( self.data )
                    if self.data == 2:
                        self.firstMenu = 0
                    self.nmi = True
                    return 128
                if cmd == 2:
                    self.nmi = True
                elif cmd == 11:
                    if self.data:
                        self.cart[ 0x1FE1 ] = 1
                return 0
            elif o == 0x1FF6:
                return self.firstMenu
            return self.cart[ o ]
        if a >= 0xE000:
            return self.kernal[ a - 0xE000 ]
        if 0xD000 <= a < 0xE000:
            if a == 0xD012:
                return self.raster() & 255
            if a == 0xD011:
                return ( self.ram[ a ] & 0x7F ) | ( 0x80 if self.raster() > 255 else 0 )
            if a == 0xD019:
                return 0x01
            if a == 0xD030:
                return 0xFC if self.c128 else 0xFF
            if a == 0xD600:
                return 0x80             # the VDC: ready
            if a in ( 0xDC00, 0xDC01 ):
                return 0xFF             # no key, no joystick
        return self.ram[ a ]

    def __setitem__( self, a, v ):
        if a in ( 0xD600, 0xD601 ):
            self.vdcWrites += 1
        self.ram[ a ] = v & 255

    def __len__( self ):
        return 65536


def run( cart, kernal, c128, first, sends=6, limit=60_000_000 ):
    from py65.devices.mpu6502 import MPU
    m = Machine( cart, kernal, c128, first )
    cpu = MPU( memory=m )
    m.cycles = lambda: cpu.processorCycles
    cpu.pc = kernal[ 0x1FFC ] | ( kernal[ 0x1FFD ] << 8 )
    while len( m.keys ) < sends and cpu.processorCycles < limit:
        cpu.step()
        if m.nmi:
            m.nmi = False
            cpu.nmi()
    return m


def test( orig, patched ):
    kernal = open( KERNAL, "rb" ).read()
    ok = True
    cases = [
        ( "patched, a C128, the first menu", patched, True, True, [ 2, KEY_UP, 0, 0, 0, 0 ] ),
        ( "patched, a C64", patched, False, True, [ 2, 0, 0, 0, 0, 0 ] ),
        ( "patched, a C128, a later menu", patched, True, False, [ 2, 0, 0, 0, 0, 0 ] ),
        ( "original, a C128, the first menu", orig, True, True, [ 2, 0, 0, 0, 0, 0 ] ),
    ]
    for name, cart, c128, first, want in cases:
        m = run( cart, kernal, c128, first )
        good = m.keys == want and ( m.vdcWrites > 1000 ) == c128
        ok &= good
        print( "%-36s keys sent %-26s VDC writes %5d  %s" % ( name, m.keys, m.vdcWrites,
            "ok" if good else "WRONG (want %s)" % want ) )
    print( "menuvdc test:", "all as expected" if ok else "FAILED" )
    return ok


if __name__ == "__main__":
    if len( sys.argv ) == 4 and sys.argv[ 1 ] == "make":
        out = make( open( sys.argv[ 2 ], "rb" ).read() )
        open( sys.argv[ 3 ], "wb" ).write( out )
        print( "%s: %d bytes, md5 %s" % ( sys.argv[ 3 ], len( out ), hashlib.md5( out ).hexdigest() ) )
    elif len( sys.argv ) == 4 and sys.argv[ 1 ] == "test":
        sys.exit( 0 if test( open( sys.argv[ 2 ], "rb" ).read(), open( sys.argv[ 3 ], "rb" ).read() ) else 1 )
    else:
        sys.exit( __doc__ )
