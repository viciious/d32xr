/*
  CALICO

  Renderer phase 7 - Visplanes
*/

#include "r_local.h"
#ifdef MARS
#include "mars.h"
#endif

#define LIGHTCOEF (0x7ffffu << SLOPEBITS)
#define MIPSCALE (1<<24)
#define FLATBITS 6
#define FLATSIZE (1<<FLATBITS)

struct localplane_s;

typedef void (*mapplane_fn)(struct localplane_s* lpl, int, int, const int16_t *, int);

typedef struct localplane_s
{
    visplane_t* pl;
    int lowres;
    const int16_t *cols;
    fixed_t height;
    fixed_t x, y;
    int lightmin, lightmax, lightsub, lightcoef;
#ifndef MARS
    int lightstep; // (lightcoef << 32) / (stretchX * height): light scale per row
#endif
    fixed_t basexscale, baseyscale;

#ifdef MARS
    inpixel_t* ds_source[MIPLEVELS];
#else
    pixel_t* ds_source[MIPLEVELS];
#endif
#if MIPLEVELS > 1
    unsigned maxmip;
    int mipsize[MIPLEVELS];
#endif
    mapplane_fn mapplane;
} localplane_t;

static void R_MapPlane(localplane_t* lpl, int y, int y2, const int16_t *restrict spanstart, int x2) ATTR_DATA_CACHE_ALIGN;
static void R_MapPotatoPlane(localplane_t* lpl, int y, int y2, const int16_t *restrict spanstart, int x2) ATTR_DATA_CACHE_ALIGN;
static void R_PlaneLoop(localplane_t* lpl) __attribute__((noinline)) ATTR_DATA_CACHE_ALIGN;
static void R_PlaneLoopLow(localplane_t* lpl) __attribute__((noinline)) ATTR_DATA_CACHE_ALIGN;
static void R_DrawPlanes2(void) ATTR_DATA_CACHE_ALIGN;
static visplane_t* R_GetNextPlane(uint16_t *sortedvisplanes) ATTR_DATA_CACHE_ALIGN;
void R_DrawPlanes(void) __attribute__((noinline));

static atomic_flag pl_lock = ATOMIC_FLAG_INIT;
#ifdef MARS
#define pl_next MARS_SYS_COMM6
#else
static int pl_next = 0;
#endif

#define R_TryLockPln() (atomic_flag_test_and_set(&pl_lock) == 0)
#define R_LockPln() do { while (atomic_flag_test_and_set(&pl_lock)); } while (0)
#define R_UnlockPln() do { atomic_flag_clear(&pl_lock); } while (0)

//
// Render the horizontal spans determined by R_PlaneLoop
//
static void R_MapPlane(localplane_t* lpl, int y, int y2, const int16_t *restrict spanstart, int x2)
{
    const int lowres = lpl->lowres;
    int step = 1, n = y2 - y + 1;
    int lightv, lightdv;
#ifdef MARS
    const int lightstep = SH2_DIVU_DVDNTL;
#else
    const int lightstep = lpl->lightstep;
#endif

    if (y > y2)
        step = -1, n = y - y2 + 1;

    // lightcoef / distance == lightcoef * (2 * abs(y-centerY)+1) / stretchWidth, linear
    lightv = (y - centerY) * lightstep + (lightstep >> 1);
    lightdv = lightstep;
    if (step < 0)
        lightdv = -lightdv;
    if (lowres)
        x2 >>= 1;

    do {
        int x = spanstart[y];
        fixed_t distance;
        fixed_t xfrac, yfrac, xstep, ystep;
        int light;
        unsigned miplevel = 0, mipsize = FLATSIZE;

        distance = FixedMul(lpl->height, yslope[y]);
        xstep = FixedMul(distance, lpl->basexscale);
        ystep = FixedMul(distance, lpl->baseyscale);

        xfrac = lpl->x + FixedMul(distance, lpl->cols[x*2+0] << PLANECOLSHIFT);
#ifdef MARS
        yfrac = lpl->y - FixedMul(distance, lpl->cols[x*2+1] << (PLANECOLSHIFT+FLATBITS)); // lpl->y is premultiplied by FLATSIZE
#else
        yfrac = lpl->y - FixedMul(distance, lpl->cols[x*2+1] << PLANECOLSHIFT);
#endif

#if MIPLEVELS > 1
        miplevel = (unsigned)distance / MIPSCALE;
        if (miplevel > lpl->maxmip)
            miplevel = lpl->maxmip;
        mipsize = lpl->mipsize[miplevel];

        if (miplevel > 0) {
            unsigned m = miplevel;
            do {
                xfrac >>= 1, xstep >>= 1;
                yfrac >>= 2, ystep >>= 2;
            } while (--m);
        }
#endif

        if (lpl->lightcoef != 0)
        {
            light = lpl->lightsub - D_abs(lightv);
            lightv += lightdv;

            if (light < lpl->lightmin)
                light = lpl->lightmin;
            if (light > lpl->lightmax)
                light = lpl->lightmax;
            light = light >> FRACBITS;
            light <<= 8;
        }
        else
        {
            light = lpl->lightmax;
        }

        if (lowres)
            x >>= 1;

        drawspan[y&1](y, x, x2, light, xfrac, yfrac, xstep, ystep, lpl->ds_source[miplevel], mipsize);
        y += step;
    } while (--n);
}

static void R_MapPotatoPlane(localplane_t* lpl, int y, int y2, const int16_t *restrict spanstart, int x2)
{
    const int lowres = lpl->lowres;
    const int sx2 = lowres ? x2 >> 1 : x2;
    const int step = y > y2 ? -1 : 1;

    for (;;) {
        int x;

        x = spanstart[y];
        if (lowres)
            x >>= 1;

        drawspan[0](y, x, sx2, lpl->lightmax, 0, 0, 0, 0, lpl->ds_source[0], 64);
        if (y == y2)
            break;
        y += step;
    }
}

//
// Lowres spans: determine the spans once per lowres pixel, using the union
// of each even/odd column pair of the visplane as the opening. If the two
// openings of a pair are disjoint, the pair is processed as two virtual
// columns at the same x: the first one ends the spans of the previous
// pixel as usual, the second one ends the first column's spans at the
// current pixel (inclusive) and starts its own spans there.
//
static void R_PlaneLoopLow(localplane_t *lpl)
{
   int pl_x, pl_stopx;
   const uint32_t *pl_openptr;
   int t1, t2, b1, b2, pl_oldtop, pl_oldbottom;
   unsigned v, pend;
   int16_t spanstart[SCREENHEIGHT];
   visplane_t* pl = lpl->pl;
   const mapplane_fn mapplane = lpl->mapplane;

   pl_x       = pl->minx & ~1;
   pl_stopx   = (pl->maxx + 2) & ~1;

   pl_openptr = (const uint32_t *)&pl->open[pl_x];

   t1 = OPENMARK;
   b1 = t1 & 0xff;
   t1 = (unsigned)t1 >> 8;
   v = *pl_openptr;

   // pl_x stays in full resolution units (always even), so that
   // the mapplane functions handle it exactly as before
   do
   {
      int x2;
      int e;

      x2 = pl_x - 1;

      if ((v >> 16) == (v & 0xffff))
      {
         t2 = v & 0xffff;
         pend = 0;
      }
      else
      {
         unsigned ta, ba, tb, bb;

         bb = v & 0xff;
         tb = (v >> 8) & 0xff;
         ba = (v >> 16) & 0xff;
         ta = v >> 24;

         if ((ta > bb + 1 || tb > ba + 1) && ta != 0xff && tb != 0xff)
         {
            // disjoint: first column now, second one as a virtual column
            t2 = v >> 16;
            pend = (v & 0xffff) | 0x10000;
         }
         else
         {
            t2 = ((tb < ta ? tb : ta) << 8) | (bb > ba ? bb : ba);
            pend = 0;
         }
      }

map:
      b2 = t2 & 0xff;
      t2 = (unsigned)t2 >> 8;

      pl_oldtop = t2;
      pl_oldbottom = b2;

      // top diffs
      e = t2 <= b1 ? t2 : b1 + 1;
      if (t1 < e)
      {
        mapplane(lpl, t1, e - 1, spanstart, x2);
        t1 = e;
      }

      // bottom diffs
      e = b2 >= t1 ? b2 : t1 - 1;
      if (b1 > e)
      {
        mapplane(lpl, b1, e + 1, spanstart, x2);
        b1 = e;
      }

      if (pl_x == pl_stopx)
          break;

      while (t2 < t1 && t2 <= b2)
      {
          // top dif spanstarts
          spanstart[t2] = pl_x;
          ++t2;
      }

      while (b2 > b1 && b2 >= t2)
      {
          // bottom dif spanstarts
          spanstart[b2] = pl_x;
          --b2;
      }

      b1 = pl_oldbottom;
      t1 = pl_oldtop;

      if (pend)
      {
         t2 = pend & 0xffff;
         pend = 0;
         x2 = pl_x;
         goto map;
      }

      pl_x += 2;
      v = pl_x < pl_stopx ? *++pl_openptr : ((unsigned)OPENMARK << 16) | OPENMARK;
   }
   while(1);
}

//
// Determine the horizontal spans of a single visplane
//
static void R_PlaneLoop(localplane_t *lpl)
{
   int pl_x, pl_stopx;
   uint16_t *pl_openptr;
   int t1, t2, b1, b2, pl_oldtop, pl_oldbottom;
   int16_t spanstart[SCREENHEIGHT];
   visplane_t* pl = lpl->pl;
   const mapplane_fn mapplane = lpl->mapplane;

   pl_x       = pl->minx;
   pl_stopx   = pl->maxx + 1;

   // see if there is any open space
   if(pl_x >= pl_stopx)
      return; // nothing to map

   pl_openptr = &pl->open[pl_x];

   t1 = OPENMARK;
   b1 = t1 & 0xff;
   t1 = (unsigned)t1 >> 8;
   t2 = *pl_openptr;
  
   do
   {
      int x2;
      int e;

      b2 = t2 & 0xff;
      t2 = (unsigned)t2 >> 8;

      pl_oldtop = t2;
      pl_oldbottom = b2;

      x2 = pl_x - 1;

      // top diffs
      e = t2 <= b1 ? t2 : b1 + 1;
      if (t1 < e)
      {
        mapplane(lpl, t1, e - 1, spanstart, x2);
        t1 = e;
      }

      // bottom diffs
      e = b2 >= t1 ? b2 : t1 - 1;
      if (b1 > e)
      {
        mapplane(lpl, b1, e + 1, spanstart, x2);
        b1 = e;
      }

      if (pl_x == pl_stopx)
          break;

      while (t2 < t1 && t2 <= b2)
      {
          // top dif spanstarts
          spanstart[t2] = pl_x;
          ++t2;
      }

      while (b2 > b1 && b2 >= t2)
      {
          // bottom dif spanstarts
          spanstart[b2] = pl_x;
          --b2;
      }

      b1 = pl_oldbottom;
      t1 = pl_oldtop;
      t2 = ++pl_x < pl_stopx ? *++pl_openptr : OPENMARK;
   }
   while(1);
}

static visplane_t *R_GetNextPlane(uint16_t *sortedvisplanes)
{
    int p;

    R_LockPln();

    p = pl_next;
    pl_next = p + 1;

    R_UnlockPln();

#ifdef MARS
    if (p + vd->visplanes + 1 >= vd->lastvisplane)
        return NULL;
    return vd->visplanes + sortedvisplanes[p*2+1];
#else
    visplane_t *pl = vd->visplanes + p + 1;
    return pl == vd->lastvisplane ? NULL : pl;
#endif
}

static void R_DrawPlanes2(void)
{
    angle_t angle;
    localplane_t lpl;
    visplane_t* pl;
    int extralight;
    fixed_t basexscale, baseyscale;
    fixed_t cXf = centerXFrac;
#ifdef MARS
    const unsigned lightrcp = vd->rcpplanelight;
#endif
    int8_t *colormaps, *colormaps2;

#ifdef MARS
    Mars_ClearCacheLine(&vd->visplanes); // this also takes care of lastvisplane, gsortedvisplanes, sortedvisplanes
    Mars_ClearCacheLines(vd->gsortedvisplanes, (MAXVISPLANES * sizeof(*vd->gsortedvisplanes) + 15) / 16);
    Mars_ClearCacheLines(vd->planecols, (SCREENWIDTH * 2 * sizeof(*vd->planecols)) / 16);
#endif

    if (vd->gsortedvisplanes == NULL)
        return;

    cXf = centerXFrac;
    lpl.cols = vd->planecols;
    lpl.lowres = false;
    if (!lowres && drawspan_lowres)
    {
        cXf >>= 1;
        lpl.lowres = true;
    }

    angle = (vd->viewangle - ANG90) >> ANGLETOFINESHIFT;
    basexscale = FixedDiv(finecosine(angle), cXf);
    baseyscale = FixedDiv(finesine(angle), cXf);

    lpl.x =  vd->viewx;
    lpl.y = -vd->viewy;
    lpl.basexscale =  basexscale;
    lpl.baseyscale = -baseyscale;
#ifdef MARS
    lpl.y *= FLATSIZE;
    lpl.baseyscale *= FLATSIZE;
#endif
    if (vd->fixedcolormap)
    {
        lpl.lightmin = lpl.lightmax = vd->fixedcolormap;
#ifndef MARS
        lpl.lightstep = 0;
#endif
        lpl.lightcoef = 0;
    }

    lpl.mapplane = detailmode == detmode_potato ? R_MapPotatoPlane : R_MapPlane;
    extralight = vd->extralight;

    if (lpl.lowres) {
        colormaps = dc_lcolormaps;
        colormaps2 = dc_lcolormaps2;
    } else {
        colormaps = dc_colormaps;
        colormaps2 = dc_colormaps2;
    }

    while ((pl = R_GetNextPlane((uint16_t *)vd->gsortedvisplanes)) != NULL)
    {
        int light;
        int flatnum;

#ifdef MARS
        //Mars_ClearCacheLines(pl, (sizeof(visplane_t) + 31) / 16);
#endif

        if (pl->minx > pl->maxx)
            continue;

        flatnum = pl->flatandlight&0xffff;

        if (flatnum >= col2flat)
            I_SetThreadLocalVar(DOOMTLS_COLORMAP, colormaps2);
        else
            I_SetThreadLocalVar(DOOMTLS_COLORMAP, colormaps);

        lpl.pl = pl;
        lpl.ds_source[0] = flatpixels[flatnum].data[0];

#if MIPLEVELS > 1
        lpl.mipsize[0] = FLATSIZE;
        lpl.maxmip = texmips ? MIPLEVELS-1 : 0;
        if (lpl.maxmip > 0)
        {
            int j;
            int mipsize = FLATSIZE>>1;
            for (j = 1; j <= (int)lpl.maxmip; j++)
            {
                lpl.ds_source[j] = flatpixels[flatnum].data[j];
                lpl.mipsize[j] = mipsize;
                mipsize >>= 1;
            }
        }
#endif
        lpl.height = (unsigned)D_abs(pl->height);

        if (!vd->fixedcolormap)
        {
            light = ((unsigned)pl->flatandlight>>16);
            lpl.lightmax = light;
            lpl.lightmax += extralight;
            if (lpl.lightmax > 255)
                lpl.lightmax = 255;

#ifdef MARS
            light = light - ((255 - light - light/2) << 1);
#else
            light = light - ((255 - light) << 1);
#endif
            light += extralight;
            if (light < MINLIGHT)
                light = MINLIGHT;
            if (light > lpl.lightmax)
                light = lpl.lightmax;
            lpl.lightmin = light;

            lpl.lightsub = 0;
            if (lpl.lightmax > lpl.lightmin)
            {
                unsigned temp;
                lpl.lightcoef = (lpl.lightmax - lpl.lightmin) << 8;
                temp = ((lpl.lightmax - lpl.lightmin) * 160) << FRACBITS;
                lpl.lightsub = temp / (800 - 160);
            }

            if (detailmode != detmode_potato && lpl.lightsub != 0)
            {
                int t;

                lpl.lightmin <<= FRACBITS;
                lpl.lightmax <<= FRACBITS;

                // perform HWLIGHT calculations on the coefficients
                // to reduce the number of calculations we will do
                // later per column
                t = lpl.lightmax;
                lpl.lightmax = -lpl.lightmin;
                lpl.lightmin = -t;

                lpl.lightsub += 255 * FRACUNIT;
                lpl.lightmax += 255 * FRACUNIT;
                lpl.lightmin += 255 * FRACUNIT;

                lpl.lightcoef >>= 3;
                lpl.lightsub >>= 3;
                lpl.lightmax >>= 3;
                lpl.lightmin >>= 3;

                if (lpl.lightmin < 0)
                    lpl.lightmin = 0;
                if (lpl.lightmax > 31 * FRACUNIT)
                    lpl.lightmax = 31 * FRACUNIT;
            }
            else
            {
                lpl.lightcoef = 0;
                lpl.lightmin = lpl.lightmax = HWLIGHT((unsigned)lpl.lightmax);
            }

#ifndef MARS
            lpl.lightstep = 0;
#endif
            if (lpl.lightcoef != 0)
            {
#ifdef MARS
                // async (lightcoef << 32) / (stretchX * height) in 16.16, read in R_MapPlane
                uint64_t lr = (uint64_t)(unsigned)lpl.lightcoef * lightrcp;
                SH2_DIVU_DVSR = lpl.height;
                SH2_DIVU_DVDNTH = (uint32_t)(lr >> 32);
                SH2_DIVU_DVDNTL = (uint32_t)lr;
#else
                // stretchX * height in 24.8: 16.16 overflows for heights above ~150
                fixed_t projheight = FixedMul(stretchX >> 8, lpl.height);
                lpl.lightstep = FixedDiv(lpl.lightcoef << 8, projheight);
#endif
            }
        }

        if (lpl.lowres)
            R_PlaneLoopLow(&lpl);
        else
            R_PlaneLoop(&lpl);
    }
}

#ifdef MARS

void Mars_Sec_R_DrawPlanes(void)
{
    R_DrawPlanes2();
}

// sort visplanes by flatnum so that texture data 
// has a better chance to stay in the CPU cache

static void Mars_R_SortPlanes(void)
{
    int i, numplanes;
    visplane_t* pl;
    __attribute__((aligned(16)))
    int sortedvisplanes[MAXVISPLANES];
    uint16_t *sortbuf = (uint16_t *)sortedvisplanes;

    i = 0;
    numplanes = 0;
    for (pl = vd->visplanes + 1; pl < vd->lastvisplane; pl++)
    {
        // composite sort key: 1b - sign bit, 7b - negated span length, 8b - flat
        unsigned key = (unsigned)(pl->maxx - pl->minx - 1) >> 4;
        if (key > 127) {
            key = 127;
        }
        // to minimize pipeline stalls, the larger planes must be drawn first, hence length negation
        key = (127 - key) << 8;
        key |= (pl->flatandlight & 0xFF);
        sortbuf[i + 0] = key;
        sortbuf[i + 1] = ++numplanes;
        i += 2;
    }

    D_isort(sortedvisplanes, numplanes);

    vd->gsortedvisplanes = vd->sortedvisplanes;
    for (i = 0; i < numplanes; i++) {
        vd->gsortedvisplanes[i] = sortedvisplanes[i];
    }
}

static void R_PreDrawPlanes(void)
{
    int numplanes;

    Mars_ClearCacheLine(&vd->visplanes); // this also takes care of lastvisplane, gsortedvisplanes, sortedvisplanes

    // check to see if we still need to fill the sorted planes list
    numplanes = vd->lastvisplane - vd->visplanes; // visplane 0 is a dummy plane
    if (numplanes > 1) 
    {
        //Mars_ClearCacheLines(vd->visplanes, (numplanes * sizeof(visplane_t) + 31) / 16);
        if (vd->gsortedvisplanes == NULL) {
            Mars_R_SortPlanes();
        }
    }
}

void Mars_Sec_R_PreDrawPlanes(void)
{
    if (R_TryLockPln())
    {
        R_PreDrawPlanes();
        R_UnlockPln();
    }
}

#endif

//
// Render all visplanes
//
void R_DrawPlanes(void)
{
#ifdef MARS
    if (R_TryLockPln())
    {
        R_PreDrawPlanes();
        R_UnlockPln();
    }
    else
    {
        // the secondary CPU is already on it, take our hands off the bus
        Mars_R_SecWait();
    }

    Mars_R_BeginDrawPlanes();

    R_DrawPlanes2();

    Mars_R_EndDrawPlanes();
#else
    R_DrawPlanes2();
#endif
}

// EOF
