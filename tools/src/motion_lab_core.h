/*
 * motion_lab_core.h — Wave 28 Computational Photography & Time-Motion Engine (`motion_lab_c2_v1`)
 *                     In-Camera Zero-ND Smooth Reflection ARM64 NEON Long-Exposure Stacker +
 *                     Holy-Grail Day-to-Night Exposure-Ramping Timelapse + Focus-Bracketed Hypertimelapse
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Strictly 100% volatile RAM-only, 0 NVRAM, 0 floating-point, 0 libc heap (anonymous mmap scratch
 * unmapped on finish!), 0 ADRP, 0 ARMv8.1 LSE, 0 B RX cave, exclusive donor didx=0x044b!
 */
#ifndef MOTION_LAB_CORE_H
#define MOTION_LAB_CORE_H

typedef unsigned char      u8;
typedef signed char        i8;
typedef unsigned short     u16;
typedef signed short       i16;
typedef unsigned int       u32;
typedef signed int         i32;
typedef unsigned long long u64;
typedef signed long long   i64;

/* 7 Native Menu Modes on exclusive Ver. 2.01 donor leaf 0x05AF3EA8 (didx=0x044b, grp=1086, rows 3377..3383) */
enum ml_mode {
    ML_MODE_OFF_RESTORE  = 0u, /* Row 0 (3377): Abort active session & restore saved stock shutter/AF/EV/ISO/Bulb */
    ML_MODE_SMOOTH_8F    = 1u, /* Row 1 (3378): Zero-ND Smooth Reflection 8-frame  (3-stop ND equiv, NEON >>3)    */
    ML_MODE_SMOOTH_16F   = 2u, /* Row 2 (3379): Zero-ND Smooth Reflection 16-frame (4-stop ND equiv, NEON >>4)    */
    ML_MODE_SMOOTH_32F   = 3u, /* Row 3 (3380): Zero-ND Smooth Reflection 32-frame (5-stop ND equiv, NEON >>5)    */
    ML_MODE_HG_SUNSET    = 4u, /* Row 4 (3381): Holy-Grail Sunset Day-to-Night 1/3-EV Ramp + Auto-Bulb >30s       */
    ML_MODE_HG_SUNRISE   = 5u, /* Row 5 (3382): Holy-Grail Sunrise Night-to-Day 1/3-EV Ramp + Auto-Bulb exit      */
    ML_MODE_FOCUS_HYPERTL= 6u, /* Row 6 (3383): Focus-Bracketed Hypertimelapse (interval + smooth focus sweep)    */
    ML_MODE_COUNT        = 7u
};

/* Error & status codes */
enum ml_err {
    ML_OK                  = 0u,
    ML_ERR_BAD_ARG         = 1u,
    ML_ERR_NO_SOI          = 2u,
    ML_ERR_UNSUP_SOF       = 3u,
    ML_ERR_BAD_DQT         = 4u,
    ML_ERR_BAD_DHT         = 5u,
    ML_ERR_TRUNCATED       = 6u,
    ML_ERR_DECODE_SCAN     = 7u,
    ML_ERR_OUT_OVERFLOW    = 8u,
    ML_ERR_DIM_MISMATCH    = 9u,
    ML_ERR_MMAP_FAIL       = 10u,
    ML_ERR_IO_FAIL         = 11u,
    ML_ERR_NO_FRAMES       = 12u,
    ML_ERR_THERMAL_ABORT   = 13u,
    ML_ERR_LENS_CHANGED    = 14u,
    ML_ERR_CANCELLED       = 15u
};

/* NEON JPEG stacker limits: supports up to 33 MP (7008x4672) strip-by-strip OR full-frame mmap scratch */
#define ML_MAX_WIDTH        7040u
#define ML_MAX_HEIGHT       4704u
#define ML_MAX_FRAMES       32u
#define ML_OUT_DIR_NAME     "102MOTN"

/* Thermal guard thresholds (deg C from verified APPFW_TEMP_OFF 0x07E82E90) */
#define ML_TEMP_THROTTLE_C  45
#define ML_TEMP_ABORT_C     55

/* Holy-Grail exposure-ramping constants (all fixed-point millistops: 1000 = 1.0 EV, 333 = 1/3 EV) */
#define ML_HG_TARGET_LUMA_Q8   (118u << 8) /* Target 18% middle-gray Y (~118/255 sRGB) */
#define ML_HG_DEADBAND_MEV     220         /* +-0.22 EV hysteresis deadband (zero hunting!) */
#define ML_HG_STEP_MEV         333         /* 1/3 EV discrete camera step */
#define ML_HG_REV_COOLDOWN     3u          /* Min frames before allowing direction reversal */
#define ML_HG_MAX_BULB_SEC     120u        /* Max auto-Bulb shutter duration */
#define ML_HG_ISO_MIN_IDX      4u          /* ISO 100 (1/3-EV index) */
#define ML_HG_ISO_MAX_IDX      28u         /* ISO 25600 safe Astro/Holy-Grail ceiling */
#define ML_HG_EV_MIN_IDX       5u          /* -5.0 EV (index 20 = 0.0 EV) */
#define ML_HG_EV_MAX_IDX       35u         /* +5.0 EV */
#define ML_HG_SHUTTER_30S_IDX  54u         /* Index representing 30.0 s shutter boundary */
#define ML_HG_SHUTTER_MIN_IDX  0u          /* 1/8000 s */

/* =========================================================================
 * Freestanding Baseline JPEG Decoder & Encoder (pure integer, 0 float, 0 heap)
 * ========================================================================= */
struct ml_huff_dec {
    u8  present;
    u8  bits[17];
    u8  huffval[256];
    i32 maxcode[18];
    i32 valoffset[18];
    u16 look_sym[256]; /* 8-bit fast lookup: low 8 = sym, high 8 = len (0 if >8) */
};

struct ml_huff_enc {
    u16 code[256];
    u8  size[256];
};

struct ml_comp {
    u8 id, h_samp, v_samp, qt_id, dc_tbl, ac_tbl;
};

struct ml_jpeg_dec {
    const u8       *data;
    u32             len;
    u32             scan_off;
    u16             width;
    u16             height;
    u8              ncomp;     /* 1 or 3 */
    u8              h_max;     /* 1 or 2 */
    u8              v_max;     /* 1 or 2 */
    u16             mcu_w;
    u16             mcu_h;
    u32             mcus_x;
    u32             mcus_y;
    u16             restart_interval;
    struct ml_comp  comp[3];
    u8              qt_valid[4];
    u16             qt[4][64]; /* natural row-major 8x8 order */
    struct ml_huff_dec dc_huff[4];
    struct ml_huff_dec ac_huff[4];
    /* bitreader state */
    u32             byte_pos;
    u64             bit_buf;
    u32             bit_cnt;
    i32             dc_pred[3];
    u32             mcu_since_rst;
    u8              hit_marker;
};

struct ml_jpeg_enc {
    u8             *out;
    u32             cap;
    u32             pos;
    u64             bit_buf;
    u32             bit_cnt;
    i32             dc_pred[3];
    u8              overflow;
    u16             qt_enc[2][64];
    struct ml_huff_enc dc_enc[2];
    struct ml_huff_enc ac_enc[2];
};

/*
 * Caller-supplied scratch workspace (allocated via anonymous mmap, unmapped on finish!).
 * Holds decoded 4:4:4 Y/Cb/Cr u8 frame buffer + u16 accumulator planes for Smooth Reflection.
 */
struct ml_stack_ws {
    u32  width;
    u32  height;
    u32  plane_px;     /* width * height */
    u32  n_accum;      /* frames accumulated so far */
    u32  n_target;     /* 8, 16, or 32 */
    u16 *acc_y;        /* plane_px * sizeof(u16) */
    u16 *acc_cb;       /* plane_px * sizeof(u16) */
    u16 *acc_cr;       /* plane_px * sizeof(u16) */
    u8  *tmp_y;        /* plane_px * sizeof(u8) */
    u8  *tmp_cb;       /* plane_px * sizeof(u8) */
    u8  *tmp_cr;       /* plane_px * sizeof(u8) */
    struct ml_jpeg_dec dec;
    struct ml_jpeg_enc enc;
};

/* =========================================================================
 * Holy-Grail Exposure-Ramping State Machine (Zero-Flicker Hysteresis + Auto-Bulb >30s)
 * ========================================================================= */
enum ml_hg_action_kind {
    ML_HG_ACT_NONE        = 0u,
    ML_HG_ACT_EV_STEP     = 1u, /* PID 0x4048 Exposure Bias +/-1 (1/3 EV) */
    ML_HG_ACT_SHUTTER_STEP= 2u, /* PID 0x401C Shutter Drive 1 step (dir 0=brighter, 1=darker) */
    ML_HG_ACT_ISO_STEP    = 3u, /* PID 0x4029 ISO Speed Rate +/-1 (1/3 EV) */
    ML_HG_ACT_BULB_SET    = 4u, /* PID 0x4159 Bulb ON with duration bulb_sec (>30s!) */
    ML_HG_ACT_BULB_DISARM = 5u  /* PID 0x4159 Bulb OFF (return to <=30s shutter!) */
};

struct ml_hg_action {
    u32 kind;       /* enum ml_hg_action_kind */
    i32 delta_step; /* +1 = brighter (+1/3 EV), -1 = darker (-1/3 EV) */
    u32 new_ev_idx;
    u32 new_iso_idx;
    u32 bulb_sec;
    u32 interval_ms;
    u32 thermal_throttled;
    u32 thermal_abort;
};

struct ml_hg_sm {
    u32 active;
    u32 is_sunrise;        /* 0 = Sunset (day->night), 1 = Sunrise (night->day) */
    u32 frame_idx;
    u32 base_interval_ms;  /* Default 4000 ms (or bulb_sec*1000 + 2000 ms) */
    i32 filt_err_mev;      /* EMA-filtered exposure error in millistops (+ = too dark, need brighter) */
    i32 last_step_dir;     /* -1, 0, +1 */
    u32 cooldown_frames;   /* Hysteresis cooldown against sign-flip flicker */
    u32 ev_idx;            /* Current EV comp (0..40, 20=0.0EV) */
    u32 iso_idx;           /* Current ISO index (1..41) */
    u32 shutter_idx;       /* Tracked 1/3-EV shutter step (0..54, 54 = 30s boundary) */
    u32 bulb_active;       /* 1 if PID 0x4159 Bulb is armed (>30s) */
    u32 bulb_sec;          /* Current Bulb exposure seconds (32..120) */
    u32 exp_mode;          /* 0/1/2/3 (3=Manual uses Shutter->Bulb->ISO; A/P uses EV->Bulb) */
    u32 total_steps;       /* Total 1/3-EV steps applied */
    u32 bulb_handoffs;     /* Count of >30s Bulb transitions */
    u32 thermal_pauses;    /* Count of >=45C thermal throttles */
    i32 last_temp_c;
};

/* =========================================================================
 * Focus-Bracketed Hypertimelapse State Machine
 * ========================================================================= */
struct ml_htl_sm {
    u32 active;
    u32 frame_idx;
    u32 total_frames;      /* Default 24 frames */
    u32 interval_ms;       /* Default 2000 ms */
    u32 focus_dir;         /* 0 = Far, 1 = Near */
    u32 focus_step_units;  /* PID 0x4020 step per frame (default 4) */
    u32 stored_lens_id;    /* Guard against lens swap mid-sequence */
    u32 steps_issued;
};

/* Saved stock camera hardware state for guaranteed clean Abort & Restore Stock */
struct ml_saved_hw {
    u32 valid;
    u32 orig_shutter_type; /* Saved from APPFW_GETTER_SHUT_TYPE */
    u32 orig_focus_mode;   /* Saved from APPFW_GETTER_FOCUS_MODE */
    u32 orig_ev_idx;       /* Saved from APPFW_EXP_COMP_OFF */
    u32 orig_iso_idx;      /* Saved from APPFW_ISO_OFF */
    u32 bulb_armed;        /* 1 if PID 0x4159 needs disarm */
};

/* Live HUD Telemetry Snapshot (read lock-free by peer OffBitmap renderer) */
struct ml_hud_snap {
    u32 active;
    u32 mode;
    u32 done_frames;
    u32 total_frames;
    u32 bulb_sec;
    i32 temp_c;
    i32 ev_shift_mev;
    u32 thermal_warn;
    u32 last_err;
};

/* =========================================================================
 * Pure-Integer ARM64 NEON & Core API (motion_lab_neon.c)
 * ========================================================================= */
void ml_neon_accum_u8_to_u16(u16 *acc, const u8 *src, u32 n);
void ml_neon_finalize_pow2_u16_to_u8(u8 *dst, const u16 *acc, u32 n, u32 shift);
void ml_neon_finalize_div_u16_to_u8(u8 *dst, const u16 *acc, u32 n, u32 divisor);
void ml_neon_luma_stats_u8(const u8 *y, u32 n, u32 *sum_out, u8 *min_out, u8 *max_out);

u32  ml_jpeg_parse_header(struct ml_jpeg_dec *dec, const u8 *buf, u32 len);
u32  ml_jpeg_decode_444(struct ml_jpeg_dec *dec, u8 *out_y, u8 *out_cb, u8 *out_cr);
u32  ml_jpeg_encode_444(struct ml_jpeg_enc *enc,
                        const u8 *in_y, const u8 *in_cb, const u8 *in_cr,
                        u32 w, u32 h, u32 quality, u8 *out_buf, u32 out_cap, u32 *out_len);

u64  ml_stack_ws_bytes(u32 w, u32 h);
u32  ml_stack_ws_init(struct ml_stack_ws *ws, void *mem, u64 mem_bytes, u32 w, u32 h, u32 n_target);
u32  ml_stack_add_jpeg(struct ml_stack_ws *ws, const u8 *jpg_buf, u32 jpg_len);
u32  ml_stack_finish_jpeg(struct ml_stack_ws *ws, u32 quality, u8 *out_buf, u32 out_cap, u32 *out_len);

/* Holy-Grail & Hypertimelapse pure-integer state machines */
i32  ml_hwhist_eval_err_mev(const u16 hist128[128], u32 *mean_y_q8_out, u32 *clip_permille_out);
void ml_hg_init(struct ml_hg_sm *sm, u32 is_sunrise, u32 exp_mode,
                u32 init_ev_idx, u32 init_iso_idx, u32 shutter_num, u32 shutter_den);
void ml_hg_step(struct ml_hg_sm *sm, const u16 hist128[128], i32 temp_c, struct ml_hg_action *act);

void ml_htl_init(struct ml_htl_sm *sm, u32 total_frames, u32 interval_ms,
                 u32 focus_dir, u32 focus_step_units, u32 lens_id);
u32  ml_htl_should_step(struct ml_htl_sm *sm, u32 cur_lens_id, i32 temp_c, u32 *out_interval_ms);

/* Verified Ver. 2.01 ScreenManager LiveView + Focus Magnifier screen masks (0 NVRAM, lock-free!) */
#define ML_LCD_SID_MASK 0x00805A2Du /* sids {0,2,3,5,9,11,12,14,23} */
#define ML_EVF_SID_MASK 0x01002412u /* sids {1,4,10,13,24} */
#define ML_MAG_SID_MASK 0x001F8000u /* sids {15,16,17,18,19,20} */

static inline int ml_is_liveview_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (ML_LCD_SID_MASK | ML_EVF_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u) ? 1 : 0;
}

static inline int ml_is_shooting_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (ML_LCD_SID_MASK | ML_EVF_SID_MASK | ML_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u || sid == 0x343u) ? 1 : 0;
}

/* Thread-safe 100% lock-free ScreenManager z-order reader matching appFw 0x1e4bd4c / 0x1e77454 */
static inline u32 ml_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                            const volatile u64 *ctrl3,
                                            const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !ml_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !ml_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !ml_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

#endif
