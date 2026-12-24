/*
 * nd_acutance_core.h — Wave 32 Smart ND Filter Advisor & Local Acutance Micro-Sharpness Gauge
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Designed to fold cleanly into existing Cinema Lab HUD modules (ZERO new menus,
 * ZERO NVRAM/NAND writes, ZERO paid licenses, 100% volatile RAM-only).
 *
 * Strict Freestanding Invariants:
 *   - Pure integer / fixed-point C11 (0 FP, 0 SIMD/NEON, 0 libm, 0 libc, 0 malloc)
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 mutable globals, 0 .data/.bss/.got
 *   - Porter-Duff UNDER compositing (dst_hud OVER src_hud) strictly within y = 48..431
 *     on 640x480 LiveView OffBitmap buffers (0 px overlap with Sony top/bottom bars!)
 */
#ifndef WAVE32_ND_ACUTANCE_CORE_H
#define WAVE32_ND_ACUTANCE_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  na_u8;
typedef int8_t   na_i8;
typedef uint16_t na_u16;
typedef int16_t  na_i16;
typedef uint32_t na_u32;
typedef int32_t  na_i32;
typedef uint64_t na_u64;
typedef int64_t  na_i64;

/* Safe OSD layout bounds on 640x480 Sony OffBitmap (0 px on y < 48 or y >= 432) */
#define ND_ACUTANCE_SAFE_Y_MIN   48u
#define ND_ACUTANCE_SAFE_Y_MAX   432u  /* exclusive: valid y in [48..431] */
#define ND_HUD_STR_CAP           64u
#define ACUTANCE_HUD_STR_CAP     48u
#define ACUTANCE_DEFAULT_BOX_W   64u
#define ACUTANCE_DEFAULT_BOX_H   64u
#define ACUTANCE_PEAK_LOCK_PCT   95u   /* >= 95% of tracked peak -> emerald focus lock */

/* =========================================================================
 * 1. Smart ND Filter Advisor (Zero-Clutter 1-Line Optical Helper)
 * ========================================================================= */
typedef struct {
    na_i32 ev_over_x10;         /* Current overexposure in 0.1 EV (+42 = +4.2 EV over)           */
    na_u16 cur_fstop_x10;       /* Current lens aperture * 10 (e.g. 56 = f/5.6, 14 = f/1.4)      */
    na_u16 target_fstop_x10;    /* Desired cinema aperture * 10 (e.g. 14 = f/1.4, 28 = f/2.8)    */
    na_u32 cur_shutter_den_x10; /* Optional current shutter den * 10 (e.g. 10000 = 1/1000s; 0=locked) */
    na_u16 fps_x10;             /* Frame rate * 10 (e.g. 240=24p, 300=30p, 600=60p; 0=ignored)   */
    na_u8  shutter_180_lock;    /* 1 = enforce 180-deg shutter rule (1 / (2 * fps))              */
    na_u8  pad;
} nd_advisor_input_t;

typedef struct {
    na_u32 valid;               /* 1 if calculation succeeded                                    */
    na_u32 nd_factor;           /* Optical ND factor: 1, 2, 4, 8, 16, 32, 64, 128, or 1000       */
    na_u32 nd_stops;            /* Discrete optical stops: 0, 1, 2, 3, 4, 5, 6, 7, or 10         */
    na_u32 nd_od_x10;           /* Optical Density * 10 (0, 3, 6, 9, 12, 15, 18, 21, 30)         */
    na_i32 total_ev_req_x10;    /* Total excess light requiring attenuation (0.1 EV)             */
    na_i32 residual_ev_x10;     /* Residual EV after installing recommended ND (0.1 EV)          */
    na_u16 residual_fstop_x10;  /* Exact aperture * 10 to zero residual EV (e.g. 15 = f/1.5)     */
    na_u16 target_shutter_x10;  /* Locked 180-deg shutter denominator * 10 (e.g. 480 = 1/48.0 s) */
    char   nd_label[20];        /* Exact filter tag e.g. "ND16 (4-STOP)", "ND1000 (10-STOP)"     */
    char   hud_str[ND_HUD_STR_CAP]; /* Crisp 1-line HUD readout                                  */
} nd_advisor_result_t;

/* Compute exact optical ND density + residual EV & aperture in pure integer fixed-point. */
int nd_advisor_compute(const nd_advisor_input_t *in, nd_advisor_result_t *out);

/* =========================================================================
 * 2. Local Acutance / Micro-Contrast Peak Bar (Critical f/1.2 Manual Focus)
 * ========================================================================= */
typedef struct {
    na_u32 roi_x;               /* Focus box left x in UYVY source coordinates                   */
    na_u32 roi_y;               /* Focus box top y in UYVY source coordinates                    */
    na_u32 roi_w;               /* Focus box width (0 -> default 64 px centered)                 */
    na_u32 roi_h;               /* Focus box height (0 -> default 64 px centered)                */
} acutance_roi_t;

typedef struct {
    na_u32 valid;               /* 1 if ROI had sufficient local structure/contrast              */
    na_u32 raw_acutance;        /* Variance-normalized Sobel+Laplacian sharpness score (Q8)      */
    na_u32 edge_energy_mean;    /* Mean Sobel+Laplacian energy per interior pixel                */
    na_u32 luma_var_q8;         /* Local luma variance in Q8 inside focus box                    */
    na_u32 cur_pct;             /* Current sharpness % (0..100) relative to tracked peak         */
    na_u32 peak_hold_pct;       /* Decaying Peak-Hold marker % (0..100)                          */
    na_u32 peak_raw;            /* Current tracked peak raw acutance score                       */
    na_u32 at_peak;             /* 1 when cur_pct >= 95% and valid (critical f/1.2 focus lock!)  */
    na_u32 roi_x;               /* Clamped active focus box x in source coords                   */
    na_u32 roi_y;               /* Clamped active focus box y in source coords                   */
    na_u32 roi_w;               /* Clamped active focus box width                                */
    na_u32 roi_h;               /* Clamped active focus box height                               */
    char   hud_str[ACUTANCE_HUD_STR_CAP]; /* e.g. "FOCUS PEAK 98%"                               */
} acutance_sample_t;

typedef struct {
    na_u32 peak_raw;            /* Running peak raw acutance (decays gently after hold_frames)   */
    na_u32 peak_hold_pct;       /* Peak-hold marker bar % (0..100)                               */
    na_u32 hold_counter;        /* Frames remaining before peak-hold marker begins decaying      */
    na_u32 hold_frames;         /* Hold duration in frames (default 20)                          */
    na_u32 decay_step_pct;      /* Peak-hold marker decay per frame in % (default 2)             */
    na_u32 peak_decay_permille; /* Slow peak_raw decay permille/frame (default 994 = 0.6%/frame) */
    na_u32 frames_seen;         /* Monotonic sample counter                                      */
} acutance_tracker_t;

/* Initialize (or reset) an acutance peak-hold tracker with safe cinema defaults. */
void acutance_tracker_init(acutance_tracker_t *tr);

/* Measure variance-normalized integer Sobel+Laplacian acutance inside a 64x64 center
 * or custom AF ROI of a packed 8-bit UYVY PRC frame and update the decaying Peak-Hold tracker. */
int acutance_measure_uyvy_frame(
    const na_u8 *uyvy_frame,
    na_u32 src_w,
    na_u32 src_h,
    na_u32 row_stride_bytes,
    const acutance_roi_t *roi_opt,
    acutance_tracker_t *tracker,
    acutance_sample_t *out);

/* Straight-alpha Porter-Duff UNDER compositing for 16-bit RGBA4444 (R:4 G:4 B:4 A:4). */
na_u16 nd_acutance_under_rgba4444(na_u16 dst_hud, na_u16 src_px);

/* Render combined zero-bloat Smart ND Advisor 1-line pill + Local Acutance Micro-Sharpness
 * Peak Gauge Bar (with Peak-Hold needle & optional ROI corner brackets) into a 16-bit RGBA4444
 * (fmt==1) or 32-bit ABGR8888 (fmt==2) OffBitmap framebuffer.
 * Strictly clamped to safe LiveView zone y = 48..431 (0 px on y < 48 or y >= 432!).
 * Either `nd_opt` or `acu_opt` may be NULL to draw only the active helper.
 * Returns number of pixels composited. */
na_u32 nd_acutance_render_hud_offbmp(
    void *dst,
    na_u32 bw,
    na_u32 bh,
    na_u32 rowpx,
    na_u32 fmt,
    const nd_advisor_result_t *nd_opt,
    const acutance_sample_t *acu_opt,
    na_u32 src_w,
    na_u32 src_h);

#ifdef __cplusplus
}
#endif

#endif /* WAVE32_ND_ACUTANCE_CORE_H */
