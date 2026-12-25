/*
 * ghost_overlay_core.h — Wave 30 Continuity Ghost / Onion-Skin Overlay + Split-Wipe Compare
 *                        + Edge-Diff Alignment + Live Center Spot IRE / Stop Meter
 *                        (`ghost_overlay_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — Cortex-A53 ARM64 NEON
 *
 * Pure freestanding C11 + ARMv8.0 integer NEON (<arm_neon.h>):
 *   - 0 floating-point arithmetic, 0 libm, 0 libc heap, 0 ADRP, 0 ARMv8.1 LSE
 *   - 0 B AP RX cave, 0 B CP RX cave, 0 NVRAM writes, 0 NAND writes
 *   - 100% Read-Only LiveView DMA (dir == 0 hard invariant)
 *   - Porter-Duff UNDER compositing (`dst_hud OVER src_overlay`) beneath Sony HUD & Frame Guides
 */
#ifndef WAVE30_GHOST_OVERLAY_CORE_H
#define WAVE30_GHOST_OVERLAY_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  gh_u8;
typedef int8_t   gh_i8;
typedef uint16_t gh_u16;
typedef int16_t  gh_i16;
typedef uint32_t gh_u32;
typedef int32_t  gh_i32;
#ifndef HOST_TEST
typedef unsigned long      gh_u64;
#else
typedef unsigned long long gh_u64;
#endif

/* UXMB v1 toast bus source ID for ghost_overlay_c2_v1 */
#ifndef UX_SRC_GHOST
#define UX_SRC_GHOST          26u
#endif

/* Peer ABI magic & header constants (0-cave OffBitmap peer hook at hdr.e_hook @ +0x34) */
#define GHOST_MAGIC           0x54534847u /* 'GHST' */
#define GHOST_VERSION         1u
#define GHOST_NROWS           7u

/* Source PRC L1 UYVY bounds (320x180 16:9 or 320x213 3:2 Open Gate, max 320x224) */
#define GHOST_SRC_W           320u
#define GHOST_SRC_MAX_H       224u
#define GHOST_SRC_MAX_STRIDE  768u
#define GHOST_UYVY_BUF_BYTES  (GHOST_SRC_MAX_H * GHOST_SRC_MAX_STRIDE) /* 172,032 B */
#define GHOST_PLANE_BYTES     (GHOST_SRC_W * GHOST_SRC_MAX_H)          /*  71,680 B */

/* Double-buffered overlay surface: 640x240 RGBA4444 (1x H x 2x V -> 640x480 OffBitmap)
 * Keeps full scratch strictly < 1.15 MB (< 1.5 MB hard budget) while preserving 100% of
 * PRC L1 vertical resolution (240 >= 213) and exact 2 px horizontal Split-Wipe hairline! */
#define GHOST_OUT_W           640u
#define GHOST_OUT_H           480u
#define GHOST_HALF_OUT_H      240u
#define GHOST_ACTIVE_Y0_240   30u  /* 16:9 EVF letterbox in 640x240 -> [30..210) -> [60..420) on 4:3 EVF */
#define GHOST_ACTIVE_H_240    180u
#define GHOST_ACTIVE_Y0_480   60u
#define GHOST_ACTIVE_H_480    360u
#define GHOST_LCD169_Y0_240   19u  /* 16:9 exact Sony VDF LCD band -> [19..221) -> [38..442) on 3:2 LCD */
#define GHOST_LCD169_H_240    202u
#define GHOST_LCD240_Y0_240   45u  /* 2.40:1 CinemaScope on 3:2 LCD -> [45..195) -> [90..390) */
#define GHOST_LCD240_H_240    150u
#define GHOST_EVF240_Y0_240   53u  /* 2.40:1 CinemaScope on 4:3 EVF -> [53..187) -> [106..374) */
#define GHOST_EVF240_H_240    134u
#define GHOST_EVF32_Y0_240    13u  /* 3:2 Open Gate / Stills on 4:3 EVF -> [13..227) -> [26..454) */
#define GHOST_EVF32_H_240     214u

/* Wave 33.2 Round 3B: Resolve active 640x240 vertical band matching Open Gate / Stills / 16:9 / 2.4:1!
 * On ILCE-7CM2 Ver. 2.01, PRC L1 `valid_h` can remain 180 even in 3:2 Open Gate or Stills (3:2),
 * so we determine full-frame flush [0..240) from (sm, og_mode, sid, src_h):
 *   - Stills (sm==2), Open Gate 3:2 (og_mode 1,2), PAL 4:3 (og_mode 6), or src_h>=200:
 *       3:2 LCD -> [0..240) (y=0..479, 100% FLUSH top-to-bottom!)
 *       4:3 EVF -> [0..240) for 4:3 PAL, [13..227) for 3:2
 *   - 2.40:1 CinemaScope (og_mode 3,4,5,7): [45..195) LCD / [53..187) EVF
 *   - Stock 16:9 Movie (sm==3, og_mode==0, src_h<200): [19..221) LCD / [30..210) EVF */
static inline void ghost_resolve_active_band(
    gh_u32 sm, gh_u32 og_mode, gh_u32 sid, gh_u32 src_h,
    gh_u32 *out_y0, gh_u32 *out_h)
{
    int is_evf = ((sid < 32u && (((0x01002412u >> sid) & 1u) != 0u)) || sid == 226u) ? 1 : 0;
    if (og_mode == 6u) {
        *out_y0 = 0u;
        *out_h  = GHOST_HALF_OUT_H;
        return;
    }
    if (sm == 2u || og_mode == 1u || og_mode == 2u || src_h >= 200u) {
        *out_y0 = is_evf ? GHOST_EVF32_Y0_240 : 0u;
        *out_h  = is_evf ? GHOST_EVF32_H_240  : GHOST_HALF_OUT_H;
        return;
    }
    if ((og_mode >= 3u && og_mode <= 5u) || og_mode == 7u) {
        *out_y0 = is_evf ? GHOST_EVF240_Y0_240 : GHOST_LCD240_Y0_240;
        *out_h  = is_evf ? GHOST_EVF240_H_240  : GHOST_LCD240_H_240;
        return;
    }
    *out_y0 = is_evf ? GHOST_ACTIVE_Y0_240 : GHOST_LCD169_Y0_240;
    *out_h  = is_evf ? GHOST_ACTIVE_H_240  : GHOST_LCD169_H_240;
}

/* Crisp 2 px warm gold Split-Wipe center hairline divider (RGBA4444: R=15, G=15, B=12, A=10) */
#define GHOST_DIVIDER_RGBA4444 0xFFCAu

/* Edge-Diff noise deadzone (<= 6 counts treated as exact 0-error pure black 0x000F) */
#define GHOST_EDGE_DEADZONE   6u
#define GHOST_BLACK_RGBA4444  0x000Fu

/* Spot IRE + Stop constants (16x16 center spot on 320xH PRC L1 -> 32x32 reticle on 640x480) */
#define GHOST_SPOT_BOX        16u
#define GHOST_SLOG3_CLIP_IRE  94u
#define GHOST_SLOG3_CLIP_RGB  245u
#define GHOST_STOP_MIN_X10    (-40) /* -4.0 EV */
#define GHOST_STOP_MAX_X10    50    /* +5.0 EV */

/* 7 Instant Cinema Modes (matches 7 exclusive iconless menu rows 0..6) */
typedef enum {
    GHOST_MODE_OFF            = 0,
    GHOST_MODE_GRAB_REF       = 1,
    GHOST_MODE_ONION_30       = 2,
    GHOST_MODE_ONION_50       = 3,
    GHOST_MODE_SPLIT_WIPE_50  = 4,
    GHOST_MODE_EDGE_DIFF      = 5,
    GHOST_MODE_SPOT_IRE_STOP  = 6,
    GHOST_MODE_COUNT          = 7
} ghost_mode_t;

/* Real-time center 16x16 spot meter reading (pure integer fixed-point, 0 FP) */
typedef struct {
    gh_u32 valid;         /* 1 once a live frame has been metered */
    gh_u32 mean_y;        /* 0..255 mean 8-bit luma over center 16x16 */
    gh_u32 mean_r;        /* 0..255 mean 8-bit R */
    gh_u32 mean_g;        /* 0..255 mean 8-bit G */
    gh_u32 mean_b;        /* 0..255 mean 8-bit B */
    gh_u32 peak_y;        /* 0..255 peak luma in center 16x16 */
    gh_u32 peak_rgb;      /* 0..255 peak R/G/B channel in center 16x16 */
    gh_u32 ire;           /* 0..109% broadcast/S-Log3 IRE */
    gh_u32 peak_ire;      /* 0..109% peak IRE in 16x16 box */
    gh_i32 stop_x10;      /* -40..+50 tenths of EV vs S-Log3 41% middle grey (0.0 ST) */
    gh_u32 clip;          /* 1 if ire >= 94 or peak_ire >= 94 or peak_rgb >= 245 */
    gh_u32 seq;           /* monotonic update sequence */
    char   pill_text[36]; /* e.g. "SPOT 41 IRE · 0.0 ST" or "SPOT 94 IRE · +5.0 ST CLIP!" */
} ghost_spot_meter_t;

/* Edge-Diff real-time alignment telemetry */
typedef struct {
    gh_u32 total_sad;     /* sum of |Live_Y - Ref_Y| across active frame */
    gh_u32 mean_diff_x10; /* tenths of luma count mean abs diff (0 = 100.0% exact alignment) */
    gh_u32 divergent_px;  /* count of pixels exceeding GHOST_EDGE_DEADZONE */
    gh_u32 total_px;      /* total evaluated pixels */
} ghost_edge_stats_t;

/* Bounded < 1.5 MB lazy anonymous mmap scratch (~1.14 MB = 1,144,832 B).
 * Mapped ONLY when mode != 0 and cleanly unmapped (mmap_live == 0) on Off or Put-Back! */
typedef struct {
    gh_u8  live_uyvy[GHOST_UYVY_BUF_BYTES]; /* 172,032 B */
    gh_u8  ref_r[GHOST_PLANE_BYTES];        /*  71,680 B */
    gh_u8  ref_g[GHOST_PLANE_BYTES];        /*  71,680 B */
    gh_u8  ref_b[GHOST_PLANE_BYTES];        /*  71,680 B */
    gh_u8  ref_y[GHOST_PLANE_BYTES];        /*  71,680 B */
    gh_u8  live_y[GHOST_PLANE_BYTES];       /*  71,680 B */
    gh_u16 fb[2][GHOST_OUT_W * GHOST_HALF_OUT_H]; /* 614,400 B (2 x 640 x 240 RGBA4444) */
} ghost_scratch_t;

_Static_assert(sizeof(ghost_scratch_t) < 1500000u, "ghost_scratch_t must stay strictly under 1.5 MB");

static inline gh_u16 ghost_pack_rgba4444(gh_u32 r4, gh_u32 g4, gh_u32 b4, gh_u32 a4) {
    return (gh_u16)(((r4 & 0xFu) << 12u) | ((g4 & 0xFu) << 8u) | ((b4 & 0xFu) << 4u) | (a4 & 0xFu));
}

static inline gh_u32 ghost_rgba4444_r(gh_u16 p) { return (gh_u32)((p >> 12u) & 0xFu); }
static inline gh_u32 ghost_rgba4444_g(gh_u16 p) { return (gh_u32)((p >>  8u) & 0xFu); }
static inline gh_u32 ghost_rgba4444_b(gh_u16 p) { return (gh_u32)((p >>  4u) & 0xFu); }
static inline gh_u32 ghost_rgba4444_a(gh_u16 p) { return (gh_u32)(p & 0xFu); }

/* 8-bit extended video luma (16=0% IRE, 106=41% IRE, 222=94% IRE, 235=100% IRE, 255=109% IRE) -> IRE 0..109 */
gh_u32 ghost_y8_to_ire(gh_u32 y8);

/* Pure fixed-point Sony S-Log3 LUT: IRE 0..109 -> stop_x10 in [-40..+50] (exact 41% IRE == 0 -> 0.0 ST) */
gh_i32 ghost_slog3_ire_to_stop_x10(gh_u32 ire);

/* Format bottom-center Spot IRE HUD string: "SPOT 41 IRE * 0.0 ST" (+ " CLIP!" when clip != 0) */
void ghost_format_spot_pill_text(gh_u32 ire, gh_i32 stop_x10, gh_u32 clip, char out_text[36]);

/* Decode 320 x src_h packed UYVY8 into planar 8-bit R, G, B, Y (NEON + bit-exact scalar). */
void ghost_uyvy_decode_planar(
    const gh_u8 *uyvy, gh_u32 src_h, gh_u32 stride,
    gh_u8 *out_r, gh_u8 *out_g, gh_u8 *out_b, gh_u8 *out_y);

/* Fast-path luma-only extraction from 320 x src_h packed UYVY8 (NEON vld2q_u8 + bit-exact scalar). */
void ghost_extract_luma_only(
    const gh_u8 *uyvy, gh_u32 src_h, gh_u32 stride,
    gh_u8 *out_y);

/* Pure integer ARM64 NEON alpha-blend: out[i] = (ref[i] * alpha_q8 + live[i] * (256 - alpha_q8) + 128) >> 8. */
void ghost_neon_alpha_blend_u8(
    const gh_u8 *ref_buf, const gh_u8 *live_buf, gh_u8 *out_buf,
    gh_u32 count, gh_u32 alpha_q8);

/* Render Onion Skin 30% (alpha_pct==30) or 50% (alpha_pct==50) into 640x240 RGBA4444 surface. */
void ghost_render_onion_240(
    const gh_u8 *ref_r, const gh_u8 *ref_g, const gh_u8 *ref_b,
    gh_u32 ref_h, gh_u32 alpha_pct,
    gh_u16 *out_640x240, gh_u32 out_y0, gh_u32 out_h);

/* Render Split Wipe 50/50 into 640x240 RGBA4444 surface:
 *   x < 319: opaque Reference Frame RGB444 (A=15)
 *   x = 319..320: crisp 2 px warm gold hairline divider (0xFFCA)
 *   x >= 321: transparent 0x0000 (live hardware camera video) */
void ghost_render_split_wipe_240(
    const gh_u8 *ref_r, const gh_u8 *ref_g, const gh_u8 *ref_b,
    gh_u32 ref_h,
    gh_u16 *out_640x240, gh_u32 out_y0, gh_u32 out_h);

/* Render Edge-Diff Alignment heatmap via ARM64 NEON `uabd` (`vabdq_u8`) into 640x240 RGBA4444:
 *   |Live - Ref| <= deadzone -> pure black (0x000F)
 *   Live > Ref -> glowing warm amber; Ref > Live -> glowing electric cyan. */
void ghost_render_edge_diff_240(
    const gh_u8 *live_y, const gh_u8 *ref_y,
    gh_u32 src_h,
    gh_u16 *out_640x240, gh_u32 out_y0, gh_u32 out_h,
    ghost_edge_stats_t *out_stats);

/* Real-time center 16x16 ARM64 NEON luma/RGB spot meter (0 FP-arith!). */
void ghost_measure_spot_16x16(
    const gh_u8 *live_uyvy, gh_u32 src_h, gh_u32 stride,
    ghost_spot_meter_t *out_spot);

/* Exact straight-alpha Porter-Duff `dst_hud OVER src_fx` (16-bit RGBA4444 & 32-bit ABGR8888). */
gh_u16 ghost_composite_under_hud_rgba4444(gh_u16 dst_hud, gh_u16 src_fx);
gh_u32 ghost_composite_under_hud_abgr8888_from_rgba4444(gh_u32 dst_hud, gh_u16 src_fx);

/* Vectorized 8-px ARM64 NEON row composite: dst_hud OVER src_fx (0 corruption on opaque HUD!). */
void ghost_composite_row_under_hud_n(gh_u16 *dst_row, const gh_u16 *src_row, gh_u32 width);

/* Blit 640x240 RGBA4444 overlay -> 640x480 (or scaled) OffBitmap strictly UNDER Sony HUD (1x2 V). */
void ghost_blit_240_to_offbmp_under_hud(
    void *dst_virt, gh_u32 bmp_w, gh_u32 bmp_h, gh_u32 rowpx, gh_u32 fmt,
    const gh_u16 *src_640x240, gh_u32 active_y0_240, gh_u32 active_h_240);

/* Render native 640x480 crisp center 32x32 corner-bracket reticle + bottom-center Spot IRE pill
 * (`SPOT 41 IRE · 0.0 ST` / `CLIP!`), composited strictly UNDER opaque Sony HUD! */
void ghost_draw_spot_hud_offbmp(
    void *dst_virt, gh_u32 bmp_w, gh_u32 bmp_h, gh_u32 rowpx, gh_u32 fmt,
    const ghost_spot_meter_t *spot);

/* Format binary PPM ("P6\n<W> <H>\n255\n") header into out_hdr, returning exact byte length. */
gh_u32 ghost_format_ppm_header(gh_u32 w, gh_u32 h, char out_hdr[32]);

#ifdef __cplusplus
}
#endif

#endif /* WAVE30_GHOST_OVERLAY_CORE_H */
