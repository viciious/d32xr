/* R_local.h */

#ifndef __R_LOCAL__
#define __R_LOCAL__

#include "doomdef.h"

extern int16_t viewportWidth, viewportHeight;
extern int16_t centerX, centerY;
extern fixed_t centerXFrac, centerYFrac;
extern fixed_t stretch;
extern fixed_t stretchX;
extern VINT weaponYpos;
extern fixed_t weaponXScale;
extern boolean lowres;

#define	PROJECTION			centerXFrac

#define	PSPRITEXSCALE		FRACUNIT	
#define	PSPRITEYSCALE		FRACUNIT
#define	PSPRITEXISCALE		FRACUNIT
#define	PSPRITEYISCALE		FRACUNIT

#define	ANGLETOSKYSHIFT		22		/* sky map is 256*128*4 maps */

#define	BASEYCENTER			100

#define	WINDOWHEIGHT		(viewportHeight-SBARHEIGHT)

#define	MINZ				(FRACUNIT*4)

#define	FIELDOFVIEW			2048   /* fineangles in the SCREENWIDTH wide window */

#define HEIGHTFRACBITS 		4
#define HEIGHTINTBITS 		(16-HEIGHTFRACBITS)

#define HEIGHT16(x) 		((int16_t)((uint32_t)(x) >> HEIGHTINTBITS))
#define FROMHEIGHT16(x) 	((x)<<HEIGHTINTBITS)

/* */
/* lighting constants */
/* */
#ifdef JAGUAR
#define	LIGHTLEVELS			256		/* number of diminishing */
#define	INVERSECOLORMAP		255
#else
#define	INVERSECOLORMAP		32*256
#endif

#ifdef MARS
#define HWLIGHT(light) ((((255 - (light)) >> 3) & 31) * 256)
#else
#define HWLIGHT(light) -((255 - (light)) << 14) & 0xffffff
#endif

#define MINLIGHT 0

typedef enum
{
	detmode_potato = -1,
	detmode_lowres = 0,
	detmode_normal,

	MAXDETAILMODES
} detailmode_t;

#define DETAILMODE_DEFAULT detmode_lowres

extern VINT detailmode;
extern VINT viewportnum;
extern VINT anamorphicview;

/*
==============================================================================

					INTERNAL MAP TYPES

==============================================================================
*/

/*================ used by play and refresh */

typedef struct
{
	fixed_t		x,y;
} vertex_t;

struct line_s;

typedef	struct
{
	fixed_t		floorheight, ceilingheight;
	uint8_t		floorpic, ceilingpic;	/* if ceilingpic == -1,draw sky */

	uint8_t		lightlevel, special;

	VINT		*lines;				/* [linecount] size */
	VINT		linecount;

	SPTR		soundtarget;		/* thing that made a sound (or null) */
	SPTR		thinglist;			/* list of mobjs in sector */
	SPTR		specialdata;		/* thinker_t for reversable actions */
} sector_t;

typedef struct
{
	VINT		sector;
	uint8_t		toptexture, bottomtexture, midtexture;
	uint8_t		rowoffset;			/* add this to the calculated texture top */
	int16_t		textureoffset;		/* 8.4, add this to the calculated texture col */
} side_t;

typedef struct line_s
{
	VINT		sidenum[2];			/* sidenum[1] will be -1 if one sided */
	VINT 		v1, v2;
	uint8_t		flags, special;
} line_t;

#define LD_SIDESECTOR(ld,s) (&sectors[sides[(ld)->sidenum[s]].sector])
#define LD_FRONTSECTOR(ld) LD_SIDESECTOR(ld,0)
#define LD_BACKSECTOR(ld) ((ld)->sidenum[1] >= 0 ? LD_SIDESECTOR(ld,1) : NULL)

typedef struct subsector_s
{
	VINT		firstline;
	VINT 		sector;
} subsector_t;

#define SSEC_NUMLINES(ss) ((ss+1)->firstline - (ss)->firstline)
#define SSEC_SECTOR(ss) (&sectors[(ss)->sector])

// truncate offset to 14 bits along the way
#define SEG_PACK(seg,side) do { seg_t *s = (seg); s->linedef <<= 1; s->linedef |= (!!(side)); } while (0)
#define SEG_UNPACK_LINEDEF(seg) ((seg)->linedef>>1)
#define SEG_UNPACK_V1(seg) ((seg)->v1)
#define SEG_UNPACK_V2(seg) ((seg)->v2)
#define SEG_UNPACK_SIDE(seg) ((seg)->linedef & 1)

typedef struct seg_s
{
	int16_t	linedef;
	int16_t	v1, v2;
} seg_t;


typedef struct
{
	int16_t		x,y,dx,dy;			/* partition line */
	uint16_t	children[2];		/* if NF_SUBSECTOR its a subsector */
	uint16_t 	encbbox[2]; 		/* encoded bounding box for each child */
} node_t;

#ifndef MIPLEVELS
#define MIPLEVELS 1
#endif

#define FLATBITS 6
#define FLATSIZE (1<<FLATBITS)

typedef struct
{
	VINT	mincol, maxcol;
	uint8_t	minrow, maxrow;
	VINT 	texturenum;
} texdecal_t;

typedef struct
{
	char		name[8];		/* for switch changing, etc */
	VINT		width;
	VINT		height;
	VINT		lumpnum;
	uint16_t	decals;
#if MIPLEVELS > 1
	VINT		mipcount;
#endif
#ifdef MARS
	inpixel_t 	*data[MIPLEVELS];
#else
	pixel_t		*data[MIPLEVELS];			/* cached data to draw from */
#endif
	int8_t 		*colormaps;
#ifndef MARS
	int			usecount;		/* for precaching */
	int			pad;
#endif
} texture_t;

typedef struct
{
#ifdef MARS
	inpixel_t 	*data[MIPLEVELS];
#else
	pixel_t		*data[MIPLEVELS];			/* cached data to draw from */
#endif
} flattex_t;

/*
==============================================================================

						OTHER TYPES

==============================================================================
*/

/* Sprites are patches with a special naming convention so they can be  */
/* recognized by R_InitSprites.  The sprite and frame specified by a  */
/* thing_t is range checked at run time. */
/* a sprite is a patch_t that is assumed to represent a three dimensional */
/* object and may have multiple rotations pre drawn.  Horizontal flipping  */
/* is used to save space. Some sprites will only have one picture used */
/* for all views.   */

typedef struct
{
	VINT		lump;	/* lump to use for view angles 0-7 */
						/* if lump[1] == -1, use 0 for any position */
} spriteframe_t;

typedef struct
{
	short			numframes;
	short			firstframe; /* index in the spriteframes array */
} spritedef_t;

extern	spriteframe_t	*spriteframes;
extern	VINT 			*spritelumps;
extern	spritedef_t		*sprites;

/*
===============================================================================

							MAP DATA

===============================================================================
*/

#define LINETAGS_HASH_BSHIFT 	4
#define LINETAGS_HASH_SIZE 		(1<<LINETAGS_HASH_BSHIFT)

extern	VINT		numvertexes;
extern	mapvertex_t	*vertexes;

extern	VINT		numsegs;
extern	seg_t		*segs;

extern	VINT		numsectors;
extern	sector_t	*sectors;

extern	VINT		numsubsectors;
extern	subsector_t	*subsectors;

extern	VINT		numnodes;
extern	node_t		*nodes;

extern	VINT		numlines;
extern	line_t		*lines;

extern 	VINT 		numlinetags;
extern 	VINT	 	*linetags;

extern 	VINT 		numsectortags;
extern 	VINT 		*sectortags;

extern	VINT		numsides;
extern	side_t		*sides;

extern 	VINT 		segspage;

extern 	int16_t 	worldbbox[4];

/*============================================================================= */

extern VINT viewportNum;
extern const VINT numViewports;

/*
===============================================================================
=
= R_MulsW
=
= Signed 16x16 -> 32-bit product of the low 16 bits of a and b. GCC emits
= mul.l for int16_t operands that are not loaded straight from memory, so
= on MARS this forces muls.w.
===============================================================================
*/
#ifdef MARS
static ATTR_FORCE_INLINE
int R_MulsW(int a, int b)
{
	int r;
	__asm ("muls.w %1,%2\n\tsts macl,%0" : "=r"(r) : "r"(a), "r"(b) : "macl");
	return r;
}
#else
#define R_MulsW(a,b) ((int16_t)(a) * (int16_t)(b))
#endif

/*
===============================================================================
=
= R_PointOnSide
=
= Returns side 0 (front) or 1 (back)
===============================================================================
*/
static ATTR_FORCE_INLINE
int R_PointOnSide (int x, int y, node_t *node)
{
	int32_t	dx,dy;
	int32_t r1, r2;

#ifdef MARS
	/* muls.w only reads the low 16 bits, and the low 16 bits of */
	/* (x - (nx << 16)) >> 16 equal (x >> 16) - nx */
	dx = (x >> FRACBITS) - node->x;
	__asm volatile(
		"muls.w %0,%1\n\t"
		: : "r"(node->dy), "r"(dx) : "macl", "mach");
	dy = (y >> FRACBITS) - node->y;
	__asm volatile(
		"sts macl, %0\n\t"
		"muls.w %2,%3\n\t"
		"sts macl, %1\n\t"
		: "=&r"(r1), "=&r"(r2) : "r"(dy), "r"(node->dx) : "macl", "mach");
#else
	dx = x - ((fixed_t)node->x << FRACBITS);
	dx >>= FRACBITS;
	r1 = node->dy * dx;
	dy = y - ((fixed_t)node->y << FRACBITS);
	dy >>= FRACBITS;
	r2 = dy * node->dx;
#endif

    return (r1 <= r2);
}

//
// To get a global angle from Cartesian coordinates, the coordinates are
// flipped until they are in the first octant of the coordinate system,
// then the y (<= x) is scaled and divided by x to get a tangent (slope)
// value which is looked up in the tantoangle table.
//
void	R_InitData (void);
void	R_SetViewportSize(int num);
int		R_DefaultViewportSize(void); // returns the viewport id for fullscreen, low detail mode
void	R_SetDrawFuncs(boolean finale);
void 	R_SetTextureData(texture_t *tex, uint8_t *start, int size, boolean skipheader);
void 	R_SetFlatData(int f, uint8_t *start, int size);
void	R_ClearTextures(void);
void	R_SetupLevel(int gamezonemargin);
void 	R_EnableLowResMode(boolean enable);

#define PLANECOLSHIFT 2

// how much memory should be left free in the main zone after allocating the texture cache
// can be increased for the Icon of Sin
#define DEFAULT_GAME_ZONE_MARGIN 8*1024

typedef void (*drawcol_t)(int, int, int, int, fixed_t, fixed_t, inpixel_t*, int);
typedef void (*drawspan_t)(int, int, int, int, fixed_t, fixed_t, fixed_t, fixed_t, inpixel_t*, int);

extern drawcol_t drawcol;
extern drawcol_t drawfuzzcol;
extern drawcol_t drawcolnpo2;
extern drawspan_t drawspan[2];
extern drawcol_t draw4bcol;
extern drawcol_t draw4bcolnpo2;
extern boolean drawspan_lowres;

#define DRAWCODE_RAM_SIZE 1024

#define DECLARE_DRAWCODERANGE(name) \
	extern const unsigned char name##_start[]; \
	extern const unsigned char name##_end[]

DECLARE_DRAWCODERANGE(I_DrawColumnLowA);
DECLARE_DRAWCODERANGE(I_DrawColumnNPo2LowA);
DECLARE_DRAWCODERANGE(I_DrawFuzzColumnLowA);
DECLARE_DRAWCODERANGE(I_DrawSpanLowA);
DECLARE_DRAWCODERANGE(I_DrawSpanLowSwapA);
DECLARE_DRAWCODERANGE(I_Draw4bColumnLowA);
DECLARE_DRAWCODERANGE(I_Draw4bColumnNPo2LowA);
DECLARE_DRAWCODERANGE(I_DrawColumnA);
DECLARE_DRAWCODERANGE(I_DrawColumnNPo2A);
DECLARE_DRAWCODERANGE(I_DrawFuzzColumnA);
DECLARE_DRAWCODERANGE(I_DrawSpanA);
DECLARE_DRAWCODERANGE(I_Draw4bColumnA);
DECLARE_DRAWCODERANGE(I_Draw4bColumnNPo2A);

#define FUZZTABLE		64
#define FUZZMASK		(FUZZTABLE-1)
extern short fuzzoffset[FUZZTABLE];

/* to get a global angle from cartesian coordinates, the coordinates are */
/* flipped until they are in the first octant of the coordinate system, then */
/* the y (<=x) is scaled and divided by x to get a tangent (slope) value */
/* which is looked up in the tantoangle[] table.  The +1 size is to handle */
/* the case when x==y without additional checking. */
#define	SLOPERANGE	2048
#define	SLOPEBITS	11
#define	DBITS		(FRACBITS-SLOPEBITS)

#ifdef MARS
extern angle_t* const tantoangle;
#else
extern const angle_t tantoangle[SLOPERANGE + 1];
#endif

extern	fixed_t *yslope/*[SCREENHEIGHT]*/;
extern	uint16_t *distscale/*[SCREENWIDTH]*/;

#define OPENMARK 0xff00
#ifdef MARS
#define MARKEDOPEN(x) ((int8_t)((x)>>8) == -1)
#else
#define MARKEDOPEN(x) ((x) == OPENMARK)
#endif

extern	VINT		extralight;

#ifdef MARS
__attribute__((aligned(16)))
#endif
extern pixel_t* viewportbuffer;

/* The xtoviewangleangle[] table maps a screen pixel to the lowest viewangle */
/* that maps back to x ranges from clipangle to -clipangle */
extern	uint16_t		*xtoviewangle/*[SCREENWIDTH+1]*/;

#ifdef MARS
fixed_t finetangent(angle_t angle);
#else
extern	const fixed_t		finetangent_[FINEANGLES/2];
#define finetangent(x)		finetangent_[x]
#endif

extern	VINT			*validcount;
extern	VINT			framecount;

#ifndef MARS
extern	int		phasetime[9];
#endif



/* */
/* R_data.c */
/* */
extern	jagobj_t 	skytexture;
extern 	inpixel_t 	*skydata;

extern	VINT		numtextures;
extern	texture_t	*textures;
extern 	boolean 	texmips;

extern 	VINT 		numdecals;
extern 	texdecal_t  *decals;

extern	uint8_t			*flattranslation;		/* for global animation */
extern	uint8_t			*texturetranslation;	/* for global animation */

/*
 * Per-level texture sorting: sidedefs hold a uint8_t index into textures[], so at level load
 * the textures the level uses are moved to textures[1..MAXTEXTURES-1] and everything else
 * is shifted beyond that range. Positions in textures[] are therefore only valid for one level;
 * always look textures up by name (R_CheckTextureNumForName).
 */
#define MAXTEXTURES 256					/* uint8_t index space, 0 = no texture */

void	R_BeginLevelTextures(VINT *texdest);	/* dest: caller's stack array of numtextures VINTs */
int		R_LevelTexture(VINT *dest, int pos);			/* current position -> position after sorting, marks it used */
int		R_LocalTexture(const VINT *texdest, int pos);			/* same, 0 if the level hasn't used it */
void	R_EndLevelTextures(VINT *texdest);			/* sorts textures[], remaps decals */
int		P_TextureAnimRange(int pos, int *first);
void	P_RemapPicAnims(const VINT *texdest);
void	P_RemapSwitchList(VINT *texdest);
extern	flattex_t		*flatpixels;

extern	VINT		firstflat, numflats, col2flat;

extern 	int 		*poffsets;
extern 	uint16_t 	*plengths;
extern	VINT		firstsprite, numsprites, numspriteframes;

extern int8_t* dc_colormaps;
extern int8_t* dc_colormaps2;

extern int8_t* dc_hcolormaps;
extern int8_t* dc_hcolormaps2;

extern int8_t* dc_lcolormaps;
extern int8_t* dc_lcolormaps2;

extern uint8_t* dc_playpals, *dc_cshift_playpals;

#ifdef MARS
#define R_SpritePixelsLength(lumpnum) BIGSHORT(plengths[(lumpnum)-firstsprite])

#define R_CheckSpritePixels(lumpnum) I_RemapPtr((void *)(wadfile[PWAD_NONE].fileptr + BIGLONG(poffsets[(lumpnum)-firstsprite])))

#define R_CheckPixels(lumpnum) (void *)(W_POINTLUMPNUM(lumpnum))

// auto-detect presence of jagobj_t header
void *R_SkipJagObjHeader(void *data, int size, int width, int height, jagobj_t **header);
#endif

void R_InitTextures(void);
void R_InitFlats(void);
int	R_FlatNumForName(const char* name);
int	R_CheckTextureNumForName(const char* name);
void	R_InitMathTables(void);
void	R_InitSpriteDefs(const char** namelist);
void R_InitColormaps(void);
boolean R_CompositeColumn(int colnum, texture_t *tex, inpixel_t *src, inpixel_t *dst, int height, int miplevel) ATTR_DATA_CACHE_ALIGN;

/*
==============================================================================

					TEXTURE CACHING

==============================================================================
*/
typedef struct
{
	int reqcount_le;
	int reqfreed;
	int numlocked;

	int zonesize;
	void* zone;
} r_texcache_t;

typedef struct
{
	char name[8];
	uint16_t pixels;
	int8_t lifecount, maxlifecount;
	void** userp;
	void *userpold;
} texcacheblock_t;

extern r_texcache_t r_texcache;

#define CACHE_FRAMES_WALLS 3
#define CACHE_FRAMES_FLATS 3
#define CACHE_FRAMES_LOCKED -1 /* never aged or evicted, freed by R_EvictTexCacheEntry */

void R_InitTexCache(r_texcache_t* c);
void R_InitTexCacheZone(r_texcache_t* c, int zonesize);
void R_AddToTexCache(r_texcache_t* c, int id, int pixels, void **userp, int lifecount, const char *name);
void R_ClearTexCache(r_texcache_t* c);
void R_EvictTexCacheEntry(r_texcache_t* c, void *data);
int R_InTexCache(r_texcache_t* c, void *p) ATTR_DATA_CACHE_ALIGN;
boolean R_TouchIfInTexCache(r_texcache_t* c, void *p);
void R_PostTexCacheFrame(r_texcache_t* c);
int R_DebugTexCache(r_texcache_t* c, char *buf, int nume, int elemsize);

/*
==============================================================================

					COMMAND QUE STRUCTURES

==============================================================================
*/

#define	AC_ADDFLOOR			1
#define	AC_ADDCEILING		2
#define	AC_TOPTEXTURE		4
#define	AC_BOTTOMTEXTURE	8
#define	AC_NEWCEILING		16
#define	AC_NEWFLOOR			32
#define	AC_TOPSIL			64
#define	AC_BOTTOMSIL		128
#define	AC_SOLIDSIL			256
#define	AC_ADDSKY			512
#define	AC_DRAWN			1024
#define	AC_MIDTEXTURE		2048
#define	AC_SOLIDCLIP		4096 	// the columns of this seg are gone for all the
									// segs that come after it, so the clipbounds it 
									// leaves behind are never looked at again

typedef struct
{
/* */
/* filled in by early prep */
/* */
	/* !!! THE FOLLOWING SECTION MUST BE LARGE ENOUGH */
	/* !!! TO ACCOMODATE VISSPRITE_T STRUCTURE, GETS */
	/* !!! OVERWRITTEN AFTER PHASE 7 - BEGIN */
	fixed_t		uzstart;	/* u = ustep*(x-start) * iscale(x) */
	fixed_t 	uoffset;    /* u at x = start */
	fixed_t		uzstep;		/* u is linear in x */

	// 12.4 fixed point
	int16_t		t_topheight;
	int16_t		t_bottomheight;
	int16_t		t_texturemid;
	int16_t		b_bottomheight;
	int16_t		b_texturemid;
	int16_t		b_topheight;
	int16_t		ceilingheight;
	int16_t 	floorheight;
	int16_t 	floornewheight;
	int16_t 	ceilingnewheight;

	/* !!! THE SECTION ABOVE MUST BE LARGE ENOUGH */
	/* !!! TO ACCOMODATE VISSPRITE_T STRUCTURE, GETS */
	/* !!! OVERWRITTEN AFTER PHASE 7 - END */

	int16_t 	m_texturemid;

	union {
		struct {
			uint8_t     floorpicnum;
			uint8_t     ceilingpicnum;
		};
		VINT picnums; // VRAM hack
	};

	VINT 		m_texturenum;
	VINT		t_texturenum;
	VINT		b_texturenum;

	int8_t 		miplevels[2];

	union {
		fixed_t		scalestep;		/* polar angle to start at phase1, then scalestep after phase2 */
		line_t    	*li;
	};
	union {
		fixed_t		scalefrac;
		side_t    	*si;
	};
	union {
		fixed_t		scale2;
		sector_t  	*front_sector;
	};

	short		actionbits;
	short	seglightlevel;

/* */
/* filled in by bsp */
/* */
	VINT			start;
	VINT			stop;					/* inclusive x coordinates */
	union
	{
		int32_t         v1i;
		seg_t			*seg;
		mapvertex_t		v1;
	};

	union
	{
		int32_t         v2i;
		mapvertex_t		v2;
	};

	union {
		uint16_t 	*clipbounds;
		sector_t 	*back_sector;
	};
} viswall_t;

#define	MAXWALLCMDS		200

/* A vissprite_t is a thing that will be drawn during a refresh */
typedef struct vissprite_s
{
	VINT		x1, x2;			/* clipped to screen edges column range */
	fixed_t		startfrac;		/* horizontal position of x1 */
	fixed_t		xscale;
	fixed_t		xiscale;		/* negative if flipped */
	fixed_t		yscale;
	int16_t		texturemid;
	VINT 		patchnum;
	VINT		colormap;		/* < 0 = shadow draw */
	VINT 		colormap2;
	int16_t		gx,gy;	/* global coordinates */
#ifndef MARS
	pixel_t		*pixels;		/* data patch header references */
#endif
} vissprite_t;

#define	MAXVISSPRITES	MAXWALLCMDS

void R_DrawVisSprite(vissprite_t *vis, unsigned short *spropening, int x, int stopx) ATTR_DATA_CACHE_ALIGN;

#define	MAXOPENINGS		SCREENWIDTH*18

#define	MAXVISSSEC		128

typedef struct visplane_s
{
	union {
		uint32_t	key;			/* height16<<16 | light<<8 | picnum */
		struct {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
			int16_t		height16;	/* HEIGHT16() of height relative to viewz */
			uint8_t		light;
			uint8_t		picnum;
#else
			uint8_t		picnum;
			uint8_t		light;
			int16_t		height16;
#endif
		};
	};
	VINT		minx, maxx;
	struct visplane_s	*next;
	unsigned short		*open/*[SCREENWIDTH+2]*/;		/* top<<8 | bottom */ /* leave pads for [minx-1]/[maxx+1] */
} visplane_t;

#define STACKVISPLANES	8
#define	MAXVISPLANES	32

#define NUM_VISPLANES_BUCKETS 32

/* pack a visplane key; must match the field layout in visplane_t */
#define R_PLANEKEY(h16, light, pic) \
	(((uint32_t)(uint16_t)(h16) << 16) | (((uint32_t)(light) & 0xff) << 8) | (uint32_t)(uint8_t)(pic))

void R_MarkOpenPlane(visplane_t* pl, int lo, int hi)
ATTR_DATA_CACHE_ALIGN
;

visplane_t *R_FindPlane(uint32_t key, int start, int stop)
ATTR_DATA_CACHE_ALIGN
;

void R_InitClipBounds(uint32_t *clipbounds)
ATTR_DATA_CACHE_ALIGN
;

#define MAX_COLUMN_LENGTH 128
#if MIPLEVELS > 1
#define COLUMN_CACHE_SIZE MAX_COLUMN_LENGTH * 2
#else
#define COLUMN_CACHE_SIZE MAX_COLUMN_LENGTH
#endif

/* view space transform, set up by R_Setup: */
/* tz = x*cos + y*sin - tz0 (forward), tx = y*cos - x*sin - tx0 (to the left) */
/* for map unit x, y (int16), in Q13 map units; two mac.w each in R_BSP */
typedef struct
#ifdef MARS
__attribute__((aligned(16)))
#endif
{
	int16_t		cs[4];			/* cos, sin, -sin, cos (Q13) */
	fixed_t		ntz0, ntx0;		/* -tz0, -tx0 (Q13) */
} viewtransform_t;

typedef struct
#ifdef MARS
__attribute__((aligned(16)))
#endif
{
	fixed_t		viewx, viewy, viewz;
	angle_t		viewangle;
	fixed_t		viewcos, viewsin;
	int32_t		rcpcenterx;	/* 2^32 / centerX, for dividing by centerX with a multiply */
#ifdef MARS
	uint32_t	rcpplanelight;	/* 2^48 / stretchX, plane light step = (lightcoef * lightrcp) / height */
#endif
	viewtransform_t	xf;
	pspdef_t	*psprites, *lastpsprite;
	VINT		lightlevel;
	VINT		extralight;
	VINT		displayplayer;
	VINT		fixedcolormap;
	VINT		fuzzcolormap;
	VINT 		shadow;

	/* */
	/* walls */
	/* */
	viswall_t * volatile viswalls/*[MAXWALLCMDS] __attribute__((aligned(16)))*/;
	viswall_t * volatile lastwallcmd;

	/* */
	/* sprites */
	/* */
#ifdef MARS
	__attribute__((aligned(16)))
#endif
	viswall_t	* volatile vissprites/*[MAXVISSPRITES]*/;
	viswall_t   * volatile vispsprite_p, * volatile vissprite_p;
	volatile int sprscreenhalf; /* sprite draw split point, set by R_SortSprites */
	viswall_t	* volatile vispsprites/*[NUMPSPRITES]*/;

	/* sorted sprite keys, [0] = count; in the work buffer, because */
	/* the secondary CPU keeps drawing sprites after R_RenderPlayerView */
	/* returns. Shares memory with sortedvisplanes. */
	int * volatile gsortedsprites/*[MAXVISSPRITES+1]*/;

	/* */
	/* subsectors */
	/* */
	volatile sector_t		**vissectors/*[MAXVISSSEC]*/, **lastvissector;

	/* per-frame {cos, sin} of each column's view angle, times distscale, */
	/* >> PLANECOLSHIFT to fit 16 bits */
	int16_t	*planecols/*[SCREENWIDTH*2]*/;

	/* */
	/* planes */
	/* */
#ifdef MARS
	__attribute__((aligned(16)))
#endif
	visplane_t		* volatile visplanes/*[MAXVISPLANES]*/;
	visplane_t		* volatile lastvisplane;
	int * volatile gsortedvisplanes; // becomes non-NULL when sorted
	int * volatile sortedvisplanes;
	visplane_t **visplanes_hash; /* only accessible by the second SH2! */

	/* */
	/* openings / misc refresh memory */
	/* */
	unsigned short	* volatile segclip, * volatile lastsegclip;

	uint8_t *columncache[2]; // composite column cache for both CPUs

#ifdef MARS
	__attribute__((aligned(16)))
#endif
	/* volatile, so reads can't be moved above Mars_ClearCacheLine */
	volatile sector_t ** volatile pvissector;
	volatile mobj_t * volatile psecthing;
} viewdef_t;

extern	viewdef_t	*vd;

#endif		/* __R_LOCAL__ */
