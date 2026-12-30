/*
 * auto_recog_core.h -- Clean-Room Auto 6-Subject Recognition Switcher Core FSM
 *                      (`auto_recog_c2_v1`, ILCE-7CM2 Ver. 2.01)
 *
 * Pure integer, freestanding, zero-allocation, zero-FP state machine for:
 *   - Cycling across Sony's built-in AI Processing Unit recognition targets
 *     via Ver. 2.01 `PID_SET_DETECTION_TARGET_MODE` (0x4103, `appFw:0x034CC188`,
 *     monotonic `sub_id` via `appFw:0x0352D794`, enum map `appFw:0x03524E28`)
 *     + 0-NVRAM volatile `appFw` PRM `0x68C` (`0x07E70A30`) & OSD observer sync:
 *       0 = Human       (CP 0)
 *       1 = Animal/Bird (CP 3)
 *       2 = Animal      (CP 1)
 *       3 = Bird        (CP 2)
 *       4 = Insect      (CP 4)
 *       5 = Car/Train   (CP 5)
 *       6 = Airplane    (CP 6)
 *   - Ver. 2.01 CP `AutoRecog` Audit Proof: `AutoRecogParamManager::initialize`
 *     (`cpapp:0x002B75EC`, wrapper `0x0080694C`) has 0 callers in ILCE-7CM2
 *     Ver. 2.01 `cpapp-b.bin`, leaving `[0x01522458+0xA48]==0` (`STATUS_INVALID`)
 *     so CP native `AUTO` (7) is inert. Fast AP multi-subject switching with
 *     volatile `PRM 0x68C`/`0x7C4` sync is the 100% real-silicon-working path.
 *   - Automatic Subject Recognition in AF (`PRM 0x7C4` @ `0x07E72E88`, `0=ON`,
 *     `1=OFF`, `PID 0x40E8` @ `0x034CC308`): auto-enables if user had it Off,
 *     restores exact prior value on "Off" or Level 38 teardown (0 NVRAM).
 *   - Strict Ver. 2.01 AF Lock Decode (`PRM 0x252` @ `0x07E65760`, `0x0352110C`):
 *     `0=CLEAR, 1=CMP (LOCKED ONLY), 2=FOCUSING, 3=ALERT, 4=UNFOCUSING`.
 *     Only `1=CMP` (or `eye_subject_lock` `0x07E657B0` in `1..2`, or
 *     `NID_TRACKING_STATUS` `0x07E668E8`/`0x07E81F98`, or live `frame_info_holder`
 *     ring `0x0955D6E0`) confirms subject lock -- prevents permanent false-lock
 *     on `4=UNFOCUSING`!
 *   - Mode & Recording Safety: yields immediately (0 IPC writes) in Playback
 *     (`sysmode == 4` @ `0x07E5D428`) or during active Movie REC (`0x07E54C20` /
 *     `0x07E54C38` in `{1, 2, 3}`).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef AUTO_RECOG_CORE_H
#define AUTO_RECOG_CORE_H

typedef unsigned char      ar_u8;
typedef unsigned short     ar_u16;
typedef unsigned int       ar_u32;
typedef int                ar_i32;
typedef unsigned long long ar_u64;

/* Native menu row indices (Row 0 strictly plain "Off") */
#define AR_ROW_OFF             0u
#define AR_ROW_AUTO_LIVE       1u /* Auto All (Live)  -- 6 subjects, continuous LV  */
#define AR_ROW_AUTO_S1         2u /* Auto All (S1/AF) -- 6 subjects, S1/AF-ON gated */
#define AR_ROW_WILDLIFE        3u /* People+Wildlife  -- Human/Animal/Bird/Insect   */
#define AR_ROW_VEHICLES        4u /* Vehicles Only    -- Car/Train + Airplane (LV)  */
#define AR_ROW_CYCLE_NOW       5u /* Cycle Next Now   -- one-shot immediate step    */
#define AR_NROWS               6u

/* Ver. 2.01 appFw.so `model::setting_subject_detection_t` enum values (PID 0x4103) */
#define AR_SUBJ_HUMAN          0u
#define AR_SUBJ_ANIMAL_BIRD    1u
#define AR_SUBJ_ANIMAL         2u
#define AR_SUBJ_BIRD           3u
#define AR_SUBJ_INSECT         4u
#define AR_SUBJ_CAR_TRAIN      5u
#define AR_SUBJ_AIRPLANE       6u
#define AR_SUBJ_COUNT          7u

/* Ver. 2.01 PRM 0x7C4 (`0x07E72E88`, PID 0x40E8 `0x034CC308`): Subject Recog in AF */
#define AR_FACE_AF_ON          0u
#define AR_FACE_AF_OFF         1u

/* Ver. 2.01 PRM 0x252 (`0x07E65760`, NID 0x2004 -> 0x0352110C): AF Lock status */
#define AR_AF_LOCK_CLEAR       0u
#define AR_AF_LOCK_CMP         1u /* ONLY value meaning AF locked! */
#define AR_AF_LOCK_FOCUSING    2u
#define AR_AF_LOCK_ALERT       3u
#define AR_AF_LOCK_UNFOCUSING  4u

/* Disassembly-proven Ver. 2.01 physical InfraInput key codes (appFw 0x03706E98) */
#define AR_PHY_KEY_S1_HALF     0x000001F1u /* log 0x001E UIBIZ_KEY_RELEASE_LOCK */
#define AR_PHY_KEY_VGRIP_S1    0x0F000003u /* log 0x02D6 UIBIZ_KEY_OTHER_VER_GRIP_RELEASE_LOCK */
#define AR_PHY_KEY_AF_ON       0x0F000004u /* log 0x02D7 UIBIZ_KEY_RELEASE_AFON */

/* Worker lifecycle states */
#define AR_WORKER_STOPPED      0u
#define AR_WORKER_STARTING     1u
#define AR_WORKER_RUNNING      2u

/* Timing parameters at 10 Hz worker tick (100 ms / tick) */
#define AR_TICK_MS             100u
#define AR_PRIMARY_DWELL_TICKS 8u   /* 800 ms primary dwell on pool[0] (Human / Car) in live modes */
#define AR_DWELL_TICKS         4u   /* 400 ms silent NPU probe on secondary classes */
#define AR_LOCK_CONFIRM_TICKS  2u   /* 200 ms sustained detect -> lock confirmed */
#define AR_LOSS_HYST_TICKS     15u  /* 1.5 s sustained loss before resuming scan */
#define AR_LOCK_TOAST_CD_TICKS 30u  /* 3.0 s same-subject re-lock toast cooldown */
#define AR_S1_RELEASE_GRACE    4u   /* 400 ms grace after S1 release */
#define AR_RING_FRESH_TTL      3u   /* 300 ms freshness TTL for live face/trk ring */
#define AR_MAX_POOL_LEN        6u

typedef struct ar_telemetry {
    ar_u32 sysmode;        /* 2=Stills, 3=Movie, 4=Playback (`0x07E5D428`) */
    ar_u32 rec_active;     /* non-zero while Movie REC active (`0x07E54C20`/`0x07E54C38` in 1..3) */
    ar_u32 s1_held;        /* `libObj` InfraInput physical S1 (`0x01F1` / `0x0F000003`) */
    ar_u32 af_on_held;     /* `libObj` InfraInput physical AF-ON (`0x0F000004`) */
    ar_u32 tracking_on;    /* CP `NID_TRACKING_STATUS` (`0x07E668E8` / `0x07E81F98`) */
    ar_u32 face_detected;  /* Strict AF lock (`0x07E65760==1`), eye lock (`0x07E657B0`), or live ring */
    ar_u32 current_target; /* `PID 0x4103` setting (`0x02869B74 -> 0x07E70A30`, 0..6) */
    ar_u32 face_af_mode;   /* `PRM 0x7C4` Subject Recog in AF (`0x07E72E88`: 0=ON, 1=OFF) */
} ar_telemetry_t;

typedef struct ar_fsm {
    ar_u32 active_mode;
    ar_u32 saved_valid;
    ar_u32 saved_target;
    ar_u32 saved_face_af_valid;
    ar_u32 saved_face_af_mode;
    ar_u32 face_af_forced_on;
    ar_u32 pool_idx;
    ar_u32 commanded_target;
    ar_u32 dwell_ticks;
    ar_u32 detect_streak;
    ar_u32 loss_streak;
    ar_u32 locked;
    ar_u8  s1_grace_ticks;
    ar_u8  last_lock_subj;
    ar_u16 lock_toast_cd;
    ar_u32 power_saving;
    ar_u32 total_switches;
    ar_u32 total_locks;
    ar_u32 total_power_saves;
} ar_fsm_t;

typedef struct ar_actions {
    ar_u32 do_set_target;
    ar_u32 new_target;
    ar_u32 do_set_face_af;
    ar_u32 new_face_af;
    ar_u32 do_toast_subject;
    ar_u32 toast_is_lock;
    ar_u32 do_restore_done;
} ar_actions_t;

/* Strict Ver. 2.01 PRM 0x252 AF Lock decoder (ONLY 1=CMP means locked; 4=UNFOCUSING is NOT locked!) */
static inline ar_u32 ar_af_lock_is_locked(ar_u32 af_lock_status) {
    return (af_lock_status == AR_AF_LOCK_CMP) ? 1u : 0u;
}

/* Ver. 2.01 0-NVRAM volatile PRM dual-u32 write (matches appFw:0x027765AC+0x027765C4 & 0x0277900C:
 * writes ONLY plain u32 at val_off and plain u32 at meta_off+0; NEVER dereferences meta_off+8!). */
static inline void ar_prm_write_pair_u32(volatile ar_u32 *val_slot, volatile ar_u32 *shadow_slot, ar_u32 val) {
    if (val_slot)    *val_slot    = val;
    if (shadow_slot) *shadow_slot = val;
}

/* Pure read-only Ver. 2.01 libObj.so InfraInput cache lookup (mirrors 0x000CE77C + 0x000CE7D0) */
static inline int ar_infra_status_valid(ar_u32 status) {
    /* Exact Ver. 2.01 validity predicate (libObj 0x000D0C70 / 0x000CE924): rejects 0x7ffffffc..0x7fffffff */
    return ((status + 0x80000004u) > 3u) ? 1 : 0;
}

static inline int ar_infra_key_held_ro(ar_u64 cfg_tbl, ar_u32 n_keys, ar_u64 cache_tbl, ar_u32 key_code) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0;
    ar_i32 lo = 0;
    ar_i32 hi = (ar_i32)n_keys - 1;
    while (lo <= hi) {
        ar_i32 mid = lo + ((hi - lo) >> 1);
        ar_u32 kc = *(const volatile ar_u32 *)(cfg_tbl + (ar_u64)(ar_u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            ar_u32 st = *(const volatile ar_u32 *)(cache_tbl + (ar_u64)(ar_u32)mid * 0x2CULL + 0x08ULL);
            return (ar_infra_status_valid(st) && st == 1u) ? 1 : 0;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

/* Pure read-only parser for Ver. 2.01 `frame_info_holder` `trk_ring` (5x32 B) & `face_ring` (50x32 B).
 * Verified @ appFw:0x035A7088: writes status byte to `e+0x09` and valid=1 to `e+0x08`, w/h at `+0x10/+0x12`, ts at `+0x20`. */
static inline ar_u32 ar_check_ring_box_fresh(const volatile ar_u8 *trk_ring,
                                             const volatile ar_u8 *face_ring,
                                             ar_u64 *io_prev_trk_ts,
                                             ar_u32 *io_trk_ttl,
                                             ar_u64 *io_prev_face_ts,
                                             ar_u32 *io_face_ttl) {
    ar_u32 trk_fresh = 0u;
    if (trk_ring) {
        ar_u32 idx = *(const volatile ar_u32 *)(trk_ring + 0x00u);
        if (idx < 5u) {
            const volatile ar_u8 *e = trk_ring + ((ar_u64)idx << 5);
            ar_u8  valid  = *(const volatile ar_u8  *)(e + 0x08u);
            ar_u8  status = *(const volatile ar_u8  *)(e + 0x09u);
            ar_u16 w      = *(const volatile ar_u16 *)(e + 0x10u);
            ar_u16 h      = *(const volatile ar_u16 *)(e + 0x12u);
            ar_u64 ts     = *(const volatile ar_u64 *)(e + 0x20u);
            if ((valid == 1u || status != 0u) && w > 0u && h > 0u) {
                if (ts != *io_prev_trk_ts) {
                    *io_prev_trk_ts = ts;
                    *io_trk_ttl     = AR_RING_FRESH_TTL;
                }
                trk_fresh = (*io_trk_ttl > 0u) ? 1u : 0u;
            }
        }
    }
    if (!trk_fresh && *io_trk_ttl > 0u) (*io_trk_ttl)--;
    if (trk_fresh && *io_trk_ttl > 0u) {
        if (*io_trk_ttl > 1u) (*io_trk_ttl)--;
        else *io_trk_ttl = 0u;
    }

    ar_u32 face_fresh = 0u;
    if (face_ring) {
        ar_u32 fidx = *(const volatile ar_u32 *)(face_ring + 0x00u);
        ar_u32 fcnt = *(const volatile ar_u32 *)(face_ring + 0x648u);
        if (fidx < 50u && fcnt > 0u && fcnt <= 50u) {
            const volatile ar_u8 *e = face_ring + ((ar_u64)fidx << 5);
            ar_u8  valid  = *(const volatile ar_u8  *)(e + 0x08u);
            ar_u8  status = *(const volatile ar_u8  *)(e + 0x09u);
            ar_u16 w      = *(const volatile ar_u16 *)(e + 0x10u);
            ar_u16 h      = *(const volatile ar_u16 *)(e + 0x12u);
            ar_u64 ts     = *(const volatile ar_u64 *)(e + 0x20u);
            if ((valid == 1u || status != 0u) && w > 0u && h > 0u) {
                if (ts != *io_prev_face_ts) {
                    *io_prev_face_ts = ts;
                    *io_face_ttl     = AR_RING_FRESH_TTL;
                }
                face_fresh = (*io_face_ttl > 0u) ? 1u : 0u;
            }
        }
    }
    if (!face_fresh && *io_face_ttl > 0u) (*io_face_ttl)--;
    if (face_fresh && *io_face_ttl > 0u) {
        if (*io_face_ttl > 1u) (*io_face_ttl)--;
        else *io_face_ttl = 0u;
    }

    return (trk_fresh || face_fresh) ? 1u : 0u;
}

static inline void ar_fsm_init(ar_fsm_t *f) {
    if (!f) return;
    f->active_mode         = AR_ROW_OFF;
    f->saved_valid         = 0u;
    f->saved_target        = AR_SUBJ_HUMAN;
    f->saved_face_af_valid = 0u;
    f->saved_face_af_mode  = AR_FACE_AF_ON;
    f->face_af_forced_on   = 0u;
    f->pool_idx            = 0u;
    f->commanded_target    = 0xFFu;
    f->dwell_ticks         = 0u;
    f->detect_streak       = 0u;
    f->loss_streak         = 0u;
    f->locked              = 0u;
    f->s1_grace_ticks      = 0u;
    f->last_lock_subj      = 0xFFu;
    f->lock_toast_cd       = 0u;
    f->power_saving        = 0u;
    f->total_switches      = 0u;
    f->total_locks         = 0u;
    f->total_power_saves   = 0u;
}

static inline ar_u32 ar_clamp_subj(ar_u32 s) {
    return (s < AR_SUBJ_COUNT) ? s : AR_SUBJ_HUMAN;
}

static inline ar_u32 ar_get_pool(ar_u32 mode, ar_u32 pool[AR_MAX_POOL_LEN]) {
    if (mode == AR_ROW_AUTO_LIVE || mode == AR_ROW_AUTO_S1) {
        /* Street-first high-hit rotation: Human -> Car/Train -> Animal -> Bird -> Airplane -> Insect */
        pool[0] = AR_SUBJ_HUMAN;
        pool[1] = AR_SUBJ_CAR_TRAIN;
        pool[2] = AR_SUBJ_ANIMAL;
        pool[3] = AR_SUBJ_BIRD;
        pool[4] = AR_SUBJ_AIRPLANE;
        pool[5] = AR_SUBJ_INSECT;
        return 6u;
    }
    if (mode == AR_ROW_WILDLIFE) {
        pool[0] = AR_SUBJ_HUMAN;
        pool[1] = AR_SUBJ_ANIMAL_BIRD;
        pool[2] = AR_SUBJ_ANIMAL;
        pool[3] = AR_SUBJ_BIRD;
        pool[4] = AR_SUBJ_INSECT;
        return 5u;
    }
    if (mode == AR_ROW_VEHICLES) {
        pool[0] = AR_SUBJ_CAR_TRAIN;
        pool[1] = AR_SUBJ_AIRPLANE;
        return 2u;
    }
    pool[0] = AR_SUBJ_HUMAN;
    return 0u;
}

static inline ar_u32 ar_mode_uses_s1_powersave(ar_u32 mode) {
    /* Only explicit `Auto All (S1/AF)` gates on S1/AF-ON; Live, Wildlife, and Vehicles scan live! */
    return (mode == AR_ROW_AUTO_S1) ? 1u : 0u;
}

static inline ar_u32 ar_find_in_pool(const ar_u32 *pool, ar_u32 len, ar_u32 subj) {
    for (ar_u32 i = 0u; i < len; i++) {
        if (pool[i] == subj) return i;
    }
    return 0u;
}

/* Ver. 2.01 appFw -> CP enum map (disassembled @ appFw.so:0x03524E28). */
static inline ar_u32 ar_app_to_cp_enum(ar_u32 app_enum) {
    switch (app_enum) {
        case AR_SUBJ_HUMAN:       return 0u;
        case AR_SUBJ_ANIMAL_BIRD: return 3u;
        case AR_SUBJ_ANIMAL:      return 1u;
        case AR_SUBJ_BIRD:        return 2u;
        case AR_SUBJ_INSECT:      return 4u;
        case AR_SUBJ_CAR_TRAIN:   return 5u;
        case AR_SUBJ_AIRPLANE:    return 6u;
        default:                  return 0u;
    }
}

static inline void ar_fsm_step(ar_fsm_t *f,
                               ar_u32 want_mode,
                               ar_u32 manual_step_req,
                               ar_u32 shutdown,
                               const ar_telemetry_t *tel,
                               ar_actions_t *act) {
    act->do_set_target    = 0u;
    act->new_target       = 0u;
    act->do_set_face_af   = 0u;
    act->new_face_af      = AR_FACE_AF_ON;
    act->do_toast_subject = 0u;
    act->toast_is_lock    = 0u;
    act->do_restore_done  = 0u;

    if (!f || !tel) return;

    ar_u32 cur_subj = ar_clamp_subj(tel->current_target);
    ar_u32 eff_mode = (shutdown != 0u) ? AR_ROW_OFF : want_mode;
    if (eff_mode >= AR_ROW_CYCLE_NOW) {
        eff_mode = f->active_mode;
    }

    if (eff_mode == AR_ROW_OFF) {
        f->active_mode    = AR_ROW_OFF;
        f->locked         = 0u;
        f->detect_streak  = 0u;
        f->loss_streak    = 0u;
        f->dwell_ticks    = 0u;
        f->s1_grace_ticks = 0u;
        f->power_saving   = 0u;

        if (f->saved_valid != 0u) {
            ar_u32 restore_t = ar_clamp_subj(f->saved_target);
            if ((f->commanded_target != 0xFFu && f->commanded_target != restore_t) ||
                cur_subj != restore_t) {
                act->do_set_target = 1u;
                act->new_target    = restore_t;
            }
            f->saved_valid       = 0u;
            f->commanded_target  = 0xFFu;
            act->do_restore_done = 1u;
        }
        if (f->saved_face_af_valid != 0u) {
            if (f->face_af_forced_on != 0u && f->saved_face_af_mode != AR_FACE_AF_ON) {
                act->do_set_face_af = 1u;
                act->new_face_af    = f->saved_face_af_mode;
            }
            f->saved_face_af_valid = 0u;
            f->face_af_forced_on   = 0u;
            act->do_restore_done   = 1u;
        }
        return;
    }

    if (f->active_mode != eff_mode) {
        if (f->saved_valid == 0u) {
            f->saved_target = cur_subj;
            f->saved_valid  = 1u;
        }
        if (f->saved_face_af_valid == 0u) {
            f->saved_face_af_mode  = tel->face_af_mode;
            f->saved_face_af_valid = 1u;
        }
        f->active_mode      = eff_mode;
        ar_u32 pool[AR_MAX_POOL_LEN];
        ar_u32 plen = ar_get_pool(eff_mode, pool);
        f->pool_idx         = ar_find_in_pool(pool, plen, cur_subj);
        f->commanded_target = 0xFFu; /* Force immediate switch if cur_subj is outside new pool */
        f->dwell_ticks      = 0u;
        f->detect_streak    = 0u;
        f->loss_streak      = 0u;
        f->locked           = 0u;
        f->s1_grace_ticks   = 0u;
        f->power_saving     = 0u;
    }

    /* Safety yield in Playback or active Movie REC */
    if (tel->sysmode == 4u || tel->rec_active != 0u) {
        f->power_saving = 1u;
        return;
    }

    /* Ensure Sony Subject Recognition in AF (`PRM 0x7C4`) is ON (`0`) while active! */
    if (tel->face_af_mode != AR_FACE_AF_ON) {
        f->face_af_forced_on = 1u;
        act->do_set_face_af  = 1u;
        act->new_face_af     = AR_FACE_AF_ON;
    }

    ar_u32 pool[AR_MAX_POOL_LEN];
    ar_u32 plen = ar_get_pool(f->active_mode, pool);
    if (plen == 0u) return;

    if (manual_step_req != 0u) {
        f->pool_idx         = (f->pool_idx + 1u) % plen;
        ar_u32 nxt          = pool[f->pool_idx];
        f->commanded_target = nxt;
        f->dwell_ticks      = 0u;
        f->detect_streak    = 0u;
        f->loss_streak      = 0u;
        f->locked           = 0u;
        f->power_saving     = 0u;
        f->total_switches++;
        act->do_set_target    = 1u;
        act->new_target       = nxt;
        act->do_toast_subject = 1u;
        act->toast_is_lock    = 0u;
        return;
    }

    if (f->lock_toast_cd > 0u) {
        f->lock_toast_cd--;
    }

    ar_u32 s1_save_mode = ar_mode_uses_s1_powersave(f->active_mode);
    ar_u32 af_pressed   = (tel->s1_held != 0u || tel->af_on_held != 0u) ? 1u : 0u;
    if (s1_save_mode) {
        if (af_pressed) {
            f->s1_grace_ticks = (ar_u8)AR_S1_RELEASE_GRACE;
            f->power_saving   = 0u;
        } else {
            if (f->s1_grace_ticks > 0u) f->s1_grace_ticks--;
            f->power_saving = 1u;
            f->dwell_ticks  = 0u;
            f->total_power_saves++;
            return;
        }
    } else {
        f->power_saving = 0u;
    }

    /* Immediate pool alignment (e.g. Vehicles Only switches Human -> Car/Train on tick 0; silent, 0 spam!) */
    ar_u32 desired = pool[f->pool_idx % plen];
    if (f->commanded_target == 0xFFu && cur_subj != desired) {
        f->commanded_target = desired;
        f->dwell_ticks      = 0u;
        f->detect_streak    = 0u;
        f->loss_streak      = 0u;
        f->locked           = 0u;
        f->total_switches++;
        act->do_set_target    = 1u;
        act->new_target       = desired;
        act->do_toast_subject = 0u;
        act->toast_is_lock    = 0u;
        return;
    }

    ar_u32 detected = (tel->face_detected != 0u || tel->tracking_on != 0u) ? 1u : 0u;

    /* Wave 45.1 Shutter-Priority Freeze & Primary Snap in Live Modes (Auto All Live, Wildlife, Vehicles):
     *   - If S1 / AF-ON is held while a subject is detected or locked: FREEZE target 100% (never jump mid-press!).
     *   - If S1 / AF-ON is pressed while detected == 0 and unlocked (e.g. scanner was probing Insect/Airplane
     *     in an empty scene): IMMEDIATELY snap back to pool[0] (Human / Car) and hold while S1 stays pressed! */
    if (!s1_save_mode && af_pressed != 0u) {
        if (detected == 0u && f->locked == 0u) {
            ar_u32 prim = pool[0];
            f->pool_idx      = 0u;
            f->dwell_ticks   = 0u;
            f->detect_streak = 0u;
            f->loss_streak   = 0u;
            if (cur_subj != prim || (f->commanded_target != 0xFFu && f->commanded_target != prim)) {
                f->commanded_target   = prim;
                f->total_switches++;
                act->do_set_target    = 1u;
                act->new_target       = prim;
                act->do_toast_subject = 0u;
                act->toast_is_lock    = 0u;
            }
            return;
        }
        if (detected == 0u && f->locked != 0u) {
            /* Hold confirmed subject lock for the entire duration S1/AF-ON remains pressed! */
            f->loss_streak = 0u;
            f->dwell_ticks = 0u;
            return;
        }
    }

    if (detected) {
        f->loss_streak = 0u;
        if (f->detect_streak < 1000u) f->detect_streak++;
        if (f->locked == 0u && f->detect_streak >= AR_LOCK_CONFIRM_TICKS) {
            ar_u32 lsubj = (f->commanded_target < AR_SUBJ_COUNT) ? f->commanded_target : cur_subj;
            f->locked = 1u;
            f->total_locks++;
            act->new_target    = lsubj;
            act->toast_is_lock = 1u;
            if (f->last_lock_subj != (ar_u8)lsubj || f->lock_toast_cd == 0u) {
                act->do_toast_subject = 1u;
                f->last_lock_subj     = (ar_u8)lsubj;
                f->lock_toast_cd      = (ar_u16)AR_LOCK_TOAST_CD_TICKS;
            }
        }
        return;
    }

    f->detect_streak = 0u;
    if (f->locked != 0u) {
        if (f->loss_streak < 1000u) f->loss_streak++;
        if (f->loss_streak < AR_LOSS_HYST_TICKS) {
            return;
        }
        f->locked      = 0u;
        f->loss_streak = 0u;
        f->dwell_ticks = 0u;
        return;
    }

    ar_u32 req_dwell = (!s1_save_mode && (f->pool_idx % plen) == 0u)
        ? AR_PRIMARY_DWELL_TICKS
        : AR_DWELL_TICKS;

    f->dwell_ticks++;
    if (f->dwell_ticks >= req_dwell) {
        f->dwell_ticks      = 0u;
        f->pool_idx         = (f->pool_idx + 1u) % plen;
        ar_u32 nxt          = pool[f->pool_idx];
        f->commanded_target = nxt;
        f->total_switches++;
        act->do_set_target    = 1u;
        act->new_target       = nxt;
        act->do_toast_subject = 0u; /* Silent background scan: 0 UXMB toast spam! */
        act->toast_is_lock    = 0u;
    }
}

#endif /* AUTO_RECOG_CORE_H */
