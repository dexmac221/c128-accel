/*
 kernel_stream.cpp

 SKSTREAM - the accelerator's first test on a Sidekick64 in a C128.

 The Raspberry Pi plays back a recorded STARWAKE flight (made by
 tools/mkdata.py from skaccel's Pi firmware in Python) as the stream that
 the C128 client reads from $DF00, one byte at each read. What it tests,
 on the real machine: the cartridge port carrying the stream at the C128's
 2 MHz, the client keeping up, and the VDC drawing at up to 50 frames a
 second. The game itself is not run here yet.

 On the cartridge port:
   ROML/ROMH  a C128 external function ROM (rom/boot.s): at reset the KERNAL
              starts it, and it copies the client to $2000 and runs it
   $DF00 read the next byte of the current frame ($00 past its end)
   $DF01 read 1: a frame is ready
   $DF02-4   "SK" and a version, so a program can tell this firmware is there
   $DE00 write the joystick (kept, not used yet)
   $DE01 write the keys, and "the next frame": the stream jumps to its start,
              so a byte lost or read twice spoils one frame at most
   $DE02 write a marker: how far the boot ROM and the client got (logged)
   $DE03 write the boot ROM's copy check: wrong bytes in the client (logged)
 After the last frame it goes on from LOOP_FRAME (the recording's last
 frame takes the screen back to the picture after frame 0).

 The frames a second: once a second of the C128's clock the Pi counts the
 frames asked for and draws the number into the panel's FPS field (empty
 in the recording), with commands put before the next frame's own (an
 address and the field's bytes for each of its 8 pixel rows).

 The log, SD:SKSTREAM.TXT (appended): a line when the kernel starts, and,
 each time the C128's reset is pressed, what the bus did since the last
 start: ROM reads, stream reads, writes, frames, the markers. While it
 writes, the C128 is kept in reset and the LEDs are on; then it starts
 again. The LEDs: both on = the kernel is getting ready (the C128 in
 reset); while running, LED 0 = stream reads, LED 1 = ROM reads and writes.

 GAME and EXROM stay inactive, so the C128 starts in its own mode.
 ROM reads are served in both halves of the 1 MHz clock, as the Sidekick's
 EasyFlash and C128 kernels do for the C128's 2 MHz mode. A stream read
 can't be served twice: reading moves the stream on. The first log from a
 real C128 at 2 MHz (diag 1) showed $DF00 reads in the other half too, and
 every $DExx write in the CPU's half: the C128 stretches its I/O accesses
 to the CPU's half, and the address is often on the bus already in the
 half before. So a $DF00 read in the other half gets the next byte without
 moving on; if the CPU's half that follows reads $DF00 again, that is the
 same access, served there; if not, it was an access of its own, and the
 stream moves on then. The log counts both cases.

 It is derived from Sidekick64's kernel_georam and
 kernel_cart128 (Sidekick64, Copyright (c) 2019-2022 Carsten Dachsbacher
 <frenetic@dachsbacher.de>), which are under the GNU General Public License
 version 3, and so is this file.
*/
#include "kernel_stream.h"
#include "skstream_data.h"      // made by tools/mkdata.py: STREAM, FRAME_OFS, NFRAMES, LOOP_FRAME, ROM
#include "skstream_cfg.h"       // made by build.sh: SK_MHZ2
#include <circle/string.h>
#include <circle/stdarg.h>

#define SK_VERSION	"SKSTREAM 3 (2026-12-13)"

// the C128's reset held this long (in FIQs, two per microsecond) ends a run
#define RESET_HOLD	20000

// let them blink
#define LED

typedef struct
{
	u32 pos, end;               // the stream: the next byte, the end of the frame
	s32 frame;                  // the frame being sent, -1 before the first
	u32 frames;                 // frames asked for since the start
	u32 joy, keys;
	s32 lastFrame;              // the last frame asked for (a reset doesn't clear it)
	u32 vicPend;                // a $DF00 read seen in the other half, not yet settled
	u32 endReads;               // reads past the end of this frame
	u32 exact;                  // frames read to their end exactly (each byte once)
	u32 io2VicOnly;             // $DF00 reads in the other half alone
	u32 io1wVic;                // $DExx writes seen in the other half (not acted on)
	u32 injState, injPos;       // the FPS commands: 0 none, 1 ready, 2 being read
	u64 c128CycleCount;         // FIQs (two per microsecond)
	u32 resetCounter;
	// what the bus did, for the log
	u32 romCpu, romVic;         // ROM reads, in the CPU's half of the clock and in the other
	u32 io2Cpu, io2Vic;         // $DFxx reads
	u32 io1w, io1r, io2w;       // $DExx writes and reads, $DFxx writes
	u32 nmk;                    // the markers ($DE02-$DEFF writes): address << 8 | value
	u32 mk[ 64 ];
} SKSTATE;

volatile static SKSTATE sk AAA;

// the commands that draw the frames a second (made by the main loop)
#define INJ_MAX ( 8 * ( 4 + FPS_W ) )
static u8 inj[ INJ_MAX ] AAA;
static u32 injLen;

static void drawFps( u32 fps )
{
	u32 t[ FPS_W ];
	for ( u32 i = 0; i < FPS_W; i ++ )
		t[ i ] = 10;                            // a space
	if ( fps > 999 ) fps = 999;
	for ( s32 i = FPS_W - 1; i >= 0; i -- )
	{
		t[ i ] = fps % 10;
		fps /= 10;
		if ( fps == 0 ) break;
	}
	u32 n = 0;
	for ( u32 r = 0; r < 8; r ++ )
	{
		u32 a = ( FPS_ROW + r ) * 80 + FPS_COL;
		inj[ n ++ ] = 0xFE;                     // the address
		inj[ n ++ ] = a >> 8;
		inj[ n ++ ] = a & 255;
		inj[ n ++ ] = FPS_W;                    // FPS_W bytes
		for ( u32 c = 0; c < FPS_W; c ++ )
			inj[ n ++ ] = GLYPH[ t[ c ] ][ r ];
	}
	injLen = n;
}

__attribute__( ( always_inline ) ) inline void nextFrame()
{
	// read exactly: every byte once, its closing $00 (the frame's last byte) too
	if ( sk.frame >= 0 && sk.pos == sk.end && sk.endReads == 0 )
		sk.exact ++;
	sk.endReads = 0;
	if ( sk.injState == 1 )                     // the FPS commands first
	{
		sk.injPos = 0;
		sk.injState = 2;
	}
	s32 f = sk.frame + 1;
	if ( f >= NFRAMES )
		f = LOOP_FRAME;
	sk.frame = f;
	sk.lastFrame = f;
	sk.pos = FRAME_OFS[ f ];
	sk.end = FRAME_OFS[ f + 1 ];
	sk.frames ++;
}

__attribute__( ( always_inline ) ) inline u32 streamPeek()
{
	if ( sk.injState == 2 )
		return inj[ sk.injPos ];
	u32 p = sk.pos;
	return ( p < sk.end ) ? STREAM[ p ] : 0;
}

// the keys the client reads (STARWAKE's): F1, F3, A, Z, -, -, -, SPACE
// (8 column masks for $DC00, then 8 row masks for $DC01)
static const u8 STARWAKE_KEYS[ 16 ] = { 0xFE, 0xFE, 0xFD, 0xFD, 0xFF, 0xFF, 0xFF, 0x7F,
                                        0x10, 0x20, 0x04, 0x10, 0x01, 0x01, 0x01, 0x10 };

__attribute__( ( always_inline ) ) inline u32 io2Read( u32 a )
{
	if ( a == 0 )
	{
		if ( sk.injState == 2 )
		{
			u32 i = sk.injPos;
			u32 d = inj[ i ++ ];
			sk.injPos = i;
			if ( i >= injLen )
				sk.injState = 0;
			return d;
		}
		u32 p = sk.pos;
		if ( p < sk.end )
		{
			sk.pos = p + 1;
			return STREAM[ p ];
		}
		sk.endReads ++;
		return 0;
	}
	if ( a == 1 ) return 1;
	if ( a == 2 ) return 'S';
	if ( a == 3 ) return 'K';
	if ( a == 4 ) return 1;
	if ( a == 5 ) return 0x82;      // the client's set-up: bitmap (R25 $80), mode 2
	if ( a >= 6 && a < 22 ) return STARWAKE_KEYS[ a - 6 ];
	return 0xFF;
}

__attribute__( ( always_inline ) ) inline void io1Write( u32 a, u32 D )
{
	if ( a == 0 )
		sk.joy = D; else
	if ( a == 1 )
	{
		sk.keys = D;
		nextFrame();
	} else
	{
		u32 n = sk.nmk;
		if ( n < 64 )
		{
			sk.mk[ n ] = ( a << 8 ) | D;
			sk.nmk = n + 1;
		}
	}
}

// --- the log ----------------------------------------------------------------

static char logText[ 16384 ];
static u32 logLen = 0, logSaved = 0;

static void logAdd( const char *fmt, ... )
{
	va_list var;
	va_start( var, fmt );
	CString s;
	s.FormatV( fmt, var );
	va_end( var );
	const char *p = s;
	while ( *p && logLen < sizeof( logText ) - 1 )
		logText[ logLen ++ ] = *p ++;
}

// appends what is new in the log to SD:SKSTREAM.TXT; 1 if it went well
static int logSave()
{
	FATFS fs;
	FIL f;
	UINT n = 0;
	int ok = 0;
	if ( f_mount( &fs, "SD:", 1 ) != FR_OK )
		return 0;
	if ( f_open( &f, "SD:SKSTREAM.TXT", FA_WRITE | FA_OPEN_APPEND ) == FR_OK )
	{
		u32 len = logLen - logSaved;
		if ( f_write( &f, &logText[ logSaved ], len, &n ) == FR_OK && n == len )
			ok = 1;
		if ( f_close( &f ) != FR_OK )
			ok = 0;
	}
	f_mount( 0, "SD:", 0 );
	if ( ok )
		logSaved = logLen;
	return ok;
}

static void logRun( u32 run )
{
	u64 us = sk.c128CycleCount / 2;
	logAdd( "run %u: %lu.%03lu s until the reset\r\n", run,
		(unsigned long)( us / 1000000 ), (unsigned long)( ( us / 1000 ) % 1000 ) );
	logAdd( "  ROM reads %u (+%u in the other half)\r\n", sk.romCpu, sk.romVic );
	logAdd( "  stream reads %u; in the other half %u, of which %u alone (an access of their own)\r\n",
		sk.io2Cpu, sk.io2Vic, sk.io2VicOnly );
	logAdd( "  $DExx writes %u (+%u seen in the other half), reads %u  $DFxx writes %u\r\n",
		sk.io1w, sk.io1wVic, sk.io1r, sk.io2w );
	logAdd( "  frames asked %u, read to their end exactly %u, last frame %d\r\n",
		sk.frames, sk.exact, sk.lastFrame );
	logAdd( "  markers:" );
	u32 n = sk.nmk;
	for ( u32 i = 0; i < n; i ++ )
	{
		u32 m = sk.mk[ i ];
		if ( ( m >> 8 ) == 2 )
			logAdd( " %02X", m & 255 ); else
		if ( ( m >> 8 ) == 3 )
			logAdd( " [copy: %u wrong]", m & 255 ); else
			logAdd( " [$DE%02X=%02X]", m >> 8, m & 255 );
	}
	logAdd( n ? "\r\n" : " none\r\n" );
}

// ----------------------------------------------------------------------------

void CKernelStream::Run( void )
{
	// the C128's timing values (as the menu sets them when it finds a C128)
	modeC128 = 1;
	setDefaultTimings( AUTO_TIMING_RPI3PLUS_C64C128 );

	// control lines: GAME, EXROM, NMI, DMA inactive; the C128 kept in reset
	// while we get ready, LED 0 and 1 on
	SETCLR_GPIO( bNMI | bDMA | bEXROM | bGAME, 0 );
	latchSetClearImm( LATCH_LED0 | LATCH_LED1, LATCH_RESET | LATCH_LED2 | LATCH_LED3 | LATCH_ENABLE_KERNAL );

	logAdd( "\r\n=== %s, the client at %s, %u frames\r\n", SK_VERSION, SK_MHZ2 ? "2 MHz" : "1 MHz", NFRAMES );
	logAdd( "kernel started, SD card %s\r\n", sdOK ? "ok" : "not found" );
	if ( sdOK )
		logSave();

	m_InputPin.ConnectInterrupt( FIQ_HANDLER, FIQ_PARENT );

	u32 quiet = 0;
	for ( u32 run = 1; ; run ++ )
	{
		memset( (void*)&sk, 0, sizeof( sk ) );
		sk.frame = -1;

		DisableIRQs();

		// the ROM, the handler and the stream's start in the caches
		SyncDataAndInstructionCache();
		CACHE_PRELOAD_DATA_CACHE( &ROM[ 0 ], 32768, CACHE_PRELOADL2KEEP )
		CACHE_PRELOAD_DATA_CACHE( &STREAM[ 0 ], 8192, CACHE_PRELOADL2KEEP )
		CACHE_PRELOAD_INSTRUCTION_CACHE( (void*)&CKernelStream::FIQHandler, 2536 );
		FORCE_READ_LINEAR32a( ROM, 32768, 32768 * 4 );
		FORCE_READ_LINEAR32( (void*)&CKernelStream::FIQHandler, 2536 );

		// a FIQ on both edges of the clock: the C128's 2 MHz accesses fall in both halves
		m_InputPin.EnableInterrupt( GPIOInterruptOnRisingEdge );
		m_InputPin.EnableInterrupt2( GPIOInterruptOnFallingEdge );

		// now the C128 may start
		latchSetClearImm( LATCH_RESET, LATCH_LED_ALL | LATCH_ENABLE_KERNAL );

		// until its reset is pressed; each second of the C128's clock, the
		// frames a second into the panel
		u64 nextSec = 2000000;
		u32 lastFrames = 0, nsec = 0, fmin = 0xFFFFFFFF, fmax = 0, fsum = 0, nsum = 0;
		while ( sk.resetCounter < RESET_HOLD )
		{
			asm volatile ( "wfi" );
			if ( sk.c128CycleCount < nextSec )
				continue;
			nextSec += 2000000;
			u32 f = sk.frames;
			u32 fps = f - lastFrames;
			lastFrames = f;
			if ( ++ nsec > 2 )                  // (the first two: the start, frame 0)
			{
				if ( fps < fmin ) fmin = fps;
				if ( fps > fmax ) fmax = fps;
				fsum += fps;
				nsum ++;
			}
			if ( sk.injState == 0 )
			{
				drawFps( fps );
				asm volatile ( "" ::: "memory" );
				sk.injState = 1;
			}
		}

		m_InputPin.DisableInterrupt2();
		m_InputPin.DisableInterrupt();

		// the C128 kept in reset, LED 0 and 1 on, while the log is written
		latchSetClearImm( LATCH_LED0 | LATCH_LED1, LATCH_RESET | LATCH_LED2 | LATCH_LED3 | LATCH_ENABLE_KERNAL );
		EnableIRQs();

		if ( sk.romCpu == 0 && sk.io2Cpu == 0 && sk.io1w == 0 && sk.c128CycleCount < 2000000 )
		{
			quiet ++;           // nothing happened: the reset is still down
			run --;
			continue;
		}
		if ( quiet )
			logAdd( "(%u short resets with nothing on the bus)\r\n", quiet );
		quiet = 0;
		logRun( run );
		if ( nsum )
			logAdd( "  frames a second (from the third second on, %u s): %u to %u, %u.%u on average\r\n",
				nsum, fmin, fmax, fsum / nsum, ( fsum * 10 / nsum ) % 10 );
		if ( sdOK )
			logSave();
	}
}

void CKernelStream::FIQHandler( void *pParam )
{
	register u32 D;

	// after this we have some time, until the signals are valid and the multiplexers have switched
	START_AND_READ_ADDR0to7_RW_RESET_CS

	// the stream's next bytes into the cache
	CACHE_PRELOADL1STRM( &STREAM[ sk.pos + 64 ] );

	UPDATE_COUNTERS_MIN( sk.c128CycleCount, sk.resetCounter )

	if ( VIC_HALF_CYCLE )
	{
		WAIT_AND_READ_ADDR8to12_ROMLH_IO12_BA

		if ( CPU_READS_FROM_BUS )
		{
			if ( IO2_ACCESS )
			{
				u32 a = GET_IO12_ADDRESS;
				if ( a == 0 )
				{
					// the next byte, without moving on (see the top of the file)
					D = streamPeek();
					sk.vicPend = 1;
				} else
					D = io2Read( a );
				WRITE_D0to7_TO_BUS_VIC( D )
				sk.io2Vic ++;
			} else
			if ( ROML_OR_ROMH_ACCESS )
			{
				u32 a = GET_ADDRESS0to13;
				if ( ROMH_ACCESS ) a += 16384;
				WRITE_D0to7_TO_BUS_VIC( ROM[ a ] )
				sk.romVic ++;
			}
		} else
		if ( IO1_ACCESS )
			sk.io1wVic ++;
		FINISH_BUS_HANDLING
		return;
	}

	WAIT_AND_READ_ADDR8to12_ROMLH_IO12_BA

	if ( CPU_READS_FROM_BUS )
	{
		if ( IO2_ACCESS )
		{
			D = io2Read( GET_IO12_ADDRESS );
			WRITE_D0to7_TO_BUS( D )
			sk.vicPend = 0;
			sk.io2Cpu ++;
			#ifdef LED
			LED_ON( 0 )
			#endif
		} else
		if ( ROML_OR_ROMH_ACCESS )
		{
			u32 a = GET_ADDRESS0to13;
			if ( ROMH_ACCESS ) a += 16384;
			WRITE_D0to7_TO_BUS( ROM[ a ] )
			sk.romCpu ++;
			#ifdef LED
			LED_ON( 1 )
			#endif
		} else
		if ( IO1_ACCESS )
			sk.io1r ++;
	} else
	if ( IO1_ACCESS )
	{
		READ_D0to7_FROM_BUS( D )
		io1Write( GET_IO12_ADDRESS, D );
		sk.io1w ++;
		#ifdef LED
		LED_ON( 1 )
		#endif
	} else
	if ( IO2_ACCESS )
		sk.io2w ++;

	// a $DF00 read in the other half that this half didn't repeat: the CPU took
	// that byte, so the stream moves on now
	if ( sk.vicPend )
	{
		sk.vicPend = 0;
		io2Read( 0 );
		sk.io2VicOnly ++;
	}

	// a reset: the next frame asked for is the first again (the whole screen)
	if ( sk.resetCounter > 3 )
	{
		sk.frame = -1;
		sk.pos = sk.end = 0;
		sk.endReads = 0;
		sk.injState = 0;
	}

	#ifdef LED
	CLEAR_LEDS_EVERY_8K_CYCLES
	#endif

	OUTPUT_LATCH_AND_FINISH_BUS_HANDLING
}

int main()
{
	CKernelStream kernel;

	// before anything else: LED 0 and 1 on (the kernel runs), the C128 in reset.
	// gpioInit() times its pull-up changes with the ARM cycle counter: it must
	// be running first, or gpioInit() waits forever (it did, on the C128).
	initCycleCounter();
	gpioInit();
	initLatch();
	latchSetClearImm( LATCH_LED0 | LATCH_LED1, LATCH_RESET | LATCH_LED2 | LATCH_LED3 | LATCH_ENABLE_KERNAL );

	if ( kernel.Initialize() )
		kernel.Run();

	// it could not start: LED 0 alone, blinking
	for ( u32 i = 0; ; i ++ )
	{
		latchSetClearImm( ( i & 1 ) ? LATCH_LED0 : 0, ( i & 1 ) ? LATCH_LED1 : ( LATCH_LED0 | LATCH_LED1 ) );
		DELAY( 1 << 22 );
	}
	return EXIT_HALT;
}
