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
//	The wall renderers of the columns of the view kept, of the two of
//	them in a file: the renderer of the four columns at a time of the detail
//	of high, of the idea of Ken Silverman from issue #143, "you render 4
//	vertical wall lines simultaneously", and the renderer of the two columns
//	at a time of the detail of the low, of the same idea and of the detail
//	which keeps two bytes of the view for one pixel of it.
//
//	The bookkeeping of the columns kept is the same of the two of them, which
//	is why they are here together: the state of the groups is one, and the shape
//	of the renderer of the frame, the columns of a group, the bytes of a pixel of
//	the view, the slots of the renderer of asm of them and the loops of its middle
//	rows, is told by R_SetupColumn4() and R_SetupColumn2(), which drop the columns
//	kept of the frame before.  The columns kept point into the WAD cache, which
//	the seg loops purge when they take a lump, so every such loop hands the
//	columns kept to the view first, with R_FLUSH_COLUMNS4() and R_FLUSH_COLUMNS2(),
//	which test colp, the number of the columns kept of the renderer of the frame.
//	Of the option of the quad of the walls of the sprites of of asked for being, of
//	the modes planar of them, the renderers of the columns kept of of taken, and of
//	the option of the full of the renderers of the one column of them of taken, the
//	columns kept of the frame of the before of dropped with R_RESET_COLUMNS4() and
//	R_RESET_COLUMNS2() of.
//
//	The middle rows of a group are of the file of asm of the renderer of them,
//	col2.asm and col4.asm, which draw the group of one light table and of one step
//	of the registers of the machine, of the registers of MMX and of the
//	instructions of SSE2, r_main.c choosing the loop of a CPU of them, as it
//	chooses the renderers of a mode.
//
//	The modes planar of VGA keep the four pixels of next to one another of a row of
//	the view in the four planes of the one byte of the video of them, so the four
//	columns of the detail of high of the view are the four planes of the one byte of
//	them, and the two columns of the detail of the low of the view of the four of
//	them the two of the column of the view of the number of the even of taking.  The
//	middle rows of a group of them of the file of C of them, of the byte of the video
//	of one at a time of written being, the mask of the planes of the sequencer of the
//	planes of the pixels of the view of written of named, the four planes of them of
//	named of the pixels of the view of one color of all of them taking being.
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
#include <conio.h>      /* outp, of the mask of the planes of the sequencer of */
#endif

#if (defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT) || defined(USE_COLUMNSPLANAR)) \
    && !defined(MODE_CGA16) && !defined(MODE_CVB) && !defined(MODE_CGA512)

/* the row of a y and the column of an x of the view, the columns of the view of
   the detail of (shift) of them being of the bytes of them of the number of it:
   the detail of high of one byte of the view for a pixel of it, the detail of the
   low of the two of them, and of the modes planar of VGA of the byte of the row of
   the view of the four pixels of the screen of them, the number of the column of
   the view of it of a quarter of of and of a half of of taken */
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

/* the rows of the view of next to one another of the columns of a group of the same
   address of the byte of the row of them of, of the bytes of a row of the view of
   of added being, of the modes planar of VGA of the four planes of the one byte of
   a row of the video of them, of the mask of the planes of the column of the view
   of of named being and of the writes of the memory of the video of a byte of of */
#if defined(USE_COLUMNSPLANAR)
#define COL_STRIDE (SCREENWIDTH >> 2)
#define COL_MASK(x) ColPlaneMask(x)
#else
#define COL_STRIDE SCREENWIDTH
#define COL_MASK(x) 0
#endif

/* the planes of the byte of a row of the video of of a write of them of taking, of
   the mask of the planes of the sequence controller of VGA of them: the port of the
   index of them of, the port of the mask of the planes of it of and the four of them
   all of */
#if defined(USE_COLUMNSPLANAR)
#define SC_INDEX 0x3C4
#define SC_MASK (SC_INDEX + 1)
#define COL_PLANES 0x0f

/* the mask of the planes of the sequence controller of the byte of the row of the
   view of the column of the view of an x of of, of the number of the planes of a
   pixel of the view of the detail of it of taken, of the one of the detail of high
   and of the two of the detail of the low of */
static int ColPlaneMask(int x);
#endif

/* the rows of the view must be of the units of four pixels of the screen for a
   group of them to be one store of 32 bits of a row of them of the modes with a
   backbuffer of them, and of the units of four of the pixels of a row of them of
   the bytes of a row of the view of the modes planar of VGA of them, none of the
   pixels of a byte of the row of the view of of the group of none of being */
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
 * The texel of a row is of 0 to 127, "The graphics wrap vertically at 128
 * pixels" of the assembly source, and it is taken out of the position with a
 * shift which is not signed, for a signed shift names the bytes before the column
 * of the texture.  The position is walked with the step added once per row,
 * wrapped at 32 bits, as the assembly renderers walk it.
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

/* a run of rows of one column of the view, of the dest of them the first of them
   and of the frac of them the position of it, walked with the step of them; the
   writer of a pixel of a row of the byte of the view of the detail of high, the
   writer of the two bytes of a row of it of the detail of the low and the writer of
   the planes of a pixel of a row of the modes planar of VGA of them: of the dest of
   them the rows of next to one another of the stride of them of added being, of the
   bytes of a row of the view of of, and of the mask of the planes of the sequence
   controller of the pixels of the view of the column of them of of, of the modes of
   the byte of a pixel of one of of of none being */
typedef void (*colrun_t)(const byte *source, const lighttable_t *map,
                         fixed_t frac, fixed_t fracstep, byte *dest,
                         int count, int stride, int mask);

/* The columns kept, of twenty four groups and of the columns of a group the two
   of them of the detail of the low and the four of them of the detail of high,
   which are the four bytes of a row of the view of their detail, of the modes
   planar of VGA of the four planes of the one byte of a row of the view of them of
   and of the two pairs of the planes of it of of the detail of the low of them of:
   one group of the columns of a tier of a seg, one of the tier of its bottom, and
   one of every one
   of the posts of a column of a wall masked, the columns of a group being next to
   one another and of rows which leave the band of the group, the rows of the view
   every one of its columns shows, none.  The segs of the frame of the nearer keep
   of the tiers of them and of the posts of them more groups at the same time, and
   the posts of a column of a wall masked of more groups than the renderer has are
   drawn one at a time.

   The columns kept of the groups of the columns asked for before a group, of the
   columns of them of the same x of the view and of the rows of them touching, are
   handed over to the view before the columns of the group are drawn, as the seg
   loops draw them. */
#define COL_GROUP 24
#define COL_GSLOT 4

/* The slots of the renderer of the middle rows of a group of them of the file of
   asm of them, col2.asm and col4.asm, of the group drawn copied to them, the
   leftmost column of the group the first of them: the x of the group, the first of
   its rows and the number of the rows of them being in col2x, col2y and col2rows
   and in col4x, col4y and col4rows, which the file writes before the call of the
   loop of them.  The renderer reads none of the rows of the slots, the rows being
   of the slots of the group of its own. */
colslot_t col2slots[2];
colslot_t col4slots[4];
int col2x;
int col2y;
int col2rows;
int col4x;
int col4y;
int col4rows;

/* the number of the columns kept of the view, of the renderer of the frame one
   of the two of the renderers of the file being, which the macros of the flush of
   the seg loops test */
int colp;

/* The loops of the middle rows of a group of them of the files of asm of them,
   of the group of one light table and of one step and of the group of the columns
   of the sources, of the tables and of the steps of their own, the four bytes of a
   row of the view being written with one store of 32 bits of them: of the
   registers of the machine by default, of the registers of MMX for the CPUs of MMX
   and of the instructions of SSE2 for the Pentium 4, r_main.c writing the pointers
   of them of its own switch of the CPU. */
#if defined(USE_COLUMNSPLANAR)
/* the loop of the rows of the middle of a group of the modes planar of the file of
   C of them, of the one write of a byte of the video of a row of the view of them
   of written being, of the two of the details of the four of the columns of a group
   of and of the two of of the same one of them being, of the group of one light
   table, of one source and of the steps of next to one another of the group of the
   columns of the tables, of the steps and of the sources of their own of the same
   rows of of, so of the two of the details of the two of the pointers of the loops
   of the rows of the middle of the one of of pointing of */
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

/* The state of the groups of the columns kept, of the two of the renderers at
   once, the renderer of the frame one of them being and the columns kept of the
   frame before being dropped by the setup of it. */

/* dc_x of the first column of a group and the number of the columns of it kept */
static int slotx[COL_GROUP];
static int pending[COL_GROUP];

/* the order of the requests of a group, given to it when it is opened, the group
   of the number of it the lower one keeping the columns asked for first, and gcount
   the number of the groups opened */
static int gseq[COL_GROUP];
static int gcount;

/* the list of the groups which keep columns, of nglist of them, of the group of
   its columns kept taken being left of it */
static int glist[COL_GROUP];
static int nglist;

/* The group of the column asked for while the groups of the columns asked for
   before it are handed over to the view, its clash not being ended by its own turn.

   The groups which keep columns of the bit of them of gmask set, of the groups of
   the bit of them of none set the group of the lowest one of them taken when none
   of them is free, the segs of the view asking for more tiers of them and more
   posts of them than the groups of the renderer being. */
static int busy;
static unsigned int gmask;

/* the band of the rows of a group, the rows of the view every one of its columns
   shows, and the rows of the view its columns touch, of the lowest of their tops to
   the highest of their bottoms, the groups of the two tiers of one seg of the rows
   of them one over the other being */
static int bandtop[COL_GROUP];
static int bandbot[COL_GROUP];
static int rowtop[COL_GROUP];
static int rowbot[COL_GROUP];

/* the slots of the groups of the columns kept, of COL_GSLOT of them every one of
   them, of the renderer of the two columns the first two of a group taking */
static colslot_t groupslot[COL_GROUP][COL_GSLOT];

/* The shape of the renderer of the frame, of the setup of it written: the
   columns of a group and the bytes of a pixel of the view, of the alignment of the
   groups of them being of the number of them of a group taken; the slots and the
   variables of the renderer of asm of them; the pointers of the loops of its middle
   rows, of r_main.c writing them of its own switch of the CPU; and the writer of a
   run of rows of one column of the view of the detail of it */
static int gslot;
static int alignmask;
static int shift;
static int planes;
#if defined(USE_COLUMNSPLANAR)
/* the mask of the planes of the column of the number of a group of of, of the planes
   of a pixel of the view of the detail of the renderer of it of of named */
static unsigned int planemask[COL_GSLOT];

/* the columns of the group of the renderer of the rows of the middle of of of kept,
   of the columns of them of kept none of of the mask of the planes of of of of */
static int renderCols;
#endif
static colslot_t *renderSlots;
static int *renderX;
static int *renderY;
static int *renderRows;
static void (**renderMid)(void);
static void (**renderMidAll)(void);
static colrun_t renderRun;

/* the columns of the view of the first row of the groups, of the alignment of the
   groups of them being: a group starting at x is aligned when
   ((x + alignx) & alignmask) == 0 */
static int alignx;

/* the bit of the group (g) of gmask, set of its columns kept opened and cleared
   of its columns drawn */
#define COL_BIT(g) (1u << (g))

/* The byte renderers of the modes name a pixel of a light table by writing the
   byte of the source over the low byte of the address of the table, "mov
   al,[eax]", which names a pixel only of a table beginning at an address of 256
   bytes, as the tables of the game do: of the table of more than 256 bytes of them
   the mask names the pixel as the modes of them name it */
#define COL_MAP(map) ((lighttable_t *)((unsigned long)(map) & ~0xffUL))

/* the rows of a group of the column asked for of matching of */
#if defined(USE_COLUMNSPLANAR)
#define COL_BANDLOW(g) rowtop[g]
#define COL_BANDHIGH(g) rowbot[g]
#else
#define COL_BANDLOW(g) bandtop[g]
#define COL_BANDHIGH(g) bandbot[g]
#endif

/* The column asked for kept in the slot of the group (g) of the number of its
   columns kept, the group of none kept being opened with it, of the x (x) of the
   column of its right: of a group of columns kept the band of its rows takes the
   rows the columns of it show and the rows of the view of the group takes all of
   the rows of them, the rows of the column asked for being joined with them. */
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
            /* the group opened takes the number of the requests of its       \
            columns and joins the list of the groups of columns kept */       \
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
        /* one more column of the view kept, the loops of the groups of their \
        own of none being */                                          \
        colp++;                                                       \
    } while (0)

/* The column asked for of the column of the view next to the columns of the
   group (g) and of rows which leave the band of the group, the rows of the view
   every one of its columns shows, none, so of the loop of the four bytes of a row
   of them being.  Of the light table, of the step and of the source the group of
   one of the two shapes of the loop of the middle rows of them, which COL_MID
   tells.

   Of the groups of the list of the groups of columns kept testing.  Of the rows of
   the group of them of COL_BANDLOW() and COL_BANDHIGH() telling, of the modes of the
   four bytes of a row of them of the band of the rows of all of the columns of
   showing of being, of the modes planar of VGA of the union of the rows of the
   columns of of being, of the renderer of the rows of the middle of them of the mask
   of the planes of the columns of the row of of naming of.

   Of the walls of the view of the far ones of the rows of their columns of of the
   narrow of them of, the band of the rows of all of the columns of showing of of the
   empty of of of of, so of the columns of the group of one at a time of none of
   taking of: of the modes planar of them of the columns of the union of of of the
   group of the one of of taking of, the columns of it of the rows of the group of of
   of the mask of the planes of of of written. */
#define COL_MATCH(g)                                                       \
    (dc_x == slotx[g] + pending[g]                                         \
     && dc_yl <= COL_BANDHIGH(g) && dc_yh >= COL_BANDLOW(g))

/* The pixels of the column asked for of a column of the group (g) of the same x
   of the view of one of them being and of the rows of them touching, so the two of
   the groups are to be drawn one of them after the other, the seg of the columns
   asked for the last, the nearer one of the view, being drawn last.  Of the two
   tiers of one seg the rows of the one are over the rows of the other, the seg
   loops asking for the tier of the top of a column before the tier of its bottom,
   so the groups of them of the rows of a column of the view touch none.

   Of the groups of the list of the groups of columns kept testing. */
#define COL_CLASH(g)                                                       \
    (dc_x >= slotx[g] && dc_x < slotx[g] + pending[g]                      \
     && dc_yl <= rowbot[g] && dc_yh >= rowtop[g])

/* The groups (g) and (o) keeping a column of the one x of the view of them of
   the rows of them touching, the group (o) of the number of the requests of its
   columns the lower one of the two of them, its columns kept being handed over to
   the view first: the group of the columns asked for first being of the farther
   seg of the view, and the wall of the tier of the top of a seg being under the
   wall of the tier of its bottom of it */
#define COL_CLASH2(g, o)                                                       \
    (slotx[o] < slotx[g] + pending[g] && slotx[g] < slotx[o] + pending[o]      \
     && rowtop[o] <= rowbot[g] && rowtop[g] <= rowbot[o])

/* The group of the columns of it of the slots of the renderer of them of one
   light table and of one step, which is what a seg of one texture gives: the loop
   of the middle rows of them walks the columns of them with the table of the
   leftmost of the group and with its step, the sources of them being read of their
   own, so the columns of the texture of more than one lump, of a wall not parallel
   to the view and of the texture which wraps are of the loop of the four bytes of
   a row as well.  Told of the column (i) of the group with the leftmost of it, the
   comparisons of the table and of the step being transitive, the group of the
   columns of the tables, of the steps and of the sources of their own being of the
   loop of the columns of them of their own */
#define COL_MID(i)                                                             \
    (renderSlots[0].colormap == renderSlots[i].colormap                        \
     && renderSlots[0].step == renderSlots[i].step)

/* the middle rows of the columns of the group of the view of x, of the rows of
   ylo to yhi, of the (func) of them of the file of asm of them, which reads the
   slots of the renderer and the x, the y and the rows of the group written here */
#define COL_DRAW(x, ylo, yhi, func) \
    do {                            \
        *renderX = (x);             \
        *renderY = (ylo);           \
        *renderRows = (yhi) - (ylo) + 1; \
        (func)();                   \
    } while (0)

#if !defined(USE_COLUMNSPLANAR)
/* A run of rows of one column of the view of a byte of them of a pixel of it,
   of the detail of high. */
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

/* A run of rows of one column of the view of the two bytes of them of a pixel of
   it, of the detail of the low: the byte of the light table of a row writing the
   two bytes of it, as the renderers of the modes of the detail of the low write the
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
/* A run of rows of one column of the view of a plane of the byte of a row of the
   video of the modes planar: the mask of the planes of the sequencer of the planes
   of the pixel of the view of named, the byte of the video of a row of one of
   written, the pixels of the byte of the video of the columns of the view of next to
   it of none of touched of.  The four planes of the byte of a row of the video of
   the loop of the rows of the middle of naming of, of the renderers of the modes of
   the mask of the planes of them of of none breaking of. */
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

/* One column drawn one pixel of the view of a row at a time, of all of its rows,
   of the writer of a run of them of the detail of the renderer of the frame, of the
   modes planar of VGA of the mask of the planes of the column of the view of of of
   named of. */
static void R_DrawColumnAll(const colslot_t *col, int x)
{
    /* of the column of the rows of it none, the seg loops asking for them */
    renderRun(col->source, col->colormap,
              COL_SEEDAT(col->mid, col->top, col->step),
              COL_STEP(col->step),
              COL_ROW(col->top) + COL_COL(x, shift),
              col->bottom - col->top + 1,
              COL_STRIDE, COL_MASK(x));
}

/* The rows [top, ylo) and (yhi, bottom] of a column of a group which is not of
   one height, drawn one pixel of the view of a row at a time, the position of the
   row walked to from the first row of the column, of the modes planar of VGA of the
   mask of the planes of the column of the view of of of named of.

   Of the modes planar of of of none: of the renderer of the rows of the middle of
   them of the union of the rows of the columns of of, of the mask of the planes of
   the columns of the row of of naming of, so of the rows of the edges of one column
   at a time of none of. */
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

/* the group of the columns of it of the slots (slot) of the view of x, of the
   rows of the band of them of ylo to yhi: of the rows of the band the rows of the
   edges of the columns of them of one column of the view at a time written, and the
   rows of them of all of its columns showing of the renderer of the columns kept of
   one store of 32 bits of a row.  Of the modes planar of VGA of the one write of a
   byte of the memory of the video of a row of the view of them of the pixels of the
   view of the mask of the planes of it of named of written, the pixels of the view
   of the columns of the group of of one color of the mask of the planes of the four
   of them all of of named of one write of a byte of of written, the runs of the
   pixels of next to one another of one color of the mask of the planes of the
   pixels of them of named of and the pixels of of one color of not of the mask of
   the planes of them of named of one at a time written being. */
static void R_DrawColumns(int x, colslot_t *slot, int ylo, int yhi)
{
#if defined(USE_COLUMNSPLANAR)
    /* of the modes planar of VGA of the rows of ylo to yhi, the union of the rows of
       the columns of the group of, of the renderer of the columns kept of written
       being, of the mask of the planes of the columns of every one of them of the row
       of the view of showing of named of: of the pixels of the view of the edges of
       one column at a time of none of, the columns of the group of the rows of the
       band of them of all of of showing of out of of the planes of them of not
       written of, of the pixels of the view of the columns of the group of none of
       touched of.  Of the two of the pointers of the loop of the rows of the middle of
       them of one of, the loop of them of the same of, the shape of the group of of
       the loop of the rows of of testing of of of none */
    (void)slot;

    COL_DRAW(x, ylo, yhi, *renderMid);
#else
    int equal = 1;
    int i;

    /* ylo, the highest of the tops of the columns of the group, and yhi, the
       lowest of their bottoms, are of the tests of the group telling, so none of
       the columns of it leaves the band of the group.

       'equal' tells the group of one height, a wall between two floors, which has
       no rows of the edges at all */
    for (i = 0; i < gslot; i++)
        if (slot[i].top != ylo || slot[i].bottom != yhi)
            equal = 0;

    if (!equal)
    {
        /* the rows of the two edges, of the rows of the band of the column of
           them none taking */
        for (i = 0; i < gslot; i++)
            R_DrawColumnEdges(slot + i, x + i, ylo, yhi);
    }

    /* the rows with all of the columns of the group, of one store of 32 bits of a
       row, the group of one light table and of one step being of the loop of the
       columns of them at once and the group of the tables, of the steps and of the
       sources of their own of the loop of the columns of them of their own */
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

/* the mask of the planes of the sequence controller of the byte of a row of the
   view of the column (x) of the view of of: of the detail of high of the one plane
   of the pixel of the view of it, of the detail of the low of the two of them, the
   number of the plane of the first of the pixels of the view of of the number of the
   column of the view of the byte of of taken, of the shift of the detail of it of,
   the number of the columns of the window of the view of the four of of aligned of
   of the setup of the renderer of of */
static int ColPlaneMask(int x)
{
    return (int)(((1 << planes) - 1) << (planes * (x & ((1 << shift) - 1))));
}

/* The rows of the group of of of probed of the colors of the pixels of the view of of
   taking of, of the strategy of the writes of the video of of naming of */
#define COL_PROBE 4

/* The state of the columns of the group of the renderer of the modes planar of them
   of, of the probe of the colors of them of of of filled and of the two of the loops of
   the writes of the video of of of read: the source and the light table of the column
   of, the position of the texture of the row of the top of it of, the step of it, the
   rows of the column of the view of showing of and the mask of the planes of it.

   The position of the texture of the row of the top of the column of of of named, the
   loops of the rows of the group of of of of, of the row of it of the position of them
   of of of walked of. */
static const byte *plsrc[COL_GSLOT];
static const lighttable_t *plmap[COL_GSLOT];
static fixed_t plfrac[COL_GSLOT];
static fixed_t plstep[COL_GSLOT];
static int pltop[COL_GSLOT];
static int plbot[COL_GSLOT];
static unsigned int plmask[COL_GSLOT];

/* Of the columns of the group of every one of the mask of the planes of it of of named
   of of the rows of it of all of of written: of the group of the write of the port of
   the mask of the planes of of the column of one of of of, of the rows of of none of,
   and of the write of the video of of the pixel of the view of one of, the two of them
   of the bus of the of of the write of one of of of, so the walls of the view of the
   near ones of of the pixels of their of the colors of none of one of taking of of. */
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

/* The rows of the group of of, of the pixels of the view of of the color of one of of
   taking of the byte of one of of written, the mask of the planes of of the planes of
   the pixels of the view of of named of: of the pixels of the view of the planes of the
   four of of of the write of one of of written, of the bus of of the writes of the most
   of of the write of one of of of, the walls of the view of the far ones of of the
   columns of their of the four of of the texels of them of of the little of of of of
   the color of the same of of of of taking of of the most of.

   Of the rows of them the pixels of the view of of the colors of their of taking of
   none of one of, of the planes of them of every one of the color of its of of written,
   of the mask of the planes of it of of named of, of the rows of of the least of of of,
   of the group of the pixels of the view of of the color of one of of taking of of them
   of the most of of of of named.

   Of the columns of the row of of showing of none of of the planes of them of of of not
   written of, of the mask of the planes of of the planes of the columns of the row of of
   showing of of of named of, so of the posts of the walls of the masked of and of the
   walls of the view of the far ones of of the rows of their of the wide of taking of, of
   the band of the rows of all of the columns of showing of of the empty of of of of,
   the group of the columns of them of the full of none of of of of of. */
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

    /* the position of the texture of the row of the first of the group of of the
       position of the column of it of the row of the top of of of of taken, of the
       walk of it of the rows of of of of added of as the position of it of of of walked
       of, at 32 bits of wrapped of */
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

        /* the colors of the columns of the row of the view of showing of of of taken
           and the mask of the planes of them of of joined, the colors of them of of the
           color of one of of taking of of of of */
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
                /* the pixels of the view of of the color of one of, the byte of the
                   video of one of of written of */
                
                *dest = c0;
            }
            else
            {
                /* of the row of the pixels of the view of of the color of one of of
                   taking of runs of the columns of them of, of the byte of the video of
                   one of of written of the mask of the planes of the pixels of the run of
                   of named of: of the texture of the blocks of the two of the two of of
                   of of the runs of of of of the most of, the pixels of the view of the
                   two of them of the four of them of none of one of taking of of of.

                   Of the runs of the rows of the group of of of the mask of the planes of
                   of of the write of the port of of of of named of none, so of the rows of
                   of of the runs of of the shapes of the same of of of the writes of the
                   port of of of of of. */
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

/* The rows of the middle of the group of the modes planar, of the four columns of them
   of the detail of high and of the two of them of the detail of the low at once: of the
   columns of a group the four planes of the one byte of a row of the video of them
   being, the byte of the row of them the same of the columns of a group of, so of the
   strategy of the writes of the video of of of named.

   Of the bus of the ISA of the writes of them of of the slow of of, both of the writes
   of the port of the mask of the planes of of and of the copies of the pixels of the
   view of of the video of of, of the writes of the video of of the less of of of of: of
   the group of the pixels of the view of of the color of one of of taking of of them of
   the most of of, of the loop of the rows of of of named, of the pixels of the view of
   the planes of the four of of of the write of one of of written of; of the pixels of
   the view of of the colors of their of none of one of taking of of, of the loop of the
   columns of of of named, of the write of the port of the mask of the planes of of the
   column of one of of of and of the write of the video of of the pixel of the view of
   one of of.

   Of the shape of the group of of of naming of, of the rows of them of the little of of
   of, COL_PROBE of them, the colors of the pixels of the view of of of taken and of the
   rows of them of the pixels of the view of of the color of one of of taking of of of
   counted, of the rows of of the three of the four of of of of taking of of the loop of
   the rows of of of of, of the columns of one at a time of them of written of none of.
   Of the rows of the probe of of the work of of of the little of of, of the writes of
   the bus of of of of the less of of, of the group of the rows of the little of of of
   of. */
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

    /* the state of the columns of the group of of of, the position of the texture of
       the row of the top of every one of them of of of of seeded of */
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

    /* the rows of them of of of probed, of the rows of the group of of of spread of,
       the colors of the pixels of the view of of of taken, of the pixels of the view of
       of the color of one of of taking of the rows of of of of counted */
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

    /* of the rows of the group of of the three of the four of of the pixels of the view
       of of the color of one of of taking of, of the loop of the rows of of of of: of the
       rows of of the pixels of the view of of the colors of their of taking of none of one
       of of, of the writes of the video of of and of the writes of the port of of of the
       most of of, of the columns of one at a time of them of written of, of the loop of
       the columns of of of of */
    if (probe && eq * 4 >= probe * 3)
        R_DrawPlanarRows();
    else
        R_DrawPlanarCols();
}

#endif

#if defined(USE_COLUMNSPLANAR)

/*
 * The renderer of the planes of them of the modes planar of VGA, of the options of
 * the FULL PLANAR of the walls of them, of the sprites of them and of the player
 * sprites of them, R_SetupVGAFuncs of r_main.c choosing it of its own switch of the
 * renderer of the wall of the detail of high of them and of the low of it, and of
 * its own switch of the renderer of the sprite and of the player sprite of the
 * detail of high of them and of the low of it.  R_DrawSprite and R_DrawPSprite of
 * r_things.c hand the columns kept of the sprites and of the player sprites over to
 * the view of the sprite of the end of them of, and of the frame of the end of the
 * player sprites of R_RenderPlayerView of r_main.c handing them over of.
 *
 * The renderer of the file of C of it, of no ASM of it, of the columns of the wall
 * and of the sprites and of the player sprites of the groups of the four of the
 * detail of high of them and of the two of the detail of the low of them keeping:
 * R_DrawColumnPlanarWall() is the column function of the seg loops of the walls of
 * it and of the sprites and of the player sprites of it, the columns of them of the
 * view of them keeping, and R_FlushPlanarWall() the columns kept of it handing over
 * to the video of the view, plane by plane of the video of them: of the plane of the
 * mask of the video of one of a pass of them of written and of the columns of them
 * of the plane of it of the pass of them drawn being, the rows of the top to the
 * bottom of every one of them of.
 *
 * Of the bus of the ISA of the 386 and of the 486 of them of the writes of them of of
 * the slow of, both of the writes of the port of the mask of the planes of of and of
 * the copies of the pixels of the view of of the video of of, of the writes of the
 * video of of the less of of of of: of the mask of the video of the wall of the four
 * writes of the port of it of written per wall of the detail of high of them and of
 * the two of the detail of the low of them, instead of of the column of the wall of
 * one write of it of the renderer of the columns kept of the quad of them, of the
 * write of a byte of the video of a row of them of the four columns of the group of
 * them being.
 *
 * The columns kept of the renderer of it are handed over to the video of the view by
 * the macros of the flush of the two of the headers of them, R_FLUSH_COLUMNS4() and
 * R_FLUSH_COLUMNS2(), as the columns kept of the quad of the renderer of the frame of
 * them are, of the columns kept of the quad of the renderer of the frame of them first
 * of being, the columns of the wall of them asked for after the sprites of them being.
 *
 * Of the detail of the potato of none being, the seg loops of the walls of the
 * normal of them of the renderer of them taking, R_DrawColumnPotato and
 * R_DrawColumnPotatoFastLEA of r_main.c choosing them, of the mask of the video of
 * the frame of one write of it of being.
 */

/* The column of the wall kept of the renderer of the planes of them: of the source of
   it of the texture, of the table of the light of it, of the position of the texture
   of the row of the top of it of, of the step of a row of it of, of the byte of the
   video of the view of the row of the top of it of, and of the rows of the view of
   it of.  Every one of them of the flush of R_FlushPlanarWall of them of read of
   being, of the columns kept of the wall of the renderer of them of one of of the
   position of the texture of the row of the top of it of, of the byte of the video of
   the view of the row of the top of it of, and of the number of the rows of them of
   of R_DrawColumnPlanarWall of them of kept of the columns of them of being. */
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

/* The number of the columns kept of the wall of the renderer of the planes of them:
   the three tiers of a column of the view of the seg loops of the walls of the
   normal of them (of the texture of the middle, of the top and of the bottom of them)
   of the 320 of the columns of the view being, of the columns of a wall of the view
   of all of them kept of one flush of them of named being, and of the columns of more
   than them of a group of the posts of the walls kept of masked of the flush of them
   of the full of them of taken being. */
#define PLANARWALL_COLS 1024

/* The number of the columns kept of the wall of one of the phases of them of the
   renderer of the planes of them: of the 80 of the columns of the view of one of the
   phases of them of the detail of high of them (of the four of the phases of them of
   the 320 of the columns of the view being) and of the detail of the low of them (of
   the two of the phases of them of the 160 of the columns of the view being), of the
   three of the tiers of a column of them of one of, of the columns of more than them
   of a group of the posts of the walls kept of masked of the flush of them of the
   full of them of taken being. */
#define PLANARWALL_PHASE_COLS (PLANARWALL_COLS / 4)

/* the columns kept of the wall of the renderer of the planes of them, of the phases
   of them of the detail of the frame of them of one of the regions of PLANARWALL_PHASE_COLS
   of them of the columns of one of the phases of them of kept of, and of the number of
   them of one of the phases of them of, R_DrawColumnPlanarWall of them keeping the
   columns of them of the region of the phase of the column of the view of them of and
   R_FlushPlanarWall of them handing them over to the video of the view, of the phase of
   them of one of the regions of them of one of of drawn being. */
static planarwallcol_t planarwallcols[PLANARWALL_COLS];
static int planarwallcount[4];
/* of the columns kept of the wall of the quad of the renderer of the planes of them
   of them of kept of being: of the columns kept of the wall of the quad of them of
   R_DrawColumnPlanarQuad of them of kept of being, and of the columns kept of the
   wall of the byte of them of R_DrawColumnPlanarWall of them of kept of being, of the
   detail of high of them of the stores of 32 bits of the video of one of them of the
   columns of the quad of them of written of, and of the detail of the low of them of
   of the bytes of one of them of the columns of them of written of */
static int planarwallquad;

/* The column function of the renderer of the planes of them: the column asked for,
   of the columns of the wall of the seg loops of them and of the columns of the
   sprites and of the player sprites of the options of the full planar of them of,
   joins the columns kept of them, of the groups of the four columns of the detail of
   high of them and of the two of the detail of the low of them them drawn plane by
   plane of the video of them when the columns kept are handed over to the view,
   R_FlushPlanarWall of it of.

   Of the columns kept of the wall of the full of, of the flush of the macros of the
   two of the headers of them handed over to the video of the view, the columns kept
   of the quad of the renderer of the frame of them first of being, the columns of the
   wall of them asked for after the sprites of them being. */
static void R_BufferPlanarColumn(void)
{
    int p;
    int n;

    /* of the column of the rows of it none, the seg loops asking for the tiers of a
       seg which are not seen */
    if (dc_yl > dc_yh)
        return;

    /* the phase of the column of the view of them of: of the detail of high of them
       of the four of the phases of them of the column of the view of them of (of the
       plane of the mask of the video of the column of them of one of of written being),
       of the detail of the low of them of the two of the phases of them of the column
       of the view of them of (of the pair of the planes of the mask of the video of the
       column of them of one of of written being) */
    if (detailshift == DETAIL_LOW)
        p = dc_x & 1;
    else
        p = dc_x & 3;

    n = planarwallcount[p];

    if (n >= PLANARWALL_PHASE_COLS)
    {
        /* the columns kept of the wall of the full: the columns kept of the frame of
           the two of the renderers of them and the columns kept of the wall of them
           handed over to the video of the view, of the columns kept of the quad of the
           renderer of the frame of them first of being */
        R_FLUSH_COLUMNS4();
        n = 0;
    }

    {
        planarwallcol_t *col = planarwallcols + p * PLANARWALL_PHASE_COLS + n;

        /* of the column of the flush of them of read of being: of the source of it of
           the texture, of the table of the light of it, of the position of the texture
           of the row of the top of it of seeded of (of the rows of the top of it of
           less of the center of the view of them of multiplied of the step of a row of
           it of being), of the step of a row of it of, of the byte of the video of the
           view of the row of the top of it of (of the row of the view of it of the
           ylookup of them of read of being and of the column of the view of it of
           shifted of the shift of the detail of them of being), and of the rows of the
           view of it of */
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

/* The column function of the renderer of the planes of them of the option of the full
   planar of them of: of the columns kept of the wall of the renderer of them of,
   R_FlushPlanarWall of them handing over to the video of the view, plane by plane of
   the video of them, of the bytes of one of them of the columns of them of the video
   of them of written of. */
void R_DrawColumnPlanarWall(void)
{
    planarwallquad = 0;
    R_BufferPlanarColumn();
}

/* The column function of the renderer of the planes of them of the option of the full
   quad of them of: of the columns kept of the wall of the renderer of them of, of the
   quad of the columns of them of the phase of one of them of kept of being, and of
   R_FlushPlanarWall of them handing over to the video of the view, plane by plane of
   the video of them, of the stores of 32 bits of the video of one of them of the four
   columns of the quad of them of the detail of high of them of, and of the bytes of
   one of them of the columns of the quad of them of none of them of the detail of the
   low of them of and of the columns of the quad of them of none of them of the group
   of them of written of. */
void R_DrawColumnPlanarQuad(void)
{
    planarwallquad = 1;
    R_BufferPlanarColumn();
}

/* of the rows of the column of the renderer of the planes of them of one of them of the video of the view, of the
   byte of one of them of the columns of them of written of, of the row of the start of them of and of the number of
   the rows of them of: of the position of the texture of the row of the start of it of seeded of (of the position of
   the texture of the row of the top of it of of added of the number of the rows of the top of it of of less of the row
   of the start of it of multiplied of the step of a row of it of being), of the byte of the video of the view of the
   row of the start of it of, and of the rows of the top to the bottom of them of them of written of of the column of
   it of, of the texel of the texture of the row of it of taken out of the position with the shift of the seven bits
   which are not signed, of the pixel of the light table of the texel of it of */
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

/* The columns kept of the quad of the renderer of the planes of them handed over to the video of the view, of the
   four columns of the phase of them of one of a group of them of the quad of them of the four bytes of the addresses
   of the video of one of them of the plane of them of the mask of written of with one store of 32 bits of the video of
   one of them: of the rows of the common of them of the four of them of them of the stores of 32 bits of them of of
   written of, and of the rows of the caps of the bottom of them and of the caps of the top of them of each of the
   columns of the group of none of them of the common of them of of the bytes of one of them of the columns of them of
   written of of.

   Of the addresses of the video of the row of zero of them of the next of them of the quad of them of consecutive of
   them of read of being, of none of the row of the top of it of them of the columns of the quad of them of them of
   read of being: of the byte of the video of the view of the row of the top of it of of less of the row of the top of
   it of multiplied of the stride of the rows of the view of them of being, of the group of the quad of them of of the
   rows of the common of them of none of of, and of the columns of the bytes of one of them of the columns of them of
   written of of.  Of the byte of the video of the view of the row of them of a column of one of them of the row of the
   top of it of them of is of the row of zero of it of of added of the row of the top of it of multiplied of the stride
   of the rows of them of of, of none of the row of the top of it of them of, so of the four columns of the quad of them
   of of the phase of one of them of them of the addresses of the video of the row of zero of them of consecutive of of
   them of the group of them of the quad of them of of none of the row of the top of it of them of them of read of
   being, and of the rows of the common of them of the four of them of them of the stores of 32 bits of them of of
   written of of none of the caps of them of.

   Of the columns kept of the quad of the renderer of the planes of them of them of read of being by
   R_DrawColumnPlanarQuad of them of, and R_FlushPlanarWall of it of calling of it of them of the detail of high of
   them of of being. */
static void R_FlushPlanarQuad(const planarwallcol_t *col, int n)
{
    int i;

    i = 0;

    while (i < n)
    {
        /* of the four columns of the group of the quad of them of the phase of one of them of, of the row of the top
           of it of each of the columns of them of, of the row of the end of it of each of them of (of the row of the
           top of it of added of the number of the rows of it of less of one of being), of the row of the start of the
           common of them of the four of them of them of (of the row of the top of the greatest of them of them of) and
           of the row of the end of the common of them of it of (of the row of the end of the least of them of them of
           of less of one of being) */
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

            /* of the addresses of the video of the row of zero of them of the next of them of the quad of them of
               consecutive of, of the address of the video of the row of zero of them of the quad of them of them of the
               four of aligned of, and of the rows of the common of them of none of of: of the store of 32 bits of the
               video of one of them of the four bytes of them of of written of */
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

                /* the rows of the common of them of the top to the bottom of them of the quad of them of the group of
                   them, of the texel of the texture of the column of one of them of the row of it of taken out of the
                   position with the shift of the seven bits which are not signed, of the pixel of the light table of
                   the texel of it them of the four bytes of the quad of them of combined of (of the byte of the column
                   of the next of them of shifted of the eight bits of them of being) of the store of 32 bits of the
                   video of one of them of written of, of the stride of the rows of the view of next to them of added
                   being, and of the position of the texture of the row of the next of them of them of the four columns
                   of them of advanced being */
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

                /* of the rows of the caps of the bottom of them of each of the columns of the quad of them of none of
                   them of the common of them of of the bytes of one of them of the columns of them of written of of,
                   of the rows of the top of it of it of less of the row of the start of the common of them of */
                if (yl0 < rstart)
                    R_PutPlanarColRows(c0, yl0, rstart - yl0);
                if (yl1 < rstart)
                    R_PutPlanarColRows(c1, yl1, rstart - yl1);
                if (yl2 < rstart)
                    R_PutPlanarColRows(c2, yl2, rstart - yl2);
                if (yl3 < rstart)
                    R_PutPlanarColRows(c3, yl3, rstart - yl3);

                /* of the rows of the caps of the top of them of each of the columns of the quad of them of none of them
                   of the common of them of of the bytes of one of them of the columns of them of written of of, of the
                   rows of the end of the common of them of of added of one of them of to the row of the end of it of
                   each of them of */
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

        /* of the column of the bytes of one of them of the video of them of written of, of the group of the quad of
           none of them of them of */
        R_PutPlanarColRows(col + i, col[i].yl, col[i].rows);

        i += 1;
    }
}

/* The columns kept of the wall handed over to the video of the view, plane by plane of
   the video of them: of the plane of the mask of the video of one of a pass of them of
   written and of the columns of the wall of them of the plane of it of the pass of them
   drawn being.  Of the detail of high of the four of the passes of them, of the plane
   of one of the column of the view of every one of them of, of the detail of the low
   of the two of them, of the planes of the two of the column of the view of every one
   of them of, the columns of the wall of the groups of the four columns of the detail
   of high of them and of the two of the detail of the low of them divided being, of the
   column of a group of the pass of the column of the view of the number of the group of
   it of of the pass of them drawn of.

   Of the columns kept of the wall of the regions of the phases of them of one of of
   kept of being by R_DrawColumnPlanarWall of them of: of the pass of one of them of
   reads of the region of the phase of it of of one of of, of no column of the pass of
   it of of scan of the columns of the other of the passes of them of none of being, of
   no column of the phase of the column of the view of it of not of, and of the mask of
   the planes of the sequence controller of none of the pass of them of of no column of
   it of kept of being written of. */
void R_FlushPlanarWall(void)
{
    int planes;
    int passes;
    int p;
    int i;

    /* of the columns kept of the wall of none, of the flush of them of no column of
       the video of the view of them of written of, of no mask of the planes of the
       sequence controller of them of written of */
    if (!planarwallcount[0] && !planarwallcount[1]
        && !planarwallcount[2] && !planarwallcount[3])
        return;

    /* the shape of the renderer of the frame, of the detailshift of the detail of the
       frame of them of: of the detail of high of the four of the passes of them, of the
       plane of one of the column of them, of the detail of the low of the two of them,
       of the planes of the two of the column of them, the number of the column of the
       view of the byte of a row of the video of it of of taken being */
    if (detailshift == DETAIL_LOW)
    {
        planes = 2;
        passes = 2;
    }
    else
    {
        planes = 1;
        passes = 4;
    }

    for (p = 0; p < passes; p++)
    {
        const planarwallcol_t *col;
        int n = planarwallcount[p];

        planarwallcount[p] = 0;

        /* of the columns kept of the phase of the pass of it of none, of the mask of
           the planes of the sequence controller of none of the pass of them of written
           of and of the rows of the video of none of them of drawn of */
        if (!n)
            continue;

        /* the mask of the planes of the sequence controller of the column of the pass
           (p) of them of written, of the one write of the port of it of the pass of
           them being */
        outp(SC_MASK, (int)(((1 << planes) - 1) << (planes * p)));

        col = planarwallcols + p * PLANARWALL_PHASE_COLS;

        if (planarwallquad && detailshift == DETAIL_HIGH)
        {
            /* the columns kept of the quad of the renderer of the planes of them
               handed over to the video of the view, of the stores of 32 bits of the
               video of one of them of the four columns of the phase of them of one of
               a group of them of the quad of them of */
            R_FlushPlanarQuad(col, n);
        }
        else
        {
            for (i = 0; i < n; i++, col++)
            {
                const byte *source = col->source;
                const lighttable_t *map = col->map;
                fixed_t frac = col->frac;
                fixed_t step = col->step;
                byte *dest = col->dest;
                int rows = col->rows;

                /* the rows of the top to the bottom of the column, of the texel of the
                   texture of the row of it of taken out of the position with the shift
                   of the seven bits which are not signed, of the pixel of the light
                   table of the texel of it of written of the byte of the video of one of
                   of, of the stride of the rows of the view of next to them of added
                   being */
                do
                {
                    *dest = map[source[COL_TEXEL(frac)]];
                    frac += step;
                    dest += COL_STRIDE;
                } while (--rows);
            }
        }
    }

    /* the four planes of the video of them all of named of, of the pixels of the view
       of the columns of the wall of them of the pass of them of none of touched of */
    outp(SC_MASK, COL_PLANES);
}

#endif

/* the group (g) of none of the columns kept left, of the list of the groups of
   columns kept of it taken, the last one of the list of them to its place moved, and
   of the bit of it of gmask cleared */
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

/* the columns kept of the group (g) drawn one at a time, of the left of them to
   the right, and the group left of none of them.

   Of the modes planar of of of none: of the renderer of the rows of the middle of
   them of the columns of the group of kept none of of, of the mask of the planes of
   them of of of named. */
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

/* The columns of the group (g) drawn of the rows of their band with the renderer
   of the columns kept, of a group starting at an aligned column of the view: of the
   modes of the four bytes of a row of them of the renderer of the file of asm of
   them, of the modes planar of VGA of the renderer of them of the file of C of, the
   four planes of the one byte of a row of the video of the columns of a group of.

   Of the modes planar of the columns of the group of kept none of of of the renderer
   of the columns kept of, of the mask of the planes of them of of of named, of the
   row of the view of showing of none of, so of the groups of the columns of them of
   the full of none of of, of the posts of the walls of the masked of and of the segs
   of the walls of the far ones of, of the rows of the edges of one column at a time
   of none of and of the writes of the port of the mask of the planes of them of the
   runs of of of less of.  Of the group of the byte of a row of the view of of aligned
   of none of the column of the left of one at a time of written, the columns of its
   right of of the group of of of walked of, the band of the group and the rows of the
   view of it of of the columns of it of kept of of of. */
static void R_DrawGroup(int g)
{
    colslot_t *slot = groupslot[g];
    int x = slotx[g];

#if defined(USE_COLUMNSPLANAR)
    int n = pending[g];
    int rt, rb;
    int i;

    /* of the byte of a row of the view of of aligned of the columns of none of of the
       group of of of the left of one at a time of written of, the columns of them of
       their right of of the group of of of walked of */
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

        /* the rows of the view of the columns of the group of kept of they touching,
           of the lowest of their tops to the highest of their bottoms, of the columns
           of the group of kept of recomputed of the columns of them of of moved of */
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
        /* of the columns of the group of none of moved of, the rows of the view of it
           of of the state of the group of of taken of */
        rt = rowtop[g];
        rb = rowbot[g];
    }

    /* the slots of the group to the slots of the renderer of them of of, of the copy of
       them of none of: of the renderer of the rows of the middle of of the file of C of
       them of the slots of the group of of of, of the columns (n) of it of kept of of
       of reading of, of the columns of them of kept none of of of of reading of none of
       being */
    renderSlots = groupslot[g];
    renderCols = n;
#else
    int i;

    if (((x + alignx) & alignmask) != 0)
    {
        /* the group has to start at an aligned column, so the leftmost column
           goes on its own and the columns of its right are kept for the group of
           the next column, the band of the group and the rows of the view it
           touching being of the columns kept then */
        R_DrawColumnAll(&slot[0], x);

        for (i = 0; i < gslot - 1; i++)
            slot[i] = slot[i + 1];

        slotx[g] = x + 1;
        pending[g] = gslot - 1;
        colp--;

        /* the band of the group and the rows of the view of it recomputed of the
           columns kept, of the writes to the state of the group of the one of them
           at the end */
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
    /* of the rows of the union of the rows of the columns kept of the renderer of of,
       of the mask of the planes of the columns of every one of them of the row of of
       showing of named, of the rows of the edges of one column at a time of none of */
    R_DrawColumns(x, slot, rt, rb);
#else
    /* the slots of the group to the slots of the renderer of them, the renderer
       reading none of the rows of them */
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

/* The columns kept of the group (g) drawn and the group left of none of them, of
   the group of the columns of it of a group the four bytes of a row of them written
   at once, of the modes planar of VGA of the one write of a byte of the video of
   the four planes of the mask of them of named of, and of a group of less of them
   the columns drawn one at a time. */
static void R_EndGroup(int g)
{
    int i;

    /* The groups kept of the columns asked for before the columns of the group
       ended, of a column of the one x of the view of the two of them and of the
       rows of them touching, are handed over to the view first, the segs of the
       view being asked for of the farther one to the nearer one, the wall of the
       tier of the top of a seg being under the wall of the tier of its bottom of it
       and the posts of a column of a wall masked of the rows of them of none to the
       other being under the posts of the columns of the rows above them.

       Of the group ended taken of the list of the groups of columns kept, the last
       one of the list of them to its place moved, so of the group of the columns
       asked for of the number of it of gseq[] below the group ended the loop of the
       list of them testing again. */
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
    /* of the modes planar of the columns of the group of kept of all of, of the group
       of them of the full of none of, of the renderer of the columns kept of of, the
       columns of them of kept none of of the mask of the planes of of of of named */
    R_DrawGroup(g);
#else
    if (pending[g] == gslot)
        R_DrawGroup(g);
    else
        R_FlushGroup(g);
#endif
}

/* The columns kept drawn and the groups of them left of none of them, of the
   group of the columns asked for first to the group of the columns asked for the
   last, of the number of them of gseq[] the lower one being the group of the
   columns asked for first: the segs of the view being asked for of the farther one
   to the nearer one, so the wall of the seg asked for the last, the nearer one of
   the view, is drawn over the walls of the segs asked for before it.

   The macros of the flush of the two of the headers of them, R_FLUSH_COLUMNS2() and
   R_FLUSH_COLUMNS4(), call this of the renderer of the frame one of them being: the
   seg loops of the walls of the view of the tiers of them of, of the masked loops of
   the posts of the walls of the view of them of, and of the loops of the sprites of
   the view of the end of one, the sprites of the view of asked for of the farther one
   to the nearer one being, so the sprite of the nearer one of the view of the sprite
   of the farther one of the view over drawn of.

   The sprite of one patch of the cache of the WAD of taken being, of the cache of
   them the patch of the sprite of the next of the cache of moved of of, so of the
   columns kept the columns of the patch of it of pointing of none left of.

   The player sprites of the columns kept of none taking, of them the one of the two
   of them of the frame of the end at drawn of, of the rows of the view of the bottom
   of the tiers of them of the walls of the view over taking, so of the order of the
   drawing of the player sprites of none kept of, of the frame of the end the columns
   kept handed over to the view of.

   The walls of the flatter of and of the sprites of the translucency of the columns
   kept of none taking, of the pixels of the screen of them of read of the pixels of
   them of written of being. */
void R_FlushColumn(void)
{
    int i, best;

    /* of the list of the groups of columns kept the group of the columns asked
       for first of them drawn every one of them */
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

/* the column function of the seg loops of the walls and of the loops of the
   sprites of the renderer of the frame: the column asked for joins the group kept
   of its tier when it is of the next column of the view of it and of rows which
   leave the band of the group none, and of a column which none of the groups can
   take the columns kept of them are drawn first.

   The posts of a column of a sprite are of the group of them of none joining, the
   column asked for of the columns of the group kept the last being, of the post of
   the next of the same column of the rows of the group of them of the next of them
   of taking, so of the post of the first of the group drawn of and of the post of
   the next of a group of it of opened of */
static void R_DrawColumnKeep(void)
{
    lighttable_t *map;
    int g, i;

    /* the column of no rows, the seg loops asking for the tiers of a seg which
       are not seen */
    if (dc_yl > dc_yh)
        return;

    map = COL_MAP(dc_colormap);

    /* The group of the column asked for, of the groups of columns kept the one of
       the columns of it kept of the column of the view next to them of their left
       and of the rows of them leaving the band of the group of rows none, of the
       list of the groups of columns kept of them testing.

       Of the groups of them more than one of the column asked for matching, the
       group of the columns asked for first of taken, the seg of the columns of it
       being the farther one of the view, so of the order of the walls of the segs of
       none breaking being.  The columns of the tier of the top of a seg join the
       group of them of the tier of them, the group of the tier of the top of them
       the columns of the tier of its bottom of them not joining, for the band of the
       rows of the group of them of the two of the tiers being of the narrow.

       Of the pixels of the column asked for a group of the columns asked for after
       the columns of it covering, the column asked for of the group of it of none
       joining, the pixels of the column asked for of a nearer seg of the view taken
       being of none to the view.  The group of the number of the requests of its
       columns the last one of the pixels of the column asked for covering of taken,
       of the groups of the number of the requests of their columns of it greater none
       of the pixels of the column asked for covering, the segs of the view asking for
       the tier of the top of a column before the tier of its bottom of it.
    */
    g = -1;

    if (nglist == 1)
    {
        /* the case of the segs of one tier and of the walls of one post, the
           columns of the view of one group only being kept and the pixels of the
           column asked for of none of the groups kept covered */
        g = glist[0];

        if (!COL_MATCH(g))
            g = -1;
    }
    else if (nglist > 1)
    {
        /* the number of the requests of the columns of the group kept of the last
           one of the pixels of the column asked for covering, of the groups of the
           number of the requests of their columns of it greater none covering */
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
        /* The columns of the view of the x of the column asked for of more groups
           kept, one group of the columns of a tier of a seg and of a post of a wall
           masked, the segs of the columns of the groups kept being the farther ones
           of the view of the seg of the column asked for: their columns are handed
           over to the view first, the wall of the column asked for being drawn over
           the walls of them.  Of the segs of one tier and of the walls of one post,
           the columns of the view of one group only being kept, none of them of the
           x of the column asked for being. */
        if (nglist > 1)
        {
            /* the groups kept of the x of the column asked for ended of the list
               of them, the list of them of the place of the group of it the last one
               of them moved being, of the first of the list of them testing again */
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
        /* the group of none of the columns kept: the seg loops ask for the tier
           of the top of a seg before the tier of its bottom and for the posts of a
           column of the view of the first of them to the last one, so every one of
           their tiers and every one of their posts keeps a group of its own */
        g = 0;

        while (g < COL_GROUP && (gmask & COL_BIT(g)))
            g++;

        if (g >= COL_GROUP)
        {
            /* none of the groups of none of the columns kept, the segs of the view
               asking for more tiers of them and more posts of them than the groups of
               the renderer: of the groups kept the one of the columns asked for first,
               its number of gseq[] the lower one of them, is handed over to the view,
               its columns of them drawn one at a time, and of the group of it the
               column asked for opens it again, the columns of the tiers of them and of
               the posts of them keeping the groups of their own. */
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
        /* the group of the column asked for full: of the groups kept of the
           columns asked for before it, the group ended of the x of them and of their
           rows touching */
        R_EndGroup(g);
    }

    busy = -1;
}

/* The shape of one of the two renderers of the file: the detail of it, the
   columns of a group of them and the bytes of a pixel of the view of the detail of
   it, the planes of a pixel of the view of the modes planar of them, the slots of
   the renderer of asm of them and the variables of them of the x,
   of the first row and of the number of the rows of the group drawn, the pointers
   of the loops of its middle rows and the writer of a run of rows of one column of
   it.  The column function of the seg loops of the two of them is R_DrawColumnKeep,
   of the shape of the renderer of the frame it reading. */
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

/* Called when the renderers of the frame are set up and the renderer of the
   columns kept of none of them of asked for being, the walls of the sprites of of
   the option of the normal of of taken being: the columns kept of the frame of the
   before of dropped of, so of the macro of the columns kept of of the frames of the
   after of none of the columns of them of drawn of. */
void R_ResetColumns(void)
{
    int i;

    /* every one of the groups of none of its columns kept left */
    for (i = 0; i < COL_GROUP; i++)
        pending[i] = 0;

    nglist = 0;
    gmask = 0;
    busy = -1;
    gcount = 0;
    colp = 0;
#if defined(USE_COLUMNSPLANAR)
    /* the columns kept of the wall of the renderer of the planes of them dropped,
       of the regions of the phases of them of one of of */
    planarwallcount[0] = 0;
    planarwallcount[1] = 0;
    planarwallcount[2] = 0;
    planarwallcount[3] = 0;
    planarwallquad = 0;
#endif
}

/* The setup of the renderer of the frame: the columns kept of the frame before
   are dropped and the shape of the renderer of it is taken.

   The column function of the renderer of the frame is returned, and the function
   asked for of the other detail levels and of the views of the modes which do not
   keep the four bytes of a row for the columns of a group, the renderers of them
   writing a pixel of one, of two and of four bytes.  Of the modes planar of VGA of
   the four pixels of the screen of the one byte of the address of the memory of the
   video of them being, the plane of the one pixel of the four of them of the two
   low bits of the number of the column of the screen of it being, the pixel of the
   view of it of the mask of the planes of the sequence controller of them of named
   and of the one write of a byte of the memory of the video of of written, so of
   the four columns of a group of the detail of high of them the four planes of the
   one byte of a row of the view of them being, the detail of the low of them of the
   two pairs of the planes of it of, the address of the byte of the row of them of
   the number of the column of the screen of the pixel of the view of a quarter of
   it being. */
static void (*R_SetupColumn(void (*fallback)(void), const colcfg_t *cfg))(void)
{
#if !defined(USE_COLUMNSPLANAR)
    unsigned long base;
#else
    int i;
#endif

    /* the columns kept of the frame before dropped */
    R_ResetColumns();

    /* the shape of the renderer of the frame, the state of the file being one */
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
    /* the columns of a group of the number of the byte of a row of the view of the
       number of the column of the view of them of taken being, so of the address of
       the memory of the video of them of none of the alignment of named of: the byte
       of a row of the view of the four pixels of the screen of of, of the window of
       the view of the pixels of the screen of the four of aligned of taking of, the
       detail of the low of the pixel of the view of the pixels of the screen of the
       two of of.  Of the number of the column of the window of the view of the four
       of aligned of none of the function asked for returned of, the address of the
       byte of a row of the view of the columns of a group of of of of of */
    if ((viewwindowx & 3) != 0)
        return fallback;

    /* the mask of the planes of the column of the number of a group of of of of
       named, the planes of a pixel of the view of the detail of the renderer of it of
       of: of the detail of high of the plane of one of the column of of, of the detail
       of the low of the planes of the two of of of, the columns of a group of the four
       planes of the one byte of a row of the video of of */
    for (i = 0; i < COL_GSLOT; i++)
        planemask[i] = (unsigned int)(((1 << planes) - 1) << (planes * i));

    /* the columns of a group of the number of the column of the view of the byte of a
       row of the view of them of of taking being, of the four of of of the detail of
       high and of the two of of of the detail of the low of, of the window of the view
       of of four in four aligned it of */
    alignx = 0;
#else
    /* the address of the first column of the first row of the view, the rows of
       the view being of the units of four bytes of them of the modes of the guard
       above */
#if defined(MODE_VBE2_DIRECT)
    base = (unsigned long)destview;
#else
    base = (unsigned long)ylookup[0] + (unsigned long)columnofs[0];
#endif

    /* of the address of the first column of the view of less of the units of four
       bytes of them the groups of them of none aligned being, the function asked for
       returned */
    if ((base & ((1UL << cfg->bits) - 1UL)) != 0)
        return fallback;

    alignx = (int)((base >> cfg->bits) & (unsigned long)alignmask);
#endif

    return R_DrawColumnKeep;
}

#if defined(USE_COLUMNSPLANAR)
/* the renderer of the two columns of the detail of the low of the modes planar, the
   two of them the two pairs of the planes of the one byte of a row of the video of
   them of, of the mask of the planes of the pixels of the view of the column of of of
   named being, of the pixel of the view of the column of the even of of of the two of
   the planes of them of the low of and of the pixel of the view of the column of the
   odd of of of the two of them of the high of, the loop of the rows of the middle of
   the file of C of them of of */
static const colcfg_t col2cfg =
{
    DETAIL_LOW, 2, 1, 2,
    col2slots, &col2x, &col2y, &col2rows,
    &col2midfunc, &col2midallfunc,
    R_DrawRunPlanar
};

/* the renderer of the four columns of the detail of high of the modes planar, the
   four of them the four planes of the one byte of a row of the video of them of, of
   the mask of the planes of the one of the column of the view of of of named and of
   the mask of the planes of the four of them all of of of the pixels of the view of
   one color of all of the columns of taking of, the loop of the rows of the middle of
   the file of C of them of of */
static const colcfg_t col4cfg =
{
    DETAIL_HIGH, 4, 2, 1,
    col4slots, &col4x, &col4y, &col4rows,
    &col4midfunc, &col4midallfunc,
    R_DrawRunPlanar
};
#else
/* the renderer of the two columns of the detail of the low, the two of them
   being the four bytes of a row of the view of it */
static const colcfg_t col2cfg =
{
    DETAIL_LOW, 2, 1, 0,
    col2slots, &col2x, &col2y, &col2rows,
    &col2midfunc, &col2midallfunc,
    R_DrawRunWord
};

/* the renderer of the four columns of the detail of high, the four of them being
   the four bytes of a row of the view of it */
static const colcfg_t col4cfg =
{
    DETAIL_HIGH, 4, 0, 0,
    col4slots, &col4x, &col4y, &col4rows,
    &col4midfunc, &col4midallfunc,
    R_DrawRunByte
};
#endif

/* Called when the renderers of the frame are set up: the renderer of the two
   columns of the detail of the low is returned, and the function asked for of the
   other detail levels and of the views which do not keep the four bytes of a row for
   the two columns of a group. */
void (*R_SetupColumn2(void (*fallback)(void)))(void)
{
    return R_SetupColumn(fallback, &col2cfg);
}

/* Called when the renderers of the frame are set up: the renderer of the four
   columns of the detail of high is returned, and the function asked for of the other
   detail levels and of the views which do not keep the four bytes of a row for the
   four columns of a group.  A view which does not start at a word is drawn with the
   renderer, the columns in front of the first group of its rows being drawn one at a
   time. */
void (*R_SetupColumn4(void (*fallback)(void)))(void)
{
    return R_SetupColumn(fallback, &col4cfg);
}

#endif
