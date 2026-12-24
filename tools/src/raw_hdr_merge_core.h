/*
 * raw_hdr_merge_core.h — Freestanding Pure-Integer 14-Bit Linear RAW HDR Bracket Merge Kernel
 *                        (3-Shot AE Bracket -> 16-Bit Linear CFA HDR Adobe DNG 1.4)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — ready to plug into raw_stack_c2_v1 v3.
 *
 * Design Guarantees:
 *   - 100% pure-integer C99 (ZERO floating-point arithmetic, ZERO libc heap/malloc).
 *   - 2x2 Bayer quad-synchronized highlight saturation taper (ZERO magenta highlight tint).
 *   - Inverse-variance SNR-weighted radiance fusion in Q8/Q12 fixed point across 2 or 3 shots.
 *   - Poisson-Gaussian moving-subject anti-ghosting anchored to middle exposure (with highlight
 *     fallback to darkest shot so clipped highlights never falsely reject valid dark-shot detail).
 *   - Streaming band-based processing (even-aligned strips, zero full-frame heap allocation).
 *   - Emits spec-compliant 28-tag 16-bit Linear CFA Adobe DNG 1.4 headers with BaselineExposure.
 *   - 100% MIT open-source, volatile RAM-only design (0 NAND, 0 NVRAM, 0 paid licenses).
 */
#ifndef RAW_HDR_MERGE_CORE_H
#define RAW_HDR_MERGE_CORE_H

#include <stdint.h>

typedef uint8_t  hdr_u8;
typedef int8_t   hdr_i8;
typedef uint16_t hdr_u16;
typedef int16_t  hdr_i16;
typedef uint32_t hdr_u32;
typedef int32_t  hdr_i32;
typedef uint64_t hdr_u64;
typedef int64_t  hdr_i64;

/* Pipeline limits & fixed-point constants */
#define HDR_MIN_FRAMES          2u
#define HDR_MAX_FRAMES          3u
#define HDR_MIN_DIM             4u
#define HDR_MAX_WIDTH           7040u
#define HDR_MAX_HEIGHT          4704u

#define HDR_EXP_Q8_UNIT         256u    /* 1.0x exposure ratio in Q8 */
#define HDR_EXP_Q8_MAX          32768u  /* Up to 128.0x (+7.0 EV) span */
#define HDR_WEIGHT_MAX          256u    /* Base highlight-taper weight scale */

#define HDR_DEFAULT_BLACK_14B   512u    /* IMX710 14-bit linear black level */
#define HDR_DEFAULT_WHITE_14B   16383u  /* IMX710 14-bit linear saturation */
#define HDR_OUT_WHITE_16B       65535u  /* 16-bit unsigned linear DNG output max */

#define HDR_DNG16_HDR_CAP       1024u
#define HDR_DNG16_TAG_COUNT     28u

/* Error codes */
enum hdr_err {
    HDR_OK               = 0u,
    HDR_ERR_BAD_ARG      = 1u,
    HDR_ERR_BAD_DIMS     = 2u,  /* Zero, odd, or exceeds IMX710 bounds */
    HDR_ERR_BAD_FRAMES   = 3u,  /* n_frames not in [2..3] */
    HDR_ERR_BAD_EXPOSURE = 4u,  /* Ratios must be strictly increasing, shot 0 == 256 (1.0x) */
    HDR_ERR_BAD_LEVELS   = 5u,  /* black_level >= white_level or invalid saturation ramp */
    HDR_ERR_BAD_SHIFT    = 6u,  /* Per-frame alignment shift (dx, dy) must be even (2x2 Bayer) */
    HDR_ERR_BUF_SMALL    = 7u
};

/* Per-frame Bayer alignment offset (even pixels so RGGB phase is preserved) */
struct hdr_shift {
    hdr_i32 dx; /* Must satisfy (dx & 1) == 0 */
    hdr_i32 dy; /* Must satisfy (dy & 1) == 0 */
};

/* Bracket merge configuration */
struct hdr_merge_cfg {
    hdr_u32 width;                     /* Even image width (e.g. 7008) */
    hdr_u32 height;                    /* Even image height (e.g. 4672) */
    hdr_u32 n_frames;                  /* 2 or 3 shots, sorted darkest -> brightest */
    hdr_u32 black_level;               /* Sensor black level (default 512) */
    hdr_u32 white_level;               /* Sensor white level (default 16383) */
    hdr_u32 sat_lo_lin;                /* Linear level above black where highlight taper begins (0=auto 80%) */
    hdr_u32 sat_hi_lin;                /* Linear level above black where shot weight hits 0 (0=auto 95%) */
    hdr_u32 exp_ratio_q8[HDR_MAX_FRAMES]; /* Relative linear exposure in Q8; [0] MUST be 256 (1.0x) */
    hdr_u32 anchor_idx;                /* Ghosting reference shot (typically 1 for 3-shot, 0 for 2-shot) */
    hdr_u32 ghost_enable;              /* 1 = enable Poisson-Gaussian moving-subject rejection, 0 = off */
    hdr_u32 ghost_read_tol;            /* Read-noise tolerance in 16-bit output units (0=auto 420) */
    hdr_u32 ghost_rel_shift;           /* Relative tolerance shift: tol = read_tol + (L >> shift) (0=auto 3 => 12.5%) */
    hdr_i32 baseline_exp_num;          /* DNG Tag 50730 BaselineExposure num (e.g. +200 for +2.00 EV) */
    hdr_i32 baseline_exp_den;          /* DNG Tag 50730 BaselineExposure den (default 100) */
    hdr_u8  cfa_pattern[4];            /* Default RGGB: {0, 1, 1, 2} */
    hdr_u32 as_shot_neutral[6];        /* 3 RATIONALs (num, den); 0 den -> Sony ILCE-7CM2 D65 default */
};

/* Merge telemetry counters (for HUD / diagnostics / unit verification) */
struct hdr_merge_stats {
    hdr_u64 quads_processed;           /* Total 2x2 Bayer superpixels merged */
    hdr_u64 highlight_fallback_quads;  /* Quads where brighter shots saturated & darkest shot led */
    hdr_u64 ghost_rejected_quads;      /* Quads where >=1 non-anchor shot was attenuated by anti-ghost */
    hdr_u32 out_min;                   /* Min 16-bit linear pixel written */
    hdr_u32 out_max;                   /* Max 16-bit linear pixel written */
    hdr_u32 out_scale_q8;              /* Computed darkest-shot -> 16-bit linear scale factor (Q8) */
};

/* Initialize default 3-shot -2 / 0 / +2 EV configuration for IMX710 14-bit linear RAW. */
void hdr_cfg_init_default_3shot(struct hdr_merge_cfg *cfg, hdr_u32 width, hdr_u32 height);

/* Validate configuration and resolve auto parameters (sat_lo_lin, sat_hi_lin, ghost thresholds). */
hdr_u32 hdr_cfg_validate(const struct hdr_merge_cfg *cfg,
                         hdr_u32 *out_sat_lo,
                         hdr_u32 *out_sat_hi,
                         hdr_u32 *out_scale_q8,
                         hdr_u32 *out_read_tol,
                         hdr_u32 *out_rel_shift);

/*
 * Merge one even-height streaming band (band_h rows) from 2 or 3 14-bit linear Bayer inputs
 * into a 16-bit unsigned linear CFA output band (`dst_u16`, width * band_h pixels).
 *
 * Each `src_frames[k]` points to the full (or padded) source buffer of dimensions `cfg->width x cfg->height`,
 * or to a band window when `y_start == 0 && cfg->height == band_h`. Per-frame even alignment shifts
 * `shifts[k]` (optional, NULL == zero shift) are clamped safely to frame bounds in 2-pixel Bayer steps.
 */
hdr_u32 hdr_merge_band_u14_to_u16(const struct hdr_merge_cfg *cfg,
                                  const hdr_u16 *const *src_frames,
                                  const struct hdr_shift *shifts,
                                  hdr_u32 y_start,
                                  hdr_u32 band_h,
                                  hdr_u16 *dst_u16,
                                  struct hdr_merge_stats *stats_inout);

/*
 * Emit a spec-compliant 28-tag 16-bit Linear CFA Adobe DNG 1.4 header (`BitsPerSample = 16`,
 * `BlackLevel = 0`, `WhiteLevel = 65535`, `BaselineExposure = num/den`) in strictly ascending tag order.
 */
hdr_u32 hdr_dng16_build_header(const struct hdr_merge_cfg *cfg,
                               hdr_u8 *out_buf,
                               hdr_u32 out_cap,
                               hdr_u32 *hdr_len_out,
                               hdr_u32 *pixel_off_out);

/*
 * Convenience pure-memory end-to-end 16-bit Linear HDR DNG builder (writes header + merged 16-bit CFA).
 */
hdr_u32 hdr_merge_frames_to_dng16(const struct hdr_merge_cfg *cfg,
                                  const hdr_u16 *const *src_frames,
                                  const struct hdr_shift *shifts,
                                  hdr_u8 *dng_out,
                                  hdr_u32 dng_cap,
                                  hdr_u32 *dng_len_out,
                                  struct hdr_merge_stats *stats_out);

#endif /* RAW_HDR_MERGE_CORE_H */
