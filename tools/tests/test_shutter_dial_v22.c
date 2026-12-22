/*
 * test_shutter_dial_v22.c (Wave 19 Extended — Ver. 2.01 EXACT 3-Stage Async Pipeline Model!)
 *
 * Models REAL Ver. 2.01 appFw.so + cpapp-b.bin 3-Stage Async SHUT_DRIVE pipeline (matching repro_shutter_1_40.py!):
 *   Stage 0: appfw_shut_drive (0x274afa8): if 0x5f NOT in mgr+0x320 -> OVERWRITES *0x285f130 = delta,
 *            sets shut_busy = 1, appends event to async evq (0x7e4e5d0)!
 *   Stage 1: Event thread pops evq -> reads *0x285f130 AT THIS TIME -> replaces mgr+0x320 (0x322e860)!
 *   Stage 2: Mgr worker pops mgr+0x320 -> sends IPC 0x401c to cpapp-b.bin!
 *   Stage 3: cpapp VSYNC reply (0x2dbe988) -> commits ss, UNCONDITIONALLY clears shut_busy = 0 (0x274b3dc),
 *            calls auto_resync_hook() (0x2dbe9d4)!
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shutter_dial_v22.c"

static u64 encode_ss_key(u32 num, u32 den) {
    if (num == 0u || den == 0u || num == 0xffffu) return 0ULL;
    if (num * 3u > den) {
        u64 tenths = ((u64)num * 10ULL) / (u64)den;
        return (tenths << 32) | 10ULL;
    }
    return ((u64)num << 32) | (u64)den;
}

typedef struct {
    u32 num, den, f4, f5;
    u8  ev03, ev05, cine24;
} sony_ss_entry_t;

static const sony_ss_entry_t SONY_4B84510[91] = {
#include "sony_4b84510_table.inc"
};

/* --- Simulated appFw.so + cpapp-b.bin global state --- */
static u32 g_sys       = 3u;
static u32 g_exp       = 16u;
static u32 g_flex_tv   = 1u;
static u32 g_var_shut  = 1u;
static u32 g_mode      = 1u;
static u32 g_ang       = 0x10u;
static u32 g_ss[9]     = { 1u, 50u, 0u, 0u, 1u, 8000u, 1u, 4u, 0u };
static u32 g_exp_step  = 1u;
static u32 g_no_bulb   = 1u;
/* Exact Ver. 2.01 layout: byte +0 is u8 shut_busy (0x8049378), word +4 is 4B pad (0x804937c = pending_exit_ang) */
static _Alignas(8) u8 g_busy_struct[8];
#define g_busy (g_busy_struct[0])
static u8  g_shut_inh  = 0u;
static u32 g_fmt       = 7u;
static u32 g_fmt_bak   = 7u;
static u32 g_fps_slots[7 * 10];
static u32 g_sq_fps    = 2u;

/* EXACT Ver. 2.01 3-Stage Async Pipeline (matching repro_shutter_1_40.py!) */
static int g_async_mode     = 0;
static int g_accum_clicks   = 0; /* *0x285f130 */
static int g_evq_cnt        = 0; /* Stage 0: pending 0x5f events in 0x7e4e5d0 */
static int g_mgr_queued     = 0; /* Stage 1: 0x5f node in mgr+0x320 */
static int g_mgr_delta      = 0;
static int g_cp_inflight    = 0; /* Stage 2: IPC 0x401c in cpapp-b.bin */
static int g_cp_delta       = 0;
static int g_drive_calls    = 0;
static int g_last_delta     = 0;
static int g_busy_drive_err = 0; /* STRICT F-01 invariant: ANY Angle/C2 drive while shut_busy!=0 is a FAIL! */
static int g_allow_spd_dial = 0; /* Only manual Speed dial in Speed mode is allowed to call appfw_shut_drive while busy */
static int g_lock_depth     = 0;
static int g_dial_speed_ops = 0;
static int g_dial_cautions  = 0;
static int g_mode_tx_calls  = 0;
static int g_flex_tx_calls  = 0;
static int g_exec_deltas[64];
static int g_exec_count = 0;

u32 *appfw_system_mode(void)   { return &g_sys; }
u32 *appfw_exp_mode(void)      { return &g_exp; }
u32 *appfw_flex_tv_mode(void)  { return &g_flex_tv; }
u32 *appfw_var_shutter(void)   { return &g_var_shut; }
u32 *appfw_mode_shutter(void)  { return &g_mode; }
u32 *appfw_shutter_angle(void) { return &g_ang; }
u32 *appfw_shutter_speed(void) { return g_ss; }
u32 *appfw_exp_step(void)      { return &g_exp_step; }
u32 *appfw_no_bulb(void)       { return &g_no_bulb; }
u8  *appfw_shut_busy(void)     { return &g_busy_struct[0]; }
int *appfw_shut_accum(void)    { return &g_accum_clicks; }
u32 *appfw_movie_fmt(void)     { return &g_fmt; }
u32 *appfw_movie_fmt_bak(void) { return &g_fmt_bak; }
u32 *appfw_fps_fmt5(void)      { return g_fps_slots; }
u32 *appfw_sq_fps(void)        { return &g_sq_fps; }
void appfw_lock(void *g)       { (void)g; g_lock_depth++; }
void appfw_unlock(void *g)     { (void)g; g_lock_depth--; }
void appfw_ctx_init(void *c)   { (void)c; }
void appfw_ctx_fini(void *c)   { (void)c; }

void appfw_set_mode_tx(void *c, u32 m) { (void)c; g_mode_tx_calls++; g_mode = m; }
void appfw_set_flex_tv_tx(void *c, u32 m) { (void)c; g_flex_tx_calls++; g_flex_tv = m; }
void appfw_set_angle_tx(void *c, u32 a) { g_ang = a; angle_step_hook(c, 0); }

shut_table_out_t appfw_build_shut_table(
    const u32 *ss, u32 step_mode, u32 no_bulb, u32 is_24p_a, u32 is_24p_b)
{
    shut_table_out_t out;
    memset(&out, 0, sizeof(out));
    u32 max_n = ss[4], max_d = ss[5];
    u32 min_n = ss[6], min_d = ss[7];
    if (min_n == max_n && min_d == max_d) return out;
    if (no_bulb == 0u) { out.count0 = 1ULL; out.count = 1ULL; }
    int start = -1;
    for (int i = 0; i < 91; i++) {
        if (SONY_4B84510[i].num == min_n && SONY_4B84510[i].den == min_d) { start = i; break; }
    }
    if (start < 0) return out;
    u32 cine = (is_24p_a | is_24p_b) & 0xffu;
    for (int i = start; i < 91; i++) {
        int is_max = (SONY_4B84510[i].num == max_n && SONY_4B84510[i].den == max_d);
        int is_min = (i == start);
        if (!is_max && !is_min) {
            u8 step_ok = step_mode ? SONY_4B84510[i].ev03 : SONY_4B84510[i].ev05;
            if (!step_ok) continue;
            if (!cine && SONY_4B84510[i].cine24) continue;
        }
        if (out.count < 82ULL) {
            out.keys[out.count++] = ((u64)SONY_4B84510[i].f5 << 32) | (u64)SONY_4B84510[i].f4;
        }
        if (is_max) break;
    }
    return out;
}

static void key_to_num_den(u64 key, u32 *out_n, u32 *out_d) {
    u32 f4 = (u32)(key & 0xffffffffULL);
    u32 f5 = (u32)(key >> 32);
    for (int i = 0; i < 91; i++) {
        if (SONY_4B84510[i].f4 == f4 && SONY_4B84510[i].f5 == f5) {
            if ((g_exp_step && SONY_4B84510[i].ev03) || (!g_exp_step && SONY_4B84510[i].ev05)) {
                *out_n = SONY_4B84510[i].num;
                *out_d = SONY_4B84510[i].den;
                return;
            }
        }
    }
    *out_n = f5;
    *out_d = f4;
}

/* Stage 0 -> Stage 1: async event thread pops 0x7e4e5d0, reads *0x285f130 NOW, replaces mgr+0x320 (0x322e860)! */
static void step_event_thread_once(void) {
    if (g_evq_cnt <= 0) return;
    g_evq_cnt--;
    int snap = g_accum_clicks;
    g_mgr_queued = 1;
    g_mgr_delta  = snap;
}

/* Stage 1 -> Stage 2: worker pops mgr+0x320 and sends IPC 0x401c to cpapp-b.bin */
static void cpapp_dispatch_to_cp(void) {
    while (g_evq_cnt > 0) step_event_thread_once();
    if (!g_cp_inflight && g_mgr_queued) {
        g_cp_inflight = 1;
        g_cp_delta    = g_mgr_delta;
        g_mgr_queued  = 0;
        g_mgr_delta   = 0;
    }
}

/* Stage 3: cpapp VSYNC reply (0x2dbe988): commits ss, UNCONDITIONALLY clears shut_busy=0 (0x274b3dc), runs 0x2dbe9d4! */
static void cpapp_complete_drive(void) {
    if (!g_cp_inflight) cpapp_dispatch_to_cp();
    if (!g_cp_inflight) return;
    int delta = g_cp_delta;
    g_cp_inflight = 0;
    g_cp_delta    = 0;
    if (g_exec_count < 64) g_exec_deltas[g_exec_count++] = delta;

    shut_table_out_t tbl = appfw_build_shut_table(g_ss, g_exp_step, g_no_bulb, 0u, 0u);
    u64 cur_key = encode_ss_key(g_ss[0], g_ss[1]);
    int ci = -1;
    for (u64 i = 0; i < tbl.count; i++) {
        if (tbl.keys[i] == cur_key) { ci = (int)i; break; }
    }
    if (ci < 0 && tbl.count > 0 && g_ss[0] != 0u && g_ss[1] != 0u) {
        u64 cur_100ns = (10000000ULL * (u64)g_ss[0] + ((u64)g_ss[1] >> 1)) / (u64)g_ss[1];
        ci = nearest_key_idx(tbl.keys, tbl.count, cur_100ns);
    }
    if (ci >= 0 && tbl.count > 0) {
        int ni = ci + delta;
        int lo = (tbl.keys[0] == 0ULL) ? 1 : 0;
        if (ni < lo) ni = lo;
        if (ni >= (int)tbl.count) ni = (int)tbl.count - 1;
        key_to_num_den(tbl.keys[ni], &g_ss[0], &g_ss[1]);
    }
    /* Exact Ver. 2.01 0x274b3dc: UNCONDITIONALLY clears shut_busy = 0! */
    g_busy = 0u;
    auto_resync_hook();
}

static void cpapp_cancel_drive(void) {
    g_accum_clicks = 0;
    g_evq_cnt      = 0;
    g_mgr_queued   = 0;
    g_mgr_delta    = 0;
    g_cp_inflight  = 0;
    g_cp_delta     = 0;
    g_busy         = 0u;
}

static void cpapp_drain_async(void) {
    int guard = 0;
    while ((g_evq_cnt > 0 || g_mgr_queued || g_cp_inflight) && guard < 24) {
        while (g_evq_cnt > 0) step_event_thread_once();
        cpapp_dispatch_to_cp();
        if (g_cp_inflight) cpapp_complete_drive();
        guard++;
    }
}

/* Exact Ver. 2.01 0x274afa8 semantics (matching repro_shutter_1_40.py:106-116!):
   If 0x5f IS in mgr+0x320 -> += accum & replace mgr+0x320.
   Else (including when an earlier 0x5f is still in Stage 0 evq!) -> OVERWRITES *0x285f130 = delta,
   sets shut_busy = 1, appends 0x5f to Stage 0 evq! */
void appfw_shut_drive(void *c, int delta, int mode) {
    (void)c; (void)mode;
    g_drive_calls++;
    g_last_delta = delta;
    if (g_busy != 0u && !g_allow_spd_dial) {
        g_busy_drive_err++;
    }
    if (g_mgr_queued) {
        g_accum_clicks += delta;
        g_mgr_delta = g_accum_clicks;
        return;
    }
    g_accum_clicks = delta;
    g_busy = 1u;
    g_evq_cnt++;
    if (!g_async_mode) {
        cpapp_drain_async();
    }
}

static void set_movie_fps(u32 fmt, u32 fps_enum, int has_cine) {
    (void)has_cine;
    g_fmt = fmt;
    g_fmt_bak = fmt;
    g_fps_slots[(fmt - 5u) * 10u] = fps_enum;
}
static void set_ss_bounds(u32 min_n, u32 min_d, u32 max_n, u32 max_d) {
    g_ss[6] = min_n; g_ss[7] = min_d;
    g_ss[4] = max_n; g_ss[5] = max_d;
}
static void set_ss_cur(u32 n, u32 d) { g_ss[0] = n; g_ss[1] = d; }

static void sim_ui_mode_switch_1b1ab70(u32 new_mode) {
    ui_set_mode_hook(new_mode);
    menu_set_mode_hook(0, new_mode);
}
static void sim_touch_pick_angle(u32 ang_enum) {
    if (*angle_inhibit_hook() != 0u) return;
    g_ang = ang_enum;
    angle_step_hook(0, 0);
}
static void sim_big6_pm(int delta) {
    if (*angle_inhibit_hook() != 0u) return;
    angle_step_hook(0, delta);
}
static void sim_phys_dial_1b08738(int delta) {
    if (*dial_mode_shutter_hook() == 0u) {
        if (g_shut_inh == 0u) {
            g_dial_speed_ops++;
            g_allow_spd_dial = 1;
            appfw_shut_drive(0, delta, 0);
            g_allow_spd_dial = 0;
            return;
        }
    }
    if (*appfw_mode_shutter() != 1u) { g_dial_cautions++; return; }
    if (*angle_inhibit_hook() != 0u) { g_dial_cautions++; return; }
    angle_step_hook(0, delta);
}

static void sim_cpapp_fps_switch(u32 fmt, u32 fps_enum, int has_cine,
                                 u32 new_min_n, u32 new_min_d, u32 new_max_n, u32 new_max_d)
{
    u32 saved_n = g_ss[0], saved_d = g_ss[1];
    memset(g_ss, 0, sizeof(g_ss));
    auto_resync_hook();
    set_movie_fps(fmt, fps_enum, has_cine);
    set_ss_bounds(new_min_n, new_min_d, new_max_n, new_max_d);
    shut_table_out_t tbl = appfw_build_shut_table(g_ss, g_exp_step, g_no_bulb, 0u, 0u);
    u64 old_100ns = (saved_d != 0u) ? ((10000000ULL * (u64)saved_n + (saved_d >> 1)) / saved_d) : 200000ULL;
    int ci = nearest_key_idx(tbl.keys, tbl.count, old_100ns);
    key_to_num_den(tbl.keys[ci], &g_ss[0], &g_ss[1]);
    auto_resync_hook();
    auto_resync_hook();
}

static u64 expected_target_key(int ang_idx, u32 fps_num) {
    shut_table_out_t tbl = appfw_build_shut_table(g_ss, g_exp_step, g_no_bulb, 0u, 0u);
    u64 target_100ns = (2500ULL * (u64)ANG_DEG100[ang_idx] + 4ULL * (u64)fps_num) / (9ULL * (u64)fps_num);
    int ti = nearest_key_idx(tbl.keys, tbl.count, target_100ns);
    return (ti >= 0) ? tbl.keys[ti] : 0ULL;
}

static int g_checks = 0, g_fails = 0;
#define CHK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        printf("FAIL: %s (sys=%u em=%u flex=%u var=%u mode=%u ang=0x%x ss=%u/%u busy=%u pend=0x%x drives=%d busy_err=%d lk=%d)\n", \
               msg, g_sys, g_exp, g_flex_tv, g_var_shut, g_mode, g_ang, g_ss[0], g_ss[1], g_busy, \
               *pending_exit_ang_ptr(), g_drive_calls, g_busy_drive_err, g_lock_depth); \
        g_fails++; \
    } \
} while (0)

static void reset_default_movie(void) {
    g_sys = 3u; g_exp = 16u; g_flex_tv = 1u; g_var_shut = 1u;
    g_mode = 1u; g_ang = 0x10u; g_exp_step = 1u; g_no_bulb = 1u;
    memset(g_busy_struct, 0, sizeof(g_busy_struct));
    g_shut_inh = 0u; g_async_mode = 0; g_accum_clicks = 0;
    g_evq_cnt = 0; g_mgr_queued = 0; g_mgr_delta = 0; g_cp_inflight = 0; g_cp_delta = 0;
    g_drive_calls = 0; g_last_delta = 0; g_busy_drive_err = 0; g_allow_spd_dial = 0;
    g_dial_speed_ops = 0; g_dial_cautions = 0; g_mode_tx_calls = 0; g_flex_tx_calls = 0;
    g_exec_count = 0; g_lock_depth = 0;
    memset(g_fps_slots, 0, sizeof(g_fps_slots));
    set_movie_fps(7u, 4u, 0);
    set_ss_bounds(1u, 4u, 1u, 8000u);
    set_ss_cur(1u, 50u);
}

int main(void) {
    /* SUITE 1: Basic regression */
    {
        reset_default_movie();
        g_mode = 0u; set_ss_cur(1u, 25u);
        toggle_shutter_mode();
        CHK(g_mode == 1u && g_ang == 0x0Au && g_ss[1] == 25u && g_drive_calls == 0, "S1: 1/25->C2=360");
        sim_touch_pick_angle(0x10u);
        CHK(g_ang == 0x10u && g_drive_calls == 1 && g_ss[1] == 50u, "S1: Touch 180=1/50");
        g_drive_calls = 0; toggle_shutter_mode();
        CHK(g_mode == 0u && g_drive_calls == 0 && g_ss[1] == 50u, "S1: Angle->Speed 0 kicks");
        toggle_shutter_mode();
        CHK(g_mode == 1u && g_ang == 0x10u && g_drive_calls == 0 && g_lock_depth == 0, "S1: Speed->Angle 0 kicks");
    }

    /* SUITE 2: All Rec FPS transitions (3-stage async) */
    {
        const u32 fps_enums[7] = { 4u, 3u, 2u, 1u, 0u, 6u, 5u };
        const u32 min_dens[7]  = { 25u, 25u, 30u, 50u, 60u, 100u, 125u };
        for (int a = 0; a < 13; a++) {
            for (int f1 = 0; f1 < 7; f1++) {
                for (int f2 = 0; f2 < 7; f2++) {
                    if (f1 == f2) continue;
                    reset_default_movie();
                    g_async_mode = 1;
                    g_ang = ANG_ENUM[a];
                    set_movie_fps(7u, fps_enums[f1], 0);
                    set_ss_bounds(1u, min_dens[f1], 1u, 8000u);
                    key_to_num_den(expected_target_key(a, MOVIE_FPS[fps_enums[f1]]), &g_ss[0], &g_ss[1]);
                    g_drive_calls = 0; g_exec_count = 0;
                    sim_cpapp_fps_switch(7u, fps_enums[f2], 0, 1u, min_dens[f2], 1u, 8000u);
                    cpapp_drain_async();
                    CHK(encode_ss_key(g_ss[0], g_ss[1]) == expected_target_key(a, MOVIE_FPS[fps_enums[f2]]), "S2: FPS exact");
                    CHK(g_busy_drive_err == 0 && g_exec_count <= 1 && g_lock_depth == 0, "S2: 0 busy-drive, <=1 hop");
                }
            }
        }
    }

    /* SUITE 3: 0x1b1ab70 double-dispatch */
    {
        reset_default_movie(); g_async_mode = 1; g_mode = 0u; set_ss_cur(1u, 160u);
        sim_ui_mode_switch_1b1ab70(1u);
        CHK(g_mode == 1u && g_ang == 0x18u && g_mode_tx_calls == 1 && g_drive_calls == 1 && g_busy_drive_err == 0, "S3: idempotent");
        cpapp_drain_async();
        CHK(g_ss[1] == 200u && g_exec_count == 1, "S3: landed 1/200");
        g_mode_tx_calls = 0; g_drive_calls = 0;
        sim_ui_mode_switch_1b1ab70(0u);
        CHK(g_mode == 0u && g_mode_tx_calls == 1 && g_drive_calls == 0, "S3: Angle->Speed 0 kicks");
    }

    /* SUITE 4: Rapid spins & reversals while busy */
    {
        reset_default_movie(); g_async_mode = 1; g_ang = 0x10u; set_ss_cur(1u, 50u);
        angle_step_hook(0, +1); angle_step_hook(0, +1); angle_step_hook(0, +1);
        CHK(g_ang == 0x15u && g_busy_drive_err == 0 && g_drive_calls == 1, "S4: 0 mid-flight busy drive");
        cpapp_drain_async();
        CHK(g_ss[1] == 100u && g_busy_drive_err == 0 && g_exec_count == 2, "S4: exact 1/100");
    }

    /* SUITE 5: SystemMode x ExposureMode(0..29) x FlexTv x VarShutter truth table */
    for (u32 sys = 2u; sys <= 3u; sys++) {
        for (u32 em = 0u; em < 30u; em++) {
            for (u32 ftv = 0u; ftv <= 1u; ftv++) {
                for (u32 vs = 0u; vs <= 1u; vs++) {
                    reset_default_movie();
                    g_sys = sys; g_exp = em; g_flex_tv = ftv; g_var_shut = vs;
                    g_mode = 1u; g_ang = 0x10u; set_ss_cur(1u, 500u);
                    int exp_dial_movie = (sys == 3u && vs != 0u);
                    int exp_manual = (em == 15u || em == 16u || em == 20u || em == 21u || em == 25u || em == 26u)
                                  || ((em == 27u || em == 28u || em == 29u) && ftv == 1u);
                    int exp_ctrl = exp_dial_movie && exp_manual;
                    CHK((*angle_inhibit_hook() == 0u) == exp_ctrl, "S5: angle_inhibit");
                    CHK((*dial_mode_shutter_hook() == 1u) == exp_ctrl, "S5: dial_mode_shutter gated on is_angle_controllable");
                    g_drive_calls = 0; auto_resync_hook();
                    CHK((g_drive_calls == 1) == exp_ctrl, "S5: AE isolation");
                }
            }
        }
    }

    /* SUITE 6: 0.5 EV + S&Q 1..240fps + clamping + zeroed safety + anti-lockout */
    {
        reset_default_movie(); g_exp_step = 0u; set_movie_fps(7u, 3u, 0); g_ang = 0x15u; set_ss_cur(1u, 50u);
        auto_resync_hook();
        CHK(g_ss[1] == 90u && g_busy_drive_err == 0, "S6: 0.5EV 1/90");

        reset_default_movie(); g_exp = 21u; g_sq_fps = 15u; set_ss_bounds(1u, 1u, 1u, 8000u); set_ss_cur(1u, 1u);
        sim_touch_pick_angle(0x10u);
        CHK(encode_ss_key(g_ss[0], g_ss[1]) == ((5ULL << 32) | 10ULL), "S7: S&Q 1fps 180=0.5s");

        reset_default_movie(); g_var_shut = 0u; g_mode = 1u; g_drive_calls = 0;
        CHK(toggle_shutter_mode() == 1 && g_mode == 0u && g_drive_calls == 0 && *pending_exit_ang_ptr() == 0u,
            "S14: anti-lockout exit with Var.Shutter ON");
    }

    /* =========================================================================
       SUITE 17 (WAVE 19 CRITICAL F-01 PROOF — EXACT 3-STAGE ASYNC PIPELINE!)
       Proves Scenario A (180->144->180->C2), Scenario B (300->216->180->C2),
       Scenario C (Stage 2 cpapp), Scenario D (Manual Speed dial override),
       and FULL 8 FPS x 8 Spin Patterns x 6 3-Stage Latencies x 2 Paths (768 cases)!
       ========================================================================= */
    {
        /* 17A: Exact repro_shutter_1_40.py Scenario A: 180 (1/50) -> 144 -> 180 -> C2 in Stage 0! */
        reset_default_movie();
        g_async_mode = 1;
        set_movie_fps(7u, 4u, 0); /* 24p */
        g_ang = 0x10u; set_ss_cur(1u, 50u);
        angle_step_hook(0, +1); /* 180 -> 144: +1 in Stage 0 evq, *0x285f130=+1, busy=1 */
        angle_step_hook(0, -1); /* 144 -> 180: deferred (busy=1) */
        CHK(g_evq_cnt == 1 && g_mgr_queued == 0 && g_busy == 1u, "S17A: Stage 0 evq armed");
        CHK(toggle_shutter_mode() == 1 && g_mode == 0u, "S17A: C2 Angle->Speed during Stage 0");
        CHK(g_busy_drive_err == 0 && g_evq_cnt == 1 && *pending_exit_ang_ptr() != 0u,
            "S17A: ZERO busy drive; pending_exit_ang armed!");
        cpapp_drain_async();
        CHK(g_ss[0] == 1u && g_ss[1] == 50u && *pending_exit_ang_ptr() == 0u && g_busy_drive_err == 0,
            "S17A: 180->144->180->C2 Stage0 converges to EXACT 1/50 (NEVER 1/40!)");

        /* 17B: Exact repro_shutter_1_40.py Scenario B: 300 (1/30) -> 216 (1/40) -> 180 -> C2 in Stage 0! */
        reset_default_movie();
        g_async_mode = 1;
        set_movie_fps(7u, 4u, 0);
        g_ang = 0x0Bu; set_ss_cur(1u, 30u); /* 300 deg = 1/30 */
        angle_step_hook(0, +1); /* 300 -> 216: +1 in Stage 0 evq */
        angle_step_hook(0, +1); /* 216 -> 180: deferred */
        CHK(toggle_shutter_mode() == 1 && g_mode == 0u, "S17B: C2 Angle->Speed during Stage 0");
        CHK(g_busy_drive_err == 0 && *pending_exit_ang_ptr() != 0u, "S17B: ZERO busy drive");
        cpapp_drain_async();
        CHK(g_ss[0] == 1u && g_ss[1] == 50u && *pending_exit_ang_ptr() == 0u && g_busy_drive_err == 0,
            "S17B: 300->216->180->C2 Stage0 converges to EXACT 1/50 (NEVER 1/40!)");

        /* 17C: Exact Scenario C: 180 -> 216 (dispatched to cpapp Stage 2) -> 180 -> C2! */
        reset_default_movie();
        g_async_mode = 1;
        set_movie_fps(7u, 4u, 0);
        g_ang = 0x10u; set_ss_cur(1u, 50u);
        angle_step_hook(0, -1); /* 180 -> 216 */
        step_event_thread_once();
        cpapp_dispatch_to_cp(); /* -1 in cpapp Stage 2 */
        angle_step_hook(0, +1); /* 216 -> 180 (deferred) */
        CHK(toggle_shutter_mode() == 1 && g_mode == 0u && g_busy_drive_err == 0, "S17C: C2 during Stage 2");
        cpapp_drain_async();
        CHK(g_ss[0] == 1u && g_ss[1] == 50u && *pending_exit_ang_ptr() == 0u && g_busy_drive_err == 0,
            "S17C: 180->216(Stage2)->180->C2 converges to EXACT 1/50!");

        /* 17D: Manual Speed dial override immediately clears pending_exit_ang so user wins! */
        reset_default_movie();
        g_async_mode = 1;
        set_movie_fps(7u, 4u, 0);
        g_ang = 0x10u; set_ss_cur(1u, 50u);
        angle_step_hook(0, +1); /* 180 -> 144 (+1 in Stage 0) */
        angle_step_hook(0, -1); /* 144 -> 180 */
        toggle_shutter_mode();  /* Angle -> Speed: pending_exit_ang armed for 180 (1/50) */
        CHK(*pending_exit_ang_ptr() != 0u, "S17D: pending_exit_ang armed");
        step_event_thread_once();
        cpapp_dispatch_to_cp();
        /* User manually spins Speed dial +2 clicks faster while in Speed mode! */
        sim_phys_dial_1b08738(+2);
        CHK(*pending_exit_ang_ptr() == 0u, "S17D: manual Speed dial immediately cleared pending_exit_ang!");
        cpapp_drain_async();
        CHK(g_ss[1] == 100u && *pending_exit_ang_ptr() == 0u,
            "S17D: manual Speed dial (+1 in cpapp + +2 manual = 1/100) wins without snapback to 1/50!");

        /* 17E: Full 3-Stage Matrix: ALL 8 FPS x 8 Spin Patterns x 6 3-Stage Latencies x (C2 & UI 0x1b1ab70) */
        const u32 all_fps_enums[8] = { 4u, 7u, 3u, 2u, 1u, 0u, 6u, 5u };
        const u32 canon_180_den[8] = { 50u, 50u, 50u, 60u, 100u, 125u, 200u, 250u };
        static const int spin_seqs[8][10] = {
            { 0, 3, +1, +1, +1 },
            { 2, 1, +1 },
            { 6, 3, -1, -1, -1 },
            { 4, 1, -1 },
            { 3, 2, -1, +1 },
            { 3, 2, +1, -1 },
            { 1, 6, +1, +1, +1, -1, -1, +1 },
            { 8, 7, -1, -1, -1, -1, -1, -1, +1 },
        };
        for (int f = 0; f < 8; f++) {
            u32 fps_e = all_fps_enums[f], fps_n = MOVIE_FPS[fps_e], exp_180 = canon_180_den[f];
            for (int seq = 0; seq < 8; seq++) {
                /* 6 latencies: 0=Stage0(evq), 1=Stage1(mgr+0x320), 2=Stage2(cpapp), 3=partial1, 4=cancel, 5=settled */
                for (int lat = 0; lat < 6; lat++) {
                    for (int via_ui = 0; via_ui < 2; via_ui++) {
                        reset_default_movie();
                        g_async_mode = 1;
                        set_movie_fps(7u, fps_e, 0);
                        set_ss_bounds(1u, 4u, 1u, 8000u);
                        int start_a = spin_seqs[seq][0], nsteps = spin_seqs[seq][1];
                        g_ang = ANG_ENUM[start_a];
                        key_to_num_den(expected_target_key(start_a, fps_n), &g_ss[0], &g_ss[1]);

                        for (int s = 0; s < nsteps; s++) {
                            if (lat == 2 && s == 1) cpapp_dispatch_to_cp();
                            angle_step_hook(0, spin_seqs[seq][2 + s]);
                        }
                        if (lat == 1)      { step_event_thread_once(); }
                        else if (lat == 2) { cpapp_dispatch_to_cp(); }
                        else if (lat == 3) { cpapp_dispatch_to_cp(); cpapp_complete_drive(); }
                        else if (lat == 4) { cpapp_dispatch_to_cp(); cpapp_cancel_drive(); }
                        else if (lat == 5) { cpapp_drain_async(); }

                        if (via_ui == 0) CHK(toggle_shutter_mode() == 1, "S17E: C2 Angle->Speed");
                        else             sim_ui_mode_switch_1b1ab70(0u);

                        CHK(g_mode == 0u && g_busy_drive_err == 0, "S17E: ZERO busy drive on Angle->Speed");
                        cpapp_drain_async();
                        CHK(g_ss[0] == 1u && g_ss[1] == exp_180 && *pending_exit_ang_ptr() == 0u,
                            "S17E: 100% convergence to canonical 180-deg speed across all 3-stage latencies!");
                        CHK(g_lock_depth == 0 && g_busy_drive_err == 0, "S17E: clean invariants");
                    }
                }
            }
        }
    }

    /* SUITE 18: 10,000-step 3-Stage Async Chaos Fuzz (ZERO busy drives!) */
    {
        reset_default_movie();
        g_async_mode = 1;
        u32 rng = 0xC2A7201Du;
        const u32 fps_enums[7] = { 4u, 3u, 2u, 1u, 0u, 6u, 5u };
        const u32 min_dens[7]  = { 4u, 25u, 30u, 50u, 60u, 100u, 125u };
        for (int step = 0; step < 10000; step++) {
            rng = rng * 1664525u + 1013904223u;
            u32 act = (rng >> 16) % 16u;
            switch (act) {
                case 0:  toggle_shutter_mode(); break;
                case 1:  sim_ui_mode_switch_1b1ab70((rng >> 8) & 1u); break;
                case 2:  angle_step_hook(0, ((rng >> 8) & 1u) ? +1 : -1); break;
                case 3:  sim_touch_pick_angle(ANG_ENUM[(rng >> 8) % 13u]); break;
                case 4:  sim_big6_pm(((rng >> 8) & 1u) ? +1 : -1); break;
                case 5:  menu_set_angle_hook(0, ANG_ENUM[(rng >> 8) % 13u]); break;
                case 6: {
                    u32 fi = (rng >> 8) % 7u;
                    sim_cpapp_fps_switch(7u, fps_enums[fi], 0, 1u, min_dens[fi], 1u, 8000u);
                    break;
                }
                case 7:  g_exp = (rng >> 8) % 30u; auto_resync_hook(); break;
                case 8:  g_flex_tv = (rng >> 8) & 1u; auto_resync_hook(); break;
                case 9:  g_var_shut = ((rng >> 8) % 8u == 0u) ? 0u : 1u; auto_resync_hook(); break;
                case 10: g_sys = ((rng >> 8) % 6u == 0u) ? 2u : 3u; auto_resync_hook(); break;
                case 11: g_exp_step = (rng >> 8) & 1u; auto_resync_hook(); break;
                case 12: g_sq_fps = (rng >> 8) % 16u; auto_resync_hook(); break;
                case 13: step_event_thread_once(); break;
                case 14: cpapp_dispatch_to_cp(); break;
                case 15: cpapp_complete_drive(); break;
            }
            CHK(g_busy_drive_err == 0, "S18: 3-stage chaos ZERO busy-drive violation");
            CHK(g_lock_depth == 0, "S18: 3-stage chaos ZERO lock leak");
        }
        g_sys = 3u; g_exp = 16u; g_var_shut = 1u; g_mode = 1u;
        set_ss_bounds(1u, 4u, 1u, 8000u); set_ss_cur(1u, 60u);
        cpapp_drain_async(); auto_resync_hook(); cpapp_drain_async();
        CHK(encode_ss_key(g_ss[0], g_ss[1]) == expected_target_key(find_ang_idx(g_ang), get_fps_num()),
            "S18: post-chaos exact convergence");
    }

    /* SUITE 19 (WAVE 23B P1-02): dial_mode_shutter_hook() returns Angle ONLY in Movie M/S/Flex-Manual,
       and cleanly returns Speed (0) in Movie P/A/iAuto/Flex-Auto even when *mode_shutter == 1! */
    {
        /* Angle controllable modes: Movie S (15), Movie M (16), S&Q S/M (20,21), TL S/M (25,26), Flex-Manual (27..29, ftv=1) */
        const u32 angle_ems[] = { 15u, 16u, 20u, 21u, 25u, 26u, 27u, 28u, 29u };
        for (unsigned i = 0; i < sizeof(angle_ems) / sizeof(angle_ems[0]); i++) {
            reset_default_movie();
            g_sys = 3u; g_var_shut = 1u; g_mode = 1u; g_exp = angle_ems[i]; g_flex_tv = 1u;
            const u32 *ret = dial_mode_shutter_hook();
            CHK(ret == &g_mode && *ret == 1u, "S19: Movie M/S/Flex-Manual returns Angle (1)");
        }
        /* Non-controllable Movie AE modes: iAuto (0,1,12), Movie P (13), Movie A (14), S&Q P/A (18,19), TL P/A (23,24), Flex-Auto (27..29, ftv=0) */
        const u32 ae_ems[] = { 0u, 1u, 12u, 13u, 14u, 18u, 19u, 23u, 24u, 27u, 28u, 29u };
        for (unsigned i = 0; i < sizeof(ae_ems) / sizeof(ae_ems[0]); i++) {
            reset_default_movie();
            g_sys = 3u; g_var_shut = 1u; g_mode = 1u; g_exp = ae_ems[i]; g_flex_tv = 0u;
            *pending_exit_ang_ptr() = 4u;
            const u32 *ret = dial_mode_shutter_hook();
            CHK(ret == &ZERO_U32 && *ret == 0u && *pending_exit_ang_ptr() == 0u,
                "S19: Movie P/A/iAuto/Flex-Auto returns Speed (0) even when *mode_shutter == 1!");
        }
        /* Verify mode-dial transition Movie M (16, Angle=180 deg) -> Movie A (14) -> Movie P (13) -> Movie M (16) */
        reset_default_movie();
        g_sys = 3u; g_var_shut = 1u; g_mode = 1u; g_exp = 16u;
        CHK(*dial_mode_shutter_hook() == 1u, "S19: Movie M starts in Angle");
        g_exp = 14u; /* switch Mode Dial to Movie A */
        CHK(*dial_mode_shutter_hook() == 0u, "S19: Movie M->A immediately yields Speed (0) with no frozen 180 deg!");
        g_exp = 13u; /* switch Mode Dial to Movie P */
        CHK(*dial_mode_shutter_hook() == 0u, "S19: Movie A->P stays Speed (0)");
        g_exp = 16u; /* return to Movie M */
        CHK(*dial_mode_shutter_hook() == 1u, "S19: Movie P->M cleanly resumes Angle (1)");
    }

    if (g_fails != 0) {
        printf("FAILED: %d / %d checks failed!\n", g_fails, g_checks);
        return 1;
    }
    printf("PASS: ALL %d / %d shutter_dial_v22 Wave 19 3-stage async host checks passed (0 busy drives, 0 1/40 races, 0 lock leaks)!\n",
           g_checks, g_checks);
    return 0;
}
