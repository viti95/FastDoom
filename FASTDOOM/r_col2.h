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
//	Wall renderer of r_col.c for DETAIL_LOW, which maps two columns at a
//	time; DETAIL_HIGH's four columns live in the same file, r_col4.h.
//

*/

#ifndef __R_COL2__
#define __R_COL2__

/* The video-mode guard macros below, because r_draw.h includes this header
   before the seg loops include their own mode, as with the four-column header
   above */
#include "options.h"

/*
 * The renderer keeps the wall columns the seg loops ask for, two of a group,
 * and draws the group with one 32-bit store per row: DETAIL_LOW keeps two view
 * bytes per pixel, so a group's two columns are the four bytes of a view row,
 * which is what R_SetupColumn2() sets up; the same detail draws a single column
 * with two 16-bit stores.
 *
 * The renderer lives in r_col.c, which holds both renderers at once -- the
 * DETAIL_HIGH four-column one above it -- since the kept-column bookkeeping of
 * the two is the same and the state is one: R_SetupColumn2() and
 * R_SetupColumn4() in the file give the frame's renderer its shape, and the
 * setup drops the columns kept from the previous frame.  The four-column header
 * lives in the file too; the macros of the two headers belong to their own seg
 * loops.
 *
 * This is the DETAIL_LOW renderer; DETAIL_HIGH's one-pixel-per-row four columns
 * of r_col4.h are their own, but the two share the same modes: the buffered
 * modes and MODE_VBE2_DIRECT, for the CPUs with no tuned column renderer, and
 * the VGA planar modes, where a view row byte's two planes are taken by the
 * even view column, so a group's two columns are the four planes of the one
 * byte.  The C renderer writes the video byte one at a time, the sequencer's
 * plane mask names the planes the written view pixels go to, and all four
 * planes are named when the two columns take one view color.  The scaled views,
 * the text modes and the 16-color CGA, CVB and 512-column modes are not, since
 * their two columns are not four video pixels of one write.
 *
 * The kept columns point into the WAD cache, which the seg loops purge when
 * they take a lump, so every such loop hands the kept columns to the view
 * first with R_FLUSH_COLUMNS2(), which tests colp, the number of columns the
 * frame renderer keeps, and calls nothing when none is kept.  In the VGA planar
 * modes it also hands over the kept columns of r_col4.h's planar wall renderer,
 * keyed on the number of columns the wall renderer keeps; R_FlushPlanarWall()
 * calls nothing when none is kept.  In the modes with no renderer the macro is
 * nothing, though still shaped as a call.
 *
 * The texture position of a row is kept in the format of the DETAIL_LOW
 * assembly column renderers, and the renderer is checked against them byte for
 * byte over the seg loops' column shapes.
 *
 * The middle rows of a group of one light table and one step -- what a seg of
 * one texture gives -- and the groups of more than one light table, more than
 * one step and sources of more than one stride, where every column of the group
 * has its own source, table and step, are handled by the file's loops, which
 * walk the row's two positions and write its four bytes with one 32-bit store.
 * The loops are kept in col2midfunc and col2midallfunc, the file's own by
 * default; the four columns' loops are in col4.asm, so r_main.c picks the file's
 * asm CPU loop by its CPU switch, as it picks the four-column renderer and the
 * per-mode renderers.
 *
 * In the planar modes the mid-row loop is the file's C one: the two details
 * share one loop over the four rows, since the video byte is written one at a
 * time, so the two details share one pointer each -- the mid-row loop and the
 * more-than-one-light-table mid-row loop both point at the file's C loop.
 */

/* The renderer's modes, for the reason of the paragraph above: the macro below
   is in the files that keep the renderer out of their build, and so is r_main.c's
   switch that picks the DETAIL_LOW column function.  The two renderer headers
   guard the file the same way, since both renderers live in the one file. */
/* In the view's two DETAIL_LOW planar modes, a view row byte's four planes are
   taken by the group's even view column in two of them: the C renderer writes
   the video byte one at a time, the sequencer's plane mask names the planes the
   written view pixels go to, and all four planes are named when the two columns
   take one view color */
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF)
#define USE_COLUMNSPLANAR
#endif

#if (defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT) || defined(USE_COLUMNSPLANAR)) \
    && !defined(MODE_CGA16) && !defined(MODE_CVB) && !defined(MODE_CGA512)
#define USE_COLUMNS2

/* Hands the frame renderer's kept columns to the view; one function serves the
   two renderers. */
void R_FlushColumn(void);

/* Drops the previous frame's kept columns; no frame renderer has kept columns
   yet. */
void R_ResetColumns(void);

#if defined(USE_COLUMNSPLANAR)
/* The VGA planar modes' planar renderer, for the FULL PLANAR options of the
   walls, the sprites and the player sprites: R_DrawColumnPlanarWall() is the
   column function of the seg loops of the walls, sprites and player sprites;
   it keeps the columns of the DETAIL_HIGH groups of four and the DETAIL_LOW
   groups of two, and R_FlushPlanarWall() hands the columns it keeps to the view
   video plane by plane: one video plane mask is written per pass, and that
   pass's columns of the plane are drawn.  The two headers' flush macros,
   R_FLUSH_COLUMNS4() and R_FLUSH_COLUMNS2(), hand the renderer's kept columns
   to the view, as with the frame renderer's quad kept columns; r_things.c's
   R_DrawSprite hands the sprites' kept columns to the view at the end of the
   sprite, and R_DrawPSprite hands the player sprites' kept columns to the view
   at the end of the player sprite. */
void R_DrawColumnPlanarWall(void);
/* FULL QUAD column function: buffers like R_DrawColumnPlanarWall; written with
   32-bit stores, one plane per pass */
void R_DrawColumnPlanarQuad(void);
/* Flush of the buffered columns: the assembly renderer of plancol.asm */
void R_FlushPlanarWall(void);
#endif

/* The middle rows of a group of two columns of one light table and one step:
   the group's kept columns are in col2slots, their x in col2x, their first row
   in col2y and their count in col2rows, which r_col.c writes before the call.
   The renderer is kept in col2midfunc, the file's own loop by default, or the
   file's asm CPU loop, which r_main.c picks by its CPU switch, as it picks the
   per-mode renderers. */
void R_DrawColumns2Mid(void);
void R_DrawColumns2MidMMX(void);
void R_DrawColumns2MidSSE2(void);
void R_DrawColumns2MidAll(void);
void R_DrawColumns2MidAllMMX(void);
void R_DrawColumns2MidAllSSE2(void);

#if !defined(USE_COLUMNSPLANAR)
extern void (*col2midfunc)(void);
extern void (*col2midallfunc)(void);
#endif

/* The middle rows of the same two kept columns, for a group that is not of one
   light table, one step or sources of one stride, so every column of the group
   walks its own source, table, step and row position: the file's loop, or the
   file's asm CPU loop, over the same x, the same first row and the same row
   count of the file's data.  Every one writes the view row's four bytes with one
   32-bit store; the loop is kept in col2midallfunc, the file's own by default,
   and r_main.c picks it by its CPU switch, as it picks the one-light-table,
   one-step column loop above. */

/* The number of view columns the seg loops keep; of the file's two renderers
   one keeps them -- the frame renderer keeps them and the other keeps none --
   so the flush macro flushes only the frame renderer's */
extern int colp;

/* The frame's column function for the kept columns; the DETAIL_LOW views draw
   two columns at a time, the others fall back */
void (*R_SetupColumn2(void (*fallback)(void)))(void);

#define R_CHOOSE_COLUMNS2(fallback) R_SetupColumn2(fallback)
#if defined(USE_COLUMNSPLANAR)
/* Hands the frame renderer's quad kept columns and the planar renderer's wall
   kept columns to the view video, the quad kept columns first, since the wall
   columns are asked for after the sprites */
#define R_FLUSH_COLUMNS2() do { if (colp) R_FlushColumn(); R_FlushPlanarWall(); } while (0)
#else
#define R_FLUSH_COLUMNS2() do { if (colp) R_FlushColumn(); } while (0)
#endif
#define R_RESET_COLUMNS2() R_ResetColumns()

#else

#define R_CHOOSE_COLUMNS2(fallback) (fallback)
#define R_FLUSH_COLUMNS2() ((void)0)
#define R_RESET_COLUMNS2() ((void)0)

#endif

#endif
