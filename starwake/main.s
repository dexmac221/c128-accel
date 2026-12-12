; STARWAKE - a space flight on the C128's VDC: original ships in 3D,
; hidden lines removed, on the 640x200 bitmap, the CPU at 2 MHz. Built on
; VDCWIRE (../vdcwire); the flight is in flight.s.
;
; Two builds of this file. starwake.prg runs in C128 mode (BASIC stub at
; $1C01). starwake64.prg (-D C64, stub at $0801) runs in C64 mode on a C128:
; the VDC and the 2 MHz are still there, and a C128 that starts in C64 mode
; because of a cartridge (a Kung Fu Flash) never had its VDC set up by the
; KERNAL, so that build sets it up itself.
;
; A frame:
;   fly   the controls; every object turned and moved (flight.s)
;   draw  each object: its matrix, the faces that look at the camera, the
;         vertices of the edges to draw, the lines, into one half of the
;         RAM bitmap. The bitmap is column-major: page BUFP+c is 8-pixel
;         column c; offsets 0-127 are the rows of one frame, 128-255 the
;         rows of the other. So a line steps a row with INY.
;   diff  in the screen areas the ships cover now or covered a frame ago,
;         the new half is compared with the old one (what the VDC shows,
;         or will once the queue before is sent). Changed bytes go to a
;         queue as runs (VDC address, count, bytes); the old half is
;         cleared on the way and becomes the next frame's.
;   send  the queue goes to the VDC: at once, waiting for "ready" (WAIT),
;         or only during the vertical blank, while the next frame is drawn
;         (BLANK, the default; pump is called all through the drawing).
;
; The numbers are integers end to end; ref.py does the same arithmetic and
; tests.py checks the VDC's bitmap against it byte for byte.

        .include "tables.inc"
.ifndef C64
        .import __LOWCODE_LOAD__, __LOWCODE_RUN__, __LOWCODE_SIZE__
.endif

VDC_A   = $D600
VDC_D   = $D601
MMUCR   = $FF00
KINJ    = $033C             ; keys from the monitor: bit 7 set + key bits (see keys)
QLIMA   = $7F               ; a queue stops taking runs at this page
QLIMB   = $F3

        .charmap $40, $00   ; text in screen codes: @ A-Z
        .repeat 26, i
        .charmap $41 + i, $01 + i
        .endrepeat

.macro PUMPQ                    ; pump, if the VDC is in its vertical blank (WAIT
        lda VDC_A               ; mode empties the queue at the end of each frame,
        and #$20                ; so there is never anything to send while drawing)
        beq :+
        jsr pump
:
.endmacro

.macro COL3 lo, hi              ; A = (hi:lo) >> 3, for values under 2048
        ldy hi                  ; (the shift tables; Y changed)
        lda SLT+3*256,y
        ldy lo
        ora SRT+3*256,y
.endmacro

; ---------------------------------------------------------------------------
        .zeropage
tmp:    .res 1
tmp2:   .res 1
t16:    .res 2
prodl:  .res 1
prodh:  .res 1
ma:     .res 1
mb:     .res 1
vl:     .res 1              ; fin's input
vh:     .res 1
sp1:    .res 2              ; a saved product
sa:     .res 1              ; sines and cosines of the three angles
ca:     .res 1
sb:     .res 1
cb:     .res 1
sc:     .res 1
cc:     .res 1
t1:     .res 1
t2:     .res 1
t3:     .res 1
t4:     .res 1
cv0:    .res 1              ; xform's input (a vertex or a normal) ...
cv1:    .res 1
cv2:    .res 1
r0:     .res 2              ; ... and output (the matrix times it)
r1:     .res 2
r2:     .res 2
psx:    .res 1              ; the position brought within -64..63
psy:    .res 1
psz:    .res 1
dot:    .res 2
cx:     .res 2              ; project's input: camera space, quarter units
cy:     .res 2
cz:     .res 2
zl:     .res 1
zh:     .res 1
axl:    .res 1
axh:    .res 1
ayl:    .res 1
ayh:    .res 1
sft:    .res 1
rr:     .res 1
b1:     .res 1
b2:     .res 1
sx:     .res 2              ; project's output: screen x, y
sy:     .res 2
obj:    .res 1              ; the object being drawn and its model's numbers
vbase:  .res 1
nv:     .res 1
ebase:  .res 1
ne:     .res 1
fbase:  .res 1
nf:     .res 1
sh:     .res 1
kk:     .res 1
tag:    .res 1
cur:    .res 1
px:     .res 2              ; the object's position (world units) ...
py:     .res 2
pz:     .res 2
p4x:    .res 2              ; ... in quarter units
p4y:    .res 2
p4z:    .res 2
bx0:    .res 2              ; its screen box: x min, x max, y min, y max
bx1:    .res 2
by0:    .res 2
by1:    .res 2
pt:     .res 24             ; points of the line code: P1, P2, A, B, M, I
c1:     .res 1
c2:     .res 1
cm:     .res 1
ptr:    .res 2              ; a column of the half being drawn
err:    .res 1
dx:     .res 1
ady:    .res 1
lm:     .res 1
dxh:    .res 1
qp:     .res 2
erow:   .res 1              ; the queue being filled: the row of its last marker
qi:     .res 1              ; ... and the entry in its block
ecol:   .res 1
ecol2:  .res 1
etmp:   .res 1
etmp2:  .res 1
pi:     .res 1              ; the pump: the entry in the block it sends
pnext:  .res 1              ; the column that follows the last byte sent
pbl:    .res 1              ; the VDC address of its row
pbh:    .res 1
pcl:    .res 1              ; the VDC's address now
pch:    .res 1
tmp3:   .res 1
hf0:    .res 1              ; a HUD field: first and last+1 column, pixel row
hf1:    .res 1
hrow:   .res 1
parity: .res 1              ; the half being drawn: 0 or 1
half:   .res 1              ; ... as an offset: 0 or 128
mode:   .res 1              ; 0 WAIT, 1 BLANK
cull:   .res 1              ; hidden lines removed
nships: .res 1
paused: .res 1
pact:   .res 1              ; the pump has a queue to send
qsel:   .res 1              ; the queue being filled: 0 or 1
qover:  .res 1
rs:     .res 2              ; random numbers
pal:    .res 1
phase:  .res 1              ; where the time goes (see setphase)
tlast:  .res 2
keyold: .res 1
lastsec: .res 1
fcount: .res 1
hudon:  .res 1
rcnt:   .res 1
ri:     .res 1
fp:     .res 2
num:    .res 2
qbytes: .res 2
eidx:   .res 1              ; shards' edge
psave:  .res 1
hcol:   .res 1
roll:   .res 1              ; the flight (flight.s): the player's rates, speed
pitch:  .res 1
speed:  .res 1
joy:    .res 1              ; joystick 2, 1 = pressed: up 1, down 2, left 4, right 8, fire 16
tidyi:  .res 1              ; the object tidied next
mobj:   .res 1
mk:     .res 1
msa:    .res 1              ; mshift's factor's sign (see mset)
msgn:   .res 1
m24:    .res 3
mpi:    .res 1              ; minsky's components
mqi:    .res 1
mtop:   .res 1
mtmp:   .res 1
ma16:   .res 2              ; mul16's operands and product
mb16:   .res 2
ua:     .res 2
ub:     .res 2
p32:    .res 4
acc:    .res 4
tn:     .res 6              ; tidy's nose, roof, side
tr:     .res 6
ts:     .res 6
tf:     .res 2
td:     .res 2
energy: .res 1              ; the combat (flight.s)
kills:  .res 2
lcool:  .res 1              ; frames before the laser fires again
lasnow: .res 1              ; the laser drawn this frame, a frame ago
lasold: .res 1
dead:   .res 1
deadt:  .res 1
regen:  .res 1
flash:  .res 1
r24:    .res 1              ; VDC register 24 as set up (the flash reverses it)
xk:     .res 1              ; the object drawn explodes: EXPA of its frame, or 0
best:   .res 1
bestz:  .res 2
kq:     .res 2
tdots:  .res 6

P1      = pt
P2      = pt + 4
PA      = pt + 8
PB      = pt + 12
PM      = pt + 16
PI      = pt + 20

; ---------------------------------------------------------------------------
        .bss
SXL:    .res NVERT          ; the screen position of each vertex (global numbers)
SXH:    .res NVERT
SYL:    .res NVERT
SYH:    .res NVERT
VTAG:   .res NVERT          ; = tag: the vertex is needed by an edge to draw
FVIS:   .res NFACE          ; 1: the face looks at the camera
VCODE:  .res NVERT          ; each projected vertex's outcode (left 1, right 2, up 4, down 8)
VL:     .res 12*NOBJ        ; each object's position and axes (see flight.s)
VH:     .res 12*NOBJ
OSPD:   .res NOBJ           ; its speed along its nose, its own roll and pitch
OROLL:  .res NOBJ
OPITCH: .res NOBJ
OHP:    .res NOBJ           ; hits it can still take
OEXP:   .res NOBJ           ; exploding: its frame 1..EXPN
OCOOL:  .res NOBJ           ; frames before it may fire again
fo:     .res 1              ; fdraw: the field's text in FT
bnew:   .res 1              ; bar: the new length, the bar, its columns
bk:     .res 1
bc0:    .res 1
bc1:    .res 1
bcol:   .res 1
BARV:   .res NBARS          ; each bar's length on the screen
tick:   .res 1              ; flips each frame: tidy on 1
nel:    .res 1              ; the edges to draw (marks), and the one drawn (edges)
eli:    .res 1
ELIST:  .res MAXE
OBV:    .res NOBJ           ; the box drawn a frame ago: valid, columns, rows
OBC0:   .res NOBJ
OBC1:   .res NOBJ
OBR0:   .res NOBJ
OBR1:   .res NOBJ
NBV:    .res NOBJ           ; the box drawn now
NBC0:   .res NOBJ
NBC1:   .res NOBJ
NBR0:   .res NOBJ
NBR1:   .res NOBJ
STXL:   .res NSTARS         ; the stars: eighths of a pixel from the view's centre
STXH:   .res NSTARS
STYL:   .res NSTARS
STYH:   .res NSTARS
SOV:    .res NSTARS         ; a star's byte a frame ago: valid, column, row
SOC:    .res NSTARS
SOR:    .res NSTARS
SNV:    .res NSTARS         ; and now
SNC:    .res NSTARS
SNR:    .res NSTARS

        .segment "QUEUEA"
QA:     .res $1400

        .segment "SHIFTT"       ; made by init. A 16-bit (hi:lo) >> s is
SRT:    .res 8*256          ; low byte SRT[s][lo] | SLT[s][hi], high byte SRT[s][hi]
SLT:    .res 8*256          ; (or RST[s-2][hi], signed, s = 2..4); SRT[s][v] = v >> s,
RST:    .res 3*256          ; SLT[s][v] = (v << (8 - s)) & 255

        .segment "HIGH"
QB:     .res $1400          ; $E000-$F3FF
FRAW:   .res $200           ; characters 0-63 from the character ROM
FONTP:  .res $200           ; the same by pixel row: row r of char c at r*64+c
RCC0:   .res 64             ; the diff's rectangles
RCC1:   .res 64
RCR0:   .res 64
RCR1:   .res 64
FT:     .res FTSIZE         ; the panel's fields: their text ...
FS:     .res FTSIZE         ; ... and what they show
SUMS:   .res 15             ; 24-bit sums: ticks in draw, diff, send, wait; queue entries
AVG:    .res 10             ; the last second's averages a frame
FPS:    .res 1

; ---------------------------------------------------------------------------
        .segment "LOADADDR"
.ifdef C64
        .word $0801
.else
        .word $1C01
.endif
        .segment "EXEHDR"
        .word @next
        .word 10
.ifdef C64
        .byte $9E, "2061", 0
.else
        .byte $9E, "7181", 0
.endif
@next:  .word 0

; ---------------------------------------------------------------------------
        .code
start:  sei
        cld
        ldx #$FF
        txs
.ifdef C64
        lda #$35                ; RAM everywhere, I/O at $D000
        sta $01
.else
        lda $0A03               ; the KERNAL's PAL flag
        sta pal
        lda #$3E                ; RAM bank 0 everywhere, I/O at $D000
        sta MMUCR
        lda #<__LOWCODE_LOAD__  ; the flight's code to $0800, from after the
        sta ptr                 ; tables (where the first queue goes)
        lda #>__LOWCODE_LOAD__
        sta ptr+1
        lda #<__LOWCODE_RUN__
        sta fp
        lda #>__LOWCODE_RUN__
        sta fp+1
        ldx #>(__LOWCODE_SIZE__ + 255)
        ldy #0
@cp:    lda (ptr),y
        sta (fp),y
        iny
        bne @cp
        inc ptr+1
        inc fp+1
        dex
        bne @cp
.endif
        lda #$7F                ; no interrupts from the CIAs or the VIC-II
        sta $DC0D
        sta $DD0D
        lda $DC0D
        lda $DD0D
        lda #0
        sta $D01A
        lda #$FF
        sta $D019
        lda #<nmi
        sta $FFFA
        sta $FFFE
        lda #>nmi
        sta $FFFB
        sta $FFFF
.ifdef C64
        jsr palcheck
.endif
        lda $D011               ; 40-column screen off, CPU at 2 MHz
        and #$EF
        sta $D011
        lda #1
        sta $D030
.ifdef C64
        jsr vdcsetup            ; all the registers, as the C128 KERNAL sets them
        lda #$33                ; the character ROM at $D000
        sta $01
.else
        lda #$0F                ; the character ROM at $D000
        sta MMUCR
.endif
        ldx #0
@font:  lda $D000,x
        sta FRAW,x
        lda $D100,x
        sta FRAW+$100,x
        inx
        bne @font
.ifdef C64
        lda #$35
        sta $01
.else
        lda #$3E
        sta MMUCR
.endif
        jsr init
mainloop:
        jsr keys
        lda paused
        bne :+
        jsr advance
:       jsr doflash
        lda #0
        sta obj
@obj:   ldx obj
        cpx nships
        bcs @none
        jsr drawobj
        PUMPQ
        jmp @next
@none:  lda #0
        sta NBV,x
@next:  inc obj
        lda obj
        cmp #NOBJ
        bne @obj
        jsr stars
        jsr sights
        jsr rects
        lda #1
        jsr setphase
        jsr diff
        lda #0
        jsr setphase
        jsr clock
        jsr endq
        jsr handover
        lda parity
        eor #1
        sta parity
        lsr
        ror
        sta half
        lda mode
        bne :+
        jsr flush
:       jmp mainloop

nmi:    rti

; ---------------------------------------------------------------------------
; Set-up
.ifdef C64
palcheck:                       ; pal = 1 when the raster goes past line 287
@w1:    bit $D011
        bpl @w1
        lda #0
        sta tmp
@w2:    lda $D012
        cmp tmp
        bcc @lo
        sta tmp
@lo:    bit $D011
        bmi @w2
        lda tmp
        cmp #$20
        lda #0
        rol
        sta pal
        rts

vdcsetup:
        ldy #0
@r:     ldx VDCINIT,y
        bmi @tab
        lda VDCINIT+1,y
        jsr vdcw
        iny
        iny
        bne @r
@tab:   lda VDC_A               ; the chip's version: 0 has its own scroll
        and #7
        beq :+
        ldx #25
        lda #$47
        jsr vdcw
:       lda pal
        beq :+
        ldx #4
        lda #$26
        jsr vdcw
        ldx #7
        lda #$20
        jsr vdcw
:       rts

; the C128 KERNAL's table ($E2F8 in ROM 318020-05): register, value
VDCINIT:
        .byte 0,$7E, 1,$50, 2,$66, 3,$49, 4,$20, 5,$00, 6,$19, 7,$1D
        .byte 8,$00, 9,$07, 10,$20, 11,$07, 12,$00, 13,$00, 14,$00, 15,$00
        .byte 20,$08, 21,$00, 23,$08, 24,$20, 25,$40, 26,$F0, 27,$00, 28,$20
        .byte 29,$07, 34,$7D, 35,$64, 36,$05, 22,$78, $FF
.endif

init:   lda #0                  ; no keys from the monitor yet
        sta KINJ
        lda #$FF                ; keyboard: CIA 1 port A out, port B in
        sta $DC02
        lda #0
        sta $DC03
        lda #$FF
        sta $DC00
        sta $D02F               ; the C128's extra key lines: none
        lda $DC0E               ; time of day at 50 Hz (PAL) or 60, started
        and #$7F
        ldx pal
        beq :+
        ora #$80
:       sta $DC0E
        lda $DC0F
        and #$7F
        sta $DC0F
        lda #0
        sta $DC0B
        sta $DC0A
        sta $DC09
        sta $DC08
        lda #$FF                ; CIA 2 timer A: free-running, a tick a microsecond
        sta $DD04
        sta $DD05
        lda #$11
        sta $DD0E
        ; the font by pixel rows
        ldx #0
@fr:    txa
        and #7
        sta tmp                 ; row
        txa
        lsr
        lsr
        lsr
        sta tmp2                ; character
        lda tmp
        asl
        asl
        asl
        asl
        asl
        asl                     ; row * 64 (rows 0-3)
        ora tmp2
        tay
        lda tmp
        and #4
        bne @hi
        lda FRAW,x
        sta FONTP,y
        jmp @fn
@hi:    lda FRAW,x
        sta FONTP+$100,y
@fn:    inx
        bne @fr
@fr2:   txa                     ; characters 32-63
        and #7
        sta tmp
        txa
        lsr
        lsr
        lsr
        ora #32
        sta tmp2
        lda tmp
        asl
        asl
        asl
        asl
        asl
        asl
        ora tmp2
        tay
        lda tmp
        and #4
        bne @hi2
        lda FRAW+$100,x
        sta FONTP,y
        jmp @fn2
@hi2:   lda FRAW+$100,x
        sta FONTP+$100,y
@fn2:   inx
        bne @fr2
        ldx #0                  ; the shift tables
@sh:    txa
        .repeat 8, k
        sta SRT+k*256,x
        lsr
        .endrepeat
        txa
        .repeat 7, k
        asl
        sta SLT+(7-k)*256,x
        .endrepeat
        lda #0
        sta SLT,x
        txa
        cmp #$80
        ror
        .repeat 3, k
        cmp #$80
        ror
        sta RST+k*256,x
        .endrepeat
        inx
        bne @sh
        stx sft                 ; project's shift tables: as assembled, s = 0
        jsr vdcinit             ; the VDC's bitmap, and the panel on it (DECOR may
        jsr decor               ; be loaded where the RAM bitmap goes: first)
        ; both halves of the RAM bitmap clear
        lda #0
        sta ptr
        lda #BUFP
        sta ptr+1
        ldx #VIEWW
        lda #0
        ldy #0
@clr:   sta (ptr),y
        iny
        bne @clr
        inc ptr+1
        dex
        bne @clr
        ; the flight's start
        jsr restart
        ldx #NOBJ-1
        lda #0
@obj:   sta OBV,x
        sta NBV,x
        dex
        bpl @obj
        sta joy
        sta lasnow
        sta lasold
        sta flash
        ldx #24                 ; register 24 as it is, for the flash
        jsr vdcr
        and #$BF
        sta r24
        lda #$E1
        sta rs
        lda #$AC
        sta rs+1
        ldx #0
@st:    jsr newstar
        lda #0
        sta SOV,x
        sta SNV,x
        inx
        cpx #NSTARS
        bne @st
        lda #0
        sta parity
        sta half
        sta paused
        sta pact
        sta qsel
        sta qover
        sta keyold
        sta fcount
        sta phase
        sta tag
        lda #1
        sta mode
        sta cull
        lda #NOBJ               ; all the objects are drawn
        sta nships
        ldx #14
        lda #0
@sm:    sta SUMS,x
        dex
        bpl @sm
        ldx #9
@av:    sta AVG,x
        dex
        bpl @av
        sta FPS
        lda $DC09
        sta lastsec
        jsr gettime
        lda t16
        sta tlast
        lda t16+1
        sta tlast+1
        lda #1
        sta hudon
        ; the panel's fields: blank on the screen; the bars empty
        ldx #FTSIZE-1
        lda #$20
:       sta FS,x
        dex
        bpl :-
        lda #0
        ldx #NBARS-1
:       sta BARV,x
        dex
        bpl :-
        jsr qinit
        jsr hud2
        jsr hud3
        jsr endq
        jsr handover
        jsr flush
        rts

vdcinit:
        ldx #25                 ; bitmap, no attributes (keep the scroll)
        jsr vdcr
        and #$0F
        ora #$80
        jsr vdcw
        ldx #26                 ; white on black
        lda #$F0
        jsr vdcw
        ldx #10                 ; no cursor
        lda #$20
        jsr vdcw
        ldx #12
        lda #0
        jsr vdcw
        ldx #13
        jsr vdcw
        ldx #27
        jsr vdcw
        ldx #24                 ; block writes fill
        jsr vdcr
        and #$7F
        jsr vdcw
        ldx #18                 ; clear the whole 16 KB
        lda #0
        jsr vdcw
        ldx #19
        jsr vdcw
        ldy #64
@f:     ldx #31
        lda #0
        jsr vdcw
        ldx #30
        lda #255
        jsr vdcw
        dey
        bne @f
        rts

; ---------------------------------------------------------------------------
; VDC access
vdcw:   stx VDC_A               ; register X = A
:       bit VDC_A
        bpl :-
        sta VDC_D
        rts

vdcr:   stx VDC_A               ; A = register X
:       bit VDC_A
        bpl :-
        lda VDC_D
        rts

; ---------------------------------------------------------------------------
; Multiplication
umul:   sta um1+1               ; prod = A * Y, unsigned (quarter squares)
        sta um3+1
        eor #$FF
        sta um2+1
        sta um4+1
        sec
um1:    lda SQ1L,y
um2:    sbc SQ2L,y
        sta prodl
um3:    lda SQ1H,y
um4:    sbc SQ2H,y
        sta prodh
        rts

smul:   sta ma                  ; prod = A * Y, signed
        sty mb
        lda ma
        bpl :+
        eor #$FF
        clc
        adc #1
:       sta tmp
        lda mb
        bpl :+
        eor #$FF
        clc
        adc #1
:       tay
        lda tmp
        jsr umul
        lda ma
        eor mb
        bpl :+
        sec
        lda #0
        sbc prodl
        sta prodl
        lda #0
        sbc prodh
        sta prodh
:       rts

sh7:    lda prodl               ; A = prod >> 7 (it fits)
        asl
        lda prodh
        rol
        rts

; A = clamp(v >> 7, -127, 127) >> 1: a matrix entry, -64..63
fin:    lda vl
        asl
        lda vh
        rol
        bcs @neg
        bpl @ok
        lda #$7F
        bne @ok
@neg:   cmp #$81
        bcs @ok
        lda #$81
@ok:    cmp #$80
        ror
        rts

; The matrix times a vector, the products from quarter squares of the
; signed sum and difference: m*v = T(m+v) - T(v-m), with T indexed by the
; byte, so m and v must stay in -64..63. Each product's four table reads
; have m (or -m) patched into their addresses' low bytes.
.macro TP i, j, first
.ident(.sprintf("tpl%d%d", i, j)):
        lda TQL,y
        sec
.ident(.sprintf("tql%d%d", i, j)):
        sbc TQL,y
  .if first
        sta .ident(.sprintf("r%d", i))
  .else
        tax
  .endif
.ident(.sprintf("tph%d%d", i, j)):
        lda TQH,y
.ident(.sprintf("tqh%d%d", i, j)):
        sbc TQH,y
  .if first
        sta .ident(.sprintf("r%d", i))+1
  .else
        sta tmp
        txa
        clc
        adc .ident(.sprintf("r%d", i))
        sta .ident(.sprintf("r%d", i))
        lda tmp
        adc .ident(.sprintf("r%d", i))+1
        sta .ident(.sprintf("r%d", i))+1
  .endif
.endmacro

.macro SETM i, j                ; matrix entry (i, j) = A
        sta .ident(.sprintf("tpl%d%d", i, j))+1
        sta .ident(.sprintf("tph%d%d", i, j))+1
        eor #$FF
        clc
        adc #1
        sta .ident(.sprintf("tql%d%d", i, j))+1
        sta .ident(.sprintf("tqh%d%d", i, j))+1
.endmacro

xform:  ldy cv0
        TP 0, 0, 1
        TP 1, 0, 1
        TP 2, 0, 1
        ldy cv1
        TP 0, 1, 0
        TP 1, 1, 0
        TP 2, 1, 0
        ldy cv2
        TP 0, 2, 0
        TP 1, 2, 0
        TP 2, 2, 0
        rts

; dot = pm . (NX, NY, NZ) of face X, pm patched in the same way (X kept;
; faces does it)
.macro DP j, first, src
        ldy src,x
.ident(.sprintf("dpl%d", j)):
        lda TQL,y
        sec
.ident(.sprintf("dql%d", j)):
        sbc TQL,y
  .if first
        sta dot
  .else
        sta tmp3
  .endif
.ident(.sprintf("dph%d", j)):
        lda TQH,y
.ident(.sprintf("dqh%d", j)):
        sbc TQH,y
  .if first
        sta dot+1
  .else
        sta tmp
        clc
        lda tmp3
        adc dot
        sta dot
        lda tmp
        adc dot+1
        sta dot+1
  .endif
.endmacro

.macro SETD j
        sta .ident(.sprintf("dpl%d", j))+1
        sta .ident(.sprintf("dph%d", j))+1
        eor #$FF
        clc
        adc #1
        sta .ident(.sprintf("dql%d", j))+1
        sta .ident(.sprintf("dqh%d", j))+1
.endmacro


; ---------------------------------------------------------------------------
; An object: X = its slot
drawobj:
        stx obj
        lda OMOD,x
        tay
        lda MVB,y
        sta vbase
        lda MNV,y
        sta nv
        lda MEB,y
        sta ebase
        lda MNE,y
        sta ne
        lda MFB,y
        sta fbase
        lda MNF,y
        sta nf
        lda MSH,y
        sta sh
        jsr place
        bcs @rej
        lda xk
        bne @boom
        jsr cullset
        jsr faces
        jsr marks
        jsr verts
        bcs @rej
        jsr box
        bcs @rej
        jsr edges
        rts
@boom:  jsr allvis              ; exploding: all its edges, in pieces
        jsr marks
        jsr verts
        bcs @rej
        jsr box
        bcs @rej
        jmp shards
@rej:   ldx obj
        lda #0
        sta NBV,x
        rts

.macro ABS16 src, dst           ; dst = |src| (16-bit)
        lda src+1
        bpl :+
        sec
        lda #0
        sbc src
        sta dst
        lda #0
        sbc src+1
        sta dst+1
        jmp :++
:       lda src
        sta dst
        lda src+1
        sta dst+1
:
.endmacro

; The camera seen from the model: k brings the position within -64..63
; (ps = p >> k), then pm = M^T ps >> 7 (quarter squares: both -64..63).
; A face looks at the camera when pm . n + (d >> (k+1)) < 0: three
; products a face, not twelve.
cullset:
        ABS16 px, t16
        lda t16
        sta sp1
        lda t16+1
        sta sp1+1
        ABS16 py, t16
        lda t16
        ora sp1
        sta sp1
        lda t16+1
        ora sp1+1
        sta sp1+1
        ABS16 pz, t16
        lda t16
        ora sp1
        sta sp1
        lda t16+1
        ora sp1+1
        sta sp1+1
        ldx sp1+1               ; k = the bit length of the largest - 6, or 0
        beq @lo
        lda NSH,x
        clc
        adc #2
        bne @kd
@lo:    lda sp1
        ldx #0
        cmp #64
        bcc @kx
        inx
        cmp #128
        bcc @kx
        inx
@kx:    txa
@kd:    sta kk
        clc                     ; ps = p >> k: its low byte, by the shift tables
        adc #>SRT
        .repeat 3, i
        sta .ident(.sprintf("csr%d", i))+2
        .endrepeat
        adc #>SLT - >SRT
        .repeat 3, i
        sta .ident(.sprintf("csl%d", i))+2
        .endrepeat
        .repeat 3, i
        ldx px+2*i
.ident(.sprintf("csr%d", i)):
        lda SRT,x
        ldx px+2*i+1
.ident(.sprintf("csl%d", i)):
        ora SLT,x
        sta psx+i
        .endrepeat
        .repeat 3, j
        .repeat 3, i            ; m(i,j) ps(i) = T(ps + m) - T(ps - m), m as patched
        lda psx+i
        clc
        adc .ident(.sprintf("tpl%d%d", i, j))+1
        tax
        lda psx+i
        sec
        sbc .ident(.sprintf("tpl%d%d", i, j))+1
        tay
        sec
        lda TQL,x
        sbc TQL,y
  .if i = 0
        sta sp1
  .else
        sta tmp
  .endif
        lda TQH,x
        sbc TQH,y
  .if i = 0
        sta sp1+1
  .else
        sta tmp2
        clc
        lda tmp
        adc sp1
        sta sp1
        lda tmp2
        adc sp1+1
        sta sp1+1
  .endif
        .endrepeat
        lda sp1                 ; >> 7
        asl
        lda sp1+1
        rol
        SETD j
        .endrepeat
        rts

; a face looks at the camera when pm . n + (d >> s) < 0, s = kk + 1: d >> s
; from the block for s in FDSL/FDSH
FSPL:   .repeat 8, k
        .byte <(FDSL + k * NFACE)
        .endrepeat
FSPH:   .repeat 8, k
        .byte >(FDSL + k * NFACE)
        .endrepeat
FSQL:   .repeat 8, k
        .byte <(FDSH + k * NFACE)
        .endrepeat
FSQH:   .repeat 8, k
        .byte >(FDSH + k * NFACE)
        .endrepeat

faces:  ldy kk
        lda FSPL,y
        sta fcl+1
        lda FSPH,y
        sta fcl+2
        lda FSQL,y
        sta fch+1
        lda FSQH,y
        sta fch+2
        ldx fbase
        lda nf
        sta cur
fcf:    DP 0, 1, NX
        DP 1, 0, NY
        DP 2, 0, NZ
        clc                     ; the sign is all that counts
fcl:    lda FDSL,x
        adc dot
fch:    lda FDSH,x
        adc dot+1
        bvc :+
        eor #$80
:       bmi :+
        lda cull
        beq :+
        lda #0
        beq :++
:       lda #1
:       sta FVIS,x
        inx
        dec cur
        bne fcf
        rts

; VTAG = tag for the vertices of the edges to draw
marks:  inc tag
        bne :++
        ldx #NVERT-1            ; the tag came round: forget the old ones
        lda #0
:       sta VTAG,x
        dex
        bpl :-
        inc tag
:       lda #0                  ; and the list of those edges, ELIST
        sta nel
        ldx ebase
        lda ne
        sta cur
@e:     ldy EF1,x
        lda FVIS,y
        ldy EF2,x
        ora FVIS,y
        beq @n
        lda tag
        ldy E1,x
        sta VTAG,y
        ldy E2,x
        sta VTAG,y
        txa
        ldy nel
        sta ELIST,y
        inc nel
@n:     inx
        dec cur
        bne @e
        rts

.macro BMIN src, dst            ; dst = min(dst, src), signed 16-bit
        lda src
        cmp dst
        lda src+1
        sbc dst+1
        bvc :+
        eor #$80
:       bpl :+
        lda src
        sta dst
        lda src+1
        sta dst+1
:
.endmacro

.macro BMAX src, dst
        lda dst
        cmp src
        lda dst+1
        sbc src+1
        bvc :+
        eor #$80
:       bpl :+
        lda src
        sta dst
        lda src+1
        sta dst+1
:
.endmacro

; the needed vertices turned, placed and projected; carry set: one is not
; on the screen's side of things (too near, too far to the side). The
; turned vertex r is r >> (4 - sh) in quarter units, by the shift tables.
verts:  lda #4
        sec
        sbc sh
        tax
        clc
        adc #>SRT
        .repeat 3, i
        sta .ident(.sprintf("vsr%d", i))+2
        .endrepeat
        txa
        adc #>SLT
        .repeat 3, i
        sta .ident(.sprintf("vsl%d", i))+2
        .endrepeat
        txa
        adc #>RST-2
        .repeat 3, i
        sta .ident(.sprintf("vss%d", i))+2
        .endrepeat
        lda #$FF
        sta bx0
        sta by0
        lda #$7F
        sta bx0+1
        sta by0+1
        lda #0
        sta bx1
        sta by1
        lda #$80
        sta bx1+1
        sta by1+1
        ldx vbase
        lda nv
        sta cur
vloop:     lda VTAG,x
        cmp tag
        beq :+
        jmp vnext
:       stx tmp2
        lda VX,x
        sta cv0
        lda VY,x
        sta cv1
        lda VZ,x
        sta cv2
        jsr xform
        .repeat 3, i
        ldx .ident(.sprintf("r%d", i))
.ident(.sprintf("vsr%d", i)):
        lda SRT,x
        ldx .ident(.sprintf("r%d", i))+1
.ident(.sprintf("vsl%d", i)):
        ora SLT,x
        clc
        adc p4x+2*i
        sta cx+2*i
.ident(.sprintf("vss%d", i)):
        lda RST,x
        adc p4x+2*i+1
        sta cx+2*i+1
        .endrepeat
        lda xk                  ; exploding: farther out
        beq :+
        jsr boomv
:       jsr project
        bcc :+
        rts
:       ldx tmp2
        lda sx
        sta SXL,x
        lda sx+1
        sta SXH,x
        lda sy
        sta SYL,x
        lda sy+1
        sta SYH,x
        BMIN sx, bx0
        BMAX sx, bx1
        BMIN sy, by0
        BMAX sy, by1
        jsr scode
        ldx tmp2
        sta VCODE,x
vnext:     inx
        dec cur
        beq :+
        jmp vloop
:       clc
        rts

; an exploding object's vertex: its part c - p4 of each of cx, cy, cz
; pushed out by expand
boomv:  .repeat 3, i
        sec
        lda cx+2*i
        sbc p4x+2*i
        sta t16
        lda cx+2*i+1
        sbc p4x+2*i+1
        sta t16+1
        jsr expand
        clc
        lda t16
        adc p4x+2*i
        sta cx+2*i
        lda t16+1
        adc p4x+2*i+1
        sta cx+2*i+1
        .endrepeat
        rts

; the box in bytes and rows, clipped to the view: NB*; carry set if empty
box:    ldx obj
        lda bx1+1               ; x max < 0, x min >= VIEWPX, y max < 0, y min >= VIEWH
        bmi @e
        lda bx0+1
        bmi :+
        lda bx0
        cmp #<VIEWPX
        lda bx0+1
        sbc #>VIEWPX
        bcs @e
:       lda by1+1
        bmi @e
        lda by0+1
        bmi :+
        bne @e
        lda by0
        cmp #VIEWH
        bcs @e
:       lda bx0+1               ; column min
        bpl :+
        lda #0
        beq @c0
:       COL3 bx0, bx0+1
@c0:    sta NBC0,x
        lda bx1                 ; column max
        cmp #<VIEWPX
        lda bx1+1
        sbc #>VIEWPX
        bcc :+
        lda #VIEWW-1
        bne @c1
:       COL3 bx1, bx1+1
@c1:    sta NBC1,x
        lda by0+1               ; row min
        bpl :+
        lda #0
        beq @r0
:       lda by0
@r0:    sta NBR0,x
        lda by1+1               ; row max
        bne @rmax
        lda by1
        cmp #VIEWH
        bcc @r1
@rmax:  lda #VIEWH-1
@r1:    sta NBR1,x
        lda #1
        sta NBV,x
        clc
        rts
@e:     sec
        rts

edges:  ldy #0                  ; the edges in ELIST (marks)
@e:     cpy nel
        bne :+
        rts
:       sty eli
        ldx ELIST,y
        ldy E1,x
        lda VCODE,y
        sta c1
        lda SXL,y
        sta P1
        lda SXH,y
        sta P1+1
        lda SYL,y
        sta P1+2
        lda SYH,y
        sta P1+3
        ldy E2,x
        lda VCODE,y
        sta c2
        lda SXL,y
        sta P2
        lda SXH,y
        sta P2+1
        lda SYL,y
        sta P2+2
        lda SYH,y
        sta P2+3
        lda c1
        and c2
        bne @p                  ; both beyond the same side
        lda c1
        ora c2
        bne :+
        jsr raster
        jmp @p
:       jsr clipline
@p:     PUMPQ
        ldy eli
        iny
        bne @e

; outcode of (sx, sy): left 1, right 2, above 4, below 8
scode:  lda sx+1
        bmi @l
        lda sx
        cmp #<VIEWPX
        lda sx+1
        sbc #>VIEWPX
        lda #0
        bcc @x
        lda #2
        bne @x
@l:     lda #1
@x:     ldx sy+1
        bmi @t
        bne @b
        ldx sy
        cpx #VIEWH
        bcc @d
@b:     ora #8
        rts
@t:     ora #4
@d:     rts

; ---------------------------------------------------------------------------
; Projection: (cx, cy, cz) in quarter units -> (sx, sy); carry set when the
; point is nearer than ZNEAR or more than 4 times as far to a side as ahead.
; z, |x| and |y| >> s (z then fits a byte) by the shift tables, patched
; when s changes; then |x| * RZ(z) >> 7 and |y| * RY(z) >> 7, at once
; when the point is in front (the high byte 0), else by offset.
.macro PROD q, src              ; b2:b1 = src * A >> 7 (src < 256)
        sta .ident(.sprintf("%s1", q))+1
        sta .ident(.sprintf("%s3", q))+1
        eor #$FF
        sta .ident(.sprintf("%s2", q))+1
        sta .ident(.sprintf("%s4", q))+1
        ldy src
        sec
.ident(.sprintf("%s1", q)):
        lda SQ1L,y
.ident(.sprintf("%s2", q)):
        sbc SQ2L,y
        sta tmp
.ident(.sprintf("%s3", q)):
        lda SQ1H,y
.ident(.sprintf("%s4", q)):
        sbc SQ2H,y
        asl tmp
        rol
        sta b1
        lda #0
        rol
        sta b2
.endmacro

project:
        lda cz+1
        bmi pjrej
        bne pjok
        lda cz
        cmp #ZNEAR
        bcs pjok
pjrej:   sec
        rts
pjok:    ldx cz+1
        lda NSH,x               ; s
        cmp sft
        beq pjsame
        sta sft
        clc
        adc #>SRT
        sta pjz1+2
        sta pjx1+2
        sta pjx3+2
        sta pjy1+2
        sta pjy3+2
        adc #>SLT - >SRT
        sta pjz0+2
        sta pjx2+2
        sta pjy2+2
pjsame:
pjz0:   lda SLT,x               ; z >> s
        ldx cz
pjz1:   ora SRT,x
        sta zl
        ABS16 cx, axl
        ABS16 cy, ayl
        ldx axl                 ; |x| >> s
pjx1:   lda SRT,x
        ldx axh
pjx2:   ora SLT,x
        sta axl
pjx3:   lda SRT,x
        cmp #4
        bcc :+
        rts                     ; (carry set)
:       sta axh
        ldx ayl                 ; |y| >> s
pjy1:   lda SRT,x
        ldx ayh
pjy2:   ora SLT,x
        sta ayl
pjy3:   lda SRT,x
        cmp #4
        bcc :+
        rts                     ; (carry set)
:       sta ayh
        ldx zl
        lda RZ-128,x
        ldy axh
        bne pjxs
        PROD "pqx", axl
        jmp pjxd
pjxs:    sta rr
        lda axl
        jsr offset
pjxd:    lda cx+1
        bmi :+
        clc
        lda #<CX
        adc b1
        sta sx
        lda #>CX
        adc b2
        sta sx+1
        jmp pjy
:       sec
        lda #<CX
        sbc b1
        sta sx
        lda #>CX
        sbc b2
        sta sx+1
pjy:     ldx zl
        lda RY-128,x
        ldy ayh
        bne pjys
        PROD "pqy", ayl
        jmp pjyd
pjys:    sta rr
        lda ayl
        jsr offset
pjyd:    lda cy+1
        bmi :+
        sec
        lda #<CY
        sbc b1
        sta sy
        lda #>CY
        sbc b2
        sta sy+1
        clc
        rts
:       clc
        lda #<CY
        adc b1
        sta sy
        lda #>CY
        adc b2
        sta sy+1
        clc
        rts

; (b2:b1) = ((Y*256 + A) * rr) >> 7, Y = 0..3
offset: sty tmp
        ldy rr
        jsr umul
        lda prodh
        sta b1
        lda #0
        sta b2
        lsr tmp
        bcc :+
        lda b1
        clc
        adc rr
        sta b1
        bcc :+
        inc b2
:       lsr tmp
        bcc :+
        lda rr
        asl
        sta t16
        lda #0
        rol
        sta t16+1
        clc
        lda b1
        adc t16
        sta b1
        lda b2
        adc t16+1
        sta b2
:       asl prodl
        rol b1
        rol b2
        rts

; ---------------------------------------------------------------------------
; Lines. The points are 4 bytes in pt (x, y, 16-bit signed), X = offset.
pcode:  lda #0                  ; A = outcode of the point at pt+X
        sta tmp
        lda pt+1,x
        bmi @l
        lda pt,x
        cmp #<VIEWPX
        lda pt+1,x
        sbc #>VIEWPX
        bcc @xok
        lda #2
        sta tmp
        bne @xok
@l:     lda #1
        sta tmp
@xok:   lda pt+3,x
        bmi @t
        bne @b
        lda pt+2,x
        cmp #VIEWH
        bcc @yok
@b:     lda #8
        ora tmp
        rts
@t:     lda #4
        ora tmp
        rts
@yok:   lda tmp
        rts

; pt+Y = pt+X
pcopy:  lda pt,x
        sta pt,y
        lda pt+1,x
        sta pt+1,y
        lda pt+2,x
        sta pt+2,y
        lda pt+3,x
        sta pt+3,y
        rts

; M = the midpoint of pt+X and pt+Y
pmid:   clc
        lda pt,x
        adc pt,y
        sta PM
        lda pt+1,x
        adc pt+1,y
        cmp #$80
        ror
        sta PM+1
        ror PM
        clc
        lda pt+2,x
        adc pt+2,y
        sta PM+2
        lda pt+3,x
        adc pt+3,y
        cmp #$80
        ror
        sta PM+3
        ror PM+2
        rts

; Z set if M = pt+X
peq:    lda PM
        cmp pt,x
        bne :+
        lda PM+1
        cmp pt+1,x
        bne :+
        lda PM+2
        cmp pt+2,x
        bne :+
        lda PM+3
        cmp pt+3,x
:       rts

; P1 to P2 with outcodes c1, c2, at least one of them outside
clipline:
        lda c1                  ; a point inside: an end, or one between
        bne :+
        ldx #0
        ldy #20
        jsr pcopy
        jmp @ends
:       lda c2
        bne :+
        ldx #4
        ldy #20
        jsr pcopy
        jmp @ends
:       ldx #0
        ldy #8
        jsr pcopy
        ldx #4
        ldy #12
        jsr pcopy
@find:  ldx #8
        ldy #12
        jsr pmid
        ldx #16
        jsr pcode
        sta cm
        beq @found
        ldx #8
        jsr peq
        beq @none
        ldx #12
        jsr peq
        beq @none
        ldx #8
        jsr pcode
        and cm
        beq :+
        ldx #16                 ; A..M is outside: A = M
        ldy #8
        jsr pcopy
        jmp @find
:       ldx #16                 ; else B = M
        ldy #12
        jsr pcopy
        jmp @find
@none:  rts
@found: ldx #16
        ldy #20
        jsr pcopy
@ends:  lda c1
        beq :+
        lda #0
        jsr search
:       lda c2
        beq :+
        lda #4
        jsr search
:       jmp raster

; From I (inside) towards the point at pt+A (outside): the last point
; inside goes to pt+A.
search: sta tmp2
        ldx #20                 ; L = I (in A's slot), H = the point (in B's)
        ldy #8
        jsr pcopy
        ldx tmp2
        ldy #12
        jsr pcopy
@l:     ldx #8
        ldy #12
        jsr pmid
        ldx #8
        jsr peq
        beq @done
        ldx #12
        jsr peq
        beq @done
        ldx #16
        jsr pcode
        bne :+
        ldx #16
        ldy #8
        jsr pcopy
        jmp @l
:       ldx #16
        ldy #12
        jsr pcopy
        jmp @l
@done:  ldx #8
        ldy tmp2
        jmp pcopy

; P1 to P2, both on the screen. Bresenham, as ref.py's line().
raster: lda P2                  ; from left to right
        cmp P1
        lda P2+1
        sbc P1+1
        bcs :+
        .repeat 4, i            ; P1 <-> P2
        lda P1+i
        ldy P2+i
        sta P2+i
        sty P1+i
        .endrepeat
:       sec
        lda P2
        sbc P1
        sta dx
        lda P2+1
        sbc P1+1
        beq @short
        ldx #0                  ; longer than 255: in two halves
        ldy #4
        jsr pmid
        lda P2+3
        pha
        lda P2+2
        pha
        lda P2+1
        pha
        lda P2
        pha
        ldx #16
        ldy #4
        jsr pcopy
        jsr raster
        ldx #4                  ; P2 is the midpoint still: P1 = it
        ldy #0
        jsr pcopy
        pla
        sta P2
        pla
        sta P2+1
        pla
        sta P2+2
        pla
        sta P2+3
        jmp raster
@short: COL3 P1, P1+1            ; the column's page
        clc
        adc #BUFP
        sta ptr+1
        lda half
        sta ptr
        lda P1
        and #7
        tax
        sec
        lda P2+2
        sbc P1+2
        bcs @down
        eor #$FF
        adc #1
        sta ady
        cmp dx
        beq :+
        bcs @yup
:       jmp @xup
@down:  sta ady
        cmp dx
        beq :+
        bcs @ydown
:       jsr steep               ; x-major, rows down
        bcs @sdn
        lda XDL,x
        sta lvjmp+1
        lda XDH,x
        sta lvjmp+2
        jmp @xm
@sdn:   lda SDL,x
        sta lvjmp+1
        lda SDH,x
        sta lvjmp+2
        jmp @xs
@xup:   jsr steep
        bcs @sup
        lda XUL,x
        sta lvjmp+1
        lda XUH,x
        sta lvjmp+2
        jmp @xm
@sup:   lda SUL,x
        sta lvjmp+1
        lda SUH,x
        sta lvjmp+2
@xs:    lda dx                  ; a pixel at a time, as y-major does
        lsr
        sta err
        ldx dx
        inx
        ldy P1+2
        sec
        jmp lvjmp
@xm:    lda LMT,x
        sta lm
        ldx dx
        inx                     ; dx + 1 pixels (0 = 256)
        lda dx
        lsr
        ldy P1+2
        sec
        jmp lvjmp
@ydown: lda YDL,x
        sta lvjmp+1
        lda YDH,x
        sta lvjmp+2
        jmp @ym
@yup:   lda YUL,x
        sta lvjmp+1
        lda YUH,x
        sta lvjmp+2
@ym:    lda ady
        lsr
        sta err
        ldx ady
        inx
        ldy P1+2
        sec
lvjmp:  jmp $FFFF               ; (patched: the loop for the octant and the first bit)

steep:  lda ady                 ; carry set when 2 ady > dx: a row step every other
        asl                     ; pixel or more, where runs no longer pay
        bcs :+
        cmp dx
        beq @no
        rts
@no:    clc
:       rts

; x-major: A = err, X = pixels left, Y = row, carry set; the pixels of the
; current byte since the last flush are implicit: lm & RM[k] at a flush.
.macro XMAJ dir, name
  .repeat 8, k
.ident(.sprintf("%s%d", name, k)):
        sbc ady
        bcs :+
        jmp .ident(.sprintf("%sy%d", name, k))
:       dex
        bne :+
        jmp .ident(.sprintf("%se%d", name, k))
:
  .endrepeat
        sta err                 ; the byte is done: flush it, next column
        lda lm
        ora (ptr),y
        sta (ptr),y
        inc ptr+1
        lda #$FF
        sta lm
        lda err
        jmp .ident(.sprintf("%s%d", name, 0))
  .repeat 8, k
.ident(.sprintf("%sy%d", name, k)):     ; a row step after pixel k
        adc dx
        sta err
        lda lm
        and #($FF << (7 - k)) & $FF
        ora (ptr),y
        sta (ptr),y
        dir
    .if k = 7
        inc ptr+1
        lda #$FF
    .else
        lda #$FF >> (k + 1)
    .endif
        sta lm
        lda err
        sec
        dex
        beq :+
        jmp .ident(.sprintf("%s%d", name, (k + 1) & 7))
:       rts
.ident(.sprintf("%se%d", name, k)):     ; the last pixel is pixel k
        lda lm
        and #($FF << (7 - k)) & $FF
        ora (ptr),y
        sta (ptr),y
        rts
  .endrepeat
.endmacro

; x-major, steep: a pixel at a time; X = pixels left, Y = row, carry set
.macro XSTP dir, name
  .repeat 8, k
.ident(.sprintf("%s%d", name, k)):
        lda (ptr),y
        ora #$80 >> k
        sta (ptr),y
        lda err
        sbc ady
        bcs :+
        adc dx
        dir
        sec
:       sta err
        dex
    .if k = 7
        beq :+
        inc ptr+1
        jmp .ident(.sprintf("%s%d", name, 0))
:       rts
    .else
        bne .ident(.sprintf("%s%d", name, k + 1))
        rts
    .endif
  .endrepeat
.endmacro

; y-major: a pixel a row; X = pixels left, Y = row, carry set
.macro YMAJ dir, name
  .repeat 8, k
.ident(.sprintf("%s%d", name, k)):
        lda (ptr),y
        ora #$80 >> k
        sta (ptr),y
        dir
        lda err
        sbc dx
        bcc :+
        sta err
        dex
        bne .ident(.sprintf("%s%d", name, k))
        rts
:       adc ady
        sta err
        sec
        dex
    .if k = 7
        beq :+
        inc ptr+1
        jmp .ident(.sprintf("%s%d", name, 0))
:       rts
    .else
        bne .ident(.sprintf("%s%d", name, k + 1))
        rts
    .endif
  .endrepeat
.endmacro

        XMAJ iny, "xd"
        XMAJ dey, "xu"
        YMAJ iny, "yd"
        YMAJ dey, "yu"
        XSTP iny, "sd"
        XSTP dey, "su"

.macro VECS name
  .repeat 8, k
        .byte .lobyte(.ident(.sprintf("%s%d", name, k)))
  .endrepeat
  .repeat 8, k
        .byte .hibyte(.ident(.sprintf("%s%d", name, k)))
  .endrepeat
.endmacro
XDL:    VECS "xd"
XDH     = XDL + 8
XUL:    VECS "xu"
XUH     = XUL + 8
YDL:    VECS "yd"
YDH     = YDL + 8
YUL:    VECS "yu"
YUH     = YUL + 8
SDL:    VECS "sd"
SDH     = SDL + 8
SUL:    VECS "su"
SUH     = SUL + 8
LMT:    .byte $FF, $7F, $3F, $1F, $0F, $07, $03, $01
BITS:   .byte $80, $40, $20, $10, $08, $04, $02, $01

; ---------------------------------------------------------------------------
rnd:    lda rs+1                ; 16-bit xorshift (7, 9, 8)
        lsr
        lda rs
        ror
        eor rs+1
        sta rs+1
        ror
        eor rs
        sta rs
        eor rs+1
        sta rs+1
        rts

; one byte of the diff, for the stars: A = column, tmp2 = row
diff1:  clc                     ; (ecol2: the VDC's column)
        adc #VIEWX
        sta ecol2
        adc #BUFP - VIEWX
        sta fp+1
        sta qp+1
        lda half
        sta fp                  ; fp: the half drawn, qp: the other
        eor #$80
        sta qp
        ldy tmp2
        lda (qp),y
        bne @o
        ora (fp),y
        beq @r
        ldx tmp2
        ldy ecol2
        jmp emit
@o:     cmp (fp),y
        beq @c
        lda (fp),y
        ldx tmp2
        ldy ecol2
        jsr emit
        ldy tmp2
@c:     lda #0
        sta (qp),y
@r:     rts

stardiff:
        ldx #0
@s:     stx ri
        lda SOV,x
        beq :+
        lda SOR,x
        sta tmp2
        lda SOC,x
        jsr diff1
        ldx ri
:       lda SNV,x
        beq :+
        lda SNR,x
        sta tmp2
        lda SNC,x
        jsr diff1
        ldx ri
:       lda SNV,x
        sta SOV,x
        lda SNC,x
        sta SOC,x
        lda SNR,x
        sta SOR,x
        inx
        cpx #NSTARS
        bne @s
        rts

; ---------------------------------------------------------------------------
; The diff's rectangles: per object the old and the new box (one box when
; their union is no bigger than both), per star the old and the new byte.
addrect:                        ; A, X = columns, tmp, tmp2 = rows
        ldy rcnt
        cpy #64
        bcs :+
        sta RCC0,y
        txa
        sta RCC1,y
        lda tmp
        sta RCR0,y
        lda tmp2
        sta RCR1,y
        inc rcnt
:       rts

rects:  lda #0
        sta rcnt
        sta ri
@o:     ldx ri
        lda OBV,x
        and NBV,x
        bne @both
        lda OBV,x
        beq @newonly
        jsr oldrect
        jmp @done
@newonly:
        lda NBV,x
        bne :+
        jmp @done
:       jsr newrect
        jmp @done
@both:  ; union U; areas
        lda OBC0,x
        cmp NBC0,x
        bcc :+
        lda NBC0,x
:       sta etmp                ; U c0
        lda OBC1,x
        cmp NBC1,x
        bcs :+
        lda NBC1,x
:       sta etmp2               ; U c1
        lda OBR0,x
        cmp NBR0,x
        bcc :+
        lda NBR0,x
:       sta tmp                 ; U r0
        lda OBR1,x
        cmp NBR1,x
        bcs :+
        lda NBR1,x
:       sta tmp2                ; U r1
        ; area(U) <= area(old) + area(new)?
        sec
        lda etmp2
        sbc etmp
        clc
        adc #1
        pha
        sec
        lda tmp2
        sbc tmp
        clc
        adc #1
        tay
        pla
        jsr umul
        lda prodl
        sta qp
        lda prodh
        sta qp+1                ; area(U)
        ldx ri
        jsr areaold
        lda prodl
        sta sp1
        lda prodh
        sta sp1+1
        ldx ri
        jsr areanew
        clc
        lda prodl
        adc sp1
        sta sp1
        lda prodh
        adc sp1+1
        sta sp1+1
        lda sp1                 ; sum - U >= 0: one box
        cmp qp
        lda sp1+1
        sbc qp+1
        bcc @two
        lda etmp
        ldx etmp2
        jsr addrect
        jmp @done
@two:   ldx ri
        jsr oldrect
        ldx ri
        jsr newrect
@done:  ldx ri                  ; the new box is the old one now
        lda NBV,x
        sta OBV,x
        lda NBC0,x
        sta OBC0,x
        lda NBC1,x
        sta OBC1,x
        lda NBR0,x
        sta OBR0,x
        lda NBR1,x
        sta OBR1,x
        inc ri
        lda ri
        cmp #NOBJ
        beq :+
        jmp @o
:       jmp fixrects

oldrect:
        lda OBR0,x
        sta tmp
        lda OBR1,x
        sta tmp2
        lda OBC1,x
        pha
        lda OBC0,x
        tay
        pla
        tax
        tya
        jmp addrect
newrect:
        lda NBR0,x
        sta tmp
        lda NBR1,x
        sta tmp2
        lda NBC1,x
        pha
        lda NBC0,x
        tay
        pla
        tax
        tya
        jmp addrect

areaold:                        ; prod = (c1-c0+1) * (r1-r0+1)
        sec
        lda OBC1,x
        sbc OBC0,x
        clc
        adc #1
        pha
        sec
        lda OBR1,x
        sbc OBR0,x
        clc
        adc #1
        tay
        pla
        jmp umul
areanew:
        sec
        lda NBC1,x
        sbc NBC0,x
        clc
        adc #1
        pha
        sec
        lda NBR1,x
        sbc NBR0,x
        clc
        adc #1
        tay
        pla
        jmp umul

; ---------------------------------------------------------------------------
; The diff: every rectangle's rows through the chain of the half drawn
diff:   jsr qinit
        lda #0
        sta ri
@r:     lda ri
        cmp rcnt
        bne :+
        jmp stardiff
:       tax
        ldy RCC1,x              ; stop after column c1: an RTS over element c1+1
        iny
        lda parity
        bne @p1
        lda CH0L,y
        sta fp
        lda CH0H,y
        sta fp+1
        ldy RCC0,x
        lda CH0L,y
        sta callch+1
        lda CH0H,y
        sta callch+2
        jmp @go
@p1:    lda CH1L,y
        sta fp
        lda CH1H,y
        sta fp+1
        ldy RCC0,x
        lda CH1L,y
        sta callch+1
        lda CH1H,y
        sta callch+2
@go:    ldy #0
        lda (fp),y
        sta psave
        lda #$60
        sta (fp),y
        lda RCR1,x
        sta tmp2
        lda RCR0,x
        sta cur
@y:     ldx cur
        jsr callch
        lda cur
        and #7
        bne @np
        PUMPQ
@np:    lda cur
        cmp tmp2
        beq @end
        inc cur
        jmp @y
@end:   ldy #0
        lda psave
        sta (fp),y
        inc ri
        jmp @r

callch: jmp $FFFF               ; (patched: the rectangle's first column)

; ---------------------------------------------------------------------------
; The queue: entries of a column and a byte, in blocks of two pages (the
; columns, then the bytes). Column $FF marks a new row (the byte is the
; row), $FE ends the queue. Queue A is at $6C00-$7FFF, queue B at
; $E000-$F3FF; the last block of each is kept for the end mark: when a
; frame fills the rest, the pump sends the queue before at once and the
; frame's other bytes go straight to the VDC.
QAP     = >QA
QBP     = >QB
QALAST  = $7E
QBLAST  = $F2

qinit:  lda #$E4                ; emit as it was (see godirect)
        sta emit
        lda #erow
        sta emit+1
        lda #$D0
        sta emit+2
        ldx #QAP
        lda #QALAST
        ldy qsel
        beq :+
        ldx #QBP
        lda #QBLAST
:       stx qsc+2
        stx qfirst
        inx
        stx qsv+2
        sta qlast
        lda #0
        sta qi
        lda #$FF
        sta erow
        rts

qfirst: .byte 0
qlast:  .byte 0

; A = the byte for VDC row X, column Y (X kept)
emit:   cpx erow
        bne emark
eput:   sty ecol
        ldy qi
qsv:    sta QA+256,y
        lda ecol
qsc:    sta QA,y
        inc qi
        beq ewrap
        rts
emark:  stx erow                ; a row marker first: the VDC's row
        pha
        sty ecol2
        txa
        clc
        adc #VIEWY
        ldy #$FF
        jsr eput
        ldy ecol2
        pla
        jmp eput
ewrap:  lda qsc+2               ; the next block
        clc
        adc #2
        sta qsc+2
        adc #1
        sta qsv+2
        cmp qlast
        bcs godirect
        rts

; The queue is full: the one before goes out now, and so does the rest of
; this frame, a byte at a time (emit becomes edirect)
godirect:
        txa
        pha
        jsr flush
        lda #$4C
        sta emit
        lda #<edirect
        sta emit+1
        lda #>edirect
        sta emit+2
        lda #1
        sta qover
        pla
        tax
        rts

edirect:
        sta etmp
        stx erow
        txa                     ; the VDC's row
        clc
        adc #VIEWY
        tax
        tya
        clc
        adc VROWL,x
        pha
        lda VROWH,x
        adc #0
        ldx #18
        jsr vdcw
        pla
        ldx #19
        jsr vdcw
        lda etmp
        ldx #31
        jsr vdcw
        ldx erow
        lda #$FF                ; the pump must set the address again
        sta pnext
        sta pch
        rts

endq:   ldy #$FE                ; the end mark (always fits: the last block)
        lda #0
        jsr eput
        lda qsc+2               ; entries in it, for the HUD
        sec
        sbc qfirst
        lsr
        sta qbytes+1
        lda qi
        sta qbytes
        clc
        adc SUMS+12
        sta SUMS+12
        lda qbytes+1
        adc SUMS+13
        sta SUMS+13
        bcc :+
        inc SUMS+14
:       rts

; The queue just filled goes to the pump, when it has sent the one before
handover:
        lda #3
        jsr setphase
:       lda pact
        beq :+
        jsr pump
        jmp :-
:       ldx qfirst
        stx prc+2
        inx
        stx prv+2
        stx prv2+2
        lda #0
        sta pi
        lda #$FF
        sta pnext
        sta pch
        lda #1
        sta pact
        lda qsel
        eor #1
        sta qsel
        lda #0
        jmp setphase

flush:  lda mode                ; all of it now, whatever the VDC is drawing
        pha
        lda #0
        sta mode
:       lda pact
        beq :+
        jsr pump
        jmp :-
:       pla
        sta mode
        rts

; Sends entries while the VDC is in its vertical blank (or always, in WAIT
; mode), looking at the blank every 8 entries.
pump:   lda pact
        bne :+
        rts
:       lda mode
        beq :+
        lda VDC_A
        and #$20
        bne :+
        rts
:       lda phase
        pha
        lda #2
        jsr setphase
        ldx #31
        stx VDC_A
        ldy pi
pue:
prc:    lda QA,y                ; the column
        cmp #$FE
        bcs pumark
        cmp pnext
        bne puaddr
pudata:
prv:    lda QA+256,y
:       bit VDC_A
        bpl :-
        sta VDC_D
        inc pnext
        inc pcl
        bne punext
        inc pch
punext:  iny
        beq puwrap
        tya
        and #7
        bne pue
        lda mode
        beq pue
        lda VDC_A
        and #$20
        bne pue
        sty pi
        jmp puout
puwrap:  inc prc+2
        inc prc+2
        inc prv+2
        inc prv+2
        inc prv2+2
        inc prv2+2
        jmp pue
puaddr:  sta pnext               ; VDC address = row + column
        clc
        adc pbl
        sta tmp3
        lda pbh
        adc #0
        cmp pch
        beq pulo
        sta pch
        ldx #18
        stx VDC_A
:       bit VDC_A
        bpl :-
        sta VDC_D
pulo:    lda tmp3
        sta pcl
        ldx #19
        stx VDC_A
:       bit VDC_A
        bpl :-
        sta VDC_D
        ldx #31
        stx VDC_A
        jmp pudata
pumark:  bne purow                ; $FE: the end
        lda #0
        sta pact
        jmp puout
purow:
prv2:   lda QA+256,y            ; $FF: a new row
        tax
        lda VROWL,x
        sta pbl
        lda VROWH,x
        sta pbh
        lda #$FF
        sta pnext
        jmp punext
puout:   pla
        jmp setphase

; ---------------------------------------------------------------------------
; Time: CIA 2 timer A counts down a tick a microsecond. setphase adds the
; ticks since the last call to the phase in progress, then starts phase A
; (0 draw, 1 diff, 2 send, 3 wait).
gettime:
        lda $DD05
        sta t16+1
        lda $DD04
        ldx $DD05
        cpx t16+1
        beq :+
        stx t16+1
        lda $DD04
:       sta t16
        rts

setphase:
        pha
        lda t16
        pha
        lda t16+1
        pha
        jsr gettime
        sec
        lda tlast
        sbc t16
        sta etmp2
        lda tlast+1
        sbc t16+1
        tay
        lda t16
        sta tlast
        lda t16+1
        sta tlast+1
        lda phase
        asl
        clc
        adc phase
        tax                     ; 3 bytes a phase
        clc
        lda etmp2
        adc SUMS,x
        sta SUMS,x
        tya
        adc SUMS+1,x
        sta SUMS+1,x
        bcc :+
        inc SUMS+2,x
:       pla
        sta t16+1
        pla
        sta t16
        pla
        sta phase
        rts

; once a second: the frames counted, the averages; then the HUD's two
; lines of numbers, one a frame
clock:  inc fcount
        lda $DC09
        cmp lastsec
        beq @hud
        sta lastsec
        lda fcount
        sta FPS
        ldx #0                  ; SUMS / frames
@a:     stx ri
        txa
        asl
        clc
        adc ri
        tay
        lda SUMS,y
        sta t16
        lda SUMS+1,y
        sta t16+1
        lda SUMS+2,y
        sta tmp
        lda #0
        sta SUMS,y
        sta SUMS+1,y
        sta SUMS+2,y
        jsr div24
        lda ri
        asl
        tax
        lda t16
        sta AVG,x
        lda t16+1
        sta AVG+1,x
        ldx ri
        inx
        cpx #5
        bne @a
        lda #0
        sta fcount
        lda hudon
        ora #3
        sta hudon
@hud:   lda hudon
        lsr
        bcc :+
        lda hudon
        and #$FE
        sta hudon
        jmp hud2
:       lsr
        bcc :+
        lda hudon
        and #$FD
        sta hudon
        jmp hud3
:       rts

; (tmp:t16) / fcount -> t16 (clamped at 65535)
div24:  lda #0
        sta etmp
        ldx #24
@l:     asl t16
        rol t16+1
        rol tmp
        rol etmp
        bcs @sub
        lda etmp
        cmp fcount
        bcc @nx
@sub:   lda etmp
        sbc fcount
        sta etmp
        inc t16
@nx:    dex
        bne @l
        lda tmp
        beq :+
        lda #$FF
        sta t16
        sta t16+1
:       rts

; ---------------------------------------------------------------------------
; The panel round the view: drawn once from DECOR (decor), then its fields
; and bars through the queue, a character or a byte only when it changed.
; Rows go to emit less VIEWY (the queue's row markers add it back).

FROWB   = QB                    ; a row of the panel being unpacked (init only)

; the panel to the VDC, all 16000 bytes (gen.py's pack: $FF the row above
; again, $01-$7F zeros, $80-$FE that many minus $7F bytes)
decor:  lda #<DECOR
        sta ptr
        lda #>DECOR
        sta ptr+1
        ldx #18
        lda #0
        jsr vdcw
        ldx #19
        jsr vdcw
        lda #200
        sta etmp2
dcrow:  jsr dnext
        cmp #$FF
        beq dcsend
        ldy #0
dctok:  cmp #$80
        bcs dclit
        tax
        lda #0
:       sta FROWB,y
        iny
        dex
        bne :-
        beq dcmore
dclit:  sec
        sbc #$7F
        tax
:       sty etmp
        jsr dnext
        ldy etmp
        sta FROWB,y
        iny
        dex
        bne :-
dcmore: cpy #80
        bcs dcsend
        sty etmp
        jsr dnext
        ldy etmp
        jmp dctok
dcsend: ldx #31
        stx VDC_A
        ldy #0
:       lda FROWB,y
dcw:    bit VDC_A
        bpl dcw
        sta VDC_D
        iny
        cpy #80
        bne :-
        dec etmp2
        bne dcrow
        rts

dnext:  ldy #0                  ; A = the next packed byte
        lda (ptr),y
        inc ptr
        bne :+
        inc ptr+1
:       rts

; field X: the characters of its text (FT) that differ from what it shows
; (FS), drawn, a row of the font at a time
fdraw:  lda FLDO,x
        sta fo
        lda FLDW,x
        sta hf1
        lda FLDC,x
        sta hf0
        lda FLDR,x
        sta hrow
        lda #0
        sta ri
fdr:    lda ri                  ; fp = the font's row ri
        lsr
        lsr
        clc
        adc #>FONTP
        sta fp+1
        lda ri
        and #3
        lsr
        ror
        ror
        sta fp
        ldx #0
fdc:    stx hcol
        txa
        clc
        adc fo
        tay
        lda FT,y
        cmp FS,y
        beq fdsk
        tay
        lda (fp),y
        pha
        clc
        lda hrow
        adc ri
        tax
        lda hcol
        clc
        adc hf0
        tay
        pla
        jsr emit
fdsk:   ldx hcol
        inx
        cpx hf1
        bne fdc
        inc ri
        lda ri
        cmp #8
        bne fdr
        ldy fo                  ; it shows them now
        ldx hf1
:       lda FT,y
        sta FS,y
        iny
        dex
        bne :-
        rts

; bar X to A pixels: the bytes between its old length and the new one, its
; 4 rows
bar:    cmp BARV,x
        bne :+
        rts
:       sta bnew
        stx bk
        bcc @dn                 ; shorter: from the new end to the old
        lda BARV,x
        jsr div8
        sta bc0
        lda bnew
        jmp @hi
@dn:    lda bnew
        jsr div8
        sta bc0
        lda BARV,x
@hi:    sec
        sbc #1
        jsr div8
        sta bc1
        lda bnew
        sta BARV,x
        lda #0
        sta ri
@r:     ldy bc0
@c:     sty bcol
        tya                     ; the byte: bnew - 8 * column, 0..8 pixels
        asl
        asl
        asl
        sta etmp
        lda bnew
        sec
        sbc etmp
        bcs :+
        lda #0
:       cmp #9
        bcc :+
        lda #8
:       tay
        lda BARB,y
        pha
        ldx bk
        lda BARR,x
        clc
        adc ri
        sta etmp
        lda BARC,x
        clc
        adc bcol
        tay
        ldx etmp
        pla
        jsr emit
        ldy bcol
        cpy bc1
        beq :+
        iny
        bne @c
:       inc ri
        lda ri
        cmp #4
        bne @r
        rts

div8:   lsr
        lsr
        lsr
        rts

put3a:  sta num                 ; A as 3 digits at FT+X
        lda #0
        sta num+1
        jmp put3

; the ship's fields and bars
hud2:   lda speed
        ldx #FO_SPEED
        jsr put3a
        lda energy
        ldx #FO_ENERGY
        jsr put3a
        lda kills
        sta num
        lda kills+1
        sta num+1
        ldx #FO_KILLS
        jsr put3
        ldx #14                 ; the state: wrecked, paused, or nothing
        lda paused
        beq :+
        ldx #7
:       lda dead
        beq :+
        ldx #0
:       ldy #0
:       lda STATT,x
        sta FT+FO_STATUS,y
        inx
        iny
        cpy #7
        bne :-
        ldx #F_SPEED
:       txa
        pha
        jsr fdraw
        pla
        tax
        inx
        cpx #F_STATUS+1
        bne :-
        lda speed
        asl
        asl
        ldx #B_SPEEDBAR
        jsr bar
        lda energy
        ldx #B_ENERGYBAR
        jmp bar

; the system's fields: frames a second, the time a frame by phase, the
; queue's entries a frame, the settings, the queue overflowing
hud3:   lda FPS
        ldx #FO_FPS
        jsr put3a
        ldy #0
:       lda AVG,y
        sta num
        lda AVG+1,y
        sta num+1
        sty ri
        lda TIMEFO,y
        tax
        jsr put5
        ldy ri
        iny
        iny
        cpy #10
        bne :-
        ldx #0
        lda mode
        beq :+
        ldx #5
:       ldy #0
:       lda MODES,x
        sta FT+FO_MODE,y
        inx
        iny
        cpy #5
        bne :-
        ldx #0
        lda cull
        beq :+
        ldx #3
:       ldy #0
:       lda ONOFF,x
        sta FT+FO_CULL,y
        inx
        iny
        cpy #3
        bne :-
        ldx #4
        lda qover
        beq :+
        ldx #0
:       ldy #0
:       lda OVERT,x
        sta FT+FO_FULL,y
        inx
        iny
        cpy #4
        bne :-
        lda #0
        sta qover
        ldx #F_FPS
:       txa
        pha
        jsr fdraw
        pla
        tax
        inx
        cpx #NFIELDS
        bne :-
        rts

TIMEFO: .byte FO_DRAW, 0, FO_DIFF, 0, FO_SEND, 0, FO_WAIT, 0, FO_BYTES

; num as 5 digits at FT+X (spaces before the first); put3: the last 3
put5:   ldy #0
putn:   lda #0
        sta etmp                ; a digit other than 0 seen
@d:     lda #0
        sta etmp2
@s:     sec
        lda num
        sbc P10L,y
        sta tmp
        lda num+1
        sbc P10H,y
        bcc @x
        sta num+1
        lda tmp
        sta num
        inc etmp2
        bne @s
@x:     lda etmp2
        ora etmp
        bne @nz
        cpy #4
        beq @nz
        lda #$20
        bne @put
@nz:    lda #1
        sta etmp
        lda etmp2
        ora #$30
@put:   sta FT,x
        inx
        iny
        cpy #5
        bne @d
        rts
put3:   ldy #2
        jmp putn

P10L:   .byte <10000, <1000, <100, <10, <1
P10H:   .byte >10000, >1000, >100, >10, >1

MODES:  .byte "WAIT BLANK"
ONOFF:  .byte "OFFON "
STATT:  .byte "WRECKEDPAUSED        "
OVERT:  .byte "FULL    "

; ---------------------------------------------------------------------------
; Keys, by the CIA's matrix, or a frame's worth from KINJ when it is not 0.
; Bits: 0 F1, 1 F3, 2 A, 3 Z, 7 SPACE (4-6 none). And joystick 2.
KEYCOL: .byte $FE, $FE, $FD, $FD, $FF, $FF, $FF, $7F
KEYROW: .byte $10, $20, $04, $10, $01, $01, $01, $10

keys:   lda #$FF
        sta $DC00
        lda $DC00
        eor #$FF
        and #$1F
        sta joy
        lda KINJ
        beq @scan
        ldx #0
        stx KINJ
        jmp @have
@scan:  lda #0
        sta etmp
        ldx #7
@k:     lda KEYCOL,x
        sta $DC00
        lda $DC01
        and KEYROW,x
        cmp #1                  ; carry set: not pressed
        rol etmp
        dex
        bpl @k
        lda #$FF
        sta $DC00
        lda etmp
        eor #$FF                ; 1 = pressed
@have:  tax
        eor keyold
        stx keyold
        stx etmp
        and etmp                ; pressed now, not a frame ago
        bne :+
        rts
:       sta etmp
        lda #3
        sta hudon
        lda etmp
        and #$01
        beq :+
        lda mode
        eor #1
        sta mode
:       lda etmp
        and #$02
        beq :+
        lda cull
        eor #1
        sta cull
:       lda etmp
        and #$80
        beq :+
        lda paused
        eor #1
        sta paused
:       rts

; ---------------------------------------------------------------------------
; The diff's chains, one for each half drawn. Element c compares column c
; of the two halves at row X:
;   old 0, new 0 (most bytes): 13 cycles, on to c+1;
;   old 0, new x: the VDC gets x;
;   old x: the VDC gets new if it differs; old is cleared either way.
; A rectangle's columns run from its first element to an RTS written over
; the element after its last.
        .segment "CHAIN"
.macro CHAIN p
  .repeat VIEWW, c
.ident(.sprintf("ch%d_%d", p, c)):
        lda BUFP * 256 + c * 256 + (1 - p) * 128, x
        bne :+
        ora BUFP * 256 + c * 256 + p * 128, x
        beq .ident(.sprintf("ch%d_%d", p, c + 1))
        ldy #c + VIEWX
        jsr emit
        jmp .ident(.sprintf("ch%d_%d", p, c + 1))
:       cmp BUFP * 256 + c * 256 + p * 128, x
        beq :+
        lda BUFP * 256 + c * 256 + p * 128, x
        ldy #c + VIEWX
        jsr emit
:       lda #0
        sta BUFP * 256 + c * 256 + (1 - p) * 128, x
  .endrepeat
.ident(.sprintf("ch%d_%d", p, VIEWW)):
        rts
.endmacro

        CHAIN 0
        CHAIN 1

CH0L:
  .repeat VIEWW + 1, c
        .byte .lobyte(.ident(.sprintf("ch0_%d", c)))
  .endrepeat
CH0H:
  .repeat VIEWW + 1, c
        .byte .hibyte(.ident(.sprintf("ch0_%d", c)))
  .endrepeat
CH1L:
  .repeat VIEWW + 1, c
        .byte .lobyte(.ident(.sprintf("ch1_%d", c)))
  .endrepeat
CH1H:
  .repeat VIEWW + 1, c
        .byte .hibyte(.ident(.sprintf("ch1_%d", c)))
  .endrepeat

        .include "flight.s"
.ifdef C64
        .assert * <= $6C00, error, "the flight's code runs into the first queue"
.endif
        .include "tables.s"
.ifndef C64
        .assert * <= $6C00, error, "the tables run into the first queue"
.endif
        .include "decor.s"
