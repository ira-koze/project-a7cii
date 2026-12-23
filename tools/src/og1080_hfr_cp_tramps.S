/*
 * og1080_hfr_cp_tramps.S — ARMv7-R Thumb-2 trampolines for Wave 29 1080p 3:2 Open Gate @ 50p / 59.94p / 100p PAL
 * Linked contiguously inside 0x00c2f400..0x00c2fe20 (2592 B; strictly < evffill_c2_v1 @ 0x00c2fe30!).
 *
 * Strictly zero overlap with evffill_c2_v1, xpan_cp_c2_v1, focusmap_og_c2_v1, cineei_cp_c2_v1!
 */
    .syntax unified
    .thumb
    .cpu cortex-r5

.section .text.tramps, "ax", %progbits

/* Shared vt check: accepts idx == 11 (0x0ae0, PAL 100p ONLY) or idx == 12 (0x0b20, 50p/59.94p ONLY), r2 == 0.
 * Returns Z=0 (NE) if active, Z=1 (EQ) if stock fallback; preserves r0, r1, r2, r3! */
.thumb_func
vt_chk_spi:
    mov.w   r12, #1
    b       0f
.thumb_func
vt_chk_act:
    mov.w   r12, #0
0:
    cmp     r1, #11             /* OG10_IDX_0AE0 = 11 */
    beq     2f
    cmp     r1, #12             /* OG10_IDX_0B20 = 12 */
    bne     1f
2:
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r0, r1              /* arg0 = idx (11 or 12) */
    mov     r1, r12             /* arg1 = is_spi (0 or 1) */
    bl      og10_gate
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
    bne.w   og10_sync_shadow    /* og10_sync_shadow(r0=orig_dp, r1=idx) */
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r3, lr
    bl      vt_chk_spi
    mov     lr, r3
    bne.w   og10_sync_shadow    /* og10_sync_shadow(r0=orig_dp, r1=idx) */
    mov     r3, r0
    movw    r0, #0xac7c
    b.w     sym_vt1c_cont

.global tramp_vt20
.thumb_func
tramp_vt20:
    mov     r3, lr
    bl      vt_chk_act
    mov     lr, r3
    bne.w   og10_vt20_ptr       /* og10_vt20_ptr(r0=orig_dp, r1=idx) */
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
    mov     r0, r1              /* arg0 = idx (11 or 12) */
    b.w     og10_vt24_ptr
1:
    mov     r3, r0
    movw    r0, #0xaf8c
    b.w     sym_vt24_cont

.global tramp_otp_hv
.thumb_func
tramp_otp_hv:
    cmp     r1, #11
    beq     0f
    cmp     r1, #12
    bne     1f
0:
    push    {r0, r1, r2, r3, lr}
    mov     r0, r1
    movs    r1, #0
    bl      og10_gate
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
    bl      og10_write_spi_dispatch
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    it      ne
    bxne    lr
    movw    r0, #0xdcb0
    movt    r0, #0x010f
    b.w     sym_write_spi_cont

.thumb_func
cc_chk_hd:
    ldr     r1, [r0]
    movw    r2, #0x0b20
    cmp     r1, r2
    beq     0f
    movw    r2, #0x0ae0
    cmp     r1, r2
    bne     1f
    movs    r2, #11             /* idx 11 for 0x0ae0 */
    b       2f
0:
    movs    r2, #12             /* idx 12 for 0x0b20 */
2:
    push    {r0, r1, r3, lr}
    mov     r0, r2
    movs    r1, #0
    bl      og10_gate
    cmp     r0, #0
    pop     {r0, r1, r3, pc}
1:
    cmp     r0, r0
    bx      lr

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    mov     r3, lr
    bl      cc_chk_hd
    mov     lr, r3
    beq     1f
    movs    r1, #0
    b.w     og10_get_cc
1:
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    mov     r3, lr
    bl      cc_chk_hd
    mov     lr, r3
    beq     1f
    movs    r1, #1
    b.w     og10_get_cc
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, lr}
    bl      og10_dfe_common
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
    bl      og10_dfe_common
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
 * Selector isolation, SyncRCCalc, Stage-2 Aspect, and 100p PAL YC Pool hooks
 * ========================================================================= */
.section .text.tramps_hi, "ax", %progbits

/* Hook @ 0x00b29bde (50p/59.94p FF HD -> 0x0b20): set in_hfr_b20 = 1 */
.global tramp_sel_hfr_b20
.thumb_func
tramp_sel_hfr_b20:
    push    {r0, r2, r3, ip, lr}
    movs    r0, #1
    bl      og10_set_in_hfr_b20
    pop     {r0, r2, r3, ip, lr}
    mov.w   r6, #0xb20
    mov.w   r1, #0xb20
    b.w     sym_sel_hfr_b20_cont

/* Hook @ 0x004c027e (25p/30p FF HD -> 0x0b20): clear in_hfr_b20 = 0 (25p/30p stays 100% Stock 16:9!) */
.global tramp_sel_25p_b20
.thumb_func
tramp_sel_25p_b20:
    push    {r0, r2, r3, ip, lr}
    movs    r0, #0
    bl      og10_set_in_hfr_b20
    pop     {r0, r2, r3, ip, lr}
    mov.w   r6, #0xb20
    mov.w   r1, #0xb20
    b.w     sym_sel_25p_b20_cont

/* Hook @ 0x004c071c (HD LiveView/Rec case 28): set in_hfr_b20 = (fp==0 && Fr<=1), else 0! */
.global tramp_sel_lv_hd
.thumb_func
tramp_sel_lv_hd:
    push    {r0, r3, ip, lr}
    cmp.w   fp, #0              /* fp==0: FF (0x0b20); fp!=0: APS-C (0x0b21) */
    bne     1f
    ldr.w   r0, [r0, #0x3b4]    /* Fr: 0=50p/60p, 1=50i/60i */
    cmp     r0, #1
    bhi     1f
    movs    r0, #1
    b       2f
1:
    movs    r0, #0
2:
    bl      og10_set_in_hfr_b20
    pop     {r0, r3, ip, lr}
    mov.w   r2, #0xbc0
    mov.w   r1, #0xb20
    b.w     sym_sel_lv_hd_cont

/* SyncRCCalc hook @ 0x004d442c (clobbers only r0; preserves r1..r12; returns to 0x004d4430):
 * Active ONLY for HD (size_enum >= 4), non-S&Q/TL, enabled, and
 *   (Fr <= 1 [50p/59.94p] OR (Fr in {5, 6} && orig_dp[0x0c] == 1 [100p PAL]))!
 * Leaves 119.88p NTSC (orig_dp[0x0c]==0), 25p/30p/24p, 4K, S&Q/TL, and OFF 100% stock! */
.global tramp_syncrc_og10
.thumb_func
tramp_syncrc_og10:
    push    {r1}
    ldr.w   r1, [r6, #0x94]     /* size_enum >= 4 (HD) */
    cmp     r1, #4
    blo     1f
    ldr.w   r1, [r8, #0x0c]
    ldr.w   r1, [r1, #0xb98]
    ands    r1, r1, #7
    beq     0f
    lsls    r1, r1, #31
    bpl     1f                  /* S&Q (2,6) / Time-Lapse (4) -> stock */
0:
    ldr.w   r1, [r6, #0x88]     /* Fr */
    cmp     r1, #1
    bls     2f                  /* 50p / 59.94p */
    subs    r1, #5
    cmp     r1, #1
    bhi     1f                  /* Not 100p/120p -> stock */
    push    {r0, r2, r3, ip, lr}
    bl      og10_is_pal_enabled /* 100p PAL ONLY! 119.88p NTSC returns 0! */
    cmp     r0, #0
    pop     {r0, r2, r3, ip, lr}
    beq     1f
    b       3f
2:
    push    {r0, r2, r3, ip, lr}
    bl      og10_reg_enabled
    cmp     r0, #0
    pop     {r0, r2, r3, ip, lr}
    beq     1f
3:
    movw    r0, #1920
    movt    r0, #1280
    movs    r1, #1
    b       4f
1:
    movs    r1, #0
4:
    push    {r0, r2, r3, ip, lr}
    mov     r0, r1
    bl      og10_set_evf_aspect
    pop     {r0, r2, r3, ip, lr}
    pop     {r1}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Stage-2 Aspect wrap @ 0x004d4db6 (tail-calls 0x00b392a4):
 * True 1:1 square-pixel 3:2 LRC (2160x1440 on 0x0b20, 1920x1280 on 0x0ae0):
 *   (16, 9) -> (3, 2); Active IBIS H -> (H * 32 + 13) / 27! */
.global tramp_aspect_og10
.thumb_func
tramp_aspect_og10:
    push    {r0, r1, r2, r3, lr}
    ldr.w   r0, [fp, #0x94]     /* size_enum >= 4 (HD) */
    cmp     r0, #4
    blo     9f
    ldr.w   r0, [fp, #0x9c]     /* aspect_enum == 0 (16:9 Movie) */
    cmp     r0, #0
    bne     9f
    ldr.w   r1, [sp, #0x30]     /* orig [sp,#0x1c] + 20 B push */
    ldr.w   r1, [r1, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    ands    r0, r0, #7
    beq     0f
    lsls    r0, r0, #31
    bpl     9f
0:
    ldr.w   r0, [fp, #0x88]     /* Fr */
    cmp     r0, #1
    bls     2f
    subs    r0, #5
    cmp     r0, #1
    bhi     9f
    bl      og10_is_pal_enabled
    cmp     r0, #0
    beq     9f
    b       3f
2:
    bl      og10_reg_enabled
    cmp     r0, #0
    beq     9f
3:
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

/* YC DMM Pool Safety hook @ 0x004be75c (HS 100p/120p Case 5 branch ONLY):
 * Upgrades 100p PAL (Fr in {5, 6} && orig_dp[0x0c]==1, non-S&Q/TL) from stock 0x4fa (7x4.00 MiB) to native HD pool 0x295
 * (0x004be892: 12x8.00 MiB) so 1920x1280 10-bit 4:2:2 XAVC HS 100p PAL never overflows 4.00 MiB!
 * Leaves 119.88p NTSC (orig_dp[0x0c]==0), S&Q/TL, and OFF 100% stock 0x4fa! */
.global tramp_yc_100p
.thumb_func
tramp_yc_100p:
    ldr.w   r1, [fp, #0x4f4]    /* Fr */
    subs    r1, #5
    cmp     r1, #1
    bhi     1f
    ldr     r0, [sp, #8]        /* S&Q / TL struct ptr */
    ldr     r0, [r0, #0x0c]
    ldr.w   r0, [r0, #0xb98]
    ands    r0, r0, #7
    beq     0f
    lsls    r0, r0, #31
    bpl     1f
0:
    push    {r2, r3, ip, lr}
    bl      og10_is_pal_enabled
    cmp     r0, #0
    pop     {r2, r3, ip, lr}
    bne.w   sym_yc_295_case
1:
    movw    r0, #0x3130
    movt    r0, #0x01a5
    b.w     sym_yc_hd_cont
