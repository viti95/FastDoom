;
; Copyright (C) 1993-1996 Id Software, Inc.
; Copyright (C) 1993-2008 Raven Software
; Copyright (C) 2016-2017 Alexey Khokholov (Nuke.YKT)
;
; This program is free software; you can redistribute it and/or
; modify it under the terms of the GNU General Public License
; as published by the Free Software Foundation; either version 2
; of the License, or (at your option) any later version.
;
; This program is distributed in the hope that it will be useful,
; but WITHOUT ANY WARRANTY; without even the implied warranty of
; MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
; GNU General Public License for more details.
;
;============================================================================
;
; DESCRIPTION:
;   The flush of the planar column renderer of the VGA planar modes
;   (MODE_X, MODE_Y, MODE_Y_HALF): it hands the wall, sprite and psprite
;   columns buffered by R_DrawColumnPlanarWall and R_DrawColumnPlanarQuad
;   in r_col.c to VRAM plane by plane, so that the VGA sequencer plane mask
;   (SC_MASK, 0x3C5) is written once per plane pass instead of once per
;   column.
;
;   FULL PLANAR (planarwallquad = 0): one pass per phase of the detail, one
;   byte store per column row; the plane mask enables every plane of the
;   phase at once (one plane per phase at DETAIL_HIGH, two at DETAIL_LOW).
;
;   FULL QUAD (planarwallquad = 1): one pass per plane of every phase; a
;   group of four buffered columns whose rows share a common band and whose
;   row-zero VRAM addresses are consecutive and 4-byte aligned is drawn with
;   one 32-bit store per band row, masked to exactly one plane; the columns
;   that fail the group test, and the rows above and below a group's band,
;   fall back to byte stores.  No store ever spans more than one plane.
;
;   The buffer layout (planarwallcol_t in r_col.c), the SC_MASK values and
;   the order of the passes mirror the C renderer this replaces exactly.
;
; NOTES:
;   Only for the VGA planar modes: macros.inc maps MODE_X and MODE_Y_HALF to
;   MODE_Y, so MODE_Y guards the whole file.  The C file keeps a compile-time
;   check of the size of planarwallcol_t, which keeps the offsets below in
;   step with the C struct.
;
;============================================================================

BITS 32
%include "macros.inc"

%ifdef MODE_Y

%include "defs.inc"

; the planar column buffer of r_col.c: the buffered columns, the count of the
; columns buffered in each phase, and the flush strategy (1 = FULL QUAD,
; 0 = FULL PLANAR)
extern _planarwallcols
extern _planarwallcount
extern _planarwallquad
extern _detailshift

; planarwallcol_t layout (r_col.c): every member a 4-byte field of a 4-byte
; aligned struct, so the offsets are the member order
PW_SIZE   equ 28        ; sizeof(planarwallcol_t)
PW_SOURCE equ 0         ; byte *source: the texture column
PW_MAP    equ 4         ; lighttable_t *map: COL_MAP, aligned to 256 bytes
PW_FRAC   equ 8         ; fixed_t frac: the texture position of the top row
PW_STEP   equ 12        ; fixed_t step: the texture position step of a row
PW_DEST   equ 16        ; byte *dest: the VRAM address of the top row
PW_ROWS   equ 20        ; int rows: the view rows of the column
PW_YL     equ 24        ; int yl: the top view row of the column

; columns buffered per phase region (PLANARWALL_PHASE_COLS in r_col.c)
PW_PHASE_COLS equ 256
; bytes between the top rows of two adjacent VRAM columns (COL_STRIDE)
PW_STRIDE     equ PLANEWIDTH

; the VGA sequencer plane-mask port (SC_MASK of r_col.c)
SC_MASKPORT   equ SC_INDEX + 1

; DETAIL_LOW of the detail_t enum (doomdef.h)
DETAIL_LOW    equ 1

BEGIN_BSS_SECTION

align 4

; the scratch of the flush: the outer loops keep their state here, because the
; row loops and the row helpers use every register
fw_p      equ 0         ; the phase of the pass being flushed
fw_q      equ 4         ; the plane of the FULL QUAD sub-pass
fw_n      equ 8         ; the columns buffered in the phase
fw_idx    equ 12        ; the column of the phase being flushed
fw_colptr equ 16        ; the pointer of the buffered column being flushed
fw_phases equ 20        ; the phases of the frame's detail (4 or 2)
fw_planes equ 24        ; the planes written per pass (1 or 2)
fw_rstart equ 28        ; the first row of the band of a FULL QUAD group
fw_rend   equ 32        ; the last row of the band of a FULL QUAD group
fw_c0     equ 36        ; the pointer of the first column of the group
fw_k      equ 40        ; the column counter of the caps of a group
fw_frac   equ 44        ; the texture position of each column of the band (4)
fw_step   equ 60        ; the row step of each column of the band (4)
fw_src    equ 76        ; the texture source of each column of the band (4)
fw_map    equ 92        ; the light table of each column of the band (4)
fw_dest   equ 108       ; the VRAM address of the band row of the group
fw_rows   equ 112       ; the rows of the band of the group
FW_SCRATCH equ 116

fwscratch:
    resd FW_SCRATCH/4

BEGIN_CODE_SECTION

;--------------------------------------------------------------------
; DrawColAll: writes all the rows of one buffered column to VRAM, one
; byte per row (FULL PLANAR, and the columns of a FULL QUAD group that
; fail the group test and the caps above and below its band).
;
;   in:  esi = the pointer of the buffered column
;   clobbers eax, ebx, ecx, edx, esi, edi, ebp
;--------------------------------------------------------------------
DrawColAll:
    mov ebx, [esi+PW_YL]          ; the rows start at the top row
    mov ecx, [esi+PW_ROWS]
    ; fall into DrawColRange

;--------------------------------------------------------------------
; DrawColRange: writes rows [rowstart, rowstart + rows) of one buffered
; column to VRAM, one byte per row: seeds the texture position for the
; first row (the top-row position plus the rows above it times the step),
; starts at its VRAM address, and walks the column top to bottom -- each
; row's texel taken from the position (the unsigned seven-bit shift of
; the byte renderers of the mode) and light-tabled to the pixel, the byte
; of the source naming its pixel of the light table as the low byte of
; the address of the table written over by the source byte.
;
;   in:  esi = the pointer of the column, ebx = the first row,
;        ecx = the rows
;   clobbers eax, ebx, ecx, edx, esi, edi, ebp
;--------------------------------------------------------------------
DrawColRange:
    ; delta = rowstart - yl: the rows above the top row of the column
    mov eax, ebx
    sub eax, [esi+PW_YL]
    ; frac = col->frac + delta * col->step
    mov edx, [esi+PW_STEP]
    imul edx, eax
    add edx, [esi+PW_FRAC]
    ; dest = col->dest + delta * PW_STRIDE
    mov edi, [esi+PW_DEST]
    mov ebp, eax
    imul ebp, PW_STRIDE
    add edi, ebp
    ; the rows loop: ebp = the rows left and ecx = the texture source of
    ; the column, registers of the loop
    mov ebp, ecx
    test ebp, ebp
    jz  short DrawColRange_done
    mov ecx, [esi+PW_SOURCE]
DrawColRange_loop:
    ; the texel of the row: the unsigned shift of the position
    mov eax, edx
    shr eax, 25
    ; the pixel of the light table: the low byte of the address of the
    ; table (256-byte aligned) written over by the byte of the source
    mov ebx, [esi+PW_MAP]
    mov bl, [ecx+eax]
    movzx eax, byte [ebx]
    mov [edi], al
    add edx, [esi+PW_STEP]
    add edi, PW_STRIDE
    dec ebp
    jnz DrawColRange_loop
DrawColRange_done:
    ret

;--------------------------------------------------------------------
; R_FlushPlanarWall: hands the columns buffered by R_DrawColumnPlanarWall
; and R_DrawColumnPlanarQuad over to VRAM, plane by plane: FULL QUAD
; (planarwallquad) with one 32-bit store per band row of a group of four
; columns, one plane per pass, or FULL PLANAR byte by byte, one pass per
; phase.  DETAIL_HIGH keeps four phases of one plane each, DETAIL_LOW two
; phases of two planes each; nothing buffered returns without touching
; the plane mask, and every flush leaves it with all four planes enabled
; (COL_PLANES of r_col.c).
;
;   clobbers nothing outside the pushes below
;--------------------------------------------------------------------
CODE_SYM_DEF R_FlushPlanarWall
    push        eax
    push        ebx
    push        ecx
    push        edx
    push        esi
    push        edi
    push        ebp

    ; nothing buffered in any phase: return without a mask write
    mov         eax, [_planarwallcount]
    or          eax, [_planarwallcount+4]
    or          eax, [_planarwallcount+8]
    or          eax, [_planarwallcount+12]
    jz          fw_done

    ; the phases and the planes of the frame's detail: DETAIL_HIGH writes
    ; four phases of one plane each, DETAIL_LOW two phases of two planes
    mov         dword [fwscratch+fw_phases], 4
    mov         dword [fwscratch+fw_planes], 1
    cmp         dword [_detailshift], DETAIL_LOW
    jne         fw_havecfg
    mov         dword [fwscratch+fw_phases], 2
    mov         dword [fwscratch+fw_planes], 2
fw_havecfg:
    mov         dword [fwscratch+fw_p], 0
    cmp         dword [_planarwallquad], 0
    jne         fw_quadphase

;--------------------------------------------------------------------
; FULL PLANAR: one pass per phase, byte stores; the mask enables every
; plane of the phase at once: ((1 << planes) - 1) << (planes * phase)
;--------------------------------------------------------------------
fw_bytephase:
    mov         eax, [fwscratch+fw_p]
    cmp         eax, [fwscratch+fw_phases]
    jae         fw_finish
    ; the columns buffered in the phase; none: no mask write for the phase
    mov         ecx, [_planarwallcount + eax*4]
    test        ecx, ecx
    jz          fw_bynext
    mov         [_planarwallcount + eax*4], dword 0
    mov         [fwscratch+fw_n], ecx
    ; the mask of the phase
    movzx       ecx, byte [fwscratch+fw_planes]
    mov         edx, 1
    shl         edx, cl
    dec         edx
    mov         ecx, [fwscratch+fw_planes]
    imul        ecx, eax
    shl         edx, cl
    mov         al, dl
    mov         dx, SC_MASKPORT
    out         dx, al
    ; the phase region of the buffer
    mov         eax, [fwscratch+fw_p]
    imul        eax, PW_PHASE_COLS*PW_SIZE
    add         eax, _planarwallcols
    mov         [fwscratch+fw_colptr], eax
    mov         dword [fwscratch+fw_idx], 0
fw_bycol:
    mov         eax, [fwscratch+fw_idx]
    cmp         eax, [fwscratch+fw_n]
    jae         fw_bynext
    mov         esi, [fwscratch+fw_colptr]
    call        DrawColAll
    add         dword [fwscratch+fw_colptr], PW_SIZE
    inc         dword [fwscratch+fw_idx]
    jmp         fw_bycol
fw_bynext:
    inc         dword [fwscratch+fw_p]
    jmp         fw_bytephase

;--------------------------------------------------------------------
; FULL QUAD: one pass per plane of every phase; the mask is one plane,
; 1 << (planes * phase + plane), so no store spans two planes
;--------------------------------------------------------------------
fw_quadphase:
    mov         eax, [fwscratch+fw_p]
    cmp         eax, [fwscratch+fw_phases]
    jae         fw_finish
    ; the columns buffered in the phase; none: no mask write for the phase
    mov         ecx, [_planarwallcount + eax*4]
    test        ecx, ecx
    jz          fw_qnext
    mov         [_planarwallcount + eax*4], dword 0
    mov         [fwscratch+fw_n], ecx
    ; the phase region of the buffer
    mov         eax, [fwscratch+fw_p]
    imul        eax, PW_PHASE_COLS*PW_SIZE
    add         eax, _planarwallcols
    mov         [fwscratch+fw_colptr], eax
    mov         dword [fwscratch+fw_idx], 0
    mov         dword [fwscratch+fw_q], 0
fw_qsub:
    ; the mask of the pass: the one plane of the phase
    mov         edx, [fwscratch+fw_planes]
    imul        edx, [fwscratch+fw_p]
    add         edx, [fwscratch+fw_q]
    mov         ecx, edx
    mov         eax, 1
    shl         eax, cl
    mov         dx, SC_MASKPORT
    out         dx, al
    ; the columns of the phase
fw_qcol:
    mov         eax, [fwscratch+fw_idx]
    cmp         eax, [fwscratch+fw_n]
    jae         fw_qsubnext
    ; a full group of four left?  the fourth column of the group is the
    ; column i+3, so four are left when i+3 is below the count
    mov         edx, eax
    add         edx, 3
    cmp         edx, [fwscratch+fw_n]
    jae         fw_qbytecol
    ; the first column of the group
    mov         ebx, [fwscratch+fw_colptr]
    mov         ecx, eax
    imul        ecx, PW_SIZE
    add         ebx, ecx
    ; the band of the group: the rows common to the four columns, from the
    ; greatest top row to the least end row (top + rows - 1) minus one
    mov         ecx, [ebx+PW_YL]
    mov         [fwscratch+fw_rstart], ecx
    mov         edx, ecx
    add         edx, [ebx+PW_ROWS]
    dec         edx
    mov         [fwscratch+fw_rend], edx
    mov         esi, 1
fw_grpband:
    cmp         esi, 4
    jae         fw_grpbanddone
    mov         eax, esi
    imul        eax, PW_SIZE
    add         eax, ebx
    mov         ecx, [eax+PW_YL]
    cmp         ecx, [fwscratch+fw_rstart]
    jle         fw_grpband1
    mov         [fwscratch+fw_rstart], ecx
fw_grpband1:
    mov         ecx, [eax+PW_ROWS]
    add         ecx, [eax+PW_YL]
    dec         ecx
    cmp         ecx, [fwscratch+fw_rend]
    jge         fw_grpband2
    mov         [fwscratch+fw_rend], ecx
fw_grpband2:
    inc         esi
    jmp         fw_grpband
fw_grpbanddone:
    ; an empty common band: the group falls back to byte stores
    mov         eax, [fwscratch+fw_rend]
    cmp         eax, [fwscratch+fw_rstart]
    jl          fw_qbytecol
    ; the row-zero VRAM addresses of the four columns (dest - yl*PW_STRIDE)
    ; must be consecutive and 4-byte aligned: row0 of the group aligned to
    ; four, and row0k of the other columns row0 + k
    mov         ecx, [ebx+PW_DEST]
    mov         edx, [ebx+PW_YL]
    imul        edx, PW_STRIDE
    sub         ecx, edx
    test        ecx, 3
    jnz         fw_qbytecol
    mov         [fwscratch+fw_c0], ebx
    mov         [fwscratch+fw_dest], ecx
    mov         esi, 1
fw_grpaddr:
    cmp         esi, 4
    jae         fw_grpaddrdone
    mov         eax, esi
    imul        eax, PW_SIZE
    add         eax, ebx
    mov         ecx, [eax+PW_DEST]
    mov         edx, [eax+PW_YL]
    imul        edx, PW_STRIDE
    sub         ecx, edx
    sub         ecx, [fwscratch+fw_dest]
    cmp         ecx, esi
    jne         fw_qbytecol
    inc         esi
    jmp         fw_grpaddr
fw_grpaddrdone:
    ; the band setup: the VRAM address of the band row of the first column,
    ; the texture positions of the four columns at the band start, their
    ; steps, sources and light tables
    mov         eax, [fwscratch+fw_rstart]
    sub         eax, [ebx+PW_YL]
    mov         ecx, [ebx+PW_DEST]
    mov         edx, eax
    imul        edx, PW_STRIDE
    add         ecx, edx
    mov         [fwscratch+fw_dest], ecx
    mov         esi, 0
fw_grpsetup:
    cmp         esi, 4
    jae         fw_grpsetupdone
    mov         eax, esi
    imul        eax, PW_SIZE
    add         eax, ebx
    mov         ecx, [eax+PW_SOURCE]
    mov         [fwscratch+fw_src+esi*4], ecx
    mov         ecx, [eax+PW_MAP]
    mov         [fwscratch+fw_map+esi*4], ecx
    mov         ecx, [eax+PW_STEP]
    mov         [fwscratch+fw_step+esi*4], ecx
    ; frac_k = frac_k + (rstart - yl_k) * step_k
    mov         edx, [fwscratch+fw_rstart]
    sub         edx, [eax+PW_YL]
    imul        edx, [eax+PW_STEP]
    add         edx, [eax+PW_FRAC]
    mov         [fwscratch+fw_frac+esi*4], edx
    inc         esi
    jmp         fw_grpsetup
fw_grpsetupdone:
    mov         eax, [fwscratch+fw_rend]
    sub         eax, [fwscratch+fw_rstart]
    inc         eax
    mov         [fwscratch+fw_rows], eax
    ; the band rows top to bottom: each column's texel taken from its
    ; position and light-tabled, the four bytes combined (the next column
    ; shifted eight bits, the leftmost column in the low byte) into one
    ; 32-bit store; the position of the row advanced by the step, as the
    ; kept-columns quad renderer of the frame does
    mov         edi, [fwscratch+fw_dest]
    mov         ebp, [fwscratch+fw_rows]
fw_bandloop:
    ; the pixel of the leftmost column
    mov         eax, [fwscratch+fw_frac]
    shr         eax, 25
    mov         edx, [fwscratch+fw_src]
    mov         ebx, [fwscratch+fw_map]
    mov         bl, [edx+eax]
    movzx       eax, byte [ebx]
    ; the pixel of the second column
    mov         ecx, [fwscratch+fw_frac+4]
    shr         ecx, 25
    mov         edx, [fwscratch+fw_src+4]
    mov         ebx, [fwscratch+fw_map+4]
    mov         bl, [edx+ecx]
    movzx       ecx, byte [ebx]
    shl         ecx, 8
    or          eax, ecx
    ; the pixel of the third column
    mov         edx, [fwscratch+fw_frac+8]
    shr         edx, 25
    mov         esi, [fwscratch+fw_src+8]
    mov         ebx, [fwscratch+fw_map+8]
    mov         bl, [esi+edx]
    movzx       edx, byte [ebx]
    shl         edx, 16
    or          eax, edx
    ; the pixel of the fourth column
    mov         edx, [fwscratch+fw_frac+12]
    shr         edx, 25
    mov         esi, [fwscratch+fw_src+12]
    mov         ebx, [fwscratch+fw_map+12]
    mov         bl, [esi+edx]
    movzx       edx, byte [ebx]
    shl         edx, 24
    or          eax, edx
    ; the row of the view: one store of the four bytes of the four columns
    mov         [edi], eax
    add         edi, PW_STRIDE
    ; the texture positions of the next row
    mov         ecx, [fwscratch+fw_frac]
    add         ecx, [fwscratch+fw_step]
    mov         [fwscratch+fw_frac], ecx
    mov         edx, [fwscratch+fw_frac+4]
    add         edx, [fwscratch+fw_step+4]
    mov         [fwscratch+fw_frac+4], edx
    mov         esi, [fwscratch+fw_frac+8]
    add         esi, [fwscratch+fw_step+8]
    mov         [fwscratch+fw_frac+8], esi
    mov         eax, [fwscratch+fw_frac+12]
    add         eax, [fwscratch+fw_step+12]
    mov         [fwscratch+fw_frac+12], eax
    dec         ebp
    jnz         fw_bandloop
    ; the rows of the group above its band: from the top of the column to
    ; the band start minus one, byte by byte
    mov         dword [fwscratch+fw_k], 0
fw_capstop:
    mov         eax, [fwscratch+fw_k]
    cmp         eax, 4
    jae         fw_capstopdone
    mov         ecx, eax
    imul        ecx, PW_SIZE
    add         ecx, [fwscratch+fw_c0]
    mov         edx, [ecx+PW_YL]
    cmp         edx, [fwscratch+fw_rstart]
    jae         fw_capstopbot
    mov         ebx, edx
    mov         esi, ecx
    mov         ecx, [fwscratch+fw_rstart]
    sub         ecx, ebx
    call        DrawColRange
fw_capstopbot:
    ; the rows of the group below its band: from the band end plus one to
    ; the bottom of the column, byte by byte
    mov         eax, [fwscratch+fw_k]
    mov         ecx, eax
    imul        ecx, PW_SIZE
    add         ecx, [fwscratch+fw_c0]
    mov         edx, [ecx+PW_YL]
    add         edx, [ecx+PW_ROWS]
    dec         edx
    cmp         edx, [fwscratch+fw_rend]
    jle         fw_capstopnext
    mov         ebx, [fwscratch+fw_rend]
    inc         ebx
    mov         esi, ecx
    mov         ecx, edx
    inc         ecx
    sub         ecx, ebx
    call        DrawColRange
fw_capstopnext:
    inc         dword [fwscratch+fw_k]
    jmp         fw_capstop
fw_capstopdone:
    add         dword [fwscratch+fw_idx], 4
    jmp         fw_qcol
    ; the column that failed the group test: byte by byte
fw_qbytecol:
    mov         ebx, [fwscratch+fw_colptr]
    mov         eax, [fwscratch+fw_idx]
    imul        eax, PW_SIZE
    add         ebx, eax
    mov         esi, ebx
    call        DrawColAll
    add         dword [fwscratch+fw_idx], 1
    jmp         fw_qcol
fw_qsubnext:
    inc         dword [fwscratch+fw_q]
    mov         eax, [fwscratch+fw_q]
    cmp         eax, [fwscratch+fw_planes]
    jb          fw_qsub
fw_qnext:
    inc         dword [fwscratch+fw_p]
    jmp         fw_quadphase

    ; every flush leaves the sequencer with all four planes enabled
fw_finish:
    mov         al, 0x0f
    mov         dx, SC_MASKPORT
    out         dx, al
fw_done:
    pop         ebp
    pop         edi
    pop         esi
    pop         edx
    pop         ecx
    pop         ebx
    pop         eax
    ret

%endif