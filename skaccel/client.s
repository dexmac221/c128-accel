; SKCLIENT - the C128's side of the accelerator: no game at all. Each frame
; it gives the Pi its joystick and keys, then reads the Pi's stream from
; I/O2 ($DF00, the next byte at each read) and carries it out on the VDC,
; waiting for "ready" before each access (pifw.py has the stream's format).
;
; mode 0: any time; mode 1: in the VDC's vertical blank only (status bit 5,
; looked at before each command), so the picture doesn't tear; mode 2: as
; mode 1, and a frame starts only at the start of a blank, so there is one
; frame a blank at most (50 a second, PAL).
;
; In the ROM build the Pi sets things up: $DF05 read gives R25's top bits
; (bitmap $80, or text with attributes $40; the KERNAL's horizontal scroll is
; kept) and the mode (bits 0-1); $DF06-$DF15 the keys to read (8 column
; masks, then 8 row masks: bit n of the keys byte is key n). The command $FC
; waits for the start of the next vertical blank (a Pi drawing into a hidden
; screen flips to it then); $FF with a register from $40 up writes the SID's
; register - $40 instead of the VDC's (sounds).
;
; For a picture drawn in place on the one bitmap (RINGRUNNER), registers the
; VDC hasn't: $FF $3F x does nothing, and the Pi's gates are made of it (the
; Pi gives it again until the beam is past a row: kernel_game.cpp). Two more,
; tried first and not used now: $FF $3D x waits for the end of a vertical
; blank and takes CIA 2's timer A as time 0; $FF $3E t waits until t * 256
; microseconds have gone since then.

VDC_A   = $D600
VDC_D   = $D601
SKIN    = $DE00         ; write: the joystick; $DE01: the keys, "next frame"
SKD     = $DF00         ; read: the stream
SKSET   = $DF05         ; read (ROM build): R25's top bits, the mode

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
ktmp:   .res 1
t0:     .res 1                  ; CIA 2's timer A (high byte) at the last $3D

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
.ifdef MARKERS
        lda #$C1                ; a marker for SKSTREAM's log: the client started
        sta SKIN+2
.endif
        lda #MHZ2               ; 2 MHz (or 1)
        sta $D030
        lda #$7F
        sta $DC0D
        sta $DD0D
        lda #$FF                ; CIA 2's timer A free-running from $FFFF
        sta $DD04               ; (no interrupt: the time for $3D and $3E)
        sta $DD05
        lda #$11                ; start, load, continuous, counting the clock
        sta $DD0E
        lda #$FF                ; keyboard: CIA 1 port A out, port B in
        sta $DC02
        lda #0
        sta $DC03
        lda #$FF
        sta $DC00
        sta $D02F               ; the C128's extra key lines: none
        lda $D011               ; the 40-column screen off
        and #$EF
        sta $D011
        lda #0
        sta frames
        sta frames+1
        lda #DEFMODE
        sta mode
.ifdef ROM
        lda SKSET               ; the Pi's set-up: the mode
        and #3
        sta mode
        ldx #15                 ; and the keys
:       lda SKSET+1,x
        sta KEYCOL,x
        dex
        bpl :-
.endif
        lda mode                ; modes 1 and 2: each command waits for the blank
        beq :+
        lda #<cmdw
        sta cmd+1
        lda #>cmdw
        sta cmd+2
:
        ldx #25                 ; the VDC: bitmap, no attributes, keeping the
        jsr rreg                ; KERNAL's horizontal scroll (bits 0-3): with
        and #$0F                ; 0 there, a real C128 showed the picture 7
.ifdef ROM                      ; pixels to the left and junk at the right
        sta ktmp                ; (ROM: bitmap or text, as the Pi says)
        lda SKSET
        and #$C0
        ora ktmp
.else
        ora #$80
.endif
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
.ifdef MARKERS
        lda #$C2                ; a marker: the VDC set up, the frames begin
        sta SKIN+2
.endif

mainloop:                       ; a frame
        lda $DC00               ; joystick 2, 1 = pressed
        eor #$FF
        and #$1F
        sta SKIN
        jsr rdkeys              ; the keys, 1 = pressed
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
cmd:    jmp go                  ; mode 0 (modes 1 and 2: patched to cmdw at the start)
cmdw:   lda VDC_A               ; mode 1: the blank only
        and #$20
        beq cmdw
go:     lda SKD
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
fend:   inc frames
        bne :+
        inc frames+1
:       jmp mainloop
spec:   cmp #$FD
        bcs adreg
        cmp #$FC                ; $FC: wait for the next blank to begin
        bne :+
        jmp wblank
:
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
adreg:  beq adlo                ; (the address: no subroutine, a span's dear part)
        cmp #$FF
        beq reg
        lda #18                 ; $FE: the address
        sta VDC_A
        lda SKD
:       bit VDC_A
        bpl :-
        sta VDC_D
adlo:   lda #19                 ; ($FD: its low byte only)
        sta VDC_A
        lda SKD
:       bit VDC_A
        bpl :-
        sta VDC_D
        lda #31
        sta VDC_A
        jmp cmd
reg:    ldx SKD                 ; $FF: a register
        cpx #$40
        bcs sid
        cpx #$3D
        bcs beam
        lda SKD
        jsr wreg
        lda #31
        sta VDC_A
        jmp cmd

wreg:   stx VDC_A               ; register X = A
:       bit VDC_A
        bpl :-
        sta VDC_D
        rts

; The keys, by the CIA's matrix, as STARWAKE reads them: bits 0 F1, 1 F3,
; 2 A, 3 Z, 7 SPACE (1 = pressed; 4-6 none).
KEYCOL: .byte $FE, $FE, $FD, $FD, $FF, $FF, $FF, $7F
KEYROW: .byte $10, $20, $04, $10, $01, $01, $01, $10

rdkeys: lda #0
        sta ktmp
        ldx #7
@k:     lda KEYCOL,x
        sta $DC00
        lda $DC01
        and KEYROW,x
        cmp #1                  ; carry set: not pressed
        rol ktmp
        dex
        bpl @k
        lda #$FF
        sta $DC00
        lda ktmp
        eor #$FF
        rts

sid:    lda SKD                 ; (from $40: the SID's)
        sta $D400-$40,x
        jmp cmd

beam:   lda SKD                 ; ($3D-$3F: the beam's)
        cpx #$3E
        beq gate
        bcs @done               ; ($3F: nothing: the Pi's gates)
:       lda VDC_A               ; $3D: a blank, then its end
        and #$20
        beq :-
:       lda VDC_A
        and #$20
        bne :-
        lda $DD05
        sta t0
@done:  jmp cmd
gate:   sta ktmp                ; $3E t: until t units of 256 us since $3D
:       lda t0
        sec
        sbc $DD05
        cmp ktmp
        bcc :-
        jmp cmd

wblank:
:       lda VDC_A
        and #$20
        bne :-
:       lda VDC_A
        and #$20
        beq :-
        jmp cmd

rreg:   stx VDC_A               ; A = register X
:       bit VDC_A
        bpl :-
        lda VDC_D
        rts
