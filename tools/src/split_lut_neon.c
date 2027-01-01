/*
 * split_lut_neon.c — Dedicated Cortex-A53 Integer NEON + Bit-Exact Scalar Kernel for
 *                    Wave 49E Live Split-Screen 50/50 LUT / Film Look Compare (`split_lut_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Compiled as its own TU (0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith, 0 R_AARCH64_ABS64, -fno-builtin -ffreestanding)
 * while `split_lut_block.c` remains strictly `-mgeneral-regs-only` (0 FP/SIMD registers)!
 *
 * Implements:
 *   1. Sony 8-bank interleaved 20^3 IPSX Q13 -> flat 20x20x20 RGB8 cube unpacker + fallback S-709 & Kodak 2383 cubes
 *   2. Vectorized ARM64 NEON BT.709 UYVY -> RGB8 row conversion (`vld4_u8`, `vrshrq_n_s16`, `vqmovun_s16`)
 *   3. Vectorized ARM64 NEON 3-channel simultaneous 20^3 trilinear lookup (`vmla_u16`, `vrshr_n_u16`)
 *   4. Vectorized ARM64 NEON 8-pixel Porter-Duff HUD-underlay compositor (`dst_hud OVER src_split`)
 *   5. Razor-sharp 2 px gold/cyan wipe divider + native end ticks & frameless `ORIG | LUT` labels
 *      anchored directly on the divider line (strictly y in [42..431], 0 px on y >= 432!)
 */
#include "split_lut_core.h"

#if defined(__ARM_NEON) && !defined(SPLIT_FORCE_SCALAR)
#include <arm_neon.h>
#define SPLIT_USE_NEON 1
#else
#define SPLIT_USE_NEON 0
#endif

/* Exact Ver. 2.01 Sony IPSX 20-point S-Log3 lattice knots in Q8 of 8-bit [0..255]:
 * round(IPSX_KNOTS_Q28[i] * 255 * 256 / 2^28) spanning 23.68 .. 221.59 in 8-bit! */
static const u16 SPLIT_SLOG3_KNOTS_Q8[SPLIT_CUBE_DIM] = {
     6062u,  8729u, 11395u, 14062u, 16729u,
    19395u, 22062u, 24729u, 27395u, 30062u,
    32729u, 35395u, 38062u, 40729u, 43395u,
    46062u, 48729u, 51395u, 54062u, 56728u,
};

/* Pure-integer S-709 S-Log3 -> Rec.709 20-knot luma tone curve (8-bit [0..255], monotonic!) */
static const u8 SPLIT_S709_TONE[SPLIT_CUBE_DIM] = {
      0u,   4u,  12u,  24u,  41u,
     63u,  89u, 116u, 142u, 165u,
    185u, 202u, 216u, 227u, 236u,
    243u, 248u, 251u, 254u, 255u,
};

/* Pure-integer Kodak 2383 Cinema Print 20-knot contrast curve for standard Rec.709 footage */
static const u8 SPLIT_K2383_TONE[SPLIT_CUBE_DIM] = {
      3u,   8u,  15u,  25u,  39u,
     57u,  79u, 104u, 130u, 155u,
    177u, 196u, 212u, 224u, 234u,
    241u, 246u, 250u, 253u, 255u,
};

static inline int split_clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return v;
}

/* Exact floor((x + 64) / 128), bit-identical to ARM64 NEON vrshrq_n_s16(x, 7)! */
static inline int split_rshr7(int x) {
    int s = x + 64;
    return (s >= 0) ? (s >> 7) : -((127 - s) >> 7);
}

void split_build_knot_tables(u8 knot_idx[256], u16 knot_frac[256], u32 is_slog3_domain) {
    u16 knots[SPLIT_CUBE_DIM];
    if (is_slog3_domain) {
        for (u32 i = 0u; i < SPLIT_CUBE_DIM; i++) knots[i] = SPLIT_SLOG3_KNOTS_Q8[i];
    } else {
        for (u32 i = 0u; i < SPLIT_CUBE_DIM; i++) {
            knots[i] = (u16)((i * 255u * 256u + 9u) / 19u);
        }
    }
    for (u32 v = 0u; v < 256u; v++) {
        u32 vq8 = v << 8u;
        if (vq8 <= (u32)knots[0]) {
            knot_idx[v]  = 0u;
            knot_frac[v] = 0u;
        } else if (vq8 >= (u32)knots[SPLIT_CUBE_DIM - 1u]) {
            knot_idx[v]  = (u8)(SPLIT_CUBE_DIM - 2u);
            knot_frac[v] = 256u;
        } else {
            u32 seg = 0u;
            for (u32 i = 0u; i < SPLIT_CUBE_DIM - 1u; i++) {
                if (vq8 >= (u32)knots[i] && vq8 < (u32)knots[i + 1u]) {
                    seg = i;
                    break;
                }
            }
            u32 span = (u32)knots[seg + 1u] - (u32)knots[seg];
            u32 f = (span > 0u) ? (((vq8 - (u32)knots[seg]) * 256u + (span >> 1u)) / span) : 0u;
            if (f > 256u) f = 256u;
            knot_idx[v]  = (u8)seg;
            knot_frac[v] = (u16)f;
        }
    }
}

void split_unpack_ipsx_20x20x20(const u8 *ipsx_sram, u8 cube_rgb[SPLIT_CUBE_BYTES]) {
    if (!ipsx_sram || !cube_rgb) return;
    for (u32 ir = 0u; ir < SPLIT_CUBE_DIM; ir++) {
        u32 rb = (ir & 1u) << 2u;
        u32 re = (ir >> 1u) * 100u;
        for (u32 ig = 0u; ig < SPLIT_CUBE_DIM; ig++) {
            u32 rgb = rb | ((ig & 1u) << 1u);
            u32 rge = re + (ig >> 1u) * 10u;
            u32 base_dst = (ir * 400u + ig * 20u) * 4u;
            for (u32 ib = 0u; ib < SPLIT_CUBE_DIM; ib++) {
                u32 bank = rgb | (ib & 1u);
                u32 elem = rge + (ib >> 1u);
                u32 off  = bank * 2000u + elem * 2u;
                u32 qr = (u32)split_rd16(ipsx_sram + 0u     + off);
                u32 qg = (u32)split_rd16(ipsx_sram + 16000u + off);
                u32 qb = (u32)split_rd16(ipsx_sram + 32000u + off);
                if (qr > 8192u) qr = 8192u;
                if (qg > 8192u) qg = 8192u;
                if (qb > 8192u) qb = 8192u;
                u32 r8 = (qr * 255u + 4096u) >> 13u;
                u32 g8 = (qg * 255u + 4096u) >> 13u;
                u32 b8 = (qb * 255u + 4096u) >> 13u;
                if (r8 > 255u) r8 = 255u;
                if (g8 > 255u) g8 = 255u;
                if (b8 > 255u) b8 = 255u;
                u32 di = base_dst + ib * 4u;
                cube_rgb[di + 0u] = (u8)r8;
                cube_rgb[di + 1u] = (u8)g8;
                cube_rgb[di + 2u] = (u8)b8;
                cube_rgb[di + 3u] = 0u;
            }
        }
    }
}

void split_build_fallback_cube(u8 cube_rgb[SPLIT_CUBE_BYTES], u32 is_slog3) {
    if (!cube_rgb) return;
    for (u32 ir = 0u; ir < SPLIT_CUBE_DIM; ir++) {
        int tr = is_slog3 ? (int)SPLIT_S709_TONE[ir] : (int)SPLIT_K2383_TONE[ir];
        for (u32 ig = 0u; ig < SPLIT_CUBE_DIM; ig++) {
            int tg = is_slog3 ? (int)SPLIT_S709_TONE[ig] : (int)SPLIT_K2383_TONE[ig];
            u32 base_dst = (ir * 400u + ig * 20u) * 4u;
            for (u32 ib = 0u; ib < SPLIT_CUBE_DIM; ib++) {
                int tb = is_slog3 ? (int)SPLIT_S709_TONE[ib] : (int)SPLIT_K2383_TONE[ib];
                /* Luma in 0..255 (BT.709 integer weights: 54/256 R + 183/256 G + 19/256 B) */
                int lum = (54 * tr + 183 * tg + 19 * tb + 128) >> 8;
                int sat_q8 = is_slog3 ? 312 : 288; /* 1.22x for S-Log3->S-709, 1.125x for 2383 print */
                int r = lum + (((tr - lum) * sat_q8 + 128) >> 8);
                int g = lum + (((tg - lum) * sat_q8 + 128) >> 8);
                int b = lum + (((tb - lum) * sat_q8 + 128) >> 8);
                if (!is_slog3) {
                    /* Kodak 2383 split-tone signature: subtle teal-cool shadows, warm golden highlights */
                    int hi_w = (lum > 112) ? ((lum - 112) * 256 / 143) : 0;
                    int lo_w = (lum < 120) ? ((120 - lum) * 256 / 120) : 0;
                    r += ((10 * hi_w - 8 * lo_w) >> 8);
                    g += (( 2 * hi_w + 2 * lo_w) >> 8);
                    b += ((-11 * hi_w + 10 * lo_w) >> 8);
                }
                u32 di = base_dst + ib * 4u;
                cube_rgb[di + 0u] = (u8)split_clamp_u8(r);
                cube_rgb[di + 1u] = (u8)split_clamp_u8(g);
                cube_rgb[di + 2u] = (u8)split_clamp_u8(b);
                cube_rgb[di + 3u] = 0u;
            }
        }
    }
}

u32 split_hash_ipsx_quick(const u8 *ipsx_sram) {
    if (!ipsx_sram) return 0u;
    u32 h = 2166136261u;
    for (u32 off = 0u; off < SPLIT_IPSX_SRAM_BYTES; off += 384u) {
        u32 w = split_rd32(ipsx_sram + off);
        h ^= w;
        h *= 16777619u;
    }
    return h ? h : 1u;
}

void split_uyvy_row_to_rgb8(const u8 *uyvy, u32 width_px, u8 *rgb_out) {
    u32 x = 0u;
#if SPLIT_USE_NEON
    const int16x8_t c128 = vdupq_n_s16(128);
    const int16x8_t c202 = vdupq_n_s16(202);
    const int16x8_t c24  = vdupq_n_s16(24);
    const int16x8_t c60  = vdupq_n_s16(60);
    const int16x8_t c238 = vdupq_n_s16(238);

    for (; x + 16u <= width_px; x += 16u) {
        /* Deinterleave 8 UYVY macropixels (32 B) -> U[8], Y0[8], V[8], Y1[8] */
        uint8x8x4_t p = vld4_u8(uyvy + x * 2u);
        int16x8_t du = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(p.val[0])), c128);
        int16x8_t dv = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(p.val[2])), c128);
        int16x8_t y0 = vreinterpretq_s16_u16(vmovl_u8(p.val[1]));
        int16x8_t y1 = vreinterpretq_s16_u16(vmovl_u8(p.val[3]));

        int16x8_t dr = vrshrq_n_s16(vmulq_s16(c202, dv), 7);
        int16x8_t dg = vrshrq_n_s16(vaddq_s16(vmulq_s16(c24, du), vmulq_s16(c60, dv)), 7);
        int16x8_t db = vrshrq_n_s16(vmulq_s16(c238, du), 7);

        uint8x8_t r0 = vqmovun_s16(vaddq_s16(y0, dr));
        uint8x8_t g0 = vqmovun_s16(vsubq_s16(y0, dg));
        uint8x8_t b0 = vqmovun_s16(vaddq_s16(y0, db));

        uint8x8_t r1 = vqmovun_s16(vaddq_s16(y1, dr));
        uint8x8_t g1 = vqmovun_s16(vsubq_s16(y1, dg));
        uint8x8_t b1 = vqmovun_s16(vaddq_s16(y1, db));

        uint8x8x2_t rz = vzip_u8(r0, r1);
        uint8x8x2_t gz = vzip_u8(g0, g1);
        uint8x8x2_t bz = vzip_u8(b0, b1);

        uint8x8x3_t lo3 = { { rz.val[0], gz.val[0], bz.val[0] } };
        uint8x8x3_t hi3 = { { rz.val[1], gz.val[1], bz.val[1] } };
        vst3_u8(rgb_out + x * 3u,        lo3);
        vst3_u8(rgb_out + (x + 8u) * 3u, hi3);
    }
#endif
    for (; x + 2u <= width_px; x += 2u) {
        int u  = (int)uyvy[x * 2u + 0u] - 128;
        int y0 = (int)uyvy[x * 2u + 1u];
        int v  = (int)uyvy[x * 2u + 2u] - 128;
        int y1 = (int)uyvy[x * 2u + 3u];
        int dr = split_rshr7(202 * v);
        int dg = split_rshr7(24 * u + 60 * v);
        int db = split_rshr7(238 * u);
        rgb_out[(x + 0u) * 3u + 0u] = (u8)split_clamp_u8(y0 + dr);
        rgb_out[(x + 0u) * 3u + 1u] = (u8)split_clamp_u8(y0 - dg);
        rgb_out[(x + 0u) * 3u + 2u] = (u8)split_clamp_u8(y0 + db);
        rgb_out[(x + 1u) * 3u + 0u] = (u8)split_clamp_u8(y1 + dr);
        rgb_out[(x + 1u) * 3u + 1u] = (u8)split_clamp_u8(y1 - dg);
        rgb_out[(x + 1u) * 3u + 2u] = (u8)split_clamp_u8(y1 + db);
    }
}

#if SPLIT_USE_NEON
static inline uint16x4_t split_load_cube_u16x4(const u8 *p) {
    /* Load 4 bytes [R,G,B,0] into low 32 bits and widen to u16x4 (safe 8-byte guard: cube has 4-byte tail or use 32-bit lane load) */
    u32 v = (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u);
    uint8x8_t b8 = vreinterpret_u8_u32(vdup_n_u32(v));
    return vget_low_u16(vmovl_u8(b8));
}

/* Exact unsigned Q8 lerp across [R,G,B,0]: max intermediate = 255 * 256 = 65280, +128 = 65408 <= 65535 (0 overflow!) */
static inline uint16x4_t split_lerp_u16x4(uint16x4_t a, uint16x4_t b, u16 f) {
    uint16x4_t w0 = vdup_n_u16((u16)(256u - f));
    uint16x4_t w1 = vdup_n_u16(f);
    return vrshr_n_u16(vmla_u16(vmul_u16(a, w0), b, w1), 8);
}
#else
static inline u32 split_lerp_scalar(u32 a, u32 b, u32 f) {
    return (a * (256u - f) + b * f + 128u) >> 8u;
}
#endif

void split_trilinear_lookup_px(const u8 cube_rgb[SPLIT_CUBE_BYTES],
                               const u8 knot_idx[256], const u16 knot_frac[256],
                               u8 r, u8 g, u8 b,
                               u8 *out_r, u8 *out_g, u8 *out_b) {
    u32 ir = (u32)knot_idx[r];
    u32 ig = (u32)knot_idx[g];
    u32 ib = (u32)knot_idx[b];
    u16 fr = knot_frac[r];
    u16 fg = knot_frac[g];
    u16 fb = knot_frac[b];

    const u8 *base = cube_rgb + (ir * 400u + ig * 20u + ib) * 4u;
    const u8 *p000 = base;
    const u8 *p001 = base + 4u;
    const u8 *p010 = base + 80u;
    const u8 *p011 = base + 84u;
    const u8 *p100 = base + 1600u;
    const u8 *p101 = base + 1604u;
    const u8 *p110 = base + 1680u;
    const u8 *p111 = base + 1684u;

#if SPLIT_USE_NEON
    uint16x4_t c00 = split_lerp_u16x4(split_load_cube_u16x4(p000), split_load_cube_u16x4(p001), fb);
    uint16x4_t c01 = split_lerp_u16x4(split_load_cube_u16x4(p010), split_load_cube_u16x4(p011), fb);
    uint16x4_t c10 = split_lerp_u16x4(split_load_cube_u16x4(p100), split_load_cube_u16x4(p101), fb);
    uint16x4_t c11 = split_lerp_u16x4(split_load_cube_u16x4(p110), split_load_cube_u16x4(p111), fb);
    uint16x4_t c0  = split_lerp_u16x4(c00, c01, fg);
    uint16x4_t c1  = split_lerp_u16x4(c10, c11, fg);
    uint16x4_t out = split_lerp_u16x4(c0,  c1,  fr);
    *out_r = (u8)vget_lane_u16(out, 0);
    *out_g = (u8)vget_lane_u16(out, 1);
    *out_b = (u8)vget_lane_u16(out, 2);
#else
    for (u32 ch = 0u; ch < 3u; ch++) {
        u32 c00 = split_lerp_scalar(p000[ch], p001[ch], fb);
        u32 c01 = split_lerp_scalar(p010[ch], p011[ch], fb);
        u32 c10 = split_lerp_scalar(p100[ch], p101[ch], fb);
        u32 c11 = split_lerp_scalar(p110[ch], p111[ch], fb);
        u32 c0  = split_lerp_scalar(c00, c01, fg);
        u32 c1  = split_lerp_scalar(c10, c11, fg);
        u8  val = (u8)split_lerp_scalar(c0, c1, fr);
        if (ch == 0u) *out_r = val;
        else if (ch == 1u) *out_g = val;
        else *out_b = val;
    }
#endif
}

static inline u32 split_pack_abgr8888_opaque(u8 r, u8 g, u8 b) {
    return 0xFF000000u | ((u32)b << 16u) | ((u32)g << 8u) | (u32)r;
}

/* 4x4 Ordered Bayer matrix (exact zero-divide /255 quantization: 0 speckle on exact 4-bit endpoints!) */
static const u8 SPLIT_BAYER4[16] = {
     0u,  8u,  2u, 10u,
    12u,  4u, 14u,  6u,
     3u, 11u,  1u,  9u,
    15u,  7u, 13u,  5u,
};

static inline u32 split_bayer_q4(u32 c8, u32 bias) {
    u32 t = c8 * 15u + bias;
    u32 q = (t + 1u + (t >> 8u)) >> 8u;
    return (q > 15u) ? 15u : q;
}

static inline u16 split_bayer_pack_rgba4444(u32 abgr, u32 x, u32 y) {
    if ((abgr >> 24u) == 0u) return 0u;
    u32 bias = (u32)SPLIT_BAYER4[((y & 3u) << 2u) | (x & 3u)] * 16u + 8u;
    u32 r4 = split_bayer_q4((abgr >>  0u) & 0xFFu, bias);
    u32 g4 = split_bayer_q4((abgr >>  8u) & 0xFFu, bias);
    u32 b4 = split_bayer_q4((abgr >> 16u) & 0xFFu, bias);
    return (u16)((r4 << 12u) | (g4 << 8u) | (b4 << 4u) | 0x000Fu);
}

static inline u32 split_avg2_abgr_opaque(u32 a, u32 b) {
    if ((b >> 24u) == 0u) return a;
    u32 r  = (((a >>  0u) & 0xFFu) + ((b >>  0u) & 0xFFu) + 1u) >> 1u;
    u32 g  = (((a >>  8u) & 0xFFu) + ((b >>  8u) & 0xFFu) + 1u) >> 1u;
    u32 bl = (((a >> 16u) & 0xFFu) + ((b >> 16u) & 0xFFu) + 1u) >> 1u;
    return 0xFF000000u | (bl << 16u) | (g << 8u) | r;
}

void split_render_frame_rgba4444(
    const u8 *uyvy_buf, u32 src_h, u32 row_stride,
    const u8 cube_rgb[SPLIT_CUBE_BYTES],
    const u8 knot_idx[256], const u16 knot_frac[256],
    u8 *row_rgb_tmp,
    u32 mode, u32 wipe_pct, u32 hw_disp_lut_on,
    u32 active_y0_480, u32 active_y1_480,
    u32 fb_out[SPLIT_SURF_W * SPLIT_SURF_H])
{
    if (!uyvy_buf || !cube_rgb || !row_rgb_tmp || !fb_out || src_h == 0u || row_stride < SPLIT_SURF_W * 2u) {
        return;
    }

    /* Render full active video viewport [active_y0_480..active_y1_480] (0..479 for 3:2 Open Gate!).
     * Step 2 composites UNDER Sony's HUD (`dst_hud OVER src_lut`) so top/bottom Sony icons stay crisp! */
    u32 y0_480 = (active_y0_480 > 479u) ? 479u : active_y0_480;
    u32 y1_480 = (active_y1_480 > 479u) ? 479u : active_y1_480;
    if (y1_480 < y0_480) { y0_480 = 0u; y1_480 = 479u; }
    u32 hy0 = y0_480 >> 1u;
    u32 hy1 = y1_480 >> 1u;
    if (hy1 >= SPLIT_SURF_H) hy1 = SPLIT_SURF_H - 1u;

    /* Split boundary in half-res coordinates (wipe_pct 10%..90% drives BOTH Vert/Wipe and Horiz!) */
    u32 split_hx = (SPLIT_SURF_W * wipe_pct) / 100u;
    if (split_hx < 16u) split_hx = 16u;
    if (split_hx > SPLIT_SURF_W - 16u) split_hx = SPLIT_SURF_W - 16u;
    u32 hy_span = (hy1 > hy0) ? (hy1 - hy0) : 1u;
    u32 split_hy = hy0 + (hy_span * wipe_pct + 50u) / 100u;
    if (split_hy < hy0 + 6u) split_hy = hy0 + 6u;
    if (split_hy + 6u > hy1) split_hy = (hy1 > 6u) ? (hy1 - 6u) : hy0;

    /* Map source PRC rows uniformly across active full-frame band [y0_480..y1_480] */
    u32 full_y0 = y0_480;
    u32 full_h  = y1_480 - y0_480 + 1u;
    if (full_h < 2u) full_h = 2u;

    for (u32 hy = 0u; hy < SPLIT_SURF_H; hy++) {
        u32 *dst = fb_out + hy * SPLIT_SURF_W;
        if (hy < hy0 || hy > hy1) {
            for (u32 hx = 0u; hx < SPLIT_SURF_W; hx++) dst[hx] = 0u;
            continue;
        }

        int row_is_painted = 1;
        if (mode == SPLIT_MODE_HORIZ_50) {
            /* Top = Original, Bottom = LUT.
             * When HW Display LUT is OFF: Top is native Original (transparent), Bottom is LUT-graded (painted).
             * When HW Display LUT is ON : Top is PRC Original (painted), Bottom is native HW LUT (transparent). */
            int is_bottom = (hy >= split_hy) ? 1 : 0;
            row_is_painted = hw_disp_lut_on ? !is_bottom : is_bottom;
        }
        if (!row_is_painted) {
            for (u32 hx = 0u; hx < SPLIT_SURF_W; hx++) dst[hx] = 0u;
            continue;
        }

        u32 fy = hy * 2u;
        u32 rel_y = (fy >= full_y0) ? (fy - full_y0) : 0u;
        u32 sy = (rel_y * src_h) / full_h;
        if (sy >= src_h) sy = src_h - 1u;

        split_uyvy_row_to_rgb8(uyvy_buf + sy * row_stride, SPLIT_SURF_W, row_rgb_tmp);

        u32 x_start = 0u, x_end = SPLIT_SURF_W;
        if (mode == SPLIT_MODE_VERT_50 || mode == SPLIT_MODE_WIPE_SWEEP) {
            if (hw_disp_lut_on) {
                /* Paint Left [0..split_hx) with ungraded PRC Original; Right [split_hx..320) stays transparent (HW LUT)! */
                x_start = 0u;
                x_end   = split_hx;
            } else {
                /* Left [0..split_hx) stays transparent (native Original); paint Right [split_hx..320) with 20^3 LUT! */
                x_start = split_hx;
                x_end   = SPLIT_SURF_W;
            }
        }

        for (u32 hx = 0u; hx < x_start; hx++) dst[hx] = 0u;
        if (hw_disp_lut_on) {
            for (u32 hx = x_start; hx < x_end; hx++) {
                u32 o = hx * 3u;
                dst[hx] = split_pack_abgr8888_opaque(row_rgb_tmp[o + 0u], row_rgb_tmp[o + 1u], row_rgb_tmp[o + 2u]);
            }
        } else {
            for (u32 hx = x_start; hx < x_end; hx++) {
                u32 o = hx * 3u;
                u8 lr = 0u, lg = 0u, lb = 0u;
                split_trilinear_lookup_px(cube_rgb, knot_idx, knot_frac,
                                          row_rgb_tmp[o + 0u], row_rgb_tmp[o + 1u], row_rgb_tmp[o + 2u],
                                          &lr, &lg, &lb);
                dst[hx] = split_pack_abgr8888_opaque(lr, lg, lb);
            }
        }
        for (u32 hx = x_end; hx < SPLIT_SURF_W; hx++) dst[hx] = 0u;
    }
}

/* =========================================================================
 * Porter-Duff Straight-Alpha HUD-Underlay Compositor (`dst_hud OVER src_lut`)
 * ========================================================================= */

u16 split_composite_under_hud_rgba4444(u16 dst_hud, u16 src_lut) {
    u32 sa = (u32)(src_lut & 0x000Fu);
    if (sa == 0u) return dst_hud;
    u32 da = (u32)(dst_hud & 0x000Fu);
    if (da == 0u) return src_lut;
    if (da == 15u) return dst_hud;

    u32 inv_da = 15u - da;
    u32 s_eff  = sa * inv_da;            /* 0..225 */
    u32 d_eff  = da * 15u;               /* 0..225 */
    u32 out_num = d_eff + s_eff;         /* <= 225 */
    if (out_num == 0u) return 0u;

    u32 dr = (u32)(dst_hud >> 12u) & 0xFu;
    u32 dg = (u32)(dst_hud >>  8u) & 0xFu;
    u32 db = (u32)(dst_hud >>  4u) & 0xFu;
    u32 sr = (u32)(src_lut >> 12u) & 0xFu;
    u32 sg = (u32)(src_lut >>  8u) & 0xFu;
    u32 sb = (u32)(src_lut >>  4u) & 0xFu;

    u32 half = out_num >> 1u;
    u32 or_ = (dr * d_eff + sr * s_eff + half) / out_num;
    u32 og  = (dg * d_eff + sg * s_eff + half) / out_num;
    u32 ob  = (db * d_eff + sb * s_eff + half) / out_num;
    u32 oa  = (out_num + 7u) / 15u;
    if (or_ > 15u) or_ = 15u;
    if (og  > 15u) og  = 15u;
    if (ob  > 15u) ob  = 15u;
    if (oa  > 15u) oa  = 15u;
    return (u16)((or_ << 12u) | (og << 8u) | (ob << 4u) | oa);
}

u32 split_composite_under_hud_abgr8888(u32 dst_hud, u32 src_lut) {
    u32 sa = (src_lut >> 24u) & 0xFFu;
    if (sa == 0u) return dst_hud;
    u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 0u) return src_lut;
    if (da == 255u) return dst_hud;

    u32 inv_da  = 255u - da;
    u32 d_eff   = da * 255u;
    u32 s_eff   = sa * inv_da;
    u32 out_num = d_eff + s_eff;
    if (out_num == 0u) return 0u;

    u32 dr = (dst_hud >>  0u) & 0xFFu;
    u32 dg = (dst_hud >>  8u) & 0xFFu;
    u32 db = (dst_hud >> 16u) & 0xFFu;
    u32 sr = (src_lut >>  0u) & 0xFFu;
    u32 sg = (src_lut >>  8u) & 0xFFu;
    u32 sb = (src_lut >> 16u) & 0xFFu;

    u32 half = out_num >> 1u;
    u32 or_ = (dr * d_eff + sr * s_eff + half) / out_num;
    u32 og  = (dg * d_eff + sg * s_eff + half) / out_num;
    u32 ob  = (db * d_eff + sb * s_eff + half) / out_num;
    u32 oa  = (out_num + 127u) / 255u;
    if (or_ > 255u) or_ = 255u;
    if (og  > 255u) og  = 255u;
    if (ob  > 255u) ob  = 255u;
    if (oa  > 255u) oa  = 255u;
    return (oa << 24u) | (ob << 16u) | (og << 8u) | or_;
}

static inline u32 split_unpack_abgr8888(u16 p16) {
    u32 r = ((u32)(p16 >> 12u) & 0xFu) * 17u;
    u32 g = ((u32)(p16 >>  8u) & 0xFu) * 17u;
    u32 b = ((u32)(p16 >>  4u) & 0xFu) * 17u;
    u32 a = ((u32)(p16 >>  0u) & 0xFu) * 17u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

#if SPLIT_USE_NEON
__attribute__((noinline))
static void split_blit_vec8_rgba4444_under_hud(u16 *drow, u32 dx, uint16x8_t sv) {
    const uint16x8_t amask = vdupq_n_u16(0x000Fu);
    uint16x8_t sa = vandq_u16(sv, amask);
    if (vmaxvq_u16(sa) == 0u) return;

    uint16x8_t dv = vld1q_u16(drow + dx);
    if (vmaxvq_u16(dv) == 0u) {
        uint16x8_t s_nz = vtstq_u16(sv, amask);
        vst1q_u16(drow + dx, vbslq_u16(s_nz, sv, dv));
        return;
    }

    uint16x8_t da = vandq_u16(dv, amask);
    uint16x8_t da_zero = vceqq_u16(da, vdupq_n_u16(0u));
    uint16x8_t da_full = vceqq_u16(da, amask);
    if (vminvq_u16(vorrq_u16(da_zero, da_full)) != 0u) {
        uint16x8_t take_src = vandq_u16(da_zero, vtstq_u16(sv, amask));
        vst1q_u16(drow + dx, vbslq_u16(take_src, sv, dv));
        return;
    }

    u16 sb[8], db[8];
    vst1q_u16(sb, sv);
    vst1q_u16(db, dv);
    for (u32 k = 0u; k < 8u; k++) {
        db[k] = split_composite_under_hud_rgba4444(db[k], sb[k]);
    }
    vst1q_u16(drow + dx, vld1q_u16(db));
}
#endif

/* =========================================================================
 * Crisp 5x7 Bitmap Font + Safe-Zone Divider & `ORIG | LUT` Pill Renderer
 * ========================================================================= */

static void split_plot_under_hud(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                 u32 x, u32 y, u32 safe_y0, u32 safe_y1, u16 c16) {
    if (x >= bmp_w || y >= bmp_h || y < safe_y0 || y > safe_y1) return;
    if (fmt == 1u) {
        u16 *p = (u16 *)dst_virt + y * rowpx + x;
        *p = split_composite_under_hud_rgba4444(*p, c16);
    } else if (fmt == 2u) {
        u32 *p = (u32 *)dst_virt + y * rowpx + x;
        *p = split_composite_under_hud_abgr8888(*p, split_unpack_abgr8888(c16));
    }
}

/* Compact 5x7 glyph rows (top to bottom, 5 LSBs per row) for uppercase ASCII + digits + symbols */
static void split_glyph_5x7(char ch, u8 rows[7]) {
    for (u32 i = 0u; i < 7u; i++) rows[i] = 0u;
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - ('a' - 'A'));
    static const char k_chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ|/%";
    static const u8 k_bits[39][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
        {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
        {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, /* 3 */
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
        {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 9 */
        {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
        {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* B */
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
        {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* D */
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
        {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* G */
        {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* H */
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
        {0x07,0x02,0x02,0x02,0x12,0x12,0x0C}, /* J */
        {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* K */
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
        {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
        {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* N */
        {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
        {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* Q */
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
        {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* T */
        {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* U */
        {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* V */
        {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* W */
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
        {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* Y */
        {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
        {0x04,0x04,0x04,0x04,0x04,0x04,0x04}, /* | */
        {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, /* / */
        {0x19,0x1A,0x02,0x04,0x08,0x0B,0x13}, /* % */
    };
    for (u32 i = 0u; i < 39u; i++) {
        if (k_chars[i] == ch) {
            for (u32 r = 0u; r < 7u; r++) rows[r] = k_bits[i][r];
            return;
        }
    }
}

static void split_draw_str_under_hud(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                     u32 x0, u32 y0, u32 sc, u32 safe_y0, u32 safe_y1,
                                     const char *str, u16 c16) {
    u32 x = x0;
    for (u32 i = 0u; str[i] != '\0' && i < 20u; i++) {
        u8 rows[7];
        split_glyph_5x7(str[i], rows);
        for (u32 r = 0u; r < 7u; r++) {
            u8 bits = rows[r];
            for (u32 c = 0u; c < 5u; c++) {
                if ((bits >> (4u - c)) & 1u) {
                    for (u32 sy = 0u; sy < sc; sy++) {
                        for (u32 sx = 0u; sx < sc; sx++) {
                            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                                 x + c * sc + sx, y0 + r * sc + sy,
                                                 safe_y0, safe_y1, c16);
                        }
                    }
                }
            }
        }
        x += 6u * sc;
    }
}

void split_blit_surface_and_chrome_under_hud(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    const u32 fb[SPLIT_SURF_W * SPLIT_SURF_H],
    u32 mode, u32 wipe_pct, u32 active_y0_480, u32 active_y1_480,
    const char *lut_tag)
{
    if (!dst_virt || !fb || (fmt != 1u && fmt != 2u) ||
        bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w || mode == SPLIT_MODE_OFF) {
        return;
    }

    u32 safe_y0 = 0u, safe_y1 = 0u;
    split_compute_safe_zone(bmp_h, &safe_y0, &safe_y1);

    /* Scale active video viewport into destination OffBitmap coordinates (full 0..bmp_h-1 for 3:2 Open Gate!).
     * Step 2 composites UNDER Sony's HUD (`dst_hud OVER src_lut`) so top/bottom HUD icons stay crisp ON TOP!
     * Divider end-ticks & ORIG/<LUT> labels stay inside safe chrome band [ch_lo..ch_hi] so text never collides with HUD! */
    u32 y0_c  = (active_y0_480 > 479u) ? 479u : active_y0_480;
    u32 y1_c  = (active_y1_480 > 479u) ? 479u : active_y1_480;
    u32 dy_lo = (y0_c * bmp_h) / 480u;
    u32 dy_hi = (((y1_c + 1u) * bmp_h) / 480u);
    dy_hi = (dy_hi > 0u) ? (dy_hi - 1u) : 0u;
    if (dy_hi >= bmp_h) dy_hi = bmp_h - 1u;
    if (dy_lo > dy_hi) return;

    u32 ch_lo = (dy_lo < safe_y0) ? safe_y0 : dy_lo;
    u32 ch_hi = (dy_hi > safe_y1) ? safe_y1 : dy_hi;
    if (ch_lo > ch_hi) { ch_lo = dy_lo; ch_hi = dy_hi; }

    /* Step 1: Blit razor-sharp 2 px wipe divider + tiny native end ticks + frameless drop-shadowed
     * `ORIG` / `<LUT>` ticks anchored directly on the divider line FIRST (0 bulky pill cards!),
     * so Step 2's HUD-underlay video pass naturally leaves both Sony HUD AND our divider crisp ON TOP! */
    u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;
    u32 split_x = (bmp_w * wipe_pct) / 100u;
    if (split_x < 16u * sc) split_x = 16u * sc;
    if (split_x > bmp_w - 16u * sc) split_x = bmp_w - 16u * sc;
    u32 dy_span = (dy_hi > dy_lo) ? (dy_hi - dy_lo) : 1u;
    u32 split_y = dy_lo + (dy_span * wipe_pct + 50u) / 100u;
    if (split_y < ch_lo + 12u * sc) split_y = ch_lo + 12u * sc;
    if (split_y + 12u * sc > ch_hi) split_y = (ch_hi > 12u * sc) ? (ch_hi - 12u * sc) : ch_lo;

    /* Gold core (#F5A623 -> RGBA4444 0xFA2F), Cyan accent for Wipe Sweep (#38BDF8 -> 0x3BFF), Dark edge (0x111E) */
    u16 c_div  = (mode == SPLIT_MODE_WIPE_SWEEP) ? 0x3BFFu : 0xFA2Fu;
    u16 c_edge = 0x111Eu;
    u16 c_wht  = 0xFFFFu;
    u16 c_acc  = c_div;

    char tag_l[8] = "ORIG";
    char tag_r[8];
    if (mode == SPLIT_MODE_WIPE_SWEEP) {
        tag_r[0] = (char)('0' + ((wipe_pct / 10u) % 10u));
        tag_r[1] = (char)('0' + (wipe_pct % 10u));
        tag_r[2] = '%';
        tag_r[3] = '\0';
    } else if (lut_tag && lut_tag[0] != '\0') {
        u32 k = 0u;
        while (k < 5u && lut_tag[k] != '\0') { tag_r[k] = lut_tag[k]; k++; }
        tag_r[k] = '\0';
    } else {
        tag_r[0] = 'L'; tag_r[1] = 'U'; tag_r[2] = 'T'; tag_r[3] = '\0';
    }
    u32 r_len = 0u;
    while (tag_r[r_len] != '\0') r_len++;

    /* Draw razor-sharp 2 px divider + subtle end ticks + frameless drop-shadowed `ORIG` / `<LUT>` ticks
     * strictly inside [dy_lo..dy_hi] (0 px outside safe zone [42..431]!) */
    u32 tick_half = 5u * sc;
    if (mode == SPLIT_MODE_HORIZ_50) {
        for (u32 x = 0u; x < bmp_w; x++) {
            if (split_y >= 2u) split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, split_y - 2u, safe_y0, safe_y1, c_edge);
            if (split_y >= 1u) split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, split_y - 1u, safe_y0, safe_y1, c_div);
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, split_y,      safe_y0, safe_y1, c_div);
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, split_y + 1u, safe_y0, safe_y1, c_edge);
        }
        /* Crisp vertical end-ticks at left & right edges of horizontal divider */
        for (u32 dt = 0u; dt <= tick_half * 2u; dt++) {
            u32 ty = (split_y + dt >= tick_half) ? (split_y + dt - tick_half) : safe_y0;
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, 2u * sc,             ty, safe_y0, safe_y1, c_div);
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, bmp_w - 1u - 2u * sc, ty, safe_y0, safe_y1, c_div);
        }
        /* Tiny frameless `ORIG` (above) and `<LUT>` (below) ticks anchored on divider left end */
        u32 tx = 8u * sc;
        u32 ty_top = (split_y >= 10u * sc + safe_y0) ? (split_y - 10u * sc) : safe_y0;
        u32 ty_bot = split_y + 4u * sc;
        if (ty_bot + 7u * sc <= safe_y1) {
            split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, tx,      ty_top,      sc, safe_y0, safe_y1, tag_l, c_wht);
            split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, tx + sc, ty_top + sc, sc, safe_y0, safe_y1, tag_l, c_edge);
            split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, tx,      ty_bot,      sc, safe_y0, safe_y1, tag_r, c_acc);
            split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, tx + sc, ty_bot + sc, sc, safe_y0, safe_y1, tag_r, c_edge);
        }
    } else {
        for (u32 y = dy_lo; y <= dy_hi; y++) {
            if (split_x >= 2u) split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, split_x - 2u, y, dy_lo, dy_hi, c_edge);
            if (split_x >= 1u) split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, split_x - 1u, y, dy_lo, dy_hi, c_div);
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, split_x,      y, dy_lo, dy_hi, c_div);
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, split_x + 1u, y, dy_lo, dy_hi, c_edge);
        }
        /* Crisp horizontal end-ticks at top & bottom of safe chrome zone */
        for (u32 dt = 0u; dt <= tick_half * 2u; dt++) {
            u32 tx = (split_x + dt >= tick_half) ? (split_x + dt - tick_half) : 0u;
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, tx, ch_lo, safe_y0, safe_y1, c_div);
            split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, tx, ch_hi, safe_y0, safe_y1, c_div);
        }
        /* Subtle 3-tick center drag handle directly on the divider midpoint */
        u32 mid_y = (ch_lo + ch_hi) >> 1u;
        for (int ky = -4; ky <= 4; ky += 4) {
            u32 gy = (u32)((i32)mid_y + ky * (i32)sc);
            for (u32 gx = 0u; gx < 3u * sc; gx++) {
                if (split_x >= 3u * sc + gx) {
                    split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, split_x - 3u * sc - gx, gy, safe_y0, safe_y1, c_wht);
                }
                split_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, split_x + 2u * sc + gx, gy, safe_y0, safe_y1, c_wht);
            }
        }
        /* Tiny frameless `ORIG` (left) and `<LUT>`/`<XX>%` (right) ticks anchored inside safe chrome zone */
        u32 ty = ch_lo + 4u * sc;
        u32 lw = 4u * 6u * sc;
        u32 rw = r_len * 6u * sc;
        if (ty + 8u * sc <= safe_y1) {
            if (split_x >= lw + 6u * sc) {
                u32 lx = split_x - lw - 5u * sc;
                split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, lx,      ty,      sc, safe_y0, safe_y1, tag_l, c_wht);
                split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, lx + sc, ty + sc, sc, safe_y0, safe_y1, tag_l, c_edge);
            }
            if (split_x + 6u * sc + rw < bmp_w) {
                u32 rx = split_x + 5u * sc;
                split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx,      ty,      sc, safe_y0, safe_y1, tag_r, c_acc);
                split_draw_str_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx + sc, ty + sc, sc, safe_y0, safe_y1, tag_r, c_edge);
            }
        }
    }

    /* Step 2: Blit 320x240 8-bit RGB surface with native bilinear upscale + 4x4 Ordered Bayer Dither
     * UNDER Sony HUD + Divider + Labels (`dst OVER src`) — eliminates 4-bit stairstep noise completely! */
    if (bmp_w == SPLIT_SURF_W * 2u && bmp_h == SPLIT_SURF_H * 2u && fmt == 1u) {
        /* Native 640x480 RGBA4444 Bilinear + 4x4 Bayer Dither + NEON 8-px Underlay Fast Path! */
        u16 *dst16 = (u16 *)dst_virt;
        for (u32 y = dy_lo; y <= dy_hi; y++) {
            u32 hy0 = y >> 1u;
            u32 hy1 = ((y & 1u) != 0u && hy0 + 1u < SPLIT_SURF_H) ? (hy0 + 1u) : hy0;
            const u32 *srow0 = fb + hy0 * SPLIT_SURF_W;
            const u32 *srow1 = fb + hy1 * SPLIT_SURF_W;
            u16 *drow = dst16 + y * rowpx;
            u32 sx = 0u;
#if SPLIT_USE_NEON
            for (; sx + 4u <= SPLIT_SURF_W; sx += 4u) {
                u16 tmp8[8];
                u32 any_nz = 0u;
                for (u32 k = 0u; k < 4u; k++) {
                    u32 ix = sx + k;
                    u32 s00 = srow0[ix];
                    if ((s00 >> 24u) == 0u) {
                        tmp8[k * 2u + 0u] = 0u;
                        tmp8[k * 2u + 1u] = 0u;
                        continue;
                    }
                    any_nz = 1u;
                    u32 s01 = (ix + 1u < SPLIT_SURF_W) ? srow0[ix + 1u] : s00;
                    u32 c_l = (hy1 != hy0) ? split_avg2_abgr_opaque(s00, srow1[ix]) : s00;
                    u32 c_r = split_avg2_abgr_opaque(s00, s01);
                    if (hy1 != hy0) {
                        u32 s10 = srow1[ix];
                        u32 s11 = (ix + 1u < SPLIT_SURF_W) ? srow1[ix + 1u] : s10;
                        u32 b_r = ((s10 >> 24u) != 0u) ? split_avg2_abgr_opaque(s10, s11) : 0u;
                        c_r = split_avg2_abgr_opaque(c_r, b_r);
                    }
                    u32 dx = ix * 2u;
                    tmp8[k * 2u + 0u] = split_bayer_pack_rgba4444(c_l, dx,      y);
                    tmp8[k * 2u + 1u] = split_bayer_pack_rgba4444(c_r, dx + 1u, y);
                }
                if (any_nz) {
                    split_blit_vec8_rgba4444_under_hud(drow, sx * 2u, vld1q_u16(tmp8));
                }
            }
#endif
            for (; sx < SPLIT_SURF_W; sx++) {
                u32 s00 = srow0[sx];
                if ((s00 >> 24u) != 0u) {
                    u32 s01 = (sx + 1u < SPLIT_SURF_W) ? srow0[sx + 1u] : s00;
                    u32 c_l = (hy1 != hy0) ? split_avg2_abgr_opaque(s00, srow1[sx]) : s00;
                    u32 c_r = split_avg2_abgr_opaque(s00, s01);
                    if (hy1 != hy0) {
                        u32 s10 = srow1[sx];
                        u32 s11 = (sx + 1u < SPLIT_SURF_W) ? srow1[sx + 1u] : s10;
                        u32 b_r = ((s10 >> 24u) != 0u) ? split_avg2_abgr_opaque(s10, s11) : 0u;
                        c_r = split_avg2_abgr_opaque(c_r, b_r);
                    }
                    u32 dx = sx * 2u;
                    u16 p0 = split_bayer_pack_rgba4444(c_l, dx,      y);
                    u16 p1 = split_bayer_pack_rgba4444(c_r, dx + 1u, y);
                    drow[dx + 0u] = split_composite_under_hud_rgba4444(drow[dx + 0u], p0);
                    drow[dx + 1u] = split_composite_under_hud_rgba4444(drow[dx + 1u], p1);
                }
            }
        }
    } else if (fmt == 1u) {
        /* Generic scaled RGBA4444 path (EVF 1024x768, etc.) with native 4x4 Bayer Dither */
        u16 *dst16 = (u16 *)dst_virt;
        for (u32 y = dy_lo; y <= dy_hi; y++) {
            u32 hy = (y * SPLIT_SURF_H) / bmp_h;
            if (hy >= SPLIT_SURF_H) hy = SPLIT_SURF_H - 1u;
            const u32 *srow = fb + hy * SPLIT_SURF_W;
            u16 *drow = dst16 + y * rowpx;
            for (u32 x = 0u; x < bmp_w; x++) {
                u32 hx = (x * SPLIT_SURF_W) / bmp_w;
                if (hx >= SPLIT_SURF_W) hx = SPLIT_SURF_W - 1u;
                u32 p32 = srow[hx];
                if ((p32 >> 24u) != 0u) {
                    u16 p16 = split_bayer_pack_rgba4444(p32, x, y);
                    drow[x] = split_composite_under_hud_rgba4444(drow[x], p16);
                }
            }
        }
    } else {
        /* Lossless 24-bit ABGR8888 (fmt == 2) path */
        u32 *dst32 = (u32 *)dst_virt;
        for (u32 y = dy_lo; y <= dy_hi; y++) {
            u32 hy = (y * SPLIT_SURF_H) / bmp_h;
            if (hy >= SPLIT_SURF_H) hy = SPLIT_SURF_H - 1u;
            const u32 *srow = fb + hy * SPLIT_SURF_W;
            u32 *drow = dst32 + y * rowpx;
            for (u32 x = 0u; x < bmp_w; x++) {
                u32 hx = (x * SPLIT_SURF_W) / bmp_w;
                if (hx >= SPLIT_SURF_W) hx = SPLIT_SURF_W - 1u;
                u32 p32 = srow[hx];
                if ((p32 >> 24u) != 0u) {
                    drow[x] = split_composite_under_hud_abgr8888(drow[x], p32);
                }
            }
        }
    }
}
