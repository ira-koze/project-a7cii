/*
 * og1080_120p_cp_tramps.S — ARMv7-R Thumb-2 trampolines for Wave 32 Dual-Geometry og1080_120p_cp_c2_v1
 *   - NTSC 119.88p: A1-ZAF65-STK (95.54%-FF, 2230x1486 -> 1920x1280, stock H=357.5 V=1680)
 *   - PAL  100.00p: PAL-100FF    (100.00%-FF, 2334x1554 -> 1920x1280, r0005=0x00 NO-ROI, stock H=356.436 V=2020)
 * Linked contiguously inside 0x00c2f400..0x00c2fd80 (2432 B; strictly < af_spot_custom_cp @ 0x00c2fd98 & evffill @ 0x00c2fe30!).
 *
 * Strictly zero overlap with af_spot_custom_cp, evffill, xpan_cp, focusmap_og, lcdfill, cineei_cp, cp_wake_heal!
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
    cmp     r1, #11             /* OG12_IDX_0AE0 = 11 */
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r1, r0              /* orig_dp */
    mov     r0, r12             /* is_spi */
    bl      og12_gate           /* returns 0=stock, 2=NTSC, 3=PAL */
    mov     r12, r0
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
    beq     1f
    mov     r1, r12             /* r0=orig_dp, r1=tag (2=NTSC, 3=PAL) */
    b.w     og12_sync_shadow
1:
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r3, lr
    bl      vt_chk_spi
    mov     lr, r3
    beq     1f
    mov     r1, r12             /* r0=orig_dp, r1=tag (2=NTSC, 3=PAL) */
    b.w     og12_sync_shadow
1:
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
    movw    r0, #0x75d8         /* OG12_ADDR_BUNDLES(0x00117580) + 0x58 (NTSC bundle ntsc_hv) */
    movt    r0, #0x0011
    cmp     r12, #3             /* OG12_TAG_PAL? */
    it      eq
    addeq.w r0, r0, #0x168      /* +0x150 (PAL bundle) + 0x18 (pal_hv) = +0x168 -> 0x00117740 */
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
    movw    r0, #0x75b0         /* OG12_ADDR_BUNDLES(0x00117580) + 0x30 (NTSC bundle tbl_b) */
    movt    r0, #0x0011
    cmp     r12, #3             /* OG12_TAG_PAL? */
    it      eq
    addeq.w r0, r0, #0x150      /* +0x150 (PAL bundle tbl_b) -> 0x00117700 */
    bx      lr
1:
    mov     r3, r0
    movw    r0, #0xaf8c
    b.w     sym_vt24_cont

.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    cmp     r1, #11
    bne     1f
    push    {r0, r1, r2, r3, lr}
    movs    r0, #0
    movs    r1, #0
    bl      og12_gate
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
    bl      og12_write_spi_dispatch
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont

.thumb_func
cc_chk_0ae0:
    ldr     r1, [r0]
    movw    r2, #0x0ae0
    cmp     r1, r2
    bne     1f
    push    {r0, r1, r3, lr}
    movs    r0, #0
    movs    r1, #0
    bl      og12_gate
    mov     r2, r0              /* r2 = tag (0=stock, 2=NTSC, 3=PAL) */
    cmp     r0, #0
    pop     {r0, r1, r3, pc}
1:
    cmp     r0, r0
    bx      lr

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    mov     r3, lr
    bl      cc_chk_0ae0
    mov     lr, r3
    beq     1f
    movs    r1, #0              /* r0=req, r1=0 (head), r2=tag */
    b.w     og12_get_cc
1:
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    mov     r3, lr
    bl      cc_chk_0ae0
    mov     lr, r3
    beq     1f
    movs    r1, #1              /* r0=req, r1=1 (zaf), r2=tag */
    b.w     og12_get_cc
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, lr}
    bl      og12_dfe_common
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
    bl      og12_dfe_common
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
 * Stage-2 Video Pipeline Hooks: SyncRCCalc (0x004d442c), Aspect (0x004d4db6),
 * and YC DMM Pool Safety (0x004be75c).
 * Active STRICTLY ONLY for HD (size_enum >= 4) at Fr in {5 (120p/100p), 6 (100p)},
 * non-S&Q/TL, and og12_reg_enabled()!
 * ========================================================================= */
.section .text.tramps_hi, "ax", %progbits

.global tramp_syncrc_og12
.thumb_func
tramp_syncrc_og12:
    push    {r1}
    ldr.w   r1, [r6, #0x88]     /* Fr in {5, 6} (119.88p NTSC / 100p PAL) */
    subs    r1, #5
    cmp     r1, #1
    bhi     1f
    ldr.w   r1, [r6, #0x94]     /* size_enum >= 4 (HD) */
    cmp     r1, #4
    blo     1f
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
    bl      og12_reg_enabled
    cmp     r0, #0
    pop     {r0, r2, r3, ip, lr}
    beq     1f
    movw    r0, #1920
    movt    r0, #1280
    movs    r1, #1
    b       2f
1:
    movs    r1, #0
2:
    push    {r0, r2, r3, ip, lr}
    mov     r0, r1
    bl      og12_set_evf_aspect
    pop     {r0, r2, r3, ip, lr}
    pop     {r1}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Stage-2 Aspect wrap @ 0x004d4db6 (tail-calls 0x00b392a4):
 * True 1:1 square-pixel 3:2 LRC (1920x1280): (16, 9) -> (3, 2); Active IBIS H -> (H * 32 + 13) / 27! */
.global tramp_aspect_og12
.thumb_func
tramp_aspect_og12:
    push    {r0, r1, r2, r3, lr}
    ldr.w   r0, [fp, #0x88]     /* Fr in {5, 6} */
    subs    r0, #5
    cmp     r0, #1
    bhi     9f
    ldr.w   r0, [fp, #0x94]     /* size_enum >= 4 (HD) */
    cmp     r0, #4
    blo     9f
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
    bl      og12_reg_enabled
    cmp     r0, #0
    beq     9f
    ldrh.w  r1, [sp, #0xdc]     /* orig [sp,#0xc8] + 20 B push */
    ldrh.w  r0, [sp, #0xde]     /* orig [sp,#0xca] + 20 B push */
    cmp     r1, #16
    bne     4f
    cmp     r0, #9
    bne     4f
    movs    r1, #3
    movs    r0, #2
    strh.w  r1, [sp, #0xdc]
    strh.w  r0, [sp, #0xde]
    b       9f
4:
    lsls    r0, r0, #5          /* H * 32 */
    adds    r0, #13
    movs    r2, #27
    udiv    r0, r0, r2
    strh.w  r0, [sp, #0xde]
9:
    pop     {r0, r1, r2, r3, lr}
    b.w     sym_aspect_call

/* YC DMM Pool Safety hook @ 0x004be75c (HS 120p/100p branch ONLY):
 * Upgrades 119.88p NTSC & 100p PAL (Fr in {5, 6}, non-S&Q/TL, og12_reg_enabled) from stock 0x4fa
 * (7x4.00 MiB / 3.16 MiB) to native HD pool 0x295 (0x004be892: 12x8.00 MiB) so 1920x1280 never overflows! */
.global tramp_yc_og12
.thumb_func
tramp_yc_og12:
    ldr.w   r1, [fp, #0x4f4]    /* Fr */
    subs    r1, #5
    cmp     r1, #1
    bhi     1f
    ldr     r0, [sp, #8]        /* S&Q / TL struct ptr */
    ldr     r0, [r0, #0x0c]
    ldr.w   r0, [r0, #0xb98]
    and     r0, r0, #7
    cmp     r0, #2
    beq     1f
    cmp     r0, #4
    beq     1f
    cmp     r0, #6
    beq     1f
    push    {r2, r3, ip, lr}
    bl      og12_reg_enabled
    cmp     r0, #0
    pop     {r2, r3, ip, lr}
    bne.w   sym_yc_295_case
1:
    movw    r0, #0x3130
    movt    r0, #0x01a5
    b.w     sym_yc_hd_cont
