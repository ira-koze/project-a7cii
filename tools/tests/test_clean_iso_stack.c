/*
 * test_clean_iso_stack.c — Host & WSL2 QEMU AArch64 NEON Verification + 33 MP Tile Benchmark
 *                          for Clean-ISO 4-Frame Stacker (Wave 19 Mission 3)
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "clean_iso_stack.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

/* Deterministic xorshift64* PRNG + Irwin-Hall Gaussian (sum of 12 uniforms - 6, exact var=1.0) */
static uint64_t g_rng = 0x9e3779b97f4a7c15ULL;

static uint32_t rng_u32(void) {
    uint64_t x = g_rng;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    g_rng = x;
    return (uint32_t)((x * 2685821657736338717ULL) >> 32);
}

static double rng_gauss(double sigma) {
    double s = 0.0;
    for (int i = 0; i < 12; i++) {
        s += (double)rng_u32() * (1.0 / 4294967296.0);
    }
    return (s - 6.0) * sigma;
}

static cis_u8 clamp8(double v) {
    int iv = (int)llround(v);
    if (iv < 0) return 0u;
    if (iv > 255) return 255u;
    return (cis_u8)iv;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

static void test_div3_and_unit_cases(void) {
    /* Verify exact round(sum/3) formula for all 0..765 */
    for (cis_u32 s = 0; s <= 765u; s++) {
        cis_u32 approx = (s * 21846u + 32768u) >> 16;
        cis_u32 exact  = (s + 1u) / 3u;
        CHECK(approx == exact, "div3 fixed-point exact");
    }

    /* Single-frame bright cosmic ray rejected cleanly */
    cis_u8 p0[32], p1[32], p2[32], p3[32], out[32], tmp[32];
    for (int i = 0; i < 32; i++) { p0[i] = 80; p1[i] = 82; p2[i] = 79; p3[i] = 81; }
    p2[7]  = 255u; /* transient bright hot pixel */
    p1[19] = 0u;   /* transient dead pixel */

    struct cis_config cfg = { CIS_MODE_SIGMA_CLIP_4F, 28u, 40u, 0u, 0u };
    struct cis_stats st;
    memset(&st, 0, sizeof(st));
    cis_stack_plane_strip(p0, p1, p2, p3, out, tmp, 32u, 1u, 32u, &cfg, &st);
    CHECK(out[7] == 81u,  "Transient bright hot pixel (255) rejected -> mean(80,82,81)=81");
    CHECK(out[19] == 80u, "Transient dead pixel (0) rejected -> mean(80,79,81)=80");
    CHECK(st.temporal_hi_rejected == 1u && st.temporal_lo_rejected == 1u, "Exact outlier telemetry count");

    /* Workspace RAM budget check */
    CHECK(sizeof(struct cis_strip_workspace) < 1400000u, "Strip workspace < 1.4 MB (vs 262 MB full 4x33MP)");
}

static void run_33mp_tile_benchmark(const char *label, double noise_sigma, cis_u8 sigma_thr) {
    /* 8 consecutive full-width Sony a7C II 33 MP MCU strips: 7008 x 128 = 897,024 px */
    const cis_u32 W = 7008u;
    const cis_u32 N_STRIPS = 8u;
    const cis_u32 H = N_STRIPS * CIS_STRIP_H; /* 128 */
    const size_t  NPX = (size_t)W * H;

    cis_u8 *clean = (cis_u8 *)malloc(NPX);
    cis_u8 *fr[4];
    for (int k = 0; k < 4; k++) fr[k] = (cis_u8 *)malloc(NPX);
    cis_u8 *out_mean  = (cis_u8 *)malloc(NPX);
    cis_u8 *out_sig   = (cis_u8 *)malloc(NPX);
    cis_u8 *out_astro = (cis_u8 *)malloc(NPX);
    struct cis_strip_workspace *ws = (struct cis_strip_workspace *)calloc(1, sizeof(*ws));
    CHECK(clean && fr[0] && fr[1] && fr[2] && fr[3] && out_mean && out_sig && out_astro && ws, "alloc benchmark buffers");

    /* Generate realistic low-light tonal gradient (Y = 40..176) */
    for (cis_u32 y = 0; y < H; y++) {
        for (cis_u32 x = 0; x < W; x++) {
            clean[y * W + x] = (cis_u8)(40u + (x * 112u) / W + (y * 24u) / H);
        }
    }

    /* Plant 24 real multi-pixel astro stars (3x3 PSF: peak=245, 4-neighbors=195) */
    const int N_STARS = 24;
    cis_u32 star_x[24], star_y[24];
    for (int i = 0; i < N_STARS; i++) {
        cis_u32 sx = 120u + (cis_u32)i * 280u;
        cis_u32 sy = 24u + (cis_u32)(i % 4) * 24u;
        star_x[i] = sx; star_y[i] = sy;
        clean[sy * W + sx] = 245u;
        clean[(sy - 1u) * W + sx] = 195u;
        clean[(sy + 1u) * W + sx] = 195u;
        clean[sy * W + (sx - 1u)] = 195u;
        clean[sy * W + (sx + 1u)] = 195u;
    }

    /* Synthesize 4 noisy captures with independent Gaussian read/shot noise */
    for (int k = 0; k < 4; k++) {
        for (size_t i = 0; i < NPX; i++) {
            fr[k][i] = clamp8((double)clean[i] + rng_gauss(noise_sigma));
        }
    }

    /* Inject 200 transient single-frame cosmic rays / hot pixels (Y = 255 in 1 frame only) */
    const int N_TRANS = 200;
    cis_u32 tx[200], ty[200];
    for (int i = 0; i < N_TRANS; i++) {
        cis_u32 px = 50u + (cis_u32)i * 34u;
        cis_u32 py = 6u + (cis_u32)((i * 7) % (int)(H - 12u));
        if ((py & 15u) == 0u || (py & 15u) == 15u) py = (py & ~15u) + 8u;
        tx[i] = px; ty[i] = py;
        fr[i & 3][py * W + px] = 255u;
    }

    /* Inject 100 persistent stuck sensor hot pixels (Y = 255 in ALL 4 frames!) */
    const int N_PERS = 100;
    cis_u32 hx[100], hy[100];
    for (int i = 0; i < N_PERS; i++) {
        cis_u32 px = 65u + (cis_u32)i * 68u;
        cis_u32 py = 4u + (cis_u32)((i * 11) % (int)(H - 8u));
        if ((py & 15u) == 0u || (py & 15u) == 15u) py = (py & ~15u) + 7u;
        hx[i] = px; hy[i] = py;
        for (int k = 0; k < 4; k++) fr[k][py * W + px] = 255u;
    }

    /* Run all 3 stacking modes strip-by-strip using stills_fx_core.c 16px strip architecture! */
    struct cis_config cfg_mean  = { CIS_MODE_MEAN_4F,             sigma_thr, 68u, 0u, 0u };
    struct cis_config cfg_sig   = { CIS_MODE_SIGMA_CLIP_4F,       sigma_thr, 68u, 0u, 0u };
    struct cis_config cfg_astro = { CIS_MODE_SIGMA_CLIP_HOTPX_4F, sigma_thr, 68u, 0u, 0u };
    struct cis_stats st_astro;
    memset(&st_astro, 0, sizeof(st_astro));

    double t0 = now_ms();
    for (cis_u32 s = 0; s < N_STRIPS; s++) {
        cis_u32 y0 = s * CIS_STRIP_H;
        for (cis_u32 r = 0; r < CIS_STRIP_H; r++) {
            for (int k = 0; k < 4; k++) {
                memcpy(ws->y_in[k] + r * CIS_STRIDE, fr[k] + (y0 + r) * W, W);
            }
        }
        cis_stack_plane_strip(ws->y_in[0], ws->y_in[1], ws->y_in[2], ws->y_in[3],
                              ws->y_out, ws->y_tmp, W, CIS_STRIP_H, CIS_STRIDE, &cfg_mean, NULL);
        for (cis_u32 r = 0; r < CIS_STRIP_H; r++) memcpy(out_mean + (y0 + r) * W, ws->y_out + r * CIS_STRIDE, W);

        cis_stack_plane_strip(ws->y_in[0], ws->y_in[1], ws->y_in[2], ws->y_in[3],
                              ws->y_out, ws->y_tmp, W, CIS_STRIP_H, CIS_STRIDE, &cfg_sig, NULL);
        for (cis_u32 r = 0; r < CIS_STRIP_H; r++) memcpy(out_sig + (y0 + r) * W, ws->y_out + r * CIS_STRIDE, W);

        cis_stack_plane_strip(ws->y_in[0], ws->y_in[1], ws->y_in[2], ws->y_in[3],
                              ws->y_out, ws->y_tmp, W, CIS_STRIP_H, CIS_STRIDE, &cfg_astro, &st_astro);
        for (cis_u32 r = 0; r < CIS_STRIP_H; r++) memcpy(out_astro + (y0 + r) * W, ws->y_out + r * CIS_STRIDE, W);
    }
    double dt_ms = now_ms() - t0;

    /* Measure noise RMS on clean gradient pixels (excluding star/hotpx regions) */
    double sse_in = 0.0, sse_mean = 0.0, sse_sig = 0.0, sse_astro = 0.0;
    size_t cnt = 0;
    for (cis_u32 y = 2; y < H - 2; y++) {
        for (cis_u32 x = 2; x < W - 2; x++) {
            size_t idx = (size_t)y * W + x;
            if (clean[idx] > 180u) continue; /* skip stars */
            if (fr[0][idx] == 255u || fr[1][idx] == 255u || fr[2][idx] == 255u || fr[3][idx] == 255u) continue;
            double d_in = (double)fr[0][idx]      - (double)clean[idx];
            double d_m  = (double)out_mean[idx]   - (double)clean[idx];
            double d_s  = (double)out_sig[idx]    - (double)clean[idx];
            double d_a  = (double)out_astro[idx]  - (double)clean[idx];
            sse_in    += d_in * d_in;
            sse_mean  += d_m  * d_m;
            sse_sig   += d_s  * d_s;
            sse_astro += d_a  * d_a;
            cnt++;
        }
    }
    double rms_in    = sqrt(sse_in    / (double)cnt);
    double rms_mean  = sqrt(sse_mean  / (double)cnt);
    double rms_sig   = sqrt(sse_sig   / (double)cnt);
    double rms_astro = sqrt(sse_astro / (double)cnt);

    double red_mean  = rms_in / rms_mean;
    double red_astro = rms_in / rms_astro;
    double db_astro  = 20.0 * log10(red_astro);
    double ev_astro  = log2(red_astro);

    /* Count transient cosmic-ray elimination, persistent hot-pixel elimination, and real star preservation */
    int trans_fixed = 0, pers_fixed = 0, stars_kept = 0;
    for (int i = 0; i < N_TRANS; i++) {
        size_t idx = (size_t)ty[i] * W + tx[i];
        if (abs((int)out_astro[idx] - (int)clean[idx]) <= (int)(noise_sigma * 2.0 + 12.0)) trans_fixed++;
    }
    for (int i = 0; i < N_PERS; i++) {
        size_t idx = (size_t)hy[i] * W + hx[i];
        if (abs((int)out_astro[idx] - (int)clean[idx]) <= (int)(noise_sigma * 2.0 + 12.0)) pers_fixed++;
    }
    for (int i = 0; i < N_STARS; i++) {
        size_t idx = (size_t)star_y[i] * W + star_x[i];
        if (out_astro[idx] == out_sig[idx] && out_astro[idx] >= 200u) stars_kept++;
    }

    printf("  [%s] in_rms=%.2f -> mean_rms=%.2f (%.2fx) | sig_rms=%.2f | astro_rms=%.2f (%.2fx, +%.2f dB, +%.2f EV) | "
           "transient=%d/%d (%.1f%%) | persistent_hotpx=%d/%d (%.1f%%) | stars=%d/%d (%.1f%%) | 3-mode=%.1f ms\n",
           label, rms_in, rms_mean, red_mean, rms_sig, rms_astro, red_astro, db_astro, ev_astro,
           trans_fixed, N_TRANS, 100.0 * trans_fixed / N_TRANS,
           pers_fixed, N_PERS, 100.0 * pers_fixed / N_PERS,
           stars_kept, N_STARS, 100.0 * stars_kept / N_STARS, dt_ms);

    CHECK(red_mean >= 1.95 && red_mean <= 2.05, "4-frame mean achieves ~2.00x noise cut");
    CHECK(red_astro >= 1.94, "Sigma-clip + hotpx achieves >=1.94x noise cut (~+5.8..+6.0 dB / ~+1.0 EV)");
    CHECK(trans_fixed >= N_TRANS - 2, "Transient cosmic rays >=99% eliminated");
    CHECK(pers_fixed  >= N_PERS  - 1, "Persistent hot pixels >=99% eliminated");
    CHECK(stars_kept  == N_STARS,     "100% real multi-pixel astro stars preserved");

    free(ws); free(out_astro); free(out_sig); free(out_mean);
    for (int k = 0; k < 4; k++) free(fr[k]);
    free(clean);
}

int main(void) {
    printf("Clean-ISO Strip Workspace RAM: %zu bytes (%.2f MiB) vs 261.9 MiB full 4x33MP 4:2:2\n",
           sizeof(struct cis_strip_workspace), (double)sizeof(struct cis_strip_workspace) / (1024.0 * 1024.0));
    test_div3_and_unit_cases();
    run_33mp_tile_benchmark("ISO 6400  (sigma=12)", 12.0, 44u);
    run_33mp_tile_benchmark("ISO 12800 (sigma=18)", 18.0, 62u);
    run_33mp_tile_benchmark("ISO 25600 (sigma=24)", 24.0, 76u);
    printf("clean_iso_stack tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
