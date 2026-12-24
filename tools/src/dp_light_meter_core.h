/*
 * dp_light_meter_core.h — Wave 32 Breakthrough #1:
 *                         In-Camera Dual-Spot Key-to-Fill Lighting Ratio Meter
 *                         + Live 123-deg Skin-Tone & LED Green/Magenta Tint Meter
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly freestanding integer / Q16 fixed-point C11:
 *   - 0 floating-point arithmetic, 0 FP/SIMD registers, 0 libm, 0 libc heap
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 mutable globals, 0 NVRAM writes, 0 NAND writes
 *   - 100% Read-Only LiveView PRC UYVY8 input (dir == 0 invariant)
 *   - Porter-Duff UNDER compositing (`dst_hud OVER src_meter`) strictly inside
 *     safe zone y = 48..431 (0 px overlap on Sony top bar y < 48 & bottom bar y >= 432)
 */
#ifndef WAVE32_DP_LIGHT_METER_CORE_H
#define WAVE32_DP_LIGHT_METER_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Constants & Safe-Zone Geometry
 * ========================================================================= */
#define DP_METER_MAGIC              0x4D504457u /* 'WDPM' */
#define DP_METER_VERSION            1u

#define DP_METER_Q16_ONE            65536
#define DP_METER_Q8_ONE             256
#define DP_METER_PATCH_SIZE         16u         /* 16x16 UYVY8 spot box (256 px) */

#define DP_METER_OSD_W              640u
#define DP_METER_OSD_H              480u
#define DP_METER_SAFE_Y_MIN         48u         /* Sony top bar ends at y = 47 */
#define DP_METER_SAFE_Y_MAX         431u        /* Sony bottom bar starts at y = 432 */

#define DP_METER_SLOG3_MID_IRE_X10  410u        /* 41.0% IRE = 18% middle gray (S-Log3) */
#define DP_METER_REC709_MID_IRE_X10 450u        /* 45.0% IRE = 18% middle gray (Rec.709) */
#define DP_METER_SLOG3_CLIP_IRE_X10 940u        /* 94.0% IRE S-Log3 sensor clip */
#define DP_METER_REC709_CLIP_IRE_X10 1000u      /* 100.0% IRE Rec.709 broadcast clip */

/* 123-deg Skin-Tone I-Line unit vector in Q15 (32768 = 1.0):
 *   cos(123 deg) = -0.544639035 -> -17847 / 32768 = -0.544647
 *   sin(123 deg) = +0.838670568 -> +27482 / 32768 = +0.838684
 * Perpendicular Q-Axis (213 deg = 123 + 90 deg, pointing toward Rec.709 Green):
 *   cos(213 deg) = -sin(123 deg) = -27482 / 32768
 *   sin(213 deg) = +cos(123 deg) = -17847 / 32768
 */
#define DP_SKIN_COS123_Q15          (-17847)
#define DP_SKIN_SIN123_Q15          ( 27482)
#define DP_SKIN_Q_COS_Q15           (-27482)
#define DP_SKIN_Q_SIN_Q15           (-17847)

/* Skin-tone tint classification thresholds */
#define DP_SKIN_LOW_SAT_Q8          1024u       /* < 4.0 8-bit chroma codes = NEUTRAL */
#define DP_SKIN_OK_TOL_DEG_X10      35          /* +/- 3.5 deg around 123 deg I-line */
#define DP_SKIN_STEP_DEG_X10        50          /* 5.0 deg per +1M / +1G LED gel/WB step */

/* Transfer curve selection */
typedef enum {
    DP_GAMMA_SLOG3  = 0,
    DP_GAMMA_REC709 = 1
} dp_gamma_t;

/* Skin-tone / LED green-magenta tint classes */
typedef enum {
    DP_TINT_LOW_SAT       = 0, /* Neutral / grey / desaturated (< 4.0 chroma codes) */
    DP_TINT_SKIN_OK       = 1, /* Aligned to 123 deg I-line within +/- 3.5 deg */
    DP_TINT_SHIFT_GREEN   = 2, /* Green LED cast -> recommend +<N>M Magenta shift */
    DP_TINT_SHIFT_MAGENTA = 3  /* Magenta cast -> recommend +<N>G Green shift */
} dp_tint_class_t;

/* Single 16x16 UYVY8 spot measurement (Spot A = Key, Spot B = Fill, or Live Spot) */
typedef struct {
    uint32_t valid;
    uint32_t curve;          /* dp_gamma_t */
    uint32_t cx;             /* Sample center X in UYVY pixels */
    uint32_t cy;             /* Sample center Y in UYVY pixels */
    uint32_t mean_y_q8;      /* Exact Q8 mean luma (0..65280) */
    uint32_t median_y_q8;    /* Exact Q8 median luma (0..65280) */
    uint32_t eff_y_q8;       /* Active Q8 luma used for IRE/EV (median or mean) */
    uint32_t mean_cb_q8;     /* Exact Q8 mean Cb (0..65280, neutral = 32768) */
    uint32_t mean_cr_q8;     /* Exact Q8 mean Cr (0..65280, neutral = 32768) */
    uint32_t median_cb_q8;   /* Exact Q8 median Cb */
    uint32_t median_cr_q8;   /* Exact Q8 median Cr */
    uint32_t peak_y;         /* Max 8-bit Y inside 16x16 patch */
    uint32_t min_y;          /* Min 8-bit Y inside 16x16 patch */
    uint32_t ire_x10;        /* Broadcast IRE * 10 (0..1090, e.g. 410 = 41.0%) */
    uint32_t ire_pct;        /* Rounded whole IRE % (0..109) */
    int32_t  ev_q16;         /* Signed Q16 stops vs 18% middle gray (41% S-Log3 / 45% Rec.709) */
    int32_t  ev_x10;         /* Rounded tenths of EV (e.g. +20 = +2.0 EV) */
    uint32_t clip;           /* 1 if peak or effective IRE hits clip ceiling */
} dp_spot_sample_t;

/* Dual-Spot Key-to-Fill contrast ratio calculation result */
typedef struct {
    uint32_t valid;
    uint32_t key_is_a;       /* 1 if Spot A >= Spot B (normal Key/Fill), 0 if Spot B brighter */
    int32_t  delta_ev_q16;   /* Signed Q16 EV(A) - EV(B) */
    int32_t  delta_ev_x10;   /* Rounded signed tenths of EV (e.g. +20 = +2.0 EV) */
    uint32_t abs_ev_q16;     /* |delta_ev_q16| */
    uint32_t ratio_q16;      /* Exact Q16 lighting ratio 2^|delta_ev| (65536 = 1.0:1, 262144 = 4.0:1) */
    uint32_t ratio_x10;      /* Rounded tenths of ratio (e.g. 40 = 4.0:1, 41 = 4.1:1) */
    uint32_t ratio_x100;     /* Rounded hundredths of ratio (e.g. 400 = 4.00:1) */
    char     hud_text[64];   /* e.g. "KEY 58% * FILL 41% * 4.0:1 (+2.0 EV)" */
} dp_ratio_result_t;

/* Live 123-deg Skin-Tone & Green/Magenta LED Tint analysis */
typedef struct {
    uint32_t valid;
    uint32_t tint_class;     /* dp_tint_class_t */
    int32_t  u_q8;           /* Cb - 128 in Q8 */
    int32_t  v_q8;           /* Cr - 128 in Q8 */
    int32_t  proj_i_q8;      /* Projection onto 123 deg skin-tone I-line (Q8) */
    int32_t  proj_q_q8;      /* Projection onto 213 deg Green(+)/Magenta(-) Q-axis (Q8) */
    uint32_t sat_q8;         /* Chroma radius sqrt(u^2 + v^2) in Q8 */
    int32_t  angle_err_x10;  /* Signed hue delta vs 123 deg in 0.1 deg (+ = Green, - = Magenta) */
    uint32_t gm_steps;       /* Recommended +M or +G correction steps (0..9) */
    char     hud_text[48];   /* e.g. "SKIN OK (+0.4`)" or "SHIFT GREEN -> +2M" */
} dp_skin_tint_t;

/* Complete live DP Light & Skin-Tone Meter HUD state */
typedef struct {
    uint32_t          valid;
    uint32_t          curve;       /* dp_gamma_t */
    uint32_t          show_vector; /* 1 = draw compact 123-deg mini vectorscope gauge */
    dp_spot_sample_t  live_spot;   /* Continuous live center spot */
    dp_spot_sample_t  spot_a;      /* Locked Spot A (Key) */
    dp_spot_sample_t  spot_b;      /* Locked Spot B (Fill / Shadow) */
    dp_ratio_result_t ratio;       /* Computed A/B Key-to-Fill ratio */
    dp_skin_tint_t    skin;        /* Live 123-deg skin-tone & LED tint telemetry */
} dp_meter_state_t;

/* =========================================================================
 * Core Fixed-Point Math API (0 FP, 0 SIMD, 0 malloc)
 * ========================================================================= */
uint32_t dp_isqrt_u32(uint32_t x);
int32_t  dp_atan2_deg_x10(int32_t y, int32_t x);
uint32_t dp_y8_q8_to_ire_x10(uint32_t y_q8);
int32_t  dp_y8_q8_to_ev_q16(uint32_t y_q8, dp_gamma_t curve);
int32_t  dp_ire_x10_to_ev_q16(uint32_t ire_x10, dp_gamma_t curve);
uint32_t dp_pow2_q16(int32_t ev_q16);

/* Sample a 16x16 UYVY8 patch centered at (cx, cy); use_median=1 for outlier-immune median, 0 for Q8 mean. */
int dp_meter_sample_uyvy_patch(
    const uint8_t *uyvy, uint32_t src_w, uint32_t src_h, uint32_t stride,
    uint32_t cx, uint32_t cy, dp_gamma_t curve, uint32_t use_median,
    dp_spot_sample_t *out);

/* Compute exact Key-to-Fill lighting ratio & EV stop delta between Spot A and Spot B. */
int dp_meter_compute_ratio(
    const dp_spot_sample_t *spot_a, const dp_spot_sample_t *spot_b,
    dp_ratio_result_t *out);

/* Project (Cb, Cr) in Q8 (neutral = 32768) onto 123-deg I-line & Green/Magenta Q-axis. */
void dp_meter_analyze_skin_tint(
    int32_t cb_q8, int32_t cr_q8,
    dp_skin_tint_t *out);

/* Convenience full update from a live PRC UYVY8 frame (updates live_spot, skin tint, and ratio if A&B locked). */
int dp_meter_update_live(
    dp_meter_state_t *st,
    const uint8_t *uyvy, uint32_t src_w, uint32_t src_h, uint32_t stride,
    uint32_t use_median);

/* Lock Spot A (Key) or Spot B (Fill) from current live_spot (or directly from a UYVY patch). */
void dp_meter_lock_spot_a(dp_meter_state_t *st);
void dp_meter_lock_spot_b(dp_meter_state_t *st);

/* =========================================================================
 * Porter-Duff UNDER OffBitmap HUD Renderer (fmt=1 RGBA4444, fmt=2 ABGR8888)
 * Strictly clamped to y = 48..431 (0 px on Sony top/bottom HUD bars!)
 * ========================================================================= */
uint16_t dp_under_rgba4444(uint16_t dst_hud, uint16_t src_px);
uint32_t dp_under_abgr8888(uint32_t dst_hud, uint16_t src_px);

void dp_meter_draw_hud_offbmp(
    void *dst_virt, uint32_t bmp_w, uint32_t bmp_h, uint32_t rowpx, uint32_t fmt,
    const dp_meter_state_t *st);

#ifdef __cplusplus
}
#endif

#endif /* WAVE32_DP_LIGHT_METER_CORE_H */
