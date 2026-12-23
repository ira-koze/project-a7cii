/*
 * gate3_pal50_12b_cp_tramps.S — ARMv7-R Thumb-2 trampolines for Wave 24 Mode 2 (Gate 3 Mode B PAL 50p 12-bit 2.40:1)
 * Linked contiguously inside 0x00c2f400..0x00c2fe20 (2592 B; strictly < evffill_c2_v1 @ 0x00c2fe30!).
 *
 * Strictly zero overlap with evffill_c2_v1, xpan_cp_c2_v1, focusmap_og_c2_v1, cineei_cp_c2_v1!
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
    cmp     r1, #23             /* G3P5_IDX_0821 = 23 */
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r0, r12
    bl      g3p5_gate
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
    bne.w   g3p5_sync_shadow
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r3, lr
    bl      vt_chk_spi
    mov     lr, r3
    bne.w   g3p5_sync_shadow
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
    bl      g3p5_gate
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
    bl      g3p5_write_spi_dispatch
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
    bl      g3p5_gate
    cmp     r0, #0
    pop     {r0, lr}
    beq     1f
    movs    r0, #0              /* 92.1%-FF unbinned -> Full-Frame (is_apsc = 0)! */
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
    bl      g3p5_gate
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
    b.w     g3p5_get_cc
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
    b.w     g3p5_get_cc
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, lr}
    bl      g3p5_dfe_common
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
    bl      g3p5_dfe_common
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
    push    {r7, lr}
    mov     r7, sp
    b.w     sym_dfe_ptr_cont

/* =========================================================================
 * PAL 50p Selector Isolation, SyncRCCalc (3840x1600), and Stage-2 Aspect (12:5)
 * ========================================================================= */
.section .text.tramps_hi, "ax", %progbits

/* Hooks @ 0x00b29b5c & 0x00b29b70 (50p/59.94p 4K -> 0x0821): set in_pal50 = (is_pal && enabled)! */
.global tramp_sel_50p_a
.thumb_func
tramp_sel_50p_a:
    push    {r0, r2, r3, ip, lr}
    movs    r0, #1
    bl      g3p5_set_in_pal50
    pop     {r0, r2, r3, ip, lr}
    movw    r1, #0x0821
    movw    r6, #0x0821
    b.w     sym_sel_50p_a_cont

.global tramp_sel_50p_b
.thumb_func
tramp_sel_50p_b:
    push    {r0, r2, r3, ip, lr}
    movs    r0, #1
    bl      g3p5_set_in_pal50
    pop     {r0, r2, r3, ip, lr}
    movw    r1, #0x0821
    movw    r6, #0x0821
    b.w     sym_sel_50p_b_cont

/* Hooks @ 0x004c01cc & 0x004c02a4 (25p/30p APS-C 4K -> 0x0821): clear in_pal50 = 0 (25p APS-C stays Stock S35!) */
.global tramp_sel_25p_a
.thumb_func
tramp_sel_25p_a:
    push    {r0, r2, r3, ip, lr}
    movs    r0, #0
    bl      g3p5_set_in_pal50
    pop     {r0, r2, r3, ip, lr}
    movw    r1, #0x0821
    movw    r6, #0x0821
    b.w     sym_sel_25p_a_cont

.global tramp_sel_25p_b
.thumb_func
tramp_sel_25p_b:
    push    {r0, r2, r3, ip, lr}
    movs    r0, #0
    bl      g3p5_set_in_pal50
    pop     {r0, r2, r3, ip, lr}
    movw    r1, #0x0821
    movw    r6, #0x0821
    b.w     sym_sel_25p_b_cont

/* SyncRCCalc hook @ 0x004d442c (clobbers only r0; preserves r1..r12; returns to 0x004d4430):
 * Active STRICTLY ONLY for PAL 50p (Fr <= 1 && is_pal == 1), 4K (size_enum == 3), non-S&Q/TL, and enabled -> 3840x1600!
 * Leaves NTSC 59.94p (is_pal == 0), PAL 25p, 24p/30p, HD, S&Q/TL, and OFF 100% stock! */
.global tramp_syncrc_g3p5
.thumb_func
tramp_syncrc_g3p5:
    push    {r1}
    ldr.w   r1, [r6, #0x88]     /* Fr: 0=50p/60p, 1=50i/60i */
    cmp     r1, #1
    bhi     1f
    ldr.w   r1, [r6, #0x94]     /* size_enum == 3 (4K) */
    cmp     r1, #3
    bne     1f
    ldr.w   r1, [r8, #0x0c]
    ldr.w   r1, [r1, #0xb98]
    and     r1, r1, #7
    cmp     r1, #2              /* S&Q */
    beq     1f
    cmp     r1, #4              /* Time-Lapse */
    beq     1f
    cmp     r1, #6              /* S&Q variant */
    beq     1f
    push    {r0, r2, r3, ip, lr}
    bl      g3p5_is_pal_enabled
    cmp     r0, #0
    pop     {r0, r2, r3, ip, lr}
    beq     1f
    movw    r0, #3840
    movt    r0, #1600
1:
    pop     {r1}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Stage-2 Aspect wrap @ 0x004d4db6 (tail-calls 0x00b392a4):
 * Active STRICTLY ONLY for PAL 50p 4K (Fr <= 1 && is_pal == 1 && size_enum == 3 && aspect_enum == 0), non-S&Q/TL!
 * Scales (16, 9) -> (12, 5); Active IBIS H -> (H * 20 + 13) / 27! */
.global tramp_aspect_g3p5
.thumb_func
tramp_aspect_g3p5:
    push    {r0, r1, r2, r3, lr}
    ldr.w   r0, [fp, #0x88]     /* Fr */
    cmp     r0, #1
    bhi     9f
    ldr.w   r0, [fp, #0x94]     /* size_enum == 3 (4K) */
    cmp     r0, #3
    bne     9f
    ldr.w   r0, [fp, #0x9c]     /* aspect_enum == 0 (16:9 Movie) */
    cmp     r0, #0
    bne     9f
    ldr.w   r1, [sp, #0x30]     /* orig [sp,#0x1c] + 20 B push */
    ldr.w   r1, [r1, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    and     r0, r0, #7
    cmp     r0, #2
    beq     9f
    cmp     r0, #4
    beq     9f
    cmp     r0, #6
    beq     9f
    bl      g3p5_is_pal_enabled
    cmp     r0, #0
    beq     9f
    ldrh.w  r1, [sp, #0xdc]     /* orig [sp,#0xc8] + 20 B push */
    ldrh.w  r0, [sp, #0xde]     /* orig [sp,#0xca] + 20 B push */
    cmp     r1, #16
    bne     1f
    cmp     r0, #9
    bne     1f
    movs    r1, #12
    movs    r0, #5
    strh.w  r1, [sp, #0xdc]
    strh.w  r0, [sp, #0xde]
    b       9f
1:
    movs    r2, #20
    muls    r0, r2, r0
    adds    r0, #13
    movs    r2, #27
    udiv    r0, r0, r2
    strh.w  r0, [sp, #0xde]
9:
    pop     {r0, r1, r2, r3, lr}
    b.w     sym_aspect_call
