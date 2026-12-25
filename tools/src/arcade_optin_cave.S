/*
 * arcade_optin_cave.S — Wave 33.2 AP RX Cave Trampoline for `arcade_optin_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 Cortex-A53
 * Cave VA: 0x01655400..0x016554FF (256 B budget inside dead .rela.dyn tail,
 *          strictly below swipe_clean_ui @ 0x01655500..0x016559FF, ~176 B used!)
 * Hook VA: 0x0179A20C (`bl #0x01E7A054`, single callsite of presenter_controller_manager::onKeyEvent
 *          in Ver. 2.01 appFw.so — strictly disjoint from menu_icons_ux @ 0x01E79E88,
 *          focus_rack @ 0x01E79E7C, shutter_dial @ 0x01E79D64, and ALL 517 existing headers!)
 *
 * Strictly 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 SVC, 0 NVRAM, 100% ASLR-safe:
 *   - Fast-path when Off (mode == 0), Armed (phase != 2), Shutdown, or L38 torn down:
 *       0 stack spills, 0 calls, preserves x0..x7 & x18..x30, tail-branches to 0x01E7A054!
 *   - Active path (mode in 1..5 && phase == ARCADE_PHASE_ACTIVE (2) && shutdown == 0):
 *       Calls hdr.e_key_hook (+0x3C) = arcade_hook_key_event(x0 = key_ev):
 *         * Return 1 (SWALLOW): drops gameplay key/dial BEFORE Sony LiveView sees it,
 *           returning w0 = w2 (0, exact stock consumed/idle return value to 0x0179A210)!
 *         * Return 0 (PASSTHROUGH): restores x0..x3 & tail-branches to 0x01E7A054
 *           (MENU, REC, PLAY [after auto-exit], S1/S2 Shutter, Power, Mode Dial, non-LiveView)!
 */
    .text
    .align 2

    .global cave_start
    .global cave_code_start
    .global cave_code_end
    .global tramp_arcade_key_guard

cave_start:
    .word 0x44435241            /* 'ARCD' magic */
    .word 0x00000001            /* ABI version 1 */

cave_code_start:

/* =========================================================================
 * Trampoline: appFw+0x0179A20C `bl #0x01E7A054`
 *   In:  x0 = presenter_controller_manager, x1 = const KeyEvent *ev,
 *        w2 = 0 (bool), w3 = suppress_flag
 *   Out: w0 = bool (0 on swallow or passthrough stock return)
 * ========================================================================= */
tramp_arcade_key_guard:
    cbz     x1, .Lpass_stock

    /* Compute x9 = appFw_base PC-relatively (0 ADRP!) */
    adr     x9, cave_start
    movz    x10, #0x5400
    movk    x10, #0x0165, lsl #16
    sub     x9, x9, x10

    /* Load fn_va = *(u64*)(appFw_base + LEAF_VA(0x05A980D8) + 0xA8 = 0x05A98180) */
    movz    x10, #0x8180
    movk    x10, #0x05A9, lsl #16
    ldr     x11, [x9, x10]
    cmp     x11, #0x40
    b.ls    .Lpass_stock
    sub     x11, x11, #0x40     /* x11 = pb_block */
    tst     x11, #0xFFF
    b.ne    .Lpass_stock

    /* Verify pb_block hdr: magic == 'ARCD', version == 1, base == appFw_base */
    ldr     w12, [x11, #0x00]
    movz    w13, #0x5241
    movk    w13, #0x4443, lsl #16
    cmp     w12, w13
    b.ne    .Lpass_stock
    ldr     w12, [x11, #0x04]
    cmp     w12, #1
    b.ne    .Lpass_stock
    ldr     x12, [x11, #0x08]
    cmp     x12, x9
    b.ne    .Lpass_stock

    /* Fast-path check on volatile data page (0 stack / 0 call when Off, Armed, or Shutdown!) */
    ldr     x12, [x11, #0x10]   /* x12 = struct arcade_data * */
    cmp     x12, #0x10, lsl #12 /* >= 0x10000 */
    b.lo    .Lpass_stock
    tst     x12, #0xFFF
    b.ne    .Lpass_stock
    ldr     w13, [x12, #0x1C]   /* d->shutdown */
    cbnz    w13, .Lpass_stock
    ldr     w13, [x12, #0x24]   /* d->mode (1..5) */
    cbz     w13, .Lpass_stock
    cmp     w13, #5
    b.hi    .Lpass_stock
    ldr     w13, [x12, #0x28]   /* d->phase (must be ARCADE_PHASE_ACTIVE == 2) */
    cmp     w13, #2
    b.ne    .Lpass_stock

    /* Active gameplay: load hdr.e_key_hook (+0x3C) and invoke arcade_hook_key_event(x0 = ev) */
    ldr     w12, [x11, #0x3C]
    cbz     w12, .Lpass_stock
    add     x12, x11, w12, uxtw

    stp     x29, x30, [sp, #-0x30]!
    mov     x29, sp
    stp     x0,  x1,  [sp, #0x10]
    stp     x2,  x3,  [sp, #0x20]

    mov     x0, x1
    blr     x12
    cbnz    w0, .Lswallow

    ldp     x2,  x3,  [sp, #0x20]
    ldp     x0,  x1,  [sp, #0x10]
    ldp     x29, x30, [sp], #0x30
.Lpass_stock:
    b       target_key_dispatch /* -> appFw+0x01E7A054 */

.Lswallow:
    ldp     x2,  x3,  [sp, #0x20]
    mov     w0, w2
    ldp     x29, x30, [sp], #0x30
    ret

cave_code_end:
