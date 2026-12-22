/*
 * test_cinema_hud_pro.c — Host & WSL2 QEMU AArch64 Verification Suite for
 *                         Cinema Optics Telemetry Pro HUD (Wave 19 Mission 2)
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cinema_hud_pro.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

static void verify_dof_case(const char *label, chp_u32 f_mm, chp_u16 n_x10,
                            chp_u32 s_mm, chp_u32 coc_um) {
    struct chp_dof_result r;
    chp_calc_dof(f_mm, n_x10, s_mm, coc_um, &r);
    CHECK(r.valid == 1u, label);

    /* Analytical double-precision reference */
    double f   = (double)f_mm;
    double N   = (double)n_x10 / 10.0;
    double c   = (double)coc_um / 1000.0;
    double H   = (f * f) / (N * c) + f;
    double errH = fabs((double)r.hyperfocal_mm - H);
    if (errH > 1.5) {
        fprintf(stderr, "  %s H mismatch: got=%u ref=%.2f\n", label, r.hyperfocal_mm, H);
    }
    CHECK(errH <= 1.5, label);

    if (s_mm >= CHP_DIST_INF_MM) {
        CHECK(r.far_mm == CHP_DIST_INF_MM && r.is_hyperfocal == 1u &&
              fabs((double)r.near_mm - H) <= 1.5, label);
        return;
    }

    double s = (double)s_mm;
    double ref_near = (s * (H - f)) / (H + s - 2.0 * f);
    double errN = fabs((double)r.near_mm - ref_near);
    if (errN > 1.5) {
        fprintf(stderr, "  %s Near mismatch: got=%u ref=%.2f\n", label, r.near_mm, ref_near);
    }
    CHECK(errN <= 1.5, label);

    if (s >= H) {
        CHECK(r.far_mm == CHP_DIST_INF_MM && r.is_hyperfocal == 1u, label);
    } else {
        double ref_far = (s * (H - f)) / (H - s);
        double tol = (ref_far > 100000.0) ? (ref_far * 0.0005) : 2.0;
        double errF = fabs((double)r.far_mm - ref_far);
        if (errF > tol) {
            fprintf(stderr, "  %s Far mismatch: got=%u ref=%.2f\n", label, r.far_mm, ref_far);
        }
        CHECK(errF <= tol, label);
        CHECK(r.total_dof_mm == (r.far_mm - r.near_mm), label);
    }
}

static void test_optical_dof_suite(void) {
    /* Full-Frame (CoC = 0.030 mm) across 8 classic cinema focal lengths */
    verify_dof_case("24mm f/1.4 @ 1.5m FF",   24,  14,  1500, CHP_COC_FF_UM);
    verify_dof_case("35mm f/1.4 @ 2.0m FF",   35,  14,  2000, CHP_COC_FF_UM);
    verify_dof_case("50mm f/1.4 @ 2.0m FF",   50,  14,  2000, CHP_COC_FF_UM);
    verify_dof_case("50mm f/2.8 @ 5.0m FF",   50,  28,  5000, CHP_COC_FF_UM);
    verify_dof_case("85mm f/1.4 @ 3.0m FF",   85,  14,  3000, CHP_COC_FF_UM);
    verify_dof_case("135mm f/1.8 @ 4.0m FF", 135,  18,  4000, CHP_COC_FF_UM);
    verify_dof_case("200mm f/2.8 @ 10m FF",  200,  28, 10000, CHP_COC_FF_UM);
    verify_dof_case("35mm f/8.0 @ 6.0m FF (hyperfocal)", 35, 80, 6000, CHP_COC_FF_UM);
    verify_dof_case("50mm f/1.4 @ INF FF",    50,  14, CHP_DIST_INF_MM, CHP_COC_FF_UM);

    /* APS-C / Super35 (CoC = 0.019 mm) */
    verify_dof_case("24mm f/1.4 @ 2.0m APS-C", 24, 14,  2000, CHP_COC_APSC_UM);
    verify_dof_case("35mm f/2.8 @ 3.0m APS-C", 35, 28,  3000, CHP_COC_APSC_UM);
    verify_dof_case("50mm f/1.4 @ 2.0m APS-C", 50, 14,  2000, CHP_COC_APSC_UM);
    verify_dof_case("85mm f/2.0 @ 5.0m APS-C", 85, 20,  5000, CHP_COC_APSC_UM);

    /* Macro edge case (s very close to f -> clamped safely, no div-by-zero!) */
    struct chp_dof_result mac;
    chp_calc_dof(50, 28, 45, CHP_COC_FF_UM, &mac);
    CHECK(mac.valid == 1u && mac.near_mm > 0u && mac.far_mm >= mac.near_mm, "Macro s<=f safe clamp");

    /* Invalid inputs -> valid == 0 */
    chp_calc_dof(0, 28, 2000, CHP_COC_FF_UM, &mac);
    CHECK(mac.valid == 0u, "focal=0 -> invalid");
    chp_calc_dof(50, 0, 2000, CHP_COC_FF_UM, &mac);
    CHECK(mac.valid == 0u, "aperture=0 -> invalid");

    /* Tape monotonicity across 0.25m .. 32m .. INF */
    chp_u32 prev = 0;
    const chp_u32 dists[] = { 250, 350, 500, 750, 1000, 1500, 2000, 3500, 5000, 8000, 16000, 32000, CHP_DIST_INF_MM };
    for (size_t i = 0; i < sizeof(dists) / sizeof(dists[0]); i++) {
        chp_u32 x = chp_dist_to_tape_x(dists[i], 16, 600);
        if (i > 0) CHECK(x >= prev, "Focus tape strictly monotonic");
        prev = x;
    }
    CHECK(chp_dist_to_tape_x(250, 16, 600) == 16u, "Tape min == x0");
    CHECK(chp_dist_to_tape_x(CHP_DIST_INF_MM, 16, 600) == 615u, "Tape INF == x0+span-1");
}

static void test_hud_rendering_and_invariants(void) {
    const chp_u32 W = 720u, H = 480u;
    chp_u16 *fb4444 = (chp_u16 *)calloc((size_t)W * H, sizeof(chp_u16));
    chp_u32 *fb8888 = (chp_u32 *)calloc((size_t)W * H, sizeof(chp_u32));
    CHECK(fb4444 != NULL && fb8888 != NULL, "alloc test framebuffers");

    struct chp_telemetry t;
    memset(&t, 0, sizeof(t));
    t.focal_mm      = 50u;
    t.focal_35mm    = 50u;
    t.aperture_x10  = 14u;   /* f/1.4 */
    t.apsc_mode     = 0u;
    t.focus_dist_mm = 2000u; /* 2.00 m */
    t.imager_temp_c = 42;
    t.board_temp_c  = 48;
    t.batt_pct      = 84;
    t.batt_mv       = 7820u; /* 7.82 V */
    t.pitch_deg     = 0;
    t.roll_deg      = -1;
    t.disp_mode     = CHP_DISP_ALL_INFO;
    t.sysmode       = 3u;    /* Movie */
    t.display_out   = 1u;    /* LCD */
    t.top_screen_id = 3u;    /* scr7173_0002_0003_LCD (in CHP_LIVEVIEW_MASK_LCD) */

    struct chp_canvas cv4 = { fb4444, W, H, W, CHP_FMT_RGBA4444 };
    struct chp_canvas cv8 = { fb8888, W, H, W, CHP_FMT_ABGR8888 };

    /* 1. Render on active LCD LiveView with DISP=ALL_INFO */
    chp_u32 px4 = chp_render_hud(&cv4, &t, NULL);
    chp_u32 px8 = chp_render_hud(&cv8, &t, NULL);
    CHECK(px4 > 10000u && px4 == px8, "HUD renders cleanly to both RGBA4444 & ABGR8888");

    /* 2. HARD INVARIANT: ZERO pixels written anywhere in y = 0..51 (Sony top bar!) */
    chp_u32 top_dirty4 = 0u, top_dirty8 = 0u;
    for (chp_u32 y = 0u; y < CHP_SAFE_Y_MIN; y++) {
        for (chp_u32 x = 0u; x < W; x++) {
            if (fb4444[y * W + x] != 0u) top_dirty4++;
            if (fb8888[y * W + x] != 0u) top_dirty8++;
        }
    }
    CHECK(top_dirty4 == 0u && top_dirty8 == 0u, "STRICT INVARIANT: 0 pixels written to y < 52!");

    /* 3. HARD INVARIANT: DISP = No Disp. Info (1) MUST suppress HUD completely (0 pixels)! */
    memset(fb4444, 0, (size_t)W * H * sizeof(chp_u16));
    t.disp_mode = CHP_DISP_NO_INFO;
    CHECK(chp_should_render(&t) == 0, "DISP=NO_INFO -> should_render == 0");
    CHECK(chp_render_hud(&cv4, &t, NULL) == 0u, "DISP=NO_INFO -> 0 pixels drawn");
    chp_u32 any_px = 0u;
    for (chp_u32 i = 0u; i < W * H; i++) if (fb4444[i] != 0u) any_px++;
    CHECK(any_px == 0u, "DISP=NO_INFO -> framebuffer 100% untouched");

    /* 4. HARD INVARIANT: DISP = MONITOR_OFF (6) suppresses HUD */
    t.disp_mode = CHP_DISP_MONITOR_OFF;
    CHECK(chp_render_hud(&cv4, &t, NULL) == 0u, "DISP=MONITOR_OFF -> 0 pixels drawn");

    /* 5. HARD INVARIANT: Non-LiveView Menu/Playback screen suppresses HUD */
    t.disp_mode = CHP_DISP_ALL_INFO;
    t.top_screen_id = 15u; /* NOT in LCD LiveView mask 0x00805A2D */
    CHECK(chp_render_hud(&cv4, &t, NULL) == 0u, "Menu/Playback screen -> 0 pixels drawn");

    /* 6. EVF LiveView screen renders cleanly */
    t.display_out = 0u; /* EVF */
    t.top_screen_id = 4u; /* bit 4 is set in CHP_LIVEVIEW_MASK_EVF 0x01002412 */
    CHECK(chp_render_hud(&cv4, &t, NULL) > 10000u, "EVF LiveView renders cleanly");

    free(fb4444);
    free(fb8888);
}

int main(void) {
    test_optical_dof_suite();
    test_hud_rendering_and_invariants();
    printf("cinema_hud_pro tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
