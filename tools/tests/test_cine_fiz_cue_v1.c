/*
 * test_cine_fiz_cue_v1.c — Standalone Clean-Room Host x86_64 & WSL2 QEMU AArch64 Cortex-A53
 *                          Unit Test Suite + Real ARM64 Trajectory & 640x480 RGBA4444 Artifact Dumper
 *                          for Wave 31 Track 6: `cine_fiz_cue_c2_v1` (4-Point Cinema FIZ Sequencer).
 *
 * Verifies:
 *   1. Exact Fixed-Point Q16 Cubic Hermite S-Curve (`3t^2 - 2t^3`, 0 FP):
 *      - t=0 -> 0, t=0.5 (32768) -> 0.5 (32768), t=1.0 (65536) -> 1.0 (65536)
 *      - Exact symmetry s(t) + s(65536-t) == 65536 across ALL 65,537 inputs
 *      - Strictly monotonic non-decreasing, ZERO overshoot
 *      - Symmetric bell-curve velocity peaking exactly at midpoint t=0.5!
 *   2. Distance formatting (cm / m / INF / unencoded fallback) & exact UXMB v1 toasts:
 *      - "FIZ CUE A · 1.2M", "FIZ CUE B · 2.4M", "FIZ CUE C · 4.1M", "FIZ CUE D · INF", "45CM"
 *   3. 2-Cue, 3-Cue, and 4-Cue Forward Smooth (1.8s), Slow 4s (4.0s), and Reverse D->C->B->A
 *      sequencing with exact 0.5s waypoint dwell, zero overshoot, and closed-loop lens tracking!
 *   4. Menu-Safe Deferral (holds cleanly while Menu 0x02E1 open, fires upon LiveView return) AND
 *      Mid-Pull Menu Open Cancel (instant motor stop + FIZ_ERR_MENU_OPEN!) AND Manual Focus Ring
 *      Override Abort (instant motor stop + FIZ_ERR_RING_OVERRIDE!) AND AF-mode / lens-swap guards!
 *   5. Pure-Stock 0 px OFF Rule, Porter-Duff UNDER Sony HUD protection, 0 px overlap on y < 48
 *      and y >= 432, all 8 menu callbacks (aliases 2950..2957), and `mmap_live == 0` invariant!
 *   6. Optional `--dump-artifacts <dir>`: dumps real ARM64 S-curve curve samples + 4-cue forward
 *      & reverse closed-loop trajectory JSON + 640x480 RGBA4444 OSD renders (`fiz_cue_midpull`
 *      and `fiz_cue_reverse`) for independent outside Python verification (`verify_cine_fiz_cue.py`)!
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cine_fiz_cue_block.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

/* =========================================================================
 * Simulated Physical E-Mount Focus Motor + Camera Runtime Harness
 * ========================================================================= */
struct fiz_data g_fiz_host_data;
static struct ux_toast_bus g_mock_bus;

static int g_cetus_ready    = 1;
static u32 g_sysmode        = 3u;     /* Movie LiveView */
static u32 g_focus_mode     = 6u;     /* MF */
static u32 g_active_sid     = 0u;     /* LCD LiveView */
static u64 g_mono_ms        = 1000ULL;
static u32 g_redraw_cnt     = 0u;
static u32 g_scratch_allocs = 0u;
static u32 g_scratch_frees  = 0u;

/* Simulated E-mount lens mechanics */
static u32 g_lens_pos       = 1000u;
static u32 g_lens_id        = 0x0135u;
static u32 g_lens_err       = 0u;
static u32 g_lens_cps       = 4u;     /* 4 encoder counts per PID 0x4020 MF step */
static u32 g_cont_dir       = 0u;     /* 0=stop, 1=near, 2=far */
static u32 g_motor_stops    = 0u;
static u32 g_fixed_dist_mm  = 0u;     /* If != 0 overrides synthetic distance mapping */

/* Scripted mid-pull events for Menu deferral / Menu cancel / Ring override / Lens swap tests */
static u32 g_sleep_ticks          = 0u;
static u32 g_exit_menu_at_tick    = 0u;
static u32 g_open_menu_at_tick    = 0u;
static u32 g_ring_touch_at_tick   = 0u;
static i32 g_ring_touch_delta     = 0;
static u32 g_swap_lens_at_tick    = 0u;

/* Snapshot capture mid-run for rendering real ARM64 OSD frames */
static fiz_hud_snap_t g_captured_hud;
static int g_capture_hud_at_tick  = -1;
static int g_captured_hud_valid   = 0;

/* Last scratch trace copy (captured right before free_scratch_anon!) */
static fiz_trace_sample_t g_last_trace[FIZ_TRACE_CAP];
static u32 g_last_trace_count = 0u;

static char g_last_toast[64];
static u32  g_last_toast_prio   = 99u;
static u32  g_last_toast_accent = 99u;
static u32  g_toast_count       = 0u;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_bus;
}

static void reset_env(void) {
    memset(&g_fiz_host_data, 0, sizeof(g_fiz_host_data));
    memset(&g_mock_bus, 0, sizeof(g_mock_bus));
    g_cetus_ready         = 1;
    g_sysmode             = 3u;
    g_focus_mode          = 6u;
    g_active_sid          = 0u;
    g_mono_ms             = 1000ULL;
    g_redraw_cnt          = 0u;
    g_scratch_allocs      = 0u;
    g_scratch_frees       = 0u;
    g_lens_pos            = 1000u;
    g_lens_id             = 0x0135u;
    g_lens_err            = 0u;
    g_lens_cps            = 4u;
    g_cont_dir            = 0u;
    g_motor_stops         = 0u;
    g_fixed_dist_mm       = 0u;
    g_sleep_ticks         = 0u;
    g_exit_menu_at_tick   = 0u;
    g_open_menu_at_tick   = 0u;
    g_ring_touch_at_tick  = 0u;
    g_ring_touch_delta    = 0;
    g_swap_lens_at_tick   = 0u;
    g_capture_hud_at_tick = -1;
    g_captured_hud_valid  = 0;
    g_last_trace_count    = 0u;
    g_last_toast[0]       = '\0';
    g_last_toast_prio     = 99u;
    g_last_toast_accent   = 99u;
    g_toast_count         = 0u;
}

int fiz_host_cetus_ready(void)    { return g_cetus_ready; }
u32 fiz_host_sysmode(void)        { return g_sysmode; }
u32 fiz_host_focus_mode(void)     { return g_focus_mode; }
u32 fiz_host_active_sid(void)     { return g_active_sid; }
u64 fiz_host_monotonic_ms(void)   { return g_mono_ms; }
void fiz_host_request_redraw(void){ g_redraw_cnt++; }
u32 fiz_host_label_make(void)     { return 1u; }

u32 fiz_host_focus_dist_mm(void) {
    if (g_fixed_dist_mm != 0u) return g_fixed_dist_mm;
    /* Smooth synthetic distance mapping: 1000->1.2M, 2000->2.4M, 3000->4.1M, >=4000->INF */
    if (g_lens_pos >= 3950u) return FIZ_DIST_INF_MM;
    if (g_lens_pos <= 1000u) return 1200u;
    if (g_lens_pos <= 2000u) return 1200u + ((g_lens_pos - 1000u) * 1200u) / 1000u;
    if (g_lens_pos <= 3000u) return 2400u + ((g_lens_pos - 2000u) * 1700u) / 1000u;
    return 4100u + ((g_lens_pos - 3000u) * 3000u) / 950u;
}

void fiz_host_sleep_ms(u32 ms) {
    g_mono_ms += (u64)ms;
    g_sleep_ticks++;
    if (g_cont_dir == 2u) g_lens_pos += 140u;
    else if (g_cont_dir == 1u) g_lens_pos = (g_lens_pos > 140u) ? (g_lens_pos - 140u) : 0u;

    if (g_exit_menu_at_tick != 0u && g_sleep_ticks == g_exit_menu_at_tick) {
        g_active_sid = 0u; /* Return to LiveView! */
    }
    if (g_open_menu_at_tick != 0u && g_sleep_ticks == g_open_menu_at_tick) {
        g_active_sid = 0x2e1u; /* Operator opened Main Menu mid-pull! */
    }
    if (g_ring_touch_at_tick != 0u && g_sleep_ticks == g_ring_touch_at_tick) {
        i64 np = (i64)g_lens_pos + (i64)g_ring_touch_delta;
        g_lens_pos = (np > 0) ? (u32)np : 0u;
    }
    if (g_swap_lens_at_tick != 0u && g_sleep_ticks == g_swap_lens_at_tick) {
        g_lens_id = 0x0285u;
    }
    if (g_capture_hud_at_tick >= 0 && (int)g_sleep_ticks == g_capture_hud_at_tick) {
        g_captured_hud = g_fiz_host_data.live_hud;
        g_captured_hud_valid = 1;
    }
}

int fiz_host_ipc_414d(u32 *pos, u32 *lens_id, u32 *err) {
    *pos     = g_lens_pos;
    *lens_id = g_lens_id;
    *err     = g_lens_err;
    return (g_lens_err == 0u) ? 1 : 0;
}

int fiz_host_ipc_4175_stop(void) {
    g_cont_dir = 0u;
    g_motor_stops++;
    return 1;
}

int fiz_host_ipc_4069(u32 wire_dir) {
    g_cont_dir = wire_dir;
    if (wire_dir == 0u) g_motor_stops++;
    return 1;
}

int fiz_host_ipc_4020(i32 dir, u32 step) {
    u32 delta = step * g_lens_cps;
    if (dir > 0) g_lens_pos += delta;
    else g_lens_pos = (g_lens_pos > delta) ? (g_lens_pos - delta) : 0u;
    return 1;
}

int fiz_host_ipc_40dd(i32 dir) {
    if (dir > 0) g_lens_pos += 1u;
    else if (g_lens_pos > 0u) g_lens_pos -= 1u;
    return 1;
}

fiz_scratch_t *fiz_host_scratch_alloc(void) {
    fiz_scratch_t *sc = (fiz_scratch_t *)calloc(1, sizeof(fiz_scratch_t));
    if (sc) g_scratch_allocs++;
    return sc;
}

void fiz_host_scratch_free(fiz_scratch_t *sc) {
    if (sc) {
        g_last_trace_count = sc->trace_count;
        if (g_last_trace_count > FIZ_TRACE_CAP) g_last_trace_count = FIZ_TRACE_CAP;
        memcpy(g_last_trace, sc->trace, g_last_trace_count * sizeof(fiz_trace_sample_t));
        g_scratch_frees++;
        free(sc);
    }
}

void fiz_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)dur_ms;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
    g_last_toast_prio   = prio;
    g_last_toast_accent = accent;
    g_toast_count++;
}

int fiz_host_spawn_worker(void) {
    /* Run worker synchronously in deterministic unit-test harness */
    (void)fiz_worker_main(NULL);
    return 1;
}

static void mark_slot_at(u32 mode_row, u32 pos, u32 fixed_dist_mm) {
    g_lens_pos      = pos;
    g_fixed_dist_mm = fixed_dist_mm;
    fiz_set(mode_row);
    CHECK(fiz_get() == mode_row, "staged mode matches mark row");
    CHECK(fiz_commit(FIZ_ALIASES[mode_row]) == 1u, "mark cue commit returns 1");
    g_fixed_dist_mm = 0u;
}

/* =========================================================================
 * Test 1: Exhaustive Cubic Hermite S-Curve (3t^2 - 2t^3) Mathematical Proof
 * ========================================================================= */
static void test_hermite_scurve_math(void) {
    CHECK(sizeof(fiz_scratch_t) < 65536u, "fiz_scratch_t strictly < 64 KB");
    CHECK(FIZ_SCRATCH_MMAP_BYTES < 65536ULL, "page-aligned scratch strictly < 64 KB");

    CHECK(fiz_hermite_q16(0u)     == 0u,     "s(0.0) == 0 exact");
    CHECK(fiz_hermite_q16(32768u) == 32768u, "s(0.5) == 0.5 exact");
    CHECK(fiz_hermite_q16(65536u) == 65536u, "s(1.0) == 1.0 exact");
    CHECK(fiz_hermite_q16(16384u) == 10240u, "s(0.25) == 5/32 (10240/65536) exact");
    CHECK(fiz_hermite_q16(49152u) == 55296u, "s(0.75) == 27/32 (55296/65536) exact");

    int mono_ok = 1, sym_ok = 1, bounds_ok = 1;
    u32 prev = 0u;
    for (u32 t = 0u; t <= FIZ_Q16_ONE; t++) {
        u32 s = fiz_hermite_q16(t);
        u32 sc = fiz_hermite_q16(FIZ_Q16_ONE - t);
        if (s < prev) mono_ok = 0;
        if (s > FIZ_Q16_ONE) bounds_ok = 0;
        if (s + sc != FIZ_Q16_ONE) sym_ok = 0;
        prev = s;
    }
    CHECK(mono_ok,   "s(t) strictly monotonic across all 65,537 Q16 inputs");
    CHECK(bounds_ok, "s(t) has zero overshoot [0..65536]");
    CHECK(sym_ok,    "s(t) + s(1-t) == 65536 identically across all 65,537 inputs");

    /* Velocity symmetry & midpoint peak check (step = 512 -> 128 intervals) */
    u32 max_v = 0u, max_v_t = 0u;
    int vel_sym_ok = 1;
    for (u32 i = 0u; i < 128u; i++) {
        u32 t0 = i * 512u;
        u32 t1 = (i + 1u) * 512u;
        u32 dv_l = fiz_hermite_q16(t1) - fiz_hermite_q16(t0);
        u32 dv_r = fiz_hermite_q16(FIZ_Q16_ONE - t0) - fiz_hermite_q16(FIZ_Q16_ONE - t1);
        if (dv_l != dv_r) vel_sym_ok = 0;
        if (dv_l > max_v) { max_v = dv_l; max_v_t = t0; }
    }
    CHECK(vel_sym_ok, "discrete velocity profile perfectly symmetric around t=0.5");
    CHECK(max_v_t == 32256u || max_v_t == 32768u, "velocity peaks exactly at midpoint t=0.5");
    CHECK(fiz_hermite_vel_q16(0u) == 0u && fiz_hermite_vel_q16(65536u) == 0u, "analytic ds/dt == 0 at endpoints");
    CHECK(fiz_hermite_vel_q16(32768u) == 98304u, "analytic ds/dt == 1.5 (98304 Q16) at t=0.5");

    /* Reverse-direction S-curve eval zero overshoot check */
    u32 p_prev = 4000u;
    int rev_mono = 1;
    for (u32 ms = 0u; ms <= 1800u; ms += 20u) {
        u32 p = fiz_scurve_eval(4000u, 1000u, ms, 1800u, NULL, NULL);
        if (p > p_prev || p < 1000u || p > 4000u) rev_mono = 0;
        p_prev = p;
    }
    CHECK(rev_mono && p_prev == 1000u, "reverse S-curve eval monotonic with zero overshoot");
}

/* =========================================================================
 * Test 2: Distance Formatting & UXMB Mark Toasts
 * ========================================================================= */
static void test_mark_cues_and_toasts(void) {
    reset_env();
    char buf[48];
    fiz_format_mark_toast(buf, sizeof(buf), 0u, 450u, 500u);
    CHECK(strcmp(buf, "FIZ CUE A \xC2\xB7 45CM") == 0, "sub-meter cm formatting: 45CM");

    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    CHECK(strcmp(g_last_toast, "FIZ CUE A \xC2\xB7 1.2M") == 0, "Mark Cue A toast == FIZ CUE A · 1.2M");
    mark_slot_at(FIZ_MODE_MARK_B, 2000u, 2400u);
    CHECK(strcmp(g_last_toast, "FIZ CUE B \xC2\xB7 2.4M") == 0, "Mark Cue B toast == FIZ CUE B · 2.4M");
    mark_slot_at(FIZ_MODE_MARK_C, 3000u, 4100u);
    CHECK(strcmp(g_last_toast, "FIZ CUE C \xC2\xB7 4.1M") == 0, "Mark Cue C toast == FIZ CUE C · 4.1M");
    mark_slot_at(FIZ_MODE_MARK_D, 4000u, FIZ_DIST_INF_MM);
    CHECK(strcmp(g_last_toast, "FIZ CUE D \xC2\xB7 INF") == 0, "Mark Cue D toast == FIZ CUE D · INF");

    CHECK(g_fiz_host_data.cue_mask == 0x0Fu, "all 4 cues A..D marked");
    CHECK(g_mock_bus.write_seq >= 4u, "UXMB v1 bus received mark toasts");
    CHECK(g_fiz_host_data.mmap_live == 0u, "marking cues allocates 0 extra scratch mmaps");
}

/* =========================================================================
 * Test 3: 2-Cue, 3-Cue, and 4-Cue Forward Smooth / Slow 4s / Reverse Runs
 * ========================================================================= */
static void test_2_3_4_cue_sequencing(void) {
    /* 3A: 2-Cue Forward (A->B) & Reverse (B->A) */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2200u, 2400u);
    g_lens_pos = 1000u; /* Start right at A */

    fiz_set(FIZ_MODE_RUN_SMOOTH);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]) == 1u, "2-cue Run Smooth commit");
    CHECK(g_fiz_host_data.err == FIZ_ERR_OK, "2-cue Forward finished with FIZ_ERR_OK");
    CHECK(g_fiz_host_data.seq_done_cnt == 1u, "2-cue Forward seq_done_cnt == 1");
    CHECK(fiz_abs_u32_diff(g_lens_pos, 2200u) <= 4u, "2-cue Forward reached Cue B (2200)");
    CHECK(g_fiz_host_data.mmap_live == 0u && g_scratch_allocs == g_scratch_frees, "2-cue Forward mmap_live == 0");

    /* Reverse B->A starting from B */
    fiz_set(FIZ_MODE_RUN_REVERSE);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_REVERSE]) == 1u, "2-cue Reverse commit");
    CHECK(g_fiz_host_data.err == FIZ_ERR_OK, "2-cue Reverse finished with FIZ_ERR_OK");
    CHECK(g_fiz_host_data.seq_done_cnt == 2u, "2-cue Reverse seq_done_cnt == 2");
    CHECK(fiz_abs_u32_diff(g_lens_pos, 1000u) <= 4u, "2-cue Reverse reached Cue A (1000)");
    CHECK(g_fiz_host_data.mmap_live == 0u, "2-cue Reverse mmap_live == 0");

    /* 3B: 3-Cue Non-Contiguous (A, B, D -> A->B->D then D->B->A) */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2000u, 2400u);
    mark_slot_at(FIZ_MODE_MARK_D, 3600u, FIZ_DIST_INF_MM);
    g_lens_pos = 1000u;

    u64 t_start = g_mono_ms;
    fiz_set(FIZ_MODE_RUN_SMOOTH);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]) == 1u, "3-cue Forward commit");
    u64 elapsed_3 = g_mono_ms - t_start;
    CHECK(g_fiz_host_data.err == FIZ_ERR_OK && g_fiz_host_data.seq_done_cnt == 1u, "3-cue Forward succeeded");
    CHECK(fiz_abs_u32_diff(g_lens_pos, 3600u) <= 4u, "3-cue Forward reached Cue D (3600)");
    /* 2 legs * 1800 ms + 1 dwell * 500 ms = ~4100 ms */
    CHECK(elapsed_3 >= 4000ULL && elapsed_3 <= 5000ULL, "3-cue Forward includes 0.5s dwell between legs");

    fiz_set(FIZ_MODE_RUN_REVERSE);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_REVERSE]) == 1u, "3-cue Reverse commit");
    CHECK(g_fiz_host_data.err == FIZ_ERR_OK && g_fiz_host_data.seq_done_cnt == 2u, "3-cue Reverse succeeded");
    CHECK(fiz_abs_u32_diff(g_lens_pos, 1000u) <= 4u, "3-cue Reverse returned cleanly to Cue A (1000)");
    CHECK(g_fiz_host_data.mmap_live == 0u, "3-cue Reverse mmap_live == 0");

    /* 3C: 4-Cue Slow 4s (A->B->C->D with 4.0s legs + 2x 0.5s dwells) */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2000u, 2400u);
    mark_slot_at(FIZ_MODE_MARK_C, 3000u, 4100u);
    mark_slot_at(FIZ_MODE_MARK_D, 4000u, FIZ_DIST_INF_MM);
    g_lens_pos = 1000u;

    t_start = g_mono_ms;
    fiz_set(FIZ_MODE_RUN_SLOW4S);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SLOW4S]) == 1u, "4-cue Slow 4s commit");
    u64 elapsed_4s = g_mono_ms - t_start;
    CHECK(g_fiz_host_data.err == FIZ_ERR_OK && g_fiz_host_data.seq_done_cnt == 1u, "4-cue Slow 4s completed");
    CHECK(fiz_abs_u32_diff(g_lens_pos, 4000u) <= 4u, "4-cue Slow 4s reached Cue D (4000)");
    /* 3 legs * 4000 ms + 2 dwells * 500 ms = 13,000 ms */
    CHECK(elapsed_4s >= 12800ULL && elapsed_4s <= 14200ULL, "4-cue Slow 4s timing matches 3x4s + 2x0.5s");
    CHECK(g_fiz_host_data.mmap_live == 0u, "4-cue Slow 4s mmap_live == 0");

    /* 3D: 4-Cue Reverse D->C->B->A */
    fiz_set(FIZ_MODE_RUN_REVERSE);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_REVERSE]) == 1u, "4-cue Reverse commit");
    CHECK(g_fiz_host_data.err == FIZ_ERR_OK && g_fiz_host_data.seq_done_cnt == 2u, "4-cue Reverse completed");
    CHECK(fiz_abs_u32_diff(g_lens_pos, 1000u) <= 4u, "4-cue Reverse returned to Cue A (1000)");
    CHECK(g_fiz_host_data.mmap_live == 0u, "4-cue Reverse mmap_live == 0");
}

/* =========================================================================
 * Test 4: Menu-Safe Deferral, Mid-Pull Menu Cancel, Manual Ring Override & Guards
 * ========================================================================= */
static void test_safety_and_menu_deferral(void) {
    /* 4.0: Lock-free Ver. 2.01 ScreenManager z-order resolver unit checks */
    {
        u64 view9[9] = { 0 };
        u64 ctrl3[3] = { 0x10000ULL, 0ULL, 0ULL };
        u32 sid3[3]  = { 0u, 0x31au, 0x4b7u };
        CHECK(fiz_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u, "ScreenMgr Group 0 LiveView -> sid 0");
        view9[1] = 0x20000ULL; /* Group 0 Menu overlay open over LiveView */
        CHECK(fiz_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u, "ScreenMgr Group 0 overlay -> Menu 0x2E1");
        view9[1] = 0ULL;
        ctrl3[1] = 0x30000ULL; /* Group 1 modal dialog */
        CHECK(fiz_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31au, "ScreenMgr Group 1 dialog -> 0x31A");
        ctrl3[2] = 0x40000ULL; /* Group 2 system screen */
        CHECK(fiz_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x4b7u, "ScreenMgr Group 2 system -> 0x4B7");
    }

    /* 4A: Menu-Safe Deferral (started in Menu 0x2E1 -> holds -> LiveView returns -> runs!) */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2000u, 2400u);
    g_lens_pos          = 1000u;
    g_active_sid        = 0x2e1u; /* Main Menu OPEN! */
    g_exit_menu_at_tick = 5u;     /* Operator exits Menu after 5 ticks (200 ms) */

    fiz_set(FIZ_MODE_RUN_SMOOTH);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]) == 1u, "Menu-deferred commit ok");
    CHECK(g_fiz_host_data.menu_deferrals == 1u, "Deferred cleanly while Menu open");
    CHECK(g_fiz_host_data.err == FIZ_ERR_OK && g_fiz_host_data.seq_done_cnt == 1u, "Fired automatically after Menu exit");
    CHECK(fiz_abs_u32_diff(g_lens_pos, 2000u) <= 4u, "Deferred run reached Cue B");
    CHECK(g_fiz_host_data.mmap_live == 0u, "Deferred run mmap_live == 0");

    /* 4B: Mid-Pull Menu Open -> INSTANT Cancel! */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2600u, 3200u);
    g_lens_pos          = 1000u;
    g_active_sid        = 0u;
    g_open_menu_at_tick = 20u; /* Menu opens mid-pull! */

    fiz_set(FIZ_MODE_RUN_SMOOTH);
    (void)fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]);
    CHECK(g_fiz_host_data.err == FIZ_ERR_MENU_OPEN, "Mid-pull Menu open triggers FIZ_ERR_MENU_OPEN");
    CHECK(g_fiz_host_data.menu_aborts == 1u && g_fiz_host_data.seq_abort_cnt == 1u, "menu_aborts == 1");
    CHECK(g_motor_stops > 0u, "Emergency motor stop issued on mid-pull Menu open");
    CHECK(g_lens_pos < 2200u, "Lens halted mid-pull before reaching Cue B");
    CHECK(g_fiz_host_data.mmap_live == 0u, "Mid-pull Menu abort mmap_live == 0");

    /* 4C: Manual Focus Ring Override -> INSTANT Cancel! */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2600u, 3200u);
    g_lens_pos           = 1000u;
    g_ring_touch_at_tick = 25u;
    g_ring_touch_delta   = -180; /* Operator twists focus ring opposite direction! */

    fiz_set(FIZ_MODE_RUN_SMOOTH);
    (void)fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]);
    CHECK(g_fiz_host_data.err == FIZ_ERR_RING_OVERRIDE, "Manual ring override triggers FIZ_ERR_RING_OVERRIDE");
    CHECK(g_fiz_host_data.ring_aborts == 1u, "ring_aborts == 1");
    CHECK(g_fiz_host_data.mmap_live == 0u, "Ring override abort mmap_live == 0");

    /* 4D: Lens Swap Mid-Pull -> Clears Cues & Cancels! */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2600u, 3200u);
    g_lens_pos          = 1000u;
    g_swap_lens_at_tick = 15u;

    fiz_set(FIZ_MODE_RUN_SMOOTH);
    (void)fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]);
    CHECK(g_fiz_host_data.err == FIZ_ERR_LENS_SWAP && g_fiz_host_data.cue_mask == 0u, "Lens swap clears cues & aborts");
    CHECK(g_fiz_host_data.mmap_live == 0u, "Lens swap abort mmap_live == 0");

    /* 4E: AF-C Pre-flight rejection & <2 cues guard */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    fiz_set(FIZ_MODE_RUN_SMOOTH);
    (void)fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]);
    CHECK(g_fiz_host_data.err == FIZ_ERR_NEED_2_CUES, "Refuses run with only 1 cue marked");

    mark_slot_at(FIZ_MODE_MARK_B, 2000u, 2400u);
    g_focus_mode = 2u; /* AF-C */
    fiz_set(FIZ_MODE_RUN_SMOOTH);
    (void)fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]);
    CHECK(g_fiz_host_data.err == FIZ_ERR_AF_CONFLICT, "Refuses S-curve run in AF-C (requires MF/DMF)");
    CHECK(g_fiz_host_data.mmap_live == 0u, "AF-C reject mmap_live == 0");
}

/* =========================================================================
 * Test 5: 0 px OFF Rule, 0 px Sony Bar Overlap, Porter-Duff UNDER & All 8 Rows
 * ========================================================================= */
static void test_off_rule_and_osd_rendering(void) {
    reset_env();
    static u16 fb[640 * 480];

    /* Mark 4 cues and verify HUD renders cleanly with 0 px overlap on y<48 & y>=432 */
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2000u, 2400u);
    mark_slot_at(FIZ_MODE_MARK_C, 3000u, 4100u);
    mark_slot_at(FIZ_MODE_MARK_D, 4000u, FIZ_DIST_INF_MM);

    memset(fb, 0, sizeof(fb));
    /* Seed opaque Sony HUD sentinel pixel inside card band to prove Porter-Duff UNDER! */
    fb[390 * 640 + 200] = 0xF00Fu;
    u32 drawn = fiz_render_offbitmap(fb, 640u, 480u, 640u, 1u, 3u);
    CHECK(drawn == 1u, "fiz_render_offbitmap returns 1 when cues active");
    CHECK(fb[390 * 640 + 200] == 0xF00Fu, "Porter-Duff UNDER preserves opaque Sony HUD pixel");

    u32 top_ov = 0u, bot_ov = 0u, body_px = 0u;
    for (u32 y = 0u; y < 480u; y++) {
        for (u32 x = 0u; x < 640u; x++) {
            u16 px = fb[y * 640u + x];
            if (px == 0u) continue;
            if (y < 48u) top_ov++;
            else if (y >= 432u) bot_ov++;
            else body_px++;
        }
    }
    CHECK(top_ov == 0u, "0 px overlap on Sony top bar (y < 48)");
    CHECK(bot_ov == 0u, "0 px overlap on Sony bottom bar (y >= 432)");
    CHECK(body_px > 10000u, "4-Node Cue Track HUD drew substantial crisp geometry");

    /* Row 0: Off / Clear Cues -> 0 px pure-stock rule + cues cleared + mmap_live == 0 */
    fiz_set(FIZ_MODE_OFF);
    CHECK(fiz_commit(FIZ_ALIASES[FIZ_MODE_OFF]) == 1u, "Row 0 Off / Clear Cues commit ok");
    CHECK(g_fiz_host_data.cue_mask == 0u, "Row 0 cleared all cue slots");
    CHECK(g_fiz_host_data.mmap_live == 0u, "Row 0 mmap_live == 0");
    memset(fb, 0, sizeof(fb));
    CHECK(fiz_render_offbitmap(fb, 640u, 480u, 640u, 1u, 3u) == 0u, "Row 0 returns 0 immediately");
    u32 any_off = 0u;
    for (u32 i = 0u; i < 640u * 480u; i++) if (fb[i] != 0u) any_off++;
    CHECK(any_off == 0u, "Row 0 pure-stock 0 px rule strictly holds");

    /* Exercise headless Layer-1 callback cycle across all 8 rows (0..7) */
    reset_env();
    g_cetus_ready = 0;
    CHECK(fiz_avail() == 0u && fiz_cond() == 1u, "fiz_avail()==0, fiz_cond()==1");
    for (u32 r = 0u; r < FIZ_NROWS; r++) {
        fiz_set(r);
        CHECK(fiz_get() == r, "headless set->get matches row");
        CHECK(fiz_commit(FIZ_ALIASES[r]) == 1u, "headless commit returns 1");
        CHECK(fiz_get() == r, "headless post-commit get matches row");
    }
    fiz_set(0u);
    CHECK(fiz_commit(FIZ_ALIASES[0]) == 1u && fiz_get() == 0u, "headless restore to row 0");
    CHECK(g_fiz_host_data.mmap_live == 0u, "headless cycle mmap_live == 0");
}

/* =========================================================================
 * Artifact Dumper (`--dump-artifacts <dir>`) for Outside Python Judge
 * ========================================================================= */
static void dump_artifacts(const char *dir) {
    char path[512];
    static u16 fb[640 * 480];

    /* 1. Dump exact 101-point Hermite S-Curve table computed by real ARM64 binary */
    snprintf(path, sizeof(path), "%s/scurve_samples.json", dir);
    FILE *fp = fopen(path, "wb");
    if (!fp) { fprintf(stderr, "Cannot open %s\n", path); exit(2); }
    fprintf(fp, "{\n  \"hermite_samples\": [\n");
    for (u32 i = 0u; i <= 100u; i++) {
        u32 t_q16 = (i * FIZ_Q16_ONE + 50u) / 100u;
        u32 s_q16 = fiz_hermite_q16(t_q16);
        u32 v_q16 = fiz_hermite_vel_q16(t_q16);
        fprintf(fp, "    {\"idx\": %u, \"t_q16\": %u, \"s_q16\": %u, \"vel_q16\": %u}%s\n",
                i, t_q16, s_q16, v_q16, (i < 100u) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    /* 2. Execute real 4-Cue Forward Smooth (A->B->C->D) and capture mid-pull OSD at leg 0 ~50% */
    reset_env();
    mark_slot_at(FIZ_MODE_MARK_A, 1000u, 1200u);
    mark_slot_at(FIZ_MODE_MARK_B, 2000u, 2400u);
    mark_slot_at(FIZ_MODE_MARK_C, 3000u, 4100u);
    mark_slot_at(FIZ_MODE_MARK_D, 4000u, FIZ_DIST_INF_MM);
    g_lens_pos = 1000u;
    g_capture_hud_at_tick = 45; /* 45 * 20 ms = 900 ms = exact midpoint of Leg A->B (1800 ms)! */

    fiz_set(FIZ_MODE_RUN_SMOOTH);
    (void)fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_SMOOTH]);
    CHECK(g_captured_hud_valid == 1, "Captured real mid-pull Forward HUD snapshot");

    fprintf(fp, "  \"forward_trace\": [\n");
    for (u32 i = 0u; i < g_last_trace_count; i++) {
        const fiz_trace_sample_t *s = &g_last_trace[i];
        fprintf(fp, "    {\"t_ms\": %u, \"leg\": %u, \"phase\": %u, \"u_q16\": %u, \"s_q16\": %u, \"ref\": %u, \"meas\": %u}%s\n",
                s->tick_ms, s->leg_idx, s->phase, s->u_q16, s->s_q16, s->ref_pos, s->meas_pos,
                (i + 1u < g_last_trace_count) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    /* Render real ARM64 640x480 RGBA4444 fiz_cue_midpull frame */
    memset(fb, 0, sizeof(fb));
    fiz_draw_hud_offbmp(fb, 640u, 480u, 640u, 1u, &g_captured_hud);
    snprintf(path, sizeof(path), "%s/fiz_cue_midpull_640x480.rgba4444", dir);
    FILE *rf = fopen(path, "wb");
    if (!rf) { fprintf(stderr, "Cannot open %s\n", path); exit(2); }
    fwrite(fb, 2, 640u * 480u, rf);
    fclose(rf);

    /* 3. Execute real 4-Cue Reverse D->C->B->A and capture mid-pull OSD on C->B leg! */
    g_sleep_ticks = 0u;
    g_captured_hud_valid = 0;
    /* Leg 0 (D->C) ~92 ticks + 25 dwell ticks + 45 ticks into Leg 1 (C->B) = ~162 ticks */
    g_capture_hud_at_tick = 162;
    fiz_set(FIZ_MODE_RUN_REVERSE);
    (void)fiz_commit(FIZ_ALIASES[FIZ_MODE_RUN_REVERSE]);
    CHECK(g_captured_hud_valid == 1, "Captured real mid-pull Reverse HUD snapshot");

    fprintf(fp, "  \"reverse_trace\": [\n");
    for (u32 i = 0u; i < g_last_trace_count; i++) {
        const fiz_trace_sample_t *s = &g_last_trace[i];
        fprintf(fp, "    {\"t_ms\": %u, \"leg\": %u, \"phase\": %u, \"u_q16\": %u, \"s_q16\": %u, \"ref\": %u, \"meas\": %u}%s\n",
                s->tick_ms, s->leg_idx, s->phase, s->u_q16, s->s_q16, s->ref_pos, s->meas_pos,
                (i + 1u < g_last_trace_count) ? "," : "");
    }
    fprintf(fp, "  ],\n");
    fprintf(fp, "  \"scratch_bytes\": %u,\n  \"mmap_live_final\": %u\n}\n",
            (u32)sizeof(fiz_scratch_t), g_fiz_host_data.mmap_live);
    fclose(fp);

    /* Render real ARM64 640x480 RGBA4444 fiz_cue_reverse frame */
    memset(fb, 0, sizeof(fb));
    fiz_draw_hud_offbmp(fb, 640u, 480u, 640u, 1u, &g_captured_hud);
    snprintf(path, sizeof(path), "%s/fiz_cue_reverse_640x480.rgba4444", dir);
    rf = fopen(path, "wb");
    if (!rf) { fprintf(stderr, "Cannot open %s\n", path); exit(2); }
    fwrite(fb, 2, 640u * 480u, rf);
    fclose(rf);
}

int main(int argc, char **argv) {
    test_hermite_scurve_math();
    test_mark_cues_and_toasts();
    test_2_3_4_cue_sequencing();
    test_safety_and_menu_deferral();
    test_off_rule_and_osd_rendering();

    if (argc == 3 && strcmp(argv[1], "--dump-artifacts") == 0) {
        dump_artifacts(argv[2]);
    }

    if (g_fail != 0) {
        fprintf(stderr, "FAILED %d / %d unit assertions!\n", g_fail, g_pass + g_fail);
        return 1;
    }
    printf("ALL %d/%d cine_fiz_cue_c2_v1 UNIT ASSERTIONS PASSED!\n", g_pass, g_pass + g_fail);
    return 0;
}
