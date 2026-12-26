/*
 * rec_mag_cave.S -- Wave 43 Track 1 AP RX Cave Trampoline for `rec_mag_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 Cortex-A53
 *
 * Exclusive Disjoint AP RX Cave:
 *   - Cave VA : 0x01654800..0x016549FF (<= 512 B budget in dead .rela.dyn tail,
 *               strictly below swipe_clean_ui @ 0x01654C00, ~176 B used!)
 *   - Hook VA : 0x01BB60A0 (entry of `avail_697`, the SINGLE Ver. 2.01 availability
 *               predicate shared by Menu Focus Magnifier `grp=0x020D`, Custom Key
 *               Focus Magnifier `grp=0x054B`, Touch-to-Magnify `scr0132`, and
 *               `process_MODEL_EVENT_RESUME_FOCUS_MAGNIFIER @ 0x01B41BF0`!)
 *     Stock @ 0x01BB60A0: 0xA9BD7BFD (`stp x29, x30, [sp, #-0x30]!`)
 *     Patch @ 0x01BB60A0: `b tramp_rec_mag_avail` (`0x01BB60A0 -> 0x01654808`)
 *     Resume target     : `target_avail_697_resume = 0x01BB60A4`
 *
 * Strictly 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 SVC, 0 NVRAM, 100% ASLR-safe:
 *   - Fast-path when Row 0 (Off), Row 3 (Read-Only Probe), Shutdown, or L38 torn down:
 *       0 stack spills, 0 calls; executes exact displaced `stp x29, x30, [sp, #-0x30]!`
 *       and branches straight to `0x01BB60A4`!
 *   - Active path (mode == 1 [Auto] || mode == 2 [HUD Pill], shutdown == 0):
 *       Calls `hdr.e_haita_hook` (+0x34) = `rmag_hook_avail_697()`:
 *         * Returns 0 (LIFT -> AVAILABLE): ONLY when sysmode==3 && RecStatus in {1,2}
 *           && NormalMovie && !SQ && !UVC && all prologues valid -> returns w0=0!
 *         * Returns non-zero (FALLBACK TO STOCK): restores x29/x30, executes displaced
 *           prologue, and branches to `0x01BB60A4` (100% stock HAITA)!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
    .text
    .align 2

    .global cave_start
    .global cave_code_start
    .global cave_code_end
    .global tramp_rec_mag_avail

cave_start:
    .word 0x47414D52            /* 'RMAG' magic */
    .word 0x00000001            /* ABI version 1 */

cave_code_start:

/* =========================================================================
 * Trampoline: appFw+0x01BB60A0 (`avail_697`)
 *   In:  void (0 args; caller expects w0 == 0 AVAILABLE, w0 != 0 INHIBITED)
 *   Out: w0 == 0 (when lifted in Normal Movie REC) OR exact stock `avail_697()`
 * ========================================================================= */
tramp_rec_mag_avail:
    /* Compute x9 = appFw_base PC-relatively (0 ADRP!) */
    adr     x9, cave_start
    movz    x10, #0x4800
    movk    x10, #0x0165, lsl #16
    sub     x9, x9, x10

    /* Load fn_va = *(u64*)(appFw_base + LEAF_VA(0x05AB4BC8) + 0xA8 = 0x05AB4C70) */
    movz    x10, #0x4C70
    movk    x10, #0x05AB, lsl #16
    ldr     x11, [x9, x10]
    cmp     x11, #0x40
    b.ls    .Lpass_stock
    sub     x11, x11, #0x40     /* x11 = pb_block */
    tst     x11, #0xFFF
    b.ne    .Lpass_stock

    /* Verify pb_block hdr: magic == 'RMAG', version == 1, base == appFw_base */
    ldr     w12, [x11, #0x00]
    movz    w13, #0x4D52
    movk    w13, #0x4741, lsl #16
    cmp     w12, w13
    b.ne    .Lpass_stock
    ldr     w12, [x11, #0x04]
    cmp     w12, #1
    b.ne    .Lpass_stock
    ldr     x12, [x11, #0x08]
    cmp     x12, x9
    b.ne    .Lpass_stock

    /* Fast-path on volatile data page (0 stack spills / 0 calls when Off, Probe, or Shutdown!) */
    ldr     x12, [x11, #0x10]   /* x12 = struct rmag_data * */
    cmp     x12, #0x10, lsl #12 /* >= 0x10000 */
    b.lo    .Lpass_stock
    tst     x12, #0xFFF
    b.ne    .Lpass_stock
    ldr     w13, [x12, #0x1C]   /* d->shutdown */
    cbnz    w13, .Lpass_stock
    ldr     w13, [x12, #0x24]   /* d->mode: active ONLY for 1 (Auto) or 2 (HUD Pill)! */
    cmp     w13, #1
    b.eq    .Lactive
    cmp     w13, #2
    b.ne    .Lpass_stock

.Lactive:
    /* Load hdr.e_haita_hook (+0x34) and call rmag_hook_avail_697() */
    ldr     w12, [x11, #0x34]
    cbz     w12, .Lpass_stock
    add     x12, x11, w12, uxtw

    stp     x29, x30, [sp, #-0x10]!
    mov     x29, sp
    blr     x12
    cbz     w0, .Lallow_rec_mag

    /* Hook declined (Stills / Standby / Playback / S&Q / UVC / prologue fail) -> stock HAITA! */
    ldp     x29, x30, [sp], #0x10

.Lpass_stock:
    stp     x29, x30, [sp, #-0x30]!  /* Exact displaced instruction @ 0x01BB60A0 */
    b       target_avail_697_resume  /* -> appFw+0x01BB60A4 */

.Lallow_rec_mag:
    mov     w0, #0                   /* 0 = AVAILABLE (lifts AP HAITA in Normal Movie REC!) */
    ldp     x29, x30, [sp], #0x10
    ret

cave_code_end:
