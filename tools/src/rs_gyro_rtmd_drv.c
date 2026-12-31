/*
 * rs_gyro_rtmd_drv.c — Wave 46 Freestanding ARMv7 Thumb-2 CP Driver for
 *                      `rs_gyro_rtmd_cp_c2_v1` (Sony ILCE-7CM2 / a7C II, Ver. 2.01).
 *
 * Strictly volatile RAM-only:
 *   - 0 B .data / 0 B .bss / 0 B .rodata / 0 B .got
 *   - 0 BKID mirror RAM writes (0x01a6b884 / 0x01a0870c read-only!)
 *   - 0 NVRAM / 0 NAND / 0 overclock
 *   - RX Cave: 0x00606f00..0x006070ff (inside dead SOLID UART shell `ssdbg`
 *              0x00606edc..0x00607153; 0 callers, 1 UART cmd-table ref only;
 *              0x00606edc patched to ARM32 `mov r0, #0; bx lr` safety stub)
 *   - RW Mailbox: RS_GYRO_CTRL_REG = 0x00115980 (own 64B cache line in SOLID BOOT)
 *       0x52534730 ('RSG0', L16 default) / 0 / unknown -> 100% stock EIS passthrough
 *       0x52534731 ('RSG1') -> 1.04x minimal-crop 8-strip Gyro RS-Only Warper
 *       0x52534732 ('RSG2') -> 1.06x minimal-crop 8-strip Gyro RS-Only Warper
 *   - Always-ON Open Gate RTMD Vertical Geometry Fix (0x0013dff6 inside 0x0013dc70):
 *       V_ratio 27/32 -> 1/1 (7008x4672, 35.88x23.92 mm)
 *       V_ratio 27/16 -> 2/1 (7008x4656, 35.88x23.84 mm)
 */

#include <stdint.h>

#define RS_GYRO_CTRL_REG   0x00115980u
#define RS_GYRO_OFF        0x52534730u  /* 'RSG0' */
#define RS_GYRO_104        0x52534731u  /* 'RSG1' */
#define RS_GYRO_106        0x52534732u  /* 'RSG2' */

#define RS_CROP_Q16_104    63015u       /* round(65536 / 1.04) = 0xF627 -> 1.040006x */
#define RS_CROP_Q16_106    61826u       /* round(65536 / 1.06) = 0xF182 -> 1.060007x */
#define RS_ZOOM_Q12_104    0x10A4u      /* round(4096 * 1.04)  = 4260   -> 1.040039x */
#define RS_ZOOM_Q12_106    0x10F6u      /* round(4096 * 1.06)  = 4342   -> 1.060059x */
#define RS_MARGIN_FLOOR    0x0100u      /* 256 / 4096 = 6.25% cap floor */

/* Overflow-free minimax strip-0 centering:
 * Given 9 cumulative gyro strip positions v[0..8], returns v[0] - mid where
 * mid = floor((min(v) + max(v)) / 2), saturated to int32_t.
 * Because ApplyStblz8Strip (0x00aa1502) and GetFrameShift1 (0x00aa287a) apply
 * identical sign flips (0x01a0870c bits 4/5 + 0x00ac103a) and strip deltas are
 * delta[k] = S(v[k+1]) - S(v[k]), replacing v[0] by v[0] - mid makes every
 * strip boundary k land at S(v[k] - mid), cancelling translation drift and
 * halving peak warp excursion around the frame center. */
static inline int32_t rs_minimax_center_strip0(const int32_t v[9])
{
    int32_t lo = v[0];
    int32_t hi = v[0];
    for (uint32_t i = 1u; i < 9u; i++) {
        int32_t x = v[i];
        if (x < lo) lo = x;
        if (x > hi) hi = x;
    }
    int32_t mid = (lo & hi) + ((lo ^ hi) >> 1);
    uint32_t udiff = (uint32_t)v[0] - (uint32_t)mid;
    if (v[0] >= 0 && mid < 0 && (int32_t)udiff < 0) {
        return 2147483647;
    }
    if (v[0] < 0 && mid >= 0 && (int32_t)udiff >= 0) {
        return (-2147483647 - 1);
    }
    return (int32_t)udiff;
}

static inline uint32_t rs_clamp_eis_crop_q16(uint32_t orig, uint32_t reg)
{
    uint32_t tgt;
    if (reg == RS_GYRO_104) {
        tgt = RS_CROP_Q16_104;
    } else if (reg == RS_GYRO_106) {
        tgt = RS_CROP_Q16_106;
    } else {
        return orig;
    }
    /* Lift reciprocal active area fraction ONLY when stock Active EIS cropped (0 < orig < tgt).
     * Never touch orig == 0 or orig >= tgt (e.g. SteadyShot Off/Standard). */
    if (orig != 0u && orig < tgt) {
        return tgt;
    }
    return orig;
}

#ifndef RS_GYRO_HOST_TEST

/* Stock Ver. 2.01 Thumb-2 targets resolved via linker script (no literal pools). */
extern uint32_t sym_stock_eis_crop_ratio(uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3);
extern void     sym_get_strip0_pos(uint32_t bank, int32_t *out_p, int32_t *out_y);
extern void     sym_get_9strip_pos(uint32_t bank, int32_t *p9, int32_t *y9);

static inline uint32_t rs_read_ctrl_reg(void)
{
    return *(const volatile uint32_t *)RS_GYRO_CTRL_REG;
}

/* ----------------------------------------------------------------------------
 * Hook 1: Always-ON Open Gate RTMD Vertical Geometry Fix
 * Site:   0x0013dff6 (6 B: muls r0, r4, r0; udiv sb, r0, r3 -> b.w + nop)
 * Cont:   sym_rtmd_og_cont = 0x0013dffd (0x0013dffc: mul r0, r5, r6)
 * Live:   r0=act_h (dead at 0x0013dffc), r3=V_denom, r4=V_numer, sb(r9)=output.
 *         Preserves r1..r8, sl, fp, ip, lr, sp untouched!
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
 * -------------------------------------------------------------------------- */
__attribute__((used, noinline, section(".text.tramp_eis_crop_ratio")))
uint32_t tramp_eis_crop_ratio(uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3)
{
    uint32_t orig = sym_stock_eis_crop_ratio(r0, r1, r2, r3);
    return rs_clamp_eis_crop_q16(orig, rs_read_ctrl_reg());
}

/* ----------------------------------------------------------------------------
 * Hook 2B: Active EIS Q12 Zoom Override (ZERO BKID writes!)
 * Site:    0x0013eb0c (8 B: muls r0,r2,r0; lsrs r0,r0,#12; str.w r0,[fp,#0x6c])
 * Cont:    sym_eis_zoom_cont = 0x0013eb15 (0x0013eb14: ldrh.w r2, [sl, #0xe])
 * Live:    r0=base_zoom (updated to combined Q12 zoom!), r1=[sl+0x59] (PRESERVED!),
 *          r2=eis_zoom_q12 (dead at 0x0013eb14), sl=ctx, fp=out, r3=dead scratch.
 * Safety:  Clamps r2 DOWN only when ctrl in {'RSG1','RSG2'} AND [sl+0x14] in {2,3,4}
 *          (Active EIS genuinely enabled) AND r2 > target_q12.
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_eis_zoom_q12")))
void tramp_eis_zoom_q12(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "push    {r4, lr}\n"
        "movw    r3, #0x5980\n"
        "movt    r3, #0x0011\n"
        "ldr     r3, [r3]\n"
        "movw    r4, #0x4731\n"
        "movt    r4, #0x5253\n"
        "cmp     r3, r4\n"
        "bne     1f\n"
        "movw    r4, #0x10a4\n"
        "b       2f\n"
        "1:\n"
        "adds    r4, #1\n"
        "cmp     r3, r4\n"
        "bne     3f\n"
        "movw    r4, #0x10f6\n"
        "2:\n"
        "ldr.w   r3, [sl, #0x14]\n"
        "subs    r3, #2\n"
        "cmp     r3, #2\n"
        "bhi     3f\n"
        "cmp     r2, r4\n"
        "it      hi\n"
        "movhi   r2, r4\n"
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
 * Live:   r0, r1, r2, r3, r4, r7..r12, ip, lr ALL preserved; r6=cap_ratio, r5=r6*r3.
 * -------------------------------------------------------------------------- */
__attribute__((naked, used, section(".text.tramp_stblz_margin_floor")))
void tramp_stblz_margin_floor(void)
{
    __asm__ volatile (
        ".syntax unified\n"
        "ldrh.w  r6, [r6, #0x44]\n"
        "push    {r4, lr}\n"
        "movw    r5, #0x5980\n"
        "movt    r5, #0x0011\n"
        "ldr     r5, [r5]\n"
        "movw    r4, #0x4731\n"
        "movt    r4, #0x5253\n"
        "subs    r5, r5, r4\n"
        "cmp     r5, #1\n"
        "bhi     1f\n"
        "cmp     r6, #0x100\n"
        "it      lo\n"
        "movlo   r6, #0x100\n"
        "1:\n"
        "pop     {r4, lr}\n"
        "mul     r5, r6, r3\n"
        "b.w     sym_margin_cont\n"
    );
}

/* ----------------------------------------------------------------------------
 * Hook 4: Symmetrically Minimax-Centered Strip-0 Frame Shift
 * Sites:  0x00aa28aa (GetFrameShift1) & 0x00aa2a1a (GetFrameShift2)
 *         (both 4 B: bl #0xaa1c7e -> bl tramp_centered_strip0)
 * -------------------------------------------------------------------------- */
__attribute__((used, noinline, section(".text.tramp_centered_strip0")))
void tramp_centered_strip0(uint32_t bank, int32_t *out_p, int32_t *out_y)
{
    uint32_t reg = rs_read_ctrl_reg();
    if (reg != RS_GYRO_104 && reg != RS_GYRO_106) {
        sym_get_strip0_pos(bank, out_p, out_y);
        return;
    }
    int32_t p9[9];
    int32_t y9[9];
    sym_get_9strip_pos(bank, p9, y9);
    *out_p = rs_minimax_center_strip0(p9);
    *out_y = rs_minimax_center_strip0(y9);
}

#else /* RS_GYRO_HOST_TEST */

/* Host-testable C models mirroring the exact Thumb-2 driver logic bit-for-bit. */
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
    uint32_t tgt = 0u;
    if (reg == RS_GYRO_104)      tgt = RS_ZOOM_Q12_104;
    else if (reg == RS_GYRO_106) tgt = RS_ZOOM_Q12_106;
    if (tgt != 0u && (ss_mode - 2u) <= 2u && r2 > tgt) {
        r2 = tgt;
    }
    return (base_zoom * r2) >> 12;
}

uint32_t rs_host_margin_floor(uint32_t raw_cap, uint32_t reg)
{
    if ((reg - RS_GYRO_104) <= 1u && raw_cap < RS_MARGIN_FLOOR) {
        return RS_MARGIN_FLOOR;
    }
    return raw_cap;
}

void rs_host_centered_strip0(uint32_t reg, const int32_t p9[9], const int32_t y9[9],
                             int32_t *out_p, int32_t *out_y)
{
    if (reg != RS_GYRO_104 && reg != RS_GYRO_106) {
        *out_p = p9[0];
        *out_y = y9[0];
        return;
    }
    *out_p = rs_minimax_center_strip0(p9);
    *out_y = rs_minimax_center_strip0(y9);
}

#endif /* RS_GYRO_HOST_TEST */
