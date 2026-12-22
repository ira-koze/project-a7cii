/*
 * stills_fx_hot.c — Hot 6 Inner Loops for `stills_fx_c2_v1`, Compiled at
 *                   `-O2 -fno-unroll-loops` (Split TU from -Oz Cold Control Code).
 *
 * Strictly freestanding C11 PIC (-mcmodel=tiny -fPIE -fno-plt -fvisibility=hidden):
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 .data/.bss/.got/.rela, 0 libc, 0 floating-point!
 *   - 16-bit int16x8_t ARM64 NEON Loeffler IDCT & FDCT (all 7 constants < 1.0 in a
 *     single v0 register via vqrdmulhq_laneq_s16 -> IEEE-1180 +-1 LSB, ~0 stack spills!)
 *   - Store-to-load-stall-free NEON Double Exposure chroma blend (`vld1q_lane_u16`)
 *   - F-16 hardened `fast_room = 512u` bitmask Huffman encoder
 */
#include "stills_fx_core.h"
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

typedef sfx_u64 sfx_u64_a __attribute__((aligned(1), may_alias));
typedef sfx_u32 sfx_u32_a __attribute__((aligned(1), may_alias));

static inline sfx_u8 sfx_clamp_u8_hot(sfx_s32 v) {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return (sfx_u8)v;
}

static inline sfx_s32 sfx_rshift_round_hot(sfx_s32 x, int n) {
    return (x + (1 << (n - 1))) >> n;
}

static const sfx_u8 SFX_HOT_ZIGZAG[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

#ifdef __ARM_NEON

/* All 7 Q15 Loeffler DCT/IDCT constants strictly in (0, 1) -> 1 NEON register!
 *   [0] ISQ2 = round(32768 / sqrt(2))       = 23170
 *   [1] C6   = round(32768 * cos(pi/8))     = 30274
 *   [2] S6   = round(32768 * sin(pi/8))     = 12540
 *   [3] C3   = round(32768 * cos(3pi/16))   = 27246
 *   [4] S3   = round(32768 * sin(3pi/16))   = 18205
 *   [5] C1   = round(32768 * cos(pi/16))    = 32138
 *   [6] S1   = round(32768 * sin(pi/16))    =  6393
 */
static const sfx_s16 SFX_DCT_K[8] __attribute__((aligned(16))) = {
    23170, 30274, 12540, 27246, 18205, 32138, 6393, 0
};

/* Direct natural-8x8 -> zigzag byte permute indices for ARM64 vqtbl4q_u8 (0 relocs!) */
static const sfx_u8 SFX_ZZ_LO[8][16] = {
    { 0x00u, 0x01u, 0x02u, 0x03u, 0x10u, 0x11u, 0x20u, 0x21u, 0x12u, 0x13u, 0x04u, 0x05u, 0x06u, 0x07u, 0x14u, 0x15u },
    { 0x22u, 0x23u, 0x30u, 0x31u, 0x80u, 0x80u, 0x32u, 0x33u, 0x24u, 0x25u, 0x16u, 0x17u, 0x08u, 0x09u, 0x0au, 0x0bu },
    { 0x18u, 0x19u, 0x26u, 0x27u, 0x34u, 0x35u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u },
    { 0x36u, 0x37u, 0x28u, 0x29u, 0x1au, 0x1bu, 0x0cu, 0x0du, 0x0eu, 0x0fu, 0x1cu, 0x1du, 0x2au, 0x2bu, 0x38u, 0x39u },
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u },
    { 0x3au, 0x3bu, 0x2cu, 0x2du, 0x1eu, 0x1fu, 0x2eu, 0x2fu, 0x3cu, 0x3du, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u },
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x3eu, 0x3fu, 0x80u, 0x80u, 0x80u, 0x80u },
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u },
};
static const sfx_u8 SFX_ZZ_HI[8][16] = {
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u },
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x00u, 0x01u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u },
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x02u, 0x03u, 0x10u, 0x11u, 0x20u, 0x21u, 0x12u, 0x13u, 0x04u, 0x05u },
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u },
    { 0x06u, 0x07u, 0x14u, 0x15u, 0x22u, 0x23u, 0x30u, 0x31u, 0x32u, 0x33u, 0x24u, 0x25u, 0x16u, 0x17u, 0x08u, 0x09u },
    { 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x80u, 0x0au, 0x0bu, 0x18u, 0x19u, 0x26u, 0x27u },
    { 0x34u, 0x35u, 0x36u, 0x37u, 0x28u, 0x29u, 0x1au, 0x1bu, 0x0cu, 0x0du, 0x80u, 0x80u, 0x0eu, 0x0fu, 0x1cu, 0x1du },
    { 0x2au, 0x2bu, 0x38u, 0x39u, 0x3au, 0x3bu, 0x2cu, 0x2du, 0x1eu, 0x1fu, 0x2eu, 0x2fu, 0x3cu, 0x3du, 0x3eu, 0x3fu },
};

static inline void sfx_transpose_8x8_s16(int16x8_t r[8]) {
    int16x8_t a0 = vtrn1q_s16(r[0], r[1]), a1 = vtrn2q_s16(r[0], r[1]);
    int16x8_t a2 = vtrn1q_s16(r[2], r[3]), a3 = vtrn2q_s16(r[2], r[3]);
    int16x8_t a4 = vtrn1q_s16(r[4], r[5]), a5 = vtrn2q_s16(r[4], r[5]);
    int16x8_t a6 = vtrn1q_s16(r[6], r[7]), a7 = vtrn2q_s16(r[6], r[7]);

    int16x8_t b0 = vreinterpretq_s16_s32(vtrn1q_s32(vreinterpretq_s32_s16(a0), vreinterpretq_s32_s16(a2)));
    int16x8_t b2 = vreinterpretq_s16_s32(vtrn2q_s32(vreinterpretq_s32_s16(a0), vreinterpretq_s32_s16(a2)));
    int16x8_t b1 = vreinterpretq_s16_s32(vtrn1q_s32(vreinterpretq_s32_s16(a1), vreinterpretq_s32_s16(a3)));
    int16x8_t b3 = vreinterpretq_s16_s32(vtrn2q_s32(vreinterpretq_s32_s16(a1), vreinterpretq_s32_s16(a3)));
    int16x8_t b4 = vreinterpretq_s16_s32(vtrn1q_s32(vreinterpretq_s32_s16(a4), vreinterpretq_s32_s16(a6)));
    int16x8_t b6 = vreinterpretq_s16_s32(vtrn2q_s32(vreinterpretq_s32_s16(a4), vreinterpretq_s32_s16(a6)));
    int16x8_t b5 = vreinterpretq_s16_s32(vtrn1q_s32(vreinterpretq_s32_s16(a5), vreinterpretq_s32_s16(a7)));
    int16x8_t b7 = vreinterpretq_s16_s32(vtrn2q_s32(vreinterpretq_s32_s16(a5), vreinterpretq_s32_s16(a7)));

    r[0] = vreinterpretq_s16_s64(vtrn1q_s64(vreinterpretq_s64_s16(b0), vreinterpretq_s64_s16(b4)));
    r[4] = vreinterpretq_s16_s64(vtrn2q_s64(vreinterpretq_s64_s16(b0), vreinterpretq_s64_s16(b4)));
    r[1] = vreinterpretq_s16_s64(vtrn1q_s64(vreinterpretq_s64_s16(b1), vreinterpretq_s64_s16(b5)));
    r[5] = vreinterpretq_s16_s64(vtrn2q_s64(vreinterpretq_s64_s16(b1), vreinterpretq_s64_s16(b5)));
    r[2] = vreinterpretq_s16_s64(vtrn1q_s64(vreinterpretq_s64_s16(b2), vreinterpretq_s64_s16(b6)));
    r[6] = vreinterpretq_s16_s64(vtrn2q_s64(vreinterpretq_s64_s16(b2), vreinterpretq_s64_s16(b6)));
    r[3] = vreinterpretq_s16_s64(vtrn1q_s64(vreinterpretq_s64_s16(b3), vreinterpretq_s64_s16(b7)));
    r[7] = vreinterpretq_s16_s64(vtrn2q_s64(vreinterpretq_s64_s16(b3), vreinterpretq_s64_s16(b7)));
}

static inline void sfx_transpose_8x8_u8(uint8x8_t r[8]) {
    uint8x8_t t0 = vtrn1_u8(r[0], r[1]), t1 = vtrn2_u8(r[0], r[1]);
    uint8x8_t t2 = vtrn1_u8(r[2], r[3]), t3 = vtrn2_u8(r[2], r[3]);
    uint8x8_t t4 = vtrn1_u8(r[4], r[5]), t5 = vtrn2_u8(r[4], r[5]);
    uint8x8_t t6 = vtrn1_u8(r[6], r[7]), t7 = vtrn2_u8(r[6], r[7]);

    uint16x4_t u0 = vtrn1_u16(vreinterpret_u16_u8(t0), vreinterpret_u16_u8(t2));
    uint16x4_t u2 = vtrn2_u16(vreinterpret_u16_u8(t0), vreinterpret_u16_u8(t2));
    uint16x4_t u1 = vtrn1_u16(vreinterpret_u16_u8(t1), vreinterpret_u16_u8(t3));
    uint16x4_t u3 = vtrn2_u16(vreinterpret_u16_u8(t1), vreinterpret_u16_u8(t3));
    uint16x4_t u4 = vtrn1_u16(vreinterpret_u16_u8(t4), vreinterpret_u16_u8(t6));
    uint16x4_t u6 = vtrn2_u16(vreinterpret_u16_u8(t4), vreinterpret_u16_u8(t6));
    uint16x4_t u5 = vtrn1_u16(vreinterpret_u16_u8(t5), vreinterpret_u16_u8(t7));
    uint16x4_t u7 = vtrn2_u16(vreinterpret_u16_u8(t5), vreinterpret_u16_u8(t7));

    r[0] = vreinterpret_u8_u32(vtrn1_u32(vreinterpret_u32_u16(u0), vreinterpret_u32_u16(u4)));
    r[4] = vreinterpret_u8_u32(vtrn2_u32(vreinterpret_u32_u16(u0), vreinterpret_u32_u16(u4)));
    r[1] = vreinterpret_u8_u32(vtrn1_u32(vreinterpret_u32_u16(u1), vreinterpret_u32_u16(u5)));
    r[5] = vreinterpret_u8_u32(vtrn2_u32(vreinterpret_u32_u16(u1), vreinterpret_u32_u16(u5)));
    r[2] = vreinterpret_u8_u32(vtrn1_u32(vreinterpret_u32_u16(u2), vreinterpret_u32_u16(u6)));
    r[6] = vreinterpret_u8_u32(vtrn2_u32(vreinterpret_u32_u16(u2), vreinterpret_u32_u16(u6)));
    r[3] = vreinterpret_u8_u32(vtrn1_u32(vreinterpret_u32_u16(u3), vreinterpret_u32_u16(u7)));
    r[7] = vreinterpret_u8_u32(vtrn2_u32(vreinterpret_u32_u16(u3), vreinterpret_u32_u16(u7)));
}

/* 8-way parallel 16-bit Loeffler 1D IDCT (scaled by 1/sqrt(2); 0 widening, 0 spills!) */
static inline void sfx_idct_1d_8x_s16(int16x8_t v[8], int16x8_t K) {
    int16x8_t x0 = v[0], x1 = v[1], x2 = v[2], x3 = v[3];
    int16x8_t x4 = v[4], x5 = v[5], x6 = v[6], x7 = v[7];

    /* Even stage */
    int16x8_t e0 = vqrdmulhq_laneq_s16(vqaddq_s16(x0, x4), K, 0);
    int16x8_t e1 = vqrdmulhq_laneq_s16(vqsubq_s16(x0, x4), K, 0);
    int16x8_t e3 = vqaddq_s16(vqrdmulhq_laneq_s16(x2, K, 1), vqrdmulhq_laneq_s16(x6, K, 2));
    int16x8_t e2 = vqsubq_s16(vqrdmulhq_laneq_s16(x2, K, 2), vqrdmulhq_laneq_s16(x6, K, 1));
    int16x8_t t0 = vqaddq_s16(e0, e3), t3 = vqsubq_s16(e0, e3);
    int16x8_t t1 = vqaddq_s16(e1, e2), t2 = vqsubq_s16(e1, e2);

    /* Odd stage */
    int16x8_t p  = vqrdmulhq_laneq_s16(vqaddq_s16(x1, x7), K, 0);
    int16x8_t m  = vqrdmulhq_laneq_s16(vqsubq_s16(x1, x7), K, 0);
    int16x8_t a  = vqaddq_s16(p, x3), b = vqaddq_s16(m, x5);
    int16x8_t c  = vqsubq_s16(p, x3), d = vqsubq_s16(m, x5);
    int16x8_t o0 = vqaddq_s16(vqrdmulhq_laneq_s16(a, K, 3), vqrdmulhq_laneq_s16(b, K, 4));
    int16x8_t o3 = vqsubq_s16(vqrdmulhq_laneq_s16(b, K, 3), vqrdmulhq_laneq_s16(a, K, 4));
    int16x8_t o1 = vqaddq_s16(vqrdmulhq_laneq_s16(d, K, 5), vqrdmulhq_laneq_s16(c, K, 6));
    int16x8_t o2 = vqsubq_s16(vqrdmulhq_laneq_s16(c, K, 5), vqrdmulhq_laneq_s16(d, K, 6));

    v[0] = vqaddq_s16(t0, o0); v[7] = vqsubq_s16(t0, o0);
    v[1] = vqaddq_s16(t1, o1); v[6] = vqsubq_s16(t1, o1);
    v[2] = vqaddq_s16(t2, o2); v[5] = vqsubq_s16(t2, o2);
    v[3] = vqaddq_s16(t3, o3); v[4] = vqsubq_s16(t3, o3);
}

/* 8-way parallel 16-bit Loeffler 1D FDCT (exact transpose of IDCT; 0 widening, 0 spills!) */
static inline void sfx_fdct_1d_8x_s16(int16x8_t v[8], int16x8_t K) {
    int16x8_t s0 = vqaddq_s16(v[0], v[7]), od0 = vqsubq_s16(v[0], v[7]);
    int16x8_t s1 = vqaddq_s16(v[1], v[6]), od1 = vqsubq_s16(v[1], v[6]);
    int16x8_t s2 = vqaddq_s16(v[2], v[5]), od2 = vqsubq_s16(v[2], v[5]);
    int16x8_t s3 = vqaddq_s16(v[3], v[4]), od3 = vqsubq_s16(v[3], v[4]);

    /* Even stage */
    int16x8_t b0 = vqaddq_s16(s0, s3), b3 = vqsubq_s16(s0, s3);
    int16x8_t b1 = vqaddq_s16(s1, s2), b2 = vqsubq_s16(s1, s2);
    v[0] = vqrdmulhq_laneq_s16(vqaddq_s16(b0, b1), K, 0);
    v[4] = vqrdmulhq_laneq_s16(vqsubq_s16(b0, b1), K, 0);
    v[2] = vqaddq_s16(vqrdmulhq_laneq_s16(b3, K, 1), vqrdmulhq_laneq_s16(b2, K, 2));
    v[6] = vqsubq_s16(vqrdmulhq_laneq_s16(b3, K, 2), vqrdmulhq_laneq_s16(b2, K, 1));

    /* Odd stage */
    int16x8_t ra = vqsubq_s16(vqrdmulhq_laneq_s16(od0, K, 3), vqrdmulhq_laneq_s16(od3, K, 4));
    int16x8_t rb = vqaddq_s16(vqrdmulhq_laneq_s16(od0, K, 4), vqrdmulhq_laneq_s16(od3, K, 3));
    int16x8_t rc = vqaddq_s16(vqrdmulhq_laneq_s16(od1, K, 6), vqrdmulhq_laneq_s16(od2, K, 5));
    int16x8_t rd = vqsubq_s16(vqrdmulhq_laneq_s16(od1, K, 5), vqrdmulhq_laneq_s16(od2, K, 6));
    int16x8_t fp = vqaddq_s16(ra, rc);
    int16x8_t fm = vqaddq_s16(rb, rd);
    v[3] = vqsubq_s16(ra, rc);
    v[5] = vqsubq_s16(rb, rd);
    v[1] = vqrdmulhq_laneq_s16(vqaddq_s16(fp, fm), K, 0);
    v[7] = vqrdmulhq_laneq_s16(vqsubq_s16(fp, fm), K, 0);
}

/* Wave 19: 16-bit int16x8_t ARM64 NEON 8x8 Loeffler IDCT (IEEE-1180 +-1 LSB, ~0 spills!) */
void sfx_idct_8x8(const sfx_s16 coef[64], const sfx_u16 qt[64],
                  sfx_u8 *dst, sfx_u32 dst_stride) {
    int16x8_t r[8];
    uint16x8_t ac_or;

    r[0] = vld1q_s16(coef +  0); ac_or = vsetq_lane_u16(0u, vreinterpretq_u16_s16(r[0]), 0);
    r[1] = vld1q_s16(coef +  8); ac_or = vorrq_u16(ac_or, vreinterpretq_u16_s16(r[1]));
    r[2] = vld1q_s16(coef + 16); ac_or = vorrq_u16(ac_or, vreinterpretq_u16_s16(r[2]));
    r[3] = vld1q_s16(coef + 24); ac_or = vorrq_u16(ac_or, vreinterpretq_u16_s16(r[3]));
    r[4] = vld1q_s16(coef + 32); ac_or = vorrq_u16(ac_or, vreinterpretq_u16_s16(r[4]));
    r[5] = vld1q_s16(coef + 40); ac_or = vorrq_u16(ac_or, vreinterpretq_u16_s16(r[5]));
    r[6] = vld1q_s16(coef + 48); ac_or = vorrq_u16(ac_or, vreinterpretq_u16_s16(r[6]));
    r[7] = vld1q_s16(coef + 56); ac_or = vorrq_u16(ac_or, vreinterpretq_u16_s16(r[7]));

    if (vmaxvq_u16(ac_or) == 0u) {
        sfx_u8 dc = sfx_clamp_u8_hot(sfx_rshift_round_hot((sfx_s32)coef[0] * (sfx_s32)qt[0], 3) + 128);
        uint8x8_t vdc = vdup_n_u8(dc);
        for (sfx_u32 row = 0u; row < 8u; row++) vst1_u8(dst + row * dst_stride, vdc);
        return;
    }

    r[0] = vqshlq_n_s16(vmulq_s16(r[0], vreinterpretq_s16_u16(vld1q_u16(qt +  0))), 2);
    r[1] = vqshlq_n_s16(vmulq_s16(r[1], vreinterpretq_s16_u16(vld1q_u16(qt +  8))), 2);
    r[2] = vqshlq_n_s16(vmulq_s16(r[2], vreinterpretq_s16_u16(vld1q_u16(qt + 16))), 2);
    r[3] = vqshlq_n_s16(vmulq_s16(r[3], vreinterpretq_s16_u16(vld1q_u16(qt + 24))), 2);
    r[4] = vqshlq_n_s16(vmulq_s16(r[4], vreinterpretq_s16_u16(vld1q_u16(qt + 32))), 2);
    r[5] = vqshlq_n_s16(vmulq_s16(r[5], vreinterpretq_s16_u16(vld1q_u16(qt + 40))), 2);
    r[6] = vqshlq_n_s16(vmulq_s16(r[6], vreinterpretq_s16_u16(vld1q_u16(qt + 48))), 2);
    r[7] = vqshlq_n_s16(vmulq_s16(r[7], vreinterpretq_s16_u16(vld1q_u16(qt + 56))), 2);

    const int16x8_t K = vld1q_s16(SFX_DCT_K);
    sfx_idct_1d_8x_s16(r, K);
    sfx_transpose_8x8_s16(r);
    sfx_idct_1d_8x_s16(r, K);

    const int16x8_t v128 = vdupq_n_s16(128);
    uint8x8_t cols[8];
    cols[0] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[0], 4), v128));
    cols[1] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[1], 4), v128));
    cols[2] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[2], 4), v128));
    cols[3] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[3], 4), v128));
    cols[4] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[4], 4), v128));
    cols[5] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[5], 4), v128));
    cols[6] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[6], 4), v128));
    cols[7] = vqmovun_s16(vaddq_s16(vrshrq_n_s16(r[7], 4), v128));

    sfx_transpose_8x8_u8(cols);
    for (sfx_u32 row = 0u; row < 8u; row++) {
        vst1_u8(dst + row * dst_stride, cols[row]);
    }
}

/* Wave 19: 16-bit int16x8_t ARM64 NEON 8x8 Loeffler FDCT + reciprocal quant + vqtbl4q zigzag! */
sfx_u64 sfx_fdct_quant_8x8_zz(const sfx_u8 *src, sfx_u32 src_stride,
                              const sfx_u16 qt[64], const sfx_u32 qt_recip[64],
                              sfx_s16 out_zz[64]) {
    uint8x8_t rows[8];
    for (sfx_u32 row = 0u; row < 8u; row++) rows[row] = vld1_u8(src + row * src_stride);
    sfx_transpose_8x8_u8(rows);

    const int16x8_t v128 = vdupq_n_s16(128);
    int16x8_t r[8];
    r[0] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[0])), v128), 2);
    r[1] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[1])), v128), 2);
    r[2] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[2])), v128), 2);
    r[3] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[3])), v128), 2);
    r[4] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[4])), v128), 2);
    r[5] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[5])), v128), 2);
    r[6] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[6])), v128), 2);
    r[7] = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(rows[7])), v128), 2);

    const int16x8_t K = vld1q_s16(SFX_DCT_K);
    sfx_fdct_1d_8x_s16(r, K);
    sfx_transpose_8x8_s16(r);
    sfx_fdct_1d_8x_s16(r, K);

    const uint32x4_t vmax1023 = vdupq_n_u32(1023u);
    const int16x8_t  vzero16  = vdupq_n_s16(0);
    int16x8_t qr[8];
    for (int i = 0; i < 8; i++) {
        int16x8_t raw  = vrshrq_n_s16(r[i], 4);
        uint16x8_t q16 = vld1q_u16(qt + i * 8);
        uint16x8_t av  = vreinterpretq_u16_s16(vabsq_s16(raw));
        uint16x8_t adj = vaddq_u16(av, vshrq_n_u16(q16, 1));
        uint32x4_t adjL = vmovl_u16(vget_low_u16(adj));
        uint32x4_t adjR = vmovl_high_u16(adj);
        uint32x4_t recL = vld1q_u32(qt_recip + i * 8);
        uint32x4_t recR = vld1q_u32(qt_recip + i * 8 + 4);

        uint32x4_t qvL = vminq_u32(vcombine_u32(
            vshrn_n_u64(vmull_u32(vget_low_u32(adjL), vget_low_u32(recL)), 20),
            vshrn_n_u64(vmull_high_u32(adjL, recL), 20)), vmax1023);
        uint32x4_t qvR = vminq_u32(vcombine_u32(
            vshrn_n_u64(vmull_u32(vget_low_u32(adjR), vget_low_u32(recR)), 20),
            vshrn_n_u64(vmull_high_u32(adjR, recR), 20)), vmax1023);

        int16x8_t mag16 = vreinterpretq_s16_u16(vcombine_u16(vmovn_u32(qvL), vmovn_u32(qvR)));
        qr[i] = vbslq_s16(vcltq_s16(raw, vzero16), vnegq_s16(mag16), mag16);
    }

    uint8x16x4_t tbl_lo = {{ vreinterpretq_u8_s16(qr[0]), vreinterpretq_u8_s16(qr[1]),
                             vreinterpretq_u8_s16(qr[2]), vreinterpretq_u8_s16(qr[3]) }};
    uint8x16x4_t tbl_hi = {{ vreinterpretq_u8_s16(qr[4]), vreinterpretq_u8_s16(qr[5]),
                             vreinterpretq_u8_s16(qr[6]), vreinterpretq_u8_s16(qr[7]) }};
    uint16x8_t hi_or = vorrq_u16(
        vorrq_u16(vreinterpretq_u16_s16(qr[4]), vreinterpretq_u16_s16(qr[5])),
        vorrq_u16(vreinterpretq_u16_s16(qr[6]), vreinterpretq_u16_s16(qr[7])));
    int hi_nz = (vmaxvq_u16(hi_or) != 0u);
    const uint16x8_t vbits = { 1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u };
    int16x8_t vz = vdupq_n_s16(0);
    sfx_u64 nz_mask = 0ULL;
    for (int g = 0; g < 8; g++) {
        if (!hi_nz && (g == 4 || g == 7)) {
            vst1q_s16(out_zz + g * 8, vz);
            continue;
        }
        uint8x16_t zv = vqtbl4q_u8(tbl_lo, vld1q_u8(SFX_ZZ_LO[g]));
        if (hi_nz) zv = vorrq_u8(zv, vqtbl4q_u8(tbl_hi, vld1q_u8(SFX_ZZ_HI[g])));
        int16x8_t qz = vreinterpretq_s16_u8(zv);
        vst1q_s16(out_zz + g * 8, qz);
        uint16x8_t nzv = vtstq_u16(vreinterpretq_u16_s16(qz), vreinterpretq_u16_s16(qz));
        nz_mask |= (sfx_u64)vaddvq_u16(vandq_u16(nzv, vbits)) << (g * 8);
    }
    return nz_mask;
}

#else /* Scalar 16-bit-exact Loeffler reference (host x86 — bit-identical to NEON SQRDMULH!) */

static inline sfx_s16 sfx_qadd16(sfx_s32 a, sfx_s32 b) {
    sfx_s32 s = a + b;
    if (s >  32767) return  32767;
    if (s < -32768) return -32768;
    return (sfx_s16)s;
}
static inline sfx_s16 sfx_qsub16(sfx_s32 a, sfx_s32 b) {
    sfx_s32 s = a - b;
    if (s >  32767) return  32767;
    if (s < -32768) return -32768;
    return (sfx_s16)s;
}
static inline sfx_s16 sfx_sqrdmulh16(sfx_s16 a, sfx_s16 b) {
    if (a == -32768 && b == -32768) return 32767;
    sfx_s32 p = ((sfx_s32)a * (sfx_s32)b + 16384) >> 15;
    if (p >  32767) return  32767;
    if (p < -32768) return -32768;
    return (sfx_s16)p;
}

static inline void sfx_idct_1d_scalar16(sfx_s16 v[8]) {
    sfx_s16 x0 = v[0], x1 = v[1], x2 = v[2], x3 = v[3];
    sfx_s16 x4 = v[4], x5 = v[5], x6 = v[6], x7 = v[7];
    sfx_s16 e0 = sfx_sqrdmulh16(sfx_qadd16(x0, x4), 23170);
    sfx_s16 e1 = sfx_sqrdmulh16(sfx_qsub16(x0, x4), 23170);
    sfx_s16 e3 = sfx_qadd16(sfx_sqrdmulh16(x2, 30274), sfx_sqrdmulh16(x6, 12540));
    sfx_s16 e2 = sfx_qsub16(sfx_sqrdmulh16(x2, 12540), sfx_sqrdmulh16(x6, 30274));
    sfx_s16 t0 = sfx_qadd16(e0, e3), t3 = sfx_qsub16(e0, e3);
    sfx_s16 t1 = sfx_qadd16(e1, e2), t2 = sfx_qsub16(e1, e2);

    sfx_s16 p  = sfx_sqrdmulh16(sfx_qadd16(x1, x7), 23170);
    sfx_s16 m  = sfx_sqrdmulh16(sfx_qsub16(x1, x7), 23170);
    sfx_s16 a  = sfx_qadd16(p, x3), b = sfx_qadd16(m, x5);
    sfx_s16 c  = sfx_qsub16(p, x3), d = sfx_qsub16(m, x5);
    sfx_s16 o0 = sfx_qadd16(sfx_sqrdmulh16(a, 27246), sfx_sqrdmulh16(b, 18205));
    sfx_s16 o3 = sfx_qsub16(sfx_sqrdmulh16(b, 27246), sfx_sqrdmulh16(a, 18205));
    sfx_s16 o1 = sfx_qadd16(sfx_sqrdmulh16(d, 32138), sfx_sqrdmulh16(c,  6393));
    sfx_s16 o2 = sfx_qsub16(sfx_sqrdmulh16(c, 32138), sfx_sqrdmulh16(d,  6393));

    v[0] = sfx_qadd16(t0, o0); v[7] = sfx_qsub16(t0, o0);
    v[1] = sfx_qadd16(t1, o1); v[6] = sfx_qsub16(t1, o1);
    v[2] = sfx_qadd16(t2, o2); v[5] = sfx_qsub16(t2, o2);
    v[3] = sfx_qadd16(t3, o3); v[4] = sfx_qsub16(t3, o3);
}

static inline void sfx_fdct_1d_scalar16(sfx_s16 v[8]) {
    sfx_s16 s0 = sfx_qadd16(v[0], v[7]), od0 = sfx_qsub16(v[0], v[7]);
    sfx_s16 s1 = sfx_qadd16(v[1], v[6]), od1 = sfx_qsub16(v[1], v[6]);
    sfx_s16 s2 = sfx_qadd16(v[2], v[5]), od2 = sfx_qsub16(v[2], v[5]);
    sfx_s16 s3 = sfx_qadd16(v[3], v[4]), od3 = sfx_qsub16(v[3], v[4]);

    sfx_s16 b0 = sfx_qadd16(s0, s3), b3 = sfx_qsub16(s0, s3);
    sfx_s16 b1 = sfx_qadd16(s1, s2), b2 = sfx_qsub16(s1, s2);
    v[0] = sfx_sqrdmulh16(sfx_qadd16(b0, b1), 23170);
    v[4] = sfx_sqrdmulh16(sfx_qsub16(b0, b1), 23170);
    v[2] = sfx_qadd16(sfx_sqrdmulh16(b3, 30274), sfx_sqrdmulh16(b2, 12540));
    v[6] = sfx_qsub16(sfx_sqrdmulh16(b3, 12540), sfx_sqrdmulh16(b2, 30274));

    sfx_s16 ra = sfx_qsub16(sfx_sqrdmulh16(od0, 27246), sfx_sqrdmulh16(od3, 18205));
    sfx_s16 rb = sfx_qadd16(sfx_sqrdmulh16(od0, 18205), sfx_sqrdmulh16(od3, 27246));
    sfx_s16 rc = sfx_qadd16(sfx_sqrdmulh16(od1,  6393), sfx_sqrdmulh16(od2, 32138));
    sfx_s16 rd = sfx_qsub16(sfx_sqrdmulh16(od1, 32138), sfx_sqrdmulh16(od2,  6393));
    sfx_s16 fp = sfx_qadd16(ra, rc);
    sfx_s16 fm = sfx_qadd16(rb, rd);
    v[3] = sfx_qsub16(ra, rc);
    v[5] = sfx_qsub16(rb, rd);
    v[1] = sfx_sqrdmulh16(sfx_qadd16(fp, fm), 23170);
    v[7] = sfx_sqrdmulh16(sfx_qsub16(fp, fm), 23170);
}

void sfx_idct_8x8(const sfx_s16 coef[64], const sfx_u16 qt[64],
                  sfx_u8 *dst, sfx_u32 dst_stride) {
    sfx_u16 ac_or = 0u;
    for (sfx_u32 i = 1u; i < 64u; i++) ac_or |= (sfx_u16)coef[i];
    if (ac_or == 0u) {
        sfx_u8 dc = sfx_clamp_u8_hot(sfx_rshift_round_hot((sfx_s32)coef[0] * (sfx_s32)qt[0], 3) + 128);
        for (sfx_u32 row = 0u; row < 8u; row++) {
            sfx_u8 *o = dst + row * dst_stride;
            o[0] = dc; o[1] = dc; o[2] = dc; o[3] = dc;
            o[4] = dc; o[5] = dc; o[6] = dc; o[7] = dc;
        }
        return;
    }

    sfx_s16 tmp[8][8];
    for (sfx_u32 col = 0u; col < 8u; col++) {
        sfx_s16 v[8];
        for (sfx_u32 r = 0u; r < 8u; r++) {
            sfx_s32 p = (sfx_s32)((sfx_s16)(coef[r * 8u + col] * (sfx_s16)qt[r * 8u + col])) << 2;
            if (p >  32767) p =  32767;
            if (p < -32768) p = -32768;
            v[r] = (sfx_s16)p;
        }
        sfx_idct_1d_scalar16(v);
        for (sfx_u32 r = 0u; r < 8u; r++) tmp[r][col] = v[r];
    }
    for (sfx_u32 r = 0u; r < 8u; r++) {
        sfx_s16 v[8];
        for (sfx_u32 col = 0u; col < 8u; col++) v[col] = tmp[r][col];
        sfx_idct_1d_scalar16(v);
        sfx_u8 *o = dst + r * dst_stride;
        for (sfx_u32 col = 0u; col < 8u; col++) {
            o[col] = sfx_clamp_u8_hot(sfx_rshift_round_hot((sfx_s32)v[col], 4) + 128);
        }
    }
}

sfx_u64 sfx_fdct_quant_8x8_zz(const sfx_u8 *src, sfx_u32 src_stride,
                              const sfx_u16 qt[64], const sfx_u32 qt_recip[64],
                              sfx_s16 out_zz[64]) {
    sfx_s16 tmp[8][8];
    sfx_s16 nat[64];
    for (sfx_u32 r = 0u; r < 8u; r++) {
        const sfx_u8 *s = src + r * src_stride;
        sfx_s16 v[8];
        for (sfx_u32 c = 0u; c < 8u; c++) v[c] = (sfx_s16)(((sfx_s32)s[c] - 128) << 2);
        sfx_fdct_1d_scalar16(v);
        for (sfx_u32 c = 0u; c < 8u; c++) tmp[c][r] = v[c];
    }
    for (sfx_u32 c = 0u; c < 8u; c++) {
        sfx_s16 v[8];
        for (sfx_u32 r = 0u; r < 8u; r++) v[r] = tmp[c][r];
        sfx_fdct_1d_scalar16(v);
        for (sfx_u32 r = 0u; r < 8u; r++) {
            sfx_u32 idx = r * 8u + c;
            sfx_s32 raw = sfx_rshift_round_hot((sfx_s32)v[r], 4);
            sfx_s32 sgn = 0;
            if (raw < 0) { raw = -raw; sgn = 1; }
            sfx_u32 q = qt[idx];
            sfx_s32 qv = (sfx_s32)(((sfx_u64)((sfx_u32)raw + (q >> 1u)) * (sfx_u64)qt_recip[idx]) >> 20);
            if (qv > 1023) qv = 1023;
            nat[idx] = (sfx_s16)(sgn ? -qv : qv);
        }
    }
    sfx_u64 nz_mask = 0ULL;
    for (sfx_u32 z = 0u; z < 64u; z++) {
        sfx_s16 val = nat[SFX_HOT_ZIGZAG[z]];
        out_zz[z] = val;
        if (val != 0) nz_mask |= (1ULL << z);
    }
    return nz_mask;
}
#endif /* __ARM_NEON */

/* =========================================================================
 * Hot Loop 3: MSB-Justified Combined 10-Bit Huffman Block Decoder
 * ========================================================================= */

static inline void sfx_dec_refill_fast_hot(sfx_u64 *p_bbuf, sfx_u32 *p_bcnt,
                                           sfx_u32 *p_bpos, sfx_u8 *p_hit,
                                           const sfx_u8 *data, sfx_u32 dlen) {
    if (*p_bcnt < 26u && !*p_hit) {
        sfx_u32 bpos = *p_bpos;
        if (bpos + 4u <= dlen) {
            sfx_u32 w = *(const sfx_u32_a *)(data + bpos);
            if (((~w - 0x01010101u) & w & 0x80808080u) == 0u) {
                sfx_u32 bcnt = *p_bcnt;
                *p_bbuf |= (sfx_u64)__builtin_bswap32(w) << (32u - bcnt);
                *p_bpos = bpos + 4u;
                *p_bcnt = bcnt + 32u;
                return;
            }
        }
        sfx_dec_refill_slow(p_bbuf, p_bcnt, p_bpos, p_hit, data, dlen);
    }
}

int sfx_decode_block_impl(struct sfx_jpeg_dec *d, sfx_u32 comp_idx,
                          sfx_s16 coef[64], sfx_u64 *out_nz) {
    if (!out_nz) {
#ifdef __ARM_NEON
        int16x8_t vz = vdupq_n_s16(0);
        vst1q_s16(coef +  0, vz); vst1q_s16(coef +  8, vz);
        vst1q_s16(coef + 16, vz); vst1q_s16(coef + 24, vz);
        vst1q_s16(coef + 32, vz); vst1q_s16(coef + 40, vz);
        vst1q_s16(coef + 48, vz); vst1q_s16(coef + 56, vz);
#else
        sfx_u64_a *c64 = (sfx_u64_a *)coef;
        for (sfx_u32 i = 0u; i < 16u; i++) c64[i] = 0ULL;
#endif
    }

    const struct sfx_huff_dec *hdc = &d->dc_huff[d->comp[comp_idx].dc_tbl];
    const struct sfx_huff_dec *hac = &d->ac_huff[d->comp[comp_idx].ac_tbl];

    sfx_u64 bbuf = d->bit_buf;
    sfx_u32 bcnt = d->bit_cnt;
    sfx_u32 bpos = d->byte_pos;
    sfx_u8  hit  = d->hit_marker;
    const sfx_u8 *data = d->data;
    const sfx_u32 dlen = d->len;

    /* Decode DC symbol */
    sfx_dec_refill_fast_hot(&bbuf, &bcnt, &bpos, &hit, data, dlen);
    int s;
    if (bcnt >= 10u) {
        sfx_u16 lk = hdc->look_sym[(sfx_u32)(bbuf >> 54)];
        if (lk != 0u) {
            sfx_u32 nb = (sfx_u32)(lk >> 8);
            bbuf <<= nb;
            bcnt -= nb;
            s = (int)(lk & 0xFFu);
        } else {
            s = sfx_huff_decode_slow(&bbuf, &bcnt, &bpos, &hit, data, dlen, hdc);
        }
    } else if (hit && bcnt > 0u) {
        sfx_u16 lk = hdc->look_sym[(sfx_u32)((bbuf | (~0ULL >> bcnt)) >> 54)];
        sfx_u32 nb = (sfx_u32)(lk >> 8);
        if (nb > 0u && nb <= bcnt) {
            bbuf <<= nb;
            bcnt -= nb;
            s = (int)(lk & 0xFFu);
        } else {
            s = sfx_huff_decode_slow(&bbuf, &bcnt, &bpos, &hit, data, dlen, hdc);
        }
    } else {
        s = sfx_huff_decode_slow(&bbuf, &bcnt, &bpos, &hit, data, dlen, hdc);
    }

    if (s < 0 || s > 11) goto fail;

    sfx_s32 diff = 0;
    if (s > 0) {
        sfx_u32 nb = (sfx_u32)s;
        if (bcnt < nb) {
            sfx_dec_refill_fast_hot(&bbuf, &bcnt, &bpos, &hit, data, dlen);
            if (bcnt < nb) goto fail;
        }
        sfx_s32 v = (sfx_s32)(bbuf >> (64u - nb));
        sfx_s32 neg = ((sfx_s64)bbuf < 0) ? 0 : ((sfx_s32)(~0u << nb) + 1);
        bbuf <<= nb;
        bcnt -= nb;
        diff = v + neg;
    }
    sfx_s32 dc = d->dc_pred[comp_idx] + diff;
    d->dc_pred[comp_idx] = dc;
    coef[0] = (sfx_s16)dc;
    sfx_u64 nz = (dc != 0) ? 1ULL : 0ULL;

    sfx_u32 k = 1u;
    while (k < 64u) {
        sfx_dec_refill_fast_hot(&bbuf, &bcnt, &bpos, &hit, data, dlen);
        if (bcnt >= 10u) {
            sfx_u32 idx10 = (sfx_u32)(bbuf >> 54);
            sfx_s32 fast = hac->look_ac[idx10];
            sfx_u32 nb_tot = (sfx_u32)(fast & 0x0Fu);
            if (nb_tot != 0u) {
                bbuf <<= nb_tot;
                bcnt -= nb_tot;
                k += (sfx_u32)((fast >> 4) & 0x0Fu);
                if (k >= 64u) goto fail;
                sfx_s16 acv = (sfx_s16)((sfx_u32)fast >> 16);
                if (out_nz) { coef[k] = acv; nz |= (1ULL << k); }
                else        { coef[SFX_HOT_ZIGZAG[k]] = acv; }
                k++;
                continue;
            }
            if (fast != 0) {
                sfx_u32 nb_eob = (sfx_u32)((fast >> 8) & 0x0Fu);
                bbuf <<= nb_eob;
                bcnt -= nb_eob;
                break;
            }
        }

        int rs;
        if (bcnt >= 10u) {
            sfx_u16 lk = hac->look_sym[(sfx_u32)(bbuf >> 54)];
            if (lk != 0u) {
                sfx_u32 nb = (sfx_u32)(lk >> 8);
                bbuf <<= nb;
                bcnt -= nb;
                rs = (int)(lk & 0xFFu);
            } else {
                rs = sfx_huff_decode_slow(&bbuf, &bcnt, &bpos, &hit, data, dlen, hac);
            }
        } else if (hit && bcnt > 0u) {
            sfx_u16 lk = hac->look_sym[(sfx_u32)((bbuf | (~0ULL >> bcnt)) >> 54)];
            sfx_u32 nb = (sfx_u32)(lk >> 8);
            if (nb > 0u && nb <= bcnt) {
                bbuf <<= nb;
                bcnt -= nb;
                rs = (int)(lk & 0xFFu);
            } else {
                rs = sfx_huff_decode_slow(&bbuf, &bcnt, &bpos, &hit, data, dlen, hac);
            }
        } else {
            rs = sfx_huff_decode_slow(&bbuf, &bcnt, &bpos, &hit, data, dlen, hac);
        }

        if (rs < 0) goto fail;
        sfx_u32 r  = (sfx_u32)(rs >> 4);
        sfx_u32 sz = (sfx_u32)(rs & 0x0Fu);
        if (sz == 0u) {
            if (r == 15u) { k += 16u; continue; }
            break;
        }
        k += r;
        if (k >= 64u || sz > 10u) goto fail;
        if (bcnt < sz) {
            sfx_dec_refill_fast_hot(&bbuf, &bcnt, &bpos, &hit, data, dlen);
            if (bcnt < sz) goto fail;
        }
        sfx_s32 acv = (sfx_s32)(bbuf >> (64u - sz));
        sfx_s32 neg = ((sfx_s64)bbuf < 0) ? 0 : ((sfx_s32)(~0u << sz) + 1);
        bbuf <<= sz;
        bcnt -= sz;
        sfx_s16 val = (sfx_s16)(acv + neg);
        if (out_nz) { coef[k] = val; nz |= (1ULL << k); }
        else        { coef[SFX_HOT_ZIGZAG[k]] = val; }
        k++;
    }

    if (out_nz) *out_nz = nz;
    d->bit_buf = bbuf; d->bit_cnt = bcnt; d->byte_pos = bpos; d->hit_marker = hit;
    return 1;

fail:
    d->bit_buf = bbuf; d->bit_cnt = bcnt; d->byte_pos = bpos; d->hit_marker = hit;
    return 0;
}

/* =========================================================================
 * Hot Loop 4: Bitmask-Driven Huffman Encoder (F-16: fast_room = 512u!)
 * ========================================================================= */

void sfx_encode_block_zz(struct sfx_jpeg_enc *e, sfx_u32 comp_idx,
                         const sfx_s16 zz[64], sfx_u64 nz_mask,
                         sfx_u32 huff_slot) {
    const struct sfx_huff_enc *hdc = &e->dc_enc[huff_slot];
    const struct sfx_huff_enc *hac = &e->ac_enc[huff_slot];

    sfx_u64 bbuf = e->bit_buf;
    sfx_u32 bcnt = e->bit_cnt;
    sfx_u32 pos  = e->pos;
    sfx_u8 *out  = e->out;
    /* F-16: 512 B headroom exceeds theoretical worst-case 1-block stuffed output (~416 B)! */
    const int fast_room = (e->cap >= 512u && pos <= e->cap - 512u);

    #define SFX_ENC_PUT_NZ(bits_, nb_) do { \
        sfx_u32 _nb = (nb_); \
        bbuf = (bbuf << _nb) | (sfx_u64)(bits_); \
        bcnt += _nb; \
        if (bcnt >= 32u) { \
            bcnt -= 32u; \
            sfx_u32 _w = (sfx_u32)(bbuf >> bcnt); \
            if (fast_room && (((~_w - 0x01010101u) & _w & 0x80808080u) == 0u)) { \
                *(sfx_u32_a *)(out + pos) = __builtin_bswap32(_w); \
                pos += 4u; \
            } else { \
                sfx_enc_flush32_slow(e, &pos, _w); \
            } \
        } \
    } while (0)

    sfx_s32 dc = zz[0];
    sfx_s32 diff = dc - e->dc_pred[comp_idx];
    e->dc_pred[comp_idx] = dc;
    if (diff > 2047) diff = 2047;
    if (diff < -2047) diff = -2047;

    if (diff != 0) {
        sfx_s32 sgn = diff >> 31;
        sfx_u32 abs_d = (sfx_u32)((diff ^ sgn) - sgn);
        sfx_u32 cat = 32u - (sfx_u32)__builtin_clz(abs_d);
        sfx_u32 mag = (sfx_u32)(diff + sgn) & ((1u << cat) - 1u);
        SFX_ENC_PUT_NZ(((sfx_u32)hdc->code[cat] << cat) | mag, (sfx_u32)hdc->size[cat] + cat);
    } else {
        SFX_ENC_PUT_NZ(hdc->code[0], hdc->size[0]);
    }

    sfx_u64 mask = nz_mask & ~1ULL;
    sfx_u32 prev_z = 0u;
    const sfx_u32 zrl_c = hac->code[0xF0u], zrl_s = hac->size[0xF0u];

    while (mask) {
        sfx_u32 z = (sfx_u32)__builtin_ctzll(mask);
        mask &= mask - 1ULL;
        sfx_u32 run = z - prev_z - 1u;
        prev_z = z;
        while (run >= 16u) {
            SFX_ENC_PUT_NZ(zrl_c, zrl_s);
            run -= 16u;
        }
        sfx_s32 ac = zz[z];
        sfx_s32 sgn = ac >> 31;
        sfx_u32 abs_a = (sfx_u32)((ac ^ sgn) - sgn);
        if (abs_a > 1023u) { abs_a = 1023u; ac = sgn ? -1023 : 1023; }
        sfx_u32 ac_cat = 32u - (sfx_u32)__builtin_clz(abs_a);
        sfx_u32 sym = (run << 4) | ac_cat;
        sfx_u32 mag = (sfx_u32)(ac + sgn) & ((1u << ac_cat) - 1u);
        SFX_ENC_PUT_NZ(((sfx_u32)hac->code[sym] << ac_cat) | mag, (sfx_u32)hac->size[sym] + ac_cat);
    }
    if (prev_z < 63u) {
        SFX_ENC_PUT_NZ(hac->code[0x00u], hac->size[0x00u]);
    }

    #undef SFX_ENC_PUT_NZ
    e->bit_buf = bbuf;
    e->bit_cnt = bcnt;
    e->pos     = pos;
}

/* =========================================================================
 * Hot Loop 5: DCT-Domain Organic 35mm Film Grain Strip
 * ========================================================================= */

static void sfx_requant_zz_block_hot(sfx_s16 zz[64], sfx_u64 *p_nz,
                                     const sfx_u16 sq[64], const sfx_u16 dq[64], const sfx_u32 dr[64]) {
    sfx_u64 old_nz = *p_nz;
    sfx_u64 new_nz = 0ULL;
    while (old_nz) {
        sfx_u32 z = (sfx_u32)__builtin_ctzll(old_nz);
        old_nz &= old_nz - 1ULL;
        sfx_u32 nat = SFX_HOT_ZIGZAG[z];
        sfx_s32 cv = zz[z];
        sfx_s32 sgn = 0;
        if (cv < 0) { cv = -cv; sgn = 1; }
        sfx_u32 v = (sfx_u32)cv * (sfx_u32)sq[nat];
        sfx_s32 qv = (sfx_s32)(((sfx_u64)(v + (dq[nat] >> 1u)) * (sfx_u64)dr[nat]) >> 20);
        if (qv > 1023) qv = 1023;
        zz[z] = (sfx_s16)(sgn ? -qv : qv);
        if (qv != 0) new_nz |= (1ULL << z);
    }
    if ((new_nz & 1ULL) == 0ULL) zz[0] = 0;
    *p_nz = new_nz;
}

static __attribute__((noinline)) void sfx_dct_grain_block_hot(
    sfx_s16 blk[64], sfx_u64 *p_nz,
    const sfx_s16 *g13, const sfx_s16 *g17,
    const sfx_u32 *inv_q, sfx_u32 zz_cnt,
    sfx_s32 amp, sfx_s16 dc_min, sfx_s16 dc_max)
{
    if (amp <= 0) return;
    sfx_u64 old_nz = *p_nz;
    sfx_u64 rd_mask = old_nz | 1ULL;
    sfx_u64 new_nz = (zz_cnt < 64u) ? (old_nz & (~0ULL << zz_cnt)) : 0ULL;

#ifdef __ARM_NEON
    const uint16x8_t vbit8 = { 1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u };
    const uint32x4_t v128u = vdupq_n_u32(128u);
    const int32x4_t  v32k  = vdupq_n_s32(32768);
    const int16x8_t  vminc = vdupq_n_s16(-1023);
    const int16x8_t  vmaxc = vdupq_n_s16(1023);
    for (sfx_u32 z = 0u; z < zz_cnt; z += 8u) {
        int16x8_t vg = vaddq_s16(vld1q_s16(g13 + z), vld1q_s16(g17 + z));
        uint32x4_t sc0 = vshrq_n_u32(vaddq_u32(vmulq_n_u32(vld1q_u32(inv_q + z),      (sfx_u32)amp), v128u), 8);
        uint32x4_t sc1 = vshrq_n_u32(vaddq_u32(vmulq_n_u32(vld1q_u32(inv_q + z + 4u), (sfx_u32)amp), v128u), 8);
        int32x4_t p0 = vmull_s16(vget_low_s16(vg),  vreinterpret_s16_u16(vmovn_u32(sc0)));
        int32x4_t p1 = vmull_s16(vget_high_s16(vg), vreinterpret_s16_u16(vmovn_u32(sc1)));
        int32x4_t s0 = vshrq_n_s32(p0, 31), s1 = vshrq_n_s32(p1, 31);
        int32x4_t d0 = vsubq_s32(veorq_s32(vshrq_n_s32(vaddq_s32(vabsq_s32(p0), v32k), 16), s0), s0);
        int32x4_t d1 = vsubq_s32(veorq_s32(vshrq_n_s32(vaddq_s32(vabsq_s32(p1), v32k), 16), s1), s1);
        int16x8_t vdg = vcombine_s16(vmovn_s32(d0), vmovn_s32(d1));
        uint16x8_t vm = vtstq_u16(vdupq_n_u16((sfx_u16)(rd_mask >> z)), vbit8);
        int16x8_t vo = vandq_s16(vld1q_s16(blk + z), vreinterpretq_s16_u16(vm));
        int16x8_t vn = vmaxq_s16(vminc, vminq_s16(vmaxc, vaddq_s16(vo, vdg)));
        vst1q_s16(blk + z, vn);
        uint16x8_t nzv = vtstq_u16(vreinterpretq_u16_s16(vn), vreinterpretq_u16_s16(vn));
        new_nz |= (sfx_u64)vaddvq_u16(vandq_u16(nzv, vbit8)) << z;
    }
#else
    for (sfx_u32 z = 0u; z < zz_cnt; z++) {
        sfx_s32 g = (sfx_s32)g13[z] + (sfx_s32)g17[z];
        sfx_s32 sc = (sfx_s32)(((sfx_u32)amp * inv_q[z] + 128u) >> 8);
        sfx_s32 prod = g * sc;
        sfx_s32 dg = (prod >= 0) ? ((prod + 32768) >> 16) : -((-prod + 32768) >> 16);
        sfx_s32 orig = ((rd_mask >> z) & 1ULL) ? (sfx_s32)blk[z] : 0;
        sfx_s32 nv = orig + dg;
        if (nv < -1023) nv = -1023;
        if (nv >  1023) nv =  1023;
        blk[z] = (sfx_s16)nv;
        if (nv != 0) new_nz |= (1ULL << z);
    }
#endif
    if (blk[0] < dc_min) blk[0] = dc_min;
    if (blk[0] > dc_max) blk[0] = dc_max;
    if (blk[0] != 0) new_nz |= 1ULL;
    else             new_nz &= ~1ULL;
    *p_nz = new_nz;
}

void sfx_dct_grain_strip(
    const struct sfx_jpeg_dec *d, const struct sfx_jpeg_enc *e,
    sfx_u32 strip_idx, const struct sfx_grain_sheet *gs,
    sfx_u32 q_scale_pct, int already_requant,
    const sfx_u8 luma_lut[256], const sfx_u8 chrm_lut[256],
    int do_chroma, sfx_s16 (*blks)[64], sfx_u64 *nzs)
{
    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 hs = d->comp[0].h_samp, vs = d->comp[0].v_samp;
    sfx_u32 y_per = hs * vs;
    sfx_u32 q0_y = already_requant ? (sfx_u32)e->qt_enc[0][0] : (sfx_u32)d->qt[d->comp[0].qt_id][0];
    sfx_u32 bi = 0u;

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        sfx_u32 my = my0 + mr;
        if (my >= d->mcus_y) break;
        sfx_u32 by_base = my * vs;
        sfx_u32 mc_y13 = my % SFX_GRAIN_P1;
        sfx_u32 mc_y17 = my % SFX_GRAIN_P2;
        sfx_u32 cr_y13 = (my + 7u) % SFX_GRAIN_P1;
        sfx_u32 cr_y17 = (my + 11u) % SFX_GRAIN_P2;
        sfx_u32 mx13 = 0u, mx17 = 0u;

        for (sfx_u32 mx = 0u; mx < d->mcus_x; mx++) {
            sfx_u32 bx_base = mx * hs;
            sfx_s32 y_mcu_sum = 0;

            for (sfx_u32 vy = 0u; vy < vs; vy++) {
                sfx_u32 by = by_base + vy;
                sfx_u32 r13 = (by % SFX_GRAIN_P1) * SFX_GRAIN_P1;
                sfx_u32 r17 = (by % SFX_GRAIN_P2) * SFX_GRAIN_P2;
                for (sfx_u32 hx = 0u; hx < hs; hx++) {
                    sfx_u32 bx = bx_base + hx;
                    sfx_s32 ydc = 128 + (((sfx_s32)blks[bi][0] * (sfx_s32)q0_y + 4) >> 3);
                    if (ydc < 0) ydc = 0;
                    if (ydc > 255) ydc = 255;
                    y_mcu_sum += ydc;

                    if (!already_requant && q_scale_pct != 100u) {
                        sfx_requant_zz_block_hot(blks[bi], &nzs[bi],
                                                 d->qt[d->comp[0].qt_id], e->qt_enc[0], e->qt_recip[0]);
                    }
                    sfx_dct_grain_block_hot(blks[bi], &nzs[bi],
                                            gs->y13[r13 + (bx % SFX_GRAIN_P1)],
                                            gs->y17[r17 + (bx % SFX_GRAIN_P2)],
                                            gs->inv_qy, gs->y_zz_cnt,
                                            (sfx_s32)luma_lut[ydc], gs->dc_min_y, gs->dc_max_y);
                    bi++;
                }
            }

            if (d->ncomp > 1u) {
                sfx_s32 y_avg = (y_per == 2u) ? (y_mcu_sum >> 1) :
                                (y_per == 4u) ? (y_mcu_sum >> 2) : y_mcu_sum;
                sfx_s32 camp = do_chroma ? (sfx_s32)chrm_lut[y_avg] : 0;
                for (sfx_u32 c = 1u; c <= 2u; c++) {
                    if (!already_requant && (q_scale_pct != 100u || d->comp[c].qt_id != d->comp[1].qt_id)) {
                        sfx_requant_zz_block_hot(blks[bi], &nzs[bi],
                                                 d->qt[d->comp[c].qt_id], e->qt_enc[1], e->qt_recip[1]);
                    }
                    if (camp > 0 && gs->c_zz_cnt > 0u) {
                        sfx_u32 cx13 = (c == 1u) ? mx13 : ((mx13 + 5u >= SFX_GRAIN_P1) ? (mx13 + 5u - SFX_GRAIN_P1) : (mx13 + 5u));
                        sfx_u32 cx17 = (c == 1u) ? mx17 : ((mx17 + 9u >= SFX_GRAIN_P2) ? (mx17 + 9u - SFX_GRAIN_P2) : (mx17 + 9u));
                        sfx_u32 cy13 = (c == 1u) ? mc_y13 : cr_y13;
                        sfx_u32 cy17 = (c == 1u) ? mc_y17 : cr_y17;
                        sfx_dct_grain_block_hot(blks[bi], &nzs[bi],
                                                gs->c13[cy13 * SFX_GRAIN_P1 + cx13],
                                                gs->c17[cy17 * SFX_GRAIN_P2 + cx17],
                                                gs->inv_qc, gs->c_zz_cnt,
                                                camp, gs->dc_min_c, gs->dc_max_c);
                    }
                    bi++;
                }
            }
            if (++mx13 == SFX_GRAIN_P1) mx13 = 0u;
            if (++mx17 == SFX_GRAIN_P2) mx17 = 0u;
        }
    }
}

/* =========================================================================
 * Hot Loop 6: Double Exposure / Live Composite Blend (Zero Store-Load Stall!)
 * ========================================================================= */

void sfx_blend_y_row8(const sfx_u8 *y1p, const sfx_u8 *y2p, sfx_u8 *dst) {
#ifdef __ARM_NEON
    uint16x8_t vy1 = vmovl_u8(vld1_u8(y1p));
    uint16x8_t vy2 = vmovl_u8(vld1_u8(y2p));
    uint16x8_t v255 = vdupq_n_u16(255u), v1 = vdupq_n_u16(1u);
    uint16x8_t vlin = vshrq_n_u16(vaddq_u16(vaddq_u16(vy1, vy2), v1), 1);
    uint16x8_t vs1  = vshrq_n_u16(vmulq_n_u16(vy1, 196u), 8);
    uint16x8_t vs2  = vshrq_n_u16(vmulq_n_u16(vy2, 196u), 8);
    uint16x8_t vp   = vmulq_u16(vsubq_u16(v255, vs1), vsubq_u16(v255, vs2));
    uint16x8_t vdiv = vshrq_n_u16(vaddq_u16(vaddq_u16(vp, v1), vshrq_n_u16(vp, 8)), 8);
    uint16x8_t vscr = vsubq_u16(v255, vdiv);
    uint16x8_t vyo  = vshrq_n_u16(vaddq_u16(vaddq_u16(vmulq_n_u16(vlin, 96u), vmulq_n_u16(vscr, 160u)),
                                            vdupq_n_u16(128u)), 8);
    vst1_u8(dst, vqmovn_u16(vyo));
#else
    for (sfx_u32 k = 0u; k < 8u; k++) {
        sfx_u32 y1 = y1p[k], y2 = y2p[k];
        sfx_u32 lin = (y1 + y2 + 1u) >> 1;
        sfx_u32 s1 = (y1 * 196u) >> 8, s2 = (y2 * 196u) >> 8;
        sfx_u32 p = (255u - s1) * (255u - s2);
        sfx_u32 scr = 255u - ((p + 1u + (p >> 8)) >> 8);
        sfx_u32 yo = (lin * 96u + scr * 160u + 128u) >> 8;
        dst[k] = (sfx_u8)((yo > 255u) ? 255u : yo);
    }
#endif
}

/* Wave 19: Direct vld1q_lane_u16 eliminates inv_a[8] stack store-to-load forwarding stalls! */
__attribute__((noinline)) void sfx_blend_c_row8(const sfx_u8 *y1p, const sfx_u8 *y2p,
                      const sfx_u8 *cb1p, const sfx_u8 *cb2p,
                      const sfx_u8 *cr1p, const sfx_u8 *cr2p,
                      sfx_u8 *cb_out, sfx_u8 *cr_out,
                      const sfx_u16 inv_wsum[560]) {
#ifdef __ARM_NEON
    uint16x8_t vw1 = vaddq_u16(vmovl_u8(vld1_u8(y1p)), vdupq_n_u16(24u));
    uint16x8_t vw2 = vaddq_u16(vmovl_u8(vld1_u8(y2p)), vdupq_n_u16(24u));
    uint16x8_t vws = vaddq_u16(vw1, vw2);
    uint16x8_t vwh = vshrq_n_u16(vws, 1);

    uint16x8_t vi16 = vdupq_n_u16(0u);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[0] + (sfx_u32)y2p[0] + 48u], vi16, 0);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[1] + (sfx_u32)y2p[1] + 48u], vi16, 1);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[2] + (sfx_u32)y2p[2] + 48u], vi16, 2);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[3] + (sfx_u32)y2p[3] + 48u], vi16, 3);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[4] + (sfx_u32)y2p[4] + 48u], vi16, 4);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[5] + (sfx_u32)y2p[5] + 48u], vi16, 5);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[6] + (sfx_u32)y2p[6] + 48u], vi16, 6);
    vi16 = vld1q_lane_u16(&inv_wsum[(sfx_u32)y1p[7] + (sfx_u32)y2p[7] + 48u], vi16, 7);

    uint32x4_t vi0 = vmovl_u16(vget_low_u16(vi16)), vi1 = vmovl_high_u16(vi16);
    uint16x8_t vcb1 = vmovl_u8(vld1_u8(cb1p)), vcb2 = vmovl_u8(vld1_u8(cb2p));
    uint16x8_t vcr1 = vmovl_u8(vld1_u8(cr1p)), vcr2 = vmovl_u8(vld1_u8(cr2p));
    uint32x4_t cbn0 = vaddq_u32(vmlal_u16(vmull_u16(vget_low_u16(vcb1), vget_low_u16(vw1)), vget_low_u16(vcb2), vget_low_u16(vw2)), vmovl_u16(vget_low_u16(vwh)));
    uint32x4_t cbn1 = vaddq_u32(vmlal_u16(vmull_u16(vget_high_u16(vcb1), vget_high_u16(vw1)), vget_high_u16(vcb2), vget_high_u16(vw2)), vmovl_u16(vget_high_u16(vwh)));
    uint32x4_t crn0 = vaddq_u32(vmlal_u16(vmull_u16(vget_low_u16(vcr1), vget_low_u16(vw1)), vget_low_u16(vcr2), vget_low_u16(vw2)), vmovl_u16(vget_low_u16(vwh)));
    uint32x4_t crn1 = vaddq_u32(vmlal_u16(vmull_u16(vget_high_u16(vcr1), vget_high_u16(vw1)), vget_high_u16(vcr2), vget_high_u16(vw2)), vmovl_u16(vget_high_u16(vwh)));
    vst1_u8(cb_out, vmovn_u16(vcombine_u16(vshrn_n_u32(vmulq_u32(cbn0, vi0), 16), vshrn_n_u32(vmulq_u32(cbn1, vi1), 16))));
    vst1_u8(cr_out, vmovn_u16(vcombine_u16(vshrn_n_u32(vmulq_u32(crn0, vi0), 16), vshrn_n_u32(vmulq_u32(crn1, vi1), 16))));
#else
    for (sfx_u32 k = 0u; k < 8u; k++) {
        sfx_u32 w1 = (sfx_u32)y1p[k] + 24u, w2 = (sfx_u32)y2p[k] + 24u, wsum = w1 + w2;
        sfx_u32 inv = (sfx_u32)inv_wsum[wsum];
        cb_out[k] = (sfx_u8)((((sfx_u32)cb1p[k] * w1 + (sfx_u32)cb2p[k] * w2 + (wsum >> 1)) * inv) >> 16);
        cr_out[k] = (sfx_u8)((((sfx_u32)cr1p[k] * w1 + (sfx_u32)cr2p[k] * w2 + (wsum >> 1)) * inv) >> 16);
    }
#endif
}

void sfx_max_y_row8(const sfx_u8 *y1p, const sfx_u8 *y2p, sfx_u8 *dst) {
#ifdef __ARM_NEON
    vst1_u8(dst, vmax_u8(vld1_u8(y1p), vld1_u8(y2p)));
#else
    for (sfx_u32 k = 0u; k < 8u; k++) dst[k] = (y1p[k] >= y2p[k]) ? y1p[k] : y2p[k];
#endif
}

void sfx_max_c_row8(const sfx_u8 *y1p, const sfx_u8 *y2p,
                    const sfx_u8 *cb1p, const sfx_u8 *cb2p,
                    const sfx_u8 *cr1p, const sfx_u8 *cr2p,
                    sfx_u8 *cb_out, sfx_u8 *cr_out) {
#ifdef __ARM_NEON
    uint8x8_t mask = vcge_u8(vld1_u8(y1p), vld1_u8(y2p));
    vst1_u8(cb_out, vbsl_u8(mask, vld1_u8(cb1p), vld1_u8(cb2p)));
    vst1_u8(cr_out, vbsl_u8(mask, vld1_u8(cr1p), vld1_u8(cr2p)));
#else
    for (sfx_u32 k = 0u; k < 8u; k++) {
        if (y1p[k] >= y2p[k]) { cb_out[k] = cb1p[k]; cr_out[k] = cr1p[k]; }
        else                  { cb_out[k] = cb2p[k]; cr_out[k] = cr2p[k]; }
    }
#endif
}

void sfx_dexp_blend_mcu(
    const struct sfx_jpeg_dec *d2, const struct sfx_jpeg_dec *d1,
    const struct sfx_jpeg_enc *e, const sfx_u16 inv_wsum[560], int is_max_luma,
    sfx_s16 (*b1)[64], const sfx_s16 (*b2)[64], sfx_u64 *nzs)
{
    const sfx_u32 hs = d1->comp[0].h_samp, vs = d1->comp[0].v_samp;
    const sfx_u16 *qt1_y = d1->qt[d1->comp[0].qt_id], *qt2_y = d2->qt[d2->comp[0].qt_id];
    sfx_u8 y1[16][16], y2[16][16], yo[16][16];
    sfx_u32 bi = 0u;

    for (sfx_u32 vy = 0u; vy < vs; vy++) {
        for (sfx_u32 hx = 0u; hx < hs; hx++) {
            sfx_idct_8x8(b1[bi], qt1_y, &y1[vy * 8u][hx * 8u], 16u);
            sfx_idct_8x8(b2[bi], qt2_y, &y2[vy * 8u][hx * 8u], 16u);
            for (sfx_u32 r = 0u; r < 8u; r++) {
                if (is_max_luma) {
                    sfx_max_y_row8(&y1[vy * 8u + r][hx * 8u], &y2[vy * 8u + r][hx * 8u], &yo[vy * 8u + r][hx * 8u]);
                } else {
                    sfx_blend_y_row8(&y1[vy * 8u + r][hx * 8u], &y2[vy * 8u + r][hx * 8u], &yo[vy * 8u + r][hx * 8u]);
                }
            }
            nzs[bi] = sfx_fdct_quant_8x8_zz(&yo[vy * 8u][hx * 8u], 16u,
                                            e->qt_enc[0], e->qt_recip[0], b1[bi]);
            bi++;
        }
    }
    if (d1->ncomp > 1u) {
        sfx_u8 cb1[8][8], cb2[8][8], cr1[8][8], cr2[8][8], cbo[8][8], cro[8][8];
        sfx_idct_8x8(b1[bi],     d1->qt[d1->comp[1].qt_id], &cb1[0][0], 8u);
        sfx_idct_8x8(b2[bi],     d2->qt[d2->comp[1].qt_id], &cb2[0][0], 8u);
        sfx_idct_8x8(b1[bi + 1], d1->qt[d1->comp[2].qt_id], &cr1[0][0], 8u);
        sfx_idct_8x8(b2[bi + 1], d2->qt[d2->comp[2].qt_id], &cr2[0][0], 8u);

        sfx_u8 yc1[8], yc2[8];
        for (sfx_u32 r = 0u; r < 8u; r++) {
            const sfx_u8 *py1 = y1[r], *py2 = y2[r];
            if (hs == 2u && vs == 1u) {
#ifdef __ARM_NEON
                uint8x8x2_t p1 = vld2_u8(y1[r]);
                uint8x8x2_t p2 = vld2_u8(y2[r]);
                vst1_u8(yc1, vhadd_u8(p1.val[0], p1.val[1]));
                vst1_u8(yc2, vhadd_u8(p2.val[0], p2.val[1]));
#else
                for (sfx_u32 k = 0u; k < 8u; k++) {
                    yc1[k] = (sfx_u8)(((sfx_u32)y1[r][2u * k] + y1[r][2u * k + 1u]) >> 1);
                    yc2[k] = (sfx_u8)(((sfx_u32)y2[r][2u * k] + y2[r][2u * k + 1u]) >> 1);
                }
#endif
                py1 = yc1; py2 = yc2;
            } else if (hs == 2u && vs == 2u) {
                for (sfx_u32 k = 0u; k < 8u; k++) {
                    yc1[k] = (sfx_u8)(((sfx_u32)y1[2u * r][2u * k] + y1[2u * r][2u * k + 1u] +
                                       y1[2u * r + 1u][2u * k] + y1[2u * r + 1u][2u * k + 1u]) >> 2);
                    yc2[k] = (sfx_u8)(((sfx_u32)y2[2u * r][2u * k] + y2[2u * r][2u * k + 1u] +
                                       y2[2u * r + 1u][2u * k] + y2[2u * r + 1u][2u * k + 1u]) >> 2);
                }
                py1 = yc1; py2 = yc2;
            } else if (hs == 1u && vs == 2u) {
                for (sfx_u32 k = 0u; k < 8u; k++) {
                    yc1[k] = (sfx_u8)(((sfx_u32)y1[2u * r][k] + y1[2u * r + 1u][k]) >> 1);
                    yc2[k] = (sfx_u8)(((sfx_u32)y2[2u * r][k] + y2[2u * r + 1u][k]) >> 1);
                }
                py1 = yc1; py2 = yc2;
            }
            if (is_max_luma) {
                sfx_max_c_row8(py1, py2, cb1[r], cb2[r], cr1[r], cr2[r], cbo[r], cro[r]);
            } else {
                sfx_blend_c_row8(py1, py2, cb1[r], cb2[r], cr1[r], cr2[r], cbo[r], cro[r], inv_wsum);
            }
        }
        nzs[bi]     = sfx_fdct_quant_8x8_zz(&cbo[0][0], 8u, e->qt_enc[1], e->qt_recip[1], b1[bi]);
        nzs[bi + 1] = sfx_fdct_quant_8x8_zz(&cro[0][0], 8u, e->qt_enc[1], e->qt_recip[1], b1[bi + 1]);
    }
}
