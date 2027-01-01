/*
 * cache_rec_core.h — Pure Freestanding Integer Core for Wave 50 Track 50A:
 *                    In-Camera Video Pre-Record ("Cache Rec", 3s / 5s / 10s Rolling Buffer)
 *                    (`cache_rec_c2_v1`, Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * 100% pure integer, freestanding C11:
 *   - 0 floating-point, 0 libc, 0 heap, 0 ADRP, 0 ARMv8.1 LSE, 0 NVRAM, 0 NAND, 0 B RX cave
 *   - 0 R_AARCH64_ABS64 / Section 1B internal ASCII string pointer tables
 *   - Bounded <= 24 MiB lazy anonymous mmap rolling ring (actual ~18.1 MiB; 0 B live on Off/L38!)
 *   - 24 fps MJPEG (640x360 16:9 / 480x320 3:2 L0 preferred, 320x184 / 320x216 L1 fallback)
 *   - Synchronized 48 kHz 16-bit stereo PCM audio ring (exact 2000 samples/frame @ 24/1 or
 *     2002 samples/frame @ 24000/1001; read-only BTAB tap with exact-length silence fallback)
 *   - Authentic QuickTime .MOV container writer:
 *       * `ftyp qt  `
 *       * `mdat` (interleaved [Video_i][Audio_i] + 4-byte SMPTE `tmcd` start frame number)
 *       * `moov` -> `mvhd` + Video `trak` (`jpeg` 4CC + `tref`/`tmcd` link) +
 *         Audio `trak` (`sowt` 48 kHz 16-bit stereo PCM, stsz sample_size=4) +
 *         Timecode `trak` (`tmcd` SMPTE start TC rewound by pre-roll duration)
 *   - Strict 0-NAND Ver. 2.01 `libInfraFsys.so` SD card layer (`DCIM/103PREC/PREC_####.MOV`,
 *     atomic `.TMP -> basename` rename, <= 3 concurrent FDs, Fsys_FlushVolume)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef WAVE50_CACHE_REC_CORE_H
#define WAVE50_CACHE_REC_CORE_H

#if (defined(_WIN32) || defined(__x86_64__)) && !defined(HOST_TEST)
#define HOST_TEST 1
#include "fsys_sd_common.h"
#undef HOST_TEST
#else
#include "fsys_sd_common.h"
#endif

typedef unsigned char      crec_u8;
typedef signed char        crec_i8;
typedef unsigned short     crec_u16;
typedef signed short       crec_i16;
typedef unsigned int       crec_u32;
typedef int                crec_i32;
#ifndef HOST_TEST
typedef unsigned long      crec_u64;
typedef long               crec_i64;
#else
typedef unsigned long long crec_u64;
typedef long long          crec_i64;
#endif

/* =========================================================================
 * 1. Module Identity, Exclusive Menu & Peer Bus Constants
 * ========================================================================= */
#define CREC_MAGIC               0x43524543u /* 'CREC' */
#define CREC_VERSION             1u
#define CREC_NROWS               6u

/* Exclusive Wave 50 Track 50A NATV / UXMB Source ID (defined locally — 0 natv_card_bus.h edits!) */
#define CREC_NATV_SRC_ID         62u
#define CREC_UX_SRC_ID           62u

/* Radio-list row modes (Donor Leaf 0x05A8D7F8 didx=0x00C0, Container cid=189 Tab 2 G01 [1]) */
#define CREC_ROW_OFF             0u /* Off (mmap_live == 0, 0 threads, 0 overhead) */
#define CREC_ROW_3S              1u /* Pre-Rec 3s (Auto REC):  72 frames @ 24 fps */
#define CREC_ROW_5S              2u /* Pre-Rec 5s (Auto REC): 120 frames @ 24 fps */
#define CREC_ROW_10S             3u /* Pre-Rec 10s (Auto REC): 240 frames @ 24 fps */
#define CREC_ROW_SAVE_NOW        4u /* Save Pre-Roll Now (one-shot instant manual dump) */
#define CREC_ROW_REVIEW          5u /* Review Last Pre-Rec (native on-camera .MOV / RAM player!) */
#define CREC_ROW_SELFTEST        5u /* Legacy alias for host test compatibility */

/* Error codes */
#define CREC_OK                  0u
#define CREC_ERR_NO_SD           1u /* Fail closed: no removable SD drive */
#define CREC_ERR_MMAP            2u /* Lazy scratch anon mmap failed */
#define CREC_ERR_IO              3u /* Fsys write / flush / rename failed */
#define CREC_ERR_FD_LIMIT        4u /* Hard <= 3 concurrent FDs cap hit */
#define CREC_ERR_PREEMPT         5u /* 0 ms Playback / Menu preemption */
#define CREC_ERR_EMPTY_RING      6u /* Rolling ring has 0 frames */
#define CREC_ERR_MOOV            7u /* QuickTime moov assembly failed */
#define CREC_ERR_ENCODE          8u /* MJPEG frame encode failed */

/* Runtime engine phases */
#define CREC_PHASE_IDLE          0u
#define CREC_PHASE_ROLLING       1u
#define CREC_PHASE_REC_YIELD     2u /* Snapshot frozen in RAM; yielding DMA & SD to Sony 4K REC */
#define CREC_PHASE_FLUSHING      3u /* Atomic streaming flush to DCIM/103PREC/PREC_####.MOV */
#define CREC_PHASE_REVIEW        4u /* Native in-camera .MOV / RAM clip review player */

/* Hard resource & geometry ceilings (strictly <= 24 MiB anon mmap, <= 3 concurrent FDs!) */
#define CREC_FPS_NOMINAL         24u
#define CREC_TIMESCALE           24000u
#define CREC_DELTA_24P           1000u       /* 24000 / 1000 = 24.000 fps exact */
#define CREC_DELTA_23976         1001u       /* 24000 / 1001 = 23.976024 fps exact */
#define CREC_AUDIO_RATE          48000u
#define CREC_AUDIO_CH            2u
#define CREC_AUDIO_BITS          16u
#define CREC_AUDIO_FRAME_BYTES   4u          /* 2 ch * 16-bit s16le */
#define CREC_AUDIO_SPF_24P       2000u       /* 48000 / 24 = 2000 stereo frames/video frame exact */
#define CREC_AUDIO_SPF_23976     2002u       /* 48000 * 1001 / 24000 = 2002 stereo frames exact */
#define CREC_AUDIO_SPF_MAX       2002u
#define CREC_AUDIO_SLOT_SAMPLES  (CREC_AUDIO_SPF_MAX * CREC_AUDIO_CH) /* 4,004 int16_t = 8,008 B */
#define CREC_AUDIO_FIFO_FRAMES   8192u       /* 32 KiB stereo PCM capture FIFO (~170 ms) */

#define CREC_FRAMES_3S           72u         /*  3.000 s @ 24 fps */
#define CREC_FRAMES_5S           120u        /*  5.000 s @ 24 fps */
#define CREC_FRAMES_10S          240u        /* 10.000 s @ 24 fps */
#define CREC_RING_SLOTS          240u        /* Max 10.0 s @ 24 fps */
#define CREC_FRAME_MAX_BYTES     65536u      /* 64 KiB max per MJPEG frame */
#define CREC_IO_CHUNK_BYTES      32768u      /* <= 32 KiB SD write & DMA strip buffer */
#define CREC_MOOV_BUF_CAP        16384u      /* >= 16 KiB for 240 video + 240 audio + tmcd */
#define CREC_MAX_OPEN_FDS        3u
#define CREC_FSYS_FIND_CTX_LEN   0xC80u      /* 3,200 B > Ver. 2.01 0xC28 B Fsys_FindFirst memset! */

/* Maximum LiveView capture geometry: 640x360 (16:9) or 480x320 (3:2) L0; 320x184 / 320x216 L1 */
#define CREC_LV_MAX_W            640u
#define CREC_LV_MAX_H            360u
#define CREC_LV_Y_CAP            (CREC_LV_MAX_W * CREC_LV_MAX_H)               /* 230,400 B */
#define CREC_LV_C_CAP            ((CREC_LV_MAX_W / 2u) * (CREC_LV_MAX_H / 2u)) /*  57,600 B */
#define CREC_JPEG_QUALITY_STD    86u
#define CREC_JPEG_QUALITY_FALLBK 52u

/* Ver. 2.01 InfraInput REC button codes & LiveView Screen ID bitmasks */
#define CREC_PHY_KEY_LEFT        0x00000015u
#define CREC_PHY_KEY_MENU        0x000001ABu
#define CREC_PHY_KEY_ENTER       0x000001ACu
#define CREC_PHY_KEY_RIGHT       0x000001AFu
#define CREC_PHY_KEY_REC         0x000001F0u
#define CREC_PHY_KEY_S1          0x000001F1u
#define CREC_PHY_KEY_PLAY        0x000001F7u
#define CREC_PHY_KEY_DELETE      0x000001F8u
#define CREC_PHY_KEY_C2          0x000070E7u
#define CREC_PHY_KEY_VG_REC      0x000071D3u
#define CREC_PHY_KEY_REC_TRIG    0x000071A4u
#define CREC_REV_MAX_W           320u
#define CREC_REV_MAX_H           240u
#define CREC_REV_FB_PX           (CREC_REV_MAX_W * CREC_REV_MAX_H)
#define CREC_LCD_SID_MASK        0x00805A2Du
#define CREC_EVF_SID_MASK        0x01002412u
#define CREC_LIBOBJ_BMP_MAGIC    0x00ABCDEFu
#define CREC_SAFE_Y_MIN          42u   /* 0 px on Sony top status bar y < 42 */
#define CREC_SAFE_Y_MAX          431u  /* 0 px on Sony bottom exposure bar y >= 432! */
#define CREC_TOAST_MS            2800u /* Crisp 2.8 s UXMB toast on arm & save */

/* Ver. 2.01 DRAM physical bank IDs (matches screen_grab_c2_v1 & apple_live_photo_core.h) */
#define CREC_BANK_INVALID        0u
#define CREC_BANK_LINUX_DRAM     1u
#define CREC_BANK_CP_DRAM_5G     2u
#define CREC_BANK_CP_DRAM_8G     3u

/* QuickTime container fixed headers */
#define CREC_MOV_FTYP_SIZE       20u
#define CREC_MOV_MDAT_HDR_SIZE   8u
#define CREC_MOV_TMCD_SAMPLE_LEN 4u

/* SMPTE timecode struct (24 fps NDF) */
typedef struct crec_smpte_tc {
    crec_u8 hh;
    crec_u8 mm;
    crec_u8 ss;
    crec_u8 ff;
} crec_smpte_tc_t;

/* Lock-free peer telemetry exported at H.data + 0x0200 ('CREC' v1) */
#define CREC_PEER_TELEM_OFF      0x0200u
typedef struct crec_peer_telem {
    crec_u32 magic;              /* +0x00: 'CREC' */
    crec_u32 version;            /* +0x04: 1u */
    crec_u32 mode;               /* +0x08: CREC_ROW_* (armed mode 0..3) */
    crec_u32 phase;              /* +0x0c: CREC_PHASE_* */
    crec_u32 ring_count;         /* +0x10: frames currently buffered */
    crec_u32 ring_target;        /* +0x14: 72 / 120 / 240 */
    crec_u32 saved_seq;          /* +0x18: last PREC_#### number */
    crec_u32 saved_count;        /* +0x1c: total pre-roll clips saved */
    crec_u32 rec_triggers;       /* +0x20: total Movie REC rising-edge snapshots */
    crec_u32 audio_live;         /* +0x24: 1 if live BTAB PCM active, 0 if silence fallback */
    crec_u32 last_width;         /* +0x28: last captured frame width */
    crec_u32 last_height;        /* +0x2c: last captured frame height */
    crec_u32 err;                /* +0x30: CREC_ERR_* */
    crec_u32 mmap_live;          /* +0x34: 1 while scratch mapped, 0 when Off/L38 */
    crec_u32 reserved[2];        /* +0x38..+0x3f */
} crec_peer_telem_t;
_Static_assert(sizeof(crec_peer_telem_t) == 64u, "crec_peer_telem_t must be 64 B");

/* Per-slot metadata in the circular video+audio pre-record ring */
typedef struct crec_slot_meta {
    crec_u32 jpeg_len;
    crec_u32 width;
    crec_u32 height;
    crec_u32 seq;
    crec_u32 audio_frames;       /* exact 2000 (24p) or 2002 (23.976p) */
    crec_u32 audio_live;         /* 1 if populated from live audio tap, 0 if silence */
    crec_u64 ts_ms;
} crec_slot_meta_t;

/* Bounded <= 24 MiB lazy anonymous mmap scratch (~18.1 MiB actual; 0 B live when Off/L38!) */
typedef struct crec_scratch {
    /* Circular ring cursor & frozen snapshot descriptors */
    crec_u32         ring_head;
    crec_u32         ring_count;
    crec_u32         frame_seq;
    crec_u32         snap_count;
    crec_u32         snap_width;
    crec_u32         snap_height;
    crec_u32         snap_ntsc_23976;
    crec_u32         snap_audio_spf;
    crec_u32         snap_has_live_audio;
    crec_u32         snap_start_tc_frame;
    crec_u32         snap_order[CREC_RING_SLOTS];
    crec_u32         mov_v_sizes[CREC_RING_SLOTS];
    crec_u32         mov_v_offs[CREC_RING_SLOTS];
    crec_u32         mov_a_offs[CREC_RING_SLOTS];
    crec_u32         mov_v_durs_ms[CREC_RING_SLOTS];

    /* Stereo 48 kHz s16le capture FIFO fed by RO BTAB bridge (if loaded) */
    crec_u32         aud_fifo_rp;
    crec_u32         aud_fifo_wp;
    crec_u32         aud_bt_rp_cursor;
    crec_u32         aud_last_avcam_ticks;
    crec_u32         aud_bt_synced;
    crec_u32         aud_pad0;
    crec_i16         aud_fifo[CREC_AUDIO_FIFO_FRAMES * CREC_AUDIO_CH]; /* 32,768 B */

    /* Working planar YCbCr 4:2:0 frame buffers (up to 640x360) */
    crec_u8          lv_y[CREC_LV_Y_CAP];
    crec_u8          lv_cb[CREC_LV_C_CAP];
    crec_u8          lv_cr[CREC_LV_C_CAP];

    /* <= 32 KiB DMA strip & SD write buffer + 16 KiB QuickTime moov buffer */
    crec_u8          io_buf[CREC_IO_CHUNK_BYTES];
    crec_u8          moov_buf[CREC_MOOV_BUF_CAP];

    /* Strictly off-stack Ver. 2.01 Fsys_FindFirst ctx (0xC80 B > 0xC28 B!) */
    union {
        crec_u8      fsys_find_ctx[CREC_FSYS_FIND_CTX_LEN];
        crec_u8      dirent_buf[4096u];
    } dir_io;

    /* 240-slot synchronized Video MJPEG + 48 kHz Stereo PCM rolling ring */
    crec_slot_meta_t meta[CREC_RING_SLOTS];
    crec_u8          video_ring[CREC_RING_SLOTS][CREC_FRAME_MAX_BYTES];    /* 15,728,640 B */
    crec_i16         audio_ring[CREC_RING_SLOTS][CREC_AUDIO_SLOT_SAMPLES]; /*  1,921,920 B */

    /* Native in-camera .MOV / RAM clip review double-buffer (8-bit ABGR8888) & VFR index (~680 KiB) */
    crec_u32         rev_fb_idx;
    crec_u32         rev_w;
    crec_u32         rev_h;
    crec_u32         rev_frame;
    crec_u32         rev_total;
    crec_u32         rev_seq;
    crec_u32         rev_paused;
    crec_u32         rev_from_sd;
    crec_u32         rev_cur_ms;
    crec_u32         rev_tot_ms;
    crec_u32         rev_v_offs[CREC_RING_SLOTS];
    crec_u32         rev_v_sizes[CREC_RING_SLOTS];
    crec_u32         rev_v_durs_ms[CREC_RING_SLOTS];
    crec_u8          rev_jpg[CREC_FRAME_MAX_BYTES];
    crec_u32         rev_fb[2u][CREC_REV_FB_PX];
} crec_scratch_t;

_Static_assert(sizeof(crec_scratch_t) <= (24u * 1024u * 1024u),
               "crec_scratch_t MUST stay strictly <= 24 MiB!");

/* Ver. 2.01 PRC LiveView descriptor */
typedef struct crec_prc_desc {
    crec_u64 y_phys;
    crec_u32 valid_w;
    crec_u32 valid_h;
    crec_u32 canvas_w;
    crec_u32 row_stride;
    crec_u32 cp_addr;
    crec_u32 bank;
    crec_u32 level;
} crec_prc_desc_t;

/* =========================================================================
 * 2. Dedicated Cortex-A53 Integer NEON / Bit-Exact Scalar Kernel Declarations
 *    (Implemented in tools/src/cache_rec_neon.c — 0 FP-arith, 0 ADRP, 0 LSE!)
 * ========================================================================= */
#ifdef __cplusplus
extern "C" {
#endif

/* Convert one packed UYVY row to planar Y (and Cb/Cr when emit_chroma != 0).
 * Fast ARM64 NEON vld4_u8 path when src_w == dst_w; exact integer scaling otherwise. */
void crec_uyvy_row_to_420(const crec_u8 *uyvy_row, crec_u32 src_w, crec_u32 dst_w,
                          crec_u8 *dst_y, crec_u8 *dst_cb, crec_u8 *dst_cr,
                          crec_u32 emit_chroma);

/* Exact 8x8 Integer Loeffler 2D FDCT (output scaled by 8x, bit-exact NEON == Scalar!).
 * Input: 64 level-shifted samples in [-128..+127]. */
void crec_fdct_8x8_loeffler(crec_i32 data[64]);

/* Encode planar YCbCr 4:2:0 frame (16<=w<=640, 16<=h<=360) into Baseline ISO/IEC 10918-1 JPEG.
 * Returns JPEG byte length > 0 on success, or 0 on overflow/invalid args. */
crec_u32 crec_encode_mjpeg_frame(const crec_u8 *y_plane,
                                 const crec_u8 *cb_plane,
                                 const crec_u8 *cr_plane,
                                 crec_u32 w, crec_u32 h,
                                 crec_u32 quality,
                                 crec_u8 *out_buf, crec_u32 out_cap);

/* Pure-integer Baseline 4:2:0 MJPEG decoder -> 8-bit ABGR8888 review buffer (2:1 when w>320, 1:1 <=320).
 * Retains symbol name for CI parity; blitted with native 640x480 4x4 Bayer dithering!
 * 0 FP-arith, 0 ADRP, 0 LSE, 0 heap. Returns 1 on success with out_w & out_h, 0 on invalid JPEG. */
crec_u32 crec_decode_mjpeg_to_rgba4444(const crec_u8 *jpg, crec_u32 len,
                                       crec_u32 *out_fb, crec_u32 fb_cap_px,
                                       crec_u32 *out_w, crec_u32 *out_h);

#ifdef __cplusplus
}
#endif

/* =========================================================================
 * 3. Pure Freestanding Byte, Endian, String & Path Helpers (0 libc, 0 ABS64)
 * ========================================================================= */
static inline void crec_zero(void *dst, crec_u32 n) {
    crec_u8 *p = (crec_u8 *)dst;
    for (crec_u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline void crec_copy(void *dst, const void *src, crec_u32 n) {
    crec_u8 *d = (crec_u8 *)dst;
    const crec_u8 *s = (const crec_u8 *)src;
    for (crec_u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline crec_u32 crec_strlen(const char *s) {
    crec_u32 n = 0u;
    if (!s) return 0u;
    while (s[n] != '\0') n++;
    return n;
}

static inline const char *crec_zstr_nth(const char *pool, crec_u32 idx) {
    const char *p = pool;
    for (crec_u32 i = 0u; i < idx; i++) {
        while (*p != '\0') p++;
        p++;
    }
    return p;
}

static inline void crec_put_be16(crec_u8 *p, crec_u16 v) {
    p[0] = (crec_u8)(v >> 8u);
    p[1] = (crec_u8)(v & 0xFFu);
}

static inline void crec_put_be32(crec_u8 *p, crec_u32 v) {
    p[0] = (crec_u8)(v >> 24u);
    p[1] = (crec_u8)((v >> 16u) & 0xFFu);
    p[2] = (crec_u8)((v >> 8u) & 0xFFu);
    p[3] = (crec_u8)(v & 0xFFu);
}

static inline crec_u16 crec_get_be16(const crec_u8 *p) {
    return (crec_u16)(((crec_u16)p[0] << 8u) | (crec_u16)p[1]);
}

static inline crec_u32 crec_get_be32(const crec_u8 *p) {
    return ((crec_u32)p[0] << 24u) | ((crec_u32)p[1] << 16u) |
           ((crec_u32)p[2] << 8u)  |  (crec_u32)p[3];
}

static inline crec_u32 crec_le16(const crec_u8 *p) {
    return (crec_u32)p[0] | ((crec_u32)p[1] << 8u);
}

static inline crec_u32 crec_le32(const crec_u8 *p) {
    return (crec_u32)p[0] | ((crec_u32)p[1] << 8u) |
           ((crec_u32)p[2] << 16u) | ((crec_u32)p[3] << 24u);
}

static inline crec_u64 crec_le64(const crec_u8 *p) {
    return (crec_u64)crec_le32(p) | ((crec_u64)crec_le32(p + 4u) << 32u);
}

static inline void crec_put_4cc(crec_u8 *p, char a, char b, char c, char d) {
    p[0] = (crec_u8)a; p[1] = (crec_u8)b; p[2] = (crec_u8)c; p[3] = (crec_u8)d;
}

/* Basename-only extractor required by Ver. 2.01 Fsys_Rename(old_full, new_basename) */
static inline const char *crec_fsys_basename_only(const char *path) {
    if (!path || path[0] == '\0') return (const char *)0;
    const char *last = path;
    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') last = p + 1;
    }
    return (last[0] != '\0') ? last : (const char *)0;
}

/* Format PREC_0001..PREC_9999 filename cleanly with zero libc snprintf */
static inline void crec_format_prec_name(char out[16], crec_u32 seq, const char ext3[3]) {
    crec_u32 n = seq;
    if (n == 0u) n = 1u;
    if (n > 9999u) n = ((n - 1u) % 9999u) + 1u;
    out[0] = 'P'; out[1] = 'R'; out[2] = 'E'; out[3] = 'C'; out[4] = '_';
    out[5] = (char)('0' + ((n / 1000u) % 10u));
    out[6] = (char)('0' + ((n / 100u)  % 10u));
    out[7] = (char)('0' + ((n / 10u)   % 10u));
    out[8] = (char)('0' + (n % 10u));
    out[9] = '.';
    out[10] = ext3[0];
    out[11] = ext3[1];
    out[12] = ext3[2];
    out[13] = '\0';
}

static inline crec_u32 crec_parse_prec_seq(const char *nm) {
    if (!nm) return 0u;
    if ((nm[0] != 'P' && nm[0] != 'p') || (nm[1] != 'R' && nm[1] != 'r') ||
        (nm[2] != 'E' && nm[2] != 'e') || (nm[3] != 'C' && nm[3] != 'c') ||
        nm[4] != '_') {
        return 0u;
    }
    crec_u32 v = 0u;
    for (crec_u32 i = 0u; i < 4u; i++) {
        char c = nm[5u + i];
        if (c < '0' || c > '9') return 0u;
        v = v * 10u + (crec_u32)(c - '0');
    }
    if (nm[9] != '.') return 0u;
    return v;
}

static inline void crec_join_path(char *dst, crec_u32 cap, const char *dir, const char *leaf) {
    crec_u32 p = 0u;
    if (!dst || cap == 0u) return;
    if (dir) {
        for (crec_u32 i = 0u; dir[i] != '\0' && p + 2u < cap; i++) dst[p++] = dir[i];
    }
    if (p > 0u && dst[p - 1u] != '/' && p + 2u < cap) dst[p++] = '/';
    if (leaf) {
        for (crec_u32 i = 0u; leaf[i] != '\0' && p + 1u < cap; i++) dst[p++] = leaf[i];
    }
    dst[p] = '\0';
}

/* =========================================================================
 * 4. Mode, REC Status, ScreenManager, SMPTE TC & PRC L0/L1 Helpers
 * ========================================================================= */
static inline int crec_mode_is_armed(crec_u32 mode) {
    return (mode == CREC_ROW_3S || mode == CREC_ROW_5S || mode == CREC_ROW_10S) ? 1 : 0;
}

static inline crec_u32 crec_target_frames_for_mode(crec_u32 mode) {
    if (mode == CREC_ROW_3S)  return CREC_FRAMES_3S;
    if (mode == CREC_ROW_5S)  return CREC_FRAMES_5S;
    if (mode == CREC_ROW_10S) return CREC_FRAMES_10S;
    return 0u;
}

static inline crec_u32 crec_seconds_for_mode(crec_u32 mode) {
    if (mode == CREC_ROW_3S)  return 3u;
    if (mode == CREC_ROW_5S)  return 5u;
    if (mode == CREC_ROW_10S) return 10u;
    return 0u;
}

/* Ver. 2.01 fused Movie REC status:
 *   master (0x07E54C20): 0/4 = Standby, 1 = Start, 2 = Active, 3 = Closing
 *   procam (0x07E54C38): 0/3/4 = Standby, 1 = Start, 2 = Active (jump table 0x048b1778!)
 *   slot1  (0x07E54C60): 0/3/4 = Standby, 1 = Start, 2 = Active
 * Returns: 0 = Standby, 1 = Start, 2 = Active, 3 = Closing (master == 3 only!). */
static inline crec_u32 crec_fuse_rec_status3(crec_u32 master, crec_u32 procam, crec_u32 slot1) {
    if (master == 2u || procam == 2u || slot1 == 2u) return 2u;
    if (master == 1u || procam == 1u || slot1 == 1u) return 1u;
    if (master == 3u) return 3u;
    return 0u;
}

static inline int crec_is_rec_active(crec_u32 rst) {
    return (rst == 1u || rst == 2u) ? 1 : 0;
}

static inline int crec_is_rec_busy(crec_u32 rst) {
    return (rst == 1u || rst == 2u || rst == 3u) ? 1 : 0;
}

/* Lock-free Ver. 2.01 LiveView screen classifier & ScreenManager z-order resolver */
static inline crec_u32 crec_is_liveview_sid(crec_u32 sid) {
    if (sid < 32u && ((((CREC_LCD_SID_MASK | CREC_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static inline crec_u32 crec_resolve_scrmgr_top_sid(const volatile crec_u64 *view9,
                                                   const volatile crec_u64 *ctrl3,
                                                   const volatile crec_u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        crec_u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !crec_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        crec_u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !crec_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        crec_u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !crec_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

/* Shooting-mode guard: strictly Stills (2) or Movie (3) on LiveView screen */
static inline int crec_should_buffer_live(crec_u32 sysmode, crec_u32 top_sid) {
    if (sysmode != 2u && sysmode != 3u) return 0;
    return crec_is_liveview_sid(top_sid) ? 1 : 0;
}

/* Decode Ver. 2.01 Sony RAM SMPTE timecode (0x07EEC278) to 24 fps HH:MM:SS:FF */
static inline void crec_decode_sony_tc(crec_u32 w0, crec_u32 w1, crec_u32 w2, crec_u32 w3,
                                       crec_smpte_tc_t *out_tc) {
    if (!out_tc) return;
    crec_u32 hh = 1u, mm = 0u, ss = 0u, ff = 0u;
    if (w0 <= 23u && w1 <= 59u && w2 <= 59u && w3 < CREC_FPS_NOMINAL && (w0 | w1 | w2 | w3) != 0u) {
        hh = w0; mm = w1; ss = w2; ff = w3;
    } else if (w0 != 0u) {
        crec_u32 b0 = (w0 >>  0u) & 0xFFu;
        crec_u32 b1 = (w0 >>  8u) & 0xFFu;
        crec_u32 b2 = (w0 >> 16u) & 0xFFu;
        crec_u32 b3 = (w0 >> 24u) & 0xFFu;
        crec_u32 n0h = b3 >> 4u, n0l = b3 & 0xFu;
        crec_u32 n1h = b2 >> 4u, n1l = b2 & 0xFu;
        crec_u32 n2h = b1 >> 4u, n2l = b1 & 0xFu;
        crec_u32 n3h = b0 >> 4u, n3l = b0 & 0xFu;
        if (n0h <= 2u && n0l <= 9u && n1h <= 5u && n1l <= 9u &&
            n2h <= 5u && n2l <= 9u && n3h <= 2u && n3l <= 9u && b3 <= 0x23u) {
            crec_u32 chh = n0h * 10u + n0l;
            crec_u32 cmm = n1h * 10u + n1l;
            crec_u32 css = n2h * 10u + n2l;
            crec_u32 cff = n3h * 10u + n3l;
            if (chh <= 23u && cmm <= 59u && css <= 59u && cff < CREC_FPS_NOMINAL) {
                hh = chh; mm = cmm; ss = css; ff = cff;
            }
        } else if (b0 <= 23u && b1 <= 59u && b2 <= 59u && b3 < CREC_FPS_NOMINAL) {
            hh = b0; mm = b1; ss = b2; ff = b3;
        }
    }
    out_tc->hh = (crec_u8)hh;
    out_tc->mm = (crec_u8)mm;
    out_tc->ss = (crec_u8)ss;
    out_tc->ff = (crec_u8)ff;
}

/* Convert HH:MM:SS:FF @ 24 fps to absolute QuickTime tmcd frame number, rewound by pre_frames
 * modulo 24 hours (2,073,600 frames) so pre-roll TC ends right at REC start TC! */
static inline crec_u32 crec_tc_rewound_frame_num(const crec_smpte_tc_t *end_tc, crec_u32 pre_frames) {
    crec_u32 day_frames = 24u * 3600u * CREC_FPS_NOMINAL;
    crec_u32 hh = end_tc ? (crec_u32)(end_tc->hh % 24u) : 1u;
    crec_u32 mm = end_tc ? (crec_u32)(end_tc->mm % 60u) : 0u;
    crec_u32 ss = end_tc ? (crec_u32)(end_tc->ss % 60u) : 0u;
    crec_u32 ff = end_tc ? (crec_u32)(end_tc->ff % CREC_FPS_NOMINAL) : 0u;
    crec_u32 cur = ((hh * 3600u + mm * 60u + ss) * CREC_FPS_NOMINAL) + ff;
    crec_u32 rew = pre_frames % day_frames;
    return (cur >= rew) ? (cur - rew) : (day_frames - (rew - cur));
}

/* Pure-integer PRC descriptor parser (L0 640px preferred for crisp HD pre-roll, L1 320px fallback).
 * Validates all 3 Ver. 2.01 physical DRAM banks (4G Linux DRAM, 5G CP DRAM, 8G CP DRAM). */
static inline int crec_parse_prc_lvl(const crec_u8 *lvl16, crec_u32 level, crec_prc_desc_t *out) {
    if (!lvl16 || !out) return 0;
    crec_u64 phys     = crec_le64(lvl16 + 0x00u);
    crec_u32 canvas_w = crec_le16(lvl16 + 0x08u);
    crec_u32 height   = crec_le16(lvl16 + 0x0Au);
    crec_u32 valid_w  = crec_le16(lvl16 + 0x0Cu);
    crec_u32 valid_h  = crec_le16(lvl16 + 0x0Eu);
    if (valid_w < 160u || valid_w > canvas_w || canvas_w > 1280u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 90u || valid_h > height || height > 720u) return 0;
    if (phys == 0ULL || (phys & 0x3FULL) != 0ULL) return 0;
    crec_u32 stride = canvas_w * 2u;
    crec_u64 span   = (crec_u64)stride * (crec_u64)valid_h;
    crec_u32 cp_addr = 0u, bank = CREC_BANK_INVALID;
    if (phys >= 0x400000000ULL && phys + span <= 0x500000000ULL) {
        bank = CREC_BANK_LINUX_DRAM;
    } else if (phys >= 0x500000000ULL && phys + span <= 0x57E000000ULL) {
        cp_addr = (crec_u32)(0x80000000ULL + (phys - 0x500000000ULL));
        bank = CREC_BANK_CP_DRAM_5G;
    } else if (phys >= 0x800000000ULL && phys + span <= 0x880000000ULL) {
        cp_addr = (crec_u32)(phys - 0x800000000ULL);
        bank = CREC_BANK_CP_DRAM_8G;
    } else {
        return 0;
    }
    out->y_phys = phys; out->valid_w = valid_w; out->valid_h = valid_h;
    out->canvas_w = canvas_w; out->row_stride = stride;
    out->cp_addr = cp_addr; out->bank = bank; out->level = level;
    return 1;
}

static inline int crec_parse_prc_slot_l0_first(const crec_u8 *slot68, crec_u32 dmm_cap, crec_prc_desc_t *out) {
    if (!slot68 || !out) return 0;
    /* Try L0 (640px) first when DMM buffer has room for multi-row reads (>= 8 KiB) */
    if (dmm_cap >= 8192u && crec_parse_prc_lvl(slot68 + 0x00u, 0u, out)) {
        if (out->row_stride + 128u <= dmm_cap) return 1;
    }
    /* Fallback to L1 (320px) */
    if (crec_parse_prc_lvl(slot68 + 0x10u, 1u, out)) {
        if (out->row_stride + 128u <= dmm_cap) return 1;
    }
    return 0;
}

/* Choose clean output geometry matching aspect ratio within 640x360 cap */
static inline void crec_choose_output_dims(const crec_prc_desc_t *desc, crec_u32 *out_w, crec_u32 *out_h) {
    crec_u32 vw = desc ? desc->valid_w : 640u;
    crec_u32 vh = desc ? desc->valid_h : 360u;
    int is_3_2 = ((crec_u64)vh * 16ULL > (crec_u64)vw * 10ULL) ? 1 : 0;
    if (vw >= 480u) {
        if (is_3_2) { *out_w = 480u; *out_h = 320u; }
        else        { *out_w = 640u; *out_h = 360u; }
    } else {
        if (is_3_2) { *out_w = 320u; *out_h = 216u; }
        else        { *out_w = 320u; *out_h = 184u; }
    }
}

/* Read-only InfraInput binary-search key probe (0 writes, 0 calls) */
static inline int crec_infra_key_held_ro(crec_u64 cfg_tbl, crec_u32 n_keys, crec_u64 cache_tbl, crec_u32 key_code) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0;
    crec_i32 lo = 0, hi = (crec_i32)n_keys - 1;
    while (lo <= hi) {
        crec_i32 mid = lo + ((hi - lo) >> 1);
        crec_u32 kc = *(const volatile crec_u32 *)(cfg_tbl + (crec_u64)(crec_u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            crec_u32 st = *(const volatile crec_u32 *)(cache_tbl + (crec_u64)(crec_u32)mid * 0x2CULL + 0x08ULL);
            return (((st + 0x80000004u) > 3u) && st == 1u) ? 1 : 0;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

/* =========================================================================
 * 5. Synchronized Video + 48 kHz Stereo Audio Circular Ring Buffer
 * ========================================================================= */
static inline void crec_ring_reset(crec_scratch_t *sc) {
    if (!sc) return;
    sc->ring_head           = 0u;
    sc->ring_count          = 0u;
    sc->snap_count          = 0u;
    sc->snap_width          = 0u;
    sc->snap_height         = 0u;
    sc->snap_ntsc_23976     = 0u;
    sc->snap_audio_spf      = CREC_AUDIO_SPF_24P;
    sc->snap_has_live_audio = 0u;
    sc->snap_start_tc_frame = 24u * 3600u; /* 01:00:00:00 */
    sc->aud_fifo_rp         = 0u;
    sc->aud_fifo_wp         = 0u;
    sc->aud_bt_synced       = 0u;
}

static inline void crec_aud_fifo_push(crec_scratch_t *sc, const crec_i16 *stereo_pcm, crec_u32 n_frames) {
    if (!sc || !stereo_pcm || n_frames == 0u) return;
    crec_u32 mask = CREC_AUDIO_FIFO_FRAMES - 1u;
    crec_u32 wp = sc->aud_fifo_wp;
    crec_u32 rp = sc->aud_fifo_rp;
    for (crec_u32 i = 0u; i < n_frames; i++) {
        if ((crec_u32)(wp - rp) >= CREC_AUDIO_FIFO_FRAMES) {
            rp++; /* overwrite oldest on overflow so latency stays tight */
        }
        crec_u32 idx = (wp & mask) * 2u;
        sc->aud_fifo[idx + 0u] = stereo_pcm[i * 2u + 0u];
        sc->aud_fifo[idx + 1u] = stereo_pcm[i * 2u + 1u];
        wp++;
    }
    sc->aud_fifo_rp = rp;
    sc->aud_fifo_wp = wp;
}

/* Pull exact want_frames stereo PCM samples into dst (pads remainder cleanly with silence).
 * Returns 1 if >= 1 live sample was pulled from FIFO, 0 if pure silence. */
static inline crec_u32 crec_aud_fifo_pull_exact(crec_scratch_t *sc, crec_i16 *dst_stereo, crec_u32 want_frames) {
    if (!sc || !dst_stereo || want_frames == 0u) return 0u;
    crec_u32 mask = CREC_AUDIO_FIFO_FRAMES - 1u;
    crec_u32 rp = sc->aud_fifo_rp;
    crec_u32 wp = sc->aud_fifo_wp;
    crec_u32 avail = (crec_u32)(wp - rp);
    if (avail > CREC_AUDIO_FIFO_FRAMES) {
        rp = wp;
        avail = 0u;
    }
    crec_u32 take = (avail < want_frames) ? avail : want_frames;
    for (crec_u32 i = 0u; i < take; i++) {
        crec_u32 idx = ((rp + i) & mask) * 2u;
        dst_stereo[i * 2u + 0u] = sc->aud_fifo[idx + 0u];
        dst_stereo[i * 2u + 1u] = sc->aud_fifo[idx + 1u];
    }
    sc->aud_fifo_rp = rp + take;
    for (crec_u32 i = take; i < want_frames; i++) {
        dst_stereo[i * 2u + 0u] = 0;
        dst_stereo[i * 2u + 1u] = 0;
    }
    return (take > 0u) ? 1u : 0u;
}

/* Push one planar 4:2:0 frame + synchronized stereo PCM (NULL -> pull from audio FIFO) into ring.
 * Auto-falls back to Q=52 if a super-noisy frame overflows 64 KiB at Q=78! */
static inline crec_u32 crec_ring_push_frame(crec_scratch_t *sc,
                                            const crec_u8 *y, const crec_u8 *cb, const crec_u8 *cr,
                                            crec_u32 w, crec_u32 h, crec_u32 quality,
                                            const crec_i16 *explicit_pcm, crec_u32 audio_spf,
                                            crec_u32 explicit_live, crec_u64 ts_ms) {
    if (!sc || !y || !cb || !cr || audio_spf == 0u || audio_spf > CREC_AUDIO_SPF_MAX) return 0u;
    crec_u32 idx = sc->ring_head;
    crec_u8 *jbuf = sc->video_ring[idx];
    crec_u32 jlen = crec_encode_mjpeg_frame(y, cb, cr, w, h, quality, jbuf, CREC_FRAME_MAX_BYTES);
    if (jlen == 0u && quality > CREC_JPEG_QUALITY_FALLBK) {
        jlen = crec_encode_mjpeg_frame(y, cb, cr, w, h, CREC_JPEG_QUALITY_FALLBK, jbuf, CREC_FRAME_MAX_BYTES);
    }
    if (jlen == 0u) return 0u;

    crec_i16 *abuf = sc->audio_ring[idx];
    crec_u32 live_flag = 0u;
    if (explicit_pcm) {
        crec_copy(abuf, explicit_pcm, audio_spf * CREC_AUDIO_FRAME_BYTES);
        live_flag = explicit_live ? 1u : 0u;
    } else {
        live_flag = crec_aud_fifo_pull_exact(sc, abuf, audio_spf);
    }

    crec_slot_meta_t *m = &sc->meta[idx];
    m->jpeg_len     = jlen;
    m->width        = w;
    m->height       = h;
    m->seq          = ++sc->frame_seq;
    m->audio_frames = audio_spf;
    m->audio_live   = live_flag;
    m->ts_ms        = ts_ms;

    sc->ring_head = (idx + 1u) % CREC_RING_SLOTS;
    if (sc->ring_count < CREC_RING_SLOTS) sc->ring_count++;
    return jlen;
}

/* Lock-free < 5 us snapshot of the newest `want_frames` (oldest -> newest) in the rolling ring.
 * Ensures all snapshotted frames share uniform (width, height, audio_spf) matching the newest frame! */
static inline crec_u32 crec_ring_snapshot(crec_scratch_t *sc, crec_u32 want_frames,
                                          const crec_smpte_tc_t *end_tc, crec_u32 ntsc_23976) {
    if (!sc || sc->ring_count == 0u) return 0u;
    crec_u32 avail = sc->ring_count;
    if (avail > CREC_RING_SLOTS) avail = CREC_RING_SLOTS;
    crec_u32 take = (want_frames > 0u && want_frames < avail) ? want_frames : avail;

    crec_u32 newest_idx = (sc->ring_head + CREC_RING_SLOTS - 1u) % CREC_RING_SLOTS;
    crec_u32 ref_w   = sc->meta[newest_idx].width;
    crec_u32 ref_h   = sc->meta[newest_idx].height;
    crec_u32 ref_spf = sc->meta[newest_idx].audio_frames;
    if (ref_w < 16u || ref_h < 16u || ref_spf == 0u || ref_spf > CREC_AUDIO_SPF_MAX) return 0u;

    /* Walk backward from newest to keep only contiguous matching-dimension frames.
     * When live capture runs slower than 24 fps (avg dt > 55 ms), cap by real wall-clock window
     * (3s / 5s / 10s) so Pre-Rec 3s saves ~3.0 s instead of 9.0 s! */
    crec_u64 newest_ts = sc->meta[newest_idx].ts_ms;
    crec_u64 want_ms   = (want_frames > 0u) ? (((crec_u64)want_frames * 1000ULL) / CREC_FPS_NOMINAL) : 0ULL;
    crec_u32 match = 0u;
    while (match < take) {
        crec_u32 si = (sc->ring_head + CREC_RING_SLOTS - 1u - match) % CREC_RING_SLOTS;
        const crec_slot_meta_t *m = &sc->meta[si];
        if (m->jpeg_len < 4u || m->jpeg_len > CREC_FRAME_MAX_BYTES ||
            m->width != ref_w || m->height != ref_h || m->audio_frames != ref_spf) {
            break;
        }
        match++;
        if (want_ms > 0ULL && match >= 2u && newest_ts > m->ts_ms) {
            crec_u64 span_ms = newest_ts - m->ts_ms;
            if (span_ms >= want_ms && span_ms > (crec_u64)(match - 1u) * 55ULL) {
                break;
            }
        }
    }
    if (match == 0u) return 0u;

    crec_u32 start = (sc->ring_head + CREC_RING_SLOTS - match) % CREC_RING_SLOTS;
    crec_u32 any_live = 0u;
    for (crec_u32 i = 0u; i < match; i++) {
        crec_u32 si = (start + i) % CREC_RING_SLOTS;
        sc->snap_order[i] = si;
        if (sc->meta[si].audio_live) any_live = 1u;
    }

    sc->snap_count          = match;
    sc->snap_width          = ref_w;
    sc->snap_height         = ref_h;
    sc->snap_ntsc_23976     = ntsc_23976 ? 1u : 0u;
    sc->snap_audio_spf      = ref_spf;
    sc->snap_has_live_audio = any_live;
    sc->snap_start_tc_frame = crec_tc_rewound_frame_num(end_tc, match);
    return match;
}

/* =========================================================================
 * 6. Deterministic Self-Test SMPTE Color Bars + 1 kHz -20 dBFS Stereo Tone
 * ========================================================================= */
static inline void crec_synth_1khz_stereo(crec_i16 *out_stereo, crec_u32 n_frames, crec_u32 *io_phase) {
    /* Exact 48-sample 1 kHz sine @ 48 kHz calibrated to -20.00 dBFS RMS (peak=4634, RMS=3276.6) */
    static const crec_i16 k_1khz_lut[48] = {
            0,   605,  1199,  1773,  2317,  2821,  3277,  3676,
         4013,  4281,  4476,  4594,  4634,  4594,  4476,  4281,
         4013,  3676,  3277,  2821,  2317,  1773,  1199,   605,
            0,  -605, -1199, -1773, -2317, -2821, -3277, -3676,
        -4013, -4281, -4476, -4594, -4634, -4594, -4476, -4281,
        -4013, -3676, -3277, -2821, -2317, -1773, -1199,  -605
    };
    if (!out_stereo) return;
    crec_u32 ph = io_phase ? (*io_phase % 48u) : 0u;
    for (crec_u32 i = 0u; i < n_frames; i++) {
        crec_i16 s = k_1khz_lut[ph];
        out_stereo[i * 2u + 0u] = s;
        out_stereo[i * 2u + 1u] = s;
        ph++;
        if (ph >= 48u) ph = 0u;
    }
    if (io_phase) *io_phase = ph;
}

static inline void crec_synth_smpte_bars_420(crec_u8 *y, crec_u8 *cb, crec_u8 *cr,
                                             crec_u32 w, crec_u32 h, crec_u32 frame_idx) {
    static const crec_u8 k_bars[8][3] = {
        { 235u, 128u, 128u }, /* 100% White */
        { 210u,  16u, 146u }, /* Yellow */
        { 170u, 166u,  16u }, /* Cyan */
        { 145u,  54u,  34u }, /* Green */
        { 106u, 202u, 222u }, /* Magenta */
        {  81u,  90u, 240u }, /* Red */
        {  41u, 240u, 110u }, /* Blue */
        {  16u, 128u, 128u }, /* Black */
    };
    if (!y || !cb || !cr || w < 16u || h < 16u) return;
    crec_u32 cw = w >> 1u, ch = h >> 1u;
    crec_u32 sweep_x = (frame_idx * 12u) % w;
    crec_u32 band_y  = (h >= 32u) ? (h - 24u) : (h - 8u);

    for (crec_u32 r = 0u; r < h; r++) {
        for (crec_u32 c = 0u; c < w; c++) {
            crec_u8 lv;
            if (r >= band_y) {
                crec_u32 d = (c >= sweep_x) ? (c - sweep_x) : (sweep_x - c);
                lv = (d < 16u) ? 235u : 28u;
            } else {
                crec_u32 b = (c * 8u) / w;
                if (b > 7u) b = 7u;
                lv = k_bars[b][0];
            }
            y[r * w + c] = lv;
        }
    }
    for (crec_u32 r = 0u; r < ch; r++) {
        int in_band = ((r * 2u) >= band_y) ? 1 : 0;
        for (crec_u32 c = 0u; c < cw; c++) {
            if (in_band) {
                cb[r * cw + c] = 128u;
                cr[r * cw + c] = 128u;
            } else {
                crec_u32 b = ((c * 2u) * 8u) / w;
                if (b > 7u) b = 7u;
                cb[r * cw + c] = k_bars[b][1];
                cr[r * cw + c] = k_bars[b][2];
            }
        }
    }
}

/* =========================================================================
 * 7. Authentic QuickTime `.MOV` Container Builder
 *    Tracks:
 *      1. Video (`jpeg` 4CC Motion-JPEG, 24/1 or 24000/1001, `tref`->`tmcd` Track 3)
 *      2. Audio (`sowt` 48 kHz 16-bit signed LE stereo PCM, stsz=4, exact frame sync!)
 *      3. Timecode (`tmcd` SMPTE 24 fps NDF start frame number!)
 * ========================================================================= */
static inline void crec_mov_write_ftyp_and_mdat_hdr(crec_u8 out28[28], crec_u32 mdat_payload_bytes) {
    crec_put_be32(out28 + 0u,  20u);
    crec_put_4cc (out28 + 4u,  'f','t','y','p');
    crec_put_4cc (out28 + 8u,  'q','t',' ',' ');
    crec_put_be32(out28 + 12u, 0x20050300u);
    crec_put_4cc (out28 + 16u, 'q','t',' ',' ');
    crec_put_be32(out28 + 20u, CREC_MOV_MDAT_HDR_SIZE + mdat_payload_bytes);
    crec_put_4cc (out28 + 24u, 'm','d','a','t');
}

static inline crec_u32 crec_box_begin(crec_u8 *buf, crec_u32 pos, char a, char b, char c, char d) {
    crec_put_be32(buf + pos, 0u);
    crec_put_4cc (buf + pos + 4u, a, b, c, d);
    return pos + 8u;
}

static inline crec_u32 crec_box_end(crec_u8 *buf, crec_u32 start_pos, crec_u32 cur_pos) {
    crec_put_be32(buf + start_pos, cur_pos - start_pos);
    return cur_pos;
}

static inline crec_u32 crec_put_zeros(crec_u8 *buf, crec_u32 pos, crec_u32 n) {
    for (crec_u32 i = 0u; i < n; i++) buf[pos + i] = 0u;
    return pos + n;
}

static inline crec_u32 crec_put_identity_matrix(crec_u8 *buf, crec_u32 pos) {
    pos = crec_put_zeros(buf, pos, 36u);
    crec_put_be32(buf + pos - 36u, 0x00010000u);
    crec_put_be32(buf + pos - 20u, 0x00010000u);
    crec_put_be32(buf + pos - 4u,  0x40000000u);
    return pos;
}

static inline crec_u32 crec_put_dinf(crec_u8 *buf, crec_u32 pos) {
    crec_u32 s_dinf = pos;
    pos = crec_box_begin(buf, pos, 'd','i','n','f');
    crec_u32 s_dref = pos;
    pos = crec_box_begin(buf, pos, 'd','r','e','f');
    crec_put_be32(buf + pos, 0u); pos += 4u;
    crec_put_be32(buf + pos, 1u); pos += 4u;
    crec_u32 s_url = pos;
    pos = crec_box_begin(buf, pos, 'u','r','l',' ');
    crec_put_be32(buf + pos, 1u); pos += 4u; /* self-contained flag */
    pos = crec_box_end(buf, s_url,  pos);
    pos = crec_box_end(buf, s_dref, pos);
    pos = crec_box_end(buf, s_dinf, pos);
    return pos;
}

/* Derive exact per-frame wall-clock durations (ms) from captured ts_ms timestamps.
 * Returns 1 when live capture is VFR (any dt > 48 ms -> true 1.00x real-time .MOV timing!),
 * or 0 for nominal 24p/23.976p constant-rate streams (100% bit-identical constant stts/stsc). */
static inline crec_u32 crec_compute_frame_durs_ms(const crec_scratch_t *sc,
                                                  crec_u32 *out_durs_ms,
                                                  crec_u32 *out_total_ms) {
    if (!sc || !out_durs_ms || sc->snap_count == 0u || sc->snap_count > CREC_RING_SLOTS) {
        if (out_total_ms) *out_total_ms = 0u;
        return 0u;
    }
    crec_u32 n = sc->snap_count;
    crec_u32 is_vfr = 0u;
    for (crec_u32 i = 0u; i < n; i++) {
        crec_u32 dt = 42u;
        if (i + 1u < n) {
            crec_u64 t0 = sc->meta[sc->snap_order[i]].ts_ms;
            crec_u64 t1 = sc->meta[sc->snap_order[i + 1u]].ts_ms;
            if (t1 > t0) {
                crec_u64 d = t1 - t0;
                dt = (d > 500ULL) ? 500u : (crec_u32)d;
                if (dt > 48u) is_vfr = 1u;
                if (dt < 42u) dt = 42u;
            }
        } else if (i > 0u) {
            dt = out_durs_ms[i - 1u];
        }
        out_durs_ms[i] = dt;
    }
    crec_u32 tot = 0u;
    if (is_vfr) {
        for (crec_u32 i = 0u; i < n; i++) tot += out_durs_ms[i];
    } else {
        for (crec_u32 i = 0u; i < n; i++) out_durs_ms[i] = 42u;
        tot = (n * 1000u + 12u) / CREC_FPS_NOMINAL;
    }
    if (out_total_ms) *out_total_ms = tot;
    return is_vfr;
}

static inline crec_u32 crec_mov_build_moov_ex(crec_u8 *out, crec_u32 cap,
                                              const crec_u32 *v_sizes,
                                              const crec_u32 *v_offs,
                                              const crec_u32 *a_offs,
                                              const crec_u32 *v_durs_ms,
                                              crec_u32 n_frames,
                                              crec_u32 width, crec_u32 height,
                                              crec_u32 ntsc_23976,
                                              crec_u32 tmcd_mdat_off) {
    if (!out || !v_sizes || !v_offs || !a_offs || n_frames == 0u || n_frames > CREC_RING_SLOTS) return 0u;
    if (width < 16u || height < 16u) return 0u;
    /* Worst-case size: ~1,900 B fixed + (12 B CFR or 32 B VFR) * n_frames */
    crec_u32 per_f = v_durs_ms ? 32u : 12u;
    if (cap < 2048u + n_frames * per_f) return 0u;

    crec_u32 frame_delta = ntsc_23976 ? CREC_DELTA_23976 : CREC_DELTA_24P;
    crec_u32 audio_spf   = ntsc_23976 ? CREC_AUDIO_SPF_23976 : CREC_AUDIO_SPF_24P;
    crec_u32 movie_dur   = 0u;
    crec_u32 audio_total = 0u;
    if (v_durs_ms) {
        for (crec_u32 i = 0u; i < n_frames; i++) {
            crec_u32 dm = v_durs_ms[i];
            if (dm < 42u) dm = 42u;
            if (dm > 500u) dm = 500u;
            movie_dur   += dm * 24u; /* exact ticks @ 24000 Hz */
            audio_total += dm * 48u; /* exact stereo frames @ 48000 Hz -> 0-sample A/V drift! */
        }
    } else {
        movie_dur   = n_frames * frame_delta;
        audio_total = n_frames * audio_spf;
    }

    crec_u32 pos = 0u;
    crec_u32 s_moov = pos;
    pos = crec_box_begin(out, pos, 'm','o','o','v');

    /* 1. mvhd (108 B): timescale = 24000, duration = n_frames * frame_delta, next_track_id = 4 */
    {
        crec_u32 s = pos;
        pos = crec_box_begin(out, pos, 'm','v','h','d');
        pos = crec_put_zeros(out, pos, 12u); /* version/flags + ctime + mtime */
        crec_put_be32(out + pos, CREC_TIMESCALE); pos += 4u;
        crec_put_be32(out + pos, movie_dur);      pos += 4u;
        crec_put_be32(out + pos, 0x00010000u);    pos += 4u; /* rate = 1.0 */
        crec_put_be16(out + pos, 0x0100u);        pos += 2u; /* volume = 1.0 */
        pos = crec_put_zeros(out, pos, 10u);
        pos = crec_put_identity_matrix(out, pos);
        pos = crec_put_zeros(out, pos, 24u);
        crec_put_be32(out + pos, 4u);             pos += 4u; /* next_track_id = 4 */
        pos = crec_box_end(out, s, pos);
    }

    /* 2. Track 1: Motion-JPEG Video ('jpeg' 4CC) + tref->tmcd Track 3 */
    {
        crec_u32 s_trak = pos;
        pos = crec_box_begin(out, pos, 't','r','a','k');

        crec_u32 s_tkhd = pos;
        pos = crec_box_begin(out, pos, 't','k','h','d');
        crec_put_be32(out + pos, 0x00000003u); pos += 4u; /* enabled + in_movie */
        pos = crec_put_zeros(out, pos, 8u);
        crec_put_be32(out + pos, 1u);          pos += 4u; /* track_id = 1 */
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be32(out + pos, movie_dur);   pos += 4u;
        pos = crec_put_zeros(out, pos, 16u);
        pos = crec_put_identity_matrix(out, pos);
        crec_put_be32(out + pos, width  << 16u); pos += 4u;
        crec_put_be32(out + pos, height << 16u); pos += 4u;
        pos = crec_box_end(out, s_tkhd, pos);

        /* tref -> tmcd linking Track 1 to Track 3 (DaVinci Resolve / Premiere TC!) */
        crec_u32 s_tref = pos;
        pos = crec_box_begin(out, pos, 't','r','e','f');
        crec_u32 s_tm = pos;
        pos = crec_box_begin(out, pos, 't','m','c','d');
        crec_put_be32(out + pos, 3u); pos += 4u;
        pos = crec_box_end(out, s_tm, pos);
        pos = crec_box_end(out, s_tref, pos);

        crec_u32 s_mdia = pos;
        pos = crec_box_begin(out, pos, 'm','d','i','a');

        crec_u32 s_mdhd = pos;
        pos = crec_box_begin(out, pos, 'm','d','h','d');
        pos = crec_put_zeros(out, pos, 12u);
        crec_put_be32(out + pos, CREC_TIMESCALE); pos += 4u;
        crec_put_be32(out + pos, movie_dur);      pos += 4u;
        crec_put_be32(out + pos, 0x55C40000u);    pos += 4u; /* und */
        pos = crec_box_end(out, s_mdhd, pos);

        crec_u32 s_hdlr = pos;
        pos = crec_box_begin(out, pos, 'h','d','l','r');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_4cc (out + pos, 'm','h','l','r'); pos += 4u;
        crec_put_4cc (out + pos, 'v','i','d','e'); pos += 4u;
        pos = crec_put_zeros(out, pos, 12u);
        static const char vname[6] = "Video";
        crec_copy(out + pos, vname, 6u); pos += 6u;
        pos = crec_box_end(out, s_hdlr, pos);

        crec_u32 s_minf = pos;
        pos = crec_box_begin(out, pos, 'm','i','n','f');

        crec_u32 s_vmhd = pos;
        pos = crec_box_begin(out, pos, 'v','m','h','d');
        crec_put_be32(out + pos, 1u); pos += 4u;
        pos = crec_put_zeros(out, pos, 8u);
        pos = crec_box_end(out, s_vmhd, pos);

        pos = crec_put_dinf(out, pos);

        crec_u32 s_stbl = pos;
        pos = crec_box_begin(out, pos, 's','t','b','l');

        crec_u32 s_stsd = pos;
        pos = crec_box_begin(out, pos, 's','t','s','d');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_u32 s_jpeg = pos;
        pos = crec_box_begin(out, pos, 'j','p','e','g');
        pos = crec_put_zeros(out, pos, 6u);
        crec_put_be16(out + pos, 1u); pos += 2u;
        pos = crec_put_zeros(out, pos, 16u);
        crec_put_be16(out + pos, (crec_u16)width);  pos += 2u;
        crec_put_be16(out + pos, (crec_u16)height); pos += 2u;
        crec_put_be32(out + pos, 0x00480000u); pos += 4u; /* 72 dpi */
        crec_put_be32(out + pos, 0x00480000u); pos += 4u;
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be16(out + pos, 1u);          pos += 2u; /* frame_count = 1 */
        pos = crec_put_zeros(out, pos, 32u);
        out[pos - 32u] = 12u;
        static const char cname[13] = "Photo - JPEG";
        crec_copy(out + pos - 31u, cname, 12u);
        crec_put_be16(out + pos, 24u);     pos += 2u;
        crec_put_be16(out + pos, 0xFFFFu); pos += 2u;
        pos = crec_box_end(out, s_jpeg, pos);
        pos = crec_box_end(out, s_stsd, pos);

        crec_u32 s_stts = pos;
        pos = crec_box_begin(out, pos, 's','t','t','s');
        crec_put_be32(out + pos, 0u); pos += 4u;
        if (!v_durs_ms) {
            crec_put_be32(out + pos, 1u);          pos += 4u;
            crec_put_be32(out + pos, n_frames);    pos += 4u;
            crec_put_be32(out + pos, frame_delta); pos += 4u;
        } else {
            crec_u32 cnt_pos = pos;
            crec_put_be32(out + pos, 0u); pos += 4u;
            crec_u32 n_ent = 0u, i = 0u;
            while (i < n_frames) {
                crec_u32 dm = v_durs_ms[i];
                if (dm < 42u) dm = 42u; else if (dm > 500u) dm = 500u;
                crec_u32 run = 1u;
                while (i + run < n_frames) {
                    crec_u32 dn = v_durs_ms[i + run];
                    if (dn < 42u) dn = 42u; else if (dn > 500u) dn = 500u;
                    if (dn != dm) break;
                    run++;
                }
                crec_put_be32(out + pos, run);       pos += 4u;
                crec_put_be32(out + pos, dm * 24u);  pos += 4u;
                n_ent++;
                i += run;
            }
            crec_put_be32(out + cnt_pos, n_ent);
        }
        pos = crec_box_end(out, s_stts, pos);

        crec_u32 s_stsc = pos;
        pos = crec_box_begin(out, pos, 's','t','s','c');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        pos = crec_box_end(out, s_stsc, pos);

        crec_u32 s_stsz = pos;
        pos = crec_box_begin(out, pos, 's','t','s','z');
        crec_put_be32(out + pos, 0u);       pos += 4u;
        crec_put_be32(out + pos, 0u);       pos += 4u;
        crec_put_be32(out + pos, n_frames); pos += 4u;
        for (crec_u32 i = 0u; i < n_frames; i++) {
            crec_put_be32(out + pos, v_sizes[i]); pos += 4u;
        }
        pos = crec_box_end(out, s_stsz, pos);

        crec_u32 s_stco = pos;
        pos = crec_box_begin(out, pos, 's','t','c','o');
        crec_put_be32(out + pos, 0u);       pos += 4u;
        crec_put_be32(out + pos, n_frames); pos += 4u;
        for (crec_u32 i = 0u; i < n_frames; i++) {
            crec_put_be32(out + pos, v_offs[i]); pos += 4u;
        }
        pos = crec_box_end(out, s_stco, pos);

        pos = crec_box_end(out, s_stbl, pos);
        pos = crec_box_end(out, s_minf, pos);
        pos = crec_box_end(out, s_mdia, pos);
        pos = crec_box_end(out, s_trak, pos);
    }

    /* 3. Track 2: 48 kHz 16-bit Signed LE Stereo PCM Audio ('sowt' 4CC) */
    {
        crec_u32 s_trak = pos;
        pos = crec_box_begin(out, pos, 't','r','a','k');

        crec_u32 s_tkhd = pos;
        pos = crec_box_begin(out, pos, 't','k','h','d');
        crec_put_be32(out + pos, 0x00000003u); pos += 4u; /* enabled + in_movie */
        pos = crec_put_zeros(out, pos, 8u);
        crec_put_be32(out + pos, 2u);          pos += 4u; /* track_id = 2 */
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be32(out + pos, movie_dur);   pos += 4u;
        pos = crec_put_zeros(out, pos, 10u);   /* reserved[2] + layer */
        crec_put_be16(out + pos, 1u);          pos += 2u; /* alternate_group = 1 */
        crec_put_be16(out + pos, 0x0100u);     pos += 2u; /* volume = 1.0 */
        crec_put_be16(out + pos, 0u);          pos += 2u; /* reserved */
        pos = crec_put_identity_matrix(out, pos);
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be32(out + pos, 0u);          pos += 4u;
        pos = crec_box_end(out, s_tkhd, pos);

        crec_u32 s_mdia = pos;
        pos = crec_box_begin(out, pos, 'm','d','i','a');

        crec_u32 s_mdhd = pos;
        pos = crec_box_begin(out, pos, 'm','d','h','d');
        pos = crec_put_zeros(out, pos, 12u);
        crec_put_be32(out + pos, CREC_AUDIO_RATE); pos += 4u; /* 48000 Hz */
        crec_put_be32(out + pos, audio_total);     pos += 4u; /* exact N * spf */
        crec_put_be32(out + pos, 0x55C40000u);     pos += 4u;
        pos = crec_box_end(out, s_mdhd, pos);

        crec_u32 s_hdlr = pos;
        pos = crec_box_begin(out, pos, 'h','d','l','r');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_4cc (out + pos, 'm','h','l','r'); pos += 4u;
        crec_put_4cc (out + pos, 's','o','u','n'); pos += 4u;
        pos = crec_put_zeros(out, pos, 12u);
        static const char sname[6] = "Sound";
        crec_copy(out + pos, sname, 6u); pos += 6u;
        pos = crec_box_end(out, s_hdlr, pos);

        crec_u32 s_minf = pos;
        pos = crec_box_begin(out, pos, 'm','i','n','f');

        crec_u32 s_smhd = pos;
        pos = crec_box_begin(out, pos, 's','m','h','d');
        pos = crec_put_zeros(out, pos, 8u);
        pos = crec_box_end(out, s_smhd, pos);

        pos = crec_put_dinf(out, pos);

        crec_u32 s_stbl = pos;
        pos = crec_box_begin(out, pos, 's','t','b','l');

        /* Sound Sample Description v0 ('sowt', 36 B) */
        crec_u32 s_stsd = pos;
        pos = crec_box_begin(out, pos, 's','t','s','d');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_u32 s_sowt = pos;
        pos = crec_box_begin(out, pos, 's','o','w','t');
        pos = crec_put_zeros(out, pos, 6u);
        crec_put_be16(out + pos, 1u);                     pos += 2u; /* dref = 1 */
        crec_put_be16(out + pos, 0u);                     pos += 2u; /* version = 0 */
        crec_put_be16(out + pos, 0u);                     pos += 2u; /* revision = 0 */
        crec_put_be32(out + pos, 0u);                     pos += 4u; /* vendor = 0 */
        crec_put_be16(out + pos, CREC_AUDIO_CH);          pos += 2u; /* channels = 2 */
        crec_put_be16(out + pos, CREC_AUDIO_BITS);        pos += 2u; /* bits = 16 */
        crec_put_be16(out + pos, 0u);                     pos += 2u; /* compression_id = 0 */
        crec_put_be16(out + pos, 0u);                     pos += 2u; /* packet_size = 0 */
        crec_put_be32(out + pos, CREC_AUDIO_RATE << 16u); pos += 4u; /* 48000.0 fixed 16.16 */
        pos = crec_box_end(out, s_sowt, pos);
        pos = crec_box_end(out, s_stsd, pos);

        crec_u32 s_stts = pos;
        pos = crec_box_begin(out, pos, 's','t','t','s');
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be32(out + pos, 1u);          pos += 4u;
        crec_put_be32(out + pos, audio_total); pos += 4u;
        crec_put_be32(out + pos, 1u);          pos += 4u;
        pos = crec_box_end(out, s_stts, pos);

        crec_u32 s_stsc = pos;
        pos = crec_box_begin(out, pos, 's','t','s','c');
        crec_put_be32(out + pos, 0u); pos += 4u;
        if (!v_durs_ms) {
            crec_put_be32(out + pos, 1u);        pos += 4u;
            crec_put_be32(out + pos, 1u);        pos += 4u; /* first_chunk = 1 */
            crec_put_be32(out + pos, audio_spf); pos += 4u; /* samples_per_chunk = 2000 or 2002 */
            crec_put_be32(out + pos, 1u);        pos += 4u; /* sample_desc_index = 1 */
        } else {
            crec_u32 cnt_pos = pos;
            crec_put_be32(out + pos, 0u); pos += 4u;
            crec_u32 n_ent = 0u, prev_spf = 0u;
            for (crec_u32 i = 0u; i < n_frames; i++) {
                crec_u32 dm = v_durs_ms[i];
                if (dm < 42u) dm = 42u; else if (dm > 500u) dm = 500u;
                crec_u32 spf = dm * 48u;
                if (i == 0u || spf != prev_spf) {
                    crec_put_be32(out + pos, i + 1u); pos += 4u; /* 1-based first_chunk */
                    crec_put_be32(out + pos, spf);    pos += 4u; /* samples_per_chunk */
                    crec_put_be32(out + pos, 1u);     pos += 4u; /* sample_desc_index */
                    prev_spf = spf;
                    n_ent++;
                }
            }
            crec_put_be32(out + cnt_pos, n_ent);
        }
        pos = crec_box_end(out, s_stsc, pos);

        crec_u32 s_stsz = pos;
        pos = crec_box_begin(out, pos, 's','t','s','z');
        crec_put_be32(out + pos, 0u);                     pos += 4u;
        crec_put_be32(out + pos, CREC_AUDIO_FRAME_BYTES); pos += 4u; /* constant 4 B per stereo frame */
        crec_put_be32(out + pos, audio_total);            pos += 4u;
        pos = crec_box_end(out, s_stsz, pos);

        crec_u32 s_stco = pos;
        pos = crec_box_begin(out, pos, 's','t','c','o');
        crec_put_be32(out + pos, 0u);       pos += 4u;
        crec_put_be32(out + pos, n_frames); pos += 4u;
        for (crec_u32 i = 0u; i < n_frames; i++) {
            crec_put_be32(out + pos, a_offs[i]); pos += 4u;
        }
        pos = crec_box_end(out, s_stco, pos);

        pos = crec_box_end(out, s_stbl, pos);
        pos = crec_box_end(out, s_minf, pos);
        pos = crec_box_end(out, s_mdia, pos);
        pos = crec_box_end(out, s_trak, pos);
    }

    /* 4. Track 3: SMPTE QuickTime Timecode Track ('tmcd', 24 fps NDF) */
    {
        crec_u32 s_trak = pos;
        pos = crec_box_begin(out, pos, 't','r','a','k');

        crec_u32 s_tkhd = pos;
        pos = crec_box_begin(out, pos, 't','k','h','d');
        crec_put_be32(out + pos, 0x00000002u); pos += 4u; /* in_movie */
        pos = crec_put_zeros(out, pos, 8u);
        crec_put_be32(out + pos, 3u);          pos += 4u; /* track_id = 3 */
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be32(out + pos, movie_dur);   pos += 4u;
        pos = crec_put_zeros(out, pos, 16u);
        pos = crec_put_identity_matrix(out, pos);
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be32(out + pos, 0u);          pos += 4u;
        pos = crec_box_end(out, s_tkhd, pos);

        crec_u32 s_mdia = pos;
        pos = crec_box_begin(out, pos, 'm','d','i','a');

        crec_u32 s_mdhd = pos;
        pos = crec_box_begin(out, pos, 'm','d','h','d');
        pos = crec_put_zeros(out, pos, 12u);
        crec_put_be32(out + pos, CREC_TIMESCALE); pos += 4u;
        crec_put_be32(out + pos, movie_dur);      pos += 4u;
        crec_put_be32(out + pos, 0u);             pos += 4u;
        pos = crec_box_end(out, s_mdhd, pos);

        crec_u32 s_hdlr = pos;
        pos = crec_box_begin(out, pos, 'h','d','l','r');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_4cc (out + pos, 'm','h','l','r'); pos += 4u;
        crec_put_4cc (out + pos, 't','m','c','d'); pos += 4u;
        pos = crec_put_zeros(out, pos, 12u);
        static const char tname[9] = "TimeCode";
        crec_copy(out + pos, tname, 9u); pos += 9u;
        pos = crec_box_end(out, s_hdlr, pos);

        crec_u32 s_minf = pos;
        pos = crec_box_begin(out, pos, 'm','i','n','f');

        /* gmhd -> gmin (24 B) + tmcd -> tcmi */
        crec_u32 s_gmhd = pos;
        pos = crec_box_begin(out, pos, 'g','m','h','d');
        crec_u32 s_gmin = pos;
        pos = crec_box_begin(out, pos, 'g','m','i','n');
        crec_put_be32(out + pos, 0u);          pos += 4u;
        crec_put_be16(out + pos, 0x0040u);     pos += 2u; /* dither copy */
        crec_put_be16(out + pos, 0x8000u);     pos += 2u;
        crec_put_be16(out + pos, 0x8000u);     pos += 2u;
        crec_put_be16(out + pos, 0x8000u);     pos += 2u;
        crec_put_be16(out + pos, 0u);          pos += 2u;
        crec_put_be16(out + pos, 0u);          pos += 2u;
        pos = crec_box_end(out, s_gmin, pos);
        crec_u32 s_gm_tm = pos;
        pos = crec_box_begin(out, pos, 't','m','c','d');
        crec_u32 s_tcmi = pos;
        pos = crec_box_begin(out, pos, 't','c','m','i');
        crec_put_be32(out + pos, 0u);          pos += 4u; /* version/flags */
        crec_put_be16(out + pos, 0u);          pos += 2u; /* font */
        crec_put_be16(out + pos, 0u);          pos += 2u; /* face */
        crec_put_be16(out + pos, 12u);         pos += 2u; /* size */
        crec_put_be16(out + pos, 0u);          pos += 2u; /* reserved */
        crec_put_be16(out + pos, 0xFFFFu);     pos += 2u; /* fg R */
        crec_put_be16(out + pos, 0xFFFFu);     pos += 2u; /* fg G */
        crec_put_be16(out + pos, 0xFFFFu);     pos += 2u; /* fg B */
        crec_put_be16(out + pos, 0u);          pos += 2u; /* bg R */
        crec_put_be16(out + pos, 0u);          pos += 2u; /* bg G */
        crec_put_be16(out + pos, 0u);          pos += 2u; /* bg B */
        out[pos++] = 6u; /* Pascal string "System" */
        static const char fnm[7] = "System";
        crec_copy(out + pos, fnm, 6u);         pos += 6u;
        pos = crec_box_end(out, s_tcmi, pos);
        pos = crec_box_end(out, s_gm_tm, pos);
        pos = crec_box_end(out, s_gmhd, pos);

        pos = crec_put_dinf(out, pos);

        crec_u32 s_stbl = pos;
        pos = crec_box_begin(out, pos, 's','t','b','l');

        /* tmcd sample description (36 B exact, matches QuickTime / FFmpeg) */
        crec_u32 s_stsd = pos;
        pos = crec_box_begin(out, pos, 's','t','s','d');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_u32 s_tmcd = pos;
        pos = crec_box_begin(out, pos, 't','m','c','d');
        pos = crec_put_zeros(out, pos, 6u);
        crec_put_be16(out + pos, 1u);               pos += 2u; /* dref = 1 */
        crec_put_be32(out + pos, 0u);               pos += 4u; /* reserved */
        crec_put_be32(out + pos, 0x00000002u);      pos += 4u; /* 24-hour max, NDF */
        crec_put_be32(out + pos, CREC_TIMESCALE);   pos += 4u; /* timescale = 24000 */
        crec_put_be32(out + pos, frame_delta);      pos += 4u; /* frame_dur = 1000 or 1001 */
        out[pos++] = (crec_u8)CREC_FPS_NOMINAL;                /* number_of_frames = 24 */
        out[pos++] = 0u;                                       /* reserved */
        out[pos++] = 0u; out[pos++] = 0u;                      /* 4-byte align pad */
        pos = crec_box_end(out, s_tmcd, pos);
        pos = crec_box_end(out, s_stsd, pos);

        crec_u32 s_stts = pos;
        pos = crec_box_begin(out, pos, 's','t','t','s');
        crec_put_be32(out + pos, 0u);        pos += 4u;
        crec_put_be32(out + pos, 1u);        pos += 4u;
        crec_put_be32(out + pos, 1u);        pos += 4u;
        crec_put_be32(out + pos, movie_dur); pos += 4u;
        pos = crec_box_end(out, s_stts, pos);

        crec_u32 s_stsc = pos;
        pos = crec_box_begin(out, pos, 's','t','s','c');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        pos = crec_box_end(out, s_stsc, pos);

        crec_u32 s_stsz = pos;
        pos = crec_box_begin(out, pos, 's','t','s','z');
        crec_put_be32(out + pos, 0u); pos += 4u;
        crec_put_be32(out + pos, 4u); pos += 4u;
        crec_put_be32(out + pos, 1u); pos += 4u;
        pos = crec_box_end(out, s_stsz, pos);

        crec_u32 s_stco = pos;
        pos = crec_box_begin(out, pos, 's','t','c','o');
        crec_put_be32(out + pos, 0u);            pos += 4u;
        crec_put_be32(out + pos, 1u);            pos += 4u;
        crec_put_be32(out + pos, tmcd_mdat_off); pos += 4u;
        pos = crec_box_end(out, s_stco, pos);

        pos = crec_box_end(out, s_stbl, pos);
        pos = crec_box_end(out, s_minf, pos);
        pos = crec_box_end(out, s_mdia, pos);
        pos = crec_box_end(out, s_trak, pos);
    }

    pos = crec_box_end(out, s_moov, pos);
    return (pos <= cap) ? pos : 0u;
}

static inline crec_u32 crec_mov_build_moov(crec_u8 *out, crec_u32 cap,
                                           const crec_u32 *v_sizes,
                                           const crec_u32 *v_offs,
                                           const crec_u32 *a_offs,
                                           crec_u32 n_frames,
                                           crec_u32 width, crec_u32 height,
                                           crec_u32 ntsc_23976,
                                           crec_u32 tmcd_mdat_off) {
    return crec_mov_build_moov_ex(out, cap, v_sizes, v_offs, a_offs, (const crec_u32 *)0,
                                  n_frames, width, height, ntsc_23976, tmcd_mdat_off);
}

/* =========================================================================
 * 8. Toast & NATV Corner Pill Helpers (NATV_SRC = 62u, <= 19 ASCII chars!)
 * ========================================================================= */
#include "natv_card_bus.h"

static inline void crec_format_saved_toast_ms(char out[48], crec_u32 seq, crec_u32 total_ms) {
    /* "PRE-REC SAVED * PREC_0001.MOV (5.0S)" (36 chars <= 47!) */
    static const char pfx[] = "PRE-REC SAVED * PREC_";
    crec_u32 p = 0u;
    for (crec_u32 i = 0u; pfx[i] != '\0' && p < 30u; i++) out[p++] = pfx[i];
    crec_u32 n = (seq == 0u) ? 1u : (((seq - 1u) % 9999u) + 1u);
    out[p++] = (char)('0' + ((n / 1000u) % 10u));
    out[p++] = (char)('0' + ((n / 100u)  % 10u));
    out[p++] = (char)('0' + ((n / 10u)   % 10u));
    out[p++] = (char)('0' + (n % 10u));
    static const char mid[] = ".MOV (";
    for (crec_u32 i = 0u; mid[i] != '\0' && p < 40u; i++) out[p++] = mid[i];
    crec_u32 tenths = (total_ms + 50u) / 100u;
    crec_u32 secs = tenths / 10u;
    crec_u32 frac = tenths % 10u;
    if (secs >= 10u) out[p++] = (char)('0' + ((secs / 10u) % 10u));
    out[p++] = (char)('0' + (secs % 10u));
    out[p++] = '.';
    out[p++] = (char)('0' + frac);
    out[p++] = 'S';
    out[p++] = ')';
    out[p] = '\0';
}

static inline void crec_format_saved_toast(char out[48], crec_u32 seq, crec_u32 n_frames) {
    crec_u32 ms = (n_frames * 1000u + (CREC_FPS_NOMINAL / 2u)) / CREC_FPS_NOMINAL;
    crec_format_saved_toast_ms(out, seq, ms);
}

static inline void crec_format_natv_pill(char out[NATV_PILL_TEXT_CAP],
                                         crec_u32 mode, crec_u32 phase,
                                         crec_u32 ring_frames) {
    if (!out) return;
    out[0] = '\0';
    if (phase == CREC_PHASE_FLUSHING) {
        natv_copy_str(out, NATV_PILL_TEXT_CAP, "PRE-REC SAVE");
        return;
    }
    if (phase == CREC_PHASE_REC_YIELD) {
        natv_copy_str(out, NATV_PILL_TEXT_CAP, "PRE-REC HELD");
        return;
    }
    if (!crec_mode_is_armed(mode)) return;

    /* Format crisp live fill readout: "PRE-REC 5.0S" or "PRE-REC 10.0S" */
    crec_u32 target = crec_target_frames_for_mode(mode);
    crec_u32 show_f = (ring_frames > target) ? target : ring_frames;
    crec_u32 tenths = (show_f * 10u + (CREC_FPS_NOMINAL / 2u)) / CREC_FPS_NOMINAL;
    crec_u32 secs   = tenths / 10u;
    crec_u32 frac   = tenths % 10u;

    static const char pfx[] = "PRE-REC ";
    crec_u32 p = 0u;
    for (crec_u32 i = 0u; pfx[i] != '\0' && p + 6u < NATV_PILL_TEXT_CAP; i++) out[p++] = pfx[i];
    if (secs >= 10u) {
        out[p++] = (char)('0' + ((secs / 10u) % 10u));
        out[p++] = (char)('0' + (secs % 10u));
        out[p++] = '.';
        out[p++] = (char)('0' + frac);
        out[p++] = 'S';
    } else {
        out[p++] = (char)('0' + secs);
        out[p++] = '.';
        out[p++] = (char)('0' + frac);
        out[p++] = 'S';
    }
    out[p] = '\0';
}

static inline natv_u32 crec_natv_publish_pill(crec_u64 appfw_base,
                                              crec_u32 mode, crec_u32 phase,
                                              crec_u32 prog_cur, crec_u32 prog_max,
                                              crec_u32 ring_frames) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    if (phase != CREC_PHASE_FLUSHING && phase != CREC_PHASE_REC_YIELD && !crec_mode_is_armed(mode)) {
        (void)natv_clear_pill(bus, CREC_NATV_SRC_ID);
        return 0u;
    }
    char text[NATV_PILL_TEXT_CAP];
    crec_format_natv_pill(text, mode, phase, ring_frames);
    if (text[0] == '\0') {
        (void)natv_clear_pill(bus, CREC_NATV_SRC_ID);
        return 0u;
    }
    natv_u32 accent = NATV_ACCENT_TEAL;
    if (phase == CREC_PHASE_FLUSHING)       accent = NATV_ACCENT_GOLD;
    else if (phase == CREC_PHASE_REC_YIELD) accent = NATV_ACCENT_CYAN;
    if (prog_max == 0u) prog_max = 1u;
    if (prog_cur > prog_max) prog_cur = prog_max;
    return natv_publish_pill(bus, CREC_NATV_SRC_ID, accent,
                             NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG,
                             prog_cur, prog_max, text);
}

static inline void crec_natv_clear(crec_u64 appfw_base) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return;
    (void)natv_clear_pill(bus, CREC_NATV_SRC_ID);
}

/* =========================================================================
 * 9. Sleek Cinema Line Minimal Top-Bar `PRE` Indicator (0 Bulky Corner Cards!)
 *    - Strictly inside safe zone y=[42..431] on 480p LCD (EVF scaled [68..689])
 *    - 0 px overlap on Sony bottom bar y >= 432!
 *    - Porter-Duff UNDER Sony HUD (opaque Sony icons stay 100% verbatim!)
 *    - Compact status: "PRE 3S" / "PRE 5S" / "PRE 10S" + flashing amber dot while saving!
 * ========================================================================= */
static inline void crec_compute_safe_zone(crec_u32 bmp_h, crec_u32 *out_y0, crec_u32 *out_y1) {
    crec_u32 y0, y1;
    if (bmp_h == 480u) {
        y0 = CREC_SAFE_Y_MIN;
        y1 = CREC_SAFE_Y_MAX;
    } else if (bmp_h > 48u) {
        y0 = (bmp_h * CREC_SAFE_Y_MIN + 479u) / 480u;
        y1 = (bmp_h * CREC_SAFE_Y_MAX) / 480u;
        if (y1 >= bmp_h) y1 = bmp_h - 1u;
        if (y0 >= y1) { y0 = 0u; y1 = bmp_h - 1u; }
    } else {
        y0 = 0u;
        y1 = (bmp_h > 0u) ? (bmp_h - 1u) : 0u;
    }
    *out_y0 = y0;
    *out_y1 = y1;
}

static inline crec_u16 crec_under_rgba4444(crec_u16 dst_hud, crec_u16 src_px) {
    crec_u32 sa = (crec_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    crec_u32 da = (crec_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud;
    crec_u32 inv = 15u - da;
    crec_u32 wd = da * 15u, ws = sa * inv, oa = wd + ws;
    if (oa == 0u) return 0u;
    crec_u32 h = oa >> 1u;
    crec_u32 r = (((dst_hud >> 12u) & 0xFu) * wd + ((src_px >> 12u) & 0xFu) * ws + h) / oa;
    crec_u32 g = (((dst_hud >>  8u) & 0xFu) * wd + ((src_px >>  8u) & 0xFu) * ws + h) / oa;
    crec_u32 b = (((dst_hud >>  4u) & 0xFu) * wd + ((src_px >>  4u) & 0xFu) * ws + h) / oa;
    crec_u32 a = (oa + 7u) / 15u;
    if (r > 15u) r = 15u;
    if (g > 15u) g = 15u;
    if (b > 15u) b = 15u;
    if (a > 15u) a = 15u;
    return (crec_u16)((r << 12u) | (g << 8u) | (b << 4u) | a);
}

static inline crec_u32 crec_under_abgr8888(crec_u32 dst_hud, crec_u16 src_px) {
    crec_u32 sa4 = (crec_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    crec_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;
    crec_u32 sr = ((crec_u32)((src_px >> 12u) & 0xFu)) * 17u;
    crec_u32 sg = ((crec_u32)((src_px >>  8u) & 0xFu)) * 17u;
    crec_u32 sb = ((crec_u32)((src_px >>  4u) & 0xFu)) * 17u;
    crec_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    crec_u32 inv = 255u - da;
    crec_u32 wd = da * 255u, ws = sa * inv, oa = wd + ws;
    if (oa == 0u) return 0u;
    crec_u32 h = oa >> 1u;
    crec_u32 r = ((dst_hud & 0xFFu) * wd + sr * ws + h) / oa;
    crec_u32 g = (((dst_hud >> 8u) & 0xFFu) * wd + sg * ws + h) / oa;
    crec_u32 b = (((dst_hud >> 16u) & 0xFFu) * wd + sb * ws + h) / oa;
    crec_u32 a = (oa + 127u) / 255u;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    if (a > 255u) a = 255u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static inline void crec_plot_under(void *dst_virt, crec_u32 bmp_w, crec_u32 bmp_h,
                                   crec_u32 rowpx, crec_u32 fmt,
                                   crec_u32 x, crec_u32 y,
                                   crec_u32 safe_y0, crec_u32 safe_y1, crec_u16 c16) {
    if (x >= bmp_w || y >= bmp_h || y < safe_y0 || y > safe_y1) return;
    if (fmt == 1u) {
        crec_u16 *p = (crec_u16 *)dst_virt + y * rowpx + x;
        *p = crec_under_rgba4444(*p, c16);
    } else if (fmt == 2u) {
        crec_u32 *p = (crec_u32 *)dst_virt + y * rowpx + x;
        *p = crec_under_abgr8888(*p, c16);
    }
}

/* Format sleek 1-word Cinema Line top-bar label: "PRE 3S" / "PRE 5S" / "PRE 10S" / "PRE" */
static inline crec_u32 crec_format_pre_badge(char dst[8], crec_u32 mode, crec_u32 phase) {
    dst[0] = '\0';
    if (phase != CREC_PHASE_FLUSHING && phase != CREC_PHASE_REC_YIELD && !crec_mode_is_armed(mode)) {
        return 0u;
    }
    dst[0] = 'P'; dst[1] = 'R'; dst[2] = 'E';
    if (phase == CREC_PHASE_FLUSHING || phase == CREC_PHASE_REC_YIELD) {
        dst[3] = '\0';
        return 3u;
    }
    dst[3] = ' ';
    if (mode == CREC_ROW_3S) {
        dst[4] = '3'; dst[5] = 'S'; dst[6] = '\0'; return 6u;
    }
    if (mode == CREC_ROW_5S) {
        dst[4] = '5'; dst[5] = 'S'; dst[6] = '\0'; return 6u;
    }
    dst[4] = '1'; dst[5] = '0'; dst[6] = 'S'; dst[7] = '\0';
    return 7u;
}

/* Ultra-compact 8-glyph 5x7 font subset ("0135EPRS") for zero-bloat Cinema Line `PRE` indicator */
static inline void crec_pre_glyph_5x7(char ch, crec_u8 rows[7]) {
    for (crec_u32 i = 0u; i < 7u; i++) rows[i] = 0u;
    static const char k_ch[8] = { '0','1','3','5','E','P','R','S' };
    static const crec_u8 k_bm[8][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
        {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, /* 3 */
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
        {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
    };
    for (crec_u32 i = 0u; i < 8u; i++) {
        if (k_ch[i] == ch) {
            for (crec_u32 r = 0u; r < 7u; r++) rows[r] = k_bm[i][r];
            return;
        }
    }
}

/* Render minimal frameless Cinema Line `PRE` top-bar indicator strictly inside [safe_y0..safe_y1] */
static inline crec_u32 crec_draw_pre_indicator_offbitmap(
    void *dst_virt, crec_u32 bmp_w, crec_u32 bmp_h, crec_u32 rowpx, crec_u32 fmt,
    crec_u32 mode, crec_u32 phase, crec_u32 ring_count, crec_u32 ring_target, crec_u32 flash_on)
{
    if (!dst_virt || (fmt != 1u && fmt != 2u) || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) {
        return 0u;
    }
    char lbl[8];
    crec_u32 nch = crec_format_pre_badge(lbl, mode, phase);
    if (nch == 0u) return 0u;

    crec_u32 sy0 = 0u, sy1 = 0u;
    crec_compute_safe_zone(bmp_h, &sy0, &sy1);
    crec_u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;

    /* Compact top-left safe-zone placement: y=45..54 on 480p LCD (0 px outside [42..431]!) */
    crec_u32 x0 = 12u * sc;
    crec_u32 y0 = sy0 + 3u * sc;
    if (y0 + 8u * sc > sy1) return 0u;

    const crec_u16 c_shd  = 0x111Du; /* Subtle 1 px dark optical drop shadow */
    const crec_u16 c_wht  = 0xFFFEu; /* Crisp Cinema Line white text */
    const crec_u16 c_amb  = 0xFA2Fu; /* Flashing Cinema amber (#F5A623) while saving */
    const crec_u16 c_dim  = 0x420Fu; /* Dim amber off-phase during save flash */
    const crec_u16 c_teal = 0x3EDFu; /* Ready rolling teal dot */
    const crec_u16 c_cyan = 0x3BFFu; /* Held during REC yield */
    const crec_u16 c_fill = 0x89AFu; /* Filling ring indicator dot */

    crec_u16 dot_col = c_fill;
    crec_u16 txt_col = c_wht;
    if (phase == CREC_PHASE_FLUSHING) {
        dot_col = flash_on ? c_amb : c_dim;
        txt_col = c_amb;
    } else if (phase == CREC_PHASE_REC_YIELD) {
        dot_col = c_cyan;
    } else if (ring_target > 0u && ring_count >= ring_target) {
        dot_col = c_teal;
    }

    /* Two-pass Porter-Duff UNDER: pass 0 draws foreground (dot + crisp text),
     * pass 1 draws 1 px dark drop shadow strictly behind non-foreground transparent pixels! */
    for (crec_u32 pass = 0u; pass < 2u; pass++) {
        crec_u32 off = (pass == 0u) ? 0u : sc;
        crec_u16 dc  = (pass == 0u) ? dot_col : c_shd;
        crec_u16 tc  = (pass == 0u) ? txt_col : c_shd;
        for (crec_u32 dy = 0u; dy < 5u; dy++) {
            for (crec_u32 dx = 0u; dx < 5u; dx++) {
                if ((dx == 0u || dx == 4u) && (dy == 0u || dy == 4u)) continue;
                for (crec_u32 ky = 0u; ky < sc; ky++) {
                    for (crec_u32 kx = 0u; kx < sc; kx++) {
                        crec_plot_under(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                        x0 + dx * sc + kx + off,
                                        y0 + (dy + 1u) * sc + ky + off, sy0, sy1, dc);
                    }
                }
            }
        }
        crec_u32 tx = x0 + 8u * sc;
        for (crec_u32 i = 0u; i < nch; i++) {
            crec_u8 g[7];
            crec_pre_glyph_5x7(lbl[i], g);
            for (crec_u32 r = 0u; r < 7u; r++) {
                for (crec_u32 c = 0u; c < 5u; c++) {
                    if ((g[r] >> (4u - c)) & 1u) {
                        for (crec_u32 ky = 0u; ky < sc; ky++) {
                            for (crec_u32 kx = 0u; kx < sc; kx++) {
                                crec_plot_under(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                                tx + c * sc + kx + off,
                                                y0 + r * sc + ky + off, sy0, sy1, tc);
                            }
                        }
                    }
                }
            }
            tx += (lbl[i] == ' ') ? (4u * sc) : (6u * sc);
        }
    }
    return 1u;
}

/* =========================================================================
 * 10. QuickTime `.MOV` Video Index Parser & Native On-Camera Clip Review HUD
 * ========================================================================= */
static inline crec_u32 crec_mov_find_child(const crec_u8 *buf, crec_u32 start, crec_u32 end,
                                           char a, char b, char c, char d, crec_u32 *out_sz) {
    crec_u32 p = start;
    while (p + 8u <= end) {
        crec_u32 sz = crec_get_be32(buf + p);
        if (sz < 8u || sz > end - p) return 0u;
        if (buf[p + 4u] == (crec_u8)a && buf[p + 5u] == (crec_u8)b &&
            buf[p + 6u] == (crec_u8)c && buf[p + 7u] == (crec_u8)d) {
            if (out_sz) *out_sz = sz;
            return p;
        }
        p += sz;
    }
    return 0u;
}

/* Parse `moov` box of a PREC_####.MOV clip to extract frame offsets, sizes, optional per-frame ms durations, width & height.
 * Returns frame count (1..max_frames) on success, 0 on invalid/corrupt moov. */
static inline crec_u32 crec_mov_parse_video_index_ex(const crec_u8 *moov, crec_u32 moov_len,
                                                     crec_u32 *v_offs, crec_u32 *v_sizes,
                                                     crec_u32 *v_durs_ms, crec_u32 max_frames,
                                                     crec_u32 *out_w, crec_u32 *out_h) {
    if (!moov || moov_len < 64u || !v_offs || !v_sizes || max_frames == 0u) return 0u;
    crec_u32 msz = crec_get_be32(moov);
    if (msz < 64u || msz > moov_len || moov[4] != 'm' || moov[5] != 'o' || moov[6] != 'o' || moov[7] != 'v') return 0u;
    crec_u32 tp = 8u;
    while (tp + 8u <= msz) {
        crec_u32 bsz = crec_get_be32(moov + tp);
        if (bsz < 8u || bsz > msz - tp) break;
        if (moov[tp + 4u] == 't' && moov[tp + 5u] == 'r' && moov[tp + 6u] == 'a' && moov[tp + 7u] == 'k') {
            crec_u32 md_sz = 0u;
            crec_u32 p_md = crec_mov_find_child(moov, tp + 8u, tp + bsz, 'm','d','i','a', &md_sz);
            if (p_md) {
                crec_u32 hd_sz = 0u, mi_sz = 0u, mh_sz = 0u;
                crec_u32 p_mh = crec_mov_find_child(moov, p_md + 8u, p_md + md_sz, 'm','d','h','d', &mh_sz);
                crec_u32 p_hd = crec_mov_find_child(moov, p_md + 8u, p_md + md_sz, 'h','d','l','r', &hd_sz);
                crec_u32 p_mi = crec_mov_find_child(moov, p_md + 8u, p_md + md_sz, 'm','i','n','f', &mi_sz);
                if (p_hd && hd_sz >= 20u && p_mi &&
                    moov[p_hd + 16u] == 'v' && moov[p_hd + 17u] == 'i' &&
                    moov[p_hd + 18u] == 'd' && moov[p_hd + 19u] == 'e') {
                    crec_u32 ts = (p_mh && mh_sz >= 24u) ? crec_get_be32(moov + p_mh + 20u) : CREC_TIMESCALE;
                    if (ts == 0u) ts = CREC_TIMESCALE;
                    crec_u32 sb_sz = 0u;
                    crec_u32 p_sb = crec_mov_find_child(moov, p_mi + 8u, p_mi + mi_sz, 's','t','b','l', &sb_sz);
                    if (!p_sb) return 0u;
                    crec_u32 sd_sz = 0u, ts_sz = 0u, sz_sz = 0u, co_sz = 0u;
                    crec_u32 p_sd = crec_mov_find_child(moov, p_sb + 8u, p_sb + sb_sz, 's','t','s','d', &sd_sz);
                    crec_u32 p_ts = crec_mov_find_child(moov, p_sb + 8u, p_sb + sb_sz, 's','t','t','s', &ts_sz);
                    crec_u32 p_sz = crec_mov_find_child(moov, p_sb + 8u, p_sb + sb_sz, 's','t','s','z', &sz_sz);
                    crec_u32 p_co = crec_mov_find_child(moov, p_sb + 8u, p_sb + sb_sz, 's','t','c','o', &co_sz);
                    if (!p_sd || sd_sz < 52u || !p_sz || sz_sz < 20u || !p_co || co_sz < 16u) return 0u;
                    crec_u32 nf_sz = crec_get_be32(moov + p_sz + 16u);
                    crec_u32 nf_co = crec_get_be32(moov + p_co + 12u);
                    crec_u32 nf = (nf_sz < nf_co) ? nf_sz : nf_co;
                    if (nf == 0u) return 0u;
                    if (nf > max_frames) nf = max_frames;
                    if (20u + nf * 4u > sz_sz || 16u + nf * 4u > co_sz) return 0u;
                    for (crec_u32 i = 0u; i < nf; i++) {
                        crec_u32 vs = crec_get_be32(moov + p_sz + 20u + i * 4u);
                        crec_u32 vo = crec_get_be32(moov + p_co + 16u + i * 4u);
                        if (vs < 32u || vs > CREC_FRAME_MAX_BYTES || vo < 28u) return 0u;
                        v_sizes[i] = vs;
                        v_offs[i]  = vo;
                        if (v_durs_ms) v_durs_ms[i] = 42u;
                    }
                    if (v_durs_ms && p_ts && ts_sz >= 16u) {
                        crec_u32 n_ent = crec_get_be32(moov + p_ts + 12u);
                        crec_u32 fi = 0u;
                        for (crec_u32 e = 0u; e < n_ent && fi < nf && 16u + (e + 1u) * 8u <= ts_sz; e++) {
                            crec_u32 rc  = crec_get_be32(moov + p_ts + 16u + e * 8u);
                            crec_u32 dt  = crec_get_be32(moov + p_ts + 20u + e * 8u);
                            crec_u32 dms = (crec_u32)(((crec_u64)dt * 1000ULL + (crec_u64)(ts >> 1u)) / (crec_u64)ts);
                            if (dms < 20u) dms = 20u;
                            if (dms > 500u) dms = 500u;
                            for (crec_u32 r = 0u; r < rc && fi < nf; r++) v_durs_ms[fi++] = dms;
                        }
                    }
                    if (out_w) *out_w = crec_get_be16(moov + p_sd + 48u);
                    if (out_h) *out_h = crec_get_be16(moov + p_sd + 50u);
                    return nf;
                }
            }
        }
        tp += bsz;
    }
    return 0u;
}

static inline crec_u32 crec_mov_parse_video_index(const crec_u8 *moov, crec_u32 moov_len,
                                                  crec_u32 *v_offs, crec_u32 *v_sizes,
                                                  crec_u32 max_frames,
                                                  crec_u32 *out_w, crec_u32 *out_h) {
    return crec_mov_parse_video_index_ex(moov, moov_len, v_offs, v_sizes, (crec_u32 *)0,
                                         max_frames, out_w, out_h);
}

/* Compact uppercase + digit 5x7 font for on-camera Pre-Rec Review transport HUD */
static inline void crec_rev_glyph_5x7(char ch, crec_u8 rows[7]) {
    for (crec_u32 i = 0u; i < 7u; i++) rows[i] = 0u;
    static const char k_c[38] = "0123456789ABCDEFIKLMNOPRSTUVWXY.:/_<>";
    static const crec_u8 k_b[37][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E},
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
        {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
        {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},
        {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
        {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
        {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
        {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x0A,0x0A,0x04},
        {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
        {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
        {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x01,0x02,0x02,0x04,0x08,0x08,0x10},
        {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, {0x02,0x04,0x08,0x10,0x08,0x04,0x02},
        {0x08,0x04,0x02,0x01,0x02,0x04,0x08},
    };
    for (crec_u32 i = 0u; i < 37u; i++) {
        if (k_c[i] == ch) { for (crec_u32 r = 0u; r < 7u; r++) rows[r] = k_b[i][r]; return; }
    }
}

static inline crec_u32 crec_rgba4444_to_abgr8888(crec_u16 c16) {
    crec_u32 r = ((crec_u32)((c16 >> 12u) & 0xFu)) * 17u;
    crec_u32 g = ((crec_u32)((c16 >>  8u) & 0xFu)) * 17u;
    crec_u32 b = ((crec_u32)((c16 >>  4u) & 0xFu)) * 17u;
    crec_u32 a = ((crec_u32)(c16 & 0xFu)) * 17u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static inline void crec_plot_over(void *dst_virt, crec_u32 bmp_w, crec_u32 bmp_h,
                                  crec_u32 rowpx, crec_u32 fmt, crec_u32 x, crec_u32 y, crec_u16 c16) {
    if (x >= bmp_w || y >= bmp_h) return;
    if (fmt == 1u) ((crec_u16 *)dst_virt)[y * rowpx + x] = c16;
    else if (fmt == 2u) ((crec_u32 *)dst_virt)[y * rowpx + x] = crec_rgba4444_to_abgr8888(c16);
}

static inline void crec_draw_rev_str(void *dst_virt, crec_u32 bmp_w, crec_u32 bmp_h,
                                     crec_u32 rowpx, crec_u32 fmt, crec_u32 x, crec_u32 y,
                                     crec_u32 sc, crec_u16 col, const char *s) {
    crec_u32 cx = x;
    for (crec_u32 i = 0u; s[i] != '\0'; i++) {
        crec_u8 g[7]; crec_rev_glyph_5x7(s[i], g);
        for (crec_u32 r = 0u; r < 7u; r++) {
            for (crec_u32 c = 0u; c < 5u; c++) {
                if ((g[r] >> (4u - c)) & 1u) {
                    for (crec_u32 ky = 0u; ky < sc; ky++)
                        for (crec_u32 kx = 0u; kx < sc; kx++)
                            crec_plot_over(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                           cx + c * sc + kx, y + r * sc + ky, col);
                }
            }
        }
        cx += (s[i] == ' ') ? (4u * sc) : (6u * sc);
    }
}

static inline crec_u16 crec_bayer_abgr_to_4444(crec_u32 p32, crec_u32 x, crec_u32 y) {
    static const crec_u8 k_bayer4[16] = {
         0u,  8u,  2u, 10u,
        12u,  4u, 14u,  6u,
         3u, 11u,  1u,  9u,
        15u,  7u, 13u,  5u,
    };
    crec_u32 bias = (crec_u32)k_bayer4[((y & 3u) << 2u) | (x & 3u)] * 16u + 8u;
    crec_u32 tr = ((p32 >>  0u) & 0xFFu) * 15u + bias;
    crec_u32 tg = ((p32 >>  8u) & 0xFFu) * 15u + bias;
    crec_u32 tb = ((p32 >> 16u) & 0xFFu) * 15u + bias;
    crec_u32 r4 = (tr + 1u + (tr >> 8u)) >> 8u;
    crec_u32 g4 = (tg + 1u + (tg >> 8u)) >> 8u;
    crec_u32 b4 = (tb + 1u + (tb >> 8u)) >> 8u;
    if (r4 > 15u) r4 = 15u;
    if (g4 > 15u) g4 = 15u;
    if (b4 > 15u) b4 = 15u;
    return (crec_u16)((r4 << 12u) | (g4 << 8u) | (b4 << 4u) | 0xFu);
}

/* Render full-screen in-camera Pre-Rec clip review player (8-bit ABGR8888 + native 4x4 Bayer dither + true duration HUD) */
static inline crec_u32 crec_draw_review_overlay_offbitmap_ex(
    void *dst_virt, crec_u32 bmp_w, crec_u32 bmp_h, crec_u32 rowpx, crec_u32 fmt,
    const crec_u32 *src_fb, crec_u32 src_w, crec_u32 src_h,
    crec_u32 seq, crec_u32 from_sd, crec_u32 cur_frame, crec_u32 total_frames,
    crec_u32 cur_ms, crec_u32 tot_ms, crec_u32 paused)
{
    if (!dst_virt || !src_fb || src_w < 16u || src_h < 16u || src_w > CREC_REV_MAX_W || src_h > CREC_REV_MAX_H)
        return 0u;
    if ((fmt != 1u && fmt != 2u) || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;

    crec_u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;
    crec_u32 top_h = 26u * sc, bot_h = 44u * sc;
    crec_u32 avail_h = (bmp_h > top_h + bot_h) ? (bmp_h - top_h - bot_h) : bmp_h;
    /* Aspect-preserving fit inside [0..bmp_w) x [top_h..top_h+avail_h) */
    crec_u32 dw = bmp_w;
    crec_u32 dh = (dw * src_h) / src_w;
    if (dh > avail_h) { dh = avail_h; dw = (dh * src_w) / src_h; }
    if (dw > bmp_w) dw = bmp_w;
    crec_u32 vx0 = (bmp_w - dw) >> 1u;
    crec_u32 vy0 = top_h + ((avail_h - dh) >> 1u);

    /* Fill full screen with opaque dark cinema slate (0x000Fu) and blit 8-bit frame with 4x4 Ordered Bayer Dither */
    const crec_u16 c_bg   = 0x000Fu;
    const crec_u32 c_bg32 = 0xFF000000u;
    for (crec_u32 y = 0u; y < bmp_h; y++) {
        int in_v = (y >= vy0 && y < vy0 + dh) ? 1 : 0;
        const crec_u32 *srow = in_v ? (src_fb + (((y - vy0) * src_h) / dh) * src_w) : (const crec_u32 *)0;
        if (fmt == 1u) {
            crec_u16 *drow = (crec_u16 *)dst_virt + y * rowpx;
            for (crec_u32 x = 0u; x < bmp_w; x++) {
                if (in_v && x >= vx0 && x < vx0 + dw) {
                    crec_u32 sx = ((x - vx0) * src_w) / dw;
                    drow[x] = crec_bayer_abgr_to_4444(srow[sx], x, y);
                } else {
                    drow[x] = c_bg;
                }
            }
        } else {
            crec_u32 *drow = (crec_u32 *)dst_virt + y * rowpx;
            for (crec_u32 x = 0u; x < bmp_w; x++) {
                if (in_v && x >= vx0 && x < vx0 + dw) {
                    drow[x] = srow[((x - vx0) * src_w) / dw];
                } else {
                    drow[x] = c_bg32;
                }
            }
        }
    }

    /* Top header bar: PREC_####.MOV or RAM PRE-ROLL + true 1.00x duration + PLAY/PAUSE status */
    char hdr[40];
    crec_u32 hp = 0u;
    if (from_sd) {
        static const char s_sd[] = "PREC_";
        for (crec_u32 i = 0u; s_sd[i]; i++) hdr[hp++] = s_sd[i];
        crec_u32 n = (seq == 0u) ? 1u : (((seq - 1u) % 9999u) + 1u);
        hdr[hp++] = (char)('0' + ((n / 1000u) % 10u));
        hdr[hp++] = (char)('0' + ((n / 100u) % 10u));
        hdr[hp++] = (char)('0' + ((n / 10u) % 10u));
        hdr[hp++] = (char)('0' + (n % 10u));
        hdr[hp++] = '.'; hdr[hp++] = 'M'; hdr[hp++] = 'O'; hdr[hp++] = 'V';
    } else {
        static const char s_ram[] = "RAM PRE-ROLL";
        for (crec_u32 i = 0u; s_ram[i]; i++) hdr[hp++] = s_ram[i];
    }
    hdr[hp++] = ' '; hdr[hp++] = ' ';
    crec_u32 cur_t = (tot_ms > 0u) ? ((cur_ms + 50u) / 100u) : (((cur_frame + 1u) * 10u + 12u) / CREC_FPS_NOMINAL);
    crec_u32 tot_t = (tot_ms > 0u) ? ((tot_ms + 50u) / 100u) : ((total_frames * 10u + 12u) / CREC_FPS_NOMINAL);
    if (cur_t / 10u >= 10u) hdr[hp++] = (char)('0' + ((cur_t / 100u) % 10u));
    hdr[hp++] = (char)('0' + ((cur_t / 10u) % 10u)); hdr[hp++] = '.';
    hdr[hp++] = (char)('0' + (cur_t % 10u)); hdr[hp++] = '/';
    if (tot_t / 10u >= 10u) hdr[hp++] = (char)('0' + ((tot_t / 100u) % 10u));
    hdr[hp++] = (char)('0' + ((tot_t / 10u) % 10u)); hdr[hp++] = '.';
    hdr[hp++] = (char)('0' + (tot_t % 10u)); hdr[hp++] = 'S';
    hdr[hp] = '\0';
    crec_draw_rev_str(dst_virt, bmp_w, bmp_h, rowpx, fmt, 14u * sc, 9u * sc, sc, 0xFFFFu, hdr);
    static const char s_play[]  = "PLAY";
    static const char s_pause[] = "PAUSE";
    crec_draw_rev_str(dst_virt, bmp_w, bmp_h, rowpx, fmt, bmp_w - 48u * sc, 9u * sc, sc,
                      paused ? 0xFA2Fu : 0x3EDFu, paused ? s_pause : s_play);

    /* Bottom transport bar + progress scrubber */
    crec_u32 bx0 = 20u * sc, bx1 = bmp_w - 20u * sc;
    crec_u32 by0 = bmp_h - 32u * sc, bh = 5u * sc;
    crec_u32 bw = (bx1 > bx0) ? (bx1 - bx0) : 1u;
    crec_u32 fill = (total_frames > 0u) ? (((cur_frame + 1u) * bw) / total_frames) : 0u;
    if (fill > bw) fill = bw;
    for (crec_u32 y = by0; y < by0 + bh; y++) {
        for (crec_u32 x = bx0; x < bx1; x++) {
            crec_plot_over(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, y,
                           (x - bx0 < fill) ? 0x3EDFu : 0x333Fu);
        }
    }
    static const char s_hint[] = "< > STEP   OK PAUSE   C2/S1 EXIT";
    crec_draw_rev_str(dst_virt, bmp_w, bmp_h, rowpx, fmt, 20u * sc, bmp_h - 18u * sc, sc, 0xCCCFu, s_hint);
    return 1u;
}

static inline crec_u32 crec_draw_review_overlay_offbitmap(
    void *dst_virt, crec_u32 bmp_w, crec_u32 bmp_h, crec_u32 rowpx, crec_u32 fmt,
    const crec_u32 *src_fb, crec_u32 src_w, crec_u32 src_h,
    crec_u32 seq, crec_u32 from_sd, crec_u32 cur_frame, crec_u32 total_frames, crec_u32 paused)
{
    return crec_draw_review_overlay_offbitmap_ex(
        dst_virt, bmp_w, bmp_h, rowpx, fmt, src_fb, src_w, src_h,
        seq, from_sd, cur_frame, total_frames, 0u, 0u, paused);
}

#endif /* WAVE50_CACHE_REC_CORE_H */
