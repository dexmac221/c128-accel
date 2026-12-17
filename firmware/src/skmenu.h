/*
 skmenu.h

 SKMENU - the choice the Sidekick's Pi shows on the C128's 80-column screen
 at power-on: VDC3D, STARWAKE or RINGRUNNER run by the Pi (the accelerator), or the
 Sidekick64's own menu (the official kernel_sk64.img, started unchanged by
 a chain boot: games on the 8502, cartridges, SIDs, as usual). Text mode
 with attributes, in the KERNAL's layout (screen $0000, attributes $0800);
 the characters are the C128's font, which the Pi puts in the alternate
 set itself (a game before may have left other characters there).

 No Circle here: built into the kernel and, with SKGAME_HOST, into a library
 for the tests on a PC.

 GNU GPL version 3 (it is built into a kernel
 derived from Sidekick64's).
*/
#ifndef _skmenu_h
#define _skmenu_h

#include "sktypes.h"

#define SM_SETUP    0x40                // the client's set-up: text with attributes, mode 0

// the keys the client reads for the menu (bits in what it sends):
// 1, 2, 3, RETURN, SPACE, CRSR DOWN, 4
extern const u8 SM_KEYS[ 16 ];
#define SM_K_1      1
#define SM_K_2      2
#define SM_K_3      4
#define SM_K_RETURN 8
#define SM_K_SPACE  16
#define SM_K_DOWN   32
#define SM_K_4      64

// the choices
#define SM_NONE     ( -1 )
#define SM_MAZE     0                   // VDC3D on the Pi
#define SM_STAR     1                   // STARWAKE on the Pi
#define SM_RACE     2                   // RINGRUNNER on the Pi
#define SM_SIDEKICK 3                   // the Sidekick64's own menu
#define SM_CHOICES  4

#define SM_AUTO_SECS 20                 // with no input, the Sidekick's menu after this

struct SmMenu
{
	u8 shadow[ 0x4000 ];                // the VDC's memory, as the Pi knows it
	u8 want[ 0x4000 ], mask[ 0x4000 ];
	u16 list[ 0x4000 ];
	int known;
	int sel;                            // the line highlighted
	int choice;                         // what was chosen, or SM_NONE
	u32 joyLast, keysLast;              // for presses (all held at the start: a
	                                    // button still down from a game is no press)
	int touched;                        // any input: no automatic start
	int autoStart;                      // the automatic start is on at all
	u64 start;
	int tset;
	char note[ 81 ];                    // a line in red at the bottom (or empty)
};

// sel: the line highlighted first; autoStart: count down to the Sidekick's
// menu; note: a line to show (0: none)
void smInit( SmMenu *m, int sel, int autoStart, const char *note );
// what the C128 sent with a frame request (joystick, keys)
void smInput( SmMenu *m, u32 joy, u32 keys );
// the next frame's stream at time now (2 MHz cycles), as skPiFrame
u32 smFrame( SmMenu *m, u64 now, u8 *out, u32 outMax );

#endif
