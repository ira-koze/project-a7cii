/*
 * ff60p_0820_tramps.S — Register-exact ARMv7-R Thumb-2 trampolines (Gate 2D-Fixed)
 * Linked into verified pure-zero RX cave 0x00c2f5c0..0x00c2fc40 (1664 B) in Ver. 2.01 cpapp-b.bin.
 *
 * Hardening vs Wave 15.1:
 *   - Adds defensive cbz r2, 1f null guards before ldr r12, [r2] in tramp_dfe_get (0x00873fb0)
 *     and tramp_dfe_ptr (0x00874094), plus cbz r3, 1f in tramp_dfe_get.
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

.section .text.tramp_find_idx, "ax", %progbits
.global tramp_find_idx
.thumb_func
tramp_find_idx:
    cmp.w   r1, #0x0820
    bne     1f
    push    {r0, r1, r2, r3, r12, lr}
    bl      w15_is_enabled
    cmp     r0, #0
    pop     {r0, r1, r2, r3, r12, lr}
    beq     1f
    movs    r0, #30
    bx      lr
1:
    ldr     r2, [r0, #4]
    cmp     r2, #0
    beq     2f
    b.w     sym_find_idx_cont
2:
    b.w     sym_find_idx_notfound

.section .text.tramp_vt18, "ax", %progbits
.global tramp_vt18
.thumb_func
tramp_vt18:
    cmp     r1, #30
    bne     1f
    cmp     r2, #0
    beq     2f
    movs    r0, #0
    bx      lr
2:
    b       w15_get_rec30
1:
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.section .text.tramp_vt1c, "ax", %progbits
.global tramp_vt1c
.thumb_func
tramp_vt1c:
    cmp     r1, #30
    bne     1f
    cmp     r2, #0
    beq     w15_get_rec30
1:
    mov     r3, r0
    movw    r0, #0xac7c
    b.w     sym_vt1c_cont

.section .text.tramp_vt20, "ax", %progbits
.global tramp_vt20
.thumb_func
tramp_vt20:
    cmp     r1, #30
    bne     1f
    cmp     r2, #0
    beq     w15_get_hv30
1:
    mov     r3, r0
    movw    r0, #0xaf5c
    b.w     sym_vt20_cont

.section .text.tramp_vt24, "ax", %progbits
.global tramp_vt24
.thumb_func
tramp_vt24:
    cmp     r1, #30
    bne     1f
    cmp     r2, #0
    beq     w15_get_tblb30
1:
    mov     r3, r0
    movw    r0, #0xaf8c
    b.w     sym_vt24_cont

.section .text.tramp_build_rec, "ax", %progbits
.global tramp_build_rec
.thumb_func
tramp_build_rec:
    cmp     r3, #30
    bne     1f
    movw    r12, #0x7140
    movt    r12, #0x0011
    mov     r0, r12
1:
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_build_rec_cont

.section .text.tramp_otp_hv, "ax", %progbits
.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    cmp     r1, #30
    it      eq
    bxeq    lr
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_otp_hv_cont

.section .text.tramp_gpio_find, "ax", %progbits
.global tramp_gpio_find
.thumb_func
tramp_gpio_find:
    push    {r4, lr}
    bl      sym_find_idx_entry
    cmp     r0, #30
    bne     1f
    movw    r4, #0x7040
    movt    r4, #0x0011
    ldrb    r0, [r4, #2]
1:
    pop     {r4, pc}

.section .text.tramp_write_spi, "ax", %progbits
.global tramp_write_spi
.thumb_func
tramp_write_spi:
    cmp     r1, #30
    beq     w15_write_spi30
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont

.section .text.tramp_is_col_chg, "ax", %progbits
.global tramp_is_col_chg
.thumb_func
tramp_is_col_chg:
    mov     r0, r1
    mov     r1, r2
    b       w15_is_col_changed

.section .text.tramp_cc_route, "ax", %progbits
.global tramp_cc_route
.thumb_func
tramp_cc_route:
    cmp.w   r0, #0x0820
    bne     1f
    movw    r1, #0x7040
    movt    r1, #0x0011
    ldrb    r1, [r1, #1]
    cmp     r1, #0
    bne     2f
    b.w     sym_cc_route_single
2:
    b.w     sym_cc_route_dual
1:
    movw    r1, #0x5020
    b.w     sym_cc_route_cont

.section .text.tramp_cc_head, "ax", %progbits
.global tramp_cc_head
.thumb_func
tramp_cc_head:
    ldr     r1, [r0]
    cmp.w   r1, #0x0820
    beq     w15_get_camcore_head
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.section .text.tramp_cc_zaf, "ax", %progbits
.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    ldr     r1, [r0]
    cmp.w   r1, #0x0820
    beq     w15_get_camcore_zaf
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.section .text.tramp_sel_4k60, "ax", %progbits
.global tramp_sel_4k60
.thumb_func
tramp_sel_4k60:
    cmp     r1, #3
    bne     1f
    cmp     r2, #0
    bne     1f
    cmp     r3, #2
    beq     1f
    push    {r0, r1, r2, r3, r12, lr}
    bl      w15_should_override_ff
    cmp     r0, #0
    pop     {r0, r1, r2, r3, r12, lr}
    it      ne
    movne   r0, #0
1:
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_sel_4k60_cont

.section .text.tramp_dfe_get, "ax", %progbits
.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cmp     r1, #0
    bne     1f
    cbz     r2, 1f
    cbz     r3, 1f
    ldr     r12, [r2]
    cmp.w   r12, #0x0820
    bne     1f
    push    {r0, r1, r2, r3, r12, lr}
    mov     r0, r3
    bl      w15_dfe_get
    cmp     r0, #0
    pop     {r0, r1, r2, r3, r12, lr}
    bne     1f
    movs    r0, #0
    bx      lr
1:
    push    {r4, r5, r7, lr}
    add     r7, sp, #8
    b.w     sym_dfe_get_cont

.section .text.tramp_dfe_ptr, "ax", %progbits
.global tramp_dfe_ptr
.thumb_func
tramp_dfe_ptr:
    cmp     r1, #0
    bne     1f
    cbz     r2, 1f
    ldr     r12, [r2]
    cmp.w   r12, #0x0820
    bne     1f
    push    {r0, r1, r2, r3, r12, lr}
    bl      w15_dfe_ptr
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, r12, lr}
    it      ne
    bxne    lr
1:
    push    {r7, lr}
    mov     r7, sp
    b.w     sym_dfe_ptr_cont
