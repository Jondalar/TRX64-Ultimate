; SPDX-License-Identifier: GPL-3.0-or-later
; U26 board test (docs/specs/U26-protopad.md §5 P4): the USB pad as a Protopad. Every frame, with interrupts off:
;   - native mode on port 2 ($DC00/$DC02) with the Protopad Developer Guide 2.2's fast routine (3.2.2.2), and the same on port 1
;     ($DC01/$DC03, port A all inputs meanwhile);
;   - the five joystick lines of both ports as a plain read;
;   - POTX/POTY with PA6 set and with PA7 set (the paddle select; which one is which port is not claimed here), each after a wait of
;     more than two 512-cycle POT updates.
; Screen: per port NATIVE YES/NO and the 12 buttons (reversed = pressed, read as 0); JOY2/JOY1 the lines in hex (0 = pressed); PA6/PA7
; the POT values in hex ($FF = released).
; Build: 64tass -a -o protopad.prg protopad.asm
        .enc "screen"          ; 64tass: lower-case letters are the screen codes $01-$1A (upper-case text in the upper-case set)
*=$0801
        .word next, 10
        .byte $9e
        .text "2064"
        .byte 0
next    .word 0

*=$0810
scr     = $0400
start   sei
        lda #$7f
        sta $dc0d              ; CIA 1: no interrupts, so the KERNAL's keyboard scan never writes $DC00 in between
        lda $dc0d
        lda #0
        sta $d020
        sta $d021
        ldx #0
cls     lda #$20
        sta scr,x
        sta scr+$100,x
        sta scr+$200,x
        sta scr+$2e8,x
        lda #1
        sta $d800,x
        sta $d900,x
        sta $da00,x
        sta $dae8,x
        inx
        bne cls
        ldx #title_n-1
-       lda title,x
        sta scr+0*40+0,x
        dex
        bpl -

frame   lda #$fb
-       cmp $d012
        bne -
        ; ---- port 2, native
        jsr read2
        ldy #'2'
        sty pnum
        lda #<(scr+2*40)
        ldx #>(scr+2*40)
        jsr show_port
        ; ---- port 1, native
        jsr read1
        ldy #'1'
        sty pnum
        lda #<(scr+5*40)
        ldx #>(scr+5*40)
        jsr show_port
        ; ---- the joystick lines
        lda #0
        sta $dc02
        sta $dc03
        ldx #lj_n-1
-       lda lj,x
        sta scr+8*40,x
        dex
        bpl -
        lda $dc00
        and #$1f
        ldy #5
        jsr hex8
        lda $dc01
        and #$1f
        ldy #13
        jsr hex8
        ; ---- POT with PA6, then PA7
        lda #$c0
        sta $dc02
        lda #$40
        sta $dc00
        jsr potwait
        lda #<(scr+10*40)
        ldx #>(scr+10*40)
        ldy #'6'
        jsr show_pot
        lda #$80
        sta $dc00
        jsr potwait
        lda #<(scr+11*40)
        ldx #>(scr+11*40)
        ldy #'7'
        jsr show_pot
        lda #0
        sta $dc02
        jmp frame

; the guide's fast routine on port 2: X = 0, Y = 8
read2   ldx #$00
        ldy #$08
        stx $dc00
        lda #$ff
        sta $dc02
        nop
        nop
        lda #$f8
        sta $dc02
        nop
        nop
        nop
        lda $dc00
        sty $dc00              ; clock 1
        and #$07
        bne fail2
        nop
        lda $dc00
        stx $dc00              ; clock 2
        asl
        asl
        asl
        eor $dc00
        sty $dc00              ; clock 3
        sta b1
        nop
        lda $dc00
        stx $dc00              ; clock 4
        asl
        asl
        asl
        eor $dc00
        sta b2
        stx $dc02
        lda #1
        sta found
        rts
fail2   stx $dc02
        lda #0
        sta found
        rts

; the same on port 1 (CIA port B); port A all inputs, so no key pulls port B
read1   ldx #$00
        ldy #$08
        stx $dc02
        stx $dc01
        lda #$ff
        sta $dc03
        nop
        nop
        lda #$f8
        sta $dc03
        nop
        nop
        nop
        lda $dc01
        sty $dc01              ; clock 1
        and #$07
        bne fail1
        nop
        lda $dc01
        stx $dc01              ; clock 2
        asl
        asl
        asl
        eor $dc01
        sty $dc01              ; clock 3
        sta b1
        nop
        lda $dc01
        stx $dc01              ; clock 4
        asl
        asl
        asl
        eor $dc01
        sta b2
        stx $dc03
        lda #1
        sta found
        rts
fail1   stx $dc03
        lda #0
        sta found
        rts

; one port's line at A/X: "PORT n NATIVE YES" or "... NO " (n = pnum), then on the next line the 12 buttons, reversed when pressed (bit 0)
show_port
        sta $fb
        stx $fc
        ldy #lnat_n-1
-       lda lnat,y
        sta ($fb),y
        dey
        bpl -
        ldy #5
        lda pnum
        sta ($fb),y
        ldx #0
        ldy #lnat_n
        lda found
        beq +
        ldx #3
+       lda yesno,x
        sta ($fb),y
        iny
        inx
        lda yesno,x
        sta ($fb),y
        iny
        inx
        lda yesno,x
        sta ($fb),y
        lda $fb                ; the buttons one line further
        clc
        adc #40
        sta $fb
        bcc +
        inc $fc
+       lda b1
        sta bits
        lda b2
        sta bits+1
        ldx #0                 ; button 0..11
        ldy #0                 ; screen column
btn     txa
        asl
        sta t                  ; label offset
        lda #0
        sta inv
        lda found
        beq +
        txa
        cmp #6
        bcs b2bit
        lda bits               ; buttons 0..5 = b1 bits 5..0
        jmp chk
b2bit   lda bits+1             ; buttons 6..11 = b2 bits 5..0
chk     and mask,x
        bne +
        lda #$80
        sta inv
+       stx t+1
        ldx t
        lda labels,x
        ora inv
        sta ($fb),y
        iny
        lda labels+1,x
        ora inv
        sta ($fb),y
        iny
        iny
        ldx t+1
        inx
        cpx #12
        bne btn
        rts

; POTX and POTY into the line at A/X, "PAn" with n = Y
show_pot
        sta $fb
        stx $fc
        sty t
        ldy #lpot_n-1
-       lda lpot,y
        sta ($fb),y
        dey
        bpl -
        ldy #2
        lda t
        sta ($fb),y
        lda $d419
        ldy #9
        jsr hexp
        lda $d41a
        ldy #17
        jsr hexp
        rts

; wait more than 2 x 512 cycles
potwait ldx #0
-       nop
        nop
        dex
        bne -
        rts

; A as two hex digits at scr+8*40+Y (hex8) or at ($fb)+Y (hexp)
hex8    pha
        lda #<(scr+8*40)
        sta $fb
        lda #>(scr+8*40)
        sta $fc
        pla
hexp    pha
        lsr
        lsr
        lsr
        lsr
        tax
        lda digits,x
        sta ($fb),y
        iny
        pla
        and #$0f
        tax
        lda digits,x
        sta ($fb),y
        rts

found   .byte 0
pnum    .byte 0
b1      .byte 0
b2      .byte 0
bits    .byte 0, 0
inv     .byte 0
t       .byte 0, 0
mask    .byte $20, $10, $08, $04, $02, $01, $20, $10, $08, $04, $02, $01
labels  .text "b a rtltdnupstser l y x "
digits  .text "0123456789abcdef"
yesno   .text "no yes"
title   .text "u26 protopad test  (reversed = pressed)"
title_n = * - title
lnat    .text "port . native "
lnat_n  = * - lnat
lj      .text "joy2 .. joy1 .."
lj_n    = * - lj
lpot    .text "pa. potx .. poty .."
lpot_n  = * - lpot
