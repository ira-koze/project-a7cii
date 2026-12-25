/*
 * raw_video_cp_tramps.S — Wave 34 Path A: True Continuous 24p Internal Bayer RAW Video
 *                         ARMv7-R Thumb-2 CP Tap Hooks (`raw_video_cp_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, cpapp-b.bin base 0x00108000)
 *
 * Strictly Volatile RAM-Only (0 NAND, 0 NVRAM, 0 paid Sony licenses, 0 B appFw RX cave):
 *   - CP RX Cave : 0x00C2F5C0..0x00C2F7A0 (<= 480 B; disjoint from og_multi_cp_w15,
 *                  evffill, xpan_cp, af_spot_custom_cp, lcdfill, focusmap_og, cineei_cp,
 *                  and cp_wake_heal[_lab] cold stub @ 0x00C2FF00..0x00C2FF40!)
 *   - CP RW Mbox : 0x00116900..0x0011697F (128 B = 2 cache lines; 100% disjoint from
 *                  0x00117000 ff60p_menu, 0x00116000..0x00116820 og_multi_cp_w15,
 *                  0x00115780..0x001158C0 menus, and 0x00117380..0x001173C0 Wake-Heal!)
 *
 * Ver. 2.01 Disassembly Proofs (cpapp-b.bin):
 *   - Hook 1 @ 0x004e2c7a (SyncUtilityCamCore::SetParamL0):
 *       Displaced stock insn: d9 f8 70 00 (`ldr.w r0, [sb, #0x70]`)
 *       Resume passthrough  : 0x004e2c7e (`adds r0, #1; beq 0x4e2cc4`)
 *       Resume rawOut active: 0x004e2ce0 (`ldr.w r0, [sb, #0x6f0]; mov sl, r5`)
 *       Stack RdcImage @ [sp + 0x270]:
 *         +0x18 ([sp+0x288]) = memMode (0 = contiguous extent)
 *         +0x20 ([sp+0x290]) = planeCnt (1)
 *         +0x28 ([sp+0x298]) = phys_lo (u32)
 *         +0x2c ([sp+0x29c]) = phys_hi (u32, 0x00000008 for CP LPDDR4)
 *         +0x30 ([sp+0x2a0]) = buf_size (u32, slot_stride bytes)
 *         +0x68 ([sp+0x2d8]) = 0
 *         +0x78 ([sp+0x2e8]) = encType (0x00=16b BYPASS_RDC, 0x07=12b packed RdcL0)
 *         [sp + 0x20]        = 1 (suppress factory YccRawGetTiming callback 0x00b2f926)
 *         r5                 = sp + 0x270
 *   - Hook 2 @ 0x004e2e48 (immediately after EEController::SetParamL0 returns in r1):
 *       Displaced stock insn: 09 f5 a9 60 (`add.w r0, sb, #0x548`)
 *       Resume              : 0x004e2e4c (`movw r2, #0x50; ldm.w r0, {r3, r4, r5, r6}`)
 *       Live inputs         : r1 = EEController return (0=OK), [sp+0x2c] = RdcImage* (r5)
 *       Dead scratch regs   : r0, r2, r3, r4, r5, r6 (all overwritten at 0x004e2e48..0x004e2e50)
 *   - DMM Free-List Table   : *(u32*)0x01A8C0CC + key * 8 -> head dmm_unit_obj*
 *       For DmmCfg key 0x0047 (333 MiB Stills RAW pool, idle in Movie/LiveView):
 *         unit+0x02 (u16 flags)  : bit 0 == 0 (undivided)
 *         unit+0x10 (u32 phys_lo): CP LPDDR4 base offset
 *         unit+0x14 (u32 size)   : pool capacity in bytes (0x14D00000 = 333 MiB)
 *         unit+0x24 (u32 key)    : 0x00000047
 *         unit+0x28 (u32 owner)  : 0 (unowned / idle)
 *   - CP Monotonic Timer    : *(u32*)0x01A6A7E0 (refreshed every VSYNC at 0x004e2fde)
 */
    .syntax unified
    .arch armv7-r
    .thumb

    .equ MBOX_ADDR,          0x00116900
    .equ MBOX_MAGIC,         0x56574152   /* 'RAWV' */
    .equ DMM_FREELIST_PTR,   0x01A8C0CC   /* *(u32*) -> 0x900 x 8B {head, tail} table */
    .equ DMM_KEY_0047,       0x00000047   /* 333 MiB Primary Stills RAW pool (idle in Movie) */
    .equ DMM_KEY_0047_OFF,   (0x47 * 8)   /* 0x238 */
    .equ CP_TIMER_ADDR,      0x01A6A7E0   /* Stock SetParamL0 VSYNC timestamp word */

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

    /* Flags & error codes */
    .equ FLAG_BYPASS_DMM,    0x01
    .equ FLAG_STILLS_INHIB,  0x02
    .equ ERR_OK,             0
    .equ ERR_POOL_BUSY,      1
    .equ ERR_BAD_CFG,        2
    .equ ERR_MEMOUT_CLASH,   3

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
    bne     .Lchk_cfg
    ldr     r2, [r0, #OFF_PROBE_DONE]
    cbnz    r2, .Lpassthru_near
    b       .Lchk_cfg

.Lpassthru_near:
    ldr.w   r0, [sb, #0x70]               /* displaced stock insn @ 0x004e2c7a */
    b.w     ret_setparam_passthrough

.Lchk_cfg:
    ldr     r2, [r0, #OFF_VSYNC_HITS]
    adds    r2, #1
    str     r2, [r0, #OFF_VSYNC_HITS]

    /* Validate slot_stride (>= 64 KB) */
    ldr     r2, [r0, #OFF_SLOT_STRIDE]
    lsrs    r2, r2, #16
    beq     .Lbad_cfg

    /* Verify DmmCfg 0x0047 idle ownership (unless FLAG_BYPASS_DMM set for Oracle/override) */
    lsls    r3, r3, #31
    bmi     .Lhave_phys
    push    {r4, r5}
    ldr     r4, .Lc_dmm
    ldr     r4, [r4]
    cmp     r4, #0x00108000
    blo     .Ldmm_fail
    ldr.w   r4, [r4, #DMM_KEY_0047_OFF]   /* head dmm_unit_obj* for key 0x0047 */
    cmp     r4, #0x00108000
    blo     .Ldmm_fail
    ldr     r5, [r4, #0x24]               /* unit->key == 0x0047? */
    cmp     r5, #DMM_KEY_0047
    bne     .Ldmm_fail
    ldrh    r5, [r4, #0x02]               /* (unit->flags & 1) == 0 (undivided)? */
    lsls    r5, r5, #31
    bne     .Ldmm_fail
    ldr     r5, [r4, #0x28]               /* unit->owner == 0 (unowned/idle)? */
    cbnz    r5, .Ldmm_fail
    /* Pool 0x0047 is 100% idle! Store unit VA, pool size, and resolve phys if ring_phys_lo==0 */
    str     r4, [r0, #OFF_DMM_OBJ_VA]
    ldr     r5, [r4, #0x14]
    str     r5, [r0, #OFF_POOL_BYTES]
    ldr     r5, [r0, #OFF_RING_PHYS_LO]
    cbnz    r5, .Ldmm_ok
    ldr     r5, [r4, #0x10]
    cbz     r5, .Ldmm_fail
    str     r5, [r0, #OFF_RING_PHYS_LO]
    movs    r5, #8                        /* 0x08_xxxxxxxx CP LPDDR4 */
    str     r5, [r0, #OFF_RING_PHYS_HI]
.Ldmm_ok:
    pop     {r4, r5}
    b       .Lhave_phys

.Ldmm_fail:
    pop     {r4, r5}
.Lpool_busy:
    movs    r2, #ERR_POOL_BUSY
    b       .Lstore_err
.Lclash_err:
    movs    r2, #ERR_MEMOUT_CLASH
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
    cmp     r3, #0
    beq     .Lbad_cfg
    cmp     r3, #8
    bhi     .Lbad_cfg
    subs    r2, r3, #1
    tst     r3, r2
    bne     .Lbad_cfg

    /* Overflow-safe pool capacity check: when pool_bytes != 0, require slot_stride <= floor(pool_bytes / eff_slots) */
    ldr     r2, [r0, #OFF_POOL_BYTES]
    cbz     r2, .Lcap_ok
    udiv    r2, r2, r3                    /* r2 = floor(pool_bytes / eff_slots); zero u32 overflow! */
    ldr     r3, [r0, #OFF_SLOT_STRIDE]
    cmp     r3, r2
    bhi     .Lbad_cfg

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
    movs    r2, #0
    mvns    r2, r2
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

    /* Fail-closed if EEController::SetParamL0 returned non-zero error */
    cbz     r1, .Lotf_success
    movs    r2, #0
    str     r2, [r0, #OFF_OTF_OK]
    str     r2, [r0, #OFF_MODE]           /* auto-disarm on OTF error */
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

    /* If mode == 1 (Safe 1-Frame Probe), set probe_done=1 & auto-disarm mode=0 */
    ldr     r3, [r0, #OFF_MODE]
    cmp     r3, #1
    bne     .Ldone_exit
    movs    r4, #1
    str     r4, [r0, #OFF_PROBE_DONE]
    str     r1, [r0, #OFF_MODE]           /* r1 == 0 */

.Ldone_exit:
    add.w   r0, sb, #0x548                /* displaced stock insn @ 0x004e2e48 */
    b.w     ret_setparam_done

    .align 2
.Lc_mbox:    .word MBOX_ADDR
.Lc_magic:   .word MBOX_MAGIC
.Lc_dmm:     .word DMM_FREELIST_PTR
.Lc_timer:   .word CP_TIMER_ADDR
.Lc_crcpoly: .word 0xEDB88320