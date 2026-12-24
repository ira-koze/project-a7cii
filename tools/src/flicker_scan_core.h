/*
 * flicker_scan_core.h — Wave 32 1-Tap Auto Anti-Flicker & LED-Wall Banding Scanner
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Designed to fold cleanly inside existing Cinema Lab modules (ZERO new menus,
 * ZERO NVRAM/NAND writes, ZERO paid licenses, 100% volatile RAM-only).
 *
 * Strict Freestanding Invariants:
 *   - Pure integer / fixed-point C11 (0 FP, 0 SIMD/NEON, 0 libm, 0 libc, 0 malloc)
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 mutable globals, 0 .data/.bss/.got
 *   - Porter-Duff UNDER compositing (dst_hud OVER src_hud) strictly within y = 48..431
 *     on 640x480 LiveView OffBitmap buffers (0 px overlap with Sony top/bottom bars!)
 */
#ifndef WAVE32_FLICKER_SCAN_CORE_H
#define WAVE32_FLICKER_SCAN_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  fs_u8;
typedef int8_t   fs_i8;
typedef uint16_t fs_u16;
typedef int16_t  fs_i16;
typedef uint32_t fs_u32;
typedef int32_t  fs_i32;
typedef uint64_t fs_u64;
typedef int64_t  fs_i64;

/* =========================================================================
 * Verified Ver. 2.01 IMX710 Sensor Rolling-Shutter Readout Presets (us)
 * ========================================================================= */
#define FLICKER_TRO_4K24P_US      26800u /* 26.800 ms — Full-Frame 4K 24p (7K oversampled) */
#define FLICKER_TRO_FF4K60P_US    12410u /* 12.410 ms — Full-Frame 4K 60p (Gate 2f 8-lane) */
#define FLICKER_TRO_1080P120P_US   7855u /*  7.855 ms — 1080p 120p High Frame Rate         */
#define FLICKER_TRO_6K30P_US      21130u /* 21.130 ms — 6K 30p CinemaScope (2.39:1)        */

/* Scan bounds & capacities (zero heap allocation — all buffers caller-owned or stack) */
#define FLICKER_MIN_FRAMES        2u
#define FLICKER_MAX_FRAMES        4u
#define FLICKER_MAX_ROWS          512u
#define FLICKER_MIN_HZ_X10        450u   /*  45.0 Hz lower sweep bound */
#define FLICKER_MAX_HZ_X10        10000u /* 1000.0 Hz upper sweep bound (LED PWM) */

/* Safe OSD layout bounds on 640x480 Sony OffBitmap (0 px on y < 48 or y >= 432) */
#define FLICKER_OSD_SAFE_Y_MIN    48u
#define FLICKER_OSD_SAFE_Y_MAX    432u   /* exclusive: valid y in [48..431] */
#define FLICKER_HUD_STR_CAP       64u
#define FLICKER_SPECTRUM_BINS     64u

/* Sensor readout mode presets */
typedef enum {
    FLICKER_MODE_4K24P     = 0, /* 26.800 ms */
    FLICKER_MODE_FF_4K60P  = 1, /* 12.410 ms */
    FLICKER_MODE_1080P120P = 2, /*  7.855 ms */
    FLICKER_MODE_6K30P     = 3, /* 21.130 ms */
    FLICKER_MODE_CUSTOM    = 4
} flicker_readout_mode_t;

/* Classified flicker source kind */
typedef enum {
    FLICKER_SRC_CLEAN   = 0, /* Clean frame — no periodic rolling banding detected */
    FLICKER_SRC_MAINS   = 1, /* AC mains / 2x mains (50 / 60 / 100 / 120 Hz)       */
    FLICKER_SRC_LED_PWM = 2  /* High-frequency LED / PWM dimmer / LED wall         */
} flicker_src_kind_t;

/* Scanner input configuration */
typedef struct {
    fs_u32 t_ro_us;             /* Sensor rolling-shutter readout time across active rows (us) */
    fs_u32 cur_shutter_den_x10; /* Current shutter denominator * 10 (e.g. 1250 = 1/125.0 s)    */
    fs_u32 min_shutter_den_x10; /* Minimum shutter denominator * 10 (fps floor, e.g. 240; 0=240) */
    fs_u32 readout_mode;        /* flicker_readout_mode_t (for compact HUD tag)                */
} flicker_scan_cfg_t;

/* Scanner analysis result & ready-to-render HUD readout */
typedef struct {
    fs_u32 valid;               /* 1 if scan completed on valid frame set                      */
    fs_u32 detected;            /* 1 if periodic horizontal banding confirmed, 0 if clean      */
    fs_u32 src_kind;            /* flicker_src_kind_t                                          */
    fs_u32 f_band_hz_x10;       /* Detected banding frequency * 10 (e.g. 1000=100.0, 2408=240.8) */
    fs_u32 rec_shutter_den_x10; /* Recommended nearest flicker-free shutter denominator * 10   */
    fs_u32 rec_cycles_k;        /* Integer flicker cycles integrated during recommended shutter */
    fs_u32 amp_q8;              /* Estimated peak-to-peak banding amplitude in Q8 8-bit luma   */
    fs_u32 r2_permille;         /* Sinusoidal coherence R^2 * 1000 (0..1000)                   */
    fs_u32 snr_x10;             /* Peak-to-median spectral power ratio * 10 (e.g. 142 = 14.2x) */
    fs_u32 rows_analyzed;       /* Number of UYVY rows analyzed                                */
    fs_u32 frames_analyzed;     /* Number of consecutive frames analyzed (2..4)                */
    fs_u32 t_ro_us;             /* Readout time used (us)                                      */
    fs_u32 readout_mode;        /* Echoed readout preset for HUD                               */
    fs_u8  spectrum[FLICKER_SPECTRUM_BINS]; /* Normalized 0..255 spatial-freq spectrum (50..1000Hz) */
    fs_u8  peak_bin;            /* Bin index (0..63) corresponding to f_band_hz_x10            */
    char   hud_str[FLICKER_HUD_STR_CAP];    /* Ready-to-draw HUD string                        */
} flicker_scan_result_t;

/* Return exact Ver. 2.01 IMX710 rolling-shutter readout time in microseconds for a mode preset. */
fs_u32 flicker_readout_us_for_mode(flicker_readout_mode_t mode);

/* Compute nearest flicker-free shutter denominator (f_band / k) closest in EV stops to current shutter.
 * Returns recommended denominator * 10 (e.g. 1204 = 1/120.4 s) and optionally writes cycle count k. */
fs_u32 flicker_calc_best_shutter_den_x10(
    fs_u32 f_band_hz_x10,
    fs_u32 cur_shutter_den_x10,
    fs_u32 min_shutter_den_x10,
    fs_u32 *out_cycles_k);

/* Run 1-tap temporal-baseline removal + pure-integer Goertzel/DFT spatial-frequency sweep
 * across 2..4 consecutive packed 8-bit UYVY PRC frames (e.g. 640x180 or 320x180).
 * Returns 1 if scan executed cleanly (check out->detected for flicker vs clean), 0 on bad args. */
int flicker_scan_uyvy_frames(
    const fs_u8 *const *frames,
    fs_u32 num_frames,
    fs_u32 src_w,
    fs_u32 src_h,
    fs_u32 row_stride_bytes,
    const flicker_scan_cfg_t *cfg,
    flicker_scan_result_t *out);

/* Format clean HUD string ("BAND 100.0HZ -> SET 1/100.0", "LED 240.8HZ -> SET 1/120.4",
 * or "CLEAN \xc2\xb7 NO FLICKER"). Returns string length. */
fs_u32 flicker_format_hud_string(
    const flicker_scan_result_t *res,
    char *dst,
    fs_u32 cap);

/* Straight-alpha Porter-Duff UNDER compositing for 16-bit RGBA4444 (R:4 G:4 B:4 A:4).
 * Preserves opaque Sony HUD pixels (dst_a == 0xF) 100% untouched. */
fs_u16 flicker_under_rgba4444(fs_u16 dst_hud, fs_u16 src_px);

/* Render sleek zero-bloat Anti-Flicker Scanner HUD pill + compact spatial-frequency sparkline
 * into a 16-bit RGBA4444 (fmt==1) or 32-bit ABGR8888 (fmt==2) OffBitmap framebuffer.
 * Strictly clamped to safe LiveView zone y = 48..431 (0 px on y < 48 or y >= 432!).
 * Returns number of pixels composited. */
fs_u32 flicker_render_hud_offbmp(
    void *dst,
    fs_u32 bw,
    fs_u32 bh,
    fs_u32 rowpx,
    fs_u32 fmt,
    const flicker_scan_result_t *res);

#ifdef __cplusplus
}
#endif

#endif /* WAVE32_FLICKER_SCAN_CORE_H */
