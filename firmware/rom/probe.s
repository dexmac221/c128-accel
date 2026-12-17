; SKGAME's probe: an 8K C64 cartridge (ROML at $8000, EXROM low), served in
; place of the boot ROM when nothing read that ROM for 3 s after a reset.
; Started by the C64 KERNAL ("CBM80" at $8004): a C64, or a C128 that the
; low EXROM has sent to C64 mode. It tells the Pi which, as the Sidekick64's
; own menu finds a C128 (C64Side/SK64Menu, _detectC128): a C64 reads $FF
; at $D030; a C128 has two bits there (2 MHz, test), reads $FC at reset,
; and reads back what is written. The answer goes to $DE02 (a marker in the
; log): $80 a C128, $40 a C64; then it waits for the Pi's reset.

MARK    = $DE02

        .code
        .word start             ; cold start
        .word start             ; warm start
        .byte $C3, $C2, $CD, $38, $30   ; "CBM80"
start:  sei
        lda $D030
        cmp #$FF
        bne c128                ; not $FF: a C128's $D030
        lda #$FC                ; $FF: a C64, or a C128 with both bits set
        sta $D030
        eor $D030
        beq c128                ; read back: a C128 (now at 1 MHz)
        lda #$40                ; a C64
        bne tell
c128:   lda #$80
tell:   sta MARK
wait:   jmp wait
