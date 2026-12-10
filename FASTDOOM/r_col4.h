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
//	Wall renderer of r_col.c for DETAIL_HIGH, which maps four columns at a
//	time; DETAIL_LOW's two columns live in the same file, r_col2.h.
//

*/

#ifndef __R_COL4__
#define __R_COL4__

/* The video-mode guard macros below, because r_draw.h includes this header
   before the seg loops include their own mode */
#include "options.h"

/*
 * The renderer keeps the wall columns the seg loops ask for, four of a group,
 * and draws the group with one 32-bit store per row: four view columns are the
 * four bytes of a row only when the mode keeps one view byte per pixel and the
 * view is at the 1:1 detail level, which is what R_SetupColumn4() sets up.  The
 * buffered modes and MODE_VBE2_DIRECT are drawn with it, for the CPUs with no
 * tuned column renderer, and the VGA planar modes, where DETAIL_HIGH's four
 * columns are the four planes of the view row byte: a group is one video byte
 * write per row, the sequencer's plane mask naming all four; when the four view
 * pixels are not one color, a pixel is written one at a time and the mask names
 * that pixel's planes.  The scaled views, the text modes and the 16-color CGA,
 * CVB and 512-column modes are not, since their four columns are not four video
 * pixels of one write.
 *
 * The renderer lives in r_col.c, which holds both renderers at once -- the
 * DETAIL_LOW two-column one below it -- since the kept-column bookkeeping of
 * the two is the same and the state is one: R_SetupColumn4() and
 * R_SetupColumn2() in the file give the frame's renderer its shape, and the
 * setup drops the columns kept from the previous frame.  The two-column header
 * lives in the file too; the macros of the two headers belong to their own seg
 * loops.
 *
 * The kept columns point into the WAD cache, which the seg loops purge when
 * they take a lump, so every such loop hands the kept columns to the view
 * first with R_FLUSH_COLUMNS4(), which tests colp, the number of columns the
 * frame renderer keeps, and calls nothing when none is kept.  In the VGA planar
 * modes it also hands over the kept columns of the planar wall renderer below,
 * keyed on the number of columns the wall renderer keeps; R_FlushPlanarWall()
 * calls nothing when none is kept.  In the modes with no renderer the macro is
 * nothing, though still shaped as a call.
 *
 * The texture position of a row is kept in the format of the assembly column
 * renderers of the modes, and the renderer is checked against them byte for
 * byte over the seg loops' column shapes.
 *
 * The middle rows of a group of one light table and one step -- what a seg of
 * one texture gives -- go to col4.asm's loop over the row's four bytes: the
 * four columns' positions in machine registers, and MMX registers for MMX CPUs.
 * r_main.c picks between the two by its CPU switch, writing col4midfunc, as it
 * picks colfunc and skyfunc.  The groups of more than one light table, more than
 * one step or sources of more than one stride go to col4.asm's register loop,
 * where every column has its own source, table and step; r_main.c picks the
 * col4midallfunc pointer the same way.  The MMX and SSE2 loops walk the row's
 * four positions and take the four texels into registers, the source byte loads
 * and light-table pixels sitting in machine registers across the three of them.
 */

/* The renderer's modes, for the reason of the paragraph above: the macro below
   is in the files that keep the renderer out of their build, and so is r_main.c's
   switch that picks the mid-row loop. */
/* The VGA planar modes keep a view row's four adjacent pixels in the video
   byte's four planes, so DETAIL_HIGH's four view columns are the byte's four
   planes, and DETAIL_LOW's two view columns are too, one column taking the
   byte's two planes.  The C renderer writes the video byte one at a time, the
   sequencer's plane mask names the planes the written view pixels go to, and
   all four planes are named when the four pixels take one view color, so the
   byte's four pixels are written in one video write.  The half-screen modes are
   included too; the view window takes a group's four columns of one byte, and
   the window's column count is aligned to four */
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF)
#define USE_COLUMNSPLANAR
#endif

#if (defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT) || defined(USE_COLUMNSPLANAR)) \
    && !defined(MODE_CGA16) && !defined(MODE_CVB) && !defined(MODE_CGA512)
#define USE_COLUMNS4

/* Hands the frame renderer's kept columns to the view; one function serves the
   two renderers. */
void R_FlushColumn(void);

/* Drops the previous frame's kept columns; no frame renderer has kept columns
   yet. */
void R_ResetColumns(void);

#if defined(USE_COLUMNSPLANAR)
/* The VGA planar modes' planar renderer, for the FULL PLANAR options of the
   walls, the sprites and the player sprites: R_DrawColumnPlanarWall() is the
   column function used by the seg loops of the walls, the sprites and the
   player sprites; it keeps the columns of the DETAIL_HIGH groups of four and
   the DETAIL_LOW groups of two, and R_FlushPlanarWall() hands the columns it
   keeps to the view video plane by plane: one video plane mask is written per
   pass, and that pass's columns of the plane are drawn.  The two headers' flush
   macros, R_FLUSH_COLUMNS4() and R_FLUSH_COLUMNS2(), hand the renderer's kept
   columns to the view, as with the frame renderer's quad kept columns;
   r_things.c's R_DrawSprite hands the sprites' kept columns to the view at the
   end of the sprite, and R_DrawPSprite hands the player sprites' kept columns
   to the view at the end of the player sprite. */
void R_DrawColumnPlanarWall(void);
/* FULL QUAD column function: buffers like R_DrawColumnPlanarWall; written with
   32-bit stores, one plane per pass */
void R_DrawColumnPlanarQuad(void);
/* Flush of the buffered columns: the assembly renderer of plancol.asm */
void R_FlushPlanarWall(void);
#endif

/* The middle rows of a group of four columns of one light table and one step:
   the group's kept columns are in col4slots, their x in col4x, their first row
   in col4y and their count in col4rows, which r_col.c writes before the call.
   The renderer is kept in col4midfunc, the scalar loop by default, and r_main.c
   picks the MMX CPUs' loop by its CPU switch, as it picks the other per-mode
   renderers. */
void R_DrawColumns4Mid(void);
void R_DrawColumns4MidMMX(void);
void R_DrawColumns4MidSSE2(void);

#if !defined(USE_COLUMNSPLANAR)
extern void (*col4midfunc)(void);
#endif

/* The middle rows of the same four kept columns, for a group that is not of one
   light table, one step or sources of one stride, so every column of the group
   walks its own source, table, step and row position: col4.asm's
   machine-register loop, the MMX CPUs' register loop, or the Pentium 4's SSE2
   instructions, over the same x, the same first row and the same row count of
   the file's data.  Every one of the three writes the view row's four bytes
   with one 32-bit store; the loop is kept in col4midallfunc, the
   machine-register loop by default, and r_main.c picks it by its CPU switch, as
   it picks the one-light-table, one-step column loop above. */
void R_DrawColumns4MidAll(void);
void R_DrawColumns4MidAllMMX(void);
void R_DrawColumns4MidAllSSE2(void);

#if !defined(USE_COLUMNSPLANAR)
extern void (*col4midallfunc)(void);
#endif

/* The number of view columns the seg loops keep; of the file's two renderers
   one keeps them -- the frame renderer keeps them and the other keeps none --
   so the flush macro flushes only the frame renderer's */
extern int colp;

/* The frame's column function for the kept columns; the views draw four columns
   at a time, the others fall back */
void (*R_SetupColumn4(void (*fallback)(void)))(void);

#define R_CHOOSE_COLUMNS4(fallback) R_SetupColumn4(fallback)
#if defined(USE_COLUMNSPLANAR)
/* Hands the frame renderer's quad kept columns and the planar renderer's wall
   kept columns to the view video, the quad kept columns first, since the wall
   columns are asked for after the sprites */
#define R_FLUSH_COLUMNS4() do { if (colp) R_FlushColumn(); R_FlushPlanarWall(); } while (0)
#else
#define R_FLUSH_COLUMNS4() do { if (colp) R_FlushColumn(); } while (0)
#endif
#define R_RESET_COLUMNS4() R_ResetColumns()

#else

#define R_CHOOSE_COLUMNS4(fallback) (fallback)
#define R_FLUSH_COLUMNS4() ((void)0)
#define R_RESET_COLUMNS4() ((void)0)

#endif

#endif
