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
; DESCRIPTION: Assembly texture mapping routines for planar VGA mode
;

BITS 32
%include "macros.inc"

%ifdef MODE_Y
%include "defs.inc"

extern _destview
extern _viewheight

; the pool of the spans of the rows of the frame, and the head of the list
; of them of every row of the video, of the renderer of the rows
extern _planerowspans
extern _planerowhead

BEGIN_DATA_SECTION
lutx2:      db 1,3,7,15
lutx1:      db 15,14,12,8

dest:       dd 0
endplane:   dd 0
curplane:   dd 0
frac:       dd 0
fracpstep:  dd 0
curx:       dd 0
curpx:      dd 0
endpx:      dd 0
loopcount:  dd 0

; the state of the renderer of the rows of the spans, of the slots of the
; data of it, as the slots of the dest and of the frac of the spans above:
; the renderer of the rows uses no stack of the them, of the machine of the
; 386 and of the 486, keeping the state of the loops of the rows of them
; and of the spans of them over the slots, and writing the memory of the
; video with the only writes of the memory of the loops of the pixels
rrowsrow:   dd 0
rrowsrows:  dd 0
rrowsplane: dd 0
rrowshead:  dd 0
rrowsspan:  dd 0
rrowsend:   dd 0
rrowsebx:   dd 0
rrowsesi:   dd 0
rrowsedi:   dd 0
rrowsebp:   dd 0

BEGIN_CODE_SECTION

; ===========================================================================
; R_DrawSpan
; horizontal texture mapping, full detail
; ===========================================================================
CODE_SYM_DEF R_DrawSpan
	push		ebx
	push		ecx
	push		edx
	push		esi
	push		edi
	push		ebp

  mov  eax,[_ds_x1]
  mov  [curx],eax
  mov  ebx,eax
  and  ebx,3
  shr  eax,2
  mov  [endplane],ebx
  mov  ebp,[_ds_y]
  mov  [curplane],ebx
  mov  ecx,ebx
  lea  edi,[ebp+ebp*4]
  mov  ebx,[_ds_frac]
  add  edi,edi
  mov  [frac],ebx
  lea  edi,[eax+edi*8]
  mov  ebx,[_ds_step]
  add  edi,[_destview]
  lea  ebx,[ebx*4]
  mov  [dest],edi
  mov   [fracpstep],ebx
  mov   eax,.hpatch1+2
  mov   [eax],ebx
  mov   eax,.hpatch2+2
  mov   [eax],ebx
.hplane:
  mov   al,1
  shl   al,cl
  mov   dx,SC_INDEX+1
  out   dx,al
  mov   eax,[_ds_x2]
  cmp   [curx], eax
  ja   .hdone
  sub   eax,[curplane]
  js   .hdoneplane
  shr   eax,2
  mov   [endpx],eax
  dec   eax
  js   .hfillone
  mov   ebx,[curx]
  shr   ebx,2
  shr   eax,1
  cmp   [endpx], ebx
  jz   .hfillone
  mov   [curpx],ebx
  inc   ebx
  shr   ebx,1
  inc   eax
  sub   eax,ebx
  js   .hdoneplane
  mov   [loopcount],eax
  mov   esi,[_ds_source]
  mov   eax,[_ds_colormap]
  mov   edi,[dest]
  mov   ebx,eax
  mov   ebp,[frac]
  test  [curpx],dword 1
  jz    short .hfill
  shld  ecx,ebp,22
  shld  ecx,ebp,6
  and   ecx,0x00000FFF
  mov   al,[esi+ecx]
  add   ebp,[fracpstep]
  mov   dl,[eax]
  mov   [edi],dl
  inc   edi
  jz   .hdoneplane
.hfill:
  shld  ecx,ebp,22
  shld  ecx,ebp,6
  add   ebp,[fracpstep]
  and   ecx,0x00000FFF
  shld  edx,ebp,22
  shld  edx,ebp,6
  add   ebp,[fracpstep]
  and   edx,0x00000FFF
  mov   al,[esi+ecx]
  mov   bl,[esi+edx]
  mov   dl,[eax]
  test  [loopcount],dword -1
  jnz   short .hdoubleloop
  jmp   short .hchecklast
.hfillone:  
  mov   ebp,[frac]
  mov   esi,[_ds_source]
  shld  ecx,ebp,22
  shld  ecx,ebp,6
  and   ecx,0x00000FFF
  mov   eax,[_ds_colormap]
  mov   al,[esi+ecx]
  mov   edi,[dest]
  mov   dl,[eax]
  mov   [edi],dl
  jmp   short .hdoneplane
.hdoubleloop:
  shld  ecx,ebp,22
  mov   dh,[ebx]
  shld  ecx,ebp,6
.hpatch1:
  add   ebp,0x12345678 ; runtime patched
  and   ecx,0x00000FFF
  mov   [edi],dx
  shld  edx,ebp,22
  add   edi,2
  shld  edx,ebp,6
.hpatch2:
  add   ebp,0x12345678 ; runtime patched
  and   edx,0x00000FFF
  mov   al,[esi+ecx]
  mov   bl,[esi+edx]
  dec   dword [loopcount]
  mov   dl,[eax]
  jnz   short .hdoubleloop
.hchecklast:
  test  [endpx],dword 1
  jnz   short .hdoneplane
  mov   [edi],dl
.hdoneplane:
  mov   ecx,[curplane]
  inc   ecx
  and   ecx,3
  jnz   short .hskip
  inc   dword [dest]
.hskip:
  cmp   [endplane],ecx
  jz    short .hdone
  mov   ebx,[frac]
  mov   [curplane],ecx
  add   ebx,[_ds_step]
  inc   dword [curx]
  mov   [frac],ebx  
  jmp   near .hplane
.hdone:
	pop		ebp
	pop		edi
	pop		esi
	pop		edx
	pop		ecx
	pop		ebx
  ret
; R_DrawSpan ends


; ===========================================================================
; R_DrawSpanLow
; horizontal texture mapping, 2 columns at once
; ===========================================================================
CODE_SYM_DEF R_DrawSpanLow
	push		ebx
	push		ecx
	push		edx
	push		esi
	push		edi
	push		ebp

  mov  eax,[_ds_x1]
  mov  [curx],eax
  mov  ebx,eax
  and  ebx,1
  mov  [endplane],ebx
  mov  [curplane],ebx
  mov  ecx,ebx
  mov  ebp,[_ds_y]
  shr  eax,1
  lea  edi,[ebp+ebp*4]
  mov  ebx,[_ds_frac]
  add  edi,edi
  mov  [frac],ebx
  lea  edi,[eax+edi*8]
  mov  ebx,[_ds_step]
  add  edi,[_destview]
  add   ebx, ebx
  mov  [dest],edi

  mov   [fracpstep],ebx
  mov   eax,.lpatch1+2
  mov   [eax],ebx
  mov   eax,.lpatch2+2
  mov   [eax],ebx
.lplane:
  mov   dx,SC_INDEX+1
  lea   eax,[ecx+ecx*8+3]
  out   dx,al
  mov   eax,[_ds_x2]
  cmp   [curx],eax
  ja   .ldone
  sub   eax,[curplane]
  js   .ldoneplane
  shr   eax,1
  mov   [endpx],eax
  dec   eax
  js    .lfillone
  mov   ebx,[curx]
  shr   ebx,1
  shr   eax,1
  cmp   [endpx],ebx
  jz    .lfillone
  mov   [curpx],ebx
  inc   ebx
  shr   ebx,1
  inc   eax
  sub   eax,ebx
  js    .ldoneplane
  mov   [loopcount],eax
  mov   esi,[_ds_source]
  mov   eax,[_ds_colormap]
  mov   edi,[dest]
  mov   ebx,eax
  mov   ebp,[frac]
  test  [curpx],dword 1
  jz    short .lfill
  shld  ecx,ebp,22
  shld  ecx,ebp,6
  and   ecx,0x00000FFF
  mov   al,[esi+ecx]
  add   ebp,[fracpstep]
  mov   dl,[eax]
  mov   [edi],dl
  inc   edi
  jz    .ldoneplane
.lfill:
  shld  ecx,ebp,22
  shld  ecx,ebp,6
  add   ebp,[fracpstep]
  and   ecx,0x00000FFF
  shld  edx,ebp,22
  shld  edx,ebp,6
  add   ebp,[fracpstep]
  and   edx,0x00000FFF
  mov   al,[esi+ecx]
  mov   bl,[esi+edx]
  mov   dl,[eax]
  test  [loopcount],dword -1
  jnz   short .ldoubleloop
  jmp   short .lchecklast
.lfillone:
  mov   ebp,[frac]
  mov   eax,[_ds_colormap]
  shld  ecx,ebp,22
  shld  ecx,ebp,6
  and   ecx,0x00000FFF
  mov   esi,[_ds_source]
  mov   al,[esi+ecx]
  mov   edi,[dest]
  mov   dl,[eax]
  mov   [edi],dl
  jmp   short .ldoneplane
.ldoubleloop:
  shld  ecx,ebp,22
  mov   dh,[ebx]
  shld  ecx,ebp,6
.lpatch1:
  add   ebp,0x12345678 ; runtime patched
  and   ecx,0x00000FFF
  mov   [edi],dx
  shld  edx,ebp,22
  add   edi,2
  shld  edx,ebp,6
.lpatch2:
  add   ebp,0x12345678 ; runtime patched
  mov   al,[esi+ecx]
  and   edx,0x00000FFF
  dec   dword [loopcount]
  mov   bl,[esi+edx]
  mov   dl,[eax]
  jnz   short .ldoubleloop
.lchecklast:
  test  [endpx],dword 1
  jnz   short .ldoneplane
  mov   [edi],dl
.ldoneplane:
  mov   ecx,[curplane]
  xor   ecx,1
  jnz   short .lskip
  inc   dword [dest]
.lskip:
  cmp   [endplane],ecx
  jz    short .ldone
  mov   ebx,[frac]
  mov   [curplane],ecx
  add   ebx,[_ds_step]
  inc   dword [curx]
  mov   [frac],ebx
  jmp   near .lplane
.ldone:
	pop		ebp
	pop		edi
	pop		esi
	pop		edx
	pop		ecx
	pop		ebx
  ret
; R_DrawSpanLow ends

CODE_SYM_DEF R_DrawSpanFlat
	push	ebx
	push	ecx
	push	edx
	push	esi
	push	edi
	push	ebp
	sub		esp,8
  mov   ecx,[_ds_colormap]
  mov   cl,[_ds_flatcolor]
  mov		edx,3c5H
  mov   al,byte [ecx]
  mov		ecx,dword [_ds_x1]
	mov		byte 4[esp],al
	mov		eax,dword [_ds_y]
	mov		ebp,dword [_ds_x2]
	lea		edi,[eax+eax*4]
	shl		edi,4
	add		edi,dword [_destview]
	mov		eax,ecx
  shr   ecx,2
	and		eax,3
  mov   ebx,ebp
	sar   ebx,2
	and		ebp,3
	lea		esi,[edi+ecx]
	cmp		ecx,ebx
	je		L$61
	cmp		eax,0
	jne		L$62
L$58:
	cmp		ebp,3
	je		L$59
	mov		al,byte lutx2[ebp]
	out		dx,al
	lea		esi,[edi+ebx]
	mov		al,byte 4[esp]
	dec		ebx
	mov		byte [esi],al
L$59:
	sub		ebx,ecx
	inc		ebx
	ja		L$63
L$60:
	add		esp,8
	pop		ebp
	pop		edi
	pop		esi
	pop		edx
	pop		ecx
	pop		ebx
	ret
L$61:
	mov		al,byte lutx1[eax]
	and		al,byte lutx2[ebp]
	out		dx,al
	mov		al,byte 4[esp]
	mov		byte [esi],al
	jmp		L$60
L$62:
	mov		al,byte lutx1[eax]
	out		dx,al
	mov		al,byte 4[esp]
	inc		ecx
	mov		byte [esi],al
	jmp		L$58
L$63:
	mov		al,0fH
	out		dx,al
	add		edi,ecx
	test	bl,1
	je		L$64
	mov		al,byte 4[esp]
	dec		ebx
	mov		byte [edi],al
  inc		edi
L$64:
	test	ebx,ebx
	jbe		L$60
	mov   al,byte 4[esp]
  mov		ecx,ebx
  mov   ah,al
	shr		ecx,1
	rep stosw
	add		esp,8
	pop		ebp
	pop		edi
	pop		esi
	pop		edx
	pop		ecx
	pop		ebx
	ret

CODE_SYM_DEF R_DrawSpanFlatLow
	push	ebx
	push	ecx
	push	edx
	push	esi
	push	edi
	push	ebp
	sub		esp,8
  mov   ebx,[_ds_colormap]
  mov   bl,[_ds_flatcolor]
	mov		ecx,dword [_ds_x1]
  mov   al,byte [ebx]
  mov   ebx,ecx
	mov		byte 4[esp],al
	mov		eax,dword [_ds_y]
  sar		ecx,1
  lea		edi,[eax+eax*4]
	shl		edi,4
	add		edi,[_destview]
  and   ebx,1
  mov		eax,ebx
	mov		ebx,dword [_ds_x2]
  mov   ebp,ebx
  mov		edx,3c5H
  and   ebp,1
	sar		ebx,1
	lea		esi,[edi+ecx]
	cmp		ecx,ebx
	je		L$68
	cmp		eax,0
	jne		L$69
L$65:
	cmp		ebp,1
	je		L$66
	mov		al,3
	out		dx,al
	lea		esi,[edi+ebx]
	mov		al,byte 4[esp]
	dec		ebx
	mov		byte [esi],al
L$66:
	sub		ebx,ecx
	inc		ebx
	jg		L$70
L$67:
	add		esp,8
	pop		ebp
	pop		edi
	pop		esi
	pop		edx
	pop		ecx
	pop		ebx
	ret
L$68:
	lea		ecx,[ebp+ebp*8+3]
	lea		eax,[eax+eax*8+3]
	or		eax,ecx
	out		dx,al
	mov		al,byte 4[esp]
	mov		byte [esi],al
	jmp		L$67
L$69:
	mov		al,0cH
	out		dx,al
	mov		al,byte 4[esp]
	inc		ecx
	mov		byte [esi],al
	jmp		L$65
L$70:
	mov		al,0fH
	add		edi,ecx
	out		dx,al
	test	bl,1
	je		L$71
	mov		al,byte 4[esp]
	dec		ebx
	mov		byte [edi],al
  inc		edi
L$71:
	test	ebx,ebx
	jle		L$72
  mov   al, byte 4[esp]
  sar   ebx,1
  mov   ah,al
  mov   ecx,ebx
	rep stosw
L$72:
	add		esp,8
	pop		ebp
	pop		edi
	pop		esi
	pop		edx
	pop		ecx
	pop		ebx
	ret

CODE_SYM_DEF R_DrawSpanFlatPotato
	push		ebx
	push		ecx
	push		edi
  mov   ebx,[_ds_colormap]
  mov   bl,[_ds_flatcolor]
  mov		ecx,[_ds_x2]
  mov		edi,[_ds_x1]
  sub   ecx,edi
	mov		al,byte [ebx]
  mov		ebx,[_ds_y]
  add		edi,[_destview]
  and   eax,0xFF
  add   edi,[_ylookup+ebx*4]
	inc		ecx
	test  ecx,1
	je		.writewords
  mov   [edi],al
  inc   edi
  dec   ecx
  jz    .done
.writewords:
  mov   ah,al
	sar		ecx,1
	rep stosw
.done:
	pop		edi
	pop		ecx
	pop		ebx
	ret


; ===========================================================================
; R_DrawPlaneRowsPlanar
;
; the spans of the rows of the frame of the visplanes, painted one plane of
; the video at a time: the register of the map mask of the plane is written
; with the OUT instruction once per plane of the video, so once per frame,
; and with it are painted all the pixels of the plane of all the spans of
; all the rows of it.
;
; Of the spans of a row of the video, it paints the pixels of the columns of
; the group of four of the column of the number of the plane, 4 columns
; apart of each other, of the bytes one after the other of the row of the
; plane, of the 80 bytes of it: the bytes of the run before of the address
; aligned of the quad, flushed one by one, the run of the quads, of the four
; pixels of each one painted with the four bytes of one write of 32 bits of
; it, of the quad of the address aligned of the them, and the pixels of the
; tail of the run, flushed one by one.
;
; The position of the texel of the flat of the span is the of the 10 bits
; low of the rotation of the position of the plane, so the of the 6 bits of
; the column of the flat, of the bits 10 to 15 of the position, over the 6
; bits of its row, of the bits 26 to 31 of it: the column is put in the low
; 6 bits of them of the register of the index, with the SHR instruction of
; the shift of the 10 of them, and the row is brought over the column of
; them with the SHLD instruction of the 6 of them, of the 64 bits of the
; pair of the register of the index with the register of the position, as
; the spans of the file; the 2 bits of the rotation of them, over the 12
; bits of the index, are cleaned with the AND instruction of the them.
;
; The mapping of the first pixel of the plane of a span is the of the span
; jumped the step once if the plane skips one of the columns of the group of
; the its column, and twice more if it skips two of them, of the sum of the
; two, the number of the columns skipped; the step is kept multiplied by
; four of the register of it, and the end of the run of the pixels of the
; plane, of the byte after the last of the them, over the slot of the data
; of the renderer, so the loops of them compare the byte of the video with
; the end of the run of them, without the count of the pixels of them.
;
; The renderer uses no stack of the machine of the 386 and of the 486: the
; state of the loops of the rows of the video, of the plane of them, of the
; head of the lists of the rows, of the span of them and of the end of the
; run of the plane of the span, is kept over the slots of the data of the
; file, as the slots of the dest and of the frac of the spans of it, of the
; 4 bytes of each one, and of the reads and of the writes of the them only
; of the span of them and of the row of them, so not of the loops of the
; pixels of them. The registers of the them of the C, of the EBX, ESI, EDI
; and EBP, are kept over the slots of the save of them, of the same way, so
; the writes of the memory of the video are the only writes of the memory of
; the loops of the pixels of the renderer.
;
; eax   the map of the light of the span
; ebx   the index of the texel of / the color of the pixel of the run
; ecx   the step of the position of the plane multiplied by four
; edx   the end of the run of the plane of the span of / the index of the
;       texel of / the color of the pixel of the run of / the 4 bytes of the
;       colors of the quad of them of the write of them
; esi   the flat of the span
; edi   the byte of the plane of the video
; ebp   the position of the plane
; ===========================================================================

; the fields of a span of the pool, of the planerowspan_t of r_plane.c
%define RSPAN_NEXT      0
%define RSPAN_X1        2
%define RSPAN_X2        4
%define RSPAN_FRAC      8
%define RSPAN_STEP      12
%define RSPAN_SOURCE    16
%define RSPAN_COLORMAP  20

; the fields of a span of the pool, of the planerowspan_t of r_plane.c
%define RSPAN_NEXT      0
%define RSPAN_X1        2
%define RSPAN_X2        4
%define RSPAN_FRAC      8
%define RSPAN_STEP      12
%define RSPAN_SOURCE    16
%define RSPAN_COLORMAP  20

CODE_SYM_DEF R_DrawPlaneRowsPlanar
  mov   [rrowsebx],ebx
  mov   [rrowsesi],esi
  mov   [rrowsedi],edi
  mov   [rrowsebp],ebp

  xor   eax,eax

; the plane of the video of the pixels of the columns of the group of four
; of the column of the number of the plane, with the mask of it written with
; the OUT instruction, kept for all the writes of the pixels of the plane
.planenext:
  mov   [rrowsplane],eax
  mov   ecx,eax
  mov   al,1
  shl   al,cl
  mov   dx,SC_INDEX+1
  out   dx,al

  mov   ecx,[_destview]
  mov   [rrowsrow],ecx
  mov   dword [rrowshead],_planerowhead
  mov   ecx,[_viewheight]
  mov   [rrowsrows],ecx

; the rows of the video of the spans of the plane
.rowloop:
  mov   esi,[rrowshead]
  movzx eax,word [esi]
  add   esi,2
  mov   [rrowshead],esi
  cmp   eax,0FFFFH
  je    .rownext
  lea   eax,[_planerowspans+eax*8]
  mov   [rrowsspan],eax

; the spans of the row, of the list of them kept by the sweep of the planes
.spanloop:
  mov   esi,[rrowsspan]
  movzx ebx,word [esi+RSPAN_X1]
  movzx eax,word [esi+RSPAN_X2]
  mov   ecx,[rrowsplane]
  mov   edx,ebx
  and   edx,3
  sub   ecx,edx
  and   ecx,3
  add   ebx,ecx
  cmp   ebx,eax
  ja    .spannext
  mov   edx,[esi+RSPAN_STEP]
  imul  ecx,edx
  mov   ebp,[esi+RSPAN_FRAC]
  add   ebp,ecx
  mov   ecx,edx
  shl   ecx,2
  sub   eax,ebx
  shr   eax,2
  inc   eax
  shr   ebx,2
  add   ebx,[rrowsrow]
  mov   edi,ebx
  add   ebx,eax
  mov   [rrowsend],ebx
  mov   edx,ebx
  mov   eax,[esi+RSPAN_COLORMAP]
  mov   esi,[esi+RSPAN_SOURCE]

; the bytes of the run that are before of the address aligned of the quad,
; flushed one by one, of the run ended before of the align of them with the
; compare of the byte of the video with the end of the run of them
  test  edi,3
  jz    .quadcheck
.headloop:
  cmp   edi,edx
  jae   .spannext
  mov   ebx,ebp
  shr   ebx,10
  shld  ebx,ebp,6
  and   ebx,0FFFH
  add   ebp,ecx
  movzx ebx,byte [esi+ebx]
  mov   bl,[eax+ebx]
  mov   [edi],bl
  inc   edi
  test  edi,3
  jnz   .headloop

; the run of the pixels of the plane, painted four of them with the four
; bytes of one write of 32 bits of the quad, of the quad aligned of the
; address, of the 4 planes of the video in the bank of the them: the color
; of the pixel of the column less of the quad is the byte less of the word
; of the write, of the machine of the bytes less first, so the colors of
; them are put in the register of the write of the one in the other, with
; the bytes of the them of the low to the high of the register. The loop of
; the quad of them is walked while the 4 bytes of the quad of them fit of
; the run of them, of the compare of the byte after the last of the quad of
; them with the end of the run of them
.quadcheck:
  mov   ebx,edx
  sub   ebx,edi
  cmp   ebx,4
  jb    .tailloop
.quadloop:
  mov   edx,ebp
  shr   edx,10
  shld  edx,ebp,6
  and   edx,0FFFH
  add   ebp,ecx
  movzx edx,byte [esi+edx]
  mov   dl,[eax+edx]

  mov   ebx,ebp
  shr   ebx,10
  shld  ebx,ebp,6
  and   ebx,0FFFH
  add   ebp,ecx
  movzx ebx,byte [esi+ebx]
  movzx ebx,byte [eax+ebx]
  shl   ebx,8
  or    edx,ebx

  mov   ebx,ebp
  shr   ebx,10
  shld  ebx,ebp,6
  and   ebx,0FFFH
  add   ebp,ecx
  movzx ebx,byte [esi+ebx]
  movzx ebx,byte [eax+ebx]
  shl   ebx,16
  or    edx,ebx

  mov   ebx,ebp
  shr   ebx,10
  shld  ebx,ebp,6
  and   ebx,0FFFH
  add   ebp,ecx
  movzx ebx,byte [esi+ebx]
  movzx ebx,byte [eax+ebx]
  shl   ebx,24
  or    edx,ebx

  mov   [edi],edx
  add   edi,4
  lea   ebx,[edi+4]
  cmp   ebx,[rrowsend]
  jbe   .quadloop
  mov   edx,[rrowsend]

; the last pixels of the span, of the tail of the run, flushed one by one
.tailloop:
  cmp   edi,edx
  jae   .spannext
  mov   ebx,ebp
  shr   ebx,10
  shld  ebx,ebp,6
  and   ebx,0FFFH
  add   ebp,ecx
  movzx ebx,byte [esi+ebx]
  mov   bl,[eax+ebx]
  mov   [edi],bl
  inc   edi
  jmp   .tailloop

.spannext:
  mov   esi,[rrowsspan]
  movzx eax,word [esi+RSPAN_NEXT]
  cmp   eax,0FFFFH
  je    .rownext
  lea   eax,[_planerowspans+eax*8]
  mov   [rrowsspan],eax
  jmp   .spanloop

.rownext:
  mov   eax,[rrowsrow]
  add   eax,PLANEWIDTH
  mov   [rrowsrow],eax
  dec   dword [rrowsrows]
  jnz   .rowloop

  mov   eax,[rrowsplane]
  inc   eax
  cmp   eax,4
  jb    .planenext

  mov   ebx,[rrowsebx]
  mov   esi,[rrowsesi]
  mov   edi,[rrowsedi]
  mov   ebp,[rrowsebp]
  ret
; R_DrawPlaneRowsPlanar ends
; R_DrawPlaneRowsPlanar ends

;============================================================================
; unwound horizontal texture mapping code
;
; eax   lighttable
; ebx   scratch register
; ecx   position 6.10 bits x, 6.10 bits y
; edx   step 6.10 bits x, 6.10 bits y
; esi   start of block
; edi   dest
; ebp   fff to mask bx
;
; ebp should by preset from ebx / ecx before calling
;============================================================================

CONTINUE_DATA_SECTION

%macro MAPDEFINE 1
  dd hmap%1
%endmacro

align 4

mapcalls:
  %assign LINE 0
  %rep (SCREENWIDTH/4)+1
    MAPDEFINE LINE
    %assign LINE LINE+1
  %endrep

callpoint:   dd 0
returnpoint: dd 0

CONTINUE_CODE_SECTION

; ================
; R_DrawSpanPotato
; ================
CODE_SYM_DEF R_DrawSpanPotato
	push		ebx
	push		ecx
	push		edx
	push		esi
	push		edi
	push		ebp

  mov     eax,[_ds_x1]
  mov     ebx,[_ds_x2]
  mov     eax,[mapcalls+eax*4]
  mov     ecx,[_ds_frac]        ; build composite position
  mov     [callpoint],eax       ; spot to jump into unwound
  mov     edx,[_ds_step]        ; build composite step
  mov     eax,[mapcalls+4+ebx*4]
  mov     esi,[_ds_source]
  mov     [returnpoint],eax     ; spot to patch a ret at
  mov     edi,[_ds_y]
  mov     [eax], byte OP_RET

  mov     edi,[_ylookup+edi*4]
  mov     eax,[_ds_colormap]
  add     edi,[_destview]

  ; feed the pipeline and jump in

  shld    ebx,ecx,22  ; shift y units in
  mov     ebp,0x0FFF  ; used to mask off slop high bits from position
  shld    ebx,ecx,6   ; shift x units in
  and     ebx,ebp     ; mask off slop bits
  add     ecx,edx
  call    [callpoint]

  mov     ebx,[returnpoint]
  pop		ebp
  mov     [ebx],byte OP_MOVAL         ; remove the ret patched in

	pop		edi
	pop		esi
	pop		edx
	pop		ecx
	pop		ebx
  ret
; R_DrawSpanPotato ends

%macro MAPLABEL 1
  hmap%1
%endmacro

%assign LINE 0
%assign PCOL 0
%rep SCREENWIDTH/4
  %assign PLANE 0
    MAPLABEL LINE:
      %assign LINE LINE+1
      %if LINE = SCREENWIDTH/4
        mov   al,[esi+ebx]           ; get source pixel
        mov   al,[eax]               ; translate color
        mov   [edi+PLANE+PCOL],al  ; write pixel
      %else
        mov   al,[esi+ebx]           ; get source pixel
        shld  ebx,ecx,22             ; shift y units in
        mov   al,[eax]               ; translate color
        shld  ebx,ecx,6              ; shift x units in
        mov   [edi+PLANE+PCOL],al  ; write pixel
        and   ebx,ebp                ; mask off slop bits
        %if LINE < (SCREENWIDTH/4)-1
        add   ecx,edx                ; position += step
        %endif
      %endif
      %assign PLANE PLANE+1
%assign PCOL PCOL+1
%endrep

MAPLABEL LINE:
  ret

%endif
