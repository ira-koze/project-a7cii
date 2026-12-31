/*
 * motion_lab_core.h — Wave 28/42 Computational Photography, Time-Motion & Ultra-Fast E-Shutter Engine
 *                     (`motion_lab_c2_v1`):
 *                     In-Camera Zero-ND Smooth Reflection ARM64 NEON Long-Exposure Stacker +
 *                     1/12800 s IMX710 Silicon-Safe Electronic Shutter (14-bit & 12-bit) +
 *                     Holy-Grail Day-to-Night Exposure-Ramping Timelapse + Focus-Bracketed Hypertimelapse
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Strictly 100% volatile RAM-only, 0 NVRAM, 0 floating-point, 0 libc heap (anonymous mmap scratch
 * unmapped on finish!), 0 ADRP, 0 ARMv8.1 LSE, 0 B AP/CP RX cave, exclusive donor didx=0x044b!
 */
#ifndef MOTION_LAB_CORE_H
#define MOTION_LAB_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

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
    ML_MODE_OFF_RESTORE  = 0u, /* Row 0 (3377): Abort session, restore stock HW & stock 1/8000s E-Shutter CP RAM */
    ML_MODE_SMOOTH_8F    = 1u, /* Row 1 (3378): Zero-ND Smooth Reflection 8-frame  (3-stop ND equiv, NEON >>3)    */
    ML_MODE_SMOOTH_16F   = 2u, /* Row 2 (3379): Zero-ND Smooth Reflection 16-frame (4-stop ND equiv, NEON >>4)    */
    ML_MODE_ESHUT_12800  = 3u, /* Row 3 (3380): Ultra-Fast E-Shutter 1/12800s (0x1DAA, 77.01us >= 68.94us 14-bit) */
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
    ML_ERR_CANCELLED       = 15u,
    ML_ERR_REC_ACTIVE      = 16u,
    ML_ERR_NO_SENCORE      = 17u,
    ML_ERR_DMA_FAIL        = 18u,
    ML_ERR_CP_GUARD        = 19u,
    ML_ERR_CP_VERIFY       = 20u,
    ML_ERR_NO_SD           = 21u,
    ML_ERR_FD_LIMIT        = 22u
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

/* =========================================================================
 * Wave 42 Target B: IMX710 Silicon-Safe Ultra-Fast E-Shutter (1/12800 s)
 *   - 0 B CP code cave, 0 I-cache flush, 0 NVRAM, pure volatile CP RAM!
 *   - IMX710 14-bit Still (0x00a000, HMAX=1042) hardware floor = 68.944 us (1/14,504 s)
 *   - IMX710 12-bit Cont  (0x00a100, HMAX=488)  hardware floor = 34.306 us (1/29,150 s)
 *   - APEX Tv 0x1DAA (1/12800 s nominal) = 77.010 us -> +11.7% headroom in BOTH 14b & 12b!
 *   - Mechanical Shutter 1/4000 s (0x1C00 @ 0x01AA4BEA & 0x01AA4C02) is strictly READ-ONLY!
 * ========================================================================= */
#define ML_CP_ESHUT_BASE_VA         0x01AA4B4Au /* BKID 0x02a6000c +0x00: E-Shutter TvMax (0x1D00 -> 0x1DAA) */
#define ML_CP_ESHUT_TVMAX_VA        0x01AA4BE2u /* BKID 0x02a6000c +0x98: 0x008cbbbe(1) E-Shut Max (0x1D00 -> 0x1DAA) */
#define ML_CP_MECH_VAR_GUARD_VA     0x01AA4BEAu /* BKID 0x02a6000c +0xA0: READ-ONLY Mech Var Guard (0x1C00) */
#define ML_CP_ESHUT_VAR_VA          0x01AA4BECu /* BKID 0x02a6000c +0xA2: Var-Shutter E-Shut Max (0x1CF8 -> 0x1DA2) */
#define ML_CP_MECH_TVMAX_GUARD_VA   0x01AA4C02u /* BKID 0x02a6000c +0xB8: READ-ONLY Mech TvMax Guard (0x1C00) */
#define ML_CP_AE_FLOOR_GUARD_VA     0x01AA4DFEu /* BKID 0x02a60010 +0x14: READ-ONLY AE 30s Floor Guard (0x0800) */
#define ML_CP_ESHUT_AE_VA           0x01AA4E00u /* BKID 0x02a60010 +0x16: AE Exposure Ceiling (0x1D00 -> 0x1DAA) */

#define ML_TV_MECH_STOCK            0x1C00u     /* 1/4000 s nominal (244.14 us) — NEVER WRITTEN! */
#define ML_TV_ESHUT_STOCK           0x1D00u     /* 1/8000 s nominal (122.07 us) */
#define ML_TV_ESHUT_VAR_STOCK       0x1CF8u     /* 0x1D00 - 8 (stock anti-flicker var margin) */
#define ML_TV_ESHUT_12800           0x1DAAu     /* 1/12800 s nominal (77.01 us, universal 14-bit & 12-bit safe) */
#define ML_TV_ESHUT_VAR_12800       0x1DA2u     /* 0x1DAA - 8 (preserves exact stock -8 var margin) */
#define ML_TV_AE_FLOOR_STOCK        0x0800u     /* 30 s slow-end floor guard */

#define ML_IMX710_14B_FLOOR_NS      68944u      /* 68.944 us (14-bit Still mode 0x00a000) */
#define ML_IMX710_12B_FLOOR_NS      34306u      /* 34.306 us (12-bit Cont mode 0x00a100) */
#define ML_IMX710_12800_EXP_NS      77010u      /* 77.010 us (Tv = 0x1DAA, SAFE in 14b & 12b!) */
#define ML_IMX710_16000_EXP_NS      61035u      /* 61.035 us (Tv = 0x1E00, UNSAFE in 14b Single!) */
#define ML_IMX710_32000_EXP_NS      30518u      /* 30.518 us (Tv = 0x1F00, UNSAFE in ALL Still modes!) */

struct ml_eshut_snap {
    u16 s_base;      /* 0x01AA4B4A */
    u16 s_tvmax;     /* 0x01AA4BE2 */
    u16 s_mech_var;  /* 0x01AA4BEA (RO guard == 0x1C00) */
    u16 s_var;       /* 0x01AA4BEC */
    u16 s_mech_max;  /* 0x01AA4C02 (RO guard == 0x1C00) */
    u16 s_ae_floor;  /* 0x01AA4DFE (RO guard == 0x0800) */
    u16 s_ae_max;    /* 0x01AA4E00 */
};

/* Strict 4-slot CP write fence: permits ONLY the 4 volatile u16 E-Shutter ceiling addresses! */
static inline int ml_eshut_write_allowed(u32 cp_va, u32 len) {
    if (len != 2u) return 0;
    return (cp_va == ML_CP_ESHUT_BASE_VA  ||
            cp_va == ML_CP_ESHUT_TVMAX_VA ||
            cp_va == ML_CP_ESHUT_VAR_VA   ||
            cp_va == ML_CP_ESHUT_AE_VA) ? 1 : 0;
}

/* Fail-closed RecStatus decoder: returns 1u (active/blocked) if appFw base or getter prologue is unverified. */
static inline u32 ml_rec_status_or_fail_closed(int base_and_prologue_ok, u32 raw_rec_status) {
    return base_and_prologue_ok ? raw_rec_status : 1u;
}

/* Silicon safety predicate: exposure time must satisfy IMX710 14-bit SHR0 hardware floor. */
static inline int ml_eshut_exp_ns_safe_14b(u32 exp_ns) {
    return (exp_ns >= ML_IMX710_14B_FLOOR_NS) ? 1 : 0;
}

/* Verify all 3 read-only guards AND confirm all 4 writable slots are exact stock or target. */
static inline int ml_eshut_guards_ok(const struct ml_eshut_snap *s) {
    if (!s) return 0;
    if (s->s_mech_var != ML_TV_MECH_STOCK)     return 0;
    if (s->s_mech_max != ML_TV_MECH_STOCK)     return 0;
    if (s->s_ae_floor != ML_TV_AE_FLOOR_STOCK) return 0;
    if (s->s_base  != ML_TV_ESHUT_STOCK     && s->s_base  != ML_TV_ESHUT_12800)     return 0;
    if (s->s_tvmax != ML_TV_ESHUT_STOCK     && s->s_tvmax != ML_TV_ESHUT_12800)     return 0;
    if (s->s_var   != ML_TV_ESHUT_VAR_STOCK && s->s_var   != ML_TV_ESHUT_VAR_12800) return 0;
    if (s->s_ae_max!= ML_TV_ESHUT_STOCK     && s->s_ae_max!= ML_TV_ESHUT_12800)     return 0;
    return 1;
}

static inline int ml_eshut_is_armed(const struct ml_eshut_snap *s) {
    if (!ml_eshut_guards_ok(s)) return 0;
    return (s->s_base   == ML_TV_ESHUT_12800     &&
            s->s_tvmax  == ML_TV_ESHUT_12800     &&
            s->s_var    == ML_TV_ESHUT_VAR_12800 &&
            s->s_ae_max == ML_TV_ESHUT_12800) ? 1 : 0;
}

static inline int ml_eshut_is_stock(const struct ml_eshut_snap *s) {
    if (!ml_eshut_guards_ok(s)) return 0;
    return (s->s_base   == ML_TV_ESHUT_STOCK     &&
            s->s_tvmax  == ML_TV_ESHUT_STOCK     &&
            s->s_var    == ML_TV_ESHUT_VAR_STOCK &&
            s->s_ae_max == ML_TV_ESHUT_STOCK) ? 1 : 0;
}

/* =========================================================================
 * Wave 49 Track 49E: Strict 0-NAND Ver. 2.01 libInfraFsys.so SD Helpers
 *   - Exact AArch64 Linux O_DIRECTORY = 0x4000 (NEVER x86_64 0x10000 O_DIRECT!)
 *   - Hard <= 3 simultaneous open FD limit & 0xC80 B (> 0xC28 B) FindFirst ctx
 *   - Basename-only Fsys_Rename contract & reboot-safe MOTNxxxx.JPG parser
 * ========================================================================= */
#define ML_AARCH64_O_DIRECTORY  0x4000u
#define ML_MAX_OPEN_FDS         3u
#define ML_FSYS_CHUNK_MAX       262144u
#define ML_FSYS_FIND_CTX_BYTES  0xC80u

static inline const char *ml_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) {
        while (*tbl != '\0') tbl++;
        tbl++;
        idx--;
    }
    return tbl;
}

static inline const char *ml_fsys_basename_only(const char *path) {
    if (!path || path[0] == '\0') return (const char *)0;
    const char *last = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') last = p + 1;
    }
    if (last[0] == '\0') return (const char *)0;
    if (last[0] == '.' && (last[1] == '\0' || (last[1] == '.' && last[2] == '\0'))) {
        return (const char *)0;
    }
    return last;
}

static inline int ml_str_eq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        u8 ca = (u8)*a++, cb = (u8)*b++;
        if (ca >= 'a' && ca <= 'z') ca = (u8)(ca - 'a' + 'A');
        if (cb >= 'a' && cb <= 'z') cb = (u8)(cb - 'a' + 'A');
        if (ca != cb) return 0;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static inline int ml_is_excluded_dcim_dir(const char *nm) {
    if (!nm || nm[0] < '1' || nm[0] > '9') return 1;
    if (ml_str_eq_ci(nm, ML_OUT_DIR_NAME)) return 1;
    if (ml_str_eq_ci(nm, "103RAWN")) return 1;
    if (ml_str_eq_ci(nm, "104CDNG")) return 1;
    if (ml_str_eq_ci(nm, "109PXSH")) return 1;
    return 0;
}

static inline int ml_parse_motn_seq(const char *nm, u32 *out_seq) {
    if (!nm || !out_seq) return 0;
    u32 n = 0u;
    while (nm[n] != '\0') n++;
    if (n != 12u) return 0;
    u8 p0 = (u8)nm[0] & ~0x20u, p1 = (u8)nm[1] & ~0x20u;
    u8 p2 = (u8)nm[2] & ~0x20u, p3 = (u8)nm[3] & ~0x20u;
    if (p0 != 'M' || p1 != 'O' || p2 != 'T' || p3 != 'N') return 0;
    if (nm[8] != '.') return 0;
    u8 e0 = (u8)nm[9] & ~0x20u, e1 = (u8)nm[10] & ~0x20u, e2 = (u8)nm[11] & ~0x20u;
    if (e0 != 'J' || e1 != 'P' || e2 != 'G') return 0;
    u32 v = 0u;
    for (u32 i = 4u; i < 8u; i++) {
        if (nm[i] < '0' || nm[i] > '9') return 0;
        v = v * 10u + (u32)(nm[i] - '0');
    }
    *out_seq = v;
    return 1;
}

typedef fsys_cmn_getdrv_fn_t     ml_fsys_getdrv_fn_t;
typedef fsys_cmn_getmnt_fn_t     ml_fsys_getmnt_fn_t;
typedef fsys_cmn_probe_dcim_fn_t ml_fsys_probe_dcim_fn_t;

static inline char ml_resolve_sd_drive_3tier(ml_fsys_getdrv_fn_t get_drv,
                                             ml_fsys_getmnt_fn_t get_mnt,
                                             const volatile u8 *media_slots,
                                             ml_fsys_probe_dcim_fn_t probe_dcim,
                                             void *probe_ctx) {
    return fsys_resolve_sd_drive_v45(get_drv, get_mnt, media_slots, probe_dcim, probe_ctx);
}

#endif
