/*
 * test_af_pro_tune_v1.c -- Host x86_64 & WSL2 QEMU AArch64 Unit Test Suite
 *                          for Wave 38 `af_pro_tune_c2_v1` (`--af-pro`)
 *
 * Compiles cleanly under BOTH ziglang cc AND Ubuntu GCC `-O2 -Wall -Wextra -Werror`.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#define HOST_TEST 1
#include <stdio.h>
#include <string.h>
#include "af_pro_tune_block.c"

static unsigned int g_pass = 0u;
static unsigned int g_fail = 0u;

#define CHECK(cond) do { \
    if (cond) { g_pass++; } \
    else { \
        g_fail++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

static afpr_prm_vals_t make_stock_prms(void) {
    afpr_prm_vals_t s;
    s.still_sens = AFPR_STILL_SENS_3_STD;
    s.mov_speed  = AFPR_MOV_SPD_5;
    s.mov_sens   = AFPR_MOV_SENS_3;
    s.af_s_prio  = AFPR_PRIO_AF;
    s.af_c_prio  = AFPR_PRIO_RELEASE;
    s.iris_drive = AFPR_IRIS_STANDARD;
    s.face_ae    = AFPR_FACE_AE_ON;
    s.dro_mode   = AFPR_DRO_MODE_ON;
    s.dro_level  = AFPR_DRO_LV_AUTO;
    s.af_light   = AFPR_AF_LIGHT_AUTO;
    s.face_af    = AFPR_FACE_AF_ON;
    return s;
}

static afpr_sample_t make_locked_sample(afpr_u64 t_ms, afpr_i32 x, afpr_i32 y,
                                        afpr_u32 side, afpr_u32 score, afpr_u32 dist_mm) {
    afpr_sample_t s;
    memset(&s, 0, sizeof(s));
    s.now_ms               = t_ms;
    s.sysmode              = 3u; /* Movie */
    s.af_lock              = AFPR_AF_LOCK_CMP;
    s.eye_lock             = 1u;
    s.track_active         = 1u;
    s.ring_fresh           = 1u;
    s.dist_mm              = dist_mm;
    s.primary.x            = x;
    s.primary.y            = y;
    s.primary.side         = side;
    s.primary.score        = score;
    s.primary.weak_matches = 0u;
    s.primary.lost         = 0u;
    s.shadow               = s.primary;
    return s;
}

static void test_abi_and_presets(void) {
    CHECK(sizeof(struct afpr_hdr) == 0x40u);
    CHECK(sizeof(struct afpr_data) <= 4096u);
    CHECK(AFPR_NROWS == 6u);
    CHECK(UX_SRC_AFPRO == 48u);
    CHECK(AFPR_ALIASES[0] == 5195u && AFPR_ALIASES[5] == 5200u);

    afpr_preset_spec_t sp;
    afpr_get_preset_spec(AFPR_ROW_OFF, &sp);
    CHECK(sp.mask == 0u && sp.allow_hold == 0u && sp.hold_cap_ms == 0u);

    afpr_get_preset_spec(AFPR_ROW_SPORTS_LOCK, &sp);
    CHECK((sp.mask & AFPR_BIT_STILL_SENS) != 0u);
    CHECK((sp.mask & AFPR_BIT_MOV_SPEED) != 0u);
    CHECK((sp.mask & AFPR_BIT_IRIS_DRIVE) != 0u);
    CHECK(sp.vals.still_sens == AFPR_STILL_SENS_1_LOCKED);
    CHECK(sp.vals.mov_speed  == AFPR_MOV_SPD_7_FAST);
    CHECK(sp.vals.iris_drive == AFPR_IRIS_FOCUS_PRIO);
    CHECK(sp.vals.af_c_prio  == AFPR_PRIO_BALANCED);
    CHECK(sp.hold_cap_ms == 320u && sp.allow_hold == 1u);

    afpr_get_preset_spec(AFPR_ROW_MELANIN_AE, &sp);
    CHECK((sp.mask & AFPR_BIT_FACE_AE) != 0u);
    CHECK((sp.mask & AFPR_BIT_DRO) != 0u);
    CHECK((sp.mask & AFPR_BIT_FACE_AF) != 0u);
    CHECK(sp.vals.face_ae   == AFPR_FACE_AE_OFF);
    CHECK(sp.vals.dro_mode  == AFPR_DRO_MODE_ON);
    CHECK(sp.vals.dro_level == AFPR_DRO_LV2);
    CHECK(sp.vals.face_af   == AFPR_FACE_AF_ON);

    afpr_get_preset_spec(AFPR_ROW_LOW_LIGHT, &sp);
    CHECK((sp.mask & AFPR_BIT_FACE_AE) != 0u);
    CHECK((sp.mask & AFPR_BIT_IRIS_DRIVE) != 0u);
    CHECK((sp.mask & AFPR_BIT_AF_LIGHT) != 0u);
    CHECK(sp.vals.face_ae    == AFPR_FACE_AE_OFF);
    CHECK(sp.vals.iris_drive == AFPR_IRIS_FOCUS_PRIO);
    CHECK(sp.vals.af_light   == AFPR_AF_LIGHT_AUTO);
    CHECK(sp.vals.dro_level  == AFPR_DRO_LV3);
    CHECK(sp.hold_cap_ms == 650u);

    afpr_get_preset_spec(AFPR_ROW_CINEMA_RACK, &sp);
    CHECK(sp.vals.mov_speed  == AFPR_MOV_SPD_2);
    CHECK(sp.vals.mov_sens   == AFPR_MOV_SENS_1_LOCKED);
    CHECK(sp.vals.iris_drive == AFPR_IRIS_SILENT_PRIO);
    CHECK(sp.vals.af_light   == AFPR_AF_LIGHT_OFF);

    afpr_get_preset_spec(AFPR_ROW_ANTIHUNT_HUD, &sp);
    CHECK(sp.mask == 0u && sp.allow_hold == 1u && sp.hud_toasts == 1u);
}

static void test_snapshot_preset_switching_and_exact_restore(void) {
    afpr_state_t st;
    afpr_state_init(&st);
    afpr_prm_vals_t stock = make_stock_prms();
    stock.face_ae    = AFPR_FACE_AE_ON;
    stock.dro_level  = AFPR_DRO_LV_AUTO;
    stock.iris_drive = AFPR_IRIS_STANDARD;
    stock.af_c_prio  = AFPR_PRIO_RELEASE;

    /* 1. Off -> Melanin-Safe AE+AF */
    afpr_prm_plan_t plan;
    afpr_plan_mode_switch(&st, AFPR_ROW_MELANIN_AE, &stock, &plan);
    CHECK(st.snap_valid == 1u);
    CHECK((plan.write_mask & AFPR_BIT_FACE_AE) != 0u);
    CHECK(plan.target.face_ae == AFPR_FACE_AE_OFF);
    CHECK(plan.target.dro_level == AFPR_DRO_LV2);
    afpr_note_plan_applied(&st, &plan, plan.write_mask);
    CHECK((st.overridden_mask & AFPR_BIT_FACE_AE) != 0u);
    CHECK((st.overridden_mask & AFPR_BIT_DRO) != 0u);

    /* 2. Switch Melanin-Safe -> Cinema Rack Smooth:
     *    FACE_AE & DRO & STILL_SENS & PRIO are NOT in Cinema Rack -> must be restored to stock! */
    afpr_plan_mode_switch(&st, AFPR_ROW_CINEMA_RACK, &stock, &plan);
    CHECK((plan.write_mask & AFPR_BIT_FACE_AE) != 0u);
    CHECK(plan.target.face_ae   == AFPR_FACE_AE_ON);      /* restored to stock! */
    CHECK(plan.target.dro_level == AFPR_DRO_LV_AUTO);     /* restored to stock! */
    CHECK(plan.target.af_c_prio == AFPR_PRIO_RELEASE);    /* restored to stock! */
    CHECK(plan.target.mov_speed == AFPR_MOV_SPD_2);       /* cinema speed applied! */
    CHECK(plan.target.iris_drive == AFPR_IRIS_SILENT_PRIO);
    CHECK(plan.target.af_light == AFPR_AF_LIGHT_OFF);
    afpr_note_plan_applied(&st, &plan, plan.write_mask);
    CHECK((st.overridden_mask & AFPR_BIT_FACE_AE) == 0u);
    CHECK((st.overridden_mask & AFPR_BIT_DRO) == 0u);
    CHECK((st.overridden_mask & AFPR_BIT_IRIS_DRIVE) != 0u);
    CHECK(st.prm_restores == 1u);

    /* 3. Switch Cinema Rack -> Anti-Hunt + HUD (0 PRM override): must restore ALL remaining overrides! */
    afpr_plan_mode_switch(&st, AFPR_ROW_ANTIHUNT_HUD, &stock, &plan);
    CHECK(plan.is_restore == 1u);
    CHECK(plan.write_mask == st.overridden_mask);
    CHECK(plan.target.mov_speed  == AFPR_MOV_SPD_5);
    CHECK(plan.target.iris_drive == AFPR_IRIS_STANDARD);
    CHECK(plan.target.af_light   == AFPR_AF_LIGHT_AUTO);
    afpr_note_plan_applied(&st, &plan, plan.write_mask);
    CHECK(st.overridden_mask == 0u);
    CHECK(st.snap_valid == 0u);

    /* 4. Re-enter Sports Lock then Off -> verify bit-exact stock restore */
    afpr_plan_mode_switch(&st, AFPR_ROW_SPORTS_LOCK, &stock, &plan);
    afpr_note_plan_applied(&st, &plan, plan.write_mask);
    CHECK(st.overridden_mask != 0u);

    afpr_plan_mode_switch(&st, AFPR_ROW_OFF, (const afpr_prm_vals_t *)0, &plan);
    CHECK(plan.is_restore == 1u);
    CHECK(plan.write_mask == st.overridden_mask);
    CHECK(memcmp(&plan.target, &stock, sizeof(stock)) == 0);
    afpr_note_plan_applied(&st, &plan, plan.write_mask);
    CHECK(st.overridden_mask == 0u && st.snap_valid == 0u && st.active_mode == AFPR_ROW_OFF);
}

static void test_distractor_rejection_and_pan_passthrough(void) {
    afpr_state_t st;
    afpr_state_init(&st);
    afpr_prm_vals_t stock = make_stock_prms();
    afpr_prm_plan_t plan;
    afpr_plan_mode_switch(&st, AFPR_ROW_SPORTS_LOCK, &stock, &plan);
    afpr_note_plan_applied(&st, &plan, plan.write_mask);

    afpr_action_t act;
    /* Smooth lateral pan across 6 frames -> must NEVER trigger false hold! */
    for (afpr_u32 i = 0u; i < 6u; i++) {
        afpr_sample_t s = make_locked_sample(1000ULL + i * 40ULL, 200 + (afpr_i32)(i * 35u), 240, 80u, 12u, 2200u);
        afpr_step(&st, &s, &act);
        CHECK(act.suppress_jump == 0u && act.set_pid_406f == 0u);
        CHECK(st.holding == 0u);
    }
    CHECK(st.hold_events == 0u);

    /* Sudden background jump far away with weak match quality -> MUST engage PID 0x406F hold! */
    afpr_sample_t dist = make_locked_sample(1240ULL, 760, 220, 40u, 110u, 5500u);
    dist.eye_lock = 0u;
    dist.primary.weak_matches = 1u;
    dist.shadow = dist.primary;
    afpr_step(&st, &dist, &act);
    CHECK(act.suppress_jump == 1u);
    CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 1u);
    CHECK(st.holding == 1u && st.pid_hold_asserted == 1u && st.hold_events == 1u);

    /* Hold stays engaged while distractor persists under 320 ms cap */
    afpr_sample_t dist2 = dist;
    dist2.now_ms = 1400ULL;
    afpr_step(&st, &dist2, &act);
    CHECK(act.suppress_jump == 1u && act.set_pid_406f == 0u && st.holding == 1u);

    /* Cap expiry (>= 320 ms) -> MUST release PID 0x406F! */
    afpr_sample_t exp = dist;
    exp.now_ms = 1600ULL;
    afpr_step(&st, &exp, &act);
    CHECK(st.holding == 0u && st.pid_hold_asserted == 0u);
    CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 0u);
}

static void test_foreground_walkthrough_and_hunting_suppression(void) {
    afpr_state_t st;
    afpr_state_init(&st);
    afpr_prm_vals_t stock = make_stock_prms();
    afpr_prm_plan_t plan;
    afpr_plan_mode_switch(&st, AFPR_ROW_ANTIHUNT_HUD, &stock, &plan);

    afpr_action_t act;
    /* Establish portrait subject at 2.4 m */
    for (afpr_u32 i = 0u; i < 4u; i++) {
        afpr_sample_t s = make_locked_sample(2000ULL + i * 40ULL, 320, 240, 90u, 10u, 2400u);
        afpr_step(&st, &s, &act);
        CHECK(st.holding == 0u);
    }

    /* Sudden passer-by walks right in front (face lost, encoder snaps 2400mm -> 900mm!) */
    afpr_sample_t fg = make_locked_sample(2160ULL, 0, 0, 0u, 0u, 900u);
    fg.eye_lock = 0u;
    fg.af_lock  = AFPR_AF_LOCK_FOCUSING;
    fg.ring_fresh = 0u;
    fg.primary.lost = 1u;
    fg.shadow = fg.primary;
    afpr_step(&st, &fg, &act);
    CHECK(st.holding == 1u && st.dist_guard_hits == 1u);
    CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 1u);

    /* Original subject cleanly reappears near (325, 242) -> instant hold release! */
    afpr_sample_t back = make_locked_sample(2320ULL, 325, 242, 90u, 12u, 2400u);
    afpr_step(&st, &back, &act);
    CHECK(st.holding == 0u && st.pid_hold_asserted == 0u);
    CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 0u);

    /* Focus-hunting oscillation test: rapid back-and-forth lens reversals while seeking */
    afpr_sample_t h1 = make_locked_sample(2360ULL, 325, 242, 90u, 45u, 2700u);
    h1.eye_lock = 0u; h1.af_lock = AFPR_AF_LOCK_FOCUSING;
    afpr_step(&st, &h1, &act);
    afpr_sample_t h2 = h1; h2.now_ms = 2400ULL; h2.dist_mm = 2100u;
    afpr_step(&st, &h2, &act);
    afpr_sample_t h3 = h1; h3.now_ms = 2440ULL; h3.dist_mm = 2650u;
    afpr_step(&st, &h3, &act);
    CHECK(st.hunt_osc_blocked >= 1u && st.holding == 1u);
}

static void test_safety_interlocks_and_ro_telemetry(void) {
    afpr_state_t st;
    afpr_state_init(&st);
    afpr_prm_vals_t stock = make_stock_prms();
    afpr_prm_plan_t plan;
    afpr_action_t act;

    /* 1. Anti-Hunt + HUD (Row 5) MUST apply 0 PRM overrides and emit clean confidence/state telemetry */
    afpr_plan_mode_switch(&st, AFPR_ROW_ANTIHUNT_HUD, &stock, &plan);
    CHECK(plan.write_mask == 0u);
    afpr_sample_t s = make_locked_sample(3000ULL, 300, 200, 80u, 10u, 1500u);
    afpr_step(&st, &s, &act);
    CHECK(act.set_pid_406f == 0u && st.holding == 0u && act.confidence_pct == 98u && act.subj_state == AFPR_SUBJ_EYE);
    CHECK(act.emit_toast == 1u);

    /* 2. Dual-read mismatch MUST fail-closed and disarm! */
    afpr_plan_mode_switch(&st, AFPR_ROW_ANTIHUNT_HUD, &stock, &plan);
    afpr_sample_t torn = make_locked_sample(4000ULL, 300, 200, 80u, 10u, 1500u);
    torn.shadow.x = 301;
    afpr_step(&st, &torn, &act);
    CHECK(st.fault_disarmed == 1u && st.mismatch_disarms == 1u);

    /* 3. Playback, MF, Menu, External Focus-Hold non-interference */
    afpr_plan_mode_switch(&st, AFPR_ROW_MELANIN_AE, &stock, &plan);
    afpr_sample_t ext = make_locked_sample(5000ULL, 300, 200, 80u, 10u, 1500u);
    ext.hw_fh_state = 1u; /* External lens button held */
    afpr_step(&st, &ext, &act);
    CHECK(act.set_pid_406f == 0u && st.pid_hold_asserted == 0u);

    afpr_sample_t pb = make_locked_sample(5040ULL, 300, 200, 80u, 10u, 1500u);
    pb.sysmode = 4u; /* Playback */
    afpr_step(&st, &pb, &act);
    CHECK(st.subj_state == AFPR_SUBJ_IDLE && act.set_pid_406f == 0u);

    /* 4. 180-deg overhead inverted framing tolerance */
    afpr_sample_t inv1 = make_locked_sample(6000ULL, 300, 220, 80u, 15u, 1200u);
    inv1.inverted_180 = 1u;
    afpr_step(&st, &inv1, &act);
    CHECK(st.holding == 0u && act.confidence_pct == 93u);
    /* Moderate inverted head-box centroid jitter (95 px <= 80 + 20 slack) does NOT false-hold */
    afpr_sample_t inv2 = make_locked_sample(6040ULL, 395, 220, 80u, 30u, 1200u);
    inv2.inverted_180 = 1u;
    inv2.primary.weak_matches = 1u;
    inv2.shadow = inv2.primary;
    afpr_step(&st, &inv2, &act);
    CHECK(st.holding == 0u);

    /* 5. HUD formatting + exact Ver. 2.01 indexed 32 B `trk_ring` & `face_ring` dual-read layout */
    char hud[48];
    afpr_format_hud_line(hud, sizeof(hud), AFPR_ROW_MELANIN_AE, AFPR_SUBJ_EYE, 98u, 1450u, 0u, 0u);
    CHECK(strcmp(hud, "AF EYE 98% 1.5m [MLN]") == 0);
    afpr_format_hud_line(hud, sizeof(hud), AFPR_ROW_ANTIHUNT_HUD, AFPR_SUBJ_HOLD, 85u, 820u, 1u, 240u);
    CHECK(strcmp(hud, "AF HOLD 240ms 82cm [HOLD]") == 0);

    /* 5a. Real Ver. 2.01 `face_ring` (0x650 B, 50x32 B slots, head_idx@+0x00, cnt@+0x648, slot e=ring+(idx<<5):
     *     valid@+0x08, x@+0x0C, y@+0x0E, w@+0x10, h@+0x12, fstat@+0x18, ts@+0x20) */
    static afpr_u8 face_ring[0x650];
    memset(face_ring, 0, sizeof(face_ring));
    afpr_u32 f_idx = 17u, f_cnt = 18u, f_stat = 2u;
    afpr_u16 fx = 280u, fy = 200u, fw = 84u, fh = 80u;
    afpr_u64 fts = 12345ULL;
    memcpy(face_ring + 0x00,  &f_idx, 4);
    memcpy(face_ring + 0x648, &f_cnt, 4);
    afpr_u8 *fe = face_ring + ((afpr_u64)f_idx << 5);
    fe[0x08] = 1u; /* valid */
    memcpy(fe + 0x0C, &fx, 2);
    memcpy(fe + 0x0E, &fy, 2);
    memcpy(fe + 0x10, &fw, 2);
    memcpy(fe + 0x12, &fh, 2);
    memcpy(fe + 0x18, &f_stat, 4);
    memcpy(fe + 0x20, &fts, 8);

    afpr_u64 prev_ts = 0ULL;
    afpr_u32 ring_ttl = 0u;
    afpr_obs_copy_t pri, shd;
    afpr_u32 fresh = afpr_extract_live_box_dual((const volatile afpr_u8 *)0, face_ring,
                                                1u, 1u, &prev_ts, &ring_ttl, &pri, &shd);
    CHECK(fresh == 1u && pri.lost == 0u && afpr_obs_agree(&pri, &shd));
    CHECK(pri.x == 322 && pri.y == 240 && pri.side == 84u && pri.score == 10u && prev_ts == fts && ring_ttl == AFPR_RING_FRESH_TTL);

    /* 5b. Real Ver. 2.01 `trk_ring` (0xA8 B, 5x32 B slots, head_idx@+0x00, fstat@+0x1C, ts@+0x20)
     *     PLUS consecutive steady-frame calls (ts unchanged -> must NOT trigger fault_disarmed!) */
    static afpr_u8 trk_ring[0xA8];
    memset(trk_ring, 0, sizeof(trk_ring));
    afpr_u32 t_idx = 3u, t_stat = 2u;
    afpr_u16 tx = 400u, ty = 300u, tw = 60u, th = 64u;
    afpr_u64 tts = 99001ULL;
    memcpy(trk_ring + 0x00, &t_idx, 4);
    afpr_u8 *te = trk_ring + ((afpr_u64)t_idx << 5);
    te[0x08] = 1u;
    memcpy(te + 0x0C, &tx, 2);
    memcpy(te + 0x0E, &ty, 2);
    memcpy(te + 0x10, &tw, 2);
    memcpy(te + 0x12, &th, 2);
    memcpy(te + 0x1C, &t_stat, 4);
    memcpy(te + 0x20, &tts, 8);

    afpr_state_t st_ring;
    afpr_state_init(&st_ring);
    afpr_plan_mode_switch(&st_ring, AFPR_ROW_SPORTS_LOCK, &stock, &plan);
    prev_ts = 0ULL; ring_ttl = 0u;
    for (afpr_u32 tick = 0u; tick < 4u; tick++) {
        afpr_sample_t rs = make_locked_sample(7000ULL + tick * 40ULL, 0, 0, 0u, 0u, 2000u);
        rs.ring_fresh = afpr_extract_live_box_dual(trk_ring, face_ring, 1u, 0u,
                                                   &prev_ts, &ring_ttl, &rs.primary, &rs.shadow);
        CHECK(rs.ring_fresh == 1u && afpr_obs_agree(&rs.primary, &rs.shadow));
        CHECK(rs.primary.x == 430 && rs.primary.y == 332 && rs.primary.side == 64u);
        afpr_step(&st_ring, &rs, &act);
        CHECK(st_ring.fault_disarmed == 0u && st_ring.mismatch_disarms == 0u);
    }

    /* 5c. Stale ring expiry when unlocked & TTL reaches 0 -> cleanly marks both primary & shadow lost */
    ring_ttl = 0u;
    fresh = afpr_extract_live_box_dual(trk_ring, face_ring, 0u, 0u, &prev_ts, &ring_ttl, &pri, &shd);
    CHECK(fresh == 0u && pri.lost == 1u && shd.lost == 1u && afpr_obs_agree(&pri, &shd));
}

int main(void) {
    test_abi_and_presets();
    test_snapshot_preset_switching_and_exact_restore();
    test_distractor_rejection_and_pan_passthrough();
    test_foreground_walkthrough_and_hunting_suppression();
    test_safety_interlocks_and_ro_telemetry();
#if defined(__aarch64__)
    printf("TARGET=AArch64 af_pro_tune_c2_v1: %u passed, %u failed\n", g_pass, g_fail);
#else
    printf("TARGET=Host af_pro_tune_c2_v1: %u passed, %u failed\n", g_pass, g_fail);
#endif
    return (g_fail == 0u) ? 0 : 1;
}
