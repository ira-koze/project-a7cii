/*
 * digital_slate_core.h — Pure Freestanding Integer Core for Wave 24 Digital TC Slate
 *                        + Optical Clapboard Card Renderer + On-Set JSON Sidecar Formatter
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) & Host/QEMU AArch64 Unit Tests
 *
 * Strictly freestanding: 0 libc, 0 float/SIMD, 0 dynamic alloc, 0 NVRAM, 0 M4ROOT/DATABASE.BIN!
 */
#ifndef DIGITAL_SLATE_CORE_H
#define DIGITAL_SLATE_CORE_H

#ifndef SLATE_TYPES_DEFINED
#define SLATE_TYPES_DEFINED
typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef int                i32;
#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif
#endif

#define SLATE_ROW_OFF          0u
#define SLATE_ROW_CLAP_BEEP    1u
#define SLATE_ROW_AUTOLOG      2u
#define SLATE_ROW_NEXT_TAKE    3u
#define SLATE_ROW_NEXT_SCENE   4u
#define SLATE_ROW_NEXT_ROLL    5u
#define SLATE_ROW_DUMP_JSON    6u /* Backwards-compatible alias for Row 6 */
#define SLATE_ROW_FLAG_CLIP    6u /* Wave 54: 1-tap Clip Flag Cycle (KEEP/OK/NG) + JSON dump */
#define SLATE_ROW_SD_BENCH     7u
#define SLATE_NROWS            8u

/* Wave 54: Sony A1 II v3.00 Instant Clip Flagging (KEEP / OK / NG) constants */
#define SLATE_FLAG_NONE        0u
#define SLATE_FLAG_KEEP        1u
#define SLATE_FLAG_OK          2u
#define SLATE_FLAG_NG          3u
#define SLATE_CLIP_NAME_MAX    40u
#define SLATE_CSV_ROW_MAX      128u
#define SLATE_CSV_HEADER       "clip_name,rating,smpte_tc,scene,take,utc_epoch\n"
#define SLATE_CSV_HEADER_LEN   47u

#define SLATE_MAX_ROLL        99u
#define SLATE_MAX_SCENE       999u
#define SLATE_MAX_TAKE        999u
#define SLATE_STEM_MAX        32u
#define SLATE_JSON_MAX        896u
#define SLATE_PATH_MAX        128u

#define SLATE_BENCH_CHUNK_BYTES (256u * 1024u)
#define SLATE_BENCH_TOTAL_BYTES (8u * 1024u * 1024u)

#define SLATE_BEEP_ID_RECSTART 5u /* Verified Ver. 2.01 appFw 0x034c7d98 BEEP_ID_RECSTART */

/* Wave 31 UX Fix: 2.0 s readable optical clapboard hold + ~100 ms white sync clap flash @ 60 fps */
#define SLATE_CARD_HOLD_FRAMES  120u /* 2.0 s @ 60 fps (replaces legacy 2-frame / 33 ms instant blink!) */
#define SLATE_CARD_FLASH_FRAMES   6u /* ~100 ms @ 60 fps crisp white optical sync clap flash */

/* Verified Ver. 2.01 LiveView Screen ID bitmasks (LCD 3:2 + EVF 4:3; excludes Menu 0x2e1, Fn, Dialogs, Playback) */
#define SLATE_LCD_SID_MASK      0x00805A2Du
#define SLATE_EVF_SID_MASK      0x01002412u

/* Snapshot captured atomically on Clap / REC-Stop / Manual JSON Dump */
struct slate_snapshot {
    u32 roll;            /* 1..99 */
    u32 scene;           /* 1..999 */
    u32 take;            /* 1..999 */
    u32 slate_seq;       /* monotonic clap/dump counter */
    u32 beep_sync;       /* 1 if hardware speaker sync beep fired */
    u32 auto_log;        /* 1 if triggered by REC-stop auto-log */
    u32 rec_time_s;      /* elapsed movie rec seconds */
    u32 focal_mm;        /* normalized lens focal length (mm) */
    u32 aperture_x10;    /* normalized f-number * 10 (e.g. 28 = f/2.8) */
    u32 shutter_num;     /* shutter numerator (e.g. 1) */
    u32 shutter_den;     /* shutter denominator (e.g. 48 or 50) */
    u32 iso;             /* ISO value */
    u32 wb_k;            /* Kelvin white balance */
    u32 pp;              /* Picture Profile index */
    u32 log_shoot;       /* Flexible ISO / Log Shooting active */
    u32 apsc;            /* 1 = APS-C / S35 crop, 0 = Full-Frame */
    i32 temp_c;          /* CMOS imager temperature (C, appFw+0x7e82e90) */
    i32 board_c;         /* main board temperature (C, appFw+0x7e82eb0) */
    u32 hours_m;         /* camera operating hours meter (appFw+0x7e80880) */
    i32 pitch_x10;       /* body pitch * 10 deg (appFw+0x7e82758) */
    i32 roll_x10;        /* body roll * 10 deg (appFw+0x7e82720) */
    u8  tc_hh;           /* SMPTE TC hours (0..23) */
    u8  tc_mm;           /* SMPTE TC minutes (0..59) */
    u8  tc_ss;           /* SMPTE TC seconds (0..59) */
    u8  tc_ff;           /* SMPTE TC frames (0..59) */
    u8  tc_drop;         /* 1 if drop-frame ';' separator, 0 if ':' */
    u8  pad[3];
    char clip_stem[SLATE_STEM_MAX]; /* Strictly sanitized [A-Za-z0-9_-] */
};

/* --- Pure freestanding string / integer formatting helpers --- */
static inline u32 sl_append_ch(char *dst, u32 pos, u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static inline u32 sl_append_str(char *dst, u32 pos, u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline u32 sl_append_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12];
    u32 n = 0u;
    if (v == 0u) return sl_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = sl_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline u32 sl_append_i32(char *dst, u32 pos, u32 cap, i32 v) {
    if (v < 0) {
        pos = sl_append_ch(dst, pos, cap, '-');
        u32 mag = (u32)(-(v + 1)) + 1u;
        return sl_append_u32(dst, pos, cap, mag);
    }
    return sl_append_u32(dst, pos, cap, (u32)v);
}

static inline u32 sl_append_u2(char *dst, u32 pos, u32 cap, u32 v) {
    if (v > 99u) v %= 100u;
    pos = sl_append_ch(dst, pos, cap, (char)('0' + (v / 10u)));
    pos = sl_append_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

/* Cinema roll code: 1..26 -> 'A'..'Z', 27..99 -> "27".."99" */
static inline u32 sl_append_roll_code(char *dst, u32 pos, u32 cap, u32 roll) {
    if (roll >= 1u && roll <= 26u) {
        return sl_append_ch(dst, pos, cap, (char)('A' + (roll - 1u)));
    }
    return sl_append_u2(dst, pos, cap, roll);
}

/* Format concise cinema Roll / Scene / Take label: e.g. "ROLL A SC01 TK02" */
static inline u32 sl_format_rst_label(char *dst, u32 pos, u32 cap, u32 roll, u32 scene, u32 take) {
    pos = sl_append_str(dst, pos, cap, "ROLL ");
    pos = sl_append_roll_code(dst, pos, cap, roll);
    pos = sl_append_str(dst, pos, cap, " SC");
    pos = sl_append_u2(dst, pos, cap, scene);
    pos = sl_append_str(dst, pos, cap, " TK");
    pos = sl_append_u2(dst, pos, cap, take);
    return pos;
}

/* Lock-free Ver. 2.01 Shooting LiveView screen classifier & ScreenManager z-order resolver */
static inline u32 sl_is_liveview_sid(u32 sid) {
    if (sid < 32u) {
        return ((((SLATE_LCD_SID_MASK | SLATE_EVF_SID_MASK) >> sid) & 1u) != 0u) ? 1u : 0u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static inline u32 sl_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                            const volatile u64 *ctrl3,
                                            const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !sl_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !sl_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !sl_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

/* Decode raw Ver. 2.01 SMPTE TC words (appFw+0x7eec278) or fallback cleanly to rec_time_s.
 * Sony's TC RAM block stores either binary u8/u32 fields [hh, mm, ss, ff] or packed BCD u32
 * (0xHHMMSSFF). We validate ranges strictly and fall back to rec_time_s (00:MM:SS:00) if
 * zero/uninitialized so TC output is ALWAYS valid SMPTE 00:00:00:00..23:59:59:59. */
static inline void sl_decode_smpte_tc(u32 w0, u32 w1, u32 w2, u32 w3, u32 rec_time_s,
                                      u8 *out_hh, u8 *out_mm, u8 *out_ss, u8 *out_ff, u8 *out_drop) {
    u32 hh = 0u, mm = 0u, ss = 0u, ff = 0u;
    u8 drop = 0u;

    /* Pattern A: 4 separate u32 fields [hh, mm, ss, ff] (with optional non-zero check) */
    if (w0 <= 23u && w1 <= 59u && w2 <= 59u && w3 <= 59u && (w0 | w1 | w2 | w3) != 0u) {
        hh = w0; mm = w1; ss = w2; ff = w3;
    } else if (w0 != 0u) {
        /* Pattern B: packed bytes [hh, mm, ss, ff] or BCD 0xHHMMSSFF in w0 */
        u32 b0 = w0 & 0xFFu;
        u32 b1 = (w0 >> 8u) & 0xFFu;
        u32 b2 = (w0 >> 16u) & 0xFFu;
        u32 b3 = (w0 >> 24u) & 0xFFu;
        /* Check BCD nibbles (big-endian or little-endian) */
        u32 n0_hi = (b3 >> 4u), n0_lo = b3 & 0xFu;
        u32 n1_hi = (b2 >> 4u), n1_lo = b2 & 0xFu;
        u32 n2_hi = (b1 >> 4u), n2_lo = b1 & 0xFu;
        u32 n3_hi = (b0 >> 4u), n3_lo = b0 & 0xFu;
        int bcd_ok = (n0_hi <= 2u && n0_lo <= 9u && n1_hi <= 5u && n1_lo <= 9u &&
                      n2_hi <= 5u && n2_lo <= 9u && n3_hi <= 5u && n3_lo <= 9u);
        if (bcd_ok && (b3 <= 0x23u)) {
            hh = n0_hi * 10u + n0_lo;
            mm = n1_hi * 10u + n1_lo;
            ss = n2_hi * 10u + n2_lo;
            ff = n3_hi * 10u + n3_lo;
            if (hh > 23u || mm > 59u || ss > 59u || ff > 59u) {
                hh = mm = ss = ff = 0u;
            }
        } else if (b0 <= 23u && b1 <= 59u && b2 <= 59u && b3 <= 59u) {
            hh = b0; mm = b1; ss = b2; ff = b3;
        }
        if ((w1 & 1u) != 0u && w2 == 0u && w3 == 0u) drop = 1u;
    }

    if ((hh | mm | ss | ff) == 0u && rec_time_s > 0u) {
        u32 t = rec_time_s;
        hh = (t / 3600u) % 24u;
        mm = (t / 60u) % 60u;
        ss = t % 60u;
        ff = 0u;
    }

    *out_hh = (u8)hh;
    *out_mm = (u8)mm;
    *out_ss = (u8)ss;
    *out_ff = (u8)ff;
    *out_drop = drop;
}

static inline u32 sl_format_tc(char *dst, u32 pos, u32 cap, const struct slate_snapshot *s) {
    char sep = s->tc_drop ? ';' : ':';
    pos = sl_append_u2(dst, pos, cap, s->tc_hh);
    pos = sl_append_ch(dst, pos, cap, ':');
    pos = sl_append_u2(dst, pos, cap, s->tc_mm);
    pos = sl_append_ch(dst, pos, cap, ':');
    pos = sl_append_u2(dst, pos, cap, s->tc_ss);
    pos = sl_append_ch(dst, pos, cap, sep);
    pos = sl_append_u2(dst, pos, cap, s->tc_ff);
    return pos;
}

/* Strictly sanitize clip stem from INFRA_NOTIFY 0x1db (appFw+0x7f02768):
 * Accepts ASCII [A-Za-z0-9_-] only, strips directory/extension, blocks ".." or "/" traversal,
 * falls back cleanly to "R01_S01_T01" if empty/invalid. */
static inline void sl_sanitize_clip_stem(const char *raw, u32 raw_max,
                                         u32 roll, u32 scene, u32 take,
                                         char out[SLATE_STEM_MAX]) {
    u32 start = 0u, end = 0u;
    if (raw && raw_max > 0u) {
        /* Scan until NUL or raw_max, tracking last path separator */
        for (u32 i = 0u; i < raw_max; i++) {
            char c = raw[i];
            if (c == '\0') break;
            if (c == '/' || c == '\\') {
                start = i + 1u;
            }
            end = i + 1u;
        }
        /* Strip trailing extension (e.g. ".MP4") */
        u32 dot = end;
        for (u32 i = start; i < end; i++) {
            if (raw[i] == '.') { dot = i; break; }
        }
        end = dot;
    }

    u32 p = 0u;
    for (u32 i = start; i < end && p + 1u < SLATE_STEM_MAX; i++) {
        char c = raw[i];
        int ok = ((c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') ||
                  c == '_' || c == '-');
        if (ok) {
            out[p++] = c;
        }
    }
    out[p] = '\0';

    /* Reject empty or leading-dash/all-dash stems -> deterministic Roll/Scene/Take fallback */
    int has_alnum = 0;
    for (u32 i = 0u; i < p; i++) {
        char c = out[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            has_alnum = 1;
            break;
        }
    }
    if (!has_alnum) {
        u32 fp = 0u;
        fp = sl_append_ch(out, fp, SLATE_STEM_MAX, 'R');
        fp = sl_append_u2(out, fp, SLATE_STEM_MAX, roll);
        fp = sl_append_str(out, fp, SLATE_STEM_MAX, "_S");
        fp = sl_append_u2(out, fp, SLATE_STEM_MAX, scene);
        fp = sl_append_str(out, fp, SLATE_STEM_MAX, "_T");
        fp = sl_append_u2(out, fp, SLATE_STEM_MAX, take);
        out[fp] = '\0';
    }
}

/* Format isolated sidecar path: "<base_dir>/<CLIP_STEM>_SLATE.JSON" (0 M4ROOT/DATABASE.BIN touches!) */
static inline u32 sl_format_sidecar_path(char out[SLATE_PATH_MAX], const char *base_dir,
                                         const struct slate_snapshot *s) {
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, SLATE_PATH_MAX, base_dir);
    p = sl_append_ch(out, p, SLATE_PATH_MAX, '/');
    p = sl_append_str(out, p, SLATE_PATH_MAX, s->clip_stem);
    p = sl_append_str(out, p, SLATE_PATH_MAX, "_SLATE.JSON");
    return p;
}

/* Format isolated SD benchmark file path: "<base_dir>/BENCH.TMP" (0 M4ROOT/DATABASE.BIN touches!) */
static inline u32 sl_format_bench_path(char out[SLATE_PATH_MAX], const char *base_dir) {
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, SLATE_PATH_MAX, base_dir);
    p = sl_append_str(out, p, SLATE_PATH_MAX, "/BENCH.TMP");
    return p;
}

/* Compute exact sequential write throughput in decimal MB/s (10^6 B/s) and Mbps (MB/s * 8) */
static inline void sl_calc_bench_rates(u64 bytes_written, u64 elapsed_ns,
                                       u32 *out_mb_s, u32 *out_mbps) {
    if (elapsed_ns < 1000ULL) elapsed_ns = 1000ULL;
    u64 mb_s = (bytes_written * 1000ULL + (elapsed_ns >> 1u)) / elapsed_ns;
    u64 mbps = (bytes_written * 8000ULL + (elapsed_ns >> 1u)) / elapsed_ns;
    if (mb_s > 99999ULL) mb_s = 99999ULL;
    if (mbps > 999999ULL) mbps = 999999ULL;
    if (out_mb_s) *out_mb_s = (u32)mb_s;
    if (out_mbps) *out_mbps = (u32)mbps;
}

/* Classify bitrate tier and format crisp UXMB toast: "SD 142MB/S (1136M) * 5.7K 300M OK" */
static inline u32 sl_format_bench_toast(char out[48], u32 mb_s, u32 mbps, u32 *out_accent) {
    const char *tier;
    u32 accent;
    if (mbps >= 300u) {
        tier = "5.7K 300M OK";
        accent = 1u; /* UX_ACCENT_TEAL */
    } else if (mbps >= 200u) {
        tier = "4K PRO OK";
        accent = 2u; /* UX_ACCENT_CYAN */
    } else if (mbps >= 100u) {
        tier = "4K STD OK";
        accent = 0u; /* UX_ACCENT_GOLD */
    } else {
        tier = "SLOW CARD";
        accent = 3u; /* UX_ACCENT_WARN */
    }
    if (out_accent) *out_accent = accent;
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, 48u, "SD ");
    p = sl_append_u32(out, p, 48u, mb_s);
    p = sl_append_str(out, p, 48u, "MB/S (");
    p = sl_append_u32(out, p, 48u, mbps);
    p = sl_append_str(out, p, 48u, "M) * ");
    p = sl_append_str(out, p, 48u, tier);
    out[p] = '\0';
    return p;
}

/* Format deterministic, valid RFC-8259 JSON sidecar (~520-660 B) */
static inline u32 sl_format_json(char out[SLATE_JSON_MAX], const struct slate_snapshot *s) {
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, SLATE_JSON_MAX, "{\n  \"schema\": \"a7cii.slate.v1\",\n");
    p = sl_append_str(out, p, SLATE_JSON_MAX, "  \"camera\": \"ILCE-7CM2\",\n");
    p = sl_append_str(out, p, SLATE_JSON_MAX, "  \"firmware\": \"2.01\",\n");
    p = sl_append_str(out, p, SLATE_JSON_MAX, "  \"clip\": \"");
    p = sl_append_str(out, p, SLATE_JSON_MAX, s->clip_stem);
    p = sl_append_str(out, p, SLATE_JSON_MAX, "\",\n  \"roll\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->roll);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"scene\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->scene);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"take\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->take);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"tc\": \"");
    p = sl_format_tc(out, p, SLATE_JSON_MAX, s);
    p = sl_append_str(out, p, SLATE_JSON_MAX, "\",\n  \"rec_time_s\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->rec_time_s);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"focal_mm\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->focal_mm);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"aperture_x10\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->aperture_x10);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"shutter\": \"");
    if (s->shutter_num > 0u && s->shutter_den > 0u) {
        p = sl_append_u32(out, p, SLATE_JSON_MAX, s->shutter_num);
        p = sl_append_ch(out, p, SLATE_JSON_MAX, '/');
        p = sl_append_u32(out, p, SLATE_JSON_MAX, s->shutter_den);
    } else {
        p = sl_append_str(out, p, SLATE_JSON_MAX, "AUTO");
    }
    p = sl_append_str(out, p, SLATE_JSON_MAX, "\",\n  \"iso\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->iso);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"wb_k\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->wb_k);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"picture_profile\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->pp);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"log_shooting\": ");
    p = sl_append_str(out, p, SLATE_JSON_MAX, s->log_shoot ? "true" : "false");
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"crop\": \"");
    p = sl_append_str(out, p, SLATE_JSON_MAX, s->apsc ? "APSC" : "FF");
    p = sl_append_str(out, p, SLATE_JSON_MAX, "\",\n  \"cmos_c\": ");
    p = sl_append_i32(out, p, SLATE_JSON_MAX, s->temp_c);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"board_c\": ");
    p = sl_append_i32(out, p, SLATE_JSON_MAX, s->board_c);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"hours_m\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->hours_m);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"pitch_x10\": ");
    p = sl_append_i32(out, p, SLATE_JSON_MAX, s->pitch_x10);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"roll_x10\": ");
    p = sl_append_i32(out, p, SLATE_JSON_MAX, s->roll_x10);
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"beep_sync\": ");
    p = sl_append_str(out, p, SLATE_JSON_MAX, s->beep_sync ? "true" : "false");
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"auto_log\": ");
    p = sl_append_str(out, p, SLATE_JSON_MAX, s->auto_log ? "true" : "false");
    p = sl_append_str(out, p, SLATE_JSON_MAX, ",\n  \"slate_seq\": ");
    p = sl_append_u32(out, p, SLATE_JSON_MAX, s->slate_seq);
    p = sl_append_str(out, p, SLATE_JSON_MAX, "\n}\n");
    return p;
}

/* Compact 5x7 uppercase + digit + punctuation bitmap glyph lookup (35 bits packed in 7 u8 rows) */
static inline void sl_glyph_5x7(char c, u8 rows[7]) {
    if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
    static const u8 d0[7] = { 0x0E,0x11,0x13,0x15,0x19,0x11,0x0E };
    static const u8 d1[7] = { 0x04,0x0C,0x04,0x04,0x04,0x04,0x0E };
    static const u8 d2[7] = { 0x0E,0x11,0x01,0x06,0x08,0x10,0x1F };
    static const u8 d3[7] = { 0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E };
    static const u8 d4[7] = { 0x02,0x06,0x0A,0x12,0x1F,0x02,0x02 };
    static const u8 d5[7] = { 0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E };
    static const u8 d6[7] = { 0x06,0x08,0x10,0x1E,0x11,0x11,0x0E };
    static const u8 d7[7] = { 0x1F,0x01,0x02,0x04,0x08,0x08,0x08 };
    static const u8 d8[7] = { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E };
    static const u8 d9[7] = { 0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C };
    static const u8 gA[7] = { 0x0E,0x11,0x11,0x1F,0x11,0x11,0x11 };
    static const u8 gB[7] = { 0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E };
    static const u8 gC[7] = { 0x0E,0x11,0x10,0x10,0x10,0x11,0x0E };
    static const u8 gD[7] = { 0x1E,0x11,0x11,0x11,0x11,0x11,0x1E };
    static const u8 gE[7] = { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F };
    static const u8 gF[7] = { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x10 };
    static const u8 gG[7] = { 0x0E,0x11,0x10,0x17,0x11,0x11,0x0F };
    static const u8 gH[7] = { 0x11,0x11,0x11,0x1F,0x11,0x11,0x11 };
    static const u8 gI[7] = { 0x0E,0x04,0x04,0x04,0x04,0x04,0x0E };
    static const u8 gJ[7] = { 0x07,0x02,0x02,0x02,0x12,0x12,0x0C };
    static const u8 gK[7] = { 0x11,0x12,0x14,0x18,0x14,0x12,0x11 };
    static const u8 gL[7] = { 0x10,0x10,0x10,0x10,0x10,0x10,0x1F };
    static const u8 gM[7] = { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 };
    static const u8 gN[7] = { 0x11,0x19,0x15,0x13,0x11,0x11,0x11 };
    static const u8 gO[7] = { 0x0E,0x11,0x11,0x11,0x11,0x11,0x0E };
    static const u8 gP[7] = { 0x1E,0x11,0x11,0x1E,0x10,0x10,0x10 };
    static const u8 gQ[7] = { 0x0E,0x11,0x11,0x11,0x15,0x12,0x0D };
    static const u8 gR[7] = { 0x1E,0x11,0x11,0x1E,0x14,0x12,0x11 };
    static const u8 gS[7] = { 0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E };
    static const u8 gT[7] = { 0x1F,0x04,0x04,0x04,0x04,0x04,0x04 };
    static const u8 gU[7] = { 0x11,0x11,0x11,0x11,0x11,0x11,0x0E };
    static const u8 gV[7] = { 0x11,0x11,0x11,0x11,0x11,0x0A,0x04 };
    static const u8 gW[7] = { 0x11,0x11,0x11,0x15,0x15,0x1B,0x11 };
    static const u8 gX[7] = { 0x11,0x11,0x0A,0x04,0x0A,0x11,0x11 };
    static const u8 gY[7] = { 0x11,0x11,0x0A,0x04,0x04,0x04,0x04 };
    static const u8 gZ[7] = { 0x1F,0x01,0x02,0x04,0x08,0x10,0x1F };
    static const u8 gCol[7]= { 0x00,0x04,0x04,0x00,0x04,0x04,0x00 };
    static const u8 gSem[7]= { 0x00,0x04,0x04,0x00,0x04,0x04,0x08 };
    static const u8 gDot[7]= { 0x00,0x00,0x00,0x00,0x00,0x0C,0x0C };
    static const u8 gSl[7] = { 0x01,0x02,0x02,0x04,0x08,0x08,0x10 };
    static const u8 gHy[7] = { 0x00,0x00,0x00,0x1F,0x00,0x00,0x00 };
    static const u8 gUs[7] = { 0x00,0x00,0x00,0x00,0x00,0x00,0x1F };
    static const u8 gPl[7] = { 0x00,0x04,0x04,0x1F,0x04,0x04,0x00 };
    static const u8 gHs[7] = { 0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00 };
    static const u8 gMd[7] = { 0x00,0x00,0x04,0x0E,0x04,0x00,0x00 };
    static const u8 gSp[7] = { 0x00,0x00,0x00,0x00,0x00,0x00,0x00 };

    const u8 *src = gSp;
    switch (c) {
        case '0': src = d0; break; case '1': src = d1; break; case '2': src = d2; break;
        case '3': src = d3; break; case '4': src = d4; break; case '5': src = d5; break;
        case '6': src = d6; break; case '7': src = d7; break; case '8': src = d8; break;
        case '9': src = d9; break;
        case 'A': src = gA; break; case 'B': src = gB; break; case 'C': src = gC; break;
        case 'D': src = gD; break; case 'E': src = gE; break; case 'F': src = gF; break;
        case 'G': src = gG; break; case 'H': src = gH; break; case 'I': src = gI; break;
        case 'J': src = gJ; break; case 'K': src = gK; break; case 'L': src = gL; break;
        case 'M': src = gM; break; case 'N': src = gN; break; case 'O': src = gO; break;
        case 'P': src = gP; break; case 'Q': src = gQ; break; case 'R': src = gR; break;
        case 'S': src = gS; break; case 'T': src = gT; break; case 'U': src = gU; break;
        case 'V': src = gV; break; case 'W': src = gW; break; case 'X': src = gX; break;
        case 'Y': src = gY; break; case 'Z': src = gZ; break;
        case ':': src = gCol; break; case ';': src = gSem; break; case '.': src = gDot; break;
        case '/': src = gSl;  break; case '-': src = gHy;  break; case '_': src = gUs;  break;
        case '+': src = gPl;  break; case '#': src = gHs;  break; case '*': src = gMd;  break;
        default:  src = gSp;  break;
    }
    for (u32 i = 0u; i < 7u; i++) rows[i] = src[i];
}

static inline void sl_put_px(void *dst, u32 rowpx, u32 fmt, u32 x, u32 y, u16 px4444, u32 px8888) {
    if (fmt == 1u) {
        ((u16 *)dst)[y * rowpx + x] = px4444;
    } else {
        ((u32 *)dst)[y * rowpx + x] = px8888;
    }
}

static inline void sl_fill_rect(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                u32 x0, u32 y0, u32 w, u32 h, u16 px4444, u32 px8888) {
    if (x0 >= bw || y0 >= bh) return;
    u32 x1 = x0 + w; if (x1 > bw) x1 = bw;
    u32 y1 = y0 + h; if (y1 > bh) y1 = bh;
    for (u32 y = y0; y < y1; y++) {
        if (fmt == 1u) {
            u16 *row = ((u16 *)dst) + y * rowpx;
            for (u32 x = x0; x < x1; x++) row[x] = px4444;
        } else {
            u32 *row = ((u32 *)dst) + y * rowpx;
            for (u32 x = x0; x < x1; x++) row[x] = px8888;
        }
    }
}

static inline u32 sl_strlen(const char *s) {
    u32 n = 0u;
    if (!s) return 0u;
    while (s[n] != '\0') n++;
    return n;
}

static inline u32 sl_text_width(const char *s, u32 scale) {
    u32 n = sl_strlen(s);
    if (n == 0u || scale == 0u) return 0u;
    return (n * 6u - 1u) * scale;
}

static inline u32 sl_center_x(u32 x_start, u32 width, const char *s, u32 scale) {
    u32 tw = sl_text_width(s, scale);
    if (tw >= width) return x_start;
    return x_start + ((width - tw) >> 1u);
}

static inline void sl_draw_text(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                u32 x0, u32 y0, u32 scale, const char *s,
                                u16 px4444, u32 px8888) {
    if (!s || scale == 0u) return;
    u32 cx = x0;
    for (u32 i = 0u; s[i] != '\0'; i++) {
        u8 g[7];
        sl_glyph_5x7(s[i], g);
        for (u32 ry = 0u; ry < 7u; ry++) {
            u8 bits = g[ry];
            for (u32 rx = 0u; rx < 5u; rx++) {
                if ((bits & (1u << (4u - rx))) != 0u) {
                    sl_fill_rect(dst, bw, bh, rowpx, fmt,
                                 cx + rx * scale, y0 + ry * scale, scale, scale,
                                 px4444, px8888);
                }
            }
        }
        cx += 6u * scale;
        if (cx >= bw) break;
    }
}

/* Render high-contrast Cinema Digital Clapboard Card onto OffBitmap (RGBA4444 or ABGR8888).
 * 100% FULL-SCREEN FLUSH edge-to-edge AND top-to-bottom (`mx = 0, my = 0, cw = bw, ch = bh` —
 * utilizes the entire 640x480 LCD and entire 1024x768 EVF viewfinder with zero 16:9 letterbox bars!).
 *   - flash_inv == 1 (first ~6 frames / 100 ms): bright white optical sync clap flash header!
 *   - flash_inv == 0 (remaining 114 frames / 1.9 s, total 2.0 s hold): crisp proportional cinema
 *     clapboard grid (diagonal sticks, PROD/CLIP header, giant centered SMPTE TC LED box,
 *     bordered 3-column ROLL | SCENE | TAKE grid, optics/exposure/log strip, flush bottom countdown bar). */
static inline u32 sl_render_card_bitmap_ex(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                           const struct slate_snapshot *s, u32 flash_inv,
                                           u32 rem_frames, u32 total_frames) {
    if (!dst || bw < 160u || bh < 120u || rowpx < bw) return 0u;
    if (total_frames == 0u) total_frames = SLATE_CARD_HOLD_FRAMES;
    if (rem_frames > total_frames) rem_frames = total_frames;

    /* Colors: RGBA4444 (Sony OffBitmap fmt==1) & ABGR8888 (fmt==2 / fmt==0) */
    const u16 C4_BG    = 0x111Fu;  const u32 C8_BG    = 0xFF141212u;
    const u16 C4_PANEL = 0x223Fu;  const u32 C8_PANEL = 0xFF282220u;
    const u16 C4_WHITE = 0xFFFFu;  const u32 C8_WHITE = 0xFFFFFFFFu;
    const u16 C4_BLACK = 0x000Fu;  const u32 C8_BLACK = 0xFF000000u;
    const u16 C4_GOLD  = 0xFA2Fu;  const u32 C8_GOLD  = 0xFF23A6F5u; /* ABGR: R=F5 G=A6 B=23 */
    const u16 C4_CYAN  = 0x3BFFu;  const u32 C8_CYAN  = 0xFFF8BD38u; /* ABGR: R=38 G=BD B=F8 */
    const u16 C4_TEAL  = 0x1C9Fu;  const u32 C8_TEAL  = 0xFF90C810u; /* ABGR: R=10 G=C8 B=90 */
    const u16 C4_DIM   = 0x99AFu;  const u32 C8_DIM   = 0xFFA8A098u;
    const u16 C4_RULE  = 0x556Fu;  const u32 C8_RULE  = 0xFF645E5Au;

    /* 100% Full-Screen Flush: mx=0, my=0, cw=bw, ch=bh (0 letterbox bars top/bottom/left/right!) */
    u32 rim   = flash_inv ? 4u : 3u;
    u32 ix    = rim;
    u32 iy    = rim;
    u32 iw    = (bw > 2u * rim) ? (bw - 2u * rim) : bw;
    u32 ih    = (bh > 2u * rim) ? (bh - 2u * rim) : bh;
    u32 rule  = (bh >= 640u) ? 3u : 2u;

    /* Full-bleed crisp outer frame (flush with y=0, y=bh-1, x=0, x=bw-1) + matte obsidian slate body */
    sl_fill_rect(dst, bw, bh, rowpx, fmt, 0u, 0u, bw, bh,
                 flash_inv ? C4_GOLD : C4_WHITE, flash_inv ? C8_GOLD : C8_WHITE);
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy, iw, ih, C4_BG, C8_BG);

    /* Proportional typography scales for 640x480 LCD, 960x540, and 1024x768 EVF (zero stretch!) */
    u32 sc_sm = (bw >= 900u && bh >= 640u) ? 2u : 1u;
    u32 sc_md = (bw >= 900u && bh >= 640u) ? 3u : ((bw >= 560u) ? 2u : 1u);
    u32 sc_lg = (bw >= 900u && bh >= 640u) ? 6u : ((bw >= 560u) ? 4u : 2u);
    u32 sc_tc = (bw >= 900u && bh >= 640u) ? 7u : ((bw >= 560u) ? 5u : 3u);

    /* ---------------------------------------------------------------------
     * ZONE 1: Top Diagonal Cinema Clapper Sticks Band (flush with top rim!)
     * --------------------------------------------------------------------- */
    u32 bar_h = (ih * 15u) / 100u;
    if (bar_h < 36u) bar_h = 36u;
    if (bar_h > 116u) bar_h = 116u;
    u32 stripe = bw / 18u;
    if (stripe < 18u) stripe = 18u;

    if (flash_inv) {
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy, iw, bar_h, C4_WHITE, C8_WHITE);
        const char *fl_txt = "SYNC CLAP FLASH  *  OPTICAL MARK";
        u32 sc_fl = (bw >= 900u && bh >= 640u) ? 3u : ((bw >= 560u) ? 2u : 1u);
        u32 fx = sl_center_x(ix, iw, fl_txt, sc_fl);
        u32 fy = iy + ((bar_h > 7u * sc_fl) ? ((bar_h - 7u * sc_fl) >> 1u) : 2u);
        sl_draw_text(dst, bw, bh, rowpx, fmt, fx, fy, sc_fl, fl_txt, C4_BLACK, C8_BLACK);
    } else {
        for (u32 y = 0u; y < bar_h; y++) {
            u32 py = iy + y;
            for (u32 x = 0u; x < iw; x++) {
                u32 phase = ((x + y) / stripe) & 1u;
                sl_put_px(dst, rowpx, fmt, ix + x, py,
                          phase ? C4_WHITE : C4_BLACK,
                          phase ? C8_WHITE : C8_BLACK);
            }
        }
    }
    /* Crisp hinge divider bar */
    u32 div_h = rule + 1u;
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy + bar_h, iw, div_h,
                 flash_inv ? C4_GOLD : C4_WHITE, flash_inv ? C8_GOLD : C8_WHITE);

    u32 body_y = iy + bar_h + div_h;
    u32 body_h = (iy + ih > body_y) ? (iy + ih - body_y) : 0u;
    if (body_h < 80u) return 1u;

    /* Wave 33.2 Round 3B: Full-screen opaque obsidian board covers 100% of 0..bw-1 x 0..bh-1,
     * while lifting Zone 5/6 typography cleanly above Sony's bottom exposure strip (safe_bot_h)
     * so Shutter/F-stop/ISO NEVER collide with clapboard text even during async CP hide transitions! */
    u32 bot_guard = (bh >= 440u) ? ((bh * 11u) / 100u) : 0u; /* 52 px on 480p, 84 px on 768p EVF */
    u32 content_h = (body_h > bot_guard + 80u) ? (body_h - bot_guard) : body_h;
    u32 h_hdr  = (content_h * 13u) / 100u; /* Zone 2: PROD / CLIP header */
    u32 h_tc   = (content_h * 29u) / 100u; /* Zone 3: Giant SMPTE TC LED banner */
    u32 h_rst  = (content_h * 31u) / 100u; /* Zone 4: Bordered 3-col ROLL | SCENE | TAKE */
    u32 h_meta = (content_h * 15u) / 100u; /* Zone 5: Optics / Exposure / Log metadata */
    u32 y_hdr  = body_y;
    u32 y_tc   = y_hdr + h_hdr;
    u32 y_rst  = y_tc + h_tc;
    u32 y_meta = y_rst + h_rst;
    u32 y_foot = y_meta + h_meta;
    u32 foot_end = body_y + content_h;
    u32 h_foot = (foot_end > y_foot) ? (foot_end - y_foot) : 0u;
    u32 pad_x  = (bw >= 900u) ? 24u : 14u;

    /* ---------------------------------------------------------------------
     * ZONE 2: Production & Clip Header Strip ("PROD: A7CII LAB" | "CLIP C0042")
     * --------------------------------------------------------------------- */
    {
        const char *prod_txt = flash_inv ? "A7CII SLATE * SYNC CLAP" : "A7CII DIGITAL TC SLATE";
        char clp[40];
        u32 p = 0u;
        p = sl_append_str(clp, p, sizeof(clp), "CLIP ");
        p = sl_append_str(clp, p, sizeof(clp), s->clip_stem);
        clp[p] = '\0';

        u32 ty = y_hdr + ((h_hdr > 7u * sc_md) ? ((h_hdr - 7u * sc_md) >> 1u) : 2u);
        u32 tw_l = sl_text_width(prod_txt, sc_md);
        u32 tw_r = sl_text_width(clp, sc_md);
        if (tw_l + tw_r + 3u * pad_x <= iw) {
            sl_draw_text(dst, bw, bh, rowpx, fmt, ix + pad_x, ty, sc_md, prod_txt,
                         flash_inv ? C4_GOLD : C4_WHITE, flash_inv ? C8_GOLD : C8_WHITE);
            sl_draw_text(dst, bw, bh, rowpx, fmt, ix + iw - pad_x - tw_r, ty, sc_md, clp,
                         C4_CYAN, C8_CYAN);
        } else {
            sl_draw_text(dst, bw, bh, rowpx, fmt, sl_center_x(ix, iw, prod_txt, sc_md), ty, sc_md, prod_txt,
                         flash_inv ? C4_GOLD : C4_CYAN, flash_inv ? C8_GOLD : C8_CYAN);
        }
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_tc - rule, iw, rule, C4_RULE, C8_RULE);
    }

    /* ---------------------------------------------------------------------
     * ZONE 3: Giant Centered SMPTE Timecode LED Display Box
     * --------------------------------------------------------------------- */
    {
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_tc, iw, h_tc, C4_PANEL, C8_PANEL);
        char tcb[32];
        u32 p = 0u;
        p = sl_append_str(tcb, p, sizeof(tcb), "TC ");
        p = sl_format_tc(tcb, p, sizeof(tcb), s);
        tcb[p] = '\0';
        u32 sc_use = sc_tc;
        while (sc_use > 1u && (sl_text_width(tcb, sc_use) + 16u > iw || 7u * sc_use + 8u > h_tc)) {
            sc_use--;
        }
        u32 ty = y_tc + ((h_tc > 7u * sc_use) ? ((h_tc - 7u * sc_use) >> 1u) : 2u);
        sl_draw_text(dst, bw, bh, rowpx, fmt, sl_center_x(ix, iw, tcb, sc_use), ty, sc_use, tcb,
                     C4_GOLD, C8_GOLD);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_rst - rule, iw, rule, C4_WHITE, C8_WHITE);
    }

    /* ---------------------------------------------------------------------
     * ZONE 4: Bordered 3-Column Cinema Grid: ROLL | SCENE | TAKE
     * --------------------------------------------------------------------- */
    {
        u32 c1 = iw / 3u;
        u32 c2 = (iw * 2u) / 3u;
        u32 cell_x[3] = { ix, ix + c1, ix + c2 };
        u32 cell_w[3] = { c1, c2 - c1, iw - c2 };
        static const char hdrs[3][8] = { "ROLL", "SCENE", "TAKE" };

        char v_roll[12], v_scn[12], v_tk[12];
        u32 p = 0u;
        p = sl_append_roll_code(v_roll, p, sizeof(v_roll), s->roll); v_roll[p] = '\0';
        p = 0u; p = sl_append_u2(v_scn, p, sizeof(v_scn), s->scene); v_scn[p]  = '\0';
        p = 0u; p = sl_append_u2(v_tk,  p, sizeof(v_tk),  s->take);  v_tk[p]   = '\0';
        const char *vals[3] = { v_roll, v_scn, v_tk };

        /* Crisp vertical grid dividers */
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix + c1, y_rst, rule, h_rst, C4_RULE, C8_RULE);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix + c2, y_rst, rule, h_rst, C4_RULE, C8_RULE);

        u32 lbl_y = y_rst + ((h_rst > 7u * sc_sm + 7u * sc_lg + 18u) ? 10u : 4u);
        u32 val_area_y = lbl_y + 7u * sc_sm + 6u;
        u32 val_area_h = (y_meta > val_area_y + rule) ? (y_meta - rule - val_area_y) : 1u;
        u32 sc_v = sc_lg;
        while (sc_v > 1u && 7u * sc_v + 4u > val_area_h) sc_v--;
        u32 val_y = val_area_y + ((val_area_h > 7u * sc_v) ? ((val_area_h - 7u * sc_v) >> 1u) : 0u);

        for (u32 k = 0u; k < 3u; k++) {
            sl_draw_text(dst, bw, bh, rowpx, fmt, sl_center_x(cell_x[k], cell_w[k], hdrs[k], sc_sm),
                         lbl_y, sc_sm, hdrs[k], C4_DIM, C8_DIM);
            sl_draw_text(dst, bw, bh, rowpx, fmt, sl_center_x(cell_x[k], cell_w[k], vals[k], sc_v),
                         val_y, sc_v, vals[k], C4_WHITE, C8_WHITE);
        }
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_meta - rule, iw, rule, C4_RULE, C8_RULE);
    }

    /* ---------------------------------------------------------------------
     * ZONE 5: Live Optics, Exposure, Crop & Log Metadata Row
     * --------------------------------------------------------------------- */
    {
        char opt[64];
        u32 p = 0u;
        if (s->focal_mm > 0u) {
            p = sl_append_u32(opt, p, sizeof(opt), s->focal_mm);
            p = sl_append_str(opt, p, sizeof(opt), "MM ");
        }
        if (s->aperture_x10 > 0u) {
            p = sl_append_ch(opt, p, sizeof(opt), 'F');
            p = sl_append_u32(opt, p, sizeof(opt), s->aperture_x10 / 10u);
            p = sl_append_ch(opt, p, sizeof(opt), '.');
            p = sl_append_u32(opt, p, sizeof(opt), s->aperture_x10 % 10u);
            p = sl_append_ch(opt, p, sizeof(opt), ' ');
        }
        if (s->shutter_num > 0u && s->shutter_den > 0u) {
            p = sl_append_u32(opt, p, sizeof(opt), s->shutter_num);
            p = sl_append_ch(opt, p, sizeof(opt), '/');
            p = sl_append_u32(opt, p, sizeof(opt), s->shutter_den);
            p = sl_append_ch(opt, p, sizeof(opt), ' ');
        }
        if (s->iso > 0u) {
            p = sl_append_str(opt, p, sizeof(opt), "ISO");
            p = sl_append_u32(opt, p, sizeof(opt), s->iso);
            p = sl_append_ch(opt, p, sizeof(opt), ' ');
        }
        if (s->wb_k > 0u) {
            p = sl_append_u32(opt, p, sizeof(opt), s->wb_k);
            p = sl_append_str(opt, p, sizeof(opt), "K ");
        }
        p = sl_append_str(opt, p, sizeof(opt), s->apsc ? "S35" : "FF");
        if (s->log_shoot) p = sl_append_str(opt, p, sizeof(opt), " * SLOG3");
        opt[p] = '\0';

        u32 sc_m = sc_md;
        while (sc_m > 1u && sl_text_width(opt, sc_m) + 16u > iw) sc_m--;
        u32 ty = y_meta + ((h_meta > 7u * sc_m) ? ((h_meta - 7u * sc_m) >> 1u) : 2u);
        sl_draw_text(dst, bw, bh, rowpx, fmt, sl_center_x(ix, iw, opt, sc_m), ty, sc_m, opt,
                     C4_CYAN, C8_CYAN);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_foot - rule, iw, rule, C4_RULE, C8_RULE);
    }

    /* ---------------------------------------------------------------------
     * ZONE 6: Footer Status (above bottom guard) + Sleek 2.0 s Countdown Bar
     * --------------------------------------------------------------------- */
    {
        u32 pb_h = (bh >= 640u) ? 10u : 7u;
        u32 pb_y = (foot_end > pb_h + 2u) ? (foot_end - pb_h - 2u) : (iy + ih - pb_h - 4u);

        char foot[56];
        u32 p = 0u;
        p = sl_append_str(foot, p, sizeof(foot), "ILCE-7CM2 * CLAP #");
        p = sl_append_u2(foot, p, sizeof(foot), s->slate_seq);
        if (s->beep_sync) p = sl_append_str(foot, p, sizeof(foot), " * BEEP SYNC");
        foot[p] = '\0';

        u32 foot_text_area = (pb_y > y_foot + 2u) ? (pb_y - y_foot - 2u) : h_foot;
        u32 sc_f = sc_md;
        while (sc_f > 1u && (sl_text_width(foot, sc_f) + 16u > iw || 7u * sc_f + 4u > foot_text_area)) {
            sc_f--;
        }
        u32 fy = y_foot + ((foot_text_area > 7u * sc_f) ? ((foot_text_area - 7u * sc_f) >> 1u) : 1u);
        sl_draw_text(dst, bw, bh, rowpx, fmt, sl_center_x(ix, iw, foot, sc_f), fy, sc_f, foot,
                     C4_TEAL, C8_TEAL);

        if (iw > 32u && pb_y > y_foot) {
            sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, pb_y, iw, pb_h, C4_PANEL, C8_PANEL);
            u32 fill_w = (iw * rem_frames) / total_frames;
            if (fill_w > 0u) {
                sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, pb_y, fill_w, pb_h,
                             flash_inv ? C4_GOLD : C4_CYAN, flash_inv ? C8_GOLD : C8_CYAN);
            }
        }
    }
    return 1u;
}

static inline u32 sl_render_card_bitmap(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                        const struct slate_snapshot *s, u32 flash_inv) {
    return sl_render_card_bitmap_ex(dst, bw, bh, rowpx, fmt, s, flash_inv,
                                    SLATE_CARD_HOLD_FRAMES, SLATE_CARD_HOLD_FRAMES);
}

/* =========================================================================
 * Wave 54: Sony A1 II v3.00 Instant Clip Flagging (KEEP / OK / NG) Helpers
 * Pure freestanding integer C11: 0 libc, 0 FP/SIMD, 0 ABS64 pointer tables.
 * ========================================================================= */
static inline u32 sl_append_u64(char *dst, u32 pos, u32 cap, u64 v) {
    char tmp[24];
    u32 n = 0u;
    if (v == 0ULL) return sl_append_ch(dst, pos, cap, '0');
    while (v > 0ULL && n < 20u) {
        tmp[n++] = (char)('0' + (u32)(v % 10ULL));
        v /= 10ULL;
    }
    while (n > 0u) pos = sl_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline u32 sl_append_u4(char *dst, u32 pos, u32 cap, u32 v) {
    if (v > 9999u) v %= 10000u;
    pos = sl_append_ch(dst, pos, cap, (char)('0' + ((v / 1000u) % 10u)));
    pos = sl_append_ch(dst, pos, cap, (char)('0' + ((v / 100u) % 10u)));
    pos = sl_append_ch(dst, pos, cap, (char)('0' + ((v / 10u) % 10u)));
    pos = sl_append_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

static inline char sl_ascii_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static inline i32 sl_strcmp_ci(const char *a, const char *b) {
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (*a != '\0' && *b != '\0') {
        char ca = sl_ascii_upper(*a);
        char cb = sl_ascii_upper(*b);
        if (ca != cb) return (ca < cb) ? -1 : 1;
        a++;
        b++;
    }
    if (*a == '\0' && *b == '\0') return 0;
    return (*a == '\0') ? -1 : 1;
}

static inline u32 sl_flag_next_cycle(u32 cur_rating) {
    if (cur_rating == SLATE_FLAG_KEEP) return SLATE_FLAG_OK;
    if (cur_rating == SLATE_FLAG_OK)   return SLATE_FLAG_NG;
    return SLATE_FLAG_KEEP;
}

static inline const char *sl_flag_rating_str(u32 rating) {
    if (rating == SLATE_FLAG_OK) return "OK";
    if (rating == SLATE_FLAG_NG) return "NG";
    return "KEEP";
}

/* Standardized UXMB accent mapping: Emerald/Teal for KEEP, Cyan for OK, Warn for NG */
static inline u32 sl_flag_toast_accent(u32 rating) {
    if (rating == SLATE_FLAG_OK) return 2u; /* UX_ACCENT_CYAN */
    if (rating == SLATE_FLAG_NG) return 3u; /* UX_ACCENT_WARN */
    return 1u;                              /* UX_ACCENT_TEAL (Emerald #10C890) */
}

static inline int sl_is_valid_fname_seg(const char *s) {
    if (!s || s[0] == '\0' || s[0] == '.') return 0;
    u32 len = 0u;
    int prev_dot = 0;
    while (s[len] != '\0') {
        char c = s[len];
        int ok = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.');
        if (!ok) return 0;
        if (c == '.' && prev_dot) return 0;
        prev_dot = (c == '.');
        len++;
        if (len >= SLATE_CLIP_NAME_MAX) return 0;
    }
    return (len >= 1u) ? 1 : 0;
}

/* Valid Sony DCIM camera folder (e.g. 100MSDCF, 101SONY, 999MSDCF) */
static inline int sl_is_dcim_camera_dir(const char *name) {
    if (!sl_is_valid_fname_seg(name)) return 0;
    u32 len = 0u;
    while (name[len] != '\0') {
        if (name[len] == '.') return 0;
        len++;
    }
    if (len < 4u || len > 12u) return 0;
    if (name[0] < '0' || name[0] > '9' ||
        name[1] < '0' || name[1] > '9' ||
        name[2] < '0' || name[2] > '9') {
        return 0;
    }
    return 1;
}

/* Classify flaggable media extensions: 2 = .MP4, 1 = .JPG/.JPEG, 0 = ignore */
static inline u32 sl_classify_media_ext(const char *name) {
    if (!sl_is_valid_fname_seg(name)) return 0u;
    u32 len = 0u;
    u32 dot = 0u;
    while (name[len] != '\0') {
        if (name[len] == '.') dot = len;
        len++;
    }
    if (dot == 0u || dot + 1u >= len) return 0u;
    const char *ext = name + dot + 1u;
    if (sl_strcmp_ci(ext, "MP4") == 0) return 2u;
    if (sl_strcmp_ci(ext, "JPG") == 0 || sl_strcmp_ci(ext, "JPEG") == 0) return 1u;
    return 0u;
}

static inline int sl_fname_matches_stem_ci(const char *fname, const char *stem) {
    if (!fname || !stem || fname[0] == '\0' || stem[0] == '\0') return 0;
    u32 i = 0u;
    while (stem[i] != '\0') {
        if (fname[i] == '\0' || fname[i] == '.') return 0;
        if (sl_ascii_upper(fname[i]) != sl_ascii_upper(stem[i])) return 0;
        i++;
    }
    return (fname[i] == '\0' || fname[i] == '.') ? 1 : 0;
}

/* Compare two media filenames/folders: returns 1 if cand is strictly newer than cur */
static inline int sl_name_is_newer(const char *cand, const char *cur) {
    if (!cand || cand[0] == '\0') return 0;
    if (!cur || cur[0] == '\0') return 1;
    return (sl_strcmp_ci(cand, cur) > 0) ? 1 : 0;
}

/* Sanitize a clip filename (preserving valid .MP4/.JPG extension); fallback TAKE_#### if empty */
static inline void sl_sanitize_clip_filename(const char *raw, u32 fallback_num,
                                             char out[SLATE_CLIP_NAME_MAX]) {
    u32 start = 0u, end = 0u;
    if (raw && raw[0] != '\0') {
        for (u32 i = 0u; i < 128u && raw[i] != '\0'; i++) {
            if (raw[i] == '/' || raw[i] == '\\') start = i + 1u;
            end = i + 1u;
        }
    }
    u32 p = 0u;
    int prev_dot = 0;
    for (u32 i = start; i < end && p + 1u < SLATE_CLIP_NAME_MAX; i++) {
        char c = raw[i];
        int ok = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.');
        if (!ok) continue;
        if (c == '.' && (p == 0u || prev_dot)) continue;
        out[p++] = c;
        prev_dot = (c == '.');
    }
    while (p > 0u && out[p - 1u] == '.') p--;
    out[p] = '\0';

    int has_alnum = 0;
    for (u32 i = 0u; i < p; i++) {
        char c = out[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            has_alnum = 1;
            break;
        }
    }
    if (!has_alnum) {
        u32 num = (fallback_num >= 1u && fallback_num <= 9999u) ? fallback_num : 1u;
        u32 fp = 0u;
        fp = sl_append_str(out, fp, SLATE_CLIP_NAME_MAX, "TAKE_");
        fp = sl_append_u4(out, fp, SLATE_CLIP_NAME_MAX, num);
        out[fp] = '\0';
    }
}

/* Format cinema scene code: e.g. scene=1, roll=1 -> "1A"; scene=12, roll=2 -> "12B" */
static inline u32 sl_format_scene_code(char *dst, u32 pos, u32 cap, u32 roll, u32 scene) {
    u32 sc = (scene >= 1u && scene <= SLATE_MAX_SCENE) ? scene : 1u;
    u32 rl = (roll >= 1u && roll <= SLATE_MAX_ROLL) ? roll : 1u;
    pos = sl_append_u32(dst, pos, cap, sc);
    if (rl <= 26u) {
        pos = sl_append_ch(dst, pos, cap, (char)('A' + (rl - 1u)));
    } else {
        pos = sl_append_ch(dst, pos, cap, 'R');
        pos = sl_append_u2(dst, pos, cap, rl);
    }
    return pos;
}

static inline u32 sl_format_flag_csv_path(char out[SLATE_PATH_MAX], const char *base_dir) {
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, SLATE_PATH_MAX, base_dir);
    p = sl_append_str(out, p, SLATE_PATH_MAX, "/CLIP_FLAGS.CSV");
    return p;
}

static inline u32 sl_format_flag_tmp_path(char out[SLATE_PATH_MAX], const char *base_dir) {
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, SLATE_PATH_MAX, base_dir);
    p = sl_append_str(out, p, SLATE_PATH_MAX, "/CLIP_FLAGS.TMP");
    return p;
}

/* Format one CLIP_FLAGS.CSV row: clip_name,rating,smpte_tc,scene,take,utc_epoch\n */
static inline u32 sl_format_flag_csv_row(char out[SLATE_CSV_ROW_MAX],
                                         const char *clip_name,
                                         u32 rating,
                                         const struct slate_snapshot *s,
                                         u64 utc_epoch) {
    char clean_name[SLATE_CLIP_NAME_MAX];
    u32 fb_take = (s && s->take >= 1u) ? s->take : 1u;
    sl_sanitize_clip_filename(clip_name, fb_take, clean_name);
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, SLATE_CSV_ROW_MAX, clean_name);
    p = sl_append_ch(out, p, SLATE_CSV_ROW_MAX, ',');
    p = sl_append_str(out, p, SLATE_CSV_ROW_MAX, sl_flag_rating_str(rating));
    p = sl_append_ch(out, p, SLATE_CSV_ROW_MAX, ',');
    if (s) {
        p = sl_format_tc(out, p, SLATE_CSV_ROW_MAX, s);
    } else {
        p = sl_append_str(out, p, SLATE_CSV_ROW_MAX, "00:00:00:00");
    }
    p = sl_append_ch(out, p, SLATE_CSV_ROW_MAX, ',');
    p = sl_format_scene_code(out, p, SLATE_CSV_ROW_MAX, s ? s->roll : 1u, s ? s->scene : 1u);
    p = sl_append_ch(out, p, SLATE_CSV_ROW_MAX, ',');
    p = sl_append_u32(out, p, SLATE_CSV_ROW_MAX, fb_take);
    p = sl_append_ch(out, p, SLATE_CSV_ROW_MAX, ',');
    p = sl_append_u64(out, p, SLATE_CSV_ROW_MAX, utc_epoch);
    p = sl_append_ch(out, p, SLATE_CSV_ROW_MAX, '\n');
    return p;
}

/* Format crisp UXMB toast: "CLIP FLAG · C0042.MP4 -> KEEP" (<= 47 B, rating suffix never truncated!) */
static inline u32 sl_format_flag_toast(char out[48], const char *clip_name, u32 rating, u32 *out_accent) {
    const char *rstr = sl_flag_rating_str(rating);
    if (out_accent) *out_accent = sl_flag_toast_accent(rating);
    char clean_name[SLATE_CLIP_NAME_MAX];
    sl_sanitize_clip_filename(clip_name, 1u, clean_name);

    u32 rlen = sl_strlen(rstr);
    /* Prefix "CLIP FLAG \xC2\xB7 " = 13 bytes; suffix " -> " + rstr = 4 + rlen bytes; cap = 47 bytes */
    u32 max_name = (47u > 17u + rlen) ? (47u - 17u - rlen) : 8u;
    u32 p = 0u;
    out[0] = '\0';
    p = sl_append_str(out, p, 48u, "CLIP FLAG \xC2\xB7 ");
    for (u32 i = 0u; clean_name[i] != '\0' && i < max_name && p + 1u < 48u; i++) {
        out[p++] = clean_name[i];
    }
    out[p] = '\0';
    p = sl_append_str(out, p, 48u, " -> ");
    p = sl_append_str(out, p, 48u, rstr);
    return p;
}

/* Build complete updated CLIP_FLAGS.CSV image in dst (ensuring header, LF, and bounded capacity) */
static inline u32 sl_build_updated_flag_csv(char *dst, u32 dst_cap,
                                            const char *existing, u32 existing_len,
                                            const char *new_row, u32 new_row_len) {
    if (!dst || dst_cap <= SLATE_CSV_HEADER_LEN + new_row_len + 2u || !new_row || new_row_len == 0u) {
        return 0u;
    }
    static const char k_hdr[] = SLATE_CSV_HEADER;
    u32 p = 0u;
    for (u32 i = 0u; i < SLATE_CSV_HEADER_LEN; i++) dst[p++] = k_hdr[i];

    u32 body_start = 0u;
    u32 body_len = 0u;
    if (existing && existing_len > 0u) {
        int has_hdr = (existing_len >= 10u &&
                       existing[0] == 'c' && existing[1] == 'l' && existing[2] == 'i' &&
                       existing[3] == 'p' && existing[4] == '_' && existing[5] == 'n' &&
                       existing[6] == 'a' && existing[7] == 'm' && existing[8] == 'e' &&
                       existing[9] == ',');
        if (has_hdr) {
            while (body_start < existing_len && existing[body_start] != '\n') body_start++;
            if (body_start < existing_len && existing[body_start] == '\n') body_start++;
        }
        u32 avail_body = dst_cap - 1u - p - new_row_len - 1u;
        while (existing_len > body_start && (existing_len - body_start) > avail_body) {
            while (body_start < existing_len && existing[body_start] != '\n') body_start++;
            if (body_start < existing_len && existing[body_start] == '\n') body_start++;
        }
        for (u32 i = body_start; i < existing_len && p + new_row_len + 2u < dst_cap; i++) {
            char c = existing[i];
            if (c == '\r' || c == '\0') continue;
            dst[p++] = c;
            body_len++;
        }
        if (body_len > 0u && dst[p - 1u] != '\n' && p + new_row_len + 1u < dst_cap) {
            dst[p++] = '\n';
        }
    }
    for (u32 i = 0u; i < new_row_len && p + 1u < dst_cap; i++) {
        dst[p++] = new_row[i];
    }
    dst[p] = '\0';
    return p;
}

#endif /* DIGITAL_SLATE_CORE_H */

