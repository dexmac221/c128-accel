/*
 kernel_stream.cpp

 SKSTREAM - the accelerator's first test on a Sidekick64 in a C128.

 The Raspberry Pi plays back a recorded STARWAKE flight (made by
 tools/record.py from skaccel's Pi firmware in Python) as the stream that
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
 After the last frame it goes on from LOOP_FRAME (the recording's last
 frame takes the screen back to the picture after frame 0).

 GAME and EXROM stay inactive, so the C128 starts in its own mode.
 Accesses are served in both halves of the 1 MHz clock, as the Sidekick's
 EasyFlash and C128 kernels do for the C128's 2 MHz mode.

 Private test firmware. It is derived from Sidekick64's kernel_georam and
 kernel_cart128 (Sidekick64, Copyright (c) 2019-2022 Carsten Dachsbacher
 <frenetic@dachsbacher.de>), which are under the GNU General Public License
 version 3, and so is this file.
*/
#include "kernel_stream.h"
#include "skstream_data.h"      // made by tools/mkheaders.py: STREAM, FRAME_OFS, NFRAMES, LOOP_FRAME, ROM

// let them blink
#define LED

#pragma pack(push)
#pragma pack(1)
typedef struct
{
	u32 pos, end;               // the stream: the next byte, the end of the frame
	s32 frame;                  // the frame being sent, -1 before the first
	u32 frames;                 // frames asked for since the start
	u8  joy, keys;
	u64 c128CycleCount;
	u32 resetCounter;
	u8  padding[ 8 ];
} __attribute__((packed)) SKSTATE;
#pragma pack(pop)

volatile static SKSTATE sk AAA;

__attribute__( ( always_inline ) ) inline void nextFrame()
{
	s32 f = sk.frame + 1;
	if ( f >= NFRAMES )
		f = LOOP_FRAME;
	sk.frame = f;
	sk.pos = FRAME_OFS[ f ];
	sk.end = FRAME_OFS[ f + 1 ];
	sk.frames ++;
}

__attribute__( ( always_inline ) ) inline u32 io2Read( u32 a )
{
	if ( a == 0 )
	{
		u32 p = sk.pos;
		if ( p < sk.end )
		{
			sk.pos = p + 1;
			return STREAM[ p ];
		}
		return 0;
	}
	if ( a == 1 ) return 1;
	if ( a == 2 ) return 'S';
	if ( a == 3 ) return 'K';
	if ( a == 4 ) return 1;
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
	}
}

void CKernelStream::Run( void )
{
	// the C128's timing values (as the menu sets them when it finds a C128)
	modeC128 = 1;
	setDefaultTimings( AUTO_TIMING_RPI3PLUS_C64C128 );

	// control lines: GAME, EXROM, NMI, DMA inactive; the latch
	initLatch();
	SETCLR_GPIO( bNMI | bDMA | bEXROM | bGAME, 0 );
	latchSetClearImm( LATCH_RESET, LATCH_LED_ALL | LATCH_ENABLE_KERNAL );

	sk.frame = -1;
	sk.pos = sk.end = 0;
	sk.frames = 0;
	sk.joy = sk.keys = 0;
	sk.c128CycleCount = sk.resetCounter = 0;

	DisableIRQs();

	// the ROM, the handler and the stream's start in the caches
	SyncDataAndInstructionCache();
	CACHE_PRELOAD_DATA_CACHE( &ROM[ 0 ], 32768, CACHE_PRELOADL2KEEP )
	CACHE_PRELOAD_DATA_CACHE( &STREAM[ 0 ], 8192, CACHE_PRELOADL2KEEP )
	CACHE_PRELOAD_INSTRUCTION_CACHE( (void*)&CKernelStream::FIQHandler, 2536 );
	FORCE_READ_LINEAR32a( ROM, 32768, 32768 * 4 );
	FORCE_READ_LINEAR32( (void*)&CKernelStream::FIQHandler, 2536 );

	// a FIQ on both edges of the clock: the C128's 2 MHz accesses fall in both halves
	m_InputPin.ConnectInterrupt( FIQ_HANDLER, FIQ_PARENT );
	m_InputPin.EnableInterrupt( GPIOInterruptOnRisingEdge );
	m_InputPin.EnableInterrupt2( GPIOInterruptOnFallingEdge );

	while ( true )
	{
		asm volatile ( "wfi" );
	}

	// and we'll never reach this...
	m_InputPin.DisableInterrupt();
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
				D = io2Read( GET_IO12_ADDRESS );
				WRITE_D0to7_TO_BUS_VIC( D )
			} else
			if ( ROML_OR_ROMH_ACCESS )
			{
				u32 a = GET_ADDRESS0to13;
				if ( ROMH_ACCESS ) a += 16384;
				WRITE_D0to7_TO_BUS_VIC( ROM[ a ] )
			}
		}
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
			#ifdef LED
			LED_ON( 0 )
			#endif
		} else
		if ( ROML_OR_ROMH_ACCESS )
		{
			u32 a = GET_ADDRESS0to13;
			if ( ROMH_ACCESS ) a += 16384;
			WRITE_D0to7_TO_BUS( ROM[ a ] )
			#ifdef LED
			LED_ON( 2 )
			#endif
		}
	} else
	if ( IO1_ACCESS )
	{
		READ_D0to7_FROM_BUS( D )
		io1Write( GET_IO12_ADDRESS, D );
		#ifdef LED
		LED_ON( 1 )
		#endif
	}

	// a reset: the next frame asked for is the first again (the whole screen)
	if ( sk.resetCounter > 3 )
	{
		sk.frame = -1;
		sk.pos = sk.end = 0;
	}

	#ifdef LED
	CLEAR_LEDS_EVERY_8K_CYCLES
	#endif

	OUTPUT_LATCH_AND_FINISH_BUS_HANDLING
}

int main()
{
	CKernelStream kernel;
	if ( kernel.Initialize() )
		kernel.Run();

	halt();
	return EXIT_HALT;
}
