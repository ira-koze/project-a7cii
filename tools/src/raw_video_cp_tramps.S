/*
 * raw_video_cp_tramps.S — Wave 34/54.5 Path A: True Continuous 24p Internal Bayer RAW Video
 *                         ARMv7-R Thumb-2 CP Tap Hooks (`raw_video_cp_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, cpapp-b.bin base 0x00108000)
 *
 * Strictly Volatile RAM-Only (0 NAND, 0 NVRAM, 0 paid Sony licenses, 0 B appFw RX cave):
 *   - CP RX Cave : 0x00C2F5C0..0x00C2F8C0 (<= 768 B; disjoint from og_multi_cp_w15,
 *                  evffill, xpan_cp, af_spot_custom_cp, lcdfill, focusmap_og, cineei_cp,
 *                  and cp_wake_heal[_lab] cold stub @ 0x00C2FF00..0x00C2FF40!)
 *   - CP RW Mbox : 0x00116900..0x0011697F (128 B = 2 cache lines; 100% disjoint from
 *                  0x00117000 ff60p_menu, 0x00116000..0x00116820 og_multi_cp_w15,
 *                  0x00115780..0x001158C0 menus, and 0x00117380..0x001173C0 Wake-Heal!)
 *
 * Wave 54.5 Silicon-Proven Continuous RawOut Upgrade:
 *   - Full 0x0000..0x08FF (2,304-key) largest-idle Bank-1 DMM scanner + O(1) per-VSYNC re-check.
 *   - Dynamic ring auto-scaling (8->4->2->1) + PROBE_1F clamp + live 7K/4.6K DMA overrun guard.
 *   - Interleaved passthrough VSYNC cooldown (OFF_COOLDOWN / OFF_COOLDOWN_RELOAD) + live AIF30
 *     HW busy check (0xF3411380 & 1, matching pbl_aif_is_busy @ 0x00b60c60) so Sony's own
 *     0x0077e5fa -> pbl_aif_stop(30) cleanly finishes between frames with ZERO 0x2a06 (-3 EBUSY)!
 *   - Transient 0x2a06 self-healing in rawv_cp_hook_done (mode >= 2): increments drop_cnt and
 *     forces cooldown=3 instead of killing continuous capture on transient secondary-AIF busy!
 */
    .syntax unified
    .arch armv7-r
    .thumb

    .equ MBOX_ADDR,          0x00116900
    .equ MBOX_MAGIC,         0x56574152   /* 'RAWV' */
    .equ DMM_FREELIST_PTR,   0x01A8C0CC   /* *(u32*) -> 0x900 x 8B {head, tail} table */
    .equ CP_TIMER_ADDR,      0x01A6A7E0   /* Stock SetParamL0 VSYNC timestamp word */
    .equ LIVE_IMX_PTR,       0x018AEB8C   /* *(u32*) -> IMX710 obj; +0x534 = cur_mode */
    .equ AIF30_HW_REG,       0xF3411380   /* aif[30] RawOut HW enable reg (bit 0 == busy) */

    /* Mailbox offsets (128 B = 0x80 B) */
    .equ OFF_MAGIC,          0x00
    .equ OFF_VERSION,        0x04
    .equ OFF_MODE,           0x08
    .equ OFF_ENC_TYPE,       0x0C
    .equ OFF_FLAGS,          0x10
    .equ OFF_SLOT_COUNT,     0x14
    .equ OFF_SLOT_STRIDE,    0x18
    .equ OFF_RD_SEQ,         0x1C
    .equ OFF_RING_PHYS_LO,   0x20
    .equ OFF_RING_PHYS_HI,   0x24
    .equ OFF_POOL_BYTES,     0x28
    .equ OFF_PROBE_DONE,     0x2C
    .equ OFF_ACTIVE_SLOT,    0x30
    .equ OFF_COOLDOWN,       0x38
    .equ OFF_COOLDOWN_RLD,   0x3C
    .equ OFF_WR_SEQ,         0x40
    .equ OFF_DROP_CNT,       0x44
    .equ OFF_WIDTH,          0x48
    .equ OFF_HEIGHT,         0x4C
    .equ OFF_BPP,            0x50
    .equ OFF_LINE_STRIDE,    0x54
    .equ OFF_LAST_PHYS_LO,   0x58
    .equ OFF_LAST_PHYS_HI,   0x5C
    .equ OFF_OTF_OK,         0x60
    .equ OFF_OTF_RET,        0x64
    .equ OFF_CRC32,          0x68
    .equ OFF_ERR,            0x6C
    .equ OFF_TS_TICKS,       0x70
    .equ OFF_VSYNC_HITS,     0x74
    .equ OFF_DMM_OBJ_VA,     0x78
    .equ OFF_DMM_KEY,        0x7C

    /* Error codes */
    .equ ERR_OK,             0
    .equ ERR_POOL_BUSY,      1
    .equ ERR_BAD_CFG,        2
    .equ ERR_MEMOUT_CLASH,   3
    .equ ERR_SENSOR_BIG,     8

    /* Stock Ver. 2.01 resume targets (linked via ld) */
    .extern ret_setparam_passthrough      /* 0x004e2c7e */
    .extern ret_setparam_rawout           /* 0x004e2ce0 */
    .extern ret_setparam_done             /* 0x004e2e4c */

/* =========================================================================
 * Hook 1: rawv_cp_hook_vsync (patched at 0x004e2c7a, displaced `ldr.w r0, [sb, #0x70]`)
 * ========================================================================= */
    .section .text.rawv_cp, "ax", %progbits
    .global rawv_cp_hook_vsync
    .thumb_func
    .align 2
rawv_cp_hook_vsync:
    ldr     r0, .Lc_mbox
    ldr     r1, [r0, #OFF_MAGIC]
    ldr     r2, .Lc_magic
    cmp     r1, r2
    bne     .Lpassthru_near

    ldr     r1, [r0, #OFF_MODE]
    cbz     r1, .Lpassthru_near           /* mode == 0: Off -> 0 overhead stock path */
    cmp     r1, #4
    bhi     .Lpassthru_near

    /* Mark no slot active yet (0xFFFFFFFF) */
    movs    r2, #0
    mvns    r2, r2
    str     r2, [r0, #OFF_ACTIVE_SLOT]

    /* Do NOT clash with DualRec / L0 MemOut (sl != 0) or stock RawOut ([sb+0x70] != -1) */
    cmp     sl, #0
    bne     .Lclash_err
    ldr.w   r3, [sb, #0x70]
    adds    r3, #1
    bne     .Lpassthru_near

    /* Check Stills inhibit flag */
    ldr     r3, [r0, #OFF_FLAGS]
    lsls    r2, r3, #30
    bmi     .Lpool_busy

    /* Mode 1 (1-frame Silicon Gate Probe): stop immediately if probe_done != 0 */
    cmp     r1, #1
    bne     .Lchk_cooldown
    ldr     r2, [r0, #OFF_PROBE_DONE]
    cbz     r2, .Lchk_aif_busy

.Lpassthru_near:
    ldr.w   r0, [sb, #0x70]               /* displaced stock insn @ 0x004e2c7a */
    b.w     ret_setparam_passthrough

.Lchk_cooldown:
    /* Interleaved AIF-stop passthrough VSYNC: decrement cooldown and pass through RawOut=NULL! */
    ldr     r2, [r0, #OFF_COOLDOWN]
    cbz     r2, .Lchk_aif_busy
    subs    r2, #1
    str     r2, [r0, #OFF_COOLDOWN]
    b       .Lpassthru_near

.Lchk_aif_busy:
    /* Live AIF30 HW busy check (bit 0 of 0xF3411380): if still busy, pass through cleanly (0 0x2a06)! */
    lsls    r2, r3, #31                   /* bit 0 = FLAG_BYPASS_DMM (skip MMIO in synthetic mode) */
    bmi     .Lchk_cfg
    ldr     r2, .Lc_aif30
    ldr     r2, [r2]
    lsls    r2, r2, #31
    bne     .Lpassthru_near

.Lchk_cfg:
    ldr     r2, [r0, #OFF_VSYNC_HITS]
    adds    r2, #1
    str     r2, [r0, #OFF_VSYNC_HITS]

    /* Validate slot_stride (>= 64 KB) */
    ldr     r2, [r0, #OFF_SLOT_STRIDE]
    lsrs    r2, r2, #16
    beq     .Lbad_cfg

    /* Full 0x0000..0x08FF largest-idle CP LPDDR4 Bank 1 DMM scanner (unless FLAG_BYPASS_DMM) */
    lsls    r3, r3, #31
    bmi     .Lhave_phys
    push    {r4, r5, r6, r7, r8, sl, fp}

    /* Fast path: when ring_phys_lo is already locked, re-validate dmm_obj_va on EVERY VSYNC! */
    ldr     r5, [r0, #OFF_RING_PHYS_LO]
    cbz     r5, .Ldmm_discover
    ldr     r4, [r0, #OFF_DMM_OBJ_VA]
    cmp     r4, #0
    beq     .Ldmm_fail
    ldr     r6, [r4, #0x04]               /* (unit->mask & 1) != 0 */
    lsls    r6, r6, #31
    beq     .Ldmm_fail
    ldrh    r6, [r4, #0x02]               /* (unit->flags & 1) == 0 (undivided) */
    lsls    r6, r6, #31
    bne     .Ldmm_fail
    ldr     r6, [r4, #0x28]               /* unit->owner == 0 (unowned/idle) */
    cmp     r6, #0
    bne     .Ldmm_fail
    ldr     r6, [r4, #0x08]               /* base_lo (+0x08) */
    ldr     r7, [r4, #0x10]               /* rel_offset (+0x10) */
    adds    r6, r6, r7                    /* phys_lo = base_lo + rel_offset */
    ldr     r7, [r4, #0x0C]               /* base_hi (+0x0C) */
    adc     r7, r7, #0                    /* phys_hi = base_hi + carry */
    cmp     r7, #8
    bne     .Ldmm_fail
    cmp     r6, r5                        /* still matches locked ring_phys_lo? */
    bne     .Ldmm_fail
    b       .Ldmm_ok

.Ldmm_discover:
    ldr     r1, .Lc_dmm
    ldr     r1, [r1]                      /* *(u32*)0x01A8C0CC free-list table base */
    cmp     r1, #0
    beq     .Ldmm_fail

    /* Scan ALL 0x900 keys (0..0x8FF, up to 8 hops/key) for LARGEST idle Bank-1 pool!
     * r2 = key (0..0x8FF), r3 = best_size, sl = best_va, fp = best_phys_lo */
    movs    r2, #0
    movs    r3, #0
    mov     sl, r2
    mov     fp, r2

.Lkey_loop:
    ldr.w   r4, [r1, r2, lsl #3]          /* head dmm_unit_obj* = fl_tbl[key * 8] */
    cbz     r4, .Lnext_key
    movs    r8, #8                        /* max 8 hops per key free-list */

.Lhop_loop:
    lsrs    r5, r4, #28
    bne     .Lnext_key
    ldr     r5, [r4, #0x24]               /* unit->key == key? */
    cmp     r5, r2
    bne     .Lnext_hop
    ldr     r5, [r4, #0x04]               /* (unit->mask & 1) != 0 (CP LPDDR4 Bank 1)? */
    lsls    r5, r5, #31
    beq     .Lnext_hop
    ldrh    r5, [r4, #0x02]               /* (unit->flags & 1) == 0 (undivided)? */
    lsls    r5, r5, #31
    bne     .Lnext_hop
    ldr     r5, [r4, #0x28]               /* unit->owner == 0 (unowned/idle)? */
    cbnz    r5, .Lnext_hop
    ldr     r5, [r4, #0x08]               /* base_lo */
    ldr     r6, [r4, #0x0C]               /* base_hi */
    ldr     r7, [r4, #0x10]               /* rel_offset */
    adds    r5, r5, r7                    /* phys_lo = base_lo + rel_offset */
    adc     r6, r6, #0                    /* phys_hi = base_hi + carry */
    cmp     r6, #8                        /* strictly Bank 1 (0x08_xxxxxxxx) */
    bne     .Lnext_hop
    lsrs    r6, r5, #28                   /* strictly [0x10000000, 0x80000000) */
    beq     .Lnext_hop
    cmp     r6, #8
    bhs     .Lnext_hop
    ldr     r7, [r4, #0x14]               /* unit->size */
    cmp     r7, r3                        /* larger than best_size so far? */
    bls     .Lnext_hop
    adds    r6, r5, r7                    /* overflow-free < 0x80000000 check */
    bcs     .Lnext_hop
    bmi     .Lnext_hop
    mov     r3, r7                        /* best_size = size */
    mov     sl, r4                        /* best_va   = unit */
    mov     fp, r5                        /* best_phys_lo = phys_lo */

.Lnext_hop:
    ldr     r4, [r4, #0x44]               /* unit = unit->next */
    cbz     r4, .Lnext_key
    subs.w  r8, r8, #1
    bne     .Lhop_loop

.Lnext_key:
    adds    r2, #1
    cmp     r2, #0x900
    blo     .Lkey_loop

    /* Always publish largest discovered Bank-1 pool telemetry (even if 0 or too small!) */
    str     r3, [r0, #OFF_POOL_BYTES]
    movs    r2, #0
    cmp     sl, #0
    it      ne
    ldrne.w r2, [sl, #0x24]
    str     r2, [r0, #OFF_DMM_KEY]
    str.w   sl, [r0, #OFF_DMM_OBJ_VA]

    /* Lock pool if it holds at least 6 MiB (0x00600000); smaller pools -> ERR_POOL_BUSY with telemetry! */
    cmp     r3, #0x00600000
    blo     .Ldmm_fail
    str.w   fp, [r0, #OFF_RING_PHYS_LO]
    movs    r6, #8
    str     r6, [r0, #OFF_RING_PHYS_HI]
    b       .Ldmm_ok

.Ldmm_fail:
    pop     {r4, r5, r6, r7, r8, sl, fp}
.Lpool_busy:
    movs    r2, #ERR_POOL_BUSY
    b       .Lstore_err

.Ldmm_ok:
    pop     {r4, r5, r6, r7, r8, sl, fp}
    ldr     r1, [r0, #OFF_MODE]           /* reload mode after scanner */
    b       .Lhave_phys

.Lclash_err:
    movs    r2, #ERR_MEMOUT_CLASH
    b       .Lstore_err
.Lsensor_big:
    movs    r2, #ERR_SENSOR_BIG
    b       .Lstore_err
.Lbad_cfg:
    movs    r2, #ERR_BAD_CFG
.Lstore_err:
    str     r2, [r0, #OFF_ERR]
    b       .Lpassthru_near

.Lhave_phys:
    ldr     r3, [r0, #OFF_RING_PHYS_LO]
    cmp     r3, #0
    beq     .Lbad_cfg

    /* Effective slot count: mode==1 uses 1 slot; modes 2..4 require power-of-2 slot_count in 1..8 */
    cmp     r1, #1
    ite     eq
    moveq   r3, #1
    ldrne   r3, [r0, #OFF_SLOT_COUNT]
    subs    r2, r3, #1
    cmp     r2, #7
    bhi     .Lbad_cfg
    tst     r3, r2
    bne     .Lbad_cfg

    /* Overflow-safe capacity check + dynamic ring auto-scaling (8->4->2->1) & PROBE_1F clamp! */
    ldr     r6, [r0, #OFF_SLOT_STRIDE]
    ldr     r2, [r0, #OFF_POOL_BYTES]
    cbz     r2, .Lchk_sensor
    cmp     r1, #1
    bne     .Lscale_ring
    /* Mode 1 (PROBE_1F): if AP requested 64 MiB (0x04000000) and pool is 12..63 MiB, clamp stride to pool! */
    cmp     r6, r2
    bls     .Lchk_sensor
    cmp     r6, #0x04000000
    bne     .Lbad_cfg                     /* explicit oversized test stride (>64M) still fails ERR_BAD_CFG! */
    cmp     r2, #0x00C00000               /* require >= 12 MiB for safe 2.3K/3.5K probe */
    blo     .Lpool_busy
    lsrs    r6, r2, #16                   /* 64 KB aligned clamped stride <= pool_bytes */
    lsls    r6, r6, #16
    str     r6, [r0, #OFF_SLOT_STRIDE]
    b       .Lchk_sensor

.Lscale_ring:
    /* Modes 2..4: if pool < slot_stride (r2==0), loop empties r3 -> .Lbad_cfg; else shrink 8->4->2->1! */
    udiv    r2, r2, r6                    /* r2 = floor(pool_bytes / slot_stride); zero u32 overflow! */
.Lshrink_loop:
    cmp     r3, r2
    bls     .Lstore_slots
    lsrs    r3, r3, #1
    bne     .Lshrink_loop
    b       .Lbad_cfg
.Lstore_slots:
    str     r3, [r0, #OFF_SLOT_COUNT]     /* publish effective power-of-2 slot_count to AP! */

.Lchk_sensor:
    /* DMA overrun safety gate: if effective slot_stride (r6) < 52 MiB (0x03400000), refuse live 7K sensor modes! */
    cmp     r6, #0x03400000
    bhs     .Lcap_ok
    ldr     r2, .Lc_imx
    ldr     r2, [r2]
    cbz     r2, .Lcap_ok
    ldr.w   r2, [r2, #0x534]              /* live IMX710 cur_mode */
    /* Refuse 7K modes: 0x0800, 0x0840, 0x0880, 0x08c0 */
    bic     r3, r2, #0xC0                 /* 0x0800/0840/0880/08c0 -> 0x0800 */
    cmp     r3, #0x0800
    beq     .Lsensor_big
    /* Also refuse 4.6K APS-C (0x0b21, ~24 MB 16b) if stride < 24 MiB (0x01800000) */
    cmp     r6, #0x01800000
    bhs     .Lcap_ok
    movw    r3, #0x0b21
    cmp     r2, r3
    beq     .Lsensor_big

.Lcap_ok:
    /* Compute slot_idx: mode==1 uses slot 0; modes 2..4 use lock-free ring backpressure */
    cmp     r1, #1
    bne     .Lring_slot
    movs    r1, #0
    b       .Lprogram_rdc

.Lring_slot:
    ldr     r2, [r0, #OFF_SLOT_COUNT]
    subs    r2, r2, #1                    /* mask = slot_count - 1 */
    ldr     r1, [r0, #OFF_WR_SEQ]
    ldr     r3, [r0, #OFF_RD_SEQ]
    subs    r3, r1, r3                    /* in_flight = wr_seq - rd_seq */
    cmp     r3, r2                        /* in_flight > (slot_count - 1) => full! */
    bls     .Lring_has_room
    ldr     r3, [r0, #OFF_DROP_CNT]
    adds    r3, #1
    str     r3, [r0, #OFF_DROP_CNT]
    b       .Lpassthru_near

.Lring_has_room:
    ands    r1, r1, r2                    /* slot_idx = wr_seq & (slot_count - 1) */

.Lprogram_rdc:
    add     r5, sp, #0x270                /* r5 = &RdcImage (enables 16-bit Thumb [r5, #off] stores!) */
    str     r1, [r0, #OFF_ACTIVE_SLOT]
    ldr     r2, [r0, #OFF_SLOT_STRIDE]
    ldr     r3, [r0, #OFF_RING_PHYS_LO]
    mla     r3, r1, r2, r3                /* r3 = slot_phys_lo */
    ldr     r1, [r0, #OFF_RING_PHYS_HI]   /* r1 = slot_phys_hi (8) */
    str     r3, [r0, #OFF_LAST_PHYS_LO]
    str     r1, [r0, #OFF_LAST_PHYS_HI]
    ldr     r6, [r0, #OFF_ENC_TYPE]
    str     r6, [r5, #0x78]               /* RdcImage+0x78: encType */
    movs    r6, #0
    str     r6, [r0, #OFF_ERR]
    str     r6, [r5, #0x18]               /* RdcImage+0x18: memMode = 0 */
    str     r6, [r5, #0x68]               /* RdcImage+0x68 = 0 */
    movs    r6, #1
    str     r6, [r5, #0x20]               /* RdcImage+0x20: planeCnt = 1 */
    str     r6, [sp, #0x20]               /* suppress YccRawGetTiming cb 0x00b2f926 */
    str     r3, [r5, #0x28]               /* RdcImage+0x28: phys_lo */
    str     r1, [r5, #0x2c]               /* RdcImage+0x2c: phys_hi */
    str     r2, [r5, #0x30]               /* RdcImage+0x30: buf_size = slot_stride */
    b.w     ret_setparam_rawout


/* =========================================================================
 * Hook 2: rawv_cp_hook_done (patched at 0x004e2e48, displaced `add.w r0, sb, #0x548`)
 * ========================================================================= */
    .global rawv_cp_hook_done
    .thumb_func
    .align 2
rawv_cp_hook_done:
    ldr     r0, .Lc_mbox
    ldr     r2, [r0, #OFF_MAGIC]
    ldr     r3, .Lc_magic
    cmp     r2, r3
    bne     .Ldone_exit
    ldr     r2, [r0, #OFF_ACTIVE_SLOT]
    adds    r2, #1
    beq     .Ldone_exit

    /* Clear active_slot immediately */
    mvn     r2, #0
    str     r2, [r0, #OFF_ACTIVE_SLOT]

    /* Stamp EEController::SetParamL0 return status & monotonic CP timer */
    str     r1, [r0, #OFF_OTF_RET]
    ldr     r2, .Lc_timer
    ldr     r2, [r2]
    str     r2, [r0, #OFF_TS_TICKS]

    /* Read geometry filled by EEController::SetParamL0 in [sp+0x2c] (RdcImage*) */
    ldr     r2, [sp, #0x2c]
    movs    r3, #0
    movs    r4, #0
    cbz     r2, .Lgeom_store
    ldrh    r3, [r2, #4]                  /* width  = *(u16*)(rawOut + 0x04) */
    ldrh    r4, [r2, #6]                  /* height = *(u16*)(rawOut + 0x06) */
.Lgeom_store:
    str     r3, [r0, #OFF_WIDTH]
    str     r4, [r0, #OFF_HEIGHT]

    /* Compute bpp & hardware line stride matching 0x00264fe8 (encType=7 -> 12b, else 16b) */
    ldr     r2, [r0, #OFF_ENC_TYPE]
    cmp     r2, #7
    bne     .Lbpp16
    movs    r5, #12
    adds    r6, r3, #15
    bic     r6, r6, #15
    add.w   r6, r6, r6, lsl #1            /* align16(w) * 3 */
    lsrs    r6, r6, #1                    /* align16(w) * 3 / 2 */
    b       .Lstride_store
.Lbpp16:
    movs    r5, #16
    lsls    r6, r3, #1                    /* w * 2 */
.Lstride_store:
    str     r5, [r0, #OFF_BPP]
    str     r6, [r0, #OFF_LINE_STRIDE]

    /* On non-zero EEController::SetParamL0 return: self-heal transient 0x2a06 in continuous mode, else fail closed! */
    cbz     r1, .Lotf_success
    ldr     r2, [r0, #OFF_MODE]
    cmp     r2, #2
    blo     .Lotf_fatal
    movw    r2, #0x2a06
    cmp     r1, r2
    bne     .Lotf_fatal
    ldr     r2, [r0, #OFF_DROP_CNT]
    adds    r2, #1
    str     r2, [r0, #OFF_DROP_CNT]
    cmp     r2, #64                       /* fail closed if persistent (>64 drops without recovery) */
    bhi     .Lotf_fatal
    movs    r2, #3                        /* force 3 clean RawOut=NULL passthrough VSYNCs so AIF stops! */
    str     r2, [r0, #OFF_COOLDOWN]
    b       .Ldone_exit

.Lotf_fatal:
    movs    r2, #0
    str     r2, [r0, #OFF_OTF_OK]
    str     r2, [r0, #OFF_MODE]           /* auto-disarm on fatal OTF error */
    str     r1, [r0, #OFF_ERR]
    b       .Ldone_exit

.Lotf_success:
    movs    r2, #1
    str     r2, [r0, #OFF_OTF_OK]

    /* Compute IEEE 802.3 CRC-32 over 24-byte descriptor {w, h, bpp, stride, phys_lo, seq} */
    ldr     r2, [r0, #OFF_WR_SEQ]
    adds    r2, #1
    push    {r0, r2}                      /* r1 == 0 on this path! */
    ldr     r1, [r0, #OFF_LAST_PHYS_LO]
    push    {r1, r2}
    push    {r3, r4, r5, r6}
    mov     r2, sp
    movs    r3, #24
    movs    r4, #0
    mvns    r4, r4                        /* crc = 0xFFFFFFFF */
    ldr     r5, .Lc_crcpoly
.Lcrc_byte:
    ldrb    r6, [r2], #1
    eors    r4, r4, r6
    movs    r6, #8
.Lcrc_bit:
    lsrs    r4, r4, #1
    it      cs
    eorcs   r4, r4, r5
    subs    r6, #1
    bne     .Lcrc_bit
    subs    r3, #1
    bne     .Lcrc_byte
    mvns    r4, r4                        /* final ~crc */
    add     sp, #24
    pop     {r0, r2}
    movs    r1, #0                        /* restore r1 == 0 */

    str     r4, [r0, #OFF_CRC32]
    dmb     sy                            /* publish telemetry BEFORE wr_seq */
    str     r2, [r0, #OFF_WR_SEQ]

    /* Mode 1 (Safe 1-Frame Probe): set probe_done=1 & auto-disarm mode=0; Mode >= 2: arm passthrough cooldown! */
    ldr     r3, [r0, #OFF_MODE]
    cmp     r3, #1
    bne     .Larm_cooldown
    str     r3, [r0, #OFF_PROBE_DONE]
    str     r1, [r0, #OFF_MODE]           /* r1 == 0 */
    b       .Ldone_exit

.Larm_cooldown:
    ldr     r3, [r0, #OFF_COOLDOWN_RLD]
    str     r3, [r0, #OFF_COOLDOWN]

.Ldone_exit:
    add.w   r0, sb, #0x548                /* displaced stock insn @ 0x004e2e48 */
    b.w     ret_setparam_done

    .align 2
.Lc_mbox:    .word MBOX_ADDR
.Lc_magic:   .word MBOX_MAGIC
.Lc_dmm:     .word DMM_FREELIST_PTR
.Lc_timer:   .word CP_TIMER_ADDR
.Lc_imx:     .word LIVE_IMX_PTR
.Lc_aif30:   .word AIF30_HW_REG
.Lc_crcpoly: .word 0xEDB88320
