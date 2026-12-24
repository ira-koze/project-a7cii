/*
 * ref_storyboard_core.h — Wave 32 Breakthrough #2:
 *                         SD-Card External Storyboard / Movie-Frame Reference Ghost Importer
 *                         ('.CLGR' compact <= 120 KB binary + streaming CRC32 loader +
 *                          Onion-Skin 25%/40%, Split-Wipe 50%, & Sobel Cyan Edge-Contour)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly freestanding integer C11:
 *   - 0 floating-point arithmetic, 0 FP/SIMD registers, 0 malloc, 0 libc, 0 libm
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 mutable globals, 0 NVRAM writes, 0 M4ROOT touches
 *   - AArch64 SD I/O uses O_DIRECTORY = 0x4000 (never x86_64 0x10000!)
 *   - Porter-Duff UNDER compositing (`dst_hud OVER src_ghost`) strictly inside
 *     16:9 safe zone y = 60..419 (0 px overlap on Sony top bar y < 48 & bottom bar y >= 432)
 */
#ifndef WAVE32_REF_STORYBOARD_CORE_H
#define WAVE32_REF_STORYBOARD_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * '.CLGR' Compact External Reference File Format (<= 120 KiB = 122,880 B)
 * ========================================================================= */
#define REF_CLGR_MAGIC            0x52474C43u /* 'CLGR' little-endian */
#define REF_CLGR_VERSION          1u
#define REF_CLGR_HDR_BYTES        32u
#define REF_CLGR_MAX_FILE_BYTES   122880u     /* 120 KiB hard budget */
#define REF_CLGR_MAX_PAYLOAD      (REF_CLGR_MAX_FILE_BYTES - REF_CLGR_HDR_BYTES) /* 122,848 B */

#define REF_SLOT_MIN              1u
#define REF_SLOT_MAX              4u

#define REF_OSD_W                 640u
#define REF_OSD_H                 480u
#define REF_SAFE_Y_MIN            48u         /* Sony top bar: y = 0..47 */
#define REF_SAFE_Y_MAX            431u        /* Sony bottom bar: y = 432..479 */
#define REF_ACTIVE_Y0             60u         /* 16:9 active video top on 640x480 */
#define REF_ACTIVE_H              360u        /* 16:9 active video height (y = 60..419) */

#define REF_DIVIDER_RGBA4444      0xFFCAu     /* 2 px warm gold Split-Wipe hairline */

/* Linux AArch64 ABI constants for freestanding SD loader */
#define REF_A64_AT_FDCWD          (-100L)
#define REF_A64_NR_OPENAT         56L
#define REF_A64_NR_CLOSE          57L
#define REF_A64_NR_READ           63L
#define REF_A64_O_RDONLY          0x0000L
#define REF_A64_O_DIRECTORY       0x4000L     /* AArch64 O_DIRECTORY (0x10000 is O_DIRECT!) */

/* Pixel payload formats (all strictly <= 115,200 B payload -> <= 115,232 B file <= 120 KiB!) */
typedef enum {
    REF_FMT_RGBA4444_320x180 = 0, /* 320x180 x 2 B = 115,200 B full-color storyboard/still */
    REF_FMT_LUMA8_320x180    = 1, /* 320x180 x 1 B =  57,600 B 8-bit grayscale storyboard */
    REF_FMT_EDGE4_640x360    = 2, /* 640x360 / 2 B = 115,200 B 4-bit native Sobel edge map */
    REF_FMT_LUMA4_640x360    = 3  /* 640x360 / 2 B = 115,200 B 4-bit native 640x360 luma */
} ref_clgr_fmt_t;

/* In-camera ghost compositing modes */
typedef enum {
    REF_MODE_OFF           = 0,
    REF_MODE_ONION_25      = 1, /* 25% opacity Bayer-dithered reference overlay */
    REF_MODE_ONION_40      = 2, /* 40% opacity reference overlay */
    REF_MODE_SPLIT_WIPE_50 = 3, /* 50/50 opaque reference left + 2 px gold divider + live right */
    REF_MODE_SOBEL_CYAN    = 4  /* Pure-integer Sobel edge-contour in crisp CYAN hairline */
} ref_render_mode_t;

/* Strict loader/validation error codes */
typedef enum {
    REF_ERR_OK          = 0,
    REF_ERR_NULL        = 1,
    REF_ERR_BAD_MAGIC   = 2,
    REF_ERR_BAD_VERSION = 3,
    REF_ERR_BAD_FORMAT  = 4,
    REF_ERR_BAD_DIMS    = 5,
    REF_ERR_OVERSIZED   = 6,
    REF_ERR_TRUNCATED   = 7,
    REF_ERR_HEADER_CRC  = 8,
    REF_ERR_PAYLOAD_CRC = 9,
    REF_ERR_BAD_SLOT    = 10,
    REF_ERR_BAD_PATH    = 11,
    REF_ERR_IO          = 12
} ref_err_t;

/* Parsed 32-byte '.CLGR' header */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t format;
    uint16_t width;
    uint16_t height;
    uint32_t payload_bytes;
    uint32_t payload_crc32;
    uint32_t header_crc32;
    char     title[8]; /* 7 sanitized ASCII chars + NUL */
} ref_clgr_hdr_t;

/* Render telemetry counters for diagnostics & automated verification */
typedef struct {
    uint32_t drawn_px;       /* Total non-transparent overlay pixels composited */
    uint32_t edge_px;        /* Sobel cyan edge contour pixels emitted */
    uint32_t top_bar_px;     /* Pixels written at y < 48 (MUST always be 0!) */
    uint32_t bot_bar_px;     /* Pixels written at y >= 432 (MUST always be 0!) */
} ref_render_stats_t;

/* Bounded static/mmap streaming context (0 malloc, ~116 KB!) */
typedef struct {
    uint32_t       loaded;
    uint32_t       slot;           /* 1..4 if loaded from SD slot, 0 if memory buffer */
    uint32_t       hdr_pos;
    uint32_t       pay_pos;
    uint32_t       running_crc;    /* Incremental CRC-32 state while streaming */
    uint32_t       last_err;       /* ref_err_t */
    uint8_t        hdr_raw[REF_CLGR_HDR_BYTES];
    ref_clgr_hdr_t hdr;
    uint8_t        payload[REF_CLGR_MAX_PAYLOAD]; /* 122,848 B max */
} ref_storyboard_ctx_t;

/* =========================================================================
 * CRC-32, Path Validation & Streaming Loader API
 * ========================================================================= */
uint32_t ref_crc32_update(uint32_t crc_state, const uint8_t *data, uint32_t len);
uint32_t ref_crc32_final(uint32_t crc_state);
uint32_t ref_crc32(const uint8_t *data, uint32_t len);

/* Expected exact payload byte size for (format, width, height); returns 0 if invalid. */
uint32_t ref_expected_payload_bytes(uint16_t format, uint16_t width, uint16_t height);

/* Validate standalone relative filename (rejects '..', '/', '\\', ':', NUL, non-.CLG). */
int ref_validate_rel_filename(const char *name);

/* Format strict SD slot path "<root>/PRIVATE/CINEMALAB/REF_0<slot>.CLG" (slot 1..4). */
ref_err_t ref_format_slot_path(uint32_t slot, const char *sd_root, char out_path[128]);

/* Streaming loader: init -> feed (any chunk sizes) -> finish */
void      ref_stream_init(ref_storyboard_ctx_t *ctx);
ref_err_t ref_stream_feed(ref_storyboard_ctx_t *ctx, const uint8_t *chunk, uint32_t len);
ref_err_t ref_stream_finish(ref_storyboard_ctx_t *ctx);

/* One-shot buffer loader (convenience wrapper over streaming API) */
ref_err_t ref_load_buffer(ref_storyboard_ctx_t *ctx, const uint8_t *buf, uint32_t len);

/* Pack a valid '.CLGR' header into 32 bytes (with computed header_crc32). */
ref_err_t ref_pack_header(const ref_clgr_hdr_t *hdr, uint8_t out_32b[REF_CLGR_HDR_BYTES]);

#if defined(__aarch64__) && !defined(HOST_TEST)
/* Direct AArch64 syscall SD loader (/mnt/sd or /mnt/sd0 PRIVATE/CINEMALAB/REF_01..04.CLG). */
ref_err_t ref_load_sd_slot_a64(ref_storyboard_ctx_t *ctx, uint32_t slot);
#endif

/* =========================================================================
 * Porter-Duff UNDER Compositor (Onion 25%/40%, Split-Wipe 50%, Sobel Cyan)
 * ========================================================================= */
uint16_t ref_under_rgba4444(uint16_t dst_hud, uint16_t src_px);
uint32_t ref_under_abgr8888(uint32_t dst_hud, uint16_t src_px);

/* Composite loaded storyboard strictly UNDER Sony HUD within y = 60..419 (0 px on y < 48 / y >= 432).
 * edge_thresh: Sobel sensitivity (0 = default auto threshold; typical 24..96 for 8-bit, 3..8 for 4-bit).
 * show_badge : 1 = draw compact bottom-safe badge pill inside y = 396..417. */
void ref_storyboard_render_offbmp(
    void *dst_virt, uint32_t bmp_w, uint32_t bmp_h, uint32_t rowpx, uint32_t fmt,
    const ref_storyboard_ctx_t *ctx, ref_render_mode_t mode,
    uint32_t edge_thresh, uint32_t show_badge,
    ref_render_stats_t *out_stats);

#ifdef __cplusplus
}
#endif

#endif /* WAVE32_REF_STORYBOARD_CORE_H */
