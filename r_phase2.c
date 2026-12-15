/*
  CALICO

  Renderer phase 2 - Wall prep
*/

#include "doomdef.h"
#include "r_local.h"
#include "mars.h"

// consecutive viswalls are often fragments of the same seg (long segs
// split in R_StoreWallRange, or segs cut into pieces by the solid seg
// clipper); everything that doesn't depend on the column range is then
// taken from the previous viswall. wc->seg doesn't survive R_WallLatePrep
// (it's unioned with v1i), so the caller keeps the last seg, with its
// distance and the sine and cosine of its view-relative angle, which
// aren't stored in the viswall, in *prev
typedef struct
{
    seg_t       *seg;
    fixed_t      vsin, vcos;    // sin(c), cos(c), c = viewangle - wall angle
    fixed_t      distance;
} wallprev_t;

static sector_t emptysector = { 0, 0, -2, -2, -2 };

static void R_WallEarlyPrep(viswall_t* segl, wallprev_t *prev) ATTR_DATA_CACHE_ALIGN;
static void R_WallDirection(int ex, int ey, fixed_t *pcos, fixed_t *psin) ATTR_DATA_CACHE_ALIGN;
static void R_WallLatePrep(viswall_t* wc, wallprev_t *prev) ATTR_DATA_CACHE_ALIGN;
// the empty asm fence in R_SegLoop helps gcc produce less silly SH2 assembler code
static void R_SegLoop(viswall_t* segl, unsigned short *restrict clipbounds) ATTR_DATA_CACHE_ALIGN;
void R_WallPrep(void) ATTR_DATA_CACHE_ALIGN __attribute__((noinline));

//
// Get distance to point in 3D projection
//

//
// Setup texture calculations for lines with upper and lower textures
//

//
// The unit vector (cos(w), sin(w)) of the direction (ex, ey), in map units.
//
static void R_WallDirection(int ex, int ey, fixed_t *pcos, fixed_t *psin)
{
    // axis-aligned walls are exact
    if (ey == 0)
    {
        *pcos = ex > 0 ? FRACUNIT : -FRACUNIT;
        *psin = 0;
        return;
    }
    if (ex == 0)
    {
        *pcos = 0;
        *psin = ey > 0 ? FRACUNIT : -FRACUNIT;
        return;
    }

    angle_t w = R_PointToAngle(0, 0, ex << FRACBITS, ey << FRACBITS) >> ANGLETOFINESHIFT;
    *pcos = finecosine(w);
    *psin = finesine(w);
}

static void R_WallEarlyPrep(viswall_t* segl, wallprev_t *prev)
{
   line_t    *li   = segl->li;
   const side_t    *si   = segl->si;
   const sector_t  *front_sector = segl->front_sector, *back_sector = segl->back_sector;
   fixed_t    f_floorheight, f_ceilingheight;
   fixed_t    b_floorheight, b_ceilingheight;
   int        f_lightlevel, b_lightlevel, lightshift;
   short      f_ceilingpic, b_ceilingpic;
   int        b_texturemid, t_texturemid, m_texturemid;
   short      skyhack;
   short      actionbits;
   int16_t    textureoffset;
   fixed_t    rowoffset;
   const short liflags = li->flags;

   textureoffset = si->textureoffset & 0xfff;
   textureoffset <<= 4; // sign extend
   textureoffset >>= 4; // sign extend
   // 12-bit row offset in 16.16; bits above 27 may differ from a real
   // sign extension, but they are dropped by HEIGHT16()
   rowoffset = ((si->textureoffset & 0xf000) << 12) | ((unsigned)si->rowoffset << 16);

   if (prev->seg == segl->seg) {
    const viswall_t *prevsegl = segl-1;

    segl->picnums          = prevsegl->picnums;
    segl->floorheight      = prevsegl->floorheight;
    segl->floornewheight   = prevsegl->floornewheight;
    segl->ceilingheight    = prevsegl->ceilingheight;
    segl->ceilingnewheight = prevsegl->ceilingnewheight;
    segl->t_topheight      = prevsegl->t_topheight;
    segl->t_texturenum     = prevsegl->t_texturenum;
    segl->t_bottomheight   = prevsegl->t_bottomheight;
    segl->t_texturemid     = prevsegl->t_texturemid;
    segl->m_texturenum     = prevsegl->m_texturenum;
    segl->m_texturemid     = prevsegl->m_texturemid;
    segl->b_texturenum     = prevsegl->b_texturenum;
    segl->b_topheight      = prevsegl->b_topheight;
    segl->b_bottomheight   = prevsegl->b_bottomheight;
    segl->b_texturemid     = prevsegl->b_texturemid;
    segl->actionbits       = prevsegl->actionbits & ~AC_DRAWN;
    segl->seglightlevel    = prevsegl->seglightlevel;
    return;
   }

   f_ceilingpic    = *(int8_t *)&front_sector->ceilingpic == -1 ? -1 : front_sector->ceilingpic;
   f_lightlevel    = front_sector->lightlevel;
   f_floorheight   = front_sector->floorheight   - vd->viewz;
   f_ceilingheight = front_sector->ceilingheight - vd->viewz;

   segl->picnums = 0; // VRAM hack
   segl->floorpicnum   = flattranslation[front_sector->floorpic];
   if (f_ceilingpic != -1)
   {
         segl->ceilingpicnum = flattranslation[f_ceilingpic];
   }
   else
   {
         segl->ceilingpicnum = -1;
   }
   segl->m_texturenum = -1;

   if (!back_sector)
      back_sector = &emptysector;

   b_ceilingpic    = *(int8_t *)&back_sector->ceilingpic == -1 ? -1 : back_sector->ceilingpic;
   b_lightlevel    = back_sector->lightlevel;
   b_floorheight   = back_sector->floorheight   - vd->viewz;
   b_ceilingheight = back_sector->ceilingheight - vd->viewz;

   li->flags |= ML_MAPPED; // mark as seen

   t_texturemid = b_texturemid = m_texturemid = 0;
   actionbits = 0;

   // deal with sky ceilings (also missing in 3DO)
   if(f_ceilingpic == -1 && b_ceilingpic == -1)
      skyhack = true;
   else 
      skyhack = false;

   // add floors and ceilings if the wall needs them
   if(f_floorheight < 0 &&                                // is the camera above the floor?
      (front_sector->floorpic != back_sector->floorpic || // floor texture changes across line?
         f_floorheight   != b_floorheight                || // height changes across line?
         f_lightlevel    != b_lightlevel                 || // light level changes across line?
         b_ceilingheight == b_floorheight))                 // backsector is closed?
   {
      actionbits |= (AC_ADDFLOOR|AC_NEWFLOOR);
   }
   segl->floorheight = segl->floornewheight = HEIGHT16(f_floorheight);

   if(!skyhack                                         && // not a sky hack wall
      (f_ceilingheight > 0 || f_ceilingpic == -1)      && // ceiling below camera, or sky
      (f_ceilingpic    != b_ceilingpic                 || // ceiling texture changes across line?
         f_ceilingheight != b_ceilingheight              || // height changes across line?              
         f_lightlevel    != b_lightlevel                 || // light level changes across line?
         b_ceilingheight == b_floorheight))                 // backsector is closed?
   {
      if(f_ceilingpic == -1)
         actionbits |= (AC_ADDSKY|AC_NEWCEILING);
      else
         actionbits |= (AC_ADDCEILING|AC_NEWCEILING);
   }
   segl->ceilingheight = segl->ceilingnewheight = HEIGHT16(f_ceilingheight);

   segl->t_topheight = HEIGHT16(f_ceilingheight); // top of texturemap

   if (!(li->sidenum[1] >= 0))
   {
      // single-sided line
      if (si->midtexture > 0)
      {
         segl->t_texturenum = texturetranslation[si->midtexture];

         // handle unpegging (bottom of texture at bottom, or top of texture at top)
         if(liflags & ML_DONTPEGBOTTOM)
            t_texturemid = f_floorheight + (textures[segl->t_texturenum].height << FRACBITS);
         else
            t_texturemid = f_ceilingheight;

         t_texturemid += rowoffset;                               // add in sidedef texture offset
         segl->t_bottomheight = HEIGHT16(f_floorheight); // set bottom height
         actionbits |= (AC_SOLIDSIL|AC_TOPTEXTURE);                   // solid line; draw middle texture only
      }
   }
   else
   {
      // two-sided line
      if (si->midtexture > 0)
      {
         segl->m_texturenum = texturetranslation[si->midtexture];
         if(liflags & ML_DONTPEGBOTTOM)
         {
            if(f_floorheight > b_floorheight)
               m_texturemid = f_floorheight;
            else
               m_texturemid = b_floorheight;
            m_texturemid += (textures[segl->m_texturenum].height << FRACBITS);
         }
         else
         {
            if(b_ceilingheight > f_ceilingheight)
               m_texturemid = f_ceilingheight;
            else
               m_texturemid = b_ceilingheight;
         }
         m_texturemid += rowoffset; // add in sidedef texture offset
         actionbits |= AC_MIDTEXTURE; // set bottom and top masks
      }

      // is bottom texture visible?
      if(b_floorheight > f_floorheight)
      {
         if (si->bottomtexture > 0)
         {
            segl->b_texturenum = texturetranslation[si->bottomtexture];
            if(liflags & ML_DONTPEGBOTTOM)
               b_texturemid = f_ceilingheight;
            else
               b_texturemid = b_floorheight;

            b_texturemid += rowoffset; // add in sidedef texture offset

            segl->b_topheight = segl->floornewheight = HEIGHT16(b_floorheight);
            segl->b_bottomheight = HEIGHT16(f_floorheight);
            actionbits |= (AC_BOTTOMTEXTURE|AC_NEWFLOOR); // generate bottom wall and floor
         }
      }

      // is top texture visible?
      if(b_ceilingheight < f_ceilingheight && !skyhack)
      {
         if (si->toptexture > 0)
         {
            segl->t_texturenum = texturetranslation[si->toptexture];
            if(liflags & ML_DONTPEGTOP)
               t_texturemid = f_ceilingheight;
            else
               t_texturemid = b_ceilingheight + (textures[segl->t_texturenum].height << FRACBITS);

            t_texturemid += rowoffset; // add in sidedef texture offset

            segl->t_bottomheight = segl->ceilingnewheight = HEIGHT16(b_ceilingheight);
            actionbits |= (AC_NEWCEILING|AC_TOPTEXTURE); // draw top texture and ceiling
         }
      }

      // check if this wall is solid, for sprite clipping
      if(b_floorheight >= f_ceilingheight || b_ceilingheight <= f_floorheight)
         actionbits |= AC_SOLIDSIL;
      else
      {
         if((b_floorheight >= 0 && b_floorheight > f_floorheight) ||
            (f_floorheight < 0 && f_floorheight > b_floorheight))
         {
            actionbits |= AC_BOTTOMSIL; // set bottom mask
         }

         if(!skyhack)
         {
            if((b_ceilingheight <= 0 && b_ceilingheight < f_ceilingheight) ||
               (f_ceilingheight >  0 && b_ceilingheight > f_ceilingheight))
            {
               actionbits |= AC_TOPSIL; // set top mask
            }
         }
      }
   }

   if (vertexes[li->v1].y == vertexes[li->v2].y)
      lightshift = -8;
   else if (vertexes[li->v1].x == vertexes[li->v2].x)
      lightshift = 8;
   else
      lightshift = 0;

   if ((actionbits & AC_SOLIDSIL) && !skyhack)
      actionbits |= AC_SOLIDCLIP;

   // save local data to the viswall structure
   segl->actionbits    = actionbits;
   segl->t_texturemid  = HEIGHT16(t_texturemid);
   segl->b_texturemid  = HEIGHT16(b_texturemid);
   segl->m_texturemid  = HEIGHT16(m_texturemid);
   segl->seglightlevel = (lightshift << 8) | f_lightlevel;
   segl->uoffset       = textureoffset;
}

static void R_WallLatePrep(viswall_t* wc, wallprev_t *prev)
{
    seg_t       *seg = wc->seg;
    fixed_t      scalefrac, scale2;
    fixed_t      invdist;
    fixed_t      vsin, vcos;
    fixed_t      scalestep;
    fixed_t      rw_distance, offset;
    fixed_t      cosw = 0, sinw = 0;
    const mapvertex_t *sv = NULL;
    const mapvertex_t *verts = vertexes;
    const boolean newseg = seg != prev->seg;

    if (newseg)
    {
        fixed_t      rw_offset, dx, dy;
        int          nv1 = SEG_UNPACK_V1(seg);
        int          nv2 = SEG_UNPACK_V2(seg);
        const line_t *ldef = &lines[SEG_UNPACK_LINEDEF(seg)];
        const mapvertex_t *lv1 = &verts[ldef->v1], *lv2 = &verts[ldef->v2];

        R_WallDirection(lv2->x - lv1->x, lv2->y - lv1->y, &cosw, &sinw);
        sv = lv1;

        if (SEG_UNPACK_SIDE(seg))
        {
            // the back side's segs run the other way, from the linedef's v2
            cosw = -cosw, sinw = -sinw;
            sv = lv2;
        }

        // project the view->v1 vector onto the wall normal (distance) and
        // the wall direction (texture offset); axis-aligned walls are exact
        dx = (verts[nv1].x << FRACBITS) - vd->viewx;
        dy = (verts[nv1].y << FRACBITS) - vd->viewy;
        if (cosw == 0)
        {
            rw_distance = D_abs(dx);
            rw_offset = sinw > 0 ? -dy : dy;
        }
        else if (sinw == 0)
        {
            rw_distance = D_abs(dy);
            rw_offset = cosw > 0 ? -dx : dx;
        }
        else
        {
            fixed_t sinn = cosw;    // sin(w + 90)
            fixed_t cosn = -sinw;   // cos(w + 90)
            rw_distance = FixedMul(dx, cosn) + FixedMul(dy, sinn);
            if (rw_distance < 0)
                rw_distance = 0;
            rw_offset = FixedMul(dy, cosn) - FixedMul(dx, sinn);
        }

        // c = viewangle - w (was viewangle + 90 - normalangle)
        vsin = FixedMul(vd->viewsin, cosw) - FixedMul(vd->viewcos, sinw);
        vcos = FixedMul(vd->viewcos, cosw) + FixedMul(vd->viewsin, sinw);

        prev->seg = seg;
        prev->vsin = vsin;
        prev->vcos = vcos;
        prev->distance = rw_distance;
        offset = ((fixed_t)wc->uoffset << FRACBITS) + rw_offset;
        // this overwrites wc->seg (union with v1i), which isn't needed past here
        wc->v2i = *(int32_t *)&verts[nv2];
        wc->v1i = *(int32_t *)&verts[nv1];
    }
    else
    {
        // same seg as the previous viswall
        const viswall_t *prevwc = wc - 1;
        rw_distance = prev->distance;
        vsin = prev->vsin;
        vcos = prev->vcos;
        offset = prevwc->uoffset;
        // this overwrites wc->seg (union with v1i), which isn't needed past here
        wc->v2i = prevwc->v2i;
        wc->v1i = prevwc->v1i;
    }

#ifdef MARS
    // invdist = FixedDiv(stretchX, rw_distance), started on the divider here
    // and collected after the sine lookups, which don't depend on it and
    // hide most of its 39-cycle latency. Nothing in between may use the divider.
    SH2_DIVU_DVSR = rw_distance;           // set 32-bit divisor
    SH2_DIVU_DVDNTH = stretchX>>FRACBITS;  // high long of 64-bit dividend
    SH2_DIVU_DVDNTL = stretchX<<FRACBITS;  // low long, starts the divide
#endif

    // Texture column = uoffset + u(x) * iscale(x), iscale(x) = 1 / scale(x)
    // On a flat wall, texture column / z is linear in screen x, like 1/z,
    // so u(x) = (column - uoffset) * scale(x) is linear too

    // With c = viewangle - wall angle (sin(c), cos(c) = vsin, vcos) and 
    //   a(x) = the angle of column x from the view direction, the old texture 
    // column was uoffset + rw_distance * cot(c + a) and
    //   scale(x) = invdist * sin(c + a) / cos(a). Dividing one by the other,
    // rw_distance cancels and
    //   u(x) = stretchX * cos(c + a) / cos(a) = stretchX * (cos(c) - sin(c) * tan(a))
    // With tan(a(x)) = (centerX - x) / centerX and stretchX = stretch * centerX:
    //   u(x) = stretchX * cos(c) + (x - centerX) * stretch * sin(c)

    // uzstep is the per-column step, uzstart is u at x = start
    wc->uzstep = FixedMul(stretch, vsin);
    wc->uzstart = (wc->start - centerX) * wc->uzstep + FixedMul(stretchX, vcos);

    if (newseg)
    {
        const mapvertex_t *v1 = &verts[SEG_UNPACK_V1(seg)];
        // the dot product with the line's direction, which is normalized, gives 
        // the length of the segment:
        // dot(seg,dir) = length(seg) * length(dir) * cos(0) = length(seg)
        offset += (unsigned)(v1->x - sv->x) * (unsigned)cosw + (unsigned)(v1->y - sv->y) * (unsigned)sinw;
    }
    wc->uoffset = offset;

    wc->clipbounds = NULL;

    const int start = wc->start;
    const int stop = wc->stop;
    const int width = stop - start + 1;
    if (!(wc->actionbits & AC_SOLIDCLIP) || (wc->actionbits & AC_MIDTEXTURE))
    {
        if (wc->actionbits & (AC_NEWFLOOR | AC_NEWCEILING | AC_TOPSIL | AC_BOTTOMSIL | AC_MIDTEXTURE))
        {
            wc->clipbounds = vd->lastsegclip - start;
            vd->lastsegclip += width;
        }
        if (wc->actionbits & AC_MIDTEXTURE)
        {
            // lighting + column
            //D_memset(vd->lastsegclip, 255, sizeof(*vd->lastsegclip)*width);
            vd->lastsegclip += width;
        }
    }

#ifdef MARS
    invdist = SH2_DIVU_DVDNTL;             // get 32-bit quotient (stalls if not done)
#else
    invdist = FixedDiv(stretchX, rw_distance);
#endif

    // the divide saturates when rw_distance is ~0 (standing on the line);
    // clamp so the scale (up to ~1.42 * invdist) can't overflow
    if ((unsigned)invdist > 0x50000000)
        invdist = 0x50000000;

    // scale(x) = stretchX * sin(c + a(x)) / (rw_distance * cos(a(x)))
    //          = invdist * (sin(c) + cos(c) * tan(a(x))),
    // with tan(a(x)) = (centerX - x) / centerX, which is linear in x:
    //   scalestep = -invdist * cos(c) / centerX
    //   scale(x) = invdist * sin(c) + (x - centerX) * scalestep
    // |tan(a(x))| <= 1, so (x - centerX) * scalestep can't overflow
#ifdef MARS
    scalestep = -(int32_t)(((int64_t)FixedMul(invdist, vcos) * vd->rcpcenterx) >> 32);
#else
    scalestep = -IDiv(FixedMul(invdist, vcos), centerX);
#endif
    scalefrac = FixedMul(invdist, vsin) + (wc->start - centerX) * scalestep;
    scale2 = scalefrac + (wc->stop - wc->start) * scalestep;

    wc->scalefrac = scalefrac;
    wc->scalestep = scalestep;
    wc->scale2 = scale2;
}

//
// Main seg clipping loop
//
#define COL(p) (*(unsigned short *)((char *)(p) + x))

static void R_SegLoop(viswall_t* segl, unsigned short * restrict clipbounds)
{
    int actionbits = segl->actionbits;

    fixed_t scalefrac = segl->scalefrac;
    const fixed_t scalestep = segl->scalestep;

    int start = segl->start;
    const int stop = segl->stop;
    // byte offset of column x, so GCC keeps a single induction variable
    unsigned x = (unsigned)start << 1;
    const unsigned stopx = (unsigned)stop << 1;

    fixed_t ceilingheight = FROMHEIGHT16(segl->ceilingheight);

    unsigned short * restrict flooropen = (actionbits & AC_ADDFLOOR) ? vd->visplanes[0].open : NULL;
    unsigned short * restrict ceilopen = (actionbits & AC_ADDCEILING) ? vd->visplanes[0].open : NULL;

    fixed_t floorheight = FROMHEIGHT16(segl->floorheight);
    fixed_t floornewheight = FROMHEIGHT16(segl->floornewheight);
    fixed_t ceilingnewheight = FROMHEIGHT16(segl->ceilingnewheight);

    unsigned short * restrict newclipbounds = (actionbits & AC_SOLIDCLIP) ? NULL : segl->clipbounds;

    // which halves of clipbounds take the new values
    int newclip = ((actionbits & AC_NEWFLOOR) ? 0x00ff : 0) | ((actionbits & AC_NEWCEILING) ? 0xff00 : 0);

#ifdef MARS
    // keep these out of GCC's value tracking; yields a tighter loop than volatile
    __asm volatile ("" : "+r" (newclip), "+r" (ceilingheight), "+r" (floorheight),
                         "+r" (floornewheight), "+r" (ceilingnewheight));
#endif

    const int cy = centerY;
    const int vh = viewportHeight;

    // AC_ADDFLOOR/AC_ADDCEILING always come with AC_NEWFLOOR/AC_NEWCEILING,
    // which allocate segl->clipbounds in R_WallLatePrep
    if (!newclipbounds && !flooropen && !ceilopen)
        return;

    do {
        fixed_t floorclipx, ceilingclipx;
        fixed_t low, high, top, bottom;
        fixed_t scale2;

        scale2 = scalefrac;
        scalefrac += scalestep;
#ifdef MARS
        // keep GCC from turning the FixedMul()s below into 64-bit running sums
        // (strength reduction), which the SH-2 has to keep on the stack
        __asm volatile ("" : "+r" (scale2));
#endif

        //
        // get ceilingclipx and floorclipx from clipbounds
        //
        ceilingclipx = COL(clipbounds);
        floorclipx = ceilingclipx & 0x00ff;
        ceilingclipx = ((unsigned)ceilingclipx & 0xff00) >> 8;

        if (newclipbounds)
        {
            //
            // calc high and low
            //
            low = FixedMul(scale2, floornewheight)>>FRACBITS;
            low = cy - low;
            if (low < 0)
                low = 0;
            else if (low > floorclipx)
                low = floorclipx;

            high = FixedMul(scale2, ceilingnewheight)>>FRACBITS;
            high = cy - high;
            if (high > vh)
                high = vh;
            else if (high < ceilingclipx)
                high = ceilingclipx;

            // rewrite clipbounds; the seg keeps the merged values, so
            // that R_SegCommands can copy them back as whole words
            COL(newclipbounds) = COL(clipbounds) ^= (COL(clipbounds) ^ ((high << 8) + low)) & newclip;
        }

        //
        // floor
        //
        if (flooropen)
        {
            top = FixedMul(scale2, floorheight)>>FRACBITS;
            top = cy - top;
            if (top < ceilingclipx)
                top = ceilingclipx;
            bottom = floorclipx;

            if (top < bottom)
            {
                if (!MARKEDOPEN(COL(flooropen)))
                {
                    const int floorandlight = ((segl->seglightlevel & 0xff) << 16) | segl->floorpicnum;
                    visplane_t *floor = R_FindPlane(floorheight, floorandlight, x >> 1, stop);
                    flooropen = floor->open;
                }
                COL(flooropen) = (top << 8) + (bottom-1);
            }
        }

        //
        // ceiling
        //
        if (ceilopen)
        {
            top = ceilingclipx;
            bottom = FixedMul(scale2, ceilingheight)>>FRACBITS;
            bottom = cy - bottom;
            if (bottom > floorclipx)
                bottom = floorclipx;

            if (top < bottom)
            {
                if (!MARKEDOPEN(COL(ceilopen)))
                {
                    const int ceilandlight = ((segl->seglightlevel & 0xff) << 16) | segl->ceilingpicnum;
                    visplane_t *ceiling = R_FindPlane(ceilingheight, ceilandlight, x >> 1, stop);
                    ceilopen = ceiling->open;
                }
                COL(ceilopen) = (top << 8) + (bottom-1);
            }
        }
    } while ((x += 2) <= stopx);
}

#ifdef MARS

void Mars_Sec_R_WallPrep(void)
{
    int i;
    uint16_t *vp0open;
    viswall_t *segl;
    viswall_t *first, *last, *verylast;
    uint32_t clipbounds_[SCREENWIDTH/2+1];
    __attribute__((aligned(16)))
		visplane_t *visplanes_hash_[NUM_VISPLANES_BUCKETS];
    uint16_t *clipbounds = (uint16_t *)clipbounds_;
    wallprev_t prev = { NULL, 0, 0, 0 };
    volatile uint8_t *addedsegs = (volatile uint8_t *)&MARS_SYS_COMM6;
    volatile uint8_t *readysegs = addedsegs + 1;

    // clear visplane 0
    vp0open = vd->visplanes[0].open - 1;
    for (i = 0; i < SCREENWIDTH+2; i++)
        vp0open[i] = 0;

    vd->visplanes_hash = visplanes_hash_;
    for (i = 0; i < NUM_VISPLANES_BUCKETS; i++)
        vd->visplanes_hash[i] = NULL;

    R_InitClipBounds(clipbounds_);

    first = last = vd->viswalls;
    verylast = NULL;

    I_SetBankPage(segspage);

    for (segl = first; segl != verylast; )
    {
        int8_t nextsegs = *addedsegs;

        // check if master CPU finished exec'ing R_BSP()
        if (nextsegs == -2)
        {
            Mars_ClearCacheLine(&vd->lastwallcmd);
            verylast = vd->lastwallcmd;
            last = verylast;
        }
        else
        {
            last = first + (uint8_t)nextsegs;
        }

        for (; segl < last; segl++)
        {
            R_WallEarlyPrep(segl, &prev);

            R_WallLatePrep(segl, &prev);

            R_SegLoop(segl, clipbounds);

            *readysegs = *readysegs + 1;
        }

        SH2_Delay64();
    }
}

#else

void R_WallPrep(void)
{
    viswall_t* segl;
    unsigned clipbounds_[SCREENWIDTH/2+1];
    unsigned short *clipbounds = (unsigned short *)clipbounds_;
    wallprev_t prev = { NULL, 0, 0, 0 };

    R_InitClipBounds(clipbounds_);
    for (segl = vd->viswalls; segl != vd->lastwallcmd; segl++)
    {
        R_WallEarlyPrep(segl, &prev);

        R_WallLatePrep(segl, &prev);

        R_SegLoop(segl, clipbounds);
    }
}

#endif

// EOF

