/*
 skmenu.cpp

 SKMENU: the choice at power-on (see skmenu.h).

 GNU GPL version 3.
*/
#include "skmenu.h"
#include "skgame.h"                     // skEncode
#include "skmaze.h"                     // mzCharset

// the keys: 1, 2, 3, RETURN, SPACE, CRSR DOWN, 4, 5 (5 not used) (8 column masks for $DC00,
// then 8 row masks for $DC01)
const u8 SM_KEYS[ 16 ] = { 0x7F, 0x7F, 0xFD, 0xFE, 0x7F, 0xFE, 0xFD, 0xFB,
                           0x01, 0x08, 0x01, 0x02, 0x10, 0x80, 0x08, 0x01 };

#define SCREEN  0x0000                  // the KERNAL's 80-column layout
#define ATTRS   0x0800
#define FONT    0x3800                  // the alternate set's codes 128-191

// attributes: the alternate set, a colour (RGBI); reverse
#define A_ALT   0x80
#define A_REV   0x40
#define C_GREY  1
#define C_CYAN  7
#define C_RED   9
#define C_YELLOW 13
#define C_LGREY 14
#define C_WHITE 15

// the stick's bits (as the client sends them)
#define J_UP    1
#define J_DOWN  2
#define J_FIRE  16

static void zero( void *p, u32 n ) { u8 *b = (u8 *)p; while ( n -- ) *b ++ = 0; }

// an ASCII character's screen code in the C128's upper-case set
static inline u8 scr( char ch )
{
	if ( ch >= 'a' && ch <= 'z' ) ch -= 32;
	if ( ch >= 'A' && ch <= 'Z' ) return (u8)( ch - 'A' + 1 );
	if ( ch == '@' ) return 0;
	if ( ch >= ' ' && ch <= '?' ) return (u8)ch;
	return ' ';
}

static inline u32 reg( u8 *out, u32 n, u32 r, u32 v )
{
	out[ n ++ ] = 0xFF; out[ n ++ ] = (u8)r; out[ n ++ ] = (u8)v;
	return n;
}

// text at row, column, in colour attr; the rest of the row left as it is
static void text( SmMenu *m, int row, int col, const char *s, u8 attr )
{
	for ( int i = 0; s[ i ] && col + i < 80; i ++ )
	{
		u32 a = row * 80 + col + i;
		m->want[ SCREEN + a ] = 128 + scr( s[ i ] );
		m->want[ ATTRS + a ] = attr;
	}
}

// text centred on its row
static void centre( SmMenu *m, int row, const char *s, u8 attr )
{
	int l = 0;
	while ( s[ l ] ) l ++;
	text( m, row, ( 80 - l ) / 2, s, attr );
}

void smInit( SmMenu *m, int sel, int autoStart, const char *note )
{
	zero( m, sizeof( *m ) );
	m->sel = sel >= 0 && sel < SM_CHOICES ? sel : 0;
	m->choice = SM_NONE;
	m->joyLast = 0xFF;
	m->keysLast = 0xFF;
	m->autoStart = autoStart;
	if ( note )
		for ( int i = 0; note[ i ] && i < 80; i ++ ) m->note[ i ] = note[ i ];
}

void smInput( SmMenu *m, u32 joy, u32 keys )
{
	u32 jp = joy & ~m->joyLast, kp = keys & ~m->keysLast;
	m->joyLast = joy;
	m->keysLast = keys;
	if ( jp || kp ) m->touched = 1;
	if ( kp & SM_K_1 ) m->choice = SM_MAZE; else
	if ( kp & SM_K_2 ) m->choice = SM_STAR; else
	if ( kp & SM_K_3 ) m->choice = SM_RACE; else
	if ( kp & SM_K_4 ) m->choice = SM_SIDEKICK; else
	if ( ( kp & ( SM_K_RETURN | SM_K_SPACE ) ) || ( jp & J_FIRE ) ) m->choice = m->sel; else
	if ( ( kp & SM_K_DOWN ) || ( jp & J_DOWN ) ) m->sel = ( m->sel + 1 ) % SM_CHOICES; else
	if ( jp & J_UP ) m->sel = ( m->sel + SM_CHOICES - 1 ) % SM_CHOICES;
	if ( m->choice != SM_NONE ) m->sel = m->choice;
}

static const char *const ITEM[ SM_CHOICES ][ 2 ] = {
	{ "1   VDC3D        ", "A DOOM-STYLE SHOOTER IN A DERELICT STATION, RUN BY THE PI" },
	{ "2   STARWAKE     ", "SPACE COMBAT WITH FILLED SHIPS, RUN BY THE PI" },
	{ "3   RINGRUNNER   ", "ANTI-GRAVITY RACING ROUND A RINGED PLANET, RUN BY THE PI" },
	{ "4   SIDEKICK64   ", "THE USUAL MENU: GAMES ON THE 8502, CARTRIDGES, SID..." },
};

u32 smFrame( SmMenu *m, u64 now, u8 *out, u32 outMax )
{
	u32 n = 0, changed;
	if ( outMax < 4096 ) return 0;
	if ( !m->tset ) { m->start = now; m->tset = 1; }

	// the automatic start, with no input in its time
	s32 left = -1;
	if ( m->autoStart && !m->touched && m->choice == SM_NONE )
	{
		u64 secs = ( now - m->start ) / 2000000;
		left = secs >= SM_AUTO_SECS ? 0 : (s32)( SM_AUTO_SECS - secs );
		if ( left == 0 ) m->choice = SM_SIDEKICK;
	}

	// the screen this frame should show
	for ( u32 i = 0; i < 2000; i ++ )
	{
		m->want[ SCREEN + i ] = 128 + ' ';
		m->want[ ATTRS + i ] = A_ALT | C_LGREY;
		m->mask[ SCREEN + i ] = m->mask[ ATTRS + i ] = 1;
	}
	centre( m, 2, "SIDEKICK64 ACCELERATOR FOR THE C128'S 80-COLUMN CHIP", A_ALT | C_YELLOW );
	centre( m, 4, "THE RASPBERRY PI RUNS THE GAME, THE C128 COPIES EACH FRAME TO THE VDC.", A_ALT | C_LGREY );
	for ( int k = 0; k < SM_CHOICES; k ++ )
	{
		int row = 7 + 2 * k;
		u8 a = k == m->sel ? ( A_ALT | A_REV | C_CYAN ) : ( A_ALT | C_WHITE );
		text( m, row, 4, ITEM[ k ][ 0 ], a );
		text( m, row, 21, ITEM[ k ][ 1 ], k == m->sel ? ( A_ALT | C_WHITE ) : ( A_ALT | C_LGREY ) );
	}
	centre( m, 18, "CHOOSE WITH 1 TO 4, OR THE JOYSTICK IN PORT 2: UP, DOWN AND FIRE.", A_ALT | C_LGREY );
	centre( m, 20, "IN A GAME: THE SIDEKICK'S BUTTON COMES BACK HERE, RESET STARTS IT AGAIN.", A_ALT | C_LGREY );
	if ( m->note[ 0 ] )
		centre( m, 22, m->note, A_ALT | C_RED );
	if ( left > 0 )
	{
		char s[ 64 ] = "THE SIDEKICK64 MENU STARTS BY ITSELF IN    S (ANY KEY STOPS IT)";
		s[ 40 ] = left >= 10 ? '0' + left / 10 : ' ';
		s[ 41 ] = '0' + left % 10;
		centre( m, 23, s, A_ALT | C_GREY );
	}
	text( m, 24, 1, "SKMENU 2.1 (2026-12-17)", A_ALT | C_GREY );

	// the first frame: where things are, no cursor, black, the font; then all of it
	int first = !m->known;
	if ( first )
	{
		n = reg( out, n, 12, SCREEN >> 8 );
		n = reg( out, n, 13, SCREEN & 255 );
		n = reg( out, n, 20, ATTRS >> 8 );
		n = reg( out, n, 21, ATTRS & 255 );
		n = reg( out, n, 10, 0x20 );        // the cursor off
		n = reg( out, n, 26, 0x00 );        // the background black
		n = reg( out, n, 6, 25 );           // 25 rows, whatever ran before
		const u8 *cs = mzCharset();
		for ( u32 i = 0; i < 64 * 16; i ++ )
		{
			m->want[ FONT + i ] = cs[ 4096 + 128 * 16 + i ];
			m->mask[ FONT + i ] = 1;
		}
	}
	n = skEncode( m->want, m->mask, m->known, m->shadow, m->list, out, n, outMax - 1, &changed,
		0, first ? 0x4000 : 0x1000 );
	if ( n == SK_NOFIT ) { m->known = 0; return 0; }
	out[ n ++ ] = 0;
	m->known = 1;
	return n;
}

#ifdef SKGAME_HOST
// --- for the tests on a PC (tools/menutest.py, through ctypes) ------------------
extern "C" {
u32 sm_size( void ) { return sizeof( SmMenu ); }
void sm_init( SmMenu *m, int sel, int autoStart ) { smInit( m, sel, autoStart, 0 ); }
void sm_init_note( SmMenu *m, int sel, int autoStart, const char *note ) { smInit( m, sel, autoStart, note ); }
void sm_input( SmMenu *m, u32 joy, u32 keys ) { smInput( m, joy, keys ); }
u32 sm_frame( SmMenu *m, u64 now, u8 *out, u32 outMax ) { return smFrame( m, now, out, outMax ); }
const u8 *sm_shadow( SmMenu *m ) { return m->shadow; }
int sm_choice( SmMenu *m ) { return m->choice; }
int sm_sel( SmMenu *m ) { return m->sel; }
const u8 *sm_keys( void ) { return SM_KEYS; }
}
#endif
