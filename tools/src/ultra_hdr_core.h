/*
 * ultra_hdr_core.h — Clean-Room Freestanding ISO 21496-1 Ultra HDR (Gain Map JPEG) +
 *                    15MP Night Pure HDR Engine for Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Architecture:
 *   - 100% pure-integer freestanding C11 (0 FP/SIMD, 0 libc, 0 dynamic heap, 0 ADRP, 0 LSE).
 *   - 256 KB header probe (`UHDR_ARW_HDR_PROBE` / `UHDR_JPG_HDR_PROBE`) + 32 KB scratch SR2SubIFD
 *     decryption buffer (`0` large stack frames) traversing IFD0, SubIFD (0x014A), ExifIFD (0x8769),
 *     and Sony MakerNote (0x927C) for real IMX710 ARW WB (0x7313) & BlackLevel (0x7310).
 *   - Strict data-integrity guards (zero truncation / corruption risk on In-Place +2.0EV):
 *       * Rejects truncated MPF Entry 0 (`p0_sz > file_len`) or truncated Entry 1 preview
 *         (`p1_abs + p1_sz > file_len`) with `UHDR_ERR_BAD_JPEG` (never falls back to partial size!).
 *       * Requires trailing `FF D9` on Primary JPEG AND `FF D8..FF D9` on preserved preview.
 *       * Requires `STILL_STAT == 0` + unchanged `(stem, arw_size, jpg_size)` across >= 2 polls.
 *   - Dynamic DCIM subfolder discovery (supports `100MSDCF`, `101MSDCF`+, Sony date folders
 *     `10050829`, while excluding `105UHDR`/`104CDNG`/`103RAWN`/`102MOTN`/`101CLEAN`) +
 *     reboot-safe zero-padded 4-digit `UHDR0001.JPG` sequence scanning.
 *   - Unioned streaming scratch (`< 1.7 MB` total anonymous mmap, `mmap_live == 0` when idle/Off/L38).
 *   - Emits valid Adobe XMP `hdrgm:` + `Container:Directory` (`Primary Item:Padding == prev_len`) +
 *     61-byte ISO/TS 21496-1 binary APP2 + strict 3-entry CIPA DC-007 MPF preserving Sony's
 *     embedded `1616x1080` preview byte-for-byte.
 */
#ifndef WAVE33_ULTRA_HDR_CORE_H
#define WAVE33_ULTRA_HDR_CORE_H

#include <stdint.h>
#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  uh_u8;
typedef int8_t   uh_i8;
typedef uint16_t uh_u16;
typedef int16_t  uh_i16;
typedef uint32_t uh_u32;
typedef int32_t  uh_i32;
#ifndef HOST_TEST
typedef unsigned long      uh_u64;
typedef long               uh_i64;
#else
typedef uint64_t           uh_u64;
typedef int64_t            uh_i64;
#endif

/* Reserved Wave 33 UXMB v1 source ID */
#ifndef UX_SRC_ULTRA_HDR
#define UX_SRC_ULTRA_HDR            38u
#endif

/* Module & Peer ABI identity (exclusive donor leaf 0x05A12048, didx=0x0175, grp=370) */
#define UHDR_MAGIC                  0x52444855u /* 'UHDR' */
#define UHDR_VERSION                1u
#define UHDR_NROWS                  6u
#define UHDR_LEAF_VA                0x05A12048ULL
#define UHDR_PEER_DATA_OFF          0x0080u     /* Fixed offset of struct uhdr_peer_status in H.data */

/* Linux AArch64 ABI openat O_DIRECTORY constant (NEVER x86_64 0x10000 = O_DIRECT!) */
#define UHDR_AARCH64_O_DIRECTORY    0x4000u

/* Strict Fsys simultaneous open FD cap */
#define UHDR_MAX_OPEN_FDS           3u

/* Streaming band geometry, 256 KB header probes & 32 KB scratch SR2 decryption cap */
#define UHDR_MAX_RAW_W              7040u
#define UHDR_MAX_RAW_H              4704u
#define UHDR_MIN_RAW_W              16u
#define UHDR_MIN_RAW_H              16u
#define UHDR_BAND_ROWS              64u
#define UHDR_MAX_GM_W               896u        /* 7008 / 8 = 876 -> align8 = 880 <= 896 */
#define UHDR_MAX_GM_H               600u        /* 4672 / 8 = 584 <= 600 */
#define UHDR_GM_MAX_PIXELS          (UHDR_MAX_GM_W * UHDR_MAX_GM_H)
#define UHDR_GM_JPEG_CAP            262144u     /* 256 KB max encoded grayscale gain-map JPEG */
#define UHDR_ARW_HDR_PROBE          262144u     /* 256 KB ARW header probe (covers EXIF/MakerNote/SR2!) */
#define UHDR_JPG_HDR_PROBE          262144u     /* 256 KB JPEG header probe (covers ~64KB EXIF + MPF!) */
#define UHDR_SR2_MAX_BYTES          32768u      /* 32 KB SR2SubIFD decryption buffer in scratch (not stack!) */
#define UHDR_ISO21496_PAYLOAD_LEN   61u         /* Exact single-channel ISO 21496-1 binary size */
#define UHDR_MPF_ENTRY_COUNT        3u          /* Strict 3-entry MPF: Primary + Preview + GainMap */
#define UHDR_MPF_APP2_PAYLOAD_LEN   102u        /* "MPF\0"(4) + TIFF(8) + 3 tags(38) + next(4) + 3*16(48) */
#define UHDR_STABLE_POLLS_REQ       2u          /* >= 2 consecutive unchanged polls (>= 200 ms) */

/* 6 Menu Modes on exclusive dead donor leaf 0x05A12048 (aliases 1289..1294) */
typedef enum {
    UHDR_MODE_OFF        = 0, /* Row 0 (1289): "Off" */
    UHDR_MODE_EV15       = 1, /* Row 1 (1290): "Ultra HDR +1.5EV" */
    UHDR_MODE_EV20       = 2, /* Row 2 (1291): "Ultra HDR +2.0EV" */
    UHDR_MODE_EV30       = 3, /* Row 3 (1292): "Ultra HDR +3.0EV" */
    UHDR_MODE_NIGHT_15MP = 4, /* Row 4 (1293): "Night HDR 15MP" */
    UHDR_MODE_INPLACE_20 = 5, /* Row 5 (1294): "In-Place +2.0EV" */
    UHDR_MODE_COUNT      = 6
} uhdr_mode_t;

/* Worker states reported to Playback HUD peer struct */
typedef enum {
    UHDR_STATE_IDLE      = 0,
    UHDR_STATE_SCANNING  = 1,
    UHDR_STATE_ENCODING  = 2,
    UHDR_STATE_PAUSED_PB = 3, /* Instant 0 ms yield on sysmode == 4 (Playback) */
    UHDR_STATE_DONE      = 4
} uhdr_state_t;

/* DCIM pair classification result (distinguishes RAW+JPEG ready vs JPEG-only vs RAW-only!) */
typedef enum {
    UHDR_SCAN_NONE       = 0,
    UHDR_SCAN_PAIR_READY = 1,
    UHDR_SCAN_JPG_ONLY   = 2,
    UHDR_SCAN_RAW_ONLY   = 3,
    UHDR_SCAN_NO_SD      = 4
} uhdr_scan_status_t;

/* Error codes */
typedef enum {
    UHDR_OK              = 0,
    UHDR_ERR_BAD_ARG     = 1,
    UHDR_ERR_BAD_ARW     = 2,
    UHDR_ERR_UNSUP_COMP  = 3,
    UHDR_ERR_BAD_JPEG    = 4,
    UHDR_ERR_BAD_MPF     = 5,
    UHDR_ERR_PREEMPTED   = 6, /* Clean 0 ms yield during Playback / Recording / Shutdown */
    UHDR_ERR_FD_CAP      = 7, /* Would exceed <= 3 simultaneous open FDs */
    UHDR_ERR_OUT_CAP     = 8,
    UHDR_ERR_IO          = 9,
    UHDR_ERR_ALREADY_HDR = 10
} uhdr_err_t;

/* Clean 64-byte Peer Status Block at H.data + 0x0080 (UHDR_PEER_DATA_OFF) */
typedef struct {
    uh_u32 magic;             /* +0x00: UHDR_MAGIC ('UHDR' = 0x52444855) */
    uh_u32 version;           /* +0x04: 1u */
    uh_u32 active_mode;       /* +0x08: uhdr_mode_t (0..5) */
    uh_u32 worker_state;      /* +0x0c: uhdr_state_t (0..4) */
    uh_u32 headroom_ev_milli; /* +0x10: 1500 / 2000 / 2500 / 3000 (milli-EV) */
    uh_u32 badge_visible;     /* +0x14: 1 when Playback UHDR badge should display */
    uh_u32 is_night_15mp;     /* +0x18: 1 if last/current output is Night Pure HDR 15MP */
    uh_u32 encoded_count;     /* +0x1c: monotonic count of completed Ultra HDR JPEGs */
    uh_u32 progress_pct;      /* +0x20: 0..100 while encoding */
    uh_u32 seq;               /* +0x24: monotonic revision counter */
    char   badge_label[24];   /* +0x28..+0x3f: NUL-terminated ASCII (e.g. "UHDR +2.0", "UHDR 15M") */
} uhdr_peer_status_t;

_Static_assert(sizeof(uhdr_peer_status_t) == 0x40u, "uhdr_peer_status_t must be 64 bytes");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, magic)             == 0x00u, "peer.magic");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, version)           == 0x04u, "peer.version");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, active_mode)       == 0x08u, "peer.active_mode");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, worker_state)      == 0x0cu, "peer.worker_state");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, headroom_ev_milli) == 0x10u, "peer.headroom");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, badge_visible)     == 0x14u, "peer.badge_visible");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, encoded_count)     == 0x1cu, "peer.encoded_count");
_Static_assert(__builtin_offsetof(uhdr_peer_status_t, badge_label)       == 0x28u, "peer.badge_label");

/* SD Flush Stability Barrier (prevents reading/overwriting still-flushing ARW/JPG!) */
typedef struct {
    uh_u32 stem_hash;
    uh_u32 stable_polls;
    uh_u64 last_arw_sz;
    uh_u64 last_jpg_sz;
} uhdr_size_barrier_t;

/* Parsed Sony 14-bit ARW descriptor */
typedef struct {
    uh_u32 width;
    uh_u32 height;
    uh_u32 bits_per_sample;
    uh_u32 compression;
    uh_u32 strip_offset;
    uh_u32 strip_bytes;
    uh_u32 black_level;
    uh_u32 white_level;
    uh_u32 wb_q10[4];         /* RGGB white balance multipliers in Q10 (1024 = 1.0) */
    uh_u8  wb_from_sr2;
    uh_u8  pad[3];
} uhdr_arw_info_t;

/* Parsed Sony Primary JPEG + embedded 1616x1080 MPF Preview descriptor */
typedef struct {
    uh_u32 primary_end;       /* Byte offset immediately after primary EOI (FF D9) */
    uh_u32 insert_off;        /* Safe offset after SOI + APP0/EXIF APP1 for injecting UHDR segments */
    uh_u32 mpf_seg_off;       /* Offset of existing Sony APP2 MPF marker (0 if none) */
    uh_u32 mpf_seg_len;       /* Total byte length of existing APP2 MPF segment incl. marker+len */
    uh_u32 preview_off;       /* Absolute file offset of embedded Sony 1616x1080 preview JPEG */
    uh_u32 preview_len;       /* Byte length of embedded Sony preview JPEG (0 if absent) */
    uh_u32 jpeg_w;
    uh_u32 jpeg_h;
    uh_u32 has_xmp;           /* 1 if source already carries hdrgm: XMP (skip re-encoding!) */
    uh_u32 has_mpf;           /* 1 if source JPEG contained a valid MPF APP2 segment */
} uhdr_jpeg_info_t;

/* Gain map generation & metadata parameters */
typedef struct {
    uh_u32 mode;              /* uhdr_mode_t (1..5) */
    uh_u32 headroom_ev_milli; /* e.g. 1500, 2000, 2500, 3000 */
    uh_u32 is_night_15mp;     /* 1 for Night Pure HDR 15MP (2x2 superpixel + shadow gate + 3x3 smooth) */
    uh_u32 in_place;          /* 1 for In-Place +2.0EV atomic replacement */
    uh_u32 gm_w;              /* Gain map width (multiple of 8) */
    uh_u32 gm_h;              /* Gain map height (multiple of 8) */
    uh_u32 scale_div;         /* Raw-to-GM downsample factor (2, 4, or 8) */
} uhdr_params_t;

/* Bounded streaming scratch buffer (< 1.7 MB total anonymous mmap, unmapped -> mmap_live==0 when idle!) */
typedef struct {
    uh_u8 hdr_probe[UHDR_ARW_HDR_PROBE]; /* 262,144 B (256 KB ARW/JPEG header & stream-copy buffer) */
    uh_u8 gm_buf[UHDR_GM_MAX_PIXELS];    /* 537,600 B (8-bit grayscale gain map) */
    union {
        uh_u16 raw_band[UHDR_MAX_RAW_W * UHDR_BAND_ROWS]; /* 901,120 B: Pass 1 64-row Bayer band */
        uh_u32 sr2_dec[UHDR_SR2_MAX_BYTES / 4u];          /*  32,768 B: Pre-Pass1 SR2SubIFD decrypt */
        struct {
            uh_u8 gm_tmp[UHDR_GM_MAX_PIXELS];             /* 537,600 B: Night 15MP 3x3 smooth */
            uh_u8 gm_jpeg[UHDR_GM_JPEG_CAP];              /* 262,144 B: Encoded GainMap JPEG */
        } post;
    } work;
    uh_u8 xmp_pri[2048];
    uh_u8 xmp_gm[1024];
    uh_u8 iso_gm[128];
    uh_u8 mpf_app2[128];
} uhdr_scratch_t;

_Static_assert(sizeof(uhdr_scratch_t) < 2097152u, "uhdr_scratch_t must stay strictly under 2 MB");

/* Preemption callback for streaming band processing (returns 1 to yield immediately!) */
typedef int (*uhdr_yield_fn_t)(void *ctx);

/* =========================================================================
 * 1. Pure Freestanding Byte, String, DCIM Folder & Sequence Helpers
 * ========================================================================= */
static inline uh_u16 uh_rd16_le(const uh_u8 *p) {
    return (uh_u16)p[0] | ((uh_u16)p[1] << 8u);
}
static inline uh_u32 uh_rd32_le(const uh_u8 *p) {
    return (uh_u32)p[0] | ((uh_u32)p[1] << 8u) | ((uh_u32)p[2] << 16u) | ((uh_u32)p[3] << 24u);
}
static inline uh_u16 uh_rd16_be(const uh_u8 *p) {
    return ((uh_u16)p[0] << 8u) | (uh_u16)p[1];
}
static inline uh_u32 uh_rd32_be(const uh_u8 *p) {
    return ((uh_u32)p[0] << 24u) | ((uh_u32)p[1] << 16u) | ((uh_u32)p[2] << 8u) | (uh_u32)p[3];
}
static inline void uh_wr16_be(uh_u8 *p, uh_u16 v) {
    p[0] = (uh_u8)(v >> 8u);
    p[1] = (uh_u8)(v & 0xFFu);
}
static inline void uh_wr32_be(uh_u8 *p, uh_u32 v) {
    p[0] = (uh_u8)(v >> 24u);
    p[1] = (uh_u8)((v >> 16u) & 0xFFu);
    p[2] = (uh_u8)((v >> 8u) & 0xFFu);
    p[3] = (uh_u8)(v & 0xFFu);
}

static inline void uh_zero(void *dst, uh_u32 n) {
    uh_u8 *p = (uh_u8 *)dst;
    for (uh_u32 i = 0u; i < n; i++) p[i] = 0u;
}
static inline void uh_copy(void *dst, const void *src, uh_u32 n) {
    uh_u8 *d = (uh_u8 *)dst;
    const uh_u8 *s = (const uh_u8 *)src;
    for (uh_u32 i = 0u; i < n; i++) d[i] = s[i];
}
static inline int uh_memeq(const uh_u8 *a, const uh_u8 *b, uh_u32 n) {
    for (uh_u32 i = 0u; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}
static inline char uh_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}
static inline int uh_streq_ci(const char *a, const char *b) {
    while (*a && *b) {
        if (uh_upper(*a) != uh_upper(*b)) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}
static inline int uh_strcmp_lex(const char *a, const char *b) {
    while (*a && *b) {
        if ((uh_u8)*a != (uh_u8)*b) return ((uh_u8)*a > (uh_u8)*b) ? 1 : -1;
        a++; b++;
    }
    if (*a == *b) return 0;
    return (*a != '\0') ? 1 : -1;
}
static inline uh_u32 uh_append_ch(char *dst, uh_u32 pos, uh_u32 cap, char c) {
    if (pos + 1u < cap) { dst[pos++] = c; dst[pos] = '\0'; }
    return pos;
}
static inline uh_u32 uh_append_str(char *dst, uh_u32 pos, uh_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}
static inline uh_u32 uh_append_u32(char *dst, uh_u32 pos, uh_u32 cap, uh_u32 v) {
    char tmp[12];
    uh_u32 n = 0u;
    if (v == 0u) return uh_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u) pos = uh_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}
static inline uh_u32 uh_append_u32_pad4(char *dst, uh_u32 pos, uh_u32 cap, uh_u32 v) {
    if (v < 10u)   pos = uh_append_str(dst, pos, cap, "000");
    else if (v < 100u)  pos = uh_append_str(dst, pos, cap, "00");
    else if (v < 1000u) pos = uh_append_ch(dst, pos, cap, '0');
    return uh_append_u32(dst, pos, cap, v);
}
static inline uh_u32 uh_append_ev_fixed6(char *dst, uh_u32 pos, uh_u32 cap, uh_u32 milli) {
    uh_u32 whole = milli / 1000u;
    uh_u32 frac  = milli % 1000u;
    pos = uh_append_u32(dst, pos, cap, whole);
    pos = uh_append_ch(dst, pos, cap, '.');
    pos = uh_append_ch(dst, pos, cap, (char)('0' + (frac / 100u) % 10u));
    pos = uh_append_ch(dst, pos, cap, (char)('0' + (frac / 10u) % 10u));
    pos = uh_append_ch(dst, pos, cap, (char)('0' + (frac % 10u)));
    pos = uh_append_str(dst, pos, cap, "000");
    return pos;
}

/* Classify valid DCF/Sony camera DCIM subfolder (100MSDCF, 101MSDCF, 10050829 date folders, etc.),
 * strictly excluding all mod output folders (105UHDR, 104CDNG, 103RAWN, 102MOTN, 101CLEAN)! */
static inline int uhdr_is_camera_dcim_dir(const char *name) {
    if (!name || name[0] == '.' || name[0] == '\0') return 0;
    uh_u32 len = 0u;
    while (name[len] != '\0' && len < 16u) len++;
    if (len != 8u) return 0; /* DCF 2.0 camera folders are strictly 8 chars: NNNXXXXX */
    if (name[0] < '1' || name[0] > '9' ||
        name[1] < '0' || name[1] > '9' ||
        name[2] < '0' || name[2] > '9') return 0;
    if (uh_streq_ci(name, "105UHDR")  ||
        uh_streq_ci(name, "104CDNG")  ||
        uh_streq_ci(name, "103RAWN")  ||
        uh_streq_ci(name, "102MOTN")  ||
        uh_streq_ci(name, "101CLEAN") ||
        uh_streq_ci(name, "106AUDIO")) return 0;
    /* Also exclude 7-char mod prefixes if ever padded (e.g. 105UHDR0) or suffix check */
    if ((uh_upper(name[3]) == 'U' && uh_upper(name[4]) == 'H' && uh_upper(name[5]) == 'D' && uh_upper(name[6]) == 'R') ||
        (uh_upper(name[3]) == 'C' && uh_upper(name[4]) == 'D' && uh_upper(name[5]) == 'N' && uh_upper(name[6]) == 'G') ||
        (uh_upper(name[3]) == 'R' && uh_upper(name[4]) == 'A' && uh_upper(name[5]) == 'W' && uh_upper(name[6]) == 'N') ||
        (uh_upper(name[3]) == 'M' && uh_upper(name[4]) == 'O' && uh_upper(name[5]) == 'T' && uh_upper(name[6]) == 'N') ||
        (uh_upper(name[3]) == 'C' && uh_upper(name[4]) == 'L' && uh_upper(name[5]) == 'E' && uh_upper(name[6]) == 'A')) {
        return 0;
    }
    return 1;
}

/* Parse reboot-safe sequence number from `UHDR0001.JPG` (or legacy `UHDR1.JPG`) in 105UHDR */
static inline int uhdr_parse_out_seq(const char *name, uh_u32 *out_seq) {
    if (!name || !out_seq) return 0;
    if (uh_upper(name[0]) != 'U' || uh_upper(name[1]) != 'H' ||
        uh_upper(name[2]) != 'D' || uh_upper(name[3]) != 'R') return 0;
    uh_u32 i = 4u, val = 0u, digs = 0u;
    while (name[i] >= '0' && name[i] <= '9' && digs < 9u) {
        val = val * 10u + (uh_u32)(name[i] - '0');
        i++; digs++;
    }
    if (digs == 0u || name[i] != '.') return 0;
    if (uh_upper(name[i + 1u]) != 'J' || uh_upper(name[i + 2u]) != 'P' ||
        uh_upper(name[i + 3u]) != 'G' || name[i + 4u] != '\0') return 0;
    *out_seq = val;
    return 1;
}

/* Format zero-padded 4+ digit output filename: e.g. seq=1, ext=".JPG" -> "UHDR0001.JPG" */
static inline uh_u32 uhdr_format_out_name(char *dst, uh_u32 cap, uh_u32 seq, const char *ext) {
    uh_u32 p = 0u;
    dst[0] = '\0';
    p = uh_append_str(dst, p, cap, "UHDR");
    p = uh_append_u32_pad4(dst, p, cap, seq);
    p = uh_append_str(dst, p, cap, ext ? ext : ".JPG");
    return p;
}

/* Extract basename component after final '/' (or '\') for Ver. 2.01 Fsys_Rename(old_full, new_basename)! */
static inline const char *uhdr_path_basename(const char *path) {
    if (!path) return "";
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

/* Format FAT/PrFILE2-safe In-Place temp/backup path (NO leading dot: `<cam_dir>/<stem><ext>`). */
static inline uh_u32 uhdr_format_inplace_side_path(char *dst, uh_u32 cap,
                                                   const char *cam_dir, const char *stem, const char *ext) {
    if (!dst || cap < 2u) return 0u;
    uh_u32 p = 0u;
    dst[0] = '\0';
    p = uh_append_str(dst, p, cap, cam_dir);
    p = uh_append_ch(dst, p, cap, '/');
    p = uh_append_str(dst, p, cap, stem);
    p = uh_append_str(dst, p, cap, ext);
    return p;
}

/* Format Ver. 2.01 libInfraFsys.so DCIM root (e.g. 'A' -> "A:/DCIM"). Returns length or 0 if invalid drive. */
static inline uh_u32 uhdr_format_fsys_dcim_root(char *dst, uh_u32 cap, char drv) {
    if (!dst || cap < 8u || drv < 'A' || drv > 'Z') {
        if (dst && cap > 0u) dst[0] = '\0';
        return 0u;
    }
    uh_u32 p = 0u;
    dst[0] = '\0';
    p = uh_append_ch(dst, p, cap, drv);
    p = uh_append_str(dst, p, cap, ":/DCIM");
    return p;
}

/* Classify newest DCIM subfolder stems into RAW+JPG ready vs JPEG-only vs RAW-only! */
static inline uh_u32 uhdr_classify_dcim_pair(int has_arw, const char *best_arw_stem,
                                             int has_jpg, const char *best_jpg_stem,
                                             int arw_has_jpg, int jpg_has_arw) {
    if (has_jpg && !jpg_has_arw) {
        if (!has_arw || (best_jpg_stem && best_arw_stem && uh_strcmp_lex(best_jpg_stem, best_arw_stem) > 0)) {
            return (uh_u32)UHDR_SCAN_JPG_ONLY;
        }
    }
    if (has_arw && !arw_has_jpg) {
        if (!has_jpg || (best_arw_stem && best_jpg_stem && uh_strcmp_lex(best_arw_stem, best_jpg_stem) >= 0)) {
            return (uh_u32)UHDR_SCAN_RAW_ONLY;
        }
    }
    if (has_arw && arw_has_jpg) {
        return (uh_u32)UHDR_SCAN_PAIR_READY;
    }
    return (uh_u32)UHDR_SCAN_NONE;
}

/* Format user-facing UX_PRIO_ACTION save confirmation toast (<= 47 B UXMB_TEXT_CAP). */
static inline uh_u32 uhdr_format_save_toast(char *dst, uh_u32 cap, uh_u32 mode, uh_u32 saved_seq) {
    if (!dst || cap < 2u) return 0u;
    uh_u32 p = 0u;
    dst[0] = '\0';
    if (mode == (uh_u32)UHDR_MODE_INPLACE_20) {
        return uh_append_str(dst, p, cap, "UHDR \xC2\xB7 IN-PLACE +2EV SAVED");
    }
    p = uh_append_str(dst, p, cap, "UHDR \xC2\xB7 SAVED 105UHDR/UHDR");
    p = uh_append_u32_pad4(dst, p, cap, saved_seq);
    return p;
}

/* File-size stability barrier: returns 1 ONLY when STILL_STAT == 0 AND (stem, arw_sz, jpg_sz)
 * remain identical across >= UHDR_STABLE_POLLS_REQ consecutive polls! */
static inline int uhdr_barrier_step(uhdr_size_barrier_t *b, uh_u32 still_stat,
                                    uh_u32 stem_hash, uh_u64 arw_sz, uh_u64 jpg_sz) {
    if (!b || still_stat != 0u || stem_hash == 0u || arw_sz < 4096ULL || jpg_sz < 64ULL) {
        if (b) { b->stem_hash = 0u; b->stable_polls = 0u; b->last_arw_sz = 0ULL; b->last_jpg_sz = 0ULL; }
        return 0;
    }
    if (b->stem_hash == stem_hash && b->last_arw_sz == arw_sz && b->last_jpg_sz == jpg_sz) {
        if (b->stable_polls < 1000u) b->stable_polls++;
    } else {
        b->stem_hash    = stem_hash;
        b->last_arw_sz  = arw_sz;
        b->last_jpg_sz  = jpg_sz;
        b->stable_polls = 1u;
    }
    return (b->stable_polls >= UHDR_STABLE_POLLS_REQ) ? 1 : 0;
}

/* =========================================================================
 * 2. Mode Configuration & Pure-Integer log2 Q12 Luminance Gain Math (0 FP!)
 * ========================================================================= */
static inline uh_u32 uhdr_mode_headroom_milli(uh_u32 mode) {
    switch (mode) {
        case UHDR_MODE_EV15:       return 1500u; /* +1.5 EV */
        case UHDR_MODE_EV20:       return 2000u; /* +2.0 EV */
        case UHDR_MODE_EV30:       return 3000u; /* +3.0 EV */
        case UHDR_MODE_NIGHT_15MP: return 2500u; /* +2.5 EV Night Pure HDR 15MP */
        case UHDR_MODE_INPLACE_20: return 2000u; /* +2.0 EV In-Place */
        default:                   return 0u;
    }
}

static inline void uhdr_configure_params(uh_u32 mode, uh_u32 raw_w, uh_u32 raw_h, uhdr_params_t *out) {
    uh_zero(out, (uh_u32)sizeof(*out));
    out->mode              = mode;
    out->headroom_ev_milli = uhdr_mode_headroom_milli(mode);
    out->is_night_15mp     = (mode == (uh_u32)UHDR_MODE_NIGHT_15MP) ? 1u : 0u;
    out->in_place          = (mode == (uh_u32)UHDR_MODE_INPLACE_20) ? 1u : 0u;

    uh_u32 div = 8u;
    if (raw_w < 128u || raw_h < 128u) div = 2u;
    else if (raw_w < 1024u || raw_h < 1024u) div = 4u;

    uh_u32 gw = ((raw_w / div) + 7u) & ~7u;
    uh_u32 gh = ((raw_h / div) + 7u) & ~7u;
    if (gw < 8u) gw = 8u;
    if (gh < 8u) gh = 8u;
    if (gw > UHDR_MAX_GM_W) gw = UHDR_MAX_GM_W;
    if (gh > UHDR_MAX_GM_H) gh = UHDR_MAX_GM_H;
    out->scale_div = div;
    out->gm_w      = gw;
    out->gm_h      = gh;
}

static inline uh_i32 uhdr_log2_u32_q12(uh_u32 x) {
    static const uh_u16 k_log2_lut[17] = {
           0u,  358u,  696u, 1016u, 1319u, 1608u, 1884u, 2148u,
        2401u, 2644u, 2878u, 3104u, 3322u, 3533u, 3737u, 3934u, 4096u
    };
    if (x == 0u) return 0;
    uh_u32 msb = 31u - (uh_u32)__builtin_clz(x);
    uh_u32 frac8 = (msb >= 8u) ? ((x >> (msb - 8u)) & 0xFFu) : ((x << (8u - msb)) & 0xFFu);
    uh_u32 idx = frac8 >> 4u;
    uh_u32 rem = frac8 & 0x0Fu;
    uh_u32 y0  = k_log2_lut[idx];
    uh_u32 y1  = k_log2_lut[idx + 1u];
    uh_u32 frac_q12 = y0 + (((y1 - y0) * rem + 8u) >> 4u);
    return (uh_i32)(msb * 4096u + frac_q12);
}

static inline uh_u32 uhdr_headroom_lin_q10(uh_u32 ev_milli) {
    if (ev_milli <= 1500u) return 2896u;
    if (ev_milli <= 2000u) return 4096u;
    if (ev_milli <= 2500u) return 5793u;
    return 8192u;
}

static inline uh_u8 uhdr_luma_to_gain_u8(uh_u32 y_q14, uh_u32 headroom_ev_milli, uh_u32 is_night_15mp) {
    if (headroom_ev_milli == 0u) return 0u;
    if (y_q14 > 16384u) y_q14 = 16384u;

    uh_u32 gate = is_night_15mp ? 1638u : 1311u;
    if (y_q14 <= gate) return 0u;

    uh_u32 h_lin_q10 = uhdr_headroom_lin_q10(headroom_ev_milli);
    uh_u32 t_q14 = ((y_q14 - gate) * 16384u) / (16384u - gate);
    uh_u32 t2_q14 = (uh_u32)(((uh_u64)t_q14 * (uh_u64)t_q14) >> 14u);
    uh_u32 boost_q10 = 1024u + (uh_u32)(((uh_u64)(h_lin_q10 - 1024u) * (uh_u64)t2_q14) >> 14u);

    uh_u32 y_hdr_q14 = (uh_u32)(((uh_u64)y_q14 * (uh_u64)boost_q10) >> 10u);
    uh_u32 y_sdr_q14 = (y_q14 > 16384u) ? 16384u : y_q14;

    uh_u32 num = y_hdr_q14 + 256u;
    uh_u32 den = y_sdr_q14 + 256u;
    if (num <= den) return 0u;

    uh_i32 log2_gain_q12 = uhdr_log2_u32_q12(num) - uhdr_log2_u32_q12(den);
    if (log2_gain_q12 <= 0) return 0u;

    uh_u32 max_ev_q12 = (headroom_ev_milli * 4096u + 500u) / 1000u;
    if (max_ev_q12 == 0u) return 0u;

    uh_u32 code = ((uh_u32)log2_gain_q12 * 255u + (max_ev_q12 >> 1u)) / max_ev_q12;
    return (code > 255u) ? 255u : (uh_u8)code;
}

/* =========================================================================
 * 3. Sony 14-Bit ARW Header & SR2SubIFD Parser (256 KB Probe, 32 KB Scratch!)
 * ========================================================================= */
static inline void uhdr_sony_decrypt_words(uh_u32 *data, uh_u32 n_words, uh_u32 key) {
    uh_u32 pad[128];
    for (uh_u32 p = 0u; p < 4u; p++) {
        key = key * 48828125u + 1u;
        pad[p] = key;
    }
    pad[3] = (pad[3] << 16u) | ((pad[0] ^ pad[2]) >> 16u);
    for (uh_u32 p = 4u; p < 127u; p++) {
        pad[p] = (pad[p - 4u] ^ pad[p - 2u]) << 1u | (pad[p - 4u] ^ pad[p - 2u]) >> 31u;
    }
    for (uh_u32 p = 0u; p < 127u; p++) {
        uh_u32 v = pad[p];
        pad[p] = ((v & 0x000000FFu) << 24u) | ((v & 0x0000FF00u) << 8u) |
                 ((v & 0x00FF0000u) >> 8u)  | ((v & 0xFF000000u) >> 24u);
    }
    uh_u32 p = 127u;
    for (uh_u32 i = 0u; i < n_words; i++) {
        uh_u32 idx = p & 127u;
        pad[idx] = pad[(p - 127u) & 127u] ^ pad[(p - 127u + 64u) & 127u];
        data[i] ^= pad[idx];
        p++;
    }
}

typedef struct {
    uh_u32 subifd;
    uh_u32 exif_ifd;
    uh_u32 makernote_off;
    uh_u32 sr2_off;
    uh_u32 sr2_len;
    uh_u32 sr2_key;
} uhdr_ifd_ptrs_t;

static inline uh_u32 uhdr_parse_arw_ifd(const uh_u8 *buf, uh_u32 len, uh_u32 ifd_off,
                                        uhdr_arw_info_t *out, uhdr_ifd_ptrs_t *ptrs) {
    if (ifd_off + 2u > len) return 0u;
    uh_u16 nent = uh_rd16_le(buf + ifd_off);
    if (nent > 512u || ifd_off + 2u + (uh_u32)nent * 12u > len) return 0u;

    uh_u32 found_cfa = 0u;
    for (uh_u16 i = 0u; i < nent; i++) {
        const uh_u8 *e = buf + ifd_off + 2u + (uh_u32)i * 12u;
        uh_u16 tag  = uh_rd16_le(e + 0u);
        uh_u16 type = uh_rd16_le(e + 2u);
        uh_u32 cnt  = uh_rd32_le(e + 4u);
        uh_u32 val  = uh_rd32_le(e + 8u);
        uh_u32 v16  = (type == 3u && cnt == 1u) ? (uh_u32)uh_rd16_le(e + 8u) : val;

        if (tag == 0x0100u) out->width = v16;
        else if (tag == 0x0101u) out->height = v16;
        else if (tag == 0x0102u) out->bits_per_sample = v16;
        else if (tag == 0x0103u) out->compression = v16;
        else if (tag == 0x0106u && v16 == 32803u) found_cfa = 1u;
        else if (tag == 0x0111u) {
            out->strip_offset = (cnt == 1u) ? v16 : ((val + 4u <= len) ? uh_rd32_le(buf + val) : 0u);
        } else if (tag == 0x0117u) {
            if (cnt == 1u) out->strip_bytes = v16;
            else if (val + cnt * 4u <= len && type == 4u) {
                uh_u32 sum = 0u;
                for (uh_u32 k = 0u; k < cnt && k < 4096u; k++) sum += uh_rd32_le(buf + val + k * 4u);
                out->strip_bytes = sum;
            }
        } else if (tag == 0x014Au && ptrs && ptrs->subifd == 0u) {
            ptrs->subifd = (cnt == 1u) ? val : ((val + 4u <= len) ? uh_rd32_le(buf + val) : 0u);
        } else if (tag == 0x8769u && ptrs && ptrs->exif_ifd == 0u) {
            ptrs->exif_ifd = val;
        } else if (tag == 0x927Cu && ptrs && ptrs->makernote_off == 0u) {
            ptrs->makernote_off = val;
        } else if (tag == 0xC61Au) {
            if (cnt == 1u) out->black_level = v16;
            else if (type == 3u && val + 2u <= len) out->black_level = uh_rd16_le(buf + val);
            else if (type == 4u && val + 4u <= len) out->black_level = uh_rd32_le(buf + val);
        } else if (tag == 0xC61Du) {
            out->white_level = v16;
        } else if (tag == 0x7200u && ptrs) {
            ptrs->sr2_off = val;
        } else if (tag == 0x7201u && ptrs) {
            ptrs->sr2_len = val;
        } else if (tag == 0x7221u && ptrs) {
            ptrs->sr2_key = val;
        }
    }
    return found_cfa;
}

static inline uh_u32 uhdr_parse_arw_header(const uh_u8 *buf, uh_u32 len, uh_u64 file_size,
                                           uh_u32 *sr2_scratch_words,
                                           uhdr_arw_info_t *out) {
    if (!buf || !out || !sr2_scratch_words || len < 16u) return (uh_u32)UHDR_ERR_BAD_ARW;
    uh_zero(out, (uh_u32)sizeof(*out));
    out->black_level = 512u;
    out->white_level = 16383u;
    out->wb_q10[0] = 2304u; out->wb_q10[1] = 1024u;
    out->wb_q10[2] = 1024u; out->wb_q10[3] = 1680u;

    if (buf[0] != 'I' || buf[1] != 'I' || uh_rd16_le(buf + 2u) != 42u) {
        return (uh_u32)UHDR_ERR_BAD_ARW;
    }
    uh_u32 ifd0 = uh_rd32_le(buf + 4u);
    uhdr_ifd_ptrs_t ptrs;
    uh_zero(&ptrs, (uh_u32)sizeof(ptrs));

    uh_u32 found_cfa = uhdr_parse_arw_ifd(buf, len, ifd0, out, &ptrs);
    if (!found_cfa && ptrs.subifd != 0u && ptrs.subifd < len) {
        uhdr_arw_info_t sub;
        uh_copy(&sub, out, (uh_u32)sizeof(sub));
        sub.width = sub.height = sub.strip_offset = sub.strip_bytes = 0u;
        if (uhdr_parse_arw_ifd(buf, len, ptrs.subifd, &sub, &ptrs) ||
            (sub.width >= UHDR_MIN_RAW_W && sub.strip_offset > 0u)) {
            uh_copy(out, &sub, (uh_u32)sizeof(sub));
        }
    }
    /* Follow ExifIFD (0x8769) and Sony MakerNote (0x927C) for SR2SubIFD pointers if not in IFD0/SubIFD */
    if (ptrs.sr2_off == 0u && ptrs.exif_ifd != 0u && ptrs.exif_ifd < len) {
        uhdr_arw_info_t dummy;
        uh_copy(&dummy, out, (uh_u32)sizeof(dummy));
        (void)uhdr_parse_arw_ifd(buf, len, ptrs.exif_ifd, &dummy, &ptrs);
    }
    if (ptrs.sr2_off == 0u && ptrs.makernote_off != 0u && ptrs.makernote_off + 16u <= len) {
        uh_u32 mn_ifd = ptrs.makernote_off;
        /* Skip "SONY DSC \0\0\0" 12-byte MakerNote prefix if present */
        if (uh_memeq(buf + mn_ifd, (const uh_u8 *)"SONY DSC ", 9u)) mn_ifd += 12u;
        if (mn_ifd < len) {
            uhdr_arw_info_t dummy;
            uh_copy(&dummy, out, (uh_u32)sizeof(dummy));
            (void)uhdr_parse_arw_ifd(buf, len, mn_ifd, &dummy, &ptrs);
        }
    }

    /* Decrypt Sony SR2SubIFD (up to 32 KB inside scratch, ZERO stack bloat!) */
    if (ptrs.sr2_off >= 16u && ptrs.sr2_len >= 16u &&
        ptrs.sr2_len <= UHDR_SR2_MAX_BYTES &&
        ptrs.sr2_off + ptrs.sr2_len <= len) {
        uh_u32 nw = ptrs.sr2_len >> 2u;
        for (uh_u32 i = 0u; i < nw; i++) {
            sr2_scratch_words[i] = uh_rd32_le(buf + ptrs.sr2_off + i * 4u);
        }
        if (ptrs.sr2_key != 0u) uhdr_sony_decrypt_words(sr2_scratch_words, nw, ptrs.sr2_key);
        const uh_u8 *sb = (const uh_u8 *)sr2_scratch_words;
        uh_u16 nsr = uh_rd16_le(sb);
        if (nsr > 0u && nsr <= 256u && 2u + (uh_u32)nsr * 12u <= ptrs.sr2_len) {
            for (uh_u16 i = 0u; i < nsr; i++) {
                const uh_u8 *e = sb + 2u + (uh_u32)i * 12u;
                uh_u16 tag = uh_rd16_le(e);
                uh_u32 cnt = uh_rd32_le(e + 4u);
                uh_u32 val = uh_rd32_le(e + 8u);
                if (tag == 0x7310u && cnt >= 4u && val >= ptrs.sr2_off &&
                    (val - ptrs.sr2_off) + 8u <= ptrs.sr2_len) {
                    const uh_u8 *bp = sb + (val - ptrs.sr2_off);
                    uh_u32 b0 = uh_rd16_le(bp);
                    if (b0 > 0u && b0 < 4096u) out->black_level = b0;
                } else if (tag == 0x7313u && cnt >= 4u && val >= ptrs.sr2_off &&
                           (val - ptrs.sr2_off) + 8u <= ptrs.sr2_len) {
                    const uh_u8 *wp = sb + (val - ptrs.sr2_off);
                    uh_u32 r  = uh_rd16_le(wp + 0u);
                    uh_u32 g1 = uh_rd16_le(wp + 2u);
                    uh_u32 g2 = uh_rd16_le(wp + 4u);
                    uh_u32 b  = uh_rd16_le(wp + 6u);
                    uh_u32 g  = (g1 + g2) >> 1u;
                    if (g >= 64u && r >= 64u && b >= 64u) {
                        out->wb_q10[0] = (r * 1024u) / g;
                        out->wb_q10[1] = 1024u;
                        out->wb_q10[2] = 1024u;
                        out->wb_q10[3] = (b * 1024u) / g;
                        out->wb_from_sr2 = 1u;
                    }
                }
            }
        }
    }

    if (out->compression != 1u) return (uh_u32)UHDR_ERR_UNSUP_COMP;
    if (out->bits_per_sample != 14u && out->bits_per_sample != 16u) return (uh_u32)UHDR_ERR_BAD_ARW;
    if (out->width < UHDR_MIN_RAW_W || out->width > UHDR_MAX_RAW_W ||
        out->height < UHDR_MIN_RAW_H || out->height > UHDR_MAX_RAW_H ||
        (out->width & 1u) != 0u || (out->height & 1u) != 0u) {
        return (uh_u32)UHDR_ERR_BAD_ARW;
    }
    uh_u64 need = (uh_u64)out->width * (uh_u64)out->height * 2ULL;
    if (out->strip_offset == 0u || (uh_u64)out->strip_offset + need > file_size) {
        return (uh_u32)UHDR_ERR_BAD_ARW;
    }
    if (out->white_level <= out->black_level + 64u) out->white_level = 16383u;
    return (uh_u32)UHDR_OK;
}

/* =========================================================================
 * 4. Sony JPEG + CIPA DC-007 MPF Parser (STRICT Truncation Rejection!)
 * ========================================================================= */
static inline uh_u32 uhdr_parse_sony_jpeg_buf(const uh_u8 *buf, uh_u32 buf_len, uh_u32 file_len,
                                              uhdr_jpeg_info_t *out) {
    if (!buf || !out || buf_len < 16u || file_len < 16u) return (uh_u32)UHDR_ERR_BAD_JPEG;
    uh_zero(out, (uh_u32)sizeof(*out));
    if (buf[0] != 0xFFu || buf[1] != 0xD8u) return (uh_u32)UHDR_ERR_BAD_JPEG;

    out->insert_off = 2u;
    uh_u32 pos = 2u;
    while (pos + 4u <= buf_len) {
        if (buf[pos] != 0xFFu) break;
        while (pos < buf_len && buf[pos] == 0xFFu) pos++;
        if (pos >= buf_len) break;
        uh_u8 marker = buf[pos++];
        if (marker == 0xD9u) { out->primary_end = pos; break; }
        if (marker == 0xDAu) break; /* SOS: header scan done */
        if (pos + 2u > buf_len) return (uh_u32)UHDR_ERR_BAD_JPEG;
        uh_u16 seg_len = uh_rd16_be(buf + pos);
        if (seg_len < 2u || pos + seg_len > buf_len) return (uh_u32)UHDR_ERR_BAD_JPEG;
        const uh_u8 *seg = buf + pos + 2u;
        uh_u32 pay_len = (uh_u32)seg_len - 2u;

        if (marker == 0xE0u) {
            out->insert_off = pos + seg_len;
        } else if (marker == 0xE1u) {
            if (pay_len >= 6u && uh_memeq(seg, (const uh_u8 *)"Exif\0\0", 6u)) {
                out->insert_off = pos + seg_len;
            } else if (pay_len >= 29u &&
                       uh_memeq(seg, (const uh_u8 *)"http://ns.adobe.com/xap/1.0/\0", 29u)) {
                for (uh_u32 k = 29u; k + 6u <= pay_len; k++) {
                    if (uh_memeq(seg + k, (const uh_u8 *)"hdrgm:", 6u)) { out->has_xmp = 1u; break; }
                }
            }
        } else if (marker == 0xE2u && pay_len >= 24u &&
                   uh_memeq(seg, (const uh_u8 *)"MPF\0", 4u)) {
            out->has_mpf     = 1u;
            out->mpf_seg_off = pos - 2u;
            out->mpf_seg_len = (uh_u32)seg_len + 2u;
            const uh_u8 *tiff = seg + 4u;
            uh_u32 tiff_len   = pay_len - 4u;
            uh_u32 tiff_file_base = (pos + 2u) + 4u;
            int is_be = (tiff[0] == 'M' && tiff[1] == 'M');
            int is_le = (tiff[0] == 'I' && tiff[1] == 'I');
            if ((!is_be && !is_le) || tiff_len < 12u) return (uh_u32)UHDR_ERR_BAD_JPEG;
            uh_u32 ifd = is_be ? uh_rd32_be(tiff + 4u) : uh_rd32_le(tiff + 4u);
            if (ifd + 2u > tiff_len) return (uh_u32)UHDR_ERR_BAD_JPEG;
            uh_u16 cnt = is_be ? uh_rd16_be(tiff + ifd) : uh_rd16_le(tiff + ifd);
            uh_u32 n_imgs = 0u, mpe_off = 0u;
            for (uh_u16 i = 0u; i < cnt && ifd + 2u + (uh_u32)(i + 1u) * 12u <= tiff_len; i++) {
                const uh_u8 *e = tiff + ifd + 2u + (uh_u32)i * 12u;
                uh_u16 tag = is_be ? uh_rd16_be(e) : uh_rd16_le(e);
                uh_u32 val = is_be ? uh_rd32_be(e + 8u) : uh_rd32_le(e + 8u);
                if (tag == 0xB001u) n_imgs = val;
                else if (tag == 0xB002u) mpe_off = val;
            }
            /* STRICT truncation guard: if MPF is present, Entry 0 & Entry 1 MUST lie within file_len! */
            if (n_imgs == 0u || mpe_off + 16u > tiff_len) return (uh_u32)UHDR_ERR_BAD_JPEG;
            uh_u32 p0_sz = is_be ? uh_rd32_be(tiff + mpe_off + 4u) : uh_rd32_le(tiff + mpe_off + 4u);
            if (p0_sz < 64u || p0_sz > file_len) return (uh_u32)UHDR_ERR_BAD_JPEG;
            out->primary_end = p0_sz;

            if (n_imgs >= 2u) {
                if (mpe_off + 32u > tiff_len) return (uh_u32)UHDR_ERR_BAD_JPEG;
                const uh_u8 *e1 = tiff + mpe_off + 16u;
                uh_u32 p1_sz  = is_be ? uh_rd32_be(e1 + 4u) : uh_rd32_le(e1 + 4u);
                uh_u32 p1_rel = is_be ? uh_rd32_be(e1 + 8u) : uh_rd32_le(e1 + 8u);
                uh_u64 p1_abs = (uh_u64)tiff_file_base + (uh_u64)p1_rel;
                if (p1_sz < 32u || p1_abs < (uh_u64)p0_sz || p1_abs + (uh_u64)p1_sz > (uh_u64)file_len) {
                    return (uh_u32)UHDR_ERR_BAD_JPEG;
                }
                out->preview_off = (uh_u32)p1_abs;
                out->preview_len = p1_sz;
            }
        } else if ((marker == 0xC0u || marker == 0xC2u) && pay_len >= 5u) {
            out->jpeg_h = uh_rd16_be(seg + 1u);
            out->jpeg_w = uh_rd16_be(seg + 3u);
        }
        pos += seg_len;
    }

    if (out->primary_end == 0u) {
        if (buf_len == file_len) {
            for (uh_u32 k = pos; k + 1u < buf_len; k++) {
                if (buf[k] == 0xFFu && buf[k + 1u] == 0xD9u) {
                    out->primary_end = k + 2u;
                    break;
                }
            }
            if (out->primary_end == 0u) return (uh_u32)UHDR_ERR_BAD_JPEG;
        } else {
            out->primary_end = file_len; /* Caller MUST verify trailing FF D9 via pread64! */
        }
    }
    return (uh_u32)UHDR_OK;
}

/* =========================================================================
 * 5. Streaming Band Gain Map Computation + Night 15MP 3x3 Smoother (0 FP!)
 * ========================================================================= */
static inline void uhdr_process_raw_band(const uh_u16 *band_px, uh_u32 band_y0, uh_u32 band_h,
                                         const uhdr_arw_info_t *arw, const uhdr_params_t *p,
                                         uh_u8 *gm_buf) {
    uh_u32 w   = arw->width;
    uh_u32 bl  = arw->black_level;
    uh_u32 rng = (arw->white_level > bl) ? (arw->white_level - bl) : 15871u;
    uh_u32 wb_r = arw->wb_q10[0], wb_g = arw->wb_q10[1], wb_b = arw->wb_q10[3];
    uh_u32 div  = p->scale_div;
    uh_u32 gy0  = band_y0 / div;
    uh_u32 gy1  = (band_y0 + band_h + div - 1u) / div;
    if (gy1 > p->gm_h) gy1 = p->gm_h;

    for (uh_u32 gy = gy0; gy < gy1; gy++) {
        uh_u32 sy0 = gy * div;
        if (sy0 < band_y0 || sy0 >= band_y0 + band_h) continue;
        uh_u32 sy1 = sy0 + div;
        if (sy1 > band_y0 + band_h) sy1 = band_y0 + band_h;
        for (uh_u32 gx = 0u; gx < p->gm_w; gx++) {
            uh_u32 sx0 = gx * div;
            if (sx0 >= w) sx0 = (w >= 2u) ? (w - 2u) : 0u;
            uh_u32 sx1 = sx0 + div;
            if (sx1 > w) sx1 = w;
            sx0 &= ~1u;
            uh_u64 acc_y = 0ULL;
            uh_u32 cnt   = 0u;

            for (uh_u32 y = (sy0 & ~1u); y + 1u < sy1; y += 2u) {
                if (y < band_y0) continue;
                const uh_u16 *r0 = band_px + (y - band_y0) * w;
                const uh_u16 *r1 = band_px + (y + 1u - band_y0) * w;
                for (uh_u32 x = sx0; x + 1u < sx1; x += 2u) {
                    uh_u32 rv  = (r0[x]      > bl) ? (uh_u32)(r0[x]      - bl) : 0u;
                    uh_u32 g1v = (r0[x + 1u] > bl) ? (uh_u32)(r0[x + 1u] - bl) : 0u;
                    uh_u32 g2v = (r1[x]      > bl) ? (uh_u32)(r1[x]      - bl) : 0u;
                    uh_u32 bv  = (r1[x + 1u] > bl) ? (uh_u32)(r1[x + 1u] - bl) : 0u;
                    uh_u32 gv  = (g1v + g2v) >> 1u;

                    uh_u32 rc = (rv * wb_r) >> 10u;
                    uh_u32 gc = (gv * wb_g) >> 10u;
                    uh_u32 bc = (bv * wb_b) >> 10u;
                    if (rc > rng) rc = rng;
                    if (gc > rng) gc = rng;
                    if (bc > rng) bc = rng;

                    uh_u32 y_lin = (218u * rc + 732u * gc + 74u * bc) >> 10u;
                    acc_y += (uh_u64)y_lin;
                    cnt++;
                }
            }
            uh_u32 y_avg = (cnt > 0u) ? (uh_u32)(acc_y / (uh_u64)cnt) : 0u;
            uh_u32 y_q14 = (uh_u32)(((uh_u64)y_avg * 16384ULL + (uh_u64)(rng >> 1u)) / (uh_u64)rng);
            gm_buf[gy * p->gm_w + gx] = uhdr_luma_to_gain_u8(y_q14, p->headroom_ev_milli, p->is_night_15mp);
        }
    }
}

static inline void uhdr_smooth_gain_map_3x3(uh_u8 *gm, uh_u8 *tmp, uh_u32 w, uh_u32 h) {
    if (!gm || !tmp || w < 3u || h < 3u) return;
    for (uh_u32 y = 0u; y < h; y++) {
        const uh_u8 *sr = gm + y * w;
        uh_u8 *dr = tmp + y * w;
        dr[0] = sr[0];
        for (uh_u32 x = 1u; x + 1u < w; x++) {
            dr[x] = (uh_u8)(((uh_u32)sr[x - 1u] + 2u * (uh_u32)sr[x] + (uh_u32)sr[x + 1u] + 2u) >> 2u);
        }
        dr[w - 1u] = sr[w - 1u];
    }
    for (uh_u32 y = 1u; y + 1u < h; y++) {
        const uh_u8 *r0 = tmp + (y - 1u) * w;
        const uh_u8 *r1 = tmp + y * w;
        const uh_u8 *r2 = tmp + (y + 1u) * w;
        uh_u8 *dr = gm + y * w;
        for (uh_u32 x = 0u; x < w; x++) {
            dr[x] = (uh_u8)(((uh_u32)r0[x] + 2u * (uh_u32)r1[x] + (uh_u32)r2[x] + 2u) >> 2u);
        }
    }
}

/* =========================================================================
 * 6. ISO/TS 21496-1 Binary APP2, Adobe XMP `hdrgm:` & Strict 3-Entry MPF
 * ========================================================================= */
static inline uh_u32 uhdr_build_iso21496_primary_app2(uh_u8 *out, uh_u32 cap) {
    static const char k_urn[28] = "urn:iso:std:iso:ts:21496:-1";
    uh_u32 seg_bytes = 2u + 2u + 28u + 4u;
    if (!out || cap < seg_bytes) return 0u;
    out[0] = 0xFFu; out[1] = 0xE2u;
    uh_wr16_be(out + 2u, (uh_u16)(seg_bytes - 2u));
    uh_copy(out + 4u, k_urn, 28u);
    uh_wr16_be(out + 32u, 0u);
    uh_wr16_be(out + 34u, 0u);
    return seg_bytes;
}

static inline uh_u32 uhdr_build_iso21496_gm_app2(uh_u8 *out, uh_u32 cap, uh_u32 headroom_ev_milli) {
    static const char k_urn[28] = "urn:iso:std:iso:ts:21496:-1";
    uh_u32 seg_bytes = 2u + 2u + 28u + UHDR_ISO21496_PAYLOAD_LEN;
    if (!out || cap < seg_bytes) return 0u;
    out[0] = 0xFFu; out[1] = 0xE2u;
    uh_wr16_be(out + 2u, (uh_u16)(seg_bytes - 2u));
    uh_copy(out + 4u, k_urn, 28u);
    uh_u8 *p = out + 32u;
    uh_wr16_be(p + 0u, 0u);
    uh_wr16_be(p + 2u, 0u);
    p[4] = 0x40u;
    uh_wr32_be(p + 5u,  0u);
    uh_wr32_be(p + 9u,  1000u);
    uh_wr32_be(p + 13u, headroom_ev_milli);
    uh_wr32_be(p + 17u, 1000u);
    uh_wr32_be(p + 21u, 0u);
    uh_wr32_be(p + 25u, 1000u);
    uh_wr32_be(p + 29u, headroom_ev_milli);
    uh_wr32_be(p + 33u, 1000u);
    uh_wr32_be(p + 37u, 1000u);
    uh_wr32_be(p + 41u, 1000u);
    uh_wr32_be(p + 45u, 1u);
    uh_wr32_be(p + 49u, 64u);
    uh_wr32_be(p + 53u, 1u);
    uh_wr32_be(p + 57u, 64u);
    return seg_bytes;
}

static inline uh_u32 uhdr_build_primary_xmp_app1(uh_u8 *out, uh_u32 cap,
                                                 uh_u32 prev_len,
                                                 uh_u32 gm_jpeg_len, uh_u32 headroom_ev_milli,
                                                 uh_u32 is_night_15mp) {
    static const char k_xmp_ns[29] = "http://ns.adobe.com/xap/1.0/";
    if (!out || cap < 512u) return 0u;
    char *s = (char *)(out + 4u + 29u);
    uh_u32 scap = cap - 33u;
    uh_u32 n = 0u;
    s[0] = '\0';
    n = uh_append_str(s, n, scap,
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"
        "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\""
        " xmlns:hdrgm=\"http://ns.adobe.com/hdr-gain-map/1.0/\""
        " xmlns:Container=\"http://ns.google.com/photos/1.0/container/\""
        " xmlns:Item=\"http://ns.google.com/photos/1.0/container/item/\""
        " hdrgm:Version=\"1.0\""
        " hdrgm:GainMapMax=\"");
    n = uh_append_ev_fixed6(s, n, scap, headroom_ev_milli);
    n = uh_append_str(s, n, scap, "\" hdrgm:HDRCapacityMax=\"");
    n = uh_append_ev_fixed6(s, n, scap, headroom_ev_milli);
    n = uh_append_str(s, n, scap, "\" hdrgm:BaseRenditionIsHDR=\"False\"");
    if (is_night_15mp) {
        n = uh_append_str(s, n, scap, " hdrgm:Profile=\"NightPureHDR15MP\"");
    }
    n = uh_append_str(s, n, scap,
        "><Container:Directory><rdf:Seq>"
        "<rdf:li rdf:parseType=\"Resource\"><Container:Item"
        " Item:Semantic=\"Primary\" Item:Mime=\"image/jpeg\" Item:Padding=\"");
    n = uh_append_u32(s, n, scap, prev_len);
    n = uh_append_str(s, n, scap,
        "\"/></rdf:li>"
        "<rdf:li rdf:parseType=\"Resource\"><Container:Item"
        " Item:Semantic=\"GainMap\" Item:Mime=\"image/jpeg\" Item:Length=\"");
    n = uh_append_u32(s, n, scap, gm_jpeg_len);
    n = uh_append_str(s, n, scap,
        "\" Item:Padding=\"0\"/></rdf:li>"
        "</rdf:Seq></Container:Directory>"
        "</rdf:Description></rdf:RDF></x:xmpmeta>");

    uh_u32 seg_len = 2u + 29u + n;
    if (seg_len > 65535u || 2u + seg_len > cap) return 0u;
    out[0] = 0xFFu; out[1] = 0xE1u;
    uh_wr16_be(out + 2u, (uh_u16)seg_len);
    uh_copy(out + 4u, k_xmp_ns, 29u);
    return 2u + seg_len;
}

static inline uh_u32 uhdr_build_gm_xmp_app1(uh_u8 *out, uh_u32 cap, uh_u32 headroom_ev_milli) {
    static const char k_xmp_ns[29] = "http://ns.adobe.com/xap/1.0/";
    if (!out || cap < 512u) return 0u;
    char *s = (char *)(out + 4u + 29u);
    uh_u32 scap = cap - 33u;
    uh_u32 n = 0u;
    s[0] = '\0';
    n = uh_append_str(s, n, scap,
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"
        "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\""
        " xmlns:hdrgm=\"http://ns.adobe.com/hdr-gain-map/1.0/\""
        " hdrgm:Version=\"1.0\""
        " hdrgm:BaseRenditionIsHDR=\"False\""
        " hdrgm:GainMapMin=\"0.000000\""
        " hdrgm:GainMapMax=\"");
    n = uh_append_ev_fixed6(s, n, scap, headroom_ev_milli);
    n = uh_append_str(s, n, scap,
        "\" hdrgm:Gamma=\"1.000000\""
        " hdrgm:OffsetSDR=\"0.015625\""
        " hdrgm:OffsetHDR=\"0.015625\""
        " hdrgm:HDRCapacityMin=\"0.000000\""
        " hdrgm:HDRCapacityMax=\"");
    n = uh_append_ev_fixed6(s, n, scap, headroom_ev_milli);
    n = uh_append_str(s, n, scap, "\"/></rdf:RDF></x:xmpmeta>");

    uh_u32 seg_len = 2u + 29u + n;
    if (seg_len > 65535u || 2u + seg_len > cap) return 0u;
    out[0] = 0xFFu; out[1] = 0xE1u;
    uh_wr16_be(out + 2u, (uh_u16)seg_len);
    uh_copy(out + 4u, k_xmp_ns, 29u);
    return 2u + seg_len;
}

static inline uh_u32 uhdr_build_mpf_3entry_app2(uh_u8 *out, uh_u32 cap,
                                                uh_u32 pri_len,
                                                uh_u32 prev_len, uh_u32 prev_rel_off,
                                                uh_u32 gm_len,   uh_u32 gm_rel_off) {
    uh_u32 total = 4u + UHDR_MPF_APP2_PAYLOAD_LEN;
    if (!out || cap < total) return 0u;
    uh_zero(out, total);
    out[0] = 0xFFu; out[1] = 0xE2u;
    uh_wr16_be(out + 2u, (uh_u16)(UHDR_MPF_APP2_PAYLOAD_LEN + 2u));
    out[4] = 'M'; out[5] = 'P'; out[6] = 'F'; out[7] = 0u;
    uh_u8 *t = out + 8u;
    t[0] = 'M'; t[1] = 'M'; t[2] = 0x00u; t[3] = 0x2Au;
    uh_wr32_be(t + 4u, 8u);
    uh_wr16_be(t + 8u, 3u);
    uh_wr16_be(t + 10u, 0xB000u); uh_wr16_be(t + 12u, 7u); uh_wr32_be(t + 14u, 4u);
    t[18] = '0'; t[19] = '1'; t[20] = '0'; t[21] = '0';
    uh_wr16_be(t + 22u, 0xB001u); uh_wr16_be(t + 24u, 4u); uh_wr32_be(t + 26u, 1u);
    uh_wr32_be(t + 30u, UHDR_MPF_ENTRY_COUNT);
    uh_wr16_be(t + 34u, 0xB002u); uh_wr16_be(t + 36u, 7u); uh_wr32_be(t + 38u, 48u);
    uh_wr32_be(t + 42u, 50u);
    uh_wr32_be(t + 46u, 0u);

    uh_wr32_be(t + 50u, 0x03000000u); uh_wr32_be(t + 54u, pri_len);  uh_wr32_be(t + 58u, 0u);           uh_wr32_be(t + 62u, 0u);
    uh_wr32_be(t + 66u, 0x00010002u); uh_wr32_be(t + 70u, prev_len); uh_wr32_be(t + 74u, prev_rel_off); uh_wr32_be(t + 78u, 0u);
    uh_wr32_be(t + 82u, 0x00000000u); uh_wr32_be(t + 86u, gm_len);   uh_wr32_be(t + 90u, gm_rel_off);   uh_wr32_be(t + 94u, 0u);
    return total;
}

/* =========================================================================
 * 7. Minimal Freestanding Pure-Integer Baseline Grayscale JPEG Encoder
 * ========================================================================= */
typedef struct {
    uh_u8 *out;
    uh_u32 cap, pos, bit_buf, bit_cnt, overflow;
} uhdr_bitw_t;

static inline void uh_bw_put_byte(uhdr_bitw_t *bw, uh_u8 b) {
    if (bw->pos < bw->cap) bw->out[bw->pos++] = b;
    else bw->overflow = 1u;
}

static inline void uh_bw_put_bits(uhdr_bitw_t *bw, uh_u32 code, uh_u32 nbits) {
    if (nbits == 0u || bw->overflow) return;
    bw->bit_buf = (bw->bit_buf << nbits) | (code & ((1u << nbits) - 1u));
    bw->bit_cnt += nbits;
    while (bw->bit_cnt >= 8u) {
        bw->bit_cnt -= 8u;
        uh_u8 b = (uh_u8)((bw->bit_buf >> bw->bit_cnt) & 0xFFu);
        uh_bw_put_byte(bw, b);
        if (b == 0xFFu) uh_bw_put_byte(bw, 0x00u);
    }
}

static inline void uh_bw_flush(uhdr_bitw_t *bw) {
    if (bw->bit_cnt > 0u) {
        uh_u32 pad = 8u - bw->bit_cnt;
        uh_bw_put_bits(bw, (1u << pad) - 1u, pad);
    }
}

static inline uh_u32 uh_bit_cat(uh_i32 v, uh_u32 *bits_out) {
    uh_i32 av = (v < 0) ? -v : v;
    if (av == 0) { *bits_out = 0u; return 0u; }
    uh_u32 n = 0u;
    uh_i32 t = av;
    while (t > 0) { n++; t >>= 1; }
    *bits_out = (v < 0) ? (uh_u32)(v + (1 << n) - 1) : (uh_u32)v;
    return n;
}

static inline void uh_build_huff_lut(const uh_u8 bits[16], const uh_u8 *vals,
                                     uh_u16 *codes, uh_u8 *lens, uh_u32 max_sym) {
    for (uh_u32 i = 0u; i < max_sym; i++) { codes[i] = 0u; lens[i] = 0u; }
    uh_u32 code = 0u, idx = 0u;
    for (uh_u32 len = 1u; len <= 16u; len++) {
        for (uh_u32 j = 0u; j < bits[len - 1u]; j++) {
            uh_u8 sym = vals[idx++];
            if (sym < max_sym) { codes[sym] = (uh_u16)code; lens[sym] = (uh_u8)len; }
            code++;
        }
        code <<= 1u;
    }
}

static inline void uhdr_fdct_8x8_int(const uh_i32 in[64], uh_i32 out[64]) {
    static const uh_i16 k_cos_q10[8][8] = {
        {  362,  362,  362,  362,  362,  362,  362,  362 },
        {  502,  426,  284,  100, -100, -284, -426, -502 },
        {  473,  196, -196, -473, -473, -196,  196,  473 },
        {  426, -100, -502, -284,  284,  502,  100, -426 },
        {  362, -362, -362,  362,  362, -362, -362,  362 },
        {  284, -502,  100,  426, -426, -100,  502, -284 },
        {  196, -473,  473, -196, -196,  473, -473,  196 },
        {  100, -284,  426, -502,  502, -426,  284, -100 },
    };
    uh_i32 tmp[64];
    for (uh_u32 r = 0u; r < 8u; r++) {
        for (uh_u32 u = 0u; u < 8u; u++) {
            uh_i32 sum = 0;
            for (uh_u32 x = 0u; x < 8u; x++) sum += in[r * 8u + x] * (uh_i32)k_cos_q10[u][x];
            tmp[r * 8u + u] = (sum >= 0) ? ((sum + 512) >> 10) : -(((-sum) + 512) >> 10);
        }
    }
    for (uh_u32 c = 0u; c < 8u; c++) {
        for (uh_u32 v = 0u; v < 8u; v++) {
            uh_i32 sum = 0;
            for (uh_u32 y = 0u; y < 8u; y++) sum += tmp[y * 8u + c] * (uh_i32)k_cos_q10[v][y];
            out[v * 8u + c] = (sum >= 0) ? ((sum + 512) >> 10) : -(((-sum) + 512) >> 10);
        }
    }
}

static inline uh_u32 uhdr_encode_gainmap_jpeg(const uh_u8 *gm, uh_u32 gm_w, uh_u32 gm_h,
                                              uh_u32 headroom_ev_milli,
                                              uh_u8 *out, uh_u32 out_cap,
                                              uh_u8 *xmp_tmp, uh_u8 *iso_tmp) {
    static const uh_u8 k_qtable_nat[64] = {
         4,  3,  3,  4,  6, 10, 13, 15,
         3,  3,  4,  5,  7, 15, 15, 14,
         4,  3,  4,  6, 10, 14, 17, 14,
         4,  4,  6,  7, 13, 22, 20, 16,
         5,  6,  9, 14, 17, 27, 26, 19,
         6,  9, 14, 16, 20, 26, 28, 23,
        12, 16, 20, 22, 26, 30, 30, 25,
        18, 23, 24, 25, 28, 25, 26, 25
    };
    static const uh_u8 k_zigzag[64] = {
         0,  1,  8, 16,  9,  2,  3, 10,
        17, 24, 32, 25, 18, 11,  4,  5,
        12, 19, 26, 33, 40, 48, 41, 34,
        27, 20, 13,  6,  7, 14, 21, 28,
        35, 42, 49, 56, 57, 50, 43, 36,
        29, 22, 15, 23, 30, 37, 44, 51,
        58, 59, 52, 45, 38, 31, 39, 46,
        53, 60, 61, 54, 47, 55, 62, 63
    };
    static const uh_u8 k_dc_bits[16] = { 0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0 };
    static const uh_u8 k_dc_vals[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
    static const uh_u8 k_ac_bits[16] = { 0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d };
    static const uh_u8 k_ac_vals[162] = {
        0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
        0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
        0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
        0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
        0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
        0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
        0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
        0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
        0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
        0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
        0xf9,0xfa
    };

    if (!gm || !out || !xmp_tmp || !iso_tmp || gm_w < 8u || gm_h < 8u ||
        (gm_w & 7u) != 0u || (gm_h & 7u) != 0u || out_cap < 2048u) return 0u;

    uhdr_bitw_t bw;
    uh_zero(&bw, (uh_u32)sizeof(bw));
    bw.out = out; bw.cap = out_cap;

    uh_bw_put_byte(&bw, 0xFFu); uh_bw_put_byte(&bw, 0xD8u);
    uh_u32 xlen = uhdr_build_gm_xmp_app1(xmp_tmp, 1024u, headroom_ev_milli);
    uh_u32 ilen = uhdr_build_iso21496_gm_app2(iso_tmp, 128u, headroom_ev_milli);
    if (xlen == 0u || ilen == 0u || bw.pos + xlen + ilen + 512u > bw.cap) return 0u;
    uh_copy(bw.out + bw.pos, xmp_tmp, xlen); bw.pos += xlen;
    uh_copy(bw.out + bw.pos, iso_tmp, ilen); bw.pos += ilen;

    uh_bw_put_byte(&bw, 0xFFu); uh_bw_put_byte(&bw, 0xDBu);
    uh_bw_put_byte(&bw, 0x00u); uh_bw_put_byte(&bw, 67u); uh_bw_put_byte(&bw, 0x00u);
    for (uh_u32 k = 0u; k < 64u; k++) uh_bw_put_byte(&bw, k_qtable_nat[k_zigzag[k]]);

    uh_bw_put_byte(&bw, 0xFFu); uh_bw_put_byte(&bw, 0xC0u);
    uh_bw_put_byte(&bw, 0x00u); uh_bw_put_byte(&bw, 11u); uh_bw_put_byte(&bw, 8u);
    uh_bw_put_byte(&bw, (uh_u8)(gm_h >> 8u)); uh_bw_put_byte(&bw, (uh_u8)(gm_h & 0xFFu));
    uh_bw_put_byte(&bw, (uh_u8)(gm_w >> 8u)); uh_bw_put_byte(&bw, (uh_u8)(gm_w & 0xFFu));
    uh_bw_put_byte(&bw, 1u); uh_bw_put_byte(&bw, 1u); uh_bw_put_byte(&bw, 0x11u); uh_bw_put_byte(&bw, 0u);

    uh_bw_put_byte(&bw, 0xFFu); uh_bw_put_byte(&bw, 0xC4u);
    uh_bw_put_byte(&bw, 0x00u); uh_bw_put_byte(&bw, (uh_u8)(2u + 1u + 16u + 12u)); uh_bw_put_byte(&bw, 0x00u);
    for (uh_u32 i = 0u; i < 16u; i++) uh_bw_put_byte(&bw, k_dc_bits[i]);
    for (uh_u32 i = 0u; i < 12u; i++) uh_bw_put_byte(&bw, k_dc_vals[i]);

    uh_bw_put_byte(&bw, 0xFFu); uh_bw_put_byte(&bw, 0xC4u);
    uh_bw_put_byte(&bw, 0x00u); uh_bw_put_byte(&bw, (uh_u8)(2u + 1u + 16u + 162u)); uh_bw_put_byte(&bw, 0x10u);
    for (uh_u32 i = 0u; i < 16u; i++) uh_bw_put_byte(&bw, k_ac_bits[i]);
    for (uh_u32 i = 0u; i < 162u; i++) uh_bw_put_byte(&bw, k_ac_vals[i]);

    uh_bw_put_byte(&bw, 0xFFu); uh_bw_put_byte(&bw, 0xDAu);
    uh_bw_put_byte(&bw, 0x00u); uh_bw_put_byte(&bw, 8u);
    uh_bw_put_byte(&bw, 1u); uh_bw_put_byte(&bw, 1u); uh_bw_put_byte(&bw, 0x00u);
    uh_bw_put_byte(&bw, 0u); uh_bw_put_byte(&bw, 63u); uh_bw_put_byte(&bw, 0u);

    uh_u16 dc_code[16], ac_code[256];
    uh_u8  dc_len[16],  ac_len[256];
    uh_build_huff_lut(k_dc_bits, k_dc_vals, dc_code, dc_len, 16u);
    uh_build_huff_lut(k_ac_bits, k_ac_vals, ac_code, ac_len, 256u);

    uh_i32 prev_dc = 0, blk[64], dct[64], qz[64];
    for (uh_u32 by = 0u; by < gm_h; by += 8u) {
        for (uh_u32 bx = 0u; bx < gm_w; bx += 8u) {
            for (uh_u32 y = 0u; y < 8u; y++) {
                const uh_u8 *row = gm + (by + y) * gm_w + bx;
                for (uh_u32 x = 0u; x < 8u; x++) blk[y * 8u + x] = (uh_i32)row[x] - 128;
            }
            uhdr_fdct_8x8_int(blk, dct);
            for (uh_u32 k = 0u; k < 64u; k++) {
                uh_u32 ni = k_zigzag[k];
                uh_i32 q  = (uh_i32)k_qtable_nat[ni];
                uh_i32 v  = dct[ni];
                qz[k] = (v >= 0) ? ((v + (q >> 1)) / q) : -(((-v) + (q >> 1)) / q);
            }
            uh_i32 diff = qz[0] - prev_dc; prev_dc = qz[0];
            uh_u32 bits = 0u, cat = uh_bit_cat(diff, &bits);
            if (cat > 11u) cat = 11u;
            uh_bw_put_bits(&bw, dc_code[cat], dc_len[cat]);
            if (cat > 0u) uh_bw_put_bits(&bw, bits, cat);

            uh_u32 run = 0u;
            for (uh_u32 k = 1u; k < 64u; k++) {
                uh_i32 ac = qz[k];
                if (ac == 0) { run++; }
                else {
                    while (run >= 16u) { uh_bw_put_bits(&bw, ac_code[0xF0u], ac_len[0xF0u]); run -= 16u; }
                    cat = uh_bit_cat(ac, &bits);
                    if (cat > 10u) cat = 10u;
                    uh_u32 sym = (run << 4u) | cat;
                    uh_bw_put_bits(&bw, ac_code[sym], ac_len[sym]);
                    uh_bw_put_bits(&bw, bits, cat);
                    run = 0u;
                }
            }
            if (run > 0u) uh_bw_put_bits(&bw, ac_code[0x00u], ac_len[0x00u]);
            if (bw.overflow) return 0u;
        }
    }
    uh_bw_flush(&bw);
    uh_bw_put_byte(&bw, 0xFFu); uh_bw_put_byte(&bw, 0xD9u);
    return bw.overflow ? 0u : bw.pos;
}

/* =========================================================================
 * 8. Complete Pure-Memory Ultra HDR Pipeline (for Unit Tests & Direct Calls)
 * ========================================================================= */
static inline uh_u32 uhdr_encode_memory_pair(const uh_u8 *arw_buf, uh_u32 arw_len,
                                             const uh_u8 *jpg_buf, uh_u32 jpg_len,
                                             uh_u32 mode,
                                             uhdr_scratch_t *sc,
                                             uhdr_yield_fn_t yield_fn, void *yield_ctx,
                                             uh_u8 *out_buf, uh_u32 out_cap,
                                             uh_u32 *out_len_p,
                                             uhdr_params_t *params_out) {
    if (!arw_buf || !jpg_buf || !sc || !out_buf || !out_len_p || mode == 0u || mode >= (uh_u32)UHDR_MODE_COUNT) {
        return (uh_u32)UHDR_ERR_BAD_ARG;
    }
    uhdr_arw_info_t arw;
    uh_u32 rc = uhdr_parse_arw_header(arw_buf, arw_len, (uh_u64)arw_len, sc->work.sr2_dec, &arw);
    if (rc != (uh_u32)UHDR_OK) return rc;

    uhdr_jpeg_info_t jpg;
    rc = uhdr_parse_sony_jpeg_buf(jpg_buf, jpg_len, jpg_len, &jpg);
    if (rc != (uh_u32)UHDR_OK) return rc;
    if (jpg.has_xmp) return (uh_u32)UHDR_ERR_ALREADY_HDR;

    /* Mandatory Primary EOI & Preview SOI/EOI verification! */
    if (jpg.primary_end < 4u || jpg.primary_end > jpg_len ||
        jpg_buf[jpg.primary_end - 2u] != 0xFFu || jpg_buf[jpg.primary_end - 1u] != 0xD9u) {
        return (uh_u32)UHDR_ERR_BAD_JPEG;
    }
    if (jpg.preview_len > 0u) {
        if (jpg.preview_off + jpg.preview_len > jpg_len ||
            jpg_buf[jpg.preview_off] != 0xFFu || jpg_buf[jpg.preview_off + 1u] != 0xD8u ||
            jpg_buf[jpg.preview_off + jpg.preview_len - 2u] != 0xFFu ||
            jpg_buf[jpg.preview_off + jpg.preview_len - 1u] != 0xD9u) {
            return (uh_u32)UHDR_ERR_BAD_JPEG;
        }
    }

    uhdr_params_t p;
    uhdr_configure_params(mode, arw.width, arw.height, &p);
    if (params_out) *params_out = p;

    /* Pass 1: Streaming 64-row bands using sc->work.raw_band */
    uh_zero(sc->gm_buf, p.gm_w * p.gm_h);
    for (uh_u32 y0 = 0u; y0 < arw.height; y0 += UHDR_BAND_ROWS) {
        if (yield_fn && yield_fn(yield_ctx)) return (uh_u32)UHDR_ERR_PREEMPTED;
        uh_u32 bh = arw.height - y0;
        if (bh > UHDR_BAND_ROWS) bh = UHDR_BAND_ROWS;
        uh_u32 byte_off = arw.strip_offset + y0 * arw.width * 2u;
        uh_u32 n_px = bh * arw.width;
        const uh_u8 *sp = arw_buf + byte_off;
        for (uh_u32 i = 0u; i < n_px; i++) sc->work.raw_band[i] = uh_rd16_le(sp + i * 2u);
        uhdr_process_raw_band(sc->work.raw_band, y0, bh, &arw, &p, sc->gm_buf);
    }
    if (yield_fn && yield_fn(yield_ctx)) return (uh_u32)UHDR_ERR_PREEMPTED;

    /* Pass 2: Post-band smoothing + GainMap JPEG encoding in sc->work.post */
    if (p.is_night_15mp) uhdr_smooth_gain_map_3x3(sc->gm_buf, sc->work.post.gm_tmp, p.gm_w, p.gm_h);

    uh_u32 gm_jpeg_len = uhdr_encode_gainmap_jpeg(sc->gm_buf, p.gm_w, p.gm_h,
                                                  p.headroom_ev_milli,
                                                  sc->work.post.gm_jpeg, UHDR_GM_JPEG_CAP,
                                                  sc->xmp_gm, sc->iso_gm);
    if (gm_jpeg_len == 0u) return (uh_u32)UHDR_ERR_OUT_CAP;

    static const uh_u8 k_min_prev_stub[20] = {
        0xFFu, 0xD8u, 0xFFu, 0xE0u, 0x00u, 0x0Eu, 'J','F','I','F', 0x00u,
        0x01u, 0x01u, 0x00u, 0x00u, 0x01u, 0x00u, 0x01u, 0xFFu, 0xD9u
    };
    const uh_u8 *prev_ptr = (jpg.preview_len > 0u) ? (jpg_buf + jpg.preview_off) : k_min_prev_stub;
    uh_u32       prev_len = (jpg.preview_len > 0u) ? jpg.preview_len : (uh_u32)sizeof(k_min_prev_stub);

    uh_u32 xmp_pri_len = uhdr_build_primary_xmp_app1(sc->xmp_pri, sizeof(sc->xmp_pri),
                                                     prev_len, gm_jpeg_len, p.headroom_ev_milli,
                                                     p.is_night_15mp);
    uh_u32 iso_pri_len = uhdr_build_iso21496_primary_app2(sc->iso_gm, sizeof(sc->iso_gm));
    uh_u32 mpf_len     = 4u + UHDR_MPF_APP2_PAYLOAD_LEN;
    if (xmp_pri_len == 0u || iso_pri_len == 0u) return (uh_u32)UHDR_ERR_OUT_CAP;

    uh_u32 old_mpf_len = (jpg.mpf_seg_off >= jpg.insert_off &&
                          jpg.mpf_seg_off + jpg.mpf_seg_len <= jpg.primary_end)
                         ? jpg.mpf_seg_len : 0u;
    uh_u32 pri_out_len   = jpg.primary_end - old_mpf_len + xmp_pri_len + iso_pri_len + mpf_len;
    uh_u32 mpf_tiff_base = jpg.insert_off + xmp_pri_len + iso_pri_len + 8u;
    uh_u32 prev_out_off  = pri_out_len;
    uh_u32 gm_out_off    = prev_out_off + prev_len;
    uh_u32 total_out     = gm_out_off + gm_jpeg_len;
    if (total_out > out_cap) return (uh_u32)UHDR_ERR_OUT_CAP;

    if (uhdr_build_mpf_3entry_app2(sc->mpf_app2, sizeof(sc->mpf_app2),
                                   pri_out_len,
                                   prev_len, prev_out_off - mpf_tiff_base,
                                   gm_jpeg_len, gm_out_off - mpf_tiff_base) != mpf_len) {
        return (uh_u32)UHDR_ERR_BAD_MPF;
    }

    uh_u32 pos = 0u;
    uh_copy(out_buf + pos, jpg_buf, jpg.insert_off);                pos += jpg.insert_off;
    uh_copy(out_buf + pos, sc->xmp_pri, xmp_pri_len);               pos += xmp_pri_len;
    uh_copy(out_buf + pos, sc->iso_gm,  iso_pri_len);               pos += iso_pri_len;
    uh_copy(out_buf + pos, sc->mpf_app2, mpf_len);                  pos += mpf_len;
    if (old_mpf_len > 0u) {
        uh_u32 pre_mpf = jpg.mpf_seg_off - jpg.insert_off;
        if (pre_mpf > 0u) { uh_copy(out_buf + pos, jpg_buf + jpg.insert_off, pre_mpf); pos += pre_mpf; }
        uh_u32 after_off = jpg.mpf_seg_off + jpg.mpf_seg_len;
        uh_u32 tail_len  = jpg.primary_end - after_off;
        uh_copy(out_buf + pos, jpg_buf + after_off, tail_len); pos += tail_len;
    } else {
        uh_u32 tail_len = jpg.primary_end - jpg.insert_off;
        uh_copy(out_buf + pos, jpg_buf + jpg.insert_off, tail_len); pos += tail_len;
    }
    uh_copy(out_buf + pos, prev_ptr, prev_len);                     pos += prev_len;
    uh_copy(out_buf + pos, sc->work.post.gm_jpeg, gm_jpeg_len);     pos += gm_jpeg_len;

    *out_len_p = pos;
    return (uh_u32)UHDR_OK;
}

/* =========================================================================
 * 9. Compact Playback/LiveView 'UHDR' Badge OffBitmap Renderer (Porter-Duff UNDER)
 * ========================================================================= */
static inline uh_u32 uhdr_glyph_idx(char ch) {
    uh_u8 c = (uh_u8)ch;
    if (c >= (uh_u8)'0' && c <= (uh_u8)'9') return 1u + (uh_u32)(c - (uh_u8)'0');
    if (c == (uh_u8)'U') return 11u;
    if (c == (uh_u8)'H') return 12u;
    if (c == (uh_u8)'D') return 13u;
    if (c == (uh_u8)'R') return 14u;
    if (c == (uh_u8)'M') return 15u;
    if (c == (uh_u8)'P') return 16u;
    if (c == (uh_u8)'+') return 17u;
    if (c == (uh_u8)'.') return 18u;
    if (c == (uh_u8)'%') return 19u;
    return 0u;
}

static inline uh_u16 uhdr_under_rgba4444(uh_u16 dst, uh_u16 src) {
    uh_u32 sa = (uh_u32)(src & 0xFu);
    if (sa == 0u) return dst;
    uh_u32 da = (uh_u32)(dst & 0xFu);
    if (da == 0u) return src;
    if (da == 15u) return dst;
    uh_u32 inv = 15u - da, w_d = da * 15u, w_s = sa * inv, oa = w_d + w_s;
    if (oa == 0u) return 0u;
    uh_u32 h = oa >> 1u;
    uh_u32 r = (((dst >> 12u) & 0xFu) * w_d + ((src >> 12u) & 0xFu) * w_s + h) / oa;
    uh_u32 g = (((dst >>  8u) & 0xFu) * w_d + ((src >>  8u) & 0xFu) * w_s + h) / oa;
    uh_u32 b = (((dst >>  4u) & 0xFu) * w_d + ((src >>  4u) & 0xFu) * w_s + h) / oa;
    uh_u32 a = (oa + 7u) / 15u;
    if (r > 15u) r = 15u; if (g > 15u) g = 15u; if (b > 15u) b = 15u; if (a > 15u) a = 15u;
    return (uh_u16)((r << 12u) | (g << 8u) | (b << 4u) | a);
}

static inline uh_u32 uhdr_under_abgr8888(uh_u32 dst, uh_u16 src) {
    uh_u32 sa4 = (uh_u32)(src & 0xFu);
    if (sa4 == 0u) return dst;
    uh_u32 da = (dst >> 24u) & 0xFFu;
    if (da == 255u) return dst;
    uh_u32 sr = ((uh_u32)((src >> 12u) & 0xFu)) * 17u;
    uh_u32 sg = ((uh_u32)((src >>  8u) & 0xFu)) * 17u;
    uh_u32 sb = ((uh_u32)((src >>  4u) & 0xFu)) * 17u;
    uh_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    uh_u32 inv = 255u - da, w_d = da * 255u, w_s = sa * inv, oa = w_d + w_s;
    if (oa == 0u) return 0u;
    uh_u32 h = oa >> 1u;
    uh_u32 r = ((dst & 0xFFu) * w_d + sr * w_s + h) / oa;
    uh_u32 g = (((dst >> 8u) & 0xFFu) * w_d + sg * w_s + h) / oa;
    uh_u32 b = (((dst >> 16u) & 0xFFu) * w_d + sb * w_s + h) / oa;
    uh_u32 a = (oa + 127u) / 255u;
    if (r > 255u) r = 255u; if (g > 255u) g = 255u; if (b > 255u) b = 255u; if (a > 255u) a = 255u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static inline void uhdr_format_badge(char out[24], const uhdr_peer_status_t *st) {
    uh_u32 p = 0u;
    out[0] = '\0';
    p = uh_append_str(out, p, 24u, "UHDR");
    if (st->worker_state == (uh_u32)UHDR_STATE_ENCODING) {
        p = uh_append_ch(out, p, 24u, ' ');
        p = uh_append_u32(out, p, 24u, (st->progress_pct <= 100u) ? st->progress_pct : 100u);
        p = uh_append_ch(out, p, 24u, '%');
    } else if (st->is_night_15mp) {
        p = uh_append_str(out, p, 24u, " 15M");
    } else if (st->headroom_ev_milli > 0u) {
        p = uh_append_str(out, p, 24u, " +");
        p = uh_append_u32(out, p, 24u, st->headroom_ev_milli / 1000u);
        p = uh_append_ch(out, p, 24u, '.');
        p = uh_append_u32(out, p, 24u, (st->headroom_ev_milli / 100u) % 10u);
    }
}

static inline uh_u32 uhdr_draw_badge_offbmp(void *dst, uh_u32 bw, uh_u32 bh, uh_u32 rowpx, uh_u32 fmt,
                                            const uhdr_peer_status_t *st) {
    static const uh_u8 k_font[20][7] = {
        { 0x00,0x00,0x00,0x00,0x00,0x00,0x00 }, { 0x0E,0x11,0x13,0x15,0x19,0x11,0x0E },
        { 0x04,0x0C,0x04,0x04,0x04,0x04,0x0E }, { 0x0E,0x11,0x01,0x06,0x08,0x10,0x1F },
        { 0x0E,0x11,0x01,0x06,0x01,0x11,0x0E }, { 0x02,0x06,0x0A,0x12,0x1F,0x02,0x02 },
        { 0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E }, { 0x06,0x08,0x10,0x1E,0x11,0x11,0x0E },
        { 0x1F,0x01,0x02,0x04,0x08,0x08,0x08 }, { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E },
        { 0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C }, { 0x11,0x11,0x11,0x11,0x11,0x11,0x0E },
        { 0x11,0x11,0x11,0x1F,0x11,0x11,0x11 }, { 0x1E,0x11,0x11,0x11,0x11,0x11,0x1E },
        { 0x1E,0x11,0x11,0x1E,0x14,0x12,0x11 }, { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 },
        { 0x1E,0x11,0x11,0x1E,0x10,0x10,0x10 }, { 0x00,0x04,0x04,0x1F,0x04,0x04,0x00 },
        { 0x00,0x00,0x00,0x00,0x00,0x06,0x06 }, { 0x19,0x1A,0x02,0x04,0x08,0x0B,0x13 }
    };
    if (!dst || !st || bw < 320u || bh < 240u || rowpx < bw || (fmt != 1u && fmt != 2u)) return 0u;
    const char *txt = st->badge_label[0] ? st->badge_label : "UHDR";
    uh_u8 gi[24]; uh_u32 ng = 0u;
    while (txt[ng] != '\0' && ng < 23u) { gi[ng] = (uh_u8)uhdr_glyph_idx(txt[ng]); ng++; }
    if (ng == 0u) return 0u;

    uh_u32 pill_w = ng * 6u + 13u, pill_h = 17u;
    uh_u32 px0 = (bw > pill_w + 16u) ? (bw - pill_w - 16u) : 8u;
    uh_u32 py0 = (bh >= 460u) ? 54u : 28u;
    uh_u32 bot_lim = (bh >= 460u) ? (bh - 48u) : (bh - 24u);
    if (py0 + pill_h > bot_lim) return 0u;

    uh_u16 acc = (st->worker_state == (uh_u32)UHDR_STATE_ENCODING) ? 0xFA2Fu : 0x3CEFu;
    uh_u16 bg  = 0x111Cu, fg = 0xFFFFu;
    uh_u32 gx0 = px0 + 7u, gy0 = py0 + 5u;

    for (uh_u32 dy = 0u; dy < pill_h; dy++) {
        uh_u32 y = py0 + dy;
        for (uh_u32 dx = 0u; dx < pill_w; dx++) {
            if ((dy == 0u || dy == pill_h - 1u) && (dx == 0u || dx == pill_w - 1u)) continue;
            uh_u32 x = px0 + dx;
            int border = (dy == 0u || dy == pill_h - 1u || dx == 0u || dx == pill_w - 1u);
            uh_u16 col = border ? acc : ((dx <= 2u) ? acc : bg);
            if (!border && dx > 2u && y >= gy0 && y < gy0 + 7u && x >= gx0) {
                uh_u32 rx = x - gx0, ci = rx / 6u, cx = rx % 6u;
                if (ci < ng && cx < 5u && (k_font[gi[ci]][y - gy0] & (0x10u >> cx)) != 0u) col = fg;
            }
            if (fmt == 1u) {
                uh_u16 *p16 = (uh_u16 *)dst + y * rowpx + x;
                *p16 = uhdr_under_rgba4444(*p16, col);
            } else {
                uh_u32 *p32 = (uh_u32 *)dst + y * rowpx + x;
                *p32 = uhdr_under_abgr8888(*p32, col);
            }
        }
    }
    return 1u;
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE33_ULTRA_HDR_CORE_H */
