; SPDX-License-Identifier: GPL-3.0-or-later
; U36 (VICE zero_store): a CPU write to $00/$01 goes into the 6510's port; RAM underneath takes the byte the
; bus holds from phi1, the VIC's fetch. DEN off, so the phi1 bytes are known (as openbus.asm.tpl): idle accesses
; $3FFF = $5C, the refresh reads $3F00+n = $11, the sprite pointers $07F8+n = $22. The bench puts $A5 into RAM
; $0000/$0001 first (the second port); the program writes $2F to $00 and $37 to $01 (the port's values after the
; KERNAL's reset), then sets $C0FF.
*=$C000
        sei
        lda #$0B
        sta $D011               ; DEN off
        lda #$00
        sta $D015
        ldx #0
fill    lda #$11
        sta $3F00,x
        inx
        bne fill
        lda #$5C
        sta $3FFF
        ldx #7
ptr     lda #$22
        sta $07F8,x
        dex
        bpl ptr
        ldy #3                  ; DEN is taken at line $30 of a frame: wait for three frames
frame   lda $D012
        cmp #$F0
        bne frame
f2      lda $D012
        cmp #$F0
        beq f2
        dey
        bne frame
        lda #$2F
        sta $00
        lda #$37
        sta $01
        lda #1
        sta $C0FF
        jmp *
