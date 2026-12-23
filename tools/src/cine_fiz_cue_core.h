/*
 * cine_fiz_cue_core.h — Wave 31 Track 6: In-Camera 4-Point Programmable Cinema FIZ Focus Cue Sequencer
 *                       Pure-Integer Fixed-Point Cubic Hermite S-Curve Engine, 2/3/4-Cue Forward &
 *                       Reverse Waypoint Sequencer, Closed-Loop Servo Safety Guards & 640x480
 *                       4-Node Cinema FIZ Cue Track HUD Renderer (`cine_fiz_cue_c2_v1`, G02 #18)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly freestanding: 0 floating-point, 0 libc, 0 mutable globals, 0 NVRAM, 0 NAND.
 * Compiles identically for AArch64 (-mcpu=cortex_a53-fp_armv8-neon -mgeneral-regs-only) and host tests.
 */
#ifndef WAVE31_CINE_FIZ_CUE_CORE_H
#define WAVE31_CINE_FIZ_CUE_CORE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef __UINT8_TYPE__   fz_u8;
typedef __UINT16_TYPE__  fz_u16;
typedef __UINT32_TYPE__  fz_u32;
typedef __INT32_TYPE__   fz_i32;
typedef __UINT64_TYPE__  fz_u64;
typedef __INT64_TYPE__   fz_i64;

/* =========================================================================
 * 1. Public ABI, Menu Modes & Sequencer Constants
 * ========================================================================= */
#define FIZ_MAGIC               0x435A4946u /* 'FIZC' */
#define FIZ_VERSION             1u
#define FIZ_NROWS               8u
#define FIZ_NCUES               4u          /* Cue Slots A=0, B=1, C=2, D=3 */

#ifndef UX_SRC_FIZ
#define UX_SRC_FIZ              29u         /* Lock-free UXMB v1 toast source ID */
#endif

#define FIZ_DIST_INF_MM         0x7FFFFFFFu

/* 8 Native Menu Rows (aliases 2950..2957 on dead donor leaf 0x05AA76F0) */
typedef enum {
    FIZ_MODE_OFF         = 0, /* 0 px pure-stock rule, aborts sequence, clears cues, mmap_live == 0 */
    FIZ_MODE_MARK_A      = 1, /* Record current lens encoder pos + distance into Cue Slot A */
    FIZ_MODE_MARK_B      = 2, /* Record current lens encoder pos + distance into Cue Slot B */
    FIZ_MODE_MARK_C      = 3, /* Record current lens encoder pos + distance into Cue Slot C */
    FIZ_MODE_MARK_D      = 4, /* Record current lens encoder pos + distance into Cue Slot D */
    FIZ_MODE_RUN_SMOOTH  = 5, /* Menu-safe Smooth A->B->C->D (1.8 s/leg S-curve + 0.5 s dwell) */
    FIZ_MODE_RUN_SLOW4S  = 6, /* Menu-safe Slow 4s A->B->C->D (4.0 s/leg drift + 0.5 s dwell) */
    FIZ_MODE_RUN_REVERSE = 7, /* Menu-safe Reverse D->C->B->A (1.8 s/leg S-curve + 0.5 s dwell) */
    FIZ_MODE_COUNT       = 8
} fiz_mode_t;

/* Sequencer timing & safety constants */
#define FIZ_TICK_MS             20u         /* 50 Hz closed-loop servo cadence */
#define FIZ_LEG_SMOOTH_MS       1800u       /* 1.8 s per leg cinema smooth pull */
#define FIZ_LEG_SLOW4S_MS       4000u       /* 4.0 s per leg slow commercial/dolly pull */
#define FIZ_LEG_PREROLL_MS      1200u       /* 1.2 s smooth seek to wp[0] if lens starts elsewhere */
#define FIZ_DWELL_MS            500u        /* 0.5 s cinema dwell at each waypoint */
#define FIZ_DEFER_POLL_MS       40u         /* Lock-free ScreenManager poll while Menu open */
#define FIZ_DEFER_SETTLE_MS     120u        /* Post-Menu-exit settle before energizing motor */
#define FIZ_DEFER_TIMEOUT_MS    20000u      /* 20 s max deferred wait */

#define FIZ_MAX_MF_STEP         64u         /* Bounded PID 0x4020 step cap (1..64) */
#define FIZ_MIN_SETTLE_TOL      2u
#define FIZ_MAX_SETTLE_TOL      16u
#define FIZ_STALL_LIMIT_TICKS   35u         /* 700 ms zero-progress stall guard */
#define FIZ_HARD_TIMEOUT_PAD    3000u       /* Hard deadline = leg_dur + 3.0 s */
#define FIZ_Q16_ONE             65536u

/* Sequencer phases */
#define FIZ_PHASE_IDLE          0u
#define FIZ_PHASE_DEFER_MENU    1u
#define FIZ_PHASE_PREROLL       2u
#define FIZ_PHASE_PULL          3u
#define FIZ_PHASE_DWELL         4u
#define FIZ_PHASE_DONE          5u
#define FIZ_PHASE_ABORTED       6u

/* Motor command codes */
#define FIZ_CMD_NONE            0u
#define FIZ_CMD_STOP            1u          /* PID 0x4069(0) + optional PID 0x4175(cmd=6) */
#define FIZ_CMD_CONTINUOUS      2u          /* PID 0x4069 continuous cruise */
#define FIZ_CMD_MF_STEP         3u          /* PID 0x4020 bounded step (1..64) */
#define FIZ_CMD_MICRO_STEP      4u          /* PID 0x40DD ultra-fine micro-step */

/* Leg / sequence step statuses */
#define FIZ_STEP_RUNNING        0u
#define FIZ_STEP_DONE           1u
#define FIZ_STEP_ABORT          2u

/* Error / abort codes */
#define FIZ_ERR_OK              0u
#define FIZ_ERR_NO_LENS         1u
#define FIZ_ERR_LENS_SWAP       2u
#define FIZ_ERR_RING_OVERRIDE   3u
#define FIZ_ERR_MENU_OPEN       4u
#define FIZ_ERR_USER_CANCEL     5u
#define FIZ_ERR_SHUTDOWN        6u
#define FIZ_ERR_STALL           7u
#define FIZ_ERR_TIMEOUT         8u
#define FIZ_ERR_NEED_2_CUES     9u
#define FIZ_ERR_AF_CONFLICT     10u
#define FIZ_ERR_BAD_MODE        11u
#define FIZ_ERR_IPC_GUARD       12u
#define FIZ_ERR_SPAWN_FAIL      13u
#define FIZ_ERR_MMAP_FAIL       14u

/* Trajectory trace capacity inside lazy scratch (strictly < 64 KB total!) */
#define FIZ_TRACE_CAP           512u

/* =========================================================================
 * 2. Core Data Structures
 * ========================================================================= */
typedef struct {
    fz_u32 valid;       /* 0 = empty, 1 = marked */
    fz_u32 pos;         /* Verified PID 0x414D ul_InternalFocusPos */
    fz_u32 dist_mm;     /* Verified 0x07E829D8 physical distance mm (0x7FFFFFFF=INF, 0=unencoded) */
    fz_u32 lens_id;     /* Verified us_LensID */
} fiz_cue_slot_t;

typedef struct {
    fz_u32 kind;        /* FIZ_CMD_* */
    fz_i32 dir;         /* -1 = Near, +1 = Far, 0 = none */
    fz_u32 step;        /* 1..FIZ_MAX_MF_STEP */
    fz_u32 stop_cont;   /* 1 if PID 0x4069 continuous drive must stop first */
} fiz_cmd_t;

typedef struct {
    fz_u32 start_pos;
    fz_u32 target_pos;
    fz_u32 expected_lens_id;
    fz_u32 duration_ms;
    fz_u32 total_dist;
    fz_u32 settle_tol;
    fz_i32 travel_dir;

    fz_u32 elapsed_ms;
    fz_u32 tick_count;
    fz_u32 prev_pos;
    fz_u32 has_prev;
    fz_i32 last_cmd_dir;
    fz_u32 last_cmd_kind;
    fz_u32 last_cmd_step;
    fz_u32 cont_running;

    fz_u32 cps_q8;
    fz_u32 peak_tick_delta;

    fz_u32 opp_ticks;
    fz_u32 stall_ticks;
    fz_u32 settle_ticks;
    fz_u32 best_rem;

    fz_u32 status;
    fz_u32 abort_reason;
    fz_u32 last_ref_pos;
    fz_u32 last_u_q16;
    fz_u32 last_s_q16;
} fiz_leg_ctrl_t;

typedef struct {
    fz_u32 count;                  /* 0..4 active waypoints */
    fz_u32 reverse;                /* 0 = Forward A->D, 1 = Reverse D->A */
    fz_u32 slow4s;                 /* 0 = Smooth 1.8s, 1 = Slow 4.0s */
    fz_u32 leg_duration_ms;
    fz_u32 dwell_ms;
    fz_u32 wp_slot[FIZ_NCUES];     /* Slot index (0..3 -> A..D) for each waypoint */
    fz_u32 wp_pos[FIZ_NCUES];      /* Encoder target for each waypoint */
    fz_u32 wp_dist_mm[FIZ_NCUES];  /* Distance mm for each waypoint */
} fiz_seq_plan_t;

typedef struct {
    fiz_seq_plan_t plan;
    fiz_leg_ctrl_t leg;
    fz_u32 phase;                  /* FIZ_PHASE_* */
    fz_u32 leg_idx;                /* Current leg index: wp[leg_idx] -> wp[leg_idx+1] */
    fz_u32 dwell_elapsed_ms;
    fz_u32 dwell_prev_pos;
    fz_u32 dwell_has_prev;
    fz_u32 legs_completed;
    fz_u32 dwells_completed;
    fz_u32 abort_reason;
} fiz_seq_sm_t;

typedef struct {
    fz_u32 valid;                  /* 1 when HUD should draw */
    fz_u32 mode;                   /* FIZ_MODE_* */
    fz_u32 phase;                  /* FIZ_PHASE_* */
    fz_u32 cue_mask;               /* Bitmask bit i = slot i marked (0..3) */
    fz_u32 cue_dist_mm[FIZ_NCUES];
    fz_u32 cue_pos[FIZ_NCUES];
    fz_u32 from_slot;              /* 0..3 active leg start slot */
    fz_u32 to_slot;                /* 0..3 active leg end slot */
    fz_u32 active_slot;            /* 0..3 current/last reached slot */
    fz_u32 visited_mask;           /* Bitmask of waypoints completed in current run */
    fz_u32 leg_idx;
    fz_u32 total_legs;
    fz_u32 raw_prog_q16;           /* Linear t in [0..65536] */
    fz_u32 eased_prog_q16;         /* Cubic Hermite 3t^2 - 2t^3 in [0..65536] */
    fz_u32 live_dist_mm;           /* Current physical lens distance mm */
    fz_u32 live_pos;               /* Current lens encoder position */
    fz_u32 reverse;                /* 1 if Reverse D->A */
    fz_u32 slow4s;                 /* 1 if Slow 4s */
    fz_u32 dwell_rem_ms;           /* Remaining dwell ms during FIZ_PHASE_DWELL */
    fz_u32 seq;                    /* Monotonic snapshot counter */
} fiz_hud_snap_t;

typedef struct {
    fz_u32 tick_ms;
    fz_u32 leg_idx;
    fz_u32 phase;
    fz_u32 u_q16;
    fz_u32 s_q16;
    fz_u32 ref_pos;
    fz_u32 meas_pos;
    fz_u32 cmd_kind;
} fiz_trace_sample_t; /* 32 B */

/* Lazy anonymous scratch mapped ONLY while worker runs (20 KB < 64 KB cap -> mmap_live == 0 on Off/L38!) */
typedef struct {
    fiz_seq_sm_t       sm;
    fz_u32             trace_count;
    fz_u32             trace_dropped;
    fiz_trace_sample_t trace[FIZ_TRACE_CAP]; /* 512 * 32 B = 16,384 B */
    char               fmt_buf[128];
} fiz_scratch_t;

_Static_assert(sizeof(fiz_scratch_t) < 65536u, "fiz_scratch_t MUST stay strictly < 64 KB!");

/* =========================================================================
 * 3. Pure-Integer Cubic Hermite / S-Curve Bezier Easing (3t^2 - 2t^3, 0 FP!)
 * ========================================================================= */
static inline fz_u32 fiz_abs_u32_diff(fz_u32 a, fz_u32 b) {
    return (a >= b) ? (a - b) : (b - a);
}

static inline fz_i64 fiz_abs_i64(fz_i64 v) {
    return (v < 0) ? -v : v;
}

/*
 * Exact Q16 Cubic Hermite smoothstep: s(t) = 3t^2 - 2t^3 for t in [0..65536].
 * Half-fold symmetry guarantees:
 *   - s(0) == 0, s(32768) == 32768 (0.5), s(65536) == 65536 (1.0)
 *   - s(t) + s(65536 - t) == 65536 IDENTICALLY for EVERY t in [0..65536]
 *   - Strictly non-decreasing monotonic, ZERO overshoot, exact symmetric velocity peak at t = 0.5
 *   - Zero overflow: max t^2 * (196608 - 2t) at t=32768 is 1.41e14 << 2^64 (1.84e19)!
 */
static inline fz_u32 fiz_hermite_q16(fz_u32 t_q16) {
    if (t_q16 == 0u) return 0u;
    if (t_q16 >= FIZ_Q16_ONE) return FIZ_Q16_ONE;
    if (t_q16 > 32768u) {
        fz_u32 u = FIZ_Q16_ONE - t_q16;
        fz_u64 uu = (fz_u64)u;
        fz_u64 num = uu * uu * (196608ULL - 2ULL * uu);
        fz_u64 s_inv = (num + (1ULL << 31u)) >> 32u;
        if (s_inv > (fz_u64)FIZ_Q16_ONE) s_inv = (fz_u64)FIZ_Q16_ONE;
        return FIZ_Q16_ONE - (fz_u32)s_inv;
    }
    fz_u64 u = (fz_u64)t_q16;
    fz_u64 num = u * u * (196608ULL - 2ULL * u);
    fz_u64 s = (num + (1ULL << 31u)) >> 32u;
    if (s > (fz_u64)FIZ_Q16_ONE) s = (fz_u64)FIZ_Q16_ONE;
    return (fz_u32)s;
}

/* Exact Q16 first derivative: ds/dt = 6t(1 - t) in Q16 (0 at endpoints, exact 98304 = 1.5 at t=0.5) */
static inline fz_u32 fiz_hermite_vel_q16(fz_u32 t_q16) {
    if (t_q16 == 0u || t_q16 >= FIZ_Q16_ONE) return 0u;
    fz_u64 u = (fz_u64)t_q16;
    fz_u64 num = 6ULL * u * ((fz_u64)FIZ_Q16_ONE - u);
    return (fz_u32)((num + 32768ULL) >> 16u);
}

static inline fz_u32 fiz_scurve_eval(fz_u32 start_pos, fz_u32 target_pos,
                                     fz_u32 elapsed_ms, fz_u32 duration_ms,
                                     fz_u32 *out_u_q16, fz_u32 *out_s_q16) {
    if (duration_ms == 0u || elapsed_ms >= duration_ms) {
        if (out_u_q16) *out_u_q16 = FIZ_Q16_ONE;
        if (out_s_q16) *out_s_q16 = FIZ_Q16_ONE;
        return target_pos;
    }
    if (elapsed_ms == 0u) {
        if (out_u_q16) *out_u_q16 = 0u;
        if (out_s_q16) *out_s_q16 = 0u;
        return start_pos;
    }
    fz_u64 u64 = ((fz_u64)elapsed_ms * (fz_u64)FIZ_Q16_ONE + (fz_u64)(duration_ms >> 1u)) / (fz_u64)duration_ms;
    fz_u32 u_q16 = (u64 >= (fz_u64)FIZ_Q16_ONE) ? FIZ_Q16_ONE : (fz_u32)u64;
    fz_u32 s_q16 = fiz_hermite_q16(u_q16);
    if (out_u_q16) *out_u_q16 = u_q16;
    if (out_s_q16) *out_s_q16 = s_q16;

    fz_i64 delta = (fz_i64)target_pos - (fz_i64)start_pos;
    fz_i64 offset;
    if (delta >= 0) {
        offset = (fz_i64)(((fz_u64)delta * (fz_u64)s_q16 + 32768ULL) >> 16u);
    } else {
        offset = -(fz_i64)(((fz_u64)(-delta) * (fz_u64)s_q16 + 32768ULL) >> 16u);
    }
    fz_i64 pos = (fz_i64)start_pos + offset;
    if (pos < 0) pos = 0;
    if (pos > 0xFFFFFFFFLL) pos = 0xFFFFFFFFLL;
    return (fz_u32)pos;
}

/* =========================================================================
 * 4. Freestanding String & Physical Distance Formatters (cm / m / INF)
 * ========================================================================= */
static inline fz_u32 fiz_append_ch(char *buf, fz_u32 pos, fz_u32 cap, char c) {
    if (pos + 1u < cap) {
        buf[pos++] = c;
        buf[pos] = '\0';
    }
    return pos;
}

static inline fz_u32 fiz_append_str(char *buf, fz_u32 pos, fz_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s != '\0' && pos + 1u < cap) buf[pos++] = *s++;
    if (pos < cap) buf[pos] = '\0';
    return pos;
}

static inline fz_u32 fiz_append_u32(char *buf, fz_u32 pos, fz_u32 cap, fz_u32 v) {
    char tmp[12];
    fz_u32 n = 0u;
    if (v == 0u) return fiz_append_ch(buf, pos, cap, '0');
    while (v > 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u && pos + 1u < cap) buf[pos++] = tmp[--n];
    if (pos < cap) buf[pos] = '\0';
    return pos;
}

static inline char fiz_slot_letter(fz_u32 slot) {
    return (slot < FIZ_NCUES) ? (char)('A' + slot) : '?';
}

/*
 * Format physical lens focus distance into crisp cinema units:
 *   - dist_mm == 0          -> encoder ticks fallback (unencoded lens)
 *   - dist_mm >= 0x7FFFFFFF -> "INF"
 *   - dist_mm < 1000        -> centimeters ("45CM", "85CM")
 *   - 1000..99949           -> tenths of meters ("1.2M", "2.4M", "4.1M")
 *   - >= 99950              -> whole meters ("120M")
 */
static inline fz_u32 fiz_append_dist(char *buf, fz_u32 pos, fz_u32 cap,
                                     fz_u32 dist_mm, fz_u32 enc_pos) {
    if (dist_mm == 0u) {
        return fiz_append_u32(buf, pos, cap, enc_pos);
    }
    if (dist_mm >= FIZ_DIST_INF_MM) {
        return fiz_append_str(buf, pos, cap, "INF");
    }
    if (dist_mm < 1000u) {
        fz_u32 cm = (dist_mm + 5u) / 10u;
        if (cm == 0u) cm = 1u;
        pos = fiz_append_u32(buf, pos, cap, cm);
        return fiz_append_str(buf, pos, cap, "CM");
    }
    if (dist_mm >= 99950u) {
        fz_u32 meters = (dist_mm + 500u) / 1000u;
        pos = fiz_append_u32(buf, pos, cap, meters);
        return fiz_append_str(buf, pos, cap, "M");
    }
    fz_u32 d10 = (dist_mm + 50u) / 100u;
    if (d10 == 0u) d10 = 1u;
    pos = fiz_append_u32(buf, pos, cap, d10 / 10u);
    pos = fiz_append_ch(buf, pos, cap, '.');
    pos = fiz_append_ch(buf, pos, cap, (char)('0' + (d10 % 10u)));
    return fiz_append_str(buf, pos, cap, "M");
}

/* Format mark confirmation toast verbatim: "FIZ CUE A · 1.2M" / "FIZ CUE D · INF" */
static inline fz_u32 fiz_format_mark_toast(char *out, fz_u32 cap, fz_u32 slot,
                                           fz_u32 dist_mm, fz_u32 enc_pos) {
    if (!out || cap < 24u) return 0u;
    fz_u32 p = 0u;
    out[0] = '\0';
    p = fiz_append_str(out, p, cap, "FIZ CUE ");
    p = fiz_append_ch(out, p, cap, fiz_slot_letter(slot));
    p = fiz_append_str(out, p, cap, " \xC2\xB7 ");
    p = fiz_append_dist(out, p, cap, dist_mm, enc_pos);
    return p;
}

/* =========================================================================
 * 5. Closed-Loop Single-Leg S-Curve Servo Controller & Safety Guards
 * ========================================================================= */
static inline void fiz_leg_init(fiz_leg_ctrl_t *c, fz_u32 start_pos, fz_u32 target_pos,
                                fz_u32 lens_id, fz_u32 duration_ms) {
    c->start_pos        = start_pos;
    c->target_pos       = target_pos;
    c->expected_lens_id = lens_id;
    c->duration_ms      = (duration_ms >= 200u) ? duration_ms : FIZ_LEG_SMOOTH_MS;
    c->total_dist       = fiz_abs_u32_diff(target_pos, start_pos);
    c->travel_dir       = (target_pos > start_pos) ? 1 : ((target_pos < start_pos) ? -1 : 0);

    fz_u32 tol = c->total_dist / 500u;
    if (tol < FIZ_MIN_SETTLE_TOL) tol = FIZ_MIN_SETTLE_TOL;
    if (tol > FIZ_MAX_SETTLE_TOL) tol = FIZ_MAX_SETTLE_TOL;
    c->settle_tol       = tol;

    c->elapsed_ms       = 0u;
    c->tick_count       = 0u;
    c->prev_pos         = start_pos;
    c->has_prev         = 1u;
    c->last_cmd_dir     = 0;
    c->last_cmd_kind    = FIZ_CMD_NONE;
    c->last_cmd_step    = 0u;
    c->cont_running     = 0u;

    fz_u32 init_cps = 512u;
    if (c->total_dist > 16000u)      init_cps = 2048u;
    else if (c->total_dist > 4000u)  init_cps = 1024u;
    else if (c->total_dist < 150u)   init_cps = 256u;
    c->cps_q8           = init_cps;
    c->peak_tick_delta  = 0u;

    c->opp_ticks        = 0u;
    c->stall_ticks      = 0u;
    c->settle_ticks     = 0u;
    c->best_rem         = c->total_dist;

    c->status           = FIZ_STEP_RUNNING;
    c->abort_reason     = FIZ_ERR_OK;
    c->last_ref_pos     = start_pos;
    c->last_u_q16       = 0u;
    c->last_s_q16       = 0u;
}

static inline void fiz_leg_emit_stop(fiz_leg_ctrl_t *c, fiz_cmd_t *out, fz_u32 status, fz_u32 reason) {
    out->kind        = FIZ_CMD_STOP;
    out->dir         = 0;
    out->step        = 0u;
    out->stop_cont   = c->cont_running;
    c->cont_running  = 0u;
    c->last_cmd_dir  = 0;
    c->last_cmd_kind = FIZ_CMD_STOP;
    c->last_cmd_step = 0u;
    c->status        = status;
    c->abort_reason  = reason;
}

static inline fz_u32 fiz_leg_step(fiz_leg_ctrl_t *c, fz_u32 meas_pos, fz_u32 meas_lens_id,
                                  fz_u32 read_err, fz_u32 cancel_reason, fz_u32 dt_ms,
                                  fiz_cmd_t *out_cmd) {
    out_cmd->kind      = FIZ_CMD_NONE;
    out_cmd->dir       = 0;
    out_cmd->step      = 0u;
    out_cmd->stop_cont = 0u;

    if (cancel_reason != FIZ_ERR_OK) {
        fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, cancel_reason);
        return FIZ_STEP_ABORT;
    }
    if (read_err != 0u || meas_lens_id == 0u) {
        fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_NO_LENS);
        return FIZ_STEP_ABORT;
    }
    if (c->expected_lens_id != 0u && meas_lens_id != c->expected_lens_id) {
        fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_LENS_SWAP);
        return FIZ_STEP_ABORT;
    }
    if (c->total_dist <= c->settle_tol || c->travel_dir == 0) {
        c->last_u_q16 = FIZ_Q16_ONE;
        c->last_s_q16 = FIZ_Q16_ONE;
        c->last_ref_pos = c->target_pos;
        fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_DONE, FIZ_ERR_OK);
        return FIZ_STEP_DONE;
    }

    if (dt_ms == 0u) dt_ms = FIZ_TICK_MS;
    if (dt_ms > 250u) dt_ms = 250u;
    c->elapsed_ms += dt_ms;
    c->tick_count++;

    fz_i64 tick_delta = c->has_prev ? ((fz_i64)meas_pos - (fz_i64)c->prev_pos) : 0;
    fz_u64 abs_delta  = (fz_u64)fiz_abs_i64(tick_delta);

    /* Ironclad Manual Focus Ring Override Guard */
    fz_u32 soft_opp = c->total_dist / 80u;
    if (soft_opp < 6u)  soft_opp = 6u;
    if (soft_opp > 40u) soft_opp = 40u;

    fz_u32 hard_opp = c->total_dist / 32u;
    if (hard_opp < 18u)  hard_opp = 18u;
    if (hard_opp > 120u) hard_opp = 120u;

    fz_u32 coast_thr = c->total_dist / 40u;
    if (coast_thr < 14u) coast_thr = 14u;
    if (coast_thr > 90u) coast_thr = 90u;

    if (c->tick_count > 1u && c->has_prev) {
        if (c->last_cmd_dir != 0) {
            fz_i64 along = tick_delta * (fz_i64)c->last_cmd_dir;
            if (along < -(fz_i64)hard_opp) {
                fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_RING_OVERRIDE);
                return FIZ_STEP_ABORT;
            }
            if (along < -(fz_i64)soft_opp) {
                c->opp_ticks++;
                if (c->opp_ticks >= 2u) {
                    fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_RING_OVERRIDE);
                    return FIZ_STEP_ABORT;
                }
            } else {
                c->opp_ticks = 0u;
            }
            if (c->last_cmd_kind == FIZ_CMD_MF_STEP && c->last_cmd_step > 0u) {
                fz_u64 expected = ((fz_u64)c->last_cmd_step * (fz_u64)c->cps_q8) >> 8u;
                fz_u64 bound = expected * 5u;
                if (c->peak_tick_delta > 0u && (fz_u64)c->peak_tick_delta * 4u > bound) {
                    bound = (fz_u64)c->peak_tick_delta * 4u;
                }
                fz_u64 min_b = (fz_u64)hard_opp * 3u;
                if (min_b < 120ULL) min_b = 120ULL;
                if (bound < min_b) bound = min_b;
                if (c->tick_count >= 5u && abs_delta > bound) {
                    fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_RING_OVERRIDE);
                    return FIZ_STEP_ABORT;
                }
            }
        } else {
            if (abs_delta >= (fz_u64)coast_thr) {
                fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_RING_OVERRIDE);
                return FIZ_STEP_ABORT;
            }
            c->opp_ticks = 0u;
        }
    }

    /* Adaptive lens sensitivity EMA (counts per PID 0x4020 step, Q8) */
    if (c->last_cmd_kind == FIZ_CMD_MF_STEP && c->last_cmd_step > 0u && c->last_cmd_dir != 0) {
        fz_i64 along = tick_delta * (fz_i64)c->last_cmd_dir;
        if (along > 0) {
            fz_u64 obs_q8 = ((fz_u64)along << 8u) / (fz_u64)c->last_cmd_step;
            if (obs_q8 < 32ULL)     obs_q8 = 32ULL;
            if (obs_q8 > 262144ULL) obs_q8 = 262144ULL;
            c->cps_q8 = (fz_u32)(((fz_u64)c->cps_q8 * 3ULL + obs_q8 + 2ULL) >> 2u);
            if ((fz_u32)along > c->peak_tick_delta) c->peak_tick_delta = (fz_u32)along;
        }
    } else if (c->last_cmd_kind == FIZ_CMD_CONTINUOUS && c->last_cmd_dir != 0) {
        fz_i64 along = tick_delta * (fz_i64)c->last_cmd_dir;
        if (along > 0 && (fz_u32)along > c->peak_tick_delta) c->peak_tick_delta = (fz_u32)along;
    }

    c->prev_pos = meas_pos;
    c->has_prev = 1u;

    fz_i64 rem_signed = (fz_i64)c->target_pos - (fz_i64)meas_pos;
    fz_u32 rem_abs    = (fz_u32)fiz_abs_i64(rem_signed);

    if (rem_abs + 1u < c->best_rem) {
        c->best_rem = rem_abs;
        c->stall_ticks = 0u;
    } else if (c->last_cmd_dir != 0 && rem_abs > c->settle_tol) {
        c->stall_ticks++;
    }

    if (c->elapsed_ms >= c->duration_ms + FIZ_HARD_TIMEOUT_PAD) {
        if (rem_abs <= c->settle_tol * 2u) {
            c->last_u_q16 = FIZ_Q16_ONE;
            c->last_s_q16 = FIZ_Q16_ONE;
            fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_DONE, FIZ_ERR_OK);
            return FIZ_STEP_DONE;
        }
        fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_TIMEOUT);
        return FIZ_STEP_ABORT;
    }
    if (c->stall_ticks >= FIZ_STALL_LIMIT_TICKS) {
        fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_ABORT, FIZ_ERR_STALL);
        return FIZ_STEP_ABORT;
    }

    /* Evaluate Cubic Hermite S-Curve reference position */
    fz_u32 u_q16 = 0u, s_q16 = 0u;
    fz_u32 ref_pos = fiz_scurve_eval(c->start_pos, c->target_pos,
                                     c->elapsed_ms, c->duration_ms, &u_q16, &s_q16);
    c->last_ref_pos = ref_pos;
    c->last_u_q16   = u_q16;
    c->last_s_q16   = s_q16;

    if (c->elapsed_ms >= c->duration_ms && rem_abs <= c->settle_tol) {
        c->settle_ticks++;
        if (c->settle_ticks >= 2u || rem_abs <= FIZ_MIN_SETTLE_TOL) {
            fiz_leg_emit_stop(c, out_cmd, FIZ_STEP_DONE, FIZ_ERR_OK);
            return FIZ_STEP_DONE;
        }
        if (c->cont_running) {
            out_cmd->kind      = FIZ_CMD_STOP;
            out_cmd->stop_cont = 1u;
            c->cont_running    = 0u;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_kind = FIZ_CMD_NONE;
        c->last_cmd_step = 0u;
        return FIZ_STEP_RUNNING;
    }
    c->settle_ticks = 0u;

    fz_i64 track_err = (fz_i64)ref_pos - (fz_i64)meas_pos;
    fz_u32 abs_err   = (fz_u32)fiz_abs_i64(track_err);
    fz_i32 err_dir   = (track_err > 0) ? 1 : ((track_err < 0) ? -1 : 0);

    /* Never chatter backwards if ahead of the curve while still short of target_pos */
    if (err_dir == 0 || (err_dir != c->travel_dir && (rem_signed * (fz_i64)c->travel_dir) >= 0)) {
        if (c->cont_running) {
            out_cmd->kind      = FIZ_CMD_STOP;
            out_cmd->stop_cont = 1u;
            c->cont_running    = 0u;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_kind = FIZ_CMD_NONE;
        c->last_cmd_step = 0u;
        return FIZ_STEP_RUNNING;
    }

    fz_u32 step_one = (c->cps_q8 + 128u) >> 8u;
    if (step_one < 1u) step_one = 1u;
    fz_u32 micro_thr = step_one * 2u;
    if (micro_thr < c->settle_tol * 2u) micro_thr = c->settle_tol * 2u;
    if (micro_thr < 6u) micro_thr = 6u;

    if (c->elapsed_ms < c->duration_ms && abs_err < (c->settle_tol > 1u ? c->settle_tol : 1u)) {
        if (c->cont_running) {
            out_cmd->kind      = FIZ_CMD_STOP;
            out_cmd->stop_cont = 1u;
            c->cont_running    = 0u;
        }
        c->last_cmd_dir  = 0;
        c->last_cmd_kind = FIZ_CMD_NONE;
        c->last_cmd_step = 0u;
        return FIZ_STEP_RUNNING;
    }

    if (abs_err <= micro_thr && rem_abs <= micro_thr * 2u) {
        out_cmd->stop_cont = c->cont_running;
        c->cont_running    = 0u;
        out_cmd->kind      = FIZ_CMD_MICRO_STEP;
        out_cmd->dir       = err_dir;
        out_cmd->step      = 1u;
        c->last_cmd_dir    = err_dir;
        c->last_cmd_kind   = FIZ_CMD_MICRO_STEP;
        c->last_cmd_step   = 1u;
        return FIZ_STEP_RUNNING;
    }

    fz_u64 req_steps = (((fz_u64)abs_err << 8u) + (fz_u64)(c->cps_q8 >> 1u)) / (fz_u64)c->cps_q8;
    if (req_steps < 1ULL) req_steps = 1ULL;

    fz_u32 total_ticks = c->duration_ms / FIZ_TICK_MS;
    if (total_ticks < 10u) total_ticks = 10u;
    fz_u64 max_counts_tick = ((fz_u64)c->total_dist * 3ULL) / (fz_u64)total_ticks + (fz_u64)step_one * 2u + 8ULL;
    fz_u64 max_steps_vel   = ((max_counts_tick << 8u) + (fz_u64)(c->cps_q8 - 1u)) / (fz_u64)c->cps_q8;
    if (max_steps_vel < 2ULL) max_steps_vel = 2ULL;
    if (max_steps_vel > (fz_u64)FIZ_MAX_MF_STEP) max_steps_vel = (fz_u64)FIZ_MAX_MF_STEP;

    fz_u64 brake_dist = (fz_u64)step_one * 48ULL;
    if (brake_dist < (fz_u64)c->settle_tol * 12ULL) brake_dist = (fz_u64)c->settle_tol * 12ULL;

    if (req_steps > (fz_u64)FIZ_MAX_MF_STEP && (fz_u64)rem_abs > brake_dist &&
        c->elapsed_ms + 160u < c->duration_ms) {
        out_cmd->kind      = FIZ_CMD_CONTINUOUS;
        out_cmd->dir       = err_dir;
        out_cmd->step      = 0u;
        out_cmd->stop_cont = (c->cont_running && c->last_cmd_dir != err_dir) ? 1u : 0u;
        c->cont_running    = 1u;
        c->last_cmd_dir    = err_dir;
        c->last_cmd_kind   = FIZ_CMD_CONTINUOUS;
        c->last_cmd_step   = FIZ_MAX_MF_STEP;
        return FIZ_STEP_RUNNING;
    }

    if (req_steps > max_steps_vel) req_steps = max_steps_vel;
    if (req_steps > (fz_u64)FIZ_MAX_MF_STEP) req_steps = (fz_u64)FIZ_MAX_MF_STEP;
    if (req_steps < 1ULL) req_steps = 1ULL;

    out_cmd->stop_cont = c->cont_running;
    c->cont_running    = 0u;
    out_cmd->kind      = FIZ_CMD_MF_STEP;
    out_cmd->dir       = err_dir;
    out_cmd->step      = (fz_u32)req_steps;
    c->last_cmd_dir    = err_dir;
    c->last_cmd_kind   = FIZ_CMD_MF_STEP;
    c->last_cmd_step   = (fz_u32)req_steps;
    return FIZ_STEP_RUNNING;
}

/* =========================================================================
 * 6. 2/3/4-Cue Forward & Reverse Waypoint Sequencer with 0.5 s Cinema Dwell
 * ========================================================================= */
static inline fz_u32 fiz_build_seq_plan(const fiz_cue_slot_t cues[FIZ_NCUES],
                                        fz_u32 reverse, fz_u32 slow4s,
                                        fiz_seq_plan_t *out) {
    fz_u32 n = 0u;
    fz_u32 order[FIZ_NCUES];
    for (fz_u32 i = 0u; i < FIZ_NCUES; i++) {
        if (cues[i].valid != 0u) order[n++] = i;
    }
    out->count           = n;
    out->reverse         = reverse ? 1u : 0u;
    out->slow4s          = slow4s  ? 1u : 0u;
    out->leg_duration_ms = slow4s ? FIZ_LEG_SLOW4S_MS : FIZ_LEG_SMOOTH_MS;
    out->dwell_ms        = FIZ_DWELL_MS;
    for (fz_u32 i = 0u; i < FIZ_NCUES; i++) {
        out->wp_slot[i]    = 0u;
        out->wp_pos[i]     = 0u;
        out->wp_dist_mm[i] = 0u;
    }
    for (fz_u32 i = 0u; i < n; i++) {
        fz_u32 slot = reverse ? order[n - 1u - i] : order[i];
        out->wp_slot[i]    = slot;
        out->wp_pos[i]     = cues[slot].pos;
        out->wp_dist_mm[i] = cues[slot].dist_mm;
    }
    return n;
}

/* Initialize multi-waypoint sequence state machine. Returns 1 if valid (>= 2 cues), 0 otherwise. */
static inline int fiz_seq_sm_init(fiz_seq_sm_t *sm, const fiz_cue_slot_t cues[FIZ_NCUES],
                                  fz_u32 reverse, fz_u32 slow4s,
                                  fz_u32 start_pos, fz_u32 lens_id) {
    fz_u8 *zp = (fz_u8 *)sm;
    for (fz_u32 i = 0u; i < (fz_u32)sizeof(*sm); i++) zp[i] = 0u;

    fz_u32 n = fiz_build_seq_plan(cues, reverse, slow4s, &sm->plan);
    if (n < 2u) {
        sm->phase = FIZ_PHASE_ABORTED;
        sm->abort_reason = FIZ_ERR_NEED_2_CUES;
        return 0;
    }
    sm->leg_idx = 0u;
    sm->abort_reason = FIZ_ERR_OK;

    /* If lens isn't already sitting at wp[0], smoothly pre-roll to wp[0] first! */
    fz_u32 dist_to_wp0 = fiz_abs_u32_diff(start_pos, sm->plan.wp_pos[0]);
    if (dist_to_wp0 > FIZ_MAX_SETTLE_TOL) {
        sm->phase = FIZ_PHASE_PREROLL;
        fiz_leg_init(&sm->leg, start_pos, sm->plan.wp_pos[0], lens_id, FIZ_LEG_PREROLL_MS);
    } else {
        sm->phase = FIZ_PHASE_PULL;
        fiz_leg_init(&sm->leg, start_pos, sm->plan.wp_pos[1], lens_id, sm->plan.leg_duration_ms);
    }
    return 1;
}

/* Advance 2/3/4-cue sequencer by one 20 ms tick. Returns FIZ_STEP_RUNNING / DONE / ABORT. */
static inline fz_u32 fiz_seq_sm_step(fiz_seq_sm_t *sm, fz_u32 meas_pos, fz_u32 meas_lens_id,
                                     fz_u32 read_err, fz_u32 cancel_reason, fz_u32 dt_ms,
                                     fiz_cmd_t *out_cmd) {
    out_cmd->kind      = FIZ_CMD_NONE;
    out_cmd->dir       = 0;
    out_cmd->step      = 0u;
    out_cmd->stop_cont = 0u;

    if (sm->phase == FIZ_PHASE_DONE) return FIZ_STEP_DONE;
    if (sm->phase == FIZ_PHASE_ABORTED || sm->phase == FIZ_PHASE_IDLE) {
        out_cmd->kind = FIZ_CMD_STOP;
        return FIZ_STEP_ABORT;
    }

    if (dt_ms == 0u) dt_ms = FIZ_TICK_MS;

    /* 0.5 s Cinema Waypoint Dwell Phase (also guards against Menu open, lens swap, or manual ring touch!) */
    if (sm->phase == FIZ_PHASE_DWELL) {
        if (cancel_reason != FIZ_ERR_OK) {
            out_cmd->kind = FIZ_CMD_STOP;
            sm->phase = FIZ_PHASE_ABORTED;
            sm->abort_reason = cancel_reason;
            return FIZ_STEP_ABORT;
        }
        if (read_err != 0u || meas_lens_id == 0u) {
            out_cmd->kind = FIZ_CMD_STOP;
            sm->phase = FIZ_PHASE_ABORTED;
            sm->abort_reason = FIZ_ERR_NO_LENS;
            return FIZ_STEP_ABORT;
        }
        if (sm->leg.expected_lens_id != 0u && meas_lens_id != sm->leg.expected_lens_id) {
            out_cmd->kind = FIZ_CMD_STOP;
            sm->phase = FIZ_PHASE_ABORTED;
            sm->abort_reason = FIZ_ERR_LENS_SWAP;
            return FIZ_STEP_ABORT;
        }
        if (sm->dwell_has_prev && fiz_abs_u32_diff(meas_pos, sm->dwell_prev_pos) >= 24u) {
            out_cmd->kind = FIZ_CMD_STOP;
            sm->phase = FIZ_PHASE_ABORTED;
            sm->abort_reason = FIZ_ERR_RING_OVERRIDE;
            return FIZ_STEP_ABORT;
        }
        sm->dwell_prev_pos = meas_pos;
        sm->dwell_has_prev = 1u;
        sm->dwell_elapsed_ms += dt_ms;

        if (sm->dwell_elapsed_ms >= sm->plan.dwell_ms) {
            sm->dwells_completed++;
            /* Launch next waypoint leg */
            if (sm->leg_idx + 1u >= sm->plan.count) {
                sm->phase = FIZ_PHASE_DONE;
                out_cmd->kind = FIZ_CMD_STOP;
                return FIZ_STEP_DONE;
            }
            sm->phase = FIZ_PHASE_PULL;
            fiz_leg_init(&sm->leg, meas_pos, sm->plan.wp_pos[sm->leg_idx + 1u],
                         meas_lens_id, sm->plan.leg_duration_ms);
        }
        return FIZ_STEP_RUNNING;
    }

    /* Active PREROLL or PULL S-Curve Servo Phase */
    fz_u32 lst = fiz_leg_step(&sm->leg, meas_pos, meas_lens_id, read_err, cancel_reason, dt_ms, out_cmd);
    if (lst == FIZ_STEP_ABORT) {
        sm->phase = FIZ_PHASE_ABORTED;
        sm->abort_reason = sm->leg.abort_reason;
        return FIZ_STEP_ABORT;
    }
    if (lst == FIZ_STEP_DONE) {
        if (sm->phase == FIZ_PHASE_PREROLL) {
            /* Arrived at wp[0] -> 0.5 s cinema dwell before launching leg 0 (wp[0] -> wp[1]) */
            sm->leg_idx          = 0u;
            sm->phase            = FIZ_PHASE_DWELL;
            sm->dwell_elapsed_ms = 0u;
            sm->dwell_prev_pos   = meas_pos;
            sm->dwell_has_prev   = 1u;
            return FIZ_STEP_RUNNING;
        }
        /* Completed leg wp[leg_idx] -> wp[leg_idx + 1] */
        sm->legs_completed++;
        sm->leg_idx++;
        if (sm->leg_idx + 1u >= sm->plan.count) {
            sm->phase = FIZ_PHASE_DONE;
            return FIZ_STEP_DONE;
        }
        /* Intermediate waypoint reached -> 0.5 s cinema dwell before next leg! */
        sm->phase            = FIZ_PHASE_DWELL;
        sm->dwell_elapsed_ms = 0u;
        sm->dwell_prev_pos   = meas_pos;
        sm->dwell_has_prev   = 1u;
        return FIZ_STEP_RUNNING;
    }
    return FIZ_STEP_RUNNING;
}

/* =========================================================================
 * 7. Crisp 4-Node Cinema FIZ Cue Track HUD Renderer (640x480 RGBA4444/ABGR8888)
 *    Strictly inside y = 374..421 -> 0 px overlap on y < 48 & y >= 432!
 *    Porter-Duff UNDER Sony HUD (`dst_hud OVER src_fiz`), 0 FP!
 * ========================================================================= */
static const fz_u8 k_fiz_font5x7[48][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /*  0: ' ' */
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, /*  1: '0' */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /*  2: '1' */
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, /*  3: '2' */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E }, /*  4: '3' */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /*  5: '4' */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, /*  6: '5' */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, /*  7: '6' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /*  8: '7' */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /*  9: '8' */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, /* 10: '9' */
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 11: 'A' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, /* 12: 'B' */
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, /* 13: 'C' */
    { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }, /* 14: 'D' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, /* 15: 'E' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }, /* 16: 'F' */
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, /* 17: 'G' */
    { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 18: 'H' */
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 19: 'I' */
    { 0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C }, /* 20: 'J' */
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, /* 21: 'K' */
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }, /* 22: 'L' */
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* 23: 'M' */
    { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, /* 24: 'N' */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 25: 'O' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, /* 26: 'P' */
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, /* 27: 'Q' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }, /* 28: 'R' */
    { 0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E }, /* 29: 'S' */
    { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 30: 'T' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 31: 'U' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }, /* 32: 'V' */
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }, /* 33: 'W' */
    { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }, /* 34: 'X' */
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, /* 35: 'Y' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }, /* 36: 'Z' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06 }, /* 37: '.' */
    { 0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00 }, /* 38: ':' */
    { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 }, /* 39: '/' */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 40: '-' */
    { 0x00, 0x04, 0x02, 0x1F, 0x02, 0x04, 0x00 }, /* 41: '>' right arrow */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 42: '*' middle dot */
    { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, /* 43: '%' */
    { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E }, /* 44: '[' */
    { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E }, /* 45: ']' */
    { 0x00, 0x04, 0x08, 0x1F, 0x08, 0x04, 0x00 }, /* 46: '<' left arrow */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }  /* 47: '!' */
};

static inline fz_u32 fiz_glyph_idx(char ch) {
    fz_u8 c = (fz_u8)ch;
    if (c >= (fz_u8)'0' && c <= (fz_u8)'9') return 1u + (fz_u32)(c - (fz_u8)'0');
    if (c >= (fz_u8)'A' && c <= (fz_u8)'Z') return 11u + (fz_u32)(c - (fz_u8)'A');
    if (c >= (fz_u8)'a' && c <= (fz_u8)'z') return 11u + (fz_u32)(c - (fz_u8)'a');
    if (c == (fz_u8)'.') return 37u;
    if (c == (fz_u8)':') return 38u;
    if (c == (fz_u8)'/') return 39u;
    if (c == (fz_u8)'-') return 40u;
    if (c == (fz_u8)'>') return 41u;
    if (c == (fz_u8)'*' || c == 0xB7u) return 42u;
    if (c == (fz_u8)'%') return 43u;
    if (c == (fz_u8)'[') return 44u;
    if (c == (fz_u8)']') return 45u;
    if (c == (fz_u8)'<') return 46u;
    if (c == (fz_u8)'!') return 47u;
    return 0u;
}

static inline fz_u16 fiz_under_rgba4444(fz_u16 dst_hud, fz_u16 src_px) {
    fz_u32 sa = (fz_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    fz_u32 da = (fz_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud; /* NEVER overwrite opaque Sony native HUD! */
    fz_u32 sr = (fz_u32)((src_px >> 12u) & 0xFu);
    fz_u32 sg = (fz_u32)((src_px >>  8u) & 0xFu);
    fz_u32 sb = (fz_u32)((src_px >>  4u) & 0xFu);
    fz_u32 dr = (fz_u32)((dst_hud >> 12u) & 0xFu);
    fz_u32 dg = (fz_u32)((dst_hud >>  8u) & 0xFu);
    fz_u32 db = (fz_u32)((dst_hud >>  4u) & 0xFu);
    fz_u32 inv_da   = 15u - da;
    fz_u32 out_a225 = da * 15u + sa * inv_da;
    if (out_a225 == 0u) return 0u;
    fz_u32 w_dst = da * 15u;
    fz_u32 w_src = sa * inv_da;
    fz_u32 half  = out_a225 >> 1u;
    fz_u32 or4 = (dr * w_dst + sr * w_src + half) / out_a225;
    fz_u32 og4 = (dg * w_dst + sg * w_src + half) / out_a225;
    fz_u32 ob4 = (db * w_dst + sb * w_src + half) / out_a225;
    fz_u32 oa4 = (out_a225 + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (fz_u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

static inline fz_u32 fiz_under_abgr8888(fz_u32 dst_hud, fz_u16 src_px) {
    fz_u32 sa4 = (fz_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    fz_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;
    fz_u32 sr = ((fz_u32)((src_px >> 12u) & 0xFu)) * 17u;
    fz_u32 sg = ((fz_u32)((src_px >>  8u) & 0xFu)) * 17u;
    fz_u32 sb = ((fz_u32)((src_px >>  4u) & 0xFu)) * 17u;
    fz_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    fz_u32 dr = dst_hud & 0xFFu;
    fz_u32 dg = (dst_hud >> 8u) & 0xFFu;
    fz_u32 db = (dst_hud >> 16u) & 0xFFu;
    fz_u32 inv_da = 255u - da;
    fz_u32 w_dst  = da * 255u;
    fz_u32 w_src  = sa * inv_da;
    fz_u32 out_a  = w_dst + w_src;
    if (out_a == 0u) return 0u;
    fz_u32 half = out_a >> 1u;
    fz_u32 or8 = (dr * w_dst + sr * w_src + half) / out_a;
    fz_u32 og8 = (dg * w_dst + sg * w_src + half) / out_a;
    fz_u32 ob8 = (db * w_dst + sb * w_src + half) / out_a;
    fz_u32 oa8 = (out_a + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static inline void fiz_put_px(void *dst, fz_u32 bw, fz_u32 bh, fz_u32 rowpx, fz_u32 fmt,
                              fz_i32 x, fz_i32 y, fz_u16 px16) {
    if (x < 0 || y < 0 || (fz_u32)x >= bw || (fz_u32)y >= bh) return;
    /* Hard safe-band clamp: 0 px collision with Sony top bar (y < 48) and bottom bar (y >= 432)! */
    fz_u32 top_lim = (bh >= 460u) ? 48u : 24u;
    fz_u32 bot_lim = (bh >= 460u) ? (bh - 48u) : (bh - 24u);
    if ((fz_u32)y < top_lim || (fz_u32)y >= bot_lim) return;
    if (fmt == 1u) {
        fz_u16 *p = (fz_u16 *)dst + (fz_u32)y * rowpx + (fz_u32)x;
        *p = fiz_under_rgba4444(*p, px16);
    } else if (fmt == 2u) {
        fz_u32 *p = (fz_u32 *)dst + (fz_u32)y * rowpx + (fz_u32)x;
        *p = fiz_under_abgr8888(*p, px16);
    }
}

static inline void fiz_fill_rect(void *dst, fz_u32 bw, fz_u32 bh, fz_u32 rowpx, fz_u32 fmt,
                                 fz_i32 x0, fz_i32 y0, fz_i32 w, fz_i32 h, fz_u16 col) {
    for (fz_i32 dy = 0; dy < h; dy++) {
        for (fz_i32 dx = 0; dx < w; dx++) {
            fiz_put_px(dst, bw, bh, rowpx, fmt, x0 + dx, y0 + dy, col);
        }
    }
}

static inline void fiz_draw_text(void *dst, fz_u32 bw, fz_u32 bh, fz_u32 rowpx, fz_u32 fmt,
                                 fz_i32 x0, fz_i32 y0, const char *txt, fz_u16 col) {
    if (!txt) return;
    fz_i32 cx = x0;
    for (fz_u32 i = 0u; txt[i] != '\0' && i < 64u; i++) {
        fz_u32 gi = fiz_glyph_idx(txt[i]);
        for (fz_i32 row = 0; row < 7; row++) {
            fz_u8 bits = k_fiz_font5x7[gi][row];
            for (fz_i32 col_i = 0; col_i < 5; col_i++) {
                if ((bits & (0x10u >> col_i)) != 0u) {
                    fiz_put_px(dst, bw, bh, rowpx, fmt, cx + col_i, y0 + row, col);
                }
            }
        }
        cx += 6;
    }
}

/* Format left-side active leg header (e.g. "A->B SMOOTH", "D->C REV", "HOLD B 0.5S", "4 CUES READY") */
static inline fz_u32 fiz_format_leg_label(char *out, fz_u32 cap, const fiz_hud_snap_t *s) {
    if (!out || !s || cap < 24u) return 0u;
    fz_u32 p = 0u;
    out[0] = '\0';
    p = fiz_append_str(out, p, cap, "FIZ * ");
    if (s->phase == FIZ_PHASE_DEFER_MENU) {
        p = fiz_append_str(out, p, cap, "ARMED ");
        p = fiz_append_str(out, p, cap, s->reverse ? "D->A REV" : (s->slow4s ? "A->D SLOW 4S" : "A->D SMOOTH"));
    } else if (s->phase == FIZ_PHASE_PREROLL) {
        p = fiz_append_str(out, p, cap, "SEEK -> ");
        p = fiz_append_ch(out, p, cap, fiz_slot_letter(s->to_slot));
    } else if (s->phase == FIZ_PHASE_DWELL) {
        p = fiz_append_str(out, p, cap, "HOLD ");
        p = fiz_append_ch(out, p, cap, fiz_slot_letter(s->active_slot));
        p = fiz_append_str(out, p, cap, " 0.5S");
    } else if (s->phase == FIZ_PHASE_PULL) {
        p = fiz_append_ch(out, p, cap, fiz_slot_letter(s->from_slot));
        p = fiz_append_str(out, p, cap, "->");
        p = fiz_append_ch(out, p, cap, fiz_slot_letter(s->to_slot));
        p = fiz_append_str(out, p, cap, s->reverse ? " REV" : (s->slow4s ? " SLOW 4S" : " SMOOTH"));
    } else if (s->phase == FIZ_PHASE_DONE) {
        p = fiz_append_str(out, p, cap, s->reverse ? "D->A DONE" : "A->D DONE");
    } else {
        fz_u32 nc = 0u;
        for (fz_u32 i = 0u; i < FIZ_NCUES; i++) if ((s->cue_mask & (1u << i)) != 0u) nc++;
        p = fiz_append_u32(out, p, cap, nc);
        p = fiz_append_str(out, p, cap, (nc == 1u) ? " CUE MARKED" : " CUES READY");
    }
    return p;
}

/* Format right-side distance + progress telemetry (e.g. "1.8M * 50%", "INF") */
static inline fz_u32 fiz_format_dist_label(char *out, fz_u32 cap, const fiz_hud_snap_t *s) {
    if (!out || !s || cap < 16u) return 0u;
    fz_u32 p = 0u;
    out[0] = '\0';
    p = fiz_append_dist(out, p, cap, s->live_dist_mm, s->live_pos);
    if (s->phase == FIZ_PHASE_PULL || s->phase == FIZ_PHASE_PREROLL) {
        fz_u32 pct = (fz_u32)(((fz_u64)s->eased_prog_q16 * 100ULL + 32768ULL) >> 16u);
        if (pct > 100u) pct = 100u;
        p = fiz_append_str(out, p, cap, " * ");
        p = fiz_append_u32(out, p, cap, pct);
        p = fiz_append_ch(out, p, cap, '%');
    }
    return p;
}

/*
 * Render Crisp 4-Node Cinema FIZ Cue Track HUD on 640x480 OffBitmap (RGBA4444 / ABGR8888):
 *   Card bounds: x = 80..559 (480 px wide), y = 374..421 (48 px tall)
 *     - Top bar (`y < 48`) overlap    : 0 px
 *     - Bottom bar (`y >= 432`) overlap: 0 px (10 px breathing margin above Sony bottom bar!)
 *   Visual layout:
 *     - Top row (`y = 381..387`): "FIZ · A->B SMOOTH" (left)   "1.8M · 50%" (right)
 *     - Bottom row (`y = 396..415`): [A]══●══[B]───[C]───[D] with live moving dot & distance tags
 */
static inline void fiz_draw_hud_offbmp(void *dst, fz_u32 bw, fz_u32 bh, fz_u32 rowpx, fz_u32 fmt,
                                       const fiz_hud_snap_t *s) {
    if (!dst || !s || !s->valid || bw < 320u || bh < 240u || rowpx < bw) return;

    /* Palette (RGBA4444): Cyan Smooth, Gold Slow4s/Dwell/Armed, Teal Reverse/Done
     * All foreground elements use alpha=0xF so front-to-back Porter-Duff UNDER
     * keeps Sony HUD strictly on top while giving razor-sharp full-contrast glyphs & dot! */
    fz_u16 accent16 = 0x3CEFu; /* Cinema Cyan (#38BDF8) */
    fz_u16 rail_hi  = 0x3CEFu;
    fz_u16 rail_lo  = 0x667Fu; /* Crisp Slate Rail */
    fz_u16 glass16  = 0x111Cu; /* Translucent Leica Dark Glass */
    fz_u16 box_bg   = 0x223Fu; /* Opaque dark slate node fill */
    fz_u16 text16   = 0xFFFFu; /* Crisp White */
    fz_u16 dim16    = 0x889Fu; /* Unmarked node dim slate */

    if (s->phase == FIZ_PHASE_DEFER_MENU || s->phase == FIZ_PHASE_DWELL ||
        (s->phase == FIZ_PHASE_PULL && s->slow4s)) {
        accent16 = 0xFA2Fu; /* Warm Cinema Amber/Gold */
        rail_hi  = 0xFA2Fu;
    } else if (s->reverse || s->phase == FIZ_PHASE_DONE) {
        accent16 = 0x1ECFu; /* Emerald Teal Reverse/Done */
        rail_hi  = 0x1ECFu;
    }

    fz_i32 card_w = (bw >= 600u) ? 480 : (fz_i32)(bw - 32u);
    fz_i32 card_h = 48;
    fz_i32 x0     = ((fz_i32)bw - card_w) / 2;
    fz_i32 y0     = (bh >= 460u) ? ((fz_i32)bh - 106) : ((fz_i32)bh - 76); /* y = 374..421 on 640x480 */

    fz_i32 rail_y = y0 + 31; /* y = 405 on 640x480 */
    fz_i32 node_x[FIZ_NCUES];
    fz_i32 span = card_w - 96;
    for (fz_u32 i = 0u; i < FIZ_NCUES; i++) {
        node_x[i] = x0 + 48 + (span * (fz_i32)i) / 3;
    }

    fz_u32 seg_lo = (s->from_slot <= s->to_slot) ? s->from_slot : s->to_slot;
    fz_u32 seg_hi = (s->from_slot <= s->to_slot) ? s->to_slot   : s->from_slot;
    int pulling = (s->phase == FIZ_PHASE_PULL) ? 1 : 0;

    /* Front-to-Back Porter-Duff UNDER (`dst_existing OVER src`):
     *   Layer 0 (already in dst): Sony native HUD (never overwritten!)
     *   Layer 1: Live Moving Focus Indicator Dot (●)
     *   Layer 2: Crisp 5x7 Header Text & 4 Node Badges [A] [B] [C] [D]
     *   Layer 3: Connecting Cue Track Rails (══ active / ─── inactive)
     *   Layer 4: Card Border, 3 px Left Accent Strip & Translucent Leica Glass Backdrop */

    /* Layer 1: Live Moving Focus Indicator Dot (●) positioned by exact eased_prog_q16 */
    fz_i32 dot_x = node_x[s->active_slot < FIZ_NCUES ? s->active_slot : 0u];
    int show_dot = 0;
    if (s->phase == FIZ_PHASE_PULL && s->from_slot < FIZ_NCUES && s->to_slot < FIZ_NCUES) {
        fz_i32 sx = node_x[s->from_slot];
        fz_i32 ex = node_x[s->to_slot];
        fz_i64 d  = (fz_i64)ex - (fz_i64)sx;
        fz_i64 step_x = (d >= 0)
                        ? (fz_i64)(((fz_u64)d * (fz_u64)s->eased_prog_q16 + 32768ULL) >> 16u)
                        : -(fz_i64)(((fz_u64)(-d) * (fz_u64)s->eased_prog_q16 + 32768ULL) >> 16u);
        dot_x = sx + (fz_i32)step_x;
        show_dot = 1;
    } else if (s->phase == FIZ_PHASE_DWELL || s->phase == FIZ_PHASE_DONE) {
        dot_x = node_x[s->active_slot < FIZ_NCUES ? s->active_slot : 0u];
        show_dot = 1;
    }
    if (show_dot) {
        for (fz_i32 dy = -4; dy <= 4; dy++) {
            for (fz_i32 dx = -4; dx <= 4; dx++) {
                fz_i32 r2 = dx * dx + dy * dy;
                if (r2 <= 4) {
                    fiz_put_px(dst, bw, bh, rowpx, fmt, dot_x + dx, rail_y + dy, text16);
                } else if (r2 <= 18) {
                    fiz_put_px(dst, bw, bh, rowpx, fmt, dot_x + dx, rail_y + dy, accent16);
                }
            }
        }
    }

    /* Layer 2A: Top row header text (left: active leg label, right: live physical distance + %) */
    char left_txt[48];
    char right_txt[32];
    (void)fiz_format_leg_label(left_txt, sizeof(left_txt), s);
    fz_u32 rlen = fiz_format_dist_label(right_txt, sizeof(right_txt), s);
    fiz_draw_text(dst, bw, bh, rowpx, fmt, x0 + 14, y0 + 7, left_txt, text16);
    if (rlen > 0u) {
        fz_i32 rw = (fz_i32)(rlen * 6u - 1u);
        fiz_draw_text(dst, bw, bh, rowpx, fmt, x0 + card_w - 14 - rw, y0 + 7, right_txt, accent16);
    }

    /* Layer 2B: 4 Cue Node Badges [A], [B], [C], [D] (glyphs first, then border + opaque badge fill) */
    for (fz_u32 i = 0u; i < FIZ_NCUES; i++) {
        int marked = ((s->cue_mask & (1u << i)) != 0u) ? 1 : 0;
        int is_end = (pulling && (i == s->from_slot || i == s->to_slot)) ? 1 : 0;
        int is_cur = (s->phase == FIZ_PHASE_DWELL && i == s->active_slot) ? 1 : 0;
        int is_vis = ((s->visited_mask & (1u << i)) != 0u) ? 1 : 0;
        fz_u16 bdr = (is_end || is_cur) ? accent16 : (marked ? (is_vis ? accent16 : text16) : rail_lo);
        fz_u16 fg  = marked ? text16 : dim16;

        char ch_s[2];
        ch_s[0] = fiz_slot_letter(i);
        ch_s[1] = '\0';
        fiz_draw_text(dst, bw, bh, rowpx, fmt, node_x[i] - 2, rail_y - 3, ch_s, fg);

        fz_i32 bx0 = node_x[i] - 11;
        fz_i32 by0 = rail_y - 8;
        fz_i32 bw_n = 23;
        fz_i32 bh_n = 17;
        for (fz_i32 dy = 0; dy < bh_n; dy++) {
            for (fz_i32 dx = 0; dx < bw_n; dx++) {
                if ((dy == 0 || dy == bh_n - 1) && (dx == 0 || dx == bw_n - 1)) continue;
                int eb = (dy == 0 || dy == bh_n - 1 || dx == 0 || dx == bw_n - 1);
                fiz_put_px(dst, bw, bh, rowpx, fmt, bx0 + dx, by0 + dy, eb ? bdr : box_bg);
            }
        }
    }

    /* Layer 3: Connecting Rails between nodes i and i+1 */
    for (fz_u32 i = 0u; i < FIZ_NCUES - 1u; i++) {
        fz_i32 rx0 = node_x[i] + 13;
        fz_i32 rx1 = node_x[i + 1u] - 13;
        int seg_active = (pulling && i >= seg_lo && i < seg_hi) ? 1 : 0;
        int seg_done   = (((s->visited_mask & (1u << i)) != 0u) &&
                          ((s->visited_mask & (1u << (i + 1u))) != 0u)) ? 1 : 0;
        if (seg_active) {
            /* Double-beam glowing cinema rail (══) */
            fiz_fill_rect(dst, bw, bh, rowpx, fmt, rx0, rail_y - 2, rx1 - rx0 + 1, 2, rail_hi);
            fiz_fill_rect(dst, bw, bh, rowpx, fmt, rx0, rail_y + 1, rx1 - rx0 + 1, 2, rail_hi);
        } else if (seg_done) {
            fiz_fill_rect(dst, bw, bh, rowpx, fmt, rx0, rail_y - 1, rx1 - rx0 + 1, 2, accent16);
        } else {
            /* Crisp dashed/thin inactive track rail (───) */
            for (fz_i32 rx = rx0; rx <= rx1; rx++) {
                if (((rx - rx0) & 7) < 5) {
                    fiz_put_px(dst, bw, bh, rowpx, fmt, rx, rail_y,     rail_lo);
                    fiz_put_px(dst, bw, bh, rowpx, fmt, rx, rail_y + 1, rail_lo);
                }
            }
        }
    }

    /* Layer 4: Rounded translucent Leica glass backdrop + 1 px accent border + 3 px left strip */
    for (fz_i32 dy = 0; dy < card_h; dy++) {
        for (fz_i32 dx = 0; dx < card_w; dx++) {
            if ((dy == 0 || dy == card_h - 1) && (dx == 0 || dx == card_w - 1)) continue;
            int is_border = (dy == 0 || dy == card_h - 1 || dx == 0 || dx == card_w - 1);
            fz_u16 col = is_border ? accent16 : ((dx <= 3) ? accent16 : glass16);
            fiz_put_px(dst, bw, bh, rowpx, fmt, x0 + dx, y0 + dy, col);
        }
    }
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE31_CINE_FIZ_CUE_CORE_H */
