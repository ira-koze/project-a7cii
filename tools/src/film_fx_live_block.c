/*
 * film_fx_live_block.c — Wave 26 Live Film FX (`film_fx_live_c2_v1`)
 *                        Real-Time Cortex-A53 NEON Wide-Radius Red-Orange Optical Halation
 *                        + 35mm Band-Pass Film Grain Preview (RGBA4444 Overlay).
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Resource Allocation (100% Ver. 2.01 Verified, 0 Collisions):
 *   - Donor Leaf : 0x05ADDAD8 (didx=0x0110, grp=271, sid=0x05C3, en9=0, scr0=0x02e1, fn88=0x1c28eac)
 *   - Native Rows: 7 exclusive iconless rows 896..902 @ 0x05AAFC20 (0 RB-tree rebinds!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave!
 *   - OffBitmap  : Direct peer render hook at hdr.e_hook (+0x34), magic 0x4C584646 ('FFXL')
 *                  dispatched FIRST by xpan_stills_c2_v1 so Halation & 35mm Grain sit
 *                  naturally UNDERNEATH Frame Guides, Mattes, Focus Rack HUD, Toasts & Sony HUD!
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (UX_SRC_FILMFX = 22u)
 *   - DMA Safety : 100% Read-Only DMA (dir == 0 hard invariant!), ephemeral 61,440 B bulk DMM
 *                  (2-3 DMAs/frame, auto-fallback 4,096 B), optional 'DMYL' yield-aware,
 *                  completion-synchronized AdamSequencer ring dedup, lazy scratch mmap/munmap.
 *   - ISA Safety : 100% RAM-Only, 0 NVRAM, 0 float/libm, 0 libc heap, 0 ADRP, 0 ARMv8.1 LSE.
 */
#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif

#include "live_halation_neon.h"
#ifndef FFX_SKIP_NEON_IMPL
#include "live_halation_neon.c"
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct ffx_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#include "film_fx_live_pool.h"
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define FFX_MAGIC              0x4C584646u /* 'FFXL' */
#define FFX_VERSION            1u
#define FFX_NROWS              7u

#define FFX_WORKER_STOPPED     0u
#define FFX_WORKER_STARTING    1u
#define FFX_WORKER_RUNNING     2u

/* Ephemeral bulk DMM (0.29% of 20 MB pool 0x01d0 -> 2-3 DMAs/frame; auto-fallback 4,096 B) */
#define FFX_DMM_FAST_SIZE      61440u
#define FFX_DMM_SAFE_SIZE       4096u
#define FFX_MULTI_DMA_MAX       3840u
#define FFX_UYVY_MAX_ROWS        224u
#define FFX_UYVY_MAX_STRIDE      768u
#define FFX_UYVY_BUF_BYTES     (FFX_UYVY_MAX_ROWS * FFX_UYVY_MAX_STRIDE) /* 172,032 B */

/* Verified Ver. 2.01 cpapp-b.bin Read-Only PRC L1 descriptors (100% dir == 0!) */
#define FFX_CP_PRC_ADAM_BASE   0x01211c80u
#define FFX_CP_PRC_ADAM_OFF    0x10u
#define FFX_CP_PRC_ADAM_LEN    0x200u /* 512 B (64B-aligned) */
#define FFX_CP_PRC_LC_BASE     0x0169d840u
#define FFX_CP_PRC_LC_OFF      0x28u
#define FFX_CP_PRC_LC_LEN      0xC0u  /* 192 B (64B-aligned) */

#define FFX_PRC_LEVEL_BYTES    0x10u
#define FFX_PRC_LEVELS         5u
#define FFX_PRC_SLOT_BYTES     0x68u
#define FFX_PRC_ADAM_RING_OFF  0x20u
#define FFX_PRC_ADAM_WIDX_OFF  0x1c0u
#define FFX_PRC_ADAM_COUNT_OFF 0x1c8u
#define FFX_PRC_ADAM_SPAN      0x1d0u
#define FFX_PRC_LC_SPAN        0x70u

#define FFX_BANK_INVALID       0u
#define FFX_BANK_LINUX_DRAM    1u
#define FFX_BANK_CP_DRAM_5G    2u
#define FFX_BANK_CP_DRAM_8G    3u

#define FFX_RAM_LO             0x400000000ULL
#define FFX_RAM_HI             0x500000000ULL

/* Verified Ver. 2.01 LiveView shooting screen IDs (LCD 3:2 + EVF 4:3; excludes Menu/Fn/Dialogs/Magnifier/Playback) */
#define FFX_LCD_SID_MASK       0x00805A2Du
#define FFX_EVF_SID_MASK       0x01002412u

/* Peer scope_osd_c2_v1 discovery for full-field mutual exclusion & optional 'DMYL' yield */
#define FFX_PEER_SCOPE_LEAF_VA 0x05A196D0UL
#define FFX_PEER_SCOPE_MAGIC   0x504F4353u /* 'SCOP' */
#define FFX_DMYL_MAGIC         0x4C594D44u /* 'DMYL' optional peer DMM yield tag */

/* Wave 40 lock-free peer Open Gate & FF60P discovery (prevents 16:9 cutoff when PRC valid_h==180!) */
#define FFX_PEER_OG_LEAF_VA    0x05A43BC8UL
#define FFX_PEER_OG_MAGIC_NTSC 0x4E474F4Du /* 'MOGN' */
#define FFX_PEER_OG_MAGIC_PAL  0x50474F4Du /* 'MOGP' */
#define FFX_PEER_FF60_LEAF_VA  0x05AA80B0UL
#define FFX_PEER_FF60_MAGIC    0x50303646u /* 'F60P' */
#define FFX_CP_OG_REG_BASE     0x00115780u /* 64B-aligned RO CP OG_MODE_REG_CP */
#define FFX_CP_LINE_A_BASE     0x001f8f40u /* 64B-aligned RO CP LINE_A (single-mode OG fallback) */
#define FFX_CP_LINE_A_OFF      0x0cu       /* 0x001f8f4c == 0 -> 3:2 Open Gate active! */

/* 24 fps cinema grain cadence (1000 / 24 = 41.67 ms) */
#define FFX_GRAIN_CADENCE_MS   41u
#define FFX_TOAST_DUR_MS       1600u

/*
 * 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_offbmp_hook()`):
 *   +0x00: magic    = 'FFXL' (0x4C584646)
 *   +0x04: version  = 1
 *   +0x08: base     = appFw.so load base
 *   +0x10: data     = 4 KB RW anonymous volatile control block
 *   +0x18: e_avail  = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x30: e_worker = ffx_worker_main
 *   +0x34: e_hook   = ffx_render_offbitmap (probed by xpan_stills!)
 */
struct ffx_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 7 */
    u32 e_worker;       /* +0x30: ffx_worker_main */
    u32 e_hook;         /* +0x34: ffx_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct ffx_hdr) == 0x40u, "ffx_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct ffx_hdr, magic)    == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct ffx_hdr, version)  == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct ffx_hdr, base)     == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct ffx_hdr, data)     == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct ffx_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct ffx_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct ffx_hdr, e_hook)   == 0x34u, "hdr.e_hook");

struct ffx_adam_tok {
    u32 widx;
    u32 ring_count;
    u32 frame_seq;
    u32 frame_id;
    u64 y_phys;
};

struct ffx_prc_desc {
    u64 y_phys;
    u32 valid_w;
    u32 valid_h;
    u32 canvas_w;
    u32 row_stride;
    u32 level;
    u32 bank;
    u32 cp_addr;
    u32 frame_seq;
    u32 frame_id;
};

/*
 * Lazy anonymous mmap scratch (~1.46 MB): allocated ONLY when preset != 0 and
 * cleanly unmapped on preset == 0 or Level 38 Put-Back! (0 B libc heap!)
 */
struct ffx_scratch {
    lh_state_t lh;
    u8         uyvy_buf[FFX_UYVY_BUF_BYTES];
    u16        fb[2][LH_OUT_W * LH_OUT_H];
    uint64_t   fb_row_nz[2][4]; /* 240-row active bitmask per half-res buffer (0=skip row!) */
    u32        fb_is_half[2];   /* 1=320x240 half-res halation, 0=640x480 full-res grain/cinema */
};

#define FFX_SCRATCH_MMAP_BYTES (((sizeof(struct ffx_scratch)) + 4095ULL) & ~4095ULL)

/*
 * 4 KB anonymous RW volatile control region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics.
 */
struct ffx_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 preset;             /* +0x24 (dw[9]): 0..6 (lh_preset_t) */
    u32 front_idx;          /* +0x28 (dw[10]): 0 or 1 */
    u32 ready_seq;          /* +0x2c (dw[11]): bumped on front swap; 0 when inactive */
    u32 drawn_seq;          /* +0x30 (dw[12]): last ready_seq blitted */
    u32 frames_captured;    /* +0x34 (dw[13]) */
    u32 frames_blitted;     /* +0x38 (dw[14]) */
    u32 dup_skips;          /* +0x3c (dw[15]) */
    u32 scope_yields;       /* +0x40 (dw[16]): yields to scope_osd full-field mode */
    u32 rec_pauses;         /* +0x44 (dw[17]): pauses during REC transitions */
    u32 dmm_fast_used;      /* +0x48 (dw[18]): 61,440 B bulk DMM count */
    u32 dmm_fallback_used;  /* +0x4c (dw[19]): 4,096 B fallback DMM count */

    /* 0x50+: Extended volatile state */
    u32 worker_spawns;
    u32 worker_exits;
    u32 wakeup_calls;
    u32 dma_errors;
    u32 dmm_fail;
    u32 dmm_yield_skips;
    u32 src_kind;           /* 0=NONE, 1=PRC_ADAM, 2=PRC_LC */
    u32 prc_w;
    u32 prc_h;
    u32 last_sid;
    u32 last_sm;
    u32 active_y0;          /* 60 (16:9) or 0 (3:2 OG) */
    u32 active_h;           /* 360 (16:9) or 480 (3:2 OG) */
    u32 grain_frame_idx;    /* 24 fps cadence counter */
    u32 ui_reading_idx;     /* Dekker guard: 0=idle, 1=fb[0], 2=fb[1] */
    u32 scratch_mapped;     /* 1 while lazy mmap scratch is live */
    u32 has_adam_tok;
    u32 have_cached_uyvy;
    u32 cached_src_h;
    u32 cached_stride;
    u32 last_rendered_preset;
    u32 lc_dup_streak;
    u32 cp_og_mode;

    u64 last_grain_ms;
    u64 scratch_ptr;        /* volatile pointer to lazy struct ffx_scratch (0 when unmapped) */
    u64 libsencore_base;
    u64 libobj_base;

    struct ffx_adam_tok last_adam_tok;
    u64 rec[2u * FFX_NLABELS];
};

_Static_assert(__builtin_offsetof(struct ffx_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct ffx_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct ffx_data, preset)       == 0x24u, "dw[9] preset");
_Static_assert(__builtin_offsetof(struct ffx_data, ready_seq)    == 0x2cu, "dw[11] ready_seq");
_Static_assert(sizeof(struct ffx_data) <= 4096u, "ffx_data must fit in 4 KB control page");

typedef u64 ffx_u64_a __attribute__((aligned(1), may_alias));

static inline u16 ffx_rd16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8u));
}

static inline u32 ffx_rd32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

static inline u64 ffx_rd64(const u8 *p) {
    return (u64)ffx_rd32(p) | ((u64)ffx_rd32(p + 4u) << 32u);
}

static inline void ffx_burst_copy(u8 *dst, const u8 *src, u32 len) {
    u32 i = 0u;
#if defined(__ARM_NEON) && !defined(LH_FORCE_SCALAR)
    for (; i + 64u <= len; i += 64u) {
        uint8x16_t v0 = vld1q_u8(src + i +  0u);
        uint8x16_t v1 = vld1q_u8(src + i + 16u);
        uint8x16_t v2 = vld1q_u8(src + i + 32u);
        uint8x16_t v3 = vld1q_u8(src + i + 48u);
        vst1q_u8(dst + i +  0u, v0);
        vst1q_u8(dst + i + 16u, v1);
        vst1q_u8(dst + i + 32u, v2);
        vst1q_u8(dst + i + 48u, v3);
    }
    for (; i + 16u <= len; i += 16u) {
        vst1q_u8(dst + i, vld1q_u8(src + i));
    }
#endif
    for (; i + 8u <= len; i += 8u) {
        *(ffx_u64_a *)(dst + i) = *(const ffx_u64_a *)(src + i);
    }
    for (; i < len; i++) dst[i] = src[i];
}

/* Pure lock-free LiveView classifier & ScreenManager z-order resolver (identical to xpan_stills & scope_osd) */
static u32 ffx_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((FFX_LCD_SID_MASK | FFX_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 ffx_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                      const volatile u64 *ctrl3,
                                      const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !ffx_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !ffx_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !ffx_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

/* Classify physical DRAM bank (verified cpapp-b.bin 0x00cee7b0 / 0x00ceeeb0) */
static u32 ffx_classify_phys_bank(u64 phys, u64 min_bytes, u32 *out_cp_addr) {
    if (out_cp_addr) *out_cp_addr = 0u;
    if (phys == 0ULL || (phys & 0x3fULL) != 0ULL || min_bytes == 0ULL) return FFX_BANK_INVALID;
    u64 end = phys + min_bytes;
    if (end < phys) return FFX_BANK_INVALID;
    if (phys >= FFX_RAM_LO && end <= FFX_RAM_HI) return FFX_BANK_LINUX_DRAM;
    if (phys >= 0x500000000ULL && end <= 0x57e000000ULL) {
        if (out_cp_addr) *out_cp_addr = (u32)(0x80000000ULL + (phys - 0x500000000ULL));
        return FFX_BANK_CP_DRAM_5G;
    }
    if (phys >= 0x800000000ULL && end <= 0x880000000ULL) {
        if (out_cp_addr) *out_cp_addr = (u32)(phys - 0x800000000ULL);
        return FFX_BANK_CP_DRAM_8G;
    }
    return FFX_BANK_INVALID;
}

static int ffx_try_prc_level(const u8 *lvl_16b, u32 level, struct ffx_prc_desc *out) {
    u64 phys     = ffx_rd64(lvl_16b + 0x00u);
    u16 canvas_w = ffx_rd16(lvl_16b + 0x08u);
    u16 height   = ffx_rd16(lvl_16b + 0x0au);
    u16 valid_w  = ffx_rd16(lvl_16b + 0x0cu);
    u16 valid_h  = ffx_rd16(lvl_16b + 0x0eu);

    if (valid_w < 320u || valid_w > canvas_w || canvas_w > 384u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 120u || valid_h > height || height > FFX_UYVY_MAX_ROWS) return 0;

    u32 stride = (u32)canvas_w * 2u;
    if (stride > FFX_UYVY_MAX_STRIDE) return 0;
    u64 min_bytes = (u64)stride * (u64)valid_h;
    u32 cp_addr = 0u;
    u32 bank = ffx_classify_phys_bank(phys, min_bytes, &cp_addr);
    if (bank == FFX_BANK_INVALID) return 0;

    out->y_phys     = phys;
    out->valid_w    = valid_w;
    out->valid_h    = valid_h;
    out->canvas_w   = canvas_w;
    out->row_stride = stride;
    out->level      = level;
    out->bank       = bank;
    out->cp_addr    = cp_addr;
    return 1;
}

static int ffx_parse_prc_slot_l1(const u8 *slot_buf, u32 slot_bytes, struct ffx_prc_desc *out) {
    if (!slot_buf || !out || slot_bytes < FFX_PRC_LEVELS * FFX_PRC_LEVEL_BYTES) return 0;
    out->frame_seq = (slot_bytes >= 0x54u) ? ffx_rd32(slot_buf + 0x50u) : 0u;
    out->frame_id  = (slot_bytes >= 0x5cu) ? ffx_rd32(slot_buf + 0x58u) : 0u;
    /* Strictly prefer PRC L1 (320x180 16:9 or 320x213 3:2 OG, stride 640 B) */
    if (ffx_try_prc_level(slot_buf + 1u * FFX_PRC_LEVEL_BYTES, 1u, out)) return 1;
    if (ffx_try_prc_level(slot_buf + 0u * FFX_PRC_LEVEL_BYTES, 0u, out)) return 1;
    return 0;
}

static int ffx_parse_adam_ring_l1(const u8 *adam_raw, u32 raw_bytes,
                                  struct ffx_prc_desc *out_desc,
                                  struct ffx_adam_tok *out_tok) {
    if (!adam_raw || !out_desc || raw_bytes < FFX_PRC_ADAM_SPAN) return 0;
    u32 widx = ffx_rd32(adam_raw + FFX_PRC_ADAM_WIDX_OFF);
    if (widx >= 4u) return 0;
    u32 latest = (widx + 3u) & 3u;
    const u8 *slot = adam_raw + FFX_PRC_ADAM_RING_OFF + latest * FFX_PRC_SLOT_BYTES;
    if (!ffx_parse_prc_slot_l1(slot, FFX_PRC_SLOT_BYTES, out_desc)) return 0;
    if (out_tok) {
        out_tok->widx       = widx;
        out_tok->ring_count = ffx_rd32(adam_raw + FFX_PRC_ADAM_COUNT_OFF);
        out_tok->frame_seq  = out_desc->frame_seq;
        out_tok->frame_id   = out_desc->frame_id;
        out_tok->y_phys     = out_desc->y_phys;
    }
    return 1;
}

static int ffx_adam_tok_eq(const struct ffx_adam_tok *a, const volatile struct ffx_adam_tok *b) {
    return (a->widx == b->widx &&
            a->ring_count == b->ring_count &&
            a->frame_seq == b->frame_seq &&
            a->frame_id == b->frame_id &&
            a->y_phys == b->y_phys) ? 1 : 0;
}

/* Check whether a scope_osd mode is a full-field color overlay requiring mutual exclusion */
static u32 ffx_is_scope_fullfield_mode(u32 scope_mode) {
    /* False Color (4), IRE Spectrum (5), EL Zone (9), Astro Night Red (10) */
    return (scope_mode == 4u || scope_mode == 5u || scope_mode == 9u || scope_mode == 10u) ? 1u : 0u;
}

/* Wave 40 Full-Frame Open Gate & Stills Viewport Classifier:
 *   - Stills (sm==2) OR PRC src_h >= 200 OR 3:2/4:3 Open Gate Movie (og_mode in {1,2,6} or ff60_mode==2)
 *     -> FULL-FRAME [0..480) (fixes 60px top/bottom 16:9 cutoff & vertical misalignment when PRC reports valid_h==180!)
 *   - 2.4:1 CinemaScope Movie (og_mode in {3..5} or ff60_mode==3) -> exact [106..374)
 *   - Stock 16:9 Movie -> [60..420) */
static void ffx_compute_active_band(u32 sm, u32 src_h, u32 og_mode, u32 ff60_mode,
                                    u32 *out_y0, u32 *out_h) {
    if (sm == 2u || src_h >= 200u ||
        (sm == 3u && (og_mode == 1u || og_mode == 2u || og_mode == 6u || ff60_mode == 2u))) {
        *out_y0 = 0u;
        *out_h  = LH_OUT_H;
    } else if (sm == 3u && ((og_mode >= 3u && og_mode <= 5u) || ff60_mode == 3u)) {
        *out_y0 = 106u;
        *out_h  = 268u;
    } else {
        *out_y0 = LH_ACTIVE_Y0;
        *out_h  = LH_ACTIVE_H;
    }
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct ffx_hdr H = {
    FFX_MAGIC, FFX_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, FFX_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct ffx_data *)H.data)

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long n, long a, long b) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(101, (long)&ts, 0L); /* SYS_nanosleep */
}

static u64 read_monotonic_ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec = 0L; ts.nsec = 0L;
    if (sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts) < 0) return 0ULL;
    return (u64)ts.sec * 1000ULL + (u64)(ts.nsec / 1000000L);
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

static u32 read_active_sid(void) {
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return ffx_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

/* Lock-free peer scope_osd probe: returns active scope mode (0..12) AND optional 'DMYL' yield flag. */
static u32 probe_peer_scope_info(u32 *out_dmm_yield) {
    if (out_dmm_yield) *out_dmm_yield = 0u;
    if (H.base < 0x10000ULL) return 0u;
    u64 fn_va = *(const volatile u64 *)(H.base + FFX_PEER_SCOPE_LEAF_VA + 0xa8ULL);
    if (fn_va < 0x10000ULL) return 0u;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0u;
    u64 blk = fn_va & ~0xfffULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != FFX_PEER_SCOPE_MAGIC) return 0u;
    if (h32[1] != 1u && h32[1] != 2u) return 0u;
    if (h64[1] != H.base) return 0u;
    u32 e_avail = h32[10]; /* scope_hdr +0x28 */
    u64 dp = h64[2];       /* scope_hdr +0x10 */
    if (blk + (u64)e_avail != fn_va || dp < 0x10000ULL || (dp & 0xfffULL) != 0ULL) return 0u;
    const volatile u32 *dw = (const volatile u32 *)dp;
    if (out_dmm_yield) {
        /* Wave 26 unified 'DMYL' scope_dmm_yield handshake @ dp + 0x17F080 */
        const volatile struct scope_dmm_yield_ctrl *yc =
            (const volatile struct scope_dmm_yield_ctrl *)(dp + SCOPE_DMM_YIELD_OFF);
        if (__atomic_load_n(&yc->magic, __ATOMIC_ACQUIRE) == SCOPE_DMM_YIELD_MAGIC &&
            __atomic_load_n(&yc->version, __ATOMIC_ACQUIRE) == SCOPE_DMM_YIELD_VERSION) {
            *out_dmm_yield = __atomic_load_n(&yc->yield_req, __ATOMIC_ACQUIRE);
        }
    }
    return __atomic_load_n(&dw[6], __ATOMIC_ACQUIRE); /* state->mode @ +0x18 */
}

/* Wave 40 lock-free peer og_menu_c2_v1 / og_menu_pal_c2_v1 probe (dw[3]=last: 1=4K 3:2, 2=5.7K 3:2, 3..5=2.4:1, 6=4:3 PAL) */
static u32 probe_peer_og_mode(void) {
    if (H.base < 0x10000ULL) return 0u;
    u64 fn_va = *(const volatile u64 *)(H.base + FFX_PEER_OG_LEAF_VA + 0xa8ULL);
    if (fn_va < 0x10000ULL || (fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) return 0u;
    u64 blk = fn_va & ~0xfffULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if ((h32[0] != FFX_PEER_OG_MAGIC_NTSC && h32[0] != FFX_PEER_OG_MAGIC_PAL) ||
        h32[1] != 1u || h64[1] != H.base) return 0u;
    u32 e_avail = h32[6]; /* hdr.e_avail @ +0x18 */
    u64 dp = h64[2];      /* hdr.data    @ +0x10 */
    if (blk + (u64)e_avail != fn_va || dp < 0x10000ULL || (dp & 0xfffULL) != 0ULL) return 0u;
    const volatile u32 *dw = (const volatile u32 *)dp;
    /* Return 0xFF sentinel when og_menu has never been queried (gets==0 && commits==0)
     * so cold-boot --mode multi / --mode single falls back to live CP OG_MODE_REG_CP! */
    if (__atomic_load_n(&dw[1], __ATOMIC_ACQUIRE) == 0u &&
        __atomic_load_n(&dw[2], __ATOMIC_ACQUIRE) == 0u) return 0xFFu;
    u32 m = __atomic_load_n(&dw[3], __ATOMIC_ACQUIRE);
    return (m <= 6u) ? m : 0u;
}

/* Wave 40 lock-free peer ff60p_menu_c2_v1 probe (m: 1=FF60 16:9, 2=FF60 3:2 OG, 3=FF60 2.4:1) */
static u32 probe_peer_ff60p_mode(void) {
    if (H.base < 0x10000ULL) return 0u;
    u64 fn_va = *(const volatile u64 *)(H.base + FFX_PEER_FF60_LEAF_VA + 0xa8ULL);
    if (fn_va < 0x10000ULL || (fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) return 0u;
    u64 blk = fn_va & ~0xfffULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    u32 ver = h32[1];
    if (h32[0] != FFX_PEER_FF60_MAGIC || (ver != 1u && ver != 2u) || h64[1] != H.base) return 0u;
    u32 e_avail = h32[6];
    u64 dp = h64[2];
    if (blk + (u64)e_avail != fn_va || dp < 0x10000ULL || (dp & 0xfffULL) != 0ULL) return 0u;
    const volatile u32 *dw = (const volatile u32 *)dp;
    u32 m = __atomic_load_n(&dw[(ver >= 2u) ? 9u : 3u], __ATOMIC_ACQUIRE);
    return (m <= 3u) ? m : 0u;
}

/* Urgent zero-throttle appFw redraw wakeup (DRAW_STATE_B = 0, identical to scope_osd v4!) */
static void request_appfw_redraw(void) {
    volatile struct ffx_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
}

static struct ffx_scratch *alloc_scratch_anon(void) {
    long p = sc6(222 /* SYS_mmap */, 0, (long)FFX_SCRATCH_MMAP_BYTES,
                 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANON */, -1, 0);
    if ((p & 0xfffL) != 0L || (u64)p >= 0xfffffffffffff000ULL || (u64)p < 0x10000ULL) {
        return 0;
    }
    return (struct ffx_scratch *)(u64)p;
}

static void free_scratch_anon(struct ffx_scratch *sc) {
    if (sc) {
        (void)sc2(215 /* SYS_munmap */, (long)(u64)sc, (long)FFX_SCRATCH_MMAP_BYTES);
    }
}

static void ffx_emit_toast(const char *msg, u32 accent) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_FILMFX, UX_PRIO_ACTION, accent, FFX_TOAST_DUR_MS,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}

struct ffx_worker_io {
    u32       dmm_size;
    alloc_t   alloc;
    free_t    dfree;
    xfer_t    xfer;
    long      devmem_fd;
    u32       dmm_handle;
    u64       dmm_phys;
    u64       dmm_map_base;
    u64       dmm_map_len;
    const u8 *dmm_buf;
    int       yield_held;
};

static int parse_hex(const char *s, u64 *out, const char **endp) {
    u64 v = 0UL; int any = 0;
    while (*s) {
        u32 dig;
        if (*s >= '0' && *s <= '9') dig = (u32)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') dig = (u32)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') dig = (u32)(*s - 'A' + 10);
        else break;
        v = (v << 4u) | dig;
        any = 1; s++;
    }
    *out = v; *endp = s;
    return any;
}

static int ends_with(const char *line, u32 n, const char *suf, u32 sl) {
    if (n < sl) return 0;
    for (u32 i = 0u; i < sl; i++)
        if (line[n - sl + i] != suf[i]) return 0;
    return 1;
}

__attribute__((noinline))
static u64 find_libsencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct ffx_data *d = DATA();
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) return 0UL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u; int over = 0;
    u64 sc_base = 0UL;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && ends_with(line, ln, s_sc, (u32)(sizeof(s_sc) - 1u))) {
                line[ln] = 0;
                u64 lo = 0UL, hi = 0UL, foff = 1UL;
                const char *p = line, *ep = 0;
                if (parse_hex(p, &lo, &ep) && *ep == '-') {
                    p = ep + 1;
                    if (parse_hex(p, &hi, &ep) && *ep == ' ' &&
                        ep[1] == 'r' && ep[3] == 'x' && ep[4] == 'p' && ep[5] == ' ') {
                        p = ep + 6;
                        if (parse_hex(p, &foff, &ep) && foff == 0UL && hi > lo && (lo & 0xfffUL) == 0UL) {
                            const volatile u8 *eh = (const volatile u8 *)lo;
                            if (eh[0] == 0x7fu && eh[1] == 'E' && eh[2] == 'L' && eh[3] == 'F') {
                                sc_base = lo;
                                break;
                            }
                        }
                    }
                }
            }
            ln = 0u; over = 0;
        }
        if (sc_base) break;
    }
    (void)sc1(57, fd);
    if (sc_base) __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
    return sc_base;
}

static int resolve_sencore_ro_hal(alloc_t *out_al, free_t *out_fr, xfer_t *out_xf) {
    static const char s_al[] = "_Z9dmm_allocjPj";
    static const char s_fr[] = "_Z8dmm_freej";
    static const char s_xf[] = "sen_dma_transfer";
    u64 sc = find_libsencore_base();
    if (sc &&
        prologue_ok(sc, SENCORE_DMM_ALLOC, G_DMM_ALLOC, 8u) &&
        prologue_ok(sc, SENCORE_DMM_FREE,  G_DMM_FREE,  8u) &&
        prologue_ok(sc, SENCORE_DMA_XFER,  G_DMA_XFER,  8u)) {
        *out_al = (alloc_t)(sc + SENCORE_DMM_ALLOC);
        *out_fr = (free_t) (sc + SENCORE_DMM_FREE);
        *out_xf = (xfer_t) (sc + SENCORE_DMA_XFER);
        return 1;
    }
    dlsym_t dl = (H.base >= 0x10000ULL) ? APPFW_FN(dlsym_t, APPFW_DLSYM) : 0;
    if (!dl) return 0;
    *out_al = (alloc_t)dl(0, s_al);
    *out_fr = (free_t) dl(0, s_fr);
    *out_xf = (xfer_t) dl(0, s_xf);
    return (*out_al && *out_fr && *out_xf) ? 1 : 0;
}

static int ffx_io_has_dmm(const struct ffx_worker_io *io) {
    return (io->dmm_phys != 0ULL && io->dmm_buf != 0 && io->dmm_size != 0u) ? 1 : 0;
}

static int ffx_dmm_acquire(struct ffx_worker_io *io) {
    if (ffx_io_has_dmm(io)) return 1;
    volatile struct ffx_data *d = DATA();
    u32 try_sizes[2] = { FFX_DMM_FAST_SIZE, FFX_DMM_SAFE_SIZE };
    io->dmm_size     = 0u;
    io->dmm_handle   = 0u;
    io->dmm_phys     = 0ULL;
    io->dmm_map_base = 0ULL;
    io->dmm_map_len  = 0ULL;
    io->dmm_buf      = 0;
    io->yield_held   = 0;
    if (!io->alloc || !io->dfree || io->devmem_fd < 0) return 0;

    /* Cooperatively yield scope_osd's persistent 61,440 B DMM handle before acquiring unit 0x192! */
    io->yield_held = scope_dmm_yield_acquire(H.base);

    for (u32 k = 0u; k < 2u; k++) {
        u32 req_sz = try_sizes[k];
        u32 handle = 0u;
        u64 phys = io->alloc(req_sz, &handle);
        if (!phys || (phys & 0x3fULL) != 0ULL || phys < FFX_RAM_LO || phys + req_sz > FFX_RAM_HI) {
            if (phys) (void)io->dfree(handle);
            continue;
        }
        u64 lead   = phys & 0xFFFULL;
        u64 maplen = (lead + req_sz + 0xFFFULL) & ~0xFFFULL;
        long m = sc6(222, 0, (long)maplen, 1 /* PROT_READ */, 1 /* MAP_SHARED */, io->devmem_fd, (long)(phys - lead));
        if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL) {
            (void)io->dfree(handle);
            continue;
        }
        io->dmm_size     = req_sz;
        io->dmm_handle   = handle;
        io->dmm_phys     = phys;
        io->dmm_map_base = (u64)m;
        io->dmm_map_len  = maplen;
        io->dmm_buf      = (const u8 *)((u64)m + lead);
        if (req_sz >= FFX_DMM_FAST_SIZE) d->dmm_fast_used++;
        else d->dmm_fallback_used++;
        return 1;
    }
    if (io->yield_held) {
        io->yield_held = 0;
        scope_dmm_yield_release(H.base);
    }
    d->dmm_fail++;
    d->err = 4u;
    return 0;
}

static void ffx_dmm_release(struct ffx_worker_io *io) {
    io->dmm_size = 0u;
    if (io->dmm_map_base) {
        (void)sc2(215, (long)io->dmm_map_base, (long)io->dmm_map_len);
        io->dmm_map_base = 0ULL;
        io->dmm_map_len  = 0ULL;
        io->dmm_buf      = 0;
    }
    if (io->dmm_phys && io->dfree) {
        (void)io->dfree(io->dmm_handle);
        io->dmm_phys   = 0ULL;
        io->dmm_handle = 0u;
    }
    if (io->yield_held) {
        io->yield_held = 0;
        scope_dmm_yield_release(H.base);
    }
}

/* HARD INVARIANT: 100% READ-ONLY DMA (direction == 0 ALWAYS! Audited by Capstone!). */
__attribute__((noinline))
static int ffx_cp_read_ro(struct ffx_worker_io *io, u32 cp_addr, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : FFX_DMM_SAFE_SIZE;
    if (!dst || len == 0u || len > cap || (cp_addr & 0x3fu) != 0u || (len & 0x3fu) != 0u) return 0;
    if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
    if (io->xfer(0u, (u64)cp_addr, io->dmm_phys, len) != 0u) return 0;
    ffx_burst_copy(dst, io->dmm_buf, len);
    return 1;
}

__attribute__((noinline))
static int ffx_prc_read_chunk_ro(struct ffx_worker_io *io, const struct ffx_prc_desc *pd,
                                 u64 rel_off, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : FFX_DMM_SAFE_SIZE;
    if (!pd || !dst || len == 0u || len > cap) return 0;
    u64 phys = pd->y_phys + rel_off;
    if (phys < pd->y_phys) return 0;

    if (pd->bank == FFX_BANK_CP_DRAM_8G || pd->bank == FFX_BANK_CP_DRAM_5G) {
        u64 cp_lim = (pd->bank == FFX_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64   = (u64)pd->cp_addr + rel_off;
        u64 a_lo   = cp64 & ~63ULL;
        u64 a_hi   = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n      = (u32)(a_hi - a_lo);
        u32 lead   = (u32)(cp64 - a_lo);
        if (a_hi > cp_lim || n == 0u || n > cap) return 0;
        if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
        /* HARD INVARIANT: direction == 0 ALWAYS! */
        if (io->xfer(0u, a_lo, io->dmm_phys, n) != 0u) return 0;
        ffx_burst_copy(dst, io->dmm_buf + lead, len);
        return 1;
    }

    if (pd->bank == FFX_BANK_LINUX_DRAM) {
        if (phys < FFX_RAM_LO || phys + (u64)len > FFX_RAM_HI || io->devmem_fd < 0) return 0;
        u64 p_lo   = phys & ~0xFFFULL;
        u64 lead   = phys - p_lo;
        u64 maplen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        long m = sc6(222, 0, (long)maplen, 1 /* PROT_READ */, 1 /* MAP_SHARED */, io->devmem_fd, (long)p_lo);
        if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL) return 0;
        ffx_burst_copy(dst, (const u8 *)(u64)m + lead, len);
        (void)sc2(215, m, (long)maplen);
        return 1;
    }
    return 0;
}

void *ffx_worker_main(void *arg);

__attribute__((noinline))
static int spawn_ffx_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_cr = (pt_create_t)dl(0, s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init  = (pt_attr_init_t)dl(0, s_ainit);
    pt_attr_setint_t  p_det   = (pt_attr_setint_t)dl(0, s_adet);
    pt_attr_destroy_t p_dest  = (pt_attr_destroy_t)dl(0, s_adest);
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0UL;
    u64 attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1); /* PTHREAD_CREATE_DETACHED */
            rc = p_cr(&tid, (const void *)attr, entry, 0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, 0, entry, 0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)dl(0, s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct ffx_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < FFX_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + FFX_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + FFX_LABELS[i].va_b);
        if ((cur_a != FFX_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != FFX_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[FFX_NLABELS];
    for (u32 i = 0u; i < FFX_NLABELS; i++) {
        int id = mk((void *)table, FFX_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < FFX_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + FFX_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + FFX_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

/* Sample RO CP OG_MODE_REG_CP (0x00115780) + single-mode CP LINE_A (0x001f8f4c) while DMM is held */
static void ffx_refresh_cp_og_mode_ro(struct ffx_worker_io *io, volatile struct ffx_data *d) {
    u8 og_raw[64];
    if (ffx_cp_read_ro(io, FFX_CP_OG_REG_BASE, og_raw, 64u)) {
        u32 ogw = ffx_rd32(og_raw);
        if ((ogw & 0xFFFF0000u) == 0x4F470000u) {
            u32 oi = ogw & 0xFFFFu;
            d->cp_og_mode = (oi <= 6u) ? oi : 0u;
        } else if (ogw == 0u) {
            u8 la_raw[64];
            if (ffx_cp_read_ro(io, FFX_CP_LINE_A_BASE, la_raw, 64u) &&
                ffx_rd32(la_raw + FFX_CP_LINE_A_OFF) == 0u) {
                d->cp_og_mode = 1u;
            } else {
                d->cp_og_mode = 0u;
            }
        } else {
            d->cp_og_mode = 0u;
        }
    }
}

#else /* HOST_TEST stubs */
extern struct ffx_data g_ffx_host_data;
#define DATA() ((volatile struct ffx_data *)&g_ffx_host_data)

struct ffx_worker_io {
    u32 dmm_size;
    int dmm_held;
};

extern u32  ffx_host_sysmode(void);
extern u32  ffx_host_rec_status(void);
extern u32  ffx_host_active_sid(void);
extern u32  ffx_host_peer_scope(u32 *out_dmm_yield);
extern u32  ffx_host_peer_og_mode(void);
extern u32  ffx_host_peer_ff60_mode(void);
extern u64  ffx_host_monotonic_ms(void);
extern void ffx_host_sleep_ms(u32 ms);
extern void ffx_host_request_redraw(void);
extern struct ffx_scratch *ffx_host_scratch_alloc(void);
extern void ffx_host_scratch_free(struct ffx_scratch *sc);
extern int  ffx_host_dmm_acquire(u32 req_size);
extern void ffx_host_dmm_release(void);
extern int  ffx_host_cp_read_ro(u32 cp_addr, u8 *dst, u32 len);
extern int  ffx_host_devmem_read_ro(u64 phys, u8 *dst, u32 len);
extern int  ffx_host_spawn_worker(void);
extern u32  ffx_host_label_make(void);
extern void ffx_host_emit_toast(const char *msg, u32 accent);

static u32  read_sysmode(void)       { return ffx_host_sysmode(); }
static u32  read_rec_status(void)    { return ffx_host_rec_status(); }
static u32  read_active_sid(void)    { return ffx_host_active_sid(); }
static u32  probe_peer_scope_info(u32 *y) { return ffx_host_peer_scope(y); }
static u32  probe_peer_og_mode(void)      { return ffx_host_peer_og_mode(); }
static u32  probe_peer_ff60p_mode(void)   { return ffx_host_peer_ff60_mode(); }
static u64  read_monotonic_ms(void)  { return ffx_host_monotonic_ms(); }
static void sleep_ms(u32 ms)         { ffx_host_sleep_ms(ms); }
static void request_appfw_redraw(void) { ffx_host_request_redraw(); DATA()->wakeup_calls++; }
static struct ffx_scratch *alloc_scratch_anon(void) { return ffx_host_scratch_alloc(); }
static void free_scratch_anon(struct ffx_scratch *sc) { ffx_host_scratch_free(sc); }
static int  spawn_ffx_worker(void)   { return ffx_host_spawn_worker(); }
static u32  label_make(void)         { return ffx_host_label_make(); }
static void ffx_emit_toast(const char *msg, u32 accent) {
    (void)ux_post_toast(0ULL, UX_SRC_FILMFX, UX_PRIO_ACTION, accent, FFX_TOAST_DUR_MS,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    ffx_host_emit_toast(msg, accent);
}
static int ffx_io_has_dmm(const struct ffx_worker_io *io) {
    return (io->dmm_held != 0 && io->dmm_size != 0u) ? 1 : 0;
}
static int ffx_dmm_acquire(struct ffx_worker_io *io) {
    if (ffx_io_has_dmm(io)) return 1;
    volatile struct ffx_data *d = DATA();
    u32 try_sizes[2] = { FFX_DMM_FAST_SIZE, FFX_DMM_SAFE_SIZE };
    io->dmm_held = 0; io->dmm_size = 0u;
    for (u32 k = 0u; k < 2u; k++) {
        if (ffx_host_dmm_acquire(try_sizes[k]) == 0) {
            io->dmm_held = 1;
            io->dmm_size = try_sizes[k];
            if (try_sizes[k] >= FFX_DMM_FAST_SIZE) d->dmm_fast_used++;
            else d->dmm_fallback_used++;
            return 1;
        }
    }
    d->dmm_fail++;
    d->err = 4u;
    return 0;
}
static void ffx_dmm_release(struct ffx_worker_io *io) {
    if (io->dmm_held) {
        ffx_host_dmm_release();
        io->dmm_held = 0;
    }
    io->dmm_size = 0u;
}
static int ffx_cp_read_ro(struct ffx_worker_io *io, u32 cp_addr, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : FFX_DMM_SAFE_SIZE;
    if (!io->dmm_held || !dst || len == 0u || len > cap || (cp_addr & 0x3fu) || (len & 0x3fu)) return 0;
    return (ffx_host_cp_read_ro(cp_addr, dst, len) == 0) ? 1 : 0;
}
static int ffx_prc_read_chunk_ro(struct ffx_worker_io *io, const struct ffx_prc_desc *pd,
                                 u64 rel_off, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : FFX_DMM_SAFE_SIZE;
    if (!io->dmm_held || !pd || !dst || len == 0u || len > cap) return 0;
    if (pd->bank == FFX_BANK_CP_DRAM_8G || pd->bank == FFX_BANK_CP_DRAM_5G) {
        u64 cp64 = (u64)pd->cp_addr + rel_off;
        return (ffx_host_cp_read_ro((u32)cp64, dst, len) == 0) ? 1 : 0;
    }
    if (pd->bank == FFX_BANK_LINUX_DRAM) {
        return (ffx_host_devmem_read_ro(pd->y_phys + rel_off, dst, len) == 0) ? 1 : 0;
    }
    return 0;
}
static void ffx_refresh_cp_og_mode_ro(struct ffx_worker_io *io, volatile struct ffx_data *d) {
    (void)io; (void)d;
}
#endif

static void ensure_labels(void) {
    volatile struct ffx_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void ensure_worker_started(volatile struct ffx_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) != 0u) return;
    u32 exp = FFX_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, FFX_WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (spawn_ffx_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, FFX_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        }
    }
}

static u32 is_rec_transition(void) {
    u32 rst = read_rec_status();
    /* Pause during REC start/stop transitions (1, 3, 4); steady STANDBY (0) & RECORDING (2) run cleanly! */
    return (rst == 1u || rst == 3u || rst == 4u) ? 1u : 0u;
}

static void clear_front_ready(volatile struct ffx_data *d, u32 wake_ui) {
    u32 prev = __atomic_exchange_n(&d->ready_seq, 0u, __ATOMIC_ACQ_REL);
    if (prev != 0u && wake_ui) {
        request_appfw_redraw();
    }
}

/* Single capture + ARM64 NEON halation/grain render + double-buffer swap step.
 * Returns 1 to keep running, 0 when preset == OFF or shutdown == 1. */
__attribute__((noinline))
static int ffx_worker_step(struct ffx_worker_io *io, struct ffx_scratch *sc) {
    volatile struct ffx_data *d = DATA();
    u32 preset = __atomic_load_n(&d->preset, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        preset == (u32)LH_PRESET_OFF || preset >= (u32)LH_PRESET_COUNT) {
        ffx_dmm_release(io);
        return 0;
    }

    u32 sm  = read_sysmode();
    u32 sid = read_active_sid();
    d->last_sm  = sm;
    d->last_sid = sid;

    /* Active ONLY in Stills (2) or Movie (3) LiveView; pause cleanly in Menus/Playback/Dialogs */
    if ((sm != 2u && sm != 3u) || !ffx_is_liveview_sid(sid)) {
        ffx_dmm_release(io);
        d->has_adam_tok = 0u;
        clear_front_ready(d, 1u);
        sleep_ms(100u);
        return 1;
    }

    /* Pause during Movie REC transitions (rst in {1, 3, 4}) -> 0 DMM/DMA contention! */
    if (is_rec_transition()) {
        ffx_dmm_release(io);
        d->rec_pauses++;
        sleep_ms(100u);
        return 1;
    }

    /* Mutual exclusion vs scope_osd full-field color overlays (FC=4, IRE=5, ELZ=9, AstroRed=10)
     * + optional 'DMYL' yield-awareness! */
    u32 dmm_yield = 0u;
    u32 scope_mode = probe_peer_scope_info(&dmm_yield);
    if (ffx_is_scope_fullfield_mode(scope_mode)) {
        ffx_dmm_release(io);
        d->scope_yields++;
        d->has_adam_tok = 0u;
        clear_front_ready(d, 1u);
        sleep_ms(80u);
        return 1;
    }
    if (dmm_yield != 0u) {
        ffx_dmm_release(io);
        d->dmm_yield_skips++;
        sleep_ms(2u);
        return 1;
    }

    /* Wave 35 zero-lag capture:
     *   - When scope_osd is OFF (scope_mode == 0) & no peer DMYL yield is requested, hold our
     *     61,440 B DMM persistently across LiveView frames (matching scope_osd's proven 3-IPC
     *     steady-state path: 0 per-frame dmm_alloc/mmap/munmap/dmm_free overhead!).
     *   - When a compact scope overlay (1..3, 6..8) is co-resident, release DMM after every frame
     *     so both modules share DMM unit 0x192 cooperatively without starvation! */
    int keep_dmm_persistent = (scope_mode == 0u) ? 1 : 0;

    lh_config_t cfg = lh_config_for_preset((lh_preset_t)preset);
    u32 preset_changed = (preset != d->last_rendered_preset) ? 1u : 0u;

    /* 24 fps cinema grain cadence clock check */
    u64 now_ms = read_monotonic_ms();
    u32 grain_due = 0u;
    if (cfg.grain_enable) {
        if (d->last_grain_ms == 0ULL || now_ms == 0ULL ||
            (now_ms >= d->last_grain_ms && (now_ms - d->last_grain_ms) >= (u64)FFX_GRAIN_CADENCE_MS)) {
            grain_due = 1u;
        }
    }

    /* Acquire (or reuse persistent) 61,440 B (or 4,096 B fallback) DMM buffer */
    if (!ffx_dmm_acquire(io)) {
        sleep_ms(150u);
        return 1;
    }

    struct ffx_prc_desc pd;
    struct ffx_adam_tok tok;
    u32 have_tok = 0u;
    u32 src_kind = 0u;
    u32 dup_frame = 0u;

    /* Wave 40 Zero-Lag Capture Fix (matching proven 60fps scope_osd_block.c:1636!):
     *   Step 1A: Prefer AdamSequencer 4-slot completion-synchronized PRC L1 ring (0x01211c80, 512 B RO DMA)
     *            which advances widx/ring_count/frame_seq on EVERY completed LiveView frame — eliminates the
     *            ~0.5-1.0 s trailing lag caused by LC PRC AE-metering cadence stalls!
     *   Step 1B: Seamless fallback to LC PRC (0x0169d840, 192 B RO DMA) with anti-stall cap (max 2 consecutive
     *            dedup skips) so a static AE-metering descriptor word can NEVER freeze Live Film FX! */
    u8 adam_raw[FFX_CP_PRC_ADAM_LEN];
    if (ffx_cp_read_ro(io, FFX_CP_PRC_ADAM_BASE, adam_raw, FFX_CP_PRC_ADAM_LEN) &&
        ffx_parse_adam_ring_l1(adam_raw + FFX_CP_PRC_ADAM_OFF, FFX_PRC_ADAM_SPAN, &pd, &tok)) {
        src_kind = 1u;
        have_tok = 1u;
        d->lc_dup_streak = 0u;
        u32 has_hw_seq = (tok.ring_count != 0u || tok.frame_seq != 0u || tok.frame_id != 0u) ? 1u : 0u;
        if (!preset_changed && has_hw_seq && d->has_adam_tok &&
            ffx_adam_tok_eq(&tok, &d->last_adam_tok) &&
            __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u) {
            dup_frame = 1u;
        }
    } else {
        u8 lc_raw[FFX_CP_PRC_LC_LEN];
        if (ffx_cp_read_ro(io, FFX_CP_PRC_LC_BASE, lc_raw, FFX_CP_PRC_LC_LEN) &&
            ffx_parse_prc_slot_l1(lc_raw + FFX_CP_PRC_LC_OFF, FFX_PRC_LC_SPAN, &pd)) {
            src_kind = 2u;
            have_tok = 1u;
            tok.widx       = 0x4Cu;
            tok.ring_count = ffx_rd32(lc_raw + FFX_CP_PRC_LC_OFF + 0x54u);
            tok.frame_seq  = pd.frame_seq;
            tok.frame_id   = pd.frame_id;
            tok.y_phys     = pd.y_phys;
            u32 has_hw_seq = (tok.ring_count != 0u || tok.frame_seq != 0u || tok.frame_id != 0u) ? 1u : 0u;
            if (!preset_changed && has_hw_seq && d->has_adam_tok &&
                ffx_adam_tok_eq(&tok, &d->last_adam_tok) &&
                d->lc_dup_streak < 2u &&
                __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u) {
                dup_frame = 1u;
                d->lc_dup_streak++;
            } else {
                d->lc_dup_streak = 0u;
            }
        }
    }

    if (src_kind == 0u) {
        ffx_dmm_release(io);
        d->src_kind = 0u;
        sleep_ms(80u);
        return 1;
    }

    /* Duplicate frame fast-skip: 0 pixel DMAs!
     * Keep persistent DMM when scope_osd is OFF & 61,440 B fast buffer is held -> 1 ms cadence lock! */
    if (dup_frame && (!grain_due || !d->have_cached_uyvy)) {
        if (!keep_dmm_persistent || io->dmm_size < FFX_DMM_FAST_SIZE) {
            ffx_dmm_release(io);
        }
        d->dup_skips++;
        sleep_ms(1u);
        return 1;
    }

    u32 src_h  = pd.valid_h;
    u32 stride = pd.row_stride;
    int cap_ok = 1;

    if (!dup_frame) {
        /* Step 2: Bulk contiguous PRC L1 capture (2 DMAs for 320x180, 3 DMAs for 320x213!) */
        if (stride == 0u || src_h < 120u || src_h > FFX_UYVY_MAX_ROWS ||
            (u32)(src_h * stride) > FFX_UYVY_BUF_BYTES) {
            ffx_dmm_release(io);
            sleep_ms(80u);
            return 1;
        }
        u32 dma_cap = (io->dmm_size >= FFX_DMM_FAST_SIZE) ? (io->dmm_size & ~63u) : FFX_MULTI_DMA_MAX;
        u32 rows_per_dma = dma_cap / stride;
        if (rows_per_dma == 0u) rows_per_dma = 1u;
        if (src_h > rows_per_dma && src_h <= rows_per_dma * 2u) {
            u32 half = (src_h + 1u) >> 1u;
            if (half * stride <= dma_cap) rows_per_dma = half;
        }
        for (u32 r = 0u; r < src_h; r += rows_per_dma) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->preset, __ATOMIC_ACQUIRE) != preset ||
                is_rec_transition()) {
                cap_ok = 0;
                break;
            }
            u32 take = src_h - r;
            if (take > rows_per_dma) take = rows_per_dma;
            u32 span = take * stride;
            if (!ffx_prc_read_chunk_ro(io, &pd, (u64)r * (u64)stride, sc->uyvy_buf + r * stride, span)) {
                d->dma_errors++;
                cap_ok = 0;
                break;
            }
        }
        if (cap_ok && sm == 3u) {
            ffx_refresh_cp_og_mode_ro(io, d);
        }
        if (cap_ok) {
            d->have_cached_uyvy = 1u;
            d->cached_src_h     = src_h;
            d->cached_stride    = stride;
            d->src_kind         = src_kind;
            d->prc_w            = pd.valid_w;
            d->prc_h            = src_h;
            if (have_tok) {
                d->last_adam_tok.widx       = tok.widx;
                d->last_adam_tok.ring_count = tok.ring_count;
                d->last_adam_tok.frame_seq  = tok.frame_seq;
                d->last_adam_tok.frame_id   = tok.frame_id;
                d->last_adam_tok.y_phys     = tok.y_phys;
                d->has_adam_tok             = 1u;
            }
        }
    } else {
        /* Re-use cached UYVY frame for 24fps grain cadence step with 0 pixel DMAs! */
        src_h  = d->cached_src_h;
        stride = d->cached_stride;
        d->dup_skips++;
    }

    /* Release DMM immediately if sharing with compact scope_osd, on fallback 4 KB DMM, or on DMA error;
     * otherwise keep 61,440 B persistent handle for 3-IPC zero-lag 60 fps tracking! */
    if (!cap_ok || !keep_dmm_persistent || io->dmm_size < FFX_DMM_FAST_SIZE) {
        ffx_dmm_release(io);
    }

    if (!cap_ok) {
        sleep_ms(60u);
        return 1;
    }

    /* Step 3: Select back buffer (never overwrite the buffer currently read by UI thread!) */
    u32 cur_front = __atomic_load_n(&d->front_idx, __ATOMIC_ACQUIRE);
    u32 back = 1u - (cur_front & 1u);
    if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) {
        sleep_ms(1u);
        if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) return 1;
    }

    /* Advance 24 fps grain tile cadence when due */
    if (grain_due) {
        d->grain_frame_idx++;
        d->last_grain_ms = now_ms ? now_ms : (d->last_grain_ms + FFX_GRAIN_CADENCE_MS);
    }

    /* Wave 40 Full-Frame Open Gate & Stills Viewport Mapping:
     *   Stills (sm==2) OR Open Gate Movie (og_mode in {1,2,6} / ff60_mode==2) OR src_h>=200 -> FULL [0..480)!
     *   2.4:1 CinemaScope Movie (og_mode in {3..5} / ff60_mode==3) -> [106..374)!
     *   Stock 16:9 Movie -> [60..420)! */
    u32 og_mode   = 0u;
    if (sm == 3u) {
        u32 pog = probe_peer_og_mode();
        og_mode = (pog == 0xFFu) ? d->cp_og_mode : pog;
    }
    u32 ff60_mode = (sm == 3u) ? probe_peer_ff60p_mode() : 0u;
    u32 out_y0 = LH_ACTIVE_Y0;
    u32 out_h  = LH_ACTIVE_H;
    ffx_compute_active_band(sm, src_h, og_mode, ff60_mode, &out_y0, &out_h);

    /* Step 4: ARM64 Cortex-A53 NEON optical halation + 35mm band-pass film grain synthesis!
     *   - Halation-only presets (250D / 800T): Wave 40 half-res 320x240 + row_nz bitmask (4x fewer pixels,
     *     fits in L2 cache, skips empty rows on BOTH worker & UI thread -> sub-2ms zero-lag tracking!)
     *   - Grain / Combined Cinema presets: full native 640x480 for crisp 1:1 35mm grain texture! */
    if (cfg.halation_enable && !cfg.grain_enable) {
        sc->fb_is_half[back] = 1u;
        lh_render_halation_half_ex(
            &sc->lh, &cfg,
            sc->uyvy_buf, src_h, stride,
            sc->fb[back], out_y0 >> 1u, out_h >> 1u,
            sc->fb_row_nz[back]);
    } else {
        sc->fb_is_half[back] = 0u;
        lh_render_surface_ex(
            &sc->lh, &cfg,
            sc->uyvy_buf, src_h, stride,
            sc->fb[back], out_y0, out_h,
            d->grain_frame_idx, 1u);
    }

    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->preset, __ATOMIC_ACQUIRE) != preset) {
        ffx_dmm_release(io);
        return 1;
    }

    /* Step 5: Publish double-buffered front frame + urgent redraw wakeup (DRAW_STATE_B = 0)! */
    d->active_y0            = out_y0;
    d->active_h             = out_h;
    d->last_rendered_preset = preset;
    __atomic_store_n(&d->front_idx, back, __ATOMIC_RELEASE);
    u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
    if (next_seq == 0u) next_seq = 1u;
    __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
    d->frames_captured++;

    if (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) && !is_rec_transition()) {
        request_appfw_redraw();
    }

    /* Wave 35 zero-lag: immediately loop to poll next AdamSequencer token (0 artificial sleep lag!) */
    return 1;
}

/* Lazy worker pthread: maps anonymous scratch on start, unmaps cleanly on Off or L38 Put-Back! */
__attribute__((used, noinline))
void *ffx_worker_main(void *arg) {
    (void)arg;
    volatile struct ffx_data *d = DATA();
    __atomic_store_n(&d->worker_state, FFX_WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc3(119 /* SYS_sched_setscheduler */, 0, 0 /* SCHED_OTHER */, (long)&sp);
    }
#endif

    struct ffx_scratch *sc = alloc_scratch_anon();
    if (!sc) {
        d->err = 8u;
        d->worker_exits++;
        __atomic_store_n(&d->worker_state, FFX_WORKER_STOPPED, __ATOMIC_RELEASE);
        return (void *)0;
    }

    lh_init(&sc->lh, 0x35A7C201u);
    d->scratch_mapped       = 1u;
    d->have_cached_uyvy     = 0u;
    d->has_adam_tok         = 0u;
    d->last_rendered_preset = 0u;
    __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    alloc_t al = 0;
    free_t  fr = 0;
    xfer_t  xf = 0;
    if (resolve_sencore_ro_hal(&al, &fr, &xf)) {
        long fd = sc3(56, -100, (long)s_mem, 0 | 0x101000); /* O_RDONLY | O_SYNC */
        if (fd >= 0) {
            struct ffx_worker_io io;
            io.dmm_size     = 0u;
            io.alloc        = al;
            io.dfree        = fr;
            io.xfer         = xf;
            io.devmem_fd    = fd;
            io.dmm_handle   = 0u;
            io.dmm_phys     = 0ULL;
            io.dmm_map_base = 0ULL;
            io.dmm_map_len  = 0ULL;
            io.dmm_buf      = 0;

            while (ffx_worker_step(&io, sc)) {
                /* runs until preset == OFF or shutdown == 1 */
            }
            ffx_dmm_release(&io);
            (void)sc1(57, fd);
        } else {
            d->err = 5u;
        }
    } else {
        d->err = 3u;
    }
#else
    struct ffx_worker_io io;
    io.dmm_size = 0u;
    io.dmm_held = 0;
    while (ffx_worker_step(&io, sc)) {
        /* runs until preset == OFF or shutdown == 1 */
    }
    ffx_dmm_release(&io);
#endif

    /* Dekker-safe teardown: revoke scratch_ptr & ready_seq BEFORE waiting for UI blit drain & munmap! */
    __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
    for (u32 wait = 0u; wait < 50u; wait++) {
        if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_SEQ_CST) == 0u) break;
        sleep_ms(1u);
    }

    free_scratch_anon(sc);
    d->scratch_mapped = 0u;
    d->have_cached_uyvy = 0u;
    d->has_adam_tok = 0u;

    /* Trigger clean 2-FB OffBitmap wipe in xpan_stills */
    request_appfw_redraw();

    d->worker_exits++;
    __atomic_store_n(&d->worker_state, FFX_WORKER_STOPPED, __ATOMIC_SEQ_CST);
    /* Wave 38 linearizable Off -> Preset re-arm closure: if a new preset was committed
     * concurrently while this worker was draining/freeing scratch, re-arm immediately! */
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u) {
        u32 re_p = __atomic_load_n(&d->preset, __ATOMIC_SEQ_CST);
        if (re_p != (u32)LH_PRESET_OFF && re_p < (u32)LH_PRESET_COUNT) {
            ensure_worker_started(d);
        }
    }
    return (void *)0;
}

/*
 * 0-Cave Peer OffBitmap Render Hook (`hdr.e_hook @ +0x34`), dispatched FIRST by xpan_stills_c2_v1!
 *   - dst_virt == NULL: lock-free probe returning 1 if active & ready to draw, 0 otherwise.
 *   - dst_virt != NULL: composites active front_idx RGBA4444 overlay STRICTLY UNDER Sony HUD
 *                       (`dst_hud OVER src_fx`) via NEON lh_blit_surface_under_hud() and returns 1!
 */
u32 ffx_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct ffx_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 preset = __atomic_load_n(&d->preset, __ATOMIC_ACQUIRE);
    if (preset == (u32)LH_PRESET_OFF || preset >= (u32)LH_PRESET_COUNT) return 0u;

    /* Automatic mutual exclusion against scope_osd full-field color overlays (FC/IRE/ELZ/AstroRed) */
    u32 scope_mode = probe_peer_scope_info(0);
    if (ffx_is_scope_fullfield_mode(scope_mode)) {
        return 0u;
    }

    u32 rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (rseq == 0u) return 0u;
    u64 sp = __atomic_load_n(&d->scratch_ptr, __ATOMIC_ACQUIRE);
    if (sp == 0ULL) return 0u;

    if (!dst_virt) {
        return 1u; /* Active & ready -> tells xpan_stills to force clean full-frame repaint */
    }

    /* Dekker reader lock: publish ui_reading_idx BEFORE re-checking scratch_ptr! */
    u32 fidx = __atomic_load_n(&d->front_idx, __ATOMIC_ACQUIRE) & 1u;
    __atomic_store_n(&d->ui_reading_idx, fidx + 1u, __ATOMIC_SEQ_CST);
    sp   = __atomic_load_n(&d->scratch_ptr, __ATOMIC_SEQ_CST);
    rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (sp == 0ULL || rseq == 0u || __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_store_n(&d->ui_reading_idx, 0u, __ATOMIC_RELEASE);
        return 0u;
    }

    const struct ffx_scratch *sc = (const struct ffx_scratch *)sp;
    u32 ay0 = d->active_y0;
    u32 ah  = d->active_h;
    if (ah == 0u || ay0 + ah > LH_OUT_H) {
        ay0 = LH_ACTIVE_Y0;
        ah  = LH_ACTIVE_H;
    }

    if (sc->fb_is_half[fidx]) {
        lh_blit_half_surface_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                       sc->fb[fidx], ay0 >> 1u, ah >> 1u, sc->fb_row_nz[fidx]);
    } else {
        lh_blit_surface_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, sc->fb[fidx], ay0, ah);
    }

    d->drawn_seq = rseq;
    d->frames_blitted++;
    __atomic_store_n(&d->ui_reading_idx, 0u, __ATOMIC_RELEASE);
    return 1u;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (ffx_avail pinned @ +0x40 for leaf+0xa8 discovery!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#endif
u32 ffx_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

u32 ffx_cond(void) {
    ensure_labels();
    return 1u;
}

/* Lock-free get() (0 syscalls, 0 bl/blr!) */
u32 ffx_get(void) {
    volatile struct ffx_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= FFX_NROWS) return st - 1u;
    u32 p = __atomic_load_n(&d->preset, __ATOMIC_ACQUIRE);
    return (p < FFX_NROWS) ? p : 0u;
}

void ffx_set(u32 raw_val) {
    volatile struct ffx_data *d = DATA();
    ensure_labels();
    if (raw_val < FFX_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

u32 ffx_commit(u32 alias) {
    static const char toast_msgs[FFX_NROWS][28] = {
        "LIVE FX * OFF",
        "LIVE FX * 250D HALATION",
        "LIVE FX * 800T HALATION",
        "LIVE FX * 35MM 250D GRAIN",
        "LIVE FX * 35MM 500T GRAIN",
        "LIVE FX * CINEMA 250D",
        "LIVE FX * CINEMA 800T",
    };
    static const u8 toast_acc[FFX_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_GOLD,
        UX_ACCENT_GOLD,
        UX_ACCENT_CYAN,
        UX_ACCENT_CYAN,
        UX_ACCENT_GOLD,
        UX_ACCENT_GOLD,
    };

    volatile struct ffx_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < FFX_NROWS; i++) {
        if (FFX_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= FFX_NROWS && st >= 1u && st <= FFX_NROWS) {
        idx = st - 1u;
    }
    if (idx >= FFX_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->preset, idx, __ATOMIC_SEQ_CST);

    if (idx == (u32)LH_PRESET_OFF) {
        clear_front_ready(d, 1u);
    } else {
        d->has_adam_tok = 0u; /* Force immediate fresh render on preset switch */
        ensure_worker_started(d);
    }

    ffx_emit_toast(toast_msgs[idx], (u32)toast_acc[idx]);
    request_appfw_redraw();
    return 1u;
}
