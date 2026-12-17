/*
 skrace.cpp

 RINGRUNNER (working title): the race and the Pi's side (see skrace.h).

 The track is a segment road: each segment of the track ahead is projected
 from the camera behind the player's ship, near to far; a segment behind a
 nearer hill top is hidden; each screen row between two segments' edges is
 a row of the track (its centre, its half width, and how far along the
 track it is, for the bands, the rails' dashes, the start line and the
 boost pads). The ships are pictures scaled by their distance.

 The VDC has one bitmap (16,000 bytes of its 16 KB), so the frame is drawn
 in place. The client starts each frame when the beam starts at the top
 ($FF $3D) and the stream holds it ($FF $3E t) until the beam is past a
 row before it writes there: a frame done within 20 ms shows whole at the
 next field, never half old and half new.

 GNU GPL version 3.
*/
#include "skrace.h"
#include "skrace_data.h"                // made by tools/mkrace.py

#define SEG         200                 // a segment: world units
#define TLW         ( R_NSEG * SEG )    // the track: world units
#define FZ          256                 // z's fraction
#define TL          ( (s64)TLW * FZ )
#define ROADW       1000                // half the track's width
#define CAMH        900                 // the camera above the track
#define HOVER       60                  // a ship above it
#define KX          224                 // the projection: across (the VDC's pixels are narrow)
#define KY          133                 // and up
#define HORIZON     76                  // the eye's row
#define DRAW        160                 // segments drawn
#define ZNEAR       60
#define SHIPZ       1250                // the camera behind the player's ship

#define STEP        10000               // a step of the game: 5 ms (2 MHz cycles)
#define VMAX        14000               // the player's top speed
#define VBOOST      17500               // on a boost pad
#define XLIM        2900                // a ship's centre at most this far across (4096 the rail)
#define BOOST_MS    1500

#define BANDLEN     1500                // the track's bands
#define DASHLEN     1000                // the rails' dashes

static void zero( void *p, u32 n ) { u8 *b = (u8 *)p; while ( n -- ) *b ++ = 0; }
static inline s32 imin( s32 a, s32 b ) { return a < b ? a : b; }
static inline s32 imax( s32 a, s32 b ) { return a > b ? a : b; }
static inline s32 iabs( s32 a ) { return a < 0 ? -a : a; }

static u32 rnd( u32 *r )
{
	u32 x = *r;
	x ^= x << 13; x ^= x >> 17; x ^= x << 5;
	return *r = x;
}

// a height on the track (world units) at a place along it (world units)
static s32 heightAt( u32 zw )
{
	zw %= TLW;
	u32 i = zw / SEG, f = zw % SEG;
	s32 a = R_HEIGHT[ i ], b = R_HEIGHT[ ( i + 1 ) % R_NSEG ];
	return a + ( b - a ) * (s32)f / SEG;
}

static inline s32 curveAt( s64 z ) { return R_CURVE[ (u32)( ( z / FZ ) / SEG ) % R_NSEG ]; }

// a ship's progress: laps and the place on the track
static inline s64 progress( const RcShip *s ) { return (s64)s->lap * TL + s->z; }

// --- the game ------------------------------------------------------------------------

static void grid( RcGame *g )
{
	for ( int k = 0; k < RC_SHIPS; k ++ )
	{
		RcShip *s = &g->s[ k ];
		zero( s, sizeof( *s ) );
		// the player at the back of the grid, the rivals ahead two by two
		int slot = k == 0 ? RC_SHIPS - 1 : k - 1;
		s->z = TL - (s64)( slot + 2 ) * 260 * FZ;
		s->x = ( slot & 1 ) ? 1500 : -1500;
		s->lap = -1;
		s->top = k == 0 ? VMAX : 12900 + k * 190;
		s->side = ( k & 1 ) ? 900 : -900;
	}
}

void rcGameInit( RcGame *g )
{
	zero( g, sizeof( *g ) );
	g->rnd = 0x2545F491;
	grid( g );
	g->state = RC_TITLE;
	g->place = RC_SHIPS;
	g->bestLap = -1;
	g->lastLap = -1;
	// the title: everyone already racing
	for ( int k = 0; k < RC_SHIPS; k ++ ) g->s[ k ].v = 9000;
}

void rcGameStart( RcGame *g )
{
	grid( g );
	g->state = RC_COUNT;
	g->stateMs = 0;
	g->raceMs = 0;
	g->lapStart = 0;
	g->lastLap = -1;
	g->bestLap = -1;
	g->finishPlace = 0;
	g->steer = 0;
	g->bump = 0;
	g->sounds |= 4;
}

// where a ship wants to be across: its own side, the inside of the bend
// ahead, and out of the way of a ship close ahead
static s32 aim( RcGame *g, int k )
{
	RcShip *s = &g->s[ k ];
	s32 c = curveAt( s->z + (s64)6 * SEG * FZ );
	s32 a = s->side + c * 5;
	for ( int o = 0; o < RC_SHIPS; o ++ )
	{
		if ( o == k ) continue;
		RcShip *t = &g->s[ o ];
		s64 dz = progress( t ) - progress( s );
		if ( dz > 0 && dz < (s64)3 * SEG * FZ && iabs( t->x - s->x ) < 2200 )
			a = t->x + ( s->x > t->x ? 2400 : -2400 );
	}
	return imax( -2700, imin( 2700, a ) );
}

static void moveZ( RcGame *g, int k, s32 dt )
{
	RcShip *s = &g->s[ k ];
	s->z += (s64)s->v * FZ * dt / 1000;
	if ( s->z >= TL )
	{
		s->z -= TL;
		s->lap ++;
		if ( k == 0 && g->state == RC_RACE && s->lap >= 1 )
		{
			s32 t = g->raceMs - g->lapStart;
			g->lastLap = t;
			if ( g->bestLap < 0 || t < g->bestLap ) g->bestLap = t;
			g->lapStart = g->raceMs;
			g->sounds |= 16;
		}
		if ( g->state == RC_RACE && s->lap >= RC_LAPS && !s->done )
			s->done = g->raceMs;
	}
}

static void boostPad( RcGame *g, int k )
{
	RcShip *s = &g->s[ k ];
	u32 seg = (u32)( ( s->z / FZ ) / SEG ) % R_NSEG;
	int p = R_PAD[ seg ];
	if ( p && iabs( s->x - ( p - 2 ) * 2250 ) < 1300 )
	{
		if ( s->boost < BOOST_MS - 300 && k == 0 ) g->sounds |= 2;
		s->boost = BOOST_MS;
	}
}

// a step of 5 ms
static void step( RcGame *g, u32 joy, int autoPilot )
{
	const s32 dt = 5;
	int moving = g->state != RC_COUNT;
	g->stateMs += dt;
	if ( g->state == RC_RACE || g->state == RC_DONE ) g->raceMs += dt;
	if ( g->state == RC_COUNT )
	{
		if ( g->stateMs % 1000 == 0 && g->stateMs < 3000 ) g->sounds |= 4;
		if ( g->stateMs >= 3000 )
		{
			g->state = RC_RACE;
			g->stateMs = 0;
			g->sounds |= 8;
		}
	}
	if ( g->bump > 0 ) g->bump -= dt;

	// the player: the stick, or the pilot (on the title, after the finish, or idle)
	RcShip *p = &g->s[ 0 ];
	int pilot = autoPilot || g->state == RC_TITLE || g->state == RC_DONE;
	s32 want = 0, thr = 0, brk = 0;
	if ( pilot )
	{
		s32 a = aim( g, 0 );
		s32 c = iabs( curveAt( p->z + (s64)4 * SEG * FZ ) );
		want = a > p->x + 250 ? 256 : a < p->x - 250 ? -256 : 0;
		thr = p->v < VMAX - c * 4;
		brk = p->v > VMAX - c * 4 + 2500;
	} else
	{
		want = ( joy & RC_LEFT ) ? -256 : ( joy & RC_RIGHT ) ? 256 : 0;
		thr = ( joy & ( RC_FIRE | RC_UP ) ) != 0;
		brk = ( joy & RC_DOWN ) != 0;
	}
	g->steer += ( want - g->steer ) / 8;
	if ( moving )
	{
		s32 top = p->boost > 0 ? VBOOST : VMAX;
		if ( thr && p->v < top ) p->v = imin( top, p->v + 35 );
		if ( !thr && p->v > 0 ) p->v = imax( 0, p->v - 8 );
		if ( brk ) p->v = imax( 0, p->v - 70 );
		if ( p->v > top ) p->v = imax( top, p->v - 15 );
		if ( p->boost > 0 ) p->boost -= dt;
		// steering, and the bend pushing out
		s32 f = ( p->v + 2000 ) * 256 / ( VMAX + 2000 );
		p->x += want * 49 / 256 * f / 256;
		p->x -= curveAt( p->z ) * p->v / 155000;
		if ( iabs( p->x ) > XLIM )
		{
			p->x = p->x > 0 ? XLIM : -XLIM;
			if ( p->v > 4000 ) { p->v = p->v * 3 / 4; g->bump = 250; g->sounds |= 1; }
		}
		boostPad( g, 0 );
		moveZ( g, 0, dt );
	}

	// the rivals
	for ( int k = 1; k < RC_SHIPS; k ++ )
	{
		RcShip *s = &g->s[ k ];
		if ( !moving ) break;
		s32 top = s->top;
		// keep the race close: a little slower far ahead, faster far behind
		s64 d = progress( s ) - progress( p );
		if ( g->state == RC_RACE )
		{
			if ( d > (s64)2000 * FZ ) top -= 400;
			if ( d < -(s64)3000 * FZ ) top += 500;
		}
		top -= iabs( curveAt( s->z + (s64)3 * SEG * FZ ) ) * 5;
		if ( s->boost > 0 ) { top += 3000; s->boost -= dt; }
		if ( s->v < top ) s->v = imin( top, s->v + 30 ); else s->v = imax( top, s->v - 20 );
		s32 a = aim( g, k );
		s->x += imax( -30, imin( 30, a - s->x ) );
		boostPad( g, k );
		moveZ( g, k, dt );
		if ( ( rnd( &g->rnd ) & 1023 ) == 0 ) s->side = (s32)( rnd( &g->rnd ) % 3600 ) - 1800;
	}

	// the player against the rivals: the one behind is slowed, both pushed apart
	for ( int k = 1; k < RC_SHIPS && moving; k ++ )
	{
		RcShip *s = &g->s[ k ];
		s64 dz = progress( s ) - progress( p );
		s32 dx = s->x - p->x;
		if ( dz > -(s64)180 * FZ && dz < (s64)180 * FZ && iabs( dx ) < 2300 )
		{
			if ( dz > 0 ) p->v = imin( p->v, imax( 0, s->v - 700 ) );
			else s->v = imin( s->v, imax( 0, p->v - 700 ) );
			s32 push = dx > 0 ? -300 : 300;
			p->x = imax( -XLIM, imin( XLIM, p->x + push ) );
			s->x = imax( -XLIM, imin( XLIM, s->x - push ) );
			if ( g->bump <= 0 ) { g->bump = 250; g->sounds |= 1; }
		}
	}

	// the place, and the finish
	s32 place = 1;
	for ( int k = 1; k < RC_SHIPS; k ++ )
	{
		RcShip *s = &g->s[ k ];
		if ( s->done && ( !p->done || s->done < p->done ) ) place ++; else
		if ( !s->done && !p->done && progress( s ) > progress( p ) ) place ++;
	}
	g->place = place;
	if ( g->state == RC_RACE && p->done )
	{
		g->finishPlace = place;
		g->state = RC_DONE;
		g->stateMs = 0;
		g->sounds |= 8;
	}
	if ( g->state == RC_DONE && g->stateMs >= 12000 )
	{
		g->state = RC_TITLE;
		g->stateMs = 0;
	}
	g->steps ++;
}

void rcGameRun( RcGame *g, u32 cycles, u32 joy, int autoPilot )
{
	g->subAcc += cycles;
	while ( g->subAcc >= STEP )
	{
		g->subAcc -= STEP;
		step( g, joy, autoPilot );
	}
}

// --- drawing ---------------------------------------------------------------------------

// ordered dots: level n of 16 lights the dots whose threshold is below n; a
// dot is two pixels wide (the VDC's pixels are narrow); fixed to the screen
static const u8 BAYER[ 4 ][ 4 ] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
static inline u8 dot( int lvl, int x, int y ) { return BAYER[ y & 3 ][ ( x >> 1 ) & 3 ] < lvl; }

static inline void span( u8 *row, s32 x0, s32 x1, int lvl, int y )
{
	x0 = imax( 0, x0 ); x1 = imin( RC_W, x1 );
	for ( s32 x = x0; x < x1; x ++ ) row[ x ] = dot( lvl, x, y );
}

// a screen row of the track: centre and half width (16.16 pixels), how far
// along the track (world units), its segment
struct Row { s32 cx, w; u32 z; u16 seg; u8 on; };

// a segment's edge on the screen, for the ships: near y, centre, scale, and
// the row below which nearer track hides it
struct SegP { s32 y, clip; s32 xc100, dx100; s32 zc; u8 on; };

static inline u8 scr( char ch )
{
	if ( ch >= 'a' && ch <= 'z' ) ch -= 32;
	if ( ch >= 'A' && ch <= 'Z' ) return (u8)( ch - 'A' + 1 );
	if ( ch == '@' ) return 0;
	if ( ch >= ' ' && ch <= '?' ) return (u8)ch;
	return ' ';
}

static void text( u8 *pix, int row, int col, const char *s )
{
	for ( int i = 0; s[ i ] && col + i < 80; i ++ )
	{
		const u8 *g = &R_FONT[ scr( s[ i ] ) * 8 ];
		for ( int r = 0; r < 8; r ++ )
			for ( int k = 0; k < 8; k ++ )
				pix[ ( row + r ) * RC_W + ( col + i ) * 8 + k ] = ( g[ r ] >> ( 7 - k ) ) & 1;
	}
}

static int slen( const char *s ) { int n = 0; while ( s[ n ] ) n ++; return n; }

// big letters, centred, on a black box: each of the font's pixels sx x sy
static void bigText( u8 *pix, int y, const char *s, int sx, int sy )
{
	int n = slen( s ), w = n * 8 * sx;
	int x0 = ( RC_W - w ) / 2;
	for ( int r = y - 3; r < y + 8 * sy + 3; r ++ )
		for ( int x = x0 - 8; x < x0 + w + 8; x ++ )
			if ( r >= RC_VIEWT && r < RC_VIEWB && x >= 0 && x < RC_W ) pix[ r * RC_W + x ] = 0;
	for ( int i = 0; i < n; i ++ )
	{
		const u8 *g = &R_FONT[ scr( s[ i ] ) * 8 ];
		for ( int r = 0; r < 8 * sy; r ++ )
			for ( int k = 0; k < 8 * sx; k ++ )
			{
				int yy = y + r, xx = x0 + i * 8 * sx + k;
				if ( yy >= RC_VIEWT && yy < RC_VIEWB && xx >= 0 && xx < RC_W )
					pix[ yy * RC_W + xx ] = ( g[ r / sy ] >> ( 7 - k / sx ) ) & 1;
			}
	}
}

// a picture (0 nothing, 1 black, 2 white, 3 grey, 4 an engine) drawn dw x dh
// with its top left at x0, y0; rows from clip down hidden
static void sprite( u8 *pix, const u8 *spr, int sw, int sh, s32 x0, s32 y0, s32 dw, s32 dh, s32 clip, int flick )
{
	for ( s32 dy = 0; dy < dh; dy ++ )
	{
		s32 y = y0 + dy;
		if ( y < RC_VIEWT || y >= clip || y >= RC_VIEWB ) continue;
		const u8 *src = &spr[ ( dy * sh / dh ) * sw ];
		u8 *row = &pix[ y * RC_W ];
		for ( s32 dx = 0; dx < dw; dx ++ )
		{
			s32 x = x0 + dx;
			if ( x < 0 || x >= RC_W ) continue;
			u8 v = src[ dx * sw / dw ];
			if ( !v ) continue;
			row[ x ] = v == 1 ? 0 : v == 2 ? 1 : v == 3 ? dot( 8, x, y ) : ( flick ? 1 : dot( 6, x, y ) );
		}
	}
}

static char *num( char *p, s32 v, int width, char pad )
{
	char t[ 12 ];
	int n = 0;
	do { t[ n ++ ] = '0' + v % 10; v /= 10; } while ( v );
	while ( n < width ) t[ n ++ ] = pad;
	while ( n ) *p ++ = t[ -- n ];
	*p = 0;
	return p;
}

static char *str( char *p, const char *s ) { while ( *s ) *p ++ = *s ++; *p = 0; return p; }

// m:ss.t
static char *timeStr( char *p, s32 ms )
{
	if ( ms < 0 ) return str( p, "-:--.-" );
	p = num( p, ms / 60000, 1, ' ' );
	*p ++ = ':';
	p = num( p, ( ms / 1000 ) % 60, 2, '0' );
	*p ++ = '.';
	return num( p, ( ms / 100 ) % 10, 1, '0' );
}

static const char *const PLACE[ 7 ] = { "", "1ST", "2ND", "3RD", "4TH", "5TH", "6TH" };

static void draw( RcPi *pi )
{
	RcGame *g = &pi->g;
	u8 *pix = pi->pix;
	// the still picture
	for ( u32 i = 0; i < RC_SCREEN; i ++ )
	{
		u8 b = ( pi->dbg & 16 ) ? 0 : R_BACK[ i ];
		u8 *q = &pix[ i * 8 ];
		for ( int k = 0; k < 8; k ++ ) q[ k ] = ( b >> ( 7 - k ) ) & 1;
	}

	// the track: segments near to far
	static Row rows[ RC_H ];
	static SegP segs[ DRAW + 1 ];
	for ( int y = 0; y < RC_H; y ++ ) rows[ y ].on = 0;
	RcShip *p = &g->s[ 0 ];
	// the camera: SHIPZ behind the player's ship (which is drawn where the track
	// is that far ahead), as high above the track as the ship is
	s32 zc = (s32)( ( p->z / FZ + TLW - SHIPZ ) % TLW );
	u32 base = (u32)zc / SEG;
	s32 frac = zc % SEG;
	s32 camX = p->x * ROADW / 4096 * pi->follow / 256;     // the camera: on the middle, or following
	s32 camY = CAMH + heightAt( zc + SHIPZ );
	s32 maxy = RC_VIEWB;
	s32 x100 = 0, dx100 = -R_CURVE[ base % R_NSEG ] * frac / SEG;
	for ( int i = 0; i < DRAW; i ++ )
	{
		u32 s = ( base + i ) % R_NSEG;
		s32 z1 = i * SEG - frac, z2 = z1 + SEG;
		segs[ i ].xc100 = x100;
		segs[ i ].dx100 = dx100;
		segs[ i ].clip = maxy;
		segs[ i ].on = 0;
		s32 xa = x100, xb = x100 + dx100;
		x100 += dx100;
		dx100 += R_CURVE[ s ];
		if ( z2 <= ZNEAR ) continue;
		s32 za = imax( z1, ZNEAR );
		s32 ya = heightAt( zc + za ) - camY, yb = heightAt( zc + z2 ) - camY;
		// 16.16 screen places
		s64 p1y = ( (s64)HORIZON << 16 ) - ( (s64)KY * ya << 16 ) / za;
		s64 p2y = ( (s64)HORIZON << 16 ) - ( (s64)KY * yb << 16 ) / z2;
		s64 p1x = ( (s64)320 << 16 ) + ( (s64)KX * ( xa / 100 - camX ) << 16 ) / za;
		s64 p2x = ( (s64)320 << 16 ) + ( (s64)KX * ( xb / 100 - camX ) << 16 ) / z2;
		s64 p1w = ( (s64)KX * ROADW << 16 ) / za;
		s64 p2w = ( (s64)KX * ROADW << 16 ) / z2;
		segs[ i ].y = (s32)( p1y >> 16 );
		segs[ i ].zc = za;
		segs[ i ].on = 1;
		if ( p2y >= (s64)maxy << 16 || p2y >= p1y ) continue;
		s32 yTop = imax( (s32)( ( p2y + 0xFFFF ) >> 16 ), RC_VIEWT );
		s32 yBot = (s32)imin( ( p1y + 0xFFFF ) >> 16, maxy );
		s64 dy = p1y - p2y;
		for ( s32 y = yTop; y < yBot; y ++ )
		{
			s64 t = ( ( (s64)y << 16 ) - p2y ) * 65536 / dy;       // 0 far .. 65536 near
			Row *r = &rows[ y ];
			r->cx = (s32)( p2x + ( ( p1x - p2x ) * t >> 16 ) );
			r->w = (s32)( p2w + ( ( p1w - p2w ) * t >> 16 ) );
			// how far: 1/z goes linearly down the screen
			s64 iz = ( ( (s64)65536 * 65536 / z2 ) * ( 65536 - t ) + ( (s64)65536 * 65536 / za ) * t ) >> 16;
			s32 zrow = iz > 0 ? (s32)( ( (s64)65536 * 65536 ) / iz ) : z2;
			r->z = (u32)( zc + zrow ) % TLW;
			r->seg = (u16)s;
			r->on = 1;
		}
		maxy = imin( maxy, yTop );
	}
	segs[ DRAW ].on = 0;

	for ( int y = RC_VIEWT; y < RC_VIEWB; y ++ )
	{
		Row *r = &rows[ y ];
		if ( !r->on ) continue;
		u8 *row = &pix[ y * RC_W ];
		s32 cx = r->cx, w = r->w;
		s32 a = ( cx - w + 0x8000 ) >> 16, b = ( cx + w + 0x8000 ) >> 16;
		u32 z = r->z;
		int lvl = pi->bands ? ( ( z / BANDLEN ) & 1 ? 9 : 5 ) : 7;
		if ( z < 140 )
		{
			// the line: squares
			s32 sq = imax( 1, ( w >> 16 ) / 5 );
			for ( s32 x = imax( 0, a ); x < imin( RC_W, b ); x ++ )
				row[ x ] = ( ( ( x - ( cx >> 16 ) + 4096 * sq ) / sq + z / 70 ) & 1 ) ? 1 : 0;
		} else
		if ( lvl != 7 )
		{
			// the bands on whole bytes only (a band moving on is one block fill);
			// the bytes by the rails keep the middle grey
			s32 ba = ( a + 7 ) & ~7, bb = b & ~7;
			if ( ba >= bb ) span( row, a, b, 7, y ); else
			{
				span( row, a, ba, 7, y );
				span( row, ba, bb, lvl, y );
				span( row, bb, b, 7, y );
			}
		} else
			span( row, a, b, lvl, y );
		int pad = ( pi->dbg & 4 ) ? 0 : R_PAD[ r->seg ];
		if ( pad )
		{
			// a boost pad: stripes across (a row of one byte: cheap to send)
			s32 lc = ( cx + (s32)( (s64)( pad - 2 ) * w * 141 / 256 ) ) >> 16;
			s32 ph = ( w * 62 / 256 ) >> 16;
			u8 v = ( z / 50 ) & 1;
			for ( s32 x = imax( 0, lc - ph ); x <= imin( RC_W - 1, lc + ph ); x ++ ) row[ x ] = v;
			if ( lc - ph >= 0 && lc - ph < RC_W ) row[ lc - ph ] = 1;
			if ( lc + ph >= 0 && lc + ph < RC_W ) row[ lc + ph ] = 1;
		}
		// the rails: narrow (a changed edge is a byte or two); solid with the
		// bands, else in dashes, solid and light grey (the speed)
		s32 rw = imax( 2 << 16, imin( 6 << 16, w / 14 ) );
		int solid = pi->bands || ( ( z / DASHLEN ) & 1 );
		s32 l0 = ( cx - w - rw + 0x8000 ) >> 16, r1 = ( cx + w + rw + 0x8000 ) >> 16;
		if ( solid )
		{
			for ( s32 x = imax( 0, l0 ); x < imin( RC_W, a ); x ++ ) row[ x ] = 1;
			for ( s32 x = imax( 0, b ); x < imin( RC_W, r1 ); x ++ ) row[ x ] = 1;
		} else
		{
			span( row, l0, a, 12, y );
			span( row, b, r1, 12, y );
		}
	}

	// the rivals, far to near
	int order[ RC_SHIPS ], no = 0;
	s32 dist[ RC_SHIPS ];
	for ( int k = 1; k < RC_SHIPS; k ++ )
	{
		s64 dz = g->s[ k ].z - ( p->z - (s64)SHIPZ * FZ );
		while ( dz < 0 ) dz += TL;
		while ( dz >= TL ) dz -= TL;
		if ( dz >= TL / 2 ) continue;
		s32 d = (s32)( dz / FZ );
		if ( d < SHIPZ - 250 || d >= ( DRAW - 1 ) * SEG ) continue;     // (behind the player: not drawn)
		dist[ k ] = d;
		int j = no ++;
		while ( j > 0 && dist[ order[ j - 1 ] ] < d ) { order[ j ] = order[ j - 1 ]; j --; }
		order[ j ] = k;
	}
	int flick = pi->frameNo & 1;
	if ( pi->dbg & 1 ) no = 0;
	for ( int j = 0; j < no; j ++ )
	{
		RcShip *s = &g->s[ order[ j ] ];
		s32 d = dist[ order[ j ] ];
		s32 zz = d + frac;                      // from the segment boundary behind the camera
		int i = zz / SEG;
		s32 f = zz % SEG;
		SegP *sp = &segs[ i ];
		s32 xc = ( sp->xc100 + sp->dx100 * f / SEG ) / 100;
		s32 wx = xc + s->x * ROADW / 4096 - camX;
		s32 wy = heightAt( zc + d ) + HOVER - camY;
		s32 sx = 320 + (s32)( (s64)KX * wx / d );
		s32 sy = HORIZON - (s32)( (s64)KY * wy / d );
		s32 dw = (s32)( (s64)KX * 540 / d );    // the ship: 540 world units wide
		if ( dw < 6 ) continue;
		// in steps: its size by about an eighth, across by whole bytes, so that a
		// ship keeping its distance changes no byte
		s32 q = 1;
		while ( q * 8 < dw ) q *= 2;
		dw = ( dw + q / 2 ) / q * q;
		s32 dh = imax( 1, dw * R_RIVAL_H / R_RIVAL_W );   // (the picture is already twice as wide)
		s32 x0 = ( sx - dw / 2 + 4 ) & ~7;
		sprite( pix, R_RIVAL, R_RIVAL_W, R_RIVAL_H, x0, sy - dh, dw, dh, sp->clip, 0 );
	}

	// the player's ship: leaning with the stick, shaken by a bump
	int pose = 2 + ( g->steer > 150 ? 2 : g->steer > 50 ? 1 : g->steer < -150 ? -2 : g->steer < -50 ? -1 : 0 );
	s32 shake = g->bump > 0 ? ( ( g->bump / 40 ) & 1 ? 3 : -3 ) : 0;
	// on a black backing out to the bytes' edges, so that the track moving
	// under it changes no byte the ship is in
	const u8 *sh = &R_SHIP[ pose * R_SHIP_W * R_SHIP_H ];
	s32 sy0 = RC_VIEWB - R_SHIP_H - 3;
	s32 sxc = RC_W / 2;
	Row *sr = &rows[ sy0 + R_SHIP_H - 1 ];
	if ( sr->on )
		sxc = ( sr->cx >> 16 ) + (s32)( (s64)p->x * ( sr->w >> 16 ) / 4096 );
	sxc = ( sxc + pi->shipQ / 2 ) / pi->shipQ * pi->shipQ;
	s32 sx0 = sxc - R_SHIP_W / 2 + shake;
	for ( s32 y = 0; y < R_SHIP_H; y ++ )
	{
		s32 l = R_SHIP_W, r = -1;
		for ( s32 x = 0; x < R_SHIP_W; x ++ )
			if ( sh[ y * R_SHIP_W + x ] ) { if ( x < l ) l = x; r = x; }
		if ( r < 0 ) continue;
		s32 bl = ( ( sx0 + l ) & ~7 ), br = ( ( sx0 + r ) | 7 ) + 1;
		for ( s32 x = imax( 0, bl ); x < imin( RC_W, br ); x ++ ) pix[ ( sy0 + y ) * RC_W + x ] = 0;
	}
	sprite( pix, sh, R_SHIP_W, R_SHIP_H, sx0, sy0, R_SHIP_W, R_SHIP_H, RC_VIEWB, p->boost > 0 && flick );

	// messages
	char t[ 96 ], *q;
	if ( pi->paused )
		bigText( pix, 30, "PAUSED", 4, 2 ); else
	if ( g->state == RC_TITLE )
	{
		bigText( pix, 22, "RINGRUNNER", 4, 2 );
		bigText( pix, 46, "FIRE TO RACE   F1 BANDS   SPACE PAUSE", 1, 1 );
	} else
	if ( g->state == RC_COUNT )
	{
		t[ 0 ] = '3' - g->stateMs / 1000; t[ 1 ] = 0;
		bigText( pix, 24, t, 6, 3 );
	} else
	if ( g->state == RC_RACE )
	{
		if ( g->stateMs < 800 )
			bigText( pix, 24, "GO!", 6, 3 ); else
		if ( p->lap >= 1 && g->raceMs - g->lapStart < 1500 )
		{
			if ( p->lap == RC_LAPS - 1 )
				bigText( pix, 30, "FINAL LAP", 4, 2 );
			else
			{
				q = str( t, "LAP " );
				num( q, p->lap + 1, 1, ' ' );
				bigText( pix, 30, t, 4, 2 );
			}
		}
	} else
	if ( g->state == RC_DONE )
	{
		q = str( t, "FINISHED " );
		str( q, PLACE[ g->finishPlace ] );
		bigText( pix, 22, t, 4, 2 );
		q = str( t, "TIME " );
		q = timeStr( q, p->done );
		q = str( q, "   BEST LAP " );
		q = timeStr( q, g->bestLap );
		q = str( q, "   FIRE TO RACE AGAIN" );
		bigText( pix, 46, t, 1, 1 );
	}

	// the panel
	const int PR = RC_PANEL + 6;         // the panel's text row
	q = str( t, "LAP " );
	q = num( q, imax( 1, imin( RC_LAPS, p->lap + 1 ) ), 1, ' ' );
	q = str( q, "/3" );
	text( pix, PR, 1, t );
	q = str( t, "TIME " );
	timeStr( q, g->state == RC_RACE ? g->raceMs - g->lapStart : g->state == RC_DONE ? p->done : 0 );
	text( pix, PR, 11, t );
	q = str( t, "BEST " );
	timeStr( q, g->bestLap );
	text( pix, PR, 25, t );
	q = str( t, "SPEED " );
	num( q, p->v / 30, 3, ' ' );
	text( pix, PR, 39, t );
	q = str( t, "POS " );
	q = num( q, g->place, 1, ' ' );
	str( q, "/6" );
	text( pix, PR, 52, t );
	text( pix, PR, 62, pi->bands ? "BANDS" : "     " );
	q = str( t, "FPS " );
	if ( pi->fps >= 0 ) num( q, pi->fps, 2, ' ' ); else str( q, "  " );
	text( pix, PR, 69, t );
	text( pix, PR, 76, pi->autoPilot ? "AUTO" : "PI  " );
	// the speed: a bar under the text (boost beyond the mark)
	s32 bar = p->v * 304 / VBOOST;
	for ( int y = RC_PANEL + 16; y < RC_PANEL + 19; y ++ )
		for ( s32 x = 0; x < 304; x ++ )
			pix[ y * RC_W + 8 + x ] = x < bar ? 1 : ( x == VMAX * 304 / VBOOST ? 1 : 0 );
}

// --- the stream ------------------------------------------------------------------------

#define BRIDGE      2
#define MIN_FILL    3
#define MAX_LIT     16
#define LINES       312                 // the VDC's lines a frame (PAL): 200 shown, 112 blank
#define MARGIN      256                 // cycles kept from the beam, either side (2 rows)
#define NOOP_CYC    64                  // the client's no-op ($FF $3F $00): its time
#define GATE_SLACK  1500                // a gate where the writes are this near the beam
#define SYNC_EVERY  100                 // frames between two that start at a blank (to measure)

static inline u32 lit( u8 *out, u32 n, const u8 *l, u32 nl )
{
	if ( nl )
	{
		out[ n ++ ] = (u8)nl;
		for ( u32 i = 0; i < nl; i ++ ) out[ n ++ ] = l[ i ];
	}
	return n;
}

// The C128's time on the stream, in its cycles (2 MHz, the Pi's clock): the
// client's own instructions (skaccel/client.s) and the VDC's "busy" after each
// access (85 cycles in the visible rows, 12 in the blank: vdctime.py's "real";
// a block fill a cycle and a half a byte more), by the blanks the Pi has seen.
struct Clk
{
	u64 t, ready;                       // the client, the VDC: when each is free
	u64 fref, period, blank;            // a blank's start, the VDC's frame, its blank
};

static inline void vdcAccess( Clk *c, u32 at, u32 after, u32 extra = 0 )
{
	u64 tw = c->t + at;
	// (its wait loop, bit and bpl, sees "ready" up to 7 cycles late; then bpl, sta)
	if ( tw < c->ready + 11 ) tw = c->ready + 11;
	u64 ph = c->fref && tw >= c->fref ? ( tw - c->fref ) % c->period : 0;
	c->ready = tw + ( ph < c->blank ? 12 : 85 ) + extra;
	c->t = tw + after;
}
// the client's paths, counted from its "jmp cmd" (skaccel/client.s)
static inline void clkLit( Clk *c, u32 n ) { c->t += 16; while ( n -- ) vdcAccess( c, 12, 7 ); }
static inline void clkAddr( Clk *c, int both )
{
	if ( both ) { c->t += 36; vdcAccess( c, 9, 11 ); } else c->t += 33;
	vdcAccess( c, 9, 7 );
}
static inline void clkFill( Clk *c, u32 run )
{
	c->t += 34;
	vdcAccess( c, 9, 7 );
	vdcAccess( c, 9, 7, run * 3 / 2 );
}

// The commands that make the VDC hold want, from shadow, appended at out[n];
// the new n, or 0xFFFFFFFF if they would not fit.
//
// The VDC has one bitmap, so a frame is drawn where the beam shows it. Each
// row is written after the beam has shown it in field j0 and before it
// shows it again in field j0 + 1: field j0 shows the frame before, field
// j0 + 1 this one, whole, never half and half. The frame starts at "start"
// (the C128 done with the one before); before a row the beam has not passed
// yet, a gate ($FF $3F $00, which does nothing): the Pi gives the client
// that no-op again and again until the time (kernel_game.cpp's FIQ, from
// pi->gpos and pi->gat). pi->late counts the rows the time model says would
// be written after the beam had come round again (then j0 + 1 is tried).
static u32 encode( RcPi *pi, u8 *out, u32 n, u32 outMax, u64 start, s64 j0, int timed )
{
	u8 *want = pi->want, *shadow = pi->shadow;
	u16 *list = pi->list;
	u32 nc = 0;
	for ( u32 a = 0; a < RC_SCREEN; a ++ )
		if ( !pi->known || shadow[ a ] != want[ a ] )
			list[ nc ++ ] = (u16)a;
	pi->changed = nc;
	Clk ck;
	ck.t = ck.ready = start;
	ck.fref = pi->fref;
	ck.period = pi->period;
	ck.blank = pi->period * ( LINES - 200 ) / LINES;
	u64 rowT = pi->period / LINES;
	u64 vis0 = pi->fref + (u64)j0 * pi->period + ck.blank;     // field j0's first row
	// the bytes before (the set-up, the sounds): their time
	ck.t += n * 16;
	s32 addr = -1;
	u32 acc = 0, late = 0, ng = 0;
	u32 i = 0;
	while ( i < nc )
	{
		u32 j = i;
		while ( j + 1 < nc )
		{
			u32 a = list[ j ] + 1, b = list[ j + 1 ];
			u32 jump = ( a >> 8 ) == ( b >> 8 ) ? 1 : 2;
			if ( b - a > ( jump < BRIDGE ? jump : BRIDGE ) ) break;
			j ++;
		}
		u32 lo = list[ i ], hi = list[ j ];
		i = j + 1;
		if ( n + 3 + 3 + ( hi - lo + 1 ) * ( MAX_LIT + 1 ) / MAX_LIT + 2 + 1 > outMax )
			return 0xFFFFFFFF;
		if ( timed )
		{
			// the beam past this row before the first write here: a gate
			// (also where the model says it is past, but only just: the model
			// is not exact. The frame's first write waits for its start too:
			// a frame is never begun early)
			u64 open = vis0 + ( lo / 80 ) * rowT + MARGIN;
			if ( ng == 0 && open < start ) open = start;
			if ( ( ng == 0 || ck.t < open + GATE_SLACK ) && ng < RC_MAXGATES )
			{
				pi->gpos[ ng ] = n;
				pi->gat[ ng ] = open;
				ng ++;
				out[ n ++ ] = 0xFF; out[ n ++ ] = 0x3F; out[ n ++ ] = 0;
				if ( ck.t < open ) ck.t = open;
				ck.t += NOOP_CYC;
			}
		}
		if ( addr != (s32)lo )
		{
			int k = 2;
			if ( addr >= 0 && ( (u32)addr >> 8 ) == ( lo >> 8 ) )
			{
				out[ n ++ ] = 0xFD;
				out[ n ++ ] = lo & 255;
				k = 1;
			} else
			{
				out[ n ++ ] = 0xFE;
				out[ n ++ ] = lo >> 8;
				out[ n ++ ] = lo & 255;
			}
			acc += k;
			clkAddr( &ck, k == 2 );
		}
		const u8 *data = &want[ lo ];
		u32 len = hi + 1 - lo, k = 0;
		u8 l[ MAX_LIT ];
		u32 nl = 0;
		while ( k < len )
		{
			u32 run = 1;
			while ( k + run < len && data[ k + run ] == data[ k ] && run < 125 ) run ++;
			if ( run >= MIN_FILL )
			{
				if ( nl ) clkLit( &ck, nl );
				n = lit( out, n, l, nl );
				nl = 0;
				out[ n ++ ] = 0x7E + run;
				out[ n ++ ] = data[ k ];
				k += run;
				acc += 2;
				clkFill( &ck, run );
			} else
			{
				l[ nl ++ ] = data[ k ];
				if ( nl == MAX_LIT )
				{
					clkLit( &ck, nl );
					n = lit( out, n, l, nl );
					nl = 0;
				}
				k ++;
				acc ++;
			}
		}
		if ( nl ) clkLit( &ck, nl );
		n = lit( out, n, l, nl );
		for ( u32 a = lo; a <= hi; a ++ ) shadow[ a ] = want[ a ];
		addr = hi + 1;
		// done before the beam shows this row again?
		if ( timed && ck.ready + MARGIN > vis0 + pi->period + ( hi / 80 ) * rowT ) late ++;
	}
	// a frame with nothing to write still waits for its field: the next one is
	// drawn for the field after (no frame runs ahead of the beam)
	if ( timed && ng == 0 && n + 3 < outMax )
	{
		u64 open = vis0 + MARGIN;
		if ( open < start ) open = start;
		pi->gpos[ ng ] = n;
		pi->gat[ ng ] = open;
		ng ++;
		out[ n ++ ] = 0xFF; out[ n ++ ] = 0x3F; out[ n ++ ] = 0;
		if ( ck.t < open ) ck.t = open;
		ck.t += NOOP_CYC;
	}
	pi->ngates = ng;
	pi->accesses = acc;
	pi->late = late;
	pi->endAt = ck.ready > ck.t ? ck.ready : ck.t;
	return n;
}

// the SID: a register (the client's $FF with $40 + the register)
static u32 sid( RcPi *pi, u8 *out, u32 n, int r, u8 v )
{
	if ( pi->sidKnown && pi->sid[ r ] == v ) return n;
	pi->sid[ r ] = v;
	out[ n ++ ] = 0xFF; out[ n ++ ] = 0x40 + r; out[ n ++ ] = v;
	return n;
}

static u32 sounds( RcPi *pi, u8 *out, u32 n )
{
	RcGame *g = &pi->g;
	if ( !pi->sidKnown )
	{
		for ( int r = 0; r < 25; r ++ ) pi->sid[ r ] = 0xFF;
		n = sid( pi, out, n, 24, 0x0F );            // the volume
		n = sid( pi, out, n, 2, 0x00 ); n = sid( pi, out, n, 3, 0x08 );     // the engine: a pulse
		n = sid( pi, out, n, 5, 0x00 ); n = sid( pi, out, n, 6, 0xA0 );
		n = sid( pi, out, n, 12, 0x09 ); n = sid( pi, out, n, 13, 0x00 );   // the noise: a knock
		n = sid( pi, out, n, 7, 0x00 ); n = sid( pi, out, n, 8, 0x0C );
		n = sid( pi, out, n, 19, 0x0A ); n = sid( pi, out, n, 20, 0x00 );   // the beeps
		n = sid( pi, out, n, 11, 0x80 ); n = sid( pi, out, n, 18, 0x10 );
		n = sid( pi, out, n, 4, 0x40 );
		pi->sidKnown = 1;
	}
	// the engine: its pitch with the speed, quiet when paused or on the title
	int on = !pi->paused && g->state != RC_TITLE;
	u32 f = 700 + g->s[ 0 ].v / 12;
	n = sid( pi, out, n, 0, f & 255 );
	n = sid( pi, out, n, 1, f >> 8 );
	n = sid( pi, out, n, 4, on ? 0x41 : 0x40 );
	u32 ev = g->sounds;
	g->sounds = 0;
	if ( pi->paused ) ev = 0;
	if ( ev & 1 )
	{
		n = sid( pi, out, n, 11, 0x80 );
		n = sid( pi, out, n, 11, 0x81 );
		pi->noiseOff = 3;
	} else
	if ( pi->noiseOff && -- pi->noiseOff == 0 )
		n = sid( pi, out, n, 11, 0x80 );
	if ( ev & ( 4 | 8 | 16 | 2 ) )
	{
		u32 bf = ( ev & 8 ) ? 0x3800 : ( ev & 16 ) ? 0x2C00 : ( ev & 2 ) ? 0x4800 : 0x1C00;
		n = sid( pi, out, n, 14, bf & 255 );
		n = sid( pi, out, n, 15, bf >> 8 );
		n = sid( pi, out, n, 18, 0x10 );
		n = sid( pi, out, n, 18, 0x11 );
	}
	return n;
}

void rcPiInit( RcPi *pi, int pilot )
{
	zero( pi, sizeof( *pi ) );
	rcGameInit( &pi->g );
	pi->pilot = pilot;
	pi->bands = 1;
	pi->fps = -1;
	pi->follow = 0;
	pi->shipQ = 8;
	pi->period = 40000;
	pi->period16 = 40000 * 16;
}

void rcPiInput( RcPi *pi, u32 joy, u32 keys )
{
	pi->joyOr |= joy;
	pi->keysOr |= keys;
	u32 press = keys & ~pi->keysLast;
	pi->keysLast = keys;
	if ( press & RC_KEY_SPACE ) pi->paused ^= 1;
	if ( press & RC_KEY_F1 ) pi->bands ^= 1;
}

// the C128 between two frames: it reads the stick and the keys, asks for the next
#define REQ_CYC     400

u32 rcPiFrame( RcPi *pi, u64 now, u8 *out, u32 outMax )
{
	RcGame *g = &pi->g;
	u32 joy = pi->joyOr;
	if ( joy || pi->keysOr )
	{
		pi->lastInput = now;
		pi->inputSeen = 1;
	}
	pi->joyOr = pi->keysOr = 0;
	pi->autoPilot = pi->pilot || !pi->inputSeen || now - pi->lastInput > RC_AUTO_IDLE;

	// fire starts a race (from the title, or after the finish)
	u32 firePress = ( joy & RC_FIRE ) && !( pi->fireLast & RC_FIRE );
	pi->fireLast = joy;
	if ( !pi->autoPilot && firePress && !pi->paused &&
		( g->state == RC_TITLE || ( g->state == RC_DONE && g->stateMs > 1500 ) ) )
		rcGameStart( g );
	if ( pi->autoPilot && g->state == RC_DONE && g->stateMs > 6000 )
		g->state = RC_TITLE;

	// when this frame starts: the C128 is just starting the one handed over now,
	// which takes lastDur. Now and then a frame starts with $FC instead (at the
	// next blank: its time measures the blanks, rcPiFlip)
	int first = !pi->known;
	int timed = pi->fref != 0 && !first;
	u64 start = now + pi->lastDur + REQ_CYC;
	int sync = !timed || pi->flips < 3 || ++ pi->sinceSync >= SYNC_EVERY;
	u64 blank = pi->period * ( LINES - 200 ) / LINES;
	s64 j0 = 0;
	u64 shown = start;
	if ( timed )
	{
		if ( sync )
		{
			// the first blank to begin after it gets there
			start = pi->fref + pi->period * ( ( start - pi->fref ) / pi->period + 1 );
			pi->sinceSync = 0;
		}
		// the field whose beam has begun by then: it shows the frame before;
		// the next one shows this frame
		j0 = start >= pi->fref + blank ? (s64)( ( start - pi->fref - blank ) / pi->period ) : -1;
		// a field a frame at most: a frame shown with the field after the last
		// one's (the C128 waits at the gates: nothing new to draw sooner)
		if ( pi->j0set && j0 <= pi->lastJ0 ) j0 = pi->lastJ0 + 1;
		shown = pi->fref + (u64)( j0 + 1 ) * pi->period + blank;
	}

	// the game up to when the frame is on show (at most 100 ms at once)
	if ( !pi->tset ) { pi->tprev = shown; pi->tset = 1; }
	u64 dt = shown > pi->tprev ? shown - pi->tprev : 0;
	if ( shown > pi->tprev ) pi->tprev = shown;
	if ( dt > 200000 ) dt = 200000;
	if ( !pi->paused ) rcGameRun( g, (u32)dt, joy, pi->autoPilot );

	if ( first ) pi->sidKnown = 0;
	pi->sndLen = sounds( pi, pi->snd, 0 );     // (sent with whichever try is kept)
	for ( u32 a = 0; a < RC_SCREEN; a ++ ) pi->keep[ a ] = pi->shadow[ a ];
	u32 n = 0;
	for ( int tries = 0; ; tries ++ )
	{
		draw( pi );
		for ( u32 a = 0; a < RC_SCREEN; a ++ )
		{
			const u8 *q = &pi->pix[ a * 8 ];
			pi->want[ a ] = (u8)( q[ 0 ] << 7 | q[ 1 ] << 6 | q[ 2 ] << 5 | q[ 3 ] << 4 |
				q[ 4 ] << 3 | q[ 5 ] << 2 | q[ 6 ] << 1 | q[ 7 ] );
		}
		n = 0;
		if ( first )
		{
			out[ n ++ ] = 0xFF; out[ n ++ ] = 24; out[ n ++ ] = 0x20;   // block fill, not copy; not reversed
		}
		if ( sync ) out[ n ++ ] = 0xFC;
		pi->syncPos = sync ? n - 1 : RC_NOSYNC;
		for ( u32 i = 0; i < pi->sndLen; i ++ ) out[ n ++ ] = pi->snd[ i ];
		n = encode( pi, out, n, outMax - 1, start, j0, timed );
		if ( n == 0xFFFFFFFF )
		{
			pi->known = 0;
			pi->ngates = 0;
			return 0;
		}
		// too much to be done before the beam comes round: a field later (the
		// game a field on, drawn again)
		if ( !timed || pi->late == 0 || tries == 2 || pi->paused ) break;
		for ( u32 a = 0; a < RC_SCREEN; a ++ ) pi->shadow[ a ] = pi->keep[ a ];
		pi->g.sounds = 0;
		j0 ++;
		shown += pi->period;
		rcGameRun( g, (u32)pi->period, joy, pi->autoPilot );
		pi->tprev += pi->period;
		pi->retries ++;
	}
	if ( pi->late ) pi->lateFrames ++;
	out[ n ++ ] = 0;
	pi->known = 1;
	pi->frameNo ++;
	pi->lastDur = timed ? pi->endAt - ( now + pi->lastDur + REQ_CYC ) : 3 * pi->period;
	if ( (s64)pi->lastDur < 0 ) pi->lastDur = 0;
	pi->shownAt = shown;
	pi->startAt = start;
	if ( timed ) { pi->lastJ0 = j0; pi->j0set = 1; }
	return n;
}

void rcPiFlip( RcPi *pi, u64 at )
{
	if ( pi->fref && at > pi->fref )
	{
		// the VDC's frame: from two blanks k frames apart. k from the frame known so
		// far; a measure far from it is not taken (a k counted wrong)
		u64 d = at - pi->fref;
		u64 k = ( d + pi->period / 2 ) / pi->period;
		if ( k >= 1 && k <= 400 )
		{
			s64 per = (s64)( ( d * 16 + k / 2 ) / k );          // (in 1/16 cycles)
			s64 old = (s64)pi->period16;
			s64 dev = per > old ? per - old : old - per;
			if ( pi->flips < 3 ? dev < old / 25 : dev < old / 200 )
			{
				pi->period16 = pi->flips < 3 ? (u64)per : (u64)( ( old * 3 + per ) / 4 );
				pi->period = ( pi->period16 + 8 ) / 16;
				pi->flips ++;
			}
		}
		// (lastJ0 is counted from fref: from the new one now)
		if ( pi->j0set ) pi->lastJ0 -= (s64)( ( d + pi->period / 2 ) / pi->period );
	}
	pi->fref = at;
}

#ifdef SKGAME_HOST
// --- for the tests on a PC (tools/racetest.py, through ctypes) ------------------
extern "C" {
u32 rc_pi_size( void ) { return sizeof( RcPi ); }
void rc_pi_init( RcPi *pi, int pilot ) { rcPiInit( pi, pilot ); }
void rc_pi_input( RcPi *pi, u32 joy, u32 keys ) { rcPiInput( pi, joy, keys ); }
u32 rc_pi_frame( RcPi *pi, u64 now, u8 *out, u32 outMax ) { return rcPiFrame( pi, now, out, outMax ); }
const u8 *rc_pi_shadow( RcPi *pi ) { return pi->shadow; }
const u8 *rc_pi_want( RcPi *pi ) { return pi->want; }
void rc_pi_set_fps( RcPi *pi, s32 fps ) { pi->fps = fps; }
void rc_pi_set_bands( RcPi *pi, int b ) { pi->bands = b; }
void rc_pi_set_cam( RcPi *pi, int follow, int q ) { pi->follow = follow; pi->shipQ = q; }
void rc_pi_flip( RcPi *pi, u64 at ) { rcPiFlip( pi, at ); }
void rc_pi_set_dbg( RcPi *pi, int d ) { pi->dbg = d; }
void rc_pi_start( RcPi *pi ) { rcGameStart( &pi->g ); }
u32 rc_pi_ngates( RcPi *pi ) { return pi->ngates; }
const u32 *rc_pi_gpos( RcPi *pi ) { return pi->gpos; }
const u64 *rc_pi_gat( RcPi *pi ) { return pi->gat; }
u32 rc_pi_syncpos( RcPi *pi ) { return pi->syncPos; }
u64 rc_pi_shown( RcPi *pi ) { return pi->shownAt; }
u64 rc_pi_endat( RcPi *pi ) { return pi->endAt; }
u64 rc_pi_startat( RcPi *pi ) { return pi->startAt; }
u32 rc_pi_late_frames( RcPi *pi ) { return pi->lateFrames; }
// numbers: state, lap, place, speed, changed, gates, accesses, estimated us, steps, race ms, finish place, best lap
void rc_pi_numbers( RcPi *pi, s32 *v )
{
	RcGame *g = &pi->g;
	v[ 0 ] = g->state; v[ 1 ] = g->s[ 0 ].lap; v[ 2 ] = g->place; v[ 3 ] = g->s[ 0 ].v;
	v[ 4 ] = pi->changed; v[ 5 ] = pi->ngates; v[ 6 ] = pi->accesses; v[ 7 ] = (s32)( pi->lastDur / 2 );
	v[ 8 ] = g->steps; v[ 9 ] = g->raceMs; v[ 10 ] = g->finishPlace; v[ 11 ] = g->bestLap;
	v[ 12 ] = g->s[ 0 ].x; v[ 13 ] = pi->autoPilot; v[ 14 ] = pi->late; v[ 15 ] = pi->retries;
}
}
#endif
