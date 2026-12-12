; SKCLIENT - the C128's side of the accelerator: no game at all. Each frame
; it gives the Pi its joystick and keys, then reads the Pi's stream from
; I/O2 ($DF00, the next byte at each read) and carries it out on the VDC,
; waiting for "ready" before each access (pifw.py has the stream's format).
;
; mode 0: any time; mode 1: in the VDC's vertical blank only (status bit 5,
; looked at before each command), so the picture doesn't tear; mode 2: as
; mode 1, and a frame starts only at the start of a blank, so there is one
; frame a blank at most (50 a second, PAL).

VDC_A   = $D600
VDC_D   = $D601
SKIN    = $DE00         ; write: the joystick; $DE01: the keys, "next frame"
SKD     = $DF00         ; read: the stream

.ifndef DEFMODE
DEFMODE = 0             ; the mode it starts in
.endif
.ifndef MHZ2
MHZ2    = 1             ; 1: the CPU at 2 MHz; 0: at 1 MHz (the bus at its easiest)
.endif

        .export start, mainloop, fend, mode, frames

        .zeropage
mode:   .res 1
frames: .res 2

.ifndef ROM                     ; (ROM: copied to $2000 by the boot ROM, no stub)
        .segment "LOADADDR"
        .word $1C01
        .segment "EXEHDR"
        .word @next
        .word 10
        .byte $9E, "7181", 0
@next:  .word 0
.endif

        .code
start:  sei
        lda #$0E                ; RAM up to $BFFF, KERNAL, I/O
        sta $FF00
        lda #MHZ2               ; 2 MHz (or 1)
        sta $D030
        lda #$7F
        sta $DC0D
        sta $DD0D
        lda $D011               ; the 40-column screen off
        and #$EF
        sta $D011
        lda #0
        sta frames
        sta frames+1
        lda #DEFMODE
        sta mode
        ldx #25                 ; the VDC: bitmap, no attributes
        lda #$80
        jsr wreg
        ldx #26                 ; white on black
        lda #$F0
        jsr wreg
        ldx #10                 ; no cursor
        lda #$20
        jsr wreg
        ldx #12                 ; the bitmap at 0
        lda #0
        jsr wreg
        ldx #13
        jsr wreg
        lda #31
        sta VDC_A

mainloop:                       ; a frame
        lda $DC00               ; joystick 2, 1 = pressed
        eor #$FF
        and #$1F
        sta SKIN
        lda #0                  ; (keys: not read yet)
        sta SKIN+1              ; the Pi starts the next frame's stream
        lda mode
        cmp #2
        bne cmd
:       lda VDC_A               ; mode 2: wait for the next blank to begin
        and #$20
        bne :-
:       lda VDC_A
        and #$20
        beq :-
cmd:    lda mode
        beq @go
:       lda VDC_A               ; mode 1: the blank only
        and #$20
        beq :-
@go:    lda SKD
        beq fend
        bmi spec
        tax                     ; n bytes
lit:    lda SKD
:       bit VDC_A
        bpl :-
        sta VDC_D
        dex
        bne lit
        jmp cmd
spec:   cmp #$FD
        bcs adreg
        sec                     ; a fill of c - $7E: one byte, then R30 = the rest
        sbc #$7F
        tax
        lda SKD
:       bit VDC_A
        bpl :-
        sta VDC_D
        lda #30
        sta VDC_A
:       bit VDC_A
        bpl :-
        stx VDC_D
        lda #31
        sta VDC_A
        jmp cmd
adreg:  beq adlo
        cmp #$FF
        beq reg
        ldx #18                 ; $FE: the address
        lda SKD
        jsr wreg
adlo:   ldx #19                 ; ($FD: its low byte only)
        lda SKD
        jsr wreg
        lda #31
        sta VDC_A
        jmp cmd
reg:    ldx SKD                 ; $FF: a register
        lda SKD
        jsr wreg
        lda #31
        sta VDC_A
        jmp cmd
fend:   inc frames
        bne :+
        inc frames+1
:       jmp mainloop

wreg:   stx VDC_A               ; register X = A
:       bit VDC_A
        bpl :-
        sta VDC_D
        rts
