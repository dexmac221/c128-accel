/*
 skmaze.cpp

 SKMAZE: VDC3D on the Raspberry Pi (see skmaze.h). The renderer is
 vdc3d/ref.py step for step.

 GNU GPL version 3.
*/
#include "skmaze.h"
#include "skmaze_data.h"        // made by tools/mkmaze.py
#include "skgame.h"             // skEncode

#if M_VW != MZ_VW || M_VH != MZ_VH || M_MAXOBJ != MZ_MAXOBJ
#error "skmaze.h does not match the maze's tables"
#endif

static inline s32 iabs( s32 v ) { return v < 0 ? -v : v; }
static inline s32 imin( s32 a, s32 b ) { return a < b ? a : b; }

// --- ref.render ----------------------------------------------------------------

#define MAXLINES 64

struct Ray
{
	s32 cell, cid, side, h;
	s32 nx, ny;                     // the floor's lines crossed, of each family
	s32 xs[ MAXLINES ], ys[ MAXLINES ];
	s32 lastx, lasty;
};

struct RenderCtx
{
	s32 fx, fy, mx0, my0, ang, every, ceiling, lit;
	s32 lastCid, lastSide;          // the block and side of the column drawn before
	u8 *buf, *attr, *zbuf;
};

static inline s32 mul( s32 f, s32 d )
{
	return ( f * ( d >> 8 ) + ( ( f * ( d & 255 ) ) >> 8 ) ) & 0xFFFF;
}

static void cast( RenderCtx *x, int c, Ray *ray )
{
	s32 a = ( x->ang + M_COLANG[ c ] ) & ( M_ANG - 1 );
	s32 q = a >> 9;
	int xp = q == 0 || q == 3, yp = q == 0 || q == 1;
	s32 dx = M_DX[ a ], dy = M_DY[ a ];
	s32 sx = mul( xp ? 256 - x->fx : x->fx, dx );
	s32 sy = mul( yp ? 256 - x->fy : x->fy, dy );
	s32 mx = x->mx0, my = x->my0;
	const u8 *corr = &M_CORR[ imin( c, M_VW - 1 - c ) * 128 ];
	ray->nx = ray->ny = 0;
	ray->lastx = ray->lasty = 0;
	s32 dist;
	for ( ;; )
	{
		if ( sx < sy )
		{
			mx += xp ? 1 : -1;
			if ( M_MAP[ my * 32 + mx ] ) { ray->side = 0; dist = sx; break; }
			s32 n = xp ? mx : mx + 1;
			if ( x->every && n % x->every == 0 && 256 <= sx && sx < M_FLFAR * 256 && ray->nx < MAXLINES )
			{
				ray->xs[ ray->nx ++ ] = corr[ M_RECIP[ sx >> 2 ] ];
				ray->lastx = mx;
			}
			sx = ( sx + dx ) & 0xFFFF;
		} else
		{
			my += yp ? 1 : -1;
			if ( M_MAP[ my * 32 + mx ] ) { ray->side = 1; dist = sy; break; }
			s32 n = yp ? my : my + 1;
			if ( x->every && n % x->every == 0 && 256 <= sy && sy < M_FLFAR * 256 && ray->ny < MAXLINES )
			{
				ray->ys[ ray->ny ++ ] = corr[ M_RECIP[ sy >> 2 ] ];
				ray->lasty = ( my * 32 ) & 255;
			}
			sy = ( sy + dy ) & 0xFFFF;
		}
	}
	ray->h = corr[ M_RECIP[ imin( dist >> 2, 4095 ) ] ];
	ray->cell = M_MAP[ my * 32 + mx ];
	ray->cid = my * 32 + mx;
}

static inline void floorCell( s32 y, s32 *r, s32 *ch )
{
	if ( y >= M_HHMAX ) { *r = -1; *ch = 0; return; }
	*r = M_HALF + ( y >> 3 );
	*ch = M_FLOORCH0 + ( y < M_FLFADE ? 8 : 0 ) + ( y & 7 );
}

static inline void ceilCell( s32 y, s32 *r, s32 *ch )
{
	if ( y >= M_HHMAX ) { *r = -1; *ch = 0; return; }
	*r = M_HALF - 1 - ( y >> 3 );
	*ch = M_FLOORCH0 + ( y < M_FLFADE ? 8 : 0 ) + 7 - ( y & 7 );
}

static void draw( RenderCtx *x, int c, const Ray *ray )
{
	s32 h = ray->h;
	x->zbuf[ c ] = h;
	s32 page = ( ray->cell * 2 + ray->side ) * 256;
	s32 hs = x->lit ? M_LIT[ h ] : h;
	x->attr[ c ] = M_SHADE[ page + hs ];
	s32 base = M_SHADE[ page + 128 + hs ];
	if ( ray->cid != x->lastCid || ray->side != x->lastSide )
	{
		x->lastCid = ray->cid;
		x->lastSide = ray->side;
		if ( h >= M_SEAMMIN ) base |= 0x10;
	}
	u8 *buf = x->buf;
	for ( int r = 0; r < M_VH; r ++ )
		buf[ r * M_VW + c ] = M_TMPL[ r * 128 + h ] | base;
	// the floor: a line where the wall isn't (ys from the farthest, then xs)
	for ( int i = ray->ny + ray->nx - 1, k = 0; i >= 0; i --, k ++ )
	{
		s32 y = k < ray->ny ? ray->ys[ ray->ny - 1 - k ] : ray->xs[ k - ray->ny ];
		s32 r, ch;
		floorCell( y, &r, &ch );
		if ( r >= 0 && r >= M_HALF + ( ( h + 7 ) >> 3 ) )
		{
			buf[ r * M_VW + c ] = ch;
			if ( x->ceiling )
			{
				ceilCell( y, &r, &ch );
				buf[ r * M_VW + c ] = ch;
			}
		}
	}
	if ( h >= M_TRIMMIN )               // the trim, at half the half-height
	{
		s32 i = h >> 4, k = ( h >> 1 ) & 7;
		s32 t = M_TRIM0 | ( ( base >> 2 ) & 0x18 );
		buf[ ( 9 - i ) * M_VW + c ] = t | ( 7 - k );
		buf[ ( 10 + i ) * M_VW + c ] = t | k;
	}
}

static int alike( const Ray *a, const Ray *b )
{
	return a->cid == b->cid && a->side == b->side && a->nx == b->nx && a->ny == b->ny
		&& a->lastx == b->lastx && a->lasty == b->lasty
		&& ( a->h == M_HHMAX ) == ( b->h == M_HHMAX );
}

void mzRender( s32 px, s32 py, s32 ang, int floor, int lit, u8 *buf, u8 *attr, u8 *zbuf )
{
	RenderCtx x;
	// floor_lines: (every n-th line, the ceiling's too)
	x.every = floor == 0 ? 0 : floor == 2 ? 1 : 2;
	x.ceiling = floor == 3;
	if ( ( px & 255 ) == 0 ) px ++;
	if ( ( py & 255 ) == 0 ) py ++;
	x.fx = px & 255; x.fy = py & 255; x.mx0 = px >> 8; x.my0 = py >> 8;
	x.ang = ang;
	x.lit = lit;
	x.lastCid = x.lastSide = -1;
	x.buf = buf; x.attr = attr; x.zbuf = zbuf;
	static Ray left, right, mid;
	cast( &x, 0, &left );
	draw( &x, 0, &left );
	for ( int c = 2; c < M_VW; c += 2 )
	{
		cast( &x, c, &right );
		if ( alike( &left, &right ) )
		{
			mid = right;
			mid.h = ( left.h + right.h ) >> 1;
			for ( int i = 0; i < right.nx; i ++ ) mid.xs[ i ] = ( left.xs[ i ] + right.xs[ i ] ) >> 1;
			for ( int i = 0; i < right.ny; i ++ ) mid.ys[ i ] = ( left.ys[ i ] + right.ys[ i ] ) >> 1;
		} else
			cast( &x, c - 1, &mid );
		draw( &x, c - 1, &mid );
		draw( &x, c, &right );
		left = right;
	}
	cast( &x, M_VW - 1, &right );
	draw( &x, M_VW - 1, &right );
}

// --- ref.sprites, ref.weapon, ref.frame ------------------------------------------

static inline s32 s8v( s32 v ) { return v >= 128 ? v - 256 : v; }

// the palette for a frame (and an object): ref.pal_frame, ref.pal_object
static void palette( u8 *pal, int anim, const MzObj *o )
{
	for ( int i = 0; i < 256; i ++ ) pal[ i ] = i;
	const s8 *pf = &M_PALFRAME[ ( anim & 31 ) * M_NPAL ];
	for ( int i = 0; i < M_NPAL; i ++ )
		if ( pf[ i ] >= 0 ) pal[ i ] = pf[ i ];
	if ( o )
	{
		if ( o->t != 2 )
		{
			pal[ M_P_EYE ] = M_EYES[ o->awake * 2 ];
			pal[ M_P_CORE ] = M_EYES[ o->awake * 2 + 1 ];
		} else
			for ( int i = 0; i < 4; i ++ )
				pal[ M_P_BOOM + i ] = M_BOOMFADE[ o->tm * 4 + i ];
	}
}

struct Vis { s32 depth, cx, hs, k, i; };

static void sprites( s32 px, s32 py, s32 ang, u8 *buf, u8 *attro, const u8 *zbuf,
	const MzObj *obj, int nobj, int anim )
{
	if ( ( px & 255 ) == 0 ) px ++;
	if ( ( py & 255 ) == 0 ) py ++;
	s32 c = s8v( M_COS8[ ang ] ), s = s8v( M_COS8[ ( ang - 512 ) & ( M_ANG - 1 ) ] );
	Vis vis[ MZ_MAXOBJ ];
	int nv = 0;
	for ( int i = 0; i < nobj; i ++ )
	{
		const MzObj *o = &obj[ i ];
		if ( !o->t ) continue;
		s32 dx = o->x - px, dy = o->y - py;
		if ( !( -4096 <= dx && dx <= 4095 && -4096 <= dy && dy <= 4095 ) ) continue;
		s32 depth = ( dx * c + dy * s ) >> 7;
		s32 lat = ( dy * c - dx * s ) >> 7;
		if ( depth < 64 ) continue;
		s32 hs = M_RECIP[ depth >> 2 ];
		s32 k = M_SIZEIDX[ hs ];
		if ( k == 255 ) continue;
		if ( o->t == 2 )                // an explosion grows as it burns
			k = imin( k + ( ( M_BOOM_TIME - o->tm ) >> 1 ), M_NSIZES - 1 );
		k += ( o->t - 1 ) * M_NSIZES;
		s32 t8 = ( iabs( lat ) * hs ) >> 8;
		if ( t8 >= 256 ) continue;
		s32 off = ( t8 * 138 ) >> 8;
		Vis v = { depth, 40 + ( lat >= 0 ? off : -off ), hs, k, i };
		// sorted far to near, as Python's stable sort on -depth
		int j = nv ++;
		while ( j > 0 && vis[ j - 1 ].depth < v.depth ) { vis[ j ] = vis[ j - 1 ]; j --; }
		vis[ j ] = v;
	}
	u8 pal[ 256 ];
	for ( int n = 0; n < nv; n ++ )
	{
		const Vis *v = &vis[ n ];
		palette( pal, anim, &obj[ v->i ] );
		s32 w = M_SPR_WHO[ v->k * 3 ], h = M_SPR_WHO[ v->k * 3 + 1 ], o = M_SPR_WHO[ v->k * 3 + 2 ];
		s32 col0 = v->cx - ( w >> 1 ), row0 = M_VH / 2 - ( h >> 1 );
		for ( s32 sc = 0; sc < w; sc ++ )
		{
			s32 col = col0 + sc;
			if ( 0 <= col && col < M_VW && zbuf[ col ] < v->hs )
				for ( s32 r = 0; r < h; r ++ )
				{
					u8 code = M_SPR_C[ o + sc * h + r ];
					s32 row = row0 + r;
					if ( code && row >= 0 && row < M_VH )
					{
						buf[ row * M_VW + col ] = code;
						attro[ row * M_VW + col ] = pal[ M_SPR_A[ o + sc * h + r ] ];
					}
				}
		}
	}
}

static void weapon( u8 *buf, u8 *attro, int firing, int anim, int swph )
{
	u8 pal[ 256 ];
	palette( pal, anim, 0 );
	s32 ph = swph >> 1;
	s32 p = firing ? 1 : M_SWPIC[ ph ];
	s32 w = M_WPN_WHO[ p * 3 ], h = M_WPN_WHO[ p * 3 + 1 ], o = M_WPN_WHO[ p * 3 + 2 ];
	s32 col0 = M_VW / 2 - ( M_WPN_WHO[ 0 ] >> 1 ) + M_SWCOL[ ph ], row0 = M_VH - h;
	for ( s32 sc = 0; sc < w; sc ++ )
		for ( s32 r = 0; r < h; r ++ )
		{
			u8 code = M_WPN_C[ o + sc * h + r ];
			if ( code )
			{
				buf[ ( row0 + r ) * M_VW + col0 + sc ] = code;
				attro[ ( row0 + r ) * M_VW + col0 + sc ] = pal[ M_WPN_A[ o + sc * h + r ] ];
			}
		}
}

void mzFrame( s32 px, s32 py, s32 ang, const MzObj *obj, int nobj, int firing, int anim,
	int swph, int floor, u8 *codes, u8 *attrs )
{
	u8 attr[ M_VW ], zbuf[ M_VW ];
	static u8 attro[ M_VW * M_VH ];
	mzRender( px, py, ang, floor, firing, codes, attr, zbuf );
	for ( int i = 0; i < M_VW * M_VH; i ++ ) attro[ i ] = 0;
	sprites( px, py, ang, codes, attro, zbuf, obj, nobj, anim );
	weapon( codes, attro, firing, anim, swph );
	for ( int i = 0; i < M_VW * M_VH; i ++ )
		attrs[ i ] = attro[ i ] ? attro[ i ] : attr[ i % M_VW ];
}

#ifdef SKGAME_HOST
extern "C" {
void mz_render( s32 px, s32 py, s32 ang, int floor, int lit, u8 *buf, u8 *attr, u8 *zbuf )
{
	mzRender( px, py, ang, floor, lit, buf, attr, zbuf );
}
void mz_frame( s32 px, s32 py, s32 ang, const s32 *obj, int nobj, int firing, int anim,
	int swph, int floor, u8 *codes, u8 *attrs )
{
	MzObj o[ MZ_MAXOBJ ];
	for ( int i = 0; i < nobj && i < MZ_MAXOBJ; i ++ )
	{
		o[ i ].x = obj[ i * 5 ]; o[ i ].y = obj[ i * 5 + 1 ]; o[ i ].t = obj[ i * 5 + 2 ];
		o[ i ].awake = obj[ i * 5 + 3 ]; o[ i ].tm = obj[ i * 5 + 4 ];
	}
	mzFrame( px, py, ang, o, nobj, firing, anim, swph, floor, codes, attrs );
}
}
#endif

// --- the game: engine.s's rules ------------------------------------------------

// the keys the client reads for the maze: W, S, A, D, Q, E, F3, SPACE
// (8 column masks for $DC00, then 8 row masks for $DC01)
const u8 MZ_KEYS[ 16 ] = { 0xFD, 0xFD, 0xFD, 0xFB, 0x7F, 0xFD, 0xFE, 0x7F,
                           0x02, 0x20, 0x04, 0x04, 0x40, 0x40, 0x20, 0x10 };

static inline int solid( s32 col, s32 row ) { return M_MAP[ ( ( row & 31 ) << 5 ) | ( col & 31 ) ]; }

// engine.s's random: an 8-bit Galois LFSR; *c the bit shifted out
static u32 mzRandom( MzGame *g, u32 *c )
{
	u32 r = g->rnd;
	*c = r & 1;
	r >>= 1;
	if ( *c ) r ^= 0xB8;
	g->rnd = r;
	return r;
}

static void newgame( MzGame *g )
{
	g->px = M_STARTX << 8;
	g->py = M_STARTY << 8;
	g->ang = M_STARTA << 8;
	g->health = 100;
	g->ammo = 50;
	g->left = 0;
	g->state = MZ_PLAY;
	g->cool = g->flash = g->hurt = g->swph = 0;
	g->secs = 0;
	g->secAcc = 0;
	for ( int i = 0; i < MZ_MAXOBJ; i ++ )
	{
		MzObj *o = &g->obj[ i ];
		if ( i < M_NOBJ0 )
		{
			o->x = M_OBJ0[ i * 3 ];
			o->y = M_OBJ0[ i * 3 + 1 ];
			o->t = M_OBJ0[ i * 3 + 2 ];
		} else
			o->x = o->y = o->t = 0;
		o->awake = 0;
		o->tm = ( 20 + 8 * i ) & 255;
		g->hp[ i ] = o->t == 1 ? M_DRONE_HP : o->t == 3 ? M_HEAVY_HP : 0;
		if ( o->t == 1 || o->t == 3 ) g->left ++;
		g->prevx[ i ] = o->x;
		g->prevy[ i ] = o->y;
	}
	g->msg = 0;
}

void mzGameInit( MzGame *g )
{
	for ( u32 i = 0; i < sizeof( *g ); i ++ ) ( (u8 *)g )[ i ] = 0;
	g->rnd = 0xA7;
	g->floor = M_FLOORDEF;
	newgame( g );
	g->state = MZ_TITLE;
	g->msg = 3;
	g->lastspc = 0;
}

static void damage( MzGame *g, s32 d )
{
	g->hurt = 3;
	g->sounds |= 8;
	g->health -= d;
	if ( g->health < 0 ) g->health = 0;
	if ( g->health == 0 )
	{
		g->state = MZ_DEAD;
		g->lastspc = 0x40;
		g->msg = 1;
	}
}

static inline s32 hiAbs( s32 v )
{
	s32 hi = ( v >> 8 ) & 255;
	return hi < 0x80 ? hi : hi ^ 0xFF;
}

static inline int deadzone( s32 v ) { return v >= 32 || v <= -32; }

static void droneai( MzGame *g, int i )
{
	MzObj *o = &g->obj[ i ];
	s32 posx = g->px >> 8, posy = g->py >> 8;
	s32 adx = posx - o->x, ady = posy - o->y;
	s32 t1 = hiAbs( adx ), ty = hiAbs( ady );
	if ( ty >= t1 ) t1 = ty;
	if ( !o->awake )
	{
		if ( t1 >= 6 ) return;
		o->awake = 1;
	}
	if ( t1 != 0 )
	{
		if ( deadzone( adx ) )
		{
			s32 nx, edge;
			if ( adx >= 0 ) { nx = o->x + 10; edge = ( nx + 72 ) >> 8; }
			else            { nx = o->x - 10; edge = ( nx - 72 ) >> 8; }
			if ( !solid( edge, o->y >> 8 ) ) o->x = nx;
		}
		if ( deadzone( ady ) )
		{
			s32 ny, edge;
			if ( ady >= 0 ) { ny = o->y + 10; edge = ( ny + 72 ) >> 8; }
			else            { ny = o->y - 10; edge = ( ny - 72 ) >> 8; }
			if ( !solid( o->x >> 8, edge ) ) o->y = ny;
		}
	}
	// time to fire?
	o->tm = ( o->tm - 1 ) & 255;
	if ( o->tm ) return;
	u32 c;
	u32 r = mzRandom( g, &c );
	o->tm = ( ( r & 31 ) + 25 + c ) & 255;
	if ( t1 >= 6 ) return;
	g->sounds |= 4;
	r = mzRandom( g, &c );
	if ( (s32)( r & 7 ) < t1 ) return;          // missed (more often from afar)
	r = mzRandom( g, &c );
	damage( g, ( r & 7 ) + 4 );
}

static void objupd( MzGame *g )
{
	for ( int i = MZ_MAXOBJ - 1; i >= 0; i -- )
	{
		MzObj *o = &g->obj[ i ];
		if ( o->t == 2 )
		{
			o->tm = ( o->tm - 1 ) & 255;
			if ( o->tm == 0 ) o->t = 0;
		} else
		if ( ( o->t == 1 || o->t == 3 ) && g->state == MZ_PLAY )
			droneai( g, i );
	}
}

static void trigger( MzGame *g, u32 act )
{
	g->fired = 0;
	if ( g->cool ) g->cool --;
	if ( g->flash ) g->flash --;
	if ( !( act & MZ_FIRE ) ) { g->lastspc = 0; return; }
	if ( g->lastspc || g->cool ) return;
	if ( !g->ammo ) return;
	g->ammo --;
	g->cool = 5;
	g->flash = 2;
	g->fired = 1;
	g->sounds |= 1;
}

// the objects in sight (ref.sprites' list): far to near
static int visible( s32 px, s32 py, s32 ang, const MzObj *obj, int nobj, Vis *vis )
{
	if ( ( px & 255 ) == 0 ) px ++;
	if ( ( py & 255 ) == 0 ) py ++;
	s32 c = s8v( M_COS8[ ang ] ), s = s8v( M_COS8[ ( ang - 512 ) & ( M_ANG - 1 ) ] );
	int nv = 0;
	for ( int i = 0; i < nobj; i ++ )
	{
		const MzObj *o = &obj[ i ];
		if ( !o->t ) continue;
		s32 dx = o->x - px, dy = o->y - py;
		if ( !( -4096 <= dx && dx <= 4095 && -4096 <= dy && dy <= 4095 ) ) continue;
		s32 depth = ( dx * c + dy * s ) >> 7;
		s32 lat = ( dy * c - dx * s ) >> 7;
		if ( depth < 64 ) continue;
		s32 hs = M_RECIP[ depth >> 2 ];
		s32 k = M_SIZEIDX[ hs ];
		if ( k == 255 ) continue;
		if ( o->t == 2 )
			k = imin( k + ( ( M_BOOM_TIME - o->tm ) >> 1 ), M_NSIZES - 1 );
		k += ( o->t - 1 ) * M_NSIZES;
		s32 t8 = ( iabs( lat ) * hs ) >> 8;
		if ( t8 >= 256 ) continue;
		s32 off = ( t8 * 138 ) >> 8;
		Vis v = { depth, 40 + ( lat >= 0 ? off : -off ), hs, k, i };
		int j = nv ++;
		while ( j > 0 && vis[ j - 1 ].depth < v.depth ) { vis[ j ] = vis[ j - 1 ]; j --; }
		vis[ j ] = v;
	}
	return nv;
}

// a shot: the nearest object in sight across the middle column, nearer than the wall there
static void shoot( MzGame *g )
{
	static u8 buf[ M_VW * M_VH ];
	u8 attr[ M_VW ], zbuf[ M_VW ];
	s32 px = g->px >> 8, py = g->py >> 8, ang = ( g->ang >> 8 ) & ( M_ANG - 1 );
	mzRender( px, py, ang, 0, 0, buf, attr, zbuf );
	Vis vis[ MZ_MAXOBJ ];
	int nv = visible( px, py, ang, g->obj, MZ_MAXOBJ, vis );
	for ( int n = nv - 1; n >= 0; n -- )
	{
		const Vis *v = &vis[ n ];
		if ( v->hs <= zbuf[ M_VW / 2 ] ) continue;
		s32 w = M_SPR_WHO[ v->k * 3 ];
		s32 d = M_VW / 2 - ( v->cx - ( w >> 1 ) );
		if ( d < 0 || d >= w ) continue;
		MzObj *o = &g->obj[ v->i ];
		if ( o->t == 2 ) return;                // an explosion takes the shot
		if ( -- g->hp[ v->i ] ) return;
		o->t = 2;
		o->tm = M_BOOM_TIME;
		g->left --;
		g->sounds |= 2;
		if ( g->left == 0 )
		{
			g->lastspc = 0x40;
			g->state = MZ_CLEAR;
			g->msg = 2;
		}
		return;
	}
}

void mzGameStep( MzGame *g, u32 act )
{
	g->sounds = 0;
	for ( int i = 0; i < MZ_MAXOBJ; i ++ )
	{
		g->prevx[ i ] = g->obj[ i ].x;
		g->prevy[ i ] = g->obj[ i ].y;
	}
	int restarted = 0;
	if ( g->state != MZ_PLAY )
	{
		if ( ( act & MZ_FIRE ) && g->lastspc != 0x40 )
		{
			g->lastspc = 0x40;
			newgame( g );
			restarted = 1;
		} else
			g->lastspc = act & MZ_FIRE;
		if ( !restarted )
			objupd( g );
	} else
	{
		// the gun's sway (engine.s's move; the move itself is mzGameMove's, every frame)
		if ( act & 0x33 )
			g->swph = ( g->swph + 1 ) & 15; else
		if ( g->swph )
			g->swph = g->swph < 8 ? g->swph - 1 : ( g->swph + 1 ) & 15;
		objupd( g );
	}
	if ( g->state == MZ_PLAY )
	{
		trigger( g, act );
		if ( g->fired ) shoot( g );
	}
	// hurtcol: the background
	if ( g->hurt ) { g->hurt --; g->bg = 8; } else
	if ( g->flash ) g->bg = 1; else
		g->bg = 0;
	g->ticks ++;
}

static void trymove( MzGame *g, s32 ddx, s32 ddy )
{
	if ( ddx )
	{
		s32 nx = g->px + ddx, n8 = nx >> 8, p8 = g->py >> 8;
		s32 edge = ( ddx > 0 ? n8 + M_RADIUS : n8 - M_RADIUS ) >> 8;
		if ( !solid( edge, ( p8 - M_RADIUS ) >> 8 ) && !solid( edge, ( p8 + M_RADIUS ) >> 8 ) )
			g->px = nx;
	}
	if ( ddy )
	{
		s32 ny = g->py + ddy, n8 = ny >> 8, p8 = g->px >> 8;
		s32 edge = ( ddy > 0 ? n8 + M_RADIUS : n8 - M_RADIUS ) >> 8;
		if ( !solid( ( p8 - M_RADIUS ) >> 8, edge ) && !solid( ( p8 + M_RADIUS ) >> 8, edge ) )
			g->py = ny;
	}
}

void mzGameMove( MzGame *g, u32 act, s64 num, s64 den )
{
	const s32 full = M_ANG * 256;
	if ( g->state == MZ_TITLE )
	{
		g->ang = (s32)( ( g->ang + 3 * 256 * num / den ) % full );
		return;
	}
	if ( g->state != MZ_PLAY ) return;
	s32 turn = (s32)( M_TURN * 256 * num / den );
	if ( act & MZ_TURNL ) g->ang -= turn;
	if ( act & MZ_TURNR ) g->ang += turn;
	g->ang = ( ( g->ang % full ) + full ) % full;
	s32 dir = ( g->ang >> 8 ) >> 3;
	s32 mvx = s8v( M_MOVX[ dir ] ), mvy = s8v( M_MOVY[ dir ] );
	// a step's displacement, scaled to this frame, in 1/65536 cells
	#define SC( v ) ( (s32)( (s64)( v ) * 256 * num / den ) )
	if ( act & MZ_FWD )     trymove( g, SC( mvx ), SC( mvy ) );
	if ( act & MZ_BACK )    trymove( g, SC( -mvx ), SC( -mvy ) );
	if ( act & MZ_STRAFEL ) trymove( g, SC( mvy ), SC( -mvx ) );
	if ( act & MZ_STRAFER ) trymove( g, SC( -mvy ), SC( mvx ) );
	#undef SC
}

// --- the Pi's side -----------------------------------------------------------------

#define R24_FILL 0x20
#define SMEAR_MIN 24                    // attribute bytes to change below row 0 before a copy pays

// the title's pictures over the view (engine.s's drawtitle)
static void title( u8 *buf, u8 *attro, int anim )
{
	u8 pal[ 256 ];
	palette( pal, anim, 0 );
	for ( u32 p = 0; p < sizeof( M_TTLROW ) / sizeof( M_TTLROW[ 0 ] ); p ++ )
	{
		s32 w = M_TTL_WHO[ p * 3 ], h = M_TTL_WHO[ p * 3 + 1 ], o = M_TTL_WHO[ p * 3 + 2 ];
		s32 col0 = ( M_VW - w ) / 2, row0 = M_TTLROW[ p ];
		for ( s32 sc = 0; sc < w; sc ++ )
			for ( s32 r = 0; r < h; r ++ )
			{
				u8 code = M_TTL_C[ o + sc * h + r ];
				if ( code )
				{
					buf[ ( row0 + r ) * M_VW + col0 + sc ] = code;
					attro[ ( row0 + r ) * M_VW + col0 + sc ] = pal[ M_TTL_A[ o + sc * h + r ] ];
				}
			}
	}
}

// the view at time now: codes and attributes (rows 0-19); wall: the walls' attributes
static void view( MzPi *pi, u64 now, u8 *wall )
{
	MzGame *g = &pi->g;
	static u8 attro[ M_VW * M_VH ];
	u8 zbuf[ M_VW ];
	s32 px = g->px >> 8, py = g->py >> 8, ang = ( g->ang >> 8 ) & ( M_ANG - 1 );
	int anim = g->ticks & 31;
	mzRender( px, py, ang, g->floor, g->flash != 0, pi->codes, wall, zbuf );
	for ( int i = 0; i < M_VW * M_VH; i ++ ) attro[ i ] = 0;
	// the objects between their last two places
	MzObj obj[ MZ_MAXOBJ ];
	s64 den = pi->period, num = (s64)( now - pi->tlast );
	if ( num < 0 ) num = 0;
	if ( num > den ) num = den;
	for ( int i = 0; i < MZ_MAXOBJ; i ++ )
	{
		obj[ i ] = g->obj[ i ];
		obj[ i ].x = g->prevx[ i ] + (s32)( ( g->obj[ i ].x - g->prevx[ i ] ) * num / den );
		obj[ i ].y = g->prevy[ i ] + (s32)( ( g->obj[ i ].y - g->prevy[ i ] ) * num / den );
	}
	sprites( px, py, ang, pi->codes, attro, zbuf, obj, MZ_MAXOBJ, anim );
	if ( g->state == MZ_TITLE )
		title( pi->codes, attro, anim );
	else
		weapon( pi->codes, attro, g->flash != 0, anim, g->swph );
	for ( int i = 0; i < M_VW * M_VH; i ++ )
		pi->attrs[ i ] = attro[ i ] ? attro[ i ] : wall[ i % M_VW ];
}

static void hudDigits( u8 *hud, s32 at, s32 v, s32 n )
{
	for ( s32 i = n - 1; i >= 0; i -- )
	{
		hud[ at + i ] = 0x80 | ( '0' + v % 10 );
		v /= 10;
	}
}

// the HUD's 400 codes (rows 20-24): engine.s's fields
static void hud( MzPi *pi, u8 *codes )
{
	MzGame *g = &pi->g;
	for ( int i = 0; i < 400; i ++ ) codes[ i ] = M_HUDS[ i ];
	hudDigits( codes, M_HUD_HP, g->health, 3 );
	hudDigits( codes, M_HUD_AMMO, g->ammo, 3 );
	hudDigits( codes, M_HUD_LEFT, g->left, 2 );
	hudDigits( codes, M_HUD_TIME, g->secs % 10000, 4 );
	hudDigits( codes, M_HUD_FPS, pi->fps < 0 ? 0 : pi->fps > 99 ? 99 : pi->fps, 2 );
	hudDigits( codes, M_HUD_RAY, pi->buildUs > 99999 ? 99999 : pi->buildUs, 5 );
	hudDigits( codes, M_HUD_VDC, pi->vdcUs > 99999 ? 99999 : pi->vdcUs, 5 );
	const char *mode = "PI    ";
	for ( int i = 0; i < 6; i ++ )
		codes[ M_HUD_MODE + i ] = 0x80 | ( mode[ i ] >= 'A' && mode[ i ] <= 'Z' ? mode[ i ] - 64 : mode[ i ] );
	for ( int i = 0; i < 4; i ++ )
		codes[ M_HUD_FLOOR + i ] = M_FLTXT[ g->floor * 4 + i ];
	for ( int i = 0; i < 76; i ++ )
		codes[ M_HUD_MSG + i ] = M_MSGS[ g->msg * 76 + i ];
}

void mzPiInit( MzPi *pi, u32 period )
{
	for ( u32 i = 0; i < sizeof( *pi ); i ++ ) ( (u8 *)pi )[ i ] = 0;
	mzGameInit( &pi->g );
	pi->period = period ? period : MZ_STEP_DEFAULT;
	pi->fps = -1;
}

static u32 act( u32 joy, u32 keys )
{
	u32 a = joy & 15;
	if ( joy & 16 ) a |= MZ_FIRE;
	if ( keys & MZ_K_W ) a |= MZ_FWD;
	if ( keys & MZ_K_S ) a |= MZ_BACK;
	if ( keys & MZ_K_A ) a |= MZ_TURNL;
	if ( keys & MZ_K_D ) a |= MZ_TURNR;
	if ( keys & MZ_K_Q ) a |= MZ_STRAFEL;
	if ( keys & MZ_K_E ) a |= MZ_STRAFER;
	if ( keys & MZ_K_SPACE ) a |= MZ_FIRE;
	return a;
}

void mzPiInput( MzPi *pi, u32 joy, u32 keys )
{
	pi->joy = joy;
	pi->keys = keys;
	pi->joyOr |= joy;
	pi->keysOr |= keys;
	u32 press = keys & ~pi->keysLast;
	pi->keysLast = keys;
	if ( press & MZ_K_F3 )
		pi->g.floor = ( pi->g.floor + 1 ) & 3;
}

static inline u32 reg( u8 *out, u32 n, u32 r, u32 v )
{
	out[ n ++ ] = 0xFF;
	out[ n ++ ] = r;
	out[ n ++ ] = v;
	return n;
}

// a sound (engine.s's snd_*): voice, the frequency's high byte, the waveform
static u32 sound( u8 *out, u32 n, u32 voice, u32 freq, u32 wave )
{
	u32 b = 0x40 + voice * 7;
	n = reg( out, n, b + 0, 0 );
	n = reg( out, n, b + 1, freq );
	n = reg( out, n, b + 2, 0 );
	n = reg( out, n, b + 3, 8 );
	n = reg( out, n, b + 5, 0x0A );
	n = reg( out, n, b + 6, 0 );
	n = reg( out, n, b + 4, wave );
	n = reg( out, n, b + 4, wave | 1 );
	return n;
}

u32 mzPiFrame( MzPi *pi, u64 now, u8 *out, u32 outMax )
{
	MzGame *g = &pi->g;
	u32 n = 0, changed = 0;
	pi->fcPos = MZ_NOFC;
	if ( outMax < 1024 ) return 0;
	outMax -= 128;                          // (room for the flip, the colour, the sounds, the end)

	// the steps due (three at most: if far behind, from now)
	if ( !pi->tset ) { pi->tnext = now; pi->lastNow = now; pi->tset = 1; }
	u32 sounds = 0;
	for ( int k = 0; k < 3 && now >= pi->tnext; k ++ )
	{
		mzGameStep( g, act( pi->joyOr | pi->joy, pi->keysOr | pi->keys ) );
		pi->joyOr = pi->keysOr = 0;
		sounds |= g->sounds;
		pi->tlast = pi->tnext;
		pi->tnext += pi->period;
	}
	if ( now >= pi->tnext ) { pi->tlast = now; pi->tnext = now + pi->period; }

	// the player's move and turn, for the time since the last frame
	s64 dt = (s64)( now - pi->lastNow );
	if ( dt > pi->period ) dt = pi->period;
	pi->lastNow = now;
	mzGameMove( g, act( pi->joy, pi->keys ), dt, pi->period );
	if ( g->state == MZ_PLAY )
	{
		g->secAcc += dt;
		while ( g->secAcc >= 2000000 ) { g->secAcc -= 2000000; g->secs ++; }
	}

	// the first frame: the SID's volume, the background, the characters, both screens
	if ( !pi->known )
	{
		n = reg( out, n, 0x40 + 0x18, 0x0F );
		n = reg( out, n, 26, 0 );
		pi->bgShown = 0;
		for ( u32 i = 0; i < 0x4000; i ++ ) pi->mask[ i ] = 0;
		for ( u32 i = 0; i < 0x2000; i ++ )
		{
			pi->want[ 0x2000 + i ] = M_CHARSET[ i ];
			pi->mask[ 0x2000 + i ] = 1;
		}
		for ( u32 b = 0; b < 2; b ++ )
			for ( u32 i = 0; i < 2000; i ++ )
			{
				u32 s = b * 0x1000 + i, a = s + 0x800;
				pi->want[ s ] = i < 1600 ? 0 : M_HUDS[ i - 1600 ];
				pi->want[ a ] = i < 1600 ? 0 : M_HUDA[ i - 1600 ];
				pi->mask[ s ] = pi->mask[ a ] = 1;
			}
		n = skEncode( pi->want, pi->mask, 0, pi->shadow, pi->list, out, n, outMax, &changed, 0, 0x4000 );
		if ( n == SK_NOFIT ) return 0;
		pi->back = 1;                       // (the KERNAL shows screen 0)
	}

	// this frame, into the screen not shown
	u8 wall[ M_VW ];
	view( pi, now, wall );
	u32 B = pi->back * 0x1000, A = B + 0x800;
	u8 hudc[ 400 ];
	hud( pi, hudc );
	for ( u32 i = 0; i < 2000; i ++ )
	{
		u8 c = i < 1600 ? pi->codes[ i ] : hudc[ i - 1600 ];
		u8 a = i < 1600 ? pi->attrs[ i ] : M_HUDA[ i - 1600 ];
		u8 m = 1;
		// a blank 3D character: any blank will do, and so will any colour
		if ( i < 1600 && ( a & 0x80 ) && c < 128 && ( c & 15 ) == 0 ) { c = 0; m = 0; }
		pi->want[ B + i ] = c;
		pi->mask[ B + i ] = 1;
		pi->want[ A + i ] = a;
		pi->mask[ A + i ] = m;
	}
	for ( u32 c = 0; c < M_VW; c ++ )         // row 0: the walls' colours, for the copy down
	{
		pi->want[ A + c ] = wall[ c ];
		pi->mask[ A + c ] = 1;
	}
	u32 ch;
	n = skEncode( pi->want, pi->mask, 1, pi->shadow, pi->list, out, n, outMax, &ch, A, A + 80 );
	if ( n == SK_NOFIT ) { pi->known = 0; return 0; }
	changed += ch;
	// the colours of rows 1-19: copied down from row 0 by the VDC when that saves writes
	u32 differ = 0;
	for ( u32 i = A + 80; i < A + 1600; i ++ )
		if ( pi->mask[ i ] && pi->shadow[ i ] != pi->want[ i ] ) differ ++;
	if ( differ >= SMEAR_MIN )
	{
		out[ n ++ ] = 0xFE; out[ n ++ ] = ( A + 80 ) >> 8; out[ n ++ ] = ( A + 80 ) & 255;
		n = reg( out, n, 24, R24_FILL | 0x80 );
		n = reg( out, n, 32, A >> 8 );
		n = reg( out, n, 33, A & 255 );
		for ( u32 left = 1520; left; )
		{
			u32 k = left > 255 ? 255 : left;
			n = reg( out, n, 30, k );
			left -= k;
		}
		n = reg( out, n, 24, R24_FILL );
		for ( u32 i = 0; i < 1520; i ++ )
			pi->shadow[ A + 80 + i ] = pi->shadow[ A + i ];
	}
	n = skEncode( pi->want, pi->mask, 1, pi->shadow, pi->list, out, n, outMax, &ch, A + 80, A + 2000 );
	if ( n == SK_NOFIT ) { pi->known = 0; return 0; }
	changed += ch;
	n = skEncode( pi->want, pi->mask, 1, pi->shadow, pi->list, out, n, outMax, &ch, B, B + 2000 );
	if ( n == SK_NOFIT ) { pi->known = 0; return 0; }
	changed += ch;

	// at the next blank: show it, with the background's colour
	pi->fcPos = n;
	out[ n ++ ] = 0xFC;
	n = reg( out, n, 12, B >> 8 );
	n = reg( out, n, 20, A >> 8 );
	if ( g->bg != pi->bgShown )
	{
		n = reg( out, n, 26, g->bg );
		pi->bgShown = g->bg;
	}
	// the sounds: a blip each (the gate off again a frame or more later)
	if ( pi->sndOn && now - pi->sndAt >= 80000 )
	{
		if ( pi->sndOn & 1 ) n = reg( out, n, 0x40 + 4, 0x80 );
		if ( pi->sndOn & 2 ) n = reg( out, n, 0x40 + 7 + 4, 0x80 );
		if ( pi->sndOn & 4 ) n = reg( out, n, 0x40 + 14 + 4, 0x20 );
		if ( pi->sndOn & 8 ) n = reg( out, n, 0x40 + 14 + 4, 0x40 );
		pi->sndOn = 0;
	}
	if ( sounds & 1 ) { n = sound( out, n, 0, 0x28, 0x80 ); pi->sndOn |= 1; }
	if ( sounds & 2 ) { n = sound( out, n, 1, 0x06, 0x80 ); pi->sndOn |= 2; }
	if ( sounds & 8 ) { n = sound( out, n, 2, 0x08, 0x40 ); pi->sndOn = ( pi->sndOn & ~4 ) | 8; } else
	if ( sounds & 4 ) { n = sound( out, n, 2, 0x40, 0x20 ); pi->sndOn = ( pi->sndOn & ~8 ) | 4; }
	if ( sounds ) pi->sndAt = now;
	out[ n ++ ] = 0;
	pi->known = 1;
	pi->back ^= 1;
	pi->changed = changed;
	return n;
}

const u8 *mzCharset( void ) { return M_CHARSET; }

// --- when a frame will be on show (MzClock) --------------------------------------

void mzClockInit( MzClock *c )
{
	u8 *b = (u8 *)c;
	for ( u32 i = 0; i < sizeof( *c ); i ++ ) b[ i ] = 0;
	c->period = MZ_FRAME0;
}

void mzClockFlip( MzClock *c, u64 at )
{
	if ( c->flips && at > c->lastFlip )
	{
		// flips come a whole number of the VDC's frames apart
		u64 d = at - c->lastFlip;
		u64 k = ( d + c->period / 2 ) / c->period;
		if ( k >= 1 && k <= 4 )
		{
			u64 p = d / k;
			if ( 5 * p > 4 * c->period && 5 * p < 6 * c->period )
				c->period = ( 15 * c->period + p ) / 16;
		}
	}
	c->lastFlip = at;
	c->flips ++;
}

void mzClockCopy( MzClock *c, u64 cycles, u32 bytes )
{
	if ( bytes < 16 ) return;               // too few to tell
	c->cyc = c->cyc - c->cyc / 8 + cycles;
	c->bytes = c->bytes - c->bytes / 8 + bytes;
}

// the first blank to start after t (the client waits for a blank to start)
static u64 blankAfter( const MzClock *c, u64 t )
{
	if ( t < c->lastFlip ) return c->lastFlip + c->period;
	return c->lastFlip + ( ( t - c->lastFlip ) / c->period + 1 ) * c->period;
}

// the C128's time after a flip until it starts on the next frame (the bytes
// after the $FC, the $00, the request): a little
#define MZ_AFTER 200

u64 mzClockWhen( MzClock *c, u64 now, u64 start, u32 queued, u64 prev, u32 next )
{
	if ( c->flips < 2 || c->bytes == 0 )
		return now;
	// the frame being copied goes on show at its target, or later if its
	// copy takes longer (its size is known: an eighth more for safety)
	u64 shown = now;
	if ( queued )
	{
		u64 cost = queued * c->cyc / c->bytes;
		shown = blankAfter( c, start + cost + cost / 8 );
		if ( prev > shown ) shown = prev;
	}
	// then the new one is copied: about what the last one took (an eighth
	// more for safety, its size not known yet)
	u64 cost = next * c->cyc / c->bytes;
	u64 t = blankAfter( c, shown + MZ_AFTER + cost + cost / 8 );
	// never before the frame before it (a frame shows a blank at least)
	if ( c->lastWhen && t < c->lastWhen + c->period / 2 )
		t = c->lastWhen + c->period;
	c->lastWhen = t;
	return t;
}

#ifdef SKGAME_HOST
extern "C" {
void mz_clock_init( MzClock *c ) { mzClockInit( c ); }
u32 mz_clock_size( void ) { return sizeof( MzClock ); }
void mz_clock_flip( MzClock *c, u64 at ) { mzClockFlip( c, at ); }
void mz_clock_copy( MzClock *c, u64 cycles, u32 bytes ) { mzClockCopy( c, cycles, bytes ); }
u64 mz_clock_when( MzClock *c, u64 now, u64 start, u32 queued, u64 prev, u32 next ) { return mzClockWhen( c, now, start, queued, prev, next ); }
u64 mz_clock_period( MzClock *c ) { return c->period; }
u32 mz_pi_fcpos( MzPi *pi ) { return pi->fcPos; }
u32 mz_pi_size( void ) { return sizeof( MzPi ); }
void mz_pi_init( MzPi *pi, u32 period ) { mzPiInit( pi, period ); }
void mz_pi_input( MzPi *pi, u32 joy, u32 keys ) { mzPiInput( pi, joy, keys ); }
u32 mz_pi_frame( MzPi *pi, u64 now, u8 *out, u32 outMax ) { return mzPiFrame( pi, now, out, outMax ); }
const u8 *mz_pi_shadow( MzPi *pi ) { return pi->shadow; }
const MzGame *mz_pi_game( MzPi *pi ) { return &pi->g; }
int mz_pi_back( MzPi *pi ) { return pi->back; }
void mz_pi_set( MzPi *pi, s32 fps, s32 buildUs, s32 vdcUs ) { pi->fps = fps; pi->buildUs = buildUs; pi->vdcUs = vdcUs; }
const u8 *mz_keys( void ) { return MZ_KEYS; }
}
#endif
