/*
 * ff60p_0820_tramps.S — Register-exact ARMv7-R Thumb-2 trampolines for shared Wave 15.1 0x0820 driver
 * Linked into verified pure-zero RX cave 0x00c2f5c0..0x00c2fc40 (1664 B) in Ver. 2.01 cpapp-b.bin.
 *
 * Wave 15.1 additions:
 *   - Updated tramp_build_rec shadow_dp address to 0x00117140 (64B-aligned W15_ADDR_STATE)
 *   - Added tramp_dfe_get (0x00873fb0) & tramp_dfe_ptr (0x00874094) for Camera::DFECore::DfeCoreCtrl!
 * ZERO overlap with Wave 14/15 og_multi, evffill, xpan_cp, or film_rolls.
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

/* 1. DrvParam_find_idx @ 0x0098df72 (stock: ldr r2,[r0,#4]; cbz r2,#0x98df8e) */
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
    b.w     sym_find_idx_cont      /* 0x0098df77 */
2:
    b.w     sym_find_idx_notfound  /* 0x0098df8f */

/* 2. vtable+0x18 get_record @ 0x0098cd86 (stock: mov r3,r0; movs r0,#0) */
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
    b.w     sym_vt18_cont          /* 0x0098cd8b */

/* 3. vtable+0x1c get_record_or_def @ 0x0098cd9e (stock: mov r3,r0; movw r0,#0xac7c) */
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
    b.w     sym_vt1c_cont          /* 0x0098cda5 */

/* 4. vtable+0x20 get_hv @ 0x0098cdbe (stock: mov r3,r0; movw r0,#0xaf5c) */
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
    b.w     sym_vt20_cont          /* 0x0098cdc5 */

/* 5. vtable+0x24 get_tblB @ 0x0098cde4 (stock: mov r3,r0; movw r0,#0xaf8c) */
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
    b.w     sym_vt24_cont          /* 0x0098cdeb */

/* 6. vtable+0x0c build_record @ 0x0039c468 (stock: push {r4-r7,lr}; add r7,sp,#0xc) */
.section .text.tramp_build_rec, "ax", %progbits
.global tramp_build_rec
.thumb_func
tramp_build_rec:
    cmp     r3, #30
    bne     1f
    movw    r12, #0x7140           /* &st->shadow_dp @ 0x00117140 (64B-aligned!) */
    movt    r12, #0x0011
    mov     r0, r12
1:
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_build_rec_cont     /* 0x0039c46d */

/* 7. otp_hv @ 0x0098d2b6 (stock: push {r4-r7,lr}; add r7,sp,#0xc) */
.section .text.tramp_otp_hv, "ax", %progbits
.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    cmp     r1, #30
    it      eq
    bxeq    lr
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_otp_hv_cont        /* 0x0098d2bb */

/* 8. gpio_idx @ 0x0098d7d4 (replaces bl #0x98df72) */
.section .text.tramp_gpio_find, "ax", %progbits
.global tramp_gpio_find
.thumb_func
tramp_gpio_find:
    push    {r4, lr}
    bl      sym_find_idx_entry     /* 0x0098df73 */
    cmp     r0, #30
    bne     1f
    movw    r4, #0x7040            /* cfg @ 0x00117040; +2 = alias_idx */
    movt    r4, #0x0011
    ldrb    r0, [r4, #2]
1:
    pop     {r4, pc}

/* 9. WriteSPI @ 0x0098c806 (stock: movw r0,#0xdcb0; movt r0,#0x10f) */
.section .text.tramp_write_spi, "ax", %progbits
.global tramp_write_spi
.thumb_func
tramp_write_spi:
    cmp     r1, #30
    beq     w15_write_spi30
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont     /* 0x0098c80f */

/* 10. IsColChanged @ 0x0098ca4c (stock: ldrb r0,[r2]; movw r2,#0xe8e0) */
.section .text.tramp_is_col_chg, "ax", %progbits
.global tramp_is_col_chg
.thumb_func
tramp_is_col_chg:
    mov     r0, r1                 /* arg0 = p_b (r1), arg1 = p_a (r2) */
    mov     r1, r2
    b       w15_is_col_changed

/* 11. CamCore_Routing @ 0x00273a3c (stock: movw r1,#0x5020) */
.section .text.tramp_cc_route, "ax", %progbits
.global tramp_cc_route
.thumb_func
tramp_cc_route:
    cmp.w   r0, #0x0820
    bne     1f
    movw    r1, #0x7040            /* cfg @ 0x00117040; +1 = is_dual_core */
    movt    r1, #0x0011
    ldrb    r1, [r1, #1]
    cmp     r1, #0
    bne     2f
    b.w     sym_cc_route_single    /* 0x00273b63 */
2:
    b.w     sym_cc_route_dual      /* 0x00273b53 */
1:
    movw    r1, #0x5020
    b.w     sym_cc_route_cont      /* 0x00273a41 */

/* 12. CamCore_Head @ 0x002731f8 (stock: ldr r1,[r0]; movw r2,#0x5020) — 24 B before og_multi! */
.section .text.tramp_cc_head, "ax", %progbits
.global tramp_cc_head
.thumb_func
tramp_cc_head:
    ldr     r1, [r0]
    cmp.w   r1, #0x0820
    beq     w15_get_camcore_head
    movw    r2, #0x5020
    b.w     sym_cc_head_cont       /* 0x002731ff */

/* 13. CamCore_ZAF @ 0x002736b8 (stock: ldr r1,[r0]; movw r2,#0x501f) */
.section .text.tramp_cc_zaf, "ax", %progbits
.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    ldr     r1, [r0]
    cmp.w   r1, #0x0820
    beq     w15_get_camcore_zaf
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont        /* 0x002736bf */

/* 14. SelectSensorMode_4K60p_50p @ 0x00b29ab0 (stock: push {r4-r7,lr}; add r7,sp,#0xc) */
.section .text.tramp_sel_4k60, "ax", %progbits
.global tramp_sel_4k60
.thumb_func
tramp_sel_4k60:
    cmp     r1, #3                 /* size_class == 3 (4K) */
    bne     1f
    cmp     r2, #0                 /* normal Movie (not special S&Q) */
    bne     1f
    cmp     r3, #2                 /* not special 0x2820 */
    beq     1f
    push    {r0, r1, r2, r3, r12, lr}
    bl      w15_should_override_ff
    cmp     r0, #0
    pop     {r0, r1, r2, r3, r12, lr}
    it      ne
    movne   r0, #0                 /* force is_apsc = 0 -> native 0x0820 selection! */
1:
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_sel_4k60_cont      /* 0x00b29ab5 */

/* 15. DfeCoreCtrl::GetDrvParam @ 0x00873fb0 (stock: push {r4,r5,r7,lr}; add r7,sp,#8)
 *     Args: r0=this, r1=slot (0=main), r2=&mode_id, r3=out_24b -> returns 0 on success */
.section .text.tramp_dfe_get, "ax", %progbits
.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cmp     r1, #0
    bne     1f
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
    b.w     sym_dfe_get_cont       /* 0x00873fb5 */

/* 16. DfeCoreCtrl::GetDrvParamPtr @ 0x00874094 (stock: push {r7,lr}; mov r7,sp)
 *     Args: r0=this, r1=slot (0=main), r2=&mode_id -> returns const DfeEntry* */
.section .text.tramp_dfe_ptr, "ax", %progbits
.global tramp_dfe_ptr
.thumb_func
tramp_dfe_ptr:
    cmp     r1, #0
    bne     1f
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
    b.w     sym_dfe_ptr_cont       /* 0x00874099 */
