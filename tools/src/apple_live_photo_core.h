/*
 * apple_live_photo_core.h -- Pure Freestanding Integer Core for Wave 37 Module 1:
 *                            Full-Frame Apple Live Photo (`apple_live_photo_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) -- ARMv8.0-A Cortex-A53
 *
 * 100% pure integer, freestanding C11:
 *   - 0 floating-point, 0 NEON/SIMD, 0 libc, 0 heap, 0 ADRP, 0 ARMv8.1 LSE
 *   - 0 R_AARCH64_ABS64 / Section 1B internal ASCII string pointer tables
 *   - Bounded rolling ring buffer (<= 3.6 MiB anon mmap scratch, freed to 0 on Off/L38!)
 *   - Pure-integer Baseline DCT Motion-JPEG encoder (SOI/APP0/DQT/SOF0/DHT/SOS/EOI)
 *   - RFC-4122 v4 UUID generator (`com.apple.quicktime.content.identifier`)
 *   - Authentic QuickTime `.MOV` container writer:
 *       * `ftyp qt  `
 *       * `mdat` (MJPEG frames + `still-image-time` timed metadata sample)
 *       * `moov` -> `mvhd` + `meta` (`hdlr mdta`, `keys` `com.apple.quicktime.content.identifier`,
 *         `ilst` UTF-8 UUID) + Video `trak` (`jpeg` 4CC) + Timed Metadata `trak`
 *         (`mebx` / `keyd` `com.apple.quicktime.still-image-time` / `datd` int8=0 at exact capture frame!)
 *   - Lossless Full-Frame JPEG cloner injecting matching Apple MakerNote `APP1`
 *     (`"Apple iOS\0\x00\x01MM"`, tag `0x0011` ContentIdentifier) + XMP `APP1`
 *     (`Apple:ContentIdentifier`) while preserving all 33 MP JPEG scan data untouched!
 *   - Strict 0-NAND `libInfraFsys.so` path/drive/basename validators (`/dev/mmca`/`/dev/mmcb` ONLY)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef APPLE_LIVE_PHOTO_CORE_H
#define APPLE_LIVE_PHOTO_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

typedef unsigned char      alp_u8;
typedef signed char        alp_i8;
typedef unsigned short     alp_u16;
typedef signed short       alp_i16;
typedef unsigned int       alp_u32;
typedef int                alp_i32;
#ifndef HOST_TEST
typedef unsigned long      alp_u64;
typedef long               alp_i64;
#else
typedef unsigned long long alp_u64;
typedef long long          alp_i64;
#endif

/* Module Identity & Menu Layout (Exclusive Ver. 2.01 donor leaf 0x0024 / 0x05AD08B0) */
#define ALP_MAGIC              0x50564C41u /* 'ALVP' */
#define ALP_VERSION            1u
#define ALP_NROWS              6u
#ifndef UX_SRC_LIVE_PHOTO
#define UX_SRC_LIVE_PHOTO      45u
#endif

#define ALP_ROW_OFF            0u /* Off (0 anon mmap live!) */
#define ALP_ROW_15S_STD        1u /* Live Photo (1.5s+1.5s) @ 15 fps */
#define ALP_ROW_10S_COMPACT    2u /* Live Photo (1.0s+1.0s) @ 15 fps */
#define ALP_ROW_15S_HQ         3u /* Live Photo (HQ 15fps)  Q=85 */
#define ALP_ROW_PLAY_LAST      4u /* Play Last Live Photo (Playback motion preview) */
#define ALP_ROW_SELFTEST_SAVE  5u /* Save Self-Test Clip to DCIM/100LIVE_/ */

/* Error codes */
#define ALP_OK                 0u
#define ALP_ERR_NO_SD          1u /* Fail closed: no removable /dev/mmca or /dev/mmcb */
#define ALP_ERR_MMAP           2u /* Scratch anon mmap failed */
#define ALP_ERR_IO             3u /* Fsys read/write/rename failed */
#define ALP_ERR_FD_LIMIT       4u /* Hard <= 3 simultaneous FD cap hit */
#define ALP_ERR_PREEMPT_PLAY   5u /* 0 ms Playback preemption during capture save */
#define ALP_ERR_NO_JPEG        6u /* No recent DCIM JPEG found to clone */
#define ALP_ERR_BAD_JPEG       7u /* Source JPEG missing SOI (FF D8) */
#define ALP_ERR_EMPTY_RING     8u /* Ring had 0 frames */
#define ALP_ERR_NO_CLIP        9u /* No saved Live Photo to preview */

/* Hard resource ceilings (strictly <= 4 MiB scratch, <= 3 FDs!) */
#define ALP_RING_SLOTS         48u      /* >= 45 frames (1.5s pre + 1.5s post @ 15 fps) */
#define ALP_FRAME_MAX_BYTES    65536u   /* 64 KiB max per MJPEG frame */
#define ALP_IO_CHUNK_BYTES     32768u   /* 32 KiB streaming JPEG copy buffer */
#define ALP_MAX_OPEN_FDS       3u
#define ALP_LV_W               320u
#define ALP_LV_H_MAX           216u     /* 3:2 = 216 (27x8), 16:9 = 184 (23x8) */
#define ALP_LV_FPS             15u
#define ALP_MOV_TIMESCALE      600u     /* 600 / 15 = 40 ticks per frame exact */
#define ALP_MOV_FRAME_DELTA    40u
#define ALP_PRE_FRAMES_15S     22u      /* ~1.47 s pre-shutter @ 15 fps */
#define ALP_POST_FRAMES_15S    22u      /* ~1.47 s post-shutter @ 15 fps */
#define ALP_PRE_FRAMES_10S     15u      /* 1.00 s pre-shutter @ 15 fps */
#define ALP_POST_FRAMES_10S    15u      /* 1.00 s post-shutter @ 15 fps */
#define ALP_TICK_MS            66u      /* ~15.15 Hz SCHED_OTHER polling */
#define ALP_UUID_LEN           36u      /* XXXXXXXX-XXXX-4XXX-YXXX-XXXXXXXXXXXX */
#define ALP_MOOV_BUF_CAP       4096u    /* Exact moov atom buffer (~1.5 KB for 48 frames) */
#define ALP_HDR_BUF_CAP        1024u    /* Apple EXIF + XMP APP1 injection buffer */
#define ALP_FSYS_FIND_CTX_LEN  0xC30u   /* Ver. 2.01 Fsys_FindFirst ctx strictly off stack! */
#define ALP_PHY_KEY_REC        0x000001F0u /* Ver. 2.01 InfraInput REC button */
#define ALP_PHY_KEY_VG_REC     0x000071D3u
#define ALP_PHY_KEY_REC_TRIG   0x000071A4u

/* Capture / Preview phases */
#define ALP_PHASE_IDLE         0u
#define ALP_PHASE_BUFFERING    1u
#define ALP_PHASE_POST_CAP     2u
#define ALP_PHASE_SAVING       3u
#define ALP_PHASE_PREVIEW      4u

/* Lock-free peer telemetry exported at H.data + 0x0200 ('ALVP' v1) */
typedef struct alp_peer_telem {
    alp_u32 magic;
    alp_u32 version;
    alp_u32 phase;
    alp_u32 ring_count;
    alp_u32 saved_seq;
    alp_u32 saved_count;
    alp_u32 preview_active;
    alp_u32 preview_frame;
    alp_u32 preview_total;
    alp_u32 err;
    char    last_uuid[40];
} alp_peer_telem_t;

/* One MJPEG frame slot in the bounded rolling ring */
typedef struct alp_ring_slot {
    alp_u32 len;
    alp_u32 width;
    alp_u32 height;
    alp_u32 seq;
    alp_u64 ts_ms;
    alp_u8  jpeg[ALP_FRAME_MAX_BYTES];
} alp_ring_slot_t;

/* Lazy anonymous mmap scratch (~3.35 MiB < 4 MiB hard cap; 0 B live when Off/L38!) */
typedef struct alp_scratch {
    alp_u32         ring_head;
    alp_u32         ring_count;
    alp_u32         frame_seq;
    alp_u32         snap_count;
    alp_u32         snap_still_idx;
    alp_u32         snap_width;
    alp_u32         snap_height;
    alp_u32         snap_order[ALP_RING_SLOTS];
    alp_u8          lv_y[ALP_LV_W * ALP_LV_H_MAX];
    alp_u8          lv_cb[(ALP_LV_W / 2u) * (ALP_LV_H_MAX / 2u)];
    alp_u8          lv_cr[(ALP_LV_W / 2u) * (ALP_LV_H_MAX / 2u)];
    alp_u8          io_buf[ALP_IO_CHUNK_BYTES];
    alp_u8          moov_buf[ALP_MOOV_BUF_CAP];
    alp_u8          app1_buf[ALP_HDR_BUF_CAP];
    union {
        alp_u8      fsys_find_ctx[ALP_FSYS_FIND_CTX_LEN];
        alp_u8      dirent_buf[4096u];
    } dir_io;
    alp_ring_slot_t ring[ALP_RING_SLOTS];
} alp_scratch_t;

_Static_assert(sizeof(alp_scratch_t) <= (4u * 1024u * 1024u),
               "alp_scratch_t MUST stay strictly <= 4 MiB!");

/* =========================================================================
 * 1. Pure Freestanding Byte & String Helpers (0 libc, 0 ABS64 ptr tables!)
 * ========================================================================= */
static inline void alp_zero(void *dst, alp_u32 n) {
    alp_u8 *p = (alp_u8 *)dst;
    for (alp_u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline void alp_copy(void *dst, const void *src, alp_u32 n) {
    alp_u8 *d = (alp_u8 *)dst;
    const alp_u8 *s = (const alp_u8 *)src;
    for (alp_u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline alp_u32 alp_strlen(const char *s) {
    alp_u32 n = 0u;
    if (!s) return 0u;
    while (s[n]) n++;
    return n;
}

static inline const char *alp_zstr_nth(const char *pool, alp_u32 idx) {
    const char *p = pool;
    for (alp_u32 i = 0u; i < idx; i++) {
        while (*p) p++;
        p++;
    }
    return p;
}

static inline void alp_put_be16(alp_u8 *p, alp_u16 v) {
    p[0] = (alp_u8)(v >> 8u);
    p[1] = (alp_u8)(v & 0xFFu);
}

static inline void alp_put_be32(alp_u8 *p, alp_u32 v) {
    p[0] = (alp_u8)(v >> 24u);
    p[1] = (alp_u8)((v >> 16u) & 0xFFu);
    p[2] = (alp_u8)((v >> 8u) & 0xFFu);
    p[3] = (alp_u8)(v & 0xFFu);
}

static inline alp_u16 alp_get_be16(const alp_u8 *p) {
    return (alp_u16)(((alp_u16)p[0] << 8u) | (alp_u16)p[1]);
}

static inline alp_u32 alp_get_be32(const alp_u8 *p) {
    return ((alp_u32)p[0] << 24u) | ((alp_u32)p[1] << 16u) |
           ((alp_u32)p[2] << 8u)  |  (alp_u32)p[3];
}

static inline void alp_put_4cc(alp_u8 *p, char a, char b, char c, char d) {
    p[0] = (alp_u8)a; p[1] = (alp_u8)b; p[2] = (alp_u8)c; p[3] = (alp_u8)d;
}

/* Strict 0-NAND Ver. 2.01 removable SD drive validator (MBR /dev/mmcaa..mmccd + /dev/mmca..mmcc + /dev/mssdadp0..1; 0 NAND!) */
static inline int alp_fsys_is_removable_dev(const char *dev) {
    if (!dev) return 0;
    static const char p_rm[]  = "/nondev/rm";
    static const char p_mmc[] = "/dev/mmc";
    static const char p_msd[] = "/dev/mssdadp";
    int ok_rm = 1;
    for (alp_u32 i = 0u; i < 10u; ++i) { if (dev[i] != p_rm[i]) { ok_rm = 0; break; } }
    if (ok_rm && dev[10] >= '0' && dev[10] <= '3' && dev[11] == '\0') return 1;
    int ok_mmc = 1;
    for (alp_u32 i = 0u; i < 8u; ++i) { if (dev[i] != p_mmc[i]) { ok_mmc = 0; break; } }
    if (ok_mmc && (dev[8] == 'a' || dev[8] == 'b' || dev[8] == 'c')) {
        if (dev[9] == '\0') return 1;
        if (dev[9] >= 'a' && dev[9] <= 'd' && dev[10] == '\0') return 1;
    }
    int ok_msd = 1;
    for (alp_u32 i = 0u; i < 12u; ++i) { if (dev[i] != p_msd[i]) { ok_msd = 0; break; } }
    if (ok_msd && (dev[12] == '0' || dev[12] == '1') && dev[13] == '\0') return 1;
    return 0;
}

static inline char alp_fsys_validate_one(int raw_d, alp_u32 mount_mask, int have_mask) {
    int d = raw_d;
    if (d >= 'a' && d <= 'z') d -= ('a' - 'A');
    if (d < 'A' || d > 'Z') return 0;
    alp_u32 bit = 1u << (alp_u32)(d - 'A');
    if (!have_mask || mount_mask == 0u || (mount_mask & bit) != 0u) return (char)d;
    return 0;
}

static inline char alp_fsys_probe_removable(int (*gdl)(const char *), alp_u32 mount_mask, int have_mask) {
    if (!gdl) return 0;
    static const char devs[17][16] = {
        "/nondev/rm2", "/nondev/rm1", "/nondev/rm3",
        "/dev/mmcaa", "/dev/mmca", "/dev/mmcab", "/dev/mmcac", "/dev/mmcad",
        "/dev/mmcba", "/dev/mmcb", "/dev/mmcbb", "/dev/mmcbc", "/dev/mmcbd",
        "/dev/mmcca", "/dev/mmcc", "/dev/mssdadp0", "/dev/mssdadp1"
    };
    for (alp_u32 i = 0u; i < 17u; ++i) {
        char c = alp_fsys_validate_one(gdl(devs[i]), mount_mask, have_mask);
        if (c != 0) return c;
    }
    return 0;
}

static inline char alp_fsys_validate_drive(int drv_mmca, int drv_mmcb, alp_u32 mount_mask) {
    int cands[2];
    cands[0] = drv_mmca;
    cands[1] = drv_mmcb;
    for (alp_u32 i = 0u; i < 2u; i++) {
        int d = cands[i];
        if (d >= 'a' && d <= 'z') d -= ('a' - 'A');
        if (d < 'A' || d > 'Z') continue;
        alp_u32 bit = 1u << (alp_u32)(d - 'A');
        if (mount_mask == 0u || (mount_mask & bit) != 0u) return (char)d;
    }
    return 0; /* FAIL CLOSED: 0 NAND! */
}

/* Basename-only extractor required by Ver. 2.01 Fsys_Rename(old_full, new_basename) */
static inline const char *alp_fsys_basename_only(const char *path) {
    if (!path || path[0] == '\0') return (const char *)0;
    const char *last = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') last = p + 1;
    }
    return (last[0] != '\0') ? last : (const char *)0;
}

static inline int alp_is_upper_ascii_jpg(const char *nm) {
    alp_u32 n = alp_strlen(nm);
    if (n < 5u) return 0;
    char c0 = nm[n - 4u], c1 = nm[n - 3u], c2 = nm[n - 2u], c3 = nm[n - 1u];
    if (c0 != '.') return 0;
    if ((c1 == 'J' || c1 == 'j') && (c2 == 'P' || c2 == 'p') && (c3 == 'G' || c3 == 'g')) return 1;
    return 0;
}

static inline int alp_is_dcim_camera_folder(const char *nm) {
    if (!nm || alp_strlen(nm) != 8u) return 0;
    if (nm[0] < '1' || nm[0] > '9' || nm[1] < '0' || nm[1] > '9' || nm[2] < '0' || nm[2] > '9') return 0;
    if ((nm[3] == 'L' || nm[3] == 'l') && (nm[4] == 'I' || nm[4] == 'i') &&
        (nm[5] == 'V' || nm[5] == 'v') && (nm[6] == 'E' || nm[6] == 'e')) return 0;
    return 1;
}

/* Format LIVE0001..LIVE9999 filename cleanly with zero libc snprintf */
static inline void alp_format_live_name(char out[16], alp_u32 seq, const char ext3[3]) {
    alp_u32 n = seq;
    if (n == 0u) n = 1u;
    if (n > 9999u) n = ((n - 1u) % 9999u) + 1u;
    out[0] = 'L'; out[1] = 'I'; out[2] = 'V'; out[3] = 'E';
    out[4] = (char)('0' + ((n / 1000u) % 10u));
    out[5] = (char)('0' + ((n / 100u)  % 10u));
    out[6] = (char)('0' + ((n / 10u)   % 10u));
    out[7] = (char)('0' + (n % 10u));
    out[8] = '.';
    out[9]  = ext3[0];
    out[10] = ext3[1];
    out[11] = ext3[2];
    out[12] = '\0';
}

static inline void alp_join_path(char *dst, alp_u32 cap, const char *dir, const char *leaf) {
    alp_u32 p = 0u;
    if (dir) {
        for (alp_u32 i = 0u; dir[i] && p + 2u < cap; i++) dst[p++] = dir[i];
    }
    if (p > 0u && dst[p - 1u] != '/' && p + 2u < cap) dst[p++] = '/';
    if (leaf) {
        for (alp_u32 i = 0u; leaf[i] && p + 1u < cap; i++) dst[p++] = leaf[i];
    }
    dst[p] = '\0';
}

static inline alp_u32 alp_parse_live_seq(const char *nm) {
    if (!nm) return 0u;
    if ((nm[0] != 'L' && nm[0] != 'l') || (nm[1] != 'I' && nm[1] != 'i') ||
        (nm[2] != 'V' && nm[2] != 'v') || (nm[3] != 'E' && nm[3] != 'e')) return 0u;
    alp_u32 v = 0u;
    for (alp_u32 i = 0u; i < 4u; i++) {
        char c = nm[4u + i];
        if (c < '0' || c > '9') return 0u;
        v = v * 10u + (alp_u32)(c - '0');
    }
    if (nm[8] != '.') return 0u;
    return v;
}

static inline int alp_strcmp_ascii(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return (int)(alp_u8)(*a) - (int)(alp_u8)(*b);
}

/* =========================================================================
 * 2. RFC-4122 v4 UUID Generator (Apple Photos ContentIdentifier format)
 * ========================================================================= */
static inline void alp_format_uuid_v4(const alp_u8 entropy16[16], char out[37]) {
    static const char hex_u[16] = {
        '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'
    };
    alp_u8 b[16];
    for (alp_u32 i = 0u; i < 16u; i++) b[i] = entropy16[i];
    b[6] = (alp_u8)((b[6] & 0x0Fu) | 0x40u);
    b[8] = (alp_u8)((b[8] & 0x3Fu) | 0x80u);
    alp_u32 p = 0u;
    for (alp_u32 i = 0u; i < 16u; i++) {
        if (i == 4u || i == 6u || i == 8u || i == 10u) out[p++] = '-';
        out[p++] = hex_u[(b[i] >> 4u) & 0x0Fu];
        out[p++] = hex_u[b[i] & 0x0Fu];
    }
    out[36] = '\0';
}

static inline alp_u64 alp_splitmix64(alp_u64 *state) {
    alp_u64 z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27u)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31u);
}

/* =========================================================================
 * 3. Pure-Integer Baseline DCT Motion-JPEG Encoder (0 FP, 0 libc, ISO/IEC 10918-1)
 * ========================================================================= */
static const alp_u8 ALP_ZIGZAG[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

static const alp_u8 ALP_STD_QT_Y[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,
    12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,
    14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68,109,103, 77,
    24, 35, 55, 64, 81,104,113, 92,
    49, 64, 78, 87,103,121,120,101,
    72, 92, 95, 98,112,100,103, 99
};

static const alp_u8 ALP_STD_QT_C[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99
};

static const alp_u8 ALP_DHT_DC_Y_BITS[16] = { 0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0 };
static const alp_u8 ALP_DHT_DC_Y_VALS[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
static const alp_u8 ALP_DHT_DC_C_BITS[16] = { 0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0 };
static const alp_u8 ALP_DHT_DC_C_VALS[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };

static const alp_u8 ALP_DHT_AC_Y_BITS[16] = { 0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d };
static const alp_u8 ALP_DHT_AC_Y_VALS[162] = {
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

static const alp_u8 ALP_DHT_AC_C_BITS[16] = { 0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77 };
static const alp_u8 ALP_DHT_AC_C_VALS[162] = {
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

static const alp_i16 ALP_DCT_COS[8][8] = {
    {  2896,  2896,  2896,  2896,  2896,  2896,  2896,  2896 },
    {  4017,  3406,  2276,   799,  -799, -2276, -3406, -4017 },
    {  3784,  1567, -1567, -3784, -3784, -1567,  1567,  3784 },
    {  3406,  -799, -4017, -2276,  2276,  4017,   799, -3406 },
    {  2896, -2896, -2896,  2896,  2896, -2896, -2896,  2896 },
    {  2276, -4017,   799,  3406, -3406,  -799,  4017, -2276 },
    {  1567, -3784,  3784, -1567, -1567,  3784, -3784,  1567 },
    {   799, -2276,  3406, -4017,  4017, -3406,  2276,  -799 }
};

typedef struct alp_huff_lut {
    alp_u16 code[256];
    alp_u8  len[256];
} alp_huff_lut_t;

typedef struct alp_bitwriter {
    alp_u8  *buf;
    alp_u32  cap;
    alp_u32  pos;
    alp_u32  bitbuf;
    alp_u32  bitcnt;
    alp_u32  overflow;
} alp_bitwriter_t;

static inline void alp_bw_byte(alp_bitwriter_t *bw, alp_u8 v) {
    if (bw->pos < bw->cap) bw->buf[bw->pos++] = v;
    else bw->overflow = 1u;
}

static inline void alp_bw_bits(alp_bitwriter_t *bw, alp_u32 bits, alp_u32 nbits) {
    if (nbits == 0u) return;
    bw->bitbuf = (bw->bitbuf << nbits) | (bits & ((1u << nbits) - 1u));
    bw->bitcnt += nbits;
    while (bw->bitcnt >= 8u) {
        bw->bitcnt -= 8u;
        alp_u8 out = (alp_u8)((bw->bitbuf >> bw->bitcnt) & 0xFFu);
        alp_bw_byte(bw, out);
        if (out == 0xFFu) alp_bw_byte(bw, 0x00u);
    }
}

static inline void alp_bw_flush(alp_bitwriter_t *bw) {
    if (bw->bitcnt > 0u) {
        alp_u32 pad = 8u - bw->bitcnt;
        alp_bw_bits(bw, (1u << pad) - 1u, pad);
    }
}

static inline void alp_build_huff_lut(const alp_u8 bits[16], const alp_u8 *vals, alp_u32 nvals,
                                      alp_huff_lut_t *lut) {
    alp_zero(lut, (alp_u32)sizeof(*lut));
    alp_u32 code = 0u, k = 0u;
    for (alp_u32 len = 1u; len <= 16u; len++) {
        alp_u32 cnt = bits[len - 1u];
        for (alp_u32 i = 0u; i < cnt && k < nvals; i++, k++) {
            alp_u8 sym = vals[k];
            lut->code[sym] = (alp_u16)code;
            lut->len[sym]  = (alp_u8)len;
            code++;
        }
        code <<= 1u;
    }
}

static inline alp_u32 alp_vli_cat(alp_i32 v) {
    alp_u32 a = (v < 0) ? (alp_u32)(-v) : (alp_u32)v;
    alp_u32 c = 0u;
    while (a > 0u) { a >>= 1u; c++; }
    return c;
}

static inline void alp_fdct_8x8_quant(const alp_i16 block[64], const alp_u8 qt[64], alp_i16 out_zz[64]) {
    alp_i32 tmp[64];
    for (alp_u32 r = 0u; r < 8u; r++) {
        for (alp_u32 u = 0u; u < 8u; u++) {
            alp_i32 s = 0;
            for (alp_u32 x = 0u; x < 8u; x++) {
                s += (alp_i32)block[r * 8u + x] * (alp_i32)ALP_DCT_COS[u][x];
            }
            tmp[r * 8u + u] = (s + 4096) >> 13;
        }
    }
    for (alp_u32 i = 0u; i < 64u; i++) {
        alp_u32 z = ALP_ZIGZAG[i];
        alp_u32 v = z >> 3u;
        alp_u32 u = z & 7u;
        alp_i32 s = 0;
        for (alp_u32 y = 0u; y < 8u; y++) {
            s += tmp[y * 8u + u] * (alp_i32)ALP_DCT_COS[v][y];
        }
        alp_i32 c = (s >= 0) ? ((s + 16384) >> 15) : -(((-s) + 16384) >> 15);
        alp_i32 q = (alp_i32)qt[i];
        if (q < 1) q = 1;
        alp_i32 qc = (c >= 0) ? ((c + (q >> 1)) / q) : -(((-c) + (q >> 1)) / q);
        if (qc > 1023) qc = 1023;
        if (qc < -1023) qc = -1023;
        out_zz[i] = (alp_i16)qc;
    }
}

static inline void alp_encode_block(alp_bitwriter_t *bw, const alp_i16 zz[64],
                                    alp_i32 *io_prev_dc,
                                    const alp_huff_lut_t *dc_lut,
                                    const alp_huff_lut_t *ac_lut) {
    alp_i32 diff = (alp_i32)zz[0] - *io_prev_dc;
    *io_prev_dc = (alp_i32)zz[0];
    alp_u32 cat = alp_vli_cat(diff);
    if (cat > 11u) cat = 11u;
    alp_bw_bits(bw, dc_lut->code[cat], dc_lut->len[cat]);
    if (cat > 0u) {
        alp_u32 val = (diff < 0) ? (alp_u32)(diff + (1 << cat) - 1) : (alp_u32)diff;
        alp_bw_bits(bw, val, cat);
    }

    alp_u32 zeros = 0u;
    for (alp_u32 k = 1u; k < 64u; k++) {
        alp_i32 ac = (alp_i32)zz[k];
        if (ac == 0) { zeros++; continue; }
        while (zeros >= 16u) {
            alp_bw_bits(bw, ac_lut->code[0xF0u], ac_lut->len[0xF0u]);
            zeros -= 16u;
        }
        alp_u32 acat = alp_vli_cat(ac);
        if (acat > 10u) acat = 10u;
        alp_u8 sym = (alp_u8)((zeros << 4u) | acat);
        alp_bw_bits(bw, ac_lut->code[sym], ac_lut->len[sym]);
        alp_u32 aval = (ac < 0) ? (alp_u32)(ac + (1 << acat) - 1) : (alp_u32)ac;
        alp_bw_bits(bw, aval, acat);
        zeros = 0u;
    }
    if (zeros > 0u) {
        alp_bw_bits(bw, ac_lut->code[0x00u], ac_lut->len[0x00u]);
    }
}

static inline void alp_scale_qtable(const alp_u8 std_qt[64], alp_u32 quality, alp_u8 out_zz[64]) {
    if (quality < 10u) quality = 10u;
    if (quality > 95u) quality = 95u;
    alp_u32 scale = (quality < 50u) ? (5000u / quality) : (200u - quality * 2u);
    for (alp_u32 i = 0u; i < 64u; i++) {
        alp_u32 v = ((alp_u32)std_qt[ALP_ZIGZAG[i]] * scale + 50u) / 100u;
        if (v < 1u) v = 1u;
        if (v > 255u) v = 255u;
        out_zz[i] = (alp_u8)v;
    }
}

static inline void alp_emit_dht(alp_bitwriter_t *bw, alp_u8 tc_th,
                                const alp_u8 bits[16], const alp_u8 *vals, alp_u32 nvals) {
    alp_u16 seg_len = (alp_u16)(2u + 1u + 16u + nvals);
    alp_bw_byte(bw, 0xFFu); alp_bw_byte(bw, 0xC4u);
    alp_bw_byte(bw, (alp_u8)(seg_len >> 8u)); alp_bw_byte(bw, (alp_u8)(seg_len & 0xFFu));
    alp_bw_byte(bw, tc_th);
    for (alp_u32 i = 0u; i < 16u; i++) alp_bw_byte(bw, bits[i]);
    for (alp_u32 i = 0u; i < nvals; i++) alp_bw_byte(bw, vals[i]);
}

static inline alp_u32 alp_encode_mjpeg_frame(const alp_u8 *y_plane,
                                             const alp_u8 *cb_plane,
                                             const alp_u8 *cr_plane,
                                             alp_u32 w, alp_u32 h,
                                             alp_u32 quality,
                                             alp_u8 *out_buf, alp_u32 out_cap) {
    if (!y_plane || !cb_plane || !cr_plane || !out_buf || out_cap < 1024u) return 0u;
    if (w < 16u || h < 16u || w > 1024u || h > 1024u) return 0u;

    alp_u8 qt_y[64], qt_c[64];
    alp_scale_qtable(ALP_STD_QT_Y, quality, qt_y);
    alp_scale_qtable(ALP_STD_QT_C, quality, qt_c);

    alp_huff_lut_t dc_y, dc_c, ac_y, ac_c;
    alp_build_huff_lut(ALP_DHT_DC_Y_BITS, ALP_DHT_DC_Y_VALS, 12u, &dc_y);
    alp_build_huff_lut(ALP_DHT_DC_C_BITS, ALP_DHT_DC_C_VALS, 12u, &dc_c);
    alp_build_huff_lut(ALP_DHT_AC_Y_BITS, ALP_DHT_AC_Y_VALS, 162u, &ac_y);
    alp_build_huff_lut(ALP_DHT_AC_C_BITS, ALP_DHT_AC_C_VALS, 162u, &ac_c);

    alp_bitwriter_t bw;
    alp_zero(&bw, (alp_u32)sizeof(bw));
    bw.buf = out_buf;
    bw.cap = out_cap;

    alp_bw_byte(&bw, 0xFFu); alp_bw_byte(&bw, 0xD8u);
    static const alp_u8 jfif[18] = {
        0xFF,0xE0, 0x00,0x10, 'J','F','I','F',0x00, 0x01,0x01, 0x00, 0x00,0x48, 0x00,0x48, 0x00,0x00
    };
    for (alp_u32 i = 0u; i < 18u; i++) alp_bw_byte(&bw, jfif[i]);

    alp_bw_byte(&bw, 0xFFu); alp_bw_byte(&bw, 0xDBu); alp_bw_byte(&bw, 0x00u); alp_bw_byte(&bw, 0x43u);
    alp_bw_byte(&bw, 0x00u);
    for (alp_u32 i = 0u; i < 64u; i++) alp_bw_byte(&bw, qt_y[i]);

    alp_bw_byte(&bw, 0xFFu); alp_bw_byte(&bw, 0xDBu); alp_bw_byte(&bw, 0x00u); alp_bw_byte(&bw, 0x43u);
    alp_bw_byte(&bw, 0x01u);
    for (alp_u32 i = 0u; i < 64u; i++) alp_bw_byte(&bw, qt_c[i]);

    alp_bw_byte(&bw, 0xFFu); alp_bw_byte(&bw, 0xC0u); alp_bw_byte(&bw, 0x00u); alp_bw_byte(&bw, 0x11u);
    alp_bw_byte(&bw, 8u);
    alp_bw_byte(&bw, (alp_u8)(h >> 8u)); alp_bw_byte(&bw, (alp_u8)(h & 0xFFu));
    alp_bw_byte(&bw, (alp_u8)(w >> 8u)); alp_bw_byte(&bw, (alp_u8)(w & 0xFFu));
    alp_bw_byte(&bw, 3u);
    alp_bw_byte(&bw, 1u); alp_bw_byte(&bw, 0x22u); alp_bw_byte(&bw, 0u);
    alp_bw_byte(&bw, 2u); alp_bw_byte(&bw, 0x11u); alp_bw_byte(&bw, 1u);
    alp_bw_byte(&bw, 3u); alp_bw_byte(&bw, 0x11u); alp_bw_byte(&bw, 1u);

    alp_emit_dht(&bw, 0x00u, ALP_DHT_DC_Y_BITS, ALP_DHT_DC_Y_VALS, 12u);
    alp_emit_dht(&bw, 0x10u, ALP_DHT_AC_Y_BITS, ALP_DHT_AC_Y_VALS, 162u);
    alp_emit_dht(&bw, 0x01u, ALP_DHT_DC_C_BITS, ALP_DHT_DC_C_VALS, 12u);
    alp_emit_dht(&bw, 0x11u, ALP_DHT_AC_C_BITS, ALP_DHT_AC_C_VALS, 162u);

    static const alp_u8 sos[14] = {
        0xFF,0xDA, 0x00,0x0C, 0x03, 0x01,0x00, 0x02,0x11, 0x03,0x11, 0x00,0x3F,0x00
    };
    for (alp_u32 i = 0u; i < 14u; i++) alp_bw_byte(&bw, sos[i]);

    alp_i32 prev_y = 0, prev_cb = 0, prev_cr = 0;
    alp_i16 blk[64], zz[64];
    alp_u32 cw = w >> 1u, ch = h >> 1u;

    for (alp_u32 my = 0u; my < h; my += 16u) {
        for (alp_u32 mx = 0u; mx < w; mx += 16u) {
            for (alp_u32 by = 0u; by < 2u; by++) {
                for (alp_u32 bx = 0u; bx < 2u; bx++) {
                    for (alp_u32 r = 0u; r < 8u; r++) {
                        alp_u32 py = my + by * 8u + r;
                        if (py >= h) py = h - 1u;
                        for (alp_u32 c = 0u; c < 8u; c++) {
                            alp_u32 px = mx + bx * 8u + c;
                            if (px >= w) px = w - 1u;
                            blk[r * 8u + c] = (alp_i16)((alp_i32)y_plane[py * w + px] - 128);
                        }
                    }
                    alp_fdct_8x8_quant(blk, qt_y, zz);
                    alp_encode_block(&bw, zz, &prev_y, &dc_y, &ac_y);
                }
            }
            for (alp_u32 r = 0u; r < 8u; r++) {
                alp_u32 py = (my >> 1u) + r;
                if (py >= ch) py = ch - 1u;
                for (alp_u32 c = 0u; c < 8u; c++) {
                    alp_u32 px = (mx >> 1u) + c;
                    if (px >= cw) px = cw - 1u;
                    blk[r * 8u + c] = (alp_i16)((alp_i32)cb_plane[py * cw + px] - 128);
                }
            }
            alp_fdct_8x8_quant(blk, qt_c, zz);
            alp_encode_block(&bw, zz, &prev_cb, &dc_c, &ac_c);

            for (alp_u32 r = 0u; r < 8u; r++) {
                alp_u32 py = (my >> 1u) + r;
                if (py >= ch) py = ch - 1u;
                for (alp_u32 c = 0u; c < 8u; c++) {
                    alp_u32 px = (mx >> 1u) + c;
                    if (px >= cw) px = cw - 1u;
                    blk[r * 8u + c] = (alp_i16)((alp_i32)cr_plane[py * cw + px] - 128);
                }
            }
            alp_fdct_8x8_quant(blk, qt_c, zz);
            alp_encode_block(&bw, zz, &prev_cr, &dc_c, &ac_c);

            if (bw.overflow) return 0u;
        }
    }

    alp_bw_flush(&bw);
    alp_bw_byte(&bw, 0xFFu); alp_bw_byte(&bw, 0xD9u);
    return bw.overflow ? 0u : bw.pos;
}

static inline void alp_uyvy_to_420(const alp_u8 *uyvy, alp_u32 src_w, alp_u32 src_h, alp_u32 stride,
                                   alp_u8 *dst_y, alp_u8 *dst_cb, alp_u8 *dst_cr,
                                   alp_u32 dst_w, alp_u32 dst_h) {
    if (!uyvy || !dst_y || !dst_cb || !dst_cr || dst_w < 16u || dst_h < 16u) return;
    alp_u32 cw = dst_w >> 1u;
    for (alp_u32 y = 0u; y < dst_h; y++) {
        alp_u32 sy = (y * src_h) / dst_h;
        if (sy >= src_h) sy = src_h - 1u;
        const alp_u8 *row = uyvy + sy * stride;
        for (alp_u32 x = 0u; x < dst_w; x += 2u) {
            alp_u32 sx = ((x * src_w) / dst_w) & ~1u;
            if (sx + 1u >= src_w) sx = (src_w >= 2u) ? (src_w - 2u) : 0u;
            const alp_u8 *p = row + sx * 2u;
            dst_y[y * dst_w + x]      = p[1];
            dst_y[y * dst_w + x + 1u] = p[3];
            if ((y & 1u) == 0u) {
                alp_u32 ci = (y >> 1u) * cw + (x >> 1u);
                dst_cb[ci] = p[0];
                dst_cr[ci] = p[2];
            }
        }
    }
}

static inline void alp_synth_test_frame(alp_u8 *y, alp_u8 *cb, alp_u8 *cr,
                                        alp_u32 w, alp_u32 h, alp_u32 frame_idx) {
    alp_u32 cw = w >> 1u, ch = h >> 1u;
    for (alp_u32 r = 0u; r < h; r++) {
        for (alp_u32 c = 0u; c < w; c++) {
            alp_u32 v = ((c + frame_idx * 12u) * 200u) / w + 28u;
            y[r * w + c] = (alp_u8)(v & 0xFFu);
        }
    }
    for (alp_u32 r = 0u; r < ch; r++) {
        for (alp_u32 c = 0u; c < cw; c++) {
            cb[r * cw + c] = (alp_u8)(96u + ((r * 64u) / ch));
            cr[r * cw + c] = (alp_u8)(160u - ((c * 64u) / cw));
        }
    }
}

/* =========================================================================
 * 4. Authentic QuickTime `.MOV` Apple Live Photo Container Builder
 * ========================================================================= */
#define ALP_MOV_FTYP_SIZE       20u
#define ALP_MOV_MDAT_HDR_SIZE   8u
#define ALP_MOV_STILL_META_LEN  9u   /* [u32 9][u32 local_id=1][i8 0] */

static inline void alp_mov_write_ftyp_and_mdat_hdr(alp_u8 out28[28], alp_u32 mdat_payload_bytes) {
    alp_put_be32(out28 + 0u,  20u);
    alp_put_4cc (out28 + 4u,  'f','t','y','p');
    alp_put_4cc (out28 + 8u,  'q','t',' ',' ');
    alp_put_be32(out28 + 12u, 0u);
    alp_put_4cc (out28 + 16u, 'q','t',' ',' ');
    alp_put_be32(out28 + 20u, ALP_MOV_MDAT_HDR_SIZE + mdat_payload_bytes);
    alp_put_4cc (out28 + 24u, 'm','d','a','t');
}

static inline void alp_mov_write_still_meta_sample(alp_u8 out9[9]) {
    alp_put_be32(out9 + 0u, 9u);
    alp_put_be32(out9 + 4u, 1u);
    out9[8] = 0u;
}

static inline alp_u32 alp_box_end(alp_u8 *buf, alp_u32 start_pos, alp_u32 cur_pos) {
    alp_put_be32(buf + start_pos, cur_pos - start_pos);
    return cur_pos;
}

static inline alp_u32 alp_box_begin(alp_u8 *buf, alp_u32 pos, char a, char b, char c, char d) {
    alp_put_be32(buf + pos, 0u);
    alp_put_4cc (buf + pos + 4u, a, b, c, d);
    return pos + 8u;
}

static inline alp_u32 alp_put_zeros(alp_u8 *buf, alp_u32 pos, alp_u32 n) {
    for (alp_u32 i = 0u; i < n; i++) buf[pos + i] = 0u;
    return pos + n;
}

static inline alp_u32 alp_put_identity_matrix(alp_u8 *buf, alp_u32 pos) {
    pos = alp_put_zeros(buf, pos, 36u);
    alp_put_be32(buf + pos - 36u, 0x00010000u);
    alp_put_be32(buf + pos - 20u, 0x00010000u);
    alp_put_be32(buf + pos - 4u,  0x40000000u);
    return pos;
}

static inline alp_u32 alp_put_dinf(alp_u8 *buf, alp_u32 pos) {
    alp_u32 s_dinf = pos;
    pos = alp_box_begin(buf, pos, 'd','i','n','f');
    alp_u32 s_dref = pos;
    pos = alp_box_begin(buf, pos, 'd','r','e','f');
    alp_put_be32(buf + pos, 0u); pos += 4u;
    alp_put_be32(buf + pos, 1u); pos += 4u;
    alp_u32 s_url = pos;
    pos = alp_box_begin(buf, pos, 'u','r','l',' ');
    alp_put_be32(buf + pos, 1u); pos += 4u;
    pos = alp_box_end(buf, s_url,  pos);
    pos = alp_box_end(buf, s_dref, pos);
    pos = alp_box_end(buf, s_dinf, pos);
    return pos;
}

static inline alp_u32 alp_mov_build_moov(alp_u8 *out, alp_u32 cap,
                                         const alp_u32 *frame_sizes,
                                         const alp_u32 *frame_offsets,
                                         alp_u32 n_frames,
                                         alp_u32 still_idx,
                                         alp_u32 still_meta_offset,
                                         alp_u32 width, alp_u32 height,
                                         const char uuid36[37]) {
    if (!out || !frame_sizes || !frame_offsets || !uuid36 || n_frames == 0u || n_frames > ALP_RING_SLOTS) return 0u;
    if (still_idx >= n_frames) still_idx = n_frames / 2u;
    if (cap < 1200u + n_frames * 12u) return 0u;

    alp_u32 dur = n_frames * ALP_MOV_FRAME_DELTA;
    alp_u32 pos = 0u;
    alp_u32 s_moov = pos;
    pos = alp_box_begin(out, pos, 'm','o','o','v');

    /* 1. mvhd (108 B) */
    {
        alp_u32 s = pos;
        pos = alp_box_begin(out, pos, 'm','v','h','d');
        pos = alp_put_zeros(out, pos, 12u);
        alp_put_be32(out + pos, ALP_MOV_TIMESCALE); pos += 4u;
        alp_put_be32(out + pos, dur);               pos += 4u;
        alp_put_be32(out + pos, 0x00010000u);       pos += 4u;
        alp_put_be16(out + pos, 0x0100u);           pos += 2u;
        pos = alp_put_zeros(out, pos, 10u);
        pos = alp_put_identity_matrix(out, pos);
        pos = alp_put_zeros(out, pos, 24u);
        alp_put_be32(out + pos, 3u);                pos += 4u;
        pos = alp_box_end(out, s, pos);
    }

    /* 2. QuickTime moov->meta (NO version/flags before hdlr!) */
    {
        static const char k_cid[] = "com.apple.quicktime.content.identifier";
        alp_u32 s_meta = pos;
        pos = alp_box_begin(out, pos, 'm','e','t','a');

        alp_u32 s_hdlr = pos;
        pos = alp_box_begin(out, pos, 'h','d','l','r');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_4cc (out + pos, 'm','d','t','a'); pos += 4u;
        pos = alp_put_zeros(out, pos, 12u);
        out[pos++] = 0u;
        pos = alp_box_end(out, s_hdlr, pos);

        alp_u32 s_keys = pos;
        pos = alp_box_begin(out, pos, 'k','e','y','s');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 8u + 38u); pos += 4u;
        alp_put_4cc (out + pos, 'm','d','t','a'); pos += 4u;
        alp_copy(out + pos, k_cid, 38u); pos += 38u;
        pos = alp_box_end(out, s_keys, pos);

        alp_u32 s_ilst = pos;
        pos = alp_box_begin(out, pos, 'i','l','s','t');
        alp_u32 s_item = pos;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_u32 s_data = pos;
        pos = alp_box_begin(out, pos, 'd','a','t','a');
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_copy(out + pos, uuid36, ALP_UUID_LEN); pos += ALP_UUID_LEN;
        pos = alp_box_end(out, s_data, pos);
        pos = alp_box_end(out, s_item, pos);
        pos = alp_box_end(out, s_ilst, pos);

        pos = alp_box_end(out, s_meta, pos);
    }

    /* 3. Track 1: Motion-JPEG Video ('jpeg' 4CC) */
    {
        alp_u32 s_trak = pos;
        pos = alp_box_begin(out, pos, 't','r','a','k');

        alp_u32 s_tkhd = pos;
        pos = alp_box_begin(out, pos, 't','k','h','d');
        alp_put_be32(out + pos, 0x00000003u); pos += 4u;
        pos = alp_put_zeros(out, pos, 8u);
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, dur); pos += 4u;
        pos = alp_put_zeros(out, pos, 16u);
        pos = alp_put_identity_matrix(out, pos);
        alp_put_be32(out + pos, width  << 16u); pos += 4u;
        alp_put_be32(out + pos, height << 16u); pos += 4u;
        pos = alp_box_end(out, s_tkhd, pos);

        alp_u32 s_mdia = pos;
        pos = alp_box_begin(out, pos, 'm','d','i','a');

        alp_u32 s_mdhd = pos;
        pos = alp_box_begin(out, pos, 'm','d','h','d');
        pos = alp_put_zeros(out, pos, 12u);
        alp_put_be32(out + pos, ALP_MOV_TIMESCALE); pos += 4u;
        alp_put_be32(out + pos, dur); pos += 4u;
        alp_put_be32(out + pos, 0x55C40000u); pos += 4u;
        pos = alp_box_end(out, s_mdhd, pos);

        alp_u32 s_hdlr = pos;
        pos = alp_box_begin(out, pos, 'h','d','l','r');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_4cc (out + pos, 'm','h','l','r'); pos += 4u;
        alp_put_4cc (out + pos, 'v','i','d','e'); pos += 4u;
        pos = alp_put_zeros(out, pos, 12u);
        static const char vname[6] = "Video";
        alp_copy(out + pos, vname, 6u); pos += 6u;
        pos = alp_box_end(out, s_hdlr, pos);

        alp_u32 s_minf = pos;
        pos = alp_box_begin(out, pos, 'm','i','n','f');

        alp_u32 s_vmhd = pos;
        pos = alp_box_begin(out, pos, 'v','m','h','d');
        alp_put_be32(out + pos, 1u); pos += 4u;
        pos = alp_put_zeros(out, pos, 8u);
        pos = alp_box_end(out, s_vmhd, pos);

        pos = alp_put_dinf(out, pos);

        alp_u32 s_stbl = pos;
        pos = alp_box_begin(out, pos, 's','t','b','l');

        alp_u32 s_stsd = pos;
        pos = alp_box_begin(out, pos, 's','t','s','d');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_u32 s_jpeg = pos;
        pos = alp_box_begin(out, pos, 'j','p','e','g');
        pos = alp_put_zeros(out, pos, 6u);
        alp_put_be16(out + pos, 1u); pos += 2u;
        pos = alp_put_zeros(out, pos, 16u);
        alp_put_be16(out + pos, (alp_u16)width);  pos += 2u;
        alp_put_be16(out + pos, (alp_u16)height); pos += 2u;
        alp_put_be32(out + pos, 0x00480000u); pos += 4u;
        alp_put_be32(out + pos, 0x00480000u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be16(out + pos, 1u); pos += 2u;
        pos = alp_put_zeros(out, pos, 32u);
        out[pos - 32u] = 12u;
        static const char cname[13] = "Photo - JPEG";
        alp_copy(out + pos - 31u, cname, 12u);
        alp_put_be16(out + pos, 24u);     pos += 2u;
        alp_put_be16(out + pos, 0xFFFFu); pos += 2u;
        pos = alp_box_end(out, s_jpeg, pos);
        pos = alp_box_end(out, s_stsd, pos);

        alp_u32 s_stts = pos;
        pos = alp_box_begin(out, pos, 's','t','t','s');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, n_frames); pos += 4u;
        alp_put_be32(out + pos, ALP_MOV_FRAME_DELTA); pos += 4u;
        pos = alp_box_end(out, s_stts, pos);

        alp_u32 s_stsc = pos;
        pos = alp_box_begin(out, pos, 's','t','s','c');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        pos = alp_box_end(out, s_stsc, pos);

        alp_u32 s_stsz = pos;
        pos = alp_box_begin(out, pos, 's','t','s','z');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, n_frames); pos += 4u;
        for (alp_u32 i = 0u; i < n_frames; i++) {
            alp_put_be32(out + pos, frame_sizes[i]); pos += 4u;
        }
        pos = alp_box_end(out, s_stsz, pos);

        alp_u32 s_stco = pos;
        pos = alp_box_begin(out, pos, 's','t','c','o');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, n_frames); pos += 4u;
        for (alp_u32 i = 0u; i < n_frames; i++) {
            alp_put_be32(out + pos, frame_offsets[i]); pos += 4u;
        }
        pos = alp_box_end(out, s_stco, pos);

        pos = alp_box_end(out, s_stbl, pos);
        pos = alp_box_end(out, s_minf, pos);
        pos = alp_box_end(out, s_mdia, pos);
        pos = alp_box_end(out, s_trak, pos);
    }

    /* 4. Track 2: Timed Metadata (`com.apple.quicktime.still-image-time`) */
    {
        static const char k_sit[] = "com.apple.quicktime.still-image-time";
        alp_u32 s_trak = pos;
        pos = alp_box_begin(out, pos, 't','r','a','k');

        alp_u32 s_tkhd = pos;
        pos = alp_box_begin(out, pos, 't','k','h','d');
        alp_put_be32(out + pos, 0x00000003u); pos += 4u;
        pos = alp_put_zeros(out, pos, 8u);
        alp_put_be32(out + pos, 2u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, dur); pos += 4u;
        pos = alp_put_zeros(out, pos, 16u);
        pos = alp_put_identity_matrix(out, pos);
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        pos = alp_box_end(out, s_tkhd, pos);

        alp_u32 s_mdia = pos;
        pos = alp_box_begin(out, pos, 'm','d','i','a');

        alp_u32 s_mdhd = pos;
        pos = alp_box_begin(out, pos, 'm','d','h','d');
        pos = alp_put_zeros(out, pos, 12u);
        alp_put_be32(out + pos, ALP_MOV_TIMESCALE); pos += 4u;
        alp_put_be32(out + pos, dur); pos += 4u;
        alp_put_be32(out + pos, 0x55C40000u); pos += 4u;
        pos = alp_box_end(out, s_mdhd, pos);

        alp_u32 s_hdlr = pos;
        pos = alp_box_begin(out, pos, 'h','d','l','r');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_4cc (out + pos, 'm','h','l','r'); pos += 4u;
        alp_put_4cc (out + pos, 'm','e','t','a'); pos += 4u;
        pos = alp_put_zeros(out, pos, 12u);
        static const char mname[6] = "Meta ";
        alp_copy(out + pos, mname, 6u); pos += 6u;
        pos = alp_box_end(out, s_hdlr, pos);

        alp_u32 s_minf = pos;
        pos = alp_box_begin(out, pos, 'm','i','n','f');

        alp_u32 s_nmhd = pos;
        pos = alp_box_begin(out, pos, 'n','m','h','d');
        alp_put_be32(out + pos, 0u); pos += 4u;
        pos = alp_box_end(out, s_nmhd, pos);

        pos = alp_put_dinf(out, pos);

        alp_u32 s_stbl = pos;
        pos = alp_box_begin(out, pos, 's','t','b','l');

        alp_u32 s_stsd = pos;
        pos = alp_box_begin(out, pos, 's','t','s','d');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_u32 s_mebx = pos;
        pos = alp_box_begin(out, pos, 'm','e','b','x');
        pos = alp_put_zeros(out, pos, 6u);
        alp_put_be16(out + pos, 1u); pos += 2u;
        alp_u32 s_kdecl = pos;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_u32 s_keyd = pos;
        pos = alp_box_begin(out, pos, 'k','e','y','d');
        alp_put_4cc(out + pos, 'm','d','t','a'); pos += 4u;
        alp_copy(out + pos, k_sit, 36u); pos += 36u;
        pos = alp_box_end(out, s_keyd, pos);
        alp_u32 s_datd = pos;
        pos = alp_box_begin(out, pos, 'd','a','t','d');
        alp_put_be32(out + pos, 0u);          pos += 4u;
        alp_put_be32(out + pos, 0x00000041u); pos += 4u;
        pos = alp_box_end(out, s_datd, pos);
        pos = alp_box_end(out, s_kdecl, pos);
        pos = alp_box_end(out, s_mebx, pos);
        pos = alp_box_end(out, s_stsd, pos);

        alp_u32 m_deltas[3], m_sizes[3], m_offs[3], m_cnt = 0u;
        if (still_idx > 0u) {
            m_deltas[m_cnt] = still_idx * ALP_MOV_FRAME_DELTA;
            m_sizes[m_cnt]  = 0u;
            m_offs[m_cnt]   = still_meta_offset;
            m_cnt++;
        }
        m_deltas[m_cnt] = ALP_MOV_FRAME_DELTA;
        m_sizes[m_cnt]  = ALP_MOV_STILL_META_LEN;
        m_offs[m_cnt]   = still_meta_offset;
        m_cnt++;
        if (still_idx + 1u < n_frames) {
            m_deltas[m_cnt] = (n_frames - still_idx - 1u) * ALP_MOV_FRAME_DELTA;
            m_sizes[m_cnt]  = 0u;
            m_offs[m_cnt]   = still_meta_offset;
            m_cnt++;
        }

        alp_u32 s_stts = pos;
        pos = alp_box_begin(out, pos, 's','t','t','s');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, m_cnt); pos += 4u;
        for (alp_u32 i = 0u; i < m_cnt; i++) {
            alp_put_be32(out + pos, 1u);          pos += 4u;
            alp_put_be32(out + pos, m_deltas[i]); pos += 4u;
        }
        pos = alp_box_end(out, s_stts, pos);

        alp_u32 s_stsc = pos;
        pos = alp_box_begin(out, pos, 's','t','s','c');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        alp_put_be32(out + pos, 1u); pos += 4u;
        pos = alp_box_end(out, s_stsc, pos);

        alp_u32 s_stsz = pos;
        pos = alp_box_begin(out, pos, 's','t','s','z');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, m_cnt); pos += 4u;
        for (alp_u32 i = 0u; i < m_cnt; i++) {
            alp_put_be32(out + pos, m_sizes[i]); pos += 4u;
        }
        pos = alp_box_end(out, s_stsz, pos);

        alp_u32 s_stco = pos;
        pos = alp_box_begin(out, pos, 's','t','c','o');
        alp_put_be32(out + pos, 0u); pos += 4u;
        alp_put_be32(out + pos, m_cnt); pos += 4u;
        for (alp_u32 i = 0u; i < m_cnt; i++) {
            alp_put_be32(out + pos, m_offs[i]); pos += 4u;
        }
        pos = alp_box_end(out, s_stco, pos);

        pos = alp_box_end(out, s_stbl, pos);
        pos = alp_box_end(out, s_minf, pos);
        pos = alp_box_end(out, s_mdia, pos);
        pos = alp_box_end(out, s_trak, pos);
    }

    pos = alp_box_end(out, s_moov, pos);
    return (pos <= cap) ? pos : 0u;
}

/* =========================================================================
 * 5. Apple Live Photo JPEG APP1 Builders & Lossless EXIF-Preserving Parser
 * ========================================================================= */
static inline alp_u32 alp_build_apple_xmp_app1(alp_u8 *out, alp_u32 cap, const char uuid36[37]) {
    if (!out || !uuid36 || cap < 300u) return 0u;
    static const char xmp_ns[]  = "http://ns.adobe.com/xap/1.0/";
    static const char xmp_pre[] =
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"
        "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\" xmlns:Apple=\"http://ns.apple.com/livephoto/1.0/\" "
        "Apple:ContentIdentifier=\"";
    static const char xmp_suf[] = "\"/></rdf:RDF></x:xmpmeta>";

    alp_u32 ns_len  = alp_strlen(xmp_ns) + 1u;
    alp_u32 pre_len = alp_strlen(xmp_pre);
    alp_u32 suf_len = alp_strlen(xmp_suf);
    alp_u32 xmp_pay = ns_len + pre_len + ALP_UUID_LEN + suf_len;
    if (4u + xmp_pay > cap) return 0u;

    alp_u32 pos = 0u;
    out[pos++] = 0xFFu; out[pos++] = 0xE1u;
    alp_put_be16(out + pos, (alp_u16)(2u + xmp_pay)); pos += 2u;
    alp_copy(out + pos, xmp_ns,  ns_len);       pos += ns_len;
    alp_copy(out + pos, xmp_pre, pre_len);      pos += pre_len;
    alp_copy(out + pos, uuid36,  ALP_UUID_LEN); pos += ALP_UUID_LEN;
    alp_copy(out + pos, xmp_suf, suf_len);      pos += suf_len;
    return pos;
}

static inline alp_u32 alp_build_apple_jpg_app1_pair(alp_u8 *out, alp_u32 cap, const char uuid36[37]) {
    if (!out || !uuid36 || cap < 512u) return 0u;
    alp_u32 pos = 0u;

    alp_u32 exif_tiff_len = 0xA8u;
    alp_u16 exif_seg_len  = (alp_u16)(2u + 6u + exif_tiff_len);
    out[pos++] = 0xFFu; out[pos++] = 0xE1u;
    alp_put_be16(out + pos, exif_seg_len); pos += 2u;
    out[pos++] = 'E'; out[pos++] = 'x'; out[pos++] = 'i'; out[pos++] = 'f'; out[pos++] = 0u; out[pos++] = 0u;

    alp_u8 *t = out + pos;
    alp_zero(t, exif_tiff_len);
    t[0] = 'M'; t[1] = 'M';
    alp_put_be16(t + 2u, 42u);
    alp_put_be32(t + 4u, 8u);
    alp_put_be16(t + 0x08u, 3u);
    alp_put_be16(t + 0x0Au, 0x010Fu); alp_put_be16(t + 0x0Cu, 2u);
    alp_put_be32(t + 0x0Eu, 5u);      alp_put_be32(t + 0x12u, 0x32u);
    alp_put_be16(t + 0x16u, 0x0110u); alp_put_be16(t + 0x18u, 2u);
    alp_put_be32(t + 0x1Au, 10u);     alp_put_be32(t + 0x1Eu, 0x38u);
    alp_put_be16(t + 0x22u, 0x8769u); alp_put_be16(t + 0x24u, 4u);
    alp_put_be32(t + 0x26u, 1u);      alp_put_be32(t + 0x2Au, 0x44u);
    alp_put_be32(t + 0x2Eu, 0u);
    static const char s_mk[5]  = "SONY";
    static const char s_md[10] = "ILCE-7CM2";
    alp_copy(t + 0x32u, s_mk, 5u);
    alp_copy(t + 0x38u, s_md, 10u);
    alp_put_be16(t + 0x44u, 2u);
    alp_put_be16(t + 0x46u, 0x9000u); alp_put_be16(t + 0x48u, 7u);
    alp_put_be32(t + 0x4Au, 4u);
    t[0x4Eu] = '0'; t[0x4Fu] = '2'; t[0x50u] = '3'; t[0x51u] = '2';
    alp_put_be16(t + 0x52u, 0x927Cu); alp_put_be16(t + 0x54u, 7u);
    alp_put_be32(t + 0x56u, 70u);     alp_put_be32(t + 0x5Au, 0x62u);
    alp_put_be32(t + 0x5Eu, 0u);

    alp_u8 *mn = t + 0x62u;
    static const alp_u8 apple_hdr[14] = {
        'A','p','p','l','e',' ','i','O','S',0x00, 0x00,0x01, 'M','M'
    };
    alp_copy(mn, apple_hdr, 14u);
    alp_put_be16(mn + 14u, 1u);
    alp_put_be16(mn + 16u, 0x0011u);
    alp_put_be16(mn + 18u, 2u);
    alp_put_be32(mn + 20u, 37u);
    alp_put_be32(mn + 24u, 32u);
    alp_put_be32(mn + 28u, 0u);
    alp_copy(mn + 32u, uuid36, ALP_UUID_LEN);
    mn[68] = 0u;
    mn[69] = 0u;
    pos += exif_tiff_len;

    alp_u32 xlen = alp_build_apple_xmp_app1(out + pos, cap - pos, uuid36);
    if (xlen == 0u) return 0u;
    return pos + xlen;
}

/* Classify an APP1 payload prefix (needs at most 29 bytes of payload after FF E1 <len>):
 *   returns 1 = EXIF ("Exif\0\0"), 2 = XMP ("http://ns.adobe.com/xap/1.0/\0"), 0 = other. */
static inline alp_u32 alp_classify_app1_prefix(const alp_u8 *pay, alp_u32 plen) {
    if (!pay) return 0u;
    if (plen >= 6u && pay[0]=='E' && pay[1]=='x' && pay[2]=='i' &&
        pay[3]=='f' && pay[4]==0u && pay[5]==0u) {
        return 1u;
    }
    static const char xmp_sig[29] = "http://ns.adobe.com/xap/1.0/";
    if (plen >= 29u) {
        int eq = 1;
        for (alp_u32 i = 0u; i < 29u; i++) {
            if (pay[i] != (alp_u8)xmp_sig[i]) { eq = 0; break; }
        }
        if (eq) return 2u;
    }
    return 0u;
}

/* Lossless in-memory JPEG Apple Live Photo injector (preserves ALL original Sony APP0 + APP1 Exif
 * up to full 65,535 B JPEG segment limit with ZERO duplicate APP1 Exif!):
 *   - If source already contains APP1 Exif: preserves it 100% verbatim and injects ONLY APP1 XMP!
 *   - If source has NO APP1 Exif: injects BOTH Apple MakerNote APP1 Exif (0x0011) + APP1 XMP! */
static inline alp_u32 alp_jpeg_inject_preserving_exif(const alp_u8 *src, alp_u32 src_len,
                                                      const char uuid36[37],
                                                      alp_u8 *dst, alp_u32 dst_cap) {
    if (!src || !dst || !uuid36 || src_len < 4u || src[0] != 0xFFu || src[1] != 0xD8u) return 0u;
    alp_u32 wp = 0u;
    if (2u > dst_cap) return 0u;
    dst[wp++] = 0xFFu; dst[wp++] = 0xD8u;

    alp_u32 rp = 2u;
    int saw_exif = 0;
    while (rp + 4u <= src_len && src[rp] == 0xFFu) {
        alp_u8 mk = src[rp + 1u];
        if (mk == 0xDAu || mk == 0xD9u) break;
        if (mk == 0x00u || mk == 0x01u || (mk >= 0xD0u && mk <= 0xD8u)) { rp += 2u; continue; }
        alp_u16 seglen = alp_get_be16(src + rp + 2u);
        if (seglen < 2u || rp + 2u + (alp_u32)seglen > src_len) break;
        alp_u32 seg_total = 2u + (alp_u32)seglen;
        if (mk == 0xE0u) {
            /* Preserve APP0 JFIF verbatim */
            if (wp + seg_total > dst_cap) return 0u;
            alp_copy(dst + wp, src + rp, seg_total);
            wp += seg_total;
            rp += seg_total;
            continue;
        }
        if (mk == 0xE1u) {
            alp_u32 kind = alp_classify_app1_prefix(src + rp + 4u, (alp_u32)seglen - 2u);
            if (kind == 1u) {
                /* Preserve Sony original APP1 Exif (up to 65,535 B) 100% intact! */
                if (wp + seg_total > dst_cap) return 0u;
                alp_copy(dst + wp, src + rp, seg_total);
                wp += seg_total;
                rp += seg_total;
                saw_exif = 1;
                continue;
            }
            if (kind == 2u) {
                /* Replace any prior XMP with fresh paired Apple Live Photo XMP */
                rp += seg_total;
                continue;
            }
        }
        break;
    }

    alp_u8 inj[ALP_HDR_BUF_CAP];
    alp_u32 inj_len = saw_exif
        ? alp_build_apple_xmp_app1(inj, ALP_HDR_BUF_CAP, uuid36)
        : alp_build_apple_jpg_app1_pair(inj, ALP_HDR_BUF_CAP, uuid36);
    if (inj_len == 0u || wp + inj_len > dst_cap) return 0u;
    alp_copy(dst + wp, inj, inj_len);
    wp += inj_len;

    alp_u32 rem = src_len - rp;
    if (wp + rem > dst_cap) return 0u;
    alp_copy(dst + wp, src + rp, rem);
    return wp + rem;
}

/* Kept for compatibility: finds offset past leading APP0 + APP1 Exif/XMP within provided buffer */
static inline alp_u32 alp_jpeg_find_body_offset(const alp_u8 *jpg, alp_u32 len) {
    if (!jpg || len < 4u || jpg[0] != 0xFFu || jpg[1] != 0xD8u) return 0u;
    alp_u32 p = 2u;
    while (p + 4u <= len && jpg[p] == 0xFFu) {
        alp_u8 mk = jpg[p + 1u];
        if (mk == 0xDAu || mk == 0xD9u) break;
        if (mk == 0x00u || mk == 0x01u || (mk >= 0xD0u && mk <= 0xD8u)) { p += 2u; continue; }
        alp_u16 seglen = alp_get_be16(jpg + p + 2u);
        if (seglen < 2u || p + 2u + (alp_u32)seglen > len) break;
        if (mk == 0xE0u || mk == 0xE1u) {
            p += 2u + (alp_u32)seglen;
            continue;
        }
        break;
    }
    return p;
}

/* Pure-integer PRC L1 LiveView descriptor parser (supports ALL 3 Ver. 2.01 RAM banks:
 *   Bank 1: 0x400000000..0x500000000 (Linux DRAM via /dev/mem PROT_READ)
 *   Bank 2: 0x500000000..0x57E000000 (CP DRAM 5G via RO sen_dma_transfer dir==0)
 *   Bank 3: 0x800000000..0x880000000 (CP DRAM 8G via RO sen_dma_transfer dir==0)) */
#define ALP_BANK_LINUX_DRAM    1u
#define ALP_BANK_CP_DRAM_5G    2u
#define ALP_BANK_CP_DRAM_8G    3u

typedef struct alp_prc_desc {
    alp_u64 y_phys;
    alp_u32 valid_w, valid_h, canvas_w, row_stride, cp_addr, bank;
} alp_prc_desc_t;

static inline alp_u32 alp_le16(const alp_u8 *p) { return (alp_u32)p[0] | ((alp_u32)p[1] << 8u); }
static inline alp_u32 alp_le32(const alp_u8 *p) {
    return (alp_u32)p[0] | ((alp_u32)p[1] << 8u) | ((alp_u32)p[2] << 16u) | ((alp_u32)p[3] << 24u);
}
static inline alp_u64 alp_le64(const alp_u8 *p) {
    return (alp_u64)alp_le32(p) | ((alp_u64)alp_le32(p + 4u) << 32u);
}

static inline int alp_parse_prc_lvl(const alp_u8 *lvl16, alp_prc_desc_t *out) {
    if (!lvl16 || !out) return 0;
    alp_u64 phys     = alp_le64(lvl16 + 0x00u);
    alp_u32 canvas_w = alp_le16(lvl16 + 0x08u);
    alp_u32 height   = alp_le16(lvl16 + 0x0Au);
    alp_u32 valid_w  = alp_le16(lvl16 + 0x0Cu);
    alp_u32 valid_h  = alp_le16(lvl16 + 0x0Eu);
    if (valid_w < 320u || valid_w > canvas_w || canvas_w > 384u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 120u || valid_h > height || height > 256u) return 0;
    if (phys == 0ULL || (phys & 0x3FULL) != 0ULL) return 0;
    alp_u32 stride = canvas_w * 2u;
    alp_u64 span   = (alp_u64)stride * (alp_u64)valid_h;
    alp_u32 cp_addr = 0u, bank = 0u;
    if (phys >= 0x400000000ULL && phys + span <= 0x500000000ULL) {
        cp_addr = 0u;
        bank = ALP_BANK_LINUX_DRAM;
    } else if (phys >= 0x500000000ULL && phys + span <= 0x57E000000ULL) {
        cp_addr = (alp_u32)(0x80000000ULL + (phys - 0x500000000ULL));
        bank = ALP_BANK_CP_DRAM_5G;
    } else if (phys >= 0x800000000ULL && phys + span <= 0x880000000ULL) {
        cp_addr = (alp_u32)(phys - 0x800000000ULL);
        bank = ALP_BANK_CP_DRAM_8G;
    } else {
        return 0;
    }
    out->y_phys = phys; out->valid_w = valid_w; out->valid_h = valid_h;
    out->canvas_w = canvas_w; out->row_stride = stride;
    out->cp_addr = cp_addr; out->bank = bank;
    return 1;
}

/* =========================================================================
 * 6. Rolling Ring, Toast Formatting & RO InfraInput Helpers
 * ========================================================================= */
static inline alp_u32 alp_pre_frames_for_mode(alp_u32 mode) {
    if (mode == ALP_ROW_10S_COMPACT) return ALP_PRE_FRAMES_10S;
    if (mode == ALP_ROW_15S_STD || mode == ALP_ROW_15S_HQ) return ALP_PRE_FRAMES_15S;
    return 0u;
}

static inline alp_u32 alp_post_frames_for_mode(alp_u32 mode) {
    if (mode == ALP_ROW_10S_COMPACT) return ALP_POST_FRAMES_10S;
    if (mode == ALP_ROW_15S_STD || mode == ALP_ROW_15S_HQ) return ALP_POST_FRAMES_15S;
    return 0u;
}

static inline alp_u32 alp_quality_for_mode(alp_u32 mode) {
    return (mode == ALP_ROW_15S_HQ) ? 85u : 72u;
}

static inline void alp_ring_reset(alp_scratch_t *sc) {
    if (!sc) return;
    sc->ring_head      = 0u;
    sc->ring_count     = 0u;
    sc->snap_count     = 0u;
    sc->snap_still_idx = 0u;
}

static inline alp_u32 alp_ring_push_encoded(alp_scratch_t *sc,
                                            const alp_u8 *y, const alp_u8 *cb, const alp_u8 *cr,
                                            alp_u32 w, alp_u32 h, alp_u32 quality, alp_u64 ts_ms) {
    if (!sc) return 0u;
    alp_u32 idx = sc->ring_head;
    alp_ring_slot_t *sl = &sc->ring[idx];
    alp_u32 jlen = alp_encode_mjpeg_frame(y, cb, cr, w, h, quality, sl->jpeg, ALP_FRAME_MAX_BYTES);
    if (jlen == 0u) return 0u;
    sl->len    = jlen;
    sl->width  = w;
    sl->height = h;
    sl->seq    = ++sc->frame_seq;
    sl->ts_ms  = ts_ms;
    sc->ring_head = (idx + 1u) % ALP_RING_SLOTS;
    if (sc->ring_count < ALP_RING_SLOTS) sc->ring_count++;
    return jlen;
}

static inline alp_u32 alp_ring_collect_ordered(alp_scratch_t *sc, alp_u32 want_total, alp_u32 post_taken) {
    if (!sc || sc->ring_count == 0u) return 0u;
    alp_u32 take = sc->ring_count;
    if (want_total > 0u && take > want_total) take = want_total;
    if (take > ALP_RING_SLOTS) take = ALP_RING_SLOTS;
    alp_u32 start = (sc->ring_head + ALP_RING_SLOTS - take) % ALP_RING_SLOTS;
    for (alp_u32 i = 0u; i < take; i++) {
        sc->snap_order[i] = (start + i) % ALP_RING_SLOTS;
    }
    sc->snap_count  = take;
    sc->snap_width  = sc->ring[sc->snap_order[0]].width;
    sc->snap_height = sc->ring[sc->snap_order[0]].height;
    if (post_taken >= take) sc->snap_still_idx = 0u;
    else                    sc->snap_still_idx = take - 1u - post_taken;
    return take;
}

static inline void alp_format_saved_toast(char out[48], alp_u32 seq) {
    static const char pfx[] = "LIVE PHOTO \xc2\xb7 SAVED 100LIVE_/LIVE";
    alp_u32 p = 0u;
    for (alp_u32 i = 0u; pfx[i] && p < 40u; i++) out[p++] = pfx[i];
    alp_u32 n = (seq == 0u) ? 1u : (((seq - 1u) % 9999u) + 1u);
    out[p++] = (char)('0' + ((n / 1000u) % 10u));
    out[p++] = (char)('0' + ((n / 100u)  % 10u));
    out[p++] = (char)('0' + ((n / 10u)   % 10u));
    out[p++] = (char)('0' + (n % 10u));
    out[p] = '\0';
}

static inline void alp_format_play_toast(char out[48], alp_u32 seq) {
    static const char pfx[] = "LIVE PHOTO \xc2\xb7 PLAY 100LIVE_/LIVE";
    alp_u32 p = 0u;
    for (alp_u32 i = 0u; pfx[i] && p < 40u; i++) out[p++] = pfx[i];
    alp_u32 n = (seq == 0u) ? 1u : (((seq - 1u) % 9999u) + 1u);
    out[p++] = (char)('0' + ((n / 1000u) % 10u));
    out[p++] = (char)('0' + ((n / 100u)  % 10u));
    out[p++] = (char)('0' + ((n / 10u)   % 10u));
    out[p++] = (char)('0' + (n % 10u));
    out[p] = '\0';
}

static inline int alp_infra_key_held_ro(alp_u64 cfg_tbl, alp_u32 n_keys, alp_u64 cache_tbl, alp_u32 key_code) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0;
    alp_i32 lo = 0, hi = (alp_i32)n_keys - 1;
    while (lo <= hi) {
        alp_i32 mid = lo + ((hi - lo) >> 1);
        alp_u32 kc = *(const volatile alp_u32 *)(cfg_tbl + (alp_u64)(alp_u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            alp_u32 st = *(const volatile alp_u32 *)(cache_tbl + (alp_u64)(alp_u32)mid * 0x2CULL + 0x08ULL);
            return (((st + 0x80000004u) > 3u) && st == 1u) ? 1 : 0;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

#include "natv_card_bus.h"

/* =========================================================================
 * 7. Wave 41 NATV Passive Corner Pill Helpers (<= 19 pure 7-bit ASCII chars)
 * ========================================================================= */
static inline int alp_mode_is_armed(alp_u32 mode) {
    return (mode == ALP_ROW_15S_STD || mode == ALP_ROW_10S_COMPACT || mode == ALP_ROW_15S_HQ) ? 1 : 0;
}

static inline void alp_format_natv_pill(char out[NATV_PILL_TEXT_CAP],
                                        alp_u32 mode,
                                        alp_u32 phase) {
    if (!out) return;
    out[0] = '\0';
    static const char s_pills_z[] =
        "LIVE 3S\0"
        "LIVE 2S\0"
        "LIVE 3S HQ\0"
        "LIVE 3S SAVE\0"
        "LIVE 2S SAVE\0"
        "LIVE 3S HQ SAVE\0"
        "LIVE PLAY\0";
    alp_u32 idx = 99u;
    if (phase == ALP_PHASE_SAVING) {
        if (mode == ALP_ROW_10S_COMPACT)      idx = 4u;
        else if (mode == ALP_ROW_15S_HQ)      idx = 5u;
        else                                  idx = 3u;
    } else if (phase == ALP_PHASE_PREVIEW) {
        idx = 6u;
    } else if (mode == ALP_ROW_15S_STD) {
        idx = 0u;
    } else if (mode == ALP_ROW_10S_COMPACT) {
        idx = 1u;
    } else if (mode == ALP_ROW_15S_HQ) {
        idx = 2u;
    }
    if (idx < 7u) {
        natv_copy_str(out, NATV_PILL_TEXT_CAP, alp_zstr_nth(s_pills_z, idx));
    }
}

static inline natv_u32 alp_natv_publish_armed(alp_u64 appfw_base, alp_u32 mode) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    if (!alp_mode_is_armed(mode)) {
        (void)natv_clear_pill(bus, NATV_SRC_LIVE_PHOTO);
        (void)natv_clear_card(bus, NATV_SRC_LIVE_PHOTO);
        return 0u;
    }
    char text[NATV_PILL_TEXT_CAP];
    alp_format_natv_pill(text, mode, ALP_PHASE_BUFFERING);
    return natv_publish_pill(bus, NATV_SRC_LIVE_PHOTO, NATV_ACCENT_TEAL,
                             NATV_PF_SHOW_REC, 0u, 0u, text);
}

static inline natv_u32 alp_natv_publish_saving(alp_u64 appfw_base, alp_u32 mode,
                                               alp_u32 prog_cur, alp_u32 prog_max) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    char text[NATV_PILL_TEXT_CAP];
    alp_format_natv_pill(text, mode, ALP_PHASE_SAVING);
    if (prog_max == 0u) prog_max = 100u;
    if (prog_cur > prog_max) prog_cur = prog_max;
    return natv_publish_pill(bus, NATV_SRC_LIVE_PHOTO, NATV_ACCENT_GOLD,
                             NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG,
                             prog_cur, prog_max, text);
}

static inline natv_u32 alp_natv_publish_preview(alp_u64 appfw_base,
                                                alp_u32 frame_cur, alp_u32 frame_total) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    char text[NATV_PILL_TEXT_CAP];
    alp_format_natv_pill(text, ALP_ROW_PLAY_LAST, ALP_PHASE_PREVIEW);
    if (frame_total == 0u) frame_total = 1u;
    if (frame_cur > frame_total) frame_cur = frame_total;
    return natv_publish_pill(bus, NATV_SRC_LIVE_PHOTO, NATV_ACCENT_CYAN,
                             NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG,
                             frame_cur, frame_total, text);
}

static inline void alp_natv_clear_all(alp_u64 appfw_base) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return;
    (void)natv_clear_pill(bus, NATV_SRC_LIVE_PHOTO);
    (void)natv_clear_card(bus, NATV_SRC_LIVE_PHOTO);
}

static inline void alp_natv_restore_or_clear(alp_u64 appfw_base, alp_u32 mode, alp_u32 shutdown) {
    if (shutdown == 0u && alp_mode_is_armed(mode)) {
        (void)alp_natv_publish_armed(appfw_base, mode);
    } else {
        alp_natv_clear_all(appfw_base);
    }
}

#endif /* APPLE_LIVE_PHOTO_CORE_H */
