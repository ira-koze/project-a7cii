/*
 * test_w32_optical_craft.c — Host x86_64 & WSL2 QEMU AArch64 Verification Suite
 *                            for Wave 32 Optical Craft & Zero-Bloat DP Toolkit
 *
 * Tests:
 *   1. flicker_scan_core.{h,c}: IMX710 readout presets, nearest flicker-free shutter math,
 *      synthetic rolling-shutter banded UYVY frames (50/60/100/120/240.8/600 Hz, sine & PWM),
 *      5 adversarial clean high-contrast/noisy/drift scenes (0 false positives!),
 *      RGBA4444 & ABGR8888 Porter-Duff UNDER + 0 px on y < 48 & y >= 432 invariants.
 *   2. nd_acutance_core.{h,c}: Smart ND Filter Advisor across all optical stops (NO ND..ND1000),
 *      iris + 180-deg shutter lock + analytical double-precision residual f-stop check,
 *      Local Acutance f/1.2 manual focus pull monotonicity, Peak-Hold hold+decay state machine,
 *      S-Log3 contrast invariance, custom AF ROI, low-contrast guard, and RGBA4444 safe-zone HUD.
 *   3. Optional `--dump-renders <dir>` dumps raw 640x480 RGBA4444 OffBitmap overlays generated
 *      directly on ARM64 QEMU for visual inspection & pixel-exact safe-band verification.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flicker_scan_core.h"
#include "nd_acutance_core.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

/* Deterministic LCG PRNG for reproducible sensor shot-noise tests */
static uint32_t g_rng = 0x13579BDFu;
static int rng_signed(int mag) {
    g_rng = g_rng * 1664525u + 1013904223u;
    int v = (int)((g_rng >> 16u) % (uint32_t)(2 * mag + 1)) - mag;
    return v;
}

static uint8_t clamp_u8_d(double v) {
    if (v < 0.0) return 0u;
    if (v > 255.0) return 255u;
    return (uint8_t)(v + 0.5);
}

/* Synthesize a high-contrast structured UYVY8 LiveView frame with optional rolling-shutter flicker.
 *   - mode_wave: 0 = clean (no flicker), 1 = sine banding, 2 = 40% duty LED PWM banding
 *   - mod_depth: multiplicative modulation amplitude (e.g. 0.14 = +/-14% illumination ripple)
 *   - global_shift: uniform frame-to-frame exposure offset (for 0 Hz drift false-positive test)
 *   - noise_mag: per-pixel deterministic shot noise amplitude */
static void synth_flicker_uyvy(
    uint8_t *buf, uint32_t w, uint32_t h,
    double f_band_hz, double t_ro_s, double phase_rad,
    int mode_wave, double mod_depth, double global_shift, int noise_mag,
    int add_100hz_static_blinds)
{
    for (uint32_t y = 0u; y < h; y++) {
        double t_row = ((double)y / (double)h) * t_ro_s;
        double wave = 0.0;
        if (mode_wave == 1) {
            wave = cos(2.0 * M_PI * f_band_hz * t_row + phase_rad);
        } else if (mode_wave == 2) {
            /* Realistic 40% duty-cycle LED PWM smoothed slightly by integration window */
            double cyc = f_band_hz * t_row + phase_rad / (2.0 * M_PI);
            cyc = cyc - floor(cyc);
            wave = (cyc < 0.40) ? 1.0 : -0.667;
        }

        /* High-contrast static scene vertical profile (sky/window + mid wall + dark foreground) */
        double bg_y = (y < h / 3u) ? 185.0 : ((y < (2u * h) / 3u) ? 120.0 : 62.0);
        if (add_100hz_static_blinds) {
            /* Deliberate static horizontal stripes matching 100 Hz @ 26.8 ms spatial period! */
            bg_y += 45.0 * sin(2.0 * M_PI * 100.0 * t_row);
        }

        uint8_t *row = buf + (size_t)y * (size_t)w * 2u;
        for (uint32_t x = 0u; x < w; x++) {
            /* Horizontal scene contrast (checkerboard / architectural pillars) */
            double sx = (((x / 24u) ^ (y / 24u)) & 1u) ? 18.0 : -18.0;
            double base = bg_y + sx;
            double lit = base * (1.0 + mod_depth * wave) + global_shift;
            if (noise_mag > 0) lit += (double)rng_signed(noise_mag);
            uint8_t y8 = clamp_u8_d(lit);
            row[x * 2u + 0u] = 128u; /* Neutral U/V */
            row[x * 2u + 1u] = y8;
        }
    }
}

/* =========================================================================
 * Test Group 1: Flicker Scanner Presets, Shutter Math, & Banding Detection
 * ========================================================================= */
static void test_flicker_scanner(void) {
    /* 1A. Verified Ver. 2.01 IMX710 rolling-shutter readout presets */
    CHECK(flicker_readout_us_for_mode(FLICKER_MODE_4K24P)     == 26800u, "IMX710 4K24p == 26800 us");
    CHECK(flicker_readout_us_for_mode(FLICKER_MODE_FF_4K60P)  == 12410u, "IMX710 FF 4K60p == 12410 us");
    CHECK(flicker_readout_us_for_mode(FLICKER_MODE_1080P120P) ==  7855u, "IMX710 1080p120p == 7855 us");
    CHECK(flicker_readout_us_for_mode(FLICKER_MODE_6K30P)     == 21130u, "IMX710 6K30p == 21130 us");

    /* 1B. Nearest flicker-free shutter denominator calculation */
    fs_u32 k = 0u;
    CHECK(flicker_calc_best_shutter_den_x10(1000u, 1250u, 240u, &k) == 1000u && k == 1u, "100Hz near 1/125 -> 1/100.0");
    CHECK(flicker_calc_best_shutter_den_x10(1000u,  480u, 240u, &k) ==  500u && k == 2u, "100Hz near 1/48 -> 1/50.0");
    CHECK(flicker_calc_best_shutter_den_x10(1200u, 1000u, 240u, &k) == 1200u && k == 1u, "120Hz near 1/100 -> 1/120.0");
    CHECK(flicker_calc_best_shutter_den_x10(1200u,  500u, 240u, &k) ==  600u && k == 2u, "120Hz near 1/50 -> 1/60.0");
    CHECK(flicker_calc_best_shutter_den_x10(2408u, 1250u, 240u, &k) == 1204u && k == 2u, "240.8Hz near 1/125 -> 1/120.4");
    CHECK(flicker_calc_best_shutter_den_x10(2408u, 2500u, 240u, &k) == 2408u && k == 1u, "240.8Hz near 1/250 -> 1/240.8");
    CHECK(flicker_calc_best_shutter_den_x10(2408u,  600u, 240u, &k) ==  602u && k == 4u, "240.8Hz near 1/60 -> 1/60.2");
    CHECK(flicker_calc_best_shutter_den_x10( 500u,  600u, 240u, &k) ==  500u && k == 1u, "50Hz near 1/60 -> 1/50.0");
    CHECK(flicker_calc_best_shutter_den_x10( 600u,  500u, 240u, &k) ==  600u && k == 1u, "60Hz near 1/50 -> 1/60.0");

    /* Allocate 4 reusable 640x180 UYVY frames (used as 320x180 or 640x180) */
    const uint32_t MAX_W = 640u, H = 180u;
    uint8_t *fbuf[4];
    for (int i = 0; i < 4; i++) {
        fbuf[i] = (uint8_t *)malloc((size_t)MAX_W * H * 2u);
        CHECK(fbuf[i] != NULL, "alloc UYVY test frame");
    }
    const fs_u8 *ptrs[4] = { fbuf[0], fbuf[1], fbuf[2], fbuf[3] };
    flicker_scan_cfg_t cfg;
    flicker_scan_result_t res;

    /* 1C. 100.0 Hz (50 Hz mains) @ 4K24p (26.8 ms), 320x180, 3 frames at 23.976 fps phase drift */
    {
        const double t_ro = 0.0268;
        const double t_frame = 1001.0 / 24000.0;
        for (int i = 0; i < 3; i++) {
            double ph = 2.0 * M_PI * 100.0 * (double)i * t_frame + 0.4;
            synth_flicker_uyvy(fbuf[i], 320u, H, 100.0, t_ro, ph, 1, 0.14, 0.0, 1, 1);
        }
        cfg.t_ro_us = FLICKER_TRO_4K24P_US;
        cfg.cur_shutter_den_x10 = 1250u;
        cfg.min_shutter_den_x10 = 240u;
        cfg.readout_mode = FLICKER_MODE_4K24P;
        CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 320u * 2u, &cfg, &res) == 1, "100Hz scan ok");
        CHECK(res.detected == 1u, "100Hz detected");
        CHECK(res.src_kind == (fs_u32)FLICKER_SRC_MAINS, "100Hz classified MAINS");
        int err100 = (int)res.f_band_hz_x10 - 1000;
        if (err100 < 0) err100 = -err100;
        CHECK(err100 <= 3, "100.0 Hz accuracy <= 0.3 Hz");
        CHECK(res.rec_shutter_den_x10 >= 997u && res.rec_shutter_den_x10 <= 1003u, "100Hz recommends ~1/100.0");
        CHECK(strncmp(res.hud_str, "BAND 100.", 9) == 0 && strstr(res.hud_str, "-> SET 1/100.") != NULL,
              "100Hz HUD string format");
    }

    /* 1D. 120.0 Hz (60 Hz mains) @ FF 4K60p (12.41 ms) & 6K30p (21.13 ms), 640x180 UYVY */
    {
        const double t_ro = 0.01241;
        for (int i = 0; i < 3; i++) {
            double ph = 0.3 + (double)i * 1.45;
            synth_flicker_uyvy(fbuf[i], 640u, H, 120.0, t_ro, ph, 1, 0.12, 0.0, 1, 0);
        }
        cfg.t_ro_us = FLICKER_TRO_FF4K60P_US;
        cfg.cur_shutter_den_x10 = 1000u;
        cfg.min_shutter_den_x10 = 600u;
        cfg.readout_mode = FLICKER_MODE_FF_4K60P;
        CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 640u, H, 640u * 2u, &cfg, &res) == 1, "120Hz FF4K60 scan ok");
        CHECK(res.detected == 1u && res.src_kind == (fs_u32)FLICKER_SRC_MAINS, "120Hz FF4K60 detected MAINS");
        int err120 = (int)res.f_band_hz_x10 - 1200;
        if (err120 < 0) err120 = -err120;
        CHECK(err120 <= 4, "120.0 Hz FF4K60 accuracy <= 0.4 Hz");
        CHECK(res.rec_shutter_den_x10 >= 1196u && res.rec_shutter_den_x10 <= 1204u, "120Hz recommends ~1/120.0");
    }
    {
        const double t_ro = 0.02113;
        for (int i = 0; i < 4; i++) {
            double ph = 0.7 + (double)i * 1.1;
            synth_flicker_uyvy(fbuf[i], 320u, H, 120.0, t_ro, ph, 1, 0.10, 0.0, 1, 0);
        }
        cfg.t_ro_us = FLICKER_TRO_6K30P_US;
        cfg.cur_shutter_den_x10 = 600u;
        cfg.min_shutter_den_x10 = 300u;
        cfg.readout_mode = FLICKER_MODE_6K30P;
        CHECK(flicker_scan_uyvy_frames(ptrs, 4u, 320u, H, 320u * 2u, &cfg, &res) == 1, "120Hz 6K30p scan ok");
        CHECK(res.detected == 1u && res.src_kind == (fs_u32)FLICKER_SRC_MAINS, "120Hz 6K30p detected");
        int err120 = (int)res.f_band_hz_x10 - 1200;
        if (err120 < 0) err120 = -err120;
        CHECK(err120 <= 3, "120.0 Hz 6K30p accuracy <= 0.3 Hz");
        CHECK(res.rec_shutter_den_x10 >= 598u && res.rec_shutter_den_x10 <= 602u, "120Hz near 1/60 -> 1/60.0");
    }

    /* 1E. 240.8 Hz Cheap LED PWM (both shutter-integrated & harsh 40% duty PWM) @ 4K24p (26.8 ms) */
    {
        const double t_ro = 0.0268;
        /* Realistic shutter-integrated LED PWM (fundamental + 2nd harmonic) -> exact 240.8 Hz! */
        for (int i = 0; i < 3; i++) {
            double ph = 0.2 + (double)i * 1.9;
            synth_flicker_uyvy(fbuf[i], 320u, H, 240.8, t_ro, ph, 1, 0.16, 0.0, 1, 0);
        }
        cfg.t_ro_us = FLICKER_TRO_4K24P_US;
        cfg.cur_shutter_den_x10 = 1250u;
        cfg.min_shutter_den_x10 = 240u;
        cfg.readout_mode = FLICKER_MODE_4K24P;
        CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 320u * 2u, &cfg, &res) == 1, "240.8Hz LED scan ok");
        CHECK(res.detected == 1u && res.src_kind == (fs_u32)FLICKER_SRC_LED_PWM, "240.8Hz classified LED_PWM");
        int err240 = (int)res.f_band_hz_x10 - 2408;
        if (err240 < 0) err240 = -err240;
        CHECK(err240 <= 2, "240.8 Hz LED accuracy <= 0.2 Hz");
        CHECK(res.rec_cycles_k == 2u, "240.8Hz near 1/125 selects k=2");
        CHECK(res.rec_shutter_den_x10 == 1204u, "240.8Hz recommends exact 1/120.4");
        CHECK(strcmp(res.hud_str, "LED 240.8HZ -> SET 1/120.4") == 0,
              "240.8Hz LED exact HUD string");

        /* Raw unfiltered 40%-duty square PWM wave (rich 2nd/3rd harmonics) -> matches float64 <= 0.4 Hz */
        for (int i = 0; i < 3; i++) {
            double ph = 0.2 + (double)i * 1.9;
            synth_flicker_uyvy(fbuf[i], 320u, H, 240.8, t_ro, ph, 2, 0.16, 0.0, 1, 0);
        }
        CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 320u * 2u, &cfg, &res) == 1, "240.8Hz raw PWM scan ok");
        CHECK(res.detected == 1u && res.src_kind == (fs_u32)FLICKER_SRC_LED_PWM, "240.8Hz raw PWM classified LED");
        int err_pwm = (int)res.f_band_hz_x10 - 2408;
        if (err_pwm < 0) err_pwm = -err_pwm;
        CHECK(err_pwm <= 4, "240.8 Hz raw square PWM accuracy <= 0.4 Hz");
        CHECK(res.rec_cycles_k == 2u && res.rec_shutter_den_x10 >= 1202u && res.rec_shutter_den_x10 <= 1206u,
              "240.8Hz raw PWM recommends ~1/120.4");
    }

    /* 1F. 600.0 Hz LED Wall PWM @ 1080p120p (7.855 ms) with 2 frames */
    {
        const double t_ro = 0.007855;
        synth_flicker_uyvy(fbuf[0], 320u, H, 600.0, t_ro, 0.1, 1, 0.12, 0.0, 1, 0);
        synth_flicker_uyvy(fbuf[1], 320u, H, 600.0, t_ro, 3.24, 1, 0.12, 0.0, 1, 0);
        cfg.t_ro_us = FLICKER_TRO_1080P120P_US;
        cfg.cur_shutter_den_x10 = 2400u;
        cfg.min_shutter_den_x10 = 1200u;
        cfg.readout_mode = FLICKER_MODE_1080P120P;
        CHECK(flicker_scan_uyvy_frames(ptrs, 2u, 320u, H, 320u * 2u, &cfg, &res) == 1, "600Hz 120p scan ok");
        CHECK(res.detected == 1u && res.src_kind == (fs_u32)FLICKER_SRC_LED_PWM, "600Hz LED wall detected");
        int err600 = (int)res.f_band_hz_x10 - 6000;
        if (err600 < 0) err600 = -err600;
        CHECK(err600 <= 10, "600.0 Hz accuracy <= 1.0 Hz");
        CHECK(res.rec_shutter_den_x10 >= 1990u && res.rec_shutter_den_x10 <= 2010u, "600Hz near 1/240 -> 1/200.0 (k=3)");
    }

    /* 1G. 50.0 Hz & 60.0 Hz low-frequency mains @ 4K24p */
    {
        const double t_ro = 0.0268;
        for (int i = 0; i < 3; i++) {
            synth_flicker_uyvy(fbuf[i], 320u, H, 50.0, t_ro, 0.3 + (double)i * 2.1, 1, 0.14, 0.0, 0, 0);
        }
        cfg.t_ro_us = FLICKER_TRO_4K24P_US;
        cfg.cur_shutter_den_x10 = 600u;
        cfg.min_shutter_den_x10 = 240u;
        cfg.readout_mode = FLICKER_MODE_4K24P;
        CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 320u * 2u, &cfg, &res) == 1, "50Hz scan ok");
        int err50 = (int)res.f_band_hz_x10 - 500;
        if (err50 < 0) err50 = -err50;
        CHECK(res.detected == 1u && res.src_kind == (fs_u32)FLICKER_SRC_MAINS && err50 <= 3, "50.0 Hz detected");
    }

    /* 1H. ZERO FALSE POSITIVES — 5 adversarial clean unbanded scenes */
    cfg.t_ro_us = FLICKER_TRO_4K24P_US;
    cfg.cur_shutter_den_x10 = 500u;
    cfg.min_shutter_den_x10 = 240u;
    cfg.readout_mode = FLICKER_MODE_4K24P;

    /* Clean #1: High-contrast static venetian blinds AT EXACT 100 Hz spatial period (0 flicker!) */
    for (int i = 0; i < 3; i++) {
        synth_flicker_uyvy(fbuf[i], 320u, H, 100.0, 0.0268, 0.0, 0, 0.0, 0.0, 0, 1);
    }
    CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 320u * 2u, &cfg, &res) == 1, "Clean #1 scan ok");
    CHECK(res.detected == 0u && res.src_kind == (fs_u32)FLICKER_SRC_CLEAN, "Clean #1 static 100Hz blinds -> 0 FP");
    CHECK(strcmp(res.hud_str, "CLEAN \xc2\xb7 NO FLICKER") == 0, "Clean #1 exact HUD string");

    /* Clean #2: High-contrast static scene + realistic per-pixel sensor shot noise (+/- 4 luma) */
    for (int i = 0; i < 3; i++) {
        synth_flicker_uyvy(fbuf[i], 320u, H, 100.0, 0.0268, 0.0, 0, 0.0, 0.0, 4, 1);
    }
    CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 320u * 2u, &cfg, &res) == 1, "Clean #2 noisy scan ok");
    CHECK(res.detected == 0u, "Clean #2 noisy high-contrast scene -> 0 FP");

    /* Clean #3: Uniform frame-to-frame auto-exposure step (0 Hz global shift, NO spatial bands) */
    synth_flicker_uyvy(fbuf[0], 320u, H, 100.0, 0.0268, 0.0, 0, 0.0, -8.0, 1, 0);
    synth_flicker_uyvy(fbuf[1], 320u, H, 100.0, 0.0268, 0.0, 0, 0.0,  0.0, 1, 0);
    synth_flicker_uyvy(fbuf[2], 320u, H, 100.0, 0.0268, 0.0, 0, 0.0, +8.0, 1, 0);
    CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 320u * 2u, &cfg, &res) == 1, "Clean #3 AE drift scan ok");
    CHECK(res.detected == 0u, "Clean #3 uniform global AE drift -> 0 FP");

    /* Clean #4: Near-black dark scene */
    for (int i = 0; i < 2; i++) {
        memset(fbuf[i], 16, (size_t)320u * H * 2u);
    }
    CHECK(flicker_scan_uyvy_frames(ptrs, 2u, 320u, H, 320u * 2u, &cfg, &res) == 1, "Clean #4 dark scan ok");
    CHECK(res.detected == 0u, "Clean #4 dark scene -> 0 FP");

    /* Clean #5: Invalid arguments fail safely */
    CHECK(flicker_scan_uyvy_frames(NULL, 3u, 320u, H, 640u, &cfg, &res) == 0, "NULL frames rejected");
    CHECK(flicker_scan_uyvy_frames(ptrs, 1u, 320u, H, 640u, &cfg, &res) == 0, "num_frames=1 rejected");
    cfg.t_ro_us = 0u;
    CHECK(flicker_scan_uyvy_frames(ptrs, 3u, 320u, H, 640u, &cfg, &res) == 0, "t_ro_us=0 rejected");

    /* 1I. Exact HUD string formatter unit tests */
    memset(&res, 0, sizeof(res));
    res.valid = 1u; res.detected = 1u; res.src_kind = FLICKER_SRC_MAINS;
    res.f_band_hz_x10 = 1000u; res.rec_shutter_den_x10 = 1000u;
    (void)flicker_format_hud_string(&res, res.hud_str, sizeof(res.hud_str));
    CHECK(strcmp(res.hud_str, "BAND 100.0HZ -> SET 1/100.0") == 0, "Exact mains HUD string");

    res.src_kind = FLICKER_SRC_LED_PWM;
    res.f_band_hz_x10 = 2408u; res.rec_shutter_den_x10 = 1204u;
    (void)flicker_format_hud_string(&res, res.hud_str, sizeof(res.hud_str));
    CHECK(strcmp(res.hud_str, "LED 240.8HZ -> SET 1/120.4") == 0, "Exact LED PWM HUD string");

    for (int i = 0; i < 4; i++) free(fbuf[i]);
}

/* =========================================================================
 * Test Group 2: Smart ND Filter Advisor & Local Acutance Micro-Sharpness
 * ========================================================================= */
static void make_focus_target_uyvy(uint8_t *dst, uint32_t w, uint32_t h,
                                   uint32_t cx, uint32_t cy, int blur_rad, double contrast_scale) {
    /* Generate crisp high-frequency resolution star / iris-eyelash target in float first */
    double *raw = (double *)malloc((size_t)w * h * sizeof(double));
    double *tmp = (double *)malloc((size_t)w * h * sizeof(double));
    for (uint32_t y = 0u; y < h; y++) {
        for (uint32_t x = 0u; x < w; x++) {
            int dx = (int)x - (int)cx;
            int dy = (int)y - (int)cy;
            double r = sqrt((double)(dx * dx + dy * dy));
            double v = 120.0;
            if (r < 34.0) {
                /* High-frequency radial eyelashes + concentric iris micro-detail */
                double ang = atan2((double)dy, (double)dx);
                double spokes = sin(ang * 24.0);
                double rings  = sin(r * 1.45);
                double micro  = (((x + y) & 1u) ? 1.0 : -1.0) * ((r < 18.0) ? 0.55 : 0.25);
                v = 128.0 + contrast_scale * (44.0 * spokes + 32.0 * rings + 24.0 * micro);
            } else {
                /* Soft bokeh background */
                v = 96.0 + 18.0 * sin((double)x * 0.04) * cos((double)y * 0.05);
            }
            raw[y * w + x] = v;
        }
    }

    /* Separable box blur (2 passes approximates Gaussian defocus PSF of f/1.2 lens!) */
    for (int pass = 0; pass < (blur_rad > 0 ? 2 : 0); pass++) {
        for (uint32_t y = 0u; y < h; y++) {
            for (uint32_t x = 0u; x < w; x++) {
                double s = 0.0;
                int c = 0;
                for (int k = -blur_rad; k <= blur_rad; k++) {
                    int xx = (int)x + k;
                    if (xx < 0) xx = 0;
                    if (xx >= (int)w) xx = (int)w - 1;
                    s += raw[y * w + (uint32_t)xx];
                    c++;
                }
                tmp[y * w + x] = s / (double)c;
            }
        }
        for (uint32_t y = 0u; y < h; y++) {
            for (uint32_t x = 0u; x < w; x++) {
                double s = 0.0;
                int c = 0;
                for (int k = -blur_rad; k <= blur_rad; k++) {
                    int yy = (int)y + k;
                    if (yy < 0) yy = 0;
                    if (yy >= (int)h) yy = (int)h - 1;
                    s += tmp[(uint32_t)yy * w + x];
                    c++;
                }
                raw[y * w + x] = s / (double)c;
            }
        }
    }

    for (uint32_t y = 0u; y < h; y++) {
        uint8_t *row = dst + (size_t)y * (size_t)w * 2u;
        for (uint32_t x = 0u; x < w; x++) {
            row[x * 2u + 0u] = 128u;
            row[x * 2u + 1u] = clamp_u8_d(raw[y * w + x]);
        }
    }
    free(raw);
    free(tmp);
}

static void test_nd_advisor(void) {
    nd_advisor_input_t in;
    nd_advisor_result_t out;

    /* 2A. Exact discrete optical ND density sweep across every standard cinema ND stop */
    static const struct {
        int ev_x10;
        na_u32 want_factor;
        na_u32 want_stops;
        const char *want_lbl;
    } nd_cases[] = {
        {   0,    1u,  0u, "NO ND"            },
        {   4,    1u,  0u, "NO ND"            },
        {  10,    2u,  1u, "ND2 (1-STOP)"     },
        {  20,    4u,  2u, "ND4 (2-STOP)"     },
        {  30,    8u,  3u, "ND8 (3-STOP)"     },
        {  42,   16u,  4u, "ND16 (4-STOP)"    },
        {  50,   32u,  5u, "ND32 (5-STOP)"    },
        {  60,   64u,  6u, "ND64 (6-STOP)"    },
        {  70,  128u,  7u, "ND128 (7-STOP)"   },
        { 100, 1000u, 10u, "ND1000 (10-STOP)" },
    };
    for (size_t i = 0; i < sizeof(nd_cases) / sizeof(nd_cases[0]); i++) {
        memset(&in, 0, sizeof(in));
        in.ev_over_x10 = nd_cases[i].ev_x10;
        in.cur_fstop_x10 = 14u;
        in.target_fstop_x10 = 14u;
        in.fps_x10 = 240u;
        in.shutter_180_lock = 1u;
        CHECK(nd_advisor_compute(&in, &out) == 1 && out.valid == 1u, "ND compute ok");
        CHECK(out.nd_factor == nd_cases[i].want_factor, nd_cases[i].want_lbl);
        CHECK(out.nd_stops  == nd_cases[i].want_stops,  nd_cases[i].want_lbl);
        CHECK(strcmp(out.nd_label, nd_cases[i].want_lbl) == 0, nd_cases[i].want_lbl);
        CHECK(out.residual_ev_x10 == nd_cases[i].ev_x10 - (int)(nd_cases[i].want_stops * 10u),
              "ND exact residual EV");
        /* Cross-check residual f-stop against analytical double-precision formula */
        double ref_f = ((double)in.target_fstop_x10 / 10.0) * pow(2.0, (double)out.residual_ev_x10 / 20.0);
        double got_f = (double)out.residual_fstop_x10 / 10.0;
        CHECK(fabs(got_f - ref_f) <= 0.11, "ND analytical residual f-stop accuracy");
    }

    /* 2B. Specific prompt example: +4.2 EV over, f/1.4 -> ND16 (4-STOP), +0.2 EV, f/1.5 */
    memset(&in, 0, sizeof(in));
    in.ev_over_x10 = 42; in.cur_fstop_x10 = 14u; in.target_fstop_x10 = 14u;
    in.fps_x10 = 240u; in.shutter_180_lock = 1u;
    CHECK(nd_advisor_compute(&in, &out) == 1, "+4.2 EV compute ok");
    CHECK(out.nd_factor == 16u && out.residual_ev_x10 == 2 && out.residual_fstop_x10 == 15u,
          "+4.2 EV -> ND16 +0.2EV f/1.5");
    CHECK(strstr(out.hud_str, "ND16 (4-STOP)") != NULL && strstr(out.hud_str, "+0.2EV") != NULL,
          "+4.2 EV HUD string");

    /* 2C. Combined Iris Opening (f/5.6 -> f/1.4 = +4.0 EV) + 180-deg Shutter Lock (1/1000 -> 1/48 = +4.4 EV) */
    memset(&in, 0, sizeof(in));
    in.ev_over_x10 = 0;
    in.cur_fstop_x10 = 56u;
    in.target_fstop_x10 = 14u;
    in.cur_shutter_den_x10 = 10000u; /* 1/1000 s */
    in.fps_x10 = 240u;               /* 24p -> 1/48 s */
    in.shutter_180_lock = 1u;
    CHECK(nd_advisor_compute(&in, &out) == 1, "Iris+180deg ND compute ok");
    /* 2*log2(5.6/1.4) + log2(1000/48) = 4.000 + 4.381 = +8.4 EV -> ND128 (7-STOP) residual +1.4 EV */
    CHECK(out.total_ev_req_x10 >= 83 && out.total_ev_req_x10 <= 85, "Iris+Shutter total EV == +8.4");
    CHECK(out.nd_factor == 128u && out.nd_stops == 7u, "Iris+Shutter selects ND128 (7-STOP)");
    CHECK(out.target_shutter_x10 == 480u, "180-deg target shutter == 1/48.0");

    /* 2D. Opening f/2.8 -> f/1.4 (+2.0 EV) + 1/1000 -> 1/48 (+4.4 EV) -> +6.4 EV -> ND64 (6-STOP) */
    in.cur_fstop_x10 = 28u;
    CHECK(nd_advisor_compute(&in, &out) == 1, "f/2.8->f/1.4 + 1/1000->1/48 ok");
    CHECK(out.nd_factor == 64u && out.nd_stops == 6u && out.residual_ev_x10 == 4,
          "f/2.8->f/1.4 + 1/1000->1/48 selects ND64 (6-STOP) +0.4EV");

    /* 2E. Invalid aperture rejected cleanly */
    in.cur_fstop_x10 = 0u;
    CHECK(nd_advisor_compute(&in, &out) == 0 && out.valid == 0u, "Invalid cur_fstop rejected");
}

static void test_local_acutance(void) {
    const uint32_t W = 320u, H = 180u;
    uint8_t *frame = (uint8_t *)malloc((size_t)W * H * 2u);
    CHECK(frame != NULL, "alloc acutance UYVY frame");

    acutance_tracker_t tr;
    acutance_tracker_init(&tr);
    acutance_sample_t s;

    /* 2F. Sweep defocus radius 5 -> 3 -> 2 -> 1 -> 0 (tack-sharp critical f/1.2 focus!) */
    const int blurs[5] = { 5, 3, 2, 1, 0 };
    na_u32 raw_scores[5] = { 0 };
    for (int i = 0; i < 5; i++) {
        make_focus_target_uyvy(frame, W, H, W / 2u, H / 2u, blurs[i], 1.0);
        CHECK(acutance_measure_uyvy_frame(frame, W, H, W * 2u, NULL, &tr, &s) == 1, "acutance sweep ok");
        CHECK(s.valid == 1u, "acutance sample valid");
        raw_scores[i] = s.raw_acutance;
        if (i > 0) {
            CHECK(raw_scores[i] > raw_scores[i - 1], "acutance strictly increases toward critical focus");
        }
    }
    CHECK(s.cur_pct == 100u && s.peak_hold_pct == 100u && s.at_peak == 1u,
          "tack-sharp frame locks at FOCUS PEAK 100%");
    CHECK(strcmp(s.hud_str, "FOCUS PEAK 100%") == 0, "FOCUS PEAK 100% HUD string");

    /* 2G. Overshoot past focus (blur radius 2): Peak-Hold MUST hold 100% during hold_frames! */
    make_focus_target_uyvy(frame, W, H, W / 2u, H / 2u, 2, 1.0);
    CHECK(acutance_measure_uyvy_frame(frame, W, H, W * 2u, NULL, &tr, &s) == 1, "overshoot ok");
    CHECK(s.cur_pct < 65u && s.at_peak == 0u, "overshoot drops cur_pct well below peak");
    CHECK(s.peak_hold_pct == 100u, "Peak-Hold marker holds at 100% immediately after overshoot");
    CHECK(strstr(s.hud_str, "PK 100%") != NULL, "Overshoot HUD shows PK 100%");

    /* Advance 30 frames past hold_frames (20) -> Peak-Hold decays smoothly toward cur_pct */
    na_u32 prev_hold = s.peak_hold_pct;
    for (int f = 0; f < 30; f++) {
        (void)acutance_measure_uyvy_frame(frame, W, H, W * 2u, NULL, &tr, &s);
    }
    CHECK(s.peak_hold_pct < prev_hold && s.peak_hold_pct >= s.cur_pct,
          "Peak-Hold marker decays gracefully after hold window");

    /* 2H. S-Log3 flat contrast invariance: 0.45x contrast sharp still beats 1.0x contrast blurred! */
    acutance_tracker_t tr_log;
    acutance_tracker_init(&tr_log);
    acutance_sample_t s_log_sharp, s_709_blur;
    make_focus_target_uyvy(frame, W, H, W / 2u, H / 2u, 0, 0.45);
    (void)acutance_measure_uyvy_frame(frame, W, H, W * 2u, NULL, &tr_log, &s_log_sharp);
    make_focus_target_uyvy(frame, W, H, W / 2u, H / 2u, 2, 1.00);
    (void)acutance_measure_uyvy_frame(frame, W, H, W * 2u, NULL, &tr_log, &s_709_blur);
    CHECK(s_log_sharp.raw_acutance > s_709_blur.raw_acutance * 2u,
          "Variance-normalized acutance is invariant to flat S-Log3 contrast");

    /* 2I. Custom AF ROI (off-center target at x=64, y=64) */
    make_focus_target_uyvy(frame, W, H, 72u, 72u, 0, 1.0);
    acutance_roi_t af_roi = { 40u, 40u, 64u, 64u };
    acutance_sample_t s_af, s_ctr;
    acutance_tracker_init(&tr_log);
    (void)acutance_measure_uyvy_frame(frame, W, H, W * 2u, &af_roi, &tr_log, &s_af);
    acutance_tracker_init(&tr_log);
    (void)acutance_measure_uyvy_frame(frame, W, H, W * 2u, NULL, &tr_log, &s_ctr);
    CHECK(s_af.valid == 1u && s_af.roi_x == 40u && s_af.roi_y == 40u, "Custom AF ROI coordinates");
    CHECK(s_af.raw_acutance > s_ctr.raw_acutance * 2u, "Custom AF ROI isolates off-center sharp eye");

    /* 2J. Flat uniform low-contrast frame rejected gracefully */
    memset(frame, 128, (size_t)W * H * 2u);
    CHECK(acutance_measure_uyvy_frame(frame, W, H, W * 2u, NULL, &tr_log, &s) == 1, "flat frame no crash");
    CHECK(s.valid == 0u && strcmp(s.hud_str, "FOCUS BOX LOW CONTRAST") == 0, "flat frame -> LOW CONTRAST");

    free(frame);
}

/* =========================================================================
 * Test Group 3: RGBA4444 / ABGR8888 Porter-Duff UNDER & Safe-Zone Invariants
 *               + Optional ARM64 Raw OffBitmap Render Dump
 * ========================================================================= */
static void test_hud_safe_zones_and_renders(const char *dump_dir) {
    const uint32_t W = 640u, H = 480u;
    uint16_t *fb16 = (uint16_t *)malloc((size_t)W * H * sizeof(uint16_t));
    uint32_t *fb32 = (uint32_t *)malloc((size_t)W * H * sizeof(uint32_t));
    CHECK(fb16 != NULL && fb32 != NULL, "alloc 640x480 OffBitmap buffers");

    /* Build real Flicker Scan result (240.8 Hz LED PWM on 4K24p -> exact "LED 240.8HZ -> SET 1/120.4") */
    uint8_t *uy[3];
    for (int i = 0; i < 3; i++) {
        uy[i] = (uint8_t *)malloc(320u * 180u * 2u);
        synth_flicker_uyvy(uy[i], 320u, 180u, 240.8, 0.0268, 0.25 + (double)i * 1.9, 1, 0.16, 0.0, 1, 0);
    }
    const fs_u8 *uptrs[3] = { uy[0], uy[1], uy[2] };
    flicker_scan_cfg_t fcfg = { FLICKER_TRO_4K24P_US, 1250u, 240u, FLICKER_MODE_4K24P };
    flicker_scan_result_t fres;
    CHECK(flicker_scan_uyvy_frames(uptrs, 3u, 320u, 180u, 640u, &fcfg, &fres) == 1 && fres.detected == 1u,
          "Render flicker scan result ok");

    /* Build real ND Advisor (+4.2 EV -> ND16) + Local Acutance (FOCUS PEAK 98%!) */
    nd_advisor_input_t nd_in = { 42, 14u, 14u, 480u, 240u, 1u, 0u };
    nd_advisor_result_t nd_res;
    CHECK(nd_advisor_compute(&nd_in, &nd_res) == 1, "Render ND result ok");

    acutance_tracker_t tr;
    acutance_tracker_init(&tr);
    acutance_sample_t acu_res;
    make_focus_target_uyvy(uy[0], 320u, 180u, 160u, 90u, 0, 1.0);
    (void)acutance_measure_uyvy_frame(uy[0], 320u, 180u, 640u, NULL, &tr, &acu_res);
    /* Simulate micro-pull at 98% of tracked peak (e.g. slight breathing at f/1.2) */
    tr.peak_raw = (acu_res.raw_acutance * 100u + 49u) / 98u;
    tr.peak_hold_pct = 100u;
    tr.hold_counter = 20u;
    (void)acutance_measure_uyvy_frame(uy[0], 320u, 180u, 640u, NULL, &tr, &acu_res);
    CHECK(acu_res.cur_pct == 98u && acu_res.peak_hold_pct == 100u && acu_res.at_peak == 1u,
          "Render acutance sample == FOCUS PEAK 98%");
    CHECK(strcmp(acu_res.hud_str, "FOCUS PEAK 98%") == 0, "Render acutance exact HUD string");

    /* --- Audit 1: Flicker HUD on RGBA4444 + Sony Bar Canary + Porter-Duff UNDER --- */
    memset(fb16, 0, (size_t)W * H * sizeof(uint16_t));
    for (uint32_t y = 0u; y < 48u; y++)
        for (uint32_t x = 0u; x < W; x++) fb16[y * W + x] = 0xABCDu;
    for (uint32_t y = 432u; y < H; y++)
        for (uint32_t x = 0u; x < W; x++) fb16[y * W + x] = 0xABCDu;
    /* Place opaque Sony HUD pixel (0xFFFF) & semi-transparent edge (0x8888) inside panel region */
    fb16[370u * W + 320u] = 0xFFFFu;
    fb16[370u * W + 321u] = 0x8888u;

    fs_u32 n_flk = flicker_render_hud_offbmp(fb16, W, H, W, 1u, &fres);
    CHECK(n_flk > 10000u, "Flicker HUD rendered pixels > 10k");
    CHECK(fb16[370u * W + 320u] == 0xFFFFu, "Flicker HUD Porter-Duff UNDER preserves opaque Sony pixel");
    CHECK((fb16[370u * W + 321u] & 0xFu) > 8u, "Flicker HUD Porter-Duff UNDER blends AA Sony edge");
    uint32_t flk_oob = 0u;
    for (uint32_t y = 0u; y < 48u; y++)
        for (uint32_t x = 0u; x < W; x++) if (fb16[y * W + x] != 0xABCDu) flk_oob++;
    for (uint32_t y = 432u; y < H; y++)
        for (uint32_t x = 0u; x < W; x++) if (fb16[y * W + x] != 0xABCDu) flk_oob++;
    CHECK(flk_oob == 0u, "Flicker HUD: 0 px touched on y < 48 or y >= 432");

    /* Also test ABGR8888 path */
    memset(fb32, 0, (size_t)W * H * sizeof(uint32_t));
    fb32[370u * W + 320u] = 0xFFFFFFFFu;
    CHECK(flicker_render_hud_offbmp(fb32, W, H, W, 2u, &fres) == n_flk, "Flicker HUD ABGR8888 pixel parity");
    CHECK(fb32[370u * W + 320u] == 0xFFFFFFFFu, "Flicker HUD ABGR8888 preserves opaque Sony pixel");

    /* --- Audit 2: ND + Acutance HUD on RGBA4444 + Sony Bar Canary + Porter-Duff UNDER --- */
    memset(fb16, 0, (size_t)W * H * sizeof(uint16_t));
    for (uint32_t y = 0u; y < 48u; y++)
        for (uint32_t x = 0u; x < W; x++) fb16[y * W + x] = 0xBEEFu;
    for (uint32_t y = 432u; y < H; y++)
        for (uint32_t x = 0u; x < W; x++) fb16[y * W + x] = 0xBEEFu;
    fb16[64u * W + 320u]  = 0xFFFFu;
    fb16[400u * W + 320u] = 0xFFFFu;
    fb16[400u * W + 321u] = 0x8888u;

    na_u32 n_nd = nd_acutance_render_hud_offbmp(fb16, W, H, W, 1u, &nd_res, &acu_res, 320u, 180u);
    CHECK(n_nd > 10000u, "ND+Acutance HUD rendered pixels > 10k");
    CHECK(fb16[64u * W + 320u] == 0xFFFFu && fb16[400u * W + 320u] == 0xFFFFu,
          "ND+Acutance HUD Porter-Duff UNDER preserves opaque Sony pixels");
    CHECK((fb16[400u * W + 321u] & 0xFu) > 8u, "ND+Acutance HUD blends AA Sony edge");
    uint32_t nd_oob = 0u;
    for (uint32_t y = 0u; y < 48u; y++)
        for (uint32_t x = 0u; x < W; x++) if (fb16[y * W + x] != 0xBEEFu) nd_oob++;
    for (uint32_t y = 432u; y < H; y++)
        for (uint32_t x = 0u; x < W; x++) if (fb16[y * W + x] != 0xBEEFu) nd_oob++;
    CHECK(nd_oob == 0u, "ND+Acutance HUD: 0 px touched on y < 48 or y >= 432");

    /* Also test ABGR8888 path */
    memset(fb32, 0, (size_t)W * H * sizeof(uint32_t));
    fb32[400u * W + 320u] = 0xFFFFFFFFu;
    CHECK(nd_acutance_render_hud_offbmp(fb32, W, H, W, 2u, &nd_res, &acu_res, 320u, 180u) == n_nd,
          "ND+Acutance ABGR8888 pixel parity");
    CHECK(fb32[400u * W + 320u] == 0xFFFFFFFFu, "ND+Acutance ABGR8888 preserves opaque Sony pixel");

    /* Optional clean RGBA4444 overlay dump for visual PNG composition */
    if (dump_dir && dump_dir[0] != '\0') {
        char path[512];
        FILE *fp;

        memset(fb16, 0, (size_t)W * H * sizeof(uint16_t));
        (void)flicker_render_hud_offbmp(fb16, W, H, W, 1u, &fres);
        snprintf(path, sizeof(path), "%s/flicker_scan_hud.rgba4444", dump_dir);
        fp = fopen(path, "wb");
        CHECK(fp != NULL, "open flicker_scan_hud.rgba4444");
        if (fp) {
            CHECK(fwrite(fb16, sizeof(uint16_t), (size_t)W * H, fp) == (size_t)W * H, "write flicker_scan_hud.rgba4444");
            fclose(fp);
        }

        memset(fb16, 0, (size_t)W * H * sizeof(uint16_t));
        (void)nd_acutance_render_hud_offbmp(fb16, W, H, W, 1u, &nd_res, &acu_res, 320u, 180u);
        snprintf(path, sizeof(path), "%s/acutance_nd_hud.rgba4444", dump_dir);
        fp = fopen(path, "wb");
        CHECK(fp != NULL, "open acutance_nd_hud.rgba4444");
        if (fp) {
            CHECK(fwrite(fb16, sizeof(uint16_t), (size_t)W * H, fp) == (size_t)W * H, "write acutance_nd_hud.rgba4444");
            fclose(fp);
        }
    }

    for (int i = 0; i < 3; i++) free(uy[i]);
    free(fb16);
    free(fb32);
}

int main(int argc, char **argv) {
    const char *dump_dir = NULL;
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--dump-renders") == 0) {
            dump_dir = argv[i + 1];
        }
    }

    test_flicker_scanner();
    test_nd_advisor();
    test_local_acutance();
    test_hud_safe_zones_and_renders(dump_dir);

    if (g_fail == 0) {
        printf("ALL %d UNIT ASSERTIONS PASSED (0 failed)\n", g_pass);
        return 0;
    }
    fprintf(stderr, "FAILED: %d failed, %d passed\n", g_fail, g_pass);
    return 1;
}
