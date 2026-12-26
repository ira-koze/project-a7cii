/*
 * focus_hold_core.h -- Clean-Room Native Ver. 2.01 Focus-Hold Pro Core FSM
 *                      (`focus_hold_c2_v1`, ILCE-7CM2 Ver. 2.01)
 *
 * Clean-room design inspired by the open-source MIT occlusion-resistant AF
 * tracking hold algorithm (`z6ii-focus-hold`), adapted natively for Sony
 * ILCE-7CM2 Ver. 2.01 with zero NAND, zero NVRAM, and zero RX cave:
 *
 *   1. Occlusion-Resistant Anti-Distractor Jump Suppression (`fh_step`):
 *      - Reads LIVE subject/tracking bounding boxes `(x, y, w, h, fstat, ts)`
 *        directly from Sony's Ver. 2.01 `infra_wrapper_veric::frame_info_holder`
 *        (`appFw:0x035A60CC / 0x035A7088 -> 0x0955D6E0`, `trk_ring` 5x32 B &
 *        `face_ring` 50x32 B, synchronized via `pthread_mutex_trylock(mgr + 0x18)`).
 *      - Dual-reads each live ring slot into `primary` and `shadow` across a
 *        memory barrier so `fh_agree()` genuinely catches torn/corrupt snapshots!
 *      - Maintains an integer EMA of usual match score (`usual = usual - (usual>>3) + score`,
 *        lower score = stronger match), last good subject center `(good_x, good_y)`,
 *        box size `good_side`, previous motion `prev_moved`, last good physical
 *        lens encoder distance `good_dist_mm` (`appFw:0x0287A8B8 -> 0x07E829D8`),
 *        and timestamp `good_ms`.
 *      - Dynamic motion-adaptive Chebyshev jump gate:
 *          `thresh = good_side + min(prev_moved, good_side >> 1)`
 *        Smooth panning (even fast sports/birds with strong AF/Eye-AF lock) passes
 *        through freely, while sudden distractor box jumps with weak match quality
 *        (`weak_matches > 0 || score * 4 > usual`) OR sharp foreground focus-distance
 *        snaps (`dist_mm < good_dist_mm * 3 / 4` when `face_lost`) trigger a bounded
 *        Focus-Hold freeze (`PID_SET_FOCUS_HOLD_MODE 0x406F` ON, monotonic `sub_id`
 *        from `appFw:0x0352D794()`) so the lens refuses to rack onto a passer-by!
 *      - Native Reacquisition Preservation: when `lost != 0`, NEVER holds -- yields
 *        immediately so Sony's native AF reacquisition runs unimpeded.
 *      - Configurable hard hold cap: Standard `500 ms`, Sports `300 ms`, Tight `700 ms`,
 *        `200 ms` session gap reset, and `Watch-Only Log` zero-write telemetry!
 *      - Fail-Closed Interlocks: dual-copy consistency check (`fh_agree`) & atomic
 *        re-entrancy guard (`busy`) permanently disarm on any mismatch/overlap until
 *        the user resets via Off -> On.
 *
 *   2. One-Tap AF-Lock / Focus-Hold Latch Ergonomics (`FH_ROW_AFLOCK_TOGGLE`):
 *      - Gives lenses without a physical Focus-Hold button (third-party primes/zooms)
 *        instant Focus-Hold latch via Ver. 2.01 `PID_SET_FOCUS_HOLD_MODE` (`0x406F`
 *        @ `appFw.so:0x034CC508 -> 0x03543E38`), cleanly releasing on Playback,
 *        Off, or Level 38 Put-Back!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef FOCUS_HOLD_CORE_H
#define FOCUS_HOLD_CORE_H

typedef unsigned char      fh_u8;
typedef unsigned short     fh_u16;
typedef unsigned int       fh_u32;
typedef int                fh_i32;
typedef unsigned long long fh_u64;

/* Native menu rows (Row 0 strictly plain "Off") */
#define FH_ROW_OFF             0u
#define FH_ROW_STANDARD        1u /* Hold Standard (500 ms occlusion hold cap) */
#define FH_ROW_SPORTS          2u /* Hold Sports   (300 ms fast-action cap)    */
#define FH_ROW_TIGHT           3u /* Hold Tight    (700 ms crowd-reject cap)   */
#define FH_ROW_WATCH_ONLY      4u /* Watch-Only Log (0-write telemetry only)   */
#define FH_ROW_AFLOCK_TOGGLE   5u /* AF-Lock Toggle (one-tap PID 0x406F latch) */
#define FH_NROWS               6u

/* Disassembly-proven Ver. 2.01 physical InfraInput key codes (appFw 0x03706E98) */
#define FH_PHY_KEY_S1_HALF     0x000001F1u /* log 0x001E UIBIZ_KEY_RELEASE_LOCK */
#define FH_PHY_KEY_VGRIP_S1    0x0F000003u /* log 0x02D6 UIBIZ_KEY_OTHER_VER_GRIP_RELEASE_LOCK */
#define FH_PHY_KEY_AF_ON       0x0F000004u /* log 0x02D7 UIBIZ_KEY_RELEASE_AFON */
#define FH_PHY_KEY_LENS_FH     0x000070F4u /* log 0x00EE UIBIZ_KEY_TACT_FOCUS_HOLD */

/* Worker lifecycle states */
#define FH_WORKER_STOPPED      0u
#define FH_WORKER_STARTING     1u
#define FH_WORKER_RUNNING      2u

/* Ricoh GR-Style Instant Snap Focus presets (cycled cleanly on Row 5 & Lens-FH tap!) */
#define FH_SNAP_OFF            0u
#define FH_SNAP_1_5M           1u    /* 1.5 m street close snap (1500 mm) */
#define FH_SNAP_2_5M           2u    /* 2.5 m classic Ricoh GR street snap (2500 mm) */
#define FH_SNAP_5_0M           3u    /* 5.0 m environmental street snap (5000 mm) */
#define FH_SNAP_HYP            4u    /* Live thin-lens Hyperfocal H = f^2/(N*CoC)+f */
#define FH_SNAP_COUNT          5u

#define FH_SNAP_DIST_INF_MM    0x7FFFFFFFu
#define FH_SNAP_COC_FF_UM      30u
#define FH_SNAP_COC_APSC_UM    19u
#define FH_SNAP_MAX_STEP       48u
#define FH_SNAP_TIMEOUT_MS     2500u
#define FH_SNAP_STALL_LIMIT    14u
#define FH_SNAP_DIST_WAIT_LIM  16u   /* 800 ms wait for AF-C -> MF NID_FOCUS_POS_DISP */
#define FH_SNAP_WAKE_START     2u    /* start zero-net MF wake nudges after 100 ms */
#define FH_SNAP_LV_SETTLE_TICKS 2u   /* 100 ms LiveView settle after exiting Sony Menu */

/* Verified Ver. 2.01 LiveView + Focus Magnifier screen masks (matches focus_rack_block.c) */
#define FH_LCD_SID_MASK        0x00805A2Du /* sids {0,2,3,5,9,11,12,14,23} */
#define FH_EVF_SID_MASK        0x01002412u /* sids {1,4,10,13,24} */
#define FH_MAG_SID_MASK        0x001F8000u /* sids {15,16,17,18,19,20} */

#define FH_SNAP_CMD_NONE       0u
#define FH_SNAP_CMD_MF_STEP    1u    /* PID 0x4020 bounded step */
#define FH_SNAP_CMD_MICRO      2u    /* PID 0x40DD fine micro-step */
#define FH_SNAP_CMD_STOP       3u    /* PID 0x4069 wire_dir=0 stop */

#define FH_SNAP_ST_IDLE        0u
#define FH_SNAP_ST_SEEKING     1u
#define FH_SNAP_ST_LOCKED      2u
#define FH_SNAP_ST_ABORT       3u

#define FH_SNAP_ERR_OK         0u
#define FH_SNAP_ERR_NO_LENS    1u
#define FH_SNAP_ERR_UNENCODED  2u
#define FH_SNAP_ERR_LENS_SWAP  3u
#define FH_SNAP_ERR_RING_TOUCH 4u
#define FH_SNAP_ERR_STALL      5u
#define FH_SNAP_ERR_TIMEOUT    6u
#define FH_SNAP_ERR_CANCEL     7u

typedef struct fh_snap_ctrl {
    fh_u32 preset;             /* FH_SNAP_1_5M..FH_SNAP_HYP */
    fh_u32 target_mm;          /* target physical distance in mm */
    fh_u32 aim_mm;             /* exact aim distance (1.04*H for hyperfocal) */
    fh_u32 lo_band_mm;         /* acceptance lower bound */
    fh_u32 hi_band_mm;         /* acceptance upper bound */
    fh_u32 aim_ud;             /* target micro-diopters = 1e9 / aim_mm */
    fh_u32 expected_lens_id;
    fh_u32 elapsed_ms;
    fh_u32 tick_count;
    fh_u32 prev_pos;
    fh_u32 has_prev;
    fh_i32 last_cmd_dir;       /* +1=Far, -1=Near, 0=Idle */
    fh_u32 last_cmd_step;
    fh_u32 best_err_ud;
    fh_u32 stall_ticks;
    fh_u32 opp_ticks;
    fh_u32 settle_ticks;
    fh_u32 dist_wait_ticks;    /* ticks waiting for valid encoder distance after AF-C -> MF */
    fh_u32 wake_nudges;        /* zero-net alternating +/-2 MF steps to wake NID_FOCUS_POS_DISP */
    fh_u32 status;             /* FH_SNAP_ST_* */
    fh_u32 abort_reason;       /* FH_SNAP_ERR_* */
} fh_snap_ctrl_t;

typedef struct fh_snap_cmd {
    fh_u32 kind;               /* FH_SNAP_CMD_* */
    fh_i32 dir;                /* +1=Far, -1=Near, 0=none */
    fh_u32 step;               /* 1..FH_SNAP_MAX_STEP */
} fh_snap_cmd_t;

/* Timing constants (ms) */
#define FH_TICK_MS             50u   /* 20 Hz occlusion monitor */
#define FH_GAP_MS              200u  /* session reset gap (matches z6ii-focus-hold) */
#define FH_CAP_STANDARD_MS     500u
#define FH_CAP_SPORTS_MS       300u
#define FH_CAP_TIGHT_MS        700u
#define FH_DIST_JUMP_MIN_MM    250u  /* ignore tiny focus breathing < 25 cm */
#define FH_RING_FRESH_TTL      6u    /* 300 ms freshness TTL at 20 Hz */

/* Dual-copy subject observation (fail-closed consistency check `fh_agree`) */
typedef struct fh_obs_copy {
    fh_i32 x;
    fh_i32 y;
    fh_u32 side;
    fh_u32 score;
    fh_u32 weak_matches;
    fh_u32 lost;
} fh_obs_copy_t;

typedef struct fh_sample {
    fh_u64        now_ms;
    fh_u32        sysmode;       /* 2=Stills, 3=Movie, 4=Playback (`0x07E5D428`) */
    fh_u32        focus_mode;    /* Ver. 2.01 `0x02869764 -> 0x07E706C0`: 6=MF */
    fh_u32        s1_held;       /* `libObj` InfraInput physical S1 (`0x01F1`/`0x0F000003`) */
    fh_u32        af_on_held;    /* `libObj` InfraInput physical AF-ON (`0x0F000004`) */
    fh_u32        tracking_on;   /* CP `NID_TRACKING_STATUS` (`0x07E668E8`/`0x07E81F98`) */
    fh_u32        face_detected; /* CP `NID_AF_LOCK_STATUS` (`0x07E65760`/`0x07E657B0`) or ring */
    fh_u32        hw_fh_state;   /* `PID 0x406F` state (`0x0285C460 -> 0x07E55CA0`) */
    fh_u32        dist_mm;       /* live lens encoder focus distance mm (`0x07E829D8`) */
    fh_obs_copy_t primary;       /* primary box/score observation from live ring */
    fh_obs_copy_t shadow;        /* independent second volatile read for `fh_agree()` */
} fh_sample_t;

typedef struct fh_state {
    fh_u32 active_mode;          /* FH_ROW_OFF..FH_ROW_WATCH_ONLY */
    fh_u32 manual_latch;         /* 1 = AF-Lock Toggle latched ON */
    fh_u32 fault_disarmed;       /* 1 = permanently disarmed on mismatch/overlap */
    fh_u32 busy;                 /* atomic re-entrancy guard */
    fh_u32 session_valid;        /* 1 = active tracking baseline established */
    fh_u32 holding;              /* 1 = currently suppressing distractor jump */
    fh_u32 pid_hold_asserted;    /* 1 = we currently hold PID 0x406F ON */
    fh_i32 good_x;
    fh_i32 good_y;
    fh_u32 good_side;
    fh_u32 prev_moved;
    fh_u32 usual_score;          /* EMA scaled x8 (low = good match) */
    fh_u32 good_dist_mm;         /* last confirmed good lens focus distance (mm) */
    fh_u32 had_face;             /* 1 = face/subject was confirmed before drop */
    fh_u64 good_ms;
    fh_u64 last_ms;
    /* Live telemetry counters */
    fh_u32 hold_events;          /* total occlusion holds engaged */
    fh_u32 hold_frames;          /* total frames suppressed (real) */
    fh_u32 watch_would_hold;     /* total frames would-hold in Watch-Only mode */
    fh_u32 dist_guard_hits;      /* total foreground focus-snap rejections */
    fh_u32 mismatch_disarms;     /* fail-closed agree() trips */
    fh_u32 overlap_disarms;      /* fail-closed busy trips */
} fh_state_t;

typedef struct fh_action {
    fh_u32 suppress_jump;        /* 1 = hold box at (out_x, out_y) instead of distractor */
    fh_i32 out_x;
    fh_i32 out_y;
    fh_u32 set_pid_406f;         /* 1 = send Ver. 2.01 PID 0x406F (`pid_406f_val`) */
    fh_u32 pid_406f_val;         /* 0 = release Focus Hold, 1 = assert Focus Hold */
    fh_u32 emit_hold_toast;      /* 1 = new occlusion hold engaged (UX toast) */
    fh_u32 emit_fault_toast;     /* 1 = fail-closed disarm occurred */
} fh_action_t;

/* Pure read-only Ver. 2.01 libObj.so InfraInput cache lookup (mirrors 0x000CE77C + 0x000CE7D0) */
static inline int fh_infra_status_valid(fh_u32 status) {
    return ((status + 0x80000004u) > 3u) ? 1 : 0;
}

static inline int fh_infra_key_held_ro(fh_u64 cfg_tbl, fh_u32 n_keys, fh_u64 cache_tbl, fh_u32 key_code) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0;
    fh_i32 lo = 0;
    fh_i32 hi = (fh_i32)n_keys - 1;
    while (lo <= hi) {
        fh_i32 mid = lo + ((hi - lo) >> 1);
        fh_u32 kc = *(const volatile fh_u32 *)(cfg_tbl + (fh_u64)(fh_u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            fh_u32 st = *(const volatile fh_u32 *)(cache_tbl + (fh_u64)(fh_u32)mid * 0x2CULL + 0x08ULL);
            return (fh_infra_status_valid(st) && st == 1u) ? 1 : 0;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

/* Single volatile read of one 32 B slot from Ver. 2.01 `frame_info_holder` `trk_ring` or `face_ring`.
 *   trk_ring  (`0xA8 B`, 5 slots, `is_trk=1`): valid@+0x08, x@+0x0C, y@+0x0E, w@+0x10, h@+0x12, fstat@+0x1C, ts@+0x20
 *   face_ring (`0x650 B`, 50 slots, `is_trk=0`): valid@+0x08, x@+0x0C, y@+0x0E, w@+0x10, h@+0x12, fstat@+0x18, ts@+0x20, cnt@+0x648 */
static inline int fh_read_ring_slot_once(const volatile fh_u8 *ring,
                                         fh_u32 is_trk,
                                         fh_u32 af_lock,
                                         fh_u32 eye_lock,
                                         fh_obs_copy_t *out,
                                         fh_u64 *out_ts) {
    if (!ring) return 0;
    fh_u32 idx = *(const volatile fh_u32 *)(ring + 0x00u);
    if (is_trk) {
        if (idx >= 5u) return 0;
    } else {
        fh_u32 cnt = *(const volatile fh_u32 *)(ring + 0x648u);
        if (idx >= 50u || cnt == 0u || cnt > 50u) return 0;
    }
    const volatile fh_u8 *e = ring + ((fh_u64)idx << 5);
    fh_u8  valid = *(const volatile fh_u8  *)(e + 0x08u);
    fh_u16 bx    = *(const volatile fh_u16 *)(e + 0x0Cu);
    fh_u16 by    = *(const volatile fh_u16 *)(e + 0x0Eu);
    fh_u16 bw    = *(const volatile fh_u16 *)(e + 0x10u);
    fh_u16 bh    = *(const volatile fh_u16 *)(e + 0x12u);
    fh_u32 fstat = *(const volatile fh_u32 *)(e + (is_trk ? 0x1Cu : 0x18u));
    fh_u64 ts    = *(const volatile fh_u64 *)(e + 0x20u);
    if (valid != 1u || bw == 0u || bh == 0u) return 0;

    fh_u32 side = (bw >= bh) ? (fh_u32)bw : (fh_u32)bh;
    if (side < 16u) side = 16u;
    out->x    = (fh_i32)bx + (fh_i32)(bw >> 1);
    out->y    = (fh_i32)by + (fh_i32)(bh >> 1);
    out->side = side;
    if (eye_lock != 0u || af_lock != 0u) {
        out->score        = 10u;
        out->weak_matches = 0u;
    } else if (fstat == 2u) {
        out->score        = 20u;
        out->weak_matches = 0u;
    } else {
        out->score        = 120u;
        out->weak_matches = 1u;
    }
    out->lost = 0u;
    if (out_ts) *out_ts = ts;
    return 1;
}

/* Genuine dual-read snapshot of Ver. 2.01 live `trk_ring` / `face_ring` into `primary` and `shadow`.
 * Returns 1 if a live box was read, 0 if rings are empty/stale. */
static inline int fh_extract_live_box_dual(const volatile fh_u8 *trk_ring,
                                           const volatile fh_u8 *face_ring,
                                           fh_u32 af_lock,
                                           fh_u32 eye_lock,
                                           fh_u64 *io_prev_ts,
                                           fh_u32 *io_fresh_ttl,
                                           fh_obs_copy_t *out_primary,
                                           fh_obs_copy_t *out_shadow) {
    fh_u64 ts_a = 0ULL, ts_b = 0ULL;
    fh_u32 use_trk = 1u;
    int ok_a = fh_read_ring_slot_once(trk_ring, 1u, af_lock, eye_lock, out_primary, &ts_a);
    if (!ok_a) {
        use_trk = 0u;
        ok_a = fh_read_ring_slot_once(face_ring, 0u, af_lock, eye_lock, out_primary, &ts_a);
    }
    if (!ok_a) {
        if (*io_fresh_ttl > 0u) (*io_fresh_ttl)--;
        return 0;
    }

    __asm__ volatile("" ::: "memory");

    /* Genuine independent second volatile read into shadow for fail-closed `fh_agree()` */
    int ok_b = fh_read_ring_slot_once(use_trk ? trk_ring : face_ring, use_trk,
                                      af_lock, eye_lock, out_shadow, &ts_b);
    if (!ok_b || ts_a != ts_b) {
        /* Force deliberate mismatch so `fh_agree()` trips fail-closed on torn read */
        out_shadow->x = out_primary->x ^ 0x5555;
        return 1;
    }

    if (ts_a != *io_prev_ts) {
        *io_prev_ts   = ts_a;
        *io_fresh_ttl = FH_RING_FRESH_TTL;
    } else if (*io_fresh_ttl > 0u) {
        (*io_fresh_ttl)--;
    } else {
        /* Stale frame from an earlier session when AF/Eye-AF are no longer locked */
        if (af_lock == 0u && eye_lock == 0u) {
            out_primary->lost = 1u;
            out_shadow->lost  = 1u;
            return 0;
        }
    }
    return 1;
}

static inline fh_u32 fh_abs_diff_i32(fh_i32 a, fh_i32 b) {
    fh_i32 d = (a >= b) ? (a - b) : (b - a);
    return (fh_u32)d;
}

static inline fh_u32 fh_hold_cap_ms(fh_u32 mode) {
    if (mode == FH_ROW_SPORTS) return FH_CAP_SPORTS_MS;
    if (mode == FH_ROW_TIGHT)  return FH_CAP_TIGHT_MS;
    return FH_CAP_STANDARD_MS;
}

static inline void fh_state_init(fh_state_t *st) {
    if (!st) return;
    st->active_mode       = FH_ROW_OFF;
    st->manual_latch      = 0u;
    st->fault_disarmed    = 0u;
    st->busy              = 0u;
    st->session_valid     = 0u;
    st->holding           = 0u;
    st->pid_hold_asserted = 0u;
    st->good_x            = 0;
    st->good_y            = 0;
    st->good_side         = 0u;
    st->prev_moved        = 0u;
    st->usual_score       = 0u;
    st->good_dist_mm      = 0u;
    st->had_face          = 0u;
    st->good_ms           = 0ULL;
    st->last_ms           = 0ULL;
    st->hold_events       = 0u;
    st->hold_frames       = 0u;
    st->watch_would_hold  = 0u;
    st->dist_guard_hits   = 0u;
    st->mismatch_disarms  = 0u;
    st->overlap_disarms   = 0u;
}

static inline void fh_reset_session(fh_state_t *st) {
    st->session_valid = 0u;
    st->holding       = 0u;
    st->good_x        = 0;
    st->good_y        = 0;
    st->good_side     = 0u;
    st->prev_moved    = 0u;
    st->usual_score   = 0u;
    st->good_dist_mm  = 0u;
    st->had_face      = 0u;
    st->good_ms       = 0ULL;
    st->last_ms       = 0ULL;
}

/* Dual-copy fail-closed agreement check (clean-room port of agree()). */
static inline fh_u32 fh_agree(const fh_obs_copy_t *a, const fh_obs_copy_t *b) {
    return (a->x == b->x &&
            a->y == b->y &&
            a->side == b->side &&
            a->score == b->score &&
            a->weak_matches == b->weak_matches &&
            a->lost == b->lost) ? 1u : 0u;
}

static inline void fh_sync_pid(fh_state_t *st, fh_u32 want_pid, fh_action_t *act) {
    if (want_pid != st->pid_hold_asserted) {
        st->pid_hold_asserted = want_pid;
        act->set_pid_406f     = 1u;
        act->pid_406f_val     = want_pid;
    }
}

/* Pure deterministic occlusion-hold & AF-lock state transition. */
static inline void fh_step(fh_state_t *st,
                           fh_u32 want_mode,
                           fh_u32 want_latch,
                           fh_u32 shutdown,
                           const fh_sample_t *s,
                           fh_action_t *act) {
    act->suppress_jump    = 0u;
    act->out_x            = s ? s->primary.x : 0;
    act->out_y            = s ? s->primary.y : 0;
    act->set_pid_406f     = 0u;
    act->pid_406f_val     = 0u;
    act->emit_hold_toast  = 0u;
    act->emit_fault_toast = 0u;

    if (!st || !s) return;

    /* 0. Re-entrancy overlap guard (fail-closed permanent disarm) */
    if (__atomic_exchange_n(&st->busy, 1u, __ATOMIC_ACQ_REL) != 0u) {
        st->fault_disarmed = 1u;
        st->overlap_disarms++;
        st->holding = 0u;
        fh_sync_pid(st, 0u, act);
        act->emit_fault_toast = 1u;
        return;
    }

    fh_u32 eff_mode  = (shutdown != 0u) ? FH_ROW_OFF : want_mode;
    fh_u32 eff_latch = (shutdown != 0u) ? 0u : want_latch;

    /* Turning Off clears fault_disarmed cleanly so user can re-enable */
    if (eff_mode == FH_ROW_OFF && eff_latch == 0u) {
        st->active_mode    = FH_ROW_OFF;
        st->manual_latch   = 0u;
        st->fault_disarmed = 0u;
        fh_reset_session(st);
        fh_sync_pid(st, 0u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Playback safety: always release Focus-Hold immediately in Playback */
    if (s->sysmode == 4u) {
        fh_reset_session(st);
        fh_sync_pid(st, 0u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Manual AF-Lock Toggle takes direct priority when latched */
    st->manual_latch = eff_latch;
    if (eff_latch != 0u) {
        fh_reset_session(st);
        fh_sync_pid(st, 1u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* If disarmed by prior fault, stay completely passive */
    if (st->fault_disarmed != 0u) {
        fh_reset_session(st);
        fh_sync_pid(st, 0u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    st->active_mode = eff_mode;
    if (eff_mode == FH_ROW_OFF) {
        fh_reset_session(st);
        fh_sync_pid(st, 0u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Dual-copy consistency check (`fh_agree`): mismatch -> permanent fail-closed disarm */
    if (!fh_agree(&s->primary, &s->shadow)) {
        st->fault_disarmed = 1u;
        st->mismatch_disarms++;
        fh_reset_session(st);
        fh_sync_pid(st, 0u, act);
        act->emit_fault_toast = 1u;
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Require active AF (not MF == 6) and S1 or AF-ON held */
    fh_u32 af_engaged = ((s->s1_held != 0u || s->af_on_held != 0u) && s->focus_mode != 6u) ? 1u : 0u;
    if (!af_engaged) {
        fh_reset_session(st);
        fh_sync_pid(st, 0u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Session gap reset (> FH_GAP_MS since previous frame) */
    if (st->session_valid != 0u &&
        (s->now_ms < st->last_ms || (s->now_ms - st->last_ms) > (fh_u64)FH_GAP_MS)) {
        fh_reset_session(st);
    }

    /* Native reacquisition preservation: never hold when tracker reports lost == 1 */
    if (s->primary.lost != 0u) {
        st->holding = 0u;
        st->last_ms = s->now_ms;
        fh_sync_pid(st, 0u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    fh_u32 watch_only = (eff_mode == FH_ROW_WATCH_ONLY) ? 1u : 0u;
    fh_u32 cap_ms     = fh_hold_cap_ms(eff_mode);
    fh_u32 clean_dist = (s->dist_mm == FH_SNAP_DIST_INF_MM) ? FH_SNAP_DIST_INF_MM
                      : (((fh_i32)s->dist_mm <= 0) ? 0u : s->dist_mm);
    fh_u32 dist_valid = (clean_dist > 0u && clean_dist < FH_SNAP_DIST_INF_MM) ? 1u : 0u;

    /* First valid sample initializes baseline */
    if (st->session_valid == 0u) {
        st->session_valid = 1u;
        st->holding       = 0u;
        st->good_x        = s->primary.x;
        st->good_y        = s->primary.y;
        st->good_side     = (s->primary.side > 0u) ? s->primary.side : 64u;
        st->prev_moved    = 0u;
        st->usual_score   = s->primary.score * 8u + 1u;
        st->good_dist_mm  = dist_valid ? clean_dist : 0u;
        st->had_face      = s->face_detected;
        st->good_ms       = s->now_ms;
        st->last_ms       = s->now_ms;
        fh_sync_pid(st, 0u, act);
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Signal 1: z6ii-focus-hold Chebyshev box jump + poor match score gate */
    fh_u32 dx      = fh_abs_diff_i32(s->primary.x, st->good_x);
    fh_u32 dy      = fh_abs_diff_i32(s->primary.y, st->good_y);
    fh_u32 jump    = (dx > dy) ? dx : dy;
    fh_u32 half_sd = st->good_side >> 1;
    fh_u32 pad     = (st->prev_moved < half_sd) ? st->prev_moved : half_sd;
    fh_u32 thresh  = st->good_side + pad;
    fh_u32 poor    = (s->primary.weak_matches > 0u || (s->primary.score * 4u > st->usual_score)) ? 1u : 0u;
    fh_u32 box_occ = (jump > thresh && poor != 0u) ? 1u : 0u;

    /* Signal 2: Physical foreground occlusion depth-snap (e.g. passer-by walks closer while face drops) */
    fh_u32 dist_occ = 0u;
    if (dist_valid && st->good_dist_mm > FH_DIST_JUMP_MIN_MM &&
        clean_dist + FH_DIST_JUMP_MIN_MM < st->good_dist_mm &&
        (clean_dist * 4u < st->good_dist_mm * 3u) &&
        (st->had_face != 0u && s->face_detected == 0u)) {
        dist_occ = 1u;
    }

    fh_u64 hold_elapsed = (s->now_ms >= st->good_ms) ? (s->now_ms - st->good_ms) : (fh_u64)cap_ms;
    fh_u32 want_hold    = ((box_occ != 0u || dist_occ != 0u) && hold_elapsed < (fh_u64)cap_ms) ? 1u : 0u;

    if (want_hold != 0u) {
        st->last_ms = s->now_ms;
        if (dist_occ != 0u) st->dist_guard_hits++;
        if (watch_only != 0u) {
            /* Zero-write telemetry observer mode */
            st->watch_would_hold++;
            st->holding = 0u;
            fh_sync_pid(st, 0u, act);
        } else {
            if (st->holding == 0u) {
                st->hold_events++;
                act->emit_hold_toast = 1u;
            }
            st->holding = 1u;
            st->hold_frames++;
            act->suppress_jump = 1u;
            act->out_x         = st->good_x;
            act->out_y         = st->good_y;
            fh_sync_pid(st, 1u, act);
        }
        __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Normal motion or hold expired: accept new position & update EMA baseline */
    st->holding = 0u;
    fh_sync_pid(st, 0u, act);

    st->prev_moved = jump;
    st->good_x     = s->primary.x;
    st->good_y     = s->primary.y;
    if (s->primary.side > 0u) st->good_side = s->primary.side;
    st->usual_score = st->usual_score - (st->usual_score >> 3) + s->primary.score;
    if (st->usual_score == 0u) st->usual_score = 1u;
    if (dist_valid) st->good_dist_mm = clean_dist;
    if (s->face_detected != 0u) st->had_face = 1u;
    st->good_ms = s->now_ms;
    st->last_ms = s->now_ms;

    __atomic_store_n(&st->busy, 0u, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Wave 39: Ricoh GR-Style Pure Fixed-Point Instant Snap Focus Controller
 *          (0 FP, 0 NVRAM, closed-loop diopter-space servo + ring-touch guard)
 * ========================================================================= */
static inline void fh_normalize_optics(fh_u32 raw_focal, fh_u16 raw_ap,
                                       fh_u32 cine_num, fh_u32 cine_den,
                                       fh_u32 *out_focal_mm, fh_u16 *out_fno_x10) {
    fh_u32 fmm = 0u;
    if (raw_focal >= 40u && raw_focal <= 20000u)      fmm = (raw_focal + 5u) / 10u;
    else if (raw_focal >= 4u && raw_focal <= 2000u)   fmm = raw_focal;
    fh_u32 fno = 0u;
    if (raw_ap >= 50u && raw_ap <= 6400u)             fno = ((fh_u32)raw_ap + 5u) / 10u;
    else if (raw_ap >= 5u && raw_ap <= 640u)          fno = (fh_u32)raw_ap;
    else if (cine_num > 0u && cine_den > 0u)          fno = (cine_num * 10u + (cine_den >> 1u)) / cine_den;
    if (fno < 5u || fno > 640u) fno = 0u;
    if (out_focal_mm) *out_focal_mm = fmm;
    if (out_fno_x10)  *out_fno_x10  = (fh_u16)fno;
}

/* Thin-lens hyperfocal distance H = f^2 / (N * CoC) + f in mm (0 FP!). */
static inline fh_u32 fh_calc_hyperfocal_mm(fh_u32 focal_mm, fh_u16 fno_x10, fh_u32 apsc_mode) {
    if (focal_mm < 4u || focal_mm > 2000u || fno_x10 < 5u || fno_x10 > 640u) {
        return 3000u; /* Safe 3.0 m street fallback if manual/unreported optics */
    }
    fh_u32 coc_um = (apsc_mode != 0u) ? FH_SNAP_COC_APSC_UM : FH_SNAP_COC_FF_UM;
    fh_u64 f   = (fh_u64)focal_mm;
    fh_u64 num = f * f * 10000ULL;
    fh_u64 den = (fh_u64)fno_x10 * (fh_u64)coc_um;
    fh_u64 h   = (num + (den >> 1u)) / den + f;
    if (h < 500ULL)   h = 500ULL;
    if (h > 60000ULL) h = 60000ULL;
    return (fh_u32)h;
}

static inline fh_u32 fh_snap_preset_target_mm(fh_u32 preset, fh_u32 focal_mm,
                                              fh_u16 fno_x10, fh_u32 apsc_mode) {
    if (preset == FH_SNAP_1_5M) return 1500u;
    if (preset == FH_SNAP_2_5M) return 2500u;
    if (preset == FH_SNAP_5_0M) return 5000u;
    if (preset == FH_SNAP_HYP)  return fh_calc_hyperfocal_mm(focal_mm, fno_x10, apsc_mode);
    return 0u;
}

/* Wave 40 intuitive Snap Focus UXMB toasts (fit <= 36 B inside 48 B slot).
 * Note: To also map a physical GM lens Focus Hold button (e.g. FE 24mm F1.4 GM) in Sony UI:
 *   Setup -> Operation Customize -> Custom Key -> Focus Hold Button -> Focus Hold
 * (Hardware InfraInput key 0x000070F4 is also polled directly in RAM when Snap Focus is active!) */
static inline const char *fh_snap_preset_toast(fh_u32 preset) {
    static const char k_tbl[5][40] = {
        "SNAP FOCUS \xC2\xB7 OFF",
        "SNAP 1.5M \xC2\xB7 PRESS AGAIN TO CYCLE",
        "SNAP 2.5M \xC2\xB7 PRESS AGAIN TO CYCLE",
        "SNAP 5.0M \xC2\xB7 PRESS AGAIN TO CYCLE",
        "SNAP HYPERFOCAL \xC2\xB7 PRESS AGAIN",
    };
    return k_tbl[(preset < 5u) ? preset : 0u];
}

/* Intuitive cycle order starting at classic Ricoh GR 2.5m: 2.5m -> 5.0m -> Hyperfocal -> 1.5m */
static inline fh_u32 fh_snap_next_preset(fh_u32 cur) {
    if (cur == FH_SNAP_2_5M) return FH_SNAP_5_0M;
    if (cur == FH_SNAP_5_0M) return FH_SNAP_HYP;
    if (cur == FH_SNAP_HYP)  return FH_SNAP_1_5M;
    return FH_SNAP_2_5M;
}

/* Sanitize Ver. 2.01 APPFW_FOCUS_DIST_OFF (0x07E829D8):
 *   - 0x7FFFFFFF = Infinity (valid optical INF from Event 0x1D5 @ 0x02DE4E24)
 *   - 0xFFFFFFFF (-1) or <= 0 = distance scale hidden/unavailable (e.g. AF-C Event 0x104 @ 0x02DDF7F8)! */
static inline fh_u32 fh_sanitize_dist_mm(fh_u32 raw) {
    if (raw == FH_SNAP_DIST_INF_MM) return FH_SNAP_DIST_INF_MM;
    if ((fh_i32)raw <= 0) return 0u;
    return raw;
}

static inline fh_u32 fh_dist_to_udiopter(fh_u32 dist_mm) {
    dist_mm = fh_sanitize_dist_mm(dist_mm);
    if (dist_mm == 0u || dist_mm >= FH_SNAP_DIST_INF_MM) return 0u;
    if (dist_mm < 50u) dist_mm = 50u;
    return (fh_u32)(1000000000ULL / (fh_u64)dist_mm);
}

static inline void fh_snap_ctrl_init(fh_snap_ctrl_t *c, fh_u32 preset, fh_u32 target_mm,
                                     fh_u32 start_pos, fh_u32 lens_id) {
    if (!c) return;
    fh_u32 aim = target_mm;
    fh_u32 lo  = target_mm;
    fh_u32 hi  = target_mm;
    if (preset == FH_SNAP_HYP) {
        /* Aim at 1.04*H, accept [H .. 1.125*H] so far DoF is guaranteed infinity */
        aim = target_mm + (target_mm + 12u) / 25u;
        lo  = target_mm;
        hi  = target_mm + (target_mm + 4u) / 8u;
    } else {
        /* Exact street zone target: accept +/- 4% (e.g. 2.5m -> 2400..2600 mm) */
        fh_u32 tol = (target_mm + 12u) / 25u;
        if (tol < 40u) tol = 40u;
        lo = (target_mm > tol) ? (target_mm - tol) : 50u;
        hi = target_mm + tol;
    }
    c->preset           = preset;
    c->target_mm        = target_mm;
    c->aim_mm           = aim;
    c->lo_band_mm       = lo;
    c->hi_band_mm       = hi;
    c->aim_ud           = fh_dist_to_udiopter(aim);
    c->expected_lens_id = lens_id;
    c->elapsed_ms       = 0u;
    c->tick_count       = 0u;
    c->prev_pos         = start_pos;
    c->has_prev         = 1u;
    c->last_cmd_dir     = 0;
    c->last_cmd_step    = 0u;
    c->best_err_ud      = 0xFFFFFFFFu;
    c->stall_ticks      = 0u;
    c->opp_ticks        = 0u;
    c->settle_ticks     = 0u;
    c->dist_wait_ticks  = 0u;
    c->wake_nudges      = 0u;
    c->status           = FH_SNAP_ST_SEEKING;
    c->abort_reason     = FH_SNAP_ERR_OK;
}

static inline fh_u32 fh_snap_ctrl_step(fh_snap_ctrl_t *c, fh_u32 meas_pos, fh_u32 meas_dist_mm,
                                       fh_u32 meas_lens_id, fh_u32 read_err, fh_u32 cancel,
                                       fh_u32 dt_ms, fh_snap_cmd_t *out_cmd) {
    out_cmd->kind = FH_SNAP_CMD_NONE;
    out_cmd->dir  = 0;
    out_cmd->step = 0u;
    if (!c || c->status != FH_SNAP_ST_SEEKING) return c ? c->status : FH_SNAP_ST_IDLE;

    if (cancel != 0u) {
        out_cmd->kind = FH_SNAP_CMD_STOP;
        c->status = FH_SNAP_ST_ABORT;
        c->abort_reason = FH_SNAP_ERR_CANCEL;
        return FH_SNAP_ST_ABORT;
    }
    if (read_err != 0u || meas_lens_id == 0u) {
        out_cmd->kind = FH_SNAP_CMD_STOP;
        c->status = FH_SNAP_ST_ABORT;
        c->abort_reason = FH_SNAP_ERR_NO_LENS;
        return FH_SNAP_ST_ABORT;
    }
    if (c->expected_lens_id != 0u && meas_lens_id != c->expected_lens_id) {
        out_cmd->kind = FH_SNAP_CMD_STOP;
        c->status = FH_SNAP_ST_ABORT;
        c->abort_reason = FH_SNAP_ERR_LENS_SWAP;
        return FH_SNAP_ST_ABORT;
    }
    if (dt_ms == 0u) dt_ms = FH_TICK_MS;
    if (dt_ms > 250u) dt_ms = 250u;
    c->elapsed_ms += dt_ms;

    /* Sanitize raw 0xFFFFFFFF (-1 in AF-C) -> 0u and wait / gently wake NID_FOCUS_POS_DISP! */
    meas_dist_mm = fh_sanitize_dist_mm(meas_dist_mm);
    if (meas_dist_mm == 0u) {
        c->dist_wait_ticks++;
        c->prev_pos = meas_pos;
        c->has_prev = 1u;
        c->last_cmd_dir = 0;
        c->last_cmd_step = 0u;
        if (c->dist_wait_ticks > FH_SNAP_DIST_WAIT_LIM || c->elapsed_ms >= FH_SNAP_TIMEOUT_MS) {
            out_cmd->kind = FH_SNAP_CMD_STOP;
            c->status = FH_SNAP_ST_ABORT;
            c->abort_reason = FH_SNAP_ERR_UNENCODED;
            return FH_SNAP_ST_ABORT;
        }
        /* Emit bounded zero-net alternating +/-2 MF steps to wake CP distance telemetry on E-mount lenses */
        if (c->dist_wait_ticks >= FH_SNAP_WAKE_START &&
            (c->dist_wait_ticks & 1u) == 0u &&
            c->wake_nudges < 4u) {
            out_cmd->kind = FH_SNAP_CMD_MF_STEP;
            out_cmd->dir  = (c->wake_nudges & 1u) ? -1 : 1;
            out_cmd->step = 2u;
            c->wake_nudges++;
        }
        return FH_SNAP_ST_SEEKING;
    }
    c->dist_wait_ticks = 0u;
    c->tick_count++;

    /* Manual focus ring touch guard: never fight the photographer's hand! */
    if (c->tick_count > 1u && c->has_prev && c->last_cmd_dir != 0) {
        fh_i32 dpos = (fh_i32)meas_pos - (fh_i32)c->prev_pos;
        fh_i32 along = dpos * c->last_cmd_dir;
        if (along < -24) {
            out_cmd->kind = FH_SNAP_CMD_STOP;
            c->status = FH_SNAP_ST_ABORT;
            c->abort_reason = FH_SNAP_ERR_RING_TOUCH;
            return FH_SNAP_ST_ABORT;
        }
        if (along < -6) {
            c->opp_ticks++;
            if (c->opp_ticks >= 2u) {
                out_cmd->kind = FH_SNAP_CMD_STOP;
                c->status = FH_SNAP_ST_ABORT;
                c->abort_reason = FH_SNAP_ERR_RING_TOUCH;
                return FH_SNAP_ST_ABORT;
            }
        } else {
            c->opp_ticks = 0u;
        }
    }

    /* Acceptance band check */
    if (meas_dist_mm >= c->lo_band_mm && meas_dist_mm <= c->hi_band_mm &&
        meas_dist_mm < FH_SNAP_DIST_INF_MM) {
        c->settle_ticks++;
        c->prev_pos = meas_pos;
        if (c->settle_ticks >= 2u || c->tick_count == 1u) {
            out_cmd->kind = FH_SNAP_CMD_STOP;
            c->status = FH_SNAP_ST_LOCKED;
            c->abort_reason = FH_SNAP_ERR_OK;
            return FH_SNAP_ST_LOCKED;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_step = 0u;
        return FH_SNAP_ST_SEEKING;
    }
    c->settle_ticks = 0u;

    /* Diopter-space closed-loop error: cur_ud > aim_ud => focused too close => drive Far (+1) */
    fh_u32 cur_ud = fh_dist_to_udiopter(meas_dist_mm);
    fh_i32 err_ud = (fh_i32)cur_ud - (fh_i32)c->aim_ud;
    fh_u32 abs_ud = (err_ud >= 0) ? (fh_u32)err_ud : (fh_u32)(-err_ud);
    fh_i32 dir    = (err_ud > 0) ? 1 : ((err_ud < 0) ? -1 : ((meas_dist_mm < c->aim_mm) ? 1 : -1));

    fh_u32 dpos_abs = (meas_pos >= c->prev_pos) ? (meas_pos - c->prev_pos) : (c->prev_pos - meas_pos);
    if (abs_ud + 500u < c->best_err_ud || dpos_abs >= 1u) {
        if (abs_ud < c->best_err_ud) c->best_err_ud = abs_ud;
        c->stall_ticks = 0u;
    } else if (c->last_cmd_dir != 0) {
        c->stall_ticks++;
    }
    c->prev_pos = meas_pos;
    c->has_prev = 1u;

    if (c->elapsed_ms >= FH_SNAP_TIMEOUT_MS) {
        out_cmd->kind = FH_SNAP_CMD_STOP;
        c->status = FH_SNAP_ST_ABORT;
        c->abort_reason = FH_SNAP_ERR_TIMEOUT;
        return FH_SNAP_ST_ABORT;
    }
    if (c->stall_ticks >= FH_SNAP_STALL_LIMIT) {
        out_cmd->kind = FH_SNAP_CMD_STOP;
        c->status = FH_SNAP_ST_ABORT;
        c->abort_reason = FH_SNAP_ERR_STALL;
        return FH_SNAP_ST_ABORT;
    }

    if (abs_ud >= 250000u) {
        out_cmd->kind = FH_SNAP_CMD_MF_STEP;
        out_cmd->step = 32u;
    } else if (abs_ud >= 80000u) {
        out_cmd->kind = FH_SNAP_CMD_MF_STEP;
        out_cmd->step = 14u;
    } else if (abs_ud >= 25000u) {
        out_cmd->kind = FH_SNAP_CMD_MF_STEP;
        out_cmd->step = 5u;
    } else {
        out_cmd->kind = FH_SNAP_CMD_MICRO;
        out_cmd->step = 1u;
    }
    out_cmd->dir     = dir;
    c->last_cmd_dir  = dir;
    c->last_cmd_step = out_cmd->step;
    return FH_SNAP_ST_SEEKING;
}

/* Spatial 5-slot Snap/Lock ring for interactive [L/R] NATV bottom strip:
 *   slot 1 = 1.5M, slot 2 = 2.5M, slot 3 = 5.0M, slot 4 = HYP, slot 5 = AF-LOCK. */
static inline fh_u32 fh_snap_to_slot(fh_u32 snap_preset, fh_u32 latch) {
    if (latch != 0u) return 5u;
    if (snap_preset >= FH_SNAP_1_5M && snap_preset <= FH_SNAP_HYP) return snap_preset;
    return 0u;
}

static inline void fh_snap_step_slot(fh_u32 cur_snap, fh_u32 cur_latch, fh_i32 delta,
                                     fh_u32 *out_snap, fh_u32 *out_latch) {
    fh_u32 sl = fh_snap_to_slot(cur_snap, cur_latch);
    if (sl == 0u) sl = 2u; /* default 2.5M */
    if (delta > 0)      sl = (sl >= 5u) ? 1u : (sl + 1u);
    else if (delta < 0) sl = (sl <= 1u) ? 5u : (sl - 1u);
    if (sl == 5u) {
        *out_snap  = FH_SNAP_OFF;
        *out_latch = 1u;
    } else {
        *out_snap  = sl;
        *out_latch = 0u;
    }
}

static inline fh_u32 fh_app_ch(char *dst, fh_u32 pos, fh_u32 cap, char c) {
    if (pos + 1u < cap) dst[pos++] = c;
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline fh_u32 fh_app_str(char *dst, fh_u32 pos, fh_u32 cap, const char *s) {
    if (!s) return pos;
    for (fh_u32 i = 0u; s[i] != '\0' && pos + 1u < cap; i++) dst[pos++] = s[i];
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline fh_u32 fh_app_u32(char *dst, fh_u32 pos, fh_u32 cap, fh_u32 v) {
    char tmp[12];
    fh_u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u && n < 12u);
    while (n > 0u) pos = fh_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

/* Pure-integer distance formatter (0 FP/SIMD): "1.5M", "2.5M", "12M", "INF", "--". */
static inline fh_u32 fh_app_dist_short(char *dst, fh_u32 pos, fh_u32 cap, fh_u32 mm) {
    mm = fh_sanitize_dist_mm(mm);
    if (mm == 0u) return fh_app_str(dst, pos, cap, "--");
    if (mm >= FH_SNAP_DIST_INF_MM || mm >= 99000u) return fh_app_str(dst, pos, cap, "INF");
    fh_u32 tenths = (mm + 50u) / 100u; /* decimeters, rounded */
    fh_u32 whole  = tenths / 10u;
    fh_u32 frac   = tenths % 10u;
    pos = fh_app_u32(dst, pos, cap, whole);
    if (whole < 10u) {
        pos = fh_app_ch(dst, pos, cap, '.');
        pos = fh_app_ch(dst, pos, cap, (char)('0' + frac));
    }
    return fh_app_ch(dst, pos, cap, 'M');
}

/* Format pure 7-bit ASCII NATV corner pill (<= 19 chars, 2D pure-.rodata tables -> 0 .data.rel.ro!). */
static inline int fh_fmt_pill(char *out, fh_u32 cap, fh_u32 mode, fh_u32 latch,
                              fh_u32 snap_preset, fh_u32 holding, fh_u32 snap_seeking,
                              fh_u32 *out_accent) {
    static const char k_snap[5][20] = {
        "",
        "SNAP 1.5M",
        "SNAP 2.5M",
        "SNAP 5.0M",
        "SNAP HYPERFOCAL",
    };
    static const char k_snap_seek[5][20] = {
        "",
        "SNAP 1.5M SEEKING",
        "SNAP 2.5M SEEKING",
        "SNAP 5.0M SEEKING",
        "SNAP HYP SEEKING",
    };
    static const char k_mode[5][20] = {
        "",
        "FOCUS HOLD",
        "FOCUS HOLD SPORT",
        "FOCUS HOLD TIGHT",
        "FH WATCH LOG",
    };
    if (!out || cap < 2u) return 0;
    const char *s = (const char *)0;
    fh_u32 acc = 1u; /* NATV_ACCENT_TEAL */
    if (latch != 0u) {
        s = "AF-LOCK";
        acc = 0u; /* NATV_ACCENT_GOLD */
    } else if (snap_preset >= FH_SNAP_1_5M && snap_preset <= FH_SNAP_HYP) {
        s = snap_seeking ? k_snap_seek[snap_preset] : k_snap[snap_preset];
        acc = snap_seeking ? 0u : ((snap_preset == FH_SNAP_HYP) ? 1u : 2u);
    } else if (mode >= FH_ROW_STANDARD && mode <= FH_ROW_WATCH_ONLY) {
        if (holding != 0u) {
            s = "HOLD ACTIVE";
            acc = 0u; /* NATV_ACCENT_GOLD */
        } else {
            s = k_mode[mode];
            acc = (mode == FH_ROW_WATCH_ONLY) ? 2u : 1u;
        }
    }
    if (!s) {
        out[0] = '\0';
        if (out_accent) *out_accent = 4u;
        return 0;
    }
    fh_u32 i = 0u;
    while (s[i] != '\0' && i + 1u < cap) { out[i] = s[i]; i++; }
    out[i] = '\0';
    if (out_accent) *out_accent = acc;
    return 1;
}

/* Format pure 7-bit ASCII interactive NATV bottom strip title & status line (0 FP/SIMD, 0 relocs). */
static inline void fh_fmt_snap_strip(char *title, fh_u32 tcap,
                                     char *line1, fh_u32 lcap,
                                     char *hints, fh_u32 hcap,
                                     fh_u32 snap_preset, fh_u32 latch,
                                     fh_u32 snap_status, fh_u32 abort_reason,
                                     fh_u32 cur_dist_mm, fh_u32 tgt_dist_mm,
                                     fh_u32 *out_accent, fh_u32 *out_prog_cur) {
    static const char k_tname[5][12] = {
        "SNAP", "SNAP 1.5M", "SNAP 2.5M", "SNAP 5.0M", "SNAP HYP"
    };
    if (title && tcap > 0u) title[0] = '\0';
    if (line1 && lcap > 0u) line1[0] = '\0';
    if (hints && hcap > 0u) hints[0] = '\0';

    if (latch != 0u) {
        (void)fh_app_str(title, 0u, tcap, "AF-LOCK LATCH");
        fh_u32 lp = fh_app_str(line1, 0u, lcap, "CUR ");
        lp = fh_app_dist_short(line1, lp, lcap, cur_dist_mm);
        (void)fh_app_str(line1, lp, lcap, "  HOLD ON");
        (void)fh_app_str(hints, 0u, hcap, "[L/R] SNAP  [CTR] 2.5M  [MENU] HIDE");
        if (out_accent)   *out_accent   = 0u; /* NATV_ACCENT_GOLD */
        if (out_prog_cur) *out_prog_cur = 5u;
        return;
    }

    fh_u32 pr = (snap_preset >= FH_SNAP_1_5M && snap_preset <= FH_SNAP_HYP) ? snap_preset : FH_SNAP_2_5M;
    fh_u32 tp = fh_app_str(title, 0u, tcap, k_tname[pr]);
    fh_u32 acc = (pr == FH_SNAP_HYP) ? 1u : 2u;
    if (snap_status == FH_SNAP_ST_SEEKING) {
        (void)fh_app_str(title, tp, tcap, " [SEEK]");
        acc = 0u; /* GOLD while driving motor */
    } else if (snap_status == FH_SNAP_ST_LOCKED) {
        (void)fh_app_str(title, tp, tcap, " [OK]");
        acc = 1u; /* TEAL on lock */
    } else if (snap_status == FH_SNAP_ST_ABORT) {
        if (abort_reason == FH_SNAP_ERR_RING_TOUCH) {
            (void)fh_app_str(title, tp, tcap, " [MF]");
            acc = 4u;
        } else {
            (void)fh_app_str(title, tp, tcap, " [LIMIT]");
            acc = 3u; /* WARN */
        }
    } else {
        (void)fh_app_str(title, tp, tcap, " [ARM]");
    }

    fh_u32 lp = fh_app_str(line1, 0u, lcap, "CUR ");
    lp = fh_app_dist_short(line1, lp, lcap, cur_dist_mm);
    lp = fh_app_str(line1, lp, lcap, "  TGT ");
    (void)fh_app_dist_short(line1, lp, lcap, tgt_dist_mm);

    (void)fh_app_str(hints, 0u, hcap, "[L/R] PRESET  [CTR] SNAP  [MENU] HIDE");
    if (out_accent)   *out_accent   = acc;
    if (out_prog_cur) *out_prog_cur = pr;
}

#endif /* FOCUS_HOLD_CORE_H */
