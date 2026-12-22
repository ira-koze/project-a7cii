/*
 * scope120p_cp_tramps.S — ARMv7-R Thumb-2 trampolines for Wave 22 2.40:1 CinemaScope @ 119.88p / 100p
 * Linked into:
 *   - .text.tramps    : 0x00c2f5c0..0x00c2fc40 (1664 B, shared with scope120p_cp_drv.c)
 *   - .text.tramps_hi : 0x00c2fe20..0x00c2ffa8 ( 392 B, strictly < evffill @ 0x00c2ffac!)
 *
 * Strictly zero overlap with og_multi_cp_w15, evffill_c2_v1, focusmap_og_c2_v1, xpan_cp_c2_v1!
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
    cmp     r1, #26             /* S120_IDX_0B21 = 26 */
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r0, r12
    bl      s120_gate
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
    bne.w   s120_sync_shadow
    mov     r3, r0
    movs    r0, #0
    b.w     sym_vt18_cont

.global tramp_vt1c
.thumb_func
tramp_vt1c:
    mov     r3, lr
    bl      vt_chk_spi
    mov     lr, r3
    bne.w   s120_sync_shadow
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
    cmp     r1, #26
    bne     1f
    push    {r0, r1, r2, r3, lr}
    movs    r0, #0
    bl      s120_gate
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
    bl      s120_write_spi_dispatch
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
    movw    r1, #0x0b21
    cmp     r0, r1
    bne     1f
    push    {r0, lr}
    movs    r0, #0
    bl      s120_gate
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
cc_chk_0b21:
    ldr     r1, [r0]
    movw    r2, #0x0b21
    cmp     r1, r2
    bne     1f
    push    {r0, r1, r3, lr}
    movs    r0, #0
    bl      s120_gate
    cmp     r0, #0
    pop     {r0, r1, r3, pc}
1:
    cmp     r0, r0
    bx      lr

.global tramp_cc_head
.thumb_func
tramp_cc_head:
    mov     r3, lr
    bl      cc_chk_0b21
    mov     lr, r3
    beq     1f
    movs    r1, #0
    b.w     s120_get_cc
1:
    movw    r2, #0x5020
    b.w     sym_cc_head_cont

.global tramp_cc_zaf
.thumb_func
tramp_cc_zaf:
    mov     r3, lr
    bl      cc_chk_0b21
    mov     lr, r3
    beq     1f
    movs    r1, #1
    b.w     s120_get_cc
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, lr}
    bl      s120_dfe_common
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
    bl      s120_dfe_common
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
 * Secondary RX Cave (.text.tramps_hi @ 0x00c2fe20..0x00c2ffa8, 392 B budget):
 *   120p->0x0b21 selector, 60p S35 HD clear, 4 rate-class hooks, SyncRCCalc & Aspect!
 * ========================================================================= */
.section .text.tramps_hi, "ax", %progbits

/* Hook @ 0x00b29cba (120p Full-Frame selector): redirect 0x0ae0 -> 0x0b21 when enabled */
.global tramp_sel_120p
.thumb_func
tramp_sel_120p:
    push    {r0, r2, r3, ip, lr}
    movs    r0, #1
    bl      s120_set_in_120p
    cmp     r0, #0
    pop     {r0, r2, r3, ip, lr}
    beq     1f
    movw    r6, #0x0b21
    movw    r1, #0x0b21
    b.w     sym_sel_120p_cont
1:
    mov.w   r6, #0xae0
    mov.w   r1, #0xae0
    b.w     sym_sel_120p_cont

/* Hooks @ 0x00b29b84 & 0x004c01fa (Stock S35 HD 60p/30p selectors): clear in_120p = 0 */
.global tramp_sel_60p_a
.thumb_func
tramp_sel_60p_a:
    push    {r0, r2, r3, lr}
    movs    r0, #0
    bl      s120_set_in_120p
    pop     {r0, r2, r3, lr}
    movw    r1, #0x0b21
    movw    r6, #0x0b21
    b.w     sym_sel_60p_a_cont

.global tramp_sel_60p_b
.thumb_func
tramp_sel_60p_b:
    push    {r0, r2, r3, lr}
    movs    r0, #0
    bl      s120_set_in_120p
    pop     {r0, r2, r3, lr}
    movw    r1, #0x0b21
    movw    r6, #0x0b21
    b.w     sym_sel_60p_b_cont

/* Hook @ 0x004c071c (Stock HD LV/60p/24p selector 0xb20/0xb21/0xbc0/0xbc1): clear in_120p = 0 */
.global tramp_sel_60p_c
.thumb_func
tramp_sel_60p_c:
    push    {r0, r3, lr}
    movs    r0, #0
    bl      s120_set_in_120p
    pop     {r0, r3, lr}
    mov.w   r2, #0xbc0
    mov.w   r1, #0xb20
    b.w     sym_sel_60p_c_cont

/* Hook @ 0x00b2ae6c (GetSensorRateClass): return 1 (120Hz) for 0x0b21 when active */
.global tramp_rate_cls
.thumb_func
tramp_rate_cls:
    movw    r2, #0x0b21
    cmp     r0, r2
    bne     1f
    push    {r0, r1, r2, r3, lr}
    movs    r0, #0
    bl      s120_gate
    cmp     r0, #0
    pop     {r0, r1, r2, r3, lr}
    beq     1f
    movs    r0, #1
    bx      lr
1:
    cmp.w   r0, #0xae0
    b.w     sym_rate_cls_cont

/* Hook @ 0x004e7a5c (ConvertImagerMode #1): alias 0x0b21 -> 0x0ae0 when active */
.global tramp_conv1
.thumb_func
tramp_conv1:
    movw    r0, #0x0b21
    cmp     r1, r0
    bne     1f
    push    {r1, r2, r3, lr}
    movs    r0, #0
    bl      s120_gate
    cmp     r0, #0
    pop     {r1, r2, r3, lr}
    it      ne
    movne.w r1, #0xae0
1:
    sub.w   r0, r1, #0xae0
    b.w     sym_conv1_cont

/* Hook @ 0x00b316b6 (ConvertImagerMode #2): alias 0x0b21 -> 0x0ae0 when active */
.global tramp_conv2
.thumb_func
tramp_conv2:
    movw    r0, #0x0b21
    cmp     r1, r0
    bne     1f
    push    {r1, r2, r3, lr}
    movs    r0, #0
    bl      s120_gate
    cmp     r0, #0
    pop     {r1, r2, r3, lr}
    it      ne
    movne.w r1, #0xae0
1:
    sub.w   r0, r1, #0xae0
    b.w     sym_conv2_cont

/* Hook @ 0x004bea5a (120p mode check): alias 0x0b21 -> 0x0ae0 when active */
.global tramp_chk4bea
.thumb_func
tramp_chk4bea:
    movw    r1, #0x0b21
    cmp     r0, r1
    bne     1f
    push    {r0, r2, r3, lr}
    movs    r0, #0
    bl      s120_gate
    cmp     r0, #0
    pop     {r0, r2, r3, lr}
    it      ne
    movne.w r0, #0xae0
1:
    sub.w   r1, r0, #0xae0
    b.w     sym_chk4bea_cont

/* Zero-collision SyncRCCalc hook @ 0x004d442c (clobbers only r0; preserves r1..r12; returns to 0x004d4430):
 * When Fr in {5(120p), 6(100p)}, size_enum >= 4 (HD), not S&Q/TL, and enabled -> 3840x1600! */
.global tramp_syncrc_120p
.thumb_func
tramp_syncrc_120p:
    push    {r1}
    ldr.w   r1, [r6, #0x88]     /* Fr */
    subs    r1, #5
    cmp     r1, #1
    bhi     1f
    ldr.w   r1, [r6, #0x94]     /* size_enum */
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
    bl      s120_reg_enabled
    cmp     r0, #0
    pop     {r0, r2, r3, ip, lr}
    beq     1f
    movw    r0, #3840
    movt    r0, #1600
1:
    pop     {r1}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Zero-collision YC DMM Pool & MaxSize hook @ 0x004be75c (size_enum==5 1080p HS, [r8,#0x68]!=0):
 * Upgrades HS 1080p YC pool (0x4fa, 3.16 MiB) + 1920x1080 max YC -> Sony's native 4K Case 3 (0x004be71c:
 * YC pool 0x2d9, 12.66 MiB, [fp,#0x380]=0x43e, [fp,#0x508/50a]=3840x2160) ONLY for 120p/100p non-S&Q/TL!
 * Leaves <=60p branch (0x004be758: beq.w #0x4be892 -> 0x295) 100% untouched stock! */
.global tramp_yc_120p
.thumb_func
tramp_yc_120p:
    ldr.w   r1, [fp, #0x4f4]    /* Fr */
    subs    r1, #5
    cmp     r1, #1
    bhi     1f
    ldr     r0, [sp, #8]        /* S&Q / TL struct ptr (matches 0x004be6c2 & og_multi_cp!) */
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
    bl      s120_reg_enabled
    cmp     r0, #0
    pop     {r2, r3, ip, lr}
    bne.w   sym_yc_4k_case
1:
    movw    r0, #0x3130
    movt    r0, #0x01a5
    b.w     sym_yc_hd_cont

/* Zero-collision Stage-2 Scaler hook @ 0x004c0e14 (0x004c0dbc):
 * Matches Sony's native 4K 120p Dual-Core Scaler (r1=4 -> return 4) ONLY when is_split==1 (r0==1),
 * size_enum >= 4 (r6>=4 HD), Fr in {5(120p), 6(100p)} (r5), and enabled! */
.global tramp_scaler_120p
.thumb_func
tramp_scaler_120p:
    cmp     r0, #1
    bne     1f
    cmp     r6, #4
    blo     1f
    subs    r2, r5, #5
    cmp     r2, #1
    bhi     1f
    push    {r0, r1, r3, ip, lr}
    bl      s120_reg_enabled
    cmp     r0, #0
    pop     {r0, r1, r3, ip, lr}
    it      ne
    movne   r1, #4
1:
    movw    r2, #0x33a4
    movt    r2, #0x01a5
    b.w     sym_scaler_cont

/* Zero-collision Stage-2 Aspect wrap @ 0x004d4db6 (replaces bl #0xb392a4 -> tail-calls 0xb392a4):
 * Scales 16:9 -> 12:5 (and Active-IS h -> (h*20+13)/27) matching Dual-Core 4336x1806 LRC! */
.global tramp_aspect_120p
.thumb_func
tramp_aspect_120p:
    push    {r0, r1, r2, r3, lr}
    ldr.w   r0, [fp, #0x88]     /* Fr */
    subs    r0, #5
    cmp     r0, #1
    bhi     2f
    ldr.w   r0, [fp, #0x94]     /* size_enum >= 4 (HD) */
    cmp     r0, #4
    blo     2f
    ldr.w   r0, [fp, #0x9c]     /* aspect_enum == 0 (16:9 Movie) */
    cmp     r0, #0
    bne     2f
    ldr.w   r1, [sp, #0x30]     /* orig [sp,#0x1c] + 20 B push */
    ldr.w   r1, [r1, #0x0c]
    ldr.w   r0, [r1, #0xb98]
    and     r0, r0, #7
    cmp     r0, #2
    beq     2f
    cmp     r0, #4
    beq     2f
    cmp     r0, #6
    beq     2f
    bl      s120_reg_enabled
    cmp     r0, #0
    beq     2f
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
    b       2f
1:
    movs    r2, #20
    muls    r0, r2, r0
    adds    r0, #13
    movs    r2, #27
    udiv    r0, r0, r2
    strh.w  r0, [sp, #0xde]
2:
    pop     {r0, r1, r2, r3, lr}
    b.w     sym_aspect_call

/* Zero-collision 120p/100p Flow-Dispatch hook @ 0x004c0986 (replaces movw r3, #0x1129 -> 0x004c098b):
 * Only reached when Fr in {5(120p), 6(100p)} and r6 != 0x07e2.
 * Routes armed 0x0b21 (HD size_enum>=4, non-S&Q/TL, s120_reg_enabled()) to Sony's Normal2Core
 * (0x004c79c1, matching Sony's native Dual-Core 4K 120p 0x07e2 @ 0x004c0946!) instead of
 * SeqHS_CAM_2FrameFlow (0x004c1129), preventing 2-Frame-Batch 0x2d9 + Dual-Core 0x43e mem=7 exhaustion.
 * Preserves r0..r2, r4..r12, sp, lr; returns to 0x004c098a so movt r3,#0x4c & mov r0,r6 (0x0b21) run! */
.global tramp_flow_120p
.thumb_func
tramp_flow_120p:
    movw    r3, #0x0b21
    cmp     r6, r3
    bne     1f
    ldr.w   r3, [sb, #0x0c]     /* [sb,#0xc]: size_enum(+0x3c0), S&Q/TL(+0xb98) */
    ldr.w   r3, [r3, #0x3c0]    /* size_enum >= 4 (HD) */
    cmp     r3, #4
    blo     1f
    ldr.w   r3, [sb, #0x0c]
    ldr.w   r3, [r3, #0xb98]
    and     r3, r3, #7
    cmp     r3, #2              /* S&Q */
    beq     1f
    cmp     r3, #4              /* Time-Lapse */
    beq     1f
    cmp     r3, #6              /* S&Q variant */
    beq     1f
    push    {r0, r1, r2, ip, lr}
    bl      s120_reg_enabled
    cmp     r0, #0
    pop     {r0, r1, r2, ip, lr}
    beq     1f
    movw    r3, #0x79c1         /* Normal2Core (0x004c79c1 after movt r3,#0x4c @ 0x004c0992) */
    b.w     sym_flow_120p_cont
1:
    movw    r3, #0x1129         /* Stock SeqHS_CAM_2FrameFlow (0x004c1129) */
    b.w     sym_flow_120p_cont
