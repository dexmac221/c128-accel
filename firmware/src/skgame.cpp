/*
 skgame.cpp

 SKGAME: STARWAKE on the Raspberry Pi (see skgame.h). The game is
 starwake/ref.py line for line; Python's >> on negative numbers is the
 arithmetic shift, as gcc's is; its // floors, as fdiv() does here.

 GNU GPL version 3.
*/
#include "skgame.h"
#include "skgame_data.h"        // made by tools/mkgame.py

#if G_NOBJ != SK_NOBJ || G_NSTARS != SK_NSTARS || G_VIEWW != SK_VW || G_VIEWH != SK_VH
#error "skgame.h does not match the game's tables"
#endif

#define R24 0x20                // the VDC's R24 as the KERNAL leaves it (fill, not copy)
#define BRIDGE 2
#define MIN_FILL 3
#define MAX_LIT 16

static inline s32 iabs( s32 v ) { return v < 0 ? -v : v; }
static inline s32 imin( s32 a, s32 b ) { return a < b ? a : b; }
static inline s32 imax( s32 a, s32 b ) { return a > b ? a : b; }
static inline s32 clamp( s32 v, s32 lo, s32 hi ) { return v < lo ? lo : v > hi ? hi : v; }
static inline s64 fdiv( s64 a, s64 b ) { s64 q = a / b; if ( ( a % b ) != 0 && ( ( a < 0 ) != ( b < 0 ) ) ) q --; return q; }

static void zero( void *p, u32 n ) { u8 *b = (u8 *)p; while ( n -- ) *b ++ = 0; }

// --- ref.py's helpers --------------------------------------------------------

static inline s32 tmul( s32 a, s32 b )
{
	return G_TQ[ ( a + b ) & 255 ] - G_TQ[ ( b - a ) & 255 ];
}

static inline s32 ms( s32 a, s32 v ) { return ( a * v ) >> 8; }
static inline s32 ax8( s32 v ) { return clamp( v >> 8, -64, 63 ); }
static inline s32 sh14( s64 s ) { return (s32)( s >> 14 ); }

static s32 ramp( s32 v, s32 toward, s32 step, s32 top )
{
	if ( toward > 0 ) return imin( v + step, top );
	if ( toward < 0 ) return imax( v - step, -top );
	return v > 0 ? imax( v - step, 0 ) : imin( v + step, 0 );
}

// project: 1 and the screen's x, y, or 0
static int project( s32 cx, s32 cy, s32 cz, s32 *ox, s32 *oy )
{
	if ( cz < G_ZNEAR ) return 0;
	s32 s = 0, zz = cz;
	while ( zz >= 256 ) { zz >>= 1; s ++; }
	s32 ax = iabs( cx ) >> s, ay = iabs( cy ) >> s;
	if ( ax >= 1024 || ay >= 1024 ) return 0;
	s32 xo = ( ax * G_RZ[ zz - 128 ] ) >> 7;
	s32 yo = ( ay * G_RY[ zz - 128 ] ) >> 7;
	*ox = cx >= 0 ? G_CX + xo : G_CX - xo;
	*oy = cy >= 0 ? G_CY - yo : G_CY + yo;
	return 1;
}

static inline s32 code( s32 x, s32 y )
{
	return ( x < 0 ) | ( ( x > G_W - 1 ) << 1 ) | ( ( y < 0 ) << 2 ) | ( ( y > G_VIEWH - 1 ) << 3 );
}

static void search( s32 lx, s32 ly, s32 hx, s32 hy, s32 *ox, s32 *oy )
{
	for ( ;; )
	{
		s32 mx = ( lx + hx ) >> 1, my = ( ly + hy ) >> 1;
		if ( ( mx == lx && my == ly ) || ( mx == hx && my == hy ) )
		{
			*ox = lx; *oy = ly;
			return;
		}
		if ( code( mx, my ) == 0 ) { lx = mx; ly = my; } else { hx = mx; hy = my; }
	}
}

// clip: 1 and the line within the view, or 0
static int clip( s32 *x1, s32 *y1, s32 *x2, s32 *y2 )
{
	s32 c1 = code( *x1, *y1 ), c2 = code( *x2, *y2 );
	if ( c1 & c2 ) return 0;
	if ( c1 == 0 && c2 == 0 ) return 1;
	s32 ix, iy;
	if ( c1 == 0 ) { ix = *x1; iy = *y1; } else
	if ( c2 == 0 ) { ix = *x2; iy = *y2; } else
	{
		s32 ax = *x1, ay = *y1, bx = *x2, by = *y2;
		for ( ;; )
		{
			s32 mx = ( ax + bx ) >> 1, my = ( ay + by ) >> 1;
			s32 cm = code( mx, my );
			if ( cm == 0 ) { ix = mx; iy = my; break; }
			if ( ( mx == ax && my == ay ) || ( mx == bx && my == by ) ) return 0;
			if ( cm & code( ax, ay ) ) { ax = mx; ay = my; } else { bx = mx; by = my; }
		}
	}
	if ( c1 ) search( ix, iy, *x1, *y1, x1, y1 );
	if ( c2 ) search( ix, iy, *x2, *y2, x2, y2 );
	return 1;
}

// a pixel lit, or (dark: the filled view's creases) put out
static inline void plot( u8 *buf, s32 x, s32 y, int dark = 0 )
{
	if ( x < 0 || x >= G_W || y < 0 || y >= G_VIEWH ) return;     // (never, as in ref.py)
	if ( dark )
		buf[ y * G_VIEWW + ( x >> 3 ) ] &= ~( 0x80 >> ( x & 7 ) ); else
		buf[ y * G_VIEWW + ( x >> 3 ) ] |= 0x80 >> ( x & 7 );
}

static void line( u8 *buf, s32 x1, s32 y1, s32 x2, s32 y2, int dark = 0 )
{
	if ( x1 > x2 ) { s32 t = x1; x1 = x2; x2 = t; t = y1; y1 = y2; y2 = t; }
	s32 dx = x2 - x1;
	if ( dx > 255 )
	{
		s32 mx = ( x1 + x2 ) >> 1, my = ( y1 + y2 ) >> 1;
		line( buf, x1, y1, mx, my, dark );
		line( buf, mx, my, x2, y2, dark );
		return;
	}
	s32 dy = y2 - y1;
	s32 sy = dy >= 0 ? 1 : -1;
	s32 ady = iabs( dy );
	s32 x = x1, y = y1;
	if ( dx >= ady )
	{
		s32 err = dx >> 1;
		for ( s32 i = 0; i <= dx; i ++ )
		{
			plot( buf, x, y, dark );
			err -= ady;
			if ( err < 0 ) { y += sy; err += dx; }
			x ++;
		}
	} else
	{
		s32 err = ady >> 1;
		for ( s32 i = 0; i <= ady; i ++ )
		{
			plot( buf, x, y, dark );
			err -= dx;
			if ( err < 0 ) { x ++; err += ady; }
			y += sy;
		}
	}
}

static u32 rngNext( SkScene *sc )
{
	u32 s = sc->rng;
	s ^= ( s << 7 ) & 0xFFFF;
	s ^= s >> 9;
	s ^= ( s << 8 ) & 0xFFFF;
	sc->rng = s;
	return s;
}

static inline const s32 *gameObj( int i ) { return &G_GAME[ i * 23 ]; }
// G_GAME's fields
#define GO_MODEL 0
#define GO_POS 1
#define GO_AXES 4
#define GO_SPD 13
#define GO_RA 14
#define GO_RB 15
#define GO_RND 16
#define GO_BASE 17
#define GO_MASK 18
#define GO_HP 19
#define GO_RAD 20
#define GO_AIR 21
#define GO_AIP 22

// --- the scene (ref.Scene) ---------------------------------------------------

static void restart( SkScene *sc )
{
	for ( int i = 0; i < SK_NOBJ; i ++ )
	{
		const s32 *o = gameObj( i );
		for ( int c = 0; c < 3; c ++ ) sc->v[ i ][ c ] = o[ GO_POS + c ];
		for ( int c = 0; c < 9; c ++ ) sc->v[ i ][ 3 + c ] = o[ GO_AXES + c ];
		sc->spd[ i ] = o[ GO_SPD ];
		sc->ra[ i ] = o[ GO_RA ];
		sc->rb[ i ] = o[ GO_RB ];
		sc->hp[ i ] = o[ GO_HP ];
		sc->exp[ i ] = 0;
		sc->cool[ i ] = 0;
	}
	sc->roll = sc->pitch = 0;
	sc->speed = G_SPEED0;
	sc->tidyi = sc->tick = 0;
	sc->energy = G_ENERGY0;
	sc->kills = 0;
	sc->lcool = sc->regen = 0;
	sc->dead = sc->deadt = 0;
}

static void newstar( SkScene *sc, s32 *st )
{
	if ( sc->speed >= 4 )
	{
		u32 r = rngNext( sc );
		s32 x = ( r & 0x7F ) + 16;
		if ( r & 0x80 ) x = -x;
		r = rngNext( sc );
		s32 y = ( r & 0x7F ) + 16;
		if ( r & 0x80 ) y = -y;
		st[ 0 ] = x; st[ 1 ] = y;
	} else
	{
		st[ 0 ] = (s32)( rngNext( sc ) & 0x7FF ) - 1024;
		st[ 1 ] = (s32)( rngNext( sc ) & 0x3FF ) - 512;
	}
}

void skSceneInit( SkScene *sc, int cull )
{
	zero( sc, sizeof( *sc ) );
	sc->cull = cull;
	sc->rng = 0xACE1;
	sc->lasnow = 0;
	restart( sc );
	for ( int i = 0; i < SK_NSTARS; i ++ )
		newstar( sc, sc->stars[ i ] );
}

static void controls( SkScene *sc, u32 joy, u32 keys )
{
	sc->roll = ramp( sc->roll, ( joy & SK_RIGHT ? 1 : 0 ) - ( joy & SK_LEFT ? 1 : 0 ), G_RSTEP, G_RMAX );
	sc->pitch = ramp( sc->pitch, ( joy & SK_DOWN ? 1 : 0 ) - ( joy & SK_UP ? 1 : 0 ), G_RSTEP, G_PMAX );
	if ( keys & SK_KEY_A )
		sc->speed = imin( sc->speed + 1, G_SMAX ); else
	if ( keys & SK_KEY_Z )
		sc->speed = imax( sc->speed - 1, 0 );
}

static inline void minsky( s32 *v, int p, int q, s32 a )
{
	v[ p ] -= ms( a, v[ q ] );
	v[ q ] += ms( a, v[ p ] );
}

static void shoot( SkScene *sc, u32 joy )
{
	if ( sc->lcool ) sc->lcool --;
	if ( !( ( joy & SK_FIRE ) && sc->lcool == 0 ) ) return;
	sc->lasnow = 1;
	sc->lcool = G_LCOOL;
	int best = -1;
	for ( int i = 0; i < SK_NOBJ; i ++ )
	{
		s32 px = sc->v[ i ][ 0 ], py = sc->v[ i ][ 1 ], pz = sc->v[ i ][ 2 ];
		s32 r = gameObj( i )[ GO_RAD ];
		if ( sc->exp[ i ] == 0 && 0 < pz && pz < G_LRANGE && iabs( px ) < r && iabs( py ) < r
			&& ( best < 0 || pz < sc->v[ best ][ 2 ] ) )
			best = i;
	}
	if ( best >= 0 && sc->hp[ best ] )
	{
		sc->hp[ best ] --;
		if ( sc->hp[ best ] == 0 )
		{
			sc->exp[ best ] = 1;
			sc->kills = imin( sc->kills + 1, 999 );
		}
	}
}

static void pilot( SkScene *sc, int i )
{
	const s32 *o = gameObj( i );
	s32 *v = sc->v[ i ];
	s32 big = imax( imax( iabs( v[ 0 ] ), iabs( v[ 1 ] ) ), iabs( v[ 2 ] ) );
	s32 k = 0;
	while ( ( big >> k ) > 63 ) k ++;
	s32 ps[ 3 ] = { v[ 0 ] >> k, v[ 1 ] >> k, v[ 2 ] >> k };
	s32 d[ 3 ];
	for ( int a = 0; a < 3; a ++ )
	{
		s32 s = 0;
		for ( int c = 0; c < 3; c ++ ) s += ax8( v[ 3 + 3 * a + c ] ) * ps[ c ];
		d[ a ] = -s;
	}
	s32 s = d[ 0 ], r = d[ 1 ], n = d[ 2 ];
	sc->ra[ i ] = s > G_DZ ? o[ GO_AIR ] : s < -G_DZ ? -o[ GO_AIR ] : 0;
	if ( r > G_DZ || ( -G_DZ <= r && n < 0 ) )
		sc->rb[ i ] = o[ GO_AIP ]; else
	if ( r < -G_DZ )
		sc->rb[ i ] = -o[ GO_AIP ]; else
		sc->rb[ i ] = 0;
	if ( n > 0 && iabs( s ) <= G_DZF && iabs( r ) <= G_DZF && big < G_FIRERANGE && sc->cool[ i ] == 0 )
	{
		sc->cool[ i ] = G_COOL0;
		sc->energy = imax( sc->energy - G_DMG, 0 );
	}
}

static void respawn( SkScene *sc, int i )
{
	const s32 *o = gameObj( i );
	s32 *v = sc->v[ i ];
	v[ 0 ] = (s32)( rngNext( sc ) & 0x7FF ) - 1024;
	v[ 1 ] = (s32)( rngNext( sc ) & 0x3FF ) - 512;
	v[ 2 ] = 5000 + (s32)( rngNext( sc ) & 0x7FF );
	for ( int c = 0; c < 9; c ++ ) v[ 3 + c ] = G_FACING[ c ];
	sc->hp[ i ] = o[ GO_HP ];
	sc->exp[ i ] = 0;
	sc->cool[ i ] = 0;
	if ( o[ GO_RND ] )
	{
		u32 r = rngNext( sc );
		sc->ra[ i ] = (s32)( r & 7 ) - 3;
		sc->rb[ i ] = (s32)( ( r >> 3 ) & 7 ) - 3;
		sc->spd[ i ] = o[ GO_BASE ] + (s32)( ( r >> 8 ) & o[ GO_MASK ] );
	}
}

static void move( SkScene *sc, int i )
{
	s32 *v = sc->v[ i ];
	if ( sc->cool[ i ] ) sc->cool[ i ] --;
	if ( sc->roll )
		for ( int b = 0; b < 12; b += 3 ) minsky( v, b, b + 1, sc->roll );
	if ( sc->pitch )
		for ( int b = 0; b < 12; b += 3 ) minsky( v, b + 1, b + 2, sc->pitch );
	v[ 2 ] -= sc->speed;
	if ( sc->spd[ i ] )
		for ( int c = 0; c < 3; c ++ ) v[ c ] += ( ax8( v[ 9 + c ] ) * sc->spd[ i ] ) >> 6;
	if ( sc->exp[ i ] == 0 && gameObj( i )[ GO_AIR ] )
		pilot( sc, i );
	if ( sc->ra[ i ] )
		for ( int c = 0; c < 3; c ++ ) minsky( v, 3 + c, 6 + c, sc->ra[ i ] );
	if ( sc->rb[ i ] )
		for ( int c = 0; c < 3; c ++ ) minsky( v, 6 + c, 9 + c, sc->rb[ i ] );
	if ( sc->exp[ i ] )
	{
		sc->exp[ i ] ++;
		if ( sc->exp[ i ] > G_EXPN )
		{
			respawn( sc, i );
			return;
		}
	}
	if ( iabs( v[ 0 ] ) > G_LIM || iabs( v[ 1 ] ) > G_LIM || iabs( v[ 2 ] ) > G_LIM )
		respawn( sc, i );
}

static void tidy( SkScene *sc, int i )
{
	s32 *v = sc->v[ i ];
	s64 n[ 3 ] = { v[ 9 ], v[ 10 ], v[ 11 ] };
	s64 f = ( 3 * G_U - sh14( n[ 0 ] * n[ 0 ] + n[ 1 ] * n[ 1 ] + n[ 2 ] * n[ 2 ] ) ) >> 1;
	for ( int c = 0; c < 3; c ++ ) n[ c ] = sh14( n[ c ] * f );
	s64 r[ 3 ] = { v[ 6 ], v[ 7 ], v[ 8 ] };
	s64 d = sh14( r[ 0 ] * n[ 0 ] + r[ 1 ] * n[ 1 ] + r[ 2 ] * n[ 2 ] );
	for ( int c = 0; c < 3; c ++ ) r[ c ] = r[ c ] - sh14( n[ c ] * d );
	s64 g = ( 3 * G_U - sh14( r[ 0 ] * r[ 0 ] + r[ 1 ] * r[ 1 ] + r[ 2 ] * r[ 2 ] ) ) >> 1;
	for ( int c = 0; c < 3; c ++ ) r[ c ] = sh14( r[ c ] * g );
	s64 s[ 3 ] = { sh14( r[ 1 ] * n[ 2 ] - r[ 2 ] * n[ 1 ] ), sh14( r[ 2 ] * n[ 0 ] - r[ 0 ] * n[ 2 ] ),
	               sh14( r[ 0 ] * n[ 1 ] - r[ 1 ] * n[ 0 ] ) };
	for ( int c = 0; c < 3; c ++ )
	{
		v[ 3 + c ] = (s32)s[ c ];
		v[ 6 + c ] = (s32)r[ c ];
		v[ 9 + c ] = (s32)n[ c ];
	}
}

static void advance( SkScene *sc, u32 joy, u32 keys )
{
	sc->lasnow = 0;
	if ( sc->dead )
	{
		sc->deadt = imin( sc->deadt + 1, 255 );
		if ( sc->deadt >= G_DEADWAIT && ( joy & SK_FIRE ) )
			restart( sc );
		return;
	}
	controls( sc, joy, keys );
	shoot( sc, joy );
	for ( int i = 0; i < SK_NOBJ; i ++ )
		move( sc, i );
	sc->tick ^= 1;
	if ( sc->tick )
	{
		tidy( sc, sc->tidyi );
		sc->tidyi = ( sc->tidyi + 1 ) % SK_NOBJ;
	}
	if ( sc->energy == 0 )
	{
		sc->dead = 1;
		sc->deadt = 0;
		sc->roll = sc->pitch = sc->speed = 0;
	} else
	{
		sc->regen ++;
		if ( sc->regen == G_REGEN )
		{
			sc->regen = 0;
			sc->energy = imin( sc->energy + 1, G_ENERGY0 );
		}
	}
}

// --- the filled view (SkPi.fill): faces in dots of grey, edges on them ------

// the light, in camera space (x right, y up, z ahead): from the left, from
// above and a little from behind the pilot, so the faces turned to the pilot
// differ; about 64 long
#define LX (-42)
#define LY 38
#define LZ (-30)
#define LMAX ( 64 * 63 * 64 )           // a face square to the light
#define SHADE0 2                        // the darkest face's level, of 16
#define SHADES 5                        // shades above it, two levels apart

// ordered dots: a dot is two pixels wide (the VDC's pixels are about half as
// wide as tall), and level n of 16 lights the dots whose threshold is below n
static const u8 BAYER[ 4 ][ 4 ] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

static inline u8 dots( s32 lvl, s32 y )
{
	u8 b = 0;
	for ( int d = 0; d < 4; d ++ )
		if ( BAYER[ y & 3 ][ d ] < lvl ) b |= 0xC0 >> ( 2 * d );
	return b;
}

// a face's level: its normal (n63, the model's) turned into camera space
static s32 shade( s32 mt[ 3 ][ 3 ], const s32 *fc )
{
	s32 n[ 3 ];
	for ( int row = 0; row < 3; row ++ )
		n[ row ] = mt[ row ][ 0 ] * fc[ 0 ] + mt[ row ][ 1 ] * fc[ 1 ] + mt[ row ][ 2 ] * fc[ 2 ];
	s32 b = n[ 0 ] * LX + n[ 1 ] * LY + n[ 2 ] * LZ;
	// the light wraps a little round the dark side: from cos -0.4 (the
	// darkest) to 1 (the brightest)
	s64 num = 5 * (s64)b + 2 * (s64)LMAX;
	if ( num <= 0 ) return SHADE0;
	return SHADE0 + 2 * imin( (s32)( num * ( SHADES + 1 ) / ( 7 * (s64)LMAX ) ), SHADES );
}

// a convex polygon (screen points, any size) in the dots of level lvl; what
// was under it is gone
static void fillPoly( u8 *buf, const s32 *px, const s32 *py, int n, s32 lvl )
{
	s32 y0 = py[ 0 ], y1 = py[ 0 ];
	for ( int i = 1; i < n; i ++ ) { y0 = imin( y0, py[ i ] ); y1 = imax( y1, py[ i ] ); }
	s32 lo = imax( y0, 0 ), hi = imin( y1, G_VIEWH - 1 );
	if ( lo > hi ) return;
	s32 xl[ SK_VH ], xr[ SK_VH ];
	for ( s32 y = lo; y <= hi; y ++ ) { xl[ y ] = 0x7FFFFFFF; xr[ y ] = -0x7FFFFFFF; }
	for ( int i = 0; i < n; i ++ )
	{
		int j = i + 1 < n ? i + 1 : 0;
		s32 ax = px[ i ], ay = py[ i ], bx = px[ j ], by = py[ j ];
		if ( ay > by ) { s32 t = ax; ax = bx; bx = t; t = ay; ay = by; by = t; }
		s32 ya = imax( ay, lo ), yb = imin( by, hi );
		for ( s32 y = ya; y <= yb; y ++ )
		{
			s32 xa, xb;
			if ( ay == by ) { xa = imin( ax, bx ); xb = imax( ax, bx ); } else
			{
				xa = ax + (s32)fdiv( 2 * (s64)( bx - ax ) * ( y - ay ) + ( by - ay ), 2 * (s64)( by - ay ) );
				xb = xa;
			}
			xl[ y ] = imin( xl[ y ], xa );
			xr[ y ] = imax( xr[ y ], xb );
		}
	}
	for ( s32 y = lo; y <= hi; y ++ )
	{
		s32 a = imax( xl[ y ], 0 ), b = imin( xr[ y ], G_W - 1 );
		if ( a > b ) continue;
		u8 pat = dots( lvl, y );
		u8 *row = buf + y * G_VIEWW;
		s32 ca = a >> 3, cb = b >> 3;
		u8 ma = 0xFF >> ( a & 7 ), mb = (u8)( 0xFF << ( 7 - ( b & 7 ) ) );
		if ( ca == cb )
		{
			u8 m = ma & mb;
			row[ ca ] = ( row[ ca ] & ~m ) | ( pat & m );
			continue;
		}
		row[ ca ] = ( row[ ca ] & ~ma ) | ( pat & ma );
		for ( s32 c = ca + 1; c < cb; c ++ ) row[ c ] = pat;
		row[ cb ] = ( row[ cb ] & ~mb ) | ( pat & mb );
	}
}

// an object (ref.Scene.draw_object), from its 12 components, its explosion's
// frame and the culling; solid: its faces filled first (the hidden lines
// always hidden), then the edges between two faces drawn dark (and the
// decals), the outline lit; not when it explodes
static void drawObject( u8 *buf, int i, const s32 *v, s32 expl, s32 cull, int solid = 0 )
{
	const s32 *o = gameObj( i );
	const s32 *mi = &G_MODEL[ o[ GO_MODEL ] * 7 ];
	const s32 *verts = &G_VERT[ mi[ 0 ] * 3 ];
	const s32 *edges = &G_EDGE[ mi[ 2 ] * 4 ];
	const s32 *faces = &G_FACE[ mi[ 4 ] * 4 ];
	s32 nv = mi[ 1 ], ne = mi[ 3 ], nf = mi[ 5 ], msh = mi[ 6 ];
	s32 px = v[ 0 ], py = v[ 1 ], pz = v[ 2 ];
	if ( iabs( px ) >= G_DRAWLIM || iabs( py ) >= G_DRAWLIM || iabs( pz ) >= G_DRAWLIM )
		return;
	s32 mt[ 3 ][ 3 ];
	for ( int row = 0; row < 3; row ++ )
		for ( int k = 0; k < 3; k ++ )
			mt[ row ][ k ] = ax8( v[ 3 + 3 * k + row ] );
	s32 f = G_EXPA[ expl ];
	s32 big = imax( imax( iabs( px ), iabs( py ) ), iabs( pz ) );
	s32 k = 0;
	while ( ( big >> k ) > 63 ) k ++;
	s32 ps[ 3 ] = { px >> k, py >> k, pz >> k };
	s32 pm[ 3 ];
	for ( int j = 0; j < 3; j ++ )
		pm[ j ] = ( mt[ 0 ][ j ] * ps[ 0 ] + mt[ 1 ][ j ] * ps[ 1 ] + mt[ 2 ][ j ] * ps[ 2 ] ) >> 7;
	u8 vis[ 32 ];
	for ( int fi = 0; fi < nf; fi ++ )
	{
		const s32 *fc = &faces[ fi * 4 ];
		s32 dot = tmul( pm[ 0 ], fc[ 0 ] ) + tmul( pm[ 1 ], fc[ 1 ] ) + tmul( pm[ 2 ], fc[ 2 ] )
			+ ( ( fc[ 3 ] * ( 1 << msh ) ) >> ( k + 1 ) );
		vis[ fi ] = dot < 0 || ( !cull && !solid ) || f;
	}
	u8 need[ 32 ], use[ 64 ];
	zero( need, sizeof( need ) );
	for ( int e = 0; e < ne; e ++ )
	{
		const s32 *ed = &edges[ e * 4 ];
		use[ e ] = vis[ ed[ 2 ] ] || vis[ ed[ 3 ] ];
		if ( use[ e ] ) need[ ed[ 0 ] ] = need[ ed[ 1 ] ] = 1;
	}
	s32 shift = 4 - msh;
	s32 ptx[ 32 ], pty[ 32 ];
	for ( int vi = 0; vi < nv; vi ++ )
	{
		if ( !need[ vi ] ) continue;
		const s32 *vv = &verts[ vi * 3 ];
		s32 r[ 3 ];
		for ( int row = 0; row < 3; row ++ )
			r[ row ] = ( tmul( mt[ row ][ 0 ], vv[ 0 ] ) + tmul( mt[ row ][ 1 ], vv[ 1 ] ) + tmul( mt[ row ][ 2 ], vv[ 2 ] ) ) >> shift;
		if ( f )
			for ( int c = 0; c < 3; c ++ ) r[ c ] = ms( f, r[ c ] ) * 8;
		if ( !project( 4 * px + r[ 0 ], 4 * py + r[ 1 ], 4 * pz + r[ 2 ], &ptx[ vi ], &pty[ vi ] ) )
			return;
	}
	if ( solid && !f )                  // (fillNow, below)
	{
		const s32 *fp = &G_FPOLY[ mi[ 4 ] * 2 ];
		for ( int fi = 0; fi < nf; fi ++ )
		{
			if ( !vis[ fi ] ) continue;
			s32 qx[ G_MAXPOLY ], qy[ G_MAXPOLY ];
			s32 first = fp[ fi * 2 ], cnt = fp[ fi * 2 + 1 ];
			for ( s32 c = 0; c < cnt; c ++ )
			{
				qx[ c ] = ptx[ G_POLY[ first + c ] ];
				qy[ c ] = pty[ G_POLY[ first + c ] ];
			}
			fillPoly( buf, qx, qy, cnt, shade( mt, &faces[ fi * 4 ] ) );
		}
	}
	int fillNow = solid && !f;
	for ( int pass = fillNow ? 0 : 1; pass < 2; pass ++ )
	for ( int e = 0; e < ne; e ++ )
	{
		if ( !use[ e ] ) continue;
		const s32 *ed = &edges[ e * 4 ];
		// the filled view: first the creases (both faces seen), then the outline
		int outline = !vis[ ed[ 2 ] ] || !vis[ ed[ 3 ] ];
		if ( fillNow && outline != pass ) continue;
		s32 ax = ptx[ ed[ 0 ] ], ay = pty[ ed[ 0 ] ], bx = ptx[ ed[ 1 ] ], by = pty[ ed[ 1 ] ];
		if ( f )
		{
			s32 dx = bx - ax, dy = by - ay;
			s32 nax = ax + ( ( 3 * dx ) >> 3 ), nay = ay + ( ( 3 * dy ) >> 3 );
			s32 nbx = ax + ( ( 5 * dx ) >> 3 ), nby = ay + ( ( 5 * dy ) >> 3 );
			ax = nax; ay = nay; bx = nbx; by = nby;
		}
		if ( clip( &ax, &ay, &bx, &by ) )
			line( buf, ax, ay, bx, by, fillNow && !outline );
	}
}

// a star's place (ref.Scene.spos): 1 and x, y, or 0
static int spos( const s32 *st, s32 *x, s32 *y )
{
	s32 t = st[ 1 ] >> 4;
	if ( t < -96 || t > 95 ) return 0;
	*x = G_CX + ( st[ 0 ] >> 3 );
	*y = G_CY + ( ( t * G_STARY ) >> 7 );
	return code( *x, *y ) == 0;
}

static void drawStars( SkScene *sc, u8 *buf )
{
	for ( int i = 0; i < SK_NSTARS; i ++ )
	{
		s32 *st = sc->stars[ i ];
		if ( sc->roll )
		{
			st[ 0 ] += ms( sc->roll, st[ 1 ] );
			st[ 1 ] -= ms( sc->roll, st[ 0 ] );
		}
		if ( sc->pitch )
			st[ 1 ] += ( G_KX * sc->pitch ) >> 5;
		if ( sc->speed )
		{
			st[ 0 ] += ms( sc->speed, st[ 0 ] );
			st[ 1 ] += ms( sc->speed, st[ 1 ] );
		}
		s32 x, y;
		if ( !spos( st, &x, &y ) )
		{
			newstar( sc, st );
			if ( !spos( st, &x, &y ) ) continue;
		}
		plot( buf, x, y );
	}
}

static void drawSights( u8 *buf, int laser )
{
	for ( u32 i = 0; i < sizeof( G_CROSS ) / sizeof( G_CROSS[ 0 ] ); i += 3 )
		buf[ G_CROSS[ i + 1 ] * G_VIEWW + G_CROSS[ i ] ] |= G_CROSS[ i + 2 ];
	if ( laser )
		for ( u32 i = 0; i < sizeof( G_LASER ) / sizeof( G_LASER[ 0 ] ); i += 4 )
			line( buf, G_LASER[ i ], G_LASER[ i + 1 ], G_LASER[ i + 2 ], G_LASER[ i + 3 ] );
}

void skSceneFrame( SkScene *sc, u32 joy, u32 keys, u8 *buf )
{
	advance( sc, joy, keys );
	zero( buf, SK_VW * SK_VH );
	for ( int i = 0; i < SK_NOBJ; i ++ )
		drawObject( buf, i, sc->v[ i ], sc->exp[ i ], sc->cull );
	drawStars( sc, buf );
	drawSights( buf, sc->lasnow );
}

u32 skAim( const SkScene *sc )
{
	int best = -1;
	for ( int i = 0; i < SK_NOBJ; i ++ )
		if ( gameObj( i )[ GO_AIR ] && !sc->exp[ i ] && sc->v[ i ][ 2 ] > 0 )
			if ( best < 0 || sc->v[ i ][ 2 ] < sc->v[ best ][ 2 ] )
				best = i;
	if ( best < 0 ) return SK_FIRE;
	s32 px = sc->v[ best ][ 0 ], py = sc->v[ best ][ 1 ];
	u32 joy = SK_FIRE;
	if ( py < fdiv( -iabs( px ), 4 ) || iabs( px ) > imax( iabs( py ) / 4, 24 ) )
		joy |= px >= 0 ? SK_RIGHT : SK_LEFT; else
	if ( py > 24 )
		joy |= SK_DOWN;
	return joy;
}

// --- the encoder (pifw.StarwakePi.encode) --------------------------------------

static inline u32 lit( u8 *out, u32 n, const u8 *l, u32 nl )
{
	if ( nl )
	{
		out[ n ++ ] = nl;
		for ( u32 i = 0; i < nl; i ++ ) out[ n ++ ] = l[ i ];
	}
	return n;
}

u32 skEncode( const u8 *want, const u8 *mask, int known, u8 *shadow, u16 *list,
	u8 *out, u32 n, u32 outMax, u32 *changed, u32 from, u32 to )
{
	u32 nc = 0;
	for ( u32 a = from; a < to; a ++ )
		if ( mask[ a ] && ( !known || shadow[ a ] != want[ a ] ) )
			list[ nc ++ ] = a;
	*changed = nc;
	s32 addr = -1;                          // a frame starts by setting the address in full
	u32 i = 0;
	while ( i < nc )
	{
		// a span: changed bytes, with a gap sent again when that is no dearer than a jump
		u32 j = i;
		while ( j + 1 < nc )
		{
			u32 a = list[ j ] + 1, b = list[ j + 1 ];
			u32 jump = ( a >> 8 ) == ( b >> 8 ) ? 1 : 2;
			if ( b - a > ( jump < BRIDGE ? jump : BRIDGE ) ) break;
			int all = 1;
			for ( u32 x = a; x < b; x ++ ) if ( !mask[ x ] ) { all = 0; break; }
			if ( !all ) break;
			j ++;
		}
		u32 lo = list[ i ], hi = list[ j ];
		i = j + 1;
		// worst case of a span: its address, then a count before every MAX_LIT bytes
		if ( n + 3 + ( hi - lo + 1 ) * ( MAX_LIT + 1 ) / MAX_LIT + 2 + 1 > outMax )
			return SK_NOFIT;
		if ( addr != (s32)lo )
		{
			if ( addr >= 0 && ( (u32)addr >> 8 ) == ( lo >> 8 ) )
			{
				out[ n ++ ] = 0xFD;
				out[ n ++ ] = lo & 255;
			} else
			{
				out[ n ++ ] = 0xFE;
				out[ n ++ ] = lo >> 8;
				out[ n ++ ] = lo & 255;
			}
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
				n = lit( out, n, l, nl );
				nl = 0;
				out[ n ++ ] = 0x7E + run;
				out[ n ++ ] = data[ k ];
				k += run;
			} else
			{
				l[ nl ++ ] = data[ k ];
				if ( nl == MAX_LIT )
				{
					n = lit( out, n, l, nl );
					nl = 0;
				}
				k ++;
			}
		}
		n = lit( out, n, l, nl );
		for ( u32 a = lo; a <= hi; a ++ ) shadow[ a ] = want[ a ];
		addr = hi + 1;
	}
	return n;
}

// --- the Pi's side (pifw.SmoothPi, stepping by the clock) ----------------------

static int glyph( char ch )
{
	const char *g = G_GLYPHS;
	for ( int i = 0; g[ i ]; i ++ )
		if ( g[ i ] == ch ) return i;
	return 0;                               // a space
}

// a field: text right-justified in its width
static void field( SkPi *pi, int f, const char *text )
{
	s32 col = G_FIELD[ f * 3 ], row = G_FIELD[ f * 3 + 1 ], w = G_FIELD[ f * 3 + 2 ];
	s32 len = 0;
	while ( text[ len ] ) len ++;
	for ( s32 i = 0; i < w; i ++ )
	{
		// text.rjust(w)[:w]: padded on the left, or its first w characters
		s32 t = len >= w ? i : i - ( w - len );
		char ch = t >= 0 ? text[ t ] : ' ';
		const u8 *g = &G_FONT[ glyph( ch ) * 8 ];
		for ( s32 r = 0; r < 8; r ++ )
		{
			u32 a = ( row + r ) * 80 + col + i;
			pi->want[ a ] = g[ r ];
			pi->mask[ a ] = 1;
		}
	}
}

static void fieldNum( SkPi *pi, int f, s32 v )
{
	char t[ 12 ];
	if ( v < 0 ) { t[ 0 ] = 0; field( pi, f, t ); return; }
	char r[ 12 ];
	int n = 0;
	do { r[ n ++ ] = '0' + v % 10; v /= 10; } while ( v );
	for ( int i = 0; i < n; i ++ ) t[ i ] = r[ n - 1 - i ];
	t[ n ] = 0;
	field( pi, f, t );
}

static void bar( SkPi *pi, int b, s32 length )
{
	s32 col = G_BAR[ b * 3 ], row = G_BAR[ b * 3 + 1 ], nb = G_BAR[ b * 3 + 2 ];
	for ( s32 c = 0; c < nb; c ++ )
	{
		s32 k = imax( 0, imin( 8, length - 8 * c ) );
		for ( s32 r = 0; r < 4; r ++ )
		{
			u32 a = ( row + r ) * 80 + col + c;
			pi->want[ a ] = ( 0xFF00 >> k ) & 0xFF;
			pi->mask[ a ] = 1;
		}
	}
}

static void panel( SkPi *pi, const SkScene *sc, s32 nbytes )
{
	fieldNum( pi, F_SPEED, sc->speed );
	fieldNum( pi, F_ENERGY, sc->energy );
	fieldNum( pi, F_KILLS, sc->kills );
	field( pi, F_STATUS, sc->dead ? "WRECKED" : pi->paused ? "PAUSED " : "" );
	fieldNum( pi, F_FPS, pi->fps );
	field( pi, F_DRAW, pi->autoPilot ? "AUTO" : "PI" );
	field( pi, F_DIFF, "" );
	field( pi, F_SEND, "" );
	field( pi, F_WAIT, "" );
	fieldNum( pi, F_BYTES, nbytes );
	field( pi, F_MODE, pi->fill ? "FILL" : "WIRE" );
	field( pi, F_CULL, sc->cull ? "ON " : "OFF" );
	bar( pi, B_SPEEDBAR, sc->speed * 4 );
	bar( pi, B_ENERGYBAR, sc->energy );
}

// x + (y - x) * num / den, rounded half up
static inline s32 lerp( s32 x, s32 y, s64 num, s64 den )
{
	return x + (s32)fdiv( 2 * (s64)( y - x ) * num + den, 2 * den );
}

// the view between two states (pifw.SmoothPi.blend), t = num / den
static void blend( SkPi *pi, const SkScene *a, const SkScene *b, s64 num, s64 den )
{
	u8 *buf = pi->view;
	zero( buf, SK_VW * SK_VH );
	s32 v[ SK_NOBJ ][ 12 ];
	int order[ SK_NOBJ ];
	for ( int i = 0; i < SK_NOBJ; i ++ )
	{
		const s32 *va = a->v[ i ], *vb = b->v[ i ];
		s32 jump = 0;
		for ( int c = 0; c < 3; c ++ ) jump = imax( jump, iabs( vb[ c ] - va[ c ] ) );
		for ( int c = 0; c < 12; c ++ )
			v[ i ][ c ] = jump > 1500 ? vb[ c ] : lerp( va[ c ], vb[ c ], num, den );
		// the drawing order: as they come for the wire view; for the filled
		// one far to near (the nearer drawn over the farther)
		int k = i;
		if ( pi->fill )
			while ( k > 0 && v[ order[ k - 1 ] ][ 2 ] < v[ i ][ 2 ] ) { order[ k ] = order[ k - 1 ]; k --; }
		order[ k ] = i;
	}
	if ( !pi->fill )
		for ( int k = 0; k < SK_NOBJ; k ++ )
			drawObject( buf, order[ k ], v[ order[ k ] ], b->exp[ order[ k ] ], b->cull );
	for ( int i = 0; i < SK_NSTARS; i ++ )
	{
		const s32 *sa = a->stars[ i ], *sb = b->stars[ i ];
		s32 st[ 2 ];
		if ( iabs( sb[ 0 ] - sa[ 0 ] ) > 400 || iabs( sb[ 1 ] - sa[ 1 ] ) > 400 )
		{
			st[ 0 ] = sb[ 0 ]; st[ 1 ] = sb[ 1 ];
		} else
		{
			st[ 0 ] = lerp( sa[ 0 ], sb[ 0 ], num, den );
			st[ 1 ] = lerp( sa[ 1 ], sb[ 1 ], num, den );
		}
		s32 x, y;
		if ( spos( st, &x, &y ) )
			plot( buf, x, y );
	}
	if ( pi->fill )
		for ( int k = 0; k < SK_NOBJ; k ++ )
			drawObject( buf, order[ k ], v[ order[ k ] ], b->exp[ order[ k ] ], b->cull, 1 );
	drawSights( buf, b->lasnow && 2 * num <= den );
}

void skPiInit( SkPi *pi, int pilot, u32 period )
{
	zero( pi, sizeof( *pi ) );
	skSceneInit( &pi->sc, 1 );
	pi->pilot = pilot;
	pi->period = period ? period : SK_STEP_DEFAULT;
	pi->fps = -1;
	pi->fill = SK_FILL_DEFAULT;
}

void skPiInput( SkPi *pi, u32 joy, u32 keys )
{
	pi->joyOr |= joy;
	pi->keysOr |= keys;
	u32 press = keys & ~pi->keysLast;       // pressed now, not a frame ago
	pi->keysLast = keys;
	if ( press & SK_KEY_SPACE ) pi->paused ^= 1;
	if ( press & SK_KEY_F3 ) pi->sc.cull ^= 1;
	if ( press & SK_KEY_F1 ) pi->fill ^= 1;
}

u32 skPiFrame( SkPi *pi, u64 now, u8 *out, u32 outMax )
{
	// who flies: the C128's stick, or the pilot when it sends nothing
	if ( pi->joyOr || pi->keysOr )
	{
		pi->lastInput = now;
		pi->inputSeen = 1;
	}
	pi->autoPilot = pi->pilot || !pi->inputSeen || now - pi->lastInput > SK_AUTO_IDLE;

	// a game step when its time has come (or the first state)
	int step = 0;
	if ( !pi->tset ) { pi->tnext = now; pi->tset = 1; }
	if ( !pi->haveCur )
		step = 1; else
	if ( !pi->paused && now >= pi->tnext )
		step = 1;
	if ( step )
	{
		pi->tlast = pi->tnext;
		pi->tnext += pi->period;
		if ( now >= pi->tnext )             // (far behind: from now)
		{
			pi->tlast = now;
			pi->tnext = now + pi->period;
		}
		pi->sub = 0;
		if ( !pi->haveCur )
		{
			pi->cur = pi->sc;
			pi->haveCur = 1;
		}
		pi->prev = pi->cur;
		u32 joy, keys;
		if ( pi->autoPilot )
		{
			joy = pi->sc.dead ? SK_FIRE : skAim( &pi->sc );
			keys = pi->sc.speed > 4 ? SK_KEY_Z : 0;
		} else
		{
			joy = pi->joyOr;
			keys = pi->keysOr & ( SK_KEY_A | SK_KEY_Z );
		}
		pi->joyOr = pi->keysOr = 0;
		pi->energy0 = pi->sc.energy;
		skSceneFrame( &pi->sc, joy, keys, pi->view );     // (the stars move as they draw)
		pi->cur = pi->sc;
		pi->games ++;
	}
	pi->sub ++;
	// how far from the last state to the new one: (now - tlast) / period + 1/6
	s64 den = pi->period;
	s64 num = (s64)( now - pi->tlast ) + den / 6;
	if ( pi->paused || num > den ) num = den;
	if ( num < 0 ) num = 0;
	pi->cur.cull = pi->sc.cull;
	blend( pi, &pi->prev, &pi->cur, num, den );

	// what the VDC should hold: the panel's fields and bars, the view
	zero( pi->mask, SK_SCREEN );
	s32 nbytes = -1;
	if ( pi->known && pi->nbCount )
	{
		u32 s = 0;
		for ( u32 i = 0; i < pi->nbCount; i ++ ) s += pi->nb[ i ];
		nbytes = s / pi->nbCount;
	}
	panel( pi, &pi->cur, nbytes );
	for ( u32 r = 0; r < SK_VH; r ++ )
	{
		u32 base = ( G_VIEWY + r ) * 80 + G_VIEWX;
		for ( u32 c = 0; c < SK_VW; c ++ )
		{
			pi->want[ base + c ] = pi->view[ r * SK_VW + c ];
			pi->mask[ base + c ] = 1;
		}
	}
	u32 n = 0;
	if ( !pi->known )                       // the first frame: all the screen
	{
		for ( u32 a = 0; a < SK_SCREEN; a ++ )
			if ( !pi->mask[ a ] ) { pi->want[ a ] = G_DECOR[ a ]; pi->mask[ a ] = 1; }
		out[ n ++ ] = 0xFF; out[ n ++ ] = 24; out[ n ++ ] = R24;
		pi->flash = 0;
	}
	int flash = pi->cur.energy < pi->energy0 && pi->sub <= 2;
	if ( flash != pi->flash )
	{
		out[ n ++ ] = 0xFF; out[ n ++ ] = 24; out[ n ++ ] = R24 | ( flash ? 0x40 : 0 );
		pi->flash = flash;
	}
	u32 changed;
	n = skEncode( pi->want, pi->mask, pi->known, pi->shadow, pi->list, out, n, outMax - 1, &changed );
	if ( n == SK_NOFIT )
	{
		pi->known = 0;                      // it did not fit: all again next time
		return 0;
	}
	out[ n ++ ] = 0;
	pi->changed = changed;
	if ( pi->known )
	{
		pi->nb[ pi->nbNext ] = changed;
		pi->nbNext = ( pi->nbNext + 1 ) % SK_NB_AVG;
		if ( pi->nbCount < SK_NB_AVG ) pi->nbCount ++;
	}
	pi->known = 1;
	return n;
}

// --- for the tests on a PC (tools/gametest.py, through ctypes) ------------------
#ifdef SKGAME_HOST
extern "C" {
u32 sk_scene_size( void ) { return sizeof( SkScene ); }
u32 sk_pi_size( void ) { return sizeof( SkPi ); }
void sk_scene_init( SkScene *sc, int cull ) { skSceneInit( sc, cull ); }
void sk_scene_frame( SkScene *sc, u32 joy, u32 keys, u8 *buf ) { skSceneFrame( sc, joy, keys, buf ); }
u32 sk_aim( const SkScene *sc ) { return skAim( sc ); }
u32 sk_encode( const u8 *want, const u8 *mask, int known, u8 *shadow, u8 *out, u32 outMax )
{
	static u16 list[ SK_SCREEN ];
	u32 changed;
	return skEncode( want, mask, known, shadow, list, out, 0, outMax, &changed );
}
void sk_pi_init( SkPi *pi, int pilot, u32 period ) { skPiInit( pi, pilot, period ); }
void sk_pi_input( SkPi *pi, u32 joy, u32 keys ) { skPiInput( pi, joy, keys ); }
u32 sk_pi_frame( SkPi *pi, u64 now, u8 *out, u32 outMax ) { return skPiFrame( pi, now, out, outMax ); }
const u8 *sk_pi_shadow( SkPi *pi ) { return pi->shadow; }
void sk_pi_set_fps( SkPi *pi, s32 fps ) { pi->fps = fps; }
void sk_pi_set_fill( SkPi *pi, int fill ) { pi->fill = fill; }
const SkScene *sk_pi_scene( SkPi *pi ) { return &pi->sc; }
}
#endif
