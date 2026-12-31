/*
 * tkhd_dsq_cave.S — 100% PIC, 0-ADRP, 0-ADR, 0-LSE, 0-Stack AArch64 Cortex-A53 Cave
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) libmpr.so
 *
 * Placement : Dead CLI function mpr::dbg::testConvLocalTimeToTrustUniversalTime
 *             (0x0985b4..0x098b74 = 1,472 B; verified 0 callers, 0 .rela.dyn, 0 peer overlap).
 * Hook Site : libmpr.so + 0x222870 inside AddVideoTrack (0x2227fc):
 *               stock: lsl w23, w23, #0x10   (f73e1053)
 *               patch: bl  #0x0985b4         (tkhd_dsq_hook)
 *
 * Behavior  :
 *   - Reads active EVF Anamorphic De-Squeeze state (0..10) from dsqmenu_c2_v2's live
 *     libmpr.so BSS bridge at libmpr_base + 0x459f10 (magic 'PBASPECT', br[1] = pb_block + 0x40,
 *     pb_block magic 'DSQ2' v1, H.data + 0x3c = dw[15] cached_state).
 *   - If dsqmenu_c2_v2 is absent, invalid, or state == 0 (Off), passes through stock w22/w23 untouched.
 *   - Horizontal squeeze (1..5 = 1.33x / 1.5x / 1.6x / 1.8x / 2.0x):
 *       scales w22 (tkhd.width 16.16) by {4/3, 3/2, 8/5, 9/5, 2/1} rounded to exact integer pixels
 *       (frac == 0, clamped <= 16384), preserving coded stsd avc1/hvc1 width untouched AND keeping
 *       GetRotateDegree (0x221760) 0/90/180/270 deg matrix verification 100% bit-exact!
 *   - Vertical squeeze (6..10 = 1.33x V .. 2.0x V, 90-deg lens mount):
 *       scales w23 (tkhd.height 16.16) by {4/3, 3/2, 8/5, 9/5, 2/1} rounded to exact integer pixels.
 *   - Preserves ALL live registers at 0x222870 (x0..x8, x19..x28 except updated w22/w23, x29, x30, sp);
 *     clobbers ONLY caller-saved scratch registers x9..x15.
 */
.section .text.cave, "ax"
.align 2

.equ CAVE_VA,         0x0985b4
.equ BSS_PB_BRIDGE,   0x459f10
.equ PC_AT_L1,        (CAVE_VA + 12)
.equ DELTA_TO_BRIDGE, (BSS_PB_BRIDGE - PC_AT_L1)

.globl tkhd_dsq_hook
tkhd_dsq_hook:
    /* 1. Execute displaced stock instruction first */
    lsl     w23, w23, #16

    /* 2. Compute libmpr_base + 0x459f10 with ZERO ADRP, ZERO ADR, ZERO stack */
    mov     x15, x30
    bl      1f
1:
    add     x9, x30, #(DELTA_TO_BRIDGE >> 12), lsl #12
    add     x9, x9,  #(DELTA_TO_BRIDGE & 0xfff)
    mov     x30, x15

    /* 3. Validate dsqmenu_c2_v2 libmpr.so bridge @ +0x459f10 */
    ldar    x10, [x9]                  /* br[0]: acquire-load magic */
    movz    x11, #0x4354
    movk    x11, #0x5045, lsl #16
    movk    x11, #0x4153, lsl #32
    movk    x11, #0x5042, lsl #48      /* 0x5042415350454354 ('PBASPECT') */
    cmp     x10, x11
    b.ne    .Lret

    ldr     x10, [x9, #8]              /* br[1]: dsq_set_pb_aspect == pb_block + 0x40 */
    cmp     x10, #0x10000
    b.lo    .Lret
    and     x11, x10, #0xfff
    cmp     x11, #0x40
    b.ne    .Lret
    sub     x10, x10, #0x40            /* x10 = page-aligned pb_block base */

    ldr     x11, [x10]                 /* lo32='DSQ2' (0x32515344), hi32=version (1) */
    movz    x12, #0x5344
    movk    x12, #0x3251, lsl #16
    movk    x12, #0x0001, lsl #32
    cmp     x11, x12
    b.ne    .Lret

    ldr     x11, [x10, #0x10]          /* H.data = 4KB RW data page */
    cmp     x11, #0x10000
    b.lo    .Lret
    tst     x11, #0xfff
    b.ne    .Lret

    add     x11, x11, #0x3c            /* &d->cached_state (dw[15]) */
    ldar    w12, [x11]
    cbz     w12, .Lret
    cmp     w12, #10
    b.hi    .Lret

    /* 4. Select axis (w14=0 -> horizontal w22; w14=1 -> vertical w23) & ratio index (0..4) */
    cmp     w12, #5
    b.hi    .Lvert
    mov     w14, #0
    sub     w13, w12, #1               /* idx = 0..4 */
    lsr     w10, w22, #16              /* orig_w (integer px) */
    b       .Lscale
.Lvert:
    mov     w14, #1
    sub     w13, w12, #6               /* idx = 0..4 */
    lsr     w10, w23, #16              /* orig_h (integer px) */

.Lscale:
    cbz     w10, .Lret
    /* idx: 0 -> *4/3 (1.33x), 1 -> *3/2 (1.5x), 2 -> *8/5 (1.6x), 3 -> *9/5 (1.8x), 4 -> *2/1 (2.0x) */
    cbz     w13, .Lr_133
    cmp     w13, #1
    b.eq    .Lr_150
    cmp     w13, #2
    b.eq    .Lr_160
    cmp     w13, #3
    b.eq    .Lr_180
    /* idx == 4: 2.0x */
    lsl     w10, w10, #1
    b       .Lclamp
.Lr_133:
    mov     w11, #4
    mov     w12, #3
    b       .Lmuldiv
.Lr_150:
    mov     w11, #3
    mov     w12, #2
    b       .Lmuldiv
.Lr_160:
    mov     w11, #8
    mov     w12, #5
    b       .Lmuldiv
.Lr_180:
    mov     w11, #9
    mov     w12, #5
.Lmuldiv:
    lsr     w13, w12, #1               /* rounding bias = div >> 1 */
    madd    w10, w10, w11, w13         /* v * mul + (div >> 1) */
    udiv    w10, w10, w12              /* rounded integer px */

.Lclamp:
    cmp     w10, #0x4000               /* clamp <= 16384 (prevents 16.16 overflow!) */
    mov     w11, #0x4000
    csel    w10, w11, w10, hi
    lsl     w10, w10, #16              /* 16.16 fixed-point with frac == 0! */
    cbnz    w14, .Lset_h
    mov     w22, w10
    ret
.Lset_h:
    mov     w23, w10
.Lret:
    ret
