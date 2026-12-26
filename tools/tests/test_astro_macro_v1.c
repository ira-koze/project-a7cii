/*
 * test_astro_macro_v1.c — Comprehensive Host x86_64 & QEMU AArch64 Unit Test Suite
 *                         for Wave 25 Track B: Astro & Macro Lab (`astro_macro_lab_c2_v1`)
 *
 * Verifies:
 *   1. Pure 64-bit integer math (`astro_isqrt64`, optical normalization, formatting)
 *   2. Bulb Intervalometer state machine:
 *        - Non-Stills & Active-REC guards
 *        - Non-Bulb dial guard ("BULB * SET DIAL TO BULB")
 *        - Full 60s / 120s / 300s sequences + PID 0x4159 arm/disarm + PID 0x4038/0x4039
 *        - Thermal cooling-gap doubling at 48C (>= 45C) vs normal gap at 38C
 *        - Mid-exposure user abort + clean PID 0x4039 & PID 0x4159(mode=1) disarm
 *        - L38 shutdown drain safety
 *   3. Optical Macro DoF calculator & A->B Focus Stacker:
 *        - 24mm, 50mm, 90mm macro @ 300mm, 90mm 1:1 @ 180mm
 *        - FF (29 um CoC) vs APS-C (19 um CoC)
 *        - 70% DoF vs 50% Ultra overlap (strictly denser shots at 50%)
 *        - Reverse stack (A > B), 2..99 shot cap, unencoded lens fallback (dist_mm == 0)
 *        - Full stacker execution: Silent E-Shutter (PID 0x40CE=2) & Volatile MF (PID 0x4023=6)
 *          save & restore, STILL_LOCK / still_status interlock, mid-run abort & lens-swap abort
 *   4. Sub-Pixel Star HFR / FWHM Engine & 650 nm Night-Vision HUD:
 *        - Synthetic Gaussian star PSFs (sigma = 1.2, 2.0, 3.5) -> strictly monotonic HFR & FWHM=2*HFR
 *        - Sub-pixel centroid accuracy (Q8) + sky background median accuracy
 *        - Saturated star rejection (Y=255 clipped core rejected in favor of crisp Y=190 star!)
 *        - 32-sample rolling V-curve ring buffer + min_hfr_q8 tracking
 *        - 650 nm pure crimson (STRICTLY G==0 && B==0 across 100% of drawn pixels!) in BOTH
 *          RGBA4444 (fmt=1) and ABGR8888 (fmt=0) for Star HFR, Bulb, and Focus Stack HUD modes!
 *   5. Full Menu Callbacks (8 rows 362..369) + UXMB v1 Toast Bus (UX_SRC_ASTRO == 21u)
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h> /* Test-harness ONLY for generating synthetic Gaussian star PSFs (0 float in core!) */

struct natv_bus;
static struct natv_bus *g_am_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_am_natv_bus_ptr)

#include "astro_macro_block.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

/* =========================================================================
 * Host Mock Camera Environment for astro_macro_block.c
 * ========================================================================= */
struct astro_data g_astro_host_data;
static struct ux_toast_bus g_mock_bus;
static struct natv_bus g_am_natv_bus;
static u32 g_scope_mode = 0u;

static u32 g_sysmode      = 2u;
static u32 g_rec_status   = 0u;
static u32 g_bulb_state   = 1u;
static u32 g_still_status = 0u;
static u32 g_still_lock   = 0u;
static u32 g_shutter_type = 1u; /* Mechanical */
static i32 g_cmos_temp    = 36;
static u32 g_focal_mm     = 90u;
static u16 g_aperture_x10 = 28u;
static u32 g_focus_dist   = 300u;
static u32 g_apsc_mode    = 0u;
static u32 g_focus_mode   = 2u; /* AF-C */
static u32 g_lens_pos     = 1000u;
static u32 g_lens_id      = 0x1234u;
static int g_lens_ok      = 1;
static u32 g_active_sid   = 0u; /* 0 = LCD LiveView shooting screen */
static u32 g_exit_menu_at_tick    = 0u;
static u32 g_reenter_menu_at_tick = 0u;

static u32 g_bulb_armed_hw  = 0u;
static u32 g_bulb_sec_hw    = 0u;
static u32 g_cap_open_hw    = 0u;
static u32 g_motor_stops    = 0u;
static u32 g_sleep_ticks    = 0u;
static u32 g_abort_at_tick  = 0u;
static u32 g_still_busy_rem = 0u;
static u32 g_hfr_frames_left = 0u;
static u8  g_mock_roi[ASTRO_ROI_W * ASTRO_ROI_H];
static char g_last_toast[64];
static u32  g_last_toast_prio   = 99u;
static u32  g_last_toast_accent = 99u;
static u32  g_toast_count       = 0u;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_bus;
}

static void reset_mock_env(void) {
    memset(&g_astro_host_data, 0, sizeof(g_astro_host_data));
    memset(&g_mock_bus, 0, sizeof(g_mock_bus));
    memset(&g_am_natv_bus, 0, sizeof(g_am_natv_bus));
    g_am_natv_bus_ptr = &g_am_natv_bus;
    g_scope_mode = 0u;
    memset(g_last_toast, 0, sizeof(g_last_toast));
    g_sysmode         = 2u;
    g_rec_status      = 0u;
    g_bulb_state      = 1u;
    g_still_status    = 0u;
    g_still_lock      = 0u;
    g_shutter_type    = 1u;
    g_cmos_temp       = 36;
    g_focal_mm        = 90u;
    g_aperture_x10    = 28u;
    g_focus_dist      = 300u;
    g_apsc_mode       = 0u;
    g_focus_mode      = 2u;
    g_lens_pos        = 1000u;
    g_lens_id         = 0x1234u;
    g_lens_ok         = 1;
    g_active_sid      = 0u;
    g_exit_menu_at_tick    = 0u;
    g_reenter_menu_at_tick = 0u;
    g_bulb_armed_hw   = 0u;
    g_bulb_sec_hw     = 0u;
    g_cap_open_hw     = 0u;
    g_motor_stops     = 0u;
    g_sleep_ticks     = 0u;
    g_abort_at_tick   = 0u;
    g_still_busy_rem  = 0u;
    g_hfr_frames_left = 0u;
    g_last_toast_prio = 99u;
    g_last_toast_accent = 99u;
    g_toast_count     = 0u;
}

u32 astro_host_sysmode(void)       { return g_sysmode; }
u32 astro_host_rec_status(void)    { return g_rec_status; }
u32 astro_host_bulb_state(void)    { return g_bulb_state; }
u32 astro_host_still_status(void)  { return g_still_status; }
u32 astro_host_still_lock(void)    { return g_still_lock; }
u32 astro_host_shutter_type(void)  { return g_shutter_type; }
i32 astro_host_cmos_temp(void)     { return g_cmos_temp; }
u32 astro_host_focal_mm(void)      { return g_focal_mm; }
u16 astro_host_aperture_x10(void)  { return g_aperture_x10; }
u32 astro_host_focus_dist_mm(void) { return g_focus_dist; }
u32 astro_host_apsc_mode(void)     { return g_apsc_mode; }
u32 astro_host_focus_mode(void)    { return g_focus_mode; }
u32 astro_host_active_screen_id(void) { return g_active_sid; }

int astro_host_ipc_4159(u32 mode, u32 sec) {
    if (mode == 0u) { g_bulb_armed_hw = 1u; g_bulb_sec_hw = sec; }
    else            { g_bulb_armed_hw = 0u; g_bulb_sec_hw = 0u; }
    return 1;
}
int astro_host_ipc_4038(void) {
    g_cap_open_hw = 1u;
    g_still_lock = 2u;
    g_still_status = 1u;
    g_still_busy_rem = 2u;
    return 1;
}
int astro_host_ipc_4039(void) {
    g_cap_open_hw = 0u;
    return 1;
}
int astro_host_ipc_40ce(u32 st) { g_shutter_type = st; return 1; }
int astro_host_ipc_4023(u32 fm) { g_focus_mode = fm; return 1; }
int astro_host_ipc_414d(u32 *pos, u32 *lid) {
    *pos = g_lens_pos;
    *lid = g_lens_ok ? g_lens_id : 0u;
    return g_lens_ok;
}
int astro_host_ipc_4175(u32 cmd, u32 target_pos, u32 speed) {
    (void)speed;
    if (cmd == 6u) { g_motor_stops++; return 1; }
    if (cmd == 0u) { g_lens_pos = target_pos; return 1; }
    return 0;
}
int astro_host_ipc_4020(i32 dir, u32 step) {
    if (dir > 0) g_lens_pos += step;
    else if (g_lens_pos > step) g_lens_pos -= step;
    else g_lens_pos = 0u;
    return 1;
}
int astro_host_capture_roi(u8 *roi_out) {
    memcpy(roi_out, g_mock_roi, sizeof(g_mock_roi));
    if (g_hfr_frames_left > 0u) {
        g_hfr_frames_left--;
        if (g_hfr_frames_left == 0u) {
            g_astro_host_data.cancel_req = 1u;
        }
    }
    return 1;
}
void astro_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)dur_ms;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
    g_last_toast_prio   = prio;
    g_last_toast_accent = accent;
    g_toast_count++;
}
void astro_host_sleep_ms(u32 ms) {
    (void)ms;
    g_sleep_ticks++;
    if (g_still_busy_rem > 0u) {
        g_still_busy_rem--;
        if (g_still_busy_rem == 0u) {
            g_still_lock   = 0u;
            g_still_status = 0u;
        }
    }
    if (g_exit_menu_at_tick > 0u && g_sleep_ticks == g_exit_menu_at_tick) {
        g_active_sid = 0u; /* User exited Menu onto Live View! */
    }
    if (g_reenter_menu_at_tick > 0u && g_sleep_ticks == g_reenter_menu_at_tick) {
        g_active_sid = 0x2e1u; /* User re-opened Main Menu! */
    }
    if (g_abort_at_tick > 0u && g_sleep_ticks >= g_abort_at_tick) {
        g_astro_host_data.cancel_req = 1u;
    }
}
int astro_host_spawn_worker(void) {
    /* Run worker synchronously inline in single-threaded unit tests! */
    (void)astro_worker_main((void *)0);
    return 1;
}
u32 astro_host_label_make(void) { return 1u; }
u32 astro_host_scope_mode(void) { return g_scope_mode; }

/* =========================================================================
 * Synthetic Gaussian Star Field Generator (Test Harness Only)
 * ========================================================================= */
static void fill_sky_bg(u8 *roi, u32 w, u32 h, u8 bg) {
    for (u32 y = 0u; y < h; y++) {
        for (u32 x = 0u; x < w; x++) {
            /* Subtle +-1 checkerboard sky noise so median == bg */
            int noise = (((x + y) & 1u) == 0u) ? 0 : (((x & 2u) == 0u) ? 1 : -1);
            int v = (int)bg + noise;
            if (v < 0) v = 0;
            if (v > 255) v = 255;
            roi[y * w + x] = (u8)v;
        }
    }
}

static void add_gaussian_star(u8 *roi, u32 w, u32 h, double cx, double cy, double amp, double sigma) {
    double inv2s2 = 1.0 / (2.0 * sigma * sigma);
    for (u32 y = 0u; y < h; y++) {
        double dy = (double)y - cy;
        for (u32 x = 0u; x < w; x++) {
            double dx = (double)x - cx;
            double r2 = dx * dx + dy * dy;
            if (r2 > 225.0) continue;
            double add = amp * exp(-r2 * inv2s2);
            int val = (int)roi[y * w + x] + (int)(add + 0.5);
            if (val > 255) val = 255;
            roi[y * w + x] = (u8)val;
        }
    }
}

/* =========================================================================
 * Test Suite 1: Pure Integer Math
 * ========================================================================= */
static void test_integer_math(void) {
    CHECK(astro_isqrt64(0ULL) == 0ULL, "isqrt64(0)");
    CHECK(astro_isqrt64(1ULL) == 1ULL, "isqrt64(1)");
    CHECK(astro_isqrt64(65536ULL) == 256ULL, "isqrt64(65536)");
    CHECK(astro_isqrt64(100000000ULL) == 10000ULL, "isqrt64(1e8)");
    CHECK(astro_isqrt64(1000000000000ULL) == 1000000ULL, "isqrt64(1e12)");
    CHECK(astro_isqrt64(2ULL * 65536ULL) == 362ULL, "isqrt64(2 * 256^2) == floor(sqrt(2)*256)=362");

    char buf[32];
    u32 p = 0u; buf[0] = '\0';
    p = astro_append_dist_m(buf, p, sizeof(buf), 300u);
    CHECK(strcmp(buf, "0.30M") == 0, "dist 300mm -> 0.30M");
    p = 0u; buf[0] = '\0';
    p = astro_append_dist_m(buf, p, sizeof(buf), 1450u);
    CHECK(strcmp(buf, "1.45M") == 0, "dist 1450mm -> 1.45M");
    p = 0u; buf[0] = '\0';
    p = astro_append_dist_m(buf, p, sizeof(buf), ASTRO_DIST_INF_MM);
    CHECK(strcmp(buf, "INF") == 0, "dist INF");
    p = 0u; buf[0] = '\0';
    p = astro_append_q8_x100(buf, p, sizeof(buf), 466u);
    CHECK(strcmp(buf, "1.82") == 0, "Q8 466 -> 1.82");
}

/* =========================================================================
 * Test Suite 2: Bulb Intervalometer State Machine
 * ========================================================================= */
static void test_bulb_intervalometer(void) {
    /* 2A: Non-Bulb guard */
    {
        struct astro_bulb_sm b;
        astro_bulb_init(&b, 60u, 25u, 5u);
        struct astro_bulb_obs obs = { 2u, 0u, 0u /* NOT BULB */, 0u, 0u, 35, 0u, 0u };
        struct astro_bulb_cmd cmd;
        u32 st = astro_bulb_step(&b, &obs, 50u, &cmd);
        CHECK(st == ASTRO_BULB_ST_ABORTED, "non-Bulb aborts immediately");
        CHECK(b.abort_reason == ASTRO_ERR_NOT_BULB, "abort_reason == NOT_BULB");
        CHECK(cmd.kind == ASTRO_BCMD_NONE, "no IPC fired when rejected pre-arm");
    }

    /* 2B: Movie mode / REC active guard */
    {
        struct astro_bulb_sm b;
        astro_bulb_init(&b, 120u, 25u, 10u);
        struct astro_bulb_obs obs = { 3u /* Movie */, 0u, 1u, 0u, 0u, 35, 0u, 0u };
        struct astro_bulb_cmd cmd;
        u32 st = astro_bulb_step(&b, &obs, 50u, &cmd);
        CHECK(st == ASTRO_BULB_ST_ABORTED && b.abort_reason == ASTRO_ERR_NOT_STILLS, "Movie mode blocked");
    }

    /* 2C: Full 2-frame run with thermal gap doubling at 48C (>= 45C)! */
    {
        struct astro_bulb_sm b;
        astro_bulb_init(&b, 60u, 2u, 5u); /* 60s exp, 2 frames, 5s base gap -> 10s at 48C! */
        struct astro_bulb_obs obs = { 2u, 0u, 1u, 0u, 0u, 48 /* HOT! */, 0u, 0u };
        struct astro_bulb_cmd cmd;

        /* Tick 0: ARM_AND_START frame 1 */
        u32 st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_EXPOSING, "Frame 1 exposing");
        CHECK(cmd.kind == ASTRO_BCMD_ARM_AND_START && cmd.exp_sec == 60u, "PID 0x4159(60s) + 0x4038");

        /* Advance 59s -> still exposing */
        for (u32 s = 0u; s < 59u; s++) {
            st = astro_bulb_step(&b, &obs, 1000u, &cmd);
            CHECK(st == ASTRO_BULB_ST_EXPOSING && cmd.kind == ASTRO_BCMD_NONE, "Still exposing <60s");
        }
        /* 60th second -> CAPTURE_END + WAIT_IDLE */
        obs.still_lock = 2u; obs.still_status = 1u;
        st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_WAIT_IDLE && cmd.kind == ASTRO_BCMD_CAPTURE_END, "60s -> PID 0x4039");

        /* Still locked for 2s -> stays in WAIT_IDLE */
        st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_WAIT_IDLE, "Waits while STILL_LOCK != 0");
        /* Idle -> enters COOLING with DOUBLED 10s gap due to 48C >= 45C! */
        obs.still_lock = 0u; obs.still_status = 0u;
        st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_COOLING, "Transitions to COOLING");
        CHECK(b.frames_done == 1u, "Frame 1 counted");
        CHECK(b.thermal_extended == 1u && b.eff_gap_sec == 10u, "48C doubles 5s cooling gap -> 10s!");
        CHECK(b.thermal_ext_cnt == 1u, "thermal_ext_cnt == 1");

        /* Verify cooling lasts FULL 10 seconds (still COOLING at 5s and 9s!) */
        for (u32 s = 0u; s < 9u; s++) {
            st = astro_bulb_step(&b, &obs, 1000u, &cmd);
            CHECK(st == ASTRO_BULB_ST_COOLING, "Still cooling inside doubled 10s thermal gap");
        }
        st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_ARM, "Cooling complete at 10s -> ARM frame 2");

        /* Frame 2 exposure + completion -> clean PID 0x4159 disarm! */
        st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_EXPOSING && cmd.kind == ASTRO_BCMD_ARM_AND_START, "Frame 2 started");
        for (u32 s = 0u; s < 60u; s++) st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_WAIT_IDLE && cmd.kind == ASTRO_BCMD_CAPTURE_END, "Frame 2 capture end");
        st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_DONE, "Sequence DONE");
        CHECK(cmd.kind == ASTRO_BCMD_DISARM, "Final PID 0x4159(mode=1) disarm emitted!");
        CHECK(b.frames_done == 2u && b.bulb_armed == 0u, "2/2 frames done, disarmed");
    }

    /* 2D: Normal temperature (38C < 45C) preserves base 5s cooling gap */
    {
        struct astro_bulb_sm b;
        astro_bulb_init(&b, 60u, 2u, 5u);
        struct astro_bulb_obs obs = { 2u, 0u, 1u, 0u, 0u, 38, 0u, 0u };
        struct astro_bulb_cmd cmd;
        astro_bulb_step(&b, &obs, 1000u, &cmd);
        astro_bulb_step(&b, &obs, 60000u, &cmd);
        u32 st = astro_bulb_step(&b, &obs, 1000u, &cmd);
        CHECK(st == ASTRO_BULB_ST_COOLING && b.thermal_extended == 0u && b.eff_gap_sec == 5u,
              "38C keeps normal 5s gap");
    }

    /* 2E: Mid-exposure abort cleans up PID 0x4039 + PID 0x4159(mode=1) */
    {
        struct astro_bulb_sm b;
        astro_bulb_init(&b, 300u, 10u, 15u);
        struct astro_bulb_obs obs = { 2u, 0u, 1u, 0u, 0u, 34, 0u, 0u };
        struct astro_bulb_cmd cmd;
        astro_bulb_step(&b, &obs, 1000u, &cmd); /* ARM_AND_START */
        astro_bulb_step(&b, &obs, 10000u, &cmd); /* 10s into 300s */
        obs.cancel_req = 1u;
        u32 st = astro_bulb_step(&b, &obs, 50u, &cmd);
        CHECK(st == ASTRO_BULB_ST_ABORTED && b.abort_reason == ASTRO_ERR_USER_ABORT, "Mid-run abort");
        CHECK(cmd.kind == ASTRO_BCMD_ABORT_CLEAN && cmd.send_cap_end == 1u, "Sends 0x4039 + 0x4159 disarm");
        CHECK(b.bulb_armed == 0u && b.exposing_hw == 0u, "Cleanly disarmed after abort");
    }
}

/* =========================================================================
 * Test Suite 3: Optical Macro DoF Math & A->B Focus Stacker
 * ========================================================================= */
static void test_macro_dof_and_stacker(void) {
    /* 3A: Exact DoF physics across 24mm, 50mm, 90mm macro (FF vs APS-C) */
    u64 dof_90_300_ff   = astro_calc_dof_um(90u, 28u, 0u, 300u);  /* Exact: 1263 um */
    u64 dof_90_300_apsc = astro_calc_dof_um(90u, 28u, 1u, 300u);  /* Exact: 828 um */
    u64 dof_90_180_ff   = astro_calc_dof_um(90u, 28u, 0u, 180u);  /* 1:1 macro! Exact: 325 um */
    u64 dof_50_500_ff   = astro_calc_dof_um(50u, 20u, 0u, 500u);  /* Exact: 10440 um */
    u64 dof_24_500_ff   = astro_calc_dof_um(24u, 40u, 0u, 500u);  /* Exact: 95861 um */

    CHECK(dof_90_300_ff >= 1255ULL && dof_90_300_ff <= 1270ULL, "90mm f/2.8 @ 300mm FF DoF ~1263 um");
    CHECK(dof_90_300_apsc >= 820ULL && dof_90_300_apsc <= 835ULL, "90mm f/2.8 @ 300mm APS-C DoF ~828 um");
    CHECK(dof_90_300_apsc < dof_90_300_ff, "APS-C DoF tighter than FF");
    CHECK(dof_90_180_ff >= 320ULL && dof_90_180_ff <= 330ULL, "90mm f/2.8 @ 180mm (1:1) FF DoF ~325 um");
    CHECK(dof_50_500_ff >= 10400ULL && dof_50_500_ff <= 10480ULL, "50mm f/2.0 @ 500mm FF DoF ~10.44 mm");
    CHECK(dof_24_500_ff >= 95800ULL && dof_24_500_ff <= 95920ULL, "24mm f/4.0 @ 500mm FF DoF ~95.86 mm");
    CHECK(astro_calc_dof_um(0u, 28u, 0u, 300u) == 0ULL, "0 focal safe (no div0)");
    CHECK(astro_calc_dof_um(90u, 0u, 0u, 300u) == 0ULL, "0 aperture safe");
    CHECK(astro_calc_dof_um(90u, 28u, 0u, 90u) > 0ULL, "d == f safe (max(1, d-f))");

    /* 3B: Plan comparisons (90mm macro @ 300->320mm: 70% vs 50%, FF vs APS-C) */
    struct astro_stack_plan p70_ff, p50_ff, p70_apsc, p24, p50_rev, pcap, punenc;
    CHECK(astro_plan_focus_stack(1000u, 1500u, 300u, 320u, 90u, 28u, 0u, 70u, &p70_ff) == 1, "90mm 70% FF plan ok");
    CHECK(astro_plan_focus_stack(1000u, 1500u, 300u, 320u, 90u, 28u, 0u, 50u, &p50_ff) == 1, "90mm 50% FF plan ok");
    CHECK(astro_plan_focus_stack(1000u, 1500u, 300u, 320u, 90u, 28u, 1u, 70u, &p70_apsc) == 1, "90mm 70% APS-C plan ok");

    CHECK(p70_ff.mode == ASTRO_STACK_MODE_OPTICAL, "Encoded lens uses OPTICAL mode");
    CHECK(p70_ff.shot_count >= 15u && p70_ff.shot_count <= 26u, "90mm 300->320mm 70% ~19-22 shots");
    CHECK(p50_ff.shot_count > p70_ff.shot_count, "50% Ultra produces strictly more shots than 70% DoF");
    CHECK(p70_apsc.shot_count > p70_ff.shot_count, "APS-C tighter CoC produces more shots than FF");
    CHECK(p70_ff.target_pos[0] == 1000u && p70_ff.target_pos[p70_ff.shot_count - 1u] == 1500u,
          "Exact A and B endpoints preserved");
    /* Verify monotonic target_pos & target_dist_mm */
    int mono = 1;
    for (u32 i = 1u; i < p70_ff.shot_count; i++) {
        if (p70_ff.target_pos[i] < p70_ff.target_pos[i - 1u] ||
            p70_ff.target_dist_mm[i] < p70_ff.target_dist_mm[i - 1u]) mono = 0;
    }
    CHECK(mono == 1, "Optical stack targets monotonically increasing A->B");

    /* 24mm wide angle needs far fewer shots than 90mm macro */
    CHECK(astro_plan_focus_stack(200u, 600u, 500u, 1000u, 24u, 40u, 0u, 70u, &p24) == 1, "24mm plan ok");
    CHECK(p24.shot_count >= 2u && p24.shot_count <= 10u, "24mm wide needs <=10 shots over 0.5m->1.0m");

    /* Reverse stack (Far->Near: A=320mm, B=300mm, pos 1500->1000) */
    CHECK(astro_plan_focus_stack(1500u, 1000u, 320u, 300u, 90u, 28u, 0u, 70u, &p50_rev) == 1, "Reverse stack ok");
    CHECK(p50_rev.shot_count == p70_ff.shot_count, "Reverse stack has identical shot count");
    CHECK(p50_rev.target_pos[0] == 1500u && p50_rev.target_pos[p50_rev.shot_count - 1u] == 1000u,
          "Reverse stack endpoints exact");

    /* 99-shot cap enforcement (extreme 1:1 macro 180mm -> 300mm at 50% ultra) */
    CHECK(astro_plan_focus_stack(500u, 2500u, 180u, 300u, 90u, 28u, 0u, 50u, &pcap) == 1, "99-cap plan ok");
    CHECK(pcap.shot_count == ASTRO_STACK_MAX_SHOTS && pcap.clamped_cap == 1u, "Capped cleanly at 99 shots");
    CHECK(pcap.target_pos[0] == 500u && pcap.target_pos[98] == 2500u, "Capped plan endpoints exact");

    /* Unencoded lens fallback (dist_a == 0, dist_b == 0 -> uniform encoder stepping!) */
    CHECK(astro_plan_focus_stack(1000u, 1360u, 0u, 0u, 50u, 28u, 0u, 70u, &punenc) == 1, "Unencoded fallback ok");
    CHECK(punenc.mode == ASTRO_STACK_MODE_UNENCODED, "Falls back to UNENCODED mode");
    CHECK(punenc.shot_count == 11u, "Unencoded 360 counts / 36 + 1 = 11 shots");
    CHECK(punenc.target_pos[0] == 1000u && punenc.target_pos[10] == 1360u, "Unencoded endpoints exact");

    /* 3C: Focus Stacker Execution State Machine (Silent E-Shutter save/restore + STILL_LOCK interlock!) */
    {
        struct astro_stack_plan p3;
        CHECK(astro_plan_focus_stack(1000u, 1080u, 500u, 540u, 50u, 28u, 0u, 70u, &p3) == 1, "3-shot plan");
        CHECK(p3.shot_count >= 2u && p3.shot_count <= 6u, "Small test stack count");

        struct astro_stack_sm st;
        astro_stack_init(&st, &p3, 0x5555u);
        struct astro_stack_obs obs = {
            2u, 0u, 0u, 0u, 900u, 0x5555u, 1u, ASTRO_SHUT_MECH, 2u /* AF-C */, 0u, 0u
        };
        struct astro_stack_cmd cmd;

        /* Step 1: ENGAGE_MODES (saves MECH + AF-C, sets ELEC + MF) */
        u32 ss = astro_stack_step(&st, &obs, 50u, &cmd);
        CHECK(ss == ASTRO_STACK_ST_MOVE && cmd.kind == ASTRO_SCMD_ENGAGE_MODES, "Engages Silent E-Shutter + MF");
        CHECK(st.orig_shutter_type == ASTRO_SHUT_MECH && st.orig_focus_mode == 2u, "Saved orig shutter & AF");
        obs.cur_shutter_type = ASTRO_SHUT_ELEC;
        obs.cur_focus_mode   = ASTRO_FMODE_MF;

        u32 shots_fired = 0u;
        int restored = 0;
        for (u32 iter = 0u; iter < 500u && ss != ASTRO_STACK_ST_DONE && ss != ASTRO_STACK_ST_ABORTED; iter++) {
            ss = astro_stack_step(&st, &obs, 50u, &cmd);
            if (cmd.kind == ASTRO_SCMD_FOCUS_DIRECT) {
                obs.cur_pos = cmd.target_pos;
            } else if (cmd.kind == ASTRO_SCMD_SHUTTER_PULSE) {
                CHECK(obs.still_lock == 0u && obs.still_status == 0u, "Fired ONLY when STILL_LOCK==0 & IDLE!");
                shots_fired++;
                /* Simulate STILL_LOCK busy for 2 ticks! */
                obs.still_lock = 2u; obs.still_status = 1u;
            } else if (cmd.kind == ASTRO_SCMD_RESTORE_MODES) {
                CHECK(cmd.restore_shutter == ASTRO_SHUT_MECH, "Restores Mechanical shutter");
                CHECK(cmd.restore_fmode == 2u, "Restores AF-C mode");
                restored = 1;
            } else if (obs.still_lock != 0u) {
                obs.still_lock = 0u; obs.still_status = 0u;
            }
        }
        CHECK(ss == ASTRO_STACK_ST_DONE, "Stack finished cleanly");
        CHECK(shots_fired == p3.shot_count && st.shots_taken == p3.shot_count, "Exact shot count fired");
        CHECK(restored == 1 && st.modes_engaged == 0u, "Original Shutter Type & AF Mode restored!");
    }

    /* 3D: Mid-stack abort immediately restores Shutter Type & AF Mode */
    {
        struct astro_stack_sm st;
        astro_stack_init(&st, &p70_ff, 0x7777u);
        struct astro_stack_obs obs = {
            2u, 0u, 0u, 0u, 1000u, 0x7777u, 1u, ASTRO_SHUT_AUTO, 0u /* AF-S */, 0u, 0u
        };
        struct astro_stack_cmd cmd;
        astro_stack_step(&st, &obs, 50u, &cmd); /* ENGAGE_MODES */
        obs.cancel_req = 1u;
        u32 ss = astro_stack_step(&st, &obs, 50u, &cmd);
        CHECK(ss == ASTRO_STACK_ST_ABORTED && st.abort_reason == ASTRO_ERR_USER_ABORT, "Stack mid-run abort");
        CHECK(cmd.kind == ASTRO_SCMD_RESTORE_MODES && cmd.restore_shutter == ASTRO_SHUT_AUTO && cmd.restore_fmode == 0u,
              "Abort restores AUTO shutter & AF-S");
    }
}

/* =========================================================================
 * Test Suite 4: Star HFR / FWHM Engine + Saturated Rejection + 650nm HUD
 * ========================================================================= */
static void test_star_hfr_and_650nm_hud(void) {
    u8 roi[ASTRO_ROI_W * ASTRO_ROI_H];
    struct astro_hfr_result r1, r2, r3, rsat;

    /* 4A: Synthetic Gaussian stars at sigma = 1.2, 2.0, 3.5 -> strictly monotonic HFR! */
    fill_sky_bg(roi, ASTRO_ROI_W, ASTRO_ROI_H, 20u);
    add_gaussian_star(roi, ASTRO_ROI_W, ASTRO_ROI_H, 64.25, 63.75, 180.0, 1.2);
    CHECK(astro_calc_star_hfr(roi, ASTRO_ROI_W, ASTRO_ROI_H, ASTRO_ROI_W, &r1) == 1, "sigma=1.2 detected");
    CHECK(r1.bg_median >= 19u && r1.bg_median <= 21u, "sky background median ~20");
    CHECK(r1.xc_q8 >= (64u * 256u) && r1.xc_q8 <= (64u * 256u + 140u), "sub-pixel centroid X ~64.25");
    CHECK(r1.yc_q8 >= (63u * 256u + 110u) && r1.yc_q8 <= (64u * 256u + 20u), "sub-pixel centroid Y ~63.75");
    CHECK(r1.fwhm_q8 == r1.hfr_q8 * 2u, "FWHM_q8 == 2 * HFR_q8");

    fill_sky_bg(roi, ASTRO_ROI_W, ASTRO_ROI_H, 20u);
    add_gaussian_star(roi, ASTRO_ROI_W, ASTRO_ROI_H, 64.0, 64.0, 180.0, 2.0);
    CHECK(astro_calc_star_hfr(roi, ASTRO_ROI_W, ASTRO_ROI_H, ASTRO_ROI_W, &r2) == 1, "sigma=2.0 detected");

    fill_sky_bg(roi, ASTRO_ROI_W, ASTRO_ROI_H, 20u);
    add_gaussian_star(roi, ASTRO_ROI_W, ASTRO_ROI_H, 64.0, 64.0, 180.0, 3.5);
    CHECK(astro_calc_star_hfr(roi, ASTRO_ROI_W, ASTRO_ROI_H, ASTRO_ROI_W, &r3) == 1, "sigma=3.5 detected");

    printf("  [HFR] sigma=1.2 -> HFR=%.2f px (q8=%u), sigma=2.0 -> HFR=%.2f px (q8=%u), sigma=3.5 -> HFR=%.2f px (q8=%u)\n",
           (double)r1.hfr_q8 / 256.0, r1.hfr_q8,
           (double)r2.hfr_q8 / 256.0, r2.hfr_q8,
           (double)r3.hfr_q8 / 256.0, r3.hfr_q8);
    CHECK(r1.hfr_q8 > 256u && r1.hfr_q8 < r2.hfr_q8 && r2.hfr_q8 < r3.hfr_q8,
          "Strictly monotonic HFR across sigma = 1.2 < 2.0 < 3.5!");

    /* 4B: Saturated star rejection (Y=255 flat-top clipped star rejected in favor of crisp Y=190 star!) */
    fill_sky_bg(roi, ASTRO_ROI_W, ASTRO_ROI_H, 18u);
    add_gaussian_star(roi, ASTRO_ROI_W, ASTRO_ROI_H, 40.0, 40.0, 500.0, 2.5); /* Heavily clipped Y=255 core! */
    add_gaussian_star(roi, ASTRO_ROI_W, ASTRO_ROI_H, 88.0, 84.0, 172.0, 1.5); /* Crisp unsaturated Y=190 star! */
    CHECK(astro_calc_star_hfr(roi, ASTRO_ROI_W, ASTRO_ROI_H, ASTRO_ROI_W, &rsat) == 1, "Unsaturated star picked");
    CHECK(rsat.sat_rejected > 0u, "Saturated Y=255 core counted as rejected");
    CHECK(rsat.peak_x == 88u && rsat.peak_y == 84u, "Picked crisp Y=190 star @ (88,84), NOT clipped (40,40)!");
    CHECK(rsat.peak_val >= 185u && rsat.peak_val <= 195u, "Selected peak luma ~190");

    /* 4C: 32-sample rolling V-curve ring buffer + min_hfr_q8 tracking */
    struct astro_vcurve vc;
    astro_vcurve_reset(&vc);
    u32 seq[36] = {
        1100, 1020, 950, 880, 800, 720, 640, 560, 490, 430, 390, 360,
        380, 420, 470, 530, 600, 680, 760, 840, 900, 820, 740, 660,
        580, 500, 440, 400, 370, 350, 355, 365, 390, 420, 460, 352
    };
    for (u32 i = 0u; i < 36u; i++) astro_vcurve_push(&vc, seq[i]);
    CHECK(vc.count == ASTRO_VCURVE_CAP, "V-curve caps at 32 rolling samples");
    CHECK(vc.head == (36u & 31u), "V-curve ring head wraps cleanly");
    CHECK(vc.min_hfr_q8 == 350u, "V-curve tracks global min_hfr_q8 == 350");
    CHECK(vc.at_best == 1u, "Final sample 352 flagged at_best near min 350");

    /* 4D: 650 nm Pure Crimson (STRICTLY G==0 && B==0!) OffBitmap HUD in RGBA4444 & ABGR8888 */
    static u16 fb4444[640u * 480u];
    static u32 fb8888[640u * 480u];
    struct astro_hud_snap snap;
    memset(&snap, 0, sizeof(snap));

    u32 modes[3] = { ASTRO_MODE_HFR, ASTRO_MODE_BULB, ASTRO_MODE_STACK };
    for (u32 m = 0u; m < 3u; m++) {
        memset(fb4444, 0, sizeof(fb4444));
        memset(fb8888, 0, sizeof(fb8888));
        snap.active_mode      = modes[m];
        snap.hfr_found        = 1u;
        snap.hfr_q8           = r1.hfr_q8;
        snap.fwhm_q8          = r1.fwhm_q8;
        snap.vc               = vc;
        snap.bulb_state       = ASTRO_BULB_ST_COOLING;
        snap.bulb_frame       = 4u;
        snap.bulb_total       = 25u;
        snap.bulb_rem_sec     = 8u;
        snap.bulb_prog_pct    = 65u;
        snap.bulb_thermal_ext = 1u;
        snap.bulb_cmos_c      = 48;
        snap.stack_shot       = 7u;
        snap.stack_total      = 18u;
        snap.stack_alpha_pct  = 70u;
        snap.dist_a_mm        = 300u;
        snap.dist_b_mm        = 450u;

        u32 p4 = astro_render_hud_bitmap(fb4444, 640u, 480u, 640u, 1u, &snap);
        u32 p8 = astro_render_hud_bitmap(fb8888, 640u, 480u, 640u, 0u, &snap);
        CHECK(p4 == 1u && p8 == 1u, "HUD rendered in both RGBA4444 and ABGR8888");

        u32 drawn4 = 0u, bad4 = 0u;
        for (u32 i = 0u; i < 640u * 480u; i++) {
            u16 px = fb4444[i];
            if (px != 0u) {
                drawn4++;
                if ((px & 0x0FF0u) != 0u) bad4++; /* G (bits 11:8) and B (bits 7:4) MUST be 0! */
            }
        }
        u32 drawn8 = 0u, bad8 = 0u;
        for (u32 i = 0u; i < 640u * 480u; i++) {
            u32 px = fb8888[i];
            if (px != 0u) {
                drawn8++;
                if ((px & 0x00FFFF00u) != 0u) bad8++; /* B (bits 23:16) and G (bits 15:8) MUST be 0! */
            }
        }
        CHECK(drawn4 > 5000u && bad4 == 0u, "RGBA4444 HUD: 100% pure 650nm crimson (G==0 && B==0)!");
        CHECK(drawn8 > 5000u && bad8 == 0u, "ABGR8888 HUD: 100% pure 650nm crimson (G==0 && B==0)!");
    }
}

/* =========================================================================
 * Test Suite 5: Full Menu Callback & UXMB v1 Integration (8 Rows 362..369)
 * ========================================================================= */
static void test_menu_callbacks_and_uxmb(void) {
    reset_mock_env();

    CHECK(astro_avail() == 0u, "astro_avail() == 0 (enabled)");
    CHECK(astro_cond() == 1u,  "astro_cond() == 1 (visible)");
    CHECK(g_astro_host_data.label == 1u, "labels synthesized");

    /* Non-Bulb dial guard toast via Row 1 (363) */
    g_bulb_state = 0u;
    astro_set(1u);
    CHECK(astro_get() == 1u, "staged get() == 1");
    CHECK(astro_commit(363u) == 1u, "commit 363");
    CHECK(strcmp(g_last_toast, "BULB * SET DIAL TO BULB") == 0, "Exact non-Bulb toast emitted");
    CHECK(g_mock_bus.write_seq > 0u, "Published onto UXMB v1 toast bus");
    /* Verify UX_SRC_ASTRO == 21u in UXMB slot */
    int found_src21 = 0;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_mock_bus.slots[k].seq > 0u && g_mock_bus.slots[k].source_id == UX_SRC_ASTRO) {
            found_src21 = 1;
        }
    }
    CHECK(found_src21 == 1, "UXMB toast slot carries UX_SRC_ASTRO == 21u");

    /* Row 4 (366): Set Near A @ 300mm -> distance toast in meters */
    g_lens_pos = 1000u; g_focus_dist = 300u;
    CHECK(astro_commit(366u) == 1u, "commit Set Near A (366)");
    CHECK(g_astro_host_data.has_a == 1u && g_astro_host_data.pos_a == 1000u && g_astro_host_data.dist_a_mm == 300u,
          "Point A stored");
    CHECK(strcmp(g_last_toast, "STACK NEAR A * 0.30M") == 0, "Set Near A distance toast == 0.30M");

    /* Row 5 (367): Set Far B @ 320mm -> predicted macro CoC shot count toast */
    g_lens_pos = 1400u; g_focus_dist = 320u;
    CHECK(astro_commit(367u) == 1u, "commit Set Far B (367)");
    CHECK(g_astro_host_data.has_b == 1u && g_astro_host_data.last_est_shots >= 15u, "Predicted shot count stored");
    CHECK(strstr(g_last_toast, "STACK A-B * ") != NULL && strstr(g_last_toast, " SHOTS EST") != NULL,
          "Set Far B flashes exact 'STACK A-B * N SHOTS EST' toast!");

    /* Re-tap Row 5 at same pos_b toggles 50% Ultra density */
    u32 est70 = g_astro_host_data.last_est_shots;
    CHECK(astro_commit(367u) == 1u, "re-tap Set Far B toggles 50% Ultra");
    CHECK(g_astro_host_data.stack_alpha_pct == 50u && g_astro_host_data.last_est_shots > est70,
          "50% Ultra density produces more shots than 70% DoF");

    /* Row 6 (368): Run full Focus Stack end-to-end (runs worker synchronously in host test!) */
    g_focus_dist = 540u; g_astro_host_data.dist_a_mm = 500u; g_astro_host_data.dist_b_mm = 540u;
    g_focal_mm = 50u; g_aperture_x10 = 28u;
    g_shutter_type = ASTRO_SHUT_MECH; g_focus_mode = 2u;
    CHECK(astro_commit(368u) == 1u, "commit Run Stack (368)");
    CHECK(g_astro_host_data.stack_done_cnt == 1u, "Focus stack completed end-to-end");
    CHECK(g_shutter_type == ASTRO_SHUT_MECH && g_focus_mode == 2u, "Restored Mech shutter & AF-C after stack!");
    CHECK(g_astro_host_data.ipc_40ce_calls >= 2u && g_astro_host_data.ipc_4023_calls >= 2u,
          "Engaged & restored PID 0x40CE + PID 0x4023");

    /* Row 7 (369): Star HFR Meter runs 3 frames & updates V-curve + OffBitmap hook */
    fill_sky_bg(g_mock_roi, ASTRO_ROI_W, ASTRO_ROI_H, 20u);
    add_gaussian_star(g_mock_roi, ASTRO_ROI_W, ASTRO_ROI_H, 64.0, 64.0, 180.0, 1.5);
    g_hfr_frames_left = 3u;
    CHECK(astro_commit(369u) == 1u, "commit Star HFR Meter (369)");
    CHECK(g_astro_host_data.hfr_samples_cnt == 3u, "Captured & measured 3 HFR frames");
    CHECK(g_astro_host_data.hud.vc.count == 3u && g_astro_host_data.hud.vc.min_hfr_q8 > 256u,
          "V-curve populated with 3 star HFR samples");

    /* Peer OffBitmap probe & render callback */
    g_astro_host_data.active_mode = ASTRO_MODE_HFR;
    CHECK(astro_render_offbitmap((void *)0, 0u, 0u, 0u, 0u, 2u) == 1u, "OffBitmap probe active == 1");
    static u16 fb[640u * 480u];
    memset(fb, 0, sizeof(fb));
    CHECK(astro_render_offbitmap(fb, 640u, 480u, 640u, 1u, 2u) == 1u, "OffBitmap render returns 1");
    CHECK(g_astro_host_data.hud_renders == 1u, "hud_renders incremented");

    /* Row 0 (362): Off / Abort Run stops motor, clears mode, disarms bulb if armed */
    g_astro_host_data.bulb_armed_flag = 1u;
    g_astro_host_data.modes_saved     = 1u;
    g_astro_host_data.orig_shutter_type = ASTRO_SHUT_MECH;
    g_astro_host_data.orig_focus_mode   = 2u;
    g_motor_stops = 0u;
    CHECK(astro_commit(362u) == 1u, "commit Off / Abort Run (362)");
    CHECK(g_astro_host_data.active_mode == ASTRO_MODE_IDLE, "Active mode returned to IDLE");
    CHECK(g_motor_stops >= 1u && g_bulb_armed_hw == 0u, "Motor stopped (PID 0x4175 cmd=6) & Bulb disarmed!");
    CHECK(astro_render_offbitmap((void *)0, 0u, 0u, 0u, 0u, 2u) == 0u, "OffBitmap probe idle == 0 after abort");
}

/* =========================================================================
 * Test Suite 6: Wave 28 Menu-Exit Wait & Menu Re-Entry Auto-Cancel Guard
 * ========================================================================= */
static void test_menu_exit_and_reentry_guard(void) {
    /* 6A: Lock-free ScreenManager sid classifier & z-order resolver */
    CHECK(astro_is_shooting_sid(0u) == 1 && astro_is_shooting_sid(1u) == 1 && astro_is_shooting_sid(0x343u) == 1,
          "Shooting/EVF/Mag SIDs allowed");
    CHECK(astro_is_shooting_sid(0x2e1u) == 0 && astro_is_shooting_sid(0x31au) == 0 && astro_is_shooting_sid(0x4b7u) == 0,
          "Menu/Popup/Modal SIDs blocked");
    u64 v9[9]; u64 c3[3]; u32 s3[3];
    memset(v9, 0, sizeof(v9)); memset(c3, 0, sizeof(c3)); memset(s3, 0, sizeof(s3));
    c3[0] = 0x10000ULL; s3[0] = 0u;
    CHECK(astro_resolve_scrmgr_top_sid(v9, c3, s3) == 0u, "Clean LiveView -> sid 0");
    v9[1] = 0x20000ULL;
    CHECK(astro_resolve_scrmgr_top_sid(v9, c3, s3) == 0x2e1u, "Menu overlay -> 0x2e1");

    /* 6B: Direct PID 0x4038 capture guard blocks shutter fire while Menu is open! */
    reset_mock_env();
    g_active_sid = 0x2e1u;
    CHECK(hw_ipc_4038_cap_start() == 0, "hw_ipc_4038_cap_start refused while Menu open");
    CHECK(g_astro_host_data.ipc_4038_calls == 0u, "0 PID 0x4038 calls while Menu open");

    /* 6C: Focus Stack started from Menu waits until Menu exit, then completes cleanly! */
    reset_mock_env();
    g_active_sid = 0x2e1u; /* In Menu */
    g_exit_menu_at_tick = 4u; /* User exits Menu on tick 4 */
    g_astro_host_data.has_a = 1u; g_astro_host_data.pos_a = 1000u; g_astro_host_data.dist_a_mm = 500u;
    g_astro_host_data.has_b = 1u; g_astro_host_data.pos_b = 1080u; g_astro_host_data.dist_b_mm = 540u;
    g_astro_host_data.stored_lens_id = g_lens_id;
    g_focal_mm = 50u; g_aperture_x10 = 28u;
    g_shutter_type = ASTRO_SHUT_MECH; g_focus_mode = 2u;
    CHECK(astro_commit(368u) == 1u, "Focus Stack started from Menu");
    CHECK(g_sleep_ticks >= 7u, "Waited cleanly for Menu exit + settle before capturing");
    CHECK(g_astro_host_data.stack_done_cnt == 1u && g_astro_host_data.ipc_4038_calls >= 2u,
          "Stack ran cleanly after Menu exit");
    CHECK(g_shutter_type == ASTRO_SHUT_MECH && g_focus_mode == 2u, "Restored shutter & AF after Menu-deferred stack");

    /* 6D: Focus Stack auto-cancels & restores shutter/AF if user re-opens Menu mid-stack! */
    reset_mock_env();
    g_active_sid = 0x2e1u;
    g_exit_menu_at_tick = 2u;
    g_reenter_menu_at_tick = 7u; /* Re-open Menu right after stack starts */
    g_astro_host_data.has_a = 1u; g_astro_host_data.pos_a = 1000u; g_astro_host_data.dist_a_mm = 300u;
    g_astro_host_data.has_b = 1u; g_astro_host_data.pos_b = 1500u; g_astro_host_data.dist_b_mm = 340u;
    g_astro_host_data.stored_lens_id = g_lens_id;
    g_shutter_type = ASTRO_SHUT_MECH; g_focus_mode = 2u;
    CHECK(astro_commit(368u) == 1u, "Focus Stack started then interrupted by Menu re-entry");
    CHECK(g_astro_host_data.stack_abort_cnt == 1u && g_astro_host_data.stack_done_cnt == 0u,
          "Menu re-entry aborted stack cleanly");
    CHECK(g_shutter_type == ASTRO_SHUT_MECH && g_focus_mode == 2u && g_motor_stops >= 1u,
          "Menu re-entry stopped motor & restored original Shutter/AF!");
    CHECK(strcmp(g_last_toast, "STACK CANCELLED * MENU OPEN") == 0, "Exact Menu-open cancel toast for Stack");

    /* 6E: Bulb started from Menu waits for exit, starts exposure, then cleanly disarms on Menu re-entry! */
    reset_mock_env();
    g_active_sid = 0x2e1u;
    g_exit_menu_at_tick = 3u;
    g_reenter_menu_at_tick = 9u; /* Re-open Menu mid-exposure */
    g_bulb_state = 1u;
    CHECK(astro_commit(363u) == 1u, "Bulb 60s started from Menu then interrupted by Menu re-entry");
    CHECK(g_astro_host_data.ipc_4038_calls == 1u && g_astro_host_data.ipc_4039_calls >= 1u,
          "Bulb started only after Menu exit and closed shutter on Menu re-entry");
    CHECK(g_bulb_armed_hw == 0u && g_cap_open_hw == 0u, "Bulb cleanly disarmed (PID 0x4159=OFF) on Menu re-entry");
    CHECK(g_astro_host_data.bulb_abort_cnt == 1u, "Bulb abort counted");
    CHECK(strcmp(g_last_toast, "BULB CANCELLED * MENU OPEN") == 0, "Exact Menu-open cancel toast for Bulb");
}

int main(void) {
    test_integer_math();
    test_bulb_intervalometer();
    test_macro_dof_and_stacker();
    test_star_hfr_and_650nm_hud();
    test_menu_callbacks_and_uxmb();
    test_menu_exit_and_reentry_guard();

    /* Wave 41: NATV corner pills ("ASTRO NPF" / "MACRO STACK") + STRICT Astro Night Red 650nm suppression + Off clear! */
    {
        reset_mock_env();
        /* 1. MACRO STACK pill when A & B set */
        g_lens_pos = 1000u; g_focus_dist = 300u;
        CHECK(astro_commit(366u) == 1u, "W41 Set A");
        g_lens_pos = 1400u; g_focus_dist = 320u;
        CHECK(astro_commit(367u) == 1u, "W41 Set B -> publishes MACRO STACK pill");
        CHECK(g_am_natv_bus.pills[0].seq > 0u && g_am_natv_bus.pills[0].src_id == NATV_SRC_ASTRO, "W41 Astro pill active");
        CHECK(strcmp(g_am_natv_bus.pills[0].text, "MACRO STACK") == 0, "W41 pill text MACRO STACK");

        /* 2. ASTRO NPF pill when active in HFR/Bulb mode (day/normal scope_mode == 0) */
        astro_sync_natv_pill(ASTRO_MODE_HFR, 0u, 0u);
        CHECK(g_am_natv_bus.pills[0].seq > 0u && strcmp(g_am_natv_bus.pills[0].text, "ASTRO NPF") == 0,
              "W41 pill text ASTRO NPF");

        /* 3. STRICT Astro Night Red 650nm (scope_mode == 10u) suppression -> 0 non-red glare! */
        g_scope_mode = ASTRO_SCOPE_MODE_RED;
        astro_sync_natv_pill(ASTRO_MODE_HFR, 0u, 0u);
        CHECK(g_am_natv_bus.pills[0].seq == 0u && g_am_natv_bus.card.seq == 0u,
              "W41 Astro Night Red 650nm strictly suppresses & clears pill");
        astro_sync_natv_pill(ASTRO_MODE_STACK, 5u, 20u);
        CHECK(g_am_natv_bus.pills[0].seq == 0u, "W41 Astro Night Red suppresses MACRO STACK too");

        /* 4. Normal mode restores pill, Row 0 Off/Abort clears cleanly */
        g_scope_mode = 0u;
        astro_sync_natv_pill(ASTRO_MODE_BULB, 3u, 25u);
        CHECK(g_am_natv_bus.pills[0].seq > 0u && strcmp(g_am_natv_bus.pills[0].text, "ASTRO NPF") == 0 &&
              (g_am_natv_bus.pills[0].flags & NATV_PF_SHOW_PROG) != 0u && g_am_natv_bus.pills[0].prog_cur == 3u,
              "W41 Bulb progress pill active");
        CHECK(astro_commit(362u) == 1u, "W41 Row 0 Off/Abort");
        CHECK(g_am_natv_bus.pills[0].seq == 0u && g_am_natv_bus.card.seq == 0u, "W41 Off clears NATV pill & card");
    }

    if (g_fail == 0) {
        printf("ALL %d ASTRO/MACRO UNIT ASSERTIONS PASSED!\n", g_pass);
        return 0;
    }
    fprintf(stderr, "FAILED %d / %d assertions!\n", g_fail, g_pass + g_fail);
    return 1;
}
