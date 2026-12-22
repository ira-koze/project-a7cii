/*
 * waveform_fc_core_v4.h — Wave 23 Zero-Lag 60fps ARM64 NEON Direct-to-RGBA4444 Scope Kernels
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) Cortex-A53 ARM64 (0 B .data/.bss, 0 libm, 0 ADRP, 0 LSE)
 *
 * 100% additive over deployed `waveform_fc_core.h`:
 *   1. Single-pass 16-pixel ARM64 NEON UYVY8 -> RGBA4444 kernels for False Color, IRE Spectrum,
 *      EL Zone S-Log3, and Astro Night Red (`vld2q_u8` + monotonic `vcgeq_u8` + `vqtbl1q_u8` + `vst2q_u8`):
 *      ZERO 32-bit intermediate buffer, ZERO second RGBA4444 packing pass, ZERO scalar LUT loads,
 *      bit-exact with `wf_pack_rgba4444_from_abgr8888(fc_luma8_to_fmt(...))` for all 256 luma codes!
 *   2. Zero-division LUT + direct-to-RGBA4444 renderers for Waveform, Vectorscope, Histogram,
 *      RGB Parade, and Traffic Light (eliminating 172,800 divs/frame in Waveform & 32,768 divs/frame in Histogram!).
 *   3. Completion-synchronized AdamSequencer ring sequence/token extractor (`wf_parse_prc_adam_ring_v4`)
 *      eliminating the Ver. 2.01 `CP_PRC_CNT (0x01a69c10)` pre-completion staleness race + saving 2 CP IPCs/frame.
 *   4. Inlined 16-pixel ARM64 NEON OffBitmap `dst_hud OVER src_scope` compositor eliminating
 *      38,400 `noinline` calls & 76,800 horizontal NEON stalls per 640x480 frame!
 */
#ifndef WAVEFORM_FC_CORE_V4_H
#define WAVEFORM_FC_CORE_V4_H

#include "waveform_fc_core.h"

/* Completion-synchronized AdamSequencer ring token (replaces racy CP_PRC_CNT 0x01a69c10!).
 * `cpapp-b.bin 0x004d2454` increments CP_PRC_CNT BEFORE PRC HW completes, whereas
 * `cpapp-b.bin 0x004d22ec -> 0x004d1550 -> 0x0015dc84` writes the completed slot into
 * `0x01211c90` and advances `+0x1c0 widx` & `+0x1c8 count` strictly AFTER PRC completion! */
#define WF_PRC_ADAM_COUNT_OFF 0x1c8u

typedef struct {
    u32 widx;       /* Adam ring +0x1c0 (0..3) */
    u32 ring_count; /* Adam ring +0x1c8 (monotonic completion counter!) */
    u32 frame_seq;  /* completed slot +0x50 */
    u32 frame_id;   /* completed slot +0x58 */
    u64 y_phys;     /* completed slot level phys */
} wf_adam_frame_token_t;

/* Parse AdamSequencer 4-slot ring and also populate `out_tok` for strict completion dedup. */
wf_prc_status_t wf_parse_prc_adam_ring_v4(
    const u8 *adam_raw, u32 raw_bytes, u32 prefer_l0,
    wf_prc_desc_t *out_desc, wf_adam_frame_token_t *out_tok);

/* Returns 1 iff `a` and `b` represent the exact same completed Adam PRC frame (skip redraw!). */
static inline u32 wf_adam_token_equal(const wf_adam_frame_token_t *a, const wf_adam_frame_token_t *b) {
    return (a->widx == b->widx &&
            a->ring_count == b->ring_count &&
            a->frame_seq == b->frame_seq &&
            a->frame_id == b->frame_id &&
            a->y_phys == b->y_phys) ? 1u : 0u;
}

/* Single-pass 16-pixel ARM64 NEON UYVY8 -> direct 16-bit RGBA4444 (bit-exact with v3 ABGR8888->RGBA4444!).
 * Supports 1:1 horizontal (dst_w == src_w), 2x horizontal (dst_w == src_w * 2), and generic scaling. */
void fc_render_uyvy8_to_rgba4444_v4(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    u32 dst_w, u32 dst_h, fc_profile_t profile, u8 alpha,
    u16 *out_rgba4444);

/* Zero-division direct-to-RGBA4444 Luma Waveform (256x128 u16, 0 integer divs in pixel loop!). */
void wf_render_uyvy8_waveform_to_rgba4444_v4(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides,
    u8 *density_256x128, u16 *out_256x128);

/* Zero-division direct-to-RGBA4444 Chroma Vectorscope (160x160 u16, 0 integer divs in pixel loop!). */
void wf_render_uyvy8_vectorscope_to_rgba4444_v4(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    u8 *density_160x160, u16 *out_160x160);

/* Zero-division direct-to-RGBA4444 Luma Histogram (256x128 u16, hoists col_h out of wy loop!). */
void wf_render_uyvy8_histogram_to_rgba4444_v4(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides,
    u32 *bins_256, u16 *out_256x128);

/* Direct-to-RGBA4444 3-Channel RGB Parade (256x128 u16) + optional NEON Traffic-Light stats. */
void wf_render_uyvy8_rgb_parade_to_rgba4444_v4(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides,
    u8 *density_32k, u16 *out_256x128, wf_traffic_stats_t *out_stats);

/* Direct-to-RGBA4444 Traffic Light standalone (96x22 u16) & docked top strip (256x24 u16). */
void wf_render_traffic_light_to_rgba4444_v4(
    const wf_traffic_stats_t *st, u16 *out_96x22);
void wf_stamp_docked_traffic_top_rgba4444_v4(
    const wf_traffic_stats_t *st, u16 *out_256x152);

/* Ultra-fast 16-pixel ARM64 NEON `dst_hud OVER src_scope` full-field RGBA4444 OffBitmap blit:
 * - Zero `noinline` per-8px call overhead, zero per-chunk `vminvq`/`vmaxvq` pipeline stalls!
 * - Skips pure-transparent 16-pixel spans (0 OffBitmap bus reads/writes in neutral midtones!).
 * - Handles 1:1 + 2x vertical (640x240 -> 640x480) and 2x horizontal + 2x vertical (320x240 -> 640x480) directly! */
void fc_blit_rgba4444_1x2_under_hud_v4(
    u16 *dst16, u32 rowpx, u32 vx, u32 vy,
    const u16 *src16, u32 sw, u32 sh);

void fc_blit_rgba4444_2x2_under_hud_v4(
    u16 *dst16, u32 rowpx, u32 vx, u32 vy,
    const u16 *src16, u32 sw, u32 sh);

#endif /* WAVEFORM_FC_CORE_V4_H */
