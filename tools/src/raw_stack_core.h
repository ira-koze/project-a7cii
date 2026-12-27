/*
 * raw_stack_core.h — Wave 32 Flagship In-Camera 14-Bit Multi-Frame Composite RAW NR &
 *                    Lossless 14-Bit Packed Linear Bayer CinemaDNG 1.4 Recorder
 *                    (`raw_stack_c2_v1` v3 NEON & Real-Silicon Upgrade)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53 NEON)
 *
 * Wave 32 v3 Real-Silicon Fixes & NEON Upgrades (0 New Menus, Same Exclusive Donor 0x05AC0618):
 *   - Bug 1 (CRITICAL): Exact AArch64 Linux O_DIRECTORY = 0x4000 (fixed x86_64 0x10000 O_DIRECT)
 *                       + Sony mount priority /mnt/sd/DCIM -> /mnt/sd0/DCIM -> /mnt/sd1/DCIM
 *   - Bug 2 (HUD)     : Safe-zone pill y = 54..66 (0 px on y < 48 & y >= 432!) + BOTH fmt==1
 *                       (RGBA4444) and fmt==2 (ABGR8888) via Porter-Duff UNDER compositing
 *   - Bug 3 (Flush)   : Async SD burst-completion stability poll (size + count stable 200 ms,
 *                       up to 20 s timeout, instant cancel support)
 *   - Bug 4 (Reboot)  : Startup scan of /DCIM/103RAWN/ & /DCIM/104CDNG/ + atomic *.TMP -> fsync -> renameat
 *   - Bug 5 (CDNG)    : Lossless 14-bit bit-packed DNG 1.4 (-12.5% bandwidth) + continuous Hi+ S2 hold
 *   - Bug 6 (Meta/ABI): Sony SR2SubIFD WB (0x7313) & BlackLevel (0x7310), live PAL 25p vs NTSC 23.976p,
 *                       live Digital Slate 'SLAT' (0x05AE6598) Roll/Scene/Take -> ReelName (0 PII!),
 *                       preserved Session Snapshot 'CSNP' (0x05A9EA48) extended sync ABI
 *   - NEON v3 Kernels : 64-B NEON zero, 32-px unrolled widen-accum + 64-row band pread64, Q32 NEON
 *                       reciprocal divide (N=2..16), adaptive Poisson-Gaussian NEON ghost rejector,
 *                       3x3 multi-tile 3-level pyramid + Q4 sub-pixel alignment (+-64 px), NEON pack14
 *
 * Strictly 100% volatile RAM+SD only, 0 NAND writes, 0 NVRAM writes, 0 paid commercial licenses,
 * 0 floating-point arithmetic, 0 libc heap (< 4 MB streaming anon mmap -> mmap_live == 0),
 * 0 ADRP, 0 ARMv8.1 LSE, 0 B RX cave, exclusive donor leaf 0x05AC0618 (didx=0x043e, 6 rows).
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
    RS_MODE_HANDHELD_8F    = 4u, /* Row 4 (3317): Handheld 8f 3x3 Align + Ghost Rej (.DNG) */
    RS_MODE_CINEMADNG_SEQ  = 5u, /* Row 5 (3318): CinemaDNG Seq (14b Packed) -> /DCIM/104CDNG/Cxxxx/ */
    RS_MODE_COUNT          = 6u,
    RS_MODE_HDR_3F         = 6u, /* Wave 35 Row 3 (3316): 3-Shot RAW HDR Merge -> /DCIM/103RAWN/HDR0xxxx.DNG */
    RS_MODE_PS4_RGB        = 7u  /* Wave 35 Row 4 (3317): 4-Shot Pixel Shift True-RGB -> /DCIM/109PXSH/PXSHxxxx.DNG */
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
    RS_ERR_CANCELLED       = 14u,
    RS_ERR_NOT_STILLS      = 15u, /* Camera is in Movie/Playback mode (RAW Lab requires Stills) */
    RS_ERR_NO_SD           = 16u, /* No SD card mounted (libInfraFsys.so fail-closed 0-NAND!) */
    RS_ERR_FD_LIMIT        = 17u  /* Hard <= 3 simultaneous FD limit guard */
};

/* HUD worker phases */
enum rs_hud_phase {
    RS_PHASE_IDLE          = 0u,
    RS_PHASE_WAIT_MENU     = 1u,
    RS_PHASE_CAPTURING     = 2u,
    RS_PHASE_FLUSHING_SD   = 3u, /* v3 Bug 3: SD Flush Stability Barrier */
    RS_PHASE_ALIGNING      = 4u, /* v3: 3x3 Multi-Tile Pyramid Registration */
    RS_PHASE_STACKING_DNG  = 5u, /* v3: NEON Stack + Ghost Reject + Atomic DNG */
    RS_PHASE_CINEMADNG     = 6u, /* v3: Lossless 14-Bit Packed CinemaDNG 1.4 */
    RS_PHASE_HDR_MERGE     = 7u, /* Wave 35: 3-Shot RAW HDR 16-bit Linear DNG Merge */
    RS_PHASE_PS4_RGB       = 8u  /* Wave 35: 4-Shot Pixel Shift True-RGB 16-bit DNG Merge */
};

/* Sensor & pipeline limits (IMX710 full-res uncompressed 14-bit RAW: 7008 x 4672) */
#define RS_MAX_WIDTH           7040u
#define RS_MAX_HEIGHT          4704u
#define RS_MIN_WIDTH           16u
#define RS_MIN_HEIGHT          16u
#define RS_MAX_FRAMES          16u      /* Max frames for RAW NR stacking */
#define RS_CDNG_MAX_FRAMES     24u      /* Default 24-frame clip for in-camera CinemaDNG 1.4 Seq */
#define RS_BAND_ROWS           64u      /* Even-aligned streaming band height (64x fewer pread64, <4MB!) */
#define RS_ARW_HDR_PROBE_BYTES 262144ULL /* 256 KB ARW header probe (covers full Sony SR2SubIFD!) */
#define RS_RAW14_MAX           16383u
#define RS_DEFAULT_BLACK_LEVEL 512u
#define RS_DEFAULT_WHITE_LEVEL 16383u
#define RS_ALIGN_MAX_SUPER     32       /* +-32 superpixels == +-64 sensor pixels (4x wider than v2!) */
#define RS_ALIGN_MAX_C4        16       /* +-16 on 4x4 superpixel grid == +-64 full-res pixels */
#define RS_ALIGN_PATCH_MAX     128u     /* Max 2x2 superpixel tile dim (256x256 sensor pixels) */
#define RS_OUT_DIR_NAME        "103RAWN"
#define RS_CDNG_DIR_NAME       "104CDNG"
#define RS_PXSH_DIR_NAME       "109PXSH"
#define RS_MAX_OPEN_FDS        3u
#define RS_SYSMODE_STILLS      2u
#define RS_TEMP_ABORT_C        55
#define RS_PID_4038_TRIG_STILL 0u       /* Ver. 2.01 appFw:0x03539f44: trig_type 0 -> wire 0x02 (standard still S2!) */

/* v3 feature flags stored in rs_data.v3_flags (+0x60) & synced with CSNP reserved_tail[2] */
#define RS_V3_FLAG_GHOST_REJECT  (1u << 0) /* Adaptive Poisson-Gaussian Huber ghost rejection */
#define RS_V3_FLAG_PACK14_CDNG   (1u << 1) /* Lossless 14-bit bit-packed CinemaDNG (-12.5% BW) */
#define RS_V3_FLAG_HI_PLUS_BURST (1u << 2) /* Continuous Hi+ S2 hold burst optimization */
#define RS_V3_FLAG_PAL_25P_TC    (1u << 3) /* Live PAL 25/1 fps detected (0 = NTSC 24000/1001) */
#define RS_V3_FLAGS_DEFAULT      (RS_V3_FLAG_GHOST_REJECT | RS_V3_FLAG_PACK14_CDNG | RS_V3_FLAG_HI_PLUS_BURST)

/* Pure memory stacker flags */
#define RS_STACK_FLAG_ALIGN      (1u << 0)
#define RS_STACK_FLAG_GHOST      (1u << 1)
#define RS_STACK_FLAG_PACK14     (1u << 2)

/* Default adaptive Poisson-Gaussian ghost rejector parameters */
#define RS_GHOST_DEFAULT_THR     110u
#define RS_GHOST_DEFAULT_SHIFT   6u

/* CinemaDNG 1.4 NTSC 23.976p & PAL 25p timing constants */
#define RS_CDNG_FPS_NUM_23976  24000
#define RS_CDNG_FPS_DEN_23976  1001
#define RS_CDNG_TB_24          24u
#define RS_CDNG_FPS_NUM_25     25
#define RS_CDNG_FPS_DEN_25     1
#define RS_CDNG_TB_25          25u

/* Verified Ver. 2.01 cross-module peer contracts (Digital Slate 'SLAT' & Session Snapshot 'CSNP') */
#define RS_SLATE_LEAF_VA       0x05AE6598ULL
#define RS_SLATE_MAGIC         0x54414C53u /* 'SLAT' */
#define RS_SLATE_OFF_INITED    0x24u
#define RS_SLATE_OFF_ROLL      0x28u
#define RS_SLATE_OFF_SCENE     0x2Cu
#define RS_SLATE_OFF_TAKE      0x30u
#define RS_SLATE_MAX_ROLL      99u
#define RS_SLATE_MAX_SCENE     999u
#define RS_SLATE_MAX_TAKE      999u

#define RS_CSNP_LEAF_VA        0x05A9EA48ULL
#define RS_CSNP_MAGIC          0x504E5343u /* 'CSNP' */
#define RS_SNAP_FLAG_HAS_RAWSTACK (1u << 3)
#define RS_DATA_OFF_OUT_SEQ    0x50u
#define RS_DATA_OFF_CDNG_SEQ   0x54u
#define RS_DATA_OFF_V3_FLAGS   0x60u

/* Linux AArch64 ABI openat O_DIRECTORY constant (NEVER x86_64 0x10000 = O_DIRECT!) */
#define RS_AARCH64_O_DIRECTORY 0x4000u

/* Safe HUD OSD geometry (Sony top bar y < 48, bottom bar y >= 432 on 640x480!) */
#define RS_HUD_SAFE_TOP_Y      48u
#define RS_HUD_SAFE_BOT_Y      432u
#define RS_HUD_PILL_X0         16u
#define RS_HUD_PILL_Y0         54u
#define RS_HUD_PILL_H          13u   /* y = 54..66 inclusive! 0 px on y < 48 & y >= 432! */

/* Menu-Safe Capture Guard constants (verified Ver. 2.01 ScreenManager SID masks) */
#define RS_LCD_SID_MASK        0x00805A2Du /* sids {0,2,3,5,9,11,12,14,23} */
#define RS_EVF_SID_MASK        0x01002412u /* sids {1,4,10,13,24} */
#define RS_MAG_SID_MASK        0x001F8000u /* sids {15,16,17,18,19,20} */

#define RS_GUARD_SETTLE_TICKS  4u    /* 4 x 50 ms = 200 ms Live View settle after Menu exit */
#define RS_GUARD_WAIT_MAX      600u  /* 600 x 50 ms = 30 s max wait for Menu exit */

/* SD Flush Stability Poll constants (v3 Bug 3 fix: replaces 80 ms hardcoded wait) */
#define RS_FLUSH_STABLE_TICKS  4u    /* 4 x 50 ms = 200 ms unchanged count + byte sizes */
#define RS_FLUSH_MAX_TICKS     400u  /* 400 x 50 ms = 20 s max wait for 1.57 GB LPDDR4->SD flush */

/* Adobe DNG 1.4 & CinemaDNG 1.4 header fixed buffer capacity */
#define RS_DNG_HDR_MAX_BYTES   1024u
#define RS_DNG_TAG_COUNT       27u
#define RS_CDNG_TAG_COUNT      31u
#define RS_CDNG_SIDECAR_CAP    1024u

/* Live Digital Slate metadata snapshot (0 PII!) */
struct rs_slate_info {
    u32 present; /* 1 if 'SLAT' peer loaded & valid */
    u32 roll;    /* 1..99 */
    u32 scene;   /* 1..999 */
    u32 take;    /* 1..999 */
};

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
    u32 black_level;         /* Default 512 (or Tag 50714 / Sony SR2SubIFD 0x7310) */
    u32 white_level;         /* Default 16383 */
    u8  cfa_pattern[4];      /* Expected RGGB: {0, 1, 1, 2} */
    u32 as_shot_neutral[6];  /* 3 RATIONALs (num, den) from Tag 50728 or Sony SR2SubIFD 0x7313 */
    u8  has_neutral;
    u8  is_multi_strip;
    u8  wb_from_sr2;         /* 1 if WB extracted from Sony SR2SubIFD Tag 0x7313 */
    u8  pad0;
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

    /* Optional CinemaDNG 1.4 & v3 14-bit bit-packing controls */
    u8  is_cinemadng;
    u8  drop_frame;
    u8  pack_14bit;          /* 1 = Lossless DNG 1.4 BitsPerSample=14 MSB-first (-12.5% size!) */
    u8  pad_cdng;
    i32 baseline_exp_num;    /* Tag 50730 (0xC62A) BaselineExposure numerator (default 0) */
    i32 baseline_exp_den;    /* Tag 50730 (0xC62A) BaselineExposure denominator (default 100) */
    i32 fps_num;             /* Tag 51044 (0xC764) FrameRate numerator (24000 NTSC or 25 PAL) */
    i32 fps_den;             /* Tag 51044 (0xC764) FrameRate denominator (1001 NTSC or 1 PAL) */
    u8  timecode_bcd[8];     /* Tag 51043 (0xC763) 8-byte SMPTE ST 12-1 BCD [FF,SS,MM,HH,BG1..4] */
    char reel_name[32];      /* Tag 51081 (0xC789) ASCII NUL-terminated reel */
};

/* 2D Even-Pixel Bayer Shift Result (+ Q4 Sub-Pixel 1/16-px Refinement!) */
struct rs_shift {
    i32 dx;        /* Always even: -64 .. +64 (dx & 1 == 0) */
    i32 dy;        /* Always even: -64 .. +64 (dy & 1 == 0) */
    i32 dx_q4;     /* Pure-integer Q4 sub-pixel shift (1/16 px units) */
    i32 dy_q4;     /* Pure-integer Q4 sub-pixel shift (1/16 px units) */
    u64 min_sad;   /* Minimum integer SAD */
    u32 sad_evals; /* Pyramid SAD evaluations performed */
    u32 pad0;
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

/* v3 Bug 3: Async SD Burst-Completion Stability Poll State Machine */
enum rs_flush_state {
    RS_FLUSH_WAIT          = 0u,
    RS_FLUSH_READY         = 1u,
    RS_FLUSH_TIMEOUT       = 2u,
    RS_FLUSH_CANCELLED     = 3u
};

struct rs_flush_poll {
    u32 expected_min;
    u32 ticks;
    u32 stable_ticks;
    u32 prev_count;
    u64 prev_size_sum;
    u32 prev_newest_hash;
    u32 last_count;
    u32 state;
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
    u32 phase;        /* RS_PHASE_* */
    u32 done_frames;
    u32 total_frames;
    i32 temp_c;
    i32 last_dx;
    i32 last_dy;
    u32 last_err;
};

/* =========================================================================
 * Pure-Integer ARM64 NEON v3 & Core API (raw_stack_neon.c)
 * ========================================================================= */

/* 1. ARM64 NEON v3 Zero, 32-px Unrolled Accumulate, Q32 Reciprocal Divide & Stats */
void rs_neon_zero(void *dst, u32 n_bytes);
void rs_neon_accum_u16_to_u32(u32 *acc, const u16 *src, u32 n);
void rs_neon_accum_row_shifted(u32 *acc, const u16 *src_row, u32 width, i32 dx);
void rs_neon_finalize_pow2_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 shift);
void rs_neon_finalize_recip_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 divisor);
void rs_neon_finalize_div_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 divisor);
void rs_neon_clamp14_copy_u16(u16 *dst, const u16 *src, u32 n);
void rs_neon_bayer_stats_u16(const u16 *src, u32 n, u64 *sum_out, u16 *min_out, u16 *max_out);

/* 2. Adaptive Poisson-Gaussian 14-Bit NEON Ghost-Rejecting Stacker (w_q2 in [0..4], u8 wacc!) */
void rs_neon_ghost_init_band(u32 *wsum, u8 *wacc, const u16 *ref, u32 n);
void rs_neon_ghost_accum_u16(u32 *wsum, u8 *wacc, const u16 *ref, const u16 *cur,
                             u32 n, u16 black_level, u16 base_thr, u32 shot_shift);
void rs_neon_ghost_accum_row_shifted(u32 *wsum, u8 *wacc, const u16 *ref_row, const u16 *cur_row,
                                     u32 width, i32 dx, u16 black_level, u16 base_thr, u32 shot_shift);
void rs_neon_ghost_finalize_u16(u16 *dst, const u32 *wsum, const u8 *wacc, u32 n);

/* 3. Lossless ARM64 NEON 14-Bit TIFF/DNG MSB-First Bit-Packer (-12.5% Bandwidth!) */
u32  rs_pack14_row_bytes(u32 width);
u32  rs_pack14_image_bytes(u32 width, u32 height);
void rs_neon_pack14_u16(u8 *dst, const u16 *src, u32 n_px);
void rs_unpack14_u16(u16 *dst, const u8 *src, u32 n_px);

/* 4. Coarse-to-Fine 3-Level Pyramid + 3x3 Multi-Tile Registration (+-64 px) + Q4 Sub-Pixel */
u32  rs_extract_superpixel_patch(const u16 *bayer_band, u32 width, u32 band_h,
                                 u32 x0_even, u32 y0_even, u32 patch_sw, u32 patch_sh,
                                 u16 *out_patch);
u64  rs_neon_patch_sad_u16(const u16 *ref, u32 ref_stride,
                           const u16 *cur, u32 cur_stride,
                           u32 cw, u32 ch);
struct rs_shift rs_align_tile_c2f(const u16 *ref_s2, const u16 *cur_s2, u32 pw, u32 ph,
                                  u16 *ref_s4, u16 *cur_s4, i32 max_c4);
struct rs_shift rs_estimate_bayer_shift(const u16 *ref_patch, const u16 *cur_patch,
                                        u32 pw, u32 ph, i32 max_super_shift);
i32  rs_median9_i32(const i32 a[9]);
struct rs_shift rs_estimate_bayer_shift_3x3_mem(const u16 *ref_img, const u16 *cur_img,
                                                u32 width, u32 height,
                                                u16 *tile_scratch);

/* 5. Sony Uncompressed 14-Bit ARW Parser + SR2SubIFD Decrypt & WB (0x7313) / BlackLevel (0x7310) */
void rs_sony_decrypt_words(u32 *data, u32 n_words, u32 key);
u32  rs_arw_parse_header(const u8 *hdr_buf, u32 hdr_len, u64 file_size, struct rs_arw_info *out);

/* 6. Spec-Compliant Adobe DNG 1.4 (27 tags) & CinemaDNG 1.4 (31 tags, 16-bit OR 14-bit Packed!) */
void rs_smpte_frames_to_bcd(u32 total_frames, u32 timebase, u32 drop_frame, u8 out_bcd[8]);
void rs_smpte_bcd_to_str(const u8 bcd[8], char out_str[12]);
void rs_format_cdng_reel_name(char out_reel[32], const char *clip_id, const struct rs_slate_info *slate);
u32  rs_dng_build_header(const struct rs_dng_params *p, u8 *out_buf, u32 out_cap,
                         u32 *hdr_len_out, u32 *pixel_off_out);
u32  rs_cdng_build_header(const struct rs_dng_params *p, u8 *out_buf, u32 out_cap,
                          u32 *hdr_len_out, u32 *pixel_off_out);
u32  rs_cdng_format_sidecar_json(char *out_buf, u32 out_cap,
                                 const char *clip_id, const char *reel_name,
                                 u32 width, u32 height, u32 frame_count,
                                 i32 fps_num, i32 fps_den,
                                 const u8 start_bcd[8], const u8 end_bcd[8],
                                 u32 black_level, u32 white_level,
                                 u32 pack_14bit, const struct rs_slate_info *slate);

/* 7. Pure-Memory End-to-End Burst Stacker (Mean / Ghost-Reject / 3x3 Align) & CinemaDNG Frame Builder */
u64  rs_stack_scratch_bytes(u32 width, u32 band_rows);
u32  rs_stack_memory_burst_to_dng_ex(const u8 *const *arw_bufs, const u32 *arw_lens, u32 n_frames,
                                     u32 flags, u16 ghost_base_thr, u32 ghost_shot_shift,
                                     void *scratch, u64 scratch_bytes,
                                     u8 *dng_out, u32 dng_cap, u32 *dng_len_out,
                                     struct rs_shift *shifts_out);
u32  rs_stack_memory_burst_to_dng(const u8 *const *arw_bufs, const u32 *arw_lens, u32 n_frames,
                                  u32 do_align, void *scratch, u64 scratch_bytes,
                                  u8 *dng_out, u32 dng_cap, u32 *dng_len_out,
                                  struct rs_shift *shifts_out);
u32  rs_arw_memory_to_cdng_frame_ex(const u8 *arw_buf, u32 arw_len,
                                    u32 frame_idx, i32 fps_num, i32 fps_den, u32 timebase,
                                    const char *reel_name, u32 pack_14bit,
                                    u8 *dng_out, u32 dng_cap, u32 *dng_len_out);
u32  rs_arw_memory_to_cdng_frame(const u8 *arw_buf, u32 arw_len,
                                 u32 frame_idx, i32 fps_num, i32 fps_den, u32 timebase,
                                 const char *reel_name,
                                 u8 *dng_out, u32 dng_cap, u32 *dng_len_out);

/* 8. Reboot-Safe Sequence Parsers, DCIM Filter, Toast Formatter & Async SD Flush Poll */
int  rs_parse_rawn_seq(const char *name, u32 *out_seq);
int  rs_parse_cdng_seq(const char *name, u32 *out_seq);
int  rs_is_excluded_dcim_dir(const char *name);
int  rs_arw_path_is_newer(const char *full_path, const char *after_path);
void rs_format_saved_toast(char out[48], u32 is_cdng, u32 seq);
void rs_flush_poll_init(struct rs_flush_poll *fp, u32 expected_min);
u32  rs_flush_poll_step(struct rs_flush_poll *fp, u32 still_stat,
                        u32 found_count, u64 size_sum, u32 newest_hash, u32 cancel_req);

/* 9. Menu-Safe Capture Guard State Machine */
int  rs_is_liveview_sid(u32 sid);
int  rs_is_shooting_screen(u32 sid);
u32  rs_resolve_scrmgr_top_sid(const volatile u64 *view9,
                               const volatile u64 *ctrl3,
                               const volatile u32 *sid3);
void rs_guard_init(struct rs_capture_guard *g, u32 target_frames);
u32  rs_guard_tick_wait(struct rs_capture_guard *g, u32 cur_sid, u32 cancel_req);
u32  rs_guard_check_before_shot(struct rs_capture_guard *g, u32 cur_sid, u32 cancel_req);

/* 10. Safe-Zone Porter-Duff UNDER HUD Renderer (RGBA4444 fmt==1 & ABGR8888 fmt==2, y=54..66!) */
u16  rs_under_rgba4444(u16 dst_hud, u16 src_px);
u32  rs_under_abgr8888(u32 dst_hud, u16 src_px);
u32  rs_render_hud_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                             const struct rs_hud_snap *hud);

/* 11. Wave 44 Pure-Integer Silicon Safety Helpers (0-NAND 3-Tier SD Resolver, PID 40CE Decode, Mode Preempt) */
static inline u32 rs_decode_prm_shutter_type_core(u32 prm_val) {
    /* Ver. 2.01 EXTERN_VAL_SHUTTER_TYPE (0x07E6F220): 1=AUTO, 2=MECHA, 3=ELEC
     * -> Cetus PID 0x40CE (appFw:0x03527E78 strictly asserts 0=Auto, 1=Mech, 2=Elec!) */
    if (prm_val == 3u) return 2u;
    if (prm_val == 2u) return 1u;
    return 0u;
}

static inline int rs_should_preempt_mode(u32 phase, u32 sysmode) {
    /* Playback (4/5/6) ALWAYS preempts immediately; any non-Stills mode preempts once past WAIT_MENU
     * (so Movie mode during WAIT_MENU still reaches the explicit "SWITCH TO STILLS" guidance toast). */
    if (sysmode >= 4u) return 1;
    if (phase != RS_PHASE_WAIT_MENU && sysmode != RS_SYSMODE_STILLS) return 1;
    return 0;
}

static inline int rs_str_pfx(const char *s, const char *p) {
    if (!s || !p) return 0;
    while (*p) { if (*s++ != *p++) return 0; }
    return 1;
}

static inline int rs_is_forbidden_nand_dev(const char *s) {
    return rs_str_pfx(s, "/dev/nflash");
}

static inline char rs_norm_sd_drive_mask(int raw_letter, u32 mount_mask, int chk_mask) {
    char c = (char)(raw_letter & 0xFF);
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return 0;
    if (chk_mask && ((mount_mask >> (u32)(c - 'A')) & 1u) == 0u) return 0;
    return c;
}

typedef int (*rs_fsys_getdrv_fn_t)(const char *dev);
typedef u32 (*rs_fsys_getmnt_fn_t)(void);
typedef int (*rs_fsys_probe_dcim_fn_t)(char drv, void *ctx);

/* Strict 0-NAND 3-Tier Ver. 2.01 SD Drive Resolver:
 *   Tier 1: Sony exec_mount media_slots (0x07E5D0F8, 3 x 0x70 B), skipping any /dev/nflash*
 *   Tier 2: Fsys_GetDriveLetter on /nondev/rm2..3 + all 28 removable /dev/ entries from m_deviceFileInfo
 *           (uses chk_mask = have_mask && mask != 0 so transient mask==0 never falsely rejects a seated SD!)
 *   Tier 3: Strict 0-NAND mounted-drive fallback -- masks out ALL 7 libInfraFsys.so /dev/nflasha* NAND
 *           drives (15,23,24,25,27,28,29) and verifies read-only X:/DCIM directory existence via probe_dcim. */
static inline char rs_resolve_sd_drive_3tier(rs_fsys_getdrv_fn_t get_drv,
                                             rs_fsys_getmnt_fn_t get_mnt,
                                             const volatile u8 *media_slots,
                                             rs_fsys_probe_dcim_fn_t probe_dcim,
                                             void *probe_ctx) {
    static const char rm_devs_z[] = "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0";
    static const char sd_sufs_z[] =
        "mmcaa\0" "mmca\0" "mmcab\0" "mmcac\0" "mmcad\0"
        "mmcba\0" "mmcb\0" "mmcbb\0" "mmcbc\0" "mmcbd\0"
        "mmcca\0" "mmcc\0" "mmccb\0" "mmccc\0" "mmccd\0"
        "ms\0"    "mssdadp0\0" "mssdadp1\0"
        "sda\0"   "sdb\0"  "sdc\0"   "sdd\0"
        "sxs_blk0\0" "sxs_blk1\0" "usb_ext0\0" "nvme0n1\0" "nvme1n1\0" "nvme2n1\0";
    static const char nand_sufs_z[] = "15\0" "23\0" "24\0" "25\0" "27\0" "28\0" "29\0";

    int have_mask = (get_mnt != (rs_fsys_getmnt_fn_t)0) ? 1 : 0;
    u32 mask      = have_mask ? get_mnt() : 0u;
    int chk_mask  = (have_mask && mask != 0u) ? 1 : 0;
    char drv = 0, cand_drv = 0;

    if (media_slots) {
        for (u32 s = 0u; s < 3u; s++) {
            const volatile u8 *ent = media_slots + s * 0x70u;
            char sdev[24];
            for (u32 j = 0u; j < 21u; j++) {
                sdev[j] = (char)ent[4u + j];
                if (sdev[j] == '\0') break;
            }
            sdev[21] = '\0';
            if (rs_is_forbidden_nand_dev(sdev)) continue;
            char sd = rs_norm_sd_drive_mask((int)ent[0x19u], mask, chk_mask);
            if (sd == 0) continue;
            u32 mtype = (u32)ent[0x1cu] | ((u32)ent[0x1du] << 8u) |
                        ((u32)ent[0x1eu] << 16u) | ((u32)ent[0x1fu] << 24u);
            u32 st28  = (u32)ent[0x28u] | ((u32)ent[0x29u] << 8u) |
                        ((u32)ent[0x2au] << 16u) | ((u32)ent[0x2bu] << 24u);
            if (mtype == 3u || mtype == 9u || rs_str_pfx(sdev, "/nondev/rm") || rs_str_pfx(sdev, "/dev/mmc")) {
                drv = sd;
                break;
            } else if (cand_drv == 0 && (mtype != 0u || st28 != 0u || sdev[0] != '\0')) {
                cand_drv = sd;
            }
        }
    }

    if (drv == 0 && get_drv) {
        for (const char *p = rm_devs_z; *p && drv == 0; ) {
            drv = rs_norm_sd_drive_mask(get_drv(p), mask, chk_mask);
            while (*p++) {}
        }
        char devp[20];
        devp[0] = '/'; devp[1] = 'd'; devp[2] = 'e'; devp[3] = 'v'; devp[4] = '/';
        for (const char *p = sd_sufs_z; *p && drv == 0; ) {
            u32 k = 0u;
            while (p[k] && k < 14u) { devp[5u + k] = p[k]; k++; }
            devp[5u + k] = '\0';
            drv = rs_norm_sd_drive_mask(get_drv(devp), mask, chk_mask);
            while (*p++) {}
        }
    }

    if (drv == 0 && mask != 0u && get_drv && probe_dcim) {
        u32 nand_mask = 0u;
        char np[20];
        const char *npfx = "/dev/nflasha";
        for (u32 k = 0u; k < 12u; k++) np[k] = npfx[k];
        for (const char *p = nand_sufs_z; *p; ) {
            np[12] = p[0]; np[13] = p[1]; np[14] = '\0';
            char nd = rs_norm_sd_drive_mask(get_drv(np), 0u, 0);
            if (nd != 0) nand_mask |= (1u << (u32)(nd - 'A'));
            while (*p++) {}
        }
        u32 rem = mask & ~nand_mask;
        for (u32 b = 0u; b < 26u && drv == 0; b++) {
            if (((rem >> b) & 1u) != 0u) {
                char c = (char)('A' + b);
                if (probe_dcim(c, probe_ctx)) drv = c;
            }
        }
    }

    if (drv == 0) drv = cand_drv;
    return drv;
}

#endif /* RAW_STACK_CORE_H */
