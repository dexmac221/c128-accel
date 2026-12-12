; SKBENCH - a bus test for a Sidekick64 (or any EasyFlash) on a C128.
;
; An EasyFlash cartridge: the C128 starts in C64 mode. The program asks:
; - Does the cartridge answer the CPU's reads at 2 MHz ($D030)? Its 64 KB
;   of ROML ($8000-$9FFF, banks 0-7) hold a known pattern, read back at
;   1 and 2 MHz; its 256 bytes of RAM at $DF00 (I/O2) are written and read
;   at both speeds.
; - Which addresses does the C128 slow down at 2 MHz? 1024 reads of RAM,
;   ROML, I/O1, I/O2, the VDC, VIC, CIA and SID, timed with CIA 2's timer
;   (ticks of the 1 MHz clock): an I/O access stretched to 1 MHz shows as
;   extra cycles.
; - How fast do bytes go to the VDC from RAM, from ROML and from I/O2 (the
;   loop a "+ Pi" STARWAKE would run), the CPU waiting for the VDC's ready
;   bit as it must; and do they arrive (read back from the VDC)?
; The results are shown on the 40-column screen and copied to the 80-column
; one. ROML byte (bank b, page p, y) = T[y] ^ (p + 32 b); T is in table.inc
; (mkcrt.py).

        .include "table.inc"

CHROUT  = $FFD2
GETIN   = $FFE4
EFBANK  = $DE00
EFCTRL  = $DE02
TA_LO   = $DD04                 ; CIA 2 timer A
TA_HI   = $DD05
TA_CR   = $DD0E
VDC_A   = $D600
VDC_D   = $D601
SPEED   = $D030                 ; bit 0: 2 MHz (a C128's VIC-IIe; ignored on a C64)
BUF     = $4000                 ; 4 KB: the RAM source, the font on its way
NBANK   = 8                     ; ROML banks with the pattern
NADR    = 8                     ; addresses timed

        .segment "ZEROPAGE"
ptr:    .res 2
ptr2:   .res 2
num:    .res 3
tot:    .res 3
errs:   .res 3
res:    .res 2
tmp:    .res 1
tmp2:   .res 1
width:  .res 1
kk:     .res 1
kbase:  .res 1
page:   .res 1
bank:   .res 1
pass:   .res 1
spd:    .res 1
kind:   .res 1
cnt:    .res 1
idx:    .res 1
sx:     .res 1
sy:     .res 1

        .segment "BSS"
c128:   .res 1                  ; 1 on a C128 (2 MHz and the VDC)
pal:    .res 1
vdcver: .res 1
DIG:    .res 8
RT1L:   .res NADR               ; ticks for 1024 reads, at 1 and 2 MHz
RT1H:   .res NADR
RT2L:   .res NADR
RT2H:   .res NADR
RE1:    .res 3                  ; ROML errors at 1 and 2 MHz
RE2:    .res 3
fehave: .res 1                  ; the first ROML error
fespd:  .res 1
febank: .res 1
feaddr: .res 2
fegot:  .res 1
fewant: .res 1
IOE:    .res 8                  ; I/O2 errors: W1R1, W1R2, W2R2, W2R1
STT:    .res 12                 ; to the VDC: ticks (3 bytes) ...
VE:     .res 8                  ; ... and errors read back, for 4 runs

        .segment "CODE"
start:  lda #0
        sta $D020
        sta $D021
        lda #1
        sta $0286
        lda SPEED               ; a C128 (C64 mode): $FC or $FD; a C64: $FF
        cmp #$FF
        lda #0
        bcs :+
        lda #1
:       sta c128
        lda $02A6               ; the KERNAL's PAL flag
        sta pal
        lda c128
        beq run
        lda VDC_A
        and #7
        sta vdcver
        jsr vdcsetup
        jsr vdcfont

run:    lda #147
        jsr CHROUT
        jsr print
        .byte "SKBENCH: TESTING, ABOUT 15 SECONDS...", 0
        sei
        lda #11
        sta $D020
        jsr blank
        jsr timing
        jsr roml
        jsr io2
        lda c128
        beq :+
        jsr tovdc
:       lda #0
        sta $D020
        lda $D011
        ora #$10
        sta $D011
        cli
        jsr report
        lda c128
        beq :+
        jsr scrvdc
:       jsr GETIN
        cmp #' '
        bne :-
        jmp run

; ---------------------------------------------------------------------------
; Read timing: 1024 reads of each address at 1 and 2 MHz

ADRL:   .byte <rbyte, $00, $00, $00, $00, $20, $02, $1B
ADRH:   .byte >rbyte, $80, $DE, $DF, $D6, $D0, $DC, $D4

.proc timing
        ldx #0
ad:     stx idx
        lda ADRL,x
        sta r1+1
        sta r2+1
        sta r3+1
        sta r4+1
        lda ADRH,x
        sta r1+2
        sta r2+2
        sta r3+2
        sta r4+2
        lda #0
        jsr tread
        ldx idx
        lda res
        sta RT1L,x
        lda res+1
        sta RT1H,x
        lda #1
        jsr tread
        ldx idx
        lda res
        sta RT2L,x
        lda res+1
        sta RT2H,x
        inx
        cpx #NADR
        bne ad
        rts

tread:  sta SPEED
        lda #$FF
        sta TA_LO
        sta TA_HI
        lda #$11                ; load and start, continuous, 1 MHz ticks
        sta TA_CR
        ldx #0
r1:     lda $FFFF
r2:     lda $FFFF
r3:     lda $FFFF
r4:     lda $FFFF
        dex
        bne r1
        lda #0
        sta TA_CR
        sta SPEED
        sec
        lda #$FF
        sbc TA_LO
        sta res
        lda #$FF
        sbc TA_HI
        sta res+1
        rts
.endproc

rbyte:  .byte 0

; ---------------------------------------------------------------------------
; ROML: the pattern read back, 2 passes at 1 MHz, 8 at 2 MHz

.proc roml
        lda #0
        sta fehave
        lda #0
        ldx #2
        jsr check
        ldx #2
:       lda errs,x
        sta RE1,x
        dex
        bpl :-
        lda #1
        ldx #8
        jsr check
        ldx #2
:       lda errs,x
        sta RE2,x
        dex
        bpl :-
        rts

check:  sta spd                 ; A = speed, X = passes
        stx pass
        lda #0
        sta errs
        sta errs+1
        sta errs+2
        lda spd
        sta SPEED
p:      lda #0
        sta bank
b:      lda bank
        sta EFBANK
        asl
        asl
        asl
        asl
        asl
        sta kbase
        lda #0
        sta page
g:      lda page
        clc
        adc kbase
        sta kk
        lda page
        ora #$80
        sta rc+2
        ldy #0
rc:     lda $8000,y
        tax
        eor T,y
        cmp kk
        bne bad
ok:     iny
        bne rc
        inc page
        lda page
        cmp #32
        bne g
        inc bank
        lda bank
        cmp #NBANK
        bne b
        dec pass
        bne p
        lda #0
        sta SPEED
        sta EFBANK
        rts
bad:    lda fehave
        bne count
        inc fehave
        stx fegot
        lda T,y
        eor kk
        sta fewant
        lda bank
        sta febank
        sty feaddr
        lda rc+2
        sta feaddr+1
        lda spd
        sta fespd
count:  inc errs
        bne ok
        inc errs+1
        bne ok
        inc errs+2
        jmp ok
.endproc

; ---------------------------------------------------------------------------
; I/O2: the EasyFlash's 256 bytes of RAM at $DF00, written and read at
; both speeds

.proc io2
        lda #$5A
        ldx #0
        jsr io2w
        lda #$5A
        ldx #0
        ldy #16
        jsr io2r
        stx IOE
        sta IOE+1
        lda #$5A
        ldx #1
        ldy #64
        jsr io2r
        stx IOE+2
        sta IOE+3
        lda #$A5
        ldx #1
        jsr io2w
        lda #$A5
        ldx #1
        ldy #64
        jsr io2r
        stx IOE+4
        sta IOE+5
        lda #$A5
        ldx #0
        ldy #16
        jsr io2r
        stx IOE+6
        sta IOE+7
        rts
.endproc

.proc io2w                      ; $DF00 = T ^ A, at speed X
        stx SPEED
        sta kk
        ldy #0
l:      lda T,y
        eor kk
        sta $DF00,y
        iny
        bne l
        lda #0
        sta SPEED
        rts
.endproc

.proc io2r                      ; $DF00 read Y times at speed X, against T ^ A:
        stx SPEED               ; errors in X (low), A (high)
        sta kk
        sty pass
        lda #0
        sta errs
        sta errs+1
p:      ldy #0
l:      lda $DF00,y
        eor T,y
        cmp kk
        beq ok
        inc errs
        bne ok
        inc errs+1
ok:     iny
        bne l
        dec pass
        bne p
        lda #0
        sta SPEED
        ldx errs
        lda errs+1
        rts
.endproc

; ---------------------------------------------------------------------------
; To the VDC: 16 KB (4 times its $1000-$1FFF) from RAM at 1 and 2 MHz, from
; ROML and from I/O2 at 2 MHz; then read back

.proc tovdc
        lda #0                  ; the RAM source: ROML bank 0, pages 0-15
        sta EFBANK
        sta ptr
        sta ptr2
        lda #$80
        sta ptr+1
        lda #>BUF
        sta ptr2+1
        ldx #16
        ldy #0
:       lda (ptr),y
        sta (ptr2),y
        iny
        bne :-
        inc ptr+1
        inc ptr2+1
        dex
        bne :-
        lda #0
        sta idx
        lda #0                  ; RAM, 1 MHz
        ldx #0
        jsr one
        lda #1                  ; RAM, 2 MHz
        ldx #0
        jsr one
        lda #1                  ; ROML, 2 MHz
        ldx #1
        jsr one
        lda #0                  ; I/O2 = T, then I/O2 at 2 MHz
        ldx #0
        jsr io2w
        lda #1
        ldx #2
        jmp one

one:    pha                     ; a run: clear, send, keep the ticks, check
        txa
        pha
        jsr vclear
        pla
        tax
        pla
        jsr stream
        lda idx
        asl
        adc idx
        tax
        lda tot
        sta STT,x
        lda tot+1
        sta STT+1,x
        lda tot+2
        sta STT+2,x
        ldx #1                  ; RAM and ROML: page p is T ^ p; I/O2: T
        lda kind
        cmp #2
        bne :+
        dex
:       jsr vcheck
        lda idx
        asl
        tax
        lda errs
        sta VE,x
        lda errs+1
        sta VE+1,x
        inc idx
        rts
.endproc

SRCH:   .byte >BUF, $80, $DF

.proc stream                    ; A = speed, X = source (0 RAM, 1 ROML, 2 I/O2)
        sta spd
        stx kind
        lda #0
        sta tot
        sta tot+1
        sta tot+2
        lda #4
        sta pass
p:      lda #$10
        ldx #18
        jsr vdcw
        lda #$00
        ldx #19
        jsr vdcw
        lda #0
        sta page
c:      ldx #31                 ; 1 KB, timed
        stx VDC_A
        lda spd
        sta SPEED
        lda #$FF
        sta TA_LO
        sta TA_HI
        lda #$11
        sta TA_CR
        lda #4
        sta cnt
pg:     ldx kind
        lda SRCH,x
        cpx #2
        beq io
        clc
        adc page
io:     sta sc+2
        ldy #0
sc:     lda $FF00,y             ; the loop: 19 cycles a byte if nothing waits
w:      bit VDC_A
        bpl w
        sta VDC_D
        iny
        bne sc
        inc page
        dec cnt
        bne pg
        lda #0
        sta TA_CR
        sta SPEED
        sec
        lda #$FF
        sbc TA_LO
        sta res
        lda #$FF
        sbc TA_HI
        sta res+1
        clc
        lda tot
        adc res
        sta tot
        lda tot+1
        adc res+1
        sta tot+1
        lda tot+2
        adc #0
        sta tot+2
        lda page
        cmp #16
        beq :+
        jmp c
:       dec pass
        beq :+
        jmp p
:       rts
.endproc

.proc vclear                    ; VDC $1000-$1FFF = 0
        lda #$10
        ldx #18
        jsr vdcw
        lda #$00
        ldx #19
        jsr vdcw
        ldx #31
        stx VDC_A
        ldx #16
        ldy #0
        lda #0
:       bit VDC_A
        bpl :-
        sta VDC_D
        iny
        bne :-
        dex
        bne :-
        rts
.endproc

.proc vcheck                    ; VDC $1000-$1FFF against T ^ (X ? page : 0)
        stx kind
        lda #$10
        ldx #18
        jsr vdcw
        lda #$00
        ldx #19
        jsr vdcw
        ldx #31
        stx VDC_A
        lda #0
        sta errs
        sta errs+1
        sta page
p:      lda kind
        beq :+
        lda page
:       sta kk
        ldy #0
l:      bit VDC_A
        bpl l
        lda VDC_D
        eor T,y
        cmp kk
        beq ok
        inc errs
        bne ok
        inc errs+1
ok:     iny
        bne l
        inc page
        lda page
        cmp #16
        bne p
        rts
.endproc

; ---------------------------------------------------------------------------
; The report

NAMES:  .byte "RAM       ROML 8000 IO1  DE00 IO2  DF00 "
        .byte "VDC  D600 VIC  D020 CIA  DC02 SID  D41B "
SNAMES: .byte "RAM  1MHZ RAM  2MHZ ROML 2MHZ IO2  2MHZ "

.proc report
        lda #147
        jsr CHROUT
        jsr print
        .byte "SKBENCH 1: SIDEKICK64 / C128 BUS TEST", 13, 0
        lda c128
        bne :+
        jsr print
        .byte "NOT A C128: NO 2 MHZ, NO VDC", 13, 0
        jmp rd
:       jsr print
        .byte "C128 IN C64 MODE  ", 0
        lda pal
        beq :+
        jsr print
        .byte "PAL", 0
        jmp :++
:       jsr print
        .byte "NTSC", 0
:       jsr print
        .byte "  VDC VERSION ", 0
        lda vdcver
        jsr pdig
        lda #13
        jsr out
rd:     jsr print
        .byte 13, "READS: TIMER TICKS FOR 1024", 13
        .byte "             1MHZ   2MHZ  +CYC", 13, 0
        ldx #0
rl:     stx idx
        txa                     ; the name: 10 characters
        asl
        sta tmp
        asl
        asl
        adc tmp
        tax
        ldy #10
:       lda NAMES,x
        jsr out
        inx
        dey
        bne :-
        ldx idx
        lda RT1L,x
        sta num
        lda RT1H,x
        sta num+1
        lda #0
        sta num+2
        lda #7
        jsr pdec
        ldx idx
        lda RT2L,x
        sta num
        lda RT2H,x
        sta num+1
        lda #0
        sta num+2
        lda #7
        jsr pdec
        ldx idx                 ; + 2 MHz cycles a read over RAM's: (t - t0) * 5 >> 8
        sec
        lda RT2L,x
        sbc RT2L
        sta num
        lda RT2H,x
        sbc RT2H
        sta num+1
        bcs :+
        lda #0
        sta num
        sta num+1
:       lda #0
        sta num+2
        jsr mul5
        lda num+1
        sta num
        lda num+2
        sta num+1
        lda #0
        sta num+2
        lda #6
        jsr pten
        lda #13
        jsr out
        ldx idx
        inx
        cpx #NADR
        beq :+
        jmp rl
:       lda #13
        jsr out
        jsr print
        .byte "ROML 1MHZ  131072 BYTES ", 0
        ldx #2
:       lda RE1,x
        sta num,x
        dex
        bpl :-
        lda #6
        jsr pdec
        jsr print
        .byte " ERRORS", 13, "ROML 2MHZ  524288 BYTES ", 0
        ldx #2
:       lda RE2,x
        sta num,x
        dex
        bpl :-
        lda #6
        jsr pdec
        jsr print
        .byte " ERRORS", 13, 0
        lda fehave
        beq nofe
        jsr print
        .byte "FIRST: ", 0
        lda fespd
        clc
        adc #1
        jsr pdig
        jsr print
        .byte "MHZ BANK ", 0
        lda febank
        jsr pdig
        jsr print
        .byte " $", 0
        lda feaddr+1
        jsr phex
        lda feaddr
        jsr phex
        jsr print
        .byte " GOT ", 0
        lda fegot
        jsr phex
        jsr print
        .byte " WANT ", 0
        lda fewant
        jsr phex
nofe:   jsr print
        .byte 13, "IO2 ERR  W1R1  W1R2  W2R2  W2R1", 13, "        ", 0
        ldx #0
:       stx idx
        lda IOE,x
        sta num
        lda IOE+1,x
        sta num+1
        lda #0
        sta num+2
        lda #6
        jsr pdec
        ldx idx
        inx
        inx
        cpx #8
        bne :-
        lda #13
        jsr out
        lda c128
        bne vd
        jsr print
        .byte "TO VDC: NO VDC", 13, 0
        jmp sp
vd:     jsr print
        .byte "TO VDC        TICKS US/BYTE    ERR", 13, 0
        ldx #0
sl:     stx idx
        txa
        asl
        sta tmp
        asl
        asl
        adc tmp
        tax
        ldy #10
:       lda SNAMES,x
        jsr out
        inx
        dey
        bne :-
        lda idx                 ; the ticks
        asl
        adc idx
        tax
        lda STT,x
        sta num
        lda STT+1,x
        sta num+1
        lda STT+2,x
        sta num+2
        lda #9
        jsr pdec
        lda idx                 ; microseconds a byte, tenths: ticks * 5 >> 13
        asl
        adc idx
        tax
        lda STT,x
        sta num
        lda STT+1,x
        sta num+1
        lda STT+2,x
        sta num+2
        jsr mul5
        lda num+1               ; >> 8
        sta num
        lda num+2
        sta num+1
        lda #0
        sta num+2
        ldx #5                  ; >> 5
:       lsr num+1
        ror num
        dex
        bne :-
        lda #8
        jsr pten
        lda idx
        asl
        tax
        lda VE,x
        sta num
        lda VE+1,x
        sta num+1
        lda #0
        sta num+2
        lda #7
        jsr pdec
        lda #13
        jsr out
        ldx idx
        inx
        cpx #4
        beq sp
        jmp sl
sp:     jsr print
        .byte "SPACE: AGAIN", 0
        rts
.endproc

; num (24-bit) *= 5
.proc mul5
        lda num
        sta tot
        lda num+1
        sta tot+1
        lda num+2
        sta tot+2
        asl num
        rol num+1
        rol num+2
        asl num
        rol num+1
        rol num+2
        clc
        lda num
        adc tot
        sta num
        lda num+1
        adc tot+1
        sta num+1
        lda num+2
        adc tot+2
        sta num+2
        rts
.endproc

; ---------------------------------------------------------------------------
; Printing

out:    stx sx                  ; CHROUT, X and Y kept
        sty sy
        jsr CHROUT
        ldx sx
        ldy sy
        rts

print:  pla                     ; the zero-ended text after the jsr
        sta ptr
        pla
        sta ptr+1
@l:     inc ptr
        bne :+
        inc ptr+1
:       ldy #0
        lda (ptr),y
        beq @e
        jsr out
        jmp @l
@e:     lda ptr+1
        pha
        lda ptr
        pha
        rts

pdig:   ora #'0'
        jmp out

phex:   pha
        lsr
        lsr
        lsr
        lsr
        jsr :+
        pla
        and #15
:       tax
        lda HEX,x
        jmp out
HEX:    .byte "0123456789ABCDEF"

P10L:   .byte <10000000, <1000000, <100000, <10000, <1000, <100, <10, <1
P10M:   .byte >10000000 & 255, >1000000 & 255, >100000 & 255, >10000, >1000, >100, >10, >1
P10H:   .byte ^10000000, ^1000000, ^100000, 0, 0, 0, 0, 0

.proc todec                     ; num -> DIG, 8 digits (num is used up)
        ldx #0
d:      ldy #0
s:      lda num
        sec
        sbc P10L,x
        sta tmp
        lda num+1
        sbc P10M,x
        sta tmp2
        lda num+2
        sbc P10H,x
        bcc n
        sta num+2
        lda tmp2
        sta num+1
        lda tmp
        sta num
        iny
        bne s
n:      tya
        sta DIG,x
        inx
        cpx #8
        bne d
        rts
.endproc

.proc pdec                      ; num in A characters, right-aligned
        sta width
        jsr todec
        ldx #0
:       lda DIG,x
        bne :+
        inx
        cpx #7
        bne :-
:       stx tmp                 ; the first digit shown
        lda #8
        sec
        sbc tmp
        sta tmp2                ; digits shown
        lda width
        sec
        sbc tmp2
        bcc dg
        beq dg
        tay
:       lda #' '
        jsr out
        dey
        bne :-
dg:     ldx tmp
:       lda DIG,x
        ora #'0'
        jsr out
        inx
        cpx #8
        bne :-
        rts
.endproc

.proc pten                      ; num / 10 as "i.d" in A characters
        sta width
        jsr todec
        ldx #0
:       lda DIG,x
        bne :+
        inx
        cpx #6
        bne :-
:       stx tmp
        lda #9                  ; characters: the digits from tmp, and the point
        sec
        sbc tmp
        sta tmp2
        lda width
        sec
        sbc tmp2
        bcc dg
        beq dg
        tay
:       lda #' '
        jsr out
        dey
        bne :-
dg:     ldx tmp
:       lda DIG,x
        ora #'0'
        jsr out
        inx
        cpx #7
        bne :-
        lda #'.'
        jsr out
        lda DIG+7
        ora #'0'
        jmp out
.endproc

; ---------------------------------------------------------------------------
; The screen blanked (no VIC-II badlines to steal cycles), from the next frame

blank:  lda $D011
        and #$EF
        sta $D011
:       lda $D011               ; wait for line 250, past the display
        bmi :-
:       lda $D012
        cmp #250
        bne :-
        rts

; ---------------------------------------------------------------------------
; The VDC

vdcw:   stx VDC_A               ; register X = A
:       bit VDC_A
        bpl :-
        sta VDC_D
        rts

; all its registers as the C128 KERNAL sets them (C64 mode leaves them unset)
.proc vdcsetup
        ldy #0
r:      ldx VDCINIT,y
        bmi tab
        lda VDCINIT+1,y
        jsr vdcw
        iny
        iny
        bne r
tab:    lda vdcver              ; version 0 has its own scroll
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
.endproc

; the C128 KERNAL's table ($E2F8 in ROM 318020-05): register, value
VDCINIT:
        .byte 0,$7E, 1,$50, 2,$66, 3,$49, 4,$20, 5,$00, 6,$19, 7,$1D
        .byte 8,$00, 9,$07, 10,$20, 11,$07, 12,$00, 13,$00, 14,$00, 15,$00
        .byte 20,$08, 21,$00, 23,$08, 24,$20, 25,$40, 26,$F0, 27,$00, 28,$20
        .byte 29,$07, 34,$7D, 35,$64, 36,$05, 22,$78, $FF

; the character ROM's first set at VDC $2000 (16 bytes a character), the
; text screen ($0000) blank, its attributes ($0800) white
.proc vdcfont
        sei
        lda #$33
        sta $01
        ldx #0
:       .repeat 8, k
        lda $D000+k*256,x
        sta BUF+k*256,x
        .endrepeat
        inx
        bne :-
        lda #$37
        sta $01
        cli
        lda #$20
        ldx #18
        jsr vdcw
        lda #$00
        ldx #19
        jsr vdcw
        ldx #31
        stx VDC_A
        lda #<BUF
        sta ptr
        lda #>BUF
        sta ptr+1
        ldx #0                  ; 256 characters
ch:     ldy #0
:       lda (ptr),y
        jsr vput
        iny
        cpy #8
        bne :-
        lda #0
:       jsr vput
        dey
        bne :-
        clc
        lda ptr
        adc #8
        sta ptr
        bcc :+
        inc ptr+1
:       dex
        bne ch
        lda #$00
        ldx #18
        jsr vdcw
        lda #$00
        ldx #19
        jsr vdcw
        ldx #31
        stx VDC_A
        ldx #8                  ; $0000-$07FF spaces, $0800-$0FFF white
        lda #' '
        jsr vfill
        ldx #8
        lda #$0F
        jmp vfill

vfill:  ldy #0                  ; X pages of A
:       jsr vput
        iny
        bne :-
        dex
        bne :-
        rts
.endproc

vput:   bit VDC_A               ; A to the VDC's R31 (selected)
        bpl vput
        sta VDC_D
        rts

; the 40-column screen's 25 rows to the middle of the 80-column one
.proc scrvdc
        lda #$00
        sta ptr
        lda #$04
        sta ptr+1
        lda #20                 ; VDC row 0, column 20
        sta ptr2
        lda #0
        sta ptr2+1
        lda #25
        sta cnt
r:      lda ptr2+1
        ldx #18
        jsr vdcw
        lda ptr2
        ldx #19
        jsr vdcw
        ldx #31
        stx VDC_A
        ldy #0
:       lda (ptr),y
        jsr vput
        iny
        cpy #40
        bne :-
        clc
        lda ptr
        adc #40
        sta ptr
        bcc :+
        inc ptr+1
:       clc
        lda ptr2
        adc #80
        sta ptr2
        bcc :+
        inc ptr2+1
:       dec cnt
        bne r
        rts
.endproc

; ---------------------------------------------------------------------------
; The boot: the EasyFlash starts in Ultimax mode with bank 0's ROMH at $E000.
; A stub on the stack page sets 16K mode (ROML $8000, ROMH $A000, the KERNAL
; back at $E000), lets the KERNAL set the machine up, and copies the program
; from ROMH ($A000) to $1000.

        .segment "BOOT"
boot:   sei
        ldx #$FF
        txs
        cld
        lda #8
        sta $D016
        ldx #STUBLEN-1
:       lda stubimg,x
        sta $0100,x
        dex
        bpl :-
        jmp $0100
stubimg:
        .org $0100
stub:   lda #$87                ; 16K mode, LED on
        sta EFCTRL
        jsr $FF84               ; IOINIT
        jsr $FF87               ; RAMTAS (clears $0002-$0101: this is past)
        jsr $FF8A               ; RESTOR
        jsr $FF81               ; CINT
        lda #0
        sta $FB
        sta $FD
        lda #$A0
        sta $FC
        lda #$10
        sta $FE
        ldx #$1E                ; 30 pages
        ldy #0
cp:     lda ($FB),y
        sta ($FD),y
        iny
        bne cp
        inc $FC
        inc $FE
        dex
        bne cp
        jmp start
stubend:
        .reloc
STUBLEN = stubend - stub
nmi:    rti

        .segment "VECTORS"
        .word nmi, boot, nmi
