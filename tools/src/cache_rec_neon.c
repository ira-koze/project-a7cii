/*
 * cache_rec_neon.c — Dedicated Cortex-A53 Integer NEON + Bit-Exact Scalar Kernel for
 *                    Wave 50 Track 50A In-Camera Video Pre-Record (`cache_rec_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Compiled as its own TU (`-mcpu=cortex_a53 -O2`, 0 FP-arith, 0 ADRP, 0 ARMv8.1 LSE,
 * 0 R_AARCH64_ABS64, -ffreestanding -fno-builtin) while `cache_rec_block.c` remains
 * strictly `-mgeneral-regs-only` (0 FP/SIMD registers)!
 *
 * Implements:
 *   1. Vectorized ARM64 NEON UYVY -> YCbCr 4:2:0 row deinterleaver (`vld4_u8`, `vzip_u8`)
 *   2. Vectorized ARM64 NEON 4-lane Parallel Loeffler 8x8 Integer 2D FDCT
 *      (`vtrn1q_s32`/`vtrn2q_s32`, `vtrn1q_s64`/`vtrn2q_s64`, `vrshrq_n_s32`,
 *       `vmlaq_n_s32` — 0-LSB BIT-EXACT to Scalar Reference!)
 *   3. Pure-Integer Baseline ISO/IEC 10918-1 Motion-JPEG Encoder (SOI/APP0/DQT/SOF0/DHT/SOS/EOI)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "cache_rec_core.h"

#if defined(__ARM_NEON) && !defined(CREC_FORCE_SCALAR)
#include <arm_neon.h>
#define CREC_USE_NEON 1
#else
#define CREC_USE_NEON 0
#endif

/* =========================================================================
 * 1. UYVY -> Planar YCbCr 4:2:0 Row Converter (NEON vld4_u8 16 px/iter fast path)
 * ========================================================================= */
void crec_uyvy_row_to_420(const crec_u8 *uyvy_row, crec_u32 src_w, crec_u32 dst_w,
                          crec_u8 *dst_y, crec_u8 *dst_cb, crec_u8 *dst_cr,
                          crec_u32 emit_chroma) {
    if (!uyvy_row || !dst_y || src_w < 2u || dst_w < 2u) return;

    if (src_w == dst_w) {
        crec_u32 x = 0u;
#if CREC_USE_NEON
        for (; x + 16u <= dst_w; x += 16u) {
            /* Deinterleave 8 UYVY macropixels (32 B) -> U[8], Y0[8], V[8], Y1[8] */
            uint8x8x4_t p = vld4_u8(uyvy_row + x * 2u);
            uint8x8x2_t yz = vzip_u8(p.val[1], p.val[3]);
            vst1_u8(dst_y + x,      yz.val[0]);
            vst1_u8(dst_y + x + 8u, yz.val[1]);
            if (emit_chroma && dst_cb && dst_cr) {
                vst1_u8(dst_cb + (x >> 1u), p.val[0]);
                vst1_u8(dst_cr + (x >> 1u), p.val[2]);
            }
        }
#endif
        for (; x + 2u <= dst_w; x += 2u) {
            const crec_u8 *p = uyvy_row + x * 2u;
            dst_y[x + 0u] = p[1];
            dst_y[x + 1u] = p[3];
            if (emit_chroma && dst_cb && dst_cr) {
                dst_cb[x >> 1u] = p[0];
                dst_cr[x >> 1u] = p[2];
            }
        }
        return;
    }

    /* General aspect-preserving nearest-macropixel scaling (e.g. 640 -> 480 for 3:2) */
    for (crec_u32 x = 0u; x + 2u <= dst_w; x += 2u) {
        crec_u32 sx = ((x * src_w) / dst_w) & ~1u;
        if (sx + 1u >= src_w) sx = (src_w >= 2u) ? (src_w - 2u) : 0u;
        const crec_u8 *p = uyvy_row + sx * 2u;
        dst_y[x + 0u] = p[1];
        dst_y[x + 1u] = p[3];
        if (emit_chroma && dst_cb && dst_cr) {
            dst_cb[x >> 1u] = p[0];
            dst_cr[x >> 1u] = p[2];
        }
    }
}

/* =========================================================================
 * 2. Exact 8x8 Integer Loeffler 2D FDCT (Bit-Exact NEON == Scalar!)
 *    Constants: 13-bit fractional Loeffler butterfly (same exact constants as IJG)
 *    Output: 64 DCT coefficients scaled by 8x (exact match for division by 8*Q[i]).
 * ========================================================================= */
#if !CREC_USE_NEON
/* Exact floor((x + 2^(sh-1)) / 2^sh), 0-LSB bit-identical to ARM64 NEON vrshrq_n_s32(x, sh)! */
static inline crec_i32 crec_rshr_s32(crec_i32 x, crec_u32 sh) {
    crec_i32 half = 1 << (sh - 1u);
    crec_i32 s = x + half;
    if (s >= 0) return s >> sh;
    crec_u32 mag = (crec_u32)(-(crec_i64)s);
    return -(crec_i32)((mag + ((1u << sh) - 1u)) >> sh);
}
#else
/* Transpose 4x4 int32x4_t submatrix in-place using ARM64 NEON trn1/trn2 */
static inline void crec_trn4x4_s32(int32x4_t *r0, int32x4_t *r1, int32x4_t *r2, int32x4_t *r3) {
    int32x4_t t0 = vtrn1q_s32(*r0, *r1);
    int32x4_t t1 = vtrn2q_s32(*r0, *r1);
    int32x4_t t2 = vtrn1q_s32(*r2, *r3);
    int32x4_t t3 = vtrn2q_s32(*r2, *r3);
    *r0 = vreinterpretq_s32_s64(vtrn1q_s64(vreinterpretq_s64_s32(t0), vreinterpretq_s64_s32(t2)));
    *r1 = vreinterpretq_s32_s64(vtrn1q_s64(vreinterpretq_s64_s32(t1), vreinterpretq_s64_s32(t3)));
    *r2 = vreinterpretq_s32_s64(vtrn2q_s64(vreinterpretq_s64_s32(t0), vreinterpretq_s64_s32(t2)));
    *r3 = vreinterpretq_s32_s64(vtrn2q_s64(vreinterpretq_s64_s32(t1), vreinterpretq_s64_s32(t3)));
}

/* 4-lane parallel Loeffler 1D FDCT Pass 1 (in: [-128..127], out: 4x scaled) */
static inline void crec_loeffler_pass1_4(int32x4_t v[8]) {
    int32x4_t tmp0  = vaddq_s32(v[0], v[7]);
    int32x4_t tmp7  = vsubq_s32(v[0], v[7]);
    int32x4_t tmp1  = vaddq_s32(v[1], v[6]);
    int32x4_t tmp6  = vsubq_s32(v[1], v[6]);
    int32x4_t tmp2  = vaddq_s32(v[2], v[5]);
    int32x4_t tmp5  = vsubq_s32(v[2], v[5]);
    int32x4_t tmp3  = vaddq_s32(v[3], v[4]);
    int32x4_t tmp4  = vsubq_s32(v[3], v[4]);

    int32x4_t tmp10 = vaddq_s32(tmp0, tmp3);
    int32x4_t tmp13 = vsubq_s32(tmp0, tmp3);
    int32x4_t tmp11 = vaddq_s32(tmp1, tmp2);
    int32x4_t tmp12 = vsubq_s32(tmp1, tmp2);

    v[0] = vshlq_n_s32(vaddq_s32(tmp10, tmp11), 2);
    v[4] = vshlq_n_s32(vsubq_s32(tmp10, tmp11), 2);

    int32x4_t z1 = vmulq_n_s32(vaddq_s32(tmp12, tmp13), 4433);
    v[2] = vrshrq_n_s32(vmlaq_n_s32(z1, tmp13, 6270), 11);
    v[6] = vrshrq_n_s32(vmlaq_n_s32(z1, tmp12, -15137), 11);

    int32x4_t z2 = vaddq_s32(tmp4, tmp7);
    int32x4_t z3 = vaddq_s32(tmp5, tmp6);
    int32x4_t z4 = vaddq_s32(tmp4, tmp6);
    int32x4_t z5 = vaddq_s32(tmp5, tmp7);
    int32x4_t z6 = vmulq_n_s32(vaddq_s32(z4, z5), 9633);

    tmp4 = vmulq_n_s32(tmp4, 2446);
    tmp5 = vmulq_n_s32(tmp5, 16819);
    tmp6 = vmulq_n_s32(tmp6, 25172);
    tmp7 = vmulq_n_s32(tmp7, 12299);
    z2   = vmulq_n_s32(z2,  -7373);
    z3   = vmulq_n_s32(z3,  -20995);
    z4   = vaddq_s32(vmulq_n_s32(z4, -16069), z6);
    z5   = vaddq_s32(vmulq_n_s32(z5, -3196),  z6);

    v[7] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp4, z2), z4), 11);
    v[5] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp5, z3), z5), 11);
    v[3] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp6, z3), z4), 11);
    v[1] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp7, z2), z5), 11);
}

/* 4-lane parallel Loeffler 1D FDCT Pass 2 (in: Pass 1 out, out: 8x scaled) */
static inline void crec_loeffler_pass2_4(int32x4_t v[8]) {
    int32x4_t tmp0  = vaddq_s32(v[0], v[7]);
    int32x4_t tmp7  = vsubq_s32(v[0], v[7]);
    int32x4_t tmp1  = vaddq_s32(v[1], v[6]);
    int32x4_t tmp6  = vsubq_s32(v[1], v[6]);
    int32x4_t tmp2  = vaddq_s32(v[2], v[5]);
    int32x4_t tmp5  = vsubq_s32(v[2], v[5]);
    int32x4_t tmp3  = vaddq_s32(v[3], v[4]);
    int32x4_t tmp4  = vsubq_s32(v[3], v[4]);

    int32x4_t tmp10 = vaddq_s32(tmp0, tmp3);
    int32x4_t tmp13 = vsubq_s32(tmp0, tmp3);
    int32x4_t tmp11 = vaddq_s32(tmp1, tmp2);
    int32x4_t tmp12 = vsubq_s32(tmp1, tmp2);

    v[0] = vrshrq_n_s32(vaddq_s32(tmp10, tmp11), 2);
    v[4] = vrshrq_n_s32(vsubq_s32(tmp10, tmp11), 2);

    int32x4_t z1 = vmulq_n_s32(vaddq_s32(tmp12, tmp13), 4433);
    v[2] = vrshrq_n_s32(vmlaq_n_s32(z1, tmp13, 6270), 15);
    v[6] = vrshrq_n_s32(vmlaq_n_s32(z1, tmp12, -15137), 15);

    int32x4_t z2 = vaddq_s32(tmp4, tmp7);
    int32x4_t z3 = vaddq_s32(tmp5, tmp6);
    int32x4_t z4 = vaddq_s32(tmp4, tmp6);
    int32x4_t z5 = vaddq_s32(tmp5, tmp7);
    int32x4_t z6 = vmulq_n_s32(vaddq_s32(z4, z5), 9633);

    tmp4 = vmulq_n_s32(tmp4, 2446);
    tmp5 = vmulq_n_s32(tmp5, 16819);
    tmp6 = vmulq_n_s32(tmp6, 25172);
    tmp7 = vmulq_n_s32(tmp7, 12299);
    z2   = vmulq_n_s32(z2,  -7373);
    z3   = vmulq_n_s32(z3,  -20995);
    z4   = vaddq_s32(vmulq_n_s32(z4, -16069), z6);
    z5   = vaddq_s32(vmulq_n_s32(z5, -3196),  z6);

    v[7] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp4, z2), z4), 15);
    v[5] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp5, z3), z5), 15);
    v[3] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp6, z3), z4), 15);
    v[1] = vrshrq_n_s32(vaddq_s32(vaddq_s32(tmp7, z2), z5), 15);
}
#endif

__attribute__((noinline))
void crec_fdct_8x8_loeffler(crec_i32 data[64]) {
#if CREC_USE_NEON
    /* Load 8x8 matrix as four 4x4 quadrants: TL, TR, BL, BR */
    int32x4_t tl[4], tr[4], bl[4], br[4];
    for (crec_u32 r = 0u; r < 4u; r++) {
        tl[r] = vld1q_s32(data + r * 8u + 0u);
        tr[r] = vld1q_s32(data + r * 8u + 4u);
        bl[r] = vld1q_s32(data + (r + 4u) * 8u + 0u);
        br[r] = vld1q_s32(data + (r + 4u) * 8u + 4u);
    }

    /* Transpose each 4x4 quadrant so v[0..7] hold columns 0..7 for rows 0..3 and rows 4..7 */
    crec_trn4x4_s32(&tl[0], &tl[1], &tl[2], &tl[3]);
    crec_trn4x4_s32(&tr[0], &tr[1], &tr[2], &tr[3]);
    crec_trn4x4_s32(&bl[0], &bl[1], &bl[2], &bl[3]);
    crec_trn4x4_s32(&br[0], &br[1], &br[2], &br[3]);

    /* Pass 1: 1D FDCT across rows 0..3 and rows 4..7 */
    int32x4_t top_v[8] = { tl[0], tl[1], tl[2], tl[3], tr[0], tr[1], tr[2], tr[3] };
    int32x4_t bot_v[8] = { bl[0], bl[1], bl[2], bl[3], br[0], br[1], br[2], br[3] };
    crec_loeffler_pass1_4(top_v);
    crec_loeffler_pass1_4(bot_v);

    /* Transpose back to row-major for Pass 2 column transform */
    crec_trn4x4_s32(&top_v[0], &top_v[1], &top_v[2], &top_v[3]);
    crec_trn4x4_s32(&top_v[4], &top_v[5], &top_v[6], &top_v[7]);
    crec_trn4x4_s32(&bot_v[0], &bot_v[1], &bot_v[2], &bot_v[3]);
    crec_trn4x4_s32(&bot_v[4], &bot_v[5], &bot_v[6], &bot_v[7]);

    /* Pass 2: 1D FDCT across columns 0..3 and columns 4..7 */
    int32x4_t left_c[8]  = { top_v[0], top_v[1], top_v[2], top_v[3], bot_v[0], bot_v[1], bot_v[2], bot_v[3] };
    int32x4_t right_c[8] = { top_v[4], top_v[5], top_v[6], top_v[7], bot_v[4], bot_v[5], bot_v[6], bot_v[7] };
    crec_loeffler_pass2_4(left_c);
    crec_loeffler_pass2_4(right_c);

    for (crec_u32 r = 0u; r < 8u; r++) {
        vst1q_s32(data + r * 8u + 0u, left_c[r]);
        vst1q_s32(data + r * 8u + 4u, right_c[r]);
    }
#else
    /* Bit-exact scalar reference matching ARM64 NEON vrshrq_n_s32 to 0 LSB */
    for (crec_u32 r = 0u; r < 8u; r++) {
        crec_i32 *p = data + r * 8u;
        crec_i32 tmp0  = p[0] + p[7];
        crec_i32 tmp7  = p[0] - p[7];
        crec_i32 tmp1  = p[1] + p[6];
        crec_i32 tmp6  = p[1] - p[6];
        crec_i32 tmp2  = p[2] + p[5];
        crec_i32 tmp5  = p[2] - p[5];
        crec_i32 tmp3  = p[3] + p[4];
        crec_i32 tmp4  = p[3] - p[4];

        crec_i32 tmp10 = tmp0 + tmp3;
        crec_i32 tmp13 = tmp0 - tmp3;
        crec_i32 tmp11 = tmp1 + tmp2;
        crec_i32 tmp12 = tmp1 - tmp2;

        p[0] = (tmp10 + tmp11) * 4;
        p[4] = (tmp10 - tmp11) * 4;

        crec_i32 z1 = (tmp12 + tmp13) * 4433;
        p[2] = crec_rshr_s32(z1 + tmp13 * 6270,   11u);
        p[6] = crec_rshr_s32(z1 - tmp12 * 15137,  11u);

        crec_i32 z2 = tmp4 + tmp7;
        crec_i32 z3 = tmp5 + tmp6;
        crec_i32 z4 = tmp4 + tmp6;
        crec_i32 z5 = tmp5 + tmp7;
        crec_i32 z6 = (z4 + z5) * 9633;

        tmp4 *= 2446;
        tmp5 *= 16819;
        tmp6 *= 25172;
        tmp7 *= 12299;
        z2   *= -7373;
        z3   *= -20995;
        z4    = z4 * (-16069) + z6;
        z5    = z5 * (-3196)  + z6;

        p[7] = crec_rshr_s32(tmp4 + z2 + z4, 11u);
        p[5] = crec_rshr_s32(tmp5 + z3 + z5, 11u);
        p[3] = crec_rshr_s32(tmp6 + z3 + z4, 11u);
        p[1] = crec_rshr_s32(tmp7 + z2 + z5, 11u);
    }

    for (crec_u32 c = 0u; c < 8u; c++) {
        crec_i32 *p = data + c;
        crec_i32 tmp0  = p[0]  + p[56];
        crec_i32 tmp7  = p[0]  - p[56];
        crec_i32 tmp1  = p[8]  + p[48];
        crec_i32 tmp6  = p[8]  - p[48];
        crec_i32 tmp2  = p[16] + p[40];
        crec_i32 tmp5  = p[16] - p[40];
        crec_i32 tmp3  = p[24] + p[32];
        crec_i32 tmp4  = p[24] - p[32];

        crec_i32 tmp10 = tmp0 + tmp3;
        crec_i32 tmp13 = tmp0 - tmp3;
        crec_i32 tmp11 = tmp1 + tmp2;
        crec_i32 tmp12 = tmp1 - tmp2;

        p[0]  = crec_rshr_s32(tmp10 + tmp11, 2u);
        p[32] = crec_rshr_s32(tmp10 - tmp11, 2u);

        crec_i32 z1 = (tmp12 + tmp13) * 4433;
        p[16] = crec_rshr_s32(z1 + tmp13 * 6270,   15u);
        p[48] = crec_rshr_s32(z1 - tmp12 * 15137,  15u);

        crec_i32 z2 = tmp4 + tmp7;
        crec_i32 z3 = tmp5 + tmp6;
        crec_i32 z4 = tmp4 + tmp6;
        crec_i32 z5 = tmp5 + tmp7;
        crec_i32 z6 = (z4 + z5) * 9633;

        tmp4 *= 2446;
        tmp5 *= 16819;
        tmp6 *= 25172;
        tmp7 *= 12299;
        z2   *= -7373;
        z3   *= -20995;
        z4    = z4 * (-16069) + z6;
        z5    = z5 * (-3196)  + z6;

        p[56] = crec_rshr_s32(tmp4 + z2 + z4, 15u);
        p[40] = crec_rshr_s32(tmp5 + z3 + z5, 15u);
        p[24] = crec_rshr_s32(tmp6 + z3 + z4, 15u);
        p[8]  = crec_rshr_s32(tmp7 + z2 + z5, 15u);
    }
#endif
}

/* =========================================================================
 * 3. Baseline ISO/IEC 10918-1 4:2:0 Motion-JPEG Encoder (Annex K Tables)
 * ========================================================================= */
static const crec_u8 CREC_ZIGZAG[64] = {
     0u,  1u,  8u, 16u,  9u,  2u,  3u, 10u,
    17u, 24u, 32u, 25u, 18u, 11u,  4u,  5u,
    12u, 19u, 26u, 33u, 40u, 48u, 41u, 34u,
    27u, 20u, 13u,  6u,  7u, 14u, 21u, 28u,
    35u, 42u, 49u, 56u, 57u, 50u, 43u, 36u,
    29u, 22u, 15u, 23u, 30u, 37u, 44u, 51u,
    58u, 59u, 52u, 45u, 38u, 31u, 39u, 46u,
    53u, 60u, 61u, 54u, 47u, 55u, 62u, 63u
};

static const crec_u8 CREC_STD_QT_Y[64] = {
    16u, 11u, 10u, 16u, 24u, 40u, 51u, 61u,
    12u, 12u, 14u, 19u, 26u, 58u, 60u, 55u,
    14u, 13u, 16u, 24u, 40u, 57u, 69u, 56u,
    14u, 17u, 22u, 29u, 51u, 87u, 80u, 62u,
    18u, 22u, 37u, 56u, 68u,109u,103u, 77u,
    24u, 35u, 55u, 64u, 81u,104u,113u, 92u,
    49u, 64u, 78u, 87u,103u,121u,120u,101u,
    72u, 92u, 95u, 98u,112u,100u,103u, 99u
};

static const crec_u8 CREC_STD_QT_C[64] = {
    17u, 18u, 24u, 47u, 99u, 99u, 99u, 99u,
    18u, 21u, 26u, 66u, 99u, 99u, 99u, 99u,
    24u, 26u, 56u, 99u, 99u, 99u, 99u, 99u,
    47u, 66u, 99u, 99u, 99u, 99u, 99u, 99u,
    99u, 99u, 99u, 99u, 99u, 99u, 99u, 99u,
    99u, 99u, 99u, 99u, 99u, 99u, 99u, 99u,
    99u, 99u, 99u, 99u, 99u, 99u, 99u, 99u,
    99u, 99u, 99u, 99u, 99u, 99u, 99u, 99u
};

static const crec_u8 CREC_DHT_DC_Y_BITS[16] = { 0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0 };
static const crec_u8 CREC_DHT_DC_Y_VALS[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
static const crec_u8 CREC_DHT_DC_C_BITS[16] = { 0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0 };
static const crec_u8 CREC_DHT_DC_C_VALS[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };

static const crec_u8 CREC_DHT_AC_Y_BITS[16] = { 0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d };
static const crec_u8 CREC_DHT_AC_Y_VALS[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

static const crec_u8 CREC_DHT_AC_C_BITS[16] = { 0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77 };
static const crec_u8 CREC_DHT_AC_C_VALS[162] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

typedef struct crec_huff_lut {
    crec_u16 code[256];
    crec_u8  len[256];
} crec_huff_lut_t;

typedef struct crec_bitwriter {
    crec_u8  *buf;
    crec_u32  cap;
    crec_u32  pos;
    crec_u32  bitbuf;
    crec_u32  bitcnt;
    crec_u32  overflow;
} crec_bitwriter_t;

static inline void crec_bw_byte(crec_bitwriter_t *bw, crec_u8 v) {
    if (bw->pos < bw->cap) bw->buf[bw->pos++] = v;
    else bw->overflow = 1u;
}

static inline void crec_bw_bits(crec_bitwriter_t *bw, crec_u32 bits, crec_u32 nbits) {
    if (nbits == 0u) return;
    bw->bitbuf = (bw->bitbuf << nbits) | (bits & ((1u << nbits) - 1u));
    bw->bitcnt += nbits;
    while (bw->bitcnt >= 8u) {
        bw->bitcnt -= 8u;
        crec_u8 out = (crec_u8)((bw->bitbuf >> bw->bitcnt) & 0xFFu);
        crec_bw_byte(bw, out);
        if (out == 0xFFu) crec_bw_byte(bw, 0x00u);
    }
}

static inline void crec_bw_flush(crec_bitwriter_t *bw) {
    if (bw->bitcnt > 0u) {
        crec_u32 pad = 8u - bw->bitcnt;
        crec_bw_bits(bw, (1u << pad) - 1u, pad);
    }
}

static void crec_build_huff_lut(const crec_u8 bits[16], const crec_u8 *vals, crec_u32 nvals,
                                crec_huff_lut_t *lut) {
    for (crec_u32 i = 0u; i < 256u; i++) { lut->code[i] = 0u; lut->len[i] = 0u; }
    crec_u32 code = 0u, k = 0u;
    for (crec_u32 len = 1u; len <= 16u; len++) {
        crec_u32 cnt = bits[len - 1u];
        for (crec_u32 i = 0u; i < cnt && k < nvals; i++, k++) {
            crec_u8 sym = vals[k];
            lut->code[sym] = (crec_u16)code;
            lut->len[sym]  = (crec_u8)len;
            code++;
        }
        code <<= 1u;
    }
}

static inline crec_u32 crec_vli_cat(crec_i32 v) {
    crec_u32 a = (v < 0) ? (crec_u32)(-v) : (crec_u32)v;
    crec_u32 c = 0u;
    while (a > 0u) { a >>= 1u; c++; }
    return c;
}

static void crec_scale_qtable(const crec_u8 std_qt[64], crec_u32 quality, crec_u8 out_zz[64]) {
    if (quality < 10u) quality = 10u;
    if (quality > 95u) quality = 95u;
    crec_u32 scale = (quality < 50u) ? (5000u / quality) : (200u - quality * 2u);
    for (crec_u32 i = 0u; i < 64u; i++) {
        crec_u32 v = ((crec_u32)std_qt[CREC_ZIGZAG[i]] * scale + 50u) / 100u;
        if (v < 1u) v = 1u;
        if (v > 255u) v = 255u;
        out_zz[i] = (crec_u8)v;
    }
}

static void crec_emit_dht(crec_bitwriter_t *bw, crec_u8 tc_th,
                          const crec_u8 bits[16], const crec_u8 *vals, crec_u32 nvals) {
    crec_u16 seg_len = (crec_u16)(2u + 1u + 16u + nvals);
    crec_bw_byte(bw, 0xFFu); crec_bw_byte(bw, 0xC4u);
    crec_bw_byte(bw, (crec_u8)(seg_len >> 8u)); crec_bw_byte(bw, (crec_u8)(seg_len & 0xFFu));
    crec_bw_byte(bw, tc_th);
    for (crec_u32 i = 0u; i < 16u; i++) crec_bw_byte(bw, bits[i]);
    for (crec_u32 i = 0u; i < nvals; i++) crec_bw_byte(bw, vals[i]);
}

__attribute__((noinline))
static void crec_encode_block(crec_bitwriter_t *bw, crec_i32 blk[64], const crec_u8 qt_zz[64],
                              crec_i32 *io_prev_dc,
                              const crec_huff_lut_t *dc_lut,
                              const crec_huff_lut_t *ac_lut) {
    crec_fdct_8x8_loeffler(blk);

    crec_i16 zz[64];
    for (crec_u32 i = 0u; i < 64u; i++) {
        crec_i32 v = blk[CREC_ZIGZAG[i]];
        crec_i32 q = (crec_i32)qt_zz[i] * 8;
        crec_i32 qc = (v >= 0) ? ((v + (q >> 1)) / q) : -(((-v) + (q >> 1)) / q);
        if (qc > 1023)  qc = 1023;
        if (qc < -1023) qc = -1023;
        zz[i] = (crec_i16)qc;
    }

    crec_i32 diff = (crec_i32)zz[0] - *io_prev_dc;
    *io_prev_dc = (crec_i32)zz[0];
    crec_u32 cat = crec_vli_cat(diff);
    if (cat > 11u) cat = 11u;
    crec_bw_bits(bw, dc_lut->code[cat], dc_lut->len[cat]);
    if (cat > 0u) {
        crec_u32 val = (diff < 0) ? (crec_u32)(diff + (1 << cat) - 1) : (crec_u32)diff;
        crec_bw_bits(bw, val, cat);
    }

    crec_u32 zeros = 0u;
    for (crec_u32 k = 1u; k < 64u; k++) {
        crec_i32 ac = (crec_i32)zz[k];
        if (ac == 0) { zeros++; continue; }
        while (zeros >= 16u) {
            crec_bw_bits(bw, ac_lut->code[0xF0u], ac_lut->len[0xF0u]);
            zeros -= 16u;
        }
        crec_u32 acat = crec_vli_cat(ac);
        if (acat > 10u) acat = 10u;
        crec_u8 sym = (crec_u8)((zeros << 4u) | acat);
        crec_bw_bits(bw, ac_lut->code[sym], ac_lut->len[sym]);
        crec_u32 aval = (ac < 0) ? (crec_u32)(ac + (1 << acat) - 1) : (crec_u32)ac;
        crec_bw_bits(bw, aval, acat);
        zeros = 0u;
    }
    if (zeros > 0u) {
        crec_bw_bits(bw, ac_lut->code[0x00u], ac_lut->len[0x00u]);
    }
}

crec_u32 crec_encode_mjpeg_frame(const crec_u8 *y_plane,
                                 const crec_u8 *cb_plane,
                                 const crec_u8 *cr_plane,
                                 crec_u32 w, crec_u32 h,
                                 crec_u32 quality,
                                 crec_u8 *out_buf, crec_u32 out_cap) {
    if (!y_plane || !cb_plane || !cr_plane || !out_buf || out_cap < 1024u) return 0u;
    if (w < 16u || h < 16u || w > 1024u || h > 1024u || (w & 1u) != 0u || (h & 1u) != 0u) return 0u;

    crec_u8 qt_y[64], qt_c[64];
    crec_scale_qtable(CREC_STD_QT_Y, quality, qt_y);
    crec_scale_qtable(CREC_STD_QT_C, quality, qt_c);

    crec_huff_lut_t dc_y, dc_c, ac_y, ac_c;
    crec_build_huff_lut(CREC_DHT_DC_Y_BITS, CREC_DHT_DC_Y_VALS, 12u, &dc_y);
    crec_build_huff_lut(CREC_DHT_DC_C_BITS, CREC_DHT_DC_C_VALS, 12u, &dc_c);
    crec_build_huff_lut(CREC_DHT_AC_Y_BITS, CREC_DHT_AC_Y_VALS, 162u, &ac_y);
    crec_build_huff_lut(CREC_DHT_AC_C_BITS, CREC_DHT_AC_C_VALS, 162u, &ac_c);

    crec_bitwriter_t bw;
    bw.buf = out_buf; bw.cap = out_cap; bw.pos = 0u;
    bw.bitbuf = 0u; bw.bitcnt = 0u; bw.overflow = 0u;

    /* SOI + APP0 JFIF */
    crec_bw_byte(&bw, 0xFFu); crec_bw_byte(&bw, 0xD8u);
    static const crec_u8 jfif[18] = {
        0xFF,0xE0, 0x00,0x10, 'J','F','I','F',0x00, 0x01,0x01, 0x00, 0x00,0x48, 0x00,0x48, 0x00,0x00
    };
    for (crec_u32 i = 0u; i < 18u; i++) crec_bw_byte(&bw, jfif[i]);

    /* DQT Y (id 0) + DQT C (id 1) */
    crec_bw_byte(&bw, 0xFFu); crec_bw_byte(&bw, 0xDBu); crec_bw_byte(&bw, 0x00u); crec_bw_byte(&bw, 0x43u);
    crec_bw_byte(&bw, 0x00u);
    for (crec_u32 i = 0u; i < 64u; i++) crec_bw_byte(&bw, qt_y[i]);

    crec_bw_byte(&bw, 0xFFu); crec_bw_byte(&bw, 0xDBu); crec_bw_byte(&bw, 0x00u); crec_bw_byte(&bw, 0x43u);
    crec_bw_byte(&bw, 0x01u);
    for (crec_u32 i = 0u; i < 64u; i++) crec_bw_byte(&bw, qt_c[i]);

    /* SOF0 (Baseline DCT 4:2:0) */
    crec_bw_byte(&bw, 0xFFu); crec_bw_byte(&bw, 0xC0u); crec_bw_byte(&bw, 0x00u); crec_bw_byte(&bw, 0x11u);
    crec_bw_byte(&bw, 8u);
    crec_bw_byte(&bw, (crec_u8)(h >> 8u)); crec_bw_byte(&bw, (crec_u8)(h & 0xFFu));
    crec_bw_byte(&bw, (crec_u8)(w >> 8u)); crec_bw_byte(&bw, (crec_u8)(w & 0xFFu));
    crec_bw_byte(&bw, 3u);
    crec_bw_byte(&bw, 1u); crec_bw_byte(&bw, 0x22u); crec_bw_byte(&bw, 0u);
    crec_bw_byte(&bw, 2u); crec_bw_byte(&bw, 0x11u); crec_bw_byte(&bw, 1u);
    crec_bw_byte(&bw, 3u); crec_bw_byte(&bw, 0x11u); crec_bw_byte(&bw, 1u);

    /* DHT DC/AC for Y and C */
    crec_emit_dht(&bw, 0x00u, CREC_DHT_DC_Y_BITS, CREC_DHT_DC_Y_VALS, 12u);
    crec_emit_dht(&bw, 0x10u, CREC_DHT_AC_Y_BITS, CREC_DHT_AC_Y_VALS, 162u);
    crec_emit_dht(&bw, 0x01u, CREC_DHT_DC_C_BITS, CREC_DHT_DC_C_VALS, 12u);
    crec_emit_dht(&bw, 0x11u, CREC_DHT_AC_C_BITS, CREC_DHT_AC_C_VALS, 162u);

    /* SOS */
    static const crec_u8 sos[14] = {
        0xFF,0xDA, 0x00,0x0C, 0x03, 0x01,0x00, 0x02,0x11, 0x03,0x11, 0x00,0x3F,0x00
    };
    for (crec_u32 i = 0u; i < 14u; i++) crec_bw_byte(&bw, sos[i]);

    crec_i32 prev_y = 0, prev_cb = 0, prev_cr = 0;
    crec_i32 blk[64];
    crec_u32 cw = w >> 1u, ch = h >> 1u;

    for (crec_u32 my = 0u; my < h; my += 16u) {
        for (crec_u32 mx = 0u; mx < w; mx += 16u) {
            /* 4 Luma 8x8 blocks */
            for (crec_u32 by = 0u; by < 2u; by++) {
                for (crec_u32 bx = 0u; bx < 2u; bx++) {
                    for (crec_u32 r = 0u; r < 8u; r++) {
                        crec_u32 py = my + by * 8u + r;
                        if (py >= h) py = h - 1u;
                        const crec_u8 *srow = y_plane + py * w;
                        for (crec_u32 c = 0u; c < 8u; c++) {
                            crec_u32 px = mx + bx * 8u + c;
                            if (px >= w) px = w - 1u;
                            blk[r * 8u + c] = (crec_i32)srow[px] - 128;
                        }
                    }
                    crec_encode_block(&bw, blk, qt_y, &prev_y, &dc_y, &ac_y);
                }
            }
            /* Cb 8x8 block */
            for (crec_u32 r = 0u; r < 8u; r++) {
                crec_u32 py = (my >> 1u) + r;
                if (py >= ch) py = ch - 1u;
                const crec_u8 *srow = cb_plane + py * cw;
                for (crec_u32 c = 0u; c < 8u; c++) {
                    crec_u32 px = (mx >> 1u) + c;
                    if (px >= cw) px = cw - 1u;
                    blk[r * 8u + c] = (crec_i32)srow[px] - 128;
                }
            }
            crec_encode_block(&bw, blk, qt_c, &prev_cb, &dc_c, &ac_c);

            /* Cr 8x8 block */
            for (crec_u32 r = 0u; r < 8u; r++) {
                crec_u32 py = (my >> 1u) + r;
                if (py >= ch) py = ch - 1u;
                const crec_u8 *srow = cr_plane + py * cw;
                for (crec_u32 c = 0u; c < 8u; c++) {
                    crec_u32 px = (mx >> 1u) + c;
                    if (px >= cw) px = cw - 1u;
                    blk[r * 8u + c] = (crec_i32)srow[px] - 128;
                }
            }
            crec_encode_block(&bw, blk, qt_c, &prev_cr, &dc_c, &ac_c);

            if (bw.overflow) return 0u;
        }
    }

    crec_bw_flush(&bw);
    crec_bw_byte(&bw, 0xFFu); crec_bw_byte(&bw, 0xD9u);
    return bw.overflow ? 0u : bw.pos;
}

/* =========================================================================
 * 4. Pure-Integer Baseline ISO/IEC 10918-1 4:2:0 MJPEG Decoder -> RGBA4444
 *    0 FP-arith, 0 ADRP, 0 LSE, 0 heap, 0 libc.
 *    Outputs half-scale (2:1, exact 4:2:0 chroma!) when w > 320, 1:1 when w <= 320.
 * ========================================================================= */
typedef struct crec_huff_dec {
    crec_i32 maxcode[17];
    crec_i32 valoff[17];
    crec_u8  vals[256];
    crec_u8  valid;
} crec_huff_dec_t;

typedef struct crec_bitreader {
    const crec_u8 *buf;
    crec_u32       len;
    crec_u32       pos;
    crec_u32       bbuf;
    crec_u32       bcnt;
    crec_u32       err;
} crec_bitreader_t;

static void crec_build_huff_dec(const crec_u8 bits[16], const crec_u8 *vals, crec_u32 nvals,
                                crec_huff_dec_t *hd) {
    crec_u32 code = 0u, k = 0u;
    for (crec_u32 i = 0u; i < 256u; i++) hd->vals[i] = 0u;
    for (crec_u32 i = 0u; i < nvals && i < 256u; i++) hd->vals[i] = vals[i];
    for (crec_u32 l = 1u; l <= 16u; l++) {
        crec_u32 cnt = bits[l - 1u];
        if (cnt > 0u) {
            hd->valoff[l]  = (crec_i32)k - (crec_i32)code;
            code          += cnt;
            hd->maxcode[l] = (crec_i32)code - 1;
            k             += cnt;
        } else {
            hd->maxcode[l] = -1;
            hd->valoff[l]  = 0;
        }
        code <<= 1u;
    }
    hd->valid = 1u;
}

static inline void crec_br_fill(crec_bitreader_t *br, crec_u32 need) {
    while (br->bcnt < need) {
        crec_u8 b = 0u;
        if (br->pos < br->len) {
            b = br->buf[br->pos++];
            if (b == 0xFFu) {
                if (br->pos < br->len && br->buf[br->pos] == 0x00u) {
                    br->pos++;
                } else {
                    if (br->pos > 0u) br->pos--;
                    b = 0u;
                }
            }
        }
        br->bbuf = (br->bbuf << 8u) | (crec_u32)b;
        br->bcnt += 8u;
    }
}

static inline crec_u32 crec_br_get(crec_bitreader_t *br, crec_u32 n) {
    if (n == 0u) return 0u;
    crec_br_fill(br, n);
    br->bcnt -= n;
    return (br->bbuf >> br->bcnt) & ((1u << n) - 1u);
}

static inline crec_i32 crec_huff_read(crec_bitreader_t *br, const crec_huff_dec_t *hd) {
    crec_i32 code = 0;
    for (crec_u32 l = 1u; l <= 16u; l++) {
        code = (code << 1) | (crec_i32)crec_br_get(br, 1u);
        if (code <= hd->maxcode[l]) {
            crec_i32 idx = code + hd->valoff[l];
            if (idx >= 0 && idx < 256) return (crec_i32)hd->vals[idx];
            br->err = 1u;
            return -1;
        }
    }
    br->err = 1u;
    return -1;
}

static inline crec_i32 crec_vli_extend(crec_u32 v, crec_u32 n) {
    if (n == 0u) return 0;
    crec_u32 vt = 1u << (n - 1u);
    return (v < vt) ? ((crec_i32)v + (crec_i32)((~0u << n) + 1u)) : (crec_i32)v;
}

/* Exact IJG 13-bit Integer Loeffler 8x8 IDCT (0 FP-arith, 0 ADRP, 0 LSE!) */
__attribute__((noinline))
static void crec_idct_8x8_int(crec_i32 blk[64]) {
    for (crec_u32 r = 0u; r < 8u; r++) {
        crec_i32 *p = blk + r * 8u;
        if ((p[1] | p[2] | p[3] | p[4] | p[5] | p[6] | p[7]) == 0) {
            crec_i32 dc = p[0] << 2;
            p[0] = p[1] = p[2] = p[3] = p[4] = p[5] = p[6] = p[7] = dc;
            continue;
        }
        crec_i32 z2 = p[2], z3 = p[6];
        crec_i32 z1 = (z2 + z3) * 4433;
        crec_i32 t2 = z1 + z3 * (-15137);
        crec_i32 t3 = z1 + z2 * 6270;
        crec_i32 t0 = (p[0] + p[4]) << 13;
        crec_i32 t1 = (p[0] - p[4]) << 13;
        crec_i32 x10 = t0 + t3, x13 = t0 - t3;
        crec_i32 x11 = t1 + t2, x12 = t1 - t2;

        crec_i32 a0 = p[7], a1 = p[5], a2 = p[3], a3 = p[1];
        z1 = a0 + a3; z2 = a1 + a2; z3 = a0 + a2;
        crec_i32 z4 = a1 + a3;
        crec_i32 z5 = (z3 + z4) * 9633;
        a0 *= 2446; a1 *= 16819; a2 *= 25172; a3 *= 12299;
        z1 *= -7373; z2 *= -20995; z3 = z3 * (-16069) + z5; z4 = z4 * (-3196) + z5;
        a0 += z1 + z3; a1 += z2 + z4; a2 += z2 + z3; a3 += z1 + z4;

        p[0] = (x10 + a3 + 1024) >> 11; p[7] = (x10 - a3 + 1024) >> 11;
        p[1] = (x11 + a2 + 1024) >> 11; p[6] = (x11 - a2 + 1024) >> 11;
        p[2] = (x12 + a1 + 1024) >> 11; p[5] = (x12 - a1 + 1024) >> 11;
        p[3] = (x13 + a0 + 1024) >> 11; p[4] = (x13 - a0 + 1024) >> 11;
    }
    for (crec_u32 c = 0u; c < 8u; c++) {
        crec_i32 *p = blk + c;
        crec_i32 z2 = p[16], z3 = p[48];
        crec_i32 z1 = (z2 + z3) * 4433;
        crec_i32 t2 = z1 + z3 * (-15137);
        crec_i32 t3 = z1 + z2 * 6270;
        crec_i32 t0 = (p[0] + p[32]) << 13;
        crec_i32 t1 = (p[0] - p[32]) << 13;
        crec_i32 x10 = t0 + t3, x13 = t0 - t3;
        crec_i32 x11 = t1 + t2, x12 = t1 - t2;

        crec_i32 a0 = p[56], a1 = p[40], a2 = p[24], a3 = p[8];
        z1 = a0 + a3; z2 = a1 + a2; z3 = a0 + a2;
        crec_i32 z4 = a1 + a3;
        crec_i32 z5 = (z3 + z4) * 9633;
        a0 *= 2446; a1 *= 16819; a2 *= 25172; a3 *= 12299;
        z1 *= -7373; z2 *= -20995; z3 = z3 * (-16069) + z5; z4 = z4 * (-3196) + z5;
        a0 += z1 + z3; a1 += z2 + z4; a2 += z2 + z3; a3 += z1 + z4;

        crec_i32 out8[8] = {
            (x10 + a3 + 131072) >> 18, (x11 + a2 + 131072) >> 18,
            (x12 + a1 + 131072) >> 18, (x13 + a0 + 131072) >> 18,
            (x13 - a0 + 131072) >> 18, (x12 - a1 + 131072) >> 18,
            (x11 - a2 + 131072) >> 18, (x10 - a3 + 131072) >> 18
        };
        for (crec_u32 r = 0u; r < 8u; r++) {
            crec_i32 v = out8[r] + 128;
            if (v < 0) v = 0; else if (v > 255) v = 255;
            p[r * 8u] = v;
        }
    }
}

__attribute__((noinline))
static int crec_decode_block_idct(crec_bitreader_t *br, crec_i32 blk[64], const crec_u8 qt_zz[64],
                                  crec_i32 *io_dc, const crec_huff_dec_t *dc_h, const crec_huff_dec_t *ac_h) {
    for (crec_u32 i = 0u; i < 64u; i++) blk[i] = 0;
    crec_i32 s = crec_huff_read(br, dc_h);
    if (s < 0 || s > 11 || br->err) return 0;
    crec_i32 diff = crec_vli_extend(crec_br_get(br, (crec_u32)s), (crec_u32)s);
    *io_dc += diff;
    blk[0] = (*io_dc) * (crec_i32)qt_zz[0];
    for (crec_u32 k = 1u; k < 64u; ) {
        crec_i32 rs = crec_huff_read(br, ac_h);
        if (rs < 0 || br->err) return 0;
        if (rs == 0) break;
        if (rs == 0xF0) { k += 16u; continue; }
        crec_u32 run = (crec_u32)(rs >> 4);
        crec_u32 sz  = (crec_u32)(rs & 0x0F);
        k += run;
        if (k >= 64u || sz > 10u) return 0;
        crec_i32 ac = crec_vli_extend(crec_br_get(br, sz), sz);
        blk[CREC_ZIGZAG[k]] = ac * (crec_i32)qt_zz[k];
        k++;
    }
    crec_idct_8x8_int(blk);
    return 1;
}

static inline crec_u16 crec_ycbcr_to_rgba4444(crec_i32 y, crec_i32 cb, crec_i32 cr) {
    crec_i32 u = cb - 128, v = cr - 128;
    crec_i32 r = y + ((359 * v + 128) >> 8);
    crec_i32 g = y - ((88 * u + 183 * v + 128) >> 8);
    crec_i32 b = y + ((454 * u + 128) >> 8);
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (crec_u16)((((crec_u32)r >> 4u) << 12u) | (((crec_u32)g >> 4u) << 8u) |
                      (((crec_u32)b >> 4u) << 4u) | 0xFu);
}

crec_u32 crec_decode_mjpeg_to_rgba4444(const crec_u8 *jpg, crec_u32 len,
                                       crec_u16 *out_fb, crec_u32 fb_cap_px,
                                       crec_u32 *out_w, crec_u32 *out_h) {
    if (!jpg || len < 64u || !out_fb || !out_w || !out_h) return 0u;
    if (jpg[0] != 0xFFu || jpg[1] != 0xD8u) return 0u;

    crec_u8 qt[2][64];
    crec_u8 qt_ok[2] = { 0u, 0u };
    crec_huff_dec_t hd_dc[2], hd_ac[2];
    hd_dc[0].valid = hd_dc[1].valid = hd_ac[0].valid = hd_ac[1].valid = 0u;

    crec_u32 w = 0u, h = 0u, sos_pos = 0u;
    crec_u32 pos = 2u;
    while (pos + 4u <= len) {
        if (jpg[pos] != 0xFFu) return 0u;
        while (pos < len && jpg[pos] == 0xFFu) pos++;
        if (pos >= len) return 0u;
        crec_u8 mk = jpg[pos++];
        if (mk == 0xD9u) break;
        if (pos + 2u > len) return 0u;
        crec_u16 slen = crec_get_be16(jpg + pos);
        if (slen < 2u || pos + slen > len) return 0u;
        const crec_u8 *pay = jpg + pos + 2u;
        crec_u32 plen = (crec_u32)slen - 2u;

        if (mk == 0xDBu) {
            crec_u32 o = 0u;
            while (o + 65u <= plen) {
                crec_u8 pq_tq = pay[o++];
                crec_u8 pq = pq_tq >> 4u, tq = pq_tq & 0x0Fu;
                if (pq != 0u || tq > 1u) return 0u;
                for (crec_u32 i = 0u; i < 64u; i++) qt[tq][i] = pay[o++];
                qt_ok[tq] = 1u;
            }
        } else if (mk == 0xC0u) {
            if (plen < 15u || pay[0] != 8u || pay[5] != 3u) return 0u;
            h = crec_get_be16(pay + 1u);
            w = crec_get_be16(pay + 3u);
            if (w < 16u || h < 16u || w > 640u || h > 360u) return 0u;
            if (pay[7] != 0x22u || pay[10] != 0x11u || pay[13] != 0x11u) return 0u;
        } else if (mk == 0xC4u) {
            crec_u32 o = 0u;
            while (o + 17u <= plen) {
                crec_u8 tc_th = pay[o++];
                crec_u8 tc = tc_th >> 4u, th = tc_th & 0x0Fu;
                if (tc > 1u || th > 1u) return 0u;
                const crec_u8 *bits = pay + o; o += 16u;
                crec_u32 sum = 0u;
                for (crec_u32 i = 0u; i < 16u; i++) sum += bits[i];
                if (o + sum > plen || sum > 256u) return 0u;
                crec_build_huff_dec(bits, pay + o, sum, (tc == 0u) ? &hd_dc[th] : &hd_ac[th]);
                o += sum;
            }
        } else if (mk == 0xDAu) {
            sos_pos = pos + slen;
            break;
        }
        pos += slen;
    }

    if (w == 0u || h == 0u || sos_pos == 0u || !qt_ok[0] || !qt_ok[1]) return 0u;
    if (!hd_dc[0].valid) crec_build_huff_dec(CREC_DHT_DC_Y_BITS, CREC_DHT_DC_Y_VALS, 12u, &hd_dc[0]);
    if (!hd_ac[0].valid) crec_build_huff_dec(CREC_DHT_AC_Y_BITS, CREC_DHT_AC_Y_VALS, 162u, &hd_ac[0]);
    if (!hd_dc[1].valid) crec_build_huff_dec(CREC_DHT_DC_C_BITS, CREC_DHT_DC_C_VALS, 12u, &hd_dc[1]);
    if (!hd_ac[1].valid) crec_build_huff_dec(CREC_DHT_AC_C_BITS, CREC_DHT_AC_C_VALS, 162u, &hd_ac[1]);

    crec_u32 half = (w > CREC_REV_MAX_W || h > CREC_REV_MAX_H) ? 1u : 0u;
    crec_u32 ow = half ? (w >> 1u) : w;
    crec_u32 oh = half ? (h >> 1u) : h;
    if (ow == 0u || oh == 0u || ow * oh > fb_cap_px) return 0u;

    crec_bitreader_t br;
    br.buf = jpg + sos_pos; br.len = len - sos_pos;
    br.pos = 0u; br.bbuf = 0u; br.bcnt = 0u; br.err = 0u;

    crec_i32 dc_y = 0, dc_cb = 0, dc_cr = 0;
    crec_i32 yb[4][64], cbb[64], crb[64];

    for (crec_u32 my = 0u; my < h; my += 16u) {
        for (crec_u32 mx = 0u; mx < w; mx += 16u) {
            for (crec_u32 b = 0u; b < 4u; b++) {
                if (!crec_decode_block_idct(&br, yb[b], qt[0], &dc_y, &hd_dc[0], &hd_ac[0])) return 0u;
            }
            if (!crec_decode_block_idct(&br, cbb, qt[1], &dc_cb, &hd_dc[1], &hd_ac[1])) return 0u;
            if (!crec_decode_block_idct(&br, crb, qt[1], &dc_cr, &hd_dc[1], &hd_ac[1])) return 0u;

            if (half) {
                /* 2:1 box-averaged luma matches 4:2:0 chroma 1:1 (8x8 output px per 16x16 MCU!) */
                for (crec_u32 r = 0u; r < 8u; r++) {
                    crec_u32 dy = (my >> 1u) + r;
                    if (dy >= oh) break;
                    crec_u32 bi_row = (r >= 4u) ? 2u : 0u;
                    crec_u32 yrow = (r & 3u) * 2u;
                    crec_u16 *drow = out_fb + dy * ow;
                    for (crec_u32 c = 0u; c < 8u; c++) {
                        crec_u32 dx = (mx >> 1u) + c;
                        if (dx >= ow) break;
                        const crec_i32 *yblk = yb[bi_row + ((c >= 4u) ? 1u : 0u)];
                        crec_u32 ycol = (c & 3u) * 2u;
                        crec_i32 yv = (yblk[yrow * 8u + ycol] + yblk[yrow * 8u + ycol + 1u] +
                                       yblk[(yrow + 1u) * 8u + ycol] + yblk[(yrow + 1u) * 8u + ycol + 1u] + 2) >> 2;
                        drow[dx] = crec_ycbcr_to_rgba4444(yv, cbb[r * 8u + c], crb[r * 8u + c]);
                    }
                }
            } else {
                for (crec_u32 r = 0u; r < 16u; r++) {
                    crec_u32 dy = my + r;
                    if (dy >= oh) break;
                    crec_u32 bi_row = (r >= 8u) ? 2u : 0u;
                    crec_u16 *drow = out_fb + dy * ow;
                    for (crec_u32 c = 0u; c < 16u; c++) {
                        crec_u32 dx = mx + c;
                        if (dx >= ow) break;
                        const crec_i32 *yblk = yb[bi_row + ((c >= 8u) ? 1u : 0u)];
                        crec_i32 yv = yblk[(r & 7u) * 8u + (c & 7u)];
                        crec_u32 ci = (r >> 1u) * 8u + (c >> 1u);
                        drow[dx] = crec_ycbcr_to_rgba4444(yv, cbb[ci], crb[ci]);
                    }
                }
            }
        }
    }

    *out_w = ow;
    *out_h = oh;
    return 1u;
}

