/*
 * proxy_autogate_cave.S — Wave 32.1: Smart Proxy Auto-Gate + ExcMgr INT_MIN Resume Guard
 *                         (`proxy_autogate_c2_v1`, Levels 18/19/20, appFw.so)
 *
 * Placed strictly inside appFw.so free dead .rela.dyn gap 0x01655A00..0x01655B5F (<= 352 B max,
 * well below evf_auto_debounce_cave @ 0x01655E00..0x01655E94; 0 collisions across ALL peer headers!).
 *
 * Strictly Volatile RAM-Only: 0 NAND writes, 0 NVRAM writes, 0 paid Sony license touches,
 * 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 stack traffic.
 *
 * Hook 1 @ appFw.so + 0x03554EF4 (infra_wrapper_mpr::detail::convert2proxyParams, replacing `cbz w0, #0x3554f3c`)
 * Hook 2 @ appFw.so + 0x02470F4C (ExcMgr::run_exclusion helper 0x02470f14, replacing `ldrsw x2, [x1, #8]`)
 * Hook 3 @ appFw.so + 0x02470E4C (ExcMgr::run_exclusion twin helper 0x02470e18, replacing `ldrsw x2, [x1, #4]`)
 */
.text
.balign 4

.equ CAVE_VA_IMM,        0x01655A00
.equ PRXG_MAGIC,         0x47585250  /* 'PRXG' */
.equ FF60_LEAF_AVAIL,    (0x05AA80B0 + 0xA8)
.equ FF60_MAGIC,         0x50303646  /* 'F60P' */
.equ WH_LEAF_AVAIL,      (0x05A053E0 + 0xA8)
.equ WH_MAGIC_LAB,       0x4C414857  /* 'WHAL' */

.global cave_start
.global tramp_proxy_gate
.global tramp_excmgr_guard
.global tramp_excmgr_guard2

cave_start:
    .word   PRXG_MAGIC               /* +0x00: read by xpan_stills_c2_v1 to detect active Auto-Gate */
    .word   0x00000001               /* +0x04: ABI version 1 */

/*
 * Helper probe_peer (0 stack traffic, 0 ADRP):
 *   In:  x12 = appFw_base, w11 = leaf_avail_off, w10 = expected_magic, x16 = return_addr
 *   Out: x14 = validated peer blk (or 0 if absent/stock/invalid), w9 = ph->version, x15 = ph->data
 *   Clobbers: x9, x13, x14, x15, flags
 */
probe_peer:
    ldr     x13, [x12, x11]          /* fn_va = *(appFw_base + leaf_avail_off) */
    cmp     x13, #0x10, lsl #12      /* fn_va >= 0x10000 */
    b.lo    .Lp_fail
    sub     x14, x13, x12            /* reject stock .text pointers inside [appFw_base, appFw_base + 0x04000000) */
    lsr     x14, x14, #26
    cbz     x14, .Lp_fail
    and     x14, x13, #~0xfff        /* blk = fn_va & ~0xfff */
    ldr     w15, [x14, #0x00]        /* ph->magic */
    cmp     w15, w10
    b.ne    .Lp_fail
    ldr     w9, [x14, #0x04]         /* w9 = ph->version */
    ldr     x15, [x14, #0x08]        /* ph->base == appFw_base */
    cmp     x15, x12
    b.ne    .Lp_fail
    ldr     w15, [x14, #0x18]        /* ph->e_avail / ph->tick_off: blk + off == fn_va */
    add     x15, x14, x15
    cmp     x15, x13
    b.ne    .Lp_fail
    ldr     x15, [x14, #0x10]        /* x15 = ph->data */
    cmp     x15, #0x10, lsl #12      /* data >= 0x10000 */
    b.lo    .Lp_fail
    tst     x15, #0xfff              /* data 4KB-aligned */
    b.ne    .Lp_fail
    ret     x16
.Lp_fail:
    mov     x14, xzr
    ret     x16

/* ---- Hook 1: convert2proxyParams @ 0x03554EF4 (stock: cbz w0, #0x3554f3c) ---- */
tramp_proxy_gate:
    cbnz    w0, .Lstock_off          /* user already set Proxy = OFF (1) or INVALID (2) */

    /* Unconditional auto-mute for 100p (w3==8) and 119.88p (w3==9) — 0 av-cam.bin Proxy descriptors */
    cmp     w3, #8
    b.eq    .Lauto_mute
    cmp     w3, #9
    b.eq    .Lauto_mute

    /* Always preserve Proxy ON for 23.98p (0), 24p (1), 25p (2) — keeps 5.7K..6.9K play57proxy intact! */
    cmp     w3, #2
    b.ls    .Lpass_on

    /* Only 29.97p (3), 50p (5), 59.94p (7) can need dynamic peer gating */
    cmp     w3, #3
    b.eq    .Lneed_peer
    cmp     w3, #5
    b.eq    .Lneed_peer
    cmp     w3, #7
    b.ne    .Lpass_on

.Lneed_peer:
    /* x12 = appFw_base = &cave_start - CAVE_VA_IMM (0 ADRP, 100% PIC) */
    adr     x10, cave_start
    ldr     w11, lit_cave_va
    sub     x12, x10, x11

    /* Probe Peer 1: ff60p_menu_c2_v1 ('F60P', version 1 or 2) */
    ldr     w11, lit_ff60_avail
    ldr     w10, lit_ff60_magic
    adr     x16, .+8
    b       probe_peer
    cbz     x14, .Lcheck_whlab
    sub     w13, w9, #1
    cmp     w13, #1
    b.hi    .Lcheck_whlab

    /* Confirmed ff60p_menu_c2_v1 loaded (Flagship --mode multi):
     *   - 29.97p (w3==3) is stock 16:9 -> keep Proxy ON!
     *   - 50p/59.94p (w3==5/7): auto-mute iff cur_mode != 0 (v2: dw[9]@+0x24, v1: dw[3]@+0x0c) */
    cmp     w3, #3
    b.eq    .Lpass_on
    cmp     w9, #2
    b.lo    .Lff60_v1
    ldr     w11, [x15, #0x24]        /* v2: cur_mode */
    ldr     w13, [x15, #0x4c]        /* v2: avcam_mode (belt-and-suspenders 2CORE 2560/1600 guard) */
    orr     w11, w11, w13
    b       .Lff60_chk
.Lff60_v1:
    ldr     w11, [x15, #0x0c]        /* v1: dw[3] */
.Lff60_chk:
    cbnz    w11, .Lauto_mute
    b       .Lpass_on

    /* Probe Peer 2: cp_wake_heal_lab_c2_v1 ('WHAL', version 1; ONLY when ff60p_menu is absent!) */
.Lcheck_whlab:
    ldr     w11, lit_wh_avail
    ldr     w10, lit_wh_magic
    adr     x16, .+8
    b       probe_peer
    cbz     x14, .Lpass_on
    cmp     w9, #1
    b.ne    .Lpass_on

    /* Confirmed --mode menus-only Lab silicon mode at w3 in {3, 5, 7}: auto-mute Proxy! */
.Lauto_mute:
    mov     w0, #1                   /* PROXY_RECORDING_OFF */
    b       target_proxy_off_write   /* 0x03554F00: Sony's exact clean PROXY_OFF param writer */

.Lpass_on:
    b       target_proxy_on          /* 0x03554F3C: stock PROXY_RECORDING_ON path */

.Lstock_off:
    b       target_proxy_off_chk     /* 0x03554EF8: stock w0 != 0 check */

/* ---- Hook 2: ExcMgr::run_exclusion @ 0x02470F4C (stock: ldrsw x2, [x1, #8]) ---- */
tramp_excmgr_guard:
    ldrsw   x2, [x1, #8]             /* stock 0x02470F4C */
    tbnz    x2, #31, .Lexcmgr_skip   /* INT_MIN (0x80000000) sentinel -> clean epilogue, 0 SEGV! */
    b       target_excmgr_cont       /* 0x02470F50: stock `lsl x2, x2, #3` */
.Lexcmgr_skip:
    b       target_excmgr_ret        /* 0x02471050: stock epilogue (restores x19..x25, x29, x30, ret) */

/* ---- Hook 3: ExcMgr twin helper 0x02470e18 @ 0x02470E4C (stock: ldrsw x2, [x1, #4]) ---- */
tramp_excmgr_guard2:
    ldrsw   x2, [x1, #4]             /* stock 0x02470E4C */
    tbnz    x2, #31, .Lexcmgr2_skip  /* INT_MIN (0x80000000) sentinel -> clean epilogue, 0 SEGV! */
    b       target_excmgr2_cont      /* 0x02470E50: stock `lsl x2, x2, #3` */
.Lexcmgr2_skip:
    b       target_excmgr2_ret       /* 0x02470F00: stock epilogue (restores x19..x24, x29, x30, ret) */

.balign 4
lit_cave_va:
    .word   CAVE_VA_IMM
lit_ff60_avail:
    .word   FF60_LEAF_AVAIL
lit_ff60_magic:
    .word   FF60_MAGIC
lit_wh_avail:
    .word   WH_LEAF_AVAIL
lit_wh_magic:
    .word   WH_MAGIC_LAB
