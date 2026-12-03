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
//	Refresh, visplane stuff (floor, ceilings).
//

#ifndef __R_PLANE__
#define __R_PLANE__

#include "r_data.h"

// Visplane related.
extern short *lastopening;

extern short floorclip[SCREENWIDTH];
extern short ceilingclip[SCREENWIDTH];

extern fixed_t yslope[SCREENHEIGHT];
extern fixed_t distscale[SCREENWIDTH];

void R_ClearPlanes(void);
void R_ClearPlanesFlat(void);

void R_MapPlane(int y);
void R_MapPlaneFlat(int y);

void R_DrawPlanes(void);

/* the textured visplanes of the planar modes painted row by row, one plane
   of the video at a time; it needs the renderer of the spans of the mode
   for the frames that overflow the pool of the spans of the rows */
void R_DrawPlanesRows(void);
void R_SetupPlanarRows(void (*fallback)(void));

void R_DrawPlanesFlatter(void);
void R_DrawPlanesFlatterLow(void);
void R_DrawPlanesFlatterPotato(void);
void R_DrawPlanesFlatterText8050(void);
void R_DrawPlanesFlatterText8025(void);
void R_DrawPlanesFlatterText4025(void);
void R_DrawPlanesFlatterText4050(void);
void R_DrawPlanesFlatterTextMDA(void);
void R_DrawPlanesFlatterBackbuffer(void);
void R_DrawPlanesFlatterLowBackbuffer(void);
void R_DrawPlanesFlatterPotatoBackbuffer(void);
void R_DrawPlanesFlatterVBE2(void);
/* color of the palette standing for the texture of the sky, used by the
   modes with a flat sky */
#define SKYFLATCOLOR 220

/* attribute of the cells of the sky of the text modes, of the same shade as
   the sky of the other modes: the text modes do not translate it with the
   palette, the sky of them is always of this attribute */
#define SKYTEXTATTR 6

void R_DrawSky(visplane_t *pl);
void R_DrawSkyFlat(visplane_t *pl);

void R_DrawSkyFlatPlanar(visplane_t *pl);
void R_DrawSkyFlatPlanarLow(visplane_t *pl);

visplane_t * R_FindPlane(fixed_t height, fixed_t prevheight, int picnum, int lightlevel);
visplane_t * R_CheckPlane(visplane_t *pl, int start, int stop);

#endif
