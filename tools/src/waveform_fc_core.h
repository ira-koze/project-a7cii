/*
 * waveform_fc_core.h — Pure freestanding C core for Sony ILCE-7CM2 (a7C II Ver. 2.01)
 *                      Live UYVY Waveform Monitor, Chroma Vectorscope (123 deg Skin-Tone),
 *                      Luma Histogram, ARRI/CineAlta Exposure-Key & Spectrum False Color,
 *                      On-Screen IRE Reference Scale Legend, & HUD-Underlay Compositor
 *                      (0 B .data/.bss, zero libc, native ABGR8888 + ARGB8888 + RGBA4444).
 */
#ifndef WAVEFORM_FC_CORE_H
#define WAVEFORM_FC_CORE_H

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

#define WF_W 256u
#define WF_H 128u
#define VS_W 160u
#define VS_H 160u
#define FC_W 640u
#define FC_H 240u
#define FC_LEGEND_W 352u
#define FC_LEGEND_H 20u
#define TL_W 96u
#define TL_H 22u
#define TL_GAP 2u
#define WF_DOCKED_H (TL_H + TL_GAP + WF_H)
#define PR_LANE_W 84u
#define WF_VPH_DESC_BYTES 0x98u

/* Verified Ver. 2.01 cpapp-b.bin uncompressed PRC 5-level 8-bit UYVY pyramid descriptors:
 *   - Tier 2 (AdamSequencer @ 0x01211c90, written by Movie 0x00b2f5ac & Still 0x004abd9a -> 0x0015dc84):
 *       +0x20..+0x1bf : 4 ring slots x 0x68 B
 *       +0x1c0        : u32 write_idx (0..3, incremented after write -> latest slot = (widx - 1) & 3)
 *   - Tier 3 (LC @ 0x0169d868, written by Movie 0x004d1576 & Still 0x004abb70 -> 0x00a46fa6):
 *       +0x00..+0x4f  : 5 levels x 0x10 B (identical per-level layout)
 *   Per-level 0x10 B layout (verified at cpapp 0x0027b610, 0x0027b672, 0x00b2c7ee, 0x00b2f5b6):
 *       +0x00: u64 phys      (64B-aligned DRAM bus address in 0x05/0x08/0x04 bank)
 *       +0x08: u16 canvas_w  (pixels; L0=640, L1=320 -> exact UYVY row stride = canvas_w * 2)
 *       +0x0a: u16 height    (rows; L0=360/426/480, L1=180/213/240)
 *       +0x0c: u16 valid_w   (pixels; normally == canvas_w)
 *       +0x0e: u16 valid_h   (rows; normally == height)
 */
#define WF_PRC_LEVEL_BYTES      0x10u
#define WF_PRC_LEVELS           5u
#define WF_PRC_SLOT_BYTES       0x68u
#define WF_PRC_ADAM_RING_OFF    0x20u
#define WF_PRC_ADAM_WIDX_OFF    0x1c0u
#define WF_PRC_ADAM_SPAN_BYTES  0x1d0u
#define WF_PRC_LC_SPAN_BYTES    0x70u

/* Verified Ver. 2.01 appFw.so active-screen bitmask (0x51f5250 name table + 0x51f7810 descriptor table):
 * Out of all 1,208 Ver. 2.01 screens, ONLY 24 have desc+0x30 (display output) in {1=LCD, 2=EVF}:
 *   bits  0..2  : scr0132_0001/2/3 (Movie LiveView All-Info LCD/EVF/Classical; 0002 has update_by_movie_layout)
 *   bits  3..5  : scr7173_0002_0003_LCD/EVF/Classical (Movie LiveView DISP variant)
 *   bit   6     : 0 (scr7286_0001 Big6 Home -> SUPPRESSED, f12=0)
 *   bits  7..8  : 0 (scr0101_0001/2 For-Viewfinder Info -> SUPPRESSED, no live image)
 *   bits  9..11 : scr7151_0002_lcd/evf/classical (Movie LiveView No-Disp-Info)
 *   bits 12..14 : scr0077_0002_LCD/EVF/Classical (Movie LiveView Level/Hist)
 *   bits 15..20 : scr0033_0002/3/4 & _evf (Focus Magnifier / MF Assist LiveView; Sony 0x188f9a4 & 0x1e4c018)
 *   bits 21..22 : 0 (scr0075_0014/13 -> SUPPRESSED, excluded by Sony 0x1e4c054, f12=0)
 *   bits 23..24 : scr7241_0001 & _evf (Movie LiveView; has update_by_movie_layout, f12=1/2)
 *   Plus explicit sids 225..226 (scr7199_0001 & _evf: Var. Shutter / Anti-Flicker LiveView, update_by_movie_layout).
 *   All menus (0x2e1, 0x2e5, 177..180), Fn, Key Selector (0xd4), dialogs (147..151, 486), Playback, USB, 0x4b7 -> SUPPRESSED.
 */
#define WF_LIVEVIEW_SID_MASK 0x019FFE3Fu

typedef enum {
    WF_RANGE_FULL  = 0, /* 0..255 (or 0..1023) -> 0..100% IRE */
    WF_RANGE_VIDEO = 1, /* 16..235 (or 64..940) -> 0..100% IRE (Rec.709 / S-Log3 limited range) */
} wf_range_t;

typedef enum {
    WF_PIXFMT_ARGB8888 = 0, /* 0xAARRGGBB, LE bytes [B,G,R,A] (libObj FormatInfo[5]) */
    WF_PIXFMT_ABGR8888 = 1, /* 0xAABBGGRR, LE bytes [R,G,B,A] (libObj FormatInfo[1], native OffBitmap) */
} wf_pixfmt_t;

typedef enum {
    WF_MODE_OFF           = 0, /* 100% stock: zero background DMA, zero OSD draw */
    WF_MODE_WAVEFORM      = 1, /* Live Luma Waveform Monitor (256x128) */
    WF_MODE_VECTORSCOPE   = 2, /* Live Chroma Vectorscope (160x160, 123 deg Skin-Tone I-line) */
    WF_MODE_HISTOGRAM     = 3, /* Live Luma Histogram (256x128, shadow crush & highlight clip) */
    WF_MODE_FALSE_COLOR   = 4, /* ARRI / Sony CineAlta Exposure-Key False Color (transparent neutral midtones + IRE bar) */
    WF_MODE_FC_SPECTRUM   = 5, /* Full-Field Atomos / SmallHD 11-Band IRE Spectrum Map (+ IRE bar) */
    WF_MODE_RGB_PARADE    = 6, /* Live 256x128 3-Channel RGB Parade (+ docked RED/ARRI Traffic Light) */
    WF_MODE_TRAFFIC_LIGHT = 7, /* Compact 96x22 RED/ARRI R/G/B/S Exposure Traffic-Light Clipping Meter ONLY */
    WF_MODE_WF_TRAFFIC    = 8, /* Live 256x128 Luma Waveform + docked RED/ARRI Traffic Light */
    WF_MODE_EL_ZONE       = 9, /* Wave 17: 15-Stop S-Log3 EL Zone Exposure Monitor (+ Stop Legend, Movie + Stills!) */
    WF_MODE_ASTRO_RED     = 10,/* Wave 17: 650 nm Scotopic Astro Night Vision (Pure Crimson +1.5 EV Lift, Movie + Stills!) */
    WF_MODE_ETTR_LIVE     = 11,/* Wave 24: Zero-DMA Live Auto-ETTR Clip-Margin Assistant (Movie + Stills!) */
    WF_MODE_ETTR_SNAP     = 12,/* Wave 24: 1-Click Volatile Auto-ETTR Exposure Snap (Standby only, 0 NVRAM!) */
    /* Wave 5 backwards-compatible aliases */
    WF_MODE_WAVEFORM_IRE   = 1,
    WF_MODE_WAVEFORM_SLOG3 = 2,
    WF_MODE_LUMA_HISTOGRAM = 3,
} wf_mode_t;

#define WF_MODE_MAX WF_MODE_ETTR_SNAP

/* RED/ARRI Exposure Traffic-Light & Goalpost Clipping Statistics (computed in-pass from UYVY) */
typedef struct {
    u32 total_px;     /* total evaluated pixels */
    u32 clip_r;       /* R >= 242 (>= 95% IRE) */
    u32 clip_g;       /* G >= 242 */
    u32 clip_b;       /* B >= 242 */
    u32 crush_s;      /* Y <= 10  (<= 4% IRE) */
    u32 clip_any;     /* R >= 242 || G >= 242 || B >= 242 */
    u32 hi_pct_x10;   /* highlight clip % * 10 (0..1000) */
    u32 lo_pct_x10;   /* shadow crush % * 10 (0..1000) */
    u8  stage_r;      /* 0=<0.1%, 1=0.1..1.0%, 2=1.0..3.0%, 3=>=3.0% */
    u8  stage_g;
    u8  stage_b;
    u8  stage_s;
} wf_traffic_stats_t;

typedef enum {
    FC_PROFILE_REC709_ARRI  = 0, /* Legacy Rec.709 IRE false color bands (.cube compatible) */
    FC_PROFILE_SLOG3_STOPS  = 1, /* Legacy S-Log3 stop-mapped bands (.cube compatible) */
    FC_PROFILE_CINE_KEY     = 2, /* Reference ARRI/CineAlta Exposure Key (transparent neutral midtones, 0 ghosting!) */
    FC_PROFILE_IRE_SPECTRUM = 3, /* Reference Atomos/SmallHD Full-Field 11-Band stepped IRE Spectrum */
    FC_PROFILE_EL_ZONE      = 4, /* Wave 17: Exact 15-Stop Sony S-Log3 EL Zone (18% Gray = 41% IRE Green) */
    FC_PROFILE_ASTRO_RED    = 5, /* Wave 17: 650 nm Scotopic Astro Night Red (G=B=0, +1.5 EV shadow lift, opaque) */
} fc_profile_t;

typedef enum {
    WF_BANK_INVALID    = 0,
    WF_BANK_LINUX_DRAM = 1, /* 0x4_00000000..0x4_ffffffff (Linux System RAM / DMM) */
    WF_BANK_CP_DRAM_5G = 2, /* 0x5_00000000..0x5_7dffffff -> CP 0x80000000..0xfdffffff (cpapp 0x00cee7b0[0]) */
    WF_BANK_CP_DRAM_8G = 3, /* 0x8_00000000..0x8_7fffffff -> CP 0x00000000..0x7fffffff (cpapp 0x00cee7b0[1]) */
} wf_phys_bank_t;

typedef enum {
    WF_VPH_OK             = 0,
    WF_VPH_ERR_NULL       = 1,
    WF_VPH_ERR_DCD_ACTIVE = 2, /* DCD compression active (+0x30 != 0): raw luma read strictly refused */
    WF_VPH_ERR_BAD_BITS   = 3, /* wordlen (+0x34) not in {0=8-bit, 1=10-bit} */
    WF_VPH_ERR_BAD_DIMS   = 4, /* width not in 320..1920 or height not in 180..1280 */
    WF_VPH_ERR_BAD_PHYS   = 5, /* y_phys null, unaligned, or outside known DRAM banks */
    WF_VPH_ERR_BAD_STRIDE = 6, /* stride < width */
} wf_vph_status_t;

typedef enum {
    WF_SRC_NONE     = 0,
    WF_SRC_VPH      = 1, /* Tier 1: VPH Ch0/Ch1 uncompressed (dcd==0) */
    WF_SRC_PRC_ADAM = 2, /* Tier 2: AdamSequencer 0x01211c90 PRC pyramid (dcd=0, 8-bit UYVY) */
    WF_SRC_PRC_LC   = 3, /* Tier 3: LC 0x0169d868 PRC pyramid (dcd=0, 8-bit UYVY) */
} wf_src_kind_t;

typedef enum {
    WF_PRC_OK         = 0,
    WF_PRC_ERR_NULL   = 1,
    WF_PRC_ERR_WIDX   = 2, /* Adam ring write_idx >= 4 */
    WF_PRC_ERR_NO_LVL = 3, /* Neither L0 nor L1 passed strict dims/phys validation */
} wf_prc_status_t;

/* Decoded uncompressed 8-bit packed UYVY PRC pyramid level
 * (Wave 11: prefers full-res L0 640x360 / 640x426, falling back cleanly to L1 320x180 / 320x213). */
typedef struct {
    u64 y_phys;
    u16 valid_w;
    u16 valid_h;
    u16 canvas_w;
    u16 height;
    u32 row_stride_bytes; /* canvas_w * 2 (8-bit packed UYVY, 2 B/px) */
    u32 level;            /* 0 = L0 (preferred 640px), 1 = L1 (fallback 320px) */
    u32 frame_seq;        /* slot +0x50 */
    u32 frame_id;         /* slot +0x58 */
    wf_phys_bank_t bank;
    u32 cp_addr;
} wf_prc_desc_t;

/* Decoded fields of cpapp-b.bin VPH UpdateYuv 0x98-byte descriptor (0x02269860 / 0x022698f8) */
typedef struct {
    u64 y_phys;         /* +0x00: 40-bit physical address (live silicon: 8-bit packed UYVY) */
    u16 width;          /* +0x08: frame width (live silicon: 1440) */
    u16 height;         /* +0x0a: frame height (live silicon: 1080) */
    u16 crop_x;         /* +0x0c */
    u16 crop_y;         /* +0x0e */
    u16 crop_w;         /* +0x10 */
    u16 crop_h;         /* +0x12 */
    u32 dcd;            /* +0x30: 0 = OFF (uncompressed), 1 = ON (DCD compressed) */
    u32 wordlen;        /* +0x34: 0 = 8-bit UYVY (2 B/px), 1 = 10-bit (4 B/px) */
    u32 dcd_comp_rate;  /* +0x38: 0..3 */
    u32 color_flag;     /* +0x3c: live silicon = 1 */
    u32 aspect;         /* +0x4c: 0..2 */
    u32 yrange_cs;      /* +0x50: yrange / colorspace */
    u32 output_dev;     /* +0x68: 1 -> ch1 (0x022698f8), 2/4/6 -> ch0 (0x02269860) */
    u16 dst_x;          /* +0x6c */
    u16 dst_y;          /* +0x6e */
    u16 dst_w;          /* +0x70 */
    u16 dst_h;          /* +0x72 */
    wf_phys_bank_t bank;
    u32 cp_addr;        /* Translated 32-bit CP address when bank is CP_DRAM_5G or CP_DRAM_8G */
    u32 row_bytes_min;  /* Tightly packed minimum bytes per row: width * (wordlen ? 4 : 2) */
} wf_vph_desc_t;

/* Exact BIONZ XR MLUT_FCD (+0x0540..+0x0578) register image */
typedef struct {
    u32 band_mask;      /* +0x540: 0x000001FF = all 9 bands enabled */
    u32 master_en;      /* +0x544: 1 = ON, 0 = OFF */
    u32 luma_kr_kg;     /* +0x550: Rec.709 Kr/Kg 11-bit weights (0x05b901b3) */
    u32 luma_kb;        /* +0x554: Rec.709 Kb 11-bit weight (0x00000094) */
    u32 bands[9];       /* +0x558..+0x578: (max_y15 << 16) | min_y15 (0..0x7fff) */
} mlut_fcd_regs_t;

/* Pack native libObj ABGR8888 (0xAABBGGRR) into Ver. 2.01 LCD OffBitmap fmt==1 16-bit RGBA4444
   (libObj FormatInfo[7] @ +0x27fab8: R:4@[15:12], G:4@[11:8], B:4@[7:4], A:4@[3:0]; Red = 0xF00F). */
u16 wf_pack_rgba4444_from_abgr8888(u32 abgr);

/* Bulk-pack ABGR8888 pixel array into native 16-bit RGBA4444 (supports in-place dst16 == (u16 *)src32!). */
void wf_pack_buffer_abgr8888_to_rgba4444(u16 *dst16, const u32 *src32, u32 count);

/* Straight-alpha Porter-Duff `dst_hud OVER src_scope` HUD-underlay compositors:
   - src_a == 0 -> returns dst_hud untouched (transparent neutral video pass-through!)
   - dst_a == 0 -> returns src_scope directly (pure freshly-cleared OffBitmap pixel, 0 self-blending!)
   - dst_a == max -> returns dst_hud untouched (opaque Sony HUD text/icon/AF box stays 100% razor-sharp!)
   - 0 < dst_a < max -> smooth straight-alpha composite of anti-aliased Sony HUD edge over src_scope. */
u16 wf_composite_under_hud_rgba4444(u16 dst_hud, u16 src_scope);
u32 wf_composite_under_hud_abgr8888(u32 dst_hud, u32 src_scope);

/* Classify 64B-aligned physical address into verified DRAM bank and compute 32-bit CP alias. */
wf_phys_bank_t wf_classify_phys_bank(u64 phys, u64 min_bytes, u32 *out_cp_addr);

/* Parse raw 0x98-byte VPH UpdateYuv descriptor and run all safety guards (DCD=0, bits, dims, phys). */
wf_vph_status_t wf_parse_and_validate_vph_desc(
    const u8 *raw_98b, u32 stride_pixels, wf_vph_desc_t *out);

/* Parse a single PRC 5-level descriptor block with explicit L0/L1 preference
 * (prefer_l0 != 0 -> prefers L0 640x360/640x426, fallback L1; prefer_l0 == 0 -> prefers L1, fallback L0). */
wf_prc_status_t wf_parse_prc_slot_pref(
    const u8 *slot_buf, u32 slot_bytes, u32 prefer_l0, wf_prc_desc_t *out);

/* Parse a single PRC 5-level descriptor block (0x68 B Adam slot or 0x70 B LC struct).
 * Prefers L0 (640x360 16:9 / 640x426 3:2 Open Gate, 2x horizontal sharpness) with automatic fallback to L1. */
wf_prc_status_t wf_parse_prc_slot(
    const u8 *slot_buf, u32 slot_bytes, wf_prc_desc_t *out);

/* Parse AdamSequencer 4-slot ring (0x01211c90..0x01211e5f), selecting latest slot (widx - 1) & 3. */
wf_prc_status_t wf_parse_prc_adam_ring_pref(
    const u8 *adam_raw, u32 raw_bytes, u32 prefer_l0, wf_prc_desc_t *out);
wf_prc_status_t wf_parse_prc_adam_ring(
    const u8 *adam_raw, u32 raw_bytes, wf_prc_desc_t *out);

/* Parse LC PRC descriptor (0x0169d868..0x0169d8d7). */
wf_prc_status_t wf_parse_prc_lc_desc_pref(
    const u8 *lc_raw, u32 raw_bytes, u32 prefer_l0, wf_prc_desc_t *out);
wf_prc_status_t wf_parse_prc_lc_desc(
    const u8 *lc_raw, u32 raw_bytes, wf_prc_desc_t *out);

/* Returns 1 iff sid is one of Ver. 2.01's 22 Movie LiveView shooting screens (not Menu/Fn/Big6/For-VF/Playback/USB). */
u32 wf_is_movie_liveview_screen_id(u32 sid);

/* Pure lock-free top-most ScreenManager z-order resolver matching appFw.so + 0x1e4bd4c / 0x1e4ba34:
 *   - view9 : sm + 0x2e8..0x328 (3 groups x 3 sub-layers f18=0..2)
 *   - ctrl3 : sm + 0x330..0x340 (ctrl[0..2])
 *   - sid3  : sm + 0x348..0x350 (active sid[0..2])
 * Ensures Group 2 system screens, Group 1 modal/caution dialogs (where ctrl3[0] LiveView stays non-zero
 * underneath!), and Group 0 f18>=1 overlays (Main Menu 0x2e1, Fn Menu 0xc4..0xd1) ALWAYS suppress scopes! */
u32 wf_resolve_scrmgr_top_sid(const volatile u64 *view9,
                              const volatile u64 *ctrl3,
                              const volatile u32 *sid3);

/* Pure Movie-LiveView-only suppression guard:
   returns 1 ONLY when mode in 1..WF_MODE_MAX, sysmode == 3 (Movie), and screen is LiveView. */
u32 wf_should_render_osd(u32 appfw_sysmode, u32 is_movie_liveview_screen, wf_mode_t mode);

/* Deterministic vertical-coherence UYVY row-stride verifier (tests align64 / align128 / align256 on rows 0..2).
   Returns detected row stride in bytes; sets *out_locked = 1 when texture confidence is high (0 = default align64). */
u32 wf_detect_uyvy_row_stride(
    const u8 *head_buf, u32 head_bytes, u32 width, u32 wordlen, u32 *out_locked);

/* ========================================================================
 * Live-Silicon 8-Bit Packed UYVY (Cb, Y0, Cr, Y1) Scope Renderers
 * ======================================================================== */

/* Render packed 8-bit UYVY rows into 256x128 Luma Waveform bitmap (ABGR8888 or ARGB8888). */
void wf_render_uyvy8_waveform_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_256x128, u32 *out_256x128);

/* Render packed 8-bit UYVY rows into 160x160 Chroma Vectorscope bitmap with 123 deg Skin-Tone
   I-line, 75%/100% rings, and 6 Rec.709 color target boxes. */
void wf_render_uyvy8_vectorscope_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_pixfmt_t fmt, u8 *density_160x160, u32 *out_160x160);

/* Render packed 8-bit UYVY rows into 256x128 Luma Histogram bitmap (caller provides 256 u32 bins). */
void wf_render_uyvy8_histogram_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u32 *bins_256, u32 *out_256x128);

/* Render packed 8-bit UYVY rows into (dst_w x dst_h) False Color overlay bitmap. */
void fc_render_uyvy8_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    u32 dst_w, u32 dst_h, fc_profile_t profile, u8 alpha, wf_pixfmt_t fmt,
    u32 *out_px);

/* Exact integer BT.709 UYVY macropixel [Cb, Y0, Cr, Y1] -> RGB pair (bit-exact with AArch64 NEON fast path). */
void wf_uyvy8_to_rgb_pair(
    u8 cb, u8 y0, u8 cr, u8 y1,
    u8 *r0, u8 *g0, u8 *b0, u8 *r1, u8 *g1, u8 *b1);

/* Compute RED/ARRI Exposure Traffic-Light & Goalpost clipping metrics in one UYVY pass (NEON accelerated). */
void wf_compute_traffic_light_uyvy8(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_traffic_stats_t *out);

/* Render standalone 96x22 RED/ARRI Exposure Traffic-Light Clipping Meter (R/G/B/S lamps + goalposts + %). */
void wf_render_traffic_light_to_fmt(
    const wf_traffic_stats_t *st, wf_pixfmt_t fmt, u32 *out_96x22);

/* Stamp docked 96x22 Traffic-Light pill onto top-right of a 256x152 combined scope surface (top 24 rows). */
void wf_stamp_docked_traffic_top(
    const wf_traffic_stats_t *st, wf_pixfmt_t fmt, u32 *out_256x152);

/* Render packed 8-bit UYVY rows into 256x128 3-Channel RGB Parade (3x84px R/G/B lanes) + optional Traffic-Light stats
 * in the exact same single pass (uses 32,256 B <= 32,768 B inside caller-supplied density_32k). */
void wf_render_uyvy8_rgb_parade_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_32k, u32 *out_256x128, wf_traffic_stats_t *out_stats);

typedef enum {
    WF_PANEL_LCD  = 0, /* 3:2 physical rear LCD (1024x684 VDF virtual panel -> 640x480 OffBitmap) */
    WF_PANEL_EVF  = 1, /* 4:3 physical OLED EVF (1024x768 VDF virtual panel -> 640x480 OffBitmap) */
    WF_PANEL_HDMI = 2, /* 16:9 external HDMI monitor (1920x1080 VDF virtual panel) */
} wf_panel_kind_t;

typedef struct {
    u32 x;
    u32 y;
    u32 w;
    u32 h;
} wf_rect_t;

/* Decode active Open Gate mode (0..5) from cpapp D-cache OG_MODE_REG_CP (0x00115780)
   with single-mode LINE_A (0x001f8f4c) fallback, matching evffill_c2_v1 CAVE2 verbatim:
     0 = Off (16:9), 1..2 = 4K/5.7K 3:2 Open Gate, 3..5 = 4K/5.7K/60p 2.4:1 CinemaScope. */
u32 wf_decode_og_mode(u32 og_reg_word, u32 line_a_word);

/* Resolve physical display panel kind (LCD 3:2 / EVF 4:3 / HDMI 16:9) from appFw PRM_display_output
   (0=EVF, 1=LCD, 2=NONE/HDMI-only), OffBitmap dimensions, and active screen ID fallback. */
wf_panel_kind_t wf_panel_kind_from_display_output(
    u32 prm_display_output, u32 bmp_w, u32 bmp_h, u32 sid);

/* Compute the exact active video viewport rectangle (vx, vy, vw, vh) on an OffBitmap (bmp_w x bmp_h)
   matching Sony VDF / evffill_c2_v1 geometry across all 6 OG modes x LCD/EVF/HDMI x Anamorphic De-Squeeze. */
void wf_compute_active_viewport(
    u32 og_mode, u32 dsq_word, wf_panel_kind_t panel, u32 bmp_w, u32 bmp_h, wf_rect_t *out);

/* Compute clean non-colliding top-Y coordinate for the 356x20 IRE Reference Legend Bar:
     - 3:2 Open Gate & 16:9 Off : y = 414..433 (right above Sony's bottom 44px exposure bar)
     - 2.4:1 CinemaScope / deep letterbox (vp.y + vp.h <= 392) : y = 394..413 (tucked in lower black bar). */
u32 wf_compute_ire_legend_y(const wf_rect_t *vp, u32 og_mode, u32 bmp_h);

/* Render one native 1:1 row `ry` (0..FC_LEGEND_H-1) of the 352x20 Reference Cinema IRE Legend Bar. */
void fc_render_ire_legend_row(
    u32 ry, fc_profile_t profile, wf_pixfmt_t fmt, u32 *out_row_352);

/* Stamp a crisp Reference Cinema IRE Scale Legend Bar (`0 | 18 | 41 | 55 | 70 | 85 | 95+`)
   onto the bottom-center of a rendered False Color / IRE Spectrum canvas (`dst_w >= 256 && dst_h >= 64`). */
void fc_stamp_ire_legend_bar(
    u32 *out_px, u32 dst_w, u32 dst_h, fc_profile_t profile, wf_pixfmt_t fmt);

/* ========================================================================
 * Wave 5 Planar Luma (8-bit / 10-bit) & MLUT_FCD APIs (100% Preserved)
 * ======================================================================== */

void wf_render_luma8_to_fmt(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_256x128, u32 *out_256x128);

void wf_render_luma10_to_fmt(
    const u16 *y_plane, u32 src_w, u32 src_h, u32 src_stride_px,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_256x128, u32 *out_256x128);

void wf_render_histogram_luma8_to_fmt(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u32 *bins_256, u32 *out_256x128);

void wf_render_histogram_luma10_to_fmt(
    const u16 *y_plane, u32 src_w, u32 src_h, u32 src_stride_px,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u32 *bins_256, u32 *out_256x128);

void wf_render_luma8_to_argb8888(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    wf_range_t range, u32 slog3_guides,
    u8 *density_256x128, u32 *out_argb_256x128);

void fc_build_mlut_fcd_regs(fc_profile_t profile, mlut_fcd_regs_t *out);

u32 fc_luma8_to_fmt(u8 y8, fc_profile_t profile, u8 alpha, wf_pixfmt_t fmt);

u32 fc_luma8_to_argb8888(u8 y8, fc_profile_t profile, u8 alpha);

void fc_render_luma8_to_fmt(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    u32 dst_w, u32 dst_h, fc_profile_t profile, u8 alpha, wf_pixfmt_t fmt,
    u32 *out_px);

void fc_render_luma8_to_argb8888(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    u32 dst_w, u32 dst_h, fc_profile_t profile, u8 alpha,
    u32 *out_argb);

#endif
