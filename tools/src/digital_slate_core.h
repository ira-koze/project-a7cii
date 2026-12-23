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

#define SLATE_ROW_CLAP_BEEP    0u
#define SLATE_ROW_AUTOLOG      1u
#define SLATE_ROW_NEXT_TAKE    2u
#define SLATE_ROW_NEXT_SCENE   3u
#define SLATE_ROW_NEXT_ROLL    4u
#define SLATE_ROW_DUMP_JSON    5u
#define SLATE_ROW_SD_BENCH     6u
#define SLATE_ROW_PWROFF_GUARD 7u
#define SLATE_NROWS            8u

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
 * Strictly contained inside Sony's LiveView safe band (y = 48..431 on 640x480 LCD -> 0 px bar overlap!).
 *   - flash_inv == 1 (first ~6 frames / 100 ms): bright white optical sync clap flash header & inverted stripes!
 *   - flash_inv == 0 (remaining 114 frames / 1.9 s, total 2.0 s hold): crisp matte slate + live countdown bar! */
static inline u32 sl_render_card_bitmap_ex(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                           const struct slate_snapshot *s, u32 flash_inv,
                                           u32 rem_frames, u32 total_frames) {
    if (!dst || bw < 160u || bh < 120u || rowpx < bw) return 0u;
    if (total_frames == 0u) total_frames = SLATE_CARD_HOLD_FRAMES;
    if (rem_frames > total_frames) rem_frames = total_frames;

    /* Colors: RGBA4444 (Sony OffBitmap fmt==1) & ABGR8888 (fmt==2 / fmt==0) */
    const u16 C4_BG    = 0x111Fu;  const u32 C8_BG    = 0xFF161414u;
    const u16 C4_PANEL = 0x223Fu;  const u32 C8_PANEL = 0xFF2C2422u;
    const u16 C4_WHITE = 0xFFFFu;  const u32 C8_WHITE = 0xFFFFFFFFu;
    const u16 C4_BLACK = 0x000Fu;  const u32 C8_BLACK = 0xFF000000u;
    const u16 C4_GOLD  = 0xFA2Fu;  const u32 C8_GOLD  = 0xFF23A6F5u; /* ABGR: R=F5 G=A6 B=23 */
    const u16 C4_CYAN  = 0x3BFFu;  const u32 C8_CYAN  = 0xFFF8BD38u; /* ABGR: R=38 G=BD B=F8 */
    const u16 C4_TEAL  = 0x1C9Fu;  const u32 C8_TEAL  = 0xFF90C810u; /* ABGR: R=10 G=C8 B=90 */
    const u16 C4_RULE  = 0x556Fu;  const u32 C8_RULE  = 0xFF645E5Au;

    /* LiveView safe band: y in [48..431] on 640x480 LCD (0 px overlap on Sony top/bottom HUD bars!) */
    u32 my = (bh * 48u) / 480u;
    if (my < 12u) my = 12u;
    u32 mx = bw / 16u;
    if (mx < 12u) mx = 12u;
    u32 cw = bw - 2u * mx;
    u32 ch = bh - 2u * my;
    u32 rim = flash_inv ? 4u : 2u;
    u32 ix = mx + rim;
    u32 iy = my + rim;
    u32 iw = (cw > 2u * rim) ? (cw - 2u * rim) : cw;
    u32 ih = (ch > 2u * rim) ? (ch - 2u * rim) : ch;
    u32 bar_h = ih / 7u;
    if (bar_h < 22u) bar_h = 22u;
    if (bar_h > 64u) bar_h = 64u;

    /* Outer frame (strictly inside [mx..mx+cw-1] x [my..my+ch-1] -> 0 px bar leak!) + dark slate body */
    sl_fill_rect(dst, bw, bh, rowpx, fmt, mx, my, cw, ch, C4_WHITE, C8_WHITE);
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy, iw, ih, C4_BG, C8_BG);

    /* Top clapperboard band:
     *   - flash_inv == 1 (~100 ms sync flash): bright solid white optical flash band with crisp dark diagonal chevrons!
     *   - flash_inv == 0 (1.9 s hold): classic 45-degree black/white cinema clapperboard diagonal bars! */
    u32 stripe = (iw >= 500u) ? 28u : 20u;
    if (flash_inv) {
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy, iw, bar_h, C4_WHITE, C8_WHITE);
        /* Crisp centered high-contrast "SYNC CLAP FLASH" stamp inside white flash bar */
        u32 sc_fl = (bw >= 560u) ? 2u : 1u;
        u32 fy = iy + ((bar_h > 7u * sc_fl) ? ((bar_h - 7u * sc_fl) >> 1u) : 2u);
        sl_draw_text(dst, bw, bh, rowpx, fmt, ix + 16u, fy, sc_fl,
                     "SYNC CLAP FLASH  *  OPTICAL MARK", C4_BLACK, C8_BLACK);
    } else {
        for (u32 y = 0u; y < bar_h; y++) {
            u32 py = iy + y;
            for (u32 x = 0u; x < iw; x++) {
                u32 phase = ((x + y) / stripe) & 1u;
                u16 c4 = phase ? C4_WHITE : C4_BLACK;
                u32 c8 = phase ? C8_WHITE : C8_BLACK;
                sl_put_px(dst, rowpx, fmt, ix + x, py, c4, c8);
            }
        }
    }
    /* Crisp sync divider line */
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy + bar_h, iw, 3u,
                 flash_inv ? C4_GOLD : C4_WHITE, flash_inv ? C8_GOLD : C8_WHITE);

    u32 sc_lg = (bw >= 560u) ? 3u : 2u;
    u32 sc_md = (bw >= 560u) ? 2u : 1u;
    u32 pad_x = ix + 16u;
    u32 y_cur = iy + bar_h + 14u;
    u32 y_bot_lim = iy + ih - 24u;

    /* Line 1: Production header + SYNC FLASH / 2.0S HOLD status */
    sl_draw_text(dst, bw, bh, rowpx, fmt, pad_x, y_cur, sc_md,
                 flash_inv ? "A7CII SLATE * SYNC CLAP" : "A7CII DIGITAL TC SLATE * 2.0S",
                 flash_inv ? C4_GOLD : C4_CYAN, flash_inv ? C8_GOLD : C8_CYAN);
    y_cur += 7u * sc_md + 12u;
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix + 10u, y_cur, iw - 20u, 2u, C4_RULE, C8_RULE);
    y_cur += 14u;

    /* Line 2: Giant ROLL / SCENE / TAKE strip ("ROLL A  SC01  TK01") */
    char rst[40];
    u32 p = 0u;
    p = sl_append_str(rst, p, sizeof(rst), "ROLL ");
    p = sl_append_roll_code(rst, p, sizeof(rst), s->roll);
    p = sl_append_str(rst, p, sizeof(rst), "  SC");
    p = sl_append_u2(rst, p, sizeof(rst), s->scene);
    p = sl_append_str(rst, p, sizeof(rst), "  TK");
    p = sl_append_u2(rst, p, sizeof(rst), s->take);
    rst[p] = '\0';
    sl_draw_text(dst, bw, bh, rowpx, fmt, pad_x, y_cur, sc_lg, rst, C4_WHITE, C8_WHITE);
    y_cur += 7u * sc_lg + 18u;

    /* Line 3: SMPTE Timecode banner box */
    u32 tc_box_h = 7u * sc_lg + 18u;
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix + 12u, y_cur, iw - 24u, tc_box_h, C4_PANEL, C8_PANEL);
    char tcb[32];
    p = 0u;
    p = sl_append_str(tcb, p, sizeof(tcb), "TC ");
    p = sl_format_tc(tcb, p, sizeof(tcb), s);
    tcb[p] = '\0';
    sl_draw_text(dst, bw, bh, rowpx, fmt, pad_x + 4u, y_cur + 9u, sc_lg, tcb, C4_GOLD, C8_GOLD);
    y_cur += tc_box_h + 18u;

    /* Line 4: Clip Stem + Camera + Crop + Log */
    char clp[48];
    p = 0u;
    p = sl_append_str(clp, p, sizeof(clp), "CLIP ");
    p = sl_append_str(clp, p, sizeof(clp), s->clip_stem);
    p = sl_append_str(clp, p, sizeof(clp), s->apsc ? " * S35" : " * FF");
    if (s->log_shoot) p = sl_append_str(clp, p, sizeof(clp), " * SLOG3");
    clp[p] = '\0';
    if (y_cur + 7u * sc_md <= y_bot_lim) {
        sl_draw_text(dst, bw, bh, rowpx, fmt, pad_x, y_cur, sc_md, clp, C4_WHITE, C8_WHITE);
        y_cur += 7u * sc_md + 16u;
    }

    /* Line 5: Live Optics & Exposure telemetry */
    char opt[56];
    p = 0u;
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
        p = sl_append_ch(opt, p, sizeof(opt), 'K');
    }
    opt[p] = '\0';
    if (opt[0] != '\0' && y_cur + 7u * sc_md <= y_bot_lim) {
        sl_draw_text(dst, bw, bh, rowpx, fmt, pad_x, y_cur, sc_md, opt, C4_CYAN, C8_CYAN);
        y_cur += 7u * sc_md + 16u;
    }

    /* Line 6: Slate sequence + sync beep badge */
    char foot[48];
    p = 0u;
    p = sl_append_str(foot, p, sizeof(foot), "ILCE-7CM2 * CLAP #");
    p = sl_append_u2(foot, p, sizeof(foot), s->slate_seq);
    if (s->beep_sync) p = sl_append_str(foot, p, sizeof(foot), " * BEEP SYNC");
    foot[p] = '\0';
    if (y_cur + 7u * sc_md <= y_bot_lim) {
        sl_draw_text(dst, bw, bh, rowpx, fmt, pad_x, y_cur, sc_md, foot, C4_TEAL, C8_TEAL);
    }

    /* Bottom 2.0 s live countdown progress bar (smoothly tracks 120 -> 0 frames @ 60 fps) */
    if (iw > 32u && ih > 24u) {
        u32 pb_x = ix + 12u;
        u32 pb_w = iw - 24u;
        u32 pb_h = (bh >= 480u) ? 6u : 4u;
        u32 pb_y = iy + ih - pb_h - 8u;
        sl_fill_rect(dst, bw, bh, rowpx, fmt, pb_x, pb_y, pb_w, pb_h, C4_PANEL, C8_PANEL);
        u32 fill_w = (pb_w * rem_frames) / total_frames;
        if (fill_w > 0u) {
            sl_fill_rect(dst, bw, bh, rowpx, fmt, pb_x, pb_y, fill_w, pb_h,
                         flash_inv ? C4_GOLD : C4_CYAN, flash_inv ? C8_GOLD : C8_CYAN);
        }
    }
    return 1u;
}

static inline u32 sl_render_card_bitmap(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                        const struct slate_snapshot *s, u32 flash_inv) {
    return sl_render_card_bitmap_ex(dst, bw, bh, rowpx, fmt, s, flash_inv,
                                    SLATE_CARD_HOLD_FRAMES, SLATE_CARD_HOLD_FRAMES);
}

#endif /* DIGITAL_SLATE_CORE_H */
