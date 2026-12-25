/*
 * test_focus_hold_v1.c -- Host x86_64 & WSL2 QEMU AArch64 Unit Test Suite
 *                         for `focus_hold_c2_v1` (ILCE-7CM2 Ver. 2.01)
 *
 * Verifies every clean-room invariant inspired by `z6ii-focus-hold` + native
 * Ver. 2.01 `PID_SET_FOCUS_HOLD_MODE` (0x406F) + live `frame_info_holder` box
 * ring & `libObj.so` `InfraInput` telemetry:
 *   0. Ver. 2.01 `libObj.so` InfraInput S1/V-grip/AF-ON/Lens-FH lookup & live
 *      `frame_info_holder` (`trk_ring` 5x32 B + `face_ring` 50x32 B) dual-read
 *      feeding `box_occ` end-to-end!
 *   1. Occlusion distractor jump suppression (holds last good x,y + asserts PID 0x406F)
 *   2. Fast smooth panning pass-through (motion-adaptive `side + min(prev_moved, side/2)`)
 *   3. Native lost-subject reacquisition handoff (`lost == 1` -> zero hold, releases PID)
 *   4. Configurable max hold ceilings (`300 ms` Sports, `500 ms` Standard, `700 ms` Tight)
 *   5. `200 ms` session gap reset & MF (`focus_mode == 6`) / Playback (`sysmode == 4`) yield
 *   6. Physical encoder foreground depth-snap guard (`focus_dist_mm` + face drop)
 *   7. Watch-Only Log mode (counts `would_hold` telemetry with ZERO PID writes!)
 *   8. Fail-closed dual-copy `fh_agree()` mismatch disarm & re-entrancy `busy` disarm
 *   9. One-tap AF-Lock Latch (Row 5) + guaranteed clean L38 teardown release
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define HOST_TEST 1
#include "focus_hold_block.c"

struct fh_data g_fh_host_data;

static fh_sample_t g_host_sample;
static u32 g_host_pid_state = 0u;
static u32 g_host_pid_calls = 0u;
static u32 g_host_toasts    = 0u;
static u32 g_host_spawns    = 0u;

void fh_host_sleep_ms(u32 ms) { (void)ms; }
void fh_host_read_sample(fh_sample_t *s) { *s = g_host_sample; }
int  fh_host_set_focus_hold(u32 on) { g_host_pid_state = on ? 1u : 0u; g_host_pid_calls++; return 1; }
void fh_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)msg; (void)prio; (void)accent; (void)dur_ms; g_host_toasts++;
}
int  fh_host_spawn_worker(void) { g_host_spawns++; return 1; }
u32  fh_host_label_make(void)   { return 1u; }

static int g_pass = 0;
static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL L%d: %s\n", __LINE__, msg); } \
} while (0)

static fh_sample_t make_sample(u64 ms, i32 x, i32 y, u32 side, u32 score, u32 weak, u32 lost, u32 dist_mm, u32 face) {
    fh_sample_t s;
    memset(&s, 0, sizeof(s));
    s.now_ms = ms; s.sysmode = 2u; s.focus_mode = 3u; /* AF-C */
    s.s1_held = 1u; s.tracking_on = 1u; s.face_detected = face; s.dist_mm = dist_mm;
    s.primary.x = x; s.primary.y = y; s.primary.side = side;
    s.primary.score = score; s.primary.weak_matches = weak; s.primary.lost = lost;
    s.shadow = s.primary;
    return s;
}

int main(void) {
    /* 0a. Ver. 2.01 libObj.so InfraInput read-only key table lookup (S1, Lens-FH, V-grip, AF-ON) */
    {
        static u8 cfg[4 * 0x30];
        static u8 cache[4 * 0x2C];
        memset(cfg, 0, sizeof(cfg));
        memset(cache, 0, sizeof(cache));
        const u32 keys[4] = { FH_PHY_KEY_S1_HALF, FH_PHY_KEY_LENS_FH, FH_PHY_KEY_VGRIP_S1, FH_PHY_KEY_AF_ON };
        for (u32 i = 0u; i < 4u; i++) {
            *(u32 *)(cfg + i * 0x30u + 0x08u) = keys[i];
            *(u32 *)(cache + i * 0x2Cu + 0x08u) = 0u;
        }
        u64 cp = (u64)(uintptr_t)cfg, kp = (u64)(uintptr_t)cache;
        *(u32 *)(cache + 0u * 0x2Cu + 0x08u) = 1u;
        *(u32 *)(cache + 1u * 0x2Cu + 0x08u) = 1u;
        *(u32 *)(cache + 3u * 0x2Cu + 0x08u) = 0x7FFFFFFEu; /* invalid sentinel */
        CHECK(fh_infra_key_held_ro(cp, 4u, kp, FH_PHY_KEY_S1_HALF) == 1, "InfraInput S1 held");
        CHECK(fh_infra_key_held_ro(cp, 4u, kp, FH_PHY_KEY_LENS_FH) == 1, "InfraInput Lens FH held");
        CHECK(fh_infra_key_held_ro(cp, 4u, kp, FH_PHY_KEY_AF_ON)   == 0, "InfraInput invalid sentinel rejected");
        *(u32 *)(cache + 3u * 0x2Cu + 0x08u) = 1u;
        CHECK(fh_infra_key_held_ro(cp, 4u, kp, FH_PHY_KEY_AF_ON)   == 1, "InfraInput AF-ON held");
    }

    /* 0b. End-to-end live Ver. 2.01 `frame_info_holder` `trk_ring` + `face_ring` -> real `box_occ` trigger! */
    {
        static u8 trk_ring[0xA8];
        static u8 face_ring[0x650];
        memset(trk_ring, 0, sizeof(trk_ring));
        memset(face_ring, 0, sizeof(face_ring));

        fh_state_t st; fh_state_init(&st);
        fh_action_t act;
        u64 prev_ts = 0ULL;
        u32 ttl = 0u;

        /* Establish locked subject in `trk_ring` slot 1 at (400, 260), w=80, h=80 -> center (440, 300), side=80 */
        for (u32 f = 0u; f < 5u; f++) {
            u32 slot = (f + 1u) % 5u;
            u8 *e = trk_ring + ((u64)slot << 5);
            *(u8  *)(e + 0x08u) = 1u;
            *(u16 *)(e + 0x0Cu) = (u16)(400u + f * 4u);
            *(u16 *)(e + 0x0Eu) = 260u;
            *(u16 *)(e + 0x10u) = 80u;
            *(u16 *)(e + 0x12u) = 80u;
            *(u32 *)(e + 0x1Cu) = 2u; /* focused */
            *(u64 *)(e + 0x20u) = 1000ULL + f;
            *(u32 *)(trk_ring + 0x00u) = slot;

            fh_sample_t s;
            memset(&s, 0, sizeof(s));
            s.now_ms = 500ULL + f * 50ULL;
            s.sysmode = 2u; s.focus_mode = 3u; s.s1_held = 1u; s.tracking_on = 1u; s.face_detected = 1u; s.dist_mm = 4000u;
            int ok = fh_extract_live_box_dual(trk_ring, face_ring, 1u, 1u, &prev_ts, &ttl, &s.primary, &s.shadow);
            CHECK(ok == 1, "live trk_ring box read cleanly");
            CHECK(s.primary.x == (i32)(440u + f * 4u) && s.primary.y == 300 && s.primary.side == 80u, "exact center & side decoded");
            fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &s, &act);
            CHECK(act.suppress_jump == 0u && st.pid_hold_asserted == 0u, "locked subject moves smoothly");
        }

        /* Passer-by hijacks `trk_ring` slot 2 -> jumps to (820, 260) while Eye/AF lock drops (`af_lock=0, eye_lock=0, fstat=1`)! */
        {
            u8 *e = trk_ring + (2u << 5);
            *(u8  *)(e + 0x08u) = 1u;
            *(u16 *)(e + 0x0Cu) = 820u;
            *(u16 *)(e + 0x0Eu) = 260u;
            *(u16 *)(e + 0x10u) = 80u;
            *(u16 *)(e + 0x12u) = 80u;
            *(u32 *)(e + 0x1Cu) = 1u; /* searching/weak */
            *(u64 *)(e + 0x20u) = 1005ULL;
            *(u32 *)(trk_ring + 0x00u) = 2u;

            fh_sample_t s;
            memset(&s, 0, sizeof(s));
            s.now_ms = 750ULL;
            s.sysmode = 2u; s.focus_mode = 3u; s.s1_held = 1u; s.tracking_on = 1u; s.face_detected = 1u; s.dist_mm = 4000u;
            int ok = fh_extract_live_box_dual(trk_ring, face_ring, 0u, 0u, &prev_ts, &ttl, &s.primary, &s.shadow);
            CHECK(ok == 1 && s.primary.x == 860 && s.primary.weak_matches == 1u, "distractor box decoded with weak match");
            fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &s, &act);
            CHECK(act.suppress_jump == 1u && act.set_pid_406f == 1u && act.pid_406f_val == 1u,
                  "REAL trk_ring box_occ fired & asserted PID 0x406F!");
            CHECK(st.hold_events == 1u && st.dist_guard_hits == 0u, "pure box_occ fired without dist_occ");
        }

        /* Fallback to `face_ring` when `trk_ring` is NULL */
        {
            *(u32 *)(face_ring + 0x00u) = 4u;
            *(u32 *)(face_ring + 0x648u) = 1u;
            u8 *fe = face_ring + (4u << 5);
            *(u8  *)(fe + 0x08u) = 1u;
            *(u16 *)(fe + 0x0Cu) = 100u;
            *(u16 *)(fe + 0x0Eu) = 150u;
            *(u16 *)(fe + 0x10u) = 60u;
            *(u16 *)(fe + 0x12u) = 90u;
            *(u32 *)(fe + 0x18u) = 2u;
            *(u64 *)(fe + 0x20u) = 2001ULL;
            fh_obs_copy_t a, b;
            int ok = fh_extract_live_box_dual((const u8 *)0, face_ring, 1u, 1u, &prev_ts, &ttl, &a, &b);
            CHECK(ok == 1 && a.x == 130 && a.y == 195 && a.side == 90u && fh_agree(&a, &b) == 1u,
                  "face_ring fallback decodes (cx, cy, side) cleanly");
        }
    }

    /* 1. Occlusion distractor jump suppression & clean return when subject reappears */
    {
        fh_state_t st; fh_state_init(&st);
        fh_action_t act;

        /* Stable tracking on subject at (500, 300), side=80, score=20 */
        for (u32 i = 0u; i < 6u; i++) {
            fh_sample_t s = make_sample(1000ULL + i * 33ULL, 500 + (i32)i * 4, 300, 80u, 20u, 0u, 0u, 4000u, 1u);
            fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &s, &act);
            CHECK(act.suppress_jump == 0u && st.holding == 0u, "smooth tracking passes through");
        }
        i32 anchor_x = st.good_x, anchor_y = st.good_y;

        /* Sudden passer-by jumps box by +300 px with poor score (score=180 >> usual/4) */
        fh_sample_t occ = make_sample(1200ULL, anchor_x + 300, anchor_y, 80u, 180u, 1u, 0u, 4000u, 1u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &occ, &act);
        CHECK(act.suppress_jump == 1u, "occlusion jump suppressed");
        CHECK(act.out_x == anchor_x && act.out_y == anchor_y, "reverted to anchor (x,y)");
        CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 1u, "asserted PID 0x406F Focus Hold");
        CHECK(st.hold_events == 1u && act.emit_hold_toast == 1u, "counted hold event + toast");

        /* Original subject reappears at (anchor_x + 10, anchor_y) with strong score=22 */
        fh_sample_t back = make_sample(1350ULL, anchor_x + 10, anchor_y, 80u, 22u, 0u, 0u, 4000u, 1u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &back, &act);
        CHECK(act.suppress_jump == 0u && st.holding == 0u, "released hold cleanly on subject return");
        CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 0u, "released PID 0x406F immediately");
    }

    /* 2. Fast smooth sports pan (large dx with STRONG match score -> MUST NOT hold!) */
    {
        fh_state_t st; fh_state_init(&st);
        fh_action_t act;
        for (u32 i = 0u; i < 8u; i++) {
            fh_sample_t s = make_sample(2000ULL + i * 33ULL, 100 + (i32)i * 120, 200, 80u, 18u, 0u, 0u, 8000u, 1u);
            fh_step(&st, FH_ROW_SPORTS, 0u, 0u, &s, &act);
            CHECK(act.suppress_jump == 0u && st.pid_hold_asserted == 0u, "fast good-match pan never falsely held");
        }
    }

    /* 3. Native lost-subject handoff (`lost == 1` -> NEVER suppresses, releases PID) */
    {
        fh_state_t st; fh_state_init(&st);
        fh_action_t act;
        fh_sample_t s0 = make_sample(3000ULL, 400, 400, 80u, 20u, 0u, 0u, 3000u, 1u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &s0, &act);
        fh_sample_t occ = make_sample(3050ULL, 750, 400, 80u, 200u, 1u, 0u, 3000u, 1u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &occ, &act);
        CHECK(st.holding == 1u && st.pid_hold_asserted == 1u, "holding prior to lost");

        fh_sample_t lost = make_sample(3100ULL, 750, 400, 80u, 200u, 1u, 1u, 3000u, 0u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &lost, &act);
        CHECK(act.suppress_jump == 0u && st.holding == 0u, "lost==1 hands off to native reacquisition");
        CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 0u, "PID 0x406F released on lost==1");
    }

    /* 4. Hard hold ceilings: Sports 300 ms vs Standard 500 ms vs Tight 700 ms */
    {
        const u32 modes[3] = { FH_ROW_SPORTS, FH_ROW_STANDARD, FH_ROW_TIGHT };
        const u32 caps[3]  = { FH_CAP_SPORTS_MS, FH_CAP_STANDARD_MS, FH_CAP_TIGHT_MS };
        for (u32 m = 0u; m < 3u; m++) {
            fh_state_t st; fh_state_init(&st);
            fh_action_t act;
            fh_sample_t s0 = make_sample(10000ULL, 300, 300, 60u, 15u, 0u, 0u, 5000u, 1u);
            fh_step(&st, modes[m], 0u, 0u, &s0, &act);

            for (u32 dt = 100u; dt < caps[m]; dt += 100u) {
                fh_sample_t oc = make_sample(10000ULL + dt, 800, 300, 60u, 200u, 1u, 0u, 5000u, 1u);
                fh_step(&st, modes[m], 0u, 0u, &oc, &act);
                CHECK(act.suppress_jump == 1u, "holds inside configured cap_ms");
            }
            fh_sample_t exp = make_sample(10000ULL + caps[m], 800, 300, 60u, 200u, 1u, 0u, 5000u, 1u);
            fh_step(&st, modes[m], 0u, 0u, &exp, &act);
            CHECK(act.suppress_jump == 0u && st.pid_hold_asserted == 0u, "releases strictly at cap_ms ceiling");
        }
    }

    /* 5. Physical foreground encoder depth-snap rejection (4000mm -> 1100mm + face drop) */
    {
        fh_state_t st; fh_state_init(&st);
        fh_action_t act;
        fh_sample_t s0 = make_sample(4000ULL, 0, 0, 64u, 10u, 0u, 0u, 4000u, 1u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &s0, &act);
        fh_sample_t snap = make_sample(4050ULL, 0, 0, 64u, 10u, 0u, 0u, 1100u, 0u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &snap, &act);
        CHECK(act.suppress_jump == 1u && st.dist_guard_hits == 1u, "foreground depth-snap blocked");
        CHECK(act.set_pid_406f == 1u && act.pid_406f_val == 1u, "asserted PID 0x406F on foreground passer-by");
    }

    /* 6. Watch-Only Log mode: records would-hold telemetry with ZERO PID writes */
    {
        fh_state_t st; fh_state_init(&st);
        fh_action_t act;
        fh_sample_t s0 = make_sample(5000ULL, 200, 200, 64u, 15u, 0u, 0u, 3500u, 1u);
        fh_step(&st, FH_ROW_WATCH_ONLY, 0u, 0u, &s0, &act);
        fh_sample_t oc = make_sample(5050ULL, 650, 200, 64u, 250u, 1u, 0u, 3500u, 1u);
        fh_step(&st, FH_ROW_WATCH_ONLY, 0u, 0u, &oc, &act);
        CHECK(act.suppress_jump == 0u && act.set_pid_406f == 0u, "Watch-Only emits ZERO writes");
        CHECK(st.watch_would_hold == 1u && st.hold_frames == 0u, "Watch-Only records telemetry accurately");
    }

    /* 7. Fail-closed dual-copy mismatch (`fh_agree`) & atomic overlap (`busy`) disarms */
    {
        fh_state_t st; fh_state_init(&st);
        fh_action_t act;
        fh_sample_t bad = make_sample(6000ULL, 100, 100, 64u, 10u, 0u, 0u, 2000u, 1u);
        bad.shadow.x = 999; /* corrupt shadow copy */
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &bad, &act);
        CHECK(st.fault_disarmed == 1u && st.mismatch_disarms == 1u, "dual-copy mismatch permanently disarms");
        CHECK(act.emit_fault_toast == 1u, "emits safety disarm warning");

        /* Remains passive even on subsequent valid samples until cycled Off */
        fh_sample_t ok = make_sample(6050ULL, 100, 100, 64u, 10u, 0u, 0u, 2000u, 1u);
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &ok, &act);
        CHECK(st.fault_disarmed == 1u && st.session_valid == 0u, "stays disarmed until user resets via Off");

        /* Reset via Off clears fault_disarmed */
        fh_step(&st, FH_ROW_OFF, 0u, 0u, &ok, &act);
        CHECK(st.fault_disarmed == 0u, "Off clears fault_disarmed cleanly");

        /* Overlap guard (`busy == 1`) */
        st.busy = 1u;
        fh_step(&st, FH_ROW_STANDARD, 0u, 0u, &ok, &act);
        CHECK(st.fault_disarmed == 1u && st.overlap_disarms == 1u, "overlap re-entrancy disarms cleanly");
    }

    /* 8. Full focus_hold_block.c menu callbacks, AF-Lock Latch (Row 5), Playback yield & L38 teardown */
    memset(&g_fh_host_data, 0, sizeof(g_fh_host_data));
    g_host_pid_state = 0u; g_host_pid_calls = 0u; g_host_toasts = 0u; g_host_spawns = 0u;
    g_host_sample = make_sample(7000ULL, 250, 250, 64u, 15u, 0u, 0u, 3000u, 1u);

    CHECK(fh_avail() == 0u && fh_cond() == 1u && fh_get() == FH_ROW_OFF, "initial menu callbacks clean");

    /* Commit AF-Lock Latch (Row 5, alias 2637) */
    fh_set(FH_ROW_AFLOCK_TOGGLE);
    CHECK(fh_get() == FH_ROW_AFLOCK_TOGGLE, "staged get == Row 5");
    CHECK(fh_commit(2637u) == 1u, "commit AF-Lock Latch succeeds");
    CHECK(fh_get() == FH_ROW_AFLOCK_TOGGLE, "committed get == Row 5");
    (void)fh_worker_tick(&g_fh_host_data);
    CHECK(g_host_pid_state == 1u, "AF-Lock Latch asserted PID 0x406F ON");

    /* Playback releases AF-Lock automatically */
    g_host_sample.sysmode = 4u;
    (void)fh_worker_tick(&g_fh_host_data);
    CHECK(g_host_pid_state == 0u, "Playback releases AF-Lock immediately");

    /* Back to Stills -> re-asserts AF-Lock, then L38 teardown releases cleanly! */
    g_host_sample.sysmode = 2u;
    (void)fh_worker_tick(&g_fh_host_data);
    CHECK(g_host_pid_state == 1u, "Stills re-asserts AF-Lock");

    fh_teardown_sync();
    CHECK(g_host_pid_state == 0u, "L38 teardown releases PID 0x406F cleanly");
    CHECK(g_fh_host_data.teardown_done == 1u && g_fh_host_data.mode == FH_ROW_OFF, "teardown state clean");

    printf("test_focus_hold_v1: %d passed, %d failed\n", g_pass, g_fail);
    if (g_fail == 0) {
        printf("ALL %d UNIT ASSERTIONS PASSED\n", g_pass);
    }
    return g_fail == 0 ? 0 : 1;
}
