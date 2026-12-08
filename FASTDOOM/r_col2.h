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
//	Wall renderer of r_col.c, which maps two columns at a time of the
//	detail of the low, the four columns of the detail of high of the same
//	file, r_col4.h being of it.
//

*/

#ifndef __R_COL2__
#define __R_COL2__

/* the macros of the mode of the video of the guard below, for the header of
   r_draw.h includes this one before the seg loops include the mode of their
   own, as of the header of the four columns above */
#include "options.h"

/*
 * The renderer keeps the wall columns the seg loops ask for, of the two of a
 * group, and draws the group with one 32 bit store per row: the detail of the
 * low keeps two bytes of the view for one pixel of it, so the two columns of a
 * group are the four bytes of a row of the view, which is what
 * R_SetupColumn2() tells, the mode of the same detail drawing one column with
 * two stores of 16 bits of them.
 *
 * The renderer is of the file of r_col.c, which is of the two of the renderers
 * at once, of the four columns of the detail of high above it, for the
 * bookkeeping of the columns kept of the two of them is the same, of the state
 * of it being one: R_SetupColumn2() and R_SetupColumn4() of the file give the
 * shape of the renderer of the frame, and the columns kept of the frame before
 * are dropped by the setup of it.  The header of the four columns is of the
 * file as well, the macros of the two of the headers of them being of the seg
 * loops of their own.
 *
 * The renderer is of the detail of the low, the detail of one pixel of each
 * row of the four columns of r_col4.h being of it of its own, and of the same
 * modes of the four of them: the buffered modes and MODE_VBE2_DIRECT, of the
 * CPUs which have no column renderer tuned for them, and the planar modes of
 * VGA, of the two planes of the one byte of a row of them the column of the view
 * of the even of taking, so the two columns of a group of the four planes of the
 * one byte of them, which the renderer of the file of C of the byte of the video
 * of one at a time of written, the mask of the planes of the sequencer of the
 * planes of the pixels of the view of written of named, the four planes of them
 * all of of naming of the pixels of the view of one color of the two of them
 * taking being.  The scaled views, the text modes and the modes of CGA of sixteen
 * colours, of CVB and of 512 columns are not, for two of their columns are not
 * four pixels of the video of one write of them of written.
 *
 * The columns kept point into the WAD cache, which the seg loops purge when
 * they take a lump, so every such loop hands the columns kept to the view
 * first with R_FLUSH_COLUMNS2(), which tests colp, the number of the columns
 * kept of the renderer of the frame being, of its own and calls nothing when
 * none is kept.  Of the modes planar of VGA it hands the columns kept of the
 * wall renderer of the planes of them of r_col4.h over to the view as well, of
 * the number of the columns kept of the renderer of the wall of it being,
 * R_FlushPlanarWall() of it calling nothing when none is kept.  Of the modes
 * without the renderer the macro is of nothing, of the shape of a call still.
 *
 * The texture position of a row is kept in the format of the assembly column
 * renderers of the modes of the detail of the low, and the renderer is
 * compared with them byte for byte over the shapes of the columns of the seg
 * loops.
 *
 * The middle rows of a group of one light table and of one step, which is what
 * a seg of one texture gives, and the groups of more than one light table, of
 * more than one step and of sources of more than one stride, of every column
 * of the group of the source, of the table and of the step of its own, are of
 * the loops of the file, which walk the two positions of a row and write the
 * four bytes of it with one store of 32 bits.  The loops are kept in
 * col2midfunc and in col2midallfunc, of the two of the file by default, as the
 * loops of the four columns are of col4.asm, so the loop of a CPU of the file
 * of asm of them is chosen by r_main.c of its own switch of the CPU, as it
 * chooses the renderer of the four of them and the renderers of a mode.
 *
 * Of the modes planar the loop of the rows of the middle is of the file of C of
 * them, of the two of the details of the four of the rows of one loop of them
 * being, of the byte of the video of one at a time of written being, so of the
 * two of the details of the one of the pointers of them, the loop of the rows of
 * the middle and the loop of the rows of the middle of the columns of more than
 * one light table being, the same of them of pointing of the file of C of them.
 */

/* The modes of the renderer, of the reason of the paragraph above: of the
   macro below are the files which keep the renderer out of their build, and of
   it the switch of r_main.c which chooses the column function of the detail of
   the low.  The two of the headers of the renderers of the file guard of the
   same shape, for the two of the renderers of them are of the one file. */
/* of the two modes planar of the detail of the low of the view, of the four
   planes of the one byte of the video of them the two of the column of the view
   of the number of the even of a group of taking being, the renderer of the file
   of C of the byte of the video of one at a time of written, the mask of the
   planes of the sequencer of the planes of the pixels of the view of written of
   named, the four planes of them all of of naming of the pixels of the view of
   one color of the two of them taking being */
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF)
#define USE_COLUMNSPLANAR
#endif

#if (defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT) || defined(USE_COLUMNSPLANAR)) \
    && !defined(MODE_CGA16) && !defined(MODE_CVB) && !defined(MODE_CGA512)
#define USE_COLUMNS2

/* The columns kept of the renderer of the frame handed over to the view, of the
   two of the renderers of the one function of them being. */
void R_FlushColumn(void);

/* The columns kept of the frame before dropped, of the renderer of the columns
   kept of none of the renderers of the frame of asked for being. */
void R_ResetColumns(void);

#if defined(USE_COLUMNSPLANAR)
/* The renderer of the planes of them of the modes planar of VGA, of the options of
   the FULL PLANAR of the walls of them, of the sprites of them and of the player
   sprites of them: R_DrawColumnPlanarWall() is the column function of the seg loops
   of the walls of it and of the sprites and of the player sprites of it, the columns
   of them of the groups of the four of the detail of high of them and of the two of
   the detail of the low of them keeping, and R_FlushPlanarWall() the columns kept of
   it handing over to the video of the view, plane by plane of the video of them: of
   the plane of the mask of the video of one of a pass of them of written and of the
   columns of them of the plane of it of the pass of them drawn being.  The macros of
   the flush of the two of the headers of them, R_FLUSH_COLUMNS4() and
   R_FLUSH_COLUMNS2(), hand the columns kept of the renderer of it over to the view,
   as the columns kept of the quad of the renderer of the frame of them are,
   R_DrawSprite of r_things.c handing the columns kept of the sprites over to the view
   of the sprite of the end of them of, and R_DrawPSprite of it handing the columns
   kept of the player sprites over to the view of the player sprite of the end of them
   of. */
void R_DrawColumnPlanarWall(void);
/* The column function of the renderer of the planes of them of the option of the full
   quad of them of: of the columns kept of the wall of the renderer of them of the
   quad of the columns of them of the phase of one of them of kept of being, and of
   R_FlushPlanarWall of them handing over to the video of the view, plane by plane of
   the video of them, of the stores of 32 bits of the video of one of them of the four
   columns of the phase of them of one of a group of them of the quad of them of the
   detail of high of them of, and of the bytes of one of them of the columns of the
   quad of them of none of them of the detail of the low of them of and of the columns
   of the quad of them of none of them of the group of them of written of. */
void R_DrawColumnPlanarQuad(void);
void R_FlushPlanarWall(void);
#endif

/* The middle rows of a group of two columns of one light table and of one
   step: the group of the columns kept in col2slots, of the x of them in
   col2x, of the first of their rows in col2y and of their number in col2rows,
   which r_col.c writes before the call.  The renderer of them is kept in
   col2midfunc, of the loop of the file by default, and of the loop of a CPU of
   the file of asm of them, which r_main.c chooses of its own switch of the
   CPU, as it chooses the renderers of a mode. */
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

/* The middle rows of the same two columns kept, of a group which is not of one
   light table, of one step, or of sources of one stride, so of every column of
   the group the source, the table, the step and the position of a row are
   walked on their own: of the loop of the file, and of the loop of a CPU of the
   file of asm of them, of the same x, of the same first row and of the same
   number of rows of the data of the file.  Every one of them writes the four
   bytes of a row of the view with one store of 32 bits; the loop of them is
   kept in col2midallfunc, of the loop of the file by default, and r_main.c
   chooses it of its own switch of the CPU, as it chooses the loop of the
   columns of one light table and of one step above. */

/* the number of the columns of the seg loops kept of the view, of the two of
   the renderers of the file being one, the renderer of the frame one of them
   being and the columns kept of the other of none, the macro of the flush of
   the renderer of the frame of none of them being */
extern int colp;

/* the column function of the frame of the columns kept, of the views of the
   detail of the low drawn two columns at a time, the fallback of the others */
void (*R_SetupColumn2(void (*fallback)(void)))(void);

#define R_CHOOSE_COLUMNS2(fallback) R_SetupColumn2(fallback)
#if defined(USE_COLUMNSPLANAR)
/* the columns kept of the quad of the renderer of the frame of them and the columns
   kept of the wall of the renderer of the planes of them handed over to the video of
   the view, of the columns kept of the quad of the renderer of the frame of them
   first of being, the columns of the wall of them asked for after the sprites of them
   being */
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
