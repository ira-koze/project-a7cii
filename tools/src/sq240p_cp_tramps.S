/*
 * sq240p_cp_tramps.S — ARMv7-R Thumb-2 trampolines for Wave 32 Dual-Geometry sq240p_cp_c2_v1
 *   - NTSC 239.76p (10x): SQ24-NTSC-235 (1410x598 -> 1280x544, 2.35:1, stock H=357.5, V=840)
 *   - PAL  200.00p ( 8x): SQ24-PAL-720P (1378x774 -> 1280x720, 16:9,   stock H=356.436, V=1010)
 * Linked contiguously inside 0x00c2f400..0x00c2fd80 (2432 B; strictly < af_spot_custom_cp @ 0x00c2fd98!).
 *
 * Stage-2 SyncRCCalc & Aspect hooks support BOTH Normal Movie AND In-Camera Conformed S&Q (excluding Time-Lapse!).
 * 100% covered by existing compiled cp_wake_heal_lab_c2_v1 WH_LAB_HOOKS[48] + WH_LAB_SCAN_REGIONS[5]!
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
    cmp     r1, #11             /* SQ24_IDX_0AE0 = 11 */
    bne     1f
    cmp     r2, #0
    bne     1f
    push    {r0, r1, r2, r3, lr}
    mov     r1, r0              /* orig_dp */
    mov     r0, r12             /* is_spi */
    bl      sq24_gate           /* returns 0=stock, 2=NTSC 239.76p, 3=PAL 200p */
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
    b.w     sq24_sync_shadow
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
    b.w     sq24_sync_shadow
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
    movw    r0, #0x75d8         /* SQ24_ADDR_BUNDLES(0x00117580) + 0x58 (NTSC bundle ntsc_hv) */
    movt    r0, #0x0011
    cmp     r12, #3             /* SQ24_TAG_PAL? */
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
    movw    r0, #0x75b0         /* SQ24_ADDR_BUNDLES(0x00117580) + 0x30 (NTSC bundle tbl_b) */
    movt    r0, #0x0011
    cmp     r12, #3             /* SQ24_TAG_PAL? */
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
    bl      sq24_gate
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
    bl      sq24_write_spi_dispatch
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
    bl      sq24_gate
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
    b.w     sq24_get_cc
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
    b.w     sq24_get_cc
1:
    movw    r2, #0x501f
    b.w     sym_cc_zaf_cont

.global tramp_dfe_get
.thumb_func
tramp_dfe_get:
    cbz     r3, 1f
    push    {r0, r1, r2, r3, lr}
    bl      sq24_dfe_common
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
    bl      sq24_dfe_common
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
 * Stage-2 Video Pipeline Hooks: SyncRCCalc (0x004d442c) & Aspect (0x004d4db6).
 * Active for HD (size_enum >= 4) at Fr in {5 (100p/120p), 6 (200p/240p)},
 * BOTH Normal Movie (&7 == 0) AND S&Q (&7 in {2, 6}) — excluding ONLY Time-Lapse (&7 == 4)!
 * Live region dispatch:
 *   - NTSC (tag=2): 1280x544 (2.35:1 CinemaScope, aspect (40, 17); Active IBIS H -> (H*34 + 22) / 45)
 *   - PAL  (tag=3): 1280x720 (16:9 720p, stock (16, 9) aspect preserved)
 * (YC Pool 0x004be75c untouched: 1280x720 & 1280x544 are strictly < stock 1920x1080 HD pool!)
 * ========================================================================= */
.section .text.tramps_hi, "ax", %progbits

.global tramp_syncrc_sq24
.thumb_func
tramp_syncrc_sq24:
    push    {r1, r2}
    ldr.w   r1, [r6, #0x94]     /* size_enum >= 4 (HD) */
    cmp     r1, #4
    blo     1f
    ldr.w   r2, [r8, #0x0c]
    ldr.w   r2, [r2, #0xb98]
    and     r2, r2, #7
    cmp     r2, #4              /* Exclude Time-Lapse ONLY; ALLOW Normal Movie & S&Q! */
    beq     1f
    /* Verified from cpapp-b.bin:0x004be2bc..0x004be2dc & 0x00b2fbe0:
     * In S&Q mode ((sq_flags & 7) in {2, 6}), [r6, #0x88] is playback Rec FPS (0/2/3),
     * whereas S&Q Capture FPS (5=100/120fps, 6=200/240fps) lives at [r6, #0xe8]! */
    cmp     r2, #2
    beq     2f
    cmp     r2, #6
    beq     2f
    ldr.w   r1, [r6, #0x88]     /* Normal Movie: Rec FPS in {5, 6} */
    b       3f
2:
    ldr.w   r1, [r6, #0xe8]     /* S&Q Mode: Capture FPS in {5, 6} */
3:
    subs    r1, #5
    cmp     r1, #1
    bhi     1f
    push    {r0, r3, ip, lr}
    bl      sq24_live_mode      /* 0=OFF, 2=NTSC 239.76p, 3=PAL 200p */
    mov     r1, r0
    pop     {r0, r3, ip, lr}
    cbz     r1, 1f
    movw    r0, #1280
    cmp     r1, #3              /* PAL 200p -> 1280x720; NTSC 239.76p -> 1280x544 */
    ite     eq
    movteq  r0, #720
    movtne  r0, #544
1:
    pop     {r1, r2}
    strh.w  r0, [sl, #0x48]
    b.w     sym_syncrc_cont

/* Stage-2 Aspect wrap @ 0x004d4db6 (tail-calls 0x00b392a4):
 * Only modifies aspect on NTSC 239.76p (tag == 2, 1280x544 = 40:17); PAL 200p (1280x720) keeps stock 16:9! */
.global tramp_aspect_sq24
.thumb_func
tramp_aspect_sq24:
    push    {r0, r1, r2, r3, lr}
    ldr.w   r0, [fp, #0x94]     /* size_enum >= 4 (HD) */
    cmp     r0, #4
    blo     9f
    ldr.w   r0, [fp, #0x9c]     /* aspect_enum == 0 (16:9 Movie) */
    cmp     r0, #0
    bne     9f
    ldr.w   r1, [sp, #0x30]     /* orig [sp,#0x1c] + 20 B push */
    ldr.w   r1, [r1, #0x0c]
    ldr.w   r1, [r1, #0xb98]
    and     r1, r1, #7
    cmp     r1, #4              /* Exclude Time-Lapse ONLY; ALLOW Normal Movie & S&Q! */
    beq     9f
    cmp     r1, #2
    beq     2f
    cmp     r1, #6
    beq     2f
    ldr.w   r0, [fp, #0x88]     /* Normal Movie: Rec FPS in {5, 6} */
    b       3f
2:
    ldr.w   r0, [fp, #0xe8]     /* S&Q Mode: Capture FPS in {5, 6} */
3:
    subs    r0, #5
    cmp     r0, #1
    bhi     9f
    bl      sq24_live_mode
    cmp     r0, #2              /* NTSC 239.76p (1280x544 = 40:17) only; PAL 1280x720 stays 16:9! */
    bne     9f
    ldrh.w  r1, [sp, #0xdc]     /* orig [sp,#0xc8] + 20 B push */
    ldrh.w  r0, [sp, #0xde]     /* orig [sp,#0xca] + 20 B push */
    cmp     r1, #16
    bne     4f
    cmp     r0, #9
    bne     4f
    movs    r1, #40
    movs    r0, #17
    strh.w  r1, [sp, #0xdc]
    strh.w  r0, [sp, #0xde]
    b       9f
4:
    /* Active IBIS aspect ratio scaling: H' = (H * 34 + 22) / 45 (exact (17/40)/(9/16) = 34/45) */
    movs    r2, #34
    muls    r0, r2, r0
    adds    r0, #22
    movs    r2, #45
    udiv    r0, r0, r2
    strh.w  r0, [sp, #0xde]
9:
    pop     {r0, r1, r2, r3, lr}
    b.w     sym_aspect_call
