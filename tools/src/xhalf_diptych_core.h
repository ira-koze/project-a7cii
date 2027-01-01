/*
 * xhalf_diptych_core.h — Wave 54: Fujifilm X-Half "2-in-1 Diptych" & Analog Film Roll (24/36-exp)
 *                        Pure Freestanding Integer Baseline JPEG Decoder / Resizer / Encoder,
 *                        EXIF Orientation + Sony MPF Screennail Probe, Diptych Canvas Compositor
 *                        & Analog Film Roll Manifest FSM (`xhalf_diptych_c2_v1`, Levels 36/37/38).
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53) & Host Tests
 *
 * Strictly Volatile RAM-Only & Clean-Room Invariants:
 *   - 0 NAND, 0 NVRAM, 0 BKID writes, 0 /tmp/, 0 B AP/CP RX cave, 0 FP/SIMD, 0 libc, 0 heap
 *   - Exclusive Ver. 2.01 Donor Leaf:
 *       didx=0x02A7, LEAF_VA=0x05AD0A30, grp=667, sid=0x0701 (unique across all 1,425 leaves, 0 live parents, 0 Tab 0..7 refs),
 *       scr=(0x02E1, 0x04B7), 7 plain iconless dead rows 784..790 @ 0x059B3620 (from dead 0x00F5, RB 244->667)
 *   - Pure Integer 4:2:0 / 4:2:2 / 4:4:4 / Gray Baseline JPEG Decoder -> 1920x1280 2-in-1 Diptych
 *     (24 px archival White or Matte-Black border + 24 px center divider with 2 px film hairline,
 *      two exact 3:4 vertical half-frames 924x1232) -> Baseline 4:2:0 JPEG Encoder!
 *   - Analog Film Roll (24 / 36 exp) & Diptych + 24-exp Roll FSM with atomic ROLL_###.TXT manifest.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef WAVE54_XHALF_DIPTYCH_CORE_H
#define WAVE54_XHALF_DIPTYCH_CORE_H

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

typedef uint8_t  xh_u8;
typedef int8_t   xh_i8;
typedef uint16_t xh_u16;
typedef int16_t  xh_i16;
typedef uint32_t xh_u32;
typedef int32_t  xh_i32;
#ifndef HOST_TEST
typedef unsigned long      xh_u64;
typedef long               xh_i64;
#else
typedef uint64_t           xh_u64;
typedef int64_t            xh_i64;
#endif

/* =========================================================================
 * 1. Module Identity, Exclusive Ver. 2.01 Donor Constants & Menu Modes
 * ========================================================================= */
#define XHALF_MAGIC               0x464C4858u /* 'XHLF' */
#define XHALF_VERSION             1u
#define XHALF_NROWS               7u
#define XHALF_UX_SRC_ID           65u         /* Exclusive UXMB source ID (step_crop=64u) */
#define XHALF_TOAST_MS            2500u

/* Pre-verified untouched Ver. 2.01 donor leaf & 7 native iconless rows */
#define XHALF_LEAF_DIDX           0x02A7u
#define XHALF_LEAF_VA             0x05AD0A30ULL
#define XHALF_LEAF_GRP            667u
#define XHALF_LEAF_SID            0x0701u
#define XHALF_ROWS_BASE           0x059B3620ULL

/* Production 3:2 Diptych canvas geometry (two exact 3:4 half-frames: 924 x 1232!) */
#define XHALF_CANVAS_W            1920u
#define XHALF_CANVAS_H            1280u
#define XHALF_BORDER_PX           24u
#define XHALF_DIVIDER_PX          24u
#define XHALF_HALF_W              924u  /* (1920 - 24 - 24 - 24) / 2 = 924 = 3 * 308 */
#define XHALF_HALF_H              1232u /* (1280 - 24 - 24)          = 1232 = 4 * 308 */
#define XHALF_JPEG_QUALITY        90u

/* Border themes */
#define XHALF_THEME_WHITE         0u    /* Archival gallery white (250,250,250) + silver hairline */
#define XHALF_THEME_BLACK         1u    /* Matte contact-sheet black (14,14,14) + graphite hairline */

/* Strict Fsys / memory bounds */
#define XHALF_MAX_OPEN_FDS        3u
#define XHALF_STABLE_POLLS_REQ    2u
#define XHALF_FSYS_FIND_CTX_BYTES 0xC30u /* Ver. 2.01 Fsys_FindFirst memsets 0xC28 B! */
#define XHALF_AARCH64_O_DIRECTORY 0x4000u
#define XHALF_MAX_SRC_JPG_BYTES   (4u * 1024u * 1024u) /* 4 MiB primary or MPF screennail cap */
#define XHALF_MAX_OUT_JPG_BYTES   (1536u * 1024u)      /* 1.5 MiB output JPEG buffer */
#define XHALF_MPF_PROBE_BYTES     65536u               /* 64 KB header probe for EXIF + MPF */
#define XHALF_MANIFEST_CAP        4096u

/* 7 Native Menu Rows on donor 0x05AD0A30 (aliases 784..790) */
typedef enum {
    XHALF_MODE_OFF            = 0, /* Row 0 (784): Off — 0 threads, 0 mmap */
    XHALF_MODE_DIPTYCH_WHITE  = 1, /* Row 1 (785): 2-in-1 Diptych (White) */
    XHALF_MODE_DIPTYCH_BLACK  = 2, /* Row 2 (786): 2-in-1 Diptych (Black) */
    XHALF_MODE_ROLL_24        = 3, /* Row 3 (787): Analog Roll (24 exp) */
    XHALF_MODE_ROLL_36        = 4, /* Row 4 (788): Analog Roll (36 exp) */
    XHALF_MODE_DIPTYCH_ROLL24 = 5, /* Row 5 (789): Diptych + 24-exp Roll */
    XHALF_MODE_FINISH_RESET   = 6, /* Row 6 (790): Finish / Reset Roll */
    XHALF_MODE_COUNT          = 7
} xhalf_mode_t;

/* Worker lifecycle states */
#define XHALF_WORKER_STOPPED      0u
#define XHALF_WORKER_STARTING     1u
#define XHALF_WORKER_RUNNING      2u

/* Event bitmask produced by xhalf_fsm_on_still() */
#define XHALF_EV_NONE             0u
#define XHALF_EV_FRAME_A          (1u << 0) /* Diptych Frame 1/2 captured */
#define XHALF_EV_STITCH_READY     (1u << 1) /* Diptych Frame 2/2 ready to stitch */
#define XHALF_EV_ROLL_STEP        (1u << 2) /* Roll exposure incremented (write ROLL_###.TXT) */
#define XHALF_EV_ROLL_COMPLETE    (1u << 3) /* Roll hit 24/24 or 36/36 (celebrate & reset!) */

/* Error / result codes */
typedef enum {
    XHALF_OK                  = 0,
    XHALF_ERR_BAD_ARG         = 1,
    XHALF_ERR_NO_SOI          = 2,
    XHALF_ERR_UNSUP_SOF       = 3,
    XHALF_ERR_DECODE          = 4,
    XHALF_ERR_ENCODE          = 5,
    XHALF_ERR_OUT_CAP         = 6,
    XHALF_ERR_IO              = 7,
    XHALF_ERR_PREEMPTED       = 8,
    XHALF_ERR_MMAP            = 9,
    XHALF_ERR_TOO_LARGE       = 10
} xhalf_err_t;

/* Yield callback for instant 0 ms Playback / REC / L38 preemption inside JPEG loops */
typedef int (*xhalf_yield_fn_t)(void *ctx);

/* 64-byte Level 37 PIC block header at offset 0x00
 * Matches reclaim_pb_loader.c L38 putback ABI strictly: e_putback pinned @ +0x34! */
struct xhalf_hdr {
    xh_u32 magic;       /* +0x00: XHALF_MAGIC ('XHLF') */
    xh_u32 version;     /* +0x04: 1 */
    xh_u64 base;        /* +0x08: appFw.so load base (filled by L37 loader) */
    xh_u64 data;        /* +0x10: 4 KB anonymous RW control page (filled by L37 loader) */
    xh_u32 e_avail;     /* +0x18: 0x40 (.text.1avail) */
    xh_u32 e_get;       /* +0x1c */
    xh_u32 e_set;       /* +0x20 */
    xh_u32 e_commit;    /* +0x24 */
    xh_u32 e_cond;      /* +0x28 */
    xh_u32 nrows;       /* +0x2c: 7 */
    xh_u32 e_worker;    /* +0x30: xhalf_worker_main */
    xh_u32 e_putback;   /* +0x34: xhalf_putback (invoked by reclaim_pb_loader L38!) */
    xh_u32 reserved0;   /* +0x38 */
    xh_u32 reserved1;   /* +0x3c */
};

_Static_assert(sizeof(struct xhalf_hdr) == 0x40u, "xhalf_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct xhalf_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct xhalf_hdr, e_worker)  == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct xhalf_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* SD flush stability barrier (ensures Sony finishes writing .JPG before reading) */
typedef struct {
    xh_u32 stem_hash;
    xh_u32 stable_polls;
    xh_u64 last_jpg_sz;
} xhalf_size_barrier_t;

/* Pure-C Diptych + Analog Film Roll state machine */
typedef struct {
    xh_u32 active_mode;     /* Current active shooting mode (0..5; never 6) */
    xh_u32 has_frame_a;     /* 1 while waiting for Frame 2/2 in Diptych mode */
    xh_u32 frame_a_hash;    /* Hash of Frame A path/stem */
    xh_u32 roll_id;         /* Current roll number (1 -> ROLL_001.TXT) */
    xh_u32 roll_exp;        /* Exposures taken in current roll (0..roll_target) */
    xh_u32 roll_target;     /* 0 (off), 24, or 36 */
    xh_u32 rolls_completed; /* Lifetime completed rolls */
    xh_u32 diptychs_saved;  /* Lifetime saved 2-in-1 diptychs */
} xhalf_fsm_t;

/* Configurable Diptych canvas layout (production 1920x1280 or compact test layout) */
typedef struct {
    xh_u32 canvas_w;
    xh_u32 canvas_h;
    xh_u32 border_px;
    xh_u32 divider_px;
    xh_u32 left_x;
    xh_u32 left_y;
    xh_u32 right_x;
    xh_u32 right_y;
    xh_u32 half_w;
    xh_u32 half_h;
} xhalf_layout_t;

/* 4 KB anonymous RW volatile control page (H.data — matches reclaim_pb_loader 0x1000 mmap!)
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics! */
struct xhalf_data {
    /* +0x00..+0x17: Standard L36/37/38 summary words (dw[0..5]) */
    xh_u32 staged, gets, commits, last, label, label_id;

    /* +0x18..+0x4f: Core runtime control & telemetry (dw[6..19]) */
    xh_u32 err;               /* +0x18 (dw[6]) */
    xh_u32 shutdown;          /* +0x1c (dw[7]): set to 1 by L38 putback */
    xh_u32 worker_state;      /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    xh_u32 mode;              /* +0x24 (dw[9]): active xhalf_mode_t (0..5) */
    xh_u32 ui_mode;           /* +0x28 (dw[10]): selected menu row (0..6) */
    xh_u32 open_fds;          /* +0x2c (dw[11]): current open handles (ALWAYS <= 3!) */
    xh_u32 peak_open_fds;     /* +0x30 (dw[12]): lifetime peak handles (ALWAYS <= 3!) */
    xh_u32 mmap_live;         /* +0x34 (dw[13]): active scratch mmap count (0 when idle/Off/L38!) */
    xh_u32 has_frame_a;       /* +0x38 (dw[14]): 1 when Frame 1/2 captured & waiting for 2/2 */
    xh_u32 diptychs_saved;    /* +0x3c (dw[15]): completed 2-in-1 Diptych JPEGs */
    xh_u32 roll_id;           /* +0x40 (dw[16]): current roll index (1 -> ROLL_001.TXT) */
    xh_u32 roll_exp;          /* +0x44 (dw[17]): current roll exposure count (0..36) */
    xh_u32 roll_target;       /* +0x48 (dw[18]): 0 / 24 / 36 */
    xh_u32 playback_yields;   /* +0x4c (dw[19]): instant 0 ms Playback/REC preemptions */

    /* +0x50+: Extended runtime telemetry, Fsys table, label records & off-stack Fsys find ctx */
    xh_u32 rolls_completed;
    xh_u32 worker_spawns;
    xh_u32 worker_exits;
    xh_u32 toasts_posted;
    xh_u32 fd_cap_blocks;
    xh_u32 dipt_seq;
    xh_u32 seq_scanned;
    xh_u32 roll_scanned;
    xh_u32 baseline_seeded;
    xh_u32 last_shot_hash;
    xh_u32 frame_a_hash;
    xh_u32 reset_req_seq;
    xh_u32 reset_seen_seq;
    xh_u32 fsys_resolved;
    xh_u32 fsys_avail;
    xh_u32 active_is_fsys;
    xh_u32 fsys_drive_ch;
    xh_u32 last_out_bytes;
    xh_u32 last_sm;
    xh_u32 pad_u32;

    xh_u64 libobj_base;
    xh_u64 fn_fsys_get_mount_drives;
    xh_u64 fn_fsys_get_drive_letter;
    xh_u64 fn_fsys_find_first;
    xh_u64 fn_fsys_find_next;
    xh_u64 fn_fsys_open;
    xh_u64 fn_fsys_close;
    xh_u64 fn_fsys_read;
    xh_u64 fn_fsys_write;
    xh_u64 fn_fsys_seek;
    xh_u64 fn_fsys_flush;
    xh_u64 fn_fsys_flush_vol;
    xh_u64 fn_fsys_mkdir;
    xh_u64 fn_fsys_rename;
    xh_u64 fn_fsys_remove;

    xhalf_size_barrier_t barrier;
    xh_u64 rec_labels[2u * 8u]; /* mktext records for 1 leaf + 7 rows = 8 slots (128 B) */

    char frame_a_path[96u];
    char frame_b_path[96u];
    char frame_b_rel[32u];
    char out_dir[48u];

    union {
        xh_u8 dirent_buf[2048u];
        xh_u8 fsys_find_ctx[XHALF_FSYS_FIND_CTX_BYTES]; /* 0xC30 >= 0xC28 B off-stack! */
    } scan_buf;
};

_Static_assert(__builtin_offsetof(struct xhalf_data, shutdown)       == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct xhalf_data, worker_state)   == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct xhalf_data, mode)           == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct xhalf_data, open_fds)       == 0x2cu, "dw[11] open_fds");
_Static_assert(__builtin_offsetof(struct xhalf_data, mmap_live)      == 0x34u, "dw[13] mmap_live");
_Static_assert(__builtin_offsetof(struct xhalf_data, diptychs_saved) == 0x3cu, "dw[15] diptychs_saved");
_Static_assert(sizeof(struct xhalf_data) <= 4096u, "xhalf_data must fit in 4 KB control page");

/* =========================================================================
 * 2. Pure Freestanding Byte, String, Sequence & Mode Helpers (0 libc!)
 * ========================================================================= */
static inline xh_u16 xh_rd16_be(const xh_u8 *p) { return (xh_u16)(((xh_u16)p[0] << 8u) | (xh_u16)p[1]); }
static inline xh_u32 xh_rd32_be(const xh_u8 *p) {
    return ((xh_u32)p[0] << 24u) | ((xh_u32)p[1] << 16u) | ((xh_u32)p[2] << 8u) | (xh_u32)p[3];
}
static inline xh_u16 xh_rd16_le(const xh_u8 *p) { return (xh_u16)((xh_u16)p[0] | ((xh_u16)p[1] << 8u)); }
static inline xh_u32 xh_rd32_le(const xh_u8 *p) {
    return (xh_u32)p[0] | ((xh_u32)p[1] << 8u) | ((xh_u32)p[2] << 16u) | ((xh_u32)p[3] << 24u);
}
static inline xh_u8 xh_clamp8(xh_i32 v) { return (v < 0) ? 0u : ((v > 255) ? 255u : (xh_u8)v); }

static inline void xh_zero(void *dst, xh_u32 n) {
    volatile xh_u8 *p = (volatile xh_u8 *)dst;
    for (xh_u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline char xh_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static inline int xh_streq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (xh_upper(*a) != xh_upper(*b)) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static inline int xh_strcmp_lex(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = xh_upper(*a), cb = xh_upper(*b);
        if (ca != cb) return (ca < cb) ? -1 : 1;
        a++; b++;
    }
    if (*a == *b) return 0;
    return (*a == '\0') ? -1 : 1;
}

static inline int xh_endswith_ci(const char *s, const char *suf) {
    xh_u32 ls = 0u, lt = 0u;
    if (!s || !suf) return 0;
    while (s[ls]) ls++;
    while (suf[lt]) lt++;
    if (ls < lt) return 0;
    for (xh_u32 i = 0u; i < lt; i++) {
        if (xh_upper(s[ls - lt + i]) != xh_upper(suf[i])) return 0;
    }
    return 1;
}

static inline xh_u32 xh_append_ch(char *dst, xh_u32 pos, xh_u32 cap, char ch) {
    if (!dst || cap == 0u) return 0u;
    if (pos + 1u < cap) { dst[pos++] = ch; dst[pos] = '\0'; }
    return pos;
}

static inline xh_u32 xh_append_str(char *dst, xh_u32 pos, xh_u32 cap, const char *s) {
    if (!dst || cap == 0u) return 0u;
    if (s) {
        while (*s && pos + 1u < cap) dst[pos++] = *s++;
    }
    if (pos < cap) dst[pos] = '\0';
    return pos;
}

static inline xh_u32 xh_append_u32(char *dst, xh_u32 pos, xh_u32 cap, xh_u32 v) {
    char tmp[12];
    xh_u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v > 0u && n < 12u);
    while (n > 0u) pos = xh_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline xh_u32 xh_append_u32_pad2(char *dst, xh_u32 pos, xh_u32 cap, xh_u32 v) {
    if (v < 10u) pos = xh_append_ch(dst, pos, cap, '0');
    return xh_append_u32(dst, pos, cap, v);
}

static inline xh_u32 xh_append_u32_pad3(char *dst, xh_u32 pos, xh_u32 cap, xh_u32 v) {
    if (v < 100u) pos = xh_append_ch(dst, pos, cap, '0');
    if (v < 10u)  pos = xh_append_ch(dst, pos, cap, '0');
    return xh_append_u32(dst, pos, cap, v);
}

static inline xh_u32 xh_append_u32_pad4(char *dst, xh_u32 pos, xh_u32 cap, xh_u32 v) {
    if (v < 1000u) pos = xh_append_ch(dst, pos, cap, '0');
    if (v < 100u)  pos = xh_append_ch(dst, pos, cap, '0');
    if (v < 10u)   pos = xh_append_ch(dst, pos, cap, '0');
    return xh_append_u32(dst, pos, cap, v);
}

static inline void xh_copy_cstr(char *dst, xh_u32 cap, const char *src) {
    if (!dst || cap == 0u) return;
    dst[0] = '\0';
    (void)xh_append_str(dst, 0u, cap, src);
}

static inline xh_u32 xh_str_hash(const char *s) {
    xh_u32 h = 2166136261u;
    if (s) {
        while (*s) { h ^= (xh_u8)*s++; h *= 16777619u; }
    }
    return h ? h : 1u;
}

static inline const char *xhalf_path_basename(const char *path) {
    if (!path) return "";
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

/* Mode property queries */
static inline xh_u32 xhalf_mode_uses_diptych(xh_u32 mode) {
    return (mode == (xh_u32)XHALF_MODE_DIPTYCH_WHITE ||
            mode == (xh_u32)XHALF_MODE_DIPTYCH_BLACK ||
            mode == (xh_u32)XHALF_MODE_DIPTYCH_ROLL24) ? 1u : 0u;
}

static inline xh_u32 xhalf_mode_border_theme(xh_u32 mode) {
    return (mode == (xh_u32)XHALF_MODE_DIPTYCH_BLACK) ? XHALF_THEME_BLACK : XHALF_THEME_WHITE;
}

static inline xh_u32 xhalf_mode_roll_target(xh_u32 mode) {
    if (mode == (xh_u32)XHALF_MODE_ROLL_24 || mode == (xh_u32)XHALF_MODE_DIPTYCH_ROLL24) return 24u;
    if (mode == (xh_u32)XHALF_MODE_ROLL_36) return 36u;
    return 0u;
}

static inline const char *xhalf_mode_tag(xh_u32 mode) {
    switch (mode) {
        case XHALF_MODE_DIPTYCH_WHITE:  return "DIPTYCH_WHITE";
        case XHALF_MODE_DIPTYCH_BLACK:  return "DIPTYCH_BLACK";
        case XHALF_MODE_ROLL_24:        return "ROLL_24";
        case XHALF_MODE_ROLL_36:        return "ROLL_36";
        case XHALF_MODE_DIPTYCH_ROLL24: return "DIPTYCH_ROLL_24";
        default:                        return "OFF";
    }
}

/* Classify valid Sony DCF camera DCIM folder (100MSDCF, 101MSDCF, 10050829),
 * strictly excluding ALL mod output folders (especially 105DIPT!) so we never re-ingest outputs! */
static inline int xhalf_is_camera_dcim_dir(const char *name) {
    if (!name || name[0] == '.' || name[0] == '\0') return 0;
    xh_u32 len = 0u;
    while (name[len] != '\0' && len < 16u) len++;
    if (len != 8u) return 0;
    if (name[0] < '1' || name[0] > '9' ||
        name[1] < '0' || name[1] > '9' ||
        name[2] < '0' || name[2] > '9') return 0;
    if (xh_streq_ci(name, "105DIPT")  ||
        xh_streq_ci(name, "104CROP")  ||
        xh_streq_ci(name, "105UHDR")  ||
        xh_streq_ci(name, "104CDNG")  ||
        xh_streq_ci(name, "103RAWN")  ||
        xh_streq_ci(name, "102MOTN")  ||
        xh_streq_ci(name, "101CLEAN") ||
        xh_streq_ci(name, "100LIVE_") ||
        xh_streq_ci(name, "106AUDIO")) return 0;
    char c3 = xh_upper(name[3]), c4 = xh_upper(name[4]), c5 = xh_upper(name[5]), c6 = xh_upper(name[6]);
    if ((c3 == 'D' && c4 == 'I' && c5 == 'P' && c6 == 'T') ||
        (c3 == 'C' && c4 == 'R' && c5 == 'O' && c6 == 'P') ||
        (c3 == 'U' && c4 == 'H' && c5 == 'D' && c6 == 'R') ||
        (c3 == 'C' && c4 == 'D' && c5 == 'N' && c6 == 'G') ||
        (c3 == 'R' && c4 == 'A' && c5 == 'W' && c6 == 'N') ||
        (c3 == 'M' && c4 == 'O' && c5 == 'T' && c6 == 'N') ||
        (c3 == 'C' && c4 == 'L' && c5 == 'E' && c6 == 'A') ||
        (c3 == 'L' && c4 == 'I' && c5 == 'V' && c6 == 'E')) {
        return 0;
    }
    return 1;
}

/* Parse reboot-safe sequence number from `DIPT_0001.JPG` inside `105DIPT` */
static inline int xhalf_parse_dipt_seq(const char *name, xh_u32 *out_seq) {
    if (!name || !out_seq) return 0;
    if (xh_upper(name[0]) != 'D' || xh_upper(name[1]) != 'I' ||
        xh_upper(name[2]) != 'P' || xh_upper(name[3]) != 'T') return 0;
    xh_u32 i = (name[4] == '_') ? 5u : 4u;
    xh_u32 val = 0u, digs = 0u;
    while (name[i] >= '0' && name[i] <= '9' && digs < 9u) {
        val = val * 10u + (xh_u32)(name[i] - '0');
        i++; digs++;
    }
    if (digs == 0u || name[i] != '.') return 0;
    if (xh_upper(name[i + 1u]) != 'J' || xh_upper(name[i + 2u]) != 'P' ||
        xh_upper(name[i + 3u]) != 'G' || name[i + 4u] != '\0') return 0;
    *out_seq = val;
    return 1;
}

/* Parse reboot-safe roll ID from `ROLL_001.TXT` inside `105DIPT` */
static inline int xhalf_parse_roll_seq(const char *name, xh_u32 *out_seq) {
    if (!name || !out_seq) return 0;
    if (xh_upper(name[0]) != 'R' || xh_upper(name[1]) != 'O' ||
        xh_upper(name[2]) != 'L' || xh_upper(name[3]) != 'L') return 0;
    xh_u32 i = (name[4] == '_') ? 5u : 4u;
    xh_u32 val = 0u, digs = 0u;
    while (name[i] >= '0' && name[i] <= '9' && digs < 9u) {
        val = val * 10u + (xh_u32)(name[i] - '0');
        i++; digs++;
    }
    if (digs == 0u || name[i] != '.') return 0;
    if (xh_upper(name[i + 1u]) != 'T' || xh_upper(name[i + 2u]) != 'X' ||
        xh_upper(name[i + 3u]) != 'T' || name[i + 4u] != '\0') return 0;
    *out_seq = val;
    return 1;
}

static inline xh_u32 xhalf_format_dipt_name(char *dst, xh_u32 cap, xh_u32 seq, const char *ext) {
    xh_u32 p = 0u;
    if (!dst || cap == 0u) return 0u;
    dst[0] = '\0';
    p = xh_append_str(dst, p, cap, "DIPT_");
    p = xh_append_u32_pad4(dst, p, cap, seq);
    p = xh_append_str(dst, p, cap, ext ? ext : ".JPG");
    return p;
}

static inline xh_u32 xhalf_format_roll_name(char *dst, xh_u32 cap, xh_u32 roll_id, const char *ext) {
    xh_u32 p = 0u;
    if (!dst || cap == 0u) return 0u;
    dst[0] = '\0';
    p = xh_append_str(dst, p, cap, "ROLL_");
    p = xh_append_u32_pad3(dst, p, cap, roll_id);
    p = xh_append_str(dst, p, cap, ext ? ext : ".TXT");
    return p;
}

/* SD flush stability barrier: requires STILL_STAT == 0 + >= 2 consecutive unchanged polls */
static inline int xhalf_barrier_step(xhalf_size_barrier_t *b, xh_u32 still_stat,
                                     xh_u32 stem_hash, xh_u64 jpg_sz) {
    if (!b) return 0;
    if (still_stat != 0u || stem_hash == 0u || jpg_sz < 64ULL) {
        b->stem_hash = 0u; b->stable_polls = 0u; b->last_jpg_sz = 0ULL;
        return 0;
    }
    if (b->stem_hash == stem_hash && b->last_jpg_sz == jpg_sz) {
        if (b->stable_polls < 100u) b->stable_polls++;
    } else {
        b->stem_hash    = stem_hash;
        b->last_jpg_sz  = jpg_sz;
        b->stable_polls = 1u;
    }
    return (b->stable_polls >= XHALF_STABLE_POLLS_REQ) ? 1 : 0;
}

/* =========================================================================
 * 3. UXMB Toast Formatters (All <= 47 B UXMB_TEXT_CAP!)
 * ========================================================================= */
static inline xh_u32 xhalf_format_mode_toast(char dst[48], xh_u32 mode) {
    dst[0] = '\0';
    switch (mode) {
        case XHALF_MODE_DIPTYCH_WHITE:  return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 2-IN-1 DIPTYCH (WHITE)");
        case XHALF_MODE_DIPTYCH_BLACK:  return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 2-IN-1 DIPTYCH (BLACK)");
        case XHALF_MODE_ROLL_24:        return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 ANALOG ROLL (24 EXP)");
        case XHALF_MODE_ROLL_36:        return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 ANALOG ROLL (36 EXP)");
        case XHALF_MODE_DIPTYCH_ROLL24: return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 DIPTYCH + 24-EXP ROLL");
        case XHALF_MODE_FINISH_RESET:   return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 ROLL FINISHED & RESET");
        default:                        return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 OFF");
    }
}

static inline xh_u32 xhalf_format_frame1_toast(char dst[48], xh_u32 roll_exp, xh_u32 roll_target) {
    dst[0] = '\0';
    xh_u32 p = 0u;
    if (roll_target > 0u) {
        p = xh_append_str(dst, p, 48u, "X-HALF \xC2\xB7 FRAME 1/2 \xC2\xB7 ROLL ");
        p = xh_append_u32_pad2(dst, p, 48u, roll_exp);
        p = xh_append_ch(dst, p, 48u, '/');
        p = xh_append_u32_pad2(dst, p, 48u, roll_target);
        return p;
    }
    return xh_append_str(dst, 0u, 48u, "X-HALF \xC2\xB7 FRAME 1/2 CAPTURED");
}

static inline xh_u32 xhalf_format_dipt_saved_toast(char dst[48], xh_u32 seq) {
    dst[0] = '\0';
    xh_u32 p = 0u;
    p = xh_append_str(dst, p, 48u, "X-HALF \xC2\xB7 DIPT_");
    p = xh_append_u32_pad4(dst, p, 48u, seq);
    p = xh_append_str(dst, p, 48u, ".JPG SAVED");
    return p;
}

static inline xh_u32 xhalf_format_roll_exp_toast(char dst[48], xh_u32 exp_cur, xh_u32 exp_target) {
    dst[0] = '\0';
    xh_u32 p = 0u;
    p = xh_append_str(dst, p, 48u, "X-HALF \xC2\xB7 ROLL ");
    p = xh_append_u32_pad2(dst, p, 48u, exp_cur);
    p = xh_append_ch(dst, p, 48u, '/');
    p = xh_append_u32_pad2(dst, p, 48u, exp_target);
    return p;
}

static inline xh_u32 xhalf_format_roll_complete_toast(char dst[48], xh_u32 exp_target) {
    dst[0] = '\0';
    xh_u32 p = 0u;
    p = xh_append_str(dst, p, 48u, "ROLL COMPLETE \xC2\xB7 ");
    p = xh_append_u32_pad2(dst, p, 48u, exp_target);
    p = xh_append_ch(dst, p, 48u, '/');
    p = xh_append_u32_pad2(dst, p, 48u, exp_target);
    return p;
}

/* =========================================================================
 * 4. Analog Film Roll (24/36-exp) & 2-in-1 Diptych Coordinator FSM
 * ========================================================================= */
static inline void xhalf_fsm_init(xhalf_fsm_t *f) {
    if (!f) return;
    xh_zero(f, (xh_u32)sizeof(*f));
}

static inline void xhalf_fsm_select_mode(xhalf_fsm_t *f, xh_u32 mode) {
    if (!f) return;
    if (mode == (xh_u32)XHALF_MODE_FINISH_RESET) {
        if (f->roll_exp > 0u) {
            f->rolls_completed++;
            f->roll_id++;
        }
        f->roll_exp     = 0u;
        f->has_frame_a  = 0u;
        f->frame_a_hash = 0u;
        return;
    }
    if (mode >= (xh_u32)XHALF_MODE_COUNT) mode = (xh_u32)XHALF_MODE_OFF;
    xh_u32 new_target = xhalf_mode_roll_target(mode);
    if (mode == (xh_u32)XHALF_MODE_OFF) {
        f->active_mode  = (xh_u32)XHALF_MODE_OFF;
        f->has_frame_a  = 0u;
        f->frame_a_hash = 0u;
        f->roll_target  = 0u;
        return;
    }
    if (new_target != f->roll_target) {
        if (f->roll_exp > 0u && new_target != 0u) {
            f->roll_id++;
        }
        f->roll_exp    = 0u;
        f->roll_target = new_target;
    }
    if (!xhalf_mode_uses_diptych(mode)) {
        f->has_frame_a  = 0u;
        f->frame_a_hash = 0u;
    }
    f->active_mode = mode;
}

/* Advance Diptych + Roll FSM upon a verified new still capture!
 * Returns bitmask of XHALF_EV_* actions to perform. */
static inline xh_u32 xhalf_fsm_on_still(xhalf_fsm_t *f, xh_u32 shot_hash,
                                        xh_u32 *out_roll_exp, xh_u32 *out_roll_target,
                                        xh_u32 *out_roll_id) {
    if (!f || f->active_mode == (xh_u32)XHALF_MODE_OFF || shot_hash == 0u) return XHALF_EV_NONE;
    xh_u32 ev = XHALF_EV_NONE;

    if (xhalf_mode_uses_diptych(f->active_mode)) {
        if (!f->has_frame_a) {
            f->has_frame_a  = 1u;
            f->frame_a_hash = shot_hash;
            ev |= XHALF_EV_FRAME_A;
        } else {
            f->has_frame_a  = 0u;
            f->frame_a_hash = 0u;
            f->diptychs_saved++;
            ev |= XHALF_EV_STITCH_READY;
        }
    }

    xh_u32 tgt = xhalf_mode_roll_target(f->active_mode);
    if (tgt > 0u) {
        f->roll_target = tgt;
        if (f->roll_id == 0u) f->roll_id = 1u;
        f->roll_exp++;
        if (out_roll_exp)    *out_roll_exp    = f->roll_exp;
        if (out_roll_target) *out_roll_target = tgt;
        if (out_roll_id)     *out_roll_id     = f->roll_id;
        ev |= XHALF_EV_ROLL_STEP;
        if (f->roll_exp >= tgt) {
            ev |= XHALF_EV_ROLL_COMPLETE;
            f->rolls_completed++;
            f->roll_exp     = 0u;
            f->roll_id++;
            f->has_frame_a  = 0u;
            f->frame_a_hash = 0u;
        }
    } else {
        if (out_roll_exp)    *out_roll_exp    = 0u;
        if (out_roll_target) *out_roll_target = 0u;
        if (out_roll_id)     *out_roll_id     = f->roll_id;
    }
    return ev;
}

/* Build or incrementally update lightweight Analog Roll manifest (`ROLL_###.TXT`).
 * Preserves existing shot lines ("01 100MSDCF/DSC00001.JPG\n"...) from prev_txt when exp_cur > 1! */
static inline xh_u32 xhalf_build_roll_manifest(
    const char *prev_txt, xh_u32 prev_len,
    xh_u32 roll_id, xh_u32 exp_cur, xh_u32 exp_target,
    const char *status_str, xh_u32 mode,
    const char *new_shot_rel,
    char *out_buf, xh_u32 out_cap
) {
    if (!out_buf || out_cap < 128u) return 0u;
    xh_u32 p = 0u;
    out_buf[0] = '\0';

    p = xh_append_str(out_buf, p, out_cap, "# A7CII X-HALF ANALOG FILM ROLL\nROLL=");
    p = xh_append_u32_pad3(out_buf, p, out_cap, roll_id ? roll_id : 1u);
    p = xh_append_str(out_buf, p, out_cap, "\nTARGET=");
    p = xh_append_u32_pad2(out_buf, p, out_cap, exp_target);
    p = xh_append_str(out_buf, p, out_cap, "\nEXPOSURES=");
    p = xh_append_u32_pad2(out_buf, p, out_cap, exp_cur);
    p = xh_append_str(out_buf, p, out_cap, "\nSTATUS=");
    p = xh_append_str(out_buf, p, out_cap, status_str ? status_str : "ACTIVE");
    p = xh_append_str(out_buf, p, out_cap, "\nMODE=");
    p = xh_append_str(out_buf, p, out_cap, xhalf_mode_tag(mode));
    p = xh_append_ch(out_buf, p, out_cap, '\n');

    if (prev_txt && prev_len > 0u) {
        xh_u32 pos = 0u;
        while (pos < prev_len) {
            xh_u32 ls = pos;
            while (pos < prev_len && prev_txt[pos] != '\n') pos++;
            xh_u32 le = pos;
            if (pos < prev_len && prev_txt[pos] == '\n') pos++;
            while (le > ls && prev_txt[le - 1u] == '\r') le--;
            if (le >= ls + 4u &&
                prev_txt[ls] >= '0' && prev_txt[ls] <= '9' &&
                prev_txt[ls + 1u] >= '0' && prev_txt[ls + 1u] <= '9' &&
                prev_txt[ls + 2u] == ' ') {
                for (xh_u32 k = ls; k < le; k++) p = xh_append_ch(out_buf, p, out_cap, prev_txt[k]);
                p = xh_append_ch(out_buf, p, out_cap, '\n');
            }
        }
    }

    if (new_shot_rel && new_shot_rel[0] != '\0' && exp_cur > 0u) {
        p = xh_append_u32_pad2(out_buf, p, out_cap, exp_cur);
        p = xh_append_ch(out_buf, p, out_cap, ' ');
        p = xh_append_str(out_buf, p, out_cap, new_shot_rel);
        p = xh_append_ch(out_buf, p, out_cap, '\n');
    }
    return p;
}

/* =========================================================================
 * 5. EXIF Orientation (0x0112) & Sony MPF Embedded Screennail Probe
 * ========================================================================= */
static inline xh_u32 xhalf_probe_exif_orientation(const xh_u8 *jpg, xh_u32 len) {
    if (!jpg || len < 20u || jpg[0] != 0xFFu || jpg[1] != 0xD8u) return 1u;
    xh_u32 pos = 2u;
    while (pos + 4u <= len) {
        if (jpg[pos] != 0xFFu) break;
        while (pos < len && jpg[pos] == 0xFFu) pos++;
        if (pos >= len) break;
        xh_u8 mk = jpg[pos++];
        if (mk == 0xD9u || mk == 0xDAu) break;
        if (mk == 0x01u || (mk >= 0xD0u && mk <= 0xD7u)) continue;
        if (pos + 2u > len) break;
        xh_u32 slen = xh_rd16_be(&jpg[pos]);
        if (slen < 2u || pos + slen > len) break;
        if (mk == 0xE1u && slen >= 20u) {
            const xh_u8 *seg = &jpg[pos + 2u];
            xh_u32 dlen = slen - 2u;
            if (seg[0] == 'E' && seg[1] == 'x' && seg[2] == 'i' && seg[3] == 'f' &&
                seg[4] == 0u && seg[5] == 0u && dlen >= 18u) {
                const xh_u8 *tiff = seg + 6u;
                xh_u32 tlen = dlen - 6u;
                int is_be = (tiff[0] == 'M' && tiff[1] == 'M');
                int is_le = (tiff[0] == 'I' && tiff[1] == 'I');
                if (is_be || is_le) {
                    xh_u32 ifd0 = is_be ? xh_rd32_be(tiff + 4u) : xh_rd32_le(tiff + 4u);
                    if (ifd0 + 2u <= tlen) {
                        xh_u16 nent = is_be ? xh_rd16_be(tiff + ifd0) : xh_rd16_le(tiff + ifd0);
                        for (xh_u16 i = 0u; i < nent && i < 128u; i++) {
                            xh_u32 eo = ifd0 + 2u + (xh_u32)i * 12u;
                            if (eo + 12u > tlen) break;
                            xh_u16 tag = is_be ? xh_rd16_be(tiff + eo) : xh_rd16_le(tiff + eo);
                            if (tag == 0x0112u) {
                                xh_u16 ori = is_be ? xh_rd16_be(tiff + eo + 8u) : xh_rd16_le(tiff + eo + 8u);
                                return (ori >= 1u && ori <= 8u) ? (xh_u32)ori : 1u;
                            }
                        }
                    }
                }
            }
        }
        pos += slen;
    }
    return 1u;
}

/* Locate embedded Sony MPF Entry 1 (1616x1080 baseline screennail) inside large 33MP .JPG files! */
static inline int xhalf_probe_mpf_preview(const xh_u8 *hdr, xh_u32 hdr_len, xh_u64 file_len,
                                          xh_u32 *out_off, xh_u32 *out_len) {
    if (!hdr || hdr_len < 32u || hdr[0] != 0xFFu || hdr[1] != 0xD8u || !out_off || !out_len) return 0;
    xh_u32 pos = 2u;
    while (pos + 4u <= hdr_len) {
        if (hdr[pos] != 0xFFu) break;
        while (pos < hdr_len && hdr[pos] == 0xFFu) pos++;
        if (pos >= hdr_len) break;
        xh_u8 mk = hdr[pos++];
        if (mk == 0xD9u || mk == 0xDAu) break;
        if (mk == 0x01u || (mk >= 0xD0u && mk <= 0xD7u)) continue;
        if (pos + 2u > hdr_len) break;
        xh_u32 slen = xh_rd16_be(&hdr[pos]);
        if (slen < 2u || pos + slen > hdr_len) break;
        if (mk == 0xE2u && slen >= 32u) {
            const xh_u8 *seg = &hdr[pos + 2u];
            xh_u32 dlen = slen - 2u;
            if (seg[0] == 'M' && seg[1] == 'P' && seg[2] == 'F' && seg[3] == 0u) {
                const xh_u8 *tiff = seg + 4u;
                xh_u32 tlen = dlen - 4u;
                xh_u32 tiff_file_base = (pos + 2u) + 4u;
                int is_be = (tiff[0] == 'M' && tiff[1] == 'M');
                int is_le = (tiff[0] == 'I' && tiff[1] == 'I');
                if ((is_be || is_le) && tlen >= 12u) {
                    xh_u32 ifd = is_be ? xh_rd32_be(tiff + 4u) : xh_rd32_le(tiff + 4u);
                    if (ifd + 2u <= tlen) {
                        xh_u16 cnt = is_be ? xh_rd16_be(tiff + ifd) : xh_rd16_le(tiff + ifd);
                        xh_u32 n_imgs = 0u, mpe_off = 0u;
                        for (xh_u16 i = 0u; i < cnt && ifd + 2u + (xh_u32)(i + 1u) * 12u <= tlen; i++) {
                            const xh_u8 *e = tiff + ifd + 2u + (xh_u32)i * 12u;
                            xh_u16 tag = is_be ? xh_rd16_be(e) : xh_rd16_le(e);
                            xh_u32 val = is_be ? xh_rd32_be(e + 8u) : xh_rd32_le(e + 8u);
                            if (tag == 0xB001u) n_imgs = val;
                            else if (tag == 0xB002u) mpe_off = val;
                        }
                        if (n_imgs >= 2u && mpe_off + 32u <= tlen) {
                            const xh_u8 *e1 = tiff + mpe_off + 16u;
                            xh_u32 sz1  = is_be ? xh_rd32_be(e1 + 4u) : xh_rd32_le(e1 + 4u);
                            xh_u32 off1 = is_be ? xh_rd32_be(e1 + 8u) : xh_rd32_le(e1 + 8u);
                            xh_u64 abs_off = (xh_u64)tiff_file_base + (xh_u64)off1;
                            if (sz1 >= 1024u && sz1 <= XHALF_MAX_SRC_JPG_BYTES &&
                                abs_off + (xh_u64)sz1 <= file_len && abs_off <= 0xFFFFFFFFULL) {
                                *out_off = (xh_u32)abs_off;
                                *out_len = sz1;
                                return 1;
                            }
                        }
                    }
                }
            }
        }
        pos += slen;
    }
    return 0;
}

/* =========================================================================
 * 6. Pure-Integer Clean-Room Baseline JPEG Decoder / Compositor / Encoder
 *    (0 FP/SIMD, 0 libc, 0 heap, supports 4:2:0 / 4:2:2 / 4:4:4 / Gray)
 * ========================================================================= */
static const xh_u8 XH_ZZ[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

static const xh_u8 XH_Q_LUMA[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,
    12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,
    14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68,109,103, 77,
    24, 35, 55, 64, 81,104,113, 92,
    49, 64, 78, 87,103,121,120,101,
    72, 92, 95, 98,112,100,103, 99
};

static const xh_u8 XH_Q_CHROMA[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99
};

static const xh_u8 XH_DC_Y_BITS[16] = {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0};
static const xh_u8 XH_DC_Y_VALS[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const xh_u8 XH_DC_C_BITS[16] = {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0};
static const xh_u8 XH_DC_C_VALS[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const xh_u8 XH_AC_Y_BITS[16] = {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125};
static const xh_u8 XH_AC_Y_VALS[162] = {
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
static const xh_u8 XH_AC_C_BITS[16] = {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,119};
static const xh_u8 XH_AC_C_VALS[162] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

/* Exact orthonormal 8-point integer IDCT & FDCT (Q14 fixed-point, 0 FP, 0 division!) */
static inline void xh_idct_1d(const xh_i32 *in, xh_i32 *out, xh_i32 stride) {
    static const xh_i16 M[8][8] = {
        { 5793,  8035,  7568,  6811,  5793,  4551,  3135,  1598 },
        { 5793,  6811,  3135, -1598, -5793, -8035, -7568, -4551 },
        { 5793,  4551, -3135, -8035, -5793,  1598,  7568,  6811 },
        { 5793,  1598, -7568, -4551,  5793,  6811, -3135, -8035 },
        { 5793, -1598, -7568,  4551,  5793, -6811, -3135,  8035 },
        { 5793, -4551, -3135,  8035, -5793, -1598,  7568, -6811 },
        { 5793, -6811,  3135,  1598, -5793,  8035, -7568,  4551 },
        { 5793, -8035,  7568, -6811,  5793, -4551,  3135, -1598 }
    };
    for (xh_i32 x = 0; x < 8; x++) {
        xh_i32 s = 0;
        for (xh_i32 u = 0; u < 8; u++) s += in[u * stride] * (xh_i32)M[x][u];
        out[x * stride] = (s + 8192) >> 14;
    }
}

static inline void xh_idct_8x8(const xh_i32 coef[64], xh_u8 out[64]) {
    xh_i32 tmp[64], blk[64];
    for (xh_i32 r = 0; r < 8; r++) xh_idct_1d(&coef[r * 8], &tmp[r * 8], 1);
    for (xh_i32 c = 0; c < 8; c++) xh_idct_1d(&tmp[c], &blk[c], 8);
    for (xh_i32 i = 0; i < 64; i++) out[i] = xh_clamp8(blk[i] + 128);
}

static inline void xh_fdct_1d(const xh_i32 *in, xh_i32 *out, xh_i32 stride) {
    static const xh_i16 M[8][8] = {
        { 5793,  5793,  5793,  5793,  5793,  5793,  5793,  5793 },
        { 8035,  6811,  4551,  1598, -1598, -4551, -6811, -8035 },
        { 7568,  3135, -3135, -7568, -7568, -3135,  3135,  7568 },
        { 6811, -1598, -8035, -4551,  4551,  8035,  1598, -6811 },
        { 5793, -5793, -5793,  5793,  5793, -5793, -5793,  5793 },
        { 4551, -8035,  1598,  6811, -6811, -1598,  8035, -4551 },
        { 3135, -7568,  7568, -3135, -3135,  7568, -7568,  3135 },
        { 1598, -4551,  6811, -8035,  8035, -6811,  4551, -1598 }
    };
    for (xh_i32 u = 0; u < 8; u++) {
        xh_i32 s = 0;
        for (xh_i32 x = 0; x < 8; x++) s += in[x * stride] * (xh_i32)M[u][x];
        out[u * stride] = (s >= 0) ? ((s + 8192) >> 14) : -(((-s) + 8192) >> 14);
    }
}

static inline void xh_fdct_8x8(const xh_i32 in[64], xh_i32 out[64]) {
    xh_i32 tmp[64];
    for (xh_i32 r = 0; r < 8; r++) xh_fdct_1d(&in[r * 8], &tmp[r * 8], 1);
    for (xh_i32 c = 0; c < 8; c++) xh_fdct_1d(&tmp[c], &out[c], 8);
}

/* ---- Baseline JPEG Decoder Context ---- */
typedef struct {
    xh_u8  counts[16];
    xh_u8  syms[256];
    xh_i32 maxcode[17];
    xh_i32 valoffset[17];
    xh_u8  valid;
} xh_huff_dec_t;

typedef struct {
    const xh_u8  *data;
    xh_u32        len;
    xh_u32        pos;
    xh_u32        bitbuf;
    xh_i32        bitcnt;
    xh_u32        w, h, ncomp;
    xh_u32        hmax, vmax;
    xh_u32        dri;
    xh_u8         cid[3], hs[3], vs[3], qt_id[3], dc_id[3], ac_id[3];
    xh_u16        qt[4][64];
    xh_u8         qt_valid[4];
    xh_huff_dec_t h_dc[4];
    xh_huff_dec_t h_ac[4];
    xh_i32        dc_pred[3];
    xh_u8         eof;
    xh_u8         hit_marker;
} xh_jpg_dec_t;

static inline void xh_huff_dec_build(xh_huff_dec_t *ht) {
    xh_i32 code = 0, idx = 0;
    ht->maxcode[0] = -1;
    ht->valoffset[0] = 0;
    for (xh_i32 bits = 1; bits <= 16; bits++) {
        xh_i32 cnt = (xh_i32)ht->counts[bits - 1];
        if (cnt > 0) {
            ht->valoffset[bits] = idx - code;
            idx += cnt;
            code += cnt;
            ht->maxcode[bits] = code - 1;
        } else {
            ht->maxcode[bits] = -1;
            ht->valoffset[bits] = 0;
        }
        code <<= 1;
    }
    ht->valid = 1u;
}

static inline void xh_huff_dec_load_std(xh_huff_dec_t *ht, const xh_u8 bits[16], const xh_u8 *vals, xh_u32 nvals) {
    for (xh_u32 i = 0u; i < 16u; i++) ht->counts[i] = bits[i];
    for (xh_u32 i = 0u; i < nvals && i < 256u; i++) ht->syms[i] = vals[i];
    xh_huff_dec_build(ht);
}

static inline xh_i32 xh_dec_get_bit(xh_jpg_dec_t *d) {
    if (d->bitcnt == 0) {
        if (d->hit_marker != 0u || d->pos >= d->len) {
            d->eof = 1u;
            return 0;
        }
        xh_u8 b = d->data[d->pos++];
        if (b == 0xFFu) {
            while (d->pos < d->len && d->data[d->pos] == 0xFFu) d->pos++;
            if (d->pos >= d->len) { d->eof = 1u; return 0; }
            xh_u8 nxt = d->data[d->pos++];
            if (nxt != 0x00u) {
                d->pos -= 2u;
                d->hit_marker = nxt;
                b = 0u;
            }
        }
        d->bitbuf = b;
        d->bitcnt = 8;
    }
    d->bitcnt--;
    return (xh_i32)((d->bitbuf >> d->bitcnt) & 1u);
}

static inline xh_i32 xh_dec_get_bits(xh_jpg_dec_t *d, xh_i32 n) {
    xh_i32 v = 0;
    for (xh_i32 i = 0; i < n; i++) v = (v << 1) | xh_dec_get_bit(d);
    return v;
}

static inline xh_i32 xh_dec_extend(xh_i32 v, xh_i32 t) {
    if (t <= 0) return 0;
    xh_i32 vt = 1 << (t - 1);
    return (v < vt) ? (v - (1 << t) + 1) : v;
}

static inline xh_i32 xh_dec_huff(xh_jpg_dec_t *d, const xh_huff_dec_t *ht) {
    xh_i32 code = 0;
    for (xh_i32 bits = 1; bits <= 16; bits++) {
        code = (code << 1) | xh_dec_get_bit(d);
        if (ht->maxcode[bits] >= 0 && code <= ht->maxcode[bits]) {
            xh_i32 idx = code + ht->valoffset[bits];
            if (idx >= 0 && idx < 256) return (xh_i32)ht->syms[idx];
            return -1;
        }
    }
    return -1;
}

static inline int xh_dec_block(xh_jpg_dec_t *d, xh_u32 ci, xh_u8 out64[64]) {
    const xh_huff_dec_t *hdc = &d->h_dc[d->dc_id[ci]];
    const xh_huff_dec_t *hac = &d->h_ac[d->ac_id[ci]];
    const xh_u16 *qt = d->qt[d->qt_id[ci]];
    if (!hdc->valid || !hac->valid || !d->qt_valid[d->qt_id[ci]]) return 0;

    xh_i32 coef[64];
    for (xh_i32 i = 0; i < 64; i++) coef[i] = 0;

    xh_i32 t = xh_dec_huff(d, hdc);
    if (t < 0 || t > 15) return 0;
    xh_i32 diff = xh_dec_extend(xh_dec_get_bits(d, t), t);
    d->dc_pred[ci] += diff;
    coef[0] = d->dc_pred[ci] * (xh_i32)qt[0];

    for (xh_i32 k = 1; k < 64; ) {
        xh_i32 rs = xh_dec_huff(d, hac);
        if (rs < 0) return 0;
        xh_i32 s = rs & 15;
        xh_i32 r = (rs >> 4) & 15;
        if (s == 0) {
            if (r == 15) { k += 16; continue; }
            break;
        }
        k += r;
        if (k >= 64) break;
        xh_i32 val = xh_dec_extend(xh_dec_get_bits(d, s), s);
        coef[XH_ZZ[k]] = val * (xh_i32)qt[k];
        k++;
    }
    xh_idct_8x8(coef, out64);
    return 1;
}

/* Compute production or custom Diptych layout */
static inline int xhalf_make_layout(xh_u32 canvas_w, xh_u32 canvas_h,
                                    xh_u32 border_px, xh_u32 divider_px,
                                    xhalf_layout_t *out) {
    if (!out || canvas_w < 64u || canvas_h < 64u) return 0;
    if (border_px * 2u + divider_px + 16u > canvas_w) return 0;
    if (border_px * 2u + 16u > canvas_h) return 0;
    xh_u32 avail_w = canvas_w - border_px * 2u - divider_px;
    xh_u32 half_w  = avail_w >> 1u;
    xh_u32 half_h  = canvas_h - border_px * 2u;
    if (half_w < 8u || half_h < 8u) return 0;
    out->canvas_w   = canvas_w;
    out->canvas_h   = canvas_h;
    out->border_px  = border_px;
    out->divider_px = divider_px;
    out->left_x     = border_px;
    out->left_y     = border_px;
    out->right_x    = border_px + half_w + divider_px;
    out->right_y    = border_px;
    out->half_w     = half_w;
    out->half_h     = half_h;
    return 1;
}

/* Fill Diptych canvas with crisp White or Matte-Black border + subtle 2px center film divider! */
static inline void xhalf_fill_diptych_border(xh_u8 *rgb_canvas, const xhalf_layout_t *lay, xh_u32 theme) {
    if (!rgb_canvas || !lay) return;
    xh_u8 bg_r = (theme == XHALF_THEME_BLACK) ? 14u  : 250u;
    xh_u8 bg_g = (theme == XHALF_THEME_BLACK) ? 14u  : 250u;
    xh_u8 bg_b = (theme == XHALF_THEME_BLACK) ? 14u  : 250u;
    xh_u8 dv_r = (theme == XHALF_THEME_BLACK) ? 48u  : 216u;
    xh_u8 dv_g = (theme == XHALF_THEME_BLACK) ? 48u  : 216u;
    xh_u8 dv_b = (theme == XHALF_THEME_BLACK) ? 48u  : 216u;

    xh_u32 n_px = lay->canvas_w * lay->canvas_h;
    for (xh_u32 i = 0u; i < n_px; i++) {
        xh_u32 o = i * 3u;
        rgb_canvas[o]      = bg_r;
        rgb_canvas[o + 1u] = bg_g;
        rgb_canvas[o + 2u] = bg_b;
    }

    /* Subtle 2-px vertical film-frame hairline down the center of the divider gap */
    if (lay->divider_px >= 4u) {
        xh_u32 mid_x = lay->left_x + lay->half_w + (lay->divider_px >> 1u);
        xh_u32 x0 = (mid_x > 0u) ? (mid_x - 1u) : 0u;
        xh_u32 x1 = (mid_x < lay->canvas_w) ? mid_x : (lay->canvas_w - 1u);
        xh_u32 y0 = lay->left_y;
        xh_u32 y1 = lay->left_y + lay->half_h;
        if (y1 > lay->canvas_h) y1 = lay->canvas_h;
        for (xh_u32 y = y0; y < y1; y++) {
            for (xh_u32 x = x0; x <= x1; x++) {
                xh_u32 o = (y * lay->canvas_w + x) * 3u;
                rgb_canvas[o]      = dv_r;
                rgb_canvas[o + 1u] = dv_g;
                rgb_canvas[o + 2u] = dv_b;
            }
        }
    }
}

/* Decode a Baseline JPEG directly into target sub-rectangle (rx, ry, rw, rh) of rgb_canvas
 * with EXIF Orientation handling (1=normal, 3=180, 6=90CW, 8=90CCW), aspect-preserving center crop,
 * and Q8 within-MCU integer bilinear sampling (0 extra RAM, 0 FP, instant yield_cb support)! */
static inline xhalf_err_t xhalf_jpeg_decode_into_rect(
    const xh_u8 *jpg, xh_u32 jpg_len, xh_u32 orientation,
    xh_u8 *rgb_canvas, xh_u32 canvas_w, xh_u32 canvas_h,
    xh_u32 rx, xh_u32 ry, xh_u32 rw, xh_u32 rh,
    xh_jpg_dec_t *d,
    xhalf_yield_fn_t yield_cb, void *yield_ctx
) {
    if (!jpg || jpg_len < 32u || !rgb_canvas || !d || rw == 0u || rh == 0u) return XHALF_ERR_BAD_ARG;
    if (rx + rw > canvas_w || ry + rh > canvas_h) return XHALF_ERR_BAD_ARG;
    if (jpg[0] != 0xFFu || jpg[1] != 0xD8u) return XHALF_ERR_NO_SOI;

    xh_zero(d, (xh_u32)sizeof(*d));
    d->data = jpg; d->len = jpg_len;

    xh_u32 pos = 2u;
    int got_sof = 0, got_sos = 0, got_dht = 0;
    while (pos + 4u <= jpg_len) {
        if (jpg[pos] != 0xFFu) { pos++; continue; }
        while (pos < jpg_len && jpg[pos] == 0xFFu) pos++;
        if (pos >= jpg_len) break;
        xh_u8 mk = jpg[pos++];
        if (mk == 0xD9u) break;
        if (mk == 0x01u || (mk >= 0xD0u && mk <= 0xD7u)) continue;
        if (pos + 2u > jpg_len) break;
        xh_u32 slen = xh_rd16_be(&jpg[pos]);
        if (slen < 2u || pos + slen > jpg_len) break;
        const xh_u8 *seg = &jpg[pos + 2u];
        xh_u32 dlen = slen - 2u;

        if (mk == 0xDBu) {
            xh_u32 p = 0u;
            while (p < dlen) {
                xh_u8 pq_tq = seg[p++];
                xh_u32 prec = (pq_tq >> 4u) & 0xFu;
                xh_u32 tq   = pq_tq & 0xFu;
                xh_u32 need = prec ? 128u : 64u;
                if (tq >= 4u || p + need > dlen) break;
                for (xh_u32 k = 0u; k < 64u; k++) {
                    d->qt[tq][k] = prec ? xh_rd16_be(&seg[p + k * 2u]) : (xh_u16)seg[p + k];
                }
                d->qt_valid[tq] = 1u;
                p += need;
            }
        } else if (mk == 0xC4u) {
            xh_u32 p = 0u;
            while (p + 17u <= dlen) {
                xh_u8 tc_th = seg[p++];
                xh_u32 tc = (tc_th >> 4u) & 0xFu;
                xh_u32 th = tc_th & 0xFu;
                if (tc > 1u || th >= 4u) break;
                xh_huff_dec_t *ht = (tc == 0u) ? &d->h_dc[th] : &d->h_ac[th];
                xh_u32 tot = 0u;
                for (xh_u32 i = 0u; i < 16u; i++) { ht->counts[i] = seg[p++]; tot += ht->counts[i]; }
                if (tot > 256u || p + tot > dlen) break;
                for (xh_u32 i = 0u; i < tot; i++) ht->syms[i] = seg[p++];
                xh_huff_dec_build(ht);
                got_dht = 1;
            }
        } else if (mk == 0xDDu && dlen >= 2u) {
            d->dri = xh_rd16_be(seg);
        } else if (mk == 0xC0u && dlen >= 6u) {
            if (seg[0] != 8u) return XHALF_ERR_UNSUP_SOF;
            d->h = xh_rd16_be(&seg[1]);
            d->w = xh_rd16_be(&seg[3]);
            d->ncomp = seg[5];
            if (d->w < 8u || d->h < 8u || (d->ncomp != 1u && d->ncomp != 3u)) return XHALF_ERR_UNSUP_SOF;
            if (dlen < 6u + d->ncomp * 3u) return XHALF_ERR_UNSUP_SOF;
            d->hmax = 1u; d->vmax = 1u;
            for (xh_u32 c = 0u; c < d->ncomp; c++) {
                d->cid[c]   = seg[6u + c * 3u];
                xh_u8 hv    = seg[6u + c * 3u + 1u];
                d->hs[c]    = (xh_u8)((hv >> 4u) & 0xFu);
                d->vs[c]    = (xh_u8)(hv & 0xFu);
                d->qt_id[c] = seg[6u + c * 3u + 2u] & 3u;
                if (d->hs[c] == 0u || d->hs[c] > 2u || d->vs[c] == 0u || d->vs[c] > 2u) {
                    return XHALF_ERR_UNSUP_SOF;
                }
                if (d->hs[c] > d->hmax) d->hmax = d->hs[c];
                if (d->vs[c] > d->vmax) d->vmax = d->vs[c];
            }
            got_sof = 1;
        } else if (mk == 0xC2u) {
            return XHALF_ERR_UNSUP_SOF;
        } else if (mk == 0xDAu && got_sof && dlen >= 1u) {
            xh_u32 ns = seg[0];
            if (ns != d->ncomp || dlen < 1u + ns * 2u + 3u) return XHALF_ERR_UNSUP_SOF;
            for (xh_u32 i = 0u; i < ns; i++) {
                xh_u8 cs    = seg[1u + i * 2u];
                xh_u8 td_ta = seg[1u + i * 2u + 1u];
                for (xh_u32 c = 0u; c < d->ncomp; c++) {
                    if (d->cid[c] == cs) {
                        d->dc_id[c] = (xh_u8)((td_ta >> 4u) & 3u);
                        d->ac_id[c] = (xh_u8)(td_ta & 3u);
                    }
                }
            }
            d->pos = pos + slen;
            got_sos = 1;
            break;
        }
        pos += slen;
    }
    if (!got_sof || !got_sos) return XHALF_ERR_UNSUP_SOF;

    if (!got_dht) {
        xh_huff_dec_load_std(&d->h_dc[0], XH_DC_Y_BITS, XH_DC_Y_VALS, 12u);
        xh_huff_dec_load_std(&d->h_ac[0], XH_AC_Y_BITS, XH_AC_Y_VALS, 162u);
        xh_huff_dec_load_std(&d->h_dc[1], XH_DC_C_BITS, XH_DC_C_VALS, 12u);
        xh_huff_dec_load_std(&d->h_ac[1], XH_AC_C_BITS, XH_AC_C_VALS, 162u);
    }

    xh_u32 ori = (orientation == 3u || orientation == 6u || orientation == 8u) ? orientation : 1u;
    int swap_wh = (ori == 6u || ori == 8u) ? 1 : 0;
    xh_u32 ow = swap_wh ? d->h : d->w;
    xh_u32 oh = swap_wh ? d->w : d->h;

    xh_u32 crop_w = ow, crop_h = oh, crop_x0 = 0u, crop_y0 = 0u;
    if ((xh_u64)ow * (xh_u64)rh > (xh_u64)oh * (xh_u64)rw) {
        crop_w = (xh_u32)(((xh_u64)oh * (xh_u64)rw) / (xh_u64)rh);
        if (crop_w < 1u) crop_w = 1u;
        crop_x0 = (ow - crop_w) >> 1u;
    } else if ((xh_u64)oh * (xh_u64)rw > (xh_u64)ow * (xh_u64)rh) {
        crop_h = (xh_u32)(((xh_u64)ow * (xh_u64)rh) / (xh_u64)rw);
        if (crop_h < 1u) crop_h = 1u;
        crop_y0 = (oh - crop_h) >> 1u;
    }

    xh_u32 mcu_w   = d->hmax * 8u;
    xh_u32 mcu_h   = d->vmax * 8u;
    xh_u32 mcus_x  = (d->w + mcu_w - 1u) / mcu_w;
    xh_u32 mcus_y  = (d->h + mcu_h - 1u) / mcu_h;
    xh_u32 mcu_cnt = 0u;

    xh_u8 y_blk[4][64], cb_blk[4][64], cr_blk[4][64];
    xh_u8 mcu_rgb[16u * 16u * 3u];

    for (xh_u32 my = 0u; my < mcus_y; my++) {
        if (yield_cb && yield_cb(yield_ctx)) return XHALF_ERR_PREEMPTED;
        for (xh_u32 mx = 0u; mx < mcus_x; mx++) {
            if (d->dri > 0u && mcu_cnt > 0u && (mcu_cnt % d->dri) == 0u) {
                d->bitcnt = 0;
                d->hit_marker = 0u;
                d->dc_pred[0] = d->dc_pred[1] = d->dc_pred[2] = 0;
                while (d->pos + 1u < d->len &&
                       !(d->data[d->pos] == 0xFFu && d->data[d->pos + 1u] >= 0xD0u && d->data[d->pos + 1u] <= 0xD7u)) {
                    d->pos++;
                }
                if (d->pos + 1u < d->len) d->pos += 2u;
            }
            mcu_cnt++;

            xh_u32 ny = (xh_u32)d->hs[0] * (xh_u32)d->vs[0];
            for (xh_u32 b = 0u; b < ny; b++) {
                if (!xh_dec_block(d, 0u, y_blk[b])) return XHALF_ERR_DECODE;
            }
            if (d->ncomp == 3u) {
                xh_u32 ncb = (xh_u32)d->hs[1] * (xh_u32)d->vs[1];
                xh_u32 ncr = (xh_u32)d->hs[2] * (xh_u32)d->vs[2];
                for (xh_u32 b = 0u; b < ncb; b++) if (!xh_dec_block(d, 1u, cb_blk[b])) return XHALF_ERR_DECODE;
                for (xh_u32 b = 0u; b < ncr; b++) if (!xh_dec_block(d, 2u, cr_blk[b])) return XHALF_ERR_DECODE;
            }

            for (xh_u32 py = 0u; py < mcu_h; py++) {
                xh_u32 by = (py >> 3u) * (xh_u32)d->hs[0];
                xh_u32 cy = (d->ncomp == 3u) ? ((py * (xh_u32)d->vs[1]) / d->vmax) : 0u;
                for (xh_u32 px = 0u; px < mcu_w; px++) {
                    xh_u32 bi = by + (px >> 3u);
                    xh_i32 Y  = (xh_i32)y_blk[bi][(py & 7u) * 8u + (px & 7u)];
                    xh_i32 R = Y, G = Y, B = Y;
                    if (d->ncomp == 3u) {
                        xh_u32 cx  = (px * (xh_u32)d->hs[1]) / d->hmax;
                        xh_u32 cbi = (cy >> 3u) * (xh_u32)d->hs[1] + (cx >> 3u);
                        xh_u32 co  = (cy & 7u) * 8u + (cx & 7u);
                        xh_i32 Cb  = (xh_i32)cb_blk[cbi][co] - 128;
                        xh_i32 Cr  = (xh_i32)cr_blk[cbi][co] - 128;
                        R = Y + ((1436 * Cr + 512) >> 10);
                        G = Y - ((352 * Cb + 731 * Cr + 512) >> 10);
                        B = Y + ((1815 * Cb + 512) >> 10);
                    }
                    xh_u32 mo = (py * mcu_w + px) * 3u;
                    mcu_rgb[mo]      = xh_clamp8(R);
                    mcu_rgb[mo + 1u] = xh_clamp8(G);
                    mcu_rgb[mo + 2u] = xh_clamp8(B);
                }
            }

            xh_u32 sx0 = mx * mcu_w;
            xh_u32 sy0 = my * mcu_h;
            xh_u32 sx1 = sx0 + mcu_w; if (sx1 > d->w) sx1 = d->w;
            xh_u32 sy1 = sy0 + mcu_h; if (sy1 > d->h) sy1 = d->h;

            xh_u32 ox0, ox1, oy0, oy1;
            if (ori == 6u) {
                ox0 = d->h - sy1; ox1 = d->h - sy0;
                oy0 = sx0;        oy1 = sx1;
            } else if (ori == 8u) {
                ox0 = sy0;        ox1 = sy1;
                oy0 = d->w - sx1; oy1 = d->w - sx0;
            } else if (ori == 3u) {
                ox0 = d->w - sx1; ox1 = d->w - sx0;
                oy0 = d->h - sy1; oy1 = d->h - sy0;
            } else {
                ox0 = sx0; ox1 = sx1;
                oy0 = sy0; oy1 = sy1;
            }

            if (ox1 <= crop_x0 || ox0 >= crop_x0 + crop_w) continue;
            if (oy1 <= crop_y0 || oy0 >= crop_y0 + crop_h) continue;

            xh_u32 cox0 = (ox0 > crop_x0) ? (ox0 - crop_x0) : 0u;
            xh_u32 cox1 = (ox1 < crop_x0 + crop_w) ? (ox1 - crop_x0) : crop_w;
            xh_u32 coy0 = (oy0 > crop_y0) ? (oy0 - crop_y0) : 0u;
            xh_u32 coy1 = (oy1 < crop_y0 + crop_h) ? (oy1 - crop_y0) : crop_h;

            xh_u32 dx0 = (xh_u32)(((xh_u64)cox0 * (xh_u64)rw) / (xh_u64)crop_w);
            xh_u32 dx1 = (xh_u32)(((xh_u64)cox1 * (xh_u64)rw + crop_w - 1u) / (xh_u64)crop_w);
            xh_u32 dy0 = (xh_u32)(((xh_u64)coy0 * (xh_u64)rh) / (xh_u64)crop_h);
            xh_u32 dy1 = (xh_u32)(((xh_u64)coy1 * (xh_u64)rh + crop_h - 1u) / (xh_u64)crop_h);
            if (dx1 > rw) dx1 = rw;
            if (dy1 > rh) dy1 = rh;

            xh_u32 mcu_rw = sx1 - sx0;
            xh_u32 mcu_rh = sy1 - sy0;

            for (xh_u32 dy = dy0; dy < dy1; dy++) {
                xh_u64 fy_q8 = (((xh_u64)dy * (xh_u64)crop_h) << 8u) / (xh_u64)rh;
                xh_u32 oy    = crop_y0 + (xh_u32)(fy_q8 >> 8u);
                xh_u32 wy    = (xh_u32)(fy_q8 & 0xFFu);
                for (xh_u32 dx = dx0; dx < dx1; dx++) {
                    xh_u64 fx_q8 = (((xh_u64)dx * (xh_u64)crop_w) << 8u) / (xh_u64)rw;
                    xh_u32 ox    = crop_x0 + (xh_u32)(fx_q8 >> 8u);
                    xh_u32 wx    = (xh_u32)(fx_q8 & 0xFFu);

                    xh_u32 sx, sy, s_wx, s_wy;
                    if (ori == 6u) {
                        sx = oy; sy = d->h - 1u - ox;
                        s_wx = wy; s_wy = 255u - wx;
                    } else if (ori == 8u) {
                        sx = d->w - 1u - oy; sy = ox;
                        s_wx = 255u - wy; s_wy = wx;
                    } else if (ori == 3u) {
                        sx = d->w - 1u - ox; sy = d->h - 1u - oy;
                        s_wx = 255u - wx; s_wy = 255u - wy;
                    } else {
                        sx = ox; sy = oy;
                        s_wx = wx; s_wy = wy;
                    }
                    if (sx < sx0 || sx >= sx1 || sy < sy0 || sy >= sy1) continue;

                    xh_u32 lx0 = sx - sx0;
                    xh_u32 ly0 = sy - sy0;
                    xh_u32 lx1 = (lx0 + 1u < mcu_rw) ? (lx0 + 1u) : lx0;
                    xh_u32 ly1 = (ly0 + 1u < mcu_rh) ? (ly0 + 1u) : ly0;

                    xh_u32 m00 = (ly0 * mcu_w + lx0) * 3u;
                    xh_u32 m10 = (ly0 * mcu_w + lx1) * 3u;
                    xh_u32 m01 = (ly1 * mcu_w + lx0) * 3u;
                    xh_u32 m11 = (ly1 * mcu_w + lx1) * 3u;

                    xh_u32 ix_w = 256u - s_wx;
                    xh_u32 iy_w = 256u - s_wy;
                    xh_u32 w00  = ix_w * iy_w;
                    xh_u32 w10  = s_wx * iy_w;
                    xh_u32 w01  = ix_w * s_wy;
                    xh_u32 w11  = s_wx * s_wy;

                    xh_u32 doff = ((ry + dy) * canvas_w + (rx + dx)) * 3u;
                    for (xh_u32 ch = 0u; ch < 3u; ch++) {
                        xh_u32 v = (xh_u32)mcu_rgb[m00 + ch] * w00 +
                                   (xh_u32)mcu_rgb[m10 + ch] * w10 +
                                   (xh_u32)mcu_rgb[m01 + ch] * w01 +
                                   (xh_u32)mcu_rgb[m11 + ch] * w11;
                        rgb_canvas[doff + ch] = (xh_u8)((v + 32768u) >> 16u);
                    }
                }
            }
        }
    }
    return XHALF_OK;
}

/* ---- Baseline YCbCr 4:2:0 JPEG Encoder ---- */
typedef struct {
    xh_u16 code[256];
    xh_u8  size[256];
} xh_huff_enc_t;

typedef struct {
    xh_u8        *out;
    xh_u32        cap;
    xh_u32        pos;
    xh_u32        bitbuf;
    xh_u32        bitcnt;
    xh_u8         overflow;
    xh_u8         qluma[64];
    xh_u8         qchroma[64];
    xh_huff_enc_t hdc_y, hdc_c, hac_y, hac_c;
} xh_jpg_enc_t;

static inline void xh_huff_enc_build(const xh_u8 bits[16], const xh_u8 *vals, xh_huff_enc_t *he) {
    for (xh_u32 i = 0u; i < 256u; i++) { he->code[i] = 0u; he->size[i] = 0u; }
    xh_u32 code = 0u, k = 0u;
    for (xh_u32 b = 1u; b <= 16u; b++) {
        for (xh_u32 i = 0u; i < bits[b - 1u]; i++) {
            xh_u8 sym = vals[k++];
            he->code[sym] = (xh_u16)code;
            he->size[sym] = (xh_u8)b;
            code++;
        }
        code <<= 1;
    }
}

static inline void xh_enc_put_byte(xh_jpg_enc_t *e, xh_u8 b) {
    if (e->pos < e->cap) e->out[e->pos++] = b;
    else e->overflow = 1u;
}

static inline void xh_enc_put_be16(xh_jpg_enc_t *e, xh_u16 v) {
    xh_enc_put_byte(e, (xh_u8)(v >> 8u));
    xh_enc_put_byte(e, (xh_u8)(v & 0xFFu));
}

static inline void xh_enc_put_bits(xh_jpg_enc_t *e, xh_u32 val, xh_u32 nbits) {
    for (xh_i32 i = (xh_i32)nbits - 1; i >= 0; i--) {
        e->bitbuf = (e->bitbuf << 1u) | ((val >> (xh_u32)i) & 1u);
        e->bitcnt++;
        if (e->bitcnt == 8u) {
            xh_u8 b = (xh_u8)(e->bitbuf & 0xFFu);
            xh_enc_put_byte(e, b);
            if (b == 0xFFu) xh_enc_put_byte(e, 0x00u);
            e->bitbuf = 0u;
            e->bitcnt = 0u;
        }
    }
}

static inline void xh_enc_flush_bits(xh_jpg_enc_t *e) {
    if (e->bitcnt > 0u) xh_enc_put_bits(e, 0x7Fu, 8u - e->bitcnt);
}

static inline xh_u32 xh_enc_cat(xh_i32 v, xh_u32 max_cat, xh_u32 *out_bits) {
    xh_i32 lim = (1 << max_cat) - 1;
    if (v > lim) v = lim;
    if (v < -lim) v = -lim;
    xh_i32 av = (v < 0) ? -v : v;
    xh_u32 cat = 0u;
    while (av > 0) { av >>= 1; cat++; }
    *out_bits = (v < 0) ? (xh_u32)((v + (1 << cat) - 1) & ((1 << cat) - 1)) : (xh_u32)v;
    return cat;
}

static inline void xh_enc_block(
    xh_jpg_enc_t *e, const xh_i32 px[64], const xh_u8 qtbl[64],
    const xh_huff_enc_t *hdc, const xh_huff_enc_t *hac, xh_i32 *dc_pred
) {
    xh_i32 dct[64], qz[64];
    xh_fdct_8x8(px, dct);
    for (xh_u32 k = 0u; k < 64u; k++) {
        xh_i32 v = dct[XH_ZZ[k]];
        xh_i32 q = (xh_i32)qtbl[k];
        qz[k] = (v >= 0) ? ((v + (q >> 1)) / q) : ((v - (q >> 1)) / q);
    }
    xh_i32 diff = qz[0] - *dc_pred;
    *dc_pred = qz[0];
    xh_u32 bits = 0u;
    xh_u32 cat = xh_enc_cat(diff, 11u, &bits);
    xh_enc_put_bits(e, hdc->code[cat], hdc->size[cat]);
    if (cat > 0u) xh_enc_put_bits(e, bits, cat);

    xh_u32 last_nz = 63u;
    while (last_nz > 0u && qz[last_nz] == 0) last_nz--;
    xh_u32 run = 0u;
    for (xh_u32 k = 1u; k <= last_nz; k++) {
        if (qz[k] == 0) {
            run++;
            if (run == 16u) {
                xh_enc_put_bits(e, hac->code[0xF0u], hac->size[0xF0u]);
                run = 0u;
            }
        } else {
            cat = xh_enc_cat(qz[k], 10u, &bits);
            xh_u8 sym = (xh_u8)((run << 4u) | cat);
            xh_enc_put_bits(e, hac->code[sym], hac->size[sym]);
            xh_enc_put_bits(e, bits, cat);
            run = 0u;
        }
    }
    if (last_nz < 63u) xh_enc_put_bits(e, hac->code[0x00u], hac->size[0x00u]);
}

static inline void xh_enc_write_dht(xh_jpg_enc_t *e, xh_u8 id, const xh_u8 bits[16],
                                    const xh_u8 *vals, xh_u32 nvals) {
    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xC4u);
    xh_enc_put_be16(e, (xh_u16)(2u + 1u + 16u + nvals));
    xh_enc_put_byte(e, id);
    for (xh_u32 i = 0u; i < 16u; i++) xh_enc_put_byte(e, bits[i]);
    for (xh_u32 i = 0u; i < nvals; i++) xh_enc_put_byte(e, vals[i]);
}

static inline xhalf_err_t xhalf_jpeg_encode_rgb(
    const xh_u8 *rgb, xh_u32 w, xh_u32 h, xh_u32 quality,
    xh_u8 *out_jpg, xh_u32 out_cap, xh_u32 *out_len,
    xh_jpg_enc_t *e,
    xhalf_yield_fn_t yield_cb, void *yield_ctx
) {
    if (!rgb || !out_jpg || !out_len || !e || w < 8u || h < 8u || out_cap < 1024u) {
        return XHALF_ERR_BAD_ARG;
    }
    *out_len = 0u;
    xh_zero(e, (xh_u32)sizeof(*e));
    e->out = out_jpg; e->cap = out_cap;

    if (quality < 10u) quality = 10u;
    if (quality > 98u) quality = 98u;
    xh_u32 scale = (quality < 50u) ? (5000u / quality) : (200u - 2u * quality);
    for (xh_u32 k = 0u; k < 64u; k++) {
        xh_u32 ql = ((xh_u32)XH_Q_LUMA[XH_ZZ[k]] * scale + 50u) / 100u;
        xh_u32 qc = ((xh_u32)XH_Q_CHROMA[XH_ZZ[k]] * scale + 50u) / 100u;
        e->qluma[k]   = (xh_u8)((ql < 1u) ? 1u : ((ql > 255u) ? 255u : ql));
        e->qchroma[k] = (xh_u8)((qc < 1u) ? 1u : ((qc > 255u) ? 255u : qc));
    }
    xh_huff_enc_build(XH_DC_Y_BITS, XH_DC_Y_VALS, &e->hdc_y);
    xh_huff_enc_build(XH_DC_C_BITS, XH_DC_C_VALS, &e->hdc_c);
    xh_huff_enc_build(XH_AC_Y_BITS, XH_AC_Y_VALS, &e->hac_y);
    xh_huff_enc_build(XH_AC_C_BITS, XH_AC_C_VALS, &e->hac_c);

    static const xh_u8 jfif_hdr[20] = {
        0xFF,0xD8, 0xFF,0xE0, 0x00,0x10, 'J','F','I','F',0x00,
        0x01,0x01, 0x00,0x00,0x01, 0x00,0x01, 0x00,0x00
    };
    for (xh_u32 i = 0u; i < 20u; i++) xh_enc_put_byte(e, jfif_hdr[i]);

    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xDBu); xh_enc_put_be16(e, 67u);
    xh_enc_put_byte(e, 0x00u);
    for (xh_u32 k = 0u; k < 64u; k++) xh_enc_put_byte(e, e->qluma[k]);
    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xDBu); xh_enc_put_be16(e, 67u);
    xh_enc_put_byte(e, 0x01u);
    for (xh_u32 k = 0u; k < 64u; k++) xh_enc_put_byte(e, e->qchroma[k]);

    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xC0u); xh_enc_put_be16(e, 17u);
    xh_enc_put_byte(e, 8u);
    xh_enc_put_be16(e, (xh_u16)h);
    xh_enc_put_be16(e, (xh_u16)w);
    xh_enc_put_byte(e, 3u);
    xh_enc_put_byte(e, 1u); xh_enc_put_byte(e, 0x22u); xh_enc_put_byte(e, 0u);
    xh_enc_put_byte(e, 2u); xh_enc_put_byte(e, 0x11u); xh_enc_put_byte(e, 1u);
    xh_enc_put_byte(e, 3u); xh_enc_put_byte(e, 0x11u); xh_enc_put_byte(e, 1u);

    xh_enc_write_dht(e, 0x00u, XH_DC_Y_BITS, XH_DC_Y_VALS, 12u);
    xh_enc_write_dht(e, 0x10u, XH_AC_Y_BITS, XH_AC_Y_VALS, 162u);
    xh_enc_write_dht(e, 0x01u, XH_DC_C_BITS, XH_DC_C_VALS, 12u);
    xh_enc_write_dht(e, 0x11u, XH_AC_C_BITS, XH_AC_C_VALS, 162u);

    static const xh_u8 sos_hdr[14] = {
        0xFF,0xDA, 0x00,0x0C, 0x03,
        0x01,0x00, 0x02,0x11, 0x03,0x11,
        0x00,0x3F,0x00
    };
    for (xh_u32 i = 0u; i < 14u; i++) xh_enc_put_byte(e, sos_hdr[i]);

    xh_i32 dc_y = 0, dc_cb = 0, dc_cr = 0;
    xh_i32 yb[4][64], cbb[64], crb[64];

    for (xh_u32 my = 0u; my < h; my += 16u) {
        if (yield_cb && yield_cb(yield_ctx)) return XHALF_ERR_PREEMPTED;
        for (xh_u32 mx = 0u; mx < w; mx += 16u) {
            for (xh_u32 i = 0u; i < 64u; i++) { cbb[i] = 0; crb[i] = 0; }
            for (xh_u32 py = 0u; py < 16u; py++) {
                xh_u32 sy = (my + py < h) ? (my + py) : (h - 1u);
                for (xh_u32 px = 0u; px < 16u; px++) {
                    xh_u32 sx = (mx + px < w) ? (mx + px) : (w - 1u);
                    const xh_u8 *p = &rgb[(sy * w + sx) * 3u];
                    xh_i32 R = (xh_i32)p[0], G = (xh_i32)p[1], B = (xh_i32)p[2];
                    xh_i32 Y  = ((306 * R + 601 * G + 117 * B + 512) >> 10) - 128;
                    xh_i32 Cb = ((-173 * R - 339 * G + 512 * B + 512) >> 10);
                    xh_i32 Cr = ((512 * R - 429 * G - 83 * B + 512) >> 10);
                    xh_u32 bi = (py >> 3u) * 2u + (px >> 3u);
                    yb[bi][(py & 7u) * 8u + (px & 7u)] = Y;
                    xh_u32 ci = (py >> 1u) * 8u + (px >> 1u);
                    cbb[ci] += Cb;
                    crb[ci] += Cr;
                }
            }
            for (xh_u32 i = 0u; i < 64u; i++) {
                cbb[i] = (cbb[i] >= 0) ? ((cbb[i] + 2) >> 2) : -(((-cbb[i]) + 2) >> 2);
                crb[i] = (crb[i] >= 0) ? ((crb[i] + 2) >> 2) : -(((-crb[i]) + 2) >> 2);
            }
            for (xh_u32 b = 0u; b < 4u; b++) xh_enc_block(e, yb[b], e->qluma, &e->hdc_y, &e->hac_y, &dc_y);
            xh_enc_block(e, cbb, e->qchroma, &e->hdc_c, &e->hac_c, &dc_cb);
            xh_enc_block(e, crb, e->qchroma, &e->hdc_c, &e->hac_c, &dc_cr);
            if (e->overflow) return XHALF_ERR_OUT_CAP;
        }
    }

    xh_enc_flush_bits(e);
    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xD9u);
    if (e->overflow) return XHALF_ERR_OUT_CAP;
    *out_len = e->pos;
    return XHALF_OK;
}

/* Complete lazy anonymous mmap scratch workspace (~12.9 MiB transiently during stitch;
 * 0 B held when Off, L38, OR idle waiting between Frame 1 and Frame 2!) */
struct xhalf_scratch {
    xh_jpg_dec_t dec;
    xh_jpg_enc_t enc;
    xh_u8        src_buf[XHALF_MAX_SRC_JPG_BYTES];
    xh_u8        rgb_canvas[XHALF_CANVAS_W * XHALF_CANVAS_H * 3u];
    xh_u8        out_jpg[XHALF_MAX_OUT_JPG_BYTES];
    char         manifest_prev[XHALF_MANIFEST_CAP];
    char         manifest_next[XHALF_MANIFEST_CAP];
};
#define XHALF_SCRATCH_MMAP_BYTES (((sizeof(struct xhalf_scratch)) + 4095ULL) & ~4095ULL)

/* High-level pure-C 2-JPEG -> Side-by-Side Diptych JPEG stitcher (reusable by block & tests!) */
static inline xhalf_err_t xhalf_compose_diptych_mem(
    const xh_u8 *jpg_a, xh_u32 len_a, xh_u32 ori_a,
    const xh_u8 *jpg_b, xh_u32 len_b, xh_u32 ori_b,
    xh_u32 theme, xh_u32 quality,
    const xhalf_layout_t *opt_layout,
    xh_u8 *rgb_canvas, xh_u32 rgb_cap,
    xh_u8 *out_jpg, xh_u32 out_cap, xh_u32 *out_len,
    xh_jpg_dec_t *dec, xh_jpg_enc_t *enc,
    xhalf_yield_fn_t yield_cb, void *yield_ctx
) {
    xhalf_layout_t lay;
    if (opt_layout) {
        lay = *opt_layout;
    } else {
        if (!xhalf_make_layout(XHALF_CANVAS_W, XHALF_CANVAS_H, XHALF_BORDER_PX, XHALF_DIVIDER_PX, &lay)) {
            return XHALF_ERR_BAD_ARG;
        }
    }
    if (!rgb_canvas || (xh_u64)lay.canvas_w * (xh_u64)lay.canvas_h * 3ULL > (xh_u64)rgb_cap) {
        return XHALF_ERR_BAD_ARG;
    }

    xhalf_fill_diptych_border(rgb_canvas, &lay, theme);

    xhalf_err_t er = xhalf_jpeg_decode_into_rect(
        jpg_a, len_a, ori_a ? ori_a : xhalf_probe_exif_orientation(jpg_a, len_a),
        rgb_canvas, lay.canvas_w, lay.canvas_h,
        lay.left_x, lay.left_y, lay.half_w, lay.half_h,
        dec, yield_cb, yield_ctx);
    if (er != XHALF_OK) return er;

    er = xhalf_jpeg_decode_into_rect(
        jpg_b, len_b, ori_b ? ori_b : xhalf_probe_exif_orientation(jpg_b, len_b),
        rgb_canvas, lay.canvas_w, lay.canvas_h,
        lay.right_x, lay.right_y, lay.half_w, lay.half_h,
        dec, yield_cb, yield_ctx);
    if (er != XHALF_OK) return er;

    return xhalf_jpeg_encode_rgb(
        rgb_canvas, lay.canvas_w, lay.canvas_h, quality ? quality : XHALF_JPEG_QUALITY,
        out_jpg, out_cap, out_len, enc, yield_cb, yield_ctx);
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE54_XHALF_DIPTYCH_CORE_H */
