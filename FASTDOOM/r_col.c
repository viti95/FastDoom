/*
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
//	The wall renderers of the kept view columns -- two of them in this file:
//	the four-columns-at-a-time renderer for DETAIL_HIGH (Ken Silverman's idea
//	from issue #143, "you render 4 vertical wall lines simultaneously") and the
//	two-columns-at-a-time renderer for DETAIL_LOW (same idea, keeping two view
//	bytes per pixel).
//
//	The bookkeeping of the kept columns is the same for both, which is why they
//	are here together: the group state is shared, and the frame renderer's shape
//	(the group's columns, the view pixel bytes, the asm renderer's slots and its
//	mid-row loops) is set by R_SetupColumn4() and R_SetupColumn2(), which drop
//	the previous frame's kept columns.  The kept columns point into the WAD
//	cache, which the seg loops purge when they take a lump, so every such loop
//	hands the kept columns to the view first, with R_FLUSH_COLUMNS4() and
//	R_FLUSH_COLUMNS2(), which test colp, the number of kept columns.  When the
//	requested wall/sprite quad option, the planar modes, the kept-column
//	renderers or the one-column full renderers are in use, the previous frame's
//	kept columns are dropped with R_RESET_COLUMNS4() and R_RESET_COLUMNS2().
//
//	The mid rows of a group live in the asm renderer files, col2.asm and
//	col4.asm, which draw a group with one light table and one step using machine
//	registers, MMX registers and SSE2 instructions; r_main.c picks the loop for a
//	CPU, just as it picks the renderers for a mode.
//
//	The VGA planar modes keep four adjacent pixels of a view row in the four
//	planes of one VRAM byte, so the four DETAIL_HIGH view columns are the four
//	planes of one byte, and the two DETAIL_LOW view columns are two of those
//	planes.  The mid rows of a group in the C file write one VRAM byte at a time,
//	naming the sequencer's plane mask for the view pixels being written.
*/

#include "doomdef.h"
#include "options.h"
#include "i_system.h"
#include "r_local.h"
#include "r_col2.h"
#include "r_col4.h"
#include "v_video.h"
#include "doomstat.h"

#if defined(USE_COLUMNSPLANAR)
#include <conio.h>      /* outp -- the VGA sequencer plane mask */
#endif

#if (defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT) || defined(USE_COLUMNSPLANAR)) \
    && !defined(MODE_CGA16) && !defined(MODE_CVB) && !defined(MODE_CGA512)

/* the view address of view row y and view column x; the view columns are counted
   in bytes of the view, whose count depends on the detail (shift): DETAIL_HIGH
   keeps one view byte per pixel, DETAIL_LOW two, and the VGA planar modes pack
   four screen pixels into one row byte, so the view column number is taken as a
   quarter (DETAIL_HIGH) or a half (DETAIL_LOW) of x */
#if defined(MODE_VBE2_DIRECT)
#define COL_ROW(y) (destview + MulScreenWidth(y))
#define COL_COL(x, shift) ((x) << (shift))
#elif defined(USE_COLUMNSPLANAR)
#define COL_ROW(y) (destview + (unsigned long)(ylookup[(y)]))
#define COL_COL(x, shift) ((x) >> (shift))
#else
#define COL_ROW(y) (ylookup[(y)])
#define COL_COL(x, shift) (columnofs[(x)])
#endif

/* the stride between adjacent view rows for the columns of a group sharing one
   row byte: in bytes of a view row (planar VGA packs four planes into one row
   byte, so the stride is a quarter row), the plane mask named for view column x,
   and one VRAM byte written per row */
#if defined(USE_COLUMNSPLANAR)
#define COL_STRIDE (SCREENWIDTH >> 2)
#define COL_MASK(x) ColPlaneMask(x)
#else
#define COL_STRIDE SCREENWIDTH
#define COL_MASK(x) 0
#endif

/* the sequencer ports used to select which planes of a VRAM row byte a write
   reaches: the index port, the plane-mask port, and the mask enabling all four
   planes */
#if defined(USE_COLUMNSPLANAR)
#define SC_INDEX 0x3C4
#define SC_MASK (SC_INDEX + 1)
#define COL_PLANES 0x0f

/* the sequencer plane mask for view column x: the number of planes a view pixel
   occupies at this detail -- one at DETAIL_HIGH, two at DETAIL_LOW */
static int ColPlaneMask(int x);
#endif

/* view rows must come in units of four screen pixels so a group is one 32-bit
   store of a row in the backbuffer modes, and in units of four pixels of a row
   byte in the VGA planar modes -- this fails to compile if SCREENWIDTH is not a
   multiple of four */
typedef char colscreenswidthaligned[(SCREENWIDTH % 4 == 0) ? 1 : -1];

/*
 * The format of the texture position of a row.
 *
 * The assembly renderers of the modes keep the position and the step of a row in
 * seven significant bits and 25 fraction bits, not in the FRACBITS of the C
 * renderers of r_draw.c:
 *
 *     ecx = dc_iscale << 9                        ; the step of a row
 *     edx = (dc_texturemid + (dc_yl - centery) * dc_iscale) << 9
 *     ebx = edx >> 25                             ; the texel, "shr"
 *
 * The row texel runs 0 to 127 -- "the graphics wrap vertically at 128 pixels"
 * in the asm source -- and is pulled from the position with a logical shift; a
 * signed shift would name bytes before the texture column.  The position advances
 * by the step once per row and wraps at 32 bits, as the asm renderers walk it.
 */
#define COL_FRACSH 25

/* the position of the first row of a column, of dc_yl */
#define COL_SEEDAT(mid, y, step) \
    (fixed_t)(((mid) + ((y) - centery) * (step)) << 9)

/* the step of a row */
#define COL_STEP(step) \
    (fixed_t)((step) << 9)

/* the texel of a row, of seven bits which are not signed */
#define COL_TEXEL(frac) \
    ((int)(((unsigned int)(frac)) >> COL_FRACSH))

typedef struct
{
    byte *source;
    lighttable_t *colormap;
    fixed_t step;
    int mid;
    int top;
    int bottom;
} colslot_t;

/* Draw a run of rows for one view column: dest points at its first row and frac
   is that row's texel position, advanced by fracstep each row.  Three writers use
   it -- one pixel per row in DETAIL_HIGH byte mode, two bytes per row in
   DETAIL_LOW, and the VGA planar plane writers.  dest advances to the next row by
   stride, and mask is the VGA sequencer's plane mask; the byte-mode writers
   ignore it. */
typedef void (*colrun_t)(const byte *source, const lighttable_t *map,
                         fixed_t frac, fixed_t fracstep, byte *dest,
                         int count, int stride, int mask);

/* The kept columns, held in twenty-four groups; a group holds two columns at
   DETAIL_LOW or four at DETAIL_HIGH -- at DETAIL_HIGH those are the four bytes of
   one view row byte (the four VGA planar planes packed into it), at DETAIL_LOW two
   of its plane pairs.  One group holds a seg's upper-tier columns, one its lower
   tier, and one each column (post) of a masked wall; the columns of a group are
   adjacent in x, and the group's band spans the view rows its columns show.  Nearer
   segs keep more tiers and posts, so more groups at once; posts of a masked wall
   column beyond the group count are drawn one at a time.

   Kept columns of groups requested before a group -- same view x and touching rows
   -- are handed to the view before that group's columns are drawn, as the seg loops
   draw them. */
#define COL_GROUP 24
#define COL_GSLOT 4

/* The mid-row renderer's slots for a group, in the asm files col2.asm and
   col4.asm: the group to draw is copied here, leftmost column first.  The group's
   x, first row and row count go in col2x/col2y/col2rows and col4x/col4y/col4rows,
   written by the file before it calls the loop.  The renderer reads no rows from the
   slots -- the rows come from the group's own slots. */
colslot_t col2slots[2];
colslot_t col4slots[4];
int col2x;
int col2y;
int col2rows;
int col4x;
int col4y;
int col4rows;

/* number of kept view columns across both of the file's two renderers; the seg
   loops' flush macros test it */
int colp;

/* The mid-row loops of a group, in the asm files: one for a group sharing a single
   light table and step, one for a group whose columns each have their own source,
   table and step; the four bytes of a view row are written with one 32-bit store.
   Machine registers by default, MMX registers on MMX CPUs, SSE2 on the Pentium 4 --
   r_main.c sets these pointers from its CPU switch. */
#if defined(USE_COLUMNSPLANAR)
/* the C-file mid-row loop for the planar modes: one VRAM byte of a view row
   written at a time, for both the four-column (DETAIL_HIGH) and two-column
   (DETAIL_LOW) groups, in the single-table/single-step and per-column-source
   variants -- so both details share the same two mid-row loop pointers */
static void R_DrawPlanarMid(void);
static void (*col2midfunc)(void) = R_DrawPlanarMid;
static void (*col2midallfunc)(void) = R_DrawPlanarMid;
static void (*col4midfunc)(void) = R_DrawPlanarMid;
static void (*col4midallfunc)(void) = R_DrawPlanarMid;
#else
void (*col2midfunc)(void) = R_DrawColumns2Mid;
void (*col2midallfunc)(void) = R_DrawColumns2MidAll;
void (*col4midfunc)(void) = R_DrawColumns4Mid;
void (*col4midallfunc)(void) = R_DrawColumns4MidAll;
#endif

/* State of the kept-columns groups.  Columns are buffered into groups while the
   frame renders, and the setup drops any groups kept from the previous frame. */

/* dc_x of a group's first column, and how many of its columns are kept */
static int slotx[COL_GROUP];
static int pending[COL_GROUP];

/* a group's request order, assigned when it opens -- the lower number kept the
   columns requested first; gcount is how many groups have opened */
static int gseq[COL_GROUP];
static int gcount;

/* list of the groups that keep columns, nglist of them; a group leaves the list
   once its kept columns are taken */
static int glist[COL_GROUP];
static int nglist;

/* the group of the column being requested, while the groups requested before it
   are handed to the view; its clash is not ended by its own turn.

   gmask has a bit set per group that keeps columns; when none is free the lowest
   such group is taken -- the view's segs ask for more tiers and posts than the
   renderer has groups. */
static int busy;
static unsigned int gmask;

/* a group's row bands: bandtop/bandbot are the common band its columns share
   (highest top to lowest bottom); rowtop/rowbot are the union of the rows its
   columns touch (lowest top to highest bottom) */
static int bandtop[COL_GROUP];
static int bandbot[COL_GROUP];
static int rowtop[COL_GROUP];
static int rowbot[COL_GROUP];

/* the kept-columns groups' slots, COL_GSLOT each; the two-column renderer uses a
   group's first two */
static colslot_t groupslot[COL_GROUP][COL_GSLOT];

/* the frame renderer's shape, written at setup: a group's column count and the
   view bytes per pixel, the group alignment (how many columns per group); the asm
   renderer's slots and variables; its mid-row loop pointers, set by r_main.c from
   its CPU switch; and the writer of one view column's row run at this detail */
static int gslot;
static int alignmask;
static int shift;
static int planes;
#if defined(USE_COLUMNSPLANAR)
/* the sequencer plane mask for each column number of a group -- the planes a view
   pixel occupies at the renderer's detail */
static unsigned int planemask[COL_GSLOT];

/* the group's columns the mid-row renderer keeps; when no columns are kept the
   plane mask is not touched */
static int renderCols;
#endif
static colslot_t *renderSlots;
static int *renderX;
static int *renderY;
static int *renderRows;
static void (**renderMid)(void);
static void (**renderMidAll)(void);
static colrun_t renderRun;

/* alignment of the groups' first view column: a group starting at x is aligned
   when ((x + alignx) & alignmask) == 0 */
static int alignx;

/* group (g)'s bit in gmask -- set when its kept columns open, cleared once drawn */
#define COL_BIT(g) (1u << (g))

/* The byte renderers index a light table by adding the source byte to the low byte
   of the table address ("mov al,[eax]"), which indexes correctly only when the
   table starts at a 256-byte-aligned address -- as the game's tables do.  COL_MAP
   masks the pointer so every mode indexes the pixel the same way. */
#define COL_MAP(map) ((lighttable_t *)((unsigned long)(map) & ~0xffUL))

/* the group's band rows, used to match the requested column against the group */
#if defined(USE_COLUMNSPLANAR)
#define COL_BANDLOW(g) rowtop[g]
#define COL_BANDHIGH(g) rowbot[g]
#else
#define COL_BANDLOW(g) bandtop[g]
#define COL_BANDHIGH(g) bandbot[g]
#endif

/* Buffer the requested column into group (g)'s slot at its pending count, opening
   the group if it kept none; (x) is the column's view x.  Extend the group's common
   band (bandtop/bandbot) and union band (rowtop/rowbot) to include its rows. */
#define COL_STORE(g, map, x)                                          \
    do {                                                              \
        colslot_t *col = groupslot[g] + pending[g];                   \
                                                                      \
        col->source = dc_source;                                      \
        col->colormap = (map);                                        \
        col->step = dc_iscale;                                        \
        col->mid = dc_texturemid;                                     \
        col->top = dc_yl;                                             \
        col->bottom = dc_yh;                                          \
                                                                      \
        if (!(gmask & COL_BIT(g)))                                    \
        {                                                             \
            /* the group opens: assign its request order and join the       \
            kept-columns group list */       \
            gmask |= COL_BIT(g);                                      \
            gseq[g] = ++gcount;                                       \
            glist[nglist++] = g;                                      \
                                                                      \
            bandtop[g] = rowtop[g] = dc_yl;                           \
            bandbot[g] = rowbot[g] = dc_yh;                           \
            slotx[g] = (x);                                           \
            pending[g] = 1;                                           \
        }                                                             \
        else                                                          \
        {                                                             \
            if (dc_yl > bandtop[g])                                   \
                bandtop[g] = dc_yl;                                   \
            if (dc_yh < bandbot[g])                                   \
                bandbot[g] = dc_yh;                                   \
            if (dc_yl < rowtop[g])                                    \
                rowtop[g] = dc_yl;                                    \
            if (dc_yh > rowbot[g])                                    \
                rowbot[g] = dc_yh;                                    \
                                                                      \
            pending[g]++;                                             \
        }                                                             \
                                                                      \
        /* one more view column kept, \
        the group loops unchanged */                                          \
        colp++;                                                       \
    } while (0)

/* true when the requested column continues group (g): its view x is the column
   right after the group's kept columns, and its rows reach into the group's band
   (COL_BANDLOW..COL_BANDHIGH) -- so it joins the group's four-bytes-per-row loop.
   COL_MID says whether the group shares one light table, step and source (the two
   mid-row loop shapes).  Tested over the list of kept-columns groups.

   The band is COL_BANDLOW()/COL_BANDHIGH(): the common band all columns share in
   the four-bytes-per-row modes, the union of the columns' rows in VGA planar mode,
   where the mid-row renderer names the plane mask per column.

   For far walls whose columns are narrow, the all-columns band can be empty, so no
   column joins the group and each is drawn alone: in planar mode the union band is
   used instead, and the column's rows are written under the group's plane mask. */
#define COL_MATCH(g)                                                       \
    (dc_x == slotx[g] + pending[g]                                         \
     && dc_yl <= COL_BANDHIGH(g) && dc_yh >= COL_BANDLOW(g))

/* true when the requested column's pixels fall in a column of group (g) at the same
   view x with touching rows, so the two groups must be drawn one after the other --
   the nearer seg (requested last) drawn last.  The two tiers of one seg stack their
   rows (the seg loops request the top tier before the bottom), so two groups holding
   rows of one view column do not touch.  Tested over the kept-columns groups. */
#define COL_CLASH(g)                                                       \
    (dc_x >= slotx[g] && dc_x < slotx[g] + pending[g]                      \
     && dc_yl <= rowbot[g] && dc_yh >= rowtop[g])

/* true when groups (g) and (o) both keep a column at the same view x with touching
   rows; the group (o) with the lower request order has its kept columns handed to
   the view first -- it came from the farther seg, and a seg's top-tier wall is
   drawn under its bottom-tier wall */
#define COL_CLASH2(g, o)                                                       \
    (slotx[o] < slotx[g] + pending[g] && slotx[g] < slotx[o] + pending[o]      \
     && rowtop[o] <= rowbot[g] && rowtop[g] <= rowbot[o])

/* true when group column (i) shares the renderer's leftmost column's light table
   and step -- what a single-texture seg gives.  The mid-row loop walks the columns
   with the leftmost column's table and step, reading each source on its own, so a
   wall spanning more than one lump, not parallel to the view, or wrapping still
   fits the four-bytes-per-row loop.  Since the table/step comparisons are
   transitive, testing against the leftmost column groups the columns that share
   table, step and source. */
#define COL_MID(i)                                                             \
    (renderSlots[0].colormap == renderSlots[i].colormap                        \
     && renderSlots[0].step == renderSlots[i].step)

/* draw the group's mid-row columns at view x, rows ylo..yhi, with the asm file's
   (func), which reads the renderer's slots and the x, y and row count set here */
#define COL_DRAW(x, ylo, yhi, func) \
    do {                            \
        *renderX = (x);             \
        *renderY = (ylo);           \
        *renderRows = (yhi) - (ylo) + 1; \
        (func)();                   \
    } while (0)

#if !defined(USE_COLUMNSPLANAR)
/* a run of rows of one view column, one byte per pixel -- DETAIL_HIGH. */
static void R_DrawRunByte(const byte *source, const lighttable_t *map,
                          fixed_t frac, fixed_t fracstep, byte *dest,
                          int count, int stride, int mask)
{
    (void)mask;

    do
    {
        *dest = map[source[COL_TEXEL(frac)]];
        frac += fracstep;
        dest += stride;
    } while (--count);
}

/* a run of rows of one view column, two bytes per pixel -- DETAIL_LOW: each row's
   light-table byte is written to both bytes, as the low-detail renderers write the
   two pixels of a row. */
static void R_DrawRunWord(const byte *source, const lighttable_t *map,
                          fixed_t frac, fixed_t fracstep, byte *dest,
                          int count, int stride, int mask)
{
    (void)mask;

    do
    {
        unsigned int px = map[source[COL_TEXEL(frac)]];

        *(unsigned short *)dest = (unsigned short)(px | (px << 8));
        frac += fracstep;
        dest += stride;
    } while (--count);
}
#else
/* A run of rows for one view column in VGA planar mode: the sequencer's plane
   mask names which of the four planes the pixel writes, so one byte of the row is
   written and the neighbouring pixels of that row byte are left untouched.  The
   mask is set for the whole run and restored to all planes afterwards. */
static void R_DrawRunPlanar(const byte *source, const lighttable_t *map,
                            fixed_t frac, fixed_t fracstep, byte *dest,
                            int count, int stride, int mask)
{
    outp(SC_MASK, mask);

    do
    {
        *dest = map[source[COL_TEXEL(frac)]];
        frac += fracstep;
        dest += stride;
    } while (--count);

    outp(SC_MASK, COL_PLANES);
}
#endif

/* Draw one column a row at a time over all its rows, using the detail's run
   writer; in VGA planar mode the write names the column's plane mask. */
static void R_DrawColumnAll(const colslot_t *col, int x)
{
    /* all the column's rows, as the seg loops ask for them */
    renderRun(col->source, col->colormap,
              COL_SEEDAT(col->mid, col->top, col->step),
              COL_STEP(col->step),
              COL_ROW(col->top) + COL_COL(x, shift),
              col->bottom - col->top + 1,
              COL_STRIDE, COL_MASK(x));
}

/* The rows [top, ylo) and (yhi, bottom] of a column in a group whose columns are
   not all the same height, drawn a row at a time with the position walked from the
   column's first row; in VGA planar mode the write names the column's plane mask.

   In planar mode the mid-row renderer draws the group's band rows with the plane
   mask named per row, so only this column's edge rows are drawn here, a row at a
   time. */
#if !defined(USE_COLUMNSPLANAR)
static void R_DrawColumnEdges(const colslot_t *col, int x, int ylo, int yhi)
{
    fixed_t fracstep = COL_STEP(col->step);
    fixed_t seed = COL_SEEDAT(col->mid, col->top, col->step);
    int top = col->top;
    int bottom = col->bottom;

    if (top < ylo)
        renderRun(col->source, col->colormap, seed, fracstep,
                  COL_ROW(top) + COL_COL(x, shift), ylo - top,
                  COL_STRIDE, COL_MASK(x));

    if (bottom > yhi)
    {
        int y = yhi + 1;

        renderRun(col->source, col->colormap, seed + (y - top) * fracstep,
                  fracstep, COL_ROW(y) + COL_COL(x, shift), bottom - y + 1,
                  COL_STRIDE, COL_MASK(x));
    }
}
#endif

/* Draw a group's columns (slot) at view x over the band rows ylo..yhi.  In byte
   mode the edge rows of columns that miss the band are written one column at a
   time and the rows every column shares go out as one 32-bit store per row; in
   VGA planar mode renderMid does the work, naming each write's plane mask. */
static void R_DrawColumns(int x, colslot_t *slot, int ylo, int yhi)
{
#if defined(USE_COLUMNSPLANAR)
    /* In VGA planar mode renderMid draws the band rows ylo..yhi, naming each
       column's plane mask for the rows it shows, so edge pixels go out one column
       at a time and planes no column shows are left untouched.  The slot argument
       is unused here. */
    (void)slot;

    COL_DRAW(x, ylo, yhi, *renderMid);
#else
    int equal = 1;
    int i;

    /* ylo is the group's highest top and yhi its lowest bottom, so [ylo, yhi] is
       the band every column shares; the test finds any column that leaves it.

       'equal' marks a group of one height -- a wall between two floors, say --
       which has no edge rows at all. */
    for (i = 0; i < gslot; i++)
        if (slot[i].top != ylo || slot[i].bottom != yhi)
            equal = 0;

    if (!equal)
    {
        /* the columns' edge rows; their band rows are drawn below */
        for (i = 0; i < gslot; i++)
            R_DrawColumnEdges(slot + i, x + i, ylo, yhi);
    }

    /* the rows every column of the group shares, going out as one 32-bit store per
       row: renderMid draws the whole group at once when its columns share a light
       table and step, renderMidAll otherwise, each column keeping its own table,
       step and source. */
    for (i = 1; i < gslot; i++)
        if (!COL_MID(i))
            break;

    if (i == gslot)
        COL_DRAW(x, ylo, yhi, *renderMid);
    else
        COL_DRAW(x, ylo, yhi, *renderMidAll);
#endif
}

#if defined(USE_COLUMNSPLANAR)

/* The VGA sequencer's plane mask for view column x: DETAIL_HIGH names the one
   plane of the pixel, DETAIL_LOW a pair.  The mask is (1<<planes)-1 shifted to
   the plane the column's position within the row byte names. */
static int ColPlaneMask(int x)
{
    return (int)(((1 << planes) - 1) << (planes * (x & ((1 << shift) - 1))));
}

/* Cap on how many rows are sampled for pixel colors to pick the video write
   strategy. */
#define COL_PROBE 4

/* The planar renderer's per-column state for a group, filled when the colors are
   probed: each column's source and light table, the texture position of its top
   row, its step, the view rows it shows and its plane mask.

   Drawing seeds the top row's position, then loops the group's rows walking each
   position. */
static const byte *plsrc[COL_GSLOT];
static const lighttable_t *plmap[COL_GSLOT];
static fixed_t plfrac[COL_GSLOT];
static fixed_t plstep[COL_GSLOT];
static int pltop[COL_GSLOT];
static int plbot[COL_GSLOT];
static unsigned int plmask[COL_GSLOT];

/* Draw the group's columns one at a time: for each, name its plane mask and write
   all its rows, one masked byte per row.  The mask is set per column and restored
   to all planes at the end. */
static void R_DrawPlanarCols(void)
{
    byte *dest;
    fixed_t frac;
    fixed_t step;
    const byte *source;
    const lighttable_t *map;
    unsigned int cur;
    int n = renderCols;
    int rows;
    int i;

    cur = COL_PLANES;
    outp(SC_MASK, (int)cur);

    for (i = 0; i < n; i++)
    {
        source = plsrc[i];
        map = plmap[i];
        step = plstep[i];
        frac = plfrac[i];
        rows = plbot[i] - pltop[i] + 1;

        dest = COL_ROW(pltop[i]) + COL_COL(*renderX + i, shift);

        cur = plmask[i];
        outp(SC_MASK, (int)cur);

        while (rows-- > 0)
        {
            *dest = map[source[COL_TEXEL(frac)]];
            frac += step;
            dest += COL_STRIDE;
        }
    }

    if (cur != COL_PLANES)
        outp(SC_MASK, COL_PLANES);
}

/* Draw the group row by row.  Both SC_MASK port writes and VRAM byte writes are
   costly, so for each row the showing columns' plane masks are OR'd and their colors
   compared: when they share one color the columns go out as a single masked byte
   write, otherwise they split into runs of equal color, each run getting its own mask
   and write.  SC_MASK is rewritten only when it changes, so rows of few colors cost
   the fewest port writes. */
static void R_DrawPlanarRows(void)
{
    fixed_t frac[COL_GSLOT];
    byte *dest;
    unsigned int cur;
    unsigned int m;
    byte c0;
    int n = renderCols;
    int rows = *renderRows;
    int y = *renderY;
    int same;
    int k;
    int i;

    /* Seed each column's texture position for this row: its top row's position
       advanced by the rows down to y, wrapped at 32 bits. */
    for (i = 0; i < n; i++)
        frac[i] = (fixed_t)((unsigned int)plfrac[i]
                    + (unsigned int)(y - pltop[i]) * (unsigned int)plstep[i]);

    cur = COL_PLANES;
    outp(SC_MASK, (int)cur);

    dest = COL_ROW(y) + COL_COL(*renderX, shift);

    for (k = 0; k < rows; k++, y++, dest += COL_STRIDE)
    {
        m = 0;
        c0 = 0;
        same = 1;

        /* take the colors of the columns showing at this row and OR their plane
           masks together, noting whether they all share one color */
        for (i = 0; i < n; i++)
        {
            if (y >= pltop[i] && y <= plbot[i])
            {
                byte c = plmap[i][plsrc[i][COL_TEXEL(frac[i])]];

                if (m == 0)
                    c0 = c;
                else if (c != c0)
                    same = 0;

                m |= plmask[i];
            }
        }

        if (m)
        {
            if (cur != m)
            {
                cur = m;
                outp(SC_MASK, (int)m);
            }

            if (same)
            {
                /* one color for the whole row: a single VRAM byte write */
                
                *dest = c0;
            }
            else
            {
                /* not one color: split the columns into runs of equal color, each run's
                   pixels written with one masked VRAM byte; runs sharing a mask skip the
                   SC_MASK write. */
                int j = 0;

                while (j < n)
                {
                    unsigned int mr = 0;
                    byte cr;

                    while (j < n && !(y >= pltop[j] && y <= plbot[j]))
                        j++;

                    if (j >= n)
                        break;

                    cr = plmap[j][plsrc[j][COL_TEXEL(frac[j])]];
                    mr = plmask[j];
                    j++;

                    while (j < n && y >= pltop[j] && y <= plbot[j]
                           && plmap[j][plsrc[j][COL_TEXEL(frac[j])]] == cr)
                    {
                        mr |= plmask[j];
                        j++;
                    }

                    if (cur != mr)
                    {
                        cur = mr;
                        outp(SC_MASK, (int)mr);
                    }

                    *dest = cr;
                }
            }
        }

        for (i = 0; i < n; i++)
            frac[i] += plstep[i];
    }

    if (cur != COL_PLANES)
        outp(SC_MASK, COL_PLANES);
}

/* Draw a group's rows in the planar modes -- four columns at DETAIL_HIGH, two at
   DETAIL_LOW.  It seeds the per-column planar state, then probes up to COL_PROBE
   rows spread over the group to see how uniform the colors are: if at least three
   quarters of the probed rows are a single color it uses the row renderer
   (R_DrawPlanarRows, one masked write per row), otherwise the column renderer
   (R_DrawPlanarCols, one column at a time).  The probe is cheap and saves the many
   small writes the slow ISA bus makes costly. */
static void R_DrawPlanarMid(void)
{
    colslot_t *slot = renderSlots;
    unsigned int eq = 0;
    unsigned int probe = 0;
    int n = renderCols;
    int rows = *renderRows;
    int y = *renderY;
    int span;
    int i;

    /* copy the group's columns into the planar state, seeding each one's texture
       position at its top row */
    for (i = 0; i < n; i++)
    {
        plsrc[i] = slot[i].source;
        plmap[i] = slot[i].colormap;
        plstep[i] = COL_STEP(slot[i].step);
        plfrac[i] = COL_SEEDAT(slot[i].mid, slot[i].top, slot[i].step);
        pltop[i] = slot[i].top;
        plbot[i] = slot[i].bottom;
        plmask[i] = planemask[i];
    }

    /* probe a few rows spread over the group, taking the pixel colors and counting
       the rows that come out a single color */
    span = (rows > COL_PROBE) ? rows / COL_PROBE : 1;

    for (; probe < COL_PROBE && y <= *renderY + rows - 1; y += span)
    {
        unsigned int m = 0;
        byte c0 = 0;
        int same = 1;

        for (i = 0; i < n; i++)
        {
            if (y >= pltop[i] && y <= plbot[i])
            {
                byte c = plmap[i][plsrc[i][COL_TEXEL((fixed_t)((unsigned int)plfrac[i]
                          + (unsigned int)(y - pltop[i]) * (unsigned int)plstep[i]))]];

                if (m == 0)
                    c0 = c;
                else if (c != c0)
                    same = 0;

                m |= plmask[i];
            }
        }

        probe++;

        if (m && same)
            eq++;
    }

    /* if at least three quarters of the probed rows are a single color, the row loop
       (R_DrawPlanarRows) wins; otherwise the column loop (R_DrawPlanarCols) writes
       one column at a time, costing more video and port writes */
    if (probe && eq * 4 >= probe * 3)
        R_DrawPlanarRows();
    else
        R_DrawPlanarCols();
}

#endif

#if defined(USE_COLUMNSPLANAR)

/*
 * Planar renderer for the VGA planar modes: the FULL PLANAR option for walls,
 * sprites and player sprites.  R_SetupVGAFuncs in r_main.c selects it from the
 * wall, sprite and psprite renderer switches, at DETAIL_HIGH and DETAIL_LOW.
 * R_DrawSprite and R_DrawPSprite in r_things.c flush the buffered sprite and
 * player-sprite columns at the end of every sprite, and R_RenderPlayerView in
 * r_main.c flushes the player sprites at the end of the frame.
 *
 * Pure C (no ASM).  It buffers the wall, sprite and player-sprite columns in
 * groups of four at DETAIL_HIGH and two at DETAIL_LOW: R_DrawColumnPlanarWall()
 * is the column function of the wall, sprite and psprite seg loops and buffers
 * the view's columns; R_FlushPlanarWall() then hands the buffered columns to
 * VRAM plane by plane -- each pass enables one plane in SC_MASK and draws that
 * plane's columns from the top row to the bottom row.
 *
 * FULL QUAD (R_DrawColumnPlanarQuad) flushes the same buffer with 32-bit VRAM
 * stores instead of byte stores; every store, and every fallback and cap byte
 * store, is masked to exactly one plane (SC_MASK gets one plane per pass, never
 * more), so no write ever spans two planes.  All of this code is C89.
 *
 * On the ISA bus of a 386/486 both the SC_MASK port writes and the VRAM pixel
 * copies are slow, so VRAM writes are minimized: a wall costs only four mask
 * port writes at DETAIL_HIGH and two at DETAIL_LOW -- instead of one port write
 * per column for the old kept-columns-4x quad renderer, which wrote one VRAM
 * byte per row of each four-column group.
 *
 * The buffered columns are handed to VRAM by the flush macros R_FLUSH_COLUMNS4()
 * and R_FLUSH_COLUMNS2() in the two headers, in the same way as the frame
 * renderer's kept quad columns.
 *
 * DETAIL_POTATO does not exist here: the wall seg loops take the normal
 * renderer, with R_SetupVGAFuncs in r_main.c choosing R_DrawColumnPotato and
 * R_DrawColumnPotatoFastLEA.
 */

/* A buffered wall column of the planar renderer: its texture source, its light
   table, the texture position of its top row, its per-row step, the VRAM address
   of its top row in the view, and its number of view rows.  R_FlushPlanarWall
   reads each one when it flushes the columns R_DrawColumnPlanarWall buffered. */
typedef struct
{
    byte *source;
    lighttable_t *map;
    fixed_t frac;
    fixed_t step;
    byte *dest;
    int rows;
    int yl;
} planarwallcol_t;

/* Number of wall columns the planar renderer buffers: the view is 320 columns
   wide and the wall seg loops split each column into tiers (texture middle, top
   and bottom), so the buffer holds all the columns of a wall for one flush --
   more columns than the kept-columns masked flush takes per group. */
#define PLANARWALL_COLS 1024

/* Number of wall columns buffered per phase region: at DETAIL_HIGH the 320 view
   columns split into four phases of 80, at DETAIL_LOW the 160 columns split into
   two phases of 80; the region holds more columns than the kept-columns masked
   flush takes per group. */
#define PLANARWALL_PHASE_COLS (PLANARWALL_COLS / 4)

/* The buffered wall columns, in one region of PLANARWALL_PHASE_COLS entries per
   phase of the frame's detail, and the number buffered in each phase.
   R_DrawColumnPlanarWall fills a phase region and R_FlushPlanarWall hands that
   region to VRAM, one phase region drawn at a time. */
static planarwallcol_t planarwallcols[PLANARWALL_COLS];
static int planarwallcount[4];
/* Flush strategy for the buffered columns: 1 = FULL QUAD (32-bit stores, one
   plane per pass), 0 = FULL PLANAR (byte stores). */
static int planarwallquad;

/* The column function of the planar renderer: buffers the requested wall, sprite
   and psprite column (groups of four at DETAIL_HIGH, two at DETAIL_LOW) for
   R_FlushPlanarWall to draw plane by plane. */
static void R_BufferPlanarColumn(void)
{
    int p;
    int n;

    /* no rows: the seg loops ask for tiers of a seg that are not visible */
    if (dc_yl > dc_yh)
        return;

    /* the view column's phase: four phases at DETAIL_HIGH (one plane written per
       column), two at DETAIL_LOW (a pair of planes written per column) */
    if (detailshift == DETAIL_LOW)
        p = dc_x & 1;
    else
        p = dc_x & 3;

    n = planarwallcount[p];

    if (n >= PLANARWALL_PHASE_COLS)
    {
        /* buffer full: hand the buffered frame and wall columns to VRAM, the frame
           renderer's quad kept columns first */
        R_FLUSH_COLUMNS4();
        n = 0;
    }

    {
        planarwallcol_t *col = planarwallcols + p * PLANARWALL_PHASE_COLS + n;

        /* the fields the flush reads: texture source, light table, seeded texture
           position of the top row (top rows below the view centre times the row
           step), the row step, the VRAM address of the top row (its view row from
           ylookup, shifted by the detail shift), and its view rows */
        col->source = dc_source;
        col->map = COL_MAP(dc_colormap);
        col->frac = COL_SEEDAT(dc_texturemid, dc_yl, dc_iscale);
        col->step = COL_STEP(dc_iscale);
        col->dest = COL_ROW(dc_yl)
                  + COL_COL(dc_x, (detailshift == DETAIL_LOW) ? 1 : 2);
        col->rows = dc_yh - dc_yl + 1;
        col->yl = dc_yl;
    }

    planarwallcount[p] = n + 1;
}

/* Column function of the FULL PLANAR option: buffers the wall columns;
   R_FlushPlanarWall hands them to VRAM plane by plane with one-byte stores. */
void R_DrawColumnPlanarWall(void)
{
    planarwallquad = 0;
    R_BufferPlanarColumn();
}

/* Column function of the FULL QUAD option: buffers the columns like
   R_DrawColumnPlanarWall; R_FlushPlanarWall writes them with 32-bit stores,
   one plane per pass. */
void R_DrawColumnPlanarQuad(void)
{
    planarwallquad = 1;
    R_BufferPlanarColumn();
}

/* Writes `rows` bytes of one buffered column to VRAM starting at view row
   `rowstart`: seeds the texture position for that row (top-row position plus the
   rows above it times the row step), starts at its VRAM address, and writes the
   column top to bottom -- each row's texel taken from the position (unsigned
   seven-bit shift) and light-tabled to the pixel. */
static void R_PutPlanarColRows(const planarwallcol_t *col, int rowstart, int rows)
{
    const byte *source = col->source;
    const lighttable_t *map = col->map;
    fixed_t frac = col->frac + (rowstart - col->yl) * col->step;
    byte *dest = col->dest + (rowstart - col->yl) * COL_STRIDE;

    do
    {
        *dest = map[source[COL_TEXEL(frac)]];
        frac += col->step;
        dest += COL_STRIDE;
    } while (--rows);
}

/* Draws the buffered columns of one phase into the single plane that
   R_FlushPlanarWall enabled in SC_MASK.  Four columns of the phase whose
   row-zero addresses (dest - yl*COL_STRIDE) are consecutive, 4-byte aligned and
   share a row band are drawn with one 32-bit store per row; caps and columns
   failing the test fall back to byte stores (R_PutPlanarColRows).  No store
   ever spans more than one plane. */
static void R_FlushPlanarQuad(const planarwallcol_t *col, int n)
{
    int i;

    i = 0;

    while (i < n)
    {
        /* for a group of four same-phase columns: each column's top and end row
           (top + rows - 1), and the common band's start (the greatest top) and
           end (the least end - 1) */
        if (i + 3 < n)
        {
            const planarwallcol_t *c0 = col + i;
            const planarwallcol_t *c1 = col + i + 1;
            const planarwallcol_t *c2 = col + i + 2;
            const planarwallcol_t *c3 = col + i + 3;
            int yl0 = c0->yl;
            int yl1 = c1->yl;
            int yl2 = c2->yl;
            int yl3 = c3->yl;
            int ye0 = yl0 + c0->rows;
            int ye1 = yl1 + c1->rows;
            int ye2 = yl2 + c2->rows;
            int ye3 = yl3 + c3->rows;
            int rstart = yl0;
            int rend = ye0 - 1;

            if (yl1 > rstart)
                rstart = yl1;
            if (yl2 > rstart)
                rstart = yl2;
            if (yl3 > rstart)
                rstart = yl3;
            if (ye1 - 1 < rend)
                rend = ye1 - 1;
            if (ye2 - 1 < rend)
                rend = ye2 - 1;
            if (ye3 - 1 < rend)
                rend = ye3 - 1;

            /* the quad's row-zero VRAM addresses are consecutive and 4-byte
               aligned, and the common band is non-empty: write the four columns'
               bytes with one 32-bit store */
            if (rend >= rstart
                && (c1->dest - yl1 * COL_STRIDE) == (c0->dest - yl0 * COL_STRIDE) + 1
                && (c2->dest - yl2 * COL_STRIDE) == (c0->dest - yl0 * COL_STRIDE) + 2
                && (c3->dest - yl3 * COL_STRIDE) == (c0->dest - yl0 * COL_STRIDE) + 3
                && !((unsigned long)(c0->dest - yl0 * COL_STRIDE) & 3UL))
            {
                const byte *source0 = c0->source;
                const byte *source1 = c1->source;
                const byte *source2 = c2->source;
                const byte *source3 = c3->source;
                const lighttable_t *map0 = c0->map;
                const lighttable_t *map1 = c1->map;
                const lighttable_t *map2 = c2->map;
                const lighttable_t *map3 = c3->map;
                fixed_t step0 = c0->step;
                fixed_t step1 = c1->step;
                fixed_t step2 = c2->step;
                fixed_t step3 = c3->step;
                byte *dest = c0->dest + (rstart - yl0) * COL_STRIDE;
                fixed_t frac0 = c0->frac + (rstart - yl0) * step0;
                fixed_t frac1 = c1->frac + (rstart - yl1) * step1;
                fixed_t frac2 = c2->frac + (rstart - yl2) * step2;
                fixed_t frac3 = c3->frac + (rstart - yl3) * step3;
                int rows = rend - rstart + 1;

                /* the common band rows top to bottom: each column's texel taken
                   from its position (unsigned seven-bit shift) and light-tabled,
                   the four bytes combined (next column shifted eight bits) into
                   one 32-bit store; advance by the view row stride and the next
                   row's texture position */
                do
                {
                    *(unsigned int *)dest =
                        (unsigned int)map0[source0[COL_TEXEL(frac0)]]
                        | ((unsigned int)map1[source1[COL_TEXEL(frac1)]] << 8)
                        | ((unsigned int)map2[source2[COL_TEXEL(frac2)]] << 16)
                        | ((unsigned int)map3[source3[COL_TEXEL(frac3)]] << 24);
                    dest += COL_STRIDE;
                    frac0 += step0;
                    frac1 += step1;
                    frac2 += step2;
                    frac3 += step3;
                } while (--rows);

                /* rows above the common band (column top up to band start - 1),
                   written byte-by-byte per column */
                if (yl0 < rstart)
                    R_PutPlanarColRows(c0, yl0, rstart - yl0);
                if (yl1 < rstart)
                    R_PutPlanarColRows(c1, yl1, rstart - yl1);
                if (yl2 < rstart)
                    R_PutPlanarColRows(c2, yl2, rstart - yl2);
                if (yl3 < rstart)
                    R_PutPlanarColRows(c3, yl3, rstart - yl3);

                /* rows below the common band (band end + 1 down to column end),
                   written byte-by-byte per column */
                if (ye0 > rend + 1)
                    R_PutPlanarColRows(c0, rend + 1, ye0 - (rend + 1));
                if (ye1 > rend + 1)
                    R_PutPlanarColRows(c1, rend + 1, ye1 - (rend + 1));
                if (ye2 > rend + 1)
                    R_PutPlanarColRows(c2, rend + 1, ye2 - (rend + 1));
                if (ye3 > rend + 1)
                    R_PutPlanarColRows(c3, rend + 1, ye3 - (rend + 1));

                i += 4;
                continue;
            }
        }

        /* column that failed the group test: written byte-by-byte */
        R_PutPlanarColRows(col + i, col[i].yl, col[i].rows);

        i += 1;
    }
}

/* Writes the buffered columns with 32-bit stores, one plane per pass: each
   phase is drawn once per plane of the phase (mask 1<<(planes*p+q)), so no
   write ever spans two planes. */
static void R_FlushPlanarQuadPasses(int phases, int planes)
{
    int p;
    int q;

    for (p = 0; p < phases; p++)
    {
        int n;

        n = planarwallcount[p];
        planarwallcount[p] = 0;

        if (!n)
            continue;

        for (q = 0; q < planes; q++)
        {
            outp(SC_MASK, 1 << (planes * p + q));

            R_FlushPlanarQuad(planarwallcols + p * PLANARWALL_PHASE_COLS, n);
        }
    }
}

/* Writes the buffered columns byte by byte, one pass per phase. */
static void R_FlushPlanarBytePasses(int phases, int planes)
{
    int p;
    int i;

    for (p = 0; p < phases; p++)
    {
        const planarwallcol_t *col;
        int n;

        n = planarwallcount[p];
        planarwallcount[p] = 0;

        if (!n)
            continue;

        outp(SC_MASK, (int)(((1 << planes) - 1) << (planes * p)));

        col = planarwallcols + p * PLANARWALL_PHASE_COLS;

        for (i = 0; i < n; i++, col++)
        {
            const byte *source = col->source;
            const lighttable_t *map = col->map;
            fixed_t frac = col->frac;
            fixed_t step = col->step;
            byte *dest = col->dest;
            int rows = col->rows;

            do
            {
                *dest = map[source[COL_TEXEL(frac)]];
                frac += step;
                dest += COL_STRIDE;
            } while (--rows);
        }
    }
}

/* Hands the buffered columns over to VRAM: FULL QUAD (planarwallquad) with
   32-bit stores, one plane per pass, or FULL PLANAR byte by byte. */
void R_FlushPlanarWall(void)
{
    int phases;
    int planes;

    if (!planarwallcount[0] && !planarwallcount[1]
        && !planarwallcount[2] && !planarwallcount[3])
        return;

    if (detailshift == DETAIL_LOW)
    {
        phases = 2;
        planes = 2;
    }
    else
    {
        phases = 4;
        planes = 1;
    }

    if (planarwallquad)
        R_FlushPlanarQuadPasses(phases, planes);
    else
        R_FlushPlanarBytePasses(phases, planes);

    outp(SC_MASK, COL_PLANES);
}

#endif

/* Free group g: take it off the group list (swap it with the last entry), clear its
   gmask bit and release the column slots it was holding. */
static void R_FreeGroup(int g)
{
    int i;

    for (i = 0; i < nglist; i++)
    {
        if (glist[i] == g)
        {
            nglist--;
            glist[i] = glist[nglist];
            break;
        }
    }

    gmask &= ~COL_BIT(g);
    colp -= pending[g];
    pending[g] = 0;
}

/* Draw the group (g)'s kept columns one at a time, left to right, then free the
   group.  Only built when the planar column renderer is off. */
#if !defined(USE_COLUMNSPLANAR)
static void R_FlushGroup(int g)
{
    colslot_t *slot = groupslot[g];
    int x = slotx[g];
    int i;

    for (i = 0; i < pending[g]; i++, x++)
        R_DrawColumnAll(&slot[i], x);

    R_FreeGroup(g);
}
#endif

/* the columns kept of a group drawn and the group left of none of them */
static void R_EndGroup(int g);

/* Draw group (g)'s columns over their band rows with the kept-columns renderer.
   The ASM mid-row modes write a row's four bytes together; the C VGA planar modes
   write a group's columns' four planes in one row byte.

   In the planar modes R_DrawColumns gets the group's kept columns with their plane
   masks named and draws the view's showing rows itself -- full groups, masked wall
   posts and far wall segs all route through it, edge rows one column at a time and
   fewer plane-mask port writes for the runs.  If the group doesn't start on an
   aligned row byte the left column is written alone and the group walked, the band
   and view rows recomputed from what stays. */
static void R_DrawGroup(int g)
{
    colslot_t *slot = groupslot[g];
    int x = slotx[g];

#if defined(USE_COLUMNSPLANAR)
    int n = pending[g];
    int rt, rb;
    int i;

    /* The group doesn't start on an aligned row byte: write the left columns one at
       a time until it does, walking the group's remaining columns. */
    if (((x + alignx) & alignmask) != 0)
    {
        while (n > 0 && ((x + alignx) & alignmask) != 0)
        {
            R_DrawColumnAll(&slot[0], x);

            for (i = 0; i < n - 1; i++)
                slot[i] = slot[i + 1];

            x++;
            n--;
            colp--;
        }

        slotx[g] = x;
        pending[g] = n;

        if (n <= 0)
        {
            R_FreeGroup(g);
            return;
        }

        /* Recompute the view rows the group's kept columns touch -- lowest top to
           highest bottom -- after the left columns were moved out. */
        rt = slot[0].top;
        rb = slot[0].bottom;

        for (i = 1; i < n; i++)
        {
            if (slot[i].top < rt)
                rt = slot[i].top;
            if (slot[i].bottom > rb)
                rb = slot[i].bottom;
        }
    }
    else
    {
        /* No columns were moved out, so take the view rows from the group's state. */
        rt = rowtop[g];
        rb = rowbot[g];
    }

    /* Point the renderer's slots at the group's slots, no copy: the C mid-row
       renderer reads the group's slots directly for its n kept columns. */
    renderSlots = groupslot[g];
    renderCols = n;
#else
    int i;

    if (((x + alignx) & alignmask) != 0)
    {
        /* The group must start on an aligned column: the leftmost column goes on
           its own and the rest are kept for the next group's start, then the band
           and view rows are recomputed from the kept columns. */
        R_DrawColumnAll(&slot[0], x);

        for (i = 0; i < gslot - 1; i++)
            slot[i] = slot[i + 1];

        slotx[g] = x + 1;
        pending[g] = gslot - 1;
        colp--;

        /* Recompute the group's band and view rows from the kept columns and write
           them back to the group's state at the end. */
        {
            int bt = slot[0].top, bb = slot[0].bottom;
            int rt = bt, rb = bb;

            for (i = 1; i < gslot - 1; i++)
            {
                if (slot[i].top > bt)
                    bt = slot[i].top;
                if (slot[i].bottom < bb)
                    bb = slot[i].bottom;
                if (slot[i].top < rt)
                    rt = slot[i].top;
                if (slot[i].bottom > rb)
                    rb = slot[i].bottom;
            }

            bandtop[g] = bt;
            bandbot[g] = bb;
            rowtop[g] = rt;
            rowbot[g] = rb;
        }

        return;
    }
#endif

#if defined(USE_COLUMNSPLANAR)
    /* Hand the renderer the union of the kept columns' rows and each column's plane
       mask for the showing rows; it draws the edge rows one column at a time. */
    R_DrawColumns(x, slot, rt, rb);
#else
    /* Copy the group's slots into the renderer's slots; it reads the rows itself. */
    for (i = 0; i < gslot; i++)
    {
        renderSlots[i].source = slot[i].source;
        renderSlots[i].colormap = slot[i].colormap;
        renderSlots[i].step = slot[i].step;
        renderSlots[i].mid = slot[i].mid;
    }

    R_DrawColumns(x, slot, bandtop[g], bandbot[g]);
#endif
    R_FreeGroup(g);
}

/* Draw and free group (g).  A full group writes a row's four bytes at once; in the
   VGA planar modes one video byte write covers the four planes with their mask
   named; a short group draws its columns one at a time. */
static void R_EndGroup(int g)
{
    int i;

    /* Any kept group requested before g that shares an x and rows with g is drawn to
       the view first, so the painter's order holds (segs far to near, tiers and wall
       posts back to front).  When such a group ends it leaves the kept list (the
       last entry swaps into its place), so the list is rescanned for any group with
       a gseq[] below the one just ended. */
    if (nglist > 1)
    {
        i = 0;

        while (i < nglist)
        {
            int o = glist[i];

            if (o != g && o != busy && gseq[o] < gseq[g]
                && COL_CLASH2(g, o))
            {
                R_EndGroup(o);
                i = 0;
            }
            else
                i++;
        }
    }

#if defined(USE_COLUMNSPLANAR)
    /* Planar modes: hand all the group's kept columns to the kept-columns renderer,
       each kept column's plane mask named. */
    R_DrawGroup(g);
#else
    if (pending[g] == gslot)
        R_DrawGroup(g);
    else
        R_FlushGroup(g);
#endif
}

/* Draw the kept columns and free their groups, first-requested to last-requested;
   gseq[]'s lower number is the earlier request, so segs are drawn far to near and
   the nearest seg's wall ends up over the ones requested before it.

   The R_FLUSH_COLUMNS2() and R_FLUSH_COLUMNS4() macros call this once per frame,
   after the view's wall-tier seg loops, the masked wall-post loops and each
   sprite's loop; sprites are requested far to near, so a nearer sprite is drawn
   over a farther one.

   A sprite's WAD patch is taken from the cache, which then advances to the next
   patch, so no kept column may still point at the patch just used.

   The player sprites take no kept columns; they are drawn at frame's end over the
   view's bottom-tier wall rows, and the kept columns are handed to the view only
   at frame's end.

   The columns kept for translucent flats and sprites take none: their screen pixels
   are read and written directly. */
void R_FlushColumn(void)
{
    int i, best;

    /* Draw each kept group in request order, taking the lowest gseq[] first. */
    while (nglist)
    {
        best = glist[0];

        for (i = 1; i < nglist; i++)
            if (gseq[glist[i]] < gseq[best])
                best = glist[i];

        R_EndGroup(best);
    }

    colp = 0;
}

/* The column function used by the frame renderer's wall seg loops and sprite
   loops.  A requested column joins a kept group of its tier when it is the group's
   next column and its rows stay inside the group's band; when no group can take it
   the kept columns are drawn first.  A group is ended as soon as it is full, so a
   run of columns fills group after group, each drawn in turn. */
static void R_DrawColumnKeep(void)
{
    lighttable_t *map;
    int g, i;

    /* A column with no rows: the seg loops ask for tiers of a seg that aren't seen. */
    if (dc_yl > dc_yh)
        return;

    map = COL_MAP(dc_colormap);

    /* The group to join for the requested column, scanned over glist: a kept group
       whose kept columns end at the view column just left of this one and whose rows
       stay inside its band (COL_MATCH).  If several match, take the earliest-requested
       -- its seg is the farther -- so the walls stay in painter's order.  A seg's top
       tier columns join their own tier's group; the bottom tier's do not, the band
       the two tiers would share being too narrow. */
    g = -1;

    if (nglist == 1)
    {
        /* Single-tier segs and single-post walls keep just one group; only test
           whether the requested column matches it. */
        g = glist[0];

        if (!COL_MATCH(g))
            g = -1;
    }
    else if (nglist > 1)
    {
        /* `last`: the gseq[] of the kept group whose columns most recently keep a
           column at this same view x with touching rows (COL_CLASH).  Only groups
           requested after it (gseq[] > last) are candidates to join. */
        int last = 0;

        for (i = 0; i < nglist; i++)
        {
            int o = glist[i];

            if (gseq[o] > last && COL_CLASH(o))
                last = gseq[o];
        }

        for (i = 0; i < nglist; i++)
        {
            int o = glist[i];

            if (gseq[o] > last && COL_MATCH(o)
                && (g < 0 || gseq[o] < gseq[g]))
                g = o;
        }
    }

    busy = g;

    if (g >= 0)
    {
        /* The column joined a group and more than one group is kept: end any other
           group keeping a column at this x -- a farther seg's tier or a masked
           wall's post -- handing its columns to the view first so this wall is
           drawn over them. */
        if (nglist > 1)
        {
            /* End the kept groups at this x, each leaving the list (the last entry
               swaps into its place); restart the scan from the top after each. */
            i = 0;

            while (i < nglist)
            {
                int o = glist[i];

                if (o != g && COL_CLASH(o))
                {
                    R_EndGroup(o);
                    i = 0;
                }
                else
                    i++;
            }
        }
    }
    else
    {
        /* No group keeps this column.  The seg loops ask for a seg's top tier before
           its bottom and for the view's column posts first to last, so each tier and
           each post keeps a group of its own. */
        g = 0;

        while (g < COL_GROUP && (gmask & COL_BIT(g)))
            g++;

        if (g >= COL_GROUP)
        {
            /* No group is free -- the view's segs ask for more tiers and posts than
               there are groups: end the earliest-requested kept group (lowest gseq[]),
               drawing its columns to the view, and reuse its number for the requested
               column, which opens it again. */
            int old = glist[0], best;

            for (i = 1; i < nglist; i++)
            {
                best = glist[i];

                if (gseq[best] < gseq[old])
                    old = best;
            }

            /* the group handed over to the view and the column asked for of it */
            R_EndGroup(old);
            g = old;
            busy = g;
        }
    }

    COL_STORE(g, map, dc_x);

    if (pending[g] == gslot)
    {
        /* The requested column filled its group: end it, along with any earlier kept
           group sharing its x and touching rows. */
        R_EndGroup(g);
    }

    busy = -1;
}

/* Config for one of the file's two column renderers: its detail level, columns per
   group and shift (bits), planes per view pixel in the planar modes, the asm
   renderer's slots and its x, first-row and row-count variables, the mid-row loop
   pointers and the writer for a run of rows of one column.  Both renderers use
   R_DrawColumnKeep as their column function, reading this config. */
typedef struct
{
    int detail;
    int columns;
    int bits;
    int planes;
    colslot_t *slots;
    int *x;
    int *y;
    int *rows;
    void (**midfunc)(void);
    void (**midallfunc)(void);
    colrun_t run;
} colcfg_t;

/* Called when the frame's renderers are set up: it drops any columns kept from the
   previous frame, so none of them carry over into the next one. */
void R_ResetColumns(void)
{
    int i;

    /* No group keeps any columns now. */
    for (i = 0; i < COL_GROUP; i++)
        pending[i] = 0;

    nglist = 0;
    gmask = 0;
    busy = -1;
    gcount = 0;
    colp = 0;
#if defined(USE_COLUMNSPLANAR)
    /* Drop the planar renderer's kept wall columns: clear each phase's count
       and the quad flag. */
    planarwallcount[0] = 0;
    planarwallcount[1] = 0;
    planarwallcount[2] = 0;
    planarwallcount[3] = 0;
    planarwallquad = 0;
#endif
}

/* Set up the frame's renderer: drop the previous frame's kept columns and take on
   the renderer's config.  Returns the kept-columns column function R_DrawColumnKeep,
   or the fallback requested for other detail levels and for views of modes that
   don't keep a group of columns four bytes per row -- those renderers write one-,
   two- or four-byte pixels.

   In the VGA planar modes four screen pixels share one video-memory byte, a pixel's
   plane being the two low bits of its screen-column number; the view pixel is written
   by naming the sequencer's plane mask and doing a single video-memory byte write.
   So in DETAIL_HIGH a group's four columns are the four planes of one row byte, and
   in DETAIL_LOW two pairs of those planes, the row byte's address being a quarter of
   the view pixel's screen-column number. */
static void (*R_SetupColumn(void (*fallback)(void), const colcfg_t *cfg))(void)
{
#if !defined(USE_COLUMNSPLANAR)
    unsigned long base;
#else
    int i;
#endif

    /* Drop the columns kept from the previous frame. */
    R_ResetColumns();

    /* Take the renderer's config into the file's state variables. */
    gslot = cfg->columns;
    alignmask = cfg->columns - 1;
    shift = cfg->bits;
    planes = cfg->planes;
    renderSlots = cfg->slots;
    renderX = cfg->x;
    renderY = cfg->y;
    renderRows = cfg->rows;
    renderMid = cfg->midfunc;
    renderMidAll = cfg->midallfunc;
    renderRun = cfg->run;

    if (detailshift != cfg->detail)
        return fallback;

#if defined(USE_COLUMNSPLANAR)
    /* A group's columns map to the row byte by their view-column number, so their
       video address is aligned only when the view window starts on a four-pixel
       boundary -- the row byte holds four screen pixels.  If viewwindowx isn't
       four-aligned, return the fallback. */
    if ((viewwindowx & 3) != 0)
        return fallback;

    /* The plane mask named for each group column slot, the planes of a view pixel at
       this detail: DETAIL_HIGH names one column's plane, DETAIL_LOW a pair's two
       planes; a group's columns are the four planes of one video row byte. */
    for (i = 0; i < COL_GSLOT; i++)
        planemask[i] = (unsigned int)(((1 << planes) - 1) << (planes * i));

    /* A group's columns map to the row byte by the view-column number -- four for
       DETAIL_HIGH, two for DETAIL_LOW -- and the view window is already four-aligned,
       so groups start at column 0. */
    alignx = 0;
#else
    /* The address of the first view row's first column; the view's rows are
       four-byte units in these modes. */
#if defined(MODE_VBE2_DIRECT)
    base = (unsigned long)destview;
#else
    base = (unsigned long)ylookup[0] + (unsigned long)columnofs[0];
#endif

    /* If the first column's address isn't aligned to the group's byte units, return
       the fallback. */
    if ((base & ((1UL << cfg->bits) - 1UL)) != 0)
        return fallback;

    alignx = (int)((base >> cfg->bits) & (unsigned long)alignmask);
#endif

    return R_DrawColumnKeep;
}

#if defined(USE_COLUMNSPLANAR)
/* The DETAIL_LOW two-column renderer for the planar modes: its two columns are the
   two plane-pairs of one video row byte, each column's view pixel written by naming
   its plane mask -- the even column the low two planes, the odd column the high two
   -- with the C mid-row loop. */
static const colcfg_t col2cfg =
{
    DETAIL_LOW, 2, 1, 2,
    col2slots, &col2x, &col2y, &col2rows,
    &col2midfunc, &col2midallfunc,
    R_DrawRunPlanar
};

/* The DETAIL_HIGH four-column renderer for the planar modes: its four columns are
   the four planes of one video row byte, written by naming a single column's plane
   mask, or all four planes' masks when every column's view pixel is the same color,
   with the C mid-row loop. */
static const colcfg_t col4cfg =
{
    DETAIL_HIGH, 4, 2, 1,
    col4slots, &col4x, &col4y, &col4rows,
    &col4midfunc, &col4midallfunc,
    R_DrawRunPlanar
};
#else
/* The DETAIL_LOW two-column renderer for the byte modes: its two columns are the
   four bytes of one view row. */
static const colcfg_t col2cfg =
{
    DETAIL_LOW, 2, 1, 0,
    col2slots, &col2x, &col2y, &col2rows,
    &col2midfunc, &col2midallfunc,
    R_DrawRunWord
};

/* The DETAIL_HIGH four-column renderer for the byte modes: its four columns are
   the four bytes of one view row. */
static const colcfg_t col4cfg =
{
    DETAIL_HIGH, 4, 0, 0,
    col4slots, &col4x, &col4y, &col4rows,
    &col4midfunc, &col4midallfunc,
    R_DrawRunByte
};
#endif

/* Called when the frame's renderers are set up: returns the DETAIL_LOW two-column
   renderer, or the fallback for other detail levels and for views that don't keep
   four bytes per row for a group's two columns. */
void (*R_SetupColumn2(void (*fallback)(void)))(void)
{
    return R_SetupColumn(fallback, &col2cfg);
}

/* Called when the frame's renderers are set up: returns the DETAIL_HIGH four-column
   renderer, or the fallback for other detail levels and for views that don't keep
   four bytes per row for a group's four columns.  A view that doesn't start on an
   aligned column is drawn with the renderer, the columns before its first group
   being drawn one at a time. */
void (*R_SetupColumn4(void (*fallback)(void)))(void)
{
    return R_SetupColumn(fallback, &col4cfg);
}

#endif
