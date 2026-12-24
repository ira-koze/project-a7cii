/*
 * raw_hdr_merge_core.c — Freestanding Pure-Integer 14-Bit Linear RAW HDR Bracket Merge Kernel
 *                        (3-Shot AE Bracket -> 16-Bit Linear CFA HDR Adobe DNG 1.4)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — ready to plug into raw_stack_c2_v1 v3.
 *
 * Strictly zero floating-point arithmetic, zero libc dependencies, zero heap allocations.
 */
#include "raw_hdr_merge_core.h"

static inline hdr_u32 hdr_u32_max2(hdr_u32 a, hdr_u32 b) { return (a > b) ? a : b; }
static inline hdr_u32 hdr_u32_max4(hdr_u32 a, hdr_u32 b, hdr_u32 c, hdr_u32 d) {
    return hdr_u32_max2(hdr_u32_max2(a, b), hdr_u32_max2(c, d));
}
static inline hdr_u32 hdr_u32_absdiff(hdr_u32 a, hdr_u32 b) { return (a >= b) ? (a - b) : (b - a); }

static inline void hdr_put_le16(hdr_u8 *p, hdr_u16 v) {
    p[0] = (hdr_u8)(v & 0xFFu);
    p[1] = (hdr_u8)((v >> 8u) & 0xFFu);
}

static inline void hdr_put_le32(hdr_u8 *p, hdr_u32 v) {
    p[0] = (hdr_u8)(v & 0xFFu);
    p[1] = (hdr_u8)((v >> 8u) & 0xFFu);
    p[2] = (hdr_u8)((v >> 16u) & 0xFFu);
    p[3] = (hdr_u8)((v >> 24u) & 0xFFu);
}

static inline void hdr_zero_bytes(hdr_u8 *p, hdr_u32 n) {
    volatile hdr_u8 *vp = (volatile hdr_u8 *)p;
    for (hdr_u32 i = 0u; i < n; i++) vp[i] = 0u;
}

static inline void hdr_copy_bytes(hdr_u8 *dst, const hdr_u8 *src, hdr_u32 n) {
    volatile hdr_u8 *vd = (volatile hdr_u8 *)dst;
    for (hdr_u32 i = 0u; i < n; i++) vd[i] = src[i];
}

void hdr_cfg_init_default_3shot(struct hdr_merge_cfg *cfg, hdr_u32 width, hdr_u32 height) {
    if (!cfg) return;
    hdr_zero_bytes((hdr_u8 *)cfg, (hdr_u32)sizeof(*cfg));
    cfg->width           = width;
    cfg->height          = height;
    cfg->n_frames        = 3u;
    cfg->black_level     = HDR_DEFAULT_BLACK_14B;
    cfg->white_level     = HDR_DEFAULT_WHITE_14B;
    cfg->sat_lo_lin      = 0u;    /* Auto: 80% of (white - black) */
    cfg->sat_hi_lin      = 0u;    /* Auto: 95% of (white - black) */
    cfg->exp_ratio_q8[0] = 256u;  /* -2 EV (1.0x reference highlight frame) */
    cfg->exp_ratio_q8[1] = 1024u; /*  0 EV (4.0x middle exposure) */
    cfg->exp_ratio_q8[2] = 4096u; /* +2 EV (16.0x shadow boost frame) */
    cfg->anchor_idx      = 1u;    /* Middle 0 EV shot anchors anti-ghosting */
    cfg->ghost_enable    = 1u;
    cfg->ghost_read_tol  = 0u;    /* Auto: 420 LSB in 16-bit space */
    cfg->ghost_rel_shift = 0u;    /* Auto: 3 (12.5% relative tolerance) */
    cfg->baseline_exp_num = 200;  /* +2.00 EV so 0 EV midtones render natively in DNG */
    cfg->baseline_exp_den = 100;
    cfg->cfa_pattern[0]  = 0u;    /* R */
    cfg->cfa_pattern[1]  = 1u;    /* G */
    cfg->cfa_pattern[2]  = 1u;    /* G */
    cfg->cfa_pattern[3]  = 2u;    /* B */
}

hdr_u32 hdr_cfg_validate(const struct hdr_merge_cfg *cfg,
                         hdr_u32 *out_sat_lo,
                         hdr_u32 *out_sat_hi,
                         hdr_u32 *out_scale_q8,
                         hdr_u32 *out_read_tol,
                         hdr_u32 *out_rel_shift)
{
    if (!cfg) return HDR_ERR_BAD_ARG;
    if (cfg->width < HDR_MIN_DIM || cfg->height < HDR_MIN_DIM ||
        cfg->width > HDR_MAX_WIDTH || cfg->height > HDR_MAX_HEIGHT ||
        (cfg->width & 1u) != 0u || (cfg->height & 1u) != 0u) {
        return HDR_ERR_BAD_DIMS;
    }
    if (cfg->n_frames < HDR_MIN_FRAMES || cfg->n_frames > HDR_MAX_FRAMES) {
        return HDR_ERR_BAD_FRAMES;
    }
    if (cfg->black_level >= cfg->white_level || cfg->white_level > HDR_OUT_WHITE_16B) {
        return HDR_ERR_BAD_LEVELS;
    }
    hdr_u32 lin_max = cfg->white_level - cfg->black_level;
    if (lin_max < 256u) {
        return HDR_ERR_BAD_LEVELS;
    }

    /* Exposure ratios must start at Q8 1.0x (256) and be strictly increasing. */
    if (cfg->exp_ratio_q8[0] != HDR_EXP_Q8_UNIT) {
        return HDR_ERR_BAD_EXPOSURE;
    }
    for (hdr_u32 k = 1u; k < cfg->n_frames; k++) {
        if (cfg->exp_ratio_q8[k] <= cfg->exp_ratio_q8[k - 1u] ||
            cfg->exp_ratio_q8[k] > HDR_EXP_Q8_MAX) {
            return HDR_ERR_BAD_EXPOSURE;
        }
    }
    if (cfg->anchor_idx >= cfg->n_frames) {
        return HDR_ERR_BAD_ARG;
    }

    hdr_u32 sat_lo = (cfg->sat_lo_lin != 0u) ? cfg->sat_lo_lin : ((lin_max * 80u) / 100u);
    hdr_u32 sat_hi = (cfg->sat_hi_lin != 0u) ? cfg->sat_hi_lin : ((lin_max * 95u) / 100u);
    if (sat_lo == 0u || sat_lo >= sat_hi || sat_hi > lin_max) {
        return HDR_ERR_BAD_LEVELS;
    }

    /*
     * Compute Q8 output scale factor so darkest-shot maximum linear value (lin_max)
     * maps cleanly onto HDR_OUT_WHITE_16B (65535) with zero overflow:
     *   L_k = (v_k * scale_q8) / exp_ratio_q8[k]
     * At k=0 (exp_ratio_q8[0] == 256) and v_0 == lin_max:
     *   L_0 = (lin_max * scale_q8) / 256 <= 65535.
     */
    hdr_u32 scale_q8 = (hdr_u32)(((hdr_u64)HDR_OUT_WHITE_16B * (hdr_u64)HDR_EXP_Q8_UNIT) / (hdr_u64)lin_max);
    if (scale_q8 == 0u) return HDR_ERR_BAD_LEVELS;

    hdr_u32 read_tol  = (cfg->ghost_read_tol != 0u) ? cfg->ghost_read_tol : 420u;
    hdr_u32 rel_shift = (cfg->ghost_rel_shift != 0u) ? cfg->ghost_rel_shift : 3u;
    if (rel_shift > 8u) rel_shift = 8u;

    if (out_sat_lo)    *out_sat_lo    = sat_lo;
    if (out_sat_hi)    *out_sat_hi    = sat_hi;
    if (out_scale_q8)  *out_scale_q8  = scale_q8;
    if (out_read_tol)  *out_read_tol  = read_tol;
    if (out_rel_shift) *out_rel_shift = rel_shift;
    return HDR_OK;
}

/* Clamp even coordinate in 2-pixel Bayer steps so RGGB color filter alignment is never broken. */
static inline hdr_u32 hdr_clamp_even(hdr_i32 coord_even, hdr_u32 max_even_inclusive) {
    if (coord_even < 0) return 0u;
    hdr_u32 u = (hdr_u32)coord_even & ~1u;
    return (u > max_even_inclusive) ? max_even_inclusive : u;
}

/* Smooth piecewise-linear highlight taper in [0 .. HDR_WEIGHT_MAX] (256 = unsaturated, 0 = clipped). */
static inline hdr_u32 hdr_taper_weight(hdr_u32 qmax_lin, hdr_u32 sat_lo, hdr_u32 sat_hi) {
    if (qmax_lin <= sat_lo) return HDR_WEIGHT_MAX;
    if (qmax_lin >= sat_hi) return 0u;
    hdr_u32 span = sat_hi - sat_lo;
    hdr_u32 rem  = sat_hi - qmax_lin;
    return (hdr_u32)(((hdr_u64)rem * (hdr_u64)HDR_WEIGHT_MAX + (hdr_u64)(span >> 1u)) / (hdr_u64)span);
}

/*
 * Soft anti-ghosting reliability multiplier in [0 .. 256]:
 *   diff <= tol      -> 256 (100% consistent)
 *   diff >= 2 * tol  ->   0 (moving subject / ghost rejected)
 *   linear transition in (tol, 2 * tol) to prevent halo edges.
 */
static inline hdr_u32 hdr_ghost_weight(hdr_u32 diff, hdr_u32 tol) {
    if (diff <= tol) return 256u;
    hdr_u32 hi = tol << 1u;
    if (diff >= hi || tol == 0u) return 0u;
    return (hdr_u32)((((hdr_u64)(hi - diff)) << 8u) / (hdr_u64)tol);
}

hdr_u32 hdr_merge_band_u14_to_u16(const struct hdr_merge_cfg *cfg,
                                  const hdr_u16 *const *src_frames,
                                  const struct hdr_shift *shifts,
                                  hdr_u32 y_start,
                                  hdr_u32 band_h,
                                  hdr_u16 *dst_u16,
                                  struct hdr_merge_stats *stats_inout)
{
    if (!cfg || !src_frames || !dst_u16) return HDR_ERR_BAD_ARG;

    hdr_u32 sat_lo = 0u, sat_hi = 0u, scale_q8 = 0u, read_tol = 0u, rel_shift = 0u;
    hdr_u32 rc = hdr_cfg_validate(cfg, &sat_lo, &sat_hi, &scale_q8, &read_tol, &rel_shift);
    if (rc != HDR_OK) return rc;

    if (band_h == 0u || (y_start & 1u) != 0u || (band_h & 1u) != 0u ||
        y_start + band_h > cfg->height) {
        return HDR_ERR_BAD_DIMS;
    }

    hdr_i32 dx[HDR_MAX_FRAMES];
    hdr_i32 dy[HDR_MAX_FRAMES];
    for (hdr_u32 k = 0u; k < cfg->n_frames; k++) {
        if (!src_frames[k]) return HDR_ERR_BAD_ARG;
        if (shifts) {
            if ((shifts[k].dx & 1) != 0 || (shifts[k].dy & 1) != 0) {
                return HDR_ERR_BAD_SHIFT;
            }
            dx[k] = shifts[k].dx;
            dy[k] = shifts[k].dy;
        } else {
            dx[k] = 0;
            dy[k] = 0;
        }
    }

    hdr_u32 w = cfg->width;
    hdr_u32 h = cfg->height;
    hdr_u32 bl = cfg->black_level;
    hdr_u32 n  = cfg->n_frames;
    hdr_u32 max_even_x = w - 2u;
    hdr_u32 max_even_y = h - 2u;

    /*
     * Precompute SNR-optimal relative exposure scale in Q4:
     *   snr_gain[k] = exp_ratio_q8[k] >> 4  (16 for 1x, 64 for 4x, 256 for 16x)
     * Ensures photon-rich longer exposures dominate shadows with 100% integer math
     * and zero 64-bit accumulator overflow.
     */
    hdr_u32 snr_gain[HDR_MAX_FRAMES];
    for (hdr_u32 k = 0u; k < n; k++) {
        hdr_u32 g = cfg->exp_ratio_q8[k] >> 4u;
        snr_gain[k] = (g == 0u) ? 1u : g;
    }

    hdr_u64 quads = 0ULL;
    hdr_u64 hl_fb = 0ULL;
    hdr_u64 gh_rej = 0ULL;
    hdr_u32 out_min = HDR_OUT_WHITE_16B;
    hdr_u32 out_max = 0u;
    if (stats_inout && stats_inout->quads_processed > 0ULL) {
        out_min = stats_inout->out_min;
        out_max = stats_inout->out_max;
    }

    for (hdr_u32 by = 0u; by < band_h; by += 2u) {
        hdr_u32 gy = y_start + by;
        hdr_u32 sy[HDR_MAX_FRAMES];
        for (hdr_u32 k = 0u; k < n; k++) {
            sy[k] = hdr_clamp_even((hdr_i32)gy + dy[k], max_even_y);
        }

        hdr_u16 *dst_r0 = dst_u16 + (hdr_u64)by * (hdr_u64)w;
        hdr_u16 *dst_r1 = dst_r0 + w;

        for (hdr_u32 x = 0u; x < w; x += 2u) {
            hdr_u32 L[HDR_MAX_FRAMES][4] = {{0}};
            hdr_u32 qmax_lin[HDR_MAX_FRAMES] = {0};
            hdr_u32 qsum_L[HDR_MAX_FRAMES] = {0};
            hdr_u32 taper[HDR_MAX_FRAMES] = {0};
            hdr_u32 weight[HDR_MAX_FRAMES] = {0};

            /* Step 1: Load 2x2 Bayer quad per shot, linearize to 16-bit radiance & measure quad max. */
            for (hdr_u32 k = 0u; k < n; k++) {
                hdr_u32 sx = hdr_clamp_even((hdr_i32)x + dx[k], max_even_x);
                const hdr_u16 *r0 = src_frames[k] + (hdr_u64)sy[k] * (hdr_u64)w + sx;
                const hdr_u16 *r1 = r0 + w;

                hdr_u32 v0 = ((hdr_u32)r0[0] > bl) ? ((hdr_u32)r0[0] - bl) : 0u;
                hdr_u32 v1 = ((hdr_u32)r0[1] > bl) ? ((hdr_u32)r0[1] - bl) : 0u;
                hdr_u32 v2 = ((hdr_u32)r1[0] > bl) ? ((hdr_u32)r1[0] - bl) : 0u;
                hdr_u32 v3 = ((hdr_u32)r1[1] > bl) ? ((hdr_u32)r1[1] - bl) : 0u;

                qmax_lin[k] = hdr_u32_max4(v0, v1, v2, v3);

                hdr_u32 rk = cfg->exp_ratio_q8[k];
                hdr_u32 half_rk = rk >> 1u;
                hdr_u32 l0 = (hdr_u32)(((hdr_u64)v0 * (hdr_u64)scale_q8 + (hdr_u64)half_rk) / (hdr_u64)rk);
                hdr_u32 l1 = (hdr_u32)(((hdr_u64)v1 * (hdr_u64)scale_q8 + (hdr_u64)half_rk) / (hdr_u64)rk);
                hdr_u32 l2 = (hdr_u32)(((hdr_u64)v2 * (hdr_u64)scale_q8 + (hdr_u64)half_rk) / (hdr_u64)rk);
                hdr_u32 l3 = (hdr_u32)(((hdr_u64)v3 * (hdr_u64)scale_q8 + (hdr_u64)half_rk) / (hdr_u64)rk);

                if (l0 > HDR_OUT_WHITE_16B) l0 = HDR_OUT_WHITE_16B;
                if (l1 > HDR_OUT_WHITE_16B) l1 = HDR_OUT_WHITE_16B;
                if (l2 > HDR_OUT_WHITE_16B) l2 = HDR_OUT_WHITE_16B;
                if (l3 > HDR_OUT_WHITE_16B) l3 = HDR_OUT_WHITE_16B;

                L[k][0] = l0;
                L[k][1] = l1;
                L[k][2] = l2;
                L[k][3] = l3;
                qsum_L[k] = (l0 + l1 + l2 + l3 + 2u) >> 2u;

                /*
                 * 2x2 Bayer quad-coupled highlight taper:
                 * Darkest shot (k == 0) never tapers to 0 so extreme highlights always reconstruct
                 * cleanly without zero-weight collapse or color-channel clipping mismatch.
                 */
                if (k == 0u) {
                    taper[0] = HDR_WEIGHT_MAX;
                } else {
                    taper[k] = hdr_taper_weight(qmax_lin[k], sat_lo, sat_hi);
                }
                weight[k] = taper[k] * snr_gain[k];
            }

            /* Step 2: Select ghosting reference frame (anchor_idx unless anchor is highlight-clipped). */
            hdr_u32 ref_k = (cfg->anchor_idx < n) ? cfg->anchor_idx : 0u;
            if (taper[ref_k] < (HDR_WEIGHT_MAX >> 1u)) {
                /* Anchor is entering highlight saturation -> fall back to darkest unsaturated frame. */
                ref_k = 0u;
                hl_fb++;
            }

            /* Step 3: Poisson-Gaussian moving-subject anti-ghosting on non-reference shots. */
            if (cfg->ghost_enable != 0u) {
                hdr_u32 l_ref = qsum_L[ref_k];
                hdr_u32 tol   = read_tol + (l_ref >> rel_shift);
                hdr_u32 any_rej = 0u;

                for (hdr_u32 k = 0u; k < n; k++) {
                    if (k == ref_k || weight[k] == 0u) continue;
                    /*
                     * Compare quad-mean radiance + worst single-channel deviation so colored moving
                     * objects cannot masquerade as matching luma.
                     */
                    hdr_u32 d_mean = hdr_u32_absdiff(qsum_L[k], l_ref);
                    hdr_u32 d_c0   = hdr_u32_absdiff(L[k][0], L[ref_k][0]);
                    hdr_u32 d_c1   = hdr_u32_absdiff(L[k][1], L[ref_k][1]);
                    hdr_u32 d_c2   = hdr_u32_absdiff(L[k][2], L[ref_k][2]);
                    hdr_u32 d_c3   = hdr_u32_absdiff(L[k][3], L[ref_k][3]);
                    hdr_u32 d_max  = hdr_u32_max2(d_mean, hdr_u32_max4(d_c0, d_c1, d_c2, d_c3));

                    /* Add modest quantization cushion for dark shot (k == 0) in deep shadows. */
                    hdr_u32 eff_tol = tol;
                    if (k == 0u) {
                        eff_tol += (scale_q8 >> 6u);
                    }

                    hdr_u32 gw = hdr_ghost_weight(d_max, eff_tol);
                    if (gw < 256u) {
                        any_rej = 1u;
                        weight[k] = (hdr_u32)(((hdr_u64)weight[k] * (hdr_u64)gw) >> 8u);
                    }
                }
                if (any_rej) gh_rej++;
            }

            /* Step 4: Normalize weighted fusion across the 4 photosites of the 2x2 Bayer quad. */
            hdr_u64 w_sum = 0ULL;
            for (hdr_u32 k = 0u; k < n; k++) w_sum += (hdr_u64)weight[k];
            if (w_sum == 0ULL) {
                /* Guaranteed fallback to reference frame */
                weight[ref_k] = 1u;
                w_sum = 1ULL;
            }

            hdr_u64 half_w = w_sum >> 1u;
            hdr_u16 out_q[4];
            for (hdr_u32 c = 0u; c < 4u; c++) {
                hdr_u64 acc = half_w;
                for (hdr_u32 k = 0u; k < n; k++) {
                    acc += (hdr_u64)L[k][c] * (hdr_u64)weight[k];
                }
                hdr_u32 val = (hdr_u32)(acc / w_sum);
                if (val > HDR_OUT_WHITE_16B) val = HDR_OUT_WHITE_16B;
                if (val < out_min) out_min = val;
                if (val > out_max) out_max = val;
                out_q[c] = (hdr_u16)val;
            }

            dst_r0[x]      = out_q[0];
            dst_r0[x + 1u] = out_q[1];
            dst_r1[x]      = out_q[2];
            dst_r1[x + 1u] = out_q[3];
            quads++;
        }
    }

    if (stats_inout) {
        stats_inout->quads_processed          += quads;
        stats_inout->highlight_fallback_quads += hl_fb;
        stats_inout->ghost_rejected_quads     += gh_rej;
        stats_inout->out_min                   = out_min;
        stats_inout->out_max                   = out_max;
        stats_inout->out_scale_q8              = scale_q8;
    }
    return HDR_OK;
}

/* =========================================================================
 * Spec-Compliant 28-Tag 16-Bit Linear CFA Adobe DNG 1.4 Header Emitter
 * ========================================================================= */
static void hdr_emit_ifd_entry(hdr_u8 *e, hdr_u16 tag, hdr_u16 type, hdr_u32 count, hdr_u32 val_or_off) {
    hdr_put_le16(e + 0u, tag);
    hdr_put_le16(e + 2u, type);
    hdr_put_le32(e + 4u, count);
    hdr_put_le32(e + 8u, val_or_off);
}

hdr_u32 hdr_dng16_build_header(const struct hdr_merge_cfg *cfg,
                               hdr_u8 *out_buf,
                               hdr_u32 out_cap,
                               hdr_u32 *hdr_len_out,
                               hdr_u32 *pixel_off_out)
{
    if (!cfg || !out_buf) return HDR_ERR_BAD_ARG;
    hdr_u32 rc = hdr_cfg_validate(cfg, 0, 0, 0, 0, 0);
    if (rc != HDR_OK) return rc;

    /*
     * Fixed-layout little-endian TIFF / Adobe DNG 1.4 header:
     *   0x000..0x007: TIFF header ("II", 42, IFD0 @ 8)
     *   0x008..0x009: Tag count = 28
     *   0x00A..0x159: 28 x 12-byte IFD entries (336 B, strictly ascending tag IDs!)
     *   0x15A..0x15D: NextIFDOffset = 0
     *   0x160..0x24F: External tag values (Make, Model, Software, ColorMatrix1, AsShotNeutral, BaselineExposure, LinearResponseLimit, UniqueCameraModel)
     *   Pixel data starts at 16-byte aligned offset 0x260 (608 bytes).
     */
    const hdr_u32 n_tags = HDR_DNG16_TAG_COUNT;
    const hdr_u32 ifd_off = 8u;
    const hdr_u32 data_off = 0x160u;

    /* Strings (NUL-terminated) */
    static const char s_make[]   = "SONY";
    static const char s_model[]  = "ILCE-7CM2";
    static const char s_soft[]   = "Project a7C II RAW HDR v1";
    static const char s_unique[] = "Sony ILCE-7CM2";

    /* Sony ILCE-7CM2 D65 ColorMatrix1 (SRATIONALs, scale 10000) */
    static const hdr_i32 cm1[9] = {
         8412, -2673,  -714,
        -4619, 12548,  2284,
         -721,  1577,  6419
    };

    hdr_u32 cur = data_off;
    hdr_u32 off_make = cur;    cur += (hdr_u32)sizeof(s_make);
    cur = (cur + 3u) & ~3u;
    hdr_u32 off_model = cur;   cur += (hdr_u32)sizeof(s_model);
    cur = (cur + 3u) & ~3u;
    hdr_u32 off_soft = cur;    cur += (hdr_u32)sizeof(s_soft);
    cur = (cur + 3u) & ~3u;
    hdr_u32 off_unique = cur;  cur += (hdr_u32)sizeof(s_unique);
    cur = (cur + 3u) & ~3u;
    hdr_u32 off_cm1 = cur;     cur += 9u * 8u; /* 72 B */
    hdr_u32 off_wb  = cur;     cur += 3u * 8u; /* 24 B */
    hdr_u32 off_be  = cur;     cur += 8u;      /* 8 B BaselineExposure SRATIONAL */
    hdr_u32 off_lrl = cur;     cur += 8u;      /* 8 B LinearResponseLimit RATIONAL */
    hdr_u32 pixel_off = (cur + 15u) & ~15u;

    if (out_cap < pixel_off || pixel_off > HDR_DNG16_HDR_CAP) {
        return HDR_ERR_BUF_SMALL;
    }

    hdr_zero_bytes(out_buf, pixel_off);

    /* TIFF Header */
    out_buf[0] = (hdr_u8)'I';
    out_buf[1] = (hdr_u8)'I';
    hdr_put_le16(out_buf + 2u, 42u);
    hdr_put_le32(out_buf + 4u, ifd_off);
    hdr_put_le16(out_buf + ifd_off, (hdr_u16)n_tags);

    hdr_u32 strip_bytes = cfg->width * cfg->height * 2u;
    hdr_u32 cfa_packed =
        ((hdr_u32)cfg->cfa_pattern[0]) |
        ((hdr_u32)cfg->cfa_pattern[1] << 8u) |
        ((hdr_u32)cfg->cfa_pattern[2] << 16u) |
        ((hdr_u32)cfg->cfa_pattern[3] << 24u);

    hdr_u8 *e = out_buf + ifd_off + 2u;
    hdr_u32 idx = 0u;

    /* Strictly ascending TIFF/DNG 1.4 tags (28 tags total) */
    hdr_emit_ifd_entry(e + 12u * idx++, 254u,   4u, 1u, 0u);                     /* NewSubfileType = 0 (Full-res) */
    hdr_emit_ifd_entry(e + 12u * idx++, 256u,   4u, 1u, cfg->width);             /* ImageWidth */
    hdr_emit_ifd_entry(e + 12u * idx++, 257u,   4u, 1u, cfg->height);            /* ImageLength */
    hdr_emit_ifd_entry(e + 12u * idx++, 258u,   3u, 1u, 16u);                    /* BitsPerSample = 16 */
    hdr_emit_ifd_entry(e + 12u * idx++, 259u,   3u, 1u, 1u);                     /* Compression = 1 (Uncompressed) */
    hdr_emit_ifd_entry(e + 12u * idx++, 262u,   3u, 1u, 32803u);                 /* Photometric = 32803 (CFA) */
    hdr_emit_ifd_entry(e + 12u * idx++, 271u,   2u, (hdr_u32)sizeof(s_make), off_make);   /* Make */
    hdr_emit_ifd_entry(e + 12u * idx++, 272u,   2u, (hdr_u32)sizeof(s_model), off_model); /* Model */
    hdr_emit_ifd_entry(e + 12u * idx++, 273u,   4u, 1u, pixel_off);              /* StripOffsets */
    hdr_emit_ifd_entry(e + 12u * idx++, 274u,   3u, 1u, 1u);                     /* Orientation = 1 */
    hdr_emit_ifd_entry(e + 12u * idx++, 277u,   3u, 1u, 1u);                     /* SamplesPerPixel = 1 */
    hdr_emit_ifd_entry(e + 12u * idx++, 278u,   4u, 1u, cfg->height);            /* RowsPerStrip */
    hdr_emit_ifd_entry(e + 12u * idx++, 279u,   4u, 1u, strip_bytes);            /* StripByteCounts */
    hdr_emit_ifd_entry(e + 12u * idx++, 284u,   3u, 1u, 1u);                     /* PlanarConfiguration = 1 */
    hdr_emit_ifd_entry(e + 12u * idx++, 305u,   2u, (hdr_u32)sizeof(s_soft), off_soft);   /* Software */
    hdr_emit_ifd_entry(e + 12u * idx++, 33421u, 3u, 2u, 0x00020002u);            /* CFARepeatPatternDim = {2,2} */
    hdr_emit_ifd_entry(e + 12u * idx++, 33422u, 1u, 4u, cfa_packed);             /* CFAPattern */
    hdr_emit_ifd_entry(e + 12u * idx++, 50706u, 1u, 4u, 0x00000401u);            /* DNGVersion = 1.4.0.0 */
    hdr_emit_ifd_entry(e + 12u * idx++, 50707u, 1u, 4u, 0x00000401u);            /* DNGBackwardVersion = 1.4.0.0 */
    hdr_emit_ifd_entry(e + 12u * idx++, 50708u, 2u, (hdr_u32)sizeof(s_unique), off_unique); /* UniqueCameraModel */
    hdr_emit_ifd_entry(e + 12u * idx++, 50710u, 1u, 3u, 0x00020100u);            /* CFAPlaneColor = {0,1,2} */
    hdr_emit_ifd_entry(e + 12u * idx++, 50711u, 3u, 1u, 1u);                     /* CFALayout = 1 (Rectangular) */
    hdr_emit_ifd_entry(e + 12u * idx++, 50714u, 4u, 1u, 0u);                     /* BlackLevel = 0 (already subtracted) */
    hdr_emit_ifd_entry(e + 12u * idx++, 50717u, 4u, 1u, HDR_OUT_WHITE_16B);      /* WhiteLevel = 65535 */
    hdr_emit_ifd_entry(e + 12u * idx++, 50721u, 10u, 9u, off_cm1);               /* ColorMatrix1 (9 SRATIONALs) */
    hdr_emit_ifd_entry(e + 12u * idx++, 50728u, 5u, 3u, off_wb);                 /* AsShotNeutral (3 RATIONALs) */
    hdr_emit_ifd_entry(e + 12u * idx++, 50730u, 10u, 1u, off_be);                /* BaselineExposure (SRATIONAL) */
    hdr_emit_ifd_entry(e + 12u * idx++, 50734u, 5u, 1u, off_lrl);                /* LinearResponseLimit = 1/1 */
    /* NextIFDOffset = 0 already zeroed */

    /* Populate out-of-line data block */
    hdr_copy_bytes(out_buf + off_make,   (const hdr_u8 *)s_make,   (hdr_u32)sizeof(s_make));
    hdr_copy_bytes(out_buf + off_model,  (const hdr_u8 *)s_model,  (hdr_u32)sizeof(s_model));
    hdr_copy_bytes(out_buf + off_soft,   (const hdr_u8 *)s_soft,   (hdr_u32)sizeof(s_soft));
    hdr_copy_bytes(out_buf + off_unique, (const hdr_u8 *)s_unique, (hdr_u32)sizeof(s_unique));

    for (hdr_u32 k = 0u; k < 9u; k++) {
        hdr_put_le32(out_buf + off_cm1 + k * 8u,      (hdr_u32)cm1[k]);
        hdr_put_le32(out_buf + off_cm1 + k * 8u + 4u, 10000u);
    }

    /* Default D65 neutral WB for Sony ILCE-7CM2 if caller left as_shot_neutral zeroed */
    static const hdr_u32 def_wb[6] = { 412u, 1000u, 1000u, 1000u, 628u, 1000u };
    for (hdr_u32 c = 0u; c < 3u; c++) {
        hdr_u32 num = cfg->as_shot_neutral[2u * c];
        hdr_u32 den = cfg->as_shot_neutral[2u * c + 1u];
        if (den == 0u) {
            num = def_wb[2u * c];
            den = def_wb[2u * c + 1u];
        }
        hdr_put_le32(out_buf + off_wb + c * 8u,      num);
        hdr_put_le32(out_buf + off_wb + c * 8u + 4u, den);
    }

    hdr_i32 be_den = (cfg->baseline_exp_den != 0) ? cfg->baseline_exp_den : 100;
    hdr_put_le32(out_buf + off_be,      (hdr_u32)cfg->baseline_exp_num);
    hdr_put_le32(out_buf + off_be + 4u, (hdr_u32)be_den);

    hdr_put_le32(out_buf + off_lrl,      1u);
    hdr_put_le32(out_buf + off_lrl + 4u, 1u);

    if (hdr_len_out)   *hdr_len_out   = pixel_off;
    if (pixel_off_out) *pixel_off_out = pixel_off;
    return HDR_OK;
}

hdr_u32 hdr_merge_frames_to_dng16(const struct hdr_merge_cfg *cfg,
                                  const hdr_u16 *const *src_frames,
                                  const struct hdr_shift *shifts,
                                  hdr_u8 *dng_out,
                                  hdr_u32 dng_cap,
                                  hdr_u32 *dng_len_out,
                                  struct hdr_merge_stats *stats_out)
{
    if (!cfg || !src_frames || !dng_out) return HDR_ERR_BAD_ARG;

    hdr_u32 hdr_len = 0u, pix_off = 0u;
    hdr_u32 rc = hdr_dng16_build_header(cfg, dng_out, dng_cap, &hdr_len, &pix_off);
    if (rc != HDR_OK) return rc;

    hdr_u64 pix_bytes = (hdr_u64)cfg->width * (hdr_u64)cfg->height * 2ULL;
    if ((hdr_u64)pix_off + pix_bytes > (hdr_u64)dng_cap) {
        return HDR_ERR_BUF_SMALL;
    }

    struct hdr_merge_stats st;
    hdr_zero_bytes((hdr_u8 *)&st, (hdr_u32)sizeof(st));

    /* Process in 64-row streaming bands identically to raw_stack_c2_v1 v3 */
    hdr_u16 *dst_pix = (hdr_u16 *)(void *)(dng_out + pix_off);
    hdr_u32 y = 0u;
    while (y < cfg->height) {
        hdr_u32 bh = cfg->height - y;
        if (bh > 64u) bh = 64u;
        rc = hdr_merge_band_u14_to_u16(cfg, src_frames, shifts, y, bh,
                                       dst_pix + (hdr_u64)y * (hdr_u64)cfg->width, &st);
        if (rc != HDR_OK) return rc;
        y += bh;
    }

    if (dng_len_out) *dng_len_out = (hdr_u32)((hdr_u64)pix_off + pix_bytes);
    if (stats_out)   hdr_copy_bytes((hdr_u8 *)stats_out, (const hdr_u8 *)&st, (hdr_u32)sizeof(st));
    return HDR_OK;
}
