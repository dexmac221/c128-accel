/*
 skmaze.h

 SKMAZE - VDC3D run by the Raspberry Pi of a Sidekick64: the renderer (a
 port of vdc3d/ref.py, step for step) and the game. Built into the kernel
 and, with SKGAME_HOST, into a library for the tests on a PC
 (tools/mazetest.py compares it with the Python).

 GNU GPL version 3 (it is built into a kernel
 derived from Sidekick64's).
*/
#ifndef _skmaze_h
#define _skmaze_h

#include "sktypes.h"

#define MZ_VW 80
#define MZ_VH 20
#define MZ_MAXOBJ 16

// an object: position (1/256 cells), type (0 none, 1 drone, 2 explosion,
// 3 heavy drone), awake, frames left (an explosion's)
struct MzObj
{
	s32 x, y, t, awake, tm;
};

// the view of ref.frame(): screen codes and attributes, 80 x 20
void mzFrame( s32 px, s32 py, s32 ang, const MzObj *obj, int nobj, int firing, int anim,
	int swph, int floor, u8 *codes, u8 *attrs );

// ref.render() alone (for the tests): codes, the 80 wall attributes, the z-buffer
void mzRender( s32 px, s32 py, s32 ang, int floor, int lit, u8 *buf, u8 *attr, u8 *zbuf );

// --- the game (engine.s's rules) ------------------------------------------------

// what the client sends: the joystick (up 1, down 2, left 4, right 8, fire 16)
// and the keys, by the table the Pi gives it (MZ_KEYS): W, S, A, D, Q, E, F3, SPACE
#define MZ_K_W      1
#define MZ_K_S      2
#define MZ_K_A      4
#define MZ_K_D      8
#define MZ_K_Q      16
#define MZ_K_E      32
#define MZ_K_F3     64
#define MZ_K_SPACE  128
extern const u8 MZ_KEYS[ 16 ];

// engine.s's act bits
#define MZ_FWD      1
#define MZ_BACK     2
#define MZ_TURNL    4
#define MZ_TURNR    8
#define MZ_STRAFEL  16
#define MZ_STRAFER  32
#define MZ_FIRE     64

// states
#define MZ_PLAY     0
#define MZ_DEAD     1
#define MZ_CLEAR    2
#define MZ_TITLE    3

struct MzGame
{
	s32 px, py;                         // the player: 1/65536 cells
	s32 ang;                            // 1/256 of engine.s's angle units (2048 a turn)
	s32 state, health, ammo, left, cool, flash, hurt, swph, lastspc, fired, msg;
	s32 floor;
	u32 rnd, ticks;
	MzObj obj[ MZ_MAXOBJ ];
	s32 hp[ MZ_MAXOBJ ];
	s32 prevx[ MZ_MAXOBJ ], prevy[ MZ_MAXOBJ ];    // the objects' places at the step before
	u32 sounds;                         // started at the last step: 1 shot, 2 boom, 4 zap, 8 hurt
	s32 bg;                             // the background colour (R26): hurt red, flash grey
	s32 secs;                           // seconds of play
	s64 secAcc;                         // (cycles towards the next second)
};

void mzGameInit( MzGame *g );
// a step of the rules (engine.s's main loop, without the player's move)
void mzGameStep( MzGame *g, u32 act );
// the player's move and turn for dt of a step (num / den)
void mzGameMove( MzGame *g, u32 act, s64 num, s64 den );

// --- the Pi's side ---------------------------------------------------------------

#define MZ_STEP_DEFAULT 180000          // a step every 90 ms (2 MHz cycles): about 11 a second, as VDC3D
#define MZ_SETUP    0x40                // the client's set-up: text with attributes, mode 0

struct MzPi
{
	MzGame g;
	u8 shadow[ 0x4000 ];                // the VDC's memory, as the Pi knows it
	int known, back;                    // back: the screen drawn into next (0 or 1)
	u64 tlast, tnext, lastNow;
	int tset;
	u32 period;
	u32 joy, keys, joyOr, keysOr, keysLast;
	s32 fps, buildUs, vdcUs;            // for the HUD
	s32 bgShown;
	u32 sndOn;                          // the voices whose gate is on
	u64 sndAt;
	u32 changed;
	u8 want[ 0x4000 ], mask[ 0x4000 ];
	u16 list[ 0x4000 ];
	u8 codes[ MZ_VW * MZ_VH ], attrs[ MZ_VW * MZ_VH ];
	u32 fcPos;                          // the last frame's $FC (the flip's wait): its place,
	                                    // MZ_NOFC if it had none
};

#define MZ_NOFC 0xFFFFFF00

// VDC3D's 512 characters (16 bytes each): the main set, then the alternate
// one, whose codes 128-191 are the C128's font for screen codes 0-63
const u8 *mzCharset( void );

void mzPiInit( MzPi *pi, u32 period );
void mzPiInput( MzPi *pi, u32 joy, u32 keys );
// the next frame's stream (see skPiFrame)
u32 mzPiFrame( MzPi *pi, u64 now, u8 *out, u32 outMax );

// --- when a frame will be on show ------------------------------------------------
// The client flips screens at the start of a vertical blank ($FC), so a frame
// shows for one, two or three of the VDC's frames, as long as the C128 takes
// to copy it. A view drawn for the moment it was built then moves unevenly
// (a frame shown 40 ms with 20 ms of turn, the next 20 ms with 40): a view
// is drawn for the blank it will show at, its target. The Pi sees the C128
// read each frame's $FC (its copy done) and the byte after it (the blank
// begun): from those, the VDC's frame, its phase, and the C128's time a
// byte. And it holds a frame to its target: a $FC read too early gets $FC
// again, not the next byte (the client waits for a blank once more). So a
// frame is never on show early; the target has a margin so that it is
// seldom late.

#define MZ_FRAME0   39900               // the VDC's frame before it is measured: 2 MHz cycles (PAL)

struct MzClock
{
	u64 lastFlip;                       // the last blank a flip was seen at
	u64 period;                         // the VDC's frame, as measured
	u64 cyc, bytes;                     // the C128's copying: time and bytes (decaying sums)
	u64 lastWhen;                       // the last answer of mzClockWhen
	u32 flips;
};

void mzClockInit( MzClock *c );
// the C128 read the byte after a $FC at time at
void mzClockFlip( MzClock *c, u64 at );
// the C128 took cycles to copy a frame's bytes before its $FC
void mzClockCopy( MzClock *c, u64 cycles, u32 bytes );
// the target of the frame built now. The frame the C128 copies now: begun at
// start, queued bytes before its $FC (0: it has none), its target prev (0:
// none); the new one: about next bytes before its $FC. now itself until the
// clock knows enough.
u64 mzClockWhen( MzClock *c, u64 now, u64 start, u32 queued, u64 prev, u32 next );

#endif
