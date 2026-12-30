/*
 * arcade_optin_cave.S — Wave 45.1 Dual Key + Multi-Touch AP RX Cave for `arcade_optin_c2_v1`
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), AArch64 Cortex-A53
 * Cave VA: 0x01655400..0x016554FF (256 B budget inside dead .rela.dyn tail,
 *          strictly below swipe_clean_ui @ 0x01655500..0x016559FF, <= 248 B used!)
 * Hook VAs:
 *   1. 0x0179A20C (`bl #0x01E7A054`, presenter_controller_manager::onKeyEvent) -> tramp_arcade_key_guard
 *   2. 0x0179A0C8 (`bl #0x01794F30`, raw 0x270 capacitive touch prep)         -> tramp_arcade_touch_guard
 *
 * Strictly 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD, 0 SVC, 0 NVRAM, 100% ASLR-safe:
 *   - Fast-path when Off (mode == 0), Armed (phase != 2), Shutdown, or L38 torn down:
 *       0 stack spills, 0 calls, preserves x0..x7 & x18..x30, tail-branches to stock!
 *   - Active path (mode in 1..5 && phase == ARCADE_PHASE_ACTIVE (2) && shutdown == 0):
 *       Calls hdr.e_key_hook (+0x3C) = arcade_hook_event(x0, x1, x2, w3 = kind):
 *         * kind == 0 (KeyEvent @ 0x0179A20C):
 *             Return 1 (SWALLOW): drops gameplay key/dial BEFORE Sony LiveView sees it!
 *             Return 0 (PASSTHROUGH): restores x0..x3 & tail-branches to 0x01E7A054!
 *         * kind == 1 (Raw 0x270 Touch @ 0x0179A0C8):
 *             Invokes stock 0x01794F30 cleanly inside C, latches vari-angle rotated
 *             2-finger 640x480 touch, and returns 1 (suppresses LiveView Touch Shutter /
 *             Touch AF while working even when Sony Touch Operation is Off)!
 */
    .text
    .align 2

    .global cave_start
    .global cave_code_start
    .global cave_code_end
    .global tramp_arcade_key_guard
    .global tramp_arcade_touch_guard

cave_start:
    .word 0x44435241            /* 'ARCD' magic */
    .word 0x00000001            /* ABI version 1 */

cave_code_start:

/* Entry 1 (+0x08): appFw+0x0179A20C `bl #0x01E7A054` */
tramp_arcade_key_guard:
    cbz     x1, .Lpass_key
    mov     w14, #0             /* kind = 0 (KeyEvent) */
    b       .Lcommon_check
.Lpass_key:
    b       target_key_dispatch

/* Entry 2 (+0x18): appFw+0x0179A0C8 `bl #0x01794F30` */
tramp_arcade_touch_guard:
    cmp     w1, #0x270
    b.ne    .Lpass_touch
    cbz     x2, .Lpass_touch
    mov     w14, #1             /* kind = 1 (Raw 0x270 Touch) */

.Lcommon_check:
    adr     x9, cave_start
    movz    x10, #0x5400
    movk    x10, #0x0165, lsl #16
    sub     x9, x9, x10         /* x9 = appFw_base (0 ADRP!) */

    movz    x10, #0x8180
    movk    x10, #0x05A9, lsl #16
    ldr     x11, [x9, x10]      /* *(LEAF_VA + 0xA8) */
    cmp     x11, #0x10, lsl #12
    b.lo    .Lpass_either
    sub     x11, x11, #0x40     /* x11 = pb_block */
    tst     x11, #0xFFF
    b.ne    .Lpass_either

    ldp     w12, w13, [x11, #0x00]
    movz    w15, #0x5241
    movk    w15, #0x4443, lsl #16
    cmp     w12, w15
    ccmp    w13, #1, #4, eq
    b.ne    .Lpass_either

    ldp     x12, x13, [x11, #0x08]  /* x12 = hdr.base, x13 = hdr.data */
    cmp     x12, x9
    b.ne    .Lpass_either
    cmp     x13, #0x10, lsl #12
    b.lo    .Lpass_either
    tst     x13, #0xFFF
    b.ne    .Lpass_either

    ldr     w12, [x13, #0x1C]       /* d->shutdown */
    cbnz    w12, .Lpass_either
    ldp     w12, w15, [x13, #0x24]  /* w12 = d->mode, w15 = d->phase */
    sub     w12, w12, #1
    cmp     w12, #4                 /* mode in 1..5 */
    ccmp    w15, #2, #0, ls         /* phase == ARCADE_PHASE_ACTIVE (2) */
    b.ne    .Lpass_either

    ldr     w12, [x11, #0x3C]       /* hdr.e_key_hook */
    cbz     w12, .Lpass_either
    add     x12, x11, w12, uxtw

    stp     x29, x30, [sp, #-0x40]!
    mov     x29, sp
    stp     x0,  x1,  [sp, #0x10]
    stp     x2,  x3,  [sp, #0x20]
    str     w14, [sp, #0x30]

    mov     w3,  w14                /* arg3 = kind (0=key, 1=touch) */
    blr     x12

    ldr     w14, [sp, #0x30]
    ldp     x2,  x3,  [sp, #0x20]
    cbnz    w14, .Lret_touch
    cbnz    w0,  .Lswallow_key

    ldp     x0,  x1,  [sp, #0x10]
    ldp     x29, x30, [sp], #0x40
    b       target_key_dispatch

.Lswallow_key:
    mov     w0,  w2
.Lret_touch:
    ldp     x29, x30, [sp], #0x40
    ret

.Lpass_either:
    cbz     w14, .Lpass_key
.Lpass_touch:
    b       target_touch_prep

cave_code_end:
