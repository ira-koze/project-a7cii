/*
 * vfx_metadata_core.h — Wave 32 Breakthrough #3:
 *                       Cooke /i + ARRI LDS-2 Style Live VFX Lens / Focus / IMU Sidecar Core
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly freestanding integer / fixed-point C11:
 *   - 0 floating-point arithmetic, 0 FP/SIMD registers, 0 malloc, 0 libc, 0 libm
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 mutable globals, 0 NVRAM writes, 0 M4ROOT touches, 0 PII!
 *   - Schema `a7cii.vfx.v1` aligned 1:1 with `production_report_and_vfx.py` Blender/Nuke `.chan` importer!
 *   - AArch64 atomic SD writer (`*.TMP` -> `fsync` -> `renameat`) with `O_DIRECTORY = 0x4000`.
 */
#ifndef WAVE32_VFX_METADATA_CORE_H
#define WAVE32_VFX_METADATA_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VFX_MAGIC                 0x4D584656u /* 'VFXM' */
#define VFX_VERSION               1u
#define VFX_RING_CAP              256u        /* Power-of-two bounded frame ring (~8 KB, 0 malloc) */
#define VFX_CLIP_STEM_MAX         32u
#define VFX_PATH_MAX              128u
#define VFX_FOCUS_INF_MM          0x7FFFFFFFu
#define VFX_FOCUS_INF_JSON_MM     999999u

#define VFX_CSV_HEADER \
    "frame_idx,smpte_tc,focal_mm_x10,focus_mm,fstop_x10,pitch_deg_x10,roll_deg_x10,shutter_deg_x10,og_mode,dsq_ratio_x100\n"

/* Linux AArch64 ABI constants for atomic SD sidecar writer */
#define VFX_A64_AT_FDCWD          (-100L)
#define VFX_A64_NR_MKDIRAT        34L
#define VFX_A64_NR_UNLINKAT       35L
#define VFX_A64_NR_RENAMEAT       38L
#define VFX_A64_NR_OPENAT         56L
#define VFX_A64_NR_CLOSE          57L
#define VFX_A64_NR_WRITE          64L
#define VFX_A64_NR_FSYNC          82L
#define VFX_A64_O_RDONLY          0x0000L
#define VFX_A64_O_DIRECTORY       0x4000L     /* AArch64 O_DIRECTORY (0x10000 is O_DIRECT!) */
#define VFX_A64_O_WR_NEW          0x0241L     /* O_WRONLY | O_CREAT | O_TRUNC */

/* IMX710 Open Gate / Aspect Gate Modes (determines exact physical sensor aperture mm) */
typedef enum {
    VFX_OG_16_9      = 0, /* 35.6 x 20.0 mm (Full-Frame 16:9 UHD/HD) */
    VFX_OG_3_2       = 1, /* 35.6 x 23.8 mm (Full-Frame 3:2 Open Gate) */
    VFX_OG_4_3_ANA   = 2, /* 31.7 x 23.8 mm (Full-Frame 4:3 Anamorphic) */
    VFX_OG_240_SCOPE = 3, /* 35.6 x 14.8 mm (Full-Frame 2.40:1 CinemaScope) */
    VFX_OG_APSC_16_9 = 4, /* 23.3 x 13.1 mm (Super35 / APS-C 16:9) */
    VFX_OG_APSC_3_2  = 5  /* 23.3 x 15.5 mm (Super35 / APS-C 3:2 Open Gate) */
} vfx_og_mode_t;

/* Synchronized per-frame Cooke /i + ARRI LDS-2 style fixed-point record (32 bytes exact) */
typedef struct {
    uint32_t frame_idx;       /* 0-based monotonic frame index within clip */
    uint32_t focal_mm_x10;    /* Focal length * 10 mm (e.g. 500 = 50.0 mm) */
    uint32_t focus_mm;        /* Physical focus distance in mm (VFX_FOCUS_INF_MM = infinity) */
    uint16_t fstop_x10;       /* Aperture f-number * 10 (e.g. 28 = f/2.8) */
    int16_t  pitch_deg_x10;   /* IMU body pitch * 10 deg ([-1800..+1800]) */
    int16_t  roll_deg_x10;    /* IMU body roll * 10 deg ([-1800..+1800]) */
    uint16_t shutter_deg_x10; /* Shutter angle * 10 deg (e.g. 1800 = 180.0 deg) */
    uint16_t dsq_ratio_x100;  /* Anamorphic de-squeeze ratio * 100 (100=1.00x, 133=1.33x, 200=2.00x) */
    uint8_t  og_mode;         /* vfx_og_mode_t */
    uint8_t  tc_hh;           /* SMPTE TC hours (0..23) */
    uint8_t  tc_mm;           /* SMPTE TC minutes (0..59) */
    uint8_t  tc_ss;           /* SMPTE TC seconds (0..59) */
    uint8_t  tc_ff;           /* SMPTE TC frames (0..59) */
    uint8_t  tc_drop;         /* 1 if drop-frame ';' separator, 0 if ':' */
    uint8_t  pad[4];
} vfx_frame_t;

_Static_assert(sizeof(vfx_frame_t) == 32u, "vfx_frame_t must stay compact 32 bytes");

/* Clip-level VFX session header (privacy-redacted, 0 serials, 0 PII) */
typedef struct {
    char     clip_stem[VFX_CLIP_STEM_MAX]; /* Strictly sanitized [A-Za-z0-9_-] */
    uint32_t fps_x1000;                    /* e.g. 23976, 24000, 25000, 29970, 59940 */
    uint16_t dsq_ratio_x100;               /* Default clip de-squeeze * 100 (e.g. 100, 133, 150, 200) */
    uint8_t  og_mode;                      /* vfx_og_mode_t */
    uint8_t  pad0;
} vfx_clip_meta_t;

/* Bounded zero-malloc per-frame circular ring buffer (~8.3 KB total!) */
typedef struct {
    vfx_clip_meta_t meta;
    uint32_t        head;         /* Write index [0..VFX_RING_CAP-1] */
    uint32_t        tail;         /* Oldest unread index [0..VFX_RING_CAP-1] */
    uint32_t        count;        /* Current frames stored [0..VFX_RING_CAP] */
    uint32_t        total_pushed; /* Total frames ever recorded in clip */
    uint32_t        dropped;      /* Frames overwritten on ring overflow */
    vfx_frame_t     frames[VFX_RING_CAP];
} vfx_ring_t;

/* =========================================================================
 * Core API (0 FP, 0 SIMD, 0 malloc, 0 PII)
 * ========================================================================= */

/* Sanitize raw clip stem (blocks '/', '\\', '..', NUL; falls back to "CLIP_0001"). */
void vfx_sanitize_clip_stem(const char *raw, char out_stem[VFX_CLIP_STEM_MAX]);

/* Format safe isolated path "<sd_root>/PRIVATE/CINEMALAB/<CLIP>_VFX.{JSON|CSV}". Returns 1 on success. */
int vfx_format_sd_path(const char *sd_root, const char *clip_stem, int is_csv, char out_path[VFX_PATH_MAX]);

/* Physical IMX710 sensor aperture width/height in tenths of mm for og_mode. */
void vfx_og_sensor_dims_x10(uint8_t og_mode, uint32_t *out_w_x10, uint32_t *out_h_x10);
const char *vfx_og_mode_label(uint8_t og_mode);

/* Pure 64-bit integer shutter speed (num/den s) + fps_x1000 -> shutter angle * 10 deg. */
uint16_t vfx_shutter_to_deg_x10(uint32_t shutter_num, uint32_t shutter_den, uint32_t fps_x1000);

/* Advance SMPTE timecode by 1 frame (supports 24/25/30/50/60 timebases and 29.97/59.94 drop-frame). */
void vfx_tc_advance(uint8_t *hh, uint8_t *mm, uint8_t *ss, uint8_t *ff,
                    uint32_t timebase, uint8_t drop_frame);

/* Ring operations (100% deterministic, zero heap) */
void vfx_ring_init(vfx_ring_t *r, const char *clip_stem, uint32_t fps_x1000,
                   uint8_t og_mode, uint16_t dsq_ratio_x100);
void vfx_ring_push(vfx_ring_t *r, const vfx_frame_t *f);
int  vfx_ring_peek(const vfx_ring_t *r, uint32_t rel_idx, vfx_frame_t *out);
int  vfx_ring_pop(vfx_ring_t *r, vfx_frame_t *out);

/* Freestanding JSON (`a7cii.vfx.v1`) & CSV formatters (returns exact byte count written, 0 on overflow) */
uint32_t vfx_format_json_header(char *out, uint32_t cap, const vfx_ring_t *r);
uint32_t vfx_format_json_frame(char *out, uint32_t cap, const vfx_frame_t *f, int with_leading_comma);
uint32_t vfx_format_json_footer(char *out, uint32_t cap);
uint32_t vfx_format_json_doc(char *out, uint32_t cap, const vfx_ring_t *r);

uint32_t vfx_format_csv_row(char *out, uint32_t cap, const vfx_frame_t *f);
uint32_t vfx_format_csv_doc(char *out, uint32_t cap, const vfx_ring_t *r);

#if defined(__aarch64__) && !defined(HOST_TEST)
/* Direct AArch64 atomic SD writer (/mnt/sd or /mnt/sd0 PRIVATE/CINEMALAB/<CLIP>_VFX.JSON).
 * Streams via bounded 1 KB stack buffer -> *.TMP -> fsync -> close -> renameat (0 M4ROOT, 0 malloc!). */
int vfx_write_sd_json_a64(const vfx_ring_t *r, uint32_t *out_bytes_written);
#endif

#ifdef __cplusplus
}
#endif

#endif /* WAVE32_VFX_METADATA_CORE_H */
