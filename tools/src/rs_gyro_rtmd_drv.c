/*
 * rs_gyro_rtmd_drv.c — Wave 46/49 Freestanding ARMv7 Thumb-2 CP Driver for
 *                      `rs_gyro_rtmd_cp_c2_v1` (Sony ILCE-7CM2 / a7C II, Ver. 2.01).
 *
 * Strictly volatile RAM-only:
 *   - 0 B .data / 0 B .bss / 0 B .rodata / 0 B .got
 *   - 0 BKID mirror RAM writes (0x01a6b884 / 0x01a0870c read-only!)
 *   - 0 NVRAM / 0 NAND / 0 overclock
 *   - RX Cave: 0x00606f00..0x006071bf (704 B strictly inside dead SOLID UART shell
 *              `ssdbg` code + private literal pool 0x00606edc..0x006071bf; 0 callers,
 *              1 UART cmd-table ref; 0 external refs to 0x00607154..0x006071bf;
 *              0x00606edc patched to ARM32 `mov r0, #0; bx lr` safety stub;
 *              next live function @ 0x006071c0 guarded & untouched)
 *   - RW Mailbox: RS_GYRO_CTRL_REG  = 0x00115980 (own 64B cache line in SOLID BOOT)
 *                 RS_HLOCK_FILT_REG = 0x00115984 (CP-owned 6-axis gravity IIR state)
 *       0x52534730 ('RSG0', L16 default) / 0 / unknown -> 100% stock EIS passthrough
 *       0x52534731 ('RSG1') -> 1.04x minimal-crop 8-strip Gyro RS-Only Warper
 *       0x52534732 ('RSG2') -> 1.06x minimal-crop 8-strip Gyro RS-Only Warper
 *       0x52534733 ('RSG3') -> HW Horizon Lock +-10d (1.32x safe crop, 11x11 DST roll)
 *       0x52534734 ('RSG4') -> HW Horizon Lock +-15d (1.46x safe crop, 11x11 DST roll)
 *   - Always-ON Open Gate RTMD Vertical Geometry Fix (0x0013dff6 inside 0x0013dc70):
 *       V_ratio 27/32 -> 1/1 (7008x4672, 35.88x23.92 mm)
 *       V_ratio 27/16 -> 2/1 (7008x4656, 35.88x23.84 mm)
 *   - Wave 49 Hardware Horizon Lock (Hook 5 @ 0x00a9cd0a -> Apply2DRollWarpTo11x11Mesh
 *     0x00a9f80c + stock 9x9 hardware loop @ 0x00a9f92a + always-on 1 kHz 6-axis IMU
 *     packet @ 0x0171b900, 8192 LSB/g):
 *       Complementary gravity+gyro fusion + C1 soft-knee clamp guaranteeing 0 black
 *       corners on both 16:9 (+-10.5d / +-15.5d) and 3:2 Open Gate (+-12.5d / +-18.5d).
 */

#include <stdint.h>

#define RS_GYRO_CTRL_REG    0x00115980u
#define RS_HLOCK_FILT_REG   0x00115984u  /* CP-internal Q8 centideg gravity IIR state */
#define RS_IMU_ACCEL_ADDR   0x0171b900u  /* 1 kHz 6-axis IMU (ax, ay, az) int16 @ 8192 LSB/g */

#define RS_GYRO_OFF         0x52534730u  /* 'RSG0' */
#define RS_GYRO_104         0x52534731u  /* 'RSG1' */
#define RS_GYRO_106         0x52534732u  /* 'RSG2' */
#define RS_GYRO_HL10        0x52534733u  /* 'RSG3' */
#define RS_GYRO_HL15        0x52534734u  /* 'RSG4' */

#define RS_CROP_Q16_104     63015u       /* round(65536 / 1.04) = 0xF627 -> 1.040006x */
#define RS_CROP_Q16_106     61826u       /* round(65536 / 1.06) = 0xF182 -> 1.060007x */
#define RS_CROP_Q16_HL10    49648u       /* round(65536 / 1.32) = 0xC1F0 -> 1.320013x */
#define RS_CROP_Q16_HL15    44888u       /* round(65536 / 1.46) = 0xAF58 -> 1.459989x */

#define RS_ZOOM_Q12_104     0x10A4u      /* round(4096 * 1.04)  = 4260   -> 1.040039x */
#define RS_ZOOM_Q12_106     0x10F6u      /* round(4096 * 1.06)  = 4342   -> 1.060059x */
#define RS_ZOOM_Q12_HL10    0x151Fu      /* round(4096 * 1.32)  = 5407   -> 1.320068x */
#define RS_ZOOM_Q12_HL15    0x175Cu      /* round(4096 * 1.46)  = 5980   -> 1.459961x */

#define RS_MARGIN_FLOOR     0x0100u      /* 256 / 4096 =  6.25% cap floor (RS-Only) */
#define RS_MARGIN_FLOOR_HL  0x0300u      /* 768 / 4096 = 18.75% cap floor (Horizon Lock) */

#define RS_HL_MAX_169_10    1050         /* +-10.50d in 16:9 -> Z=1.307x < 1.32x */
#define RS_HL_MAX_32_10     1250         /* +-12.50d in  3:2 -> Z=1.301x < 1.32x */
#define RS_HL_MAX_169_15    1550         /* +-15.50d in 16:9 -> Z=1.439x < 1.46x */
#define RS_HL_MAX_32_15     1850         /* +-18.50d in  3:2 -> Z=1.424x < 1.46x */
#define RS_HL_KNEE_HEAD     150          /* 1.50d C1 soft saturation margin */
#define RS_HL_FILT_LIM      0x100000     /* +-40.96d in Q8 centideg (single ARM imm) */

/* Overflow-free minimax strip-0 centering (ARMv7 hardware qsub on target). */
__attribute__((used, noinline))
static int32_t rs_minimax_center_strip0(const int32_t v[9])
{
    int32_t lo = v[0];
    int32_t hi = v[0];
    for (uint32_t i = 1u; i < 9u; i++) {
        int32_t x = v[i];
        if (x < lo) lo = x;
        if (x > hi) hi = x;
    }
    int32_t mid = (lo & hi) + ((lo ^ hi) >> 1);
#if !defined(RS_GYRO_HOST_TEST) && !defined(HOST_TEST) && !defined(__APPLE__)
    int32_t res;
    __asm__("qsub %0, %1, %2" : "=r"(res) : "r"(v[0]), "r"(mid));
    return res;
#else
    uint32_t udiff = (uint32_t)v[0] - (uint32_t)mid;
    if (v[0] >= 0 && mid < 0 && (int32_t)udiff < 0) return 2147483647;
    if (v[0] < 0 && mid >= 0 && (int32_t)udiff >= 0) return (-2147483647 - 1);
    return (int32_t)udiff;
#endif
}

#if !defined(RS_GYRO_HOST_TEST) && !defined(HOST_TEST) && !defined(__APPLE__)

/* Stock Ver. 2.01 Thumb-2 targets resolved via linker script (no literal pools). */

/* Shared leaf helper: returns r4 = *(0x00115980) - 'RSG1'; preserves ALL other regs! */
__attribute__((naked, used, noinline, section(".text.rs_read_mode_r4")))
void rs_read_mode_r4(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "push    {r3}\n"
        "movw    r4, #0x5980\n"
        "movt    r4, #0x0011\n"
        "ldr     r4, [r4]\n"
        "movw    r3, #0x4731\n"
        "movt    r3, #0x5253\n"
        "subs    r4, r4, r3\n"
        "pop     {r3}\n"
        "bx      lr\n"
    );
}

/* ----------------------------------------------------------------------------
 * Hook 1: Always-ON Open Gate RTMD Vertical Geometry Fix
 * Site:   0x0013dff6 (6 B: muls r0, r4, r0; udiv sb, r0, r3 -> b.w + nop)
 * Cont:   sym_rtmd_og_cont = 0x0013dffd (0x0013dffc: mul r0, r5, r6)
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_rtmd_og_fix")))
void tramp_rtmd_og_fix(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "cmp     r4, #27\n"
        "bne     1f\n"
        "cmp     r3, #32\n"
        "bne     2f\n"
        "mov     r9, r0\n"
        "b.w     sym_rtmd_og_cont\n"
        "2:\n"
        "cmp     r3, #16\n"
        "bne     1f\n"
        "lsls    r0, r0, #1\n"
        "mov     r9, r0\n"
        "b.w     sym_rtmd_og_cont\n"
        "1:\n"
        "muls    r0, r4, r0\n"
        "udiv    r9, r0, r3\n"
        "b.w     sym_rtmd_og_cont\n"
    );
}

/* ----------------------------------------------------------------------------
 * Hook 2A: Active EIS Q16 Reciprocal Crop Ratio Override (ALL 3 call sites!)
 * Sites:   0x0013ea86, 0x0013f312, 0x0013fc02 (each 4 B: bl #0xb38a7c)
 * Safety:  orig == 0 or orig >= 65000 (SS Off/Std 1.00x) untouched.
 *          'RSG1'/'RSG2' lifts orig UP (less crop); 'RSG3'/'RSG4' clamps orig DOWN (more margin).
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_eis_crop_ratio")))
void tramp_eis_crop_ratio(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "push    {r4, lr}\n"
        "bl      sym_stock_eis_crop_ratio\n"
        "cbz     r0, 2f\n"
        "movw    r1, #65000\n"
        "cmp     r0, r1\n"
        "bhs     2f\n"
        "bl      rs_read_mode_r4\n"
        "cmp     r4, #3\n"
        "bhi     2f\n"
        "cmp     r4, #1\n"
        "bhi     1f\n"
        "movw    r1, #63015\n"
        "cmp     r4, #0\n"
        "it      ne\n"
        "movwne  r1, #61826\n"
        "cmp     r0, r1\n"
        "it      lo\n"
        "movlo   r0, r1\n"
        "pop     {r4, pc}\n"
        "1:\n"
        "movw    r1, #49648\n"
        "cmp     r4, #2\n"
        "it      ne\n"
        "movwne  r1, #44888\n"
        "cmp     r0, r1\n"
        "it      hi\n"
        "movhi   r0, r1\n"
        "2:\n"
        "pop     {r4, pc}\n"
    );
}

/* ----------------------------------------------------------------------------
 * Hook 2B: Active EIS Q12 Zoom Override (ZERO BKID writes!)
 * Site:    0x0013eb0c (8 B: muls r0,r2,r0; lsrs r0,r0,#12; str.w r0,[fp,#0x6c])
 * Cont:    sym_eis_zoom_cont = 0x0013eb15 (0x0013eb14: ldrh.w r2, [sl, #0xe])
 * Safety:  Active EIS ([sl+0x14] in {2,3,4}) ONLY:
 *          'RSG1'/'RSG2' clamps r2 DOWN to 0x10A4/0x10F6;
 *          'RSG3'/'RSG4' lifts  r2 UP   to 0x151F/0x175C (only when r2 > 0x1000).
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_eis_zoom_q12")))
void tramp_eis_zoom_q12(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "push    {r4, lr}\n"
        "bl      rs_read_mode_r4\n"
        "cmp     r4, #3\n"
        "bhi     3f\n"
        "ldr.w   r3, [sl, #0x14]\n"
        "subs    r3, #2\n"
        "cmp     r3, #2\n"
        "bhi     3f\n"
        "cmp     r4, #1\n"
        "bhi     1f\n"
        "movw    r3, #0x10a4\n"
        "cmp     r4, #0\n"
        "it      ne\n"
        "movwne  r3, #0x10f6\n"
        "cmp     r2, r3\n"
        "it      hi\n"
        "movhi   r2, r3\n"
        "b       3f\n"
        "1:\n"
        "cmp.w   r2, #0x1000\n"
        "bls     3f\n"
        "movw    r3, #0x151f\n"
        "cmp     r4, #2\n"
        "it      ne\n"
        "movwne  r3, #0x175c\n"
        "cmp     r2, r3\n"
        "it      lo\n"
        "movlo   r2, r3\n"
        "3:\n"
        "pop     {r4, lr}\n"
        "muls    r0, r2, r0\n"
        "lsrs    r0, r0, #12\n"
        "str.w   r0, [fp, #0x6c]\n"
        "b.w     sym_eis_zoom_cont\n"
    );
}

/* ----------------------------------------------------------------------------
 * Hook 3: Active EIS Margin Cap Floor (ZERO BKID writes!)
 * Site:   0x00b397b6 inside SetStblzMargin (8 B: ldrh.w r6,[r6,#0x44]; mul r5,r6,r3)
 * Cont:   sym_margin_cont = 0x00b397bf (0x00b397be: asrs r3, r5, #0xc)
 * Floor:  0x0100 (6.25%) in RSG1/RSG2; 0x0300 (18.75%) in RSG3/RSG4 (Horizon Lock).
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_stblz_margin_floor")))
void tramp_stblz_margin_floor(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "ldrh.w  r6, [r6, #0x44]\n"
        "push    {r4, lr}\n"
        "bl      rs_read_mode_r4\n"
        "cmp     r4, #3\n"
        "bhi     1f\n"
        "mov.w   r5, #0x100\n"
        "cmp     r4, #1\n"
        "it      hi\n"
        "movhi.w r5, #0x300\n"
        "cmp     r6, r5\n"
        "it      lo\n"
        "movlo   r6, r5\n"
        "1:\n"
        "pop     {r4, lr}\n"
        "mul     r5, r6, r3\n"
        "b.w     sym_margin_cont\n"
    );
}

/* ----------------------------------------------------------------------------
 * Hook 4: Symmetrically Minimax-Centered Strip-0 Frame Shift
 * Sites:  0x00aa28aa (GetFrameShift1) & 0x00aa2a1a (GetFrameShift2)
 * Active: 'RSG1'..'RSG4' (cancels X/Y wander so full margin serves RS / Horizon Lock).
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_centered_strip0")))
void tramp_centered_strip0(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "push    {r4, r5, r6, lr}\n"
        "bl      rs_read_mode_r4\n"
        "cmp     r4, #3\n"
        "bls     1f\n"
        "pop     {r4, r5, r6, lr}\n"
        "b.w     sym_get_strip0_pos\n"
        "1:\n"
        "mov     r4, r1\n"
        "mov     r5, r2\n"
        "sub     sp, #72\n"
        "mov     r1, sp\n"
        "add     r2, sp, #36\n"
        "bl      sym_get_9strip_pos\n"
        "mov     r0, sp\n"
        "bl      rs_minimax_center_strip0\n"
        "str     r0, [r4]\n"
        "add     r0, sp, #36\n"
        "bl      rs_minimax_center_strip0\n"
        "str     r0, [r5]\n"
        "add     sp, #72\n"
        "pop     {r4, r5, r6, pc}\n"
    );
}

/* ----------------------------------------------------------------------------
 * Hook 5: In-Camera Hardware Video Horizon Lock (11x11 DST 2D Roll Warp)
 * Site:   0x00a9cd0a inside Build2DWarpMesh (4 B: bl #0xa9f80c -> bl tramp_horizon_roll_warp)
 * Stock:  100% passthrough to sym_apply_roll_warp (0x00a9f80d) unless 'RSG3'/'RSG4'.
 * Active: Exact 40-byte stack frame of 0x00a9f80c; reads always-on 1 kHz 6-axis IMU
 *         @ 0x0171b900 (ax, ay, az @ 8192 LSB/g), computes gravity roll atan2(-ay, -az)
 *         with vertical-pitch fade, fuses via Q8 IIR @ 0x00115984 with Sony HPF gyro
 *         *(int16_t*)(ctx+0x3e), applies aspect-aware C1 soft-knee clamp (0 black corners!),
 *         computes Q13 (1-cos, +-sin), and tail-branches to Sony's verified Ver. 2.01 9x9
 *         mesh rotation loop sym_apply_roll_loop (0x00a9f92b) whose epilogue returns cleanly.
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_horizon_roll_warp")))
void tramp_horizon_roll_warp(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        /* Exact 40-byte stack frame matching stock Apply2DRollWarpTo11x11Mesh (0x00a9f80c) */
        "push    {r4, r5, r6, r7, lr}\n"
        "push.w  {r8, sb, sl, fp}\n"
        "sub     sp, #4\n"

        /* Dispatch: 'RSG3' (mode=0) / 'RSG4' (mode=1); everything else -> stock 0x00a9f80c! */
        "bl      rs_read_mode_r4\n"
        "subs    r4, #2\n"
        "cmp     r4, #1\n"
        "bls     1f\n"
        "add     sp, #4\n"
        "pop.w   {r8, sb, sl, fp}\n"
        "pop     {r4, r5, r6, r7, lr}\n"
        "b.w     sym_apply_roll_warp\n"

        /* Active Horizon Lock: honor ctx[4] (enable_roll_warp = 0 when SS Off/Std!) */
        "1:\n"
        "ldrb    r5, [r0, #4]\n"
        "cmp     r5, #0\n"
        "beq.w   9f\n"
        "mov     r8, r4\n"               /* r8 = mode (0=HL10, 1=HL15) */
        "mov     r6, r0\n"               /* r6 = ctx */
        "mov     fp, r1\n"               /* fp = grid_x (stock 0x00a9f92a reg) */
        "mov     sl, r2\n"               /* sl = grid_y (stock 0x00a9f92a reg) */
        "mov     r4, r3\n"               /* r4 = mesh_x (stock 0x00a9f92a reg) */

        /* Read always-on 1 kHz 6-axis IMU accel (ax, ay, az) @ 0x0171b900 (8192 LSB/g) */
        "movw    r0, #0xb900\n"
        "movt    r0, #0x0171\n"
        "ldrsh.w r1, [r0]\n"             /* ax (+Forward) */
        "ldrsh.w r2, [r0, #2]\n"         /* ay (+Right) */
        "ldrsh.w r3, [r0, #4]\n"         /* az (+Down, -8192 upright) */
        "rsbs    r3, r3, #0\n"           /* v = -az */
        "movs    r0, #0\n"               /* grav_cdeg = 0 */
        "cmp.w   r3, #2048\n"            /* inverted / >75 deg / uninit guard */
        "ble     2f\n"
        "cmp     r1, #0\n"               /* aax = |ax| */
        "it      mi\n"
        "rsbmi   r1, r1, #0\n"
        "movw    r7, #7500\n"            /* pitch >= 66.3 deg singularity guard */
        "cmp     r1, r7\n"
        "bge     2f\n"
        "rsbs    r2, r2, #0\n"           /* u = -ay (+CW right-side-down) */
        "mov     r5, r2\n"               /* r5 holds sign of u */
        "cmp     r2, #0\n"
        "it      mi\n"
        "rsbmi   r2, r2, #0\n"           /* au = |u| */
        "cmp     r2, r3\n"
        "itte    lo\n"
        "lsllo   r2, r2, #12\n"
        "udivlo  r2, r2, r3\n"           /* t = (au << 12) / v in [0..4095] */
        "movhs.w r2, #4096\n"
        "mul     r3, r2, r2\n"
        "lsrs    r3, r3, #12\n"          /* t2 = (t * t) >> 12 */
        "movw    ip, #1780\n"
        "mul     r3, r3, ip\n"
        "movw    ip, #5730\n"
        "sub.w   r3, ip, r3, lsr #12\n"  /* 5730 - ((t2 * 1780) >> 12) */
        "mul     r0, r2, r3\n"
        "lsrs    r0, r0, #12\n"          /* mag = (t * (...)) >> 12 */
        "cmp     r5, #0\n"
        "it      mi\n"
        "rsbmi   r0, r0, #0\n"           /* restore sign of u */
        "movw    r2, #5452\n"            /* smooth pitch fade 41.7..66.3 deg (span 2048 = 1<<11) */
        "cmp     r1, r2\n"
        "ble     2f\n"
        "subs    r7, r7, r1\n"           /* 7500 - aax */
        "muls    r0, r7, r0\n"
        "asrs    r0, r0, #11\n"

        /* 6-axis complementary fusion (Q8 IIR @ 0x00115984 + Sony HPF gyro [ctx+0x3e]) */
        "2:\n"
        "movw    r5, #0x5984\n"
        "movt    r5, #0x0011\n"
        "ldr     r1, [r5]\n"
        "add.w   r2, r1, #0x100000\n"
        "cmp.w   r2, #0x200000\n"
        "it      hi\n"
        "movhi   r1, #0\n"
        "lsls    r0, r0, #8\n"
        "subs    r0, r0, r1\n"
        "add.w   r1, r1, r0, asr #4\n"   /* filt += ((grav << 8) - filt) >> 4 */
        "str     r1, [r5]\n"
        "ldrsh.w r0, [r6, #0x3e]\n"      /* Sony HPF gyro roll_cdeg */
        "add.w   r0, r0, r1, asr #8\n"   /* fused_cdeg = (filt >> 8) + stock_roll_cdeg */

        /* Aspect-aware C1 soft-knee clamp (head = 150 cdeg; 0 black corners!) */
        "ldrh    r1, [r6, #0x24]\n"      /* W */
        "ldrh    r2, [r6, #0x26]\n"      /* H */
        "add.w   r2, r2, r2, lsl #1\n"   /* 3*H */
        "cmp.w   r2, r1, lsl #1\n"       /* 3*H < 2*W => lo (16:9), hs (3:2 OG) */
        "movw    r1, #1100\n"            /* RSG3 3:2 knee (max 1250 = 12.50d) */
        "movw    r2, #1700\n"            /* RSG4 3:2 knee (max 1850 = 18.50d) */
        "itt     lo\n"
        "movwlo  r1, #900\n"             /* RSG3 16:9 knee (max 1050 = 10.50d) */
        "movwlo  r2, #1400\n"            /* RSG4 16:9 knee (max 1550 = 15.50d) */
        "cmp.w   r8, #0\n"
        "it      ne\n"
        "movne   r1, r2\n"               /* r1 = knee */
        "mov     r7, r0\n"               /* r7 holds sign of fused roll */
        "cmp     r0, #0\n"
        "it      mi\n"
        "rsbmi   r0, r0, #0\n"           /* a = |fused| */
        "cmp     r0, r1\n"
        "bls     3f\n"
        "subs    r2, r0, r1\n"           /* ex = a - knee */
        "movs    r0, #150\n"
        "muls    r0, r2, r0\n"           /* 150 * ex */
        "adds    r2, #150\n"             /* 150 + ex */
        "udiv    r0, r0, r2\n"
        "adds    r0, r0, r1\n"           /* a = knee + (150 * ex) / (150 + ex) */
        "3:\n"
        "cbz     r0, 9f\n"

        /* Integer Q13 (c1 = +(1-cos)*8192, sb = -sin(theta)*8192) -> Sony 9x9 HW loop */
        "movw    r1, #2928\n"
        "muls    r0, r1, r0\n"
        "add.w   r0, r0, #1024\n"
        "lsrs    r0, r0, #11\n"          /* x = (a * 2928 + 1024) >> 11 (Q13 rad) */
        "mul     r2, r0, r0\n"
        "lsrs    r2, r2, #13\n"          /* x2 = (x * x) >> 13 */
        "movw    r1, #4067\n"
        "muls    r1, r2, r1\n"
        "lsrs    r1, r1, #13\n"          /* r1 = c1 = +(1 - cos)*8192 */
        "muls    r2, r0, r2\n"
        "lsrs    r2, r2, #13\n"
        "movw    r3, #10923\n"
        "muls    r2, r3, r2\n"
        "sub.w   sb, r0, r2, lsr #16\n"  /* sb = +sin|theta|*8192 */
        "cmp     r7, #0\n"
        "it      pl\n"
        "rsbpl.w sb, sb, #0\n"           /* sb < 0 for CW roll > 0 (exact Sony sign!) */
        "ldr     r2, [sp, #40]\n"        /* r2 = mesh_y (5th arg) */
        "mov.w   ip, #0\n"               /* ip = row = 0 */
        "b.w     sym_apply_roll_loop\n"  /* 0x00a9f92b -> executes 9x9 loop & returns! */

        "9:\n"
        "add     sp, #4\n"
        "pop.w   {r8, sb, sl, fp}\n"
        "pop     {r4, r5, r6, r7, pc}\n"
    );
}

#else /* RS_GYRO_HOST_TEST */

/* Bit-exact Host C models mirroring the Thumb-2 CP driver instruction-for-instruction. */
static inline uint32_t rs_clamp_eis_crop_q16(uint32_t orig, uint32_t reg)
{
    if (orig == 0u || orig >= 65000u) return orig;
    uint32_t m = reg - RS_GYRO_104;
    if (m <= 1u) {
        uint32_t tgt = (m == 0u) ? RS_CROP_Q16_104 : RS_CROP_Q16_106;
        return (orig < tgt) ? tgt : orig;
    }
    if (m <= 3u) {
        uint32_t tgt = (m == 2u) ? RS_CROP_Q16_HL10 : RS_CROP_Q16_HL15;
        return (orig > tgt) ? tgt : orig;
    }
    return orig;
}

static inline int32_t rs_imu_grav_roll_cdeg(int32_t ax, int32_t ay, int32_t az)
{
    int32_t v = -az;
    if (v <= 2048) return 0;
    int32_t aax = (ax < 0) ? -ax : ax;
    if (aax >= 7500) return 0;
    int32_t u = -ay;
    int32_t neg = (u < 0);
    uint32_t au = (uint32_t)(neg ? -u : u);
    uint32_t t = (au >= (uint32_t)v) ? 4096u : ((au << 12) / (uint32_t)v);
    uint32_t t2 = (t * t) >> 12;
    uint32_t mag = (t * (5730u - ((t2 * 1780u) >> 12))) >> 12;
    int32_t g = neg ? -(int32_t)mag : (int32_t)mag;
    if (aax > 5452) {
        g = (g * (7500 - aax)) >> 11;
    }
    return g;
}

static inline int32_t rs_hlock_soft_clamp(int32_t roll_cdeg, int32_t max_cdeg)
{
    int32_t neg = (roll_cdeg < 0);
    int32_t a = neg ? -roll_cdeg : roll_cdeg;
    int32_t knee = max_cdeg - RS_HL_KNEE_HEAD;
    if (a > knee) {
        int32_t ex = a - knee;
        a = knee + (RS_HL_KNEE_HEAD * ex) / (RS_HL_KNEE_HEAD + ex);
    }
    return neg ? -a : a;
}

static inline void rs_q13_c1_sb(int32_t roll_cdeg, int32_t *out_c1, int32_t *out_sb)
{
    int32_t neg = (roll_cdeg < 0);
    uint32_t a = (uint32_t)(neg ? -roll_cdeg : roll_cdeg);
    uint32_t x = (a * 2928u + 1024u) >> 11;
    uint32_t x2 = (x * x) >> 13;
    uint32_t c1 = (x2 * 4067u) >> 13;
    uint32_t s  = x - ((((x * x2) >> 13) * 10923u) >> 16);
    *out_c1 = (int32_t)c1;
    *out_sb = neg ? (int32_t)s : -(int32_t)s;
}

uint32_t rs_host_rtmd_og_fix(uint32_t act_h, uint32_t v_numer, uint32_t v_denom)
{
    if (v_numer == 27u) {
        if (v_denom == 32u) return act_h;
        if (v_denom == 16u) return act_h << 1;
    }
    return (act_h * v_numer) / v_denom;
}

uint32_t rs_host_eis_crop_ratio(uint32_t orig, uint32_t reg)
{
    return rs_clamp_eis_crop_q16(orig, reg);
}

uint32_t rs_host_eis_zoom_q12(uint32_t base_zoom, uint32_t eis_zoom, uint32_t ss_mode, uint32_t reg)
{
    uint32_t r2 = eis_zoom;
    uint32_t m = reg - RS_GYRO_104;
    if (m <= 3u && (ss_mode - 2u) <= 2u) {
        if (m <= 1u) {
            uint32_t tgt = (m == 0u) ? RS_ZOOM_Q12_104 : RS_ZOOM_Q12_106;
            if (r2 > tgt) r2 = tgt;
        } else if (r2 > 0x1000u) {
            uint32_t tgt = (m == 2u) ? RS_ZOOM_Q12_HL10 : RS_ZOOM_Q12_HL15;
            if (r2 < tgt) r2 = tgt;
        }
    }
    return (base_zoom * r2) >> 12;
}

uint32_t rs_host_margin_floor(uint32_t raw_cap, uint32_t reg)
{
    uint32_t m = reg - RS_GYRO_104;
    if (m <= 3u) {
        uint32_t flr = (m <= 1u) ? RS_MARGIN_FLOOR : RS_MARGIN_FLOOR_HL;
        if (raw_cap < flr) return flr;
    }
    return raw_cap;
}

void rs_host_centered_strip0(uint32_t reg, const int32_t p9[9], const int32_t y9[9],
                             int32_t *out_p, int32_t *out_y)
{
    if ((reg - RS_GYRO_104) > 3u) {
        *out_p = p9[0];
        *out_y = y9[0];
        return;
    }
    *out_p = rs_minimax_center_strip0(p9);
    *out_y = rs_minimax_center_strip0(y9);
}

int32_t rs_host_horizon_roll_warp(uint32_t reg, const uint8_t *ctx,
                                  const int32_t *grid_x, const int32_t *grid_y,
                                  int16_t *mesh_x, int16_t *mesh_y,
                                  int32_t ax, int32_t ay, int32_t az,
                                  int32_t *filt_state)
{
    uint32_t mode = reg - RS_GYRO_HL10;
    if (mode > 1u) {
        return 0; /* Stock passthrough to sym_apply_roll_warp (0x00a9f80c) */
    }
    if (ctx[4] == 0u) {
        return 1;
    }
    int32_t grav = rs_imu_grav_roll_cdeg(ax, ay, az);
    int32_t filt = *filt_state;
    if ((uint32_t)(filt + RS_HL_FILT_LIM) > (uint32_t)(RS_HL_FILT_LIM * 2)) {
        filt = 0;
    }
    filt += ((grav << 8) - filt) >> 4;
    *filt_state = filt;

    int32_t fused = (filt >> 8) + (int32_t)*(const int16_t *)(ctx + 0x3eu);
    uint32_t is_wide = ((uint32_t)*(const uint16_t *)(ctx + 0x24u) * 2u
                      > (uint32_t)*(const uint16_t *)(ctx + 0x26u) * 3u);
    int32_t max_cdeg = (mode == 0u)
        ? (is_wide ? RS_HL_MAX_169_10 : RS_HL_MAX_32_10)
        : (is_wide ? RS_HL_MAX_169_15 : RS_HL_MAX_32_15);

    int32_t clamped = rs_hlock_soft_clamp(fused, max_cdeg);
    if (clamped == 0) {
        return 1;
    }
    int32_t c1 = 0, sb = 0;
    rs_q13_c1_sb(clamped, &c1, &sb);

    /* Exact model of Sony's 0x00a9f92a..0x00a9f98a 9x9 mesh rotation loop! */
    int32_t r8 = -c1;
    int16_t *mx = mesh_x + 12;
    int16_t *my = mesh_y + 12;
    for (uint32_t r = 0u; r < 9u; r++) {
        int32_t gy = grid_y[r];
        for (uint32_t c = 0u; c < 9u; c++) {
            int32_t ox = mx[c];
            int32_t oy = my[c];
            int32_t xc = grid_x[c] - ox;
            int32_t yc = gy - oy;
            int32_t dx = (xc * r8 - yc * sb) >> 13;
            int32_t dy = (xc * sb + yc * r8) >> 13;
            mx[c] = (int16_t)(ox - dx);
            my[c] = (int16_t)(oy - dy);
        }
        mx += 11;
        my += 11;
    }
    return 1;
}

#endif /* RS_GYRO_HOST_TEST */
