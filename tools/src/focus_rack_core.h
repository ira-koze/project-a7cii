/*
 * focus_rack_core.h — Pure Freestanding Fixed-Point Cinema Focus Rack S-Curve Controller,
 *                     Safety Guard Engine & 1-Press Custom Key State Machine
 *                     (focus_rack_c2_v1, Wave 15 Track 4)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Strictly freestanding: 0 floating-point, 0 libc, 0 mutable globals, 0 NVRAM.
 * Compiles identically for AArch64 (-mgeneral-regs-only -mcmodel=tiny -fPIE) and x86_64 host tests.
 */
#ifndef FOCUS_RACK_CORE_H
#define FOCUS_RACK_CORE_H

#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif
typedef unsigned int       u32;
typedef int                i32;
typedef unsigned short     u16;
typedef unsigned char      u8;

/* Speed presets (index 0..4) */
#define FR_SPEED_FAST   0u /* 1.0 s smooth S-curve */
#define FR_SPEED_MED    1u /* 2.5 s smooth S-curve (default) */
#define FR_SPEED_SLOW   2u /* 5.0 s smooth S-curve */
#define FR_SPEED_ULTRA  3u /* 8.0 s smooth S-curve */
#define FR_SPEED_SNAP   4u /* Native Sony PID 0x4175 direct preset (+ auto fallback to S-curve) */
#define FR_SPEED_COUNT  5u

/* Rack control loop timing */
#define FR_MIN_MARK_DIST      8u    /* Minimum distance |pos_a - pos_b| to prevent silent 0-distance rack (F-18) */
#define FR_TICK_MS            20u   /* 50 Hz closed-loop servo tick */
#define FR_MAX_MF_STEP        64u   /* Bounded velocity cap for PID 0x4020 step (1..255 wire range) */
#define FR_MIN_SETTLE_TOL      2u   /* Minimum deadband counts */
#define FR_MAX_SETTLE_TOL     16u   /* Maximum deadband counts */
#define FR_STALL_LIMIT_TICKS  35u   /* 700 ms zero-progress stall guard */
#define FR_NATIVE_FALLBACK_MS 320u  /* Fallback to universal closed-loop if PID 0x4175 produces 0 motion */
#define FR_HARD_TIMEOUT_PAD   3000u /* Hard deadline = duration_ms + 3.0 s */

/* Custom Key tap/hold timing thresholds */
#define FR_CK_TAP_MAX_MS       600u  /* < 600 ms   : Short tap  -> Set A -> Set B -> Rack A<->B */
#define FR_CK_PUNCH_MAX_MS    1800u  /* 600..1799ms: Med hold   -> Toggle 1:1 Standby Punch-In */
                                     /* >= 1800 ms : Long hold  -> Clear A & B */
#define FR_CK_STALE_PRESS_MS  4500u  /* Auto-reset stale press if EV_OFF was ever missed */

/* Toast accent palette (matches xpan_stills_c2_v1 v2 Cinema OSD Toast Engine verbatim) */
#define FR_ACCENT_GOLD 0u
#define FR_ACCENT_TEAL 1u
#define FR_ACCENT_CYAN 2u
#define FR_ACCENT_WARN 3u

/* Toast durations (clamped 500..4000 ms per #289 contract) */
#define FR_TOAST_SHORT_MS 1400u
#define FR_TOAST_STD_MS   1800u
#define FR_TOAST_WARN_MS  2400u

/* Error / abort reason codes */
#define FR_ERR_OK              0u
#define FR_ERR_NO_LENS         1u /* PID 0x414d error or manual / non-AF lens (lens_id == 0) */
#define FR_ERR_LENS_SWAP       2u /* us_LensID changed since A/B were recorded */
#define FR_ERR_RING_TOUCH      3u /* Manual focus ring movement / disturbance detected -> instant abort */
#define FR_ERR_USER_CANCEL     4u /* User pressed CK or Menu Stop Rack */
#define FR_ERR_SHUTDOWN        5u /* Mode/power switch or Level 38 put-back shutdown */
#define FR_ERR_STALL           6u /* Motor stalled (mechanical end-stop or AF-C conflict) */
#define FR_ERR_TIMEOUT         7u /* Exceeded hard safety deadline */
#define FR_ERR_NO_MARKS        8u /* Rack requested before both A and B were set */
#define FR_ERR_REC_MAG_GATED   9u /* Movie REC 1:1 Focus Mag safely gated off per Spec Sec 2B */
#define FR_ERR_IPC_GUARD      10u /* Cetus IPC function prologue verification failed */
#define FR_ERR_SPAWN_FAIL     11u /* pthread_create failed */
#define FR_ERR_BAD_MODE       12u /* Not in Stills (sm=2) or Movie (sm=3) mode */
#define FR_ERR_AF_CONFLICT    13u /* AF-C/AF-S mode conflicts with MF focus drive -> prompt user to set MF/DMF */
#define FR_ERR_SAME_MARK      14u /* Point A and Point B are too close (< FR_MIN_MARK_DIST) -> move focus ring (F-18) */
#define FR_ERR_NO_OPTICS      15u /* Focal length or f-number unavailable (manual/detached lens) */
#define FR_ERR_UNENCODED_LENS 16u /* Lens reports focus_dist_mm == 0 (no distance encoder) */
#define FR_ERR_MF_FAIL        17u /* Volatile PID 0x4023 MF lock failed prologue or Cetus IPC guard */

/* Deferred Menu-Exit Auto-Fire action codes (when clicked while Menu is open!) */
#define FR_DEF_NONE            0u
#define FR_DEF_PUNCH_IN        1u /* Auto-fire 1:1 Punch-In upon LiveView return */
#define FR_DEF_RACK_AB         2u /* Auto-fire Rack A<->B upon LiveView return */
#define FR_DEF_SET_A           3u /* Fallback: auto-capture Point A upon LiveView return */
#define FR_DEF_SET_B           4u /* Fallback: auto-capture Point B upon LiveView return */
#define FR_DEF_HYPERFOCAL      5u /* Wave 24: Auto-fire 1-Click Hyperfocal Servo Lock upon LiveView return */

#define FR_DEFER_POLL_MS       40u    /* Poll ScreenManager z-order every 40 ms */
#define FR_DEFER_SETTLE_MS     120u   /* Settle delay after Menu closes before firing IPC */
#define FR_DEFER_TIMEOUT_MS    20000u /* Auto-cancel armed Menu action after 20 s */

/* Live View Armed HUD Pill sentinel (no progress bar) */
#define FR_HUD_NO_PROG         0xFFFFFFFFu

/* Controller step command output (executed by hardware IPC layer) */
#define FR_CMD_NONE           0u /* Maintain idle/coast */
#define FR_CMD_STOP           1u /* Stop motor cleanly (PID 0x4069=0; + 0x4175 cmd=6 if native) */
#define FR_CMD_CONTINUOUS     2u /* PID 0x4069 continuous drive (dir = -1 Near, +1 Far) */
#define FR_CMD_MF_STEP        3u /* PID 0x4020 bounded proportional step (dir, step 1..64) */
#define FR_CMD_MICRO_STEP     4u /* PID 0x40dd ultra-fine micro-step (dir = -1 Near, +1 Far) */
#define FR_CMD_NATIVE_PRESET  5u /* PID 0x4175 Sony native direct focus target */

/* Controller step status */
#define FR_STEP_RUNNING       0u
#define FR_STEP_DONE          1u
#define FR_STEP_ABORT         2u

/* Custom Key decoded action */
#define FR_CK_ACT_NONE        0u
#define FR_CK_ACT_CANCEL_RACK 1u
#define FR_CK_ACT_SET_A       2u
#define FR_CK_ACT_SET_B       3u
#define FR_CK_ACT_RACK_AB     4u
#define FR_CK_ACT_PUNCH_IN    5u
#define FR_CK_ACT_CLEAR_AB    6u

struct fr_cmd {
    u32 kind;      /* FR_CMD_* */
    i32 dir;       /* -1 = Near (decreasing pos or toward near), +1 = Far, 0 = none */
    u32 step;      /* 1..FR_MAX_MF_STEP for FR_CMD_MF_STEP; target_pos for FR_CMD_NATIVE_PRESET */
    u32 speed;     /* focus_speed for FR_CMD_NATIVE_PRESET (0..7) */
    u32 stop_cont; /* 1 if PID 0x4069 continuous was active and must be stopped first */
};

struct fr_ctrl {
    /* Immutable trajectory parameters for current rack */
    u32 start_pos;
    u32 target_pos;
    u32 expected_lens_id;
    u32 duration_ms;
    u32 total_dist;
    u32 settle_tol;
    i32 travel_dir;       /* +1 if target_pos > start_pos, -1 if target_pos < start_pos */
    u32 use_native;       /* 1 if started in SPEED_SNAP (PID 0x4175), 0 for universal S-curve */
    u32 native_sent;      /* 1 once PID 0x4175 command has been issued */
    u32 native_fallback;  /* 1 if native failed to move lens and fell back to universal S-curve */

    /* Live closed-loop adaptive estimator & safety state */
    u32 elapsed_ms;
    u32 tick_count;
    u32 prev_pos;
    u32 has_prev;
    i32 last_cmd_dir;     /* -1, 0, +1 */
    u32 last_cmd_kind;    /* FR_CMD_* */
    u32 last_cmd_step;    /* last commanded step size */
    u32 cont_running;     /* 1 if PID 0x4069 continuous drive is currently energized */

    /* Adaptive lens sensitivity (counts per MF step, Q8 fixed-point: 256 = 1.0 count/step) */
    u32 cps_q8;
    u32 peak_tick_delta;  /* Largest observed normal single-tick delta (for velocity runaway guard) */

    /* Safety counters */
    u32 opp_ticks;        /* Consecutive ticks moving opposite commanded direction */
    u32 stall_ticks;      /* Consecutive ticks with zero progress while error > settle_tol */
    u32 settle_ticks;     /* Consecutive ticks inside deadband */
    u32 best_rem;         /* Closest remaining distance seen so far */

    /* Result / abort telemetry */
    u32 status;           /* FR_STEP_* */
    u32 abort_reason;     /* FR_ERR_* */
    i32 last_ref_pos;
    i32 last_err;
};

struct fr_ck_state {
    u64 press_ms;
    u32 pressed;
    u32 consumed_cancel;
};

static inline u32 fr_speed_duration_ms(u32 speed_idx) {
    switch (speed_idx) {
        case FR_SPEED_FAST:  return 1000u;
        case FR_SPEED_MED:   return 2500u;
        case FR_SPEED_SLOW:  return 5000u;
        case FR_SPEED_ULTRA: return 8000u;
        case FR_SPEED_SNAP:  return 1200u; /* fallback S-curve duration if native unsupported */
        default:             return 2500u;
    }
}

static inline u32 fr_abs_u32_diff(u32 a, u32 b) {
    return (a >= b) ? (a - b) : (b - a);
}

static inline i64 fr_abs_i64(i64 x) {
    return (x < 0) ? -x : x;
}

/* Fixed-point Q16 Hermite smoothstep: u in [0..65536] -> s in [0..65536] */
static u32 fr_hermite_q16(u32 u_q16);

/* Evaluate S-curve reference focus position at elapsed_ms */
static u32 fr_scurve_eval(u32 start_pos, u32 target_pos, u32 elapsed_ms, u32 duration_ms);

/* Initialize closed-loop rack controller for a pull from start_pos -> target_pos */
static void fr_ctrl_init(struct fr_ctrl *c, u32 start_pos, u32 target_pos,
                         u32 lens_id, u32 speed_idx);

/* Execute one 20 ms closed-loop servo + safety guard tick */
static u32 fr_ctrl_step(struct fr_ctrl *c, u32 meas_pos, u32 meas_lens_id,
                        u32 read_err, u32 cancel_or_shutdown, u32 dt_ms,
                        struct fr_cmd *out_cmd);

/* Custom Key 1-press state machine handlers */
static u32 fr_ck_hold_stage(u64 held_ms);
static u32 fr_ck_on_press(struct fr_ck_state *ck, u64 now_ms, u32 rack_active);
static u32 fr_ck_on_release(struct fr_ck_state *ck, u64 now_ms,
                            u32 has_a, u32 has_b);

/* Choose which mark (1=A, 2=B) to rack toward given current live focus position */
static u32 fr_choose_rack_target(u32 cur_pos, u32 pos_a, u32 pos_b, u32 last_target_mark);

/* =========================================================================
 * Wave 24: Thin-Lens Hyperfocal & Live Near/Far DoF + Closed-Loop Diopter Servo
 * ========================================================================= */
#define FR_HYP_DIST_INF_MM    0x7FFFFFFFu
#define FR_HYP_COC_FF_UM      29u   /* 0.029 mm Full-Frame CoC */
#define FR_HYP_COC_APSC_UM    19u   /* 0.019 mm APS-C / S35 CoC */
#define FR_HYP_MAX_TIMEOUT_MS 8000u /* Hard timeout for closed-loop hyperfocal seek (long-throw primes!) */
#define FR_HYP_STALL_LIMIT    40u   /* 800 ms stall guard */
#define FR_HYP_DIST_WAIT_LIM  35u   /* 700 ms AF-C -> MF NID_FOCUS_POS_DISP wakeup window */
#define FR_HYP_WAKE_START      4u   /* 80 ms before gentle zero-net +/-2 MF wake nudges */

struct fr_hyp_ctrl {
    u32 target_h_mm;        /* Exact thin-lens hyperfocal distance H (mm) */
    u32 aim_mm;             /* Aim distance = 1.04 * H (ensures far == INF across encoder quantization!) */
    u32 hi_band_mm;         /* Upper acceptance bound = 1.125 * H (strictly keeps near ~ H/2, far == INF) */
    u32 aim_ud;             /* Aim in micro-diopters: 10^9 / aim_mm */
    u32 expected_lens_id;
    u32 elapsed_ms;
    u32 tick_count;
    u32 prev_pos;
    u32 prev_dist_mm;
    u32 has_prev;
    i32 last_cmd_dir;
    u32 last_cmd_step;
    u32 best_err_ud;
    u32 stall_ticks;
    u32 opp_ticks;
    u32 settle_ticks;
    u32 dist_wait_ticks;    /* Ticks waiting for AF-C -> MF focus_dist_mm wakeup */
    u32 wake_nudges;        /* Bounded zero-net +/-2 MF wake nudges issued (max 4) */
    u32 cooldown_ticks;     /* Settle coast ticks waiting for CP Event 0x1D5 refresh */
    u32 cmd_age_ticks;      /* Ticks elapsed since last drive command */
    u32 lagged_pipeline;    /* 1 once Event 0x1D5 is observed lagging behind PID 0x414d */
    u32 cmd_origin_dist;    /* focus_dist_mm when last drive step was issued */
    u32 drive_origin_pos;   /* meas_pos when last drive step was issued */
    u32 zero_move_drives;   /* Consecutive settled drives with 0 encoder delta (end-stop brake) */
    u32 prev_ud;            /* Previous observed micro-diopters */
    u32 ud_per_step;        /* Adaptive micro-diopters per PID 0x4020 step (0 = uncalibrated) */
    i32 last_travel_dir;    /* Last error polarity (+1 Far, -1 Near) */
    u32 crossings;          /* Sign crossings across aim_mm (coarse LUT bracket lock) */
    u32 status;
    u32 abort_reason;
};

/* Normalize Ver. 2.01 appFw.so optical registers:
 *   raw_focal_x10  (0x7eaf728): 0.1 mm units (350 -> 35 mm)
 *   raw_fno_x100   (0x7e69db8): f-number * 100 (280 -> 28 = f/2.8), with cine-iris rational fallback */
static void fr_normalize_optics(u32 raw_focal_x10, u16 raw_fno_x100,
                                u32 raw_cine_num, u32 raw_cine_den,
                                u32 *out_focal_mm, u16 *out_fno_x10);

/* Pure 64-bit integer thin-lens Hyperfocal & Near/Far DoF calculator (0 float!) */
static int fr_calc_dof_mm(u32 focal_mm, u16 fno_x10, u32 focus_dist_mm, u32 apsc_mode,
                          u32 *out_h_mm, u32 *out_near_mm, u32 *out_far_mm);

/* Diopter helper: dist_mm -> micro-diopters (10^9 / dist_mm; INF -> 0) */
static u32 fr_dist_to_udiopter(u32 dist_mm);

/* Initialize & step closed-loop diopter-space hyperfocal servo controller */
static void fr_hyp_ctrl_init(struct fr_hyp_ctrl *c, u32 h_mm, u32 start_pos,
                             u32 start_dist_mm, u32 lens_id);
static u32  fr_hyp_ctrl_step(struct fr_hyp_ctrl *c, u32 meas_pos, u32 meas_dist_mm,
                             u32 meas_lens_id, u32 read_err, u32 cancel_or_shutdown,
                             u32 dt_ms, struct fr_cmd *out_cmd);

/* =========================================================================
 * Wave 25: Universal In-Body Software AF Focus Range Limiter [pos_A .. pos_B]
 * ========================================================================= */
#define FR_LIM_HYST_TICKS       2u    /* +/- 2 ticks hysteresis band outside [pos_lo, pos_hi] */
#define FR_LIM_COOLDOWN_TICKS   3u    /* 60 ms cooldown after PID 0x4175 clamp to avoid IPC spam */
#define FR_LIM_RING_PAUSE_TICKS 25u   /* 500 ms yield when operator manually twists focus ring */

#define FR_LIM_ACT_INSIDE       0u    /* Focus inside [lo-2..hi+2] -> 0 IPC */
#define FR_LIM_ACT_CLAMP        1u    /* Focus exited zone -> clamp back via PID 0x4175(cmd=0) */
#define FR_LIM_ACT_RING_PAUSE   2u    /* Manual MF mode or ring override detected -> yield */
#define FR_LIM_ACT_NO_LENS      3u    /* Transient read error or manual/detached lens */
#define FR_LIM_ACT_LENS_SWAP    4u    /* us_LensID changed -> auto-disarm limiter */

struct fr_lim_ctrl {
    u32 pos_lo;
    u32 pos_hi;
    u32 expected_lens_id;
    u32 margin;
    u32 cooldown;
    u32 ring_pause;
    u32 prev_pos;
    u32 has_prev;
    i32 last_clamp_dir;       /* +1 clamped toward lo, -1 clamped toward hi, 0 none */
    u32 last_clamp_target;
};

static u16  fr_mm_to_dm_u16(u32 dist_mm);
static void fr_lim_ctrl_init(struct fr_lim_ctrl *c, u32 pos_a, u32 pos_b, u32 lens_id);
static u32  fr_lim_ctrl_step(struct fr_lim_ctrl *c, u32 meas_pos, u32 meas_lens_id,
                             u32 read_err, u32 focus_mode, u32 *out_target);

#endif /* FOCUS_RACK_CORE_H */
