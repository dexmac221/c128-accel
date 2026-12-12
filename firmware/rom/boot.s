; SKSTREAM's boot ROM: a C128 external function ROM at $8000 (ROML), served
; by the Sidekick's kernel. At reset the KERNAL finds it ("CBM" at $8007)
; and starts it; it sets the machine up as a reset does, copies the client
; (skaccel/client.s built for $2000, in mode 2) there and runs it.
; The header and the set-up are those of the Sidekick's own C128 launcher
; (C64Side/cart128.a), which is known to start on a real C128.

CLIENT  = $2000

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
        jsr $FF8A               ; KERNAL: restore the vectors
        jsr $FF84               ; I/O devices, ports, timers
        jsr $FF81               ; the editor and the screens (the VDC too)
        ldy #0                  ; the client to $2000 (up to 3 pages)
:       lda image,y
        sta CLIENT,y
        lda image+256,y
        sta CLIENT+256,y
        lda image+512,y
        sta CLIENT+512,y
        iny
        bne :-
        jmp CLIENT
image:  .incbin "client_rom.bin"
