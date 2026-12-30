/*
 * test_auto_recog_v1.c -- Host x86_64 & WSL2 QEMU AArch64 Unit Test Suite
 *                         for `auto_recog_c2_v1` (ILCE-7CM2 Ver. 2.01)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define HOST_TEST 1
#include "auto_recog_block.c"

struct ar_data g_ar_host_data;

static u32 g_host_cur_target   = AR_SUBJ_HUMAN;
static u32 g_host_face_af_mode = AR_FACE_AF_ON;
static u32 g_host_sysmode      = 2u;
static u32 g_host_rec          = 0u;
static u32 g_host_s1           = 0u;
static u32 g_host_af_on        = 0u;
static u32 g_host_tracking     = 0u;
static u32 g_host_face         = 0u;
static u32 g_host_ipc_calls    = 0u;
static u32 g_host_face_af_ipcs = 0u;
static u32 g_host_last_ipc     = 0xFFu;
static u32 g_host_toasts       = 0u;
static u32 g_host_last_prio    = 99u;
static char g_host_last_toast[64];
static u32 g_host_spawns       = 0u;

void ar_host_sleep_ms(u32 ms) { (void)ms; }

void ar_host_read_telemetry(ar_telemetry_t *tel) {
    tel->sysmode        = g_host_sysmode;
    tel->rec_active     = g_host_rec;
    tel->s1_held        = g_host_s1;
    tel->af_on_held     = g_host_af_on;
    tel->tracking_on    = g_host_tracking;
    tel->face_detected  = g_host_face;
    tel->current_target = g_host_cur_target;
    tel->face_af_mode   = g_host_face_af_mode;
}

int ar_host_set_target(u32 app_enum) {
    if (app_enum >= AR_SUBJ_COUNT) return 0;
    g_host_cur_target = app_enum;
    g_host_last_ipc   = app_enum;
    g_host_ipc_calls++;
    return 1;
}

int ar_host_set_face_af_mode(u32 mode_val) {
    if (mode_val > 2u) return 0;
    g_host_face_af_mode = mode_val;
    g_host_face_af_ipcs++;
    return 1;
}

void ar_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)accent; (void)dur_ms;
    g_host_toasts++;
    g_host_last_prio = prio;
    size_t n = strlen(msg);
    if (n >= sizeof(g_host_last_toast)) n = sizeof(g_host_last_toast) - 1u;
    memcpy(g_host_last_toast, msg, n);
    g_host_last_toast[n] = '\0';
}

int ar_host_spawn_worker(void) {
    g_host_spawns++;
    return 1;
}

u32 ar_host_label_make(void) {
    return 1u;
}

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL L%d: %s\n", __LINE__, msg); } \
} while (0)

static void reset_env(void) {
    memset(&g_ar_host_data, 0, sizeof(g_ar_host_data));
    g_host_cur_target   = AR_SUBJ_HUMAN;
    g_host_face_af_mode = AR_FACE_AF_ON;
    g_host_sysmode      = 2u;
    g_host_rec          = 0u;
    g_host_s1           = 0u;
    g_host_af_on        = 0u;
    g_host_tracking     = 0u;
    g_host_face         = 0u;
    g_host_ipc_calls    = 0u;
    g_host_face_af_ipcs = 0u;
    g_host_last_ipc     = 0xFFu;
    g_host_toasts       = 0u;
    g_host_last_prio    = 99u;
    g_host_last_toast[0] = '\0';
    g_host_spawns       = 0u;
}

int main(void) {
    /* 1. Ver. 2.01 appFw -> CP enum map (proven @ appFw 0x03524E28) */
    CHECK(ar_app_to_cp_enum(AR_SUBJ_HUMAN)       == 0u, "Human -> CP 0");
    CHECK(ar_app_to_cp_enum(AR_SUBJ_ANIMAL_BIRD) == 3u, "Animal/Bird -> CP 3");
    CHECK(ar_app_to_cp_enum(AR_SUBJ_ANIMAL)      == 1u, "Animal -> CP 1");
    CHECK(ar_app_to_cp_enum(AR_SUBJ_BIRD)        == 2u, "Bird -> CP 2");
    CHECK(ar_app_to_cp_enum(AR_SUBJ_INSECT)      == 4u, "Insect -> CP 4");
    CHECK(ar_app_to_cp_enum(AR_SUBJ_CAR_TRAIN)   == 5u, "Car/Train -> CP 5");
    CHECK(ar_app_to_cp_enum(AR_SUBJ_AIRPLANE)    == 6u, "Airplane -> CP 6");

    /* 1a. Strict Ver. 2.01 PRM 0x252 AF Lock decoder (prevents false-lock on 4=UNFOCUSING!) */
    CHECK(ar_af_lock_is_locked(AR_AF_LOCK_CLEAR)      == 0u, "AF_LOCK 0=CLEAR is NOT locked");
    CHECK(ar_af_lock_is_locked(AR_AF_LOCK_CMP)        == 1u, "AF_LOCK 1=CMP IS locked");
    CHECK(ar_af_lock_is_locked(AR_AF_LOCK_FOCUSING)   == 0u, "AF_LOCK 2=FOCUSING is NOT locked");
    CHECK(ar_af_lock_is_locked(AR_AF_LOCK_ALERT)      == 0u, "AF_LOCK 3=ALERT is NOT locked");
    CHECK(ar_af_lock_is_locked(AR_AF_LOCK_UNFOCUSING) == 0u, "AF_LOCK 4=UNFOCUSING is NOT locked");

    /* 1a2. Ver. 2.01 PRM 0x68C / 0x7C4 volatile dual-u32 sync (NEVER dereferences meta_off+8!) */
    {
        u32 prm_mem[8];
        for (u32 i = 0u; i < 8u; i++) prm_mem[i] = 0xDEADBEEFu;
        /* val_off @ [0] (+0x00), meta_off @ [2] (+0x08); sentinel poison @ [4..7] (+0x10..+0x1c) */
        ar_prm_write_pair_u32(&prm_mem[0], &prm_mem[2], AR_SUBJ_CAR_TRAIN);
        CHECK(prm_mem[0] == AR_SUBJ_CAR_TRAIN && prm_mem[2] == AR_SUBJ_CAR_TRAIN, "writes val_off and meta_off+0 only");
        CHECK(prm_mem[1] == 0xDEADBEEFu && prm_mem[3] == 0xDEADBEEFu &&
              prm_mem[4] == 0xDEADBEEFu && prm_mem[5] == 0xDEADBEEFu &&
              prm_mem[6] == 0xDEADBEEFu && prm_mem[7] == 0xDEADBEEFu,
              "neighboring PRM words (incl. meta_off+8 and meta_off+0x10) untouched!");
    }

    /* 1b. Ver. 2.01 libObj.so InfraInput read-only key table lookup */
    {
        static u8 cfg[4 * 0x30];
        static u8 cache[4 * 0x2C];
        memset(cfg, 0, sizeof(cfg));
        memset(cache, 0, sizeof(cache));
        const u32 keys[4] = { 0x000000A7u, AR_PHY_KEY_S1_HALF, AR_PHY_KEY_VGRIP_S1, AR_PHY_KEY_AF_ON };
        for (u32 i = 0u; i < 4u; i++) {
            *(u32 *)(cfg + i * 0x30u + 0x08u) = keys[i];
            *(u32 *)(cache + i * 0x2Cu + 0x08u) = 0u;
        }
        u64 cp = (u64)(uintptr_t)cfg;
        u64 kp = (u64)(uintptr_t)cache;

        CHECK(ar_infra_key_held_ro(cp, 4u, kp, AR_PHY_KEY_S1_HALF) == 0, "S1 released");
        CHECK(ar_infra_key_held_ro(cp, 4u, kp, AR_PHY_KEY_AF_ON)   == 0, "AF-ON released");

        *(u32 *)(cache + 1u * 0x2Cu + 0x08u) = 1u;
        *(u32 *)(cache + 3u * 0x2Cu + 0x08u) = 0x7FFFFFFFu;
        CHECK(ar_infra_key_held_ro(cp, 4u, kp, AR_PHY_KEY_S1_HALF) == 1, "S1 held detected");
        CHECK(ar_infra_key_held_ro(cp, 4u, kp, AR_PHY_KEY_AF_ON)   == 0, "invalid sentinel 0x7FFFFFFF rejected");
        CHECK(ar_infra_status_valid(0x7FFFFFFCu) == 0 && ar_infra_status_valid(0x7FFFFFFFu) == 0, "all 4 sentinels rejected");
        CHECK(ar_infra_status_valid(1u) == 1 && ar_infra_status_valid(0u) == 1, "valid statuses accepted");

        *(u32 *)(cache + 2u * 0x2Cu + 0x08u) = 1u;
        *(u32 *)(cache + 3u * 0x2Cu + 0x08u) = 1u;
        CHECK(ar_infra_key_held_ro(cp, 4u, kp, AR_PHY_KEY_VGRIP_S1) == 1, "V-grip S1 held detected");
        CHECK(ar_infra_key_held_ro(cp, 4u, kp, AR_PHY_KEY_AF_ON)    == 1, "AF-ON held detected");
        CHECK(ar_infra_key_held_ro(cp, 4u, kp, 0xDEADBEEFu)         == 0, "missing key returns 0");
    }

    /* 1c. Ver. 2.01 frame_info_holder live trk_ring (0xA8 B) & face_ring (0x650 B) parser (+0x08 and +0x09!) */
    {
        static u8 trk_ring[0xA8];
        static u8 face_ring[0x650];
        memset(trk_ring, 0, sizeof(trk_ring));
        memset(face_ring, 0, sizeof(face_ring));
        u64 prev_t = 0ULL, prev_f = 0ULL;
        u32 ttl_t = 0u, ttl_f = 0u;

        CHECK(ar_check_ring_box_fresh(trk_ring, face_ring, &prev_t, &ttl_t, &prev_f, &ttl_f) == 0u, "empty rings return 0");

        /* face_ring slot 2 with status byte at +0x09 (even if +0x08 == 0 mid-write!) */
        *(u32 *)(face_ring + 0x00u) = 2u;
        *(u32 *)(face_ring + 0x648u) = 1u;
        u8 *fe = face_ring + (2u << 5);
        *(u8  *)(fe + 0x08u) = 0u;
        *(u8  *)(fe + 0x09u) = 1u;
        *(u16 *)(fe + 0x10u) = 120u;
        *(u16 *)(fe + 0x12u) = 120u;
        *(u64 *)(fe + 0x20u) = 42ULL;
        CHECK(ar_check_ring_box_fresh(trk_ring, face_ring, &prev_t, &ttl_t, &prev_f, &ttl_f) == 1u, "face_ring +0x09 status detected");
        (void)ar_check_ring_box_fresh(trk_ring, face_ring, &prev_t, &ttl_t, &prev_f, &ttl_f);
        (void)ar_check_ring_box_fresh(trk_ring, face_ring, &prev_t, &ttl_t, &prev_f, &ttl_f);
        CHECK(ar_check_ring_box_fresh(trk_ring, face_ring, &prev_t, &ttl_t, &prev_f, &ttl_f) == 0u, "stale face_ring decays to 0");

        /* trk_ring slot 3 with +0x08=1 and +0x09=2 */
        *(u32 *)(trk_ring + 0x00u) = 3u;
        u8 *te = trk_ring + (3u << 5);
        *(u8  *)(te + 0x08u) = 1u;
        *(u8  *)(te + 0x09u) = 2u;
        *(u16 *)(te + 0x10u) = 80u;
        *(u16 *)(te + 0x12u) = 90u;
        *(u64 *)(te + 0x20u) = 100ULL;
        CHECK(ar_check_ring_box_fresh(trk_ring, face_ring, &prev_t, &ttl_t, &prev_f, &ttl_f) == 1u, "fresh trk_ring box detected");
    }

    /* 2. Row 1 Auto All (Live): Silent primary Human dwell (800ms) -> probes Car/Train WITHOUT S1 & ZERO scan toast! */
    {
        ar_fsm_t fsm;
        ar_fsm_init(&fsm);
        ar_telemetry_t tel = { 2u, 0u, 0u, 0u, 0u, 0u, AR_SUBJ_HUMAN, AR_FACE_AF_ON };
        ar_actions_t act;

        for (u32 t = 0u; t < AR_PRIMARY_DWELL_TICKS - 1u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
            CHECK(act.do_set_target == 0u && act.do_toast_subject == 0u, "Live holds Human primary dwell silently");
        }
        ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
        CHECK(act.do_set_target == 1u && act.new_target == AR_SUBJ_CAR_TRAIN && act.do_toast_subject == 0u,
              "Row 1 Live silently probes Car/Train WITHOUT S1 and WITHOUT scan toast spam!");
        tel.current_target = act.new_target;

        /* Times Square taxi appears -> tracking_on=1 locks onto Car/Train after 2 ticks */
        tel.tracking_on = 1u;
        ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
        CHECK(fsm.locked == 0u && act.do_set_target == 0u, "1 tick detect holds Car/Train");
        ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
        CHECK(fsm.locked == 1u && act.do_toast_subject == 1u && act.toast_is_lock == 1u && act.new_target == AR_SUBJ_CAR_TRAIN,
              "2 ticks lock Car/Train and emit lock toast");
    }

    /* 2b. Row 2 Auto All (S1/AF): 0 IPC switches while idle; full 6-subject cycle when S1 held */
    {
        ar_fsm_t fsm;
        ar_fsm_init(&fsm);
        ar_telemetry_t tel = { 2u, 0u, 0u, 0u, 0u, 0u, AR_SUBJ_HUMAN, AR_FACE_AF_ON };
        ar_actions_t act;

        for (u32 i = 0u; i < 40u; i++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
            CHECK(act.do_set_target == 0u, "S1 power-save emits 0 IPC when idle");
        }
        CHECK(fsm.power_saving == 1u && fsm.total_power_saves == 40u && fsm.total_switches == 0u, "40 idle ticks power-saved");

        tel.s1_held = 1u;
        const u32 expect_seq[6] = {
            AR_SUBJ_CAR_TRAIN, AR_SUBJ_ANIMAL, AR_SUBJ_BIRD,
            AR_SUBJ_AIRPLANE, AR_SUBJ_INSECT, AR_SUBJ_HUMAN
        };
        for (u32 s = 0u; s < 6u; s++) {
            for (u32 t = 0u; t < AR_DWELL_TICKS - 1u; t++) {
                ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
                CHECK(act.do_set_target == 0u, "holds during NPU dwell");
            }
            ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
            CHECK(act.do_set_target == 1u && act.new_target == expect_seq[s], "exact 6-subject rotation order");
            tel.current_target = act.new_target;
        }
        CHECK(fsm.total_switches == 6u, "6 switches for full 6-subject cycle");

        tel.s1_held = 0u;
        for (u32 t = 0u; t < 20u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
            CHECK(act.do_set_target == 0u, "0 switches after S1 release");
        }
        CHECK(fsm.power_saving == 1u, "back in power-saving after S1 release");
    }

    /* 3. Anti-Flicker Hysteresis Lock & Transient Occlusion Hold */
    {
        ar_fsm_t fsm;
        ar_fsm_init(&fsm);
        ar_telemetry_t tel = { 2u, 0u, 0u, 1u, 0u, 0u, AR_SUBJ_BIRD, AR_FACE_AF_ON };
        ar_actions_t act;

        tel.face_detected = 1u;
        ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
        CHECK(fsm.locked == 0u && act.do_set_target == 0u, "1 tick detect holds without lock toast");

        ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
        CHECK(fsm.locked == 1u && fsm.total_locks == 1u && act.do_toast_subject == 1u && act.toast_is_lock == 1u,
              "2 ticks confirm subject lock");

        tel.face_detected = 0u;
        for (u32 t = 0u; t < AR_LOSS_HYST_TICKS - 1u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
            CHECK(fsm.locked == 1u && act.do_set_target == 0u, "hysteresis prevents flicker during occlusion");
        }

        tel.tracking_on = 1u;
        ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
        CHECK(fsm.locked == 1u && fsm.loss_streak == 0u, "re-detection resets hysteresis streak");

        tel.tracking_on = 0u;
        for (u32 t = 0u; t < AR_LOSS_HYST_TICKS; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
        }
        CHECK(fsm.locked == 0u, "sustained loss unlocks cleanly");
        for (u32 t = 0u; t < AR_DWELL_TICKS; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_S1, 0u, 0u, &tel, &act);
        }
        CHECK(act.do_set_target == 1u && act.new_target == AR_SUBJ_AIRPLANE, "advances Bird -> Airplane after unlock+dwell");
    }

    /* 4. Vehicles Only works LIVE without S1, enters Car/Train on tick 0, yields in PB/REC, restores target & PRM 0x7C4! */
    {
        ar_fsm_t fsm;
        ar_fsm_init(&fsm);
        ar_telemetry_t tel = { 2u, 0u, 0u, 0u, 0u, 0u, AR_SUBJ_HUMAN, AR_FACE_AF_OFF };
        ar_actions_t act;

        ar_fsm_step(&fsm, AR_ROW_VEHICLES, 0u, 0u, &tel, &act);
        CHECK(act.do_set_face_af == 1u && act.new_face_af == AR_FACE_AF_ON, "auto-enables Subject Recog in AF when user had it Off!");
        CHECK(act.do_set_target == 1u && act.new_target == AR_SUBJ_CAR_TRAIN, "Vehicles Only enters Car/Train on tick 0 WITHOUT S1!");
        tel.face_af_mode   = AR_FACE_AF_ON;
        tel.current_target = act.new_target;

        for (u32 t = 0u; t < AR_PRIMARY_DWELL_TICKS; t++) {
            ar_fsm_step(&fsm, AR_ROW_VEHICLES, 0u, 0u, &tel, &act);
        }
        CHECK(act.do_set_target == 1u && act.new_target == AR_SUBJ_AIRPLANE && act.do_toast_subject == 0u,
              "silently cycles Car/Train -> Airplane without S1");
        tel.current_target = act.new_target;

        tel.sysmode = 4u;
        for (u32 t = 0u; t < 15u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
            CHECK(act.do_set_target == 0u, "yields during Playback");
        }
        tel.sysmode = 3u;
        tel.rec_active = 1u;
        for (u32 t = 0u; t < 15u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
            CHECK(act.do_set_target == 0u, "yields during Movie REC");
        }

        tel.sysmode = 2u;
        tel.rec_active = 0u;
        ar_fsm_step(&fsm, AR_ROW_OFF, 0u, 0u, &tel, &act);
        CHECK(act.do_set_target == 1u && act.new_target == AR_SUBJ_HUMAN, "Off restores original Human target");
        CHECK(act.do_set_face_af == 1u && act.new_face_af == AR_FACE_AF_OFF, "Off restores original PRM 0x7C4=OFF");
        CHECK(act.do_restore_done == 1u && fsm.saved_valid == 0u && fsm.saved_face_af_valid == 0u, "restore flags cleared");
    }

    /* 5. Full auto_recog_block.c menu callback, UX_PRIO_ACTION toast & L38 teardown integration test */
    reset_env();
    g_host_cur_target   = AR_SUBJ_HUMAN;
    g_host_face_af_mode = AR_FACE_AF_OFF;
    CHECK(ar_avail() == 0u, "avail returns 0 (enabled)");
    CHECK(ar_cond() == 1u, "cond returns 1 (visible)");
    CHECK(ar_get() == AR_ROW_OFF, "initial get == Off");

    ar_set(AR_ROW_AUTO_LIVE);
    CHECK(ar_get() == AR_ROW_AUTO_LIVE, "staged get returns Row 1 (Auto All Live)");
    CHECK(ar_commit(612u) == 1u, "commit Auto All (Live) alias 612 succeeds");
    CHECK(g_host_spawns == 1u, "worker spawned once");
    CHECK(ar_get() == AR_ROW_AUTO_LIVE, "committed get returns Row 1");

    u32 toasts_after_commit = g_host_toasts;
    for (u32 t = 0u; t < AR_PRIMARY_DWELL_TICKS; t++) {
        (void)ar_worker_tick(&g_ar_host_data);
    }
    CHECK(g_host_face_af_mode == AR_FACE_AF_ON && g_host_face_af_ipcs == 1u, "worker auto-enabled PRM 0x7C4 via PID 0x40E8");
    CHECK(g_host_cur_target == AR_SUBJ_CAR_TRAIN, "live worker switched Human -> Car/Train via PID 0x4103");
    CHECK(g_host_ipc_calls == 1u, "1 target IPC switch issued");
    CHECK(g_host_toasts == toasts_after_commit, "ZERO background scan toast spam emitted during rotation!");

    /* Confirm lock emits UX_PRIO_ACTION 'AI · LOCKED CAR/TRAIN' */
    g_host_tracking = 1u;
    (void)ar_worker_tick(&g_ar_host_data);
    (void)ar_worker_tick(&g_ar_host_data);
    CHECK(g_host_last_prio == UX_PRIO_ACTION && strcmp(g_host_last_toast, "AI \xC2\xB7 LOCKED CAR/TRAIN") == 0,
          "emits UX_PRIO_ACTION 'AI · LOCKED CAR/TRAIN' toast");

    g_host_tracking = 0u;
    CHECK(ar_commit(616u) == 1u, "commit Cycle Next Now succeeds");
    (void)ar_worker_tick(&g_ar_host_data);
    CHECK(g_host_cur_target == AR_SUBJ_ANIMAL, "manual cycle stepped Car/Train -> Animal");
    CHECK(ar_get() == AR_ROW_CYCLE_NOW && g_ar_host_data.mode == AR_ROW_AUTO_LIVE, "mode stays Row 1 while get reflects committed Row 5");

    ar_teardown_sync();
    CHECK(g_host_cur_target == AR_SUBJ_HUMAN, "L38 teardown restores original Human target");
    CHECK(g_host_face_af_mode == AR_FACE_AF_OFF, "L38 teardown restores original Subject Recog AF Off");
    CHECK(g_ar_host_data.teardown_done == 1u, "teardown_done stamped");
    CHECK(g_ar_host_data.mode == AR_ROW_OFF, "mode reset to Off");

    /* 6. Wave 45.1 S1/AF-ON Shutter-Priority Snap-to-Human & Hold Freeze in Live Modes */
    {
        ar_fsm_t fsm;
        ar_fsm_init(&fsm);
        ar_telemetry_t tel = { 2u, 0u, 0u, 0u, 0u, 0u, AR_SUBJ_HUMAN, AR_FACE_AF_ON };
        ar_actions_t act;

        /* Advance background scan all the way to Insect (pool[5]) with detected == 0 */
        u32 total_toasts = 0u;
        for (u32 t = 0u; t < 25u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
            if (act.do_set_target) tel.current_target = act.new_target;
            if (act.do_toast_subject) total_toasts++;
        }
        CHECK(total_toasts == 0u, "W45.1 0 scan toasts across full 6-subject background sweep");
        CHECK(tel.current_target == AR_SUBJ_INSECT, "background probe reached Insect");

        /* User half-presses S1 with no insect detected -> MUST instantly snap to Human & freeze! */
        tel.s1_held = 1u;
        ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
        CHECK(act.do_set_target == 1u && act.new_target == AR_SUBJ_HUMAN && act.do_toast_subject == 0u,
              "W45.1 S1 press on empty Insect probe instantly snaps back to Human (pool[0])!");
        tel.current_target = act.new_target;

        for (u32 t = 0u; t < 30u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
            CHECK(act.do_set_target == 0u && tel.current_target == AR_SUBJ_HUMAN,
                  "W45.1 S1 hold freezes Human without jumping classes!");
        }

        /* Release S1, let Bird lock, then hold AF-ON across 30 ticks of occlusion -> MUST hold Bird! */
        tel.s1_held = 0u;
        while (tel.current_target != AR_SUBJ_BIRD) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
            if (act.do_set_target) tel.current_target = act.new_target;
        }
        tel.face_detected = 1u;
        ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
        ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
        CHECK(fsm.locked == 1u && act.do_toast_subject == 1u && act.toast_is_lock == 1u, "Bird locked");

        tel.af_on_held    = 1u;
        tel.face_detected = 0u; /* Talent/bird blinks or turns mid-burst while AF-ON held */
        for (u32 t = 0u; t < 30u; t++) {
            ar_fsm_step(&fsm, AR_ROW_AUTO_LIVE, 0u, 0u, &tel, &act);
            CHECK(fsm.locked == 1u && act.do_set_target == 0u,
                  "W45.1 AF-ON hold keeps Bird lock frozen across > 1.5s occlusion!");
        }
    }

    printf("test_auto_recog_v1: %d passed, %d failed\n", g_pass, g_fail);
    if (g_fail == 0) {
        printf("ALL %d UNIT ASSERTIONS PASSED\n", g_pass);
    }
    return g_fail == 0 ? 0 : 1;
}
