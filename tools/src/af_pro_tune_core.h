/*
 * af_pro_tune_core.h -- Wave 38: AF Pro & Melanin-Safe Face AE Tuning Core FSM
 *                       Pure-Integer Freestanding Header (`af_pro_tune_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * 100% Ver. 2.01 Disassembly-Verified Volatile RAM-Only Architecture (0 NAND, 0 NVRAM):
 *   Drives 11 verified mutex-wrapped Ver. 2.01 Cetus IPCs + volatile PRM RAM sync:
 *     - PID 0x40B3 (0x034CD408 -> 0x03541D2C) / PRM 0x0B42 (0x07E7B628): Stills AF-C Track Sens (0..4 = 1 Locked-on..5 Responsive)
 *     - PID 0x40B6 (0x034CCF88 -> 0x03542B40) / PRM 0x0B45 (0x07E7B688): Movie AF Transition Speed (0..6 = 1 Slow..7 Fast)
 *     - PID 0x40A1 (0x034CD288 -> 0x03542010) / PRM 0x0B44 (0x07E7B668): Movie AF Subject Shift Sens (0..4 = 1 Locked-on..5 Responsive)
 *     - PID 0x4062 (0x034CCEC8 -> 0x03542BF4) / PRM 0x0B3B/0x0B3C (0x07E7B538/558): AF-S & AF-C Priority Set (0=AF, 1=Release, 2=Balanced)
 *     - PID 0x4101 (0x034CD248 -> 0x03542098) / PRM 0x0AE4 (0x07E7AA48): Aperture Drive in AF (0=Focus Prio, 1=Standard, 2=Silent Prio)
 *     - PID 0x40E9 (0x034CC788 -> 0x035437AC) / PRM 0x0B3D (0x07E7B578): Face Priority in Multi Metering (0=ON, 1=OFF)
 *     - PID 0x4010 (0x034CC488 -> 0x03543F5C) / PRM 0x061E/0x061F (0x07E6F9A8/9D0): DRO Mode (0=Off,1=On) + Level (0=Auto,1..5=Lv1..Lv5)
 *     - PID 0x4002 (0x034CD488 -> 0x03541CA4) / PRM 0x0B47 (0x07E7B6C8): AF Illuminator (0=Auto, 1=Off)
 *     - PID 0x40E8 (0x034CC308 -> 0x035445CC) & PID 0x408C (0x034CF788 -> 0x03544328) / PRM 0x07C4 (0x07E72E88): Subject Recog in AF (0=ON, 1=OFF)
 *     - PID 0x406F (0x034CC508 -> 0x03543E38) / 0x07E55CA0: Bounded Anti-Hunt Focus Hold (0=Release, 1=Hold)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef AF_PRO_TUNE_CORE_H
#define AF_PRO_TUNE_CORE_H

typedef unsigned char      afpr_u8;
typedef unsigned short     afpr_u16;
typedef unsigned int       afpr_u32;
typedef int                afpr_i32;
typedef unsigned long long afpr_u64;

#define AFPR_MAGIC                 0x52504641u /* 'AFPR' */
#define AFPR_VERSION               1u
#define UX_SRC_AFPRO               48u

/* Menu rows on dead-parent leaf didx=0x00A1 (0x05A28368, grp=160, parent 0x00A0 vis4c=0/vis4e=0)
 * + 6 100%-orphan sole-owned dead rows from didx=0x05F6 (0x059BDA38..0x059BDDD0, aliases 5195..5200) */
#define AFPR_ROW_OFF               0u /* Plain "Off" -- bit-exact stock volatile restore */
#define AFPR_ROW_SPORTS_LOCK       1u /* AF-C Sports Lock (Fast + Sticky + 320ms guard)  */
#define AFPR_ROW_MELANIN_AE        2u /* Melanin-Safe AE+AF (Face-AE Off + DRO Lv2 + Eye)*/
#define AFPR_ROW_LOW_LIGHT         3u /* Low-Light Dim-Face (Focus Iris + Illum + Sticky)*/
#define AFPR_ROW_CINEMA_RACK       4u /* Cinema Rack Smooth (Speed 2 + Shift 1 + Silent) */
#define AFPR_ROW_ANTIHUNT_HUD      5u /* Anti-Hunt + HUD (0 PRM override, adaptive hold) */
#define AFPR_NROWS                 6u

/* Verified Ver. 2.01 enum values (100% disassembly-proven from appFw.so tables) */
/* PRM 0x0B42 / PID 0x40B3 (STILL_IMAGE_AF_TRACK_SENS @ 0x05898718 -> jtbl 0x04C7CF5C) */
#define AFPR_STILL_SENS_1_LOCKED   0u
#define AFPR_STILL_SENS_2          1u
#define AFPR_STILL_SENS_3_STD      2u
#define AFPR_STILL_SENS_4          3u
#define AFPR_STILL_SENS_5_RESP     4u
#define AFPR_STILL_SENS_MAX        4u

/* PRM 0x0B45 / PID 0x40B6 (MOVIE_AF_TRANSITION_SPEED @ 0x05898428 -> jtbl 0x04C7CF48) */
#define AFPR_MOV_SPD_1_SLOW        0u
#define AFPR_MOV_SPD_2             1u
#define AFPR_MOV_SPD_3             2u
#define AFPR_MOV_SPD_4             3u
#define AFPR_MOV_SPD_5             4u
#define AFPR_MOV_SPD_6             5u
#define AFPR_MOV_SPD_7_FAST        6u
#define AFPR_MOV_SPD_MAX           6u

/* PRM 0x0B44 / PID 0x40A1 (MOVIE_AF_SUBJ_SHIFT_SENS @ 0x05895BA8 -> jtbl 0x04C7CF54) */
#define AFPR_MOV_SENS_1_LOCKED     0u
#define AFPR_MOV_SENS_2            1u
#define AFPR_MOV_SENS_3            2u
#define AFPR_MOV_SENS_4            3u
#define AFPR_MOV_SENS_5_RESP       4u
#define AFPR_MOV_SENS_MAX          4u

/* PRM 0x0B3B/0x0B3C / PID 0x4062 (AF_S/AF_C_PRIORITY_SETUP @ 0x058810C8 -> 0x0351D660) */
#define AFPR_PRIO_AF               0u
#define AFPR_PRIO_RELEASE          1u
#define AFPR_PRIO_BALANCED         2u
#define AFPR_PRIO_MAX              2u

/* PRM 0x0AE4 / PID 0x4101 (STL_APERTURE_DRIVE_IN_AF @ 0x05895F28 -> jtbl 0x04C7CF50) */
#define AFPR_IRIS_FOCUS_PRIO       0u /* wire 1 */
#define AFPR_IRIS_STANDARD         1u /* wire 0 */
#define AFPR_IRIS_SILENT_PRIO      2u /* wire 2 */
#define AFPR_IRIS_MAX              2u

/* PRM 0x0B3D / PID 0x40E9 (FACE_DETECTION_IN_MULTI @ 0x05893998 -> 0x03526488) */
#define AFPR_FACE_AE_ON            0u /* wire 1 */
#define AFPR_FACE_AE_OFF           1u /* wire 0 */
#define AFPR_FACE_AE_MAX           1u

/* PRM 0x061E/0x061F / PID 0x4010 (DRO @ 0x05862518 / 0x0588C728 -> jtbl 0x04C7CF28) */
#define AFPR_DRO_MODE_OFF          0u
#define AFPR_DRO_MODE_ON           1u
#define AFPR_DRO_LV_AUTO           0u /* wire 1 */
#define AFPR_DRO_LV1               1u /* wire 3 */
#define AFPR_DRO_LV2               2u /* wire 4 */
#define AFPR_DRO_LV3               3u /* wire 5 */
#define AFPR_DRO_LV4               4u /* wire 6 */
#define AFPR_DRO_LV5               5u /* wire 7 */
#define AFPR_DRO_LV_MAX            5u

/* PRM 0x0B47 / PID 0x4002 (STILL_IMAGE_AF_ILLUMINATOR @ 0x0589B128 -> 0x03541CA4) */
#define AFPR_AF_LIGHT_AUTO         0u
#define AFPR_AF_LIGHT_OFF          1u
#define AFPR_AF_LIGHT_MAX          1u

/* PRM 0x07C4 / PID 0x40E8 & 0x408C (FACE_PRIORITY_IN_AF @ 0x058850C8) */
#define AFPR_FACE_AF_ON            0u
#define AFPR_FACE_AF_OFF           1u
#define AFPR_FACE_AF_MAX           1u

/* Parameter override bitmask */
#define AFPR_BIT_STILL_SENS        (1u << 0)
#define AFPR_BIT_MOV_SPEED         (1u << 1)
#define AFPR_BIT_MOV_SENS          (1u << 2)
#define AFPR_BIT_PRIO              (1u << 3) /* AF-S & AF-C Priority Set (paired PID 0x4062) */
#define AFPR_BIT_IRIS_DRIVE        (1u << 4)
#define AFPR_BIT_FACE_AE           (1u << 5)
#define AFPR_BIT_DRO               (1u << 6) /* DRO mode + level (paired PID 0x4010) */
#define AFPR_BIT_AF_LIGHT          (1u << 7)
#define AFPR_BIT_FACE_AF           (1u << 8)
#define AFPR_BIT_ALL_KNOBS         0x1FFu

/* Live AF subject states */
#define AFPR_SUBJ_IDLE             0u
#define AFPR_SUBJ_SEARCH           1u
#define AFPR_SUBJ_TRACK            2u
#define AFPR_SUBJ_FACE             3u
#define AFPR_SUBJ_EYE              4u
#define AFPR_SUBJ_HOLD             5u

/* Ver. 2.01 PRM 0x252 AF Lock values (NID 0x2004 -> 0x0352110C) */
#define AFPR_AF_LOCK_CLEAR         0u
#define AFPR_AF_LOCK_CMP           1u /* ONLY value meaning confirmed AF lock! */
#define AFPR_AF_LOCK_FOCUSING      2u
#define AFPR_AF_LOCK_ALERT         3u
#define AFPR_AF_LOCK_UNFOCUSING    4u

/* Timing constants (ms) */
#define AFPR_TICK_MS               40u   /* 25 Hz AF monitor */
#define AFPR_GAP_RESET_MS          240u  /* Reset tracking baseline after gap */
#define AFPR_RING_FRESH_TTL        7u    /* 280 ms freshness TTL @ 25 Hz */
#define AFPR_TELEM_TOAST_MS        1800u /* HUD toast refresh cadence in telemetry modes */
#define AFPR_REC_TOAST_COOLDOWN    1200u /* Quiet toast filter while Movie REC active */
#define AFPR_DIST_JUMP_MIN_MM      280u  /* Ignore focus breathing < 28 cm */
#define AFPR_MIN_GOOD_DIST_MM      400u  /* Foreground snap guard floor */

/* Error codes */
#define AFPR_OK                    0u
#define AFPR_ERR_NO_DLSYM          1u
#define AFPR_ERR_PTHREAD           2u
#define AFPR_ERR_IPC               3u
#define AFPR_ERR_FAULT_DISARM      4u

/* Snapshot of all 11 tunable Ver. 2.01 volatile AF/AE PRMs */
typedef struct afpr_prm_vals {
    afpr_u32 still_sens;  /* PRM 0x0B42 (0..4) */
    afpr_u32 mov_speed;   /* PRM 0x0B45 (0..6) */
    afpr_u32 mov_sens;    /* PRM 0x0B44 (0..4) */
    afpr_u32 af_s_prio;   /* PRM 0x0B3B (0..2) */
    afpr_u32 af_c_prio;   /* PRM 0x0B3C (0..2) */
    afpr_u32 iris_drive;  /* PRM 0x0AE4 (0..2) */
    afpr_u32 face_ae;     /* PRM 0x0B3D (0..1) */
    afpr_u32 dro_mode;    /* PRM 0x061E (0..1) */
    afpr_u32 dro_level;   /* PRM 0x061F (0..5) */
    afpr_u32 af_light;    /* PRM 0x0B47 (0..1) */
    afpr_u32 face_af;     /* PRM 0x07C4 (0..1) */
} afpr_prm_vals_t;

typedef struct afpr_preset_spec {
    afpr_u32        mask;          /* Bitmask of AFPR_BIT_* overridden by this preset */
    afpr_u32        hold_cap_ms;   /* Anti-hunt focus-hold cap (0 = disabled / RO) */
    afpr_u32        hud_toasts;    /* 1 = periodic live HUD telemetry toasts */
    afpr_u32        allow_hold;    /* 1 = allow bounded PID 0x406F anti-hunt hold */
    afpr_prm_vals_t vals;
} afpr_preset_spec_t;

/* Dual-read live box observation from Ver. 2.01 frame_info_holder (0x0955D6E0) */
typedef struct afpr_obs_copy {
    afpr_i32 x;
    afpr_i32 y;
    afpr_u32 side;
    afpr_u32 score;        /* lower = stronger confidence (0..255) */
    afpr_u32 weak_matches;
    afpr_u32 lost;
} afpr_obs_copy_t;

typedef struct afpr_sample {
    afpr_u64        now_ms;
    afpr_u32        sysmode;       /* 2=Stills, 3=Movie, 4=Playback (0x07E5D428) */
    afpr_u32        rec_active;    /* 1 while Movie REC active */
    afpr_u32        in_menu;       /* 1 while camera menu/playback screen active */
    afpr_u32        focus_mode;    /* 6=MF (0x07E706C0) */
    afpr_u32        hw_fh_state;   /* PID 0x406F live state (0x07E55CA0) */
    afpr_u32        af_lock;       /* PRM 0x252 (0x07E65760): 1=CMP ONLY */
    afpr_u32        eye_lock;      /* 0x07E657B0: 1..2 = eye/subject locked */
    afpr_u32        track_active;  /* 0x07E668E8 / 0x07E81F98 */
    afpr_u32        ring_fresh;    /* 1 if frame_info_holder face/trk ring updated */
    afpr_u32        dist_mm;       /* live lens encoder focus distance mm (0x07E829D8) */
    afpr_u32        inverted_180;  /* 1 if overhead 180-deg inverted posture */
    afpr_obs_copy_t primary;
    afpr_obs_copy_t shadow;
} afpr_sample_t;

/* Peer HUD telemetry exported @ H.data + 0x0200 (magic 'AFPR') */
typedef struct afpr_peer_telem {
    afpr_u32 magic;            /* AFPR_MAGIC ('AFPR') */
    afpr_u32 version;          /* AFPR_VERSION (1) */
    afpr_u32 mode;             /* AFPR_ROW_* */
    afpr_u32 subj_state;       /* AFPR_SUBJ_* */
    afpr_u32 confidence_pct;   /* 0..100 */
    afpr_u32 dist_mm;          /* live lens distance mm */
    afpr_u32 holding;          /* 1 = anti-hunt PID 0x406F active */
    afpr_u32 hold_elapsed_ms;  /* current hold duration ms */
    afpr_u32 active_mask;      /* bitmask of active Ver. 2.01 PRM overrides */
    afpr_u32 hold_events;      /* cumulative distractor suppressions */
    afpr_u32 dist_guard_hits;  /* cumulative foreground depth-snap rejections */
    afpr_u32 hunt_osc_blocked; /* cumulative back-and-forth focus hunts blocked */
    afpr_u32 ipc_writes;       /* cumulative Ver. 2.01 Cetus PID commits */
    afpr_u32 prm_restores;     /* cumulative bit-exact stock PRM restores */
    char     hud_line[48];     /* NUL-terminated live HUD status banner */
} afpr_peer_telem_t;

typedef struct afpr_state {
    afpr_u32        active_mode;
    afpr_u32        snap_valid;       /* 1 once user's stock volatile PRMs captured */
    afpr_u32        overridden_mask;  /* union of bits mutated since leaving Off */
    afpr_prm_vals_t stock_snap;       /* bit-exact user stock volatile PRM snapshot */
    afpr_prm_vals_t applied_vals;     /* last values applied by af_pro_tune */

    /* Anti-hunt & lock-confidence state */
    afpr_u32        fault_disarmed;   /* fail-closed on dual-read mismatch or re-entrancy */
    afpr_u32        busy;
    afpr_u32        session_valid;
    afpr_u32        holding;
    afpr_u32        pid_hold_asserted;/* 1 ONLY when WE engaged PID 0x406F */
    afpr_i32        good_x;
    afpr_i32        good_y;
    afpr_u32        good_side;
    afpr_u32        prev_moved;
    afpr_i32        prev_dx;
    afpr_i32        prev_dy;
    afpr_u32        usual_score;      /* EMA x8 */
    afpr_u32        good_dist_mm;
    afpr_u32        prev_dist_mm;
    afpr_i32        prev_dist_dir;    /* -1 closer, 0 steady, +1 farther */
    afpr_u32        osc_streak;       /* consecutive direction reversals */
    afpr_u32        had_subject;
    afpr_u32        subj_state;
    afpr_u32        confidence_pct;
    afpr_u64        good_ms;
    afpr_u64        hold_start_ms;
    afpr_u64        last_ms;
    afpr_u64        last_toast_ms;

    /* Telemetry counters */
    afpr_u32        hold_events;
    afpr_u32        hold_frames;
    afpr_u32        dist_guard_hits;
    afpr_u32        hunt_osc_blocked;
    afpr_u32        mismatch_disarms;
    afpr_u32        overlap_disarms;
    afpr_u32        ipc_writes;
    afpr_u32        prm_restores;
} afpr_state_t;

/* Planned volatile PRM apply/restore batch emitted by afpr_plan_mode_switch() */
typedef struct afpr_prm_plan {
    afpr_u32        write_mask;    /* Exact AFPR_BIT_* knobs to push via Cetus PID + PRM sync */
    afpr_u32        is_restore;    /* 1 when returning to Off / L38 stock restore */
    afpr_prm_vals_t target;        /* Exact target value for every bit set in write_mask */
} afpr_prm_plan_t;

/* Per-tick action emitted by afpr_step() */
typedef struct afpr_action {
    afpr_u32 set_pid_406f;         /* 1 = send Ver. 2.01 PID 0x406F */
    afpr_u32 pid_406f_val;         /* 0 = release, 1 = hold */
    afpr_u32 suppress_jump;        /* 1 = currently holding focus against distractor */
    afpr_u32 emit_toast;           /* 1 = publish HUD toast via UXMB */
    afpr_u32 toast_prio;           /* 0=WARN, 1=ACTION, 2=INFO */
    afpr_u32 toast_accent;         /* 0=GOLD, 1=TEAL, 2=CYAN, 3=WARN, 4=SLATE */
    afpr_u32 confidence_pct;
    afpr_u32 subj_state;
} afpr_action_t;

static inline afpr_u32 afpr_clamp_u32(afpr_u32 v, afpr_u32 hi) {
    return (v > hi) ? hi : v;
}

static inline afpr_u32 afpr_abs_diff_i32(afpr_i32 a, afpr_i32 b) {
    return (a >= b) ? (afpr_u32)(a - b) : (afpr_u32)(b - a);
}

static inline afpr_u32 afpr_abs_diff_u32(afpr_u32 a, afpr_u32 b) {
    return (a >= b) ? (a - b) : (b - a);
}

static inline void afpr_sanitize_prms(afpr_prm_vals_t *v) {
    v->still_sens = afpr_clamp_u32(v->still_sens, AFPR_STILL_SENS_MAX);
    v->mov_speed  = afpr_clamp_u32(v->mov_speed,  AFPR_MOV_SPD_MAX);
    v->mov_sens   = afpr_clamp_u32(v->mov_sens,   AFPR_MOV_SENS_MAX);
    v->af_s_prio  = afpr_clamp_u32(v->af_s_prio,  AFPR_PRIO_MAX);
    v->af_c_prio  = afpr_clamp_u32(v->af_c_prio,  AFPR_PRIO_MAX);
    v->iris_drive = afpr_clamp_u32(v->iris_drive, AFPR_IRIS_MAX);
    v->face_ae    = afpr_clamp_u32(v->face_ae,    AFPR_FACE_AE_MAX);
    v->dro_mode   = afpr_clamp_u32(v->dro_mode,   AFPR_DRO_MODE_ON);
    v->dro_level  = afpr_clamp_u32(v->dro_level,  AFPR_DRO_LV_MAX);
    v->af_light   = afpr_clamp_u32(v->af_light,   AFPR_AF_LIGHT_MAX);
    v->face_af    = afpr_clamp_u32(v->face_af,    AFPR_FACE_AF_MAX);
}

/* Exact Ver. 2.01 hardware preset definitions (every knob disassembly-proven) */
static inline void afpr_copy_bytes(void *dst, const void *src, afpr_u32 n) {
    volatile afpr_u8 *d = (volatile afpr_u8 *)dst;
    const afpr_u8    *s = (const afpr_u8 *)src;
    for (afpr_u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline void afpr_zero_bytes(void *dst, afpr_u32 n) {
    volatile afpr_u8 *d = (volatile afpr_u8 *)dst;
    for (afpr_u32 i = 0u; i < n; i++) d[i] = 0u;
}

static inline void afpr_get_preset_spec(afpr_u32 mode, afpr_preset_spec_t *out) {
    afpr_zero_bytes(out, (afpr_u32)sizeof(*out));

    if (mode == AFPR_ROW_SPORTS_LOCK) {
        out->mask             = AFPR_BIT_STILL_SENS | AFPR_BIT_MOV_SPEED | AFPR_BIT_MOV_SENS |
                                AFPR_BIT_PRIO | AFPR_BIT_IRIS_DRIVE | AFPR_BIT_FACE_AF;
        out->hold_cap_ms      = 320u;
        out->hud_toasts       = 0u;
        out->allow_hold       = 1u;
        out->vals.still_sens  = AFPR_STILL_SENS_1_LOCKED;
        out->vals.mov_speed   = AFPR_MOV_SPD_7_FAST;
        out->vals.mov_sens    = AFPR_MOV_SENS_2;
        out->vals.af_s_prio   = AFPR_PRIO_AF;
        out->vals.af_c_prio   = AFPR_PRIO_BALANCED;
        out->vals.iris_drive  = AFPR_IRIS_FOCUS_PRIO;
        out->vals.face_af     = AFPR_FACE_AF_ON;
    } else if (mode == AFPR_ROW_MELANIN_AE) {
        out->mask             = AFPR_BIT_FACE_AE | AFPR_BIT_DRO | AFPR_BIT_STILL_SENS |
                                AFPR_BIT_MOV_SPEED | AFPR_BIT_MOV_SENS | AFPR_BIT_PRIO |
                                AFPR_BIT_FACE_AF;
        out->hold_cap_ms      = 500u;
        out->hud_toasts       = 0u;
        out->allow_hold       = 1u;
        out->vals.face_ae     = AFPR_FACE_AE_OFF;
        out->vals.dro_mode    = AFPR_DRO_MODE_ON;
        out->vals.dro_level   = AFPR_DRO_LV2;
        out->vals.still_sens  = AFPR_STILL_SENS_1_LOCKED;
        out->vals.mov_speed   = AFPR_MOV_SPD_4;
        out->vals.mov_sens    = AFPR_MOV_SENS_1_LOCKED;
        out->vals.af_s_prio   = AFPR_PRIO_AF;
        out->vals.af_c_prio   = AFPR_PRIO_AF;
        out->vals.face_af     = AFPR_FACE_AF_ON;
    } else if (mode == AFPR_ROW_LOW_LIGHT) {
        out->mask             = AFPR_BIT_FACE_AE | AFPR_BIT_IRIS_DRIVE | AFPR_BIT_AF_LIGHT |
                                AFPR_BIT_DRO | AFPR_BIT_STILL_SENS | AFPR_BIT_MOV_SPEED |
                                AFPR_BIT_MOV_SENS | AFPR_BIT_PRIO | AFPR_BIT_FACE_AF;
        out->hold_cap_ms      = 650u;
        out->hud_toasts       = 0u;
        out->allow_hold       = 1u;
        out->vals.face_ae     = AFPR_FACE_AE_OFF;
        out->vals.iris_drive  = AFPR_IRIS_FOCUS_PRIO;
        out->vals.af_light    = AFPR_AF_LIGHT_AUTO;
        out->vals.dro_mode    = AFPR_DRO_MODE_ON;
        out->vals.dro_level   = AFPR_DRO_LV3;
        out->vals.still_sens  = AFPR_STILL_SENS_1_LOCKED;
        out->vals.mov_speed   = AFPR_MOV_SPD_3;
        out->vals.mov_sens    = AFPR_MOV_SENS_1_LOCKED;
        out->vals.af_s_prio   = AFPR_PRIO_AF;
        out->vals.af_c_prio   = AFPR_PRIO_AF;
        out->vals.face_af     = AFPR_FACE_AF_ON;
    } else if (mode == AFPR_ROW_CINEMA_RACK) {
        out->mask             = AFPR_BIT_MOV_SPEED | AFPR_BIT_MOV_SENS | AFPR_BIT_IRIS_DRIVE |
                                AFPR_BIT_AF_LIGHT | AFPR_BIT_FACE_AF;
        out->hold_cap_ms      = 600u;
        out->hud_toasts       = 0u;
        out->allow_hold       = 1u;
        out->vals.mov_speed   = AFPR_MOV_SPD_2;
        out->vals.mov_sens    = AFPR_MOV_SENS_1_LOCKED;
        out->vals.iris_drive  = AFPR_IRIS_SILENT_PRIO;
        out->vals.af_light    = AFPR_AF_LIGHT_OFF;
        out->vals.face_af     = AFPR_FACE_AF_ON;
    } else if (mode == AFPR_ROW_ANTIHUNT_HUD) {
        out->mask             = 0u;
        out->hold_cap_ms      = 500u;
        out->hud_toasts       = 1u;
        out->allow_hold       = 1u;
    }
}

static inline void afpr_state_init(afpr_state_t *st) {
    afpr_zero_bytes(st, (afpr_u32)sizeof(*st));
}

static inline void afpr_reset_tracking_session(afpr_state_t *st) {
    st->session_valid = 0u;
    st->holding       = 0u;
    st->prev_moved    = 0u;
    st->prev_dx       = 0;
    st->prev_dy       = 0;
    st->osc_streak    = 0u;
    st->prev_dist_dir = 0;
    st->had_subject   = 0u;
    st->hold_start_ms = 0ULL;
}

static inline void afpr_plan_mode_switch(afpr_state_t *st,
                                         afpr_u32 new_mode,
                                         const afpr_prm_vals_t *stock_now,
                                         afpr_prm_plan_t *plan) {
    afpr_zero_bytes(plan, (afpr_u32)sizeof(*plan));

    if (new_mode >= AFPR_NROWS) new_mode = AFPR_ROW_OFF;

    afpr_preset_spec_t spec;
    afpr_get_preset_spec(new_mode, &spec);

    if (spec.mask != 0u && !st->snap_valid && stock_now) {
        afpr_copy_bytes(&st->stock_snap, stock_now, (afpr_u32)sizeof(st->stock_snap));
        afpr_sanitize_prms(&st->stock_snap);
        afpr_copy_bytes(&st->applied_vals, &st->stock_snap, (afpr_u32)sizeof(st->applied_vals));
        st->snap_valid   = 1u;
    }

    if (new_mode == AFPR_ROW_OFF) {
        if (st->snap_valid && st->overridden_mask != 0u) {
            plan->write_mask = st->overridden_mask;
            plan->is_restore = 1u;
            afpr_copy_bytes(&plan->target, &st->stock_snap, (afpr_u32)sizeof(plan->target));
        }
        st->active_mode    = AFPR_ROW_OFF;
        st->fault_disarmed = 0u;
        afpr_reset_tracking_session(st);
        return;
    }

    afpr_u32 restore_bits = st->snap_valid ? (st->overridden_mask & ~spec.mask) : 0u;
    plan->write_mask      = restore_bits | spec.mask;
    plan->is_restore      = (spec.mask == 0u && restore_bits != 0u) ? 1u : 0u;
    afpr_copy_bytes(&plan->target, st->snap_valid ? &st->stock_snap : &spec.vals, (afpr_u32)sizeof(plan->target));

    if (spec.mask & AFPR_BIT_STILL_SENS) plan->target.still_sens = spec.vals.still_sens;
    if (spec.mask & AFPR_BIT_MOV_SPEED)  plan->target.mov_speed  = spec.vals.mov_speed;
    if (spec.mask & AFPR_BIT_MOV_SENS)   plan->target.mov_sens   = spec.vals.mov_sens;
    if (spec.mask & AFPR_BIT_PRIO) {
        plan->target.af_s_prio = spec.vals.af_s_prio;
        plan->target.af_c_prio = spec.vals.af_c_prio;
    }
    if (spec.mask & AFPR_BIT_IRIS_DRIVE) plan->target.iris_drive = spec.vals.iris_drive;
    if (spec.mask & AFPR_BIT_FACE_AE)    plan->target.face_ae    = spec.vals.face_ae;
    if (spec.mask & AFPR_BIT_DRO) {
        plan->target.dro_mode  = spec.vals.dro_mode;
        plan->target.dro_level = spec.vals.dro_level;
    }
    if (spec.mask & AFPR_BIT_AF_LIGHT)   plan->target.af_light   = spec.vals.af_light;
    if (spec.mask & AFPR_BIT_FACE_AF)    plan->target.face_af    = spec.vals.face_af;

    st->active_mode    = new_mode;
    st->fault_disarmed = 0u;
    afpr_reset_tracking_session(st);
}

static inline void afpr_note_plan_applied(afpr_state_t *st, const afpr_prm_plan_t *plan, afpr_u32 applied_mask) {
    if (st->active_mode == AFPR_ROW_OFF) {
        st->overridden_mask &= ~applied_mask;
        if (st->overridden_mask == 0u) {
            st->snap_valid = 0u;
        }
        if (applied_mask != 0u) st->prm_restores++;
    } else {
        afpr_preset_spec_t spec;
        afpr_get_preset_spec(st->active_mode, &spec);
        afpr_u32 restored = applied_mask & ~spec.mask;
        afpr_u32 mutated  = applied_mask & spec.mask;
        st->overridden_mask = (st->overridden_mask & ~restored) | mutated;
        if (restored != 0u) st->prm_restores++;
        if (st->overridden_mask == 0u) st->snap_valid = 0u;
    }
    if (applied_mask != 0u) {
        afpr_copy_bytes(&st->applied_vals, &plan->target, (afpr_u32)sizeof(st->applied_vals));
    }
}

static inline afpr_u32 afpr_obs_agree(const afpr_obs_copy_t *a, const afpr_obs_copy_t *b) {
    if (a->x != b->x || a->y != b->y) return 0u;
    if (a->side != b->side || a->score != b->score) return 0u;
    if (a->weak_matches != b->weak_matches || a->lost != b->lost) return 0u;
    return 1u;
}

static inline afpr_u32 afpr_compute_confidence(const afpr_sample_t *s, afpr_u32 holding, afpr_u32 *out_subj) {
    afpr_u32 conf = 0u;
    afpr_u32 subj = AFPR_SUBJ_IDLE;

    if (holding) {
        if (out_subj) *out_subj = AFPR_SUBJ_HOLD;
        return 85u;
    }
    if (s->eye_lock == 1u || s->eye_lock == 2u) {
        subj = AFPR_SUBJ_EYE;
        conf = (s->af_lock == AFPR_AF_LOCK_CMP) ? 98u : 88u;
    } else if (s->ring_fresh && !s->primary.lost && s->primary.side > 0u) {
        subj = s->track_active ? AFPR_SUBJ_TRACK : AFPR_SUBJ_FACE;
        afpr_u32 sc_pen = (s->primary.score > 100u) ? 40u : ((s->primary.score * 40u) / 100u);
        conf = (s->af_lock == AFPR_AF_LOCK_CMP) ? (94u - (sc_pen >> 1)) : (82u - sc_pen);
    } else if (s->track_active) {
        subj = AFPR_SUBJ_TRACK;
        conf = (s->af_lock == AFPR_AF_LOCK_CMP) ? 90u : 72u;
    } else if (s->af_lock == AFPR_AF_LOCK_CMP) {
        subj = AFPR_SUBJ_TRACK;
        conf = 84u;
    } else if (s->af_lock == AFPR_AF_LOCK_FOCUSING) {
        subj = AFPR_SUBJ_SEARCH;
        conf = 35u;
    } else {
        subj = AFPR_SUBJ_IDLE;
        conf = 0u;
    }

    if (s->primary.weak_matches > 0u && conf > 18u) {
        conf -= 18u;
    }
    if (s->inverted_180 && subj >= AFPR_SUBJ_TRACK && conf > 5u) {
        conf -= 5u;
    }
    if (conf > 100u) conf = 100u;
    if (out_subj) *out_subj = subj;
    return conf;
}

static inline afpr_u32 afpr_append_str(char *dst, afpr_u32 pos, afpr_u32 cap, const char *src) {
    while (pos + 1u < cap && *src != '\0') {
        dst[pos++] = *src++;
    }
    dst[pos] = '\0';
    return pos;
}

static inline afpr_u32 afpr_append_u32(char *dst, afpr_u32 pos, afpr_u32 cap, afpr_u32 val) {
    char tmp[12];
    afpr_u32 n = 0u;
    if (val == 0u) {
        tmp[n++] = '0';
    } else {
        while (val > 0u && n < 10u) {
            tmp[n++] = (char)('0' + (val % 10u));
            val /= 10u;
        }
    }
    while (n > 0u && pos + 1u < cap) {
        dst[pos++] = tmp[--n];
    }
    dst[pos] = '\0';
    return pos;
}

static inline void afpr_format_hud_line(char *dst, afpr_u32 cap,
                                        afpr_u32 mode, afpr_u32 subj_state,
                                        afpr_u32 conf_pct, afpr_u32 dist_mm,
                                        afpr_u32 holding, afpr_u32 hold_ms) {
    if (!dst || cap < 8u) return;
    afpr_u32 pos = 0u;
    dst[0] = '\0';

    if (holding) {
        pos = afpr_append_str(dst, pos, cap, "AF HOLD ");
        pos = afpr_append_u32(dst, pos, cap, hold_ms);
        pos = afpr_append_str(dst, pos, cap, "ms ");
    } else {
        pos = afpr_append_str(dst, pos, cap, "AF ");
        if (subj_state == AFPR_SUBJ_EYE)         pos = afpr_append_str(dst, pos, cap, "EYE ");
        else if (subj_state == AFPR_SUBJ_FACE)   pos = afpr_append_str(dst, pos, cap, "FACE ");
        else if (subj_state == AFPR_SUBJ_TRACK)  pos = afpr_append_str(dst, pos, cap, "TRK ");
        else if (subj_state == AFPR_SUBJ_SEARCH) pos = afpr_append_str(dst, pos, cap, "SEEK ");
        else                                     pos = afpr_append_str(dst, pos, cap, "IDLE ");
        pos = afpr_append_u32(dst, pos, cap, conf_pct);
        pos = afpr_append_str(dst, pos, cap, "% ");
    }

    if (dist_mm > 0u && dist_mm < 100000u) {
        if (dist_mm < 1000u) {
            pos = afpr_append_u32(dst, pos, cap, dist_mm / 10u);
            pos = afpr_append_str(dst, pos, cap, "cm");
        } else {
            afpr_u32 dm = (dist_mm + 50u) / 100u;
            pos = afpr_append_u32(dst, pos, cap, dm / 10u);
            pos = afpr_append_str(dst, pos, cap, ".");
            pos = afpr_append_u32(dst, pos, cap, dm % 10u);
            pos = afpr_append_str(dst, pos, cap, "m");
        }
    } else {
        pos = afpr_append_str(dst, pos, cap, "INF");
    }

    if (mode == AFPR_ROW_SPORTS_LOCK)       pos = afpr_append_str(dst, pos, cap, " [SPORT]");
    else if (mode == AFPR_ROW_MELANIN_AE)   pos = afpr_append_str(dst, pos, cap, " [MLN]");
    else if (mode == AFPR_ROW_LOW_LIGHT)    pos = afpr_append_str(dst, pos, cap, " [DIM]");
    else if (mode == AFPR_ROW_CINEMA_RACK)  pos = afpr_append_str(dst, pos, cap, " [CINE]");
    else if (mode == AFPR_ROW_ANTIHUNT_HUD) pos = afpr_append_str(dst, pos, cap, " [HOLD]");
    (void)pos;
}

static inline void afpr_step(afpr_state_t *st, const afpr_sample_t *s, afpr_action_t *act) {
    afpr_zero_bytes(act, (afpr_u32)sizeof(*act));

    if (st->active_mode == AFPR_ROW_OFF || st->active_mode >= AFPR_NROWS) {
        if (st->pid_hold_asserted) {
            st->pid_hold_asserted = 0u;
            st->holding           = 0u;
            act->set_pid_406f     = 1u;
            act->pid_406f_val     = 0u;
        }
        return;
    }

    if (st->busy) {
        st->overlap_disarms++;
        st->fault_disarmed = 1u;
        if (st->pid_hold_asserted) {
            st->pid_hold_asserted = 0u;
            st->holding           = 0u;
            act->set_pid_406f     = 1u;
            act->pid_406f_val     = 0u;
        }
        return;
    }
    st->busy = 1u;

    afpr_preset_spec_t spec;
    afpr_get_preset_spec(st->active_mode, &spec);

    if (!afpr_obs_agree(&s->primary, &s->shadow)) {
        st->mismatch_disarms++;
        st->fault_disarmed = 1u;
        st->holding        = 0u;
        if (st->pid_hold_asserted) {
            st->pid_hold_asserted = 0u;
            act->set_pid_406f     = 1u;
            act->pid_406f_val     = 0u;
        }
        st->busy = 0u;
        return;
    }

    if (st->fault_disarmed || s->sysmode == 4u || s->focus_mode == 6u || s->in_menu != 0u) {
        afpr_reset_tracking_session(st);
        if (st->pid_hold_asserted) {
            st->pid_hold_asserted = 0u;
            act->set_pid_406f     = 1u;
            act->pid_406f_val     = 0u;
        }
        st->subj_state     = AFPR_SUBJ_IDLE;
        st->confidence_pct = 0u;
        st->busy           = 0u;
        return;
    }

    if (st->last_ms != 0ULL && s->now_ms > st->last_ms && (s->now_ms - st->last_ms) > AFPR_GAP_RESET_MS) {
        afpr_reset_tracking_session(st);
    }
    st->last_ms = s->now_ms;

    if (s->hw_fh_state != 0u && !st->pid_hold_asserted) {
        st->subj_state      = AFPR_SUBJ_HOLD;
        st->confidence_pct  = 90u;
        act->subj_state     = st->subj_state;
        act->confidence_pct = st->confidence_pct;
        st->busy            = 0u;
        return;
    }

    if (s->dist_mm > 0u && st->prev_dist_mm > 0u) {
        afpr_u32 dd = afpr_abs_diff_u32(s->dist_mm, st->prev_dist_mm);
        if (dd >= 120u) {
            afpr_i32 dir = (s->dist_mm > st->prev_dist_mm) ? 1 : -1;
            if (st->prev_dist_dir != 0 && dir != st->prev_dist_dir) {
                st->osc_streak++;
            } else {
                st->osc_streak = 0u;
            }
            st->prev_dist_dir = dir;
        } else if (dd < 40u) {
            st->osc_streak = 0u;
        }
    }
    if (s->dist_mm > 0u) st->prev_dist_mm = s->dist_mm;

    afpr_u32 has_live_box = (s->ring_fresh && !s->primary.lost && s->primary.side > 0u) ? 1u : 0u;
    afpr_u32 strong_lock  = ((s->eye_lock == 1u || s->eye_lock == 2u) ||
                             (s->af_lock == AFPR_AF_LOCK_CMP && has_live_box && s->primary.weak_matches == 0u))
                            ? 1u : 0u;

    afpr_u32 just_released = 0u;
    if (st->holding) {
        afpr_u64 elapsed = (s->now_ms >= st->hold_start_ms) ? (s->now_ms - st->hold_start_ms) : 0ULL;
        afpr_u32 cap_hit = (spec.hold_cap_ms == 0u || elapsed >= (afpr_u64)spec.hold_cap_ms) ? 1u : 0u;
        afpr_u32 reacquired = 0u;
        if (has_live_box && st->session_valid && s->primary.weak_matches == 0u) {
            afpr_u32 dx = afpr_abs_diff_i32(s->primary.x, st->good_x);
            afpr_u32 dy = afpr_abs_diff_i32(s->primary.y, st->good_y);
            afpr_u32 ch = (dx > dy) ? dx : dy;
            afpr_u32 near_gate = st->good_side + (st->good_side >> 1);
            if (ch <= near_gate && (s->eye_lock == 1u || s->eye_lock == 2u || s->primary.score * 4u <= st->usual_score + 40u)) {
                reacquired = 1u;
            }
        }
        if (cap_hit || reacquired || !spec.allow_hold) {
            st->holding   = 0u;
            just_released = 1u;
            if (cap_hit) {
                /* Cap expired: allow native AF to re-anchor cleanly on current scene */
                afpr_reset_tracking_session(st);
            }
            if (st->pid_hold_asserted) {
                st->pid_hold_asserted = 0u;
                act->set_pid_406f     = 1u;
                act->pid_406f_val     = 0u;
            }
        } else {
            st->hold_frames++;
            act->suppress_jump = 1u;
        }
    }

    if (!st->holding && !just_released && spec.allow_hold && st->session_valid) {
        afpr_u32 trigger_hold = 0u;
        afpr_u32 is_dist_snap = 0u;
        afpr_u32 is_hunt      = 0u;

        if (has_live_box) {
            afpr_i32 sdx   = s->primary.x - st->good_x;
            afpr_u32 dx    = afpr_abs_diff_i32(s->primary.x, st->good_x);
            afpr_u32 dy    = afpr_abs_diff_i32(s->primary.y, st->good_y);
            afpr_u32 moved = (dx > dy) ? dx : dy;
            afpr_u32 pan_bonus = (st->prev_moved < (st->good_side >> 1)) ? st->prev_moved : (st->good_side >> 1);
            afpr_u32 thresh    = st->good_side + pan_bonus;
            if (s->inverted_180) {
                thresh += (st->good_side >> 2);
            }
            afpr_u32 steady_pan = ((sdx * st->prev_dx > 0) && dx <= (st->good_side * 2u) &&
                                   s->primary.weak_matches == 0u && s->primary.score * 4u <= st->usual_score + 64u) ? 1u : 0u;

            if (moved > thresh && !steady_pan &&
                (s->primary.weak_matches > 0u || (st->usual_score > 0u && s->primary.score * 4u > st->usual_score + 48u))) {
                trigger_hold = 1u;
            }
        }

        if (!trigger_hold && st->had_subject && s->primary.lost &&
            st->good_dist_mm >= AFPR_MIN_GOOD_DIST_MM && s->dist_mm > 0u) {
            if (s->dist_mm + AFPR_DIST_JUMP_MIN_MM < st->good_dist_mm &&
                s->dist_mm * 4u < st->good_dist_mm * 3u) {
                trigger_hold = 1u;
                is_dist_snap = 1u;
            }
        }

        if (!trigger_hold && st->osc_streak >= 2u && !strong_lock) {
            trigger_hold = 1u;
            is_hunt      = 1u;
        }

        if (trigger_hold) {
            st->holding       = 1u;
            st->hold_start_ms = s->now_ms;
            st->hold_events++;
            st->hold_frames++;
            if (is_dist_snap) st->dist_guard_hits++;
            if (is_hunt)      st->hunt_osc_blocked++;
            act->suppress_jump = 1u;
            if (!st->pid_hold_asserted) {
                st->pid_hold_asserted = 1u;
                act->set_pid_406f     = 1u;
                act->pid_406f_val     = 1u;
            }
            if (s->now_ms >= st->last_toast_ms + (s->rec_active ? AFPR_REC_TOAST_COOLDOWN : 600u)) {
                act->emit_toast   = 1u;
                act->toast_prio   = s->rec_active ? 2u : 1u;
                act->toast_accent = 0u;
                st->last_toast_ms = s->now_ms;
            }
        }
    }

    if (!st->holding && has_live_box) {
        if (!st->session_valid) {
            st->good_x        = s->primary.x;
            st->good_y        = s->primary.y;
            st->good_side     = s->primary.side;
            st->prev_moved    = 0u;
            st->prev_dx       = 0;
            st->prev_dy       = 0;
            st->usual_score   = s->primary.score * 8u;
            st->session_valid = 1u;
        } else {
            afpr_u32 dx    = afpr_abs_diff_i32(s->primary.x, st->good_x);
            afpr_u32 dy    = afpr_abs_diff_i32(s->primary.y, st->good_y);
            st->prev_dx    = s->primary.x - st->good_x;
            st->prev_dy    = s->primary.y - st->good_y;
            st->prev_moved = (dx > dy) ? dx : dy;
            st->good_x     = s->primary.x;
            st->good_y     = s->primary.y;
            st->good_side  = s->primary.side;
            st->usual_score = st->usual_score - (st->usual_score >> 3) + s->primary.score;
        }
        st->good_ms = s->now_ms;
        if (strong_lock || s->eye_lock == 1u || s->eye_lock == 2u) {
            st->had_subject = 1u;
            if (s->dist_mm >= AFPR_MIN_GOOD_DIST_MM) {
                st->good_dist_mm = s->dist_mm;
            }
        }
    }

    afpr_u32 subj = AFPR_SUBJ_IDLE;
    afpr_u32 conf = afpr_compute_confidence(s, st->holding, &subj);
    st->subj_state      = subj;
    st->confidence_pct  = conf;
    act->subj_state     = subj;
    act->confidence_pct = conf;

    if (spec.hud_toasts && !act->emit_toast) {
        afpr_u64 cd = s->rec_active ? AFPR_REC_TOAST_COOLDOWN : AFPR_TELEM_TOAST_MS;
        if (st->last_toast_ms == 0ULL || (s->now_ms >= st->last_toast_ms + cd)) {
            act->emit_toast   = 1u;
            act->toast_prio   = 2u;
            act->toast_accent = (conf >= 80u) ? 1u : 2u;
            st->last_toast_ms = s->now_ms;
        }
    }

    st->busy = 0u;
}

/* Stateless single volatile read of one 32 B indexed slot from Ver. 2.01 `frame_info_holder`
 * (`FACETRK_UPDATE @ 0x035A7088`, offsets verified at `0x035a7108..0x035a7148` & `0x035a7560..0x035a75a4`):
 *   trk_ring  (`0xA8 B`,  5 slots, `is_trk=1`): head_idx@+0x00, slot e = ring + (idx << 5):
 *                                               valid@+0x08, x@+0x0C, y@+0x0E, w@+0x10, h@+0x12, fstat@+0x1C, ts@+0x20
 *   face_ring (`0x650 B`, 50 slots, `is_trk=0`): head_idx@+0x00, cnt@+0x648, slot e = ring + (idx << 5):
 *                                               valid@+0x08, x@+0x0C, y@+0x0E, w@+0x10, h@+0x12, fstat@+0x18, ts@+0x20 */
static inline int afpr_read_ring_slot_once(const volatile afpr_u8 *ring,
                                           afpr_u32 is_trk,
                                           afpr_u32 af_lock_cmp,
                                           afpr_u32 eye_lock,
                                           afpr_obs_copy_t *out,
                                           afpr_u64 *out_ts) {
    if (!ring || !out) return 0;
    afpr_u32 idx = *(const volatile afpr_u32 *)(ring + 0x00u);
    if (is_trk) {
        if (idx >= 5u) return 0;
    } else {
        afpr_u32 cnt = *(const volatile afpr_u32 *)(ring + 0x648u);
        if (idx >= 50u || cnt == 0u || cnt > 50u) return 0;
    }
    const volatile afpr_u8 *e = ring + ((afpr_u64)idx << 5);
    afpr_u8  valid = *(const volatile afpr_u8  *)(e + 0x08u);
    afpr_u16 bx    = *(const volatile afpr_u16 *)(e + 0x0Cu);
    afpr_u16 by    = *(const volatile afpr_u16 *)(e + 0x0Eu);
    afpr_u16 bw    = *(const volatile afpr_u16 *)(e + 0x10u);
    afpr_u16 bh    = *(const volatile afpr_u16 *)(e + 0x12u);
    afpr_u32 fstat = *(const volatile afpr_u32 *)(e + (is_trk ? 0x1Cu : 0x18u));
    afpr_u64 ts    = *(const volatile afpr_u64 *)(e + 0x20u);
    if (valid != 1u || bw == 0u || bh == 0u) return 0;

    afpr_u32 side = (bw >= bh) ? (afpr_u32)bw : (afpr_u32)bh;
    if (side < 16u) side = 16u;
    out->x    = (afpr_i32)bx + (afpr_i32)(bw >> 1);
    out->y    = (afpr_i32)by + (afpr_i32)(bh >> 1);
    out->side = side;
    if (eye_lock != 0u || af_lock_cmp != 0u) {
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
 * Performs two independent stateless volatile reads, verifies `ts_a == ts_b`, and updates
 * `io_prev_ts`/`io_fresh_ttl` ONCE after agreement. Returns 1 if a live box was read, 0 if empty/stale. */
static inline afpr_u32 afpr_extract_live_box_dual(const volatile afpr_u8 *trk_ring,
                                                  const volatile afpr_u8 *face_ring,
                                                  afpr_u32 af_lock_cmp,
                                                  afpr_u32 eye_lock,
                                                  afpr_u64 *io_prev_ts,
                                                  afpr_u32 *io_fresh_ttl,
                                                  afpr_obs_copy_t *out_primary,
                                                  afpr_obs_copy_t *out_shadow) {
    out_primary->x = 0; out_primary->y = 0; out_primary->side = 0u;
    out_primary->score = 0u; out_primary->weak_matches = 0u; out_primary->lost = 1u;
    afpr_copy_bytes(out_shadow, out_primary, (afpr_u32)sizeof(*out_shadow));

    afpr_u64 ts_a = 0ULL, ts_b = 0ULL;
    afpr_u32 use_trk = 1u;
    int ok_a = afpr_read_ring_slot_once(trk_ring, 1u, af_lock_cmp, eye_lock, out_primary, &ts_a);
    if (!ok_a) {
        use_trk = 0u;
        ok_a = afpr_read_ring_slot_once(face_ring, 0u, af_lock_cmp, eye_lock, out_primary, &ts_a);
    }
    if (!ok_a) {
        if (*io_fresh_ttl > 0u) (*io_fresh_ttl)--;
        return 0u;
    }

    __asm__ volatile("" ::: "memory");

    int ok_b = afpr_read_ring_slot_once(use_trk ? trk_ring : face_ring, use_trk,
                                        af_lock_cmp, eye_lock, out_shadow, &ts_b);
    if (!ok_b || ts_a != ts_b) {
        /* Force deliberate mismatch so `afpr_obs_agree()` trips fail-closed on a torn read */
        out_shadow->x = out_primary->x ^ 0x5555;
        return 1u;
    }

    if (ts_a != *io_prev_ts) {
        *io_prev_ts   = ts_a;
        *io_fresh_ttl = AFPR_RING_FRESH_TTL;
    } else if (*io_fresh_ttl > 0u) {
        (*io_fresh_ttl)--;
    } else {
        if (af_lock_cmp == 0u && eye_lock == 0u) {
            out_primary->lost = 1u;
            out_shadow->lost  = 1u;
            return 0u;
        }
    }
    return 1u;
}

#endif /* AF_PRO_TUNE_CORE_H */
