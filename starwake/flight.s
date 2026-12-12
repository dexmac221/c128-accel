; STARWAKE - the flight, the stars, the objects' places and matrices.
;
; Segment LOWCODE: in C128 mode it is loaded after the tables and copied to
; $0800 at the start (the memory below the BASIC program is free once the
; program has the machine); in C64 mode it runs where it is loaded.
;
; Everything is kept in the camera's space, as the pilot sees it. Each
; object has 12 components (position; side, roof and nose axes; x y z each)
; in VL/VH, component c of object i at c * NOBJ + i. The axes have length
; U = $4000. The player's roll and pitch turn every vector the other way,
; a pair of components at a time (minsky); the player's speed moves the
; positions towards the camera. ref.py does the same integer for integer.

        .segment "LOWCODE"

.define VC(c) (c) * NOBJ

UP      = 1                     ; the joystick's bits (joy)
DOWN    = 2
LEFT    = 4
RIGHT   = 8
FIRE    = 16
KEY_A   = 4                     ; the keys' bits (keyold, see keys)
KEY_Z   = 8

.macro LDT src                  ; t16 = a 16-bit zero page value
        lda src
        sta t16
        lda src+1
        sta t16+1
.endmacro

.macro LDK val                  ; kq = a constant
        lda #<(val)
        sta kq
        lda #>(val)
        sta kq+1
.endmacro

.macro HUDNOW
        lda hudon
        ora #1
        sta hudon
.endmacro

; ---------------------------------------------------------------------------
; mset: mshift's factor A (a signed byte): a patched into the table reads of
; a * hi (quarter squares of the signed sum and difference, as xform's), |a|
; into those of |a| * lo (as umul)
mset:   sta msa
        sta mh1+1
        sta mh3+1
        eor #$FF
        clc
        adc #1
        sta mh2+1
        sta mh4+1
        lda msa
        bpl :+
        eor #$FF
        clc
        adc #1
:       sta ms1+1
        sta ms3+1
        eor #$FF
        sta ms2+1
        sta ms4+1
        rts

; t16 = a * t16 >> 8, a as set by mset: a * hi + (a * lo >> 8), exact while
; hi + a and hi - a stay within a signed byte (ref.ms checks it)
mshift: ldy t16+1               ; a * hi
        sec
mh1:    lda TQL,y
mh2:    sbc TQL,y
        sta m24
mh3:    lda TQH,y
mh4:    sbc TQH,y
        sta m24+1
        ldy t16                 ; |a| * lo >> 8
        sec
ms1:    lda SQ1L,y
ms2:    sbc SQ2L,y
        tax
ms3:    lda SQ1H,y
ms4:    sbc SQ2H,y
        bit msa
        bmi @neg
        clc                     ; a >= 0: + |a| * lo >> 8
        adc m24
        sta t16
        lda m24+1
        adc #0
        sta t16+1
        rts
@neg:   cpx #1                  ; a < 0: - ((|a| * lo + 255) >> 8)
        adc #0
        sta m24+2
        sec
        lda m24
        sbc m24+2
        sta t16
        lda m24+1
        sbc #0
        sta t16+1
        rts

; V[mpi] -= a * V[mqi] >> 8, then V[mqi] += a * V[mpi] >> 8 (a: mset)
minsky: ldy mqi
        lda VL,y
        sta t16
        lda VH,y
        sta t16+1
        jsr mshift
        ldy mpi
        sec
        lda VL,y
        sbc t16
        sta VL,y
        sta t16
        lda VH,y
        sbc t16+1
        sta VH,y
        sta t16+1
        jsr mshift
        ldy mqi
        clc
        lda VL,y
        adc t16
        sta VL,y
        lda VH,y
        adc t16+1
        sta VH,y
        rts

pair1:  clc                     ; mpi = A + mobj, mqi = the next component
        adc mobj
        sta mpi
        adc #NOBJ
        sta mqi
        rts

pair3:  clc                     ; mpi = A + mobj, mqi = the next axis' same component
        adc mobj
        sta mpi
        adc #3*NOBJ
        sta mqi
        rts

; A = an axis component's high byte as a matrix entry, -64..63
ax8c:   bmi @neg
        cmp #$40
        bcc @ok
        lda #$3F
@ok:    rts
@neg:   cmp #$C0
        bcs @ok
        lda #$C0
        rts

ROLLP:  .byte VC(0), VC(3), VC(6), VC(9)        ; x of each vector (with y)
PITP:   .byte VC(1), VC(4), VC(7), VC(10)       ; y of each vector (with z)
OWNR:   .byte VC(3), VC(4), VC(5)               ; the side (with the roof)
OWNP:   .byte VC(6), VC(7), VC(8)               ; the roof (with the nose)

; ---------------------------------------------------------------------------
; A frame of the flight: the controls, the laser, every object moved, one
; tidied; the energy. Wrecked: FIRE flies again after DEADWAIT frames.
advance:
        lda #0
        sta lasnow
        lda dead
        beq @alive
        lda deadt
        cmp #255
        beq :+
        inc deadt
:       lda deadt
        cmp #DEADWAIT
        bcc @r
        lda joy
        and #FIRE
        beq @r
        jmp restart
@r:     rts
@alive: jsr controls
        jsr shoot
        ldx #0
@o:     jsr move
        ldx mobj
        inx
        cpx #NOBJ
        bne @o
        lda tick                ; an object tidied every other frame
        eor #1
        sta tick
        beq @nt
        jsr tidy
        ldx tidyi
        inx
        cpx #NOBJ
        bne :+
        ldx #0
:       stx tidyi
@nt:    lda energy
        bne @regen
        lda #1
        sta dead
        lda #0
        sta deadt
        sta roll
        sta pitch
        sta speed
        HUDNOW
        rts
@regen: inc regen
        lda regen
        cmp #REGEN
        bne @x
        lda #0
        sta regen
        lda energy
        cmp #ENERGY0
        bcs @x
        inc energy
        HUDNOW
@x:     rts

; roll and pitch follow the stick; A and Z change the speed
controls:
        ldx #0
        lda joy
        and #RIGHT
        beq :+
        inx
:       lda joy
        and #LEFT
        beq :+
        dex
:       lda #RMAX
        sta mtop
        lda roll
        jsr ramp
        sta roll
        ldx #0
        lda joy
        and #DOWN
        beq :+
        inx
:       lda joy
        and #UP
        beq :+
        dex
:       lda #PMAX
        sta mtop
        lda pitch
        jsr ramp
        sta pitch
        lda keyold
        and #KEY_A
        beq @z
        lda speed
        cmp #SMAX
        bcs @done
        inc speed
        bne @hud
@z:     lda keyold
        and #KEY_Z
        beq @done
        lda speed
        beq @done
        dec speed
@hud:   lda hudon
        ora #1
        sta hudon
@done:  rts

; A = the rate A moved by RSTEP the way X says (1, -1), within -mtop..mtop,
; or back towards 0 (X = 0)
ramp:   cpx #0
        beq @back
        bmi @down
        clc
        adc #RSTEP
        sta mtmp
        sec
        sbc mtop
        beq @k
        bmi @k
        lda mtop
        rts
@k:     lda mtmp
        rts
@down:  sec
        sbc #RSTEP
        sta mtmp
        clc
        adc mtop
        bpl @k
        lda #0
        sec
        sbc mtop
        rts
@back:  tay
        beq @r
        bmi @neg
        sec
        sbc #RSTEP
        bpl @r
        lda #0
@r:     rts
@neg:   clc
        adc #RSTEP
        bmi @r
        lda #0
        rts

; object X: turned by the player's roll and pitch, moved by the player's
; speed and its own, turned by its own roll and pitch; again ahead if far
move:   stx mobj
        lda OCOOL,x
        beq :+
        dec OCOOL,x
:       lda roll
        beq @np
        jsr mset
        ldx #3
@r:     stx mk
        lda ROLLP,x
        jsr pair1
        jsr minsky
        ldx mk
        dex
        bpl @r
@np:    lda pitch
        beq @nq
        jsr mset
        ldx #3
@p:     stx mk
        lda PITP,x
        jsr pair1
        jsr minsky
        ldx mk
        dex
        bpl @p
@nq:    ldx mobj
        sec
        lda VL+VC(2),x
        sbc speed
        sta VL+VC(2),x
        lda VH+VC(2),x
        sbc #0
        sta VH+VC(2),x
        lda OSPD,x
        bne :+
        jmp @ns
:       .repeat 3, c            ; along its nose: (entry * speed) >> 6
        ldx mobj
        lda VH+VC(9+c),x
        jsr ax8c
        ldy OSPD,x
        jsr smul
        asl prodl
        rol prodh
        asl prodl
        rol prodh
        ldx mobj
        ldy #0
        lda prodh
        bpl :+
        dey
:       clc
        adc VL+VC(c),x
        sta VL+VC(c),x
        tya
        adc VH+VC(c),x
        sta VH+VC(c),x
        .endrepeat
@ns:    ldx mobj
        lda OEXP,x              ; an enemy steers
        bne @na
        lda OAIR,x
        beq @na
        jsr pilot
@na:    ldx mobj
        lda OROLL,x
        beq @nr
        jsr mset
        ldx #2
@or:    stx mk
        lda OWNR,x
        jsr pair3
        jsr minsky
        ldx mk
        dex
        bpl @or
@nr:    ldx mobj
        lda OPITCH,x
        beq @nb
        jsr mset
        ldx #2
@ob:    stx mk
        lda OWNP,x
        jsr pair3
        jsr minsky
        ldx mk
        dex
        bpl @ob
@nb:    ldx mobj
        lda OEXP,x              ; exploding: on to its next frame
        beq @far
        inc OEXP,x
        lda OEXP,x
        cmp #EXPN+1
        bcc @far
        jmp respawn
@far:   .repeat 3, c
        lda VL+VC(c),x
        sta t16
        lda VH+VC(c),x
        sta t16+1
        jsr far
        bcs @resp
        .endrepeat
        rts
@resp:  jmp respawn

far:    lda t16+1               ; carry set: |t16| > LIM
        bpl @pos
        clc
        lda t16
        adc #<LIM
        lda t16+1
        adc #>LIM
        asl
        rts
@pos:   lda t16
        cmp #<(LIM+1)
        lda t16+1
        sbc #>(LIM+1)
        rts

; object mobj again ahead, its nose towards the camera; new rates if ORND
respawn:
        jsr rnd
        ldx mobj
        lda rs                  ; x = (r & $7FF) - 1024
        sta VL+VC(0),x
        lda rs+1
        and #7
        sec
        sbc #4
        sta VH+VC(0),x
        jsr rnd
        lda rs                  ; y = (r & $3FF) - 512
        sta VL+VC(1),x
        lda rs+1
        and #3
        sec
        sbc #2
        sta VH+VC(1),x
        jsr rnd
        clc                     ; z = 5000 + (r & $7FF)
        lda rs
        adc #<5000
        sta VL+VC(2),x
        lda rs+1
        and #7
        adc #>5000
        sta VH+VC(2),x
        lda #0
        .repeat 9, k
        sta VL+VC(3+k),x
        .endrepeat
        sta VH+VC(4),x
        sta VH+VC(5),x
        sta VH+VC(6),x
        sta VH+VC(8),x
        sta VH+VC(9),x
        sta VH+VC(10),x
        lda #$C0                ; side -U, roof U, nose -U
        sta VH+VC(3),x
        sta VH+VC(11),x
        lda #$40
        sta VH+VC(7),x
        lda OHP0,x
        sta OHP,x
        lda #0
        sta OEXP,x
        sta OCOOL,x
        lda ORND,x
        beq @k
        jsr rnd
        lda rs
        and #7
        sec
        sbc #3
        sta OROLL,x
        lda rs
        lsr
        lsr
        lsr
        and #7
        sec
        sbc #3
        sta OPITCH,x
        lda rs+1
        and OSM,x
        clc
        adc OSB,x
        sta OSPD,x
@k:     rts

; ---------------------------------------------------------------------------
; The axes square and of length U again (object tidyi): the nose by a
; Newton step, the roof made square to it and the same, the side their
; product. 16 x 16 products, 32-bit sums, >> 14.
mul16:  lda ma16+1              ; p32 = ma16 * mb16, signed
        eor mb16+1
        sta msgn
        lda ma16+1
        bpl :+
        sec
        lda #0
        sbc ma16
        sta ua
        lda #0
        sbc ma16+1
        sta ua+1
        jmp :++
:       lda ma16
        sta ua
        lda ma16+1
        sta ua+1
:       lda mb16+1
        bpl :+
        sec
        lda #0
        sbc mb16
        sta ub
        lda #0
        sbc mb16+1
        sta ub+1
        jmp :++
:       lda mb16
        sta ub
        lda mb16+1
        sta ub+1
:       lda ua
        ldy ub
        jsr umul
        lda prodl
        sta p32
        lda prodh
        sta p32+1
        lda ua+1
        ldy ub+1
        jsr umul
        lda prodl
        sta p32+2
        lda prodh
        sta p32+3
        lda ua+1
        ldy ub
        jsr umul
        clc
        lda prodl
        adc p32+1
        sta p32+1
        lda prodh
        adc p32+2
        sta p32+2
        bcc :+
        inc p32+3
:       lda ua
        ldy ub+1
        jsr umul
        clc
        lda prodl
        adc p32+1
        sta p32+1
        lda prodh
        adc p32+2
        sta p32+2
        bcc :+
        inc p32+3
:       lda msgn
        bpl :+
        sec
        .repeat 4, i
        lda #0
        sbc p32+i
        sta p32+i
        .endrepeat
:       rts

.macro MUL m1, m2                ; p32 = m1 * m2 (16-bit zero page values)
        lda m1
        sta ma16
        lda m1+1
        sta ma16+1
        lda m2
        sta mb16
        lda m2+1
        sta mb16+1
        jsr mul16
.endmacro

.macro TOACC                    ; acc = p32
        lda p32
        sta acc
        lda p32+1
        sta acc+1
        lda p32+2
        sta acc+2
        lda p32+3
        sta acc+3
.endmacro

.macro ADDACC                   ; acc += p32
        clc
        .repeat 4, i
        lda acc+i
        adc p32+i
        sta acc+i
        .endrepeat
.endmacro

.macro SUBACC                   ; acc -= p32
        sec
        .repeat 4, i
        lda acc+i
        sbc p32+i
        sta acc+i
        .endrepeat
.endmacro

.macro STO dst                  ; dst = t16
        lda t16
        sta dst
        lda t16+1
        sta dst+1
.endmacro

sh14:   .repeat 2               ; t16 = acc >> 14
        asl acc
        rol acc+1
        rol acc+2
        rol acc+3
        .endrepeat
        lda acc+2
        sta t16
        lda acc+3
        sta t16+1
        rts

half3:  sec                     ; F = (3U - t16) >> 1
        lda #<(3*$4000)
        sbc t16
        sta tf
        lda #>(3*$4000)
        sbc t16+1
        lsr
        sta tf+1
        ror tf
        rts

.macro SQ3 vv                   ; t16 = (vv0^2 + vv1^2 + vv2^2) >> 14
        MUL vv, vv
        TOACC
        MUL vv+2, vv+2
        ADDACC
        MUL vv+4, vv+4
        ADDACC
        jsr sh14
.endmacro

tidy:   ldx tidyi
        .repeat 3, c
        lda VL+VC(9+c),x
        sta tn+2*c
        lda VH+VC(9+c),x
        sta tn+2*c+1
        lda VL+VC(6+c),x
        sta tr+2*c
        lda VH+VC(6+c),x
        sta tr+2*c+1
        .endrepeat
        SQ3 tn                  ; the nose: n *= (3U - |n|^2) / 2U
        jsr half3
        .repeat 3, c
        MUL tn+2*c, tf
        TOACC
        jsr sh14
        STO tn+2*c
        .endrepeat
        MUL tr, tn              ; the roof: r -= n (r . n)
        TOACC
        MUL tr+2, tn+2
        ADDACC
        MUL tr+4, tn+4
        ADDACC
        jsr sh14
        STO td
        .repeat 3, c
        MUL tn+2*c, td
        TOACC
        jsr sh14
        sec
        lda tr+2*c
        sbc t16
        sta tr+2*c
        lda tr+2*c+1
        sbc t16+1
        sta tr+2*c+1
        .endrepeat
        SQ3 tr                  ; and its length
        jsr half3
        .repeat 3, c
        MUL tr+2*c, tf
        TOACC
        jsr sh14
        STO tr+2*c
        .endrepeat
        MUL tr+2, tn+4          ; the side: r x n
        TOACC
        MUL tr+4, tn+2
        SUBACC
        jsr sh14
        STO ts
        MUL tr+4, tn
        TOACC
        MUL tr, tn+4
        SUBACC
        jsr sh14
        STO ts+2
        MUL tr, tn+2
        TOACC
        MUL tr+2, tn
        SUBACC
        jsr sh14
        STO ts+4
        ldx tidyi
        .repeat 3, c
        lda ts+2*c
        sta VL+VC(3+c),x
        lda ts+2*c+1
        sta VH+VC(3+c),x
        lda tr+2*c
        sta VL+VC(6+c),x
        lda tr+2*c+1
        sta VH+VC(6+c),x
        lda tn+2*c
        sta VL+VC(9+c),x
        lda tn+2*c+1
        sta VH+VC(9+c),x
        .endrepeat
        rts

; ---------------------------------------------------------------------------
; Object X's position (px..pz, p4x..p4z) and matrix (into xform's table
; reads). Carry set: too far to draw (|p| >= DRAWLIM on an axis).
place:  .repeat 3, c
        lda VL+VC(c),x
        sta px+2*c
        sta t16
        lda VH+VC(c),x
        sta px+2*c+1
        sta t16+1
        jsr nearck
        bcc :+
        rts
:
        .endrepeat
        .repeat 3, i            ; quarter units
        lda px+2*i
        asl
        sta p4x+2*i
        lda px+2*i+1
        rol
        sta p4x+2*i+1
        asl p4x+2*i
        rol p4x+2*i+1
        .endrepeat
        ldx obj
        ldy OEXP,x              ; exploding: its vertices farther out
        lda EXPA,y
        sta xk
        .repeat 3, k            ; column k: axis k (side, roof, nose)
        .repeat 3, row
        lda VH+VC(3+3*k+row),x
        jsr ax8c
        SETM row, k
        .endrepeat
        .endrepeat
        clc
        rts

nearck: lda t16+1               ; carry set: |t16| >= DRAWLIM
        bpl @p
        clc
        lda t16
        adc #<(DRAWLIM-1)
        lda t16+1
        adc #>(DRAWLIM-1)
        asl
        rts
@p:     lda t16
        cmp #<DRAWLIM
        lda t16+1
        sbc #>DRAWLIM
        rts

; ---------------------------------------------------------------------------
        .segment "CODE"         ; (the stars run in place: LOWCODE is full)
; Stars: dust, turned by the roll and moved by the pitch as the objects
; are, flying out of the centre with the speed. In eighths of a pixel from
; the centre, y down and in x's pixels (a row is 256/115 of them).
newstar:                        ; star X
        lda speed
        cmp #4
        bcc @any
        jsr rnd                 ; near the centre
        lda rs
        and #$7F
        clc
        adc #16
        sta STXL,x
        lda #0
        sta STXH,x
        lda rs
        bpl :+
        sec
        lda #0
        sbc STXL,x
        sta STXL,x
        lda #$FF
        sta STXH,x
:       jsr rnd
        lda rs
        and #$7F
        clc
        adc #16
        sta STYL,x
        lda #0
        sta STYH,x
        lda rs
        bpl :+
        sec
        lda #0
        sbc STYL,x
        sta STYL,x
        lda #$FF
        sta STYH,x
:       rts
@any:   jsr rnd                 ; anywhere in the view: x (r & $7FF) - 1024,
        lda rs                  ; y (r & $3FF) - 512
        sta STXL,x
        lda rs+1
        and #7
        sec
        sbc #4
        sta STXH,x
        jsr rnd
        lda rs
        sta STYL,x
        lda rs+1
        and #3
        sec
        sbc #2
        sta STYH,x
        rts

.macro SADD tlo, thi            ; star X's (tlo, thi) += t16
        ldx ri
        clc
        lda tlo,x
        adc t16
        sta tlo,x
        lda thi,x
        adc t16+1
        sta thi,x
.endmacro

.macro SLOAD tlo, thi           ; t16 = star X's (tlo, thi)
        lda tlo,x
        sta t16
        lda thi,x
        sta t16+1
.endmacro

stars:  lda paused               ; turned, moved, then drawn (each a pass)
        beq :+
        jmp @draw
:       lda roll
        beq @nr
        jsr mset
        ldx #0
@r:     stx ri
        SLOAD STYL, STYH        ; x += roll * y >> 8
        jsr mshift
        SADD STXL, STXH
        SLOAD STXL, STXH        ; y -= roll * x >> 8
        jsr mshift
        ldx ri
        sec
        lda STYL,x
        sbc t16
        sta STYL,x
        lda STYH,x
        sbc t16+1
        sta STYH,x
        inx
        cpx #NSTARS
        bne @r
@nr:    lda pitch
        beq @np
        ldy #0                  ; y += 6 * pitch (KX * pitch >> 5)
        asl
        sta etmp
        asl
        clc
        adc etmp
        bpl :+
        dey
:       sta etmp
        sty etmp2
        ldx #NSTARS-1
:       clc
        lda etmp
        adc STYL,x
        sta STYL,x
        lda etmp2
        adc STYH,x
        sta STYH,x
        dex
        bpl :-
@np:    lda speed
        beq @draw
        jsr mset
        ldx #0
@v:     stx ri
        SLOAD STXL, STXH        ; out of the centre
        jsr mshift
        SADD STXL, STXH
        SLOAD STYL, STYH
        jsr mshift
        SADD STYL, STYH
        inx
        cpx #NSTARS
        bne @v
@draw:  ldx #0
@s:     stx ri
@still: jsr spos
        bcc @plot
        ldx ri
        jsr newstar
        jsr spos
@plot:  ldx ri
        COL3 sx, sx+1
        sta SNC,x
        clc
        adc #BUFP
        sta ptr+1
        lda half
        sta ptr
        lda sy
        sta SNR,x
        tay
        lda sx
        and #7
        tax
        lda (ptr),y
        ora BITS,x
        sta (ptr),y
        ldx ri
        lda #1
        sta SNV,x
        inx
        cpx #NSTARS
        beq :+
        jmp @s
:       lda VDC_A
        and #$20
        bne :+
        rts
:       jmp pump

spos:   ldx ri                  ; star ri's pixel; carry set if not in the view
        lda STYH,x              ; t = y >> 4 within -96..95: y's high byte -6..5
        clc
        adc #6
        cmp #12
        bcc :+
        rts
:       ldy STYH,x              ; t, by the shift tables; y = CY + STAR[t]
        lda SLT+4*256,y
        ldy STYL,x
        ora SRT+4*256,y
        tay
        lda STAR,y
        ldy #0
        cmp #$80
        bcc :+
        dey
:       clc
        adc #<CY
        sta sy
        tya
        adc #>CY
        sta sy+1
        ldy STXL,x              ; x = CX + (x >> 3)
        lda SRT+3*256,y
        ldy STXH,x
        ora SLT+3*256,y
        clc
        adc #<CX
        sta sx
        lda RST+256,y
        adc #>CX
        sta sx+1
        jsr scode
        cmp #1
        rts

        .segment "LOWCODE"

; ---------------------------------------------------------------------------
; The combat. ref.py: shoot, pilot, the explosions in draw_object.

; A = 1 if t16 > kq, $FF if t16 < -kq, else 0 (kq >= 0; values small)
cls:    lda t16+1
        bmi @neg
        sec
        lda kq
        sbc t16
        lda kq+1
        sbc t16+1
        bmi @gt
        lda #0
        rts
@gt:    lda #1
        rts
@neg:   clc
        lda t16
        adc kq
        lda t16+1
        adc kq+1
        bmi @lt
        lda #0
        rts
@lt:    lda #$FF
        rts

; carry set: |t16| >= kq (unsigned, so -32768 works)
absge:  lda t16+1
        bpl @p
        sec
        lda #0
        sbc t16
        sta mtmp
        lda #0
        sbc t16+1
        tay
        lda mtmp
        cmp kq
        tya
        sbc kq+1
        rts
@p:     lda t16
        cmp kq
        lda t16+1
        sbc kq+1
        rts

; The flight's start (the random numbers go on): the objects, the player
restart:
        ldx #12*NOBJ-1
@v0:    lda V0L,x
        sta VL,x
        lda V0H,x
        sta VH,x
        dex
        bpl @v0
        ldx #NOBJ-1
@obj:   lda OSPD0,x
        sta OSPD,x
        lda OROLL0,x
        sta OROLL,x
        lda OPITCH0,x
        sta OPITCH,x
        lda OHP0,x
        sta OHP,x
        lda #0
        sta OEXP,x
        sta OCOOL,x
        dex
        bpl @obj
        lda #SPEED0
        sta speed
        lda #ENERGY0
        sta energy
        lda #0
        sta roll
        sta pitch
        sta tidyi
        sta tick
        sta kills
        sta kills+1
        sta lcool
        sta regen
        sta dead
        sta deadt
        HUDNOW
        rts

; FIRE: the laser hits the nearest object straight ahead (its centre
; within its size, ORAD, of the view's axis, 0 < z < LRANGE)
shoot:  lda lcool
        beq :+
        dec lcool
:       lda joy
        and #FIRE
        bne :+
        rts
:       lda lcool
        beq :+
        rts
:       lda #1
        sta lasnow
        lda #LCOOL
        sta lcool
        lda #$FF
        sta best
        ldx #0
@o:     stx mobj
        lda OEXP,x
        bne @n
        lda VH+VC(2),x
        bmi @n
        sta t16+1
        lda VL+VC(2),x
        sta t16
        ora t16+1
        beq @n
        lda t16
        cmp #<LRANGE
        lda t16+1
        sbc #>LRANGE
        bcs @n
        lda ORAD,x
        sta kq
        lda #0
        sta kq+1
        lda VL+VC(0),x
        sta t16
        lda VH+VC(0),x
        sta t16+1
        jsr absge
        bcs @n
        ldx mobj
        lda VL+VC(1),x
        sta t16
        lda VH+VC(1),x
        sta t16+1
        jsr absge
        bcs @n
        ldx mobj
        lda best
        bmi @take
        lda VL+VC(2),x
        cmp bestz
        lda VH+VC(2),x
        sbc bestz+1
        bcs @n
@take:  stx best
        lda VL+VC(2),x
        sta bestz
        lda VH+VC(2),x
        sta bestz+1
@n:     ldx mobj
        inx
        cpx #NOBJ
        bne @o
        ldx best
        bmi @r
        lda OHP,x
        beq @r
        dec OHP,x
        bne @r
        lda #1
        sta OEXP,x
        lda kills
        cmp #<999
        lda kills+1
        sbc #>999
        bcs :+
        inc kills
        bne :+
        inc kills+1
:       HUDNOW
@r:     rts

; Enemy mobj turns its nose to the camera: roll to bring it above, pitch
; to bring it ahead; it fires when it is nearly ahead and near. The dots
; are of the position with the axes (minus where the camera is).
pilot:  .repeat 3, c
        lda VL+VC(c),x
        sta px+2*c
        lda VH+VC(c),x
        sta px+2*c+1
        .endrepeat
        ABS16 px, t16           ; k: the position >> k within -64..63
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
        ldx #0
@k:     lda sp1+1
        bne @more
        lda sp1
        cmp #64
        bcc @kd
@more:  lsr sp1+1
        ror sp1
        inx
        bne @k
@kd:    stx kk
        .repeat 3, i
        lda px+2*i
        sta t16
        lda px+2*i+1
        sta t16+1
        ldx kk
        beq :++
:       lda t16+1
        cmp #$80
        ror t16+1
        ror t16
        dex
        bne :-
:       lda t16
        sta psx+i
        .endrepeat
        .repeat 3, ai           ; side, roof, nose
        lda #0
        sta sp1
        sta sp1+1
        .repeat 3, c
        ldx mobj
        lda VH+VC(3+3*ai+c),x
        jsr ax8c
        ldy psx+c
        jsr smul
        clc
        lda prodl
        adc sp1
        sta sp1
        lda prodh
        adc sp1+1
        sta sp1+1
        .endrepeat
        lda sp1
        sta tdots+2*ai
        lda sp1+1
        sta tdots+2*ai+1
        .endrepeat
        LDK DZ                  ; roll: the camera to the side's other way
        LDT tdots
        jsr cls
        ldx mobj
        tay
        beq @r0
        bmi @rp
        lda #0
        sec
        sbc OAIR,x
        jmp @rs
@rp:    lda OAIR,x
        jmp @rs
@r0:    lda #0
@rs:    sta OROLL,x
        LDT tdots+2             ; pitch: towards the camera, or round if behind
        jsr cls
        ldx mobj
        cmp #$FF
        beq @pp
        cmp #1
        beq @pm
        lda tdots+5
        bmi @p0
        ora tdots+4
        beq @p0
@pp:    lda OAIP,x
        jmp @ps
@pm:    lda #0
        sec
        sbc OAIP,x
        jmp @ps
@p0:    lda #0
@ps:    sta OPITCH,x
        lda OCOOL,x             ; fire?
        bne @nf
        lda tdots+5
        bpl @nf
        LDK DZF
        LDT tdots
        jsr cls
        bne @nf
        LDT tdots+2
        jsr cls
        bne @nf
        LDK FIRERANGE
        .repeat 3, c
        LDT px+2*c
        jsr absge
        bcs @nf
        .endrepeat
        ldx mobj
        lda #COOL0
        sta OCOOL,x
        sec
        lda energy
        sbc #DMG
        bcs :+
        lda #0
:       sta energy
        lda #2
        sta flash
        HUDNOW
@nf:    rts

; ---------------------------------------------------------------------------
; Drawing the combat

; an exploding object's vertices farther out: t16 = (xk * t16 >> 8) << 3
expand: lda xk
        beq @r
        jsr mset
        jsr mshift
        .repeat 3
        asl t16
        rol t16+1
        .endrepeat
@r:     rts

allvis: ldx fbase               ; every face of the model drawn
        ldy nf
        lda #1
:       sta FVIS,x
        inx
        dey
        bne :-
        rts

; an exploding object's edges: the middle quarter of each
.macro FRAG dst, num            ; dst = PA + (num * (PB - PA)) >> 3, x and y
        .repeat 2, j
        sec
        lda PB+2*j
        sbc PA+2*j
        sta t16
        lda PB+2*j+1
        sbc PA+2*j+1
        sta t16+1
        lda t16                 ; tf = 2d or 4d
        asl
        sta tf
        lda t16+1
        rol
        sta tf+1
  .if num = 5
        asl tf
        rol tf+1
  .endif
        clc
        lda tf
        adc t16
        sta t16
        lda tf+1
        adc t16+1
        .repeat 3
        cmp #$80
        ror
        ror t16
        .endrepeat
        sta t16+1
        clc
        lda PA+2*j
        adc t16
        sta dst+2*j
        lda PA+2*j+1
        adc t16+1
        sta dst+2*j+1
        .endrepeat
.endmacro

shards: ldx ebase
        lda ne
        sta cur
@e:     stx eidx
        ldy E1,x
        lda SXL,y
        sta PA
        lda SXH,y
        sta PA+1
        lda SYL,y
        sta PA+2
        lda SYH,y
        sta PA+3
        ldy E2,x
        lda SXL,y
        sta PB
        lda SXH,y
        sta PB+1
        lda SYL,y
        sta PB+2
        lda SYH,y
        sta PB+3
        FRAG P1, 3
        FRAG P2, 5
        lda P1
        sta sx
        lda P1+1
        sta sx+1
        lda P1+2
        sta sy
        lda P1+3
        sta sy+1
        jsr scode
        sta c1
        lda P2
        sta sx
        lda P2+1
        sta sx+1
        lda P2+2
        sta sy
        lda P2+3
        sta sy+1
        jsr scode
        sta c2
        and c1
        bne @p
        lda c1
        ora c2
        bne :+
        jsr raster
        jmp @p
:       jsr clipline
@p:     PUMPQ
        ldx eidx
        inx
        dec cur
        beq :+
        jmp @e
:       rts

; the sight, always, and the laser's two beams when it fires
.macro PSET pp, xv, yv
        lda #<(xv)
        sta pp
        lda #>(xv)
        sta pp+1
        lda #<(yv)
        sta pp+2
        lda #>(yv)
        sta pp+3
.endmacro

sights: ldx #NCROSS-1
@c:     lda CRC,x
        clc
        adc #BUFP
        sta ptr+1
        lda half
        sta ptr
        ldy CRR,x
        lda (ptr),y
        ora CRB,x
        sta (ptr),y
        dex
        bpl @c
        lda lasnow
        beq @r
        PSET P1, LAX0, LAY0
        PSET P2, LBX0, LBY0
        jsr raster
        PSET P1, LAX1, LAY0
        PSET P2, LBX1, LBY0
        jsr raster
@r:     lda VDC_A
        and #$20
        bne :+
        rts
:       jmp pump

; the diff's fixed areas: the sight's, and the laser's if it is drawn now
; or was a frame ago (called at the end of rects)
fixrects:
        lda #CY-5
        sta tmp
        lda #CY+5
        sta tmp2
        lda #CRC0
        ldx #CRC1
        jsr addrect
        lda lasnow
        ora lasold
        beq :+
        lda #LBY0
        sta tmp
        lda #VIEWH-1
        sta tmp2
        lda #LAX0 >> 3
        ldx #LAX1 >> 3
        jsr addrect
:       lda lasnow
        sta lasold
        rts

; a hit: the screen reversed for a frame (VDC register 24, bit 6)
doflash:
        lda flash
        beq @r
        dec flash
        lda flash
        beq @off
        lda r24
        ora #$40
        bne @set
@off:   lda r24
@set:   ldx #24
        jmp vdcw
@r:     rts
