/*
  CALICO

  Actor movement and clipping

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

static boolean PIT_CheckThing(mobj_t* thing, pmovework_t *w) ATTR_DATA_CACHE_ALIGN;
static boolean PIT_CheckLine(line_t* ld, pmovework_t *w) ATTR_DATA_CACHE_ALIGN;
static boolean PIT_CheckPosition(pmovework_t *w) ATTR_DATA_CACHE_ALIGN;

static void PM_ApplySector(pmovework_t *w) ATTR_DATA_CACHE_ALIGN;
static boolean PM_TryMove(pmovework_t *tm, boolean checkposonly) ATTR_DATA_CACHE_ALIGN;

boolean P_CheckPosition (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y) ATTR_DATA_CACHE_ALIGN;
boolean P_CheckPosition2 (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y, subsector_t *ss) ATTR_DATA_CACHE_ALIGN;
boolean P_TryMove (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y) ATTR_DATA_CACHE_ALIGN;
boolean P_TryMove2 (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y, subsector_t *ss) ATTR_DATA_CACHE_ALIGN;

//
// Check a single mobj in one of the contacted blockmap cells.
//
boolean PIT_CheckThing(mobj_t *thing, pmovework_t *w)
{
   fixed_t blockdist;
   int     delta;
   mobj_t  *tmthing = w->tmthing;
   int     tmflags = tmthing->flags;

   if(!(thing->flags & (MF_SOLID|MF_SPECIAL|MF_SHOOTABLE)))
      return true;

   blockdist = (thing->radius + tmthing->radius)*FRACUNIT;
   
   delta = thing->x - w->tmx;
   if(delta < 0)
      delta = -delta;
   if(delta >= blockdist)
      return true; // didn't hit it

   delta = thing->y - w->tmy;
   if(delta < 0)
      delta = -delta;
   if(delta >= blockdist)
      return true; // didn't hit it

   if(thing == tmthing)
      return true; // don't clip against self

   // check for skulls slamming into things
   if(tmthing->flags & MF_SKULLFLY)
   {
	  w->hitthing = thing;
      return false; // stop moving
   }

   // missiles can hit other things
   if(tmthing->flags & MF_MISSILE)
   {
      if(tmthing->z > thing->z + (thing->height*FRACUNIT))
         return true; // went overhead
      if(tmthing->z + (tmthing->height*FRACUNIT) < thing->z)
         return true; // went underneath
      if(thing == tmthing->target) // don't hit originator
         return true;
      if((tmthing->target->type == thing->type) ||
	    (tmthing->target->type == MT_KNIGHT && thing->type == MT_BRUISER) ||
	    (tmthing->target->type == MT_BRUISER && thing->type == MT_KNIGHT)
      ) // don't hit same species as originator
      {
         if(thing->type != MT_PLAYER) // let players missile each other
            return false; // explode, but do no damage
      }
      if(!(thing->flags & MF_SHOOTABLE))
         return !(thing->flags & MF_SOLID); // didn't do any damage
	  w->hitthing = thing;
      return false; // don't traverse any more
   }

   // check for special pickup
   if((thing->flags & MF_SPECIAL) && (tmflags & MF_PICKUP))
   {
      P_TouchSpecialThing (thing,tmthing);
   }

   return !(thing->flags & MF_SOLID);
}

//
// Check if the thing intersects a linedef
//
static boolean P_BoxCrossLine(line_t *ld, fixed_t testbbox[4])
{
   fixed_t x1, x2;
   fixed_t lx, ly;
   fixed_t ldx, ldy;
   fixed_t dx1, dy1, dx2, dy2;
   boolean side1, side2;
   fixed_t ldbbox[4];

   P_LineBBox(ld, ldbbox);

   // entirely outside bounding box of line?
   if(testbbox[BOXRIGHT ] <= ldbbox[BOXLEFT  ] ||
      testbbox[BOXLEFT  ] >= ldbbox[BOXRIGHT ] ||
      testbbox[BOXTOP   ] <= ldbbox[BOXBOTTOM] ||
      testbbox[BOXBOTTOM] >= ldbbox[BOXTOP   ])
   {
      return false;
   }

   lx  = vertexes[ld->v1].x << FRACBITS;
   ly  = vertexes[ld->v1].y << FRACBITS;
   ldx = vertexes[ld->v2].x - vertexes[ld->v1].x;
   ldy = vertexes[ld->v2].y - vertexes[ld->v1].y;

   // Axis-aligned lines: the box straddles the line after 
   // the bbox test, so the side tests below reduce to these
   if (ldy == 0)
      return ldx < 0 || (ldx > 0 && testbbox[BOXTOP] - ly >= FRACUNIT);
   if (ldx == 0)
      return ldy > 0 || testbbox[BOXRIGHT] - lx >= FRACUNIT;

   if (( (ldx ^ ldy) & 0x80000000 ) == 0) /* positive */
   {
      x1 = testbbox[BOXLEFT ];
      x2 = testbbox[BOXRIGHT];
   }
   else
   {
      x1 = testbbox[BOXRIGHT];
      x2 = testbbox[BOXLEFT ];
   }

   dx1 = (x1 - lx) >> FRACBITS;
   dy1 = (testbbox[BOXTOP] - ly) >> FRACBITS;
   dx2 = (x2 - lx) >> FRACBITS;
   dy2 = (testbbox[BOXBOTTOM] - ly) >> FRACBITS;

   side1 = (ldy * dx1 < dy1 * ldx);
   side2 = (ldy * dx2 < dy2 * ldx);

   return (side1 != side2);
}

//
// Check a single linedef in a blockmap cell.
//
// Adjusts tmfloorz and tmceilingz as lines are contacted.
//
boolean PIT_CheckLine(line_t *ld, pmovework_t *w)
{
   fixed_t   opentop, openbottom, lowfloor;
   sector_t *front, *back;
   mobj_t   *tmthing = w->tmthing;

   if(!P_BoxCrossLine(ld, w->tmbbox))
	return true;

   // The moving thing's destination positoin will cross the given line.
   // If this should not be allowed, return false.
   if(ld->sidenum[1] < 0)
      return false; // one-sided line

   if(!(tmthing->flags & MF_MISSILE))
   {
      if(ld->flags & ML_BLOCKING)
         return false; // explicitly blocking everything
      if(tmthing->type != MT_PLAYER && (ld->flags & ML_BLOCKMONSTERS))
         return false; // block monsters only
   }

   front = LD_FRONTSECTOR(ld);
   back  = LD_BACKSECTOR(ld);

   if(front->ceilingheight < back->ceilingheight)
      opentop = front->ceilingheight;
   else
      opentop = back->ceilingheight;

   if(front->floorheight > back->floorheight)
   {
      openbottom = front->floorheight;
      lowfloor   = back->floorheight;
   }
   else
   {
      openbottom = back->floorheight;
      lowfloor   = front->floorheight;
   }

   // adjust floor/ceiling heights
   if(opentop < w->tmceilingz)
   {
      w->tmceilingz = opentop;
	  w->ceilingline = ld;
   }
   if(openbottom > w->tmfloorz)
      w->tmfloorz = openbottom;
   if(lowfloor < w->tmdropoffz)
      w->tmdropoffz = lowfloor;

   if (ld->special)
   {
       if (w->numspechit < MAXSPECIALCROSS)
        w->spechit[w->numspechit++] = ld;
   }
   return true;
}

//
// Fold the floor/ceiling of the destination subsector's sector into the
// heights gathered from the contacted lines. The subsector is looked up
// here, after the thing and line passes, so that blocked moves can skip
// the BSP walk. w->newsubsec may be preset by the caller to skip it too.
//
static void PM_ApplySector(pmovework_t *w)
{
   subsector_t *newsubsec = w->newsubsec;
   sector_t *newsec;
   fixed_t floorh, ceilh;

   if (!newsubsec)
   {
      newsubsec = R_PointInSubsector(w->tmx, w->tmy);
      w->newsubsec = newsubsec;
   }
   newsec = SSEC_SECTOR(newsubsec);

   floorh = newsec->floorheight;
   ceilh = newsec->ceilingheight;

   if (floorh > w->tmfloorz)
      w->tmfloorz = floorh;
   if (floorh < w->tmdropoffz)
      w->tmdropoffz = floorh;
   if (ceilh <= w->tmceilingz)
   {
      // no contacted line is lower than the sector ceiling
      w->tmceilingz = ceilh;
      w->ceilingline = NULL;
   }
}

//
// This is purely informative, nothing is modified (except things picked up)
//
boolean PIT_CheckPosition(pmovework_t *w)
{
   int xl, xh, yl, yh, bx, by;
   mobj_t *tmthing = w->tmthing;
   int tmflags = tmthing->flags;
   VINT *lvalidcount;

   w->tmbbox[BOXTOP   ] = w->tmy + (tmthing->radius*FRACUNIT);
   w->tmbbox[BOXBOTTOM] = w->tmy - (tmthing->radius*FRACUNIT);
   w->tmbbox[BOXRIGHT ] = w->tmx + (tmthing->radius*FRACUNIT);
   w->tmbbox[BOXLEFT  ] = w->tmx - (tmthing->radius*FRACUNIT);

   // Contacted lines step these closer together. The base floor/ceiling
   // from the subsector that contains the point is applied afterwards by
   // PM_ApplySector (min/max are order-independent).
   w->tmfloorz   = D_MININT;
   w->tmdropoffz = D_MAXINT;
   w->tmceilingz = D_MAXINT;

   w->numspechit = 0;
   w->hitthing = NULL;
   w->ceilingline = NULL;

   if(tmflags & MF_NOCLIP) // thing has no clipping?
      goto done;

   lvalidcount = validcount;
   *lvalidcount = *lvalidcount + 1;

   // Check things first, possibly picking things up.
   // The bounding box is extended by MAXRADIUS because mobj_ts are grouped
   // into mapblocks based on their origin point, and can overlap into adjacent
   // blocks by up to MAXRADIUS units.
   xl = w->tmbbox[BOXLEFT  ] - bmaporgx - MAXRADIUS;
   xh = w->tmbbox[BOXRIGHT ] - bmaporgx + MAXRADIUS;
   yl = w->tmbbox[BOXBOTTOM] - bmaporgy - MAXRADIUS;
   yh = w->tmbbox[BOXTOP   ] - bmaporgy + MAXRADIUS;

	if(xl < 0)
		xl = 0;
	if(yl < 0)
		yl = 0;
	if(yh < 0)
		goto done;
	if(xh < 0)
		goto done;

   xl = (unsigned)xl >> MAPBLOCKSHIFT;
   xh = (unsigned)xh >> MAPBLOCKSHIFT;
   yl = (unsigned)yl >> MAPBLOCKSHIFT;
   yh = (unsigned)yh >> MAPBLOCKSHIFT;

   if(xh >= bmapwidth)
      xh = bmapwidth - 1;
   if(yh >= bmapheight)
      yh = bmapheight - 1;

   if (blocklinksadjust)
   {
      xl >>= 1;
      xh >>= 1;
      yl >>= 1;
      yh >>= 1;
   }

   // check things
   for(bx = xl; bx <= xh; bx++)
   {
      for(by = yl; by <= yh; by++)
      {
         if(!P_BlockThingsIterator(bx, by, (blockthingsiter_t)PIT_CheckThing, w))
            goto blocked;
      }
   }

   // check lines
   xl = w->tmbbox[BOXLEFT  ] - bmaporgx;
   xh = w->tmbbox[BOXRIGHT ] - bmaporgx;
   yl = w->tmbbox[BOXBOTTOM] - bmaporgy;
   yh = w->tmbbox[BOXTOP   ] - bmaporgy;

   if(xl < 0)
      xl = 0;
   if(yl < 0)
      yl = 0;
	if(yh < 0)
		goto done;
	if(xh < 0)
		goto done;

   xl = (unsigned)xl >> MAPBLOCKSHIFT;
   xh = (unsigned)xh >> MAPBLOCKSHIFT;
   yl = (unsigned)yl >> MAPBLOCKSHIFT;
   yh = (unsigned)yh >> MAPBLOCKSHIFT;

   if(xh >= bmapwidth)
      xh = bmapwidth - 1;
   if(yh >= bmapheight)
      yh = bmapheight - 1;

   for(bx = xl; bx <= xh; bx++)
   {
      for(by = yl; by <= yh; by++)
      {
         if(!P_BlockLinesIterator(bx, by, (blocklinesiter_t)PIT_CheckLine, w))
            goto blocked;
      }
   }

done:
   PM_ApplySector(w);
   return true;

blocked:
   // A blocked move only needs the sector heights when the caller reads
   // them anyway (P_ThingHeightClip), or for the missile sky check on
   // ceilingline. Everyone else skips the BSP walk.
   if (w->checkposonly || ((tmflags & MF_MISSILE) && w->ceilingline))
      PM_ApplySector(w);
   return false;
}

//
// Attempt to move to a new position, crossing special lines unless MF_TELEPORT
// is set.
//
static boolean PM_TryMove(pmovework_t *w, boolean checkposonly)
{
   boolean trymove2; // result from PIT_CheckPosition
   mobj_t *tmthing = w->tmthing;

   w->checkposonly = checkposonly;
   trymove2 = PIT_CheckPosition(w);
   w->floatok = false;

   if(checkposonly)
      return trymove2;

   if(!trymove2)
      return false;

   if(!(tmthing->flags & MF_NOCLIP))
   {
      if(w->tmceilingz - w->tmfloorz < (tmthing->height*FRACUNIT))
         return false; // doesn't fit
      w->floatok = true;
      if(!(tmthing->flags & MF_TELEPORT) && w->tmceilingz - tmthing->z < (tmthing->height*FRACUNIT))
         return false; // mobj must lower itself to fit
      if(!(tmthing->flags & MF_TELEPORT) && w->tmfloorz - tmthing->z > 24*FRACUNIT)
         return false; // too big a step up
      if(!(tmthing->flags & (MF_DROPOFF|MF_FLOAT)) && w->tmfloorz - w->tmdropoffz > 24*FRACUNIT)
         return false; // don't stand over a dropoff
   }

   // the move is ok, so link the thing into its new position.
   P_UnsetThingPosition(tmthing);
   tmthing->floorz   = w->tmfloorz;
   tmthing->ceilingz = w->tmceilingz;
   tmthing->x        = w->tmx;
   tmthing->y        = w->tmy;
   P_SetThingPosition2(tmthing, w->newsubsec);

   return true;
}

void P_MoveCrossSpecials(mobj_t *tmthing, int numspechit, line_t **spechit, fixed_t oldx, fixed_t oldy)
{
    int i;

    if ((tmthing->flags&(MF_TELEPORT|MF_NOCLIP)) )
      return;

    for (i = 0; i < numspechit; i++)
    {
      line_t *ld = spechit[i];
      int side, oldside;
      // see if the line was crossed
      side = P_PointOnLineSide (tmthing->x, tmthing->y, ld);
      oldside = P_PointOnLineSide (oldx, oldy, ld);
      if (side != oldside)
         P_CrossSpecialLine(ld, tmthing);
    }
}


/*============================================================================= */

/*
===================
=
= P_TryMove
=
in:
tmthing		a mobj_t (can be valid or invalid)
tmx,tmy		a position to be checked (doesn't need relate to the mobj_t->x,y)

out:

newsubsec
floatok			if true, move would be ok if within tmfloorz - tmceilingz
floorz
ceilingz
tmdropoffz		the lowest point contacted (monsters won't move to a dropoff)

movething

==================
*/

//
// The *2 variants take the subsector containing (x, y) when the caller
// already knows it (e.g. the thing's current position), skipping the BSP
// walk. Pass NULL to look it up.
//
boolean P_CheckPosition2 (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y, subsector_t *ss)
{
   pmovework_t tm2;
   if (tm == NULL)
      tm = &tm2;
	tm->tmthing = thing;
	tm->tmx = x;
	tm->tmy = y;
	tm->newsubsec = ss;
	return PM_TryMove (tm, true);
}

boolean P_TryMove2 (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y, subsector_t *ss)
{
   pmovework_t tm2;
   if (tm == NULL)
      tm = &tm2;
	tm->tmthing = thing;
	tm->tmx = x;
	tm->tmy = y;
	tm->newsubsec = ss;
	return PM_TryMove (tm, false);
}

boolean P_CheckPosition (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y)
{
	return P_CheckPosition2 (tm, thing, x, y, NULL);
}

boolean P_TryMove (pmovework_t *tm, mobj_t *thing, fixed_t x, fixed_t y)
{
	return P_TryMove2 (tm, thing, x, y, NULL);
}

// EOF
