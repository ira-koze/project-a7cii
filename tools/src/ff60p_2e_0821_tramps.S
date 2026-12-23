/*
 * ff60p_2e_0821_tramps.S — Register-exact ARMv7-R Thumb-2 trampolines for Gate 2E (Native 0x0821)
 * Linked into verified pure-zero RX cave 0x00c2f5c0..0x00c2fc40 (1664 B) in Ver. 2.01 cpapp-b.bin.
 *
 * ZERO 0x0820 redirect hooks (NO find_idx, NO build_rec, NO gpio_find, NO cc_route, NO sel_4k60!).
 * Every Native-0x0821 hook gates on w15_is_enabled_raw() (0x00117000 != 0x46460000), falling through
 * transparently to 100% stock 0x0821 when OFF!
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

.section .text.tramps, "ax", %progbits

.global tramp_vt18
.thumb_func
tramp_vt18:
    cmp     r1, #23
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    beq     1f
    b       w15_get_rec_ff
1:
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    cmp     r1, #23
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    beq     1f
    b       w15_get_rec_ff
1:
    mov     r3, r0
    movw    r0, #0xac7c
    b.w     sym_vt1c_cont

.global tramp_vt20
.thumb_func
tramp_vt20:
    cmp     r1, #23
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    beq     1f
    b       w15_get_hv_ff
1:
    mov     r3, r0
    movw    r0, #0xaf5c
    b.w     sym_vt20_cont

.global tramp_vt24
.thumb_func
tramp_vt24:
    cmp     r1, #23
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    beq     1f
    b       w15_get_tblb_ff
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
    bl      w15_is_enabled_raw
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
    cmp     r1, #23
    bne     1f
    push    {r0, r1, r2, r3, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    beq     2f
    pop     {r0, r1, r2, r3, lr}
    b       w15_write_spi_ff
2:
    bl      w15_mark_spi_stock_0821
    pop     {r0, r1, r2, r3, lr}
1:
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont

.global tramp_is_col_chg
.thumb_func
tramp_is_col_chg:
    mov     r0, r1
    mov     r1, r2
    b       w15_is_col_changed

.global tramp_slvsec_hold
.thumb_func
tramp_slvsec_hold:
    b       w15_slvsec_hold

.global tramp_slvsec_restart
.thumb_func
tramp_slvsec_restart:
    b       w15_slvsec_restart

.global tramp_is_apsc
.thumb_func
tramp_is_apsc:
    movw    r1, #0x0821
    cmp     r0, r1
    bne     1f
    push    {r0, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    pop     {r0, lr}
    beq     1f
    movs    r0, #0
    bx      lr
1:
    mov     r1, r0
    cmp.w   r1, #0x4000
    b.w     sym_is_apsc_cont

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    ldr     r1, [r0]
    movw    r2, #0x0821
    cmp     r1, r2
    bne     1f
    push    {r0, r1, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    pop     {r0, r1, lr}
    beq     1f
    b       w15_get_camcore_head
1:
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    ldr     r1, [r0]
    movw    r2, #0x0821
    cmp     r1, r2
    bne     1f
    push    {r0, r1, lr}
    bl      w15_is_enabled_raw
    cmp     r0, #0
    pop     {r0, r1, lr}
    beq     1f
    b       w15_get_camcore_zaf
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cmp     r1, #0
    bne     1f
    cbz     r2, 1f
    cbz     r3, 1f
    ldr     r12, [r2]
    sub.w   r12, r12, #0x0800
    cmp     r12, #0x21
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r0, r3
    bl      w15_dfe_get
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    bne     1f
    movs    r0, #0
    bx      lr
1:
    push    {r4, r5, r7, lr}
    add     r7, sp, #8
    b.w     sym_dfe_get_cont

.global tramp_dfe_ptr
.thumb_func
tramp_dfe_ptr:
    cmp     r1, #0
    bne     1f
    cbz     r2, 1f
    ldr     r12, [r2]
    sub.w   r12, r12, #0x0800
    cmp     r12, #0x21
    bne     1f
    push    {r0, r1, r2, r3, lr}
    bl      w15_dfe_ptr
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
1:
    push    {r7, lr}
    mov     r7, sp
    b.w     sym_dfe_ptr_cont
