/*
 * test_face_af_burst_v1.c -- Host x86_64 & WSL2 QEMU AArch64 Unit Tests
 *                            for Wave 37 Module 2 (`face_af_burst_c2_v1`)
 *
 * Verifies:
 *   1. Face-Only Video AF Hold state machine:
 *      - 0.5 s (Row 1) & 1.5 s (Row 2) & 1.0 s (Row 5) grace windows
 *      - Brief blink/occlusion within grace window -> zero false holds (`grace_recoveries`)
 *      - Sustained face/eye exit -> volatile PID 0x406F ON (background-hunt prevention!)
 *      - Millisecond face/eye re-entry -> instant 0-lag PID 0x406F OFF release!
 *      - Landscape / never-tracked-face safety -> NEVER engages AF-Hold without prior lock
 *      - Strict Movie-only (`sm == 3`), non-MF (`focus_mode != 6`), non-Menu guards -> guaranteed release!
 *      - Active Movie REC quiet toast filter (`UX_PRIO_INFO`, cooldown rate limit, silent release)
 *   2. RO Ver. 2.01 `frame_info_holder` `face_ring` (50x32 B) & `trk_ring` (5x32 B) reader + staleness TTL
 *   3. Smart Burst Buffer Throttle & Live Gauge state machine:
 *      - Auto peak calibration & idle format-change recalibration (JPEG -> RAW)
 *      - Soft (`<= 25%` pace / `<= 12%` guard / `>= 60%` full) & Safe (`<= 30%` / `<= 15%` / `>= 65%`) hysteresis
 *      - Hi+ step-down to Continuous Normal + zero-lockup duty pacing (NEVER hits 0 frames!)
 *      - Instant full-speed recovery restoring exact original `saved_cont_speed`
 *      - Mode-exit / Menu / Off / L38 teardown clean volatile drive restore
 *      - Live 10-segment ASCII gauge formatter (`BUF [########--] 80% ...`)
 *   4. Combined `Face-AF + Burst Both` (Row 5) mode across Movie <-> Stills transitions
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif
#include <stdio.h>
#include <string.h>

struct natv_bus;
static volatile struct natv_bus *g_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_natv_bus_ptr)

#include "face_af_burst_block.c"

struct fafb_data g_fafb_host_data;
static struct natv_bus g_mock_natv;
static u32 g_fafb_mock_sysmode = 3u;
u32 fafb_host_sysmode(void) { return g_fafb_mock_sysmode; }

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

static void put_le16(fafb_u8 *p, fafb_u16 v) { p[0] = (fafb_u8)v; p[1] = (fafb_u8)(v >> 8); }
static void put_le32(fafb_u8 *p, fafb_u32 v) {
    p[0] = (fafb_u8)v; p[1] = (fafb_u8)(v >> 8); p[2] = (fafb_u8)(v >> 16); p[3] = (fafb_u8)(v >> 24);
}
static void put_le64(fafb_u8 *p, fafb_u64 v) {
    put_le32(p, (fafb_u32)v);
    put_le32(p + 4, (fafb_u32)(v >> 32));
}

static void test_face_af_grace_05s_and_reentry(void) {
    fafb_face_state_t st;
    fafb_face_action_t act;
    fafb_face_init(&st);
    fafb_face_set_mode(&st, FAFB_ROW_FACE_05, &act);
    CHECK(act.set_focus_hold == 0u, "initial set_mode no IPC");

    fafb_face_in_t in;
    memset(&in, 0, sizeof(in));
    in.sysmode = 3u; /* Movie */
    in.focus_mode = 2u; /* AF-C */

    /* 1. Landscape (no face ever tracked) -> NEVER holds! */
    for (fafb_u64 t = 1000ULL; t <= 3000ULL; t += 20ULL) {
        in.now_ms = t;
        fafb_face_step(&st, &in, &act);
        CHECK(act.set_focus_hold == 0u && st.state == FAFB_AF_IDLE, "no face ever -> stays IDLE");
    }

    /* 2. Face enters frame -> TRACKING */
    in.now_ms = 3020ULL;
    in.eye_lock = 1u;
    in.face_box_fresh = 1u;
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_TRACKING && st.ever_tracked == 1u, "face detected -> TRACKING");

    /* 3. Brief 300 ms occlusion (< 500 ms grace) -> recovers to TRACKING with 0 holds! */
    in.eye_lock = 0u;
    in.face_box_fresh = 0u;
    for (fafb_u64 t = 3040ULL; t <= 3320ULL; t += 20ULL) {
        in.now_ms = t;
        fafb_face_step(&st, &in, &act);
        CHECK(st.state == FAFB_AF_GRACE && act.set_focus_hold == 0u, "within 0.5s grace -> GRACE, no hold");
    }
    in.now_ms = 3340ULL;
    in.eye_lock = 1u;
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_TRACKING && st.holds_engaged == 0u && st.grace_recoveries == 1u, "brief occlusion recovered");

    /* 4. Subject walks out of frame > 500 ms -> engages PID 0x406F ON (prevents background hunt!) */
    in.eye_lock = 0u;
    in.face_box_fresh = 0u;
    int engaged = 0;
    fafb_u64 engage_t = 0ULL;
    for (fafb_u64 t = 3360ULL; t <= 3900ULL; t += 20ULL) {
        in.now_ms = t;
        fafb_face_step(&st, &in, &act);
        if (act.set_focus_hold && act.focus_hold_val == 1u) {
            engaged = 1;
            engage_t = t;
            CHECK(act.toast_kind == FAFB_TOAST_AF_HOLD, "engage emits FACE-AF HOLD toast");
            break;
        }
    }
    CHECK(engaged == 1, "engaged AF-Hold after 0.5s grace");
    CHECK(engage_t == 3840ULL, "exact 500 ms threshold (3340 + 500 = 3840)");
    CHECK(st.state == FAFB_AF_HOLDING && st.pid_hold_asserted == 1u && st.bg_hunts_prevented == 1u, "state HOLDING");

    /* 5. Holding stays silent & locked while empty background continues */
    for (fafb_u64 t = 3860ULL; t <= 4860ULL; t += 20ULL) {
        in.now_ms = t;
        fafb_face_step(&st, &in, &act);
        CHECK(st.state == FAFB_AF_HOLDING && act.set_focus_hold == 0u && act.toast_kind == FAFB_TOAST_NONE, "stable hold");
    }

    /* 6. Face re-enters -> IMMEDIATE 0-lag release! */
    in.now_ms = 4880ULL;
    in.face_box_fresh = 1u;
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_TRACKING && st.pid_hold_asserted == 0u, "instant release on face re-entry");
    CHECK(act.set_focus_hold == 1u && act.focus_hold_val == 0u, "emits PID 0x406F release");
    CHECK(act.toast_kind == FAFB_TOAST_AF_RESUME && st.holds_released == 1u, "standby resume toast");
}

static void test_face_af_15s_guards_and_rec_quiet(void) {
    fafb_face_state_t st;
    fafb_face_action_t act;
    fafb_face_init(&st);
    fafb_face_set_mode(&st, FAFB_ROW_FACE_15, &act);

    fafb_face_in_t in;
    memset(&in, 0, sizeof(in));
    in.sysmode = 3u;
    in.rec_stat = 1u; /* Active Movie REC! */
    in.focus_mode = 2u;

    /* Lock face */
    in.now_ms = 10000ULL;
    in.eye_lock = 1u;
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_TRACKING, "1.5s mode tracking");

    /* Drop face for 1480 ms -> still GRACE! */
    in.eye_lock = 0u;
    for (fafb_u64 t = 10020ULL; t <= 11480ULL; t += 20ULL) {
        in.now_ms = t;
        fafb_face_step(&st, &in, &act);
        CHECK(st.state == FAFB_AF_GRACE, "1.5s mode stays GRACE until 1500 ms");
    }
    /* At 1500 ms -> HOLDING with REC quiet flag */
    in.now_ms = 11500ULL;
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_HOLDING && act.set_focus_hold == 1u && act.focus_hold_val == 1u, "1.5s engages at 1500 ms");
    CHECK(act.toast_kind == FAFB_TOAST_AF_HOLD && act.toast_quiet_rec == 1u, "REC quiet flag set");

    /* Re-entry during REC -> silent release (REC quiet filter suppresses resume toast!) */
    in.now_ms = 11600ULL;
    in.eye_lock = 1u;
    fafb_face_step(&st, &in, &act);
    CHECK(act.set_focus_hold == 1u && act.focus_hold_val == 0u && act.toast_kind == FAFB_TOAST_NONE, "REC release silent");
    CHECK(st.rec_quiet_suppressed == 1u, "REC quiet suppressed resume toast");

    /* Re-engage within REC cooldown (switch to 0.5s mode to test cooldown quickly) */
    fafb_face_set_mode(&st, FAFB_ROW_FACE_05, &act);
    in.now_ms = 11620ULL; in.eye_lock = 1u;
    fafb_face_step(&st, &in, &act);
    in.eye_lock = 0u;
    for (fafb_u64 t = 11640ULL; t <= 12120ULL; t += 20ULL) {
        in.now_ms = t;
        fafb_face_step(&st, &in, &act);
    }
    CHECK(st.state == FAFB_AF_HOLDING && act.toast_kind == FAFB_TOAST_NONE, "REC cooldown suppresses rapid repeat toast");

    /* Guard 1: Switch to Stills (sm == 2) while HOLDING -> MUST release PID 0x406F! */
    in.now_ms = 12140ULL;
    in.sysmode = 2u;
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_IDLE && st.pid_hold_asserted == 0u, "Movie exit resets IDLE");
    CHECK(act.set_focus_hold == 1u && act.focus_hold_val == 0u, "Movie exit releases PID 0x406F");

    /* Guard 2: Switch to MF (focus_mode == 6) while HOLDING -> MUST release PID 0x406F! */
    in.sysmode = 3u; in.focus_mode = 2u; in.eye_lock = 1u; in.now_ms = 13000ULL;
    fafb_face_step(&st, &in, &act);
    in.eye_lock = 0u;
    for (fafb_u64 t = 13020ULL; t <= 13500ULL; t += 20ULL) { in.now_ms = t; fafb_face_step(&st, &in, &act); }
    CHECK(st.state == FAFB_AF_HOLDING, "re-engaged before MF test");
    in.now_ms = 13520ULL; in.focus_mode = 6u; /* MF */
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_IDLE && act.set_focus_hold == 1u && act.focus_hold_val == 0u, "MF guard releases PID 0x406F");

    /* Guard 3: Open Menu while HOLDING -> MUST release PID 0x406F! */
    in.focus_mode = 2u; in.eye_lock = 1u; in.now_ms = 14000ULL;
    fafb_face_step(&st, &in, &act);
    in.eye_lock = 0u;
    for (fafb_u64 t = 14020ULL; t <= 14500ULL; t += 20ULL) { in.now_ms = t; fafb_face_step(&st, &in, &act); }
    CHECK(st.state == FAFB_AF_HOLDING, "re-engaged before Menu test");
    in.now_ms = 14520ULL; in.in_menu = 1u;
    fafb_face_step(&st, &in, &act);
    CHECK(st.state == FAFB_AF_IDLE && act.set_focus_hold == 1u && act.focus_hold_val == 0u, "Menu guard releases PID 0x406F");

    /* Guard 4: Set mode Off while HOLDING -> MUST release PID 0x406F! */
    in.in_menu = 0u; in.eye_lock = 1u; in.now_ms = 15000ULL;
    fafb_face_step(&st, &in, &act);
    in.eye_lock = 0u;
    for (fafb_u64 t = 15020ULL; t <= 15500ULL; t += 20ULL) { in.now_ms = t; fafb_face_step(&st, &in, &act); }
    CHECK(st.state == FAFB_AF_HOLDING, "re-engaged before Off test");
    fafb_face_set_mode(&st, FAFB_ROW_OFF, &act);
    CHECK(st.state == FAFB_AF_IDLE && st.pid_hold_asserted == 0u && act.set_focus_hold == 1u && act.focus_hold_val == 0u, "Off releases PID 0x406F");
}

static void test_frame_info_holder_rings(void) {
    fafb_u8 face_ring[0x650];
    fafb_u8 trk_ring[0xA8];
    memset(face_ring, 0, sizeof(face_ring));
    memset(trk_ring, 0, sizeof(trk_ring));

    /* Populate valid face_ring slot 3 */
    put_le32(face_ring + 0x00u, 3u);
    put_le32(face_ring + 0x648u, 1u);
    fafb_u8 *fe = face_ring + 3u * 32u;
    fe[0x08u] = 1u;
    put_le16(fe + 0x10u, 120u);
    put_le16(fe + 0x12u, 140u);
    put_le64(fe + 0x20u, 1001ULL);

    /* Populate valid trk_ring slot 2 */
    put_le32(trk_ring + 0x00u, 2u);
    fafb_u8 *te = trk_ring + 2u * 32u;
    te[0x08u] = 1u;
    put_le16(te + 0x10u, 90u);
    put_le16(te + 0x12u, 90u);
    put_le64(te + 0x20u, 2001ULL);

    fafb_u64 p_fts = 0ULL, p_tts = 0ULL;
    fafb_u32 f_ttl = 0u, t_ttl = 0u, f_fresh = 0u, t_fresh = 0u;
    fafb_probe_rings_ro(trk_ring, face_ring, &p_fts, &f_ttl, &p_tts, &t_ttl, &f_fresh, &t_fresh);
    CHECK(f_fresh == 1u && t_fresh == 1u && f_ttl == FAFB_RING_FRESH_TTL, "fresh face & trk rings detected");

    /* Frozen timestamp expires after FAFB_RING_FRESH_TTL ticks */
    for (fafb_u32 i = 0u; i < FAFB_RING_FRESH_TTL; i++) {
        fafb_probe_rings_ro(trk_ring, face_ring, &p_fts, &f_ttl, &p_tts, &t_ttl, &f_fresh, &t_fresh);
    }
    CHECK(f_fresh == 0u && t_fresh == 0u, "stale ring timestamps expire cleanly");

    /* Invalid idx rejected safely */
    put_le32(face_ring + 0x00u, 99u);
    put_le32(trk_ring + 0x00u, 9u);
    fafb_probe_rings_ro(trk_ring, face_ring, &p_fts, &f_ttl, &p_tts, &t_ttl, &f_fresh, &t_fresh);
    CHECK(f_fresh == 0u && t_fresh == 0u, "OOB ring indices rejected");
}

static void test_burst_buffer_soft_safe_and_gauge(void) {
    fafb_burst_state_t st;
    fafb_burst_action_t act;
    fafb_burst_init(&st);
    fafb_burst_set_mode(&st, FAFB_ROW_BURST_SOFT, &act);

    fafb_burst_in_t in;
    memset(&in, 0, sizeof(in));
    in.sysmode    = 2u; /* Stills */
    in.cont_valid = 1u;
    in.drive_mode = FAFB_DRIVE_MODE_CONT; /* 1 = Continuous */
    in.cont_speed = FAFB_CONT_HI_PLUS;    /* 0 = Hi+ (Ver. 2.01 PRM 0x615) */

    /* 1. Idle calibration: camera reports 40 shots max (e.g. RAW burst) */
    in.now_ms     = 1000ULL;
    in.cont_count = 40u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.peak_shots == 40u && st.state == FAFB_BURST_IDLE && act.set_drive_ipc == 0u, "calibrated peak=40");

    /* 2. Start continuous Hi+ burst -> FULL at 32/40 = 80% */
    in.now_ms         = 1100ULL;
    in.still_shooting = 1u;
    in.still_writing  = 1u;
    in.cont_count     = 32u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_FULL && act.pct == 80u && act.emit_gauge == 1u && act.set_drive_ipc == 0u, "80% FULL, gauge emitted");
    char gbuf[40];
    fafb_format_gauge_toast(gbuf, act.pct, act.rem, act.burst_state);
    CHECK(strstr(gbuf, "BUF [########--] 80%") != NULL && strstr(gbuf, "32sh") != NULL, "80% gauge bar formatted");

    /* 3. Buffer drains to 10/40 = 25% -> enters Soft PACED, PID 0x4008 steps Hi+(0) -> Lo(3)! */
    in.now_ms     = 2000ULL;
    in.cont_count = 10u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_PACED && st.drive_throttled == 1u, "25% enters Soft PACED");
    CHECK(act.set_drive_ipc == 1u && act.drive_mode == FAFB_DRIVE_MODE_CONT && act.cont_shooting == FAFB_CONT_LOW, "PID 0x4008 Hi+(0) -> Lo(3)");
    fafb_format_gauge_toast(gbuf, act.pct, act.rem, act.burst_state);
    CHECK(strstr(gbuf, "BUF [###-------] 25%") != NULL && strstr(gbuf, "PACED") != NULL, "25% PACED gauge");

    /* 4. Hysteresis check: recovers to 20/40 = 50% (< 60%) -> stays PACED (no flapping!) */
    in.now_ms     = 2200ULL;
    in.cont_count = 20u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_PACED && act.set_drive_ipc == 0u, "50% stays PACED (hysteresis)");

    /* 5. Drops to 4/40 = 10% (<= 12%) -> enters GUARD zero-lockup Single/Lo duty pacing! */
    in.now_ms     = 2400ULL;
    in.cont_count = 4u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_GUARD && st.duty_paused == 1u, "10% enters GUARD");
    CHECK(act.set_drive_ipc == 1u && act.drive_mode == FAFB_DRIVE_MODE_SINGLE, "GUARD triggers Single(0) breathe pulse");
    fafb_format_gauge_toast(gbuf, act.pct, act.rem, act.burst_state);
    CHECK(strstr(gbuf, "BUF [#---------] 10%") != NULL && strstr(gbuf, "GUARD") != NULL, "10% GUARD gauge");

    /* After 180 ms breathe -> alternates back to Continuous Lo(3) shoot pulse (never locks up!) */
    int saw_shoot_pulse = 0;
    for (fafb_u64 t = 2420ULL; t <= 2620ULL; t += 20ULL) {
        in.now_ms = t;
        fafb_burst_step(&st, &in, &act);
        if (act.set_drive_ipc && act.drive_mode == FAFB_DRIVE_MODE_CONT && act.cont_shooting == FAFB_CONT_LOW) {
            saw_shoot_pulse = 1;
        }
    }
    CHECK(saw_shoot_pulse == 1, "GUARD alternates back to Continuous Lo(3) shoot pulse after breathe");

    /* 6. Recovers to 24/40 = 60% -> INSTANT full speed restore to saved Hi+(0)! */
    in.now_ms     = 3000ULL;
    in.cont_count = 24u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_FULL && st.drive_throttled == 0u, "60% recovers to FULL");
    CHECK(act.set_drive_ipc == 1u && act.drive_mode == FAFB_DRIVE_MODE_CONT && act.cont_shooting == FAFB_CONT_HI_PLUS, "restored exact saved Hi+(0)");
    CHECK(st.recoveries == 1u, "recovery counter incremented");

    /* 7. Safe mode thresholds with Hi(1): 30% paces to Lo(3), 60% stays paced, 65% restores Hi(1)! */
    fafb_burst_set_mode(&st, FAFB_ROW_BURST_SAFE, &act);
    st.saved_speed_valid = 0u;
    in.cont_speed = FAFB_CONT_HI; /* 1 = Hi */
    in.now_ms = 4000ULL; in.cont_count = 12u; /* 12/40 = 30% */
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_PACED && act.set_drive_ipc == 1u && act.cont_shooting == FAFB_CONT_LOW, "Safe mode paces Hi(1)->Lo(3) at 30%");
    in.now_ms = 4200ULL; in.cont_count = 24u; /* 60% < 65% */
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_PACED, "Safe mode stays paced at 60%");
    in.now_ms = 4400ULL; in.cont_count = 26u; /* 65% */
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_FULL && act.set_drive_ipc == 1u && act.cont_shooting == FAFB_CONT_HI, "Safe mode restores Hi(1) at 65%");

    /* 7b. Already shooting Lo(3) -> Soft PACED uses Single/Lo cadence breathing! */
    st.saved_speed_valid = 0u;
    in.cont_speed = FAFB_CONT_LOW; /* 3 = Lo */
    in.now_ms = 4600ULL; in.cont_count = 10u; /* 25% */
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_PACED && act.set_drive_ipc == 1u && act.drive_mode == FAFB_DRIVE_MODE_SINGLE, "Already Lo(3) paces via Single(0) breathe");
    in.now_ms = 4800ULL; in.cont_count = 28u; /* 70% */
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_FULL && act.set_drive_ipc == 1u && act.drive_mode == FAFB_DRIVE_MODE_CONT && act.cont_shooting == FAFB_CONT_LOW, "Already Lo(3) restores Lo(3)");

    /* 8. Mode switch to Movie while throttled -> guaranteed clean drive restore! */
    st.saved_speed_valid = 0u;
    in.cont_speed = FAFB_CONT_MID; /* 2 = Mid */
    in.now_ms = 5000ULL; in.cont_count = 10u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.drive_throttled == 1u, "throttled Mid(2) before Movie switch");
    in.now_ms = 5020ULL; in.sysmode = 3u; /* Movie */
    fafb_burst_step(&st, &in, &act);
    CHECK(st.state == FAFB_BURST_IDLE && st.drive_throttled == 0u && act.set_drive_ipc == 1u && act.cont_shooting == FAFB_CONT_MID, "Movie exit restores saved Mid(2)");

    /* 9. Single-Shooting (drive_mode == 0) & Self-Timer (3) guard: NEVER fires PID 0x4008! */
    in.sysmode = 2u; in.still_shooting = 1u; in.still_writing = 1u;
    in.drive_mode = FAFB_DRIVE_MODE_SINGLE; /* 0 = Single Shooting */
    in.cont_count = 4u; /* 10% */
    in.now_ms = 5500ULL;
    fafb_burst_step(&st, &in, &act);
    CHECK(act.set_drive_ipc == 0u && st.drive_throttled == 0u && act.emit_gauge == 1u, "Single mode: 0 IPCs, RO gauge only");
    in.drive_mode = 3u; /* Self-Timer */
    in.now_ms = 5700ULL;
    fafb_burst_step(&st, &in, &act);
    CHECK(act.set_drive_ipc == 0u && st.drive_throttled == 0u, "Self-Timer: 0 IPCs");

    /* Switching drive_mode 1 -> 0 mid-throttle restores saved Hi+(0) cleanly */
    in.drive_mode = FAFB_DRIVE_MODE_CONT; in.cont_speed = FAFB_CONT_HI_PLUS; in.cont_count = 10u; in.now_ms = 5800ULL;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.drive_throttled == 1u, "re-throttled Hi+(0) in Continuous");
    in.drive_mode = FAFB_DRIVE_MODE_SINGLE; in.now_ms = 5820ULL;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.drive_throttled == 0u && act.set_drive_ipc == 1u && act.cont_shooting == FAFB_CONT_HI_PLUS, "Continuous->Single restores Hi+(0)");

    /* 10. Idle recalibration when format switches from JPEG (100sh) -> RAW (30sh) */
    fafb_burst_init(&st);
    fafb_burst_set_mode(&st, FAFB_ROW_BURST_SOFT, &act);
    in.sysmode = 2u; in.still_shooting = 0u; in.still_writing = 0u; in.drive_mode = FAFB_DRIVE_MODE_CONT;
    in.now_ms = 6000ULL; in.cont_count = 100u;
    fafb_burst_step(&st, &in, &act);
    CHECK(st.peak_shots == 100u, "peak=100 JPEG");
    in.cont_count = 30u;
    for (fafb_u32 k = 0u; k < FAFB_PEAK_RECAL_TICKS + 2u; k++) {
        in.now_ms = 6020ULL + (fafb_u64)k * 20ULL;
        fafb_burst_step(&st, &in, &act);
    }
    CHECK(st.peak_shots == 30u, "idle recalibrated peak -> 30 RAW");
}

static void test_both_mode_switch(void) {
    fafb_face_state_t fs;
    fafb_burst_state_t bs;
    fafb_face_action_t fa;
    fafb_burst_action_t ba;
    fafb_face_init(&fs);
    fafb_burst_init(&bs);
    fafb_face_set_mode(&fs, FAFB_ROW_BOTH, &fa);
    fafb_burst_set_mode(&bs, FAFB_ROW_BOTH, &ba);

    CHECK(fafb_mode_has_face(FAFB_ROW_BOTH) == 1u && fafb_mode_has_burst(FAFB_ROW_BOTH) == 1u, "BOTH enables both engines");
    CHECK(fafb_grace_ms_for_mode(FAFB_ROW_BOTH) == 1000u, "BOTH grace is 1.0s");

    /* Movie mode: Face-AF holds at 1.0s, Burst stays IDLE */
    fafb_face_in_t fi; memset(&fi, 0, sizeof(fi));
    fafb_burst_in_t bi; memset(&bi, 0, sizeof(bi));
    fi.sysmode = 3u; fi.focus_mode = 2u; fi.eye_lock = 1u; fi.now_ms = 1000ULL;
    bi.sysmode = 3u; bi.cont_valid = 1u; bi.cont_count = 5u; bi.now_ms = 1000ULL;
    fafb_face_step(&fs, &fi, &fa);
    fafb_burst_step(&bs, &bi, &ba);
    CHECK(fs.state == FAFB_AF_TRACKING && bs.state == FAFB_BURST_IDLE, "BOTH Movie: Face tracking, Burst idle");

    fi.eye_lock = 0u;
    for (fafb_u64 t = 1020ULL; t <= 2000ULL; t += 20ULL) {
        fi.now_ms = t; bi.now_ms = t;
        fafb_face_step(&fs, &fi, &fa);
        fafb_burst_step(&bs, &bi, &ba);
    }
    CHECK(fs.state == FAFB_AF_HOLDING && bs.state == FAFB_BURST_IDLE, "BOTH Movie: Face holding @ 1.0s, Burst idle");

    /* Flip dial to Stills -> Face-AF IMMEDIATELY releases, Burst engages on low buffer! */
    fi.sysmode = 2u; fi.now_ms = 2020ULL;
    bi.sysmode = 2u; bi.now_ms = 2020ULL; bi.still_shooting = 1u; bi.drive_mode = FAFB_DRIVE_MODE_CONT;
    bi.cont_count = 8u; bi.cont_speed = FAFB_CONT_HI; /* 1 = Hi */
    fafb_face_step(&fs, &fi, &fa);
    fafb_burst_step(&bs, &bi, &ba);
    CHECK(fs.state == FAFB_AF_IDLE && fa.set_focus_hold == 1u && fa.focus_hold_val == 0u, "BOTH->Stills releases Face-AF");
    CHECK(bs.state == FAFB_BURST_PACED && ba.set_drive_ipc == 1u && ba.cont_shooting == FAFB_CONT_LOW, "BOTH->Stills paces Hi(1)->Lo(3)");

    /* Set Off -> cleanly restores saved Hi(1) */
    fafb_burst_set_mode(&bs, FAFB_ROW_OFF, &ba);
    CHECK(ba.set_drive_ipc == 1u && ba.drive_mode == FAFB_DRIVE_MODE_CONT && ba.cont_shooting == FAFB_CONT_HI && bs.drive_throttled == 0u, "Off restores saved Hi(1)");
}

static int fafb_find_pill(const struct natv_bus *bus, fafb_u32 src_id) {
    for (fafb_u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (bus->pills[i].seq != 0u && bus->pills[i].src_id == src_id) return (int)i;
    }
    return -1;
}

static int fafb_is_pure_ascii_pill(const char *s) {
    if (!s || s[0] == '\0') return 0;
    size_t n = strlen(s);
    if (n == 0u || n >= NATV_PILL_TEXT_CAP) return 0;
    for (size_t i = 0u; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c > 0x7Eu) return 0;
    }
    return 1;
}

static void test_natv_face_af_burst_pills(void) {
    memset(&g_fafb_host_data, 0, sizeof(g_fafb_host_data));
    memset(&g_mock_natv, 0, sizeof(g_mock_natv));
    g_natv_bus_ptr = &g_mock_natv;
    g_fafb_mock_sysmode = 3u; /* Movie */

    CHECK(natv_discover_bus(0ULL) == &g_mock_natv, "NATV_HOST_BUS_PTR resolves mock bus");
    CHECK(fafb_avail() == 0u && fafb_cond() == 1u && fafb_get() == FAFB_ROW_OFF, "initial callbacks");

    /* 1. Burst formatter bounds & pure 7-bit ASCII <= 19 chars */
    char pbuf[NATV_PILL_TEXT_CAP];
    fafb_format_burst_pill(pbuf, 0u);   CHECK(fafb_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "BURST 0%") == 0,   "BURST 0%");
    fafb_format_burst_pill(pbuf, 9u);   CHECK(fafb_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "BURST 9%") == 0,   "BURST 9%");
    fafb_format_burst_pill(pbuf, 78u);  CHECK(fafb_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "BURST 78%") == 0,  "BURST 78%");
    fafb_format_burst_pill(pbuf, 100u); CHECK(fafb_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "BURST 100%") == 0, "BURST 100%");
    fafb_format_burst_pill(pbuf, 150u); CHECK(fafb_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "BURST 100%") == 0, "BURST clamp 100%");

    /* 2. Face-Only AF commit (Row 1 / Row 2) -> 'FACE HOLD' CYAN SHOW_REC, 0 modal cards */
    CHECK(fafb_commit(FAFB_ALIASES[FAFB_ROW_FACE_05]) == 1u, "commit Row 1 Face-Only AF");
    int sl = fafb_find_pill(&g_mock_natv, NATV_SRC_FACE_AF);
    CHECK(sl >= 0 && g_mock_natv.card.seq == 0u, "Row 1 publishes passive pill only (no modal card)");
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "FACE HOLD") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_CYAN &&
          g_mock_natv.pills[sl].flags == NATV_PF_SHOW_REC &&
          g_mock_natv.pills[sl].prog_cur == 0u && g_mock_natv.pills[sl].prog_max == 0u,
          "Row 1 pill exact CYAN + SHOW_REC + 'FACE HOLD'");

    /* 3. Burst Throttle commit (Row 3) -> 'BURST 100%' GOLD SHOW_REC|SHOW_PROG, then live buffer % */
    g_fafb_mock_sysmode = 2u; /* Stills */
    CHECK(fafb_commit(FAFB_ALIASES[FAFB_ROW_BURST_SOFT]) == 1u, "commit Row 3 Burst Soft");
    sl = fafb_find_pill(&g_mock_natv, NATV_SRC_FACE_AF);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "BURST 100%") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_GOLD &&
          g_mock_natv.pills[sl].flags == (NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG) &&
          g_mock_natv.pills[sl].prog_cur == 100u && g_mock_natv.pills[sl].prog_max == 100u,
          "Row 3 initial burst pill GOLD 100/100");

    /* Live burst drain: 78% FULL (GOLD) -> 25% PACED (WARN) -> 10% GUARD (WARN) -> 65% recovery (GOLD) */
    fafb_u32 q1 = fafb_natv_sync_pill(0ULL, FAFB_ROW_BURST_SOFT, 2u, FAFB_BURST_FULL, 78u);
    CHECK(q1 > 0u && strcmp(g_mock_natv.pills[sl].text, "BURST 78%") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_GOLD &&
          g_mock_natv.pills[sl].prog_cur == 78u && g_mock_natv.pills[sl].prog_max == 100u,
          "78% active burst pill GOLD + 78/100");
    fafb_u32 q2 = fafb_natv_sync_pill(0ULL, FAFB_ROW_BURST_SOFT, 2u, FAFB_BURST_PACED, 25u);
    CHECK(q2 > q1 && strcmp(g_mock_natv.pills[sl].text, "BURST 25%") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_WARN &&
          g_mock_natv.pills[sl].prog_cur == 25u && g_mock_natv.pills[sl].prog_max == 100u,
          "25% PACED burst pill switches to WARN + 25/100");
    fafb_u32 q3 = fafb_natv_sync_pill(0ULL, FAFB_ROW_BURST_SOFT, 2u, FAFB_BURST_GUARD, 10u);
    CHECK(q3 > q2 && strcmp(g_mock_natv.pills[sl].text, "BURST 10%") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_WARN &&
          g_mock_natv.pills[sl].prog_cur == 10u, "10% GUARD burst pill WARN + 10/100");
    fafb_u32 q4 = fafb_natv_sync_pill(0ULL, FAFB_ROW_BURST_SOFT, 2u, FAFB_BURST_FULL, 65u);
    CHECK(q4 > q3 && strcmp(g_mock_natv.pills[sl].text, "BURST 65%") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_GOLD &&
          g_mock_natv.pills[sl].prog_cur == 65u, "65% recovered burst pill returns to GOLD");

    /* 4. Combined BOTH mode (Row 5) switches cleanly between Movie 'FACE HOLD' and Stills 'BURST <pct>%' */
    g_fafb_mock_sysmode = 3u;
    CHECK(fafb_commit(FAFB_ALIASES[FAFB_ROW_BOTH]) == 1u, "commit Row 5 BOTH in Movie");
    CHECK(strcmp(g_mock_natv.pills[sl].text, "FACE HOLD") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_CYAN &&
          g_mock_natv.pills[sl].flags == NATV_PF_SHOW_REC, "BOTH in Movie shows 'FACE HOLD'");
    CHECK(fafb_natv_sync_pill(0ULL, FAFB_ROW_BOTH, 2u, FAFB_BURST_FULL, 78u) > 0u, "BOTH switches to Stills burst");
    CHECK(strcmp(g_mock_natv.pills[sl].text, "BURST 78%") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_GOLD &&
          g_mock_natv.pills[sl].flags == (NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG),
          "BOTH in Stills shows 'BURST 78%' with progress bar");

    /* 5. Row 0 Off immediately clears pill & defensive card without harming peer pills */
    CHECK(natv_publish_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO, NATV_ACCENT_TEAL,
                            NATV_PF_SHOW_REC, 0u, 0u, "LIVE 3S") > 0u, "plant peer pill");
    struct natv_card syn_card;
    natv_zero_card(&syn_card);
    syn_card.src_id = NATV_SRC_FACE_AF;
    syn_card.kind   = NATV_KIND_CARD_CENTER;
    natv_copy_str(syn_card.title, NATV_TITLE_CAP, "TEST");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card");
    CHECK(fafb_commit(FAFB_ALIASES[FAFB_ROW_OFF]) == 1u, "commit Row 0 Off");
    CHECK(fafb_find_pill(&g_mock_natv, NATV_SRC_FACE_AF) == -1 && g_mock_natv.card.seq == 0u,
          "Row 0 Off clears Face-AF/Burst pill & defensive card");
    CHECK(fafb_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO) >= 0, "Row 0 Off preserves peer pill");

    /* 6. L38 Put-Back teardown clears pill & defensive card immediately */
    g_fafb_mock_sysmode = 3u;
    CHECK(fafb_commit(FAFB_ALIASES[FAFB_ROW_FACE_15]) == 1u, "re-arm Row 2 before L38");
    CHECK(fafb_find_pill(&g_mock_natv, NATV_SRC_FACE_AF) >= 0, "Row 2 pill active before L38");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card before L38");
    g_fafb_host_data.worker_state = FAFB_WORKER_STOPPED;
    CHECK(fafb_putback() == 0u, "L38 fafb_putback succeeds");
    CHECK(fafb_find_pill(&g_mock_natv, NATV_SRC_FACE_AF) == -1 && g_mock_natv.card.seq == 0u &&
          g_fafb_host_data.mode == FAFB_ROW_OFF && g_fafb_host_data.shutdown == 1u,
          "L38 putback clears Face-AF/Burst pill & defensive card");
    CHECK(fafb_find_pill(&g_mock_natv, NATV_SRC_LIVE_PHOTO) >= 0, "L38 putback preserves peer pill");

    /* 7. Absent NATV bus (NULL) handled gracefully with 0 crashes */
    g_natv_bus_ptr = NULL;
    CHECK(fafb_commit(FAFB_ALIASES[FAFB_ROW_BURST_SAFE]) == 1u, "commit with NULL NATV bus safe");
    CHECK(fafb_putback() == 0u, "putback with NULL NATV bus safe");
}

int main(void) {
    test_face_af_grace_05s_and_reentry();
    test_face_af_15s_guards_and_rec_quiet();
    test_frame_info_holder_rings();
    test_burst_buffer_soft_safe_and_gauge();
    test_both_mode_switch();
    test_natv_face_af_burst_pills();

#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "x86_64";
#endif
    printf("TARGET=%s face_af_burst_v1: %d passed, %d failed\n", tgt, g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
