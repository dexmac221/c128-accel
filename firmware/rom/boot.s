; SKSTREAM's boot ROM: a C128 external function ROM at $8000 (ROML), served
; by the Sidekick's kernel. At reset the KERNAL finds it ("CBM" at $8007)
; and starts it; it sets the machine up as a reset does, copies the client
; (skaccel/client.s built for $2000, in mode 2) there and runs it.
; The header and the set-up are those of the Sidekick's own C128 launcher
; (C64Side/cart128.a), which is known to start on a real C128.
; For the kernel's log it writes markers to $DE02 (B1: started, B2: the
; KERNAL set-up done, B3: off to the client) and, after each copy, the
; number of wrong bytes in it to $DE03; a copy with wrong bytes is made
; again, up to 8 times.

CLIENT  = $2000
MARK    = $DE02                 ; a marker, for the log
CHECK   = $DE03                 ; the copy's wrong bytes, for the log
TRIES   = $FB                   ; zero page: copies left

.macro CHK ofs                  ; X += 1 (up to 255) if the byte differs
        .local same
        lda image+ofs,y
        cmp CLIENT+ofs,y
        beq same
        inx
        bne same
        dex
same:
.endmacro

        .code
        jmp cold                ; cold start
        jmp cold                ; warm start
        .byte 2                 ; the ID, as the Sidekick's launcher
        .byte $43, $42, $4D     ; "CBM"
cold:   sei
        ldx #$FF
        txs
        cld
        lda #$E3                ; the 8502's port
        sta $01
        lda #$37
        sta $00
        lda #%00001000          ; MMU: this ROM at $8000-$BFFF, the KERNAL, I/O
        sta $FF00
        lda #$B1
        sta MARK
        jsr $FF8A               ; KERNAL: restore the vectors
        jsr $FF84               ; I/O devices, ports, timers
        jsr $FF81               ; the editor and the screens (the VDC too)
        lda #$B2
        sta MARK
        lda #8
        sta TRIES
copy:   ldy #0                  ; the client to $2000 (up to 3 pages)
:       lda image,y
        sta CLIENT,y
        lda image+256,y
        sta CLIENT+256,y
        lda image+512,y
        sta CLIENT+512,y
        iny
        bne :-
        ldx #0                  ; and read back
chk:    CHK 0
        CHK 256
        CHK 512
        iny
        bne chk
        stx CHECK
        txa
        beq go
        dec TRIES
        bne copy
go:     lda #$B3
        sta MARK
        jmp CLIENT
image:  .incbin "client_rom.bin"
