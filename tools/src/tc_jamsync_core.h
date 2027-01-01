/*
 * tc_jamsync_core.h — Wave 43 Track 2: Dual-Mode Studio Timecode Jam-Sync Core
 *                     (`tc_jamsync_c2_v1`, Cinema Lab: Frontier Tab 0 G04 #15)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) & Host/QEMU Unit Tests
 *
 * Pure freestanding integer C11:
 *   - 0 floating-point arithmetic, 0 FP/SIMD regs, 0 libc, 0 dynamic alloc
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 NVRAM, 0 NAND, macOS Mach-O & Linux GCC clean
 *
 * Subsystems:
 *   1. SMPTE 12M (ST 12-1) Bi-Phase Mark LTC Decoder @ 48 kHz:
 *      - Supports 23.976 / 24 / 25 / 29.97 NDF / 29.97 DF / 30 fps
 *      - Adaptive DC removal, envelope-scaled hysteresis Schmitt trigger,
 *        sub-sample Q8 zero-crossing interpolation, polarity invariance,
 *        0xBFFC sync word, reverse-sync rejection, and strict 3-consecutive
 *        monotonically incrementing valid frame lock (zero false triggers!).
 *   2. Compact 32-Byte LAN UDP Timecode Beacon (`TCJ1`, UDP :9042):
 *      - IEEE 802.3 CRC-32, anti-replay sequence gate, RFC1918/link-local/
 *        loopback IPv4 filter, and pure-integer latency compensation.
 *   3. Exact SMPTE Frame Arithmetic, 1-Tap TOD RTC Converter & Drift Monitor.
 */
#ifndef WAVE43_TC_JAMSYNC_CORE_H
#define WAVE43_TC_JAMSYNC_CORE_H

typedef __UINT8_TYPE__   tcj_u8;
typedef __INT8_TYPE__    tcj_i8;
typedef __UINT16_TYPE__  tcj_u16;
typedef __INT16_TYPE__   tcj_i16;
typedef __UINT32_TYPE__  tcj_u32;
typedef __INT32_TYPE__   tcj_i32;
typedef __UINT64_TYPE__  tcj_u64;
typedef __INT64_TYPE__   tcj_i64;

/* Module identity & peer HUD ABI */
#define TCJ_MAGIC               0x534A4354u /* 'TCJS' */
#define TCJ_VERSION             1u
#define TCJ_NROWS               8u
#define TCJ_HUD_DATA_OFF        0x0200u

/* Unified NATV / UXMB source ID (matches natv_card_bus.h) */
#ifndef NATV_SRC_TC_JAM
#define NATV_SRC_TC_JAM         57u
#endif
#define UX_SRC_TC_JAM           57u

/* 8 Radio-List Menu Rows (aliases 5213..5220) */
#define TCJ_ROW_OFF             0u /* Off: clean stop/close/clear */
#define TCJ_ROW_LTC_JAM         1u /* Jam 3.5mm LTC (2s & unplug!) */
#define TCJ_ROW_UDP_SYNC        2u /* Wi-Fi UDP TC Sync (:9042) */
#define TCJ_ROW_AUTO_DRIFT      3u /* Auto-Jam (3.5mm+UDP) + Drift Mon */
#define TCJ_ROW_TOD_JAM         4u /* Jam System Clock TOD (1-tap RTC) */
#define TCJ_ROW_LTC_MON         5u /* LTC Signal Monitor (100% RO, 0 TC writes) */
#define TCJ_ROW_SYNC_FOLLOWER   6u /* Multi-Cam LAN Sync REC Follower (UDP :9042) */
#define TCJ_ROW_SYNC_LEADER     7u /* Multi-Cam LAN Sync REC Leader (Broadcast REC) */

/* Supported SMPTE 12M frame-rate codes */
#define TCJ_FPS_23976           0u /* 24000/1001 fps (2002.0 samples/frame @ 48 kHz) */
#define TCJ_FPS_24              1u /* 24/1 fps       (2000.0 samples/frame @ 48 kHz) */
#define TCJ_FPS_25              2u /* 25/1 fps EBU   (1920.0 samples/frame @ 48 kHz) */
#define TCJ_FPS_2997_NDF        3u /* 30000/1001 NDF (1601.6 samples/frame @ 48 kHz) */
#define TCJ_FPS_2997_DF         4u /* 30000/1001 DF  (1601.6 samples/frame @ 48 kHz) */
#define TCJ_FPS_30              5u /* 30/1 fps       (1600.0 samples/frame @ 48 kHz) */
#define TCJ_FPS_COUNT           6u

/* SMPTE 12M LTC decoder parameters @ 48,000 Hz */
#define TCJ_SAMPLE_RATE         48000u
#define TCJ_LTC_SYNC_WORD       0xBFFCu /* bits 64..79: 0011 1111 1111 1101 */
#define TCJ_LTC_SYNC_REV        0x3FFDu /* reverse-play sync (explicitly ignored) */
#define TCJ_LTC_LOCK_FRAMES     3u      /* 3 consecutive monotonic frames required */
#define TCJ_LTC_MIN_THRESH      96      /* ~ -50 dBFS absolute noise floor */
#define TCJ_LTC_INIT_BIT_Q8     5760u   /* 22.5 samples * 256: cleanly splits all 23.976..30 fps */
#define TCJ_LTC_MIN_BIT_Q8      3840u   /* 15.0 samples * 256 (~40 fps upper bound) */
#define TCJ_LTC_MAX_BIT_Q8      8192u   /* 32.0 samples * 256 (~18.75 fps lower bound) */

/* Wi-Fi / LAN UDP Timecode Beacon & Multi-Cam Sync REC (`TCJ1`) wire constants */
#define TCJ_UDP_PORT            9042u
#define TCJ_PKT_BYTES           32u /* Legacy cmd=0 TC beacon */
#define TCJ_SYNC_PKT_BYTES      36u /* Wave 54 cmd=1|2 authenticated Sync REC */
#define TCJ_PKT_MAGIC           0x54434A31u /* "TCJ1" big-endian */
#define TCJ_PKT_VERSION         1u
#define TCJ_PKT_MAX_LATENCY_MS  500u

/* Wave 54 Multi-Cam Sync REC command codes (wire hdr byte 7) & session PIN bounds */
#define TCJ_CMD_TC_BEACON       0u
#define TCJ_CMD_SYNC_REC_START  1u
#define TCJ_CMD_SYNC_REC_STOP   2u
#define TCJ_DEFAULT_SYNC_PIN    7201u
#define TCJ_SYNC_PIN_MIN        1u
#define TCJ_SYNC_PIN_MAX        99999999u
#define TCJ_SYNC_LEADER_SID     0x4C44u /* 'LD' default Leader sender_id */

#define TCJ_PKT_F_DROP_FRAME    (1u << 0)
#define TCJ_PKT_F_FREE_RUN      (1u << 1)
#define TCJ_PKT_F_FORCE_JAM     (1u << 2)
#define TCJ_PKT_F_TONE_BEEP     (1u << 3)

/* Packet validation error codes */
#define TCJ_PKT_OK              0u
#define TCJ_PKT_ERR_LEN         1u
#define TCJ_PKT_ERR_MAGIC       2u
#define TCJ_PKT_ERR_VERSION     3u
#define TCJ_PKT_ERR_CRC         4u
#define TCJ_PKT_ERR_FPS         5u
#define TCJ_PKT_ERR_TC_RANGE    6u
#define TCJ_PKT_ERR_LATENCY     7u
#define TCJ_PKT_ERR_REPLAY      8u
#define TCJ_PKT_ERR_NON_LAN     9u
#define TCJ_PKT_ERR_CMD         10u
#define TCJ_PKT_ERR_AUTH        11u

/* Jam source & runtime state codes */
#define TCJ_SRC_NONE            0u
#define TCJ_SRC_LTC             1u
#define TCJ_SRC_UDP             2u
#define TCJ_SRC_TOD             3u

#define TCJ_STATE_OFF           0u
#define TCJ_STATE_ARMED_LTC     1u
#define TCJ_STATE_ARMED_UDP     2u
#define TCJ_STATE_ARMED_AUTO    3u
#define TCJ_STATE_JAMMED        4u
#define TCJ_STATE_MONITOR       5u
#define TCJ_STATE_REC_GUARD     6u
#define TCJ_STATE_SYNC_FOLLOWER 7u
#define TCJ_STATE_SYNC_LEADER   8u

/* Ver. 2.01 OSAL Key Mailbox & ScreenManager Movie REC Guard (disassembly-verified!) */
#define TCJ_OSAL_KEY_MBX        0x005503E0u
#define TCJ_OSAL_KEY_MSG_SIZE   0x20u
#define TCJ_OSAL_KEY_WAIT       1u
#define TCJ_KEY_TACT_STARTSTOP  0x0000001Cu /* Movie REC button keycode */
#define TCJ_SYSMODE_STILLS      2u
#define TCJ_SYSMODE_MOVIE       3u
#define TCJ_LCD_SID_MASK        0x000010F0u
#define TCJ_EVF_SID_MASK        0x00002F00u
#define TCJ_MAG_SID_MASK        0x0000C000u

typedef int (*tcj_osal_valloc_t)(tcj_u32 qid, void **out_msg, tcj_u32 size, tcj_u32 wait);
typedef int (*tcj_osal_snd_t)(tcj_u32 qid, void *msg);
typedef int (*tcj_osal_free_t)(tcj_u32 qid, void *msg);

static inline int tcj_osal_send_key_pulse(tcj_osal_valloc_t fn_alloc,
                                          tcj_osal_snd_t fn_snd,
                                          tcj_osal_free_t fn_free,
                                          tcj_u32 keycode,
                                          tcj_u32 pressed) {
    if (!fn_alloc || !fn_snd || !fn_free) return 0;
    void *msg = (void *)0;
    if (fn_alloc(TCJ_OSAL_KEY_MBX, &msg, TCJ_OSAL_KEY_MSG_SIZE, TCJ_OSAL_KEY_WAIT) != 0 || !msg) {
        return 0;
    }
    volatile tcj_u32 *mw = (volatile tcj_u32 *)msg;
    for (tcj_u32 k = 0u; k < 8u; k++) mw[k] = 0u;
    mw[0] = keycode;
    mw[2] = pressed ? 1u : 0u;
    if (fn_snd(TCJ_OSAL_KEY_MBX, msg) != 0) {
        (void)fn_free(TCJ_OSAL_KEY_MBX, msg);
        return 0;
    }
    return 1;
}

static inline int tcj_is_liveview_sid(tcj_u32 sid) {
    if (sid >= 32u) return 0;
    return (((1u << sid) & (TCJ_LCD_SID_MASK | TCJ_EVF_SID_MASK)) != 0u) ? 1 : 0;
}

static inline int tcj_is_shooting_sid(tcj_u32 sid) {
    if (sid < 32u) {
        tcj_u32 bit = 1u << sid;
        return ((bit & (TCJ_LCD_SID_MASK | TCJ_EVF_SID_MASK | TCJ_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    if (sid == 225u || sid == 226u || sid == 0x343u) return 1;
    return 0;
}

static inline tcj_u32 tcj_resolve_scrmgr_top_sid(const volatile tcj_u64 *view9,
                                                 const volatile tcj_u64 *ctrl3,
                                                 const volatile tcj_u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        tcj_u32 s2 = sid3[2];
        return (s2 < 0x4B7u && !tcj_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        tcj_u32 s1 = sid3[1];
        return (s1 < 0x4B7u && !tcj_is_liveview_sid(s1)) ? s1 : 0x4B7u;
    }
    if (ctrl3[0] != 0ULL || view9[0] != 0ULL || view9[1] != 0ULL || view9[2] != 0ULL) {
        tcj_u32 s0 = sid3[0];
        return (s0 < 0x4B7u) ? s0 : 0x4B7u;
    }
    return 0x4B7u;
}

static inline tcj_u32 tcj_sync_pin_preset(tcj_u32 idx) {
    return TCJ_DEFAULT_SYNC_PIN + (idx & 3u); /* 7201..7204 */
}

/* Audio capture backend codes */
#define TCJ_AUD_NONE            0u
#define TCJ_AUD_BTAB_RING       1u /* Ver. 2.01 av-cam.bin BTAB RO 48 kHz LPCM ring */
#define TCJ_AUD_ALSA_PCM        2u /* RO non-blocking /dev/snd/pcmC*D0c */
#define TCJ_AUD_CP_LEVEL_ONLY   3u /* Lock-free appFw RAM audio level PRM fallback */

/* =========================================================================
 * 1. Core Data Structures
 * ========================================================================= */

struct tcj_timecode {
    tcj_u8 hh;         /* 0..23 */
    tcj_u8 mm;         /* 0..59 */
    tcj_u8 ss;         /* 0..59 */
    tcj_u8 ff;         /* 0..29 */
    tcj_u8 fps_code;   /* TCJ_FPS_* */
    tcj_u8 drop_frame; /* 1=DF (';'), 0=NDF (':') */
    tcj_u8 valid;      /* 1 if validated */
    tcj_u8 pad;
};

struct tcj_beacon_pkt {
    tcj_u8  version;
    tcj_u8  flags;
    tcj_u8  fps_code;
    tcj_u8  reserved; /* mirrors wire byte 7 (cmd: 0=TC_BEACON, 1=SYNC_START, 2=SYNC_STOP) */
    tcj_u32 seq;
    struct tcj_timecode tc;
    tcj_u32 subframe_us;
    tcj_u16 latency_comp_ms;
    tcj_u16 sender_id;
    tcj_u32 tx_epoch_s;
    tcj_u8  cmd;
    tcj_u8  pad_cmd[3];
    tcj_u32 pin_tag;
};

struct tcj_replay_state {
    tcj_u32 has_last;
    tcj_u32 last_seq;
    tcj_u16 last_sender_id;
    tcj_u16 pad;
};

/* Pure-integer SMPTE 12M Bi-Phase Mark LTC decoder state (single channel) */
struct tcj_ltc_dec {
    tcj_i32 dc_q8;             /* DC offset tracker (Q8) */
    tcj_i32 env_q8;            /* Signal envelope tracker (Q8) */
    tcj_i32 prev_x;            /* Previous DC-removed sample */
    tcj_i32 sign;              /* Current Schmitt polarity (+1 or -1) */
    tcj_u64 sample_idx;        /* Monotonic sample counter */
    tcj_u64 cand_zero_q8;      /* Most recent interpolated zero-crossing (Q8 samples) */
    tcj_u64 last_edge_q8;      /* Previous confirmed transition (Q8 samples) */
    tcj_u64 last_sync_q8;      /* Sample position (Q8) of previous 0xBFFC sync */
    tcj_u32 bit_period_q8;     /* Adaptive bit cell duration (Q8 samples) */
    tcj_u32 half_pending;      /* 1 when first half of a '1' bit was observed */
    tcj_u32 first_half_dt_q8;  /* Duration of first half-bit (Q8) */
    tcj_u32 has_edge;          /* 1 after first transition */
    tcj_u32 has_cand_zero;     /* 1 if cand_zero_q8 is fresh */
    tcj_u32 has_prev_sync;     /* 1 after first valid 0xBFFC candidate */
    tcj_u32 bits_since_sync;   /* Bits shifted since previous 0xBFFC */
    tcj_u64 shift_lo64;        /* Bits 0..63 of 80-bit shift register */
    tcj_u16 shift_hi16;        /* Bits 64..79 (sync word 0xBFFC when aligned) */
    tcj_u16 block_peak_abs;    /* Peak absolute sample in recent block (0..32767) */
    tcj_u32 consec_valid;      /* Consecutive monotonically incrementing valid frames */
    tcj_u32 locked;            /* 1 once consec_valid >= TCJ_LTC_LOCK_FRAMES */
    tcj_u32 frames_decoded;    /* Total valid 0xBFFC frames decoded */
    tcj_u32 sync_rejects;      /* Rejected/broken frames (noise/bad BCD/non-monotonic) */
    tcj_u32 span_cnt;          /* Number of exact 80-bit frame intervals summed */
    tcj_u64 span_sum_q8;       /* Sum of frame durations (Q8 samples) for exact FPS ID */
    struct tcj_timecode prev_tc;     /* Previous valid candidate frame */
    struct tcj_timecode last_tc;     /* Latest decoded frame (for display/monitor) */
    struct tcj_timecode locked_tc;   /* Locked frame T (jam target = next_frame(T)) */
    tcj_u64 locked_sample_idx;       /* Sample index when locked_tc finished */
};

/* Drift estimation reference & live readout */
struct tcj_drift_ref {
    tcj_u32 active;
    tcj_u32 jam_total_frames;
    tcj_u64 jam_mono_ns;
    tcj_u8  fps_code;
    tcj_u8  drop_frame;
    tcj_u8  pad[2];
};

struct tcj_drift_out {
    tcj_u32 elapsed_s;
    tcj_i32 drift_frames;      /* camera_frames - expected_frames (signed) */
    tcj_i32 drift_ms;          /* signed milliseconds */
    tcj_i32 drift_ppm;         /* signed parts-per-million (valid once elapsed_s >= 10) */
    struct tcj_timecode expected_tc;
};

/* Lock-free 64-byte peer HUD telemetry struct at H.data + TCJ_HUD_DATA_OFF */
struct tcj_hud_telemetry {
    tcj_u32 magic;             /* +0x00: TCJ_MAGIC ('TCJS') */
    tcj_u32 version;           /* +0x04: TCJ_VERSION (1) */
    tcj_u32 state;             /* +0x08: TCJ_STATE_* */
    tcj_u32 mode;              /* +0x0c: TCJ_ROW_* (0..5) */
    tcj_u32 jam_src;           /* +0x10: TCJ_SRC_* */
    tcj_u32 jam_count;         /* +0x14: total successful TC jams */
    tcj_u8  tc_hh;             /* +0x18 */
    tcj_u8  tc_mm;             /* +0x19 */
    tcj_u8  tc_ss;             /* +0x1a */
    tcj_u8  tc_ff;             /* +0x1b */
    tcj_u8  fps_code;          /* +0x1c */
    tcj_u8  drop_frame;        /* +0x1d */
    tcj_u8  ltc_locked;        /* +0x1e */
    tcj_u8  ltc_peak_pct;      /* +0x1f: 0..100 */
    tcj_i32 drift_ms;          /* +0x20 */
    tcj_i32 drift_ppm;         /* +0x24 */
    tcj_u32 ltc_consec;        /* +0x28 */
    tcj_u32 udp_rx_ok;         /* +0x2c */
    tcj_u32 udp_rx_rej;        /* +0x30 */
    tcj_u32 aud_backend;       /* +0x34: TCJ_AUD_* */
    tcj_u32 rec_guarded;       /* +0x38: 1 if last jam deferred/blocked by REC */
    tcj_u32 seq;               /* +0x3c: monotonic update sequence */
};
_Static_assert(sizeof(struct tcj_hud_telemetry) == 64u, "tcj_hud_telemetry must be 64 B");

/* =========================================================================
 * 2. Pure-Integer SMPTE Timecode & Frame-Rate Helpers
 * ========================================================================= */

static inline tcj_u32 tcj_fps_nominal(tcj_u8 fps_code) {
    if (fps_code == TCJ_FPS_25) return 25u;
    if (fps_code == TCJ_FPS_2997_NDF || fps_code == TCJ_FPS_2997_DF || fps_code == TCJ_FPS_30) {
        return 30u;
    }
    return 24u;
}

static inline tcj_u8 tcj_fps_is_df(tcj_u8 fps_code) {
    return (fps_code == TCJ_FPS_2997_DF) ? 1u : 0u;
}

/* Exact rational FPS = num / den */
static inline void tcj_fps_rational(tcj_u8 fps_code, tcj_u32 *out_num, tcj_u32 *out_den) {
    if (fps_code == TCJ_FPS_24) {
        *out_num = 24u; *out_den = 1u;
    } else if (fps_code == TCJ_FPS_25) {
        *out_num = 25u; *out_den = 1u;
    } else if (fps_code == TCJ_FPS_2997_NDF || fps_code == TCJ_FPS_2997_DF) {
        *out_num = 30000u; *out_den = 1001u;
    } else if (fps_code == TCJ_FPS_30) {
        *out_num = 30u; *out_den = 1u;
    } else {
        *out_num = 24000u; *out_den = 1001u;
    }
}

/* Map Sony camera movie FPS (24/25/30/50/60/100/120) + DF flag to SMPTE 12M fps_code.
 * 50/60/100/120p camera modes carry 25/29.97/30 SMPTE 12M base timecode rates. */
static inline tcj_u8 tcj_camera_fps_to_code(tcj_u32 cam_fps, tcj_u32 df_mode_is_df) {
    if (cam_fps == 25u || cam_fps == 50u || cam_fps == 100u) return TCJ_FPS_25;
    if (cam_fps == 30u || cam_fps == 60u || cam_fps == 120u) {
        return df_mode_is_df ? TCJ_FPS_2997_DF : TCJ_FPS_2997_NDF;
    }
    return TCJ_FPS_23976;
}

static inline tcj_u32 tcj_tc_is_valid(const struct tcj_timecode *tc) {
    if (!tc || tc->fps_code >= TCJ_FPS_COUNT) return 0u;
    tcj_u32 max_f = tcj_fps_nominal(tc->fps_code);
    if (tc->hh > 23u || tc->mm > 59u || tc->ss > 59u || tc->ff >= max_f) return 0u;
    if (tc->drop_frame != 0u) {
        if (tc->fps_code != TCJ_FPS_2997_DF) return 0u;
        if (tc->ss == 0u && (tc->mm % 10u) != 0u && tc->ff < 2u) return 0u;
    }
    return 1u;
}

static inline void tcj_tc_increment(struct tcj_timecode *tc) {
    if (!tc) return;
    tcj_u32 max_f = tcj_fps_nominal(tc->fps_code);
    tc->ff++;
    if (tc->ff >= max_f) {
        tc->ff = 0u;
        tc->ss++;
        if (tc->ss >= 60u) {
            tc->ss = 0u;
            tc->mm++;
            if (tc->mm >= 60u) {
                tc->mm = 0u;
                tc->hh++;
                if (tc->hh >= 24u) tc->hh = 0u;
            }
            if (tc->drop_frame != 0u && tc->fps_code == TCJ_FPS_2997_DF && (tc->mm % 10u) != 0u) {
                tc->ff = 2u;
            }
        }
    }
    tc->valid = 1u;
}

static inline tcj_u32 tcj_tc_equal_hmsf(const struct tcj_timecode *a, const struct tcj_timecode *b) {
    if (!a || !b) return 0u;
    return (a->hh == b->hh && a->mm == b->mm && a->ss == b->ss && a->ff == b->ff) ? 1u : 0u;
}

static inline tcj_u32 tcj_frames_per_day(tcj_u8 fps_code) {
    if (fps_code == TCJ_FPS_2997_DF) {
        /* 24h @ 30fps = 2,592,000 minus 2 frames/min * (1440 - 144) = 2,589,408 exact */
        return 2589408u;
    }
    return 86400u * tcj_fps_nominal(fps_code);
}

static inline tcj_u32 tcj_tc_to_total_frames(const struct tcj_timecode *tc) {
    if (!tc) return 0u;
    tcj_u32 nom = tcj_fps_nominal(tc->fps_code);
    tcj_u32 tot_s = (tcj_u32)tc->hh * 3600u + (tcj_u32)tc->mm * 60u + (tcj_u32)tc->ss;
    tcj_u32 frames = tot_s * nom + (tcj_u32)tc->ff;
    if (tc->drop_frame != 0u && tc->fps_code == TCJ_FPS_2997_DF) {
        tcj_u32 tot_m = (tcj_u32)tc->hh * 60u + (tcj_u32)tc->mm;
        tcj_u32 dropped = 2u * (tot_m - (tot_m / 10u));
        frames = (frames >= dropped) ? (frames - dropped) : 0u;
    }
    return frames;
}

static inline void tcj_total_frames_to_tc(tcj_u32 total_frames, tcj_u8 fps_code,
                                          struct tcj_timecode *out) {
    if (!out) return;
    if (fps_code >= TCJ_FPS_COUNT) fps_code = TCJ_FPS_23976;
    tcj_u32 day_f = tcj_frames_per_day(fps_code);
    tcj_u32 f = total_frames % day_f;
    out->fps_code   = fps_code;
    out->drop_frame = tcj_fps_is_df(fps_code);
    out->pad        = 0u;

    if (fps_code == TCJ_FPS_2997_DF) {
        /* SMPTE ST 12-1 exact 29.97 DF inverse:
         *   10 minutes = 17,982 frames; 1 non-10th minute = 1,798 frames; 1st min of 10 = 1,800 */
        tcj_u32 d = f / 17982u;
        tcj_u32 m = f % 17982u;
        tcj_u32 adj = f + 18u * d;
        if (m >= 2u) {
            adj += 2u * ((m - 2u) / 1798u);
        }
        out->ff = (tcj_u8)(adj % 30u);
        tcj_u32 s = adj / 30u;
        out->ss = (tcj_u8)(s % 60u);
        tcj_u32 mn = s / 60u;
        out->mm = (tcj_u8)(mn % 60u);
        out->hh = (tcj_u8)((mn / 60u) % 24u);
    } else {
        tcj_u32 nom = tcj_fps_nominal(fps_code);
        out->ff = (tcj_u8)(f % nom);
        tcj_u32 s = f / nom;
        out->ss = (tcj_u8)(s % 60u);
        tcj_u32 mn = s / 60u;
        out->mm = (tcj_u8)(mn % 60u);
        out->hh = (tcj_u8)((mn / 60u) % 24u);
    }
    out->valid = 1u;
}

static inline void tcj_tc_add_frames(struct tcj_timecode *tc, tcj_u32 delta_frames) {
    if (!tc || delta_frames == 0u) return;
    tcj_u32 cur = tcj_tc_to_total_frames(tc);
    tcj_total_frames_to_tc(cur + delta_frames, tc->fps_code, tc);
}

/* Convert Linux CLOCK_REALTIME (tv_sec, tv_nsec) to Free-Run Time-of-Day SMPTE TC. */
static inline void tcj_tod_from_utc_ns(tcj_u64 tv_sec, tcj_u32 tv_nsec,
                                       tcj_i32 tz_offset_min, tcj_u8 fps_code,
                                       struct tcj_timecode *out) {
    if (!out) return;
    if (fps_code >= TCJ_FPS_COUNT) fps_code = TCJ_FPS_23976;
    if (tv_nsec >= 1000000000u) tv_nsec %= 1000000000u;

    tcj_i64 sec_day = (tcj_i64)(tv_sec % 86400ULL) + (tcj_i64)tz_offset_min * 60LL;
    sec_day %= 86400LL;
    if (sec_day < 0LL) sec_day += 86400LL;

    tcj_u32 hh = (tcj_u32)(sec_day / 3600LL);
    tcj_u32 rem = (tcj_u32)(sec_day % 3600LL);
    tcj_u32 mm = rem / 60u;
    tcj_u32 ss = rem % 60u;
    tcj_u32 nom = tcj_fps_nominal(fps_code);
    tcj_u32 ff = (tcj_u32)(((tcj_u64)tv_nsec * (tcj_u64)nom) / 1000000000ULL);
    if (ff >= nom) ff = nom - 1u;
    if (fps_code == TCJ_FPS_2997_DF && ss == 0u && (mm % 10u) != 0u && ff < 2u) {
        ff = 2u;
    }

    out->hh         = (tcj_u8)hh;
    out->mm         = (tcj_u8)mm;
    out->ss         = (tcj_u8)ss;
    out->ff         = (tcj_u8)ff;
    out->fps_code   = fps_code;
    out->drop_frame = tcj_fps_is_df(fps_code);
    out->valid      = 1u;
    out->pad        = 0u;
}

/* Pure-integer crystal drift estimator: compares CLOCK_MONOTONIC elapsed frames vs camera TC. */
static inline void tcj_drift_calc(const struct tcj_drift_ref *ref, tcj_u64 now_mono_ns,
                                  const struct tcj_timecode *cam_tc, struct tcj_drift_out *out) {
    if (!out) return;
    out->elapsed_s    = 0u;
    out->drift_frames = 0;
    out->drift_ms     = 0;
    out->drift_ppm    = 0;
    out->expected_tc.hh = 0u; out->expected_tc.mm = 0u;
    out->expected_tc.ss = 0u; out->expected_tc.ff = 0u;
    out->expected_tc.fps_code = ref ? ref->fps_code : TCJ_FPS_23976;
    out->expected_tc.drop_frame = ref ? ref->drop_frame : 0u;
    out->expected_tc.valid = 0u; out->expected_tc.pad = 0u;
    if (!ref || ref->active == 0u || now_mono_ns < ref->jam_mono_ns) return;

    tcj_u64 dt_ns = now_mono_ns - ref->jam_mono_ns;
    out->elapsed_s = (tcj_u32)(dt_ns / 1000000000ULL);

    tcj_u32 fps_n = 24000u, fps_d = 1001u;
    tcj_fps_rational(ref->fps_code, &fps_n, &fps_d);

    /* elapsed_frames = round(dt_ns * fps_n / (1e9 * fps_d)) without 64-bit overflow */
    tcj_u64 dt_s  = dt_ns / 1000000000ULL;
    tcj_u64 dt_rn = dt_ns % 1000000000ULL;
    tcj_u64 denom = 1000000000ULL * (tcj_u64)fps_d;
    tcj_u64 whole_f = (dt_s * (tcj_u64)fps_n) / (tcj_u64)fps_d;
    tcj_u64 whole_r = (dt_s * (tcj_u64)fps_n) % (tcj_u64)fps_d;
    tcj_u64 frac_num = whole_r * 1000000000ULL + dt_rn * (tcj_u64)fps_n;
    tcj_u64 elap_frames = whole_f + ((frac_num + (denom >> 1u)) / denom);

    tcj_u32 day_f = tcj_frames_per_day(ref->fps_code);
    tcj_u32 exp_f = (tcj_u32)((((tcj_u64)ref->jam_total_frames) + elap_frames) % (tcj_u64)day_f);
    tcj_total_frames_to_tc(exp_f, ref->fps_code, &out->expected_tc);

    if (cam_tc && cam_tc->valid != 0u) {
        struct tcj_timecode norm = *cam_tc;
        norm.fps_code   = ref->fps_code;
        norm.drop_frame = ref->drop_frame;
        tcj_u32 cam_f = tcj_tc_to_total_frames(&norm);
        tcj_i32 diff = (tcj_i32)cam_f - (tcj_i32)exp_f;
        tcj_i32 half_day = (tcj_i32)(day_f >> 1u);
        if (diff > half_day)       diff -= (tcj_i32)day_f;
        else if (diff < -half_day) diff += (tcj_i32)day_f;
        out->drift_frames = diff;

        /* drift_ms = diff * 1000 * fps_d / fps_n */
        tcj_i64 ms_num = (tcj_i64)diff * 1000LL * (tcj_i64)fps_d;
        out->drift_ms = (tcj_i32)(ms_num / (tcj_i64)fps_n);

        if (out->elapsed_s >= 10u) {
            /* ppm = drift_ms * 1000 / elapsed_s */
            tcj_i64 ppm = ((tcj_i64)out->drift_ms * 1000LL) / (tcj_i64)out->elapsed_s;
            if (ppm > 9999LL) ppm = 9999LL;
            if (ppm < -9999LL) ppm = -9999LL;
            out->drift_ppm = (tcj_i32)ppm;
        }
    }
}

/* =========================================================================
 * 3. Pure-Integer SMPTE 12M Bi-Phase Mark LTC Decoder @ 48 kHz
 * ========================================================================= */

static inline void tcj_ltc_dec_init(struct tcj_ltc_dec *dec) {
    if (!dec) return;
    tcj_u8 *p = (tcj_u8 *)dec;
    for (tcj_u32 i = 0u; i < (tcj_u32)sizeof(*dec); i++) p[i] = 0u;
    dec->sign          = 1;
    dec->bit_period_q8 = TCJ_LTC_INIT_BIT_Q8;
}

static inline void tcj_ltc_dec_reset_lock(struct tcj_ltc_dec *dec) {
    if (!dec) return;
    dec->consec_valid    = 0u;
    dec->locked          = 0u;
    dec->has_prev_sync   = 0u;
    dec->bits_since_sync = 0u;
    dec->span_cnt        = 0u;
    dec->span_sum_q8     = 0ULL;
    dec->prev_tc.valid   = 0u;
    dec->locked_tc.valid = 0u;
}

static inline tcj_u32 tcj_ltc_classify_fps(tcj_u64 avg_frame_q8, tcj_u8 drop_flag, tcj_u8 ff,
                                           tcj_u8 *out_fps_code) {
    /* 23.976 / 24 fps band: nominal 2002.0 (512512) vs 2000.0 (512000) Q8 samples/frame */
    if (avg_frame_q8 >= (1960ULL << 8u) && avg_frame_q8 <= (2045ULL << 8u)) {
        if (ff >= 24u || drop_flag != 0u) return 0u;
        *out_fps_code = (avg_frame_q8 >= (2001ULL << 8u)) ? TCJ_FPS_23976 : TCJ_FPS_24;
        return 1u;
    }
    /* 25 fps EBU band: nominal 1920.0 (491520) Q8 samples/frame */
    if (avg_frame_q8 >= (1880ULL << 8u) && avg_frame_q8 < (1960ULL << 8u)) {
        if (ff >= 25u || drop_flag != 0u) return 0u;
        *out_fps_code = TCJ_FPS_25;
        return 1u;
    }
    /* 29.97 / 30 fps band: nominal 1601.6 (410010) vs 1600.0 (409600) Q8 samples/frame */
    if (avg_frame_q8 >= (1560ULL << 8u) && avg_frame_q8 <= (1645ULL << 8u)) {
        if (ff >= 30u) return 0u;
        if (drop_flag != 0u) {
            *out_fps_code = TCJ_FPS_2997_DF;
        } else {
            /* Midpoint between 1600.0*256 (409600) and 1601.6*256 (410010) is 409805 */
            *out_fps_code = (avg_frame_q8 >= 409805ULL) ? TCJ_FPS_2997_NDF : TCJ_FPS_30;
        }
        return 1u;
    }
    return 0u;
}

static inline void tcj_ltc_on_bit(struct tcj_ltc_dec *dec, tcj_u32 bit, tcj_u64 edge_q8) {
    dec->shift_lo64 = (dec->shift_lo64 >> 1u) | (((tcj_u64)(dec->shift_hi16 & 1u)) << 63u);
    dec->shift_hi16 = (tcj_u16)((dec->shift_hi16 >> 1u) | (tcj_u16)((bit & 1u) << 15u));
    if (dec->bits_since_sync < 0xFFFFu) dec->bits_since_sync++;

    if (dec->shift_hi16 != TCJ_LTC_SYNC_WORD) return;

    tcj_u64 lo = dec->shift_lo64;
    tcj_u32 f_u = (tcj_u32)((lo >>  0u) & 0xFu);
    tcj_u32 f_t = (tcj_u32)((lo >>  8u) & 0x3u);
    tcj_u8  df  = (tcj_u8) ((lo >> 10u) & 0x1u);
    tcj_u32 s_u = (tcj_u32)((lo >> 16u) & 0xFu);
    tcj_u32 s_t = (tcj_u32)((lo >> 24u) & 0x7u);
    tcj_u32 m_u = (tcj_u32)((lo >> 32u) & 0xFu);
    tcj_u32 m_t = (tcj_u32)((lo >> 40u) & 0x7u);
    tcj_u32 h_u = (tcj_u32)((lo >> 48u) & 0xFu);
    tcj_u32 h_t = (tcj_u32)((lo >> 56u) & 0x3u);

    if (f_u > 9u || s_u > 9u || s_t > 5u || m_u > 9u || m_t > 5u || h_u > 9u || h_t > 2u) {
        dec->sync_rejects++;
        dec->consec_valid  = 0u;
        dec->has_prev_sync = 0u;
        return;
    }

    tcj_u8 ff = (tcj_u8)(f_t * 10u + f_u);
    tcj_u8 ss = (tcj_u8)(s_t * 10u + s_u);
    tcj_u8 mm = (tcj_u8)(m_t * 10u + m_u);
    tcj_u8 hh = (tcj_u8)(h_t * 10u + h_u);

    if (hh > 23u || mm > 59u || ss > 59u || ff > 29u) {
        dec->sync_rejects++;
        dec->consec_valid  = 0u;
        dec->has_prev_sync = 0u;
        return;
    }

    tcj_u32 exact_80 = (dec->has_prev_sync != 0u && dec->bits_since_sync == 80u &&
                        edge_q8 > dec->last_sync_q8) ? 1u : 0u;
    tcj_u64 avg_frame_q8;
    if (exact_80) {
        tcj_u64 span_q8 = edge_q8 - dec->last_sync_q8;
        if (dec->span_cnt < 16u) {
            dec->span_sum_q8 += span_q8;
            dec->span_cnt++;
        } else {
            dec->span_sum_q8 = dec->span_sum_q8 - (dec->span_sum_q8 / 16ULL) + span_q8;
        }
        avg_frame_q8 = dec->span_sum_q8 / (tcj_u64)dec->span_cnt;
    } else {
        dec->span_sum_q8 = 0ULL;
        dec->span_cnt    = 0u;
        avg_frame_q8     = (tcj_u64)dec->bit_period_q8 * 80ULL;
    }

    tcj_u8 fps_code = TCJ_FPS_23976;
    if (!tcj_ltc_classify_fps(avg_frame_q8, df, ff, &fps_code)) {
        dec->sync_rejects++;
        dec->consec_valid    = 0u;
        dec->has_prev_sync   = 1u;
        dec->last_sync_q8    = edge_q8;
        dec->bits_since_sync = 0u;
        return;
    }

    struct tcj_timecode cur;
    cur.hh         = hh;
    cur.mm         = mm;
    cur.ss         = ss;
    cur.ff         = ff;
    cur.fps_code   = fps_code;
    cur.drop_frame = (fps_code == TCJ_FPS_2997_DF) ? 1u : 0u;
    cur.valid      = 1u;
    cur.pad        = 0u;

    if (!tcj_tc_is_valid(&cur)) {
        dec->sync_rejects++;
        dec->consec_valid    = 0u;
        dec->has_prev_sync   = 1u;
        dec->last_sync_q8    = edge_q8;
        dec->bits_since_sync = 0u;
        return;
    }

    dec->frames_decoded++;
    dec->last_tc = cur;

    if (exact_80 && dec->consec_valid > 0u && dec->prev_tc.valid != 0u) {
        struct tcj_timecode exp_next = dec->prev_tc;
        /* Allow 23.976/24 or 29.97/30 rate refinement once exact 80-bit spans accumulate */
        if (tcj_fps_nominal(exp_next.fps_code) == tcj_fps_nominal(cur.fps_code) &&
            exp_next.drop_frame == cur.drop_frame) {
            exp_next.fps_code = cur.fps_code;
            tcj_tc_increment(&exp_next);
            if (tcj_tc_equal_hmsf(&exp_next, &cur)) {
                dec->consec_valid++;
            } else {
                dec->sync_rejects++;
                dec->consec_valid = 1u;
                dec->span_sum_q8  = 0ULL;
                dec->span_cnt     = 0u;
            }
        } else {
            dec->sync_rejects++;
            dec->consec_valid = 1u;
            dec->span_sum_q8  = 0ULL;
            dec->span_cnt     = 0u;
        }
    } else {
        dec->consec_valid = 1u;
    }

    dec->prev_tc         = cur;
    dec->has_prev_sync   = 1u;
    dec->last_sync_q8    = edge_q8;
    dec->bits_since_sync = 0u;

    if (dec->consec_valid >= TCJ_LTC_LOCK_FRAMES) {
        dec->locked            = 1u;
        dec->locked_tc         = cur;
        dec->locked_sample_idx = dec->sample_idx;
    }
}

/* Feed mono 16-bit PCM samples at 48 kHz (stride = 1 for mono, 2 for L/R stereo).
 * Returns 1 if a newly locked frame was confirmed during this call, else 0. */
static inline tcj_u32 tcj_ltc_dec_process_s16(struct tcj_ltc_dec *dec,
                                              const tcj_i16 *pcm,
                                              tcj_u32 n_frames,
                                              tcj_u32 stride,
                                              tcj_u32 ch_off) {
    if (!dec || !pcm || n_frames == 0u || stride == 0u) return 0u;
    tcj_u32 prev_frames = dec->frames_decoded;
    tcj_u32 newly_locked = 0u;
    tcj_u32 peak = 0u;

    for (tcj_u32 i = 0u; i < n_frames; i++) {
        tcj_i32 raw = (tcj_i32)pcm[i * stride + ch_off];

        /* 1st-order pure-integer DC blocker */
        dec->dc_q8 += (((raw << 8) - dec->dc_q8) >> 7);
        tcj_i32 x = raw - (dec->dc_q8 >> 8);
        tcj_u32 ax = (x < 0) ? (tcj_u32)(-x) : (tcj_u32)x;
        if (ax > peak) peak = ax;

        /* Envelope peak tracker (fast attack, gentle release) */
        tcj_i32 ax_q8 = (tcj_i32)(ax << 8);
        if (ax_q8 > dec->env_q8) {
            dec->env_q8 += ((ax_q8 - dec->env_q8) >> 3);
        } else {
            dec->env_q8 -= (dec->env_q8 >> 9);
        }

        tcj_i32 thresh = dec->env_q8 >> 11; /* 1/8 of envelope peak */
        if (thresh < TCJ_LTC_MIN_THRESH) thresh = TCJ_LTC_MIN_THRESH;

        /* Sub-sample Q8 linear zero-crossing tracker */
        if (dec->sample_idx > 0ULL) {
            tcj_i32 px = dec->prev_x;
            if ((px < 0 && x >= 0) || (px > 0 && x <= 0)) {
                tcj_u32 denom = (tcj_u32)((x > px) ? (x - px) : (px - x));
                tcj_u32 apx   = (px < 0) ? (tcj_u32)(-px) : (tcj_u32)px;
                tcj_u32 frac  = (denom > 0u) ? ((apx * 256u + (denom >> 1u)) / denom) : 0u;
                if (frac > 255u) frac = 255u;
                dec->cand_zero_q8  = ((dec->sample_idx - 1ULL) << 8u) + (tcj_u64)frac;
                dec->has_cand_zero = 1u;
            }
        }

        tcj_u32 edge = 0u;
        if (dec->sign > 0 && x <= -thresh) {
            dec->sign = -1;
            edge = 1u;
        } else if (dec->sign < 0 && x >= thresh) {
            dec->sign = 1;
            edge = 1u;
        }

        if (edge) {
            tcj_u64 now_q8 = dec->sample_idx << 8u;
            tcj_u64 edge_q8 = now_q8;
            if (dec->has_cand_zero != 0u && now_q8 >= dec->cand_zero_q8 &&
                (now_q8 - dec->cand_zero_q8) <= (10ULL << 8u)) {
                edge_q8 = dec->cand_zero_q8;
            }
            dec->has_cand_zero = 0u;

            if (dec->has_edge != 0u && edge_q8 > dec->last_edge_q8) {
                tcj_u64 dt64 = edge_q8 - dec->last_edge_q8;
                tcj_u32 bp   = dec->bit_period_q8;
                tcj_u32 min_half = bp >> 2u;              /* 0.25 * T_bit */
                tcj_u32 split    = (bp * 3u) >> 2u;       /* 0.75 * T_bit */
                tcj_u32 max_full = (bp * 3u) >> 1u;       /* 1.50 * T_bit */

                if (dt64 < (tcj_u64)min_half || dt64 > (tcj_u64)max_full) {
                    /* Glitch or dropout: reset half-bit phase & frame continuity cleanly */
                    dec->half_pending    = 0u;
                    dec->consec_valid    = 0u;
                    dec->has_prev_sync   = 0u;
                    dec->bits_since_sync = 0u;
                } else {
                    tcj_u32 dt = (tcj_u32)dt64;
                    if (dt < split) {
                        /* Half-bit interval */
                        if (dec->half_pending == 0u) {
                            dec->half_pending     = 1u;
                            dec->first_half_dt_q8 = dt;
                        } else {
                            tcj_u32 full_dt = dec->first_half_dt_q8 + dt;
                            dec->half_pending = 0u;
                            if (full_dt >= TCJ_LTC_MIN_BIT_Q8 && full_dt <= TCJ_LTC_MAX_BIT_Q8) {
                                tcj_i32 err = (tcj_i32)full_dt - (tcj_i32)dec->bit_period_q8;
                                dec->bit_period_q8 = (tcj_u32)((tcj_i32)dec->bit_period_q8 + (err >> 3));
                                if (dec->bit_period_q8 < TCJ_LTC_MIN_BIT_Q8) dec->bit_period_q8 = TCJ_LTC_MIN_BIT_Q8;
                                if (dec->bit_period_q8 > TCJ_LTC_MAX_BIT_Q8) dec->bit_period_q8 = TCJ_LTC_MAX_BIT_Q8;
                            }
                            tcj_ltc_on_bit(dec, 1u, edge_q8);
                        }
                    } else {
                        /* Full-bit interval ('0' bit — also re-aligns any orphan half-bit) */
                        dec->half_pending = 0u;
                        if (dt >= TCJ_LTC_MIN_BIT_Q8 && dt <= TCJ_LTC_MAX_BIT_Q8) {
                            tcj_i32 err = (tcj_i32)dt - (tcj_i32)dec->bit_period_q8;
                            dec->bit_period_q8 = (tcj_u32)((tcj_i32)dec->bit_period_q8 + (err >> 3));
                            if (dec->bit_period_q8 < TCJ_LTC_MIN_BIT_Q8) dec->bit_period_q8 = TCJ_LTC_MIN_BIT_Q8;
                            if (dec->bit_period_q8 > TCJ_LTC_MAX_BIT_Q8) dec->bit_period_q8 = TCJ_LTC_MAX_BIT_Q8;
                        }
                        tcj_ltc_on_bit(dec, 0u, edge_q8);
                    }
                    if (dec->locked != 0u && dec->frames_decoded != prev_frames) {
                        prev_frames  = dec->frames_decoded;
                        newly_locked = 1u;
                    }
                }
            }
            dec->last_edge_q8 = edge_q8;
            dec->has_edge     = 1u;
        }

        dec->prev_x = x;
        dec->sample_idx++;
    }

    dec->block_peak_abs = (peak > 32767u) ? 32767u : (tcj_u16)peak;
    return newly_locked;
}

/* Convert linear peak amplitude (0..32767) into 0..100 visual meter bar percentage (pure integer). */
static inline tcj_u32 tcj_peak_to_pct(tcj_u32 peak_abs) {
    if (peak_abs < 32u) return 0u;
    if (peak_abs >= 32000u) return 100u;
    tcj_u32 msb = 31u - (tcj_u32)__builtin_clz(peak_abs); /* 5..14 */
    tcj_u32 frac = (peak_abs - (1u << msb)) * 10u / (1u << msb);
    tcj_u32 pct = (msb - 5u) * 10u + frac;
    return (pct > 100u) ? 100u : pct;
}

/* =========================================================================
 * 4. Compact 32-Byte LAN UDP Timecode Beacon (`TCJ1`) Codec & Security Gates
 * ========================================================================= */

static inline tcj_u32 tcj_crc32(const tcj_u8 *data, tcj_u32 len) {
    tcj_u32 crc = 0xFFFFFFFFu;
    for (tcj_u32 i = 0u; i < len; i++) {
        crc ^= (tcj_u32)data[i];
        for (tcj_u32 b = 0u; b < 8u; b++) {
            tcj_u32 mask = (tcj_u32)(-(tcj_i32)(crc & 1u));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static inline tcj_u16 tcj_rd_be16(const tcj_u8 *p) {
    return (tcj_u16)(((tcj_u16)p[0] << 8u) | (tcj_u16)p[1]);
}

static inline tcj_u32 tcj_rd_be32(const tcj_u8 *p) {
    return (((tcj_u32)p[0] << 24u) | ((tcj_u32)p[1] << 16u) |
            ((tcj_u32)p[2] <<  8u) |  (tcj_u32)p[3]);
}

static inline void tcj_wr_be16(tcj_u8 *p, tcj_u16 v) {
    p[0] = (tcj_u8)((v >> 8u) & 0xFFu);
    p[1] = (tcj_u8)(v & 0xFFu);
}

static inline void tcj_wr_be32(tcj_u8 *p, tcj_u32 v) {
    p[0] = (tcj_u8)((v >> 24u) & 0xFFu);
    p[1] = (tcj_u8)((v >> 16u) & 0xFFu);
    p[2] = (tcj_u8)((v >>  8u) & 0xFFu);
    p[3] = (tcj_u8)(v & 0xFFu);
}

/* Strict LAN-only IPv4 source filter (ip_be32 = sockaddr_in.sin_addr in network byte order):
 * Allows ONLY RFC1918 (10/8, 172.16/12, 192.168/16), RFC3927 link-local (169.254/16),
 * and loopback (127/8). Rejects all public/routable, multicast, and 0.0.0.0 addresses! */
static inline tcj_u32 tcj_is_lan_ipv4_be32(tcj_u32 ip_be32) {
    tcj_u32 o0 = (ip_be32 >>  0u) & 0xFFu;
    tcj_u32 o1 = (ip_be32 >>  8u) & 0xFFu;
    if (o0 == 10u) return 1u;                              /* 10.0.0.0/8 */
    if (o0 == 172u && o1 >= 16u && o1 <= 31u) return 1u;   /* 172.16.0.0/12 */
    if (o0 == 192u && o1 == 168u) return 1u;               /* 192.168.0.0/16 */
    if (o0 == 169u && o1 == 254u) return 1u;               /* 169.254.0.0/16 */
    if (o0 == 127u) return 1u;                             /* 127.0.0.0/8 loopback */
    return 0u;
}

/* LAN destination check for Leader TX (RFC1918/link-local/loopback OR 255.255.255.255). */
static inline tcj_u32 tcj_is_lan_dest_ipv4_be32(tcj_u32 ip_be32) {
    if (ip_be32 == 0xFFFFFFFFu) return 1u;
    return tcj_is_lan_ipv4_be32(ip_be32);
}

/* Keyed ARX 32-bit session PIN tag over hdr[0..27] (byte-for-byte identical to tc_beacon_sender.py) */
static inline tcj_u32 tcj_rotl32(tcj_u32 x, tcj_u32 r) {
    return (x << r) | (x >> (32u - r));
}

static inline void tcj_arx_mix(tcj_u32 s[4]) {
    s[0] += s[1]; s[3] = tcj_rotl32(s[3] ^ s[0], 16u);
    s[2] += s[3]; s[1] = tcj_rotl32(s[1] ^ s[2], 12u);
    s[0] += s[1]; s[3] = tcj_rotl32(s[3] ^ s[0],  8u);
    s[2] += s[3]; s[1] = tcj_rotl32(s[1] ^ s[2],  7u);
}

static inline tcj_u32 tcj_compute_pin_tag(tcj_u32 pin, const tcj_u8 hdr28[28]) {
    if (!hdr28) return 0u;
    tcj_u32 s[4];
    s[0] = 0x54434A31u ^ pin;
    s[1] = 0x9E3779B9u + (pin * 0x85EBCA6Bu);
    s[2] = 0x243F6A88u ^ tcj_rotl32(pin, 13u);
    s[3] = 0xB7E15162u + (pin ^ 0xC2B2AE35u);
    for (tcj_u32 off = 0u; off < 28u; off += 4u) {
        tcj_u32 w = tcj_rd_be32(hdr28 + off);
        s[0] ^= w;
        tcj_arx_mix(s);
        tcj_arx_mix(s);
    }
    s[2] ^= (0xA5A55A5Au ^ pin);
    for (tcj_u32 r = 0u; r < 4u; r++) {
        tcj_arx_mix(s);
    }
    return s[0] ^ s[1] ^ s[2] ^ s[3];
}

static inline tcj_u32 tcj_pack_hdr28(tcj_u8 out28[28], const struct tcj_beacon_pkt *in, tcj_u8 cmd) {
    if (!out28 || !in || !tcj_tc_is_valid(&in->tc)) return TCJ_PKT_ERR_TC_RANGE;
    if (in->latency_comp_ms > TCJ_PKT_MAX_LATENCY_MS || in->subframe_us >= 1000000u) {
        return TCJ_PKT_ERR_LATENCY;
    }
    tcj_wr_be32(out28 +  0u, TCJ_PKT_MAGIC);
    out28[4]  = TCJ_PKT_VERSION;
    out28[5]  = (tcj_u8)((in->flags & (tcj_u8)(~TCJ_PKT_F_DROP_FRAME)) |
                         (in->tc.drop_frame ? TCJ_PKT_F_DROP_FRAME : 0u));
    out28[6]  = in->tc.fps_code;
    out28[7]  = cmd;
    tcj_wr_be32(out28 +  8u, in->seq);
    out28[12] = in->tc.hh;
    out28[13] = in->tc.mm;
    out28[14] = in->tc.ss;
    out28[15] = in->tc.ff;
    tcj_wr_be32(out28 + 16u, in->subframe_us);
    tcj_wr_be16(out28 + 20u, in->latency_comp_ms);
    tcj_wr_be16(out28 + 22u, in->sender_id);
    tcj_wr_be32(out28 + 24u, in->tx_epoch_s);
    return TCJ_PKT_OK;
}

static inline tcj_u32 tcj_pkt_encode(tcj_u8 out[TCJ_PKT_BYTES], const struct tcj_beacon_pkt *in) {
    tcj_u32 rc = tcj_pack_hdr28(out, in, TCJ_CMD_TC_BEACON);
    if (rc != TCJ_PKT_OK) return rc;
    tcj_u32 crc = tcj_crc32(out, 28u);
    tcj_wr_be32(out + 28u, crc);
    return TCJ_PKT_OK;
}

/* Wave 54: Encode 36-byte authenticated Multi-Cam Sync REC command (cmd=1 START, cmd=2 STOP). */
static inline tcj_u32 tcj_sync_pkt_encode(tcj_u8 out[TCJ_SYNC_PKT_BYTES],
                                          const struct tcj_beacon_pkt *in,
                                          tcj_u32 pin) {
    if (!out || !in) return TCJ_PKT_ERR_LEN;
    if (pin < TCJ_SYNC_PIN_MIN || pin > TCJ_SYNC_PIN_MAX) return TCJ_PKT_ERR_AUTH;
    tcj_u8 cmd = in->cmd;
    if (cmd != TCJ_CMD_SYNC_REC_START && cmd != TCJ_CMD_SYNC_REC_STOP) return TCJ_PKT_ERR_CMD;
    if (in->seq == 0u) return TCJ_PKT_ERR_REPLAY;
    tcj_u32 rc = tcj_pack_hdr28(out, in, cmd);
    if (rc != TCJ_PKT_OK) return rc;
    tcj_u32 tag = tcj_compute_pin_tag(pin, out);
    tcj_wr_be32(out + 28u, tag);
    tcj_u32 crc = tcj_crc32(out, 32u);
    tcj_wr_be32(out + 32u, crc);
    return TCJ_PKT_OK;
}

/* Extended decoder supporting both legacy 32-byte TC beacons (cmd=0) AND
 * 36-byte authenticated Multi-Cam Sync REC packets (cmd=1|2).
 * Security: authenticates PIN tag BEFORE checking/updating replay state so
 * unauthenticated spoofed packets can NEVER poison anti-replay seq tracking! */
static inline tcj_u32 tcj_pkt_decode_ex(const tcj_u8 *in, tcj_u32 len,
                                        struct tcj_beacon_pkt *out,
                                        struct tcj_replay_state *replay,
                                        tcj_u32 expected_pin) {
    if (!in || !out) return TCJ_PKT_ERR_LEN;
    tcj_u32 is_sync = 0u;
    if (len == TCJ_PKT_BYTES) {
        is_sync = 0u;
    } else if (len == TCJ_SYNC_PKT_BYTES) {
        is_sync = 1u;
    } else {
        return TCJ_PKT_ERR_LEN;
    }

    if (tcj_rd_be32(in + 0u) != TCJ_PKT_MAGIC) return TCJ_PKT_ERR_MAGIC;
    if (in[4] != TCJ_PKT_VERSION) return TCJ_PKT_ERR_VERSION;

    tcj_u32 crc_off = is_sync ? 32u : 28u;
    tcj_u32 got_crc = tcj_rd_be32(in + crc_off);
    tcj_u32 exp_crc = tcj_crc32(in, crc_off);
    if (got_crc != exp_crc) return TCJ_PKT_ERR_CRC;

    tcj_u8 flags    = in[5];
    tcj_u8 fps_code = in[6];
    tcj_u8 cmd      = in[7];
    if (fps_code >= TCJ_FPS_COUNT) return TCJ_PKT_ERR_FPS;
    if (!is_sync) {
        if (cmd != TCJ_CMD_TC_BEACON) return TCJ_PKT_ERR_CMD;
    } else {
        if (cmd != TCJ_CMD_SYNC_REC_START && cmd != TCJ_CMD_SYNC_REC_STOP) {
            return TCJ_PKT_ERR_CMD;
        }
    }

    struct tcj_timecode tc;
    tc.hh         = in[12];
    tc.mm         = in[13];
    tc.ss         = in[14];
    tc.ff         = in[15];
    tc.fps_code   = fps_code;
    tc.drop_frame = ((flags & TCJ_PKT_F_DROP_FRAME) != 0u || fps_code == TCJ_FPS_2997_DF) ? 1u : 0u;
    tc.valid      = 1u;
    tc.pad        = 0u;
    if (!tcj_tc_is_valid(&tc)) return TCJ_PKT_ERR_TC_RANGE;

    tcj_u32 sub_us = tcj_rd_be32(in + 16u);
    tcj_u16 lat_ms = tcj_rd_be16(in + 20u);
    if (sub_us >= 1000000u || lat_ms > TCJ_PKT_MAX_LATENCY_MS) return TCJ_PKT_ERR_LATENCY;

    tcj_u32 pin_tag = 0u;
    if (is_sync) {
        if (expected_pin < TCJ_SYNC_PIN_MIN || expected_pin > TCJ_SYNC_PIN_MAX) {
            return TCJ_PKT_ERR_AUTH;
        }
        pin_tag = tcj_rd_be32(in + 28u);
        tcj_u32 exp_tag = tcj_compute_pin_tag(expected_pin, in);
        if ((pin_tag ^ exp_tag) != 0u) return TCJ_PKT_ERR_AUTH;
    }

    tcj_u32 seq       = tcj_rd_be32(in + 8u);
    tcj_u16 sender_id = tcj_rd_be16(in + 22u);
    if (is_sync && seq == 0u) return TCJ_PKT_ERR_REPLAY;
    if (replay && replay->has_last != 0u && replay->last_sender_id == sender_id) {
        tcj_i32 diff = (tcj_i32)(seq - replay->last_seq);
        if (diff <= 0) return TCJ_PKT_ERR_REPLAY;
    }

    out->version         = in[4];
    out->flags           = flags;
    out->fps_code        = fps_code;
    out->reserved        = cmd;
    out->seq             = seq;
    out->tc              = tc;
    out->subframe_us     = sub_us;
    out->latency_comp_ms = lat_ms;
    out->sender_id       = sender_id;
    out->tx_epoch_s      = tcj_rd_be32(in + 24u);
    out->cmd             = cmd;
    out->pad_cmd[0]      = 0u;
    out->pad_cmd[1]      = 0u;
    out->pad_cmd[2]      = 0u;
    out->pin_tag         = pin_tag;

    if (replay) {
        replay->has_last       = 1u;
        replay->last_seq       = seq;
        replay->last_sender_id = sender_id;
    }
    return TCJ_PKT_OK;
}

static inline tcj_u32 tcj_pkt_decode(const tcj_u8 *in, tcj_u32 len,
                                     struct tcj_beacon_pkt *out,
                                     struct tcj_replay_state *replay) {
    if (len != TCJ_PKT_BYTES) return TCJ_PKT_ERR_LEN;
    return tcj_pkt_decode_ex(in, len, out, replay, 0u);
}

/* Pure-integer one-way latency & subframe compensation:
 * advances tc by round((subframe_us + latency_comp_ms * 1000) * fps / 1e6) frames. */
static inline tcj_u32 tcj_pkt_apply_latency_comp(struct tcj_timecode *tc,
                                                 tcj_u32 subframe_us,
                                                 tcj_u16 latency_comp_ms) {
    if (!tc || !tcj_tc_is_valid(tc)) return 0u;
    tcj_u64 total_us = (tcj_u64)subframe_us + (tcj_u64)latency_comp_ms * 1000ULL;
    tcj_u32 fn = 24000u, fd = 1001u;
    tcj_fps_rational(tc->fps_code, &fn, &fd);
    tcj_u64 denom = 1000000ULL * (tcj_u64)fd;
    tcj_u32 adv = (tcj_u32)((total_us * (tcj_u64)fn + (denom >> 1u)) / denom);
    if (adv > 0u) tcj_tc_add_frames(tc, adv);
    return adv;
}

/* =========================================================================
 * 5. Pure Freestanding String / Timecode / NATV Formatting Helpers
 *    (0 internal pointer tables -> 0 R_AARCH64_ABS64 / Section 1B relocs!)
 * ========================================================================= */

static inline tcj_u32 tcj_app_ch(char *dst, tcj_u32 pos, tcj_u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos]   = '\0';
    }
    return pos;
}

static inline tcj_u32 tcj_app_str(char *dst, tcj_u32 pos, tcj_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline tcj_u32 tcj_app_u2(char *dst, tcj_u32 pos, tcj_u32 cap, tcj_u32 v) {
    v %= 100u;
    pos = tcj_app_ch(dst, pos, cap, (char)('0' + (v / 10u)));
    pos = tcj_app_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

static inline tcj_u32 tcj_app_u32(char *dst, tcj_u32 pos, tcj_u32 cap, tcj_u32 v) {
    char tmp[12];
    tcj_u32 n = 0u;
    if (v == 0u) return tcj_app_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = tcj_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline tcj_u32 tcj_app_i32(char *dst, tcj_u32 pos, tcj_u32 cap, tcj_i32 v) {
    if (v < 0) {
        pos = tcj_app_ch(dst, pos, cap, '-');
        tcj_u32 mag = (tcj_u32)(-(v + 1)) + 1u;
        return tcj_app_u32(dst, pos, cap, mag);
    }
    if (v > 0) pos = tcj_app_ch(dst, pos, cap, '+');
    return tcj_app_u32(dst, pos, cap, (tcj_u32)v);
}

static inline tcj_u32 tcj_fmt_tc(char *dst, tcj_u32 pos, tcj_u32 cap,
                                 const struct tcj_timecode *tc) {
    if (!tc) return tcj_app_str(dst, pos, cap, "--:--:--:--");
    char sep = (tc->drop_frame != 0u) ? ';' : ':';
    pos = tcj_app_u2(dst, pos, cap, tc->hh);
    pos = tcj_app_ch(dst, pos, cap, ':');
    pos = tcj_app_u2(dst, pos, cap, tc->mm);
    pos = tcj_app_ch(dst, pos, cap, ':');
    pos = tcj_app_u2(dst, pos, cap, tc->ss);
    pos = tcj_app_ch(dst, pos, cap, sep);
    pos = tcj_app_u2(dst, pos, cap, tc->ff);
    return pos;
}

static inline tcj_u32 tcj_app_fps_label(char *dst, tcj_u32 pos, tcj_u32 cap, tcj_u8 fps_code) {
    static const char k_fps_tbl[TCJ_FPS_COUNT][10] = {
        "23.976",
        "24P",
        "25P",
        "29.97NDF",
        "29.97DF",
        "30P",
    };
    tcj_u32 idx = (fps_code < TCJ_FPS_COUNT) ? (tcj_u32)fps_code : 0u;
    return tcj_app_str(dst, pos, cap, k_fps_tbl[idx]);
}

/* Decode Sony's live appFw RAM SMPTE TC words (0x07EEC278 + neighbors) with strict validation. */
static inline void tcj_decode_sony_live_tc(tcj_u32 w0, tcj_u32 w1, tcj_u32 w2, tcj_u32 w3,
                                           tcj_u8 fps_code, struct tcj_timecode *out) {
    if (!out) return;
    out->hh = 0u; out->mm = 0u; out->ss = 0u; out->ff = 0u;
    out->fps_code = (fps_code < TCJ_FPS_COUNT) ? fps_code : TCJ_FPS_23976;
    out->drop_frame = tcj_fps_is_df(out->fps_code);
    out->valid = 0u; out->pad = 0u;

    tcj_u32 max_f = tcj_fps_nominal(out->fps_code);
    if (w0 <= 23u && w1 <= 59u && w2 <= 59u && w3 < max_f && (w0 | w1 | w2 | w3) != 0u) {
        out->hh = (tcj_u8)w0; out->mm = (tcj_u8)w1; out->ss = (tcj_u8)w2; out->ff = (tcj_u8)w3;
        out->valid = 1u;
        return;
    }
    if (w0 != 0u) {
        tcj_u32 b0 = (w0 >>  0u) & 0xFFu;
        tcj_u32 b1 = (w0 >>  8u) & 0xFFu;
        tcj_u32 b2 = (w0 >> 16u) & 0xFFu;
        tcj_u32 b3 = (w0 >> 24u) & 0xFFu;
        tcj_u32 n0h = b3 >> 4u, n0l = b3 & 0xFu;
        tcj_u32 n1h = b2 >> 4u, n1l = b2 & 0xFu;
        tcj_u32 n2h = b1 >> 4u, n2l = b1 & 0xFu;
        tcj_u32 n3h = b0 >> 4u, n3l = b0 & 0xFu;
        if (n0h <= 2u && n0l <= 9u && n1h <= 5u && n1l <= 9u &&
            n2h <= 5u && n2l <= 9u && n3h <= 5u && n3l <= 9u && b3 <= 0x23u) {
            tcj_u32 chh = n0h * 10u + n0l;
            tcj_u32 cmm = n1h * 10u + n1l;
            tcj_u32 css = n2h * 10u + n2l;
            tcj_u32 cff = n3h * 10u + n3l;
            if (chh <= 23u && cmm <= 59u && css <= 59u && cff < max_f) {
                out->hh = (tcj_u8)chh; out->mm = (tcj_u8)cmm;
                out->ss = (tcj_u8)css; out->ff = (tcj_u8)cff;
                out->valid = 1u;
                return;
            }
        }
        if (b0 <= 23u && b1 <= 59u && b2 <= 59u && b3 < max_f) {
            out->hh = (tcj_u8)b0; out->mm = (tcj_u8)b1;
            out->ss = (tcj_u8)b2; out->ff = (tcj_u8)b3;
            out->valid = 1u;
        }
    }
}

#endif /* WAVE43_TC_JAMSYNC_CORE_H */
