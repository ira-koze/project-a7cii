/*
 * ff60p_2f_8lane_tramps.S — Compact ARMv7-R Thumb-2 trampolines for Gate 2F v2 (Native 0x0821 8L, 3-Profile)
 * Linked into verified pure-zero RX cave 0x00c2f5c0..0x00c2fc40 (1664 B) in Ver. 2.01 cpapp-b.bin.
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

.section .text.tramps, "ax", %progbits

.thumb_func
vt_chk_spi:
    mov.w   r12, #1
    b       0f
.thumb_func
vt_chk_act:
    mov.w   r12, #0
0:
    cmp     r1, #23
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r0, r12
    bl      w15_gate
    cmp     r0, #0
    pop     {r0, r1, r2, r3, pc}
1:
    cmp     r0, r0
    bx      lr

.global tramp_vt18
.thumb_func
tramp_vt18:
    mov     r3, lr
    bl      vt_chk_act
    mov     lr, r3
    bne.w   w15_sync_shadow
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r3, lr
    bl      vt_chk_spi
    mov     lr, r3
    bne.w   w15_sync_shadow
    mov     r3, r0
    movw    r0, #0xac7c
    b.w     sym_vt1c_cont

.global tramp_vt20
.thumb_func
tramp_vt20:
    mov     r3, lr
    bl      vt_chk_act
    mov     lr, r3
    beq     1f
    ldrb    r1, [r0, #0xc]
    movw    r0, #0x7558
    movt    r0, #0x0011
    lsls    r1, r1, #31
    it      mi
    addmi   r0, #24
    bx      lr
1:
    mov     r3, r0
    movw    r0, #0xaf5c
    b.w     sym_vt20_cont

.global tramp_vt24
.thumb_func
tramp_vt24:
    mov     r3, lr
    bl      vt_chk_act
    mov     lr, r3
    beq     1f
    movw    r0, #0x7530
    movt    r0, #0x0011
    bx      lr
1:
    mov     r3, r0
    movw    r0, #0xaf8c
    b.w     sym_vt24_cont

.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    cmp     r1, #23
    bne     1f
    push    {r0, r1, r2, r3, lr}
    movs    r0, #0
    bl      w15_gate
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
1:
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_otp_hv_cont

.global tramp_write_spi
.thumb_func
tramp_write_spi:
    push    {r0, r1, r2, r3, lr}
    mov     r0, r1
    bl      w15_write_spi_dispatch
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont

.global tramp_is_apsc
.thumb_func
tramp_is_apsc:
    movw    r1, #0x0821
    cmp     r0, r1
    bne     1f
    push    {r0, lr}
    movs    r0, #0
    bl      w15_gate
    cmp     r0, #0
    pop     {r0, lr}
    beq     1f
    movs    r0, #0
    bx      lr
1:
    mov     r1, r0
    cmp.w   r1, #0x4000
    b.w     sym_is_apsc_cont

.thumb_func
cc_chk_0821:
    ldr     r1, [r0]
    movw    r2, #0x0821
    cmp     r1, r2
    bne     1f
    push    {r0, r1, r3, lr}
    movs    r0, #0
    bl      w15_gate
    cmp     r0, #0
    pop     {r0, r1, r3, pc}
1:
    cmp     r0, r0
    bx      lr

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    mov     r3, lr
    bl      cc_chk_0821
    mov     lr, r3
    beq     1f
    movs    r1, #0
    b.w     w15_get_cc
1:
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    mov     r3, lr
    bl      cc_chk_0821
    mov     lr, r3
    beq     1f
    movs    r1, #1
    b.w     w15_get_cc
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, lr}
    bl      w15_dfe_common
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    beq     1f
    movs    r0, #0
    bx      lr
1:
    push    {r4, r5, r7, lr}
    add     r7, sp, #8
    b.w     sym_dfe_get_cont

.global tramp_dfe_ptr
.thumb_func
tramp_dfe_ptr:
    push    {r0, r1, r2, r3, lr}
    movs    r3, #0
    bl      w15_dfe_common
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
    push    {r7, lr}
    mov     r7, sp
    b.w     sym_dfe_ptr_cont
