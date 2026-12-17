/*
  CALICO

  Tracer attack code
  
  The MIT License (MIT)
  
  Copyright (c) 2015 James Haley, Olde Skuul, id Software and ZeniMax Media
  
  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:
  
  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.
  
  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.
*/

#include "doomdef.h"
#include "p_local.h"

#define MAXINTERCEPTS 64
#define ROW_CACHE_SIZE 8

// A line will be shootdiv'd from the middle of shooter in the direction of
// attackangle until either a shootable mobj is within the visible
// aimtopslope / aimbottomslope range, or a solid wall blocks further
// tracing.  If no thing is targeted along the entire range, the first line
// that blocks the midpoint of the shootdiv will be hit.

// CALICO: removed type punning by bringing back intercept_t
typedef struct intercept_s
{
    union ptr_u
    {
        mobj_t* mo;
        line_t* line;
    } d;
    fixed_t frac;
} intercept_t;

typedef struct
{
   VINT row, minx, maxx, pad; // 8 bytes: written every block, so keep stores 16-bit
} cacherow_t;

typedef struct
{
   int16_t   sidec[4];
   fixed_t   sidek;
   fixed_t   ssx1, ssy1;
   intercept_t *intercepts;
   int16_t   interceptcount;
   int16_t   shootdivpositive;
   mobj_t    *shooter;
   fixed_t   fraclimit;
   line_t    *lines;
   uintptr_t linespan;       // (char *)lastline - (char *)lines
   fixed_t   attackrange;
   fixed_t   shootz;
   fixed_t   aimbottomslope;
   fixed_t   aimtopslope;
   fixed_t   aimmidslope;
   line_t    *shootline;
   fixed_t   firstlinefrac;
   mobj_t    *shootmobj;
   fixed_t   shootslope;
   fixed_t   shootx, shooty;
   divline_t shootdiv;
   int       shootx2, shooty2;
   cacherow_t cacherows[ROW_CACHE_SIZE];
} shootWork_t;

static fixed_t PA_SightCrossLine(shootWork_t *sw, mapvertex_t *v1, mapvertex_t *v2) ATTR_DATA_CACHE_ALIGN;
static boolean PA_ShootLine(shootWork_t *sw, line_t* li, fixed_t interceptfrac) ATTR_DATA_CACHE_ALIGN;
static boolean PA_ShootThing(shootWork_t *sw, mobj_t* th, fixed_t interceptfrac) ATTR_DATA_CACHE_ALIGN;
static void PA_CrossBlock(shootWork_t *sw, int blockx, int blocky) ATTR_DATA_CACHE_ALIGN;
static void PA_CrossBlockmap(shootWork_t *sw) ATTR_DATA_CACHE_ALIGN;
static void PA_ClipToWall(shootWork_t *sw, int blockx, int blocky, int *nx, int *ny) ATTR_DATA_CACHE_ALIGN;
void P_Shoot2(lineattack_t *la) ATTR_DATA_CACHE_ALIGN;
#define PA_BlockInBlockmap(blockx,blocky) ((unsigned)(blockx) < (unsigned)bmapwidth && (unsigned)(blocky) < (unsigned)bmapheight)

//
// First checks the endpoints of the line to make sure that they cross the
// sight trace treated as an infinite line.
//
// If so, it calculates the fractional distance along the sight trace that
// the intersection occurs at.  If 0 < intercept < 1.0, the line will block
// the sight.
//
static fixed_t PA_SightCrossLine(shootWork_t *sw, mapvertex_t *v1, mapvertex_t *v2)
{
   fixed_t a1, a2, s1, den;
   fixed_t dx, dy, ndx, ndy;

   // a = ndy*(v->x - ssx1) - ndx*(v->y - ssy1): sign bit set when the
   // vertex is on the back side of the sight trace
   P_VertexSides(sw->sidec, sw->sidek, &v1, &v2, &a1, &a2);

   if ((a1 ^ a2) >= 0)
      return -1; // line isn't crossed

   // the trace end's distance s2 isn't needed on its own: s1 + s2 is the
   // line normal dotted with the trace direction (end - start), which is
   // exactly a2 - a1
   den = a2 - a1;

   dx = v1->x - sw->ssx1;
   dy = v1->y - sw->ssy1;

   ndx = v1->y - v2->y; // vector normal to world line
   ndy = v2->x - v1->x;

   s1 = ndx * dx + ndy * dy; // distance projected onto normal

   /* try to quickly decide by looking at sign bits */
   if ( (s1 ^ den)&0x80000000 )
      return -1;

   return FixedDiv(s1, den);
}

//
// Handle shooting a line.
//
static boolean PA_ShootLine(shootWork_t *sw, line_t *li, fixed_t interceptfrac)
{
   fixed_t   slope;
   fixed_t   dist;
   sector_t *front, *back;
   fixed_t   opentop, openbottom;

   if (li->special)
		P_ShootSpecialLine (sw->shooter, li);

   if(li->sidenum[1] < 0)
   {
      if(!sw->shootline)
      {
         sw->shootline = li;
         sw->firstlinefrac = interceptfrac;
      }
      return false;
   }

   // crosses a two-sided line
   front = LD_FRONTSECTOR(li);
   back  = LD_BACKSECTOR(li);

   if(front->ceilingheight < back->ceilingheight)
      opentop = front->ceilingheight;
   else
      opentop = back->ceilingheight;

   if(front->floorheight > back->floorheight)
      openbottom = front->floorheight;
   else
      openbottom = back->floorheight;

   dist = FixedMul(sw->attackrange, interceptfrac);

   if(front->floorheight != back->floorheight)
   {
      slope = FixedDiv(openbottom - sw->shootz, dist);
      if(slope >= sw->aimmidslope && !sw->shootline)
      {
         sw->shootline = li;
         sw->firstlinefrac = interceptfrac;
      }
      if(slope > sw->aimbottomslope)
         sw->aimbottomslope = slope;
   }

   if(front->ceilingheight != back->ceilingheight)
   {
      slope = FixedDiv(opentop - sw->shootz, dist);
      if(slope <= sw->aimmidslope && !sw->shootline)
      {
         sw->shootline = li;
         sw->firstlinefrac = interceptfrac;
      }
      if(slope < sw->aimtopslope)
         sw->aimtopslope = slope;
   }

   if(sw->aimtopslope <= sw->aimbottomslope)
      return false;

   return true;
}

//
// Place the puff/blood point 'back' units short of the intercept, on the aim slope.
//
static ATTR_FORCE_INLINE
void PA_SetHitPoint(shootWork_t *sw, fixed_t frac, fixed_t back, fixed_t slope)
{
   frac -= FixedDiv(back, sw->attackrange);
   sw->shootx = sw->shootdiv.x + FixedMul(sw->shootdiv.dx, frac);
   sw->shooty = sw->shootdiv.y + FixedMul(sw->shootdiv.dy, frac);
   sw->shootz += FixedMul(slope, FixedMul(frac, sw->attackrange));
}

//
// Handle shooting a thing.
//
static boolean PA_ShootThing(shootWork_t *sw, mobj_t *th, fixed_t interceptfrac)
{
   fixed_t dist;
   fixed_t thingaimtopslope, thingaimbottomslope;

   // check angles to see if the thing can be aimed at
   dist = FixedMul(sw->attackrange, interceptfrac);
   
   thingaimtopslope = FixedDiv(th->z + (th->height*FRACUNIT) - sw->shootz, dist);
   if(thingaimtopslope < sw->aimbottomslope)
      return true; // shot over the thing

   thingaimbottomslope = FixedDiv(th->z - sw->shootz, dist);
   if(thingaimbottomslope > sw->aimtopslope)
      return true; // shot under the thing

   // this thing can be hit!
   if(thingaimtopslope > sw->aimtopslope)
      thingaimtopslope = sw->aimtopslope;
   if(thingaimbottomslope < sw->aimbottomslope)
      thingaimbottomslope = sw->aimbottomslope;

   // shoot midway in the visible part of the thing
   sw->shootslope = (thingaimtopslope + thingaimbottomslope) / 2;
   sw->shootmobj  = th;

   // position a bit closer
   PA_SetHitPoint(sw, interceptfrac, 10*FRACUNIT, sw->shootslope);

   return false; // don't go any further
}

//
// Process an intercept
//

// Intercepts are kept sorted by frac as they are added, so there is no separate
// sort pass. Blocks are visited in trace order, so most adds arrive already
// in order and cost one compare.
static ATTR_FORCE_INLINE
void PA_AddIntercept(shootWork_t *sw, void *obj, fixed_t frac)
{
   intercept_t *a = sw->intercepts;
   int i = sw->interceptcount;

   if (i < MAXINTERCEPTS)
   {
      sw->interceptcount = i + 1;
      while (i > 0 && a[i - 1].frac > frac)
      {
         a[i] = a[i - 1];
         i--;
      }
      a[i].d.line = obj;
      a[i].frac = frac;
   }
}

static ATTR_FORCE_INLINE
boolean PA_DoIntercept(shootWork_t *sw, intercept_t *in)
{
   if(in->frac == 0)
      return true;

   if((uintptr_t)in->d.line - (uintptr_t)sw->lines <= sw->linespan)
      return PA_ShootLine(sw, in->d.line, in->frac);
   return PA_ShootThing(sw, in->d.mo, in->frac);
}

static void PA_CheckThing(shootWork_t *sw, mobj_t *thing)
{
   mapvertex_t tv1, tv2;
   fixed_t frac;
   int tx, ty, r, ry;

   if (thing == sw->shooter)
      return; // can't shoot self
   if (!(thing->flags & MF_SHOOTABLE))
      return; // corpse or something

   tx = thing->x >> FRACBITS;
   ty = thing->y >> FRACBITS;
   r  = thing->radius;
   ry = sw->shootdivpositive ? r : -r; // corner-to-corner diagonal follows the trace

   tv1.x = tx - r;
   tv1.y = ty + ry;
   tv2.x = tx + r;
   tv2.y = ty - ry;

   frac = PA_SightCrossLine(sw, &tv1, &tv2);
   if (frac >= 0 && frac < FRACUNIT)
      PA_AddIntercept(sw, thing, frac);
}

//
// Check the lines and things in one blockmap cell.
//
static void PA_CrossBlock(shootWork_t *sw, int blockx, int blocky)
{
   int16_t *list;
   int16_t ld;
   line_t *line;
   mobj_t *thing;
   fixed_t frac;
   VINT *lvalidcount = validcount + 1;
   VINT vc = validcount[0];
   int bnum;
   int thingx, thingy, thingx2, thingy2, thingwidth, thingheight, x, y;
   cacherow_t *rowcache;

   bnum = blocky * bmapwidth + blockx;
   list = blockmaplump + blockmaplump[4 + bnum];

   while (1)
   {
      ld = *list;
      list++;
#ifdef MARS
      __asm__ ("" : "+r" (list));
#endif
      if (__builtin_expect(ld == -1, 0))
         break;

      if (lvalidcount[ld] != vc)
      {
         lvalidcount[ld] = vc;

         line = &lines[ld];
         frac = PA_SightCrossLine(sw, &vertexes[line->v1], &vertexes[line->v2]);
         if (frac >= 0 && frac < FRACUNIT)
         {
            PA_AddIntercept(sw, line, frac);
            // A one-sided line at frac > 0 always stops the trace (see
            // PA_DoIntercept / PA_ShootLine), so nothing past it can matter.
            // Keep frac == wallfrac itself (hence +1) so tie ordering is unchanged.
            if (frac > 0 && line->sidenum[1] < 0 && frac + 1 < sw->fraclimit)
               sw->fraclimit = frac + 1;
         }
      }
   }

   thingwidth = bmapwidth;
   thingheight = bmapheight;

   if (blocklinksadjust)
   {
      blockx >>= 1;
      blocky >>= 1;
      thingwidth = (bmapwidth + 1) >> 1;
      thingheight = (bmapheight + 1) >> 1;
   }

   thingx = blockx - 1;
   thingy = blocky - 1;
   thingx2 = blockx + 1;
   thingy2 = blocky + 1;

   if (thingx < 0)
      thingx = 0;
   if (thingy < 0)
      thingy = 0;
   if (thingx2 >= thingwidth)
      thingx2 = thingwidth - 1;
   if (thingy2 >= thingheight)
      thingy2 = thingheight - 1;

   // Check adjacent thing blocks too, since an object's radius can overlap
   // the cell containing the trace without its center being in that cell.
   // Each row's visited x range grows contiguously as the trace advances.
   for (y = thingy; y <= thingy2; y++)
   {
      rowcache = &sw->cacherows[y & (ROW_CACHE_SIZE - 1)];
      if (rowcache->row != y)
      {
         rowcache->row = y;
         rowcache->minx = thingwidth;
         rowcache->maxx = -1;
      }

      for (x = thingx; x <= thingx2; x++)
      {
         if (x >= rowcache->minx && x <= rowcache->maxx)
            continue;

         for (thing = SPTR_TO_LPTR(blocklinks[y * thingwidth + x]);
              thing;
              thing = SPTR_TO_LPTR(thing->bnext))
            PA_CheckThing(sw, thing);
      }

      if (thingx < rowcache->minx)
         rowcache->minx = thingx;
      if (thingx2 > rowcache->maxx)
         rowcache->maxx = thingx2;
   }
}

//
// Called when a solid wall has pulled fraclimit in. Shrinks the remaining
// step counts so it stops one block past the block containing the wall hit.
// Every line or thing the trace crosses before the wall lies in a block at or
// before that one, and the extra block absorbs integer truncation.
//
static void PA_ClipToWall(shootWork_t *sw, int blockx, int blocky, int *nx, int *ny)
{
   fixed_t f = sw->fraclimit - 1;  // frac of the nearest wall
   int px, py, bx, by, n;

   px = sw->ssx1 + (((int)(sw->shootx2 - sw->ssx1) * f) >> FRACBITS);
   py = sw->ssy1 + (((int)(sw->shooty2 - sw->ssy1) * f) >> FRACBITS);

   bx = px - (bmaporgx >> FRACBITS);
   if (bx < 0)
      bx = 0;
   bx = (unsigned)bx >> (MAPBLOCKSHIFT - FRACBITS);

   by = py - (bmaporgy >> FRACBITS);
   if (by < 0)
      by = 0;
   by = (unsigned)by >> (MAPBLOCKSHIFT - FRACBITS);

   n = bx - blockx;
   if (n < 0)
      n = -n;
   n++;
   if (n < *nx)
      *nx = n;

   n = by - blocky;
   if (n < 0)
      n = -n;
   n++;
   if (n < *ny)
      *ny = n;
}

//
// Walk the blockmap cells along the trace. Visits corner-adjacent
// cells as well, so no line listed on a touched boundary is missed.
//
static void PA_CrossBlockmap(shootWork_t *sw)
{
   // Work in map units: bmaporgx/y are whole map units << FRACBITS, so
   // (unit - origin) >> 7 is the block and (unit - origin) & 127 the offset in it.
   int ox = bmaporgx >> FRACBITS;
   int oy = bmaporgy >> FRACBITS;
   int ux = sw->ssx1 - ox;
   int uy = sw->ssy1 - oy;
   int ex = sw->shootx2 - ox;
   int ey = sw->shooty2 - oy;
   unsigned x1, y1;
   int nx, ny, adx, ady, err, bstepx, blockx, blocky, endblockx, endblocky, ystep;
   fixed_t lastlimit = sw->fraclimit;

   if (ux < 0 || uy < 0)
      return;

   blockx = (unsigned)ux >> (MAPBLOCKSHIFT - FRACBITS);
   blocky = (unsigned)uy >> (MAPBLOCKSHIFT - FRACBITS);
   if (blockx >= bmapwidth || blocky >= bmapheight)
      return;

   if (ex < 0)
      ex = 0;
   if (ey < 0)
      ey = 0;

   endblockx = (unsigned)ex >> (MAPBLOCKSHIFT - FRACBITS);
   if (endblockx > bmapwidth)
      endblockx = bmapwidth;

   endblocky = (unsigned)ey >> (MAPBLOCKSHIFT - FRACBITS);
   if (endblocky > bmapheight)
      endblocky = bmapheight;

   nx = endblockx - blockx;
   ny = endblocky - blocky;

   x1 = ux & (MAPBLOCKUNITS - 1);
   y1 = uy & (MAPBLOCKUNITS - 1);

   adx = sw->shootx2 - sw->ssx1;
   if (adx >= 0)
   {
      bstepx = 1;
      x1 = MAPBLOCKUNITS - x1;
   }
   else
   {
      bstepx = -1;
      adx = -adx;
      nx = -nx;
   }

   ady = sw->shooty2 - sw->ssy1;
   if (ady >= 0)
   {
      ystep = 1;
      y1 = MAPBLOCKUNITS - y1;
   }
   else
   {
      ystep = -1;
      ady = -ady;
      ny = -ny;
   }

   err = (int)x1 * ady - (int)y1 * adx;
   adx *= MAPBLOCKUNITS;
   ady *= MAPBLOCKUNITS;

   while (1)
   {
      if (!PA_BlockInBlockmap(blockx, blocky))
         return;

      PA_CrossBlock(sw, blockx, blocky);

      // a solid wall was found: cut the walk short
      if (sw->fraclimit != lastlimit)
      {
         lastlimit = sw->fraclimit;
         PA_ClipToWall(sw, blockx, blocky, &nx, &ny);
      }

      if (!(nx | ny))
         return;

      if (ny == 0 || (nx != 0 && err < 0))
      {
         blockx += bstepx;
         err += ady;
         nx--;
      }
      else if (nx == 0 || err > 0)
      {
         blocky += ystep;
         err -= adx;
         ny--;
      }
      else
      {
         if (PA_BlockInBlockmap(blockx + bstepx, blocky))
            PA_CrossBlock(sw, blockx + bstepx, blocky);
         if (PA_BlockInBlockmap(blockx, blocky + ystep))
            PA_CrossBlock(sw, blockx, blocky + ystep);
         blockx += bstepx;
         blocky += ystep;
         err += ady - adx;
         nx--;
         ny--;
      }
   }
}

//
// Main function to trace a line attack.
//
void P_Shoot2(lineattack_t *la)
{
   mobj_t  *t1;
   angle_t  angle;
   fixed_t  tmp;
   fixed_t  ndx, ndy;
   shootWork_t sw;
   VINT     *lvalidcount;
   int       i;
   intercept_t intercepts[MAXINTERCEPTS];

   t1        = la->shooter;
   sw.shooter = la->shooter;
   sw.shootline = NULL;
   sw.shootmobj = NULL;
   angle     = la->attackangle >> ANGLETOFINESHIFT;

   sw.attackrange = la->attackrange;
   sw.fraclimit   = FRACUNIT;
   sw.shootdiv.x  = t1->x;
   sw.shootdiv.y  = t1->y;

   tmp            = t1->x + (la->attackrange >> FRACBITS) * finecosine(angle);
   sw.shootdiv.dx = tmp - sw.shootdiv.x;
   sw.shootx2     = tmp >> FRACBITS;

   tmp            = t1->y + (la->attackrange >> FRACBITS) * finesine(angle);
   sw.shootdiv.dy = tmp - sw.shootdiv.y;
   sw.shooty2     = tmp >> FRACBITS;

   sw.shootx      = sw.shootdiv.x;
   sw.shooty      = sw.shootdiv.y;
   sw.shootz      = t1->z + ((t1->height*FRACUNIT) >> 1) + 8*FRACUNIT;

   sw.shootslope  = 0;
   sw.shootdivpositive = (sw.shootdiv.dx ^ sw.shootdiv.dy) > 0;

   sw.ssx1 = sw.shootdiv.x >> FRACBITS;
   sw.ssy1 = sw.shootdiv.y >> FRACBITS;
   ndx = sw.shootx2 - sw.ssx1;
   ndy = sw.shooty2 - sw.ssy1;
   sw.sidek = -(ndy * sw.ssx1 - ndx * sw.ssy1);
   sw.sidec[0] = sw.sidec[2] = ndy;
   sw.sidec[1] = sw.sidec[3] = -ndx;

   sw.aimtopslope    = la->aimtopslope;
   sw.aimbottomslope = la->aimbottomslope;
   sw.aimmidslope = (la->aimtopslope + la->aimbottomslope) / 2;

   sw.intercepts = intercepts;
   sw.interceptcount = 0;
   for (i = 0; i < ROW_CACHE_SIZE; i++)
      sw.cacherows[i].row = -1;

   sw.lines = lines;
   sw.linespan = (uintptr_t)(lines + numlines - 1) - (uintptr_t)lines;

   lvalidcount = validcount;
   *lvalidcount = *lvalidcount + 1;

   // An early exit adds nothing, and sw still holds its initial values (no line,
   // no mobj, slope 0, trace origin), so the code below yields the same result
   // a dedicated failure path would.
   PA_CrossBlockmap(&sw);

   for (i = 0; i < sw.interceptcount; i++)
   {
      if (!PA_DoIntercept(&sw, &sw.intercepts[i]))
         break;
   }

   // no thing hit: aim the puff at the first line that blocked the middle of the trace
   if(!sw.shootmobj && sw.shootline)
      PA_SetHitPoint(&sw, sw.firstlinefrac, 4*FRACUNIT, sw.aimmidslope);

   la->shootline = sw.shootline;
   la->shootmobj = sw.shootmobj;
   la->shootslope = sw.shootslope;
   la->shootx = sw.shootx;
   la->shooty = sw.shooty;
   la->shootz = sw.shootz;
}

// EOF

