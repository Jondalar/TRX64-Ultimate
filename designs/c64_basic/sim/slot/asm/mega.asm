; SPDX-License-Identifier: GPL-3.0-or-later
; T16 bench: a C64MegaCart saving into its flash (issue #75). $DF00 = $C0 opens a window for writes: the cart pulls GAME low
; only while the CPU writes with A15 high. From RAM: the RAM below $E000 is filled, 256 bytes go through $E100, a command
; byte to $EAAA; then the flash is read at $8100 (8K) and the RAM below the KERNAL with $01 = $35.
;   $C000-$C0FF flash read back, $C200-$C2FF RAM $E100-$E1FF after the writes, $C300 RAM $EAAA, $C301 loop counter, $C302 $AA done
        * = $8000
        .word start, start
        .byte $c3, $c2, $cd, $38, $30
start   sei
        cld
        lda #$2f
        sta $00
        lda #$37
        sta $01
        ldx #0
-       lda stage,x
        sta $0400,x
        inx
        bne -
        jmp $0400
stage   .logical $0400
        lda #$77
        ldx #0
-       sta $e100,x
        inx
        bne -
        sta $eaaa
        lda #$1b                ; the screen on: badlines and VIC fetches between the writes
        sta $d011
        lda #$02
        sta $de00
        lda #$c0
        sta $df00
        lda #$aa
        sta $eaaa
        ldx #0
-       txa
        eor #$5a
        sta $e100,x
        inx
        bne -
        lda #$00
        sta $df00
        ldx #0
-       lda $8100,x
        sta $c000,x
        inx
        bne -
        lda #$35
        sta $01
        ldx #0
-       lda $e100,x
        sta $c200,x
        inx
        bne -
        lda $eaaa
        sta $c300
        lda #$37
        sta $01
        lda #$aa
        sta $c302
-       inc $c301
        jmp -
        .endlogical
        .fill $a000 - *, $ff
