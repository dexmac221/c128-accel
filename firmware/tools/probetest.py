#!/usr/bin/env python3
"""
probetest.py - SKGAME's probe (rom/probe.s) on an emulated C64 (py65, the
C64 KERNAL from VICE): the probe as an 8K cartridge at $8000, the reset
through the KERNAL to it, and what it writes to $DE02 for the Pi. $D030 as
a C64's (always $FF) or a C128's (bits 0 and 1 kept, the rest read 1; $FC
after a reset, or $FF with both bits set).

  probetest.py build/probe.bin
"""
import sys

KERNAL = "/usr/share/vice/C64/kernal-901227-03.bin"


class Machine:
    def __init__( self, probe, kernal, d030 ):
        self.ram = bytearray( 65536 )
        self.rom = bytearray( probe ) + bytearray( [ 0xFF ] * ( 0x2000 - len( probe ) ) )
        self.kernal = kernal
        self.d030 = d030        # None: a C64; else the C128's two bits
        self.marks = []

    def __getitem__( self, a ):
        if 0x8000 <= a < 0xA000:
            return self.rom[ a - 0x8000 ]
        if a >= 0xE000:
            return self.kernal[ a - 0xE000 ]
        if a == 0xD030:
            return 0xFF if self.d030 is None else ( 0xFC | self.d030 )
        if a == 0xD012:
            return 0
        return self.ram[ a ]

    def __setitem__( self, a, v ):
        if a == 0xD030 and self.d030 is not None:
            self.d030 = v & 3
        if a == 0xDE02:
            self.marks.append( v )
        self.ram[ a ] = v & 255

    def __len__( self ):
        return 65536


def run( probe, kernal, d030 ):
    from py65.devices.mpu6502 import MPU
    m = Machine( probe, kernal, d030 )
    cpu = MPU( memory=m )
    cpu.pc = kernal[ 0x1FFC ] | ( kernal[ 0x1FFD ] << 8 )
    for _ in range( 100000 ):
        cpu.step()
        if m.marks:
            break
    return m


def main():
    probe = open( sys.argv[ 1 ], "rb" ).read()
    kernal = open( KERNAL, "rb" ).read()
    ok = True
    for name, d030, want in ( ( "a C64", None, [ 0x40 ] ),
                              ( "a C128 ($D030 = $FC)", 0, [ 0x80 ] ),
                              ( "a C128 at 2 MHz ($D030 = $FD)", 1, [ 0x80 ] ),
                              ( "a C128, both bits set ($FF)", 3, [ 0x80 ] ) ):
        m = run( probe, kernal, d030 )
        good = m.marks == want
        ok &= good
        print( "probe, %-30s $DE02 <- %-10s %s" % ( name, " ".join( "$%02X" % v for v in m.marks ) or "nothing",
            "ok" if good else "WRONG (want %s)" % " ".join( "$%02X" % v for v in want ) ) )
    print( "probetest:", "all as expected" if ok else "FAILED" )
    sys.exit( 0 if ok else 1 )


if __name__ == "__main__":
    main()
