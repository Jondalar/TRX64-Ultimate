; SPDX-License-Identifier: GPL-3.0-or-later
; One write to the REU's command register ($DF01) starts one transfer: a stash of 8 bytes (command $90: execute,
; without autoload) at 64 different phases against the PHI2 cycle and the raster, the delay before the write is
; d NOPs (d = 0..63). After a transfer without autoload the C64 address ($DF02/$DF03) stands behind the block,
; BUF + 8. A second transfer started by the same write (the registers then say "one byte, at the next
; addresses") leaves it at BUF + 9. $C200+d counts the stashes of delay d that did not leave BUF + 8;
; $C120 = the low byte read at the last mismatch, $C122 its d. $C100 = 1 when done.
; The screen stays on: the second transfer needs the write in the cycle in which BA goes low (a badline).
; CTL = 1 is the bench's control: the program itself writes the command a second time, which is what the fault
; does, so every stash has to be counted (REPS each delay).
REPS = 100
CTL  = 0
BUF  = $C400
*=$C000
        sei
        lda #0
        sta $C100
        sta $DF09          ; no interrupt
        sta $DF0A          ; both addresses count
        ldy #0
dloop   sty $C110
        ; patch the JSR target: sled_end - d
        sec
        lda #<sled_end
        sbc $C110
        sta jt1+1
        lda #>sled_end
        sbc #0
        sta jt1+2
        lda #0
        sta $C111          ; mismatches for this d
        ldx #REPS
rep     lda #<BUF
        sta $DF02
        lda #>BUF
        sta $DF03
        lda #0
        sta $DF04
        sta $DF05
        sta $DF06
        sta $DF08
        lda #8
        sta $DF07
        lda #$90
jt1     jsr $0000
        sta $DF01          ; the transfer runs here: the CPU goes on behind it
        .if CTL
        sta $DF01          ; the control: a second transfer, of one byte
        .fi
        lda $DF02
        cmp #<(BUF+8)
        beq ok
        sta $C120
        sty $C122
        inc $C111
ok      dex
        bne rep
        lda $C111
        sta $C200,y
        iny
        cpy #64
        bne dloop
        lda #1
        sta $C100
        cli
        rts
        .fill 64,$EA
sled_end rts
