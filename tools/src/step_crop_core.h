/*
 * step_crop_core.h — Freestanding Pure-Integer ABI, Streaming Lossless MCU-Aligned
 *                    JPEG Center-Crop Codec, EXIF II/MM Patcher & Leica-Q3/RX1R-III
 *                    Viewfinder Frameline Matte for `step_crop_c2_v1` (Wave 50C).
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Strictly Volatile RAM-Only & Clean-Room Invariants:
 *   - 0 NAND, 0 NVRAM, 0 BKID writes, 0 /tmp/, 0 B AP/CP RX cave, 0 FP/SIMD, 0 libc, 0 heap
 *   - Exclusive Donor Leaf : 0x059F91D0 (didx=0x00B1, grp=176, sid=0x0593, 3 native rows 636..638)
 *   - Native Menu Slot     : MENU > Shooting (Tab 2) > Image Quality/Rec (G00 [24/30])
 *                            Container cid=0x00B0 @ 0x05A9EB08 -> Leaf 0x059F91D0
 *   - Peer Bus Source IDs  : SCRP_NATV_SRC_ID = 64u, SCRP_UX_SRC_ID = 64u (defined locally)
 *   - Safe Zone Invariant  : y in [42..431] on 480p LCD (0 px overlap on Sony bottom bar y >= 432!)
 *   - Lossless Center Crop : 0 IDCT, 0 FDCT, 0 re-quantization — exact 16-px MCU-aligned
 *                            Huffman coefficient copy (`7008x4672` -> `4992x3328` @ 1.4x,
 *                            `3504x2336` @ 2.0x) with EXIF II/MM `0x0100/0x0101/0xA002/0xA003/0xA405`
 *                            rewrite and stale Sony MPF APP2 stripping.
 */
#ifndef WAVE50_STEP_CROP_CORE_H
#define WAVE50_STEP_CROP_CORE_H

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

typedef uint8_t  sc_u8;
typedef int8_t   sc_i8;
typedef uint16_t sc_u16;
typedef int16_t  sc_i16;
typedef uint32_t sc_u32;
typedef int32_t  sc_i32;
#ifndef HOST_TEST
typedef unsigned long      sc_u64;
typedef long               sc_i64;
#else
typedef uint64_t           sc_u64;
typedef int64_t            sc_i64;
#endif

/* Module Identity & Exclusive Peer Bus Source ID (0 edits to shared bus headers!) */
#define SCRP_MAGIC                0x50524353u /* 'SCRP' */
#define SCRP_VERSION              1u
#define SCRP_NROWS                3u
#define SCRP_NATV_SRC_ID          64u
#define SCRP_UX_SRC_ID            64u

/* Donor & Peer Discovery Constants */
#define SCRP_LEAF_VA              0x059F91D0ULL
#define SCRP_CONT_VA              0x05A9EB08ULL
#define SCRP_XPAN_LEAF_VA         0x05A31D60ULL
#define SCRP_XPAN_MAGIC           0x4E415058u /* 'XPAN' */
#define SCRP_XPAN_MODE_OFF        0x003Cu     /* xpan_stills struct data.mode */
#define SCRP_XPAN_CROP_RATIO_OFF  0x0F14u     /* xpan_stills struct data.crop_ratio */
#define SCRP_STFX_LEAF_VA         0x05A657A8ULL
#define SCRP_STFX_MAGIC           0x58465453u /* 'STFX' */
#define SCRP_GALLERY_MAGIC        0x474C5259u /* 'GLRY': Wave 52D native Playback Gallery hook ABI */
#define SCRP_SCN_PREFIX_LEN       0xA4u       /* Sony BIONZ XR 164-byte screen_nail header */

/* Verified Ver. 2.01 LiveView screen IDs (LCD + EVF; strictly excludes Menu/Fn/Playback/Dialogs) */
#define SCRP_LCD_SID_MASK         0x00805A2Du
#define SCRP_EVF_SID_MASK         0x01002412u
#define SCRP_LIBOBJ_BMP_MAGIC     0x00ABCDEFu

/* Safe Zone Constants (480p LCD exact bounds, proportionally scaled on EVF) */
#define SCRP_SAFE_Y_MIN           42u  /* 0 px on Sony top status bar y < 42 */
#define SCRP_SAFE_Y_MAX           431u /* 0 px on Sony bottom exposure bar y >= 432! */

/* Zero-Conflict Read-Only Physical C2/Delete Live Gesture Constants (Stills LiveView ONLY)
 *   - 600 ms continuous hold -> cycles 1.4x <-> 2.0x
 *   - Quick double-tap (<=350 ms taps, <=400 ms gap) -> toggles GFX100RF Surround View OVF scrim ON/OFF
 *   - Strictly suppressed in Playback (sm==4), Menu, REC, xpan_stills active, or NATV modal card! */
#define SCRP_PHY_KEY_DELETE          0x000001F8u /* Physical C2 / Delete button on a7C II */
#define SCRP_PHY_KEY_CUSTOM2         0x000070E7u /* Logical Custom 2 alias */
#define SCRP_KEY_HOLD_MS             600u
#define SCRP_KEY_DTAP_MAX_HOLD_MS    350u
#define SCRP_KEY_DTAP_GAP_MS         400u
#define SCRP_KEY_COOLDOWN_MS         350u
#define SCRP_TOAST_MS                2500u       /* Crisp 2.5 s UXMB toast on switch/save */

/* Key FSM action codes returned by scrp_key_cycle_step() */
#define SCRP_KEY_ACT_NONE            0u
#define SCRP_KEY_ACT_CYCLE_MODE      1u /* 600 ms hold -> cycle 1.4x <-> 2.0x */
#define SCRP_KEY_ACT_TOGGLE_SURROUND 2u /* quick double-tap -> toggle Surround View OVF scrim */

/* Fujifilm GFX100RF Surround View ~50% translucent dark outer scrim pixels */
#define SCRP_SURROUND_RGBA4444       0x0007u      /* alpha=0x7/15 (~47%) dark scrim */
#define SCRP_SURROUND_ABGR8888       0x78000000u  /* alpha=0x78/255 (~47%) dark scrim */

/* Linux AArch64 openat O_DIRECTORY constant (NEVER x86_64 0x10000 = O_DIRECT!) */
#define SCRP_AARCH64_O_DIRECTORY  0x4000u

/* Strict Fsys / POSIX limits & streaming scratch sizing (~640 KB anonymous mmap!) */
#define SCRP_MAX_OPEN_FDS         3u
#define SCRP_STABLE_POLLS_REQ     2u       /* >= 2 consecutive unchanged polls (>= 250 ms) */
#define SCRP_FSYS_FIND_CTX_BYTES  0xC30u   /* Ver. 2.01 Fsys_FindFirst memsets 0xC28 B! */
#define SCRP_IO_BUF_BYTES         262144u  /* 256 KB streaming input & output buffers */
#define SCRP_META_BUF_BYTES       65544u   /* >= 65537 B (max 16-bit APP1/EXIF segment + 4 B hdr) */
#define SCRP_MAX_JPG_W            16384u
#define SCRP_MAX_JPG_H            16384u
#define SCRP_MIN_JPG_W            64u
#define SCRP_MIN_JPG_H            64u

/* 3 Native Radio Modes on donor 0x059F91D0 (aliases 636, 637, 638) */
typedef enum {
    SCRP_MODE_OFF   = 0, /* Row 0 (636): "Off (1.0x Full)" — 0 threads, 0 hooks, mmap_live == 0 */
    SCRP_MODE_14X   = 1, /* Row 1 (637): "1.4x Crop (16.8MP)" — 7008x4672 -> 4992x3328 */
    SCRP_MODE_20X   = 2, /* Row 2 (638): "2.0x Crop (8.3MP)"  — 7008x4672 -> 3504x2336 */
    SCRP_MODE_COUNT = 3
} scrp_mode_t;

/* Worker lifecycle states */
#define SCRP_WORKER_STOPPED       0u
#define SCRP_WORKER_STARTING      1u
#define SCRP_WORKER_RUNNING       2u

/* Error / result codes */
typedef enum {
    SCRP_OK              = 0,
    SCRP_ERR_BAD_ARG     = 1,
    SCRP_ERR_NO_SOI      = 2,
    SCRP_ERR_UNSUP_SOF   = 3,
    SCRP_ERR_BAD_DQT     = 4,
    SCRP_ERR_BAD_DHT     = 5,
    SCRP_ERR_TRUNCATED   = 6,
    SCRP_ERR_DECODE_SCAN = 7,
    SCRP_ERR_DIM_SMALL   = 8,
    SCRP_ERR_DIM_LARGE   = 9,
    SCRP_ERR_IO          = 10,
    SCRP_ERR_PREEMPTED   = 11,
    SCRP_ERR_MMAP        = 12,
    SCRP_ERR_OUT_CAP     = 13
} scrp_err_t;

/* 64-byte Level 37 PIC block header at offset 0x00 (step_crop_avail pinned @ +0x40!) */
struct scrp_hdr {
    sc_u32 magic;       /* +0x00: SCRP_MAGIC ('SCRP') */
    sc_u32 version;     /* +0x04: 1 */
    sc_u64 base;        /* +0x08: appFw.so load base (filled by L37 loader) */
    sc_u64 data;        /* +0x10: 8 KB anonymous RW control page (filled by L37 loader) */
    sc_u32 e_avail;     /* +0x18: 0x40 (pinned .text.1avail) */
    sc_u32 e_get;       /* +0x1c */
    sc_u32 e_set;       /* +0x20 */
    sc_u32 e_commit;    /* +0x24 */
    sc_u32 e_cond;      /* +0x28 */
    sc_u32 e_putback;   /* +0x2c: clean L38 teardown (drain worker, unmap, wipe, CAS-restore ops) */
    sc_u32 e_worker;    /* +0x30: step_crop_worker_main */
    sc_u32 e_hook;      /* +0x34: step_crop_render_offbitmap (standardized 6-arg peer ABI) */
    sc_u32 e_is_dirty;  /* +0x38: step_crop_hook_is_dirty (dynamic RW libObj ops[+0x20]) */
    sc_u32 e_preswap;   /* +0x3c: step_crop_hook_preswap  (dynamic RW libObj ops[+0xC8]) */
};

_Static_assert(sizeof(struct scrp_hdr) == 0x40u, "scrp_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct scrp_hdr, e_avail)    == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct scrp_hdr, e_putback)  == 0x2cu, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct scrp_hdr, e_worker)   == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct scrp_hdr, e_hook)     == 0x34u, "hdr.e_hook");
_Static_assert(__builtin_offsetof(struct scrp_hdr, e_is_dirty) == 0x38u, "hdr.e_is_dirty");
_Static_assert(__builtin_offsetof(struct scrp_hdr, e_preswap)  == 0x3cu, "hdr.e_preswap");

/* SD flush stability barrier (ensures Sony finishes flushing .JPG before reading!) */
typedef struct {
    sc_u32 stem_hash;
    sc_u32 stable_polls;
    sc_u64 last_jpg_sz;
} scrp_size_barrier_t;

/* Non-intrusive C2/Delete gesture FSM: 600 ms hold (1.4x <-> 2.0x) + quick double-tap (Surround View) */
typedef struct {
    sc_u32 held;
    sc_u32 fired;
    sc_u32 tap_armed;
    sc_u32 in_tap2;
    sc_u64 press_ms;
    sc_u64 tap1_rel_ms;
    sc_u64 last_fire_ms;
} scrp_key_cycle_fsm_t;

/* 8 KB anonymous RW volatile control page (H.data)
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics! */
struct scrp_data {
    /* +0x00..+0x17: Standard L36/37/38 summary words (dw[0..5]) */
    sc_u32 staged, gets, commits, last, label, label_id;

    /* +0x18..+0x4f: Core runtime control & safety telemetry (dw[6..19]) */
    sc_u32 err;               /* +0x18 (dw[6]) */
    sc_u32 shutdown;          /* +0x1c (dw[7]): set to 1 by L38 putback */
    sc_u32 worker_state;      /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    sc_u32 mode;              /* +0x24 (dw[9]): 0=Off, 1=1.4x, 2=2.0x */
    sc_u32 open_fds;          /* +0x28 (dw[10]): current simultaneous open handles (ALWAYS <= 3!) */
    sc_u32 peak_open_fds;     /* +0x2c (dw[11]): lifetime peak simultaneous handles (ALWAYS <= 3!) */
    sc_u32 mmap_live;         /* +0x30 (dw[12]): active anonymous mmap scratch count (0 on idle/Off/L38!) */
    sc_u32 cropped_cnt;       /* +0x34 (dw[13]): completed lossless center-cropped JPEGs */
    sc_u32 focal_mm;          /* +0x38 (dw[14]): live physical lens focal length mm (0=manual/detached) */
    sc_u32 equiv_focal_mm;    /* +0x3c (dw[15]): effective 35mm-eq focal length mm */
    sc_u32 ops_hooked;        /* +0x40 (dw[16]): 1 while dynamically chained into libObj ops */
    sc_u32 clear_ticks;       /* +0x44 (dw[17]): countdown for 2-FB clean OffBitmap wipe */
    sc_u32 frames_blitted;    /* +0x48 (dw[18]): live viewfinder framelines drawn */
    sc_u32 playback_yields;   /* +0x4c (dw[19]): instant 0 ms Playback/Menu preemptions */

    /* +0x50..+0x5f: Wave 52D Native Playback Gallery Peer Hook ABI (called by stills_fx_c2_v1!) */
    sc_u32 gallery_magic;     /* +0x50: SCRP_GALLERY_MAGIC ('GLRY') when fn_gallery_crop is ready */
    sc_u32 gallery_crops;     /* +0x54: count of native in-camera Gallery shots cropped in-place */
    sc_u64 fn_gallery_crop;   /* +0x58: PIC fn ptr to step_crop_gallery_op(...) */

    /* +0x60+: Extended volatile telemetry, dynamic libObj chain & Fsys resolver */
    sc_u32 was_drawn;
    sc_u32 last_drawn_mode;
    sc_u32 last_drawn_focal;
    sc_u32 xpan_yields;
    sc_u32 fd_cap_blocks;
    sc_u32 wakeup_calls;
    sc_u32 is_dirty_calls;
    sc_u32 preswap_calls;
    sc_u32 partial_upgrades;
    sc_u32 worker_spawns;
    sc_u32 worker_exits;
    sc_u32 out_seq;
    sc_u32 seq_scanned;
    sc_u32 last_shot_hash;
    sc_u32 baseline_seeded;
    sc_u32 last_out_wh;       /* (out_w << 16) | out_h */
    sc_u32 last_out_bytes;
    sc_u32 last_sm;
    sc_u32 last_sid;
    sc_u32 offbmp_wh_seen;
    sc_u32 offbmp_fmt_seen;
    sc_u32 fsys_resolved;
    sc_u32 fsys_avail;
    sc_u32 active_is_fsys;
    sc_u32 fsys_drive_ch;
    sc_u32 natv_present;
    sc_u32 key_cycles;        /* telemetry: live physical C2-hold 1.4x <-> 2.0x cycles */
    sc_u32 surround_off;      /* 0 = GFX100RF Surround View OVF scrim ON (default), 1 = OFF (frameline only) */
    sc_u32 last_drawn_surround;
    sc_u32 surround_toggles;  /* telemetry: live C2 double-tap Surround View ON/OFF toggles */
    sc_u32 sd_poll_div;       /* throttles SD Fsys scan to every 3rd 50 ms tick (~150 ms) */
    scrp_key_cycle_fsm_t key_fsm;

    sc_u64 libobj_base;
    sc_u64 ops_ptr;
    sc_u64 prev_is_dirty;
    sc_u64 prev_preswap;
    sc_u64 scratch_ptr;

    sc_u64 fn_fsys_get_mount_drives;
    sc_u64 fn_fsys_get_drive_letter;
    sc_u64 fn_fsys_find_first;
    sc_u64 fn_fsys_find_next;
    sc_u64 fn_fsys_open;
    sc_u64 fn_fsys_close;
    sc_u64 fn_fsys_read;
    sc_u64 fn_fsys_write;
    sc_u64 fn_fsys_seek;
    sc_u64 fn_fsys_flush;
    sc_u64 fn_fsys_flush_vol;
    sc_u64 fn_fsys_mkdir;
    sc_u64 fn_fsys_rename;
    sc_u64 fn_fsys_remove;

    scrp_size_barrier_t barrier;
    sc_u64 rec[2u * 8u]; /* mktext record slots for container + leaf + 3 rows = 5 (room for 8) */

    union {
        sc_u8 dirent_buf[2048u];
        sc_u8 fsys_find_ctx[SCRP_FSYS_FIND_CTX_BYTES]; /* 0xC30 >= 0xC28 B for Fsys_FindFirst! */
    } scan_buf;

    char last_stem[32u];
    char cam_dir_name[16u];
    char out_dir[96u];
    char jpg_path[160u];
    char tmp_path[160u];
    char dst_path[160u];
};

_Static_assert(__builtin_offsetof(struct scrp_data, shutdown)      == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct scrp_data, worker_state)  == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct scrp_data, mode)          == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct scrp_data, open_fds)      == 0x28u, "dw[10] open_fds");
_Static_assert(__builtin_offsetof(struct scrp_data, peak_open_fds) == 0x2cu, "dw[11] peak_open_fds");
_Static_assert(__builtin_offsetof(struct scrp_data, mmap_live)     == 0x30u, "dw[12] mmap_live");
_Static_assert(__builtin_offsetof(struct scrp_data, cropped_cnt)   == 0x34u, "dw[13] cropped_cnt");
_Static_assert(__builtin_offsetof(struct scrp_data, ops_hooked)      == 0x40u, "dw[16] ops_hooked");
_Static_assert(__builtin_offsetof(struct scrp_data, gallery_magic)   == 0x50u, "gallery_magic ABI");
_Static_assert(__builtin_offsetof(struct scrp_data, gallery_crops)   == 0x54u, "gallery_crops ABI");
_Static_assert(__builtin_offsetof(struct scrp_data, fn_gallery_crop) == 0x58u, "fn_gallery_crop ABI");
_Static_assert(sizeof(struct scrp_data) <= 8192u, "scrp_data must fit in 8 KB control page");

/* =========================================================================
 * 1. Pure Freestanding Byte, String, Focal-Length & Geometry Helpers
 * ========================================================================= */

static inline sc_u16 sc_rd16_be(const sc_u8 *p) { return (sc_u16)(((sc_u16)p[0] << 8u) | (sc_u16)p[1]); }
static inline sc_u32 sc_rd32_be(const sc_u8 *p) {
    return ((sc_u32)p[0] << 24u) | ((sc_u32)p[1] << 16u) | ((sc_u32)p[2] << 8u) | (sc_u32)p[3];
}
static inline sc_u16 sc_rd16_le(const sc_u8 *p) { return (sc_u16)((sc_u16)p[0] | ((sc_u16)p[1] << 8u)); }
static inline sc_u32 sc_rd32_le(const sc_u8 *p) {
    return (sc_u32)p[0] | ((sc_u32)p[1] << 8u) | ((sc_u32)p[2] << 16u) | ((sc_u32)p[3] << 24u);
}

static inline void sc_zero(void *dst, sc_u32 n) {
    sc_u8 *p = (sc_u8 *)dst;
    for (sc_u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline void sc_copy(void *dst, const void *src, sc_u32 n) {
    sc_u8 *d = (sc_u8 *)dst;
    const sc_u8 *s = (const sc_u8 *)src;
    for (sc_u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline char sc_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static inline int sc_streq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (sc_upper(*a) != sc_upper(*b)) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static inline int sc_strcmp_lex(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = sc_upper(*a), cb = sc_upper(*b);
        if (ca != cb) return (ca < cb) ? -1 : 1;
        a++; b++;
    }
    if (*a == *b) return 0;
    return (*a == '\0') ? -1 : 1;
}

static inline int sc_endswith_ci(const char *s, const char *suf) {
    sc_u32 ls = 0u, lt = 0u;
    if (!s || !suf) return 0;
    while (s[ls]) ls++;
    while (suf[lt]) lt++;
    if (ls < lt) return 0;
    for (sc_u32 i = 0u; i < lt; i++) {
        if (sc_upper(s[ls - lt + i]) != sc_upper(suf[i])) return 0;
    }
    return 1;
}

static inline sc_u32 sc_append_ch(char *dst, sc_u32 pos, sc_u32 cap, char ch) {
    if (!dst || cap == 0u) return 0u;
    if (pos + 1u < cap) { dst[pos++] = ch; dst[pos] = '\0'; }
    return pos;
}

static inline sc_u32 sc_append_str(char *dst, sc_u32 pos, sc_u32 cap, const char *s) {
    if (!dst || cap == 0u) return 0u;
    if (s) {
        while (*s && pos + 1u < cap) dst[pos++] = *s++;
    }
    if (pos < cap) dst[pos] = '\0';
    return pos;
}

static inline sc_u32 sc_append_u32(char *dst, sc_u32 pos, sc_u32 cap, sc_u32 v) {
    char tmp[12];
    sc_u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v > 0u && n < 12u);
    while (n > 0u) pos = sc_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline sc_u32 sc_append_u32_pad4(char *dst, sc_u32 pos, sc_u32 cap, sc_u32 v) {
    if (v < 1000u) pos = sc_append_ch(dst, pos, cap, '0');
    if (v < 100u)  pos = sc_append_ch(dst, pos, cap, '0');
    if (v < 10u)   pos = sc_append_ch(dst, pos, cap, '0');
    return sc_append_u32(dst, pos, cap, v);
}

static inline void sc_copy_cstr(char *dst, sc_u32 cap, const char *src) {
    if (!dst || cap == 0u) return;
    dst[0] = '\0';
    (void)sc_append_str(dst, 0u, cap, src);
}

static inline sc_u32 sc_str_hash(const char *s) {
    sc_u32 h = 2166136261u;
    if (s) {
        while (*s) { h ^= (sc_u8)*s++; h *= 16777619u; }
    }
    return h ? h : 1u;
}

static inline const char *scrp_path_basename(const char *path) {
    if (!path) return "";
    const char *base = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

/* Normalize Sony Ver. 2.01 zoom_focal_length_current (0x07EAF728, 0.1 mm units) -> whole mm (4..2000, or 0) */
static inline sc_u32 scrp_normalize_focal_x10(sc_u32 raw_focal_x10) {
    if (raw_focal_x10 >= 40u && raw_focal_x10 <= 20000u) {
        return (raw_focal_x10 + 5u) / 10u;
    }
    return 0u;
}

/* Compute exact equivalent 35mm focal length for EXIF 0xA405 & HUD pill:
 *   - 1.4x: round(fl * 1.414) = (fl * 1414 + 500) / 1000
 *   - 2.0x: fl * 2 */
static inline sc_u32 scrp_calc_equiv_focal_mm(sc_u32 base_focal_mm, sc_u32 mode) {
    if (base_focal_mm == 0u) return 0u;
    sc_u32 eq = base_focal_mm;
    if (mode == (sc_u32)SCRP_MODE_14X) {
        eq = (base_focal_mm * 1414u + 500u) / 1000u;
    } else if (mode == (sc_u32)SCRP_MODE_20X) {
        eq = base_focal_mm * 2u;
    }
    if (eq > 65535u) eq = 65535u;
    return eq;
}

/* Compute exact 16-px MCU-aligned center-crop dimensions & MCU origin for any Baseline JPEG!
 *   - 7008x4672 @ 1.4x -> 4992x3328 (exact 3:2, 16.6 MP, centered at x=1008, y=672!)
 *   - 7008x4672 @ 2.0x -> 3504x2336 (exact 3:2,  8.2 MP, centered at x=1744, y=1168!) */
static inline int scrp_calc_crop_dims(sc_u32 src_w, sc_u32 src_h, sc_u32 mode,
                                      sc_u32 mcu_w, sc_u32 mcu_h,
                                      sc_u32 *out_w, sc_u32 *out_h,
                                      sc_u32 *out_mcu_x0, sc_u32 *out_mcu_y0) {
    if (src_w < SCRP_MIN_JPG_W || src_h < SCRP_MIN_JPG_H ||
        src_w > SCRP_MAX_JPG_W || src_h > SCRP_MAX_JPG_H) return 0;
    if ((mcu_w != 8u && mcu_w != 16u) || (mcu_h != 8u && mcu_h != 16u)) return 0;
    if (mode != (sc_u32)SCRP_MODE_14X && mode != (sc_u32)SCRP_MODE_20X) return 0;

    sc_u32 cw, ch;
    if (mode == (sc_u32)SCRP_MODE_14X) {
        cw = ((src_w * 10u) / 14u) & ~15u;
        ch = ((src_h * 10u) / 14u) & ~15u;
    } else {
        cw = (src_w >> 1u) & ~15u;
        ch = (src_h >> 1u) & ~15u;
    }
    if (cw < 16u || ch < 16u || cw >= src_w || ch >= src_h) return 0;

    sc_u32 mx0 = ((src_w - cw) >> 1u) / mcu_w;
    sc_u32 my0 = ((src_h - ch) >> 1u) / mcu_h;
    sc_u32 src_mcus_x = (src_w + mcu_w - 1u) / mcu_w;
    sc_u32 src_mcus_y = (src_h + mcu_h - 1u) / mcu_h;
    sc_u32 out_mcus_x = cw / mcu_w;
    sc_u32 out_mcus_y = ch / mcu_h;
    if (mx0 + out_mcus_x > src_mcus_x || my0 + out_mcus_y > src_mcus_y) return 0;

    if (out_w)      *out_w      = cw;
    if (out_h)      *out_h      = ch;
    if (out_mcu_x0) *out_mcu_x0 = mx0;
    if (out_mcu_y0) *out_mcu_y0 = my0;
    return 1;
}

/* Format concise Leica Q3 / RX1R III in-frame top-right optical tag: "49MM" / "70MM" / "1.4X" / "2.0X" */
static inline sc_u32 scrp_format_frame_tag(char dst[12], sc_u32 mode, sc_u32 focal_mm) {
    dst[0] = '\0';
    if (mode != (sc_u32)SCRP_MODE_14X && mode != (sc_u32)SCRP_MODE_20X) return 0u;
    sc_u32 p = 0u;
    if (focal_mm >= 4u && focal_mm <= 2000u) {
        sc_u32 eq = scrp_calc_equiv_focal_mm(focal_mm, mode);
        p = sc_append_u32(dst, p, 12u, eq);
        p = sc_append_str(dst, p, 12u, "MM");
    } else {
        p = sc_append_str(dst, p, 12u, (mode == (sc_u32)SCRP_MODE_14X) ? "1.4X" : "2.0X");
    }
    return p;
}

/* Toggle between armed crop steps (1.4x <-> 2.0x) */
static inline sc_u32 scrp_cycle_next_mode(sc_u32 mode) {
    return (mode == (sc_u32)SCRP_MODE_14X) ? (sc_u32)SCRP_MODE_20X : (sc_u32)SCRP_MODE_14X;
}

static inline void scrp_key_cycle_reset(scrp_key_cycle_fsm_t *f) {
    if (!f) return;
    f->held        = 0u;
    f->fired       = 0u;
    f->tap_armed   = 0u;
    f->in_tap2     = 0u;
    f->press_ms    = 0ULL;
    f->tap1_rel_ms = 0ULL;
}

/* Read-only InfraInput binary-search key probe (0 writes, 0 exclusive grab) */
static inline int scrp_infra_key_held_ro(sc_u64 cfg_tbl, sc_u32 n_keys, sc_u64 cache_tbl, sc_u32 key_code) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0;
    sc_i32 lo = 0, hi = (sc_i32)n_keys - 1;
    while (lo <= hi) {
        sc_i32 mid = lo + ((hi - lo) >> 1);
        sc_u32 kc = *(const volatile sc_u32 *)(cfg_tbl + (sc_u64)(sc_u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            sc_u32 st = *(const volatile sc_u32 *)(cache_tbl + (sc_u64)(sc_u32)mid * 0x2CULL + 0x08ULL);
            return (((st + 0x80000004u) > 3u) && st == 1u) ? 1 : 0;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

/* Step C2/Delete live gesture FSM (Stills LiveView ONLY):
 *   - Returns SCRP_KEY_ACT_CYCLE_MODE (1) on >= 600 ms continuous hold (one-shot per hold)
 *   - Returns SCRP_KEY_ACT_TOGGLE_SURROUND (2) on quick double-tap (<=350 ms press, <=400 ms gap)
 *   - Strictly resets whenever eligible == 0 (Playback, Menu, REC, xpan_stills, NATV modal card) */
static inline sc_u32 scrp_key_cycle_step(scrp_key_cycle_fsm_t *f, sc_u32 eligible,
                                         sc_u32 key_down, sc_u64 now_ms) {
    if (!f) return SCRP_KEY_ACT_NONE;
    if (!eligible) {
        scrp_key_cycle_reset(f);
        return SCRP_KEY_ACT_NONE;
    }
    if (key_down) {
        if (!f->held) {
            f->held     = 1u;
            f->fired    = 0u;
            f->press_ms = now_ms;
            if (f->tap_armed && now_ms >= f->tap1_rel_ms &&
                (now_ms - f->tap1_rel_ms) <= (sc_u64)SCRP_KEY_DTAP_GAP_MS) {
                f->in_tap2 = 1u;
            } else {
                f->in_tap2 = 0u;
            }
            f->tap_armed = 0u;
            return SCRP_KEY_ACT_NONE;
        }
        if (f->fired) return SCRP_KEY_ACT_NONE;
        if (now_ms >= f->press_ms + (sc_u64)SCRP_KEY_HOLD_MS &&
            (f->last_fire_ms == 0ULL || now_ms >= f->last_fire_ms + (sc_u64)SCRP_KEY_COOLDOWN_MS)) {
            f->fired        = 1u;
            f->in_tap2      = 0u;
            f->tap_armed    = 0u;
            f->last_fire_ms = now_ms;
            return SCRP_KEY_ACT_CYCLE_MODE;
        }
        return SCRP_KEY_ACT_NONE;
    }
    /* key_down == 0 */
    if (f->held) {
        sc_u64 hold_dur  = (now_ms >= f->press_ms) ? (now_ms - f->press_ms) : 0ULL;
        sc_u32 was_fired = f->fired;
        sc_u32 was_tap2  = f->in_tap2;
        f->held    = 0u;
        f->fired   = 0u;
        f->in_tap2 = 0u;
        if (!was_fired && hold_dur <= (sc_u64)SCRP_KEY_DTAP_MAX_HOLD_MS) {
            if (was_tap2) {
                f->tap_armed = 0u;
                if (f->last_fire_ms == 0ULL || now_ms >= f->last_fire_ms + (sc_u64)SCRP_KEY_COOLDOWN_MS) {
                    f->last_fire_ms = now_ms;
                    return SCRP_KEY_ACT_TOGGLE_SURROUND;
                }
            } else {
                f->tap_armed   = 1u;
                f->tap1_rel_ms = now_ms;
            }
        } else {
            f->tap_armed = 0u;
        }
        return SCRP_KEY_ACT_NONE;
    }
    if (f->tap_armed && now_ms > f->tap1_rel_ms + (sc_u64)SCRP_KEY_DTAP_GAP_MS) {
        f->tap_armed = 0u;
    }
    return SCRP_KEY_ACT_NONE;
}

/* Format NATV corner pill text (<= 19 chars): e.g. "1.4X * 49MM" / "2.0X * 70MM" / "1.4X CROP" */
static inline sc_u32 scrp_format_pill_text(char dst[20], sc_u32 mode, sc_u32 focal_mm) {
    dst[0] = '\0';
    if (mode != (sc_u32)SCRP_MODE_14X && mode != (sc_u32)SCRP_MODE_20X) return 0u;
    sc_u32 p = 0u;
    p = sc_append_str(dst, p, 20u, (mode == (sc_u32)SCRP_MODE_14X) ? "1.4X" : "2.0X");
    if (focal_mm >= 4u && focal_mm <= 2000u) {
        sc_u32 eq = scrp_calc_equiv_focal_mm(focal_mm, mode);
        p = sc_append_str(dst, p, 20u, " * ");
        p = sc_append_u32(dst, p, 20u, eq);
        p = sc_append_str(dst, p, 20u, "MM");
    } else {
        p = sc_append_str(dst, p, 20u, " CROP");
    }
    return p;
}

/* Format UXMB mode-switch toast (<= 47 chars): e.g. "STEP CROP 1.4X * 16.8MP (49MM EQ)" */
static inline sc_u32 scrp_format_mode_toast(char dst[48], sc_u32 mode, sc_u32 focal_mm) {
    dst[0] = '\0';
    sc_u32 p = 0u;
    if (mode == (sc_u32)SCRP_MODE_OFF) {
        return sc_append_str(dst, 0u, 48u, "STEP CROP * OFF (1.0X FULL)");
    }
    if (mode == (sc_u32)SCRP_MODE_14X) {
        p = sc_append_str(dst, p, 48u, "STEP CROP 1.4X * 16.8MP");
    } else {
        p = sc_append_str(dst, p, 48u, "STEP CROP 2.0X * 8.3MP");
    }
    if (focal_mm >= 4u && focal_mm <= 2000u) {
        sc_u32 eq = scrp_calc_equiv_focal_mm(focal_mm, mode);
        p = sc_append_str(dst, p, 48u, " (");
        p = sc_append_u32(dst, p, 48u, eq);
        p = sc_append_str(dst, p, 48u, "MM EQ)");
    }
    return p;
}

/* Format UXMB GFX100RF Surround View toast (<= 47 chars, UTF-8 middot '\xC2\xB7') */
static inline sc_u32 scrp_format_surround_toast(char dst[48], sc_u32 surround_on) {
    dst[0] = '\0';
    return sc_append_str(dst, 0u, 48u,
                         surround_on ? "STEP CROP \xC2\xB7 SURROUND VIEW ON"
                                     : "STEP CROP \xC2\xB7 SURROUND VIEW OFF");
}

/* Format UXMB save toast (<= 47 chars): e.g. "1.4X SAVED * 104CROP/CROP_0001" */
static inline sc_u32 scrp_format_save_toast(char dst[48], sc_u32 seq, sc_u32 mode) {
    dst[0] = '\0';
    sc_u32 p = 0u;
    p = sc_append_str(dst, p, 48u, (mode == (sc_u32)SCRP_MODE_14X) ? "1.4X SAVED * 104CROP/CROP_" : "2.0X SAVED * 104CROP/CROP_");
    p = sc_append_u32_pad4(dst, p, 48u, seq);
    return p;
}

/* Classify valid DCF camera DCIM subfolder (100MSDCF, 101MSDCF, 10050829), excluding ALL mod output dirs! */
static inline int scrp_is_camera_dcim_dir(const char *name) {
    if (!name || name[0] == '.' || name[0] == '\0') return 0;
    sc_u32 len = 0u;
    while (name[len] != '\0' && len < 16u) len++;
    if (len != 8u) return 0;
    if (name[0] < '1' || name[0] > '9' ||
        name[1] < '0' || name[1] > '9' ||
        name[2] < '0' || name[2] > '9') return 0;
    if (sc_streq_ci(name, "104CROP")  ||
        sc_streq_ci(name, "105UHDR")  ||
        sc_streq_ci(name, "104CDNG")  ||
        sc_streq_ci(name, "103RAWN")  ||
        sc_streq_ci(name, "102MOTN")  ||
        sc_streq_ci(name, "101CLEAN") ||
        sc_streq_ci(name, "100LIVE_") ||
        sc_streq_ci(name, "106AUDIO")) return 0;
    char c3 = sc_upper(name[3]), c4 = sc_upper(name[4]), c5 = sc_upper(name[5]), c6 = sc_upper(name[6]);
    if ((c3 == 'C' && c4 == 'R' && c5 == 'O' && c6 == 'P') ||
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

/* Parse reboot-safe sequence number from `CROP_0001.JPG` inside `104CROP` */
static inline int scrp_parse_out_seq(const char *name, sc_u32 *out_seq) {
    if (!name || !out_seq) return 0;
    if (sc_upper(name[0]) != 'C' || sc_upper(name[1]) != 'R' ||
        sc_upper(name[2]) != 'O' || sc_upper(name[3]) != 'P') return 0;
    sc_u32 i = (name[4] == '_') ? 5u : 4u;
    sc_u32 val = 0u, digs = 0u;
    while (name[i] >= '0' && name[i] <= '9' && digs < 9u) {
        val = val * 10u + (sc_u32)(name[i] - '0');
        i++; digs++;
    }
    if (digs == 0u || name[i] != '.') return 0;
    if (sc_upper(name[i + 1u]) != 'J' || sc_upper(name[i + 2u]) != 'P' ||
        sc_upper(name[i + 3u]) != 'G' || name[i + 4u] != '\0') return 0;
    *out_seq = val;
    return 1;
}

/* Format output filename: e.g. seq=1, ext=".JPG" -> "CROP_0001.JPG" */
static inline sc_u32 scrp_format_out_name(char *dst, sc_u32 cap, sc_u32 seq, const char *ext) {
    sc_u32 p = 0u;
    if (!dst || cap == 0u) return 0u;
    dst[0] = '\0';
    p = sc_append_str(dst, p, cap, "CROP_");
    p = sc_append_u32_pad4(dst, p, cap, seq);
    p = sc_append_str(dst, p, cap, ext ? ext : ".JPG");
    return p;
}

/* Update SD flush stability barrier (requires STILL_STAT == 0 + >= 2 unchanged size polls!) */
static inline int scrp_barrier_step(scrp_size_barrier_t *b, sc_u32 still_stat,
                                    sc_u32 stem_hash, sc_u64 jpg_sz) {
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
    return (b->stable_polls >= SCRP_STABLE_POLLS_REQ) ? 1 : 0;
}

/* =========================================================================
 * 2. Pure ScreenManager Z-Order Resolver & LiveView Frameline Geometry
 * ========================================================================= */

static inline sc_u32 scrp_is_liveview_sid(sc_u32 sid) {
    if (sid < 32u && ((((SCRP_LCD_SID_MASK | SCRP_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static inline sc_u32 scrp_liveview_panel_kind(sc_u32 sid) {
    if ((sid < 32u && ((SCRP_LCD_SID_MASK >> sid) & 1u) != 0u) || sid == 225u) return 1u; /* LCD 3:2 */
    if ((sid < 32u && ((SCRP_EVF_SID_MASK >> sid) & 1u) != 0u) || sid == 226u) return 2u; /* EVF 4:3 */
    return 0u;
}

static inline sc_u32 scrp_resolve_scrmgr_top_sid(const volatile sc_u64 *view9,
                                                 const volatile sc_u64 *ctrl3,
                                                 const volatile sc_u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        sc_u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !scrp_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        sc_u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !scrp_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        sc_u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !scrp_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

/* Stills LiveView ONLY (sm == 2), 0 ms Playback/Menu preemption, yields if xpan active! */
static inline sc_u32 scrp_should_render_live(sc_u32 sm, sc_u32 top_sid, sc_u32 mode, sc_u32 xpan_active) {
    if (mode != (sc_u32)SCRP_MODE_14X && mode != (sc_u32)SCRP_MODE_20X) return 0u;
    if (xpan_active != 0u) return 0u;
    if (sm != 2u) return 0u; /* Stills LiveView ONLY; 0 ms Playback & Movie preemption */
    return scrp_is_liveview_sid(top_sid);
}

/* Safe-Zone bounds: strictly y = 42..431 on 480p LCD (0 px on y >= 432 bottom bar!),
 * proportionally scaled on EVF (e.g. 1024x768 -> y = 68..689). */
static inline void scrp_compute_safe_zone(sc_u32 bmp_h, sc_u32 *out_y0, sc_u32 *out_y1) {
    sc_u32 y0, y1;
    if (bmp_h == 480u) {
        y0 = SCRP_SAFE_Y_MIN;
        y1 = SCRP_SAFE_Y_MAX;
    } else if (bmp_h > 48u) {
        y0 = (bmp_h * SCRP_SAFE_Y_MIN + 479u) / 480u;
        y1 = (bmp_h * SCRP_SAFE_Y_MAX) / 480u;
        if (y1 >= bmp_h) y1 = bmp_h - 1u;
        if (y0 >= y1) { y0 = 0u; y1 = bmp_h - 1u; }
    } else {
        y0 = 0u;
        y1 = (bmp_h > 0u) ? (bmp_h - 1u) : 0u;
    }
    *out_y0 = y0;
    *out_y1 = y1;
}

typedef struct {
    sc_u32 safe_y0, safe_y1; /* Strict outer matte vertical clamp (0 px outside!) */
    sc_u32 rx0, ry0;         /* Inclusive top-left of 1-px white precision crop box */
    sc_u32 rx1, ry1;         /* Inclusive bottom-right of 1-px white precision crop box */
    sc_u32 box_w, box_h;
} scrp_frame_rect_t;

/* Compute Leica-Q3 / RX1R-III precision center crop rectangle strictly inside [safe_y0..safe_y1]!
 *   - 1.4x: 70.7% (707/1000) of active 3:2 image viewport
 *   - 2.0x: 50.0% (500/1000) of active 3:2 image viewport */
static inline int scrp_calc_frameline_rect(sc_u32 bmp_w, sc_u32 bmp_h, sc_u32 panel_kind,
                                           sc_u32 mode, scrp_frame_rect_t *out) {
    if (!out || bmp_w < 160u || bmp_h < 120u) return 0;
    if (mode != (sc_u32)SCRP_MODE_14X && mode != (sc_u32)SCRP_MODE_20X) return 0;

    sc_u32 sy0 = 0u, sy1 = 0u;
    scrp_compute_safe_zone(bmp_h, &sy0, &sy1);

    /* Active 3:2 Stills viewport height in OffBitmap rows */
    sc_u32 img_h = (panel_kind == 2u) ? ((bmp_h * 8u + 4u) / 9u) : bmp_h;
    sc_u32 pct_milli = (mode == (sc_u32)SCRP_MODE_14X) ? 707u : 500u;

    sc_u32 bw = (bmp_w * pct_milli + 500u) / 1000u;
    sc_u32 bh = (img_h * pct_milli + 500u) / 1000u;
    bw &= ~1u;
    bh &= ~1u;
    if (bw < 32u) bw = 32u;
    if (bh < 24u) bh = 24u;

    sc_u32 safe_h = (sy1 >= sy0) ? (sy1 - sy0 + 1u) : 0u;
    if (safe_h < 24u) return 0;
    if (bh > safe_h - 4u) bh = (safe_h - 4u) & ~1u;

    sc_u32 rx0 = (bmp_w - bw) >> 1u;
    sc_u32 ry0 = (bmp_h - bh) >> 1u;
    if (ry0 < sy0 + 1u) ry0 = sy0 + 1u;
    sc_u32 rx1 = rx0 + bw - 1u;
    sc_u32 ry1 = ry0 + bh - 1u;
    if (ry1 > sy1 - 1u) {
        ry1 = sy1 - 1u;
        if (ry1 >= bh - 1u) ry0 = ry1 - (bh - 1u);
        if (ry0 < sy0 + 1u) ry0 = sy0 + 1u;
    }
    if (rx1 >= bmp_w) rx1 = bmp_w - 1u;

    out->safe_y0 = sy0;
    out->safe_y1 = sy1;
    out->rx0     = rx0;
    out->ry0     = ry0;
    out->rx1     = rx1;
    out->ry1     = ry1;
    out->box_w   = rx1 - rx0 + 1u;
    out->box_h   = ry1 - ry0 + 1u;
    return 1;
}

/* =========================================================================
 * 3. Porter-Duff UNDER Compositing & Leica-Q3/RX1R-III Frameline Renderer
 * ========================================================================= */

static inline sc_u16 scrp_under_rgba4444(sc_u16 dst_hud, sc_u16 src_matte) {
    sc_u32 sa = (sc_u32)(src_matte & 0xFu);
    if (sa == 0u) return dst_hud;
    sc_u32 da = (sc_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_matte;
    if (da == 15u) return dst_hud;

    sc_u32 inv = 15u - da;
    sc_u32 wd = da * 15u, ws = sa * inv, oa = wd + ws;
    if (oa == 0u) return 0u;
    sc_u32 h = oa >> 1u;
    sc_u32 r = (((dst_hud >> 12u) & 0xFu) * wd + ((src_matte >> 12u) & 0xFu) * ws + h) / oa;
    sc_u32 g = (((dst_hud >>  8u) & 0xFu) * wd + ((src_matte >>  8u) & 0xFu) * ws + h) / oa;
    sc_u32 b = (((dst_hud >>  4u) & 0xFu) * wd + ((src_matte >>  4u) & 0xFu) * ws + h) / oa;
    sc_u32 a = (oa + 7u) / 15u;
    if (r > 15u) r = 15u;
    if (g > 15u) g = 15u;
    if (b > 15u) b = 15u;
    if (a > 15u) a = 15u;
    return (sc_u16)((r << 12u) | (g << 8u) | (b << 4u) | a);
}

static inline sc_u32 scrp_under_abgr8888(sc_u32 dst_hud, sc_u16 src_matte) {
    sc_u32 sa4 = (sc_u32)(src_matte & 0xFu);
    if (sa4 == 0u) return dst_hud;
    sc_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;

    sc_u32 sr = ((sc_u32)((src_matte >> 12u) & 0xFu)) * 17u;
    sc_u32 sg = ((sc_u32)((src_matte >>  8u) & 0xFu)) * 17u;
    sc_u32 sb = ((sc_u32)((src_matte >>  4u) & 0xFu)) * 17u;
    sc_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;

    sc_u32 inv = 255u - da;
    sc_u32 wd = da * 255u, ws = sa * inv, oa = wd + ws;
    if (oa == 0u) return 0u;
    sc_u32 h = oa >> 1u;
    sc_u32 r = ((dst_hud & 0xFFu) * wd + sr * ws + h) / oa;
    sc_u32 g = (((dst_hud >> 8u) & 0xFFu) * wd + sg * ws + h) / oa;
    sc_u32 b = (((dst_hud >> 16u) & 0xFFu) * wd + sb * ws + h) / oa;
    sc_u32 a = (oa + 127u) / 255u;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    if (a > 255u) a = 255u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static inline void scrp_plot_px_under(void *dst_virt, sc_u32 bmp_w, sc_u32 bmp_h,
                                      sc_u32 rowpx, sc_u32 fmt,
                                      sc_u32 x, sc_u32 y,
                                      sc_u32 safe_y0, sc_u32 safe_y1, sc_u16 c16) {
    if (x >= bmp_w || y >= bmp_h || y < safe_y0 || y > safe_y1) return;
    if (fmt == 1u) {
        sc_u16 *p = (sc_u16 *)dst_virt + y * rowpx + x;
        *p = scrp_under_rgba4444(*p, c16);
    } else if (fmt == 2u) {
        sc_u32 *p = (sc_u32 *)dst_virt + y * rowpx + x;
        *p = scrp_under_abgr8888(*p, c16);
    }
}

/* Compact 5x7 glyph bitmap (for standalone fallback pill if NATV bus is absent) */
static inline void scrp_glyph_5x7(char ch, sc_u8 rows[7]) {
    for (sc_u32 i = 0u; i < 7u; i++) rows[i] = 0u;
    ch = sc_upper(ch);
    static const char k_ch[] = "0123456789CMOPRX.*";
    static const sc_u8 k_bm[18][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
        {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
        {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, /* 3 */
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
        {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 9 */
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
        {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
        {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
        {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, /* . */
        {0x00,0x00,0x04,0x0E,0x04,0x00,0x00}, /* * */
    };
    for (sc_u32 i = 0u; i < 18u; i++) {
        if (k_ch[i] == ch) {
            for (sc_u32 r = 0u; r < 7u; r++) rows[r] = k_bm[i][r];
            return;
        }
    }
}

/* Draw Fujifilm GFX100RF "Surround View" OVF Mask + Leica-Q3/RX1R-III crop frameline:
 *   - Strictly clamped to [fr.safe_y0..fr.safe_y1] ([42..431] LCD, [68..689] EVF) so Sony top/bottom HUD is untouched!
 *   - When surround_view != 0: paints ~50% translucent dark outer scrim (0x0007 RGBA4444 / 0x78000000 ABGR8888)
 *     outside [fr.rx0..fr.rx1] x [fr.ry0..fr.ry1] UNDER any HUD pixel (idempotent on re-draw), while keeping the
 *     interior crop rectangle 100% transparent!
 *   - When surround_view == 0: draws crisp 1 px white/gold frameline box + dark halo only (0 outer scrim). */
static inline sc_u32 scrp_draw_frameline_offbitmap_ex(void *dst_virt, sc_u32 bmp_w, sc_u32 bmp_h,
                                                      sc_u32 rowpx, sc_u32 fmt,
                                                      sc_u32 panel_kind, sc_u32 mode,
                                                      sc_u32 focal_mm, int draw_corner_tag,
                                                      int surround_view) {
    if (!dst_virt || (fmt != 1u && fmt != 2u) || rowpx < bmp_w) return 0u;
    scrp_frame_rect_t fr;
    if (!scrp_calc_frameline_rect(bmp_w, bmp_h, panel_kind, mode, &fr)) return 0u;

    const sc_u16 c_matte = SCRP_SURROUND_RGBA4444; /* ~50% translucent dark outer scrim */
    const sc_u32 m32     = SCRP_SURROUND_ABGR8888; /* ~50% translucent dark outer scrim (ABGR8888) */
    const sc_u16 c_frame = 0xFFFEu;                /* Crisp 1 px bright white precision crop box */
    const sc_u16 c_gold  = 0xFA2Fu;                /* Gold corner L-brackets (#F5A623) */
    const sc_u16 c_edge  = 0x111Du;                /* Subtle 1 px dark outer contrast halo */

    if (surround_view != 0) {
        for (sc_u32 y = fr.safe_y0; y <= fr.safe_y1; y++) {
            int in_y = (y >= fr.ry0 && y <= fr.ry1);
            if (fmt == 1u) {
                sc_u16 *row = (sc_u16 *)dst_virt + y * rowpx;
                if (!in_y) {
                    for (sc_u32 x = 0u; x < bmp_w; x++) {
                        sc_u16 px = row[x];
                        row[x] = (px == 0u || px == c_matte) ? c_matte : scrp_under_rgba4444(px, c_matte);
                    }
                } else {
                    for (sc_u32 x = 0u; x < fr.rx0; x++) {
                        sc_u16 px = row[x];
                        row[x] = (px == 0u || px == c_matte) ? c_matte : scrp_under_rgba4444(px, c_matte);
                    }
                    for (sc_u32 x = fr.rx1 + 1u; x < bmp_w; x++) {
                        sc_u16 px = row[x];
                        row[x] = (px == 0u || px == c_matte) ? c_matte : scrp_under_rgba4444(px, c_matte);
                    }
                }
            } else {
                sc_u32 *row = (sc_u32 *)dst_virt + y * rowpx;
                if (!in_y) {
                    for (sc_u32 x = 0u; x < bmp_w; x++) {
                        sc_u32 px = row[x];
                        row[x] = (px == 0u || px == m32) ? m32 : scrp_under_abgr8888(px, c_matte);
                    }
                } else {
                    for (sc_u32 x = 0u; x < fr.rx0; x++) {
                        sc_u32 px = row[x];
                        row[x] = (px == 0u || px == m32) ? m32 : scrp_under_abgr8888(px, c_matte);
                    }
                    for (sc_u32 x = fr.rx1 + 1u; x < bmp_w; x++) {
                        sc_u32 px = row[x];
                        row[x] = (px == 0u || px == m32) ? m32 : scrp_under_abgr8888(px, c_matte);
                    }
                }
            }
        }
    }

    sc_u32 tick = (bmp_w >= 960u) ? 18u : 12u;
    if (tick * 3u > fr.box_w) tick = fr.box_w / 3u;
    if (tick * 3u > fr.box_h) tick = fr.box_h / 3u;

    for (sc_u32 x = fr.rx0; x <= fr.rx1; x++) {
        int is_corner = (x < fr.rx0 + tick || x + tick > fr.rx1);
        sc_u16 col = is_corner ? c_gold : c_frame;
        scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, fr.ry0, fr.safe_y0, fr.safe_y1, col);
        scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, fr.ry1, fr.safe_y0, fr.safe_y1, col);
        if (fr.ry0 > fr.safe_y0) {
            scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, fr.ry0 - 1u, fr.safe_y0, fr.safe_y1, c_edge);
        }
        if (fr.ry1 < fr.safe_y1) {
            scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, fr.ry1 + 1u, fr.safe_y0, fr.safe_y1, c_edge);
        }
    }
    for (sc_u32 y = fr.ry0; y <= fr.ry1; y++) {
        int is_corner = (y < fr.ry0 + tick || y + tick > fr.ry1);
        sc_u16 col = is_corner ? c_gold : c_frame;
        scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, fr.rx0, y, fr.safe_y0, fr.safe_y1, col);
        scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, fr.rx1, y, fr.safe_y0, fr.safe_y1, col);
        if (fr.rx0 > 0u) {
            scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, fr.rx0 - 1u, y, fr.safe_y0, fr.safe_y1, c_edge);
        }
        if (fr.rx1 + 1u < bmp_w) {
            scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, fr.rx1 + 1u, y, fr.safe_y0, fr.safe_y1, c_edge);
        }
    }

    /* Leica Q3 / RX1R III minimal optical tag (`49MM` / `70MM` / `1.4X` / `2.0X`)
     * nestled neatly INSIDE the top-right corner of the crop rectangle itself (0 bulky pills!). */
    if (draw_corner_tag) {
        char tag[12];
        sc_u32 nch = scrp_format_frame_tag(tag, mode, focal_mm);
        if (nch > 0u) {
            sc_u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;
            sc_u32 tw = (nch * 6u - 1u) * sc;
            sc_u32 th = 7u * sc;
            sc_u32 pad = 5u * sc;
            if (fr.box_w > tw + pad * 2u + 4u && fr.box_h > th + pad * 2u + 4u) {
                sc_u32 tx = fr.rx1 - tw - pad;
                sc_u32 ty = fr.ry0 + pad;
                if (tx > fr.rx0 + 2u && ty > fr.ry0 && ty + th + sc < fr.ry1) {
                    for (sc_u32 pass = 0u; pass < 2u; pass++) {
                        sc_u32 off = (pass == 0u) ? 0u : sc;
                        sc_u16 col = (pass == 0u) ? c_frame : c_edge;
                        sc_u32 gx = tx;
                        for (sc_u32 i = 0u; i < nch; i++) {
                            sc_u8 g[7];
                            scrp_glyph_5x7(tag[i], g);
                            for (sc_u32 r = 0u; r < 7u; r++) {
                                for (sc_u32 c = 0u; c < 5u; c++) {
                                    if ((g[r] >> (4u - c)) & 1u) {
                                        for (sc_u32 sy = 0u; sy < sc; sy++) {
                                            for (sc_u32 sx = 0u; sx < sc; sx++) {
                                                scrp_plot_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                                                   gx + c * sc + sx + off, ty + r * sc + sy + off,
                                                                   fr.safe_y0, fr.safe_y1, col);
                                            }
                                        }
                                    }
                                }
                            }
                            gx += 6u * sc;
                        }
                    }
                }
            }
        }
    }
    return 1u;
}

/* Backward-compatible wrapper (default-friendly GFX100RF Surround View ON) */
static inline sc_u32 scrp_draw_frameline_offbitmap(void *dst_virt, sc_u32 bmp_w, sc_u32 bmp_h,
                                                   sc_u32 rowpx, sc_u32 fmt,
                                                   sc_u32 panel_kind, sc_u32 mode,
                                                   sc_u32 focal_mm, int draw_corner_tag) {
    return scrp_draw_frameline_offbitmap_ex(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                            panel_kind, mode, focal_mm, draw_corner_tag, 1);
}

/* =========================================================================
 * 4. EXIF APP1 TIFF II/MM In-Place Patcher (0x0100, 0x0101, 0xA002, 0xA003, 0xA405)
 * ========================================================================= */

static inline sc_u32 scrp_exif_rd(const sc_u8 *p, int le, sc_u32 n) {
    sc_u32 v = 0u;
    for (sc_u32 i = 0u; i < n; i++) {
        v |= (sc_u32)p[le ? i : (n - 1u - i)] << (8u * i);
    }
    return v;
}

static inline void scrp_exif_wr(sc_u8 *p, int le, sc_u32 n, sc_u32 v) {
    for (sc_u32 i = 0u; i < n; i++) {
        p[le ? i : (n - 1u - i)] = (sc_u8)((v >> (8u * i)) & 0xFFu);
    }
}

typedef struct {
    sc_u32 patched_0100;
    sc_u32 patched_0101;
    sc_u32 patched_a002;
    sc_u32 patched_a003;
    sc_u32 patched_a405;
    sc_u32 new_fl35;
} scrp_exif_patch_stats_t;

/* Patch a single APP1 EXIF segment (`FF E1 <len_be16> "Exif\0\0" <TIFF II/MM> ...`) in place!
 * Updates ONLY IFD0 (0x0100, 0x0101) and ExifIFD (0xA002, 0xA003, 0xA405) — never IFD1 thumbnail!
 * Handles both Little-Endian ('II' 0x49492A00) and Big-Endian ('MM' 0x4D4D002A), SHORT (3) & LONG (4). */
static inline int scrp_patch_exif_app1_segment(sc_u8 *seg, sc_u32 seg_total_len,
                                               sc_u32 out_w, sc_u32 out_h,
                                               sc_u32 mode, sc_u32 fallback_fl_mm,
                                               scrp_exif_patch_stats_t *stats) {
    if (stats) sc_zero(stats, (sc_u32)sizeof(*stats));
    if (!seg || seg_total_len < 18u) return 0;
    if (seg[0] != 0xFFu || seg[1] != 0xE1u) return 0;
    if (sc_rd32_be(seg + 4u) != 0x45786966u || sc_rd16_be(seg + 8u) != 0u) return 0; /* "Exif\0\0" */

    sc_u8 *tiff = seg + 10u;
    sc_u32 tlen = seg_total_len - 10u;
    if (tlen < 8u) return 0;

    sc_u32 hdr = sc_rd32_be(tiff);
    int le = (hdr == 0x49492A00u) ? 1 : (hdr == 0x4D4D002Au) ? 0 : -1;
    if (le < 0) return 0;

    sc_u32 ifd_offs[2] = { scrp_exif_rd(tiff + 4u, le, 4u), 0u };
    int any_patched = 0;

    for (sc_u32 pass = 0u; pass < 2u; pass++) {
        sc_u32 off = ifd_offs[pass];
        if ((pass == 1u && off == 0u) || off + 2u > tlen) continue;
        sc_u32 cnt = scrp_exif_rd(tiff + off, le, 2u);
        if (cnt > 512u) cnt = 512u;

        for (sc_u32 i = 0u, eo = off + 2u; i < cnt && eo + 12u <= tlen; i++, eo += 12u) {
            sc_u32 tag   = scrp_exif_rd(tiff + eo + 0u, le, 2u);
            sc_u32 typ   = scrp_exif_rd(tiff + eo + 2u, le, 2u);
            sc_u32 count = scrp_exif_rd(tiff + eo + 4u, le, 4u);
            if (count != 1u) continue;

            if (pass == 0u && tag == 0x8769u && typ == 4u) {
                ifd_offs[1] = scrp_exif_rd(tiff + eo + 8u, le, 4u);
                continue;
            }
            if (typ != 3u && typ != 4u) continue;
            sc_u32 vsz = (typ == 3u) ? 2u : 4u;

            if (pass == 0u && tag == 0x0100u) {
                scrp_exif_wr(tiff + eo + 8u, le, vsz, out_w);
                if (stats) stats->patched_0100 = 1u;
                any_patched = 1;
            } else if (pass == 0u && tag == 0x0101u) {
                scrp_exif_wr(tiff + eo + 8u, le, vsz, out_h);
                if (stats) stats->patched_0101 = 1u;
                any_patched = 1;
            } else if (pass == 1u && tag == 0xA002u) {
                scrp_exif_wr(tiff + eo + 8u, le, vsz, out_w);
                if (stats) stats->patched_a002 = 1u;
                any_patched = 1;
            } else if (pass == 1u && tag == 0xA003u) {
                scrp_exif_wr(tiff + eo + 8u, le, vsz, out_h);
                if (stats) stats->patched_a003 = 1u;
                any_patched = 1;
            } else if (pass == 1u && tag == 0xA405u) {
                sc_u32 old_fl = scrp_exif_rd(tiff + eo + 8u, le, vsz);
                sc_u32 base_fl = (old_fl > 0u && old_fl <= 2000u) ? old_fl : fallback_fl_mm;
                if (base_fl > 0u) {
                    sc_u32 new_fl = scrp_calc_equiv_focal_mm(base_fl, mode);
                    scrp_exif_wr(tiff + eo + 8u, le, vsz, new_fl);
                    if (stats) { stats->patched_a405 = 1u; stats->new_fl35 = new_fl; }
                    any_patched = 1;
                }
            }
        }
    }
    return any_patched;
}

/* =========================================================================
 * 5. Streaming Lossless MCU-Aligned Baseline JPEG Center Cropper (~640 KB RAM!)
 * ========================================================================= */

typedef sc_i64 (*scrp_read_cb_t)(void *ctx, sc_u8 *dst, sc_u32 cap);
typedef sc_i64 (*scrp_write_cb_t)(void *ctx, const sc_u8 *src, sc_u32 len);
typedef int    (*scrp_yield_cb_t)(void *ctx);

struct scrp_huff_dec {
    sc_u8  present;
    sc_u8  bits[17];
    sc_u8  huffval[256];
    sc_i32 maxcode[18];
    sc_i32 valoffset[18];
    sc_u16 look_sym[1024]; /* low 8: sym, high 8: code bitlen (0 if > 10 bits) */
};

struct scrp_huff_enc {
    sc_u16 code[256];
    sc_u8  size[256];
};

struct scrp_comp {
    sc_u8 id;
    sc_u8 h_samp;
    sc_u8 v_samp;
    sc_u8 qt_id;
    sc_u8 dc_tbl;
    sc_u8 ac_tbl;
};

/* Transient streaming scratch (~640 KB anonymous mmap — unmapped -> mmap_live == 0 when idle!) */
struct scrp_scratch {
    sc_u8  in_buf[SCRP_IO_BUF_BYTES];    /* 262,144 B */
    sc_u32 in_pos;
    sc_u32 in_len;
    sc_u8  in_eof;
    sc_u8  in_io_err;
    sc_u8  pad_in[2];

    sc_u8  out_buf[SCRP_IO_BUF_BYTES];   /* 262,144 B */
    sc_u32 out_pos;
    sc_u64 out_total;
    sc_u8  out_io_err;
    sc_u8  pad_out[3];

    sc_u8  meta_buf[SCRP_META_BUF_BYTES]; /* 65,536 B */

    sc_u16 width, height;
    sc_u16 out_w, out_h;
    sc_u8  ncomp, h_max, v_max, pad_hdr;
    sc_u16 mcu_w, mcu_h;
    sc_u32 mcus_x, mcus_y;
    sc_u32 crop_mx0, crop_my0;
    sc_u32 out_mcus_x, out_mcus_y;
    sc_u16 restart_interval;
    sc_u16 pad_ri;

    struct scrp_comp     comp[3];
    sc_u8                qt_valid[4];
    sc_u8                qt_raw_zz[4][64]; /* Exact raw zigzag DQT bytes preserved 1:1! */
    struct scrp_huff_dec dc_dec[4];
    struct scrp_huff_dec ac_dec[4];
    struct scrp_huff_enc dc_enc[4];
    struct scrp_huff_enc ac_enc[4];
    sc_u8                out_dc_id[3];
    sc_u8                out_ac_id[3];

    sc_u64 dec_bbuf;
    sc_u32 dec_bcnt;
    sc_u8  dec_hit_marker;
    sc_u8  dec_next_rst;
    sc_u16 pad_dec;
    sc_u32 dec_mcu_since_rst;
    sc_i32 dec_dc_pred[3];

    sc_u64 enc_bbuf;
    sc_u32 enc_bcnt;
    sc_i32 enc_dc_pred[3];

    scrp_read_cb_t          read_cb;
    scrp_write_cb_t         write_cb;
    scrp_yield_cb_t         yield_cb;
    void                   *cb_ctx;
    scrp_exif_patch_stats_t exif_stats;
};

#define SCRP_SCRATCH_MMAP_BYTES (((sizeof(struct scrp_scratch)) + 4095ULL) & ~4095ULL)
_Static_assert(sizeof(struct scrp_scratch) < 768u * 1024u, "scrp_scratch must stay compact (< 768 KB)");

/* ISO/IEC 10918-1 Annex K.3 Complete Baseline Huffman Tables (fallback if input DHT omits symbols) */
static const sc_u8 SCRP_STD_DC_LUMA_BITS[17]   = { 0, 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 };
static const sc_u8 SCRP_STD_DC_CHROMA_BITS[17] = { 0, 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 };
static const sc_u8 SCRP_STD_DC_VALS[12]        = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const sc_u8 SCRP_STD_AC_LUMA_BITS[17]   = { 0, 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d };
static const sc_u8 SCRP_STD_AC_LUMA_VAL[162]   = {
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
static const sc_u8 SCRP_STD_AC_CHROMA_BITS[17] = { 0, 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 };
static const sc_u8 SCRP_STD_AC_CHROMA_VAL[162] = {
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

static inline int scrp_in_refill(struct scrp_scratch *s) {
    if (s->in_eof || s->in_io_err) return 0;
    sc_i64 r = s->read_cb(s->cb_ctx, s->in_buf, SCRP_IO_BUF_BYTES);
    if (r < 0) { s->in_io_err = 1u; return 0; }
    if (r == 0) { s->in_eof = 1u; return 0; }
    s->in_pos = 0u;
    s->in_len = (sc_u32)r;
    return 1;
}

static inline int scrp_in_byte(struct scrp_scratch *s, sc_u8 *out) {
    if (s->in_pos >= s->in_len) {
        if (!scrp_in_refill(s)) return 0;
    }
    *out = s->in_buf[s->in_pos++];
    return 1;
}

static inline int scrp_in_exact(struct scrp_scratch *s, sc_u8 *dst, sc_u32 n) {
    sc_u32 got = 0u;
    while (got < n) {
        if (s->in_pos >= s->in_len) {
            if (!scrp_in_refill(s)) return 0;
        }
        sc_u32 avail = s->in_len - s->in_pos;
        sc_u32 take  = n - got;
        if (take > avail) take = avail;
        if (dst) sc_copy(dst + got, s->in_buf + s->in_pos, take);
        s->in_pos += take;
        got += take;
    }
    return 1;
}

static inline int scrp_out_flush_buf(struct scrp_scratch *s) {
    if (s->out_io_err) return 0;
    if (s->out_pos == 0u) return 1;
    sc_i64 w = s->write_cb(s->cb_ctx, s->out_buf, s->out_pos);
    if (w != (sc_i64)s->out_pos) { s->out_io_err = 1u; return 0; }
    s->out_total += (sc_u64)s->out_pos;
    s->out_pos = 0u;
    return 1;
}

static inline void scrp_out_byte(struct scrp_scratch *s, sc_u8 b) {
    if (s->out_io_err) return;
    if (s->out_pos >= SCRP_IO_BUF_BYTES) {
        if (!scrp_out_flush_buf(s)) return;
    }
    s->out_buf[s->out_pos++] = b;
}

static inline void scrp_out_be16(struct scrp_scratch *s, sc_u16 v) {
    scrp_out_byte(s, (sc_u8)(v >> 8u));
    scrp_out_byte(s, (sc_u8)(v & 0xFFu));
}

static inline void scrp_out_bytes(struct scrp_scratch *s, const sc_u8 *src, sc_u32 n) {
    sc_u32 sent = 0u;
    while (sent < n && !s->out_io_err) {
        sc_u32 room = SCRP_IO_BUF_BYTES - s->out_pos;
        if (room == 0u) {
            if (!scrp_out_flush_buf(s)) return;
            room = SCRP_IO_BUF_BYTES;
        }
        sc_u32 take = n - sent;
        if (take > room) take = room;
        sc_copy(s->out_buf + s->out_pos, src + sent, take);
        s->out_pos += take;
        sent += take;
    }
}

static inline scrp_err_t scrp_build_huff_dec(struct scrp_huff_dec *hd) {
    sc_u16 hcode[256];
    sc_u8  hsize[256];
    sc_u32 k = 0u;
    for (sc_u32 l = 1u; l <= 16u; l++) {
        sc_u32 cnt = hd->bits[l];
        if (k + cnt > 256u) return SCRP_ERR_BAD_DHT;
        for (sc_u32 i = 0u; i < cnt; i++) hsize[k++] = (sc_u8)l;
    }
    sc_u32 total = k;
    sc_u32 code = 0u, si = 1u;
    k = 0u;
    while (k < total) {
        while (k < total && hsize[k] == si) {
            if (code >= (1u << si)) return SCRP_ERR_BAD_DHT;
            hcode[k++] = (sc_u16)code++;
        }
        code <<= 1u;
        si++;
        if (si > 17u) break;
    }
    sc_u32 p = 0u;
    for (sc_u32 l = 1u; l <= 16u; l++) {
        if (hd->bits[l]) {
            hd->valoffset[l] = (sc_i32)p - (sc_i32)hcode[p];
            p += hd->bits[l];
            hd->maxcode[l] = (sc_i32)hcode[p - 1u];
        } else {
            hd->maxcode[l]   = -1;
            hd->valoffset[l] = 0;
        }
    }
    hd->maxcode[17] = 0x7FFFFFFF;
    sc_zero(hd->look_sym, (sc_u32)sizeof(hd->look_sym));
    p = 0u;
    for (sc_u32 l = 1u; l <= 10u; l++) {
        for (sc_u32 i = 0u; i < hd->bits[l]; i++, p++) {
            sc_u32 sh    = 10u - l;
            sc_u32 base  = (sc_u32)hcode[p] << sh;
            sc_u32 span  = 1u << sh;
            sc_u16 entry = (sc_u16)((l << 8u) | (sc_u32)hd->huffval[p]);
            for (sc_u32 j = 0u; j < span; j++) hd->look_sym[base + j] = entry;
        }
    }
    hd->present = 1u;
    return SCRP_OK;
}

static inline void scrp_build_huff_enc(struct scrp_huff_enc *he,
                                       const sc_u8 bits[17], const sc_u8 *vals) {
    sc_zero(he, (sc_u32)sizeof(*he));
    sc_u32 code = 0u, p = 0u;
    for (sc_u32 l = 1u; l <= 16u; l++) {
        for (sc_u32 i = 0u; i < bits[l]; i++, p++) {
            sc_u8 sym = vals[p];
            he->code[sym] = (sc_u16)code++;
            he->size[sym] = (sc_u8)l;
        }
        code <<= 1u;
    }
}

static inline sc_u32 scrp_dht_complete_nvals(const struct scrp_huff_dec *hd, int is_ac) {
    if (!hd || !hd->present) return 0u;
    sc_u32 total = 0u;
    for (sc_u32 l = 1u; l <= 16u; l++) total += hd->bits[l];
    if (total == 0u || total > 256u) return 0u;
    if (!is_ac) {
        sc_u32 mask = 0u;
        for (sc_u32 i = 0u; i < total; i++) {
            sc_u8 sym = hd->huffval[i];
            if (sym < 12u) mask |= (1u << sym);
        }
        return (mask == 0x0FFFu) ? total : 0u;
    }
    sc_u8 seen[256];
    sc_zero(seen, 256u);
    for (sc_u32 i = 0u; i < total; i++) seen[hd->huffval[i]] = 1u;
    if (!seen[0x00u] || !seen[0xF0u]) return 0u;
    for (sc_u32 r = 0u; r < 16u; r++) {
        for (sc_u32 sz = 1u; sz <= 10u; sz++) {
            if (!seen[(r << 4u) | sz]) return 0u;
        }
    }
    return total;
}

static inline void scrp_emit_dht(struct scrp_scratch *s, sc_u8 tc_th,
                                 const sc_u8 bits[17], const sc_u8 *vals, sc_u32 nvals) {
    scrp_out_be16(s, 0xFFC4u);
    scrp_out_be16(s, (sc_u16)(2u + 1u + 16u + nvals));
    scrp_out_byte(s, tc_th);
    scrp_out_bytes(s, &bits[1], 16u);
    scrp_out_bytes(s, vals, nvals);
}

static inline void scrp_dec_fill(struct scrp_scratch *s) {
    while (s->dec_bcnt <= 56u && !s->dec_hit_marker) {
        sc_u8 b = 0u;
        if (!scrp_in_byte(s, &b)) { s->dec_hit_marker = 0xD9u; break; }
        if (b == 0xFFu) {
            sc_u8 m = 0xFFu;
            while (m == 0xFFu) {
                if (!scrp_in_byte(s, &m)) { s->dec_hit_marker = 0xD9u; break; }
            }
            if (s->dec_hit_marker) break;
            if (m != 0x00u) { s->dec_hit_marker = m; break; }
        }
        s->dec_bbuf |= ((sc_u64)b) << (56u - s->dec_bcnt);
        s->dec_bcnt += 8u;
    }
}

static inline int scrp_huff_decode(struct scrp_scratch *s, const struct scrp_huff_dec *hd) {
    if (s->dec_bcnt < 16u && !s->dec_hit_marker) scrp_dec_fill(s);
    if (s->dec_bcnt >= 10u) {
        sc_u16 e = hd->look_sym[(sc_u32)(s->dec_bbuf >> 54u)];
        if (e != 0u) {
            sc_u32 bl = (sc_u32)(e >> 8u);
            s->dec_bbuf <<= bl;
            s->dec_bcnt -= bl;
            return (int)(e & 0xFFu);
        }
    }
    sc_i32 code = 0;
    for (sc_u32 l = 1u; l <= 16u; l++) {
        if (s->dec_bcnt == 0u) {
            if (!s->dec_hit_marker) scrp_dec_fill(s);
            if (s->dec_bcnt == 0u) return -1;
        }
        sc_i32 bit = (sc_i32)(s->dec_bbuf >> 63u);
        s->dec_bbuf <<= 1u;
        s->dec_bcnt--;
        code = (code << 1) | bit;
        if (code <= hd->maxcode[l]) {
            sc_i32 idx = code + hd->valoffset[l];
            if (idx < 0 || idx >= 256) return -1;
            return (int)hd->huffval[idx];
        }
    }
    return -1;
}

static inline int scrp_read_signed_bits(struct scrp_scratch *s, sc_u32 nbits, sc_i32 *out_val) {
    if (nbits == 0u) { *out_val = 0; return 1; }
    if (nbits > 15u) return 0;
    if (s->dec_bcnt < nbits && !s->dec_hit_marker) scrp_dec_fill(s);
    if (s->dec_bcnt < nbits) return 0;
    sc_u32 raw = (sc_u32)(s->dec_bbuf >> (64u - nbits));
    s->dec_bbuf <<= nbits;
    s->dec_bcnt -= nbits;
    sc_i32 v = (sc_i32)raw;
    sc_i32 vt = 1 << (nbits - 1u);
    if (v < vt) v += (sc_i32)(~0u << nbits) + 1;
    *out_val = v;
    return 1;
}

static inline void scrp_consume_restart(struct scrp_scratch *s) {
    if (s->dec_hit_marker >= 0xD0u && s->dec_hit_marker <= 0xD7u) {
        s->dec_hit_marker = 0u;
    } else if (!s->dec_hit_marker) {
        sc_u8 b = 0u;
        while (scrp_in_byte(s, &b)) {
            if (b == 0xFFu) {
                sc_u8 m = 0xFFu;
                while (m == 0xFFu && scrp_in_byte(s, &m)) {}
                if (m >= 0xD0u && m <= 0xD7u) break;
                if (m == 0xD9u) { s->dec_hit_marker = 0xD9u; break; }
            }
        }
    }
    s->dec_bbuf = 0ULL;
    s->dec_bcnt = 0u;
    s->dec_dc_pred[0] = s->dec_dc_pred[1] = s->dec_dc_pred[2] = 0;
    s->dec_mcu_since_rst = 0u;
    s->dec_next_rst = (sc_u8)((s->dec_next_rst + 1u) & 7u);
}

static inline int scrp_decode_block_zz(struct scrp_scratch *s, sc_u32 cidx,
                                       int keep, sc_i16 zz[64]) {
    const struct scrp_huff_dec *hd_dc = &s->dc_dec[s->comp[cidx].dc_tbl];
    const struct scrp_huff_dec *hd_ac = &s->ac_dec[s->comp[cidx].ac_tbl];

    int ssss = scrp_huff_decode(s, hd_dc);
    if (ssss < 0 || ssss > 15) return 0;
    sc_i32 diff = 0;
    if (!scrp_read_signed_bits(s, (sc_u32)ssss, &diff)) return 0;
    s->dec_dc_pred[cidx] += diff;

    if (keep) {
        for (sc_u32 k = 0u; k < 64u; k++) zz[k] = 0;
        sc_i32 dc = s->dec_dc_pred[cidx];
        if (dc >  2047) dc =  2047;
        if (dc < -2047) dc = -2047;
        zz[0] = (sc_i16)dc;
    }

    sc_u32 k = 1u;
    while (k < 64u) {
        int rs = scrp_huff_decode(s, hd_ac);
        if (rs < 0) return 0;
        if (rs == 0x00) break;
        sc_u32 run = ((sc_u32)rs >> 4u) & 0xFu;
        sc_u32 sz  = (sc_u32)rs & 0xFu;
        if (sz == 0u) {
            if (run != 15u) break;
            k += 16u;
            continue;
        }
        k += run;
        if (k >= 64u) return 0;
        sc_i32 ac = 0;
        if (!scrp_read_signed_bits(s, sz, &ac)) return 0;
        if (keep) zz[k] = (sc_i16)ac;
        k++;
    }
    return 1;
}

static inline sc_u32 scrp_bit_cat(sc_i32 v) {
    sc_u32 a = (v < 0) ? (sc_u32)(-v) : (sc_u32)v;
    sc_u32 n = 0u;
    while (a > 0u) { n++; a >>= 1u; }
    return n;
}

static inline void scrp_enc_put_bits(struct scrp_scratch *s, sc_u32 bits, sc_u32 nbits) {
    if (nbits == 0u || s->out_io_err) return;
    s->enc_bbuf = (s->enc_bbuf << nbits) | ((sc_u64)bits & ((1ULL << nbits) - 1ULL));
    s->enc_bcnt += nbits;
    while (s->enc_bcnt >= 8u) {
        s->enc_bcnt -= 8u;
        sc_u8 b = (sc_u8)((s->enc_bbuf >> s->enc_bcnt) & 0xFFULL);
        scrp_out_byte(s, b);
        if (b == 0xFFu) scrp_out_byte(s, 0x00u);
    }
}

static inline void scrp_enc_flush_bits(struct scrp_scratch *s) {
    while (s->enc_bcnt >= 8u) {
        s->enc_bcnt -= 8u;
        sc_u8 b = (sc_u8)((s->enc_bbuf >> s->enc_bcnt) & 0xFFULL);
        scrp_out_byte(s, b);
        if (b == 0xFFu) scrp_out_byte(s, 0x00u);
    }
    if (s->enc_bcnt > 0u) {
        sc_u32 pad = 8u - s->enc_bcnt;
        sc_u8 b = (sc_u8)(((s->enc_bbuf << pad) | ((1ULL << pad) - 1ULL)) & 0xFFULL);
        scrp_out_byte(s, b);
        if (b == 0xFFu) scrp_out_byte(s, 0x00u);
    }
    s->enc_bbuf = 0ULL;
    s->enc_bcnt = 0u;
}

static inline void scrp_encode_block_zz(struct scrp_scratch *s, sc_u32 cidx, const sc_i16 zz[64]) {
    const struct scrp_huff_enc *he_dc = &s->dc_enc[s->out_dc_id[cidx]];
    const struct scrp_huff_enc *he_ac = &s->ac_enc[s->out_ac_id[cidx]];

    sc_i32 dc   = (sc_i32)zz[0];
    sc_i32 diff = dc - s->enc_dc_pred[cidx];
    if (diff >  2047) diff =  2047;
    if (diff < -2047) diff = -2047;
    s->enc_dc_pred[cidx] += diff;

    sc_u32 cat = scrp_bit_cat(diff);
    if (cat > 11u) cat = 11u;
    scrp_enc_put_bits(s, he_dc->code[cat], he_dc->size[cat]);
    if (cat > 0u) {
        sc_u32 mag = (diff < 0) ? (sc_u32)(diff + ((1 << cat) - 1)) : (sc_u32)diff;
        scrp_enc_put_bits(s, mag, cat);
    }

    sc_u32 run = 0u;
    for (sc_u32 k = 1u; k < 64u; k++) {
        sc_i32 v = (sc_i32)zz[k];
        if (v == 0) {
            run++;
            continue;
        }
        while (run >= 16u) {
            scrp_enc_put_bits(s, he_ac->code[0xF0u], he_ac->size[0xF0u]);
            run -= 16u;
        }
        if (v >  1023) v =  1023;
        if (v < -1023) v = -1023;
        sc_u32 ac_cat = scrp_bit_cat(v);
        sc_u8 sym = (sc_u8)((run << 4u) | ac_cat);
        scrp_enc_put_bits(s, he_ac->code[sym], he_ac->size[sym]);
        sc_u32 mag = (v < 0) ? (sc_u32)(v + ((1 << ac_cat) - 1)) : (sc_u32)v;
        scrp_enc_put_bits(s, mag, ac_cat);
        run = 0u;
    }
    if (run > 0u) {
        scrp_enc_put_bits(s, he_ac->code[0x00u], he_ac->size[0x00u]);
    }
}

static inline scrp_err_t scrp_crop_jpeg_stream(struct scrp_scratch *s,
                                               scrp_read_cb_t read_cb,
                                               scrp_write_cb_t write_cb,
                                               scrp_yield_cb_t yield_cb,
                                               void *cb_ctx,
                                               sc_u32 mode,
                                               sc_u32 fallback_fl_mm,
                                               sc_u32 *out_w,
                                               sc_u32 *out_h,
                                               sc_u64 *out_bytes) {
    if (!s || !read_cb || !write_cb) return SCRP_ERR_BAD_ARG;
    if (mode != (sc_u32)SCRP_MODE_14X && mode != (sc_u32)SCRP_MODE_20X) return SCRP_ERR_BAD_ARG;

    s->in_pos = 0u; s->in_len = 0u; s->in_eof = 0u; s->in_io_err = 0u;
    s->out_pos = 0u; s->out_total = 0ULL; s->out_io_err = 0u;
    s->width = 0u; s->height = 0u; s->out_w = 0u; s->out_h = 0u;
    s->ncomp = 0u; s->h_max = 0u; s->v_max = 0u; s->mcu_w = 0u; s->mcu_h = 0u;
    s->mcus_x = 0u; s->mcus_y = 0u; s->restart_interval = 0u;
    for (sc_u32 i = 0u; i < 4u; i++) {
        s->qt_valid[i]       = 0u;
        s->dc_dec[i].present = 0u;
        s->ac_dec[i].present = 0u;
    }
    s->dec_bbuf = 0ULL; s->dec_bcnt = 0u; s->dec_hit_marker = 0u;
    s->dec_next_rst = 0u; s->dec_mcu_since_rst = 0u;
    s->dec_dc_pred[0] = s->dec_dc_pred[1] = s->dec_dc_pred[2] = 0;
    s->enc_bbuf = 0ULL; s->enc_bcnt = 0u;
    s->enc_dc_pred[0] = s->enc_dc_pred[1] = s->enc_dc_pred[2] = 0;
    sc_zero(&s->exif_stats, (sc_u32)sizeof(s->exif_stats));
    s->read_cb = read_cb; s->write_cb = write_cb; s->yield_cb = yield_cb; s->cb_ctx = cb_ctx;

    sc_u8 soi[2];
    if (!scrp_in_exact(s, soi, 2u)) return s->in_io_err ? SCRP_ERR_IO : SCRP_ERR_NO_SOI;
    if (soi[0] != 0xFFu || soi[1] != 0xD8u) return SCRP_ERR_NO_SOI;
    scrp_out_be16(s, 0xFFD8u);

    sc_u32 deferred_exif_len = 0u;
    int got_sof = 0;

    for (;;) {
        if (yield_cb && yield_cb(cb_ctx)) return SCRP_ERR_PREEMPTED;
        sc_u8 b = 0u;
        if (!scrp_in_byte(s, &b)) return s->in_io_err ? SCRP_ERR_IO : SCRP_ERR_TRUNCATED;
        if (b != 0xFFu) return SCRP_ERR_NO_SOI;
        sc_u8 marker = 0xFFu;
        while (marker == 0xFFu) {
            if (!scrp_in_byte(s, &marker)) return s->in_io_err ? SCRP_ERR_IO : SCRP_ERR_TRUNCATED;
        }
        if (marker == 0xD8u || marker == 0x01u) continue;
        if (marker == 0xD9u) return SCRP_ERR_TRUNCATED;

        sc_u8 lb[2];
        if (!scrp_in_exact(s, lb, 2u)) return s->in_io_err ? SCRP_ERR_IO : SCRP_ERR_TRUNCATED;
        sc_u32 seg_len = sc_rd16_be(lb);
        if (seg_len < 2u) return SCRP_ERR_TRUNCATED;
        sc_u32 pay_len = seg_len - 2u;

        if ((marker >= 0xE0u && marker <= 0xEFu) || marker == 0xFEu) {
            if (pay_len + 4u <= SCRP_META_BUF_BYTES) {
                if (marker == 0xE1u && !got_sof && deferred_exif_len == 0u) {
                    s->meta_buf[0] = 0xFFu; s->meta_buf[1] = 0xE1u;
                    s->meta_buf[2] = lb[0]; s->meta_buf[3] = lb[1];
                    if (!scrp_in_exact(s, s->meta_buf + 4u, pay_len)) return SCRP_ERR_TRUNCATED;
                    if (pay_len >= 6u && sc_rd32_be(s->meta_buf + 4u) == 0x45786966u &&
                        sc_rd16_be(s->meta_buf + 8u) == 0u) {
                        deferred_exif_len = pay_len + 4u;
                    } else {
                        scrp_out_bytes(s, s->meta_buf, pay_len + 4u);
                    }
                } else {
                    sc_u8 head4[4] = { 0u, 0u, 0u, 0u };
                    sc_u32 head_n = (pay_len >= 4u) ? 4u : pay_len;
                    if (head_n > 0u && !scrp_in_exact(s, head4, head_n)) return SCRP_ERR_TRUNCATED;
                    int is_mpf = (marker == 0xE2u && head_n == 4u &&
                                  head4[0] == 'M' && head4[1] == 'P' && head4[2] == 'F' && head4[3] == 0u);
                    if (is_mpf) {
                        if (pay_len > head_n && !scrp_in_exact(s, (sc_u8 *)0, pay_len - head_n)) return SCRP_ERR_TRUNCATED;
                    } else if (marker == 0xE1u && got_sof &&
                               head_n == 4u && sc_rd32_be(head4) == 0x45786966u) {
                        s->meta_buf[0] = 0xFFu; s->meta_buf[1] = 0xE1u;
                        s->meta_buf[2] = lb[0]; s->meta_buf[3] = lb[1];
                        sc_copy(s->meta_buf + 4u, head4, 4u);
                        if (pay_len > 4u && !scrp_in_exact(s, s->meta_buf + 8u, pay_len - 4u)) return SCRP_ERR_TRUNCATED;
                        (void)scrp_patch_exif_app1_segment(s->meta_buf, pay_len + 4u,
                                                           s->out_w, s->out_h, mode, fallback_fl_mm, &s->exif_stats);
                        scrp_out_bytes(s, s->meta_buf, pay_len + 4u);
                    } else {
                        scrp_out_byte(s, 0xFFu); scrp_out_byte(s, marker);
                        scrp_out_byte(s, lb[0]); scrp_out_byte(s, lb[1]);
                        if (head_n > 0u) scrp_out_bytes(s, head4, head_n);
                        sc_u32 rem = pay_len - head_n;
                        sc_u8 chunk[512];
                        while (rem > 0u) {
                            sc_u32 tk = (rem > sizeof(chunk)) ? (sc_u32)sizeof(chunk) : rem;
                            if (!scrp_in_exact(s, chunk, tk)) return SCRP_ERR_TRUNCATED;
                            scrp_out_bytes(s, chunk, tk);
                            rem -= tk;
                        }
                    }
                }
            } else {
                if (!scrp_in_exact(s, (sc_u8 *)0, pay_len)) return SCRP_ERR_TRUNCATED;
            }
        } else if (marker == 0xDBu) {
            if (pay_len > 520u) return SCRP_ERR_BAD_DQT;
            sc_u8 qbuf[520];
            if (!scrp_in_exact(s, qbuf, pay_len)) return SCRP_ERR_TRUNCATED;
            sc_u32 o = 0u;
            while (o < pay_len) {
                sc_u8 info = qbuf[o++];
                sc_u8 pq = info >> 4u, tq = info & 0x0Fu;
                if (pq != 0u || tq > 3u || o + 64u > pay_len) return SCRP_ERR_BAD_DQT;
                for (sc_u32 z = 0u; z < 64u; z++) {
                    if (qbuf[o + z] == 0u) return SCRP_ERR_BAD_DQT;
                    s->qt_raw_zz[tq][z] = qbuf[o + z];
                }
                s->qt_valid[tq] = 1u;
                o += 64u;
            }
        } else if (marker == 0xC0u) {
            if (pay_len < 6u || pay_len > 32u) return SCRP_ERR_UNSUP_SOF;
            sc_u8 sbuf[32];
            if (!scrp_in_exact(s, sbuf, pay_len)) return SCRP_ERR_TRUNCATED;
            sc_u8 prec = sbuf[0];
            sc_u16 h = sc_rd16_be(sbuf + 1u);
            sc_u16 w = sc_rd16_be(sbuf + 3u);
            sc_u8 nc = sbuf[5];
            if (prec != 8u || (nc != 1u && nc != 3u) || pay_len != 6u + 3u * (sc_u32)nc) return SCRP_ERR_UNSUP_SOF;
            if (w < SCRP_MIN_JPG_W || h < SCRP_MIN_JPG_H) return SCRP_ERR_DIM_SMALL;
            if (w > SCRP_MAX_JPG_W || h > SCRP_MAX_JPG_H) return SCRP_ERR_DIM_LARGE;

            s->width = w; s->height = h; s->ncomp = nc;
            sc_u8 hmax = 1u, vmax = 1u;
            for (sc_u32 c = 0u; c < nc; c++) {
                sc_u8 cid = sbuf[6u + 3u * c];
                sc_u8 hv  = sbuf[7u + 3u * c];
                sc_u8 hs  = hv >> 4u, vs = hv & 0x0Fu;
                sc_u8 tq  = sbuf[8u + 3u * c];
                if (hs < 1u || hs > 2u || vs < 1u || vs > 2u || tq > 3u) return SCRP_ERR_UNSUP_SOF;
                if (c > 0u && (hs != 1u || vs != 1u)) return SCRP_ERR_UNSUP_SOF;
                s->comp[c].id = cid; s->comp[c].h_samp = hs; s->comp[c].v_samp = vs; s->comp[c].qt_id = tq;
                if (hs > hmax) hmax = hs;
                if (vs > vmax) vmax = vs;
            }
            if (nc == 1u) { hmax = 1u; vmax = 1u; }
            s->h_max  = hmax; s->v_max = vmax;
            s->mcu_w  = (sc_u16)(hmax * 8u);
            s->mcu_h  = (sc_u16)(vmax * 8u);
            s->mcus_x = ((sc_u32)w + s->mcu_w - 1u) / s->mcu_w;
            s->mcus_y = ((sc_u32)h + s->mcu_h - 1u) / s->mcu_h;

            sc_u32 cw = 0u, ch = 0u, mx0 = 0u, my0 = 0u;
            if (!scrp_calc_crop_dims(w, h, mode, s->mcu_w, s->mcu_h, &cw, &ch, &mx0, &my0)) {
                return SCRP_ERR_DIM_SMALL;
            }
            s->out_w      = (sc_u16)cw;
            s->out_h      = (sc_u16)ch;
            s->crop_mx0   = mx0;
            s->crop_my0   = my0;
            s->out_mcus_x = cw / s->mcu_w;
            s->out_mcus_y = ch / s->mcu_h;
            got_sof = 1;

            if (deferred_exif_len > 0u) {
                (void)scrp_patch_exif_app1_segment(s->meta_buf, deferred_exif_len,
                                                   cw, ch, mode, fallback_fl_mm, &s->exif_stats);
                scrp_out_bytes(s, s->meta_buf, deferred_exif_len);
                deferred_exif_len = 0u;
            }
        } else if ((marker >= 0xC1u && marker <= 0xCFu) &&
                   marker != 0xC4u && marker != 0xC8u && marker != 0xCCu) {
            return SCRP_ERR_UNSUP_SOF;
        } else if (marker == 0xC4u) {
            if (pay_len > 1536u) return SCRP_ERR_BAD_DHT;
            sc_u8 hbuf[1536];
            if (!scrp_in_exact(s, hbuf, pay_len)) return SCRP_ERR_TRUNCATED;
            sc_u32 o = 0u;
            while (o < pay_len) {
                if (o + 17u > pay_len) return SCRP_ERR_BAD_DHT;
                sc_u8 info = hbuf[o++];
                sc_u8 tc = info >> 4u, th = info & 0x0Fu;
                if (tc > 1u || th > 3u) return SCRP_ERR_BAD_DHT;
                struct scrp_huff_dec *hd = (tc == 0u) ? &s->dc_dec[th] : &s->ac_dec[th];
                sc_zero(hd, (sc_u32)sizeof(*hd));
                sc_u32 sum = 0u;
                for (sc_u32 l = 1u; l <= 16u; l++) { hd->bits[l] = hbuf[o++]; sum += hd->bits[l]; }
                if (sum > 256u || o + sum > pay_len) return SCRP_ERR_BAD_DHT;
                for (sc_u32 i = 0u; i < sum; i++) hd->huffval[i] = hbuf[o + i];
                o += sum;
                scrp_err_t er = scrp_build_huff_dec(hd);
                if (er != SCRP_OK) return er;
            }
        } else if (marker == 0xDDu) {
            if (pay_len != 2u) return SCRP_ERR_TRUNCATED;
            sc_u8 db[2];
            if (!scrp_in_exact(s, db, 2u)) return SCRP_ERR_TRUNCATED;
            s->restart_interval = sc_rd16_be(db);
        } else if (marker == 0xDAu) {
            if (!got_sof || pay_len < 1u + 2u * (sc_u32)s->ncomp + 3u || pay_len > 32u) return SCRP_ERR_UNSUP_SOF;
            sc_u8 sos[32];
            if (!scrp_in_exact(s, sos, pay_len)) return SCRP_ERR_TRUNCATED;
            sc_u8 ns = sos[0];
            if (ns != s->ncomp) return SCRP_ERR_UNSUP_SOF;
            for (sc_u32 j = 0u; j < ns; j++) {
                sc_u8 cid  = sos[1u + 2u * j];
                sc_u8 tdta = sos[2u + 2u * j];
                sc_u8 td = tdta >> 4u, ta = tdta & 0x0Fu;
                if (td > 3u || ta > 3u) return SCRP_ERR_BAD_DHT;
                int matched = 0;
                for (sc_u32 c = 0u; c < s->ncomp; c++) {
                    if (s->comp[c].id == cid) {
                        s->comp[c].dc_tbl = td;
                        s->comp[c].ac_tbl = ta;
                        matched = 1;
                        break;
                    }
                }
                if (!matched) return SCRP_ERR_UNSUP_SOF;
            }
            for (sc_u32 c = 0u; c < s->ncomp; c++) {
                if (!s->qt_valid[s->comp[c].qt_id]) return SCRP_ERR_BAD_DQT;
                if (!s->dc_dec[s->comp[c].dc_tbl].present || !s->ac_dec[s->comp[c].ac_tbl].present) {
                    return SCRP_ERR_BAD_DHT;
                }
            }

            for (sc_u32 tq = 0u; tq < 4u; tq++) {
                if (!s->qt_valid[tq]) continue;
                scrp_out_be16(s, 0xFFDBu);
                scrp_out_be16(s, 67u);
                scrp_out_byte(s, (sc_u8)tq);
                scrp_out_bytes(s, s->qt_raw_zz[tq], 64u);
            }

            scrp_out_be16(s, 0xFFC0u);
            scrp_out_be16(s, (sc_u16)(8u + 3u * (sc_u32)s->ncomp));
            scrp_out_byte(s, 8u);
            scrp_out_be16(s, s->out_h);
            scrp_out_be16(s, s->out_w);
            scrp_out_byte(s, s->ncomp);
            for (sc_u32 c = 0u; c < s->ncomp; c++) {
                scrp_out_byte(s, s->comp[c].id);
                scrp_out_byte(s, (sc_u8)((s->comp[c].h_samp << 4u) | s->comp[c].v_samp));
                scrp_out_byte(s, s->comp[c].qt_id);
            }

            sc_u32 nhuff = (s->ncomp > 1u) ? 2u : 1u;
            for (sc_u32 slot = 0u; slot < nhuff; slot++) {
                const struct scrp_huff_dec *in_dc = &s->dc_dec[s->comp[slot].dc_tbl];
                const struct scrp_huff_dec *in_ac = &s->ac_dec[s->comp[slot].ac_tbl];
                sc_u32 nv_dc = scrp_dht_complete_nvals(in_dc, 0);
                const sc_u8 *db = nv_dc ? in_dc->bits    : (slot ? SCRP_STD_DC_CHROMA_BITS : SCRP_STD_DC_LUMA_BITS);
                const sc_u8 *dv = nv_dc ? in_dc->huffval : SCRP_STD_DC_VALS;
                scrp_build_huff_enc(&s->dc_enc[slot], db, dv);
                scrp_emit_dht(s, (sc_u8)slot, db, dv, nv_dc ? nv_dc : 12u);

                sc_u32 nv_ac = scrp_dht_complete_nvals(in_ac, 1);
                const sc_u8 *ab = nv_ac ? in_ac->bits    : (slot ? SCRP_STD_AC_CHROMA_BITS : SCRP_STD_AC_LUMA_BITS);
                const sc_u8 *av = nv_ac ? in_ac->huffval : (slot ? SCRP_STD_AC_CHROMA_VAL  : SCRP_STD_AC_LUMA_VAL);
                scrp_build_huff_enc(&s->ac_enc[slot], ab, av);
                scrp_emit_dht(s, (sc_u8)(0x10u | slot), ab, av, nv_ac ? nv_ac : 162u);
            }
            for (sc_u32 c = 0u; c < s->ncomp; c++) {
                s->out_dc_id[c] = (c == 0u) ? 0u : 1u;
                s->out_ac_id[c] = (c == 0u) ? 0u : 1u;
            }

            scrp_out_be16(s, 0xFFDAu);
            scrp_out_be16(s, (sc_u16)(6u + 2u * (sc_u32)s->ncomp));
            scrp_out_byte(s, s->ncomp);
            for (sc_u32 c = 0u; c < s->ncomp; c++) {
                scrp_out_byte(s, s->comp[c].id);
                scrp_out_byte(s, (sc_u8)((s->out_dc_id[c] << 4u) | s->out_ac_id[c]));
            }
            scrp_out_byte(s, 0u);
            scrp_out_byte(s, 63u);
            scrp_out_byte(s, 0u);
            if (s->out_io_err) return SCRP_ERR_IO;
            break;
        } else {
            if (!scrp_in_exact(s, (sc_u8 *)0, pay_len)) return SCRP_ERR_TRUNCATED;
        }
    }

    sc_u32 mx0 = s->crop_mx0, mx1 = s->crop_mx0 + s->out_mcus_x;
    sc_u32 my0 = s->crop_my0, my1 = s->crop_my0 + s->out_mcus_y;
    sc_u32 y_per_mcu = (sc_u32)s->comp[0].h_samp * (sc_u32)s->comp[0].v_samp;
    sc_i16 zz[64];

    for (sc_u32 my = 0u; my < my1; my++) {
        if (yield_cb && yield_cb(cb_ctx)) return SCRP_ERR_PREEMPTED;
        int row_in = (my >= my0);
        for (sc_u32 mx = 0u; mx < s->mcus_x; mx++) {
            if (s->restart_interval > 0u && s->dec_mcu_since_rst == (sc_u32)s->restart_interval) {
                scrp_consume_restart(s);
            }
            int keep = (row_in && mx >= mx0 && mx < mx1) ? 1 : 0;

            for (sc_u32 yk = 0u; yk < y_per_mcu; yk++) {
                if (!scrp_decode_block_zz(s, 0u, keep, zz)) return SCRP_ERR_DECODE_SCAN;
                if (keep) scrp_encode_block_zz(s, 0u, zz);
            }
            if (s->ncomp > 1u) {
                for (sc_u32 c = 1u; c <= 2u; c++) {
                    if (!scrp_decode_block_zz(s, c, keep, zz)) return SCRP_ERR_DECODE_SCAN;
                    if (keep) scrp_encode_block_zz(s, c, zz);
                }
            }
            s->dec_mcu_since_rst++;
            if (s->out_io_err) return SCRP_ERR_IO;
        }
    }

    scrp_enc_flush_bits(s);
    scrp_out_be16(s, 0xFFD9u);
    if (!scrp_out_flush_buf(s)) return SCRP_ERR_IO;

    if (out_w)     *out_w     = s->out_w;
    if (out_h)     *out_h     = s->out_h;
    if (out_bytes) *out_bytes = s->out_total;
    s->cb_ctx = (void *)0;
    return SCRP_OK;
}

/* Convenience in-memory wrapper supporting standard SOI, Sony headerless FFDB main_jpg,
 * AND Sony 0xA4-prefixed screen_nail buffers (exact match to Ver. 2.01 mpr::RecordStill)! */
struct scrp_mem_io {
    const sc_u8 *src;
    sc_u32       src_len;
    sc_u32       src_pos;
    sc_u8       *dst;
    sc_u32       dst_cap;
    sc_u32       dst_pos;
    sc_u8        overflow;
    sc_u8        synth_soi; /* 2 -> emit synthetic FF D8 on read (headerless FFDB input) */
    sc_u8        skip_soi;  /* 2 -> drop emitted FF D8 on write (preserve headerless FFDB!) */
};

static inline int scrp_match_jpeg_head(const sc_u8 *p, sc_u32 avail, sc_u8 *out_had_soi) {
    if (avail >= 4u && p[0] == 0xFFu && p[1] == 0xD8u && p[2] == 0xFFu) {
        *out_had_soi = 1u;
        return 1;
    }
    if (avail >= 70u && p[0] == 0xFFu && p[1] == 0xDBu) {
        sc_u32 dqt_len = ((sc_u32)p[2] << 8u) | (sc_u32)p[3];
        if (dqt_len >= 67u && dqt_len <= 522u && 2u + dqt_len < avail && p[2u + dqt_len] == 0xFFu) {
            *out_had_soi = 0u;
            return 1;
        }
    }
    return 0;
}

static inline int scrp_find_jpeg_head(const sc_u8 *src, sc_u32 len, sc_u32 *out_off, sc_u8 *out_had_soi) {
    if (!src || len < 4u) return 0;
    if (scrp_match_jpeg_head(src, len, out_had_soi)) { *out_off = 0u; return 1; }
    if (len > SCRP_SCN_PREFIX_LEN + 4u &&
        scrp_match_jpeg_head(src + SCRP_SCN_PREFIX_LEN, len - SCRP_SCN_PREFIX_LEN, out_had_soi)) {
        *out_off = SCRP_SCN_PREFIX_LEN;
        return 1;
    }
    sc_u32 lim = (len - 3u < 256u) ? (len - 3u) : 256u;
    for (sc_u32 i = 1u; i < lim; i++) {
        if (i == SCRP_SCN_PREFIX_LEN) continue;
        if (scrp_match_jpeg_head(src + i, len - i, out_had_soi)) { *out_off = i; return 1; }
    }
    return 0;
}

static inline sc_i64 scrp_mem_read_cb(void *vctx, sc_u8 *dst, sc_u32 cap) {
    struct scrp_mem_io *m = (struct scrp_mem_io *)vctx;
    sc_u32 wrote = 0u;
    while (m->synth_soi > 0u && wrote < cap) {
        dst[wrote++] = (m->synth_soi == 2u) ? 0xFFu : 0xD8u;
        m->synth_soi--;
    }
    if (wrote < cap && m->src_pos < m->src_len) {
        sc_u32 rem = m->src_len - m->src_pos;
        sc_u32 tk  = (rem > cap - wrote) ? (cap - wrote) : rem;
        sc_copy(dst + wrote, m->src + m->src_pos, tk);
        m->src_pos += tk;
        wrote += tk;
    }
    return (sc_i64)wrote;
}

static inline sc_i64 scrp_mem_write_cb(void *vctx, const sc_u8 *src, sc_u32 len) {
    struct scrp_mem_io *m = (struct scrp_mem_io *)vctx;
    sc_u32 off = 0u;
    while (m->skip_soi > 0u && off < len) {
        off++;
        m->skip_soi--;
    }
    sc_u32 rem = len - off;
    if (rem > m->dst_cap || m->dst_pos > m->dst_cap - rem) {
        m->overflow = 1u;
        return -1;
    }
    if (rem > 0u) {
        sc_copy(m->dst + m->dst_pos, src + off, rem);
        m->dst_pos += rem;
    }
    return (sc_i64)len;
}

static inline scrp_err_t scrp_crop_jpeg_mem(struct scrp_scratch *s,
                                            const sc_u8 *src, sc_u32 src_len,
                                            sc_u8 *dst, sc_u32 dst_cap, sc_u32 *out_len,
                                            sc_u32 mode, sc_u32 fallback_fl_mm,
                                            sc_u32 *out_w, sc_u32 *out_h) {
    struct scrp_mem_io mio;
    mio.src = src; mio.src_len = src_len; mio.src_pos = 0u;
    mio.dst = dst; mio.dst_cap = dst_cap; mio.dst_pos = 0u;
    mio.overflow = 0u; mio.synth_soi = 0u; mio.skip_soi = 0u;
    sc_u64 ob = 0ULL;
    scrp_err_t er = scrp_crop_jpeg_stream(s, scrp_mem_read_cb, scrp_mem_write_cb,
                                          (scrp_yield_cb_t)0, &mio,
                                          mode, fallback_fl_mm, out_w, out_h, &ob);
    if (er == SCRP_ERR_IO && mio.overflow) return SCRP_ERR_OUT_CAP;
    if (er == SCRP_OK && out_len) *out_len = mio.dst_pos;
    return er;
}

/* Native BIONZ XR mpr::RecordStill wrapper: handles SOI, headerless FFDB main_jpg, and 0xA4-prefixed screen_nail! */
static inline scrp_err_t scrp_crop_jpeg_mem_ex(struct scrp_scratch *s,
                                               const sc_u8 *src, sc_u32 src_len,
                                               sc_u8 *dst, sc_u32 dst_cap, sc_u32 *out_len,
                                               sc_u32 mode, sc_u32 fallback_fl_mm,
                                               sc_u32 *out_w, sc_u32 *out_h) {
    sc_u32 prefix = 0u;
    sc_u8 had_soi = 0u;
    if (!scrp_find_jpeg_head(src, src_len, &prefix, &had_soi)) return SCRP_ERR_NO_SOI;
    if (prefix > dst_cap) return SCRP_ERR_OUT_CAP;
    if (prefix > 0u) sc_copy(dst, src, prefix);

    struct scrp_mem_io mio;
    mio.src = src + prefix; mio.src_len = src_len - prefix; mio.src_pos = 0u;
    mio.dst = dst + prefix; mio.dst_cap = dst_cap - prefix; mio.dst_pos = 0u;
    mio.overflow  = 0u;
    mio.synth_soi = had_soi ? 0u : 2u;
    mio.skip_soi  = had_soi ? 0u : 2u;

    sc_u64 ob = 0ULL;
    scrp_err_t er = scrp_crop_jpeg_stream(s, scrp_mem_read_cb, scrp_mem_write_cb,
                                          (scrp_yield_cb_t)0, &mio,
                                          mode, fallback_fl_mm, out_w, out_h, &ob);
    if (er == SCRP_ERR_IO && mio.overflow) return SCRP_ERR_OUT_CAP;
    if (er == SCRP_OK && out_len) *out_len = prefix + mio.dst_pos;
    return er;
}

/* Patch standalone Sony BIONZ XR exif_src buffer (FF D8 FF E1 ... or FF E1 ...) in-place! */
static inline int scrp_patch_exif_buf_in_place(sc_u8 *buf, sc_u32 len,
                                               sc_u32 out_w, sc_u32 out_h,
                                               sc_u32 mode, sc_u32 fallback_fl_mm,
                                               scrp_exif_patch_stats_t *stats) {
    if (!buf || len < 18u) return 0;
    sc_u32 pos = (buf[0] == 0xFFu && buf[1] == 0xD8u) ? 2u : 0u;
    while (pos + 4u <= len) {
        if (buf[pos] != 0xFFu) break;
        sc_u8 mk = buf[pos + 1u];
        if (mk == 0xDAu || mk == 0xD9u) break;
        sc_u32 slen = sc_rd16_be(buf + pos + 2u);
        if (slen < 2u || pos + 2u + slen > len) break;
        if (mk == 0xE1u && slen >= 16u &&
            sc_rd32_be(buf + pos + 4u) == 0x45786966u && sc_rd16_be(buf + pos + 8u) == 0u) {
            return scrp_patch_exif_app1_segment(buf + pos, 2u + slen, out_w, out_h, mode, fallback_fl_mm, stats);
        }
        pos += 2u + slen;
    }
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE50_STEP_CROP_CORE_H */
