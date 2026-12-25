/*
 * live_halation_neon.h — Standalone ARM64 Cortex-A53 NEON Real-Time Optical Halation
 *                        & 35mm Band-Pass Film Grain Preview Kernel (RGBA4444 Overlay).
 *
 * Pure freestanding C11 + ARMv8.0 NEON (<arm_neon.h>) DSP/graphics kernel:
 *   - Input:  320x180 (16:9) or 320x213 (3:2 OG) packed UYVY 8-bit stream
 *   - Output: 640x480 RGBA4444 overlay (R:4@[15:12], G:4@[11:8], B:4@[7:4], A:4@[3:0])
 *   - Stage A: 320x180 -> 160x90 NEON 2x2 downsample + specular extraction +
 *              2-pass iterated separable O(1)/px sliding box blur (20-40 px effective
 *              radius on 640x360 active viewport) + core attenuation + 4x4 Bayer dithered
 *              crimson-amber optical halation.
 *   - Stage B: Deterministic 128x128 band-pass 35mm halide-clump grain tile stepped at
 *              24 fps cadence, weighted by a midtone-bell luma envelope (0 in deep shadows
 *              Y < 20 and clipped highlights Y > 236) with sparse Bayer duty-cycling to
 *              overcome RGBA4444's 4-bit alpha floor.
 *   - Stage C: Straight-alpha Porter-Duff `dst_hud OVER src_fx` compositing:
 *              vectorized NEON fast-path for transparent viewport (da == 0), empty fx
 *              (sa == 0), and opaque HUD pixels (da == 0xF -> 0 bit corruption), exact
 *              scalar blend for anti-aliased HUD glyph edges (0 < da < 0xF).
 *
 * Freestanding PIC safe: 0 float, 0 libm, 0 libc heap, 0 .data/.bss/.got, 0 ADRP, 0 LSE.
 */
#ifndef LIVE_HALATION_NEON_H
#define LIVE_HALATION_NEON_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LH_SRC_W          320u
#define LH_SRC_H          180u
#define LH_HALF_W         160u
#define LH_HALF_H          90u
#define LH_OUT_W          640u
#define LH_OUT_H          480u
#define LH_ACTIVE_Y0       60u   /* 16:9 active video viewport inside 640x480 (640x360) */
#define LH_ACTIVE_H       360u
#define LH_GRAIN_SIZE     128u
#define LH_GRAIN_MASK     127u

typedef enum {
    LH_PRESET_OFF           = 0,
    LH_PRESET_HALATION_250D = 1,
    LH_PRESET_HALATION_800T = 2,
    LH_PRESET_GRAIN_250D    = 3,
    LH_PRESET_GRAIN_500T    = 4,
    LH_PRESET_CINEMA_FULL   = 5,
    LH_PRESET_CINEMA_NIGHT  = 6,
    LH_PRESET_COUNT         = 7
} lh_preset_t;

/* Convenience aliases matching menu row naming */
#define LH_PRESET_CINEMA_250D LH_PRESET_CINEMA_FULL
#define LH_PRESET_CINEMA_800T LH_PRESET_CINEMA_NIGHT

typedef struct {
    uint8_t halation_enable;  /* 0 or 1 */
    uint8_t hi_thresh;        /* specular extraction threshold (0..255), e.g. 200..215 */
    uint8_t hi_gain_q4;       /* highlight multiplier in Q4 (16 = 1.0x), e.g. 64..96 */
    uint8_t blur_radius;      /* box blur radius at 160x90 (5..10 -> 20..40 px on 640x360) */
    uint8_t halo_strength;    /* max halo alpha intensity (0..255) */
    uint8_t core_atten_lo;    /* luma above which core attenuation ramps in (e.g. 210) */
    uint8_t halo_r4;          /* 4-bit red tint (0..15), e.g. 15 */
    uint8_t halo_g4;          /* 4-bit green tint (0..15), e.g. 3..5 (crimson-amber) */
    uint8_t halo_b4;          /* 4-bit blue tint (0..15), e.g. 0 */
    uint8_t grain_enable;     /* 0 or 1 */
    uint8_t grain_strength;   /* 0..255 grain amplitude / duty cycle scale */
    uint8_t grain_duty_max;   /* 1..15 Bayer threshold cap for sparse duty cycling */
} lh_config_t;

typedef struct {
    int8_t   grain_tile[LH_GRAIN_SIZE * LH_GRAIN_SIZE];
    union {
        struct {
            uint8_t luma_160x90[LH_HALF_W * LH_HALF_H];
            uint8_t hi_160x90[LH_HALF_W * LH_HALF_H];
            uint8_t tmp_160x90[LH_HALF_W * LH_HALF_H];
        } work;
        int16_t init_raw[LH_GRAIN_SIZE * LH_GRAIN_SIZE];
    } scratch;
    uint16_t row_fx[LH_OUT_W];
    uint32_t seed;
} lh_state_t;

static inline uint16_t lh_pack_rgba4444(uint32_t r4, uint32_t g4, uint32_t b4, uint32_t a4) {
    return (uint16_t)(((r4 & 0xFu) << 12) | ((g4 & 0xFu) << 8) | ((b4 & 0xFu) << 4) | (a4 & 0xFu));
}

static inline uint32_t lh_rgba4444_r(uint16_t p) { return (uint32_t)((p >> 12) & 0xFu); }
static inline uint32_t lh_rgba4444_g(uint16_t p) { return (uint32_t)((p >>  8) & 0xFu); }
static inline uint32_t lh_rgba4444_b(uint16_t p) { return (uint32_t)((p >>  4) & 0xFu); }
static inline uint32_t lh_rgba4444_a(uint16_t p) { return (uint32_t)(p & 0xFu); }

/* Exact straight-alpha Porter-Duff `dst OVER src` in RGBA4444 space. */
uint16_t lh_composite_under_hud_rgba4444(uint16_t dst_hud, uint16_t src_fx);

/* Exact straight-alpha Porter-Duff `dst OVER src` for 32-bit ABGR8888 OffBitmap from RGBA4444 fx pixel. */
uint32_t lh_composite_under_hud_abgr8888_from_rgba4444(uint32_t dst_hud, uint16_t src_fx);

/* Vectorized row composite: dst_hud OVER src_fx for `width` RGBA4444 pixels (NEON 8px fast-path). */
void lh_composite_row_rgba4444_n(uint16_t *dst_row, const uint16_t *src_row, uint32_t width);

/* Vectorized row composite: dst_hud OVER src_fx for `width` ABGR8888 pixels from RGBA4444 fx (NEON 8px fast-path). */
void lh_composite_row_abgr8888_from_rgba4444_n(uint32_t *dst_row, const uint16_t *src_row, uint32_t width);

/* Return calibrated configuration parameters for a named preset. */
lh_config_t lh_config_for_preset(lh_preset_t preset);

/* Initialize deterministic 128x128 band-pass 35mm halide-clump grain tile. */
void lh_init(lh_state_t *st, uint32_t seed);

/*
 * Stage A1: Downsample 320x180 packed UYVY -> 160x90 luma + specular highlight map.
 * Uses ARM64 NEON vld2q_u8 / vpaddlq_u8 / vqsub_u8 / vmull_u8 on AArch64, and
 * bit-exact integer arithmetic on scalar targets.
 */
void lh_extract_highlights(
    const uint8_t *uyvy_320x180,
    uint32_t       uyvy_stride,
    uint8_t       *luma_160x90,
    uint8_t       *hi_160x90,
    uint8_t        thresh,
    uint8_t        gain_q4);

/*
 * Stage A1 (Open Gate / flexible height): Downsample 320x(src_h) packed UYVY -> 160x90
 * luma + specular highlight map (delegates directly to lh_extract_highlights when src_h == 180).
 */
void lh_extract_highlights_flex(
    const uint8_t *uyvy_src,
    uint32_t       src_h,
    uint32_t       uyvy_stride,
    uint8_t       *luma_160x90,
    uint8_t       *hi_160x90,
    uint8_t        thresh,
    uint8_t        gain_q4);

/*
 * Stage A2: 2-pass iterated separable O(1)/px sliding box blur on 160x90 map.
 * Approximates a smooth Gaussian optical halation PSF with effective 4x radius
 * (20..40 px radius / 40..80 px diameter) after upsampling to 640x360.
 */
void lh_box_blur_sep_2pass(
    uint8_t *buf_160x90,
    uint8_t *tmp_160x90,
    uint32_t radius);

/*
 * Full live preview pipeline: computes halation + 35mm grain and composites strictly
 * UNDER existing HUD pixels in overlay_640x480[60..420).
 * Leaves overlay_640x480 100% untouched when both halation_enable and grain_enable are 0.
 */
void lh_render_frame(
    lh_state_t        *st,
    const lh_config_t *cfg,
    const uint8_t     *uyvy_320x180,
    uint32_t           uyvy_stride,
    uint16_t          *overlay_640x480,
    uint32_t           frame_idx);

/*
 * Extended double-buffered surface renderer for live camera runtime:
 *   - Supports both 16:9 (src_h==180 -> out_y0=60, out_h=360) and 3:2 Open Gate
 *     (src_h==213 -> out_y0=0, out_h=480) PRC L1 UYVY inputs.
 *   - When overwrite_dst != 0, writes fresh RGBA4444 fx pixels directly into back_fb[out_y0..out_y0+out_h)
 *     (zero pre-clear overhead; bit-exact with lh_render_frame on a zeroed surface!).
 */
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
    uint32_t           overwrite_dst);

/*
 * Re-composite a pre-rendered 640x480 RGBA4444 fx surface strictly UNDER existing Sony HUD pixels
 * on the live OffBitmap (supports both fmt==1 RGBA4444 NEON fast-path and fmt==2 ABGR8888).
 */
void lh_blit_surface_under_hud(
    void           *dst_virt,
    uint32_t        bmp_w,
    uint32_t        bmp_h,
    uint32_t        rowpx,
    uint32_t        fmt,
    const uint16_t *fx_640x480,
    uint32_t        active_y0,
    uint32_t        active_h);

#ifdef __cplusplus
}
#endif

#endif /* LIVE_HALATION_NEON_H */
