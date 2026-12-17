/*
 kernel_game.cpp

 SKGAME - VDC3D, STARWAKE and RINGRUNNER (working title) on a Sidekick64
 in a C128. The Raspberry Pi runs the game (skmaze.cpp:
 VDC3D's rules, a step every 90 ms, the player's moves every frame;
 skgame.cpp: STARWAKE's rules, a step every 120 ms, the frames between
 blended; skrace.cpp: the race, each frame drawn for the field it shows in) and
 turns each frame into the commands that change the VDC's picture; the
 C128 only copies them to the VDC (skaccel/client.s). A menu starts first
 (skmenu.cpp): the three of them or
 the Sidekick64's own kernel (kernel_sk64.img, chain-booted, unchanged); in a
 game the Sidekick's
 button (not its reset) comes back to the menu. In a C64, or a C128 in C64
 mode, nothing reads our ROM; after 3 s the Pi asks which it is: the probe
 (rom/probe.s, an 8K C64 cartridge over the ROM's first bytes, EXROM low)
 tests $D030 as the Sidekick64's own menu does and writes the answer to
 $DE02. A C128 is started again in 128 mode (the menu); a C64, or a C128
 that still reads nothing, gets the Sidekick64's kernel.

 On the cartridge port, as SKSTREAM:
   ROML/ROMH  a C128 external function ROM (rom/boot.s): the KERNAL starts
              it, it copies the client to $2000 and runs it
   $DF00 read the next byte of the current frame ($00 past its end)
   $DF01 read 1; $DF02-4 "SK" and the game (3 VDC3D, 2 STARWAKE); $DF05 the
              client's set-up (VDC3D $40: text with attributes, mode 0, the
              Pi flips screens; STARWAKE $82: the bitmap, mode 2, a frame a
              blank); $DF06-$DF15 the keys the client reads (8 column masks,
              8 row masks)
   $DE00 write the joystick (1 = pressed: up, down, left, right, fire)
   $DE01 write the keys (a bit each, as $DF06-$DF15 list them) and "the
              next frame"
   $DE02 write a marker, $DE03 the boot ROM's copy check (both logged)

 Two stream buffers: the C128 reads one while the Pi builds the next frame
 in the other; a $DE01 write swaps them if the next frame is ready, or
 gives an empty frame (the client asks again at the next blank).

 VDC3D's frames are drawn for the blank they will show at, and held to it:
 a $FC read too early gives $FC again (skmaze.h, MzClock). RINGRUNNER's are
 drawn on the one bitmap, each row after the beam has shown it and before it
 comes round again: the Pi gives each frame its gates, a no-op ($FF $3F $00)
 and a time; the C128 coming to the byte after a gate too early gets the
 gate again (skrace.cpp). The gate tables are not read while the byte is
 being put on the bus: the next gate is loaded after it (gateNext), and
 every FIQ asks the cache for it first (SKGAME 4.2: in 4.1 a gate passed
 read both tables before the byte went out, and a cache miss there may
 have made it late: the race stopped on a real C128 after 10 minutes).

 A $DF00 read in the other half of the clock gets the next byte without
 moving on; if the CPU's half that follows reads $DF00 again it is the
 same access (the C128 stretches I/O at 2 MHz into the CPU's half, with the
 address on the bus in the half before); if not, the stream moves on then.
 (SKSTREAM's logs showed the first case only.)

 The log, SD:SKGAME.TXT (appended): a line when the kernel starts; at each
 reset of the C128, what the run did. The LEDs: both on = getting ready or
 writing the log (the C128 in reset); while running, LED 0 = stream reads,
 LED 1 = ROM reads and writes.

 It is derived from Sidekick64's kernel_georam and
 kernel_cart128 (Sidekick64, Copyright (c) 2019-2022 Carsten Dachsbacher
 <frenetic@dachsbacher.de>), which are under the GNU General Public License
 version 3, and so is this file.
*/
#include "kernel_game.h"
#include "skgame.h"
#include "skgame_rom.h"         // made by game.sh: ROM, the boot ROM with the client
#include "skgame_cfg.h"         // made by game.sh: SK_MHZ2, SK_PILOT, SK_FIRST, SK_TEST_CHAIN, SK_TEST_NOT128
#include "skmaze.h"
#include "skmenu.h"
#include "skrace.h"
#include <circle/string.h>
#include <circle/stdarg.h>
#include <circle/chainboot.h>

#define SK_VERSION	"SKGAME 4.3 (2026-12-17)"

// what the Pi runs: the menu at power-on (skmenu.cpp), then VDC3D (skmaze.cpp)
// or STARWAKE (skgame.cpp); the Sidekick's button (not the reset) comes back
// to the menu: the Pi holds the C128 in reset and lets it start again with the
// other one. The menu's third choice starts the Sidekick64's own kernel.
#define GAME_MAZE   0                   // (the menu's choices: SM_MAZE, SM_STAR, SM_RACE)
#define GAME_STAR   1
#define GAME_RACE   2
#define GAME_MENU   3
// what the client reads for each ($DF04, $DF05): the id, the set-up (R25's
// top bits and the client's mode)
static const u8 GAME_ID[ 4 ] = { 3, 2, 5, 4 };
static const u8 GAME_SETUP[ 4 ] = { MZ_SETUP, 0x82, RC_SETUP, SM_SETUP };     // text with
                                // attributes, mode 0 (the Pi flips screens); the bitmap, mode 2; the
                                // bitmap, mode 0 (the Pi's gates); text, mode 0
static const char *const GAME_NAME[ 4 ] = { "VDC3D", "STARWAKE", "RINGRUNNER", "MENU" };
static int game = SK_FIRST;

// the Sidekick64's own kernel, started from the menu (the official one, unchanged)
#define SIDEKICK_KERNEL "SD:kernel_sk64.img"
#define SIDEKICK_KERNEL_MAX ( 16 * 1024 * 1024 )

// the button held this long (counted in the CPU's half: a microsecond each), after it was up, counts
#define BUTTON_HOLD	100000

// the FIQ handler's bytes preloaded into the instruction cache (it is about
// 2.5 KB: checked after each build, see game.sh)
#define FIQ_PRELOAD	4096

// the C128's reset held this long (in FIQs, two per microsecond) ends a run
#define RESET_HOLD	20000

// let them blink
#define LED

#define SBUF 32768

typedef struct
{
	u32 cur;                    // the buffer being read
	u32 pos, len;               // in it: the next byte, the frame's length
	u32 ready, rlen;            // the other buffer holds the next frame, of rlen bytes
	u32 joy, joyOr, keysOr;     // from the C128 ($DE00, $DE01), ORed until the Pi takes them
	u32 frames, empty;          // frames sent, empty frames sent
	u64 swapAt;                 // when the frame being read was first asked for
	u32 xfer;                   // the C128's time on the last frame (half microseconds)
	u32 vicPend;                // a $DF00 read seen in the other half, not yet settled
	u32 endReads;               // reads past the end of this frame
	u32 exact;                  // frames read to their end exactly (each byte once)
	u32 io2VicOnly;             // $DF00 reads in the other half alone
	u32 io1wVic;                // $DExx writes seen in the other half (not acted on)
	u64 c128CycleCount;         // FIQs (two per microsecond)
	u32 resetCounter;
	u32 romCpu, romVic;
	u32 io2Cpu, io2Vic;
	u32 io1w, io1r, io2w;
	u32 nmk;
	u32 mk[ 64 ];
	u32 buttonUp, buttonHeld;   // the button seen up since the start; held for so many FIQs
	u32 id, setup;              // the game's, for the client
	u8 keys[ 16 ];
	// VDC3D's frames held to their blank (skmaze.h, MzClock): the frame being
	// read has its $FC at fcPos (MZ_NOFC: none), its target blank at fcTarget;
	// the ready one at rfcPos, rTarget
	u32 fcPos, rfcPos;
	u64 fcTarget, rTarget;
	u32 period;                 // the VDC's frame, as the Pi has measured it
	u64 fcAt;                   // when the C128 read this frame's $FC (0: not yet)
	u64 flipAt;                 // when it read the byte after it (a blank began)
	u32 flipN;
	u32 copyCyc, copyBytes, copyN;      // the last frame's copy: time, bytes before its $FC
	u32 holds;                  // $FC read too early, given again (a blank more)
	u32 flipped;                // this frame's flip seen (a gate may follow its $FC)
	// RINGRUNNER's gates in the frame being read: the next one's byte after its
	// no-op (gNext; RC_NOSYNC none), its time, which one, how many
	u32 gNext, gi, ng;
	u64 gAt;
	u32 gHolds;                 // gates given again
	u32 gPass;                  // a gate passed: the next one to load (gateNext)
	u64 firstOff;               // when the first frame not read exactly ended (0: none)
} SKSTATE;

volatile static SKSTATE sk AAA;
static u8 sbuf[ 2 ][ SBUF ] AAA;
static u32 gpos[ 2 ][ RC_MAXGATES ] AAA;    // each buffer's gates (RINGRUNNER)
static u64 gat[ 2 ][ RC_MAXGATES ] AAA;
static u32 gcount[ 2 ];
static MzPi mz AAA;
static RcPi rc AAA;
static SkPi pi AAA;
static SmMenu sm;
static int menuSel = 0;                 // the menu's line to highlight next time
static int menuAuto = 1;                // its automatic start (the first time only)
static char menuNote[ 81 ];             // a line it shows (why a choice failed)

__attribute__( ( always_inline ) ) inline void nextFrame()
{
	if ( sk.len && sk.pos == sk.len && sk.endReads == 0 )
		sk.exact ++;
	else
	if ( sk.len && !sk.firstOff )
		sk.firstOff = sk.c128CycleCount;
	sk.endReads = 0;
	sk.gPass = 0;
	if ( sk.len )
	{
		sk.xfer = (u32)( sk.c128CycleCount - sk.swapAt );
		if ( sk.fcAt )
		{
			sk.copyCyc = (u32)( sk.fcAt - sk.swapAt );
			sk.copyBytes = sk.fcPos;
			sk.copyN ++;
		}
	}
	if ( sk.ready )
	{
		sk.cur ^= 1;
		sk.len = sk.rlen;
		sk.fcPos = sk.rfcPos;
		sk.fcTarget = sk.rTarget;
		sk.ready = 0;
		sk.frames ++;
		sk.swapAt = sk.c128CycleCount;
		u32 ng = gcount[ sk.cur ];
		sk.ng = ng;
		sk.gi = 0;
		sk.gNext = ng ? gpos[ sk.cur ][ 0 ] + 3 : RC_NOSYNC;
		sk.gAt = ng ? gat[ sk.cur ][ 0 ] : 0;
	} else
	{
		sk.len = 0;
		sk.fcPos = MZ_NOFC;
		sk.empty ++;
		sk.ng = 0;
		sk.gNext = RC_NOSYNC;
	}
	sk.fcAt = 0;
	sk.flipped = 0;
	sk.pos = 0;
}

// a gate passed (io2Read): the frame's next one, if any (after the bus is served)
__attribute__( ( always_inline ) ) inline void gateNext()
{
	sk.gPass = 0;
	u32 i = sk.gi + 1;
	sk.gi = i;
	if ( i < sk.ng )
	{
		sk.gNext = gpos[ sk.cur ][ i ] + 3;
		sk.gAt = gat[ sk.cur ][ i ];
	}
}

__attribute__( ( always_inline ) ) inline u32 streamPeek()
{
	u32 p = sk.pos;
	if ( p == sk.gNext && sk.c128CycleCount < sk.gAt ) p -= 3;     // (a gate, too early)
	return p < sk.len ? sbuf[ sk.cur ][ p ] : 0;
}

// the keys the client reads (STARWAKE's): F1, F3, A, Z, -, -, -, SPACE
// (8 column masks for $DC00, then 8 row masks for $DC01)
static const u8 STARWAKE_KEYS[ 16 ] = { 0xFE, 0xFE, 0xFD, 0xFD, 0xFF, 0xFF, 0xFF, 0x7F,
                                        0x10, 0x20, 0x04, 0x10, 0x01, 0x01, 0x01, 0x10 };

__attribute__( ( always_inline ) ) inline u32 io2Read( u32 a )
{
	if ( a == 0 )
	{
		u32 p = sk.pos;
		if ( p < sk.len )
		{
			// after a gate's no-op: too early, the gate again; else on to the next gate
			if ( p == sk.gNext )
			{
				if ( sk.c128CycleCount < sk.gAt )
				{
					p -= 3;
					sk.gHolds ++;
				} else
				{
					// passed: the next gate is loaded once this byte is on the bus
					sk.gNext = RC_NOSYNC;
					sk.gPass = 1;
				}
			}
			if ( p == sk.fcPos )
			{
				// the frame copied: on show at its target blank, not before
				if ( !sk.fcAt ) sk.fcAt = sk.c128CycleCount;
				if ( sk.c128CycleCount + sk.period < sk.fcTarget )
				{
					sk.holds ++;
					return 0xFC;    // wait for a blank once more (the same byte next)
				}
			} else
			if ( p == sk.fcPos + 1 && !sk.flipped )
			{
				sk.flipAt = sk.c128CycleCount;  // a blank began: the flip (once: a
				sk.flipN ++;                    // gate may come next and be read again)
				sk.flipped = 1;
			}
			sk.pos = p + 1;
			return sbuf[ sk.cur ][ p ];
		}
		sk.endReads ++;
		return 0;
	}
	if ( a == 1 ) return 1;
	if ( a == 2 ) return 'S';
	if ( a == 3 ) return 'K';
	if ( a == 4 ) return sk.id;
	if ( a == 5 ) return sk.setup;  // the client's set-up: R25's top bits, its mode
	if ( a >= 6 && a < 22 ) return sk.keys[ a - 6 ];
	return 0xFF;
}

__attribute__( ( always_inline ) ) inline void io1Write( u32 a, u32 D )
{
	if ( a == 0 )
	{
		sk.joy = D;
		sk.joyOr |= D;
	} else
	if ( a == 1 )
	{
		sk.keysOr |= D;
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

// appends what is new in the log to SD:SKGAME.TXT; 1 if it went well
static int logSave()
{
	FATFS fs;
	FIL f;
	UINT n = 0;
	int ok = 0;
	if ( f_mount( &fs, "SD:", 1 ) != FR_OK )
		return 0;
	if ( f_open( &f, "SD:SKGAME.TXT", FA_WRITE | FA_OPEN_APPEND ) == FR_OK )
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

// --- the game, STARWAKE's or VDC3D's -------------------------------------------

// a new game (and what the client will read for it)
static void gameInit( void )
{
	const u8 *keys;
	if ( game == GAME_MAZE )
	{
		mzPiInit( &mz, 0 );
		keys = MZ_KEYS;
	} else
	if ( game == GAME_STAR )
	{
		skPiInit( &pi, SK_PILOT, 0 );
		keys = STARWAKE_KEYS;
	} else
	if ( game == GAME_RACE )
	{
		rcPiInit( &rc, SK_PILOT );
		keys = STARWAKE_KEYS;       // (F1 the bands, SPACE the pause)
	} else
	{
		smInit( &sm, menuSel, menuAuto, menuNote[ 0 ] ? menuNote : 0 );
		keys = SM_KEYS;
	}
	// no gates but a race's own: the tables kept the last race's, and the menu or a
	// game after it took them for its own (held at a stale gate until its old time,
	// given 3 bytes that are no no-op again and again: STARWAKE's first frame never
	// ended on the real C128, 12-16; SKGAME 4.3)
	gcount[ 0 ] = gcount[ 1 ] = 0;
	sk.id = GAME_ID[ game ];
	sk.setup = GAME_SETUP[ game ];
	sk.fcPos = sk.rfcPos = MZ_NOFC;
	sk.period = MZ_FRAME0;
	for ( int i = 0; i < 16; i ++ )
		sk.keys[ i ] = keys[ i ];
}

static u32 gameFrame( u64 now, u8 *out )
{
	if ( game == GAME_MAZE )
		return mzPiFrame( &mz, now, out, SBUF );
	if ( game == GAME_STAR )
		return skPiFrame( &pi, now, out, SBUF );
	if ( game == GAME_RACE )
		return rcPiFrame( &rc, now, out, SBUF );
	return smFrame( &sm, now, out, SBUF );
}

static void gameInput( u32 joy, u32 keys )
{
	if ( game == GAME_MAZE )
		mzPiInput( &mz, joy, keys ); else
	if ( game == GAME_STAR )
		skPiInput( &pi, joy, keys ); else
	if ( game == GAME_RACE )
		rcPiInput( &rc, joy, keys ); else
		smInput( &sm, joy, keys );
}

// the numbers for the panel: frames a second, the Pi's time on a frame, the C128's
static void gameNumbers( s32 fps, s32 buildUs, s32 xferUs )
{
	if ( game == GAME_MAZE )
	{
		mz.fps = fps;
		mz.buildUs = buildUs;
		mz.vdcUs = xferUs;
	} else
	if ( game == GAME_STAR )
		pi.fps = fps; else
	if ( game == GAME_RACE )
		rc.fps = fps;
}

static int gameAuto( void )
{
	return ( game == GAME_STAR && pi.autoPilot ) || ( game == GAME_RACE && rc.autoPilot );
}

// RINGRUNNER's frame just built into buffer b (n bytes): its gates into the
// buffer's table, the place of its $FC (or MZ_NOFC)
static u32 raceBuilt( u32 b, u32 n )
{
	u32 ng = n ? rc.ngates : 0;
	for ( u32 i = 0; i < ng; i ++ )
	{
		gpos[ b ][ i ] = rc.gpos[ i ];
		gat[ b ][ i ] = rc.gat[ i ];
	}
	gcount[ b ] = ng;
	return n && rc.syncPos < n ? rc.syncPos : MZ_NOFC;
}

// what a run did, besides the bus
typedef struct
{
	u32 built, nofit, maxLen, maxBuild, sumBuild;     // frames built; the time in microseconds
	u32 nsec, fmin, fmax, fsum, fsec;                 // frames a second
	u32 zeroSecs, zeroFirst;                          // seconds with no frame (from the third on), the first
	u32 joyFrames, keysSeen, autoFrames;
	u32 flips, late;                                  // VDC3D: flips seen, after their target
	u64 romAt;                                        // the first ROM read (FIQs after the reset; 0: none)
} RUNSTATS;

static MzClock mzc;

// how a run ended
#define END_RESET   0                   // the C128's reset
#define END_BUTTON  1                   // the Sidekick's button: back to the menu
#define END_CHOICE  2                   // a choice in the menu
#define END_NOT128  3                   // no ROM read: no C128 in 128 mode
#define END_PROBE   4                   // the probe's answer (or none)

// a C128 in 128 mode reads our function ROM within a fraction of a second of
// its reset (its KERNAL starts the client from it); a C64, or a C128 in C64
// mode, never does. After this long without a ROM read (in FIQs, two per
// microsecond) the Sidekick64's own menu starts instead.
// (SK_TEST_NOT128: at once, for QEMU, where no FIQ comes)
#if SK_TEST_NOT128
#define NOT_A_C128  0
#else
#define NOT_A_C128  ( 3 * 2000000 )
#endif

// the probe (rom/probe.s) answers within milliseconds of its reset: $80 a
// C128, $40 a C64 (at $DE02, a marker); none after this long (in FIQs)
#define PROBE_WAIT  2000000
#define PROBE_C128  0x80
#define PROBE_C64   0x40

static void logRun( u32 run, const RUNSTATS *r, int ended )
{
	static const char *const HOW[ 4 ] = { "the reset", "the button (back to the menu)", "a choice",
		"no ROM read: a C64, or a C128 in C64 mode" };
	u64 us = sk.c128CycleCount / 2;
	logAdd( "run %u, %s: %lu.%03lu s until %s\r\n", run, GAME_NAME[ game ],
		(unsigned long)( us / 1000000 ), (unsigned long)( ( us / 1000 ) % 1000 ), HOW[ ended ] );
	if ( game == GAME_MENU && ended == END_CHOICE )
		logAdd( "  chosen: %s%s\r\n", sm.choice == SM_SIDEKICK ? "the Sidekick64's menu" :
			GAME_NAME[ sm.choice ], sm.touched ? "" : " (by itself, no input)" );
	logAdd( "  ROM reads %u (+%u in the other half)", sk.romCpu, sk.romVic );
	if ( r->romAt )
		logAdd( ", the first %u ms after the reset", (u32)( r->romAt / 2000 ) );
	logAdd( "\r\n" );
	logAdd( "  stream reads %u; in the other half %u, of which %u alone (an access of their own)\r\n",
		sk.io2Cpu, sk.io2Vic, sk.io2VicOnly );
	logAdd( "  $DExx writes %u (+%u seen in the other half), reads %u  $DFxx writes %u\r\n",
		sk.io1w, sk.io1wVic, sk.io1r, sk.io2w );
	logAdd( "  frames sent %u, read to their end exactly %u; empty frames %u\r\n",
		sk.frames, sk.exact, sk.empty );
	logAdd( "  frames built %u (%u did not fit), at most %u bytes; building took %u us on average, at most %u\r\n",
		r->built, r->nofit, r->maxLen, r->built ? r->sumBuild / r->built : 0, r->maxBuild );
	if ( r->fsec )
		logAdd( "  frames a second (from the third second on, %u s): %u to %u, %u.%u on average\r\n",
			r->fsec, r->fmin, r->fmax, r->fsum / r->fsec, ( r->fsum * 10 / r->fsec ) % 10 );
	if ( r->zeroSecs )
		logAdd( "  seconds with no frame asked for: %u, the first the %u.\r\n", r->zeroSecs, r->zeroFirst );
	if ( sk.firstOff )
		logAdd( "  the first frame not read exactly (cut short or read past its end) ended at %u.%03u s\r\n",
			(u32)( sk.firstOff / 2000000 ), (u32)( sk.firstOff / 2000 % 1000 ) );
	if ( game == GAME_MENU )
		;
	else
	if ( game == GAME_MAZE )
	{
		logAdd( "  the VDC's frame %u.%03u ms; copying %u.%u cycles a byte; flips %u, %u after their target blank; "
			"%u $FC given again\r\n", (u32)( mzc.period / 2000 ), (u32)( ( mzc.period / 2 ) % 1000 ),
			mzc.bytes ? (u32)( mzc.cyc / mzc.bytes ) : 0, mzc.bytes ? (u32)( mzc.cyc * 10 / mzc.bytes % 10 ) : 0,
			r->flips, r->late, sk.holds );
		logAdd( "  game steps %u; frames with the stick moved %u, keys seen %02X\r\n",
			mz.g.ticks, r->joyFrames, r->keysSeen );
		logAdd( "  the game: state %d, health %d, ammo %d, drones left %d, %d s of play, floor %d\r\n",
			mz.g.state, mz.g.health, mz.g.ammo, mz.g.left, mz.g.secs, mz.g.floor );
	} else
	if ( game == GAME_RACE )
	{
		logAdd( "  the VDC's frame %u.%03u ms (blanks seen %u); gates given again %u; frames a field later "
			"(too much for one) %u, still too much %u\r\n", (u32)( rc.period / 2000 ), (u32)( ( rc.period / 2 ) % 1000 ),
			rc.flips, sk.gHolds, rc.retries, rc.lateFrames );
		logAdd( "  game steps %u; frames with the stick moved %u, keys seen %02X, frames driven by the pilot %u\r\n",
			rc.g.steps, r->joyFrames, r->keysSeen, r->autoFrames );
		logAdd( "  the race: state %d, lap %d, place %d, best lap %d ms, bands %s\r\n",
			rc.g.state, rc.g.s[ 0 ].lap, rc.g.place, rc.g.bestLap, rc.bands ? "on" : "off" );
	} else
	{
		logAdd( "  game steps %u; frames with the stick moved %u, keys seen %02X, frames flown by the pilot %u\r\n",
			pi.games, r->joyFrames, r->keysSeen, r->autoFrames );
		logAdd( "  the game: kills %d, energy %d, speed %d%s; view %s\r\n",
			pi.sc.kills, pi.sc.energy, pi.sc.speed, pi.sc.dead ? ", wrecked" : "",
			pi.fill ? "filled" : "wire" );
	}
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

int CKernelGame::Run( void )
{
	// the C128's timing values (as the menu sets them when it finds a C128)
	modeC128 = 1;
	setDefaultTimings( AUTO_TIMING_RPI3PLUS_C64C128 );

	// control lines: GAME, EXROM, NMI, DMA inactive; the C128 kept in reset
	// while we get ready, LED 0 and 1 on
	SETCLR_GPIO( bNMI | bDMA | bEXROM | bGAME, 0 );
	latchSetClearImm( LATCH_LED0 | LATCH_LED1, LATCH_RESET | LATCH_LED2 | LATCH_LED3 | LATCH_ENABLE_KERNAL );

	logAdd( "\r\n=== %s, the client at %s; %s first%s\r\n", SK_VERSION,
		SK_MHZ2 ? "2 MHz" : "1 MHz", GAME_NAME[ game ], SK_PILOT ? "; STARWAKE's test pilot flies" : "" );
	logAdd( "kernel started, SD card %s\r\n", sdOK ? "ok" : "not found" );
	if ( sdOK )
		logSave();

#if SK_TEST_CHAIN
	// (QEMU's test: straight to the Sidekick's own kernel)
	if ( chainBoot() )
		return 1;
#endif

	m_InputPin.ConnectInterrupt( FIQ_HANDLER, FIQ_PARENT );

	u32 quiet = 0;
	int noChain = 0;        // the Sidekick64's kernel could not be read: don't try again
	int probe = 0;          // 1: the next run is the probe's; 2: it ran (it is not run twice)
	int probeSaid = 0;      // its answer: PROBE_C128, PROBE_C64, 0 none
	static u8 romSave[ sizeof( PROBE ) ];
	for ( u32 run = 1; ; run ++ )
	{
		memset( (void*)&sk, 0, sizeof( sk ) );
		RUNSTATS rs;
		memset( &rs, 0, sizeof( rs ) );
		rs.fmin = 0xFFFFFFFF;

		// a new game, and its first frame (the whole screen) ready before the C128 starts
		gameInit();
		mzClockInit( &mzc );
		u32 n = gameFrame( 0, sbuf[ 1 ] );
		u32 lastFc = 0;
		if ( game == GAME_MAZE && mz.fcPos < n )
			sk.rfcPos = lastFc = mz.fcPos;
		if ( game == GAME_RACE ) raceBuilt( 1, n );
		sk.rTarget = 0;
		sk.rlen = n;
		sk.ready = 1;
		rs.built = 1;
		rs.maxLen = n;

		if ( probe == 1 )
		{
			// the probe over the ROM's first bytes, EXROM low: an 8K C64 cartridge
			memcpy( romSave, ROM, sizeof( PROBE ) );
			memcpy( ROM, PROBE, sizeof( PROBE ) );
			SETCLR_GPIO( bNMI | bDMA | bGAME, bEXROM );
		}

		DisableIRQs();

		// the ROM, the handler, the buffers in the caches
		SyncDataAndInstructionCache();
		CACHE_PRELOAD_DATA_CACHE( &ROM[ 0 ], 32768, CACHE_PRELOADL2KEEP )
		CACHE_PRELOAD_DATA_CACHE( &sbuf[ 0 ][ 0 ], 2 * SBUF, CACHE_PRELOADL2KEEP )
		CACHE_PRELOAD_INSTRUCTION_CACHE( (void*)&CKernelGame::FIQHandler, FIQ_PRELOAD );
		FORCE_READ_LINEAR32a( ROM, 32768, 32768 * 4 );
		FORCE_READ_LINEAR32( (void*)&CKernelGame::FIQHandler, FIQ_PRELOAD );

		// a FIQ on both edges of the clock
		m_InputPin.EnableInterrupt( GPIOInterruptOnRisingEdge );
		m_InputPin.EnableInterrupt2( GPIOInterruptOnFallingEdge );

		// now the C128 may start
		latchSetClearImm( LATCH_RESET, LATCH_LED_ALL | LATCH_ENABLE_KERNAL );

		// until its reset is pressed: the next frame whenever the last one was taken
		u64 nextSec = 2000000;
		u32 lastFrames = 0, nsec = 0, lastBuild = 0;
		u32 flipSeen = 0, copySeen = 0;
		u64 shownTarget = 0;    // the target of the frame whose flip comes next
		int ended = END_RESET;
		while ( sk.resetCounter < RESET_HOLD )
		{
			if ( probe == 1 )
			{
				// the probe's answer (a marker), or none in PROBE_WAIT
				if ( sk.nmk || sk.c128CycleCount >= PROBE_WAIT )
				{
					ended = END_PROBE;
					break;
				}
				if ( sk.ready )
					asm volatile ( "wfi" );
				continue;
			}
			// our ROM read yet? If not for NOT_A_C128, this is no C128 in 128 mode
			if ( !rs.romAt )
			{
				if ( sk.romCpu )
					rs.romAt = sk.c128CycleCount | 1;
				else
				if ( sk.c128CycleCount >= NOT_A_C128 && !noChain )
				{
					ended = END_NOT128;
					break;
				}
			}
			if ( sk.buttonHeld >= BUTTON_HOLD && game != GAME_MENU )
			{
				ended = END_BUTTON;     // back to the menu: the C128 is reset below
				break;
			}
			if ( game == GAME_MENU && sm.choice != SM_NONE )
			{
				ended = END_CHOICE;     // the game chosen, or the Sidekick's kernel
				break;
			}
			if ( !sk.ready )
			{
				// what the C128 sent (the FIQ off for these few instructions)
				asm volatile ( "msr daifset, #1" ::: "memory" );
				u32 joy = sk.joyOr, keys = sk.keysOr;
				sk.joyOr = 0;
				sk.keysOr = 0;
				asm volatile ( "msr daifclr, #1" ::: "memory" );
				if ( joy ) rs.joyFrames ++;
				rs.keysSeen |= keys;
				gameInput( joy, keys );

				u64 t0 = sk.c128CycleCount;
				u64 when = t0;
				if ( game == GAME_RACE && sk.flipN != flipSeen )
				{
					flipSeen = sk.flipN;
					rcPiFlip( &rc, sk.flipAt );     // a blank began
				}
				if ( game == GAME_MAZE )
				{
					// the clock: the last flip, the last copy; the blank the new frame
					// will show at (skmaze.h)
					if ( sk.flipN != flipSeen )
					{
						flipSeen = sk.flipN;
						rs.flips ++;
						if ( shownTarget && sk.flipAt > shownTarget + mzc.period / 2 )
							rs.late ++;
						mzClockFlip( &mzc, sk.flipAt );
					}
					if ( sk.copyN != copySeen )
					{
						copySeen = sk.copyN;
						mzClockCopy( &mzc, sk.copyCyc, sk.copyBytes );
					}
					u32 q = sk.fcPos < SBUF ? sk.fcPos : 0;
					shownTarget = q ? sk.fcTarget : 0;
					when = mzClockWhen( &mzc, t0, sk.swapAt, q, shownTarget, lastFc );
					sk.period = (u32)mzc.period;
				}
				n = gameFrame( when, sbuf[ sk.cur ^ 1 ] );
				u32 fcNext = MZ_NOFC;
				if ( game == GAME_MAZE && n && mz.fcPos < n )
					fcNext = lastFc = mz.fcPos;
				if ( game == GAME_RACE )
					fcNext = raceBuilt( sk.cur ^ 1, n );
				u32 took = (u32)( ( sk.c128CycleCount - t0 ) / 2 );
				lastBuild = took;
				rs.built ++;
				rs.sumBuild += took;
				if ( took > rs.maxBuild ) rs.maxBuild = took;
				if ( gameAuto() ) rs.autoFrames ++;
				if ( n == 0 )
					rs.nofit ++;    // (the next one draws the whole screen)
				else
				{
					if ( n > rs.maxLen ) rs.maxLen = n;
					sk.rlen = n;
					sk.rfcPos = fcNext;
					sk.rTarget = fcNext != MZ_NOFC && game == GAME_MAZE ? when : 0;
					asm volatile ( "" ::: "memory" );
					sk.ready = 1;
				}
			}

			if ( sk.c128CycleCount >= nextSec )
			{
				nextSec += 2000000;
				u32 f = sk.frames;
				u32 fps = f - lastFrames;
				lastFrames = f;
				gameNumbers( fps, lastBuild, sk.xfer / 2 );
				if ( ++ nsec > 2 )
				{
					if ( fps == 0 && rs.zeroSecs ++ == 0 ) rs.zeroFirst = nsec;
					if ( fps < rs.fmin ) rs.fmin = fps;
					if ( fps > rs.fmax ) rs.fmax = fps;
					rs.fsum += fps;
					rs.fsec ++;
				}
			}

			if ( sk.ready )
				asm volatile ( "wfi" );
		}

		m_InputPin.DisableInterrupt2();
		m_InputPin.DisableInterrupt();

		// the C128 kept in reset, LED 0 and 1 on, while the log is written
		latchSetClearImm( LATCH_LED0 | LATCH_LED1, LATCH_RESET | LATCH_LED2 | LATCH_LED3 | LATCH_ENABLE_KERNAL );
		EnableIRQs();
		if ( probe == 1 )
		{
			// the boot ROM as it was, EXROM and GAME inactive again
			memcpy( ROM, romSave, sizeof( PROBE ) );
			SETCLR_GPIO( bNMI | bDMA | bEXROM | bGAME, 0 );
		}

		if ( ended == END_RESET && sk.romCpu == 0 && sk.io2Cpu == 0 && sk.io1w == 0 && sk.c128CycleCount < 2000000 )
		{
			quiet ++;           // nothing happened: the reset is still down
			run --;
			continue;
		}
		if ( quiet )
			logAdd( "(%u short resets with nothing on the bus)\r\n", quiet );
		quiet = 0;
		if ( ended == END_PROBE )
		{
			probe = 2;
			probeSaid = 0;
			for ( u32 i = 0; i < sk.nmk; i ++ )
				if ( ( sk.mk[ i ] >> 8 ) == 2 )
					probeSaid = sk.mk[ i ] & 255;
			logAdd( "the probe (an 8K C64 cartridge, $D030): %s, %u ms after the reset; ROM reads %u\r\n",
				probeSaid == PROBE_C128 ? "a C128 (sent to C64 mode by the probe): 128 mode again, the menu" :
				probeSaid == PROBE_C64 ? "a C64" : "no answer", (u32)( sk.c128CycleCount / 2000 ), sk.romCpu );
			if ( sdOK )
				logSave();
			run --;                 // (no run of the games)
			if ( probeSaid == PROBE_C128 )
				continue;           // the C128 started again in 128 mode
			ended = END_NOT128;     // a C64: the Sidekick64's menu (below)
		} else
		{
			logRun( run, &rs, ended );
			if ( ended == END_NOT128 && probe == 0 && !SK_TEST_NOT128 && !noChain )
			{
				// a C64, or a C128 in C64 mode? The probe asks
				probe = 1;
				if ( sdOK )
					logSave();
				continue;
			}
			if ( ended == END_NOT128 && probeSaid == PROBE_C128 )
				logAdd( "a C128 (the probe said so), but it did not read our ROM in 128 mode either\r\n" );
			if ( sdOK )
				logSave();
		}
		if ( ended == END_NOT128 )
		{
			// a C64, or a C128 in C64 mode: the Sidekick64 as it always was
			m_InputPin.DisconnectInterrupt();
			if ( chainBoot() )
				return 1;       // main() returns EXIT_REBOOT: Circle starts it
			m_InputPin.ConnectInterrupt( FIQ_HANDLER, FIQ_PARENT );
			noChain = 1;        // (it would only fail again)
		} else
		if ( ended == END_BUTTON )
		{
			menuSel = game;         // back to the menu, on the game left
			game = GAME_MENU;
		} else
		if ( ended == END_CHOICE )
		{
			menuAuto = 0;           // (the automatic start: only at power-on)
			menuNote[ 0 ] = 0;
			if ( sm.choice == SM_SIDEKICK )
			{
				m_InputPin.DisconnectInterrupt();
				if ( chainBoot() )
					return 1;       // main() returns EXIT_REBOOT: Circle starts it
				m_InputPin.ConnectInterrupt( FIQ_HANDLER, FIQ_PARENT );
				strcpy( menuNote, "THE SIDEKICK64 MENU (KERNEL_SK64.IMG) COULD NOT BE STARTED" );
				menuSel = SM_SIDEKICK;
			} else
				game = sm.choice;
		}
	}
}

// the Sidekick64's own kernel into memory, ready to start when main() returns
// EXIT_REBOOT (Circle's chain boot: the image copied to where this kernel
// is, and started there, as the Pi's firmware would). The C128 stays in reset.
// 1 if it is ready.
int CKernelGame::chainBoot( void )
{
	FATFS fs;
	FIL f;
	int ok = 0;
	u32 size = 0;
	u8 *image = 0;
	if ( sdOK && f_mount( &fs, "SD:", 1 ) == FR_OK )
	{
		if ( f_open( &f, SIDEKICK_KERNEL, FA_READ ) == FR_OK )
		{
			size = f_size( &f );
			// (from the heap, well above where the image goes: it must not overwrite itself)
			if ( size > 0 && size <= SIDEKICK_KERNEL_MAX && ( image = new u8[ size ] ) != 0 )
			{
				UINT got = 0;
				ok = f_read( &f, image, size, &got ) == FR_OK && got == size;
			}
			f_close( &f );
		}
		f_mount( 0, "SD:", 0 );
	}
	logAdd( "the Sidekick64's menu: %s, %u bytes: %s\r\n", SIDEKICK_KERNEL, size,
		ok ? "starting it" : "could not read it" );
	if ( sdOK )
		logSave();
	if ( !ok )
	{
		if ( image ) delete [] image;
		return 0;
	}
	EnableChainBoot( image, size );
	return 1;
}

void CKernelGame::FIQHandler( void *pParam )
{
	register u32 D;

	// after this we have some time, until the signals are valid and the multiplexers have switched
	START_AND_READ_ADDR0to7_RW_RESET_CS

	// the stream's next bytes into the cache
	CACHE_PRELOADL1STRM( &sbuf[ sk.cur ][ sk.pos + 64 ] );
	// and the gate after this one (RINGRUNNER), read when the C128 passes this one
	CACHE_PRELOADL1KEEP( &gpos[ sk.cur ][ sk.gi + 1 ] );
	CACHE_PRELOADL1KEEP( &gat[ sk.cur ][ sk.gi + 1 ] );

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

	// the Sidekick's button: counted while held, once it was seen up
	if ( BUTTON_PRESSED )
	{
		if ( sk.buttonUp ) sk.buttonHeld ++;
	} else
	{
		sk.buttonUp = 1;
		sk.buttonHeld = 0;
	}

	if ( CPU_READS_FROM_BUS )
	{
		if ( IO2_ACCESS )
		{
			D = io2Read( GET_IO12_ADDRESS );
			WRITE_D0to7_TO_BUS( D )
			if ( sk.gPass ) gateNext();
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
		if ( sk.gPass ) gateNext();
		sk.io2VicOnly ++;
	}

	#ifdef LED
	CLEAR_LEDS_EVERY_8K_CYCLES
	#endif

	OUTPUT_LATCH_AND_FINISH_BUS_HANDLING
}

int main()
{
	CKernelGame kernel;

	// before anything else: LED 0 and 1 on (the kernel runs), the C128 in reset.
	// gpioInit() times its pull-up changes with the ARM cycle counter: it must
	// be running first, or gpioInit() waits forever.
	initCycleCounter();
	gpioInit();
	initLatch();
	latchSetClearImm( LATCH_LED0 | LATCH_LED1, LATCH_RESET | LATCH_LED2 | LATCH_LED3 | LATCH_ENABLE_KERNAL );

	if ( kernel.Initialize() )
		if ( kernel.Run() )
			return EXIT_REBOOT;     // the Sidekick's own kernel next (chain boot)

	// it could not start: LED 0 alone, blinking
	for ( u32 i = 0; ; i ++ )
	{
		latchSetClearImm( ( i & 1 ) ? LATCH_LED0 : 0, ( i & 1 ) ? LATCH_LED1 : ( LATCH_LED0 | LATCH_LED1 ) );
		DELAY( 1 << 22 );
	}
	return EXIT_HALT;
}
