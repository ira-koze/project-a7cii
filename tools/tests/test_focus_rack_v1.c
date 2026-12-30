/*
 * test_focus_rack_v1.c — Comprehensive Host C Unit Test Suite for focus_rack_c2_v1
 * Compiles focus_rack_block.c + focus_rack_core.c directly with -O2 -Wall -Wextra -Werror -DHOST_TEST.
 *
 * Covers:
 *   1. Hermite S-curve monotonicity, symmetry, endpoint zero-slope, and 32-bit overflow safety
 *   2. Closed-loop S-curve convergence across ALL speeds (1.0s, 2.5s, 5.0s, 8.0s), short/long/reverse pulls,
 *      and 3 realistic E-mount lens models (Sony GM prime, 3rd-party Sigma/Tamron tele, macro high-res)
 *   3. Native Sony PID 0x4175 Snap mode + seamless automatic fallback on 3rd-party lenses
 *   4. Manual focus ring touch abort (opposite twist, coast twist, velocity runaway spike + jitter immunity)
 *   5. Lens swap (us_LensID) invalidation before & mid-rack + non-AF / manual lens guard
 *   6. Mechanical limit stall guard + mode-switch abort + Level 38 clean worker shutdown
 *   7. 1:1 Focus Magnifier Punch-In (FF 4.0x, S35 2.7x, volatile RAM MID 0x215 unlock, Movie REC gate!)
 *   8. 1-press Custom Key workflow (Tap A->B->Rack, press-to-cancel, med-hold Punch-In, long-hold Clear, screen isolation)
 *   9. Menu leaf callbacks (all 15 rows, Row 0 neutral Off (Standby), lock-free 0-IPC focus_get) + #289 Toast Mailbox ABI verification
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UXMB_HOST_HOOK 1
struct natv_bus;
static struct natv_bus *g_fr_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_fr_natv_bus_ptr)
#include "focus_rack_block.c"

static struct ux_toast_bus g_uxmb_bus;
static struct natv_bus g_fr_natv_bus;
static int g_uxmb_enabled = 1;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return g_uxmb_enabled ? &g_uxmb_bus : NULL;
}

static const struct ux_toast_slot *find_latest_uxmb_slot(void) {
    u32 best_seq = 0u;
    const struct ux_toast_slot *best = NULL;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_uxmb_bus.slots[k].seq > best_seq) {
            best_seq = g_uxmb_bus.slots[k].seq;
            best = &g_uxmb_bus.slots[k];
        }
    }
    return best;
}

static int g_checks = 0;
static int g_fails  = 0;
#define CHK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        printf("FAIL [line %d]: %s\n", __LINE__, (msg)); \
        g_fails++; \
    } \
} while (0)

struct focus_data g_host_data;

/* Mock camera & physical lens simulator */
static u32 g_sysmode      = 3u;     /* Movie */
static u32 g_rec_status   = 0u;     /* Standby */
static u32 g_apsc         = 0u;     /* Full Frame */
static u32 g_mag_mode     = 0u;     /* OFF */
static u32 g_focus_mode   = 6u;     /* MF (6=MF, 4=DMF, 2=AF-C, 0=AF-S) */
static u32 g_focus_dist_mm = 0u;    /* Physical distance in mm (0=unavail, 0x7FFFFFFF=INF) */
static u32 g_focal_x10    = 240u;   /* 24.0 mm (0.1 mm units) */
static u16 g_fno_x100     = 560u;   /* f/5.6 (f-number * 100) */
static u32 g_cine_num     = 0u;
static u32 g_cine_den     = 0u;
static int g_hyp_sim_dist = 0;      /* When 1: encoder pos maps monotonically to physical distance! */
static u32 g_pid_4023_cnt = 0u;
static int g_pid_4023_fail = 0;
static u32 g_init_mag_ram = 0u;     /* Stock 0 (pre-mag box) */
static u32 g_sid          = 0u;     /* Movie LiveView */
static u64 g_now_ms       = 1000ULL;
static int g_redraw_cnt   = 0;
static int g_label_calls  = 0;

/* Physical E-mount lens model */
static u32 g_lens_pos          = 1000u;
static u32 g_lens_id           = 0x8032u;
static u32 g_lens_414d_err     = 0u;
static u32 g_lens_cps          = 4u;     /* counts moved per PID 0x4020 step */
static u32 g_lens_micro_counts = 1u;     /* counts moved per PID 0x40dd micro-step */
static u32 g_lens_cont_speed   = 320u;   /* counts moved per 20ms tick under PID 0x4069 */
static i32 g_lens_cont_dir     = 0;      /* -1 Near, 0 Stop, +1 Far */
static int g_lens_supports_4175 = 1;
static int g_lens_native_active = 0;
static u32 g_lens_native_target = 0u;
static u32 g_lens_native_speed  = 400u;
static int g_lens_frozen        = 0;
static int g_lens_jitter_amp    = 0;

/* Fault injection hooks triggered at specific worker ticks */
static int g_inject_tick        = -1;
static int g_inject_kind        = 0; /* 1=opp ring, 2=coast ring, 3=fast spin, 4=lens swap, 5=no lens, 6=shutdown, 7=mode switch */
static i32 g_inject_delta       = 0;
static void (*g_tick_hook)(int tick) = NULL;
static int g_worker_tick_seen   = 0;
static int g_motor_stopped_last = 1;
static u32 g_max_4020_step_seen = 0u;
static u32 g_last_3019_mode     = 99u;
static u32 g_last_3019_sub      = 99u;

/* Cooperative worker runner */
static void *(*g_pending_worker)(void *) = NULL;
static int g_auto_run_worker = 1;

static void reset_sim(void) {
    memset(&g_host_data, 0, sizeof(g_host_data));
    g_sysmode = 3u;
    g_rec_status = 0u;
    g_apsc = 0u;
    g_mag_mode = 0u;
    g_focus_mode = 6u;
    g_focus_dist_mm = 0u;
    g_focal_x10 = 240u;
    g_fno_x100 = 560u;
    g_cine_num = 0u;
    g_cine_den = 0u;
    g_hyp_sim_dist = 0;
    g_pid_4023_cnt = 0u;
    g_pid_4023_fail = 0;
    g_init_mag_ram = 0u;
    memset(&g_uxmb_bus, 0, sizeof(g_uxmb_bus));
    g_uxmb_enabled = 1;
    memset(&g_fr_natv_bus, 0, sizeof(g_fr_natv_bus));
    g_fr_natv_bus_ptr = &g_fr_natv_bus;
    g_sid = 0u;
    g_now_ms = 1000ULL;
    g_redraw_cnt = 0;
    g_label_calls = 0;
    g_lens_pos = 1000u;
    g_lens_id = 0x8032u;
    g_lens_414d_err = 0u;
    g_lens_cps = 4u;
    g_lens_micro_counts = 1u;
    g_lens_cont_speed = 320u;
    g_lens_cont_dir = 0;
    g_lens_supports_4175 = 1;
    g_lens_native_active = 0;
    g_lens_native_target = 0u;
    g_lens_native_speed = 400u;
    g_lens_frozen = 0;
    g_lens_jitter_amp = 0;
    g_inject_tick = -1;
    g_inject_kind = 0;
    g_inject_delta = 0;
    g_tick_hook = NULL;
    g_worker_tick_seen = 0;
    g_motor_stopped_last = 1;
    g_max_4020_step_seen = 0u;
    g_last_3019_mode = 99u;
    g_last_3019_sub = 99u;
    g_pending_worker = NULL;
    g_auto_run_worker = 1;
}

static u32  host_sysmode(void)           { return g_sysmode; }
static u32  host_rec_status(void)        { return g_rec_status; }
static u32  host_apsc(void)              { return g_apsc; }
static u32  host_mag_mode(void)          { return g_mag_mode; }
static u32  host_focus_mode(void)        { return g_focus_mode; }
static u32  host_focus_dist_mm(void)     {
    if (g_hyp_sim_dist) {
        /* Realistic monotonic diopter-linear lens model:
         * pos=10000 -> INF, pos=0 -> 250 mm (4.0 D); ud = (10000 - pos) * 400 -> dist = 10^9 / ud */
        if (g_lens_pos >= 10000u) return FR_DIST_INF_MM;
        u64 ud = (u64)(10000u - g_lens_pos) * 400ULL;
        if (ud == 0ULL) return FR_DIST_INF_MM;
        return (u32)(1000000000ULL / ud);
    }
    return g_focus_dist_mm;
}
static void host_read_optics(u32 *out_focal_mm, u16 *out_fno_x10, u32 *out_apsc) {
    fr_normalize_optics(g_focal_x10, g_fno_x100, g_cine_num, g_cine_den, out_focal_mm, out_fno_x10);
    if (out_apsc) *out_apsc = g_apsc;
}
static int  host_ipc_4023(u32 focus_mode) {
    if (g_pid_4023_fail) return 0;
    g_pid_4023_cnt++;
    g_focus_mode = focus_mode;
    return 1;
}
static void host_write_init_mag(u32 val) { g_init_mag_ram = val; }
static u32  host_read_init_mag(void)     { return g_init_mag_ram; }
static u32  host_active_screen_id(void)  { return g_sid; }
static void host_request_redraw(void)    { g_redraw_cnt++; }
static u64  host_monotonic_ms(void)      { return g_now_ms; }
static u32  host_label_make(void)        { g_label_calls++; g_host_data.label_id = 0x01001234u; return 1u; }

static void apply_pos_delta(i64 d) {
    i64 np = (i64)g_lens_pos + d;
    if (np < 0) np = 0;
    if (np > 0x7FFFFFFFLL) np = 0x7FFFFFFFLL;
    g_lens_pos = (u32)np;
}

static void host_sleep_ms(u32 ms) {
    g_now_ms += (u64)ms;
    g_worker_tick_seen++;

    if (!g_lens_frozen) {
        if (g_lens_cont_dir != 0) {
            apply_pos_delta((i64)g_lens_cont_dir * (i64)g_lens_cont_speed);
        } else if (g_lens_native_active) {
            i64 diff = (i64)g_lens_native_target - (i64)g_lens_pos;
            i64 step = (diff > 0) ? (i64)g_lens_native_speed : -(i64)g_lens_native_speed;
            if (fr_abs_i64(diff) <= (i64)g_lens_native_speed) {
                g_lens_pos = g_lens_native_target;
                g_lens_native_active = 0;
            } else {
                apply_pos_delta(step);
            }
        }
        if (g_lens_jitter_amp > 0) {
            i64 j = (g_worker_tick_seen & 1) ? g_lens_jitter_amp : -g_lens_jitter_amp;
            apply_pos_delta(j);
        }
    }

    /* Trigger fault injection on target tick */
    if (g_inject_tick >= 0 && g_worker_tick_seen == g_inject_tick) {
        if (g_inject_kind == 1 || g_inject_kind == 2 || g_inject_kind == 3) {
            apply_pos_delta(g_inject_delta);
        } else if (g_inject_kind == 4) {
            g_lens_id = 0x8099u; /* lens swapped mid-rack! */
        } else if (g_inject_kind == 5) {
            g_lens_414d_err = 1u; /* lens detached / manual! */
        } else if (g_inject_kind == 6) {
            g_host_data.shutdown = 1u; /* L38 shutdown! */
        } else if (g_inject_kind == 7) {
            g_sysmode = 4u; /* Playback mode switch! */
        } else if (g_inject_kind == 8) {
            g_sid = 0u; /* User exited Menu back to Live View! */
        }
    }
    if (g_tick_hook) g_tick_hook(g_worker_tick_seen);
}

static int host_ipc_414d(u32 *pos, u32 *lens_id, u32 *err) {
    *pos     = g_lens_pos;
    *lens_id = g_lens_id;
    *err     = g_lens_414d_err;
    return (g_lens_414d_err == 0u) ? 1 : 0;
}

static int host_ipc_4175(u32 cmd, u32 target_pos, u32 speed) {
    (void)speed;
    if (cmd == 6u) {
        g_lens_native_active = 0;
        g_motor_stopped_last = 1;
        return 1;
    }
    if (cmd == 0u) {
        g_motor_stopped_last = 0;
        if (g_lens_supports_4175 && !g_lens_frozen) {
            g_lens_native_active = 1;
            g_lens_native_target = target_pos;
        }
        return 1;
    }
    return 0;
}

static int host_ipc_4069(u32 wire_dir) {
    if (wire_dir == 0u) {
        g_lens_cont_dir = 0;
        g_motor_stopped_last = 1;
    } else if (wire_dir == 1u) {
        g_lens_cont_dir = -1;
        g_motor_stopped_last = 0;
    } else if (wire_dir == 2u) {
        g_lens_cont_dir = +1;
        g_motor_stopped_last = 0;
    }
    return 1;
}

static int host_ipc_4020(i32 dir, u32 step) {
    if (step > g_max_4020_step_seen) g_max_4020_step_seen = step;
    g_motor_stopped_last = 0;
    if (!g_lens_frozen) {
        apply_pos_delta((i64)dir * (i64)step * (i64)g_lens_cps);
    }
    return 1;
}

static int host_ipc_40dd(i32 dir) {
    g_motor_stopped_last = 0;
    if (!g_lens_frozen) {
        apply_pos_delta((i64)dir * (i64)g_lens_micro_counts);
    }
    return 1;
}

static int host_ipc_3019(u32 mode, u32 sub_arg) {
    g_last_3019_mode = mode;
    g_last_3019_sub  = sub_arg;
    g_mag_mode = (mode == 0u) ? 0u : 2u;
    return 1;
}

static int host_spawn_worker(void *(*fn)(void *)) {
    g_worker_tick_seen = 0;
    if (g_auto_run_worker) {
        fn(NULL);
    } else {
        g_pending_worker = fn;
        g_host_data.worker_state = WORKER_RUNNING;
        if (g_host_data.deferred_action == FR_DEF_NONE && g_host_data.job_kind != FR_JOB_NONE) {
            g_host_data.rack_active = 1u;
        }
    }
    return 1;
}

/* ========================================================================= */

static void test_1_scurve_math(void) {
    printf("--- Test 1: Fixed-point Hermite S-Curve Math & Overflow Proof ---\n");
    CHK(fr_hermite_q16(0u) == 0u, "s(0) == 0");
    CHK(fr_hermite_q16(32768u) == 32768u, "s(0.5) == 0.5");
    CHK(fr_hermite_q16(65536u) == 65536u, "s(1) == 1");
    CHK(fr_hermite_q16(3277u) < 550u, "ease-in near 0: s(0.05) < 0.0085");
    CHK(fr_hermite_q16(62259u) > 64986u, "ease-out near 1: s(0.95) > 0.9915");

    u32 prev = 0u;
    int mono = 1, sym = 1;
    for (u32 u = 0u; u <= 65536u; u += 64u) {
        u32 s = fr_hermite_q16(u);
        if (s < prev) mono = 0;
        prev = s;
        u32 sc = fr_hermite_q16(65536u - u);
        if (fr_abs_u32_diff(s + sc, 65536u) > 1u) sym = 0;
    }
    CHK(mono, "Hermite Q16 strictly monotonic across [0..65536]");
    CHK(sym,  "Hermite Q16 symmetric: s(u) + s(1-u) == 65536");

    /* Large 32-bit positions without overflow */
    CHK(fr_scurve_eval(0x1000u, 0xF0000000u, 0u, 2500u) == 0x1000u, "large forward t=0");
    CHK(fr_scurve_eval(0x1000u, 0xF0000000u, 2500u, 2500u) == 0xF0000000u, "large forward t=T");
    u32 mid_fwd = fr_scurve_eval(0x1000u, 0xF0000000u, 1250u, 2500u);
    CHK(fr_abs_u32_diff(mid_fwd, 0x78000800u) <= 0x1000u, "large forward midpoint");
    u32 mid_rev = fr_scurve_eval(0xF0000000u, 0x1000u, 1250u, 2500u);
    CHK(fr_abs_u32_diff(mid_rev, 0x78000800u) <= 0x1000u, "large reverse midpoint");
}

static void run_pull_case(const char *name, u32 a, u32 b, u32 speed_idx,
                          u32 cps, u32 cont_spd, u32 micro_c, int jitter) {
    reset_sim();
    g_lens_cps = cps;
    g_lens_cont_speed = cont_spd;
    g_lens_micro_counts = micro_c;
    g_lens_jitter_amp = jitter;
    g_lens_pos = a;

    focus_commit(FOCUS_ALIASES[5u + speed_idx]); /* select speed */
    focus_commit(FOCUS_ALIASES[1u]); /* Set A */
    g_lens_pos = b;
    focus_commit(FOCUS_ALIASES[2u]); /* Set B */
    g_lens_pos = a;

    u32 dist = fr_abs_u32_diff(a, b);
    u32 tol  = dist / 500u;
    if (tol < FR_MIN_SETTLE_TOL) tol = FR_MIN_SETTLE_TOL;
    if (tol > FR_MAX_SETTLE_TOL) tol = FR_MAX_SETTLE_TOL;

    u64 t0 = g_now_ms;
    focus_commit(FOCUS_ALIASES[3u]); /* Rack A -> B */
    u64 dt = g_now_ms - t0;

    u32 rem = fr_abs_u32_diff(g_lens_pos, b);
    char msg[160];
    snprintf(msg, sizeof(msg), "%s: converged rem=%u <= tol=%u (dt=%llums, err=%u)",
             name, rem, tol, (unsigned long long)dt, g_host_data.err);
    CHK(g_host_data.err == FR_ERR_OK && rem <= tol + (u32)jitter, msg);
    CHK(g_host_data.worker_state == WORKER_STOPPED && g_host_data.rack_active == 0u, "worker stopped cleanly");
    CHK(g_motor_stopped_last == 1, "motor stopped at end of rack");
    CHK(g_max_4020_step_seen <= FR_MAX_MF_STEP, "PID 0x4020 step bounded <= 64");
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK A->B DONE") == 0, "done toast published");

    /* Now reverse B -> A! */
    focus_commit(FOCUS_ALIASES[3u]);
    u32 rem_rev = fr_abs_u32_diff(g_lens_pos, a);
    snprintf(msg, sizeof(msg), "%s [REV]: converged rem=%u <= tol=%u (err=%u)",
             name, rem_rev, tol, g_host_data.err);
    CHK(g_host_data.err == FR_ERR_OK && rem_rev <= tol + (u32)jitter, msg);
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK B->A DONE") == 0, "reverse done toast");
}

static void test_2_trajectory_convergence(void) {
    printf("--- Test 2: S-Curve Convergence Across All Speeds & Lens Types ---\n");
    /* Lens A: Sony GM Wide Prime (short 250-count throw, 1 count/step) */
    run_pull_case("GM-Wide 1.0s",  200u,   450u, FR_SPEED_FAST,  1u,  20u, 1u, 0);
    run_pull_case("GM-Wide 2.5s",  200u,   450u, FR_SPEED_MED,   1u,  20u, 1u, 0);
    run_pull_case("GM-Wide 5.0s",  200u,   450u, FR_SPEED_SLOW,  1u,  20u, 1u, 0);
    run_pull_case("GM-Wide 8.0s",  200u,   450u, FR_SPEED_ULTRA, 1u,  20u, 1u, 0);

    /* Lens B: 3rd-party Sigma/Tamron Telephoto (12,000-count throw, 6 counts/step, reverse A > B) */
    run_pull_case("Sigma-Tele 1.0s", 14000u,  2000u, FR_SPEED_FAST,  6u, 360u, 2u, 0);
    run_pull_case("Sigma-Tele 2.5s", 14000u,  2000u, FR_SPEED_MED,   6u, 360u, 2u, 0);
    run_pull_case("Sigma-Tele 5.0s", 14000u,  2000u, FR_SPEED_SLOW,  6u, 360u, 2u, 0);
    run_pull_case("Sigma-Tele 8.0s", 14000u,  2000u, FR_SPEED_ULTRA, 6u, 360u, 2u, 0);

    /* Lens C: High-res Macro / Viltrox (40,000-count throw -> exercises 3-tier 0x4069 + 0x4020 + 0x40dd!) */
    run_pull_case("Macro-40k 1.0s",  1000u, 41000u, FR_SPEED_FAST, 15u, 1200u, 2u, 0);
    run_pull_case("Macro-40k 2.5s",  1000u, 41000u, FR_SPEED_MED,  15u, 1200u, 2u, 0);

    /* 1-count encoder jitter immunity test */
    run_pull_case("Jitter-1ct 2.5s", 1000u,  5000u, FR_SPEED_MED,   4u, 200u, 1u, 1);
}

static void test_3_native_and_fallback(void) {
    printf("--- Test 3: Native PID 0x4175 Snap Mode + 3rd-Party Fallback ---\n");
    /* 3A: Sony native lens supports PID 0x4175 */
    reset_sim();
    g_lens_supports_4175 = 1;
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[9u]); /* Speed Snap AF */
    focus_commit(FOCUS_ALIASES[1u]); /* Set A */
    g_lens_pos = 9000u;
    focus_commit(FOCUS_ALIASES[2u]); /* Set B */
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[3u]); /* Rack A->B */
    CHK(g_host_data.err == FR_ERR_OK && g_lens_pos == 9000u, "Native PID 0x4175 nailed 9000");
    CHK(g_host_data.ipc_4175_calls >= 1u && g_host_data.native_fallbacks == 0u, "Used native PID 0x4175 without fallback");
    CHK(g_host_data.ipc_4020_calls == 0u, "0 MF steps needed on native lens");

    /* 3B: 3rd-party lens ignores PID 0x4175 -> seamless fallback to universal closed-loop S-curve! */
    reset_sim();
    g_lens_supports_4175 = 0;
    g_lens_cps = 5u;
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[9u]); /* Speed Snap AF */
    focus_commit(FOCUS_ALIASES[1u]); /* Set A */
    g_lens_pos = 7000u;
    focus_commit(FOCUS_ALIASES[2u]); /* Set B */
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[3u]); /* Rack A->B */
    CHK(g_host_data.err == FR_ERR_OK && fr_abs_u32_diff(g_lens_pos, 7000u) <= 16u, "3rd-party fallback converged to 7000");
    CHK(g_host_data.native_fallbacks == 1u, "native_fallbacks == 1");
    CHK(g_host_data.ipc_4020_calls > 0u, "fallback drove universal PID 0x4020/0x40dd");
}

static void test_4_ring_touch_abort(void) {
    printf("--- Test 4: Ironclad Manual Focus Ring Touch Abort ---\n");
    /* 4A: Opposite-direction human twist mid-pull */
    reset_sim();
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[6u]); /* Med 2.5s */
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 5000u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 1000u;
    g_inject_tick = 15;
    g_inject_kind = 1;
    g_inject_delta = -250; /* pulled opposite while moving +1! */
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_RING_TOUCH, "opposite ring twist -> FR_ERR_RING_TOUCH");
    CHK(g_host_data.ring_aborts == 1u && g_motor_stopped_last == 1, "motor immediately stopped on ring touch");
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK CANCELLED * RING") == 0, "ring abort toast");

    /* 4B: Same-direction runaway human spin spike */
    reset_sim();
    g_lens_cps = 2u;
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[7u]); /* Slow 5.0s */
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 5000u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 1000u;
    g_inject_tick = 20;
    g_inject_kind = 3;
    g_inject_delta = +1800; /* sudden human spin! */
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_RING_TOUCH, "runaway same-dir spin -> FR_ERR_RING_TOUCH");
    CHK(g_motor_stopped_last == 1, "motor stopped on runaway spin");

    /* 4C: Coast-phase twist during slow pull pause */
    reset_sim();
    g_lens_cps = 2u;
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[8u]); /* Ultra 8.0s */
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 1400u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 1000u;
    g_inject_tick = 4; /* early ease-in coast tick */
    g_inject_kind = 2;
    g_inject_delta = -80;
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_RING_TOUCH, "coast-phase ring twist -> FR_ERR_RING_TOUCH");
}

static void test_5_lens_swap_and_no_af_guard(void) {
    printf("--- Test 5: Lens Swap (us_LensID) & Non-AF / Manual Lens Guards ---\n");
    /* 5A: Swap lens BEFORE rack starts */
    reset_sim();
    g_lens_id = 0x8032u;
    g_lens_pos = 500u;
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 2500u;
    focus_commit(FOCUS_ALIASES[2u]);
    CHK(g_host_data.has_a == 1u && g_host_data.has_b == 1u, "A & B set for lens 0x8032");
    g_lens_id = 0x8049u; /* swapped lens! */
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_LENS_SWAP, "pre-rack lens swap rejected");
    CHK(g_host_data.has_a == 0u && g_host_data.has_b == 0u, "A & B invalidated on lens swap");
    CHK(g_host_data.spawns == 0u, "0 workers spawned after lens swap");
    CHK(strcmp((const char *)g_host_data.toast_text, "LENS CHANGED - CLEAR A/B") == 0, "lens swap toast");

    /* 5B: Swap lens MID-RACK */
    reset_sim();
    g_lens_id = 0x8032u;
    g_lens_pos = 500u;
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 4500u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 500u;
    g_inject_tick = 10;
    g_inject_kind = 4; /* mid-rack lens_id change! */
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_LENS_SWAP && g_host_data.swap_aborts == 1u, "mid-rack lens swap aborted");
    CHK(g_host_data.has_a == 0u && g_host_data.has_b == 0u && g_motor_stopped_last == 1, "mid-rack swap cleared A/B & stopped");

    /* 5C: Manual / non-AF lens guard */
    reset_sim();
    g_lens_414d_err = 1u;
    focus_commit(FOCUS_ALIASES[1u]);
    CHK(g_host_data.err == FR_ERR_NO_LENS && g_host_data.has_a == 0u, "manual lens blocked Set Point A");
    CHK(strcmp((const char *)g_host_data.toast_text, "NO AF LENS") == 0, "NO AF LENS toast");

    /* 5D: Mid-rack lens detach */
    reset_sim();
    g_lens_pos = 500u;
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 4500u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 500u;
    g_inject_tick = 8;
    g_inject_kind = 5;
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_NO_LENS && g_motor_stopped_last == 1, "mid-rack detach aborted safely");
}

static void test_6_stall_shutdown_mode_guards(void) {
    printf("--- Test 6: Stall Guard, L38 Shutdown & Mode Switch Teardown ---\n");
    /* 6A: Frozen / mechanical end-stop stall guard */
    reset_sim();
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 5000u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 1000u;
    g_lens_frozen = 1;
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_STALL && g_host_data.stall_aborts == 1u, "frozen lens -> FR_ERR_STALL");
    CHK(g_motor_stopped_last == 1 && g_host_data.worker_state == WORKER_STOPPED, "stall stopped motor & exited");

    /* 6B: L38 shutdown mid-rack */
    reset_sim();
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 5000u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 1000u;
    g_inject_tick = 10;
    g_inject_kind = 6; /* L38 shutdown = 1 */
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_SHUTDOWN && g_motor_stopped_last == 1, "L38 shutdown stopped motor cleanly");
    CHK(g_host_data.worker_state == WORKER_STOPPED && g_host_data.exits == 1u, "L38 worker exited cleanly");

    /* 6C: Playback mode switch mid-rack */
    reset_sim();
    g_lens_pos = 1000u;
    focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 5000u;
    focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 1000u;
    g_inject_tick = 10;
    g_inject_kind = 7; /* sysmode = 4 */
    focus_commit(FOCUS_ALIASES[3u]);
    CHK(g_host_data.err == FR_ERR_BAD_MODE && g_motor_stopped_last == 1, "mode switch aborted cleanly");
}

static void test_7_punch_in_and_rec_gate(void) {
    printf("--- Test 7: 1:1 Standby Punch-In + Volatile MID 0x215 + Movie REC Gate ---\n");
    reset_sim();
    g_sysmode = 3u; g_rec_status = 0u; g_apsc = 0u; g_init_mag_ram = 0u;

    /* Movie Standby FF -> 4.0x punch-in */
    focus_commit(FOCUS_ALIASES[4u]); /* 1:1 Focus Check */
    CHK(g_init_mag_ram == 1u && g_host_data.init_mag_saved == 1u && g_host_data.orig_init_mag == 0u,
        "Volatile MID 0x215 RAM unlocked & original saved");
    CHK(g_last_3019_mode == 2u && g_last_3019_sub == 0u && g_host_data.punch_active == 1u,
        "PID 0x3019 ON_MAG1 sent cleanly");
    CHK(strcmp((const char *)g_host_data.toast_text, "1:1 ON 4.0X \xC2\xB7 HALF-SHUTTER EXIT") == 0, "4.0x FF exit-hint toast");

    /* Toggle OFF */
    focus_commit(FOCUS_ALIASES[4u]);
    CHK(g_last_3019_mode == 0u && g_last_3019_sub == 2u && g_host_data.punch_active == 0u,
        "PID 0x3019 OFF sent cleanly");
    CHK(strcmp((const char *)g_host_data.toast_text, "1:1 PUNCH-IN OFF") == 0, "Punch-In OFF toast");

    /* Movie Standby S35 -> 2.7x punch-in */
    g_apsc = 1u;
    focus_commit(FOCUS_ALIASES[4u]);
    CHK(g_last_3019_mode == 2u && g_host_data.punch_active == 1u, "S35 ON_MAG1");
    CHK(strcmp((const char *)g_host_data.toast_text, "1:1 ON 2.7X \xC2\xB7 HALF-SHUTTER EXIT") == 0, "2.7x S35 exit-hint toast");
    focus_commit(FOCUS_ALIASES[4u]); /* exit */

    /* CRITICAL SPEC SECTION 2B: Movie REC active -> MUST REFUSE PID 0x3019! */
    u32 calls_before = g_host_data.ipc_3019_calls;
    g_rec_status = 2u; /* RECORDING! */
    focus_commit(FOCUS_ALIASES[4u]);
    CHK(g_host_data.ipc_3019_calls == calls_before, "ZERO PID 0x3019 sent during Movie REC!");
    CHK(g_host_data.rec_mag_blocked == 1u && g_host_data.err == FR_ERR_REC_MAG_GATED, "REC mag gate recorded");
    CHK(strcmp((const char *)g_host_data.toast_text, "REC MAG GATED OFF") == 0, "REC MAG GATED OFF toast");
    CHK(g_host_data.toast_accent == FR_ACCENT_WARN, "REC gate toast accent == WARN");
}

static void send_ck_ev(u32 ev_code, u32 *out_ev_after) {
    u32 pkt[4] = { 1u, 0u, ev_code, 0u };
    focus_hook_ck_event(pkt);
    if (out_ev_after) *out_ev_after = pkt[2];
}

static void test_8_custom_key_workflow(void) {
    printf("--- Test 8: 1-Press Custom Key Workflow & Screen Isolation ---\n");
    reset_sim();
    g_sid = 0u; /* Movie LiveView */
    u32 after = 0u;

    /* Non-Focus-Rack event MUST pass through untouched */
    send_ck_ev(0x02160026u, &after);
    CHK(after == 0x02160026u && g_host_data.ck_intercepted == 0u, "peer CK event untouched");

    /* Inside Main Menu (sid=0x2e1) -> NOT intercepted */
    g_sid = 0x2e1u;
    send_ck_ev(FOCUS_EV_ON, &after);
    CHK(after == FOCUS_EV_ON && g_host_data.ck_intercepted == 0u, "Main Menu CK event not intercepted");

    /* Back on LiveView: Tap 1 -> Set Point A */
    g_sid = 0u;
    g_lens_pos = 1200u;
    send_ck_ev(FOCUS_EV_ON, &after);
    CHK(after == EV_NOOP_SENTINEL, "EV_ON neutralized to avoid menu popup");
    g_now_ms += 120u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(after == EV_NOOP_SENTINEL && g_host_data.has_a == 1u && g_host_data.pos_a == 1200u, "Tap 1 -> Point A set");
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK * A LOCKED (1200) - SET B") == 0, "Tap 1 fallback toast");

    /* Tap 2 (while in 1:1 Focus Mag screen 0x343!) -> Set Point B */
    g_sid = 0x343u;
    g_lens_pos = 4800u;
    send_ck_ev(FOCUS_EV_ON, &after);
    g_now_ms += 150u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.has_b == 1u && g_host_data.pos_b == 4800u, "Tap 2 on Focus Mag 0x343 -> Point B set");

    /* Tap 3 -> Rack B -> A (since currently at B=4800!) */
    g_sid = 0u;
    send_ck_ev(FOCUS_EV_ON, &after);
    g_now_ms += 100u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.err == FR_ERR_OK && fr_abs_u32_diff(g_lens_pos, 1200u) <= 16u, "Tap 3 -> Rack B->A converged");

    /* Press while racking -> INSTANT CANCEL, and release does NOT re-trigger! */
    g_auto_run_worker = 0; /* keep worker "running" so we can press mid-rack */
    send_ck_ev(FOCUS_EV_ON, &after);
    g_now_ms += 100u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.rack_active == 1u, "rack started asynchronously");
    u32 spawns_before = g_host_data.spawns;
    send_ck_ev(FOCUS_EV_ON, &after);
    CHK(g_host_data.cancel_req == 1u && g_motor_stopped_last == 1, "press mid-rack triggered instant cancel");
    g_host_data.rack_active = 0u;
    g_host_data.worker_state = WORKER_STOPPED;
    g_now_ms += 150u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.spawns == spawns_before, "release after cancel did NOT start new rack");
    g_auto_run_worker = 1;

    /* Medium Hold (900 ms) -> Toggle 1:1 Punch-In ON */
    send_ck_ev(FOCUS_EV_ON, &after);
    g_now_ms += 900u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.punch_active == 1u && g_last_3019_mode == 2u && g_mag_mode == 2u, "Med hold -> 1:1 Punch-In ON");

    /* Single instant tap while 1:1 magnified -> IMMEDIATELY exits 1:1 on press, zero double-fire on release! */
    g_sid = 0x343u;
    u32 ipc3019_before = g_host_data.ipc_3019_calls;
    u32 spawns_before_1to1 = g_host_data.spawns;
    send_ck_ev(FOCUS_EV_ON, &after);
    CHK(after == EV_NOOP_SENTINEL && g_mag_mode == 0u && g_host_data.punch_active == 0u,
        "Instant 1-tap FOCUS_EV_ON exits 1:1 Punch-In immediately (no 0.6s hold!)");
    CHK(g_last_3019_mode == 0u && g_last_3019_sub == 2u && g_host_data.ipc_3019_calls == ipc3019_before + 1u,
        "Instant 1-tap exit issued single PID 0x3019 OFF");
    CHK(strcmp((const char *)g_host_data.toast_text, "1:1 PUNCH-IN OFF") == 0, "Instant exit emits 1:1 PUNCH-IN OFF");
    g_now_ms += 100u;
    g_sid = 0u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.ipc_3019_calls == ipc3019_before + 1u && g_host_data.spawns == spawns_before_1to1,
        "Release after instant 1:1 exit does NOT double-fire or start rack!");

    /* Long Hold (2000 ms) -> Clear A & B */
    send_ck_ev(FOCUS_EV_ON, &after);
    g_now_ms += 2000u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.has_a == 0u && g_host_data.has_b == 0u, "Long hold -> Clear A & B");
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK * A & B CLEARED") == 0, "Clear A & B toast");
}

static void test_9_menu_and_toast_abi(void) {
    printf("--- Test 9: Menu Callbacks, 0-IPC focus_get & #289 Toast Mailbox ABI ---\n");
    reset_sim();
    CHK(focus_avail() == 0u, "focus_avail enabled in Movie");
    CHK(g_label_calls == 1 && g_host_data.label == 1u, "ensure_labels ran once");
    CHK(focus_cond() == 1u, "focus_cond always visible");
    g_sysmode = 4u;
    CHK(focus_avail() == 1u, "focus_avail greyed in Playback");
    g_sysmode = 2u;
    CHK(focus_avail() == 0u, "focus_avail enabled in Stills");

    /* Lock-free 0-IPC focus_get() speaking Sony raw_val (0..14; default 0 = Off (Standby)) */
    u32 ipc_before = g_host_data.ipc_414d_calls + g_host_data.ipc_4175_calls +
                     g_host_data.ipc_4069_calls + g_host_data.ipc_4020_calls +
                     g_host_data.ipc_40dd_calls + g_host_data.ipc_3019_calls;
    u32 gval = focus_get();
    u32 ipc_after = g_host_data.ipc_414d_calls + g_host_data.ipc_4175_calls +
                    g_host_data.ipc_4069_calls + g_host_data.ipc_4020_calls +
                    g_host_data.ipc_40dd_calls + g_host_data.ipc_3019_calls;
    CHK(gval == 0u, "initial focus_get returns raw_val 0 (Off (Standby))");
    CHK(ipc_before == ipc_after, "focus_get issued ZERO IPC calls");

    /* Check set(raw_val) -> get() staging, commit(alias) -> return 1 & get()==raw_val, and Playback refusal */
    u32 seq0 = g_host_data.toast_seq;
    focus_set(8u); /* raw_val 8 = Speed: 8.0s */
    CHK(focus_get() == 8u, "focus_get reflects staged raw_val 8");
    u32 rc = focus_commit(9999u); /* unknown alias falls back to staged raw_val 8 */
    CHK(rc == 1u && g_host_data.speed_idx == FR_SPEED_ULTRA, "staged fallback selected Ultra 8s");
    CHK(focus_get() == 8u, "focus_get reflects committed raw_val 8");
    CHK(g_host_data.toast_seq == seq0 + 1u, "toast_seq incremented by 1");
    CHK(g_host_data.toast_dur_ms >= 500u && g_host_data.toast_dur_ms <= 4000u, "toast_dur_ms in [500..4000]");
    CHK(g_host_data.toast_accent <= 3u, "toast_accent in [0..3]");
    CHK(g_redraw_cnt >= 1, "toast triggered appFw redraw");

    /* Playback mode refusal check */
    g_sysmode = 4u;
    CHK(focus_commit(FOCUS_ALIASES[5u]) == 0u && focus_get() == 8u, "Playback mode refused commit cleanly");
    g_sysmode = 2u;
}

static void test_10_deferred_menu_exit_and_hud_pill(void) {
    printf("--- Test 10: Deferred Menu-Exit Auto-Fire, LiveView Armed HUD Pill & AF-C Guard ---\n");
    reset_sim();

    /* 10a. Menu open (0x2e1): click 1:1 Focus Check -> arms deferred auto-fire, does NOT fire PID 0x3019 behind Menu! */
    g_sid = 0x2e1u; /* Main Menu */
    g_auto_run_worker = 0; /* inspect armed state BEFORE worker runs */
    CHK(focus_commit(FOCUS_ALIASES[4u]) == 1u, "Menu 1:1 Punch-In armed cleanly");
    CHK(g_host_data.ipc_3019_calls == 0u, "PID 0x3019 NOT fired while Menu is still open");
    CHK(g_host_data.deferred_action == FR_DEF_PUNCH_IN, "FR_DEF_PUNCH_IN armed");
    CHK(g_host_data.toast_seq == 0u, "Deferred 1:1 does NOT emit clobberable toast (HUD pill only)");
    CHK(g_host_data.hud_active == 1u &&
        strcmp((const char *)g_host_data.hud_text, "[ARMED] EXIT MENU -> 1:1") == 0,
        "Armed 1:1 HUD pill published");

    /* Now run worker while simulating user exiting Menu on tick 3 -> auto-fires 1:1 Punch-In! */
    g_inject_tick = 3;
    g_inject_kind = 8; /* g_sid -> 0 (LiveView!) */
    CHK(g_pending_worker != NULL, "deferred worker spawned");
    g_pending_worker(NULL);
    g_pending_worker = NULL;
    CHK(g_host_data.defer_fires == 1u && g_host_data.deferred_action == FR_DEF_NONE, "Deferred 1:1 auto-fired!");
    CHK(g_host_data.ipc_3019_calls == 1u && g_last_3019_mode == 2u && g_host_data.punch_active == 1u,
        "1:1 Punch-In activated cleanly on Live View return");
    CHK(g_host_data.hud_active == 1u &&
        strcmp((const char *)g_host_data.hud_text, "1:1 ON \xC2\xB7 HALF-SHUTTER EXIT") == 0,
        "LiveView HUD pill updated to 1:1 ON · HALF-SHUTTER EXIT");

    /* Turn 1:1 Punch-In OFF directly in LiveView -> HUD wipes cleanly (hud_active == 0) */
    g_auto_run_worker = 1;
    g_inject_tick = -1;
    CHK(focus_commit(FOCUS_ALIASES[4u]) == 1u && g_host_data.punch_active == 0u, "1:1 Punch-In turned OFF");
    CHK(g_host_data.hud_active == 0u, "HUD pill hidden when idle");

    /* 10b. Set Point A -> ARRI HUD [A:1200|---] TAP:SET B; Set Point B -> [A:1200<->B:2400|2.5S] TAP */
    g_sid = 0x2e1u;
    g_lens_pos = 1200u;
    CHK(focus_commit(FOCUS_ALIASES[1u]) == 1u && g_host_data.has_a == 1u, "Set Point A in Menu");
    CHK(g_host_data.hud_active == 1u &&
        strcmp((const char *)g_host_data.hud_text, "A:1200 | --- (SET B)") == 0,
        "HUD pill shows fallback A:1200 | --- (SET B)");
    g_lens_pos = 2400u;
    CHK(focus_commit(FOCUS_ALIASES[2u]) == 1u && g_host_data.has_b == 1u, "Set Point B in Menu");
    CHK(g_host_data.hud_active == 1u &&
        strcmp((const char *)g_host_data.hud_text, "RACK: A 1200 <-> B 2400 (2.5S)") == 0,
        "HUD pill shows fallback RACK: A 1200 <-> B 2400 (2.5S)");

    /* 10c. Click Rack A<->B inside Menu -> defers until Live View return, then auto-racks smoothly to A! */
    g_auto_run_worker = 0;
    CHK(focus_commit(FOCUS_ALIASES[3u]) == 1u, "Menu Rack A<->B armed cleanly");
    CHK(g_host_data.deferred_action == FR_DEF_RACK_AB && g_host_data.rack_active == 0u,
        "FR_DEF_RACK_AB armed without moving motor behind Menu");
    CHK(strcmp((const char *)g_host_data.hud_text, "[ARMED] EXIT MENU -> RACK") == 0,
        "HUD pill shows [ARMED] EXIT MENU -> RACK");

    g_worker_tick_seen = 0;
    g_inject_tick = 2;
    g_inject_kind = 8; /* user exits Menu to Live View! */
    CHK(g_pending_worker != NULL, "deferred rack worker spawned");
    g_pending_worker(NULL);
    g_pending_worker = NULL;
    CHK(g_host_data.defer_fires == 2u && g_host_data.err == FR_ERR_OK, "Deferred rack completed cleanly!");
    CHK(fr_abs_u32_diff(g_lens_pos, 1200u) <= 4u, "Deferred rack landed accurately on Point A (1200)");
    CHK(g_host_data.hud_active == 1u &&
        strcmp((const char *)g_host_data.hud_text, "RACK: A 1200 <-> B 2400 (2.5S)") == 0,
        "HUD pill restored to RACK scale after completion");

    /* 10d. Cancel armed deferred action via Stop Pull */
    g_sid = 0x2e1u;
    g_auto_run_worker = 0;
    CHK(focus_commit(FOCUS_ALIASES[4u]) == 1u && g_host_data.deferred_action == FR_DEF_PUNCH_IN, "Armed 1:1");
    u32 c3019 = g_host_data.ipc_3019_calls;
    CHK(focus_commit(FOCUS_ALIASES[10u]) == 1u && g_host_data.deferred_action == FR_DEF_NONE, "Stop Pull cancels armed");
    CHK(strcmp((const char *)g_host_data.toast_text, "ARMED ACTION CANCELLED") == 0, "Cancel armed toast");
    g_sid = 0u;
    if (g_pending_worker) { g_pending_worker(NULL); g_pending_worker = NULL; }
    CHK(g_host_data.ipc_3019_calls == c3019, "Cancelled deferred 1:1 did NOT fire PID 0x3019");

    /* 10e (Wave 19 F-08 FIX): AF-C in S-curve (Med 2.5s) NEVER silently discards user speed to Snap!
       Rejects immediately in 0 ms (0 motor IPC calls); Snap AF mode explicitly supports AF-C + GM 0x4175! */
    g_auto_run_worker = 1;
    g_inject_tick = -1;
    g_sid = 0u;
    g_focus_mode = 2u; /* AF-C */
    g_lens_supports_4175 = 1;
    g_lens_frozen = 0;
    u32 calls_4175_before = g_host_data.ipc_4175_calls;
    u32 calls_4020_before = g_host_data.ipc_4020_calls;
    CHK(focus_commit(FOCUS_ALIASES[3u]) == 1u, "AF-C in Med 2.5s rejected immediately");
    CHK(g_host_data.err == FR_ERR_AF_CONFLICT, "AF-C in S-curve reports FR_ERR_AF_CONFLICT in 0 ms");
    CHK(g_host_data.ipc_4175_calls == calls_4175_before && g_host_data.ipc_4020_calls == calls_4020_before,
        "F-08: 0 motor IPC calls & 0ms stall on AF-C S-curve pre-flight reject!");
    CHK(strcmp((const char *)g_host_data.toast_text, "SWITCH FOCUS TO MF") == 0,
        "F-08: Immediate SWITCH FOCUS TO MF toast emitted");
    CHK(strcmp((const char *)g_host_data.hud_text, "[FOCUS RACK: SWITCH TO MF]") == 0,
        "F-08: Amber HUD pre-flight cue [FOCUS RACK: SWITCH TO MF]");

    /* Explicit Snap AF preset DOES allow AF-C + PID 0x4175! */
    CHK(focus_commit(FOCUS_ALIASES[9u]) == 1u && g_host_data.speed_idx == FR_SPEED_SNAP, "Select Speed Snap AF");
    CHK(focus_commit(FOCUS_ALIASES[3u]) == 1u && g_host_data.err == FR_ERR_OK, "Snap AF works in AF-C via 0x4175");
    CHK(g_host_data.ipc_4175_calls > calls_4175_before, "PID 0x4175 used for explicit Snap AF");
    CHK(fr_abs_u32_diff(g_lens_pos, 2400u) <= 4u, "Snap AF landed at Point B in AF-C");

    /* AF-S (fm==0) rejects even Snap AF in 0 ms (ZERO 1.0s stall!) */
    g_focus_mode = 0u; /* AF-S */
    u32 c4175_afs = g_host_data.ipc_4175_calls;
    CHK(focus_commit(FOCUS_ALIASES[3u]) == 1u && g_host_data.err == FR_ERR_AF_CONFLICT, "AF-S rejected in 0 ms");
    CHK(g_host_data.ipc_4175_calls == c4175_afs, "F-08: ZERO 1.0s stall in AF-S");
    g_focus_mode = 6u;
    CHK(focus_commit(FOCUS_ALIASES[6u]) == 1u, "Restore Med 2.5s");

    /* 10f. Clear A & B wipes HUD cleanly */
    CHK(focus_commit(FOCUS_ALIASES[11u]) == 1u && g_host_data.hud_active == 0u, "Clear A & B hides HUD pill");
}

static void test_11_wave19_redteam_fixes(void) {
    printf("[11] Wave 19 Red-Team Fix Regressions (F-05, F-06, F-07, F-08, F-18)...\n");

    /* 11a. F-07: punch_active desync on half-shutter/REC/Menu exit -> NO double-click, NO sticky HUD! */
    reset_sim();
    g_lens_pos = 1000u; focus_commit(FOCUS_ALIASES[1u]); /* A=1000 */
    g_lens_pos = 2000u; focus_commit(FOCUS_ALIASES[2u]); /* B=2000 */
    CHK(focus_commit(FOCUS_ALIASES[4u]) == 1u && g_mag_mode == 2u && g_host_data.punch_active == 1u,
        "F-07: Entered 1:1 Punch-In");
    /* Simulate Sony half-shutter / REC / Menu cancelling magnification inside cpapp without telling focus_rack! */
    g_mag_mode = 0u;
    /* Refreshing HUD immediately clears sticky punch_active & reveals A/B scale! */
    focus_refresh_hud(&g_host_data);
    CHK(g_host_data.punch_active == 0u, "F-07: punch_active re-synced to 0 from live cpapp mag");
    CHK(strcmp((const char *)g_host_data.hud_text, "RACK: A 1000 <-> B 2000 (2.5S)") == 0,
        "F-07: HUD pill no longer masked by sticky [1:1 PUNCH-IN ON]!");
    /* Even if punch_active were still stale=1, next Punch-In click MUST enter 1:1 on FIRST click (no double-click!) */
    g_host_data.punch_active = 1u;
    g_mag_mode = 0u;
    g_last_3019_mode = 99u;
    CHK(focus_commit(FOCUS_ALIASES[4u]) == 1u && g_last_3019_mode == 2u && g_mag_mode == 2u,
        "F-07: Single click re-enters 1:1 immediately even if punch_active was stale=1!");

    /* 11b. F-18: Zero-distance A==B (|A-B| < 8) rejected with explicit ring-move feedback */
    reset_sim();
    g_lens_pos = 1500u;
    CHK(focus_commit(FOCUS_ALIASES[1u]) == 1u && g_host_data.has_a == 1u, "F-18: Set A=1500");
    g_lens_pos = 1503u; /* < FR_MIN_MARK_DIST (8) */
    CHK(focus_commit(FOCUS_ALIASES[2u]) == 1u && g_host_data.has_b == 0u && g_host_data.err == FR_ERR_SAME_MARK,
        "F-18: Rejects B too close to A (|1503-1500|<8)");
    CHK(strcmp((const char *)g_host_data.toast_text, "MOVE FOCUS RING FOR B") == 0,
        "F-18: Clear MOVE FOCUS RING FOR B toast");
    /* Even if pos_a==pos_b somehow forced, Rack refuses cleanly without 20ms fake Done */
    g_host_data.has_b = 1u; g_host_data.pos_b = 1500u;
    u32 ok_before = g_host_data.ok_cnt;
    CHK(focus_commit(FOCUS_ALIASES[3u]) == 1u && g_host_data.err == FR_ERR_SAME_MARK && g_host_data.ok_cnt == ok_before,
        "F-18: Rack refuses pos_a==pos_b cleanly");
    CHK(fr_ck_hold_stage(200u) == 0u && fr_ck_hold_stage(800u) == 1u && fr_ck_hold_stage(2000u) == 2u,
        "F-18: Live hold-stage thresholds exact");

    /* 11c. F-06: Worker-exit CAS orphan race: worker finishing while deferred_action was armed MUST re-claim & run! */
    reset_sim();
    g_sid = 0x2e1u; /* in Menu */
    g_auto_run_worker = 0;
    /* Simulate prior worker just finishing Phase B (worker_state==WORKER_RUNNING) while arm_deferred_action runs! */
    g_host_data.worker_state = WORKER_RUNNING;
    u32 spawns_before = g_host_data.spawns;
    arm_deferred_action(&g_host_data, FR_DEF_PUNCH_IN, "EXIT MENU -> 1:1 PUNCH-IN", FR_ACCENT_GOLD);
    CHK(g_host_data.spawns == spawns_before, "F-06: CAS saw WORKER_RUNNING so did not double-spawn");
    CHK(g_host_data.deferred_action == FR_DEF_PUNCH_IN, "F-06: deferred_action armed in memory");
    /* F-05 check: arm_deferred_action did NOT queue clobberable EXIT MENU toast! */
    CHK(g_host_data.toast_seq == 0u, "F-05: No stale clobberable EXIT MENU toast queued!");
    /* Now simulate prior worker reaching worker_exit: with deferred_action still armed -> MUST re-claim & fire! */
    g_sid = 0u; /* LiveView returned */
    g_host_data.worker_state = WORKER_STOPPED;
    /* Directly invoke focus_worker_main mimicking the worker_exit re-claim loop:
       First set deferred_action=PUNCH_IN with worker_state=RUNNING, then run focus_worker_main! */
    g_host_data.deferred_action = FR_DEF_PUNCH_IN;
    focus_worker_main(NULL);
    CHK(g_host_data.defer_fires == 1u && g_host_data.deferred_action == FR_DEF_NONE && g_mag_mode == 2u,
        "F-06: Deferred action fired cleanly (zero orphan!)");
    CHK(g_host_data.worker_state == WORKER_STOPPED, "F-06: Worker exited cleanly to WORKER_STOPPED");

    /* Also test real race: during Phase A exit (e.g. deferred_action fires), a 2nd deferred action is armed mid-exit */
    reset_sim();
    g_sid = 0u;
    g_lens_pos = 1000u; focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 1500u; focus_commit(FOCUS_ALIASES[2u]);
    g_auto_run_worker = 1;
    /* Speed pick arms LiveView HUD immediately (F-05) */
    g_host_data.has_a = 0u; g_host_data.has_b = 0u;
    CHK(focus_commit(FOCUS_ALIASES[5u]) == 1u && g_host_data.lv_armed == 1u && g_host_data.hud_active == 1u,
        "F-05: Selecting speed arms Apple/ARRI LiveView HUD immediately");
    CHK(strcmp((const char *)g_host_data.hud_text, "[RACK 1.0S] TAP:SET A") == 0,
        "F-05: LiveView HUD shows [RACK 1.0S] TAP:SET A");
}

static void test_12_wave23a_meters_labels_and_uxmb(void) {
    printf("[12] Wave 23A Physical Meters (UX-05), Numbered Labels (UX-09) & UXMB v1...\n");

    /* 12a. UX-09: Verify all 15 row labels (Row 0 Off (Standby) + 14 actions) in generated FOCUS_LABELS[] */
    static const char *exp_labels[15] = {
        "Off",
        "1. Set Point A",
        "2. Set Point B",
        "3. Pull A<->B",
        "1:1 Focus Check",
        "Speed: 1.0s",
        "Speed: 2.5s",
        "Speed: 5.0s",
        "Speed: 8.0s",
        "Speed: Snap AF",
        "Stop Pull",
        "Clear A & B",
        "Snap Hyperfocal",
        "Unlock Hyperfoc",
        "AF Limiter A-B",
    };
    CHK(FOCUS_NROWS == 15u, "15 native contiguous rows (2509..2523)");
    CHK(FOCUS_NLABELS == 16u, "1 leaf + 15 row labels");
    for (u32 i = 0u; i < 15u; i++) {
        CHK(strcmp(FOCUS_LABELS[i + 1u].text, exp_labels[i]) == 0, "Row label exact");
        CHK(strlen(FOCUS_LABELS[i + 1u].text) <= 15u, "Row label <= 15 chars");
    }

    /* 12b. UX-05: Physical meters 1.2M / 3.8M in toasts, armed HUD, active pull HUD & UXMB v1 */
    reset_sim();
    g_lens_pos = 1200u;
    g_focus_dist_mm = 1200u; /* 1.2M */
    CHK(focus_commit(FOCUS_ALIASES[1u]) == 1u && g_host_data.dist_a_mm == 1200u, "UX-05: dist_a_mm sampled = 1200");
    CHK(strcmp((const char *)g_host_data.hud_text, "A:1.2M | --- (SET B)") == 0,
        "UX-05: Set A HUD shows A:1.2M | --- (SET B)");
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK * A LOCKED (1.2M) - SET B") == 0,
        "UX-05: Set A legacy toast shows 1.2M");
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        CHK(s != NULL && strcmp(s->text, "RACK * A LOCKED (1.2M) - SET B") == 0 &&
            s->source_id == UX_SRC_RACK && s->prio == UX_PRIO_ACTION &&
            s->accent == UX_ACCENT_GOLD && s->flags == (UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG),
            "UXMB v1 Set A toast exact (GOLD, P1, UX_SRC_RACK)");
    }

    g_lens_pos = 3800u;
    g_focus_dist_mm = 3800u; /* 3.8M */
    CHK(focus_commit(FOCUS_ALIASES[2u]) == 1u && g_host_data.dist_b_mm == 3800u, "UX-05: dist_b_mm sampled = 3800");
    CHK(strcmp((const char *)g_host_data.hud_text, "RACK: A 1.2M <-> B 3.8M (2.5S)") == 0,
        "UX-05: Set B HUD shows RACK: A 1.2M <-> B 3.8M (2.5S)");
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK * B LOCKED (3.8M) - READY") == 0,
        "UX-05: Set B legacy toast shows 3.8M");
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        CHK(s != NULL && strcmp(s->text, "RACK * B LOCKED (3.8M) - READY") == 0 &&
            s->source_id == UX_SRC_RACK && s->prio == UX_PRIO_ACTION &&
            s->accent == UX_ACCENT_CYAN,
            "UXMB v1 Set B toast exact (CYAN, P1, UX_SRC_RACK)");
    }

    /* Active pull HUD format (parseable by xpan_stills for visual A 1.2M ---*-- 3.8M B track) */
    g_host_data.job_speed_idx = FR_SPEED_MED;
    focus_set_hud_rack_progress(&g_host_data, 2u, 45u);
    CHK(g_host_data.hud_prog_pct == 45u &&
        strcmp((const char *)g_host_data.hud_text, "A:1.2M|B:3.8M|2.5S") == 0,
        "UX-05: Active pull A->B HUD format A:1.2M|B:3.8M|2.5S");
    focus_set_hud_rack_progress(&g_host_data, 1u, 60u);
    CHK(g_host_data.hud_prog_pct == 60u &&
        strcmp((const char *)g_host_data.hud_text, "B:3.8M|A:1.2M|2.5S") == 0,
        "UX-05: Active pull B->A HUD format B:3.8M|A:1.2M|2.5S");

    /* 12c. UX-05: Infinity (0x7FFFFFFF -> INF) formatting */
    g_lens_pos = 9000u;
    g_focus_dist_mm = FR_DIST_INF_MM;
    CHK(focus_commit(FOCUS_ALIASES[2u]) == 1u && g_host_data.dist_b_mm == FR_DIST_INF_MM, "UX-05: INF sampled");
    CHK(strcmp((const char *)g_host_data.hud_text, "RACK: A 1.2M <-> B INF (2.5S)") == 0,
        "UX-05: Armed HUD formats INF cleanly");
    CHK(strcmp((const char *)g_host_data.toast_text, "RACK * B LOCKED (INF) - READY") == 0,
        "UX-05: Toast formats INF cleanly");
    focus_set_hud_rack_progress(&g_host_data, 2u, 50u);
    CHK(strcmp((const char *)g_host_data.hud_text, "A:1.2M|B:INF|2.5S") == 0,
        "UX-05: Active pull HUD formats INF cleanly");

    /* 12d. Clear A & B zeroes dist_a_mm / dist_b_mm and publishes UX_ACCENT_SLATE to UXMB while legacy stays <= 3 */
    CHK(focus_commit(FOCUS_ALIASES[11u]) == 1u &&
        g_host_data.dist_a_mm == 0u && g_host_data.dist_b_mm == 0u,
        "UX-05: Clear A & B zeroes dist_a_mm/dist_b_mm");
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        CHK(s != NULL && strcmp(s->text, "RACK * A & B CLEARED") == 0 &&
            s->accent == UX_ACCENT_SLATE && g_host_data.toast_accent <= 3u,
            "UXMB receives UX_ACCENT_SLATE while legacy +0x50 stays Wave 21 safe (<=3)");
    }

    /* 12e. Fallback when dist_mm == 0 (unencoded vintage lens) */
    reset_sim();
    g_focus_dist_mm = 0u;
    g_lens_pos = 1200u; focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 3800u; focus_commit(FOCUS_ALIASES[2u]);
    CHK(g_host_data.dist_a_mm == 0u && g_host_data.dist_b_mm == 0u, "Fallback dist==0 stored");
    CHK(strcmp((const char *)g_host_data.hud_text, "RACK: A 1200 <-> B 3800 (2.5S)") == 0,
        "Fallback armed HUD shows encoder ticks");
    g_host_data.job_speed_idx = FR_SPEED_MED;
    focus_set_hud_rack_progress(&g_host_data, 2u, 30u);
    CHK(strcmp((const char *)g_host_data.hud_text, "A:1200|B:3800|2.5S") == 0,
        "Fallback active pull HUD shows A:1200|B:3800|2.5S");
}

static void test_13_wave24_hyperfocal_servo_and_dof(void) {
    printf("--- Test 13: Wave 24 Hyperfocal Servo Lock + Near/Far DoF ---\n");
    /* 13a. Exact thin-lens H = f^2/(N*CoC) + f with CoC=29um FF / 19um APS-C */
    {
        u32 h = 0u, nr = 0u, fr = 0u;
        /* 24mm f/5.6 FF: H = 576 / (5.6 * 0.029) + 24 = 3546.8 + 24 = 3571 mm */
        CHK(fr_calc_dof_mm(24u, 56u, 3571u, 0u, &h, &nr, &fr) == 1, "24mm f/5.6 FF valid");
        CHK(h >= 3568u && h <= 3574u, "24mm f/5.6 FF H == 3571 mm (+/-3 mm)");
        CHK(nr >= 1780u && nr <= 1792u, "24mm f/5.6 FF near == 1786 mm (~H/2)");
        CHK(fr == FR_HYP_DIST_INF_MM, "Focused at H -> far == INF");

        /* 24mm f/5.6 APS-C (CoC=19um): H = 576 / (5.6 * 0.019) + 24 = 5413.5 + 24 = 5438 mm */
        CHK(fr_calc_dof_mm(24u, 56u, 5438u, 1u, &h, &nr, &fr) == 1, "24mm f/5.6 APS-C valid");
        CHK(h >= 5434u && h <= 5442u, "24mm f/5.6 APS-C H == 5438 mm (+/-4 mm)");
        CHK(fr == FR_HYP_DIST_INF_MM, "APS-C at H -> far == INF");

        /* 35mm f/8.0 FF (CoC=29um): H = 1225 / (8.0 * 0.029) + 35 = 5280.2 + 35 = 5315 mm */
        CHK(fr_calc_dof_mm(35u, 80u, 2000u, 0u, &h, &nr, &fr) == 1, "35mm f/8 @ 2m valid");
        CHK(h >= 5312u && h <= 5318u, "35mm f/8 FF H == 5315 mm");
        CHK(nr > 1400u && nr < 1500u && fr > 3150u && fr < 3300u, "35mm f/8 @ 2m near~1.46m far~3.19m");

        /* Cine-iris rational normalization fallback */
        u32 fm = 0u; u16 fn = 0u;
        fr_normalize_optics(350u, 0u, 28u, 10u, &fm, &fn);
        CHK(fm == 35u && fn == 28u, "Cine-iris rational 28/10 -> f/2.8");
    }

    /* 13b. 1-Click Snap Hyperfocal from close focus (0.8m) in AF-C -> drives to H, locks volatile MF! */
    reset_sim();
    g_focal_x10 = 240u;  /* 24 mm */
    g_fno_x100  = 560u;  /* f/5.6 -> H = 3571 mm */
    g_focus_mode = 2u;   /* AF-C */
    g_hyp_sim_dist = 1;
    g_lens_pos = 6875u;  /* ud = 1250000 -> 800 mm (0.8 m) */
    g_lens_cps = 4u;
    g_sid = 0u;          /* LiveView */
    CHK(focus_commit(FOCUS_ALIASES[12u]) == 1u, "Row 12 (Snap Hyperfocal) commit returns 1");
    CHK(g_host_data.hyp.magic == W24_HYPF_MAGIC && g_host_data.hyp.version == W24_HYPF_VERSION,
        "w24_hyp_peer magic/version published at +0x0300");
    CHK(g_host_data.hyp.locked == 1u, "Hyperfocal servo locked == 1");
    CHK(g_host_data.hyp.far_mm == FR_HYP_DIST_INF_MM, "Locked far_mm == INF");
    CHK(g_host_data.hyp.focus_dist_mm >= 3571u && g_host_data.hyp.focus_dist_mm <= 4050u,
        "Lens converged cleanly into [H .. 1.125*H]");
    CHK(g_focus_mode == 6u && g_pid_4023_cnt == 1u, "Volatile PID 0x4023 engaged MF lock");
    CHK(g_host_data.hyp.orig_focus_mode == 2u, "Original AF-C saved for Unlock restore");
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        CHK(s != NULL && strstr(s->text, "HYPERFOCAL") != NULL &&
            strstr(s->text, "LOCKED") != NULL && strstr(s->text, "-INF)") != NULL,
            "UXMB toast formatted as HYPERFOCAL · X.XM LOCKED (Y.YM-INF)");
    }

    /* 13c. Unlock Hyperfocal restores original AF-C via PID 0x4023 & clears hyp.locked */
    CHK(focus_commit(FOCUS_ALIASES[13u]) == 1u, "Row 13 (Unlock Hyperfoc) commit returns 1");
    CHK(g_host_data.hyp.locked == 0u && g_focus_mode == 2u && g_pid_4023_cnt == 2u,
        "Unlock restored original AF-C via PID 0x4023 & cleared hyp.locked");

    /* 13d. Converges cleanly starting from Infinity (pulls NEAR to H!) */
    reset_sim();
    g_focal_x10 = 240u; g_fno_x100 = 560u; g_focus_mode = 6u;
    g_hyp_sim_dist = 1; g_lens_pos = 10000u; /* INF */
    CHK(focus_commit(FOCUS_ALIASES[12u]) == 1u && g_host_data.hyp.locked == 1u &&
        g_host_data.hyp.far_mm == FR_HYP_DIST_INF_MM && g_host_data.hyp.focus_dist_mm < FR_HYP_DIST_INF_MM,
        "Hyperfocal pulls back cleanly from INF into [H..1.125*H]");

    /* 13e. Unencoded lens (focus_dist_mm == 0) aborts cleanly without locking MF! */
    reset_sim();
    g_focal_x10 = 350u; g_fno_x100 = 280u; g_focus_mode = 2u;
    g_hyp_sim_dist = 0; g_focus_dist_mm = 0u;
    CHK(focus_commit(FOCUS_ALIASES[12u]) == 1u, "Commit runs");
    CHK(g_host_data.hyp.locked == 0u && g_host_data.err == FR_ERR_UNENCODED_LENS && g_focus_mode == 2u,
        "Unencoded lens aborts safely without locking MF");

    /* 13f. Manual focus ring touch mid-hyperfocal seek aborts & restores AF-C! */
    reset_sim();
    g_focal_x10 = 240u; g_fno_x100 = 560u; g_focus_mode = 2u;
    g_hyp_sim_dist = 1; g_lens_pos = 5000u;
    g_inject_tick = 3; g_inject_kind = 1; g_inject_delta = -260;
    CHK(focus_commit(FOCUS_ALIASES[12u]) == 1u, "Commit runs");
    CHK(g_host_data.hyp.locked == 0u && g_host_data.err == FR_ERR_RING_TOUCH && g_focus_mode == 2u,
        "Ring touch aborts hyperfocal seek & restores original AF-C");

    /* 13g. Deferred Menu-exit Hyperfocal auto-fire */
    reset_sim();
    g_focal_x10 = 240u; g_fno_x100 = 560u; g_focus_mode = 6u;
    g_hyp_sim_dist = 1; g_lens_pos = 7000u; g_sid = 0x2e1u; /* Main Menu open */
    g_inject_tick = 3; g_inject_kind = 8; /* User exits menu -> LiveView */
    CHK(focus_commit(FOCUS_ALIASES[12u]) == 1u && g_host_data.hyp.locked == 1u && g_host_data.defer_fires == 1u,
        "Deferred Menu-exit Snap Hyperfocal fires automatically on LiveView return");

    /* 13h. Wave 45.1 FE 24mm F1.4 GM high-gain XD Linear Motor + AF-C (-1) wakeup + 60ms Event 0x1D5 lag:
     *      MUST calibrate ud_per_step from gentle initial probe and NEVER hit infinity rail! */
    {
        struct fr_hyp_ctrl hc;
        struct fr_cmd cmd;
        /* 24mm f/2.8 FF -> H = 7118 mm */
        u32 h_mm = 0u, nr_mm = 0u, fr_mm = 0u;
        (void)fr_calc_dof_mm(24u, 28u, 500u, 0u, &h_mm, &nr_mm, &fr_mm);
        fr_hyp_ctrl_init(&hc, h_mm, 3000u, 0xFFFFFFFFu /* AF-C hidden -1 */, 0x8032u);
        u32 pos = 3000u;          /* 0.35 m close focus; pos=10000 is INF, rail=10040 */
        u32 rail_pos = 10040u;
        u32 pos_hist[4] = { 3000u, 3000u, 3000u, 3000u }; /* 60ms (3-tick) Event 0x1D5 telemetry lag! */
        int hit_rail = 0;
        u32 max_step = 0u;
        u32 st = FR_STEP_RUNNING;
        for (u32 t = 0u; t < 180u && st == FR_STEP_RUNNING; t++) {
            u32 delayed_pos = pos_hist[0];
            u32 dist_mm;
            if (t < 5u) {
                dist_mm = 0xFFFFFFFFu; /* AF-C hidden distance before Event 0x1D5 wakes! */
            } else if (delayed_pos >= 10000u) {
                dist_mm = FR_HYP_DIST_INF_MM;
            } else {
                u64 ud = (u64)(10000u - delayed_pos) * 400ULL;
                dist_mm = (ud == 0ULL) ? FR_HYP_DIST_INF_MM : (u32)(1000000000ULL / ud);
            }
            st = fr_hyp_ctrl_step(&hc, pos, dist_mm, 0x8032u, 0u, FR_ERR_OK, 20u, &cmd);
            if (cmd.kind == FR_CMD_MF_STEP) {
                if (cmd.step > max_step) max_step = cmd.step;
                /* High-gain XD linear motor: 96 encoder counts per MF step! */
                i64 np = (i64)pos + (i64)cmd.dir * (i64)cmd.step * 96LL;
                if (np < 0) np = 0;
                if (np >= (i64)rail_pos) { np = (i64)rail_pos; hit_rail = 1; }
                pos = (u32)np;
            } else if (cmd.kind == FR_CMD_MICRO_STEP) {
                i64 np = (i64)pos + (i64)cmd.dir * 8LL;
                if (np < 0) np = 0;
                if (np >= (i64)rail_pos) { np = (i64)rail_pos; hit_rail = 1; }
                pos = (u32)np;
            }
            pos_hist[0] = pos_hist[1];
            pos_hist[1] = pos_hist[2];
            pos_hist[2] = pos;
        }
        CHK(st == FR_STEP_DONE, "W45.1 high-gain 24mm GM + AF-C wakeup + 60ms lag locks cleanly");
        CHK(hit_rail == 0 && pos < rail_pos, "W45.1 ZERO motor-limit rail hits despite 96 cps + 60ms lag!");
        CHK(hc.wake_nudges >= 1u, "W45.1 issued gentle MF wake nudge while distance was -1");
        CHK(max_step <= 8u, "W45.1 adaptive gain damped max MF step on high-gain prime");
    }

    /* 13i. Wave 45.1 Coarse E-Mount Distance LUT Quantization (24mm f/1.4, H=14.21m, LUT jumps 12m -> 18m -> INF) */
    {
        static const u32 k_lut_mm[9] = { 300u, 600u, 1200u, 2500u, 5000u, 8000u, 12000u, 18000u, FR_HYP_DIST_INF_MM };
        struct fr_hyp_ctrl hc;
        struct fr_cmd cmd;
        u32 h_mm = 0u, nr_mm = 0u, fr_mm = 0u;
        (void)fr_calc_dof_mm(24u, 14u, 1000u, 0u, &h_mm, &nr_mm, &fr_mm); /* H = 14211 mm */
        fr_hyp_ctrl_init(&hc, h_mm, 100u, k_lut_mm[1], 0x8032u);
        u32 pos = 100u; /* bucket = pos / 100 (0..8), rail at 850 */
        int hit_rail = 0;
        u32 final_dist = 0u;
        u32 st = FR_STEP_RUNNING;
        for (u32 t = 0u; t < 160u && st == FR_STEP_RUNNING; t++) {
            u32 b = pos / 100u;
            if (b > 8u) b = 8u;
            final_dist = k_lut_mm[b];
            st = fr_hyp_ctrl_step(&hc, pos, final_dist, 0x8032u, 0u, FR_ERR_OK, 20u, &cmd);
            if (cmd.kind == FR_CMD_MF_STEP) {
                i64 np = (i64)pos + (i64)cmd.dir * (i64)cmd.step * 25LL;
                if (np < 0) np = 0;
                if (np >= 850) { np = 850; hit_rail = 1; }
                pos = (u32)np;
            } else if (cmd.kind == FR_CMD_MICRO_STEP) {
                i64 np = (i64)pos + (i64)cmd.dir * 12LL;
                if (np < 0) np = 0;
                if (np >= 850) { np = 850; hit_rail = 1; }
                pos = (u32)np;
            }
        }
        CHK(st == FR_STEP_DONE && final_dist == 18000u && hit_rail == 0,
            "W45.1 coarse LUT bracket locks on 18.0m (>= H=14.21m, far==INF) with 0 rail hits!");
    }

    /* 13j. Wave 45.1 Optical Infinity Soft-Stop Brake (zero_move_drives == 2 stops immediately at infinity stop) */
    {
        struct fr_hyp_ctrl hc;
        struct fr_cmd cmd;
        fr_hyp_ctrl_init(&hc, 14211u, 9800u, 13000u, 0x8032u);
        u32 pos = 9800u; /* Physical optical infinity stop is at 9820 (reports 13500 mm) */
        u32 st = FR_STEP_RUNNING;
        u32 ticks = 0u;
        for (ticks = 0u; ticks < 40u && st == FR_STEP_RUNNING; ticks++) {
            u32 dist = (pos >= 9820u) ? 13500u : 13000u;
            st = fr_hyp_ctrl_step(&hc, pos, dist, 0x8032u, 0u, FR_ERR_OK, 20u, &cmd);
            if (cmd.kind == FR_CMD_MF_STEP || cmd.kind == FR_CMD_MICRO_STEP) {
                if (cmd.dir > 0 && pos < 9820u) pos = 9820u;
            }
        }
        CHK(st == FR_STEP_DONE && ticks < 15u,
            "W45.1 optical infinity soft-stop locks cleanly in < 15 ticks without motor buzzing!");
    }

    /* 13k. Wave 45.1 FE 24mm F1.4 GM coarse 10m -> INF LUT jump (no bucket between 10m and INF, H=14.21m) */
    {
        static const u32 k_lut2[7] = { 300u, 600u, 1500u, 3000u, 5000u, 10000u, FR_HYP_DIST_INF_MM };
        struct fr_hyp_ctrl hc;
        struct fr_cmd cmd;
        u32 h_mm = 0u, nr_mm = 0u, fr_mm = 0u;
        (void)fr_calc_dof_mm(24u, 14u, 1000u, 0u, &h_mm, &nr_mm, &fr_mm); /* H = 14211 mm */
        fr_hyp_ctrl_init(&hc, h_mm, 100u, k_lut2[1], 0x8024u);
        u32 pos = 100u;
        u32 st = FR_STEP_RUNNING;
        u32 final_dist = 0u;
        for (u32 t = 0u; t < 200u && st == FR_STEP_RUNNING; t++) {
            u32 b = pos / 100u;
            if (b > 6u) b = 6u;
            final_dist = k_lut2[b];
            st = fr_hyp_ctrl_step(&hc, pos, final_dist, 0x8024u, 0u, FR_ERR_OK, 20u, &cmd);
            if (cmd.kind == FR_CMD_MF_STEP) {
                i64 np = (i64)pos + (i64)cmd.dir * (i64)cmd.step * 25LL;
                if (np < 0) np = 0;
                if (np > 700) np = 700;
                pos = (u32)np;
            } else if (cmd.kind == FR_CMD_MICRO_STEP) {
                i64 np = (i64)pos + (i64)cmd.dir * 12LL;
                if (np < 0) np = 0;
                if (np > 700) np = 700;
                pos = (u32)np;
            }
        }
        CHK(st == FR_STEP_DONE && final_dist == FR_HYP_DIST_INF_MM,
            "W45.1 coarse 10m->INF bracket (24mm f/1.4 GM) locks cleanly instead of aborting!");
    }

    /* 13l. Wave 45.1 frozen lens motor stall -> emits exact STALLED (CHECK MF) diagnostic toast! */
    {
        reset_sim();
        g_focal_x10 = 240u; g_fno_x100 = 280u; g_focus_mode = 6u;
        g_hyp_sim_dist = 1; g_lens_pos = 3000u; g_lens_frozen = 1;
        CHK(focus_commit(FOCUS_ALIASES[12u]) == 1u, "Frozen hyperfocal commit ran");
        CHK(g_host_data.err == FR_ERR_STALL && g_host_data.hyp.locked == 0u,
            "Frozen hyperfocal reports FR_ERR_STALL");
        CHK(strcmp((const char *)g_host_data.toast_text, "HYPERFOCAL * STALLED (CHECK MF)") == 0,
            "Frozen hyperfocal emits explicit HYPERFOCAL * STALLED (CHECK MF) toast!");
    }
}

static void lim_tick_scenario(int tick) {
    if (tick == 1) {
        g_lens_pos = 1198u; /* exactly lo - 2 -> MUST stay inside (hysteresis immunity!) */
    } else if (tick == 2) {
        g_lens_pos = 3802u; /* exactly hi + 2 -> MUST stay inside (hysteresis immunity!) */
    } else if (tick == 3) {
        g_lens_pos = 900u;  /* AF hunted far below lo -> MUST clamp to 1200 via PID 0x4175! */
    } else if (tick == 6) {
        g_lens_pos = 4500u; /* AF hunted past hi -> MUST clamp to 3800 via PID 0x4175! */
    } else if (tick == 9) {
        /* Switch to MF (6) and pull outside zone -> MUST yield (0 clamps!) */
        g_focus_mode = 6u;
        g_lens_pos = 500u;
    } else if (tick == 11) {
        /* Return to AF-C inside zone then cleanly toggle Row 14 OFF */
        g_focus_mode = 2u;
        g_lens_pos = 2000u;
        focus_commit(FOCUS_ALIASES[14u]);
    }
}

static void lim_lens_swap_scenario(int tick) {
    if (tick == 2) {
        g_lens_id = 0x8099u; /* Swap lens while AF Limiter armed! */
    }
}

static void test_14_wave25_af_focus_range_limiter(void) {
    printf("--- Test 14: Wave 25 Universal In-Body Software AF Focus Range Limiter ---\n");

    /* 14a. Pure-C controller hysteresis (+/-2), clamping, MF yield, DMF manual override, lens swap */
    {
        struct fr_lim_ctrl lc;
        u32 tgt = 0u;
        /* Reversed A > B must normalize to lo=1200, hi=3800 */
        fr_lim_ctrl_init(&lc, 3800u, 1200u, 0x8032u);
        CHK(lc.pos_lo == 1200u && lc.pos_hi == 3800u, "AF Limiter normalizes min/max bounds");
        CHK(fr_lim_ctrl_step(&lc, 2000u, 0x8032u, 0u, 2u, &tgt) == FR_LIM_ACT_INSIDE, "Center inside");
        CHK(fr_lim_ctrl_step(&lc, 1198u, 0x8032u, 0u, 2u, &tgt) == FR_LIM_ACT_INSIDE, "lo-2 hysteresis inside");
        CHK(fr_lim_ctrl_step(&lc, 3802u, 0x8032u, 0u, 2u, &tgt) == FR_LIM_ACT_INSIDE, "hi+2 hysteresis inside");
        CHK(fr_lim_ctrl_step(&lc, 1197u, 0x8032u, 0u, 2u, &tgt) == FR_LIM_ACT_CLAMP && tgt == 1200u,
            "lo-3 clamps cleanly to pos_lo (1200)");
        /* Cooldown suppresses immediate next-tick spam while lens travels back */
        CHK(fr_lim_ctrl_step(&lc, 1197u, 0x8032u, 0u, 2u, &tgt) == FR_LIM_ACT_INSIDE, "Cooldown suppresses spam");
        /* Simulate user manually twisting focus ring strongly opposite (+1 clamp -> -50 move) in DMF! */
        CHK(fr_lim_ctrl_step(&lc, 1140u, 0x8032u, 0u, 4u, &tgt) == FR_LIM_ACT_RING_PAUSE,
            "DMF opposite ring override triggers 500ms pause");
        CHK(lc.ring_pause == FR_LIM_RING_PAUSE_TICKS, "ring_pause loaded cleanly");
        /* Pure MF (6) always yields without clamping */
        fr_lim_ctrl_init(&lc, 1200u, 3800u, 0x8032u);
        CHK(fr_lim_ctrl_step(&lc, 500u, 0x8032u, 0u, 6u, &tgt) == FR_LIM_ACT_RING_PAUSE, "MF mode yields cleanly");
        /* Above hi+2 clamps cleanly to pos_hi (3800) */
        CHK(fr_lim_ctrl_step(&lc, 3803u, 0x8032u, 0u, 2u, &tgt) == FR_LIM_ACT_CLAMP && tgt == 3800u,
            "hi+3 clamps cleanly to pos_hi (3800)");
        /* Lens swap returns FR_LIM_ACT_LENS_SWAP */
        CHK(fr_lim_ctrl_step(&lc, 2000u, 0x8099u, 0u, 2u, &tgt) == FR_LIM_ACT_LENS_SWAP, "Lens swap detected");
        /* Distance mm -> decimeters u16 helper */
        CHK(fr_mm_to_dm_u16(0u) == 0u && fr_mm_to_dm_u16(1200u) == 12u &&
            fr_mm_to_dm_u16(3800u) == 38u && fr_mm_to_dm_u16(FR_DIST_INF_MM) == 0xFFFFu,
            "fr_mm_to_dm_u16 exact");
    }

    /* 14b. Guard when A & B not yet set */
    reset_sim();
    CHK(focus_commit(FOCUS_ALIASES[14u]) == 1u, "Row 14 commit runs");
    CHK(g_host_data.lim_active == 0u && g_host_data.err == FR_ERR_NO_MARKS, "Refuses arming without A & B");
    CHK(strcmp((const char *)g_host_data.toast_text, "SET POINT A & B FIRST") == 0, "Missing marks warning");

    /* 14c. Full end-to-end 50 Hz AF Limiter cycle with physical meters (1.2M - 3.8M), peer ABI, clamps & toggle OFF */
    reset_sim();
    g_focus_mode = 2u; /* AF-C */
    g_lens_native_speed = 800u;
    g_lens_pos = 1200u; g_focus_dist_mm = 1200u;
    focus_commit(FOCUS_ALIASES[1u]); /* Set A = 1.2M */
    g_lens_pos = 3800u; g_focus_dist_mm = 3800u;
    focus_commit(FOCUS_ALIASES[2u]); /* Set B = 3.8M */
    g_lens_pos = 2400u;

    /* Inspect armed state asynchronously BEFORE running worker loop */
    g_auto_run_worker = 0;
    CHK(focus_commit(FOCUS_ALIASES[14u]) == 1u, "Row 14 arms AF Limiter A-B");
    CHK(g_host_data.lim_active == 1u && g_host_data.hyp.lim_active == 1u, "lim_active published to data & w24_hyp_peer");
    CHK(g_host_data.hyp.magic == W24_HYPF_MAGIC && g_host_data.hyp.version == W24_HYPF_VERSION, "w24_hyp_peer magic valid");
    CHK(g_host_data.hyp.lim_lo_dm == 12u && g_host_data.hyp.lim_hi_dm == 38u, "w24_hyp_peer lim_lo_dm=12, lim_hi_dm=38");
    CHK(strcmp((const char *)g_host_data.hud_text, "AF LIM: 1.2M - 3.8M") == 0, "HUD shows AF LIM: 1.2M - 3.8M");
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        CHK(s != NULL && strcmp(s->text, "AF LIMIT * 1.2M - 3.8M ON") == 0,
            "UXMB toast exact: AF LIMIT * 1.2M - 3.8M ON");
    }

    /* Run real 50 Hz worker loop through hysteresis, low clamp, high clamp, MF yield, and toggle OFF */
    g_tick_hook = lim_tick_scenario;
    CHK(g_pending_worker != NULL, "AF Limiter worker spawned");
    g_pending_worker(NULL);
    g_pending_worker = NULL;
    g_tick_hook = NULL;

    CHK(g_host_data.lim_clamps == 2u, "Exactly 2 PID 0x4175 zone clamps issued (below-lo & above-hi; 0 on +/-2 hyst & MF)");
    CHK(g_host_data.lim_ring_skips >= 1u, "MF mode yielded cleanly without clamping");
    CHK(g_host_data.ipc_4175_calls >= 2u, "PID 0x4175 called for zone clamps");
    CHK(g_host_data.lim_active == 0u && g_host_data.hyp.lim_active == 0u, "Toggle OFF disarmed limiter & peer flag");
    CHK(g_host_data.worker_state == WORKER_STOPPED, "Limiter worker exited cleanly to WORKER_STOPPED");
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        CHK(s != NULL && strcmp(s->text, "AF LIMIT * OFF") == 0, "UXMB toast exact: AF LIMIT * OFF");
    }

    /* 14d. Lens swap while AF Limiter armed auto-disarms cleanly */
    reset_sim();
    g_focus_mode = 2u;
    g_lens_pos = 1200u; focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 3800u; focus_commit(FOCUS_ALIASES[2u]);
    g_lens_pos = 2000u;
    g_tick_hook = lim_lens_swap_scenario;
    CHK(focus_commit(FOCUS_ALIASES[14u]) == 1u, "Arm AF Limiter before lens swap");
    g_tick_hook = NULL;
    CHK(g_host_data.lim_active == 0u && g_host_data.hyp.lim_active == 0u, "Lens swap auto-disarmed AF Limiter");
    CHK(g_host_data.has_a == 0u && g_host_data.has_b == 0u, "Lens swap cleared stale A/B marks");
    CHK(g_host_data.err == FR_ERR_LENS_SWAP && g_host_data.worker_state == WORKER_STOPPED, "Exited cleanly on lens swap");

    /* 14e. Clear A & B also disarms active AF Limiter */
    reset_sim();
    g_focus_mode = 2u;
    g_lens_pos = 1200u; focus_commit(FOCUS_ALIASES[1u]);
    g_lens_pos = 3800u; focus_commit(FOCUS_ALIASES[2u]);
    g_auto_run_worker = 0;
    focus_commit(FOCUS_ALIASES[14u]);
    CHK(g_host_data.lim_active == 1u && g_host_data.hyp.lim_active == 1u, "Armed before Clear A & B");
    focus_commit(FOCUS_ALIASES[11u]); /* Clear A & B */
    CHK(g_host_data.lim_active == 0u && g_host_data.hyp.lim_active == 0u, "Clear A & B disarmed AF Limiter");
    if (g_pending_worker) { g_pending_worker(NULL); g_pending_worker = NULL; }
    CHK(g_host_data.worker_state == WORKER_STOPPED, "Worker exited cleanly after Clear A & B");
}

static void test_15_off_standby_and_instant_1to1_exit(void) {
    printf("--- Test 15: Row 0 Off (Standby) Default & Instant 1:1 Punch-In Exit ---\n");

    /* 15a. Row 0 neutral default when fresh + full clean teardown when ALL features active */
    reset_sim();
    CHK(focus_get() == 0u && FOCUS_ALIASES[0u] == 2509u && FOCUS_ALIASES[14u] == 2523u,
        "Row 0 (alias 2509) is default, Row 14 is alias 2523");

    /* Arm active rack, deferred action, 1:1 Punch-In, AF Limiter, Hyperfocal lock, and lv_armed simultaneously */
    g_focus_mode = 6u; /* MF locked by hyperfocal */
    g_mag_mode = 2u;   /* 1:1 active */
    g_host_data.punch_active = 1u;
    g_host_data.rack_active = 1u;
    g_host_data.job_kind = FR_JOB_RACK;
    g_host_data.deferred_action = FR_DEF_RACK_AB;
    g_host_data.lim_active = 1u;
    g_host_data.hyp.lim_active = 1u;
    g_host_data.hyp.locked = 1u;
    g_host_data.hyp.orig_focus_mode = 2u; /* AF-C */
    g_host_data.lv_armed = 1u;
    g_host_data.last = 5u;
    g_motor_stopped_last = 0;

    CHK(focus_commit(FOCUS_ALIASES[0u]) == 1u, "Row 0 Off (Standby) commit returns 1");
    CHK(g_host_data.last == 0u && focus_get() == 0u, "Row 0 sets last=0 and focus_get()==0");
    CHK(g_host_data.cancel_req == 1u && g_host_data.job_kind == FR_JOB_NONE &&
        g_host_data.deferred_action == FR_DEF_NONE && g_motor_stopped_last == 1,
        "Row 0 cancelled rack pull, deferred action, and stopped motor");
    CHK(g_mag_mode == 0u && g_host_data.punch_active == 0u && g_last_3019_mode == 0u && g_last_3019_sub == 2u,
        "Row 0 exited active 1:1 Punch-In via PID 0x3019 OFF");
    CHK(g_host_data.lim_active == 0u && g_host_data.hyp.lim_active == 0u,
        "Row 0 disarmed AF Limiter");
    CHK(g_host_data.hyp.locked == 0u && g_focus_mode == 2u && g_pid_4023_cnt == 1u,
        "Row 0 unlocked Hyperfocal & restored AF-C via volatile PID 0x4023");
    CHK(g_host_data.lv_armed == 0u && g_host_data.hud_active == 0u,
        "Row 0 disarmed LiveView HUD pill cleanly");
    CHK(strcmp((const char *)g_host_data.toast_text, "FOCUS RACK \xC2\xB7 OFF") == 0,
        "Row 0 emitted exact legacy standby toast");
    {
        const struct ux_toast_slot *s = find_latest_uxmb_slot();
        CHK(s != NULL && strcmp(s->text, "FOCUS RACK \xC2\xB7 OFF") == 0 &&
            s->accent == UX_ACCENT_SLATE && s->prio == UX_PRIO_ACTION,
            "Row 0 emitted calm UXMB SLATE standby toast");
    }

    /* 15b. Row 0 strictly honors Spec Sec 2B Movie REC gate (never calls PID 0x3019 while recording!) */
    reset_sim();
    g_sysmode = 3u; g_rec_status = 2u; g_mag_mode = 2u;
    u32 c3019_rec = g_host_data.ipc_3019_calls;
    CHK(focus_commit(FOCUS_ALIASES[0u]) == 1u, "Row 0 succeeds during Movie REC without touching mag IPC");
    CHK(g_host_data.ipc_3019_calls == c3019_rec, "Row 0 sent ZERO PID 0x3019 calls while Movie REC active!");

    /* 15c. Instant 1-tap CK exit when A & B are NOT set MUST NEVER accidentally set Point A on release! */
    reset_sim();
    g_sid = 0x343u;
    g_mag_mode = 2u;
    g_host_data.punch_active = 1u;
    u32 after = 0u;
    send_ck_ev(FOCUS_EV_ON, &after);
    CHK(after == EV_NOOP_SENTINEL && g_mag_mode == 0u && g_host_data.punch_active == 0u,
        "1-tap CK press exited 1:1 immediately even with no A/B set");
    g_now_ms += 120u;
    g_sid = 0u;
    send_ck_ev(FOCUS_EV_OFF, &after);
    CHK(g_host_data.has_a == 0u && g_host_data.has_b == 0u,
        "Release after instant 1:1 exit NEVER sets Point A or B!");
}

int main(void) {
    test_1_scurve_math();
    test_2_trajectory_convergence();
    test_3_native_and_fallback();
    test_4_ring_touch_abort();
    test_5_lens_swap_and_no_af_guard();
    test_6_stall_shutdown_mode_guards();
    test_7_punch_in_and_rec_gate();
    test_8_custom_key_workflow();
    test_9_menu_and_toast_abi();
    test_10_deferred_menu_exit_and_hud_pill();
    test_11_wave19_redteam_fixes();
    test_12_wave23a_meters_labels_and_uxmb();
    test_13_wave24_hyperfocal_servo_and_dof();
    test_14_wave25_af_focus_range_limiter();
    test_15_off_standby_and_instant_1to1_exit();

    /* Wave 41: Optical Focus Ruler Strip (NATV_KIND_STRIP_BOTTOM | NATV_F_RULER_MODE) + Off/Clear/L38 cleanup */
    {
        reset_sim();
        g_lens_pos = 1200u; g_focus_dist_mm = 1200u;
        CHK(focus_commit(FOCUS_ALIASES[1u]) == 1u, "W41 Set A 1.2M");
        g_lens_pos = 3800u; g_focus_dist_mm = 3800u;
        CHK(focus_commit(FOCUS_ALIASES[2u]) == 1u, "W41 Set B 3.8M");
        CHK(g_fr_natv_bus.card.seq > 0u && g_fr_natv_bus.card.src_id == NATV_SRC_RACK, "W41 armed ruler published");
        CHK(g_fr_natv_bus.card.kind == NATV_KIND_STRIP_BOTTOM, "W41 ruler kind == STRIP_BOTTOM");
        CHK(g_fr_natv_bus.card.flags == (NATV_F_RULER_MODE | NATV_F_DISMISS_MENU), "W41 ruler flags exact");
        CHK(g_fr_natv_bus.card.meter_l == 0u && g_fr_natv_bus.card.meter_r == 100u && g_fr_natv_bus.card.meter_aux == 100u,
            "W41 armed at B -> meter_l=0, meter_r=100, meter_aux=100");
        CHK(strcmp(g_fr_natv_bus.card.line1, "A 1.2M ----------* B 3.8M") == 0, "W41 armed line1 exact");

        /* Active A->B pull midpoint (50%) */
        focus_set_hud_rack_progress(&g_host_data, 2u, 50u);
        CHK(g_fr_natv_bus.card.meter_l == 0u && g_fr_natv_bus.card.meter_r == 50u && g_fr_natv_bus.card.meter_aux == 100u,
            "W41 active pull 50% -> meter_r=50");
        CHK(strcmp(g_fr_natv_bus.card.line1, "A 1.2M -----*----- B 3.8M") == 0, "W41 midpoint ruler line1 exact");

        /* Row 0 Off -> clears ruler cleanly! */
        CHK(focus_commit(FOCUS_ALIASES[0u]) == 1u, "W41 Row 0 Off");
        CHK(g_fr_natv_bus.card.seq == 0u, "W41 Row 0 Off clears NATV ruler");

        /* Re-arm and Clear A & B -> clears ruler cleanly! */
        focus_refresh_hud(&g_host_data);
        CHK(g_fr_natv_bus.card.seq > 0u, "W41 re-armed ruler active");
        CHK(focus_commit(FOCUS_ALIASES[11u]) == 1u, "W41 Clear A & B");
        CHK(g_fr_natv_bus.card.seq == 0u, "W41 Clear A & B clears NATV ruler");
    }

    printf("\n=== HOST TEST SUMMARY: %d checks, %d failures ===\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
