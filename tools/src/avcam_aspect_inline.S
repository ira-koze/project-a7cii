.section .text.inline, "ax"
.align 2
.globl avcam_aspect_patch
avcam_aspect_patch:
    tst   w21, #0x1f
    b.ne  AV_RET6
    lsr   w8, w21, #5
    cmp   w8, #120
    b.eq  AV_RET2
    cmp   w8, #144
    b.eq  AV_RET2
    sub   w8, w8, #40
    cmp   w8, #63
    b.hi  AV_RET6
    movz  x9, #0x0401
    movk  x9, #0x0108, lsl #32
    movk  x9, #0x0004, lsl #48
    lsr   x9, x9, x8
    tbnz  x9, #0, AV_RET2
    b     AV_RET6
