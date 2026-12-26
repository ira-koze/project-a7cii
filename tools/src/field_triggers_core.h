/*
 * field_triggers_core.h — Wave 36 Module 1: Field Auto-Triggers Pure-Integer Core
 *                         (Trap Focus Single/Burst + Motion Auto-Capture +
 *                          Lightning Flash-Spike Trigger + Audio Clap Trigger)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Strictly 100% volatile RAM-only, pure integer (0 FP/SIMD), 0 libc heap,
 * 0 NAND, 0 NVRAM, 0 paid licenses, shared verbatim between PIC block and tests.
 */
#ifndef WAVE36_FIELD_TRIGGERS_CORE_H
#define WAVE36_FIELD_TRIGGERS_CORE_H

typedef __UINT8_TYPE__   ft_u8;
typedef __UINT16_TYPE__  ft_u16;
typedef __INT16_TYPE__   ft_i16;
typedef __UINT32_TYPE__  ft_u32;
typedef __INT32_TYPE__   ft_i32;
typedef __UINT64_TYPE__  ft_u64;

#define FTRIG_MAGIC                   0x47525446u /* 'FTRG' */
#define FTRIG_VERSION                 1u
#define FTRIG_NROWS                   6u
#define FTRIG_HUD_DATA_OFF            0x0200u
#define UX_SRC_FIELD_TRIG             42u

/* 6 Exclusive Menu Rows on Ver. 2.01 Donor Leaf didx=0x007F (0x05AA7F30) */
#define FTRIG_MODE_OFF                0u
#define FTRIG_MODE_TRAP_SINGLE        1u
#define FTRIG_MODE_TRAP_BURST         2u
#define FTRIG_MODE_MOTION             3u
#define FTRIG_MODE_LIGHTNING          4u
#define FTRIG_MODE_AUDIO_CLAP         5u

/* Ver. 2.01 PRM 0x252 (0x07E65760) AF Lock States */
#define FTRIG_AF_CLEAR                0u
#define FTRIG_AF_LOCKED_CMP           1u /* VAL_AF_LOCKSTATE_CMP: ONLY valid AF lock! */
#define FTRIG_AF_ALERT                2u
#define FTRIG_AF_FOCUSING             3u
#define FTRIG_AF_UNFOCUSING           4u /* VAL_AF_LOCKSTATE_UNFOCUSING: NEVER trigger! */

/* Ver. 2.01 Camera System Modes (0x07E5D428) & Focus Mode (0x07E706C0) */
#define FTRIG_SYSMODE_STILLS          2u
#define FTRIG_SYSMODE_MOVIE           3u
#define FTRIG_SYSMODE_PLAYBACK        4u
#define FTRIG_FMODE_MF                6u

/* Ver. 2.01 ScreenManager Live View / Magnifier SID Masks (Menu-Safe Guard) */
#define FTRIG_LCD_SID_MASK            0x000010F0u /* SIDs 4,5,6,7,12 */
#define FTRIG_EVF_SID_MASK            0x00002F00u /* SIDs 8,9,10,11,13 */
#define FTRIG_MAG_SID_MASK            0x0000C000u /* SIDs 14,15 */

/* Trigger Timing, ROI, Threshold & Safety Cap Constants */
#define FTRIG_ROI_W                   64u
#define FTRIG_ROI_H                   64u
#define FTRIG_ROI_PIXELS              (FTRIG_ROI_W * FTRIG_ROI_H) /* 4,096 B */

#define FTRIG_TRAP_REARM_MS           150u  /* >= 150 ms continuous defocus before re-arm */
#define FTRIG_TRAP_BURST_MAX          20u   /* <= 20 shots hard burst safety cap */
#define FTRIG_SHARP_PEAK_THR          1400u /* Optional MF sharpness peak trigger */
#define FTRIG_SHARP_REARM_THR         900u  /* MF sharpness hysteresis re-arm */

#define FTRIG_MOTION_SETTLE_MS        200u  /* Tripod arming baseline settle */
#define FTRIG_MOTION_SAD_THR          14u   /* Mean luma SAD threshold (0..255) */
#define FTRIG_MOTION_EDGE_THR         12u   /* Mean edge-gradient SAD threshold */
#define FTRIG_MOTION_COOLDOWN_MS      1000u /* 1.0 s cooldown after auto-capture */

#define FTRIG_LIGHTNING_SETTLE_FRAMES 4u    /* Fast baseline lock */
#define FTRIG_LIGHTNING_DELTA         48    /* >= +48 luma spike over adaptive baseline */
#define FTRIG_LIGHTNING_COOLDOWN_MS   350u  /* Fast multi-bolt re-arm */

#define FTRIG_AUDIO_STEP_MAX          16u   /* pro_audio_lab RAM meters: 0..16 (3 dB/step) */
#define FTRIG_AUDIO_SETTLE_MS         200u  /* Ambient floor calibration */
#define FTRIG_AUDIO_CLAP_ABS_THR      11u   /* >= -15 dBFS minimum clap/pop/thunder */
#define FTRIG_AUDIO_CLAP_SPIKE_DELTA  5u    /* >= +15 dB transient over ambient floor */
#define FTRIG_AUDIO_DEBOUNCE_MS       1500u /* 1.5 s clap debounce */

/* Live Trigger Sensitivity Scale (1 = least sensitive / high thr .. 10 = most sensitive / low thr) */
#define FTRIG_SENS_MIN                1u
#define FTRIG_SENS_DEFAULT            5u
#define FTRIG_SENS_MAX                10u

static inline ft_u32 ftrig_clamp_sens(ft_u32 s) {
    if (s == 0u) return FTRIG_SENS_DEFAULT;
    if (s < FTRIG_SENS_MIN) return FTRIG_SENS_MIN;
    if (s > FTRIG_SENS_MAX) return FTRIG_SENS_MAX;
    return s;
}

static inline ft_u32 ftrig_trap_sharp_thr(ft_u32 sens) {
    ft_u32 s = ftrig_clamp_sens(sens);
    ft_i32 v = (ft_i32)FTRIG_SHARP_PEAK_THR + ((ft_i32)FTRIG_SENS_DEFAULT - (ft_i32)s) * 160;
    return (v < 400) ? 400u : (ft_u32)v;
}

static inline ft_u32 ftrig_trap_rearm_thr(ft_u32 sens) {
    return (ftrig_trap_sharp_thr(sens) * 9u) / 14u;
}

static inline ft_u32 ftrig_motion_sad_thr(ft_u32 sens) {
    ft_u32 s = ftrig_clamp_sens(sens);
    ft_i32 v = (ft_i32)FTRIG_MOTION_SAD_THR + ((ft_i32)FTRIG_SENS_DEFAULT - (ft_i32)s) * 2;
    return (v < 4) ? 4u : (ft_u32)v;
}

static inline ft_u32 ftrig_motion_edge_thr(ft_u32 sens) {
    ft_u32 s = ftrig_clamp_sens(sens);
    ft_i32 v = (ft_i32)FTRIG_MOTION_EDGE_THR + ((ft_i32)FTRIG_SENS_DEFAULT - (ft_i32)s) * 2;
    return (v < 2) ? 2u : (ft_u32)v;
}

static inline ft_i32 ftrig_lightning_delta_thr(ft_u32 sens) {
    ft_u32 s = ftrig_clamp_sens(sens);
    ft_i32 v = (ft_i32)FTRIG_LIGHTNING_DELTA + ((ft_i32)FTRIG_SENS_DEFAULT - (ft_i32)s) * 6;
    return (v < 16) ? 16 : v;
}

static inline ft_u32 ftrig_audio_abs_thr(ft_u32 sens) {
    ft_u32 s = ftrig_clamp_sens(sens);
    ft_i32 v = (ft_i32)FTRIG_AUDIO_CLAP_ABS_THR + ((ft_i32)FTRIG_SENS_DEFAULT - (ft_i32)s);
    if (v < 6)  v = 6;
    if (v > 15) v = 15;
    return (ft_u32)v;
}

static inline ft_u32 ftrig_audio_spike_thr(ft_u32 sens) {
    ft_u32 s = ftrig_clamp_sens(sens);
    ft_i32 diff = (ft_i32)FTRIG_SENS_DEFAULT - (ft_i32)s;
    ft_i32 adj = (diff >= 0) ? (diff / 2) : -((-diff) / 2);
    ft_i32 v = (ft_i32)FTRIG_AUDIO_CLAP_SPIKE_DELTA + adj;
    if (v < 2) v = 2;
    if (v > 8) v = 8;
    return (ft_u32)v;
}

static inline void ftrig_compute_meters(ft_u32 mode, ft_u32 sens, ft_u32 metric, ft_u32 focus_mode,
                                        ft_u32 *out_sig_pct, ft_u32 *out_thr_pct) {
    ft_u32 sig = 0u, thr = 50u;
    if (mode == FTRIG_MODE_TRAP_SINGLE || mode == FTRIG_MODE_TRAP_BURST) {
        ft_u32 t = ftrig_trap_sharp_thr(sens);
        thr = (t * 100u) / 2200u;
        if (focus_mode == FTRIG_FMODE_MF) {
            sig = (metric * 100u) / 2200u;
        } else {
            if (metric == FTRIG_AF_LOCKED_CMP)    sig = 100u;
            else if (metric == FTRIG_AF_FOCUSING) sig = 45u;
            else if (metric == FTRIG_AF_ALERT)    sig = 15u;
            else                                  sig = 0u;
        }
    } else if (mode == FTRIG_MODE_MOTION) {
        ft_u32 t = ftrig_motion_sad_thr(sens);
        thr = (t * 100u) / 32u;
        sig = (metric * 100u) / 32u;
    } else if (mode == FTRIG_MODE_LIGHTNING) {
        ft_u32 t = (ft_u32)ftrig_lightning_delta_thr(sens);
        thr = (t * 100u) / 96u;
        sig = (metric * 100u) / 96u;
    } else if (mode == FTRIG_MODE_AUDIO_CLAP) {
        ft_u32 t = ftrig_audio_abs_thr(sens);
        thr = (t * 100u) / 16u;
        sig = (metric * 100u) / 16u;
    }
    if (sig > 100u) sig = 100u;
    if (thr > 100u) thr = 100u;
    if (out_sig_pct) *out_sig_pct = sig;
    if (out_thr_pct) *out_thr_pct = thr;
}

/* Trigger Actions Returned by Pure State Machines */
#define FTRIG_ACT_NONE                0u
#define FTRIG_ACT_FIRE_S2             1u
#define FTRIG_ACT_TOGGLE_REC          2u

/* Ver. 2.01 OSAL Key Mailbox (key_status::send_key @ 0x01794860) */
#define FTRIG_OSAL_KEY_MBX            0x005503E0u
#define FTRIG_OSAL_KEY_MSG_SIZE       0x20u
#define FTRIG_OSAL_KEY_WAIT           1u
#define FTRIG_KEY_TACT_STARTSTOP      0x0000001Cu /* Movie REC button keycode */

/* Verified Ver. 2.01 4-argument osal_valloc_msg_wait / osal_snd_msg / osal_free_msg ABIs
 * (disassembly-proven from key_status::send_key @ 0x01794898..0x017948b8 & 0x01794984) */
typedef int (*ftrig_osal_valloc_t)(ft_u32 qid, void **out_msg, ft_u32 size, ft_u32 wait);
typedef int (*ftrig_osal_snd_t)(ft_u32 qid, void *msg);
typedef int (*ftrig_osal_free_t)(ft_u32 qid, void *msg);

/* Shared Host+Target OSAL key pulse sender: exact 4-arg alloc + leak-free error cleanup! */
static inline int ftrig_osal_send_key_pulse(ftrig_osal_valloc_t fn_alloc,
                                            ftrig_osal_snd_t fn_snd,
                                            ftrig_osal_free_t fn_free,
                                            ft_u32 keycode,
                                            ft_u32 pressed) {
    if (!fn_alloc || !fn_snd || !fn_free) return 0;
    void *msg = (void *)0;
    if (fn_alloc(FTRIG_OSAL_KEY_MBX, &msg, FTRIG_OSAL_KEY_MSG_SIZE, FTRIG_OSAL_KEY_WAIT) != 0 || !msg) {
        return 0;
    }
    volatile ft_u32 *mw = (volatile ft_u32 *)msg;
    for (ft_u32 k = 0u; k < 8u; k++) mw[k] = 0u;
    mw[0] = keycode;
    mw[2] = pressed ? 1u : 0u;
    if (fn_snd(FTRIG_OSAL_KEY_MBX, msg) != 0) {
        (void)fn_free(FTRIG_OSAL_KEY_MBX, msg);
        return 0;
    }
    return 1;
}

/* Ver. 2.01 Read-Only AdamSequencer PRC L0 LiveView Ring */
#define FTRIG_CP_PRC_ADAM_BASE        0x01211C80u
#define FTRIG_CP_PRC_ADAM_OFF         0x10u
#define FTRIG_CP_PRC_ADAM_LEN         0x300u
#define FTRIG_DMM_SIZE                4096u
#define FTRIG_DRAM_LO                 0x400000000ULL
#define FTRIG_DRAM_HI                 0x500000000ULL

/* Error Codes */
#define FTRIG_ERR_NONE                0u
#define FTRIG_ERR_NO_DLSYM            1u
#define FTRIG_ERR_PTHREAD             2u
#define FTRIG_ERR_MMAP                3u
#define FTRIG_ERR_IPC_S2              4u
#define FTRIG_ERR_OSAL_REC            5u

/* Lock-Free HUD Telemetry Struct (H.data + FTRIG_HUD_DATA_OFF = +0x0200, 64 B) */
struct ftrig_hud_telemetry {
    volatile ft_u32 magic;        /* +0x00: FTRIG_MAGIC ('FTRG') */
    volatile ft_u32 version;      /* +0x04: 1u */
    volatile ft_u32 mode;         /* +0x08: FTRIG_MODE_* (0..5) */
    volatile ft_u32 armed;        /* +0x0c: 1 when actively armed on LiveView */
    volatile ft_u32 shots_fired;  /* +0x10: total synthetic S2 shots fired */
    volatile ft_u32 rec_toggles;  /* +0x14: total Movie REC clap toggles */
    volatile ft_u32 last_metric;  /* +0x18: AF state / SAD / luma delta / mic step */
    volatile ft_u32 baseline;     /* +0x1c: adaptive luma or ambient mic floor */
    volatile ft_u32 cooldown_ms;  /* +0x20: active cooldown remaining */
    volatile ft_u32 burst_shots;  /* +0x24: shots in current Trap Burst lock */
    volatile ft_u32 disarmed_why; /* +0x28: 0=ok, 1=menu, 2=playback, 3=rec, 4=movie */
    volatile ft_u32 reserved[5];  /* +0x2c..+0x3f */
};

_Static_assert(sizeof(struct ftrig_hud_telemetry) == 64u, "ftrig_hud_telemetry must be 64 B");

/* Disarm reason codes */
#define FTRIG_DISARM_OK               0u
#define FTRIG_DISARM_MENU             1u
#define FTRIG_DISARM_PLAYBACK         2u
#define FTRIG_DISARM_MOVIE_REC        3u
#define FTRIG_DISARM_MOVIE_MODE       4u

/* Trap Focus State Machine */
struct ftrig_trap_sm {
    ft_u32 burst_mode;
    ft_u32 rearmed;
    ft_u32 fired_this_lock;
    ft_u32 defocus_ms;
    ft_u32 burst_count;
    ft_u32 last_af_state;
    ft_u32 last_sharpness;
};

/* Motion Auto-Capture State Machine */
struct ftrig_motion_sm {
    ft_u32 primed;
    ft_u32 settle_ms;
    ft_u32 cooldown_ms;
    ft_u32 last_sad;
    ft_u32 last_edge_sad;
    ft_u32 last_mean_y;
};

/* Lightning Flash-Spike State Machine */
struct ftrig_lightning_sm {
    ft_u32 frames_seen;
    ft_u32 base_q8;       /* Adaptive EMA baseline luma in Q8 (mean << 8) */
    ft_u32 cooldown_ms;
    ft_u32 last_mean_y;
    ft_i32 last_delta;
};

/* Audio Clap Trigger State Machine */
struct ftrig_audio_sm {
    ft_u32 settle_ms;
    ft_u32 floor_q4;      /* Adaptive ambient mic floor in Q4 (step << 4) */
    ft_u32 debounce_ms;
    ft_u32 last_level;
    ft_u32 last_peak;
};

/* =========================================================================
 * Donor Leaf 0x007F Stock idx60 <-> Mode Mapping (stock idx60 = {0,1,2,3,4,6})
 * ========================================================================= */
static inline ft_u32 ftrig_mode_to_raw(ft_u32 mode) {
    if (mode == 5u) return 6u;
    return (mode < 5u) ? mode : 0u;
}

static inline ft_u32 ftrig_raw_to_mode(ft_u32 raw) {
    if (raw == 6u) return 5u;
    return (raw < 5u) ? raw : 0u;
}

/* =========================================================================
 * Menu-Safe ScreenManager & Mode Guard (Ver. 2.01 Lock-Free)
 * ========================================================================= */
static inline int ftrig_is_liveview_sid(ft_u32 sid) {
    if (sid >= 32u) return 0;
    return (((1u << sid) & (FTRIG_LCD_SID_MASK | FTRIG_EVF_SID_MASK)) != 0u) ? 1 : 0;
}

static inline int ftrig_is_shooting_sid(ft_u32 sid) {
    if (sid < 32u) {
        ft_u32 bit = 1u << sid;
        return ((bit & (FTRIG_LCD_SID_MASK | FTRIG_EVF_SID_MASK | FTRIG_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    if (sid == 225u || sid == 226u || sid == 0x343u) return 1;
    return 0;
}

static inline ft_u32 ftrig_resolve_scrmgr_top_sid(const volatile ft_u64 *view9,
                                                  const volatile ft_u64 *ctrl3,
                                                  const volatile ft_u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        ft_u32 s2 = sid3[2];
        return (s2 < 0x4B7u && !ftrig_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        ft_u32 s1 = sid3[1];
        return (s1 < 0x4B7u && !ftrig_is_liveview_sid(s1)) ? s1 : 0x4B7u;
    }
    if (ctrl3[0] != 0ULL || view9[0] != 0ULL || view9[1] != 0ULL || view9[2] != 0ULL) {
        ft_u32 s0 = sid3[0];
        return (s0 < 0x4B7u) ? s0 : 0x4B7u;
    }
    return 0x4B7u;
}

static inline ft_u32 ftrig_rec_is_active(ft_u32 rec_m, ft_u32 rec_p, ft_u32 rec_s1, ft_u32 rec_s2) {
    if ((rec_m  >= 1u && rec_m  <= 3u) || (rec_p  >= 1u && rec_p  <= 3u) ||
        (rec_s1 >= 1u && rec_s1 <= 3u) || (rec_s2 >= 1u && rec_s2 <= 3u)) {
        return 1u;
    }
    return 0u;
}

/* Strictly checks whether a trigger mode is safely armed (0% fires in Menu/Playback/Movie REC!). */
static inline ft_u32 ftrig_check_arm_guard(ft_u32 mode, ft_u32 sid, ft_u32 sysmode, ft_u32 rec_active) {
    if (mode == FTRIG_MODE_OFF) return FTRIG_DISARM_MENU;
    if (!ftrig_is_shooting_sid(sid)) return FTRIG_DISARM_MENU;
    if (sysmode == FTRIG_SYSMODE_PLAYBACK) return FTRIG_DISARM_PLAYBACK;
    if (mode == FTRIG_MODE_AUDIO_CLAP) {
        /* Audio Clap supports Stills S2 (sysmode==2, !rec) AND Movie REC toggle (sysmode==3)! */
        if (sysmode == FTRIG_SYSMODE_STILLS) {
            return rec_active ? FTRIG_DISARM_MOVIE_REC : FTRIG_DISARM_OK;
        }
        if (sysmode == FTRIG_SYSMODE_MOVIE) {
            return FTRIG_DISARM_OK;
        }
        return FTRIG_DISARM_PLAYBACK;
    }
    /* Trap Focus / Motion / Lightning are Stills S2 triggers: strictly block Movie/REC/Playback/Menu! */
    if (rec_active) return FTRIG_DISARM_MOVIE_REC;
    if (sysmode != FTRIG_SYSMODE_STILLS) return FTRIG_DISARM_MOVIE_MODE;
    return FTRIG_DISARM_OK;
}

/* =========================================================================
 * 1. Trap Focus State Machine (Single + Burst <= 20 shots, 150 ms Defocus Re-arm)
 *    Strictly matches PRM 0x252 == 1 (VAL_AF_LOCKSTATE_CMP) ONLY!
 *    NEVER triggers on 4 (VAL_AF_LOCKSTATE_UNFOCUSING), 2 (ALERT), 3 (FOCUSING), 0 (CLEAR).
 * ========================================================================= */
static inline void ftrig_trap_init(struct ftrig_trap_sm *sm, ft_u32 burst_mode) {
    sm->burst_mode      = burst_mode ? 1u : 0u;
    sm->rearmed         = 1u;
    sm->fired_this_lock = 0u;
    sm->defocus_ms      = 0u;
    sm->burst_count     = 0u;
    sm->last_af_state   = FTRIG_AF_CLEAR;
    sm->last_sharpness  = 0u;
}

static inline ft_u32 ftrig_trap_step_sens(struct ftrig_trap_sm *sm,
                                          ft_u32 af_lock_state,
                                          ft_u32 focus_mode,
                                          ft_u32 mf_sharpness,
                                          ft_u32 still_busy,
                                          ft_u32 armed,
                                          ft_u32 dt_ms,
                                          ft_u32 sens) {
    sm->last_af_state  = af_lock_state;
    sm->last_sharpness = mf_sharpness;
    if (!armed) {
        sm->defocus_ms      = 0u;
        sm->burst_count     = 0u;
        sm->fired_this_lock = 0u;
        sm->rearmed         = 1u;
        return FTRIG_ACT_NONE;
    }

    ft_u32 peak_thr  = ftrig_trap_sharp_thr(sens);
    ft_u32 rearm_thr = ftrig_trap_rearm_thr(sens);
    int locked = 0;
    int defocused = 0;
    if (focus_mode == FTRIG_FMODE_MF) {
        /* Manual Focus optional sharpness peak trap (with hysteresis against noise chatter) */
        if (af_lock_state == FTRIG_AF_LOCKED_CMP || mf_sharpness >= peak_thr) {
            locked = 1;
        } else if (mf_sharpness < rearm_thr) {
            defocused = 1;
        }
    } else {
        /* AF mode: STRICTLY PRM 0x252 == 1 (CMP) ONLY — NEVER 4=UNFOCUSING! */
        if (af_lock_state == FTRIG_AF_LOCKED_CMP) {
            locked = 1;
        } else {
            defocused = 1;
        }
    }

    if (!locked) {
        if (defocused) {
            if (sm->defocus_ms < 60000u) sm->defocus_ms += dt_ms;
            if (sm->defocus_ms >= FTRIG_TRAP_REARM_MS) {
                sm->rearmed         = 1u;
                sm->fired_this_lock = 0u;
                sm->burst_count     = 0u;
            }
        }
        return FTRIG_ACT_NONE;
    }

    /* Focus locked: reset defocus timer */
    sm->defocus_ms = 0u;
    if (still_busy) return FTRIG_ACT_NONE;

    if (!sm->burst_mode) {
        if (sm->rearmed && !sm->fired_this_lock) {
            sm->rearmed         = 0u;
            sm->fired_this_lock = 1u;
            sm->burst_count     = 1u;
            return FTRIG_ACT_FIRE_S2;
        }
        return FTRIG_ACT_NONE;
    }

    /* Burst mode: continuous shots while locked, capped strictly at <= FTRIG_TRAP_BURST_MAX (20) */
    if ((sm->rearmed || sm->burst_count > 0u) && sm->burst_count < FTRIG_TRAP_BURST_MAX) {
        sm->rearmed         = 0u;
        sm->fired_this_lock = 1u;
        sm->burst_count++;
        return FTRIG_ACT_FIRE_S2;
    }
    return FTRIG_ACT_NONE;
}

static inline ft_u32 ftrig_trap_step(struct ftrig_trap_sm *sm,
                                     ft_u32 af_lock_state,
                                     ft_u32 focus_mode,
                                     ft_u32 mf_sharpness,
                                     ft_u32 still_busy,
                                     ft_u32 armed,
                                     ft_u32 dt_ms) {
    return ftrig_trap_step_sens(sm, af_lock_state, focus_mode, mf_sharpness,
                                still_busy, armed, dt_ms, FTRIG_SENS_DEFAULT);
}

/* =========================================================================
 * 2. Pure-Integer LiveView ROI Sharpness, Luma & Motion/Edge SAD Metrics
 * ========================================================================= */
static inline ft_u32 ftrig_abs_diff_u32(ft_u32 a, ft_u32 b) {
    return (a >= b) ? (a - b) : (b - a);
}

/* Pure-integer Tenengrad/Sobel sharpness score on a w*h luma ROI (for MF Trap Focus) */
static inline ft_u32 ftrig_roi_sharpness(const ft_u8 *roi, ft_u32 w, ft_u32 h) {
    if (!roi || w < 4u || h < 4u) return 0u;
    ft_u64 acc = 0ULL;
    ft_u32 cnt = 0u;
    for (ft_u32 y = 1u; y + 1u < h; y += 2u) {
        const ft_u8 *r0 = roi + (y - 1u) * w;
        const ft_u8 *r1 = roi + y * w;
        const ft_u8 *r2 = roi + (y + 1u) * w;
        for (ft_u32 x = 1u; x + 1u < w; x += 2u) {
            ft_i32 gx = -(ft_i32)r0[x - 1u] + (ft_i32)r0[x + 1u]
                        - 2 * (ft_i32)r1[x - 1u] + 2 * (ft_i32)r1[x + 1u]
                        - (ft_i32)r2[x - 1u] + (ft_i32)r2[x + 1u];
            ft_i32 gy = -(ft_i32)r0[x - 1u] - 2 * (ft_i32)r0[x] - (ft_i32)r0[x + 1u]
                        + (ft_i32)r2[x - 1u] + 2 * (ft_i32)r2[x] + (ft_i32)r2[x + 1u];
            ft_u32 agx = (gx < 0) ? (ft_u32)(-gx) : (ft_u32)gx;
            ft_u32 agy = (gy < 0) ? (ft_u32)(-gy) : (ft_u32)gy;
            acc += (ft_u64)agx * (ft_u64)agx + (ft_u64)agy * (ft_u64)agy;
            cnt++;
        }
    }
    return (cnt > 0u) ? (ft_u32)(acc / (ft_u64)cnt) : 0u;
}

static inline void ftrig_roi_luma_and_sad(const ft_u8 *prev, const ft_u8 *cur,
                                          ft_u32 w, ft_u32 h,
                                          ft_u32 *mean_y_out,
                                          ft_u32 *sad_mean_out,
                                          ft_u32 *edge_sad_out) {
    ft_u32 n = w * h;
    if (!cur || n == 0u) {
        if (mean_y_out)   *mean_y_out   = 0u;
        if (sad_mean_out) *sad_mean_out = 0u;
        if (edge_sad_out) *edge_sad_out = 0u;
        return;
    }
    ft_u64 sum_y = 0ULL, sum_sad = 0ULL, sum_esad = 0ULL;
    ft_u32 ecnt = 0u;
    for (ft_u32 y = 0u; y < h; y++) {
        const ft_u8 *cr = cur + y * w;
        const ft_u8 *pr = prev ? (prev + y * w) : (const ft_u8 *)0;
        for (ft_u32 x = 0u; x < w; x++) {
            ft_u32 cv = (ft_u32)cr[x];
            sum_y += (ft_u64)cv;
            if (pr) {
                sum_sad += (ft_u64)ftrig_abs_diff_u32(cv, (ft_u32)pr[x]);
                if (x + 1u < w) {
                    ft_i32 cg = (ft_i32)cr[x + 1u] - (ft_i32)cr[x];
                    ft_i32 pg = (ft_i32)pr[x + 1u] - (ft_i32)pr[x];
                    ft_i32 d  = cg - pg;
                    sum_esad += (ft_u64)(d < 0 ? -d : d);
                    ecnt++;
                }
            }
        }
    }
    if (mean_y_out)   *mean_y_out   = (ft_u32)(sum_y / (ft_u64)n);
    if (sad_mean_out) *sad_mean_out = prev ? (ft_u32)(sum_sad / (ft_u64)n) : 0u;
    if (edge_sad_out) *edge_sad_out = (prev && ecnt > 0u) ? (ft_u32)(sum_esad / (ft_u64)ecnt) : 0u;
}

/* =========================================================================
 * 3. Motion Auto-Capture State Machine (Tripod Center-1/2 SAD + 1.0 s Cooldown)
 * ========================================================================= */
static inline void ftrig_motion_init(struct ftrig_motion_sm *sm) {
    sm->primed        = 0u;
    sm->settle_ms     = 0u;
    sm->cooldown_ms   = 0u;
    sm->last_sad      = 0u;
    sm->last_edge_sad = 0u;
    sm->last_mean_y   = 0u;
}

static inline ft_u32 ftrig_motion_step_sens(struct ftrig_motion_sm *sm,
                                            const ft_u8 *prev_roi,
                                            const ft_u8 *cur_roi,
                                            ft_u32 w, ft_u32 h,
                                            ft_u32 armed,
                                            ft_u32 dt_ms,
                                            ft_u32 sens) {
    if (!armed || !cur_roi) {
        sm->primed      = 0u;
        sm->settle_ms   = 0u;
        sm->cooldown_ms = 0u;
        return FTRIG_ACT_NONE;
    }
    ft_u32 mean_y = 0u, sad = 0u, esad = 0u;
    ftrig_roi_luma_and_sad(sm->primed ? prev_roi : (const ft_u8 *)0, cur_roi, w, h,
                           &mean_y, &sad, &esad);
    sm->last_mean_y   = mean_y;
    sm->last_sad      = sad;
    sm->last_edge_sad = esad;

    if (sm->cooldown_ms > dt_ms) sm->cooldown_ms -= dt_ms;
    else sm->cooldown_ms = 0u;

    if (!sm->primed) {
        sm->settle_ms += dt_ms;
        if (sm->settle_ms >= FTRIG_MOTION_SETTLE_MS) sm->primed = 1u;
        return FTRIG_ACT_NONE;
    }

    if (sm->cooldown_ms == 0u &&
        (sad >= ftrig_motion_sad_thr(sens) || esad >= ftrig_motion_edge_thr(sens))) {
        sm->cooldown_ms = FTRIG_MOTION_COOLDOWN_MS;
        return FTRIG_ACT_FIRE_S2;
    }
    return FTRIG_ACT_NONE;
}

static inline ft_u32 ftrig_motion_step(struct ftrig_motion_sm *sm,
                                       const ft_u8 *prev_roi,
                                       const ft_u8 *cur_roi,
                                       ft_u32 w, ft_u32 h,
                                       ft_u32 armed,
                                       ft_u32 dt_ms) {
    return ftrig_motion_step_sens(sm, prev_roi, cur_roi, w, h, armed, dt_ms, FTRIG_SENS_DEFAULT);
}

/* =========================================================================
 * 4. Lightning Flash-Spike Detector (delta >= +48 Luma over Adaptive Baseline)
 * ========================================================================= */
static inline void ftrig_lightning_init(struct ftrig_lightning_sm *sm) {
    sm->frames_seen = 0u;
    sm->base_q8     = 0u;
    sm->cooldown_ms = 0u;
    sm->last_mean_y = 0u;
    sm->last_delta  = 0;
}

static inline ft_u32 ftrig_lightning_step_sens(struct ftrig_lightning_sm *sm,
                                               const ft_u8 *cur_roi,
                                               ft_u32 w, ft_u32 h,
                                               ft_u32 armed,
                                               ft_u32 dt_ms,
                                               ft_u32 sens) {
    if (!armed || !cur_roi) {
        sm->frames_seen = 0u;
        sm->base_q8     = 0u;
        sm->cooldown_ms = 0u;
        sm->last_delta  = 0;
        return FTRIG_ACT_NONE;
    }
    ft_u32 mean_y = 0u;
    ftrig_roi_luma_and_sad((const ft_u8 *)0, cur_roi, w, h, &mean_y, (ft_u32 *)0, (ft_u32 *)0);
    sm->last_mean_y = mean_y;

    if (sm->cooldown_ms > dt_ms) sm->cooldown_ms -= dt_ms;
    else sm->cooldown_ms = 0u;

    if (sm->frames_seen == 0u) {
        sm->base_q8     = mean_y << 8u;
        sm->frames_seen = 1u;
        sm->last_delta  = 0;
        return FTRIG_ACT_NONE;
    }

    ft_u32 base_y = sm->base_q8 >> 8u;
    ft_i32 delta  = (ft_i32)mean_y - (ft_i32)base_y;
    sm->last_delta = delta;

    if (sm->frames_seen < FTRIG_LIGHTNING_SETTLE_FRAMES) {
        sm->base_q8 = (sm->base_q8 * 3u + (mean_y << 8u)) >> 2u;
        sm->frames_seen++;
        return FTRIG_ACT_NONE;
    }

    if (delta >= ftrig_lightning_delta_thr(sens)) {
        /* Do NOT contaminate adaptive baseline with the flash frame! */
        if (sm->cooldown_ms == 0u) {
            sm->cooldown_ms = FTRIG_LIGHTNING_COOLDOWN_MS;
            return FTRIG_ACT_FIRE_S2;
        }
        return FTRIG_ACT_NONE;
    }

    /* Smooth slow-tracking EMA (alpha = 1/16) tracks twilight clouds & ambient drift */
    sm->base_q8 = (sm->base_q8 * 15u + (mean_y << 8u)) >> 4u;
    return FTRIG_ACT_NONE;
}

static inline ft_u32 ftrig_lightning_step(struct ftrig_lightning_sm *sm,
                                          const ft_u8 *cur_roi,
                                          ft_u32 w, ft_u32 h,
                                          ft_u32 armed,
                                          ft_u32 dt_ms) {
    return ftrig_lightning_step_sens(sm, cur_roi, w, h, armed, dt_ms, FTRIG_SENS_DEFAULT);
}

/* =========================================================================
 * 5. Live RAM Audio Clap Trigger (0 CP IPC, 1.5 s Debounce, Stills S2 / Movie REC)
 * ========================================================================= */
static inline void ftrig_audio_init(struct ftrig_audio_sm *sm) {
    sm->settle_ms   = 0u;
    sm->floor_q4    = 0u;
    sm->debounce_ms = 0u;
    sm->last_level  = 0u;
    sm->last_peak   = 0u;
}

static inline ft_u32 ftrig_audio_step_sens(struct ftrig_audio_sm *sm,
                                           ft_u32 ch1_lvl, ft_u32 ch2_lvl,
                                           ft_u32 ch1_pk,  ft_u32 ch2_pk,
                                           ft_u32 sysmode,
                                           ft_u32 armed,
                                           ft_u32 dt_ms,
                                           ft_u32 sens) {
    if (ch1_lvl > FTRIG_AUDIO_STEP_MAX) ch1_lvl = 0u;
    if (ch2_lvl > FTRIG_AUDIO_STEP_MAX) ch2_lvl = 0u;
    if (ch1_pk  > FTRIG_AUDIO_STEP_MAX) ch1_pk  = 0u;
    if (ch2_pk  > FTRIG_AUDIO_STEP_MAX) ch2_pk  = 0u;

    ft_u32 lvl = (ch1_lvl >= ch2_lvl) ? ch1_lvl : ch2_lvl;
    ft_u32 pk  = (ch1_pk  >= ch2_pk)  ? ch1_pk  : ch2_pk;
    ft_u32 sig = (lvl >= pk) ? lvl : pk;
    sm->last_level = lvl;
    sm->last_peak  = pk;

    if (!armed) {
        sm->settle_ms   = 0u;
        sm->debounce_ms = 0u;
        return FTRIG_ACT_NONE;
    }

    if (sm->debounce_ms > dt_ms) sm->debounce_ms -= dt_ms;
    else sm->debounce_ms = 0u;

    if (sm->settle_ms < FTRIG_AUDIO_SETTLE_MS) {
        if (sm->settle_ms == 0u) sm->floor_q4 = lvl << 4u;
        else sm->floor_q4 = (sm->floor_q4 * 3u + (lvl << 4u)) >> 2u;
        sm->settle_ms += dt_ms;
        return FTRIG_ACT_NONE;
    }

    ft_u32 floor_step = sm->floor_q4 >> 4u;
    ft_u32 abs_thr    = ftrig_audio_abs_thr(sens);
    ft_u32 spk_thr    = ftrig_audio_spike_thr(sens);
    int is_clap = (sig >= abs_thr) &&
                  ((sig >= floor_step + spk_thr) || (sig >= 15u));

    if (is_clap) {
        if (sm->debounce_ms == 0u) {
            sm->debounce_ms = FTRIG_AUDIO_DEBOUNCE_MS;
            if (sysmode == FTRIG_SYSMODE_MOVIE) return FTRIG_ACT_TOGGLE_REC;
            if (sysmode == FTRIG_SYSMODE_STILLS) return FTRIG_ACT_FIRE_S2;
        }
        return FTRIG_ACT_NONE;
    }

    /* Update slow ambient floor (alpha = 1/16) when idle */
    sm->floor_q4 = (sm->floor_q4 * 15u + (lvl << 4u)) >> 4u;
    return FTRIG_ACT_NONE;
}

static inline ft_u32 ftrig_audio_step(struct ftrig_audio_sm *sm,
                                      ft_u32 ch1_lvl, ft_u32 ch2_lvl,
                                      ft_u32 ch1_pk,  ft_u32 ch2_pk,
                                      ft_u32 sysmode,
                                      ft_u32 armed,
                                      ft_u32 dt_ms) {
    return ftrig_audio_step_sens(sm, ch1_lvl, ch2_lvl, ch1_pk, ch2_pk,
                                 sysmode, armed, dt_ms, FTRIG_SENS_DEFAULT);
}

/* =========================================================================
 * Pure-Integer ASCII Toast Formatter (0 printf, <= 47 printable bytes + NUL)
 * ========================================================================= */
static inline ft_u32 ftrig_append_str(char *dst, ft_u32 pos, ft_u32 cap, const char *s) {
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}

static inline ft_u32 ftrig_append_u32(char *dst, ft_u32 pos, ft_u32 cap, ft_u32 v) {
    char tmp[12];
    ft_u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u && n < 11u);
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    dst[pos] = '\0';
    return pos;
}

static inline void ftrig_format_mode_toast(char out[48], ft_u32 mode) {
    ft_u32 p = 0u;
    switch (mode) {
        case FTRIG_MODE_OFF:
            p = ftrig_append_str(out, p, 48u, "TRIGGERS - OFF");
            break;
        case FTRIG_MODE_TRAP_SINGLE:
            p = ftrig_append_str(out, p, 48u, "TRAP FOCUS - SINGLE ARMED");
            break;
        case FTRIG_MODE_TRAP_BURST:
            p = ftrig_append_str(out, p, 48u, "TRAP FOCUS - BURST (MAX 20)");
            break;
        case FTRIG_MODE_MOTION:
            p = ftrig_append_str(out, p, 48u, "MOTION CAPTURE - ARMED");
            break;
        case FTRIG_MODE_LIGHTNING:
            p = ftrig_append_str(out, p, 48u, "LIGHTNING TRIGGER - ARMED");
            break;
        case FTRIG_MODE_AUDIO_CLAP:
            p = ftrig_append_str(out, p, 48u, "AUDIO CLAP TRIGGER - ARMED");
            break;
        default:
            p = ftrig_append_str(out, p, 48u, "TRIGGERS - OFF");
            break;
    }
    (void)p;
}

static inline void ftrig_format_fire_toast(char out[48], ft_u32 mode, ft_u32 count, ft_u32 is_rec_toggle) {
    ft_u32 p = 0u;
    if (is_rec_toggle) {
        p = ftrig_append_str(out, p, 48u, "CLAP - MOVIE REC #");
        p = ftrig_append_u32(out, p, 48u, count);
        (void)p;
        return;
    }
    switch (mode) {
        case FTRIG_MODE_TRAP_SINGLE:
        case FTRIG_MODE_TRAP_BURST:
            p = ftrig_append_str(out, p, 48u, "TRAP LOCK - SHOT #");
            break;
        case FTRIG_MODE_MOTION:
            p = ftrig_append_str(out, p, 48u, "MOTION - SHOT #");
            break;
        case FTRIG_MODE_LIGHTNING:
            p = ftrig_append_str(out, p, 48u, "LIGHTNING - SHOT #");
            break;
        case FTRIG_MODE_AUDIO_CLAP:
            p = ftrig_append_str(out, p, 48u, "CLAP - SHOT #");
            break;
        default:
            p = ftrig_append_str(out, p, 48u, "TRIGGER - SHOT #");
            break;
    }
    p = ftrig_append_u32(out, p, 48u, count);
    (void)p;
}

#endif /* WAVE36_FIELD_TRIGGERS_CORE_H */
