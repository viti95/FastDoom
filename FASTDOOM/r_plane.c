//
// Copyright (C) 1993-1996 Id Software, Inc.
// Copyright (C) 2016-2017 Alexey Khokholov (Nuke.YKT)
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

#include <string.h>
#include <stdlib.h>
#include "options.h"
#include "i_system.h"
#include "i_ibm.h"
#include "i_debug.h"
#include "z_zone.h"
#include "w_wad.h"

#include "doomdef.h"
#include "doomstat.h"

#include "r_local.h"
#include "r_data.h"
#include "r_draw.h"
#include "r_flatwall.h"

#include "std_func.h"

#include <conio.h>
#include "i_debug.h"

#include "sizeopt.h"

#define SC_INDEX 0x3C4
#define ANGLETOSKYSHIFT 22

//
// opening
//

// Here comes the obnoxious "visplane".
#define MAXVISPLANES 128
visplane_t visplanes[MAXVISPLANES];
visplane_t *lastvisplane;
visplane_t *floorplane;
visplane_t *ceilingplane;

// ?
#define MAXOPENINGS SCREENWIDTH * 64
short openings[MAXOPENINGS];
short *lastopening;

//
// Clip values are the solid pixel bounding the range.
//  floorclip starts out SCREENHEIGHT
//  ceilingclip starts out -1
//
short floorclip[SCREENWIDTH];
short ceilingclip[SCREENWIDTH];

//
// spanstart holds the start of a plane span
// initialized to 0 at start
//
unsigned short spanstart[SCREENHEIGHT];

//
// texture mapping
//
lighttable_t **planezlight;
fixed_t planeheight;

fixed_t yslope[SCREENHEIGHT];
fixed_t distscale[SCREENWIDTH];
fixed_t basexscale;
fixed_t baseyscale;

fixed_t cachedheight[SCREENHEIGHT];
fixed_t cacheddistance[SCREENHEIGHT];

fixed_t cachedstep[SCREENHEIGHT];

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
void R_MapPlane(int y)
{
    angle_t angle;
    fixed_t distance;
    fixed_t length;
    unsigned index;
    int x1 = spanstart[y];
#if defined(MODE_CGA16) || defined(MODE_CGA512) || defined(MODE_CGA_AFH)
    if (y & 1)
        return;
#endif
    BOUNDS_CHECK(x1, y);
    ds_x1 = x1;
    ds_y = y;

    if (planeheight != cachedheight[y])
    {
        fixed_t step;

        cachedheight[y] = planeheight;
        distance = cacheddistance[y] = FixedMulEDX(planeheight, yslope[y]);

        step = FixedMulHStep(distance, basexscale);
        step |= FixedMulLStep(distance, baseyscale);
        ds_step = step;
        cachedstep[y] = step;
    }
    else
    {
        distance = cacheddistance[y];
        ds_step = cachedstep[y];
    }

    angle = (viewangle + xtoviewangle[x1]) >> ANGLETOFINESHIFT;
    length = FixedMul(distance, distscale[x1]);

    ds_frac = (((viewx + FixedMul(finecosine[angle], length)) << 10) & 0xFFFF0000) | (((viewyneg - FixedMul(finesine[angle], length)) >> 6) & 0xFFFF);

    if (fixedcolormap)
        ds_colormap = fixedcolormap;
    else
    {
        if (distance >= (MAXLIGHTZ << LIGHTZSHIFT))
        {
            ds_colormap = planezlight[MAXLIGHTZ - 1];
        }
        else
        {
            ds_colormap = planezlight[distance >> LIGHTZSHIFT];
        }
    }

    // high or low detail
    spanfunc();
}

void R_MapPlaneFlat(int y)
{
    fixed_t distance;
    unsigned index;
    int x1 = spanstart[y];
#if defined(MODE_CGA16) || defined(MODE_CGA512) || defined(MODE_CGA_AFH)
    if (y & 1)
        return;
#endif
    BOUNDS_CHECK(x1, y);
    ds_x1 = x1;
    ds_y = y;

    if (planeheight != cachedheight[y])
    {
        cachedheight[y] = planeheight;
        distance = cacheddistance[y] = FixedMulEDX(planeheight, yslope[y]);
    }
    else
    {
        distance = cacheddistance[y];
    }

    if (fixedcolormap)
        ds_colormap = fixedcolormap;
    else
    {
        if (distance >= (MAXLIGHTZ << LIGHTZSHIFT))
        {
            ds_colormap = planezlight[MAXLIGHTZ - 1];
        }
        else
        {
            ds_colormap = planezlight[distance >> LIGHTZSHIFT];
        }
    }

    // high or low detail
    spanfunc();
}

//
// R_ClearPlanes
// At begining of frame.
//
void R_ClearPlanes(void)
{
    int i;
    angle_t angle;
    fixed_t optCosine, optSine;

    int *floorclipint = (int *)floorclip;
    int *ceilingclipint = (int *)ceilingclip;

    // opening / clipping determination
    for (i = 0; i < viewwidthhalf; i += 4)
    {
        floorclipint[i] = viewheight32;
        ceilingclipint[i] = -1;
        floorclipint[i + 1] = viewheight32;
        ceilingclipint[i + 1] = -1;
        floorclipint[i + 2] = viewheight32;
        ceilingclipint[i + 2] = -1;
        floorclipint[i + 3] = viewheight32;
        ceilingclipint[i + 3] = -1;
    }

    lastvisplane = visplanes;
    lastopening = openings;

    // texture calculation
    SetDWords(cachedheight, 0, sizeof(cachedheight) / 4);

    // left to right mapping
    angle = (viewangle - ANG90) >> ANGLETOFINESHIFT;

    // scale will be unit scale at SCREENWIDTH/2 distance
    optCosine = finecosine[angle];
    optSine = finesine[angle];
    basexscale = ((abs(optCosine) >> 14) >= centerxfrac) ? ((optCosine ^ centerxfrac) >> 31) ^ MAXINT : FixedDiv2(optCosine, centerxfrac);
    baseyscale = -(((abs(optSine) >> 14) >= centerxfrac) ? ((optSine ^ centerxfrac) >> 31) ^ MAXINT : FixedDiv2(optSine, centerxfrac));
}

void R_ClearPlanesFlat(void)
{
    int i;
    int *floorclipint = (int *)floorclip;
    int *ceilingclipint = (int *)ceilingclip;

    // opening / clipping determination
    for (i = 0; i < viewwidthhalf; i += 4)
    {
        floorclipint[i] = viewheight32;
        ceilingclipint[i] = -1;
        floorclipint[i + 1] = viewheight32;
        ceilingclipint[i + 1] = -1;
        floorclipint[i + 2] = viewheight32;
        ceilingclipint[i + 2] = -1;
        floorclipint[i + 3] = viewheight32;
        ceilingclipint[i + 3] = -1;
    }

    lastvisplane = visplanes;
    lastopening = openings;
}

short skyflatnum;
short skytexture;

//
// R_FindPlane
//
visplane_t *R_FindPlane(fixed_t height, fixed_t prevheight, int picnum, int lightlevel)
{
    visplane_t *check;

    if (picnum == skyflatnum)
    {
        height = 0; // all skys map together
        lightlevel = 0;
    }

    for (check = visplanes; check < lastvisplane; check++)
    {
        if (height == check->height && picnum == check->picnum && lightlevel == check->lightlevel)
        {
            break;
        }
    }

    if (check < lastvisplane)
        return check;

    lastvisplane++;
    if (highResTimer) {
      check->height = FixedInterpolate(prevheight, height, interpolation_weight);
    } else {
      check->height = height;
    }
    check->picnum = picnum;
    check->lightlevel = lightlevel;
    check->minx = SCREENWIDTH;
    check->maxx = -1;

    SetDWords(check->top, 0xffffffff, sizeof(check->top) / 4);

    check->modified = 0;

    return check;
}

//
// R_CheckPlane
//
visplane_t *R_CheckPlane(visplane_t *pl, int start, int stop)
{
    int intrl;
    int intrh;
    int unionl;
    int unionh;
    int x;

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

    for (x = intrl; x <= intrh && pl->top[x] == PIXELCOORD_MAX; x++) // dropoff overflow
        ;

    if (x > intrh)
    {
        pl->minx = unionl;
        pl->maxx = unionh;

        // use the same one
        return pl;
    }

    // make a new visplane
    lastvisplane->height = pl->height;
    lastvisplane->picnum = pl->picnum;
    lastvisplane->lightlevel = pl->lightlevel;

    pl = lastvisplane++;
    pl->minx = start;
    pl->maxx = stop;

    SetDWords(pl->top, 0xffffffff, sizeof(pl->top) / 4);

    pl->modified = 0;

    return pl;
}

//
// R_DrawPlanes
// At the end of each frame.
//
void R_DrawPlanes(void)
{
    visplane_t *pl;
    int light;
    int x, i;
    int stop;
    int angle;

    int lump;
    int ofs;
    int tex;
    int col;

    pixelcoord_t t1, b1, t2, b2;
    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        // regular flat
        if (visplaneRender == VISPLANES_FLAT)
        {
            // Flat mode only needs the precomputed dominant color,
            // so the texture image itself is not loaded.
            ds_flatcolor = R_GetFlatColor(flattranslation[pl->picnum]);
        }
        else
        {
            ds_source = R_GetFlat(flattranslation[pl->picnum]);
        }
        planeheight = abs(pl->height - viewz);
        light = (pl->lightlevel >> LIGHTSEGSHIFT) + extralight;

        if (light > LIGHTLEVELS - 1)
            planezlight = zlight[LIGHTLEVELS - 1];
        else if (light < 0)
            planezlight = zlight[0];
        else
            planezlight = zlight[light];

        pl->top[pl->maxx + 1] = PIXELCOORD_MAX;
        pl->top[pl->minx - 1] = PIXELCOORD_MAX;

        stop = pl->maxx + 1;

        for (x = pl->minx; x <= stop; x++)
        {
            t1 = pl->top[x - 1];
            b1 = pl->bottom[x - 1];
            t2 = pl->top[x];
            b2 = pl->bottom[x];

            ds_x2 = x - 1;

            while (t1 < t2 && t1 <= b1)
            {
                if (t1 != PIXELCOORD_MAX)
                {
                    mapPlane(t1);
                }
                t1++;
            }
            while (b1 > b2 && b1 >= t1)
            {
                if (b1 != PIXELCOORD_MAX)
                {
                    mapPlane(b1);
                }
                b1--;
            }

            while (t2 < t1 && t2 <= b2)
            {
                spanstart[t2] = x;
                t2++;
            }
            while (b2 > b1 && b2 >= t2)
            {
                spanstart[b2] = x;
                b2--;
            }
        }
    }
}

//
// R_DrawPlanes
// At the end of each frame.
//
void R_DrawPlanesFlatter(void)
{
    visplane_t *pl;

    byte color;
    int x;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        color = R_GetFlatColor(flattranslation[pl->picnum]);
        dc_color = colormaps[color];

        x = pl->minx;
        outp(SC_INDEX + 1, 1 << (x & 3));

        do
        {
            if (pl->top[x] > pl->bottom[x])
            {
                x += 4;
                continue;
            }

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();

            x += 4;
        } while (x <= pl->maxx);

        // Plane 1
        x = pl->minx + 1;

        if (x > pl->maxx)
            continue;

        outp(SC_INDEX + 1, 1 << (x & 3));

        do
        {
            if (pl->top[x] > pl->bottom[x])
            {
                x += 4;
                continue;
            }

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();

            x += 4;
        } while (x <= pl->maxx);

        // Plane 2
        x = pl->minx + 2;

        if (x > pl->maxx)
            continue;

        outp(SC_INDEX + 1, 1 << (x & 3));

        do
        {
            if (pl->top[x] > pl->bottom[x])
            {
                x += 4;
                continue;
            }

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();

            x += 4;
        } while (x <= pl->maxx);

        // Plane 3
        x = pl->minx + 3;

        if (x > pl->maxx)
            continue;

        outp(SC_INDEX + 1, 1 << (x & 3));

        do
        {
            if (pl->top[x] > pl->bottom[x])
            {
                x += 4;
                continue;
            }

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();

            x += 4;
        } while (x <= pl->maxx);
    }
}

void R_DrawPlanesFlatterLow(void)
{
    visplane_t *pl;

    byte color;
    int x;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        color = R_GetFlatColor(flattranslation[pl->picnum]);
        dc_color = colormaps[color];

        // Plane 0
        x = pl->minx;
        outp(SC_INDEX + 1, 3 << ((x & 1) << 1));

        do
        {
            if (pl->top[x] > pl->bottom[x])
            {
                x += 2;
                continue;
            }

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();

            x += 2;
        } while (x <= pl->maxx);

        // Plane 1
        x = pl->minx + 1;

        if (x > pl->maxx)
            continue;

        outp(SC_INDEX + 1, 3 << ((x & 1) << 1));

        do
        {
            if (pl->top[x] > pl->bottom[x])
            {
                x += 2;
                continue;
            }

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();

            x += 2;
        } while (x <= pl->maxx);
    }
}

void R_DrawPlanesFlatterPotato(void)
{
    visplane_t *pl;

    byte color;
    int x;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        color = R_GetFlatColor(flattranslation[pl->picnum]);
        dc_color = colormaps[color];

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();
        }
    }
}

#if defined(MODE_T8050) || defined(MODE_T8043)
void R_DrawPlanesFlatterText8050(void)
{
    visplane_t *pl;

    int count;
    unsigned short *dest;
    unsigned short color;
    int x;
    byte flatcolor;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        flatcolor = R_GetFlatColor(flattranslation[pl->picnum]);
        color = colormaps[flatcolor] << 8 | 219;

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            count = pl->bottom[x] - pl->top[x];
            dest = textdestscreen + Mul80(pl->top[x]) + x;

            while (count >= 3)
            {
                *(dest) = color;
                *(dest + SCREENWIDTH / 4) = color;
                *(dest + SCREENWIDTH / 2) = color;
                *(dest + SCREENWIDTH / 4 + SCREENWIDTH / 2) = color;
                dest += SCREENWIDTH;
                count -= 4;
            }

            while (count >= 0)
            {
                *dest = color;
                dest += SCREENWIDTH / 4;
                count--;
            };
        }
    }
}
#endif

#if defined(MODE_T4050)
void R_DrawPlanesFlatterText4050(void)
{
    visplane_t *pl;

    int count;
    int countblock;
    unsigned short *dest;
    unsigned short vmem;
    unsigned short color;
    unsigned short colorblock;
    int x;
    byte odd;
    byte flatcolor;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        flatcolor = R_GetFlatColor(flattranslation[pl->picnum]);
        color = colormaps[flatcolor];
        colorblock = color << 8 | 219;

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            odd = pl->top[x] & 1;
            dest = textdestscreen + Mul40(pl->top[x] / 2) + x;
            count = pl->bottom[x] - pl->top[x];

            if (count >= 1 && odd || count == 0)
            {
                vmem = *dest;

                if (odd)
                {
                    vmem = vmem & 0x0F00;
                    *dest = vmem | color << 12 | 223;

                    odd = 0;
                    dest += 40;
                }
                else
                {
                    vmem = vmem & 0xF000;
                    *dest = vmem | color << 8 | 223;
                    continue;
                }

                count--;
            }

            countblock = (count + 1) / 2;
            count -= countblock * 2;

            while (countblock)
            {
                *dest = colorblock;
                dest += 40;

                countblock--;
            }

            if (count >= 0 && !odd)
            {
                vmem = *dest;
                vmem = vmem & 0xF000;
                *dest = vmem | color << 8 | 223;
            }
        }
    }
}
#endif

#if defined(MODE_T4025)
void R_DrawPlanesFlatterText4025(void)
{
    visplane_t *pl;

    int count;
    unsigned short *dest;
    unsigned short color;
    int x;
    byte flatcolor;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        flatcolor = R_GetFlatColor(flattranslation[pl->picnum]);
        color = colormaps[flatcolor] << 8 | 219;

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            count = pl->bottom[x] - pl->top[x];
            dest = textdestscreen + Mul40(pl->top[x]) + x;

            while (count >= 3)
            {
                *(dest) = color;
                *(dest + SCREENWIDTH / 8) = color;
                *(dest + SCREENWIDTH / 4) = color;
                *(dest + SCREENWIDTH / 8 + SCREENWIDTH / 4) = color;
                dest += SCREENWIDTH / 2;
                count -= 4;
            }

            while (count >= 0)
            {
                *dest = color;
                dest += SCREENWIDTH / 8;
                count--;
            };
        }
    }
}
#endif

#if defined(MODE_MDA) || defined(MODE_VT100)
void R_DrawPlanesFlatterTextMDA(void)
{
    visplane_t *pl;

    int count;
    int countblock;
    unsigned short *dest;
    unsigned short color;
    unsigned short colorblock;
    int x;
    byte odd;
    byte flatcolor;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        flatcolor = R_GetFlatColor(flattranslation[pl->picnum]);
        color = colormaps[flatcolor];
        colorblock = 0x0F << 8 | color;

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            odd = pl->top[x] & 1;
            dest = textdestscreen + Mul80(pl->top[x] / 2) + x;
            count = pl->bottom[x] - pl->top[x];

            if (count >= 1 && odd || count == 0)
            {
                if (odd)
                {
                    *dest = 0x0F << 8 | 0xDB;

                    odd = 0;
                    dest += 80;
                }
                else
                {
                    *dest = 0x0F << 8 | 0xDB;
                    continue;
                }

                count--;
            }

            countblock = (count + 1) / 2;
            count -= countblock * 2;

            while (countblock)
            {
                *dest = colorblock;
                dest += 80;

                countblock--;
            }

            if (count >= 0 && !odd)
            {
                *dest = 0x0F << 8 | 0xDB;
            }
        }
    }
}
#endif

#if defined(MODE_T8025) || defined(MODE_COLOR_MDA)
void R_DrawPlanesFlatterText8025(void)
{
    visplane_t *pl;

    int count;
    int countblock;
    unsigned short *dest;
    unsigned short vmem;
    unsigned short color;
    unsigned short colorblock;
    int x;
    byte odd;
    byte flatcolor;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        flatcolor = R_GetFlatColor(flattranslation[pl->picnum]);
        color = colormaps[flatcolor];
        colorblock = color << 8 | 219;

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            odd = pl->top[x] & 1;
            dest = textdestscreen + Mul80(pl->top[x] / 2) + x;
            count = pl->bottom[x] - pl->top[x];

            if (count >= 1 && odd || count == 0)
            {
                vmem = *dest;

                if (odd)
                {
                    vmem = vmem & 0x0F00;
                    *dest = vmem | color << 12 | 223;

                    odd = 0;
                    dest += 80;
                }
                else
                {
                    vmem = vmem & 0xF000;
                    *dest = vmem | color << 8 | 223;
                    continue;
                }

                count--;
            }

            countblock = (count + 1) / 2;
            count -= countblock * 2;

            while (countblock)
            {
                *dest = colorblock;
                dest += 80;

                countblock--;
            }

            if (count >= 0 && !odd)
            {
                vmem = *dest;
                vmem = vmem & 0xF000;
                *dest = vmem | color << 8 | 223;
            }
        }
    }
}
#endif

#if defined(USE_BACKBUFFER)
void R_DrawPlanesFlatterBackbuffer(void)
{
    visplane_t *pl;

    byte color;
    int x;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        color = R_GetFlatColor(flattranslation[pl->picnum]);
        dc_color = colormaps[color];

        for (x = pl->minx; x <= pl->maxx; x++)
        {
#if defined(MODE_CGA16) || defined(MODE_CVB)
            if (x & 1)
                continue;
#endif

#if defined(MODE_CGA512)
            if (x & 3)
                continue;
#endif

            if (pl->top[x] > pl->bottom[x])
                continue;

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();
        }
    }
}

void R_DrawPlanesFlatterLowBackbuffer(void)
{
    visplane_t *pl;

    byte color;
    int x;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        color = R_GetFlatColor(flattranslation[pl->picnum]);
        dc_color = colormaps[color];

        for (x = pl->minx; x <= pl->maxx; x++)
        {
#if defined(MODE_CGA512)
            if (x & 1)
                continue;
#endif

            if (pl->top[x] > pl->bottom[x])
                continue;

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();
        }
    }
}

void R_DrawPlanesFlatterPotatoBackbuffer(void)
{
    visplane_t *pl;

    byte color;
    int x;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        color = R_GetFlatColor(flattranslation[pl->picnum]);
        dc_color = colormaps[color];

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();
        }
    }
}

#endif

/*
 * Row by row rendering of the textured visplanes of the planar modes
 * (VISPLANES_NORMAL_ROWS).
 *
 * The renderers of the spans of the planar modes (R_DrawSpan, of the files
 * planar*.asm) paint the pixels of one plane of the video at a time, and
 * write the map mask register of the plane with the OUT instruction once
 * per span; the OUT instruction is slow of the cards of the bus of ISA, so
 * the sweep of the visplanes keeps the spans of the rows of the frame, and
 * the renderer of the rows paints them all with the mask of the plane
 * written once per plane of the video, so once for the frame.
 *
 * The pixels of the same plane of the video are the ones of the columns 4
 * apart, of the bytes one after the other of the row of the plane of the
 * video, of 80 bytes, so the run of them of a span is painted with words of
 * 32 bits, of the address aligned of the quad, with the bytes of the run
 * before and after of the aligned quad flushed one by one.
 */

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF)

#ifndef SC_INDEX
#define SC_INDEX 0x3C4
#endif

/* R_PLANEROWS_CORE_BEGIN */

/* One span of a row of the frame: the segment of the row of the plane of
   the visplane between the columns x1 and x2, with the mapping of the
   plane of the column x1, as R_MapPlane works it out.

   The renderer of the rows of the ASM, of planar2.asm, reads the fields of
   the span with the offsets of the them of the order of the them, so the
   order of the fields of the span, and the types of the them of the 2 of a
   short and of the 4 of an unsigned int, of a fixed_t and of a pointer, are
   the of the ASM, of the check of them of the compile time of below. */
typedef struct
{
    /* the offset of the next span of the row of the video of the units of
       the 8 bytes of the pool, 0 of the last one */
    short next;

    /* the columns of the span, as ds_x1 and ds_x2 of the spans */
    short x1;
    short x2;

    /* the mapping of the plane of the column x1, as ds_frac and ds_step */
    unsigned int frac;
    fixed_t step;

    /* the flat and the colormap of the span */
    byte *source;
    lighttable_t *colormap;
} planerowspan_t;

/* The spans of the rows that a frame of the visplanes can hold: when they
   are not enough, the frame is rendered with the renderer of the spans of
   the mode, as if the option was the normal one. The sweep of the planes
   of a frame of the view gives the spans of the edges of them, of the
   order of the segments of it, so of the hundreds, and 2048 of them of 24
   bytes are 48 KB of the group of the data of the program.

   The span is of 24 bytes, a multiple of the 8 bytes of the units of the
   links of the lists of the rows, so the walk of a list of a row adds to
   the base of the pool a shift of the link, instead of a multiply of the
   link for the size of the span. The links are the indexes of the pool of
   the units of its 8 bytes, 0 the first span of the pool, -1 the end of a
   list, so the head of a row of the video of -1 of the rows without spans. */
#define PLANEROWSPANS 2048
#define PLANEROWSHIFT 3

/* The pool of the spans and the head of the lists of the rows are read by
   the renderer of the rows of the ASM, of planar2.asm, so they are not of
   the file: the renderer of the ASM walks the lists of the rows with the
   head of them, of the 2 bytes of a short of each row, and the spans of
   the pool with the links of them, of the units of the 8 bytes of it. */
planerowspan_t planerowspans[PLANEROWSPANS];

/* the link of the first span of each row of the video, and the link of the
   last one added to it, -1 of the rows without spans; the head of them is
   read by the renderer of the rows of the ASM */
short planerowhead[SCREENHEIGHT];
static short planerowtail[SCREENHEIGHT];

static int planerowcount;
static int planerowoverflow;

/* the renderer of the visplanes with the spans of the segments, of the
   detail of the game, used when the spans of the rows overflow */
static void (*planerowfallback)(void);

/* The position of the texel of the flat of the position of the plane: the
   renderers of the spans of the planar modes leave the 6 bits of the
   column of the flat over the 6 bits of its row, of the 16 low bits of
   the position of the plane. */
#define PLANEROWTEXEL(f) \
    (int)((((f) >> 10) & 0x3f) << 6 | (((f) >> 26) & 0x3f))

/* the end of the lists of the rows of the video */
#define PLANEROWEND ((short)-1)

/* the link of the span of the pool of the index of it, of the units of the
   8 bytes of the pool, of the size of the span a multiple of them */
#define PLANEROWSPANLINK(i) \
    (short)((i) * (sizeof(planerowspan_t) >> PLANEROWSHIFT))

/* the span of the pool of the link of a list of the rows */
#define PLANEROWSPAN(link) \
    ((planerowspan_t *)((byte *)planerowspans \
                        + ((unsigned int)(link) << PLANEROWSHIFT)))

/* the renderer of the rows of the ASM, of planar2.asm, reads the span with
   the offsets of the fields of the them of the 2 of the x1, of the 4 of the
   x2, of the 8 of the frac, of the 12 of the step, of the 16 of the source
   and of the 20 of the colormap, and walks the lists of the rows with the
   links of them of the units of the 8 bytes of the pool, of the size of the
   span a multiple of the 8 of the them: the fields of the span are of the
   2 bytes of a short of the them, of the 4 of an unsigned int and of a
   fixed_t and of a pointer of the them, so the sum of the sizes of the
   fields of the them, with the padding of the align of them, of the 24 of
   the size of the span, is the only one that puts the fields of the them in
   the offsets of the them of the ASM: the check of them of the compile time,
   of the same way of the width of the screen aligned of the 4 of the groups
   of the pixels of the colscreenswidthaligned of r_col.c */
typedef char planerowspancheck[(sizeof(planerowspan_t) == 24
       && sizeof(short) == 2 && sizeof(unsigned int) == 4
       && sizeof(fixed_t) == 4 && sizeof(byte *) == 4
       && sizeof(lighttable_t *) == 4
       && (sizeof(short) * 3 + sizeof(unsigned int) * 1 + sizeof(fixed_t) * 1
           + sizeof(byte *) + sizeof(lighttable_t *)) == 22) ? 1 : -1];

/* Add to the list of the row y the span of the plane of the visplane from
   the column x1 to the column x2, with the mapping of the plane that
   R_MapPlane leaves in the globals of the spans. */
static void R_AddPlaneRow(int y, int x1, int x2, byte *plsource)
{
    angle_t angle;
    fixed_t distance;
    fixed_t length;
    fixed_t step;
    unsigned int frac;
    unsigned int index;
    lighttable_t *colormap;
    planerowspan_t *span;
    short link;

    BOUNDS_CHECK(x1, y);

    if (planeheight != cachedheight[y])
    {
        cachedheight[y] = planeheight;
        distance = cacheddistance[y] = FixedMulEDX(planeheight, yslope[y]);

        /*
         * Calculate the starting fraction based on x1, this is
         * based on working out:
         *
         * (xtoviewangle[x1] == 0) ? (distance / (x2 - x1)) :
         * abs(sin(angle)) * distance
         *
         * Assume the division is exact, and the fraction has a
         * 16.16 format.
         *
         * (xtoviewangle[x1] == 0) ? ((0x10000) / (x2 - x1)) :
         * abs(FINE_SIN(angle)) * scale
         *
         * Store both the integer and fractional parts in one word,
         * as the renderers of the spans of the planar modes read the
         * 6 bits of the column of the flat over the 6 bits of its
         * row, of the 16 low bits of the position.
         */
        step = FixedMulHStep(distance, basexscale);
        step |= FixedMulLStep(distance, baseyscale);
        cachedstep[y] = step;
    }
    else
    {
        distance = cacheddistance[y];
        step = cachedstep[y];
    }

    angle = (viewangle + xtoviewangle[x1]) >> ANGLETOFINESHIFT;
    length = FixedMul(distance, distscale[x1]);

    /*
     * Calculate the starting fraction based on x1, this is
     * based on working out:
     *
     * (viewx + length * cos(angle)) & 0x3ffff) |
     * ((viewyneg - length * sin(angle)) >> 16) & 0xffff
     *
     * As above, store both the integer and fractional parts in one
     * word, as the renderers of the spans of the planar modes read
     * them of the 16 low bits of the position.
     */
    frac = (((viewx + FixedMul(finecosine[angle], length)) << 10) & 0xFFFF0000) | (((viewyneg - FixedMul(finesine[angle], length)) >> 6) & 0xFFFF);

    /* taking the colormap of the light of the plane, as R_MapPlane does */
    if (fixedcolormap)
        colormap = fixedcolormap;
    else
    {
        if (distance >= (MAXLIGHTZ << LIGHTZSHIFT))
            index = MAXLIGHTZ - 1;
        else
            index = distance >> LIGHTZSHIFT;

        colormap = planezlight[index];
    }

    if (planerowcount >= PLANEROWSPANS)
    {
        planerowoverflow = 1;
        return;
    }

    span = &planerowspans[planerowcount];
    link = PLANEROWSPANLINK(planerowcount);

    span->next = PLANEROWEND;
    span->x1 = (short)x1;
    span->x2 = (short)x2;
    span->frac = frac;
    span->step = step;
    span->source = plsource;
    span->colormap = colormap;

    if (planerowhead[y] == PLANEROWEND)
        planerowhead[y] = link;
    else
        PLANEROWSPAN(planerowtail[y])->next = link;

    planerowtail[y] = link;

    planerowcount++;
}

/* Paint the spans of the rows of the frame, one plane of the video at a
   time: the register of the map mask of the plane is written with the OUT
   instruction once for the plane of the video, so once for the frame, and
   with it are painted all the pixels of the plane of all the spans of all
   the rows of it.

   The renderer of the them is of the ASM of planar2.asm, of the planar
   modes, of the same mapping of the spans of the file: it walks the lists
   of the rows of the head of the them, and the spans of the pool of the
   links of them, and it paints the bytes of the row of the plane of the
   video of the run of the pixels of the span, the head of it before of the
   address aligned of the quad one by one, the quads of them with the four
   bytes of one write of 32 bits of each one, of the quad of the address
   aligned of the them, and the tail of it one by one. The row of the plane of the video is kept added the width of the
   plane of the row, of the 80 bytes of it, of the row of the video to the
   next one, and the row of the video without spans is skipped with the -1
   of the head of it. The step of the position of the plane is kept
   multiplied by four, of the jump of the column of the group of the four of
   the columns of the plane, and the mapping of the first pixel of the plane
   of the span is the of the span jumped the step the number of the columns
   of the group of them that the plane skips before of the first one of it.

   The index of the texel of the flat is got of the 12 bits of them of the
   6 bits of the column of the flat, of the bits 10 to 15 of the position,
   over the 6 bits of its row, of the bits 26 to 31 of it: the column in
   the low 6 bits of them of the register of the index, and the row brought
   over the column of them with the SHLD instruction of the 6 of them, of
   the 64 bits of the pair of the register of the index with the register of
   the position, as the two SHLD instructions of the spans of the file.

   The renderer of the ASM uses no stack of the machine of the 386 and of
   the 486: the state of the loops of the rows of the video, of the plane of
   them, of the head of the lists of the rows, of the span and of the end of
   the run of the plane of the span, is kept over the slots of the data of
   the ASM, of the 4 bytes of each one, of the reads and of the writes of
   them only of the span and of the row of them, so not of the loops of the
   pixels of it. */
void R_DrawPlaneRowsPlanar(void);

/* R_PLANEROWS_CORE_END */

/* Sweep the visplanes keeping the spans of their rows, and paint them with
   the renderer of the rows, of the planar modes. */
void R_DrawPlanesRows(void)
{
    visplane_t *pl;

    byte *source;

    int light;
    int x;
    int stop;
    int end;

    pixelcoord_t t1;
    pixelcoord_t b1;
    pixelcoord_t t2;
    pixelcoord_t b2;

    planerowcount = 0;
    planerowoverflow = 0;

    SetWords(planerowhead, -1, SCREENHEIGHT);

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        /* the sky of the plane, of the renderer of the sky of the mode */
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        source = R_GetFlat(flattranslation[pl->picnum]);
        planeheight = abs(pl->height - viewz);
        light = (pl->lightlevel >> LIGHTSEGSHIFT) + extralight;

        if (light > LIGHTLEVELS - 1)
            planezlight = zlight[LIGHTLEVELS - 1];
        else if (light < 0)
            planezlight = zlight[0];
        else
            planezlight = zlight[light];

        pl->top[pl->maxx + 1] = PIXELCOORD_MAX;
        pl->top[pl->minx - 1] = PIXELCOORD_MAX;

        /*
         * If a seg has a) a gradient on the SILENT, bottom
         * side, and b) a non-FLAT on the SILENT top side,
         * then my floor's Y will equal the top of the seg.
         * This in turn will cause the top of the plane to be
         * set one unit higher than the bottom of a wall.
         *
         * Here we check for #a, #b in the else (top) loop
         * iter. If it is a+b, the check for gradients will
         * kick in. We can skip checking for gradients in
         * the pass in the next column; it traverses the list
         * and does drawing of heights which are already (on)
         * the adjacent column (as it is on x+1, which is the
         * next column to be drawn) - cph
         */
        stop = pl->maxx + 1;

        for (x = pl->minx; x <= stop; x++)
        {
            t1 = pl->top[x-1];
            b1 = pl->bottom[x-1];
            t2 = pl->top[x];
            b2 = pl->bottom[x];

            end = x - 1;

            while (t1 < t2 && t1 <= b1)
            {
                if (t1 != PIXELCOORD_MAX)
                    R_AddPlaneRow(t1, spanstart[t1], end, source);

                t1++;
            }

            while (b1 > b2 && b1 >= t1)
            {
                if (b1 != PIXELCOORD_MAX)
                    R_AddPlaneRow(b1, spanstart[b1], end, source);

                b1--;
            }

            while (t2 < t1 && t2 <= b2)
            {
                spanstart[t2] = x;
                t2++;
            }

            while (b2 > b1 && b2 >= t2)
            {
                spanstart[b2] = x;
                b2--;
            }
        }
    }

    /* the frame had more spans of the rows that the pool can hold: render
       it with the renderer of the spans of the mode */
    if (planerowoverflow)
    {
        outp(SC_INDEX + 1, 0x0f);
        planerowfallback();
        return;
    }

    /* the renderer of the rows of the ASM, with the mask of the plane of
       the video written once for every plane of the 4 of them */
    R_DrawPlaneRowsPlanar();

    outp(SC_INDEX + 1, 0x0f);
}

/* The row by row rendering of the visplanes needs the renderer of the
   spans of the mode for the frames that overflow the pool of the spans. */
void R_SetupPlanarRows(void (*fallback)(void))
{
    planerowfallback = fallback;
}

#endif /* the planar modes of the video */

#if defined(MODE_VBE2_DIRECT)
void R_DrawPlanesFlatterVBE2(void)
{
    visplane_t *pl;

    byte color;
    int x;

    for (pl = visplanes; pl < lastvisplane; pl++)
    {
        if (!pl->modified || pl->minx > pl->maxx)
            continue;

        // sky flat
        if (pl->picnum == skyflatnum)
        {
            drawSky(pl);
            continue;
        }

        color = R_GetFlatColor(flattranslation[pl->picnum]);
        dc_color = colormaps[color];

        for (x = pl->minx; x <= pl->maxx; x++)
        {
            if (pl->top[x] > pl->bottom[x])
                continue;

            dc_yh = pl->bottom[x];
            dc_yl = pl->top[x];
            dc_x = x;

            spanfunc();
        }
    }
}
#endif

void R_DrawSky(visplane_t *pl)
{
    int angle;

    int lump;
    int ofs;
    int tex;
    int col;

    int texwmask;
    short *texlumps;
    unsigned short *texofs;
    byte *texbase;

    int x;

    dc_iscale = pspriteiscaleshifted_sky;

    dc_colormap = fixedcolormap ? fixedcolormap : colormaps;
    dc_texturemid = 100 * FRACUNIT;

    tex = skytexture;

    // VITI95: OPTIMIZE: the sky texture does not change while the plane is
    // drawn, so its per column lookups are resolved once. texbase is the
    // address of the last texture column lump that was taken from the WAD
    // cache, see W_CachedLumpBase().
    texwmask = texturewidthmask[tex];
    texlumps = texturecolumnlump[tex];
    texofs = texturecolumnofs[tex];
    texbase = 0;

    for (x = pl->minx; x <= pl->maxx; x++)
    {
#if defined(MODE_CGA16) || defined(MODE_CVB)
        if (detailshift == DETAIL_HIGH)
            if (x & 1)
                continue;
#endif

#if defined(MODE_CGA512)
        switch (detailshift)
        {
        case DETAIL_HIGH:
            if (x & 3)
                continue;
            break;
        case DETAIL_LOW:
            if (x & 1)
                continue;
            break;
        }
#endif

        dc_yl = pl->top[x];
        dc_yh = pl->bottom[x];

        if (dc_yl > dc_yh)
            continue;

        dc_x = x;

        angle = (viewangle + xtoviewangle[x]) >> ANGLETOSKYSHIFT;

        col = angle & texwmask;
        lump = texlumps[col];
        ofs = texofs[col];

        /* the columns of the four columns kept point into the WAD cache, which
           the lump taken below can purge, and only when it is not in the cache
           already, as the segs of r_segs.c check: of the sky the columns of a
           patch are all of one lump, so the four columns are kept whole over
           the width of a patch, and are of the boundary of it flushed */
        if (texbase != lumpcache[lump])
        {
            R_FLUSH_COLUMNS4();
            R_FLUSH_COLUMNS2();
        }

        dc_source = W_CachedLumpBase(texbase, lump, ofs);

        skyfunc();
    }
}

void R_DrawSkyFlatPlanar(visplane_t *pl)
{
    byte color;
    int x;
    byte *source;

    /* the sky of the modes that can is painted row by row, see
       R_DrawSkyFlatRows */
    if (flatskyrows)
    {
        R_DrawSkyFlatRows(pl);
        return;
    }

    dc_color = SKYFLATCOLOR;

    x = pl->minx;

    if (x > pl->maxx)
        return;

    outp(SC_INDEX + 1, 1 << (x & 3));

    do
    {
        if (pl->top[x] > pl->bottom[x])
        {
            x += 4;
            continue;
        }

        dc_yh = pl->bottom[x];
        dc_yl = pl->top[x];
        dc_x = x;

        skyfunc();

        x += 4;
    } while (x <= pl->maxx);

    // Plane 1
    x = pl->minx + 1;

    if (x > pl->maxx)
        return;

    outp(SC_INDEX + 1, 1 << (x & 3));

    do
    {
        if (pl->top[x] > pl->bottom[x])
        {
            x += 4;
            continue;
        }

        dc_yh = pl->bottom[x];
        dc_yl = pl->top[x];
        dc_x = x;

        skyfunc();

        x += 4;
    } while (x <= pl->maxx);

    // Plane 2
    x = pl->minx + 2;

    if (x > pl->maxx)
        return;

    outp(SC_INDEX + 1, 1 << (x & 3));

    do
    {
        if (pl->top[x] > pl->bottom[x])
        {
            x += 4;
            continue;
        }

        dc_yh = pl->bottom[x];
        dc_yl = pl->top[x];
        dc_x = x;

        skyfunc();

        x += 4;
    } while (x <= pl->maxx);

    // Plane 3
    x = pl->minx + 3;

    if (x > pl->maxx)
        return;

    outp(SC_INDEX + 1, 1 << (x & 3));

    do
    {
        if (pl->top[x] > pl->bottom[x])
        {
            x += 4;
            continue;
        }

        dc_yh = pl->bottom[x];
        dc_yl = pl->top[x];
        dc_x = x;

        skyfunc();

        x += 4;
    } while (x <= pl->maxx);

}

void R_DrawSkyFlatPlanarLow(visplane_t *pl)
{
    byte color;
    int x;
    byte *source;

    /* the sky of the modes that can is painted row by row, see
       R_DrawSkyFlatRows */
    if (flatskyrows)
    {
        R_DrawSkyFlatRows(pl);
        return;
    }

    dc_color = SKYFLATCOLOR;

    // Plane 0
    x = pl->minx;
    outp(SC_INDEX + 1, 3 << ((x & 1) << 1));

    do
    {
        if (pl->top[x] > pl->bottom[x])
        {
            x += 2;
            continue;
        }

        dc_yh = pl->bottom[x];
        dc_yl = pl->top[x];
        dc_x = x;

        skyfunc();

        x += 2;
    } while (x <= pl->maxx);

    // Plane 1
    x = pl->minx + 1;

    if (x > pl->maxx)
        return;

    outp(SC_INDEX + 1, 3 << ((x & 1) << 1));

    do
    {
        if (pl->top[x] > pl->bottom[x])
        {
            x += 2;
            continue;
        }

        dc_yh = pl->bottom[x];
        dc_yl = pl->top[x];
        dc_x = x;

        skyfunc();

        x += 2;
    } while (x <= pl->maxx);

}


void R_DrawSkyFlat(visplane_t *pl)
{
    int x;

    /* the sky of the modes that can is painted row by row: the MDA has no
       flat span renderer, so its sky is always painted here */
    if (flatskyrows)
    {
        R_DrawSkyFlatRows(pl);
        return;
    }

    dc_color = SKYFLATCOLOR;

    for (x = pl->minx; x <= pl->maxx; x++)
    {
#if defined(MODE_CGA16) || defined(MODE_CVB)
        if (detailshift == DETAIL_HIGH)
            if (x & 1)
                continue;
#endif

#if defined(MODE_CGA512)
        switch (detailshift)
        {
        case DETAIL_HIGH:
            if (x & 3)
                continue;
            break;
        case DETAIL_LOW:
            if (x & 1)
                continue;
            break;
        }
#endif

        dc_yl = pl->top[x];
        dc_yh = pl->bottom[x];

        if (dc_yl > dc_yh)
            continue;
        dc_x = x;

        skyfunc();
    }
}
