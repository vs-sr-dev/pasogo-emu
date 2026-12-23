; Brick Snake - a cartridge for the Koei PasoGo, in the manner of the "Brick Game" handhelds.
; Written for this project: no BIOS and no KOEI-OS, the console runs it from its reset vector.
;
;     nasm -f bin -o snake.ic4 snake.asm
;
; The 64 KB of the image are the ROM the VG230 shows at F0000-FFFFF. RAM: the interrupt vectors
; at 0, the variables at 0500, the stack below 7C00, the screen at B8000 (see docs/HARDWARE.md).
; DS = SS = 0 and ES = B800 all along; what is in the ROM is read through CS.
;
; Pad: the snake (on the title: left/right the speed, up/down the level). A: start. B: pause.

	cpu	186
	bits	16
	org	0

COLS	equ	10
ROWS	equ	20
CELLS	equ	COLS * ROWS
CELL	equ	11                      ; a brick, with the gap after it
X0	equ	22                      ; the field's corner
Y0	equ	10
PANEL	equ	158                     ; what is beside it
MSG_Y	equ	204
TICKS	equ	19889                   ; 1.19333 MHz / 60 Hz
LEVELS	equ	5

EMPTY	equ	0
BRICK	equ	1
FOOD	equ	2

K_A	equ	01h                     ; the return lines, as wired
K_B	equ	02h
K_UP	equ	04h                     ; then down, right, left: directions 0-3, d ^ 1 its opposite
K_DOWN	equ	08h
K_RIGHT	equ	10h
K_LEFT	equ	20h

NONE	equ	0FFh

	absolute 0500h
vars:
tick	resb	1                       ; 60 a second, from the timer interrupt
keys	resb	1                       ; held now
keys_new resb	1                       ; pressed since last taken
snd_cnt	resb	1
snd_on	resb	1
speed	resb	1                       ; 1-9
level	resb	1                       ; 1-LEVELS
speed0	resb	1                       ; as chosen on the title
snd_ptr	resw	1                       ; the rest of the beeps, or 0
score	resw	1
hiscore	resw	1
seed	resw	1
head	resb	1                       ; indices into body, which wrap by themselves
tail	resb	1
hx	resb	1
hy	resb	1
dir	resb	1
turn1	resb	1                       ; turns asked for and not yet made, or NONE
turn2	resb	1
due	resb	1                       ; the tick of the next step
eaten	resb	1                       ; since the last speed-up
food	resb	1
blink	resb	1
state	resb	1                       ; 0 title, 1 playing, 2 paused, 3 over
demo	resb	1
record	resb	1
	alignb	2
rx	resw	1                       ; where "row" draws
ry	resw	1
fx	resw	1
tx	resw	1
ty	resw	1
tscale	resw	1
	alignb	256
body	resb	256                     ; the snake's cells, a ring
grid	resb	CELLS
vars_end:

	section .text

	db	"BRICK SNAKE for the Koei PasoGo. MIT License. "
	db	"github.com/vs-sr-dev/pasogo-emu", 0

; ---------------------------------------------------------------- the machine

; VG230 registers (index, value): the values the console's own cartridges start it with
	align	2
vg_table:
	db	0Ch,00h, 1Ah,00h, 1Bh,00h, 1Ch,00h, 1Dh,00h, 1Eh,00h, 1Fh,00h
	db	0C4h,7Fh
	db	01h,4Bh                 ; the CPU at CPUOSC / 4 = 8 MHz
	db	02h,00h, 03h,00h        ; no wait states
	db	04h,87h                 ; the RAM type, memory mapping on
	db	05h,21h, 06h,00h        ; the LCD fetches from the top 32 KB of RAM
	db	07h,00h, 08h,25h
	db	09h,01h                 ; keypad scan line 0
	db	0Dh,0ACh, 0Eh,0E6h, 10h,40h, 11h,0C0h, 13h,00h, 18h,00h
	db	20h,70h, 21h,3Ch, 23h,80h, 24h,00h, 25h,00h, 26h,00h, 27h,1Dh
	db	29h,80h, 2Ah,00h, 2Bh,00h, 2Ch,00h, 2Dh,0A0h, 2Eh,00h
	db	32h,0A3h, 33h,04h       ; GPIO 2 and 3 outputs; 3 is the buzzer
	db	38h,2Eh, 79h,00h
	db	0C2h,04h, 0C3h,0FFh, 0C5h,00h, 0C6h,0FFh, 0C7h,0FFh, 0C8h,0FFh, 0C9h,00h
	db	0CAh,0FFh, 0CCh,00h, 0C0h,00h, 0CDh,00h, 0CEh,00h, 0CFh,00h, 0D4h,10h
VG_N	equ	($ - vg_table) / 2

; the LCD controller: a 320x240 panel, its window at the buffer's start, no cursor
crtc_table:
	db	0C0h,00h, 0C1h,00h, 0CAh,25h, 0CBh,00h, 0CCh,00h, 0C2h,50h, 0CDh,00h
	db	0Ch,00h, 0Dh,00h, 0Ah,20h, 0Bh,00h, 0Eh,00h, 0Fh,00h
CRTC_N	equ	($ - crtc_table) / 2

start:
	cli
	cld
	xor	ax, ax
	out	0A0h, al                ; no NMI
	mov	al, 0C1h                ; reading C1 unlocks the power manager
	out	26h, al
	in	al, 27h
	mov	ax, cs
	mov	ds, ax

	; no RAM yet, so no stack
	mov	si, vg_table
	mov	cx, VG_N
.vg:	lodsw
	out	26h, ax
	loop	.vg

	mov	bx, 9020h               ; 80000-B7FFF: RAM, pages 20-2D
	mov	al, 80h
.map:	out	6Ch, al
	xchg	ax, bx
	out	6Eh, ax
	inc	ax
	xchg	ax, bx
	add	al, 4
	cmp	al, 0B8h
	jne	.map
	mov	al, 0C0h                ; C0000-EFFFF: nothing
.unmap:	out	6Ch, al
	xchg	ax, bx
	xor	ax, ax
	out	6Eh, ax
	xchg	ax, bx
	add	al, 4
	cmp	al, 0F0h
	jne	.unmap

	mov	si, crtc_table
	mov	cx, CRTC_N
	mov	dx, 3D4h
.crtc:	lodsw
	out	dx, ax
	loop	.crtc

	mov	al, 13h                 ; the 8259: one chip, vectors 08-0F
	out	20h, al
	mov	al, 08h
	out	21h, al
	mov	al, 09h
	out	21h, al
	mov	al, 0FFh
	out	21h, al

	mov	al, 56h                 ; DRAM refresh, as on a PC: timer 1 through DMA channel 0
	out	43h, al
	xor	al, al
	out	80h, al
	out	81h, al
	out	82h, al
	out	83h, al
	out	0Dh, al
	mov	al, 41h
	out	0Bh, al
	mov	al, 42h
	out	0Bh, al
	mov	al, 43h
	out	0Bh, al
	mov	al, 0FFh
	out	01h, al
	out	01h, al
	mov	al, 58h
	out	0Bh, al
	xor	al, al
	out	08h, al
	mov	al, 0Eh
	out	0Fh, al
	mov	al, 09h
	out	41h, al

	mov	al, 31h                 ; let the RAM settle: 200 x 256 counts of the time base, 43 ms
	out	26h, al
	mov	cx, 200
	in	al, 27h
	mov	ah, al
.settle: in	al, 27h
	cmp	al, ah
	je	.settle
	mov	ah, al
	loop	.settle

	xor	ax, ax
	mov	ds, ax
	mov	ss, ax
	mov	sp, 7C00h
	mov	es, ax

	xor	di, di                  ; every vector to an IRET, the timer's to ours
	mov	cx, 256
.vec:	mov	ax, nothing
	stosw
	mov	ax, cs
	stosw
	loop	.vec
	mov	word [8 * 4], timer
	mov	di, vars
	mov	cx, (vars_end - vars + 1) / 2
	xor	ax, ax
	rep	stosw

	mov	ax, 0B800h
	mov	es, ax
	xor	di, di
	xor	ax, ax
	mov	cx, 4000h
	rep	stosw
	mov	dx, 3DEh                ; the AT&T 640x400 mode, of which the panel shows a corner
	mov	al, 1
	out	dx, al
	mov	dx, 3D8h
	mov	al, 3Ah
	out	dx, al

	mov	al, 36h
	out	43h, al
	mov	al, TICKS & 0FFh
	out	40h, al
	mov	al, TICKS >> 8
	out	40h, al
	mov	al, 0FEh                ; the timer alone
	out	21h, al
	sti
	jmp	main

nothing:
	iret

; 60 times a second: the keypad and the buzzer. The only user of ports 26/27 from here on (the
; rest of the program masks interrupts around its own accesses).
timer:
	pusha
	push	ds
	xor	ax, ax
	mov	ds, ax
	inc	byte [tick]

	mov	ax, 0109h
	out	26h, ax
	mov	al, 0Ah
	out	26h, al
	in	al, 27h
	not	al
	and	al, 3Fh
	mov	ah, [keys]
	mov	[keys], al
	not	ah
	and	ah, al
	or	[keys_new], ah

	mov	si, [snd_ptr]
	or	si, si
	jz	.quiet
	dec	byte [snd_cnt]
	jnz	.quiet
	cs lodsb
	xor	byte [snd_on], 8
	or	al, al
	jnz	.next
	mov	[snd_on], al
	xor	si, si
.next:	mov	[snd_cnt], al
	mov	[snd_ptr], si
	mov	ah, [snd_on]
	or	ah, 4                   ; GPIO 2 stays as the BIOS leaves it
	mov	al, 33h
	out	26h, ax
.quiet:
	mov	al, 20h
	out	20h, al
	pop	ds
	popa
	iret

; SI: ticks on, off, on ... 0
beep:
	cli
	mov	[snd_ptr], si
	mov	byte [snd_cnt], 1
	mov	byte [snd_on], 0
	sti
	ret

wait_tick:
	push	ax
	mov	al, [tick]
.w:	hlt
	cmp	al, [tick]
	je	.w
	pop	ax
	ret

; CX ticks
pause:
	call	wait_tick
	loop	pause
	ret

; AL: the buttons pressed since the last call
take_keys:
	xor	al, al
	xchg	al, [keys_new]
	ret

; ---------------------------------------------------------------- the SRAM: the record
; 32 KB on the low byte lane of PC Card A: byte n at 2n. "SNK1", the score, a check byte.

sram_open:
	mov	al, 0E0h
	out	6Ch, al
	mov	ax, 0C000h              ; enabled, device 4, page 0, at E0000
	out	6Eh, ax
	push	0E000h
	pop	es
	ret

sram_close:
	mov	al, 0E0h
	out	6Ch, al
	xor	ax, ax
	out	6Eh, ax
	push	0B800h
	pop	es
	ret

record_load:
	call	sram_open
	mov	si, sram_magic
	xor	di, di
	mov	cx, 4
.m:	cs lodsb
	cmp	al, [es:di]
	jne	.no
	inc	di
	inc	di
	loop	.m
	mov	al, [es:8]
	mov	ah, [es:10]
	mov	bl, al
	xor	bl, ah
	xor	bl, 5Ah
	cmp	bl, [es:12]
	jne	.no
	mov	[hiscore], ax
.no:	jmp	sram_close

record_save:
	call	sram_open
	mov	si, sram_magic
	xor	di, di
	mov	cx, 4
	xor	ah, ah
.m:	cs lodsb
	stosw
	loop	.m
	mov	bx, [hiscore]
	mov	al, bl
	stosw
	mov	al, bh
	stosw
	xor	al, bl
	xor	al, 5Ah
	stosw
	jmp	sram_close

sram_magic db	"SNK1"

; ---------------------------------------------------------------- drawing

; one row of up to 16 pixels at [rx], [ry]: AX the pixels, DX which of them, from bit 15
row:
	pusha
	mov	di, [ry]
	mov	si, di
	and	si, 3                   ; four banks of 8 KB
	shl	si, 13
	shr	di, 2
	imul	di, di, 80
	add	di, si
	mov	cx, [rx]
	mov	si, cx
	shr	si, 3
	add	di, si
	xor	bx, bx
	and	cx, 7
	jz	.put
.shift:	shr	ax, 1
	rcr	bl, 1
	shr	dx, 1
	rcr	bh, 1
	loop	.shift
.put:	not	dx
	not	bh
	xchg	al, ah
	xchg	dl, dh
	and	[es:di], dx
	or	[es:di], ax
	and	[es:di+2], bh
	or	[es:di+2], bl
	popa
	ret

; a rectangle: AX x, BX y, CX wide, DX high, SI its pixels (0 or FFFF)
fill:
	pusha
	mov	[fx], ax
	mov	[ry], bx
.line:	push	cx
	mov	ax, [fx]
	mov	[rx], ax
.part:	push	dx
	mov	dx, 0FFFFh
	cmp	cx, 16
	jae	.wide
	shr	dx, cl
	not	dx
.wide:	mov	ax, si
	and	ax, dx
	call	row
	pop	dx
	add	word [rx], 16
	sub	cx, 16
	ja	.part
	pop	cx
	inc	word [ry]
	dec	dx
	jnz	.line
	popa
	ret

; the cell AL as AH (EMPTY, BRICK, FOOD)
draw_cell:
	pusha
	mov	bl, ah
	xor	ah, ah
	mov	cl, COLS
	div	cl
	mov	dh, ah
	mov	cl, CELL
	mul	cl
	add	ax, Y0
	mov	[ry], ax
	mov	al, dh
	mul	cl
	add	ax, X0
	mov	[rx], ax
	mov	al, CELL * 2
	mul	bl
	add	ax, cell_pics
	mov	si, ax
	mov	cx, CELL
	mov	dx, 0FFE0h
.r:	cs lodsw
	call	row
	inc	word [ry]
	loop	.r
	popa
	ret

; the same, and in the grid
set_cell:
	push	bx
	xor	bh, bh
	mov	bl, al
	mov	[grid + bx], ah
	pop	bx
	jmp	draw_cell

; the text CS:SI at AX, BX, enlarged CL times (1-3)
text:
	pusha
	mov	[tx], ax
	mov	[ty], bx
	xor	ch, ch
	mov	[tscale], cx
.next:	cs lodsb
	or	al, al
	jz	.end
	call	glyph
	mov	al, 6
	mul	byte [tscale]
	add	[tx], ax
	jmp	.next
.end:	popa
	ret

glyph:
	pusha
	sub	al, ' '
	xor	ah, ah
	imul	ax, ax, 7
	add	ax, font
	mov	si, ax
	mov	ax, [tx]
	mov	[rx], ax
	mov	ax, [ty]
	mov	[ry], ax
	mov	al, 6                   ; the mask: six columns, enlarged
	mul	byte [tscale]
	mov	dx, 0FFFFh
	cmp	al, 16
	jae	.lines
	mov	cl, al
	shr	dx, cl
	not	dx
.lines:	mov	cx, 7
.line:	push	cx
	cs lodsb
	mov	ah, al
	shl	ah, 3
	xor	bx, bx
	mov	ch, 5
.bit:	shl	ah, 1
	sbb	al, al
	mov	cl, [tscale]
.copy:	shl	al, 1
	rcl	bx, 1
	dec	cl
	jnz	.copy
	dec	ch
	jnz	.bit
	mov	al, 5
	mul	byte [tscale]
	mov	cl, 16
	sub	cl, al
	shl	bx, cl
	mov	ax, bx
	mov	cx, [tscale]
.same:	call	row
	inc	word [ry]
	loop	.same
	pop	cx
	loop	.line
	popa
	ret

; the number AX in CX seven-segment digits, the last one at BX, DX (going left 17 a digit)
DIGIT_W	equ	17
number:
	pusha
	mov	di, 10
.digit:	push	dx
	xor	dx, dx
	div	di
	mov	si, dx
	pop	dx
	push	ax
	mov	al, [cs:segments + si]
	call	digit
	pop	ax
	sub	bx, DIGIT_W
	or	ax, ax
	loopnz	.digit
	jcxz	.end
.blank:	xor	al, al                  ; no zeros in front
	call	digit
	sub	bx, DIGIT_W
	loop	.blank
.end:	popa
	ret

; the segments AL (bit 0 = a) at BX, DX
digit:
	pusha
	mov	[tx], bx
	mov	[ty], dx
	mov	bp, seg_rects
	mov	ah, al
	mov	cx, 7
.seg:	push	cx
	push	ax
	xor	si, si
	shr	ah, 1
	jnc	.off
	dec	si
.off:	xor	ch, ch
	xor	dh, dh
	mov	al, [cs:bp]
	xor	ah, ah
	add	ax, [tx]
	mov	bl, [cs:bp+1]
	xor	bh, bh
	add	bx, [ty]
	mov	cl, [cs:bp+2]
	mov	dl, [cs:bp+3]
	call	fill
	add	bp, 4
	pop	ax
	shr	ah, 1
	pop	cx
	loop	.seg
	popa
	ret

show_score:
	pusha
	mov	ax, [score]
	mov	bx, PANEL + 4 * DIGIT_W + 34
	mov	dx, 124
	mov	cx, 5
	call	number
	popa
	ret

show_hiscore:
	pusha
	mov	ax, [hiscore]
	mov	bx, PANEL + 4 * DIGIT_W + 34
	mov	dx, 76
	mov	cx, 5
	call	number
	popa
	ret

show_speed:
	pusha
	mov	al, [speed]
	xor	ah, ah
	mov	bx, PANEL + 51
	mov	dx, 172
	mov	cx, 1
	call	number
	mov	al, [level]
	xor	ah, ah
	mov	bx, PANEL + 122
	mov	cx, 1
	call	number
	popa
	ret

; the line under the panel: CS:SI, twice as big, at AX
message:
	call	no_message
	mov	bx, MSG_Y
	mov	cl, 2
	jmp	text

no_message:
	pusha
	mov	ax, PANEL - 10
	mov	bx, MSG_Y
	mov	cx, 320 - PANEL + 10
	mov	dx, 14
	xor	si, si
	call	fill
	popa
	ret

draw_frame:
	mov	bp, .rects
	mov	di, 4
	mov	si, 0FFFFh
.r:	mov	ax, [cs:bp]
	mov	bx, [cs:bp+2]
	mov	cx, [cs:bp+4]
	mov	dx, [cs:bp+6]
	call	fill
	add	bp, 8
	dec	di
	jnz	.r
	mov	si, .labels
.t:	cs lodsw
	or	ax, ax
	jz	.end
	mov	di, ax
	cs lodsw
	mov	bx, ax
	cs lodsw
	mov	cx, ax
	mov	ax, di
	call	text
.skip:	cs lodsb
	or	al, al
	jnz	.skip
	jmp	.t
.end:	ret

FX	equ	X0 - 5                  ; the frame: two pixels, two of room inside
FY	equ	Y0 - 5
FW	equ	COLS * CELL + 9
FH	equ	ROWS * CELL + 9
.rects:	dw	FX, FY, FW, 2           ; x, y, wide, high
	dw	FX, FY + FH - 2, FW, 2
	dw	FX, FY, 2, FH
	dw	FX + FW - 2, FY, 2, FH

.labels: dw	PANEL + 26, 8, 3
	db	"BRICK", 0
	dw	PANEL + 26, 34, 3
	db	"SNAKE", 0
	dw	PANEL + 34, 65, 1
	db	"HI-SCORE", 0
	dw	PANEL + 34, 113, 1
	db	"SCORE", 0
	dw	PANEL + 42, 161, 1
	db	"SPEED", 0
	dw	PANEL + 113, 161, 1
	db	"LEVEL", 0
	dw	0

clear_field:
	mov	cx, CELLS
	xor	ax, ax
.c:	call	set_cell
	inc	al
	loop	.c
	ret

; CS:SI, CX rows of ten bits, on the grid from the cell AL
draw_map:
	push	ax
	cs lodsw
	mov	dx, ax
	pop	ax
	shl	dx, 16 - COLS
	mov	bl, COLS
.bit:	shl	dx, 1
	mov	ah, EMPTY
	adc	ah, 0                   ; BRICK
	call	set_cell
	inc	al
	dec	bl
	jnz	.bit
	loop	draw_map
	ret

; ---------------------------------------------------------------- the title

main:
	mov	byte [speed0], 1
	mov	byte [level], 1
	call	record_load
	call	draw_frame
	mov	si, snd_start
	call	beep

title:
	mov	byte [state], 0
	mov	al, [speed0]
	mov	[speed], al
	call	clear_field
	mov	si, letter_s
	xor	al, al
	mov	cx, 9
	call	draw_map
	call	show_hiscore
	call	show_score
	call	show_speed
	mov	byte [demo], 0
	mov	byte [blink], 0
	call	take_keys
.loop:
	call	wait_tick
	inc	word [seed]

	mov	al, [blink]             ; the line at the bottom
	inc	byte [blink]
	and	al, 63
	jnz	.not_on
	mov	si, txt_push
	mov	ax, PANEL + 35
	call	message
.not_on:
	cmp	al, 44
	jne	.not_off
	call	no_message
.not_off:
	test	al, 3                   ; a snake of eight goes round the lower half
	jnz	.keys
	mov	al, [demo]
	call	ring
	mov	ah, BRICK
	call	draw_cell
	mov	al, [demo]
	add	al, 36 - 8
	call	ring
	mov	ah, EMPTY
	call	draw_cell
	inc	byte [demo]
	cmp	byte [demo], 36
	jb	.keys
	mov	byte [demo], 0
.keys:
	call	take_keys
	test	al, K_A
	jnz	play
	mov	bl, [speed]
	mov	bh, [level]
	test	al, K_RIGHT
	jz	.k1
	inc	bl
	cmp	bl, 9
	jbe	.k1
	mov	bl, 1
.k1:	test	al, K_LEFT
	jz	.k2
	dec	bl
	jnz	.k2
	mov	bl, 9
.k2:	test	al, K_UP
	jz	.k3
	inc	bh
	cmp	bh, LEVELS
	jbe	.k3
	mov	bh, 1
.k3:	test	al, K_DOWN
	jz	.k4
	dec	bh
	jnz	.k4
	mov	bh, LEVELS
.k4:	test	al, K_UP | K_DOWN | K_LEFT | K_RIGHT
	jz	.loop
	mov	[speed], bl
	mov	[speed0], bl
	mov	[level], bh
	call	show_speed
	mov	si, snd_click
	call	beep
	jmp	.loop

; AL, 0-71 along the edge of the lower 10x10 cells, clockwise from their corner: AL its cell
ring:
	cmp	al, 36
	jb	.in
	sub	al, 36
.in:	push	bx
	xor	bh, bh
	mov	bl, al
	mov	al, 100
	add	al, bl                  ; the top edge
	cmp	bl, 9
	jbe	.end
	mov	al, bl                  ; the right one: 109 + 10 (n - 9)
	sub	al, 9
	mov	bh, 10
	mul	bh
	add	al, 109
	cmp	bl, 18
	jbe	.end
	mov	al, 199 + 18            ; the bottom one
	sub	al, bl
	cmp	bl, 27
	jbe	.end
	mov	al, bl                  ; the left one: 190 - 10 (n - 27)
	sub	al, 27
	mul	bh
	neg	al
	add	al, 190
.end:	pop	bx
	ret

; ---------------------------------------------------------------- the game

play:
	cli                             ; the clock's seconds, for whoever is quick on the button
	mov	al, 70h
	out	26h, al
	in	al, 27h
	sti
	xor	[seed + 1], al
	cmp	word [seed], 0
	jne	.seeded
	inc	word [seed]
.seeded:
	call	no_message
	xor	ax, ax
	mov	[score], ax
	mov	[eaten], al
	mov	[record], al
	mov	[tail], al
	call	show_score
	mov	al, [level]
	dec	al
	mov	ah, ROWS * 2
	mul	ah
	add	ax, levels
	mov	si, ax
	xor	al, al
	mov	cx, ROWS
	call	draw_map

	mov	bx, body                ; three bricks in the middle, going up
	mov	al, 114
	mov	cx, 3
.snake:	mov	[bx], al
	mov	ah, BRICK
	call	set_cell
	sub	al, COLS
	inc	bx
	loop	.snake
	mov	byte [head], 2
	mov	byte [hx], 4
	mov	byte [hy], 9
	mov	byte [dir], 0
	mov	word [turn1], 256 * NONE + NONE
	call	new_food
	mov	si, snd_go
	call	beep
	call	take_keys
	mov	byte [state], 1
	mov	al, [tick]
	add	al, 40
	mov	[due], al

.loop:
	call	wait_tick
	call	take_keys
	test	al, K_B
	jnz	.pause
	call	steer
	inc	byte [blink]            ; the food blinks
	mov	al, [blink]
	and	al, 7
	jnz	.no_blink
	mov	al, [food]
	mov	ah, FOOD
	test	byte [blink], 8
	jz	.lit
	mov	ah, EMPTY
.lit:	call	draw_cell
.no_blink:
	mov	al, [tick]
	sub	al, [due]
	js	.loop
	mov	bl, [speed]
	xor	bh, bh
	mov	al, [cs:pace + bx - 1]
	add	[due], al
	call	step
	jnc	.loop
	jmp	over

.pause:
	mov	byte [state], 2
	mov	si, txt_pause
	mov	ax, PANEL + 41
	call	message
	mov	si, snd_click
	call	beep
.paused:
	call	wait_tick
	call	take_keys
	test	al, K_A | K_B
	jz	.paused
	call	no_message
	mov	byte [state], 1
	mov	al, [tick]
	add	al, 20
	mov	[due], al
	jmp	.loop

; the buttons AL into turns: two are kept, so that a quick U-turn is not lost. Only a turn to
; the side counts: not the way the snake is going, nor back into itself.
steer:
	mov	ah, K_UP
	xor	bl, bl
.dir:	test	al, ah
	jz	.next
	mov	bh, [dir]
	cmp	byte [turn1], NONE
	je	.first
	cmp	byte [turn2], NONE
	jne	.next
	mov	bh, [turn1]
	xor	bh, bl
	cmp	bh, 1
	jbe	.next
	mov	[turn2], bl
	jmp	.next
.first:	xor	bh, bl
	cmp	bh, 1
	jbe	.next
	mov	[turn1], bl
.next:	shl	ah, 1
	inc	bl
	cmp	bl, 4
	jb	.dir
	ret

; one cell on; carry: into a wall, a brick or itself (or there is no room for more food)
step:
	mov	al, [turn1]
	cmp	al, NONE
	je	.straight
	mov	[dir], al
	mov	al, [turn2]
	mov	[turn1], al
	mov	byte [turn2], NONE
.straight:
	mov	bl, [hx]
	mov	bh, [hy]
	mov	al, [dir]
	cmp	al, 1
	jb	.up
	je	.down
	cmp	al, 2
	je	.right
	dec	bl
	jmp	.moved
.right:	inc	bl
	jmp	.moved
.down:	inc	bh
	jmp	.moved
.up:	dec	bh
.moved:	cmp	bl, COLS                ; -1 is 255
	jae	.dead
	cmp	bh, ROWS
	jae	.dead
	mov	[hx], bl
	mov	[hy], bh
	mov	al, COLS
	mul	bh
	add	al, bl
	mov	dl, al                  ; the cell ahead
	xor	bh, bh
	mov	bl, al
	mov	dh, [grid + bx]
	mov	bl, [tail]
	mov	cl, [body + bx]         ; the tail's end
	cmp	dh, FOOD
	je	.forward
	cmp	dh, BRICK
	jne	.leave
	cmp	dl, cl                  ; it moves away just in time
	jne	.dead
.leave:	mov	al, cl
	mov	ah, EMPTY
	call	set_cell
	inc	byte [tail]
.forward:
	inc	byte [head]
	mov	bl, [head]
	mov	[body + bx], dl
	mov	al, dl
	mov	ah, BRICK
	call	set_cell
	cmp	dh, FOOD
	je	.eat
	clc
	ret
.dead:	stc
	ret

.eat:	mov	al, [speed]
	add	al, [level]
	dec	al
	mov	ah, 10
	mul	ah
	add	[score], ax
	mov	si, snd_eat
	inc	byte [eaten]
	cmp	byte [eaten], 10
	jb	.same
	mov	byte [eaten], 0
	cmp	byte [speed], 9
	jae	.same
	inc	byte [speed]
	call	show_speed
	mov	si, snd_faster
.same:	call	beep
	call	show_score
	mov	ax, [score]
	cmp	ax, [hiscore]
	jbe	new_food
	mov	[hiscore], ax
	mov	byte [record], 1
	call	show_hiscore
	; and on

; food on an empty cell; carry: there is none
new_food:
	mov	ax, [seed]
	mov	cx, 16
.rnd:	shr	ax, 1
	jnc	.zero
	xor	ax, 0B400h
.zero:	loop	.rnd
	mov	[seed], ax
	xor	dx, dx
	mov	cx, CELLS
	div	cx
	mov	bx, dx
.look:	cmp	byte [grid + bx], EMPTY
	je	.here
	inc	bx
	cmp	bx, CELLS
	jb	.in
	xor	bx, bx
.in:	loop	.look
	stc
	ret
.here:	mov	al, bl
	mov	[food], al
	mov	ah, FOOD
	call	set_cell
	mov	byte [blink], 0
	clc
	ret

; ---------------------------------------------------------------- the end

over:
	mov	byte [state], 3
	mov	si, snd_over
	call	beep
	cmp	byte [record], 0
	je	.no_record
	call	record_save
	mov	si, txt_record
	mov	ax, PANEL + 11
	jmp	.say
.no_record:
	mov	si, txt_over
	mov	ax, PANEL + 17
.say:	call	message

	mov	dx, 6                   ; the head blinks
.blink:	mov	bl, [head]
	xor	bh, bh
	mov	al, [body + bx]
	mov	ah, dl
	and	ah, 1
	call	draw_cell
	mov	cx, 8
	call	pause
	dec	dx
	jns	.blink

	mov	dl, ROWS                ; the field fills up from the bottom, then empties
	mov	al, CELLS - 1
	mov	ah, BRICK
.up:	mov	cx, COLS
.up1:	call	draw_cell
	dec	al
	loop	.up1
	call	wait_tick
	call	wait_tick
	dec	dl
	jnz	.up
	mov	cx, 20
	call	pause
	mov	dl, ROWS
	xor	al, al
	mov	ah, EMPTY
.down:	mov	cx, COLS
.down1:	call	draw_cell
	inc	al
	loop	.down1
	call	wait_tick
	call	wait_tick
	dec	dl
	jnz	.down
	mov	cx, 40
	call	pause
	jmp	title

; ---------------------------------------------------------------- data

txt_push   db	"PUSH A", 0
txt_pause  db	"PAUSE", 0
txt_over   db	"GAME OVER", 0
txt_record db	"NEW RECORD", 0

; ticks on, off, on ...
snd_start  db	5, 0
snd_click  db	1, 0
snd_go     db	2, 4, 2, 4, 6, 0
snd_eat    db	3, 0
snd_faster db	3, 3, 3, 3, 3, 0
snd_over   db	8, 6, 8, 6, 30, 0

pace	db	22, 19, 16, 14, 12, 10, 8, 6, 5         ; ticks a step, by speed

segments db	3Fh, 06h, 5Bh, 4Fh, 66h, 6Dh, 7Dh, 07h, 7Fh, 6Fh
seg_rects:                              ; a-g: x, y, wide, high in a 13x23 digit
	db	2, 0, 9, 2
	db	11, 2, 2, 9
	db	11, 12, 2, 9
	db	2, 21, 9, 2
	db	0, 12, 2, 9
	db	0, 2, 2, 9
	db	2, 10, 9, 3

	align	2
cell_pics:
	dw	0000000000000000b       ; empty: the shadow an LCD segment leaves
	dw	0000000000000000b
	dw	0000000000000000b
	dw	0000000000000000b
	dw	0000110000000000b
	dw	0000110000000000b
	dw	0000000000000000b
	dw	0000000000000000b
	dw	0000000000000000b
	dw	0000000000000000b
	dw	0000000000000000b

	dw	1111111111000000b       ; a brick
	dw	1000000001000000b
	dw	1011111101000000b
	dw	1011111101000000b
	dw	1011111101000000b
	dw	1011111101000000b
	dw	1011111101000000b
	dw	1011111101000000b
	dw	1000000001000000b
	dw	1111111111000000b
	dw	0000000000000000b

	dw	0000110000000000b       ; food
	dw	0001111000000000b
	dw	0011111100000000b
	dw	0111001110000000b
	dw	1110000111000000b
	dw	1110000111000000b
	dw	0111001110000000b
	dw	0011111100000000b
	dw	0001111000000000b
	dw	0000110000000000b
	dw	0000000000000000b

letter_s:
	dw	0000000000b
	dw	0001111000b
	dw	0011001100b
	dw	0011000000b
	dw	0001111000b
	dw	0000001100b
	dw	0011001100b
	dw	0001111000b
	dw	0000000000b

%macro	blank 1
	times %1 dw 0
%endmacro

; the bricks of each level. Free in all of them: the snake's start (column 4, rows 9-11) and
; the way up from it.
levels:
	blank	20                      ; 1

	blank	5                       ; 2
	dw	1110000111b
	blank	8
	dw	1110000111b
	blank	5

	blank	4                       ; 3
	times 4 dw 0010000100b
	blank	4
	times 4 dw 0010000100b
	blank	4

	blank	3                       ; 4
	dw	0111001110b
	times 3 dw 0100000010b
	blank	6
	times 3 dw 0100000010b
	dw	0111001110b
	blank	3

	blank	4                       ; 5
	dw	1111001111b
	blank	3
	times 4 dw 0010000100b
	blank	3
	dw	1111001111b
	blank	4
%if $ - levels != LEVELS * ROWS * 2
%error "a level is not 20 rows"
%endif

%include "font.inc"

; ---------------------------------------------------------------- the reset vector

	times 0FFF0h - ($ - $$) db 0FFh
	jmp	0F000h:start
	db	"12/23/26"
	times 10000h - ($ - $$) db 0FFh
