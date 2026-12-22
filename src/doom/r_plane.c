//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 2005-2014 Simon Howard
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	Here is a core component: drawing the floors and ceilings,
//	 while maintaining a per column clipping list only.
//	Moreover, the sky areas have to be determined.
//


#include <stdio.h>
#include <stdlib.h>

#include "i_system.h"
#include "z_zone.h"
#include "w_wad.h"

#include "doomdef.h"
#include "doomstat.h"

#include "r_local.h"
#include "r_sky.h"



planefunction_t		floorfunc;
planefunction_t		ceilingfunc;

//
// opening
//

// Here comes the obnoxious "visplane".
#define MAXVISPLANES	128
visplane_t		visplanes[MAXVISPLANES];
#ifdef __PSP__
// Without vanilla's limit: a level that needs more than MAXVISPLANES gets
// them in blocks of PLANE_BLOCK (62 KB) from the zone, where they stay until
// the level ends. When there are no more, planes go to noplane, which is
// never drawn, instead of stopping the game.
#define PLANE_BLOCK     32
#define MAXPLANES       2048
#define PLANE_HASH      128

static visplane_t       *planes[MAXPLANES];     // in the order of creation
static int              planes_used, planes_there;
static visplane_t       *plane_hash[PLANE_HASH];
static visplane_t       noplane;
static boolean          planes_full;
#else
visplane_t*		lastvisplane;
#endif
visplane_t*		floorplane;
visplane_t*		ceilingplane;

// ?
#define MAXOPENINGS	MAXRENDERWIDTH*64
short			openings[MAXOPENINGS];
short*			lastopening;
#ifdef __PSP__
// More of these too: a wall's clip values are together, but the next wall's
// can be in another block.
#define OPENING_BLOCKS  32
static short            *opening_blocks[OPENING_BLOCKS];
static int              opening_block;          // 0: openings itself
static short            *openings_end;
static boolean          openings_full;
#endif


//
// Clip values are the solid pixel bounding the range.
//  floorclip starts out SCREENHEIGHT
//  ceilingclip starts out -1
//
short			floorclip[MAXRENDERWIDTH];
short			ceilingclip[MAXRENDERWIDTH];

//
// spanstart holds the start of a plane span
// initialized to 0 at start
//
int			spanstart[MAXRENDERHEIGHT];
int			spanstop[MAXRENDERHEIGHT];

//
// texture mapping
//
lighttable_t**		planezlight;
fixed_t			planeheight;

fixed_t			yslope[MAXRENDERHEIGHT];
fixed_t			distscale[MAXRENDERWIDTH];
fixed_t			basexscale;
fixed_t			baseyscale;

fixed_t			cachedheight[MAXRENDERHEIGHT];
fixed_t			cacheddistance[MAXRENDERHEIGHT];
fixed_t			cachedxstep[MAXRENDERHEIGHT];
fixed_t			cachedystep[MAXRENDERHEIGHT];



//
// R_InitPlanes
// Only at game startup.
//
void R_InitPlanes (void)
{
  // Doh!
}


//
// R_MapPlane
//
// Uses global vars:
//  planeheight
//  ds_source
//  basexscale
//  baseyscale
//  viewx
//  viewy
//
// BASIC PRIMITIVE
//
void
R_MapPlane
( int		y,
  int		x1,
  int		x2 )
{
    angle_t	angle;
    fixed_t	distance;
    fixed_t	length;
    unsigned	index;
	
#ifdef RANGECHECK
    if (x2 < x1
     || x1 < 0
     || x2 >= viewwidth
     || y > viewheight)
    {
	I_Error ("R_MapPlane: %i, %i at %i",x1,x2,y);
    }
#endif

    if (planeheight != cachedheight[y])
    {
	cachedheight[y] = planeheight;
	distance = cacheddistance[y] = FixedMul (planeheight, yslope[y]);
	ds_xstep = cachedxstep[y] = FixedMul (distance,basexscale);
	ds_ystep = cachedystep[y] = FixedMul (distance,baseyscale);
    }
    else
    {
	distance = cacheddistance[y];
	ds_xstep = cachedxstep[y];
	ds_ystep = cachedystep[y];
    }
	
    length = FixedMul (distance,distscale[x1]);
    angle = (viewangle + xtoviewangle[x1])>>ANGLETOFINESHIFT;
    ds_xfrac = viewx + FixedMul(finecosine[angle], length);
    ds_yfrac = -viewy - FixedMul(finesine[angle], length);

    if (fixedcolormap)
	ds_colormap = fixedcolormap;
    else
    {
	index = distance >> LIGHTZSHIFT;
	
	if (index >= MAXLIGHTZ )
	    index = MAXLIGHTZ-1;

	ds_colormap = planezlight[index];
    }
	
    ds_y = y;
    ds_x1 = x1;
    ds_x2 = x2;

    // high or low detail
    spanfunc ();	
}


//
// R_ClearPlanes
// At begining of frame.
//
void R_ClearPlanes (void)
{
    int		i;
    angle_t	angle;
    
    // opening / clipping determination
    for (i=0 ; i<viewwidth ; i++)
    {
	floorclip[i] = viewheight;
	ceilingclip[i] = -1;
    }

#ifdef __PSP__
    if (planes_there == 0)
    {
	for (i = 0; i < MAXVISPLANES; i++)
	    planes[i] = &visplanes[i];
	planes_there = MAXVISPLANES;
    }
    planes_used = 0;
    memset (plane_hash, 0, sizeof(plane_hash));
    opening_block = 0;
    openings_end = openings + MAXOPENINGS;
#else
    lastvisplane = visplanes;
#endif
    lastopening = openings;
    
    // texture calculation
    memset (cachedheight, 0, sizeof(cachedheight));

    // left to right mapping
    angle = (viewangle-ANG90)>>ANGLETOFINESHIFT;
	
    // scale will be unit scale at SCREENWIDTH/2 distance
#ifdef __PSP__
    // Per-pixel step uses the horizontal focal length, which is centerxfrac
    // in vanilla but not in native widescreen.
    basexscale = FixedDiv (finecosine[angle],projection);
    baseyscale = -FixedDiv (finesine[angle],projection);
#else
    basexscale = FixedDiv (finecosine[angle],centerxfrac);
    baseyscale = -FixedDiv (finesine[angle],centerxfrac);
#endif
}




#ifdef __PSP__
void R_PSPResetPlanes (void)
{
    planes_there = 0;
    planes_full = false;
    memset (opening_blocks, 0, sizeof(opening_blocks));
    openings_full = false;
}

static visplane_t *NewPlane (fixed_t height, int picnum, int lightlevel)
{
    visplane_t *pl;

    if (planes_used == planes_there)
    {
	visplane_t *block = NULL;
	int i;

	if (!planes_full && planes_there + PLANE_BLOCK <= MAXPLANES)
	    block = Z_TryMalloc (PLANE_BLOCK * sizeof(*block), PU_LEVEL);
	if (block == NULL)
	{
	    // (Not tried again in this level: it would empty the cache.)
	    planes_full = true;
	    return &noplane;
	}
	// Zeroed as the static ones: R_DrawPlanes also reads the bottom of the
	// columns beside a plane.
	memset (block, 0, PLANE_BLOCK * sizeof(*block));
	for (i = 0; i < PLANE_BLOCK; i++)
	    planes[planes_there++] = &block[i];
    }

    pl = planes[planes_used++];
    pl->height = height;
    pl->picnum = picnum;
    pl->lightlevel = lightlevel;
    pl->next = NULL;
    memset (pl->top, 0xff, sizeof(pl->top));

    return pl;
}

boolean R_ReserveOpenings (int count)
{
    if (openings_end - lastopening >= count)
	return true;

    if (opening_block + 1 >= OPENING_BLOCKS)
	return false;
    if (opening_blocks[opening_block + 1] == NULL)
    {
	if (!openings_full)
	    opening_blocks[opening_block + 1] =
		Z_TryMalloc (MAXOPENINGS * sizeof(short), PU_LEVEL);
	if (opening_blocks[opening_block + 1] == NULL)
	{
	    openings_full = true;
	    return false;
	}
    }
    lastopening = opening_blocks[++opening_block];
    openings_end = lastopening + MAXOPENINGS;

    return true;
}
#endif

//
// R_FindPlane
//
visplane_t*
R_FindPlane
( fixed_t	height,
  int		picnum,
  int		lightlevel )
{
    visplane_t*	check;
	
    if (picnum == skyflatnum)
    {
	height = 0;			// all skys map together
	lightlevel = 0;
    }

#ifdef __PSP__
    // Only the first plane of a kind is in the hash table: vanilla's search
    // never came to those R_CheckPlane splits off it.
    {
	visplane_t **link = &plane_hash[(unsigned int) (picnum * 3
	    + lightlevel + (height >> FRACBITS) * 7) % PLANE_HASH];

	for (check = *link; check != NULL; check = check->next)
	{
	    if (height == check->height
		&& picnum == check->picnum
		&& lightlevel == check->lightlevel)
		return check;
	}

	check = NewPlane (height, picnum, lightlevel);
	check->minx = RENDERWIDTH;
	check->maxx = -1;
	if (check != &noplane)
	{
	    check->next = *link;
	    *link = check;
	}
	return check;
    }
#else
	
    for (check=visplanes; check<lastvisplane; check++)
    {
	if (height == check->height
	    && picnum == check->picnum
	    && lightlevel == check->lightlevel)
	{
	    break;
	}
    }
    
			
    if (check < lastvisplane)
	return check;
		
    if (lastvisplane - visplanes == MAXVISPLANES)
	I_Error ("R_FindPlane: no more visplanes");
		
    lastvisplane++;

    check->height = height;
    check->picnum = picnum;
    check->lightlevel = lightlevel;
    check->minx = RENDERWIDTH;
    check->maxx = -1;
    
    memset (check->top,0xff,sizeof(check->top));
		
    return check;
#endif
}


//
// R_CheckPlane
//
visplane_t*
R_CheckPlane
( visplane_t*	pl,
  int		start,
  int		stop )
{
    int		intrl;
    int		intrh;
    int		unionl;
    int		unionh;
    int		x;

#ifdef __PSP__
    if (pl == &noplane)
	return pl;
#endif
	
    if (start < pl->minx)
    {
	intrl = pl->minx;
	unionl = start;
    }
    else
    {
	unionl = pl->minx;
	intrl = start;
    }
	
    if (stop > pl->maxx)
    {
	intrh = pl->maxx;
	unionh = stop;
    }
    else
    {
	unionh = pl->maxx;
	intrh = stop;
    }

    for (x=intrl ; x<= intrh ; x++)
	if (pl->top[x] != VISPLANE_EMPTY)
	    break;

    if (x > intrh)
    {
	pl->minx = unionl;
	pl->maxx = unionh;

	// use the same one
	return pl;		
    }
	
    // make a new visplane
#ifdef __PSP__
    pl = NewPlane (pl->height, pl->picnum, pl->lightlevel);
    pl->minx = start;
    pl->maxx = stop;
#else
    lastvisplane->height = pl->height;
    lastvisplane->picnum = pl->picnum;
    lastvisplane->lightlevel = pl->lightlevel;
    
    if (lastvisplane - visplanes == MAXVISPLANES)
	I_Error ("R_CheckPlane: no more visplanes");

    pl = lastvisplane++;
    pl->minx = start;
    pl->maxx = stop;

    memset (pl->top,0xff,sizeof(pl->top));
#endif
		
    return pl;
}


//
// R_MakeSpans
//
void
R_MakeSpans
( int		x,
  int		t1,
  int		b1,
  int		t2,
  int		b2 )
{
    while (t1 < t2 && t1<=b1)
    {
	R_MapPlane (t1,spanstart[t1],x-1);
	t1++;
    }
    while (b1 > b2 && b1>=t1)
    {
	R_MapPlane (b1,spanstart[b1],x-1);
	b1--;
    }
	
    while (t2 < t1 && t2<=b2)
    {
	spanstart[t2] = x;
	t2++;
    }
    while (b2 > b1 && b2>=t2)
    {
	spanstart[b2] = x;
	b2--;
    }
}



#ifdef __PSP__
//
// The sky, drawn row by row instead of column by column (same pixels as
// R_DrawColumn would give). The 3D view is in uncached VRAM, where every
// store costs ~10 CPU cycles whatever its size, so rows let four pixels go
// out in one 32-bit store. Every column of a row uses the same texel row,
// so the texture is read across columns; strips of SKY_STRIP columns keep
// those columns (128 bytes each) in the data cache.
//
#define SKY_STRIP 32

extern pixel_t *ylookup[];          // r_draw.c
extern int columnofs[];

typedef unsigned int __attribute__((may_alias)) sky_word_t;

static void R_DrawSkyPlane(visplane_t *pl)
{
    const byte *cols[SKY_STRIP];
    int tops[SKY_STRIP], bottoms[SKY_STRIP];
    const lighttable_t *colormap = colormaps;   // sky is always full bright
    fixed_t iscale = pspriteyiscale;
    fixed_t texturemid = skytexturemid;
    int xs;

#define SKY_IN(i)   (y >= tops[i] && y <= bottoms[i])
#define SKY_PIX(i)  colormap[cols[i][r]]
#define SKY_PUT(i)  if (SKY_IN(i)) dest[i] = SKY_PIX(i)

    for (xs = pl->minx; xs <= pl->maxx; xs += SKY_STRIP)
    {
        int n = pl->maxx - xs + 1;
        int ymin = RENDERHEIGHT, ymax = -1;
        int i, y;

        if (n > SKY_STRIP)
        {
            n = SKY_STRIP;
        }

        for (i = 0; i < n; ++i)
        {
            int x = xs + i;
            int t = pl->top[x], b = pl->bottom[x];

            if (t <= b)
            {
                tops[i] = t;
                bottoms[i] = b;
                cols[i] = R_GetColumn(skytexture,
                    (viewangle + xtoviewangle[x]) >> ANGLETOSKYSHIFT);
                ymin = t < ymin ? t : ymin;
                ymax = b > ymax ? b : ymax;
            }
            else
            {
                tops[i] = 1;        // empty column: never inside
                bottoms[i] = 0;
                cols[i] = NULL;
            }
        }

        for (y = ymin; y <= ymax; ++y)
        {
            int r = ((texturemid + (y - centery) * iscale) >> FRACBITS) & 127;
            pixel_t *dest = ylookup[y] + columnofs[xs];

            i = 0;
            while (i < n && ((unsigned int) (dest + i) & 3) != 0)
            {
                SKY_PUT(i);
                ++i;
            }

            for (; i + 4 <= n; i += 4)
            {
                if (SKY_IN(i) && SKY_IN(i + 1) && SKY_IN(i + 2) && SKY_IN(i + 3))
                {
                    *(sky_word_t *) (dest + i) =
                        SKY_PIX(i) | (SKY_PIX(i + 1) << 8)
                      | (SKY_PIX(i + 2) << 16) | (SKY_PIX(i + 3) << 24);
                }
                else
                {
                    SKY_PUT(i);
                    SKY_PUT(i + 1);
                    SKY_PUT(i + 2);
                    SKY_PUT(i + 3);
                }
            }

            for (; i < n; ++i)
            {
                SKY_PUT(i);
            }
        }
    }

#undef SKY_IN
#undef SKY_PIX
#undef SKY_PUT
}
#endif

//
// R_DrawPlanes
// At the end of each frame.
//
void R_DrawPlanes (void)
{
    visplane_t*		pl;
    int			light;
    int			x;
    int			stop;
    int			angle;
    int                 lumpnum;
#ifdef __PSP__
    int                 plane;
#endif
				
#if defined(RANGECHECK) && !defined(__PSP__)
    if (ds_p - drawsegs > MAXDRAWSEGS)
	I_Error ("R_DrawPlanes: drawsegs overflow (%td)",
		 ds_p - drawsegs);
    
    if (lastvisplane - visplanes > MAXVISPLANES)
	I_Error ("R_DrawPlanes: visplane overflow (%td)",
		 lastvisplane - visplanes);
    
    if (lastopening - openings > MAXOPENINGS)
	I_Error ("R_DrawPlanes: opening overflow (%td)",
		 lastopening - openings);
#endif

#ifdef __PSP__
    for (plane = 0 ; plane < planes_used ; plane++)
    {
	pl = planes[plane];
#else
    for (pl = visplanes ; pl < lastvisplane ; pl++)
    {
#endif
	if (pl->minx > pl->maxx)
	    continue;

	
	// sky flat
	if (pl->picnum == skyflatnum)
	{
#ifdef __PSP__
	    // Full detail: row-wise sky (low detail keeps its column drawer).
	    if (detailshift == 0)
	    {
		R_DrawSkyPlane(pl);
		continue;
	    }
	    dc_iscale = pspriteyiscale;
#else
	    dc_iscale = pspriteiscale>>detailshift;
#endif
	    
	    // Sky is allways drawn full bright,
	    //  i.e. colormaps[0] is used.
	    // Because of this hack, sky is not affected
	    //  by INVUL inverse mapping.
	    dc_colormap = colormaps;
	    dc_texturemid = skytexturemid;
	    for (x=pl->minx ; x <= pl->maxx ; x++)
	    {
		dc_yl = pl->top[x];
		dc_yh = pl->bottom[x];

		if (dc_yl <= dc_yh)
		{
		    angle = (viewangle + xtoviewangle[x])>>ANGLETOSKYSHIFT;
		    dc_x = x;
		    dc_source = R_GetColumn(skytexture, angle);
		    colfunc ();
		}
	    }
	    continue;
	}
	
	// regular flat
        lumpnum = firstflat + flattranslation[pl->picnum];
	ds_source = W_CacheLumpNum(lumpnum, PU_STATIC);
	
	planeheight = abs(pl->height-viewz);
	light = (pl->lightlevel >> LIGHTSEGSHIFT)+extralight;

	if (light >= LIGHTLEVELS)
	    light = LIGHTLEVELS-1;

	if (light < 0)
	    light = 0;

	planezlight = zlight[light];

	pl->top[pl->maxx+1] = VISPLANE_EMPTY;
	pl->top[pl->minx-1] = VISPLANE_EMPTY;
		
	stop = pl->maxx + 1;

	for (x=pl->minx ; x<= stop ; x++)
	{
	    R_MakeSpans(x,pl->top[x-1],
			pl->bottom[x-1],
			pl->top[x],
			pl->bottom[x]);
	}
	
        W_ReleaseLumpNum(lumpnum);
    }
}
