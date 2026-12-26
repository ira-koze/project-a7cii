/*
 * face_af_burst_core.h -- Wave 37 Module 2: Face-Only Video AF Hold + Smart Burst Buffer Throttle
 *                         Pure-Integer Freestanding Core FSM (`face_af_burst_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid Sony licenses, 0 FP-arith, 0 LSE, 0 ADRP):
 *   1. Face-Only Video AF Hold (Rows 1, 2, 5):
 *      - Monitors Ver. 2.01 RO `eye_subject_lock` (`0x02860878 -> 0x07E657B0`),
 *        `af_lock` (`0x02860828 -> 0x07E65760`), `track_active` (`0x02879D2C -> 0x07E81F98`),
 *        and live `infra_wrapper_veric::frame_info_holder` (`0x035A60CC / 0x035A7088 -> 0x0955D6E0`,
 *        `face_ring` 50x32 B + `trk_ring` 5x32 B via `pthread_mutex_trylock(mgr + 0x18)`).
 *      - Active ONLY in Movie mode (`SYSMODE == 3`), non-MF (`FOCUS_MODE != 6`), non-Menu.
 *      - When a tracked face/eye disappears longer than the grace window (`0.5 s` / `1.5 s` / `1.0 s`),
 *        engages volatile 0-NVRAM `PID_SET_FOCUS_HOLD_MODE` (`0x406F @ 0x034CC508 -> 0x03543E38`)
 *        to freeze focus distance and prevent background hunting; releases the millisecond a face/eye
 *        re-enters the frame, or on Movie exit / MF / Menu / Off / L38 Put-Back.
 *      - Emits calm `FACE-AF HOLD` pill respecting REC-time quiet filter (`UX_PRIO_INFO` during REC).
 *   2. Smart Burst Buffer Throttle & Live Gauge (Rows 3, 4, 5):
 *      - Monitors Ver. 2.01 RO `CONT_VALID` (`0x028600F8 -> 0x07E64888`),
 *        `CONT_COUNT` (`0x02860120 -> 0x07E648A8`, from `cont_count_proc_normal @ 0x034AD244` /
 *        `NID_CONT_COUNT_NOTIFY 0x1008`), `STILL_STAT` (`0x0285F248 -> 0x07E5D5F0` u8),
 *        `STILL_WR_S1` (`0x02861458 -> 0x07E66438`), `DRIVE_MODE` (`0x02867BE4 -> 0x07E6ECE8`),
 *        and `CONT_SPEED` (`0x028688DC -> 0x07E6F870`, `0=Hi+, 1=Hi, 2=Mid, 3=Lo`) in Stills (`sm==2`).
 *      - Auto-calibrates peak buffer capacity, renders live 10-segment gauge bar (`BUF [####------] XX%`),
 *        and softly paces continuous drive cadence via volatile 0-NVRAM `PID_SET_DRIVE_MODE`
 *        (`0x4008 @ 0x034CD108 -> 0x035427E0 -> set_drive_mode_i @ 0x0351DCA8 -> UIPC 0x90030001`)
 *        before buffer exhaustion (`<= 25%` Soft / `<= 30%` Safe), restoring instant full speed on
 *        recovery (`>= 60%` Soft / `>= 65%` Safe) or idle/exit/Off/L38.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FACE_AF_BURST_CORE_H
#define FACE_AF_BURST_CORE_H

typedef unsigned char      fafb_u8;
typedef unsigned short     fafb_u16;
typedef unsigned int       fafb_u32;
typedef int                fafb_i32;
typedef unsigned long long fafb_u64;

#define FAFB_MAGIC               0x42464146u /* 'FAFB' */
#define FAFB_VERSION             1u
#define UX_SRC_FACE_AF           46u

/* Menu rows (Row 0 strictly plain "Off") */
#define FAFB_ROW_OFF             0u
#define FAFB_ROW_FACE_05         1u /* Face-Only AF (0.5s)  */
#define FAFB_ROW_FACE_15         2u /* Face-Only AF (1.5s)  */
#define FAFB_ROW_BURST_SOFT      3u /* Burst Throttle: Soft */
#define FAFB_ROW_BURST_SAFE      4u /* Burst Throttle: Safe */
#define FAFB_ROW_BOTH            5u /* Face-AF + Burst Both */
#define FAFB_NROWS               6u

/* Face-Only AF Hold FSM states */
#define FAFB_AF_IDLE             0u
#define FAFB_AF_TRACKING         1u
#define FAFB_AF_GRACE            2u
#define FAFB_AF_HOLDING          3u

/* Smart Burst Buffer Throttle FSM states */
#define FAFB_BURST_IDLE          0u
#define FAFB_BURST_FULL          1u
#define FAFB_BURST_PACED         2u
#define FAFB_BURST_GUARD         3u

/* Timing & threshold constants */
#define FAFB_TICK_MS             20u    /* 50 Hz responsive worker */
#define FAFB_GRACE_05_MS         500u   /* Row 1: 0.5 s grace */
#define FAFB_GRACE_15_MS         1500u  /* Row 2: 1.5 s grace */
#define FAFB_GRACE_BOTH_MS       1000u  /* Row 5: 1.0 s grace */
#define FAFB_RING_FRESH_TTL      10u    /* 200 ms freshness TTL @ 50 Hz */
#define FAFB_REC_TOAST_COOLDOWN  800u   /* REC-time quiet filter cooldown */
#define FAFB_GAUGE_REFRESH_MS    200u   /* 5 Hz live buffer gauge refresh */
#define FAFB_PEAK_RECAL_TICKS    25u    /* 500 ms idle re-calibration */
#define FAFB_PEAK_DEFAULT        40u    /* safe default denominator */
#define FAFB_PEAK_MIN            8u
#define FAFB_PEAK_MAX            2000u

/* Burst headroom hysteresis (%) */
#define FAFB_SOFT_PACE_PCT       25u
#define FAFB_SOFT_GUARD_PCT      12u
#define FAFB_SOFT_RECOVER_PCT    60u
#define FAFB_SAFE_PACE_PCT       30u
#define FAFB_SAFE_GUARD_PCT      15u
#define FAFB_SAFE_RECOVER_PCT    65u

/* Cadence duty pacing (ms) when already in Normal speed or Deep Guard */
#define FAFB_PACE_SHOOT_MS       160u
#define FAFB_PACE_BREATHE_MS     100u
#define FAFB_GUARD_SHOOT_MS      100u
#define FAFB_GUARD_BREATHE_MS    180u

/* Verified Ver. 2.01 PRM_setting_menu_drive_mode (0x07E6ECE8 @ 0x018722c8..0x0187239c)
 *   0 = Single Shooting, 1 = Continuous Shooting, 3 = Self-Timer (Single), 5 = Bracket/Cont-Timer */
#define FAFB_DRIVE_MODE_SINGLE   0u
#define FAFB_DRIVE_MODE_CONT     1u

/* Verified Ver. 2.01 PRM_setting_drive_mode_cont_shooting (PRM 0x615 @ 0x07E6F870)
 * & PID_SET_DRIVE_MODE (0x4008 @ 0x034CD108 -> 0x035427E0 -> set_drive_mode_i @ 0x0351DCA8):
 *   Exact string table @ 0x05895918..0x05895948 & wire mapper @ 0x03519048 (0x04C7C850):
 *     0 = HI_PLUS (-> wire 3), 1 = HI (-> wire 0), 2 = MID (-> wire 1), 3 = LOW (-> wire 2) */
#define FAFB_CONT_HI_PLUS        0u
#define FAFB_CONT_HI             1u
#define FAFB_CONT_MID            2u
#define FAFB_CONT_LOW            3u
#define FAFB_CONT_MAX_VALID      3u

/* Error / status codes */
#define FAFB_OK                  0u
#define FAFB_ERR_NO_DLSYM        1u
#define FAFB_ERR_IPC_406F        2u
#define FAFB_ERR_IPC_4008        3u
#define FAFB_ERR_PTHREAD         4u

/* Toast action codes from FSM */
#define FAFB_TOAST_NONE          0u
#define FAFB_TOAST_AF_HOLD       1u
#define FAFB_TOAST_AF_RESUME     2u
#define FAFB_TOAST_BURST_GAUGE   3u

/* Peer HUD telemetry @ H.data + 0x0200 */
typedef struct fafb_peer_telem {
    fafb_u32 magic;            /* 'FAFB' */
    fafb_u32 version;          /* 1 */
    fafb_u32 mode;             /* FAFB_ROW_* */
    fafb_u32 af_state;         /* FAFB_AF_* */
    fafb_u32 af_holding;       /* 1 = volatile PID 0x406F ON */
    fafb_u32 burst_state;      /* FAFB_BURST_* */
    fafb_u32 burst_pct;        /* 0..100 */
    fafb_u32 burst_rem;        /* live CONT_COUNT */
    fafb_u32 burst_peak;       /* calibrated peak shots */
    fafb_u32 burst_throttled;  /* 1 = drive cadence paced */
    fafb_u32 holds_engaged;    /* Face-AF hold count */
    fafb_u32 throttle_events;  /* Burst throttle count */
    char     gauge_str[40];    /* Live ASCII gauge bar */
} fafb_peer_telem_t;

/* Face-Only Video AF Hold FSM state & I/O */
typedef struct fafb_face_in {
    fafb_u64 now_ms;
    fafb_u32 sysmode;          /* 2=Stills, 3=Movie, 4=Playback */
    fafb_u32 rec_stat;         /* 0=Standby, 1..3=Active REC */
    fafb_u32 focus_mode;       /* 6=MF */
    fafb_u32 in_menu;          /* 1=Menu open */
    fafb_u32 eye_lock;         /* Ver. 2.01 0x07E657B0 != 0 */
    fafb_u32 af_lock;          /* Ver. 2.01 0x07E65760 != 0 */
    fafb_u32 track_active;     /* Ver. 2.01 0x07E81F98 != 0 */
    fafb_u32 face_box_fresh;   /* 1=live face_ring box */
    fafb_u32 trk_box_fresh;    /* 1=live trk_ring box */
} fafb_face_in_t;

typedef struct fafb_face_state {
    fafb_u32 mode;             /* FAFB_ROW_* */
    fafb_u32 state;            /* FAFB_AF_* */
    fafb_u32 pid_hold_asserted;/* 1 = we currently assert PID 0x406F ON */
    fafb_u32 ever_tracked;     /* 1 = saw a tracked face/eye in this Movie session */
    fafb_u32 miss_ms;          /* elapsed ms since face disappeared */
    fafb_u32 hold_ms;          /* elapsed ms in current hold */
    fafb_u64 last_ms;
    fafb_u64 last_toast_ms;
    /* Telemetry */
    fafb_u32 holds_engaged;
    fafb_u32 holds_released;
    fafb_u32 bg_hunts_prevented;
    fafb_u32 grace_recoveries;
    fafb_u32 rec_quiet_suppressed;
} fafb_face_state_t;

typedef struct fafb_face_action {
    fafb_u32 set_focus_hold;   /* 1 = call PID 0x406F with focus_hold_val */
    fafb_u32 focus_hold_val;   /* 1 = engage AF-Hold, 0 = release AF-Hold */
    fafb_u32 toast_kind;       /* FAFB_TOAST_NONE / AF_HOLD / AF_RESUME */
    fafb_u32 toast_quiet_rec;  /* 1 = active REC quiet pill (UX_PRIO_INFO only) */
} fafb_face_action_t;

/* Smart Burst Buffer Throttle & Live Gauge FSM state & I/O */
typedef struct fafb_burst_in {
    fafb_u64 now_ms;
    fafb_u32 sysmode;          /* 2=Stills */
    fafb_u32 in_menu;          /* 1=Menu open */
    fafb_u32 still_shooting;   /* Ver. 2.01 0x07E5D5F0 (u8) != 0 */
    fafb_u32 still_writing;    /* Ver. 2.01 0x07E66438 != 0 */
    fafb_u32 cont_valid;       /* Ver. 2.01 0x07E64888 != 0 */
    fafb_u32 cont_count;       /* Ver. 2.01 0x07E648A8 live remaining shots */
    fafb_u32 drive_mode;       /* Ver. 2.01 0x07E6ECE8: 0=Single, 1=Continuous */
    fafb_u32 cont_speed;       /* Ver. 2.01 0x07E6F870: 0=Hi+, 1=Hi, 2=Mid, 3=Lo */
} fafb_burst_in_t;

typedef struct fafb_burst_state {
    fafb_u32 mode;             /* FAFB_ROW_* */
    fafb_u32 state;            /* FAFB_BURST_* */
    fafb_u32 peak_shots;       /* auto-calibrated max buffer shots */
    fafb_u32 idle_low_ticks;   /* debounce counter for idle peak recalibration */
    fafb_u32 last_rem;
    fafb_u32 last_pct;
    fafb_u32 drive_throttled;  /* 1 = we currently alter volatile drive mode */
    fafb_u32 saved_speed_valid;
    fafb_u32 saved_cont_speed; /* original user cont_shooting (0=Hi+..3=Lo) */
    fafb_u32 duty_paused;      /* 1 = currently in Single breathe half of duty cycle */
    fafb_u32 duty_elapsed_ms;
    fafb_u64 last_ms;
    fafb_u64 last_gauge_ms;
    /* Telemetry */
    fafb_u32 throttle_events;
    fafb_u32 guard_events;
    fafb_u32 recoveries;
    fafb_u32 zero_lockups_prevented;
    fafb_u32 gauge_updates;
} fafb_burst_state_t;

typedef struct fafb_burst_action {
    fafb_u32 set_drive_ipc;    /* 1 = call real Ver. 2.01 PID 0x4008 (set_drive_mode_i) */
    fafb_u32 drive_mode;       /* 0 = Single (breathe), 1 = Continuous */
    fafb_u32 cont_shooting;    /* 0=Hi+, 1=Hi, 2=Mid, 3=Lo */
    fafb_u32 emit_gauge;       /* 1 = emit UXMB live buffer gauge pill */
    fafb_u32 pct;              /* 0..100 */
    fafb_u32 rem;              /* remaining shots */
    fafb_u32 burst_state;      /* FAFB_BURST_* */
} fafb_burst_action_t;

/* Pure-integer helpers */
static inline fafb_u32 fafb_mode_has_face(fafb_u32 mode) {
    return (mode == FAFB_ROW_FACE_05 || mode == FAFB_ROW_FACE_15 || mode == FAFB_ROW_BOTH) ? 1u : 0u;
}

static inline fafb_u32 fafb_mode_has_burst(fafb_u32 mode) {
    return (mode == FAFB_ROW_BURST_SOFT || mode == FAFB_ROW_BURST_SAFE || mode == FAFB_ROW_BOTH) ? 1u : 0u;
}

static inline fafb_u32 fafb_grace_ms_for_mode(fafb_u32 mode) {
    if (mode == FAFB_ROW_FACE_05) return FAFB_GRACE_05_MS;
    if (mode == FAFB_ROW_FACE_15) return FAFB_GRACE_15_MS;
    if (mode == FAFB_ROW_BOTH)    return FAFB_GRACE_BOTH_MS;
    return 0u;
}

static inline void fafb_burst_thresholds(fafb_u32 mode, fafb_u32 *pace_pct, fafb_u32 *guard_pct, fafb_u32 *rec_pct) {
    if (mode == FAFB_ROW_BURST_SAFE) {
        *pace_pct  = FAFB_SAFE_PACE_PCT;
        *guard_pct = FAFB_SAFE_GUARD_PCT;
        *rec_pct   = FAFB_SAFE_RECOVER_PCT;
    } else {
        *pace_pct  = FAFB_SOFT_PACE_PCT;
        *guard_pct = FAFB_SOFT_GUARD_PCT;
        *rec_pct   = FAFB_SOFT_RECOVER_PCT;
    }
}

static inline fafb_u32 fafb_calc_pct(fafb_u32 rem, fafb_u32 peak) {
    if (peak == 0u) peak = FAFB_PEAK_DEFAULT;
    if (rem >= peak) return 100u;
    fafb_u32 pct = (rem * 100u + (peak >> 1)) / peak;
    if (pct > 100u) pct = 100u;
    return pct;
}

static inline fafb_u32 fafb_clamp_speed(fafb_u32 spd) {
    return (spd <= FAFB_CONT_MAX_VALID) ? spd : FAFB_CONT_LOW;
}

/* =========================================================================
 * 100% Read-Only Ver. 2.01 `frame_info_holder` Face & Tracking Ring Reader
 * Matches verified Ver. 2.01 appFw.so `0x035A60CC / 0x035A7088 -> 0x0955D6E0`:
 *   - trk_ring  (`0xA8 B`,  5 slots): idx@+0x00, slot@+idx*32: valid@+0x08, bw@+0x10, bh@+0x12, ts@+0x20
 *   - face_ring (`0x650 B`, 50 slots): idx@+0x00, cnt@+0x648, slot@+idx*32: valid@+0x08, bw@+0x10, bh@+0x12, ts@+0x20
 * ========================================================================= */
static inline int fafb_ring_slot_valid_ro(const volatile fafb_u8 *ring, fafb_u32 is_trk, fafb_u64 *out_ts) {
    if (!ring) return 0;
    fafb_u32 idx = *(const volatile fafb_u32 *)(ring + 0x00u);
    if (is_trk) {
        if (idx >= 5u) return 0;
    } else {
        fafb_u32 cnt = *(const volatile fafb_u32 *)(ring + 0x648u);
        if (idx >= 50u || cnt == 0u || cnt > 50u) return 0;
    }
    const volatile fafb_u8 *e = ring + ((fafb_u64)idx << 5);
    fafb_u8  valid = *(const volatile fafb_u8  *)(e + 0x08u);
    fafb_u16 bw    = *(const volatile fafb_u16 *)(e + 0x10u);
    fafb_u16 bh    = *(const volatile fafb_u16 *)(e + 0x12u);
    fafb_u64 ts    = *(const volatile fafb_u64 *)(e + 0x20u);
    if (valid != 1u || bw == 0u || bh == 0u) return 0;
    if (out_ts) *out_ts = ts;
    return 1;
}

static inline void fafb_probe_rings_ro(const volatile fafb_u8 *trk_ring,
                                       const volatile fafb_u8 *face_ring,
                                       fafb_u64 *io_prev_face_ts,
                                       fafb_u32 *io_face_ttl,
                                       fafb_u64 *io_prev_trk_ts,
                                       fafb_u32 *io_trk_ttl,
                                       fafb_u32 *out_face_fresh,
                                       fafb_u32 *out_trk_fresh) {
    fafb_u64 fts = 0ULL, tts = 0ULL;
    int f_ok = fafb_ring_slot_valid_ro(face_ring, 0u, &fts);
    if (f_ok) {
        if (fts != *io_prev_face_ts) {
            *io_prev_face_ts = fts;
            *io_face_ttl     = FAFB_RING_FRESH_TTL;
        } else if (*io_face_ttl > 0u) {
            (*io_face_ttl)--;
        }
    } else {
        *io_face_ttl = 0u;
    }

    int t_ok = fafb_ring_slot_valid_ro(trk_ring, 1u, &tts);
    if (t_ok) {
        if (tts != *io_prev_trk_ts) {
            *io_prev_trk_ts = tts;
            *io_trk_ttl     = FAFB_RING_FRESH_TTL;
        } else if (*io_trk_ttl > 0u) {
            (*io_trk_ttl)--;
        }
    } else {
        *io_trk_ttl = 0u;
    }

    *out_face_fresh = (f_ok && *io_face_ttl > 0u) ? 1u : 0u;
    *out_trk_fresh  = (t_ok && *io_trk_ttl  > 0u) ? 1u : 0u;
}

/* =========================================================================
 * Sub-Feature A: Face-Only Video AF Hold FSM
 * ========================================================================= */
static inline void fafb_face_init(fafb_face_state_t *st) {
    if (!st) return;
    volatile fafb_u32 *p = (volatile fafb_u32 *)st;
    for (fafb_u32 i = 0u; i < (fafb_u32)(sizeof(*st) / 4u); i++) p[i] = 0u;
}

static inline void fafb_face_set_mode(fafb_face_state_t *st, fafb_u32 mode, fafb_face_action_t *act) {
    if (act) {
        act->set_focus_hold  = 0u;
        act->focus_hold_val  = 0u;
        act->toast_kind      = FAFB_TOAST_NONE;
        act->toast_quiet_rec = 0u;
    }
    if (!st) return;
    st->mode = mode;
    if (!fafb_mode_has_face(mode)) {
        if (st->pid_hold_asserted && act) {
            act->set_focus_hold = 1u;
            act->focus_hold_val = 0u;
            st->holds_released++;
        }
        st->pid_hold_asserted = 0u;
        st->state             = FAFB_AF_IDLE;
        st->ever_tracked      = 0u;
        st->miss_ms           = 0u;
        st->hold_ms           = 0u;
    }
}

static inline void fafb_face_step(fafb_face_state_t *st, const fafb_face_in_t *in, fafb_face_action_t *act) {
    act->set_focus_hold  = 0u;
    act->focus_hold_val  = 0u;
    act->toast_kind      = FAFB_TOAST_NONE;
    act->toast_quiet_rec = (in && in->rec_stat != 0u) ? 1u : 0u;
    if (!st || !in) return;

    fafb_u32 dt_ms = FAFB_TICK_MS;
    if (st->last_ms != 0ULL && in->now_ms >= st->last_ms) {
        fafb_u64 d = in->now_ms - st->last_ms;
        dt_ms = (d > 250ULL) ? 250u : (fafb_u32)d;
    }
    st->last_ms = in->now_ms;

    /* Strict Movie-only, non-MF, non-Menu guard: ALWAYS release AF-Hold if guard trips! */
    if (!fafb_mode_has_face(st->mode) || in->sysmode != 3u || in->focus_mode == 6u || in->in_menu != 0u) {
        if (st->pid_hold_asserted) {
            act->set_focus_hold = 1u;
            act->focus_hold_val = 0u;
            st->pid_hold_asserted = 0u;
            st->holds_released++;
        }
        st->state        = FAFB_AF_IDLE;
        st->ever_tracked = 0u;
        st->miss_ms      = 0u;
        st->hold_ms      = 0u;
        return;
    }

    fafb_u32 face_present = (in->eye_lock != 0u || in->face_box_fresh != 0u ||
                             (in->trk_box_fresh != 0u && in->track_active != 0u)) ? 1u : 0u;
    fafb_u32 grace_ms = fafb_grace_ms_for_mode(st->mode);

    if (st->state == FAFB_AF_IDLE) {
        if (face_present) {
            st->state        = FAFB_AF_TRACKING;
            st->ever_tracked = 1u;
            st->miss_ms      = 0u;
            st->hold_ms      = 0u;
        }
        return;
    }

    if (st->state == FAFB_AF_TRACKING) {
        if (face_present) {
            st->miss_ms = 0u;
            return;
        }
        st->miss_ms = dt_ms;
        if (st->miss_ms >= grace_ms) {
            st->state             = FAFB_AF_HOLDING;
            st->hold_ms           = 0u;
            st->pid_hold_asserted = 1u;
            st->holds_engaged++;
            st->bg_hunts_prevented++;
            act->set_focus_hold = 1u;
            act->focus_hold_val = 1u;
            if (in->rec_stat == 0u || st->last_toast_ms == 0ULL ||
                in->now_ms >= st->last_toast_ms + FAFB_REC_TOAST_COOLDOWN) {
                act->toast_kind   = FAFB_TOAST_AF_HOLD;
                st->last_toast_ms = in->now_ms;
            } else {
                st->rec_quiet_suppressed++;
            }
        } else {
            st->state = FAFB_AF_GRACE;
        }
        return;
    }

    if (st->state == FAFB_AF_GRACE) {
        if (face_present) {
            st->state   = FAFB_AF_TRACKING;
            st->miss_ms = 0u;
            st->grace_recoveries++;
            return;
        }
        st->miss_ms += dt_ms;
        if (st->miss_ms >= grace_ms) {
            st->state             = FAFB_AF_HOLDING;
            st->hold_ms           = 0u;
            st->pid_hold_asserted = 1u;
            st->holds_engaged++;
            st->bg_hunts_prevented++;
            act->set_focus_hold = 1u;
            act->focus_hold_val = 1u;
            if (in->rec_stat == 0u || st->last_toast_ms == 0ULL ||
                in->now_ms >= st->last_toast_ms + FAFB_REC_TOAST_COOLDOWN) {
                act->toast_kind   = FAFB_TOAST_AF_HOLD;
                st->last_toast_ms = in->now_ms;
            } else {
                st->rec_quiet_suppressed++;
            }
        }
        return;
    }

    /* FAFB_AF_HOLDING: release the MILLISECOND a face/eye re-enters! */
    if (face_present) {
        st->state   = FAFB_AF_TRACKING;
        st->miss_ms = 0u;
        st->hold_ms = 0u;
        if (st->pid_hold_asserted) {
            st->pid_hold_asserted = 0u;
            st->holds_released++;
            act->set_focus_hold = 1u;
            act->focus_hold_val = 0u;
        }
        if (in->rec_stat == 0u) {
            act->toast_kind   = FAFB_TOAST_AF_RESUME;
            st->last_toast_ms = in->now_ms;
        } else {
            st->rec_quiet_suppressed++;
        }
        return;
    }
    st->hold_ms += dt_ms;
}

/* =========================================================================
 * Sub-Feature B: Smart Burst Buffer Throttle & Live Gauge FSM
 * ========================================================================= */
static inline void fafb_burst_init(fafb_burst_state_t *st) {
    if (!st) return;
    volatile fafb_u32 *p = (volatile fafb_u32 *)st;
    for (fafb_u32 i = 0u; i < (fafb_u32)(sizeof(*st) / 4u); i++) p[i] = 0u;
    st->peak_shots = FAFB_PEAK_DEFAULT;
    st->last_pct   = 100u;
}

static inline void fafb_burst_set_mode(fafb_burst_state_t *st, fafb_u32 mode, fafb_burst_action_t *act) {
    if (act) {
        act->set_drive_ipc = 0u;
        act->drive_mode    = FAFB_DRIVE_MODE_CONT;
        act->cont_shooting = FAFB_CONT_LOW;
        act->emit_gauge    = 0u;
        act->pct           = st ? st->last_pct : 100u;
        act->rem           = st ? st->last_rem : 0u;
        act->burst_state   = FAFB_BURST_IDLE;
    }
    if (!st) return;
    st->mode = mode;
    if (!fafb_mode_has_burst(mode)) {
        if (st->drive_throttled && act) {
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_CONT;
            act->cont_shooting = st->saved_speed_valid ? st->saved_cont_speed : FAFB_CONT_MID;
            st->recoveries++;
        }
        st->drive_throttled   = 0u;
        st->duty_paused       = 0u;
        st->duty_elapsed_ms   = 0u;
        st->saved_speed_valid = 0u;
        st->state             = FAFB_BURST_IDLE;
    }
}

static inline void fafb_burst_step(fafb_burst_state_t *st, const fafb_burst_in_t *in, fafb_burst_action_t *act) {
    act->set_drive_ipc = 0u;
    act->drive_mode    = FAFB_DRIVE_MODE_CONT;
    act->cont_shooting = FAFB_CONT_LOW;
    act->emit_gauge    = 0u;
    act->pct           = st ? st->last_pct : 100u;
    act->rem           = st ? st->last_rem : 0u;
    act->burst_state   = st ? st->state : FAFB_BURST_IDLE;
    if (!st || !in) return;

    fafb_u32 dt_ms = FAFB_TICK_MS;
    if (st->last_ms != 0ULL && in->now_ms >= st->last_ms) {
        fafb_u64 d = in->now_ms - st->last_ms;
        dt_ms = (d > 250ULL) ? 250u : (fafb_u32)d;
    }
    st->last_ms = in->now_ms;

    /* Strict Stills-only, non-Menu guard: ALWAYS restore original volatile drive mode if tripped! */
    if (!fafb_mode_has_burst(st->mode) || in->sysmode != 2u || in->in_menu != 0u) {
        if (st->drive_throttled) {
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_CONT;
            act->cont_shooting = st->saved_speed_valid ? st->saved_cont_speed : FAFB_CONT_MID;
            st->drive_throttled   = 0u;
            st->duty_paused       = 0u;
            st->duty_elapsed_ms   = 0u;
            st->recoveries++;
        }
        st->saved_speed_valid = 0u;
        st->state             = FAFB_BURST_IDLE;
        act->burst_state      = FAFB_BURST_IDLE;
        return;
    }

    if (in->cont_valid == 0u) {
        return;
    }

    /* Peak buffer auto-calibration (handles RAW / cRAW / JPEG seamlessly) */
    fafb_u32 rem = in->cont_count;
    if (rem >= FAFB_PEAK_MIN && rem <= FAFB_PEAK_MAX) {
        if (st->peak_shots == 0u || rem > st->peak_shots) {
            st->peak_shots     = rem;
            st->idle_low_ticks = 0u;
        } else if (in->still_shooting == 0u && in->still_writing == 0u && rem < st->peak_shots) {
            st->idle_low_ticks++;
            if (st->idle_low_ticks >= FAFB_PEAK_RECAL_TICKS) {
                st->peak_shots     = rem;
                st->idle_low_ticks = 0u;
            }
        } else {
            st->idle_low_ticks = 0u;
        }
    }
    if (st->peak_shots < FAFB_PEAK_MIN) st->peak_shots = FAFB_PEAK_DEFAULT;

    fafb_u32 pct = fafb_calc_pct(rem, st->peak_shots);
    st->last_rem = rem;
    st->last_pct = pct;
    act->rem     = rem;
    act->pct     = pct;

    fafb_u32 pace_pct = 0u, guard_pct = 0u, rec_pct = 0u;
    fafb_burst_thresholds(st->mode, &pace_pct, &guard_pct, &rec_pct);

    fafb_u32 active = (in->still_shooting != 0u || in->still_writing != 0u ||
                       st->drive_throttled != 0u || pct < 95u) ? 1u : 0u;
    fafb_u32 prev_state = st->state;

    if (!active) {
        st->state             = FAFB_BURST_IDLE;
        st->saved_speed_valid = 0u;
        act->burst_state      = FAFB_BURST_IDLE;
        return;
    }

    /* Single-Shooting / Self-Timer / Bracket guard: NEVER call PID 0x4008 outside Continuous (drive_mode == 1)! */
    if (in->drive_mode != FAFB_DRIVE_MODE_CONT) {
        if (st->drive_throttled) {
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_CONT;
            act->cont_shooting = st->saved_speed_valid ? st->saved_cont_speed : FAFB_CONT_MID;
            st->drive_throttled   = 0u;
            st->duty_paused       = 0u;
            st->duty_elapsed_ms   = 0u;
            st->recoveries++;
        }
        st->saved_speed_valid = 0u;
        st->state             = (in->still_writing != 0u || pct < 95u) ? FAFB_BURST_FULL : FAFB_BURST_IDLE;
        act->burst_state      = st->state;
        if (st->state != FAFB_BURST_IDLE &&
            (st->state != prev_state || st->last_gauge_ms == 0ULL ||
             in->now_ms >= st->last_gauge_ms + FAFB_GAUGE_REFRESH_MS)) {
            act->emit_gauge   = 1u;
            st->last_gauge_ms = in->now_ms;
            st->gauge_updates++;
        }
        return;
    }

    /* Capture user's original continuous speed (0=Hi+, 1=Hi, 2=Mid, 3=Lo) on burst entry */
    if (!st->saved_speed_valid) {
        st->saved_cont_speed  = fafb_clamp_speed(in->cont_speed);
        st->saved_speed_valid = 1u;
    }

    if (st->state == FAFB_BURST_IDLE) {
        st->state = FAFB_BURST_FULL;
    }

    /* State transitions with clean hysteresis using real Ver. 2.01 PID 0x4008 (set_drive_mode_i)! */
    if (st->state == FAFB_BURST_FULL) {
        if (pct <= guard_pct || rem <= 3u) {
            st->state           = FAFB_BURST_GUARD;
            st->drive_throttled = 1u;
            st->duty_paused     = 1u;
            st->duty_elapsed_ms = 0u;
            st->throttle_events++;
            st->guard_events++;
            st->zero_lockups_prevented++;
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_SINGLE; /* immediate Single breathe pulse */
            act->cont_shooting = FAFB_CONT_LOW;
        } else if (pct <= pace_pct) {
            st->state           = FAFB_BURST_PACED;
            st->drive_throttled = 1u;
            st->duty_paused     = 0u;
            st->duty_elapsed_ms = 0u;
            st->throttle_events++;
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_CONT;
            act->cont_shooting = FAFB_CONT_LOW; /* step Hi+(0)/Hi(1)/Mid(2) -> Lo(3) */
            if (st->saved_cont_speed == FAFB_CONT_LOW) {
                /* Already in Lo(3): immediately begin soft Single/Lo duty pacing */
                st->duty_paused = 1u;
                act->drive_mode = FAFB_DRIVE_MODE_SINGLE;
            }
        }
    } else if (st->state == FAFB_BURST_PACED) {
        if (pct >= rec_pct) {
            st->state           = (in->still_shooting || in->still_writing) ? FAFB_BURST_FULL : FAFB_BURST_IDLE;
            st->drive_throttled = 0u;
            st->duty_paused     = 0u;
            st->duty_elapsed_ms = 0u;
            st->recoveries++;
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_CONT;
            act->cont_shooting = st->saved_cont_speed;
            if (st->state == FAFB_BURST_IDLE) st->saved_speed_valid = 0u;
        } else if (pct <= guard_pct || rem <= 3u) {
            st->state           = FAFB_BURST_GUARD;
            st->duty_paused     = 1u;
            st->duty_elapsed_ms = 0u;
            st->guard_events++;
            st->zero_lockups_prevented++;
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_SINGLE;
            act->cont_shooting = FAFB_CONT_LOW;
        } else if (st->saved_cont_speed == FAFB_CONT_LOW) {
            /* Gentle duty cycle pacing when user was already shooting Lo(3) */
            st->duty_elapsed_ms += dt_ms;
            fafb_u32 limit = st->duty_paused ? FAFB_PACE_BREATHE_MS : FAFB_PACE_SHOOT_MS;
            if (st->duty_elapsed_ms >= limit) {
                st->duty_elapsed_ms = 0u;
                st->duty_paused     = st->duty_paused ? 0u : 1u;
                act->set_drive_ipc  = 1u;
                act->drive_mode     = st->duty_paused ? FAFB_DRIVE_MODE_SINGLE : FAFB_DRIVE_MODE_CONT;
                act->cont_shooting  = FAFB_CONT_LOW;
            }
        }
    } else if (st->state == FAFB_BURST_GUARD) {
        if (pct >= rec_pct) {
            st->state           = (in->still_shooting || in->still_writing) ? FAFB_BURST_FULL : FAFB_BURST_IDLE;
            st->drive_throttled = 0u;
            st->duty_paused     = 0u;
            st->duty_elapsed_ms = 0u;
            st->recoveries++;
            act->set_drive_ipc = 1u;
            act->drive_mode    = FAFB_DRIVE_MODE_CONT;
            act->cont_shooting = st->saved_cont_speed;
            if (st->state == FAFB_BURST_IDLE) st->saved_speed_valid = 0u;
        } else {
            /* Deep zero-lockup guard: alternating Single breathe / Lo continuous shoot */
            st->duty_elapsed_ms += dt_ms;
            fafb_u32 limit = st->duty_paused ? FAFB_GUARD_BREATHE_MS : FAFB_GUARD_SHOOT_MS;
            if (st->duty_elapsed_ms >= limit) {
                st->duty_elapsed_ms = 0u;
                st->duty_paused     = st->duty_paused ? 0u : 1u;
                act->set_drive_ipc  = 1u;
                act->drive_mode     = st->duty_paused ? FAFB_DRIVE_MODE_SINGLE : FAFB_DRIVE_MODE_CONT;
                act->cont_shooting  = FAFB_CONT_LOW;
            }
        }
    }

    /* Emit live buffer gauge on state transitions or every 200 ms during active burst/drain */
    if (st->state != prev_state ||
        st->last_gauge_ms == 0ULL ||
        in->now_ms >= st->last_gauge_ms + FAFB_GAUGE_REFRESH_MS) {
        act->emit_gauge   = 1u;
        st->last_gauge_ms = in->now_ms;
        st->gauge_updates++;
    }
    act->burst_state = st->state;
}

/* Format live 10-segment burst buffer gauge bar (no libc, pure ASCII + UTF-8 middle dot)
 * Examples:
 *   "BUF [########--] 80% \xc2\xb7 32sh"
 *   "BUF [##--------] 22% \xc2\xb7 PACED"
 *   "BUF [#---------] 10% \xc2\xb7 GUARD"
 *   "BUF [######----] 64% \xc2\xb7 FULL" */
static inline void fafb_format_gauge_toast(char out[40], fafb_u32 pct, fafb_u32 rem, fafb_u32 burst_state) {
    if (pct > 100u) pct = 100u;
    fafb_u32 filled = (pct + 5u) / 10u;
    if (filled > 10u) filled = 10u;
    fafb_u32 p = 0u;
    out[p++] = 'B'; out[p++] = 'U'; out[p++] = 'F'; out[p++] = ' '; out[p++] = '[';
    for (fafb_u32 i = 0u; i < 10u; i++) {
        out[p++] = (i < filled) ? '#' : '-';
    }
    out[p++] = ']'; out[p++] = ' ';
    if (pct >= 100u) {
        out[p++] = '1'; out[p++] = '0'; out[p++] = '0';
    } else if (pct >= 10u) {
        out[p++] = (char)('0' + (pct / 10u));
        out[p++] = (char)('0' + (pct % 10u));
    } else {
        out[p++] = (char)('0' + pct);
    }
    out[p++] = '%'; out[p++] = ' '; out[p++] = (char)0xC2u; out[p++] = (char)0xB7u; out[p++] = ' ';
    if (burst_state == FAFB_BURST_GUARD) {
        out[p++] = 'G'; out[p++] = 'U'; out[p++] = 'A'; out[p++] = 'R'; out[p++] = 'D';
    } else if (burst_state == FAFB_BURST_PACED) {
        out[p++] = 'P'; out[p++] = 'A'; out[p++] = 'C'; out[p++] = 'E'; out[p++] = 'D';
    } else if (rem > 0u && rem <= 999u) {
        if (rem >= 100u) out[p++] = (char)('0' + (rem / 100u));
        if (rem >= 10u)  out[p++] = (char)('0' + ((rem / 10u) % 10u));
        out[p++] = (char)('0' + (rem % 10u));
        out[p++] = 's'; out[p++] = 'h';
    } else {
        out[p++] = 'F'; out[p++] = 'U'; out[p++] = 'L'; out[p++] = 'L';
    }
    out[p] = '\0';
}

#include "natv_card_bus.h"

/* =========================================================================
 * Wave 41 NATV Passive Corner Pill Helpers (<= 19 pure 7-bit ASCII chars)
 * ========================================================================= */
#define FAFB_PILL_KIND_NONE   0u
#define FAFB_PILL_KIND_FACE   1u
#define FAFB_PILL_KIND_BURST  2u

static inline void fafb_format_burst_pill(char out[NATV_PILL_TEXT_CAP], fafb_u32 pct) {
    if (!out) return;
    if (pct > 100u) pct = 100u;
    fafb_u32 p = 0u;
    out[p++] = 'B'; out[p++] = 'U'; out[p++] = 'R'; out[p++] = 'S'; out[p++] = 'T'; out[p++] = ' ';
    if (pct >= 100u) {
        out[p++] = '1'; out[p++] = '0'; out[p++] = '0';
    } else if (pct >= 10u) {
        out[p++] = (char)('0' + (pct / 10u));
        out[p++] = (char)('0' + (pct % 10u));
    } else {
        out[p++] = (char)('0' + pct);
    }
    out[p++] = '%';
    out[p]   = '\0';
}

static inline fafb_u32 fafb_natv_select_kind(fafb_u32 mode, fafb_u32 sysmode, fafb_u32 burst_state) {
    if (mode == FAFB_ROW_OFF || mode >= FAFB_NROWS) return FAFB_PILL_KIND_NONE;
    if (mode == FAFB_ROW_FACE_05 || mode == FAFB_ROW_FACE_15) return FAFB_PILL_KIND_FACE;
    if (mode == FAFB_ROW_BURST_SOFT || mode == FAFB_ROW_BURST_SAFE) return FAFB_PILL_KIND_BURST;
    return (sysmode == 2u || burst_state != FAFB_BURST_IDLE) ? FAFB_PILL_KIND_BURST : FAFB_PILL_KIND_FACE;
}

static inline fafb_u32 fafb_natv_burst_accent(fafb_u32 burst_state, fafb_u32 burst_pct) {
    return (burst_state >= FAFB_BURST_PACED || burst_pct <= 30u) ? NATV_ACCENT_WARN : NATV_ACCENT_GOLD;
}

static inline natv_u32 fafb_natv_sync_pill(fafb_u64 appfw_base,
                                           fafb_u32 mode,
                                           fafb_u32 sysmode,
                                           fafb_u32 burst_state,
                                           fafb_u32 burst_pct) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    fafb_u32 kind = fafb_natv_select_kind(mode, sysmode, burst_state);
    if (kind == FAFB_PILL_KIND_NONE) {
        (void)natv_clear_pill(bus, NATV_SRC_FACE_AF);
        (void)natv_clear_card(bus, NATV_SRC_FACE_AF);
        return 0u;
    }
    if (kind == FAFB_PILL_KIND_FACE) {
        static const char s_fh[] = "FACE HOLD";
        return natv_publish_pill(bus, NATV_SRC_FACE_AF, NATV_ACCENT_CYAN,
                                 NATV_PF_SHOW_REC, 0u, 0u, s_fh);
    }
    if (burst_pct > 100u) burst_pct = 100u;
    char text[NATV_PILL_TEXT_CAP];
    fafb_format_burst_pill(text, burst_pct);
    return natv_publish_pill(bus, NATV_SRC_FACE_AF,
                             fafb_natv_burst_accent(burst_state, burst_pct),
                             NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG,
                             burst_pct, 100u, text);
}

static inline void fafb_natv_clear_all(fafb_u64 appfw_base) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return;
    (void)natv_clear_pill(bus, NATV_SRC_FACE_AF);
    (void)natv_clear_card(bus, NATV_SRC_FACE_AF);
}

#endif /* FACE_AF_BURST_CORE_H */
