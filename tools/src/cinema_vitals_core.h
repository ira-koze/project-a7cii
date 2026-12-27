/*
 * cinema_vitals_core.h — Pure Freestanding Integer Core for Wave 31 Track 3:
 *                        Cinema Vitals HUD + Precision 2-Axis Roll/Pitch Level
 *                        + Proactive 48C Thermal Shield + Black-Box Logger
 *                        (`cinema_vitals_c2_v1`, L36/37/38, G02 #17)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly freestanding C11:
 *   - 0 floating-point arithmetic (0 fadd/fmul/fdiv/scvtf/fcvt)
 *   - 0 libc, 0 libm, 0 dynamic heap, 0 ADRP, 0 ARMv8.1 LSE
 *   - 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks
 *   - 0 NVRAM writes, 0 NAND writes, 0 paid licenses, 0 M4ROOT touches, 0 PII / serials
 *   - Porter-Duff UNDER compositing (`dst_hud OVER src_vitals`) beneath Sony HUD
 */
#ifndef WAVE31_CINEMA_VITALS_CORE_H
#define WAVE31_CINEMA_VITALS_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  cv_u8;
typedef int8_t   cv_i8;
typedef uint16_t cv_u16;
typedef int16_t  cv_i16;
typedef uint32_t cv_u32;
typedef int32_t  cv_i32;
#ifndef HOST_TEST
typedef unsigned long      cv_u64;
typedef long               cv_i64;
#else
typedef unsigned long long cv_u64;
typedef long long          cv_i64;
#endif

/* UXMB v1 toast bus source ID for cinema_vitals_c2_v1 */
#ifndef UX_SRC_VITALS
#define UX_SRC_VITALS               28u
#endif

/* Standardized 0-cave OffBitmap peer hook constants (hdr.e_hook @ +0x34) */
#define VITALS_MAGIC                0x4C544956u /* 'VITL' */
#define VITALS_VERSION              1u
#define VITALS_NROWS                6u

/* Thermal thresholds in decicelsius (dC = deg C * 10) */
#define VITALS_SHIELD_ON_DC         480  /* 48.0 C engage threshold */
#define VITALS_SHIELD_OFF_DC        450  /* 45.0 C release threshold (3.0 C hysteresis) */
#define VITALS_CRIT_DC              520  /* 52.0 C crimson critical HUD accent */
#define VITALS_WARN_CEIL_DC         540  /* 54.0 C Sony thermal warning ceiling for ETA */
#define VITALS_TEMP_MIN_VALID_DC   (-200)
#define VITALS_TEMP_MAX_VALID_DC    950   /* 95.0 C physical upper bound (Sony TA_ALERT_OFF << 95 C) */
#define VITALS_TEMP_INVALID_DC      (-32768)
#define VITALS_ETA_NONE             0xFFFFu

/* Thermal peak source IDs for diagnostics (VITALS_REPORT.JSON & L36 telemetry) */
#define VITALS_TSRC_NONE            0u
#define VITALS_TSRC_UPM_IMAGER      1u   /* upm.ko sub=0x25 dev_id=2  DEVICE_TEMP_ID_IMAGER */
#define VITALS_TSRC_UPM_MAIN        2u   /* upm.ko sub=0x25 dev_id=17 DEVICE_TEMP_ID_MAIN_BOARD */
#define VITALS_TSRC_UPM_BOARD0      3u   /* upm.ko sub=0x25 dev_id=13 DEVICE_TEMP_ID_BOARD_TEMP_0 */
#define VITALS_TSRC_UPM_BOARD1      4u   /* upm.ko sub=0x25 dev_id=14 DEVICE_TEMP_ID_BOARD_TEMP_1 */
#define VITALS_TSRC_UPM_PNL         5u   /* upm.ko sub=0x25 dev_id=16 DEVICE_TEMP_ID_PNL */
#define VITALS_TSRC_UPM_SET         6u   /* upm.ko sub=0x25 dev_id=0  DEVICE_TEMP_ID_SET_TEMP */
#define VITALS_TSRC_UPM_BOX         7u   /* upm.ko sub=0x1C box0 */
#define VITALS_TSRC_APPFW_IMAGER    8u   /* appFw.so 0x07E82E90 */
#define VITALS_TSRC_APPFW_BOARD     9u   /* appFw.so 0x07E82EB0 */
#define VITALS_TSRC_SYSFS           10u  /* /sys/class/thermal/thermal_zone* */

/* 2-Axis Cinema Level accuracy bands (tenths of a degree, ARRI/Leica True-Level Snap) */
#define VITALS_LVL_LOCK_D10         10   /* |roll| <= 1.0 deg AND |pitch| <= 1.0 deg -> Emerald Green + end-cap ticks */
#define VITALS_LVL_WHITE_D10        50   /* 1.1..5.0 deg -> Crisp Neutral White */
#define VITALS_LVL_AMBER_D10        50   /* legacy alias: > 5.0 deg -> Warm Amber */
#define VITALS_LVL_MAX_D10          450  /* +/- 45.0 deg clamp */

/* Smart Low-Battery threshold for REC subtle pulse priority */
#define VITALS_LOW_BATT_PCT         15u
#define VITALS_LOW_BATT_MV          7050u

/* Level lock classification */
#define VITALS_LVL_TILTED           0u
#define VITALS_LVL_NEAR             1u
#define VITALS_LVL_LOCKED           2u

/* Thermal Shield transition events */
#define VITALS_SHIELD_EVT_NONE      0u
#define VITALS_SHIELD_EVT_ENGAGED   1u
#define VITALS_SHIELD_EVT_CLEARED   2u

/* Rolling temperature history ring capacity */
#define VITALS_RING_CAP             64u
#define VITALS_CSV_HEADER           "elapsed_s,temp_c,trend_dc_min,batt_mv,batt_pct,sd_free_mb,est_rec_min,roll_deg10,pitch_deg10,shield_active\n"

/* OSD Safe Layout Geometry (640x480 reference; Sony top bar y < 48, bottom bar y >= 432!) */
#define VITALS_OSD_W                640u
#define VITALS_OSD_H                480u
#define VITALS_SONY_TOP_SAFE_Y      48u
#define VITALS_SONY_BOT_BAR_Y       432u

/* 6 Instant Telemetry & Safety Modes (exclusive donor leaf 0x05AAE590, aliases 2961..2966) */
typedef enum {
    VITALS_MODE_OFF            = 0,
    VITALS_MODE_HUD_PILL       = 1,
    VITALS_MODE_CINE_LEVEL     = 2,
    VITALS_MODE_FULL           = 3,
    VITALS_MODE_THERMAL_SHIELD = 4,
    VITALS_MODE_BLACKBOX       = 5,
    VITALS_MODE_COUNT          = 6
} vitals_mode_t;

/* Live telemetry snapshot (pure integer fixed-point, 0 FP, 0 PII) */
typedef struct {
    cv_u32 valid;            /* 1 once sampled */
    cv_u32 elapsed_s;        /* monotonic elapsed seconds since worker start */
    cv_i32 temp_dc;          /* fused peak internal temperature in 0.1 C (e.g. 394 = 39.4 C) */
    cv_i32 cmos_c;           /* Ver. 2.01 CMOS sensor temp C (0 if unavailable) */
    cv_i32 board_c;          /* Ver. 2.01 BIONZ XR board temp C (0 if unavailable) */
    cv_i32 sysfs_dc;         /* max /sys/class/thermal/thermal_zone* temp in dC (INVALID if unavail) */
    cv_i32 trend_dc_min;     /* rolling dT/dt in dC/min (e.g. +12 = +1.2 C/min) */
    cv_i32 trend_dir;        /* -1 cooling, 0 steady, +1 rising */
    cv_u32 eta_warn_min;     /* estimated minutes to 54.0 C ceiling (VITALS_ETA_NONE if steady/cooling) */
    cv_u32 sony_temp_warn;   /* decoded Ver. 2.01 Sony alert level: 0=OK/NORMAL, 1=PREHIGH, 2=NEARHIGH, 3=HIGH */
    cv_u32 batt_mv;          /* live battery voltage mV (e.g. 7840 = 7.84 V) */
    cv_u32 batt_pct;         /* battery percentage 0..100 */
    cv_u32 batt_est_min;     /* estimated remaining runtime minutes */
    cv_u32 sd_free_mb;       /* free space on /mnt/sd in MiB (1024*1024 B) */
    cv_u32 bitrate_mbps;     /* active movie bitrate Mbps (e.g. 200) */
    cv_u32 est_rec_min;      /* estimated remaining recording minutes on SD */
    cv_i32 roll_deg10;       /* Ver. 2.01 IMU roll in 0.1 deg (PRM 0x0F92 @ 0x7E82758, normalized) */
    cv_i32 pitch_deg10;      /* Ver. 2.01 IMU pitch in 0.1 deg (PRM 0x0F93 @ 0x7E82778, normalized) */
    cv_u32 shield_active;    /* 1 while Proactive Thermal Shield 48C is engaged */
    cv_u32 rec_active;       /* 1 while movie recording active */
    cv_u32 seq;              /* monotonic sample counter */
    /* Issue #11 raw thermal diagnostics (0 PII, 0 serials — identifies exact peak source!) */
    cv_u32 temp_src;         /* VITALS_TSRC_* winning peak source */
    cv_u16 diag_upm_w1[6];   /* raw sub=0x25 dev_temp u16 for {2,17,13,14,16,0} (0xFFFF=unavail) */
    cv_u16 diag_upm_box_raw; /* raw sub=0x1C box0 u16 (0xFFFF=unavail) */
    cv_u8  diag_upm_alert_box;  /* raw sub=0x1B TA_ALERT_* box (0=OK,1=PRE,2=NEAR,3=OFF,0xFF=UNK) */
    cv_u8  diag_upm_alert_batt; /* raw sub=0x1B TA_ALERT_* batt */
    cv_u32 diag_appfw_box_state;  /* raw appFw PRM_temperature_state_box (0x07E73728) */
    cv_u32 diag_appfw_batt_state; /* raw appFw PRM_temperature_state_battery (0x07E73750) */
    cv_i32 diag_appfw_imager_raw; /* raw appFw 0x07E82E90 (0x7FFFFFFF=unavail) */
    cv_i32 diag_appfw_board_raw;  /* raw appFw 0x07E82EB0 (0x7FFFFFFF=unavail) */
} vitals_sample_t;

/* Thermal rolling ring entry */
typedef struct {
    cv_u32 elapsed_s;
    cv_i32 temp_dc;
} vitals_ring_pt_t;

/* Rolling thermal & black-box session accumulator */
typedef struct {
    vitals_ring_pt_t ring[VITALS_RING_CAP];
    cv_u32 ring_head;
    cv_u32 ring_count;
    cv_u32 shield_active;
    cv_u32 shield_triggers;
    cv_u32 samples;
    cv_u32 start_elapsed_s;
    cv_u32 last_elapsed_s;
    cv_i32 peak_temp_dc;
    cv_i32 min_temp_dc;
    cv_i64 sum_temp_dc;
    cv_u32 batt_start_mv;
    cv_u32 batt_end_mv;
    cv_u32 csv_rows_written;
    cv_u32 json_writes;
    cv_u32 io_errors;
} vitals_session_t;

/* Bounded < 256 KB lazy anonymous mmap scratch (65,536 B = 64 KB exact!).
 * Mapped ONLY when mode != 0 and cleanly unmapped (mmap_live == 0) on Off / Level 38 Put-Back! */
typedef struct {
    vitals_session_t session;
    vitals_sample_t  latest;
    char             csv_stage[32768];
    char             json_buf[2048];
    char             row_buf[256];
    cv_u8            pad_reserve[28672];
} vitals_scratch_t;

_Static_assert(sizeof(vitals_scratch_t) < 262144u, "vitals_scratch_t must stay strictly under 256 KB");

/* =========================================================================
 * 1. Pure Freestanding String / Fixed-Point Formatting Helpers
 * ========================================================================= */
static inline cv_u32 cv_append_ch(char *dst, cv_u32 pos, cv_u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static inline cv_u32 cv_append_str(char *dst, cv_u32 pos, cv_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline cv_u32 cv_append_u32(char *dst, cv_u32 pos, cv_u32 cap, cv_u32 v) {
    char tmp[12];
    cv_u32 n = 0u;
    if (v == 0u) return cv_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = cv_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline cv_u32 cv_append_i32(char *dst, cv_u32 pos, cv_u32 cap, cv_i32 v) {
    if (v < 0) {
        pos = cv_append_ch(dst, pos, cap, '-');
        cv_u32 mag = (cv_u32)(-(v + 1)) + 1u;
        return cv_append_u32(dst, pos, cap, mag);
    }
    return cv_append_u32(dst, pos, cap, (cv_u32)v);
}

static inline cv_u32 cv_append_fixed1(char *dst, cv_u32 pos, cv_u32 cap, cv_i32 val_x10, int force_plus) {
    cv_u32 mag;
    if (val_x10 < 0) {
        pos = cv_append_ch(dst, pos, cap, '-');
        mag = (cv_u32)(-(val_x10 + 1)) + 1u;
    } else {
        if (force_plus) pos = cv_append_ch(dst, pos, cap, '+');
        mag = (cv_u32)val_x10;
    }
    pos = cv_append_u32(dst, pos, cap, mag / 10u);
    pos = cv_append_ch(dst, pos, cap, '.');
    pos = cv_append_ch(dst, pos, cap, (char)('0' + (mag % 10u)));
    return pos;
}

static inline cv_u32 cv_append_volts2(char *dst, cv_u32 pos, cv_u32 cap, cv_u32 mv) {
    /* Round mV to 0.01 V (e.g. 7840 -> "7.84", 7846 -> "7.85") */
    cv_u32 cv = (mv + 5u) / 10u;
    cv_u32 whole = cv / 100u;
    cv_u32 frac  = cv % 100u;
    pos = cv_append_u32(dst, pos, cap, whole);
    pos = cv_append_ch(dst, pos, cap, '.');
    pos = cv_append_ch(dst, pos, cap, (char)('0' + (frac / 10u)));
    pos = cv_append_ch(dst, pos, cap, (char)('0' + (frac % 10u)));
    return pos;
}

/* Parse signed decimal ASCII integer from sysfs buffer (e.g. "39400\n" or "7840000\n"). */
static inline int vitals_parse_sysfs_i32(const char *buf, cv_u32 len, cv_i32 *out_val) {
    if (!buf || !out_val || len == 0u) return 0;
    cv_u32 i = 0u;
    while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) i++;
    if (i >= len) return 0;
    int neg = 0;
    if (buf[i] == '-') { neg = 1; i++; }
    else if (buf[i] == '+') { i++; }
    cv_i64 acc = 0;
    int any = 0;
    while (i < len && buf[i] >= '0' && buf[i] <= '9') {
        acc = acc * 10 + (cv_i64)(buf[i] - '0');
        if (acc > 2000000000LL) return 0;
        any = 1;
        i++;
    }
    if (!any) return 0;
    if (neg) acc = -acc;
    *out_val = (cv_i32)acc;
    return 1;
}

/* Convert raw sysfs thermal_zone temp (millidegrees C, e.g. 39400, or whole C e.g. 39) to decicelsius. */
static inline cv_i32 vitals_sysfs_temp_to_dc(cv_i32 raw_val) {
    cv_i32 dc;
    if (raw_val >= 1000 || raw_val <= -1000) {
        dc = (raw_val >= 0) ? ((raw_val + 50) / 100) : ((raw_val - 50) / 100);
    } else {
        dc = raw_val * 10;
    }
    if (dc < VITALS_TEMP_MIN_VALID_DC || dc > VITALS_TEMP_MAX_VALID_DC) {
        return VITALS_TEMP_INVALID_DC;
    }
    return dc;
}

/* Binary-verified Ver. 2.01 Sony appFw.so PRM_temperature_state_box (0x07E73728) &
 * PRM_temperature_state_battery (0x07E73750) decoder (heat_alert_notify_cb @ 0x0359b690,
 * LUT @ 0x04c9bc28 = [1, 2, 3, 4] mapping UPM TA_ALERT_OK/PRE/NEAR/OFF -> 1/2/3/4):
 *   0 = TEMPERATURE_UNKNOWN, 1 = TEMPERATURE_NORMAL (cool standby!), 2 = PREHIGH,
 *   3 = NEARHIGH, 4 = HIGH. Returns 0 (cool/normal/unknown), 1 (PREHIGH), 2 (NEARHIGH), 3 (HIGH). */
static inline cv_u32 vitals_decode_sony_temp_warn_201(cv_u32 box_state, cv_u32 batt_state) {
    cv_u32 b_lvl = (box_state  >= 2u && box_state  <= 4u) ? (box_state  - 1u) : 0u;
    cv_u32 t_lvl = (batt_state >= 2u && batt_state <= 4u) ? (batt_state - 1u) : 0u;
    return (b_lvl >= t_lvl) ? b_lvl : t_lvl;
}

/* Binary-verified Ver. 2.01 upm.ko sub=0x1B upm_senser_heat_alert decoder:
 *   0=TA_ALERT_OK, 1=TA_ALERT_PRE, 2=TA_ALERT_NEAR, 3=TA_ALERT_OFF, 0xFF=TA_ALERT_UNKNOWN. */
static inline cv_u32 vitals_decode_upm_heat_alert(cv_u8 box_ta, cv_u8 batt_ta) {
    cv_u32 b_lvl = (box_ta  >= 1u && box_ta  <= 3u) ? (cv_u32)box_ta  : 0u;
    cv_u32 t_lvl = (batt_ta >= 1u && batt_ta <= 3u) ? (cv_u32)batt_ta : 0u;
    return (b_lvl >= t_lvl) ? b_lvl : t_lvl;
}

/* Normalize Ver. 2.01 kernel upm.ko raw u16/i16 sensor temperature to decicelsius.
 * Rejects 0xFFFF / 0xFFFE / 0x7FFF / 0x8000 / 0 / -27315 (0x954D upm.ko sentinel) and any
 * physically impossible operating value > 95.0 C (including raw 96..149 such as 104, or > 950 dC).
 * Handles centi-C (1500..9500 / -2000..-1500), deci-C (150..950 / -200..-150), and whole-C (-20..95). */
static inline cv_i32 vitals_upm_temp_to_dc(cv_u16 raw_u16) {
    if (raw_u16 == 0xFFFFu || raw_u16 == 0xFFFEu || raw_u16 == 0x7FFFu ||
        raw_u16 == 0x8000u || raw_u16 == 0u || raw_u16 == 0x954Du) {
        return VITALS_TEMP_INVALID_DC;
    }
    cv_i32 v = (cv_i32)(cv_i16)raw_u16;
    cv_i32 dc = VITALS_TEMP_INVALID_DC;
    if (v >= 1500 && v <= 9500) {
        dc = (v + 5) / 10;
    } else if (v <= -1500 && v >= -2000) {
        dc = (v - 5) / 10;
    } else if (v >= 150 && v <= 950) {
        dc = v;
    } else if (v <= -150 && v >= -200) {
        dc = v;
    } else if (v >= -20 && v <= 95) {
        dc = v * 10;
    }
    if (dc < VITALS_TEMP_MIN_VALID_DC || dc > VITALS_TEMP_MAX_VALID_DC) {
        return VITALS_TEMP_INVALID_DC;
    }
    return dc;
}

/* Wave 33.2 Round 3B: Normalize Ver. 2.01 upm.ko InfoLITHIUM battery voltage (sub=0x04) to mV.
 * Accepts mV (4500..10500), cV (450..1050), or dV (45..105) for 2S NP-FZ100 packs. */
static inline cv_u32 vitals_upm_volt_to_mv(cv_u16 raw_v) {
    if (raw_v >= 4500u && raw_v <= 10500u) return (cv_u32)raw_v;
    if (raw_v >= 450u  && raw_v <= 1050u)  return (cv_u32)raw_v * 10u;
    if (raw_v >= 45u   && raw_v <= 105u)   return (cv_u32)raw_v * 100u;
    return 0u;
}

/* Fuse peak valid temperature across high-res (0.1 C) UPM/sysfs readings and independent
 * Ver. 2.01 Sony appFw integer-C CMOS imager & BIONZ XR board thermistors.
 * IMPORTANT: Callers must pass ONLY independent appFw integer-C readings into appfw_cmos_c /
 * appfw_board_c (NEVER rounded-up UPM samples, so 47.5 C stays 475 dC, never 480 dC!). */
static inline cv_i32 vitals_fuse_temp_dc(cv_i32 hi_res_dc, cv_i32 appfw_cmos_c, cv_i32 appfw_board_c) {
    cv_i32 best = VITALS_TEMP_INVALID_DC;
    if (hi_res_dc >= VITALS_TEMP_MIN_VALID_DC && hi_res_dc <= VITALS_TEMP_MAX_VALID_DC) {
        best = hi_res_dc;
    }
    if (appfw_cmos_c > 0 && appfw_cmos_c <= 95) {
        cv_i32 cd = appfw_cmos_c * 10;
        if (best == VITALS_TEMP_INVALID_DC || cd > best) best = cd;
    }
    if (appfw_board_c > 0 && appfw_board_c <= 95) {
        cv_i32 bd = appfw_board_c * 10;
        if (best == VITALS_TEMP_INVALID_DC || bd > best) best = bd;
    }
    return best;
}

/* =========================================================================
 * 2. Battery NP-FZ100 2S Li-Ion Curve & SD Card Remaining-Minutes Math
 * ========================================================================= */
static inline cv_u32 vitals_batt_mv_to_pct(cv_u32 batt_mv) {
    /* Verified 2S Li-Ion NP-FZ100 open-circuit/load discharge lookup (pure integer lerp) */
    static const cv_u16 mv_tbl[11] = {
        6600u, 7000u, 7160u, 7320u, 7460u, 7600u, 7740u, 7840u, 7920u, 8100u, 8300u
    };
    static const cv_u8 pct_tbl[11] = {
        0u, 5u, 10u, 20u, 35u, 50u, 65u, 74u, 80u, 90u, 100u
    };
    if (batt_mv == 0u) return 0u;
    if (batt_mv <= mv_tbl[0]) return 0u;
    if (batt_mv >= mv_tbl[10]) return 100u;
    for (cv_u32 i = 0u; i < 10u; i++) {
        if (batt_mv <= mv_tbl[i + 1u]) {
            cv_u32 span_mv  = (cv_u32)mv_tbl[i + 1u] - (cv_u32)mv_tbl[i];
            cv_u32 span_pct = (cv_u32)pct_tbl[i + 1u] - (cv_u32)pct_tbl[i];
            cv_u32 num = (batt_mv - (cv_u32)mv_tbl[i]) * span_pct + (span_mv >> 1u);
            return (cv_u32)pct_tbl[i] + (num / span_mv);
        }
    }
    return 100u;
}

/* Pure integer runtime estimate in minutes (NP-FZ100 16.4 Wh: ~100 min active 4K/6K REC, ~140 min STBY) */
static inline cv_u32 vitals_calc_batt_est_min(cv_u32 batt_mv, cv_u32 batt_pct, cv_u32 rec_active) {
    cv_u32 pct = batt_pct;
    if (pct == 0u && batt_mv >= 6000u && batt_mv <= 9500u) {
        pct = vitals_batt_mv_to_pct(batt_mv);
    }
    if (pct > 100u) pct = 100u;
    if (pct == 0u) return 0u;
    cv_u32 full_min = rec_active ? 100u : 135u;
    return (pct * full_min + 50u) / 100u;
}

/* Pure 64-bit integer SD remaining recording minutes (0 FP, 0 overflow even on 16 TB cards!).
 * Exact formula: 1 Mbps = 1,000,000 bits/s = 125,000 B/s = 7,500,000 B/min. */
static inline cv_u32 vitals_calc_sd_rec_min(cv_u64 free_bytes, cv_u32 bitrate_mbps) {
    if (free_bytes == 0ULL) return 0u;
    if (bitrate_mbps < 10u) bitrate_mbps = 200u;
    cv_u64 bytes_per_min = (cv_u64)bitrate_mbps * 7500000ULL;
    cv_u64 mins = free_bytes / bytes_per_min;
    if (mins > 99999ULL) mins = 99999ULL;
    return (cv_u32)mins;
}

/* Map Ver. 2.01 Sony Movie Format enum (appFw+0x7E6CBD8) + FPS to approximate recording bitrate Mbps.
 * Falls back cleanly to 200 Mbps (4K 10-bit 4:2:2 / XAVC S-I / Open Gate standard). */
static inline cv_u32 vitals_resolve_bitrate_mbps(cv_u32 mov_fmt, cv_u32 fps_code) {
    /* mov_fmt: 5=XAVC HS 4K, 6=XAVC S 4K, 7=XAVC S HD, 8=XAVC S-I 4K, 9=XAVC S-I HD */
    if (mov_fmt == 8u) return (fps_code == 3u || fps_code == 4u) ? 600u : 300u; /* XAVC S-I 4K */
    if (mov_fmt == 9u) return 222u; /* XAVC S-I HD */
    if (mov_fmt == 5u) return (fps_code == 3u || fps_code == 4u) ? 200u : 150u; /* XAVC HS 4K */
    if (mov_fmt == 6u) return (fps_code == 3u || fps_code == 4u) ? 200u : 140u; /* XAVC S 4K */
    if (mov_fmt == 7u) return (fps_code == 5u || fps_code == 6u) ? 100u : 50u;  /* XAVC S HD */
    return 200u;
}

/* =========================================================================
 * 3. Rolling dT/dt Thermal Trend, Time-to-Ceiling & 48C/45C Shield Hysteresis
 * ========================================================================= */
static inline void vitals_session_reset(vitals_session_t *s) {
    if (!s) return;
    cv_u8 *p = (cv_u8 *)s;
    for (cv_u32 i = 0u; i < (cv_u32)sizeof(*s); i++) p[i] = 0u;
    s->peak_temp_dc = VITALS_TEMP_INVALID_DC;
    s->min_temp_dc  = VITALS_TEMP_INVALID_DC;
}

static inline cv_u32 vitals_calc_eta_warn_min(cv_i32 temp_dc, cv_i32 trend_dc_min) {
    if (temp_dc == VITALS_TEMP_INVALID_DC) return VITALS_ETA_NONE;
    if (temp_dc >= VITALS_WARN_CEIL_DC) return 0u;
    if (trend_dc_min < 2) return VITALS_ETA_NONE; /* steady or cooling (< +0.2 C/min) */
    cv_u32 rem_dc = (cv_u32)(VITALS_WARN_CEIL_DC - temp_dc);
    cv_u32 rate   = (cv_u32)trend_dc_min;
    cv_u32 mins   = (rem_dc + (rate >> 1u)) / rate;
    if (mins == 0u) mins = 1u;
    if (mins > 999u) mins = 999u;
    return mins;
}

/* Pure deterministic hysteresis step:
 *   - Engage when temp_dc >= 480 (48.0 C) [or Sony native temp_warn && temp_dc > 450]
 *   - Disarm when temp_dc <= 450 (45.0 C) and !sony_temp_warn
 *   - Zero chatter across deadband 451..479 dC (45.1..47.9 C)! */
static inline cv_u32 vitals_shield_step(vitals_session_t *s, cv_i32 temp_dc, cv_u32 sony_temp_warn) {
    if (!s || temp_dc == VITALS_TEMP_INVALID_DC) return VITALS_SHIELD_EVT_NONE;
    if (s->shield_active == 0u) {
        if (temp_dc >= VITALS_SHIELD_ON_DC || (sony_temp_warn != 0u && temp_dc > VITALS_SHIELD_OFF_DC)) {
            s->shield_active = 1u;
            s->shield_triggers++;
            return VITALS_SHIELD_EVT_ENGAGED;
        }
    } else {
        if (temp_dc <= VITALS_SHIELD_OFF_DC && sony_temp_warn == 0u) {
            s->shield_active = 0u;
            return VITALS_SHIELD_EVT_CLEARED;
        }
    }
    return VITALS_SHIELD_EVT_NONE;
}

/* Push a new telemetry sample into rolling ring, compute dT/dt trend, ETA to 54C,
 * update min/peak/avg stats, and evaluate Thermal Shield hysteresis (when shield_enabled != 0). */
static inline cv_u32 vitals_session_push(vitals_session_t *s, vitals_sample_t *smp, cv_u32 shield_enabled) {
    if (!s || !smp) return VITALS_SHIELD_EVT_NONE;

    if (smp->temp_dc != VITALS_TEMP_INVALID_DC) {
        if (s->samples == 0u) {
            s->start_elapsed_s = smp->elapsed_s;
            s->peak_temp_dc    = smp->temp_dc;
            s->min_temp_dc     = smp->temp_dc;
            s->batt_start_mv   = smp->batt_mv;
        } else {
            if (smp->temp_dc > s->peak_temp_dc) s->peak_temp_dc = smp->temp_dc;
            if (smp->temp_dc < s->min_temp_dc)  s->min_temp_dc  = smp->temp_dc;
        }
        s->sum_temp_dc    += (cv_i64)smp->temp_dc;
        s->last_elapsed_s  = smp->elapsed_s;
        if (smp->batt_mv > 0u) {
            if (s->batt_start_mv == 0u) s->batt_start_mv = smp->batt_mv;
            s->batt_end_mv = smp->batt_mv;
        }
        s->samples++;

        /* Push into 64-entry rolling ring */
        s->ring[s->ring_head].elapsed_s = smp->elapsed_s;
        s->ring[s->ring_head].temp_dc   = smp->temp_dc;
        s->ring_head = (s->ring_head + 1u) & (VITALS_RING_CAP - 1u);
        if (s->ring_count < VITALS_RING_CAP) s->ring_count++;

        /* Compute rolling dT/dt over oldest valid point within last 60 seconds (dt >= 5s) */
        cv_i32 trend = 0;
        if (s->ring_count >= 2u) {
            cv_u32 oldest_idx = (s->ring_count == VITALS_RING_CAP) ? s->ring_head : 0u;
            cv_u32 best_dt = 0u;
            cv_i32 best_dtemp = 0;
            for (cv_u32 k = 0u; k < s->ring_count; k++) {
                cv_u32 idx = (oldest_idx + k) & (VITALS_RING_CAP - 1u);
                if (smp->elapsed_s > s->ring[idx].elapsed_s) {
                    cv_u32 dt = smp->elapsed_s - s->ring[idx].elapsed_s;
                    if (dt >= 5u && dt <= 120u && dt > best_dt) {
                        best_dt    = dt;
                        best_dtemp = smp->temp_dc - s->ring[idx].temp_dc;
                    }
                }
            }
            if (best_dt >= 5u) {
                cv_i64 num = (cv_i64)best_dtemp * 60LL;
                if (num >= 0) trend = (cv_i32)((num + (cv_i64)(best_dt >> 1u)) / (cv_i64)best_dt);
                else          trend = (cv_i32)((num - (cv_i64)(best_dt >> 1u)) / (cv_i64)best_dt);
            }
        }
        smp->trend_dc_min = trend;
        smp->trend_dir    = (trend >= 3) ? 1 : ((trend <= -3) ? -1 : 0);
        smp->eta_warn_min = vitals_calc_eta_warn_min(smp->temp_dc, trend);
    } else {
        smp->trend_dc_min = 0;
        smp->trend_dir    = 0;
        smp->eta_warn_min = VITALS_ETA_NONE;
    }

    cv_u32 evt = VITALS_SHIELD_EVT_NONE;
    if (shield_enabled) {
        evt = vitals_shield_step(s, smp->temp_dc, smp->sony_temp_warn);
    }
    smp->shield_active = s->shield_active;
    return evt;
}

/* =========================================================================
 * 4. Pure Fixed-Point 2-Axis Roll/Pitch Trigonometry & Level Lock Math
 * ========================================================================= */
/* 91-entry Q14 sin(theta) table for 0.0..45.0 deg in 0.5 deg steps (16384 = 1.0) */
static const cv_u16 k_vitals_sin_q14[91] = {
        0u,   143u,   286u,   429u,   572u,   715u,   857u,  1000u,  1143u,  1285u,
     1428u,  1570u,  1713u,  1855u,  1997u,  2139u,  2280u,  2422u,  2563u,  2704u,
     2845u,  2986u,  3126u,  3266u,  3406u,  3546u,  3686u,  3825u,  3964u,  4102u,
     4240u,  4378u,  4516u,  4653u,  4790u,  4927u,  5063u,  5199u,  5334u,  5469u,
     5604u,  5738u,  5872u,  6005u,  6138u,  6270u,  6402u,  6533u,  6664u,  6794u,
     6924u,  7053u,  7182u,  7311u,  7438u,  7565u,  7692u,  7818u,  7943u,  8068u,
     8192u,  8316u,  8438u,  8561u,  8682u,  8803u,  8923u,  9043u,  9162u,  9280u,
     9397u,  9514u,  9630u,  9746u,  9860u,  9974u, 10087u, 10199u, 10311u, 10422u,
    10531u, 10641u, 10749u, 10856u, 10963u, 11069u, 11174u, 11278u, 11381u, 11484u,
    11585u
};
/* 91-entry Q14 cos(theta) table for 0.0..45.0 deg in 0.5 deg steps (16384 = 1.0) */
static const cv_u16 k_vitals_cos_q14[91] = {
    16384u, 16383u, 16382u, 16378u, 16374u, 16368u, 16362u, 16353u, 16344u, 16333u,
    16322u, 16309u, 16294u, 16279u, 16262u, 16244u, 16225u, 16204u, 16182u, 16159u,
    16135u, 16110u, 16083u, 16055u, 16026u, 15996u, 15964u, 15931u, 15897u, 15862u,
    15826u, 15788u, 15749u, 15709u, 15668u, 15626u, 15582u, 15537u, 15491u, 15444u,
    15396u, 15346u, 15296u, 15244u, 15191u, 15137u, 15082u, 15025u, 14968u, 14909u,
    14849u, 14788u, 14726u, 14663u, 14598u, 14533u, 14466u, 14399u, 14330u, 14260u,
    14189u, 14117u, 14044u, 13970u, 13894u, 13818u, 13741u, 13662u, 13583u, 13502u,
    13421u, 13338u, 13255u, 13170u, 13085u, 12998u, 12911u, 12822u, 12733u, 12642u,
    12551u, 12458u, 12365u, 12271u, 12176u, 12080u, 11982u, 11885u, 11786u, 11686u,
    11585u
};

static inline void vitals_sincos_deg10(cv_i32 deg10, cv_i32 *out_sin_q14, cv_i32 *out_cos_q14) {
    int neg = 0;
    if (deg10 < -VITALS_LVL_MAX_D10) deg10 = -VITALS_LVL_MAX_D10;
    if (deg10 >  VITALS_LVL_MAX_D10) deg10 =  VITALS_LVL_MAX_D10;
    if (deg10 < 0) { neg = 1; deg10 = -deg10; }

    cv_u32 idx  = (cv_u32)deg10 / 5u;
    cv_u32 rem  = (cv_u32)deg10 % 5u;
    if (idx >= 90u) { idx = 90u; rem = 0u; }
    cv_u32 s0 = k_vitals_sin_q14[idx];
    cv_u32 s1 = (idx < 90u) ? k_vitals_sin_q14[idx + 1u] : s0;
    cv_u32 c0 = k_vitals_cos_q14[idx];
    cv_u32 c1 = (idx < 90u) ? k_vitals_cos_q14[idx + 1u] : c0;
    cv_i32 sv = (cv_i32)(s0 + (((cv_i32)s1 - (cv_i32)s0) * (cv_i32)rem) / 5);
    cv_i32 cv = (cv_i32)(c0 + (((cv_i32)c1 - (cv_i32)c0) * (cv_i32)rem) / 5);
    if (out_sin_q14) *out_sin_q14 = neg ? -sv : sv;
    if (out_cos_q14) *out_cos_q14 = cv;
}

/* Exact Ver. 2.01 Sony IMU PRM normalization (0 FP!):
 *   - imu_inv   (0x02861BFC -> 0x07E66A50, PRM 0x02D1): 0 = valid, non-zero = invalid
 *   - raw_roll  (0x0287A598 -> 0x07E82758, PRM 0x0F92): [0..359] whole deg -> [-179..+180] * 10
 *   - raw_pitch (0x0287A5C0 -> 0x07E82778, PRM 0x0F93): signed whole deg   -> [-90..+90] * 10 */
static inline int vitals_normalize_imu_201(cv_u32 imu_inv, cv_u32 raw_roll_u32, cv_i32 raw_pitch_i32,
                                           cv_i32 *out_roll_d10, cv_i32 *out_pitch_d10) {
    if (!out_roll_d10 || !out_pitch_d10) return 0;
    if (imu_inv != 0u || raw_roll_u32 >= 360u) return 0;
    if (raw_pitch_i32 < -180 || raw_pitch_i32 > 180) return 0;
    cv_i32 rdeg = (raw_roll_u32 > 180u) ? ((cv_i32)raw_roll_u32 - 360) : (cv_i32)raw_roll_u32;
    cv_i32 pdeg = raw_pitch_i32;
    if (pdeg > 90)  pdeg = 90;
    if (pdeg < -90) pdeg = -90;
    *out_roll_d10  = rdeg * 10;
    *out_pitch_d10 = pdeg * 10;
    return 1;
}

static inline cv_u32 vitals_level_classify(cv_i32 roll_deg10, cv_i32 pitch_deg10) {
    cv_i32 ar = (roll_deg10  < 0) ? -roll_deg10  : roll_deg10;
    cv_i32 ap = (pitch_deg10 < 0) ? -pitch_deg10 : pitch_deg10;
    if (ar <= VITALS_LVL_LOCK_D10  && ap <= VITALS_LVL_LOCK_D10)  return VITALS_LVL_LOCKED;
    if (ar <= VITALS_LVL_WHITE_D10 && ap <= VITALS_LVL_WHITE_D10) return VITALS_LVL_NEAR;
    return VITALS_LVL_TILTED;
}

static inline int vitals_is_low_batt(const vitals_sample_t *s) {
    if (!s) return 0;
    if (s->batt_pct > 0u && s->batt_pct < VITALS_LOW_BATT_PCT) return 1;
    if (s->batt_pct == 0u && s->batt_mv >= 3000u && s->batt_mv < VITALS_LOW_BATT_MV) return 1;
    return 0;
}

static inline int vitals_is_thermal_alert(const vitals_sample_t *s) {
    if (!s) return 0;
    if (s->sony_temp_warn != 0u || s->shield_active != 0u) return 1;
    if (s->temp_dc != VITALS_TEMP_INVALID_DC && s->temp_dc >= VITALS_SHIELD_ON_DC) return 1;
    return 0;
}

/* Non-critical REC telemetry gently dims/tucks while rolling unless batt < 15% or temp >= 48C! */
static inline int vitals_should_rec_dim(const vitals_sample_t *s) {
    if (!s || s->rec_active == 0u) return 0;
    if (vitals_is_low_batt(s) || vitals_is_thermal_alert(s)) return 0;
    return 1;
}

/* =========================================================================
 * 5. Black-Box CSV Row & Privacy-Redacted JSON Report Formatters (0 PII!)
 * ========================================================================= */
static inline cv_u32 vitals_format_csv_row(char *out, cv_u32 cap, const vitals_sample_t *s) {
    if (!out || !s || cap < 64u) return 0u;
    cv_u32 p = 0u;
    out[0] = '\0';
    p = cv_append_u32(out, p, cap, s->elapsed_s);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_fixed1(out, p, cap, (s->temp_dc == VITALS_TEMP_INVALID_DC) ? 0 : s->temp_dc, 0);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_i32(out, p, cap, s->trend_dc_min);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_u32(out, p, cap, s->batt_mv);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_u32(out, p, cap, s->batt_pct);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_u32(out, p, cap, s->sd_free_mb);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_u32(out, p, cap, s->est_rec_min);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_i32(out, p, cap, s->roll_deg10);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_i32(out, p, cap, s->pitch_deg10);
    p = cv_append_ch(out, p, cap, ',');
    p = cv_append_u32(out, p, cap, s->shield_active ? 1u : 0u);
    p = cv_append_ch(out, p, cap, '\n');
    return p;
}

static inline cv_u32 vitals_format_report_json(char *out, cv_u32 cap,
                                               const vitals_session_t *sess,
                                               const vitals_sample_t *last) {
    if (!out || !sess || !last || cap < 256u) return 0u;
    cv_i32 avg_dc = 0;
    if (sess->samples > 0u) {
        cv_i64 n = (cv_i64)sess->samples;
        if (sess->sum_temp_dc >= 0) avg_dc = (cv_i32)((sess->sum_temp_dc + (n >> 1)) / n);
        else                        avg_dc = (cv_i32)((sess->sum_temp_dc - (n >> 1)) / n);
    }
    cv_u32 dur_s = (sess->last_elapsed_s >= sess->start_elapsed_s)
                   ? (sess->last_elapsed_s - sess->start_elapsed_s) : 0u;
    cv_i32 batt_drop = (sess->batt_start_mv >= sess->batt_end_mv && sess->batt_end_mv > 0u)
                       ? (cv_i32)(sess->batt_start_mv - sess->batt_end_mv) : 0;
    cv_i32 peak_dc = (sess->peak_temp_dc == VITALS_TEMP_INVALID_DC) ? 0 : sess->peak_temp_dc;
    cv_i32 min_dc  = (sess->min_temp_dc  == VITALS_TEMP_INVALID_DC) ? 0 : sess->min_temp_dc;

    cv_u32 p = 0u;
    out[0] = '\0';
    p = cv_append_str(out, p, cap, "{\n  \"schema\": \"a7cii.vitals.v1\",\n");
    p = cv_append_str(out, p, cap, "  \"camera\": \"ILCE-7CM2\",\n");
    p = cv_append_str(out, p, cap, "  \"firmware\": \"2.01\",\n");
    p = cv_append_str(out, p, cap, "  \"privacy_redacted\": true,\n");
    p = cv_append_str(out, p, cap, "  \"samples\": ");
    p = cv_append_u32(out, p, cap, sess->samples);
    p = cv_append_str(out, p, cap, ",\n  \"duration_s\": ");
    p = cv_append_u32(out, p, cap, dur_s);
    p = cv_append_str(out, p, cap, ",\n  \"peak_temp_c\": ");
    p = cv_append_fixed1(out, p, cap, peak_dc, 0);
    p = cv_append_str(out, p, cap, ",\n  \"min_temp_c\": ");
    p = cv_append_fixed1(out, p, cap, min_dc, 0);
    p = cv_append_str(out, p, cap, ",\n  \"avg_temp_c\": ");
    p = cv_append_fixed1(out, p, cap, avg_dc, 0);
    p = cv_append_str(out, p, cap, ",\n  \"shield_engage_c\": 48.0,\n");
    p = cv_append_str(out, p, cap, "  \"shield_release_c\": 45.0,\n");
    p = cv_append_str(out, p, cap, "  \"shield_triggers\": ");
    p = cv_append_u32(out, p, cap, sess->shield_triggers);
    p = cv_append_str(out, p, cap, ",\n  \"shield_active\": ");
    p = cv_append_str(out, p, cap, sess->shield_active ? "true" : "false");
    p = cv_append_str(out, p, cap, ",\n  \"batt_start_mv\": ");
    p = cv_append_u32(out, p, cap, sess->batt_start_mv);
    p = cv_append_str(out, p, cap, ",\n  \"batt_end_mv\": ");
    p = cv_append_u32(out, p, cap, sess->batt_end_mv);
    p = cv_append_str(out, p, cap, ",\n  \"batt_drop_mv\": ");
    p = cv_append_i32(out, p, cap, batt_drop);
    p = cv_append_str(out, p, cap, ",\n  \"batt_pct\": ");
    p = cv_append_u32(out, p, cap, last->batt_pct);
    p = cv_append_str(out, p, cap, ",\n  \"sd_free_mb\": ");
    p = cv_append_u32(out, p, cap, last->sd_free_mb);
    p = cv_append_str(out, p, cap, ",\n  \"bitrate_mbps\": ");
    p = cv_append_u32(out, p, cap, last->bitrate_mbps);
    p = cv_append_str(out, p, cap, ",\n  \"est_rec_min\": ");
    p = cv_append_u32(out, p, cap, last->est_rec_min);
    p = cv_append_str(out, p, cap, ",\n  \"last_roll_deg10\": ");
    p = cv_append_i32(out, p, cap, last->roll_deg10);
    p = cv_append_str(out, p, cap, ",\n  \"last_pitch_deg10\": ");
    p = cv_append_i32(out, p, cap, last->pitch_deg10);
    p = cv_append_str(out, p, cap, ",\n  \"thermal_diag\": {\n    \"temp_src\": ");
    p = cv_append_u32(out, p, cap, last->temp_src);
    p = cv_append_str(out, p, cap, ", \"sony_warn\": ");
    p = cv_append_u32(out, p, cap, last->sony_temp_warn);
    p = cv_append_str(out, p, cap, ", \"appfw_box_state\": ");
    p = cv_append_u32(out, p, cap, last->diag_appfw_box_state);
    p = cv_append_str(out, p, cap, ", \"appfw_batt_state\": ");
    p = cv_append_u32(out, p, cap, last->diag_appfw_batt_state);
    p = cv_append_str(out, p, cap, ", \"upm_box_raw\": ");
    p = cv_append_u32(out, p, cap, (cv_u32)last->diag_upm_box_raw);
    p = cv_append_str(out, p, cap, ", \"upm_alert_box\": ");
    p = cv_append_u32(out, p, cap, (cv_u32)last->diag_upm_alert_box);
    p = cv_append_str(out, p, cap, ", \"upm_alert_batt\": ");
    p = cv_append_u32(out, p, cap, (cv_u32)last->diag_upm_alert_batt);
    p = cv_append_str(out, p, cap, ", \"upm_w1\": [");
    for (cv_u32 k = 0u; k < 6u; k++) {
        if (k > 0u) p = cv_append_ch(out, p, cap, ',');
        p = cv_append_u32(out, p, cap, (cv_u32)last->diag_upm_w1[k]);
    }
    p = cv_append_str(out, p, cap, "]\n  }\n}\n");
    return p;
}

/* =========================================================================
 * 6. Compact Vitals HUD Pill & 2-Axis Level Text Formatters
 * ========================================================================= */
/* Example: "39.4C > \xC2\xB7 7.84V \xC2\xB7 74M \xC2\xB7 SD 412M @ 200M" */
static inline cv_u32 vitals_format_hud_pill(char *out, cv_u32 cap, const vitals_sample_t *s, cv_u32 is_blackbox) {
    if (!out || !s || cap < 48u) return 0u;
    cv_u32 p = 0u;
    out[0] = '\0';
    int low_b   = vitals_is_low_batt(s);
    int dim_rec = vitals_should_rec_dim(s);

    /* Subtle REC-tucked format when rolling nominally (zero distraction!) */
    if (dim_rec) {
        if (is_blackbox) {
            p = cv_append_str(out, p, cap, "LOG \xC2\xB7 ");
        }
        if (s->temp_dc != VITALS_TEMP_INVALID_DC) {
            p = cv_append_fixed1(out, p, cap, s->temp_dc, 0);
            p = cv_append_ch(out, p, cap, 'C');
        } else {
            p = cv_append_str(out, p, cap, "--.-C");
        }
        p = cv_append_str(out, p, cap, " \xC2\xB7 ");
        if (s->batt_pct > 0u) {
            p = cv_append_u32(out, p, cap, s->batt_pct);
            p = cv_append_ch(out, p, cap, '%');
        } else if (s->batt_mv >= 3000u && s->batt_mv <= 25000u) {
            p = cv_append_volts2(out, p, cap, s->batt_mv);
            p = cv_append_ch(out, p, cap, 'V');
        } else {
            p = cv_append_str(out, p, cap, "--%");
        }
        p = cv_append_str(out, p, cap, " \xC2\xB7 SD ");
        p = cv_append_u32(out, p, cap, s->est_rec_min);
        p = cv_append_ch(out, p, cap, 'M');
        return p;
    }

    if (s->shield_active) {
        p = cv_append_str(out, p, cap, "SHIELD \xC2\xB7 ");
    } else if (low_b) {
        p = cv_append_str(out, p, cap, "LOW BATT \xC2\xB7 ");
    } else if (is_blackbox) {
        p = cv_append_str(out, p, cap, "LOG \xC2\xB7 ");
    }
    if (s->temp_dc != VITALS_TEMP_INVALID_DC) {
        p = cv_append_fixed1(out, p, cap, s->temp_dc, 0);
        p = cv_append_ch(out, p, cap, 'C');
        p = cv_append_ch(out, p, cap, ' ');
        if (s->trend_dir > 0)      p = cv_append_ch(out, p, cap, '^'); /* up arrow glyph */
        else if (s->trend_dir < 0) p = cv_append_ch(out, p, cap, '~'); /* down arrow glyph */
        else                       p = cv_append_ch(out, p, cap, '>'); /* steady right arrow glyph */
        if (s->trend_dir > 0 && s->eta_warn_min != VITALS_ETA_NONE && s->eta_warn_min <= 180u) {
            p = cv_append_ch(out, p, cap, ' ');
            p = cv_append_u32(out, p, cap, s->eta_warn_min);
            p = cv_append_ch(out, p, cap, 'M');
        }
    } else if (s->sony_temp_warn != 0u) {
        p = cv_append_str(out, p, cap, (s->sony_temp_warn >= 2u) ? "HOT?! --.-C" : "HEAT? --.-C");
    } else {
        p = cv_append_str(out, p, cap, "--.-C >");
    }

    p = cv_append_str(out, p, cap, " \xC2\xB7 ");
    if (s->batt_mv >= 3000u && s->batt_mv <= 25000u) {
        p = cv_append_volts2(out, p, cap, s->batt_mv);
        p = cv_append_str(out, p, cap, "V \xC2\xB7 ");
        p = cv_append_u32(out, p, cap, s->batt_est_min);
        p = cv_append_ch(out, p, cap, 'M');
    } else if (s->batt_pct > 0u || s->batt_est_min > 0u) {
        p = cv_append_u32(out, p, cap, s->batt_pct);
        p = cv_append_str(out, p, cap, "% \xC2\xB7 ");
        p = cv_append_u32(out, p, cap, s->batt_est_min);
        p = cv_append_ch(out, p, cap, 'M');
    } else {
        p = cv_append_str(out, p, cap, "--V \xC2\xB7 --M");
    }

    p = cv_append_str(out, p, cap, " \xC2\xB7 SD ");
    p = cv_append_u32(out, p, cap, s->est_rec_min);
    p = cv_append_str(out, p, cap, "M");
    if (!s->shield_active && !low_b) {
        p = cv_append_str(out, p, cap, " @ ");
        p = cv_append_u32(out, p, cap, s->bitrate_mbps ? s->bitrate_mbps : 200u);
        p = cv_append_ch(out, p, cap, 'M');
    }
    return p;
}

/* Example: "R+0.2` P-0.4` \xC2\xB7 LOCK" (where '`' renders degree glyph, '\xC2\xB7' renders middot) */
static inline cv_u32 vitals_format_level_text(char *out, cv_u32 cap, cv_i32 roll_d10, cv_i32 pitch_d10) {
    if (!out || cap < 24u) return 0u;
    cv_u32 p = 0u;
    out[0] = '\0';
    p = cv_append_ch(out, p, cap, 'R');
    p = cv_append_fixed1(out, p, cap, roll_d10, 1);
    p = cv_append_ch(out, p, cap, '`'); /* degree glyph */
    p = cv_append_str(out, p, cap, " P");
    p = cv_append_fixed1(out, p, cap, pitch_d10, 1);
    p = cv_append_ch(out, p, cap, '`');
    if (vitals_level_classify(roll_d10, pitch_d10) == VITALS_LVL_LOCKED) {
        p = cv_append_str(out, p, cap, " \xC2\xB7 LOCK");
    }
    return p;
}

/* =========================================================================
 * 7. Compact 5x7 Font & Porter-Duff UNDER OffBitmap Renderer (0 FP!)
 * ========================================================================= */
/* 52-glyph 5x7 font including degree ('`'), middle-dot ('*'), '@', arrows ('^' up, '>' right, '~' down), '?' */
static const cv_u8 k_vitals_font5x7[52][7] = {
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
    { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }, /* 41: '+' */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 42: '*' middle dot */
    { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, /* 43: '%' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* 44: '!' */
    { 0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E }, /* 45: '@' */
    { 0x06, 0x09, 0x06, 0x00, 0x00, 0x00, 0x00 }, /* 46: '`' degree sign */
    { 0x04, 0x0E, 0x15, 0x04, 0x04, 0x04, 0x04 }, /* 47: '^' up arrow (rising) */
    { 0x00, 0x04, 0x02, 0x1F, 0x02, 0x04, 0x00 }, /* 48: '>' right arrow (steady) */
    { 0x04, 0x04, 0x04, 0x04, 0x15, 0x0E, 0x04 }, /* 49: '~' down arrow (cooling) */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 50: '|' */
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 }  /* 51: '?' */
};

static inline cv_u32 vitals_glyph_idx(char ch) {
    cv_u8 c = (cv_u8)ch;
    if (c >= (cv_u8)'0' && c <= (cv_u8)'9') return 1u + (cv_u32)(c - (cv_u8)'0');
    if (c >= (cv_u8)'A' && c <= (cv_u8)'Z') return 11u + (cv_u32)(c - (cv_u8)'A');
    if (c >= (cv_u8)'a' && c <= (cv_u8)'z') return 11u + (cv_u32)(c - (cv_u8)'a');
    if (c == (cv_u8)'.') return 37u;
    if (c == (cv_u8)':') return 38u;
    if (c == (cv_u8)'/') return 39u;
    if (c == (cv_u8)'-') return 40u;
    if (c == (cv_u8)'+') return 41u;
    if (c == (cv_u8)'*' || c == 0xB7u) return 42u;
    if (c == (cv_u8)'%') return 43u;
    if (c == (cv_u8)'!') return 44u;
    if (c == (cv_u8)'@') return 45u;
    if (c == (cv_u8)'`' || c == 0xB0u) return 46u;
    if (c == (cv_u8)'^') return 47u;
    if (c == (cv_u8)'>') return 48u;
    if (c == (cv_u8)'~') return 49u;
    if (c == (cv_u8)'|') return 50u;
    if (c == (cv_u8)'?') return 51u;
    return 0u;
}

static inline cv_u32 vitals_next_glyph(const char *s, cv_u32 *pos) {
    cv_u8 c = (cv_u8)s[*pos];
    if (c == 0u) return 0xFFFFFFFFu;
    (*pos)++;
    if (c == 0xC2u) {
        cv_u8 n = (cv_u8)s[*pos];
        if (n == 0xB7u) { (*pos)++; return 42u; } /* UTF-8 middot */
        if (n == 0xB0u) { (*pos)++; return 46u; } /* UTF-8 degree */
        if (n != 0u) (*pos)++;
        return 0u;
    }
    return vitals_glyph_idx((char)c);
}

static inline cv_u16 vitals_under_rgba4444(cv_u16 dst_hud, cv_u16 src_px) {
    cv_u32 sa = (cv_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    cv_u32 da = (cv_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud; /* NEVER corrupt opaque Sony HUD pixels! */
    cv_u32 sr = (cv_u32)((src_px >> 12u) & 0xFu);
    cv_u32 sg = (cv_u32)((src_px >>  8u) & 0xFu);
    cv_u32 sb = (cv_u32)((src_px >>  4u) & 0xFu);
    cv_u32 dr = (cv_u32)((dst_hud >> 12u) & 0xFu);
    cv_u32 dg = (cv_u32)((dst_hud >>  8u) & 0xFu);
    cv_u32 db = (cv_u32)((dst_hud >>  4u) & 0xFu);
    cv_u32 inv_da = 15u - da;
    cv_u32 out_a225 = da * 15u + sa * inv_da;
    if (out_a225 == 0u) return 0u;
    cv_u32 w_dst = da * 15u;
    cv_u32 w_src = sa * inv_da;
    cv_u32 half  = out_a225 >> 1u;
    cv_u32 or4 = (dr * w_dst + sr * w_src + half) / out_a225;
    cv_u32 og4 = (dg * w_dst + sg * w_src + half) / out_a225;
    cv_u32 ob4 = (db * w_dst + sb * w_src + half) / out_a225;
    cv_u32 oa4 = (out_a225 + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (cv_u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

static inline cv_u32 vitals_under_abgr8888(cv_u32 dst_hud, cv_u16 src_px) {
    cv_u32 sa4 = (cv_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    cv_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;
    cv_u32 sr = ((cv_u32)((src_px >> 12u) & 0xFu)) * 17u;
    cv_u32 sg = ((cv_u32)((src_px >>  8u) & 0xFu)) * 17u;
    cv_u32 sb = ((cv_u32)((src_px >>  4u) & 0xFu)) * 17u;
    cv_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    cv_u32 dr = dst_hud & 0xFFu;
    cv_u32 dg = (dst_hud >> 8u) & 0xFFu;
    cv_u32 db = (dst_hud >> 16u) & 0xFFu;
    cv_u32 inv_da = 255u - da;
    cv_u32 w_dst  = da * 255u;
    cv_u32 w_src  = sa * inv_da;
    cv_u32 out_a  = w_dst + w_src;
    if (out_a == 0u) return 0u;
    cv_u32 half = out_a >> 1u;
    cv_u32 or8 = (dr * w_dst + sr * w_src + half) / out_a;
    cv_u32 og8 = (dg * w_dst + sg * w_src + half) / out_a;
    cv_u32 ob8 = (db * w_dst + sb * w_src + half) / out_a;
    cv_u32 oa8 = (out_a + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static inline void vitals_put_px(void *dst, cv_u32 bw, cv_u32 bh, cv_u32 rowpx, cv_u32 fmt,
                                 cv_i32 x, cv_i32 y, cv_u16 px16) {
    if (x < 0 || y < 0 || (cv_u32)x >= bw || (cv_u32)y >= bh) return;
    /* Hard safe-band clamp: NEVER paint inside Sony top/bottom bars OR 3 px Crimson REC Tally!
     *   640x480 LCD : y in [51..428], x in [6..633] (3 px tally + 3 px corner arm clear)
     *   1024x768 EVF: y in [82..685], x in [12..1011] */
    cv_u32 top_lim  = (bh >= 700u) ? 82u : ((bh >= 460u) ? 51u : 24u);
    cv_u32 bot_lim  = (bh >= 700u) ? (bh - 82u) : ((bh >= 460u) ? (bh - 51u) : (bh - 24u));
    cv_u32 side_lim = (bw >= 960u) ? 12u : ((bw >= 600u) ? 6u : 3u);
    if ((cv_u32)y < top_lim || (cv_u32)y >= bot_lim) return;
    if ((cv_u32)x < side_lim || (cv_u32)x >= bw - side_lim) return;
    if (fmt == 1u) {
        cv_u16 *p = (cv_u16 *)dst + (cv_u32)y * rowpx + (cv_u32)x;
        *p = vitals_under_rgba4444(*p, px16);
    } else if (fmt == 2u) {
        cv_u32 *p = (cv_u32 *)dst + (cv_u32)y * rowpx + (cv_u32)x;
        *p = vitals_under_abgr8888(*p, px16);
    }
}

/* Draw single-pass translucent glass pill with 3 px left accent bar & crisp 5x7 text strictly UNDER Sony HUD */
static inline void vitals_draw_pill(void *dst, cv_u32 bw, cv_u32 bh, cv_u32 rowpx, cv_u32 fmt,
                                    cv_u32 py0, cv_u32 pill_h, const char *text,
                                    cv_u16 accent16, cv_u16 glass16, cv_u16 text16) {
    if (!dst || !text || text[0] == '\0') return;
    cv_u8 g_idx[80];
    cv_u32 ng = 0u, pos = 0u;
    while (ng < 80u) {
        cv_u32 gi = vitals_next_glyph(text, &pos);
        if (gi == 0xFFFFFFFFu) break;
        g_idx[ng++] = (cv_u8)(gi < 52u ? gi : 0u);
    }
    if (ng == 0u) return;

    cv_u32 text_w = ng * 6u - 1u;
    cv_u32 pad_x  = 11u;
    cv_u32 pill_w = text_w + 2u * pad_x;
    if (pill_w > bw - 16u) pill_w = bw - 16u;
    cv_u32 px0 = (bw - pill_w) / 2u;
    cv_u32 gx0 = px0 + pad_x;
    cv_u32 gy0 = py0 + (pill_h - 7u) / 2u;

    for (cv_u32 dy = 0u; dy < pill_h; dy++) {
        cv_u32 y = py0 + dy;
        for (cv_u32 dx = 0u; dx < pill_w; dx++) {
            if ((dy == 0u || dy == pill_h - 1u) && (dx == 0u || dx == pill_w - 1u)) continue;
            cv_u32 x = px0 + dx;
            int is_border = (dy == 0u || dy == pill_h - 1u || dx == 0u || dx == pill_w - 1u);
            cv_u16 col = is_border ? accent16 : glass16;
            if (!is_border && dx <= 3u) {
                col = accent16;
            } else if (!is_border && y >= gy0 && y < gy0 + 7u && x >= gx0) {
                cv_u32 rx = x - gx0;
                cv_u32 gi = rx / 6u;
                cv_u32 gc = rx % 6u;
                if (gi < ng && gc < 5u) {
                    if ((k_vitals_font5x7[g_idx[gi]][y - gy0] & (0x10u >> gc)) != 0u) {
                        col = text16;
                    }
                }
            }
            vitals_put_px(dst, bw, bh, rowpx, fmt, (cv_i32)x, (cv_i32)y, col);
        }
    }
}

/* Render Zero-Overlap Vitals HUD strip:
 *   - 640x480 LCD : y = 330..351 (strictly ABOVE pro_audio_lab y=356, cine_fiz_cue y=374,
 *                   ibis_assist y=374, ghost_overlay spot pill y=396, focus_rack Zone C y=364,
 *                   REC Tally y=429..431 & Sony bottom bar y >= 432; clear of 16:9 & 2.39:1 bars!)
 *   - 1024x768 EVF: y = 548..569 (strictly above EVF peer compositors & bottom bar!)
 *   - Smart REC Dim/Tuck: gently dims/tucks non-critical telemetry while REC == 1,
 *     and surfaces full-contrast subtle-pulse alert if batt < 15% or temp >= 48C! */
static inline void vitals_draw_hud_pill_offbmp(void *dst, cv_u32 bw, cv_u32 bh, cv_u32 rowpx, cv_u32 fmt,
                                               const vitals_sample_t *s, cv_u32 is_blackbox) {
    if (!dst || !s || !s->valid || bw < 320u || bh < 240u || rowpx < bw) return;
    char txt[84];
    (void)vitals_format_hud_pill(txt, sizeof(txt), s, is_blackbox);

    int low_b    = vitals_is_low_batt(s);
    int crit_b   = (low_b && ((s->batt_pct > 0u && s->batt_pct < 10u) || (s->batt_pct == 0u && s->batt_mv < 6850u)));
    int crit_t   = (s->temp_dc >= VITALS_CRIT_DC || s->sony_temp_warn != 0u);
    int warn_t   = (s->shield_active != 0u || (s->temp_dc != VITALS_TEMP_INVALID_DC && s->temp_dc >= VITALS_SHIELD_ON_DC));
    int dim_rec  = vitals_should_rec_dim(s);
    int pulse_hi = ((s->seq & 1u) == 0u) ? 1 : 0;

    cv_u16 accent16 = 0x3CEFu; /* Crisp Cinema Cyan (#38BDF8) */
    cv_u16 glass16  = 0x111Cu; /* Translucent dark Leica glass */
    cv_u16 text16   = 0xFFFFu; /* Crisp white */

    if (crit_t || crit_b) {
        accent16 = pulse_hi ? 0xF35Fu : 0xC24Fu; /* Subtle Crimson alert pulse */
        glass16  = pulse_hi ? 0x201Du : 0x101Cu;
        text16   = 0xFFDFu;
    } else if (warn_t || low_b) {
        accent16 = pulse_hi ? 0xFA2Fu : 0xC81Fu; /* Subtle Warm Amber alert pulse */
        glass16  = pulse_hi ? 0x210Du : 0x110Cu;
    } else if (dim_rec) {
        accent16 = is_blackbox ? 0x2989u : 0x5679u; /* Gently dimmed slate/teal while rolling */
        glass16  = 0x1117u;                         /* Low-distraction translucent glass (A=7/15) */
        text16   = 0xCCCDu;                         /* Soft neutral light gray */
    } else if (is_blackbox) {
        accent16 = 0x1ECFu; /* Emerald Teal Black-Box active */
    }

    cv_u32 py0 = (bh >= 700u) ? (bh - 220u) : ((bh >= 460u) ? (bh - 150u) : (bh - 48u));
    cv_u32 ph  = dim_rec ? 20u : 22u;
    vitals_draw_pill(dst, bw, bh, rowpx, fmt, py0, ph, txt, accent16, glass16, text16);
}

static inline cv_i32 vitals_rshr14(cv_i32 v) {
    return (v >= 0) ? ((v + 8192) >> 14) : -(((-v) + 8192) >> 14);
}

/* Render Precision 2-Axis Roll/Pitch Artificial Horizon + ARRI/Leica True-Level Snap Glow (0 FP!):
 *   - |roll| <= 1.0 deg AND |pitch| <= 1.0 deg: Crisp Emerald Green (0x1ECF) + subtle end-cap ticks!
 *   - 1.1..5.0 deg: Crisp Neutral White (0xFFFF)
 *   - > 5.0 deg:    Warm Amber (0xFA2F) */
static inline void vitals_draw_cine_level_offbmp(void *dst, cv_u32 bw, cv_u32 bh, cv_u32 rowpx, cv_u32 fmt,
                                                 cv_i32 roll_deg10, cv_i32 pitch_deg10) {
    if (!dst || bw < 320u || bh < 240u || rowpx < bw) return;

    cv_u32 cls = vitals_level_classify(roll_deg10, pitch_deg10);
    cv_u16 col16    = (cls == VITALS_LVL_LOCKED) ? 0x1ECFu /* Crisp Emerald True-Level Snap */
                    : ((cls == VITALS_LVL_NEAR)  ? 0xFFFFu /* Crisp Neutral White 1.1..5.0 deg */
                                                 : 0xFA2Fu); /* Warm Amber > 5.0 deg */
    cv_u16 wing16   = (cls == VITALS_LVL_LOCKED) ? 0x1ECFu : 0xCCCDu;
    cv_u16 shadow16 = 0x000Bu;
    cv_u16 glass16  = 0x111Cu;

    cv_i32 cx = (cv_i32)(bw / 2u);
    cv_i32 cy = (cv_i32)(bh / 2u);

    /* 1. Fixed left & right horizon reference wings (at y = cy) */
    for (cv_i32 dx = 68; dx <= 94; dx++) {
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx - dx, cy - 1, shadow16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx - dx, cy,     wing16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx - dx, cy + 1, wing16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx - dx, cy + 2, shadow16);

        vitals_put_px(dst, bw, bh, rowpx, fmt, cx + dx, cy - 1, shadow16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx + dx, cy,     wing16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx + dx, cy + 1, wing16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx + dx, cy + 2, shadow16);
    }
    /* Crisp inner lock ticks on wings */
    for (cv_i32 dy = -5; dy <= 5; dy++) {
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx - 68, cy + dy, wing16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx + 68, cy + dy, wing16);
    }
    /* Subtle emerald end-cap ticks on outer wing tips when dead level (ARRI/Leica snap glow!) */
    if (cls == VITALS_LVL_LOCKED) {
        for (cv_i32 dy = -4; dy <= 5; dy++) {
            vitals_put_px(dst, bw, bh, rowpx, fmt, cx - 95, cy + dy, shadow16);
            vitals_put_px(dst, bw, bh, rowpx, fmt, cx - 94, cy + dy, 0x1ECFu);
            vitals_put_px(dst, bw, bh, rowpx, fmt, cx + 94, cy + dy, 0x1ECFu);
            vitals_put_px(dst, bw, bh, rowpx, fmt, cx + 95, cy + dy, shadow16);
        }
    }

    /* 2. Vertical pitch reference ticks at +/-5 deg (+/-10 px) & +/-10 deg (+/-20 px) */
    for (cv_i32 t = -2; t <= 2; t++) {
        if (t == 0) continue;
        cv_i32 ty = cy + t * 10;
        cv_i32 hw = (t == 1 || t == -1) ? 5 : 8;
        for (cv_i32 dx = -hw; dx <= hw; dx++) {
            vitals_put_px(dst, bw, bh, rowpx, fmt, cx + dx, ty, 0x999Au);
        }
    }

    /* 3. Rotated Roll/Pitch Artificial Horizon Bar (exact Q14 integer sin/cos, 0 FP!) */
    cv_i32 sin_q14 = 0, cos_q14 = 16384;
    vitals_sincos_deg10(roll_deg10, &sin_q14, &cos_q14);

    /* Pitch offset: 2 px per degree (= pitch_deg10 / 5), clamped to +/- 56 px */
    cv_i32 py_off = (pitch_deg10 >= 0) ? ((pitch_deg10 + 2) / 5) : ((pitch_deg10 - 2) / 5);
    if (py_off >  56) py_off =  56;
    if (py_off < -56) py_off = -56;
    cv_i32 hcy = cy + py_off;

    /* Draw rotating horizon segments [-62..-9] and [+9..+62] with crisp center gap & center tick */
    for (cv_i32 r = -62; r <= 62; r++) {
        if (r > -9 && r < 9) continue;
        cv_i32 rx = cx  + vitals_rshr14(r * cos_q14);
        cv_i32 ry = hcy + vitals_rshr14(r * sin_q14);
        vitals_put_px(dst, bw, bh, rowpx, fmt, rx, ry - 1, shadow16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, rx, ry,     col16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, rx, ry + 1, col16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, rx, ry + 2, shadow16);
    }

    /* Subtle rotating bar end-cap ticks at r = +/-62 when dead level (|roll| <= 1 deg & |pitch| <= 1 deg) */
    if (cls == VITALS_LVL_LOCKED) {
        for (cv_i32 sgn = -1; sgn <= 1; sgn += 2) {
            cv_i32 ex = cx  + vitals_rshr14((sgn * 62) * cos_q14);
            cv_i32 ey = hcy + vitals_rshr14((sgn * 62) * sin_q14);
            for (cv_i32 d = -4; d <= 5; d++) {
                vitals_put_px(dst, bw, bh, rowpx, fmt, ex, ey + d, 0x1ECFu);
                vitals_put_px(dst, bw, bh, rowpx, fmt, ex + sgn, ey + d, shadow16);
            }
        }
    }

    /* Static center target pip at (cx, cy) drawn first so Porter-Duff UNDER keeps bullseye white */
    vitals_put_px(dst, bw, bh, rowpx, fmt, cx, cy, 0xFFFFu);
    /* Crisp center pitch/roll alignment pip (7x7 cross at (cx, hcy)) */
    for (cv_i32 k = -3; k <= 3; k++) {
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx + k, hcy, col16);
        vitals_put_px(dst, bw, bh, rowpx, fmt, cx, hcy + k, col16);
    }

    /* 4. Numeric readout pill well above Vitals HUD strip (y = 302..321 LCD / 520..539 EVF) */
    char ltxt[40];
    (void)vitals_format_level_text(ltxt, sizeof(ltxt), roll_deg10, pitch_deg10);
    cv_u32 lpy = (bh >= 700u) ? (bh - 248u) : ((bh >= 460u) ? (bh - 178u) : (bh - 76u));
    vitals_draw_pill(dst, bw, bh, rowpx, fmt, lpy, 20u, ltxt, col16, glass16, 0xFFFFu);
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE31_CINEMA_VITALS_CORE_H */
