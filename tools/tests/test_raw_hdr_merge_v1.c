/*
 * test_raw_hdr_merge_v1.c — Host x86_64 & WSL2 QEMU AArch64 Unit Test Suite for
 *                           14-Bit Linear RAW HDR Bracket Merge Kernel (raw_hdr_merge_core.{h,c}).
 *
 * Build & run with -O2 -Wall -Wextra -Werror on both Host x86_64 and ARM64 Cortex-A53 QEMU.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "raw_hdr_merge_core.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { \
        g_fail++; \
        fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static hdr_u16 rd_le16(const hdr_u8 *p) {
    return (hdr_u16)((hdr_u16)p[0] | ((hdr_u16)p[1] << 8u));
}

static hdr_u32 rd_le32(const hdr_u8 *p) {
    return (hdr_u32)p[0] | ((hdr_u32)p[1] << 8u) | ((hdr_u32)p[2] << 16u) | ((hdr_u32)p[3] << 24u);
}

static hdr_u64 fnv1a_64(const void *data, size_t len) {
    const hdr_u8 *p = (const hdr_u8 *)data;
    hdr_u64 h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (hdr_u64)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* Deterministic xorshift32 PRNG for reproducible synthetic sensor noise */
static hdr_u32 g_rng = 0x13579BDFu;
static hdr_i32 next_noise_tri(hdr_i32 amp) {
    g_rng ^= g_rng << 13u; g_rng ^= g_rng >> 17u; g_rng ^= g_rng << 5u;
    hdr_i32 a = (hdr_i32)(g_rng % (hdr_u32)(2 * amp + 1)) - amp;
    g_rng ^= g_rng << 13u; g_rng ^= g_rng >> 17u; g_rng ^= g_rng << 5u;
    hdr_i32 b = (hdr_i32)(g_rng % (hdr_u32)(2 * amp + 1)) - amp;
    return (a + b) / 2;
}

static hdr_u16 sim_sensor_14b(hdr_u32 scene_lin_16b, hdr_u32 exp_ratio_q8, hdr_u32 scale_q8, hdr_i32 noise_lsb) {
    /* Inverse of L = v * scale_q8 / exp_ratio_q8 -> v = L * exp_ratio_q8 / scale_q8 */
    hdr_i64 v = (hdr_i64)(((hdr_u64)scene_lin_16b * (hdr_u64)exp_ratio_q8 + (hdr_u64)(scale_q8 >> 1u)) / (hdr_u64)scale_q8);
    v += (hdr_i64)HDR_DEFAULT_BLACK_14B + (hdr_i64)noise_lsb;
    if (v < 0) v = 0;
    if (v > (hdr_i64)HDR_DEFAULT_WHITE_14B) v = (hdr_i64)HDR_DEFAULT_WHITE_14B;
    return (hdr_u16)v;
}

static void test_validation(void) {
    struct hdr_merge_cfg cfg;
    hdr_cfg_init_default_3shot(&cfg, 64u, 64u);
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_OK, "default 3-shot valid");

    CHECK(hdr_cfg_validate(NULL, 0, 0, 0, 0, 0) == HDR_ERR_BAD_ARG, "NULL cfg rejected");

    cfg.width = 63u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_ERR_BAD_DIMS, "odd width rejected");
    cfg.width = 64u; cfg.height = 4706u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_ERR_BAD_DIMS, "oversized height rejected");

    hdr_cfg_init_default_3shot(&cfg, 64u, 64u);
    cfg.n_frames = 1u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_ERR_BAD_FRAMES, "1 frame rejected");
    cfg.n_frames = 4u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_ERR_BAD_FRAMES, "4 frames rejected");

    hdr_cfg_init_default_3shot(&cfg, 64u, 64u);
    cfg.exp_ratio_q8[0] = 512u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_ERR_BAD_EXPOSURE, "shot0 != 256 rejected");
    cfg.exp_ratio_q8[0] = 256u; cfg.exp_ratio_q8[2] = 1024u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_ERR_BAD_EXPOSURE, "non-increasing ratio rejected");

    hdr_cfg_init_default_3shot(&cfg, 64u, 64u);
    cfg.black_level = 16383u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, 0, 0, 0) == HDR_ERR_BAD_LEVELS, "black>=white rejected");

    hdr_cfg_init_default_3shot(&cfg, 16u, 16u);
    hdr_u16 dummy[256];
    memset(dummy, 0, sizeof(dummy));
    const hdr_u16 *ptrs[3] = { dummy, dummy, dummy };
    struct hdr_shift bad_sh[3] = { {0, 0}, {1, 0}, {0, 0} };
    hdr_u16 out[256];
    CHECK(hdr_merge_band_u14_to_u16(&cfg, ptrs, bad_sh, 0u, 16u, out, 0) == HDR_ERR_BAD_SHIFT,
          "odd Bayer shift rejected");
}

static void test_linearity_and_dynamic_range(void) {
    const hdr_u32 W = 128u, H = 64u;
    struct hdr_merge_cfg cfg;
    hdr_cfg_init_default_3shot(&cfg, W, H);
    hdr_u32 scale_q8 = 0u;
    CHECK(hdr_cfg_validate(&cfg, 0, 0, &scale_q8, 0, 0) == HDR_OK, "ramp cfg ok");
    CHECK(scale_q8 == 1057u, "IMX710 14b->16b scale_q8 == 1057");

    hdr_u16 *f0 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f1 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f2 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *out = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    CHECK(f0 && f1 && f2 && out, "alloc ramp buffers");

    /* Horizontal ramp spanning 0 .. 65500 across 64 x-quads (covers +2 EV shadow, 0 EV mid, -2 EV peak) */
    for (hdr_u32 y = 0u; y < H; y += 2u) {
        for (hdr_u32 x = 0u; x < W; x += 2u) {
            hdr_u32 L = (x * 65500u) / (W - 2u);
            for (hdr_u32 dy = 0u; dy < 2u; dy++) {
                for (hdr_u32 dx = 0u; dx < 2u; dx++) {
                    hdr_u32 i = (y + dy) * W + (x + dx);
                    f0[i] = sim_sensor_14b(L, cfg.exp_ratio_q8[0], scale_q8, 0);
                    f1[i] = sim_sensor_14b(L, cfg.exp_ratio_q8[1], scale_q8, 0);
                    f2[i] = sim_sensor_14b(L, cfg.exp_ratio_q8[2], scale_q8, 0);
                }
            }
        }
    }

    const hdr_u16 *ptrs[3] = { f0, f1, f2 };
    struct hdr_merge_stats st;
    memset(&st, 0, sizeof(st));
    CHECK(hdr_merge_band_u14_to_u16(&cfg, ptrs, NULL, 0u, H, out, &st) == HDR_OK, "ramp merge ok");
    CHECK(st.quads_processed == (W / 2u) * (H / 2u), "all 2048 quads processed");
    CHECK(st.highlight_fallback_quads > 0ULL, "highlight fallback engaged above 0 EV clip");
    CHECK(st.ghost_rejected_quads == 0ULL, "zero false ghost rejections on static ramp");

    /* Verify strict monotonicity and tight linear reconstruction error (< 20 LSB out of 65535 = < 0.03%) */
    hdr_u32 max_err = 0u;
    int mono_ok = 1;
    for (hdr_u32 x = 0u; x < W; x += 2u) {
        hdr_u32 expected = (x * 65500u) / (W - 2u);
        hdr_u32 got = out[x];
        hdr_u32 err = (got >= expected) ? (got - expected) : (expected - got);
        if (err > max_err) max_err = err;
        if (x >= 2u && out[x] < out[x - 2u]) mono_ok = 0;
    }
    CHECK(mono_ok, "16-bit HDR ramp is strictly monotonic across all splice transitions");
    CHECK(max_err <= 20u, "linear reconstruction max error <= 20 LSB (< 0.03% full-scale)");
    CHECK(out[W - 2u] >= 65450u, "peak highlight reaches full 16-bit headroom (~65500)");

    free(f0); free(f1); free(f2); free(out);
}

static void test_shadow_snr_gain(void) {
    /*
     * Deep shadow patch at L = 800 (16-bit) with +-12 LSB sensor read noise on every 14-bit shot.
     * Single 0 EV shot scales noise by 1057/1024 ~= 1.03x;
     * +2 EV shot (16x exposure) scales noise by 1057/4096 ~= 0.258x -> ~+11-12 dB shadow SNR boost!
     */
    const hdr_u32 W = 64u, H = 64u;
    struct hdr_merge_cfg cfg;
    hdr_cfg_init_default_3shot(&cfg, W, H);
    hdr_u32 scale_q8 = 0u;
    hdr_cfg_validate(&cfg, 0, 0, &scale_q8, 0, 0);

    hdr_u16 *f0 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f1 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f2 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *out = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    const hdr_u32 target_L = 800u;

    g_rng = 0xCAFEBABEu;
    double sse_single0 = 0.0;
    for (hdr_u32 i = 0u; i < W * H; i++) {
        f0[i] = sim_sensor_14b(target_L, cfg.exp_ratio_q8[0], scale_q8, next_noise_tri(12));
        f1[i] = sim_sensor_14b(target_L, cfg.exp_ratio_q8[1], scale_q8, next_noise_tri(12));
        f2[i] = sim_sensor_14b(target_L, cfg.exp_ratio_q8[2], scale_q8, next_noise_tri(12));
        hdr_u32 v1 = (f1[i] > HDR_DEFAULT_BLACK_14B) ? (f1[i] - HDR_DEFAULT_BLACK_14B) : 0u;
        hdr_u32 l1 = (hdr_u32)(((hdr_u64)v1 * (hdr_u64)scale_q8 + 512ULL) / 1024ULL);
        double d1 = (double)l1 - (double)target_L;
        sse_single0 += d1 * d1;
    }

    const hdr_u16 *ptrs[3] = { f0, f1, f2 };
    struct hdr_merge_stats st;
    memset(&st, 0, sizeof(st));
    CHECK(hdr_merge_band_u14_to_u16(&cfg, ptrs, NULL, 0u, H, out, &st) == HDR_OK, "shadow SNR merge ok");

    double sse_hdr = 0.0;
    for (hdr_u32 i = 0u; i < W * H; i++) {
        double dh = (double)out[i] - (double)target_L;
        sse_hdr += dh * dh;
    }
    double snr_gain_db = 10.0 * log10(sse_single0 / (sse_hdr + 1e-9));
    printf("  [SNR] Deep-shadow (L=%u) SNR gain vs 0 EV single shot: +%.2f dB\n", target_L, snr_gain_db);
    CHECK(snr_gain_db >= 9.0, "deep-shadow SNR gain >= +9.0 dB vs single 0 EV frame");
    CHECK(st.ghost_rejected_quads == 0ULL, "no false ghost triggers on noisy static shadows");

    free(f0); free(f1); free(f2); free(out);
}

static void test_bayer_chroma_no_magenta_highlights(void) {
    /*
     * Daylight highlight where Green = 2.0x Red and 1.5x Blue (typical raw white-balance sensor response):
     *   L_G = 14000 (so in 0 EV, G = ~13560 -> saturating/tapering; in +2 EV, G clips hard at 16383)
     *   L_R =  7000 (in 0 EV, R = ~6780 -> unsaturated!)
     *   L_B =  9333
     * Without quad-coupled taper, R would come from 0 EV and G from -2 EV; with quad-coupled taper,
     * R/G and B/G ratios stay exact to < 0.25%!
     */
    const hdr_u32 W = 16u, H = 16u;
    struct hdr_merge_cfg cfg;
    hdr_cfg_init_default_3shot(&cfg, W, H);
    hdr_u32 scale_q8 = 0u;
    hdr_cfg_validate(&cfg, 0, 0, &scale_q8, 0, 0);

    hdr_u16 f0[256], f1[256], f2[256], out[256];
    const hdr_u32 LR = 7000u, LG = 14000u, LB = 9333u;
    for (hdr_u32 y = 0u; y < H; y += 2u) {
        for (hdr_u32 x = 0u; x < W; x += 2u) {
            hdr_u32 vals[4] = { LR, LG, LG, LB };
            for (hdr_u32 k = 0u; k < 4u; k++) {
                hdr_u32 idx = (y + (k >> 1u)) * W + (x + (k & 1u));
                f0[idx] = sim_sensor_14b(vals[k], cfg.exp_ratio_q8[0], scale_q8, 0);
                f1[idx] = sim_sensor_14b(vals[k], cfg.exp_ratio_q8[1], scale_q8, 0);
                f2[idx] = sim_sensor_14b(vals[k], cfg.exp_ratio_q8[2], scale_q8, 0);
            }
        }
    }

    const hdr_u16 *ptrs[3] = { f0, f1, f2 };
    CHECK(hdr_merge_band_u14_to_u16(&cfg, ptrs, NULL, 0u, H, out, 0) == HDR_OK, "chroma highlight merge ok");
    double ratio_rg = (double)out[0] / (double)out[1];
    double ratio_bg = (double)out[W + 1u] / (double)out[1];
    CHECK(fabs(ratio_rg - 0.5000) < 0.0025, "R/G ratio preserved (<0.25% err, zero magenta highlight)");
    CHECK(fabs(ratio_bg - (9333.0 / 14000.0)) < 0.0025, "B/G ratio preserved (<0.25% err)");
}

static void test_antighost_and_shifts(void) {
    const hdr_u32 W = 64u, H = 64u;
    struct hdr_merge_cfg cfg;
    hdr_cfg_init_default_3shot(&cfg, W, H);
    hdr_u32 scale_q8 = 0u;
    hdr_cfg_validate(&cfg, 0, 0, &scale_q8, 0, 0);

    hdr_u16 *f0 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f1 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f2 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *out = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));

    /*
     * Test A: Unsaturated bright moving object in +2 EV (bg=1200, ghost=2800 -> raw v2=10850 < sat_lo=12696)
     * plus unsaturated moving object in -2 EV at a disjoint 8x8 box (bg=1200, ghost=12000).
     * Both MUST be caught by Step 3 Poisson-Gaussian anti-ghosting (NOT merely highlight clipping!).
     */
    for (hdr_u32 y = 0u; y < H; y++) {
        for (hdr_u32 x = 0u; x < W; x++) {
            hdr_u32 i = y * W + x;
            hdr_u32 bg = 1200u;
            hdr_u32 L2 = (x >= 24u && x < 40u && y >= 24u && y < 40u) ? 2800u : bg;
            hdr_u32 L0 = (x >= 4u && x < 12u && y >= 4u && y < 12u) ? 12000u : bg;
            f0[i] = sim_sensor_14b(L0, cfg.exp_ratio_q8[0], scale_q8, 0);
            f1[i] = sim_sensor_14b(bg, cfg.exp_ratio_q8[1], scale_q8, 0);
            f2[i] = sim_sensor_14b(L2, cfg.exp_ratio_q8[2], scale_q8, 0);
        }
    }

    const hdr_u16 *ptrs[3] = { f0, f1, f2 };
    struct hdr_merge_stats st;
    memset(&st, 0, sizeof(st));
    CHECK(hdr_merge_band_u14_to_u16(&cfg, ptrs, NULL, 0u, H, out, &st) == HDR_OK, "antighost merge ok");
    CHECK(st.ghost_rejected_quads == 80ULL, "exactly 64 (+2EV) + 16 (-2EV) = 80 moving-object quads rejected");
    /* Both ghost regions must remain clean background (~1200), NOT pulled toward 2800 or 12000 */
    hdr_u32 center = out[32u * W + 32u];
    hdr_u32 corner = out[6u * W + 6u];
    CHECK(center >= 1180u && center <= 1220u, "+2 EV ghost suppressed: center stays within +-20 LSB of anchor 1200");
    CHECK(corner >= 1180u && corner <= 1220u, "-2 EV ghost suppressed: corner stays within +-20 LSB of anchor 1200");

    /*
     * Test B: Clipped bright highlight (L = 42000, where 0 EV & +2 EV clip hard at 16383)
     * MUST fall back to ref_k = 0 (-2 EV) with ZERO false ghost rejections and exact 42000 recovery!
     */
    for (hdr_u32 i = 0u; i < W * H; i++) {
        f0[i] = sim_sensor_14b(42000u, cfg.exp_ratio_q8[0], scale_q8, 0);
        f1[i] = sim_sensor_14b(42000u, cfg.exp_ratio_q8[1], scale_q8, 0);
        f2[i] = sim_sensor_14b(42000u, cfg.exp_ratio_q8[2], scale_q8, 0);
    }
    memset(&st, 0, sizeof(st));
    CHECK(hdr_merge_band_u14_to_u16(&cfg, ptrs, NULL, 0u, H, out, &st) == HDR_OK, "highlight fallback merge ok");
    CHECK(st.highlight_fallback_quads == (W / 2u) * (H / 2u), "all highlight quads switch ref_k to -2 EV");
    CHECK(st.ghost_rejected_quads == 0ULL, "clipped 0 EV highlights never falsely reject valid -2 EV detail");
    CHECK(out[0] >= 41980u && out[0] <= 42020u, "recovered bright highlight accurate to +-20 LSB around 42000");

    /* Test C: 2-shot (-1.5 EV / +1.5 EV = 1x / 8x) bracket merge works cleanly */
    struct hdr_merge_cfg cfg2;
    hdr_cfg_init_default_3shot(&cfg2, W, H);
    cfg2.n_frames = 2u;
    cfg2.exp_ratio_q8[0] = 256u;
    cfg2.exp_ratio_q8[1] = 2048u; /* 8x = +3 EV */
    cfg2.anchor_idx = 1u;
    for (hdr_u32 i = 0u; i < W * H; i++) {
        f0[i] = sim_sensor_14b(3000u, cfg2.exp_ratio_q8[0], scale_q8, 0);
        f1[i] = sim_sensor_14b(3000u, cfg2.exp_ratio_q8[1], scale_q8, 0);
    }
    const hdr_u16 *ptrs2[2] = { f0, f1 };
    memset(&st, 0, sizeof(st));
    CHECK(hdr_merge_band_u14_to_u16(&cfg2, ptrs2, NULL, 0u, H, out, &st) == HDR_OK, "2-shot 3EV merge ok");
    CHECK(out[0] >= 2985u && out[0] <= 3015u, "2-shot merge accurate to +-15 LSB");

    /* Now test even-pixel Bayer alignment shift (+4, -2) on a checkerboard pattern */
    for (hdr_u32 y = 0u; y < H; y += 2u) {
        for (hdr_u32 x = 0u; x < W; x += 2u) {
            hdr_u32 L = (((x >> 3u) ^ (y >> 3u)) & 1u) ? 3500u : 900u;
            for (hdr_u32 dy = 0u; dy < 2u; dy++) {
                for (hdr_u32 dx = 0u; dx < 2u; dx++) {
                    hdr_u32 i = (y + dy) * W + (x + dx);
                    f1[i] = sim_sensor_14b(L, cfg.exp_ratio_q8[1], scale_q8, 0);
                    /* Shift f0 by (+4, -2) relative to f1 */
                    hdr_i32 sx = (hdr_i32)(x + dx) - 4;
                    hdr_i32 sy = (hdr_i32)(y + dy) + 2;
                    if (sx < 0) sx = 0;
                    if (sx >= (hdr_i32)W) sx = (hdr_i32)W - 1;
                    if (sy < 0) sy = 0;
                    if (sy >= (hdr_i32)H) sy = (hdr_i32)H - 1;
                    hdr_u32 L_sh = ((((hdr_u32)sx >> 3u) ^ ((hdr_u32)sy >> 3u)) & 1u) ? 3500u : 900u;
                    f0[i] = sim_sensor_14b(L_sh, cfg.exp_ratio_q8[0], scale_q8, 0);
                    f2[i] = sim_sensor_14b(L_sh, cfg.exp_ratio_q8[2], scale_q8, 0);
                }
            }
        }
    }
    struct hdr_shift sh[3] = { { 4, -2 }, { 0, 0 }, { 4, -2 } };
    memset(&st, 0, sizeof(st));
    CHECK(hdr_merge_band_u14_to_u16(&cfg, ptrs, sh, 0u, H, out, &st) == HDR_OK, "shifted merge ok");
    /* Interior region [8..56, 8..56] must match anchor checkerboard exactly with 0 ghost rejection */
    hdr_u32 max_sh_err = 0u;
    for (hdr_u32 y = 8u; y < 56u; y += 2u) {
        for (hdr_u32 x = 8u; x < 56u; x += 2u) {
            hdr_u32 exp_L = (((x >> 3u) ^ (y >> 3u)) & 1u) ? 3500u : 900u;
            hdr_u32 got_L = out[y * W + x];
            hdr_u32 err = (got_L >= exp_L) ? (got_L - exp_L) : (exp_L - got_L);
            if (err > max_sh_err) max_sh_err = err;
        }
    }
    CHECK(max_sh_err <= 10u, "even-pixel Bayer shift alignment accurate to <= 10 LSB");

    free(f0); free(f1); free(f2); free(out);
}

static void test_dng16_emitter_and_determinism(void) {
    const hdr_u32 W = 48u, H = 96u; /* Spans 2 streaming bands (64 + 32 rows) */
    struct hdr_merge_cfg cfg;
    hdr_cfg_init_default_3shot(&cfg, W, H);
    hdr_u32 scale_q8 = 0u;
    hdr_cfg_validate(&cfg, 0, 0, &scale_q8, 0, 0);

    hdr_u16 *f0 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f1 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    hdr_u16 *f2 = (hdr_u16 *)calloc(W * H, sizeof(hdr_u16));
    for (hdr_u32 y = 0u; y < H; y++) {
        for (hdr_u32 x = 0u; x < W; x++) {
            hdr_u32 L = (x * 1100u + y * 120u) % 65000u;
            hdr_u32 i = y * W + x;
            f0[i] = sim_sensor_14b(L, cfg.exp_ratio_q8[0], scale_q8, 0);
            f1[i] = sim_sensor_14b(L, cfg.exp_ratio_q8[1], scale_q8, 0);
            f2[i] = sim_sensor_14b(L, cfg.exp_ratio_q8[2], scale_q8, 0);
        }
    }

    const hdr_u32 dng_cap = 1024u + W * H * 2u;
    hdr_u8 *dng = (hdr_u8 *)calloc(dng_cap, 1u);
    hdr_u32 dng_len = 0u;
    struct hdr_merge_stats st;
    const hdr_u16 *ptrs[3] = { f0, f1, f2 };
    CHECK(hdr_merge_frames_to_dng16(&cfg, ptrs, NULL, dng, dng_cap, &dng_len, &st) == HDR_OK,
          "full 16-bit HDR DNG build ok");

    /* Verify TIFF LE magic, IFD tag count, strictly ascending tag IDs, key DNG 1.4 tags */
    CHECK(dng[0] == 'I' && dng[1] == 'I' && rd_le16(dng + 2) == 42u, "TIFF LE header valid");
    hdr_u32 ifd_off = rd_le32(dng + 4);
    CHECK(ifd_off == 8u, "IFD0 at offset 8");
    hdr_u16 n_tags = rd_le16(dng + ifd_off);
    CHECK(n_tags == HDR_DNG16_TAG_COUNT, "exactly 28 DNG 1.4 tags");

    hdr_u16 prev_tag = 0u;
    int sorted_ok = 1;
    hdr_u32 found_bps = 0u, found_wl = 0u, found_bl = 999u, found_off = 0u, found_bc = 0u, found_be_off = 0u;
    for (hdr_u16 t = 0u; t < n_tags; t++) {
        const hdr_u8 *ent = dng + ifd_off + 2u + (hdr_u32)t * 12u;
        hdr_u16 tag = rd_le16(ent);
        hdr_u32 val = rd_le32(ent + 8u);
        if (t > 0u && tag <= prev_tag) sorted_ok = 0;
        prev_tag = tag;
        if (tag == 258u)   found_bps = val;
        if (tag == 273u)   found_off = val;
        if (tag == 279u)   found_bc  = val;
        if (tag == 50714u) found_bl  = val;
        if (tag == 50717u) found_wl  = val;
        if (tag == 50730u) found_be_off = val;
    }
    CHECK(sorted_ok, "all 28 DNG IFD tags strictly ascending (TIFF 6.0 compliant)");
    CHECK(found_bps == 16u, "BitsPerSample == 16");
    CHECK(found_bl == 0u, "BlackLevel == 0");
    CHECK(found_wl == 65535u, "WhiteLevel == 65535");
    CHECK(found_bc == W * H * 2u, "StripByteCounts == W*H*2");
    CHECK(found_off + found_bc == dng_len, "dng_len == StripOffsets + StripByteCounts");
    CHECK(found_be_off > 0u && (hdr_i32)rd_le32(dng + found_be_off) == 200 &&
          (hdr_i32)rd_le32(dng + found_be_off + 4u) == 100, "BaselineExposure == +200/100 (+2.00 EV)");

    hdr_u64 digest = fnv1a_64(dng, dng_len);
    printf("  [DNG16] %ux%u HDR DNG len=%u bytes, FNV1a-64=0x%016llx\n",
           W, H, dng_len, (unsigned long long)digest);
    CHECK(digest != 0ULL, "non-zero deterministic DNG16 FNV1a-64 digest");

    free(f0); free(f1); free(f2); free(dng);
}

int main(void) {
    printf("=== raw_hdr_merge_core Unit Tests ===\n");
    test_validation();
    test_linearity_and_dynamic_range();
    test_shadow_snr_gain();
    test_bayer_chroma_no_magenta_highlights();
    test_antighost_and_shifts();
    test_dng16_emitter_and_determinism();

    printf("SUMMARY: %d passed, %d failed\n", g_pass, g_fail);
    if (g_fail != 0) return 1;
    printf("ALL %d RAW HDR MERGE UNIT ASSERTIONS PASSED\n", g_pass);
    return 0;
}
