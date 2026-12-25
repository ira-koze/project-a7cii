/*
 * raw_stack_ps_merge.h — Wave 35 4-Shot Pixel Shift True-RGB Bayer Merge
 *                        (32-Row Bounded Streaming Strips, <= 3 FDs, Dual-Factor Anti-Ghosting,
 *                         16-Bit LinearRaw True-RGB DNG 1.4 in /DCIM/109PXSH/)
 *                        + Strict 0-NAND Ver. 2.01 libInfraFsys.so Validation & Guidance Helpers
 *
 * Exclusively owned by `raw_stack_c2_v1`.
 * Freestanding pure-integer C (0 FP, 0 libc, 0 R_AARCH64_ABS64, 100% ci-verify.yml compatible!).
 */
#ifndef RAW_STACK_PS_MERGE_H
#define RAW_STACK_PS_MERGE_H

#include "raw_stack_core.h"

#define RS_PS4_DIR_NAME          "109PXSH"
#define RS_PS4_STRIP_ROWS        32u
#define RS_PS4_DEFAULT_GHOST_THR 96u
#define RS_PS4_DNG_HDR_MAX       512u
#define RS_PS4_DNG_PHOTOMETRIC   34892u /* TIFF/DNG LinearRaw */

#define RS_TOAST_KIND_RAWN       0u
#define RS_TOAST_KIND_CDNG       1u
#define RS_TOAST_KIND_HDR        2u
#define RS_TOAST_KIND_PXSH       3u

struct rs_ps4_config {
    u32 width;
    u32 height;
    u32 black_level;
    u32 white_level;
    u8  cfa_pattern[4];     /* Default {0,1,1,2} = RGGB */
    u32 as_shot_neutral[6]; /* 3 TIFF RATIONALs (num, den) */
    u16 ghost_base_thr;     /* Default 96 (14-bit raw units) */
    u16 pad0;
    i8  shifts[4][2];       /* Per-frame (dx, dy) sensor shift in px; default (0,0),(1,0),(1,1),(0,1) */
};

struct rs_ps4_stats {
    u64 total_pixels;
    u64 static_rgb_pixels;
    u64 ghost_blended_pixels;
    u64 full_fallback_pixels;
};

static inline void rs_ps4_config_init_default(struct rs_ps4_config *cfg, u32 width, u32 height) {
    if (!cfg) return;
    u8 *b = (u8 *)cfg;
    for (u32 i = 0u; i < (u32)sizeof(*cfg); i++) b[i] = 0u;
    cfg->width          = width;
    cfg->height         = height;
    cfg->black_level    = RS_DEFAULT_BLACK_LEVEL;
    cfg->white_level    = RS_DEFAULT_WHITE_LEVEL;
    cfg->cfa_pattern[0] = 0u; cfg->cfa_pattern[1] = 1u;
    cfg->cfa_pattern[2] = 1u; cfg->cfa_pattern[3] = 2u;
    /* Sony ILCE-7CM2 D65 default AsShotNeutral */
    cfg->as_shot_neutral[0] = 3812u; cfg->as_shot_neutral[1] = 10000u;
    cfg->as_shot_neutral[2] = 10000u; cfg->as_shot_neutral[3] = 10000u;
    cfg->as_shot_neutral[4] = 5690u; cfg->as_shot_neutral[5] = 10000u;
    cfg->ghost_base_thr = RS_PS4_DEFAULT_GHOST_THR;
    cfg->shifts[0][0] = 0; cfg->shifts[0][1] = 0;
    cfg->shifts[1][0] = 1; cfg->shifts[1][1] = 0;
    cfg->shifts[2][0] = 1; cfg->shifts[2][1] = 1;
    cfg->shifts[3][0] = 0; cfg->shifts[3][1] = 1;
}

static inline u16 rs_ps4_lin16(u32 raw14, u32 bl, u64 inv_range_q16) {
    if (raw14 <= bl) return 0u;
    u64 v = ((u64)(raw14 - bl) * inv_range_q16 + 32768ULL) >> 16;
    return (v > 65535ULL) ? 65535u : (u16)v;
}

static inline u32 rs_ps4_shift_coord(u32 pos, i8 delta, u32 lim) {
    i32 s = (i32)pos + (i32)delta;
    if (s >= 0 && (u32)s < lim) return (u32)s;
    /* Flip sign of delta on 1-px border so exact Bayer parity is preserved! */
    i32 alt = (i32)pos - (i32)delta;
    if (alt >= 0 && (u32)alt < lim) return (u32)alt;
    return pos;
}

/* Sample all 4 Bayer phases (R, G1, G2, B) at scene pixel (x, y) from 4 shifted strips */
static inline void rs_ps4_sample_quad(const struct rs_ps4_config *cfg,
                                      const u16 * const src_strips[4],
                                      u32 strip_y_lo, u32 strip_h,
                                      u32 x, u32 y,
                                      u32 *out_r, u32 *out_g1, u32 *out_g2, u32 *out_b) {
    u32 w = cfg->width;
    u32 h = cfg->height;
    u32 r_v = 0u, g1_v = 0u, g2_v = 0u, b_v = 0u;
    u32 g_cnt = 0u;
    for (u32 k = 0u; k < 4u; k++) {
        u32 sx = rs_ps4_shift_coord(x, cfg->shifts[k][0], w);
        u32 sy = rs_ps4_shift_coord(y, cfg->shifts[k][1], h);
        u32 ly = (sy >= strip_y_lo) ? (sy - strip_y_lo) : 0u;
        if (ly >= strip_h) ly = strip_h - 1u;
        u32 val = (u32)(src_strips[k][ly * w + sx] & RS_RAW14_MAX);
        u8 ch = cfg->cfa_pattern[((sy & 1u) << 1u) | (sx & 1u)];
        if (ch == 0u) {
            r_v = val;
        } else if (ch == 2u) {
            b_v = val;
        } else {
            if (g_cnt == 0u) g1_v = val;
            else             g2_v = val;
            g_cnt++;
        }
    }
    if (g_cnt == 1u) g2_v = g1_v;
    *out_r = r_v; *out_g1 = g1_v; *out_g2 = g2_v; *out_b = b_v;
}

/* Fast pure-integer Frame 0 3x3 bilinear Bayer RGB reconstruction for anti-ghosting fallback */
static inline void rs_ps4_f0_bilinear_rgb(const struct rs_ps4_config *cfg,
                                          const u16 *f0, u32 strip_y_lo, u32 strip_h,
                                          u32 x, u32 y,
                                          u32 *out_r, u32 *out_g, u32 *out_b) {
    u32 w = cfg->width, h = cfg->height;
    u32 xm = (x > 0u) ? (x - 1u) : ((w > 1u) ? 1u : 0u);
    u32 xp = (x + 1u < w) ? (x + 1u) : ((w >= 2u) ? (w - 2u) : 0u);
    u32 ym = (y > 0u) ? (y - 1u) : ((h > 1u) ? 1u : 0u);
    u32 yp = (y + 1u < h) ? (y + 1u) : ((h >= 2u) ? (h - 2u) : 0u);

    u32 ly  = (y  >= strip_y_lo && y  - strip_y_lo < strip_h) ? (y  - strip_y_lo) : 0u;
    u32 lym = (ym >= strip_y_lo && ym - strip_y_lo < strip_h) ? (ym - strip_y_lo) : ly;
    u32 lyp = (yp >= strip_y_lo && yp - strip_y_lo < strip_h) ? (yp - strip_y_lo) : ly;

    const u16 *rm = f0 + lym * w;
    const u16 *rc = f0 + ly  * w;
    const u16 *rp = f0 + lyp * w;

    u32 c  = rc[x]  & RS_RAW14_MAX;
    u32 n  = rm[x]  & RS_RAW14_MAX;
    u32 s  = rp[x]  & RS_RAW14_MAX;
    u32 l  = rc[xm] & RS_RAW14_MAX;
    u32 r  = rc[xp] & RS_RAW14_MAX;
    u32 nw = rm[xm] & RS_RAW14_MAX;
    u32 ne = rm[xp] & RS_RAW14_MAX;
    u32 sw = rp[xm] & RS_RAW14_MAX;
    u32 se = rp[xp] & RS_RAW14_MAX;

    u8 ch_c = cfg->cfa_pattern[((y  & 1u) << 1u) | (x  & 1u)];
    u8 ch_h = cfg->cfa_pattern[((y  & 1u) << 1u) | (xp & 1u)];
    if (ch_c == 0u) {
        *out_r = c;
        *out_g = (n + s + l + r + 2u) >> 2u;
        *out_b = (nw + ne + sw + se + 2u) >> 2u;
    } else if (ch_c == 2u) {
        *out_r = (nw + ne + sw + se + 2u) >> 2u;
        *out_g = (n + s + l + r + 2u) >> 2u;
        *out_b = c;
    } else if (ch_h == 0u) {
        /* Green on Red row: horizontal neighbors are R, vertical neighbors are B */
        *out_r = (l + r + 1u) >> 1u;
        *out_g = c;
        *out_b = (n + s + 1u) >> 1u;
    } else {
        /* Green on Blue row: horizontal neighbors are B, vertical neighbors are R */
        *out_r = (n + s + 1u) >> 1u;
        *out_g = c;
        *out_b = (l + r + 1u) >> 1u;
    }
}

/* Stream-merge one 32-row strip of 4 Pixel-Shift Bayer frames into interleaved 16-bit Linear True-RGB
 * with Dual-Factor Anti-Ghosting:
 *   Factor 1: Cross-frame Gr vs Gb temporal consistency |G1 - G2| at (x, y)
 *   Factor 2: Neighboring cross-frame green disagreement max(|G1-G2| at x+-1) paired with |G_ps - G_f0|
 * Preserves 100% pure True-RGB on static Nyquist 1px color patterns (zero false triggers!) while
 * smoothly falling back to Frame 0 bilinear RGB on moving foliage/water/subjects! */
static inline u32 rs_ps4_merge_strip_u14_to_rgb16(const struct rs_ps4_config *cfg,
                                                  const u16 * const src_strips[4],
                                                  u32 strip_y_lo, u32 strip_h,
                                                  u32 y_start, u32 out_rows,
                                                  u16 *out_rgb16,
                                                  struct rs_ps4_stats *stats) {
    if (!cfg || !src_strips || !out_rgb16 || cfg->width < 4u || cfg->height < 4u || out_rows == 0u) {
        return RS_ERR_BAD_ARG;
    }
    if ((cfg->width & 1u) != 0u || (cfg->height & 1u) != 0u) return RS_ERR_BAD_DIMS;
    for (u32 k = 0u; k < 4u; k++) if (!src_strips[k]) return RS_ERR_BAD_ARG;
    if (y_start + out_rows > cfg->height || y_start < strip_y_lo || y_start + out_rows > strip_y_lo + strip_h) {
        return RS_ERR_BAD_ARG;
    }

    u32 w  = cfg->width;
    u32 bl = cfg->black_level;
    u32 wl = (cfg->white_level > bl + 64u) ? cfg->white_level : RS_DEFAULT_WHITE_LEVEL;
    u64 inv_range_q16 = (65535ULL << 16) / (u64)(wl - bl);
    u32 base_thr = (cfg->ghost_base_thr > 0u) ? (u32)cfg->ghost_base_thr : RS_PS4_DEFAULT_GHOST_THR;

    for (u32 dy = 0u; dy < out_rows; dy++) {
        u32 y = y_start + dy;
        u16 *dst = out_rgb16 + (u64)dy * (u64)w * 3ULL;

        /* Precompute row cross-frame |G1 - G2| for 3-tap horizontal neighborhood Factor 2 */
        u32 dg_prev = 0u;
        u32 r_cur = 0u, g1_cur = 0u, g2_cur = 0u, b_cur = 0u;
        u32 r_nxt = 0u, g1_nxt = 0u, g2_nxt = 0u, b_nxt = 0u;
        rs_ps4_sample_quad(cfg, src_strips, strip_y_lo, strip_h, 0u, y, &r_cur, &g1_cur, &g2_cur, &b_cur);

        for (u32 x = 0u; x < w; x++) {
            u32 dg_cur = (g1_cur >= g2_cur) ? (g1_cur - g2_cur) : (g2_cur - g1_cur);
            u32 dg_nxt = 0u;
            if (x + 1u < w) {
                rs_ps4_sample_quad(cfg, src_strips, strip_y_lo, strip_h, x + 1u, y, &r_nxt, &g1_nxt, &g2_nxt, &b_nxt);
                dg_nxt = (g1_nxt >= g2_nxt) ? (g1_nxt - g2_nxt) : (g2_nxt - g1_nxt);
            }

            u32 g_ps_raw = (g1_cur + g2_cur + 1u) >> 1u;
            u32 sig = (g_ps_raw > bl) ? (g_ps_raw - bl) : 0u;
            u32 thr = base_thr + (sig >> 5u);

            /* Factor 1: direct cross-frame Gr/Gb delta at (x, y) */
            u32 e1 = (dg_cur > thr) ? (dg_cur - thr) : 0u;

            /* Factor 2: neighbor cross-frame Gr/Gb motion confirmed by Frame 0 luminance deviation */
            u32 dg_nb = (dg_prev > dg_nxt) ? dg_prev : dg_nxt;
            u32 e2 = 0u;
            u32 r0_raw = 0u, g0_raw = 0u, b0_raw = 0u;
            int have_f0 = 0;
            if (dg_nb > thr) {
                rs_ps4_f0_bilinear_rgb(cfg, src_strips[0], strip_y_lo, strip_h, x, y, &r0_raw, &g0_raw, &b0_raw);
                have_f0 = 1;
                u32 df0 = (g_ps_raw >= g0_raw) ? (g_ps_raw - g0_raw) : (g0_raw - g_ps_raw);
                if (df0 > thr) {
                    u32 nb_ex = dg_nb - thr;
                    u32 f0_ex = df0 - thr;
                    e2 = (nb_ex < f0_ex) ? nb_ex : f0_ex;
                }
            }

            u16 out_r = rs_ps4_lin16(r_cur,    bl, inv_range_q16);
            u16 out_g = rs_ps4_lin16(g_ps_raw, bl, inv_range_q16);
            u16 out_b = rs_ps4_lin16(b_cur,    bl, inv_range_q16);

            if (e1 == 0u && e2 == 0u) {
                if (stats) stats->static_rgb_pixels++;
            } else {
                if (!have_f0) {
                    rs_ps4_f0_bilinear_rgb(cfg, src_strips[0], strip_y_lo, strip_h, x, y, &r0_raw, &g0_raw, &b0_raw);
                }
                u32 excess = (e1 > 0u && e2 > 0u) ? (e1 + e2) : ((e1 > e2) ? e1 : e2);
                u32 alpha = (excess * 256u) / (thr + 1u);
                if (alpha > 256u) alpha = 256u;
                u32 inv_a = 256u - alpha;
                u16 r0_16 = rs_ps4_lin16(r0_raw, bl, inv_range_q16);
                u16 g0_16 = rs_ps4_lin16(g0_raw, bl, inv_range_q16);
                u16 b0_16 = rs_ps4_lin16(b0_raw, bl, inv_range_q16);
                out_r = (u16)(((u32)out_r * inv_a + (u32)r0_16 * alpha + 128u) >> 8u);
                out_g = (u16)(((u32)out_g * inv_a + (u32)g0_16 * alpha + 128u) >> 8u);
                out_b = (u16)(((u32)out_b * inv_a + (u32)b0_16 * alpha + 128u) >> 8u);
                if (stats) {
                    stats->ghost_blended_pixels++;
                    if (alpha >= 256u) stats->full_fallback_pixels++;
                }
            }

            dst[x * 3u + 0u] = out_r;
            dst[x * 3u + 1u] = out_g;
            dst[x * 3u + 2u] = out_b;
            if (stats) stats->total_pixels++;

            dg_prev = dg_cur;
            r_cur = r_nxt; g1_cur = g1_nxt; g2_cur = g2_nxt; b_cur = b_nxt;
        }
    }
    return RS_OK;
}

/* Scratch buffer byte requirement for 32-row streaming 4-shot Pixel Shift merge (< 3.5 MiB on 33 MP!) */
static inline u64 rs_ps4_scratch_bytes(u32 width, u32 strip_rows) {
    u64 in_rows = (u64)strip_rows + 3ULL; /* 1-row top + 2-row bottom halo */
    u64 one_in  = ((u64)width * in_rows * 2ULL + 63ULL) & ~63ULL;
    u64 out_rgb = ((u64)width * (u64)strip_rows * 6ULL + 63ULL) & ~63ULL;
    return 4ULL * one_in + out_rgb;
}

/* =========================================================================
 * Spec-Compliant 16-Bit True-RGB LinearRaw DNG 1.4 Header Builder (24 Tags)
 * ========================================================================= */
static inline void rs_ps4_put16(u8 *p, u16 v) { p[0] = (u8)(v & 0xFFu); p[1] = (u8)(v >> 8); }
static inline void rs_ps4_put32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFu); p[1] = (u8)((v >> 8) & 0xFFu);
    p[2] = (u8)((v >> 16) & 0xFFu); p[3] = (u8)((v >> 24) & 0xFFu);
}

static inline u32 rs_ps4_dng16_build_header(const struct rs_ps4_config *cfg,
                                            u8 *out_hdr, u32 cap,
                                            u32 *out_hdr_len, u32 *out_pix_off) {
    if (!cfg || !out_hdr || cap < RS_PS4_DNG_HDR_MAX || !out_hdr_len || !out_pix_off) return RS_ERR_BAD_ARG;
    if (cfg->width < 4u || cfg->height < 4u || (cfg->width & 1u) != 0u || (cfg->height & 1u) != 0u) {
        return RS_ERR_BAD_DIMS;
    }
    for (u32 i = 0u; i < cap; i++) out_hdr[i] = 0u;

    /* Little-endian TIFF header + IFD0 @ offset 8 */
    out_hdr[0] = 'I'; out_hdr[1] = 'I';
    rs_ps4_put16(out_hdr + 2u, 42u);
    rs_ps4_put32(out_hdr + 4u, 8u);

    const u32 n_tags = 24u;
    rs_ps4_put16(out_hdr + 8u, (u16)n_tags);
    u32 ent_off  = 10u;
    u32 heap_off = (10u + n_tags * 12u + 4u + 7u) & ~7u; /* 308 -> 312 */

    /* Helper macro-free lambdas via inline local tracking */
    #define PS4_EMIT_TAG(T, TY, CNT, VAL) do { \
        rs_ps4_put16(out_hdr + ent_off + 0u, (u16)(T)); \
        rs_ps4_put16(out_hdr + ent_off + 2u, (u16)(TY)); \
        rs_ps4_put32(out_hdr + ent_off + 4u, (u32)(CNT)); \
        rs_ps4_put32(out_hdr + ent_off + 8u, (u32)(VAL)); \
        ent_off += 12u; \
    } while (0)

    /* Allocate value heap items up front */
    u32 off_bps = heap_off;
    rs_ps4_put16(out_hdr + heap_off + 0u, 16u);
    rs_ps4_put16(out_hdr + heap_off + 2u, 16u);
    rs_ps4_put16(out_hdr + heap_off + 4u, 16u);
    heap_off += 8u;

    static const char s_make[]  = "SONY";
    static const char s_model[] = "ILCE-7CM2";
    static const char s_sw[]    = "A7C2 RAW Lab PS4";
    static const char s_ucm[]   = "Sony ILCE-7CM2";
    u32 off_make = heap_off;
    for (u32 i = 0u; i < sizeof(s_make); i++) out_hdr[heap_off++] = (u8)s_make[i];
    heap_off = (heap_off + 3u) & ~3u;
    u32 off_model = heap_off;
    for (u32 i = 0u; i < sizeof(s_model); i++) out_hdr[heap_off++] = (u8)s_model[i];
    heap_off = (heap_off + 3u) & ~3u;
    u32 off_sw = heap_off;
    for (u32 i = 0u; i < sizeof(s_sw); i++) out_hdr[heap_off++] = (u8)s_sw[i];
    heap_off = (heap_off + 3u) & ~3u;
    u32 off_ucm = heap_off;
    for (u32 i = 0u; i < sizeof(s_ucm); i++) out_hdr[heap_off++] = (u8)s_ucm[i];
    heap_off = (heap_off + 3u) & ~3u;

    u32 off_bl = heap_off;
    rs_ps4_put32(out_hdr + heap_off + 0u, 0u);
    rs_ps4_put32(out_hdr + heap_off + 4u, 0u);
    rs_ps4_put32(out_hdr + heap_off + 8u, 0u);
    heap_off += 12u;

    u32 off_wl = heap_off;
    rs_ps4_put32(out_hdr + heap_off + 0u, 65535u);
    rs_ps4_put32(out_hdr + heap_off + 4u, 65535u);
    rs_ps4_put32(out_hdr + heap_off + 8u, 65535u);
    heap_off += 12u;

    /* Verified Sony ILCE-7CM2 D65 ColorMatrix1 (9 SRATIONALs * 8 B = 72 B) */
    static const i32 cm1[9] = { 6624, -1736, -634, -4606, 12553, 2292, -733, 1419, 6347 };
    u32 off_cm1 = heap_off;
    for (u32 i = 0u; i < 9u; i++) {
        rs_ps4_put32(out_hdr + heap_off + 0u, (u32)cm1[i]);
        rs_ps4_put32(out_hdr + heap_off + 4u, 10000u);
        heap_off += 8u;
    }

    u32 off_asn = heap_off;
    for (u32 i = 0u; i < 3u; i++) {
        u32 num = cfg->as_shot_neutral[i * 2u + 0u];
        u32 den = cfg->as_shot_neutral[i * 2u + 1u];
        if (den == 0u) { num = 10000u; den = 10000u; }
        rs_ps4_put32(out_hdr + heap_off + 0u, num);
        rs_ps4_put32(out_hdr + heap_off + 4u, den);
        heap_off += 8u;
    }

    u32 off_bexp = heap_off;
    rs_ps4_put32(out_hdr + heap_off + 0u, 0u);
    rs_ps4_put32(out_hdr + heap_off + 4u, 100u);
    heap_off += 8u;

    u32 hdr_len = (heap_off + 63u) & ~63u;
    if (hdr_len > cap) return RS_ERR_BAD_ARG;
    u32 strip_bytes = cfg->width * cfg->height * 6u; /* 3 samples * 2 bytes/sample */

    /* Emit 24 IFD0 tags in strictly ascending tag-ID order */
    PS4_EMIT_TAG(254u,   4u, 1u, 0u);                             /* NewSubfileType: Full-res */
    PS4_EMIT_TAG(256u,   4u, 1u, cfg->width);                     /* ImageWidth */
    PS4_EMIT_TAG(257u,   4u, 1u, cfg->height);                    /* ImageLength */
    PS4_EMIT_TAG(258u,   3u, 3u, off_bps);                        /* BitsPerSample = {16,16,16} */
    PS4_EMIT_TAG(259u,   3u, 1u, 1u);                             /* Compression = Uncompressed */
    PS4_EMIT_TAG(262u,   3u, 1u, RS_PS4_DNG_PHOTOMETRIC);         /* Photometric = 34892 LinearRaw */
    PS4_EMIT_TAG(271u,   2u, (u32)sizeof(s_make),  off_make);     /* Make */
    PS4_EMIT_TAG(272u,   2u, (u32)sizeof(s_model), off_model);    /* Model */
    PS4_EMIT_TAG(273u,   4u, 1u, hdr_len);                        /* StripOffsets */
    PS4_EMIT_TAG(274u,   3u, 1u, 1u);                             /* Orientation = TopLeft */
    PS4_EMIT_TAG(277u,   3u, 1u, 3u);                             /* SamplesPerPixel = 3 (True-RGB) */
    PS4_EMIT_TAG(278u,   4u, 1u, cfg->height);                    /* RowsPerStrip */
    PS4_EMIT_TAG(279u,   4u, 1u, strip_bytes);                    /* StripByteCounts */
    PS4_EMIT_TAG(284u,   3u, 1u, 1u);                             /* PlanarConfiguration = Chunky */
    PS4_EMIT_TAG(305u,   2u, (u32)sizeof(s_sw),    off_sw);       /* Software */
    PS4_EMIT_TAG(50706u, 1u, 4u, 0x00000401u);                    /* DNGVersion = 1.4.0.0 */
    PS4_EMIT_TAG(50707u, 1u, 4u, 0x00000401u);                    /* DNGBackwardVersion = 1.4.0.0 */
    PS4_EMIT_TAG(50708u, 2u, (u32)sizeof(s_ucm),   off_ucm);      /* UniqueCameraModel */
    PS4_EMIT_TAG(50714u, 4u, 3u, off_bl);                         /* BlackLevel = {0,0,0} */
    PS4_EMIT_TAG(50717u, 4u, 3u, off_wl);                         /* WhiteLevel = {65535,65535,65535} */
    PS4_EMIT_TAG(50721u, 10u, 9u, off_cm1);                       /* ColorMatrix1 (D65) */
    PS4_EMIT_TAG(50728u, 5u, 3u, off_asn);                        /* AsShotNeutral */
    PS4_EMIT_TAG(50730u, 10u, 1u, off_bexp);                      /* BaselineExposure */
    PS4_EMIT_TAG(50778u, 3u, 1u, 21u);                            /* CalibrationIlluminant1 = D65 */
    #undef PS4_EMIT_TAG

    rs_ps4_put32(out_hdr + ent_off, 0u); /* next_ifd = 0 */
    *out_hdr_len = hdr_len;
    *out_pix_off = hdr_len;
    return RS_OK;
}

/* =========================================================================
 * Strict 0-NAND Ver. 2.01 libInfraFsys.so Validation & Guidance Toast Helpers
 * ========================================================================= */
static inline char rs_fsys_validate_drive(int mmca_ret, int mmcb_ret, u32 mount_mask) {
    int cands[2];
    cands[0] = mmca_ret;
    cands[1] = mmcb_ret;
    for (u32 i = 0u; i < 2u; i++) {
        int ch = cands[i];
        if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');
        if (ch >= 'A' && ch <= 'Z') {
            if (((mount_mask >> (u32)(ch - 'A')) & 1u) != 0u) return (char)ch;
        }
    }
    return 0; /* Fail closed: 0 NAND risk! */
}

static inline const char *rs_fsys_basename_only(const char *path) {
    if (!path || path[0] == '\0') return (const char *)0;
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    if (base[0] == '\0') return (const char *)0;
    for (const char *p = base; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\' || *p == ':') return (const char *)0;
    }
    return base;
}

static inline int rs_parse_4digit_dng(const char *name, const char pfx[4], u32 *out_seq) {
    if (!name || !out_seq) return 0;
    for (u32 i = 0u; i < 4u; i++) {
        char c = name[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if (c != pfx[i]) return 0;
    }
    u32 v = 0u;
    for (u32 i = 4u; i < 8u; i++) {
        if (name[i] < '0' || name[i] > '9') return 0;
        v = v * 10u + (u32)(name[i] - '0');
    }
    if (name[8] != '.') return 0;
    char d0 = name[9], d1 = name[10], d2 = name[11];
    if (d0 >= 'a' && d0 <= 'z') d0 = (char)(d0 - 32);
    if (d1 >= 'a' && d1 <= 'z') d1 = (char)(d1 - 32);
    if (d2 >= 'a' && d2 <= 'z') d2 = (char)(d2 - 32);
    if (d0 != 'D' || d1 != 'N' || d2 != 'G' || name[12] != '\0') return 0;
    *out_seq = v;
    return 1;
}

static inline int rs_parse_hdr_seq(const char *name, u32 *out_seq) {
    static const char pfx[4] = { 'H', 'D', 'R', '0' };
    return rs_parse_4digit_dng(name, pfx, out_seq);
}

static inline int rs_parse_pxsh_seq(const char *name, u32 *out_seq) {
    static const char pfx[4] = { 'P', 'X', 'S', 'H' };
    return rs_parse_4digit_dng(name, pfx, out_seq);
}

/* Format unmistakable Wave 35 UX_PRIO_ACTION saved toast (fits 47-char UXMB slot!) */
static inline void rs_format_guided_saved_toast(char out[48], u32 kind, u32 seq) {
    static const char k_pfx[] = "RAW LAB \xC2\xB7 SAVED ";
    static const char k_subs[4][13] = {
        "103RAWN/RAWN", "104CDNG/C", "103RAWN/HDR0", "109PXSH/PXSH"
    };
    const char *sub = k_subs[(kind < 4u) ? kind : 0u];
    u32 p = 0u;
    for (u32 i = 0u; k_pfx[i] != '\0' && p < 40u; i++) out[p++] = k_pfx[i];
    for (u32 i = 0u; sub[i]   != '\0' && p < 42u; i++) out[p++] = sub[i];
    u32 v = seq % 10000u;
    if (v == 0u) v = 1u;
    out[p++] = (char)('0' + ((v / 1000u) % 10u));
    out[p++] = (char)('0' + ((v /  100u) % 10u));
    out[p++] = (char)('0' + ((v /   10u) % 10u));
    out[p++] = (char)('0' + ( v          % 10u));
    out[p]   = '\0';
}

#endif /* RAW_STACK_PS_MERGE_H */
