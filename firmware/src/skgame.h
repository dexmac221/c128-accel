/*
 skgame.h

 SKGAME - STARWAKE run by the Raspberry Pi of a Sidekick64: the game
 (a port of starwake/ref.py, integer for integer) and the Pi's side of the
 accelerator (a port of skaccel/pifw.py's SmoothPi: a game step by the
 C128's clock, the frames between blended, each frame the difference with
 what the VDC holds turned into the stream the C128 client copies).

 No Circle and no library here: the same file is built into the kernel and,
 with SKGAME_HOST, into a library for the tests on a PC (tools/gametest.py
 compares it with the Python, frame by frame).

 GNU GPL version 3 (it is built into a kernel
 derived from Sidekick64's).
*/
#ifndef _skgame_h
#define _skgame_h

#include "sktypes.h"

#define SK_NOBJ     5
#define SK_NSTARS   16
#define SK_VW       48                  // the view: bytes a row
#define SK_VH       112                 // and rows
#define SK_SCREEN   16000               // the VDC's bitmap: 80 bytes x 200 rows

// the joystick's bits (1 = pressed) and the keys' (as the client sends them)
#define SK_UP       1
#define SK_DOWN     2
#define SK_LEFT     4
#define SK_RIGHT    8
#define SK_FIRE     16
#define SK_KEY_F1   1
#define SK_KEY_F3   2
#define SK_KEY_A    4
#define SK_KEY_Z    8
#define SK_KEY_SPACE 128

struct SkScene
{
	s32 v[ SK_NOBJ ][ 12 ];             // position, side, roof, nose (camera space)
	s32 spd[ SK_NOBJ ], ra[ SK_NOBJ ], rb[ SK_NOBJ ], hp[ SK_NOBJ ], exp[ SK_NOBJ ], cool[ SK_NOBJ ];
	s32 roll, pitch, speed, tidyi, tick, energy, kills, lcool, regen, dead, deadt, lasnow;
	s32 cull;
	u32 rng;
	s32 stars[ SK_NSTARS ][ 2 ];
};

void skSceneInit( SkScene *sc, int cull );
// a frame of ref.Scene: advance, then draw the view into buf (SK_VW x SK_VH)
void skSceneFrame( SkScene *sc, u32 joy, u32 keys, u8 *buf );
// ref.aim: the test pilot's joystick
u32 skAim( const SkScene *sc );

// the Pi's side
#define SK_STEP_DEFAULT 240000          // a game step every 120 ms (2 MHz cycles): 8.3 a second
#define SK_AUTO_IDLE (60 * 2000000ULL)  // the pilot takes over after a minute without input
#define SK_NB_AVG   50
#define SK_FILL_DEFAULT 1               // the view starts filled

struct SkPi
{
	SkScene sc, prev, cur;
	int haveCur;
	u8 shadow[ SK_SCREEN ];             // the VDC's bitmap, as the Pi knows it
	int known, flash;
	u64 tlast, tnext;
	int tset;
	u32 period;                         // a game step every period cycles
	s32 sub;                            // frames since the last step
	s32 energy0;                        // the energy before the last step
	u32 joyOr, keysOr;                  // what the C128 sent since the last step
	u32 keysLast;                       // the keys of the last frame (for presses)
	int paused, pilot;                  // pilot: 1 always the test pilot; 0 the C128's
	                                    // stick, the pilot until the first input and
	                                    // after SK_AUTO_IDLE without any
	int autoPilot;                      // the pilot is flying now
	int fill;                           // the view: 1 filled faces, 0 wire (F1)
	u64 lastInput;
	int inputSeen;
	// for the panel
	s32 fps;                            // frames a second (-1: not known yet)
	u32 nb[ SK_NB_AVG ], nbCount, nbNext;
	// the last frame's numbers
	u32 changed, games;
	// work space
	u8 want[ SK_SCREEN ], mask[ SK_SCREEN ];
	u16 list[ SK_SCREEN ];
	u8 view[ SK_VW * SK_VH ];
};

void skPiInit( SkPi *pi, int pilot, u32 period );
// what the C128 sent with a frame request (joystick, keys)
void skPiInput( SkPi *pi, u32 joy, u32 keys );
// the next frame's stream at time now (2 MHz cycles) into out; its length
// (its last byte the closing $00), 0 if it did not fit (then the next one
// draws the whole screen again)
u32 skPiFrame( SkPi *pi, u64 now, u8 *out, u32 outMax );

// the encoder alone (pifw.encode): commands that make the VDC hold want
// where mask is set, from shadow, for the addresses from..to-1 (list: room
// for to - from); appended at out[n]; the new n, or SK_NOFIT when they would
// not fit in outMax
#define SK_NOFIT 0xFFFFFFFF
u32 skEncode( const u8 *want, const u8 *mask, int known, u8 *shadow, u16 *list,
	u8 *out, u32 n, u32 outMax, u32 *changed, u32 from = 0, u32 to = SK_SCREEN );

#endif
