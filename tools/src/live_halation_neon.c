/*
 * live_halation_neon.c — Standalone ARM64 Cortex-A53 NEON Real-Time Optical Halation
 *                        & 35mm Band-Pass Film Grain Preview Kernel.
 *
 * Pure integer C11 + ARMv8.0 NEON (<arm_neon.h>) — zero floating-point, zero libc
 * heap allocations, bit-exact parity between ARM64 NEON and portable C reference paths.
 * Freestanding PIC compliant: 0 ADRP, 0 ARMv8.1 LSE, 0 .data/.bss/.got.
 */
#include "live_halation_neon.h"

#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(LH_FORCE_SCALAR)
#include <arm_neon.h>
#define LH_USE_NEON 1
#else
#define LH_USE_NEON 0
#endif

/* Standard 4x4 ordered Bayer threshold matrix (values 0..15) */
static const uint8_t k_bayer4x4[16] = {
     0u,  8u,  2u, 10u,
    12u,  4u, 14u,  6u,
     3u, 11u,  1u,  9u,
    15u,  7u, 13u,  5u
};

/* Midtone-bell grain luma envelope: strictly 0 for Y < 20 and Y > 236, peaks at Y ~ 120..144 */
static inline uint32_t lh_midtone_weight(uint32_t y) {
    if (y < 20u || y > 236u) {
        return 0u;
    }
    /* Asymmetric bell: gentle rise from shadows (20..112), smooth rolloff toward highlights (144..236) */
    if (y < 112u) {
        uint32_t t = y - 20u;           /* 0..91 */
        return (t * 255u + 46u) / 92u;
    }
    if (y <= 144u) {
        return 255u;
    }
    uint32_t t = 236u - y;              /* 0..91 */
    return (t * 255u + 46u) / 92u;
}

static inline uint32_t lh_xorshift32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

uint16_t lh_composite_under_hud_rgba4444(uint16_t dst_hud, uint16_t src_fx) {
    uint32_t sa = (uint32_t)(src_fx & 0xFu);
    if (sa == 0u) {
        return dst_hud;
    }
    uint32_t da = (uint32_t)(dst_hud & 0xFu);
    if (da == 0u) {
        return src_fx;
    }
    if (da == 0xFu) {
        return dst_hud;
    }
    /* Straight-alpha Porter-Duff: dst_hud OVER src_fx */
    uint32_t inv_da = 15u - da;
    uint32_t out_a_num = da * 15u + sa * inv_da;
    uint32_t out_a = (out_a_num + 7u) / 15u;
    if (out_a > 15u) {
        out_a = 15u;
    }
    if (out_a == 0u) {
        return 0u;
    }
    uint32_t w_dst = da * 15u;
    uint32_t w_src = sa * inv_da;
    uint32_t denom = out_a_num; /* exact premultiplied denominator */
    uint32_t half  = denom >> 1;

    uint32_t dr = (uint32_t)((dst_hud >> 12) & 0xFu);
    uint32_t dg = (uint32_t)((dst_hud >>  8) & 0xFu);
    uint32_t db = (uint32_t)((dst_hud >>  4) & 0xFu);

    uint32_t sr = (uint32_t)((src_fx  >> 12) & 0xFu);
    uint32_t sg = (uint32_t)((src_fx  >>  8) & 0xFu);
    uint32_t sb = (uint32_t)((src_fx  >>  4) & 0xFu);

    uint32_t or4 = (dr * w_dst + sr * w_src + half) / denom;
    uint32_t og4 = (dg * w_dst + sg * w_src + half) / denom;
    uint32_t ob4 = (db * w_dst + sb * w_src + half) / denom;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;

    return lh_pack_rgba4444(or4, og4, ob4, out_a);
}

uint32_t lh_composite_under_hud_abgr8888_from_rgba4444(uint32_t dst_hud, uint16_t src_fx) {
    uint32_t sa4 = (uint32_t)(src_fx & 0xFu);
    if (sa4 == 0u) {
        return dst_hud;
    }
    uint32_t sr = ((uint32_t)(src_fx >> 12) & 0xFu) * 17u;
    uint32_t sg = ((uint32_t)(src_fx >>  8) & 0xFu) * 17u;
    uint32_t sb = ((uint32_t)(src_fx >>  4) & 0xFu) * 17u;
    uint32_t sa = sa4 * 17u;

    uint32_t da = (dst_hud >> 24) & 0xFFu;
    if (da == 0u) {
        return (sa << 24) | (sb << 16) | (sg << 8) | sr;
    }
    if (da == 0xFFu) {
        return dst_hud;
    }
    uint32_t inv_da = 255u - da;
    uint32_t w_dst  = da * 255u;
    uint32_t w_src  = sa * inv_da;
    uint32_t denom  = w_dst + w_src;
    uint32_t half   = denom >> 1;

    uint32_t dr = (dst_hud >>  0) & 0xFFu;
    uint32_t dg = (dst_hud >>  8) & 0xFFu;
    uint32_t db = (dst_hud >> 16) & 0xFFu;

    uint32_t or8 = (dr * w_dst + sr * w_src + half) / denom;
    uint32_t og8 = (dg * w_dst + sg * w_src + half) / denom;
    uint32_t ob8 = (db * w_dst + sb * w_src + half) / denom;
    uint32_t oa8 = (denom + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24) | (ob8 << 16) | (og8 << 8) | or8;
}

lh_config_t lh_config_for_preset(lh_preset_t preset) {
    lh_config_t c;
    c.halation_enable = 0u;
    c.hi_thresh       = 205u;
    c.hi_gain_q4      = 80u;   /* 5.0x */
    c.blur_radius     = 7u;    /* ~28 px radius / 56 px diameter on 640x360 */
    c.halo_strength   = 180u;
    c.core_atten_lo   = 212u;
    c.halo_r4         = 15u;
    c.halo_g4         = 4u;
    c.halo_b4         = 0u;
    c.grain_enable    = 0u;
    c.grain_strength  = 0u;
    c.grain_duty_max  = 6u;

    switch (preset) {
    case LH_PRESET_HALATION_250D:
        c.halation_enable = 1u;
        c.hi_thresh       = 212u;
        c.hi_gain_q4      = 72u;   /* 4.5x */
        c.blur_radius     = 6u;    /* ~24 px effective radius */
        c.halo_strength   = 165u;
        c.core_atten_lo   = 218u;
        c.halo_r4         = 15u;
        c.halo_g4         = 5u;    /* warm tungsten amber-red */
        c.halo_b4         = 0u;
        break;
    case LH_PRESET_HALATION_800T:
        c.halation_enable = 1u;
        c.hi_thresh       = 198u;
        c.hi_gain_q4      = 92u;   /* 5.75x */
        c.blur_radius     = 9u;    /* ~36 px effective radius */
        c.halo_strength   = 230u;
        c.core_atten_lo   = 210u;
        c.halo_r4         = 15u;
        c.halo_g4         = 3u;    /* deep CineStill 800T crimson-orange */
        c.halo_b4         = 0u;
        break;
    case LH_PRESET_GRAIN_250D:
        c.grain_enable    = 1u;
        c.grain_strength  = 110u;
        c.grain_duty_max  = 5u;    /* ~31% sparse Bayer duty cycle (fine 250D) */
        break;
    case LH_PRESET_GRAIN_500T:
        c.grain_enable    = 1u;
        c.grain_strength  = 185u;
        c.grain_duty_max  = 9u;    /* ~56% sparse Bayer duty cycle (rich 500T) */
        break;
    case LH_PRESET_CINEMA_FULL:
        c.halation_enable = 1u;
        c.hi_thresh       = 205u;
        c.hi_gain_q4      = 84u;
        c.blur_radius     = 7u;    /* ~28 px effective radius */
        c.halo_strength   = 195u;
        c.core_atten_lo   = 214u;
        c.halo_r4         = 15u;
        c.halo_g4         = 4u;
        c.halo_b4         = 0u;
        c.grain_enable    = 1u;
        c.grain_strength  = 145u;
        c.grain_duty_max  = 7u;    /* ~44% sparse Bayer duty cycle */
        break;
    case LH_PRESET_CINEMA_NIGHT:
        c.halation_enable = 1u;
        c.hi_thresh       = 194u;
        c.hi_gain_q4      = 96u;
        c.blur_radius     = 10u;   /* ~40 px effective radius / 80 px glow */
        c.halo_strength   = 245u;
        c.core_atten_lo   = 208u;
        c.halo_r4         = 15u;
        c.halo_g4         = 2u;    /* intense night halation red */
        c.halo_b4         = 0u;
        c.grain_enable    = 1u;
        c.grain_strength  = 200u;
        c.grain_duty_max  = 9u;
        break;
    case LH_PRESET_OFF:
    default:
        break;
    }
    return c;
}

void lh_init(lh_state_t *st, uint32_t seed) {
    uint32_t rng = seed ? seed : 0x35A7C201u;
    st->seed = rng;

    /* 1. Synthesize zero-mean white noise into state scratch union (0 KB stack!) */
    int16_t *raw = st->scratch.init_raw;
    for (uint32_t i = 0u; i < LH_GRAIN_SIZE * LH_GRAIN_SIZE; ++i) {
        /* Triangular-like sum of two uniform bytes -> quasi-Gaussian [-255..+255] */
        uint32_t r = lh_xorshift32(&rng);
        int32_t a = (int32_t)(r & 0xFFu);
        int32_t b = (int32_t)((r >> 8) & 0xFFu);
        raw[i] = (int16_t)(a + b - 255);
    }

    /* 2. Apply toroidal 3x3 binomial kernel [1 2 1; 2 4 2; 1 2 1] / 16 -> ~1.6 px halide clump autocorrelation */
    int32_t sum_all = 0;
    for (uint32_t y = 0u; y < LH_GRAIN_SIZE; ++y) {
        uint32_t ym = (y - 1u) & LH_GRAIN_MASK;
        uint32_t yp = (y + 1u) & LH_GRAIN_MASK;
        for (uint32_t x = 0u; x < LH_GRAIN_SIZE; ++x) {
            uint32_t xm = (x - 1u) & LH_GRAIN_MASK;
            uint32_t xp = (x + 1u) & LH_GRAIN_MASK;
            int32_t v =
                raw[ym * LH_GRAIN_SIZE + xm] + 2 * raw[ym * LH_GRAIN_SIZE + x] + raw[ym * LH_GRAIN_SIZE + xp] +
                2 * raw[y * LH_GRAIN_SIZE + xm] + 4 * raw[y * LH_GRAIN_SIZE + x] + 2 * raw[y * LH_GRAIN_SIZE + xp] +
                raw[yp * LH_GRAIN_SIZE + xm] + 2 * raw[yp * LH_GRAIN_SIZE + x] + raw[yp * LH_GRAIN_SIZE + xp];
            /* Scale by 3/16 to restore contrast after low-pass while clamping to [-127..+127] */
            int32_t s = (v * 3) >> 4;
            if (s > 127) s = 127;
            if (s < -127) s = -127;
            st->grain_tile[y * LH_GRAIN_SIZE + x] = (int8_t)s;
            sum_all += s;
        }
    }

    /* 3. Remove DC bias so grain is strictly neutral over any region */
    int32_t mean = sum_all / (int32_t)(LH_GRAIN_SIZE * LH_GRAIN_SIZE);
    if (mean != 0) {
        for (uint32_t i = 0u; i < LH_GRAIN_SIZE * LH_GRAIN_SIZE; ++i) {
            int32_t s = (int32_t)st->grain_tile[i] - mean;
            if (s > 127) s = 127;
            if (s < -127) s = -127;
            st->grain_tile[i] = (int8_t)s;
        }
    }
}

static void lh_extract_rowpair(
    const uint8_t *row0,
    const uint8_t *row1,
    uint8_t       *dst_y,
    uint8_t       *dst_hi,
    uint8_t        thresh,
    uint8_t        gain_q4)
{
#if LH_USE_NEON
    const uint8x8_t v_thresh = vdup_n_u8(thresh);
    const uint8x8_t v_gain   = vdup_n_u8(gain_q4);

    /* Process 16 source pixels (32 bytes UYVY) -> 8 downsampled output pixels per iteration */
    for (uint32_t hx = 0u; hx < LH_HALF_W; hx += 8u) {
        /* vld2q_u8 deinterleaves [U,Y0,V,Y1,...] -> val[0]=chroma, val[1]=16 Y samples */
        uint8x16x2_t p0 = vld2q_u8(row0 + hx * 4u);
        uint8x16x2_t p1 = vld2q_u8(row1 + hx * 4u);

        /* Horizontal pairwise sum of 16 u8 -> 8 u16, then vertical add -> 2x2 sum (0..1020) */
        uint16x8_t s0 = vpaddlq_u8(p0.val[1]);
        uint16x8_t s1 = vpaddlq_u8(p1.val[1]);
        uint16x8_t s2x2 = vaddq_u16(s0, s1);

        /* Rounded >> 2 matches (y00 + y01 + y10 + y11 + 2) >> 2 bit-for-bit */
        uint8x8_t y_avg = vrshrn_n_u16(s2x2, 2);
        vst1_u8(dst_y + hx, y_avg);

        /* Specular extraction: min(255, ((max(0, y_avg - thresh) * gain_q4) + 8) >> 4) */
        uint8x8_t  diff = vqsub_u8(y_avg, v_thresh);
        uint16x8_t prod = vmull_u8(diff, v_gain);
        uint8x8_t  hi   = vqrshrn_n_u16(prod, 4);
        vst1_u8(dst_hi + hx, hi);
    }
#else
    for (uint32_t hx = 0u; hx < LH_HALF_W; ++hx) {
        uint32_t off = hx * 4u;
        uint32_t s = (uint32_t)row0[off + 1u] + (uint32_t)row0[off + 3u]
                   + (uint32_t)row1[off + 1u] + (uint32_t)row1[off + 3u];
        uint32_t y_avg = (s + 2u) >> 2;
        dst_y[hx] = (uint8_t)y_avg;

        uint32_t diff = (y_avg > thresh) ? (y_avg - thresh) : 0u;
        uint32_t hi = (diff * (uint32_t)gain_q4 + 8u) >> 4;
        if (hi > 255u) hi = 255u;
        dst_hi[hx] = (uint8_t)hi;
    }
#endif
}

void lh_extract_highlights(
    const uint8_t *uyvy_320x180,
    uint32_t       uyvy_stride,
    uint8_t       *luma_160x90,
    uint8_t       *hi_160x90,
    uint8_t        thresh,
    uint8_t        gain_q4)
{
    for (uint32_t hy = 0u; hy < LH_HALF_H; ++hy) {
        const uint8_t *row0 = uyvy_320x180 + (2u * hy) * uyvy_stride;
        const uint8_t *row1 = row0 + uyvy_stride;
        lh_extract_rowpair(
            row0, row1,
            luma_160x90 + hy * LH_HALF_W,
            hi_160x90   + hy * LH_HALF_W,
            thresh, gain_q4);
    }
}

void lh_extract_highlights_flex(
    const uint8_t *uyvy_src,
    uint32_t       src_h,
    uint32_t       uyvy_stride,
    uint8_t       *luma_160x90,
    uint8_t       *hi_160x90,
    uint8_t        thresh,
    uint8_t        gain_q4)
{
    if (src_h == LH_SRC_H) {
        lh_extract_highlights(uyvy_src, uyvy_stride, luma_160x90, hi_160x90, thresh, gain_q4);
        return;
    }
    if (src_h < 2u) {
        return;
    }
    for (uint32_t hy = 0u; hy < LH_HALF_H; ++hy) {
        uint32_t sy0 = (hy * src_h) / LH_HALF_H;
        uint32_t sy1 = (sy0 + 1u < src_h) ? (sy0 + 1u) : (src_h - 1u);
        lh_extract_rowpair(
            uyvy_src + sy0 * uyvy_stride,
            uyvy_src + sy1 * uyvy_stride,
            luma_160x90 + hy * LH_HALF_W,
            hi_160x90   + hy * LH_HALF_W,
            thresh, gain_q4);
    }
}

/* Single horizontal + vertical O(1)/px sliding-window box blur pass (radius r) */
static void lh_box_blur_pass(uint8_t *buf, uint8_t *tmp, uint32_t r) {
    uint32_t diam = 2u * r + 1u;
    /* Reciprocal in Q16: round(65536 / diam) for fast divisionless normalization */
    uint32_t inv_q16 = (65536u + (diam >> 1)) / diam;

    /* Horizontal pass: buf -> tmp */
    for (uint32_t y = 0u; y < LH_HALF_H; ++y) {
        const uint8_t *src = buf + y * LH_HALF_W;
        uint8_t       *dst = tmp + y * LH_HALF_W;
        uint32_t acc = (uint32_t)src[0] * (r + 1u);
        for (uint32_t k = 1u; k <= r; ++k) {
            acc += (uint32_t)src[k < LH_HALF_W ? k : (LH_HALF_W - 1u)];
        }
        for (uint32_t x = 0u; x < LH_HALF_W; ++x) {
            uint32_t v = (acc * inv_q16 + 32768u) >> 16;
            if (v > 255u) v = 255u;
            dst[x] = (uint8_t)v;
            uint32_t x_out = (x >= r) ? (x - r) : 0u;
            uint32_t x_in  = (x + r + 1u < LH_HALF_W) ? (x + r + 1u) : (LH_HALF_W - 1u);
            acc = acc + (uint32_t)src[x_in] - (uint32_t)src[x_out];
        }
    }

    /* Vertical pass: tmp -> buf (process 16 columns at a time with NEON on AArch64!) */
#if LH_USE_NEON
    uint32_t col = 0u;
    for (; col + 16u <= LH_HALF_W; col += 16u) {
        /* Maintain 16-lane u16 sliding column sums */
        uint8x16_t top = vld1q_u8(tmp + col);
        uint16x8_t acc_lo = vmulq_n_u16(vmovl_u8(vget_low_u8(top)), (uint16_t)(r + 1u));
        uint16x8_t acc_hi = vmulq_n_u16(vmovl_u8(vget_high_u8(top)), (uint16_t)(r + 1u));
        for (uint32_t k = 1u; k <= r; ++k) {
            uint32_t rk = (k < LH_HALF_H) ? k : (LH_HALF_H - 1u);
            uint8x16_t p = vld1q_u8(tmp + rk * LH_HALF_W + col);
            acc_lo = vaddw_u8(acc_lo, vget_low_u8(p));
            acc_hi = vaddw_u8(acc_hi, vget_high_u8(p));
        }

        uint16_t v_inv = (uint16_t)inv_q16;
        for (uint32_t y = 0u; y < LH_HALF_H; ++y) {
            /* Compute (acc * inv_q16 + 32768) >> 16 via 32-bit widening multiply-add */
            uint32x4_t l0 = vmull_n_u16(vget_low_u16(acc_lo), v_inv);
            uint32x4_t l1 = vmull_n_u16(vget_high_u16(acc_lo), v_inv);
            uint32x4_t h0 = vmull_n_u16(vget_low_u16(acc_hi), v_inv);
            uint32x4_t h1 = vmull_n_u16(vget_high_u16(acc_hi), v_inv);

            uint16x8_t qlo = vcombine_u16(vrshrn_n_u32(l0, 16), vrshrn_n_u32(l1, 16));
            uint16x8_t qhi = vcombine_u16(vrshrn_n_u32(h0, 16), vrshrn_n_u32(h1, 16));
            uint8x16_t out = vcombine_u8(vqmovn_u16(qlo), vqmovn_u16(qhi));
            vst1q_u8(buf + y * LH_HALF_W + col, out);

            uint32_t y_out = (y >= r) ? (y - r) : 0u;
            uint32_t y_in  = (y + r + 1u < LH_HALF_H) ? (y + r + 1u) : (LH_HALF_H - 1u);
            uint8x16_t p_in  = vld1q_u8(tmp + y_in  * LH_HALF_W + col);
            uint8x16_t p_out = vld1q_u8(tmp + y_out * LH_HALF_W + col);
            acc_lo = vsubw_u8(vaddw_u8(acc_lo, vget_low_u8(p_in)),  vget_low_u8(p_out));
            acc_hi = vsubw_u8(vaddw_u8(acc_hi, vget_high_u8(p_in)), vget_high_u8(p_out));
        }
    }
#else
    for (uint32_t x = 0u; x < LH_HALF_W; ++x) {
        uint32_t acc = (uint32_t)tmp[x] * (r + 1u);
        for (uint32_t k = 1u; k <= r; ++k) {
            uint32_t rk = (k < LH_HALF_H) ? k : (LH_HALF_H - 1u);
            acc += (uint32_t)tmp[rk * LH_HALF_W + x];
        }
        for (uint32_t y = 0u; y < LH_HALF_H; ++y) {
            uint32_t v = (acc * inv_q16 + 32768u) >> 16;
            if (v > 255u) v = 255u;
            buf[y * LH_HALF_W + x] = (uint8_t)v;
            uint32_t y_out = (y >= r) ? (y - r) : 0u;
            uint32_t y_in  = (y + r + 1u < LH_HALF_H) ? (y + r + 1u) : (LH_HALF_H - 1u);
            acc = acc + (uint32_t)tmp[y_in * LH_HALF_W + x] - (uint32_t)tmp[y_out * LH_HALF_W + x];
        }
    }
#endif
}

void lh_box_blur_sep_2pass(uint8_t *buf_160x90, uint8_t *tmp_160x90, uint32_t radius) {
    if (radius == 0u) return;
    if (radius > 24u) radius = 24u;
    /* 2-pass iterated box blur -> smooth triangular/quadratic near-Gaussian PSF */
    lh_box_blur_pass(buf_160x90, tmp_160x90, radius);
    lh_box_blur_pass(buf_160x90, tmp_160x90, radius);
}

/* Vectorized row composite: dst_hud OVER src_fx for `width` RGBA4444 pixels */
void lh_composite_row_rgba4444_n(uint16_t *dst_row, const uint16_t *src_row, uint32_t width) {
    uint32_t x = 0u;
#if LH_USE_NEON
    const uint16x8_t v_mask_a = vdupq_n_u16(0x000Fu);
    const uint16x8_t v_zero   = vdupq_n_u16(0x0000u);
    const uint16x8_t v_opaque = vdupq_n_u16(0x000Fu);

    for (; x + 8u <= width; x += 8u) {
        uint16x8_t v_src = vld1q_u16(src_row + x);
        uint16x8_t v_sa  = vandq_u16(v_src, v_mask_a);
        /* Skip all uncached OffBitmap reads/writes when all 8 fx pixels are transparent! */
        if (vmaxvq_u16(v_sa) == 0u) {
            continue;
        }

        uint16x8_t v_dst = vld1q_u16(dst_row + x);
        uint16x8_t v_da  = vandq_u16(v_dst, v_mask_a);

        /* Fast-path check: any pixel where 0 < da < 15 AND sa != 0 needs exact AA Porter-Duff */
        uint16x8_t is_da_zero   = vceqq_u16(v_da, v_zero);
        uint16x8_t is_da_opaque = vceqq_u16(v_da, v_opaque);
        uint16x8_t is_sa_zero   = vceqq_u16(v_sa, v_zero);
        uint16x8_t is_fast      = vorrq_u16(vorrq_u16(is_da_zero, is_da_opaque), is_sa_zero);

        /* Check if all 8 lanes are fast-path (true for >99% of pixels on camera HUD) */
        if (vminvq_u16(is_fast) == 0xFFFFu) {
            /* Where da == 0 and sa != 0 -> take src_fx; everywhere else -> keep dst_hud untouched! */
            uint16x8_t take_src = vbicq_u16(is_da_zero, is_sa_zero);
            uint16x8_t out = vbslq_u16(take_src, v_src, v_dst);
            vst1q_u16(dst_row + x, out);
        } else {
            for (uint32_t k = 0u; k < 8u; ++k) {
                dst_row[x + k] = lh_composite_under_hud_rgba4444(dst_row[x + k], src_row[x + k]);
            }
        }
    }
#endif
    for (; x < width; ++x) {
        dst_row[x] = lh_composite_under_hud_rgba4444(dst_row[x], src_row[x]);
    }
}

void lh_render_surface_ex(
    lh_state_t        *st,
    const lh_config_t *cfg,
    const uint8_t     *uyvy_src,
    uint32_t           src_h,
    uint32_t           uyvy_stride,
    uint16_t          *out_640x480,
    uint32_t           out_y0,
    uint32_t           out_h,
    uint32_t           frame_idx,
    uint32_t           overwrite_dst)
{
    if (!st || !cfg || !uyvy_src || !out_640x480 || out_h == 0u || out_y0 + out_h > LH_OUT_H) {
        return;
    }
    if (!cfg->halation_enable && !cfg->grain_enable) {
        return; /* OFF: leave overlay 100% bit-for-bit untouched */
    }

    /* Stage A1: Always downsample luma (needed for both halation core attenuation & grain midtone bell) */
    lh_extract_highlights_flex(
        uyvy_src, src_h, uyvy_stride,
        st->scratch.work.luma_160x90, st->scratch.work.hi_160x90,
        cfg->hi_thresh, cfg->hi_gain_q4);

    /* Stage A2: 2-pass wide-radius separable optical scatter blur */
    if (cfg->halation_enable) {
        lh_box_blur_sep_2pass(st->scratch.work.hi_160x90, st->scratch.work.tmp_160x90, cfg->blur_radius);
    }

    /* Deterministic 24 fps cadence grain tile offset (Knuth golden-ratio Weyl sequence) */
    uint32_t gx_off = ((frame_idx * 47u) + 19u) & LH_GRAIN_MASK;
    uint32_t gy_off = ((frame_idx * 83u) + 53u) & LH_GRAIN_MASK;
    uint32_t bayer_phase = (frame_idx * 5u) & 3u;

    /* Stage B + C: Per-row bilinear halation upsample + Bayer grain synthesis + NEON HUD-safe composite */
    for (uint32_t vy = 0u; vy < out_h; ++vy) {
        uint32_t oy = out_y0 + vy;
        uint32_t by4 = (vy & 3u) << 2;

        /* Map vy in [0..out_h-1] -> hy in [0..89] with Q2 fractional weights:
         * For standard 16:9 (out_h == 360), reduces identically to hy0 = vy >> 2, fy = vy & 3! */
        uint32_t hy0, fy;
        if (out_h == LH_ACTIVE_H) {
            hy0 = vy >> 2;
            fy  = vy & 3u;
        } else {
            uint32_t vq2 = (vy * (LH_HALF_H * 4u)) / out_h;
            hy0 = vq2 >> 2;
            fy  = vq2 & 3u;
            if (hy0 >= LH_HALF_H) {
                hy0 = LH_HALF_H - 1u;
                fy  = 0u;
            }
        }
        uint32_t hy1 = (hy0 + 1u < LH_HALF_H) ? (hy0 + 1u) : (LH_HALF_H - 1u);
        uint32_t wy0 = 4u - fy;
        uint32_t wy1 = fy;

        const uint8_t *luma_r0 = st->scratch.work.luma_160x90 + hy0 * LH_HALF_W;
        const uint8_t *luma_r1 = st->scratch.work.luma_160x90 + hy1 * LH_HALF_W;
        const uint8_t *halo_r0 = st->scratch.work.hi_160x90   + hy0 * LH_HALF_W;
        const uint8_t *halo_r1 = st->scratch.work.hi_160x90   + hy1 * LH_HALF_W;

        const int8_t *grain_row = st->grain_tile + (((vy + gy_off) & LH_GRAIN_MASK) * LH_GRAIN_SIZE);
        uint16_t     *fx_row    = overwrite_dst ? (out_640x480 + oy * LH_OUT_W) : st->row_fx;

        for (uint32_t vx = 0u; vx < LH_OUT_W; ++vx) {
            uint32_t hx0 = vx >> 2;
            uint32_t fx  = vx & 3u;
            uint32_t hx1 = (hx0 + 1u < LH_HALF_W) ? (hx0 + 1u) : (LH_HALF_W - 1u);
            uint32_t wx0 = 4u - fx;
            uint32_t wx1 = fx;

            /* Bilinear luma at (vx, vy) */
            uint32_t y_bilin =
                ((uint32_t)luma_r0[hx0] * wx0 * wy0 +
                 (uint32_t)luma_r0[hx1] * wx1 * wy0 +
                 (uint32_t)luma_r1[hx0] * wx0 * wy1 +
                 (uint32_t)luma_r1[hx1] * wx1 * wy1 + 8u) >> 4;

            uint32_t bayer = (uint32_t)k_bayer4x4[by4 | (vx & 3u)];
            uint32_t bayer_grain = (uint32_t)k_bayer4x4[by4 | ((vx + bayer_phase) & 3u)];

            /* --- Halation pixel contribution (crimson-amber, core-attenuated) --- */
            uint32_t h_a4 = 0u;
            if (cfg->halation_enable) {
                uint32_t h_bilin =
                    ((uint32_t)halo_r0[hx0] * wx0 * wy0 +
                     (uint32_t)halo_r0[hx1] * wx1 * wy0 +
                     (uint32_t)halo_r1[hx0] * wx0 * wy1 +
                     (uint32_t)halo_r1[hx1] * wx1 * wy1 + 8u) >> 4;

                if (h_bilin > 0u) {
                    /* Core attenuation: keep clipped white bulb cores crisp while bleeding halo into darks */
                    uint32_t core_keep = 255u;
                    if (y_bilin > cfg->core_atten_lo) {
                        uint32_t span = 255u - cfg->core_atten_lo;
                        uint32_t over = y_bilin - cfg->core_atten_lo;
                        if (span > 0u) {
                            uint32_t drop = (over * 224u) / span; /* leave at most ~12% tint on clipped white */
                            core_keep = (drop < 255u) ? (255u - drop) : 0u;
                        }
                    }
                    /* Apply Q6 HDR scatter gain (recovers clipped highlight flux for 24-40 px optical bloom) */
                    uint32_t h_eff = (h_bilin * (uint32_t)cfg->halo_strength) >> 6;
                    if (h_eff > 255u) h_eff = 255u;
                    h_eff = (h_eff * core_keep) >> 8;
                    /* 4x4 Bayer-dithered conversion from [0..255] -> 4-bit alpha [0..13] */
                    uint32_t h_q = (h_eff * 13u + bayer * 16u) >> 8;
                    if (h_q > 13u) h_q = 13u;
                    h_a4 = h_q;
                }
            }

            /* --- 35mm Band-Pass Film Grain contribution (midtone bell + sparse Bayer duty cycle) --- */
            uint32_t g_a4 = 0u;
            uint32_t g_c4 = 0u;
            if (cfg->grain_enable) {
                uint32_t mw = lh_midtone_weight(y_bilin);
                if (mw > 0u) {
                    int32_t g_val = (int32_t)grain_row[(vx + gx_off) & LH_GRAIN_MASK];
                    uint32_t mag  = (uint32_t)(g_val < 0 ? -g_val : g_val);
                    /* Effective grain intensity in [0..255] */
                    uint32_t g_eff = (mag * (uint32_t)cfg->grain_strength) >> 7;
                    g_eff = (g_eff * mw) >> 8;
                    /* Sparse Bayer duty cycling overcomes RGBA4444's 1/15 alpha floor */
                    uint32_t duty = (g_eff * (uint32_t)cfg->grain_duty_max) >> 7;
                    if (duty > bayer_grain) {
                        /* Highlight clump -> warm paper white (15,15,14); shadow clump -> neutral black (0,0,0) */
                        g_c4 = (g_val >= 0) ? 15u : 0u;
                        g_a4 = (duty > (bayer_grain + 12u)) ? 2u : 1u;
                    }
                }
            }

            /* --- Combine Halation + Grain into single RGBA4444 fx pixel --- */
            if (h_a4 == 0u && g_a4 == 0u) {
                fx_row[vx] = 0u;
            } else if (g_a4 == 0u) {
                fx_row[vx] = lh_pack_rgba4444(cfg->halo_r4, cfg->halo_g4, cfg->halo_b4, h_a4);
            } else if (h_a4 == 0u) {
                uint32_t b4 = (g_c4 > 0u) ? 14u : 0u;
                fx_row[vx] = lh_pack_rgba4444(g_c4, g_c4, b4, g_a4);
            } else {
                /* Blend grain lightly over halation using exact straight-alpha Porter-Duff */
                uint16_t p_halo  = lh_pack_rgba4444(cfg->halo_r4, cfg->halo_g4, cfg->halo_b4, h_a4);
                uint32_t b4      = (g_c4 > 0u) ? 14u : 0u;
                uint16_t p_grain = lh_pack_rgba4444(g_c4, g_c4, b4, g_a4);
                fx_row[vx] = lh_composite_under_hud_rgba4444(p_grain, p_halo);
            }
        }

        if (!overwrite_dst) {
            /* Composite fx_row UNDER existing HUD pixels on overlay row oy */
            lh_composite_row_rgba4444_n(out_640x480 + oy * LH_OUT_W, fx_row, LH_OUT_W);
        }
    }
}

void lh_render_frame(
    lh_state_t        *st,
    const lh_config_t *cfg,
    const uint8_t     *uyvy_320x180,
    uint32_t           uyvy_stride,
    uint16_t          *overlay_640x480,
    uint32_t           frame_idx)
{
    lh_render_surface_ex(
        st, cfg, uyvy_320x180, LH_SRC_H, uyvy_stride,
        overlay_640x480, LH_ACTIVE_Y0, LH_ACTIVE_H, frame_idx, 0u);
}

void lh_blit_surface_under_hud(
    void           *dst_virt,
    uint32_t        bmp_w,
    uint32_t        bmp_h,
    uint32_t        rowpx,
    uint32_t        fmt,
    const uint16_t *fx_640x480,
    uint32_t        active_y0,
    uint32_t        active_h)
{
    if (!dst_virt || !fx_640x480 || bmp_w == 0u || bmp_h == 0u || rowpx < bmp_w || active_h == 0u) {
        return;
    }
    if (active_y0 >= LH_OUT_H) return;
    if (active_y0 + active_h > LH_OUT_H) active_h = LH_OUT_H - active_y0;

    if (fmt == 1u) {
        uint16_t *dst16 = (uint16_t *)dst_virt;
        if (bmp_w == LH_OUT_W && bmp_h == LH_OUT_H) {
            for (uint32_t vy = 0u; vy < active_h; ++vy) {
                uint32_t oy = active_y0 + vy;
                lh_composite_row_rgba4444_n(
                    dst16 + oy * rowpx,
                    fx_640x480 + oy * LH_OUT_W,
                    LH_OUT_W);
            }
            return;
        }
        /* Scaled fallback for non-640x480 OffBitmap (e.g. HDMI / EVF Hi-Res) */
        uint32_t dy0 = (active_y0 * bmp_h) / LH_OUT_H;
        uint32_t dy1 = ((active_y0 + active_h) * bmp_h) / LH_OUT_H;
        if (dy1 > bmp_h) dy1 = bmp_h;
        for (uint32_t dy = dy0; dy < dy1; ++dy) {
            uint32_t sy = (dy * LH_OUT_H) / bmp_h;
            if (sy >= LH_OUT_H) sy = LH_OUT_H - 1u;
            const uint16_t *srow = fx_640x480 + sy * LH_OUT_W;
            uint16_t *drow = dst16 + dy * rowpx;
            for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                uint32_t sx = (dx * LH_OUT_W) / bmp_w;
                uint16_t sp = srow[sx];
                if ((sp & 0xFu) != 0u) {
                    drow[dx] = lh_composite_under_hud_rgba4444(drow[dx], sp);
                }
            }
        }
    } else if (fmt == 2u) {
        uint32_t *dst32 = (uint32_t *)dst_virt;
        uint32_t dy0 = (bmp_h == LH_OUT_H) ? active_y0 : ((active_y0 * bmp_h) / LH_OUT_H);
        uint32_t dy1 = (bmp_h == LH_OUT_H) ? (active_y0 + active_h) : (((active_y0 + active_h) * bmp_h) / LH_OUT_H);
        if (dy1 > bmp_h) dy1 = bmp_h;
        for (uint32_t dy = dy0; dy < dy1; ++dy) {
            uint32_t sy = (bmp_h == LH_OUT_H) ? dy : ((dy * LH_OUT_H) / bmp_h);
            if (sy >= LH_OUT_H) sy = LH_OUT_H - 1u;
            const uint16_t *srow = fx_640x480 + sy * LH_OUT_W;
            uint32_t *drow = dst32 + dy * rowpx;
            for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                uint32_t sx = (bmp_w == LH_OUT_W) ? dx : ((dx * LH_OUT_W) / bmp_w);
                uint16_t sp = srow[sx];
                if ((sp & 0xFu) != 0u) {
                    drow[dx] = lh_composite_under_hud_abgr8888_from_rgba4444(drow[dx], sp);
                }
            }
        }
    }
}
