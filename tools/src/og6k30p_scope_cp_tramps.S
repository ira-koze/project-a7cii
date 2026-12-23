/*
 * og6k30p_scope_cp_tramps.S — ARMv7-R Thumb-2 trampolines for Wave 31 True 12-Bit 6K (5760x2400) 2.40:1 @ 29.97p
 * Linked contiguously inside 0x00c2f400..0x00c2fd80 (strictly < af_spot_custom_cp @ 0x00c2fd98 & evffill @ 0x00c2fe30).
 * Every hooked CP site lies 100% inside cp_wake_heal_lab_c2_v1 WH_LAB_HOOKS[48].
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
    cmp     r1, #9              /* K6_IDX_0880 = 9 */
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r0, r12
    bl      k6_gate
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
    bne.w   k6_sync_shadow
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r3, lr
    bl      vt_chk_spi
    mov     lr, r3
    bne.w   k6_sync_shadow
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
    movw    r0, #0x7558         /* K6_ADDR_BUNDLE + 0x58 (ntsc_hv) */
    movt    r0, #0x0011
    lsls    r1, r1, #31
    it      mi
    addmi   r0, #24             /* +24 -> pal_hv */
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
    movw    r0, #0x7530         /* K6_ADDR_BUNDLE + 0x30 (tbl_b) */
    movt    r0, #0x0011
    bx      lr
1:
    mov     r3, r0
    movw    r0, #0xaf8c
    b.w     sym_vt24_cont

.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    cmp     r1, #9
    bne     1f
    push    {r0, r1, r2, r3, lr}
    movs    r0, #0
    bl      k6_gate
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
    bl      k6_write_spi_dispatch
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont

.thumb_func
cc_chk_0880:
    ldr     r1, [r0]
    movw    r2, #0x0880
    cmp     r1, r2
    bne     1f
    push    {r0, r1, r3, lr}
    movs    r0, #0
    bl      k6_gate
    cmp     r0, #0
    pop     {r0, r1, r3, pc}
1:
    cmp     r0, r0
    bx      lr

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    mov     r3, lr
    bl      cc_chk_0880
    mov     lr, r3
    beq     1f
    movs    r1, #0
    b.w     k6_get_cc
1:
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    mov     r3, lr
    bl      cc_chk_0880
    mov     lr, r3
    beq     1f
    movs    r1, #1
    b.w     k6_get_cc
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, lr}
    bl      k6_dfe_common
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
    bl      k6_dfe_common
    cmp     r0, #0
    it      ne
    strne   r0, [sp, #0]
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
    push    {r7, lr}
    mov     r7, sp
    b.w     sym_dfe_ptr_cont

/*
 * ModeInfo Commit hook @ 0x0098b072 (WH_LAB_HOOKS[48] span {0x0098b070, 8}):
 * Runs inside 0x00b2a374 (lr == 0x00b2a3b7) right before [r6, #0xc] = fp (scaler units) and 0x004be1a5 setup.
 * Promotes fp = 3 -> 4 and enables 0x43f YC pool strictly for active NTSC 0x0880; 0x01a533b4 stays 0 forever!
 */
.global tramp_mode_commit
.thumb_func
tramp_mode_commit:
    push    {r0, r1, r2, r3, lr}
    mov     r1, lr
    mov     r2, fp
    bl      k6_mode_commit_hook
    mov     fp, r0
    pop     {r0, r1, r2, r3, lr}
    mov     r1, r0
    cmp.w   r1, #0x4000
    b.w     sym_mode_commit_cont

/* =========================================================================
 * SyncRCCalc (0x004d442c) & Stage-2 Aspect (0x004d4db6)
 * Active STRICTLY ONLY for NTSC 29.97p 4K (Fr == 2 && orig_dp[0x0c] == 0 && size_enum == 3), non-S&Q/TL!
 * Emits true 5760x2400 (0x09601680), couples EVF 0x00115780 = 0x4F470005 (2.40:1) & YC pool 0x43f!
 * ========================================================================= */
.section .text.tramps_hi, "ax", %progbits

.global tramp_syncrc_k6
.thumb_func
tramp_syncrc_k6:
    push    {r1}
    ldr.w   r1, [r6, #0x88]     /* Fr == 2 (25p PAL / 29.97p NTSC) */
    cmp     r1, #2
    bne     1f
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
    bl      k6_is_ntsc_enabled
    cmp     r0, #0
    pop     {r0, r2, r3, ip, lr}
    beq     1f
    movw    r0, #5760
    movt    r0, #2400
    movs    r1, #1
    b       2f
1:
    movs    r1, #0
2:
    push    {r0, r2, r3, ip, lr}
    mov     r0, r1
    bl      k6_set_evf_and_yc
    pop     {r0, r2, r3, ip, lr}
    pop     {r1}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Stage-2 Aspect wrap @ 0x004d4db6 (tail-calls 0x00b392a4):
 * True 1:1 square-pixel 2.40:1 LRC (5760x2400) -> (16, 9) -> (12, 5); Active IBIS H -> (H * 20 + 13) / 27! */
.global tramp_aspect_k6
.thumb_func
tramp_aspect_k6:
    push    {r0, r1, r2, r3, lr}
    ldr.w   r0, [fp, #0x88]     /* Fr == 2 */
    cmp     r0, #2
    bne     9f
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
    bl      k6_is_ntsc_enabled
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
