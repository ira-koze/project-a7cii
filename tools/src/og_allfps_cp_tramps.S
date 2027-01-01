/*
 * og_allfps_cp_tramps.S — Compact ARMv7-R Thumb-2 trampolines for Wave 30 Unified All-FPS Open Gate (og_allfps_cp_c2_v1)
 * Linked contiguously inside 0x00C2F400..0x00C2FD80 (2,432 B; strictly < af_spot_custom_cp @ 0x00C2FD98 & evffill @ 0x00C2FE30!).
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

.section .text.tramps, "ax", %progbits

.thumb_func
vt_common:
    push    {r0, r1, r2, r3, r12, lr}
    bl      afps_vt_dispatch
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, r12, pc}

.global tramp_vt18
.thumb_func
tramp_vt18:
    mov     r12, lr
    movs    r3, #0
    bl      vt_common
    mov     lr, r12
    it      ne
    bxne    lr
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r12, lr
    movs    r3, #1
    bl      vt_common
    mov     lr, r12
    it      ne
    bxne    lr
    mov     r3, r0
    movw    r0, #0xac7c
    b.w     sym_vt1c_cont

.global tramp_vt20
.thumb_func
tramp_vt20:
    mov     r12, lr
    movs    r3, #2
    bl      vt_common
    mov     lr, r12
    it      ne
    bxne    lr
    mov     r3, r0
    movw    r0, #0xaf5c
    b.w     sym_vt20_cont

.global tramp_vt24
.thumb_func
tramp_vt24:
    mov     r12, lr
    movs    r3, #3
    bl      vt_common
    mov     lr, r12
    it      ne
    bxne    lr
    mov     r3, r0
    movw    r0, #0xaf8c
    b.w     sym_vt24_cont

.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    push    {r0, r1, r2, r3, ip, lr}
    mov     r0, r1
    bl      afps_otp_skip
    cmp     r0, #0
    pop     {r0, r1, r2, r3, ip, lr}
    it      ne
    bxne    lr
    push    {r4, r5, r6, r7, lr}
    add     r7, sp, #0xc
    b.w     sym_otp_hv_cont

.global tramp_write_spi
.thumb_func
tramp_write_spi:
    push    {r0, r1, r2, r3, ip, lr}
    mov     r0, r1
    bl      afps_write_spi_dispatch
    cmp     r0, #0
    pop     {r0, r1, r2, r3, ip, lr}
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
    push    {r0, r2, r3, lr}
    movs    r0, #23
    bl      afps_otp_skip
    cmp     r0, #0
    pop     {r0, r2, r3, lr}
    beq     1f
    movs    r0, #0
    bx      lr
1:
    mov     r1, r0
    cmp.w   r1, #0x4000
    b.w     sym_is_apsc_cont

.thumb_func
cc_common:
    push    {r0, r1, r2, r3, r12, lr}
    bl      afps_get_cc
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, r12, pc}

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    mov     r12, lr
    movs    r1, #0
    bl      cc_common
    mov     lr, r12
    it      ne
    bxne    lr
    ldr     r1, [r0]            /* Restore stock 0x002731f8 `ldr r1, [r0]` before cmp r1, r2! */
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    mov     r12, lr
    movs    r1, #1
    bl      cc_common
    mov     lr, r12
    it      ne
    bxne    lr
    ldr     r1, [r0]            /* Restore stock 0x002736b8 `ldr r1, [r0]` before cmp r1, r2! */
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, ip, lr}
    bl      afps_dfe_common
    cmp     r0, #0
    pop     {r0, r1, r2, r3, ip, lr}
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
    push    {r0, r1, r2, r3, ip, lr}
    movs    r3, #0
    bl      afps_dfe_common
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, ip, lr}
    it      ne
    bxne    lr
    push    {r7, lr}
    mov     r7, sp
    b.w     sym_dfe_ptr_cont

.section .text.tramps_hi, "ax", %progbits

.thumb_func
sel_common:
    push    {r0, r2, r3, r4, ip, lr}
    mov     r0, r1
    bl      afps_set_in_5060p
    pop     {r0, r2, r3, r4, ip, lr}
    movw    r1, #0x0821
    movw    r6, #0x0821
    bx      lr

.global tramp_sel_50p_a
.thumb_func
tramp_sel_50p_a:
    movs    r1, #1
    bl      sel_common
    b.w     sym_sel_50p_a_cont

.global tramp_sel_50p_b
.thumb_func
tramp_sel_50p_b:
    movs    r1, #1
    bl      sel_common
    b.w     sym_sel_50p_b_cont

.global tramp_sel_25p_a
.thumb_func
tramp_sel_25p_a:
    movs    r1, #0
    bl      sel_common
    b.w     sym_sel_25p_a_cont

.global tramp_sel_25p_b
.thumb_func
tramp_sel_25p_b:
    movs    r1, #0
    bl      sel_common
    b.w     sym_sel_25p_b_cont

/* Unified SyncRCCalc hook @ 0x004d442c: calls afps_syncrc_eval(r6, r8, r0) -> r0 = packed (H<<16)|W */
.global tramp_syncrc_allfps
.thumb_func
tramp_syncrc_allfps:
    push    {r1, r2, r3, r4, ip, lr}
    mov     r2, r0
    mov     r0, r6
    mov     r1, r8
    bl      afps_syncrc_eval
    pop     {r1, r2, r3, r4, ip, lr}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Stage-2 Aspect wrap @ 0x004d4db6: calls afps_aspect_eval(fp, [sp,#0x1c], &sp[0xc8]) */
.global tramp_aspect_allfps
.thumb_func
tramp_aspect_allfps:
    push    {r0, r1, r2, r3, ip, lr}
    mov     r0, fp
    ldr.w   r1, [sp, #0x34]     /* orig [sp,#0x1c] + 24 B push */
    add.w   r2, sp, #0xe0       /* orig [sp,#0xc8] + 24 B push */
    bl      afps_aspect_eval
    pop     {r0, r1, r2, r3, ip, lr}
    b.w     sym_aspect_call

/* YC DMM Pool Safety hook @ 0x004be75c: HD 100p/119.88p -> native HD pool 0x295 */
.global tramp_yc_allfps
.thumb_func
tramp_yc_allfps:
    ldr.w   r1, [fp, #0x4f4]
    subs    r1, #5
    cmp     r1, #1
    bhi     1f
    push    {r0, r2, r3, r4, ip, lr}
    ldr     r0, [sp, #0x20]     /* orig [sp,#8] + 24 B push */
    bl      afps_stage2_ok
    cmp     r0, #0
    pop     {r0, r2, r3, r4, ip, lr}
    bne.w   sym_yc_295_case
1:
    movw    r0, #0x3130
    movt    r0, #0x01a5
    b.w     sym_yc_hd_cont
