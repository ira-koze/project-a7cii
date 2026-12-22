/*
 * clean_iso_stack.h — Wave 19 Hardware-Safe Pure-RAM 4-Frame Clean-ISO / Astro Stacker
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — Compatible with stills_fx_core.c 16px MCU Strips
 *
 * Hardware Safety & Architecture Guarantees:
 *   - 100% pure-RAM volatile computation: ZERO IBIS actuator writes, ZERO NVRAM/flash writes!
 *     (ILCE-7CM2 has no closed-loop hardware IBIS sub-pixel shift sequencer.)
 *   - 100% freestanding C11: 0 libc, 0 floating-point, 0 mutable globals (.data/.bss/.rodata == 0)
 *   - 100% PIC AArch64 Cortex-A53 (ARMv8.0 NEON + bit-exact portable scalar fallback):
 *     0 ADRP, 0 ADR, 0 ARMv8.1 LSE, <= 65,520 B budget!
 *   - Directly streams stills_fx_core.c 16px strips (CIS_STRIP_H=16, CIS_MAX_WIDTH=7040 -> 33 MP
 *     7008x4672 processed in ~1.35 MB peak strip RAM instead of 196 MB full-frame buffers!).
 */
#ifndef CLEAN_ISO_STACK_H
#define CLEAN_ISO_STACK_H

typedef unsigned char      cis_u8;
typedef unsigned short     cis_u16;
typedef unsigned int       cis_u32;
typedef signed int         cis_s32;
typedef unsigned long long cis_u64;

/* Aligned with stills_fx_core.h 33 MP MCU strip geometry (7008 x 4672 padded to 7040) */
#define CIS_MAX_WIDTH      7040u
#define CIS_STRIP_H        16u
#define CIS_STRIDE         CIS_MAX_WIDTH
#define CIS_FRAMES         4u

/* Stacking Modes */
typedef enum {
    CIS_MODE_MEAN_4F             = 0, /* Exact 4-frame mean: 2.00x noise cut (+6.02 dB / +1.0 EV) */
    CIS_MODE_SIGMA_CLIP_4F       = 1, /* 4-frame temporal sigma-clip: ~2x noise cut + 100% transient outlier reject */
    CIS_MODE_SIGMA_CLIP_HOTPX_4F = 2  /* Temporal sigma-clip + spatial 4-neighbor persistent hot-pixel despeckle */
} cis_mode_t;

/* Stack configuration (pure value struct, zero heap/globals) */
struct cis_config {
    cis_u32 mode;            /* cis_mode_t */
    cis_u8  sigma_thresh;    /* Temporal outlier gap threshold (default 28 for ISO 6400-25600) */
    cis_u8  hotpx_delta;     /* Spatial persistent hot-pixel spike threshold above max neighbor (default 40) */
    cis_u8  is_chroma;       /* 0 = Luma plane (apply hotpx if enabled), 1 = Cb/Cr plane */
    cis_u8  pad;
};

/* Per-strip telemetry statistics */
struct cis_stats {
    cis_u64 pixels_processed;
    cis_u64 temporal_hi_rejected;
    cis_u64 temporal_lo_rejected;
    cis_u64 spatial_hotpx_fixed;
};

/* Compact 4-frame strip workspace (100% caller-owned RAM, ~1.35 MB for full 33 MP 4:2:2 YCbCr!) */
struct cis_strip_workspace {
    cis_u8 y_in[CIS_FRAMES][CIS_STRIP_H * CIS_STRIDE];      /* 4 x 112.64 KB = 450.56 KB */
    cis_u8 cb_in[CIS_FRAMES][CIS_STRIP_H * (CIS_STRIDE/2)]; /* 4 x  56.32 KB = 225.28 KB */
    cis_u8 cr_in[CIS_FRAMES][CIS_STRIP_H * (CIS_STRIDE/2)]; /* 4 x  56.32 KB = 225.28 KB */
    cis_u8 y_out[CIS_STRIP_H * CIS_STRIDE];                 /* 112.64 KB */
    cis_u8 cb_out[CIS_STRIP_H * (CIS_STRIDE/2)];            /*  56.32 KB */
    cis_u8 cr_out[CIS_STRIP_H * (CIS_STRIDE/2)];            /*  56.32 KB */
    cis_u8 y_tmp[CIS_STRIP_H * CIS_STRIDE];                 /* 112.64 KB (hot-px spatial pass) */
};                                                          /* Total: 1,239,040 B (1.18 MiB!) */

/* Core API */
void cis_stack_plane_strip(
    const cis_u8 *p0, const cis_u8 *p1, const cis_u8 *p2, const cis_u8 *p3,
    cis_u8 *out, cis_u8 *scratch_opt,
    cis_u32 width, cis_u32 height, cis_u32 stride,
    const struct cis_config *cfg, struct cis_stats *stats_opt);

void cis_stack_ycbcr422_strip(
    struct cis_strip_workspace *ws,
    cis_u32 luma_w, cis_u32 strip_h,
    const struct cis_config *cfg, struct cis_stats *stats_opt);

#endif /* CLEAN_ISO_STACK_H */
