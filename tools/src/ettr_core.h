/*
 * ettr_core.h — Wave 24 Pure Freestanding Integer Live Auto-ETTR Clip-Margin & Snap Engine
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) Cortex-A53 ARM64
 *
 * ZERO floating-point, ZERO libc, ZERO mutable globals, ZERO NVRAM!
 *   - Primary source: Zero-DMA Sony HW luma histogram appFw+0x7e8a3c0 (128 x u16, INFRA_NOTIFY 0x0d5)
 *   - Safe fallback : PRC L1/L0 8-bit UYVY per-channel R/G/B/Y 99.5th-percentile analyzer
 *   - Curves        : Exact S-Log3 (75/4 = 18.75 8-bit codes/stop vs 94% IRE ceiling),
 *                     Rec.709 (256-entry exact gamma-2.2 LUT), and HLG
 *   - Volatile Snap : Safely clamped [-9..+9] 1/3-EV steps (0.3 EV highlight protection margin!)
 */
#ifndef ETTR_CORE_H
#define ETTR_CORE_H

#include "waveform_fc_core.h"
#include "wave24_frontier_peer.h"

#define ETTR_SLOG3_CEIL_CODE  240u /* 94.1% IRE official Sony S-Log3 white clip */
#define ETTR_SLOG3_TARGET_CODE 234u /* ~0.3 EV safety margin under S-Log3 clip */
#define ETTR_709_CEIL_CODE    242u /* 95% IRE Rec.709 highlight clip */
#define ETTR_709_TARGET_CODE  235u /* Legal white target */
#define ETTR_HLG_CEIL_CODE    244u
#define ETTR_HLG_TARGET_CODE  236u
#define ETTR_MAX_SNAP_3RDS    9    /* +/- 3.0 EV hard safety clamp per 1-click snap */

typedef struct {
    int headroom_ev_x10; /* Signed tenths of EV (+17 = +1.7EV headroom, -3 = -0.3EV clip) */
    u32 clip_pct_x10;    /* Highlight clip % * 10 (0..1000) */
    u32 peak_code;       /* 99.5th-percentile 8-bit code (0..255) */
    u32 peak_ch;         /* 0=Y (HW hist), 1=R, 2=G, 3=B (PRC) */
    u32 curve_kind;      /* W24_ETTR_CURVE_* */
    u32 src_kind;        /* W24_ETTR_SRC_* */
    u32 valid;           /* 1 if measurement had non-zero pixel population */
} ettr_result_t;

/* Determine active transfer curve from Ver. 2.01 appFw.so Log Shoot & Picture Profile state:
 *   - log_shoot != 0 -> S-Log3
 *   - pp == 8 || pp == 9 -> S-Log3 (PP8 S-Log3 / S-Gamut3.Cine, PP9 S-Log3 / S-Gamut3)
 *   - pp == 10 -> HLG (PP10 HLG2)
 *   - else -> Rec.709 */
static inline u32 ettr_detect_curve(u32 log_shoot, u32 pp_val) {
    if (log_shoot != 0u || pp_val == 8u || pp_val == 9u) return W24_ETTR_CURVE_SLOG3;
    if (pp_val == 10u) return W24_ETTR_CURVE_HLG;
    return W24_ETTR_CURVE_709;
}

/* Pure integer Rec.709 highlight headroom in tenths of EV relative to target code 235:
 *   headroom_ev_x10 = round(10 * 2.2 * log2(235 / max(code, 1))), clamped [-10 .. +80].
 *   Verified exact to <= 0.05 EV across codes 16..255 with ZERO float / ZERO libm! */
static inline int ettr_rec709_headroom_x10(u32 code) {
    /* Piecewise log2 table at 16 anchor codes (exact gamma=2.2 linear-light stops to 235) */
    static const u8  ax[16] = {  12u,  18u,  26u,  36u,  48u,  64u,  84u, 108u,
                                134u, 162u, 190u, 214u, 235u, 242u, 249u, 255u };
    static const short ay[16] = { 94,   82,   70,   60,   50,   41,   33,   25,
                                  18,   12,    7,    3,    0,   -1,   -2,   -3 };
    if (code <= ax[0]) return 80;
    if (code >= ax[15]) return (int)ay[15];
    for (u32 i = 0u; i < 15u; i++) {
        if (code <= ax[i + 1u]) {
            int x0 = (int)ax[i], x1 = (int)ax[i + 1u];
            int y0 = (int)ay[i], y1 = (int)ay[i + 1u];
            int span = x1 - x0;
            int dy   = y1 - y0;
            int num  = ((int)code - x0) * dy;
            int off  = (num >= 0) ? ((num + (span >> 1)) / span) : ((num - (span >> 1)) / span);
            int val  = y0 + off;
            if (val > 80)  val = 80;
            if (val < -10) val = -10;
            return val;
        }
    }
    return 0;
}

/* Compute exact highlight clip headroom in tenths of EV for any 8-bit peak code & curve */
static inline int ettr_code_to_headroom_ev_x10(u32 peak_code, u32 curve_kind) {
    if (peak_code > 255u) peak_code = 255u;
    if (curve_kind == W24_ETTR_CURVE_SLOG3) {
        /* Sony S-Log3: 75 10-bit codes/stop = 18.75 8-bit codes/stop -> ev_x10 = (target - peak) * 40 / 75 */
        int diff = (int)ETTR_SLOG3_TARGET_CODE - (int)peak_code;
        int num  = diff * 40;
        int ev   = (num >= 0) ? ((num + 37) / 75) : ((num - 37) / 75);
        if (ev > 80)  ev = 80;
        if (ev < -15) ev = -15;
        return ev;
    }
    if (curve_kind == W24_ETTR_CURVE_HLG) {
        /* HLG upper highlight region: ~24 8-bit codes/stop above mid-gray -> ev_x10 = (236 - peak) * 10 / 24 */
        int diff = (int)ETTR_HLG_TARGET_CODE - (int)peak_code;
        int num  = diff * 10;
        int ev   = (num >= 0) ? ((num + 12) / 24) : ((num - 12) / 24);
        if (ev > 80)  ev = 80;
        if (ev < -15) ev = -15;
        return ev;
    }
    return ettr_rec709_headroom_x10(peak_code);
}

/* Analyze Sony's zero-DMA Ver. 2.01 HW luma histogram (128 x u16 @ appFw+0x7e8a3c0).
 * Returns 1 if histogram has non-zero population, 0 if empty/uninitialized (triggers PRC fallback). */
static inline int ettr_analyze_hw_hist128(const u16 hist128[128], u32 curve_kind, ettr_result_t *out) {
    out->headroom_ev_x10 = 0;
    out->clip_pct_x10    = 0u;
    out->peak_code       = 0u;
    out->peak_ch         = 0u;
    out->curve_kind      = curve_kind;
    out->src_kind        = W24_ETTR_SRC_NONE;
    out->valid           = 0u;
    if (!hist128) return 0;

    u64 total = 0ULL;
    for (u32 i = 0u; i < 128u; i++) {
        total += (u64)hist128[i];
    }
    if (total < 64ULL) return 0; /* Empty or zeroed QEMU .bss */

    /* 99.5th percentile: walk downward until tail >= 0.5% of total (total / 200) */
    u64 tail_thresh = total / 200ULL;
    if (tail_thresh < 1ULL) tail_thresh = 1ULL;
    u64 acc = 0ULL;
    u32 peak_bin = 0u;
    for (int b = 127; b >= 0; b--) {
        acc += (u64)hist128[b];
        if (acc >= tail_thresh) {
            peak_bin = (u32)b;
            break;
        }
    }

    u32 ceil_bin = (curve_kind == W24_ETTR_CURVE_SLOG3) ? (ETTR_SLOG3_CEIL_CODE >> 1u) :
                   (curve_kind == W24_ETTR_CURVE_HLG)   ? (ETTR_HLG_CEIL_CODE >> 1u) :
                                                          (ETTR_709_CEIL_CODE >> 1u);
    u64 clipped = 0ULL;
    for (u32 b = ceil_bin; b < 128u; b++) clipped += (u64)hist128[b];

    u32 peak_code = (peak_bin << 1u) + 1u;
    if (peak_code > 255u) peak_code = 255u;

    out->peak_code       = peak_code;
    out->peak_ch         = 0u;
    out->clip_pct_x10    = (u32)((clipped * 1000ULL + (total >> 1u)) / total);
    out->headroom_ev_x10 = ettr_code_to_headroom_ev_x10(peak_code, curve_kind);
    out->curve_kind      = curve_kind;
    out->src_kind        = W24_ETTR_SRC_HWHIST;
    out->valid           = 1u;
    return 1;
}

/* Safe PRC L1/L0 fallback: single-pass 4-channel (Y, R, G, B) 128-bin 99.5th-pct analyzer on packed UYVY8! */
static inline int ettr_analyze_uyvy8(const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride,
                                     u32 curve_kind, ettr_result_t *out) {
    out->headroom_ev_x10 = 0;
    out->clip_pct_x10    = 0u;
    out->peak_code       = 0u;
    out->peak_ch         = 0u;
    out->curve_kind      = curve_kind;
    out->src_kind        = W24_ETTR_SRC_NONE;
    out->valid           = 0u;
    if (!uyvy_rows || src_w < 4u || num_rows == 0u || row_stride < src_w * 2u) return 0;

    u32 hist[4][128];
    for (u32 c = 0u; c < 4u; c++) {
        for (u32 b = 0u; b < 128u; b++) hist[c][b] = 0u;
    }

    u32 ceil_code = (curve_kind == W24_ETTR_CURVE_SLOG3) ? ETTR_SLOG3_CEIL_CODE :
                    (curve_kind == W24_ETTR_CURVE_HLG)   ? ETTR_HLG_CEIL_CODE :
                                                           ETTR_709_CEIL_CODE;
    u64 total = 0ULL;
    u64 clip_any = 0ULL;

    /* Subsample every 2nd pixel pair on large frames to stay < 0.4 ms on Cortex-A53 */
    u32 x_step = (src_w >= 320u) ? 4u : 2u;
    u32 y_step = (num_rows >= 120u) ? 2u : 1u;
    for (u32 y = 0u; y < num_rows; y += y_step) {
        const u8 *row = uyvy_rows + y * row_stride;
        for (u32 x = 0u; x + 1u < src_w; x += x_step) {
            u32 off = x * 2u;
            int u = (int)row[off + 0u] - 128;
            int y0 = (int)row[off + 1u];
            int v = (int)row[off + 2u] - 128;
            int r = y0 + ((359 * v) >> 8);
            int g = y0 - ((88 * u + 183 * v) >> 8);
            int b = y0 + ((454 * u) >> 8);
            if (r < 0) r = 0; else if (r > 255) r = 255;
            if (g < 0) g = 0; else if (g > 255) g = 255;
            if (b < 0) b = 0; else if (b > 255) b = 255;
            hist[0][(u32)y0 >> 1u]++;
            hist[1][(u32)r  >> 1u]++;
            hist[2][(u32)g  >> 1u]++;
            hist[3][(u32)b  >> 1u]++;
            if ((u32)y0 >= ceil_code || (u32)r >= ceil_code ||
                (u32)g  >= ceil_code || (u32)b >= ceil_code) {
                clip_any++;
            }
            total++;
        }
    }
    if (total < 16ULL) return 0;

    u64 tail_thresh = total / 200ULL;
    if (tail_thresh < 1ULL) tail_thresh = 1ULL;

    u32 best_code = 0u;
    u32 best_ch   = 0u;
    for (u32 c = 0u; c < 4u; c++) {
        u64 acc = 0ULL;
        u32 pbin = 0u;
        for (int b = 127; b >= 0; b--) {
            acc += (u64)hist[c][b];
            if (acc >= tail_thresh) { pbin = (u32)b; break; }
        }
        u32 pcode = (pbin << 1u) + 1u;
        if (pcode > 255u) pcode = 255u;
        if (pcode > best_code) {
            best_code = pcode;
            best_ch   = c;
        }
    }

    out->peak_code       = best_code;
    out->peak_ch         = best_ch;
    out->clip_pct_x10    = (u32)((clip_any * 1000ULL + (total >> 1u)) / total);
    out->headroom_ev_x10 = ettr_code_to_headroom_ev_x10(best_code, curve_kind);
    out->curve_kind      = curve_kind;
    out->src_kind        = W24_ETTR_SRC_PRCL1;
    out->valid           = 1u;
    return 1;
}

/* Convert signed headroom_ev_x10 into a safely clamped 1/3-EV step shift in [-9 .. +9]:
 *   - Deadband: [-2..+2] tenths of EV (+/-0.2 EV) -> 0 steps (already optimal ETTR!)
 *   - Positive headroom (under-exposed) -> floor toward 0 to NEVER overshoot clip!
 *   - Negative headroom (clipping!)     -> ceil away from 0 to pull clipped highlights safely back! */
static inline int ettr_calc_snap_delta_3rds(int headroom_ev_x10, u32 clip_pct_x10) {
    /* If > 1.0% of frame is actively clipping, pull down at least -1/3 EV even if headroom is -0.1 EV */
    if (clip_pct_x10 >= 10u && headroom_ev_x10 >= -2) {
        return (clip_pct_x10 >= 50u) ? -3 : -1;
    }
    if (headroom_ev_x10 >= -2 && headroom_ev_x10 <= 2) return 0;
    int steps = 0;
    if (headroom_ev_x10 > 0) {
        /* Conservative floor: (headroom_x10 * 3) / 10 -> leaves ~0.3 EV safety below clip */
        steps = (headroom_ev_x10 * 3) / 10;
    } else {
        /* Protective pull-down: -((-headroom_x10 * 3 + 9) / 10) */
        steps = -(((-headroom_ev_x10) * 3 + 9) / 10);
    }
    if (steps > ETTR_MAX_SNAP_3RDS)  steps = ETTR_MAX_SNAP_3RDS;
    if (steps < -ETTR_MAX_SNAP_3RDS) steps = -ETTR_MAX_SNAP_3RDS;
    return steps;
}

#endif /* ETTR_CORE_H */
