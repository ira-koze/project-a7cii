/*
 * raw_stack_core.h — Wave 29 In-Camera 14-Bit Multi-Frame Composite RAW NR & Unlicensed
 *                    14-Bit Linear Bayer CinemaDNG 1.4 Sequence Recorder (`raw_stack_c2_v1` v2)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Strictly 100% volatile RAM-only, 0 NAND writes, 0 NVRAM writes, 0 paid commercial licenses,
 * 0 floating-point arithmetic, 0 libc heap (bounded < 4 MB streaming anonymous mmap scratch
 * unmapped on finish -> mmap_live == 0!), 0 ADRP, 0 ARMv8.1 LSE, 0 B RX cave,
 * exclusive Ver. 2.01 donor leaf 0x05AC0618 (didx=0x043e, grp=1073, 6 exclusive rows 3313..3318).
 */
#ifndef RAW_STACK_CORE_H
#define RAW_STACK_CORE_H

typedef unsigned char      u8;
typedef signed char        i8;
typedef unsigned short     u16;
typedef signed short       i16;
typedef unsigned int       u32;
typedef signed int         i32;
typedef unsigned long long u64;
typedef signed long long   i64;

/* 6 Native Exclusive Iconless Menu Modes on donor leaf 0x05AC0618 (didx=0x043e, rows 3313..3318) */
enum rs_mode {
    RS_MODE_OFF_RESTORE    = 0u, /* Row 0 (3313): Off / Restore Stock */
    RS_MODE_STACK_4F       = 1u, /* Row 1 (3314): 4-Frame RAW NR (+6dB .DNG, Tripod/Static) */
    RS_MODE_STACK_8F       = 2u, /* Row 2 (3315): 8-Frame RAW NR (+9dB .DNG, Tripod/Static) */
    RS_MODE_STACK_16F      = 3u, /* Row 3 (3316): 16-Frame RAW NR (+12dB .DNG, Night/Astro) */
    RS_MODE_HANDHELD_8F    = 4u, /* Row 4 (3317): Handheld 8f Align (.DNG, +-16px 2x2 Bayer shift) */
    RS_MODE_CINEMADNG_SEQ  = 5u, /* Row 5 (3318): CinemaDNG Seq (14b) -> /DCIM/104CDNG/Cxxxx/ */
    RS_MODE_COUNT          = 6u
};

/* Error & status codes */
enum rs_err {
    RS_OK                  = 0u,
    RS_ERR_BAD_ARG         = 1u,
    RS_ERR_BAD_TIFF        = 2u,
    RS_ERR_NO_CFA_IFD      = 3u,
    RS_ERR_UNSUP_COMP      = 4u, /* Compressed ARW (e.g. Sony Lossy 32767 or Lossless 7) */
    RS_ERR_UNSUP_BPS       = 5u, /* BitsPerSample != 14/16 or SamplesPerPixel != 1 */
    RS_ERR_BAD_DIMS        = 6u, /* Odd dimensions or out of IMX710 bounds */
    RS_ERR_TRUNCATED       = 7u, /* StripOffsets/StripByteCounts exceed file size */
    RS_ERR_DIM_MISMATCH    = 8u, /* Frame WxH differs from frame 0 */
    RS_ERR_MMAP_FAIL       = 9u,
    RS_ERR_IO_FAIL         = 10u,
    RS_ERR_NO_FRAMES       = 11u,
    RS_ERR_MENU_ABORT      = 12u, /* Auto-cancelled because Menu opened or did not exit */
    RS_ERR_THERMAL_ABORT   = 13u,
    RS_ERR_CANCELLED       = 14u
};

/* Sensor & pipeline limits (IMX710 full-res uncompressed 14-bit RAW: 7008 x 4672) */
#define RS_MAX_WIDTH           7040u
#define RS_MAX_HEIGHT          4704u
#define RS_MIN_WIDTH           16u
#define RS_MIN_HEIGHT          16u
#define RS_MAX_FRAMES          16u   /* Max frames for RAW NR stacking */
#define RS_CDNG_MAX_FRAMES     24u   /* Default 24-frame clip for in-camera CinemaDNG 1.4 Seq */
#define RS_BAND_ROWS           64u   /* Even-aligned streaming band height (< 4 MB scratch at 33 MP!) */
#define RS_RAW14_MAX           16383u
#define RS_DEFAULT_BLACK_LEVEL 512u
#define RS_DEFAULT_WHITE_LEVEL 16383u
#define RS_ALIGN_MAX_SUPER     8     /* +-8 superpixels == +-16 sensor pixels in exact 2x2 Bayer steps */
#define RS_ALIGN_PATCH_MAX     128u  /* Max superpixel patch dim (256x256 sensor pixels) */
#define RS_OUT_DIR_NAME        "103RAWN"
#define RS_CDNG_DIR_NAME       "104CDNG"
#define RS_TEMP_ABORT_C        55

/* Default CinemaDNG 1.4 frame rate: 23.976 fps (24000/1001, SMPTE timebase 24) */
#define RS_CDNG_FPS_NUM_23976  24000
#define RS_CDNG_FPS_DEN_23976  1001
#define RS_CDNG_TB_24          24u
#define RS_CDNG_FPS_NUM_25     25
#define RS_CDNG_FPS_DEN_25     1
#define RS_CDNG_TB_25          25u

/* Menu-Safe Capture Guard constants (verified Ver. 2.01 ScreenManager SID masks) */
#define RS_LCD_SID_MASK        0x00805A2Du /* sids {0,2,3,5,9,11,12,14,23} */
#define RS_EVF_SID_MASK        0x01002412u /* sids {1,4,10,13,24} */
#define RS_MAG_SID_MASK        0x001F8000u /* sids {15,16,17,18,19,20} */

#define RS_GUARD_SETTLE_TICKS  4u    /* 4 x 50 ms = 200 ms Live View settle after Menu exit */
#define RS_GUARD_WAIT_MAX      600u  /* 600 x 50 ms = 30 s max wait for Menu exit */

/* Adobe DNG 1.4 & CinemaDNG 1.4 header fixed buffer capacity (27 tags = 560 B; 31 tags = 672 B) */
#define RS_DNG_HDR_MAX_BYTES   1024u
#define RS_DNG_TAG_COUNT       27u
#define RS_CDNG_TAG_COUNT      31u
#define RS_CDNG_SIDECAR_CAP    1024u

/* Parsed Sony Uncompressed 14-Bit ARW / TIFF-EP CFA Descriptor */
struct rs_arw_info {
    u32 width;
    u32 height;
    u32 bits_per_sample;
    u32 compression;
    u32 photometric;
    u32 samples_per_pixel;
    u32 rows_per_strip;
    u32 strip_count;
    u32 strip_offset;        /* Byte offset of contiguous pixel strip 0 */
    u32 strip_bytes;         /* Total byte count of uncompressed 16-bit LE CFA image */
    u32 black_level;         /* Default 512 */
    u32 white_level;         /* Default 16383 */
    u8  cfa_pattern[4];      /* Expected RGGB: {0, 1, 1, 2} */
    u32 as_shot_neutral[6];  /* 3 RATIONALs (num, den) */
    u8  has_neutral;
    u8  is_multi_strip;
    u16 pad0;
    u32 strip_offsets_off;   /* File offset of LONG/SHORT array if is_multi_strip */
    u32 strip_offsets_type;  /* 3=SHORT, 4=LONG */
    u32 strip_counts_off;
    u32 strip_counts_type;
};

/* DNG 1.4 & CinemaDNG 1.4 Writer parameters */
struct rs_dng_params {
    u32 width;
    u32 height;
    u32 black_level;
    u32 white_level;
    u8  cfa_pattern[4];
    u32 as_shot_neutral[6];  /* 3 RATIONALs (num, den); 0 den -> Sony ILCE-7CM2 D65 default */

    /* Optional CinemaDNG 1.4 tags (used when is_cinemadng != 0 or via rs_cdng_build_header) */
    u8  is_cinemadng;
    u8  drop_frame;
    u16 pad_cdng;
    i32 baseline_exp_num;    /* Tag 50730 (0xC62A) BaselineExposure numerator (default 0) */
    i32 baseline_exp_den;    /* Tag 50730 (0xC62A) BaselineExposure denominator (default 100) */
    i32 fps_num;             /* Tag 51044 (0xC764) FrameRate numerator (e.g. 24000 or 25) */
    i32 fps_den;             /* Tag 51044 (0xC764) FrameRate denominator (e.g. 1001 or 1) */
    u8  timecode_bcd[8];     /* Tag 51043 (0xC763) 8-byte SMPTE ST 12-1 BCD [FF,SS,MM,HH,BG1..4] */
    char reel_name[32];      /* Tag 51081 (0xC789) ASCII NUL-terminated reel (e.g. "A001_C0001") */
};

/* 2D Even-Pixel Bayer Shift Result */
struct rs_shift {
    i32 dx;      /* Always even: -16 .. +16 (dx & 1 == 0) */
    i32 dy;      /* Always even: -16 .. +16 (dy & 1 == 0) */
    u64 min_sad; /* Minimum integer SAD at (dx, dy) */
};

/* Menu-Safe Capture Guard State Machine */
enum rs_guard_state {
    RS_GUARD_IDLE          = 0u,
    RS_GUARD_WAIT_EXIT     = 1u, /* Waiting for Menu to exit to Live View (0 triggers!) */
    RS_GUARD_SETTLING      = 2u, /* Live View seen; debouncing RS_GUARD_SETTLE_TICKS */
    RS_GUARD_READY         = 3u, /* Safe on Live View: capture loop may fire PID 0x4038 */
    RS_GUARD_ABORT_MENU    = 4u, /* Cancelled: Menu opened mid-burst or wait timed out */
    RS_GUARD_ABORT_CANCEL  = 5u  /* Cancelled: user selected Off / L38 shutdown */
};

struct rs_capture_guard {
    u32 state;
    u32 wait_ticks;
    u32 settle_ticks;
    u32 frames_fired;
    u32 target_frames;
    u32 last_sid;
    u32 defer_events;
    u32 menu_abort_events;
};

/* Saved stock camera hardware state for guaranteed clean Abort & Restore Stock */
struct rs_saved_hw {
    u32 valid;
    u32 orig_shutter_type;
};

/* Live HUD Telemetry Snapshot (read lock-free by peer OffBitmap renderer) */
struct rs_hud_snap {
    u32 active;
    u32 mode;
    u32 phase;        /* 0=Idle, 1=WaitMenuExit, 2=Capturing, 3=Aligning, 4=StackingDNG, 5=CinemaDNG */
    u32 done_frames;
    u32 total_frames;
    i32 temp_c;
    i32 last_dx;
    i32 last_dy;
    u32 last_err;
};

/* =========================================================================
 * Pure-Integer ARM64 NEON & Core API (raw_stack_neon.c)
 * ========================================================================= */
/* 1. ARM64 NEON 14-Bit Linear Bayer Accumulate, Clamp-Copy & Finalize */
void rs_neon_accum_u16_to_u32(u32 *acc, const u16 *src, u32 n);
void rs_neon_accum_row_shifted(u32 *acc, const u16 *src_row, u32 width, i32 dx);
void rs_neon_finalize_pow2_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 shift);
void rs_neon_finalize_div_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 divisor);
void rs_neon_clamp14_copy_u16(u16 *dst, const u16 *src, u32 n);
void rs_neon_bayer_stats_u16(const u16 *src, u32 n, u64 *sum_out, u16 *min_out, u16 *max_out);

/* 2. Pure-Integer Handheld 2D Even-Pixel Bayer Block-Matching Registration (uabd/uadalp/addv) */
u32  rs_extract_superpixel_patch(const u16 *bayer_band, u32 width, u32 band_h,
                                 u32 x0_even, u32 y0_even, u32 patch_sw, u32 patch_sh,
                                 u16 *out_patch);
u64  rs_neon_patch_sad_u16(const u16 *ref, u32 ref_stride,
                           const u16 *cur, u32 cur_stride,
                           u32 cw, u32 ch);
struct rs_shift rs_estimate_bayer_shift(const u16 *ref_patch, const u16 *cur_patch,
                                        u32 pw, u32 ph, i32 max_super_shift);

/* 3. Sony Uncompressed 14-Bit ARW TIFF/SubIFD Parser (read-only, bounds-checked) */
u32  rs_arw_parse_header(const u8 *hdr_buf, u32 hdr_len, u64 file_size, struct rs_arw_info *out);

/* 4. Spec-Compliant Adobe DNG 1.4 (27 tags) & CinemaDNG 1.4 (31 tags) Header Emitters + SMPTE TC */
void rs_smpte_frames_to_bcd(u32 total_frames, u32 timebase, u32 drop_frame, u8 out_bcd[8]);
void rs_smpte_bcd_to_str(const u8 bcd[8], char out_str[12]);
u32  rs_dng_build_header(const struct rs_dng_params *p, u8 *out_buf, u32 out_cap,
                         u32 *hdr_len_out, u32 *pixel_off_out);
u32  rs_cdng_build_header(const struct rs_dng_params *p, u8 *out_buf, u32 out_cap,
                          u32 *hdr_len_out, u32 *pixel_off_out);
u32  rs_cdng_format_sidecar_json(char *out_buf, u32 out_cap,
                                 const char *clip_id, const char *reel_name,
                                 u32 width, u32 height, u32 frame_count,
                                 i32 fps_num, i32 fps_den,
                                 const u8 start_bcd[8], const u8 end_bcd[8],
                                 u32 black_level, u32 white_level);

/* 5. Pure-Memory End-to-End Burst Stacker & CinemaDNG Frame Builder */
u32  rs_stack_memory_burst_to_dng(const u8 *const *arw_bufs, const u32 *arw_lens, u32 n_frames,
                                  u32 do_align, void *scratch, u64 scratch_bytes,
                                  u8 *dng_out, u32 dng_cap, u32 *dng_len_out,
                                  struct rs_shift *shifts_out);
u32  rs_arw_memory_to_cdng_frame(const u8 *arw_buf, u32 arw_len,
                                 u32 frame_idx, i32 fps_num, i32 fps_den, u32 timebase,
                                 const char *reel_name,
                                 u8 *dng_out, u32 dng_cap, u32 *dng_len_out);
u64  rs_stack_scratch_bytes(u32 width, u32 band_rows);

/* 6. Menu-Safe Capture Guard State Machine */
int  rs_is_liveview_sid(u32 sid);
int  rs_is_shooting_screen(u32 sid);
u32  rs_resolve_scrmgr_top_sid(const volatile u64 *view9,
                               const volatile u64 *ctrl3,
                               const volatile u32 *sid3);
void rs_guard_init(struct rs_capture_guard *g, u32 target_frames);
u32  rs_guard_tick_wait(struct rs_capture_guard *g, u32 cur_sid, u32 cancel_req);
u32  rs_guard_check_before_shot(struct rs_capture_guard *g, u32 cur_sid, u32 cancel_req);

#endif
