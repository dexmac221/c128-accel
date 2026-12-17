/*
 skrace.h

 RINGRUNNER (working title) - an anti-gravity race round a ringed planet,
 on the C128's VDC at 640x200, run by the Raspberry Pi of a Sidekick64:
 the track (a segment road with bends and hills, floating in space), six
 ships (the player and five rivals), three laps, and the Pi's side: each
 frame drawn on the one bitmap the VDC has room for, the difference with
 what it holds turned into the stream the C128 client copies, written
 behind the beam so that it never tears.

 No Circle here: built into the kernel and, with SKGAME_HOST, into a
 library for the tests on a PC (tools/racetest.py).

 GNU GPL version 3 (it is built into a kernel
 derived from Sidekick64's).
*/
#ifndef _skrace_h
#define _skrace_h

#include "sktypes.h"

#define RC_SETUP    0x80                // the client's set-up: the bitmap, mode 0
#define RC_SCREEN   16000
#define RC_W        640
#define RC_H        200
#define RC_VIEWT    0                   // the view: rows from
#define RC_VIEWB    176                 // to (the panel below)
#define RC_PANEL    176

#define RC_SHIPS    6                   // the player (0) and five rivals
#define RC_LAPS     3

// the stick's bits (1 = pressed) and the keys (STARWAKE's table: F1, F3, A,
// Z, -, -, -, SPACE)
#define RC_UP       1
#define RC_DOWN     2
#define RC_LEFT     4
#define RC_RIGHT    8
#define RC_FIRE     16
#define RC_KEY_F1   1
#define RC_KEY_F3   2
#define RC_KEY_SPACE 128

// states
#define RC_TITLE    0                   // the ships race by themselves; fire starts
#define RC_COUNT    1                   // on the grid: 3, 2, 1
#define RC_RACE     2
#define RC_DONE     3                   // the player has finished

struct RcShip
{
	s64 z;                              // along the track: world units x 256
	s32 x;                              // across: 4096 at a rail
	s32 v;                              // speed: world units a second
	s32 lap;                            // -1 on the grid, before the line
	s32 top;                        // its top speed (a rival's)
	s32 side;                           // a rival's place across, its own
	s32 boost;                          // ms of boost left
	s32 done;                           // finished, and when (ms of race)
};

struct RcGame
{
	s32 state;
	s32 stateMs;                        // ms in this state
	RcShip s[ RC_SHIPS ];
	s32 steer;                          // the player's lean, -256..256 (smoothed)
	s32 bump;                           // ms of a bump's shake left
	s32 raceMs;                         // the race's clock
	s32 lapStart, lastLap, bestLap;     // ms
	s32 place;                          // the player's place, 1-6
	s32 finishPlace;
	u32 rnd;
	u32 sounds;                         // since the last frame: 1 bump, 2 boost, 4 beep, 8 go, 16 lap
	s32 subAcc;                         // cycles towards the next 5 ms step
	u32 steps;
};

void rcGameInit( RcGame *g );
// the game for cycles (2 MHz) of time, with the player's stick (auto: the
// pilot drives the player's ship)
void rcGameRun( RcGame *g, u32 cycles, u32 joy, int autoPilot );
// fire pressed: from the title (or the finish) to a new race
void rcGameStart( RcGame *g );

// --- the Pi's side ---------------------------------------------------------------

#define RC_MAXGATES 200
#define RC_NOSYNC   0xFFFFFF00
#define RC_AUTO_IDLE ( 60 * 2000000ULL )   // the pilot takes over after a minute without input

struct RcPi
{
	RcGame g;
	u8 shadow[ RC_SCREEN ];             // the VDC's bitmap, as the Pi knows it
	u8 want[ RC_SCREEN ];
	u8 pix[ RC_H * RC_W ];              // the frame, a byte a pixel (0, 1)
	u16 list[ RC_SCREEN ];
	int known;
	int bands;                          // the track's bands shown (F1)
	s32 follow;                         // the camera follows the ship across: 0 not, 256 fully
	s32 shipQ;                          // the ship across the screen in steps of this many pixels
	int paused;
	int pilot;                          // 1: the pilot always drives
	int autoPilot;                      // the pilot drives now
	u64 lastInput, tprev;
	int inputSeen, tset;
	u32 joyOr, keysOr, keysLast, fireLast;
	u32 frameNo;
	s32 fps;                            // for the panel (-1: not known yet)
	u8 sid[ 25 ];                       // the SID as the Pi has set it
	int sidKnown;
	u32 noiseOff;                       // frames until the noise's gate goes off
	// the last frame's numbers
	u32 changed, accesses;
	// the time: a blank's start as the C128 saw it (0: none yet), the VDC's
	// frame, the C128's time on the last frame built, when it is on show
	u64 fref, period, lastDur, shownAt, endAt, startAt;
	u32 sinceSync, flips;
	u64 period16;                       // the VDC's frame in 1/16 cycles
	s64 lastJ0;                         // the field the last frame waited for (from fref)
	int j0set;
	u32 syncPos;                        // the frame's $FC (or RC_NOSYNC)
	u32 ngates;                         // the frame's gates: where the no-op is, until when
	u32 gpos[ RC_MAXGATES ];
	u64 gat[ RC_MAXGATES ];
	u32 late, retries, lateFrames;
	u8 keep[ RC_SCREEN ];               // the shadow before a frame (to try again)
	u8 snd[ 128 ];                      // a frame's sounds
	u32 sndLen;
	u32 dbg;                            // (tests: 1 no rivals, 4 no pads, 16 no stars)
};

void rcPiInit( RcPi *pi, int pilot );
void rcPiInput( RcPi *pi, u32 joy, u32 keys );
// the next frame's stream at time now (2 MHz cycles) into out; its length
// (its last byte the closing $00), 0 if it did not fit (the next one then
// draws the whole screen)
u32 rcPiFrame( RcPi *pi, u64 now, u8 *out, u32 outMax );
// a blank began at time at: the C128 read the byte after a frame's opening $FC
void rcPiFlip( RcPi *pi, u64 at );

#endif
