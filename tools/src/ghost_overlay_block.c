/*
 * ghost_overlay_block.c — Wave 30 Track 2 Continuity Ghost / Onion-Skin Overlay
 *                         + Split-Wipe 50/50 Compare + Edge-Diff Alignment
 *                         + Live Center 16x16 Spot IRE / Stop Meter (`ghost_overlay_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Resource Allocation (100% Ver. 2.01 Verified, 0 Live-Leaf Row Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05AB8C10 (didx=0x02A5 >= 0x200, grp=665 < 1425, sid=0x06FF,
 *                  en9=0->1, scr=(0x02E1, 0x04B7), stmv=(1,1), dead parent cont 0x297 v4c=0/v4e=0)
 *   - 7 Contiguous Dead Iconless Rows: 0x05A8B0A8..0x05A8B4F8 (aliases 2751, 2748, 2749, 2740..2743)
 *                  (0 live-leaf owners, ic0c=0xFFFFFFFF, ic48=0xFFFFFFFFFFFFFFFF, 3 dead RB-tree rebinds!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
 *   - OffBitmap  : Standardized 6-arg peer hook at hdr.e_hook (+0x34), magic 0x54534847 ('GHST')
 *                  dispatched lock-free via LEAF_VA + 0xA8 (Porter-Duff UNDER Sony HUD & Frame Guides!)
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (UX_SRC_GHOST = 26u)
 *   - DMA Safety : 100% Read-Only DMA (dir == 0 hard invariant audited by Capstone!),
 *                  ephemeral 61,440 B bulk DMM (auto-fallback 4,096 B), cooperative 'DMYL' yield,
 *                  Menu-safe ScreenManager (0x075B1BB0) grab deferral, bounded < 1.15 MB lazy
 *                  anonymous SYS_mmap scratch (mmap_live == 0 on Off/Put-Back!), optional SD
 *                  /DCIM/105REF/REF_NNNN.PPM export (0 M4ROOT touches!).
 *   - ISA Safety : 100% RAM-Only, 0 NVRAM, 0 NAND, 0 FP-arith, 0 ADRP, 0 ARMv8.1 LSE.
 */
#include "ghost_overlay_core.h"

typedef gh_u8  u8;
typedef gh_u16 u16;
typedef gh_u32 u32;
typedef gh_u64 u64;

#ifndef GHOST_SKIP_NEON_IMPL
#include "ghost_overlay_neon.c"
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
typedef int   (*fsys_getdrv_t)(const char *dev);
typedef u32   (*fsys_getmnt_t)(void);
typedef int   (*fsys_mkdir_t)(const char *path);
typedef int   (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*fsys_close_t)(void *hdl);

struct ghost_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "ghost_overlay_pool.h"
#else
#ifndef GHOST_NLABELS
#define GHOST_NLABELS 8u
static const u32 GHOST_ALIASES[7] = { 2751u, 2748u, 2749u, 2740u, 2741u, 2742u, 2743u };
#endif
#endif
#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

#define GHOST_WORKER_STOPPED     0u
#define GHOST_WORKER_STARTING    1u
#define GHOST_WORKER_RUNNING     2u

/* Ephemeral bulk DMM (61,440 B fast path, 4,096 B safe fallback — 0% persistent hold!) */
#define GHOST_DMM_FAST_SIZE      61440u
#define GHOST_DMM_SAFE_SIZE       4096u
#define GHOST_MULTI_DMA_MAX       3840u

/* Verified Ver. 2.01 cpapp-b.bin Read-Only PRC L1 descriptors (100% dir == 0!) */
#define GHOST_CP_PRC_ADAM_BASE   0x01211c80u
#define GHOST_CP_PRC_ADAM_OFF    0x10u
#define GHOST_CP_PRC_ADAM_LEN    0x200u
#define GHOST_CP_PRC_LC_BASE     0x0169d840u
#define GHOST_CP_PRC_LC_OFF      0x28u
#define GHOST_CP_PRC_LC_LEN      0xC0u

#define GHOST_PRC_LEVEL_BYTES    0x10u
#define GHOST_PRC_LEVELS         5u
#define GHOST_PRC_SLOT_BYTES     0x68u
#define GHOST_PRC_ADAM_RING_OFF  0x20u
#define GHOST_PRC_ADAM_WIDX_OFF  0x1c0u
#define GHOST_PRC_ADAM_COUNT_OFF 0x1c8u
#define GHOST_PRC_ADAM_SPAN      0x1d0u
#define GHOST_PRC_LC_SPAN        0x70u

#define GHOST_BANK_INVALID       0u
#define GHOST_BANK_LINUX_DRAM    1u
#define GHOST_BANK_CP_DRAM_5G    2u
#define GHOST_BANK_CP_DRAM_8G    3u

#define GHOST_RAM_LO             0x400000000ULL
#define GHOST_RAM_HI             0x500000000ULL

/* Verified Ver. 2.01 LiveView shooting screen IDs (LCD 3:2 + EVF 4:3; excludes Menu/Fn/Dialogs/Magnifier/Playback) */
#define GHOST_LCD_SID_MASK       0x00805A2Du
#define GHOST_EVF_SID_MASK       0x01002412u

#define GHOST_PEER_SCOPE_LEAF_VA 0x05A196D0UL
#define GHOST_PEER_SCOPE_MAGIC   0x504F4353u /* 'SCOP' */
#define GHOST_PEER_OG_LEAF_VA    0x05A43BC8UL
#define GHOST_PEER_OG_MAGIC_N    0x4E4D474Fu /* 'OGMN' */
#define GHOST_PEER_OG_MAGIC_P    0x504D474Fu /* 'OGMP' */
#define GHOST_PEER_FF60_LEAF_VA  0x05AA80B0UL
#define GHOST_PEER_FF60_MAGIC    0x50303646u /* 'F60P' */
#define GHOST_CP_OG_REG_BASE     0x00115780u /* 64B-aligned RO CP OG_MODE_REG_CP */
#define GHOST_CP_LINE_A_BASE     0x001f8f40u /* 64B-aligned RO CP LINE_A (single-mode OG fallback) */
#define GHOST_CP_LINE_A_OFF      0x0cu       /* 0x001f8f4c == 0 -> 3:2 Open Gate active! */
#define GHOST_TOAST_DUR_MS       1600u

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_offbmp_hook()`):
 *   +0x00: magic    = 'GHST' (0x54534847)
 *   +0x04: version  = 1
 *   +0x08: base     = appFw.so load base
 *   +0x10: data     = 4 KB RW anonymous volatile control block
 *   +0x18: e_avail  = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x30: e_worker = ghost_worker_main
 *   +0x34: e_hook   = ghost_render_offbitmap
 */
struct ghost_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 7 */
    u32 e_worker;       /* +0x30: ghost_worker_main */
    u32 e_hook;         /* +0x34: ghost_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct ghost_hdr) == 0x40u, "ghost_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct ghost_hdr, magic)    == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct ghost_hdr, version)  == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct ghost_hdr, base)     == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct ghost_hdr, data)     == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct ghost_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct ghost_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct ghost_hdr, e_hook)   == 0x34u, "hdr.e_hook");

struct ghost_adam_tok {
    u32 widx;
    u32 ring_count;
    u32 frame_seq;
    u32 frame_id;
    u64 y_phys;
};

struct ghost_prc_desc {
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

#define GHOST_SCRATCH_MMAP_BYTES (((sizeof(ghost_scratch_t)) + 4095ULL) & ~4095ULL)

/*
 * 4 KB anonymous RW volatile control region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics.
 */
struct ghost_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0..6 (ghost_mode_t) */
    u32 front_idx;          /* +0x28 (dw[10]): 0 or 1 */
    u32 ready_seq;          /* +0x2c (dw[11]): bumped on front swap; 0 when inactive */
    u32 drawn_seq;          /* +0x30 (dw[12]): last ready_seq blitted */
    u32 ref_locked;         /* +0x34 (dw[13]): 1 while Reference Frame is locked */
    u32 ref_seq;            /* +0x38 (dw[14]): monotonic ref grab counter */
    u32 frames_captured;    /* +0x3c (dw[15]) */
    u32 frames_blitted;     /* +0x40 (dw[16]) */
    u32 scope_yields;       /* +0x44 (dw[17]): yields to scope_osd full-field mode */
    u32 mmap_live;          /* +0x48 (dw[18]): live anonymous mmap count (0 when Off/Put-Back!) */
    u32 grab_deferred;      /* +0x4c (dw[19]): Menu-safe grab deferrals while Menu/Dialog open */

    /* 0x50+: Extended volatile state */
    u32 grab_req;           /* 1 = pending one-shot Reference Frame capture on LiveView */
    u32 ppm_exports;        /* count of /DCIM/105REF/REF_NNNN.PPM exports written */
    u32 dup_skips;
    u32 rec_pauses;
    u32 dmm_fast_used;
    u32 dmm_fallback_used;
    u32 dmm_fail;
    u32 dmm_yield_skips;
    u32 dma_errors;
    u32 worker_spawns;
    u32 worker_exits;
    u32 wakeup_calls;
    u32 src_kind;           /* 0=NONE, 1=PRC_ADAM, 2=PRC_LC */
    u32 ref_h;              /* 180 (16:9) or 213 (3:2 OG) */
    u32 last_sid;
    u32 last_sm;
    u32 active_y0_240;      /* 30 (16:9) or 0 (3:2 OG) */
    u32 active_h_240;       /* 180 (16:9) or 240 (3:2 OG) */
    u32 rendered_mode;      /* last mode rendered into fb[front_idx] */
    u32 rendered_ref_seq;   /* last ref_seq rendered into fb[front_idx] */
    u32 ui_reading_idx;     /* Dekker guard: 0=idle, 1=fb[0], 2=fb[1], 3=spot */
    u32 has_adam_tok;
    u32 spot_seqlock;       /* even = stable, odd = writer updating spot */
    u32 cp_og_mode;         /* CP-probed OG_MODE_REG_CP fallback (reuses 4B pad -> 0 ABI shift!) */

    u64 scratch_ptr;        /* volatile pointer to lazy ghost_scratch_t (0 when unmapped!) */
    u64 libsencore_base;
    u64 libobj_base;

    struct ghost_adam_tok last_adam_tok;
    ghost_edge_stats_t    edge_stats;
    ghost_spot_meter_t    spot;
    u64                   rec[2u * GHOST_NLABELS];
    /* Wave 41: NATV live corner pill & [UP]/[DOWN] Ghost opacity (20/35/50/65%) */
    u32                   ghost_alpha_pct;
    u32                   rendered_alpha_pct;
    u32                   natv_last_seq;
};

_Static_assert(__builtin_offsetof(struct ghost_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct ghost_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct ghost_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct ghost_data, ready_seq)    == 0x2cu, "dw[11] ready_seq");
_Static_assert(__builtin_offsetof(struct ghost_data, mmap_live)    == 0x48u, "dw[18] mmap_live");
_Static_assert(sizeof(struct ghost_data) <= 4096u, "ghost_data must fit in 4 KB control page");

typedef u64 ghost_u64_a __attribute__((aligned(1), may_alias));

static inline u16 gh_rd16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8u));
}

static inline u32 gh_rd32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

static inline u64 gh_rd64(const u8 *p) {
    return (u64)gh_rd32(p) | ((u64)gh_rd32(p + 4u) << 32u);
}

static inline void gh_burst_copy(u8 *dst, const u8 *src, u32 len) {
    u32 i = 0u;
#if defined(__ARM_NEON) && !defined(GHOST_FORCE_SCALAR)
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
        *(ghost_u64_a *)(dst + i) = *(const ghost_u64_a *)(src + i);
    }
    for (; i < len; i++) dst[i] = src[i];
}

/* Lock-free Ver. 2.01 LiveView screen classifier & ScreenManager z-order resolver */
static u32 gh_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((GHOST_LCD_SID_MASK | GHOST_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 gh_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                     const volatile u64 *ctrl3,
                                     const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !gh_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !gh_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !gh_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

static u32 gh_classify_phys_bank(u64 phys, u64 min_bytes, u32 *out_cp_addr) {
    if (out_cp_addr) *out_cp_addr = 0u;
    if (phys == 0ULL || (phys & 0x3fULL) != 0ULL || min_bytes == 0ULL) return GHOST_BANK_INVALID;
    u64 end = phys + min_bytes;
    if (end < phys) return GHOST_BANK_INVALID;
    if (phys >= GHOST_RAM_LO && end <= GHOST_RAM_HI) return GHOST_BANK_LINUX_DRAM;
    if (phys >= 0x500000000ULL && end <= 0x57e000000ULL) {
        if (out_cp_addr) *out_cp_addr = (u32)(0x80000000ULL + (phys - 0x500000000ULL));
        return GHOST_BANK_CP_DRAM_5G;
    }
    if (phys >= 0x800000000ULL && end <= 0x880000000ULL) {
        if (out_cp_addr) *out_cp_addr = (u32)(phys - 0x800000000ULL);
        return GHOST_BANK_CP_DRAM_8G;
    }
    return GHOST_BANK_INVALID;
}

static int gh_try_prc_level(const u8 *lvl_16b, u32 level, struct ghost_prc_desc *out) {
    u64 phys     = gh_rd64(lvl_16b + 0x00u);
    u16 canvas_w = gh_rd16(lvl_16b + 0x08u);
    u16 height   = gh_rd16(lvl_16b + 0x0au);
    u16 valid_w  = gh_rd16(lvl_16b + 0x0cu);
    u16 valid_h  = gh_rd16(lvl_16b + 0x0eu);

    if (valid_w < 320u || valid_w > canvas_w || canvas_w > 384u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 120u || valid_h > height || height > GHOST_SRC_MAX_H) return 0;

    u32 stride = (u32)canvas_w * 2u;
    if (stride > GHOST_SRC_MAX_STRIDE) return 0;
    u64 min_bytes = (u64)stride * (u64)valid_h;
    u32 cp_addr = 0u;
    u32 bank = gh_classify_phys_bank(phys, min_bytes, &cp_addr);
    if (bank == GHOST_BANK_INVALID) return 0;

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

static int gh_parse_prc_slot_l1(const u8 *slot_buf, u32 slot_bytes, struct ghost_prc_desc *out) {
    if (!slot_buf || !out || slot_bytes < GHOST_PRC_LEVELS * GHOST_PRC_LEVEL_BYTES) return 0;
    out->frame_seq = (slot_bytes >= 0x54u) ? gh_rd32(slot_buf + 0x50u) : 0u;
    out->frame_id  = (slot_bytes >= 0x5cu) ? gh_rd32(slot_buf + 0x58u) : 0u;
    if (gh_try_prc_level(slot_buf + 1u * GHOST_PRC_LEVEL_BYTES, 1u, out)) return 1;
    if (gh_try_prc_level(slot_buf + 0u * GHOST_PRC_LEVEL_BYTES, 0u, out)) return 1;
    return 0;
}

static int gh_parse_adam_ring_l1(const u8 *adam_raw, u32 raw_bytes,
                                 struct ghost_prc_desc *out_desc,
                                 struct ghost_adam_tok *out_tok) {
    if (!adam_raw || !out_desc || raw_bytes < GHOST_PRC_ADAM_SPAN) return 0;
    u32 widx = gh_rd32(adam_raw + GHOST_PRC_ADAM_WIDX_OFF);
    if (widx >= 4u) return 0;
    u32 latest = (widx + 3u) & 3u;
    const u8 *slot = adam_raw + GHOST_PRC_ADAM_RING_OFF + latest * GHOST_PRC_SLOT_BYTES;
    if (!gh_parse_prc_slot_l1(slot, GHOST_PRC_SLOT_BYTES, out_desc)) return 0;
    if (out_tok) {
        out_tok->widx       = widx;
        out_tok->ring_count = gh_rd32(adam_raw + GHOST_PRC_ADAM_COUNT_OFF);
        out_tok->frame_seq  = out_desc->frame_seq;
        out_tok->frame_id   = out_desc->frame_id;
        out_tok->y_phys     = out_desc->y_phys;
    }
    return 1;
}

static int gh_adam_tok_eq(const struct ghost_adam_tok *a, const volatile struct ghost_adam_tok *b) {
    return (a->widx == b->widx &&
            a->ring_count == b->ring_count &&
            a->frame_seq == b->frame_seq &&
            a->frame_id == b->frame_id &&
            a->y_phys == b->y_phys) ? 1 : 0;
}

/* Yield full-field modes against scope_osd full-field overlays (FC=4, IRE=5, ELZ=9, AstroRed=10) */
static u32 gh_is_scope_fullfield_mode(u32 scope_mode) {
    return (scope_mode == 4u || scope_mode == 5u || scope_mode == 9u || scope_mode == 10u) ? 1u : 0u;
}

/* Wave 40 (#339): Strict 0-NAND removable-SD-only probe via Ver. 2.01 libInfraFsys.so.
 * MBR SDHC/SDXC mounts at /dev/mmcaa (dev_idx 14), NOT superfloppy /dev/mmca (dev_idx 11). */
static __attribute__((used, noinline))
char ghost_probe_sd_drive(fsys_getdrv_t fn_gdl, fsys_getmnt_t fn_gmd) {
    if (!fn_gdl) return 0;
    u32 msk = fn_gmd ? fn_gmd() : 0x03FFFFFFu;
    if (msk == 0u) return 0;
    static const char k_devs[] =
        "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0"
        "/dev/mmcaa\0/dev/mmca\0/dev/mmcab\0/dev/mmcac\0/dev/mmcad\0"
        "/dev/mmcba\0/dev/mmcb\0/dev/mmcbb\0/dev/mmcbc\0/dev/mmcbd\0"
        "/dev/mmcca\0/dev/mmcc\0/dev/mssdadp0\0/dev/mssdadp1\0";
    for (const char *p = k_devs; *p; ) {
        int drv = fn_gdl(p);
        if (drv >= 'a' && drv <= 'z') drv -= ('a' - 'A');
        if (drv >= 'A' && drv <= 'Z' && ((msk >> (u32)(drv - 'A')) & 1u) != 0u) return (char)drv;
        while (*p++) {}
    }
    return 0;
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct ghost_hdr H = {
    GHOST_MAGIC, GHOST_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, GHOST_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct ghost_data *)H.data)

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

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* Verified Ver. 2.01 appFw.so .rela.plt GOT slots for unloaded-GOT safety */
#define APPFW_DLSYM_GOT       0x05BC1C10UL
#define APPFW_FSYS_GETDRV_GOT 0x05BC1338UL
#define APPFW_FSYS_MKDIR_GOT  0x05BC1848UL
#define APPFW_FSYS_OPEN_GOT   0x05BC1A00UL
#define APPFW_FSYS_WRITE_GOT  0x05BC1598UL
#define APPFW_FSYS_CLOSE_GOT  0x05BC2518UL

static int plt_ready(u64 plt_off, u64 got_off, const u32 *exp) {
    if (!prologue_ok(H.base, plt_off, exp, 4u)) return 0;
    return (*(const volatile u64 *)(H.base + got_off) >= 0x10000ULL) ? 1 : 0;
}

/* Strict 0-NAND removable-SD-only resolver via Ver. 2.01 libInfraFsys.so (#339):
 * Probes ONLY removable SDHC/SDXC devices (/dev/mmcaa..mssdadp1) + optional Fsys_GetMountDrives cross-check! */
static int resolve_sd_drive_letter(void) {
    fsys_getdrv_t fn_gd  = (fsys_getdrv_t)0;
    fsys_getmnt_t fn_gmd = (fsys_getmnt_t)0;
    if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        static const char s_gdl[] = "Fsys_GetDriveLetter";
        static const char s_gmd[] = "Fsys_GetMountDrives";
        dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
        fn_gd  = (fsys_getdrv_t)dl((void *)0, s_gdl);
        fn_gmd = (fsys_getmnt_t)dl((void *)0, s_gmd);
    }
    if (!fn_gd && plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV)) {
        fn_gd = APPFW_FN(fsys_getdrv_t, APPFW_FSYS_GETDRV);
    }
    char drv = ghost_probe_sd_drive(fn_gd, fn_gmd);
    if (drv == 0 && H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        u32 smsk = fn_gmd ? fn_gmd() : 0x03FFFFFFu;
        if (smsk == 0u) smsk = 0x03FFFFFFu;
        for (u32 s = 0u; s < 3u; ++s) {
            const volatile u8 *sl = (const volatile u8 *)(H.base + 0x07E5D0F8ULL + (u64)s * 0x70ULL);
            if (sl[0x04u] == '/' && sl[0x05u] == 'd' && sl[0x09u] == 'n' && sl[0x0au] == 'f') continue;
            u32 mtype = *(const volatile u32 *)(sl + 0x1cu);
            if (mtype != 3u && mtype != 9u) continue;
            int c = (int)sl[0x19u];
            if (c >= 'a' && c <= 'z') c -= ('a' - 'A');
            if (c >= 'A' && c <= 'Z' && ((smsk >> (u32)(c - 'A')) & 1u) != 0u) { drv = (char)c; break; }
        }
    }
    return (int)(u8)drv;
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
    return gh_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static u32 probe_peer_scope_info(u32 *out_dmm_yield) {
    if (out_dmm_yield) *out_dmm_yield = 0u;
    if (H.base < 0x10000ULL) return 0u;
    u64 fn_va = *(const volatile u64 *)(H.base + GHOST_PEER_SCOPE_LEAF_VA + 0xa8ULL);
    if (fn_va < 0x10000ULL) return 0u;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0u;
    u64 blk = fn_va & ~0xfffULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != GHOST_PEER_SCOPE_MAGIC) return 0u;
    if (h32[1] != 1u && h32[1] != 2u) return 0u;
    if (h64[1] != H.base) return 0u;
    u32 e_avail = h32[10];
    u64 dp = h64[2];
    if (blk + (u64)e_avail != fn_va || dp < 0x10000ULL || (dp & 0xfffULL) != 0ULL) return 0u;
    const volatile u32 *dw = (const volatile u32 *)dp;
    if (out_dmm_yield) {
        const volatile struct scope_dmm_yield_ctrl *yc =
            (const volatile struct scope_dmm_yield_ctrl *)(dp + SCOPE_DMM_YIELD_OFF);
        if (__atomic_load_n(&yc->magic, __ATOMIC_ACQUIRE) == SCOPE_DMM_YIELD_MAGIC &&
            __atomic_load_n(&yc->version, __ATOMIC_ACQUIRE) == SCOPE_DMM_YIELD_VERSION) {
            *out_dmm_yield = __atomic_load_n(&yc->yield_req, __ATOMIC_ACQUIRE);
        }
    }
    return __atomic_load_n(&dw[6], __ATOMIC_ACQUIRE);
}

/* Lock-free probe of active Open Gate / CinemaScope mode from AP peer open_gate_c2 (0x05A43BC8)
 * or ff60p_c2 (0x05AA80B0, mode 3 == 2.40:1 Scope 120p). Returns 0..7 (0 = 16:9 stock). */
static u32 probe_peer_og_mode(void) {
    if (H.base < 0x10000ULL) return 0u;
    u64 fn_va = *(const volatile u64 *)(H.base + GHOST_PEER_OG_LEAF_VA + 0xa8ULL);
    if (fn_va >= 0x10000ULL && !(fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) {
        u64 blk = fn_va & ~0xfffULL;
        const volatile u32 *h32 = (const volatile u32 *)blk;
        const volatile u64 *h64 = (const volatile u64 *)blk;
        if ((h32[0] == GHOST_PEER_OG_MAGIC_N || h32[0] == GHOST_PEER_OG_MAGIC_P) &&
            h32[1] == 1u && h64[1] == H.base && blk + (u64)h32[6] == fn_va) {
            u64 dp = h64[2];
            if (dp >= 0x10000ULL && (dp & 0xfffULL) == 0ULL) {
                u32 og = __atomic_load_n(&((const volatile u32 *)dp)[3], __ATOMIC_ACQUIRE);
                if (og >= 1u && og <= 6u) return og;
            }
        }
    }
    u64 f60_va = *(const volatile u64 *)(H.base + GHOST_PEER_FF60_LEAF_VA + 0xa8ULL);
    if (f60_va >= 0x10000ULL && !(f60_va >= H.base && f60_va < H.base + 0x08000000ULL)) {
        u64 blk = f60_va & ~0xfffULL;
        const volatile u32 *h32 = (const volatile u32 *)blk;
        const volatile u64 *h64 = (const volatile u64 *)blk;
        if (h32[0] == GHOST_PEER_FF60_MAGIC && h32[1] == 1u &&
            h64[1] == H.base && blk + (u64)h32[6] == f60_va) {
            u64 dp = h64[2];
            if (dp >= 0x10000ULL && (dp & 0xfffULL) == 0ULL) {
                u32 fm = __atomic_load_n(&((const volatile u32 *)dp)[3], __ATOMIC_ACQUIRE);
                if (fm == 3u) return 7u; /* Wave 22 2.40:1 CinemaScope 120p */
            }
        }
    }
    return 0u;
}

static void request_appfw_redraw(void) {
    volatile struct ghost_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
}

static ghost_scratch_t *alloc_scratch_anon(volatile struct ghost_data *d) {
    long p = sc6(222 /* SYS_mmap */, 0, (long)GHOST_SCRATCH_MMAP_BYTES,
                 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANON */, -1, 0);
    if ((p & 0xfffL) != 0L || (u64)p >= 0xfffffffffffff000ULL || (u64)p < 0x10000ULL) {
        return 0;
    }
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (ghost_scratch_t *)(u64)p;
}

static void free_scratch_anon(volatile struct ghost_data *d, ghost_scratch_t *sc) {
    if (sc) {
        (void)sc2(215 /* SYS_munmap */, (long)(u64)sc, (long)GHOST_SCRATCH_MMAP_BYTES);
        u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
        while (cur > 0u) {
            if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                break;
            }
        }
    }
}

static void ghost_emit_toast(const char *msg, u32 accent) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_GHOST, UX_PRIO_ACTION, accent, GHOST_TOAST_DUR_MS,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}
static volatile struct natv_bus *ghost_natv_bus(void) {
    return (H.base >= 0x10000ULL) ? natv_discover_bus(H.base) : (volatile struct natv_bus *)0;
}

/* Optional clean reference .PPM snapshot to A:/DCIM/105REF/REF_NNNN.PPM via Sony libInfraFsys.so
 * (eSOL PrFILE2 — real SD card on ILCE-7CM2 Ver. 2.01!), with POSIX VFS fallback (0 M4ROOT touches!). */
static int ghost_export_ref_ppm(const ghost_scratch_t *sc, u32 ref_h, u32 seq) {
    char hdr[32];
    u32 hlen = ghost_format_ppm_header(GHOST_SRC_W, ref_h, hdr);
    u8 row_rgb[GHOST_SRC_W * 3u];
    u32 n = seq % 10000u;

    /* Primary Ver. 2.01 SD path: libInfraFsys.so PrFILE2 (strict 0-NAND /dev/mmcaa..mssdadp1 only!) */
    if (H.base >= 0x10000ULL &&
        plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV) &&
        plt_ready(APPFW_FSYS_MKDIR,  APPFW_FSYS_MKDIR_GOT,  G_FSYS_MKDIR)  &&
        plt_ready(APPFW_FSYS_OPEN,   APPFW_FSYS_OPEN_GOT,   G_FSYS_OPEN)   &&
        plt_ready(APPFW_FSYS_WRITE,  APPFW_FSYS_WRITE_GOT,  G_FSYS_WRITE)  &&
        plt_ready(APPFW_FSYS_CLOSE,  APPFW_FSYS_CLOSE_GOT,  G_FSYS_CLOSE)) {
        int drv = resolve_sd_drive_letter();
        if (drv == 0) return 0; /* No removable SD mounted -> fail closed (0 NAND!) */

        char fpath[48];
        u32 fp = 0u;
        fpath[fp++] = (char)drv; fpath[fp++] = ':'; fpath[fp++] = '/';
        fpath[fp++] = 'D'; fpath[fp++] = 'C'; fpath[fp++] = 'I'; fpath[fp++] = 'M';
        fpath[fp] = '\0';
        (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(fpath);

        static const char fsub[] = "/105REF";
        for (u32 i = 0u; fsub[i]; i++) fpath[fp++] = fsub[i];
        fpath[fp] = '\0';
        (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(fpath);

        static const char fpfx[] = "/REF_";
        for (u32 i = 0u; fpfx[i]; i++) fpath[fp++] = fpfx[i];
        fpath[fp++] = (char)('0' + ((n / 1000u) % 10u));
        fpath[fp++] = (char)('0' + ((n / 100u)  % 10u));
        fpath[fp++] = (char)('0' + ((n / 10u)   % 10u));
        fpath[fp++] = (char)('0' + (n % 10u));
        fpath[fp++] = '.'; fpath[fp++] = 'P'; fpath[fp++] = 'P'; fpath[fp++] = 'M';
        fpath[fp] = '\0';

        void *hdl = 0;
        if (APPFW_FN(fsys_open_t, APPFW_FSYS_OPEN)(fpath, &hdl, 0x0Eu /* W|CREAT|TRUNC */) == 0 && hdl != 0) {
            fsys_write_t fn_wr = APPFW_FN(fsys_write_t, APPFW_FSYS_WRITE);
            int ok = (fn_wr(hdl, hdr, (int)hlen) == (int)hlen);
            for (u32 y = 0u; ok && y < ref_h; y++) {
                const u8 *sr = sc->ref_r + y * GHOST_SRC_W;
                const u8 *sg = sc->ref_g + y * GHOST_SRC_W;
                const u8 *sb = sc->ref_b + y * GHOST_SRC_W;
                for (u32 x = 0u; x < GHOST_SRC_W; x++) {
                    row_rgb[x * 3u + 0u] = sr[x];
                    row_rgb[x * 3u + 1u] = sg[x];
                    row_rgb[x * 3u + 2u] = sb[x];
                }
                if (fn_wr(hdl, row_rgb, (int)sizeof(row_rgb)) != (int)sizeof(row_rgb)) ok = 0;
            }
            (void)APPFW_FN(fsys_close_t, APPFW_FSYS_CLOSE)(hdl);
            return ok;
        }
        return 0;
    }

    /* Fallback POSIX VFS path (AArch64 O_DIRECTORY == 0x4000!) */
    static const char roots[4][16] = {
        "/mnt/sd/DCIM",
        "/mnt/sd1/DCIM",
        "/mnt/sd2/DCIM",
        "/DCIM",
    };
    const char *dcim = 0;
    for (u32 i = 0u; i < 4u; i++) {
        long dfd = sc3(56 /* SYS_openat */, -100, (long)roots[i], 0x4000 /* AArch64 O_RDONLY|O_DIRECTORY */);
        if (dfd >= 0) {
            (void)sc1(57, dfd);
            dcim = roots[i];
            break;
        }
    }
    if (!dcim) return 0;

    char path[96];
    u32 p = 0u;
    for (u32 i = 0u; dcim[i] && p < 48u; i++) path[p++] = dcim[i];
    static const char sub[] = "/105REF";
    for (u32 i = 0u; sub[i]; i++) path[p++] = sub[i];
    path[p] = '\0';
    (void)sc3(34 /* SYS_mkdirat */, -100, (long)path, 0755);

    static const char pfx[] = "/REF_";
    for (u32 i = 0u; pfx[i]; i++) path[p++] = pfx[i];
    path[p++] = (char)('0' + ((n / 1000u) % 10u));
    path[p++] = (char)('0' + ((n / 100u)  % 10u));
    path[p++] = (char)('0' + ((n / 10u)   % 10u));
    path[p++] = (char)('0' + (n % 10u));
    path[p++] = '.'; path[p++] = 'P'; path[p++] = 'P'; path[p++] = 'M';
    path[p] = '\0';

    long fd = sc4(56 /* SYS_openat */, -100, (long)path, 1 | 0x40 | 0x200 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
    if (fd < 0) return 0;

    int ok = (sc3(64 /* SYS_write */, fd, (long)hdr, (long)hlen) == (long)hlen);
    for (u32 y = 0u; ok && y < ref_h; y++) {
        const u8 *sr = sc->ref_r + y * GHOST_SRC_W;
        const u8 *sg = sc->ref_g + y * GHOST_SRC_W;
        const u8 *sb = sc->ref_b + y * GHOST_SRC_W;
        for (u32 x = 0u; x < GHOST_SRC_W; x++) {
            row_rgb[x * 3u + 0u] = sr[x];
            row_rgb[x * 3u + 1u] = sg[x];
            row_rgb[x * 3u + 2u] = sb[x];
        }
        if (sc3(64, fd, (long)row_rgb, (long)sizeof(row_rgb)) != (long)sizeof(row_rgb)) {
            ok = 0;
        }
    }
    (void)sc1(57, fd);
    return ok;
}

struct ghost_worker_io {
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
    volatile struct ghost_data *d = DATA();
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

static int ghost_dmm_acquire(struct ghost_worker_io *io) {
    volatile struct ghost_data *d = DATA();
    u32 try_sizes[2] = { GHOST_DMM_FAST_SIZE, GHOST_DMM_SAFE_SIZE };
    io->dmm_size     = 0u;
    io->dmm_handle   = 0u;
    io->dmm_phys     = 0ULL;
    io->dmm_map_base = 0ULL;
    io->dmm_map_len  = 0ULL;
    io->dmm_buf      = 0;
    io->yield_held   = 0;
    if (!io->alloc || !io->dfree || io->devmem_fd < 0) return 0;

    io->yield_held = scope_dmm_yield_acquire(H.base);

    for (u32 k = 0u; k < 2u; k++) {
        u32 req_sz = try_sizes[k];
        u32 handle = 0u;
        u64 phys = io->alloc(req_sz, &handle);
        if (!phys || (phys & 0x3fULL) != 0ULL || phys < GHOST_RAM_LO || phys + req_sz > GHOST_RAM_HI) {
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
        if (req_sz >= GHOST_DMM_FAST_SIZE) d->dmm_fast_used++;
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

static void ghost_dmm_release(struct ghost_worker_io *io) {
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
static int ghost_cp_read_ro(struct ghost_worker_io *io, u32 cp_addr, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : GHOST_DMM_SAFE_SIZE;
    if (!dst || len == 0u || len > cap || (cp_addr & 0x3fu) != 0u || (len & 0x3fu) != 0u) return 0;
    if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
    if (io->xfer(0u, (u64)cp_addr, io->dmm_phys, len) != 0u) return 0;
    gh_burst_copy(dst, io->dmm_buf, len);
    return 1;
}

__attribute__((noinline))
static int ghost_prc_read_chunk_ro(struct ghost_worker_io *io, const struct ghost_prc_desc *pd,
                                   u64 rel_off, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : GHOST_DMM_SAFE_SIZE;
    if (!pd || !dst || len == 0u || len > cap) return 0;
    u64 phys = pd->y_phys + rel_off;
    if (phys < pd->y_phys) return 0;

    if (pd->bank == GHOST_BANK_CP_DRAM_8G || pd->bank == GHOST_BANK_CP_DRAM_5G) {
        u64 cp_lim = (pd->bank == GHOST_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64   = (u64)pd->cp_addr + rel_off;
        u64 a_lo   = cp64 & ~63ULL;
        u64 a_hi   = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n      = (u32)(a_hi - a_lo);
        u32 lead   = (u32)(cp64 - a_lo);
        if (a_hi > cp_lim || n == 0u || n > cap) return 0;
        if (!io->xfer || !io->dmm_buf || !io->dmm_phys) return 0;
        /* HARD INVARIANT: direction == 0 ALWAYS! */
        if (io->xfer(0u, a_lo, io->dmm_phys, n) != 0u) return 0;
        gh_burst_copy(dst, io->dmm_buf + lead, len);
        return 1;
    }

    if (pd->bank == GHOST_BANK_LINUX_DRAM) {
        if (phys < GHOST_RAM_LO || phys + (u64)len > GHOST_RAM_HI || io->devmem_fd < 0) return 0;
        u64 p_lo   = phys & ~0xFFFULL;
        u64 lead   = phys - p_lo;
        u64 maplen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        long m = sc6(222, 0, (long)maplen, 1 /* PROT_READ */, 1 /* MAP_SHARED */, io->devmem_fd, (long)p_lo);
        if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL) return 0;
        gh_burst_copy(dst, (const u8 *)(u64)m + lead, len);
        (void)sc2(215, m, (long)maplen);
        return 1;
    }
    return 0;
}

void *ghost_worker_main(void *arg);

__attribute__((noinline))
static int spawn_ghost_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_cr = (pt_create_t)dl(0, s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)dl(0, s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)dl(0, s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)dl(0, s_adest);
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
    volatile struct ghost_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < GHOST_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + GHOST_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + GHOST_LABELS[i].va_b);
        if ((cur_a != GHOST_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != GHOST_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[GHOST_NLABELS];
    for (u32 i = 0u; i < GHOST_NLABELS; i++) {
        int id = mk((void *)table, GHOST_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < GHOST_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + GHOST_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + GHOST_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct ghost_data g_ghost_host_data;
#define DATA() ((volatile struct ghost_data *)&g_ghost_host_data)

struct ghost_worker_io {
    u32 dmm_size;
    int dmm_held;
};

extern u32  ghost_host_sysmode(void);
extern u32  ghost_host_rec_status(void);
extern u32  ghost_host_active_sid(void);
extern u32  ghost_host_peer_scope(u32 *out_dmm_yield);
extern u32  ghost_host_og_mode(void);
extern void ghost_host_sleep_ms(u32 ms);
extern void ghost_host_request_redraw(void);
extern ghost_scratch_t *ghost_host_scratch_alloc(void);
extern void ghost_host_scratch_free(ghost_scratch_t *sc);
extern int  ghost_host_dmm_acquire(u32 req_size);
extern void ghost_host_dmm_release(void);
extern int  ghost_host_cp_read_ro(u32 cp_addr, u8 *dst, u32 len);
extern int  ghost_host_devmem_read_ro(u64 phys, u8 *dst, u32 len);
extern int  ghost_host_spawn_worker(void);
extern u32  ghost_host_label_make(void);
extern void ghost_host_emit_toast(const char *msg, u32 accent);
extern int  ghost_host_export_ppm(const ghost_scratch_t *sc, u32 ref_h, u32 seq);

static u32  read_sysmode(void)       { return ghost_host_sysmode(); }
static u32  read_rec_status(void)    { return ghost_host_rec_status(); }
static u32  read_active_sid(void)    { return ghost_host_active_sid(); }
static u32  probe_peer_scope_info(u32 *y) { return ghost_host_peer_scope(y); }
static u32  probe_peer_og_mode(void) { return ghost_host_og_mode(); }
static void sleep_ms(u32 ms)         { ghost_host_sleep_ms(ms); }
static void request_appfw_redraw(void) { ghost_host_request_redraw(); DATA()->wakeup_calls++; }
static int  spawn_ghost_worker(void) { return ghost_host_spawn_worker(); }
static u32  label_make(void)         { return ghost_host_label_make(); }
static int  ghost_export_ref_ppm(const ghost_scratch_t *sc, u32 ref_h, u32 seq) {
    return ghost_host_export_ppm(sc, ref_h, seq);
}
static ghost_scratch_t *alloc_scratch_anon(volatile struct ghost_data *d) {
    ghost_scratch_t *sc = ghost_host_scratch_alloc();
    if (sc) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return sc;
}
static void free_scratch_anon(volatile struct ghost_data *d, ghost_scratch_t *sc) {
    if (sc) {
        ghost_host_scratch_free(sc);
        if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    }
}
static void ghost_emit_toast(const char *msg, u32 accent) {
    (void)ux_post_toast(0ULL, UX_SRC_GHOST, UX_PRIO_ACTION, accent, GHOST_TOAST_DUR_MS,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    ghost_host_emit_toast(msg, accent);
}
static volatile struct natv_bus *ghost_natv_bus(void) {
    return natv_discover_bus(0ULL);
}
static int ghost_dmm_acquire(struct ghost_worker_io *io) {
    volatile struct ghost_data *d = DATA();
    u32 try_sizes[2] = { GHOST_DMM_FAST_SIZE, GHOST_DMM_SAFE_SIZE };
    io->dmm_held = 0; io->dmm_size = 0u;
    for (u32 k = 0u; k < 2u; k++) {
        if (ghost_host_dmm_acquire(try_sizes[k]) == 0) {
            io->dmm_held = 1;
            io->dmm_size = try_sizes[k];
            if (try_sizes[k] >= GHOST_DMM_FAST_SIZE) d->dmm_fast_used++;
            else d->dmm_fallback_used++;
            return 1;
        }
    }
    d->dmm_fail++;
    d->err = 4u;
    return 0;
}
static void ghost_dmm_release(struct ghost_worker_io *io) {
    if (io->dmm_held) {
        ghost_host_dmm_release();
        io->dmm_held = 0;
    }
    io->dmm_size = 0u;
}
static int ghost_cp_read_ro(struct ghost_worker_io *io, u32 cp_addr, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : GHOST_DMM_SAFE_SIZE;
    if (!io->dmm_held || !dst || len == 0u || len > cap || (cp_addr & 0x3fu) || (len & 0x3fu)) return 0;
    return (ghost_host_cp_read_ro(cp_addr, dst, len) == 0) ? 1 : 0;
}
static int ghost_prc_read_chunk_ro(struct ghost_worker_io *io, const struct ghost_prc_desc *pd,
                                   u64 rel_off, u8 *dst, u32 len) {
    u32 cap = io->dmm_size ? io->dmm_size : GHOST_DMM_SAFE_SIZE;
    if (!io->dmm_held || !pd || !dst || len == 0u || len > cap) return 0;
    if (pd->bank == GHOST_BANK_CP_DRAM_8G || pd->bank == GHOST_BANK_CP_DRAM_5G) {
        u64 cp64 = (u64)pd->cp_addr + rel_off;
        return (ghost_host_cp_read_ro((u32)cp64, dst, len) == 0) ? 1 : 0;
    }
    if (pd->bank == GHOST_BANK_LINUX_DRAM) {
        return (ghost_host_devmem_read_ro(pd->y_phys + rel_off, dst, len) == 0) ? 1 : 0;
    }
    return 0;
}
#endif

static void ensure_labels(void) {
    volatile struct ghost_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void ensure_worker_started(volatile struct ghost_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = GHOST_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, GHOST_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_ghost_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, GHOST_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

static u32 is_rec_transition(void) {
    u32 rst = read_rec_status();
    return (rst == 1u || rst == 3u || rst == 4u) ? 1u : 0u;
}

/* Wave 41: NATV live corner pill ("SPOT 58 IRE * Z6" / "GHOST 35%") & [U/D] opacity strip */
static u32 gh_append_str(char *dst, u32 pos, u32 cap, const char *s) {
    while (s && *s && pos + 1u < cap) dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}
static u32 gh_append_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12]; u32 n = 0u;
    if (v == 0u) { if (pos + 1u < cap) dst[pos++] = '0'; dst[pos] = '\0'; return pos; }
    while (v > 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    dst[pos] = '\0';
    return pos;
}
static u32 ghost_effective_alpha(volatile struct ghost_data *d, u32 mode) {
    u32 ap = __atomic_load_n(&d->ghost_alpha_pct, __ATOMIC_ACQUIRE);
    if (ap == 20u || ap == 35u || ap == 50u || ap == 65u) return ap;
    return (mode == (u32)GHOST_MODE_ONION_50) ? 50u : 35u;
}
static u32 ghost_nudge_alpha(u32 cur, int up) {
    static const u8 steps[4] = { 20u, 35u, 50u, 65u };
    u32 idx = 1u;
    for (u32 i = 0u; i < 4u; i++) { if (steps[i] == cur) { idx = i; break; } }
    if (up) { if (idx < 3u) idx++; } else { if (idx > 0u) idx--; }
    return (u32)steps[idx];
}
static void ghost_clear_natv(void) {
    volatile struct natv_bus *nb = ghost_natv_bus();
    if (nb) {
        (void)natv_clear_card(nb, NATV_SRC_GHOST);
        (void)natv_clear_pill(nb, NATV_SRC_GHOST);
    }
}
__attribute__((noinline))
static void ghost_publish_natv_spot_pill(u32 ire, u32 clip) {
    volatile struct natv_bus *nb = ghost_natv_bus();
    if (!nb) return;
    u32 zone = (ire + 5u) / 10u;
    if (zone > 10u) zone = 10u;
    char pbuf[NATV_PILL_TEXT_CAP];
    u32 p = 0u;
    p = gh_append_str(pbuf, p, sizeof(pbuf), "SPOT ");
    p = gh_append_u32(pbuf, p, sizeof(pbuf), ire);
    p = gh_append_str(pbuf, p, sizeof(pbuf), " IRE * Z");
    (void)gh_append_u32(pbuf, p, sizeof(pbuf), zone);
    (void)natv_publish_pill(nb, NATV_SRC_GHOST, clip ? NATV_ACCENT_WARN : NATV_ACCENT_CYAN,
                            NATV_PF_SHOW_REC, 0u, 0u, pbuf);
}
__attribute__((noinline))
static void ghost_publish_natv_overlay(volatile struct ghost_data *d, u32 mode, int publish_strip) {
    volatile struct natv_bus *nb = ghost_natv_bus();
    if (!nb) return;
    if (mode == (u32)GHOST_MODE_OFF || mode >= (u32)GHOST_MODE_COUNT) {
        ghost_clear_natv();
        return;
    }
    if (mode == (u32)GHOST_MODE_SPOT_IRE_STOP) {
        (void)natv_clear_card(nb, NATV_SRC_GHOST);
        if (d->spot.valid) {
            ghost_publish_natv_spot_pill(d->spot.ire, d->spot.clip);
        } else {
            (void)natv_publish_pill(nb, NATV_SRC_GHOST, NATV_ACCENT_CYAN,
                                    NATV_PF_SHOW_REC, 0u, 0u, "SPOT IRE * LIVE");
        }
        return;
    }
    if (mode == (u32)GHOST_MODE_SPLIT_WIPE_50) {
        (void)natv_clear_card(nb, NATV_SRC_GHOST);
        (void)natv_publish_pill(nb, NATV_SRC_GHOST, NATV_ACCENT_GOLD,
                                NATV_PF_SHOW_REC, 0u, 0u, "GHOST SPLIT 50/50");
        return;
    }
    if (mode == (u32)GHOST_MODE_EDGE_DIFF) {
        (void)natv_clear_card(nb, NATV_SRC_GHOST);
        (void)natv_publish_pill(nb, NATV_SRC_GHOST, NATV_ACCENT_TEAL,
                                NATV_PF_SHOW_REC, 0u, 0u, "GHOST EDGE DIFF");
        return;
    }
    u32 ap = ghost_effective_alpha(d, mode);
    char pbuf[NATV_PILL_TEXT_CAP];
    u32 p = 0u;
    p = gh_append_str(pbuf, p, sizeof(pbuf), "GHOST ");
    p = gh_append_u32(pbuf, p, sizeof(pbuf), ap);
    (void)gh_append_str(pbuf, p, sizeof(pbuf), "%");
    (void)natv_publish_pill(nb, NATV_SRC_GHOST, NATV_ACCENT_CYAN,
                            NATV_PF_SHOW_REC, ap, 65u, pbuf);
    if (publish_strip) {
        struct natv_card c;
        natv_zero_card(&c);
        c.src_id   = NATV_SRC_GHOST;
        c.kind     = NATV_KIND_STRIP_BOTTOM;
        c.accent   = NATV_ACCENT_CYAN;
        c.flags    = NATV_F_CAPTURE_UD | NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC;
        c.ttl_ms   = 0u;
        c.meter_l  = ap;
        c.prog_cur = ap;
        c.prog_max = 65u;
        u32 tp = 0u;
        tp = gh_append_str(c.title, tp, sizeof(c.title), "GHOST OVERLAY * ");
        tp = gh_append_u32(c.title, tp, sizeof(c.title), ap);
        (void)gh_append_str(c.title, tp, sizeof(c.title), "%");
        natv_copy_str(c.line1, sizeof(c.line1), "OPACITY STEPS: 20 / 35 / 50 / 65%");
        natv_copy_str(c.hints, sizeof(c.hints), "[U/D] OPACITY  [MENU] HIDE");
        (void)natv_publish_card(nb, &c);
    }
}

static void clear_front_ready(volatile struct ghost_data *d, u32 wake_ui) {
    u32 prev = __atomic_exchange_n(&d->ready_seq, 0u, __ATOMIC_ACQ_REL);
    if (prev != 0u && wake_ui) {
        request_appfw_redraw();
    }
}

/* Capture one LiveView PRC L1 UYVY frame via ephemeral 100% RO DMA (dir == 0).
 * Returns 1 if fresh frame was captured into sc->live_uyvy, 2 if duplicate skipped, 0 on error. */
static int ghost_capture_live_uyvy(
    struct ghost_worker_io *io, volatile struct ghost_data *d,
    ghost_scratch_t *sc, u32 mode, u32 force_fresh,
    u32 *out_src_h, u32 *out_stride)
{
    if (!ghost_dmm_acquire(io)) return 0;

    struct ghost_prc_desc pd;
    struct ghost_adam_tok tok;
    u32 have_tok = 0u, src_kind = 0u, dup_frame = 0u;

    u8 adam_raw[GHOST_CP_PRC_ADAM_LEN];
    if (ghost_cp_read_ro(io, GHOST_CP_PRC_ADAM_BASE, adam_raw, GHOST_CP_PRC_ADAM_LEN) &&
        gh_parse_adam_ring_l1(adam_raw + GHOST_CP_PRC_ADAM_OFF, GHOST_PRC_ADAM_SPAN, &pd, &tok)) {
        src_kind = 1u;
        have_tok = 1u;
        u32 has_hw_seq = (tok.ring_count != 0u || tok.frame_seq != 0u || tok.frame_id != 0u) ? 1u : 0u;
        if (!force_fresh && has_hw_seq && d->has_adam_tok &&
            gh_adam_tok_eq(&tok, &d->last_adam_tok) &&
            __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u) {
            dup_frame = 1u;
        }
    } else {
        u8 lc_raw[GHOST_CP_PRC_LC_LEN];
        if (ghost_cp_read_ro(io, GHOST_CP_PRC_LC_BASE, lc_raw, GHOST_CP_PRC_LC_LEN) &&
            gh_parse_prc_slot_l1(lc_raw + GHOST_CP_PRC_LC_OFF, GHOST_PRC_LC_SPAN, &pd)) {
            src_kind = 2u;
        }
    }

    if (src_kind == 0u) {
        ghost_dmm_release(io);
        d->src_kind = 0u;
        return 0;
    }

    if (dup_frame) {
        ghost_dmm_release(io);
        d->dup_skips++;
        return 2;
    }

    u32 src_h  = pd.valid_h;
    u32 stride = pd.row_stride;
    if (stride == 0u || src_h < 120u || src_h > GHOST_SRC_MAX_H ||
        (u32)(src_h * stride) > GHOST_UYVY_BUF_BYTES) {
        ghost_dmm_release(io);
        return 0;
    }

    u32 dma_cap = (io->dmm_size >= GHOST_DMM_FAST_SIZE) ? (io->dmm_size & ~63u) : GHOST_MULTI_DMA_MAX;
    u32 rows_per_dma = dma_cap / stride;
    if (rows_per_dma == 0u) rows_per_dma = 1u;
    if (src_h > rows_per_dma && src_h <= rows_per_dma * 2u) {
        u32 half = (src_h + 1u) >> 1u;
        if (half * stride <= dma_cap) rows_per_dma = half;
    }

    int cap_ok = 1;
    for (u32 r = 0u; r < src_h; r += rows_per_dma) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != mode ||
            is_rec_transition()) {
            cap_ok = 0;
            break;
        }
        u32 take = src_h - r;
        if (take > rows_per_dma) take = rows_per_dma;
        u32 span = take * stride;
        if (!ghost_prc_read_chunk_ro(io, &pd, (u64)r * (u64)stride, sc->live_uyvy + r * stride, span)) {
            d->dma_errors++;
            cap_ok = 0;
            break;
        }
    }

    /* Also sample RO CP OG_MODE_REG_CP (0x00115780) + single-mode CP LINE_A (0x001f8f4c) fallback
     * while DMM is already held (handles both og_menu_c2_v1 AND single-mode cold-boot Open Gate -> full 0..480!) */
    {
        u8 og_raw[64];
        if (ghost_cp_read_ro(io, GHOST_CP_OG_REG_BASE, og_raw, 64u)) {
            u32 ogw = gh_rd32(og_raw);
            if ((ogw & 0xFFFF0000u) == 0x4F470000u) {
                u32 oi = ogw & 0xFFFFu;
                d->cp_og_mode = (oi <= 6u) ? oi : 0u;
            } else if (ogw == 0u) {
                u8 la_raw[64];
                if (ghost_cp_read_ro(io, GHOST_CP_LINE_A_BASE, la_raw, 64u) &&
                    gh_rd32(la_raw + GHOST_CP_LINE_A_OFF) == 0u) {
                    d->cp_og_mode = 1u;
                } else {
                    d->cp_og_mode = 0u;
                }
            } else {
                d->cp_og_mode = 0u;
            }
        }
    }

    /* Release DMM unit 0x192 IMMEDIATELY before NEON processing or PPM export! */
    ghost_dmm_release(io);

    if (!cap_ok) return 0;

    d->src_kind = src_kind;
    if (have_tok) {
        d->last_adam_tok.widx       = tok.widx;
        d->last_adam_tok.ring_count = tok.ring_count;
        d->last_adam_tok.frame_seq  = tok.frame_seq;
        d->last_adam_tok.frame_id   = tok.frame_id;
        d->last_adam_tok.y_phys     = tok.y_phys;
        d->has_adam_tok             = 1u;
    }
    *out_src_h  = src_h;
    *out_stride = stride;
    return 1;
}

/* Single worker iteration: Menu-safe grab, Onion Skin, Split Wipe, Edge Diff, or Spot IRE + Stop.
 * Returns 1 to keep running, 0 when mode == OFF or shutdown == 1. */
__attribute__((noinline))
static int ghost_worker_step(struct ghost_worker_io *io, ghost_scratch_t *sc) {
    volatile struct ghost_data *d = DATA();
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        mode == (u32)GHOST_MODE_OFF || mode >= (u32)GHOST_MODE_COUNT) {
        return 0;
    }

    u32 sm  = read_sysmode();
    u32 sid = read_active_sid();
    d->last_sm  = sm;
    d->last_sid = sid;

    /* Strict Menu-Safe Guard via ScreenManager 0x075B1BB0: defer grab & pause in Menus/Playback/Dialogs! */
    if ((sm != 2u && sm != 3u) || !gh_is_liveview_sid(sid)) {
        if (__atomic_load_n(&d->grab_req, __ATOMIC_ACQUIRE) != 0u ||
            (mode >= (u32)GHOST_MODE_GRAB_REF && mode <= (u32)GHOST_MODE_EDGE_DIFF && !d->ref_locked)) {
            d->grab_deferred++;
        }
        d->has_adam_tok = 0u;
        clear_front_ready(d, 1u);
        sleep_ms(60u);
        return 1;
    }

    if (is_rec_transition()) {
        d->rec_pauses++;
        sleep_ms(60u);
        return 1;
    }

    /* Cooperative yield against scope_osd full-field modes {4,5,9,10} & DMYL handshake! */
    u32 dmm_yield = 0u;
    u32 scope_mode = probe_peer_scope_info(&dmm_yield);
    if (mode != (u32)GHOST_MODE_SPOT_IRE_STOP && gh_is_scope_fullfield_mode(scope_mode)) {
        d->scope_yields++;
        d->has_adam_tok = 0u;
        clear_front_ready(d, 1u);
        sleep_ms(80u);
        return 1;
    }
    if (dmm_yield != 0u) {
        d->dmm_yield_skips++;
        sleep_ms(4u);
        return 1;
    }

    /* Determine whether a fresh LiveView Reference Frame capture is required */
    u32 want_grab = __atomic_load_n(&d->grab_req, __ATOMIC_ACQUIRE);
    if (mode >= (u32)GHOST_MODE_GRAB_REF && mode <= (u32)GHOST_MODE_EDGE_DIFF && !d->ref_locked) {
        want_grab = 1u;
    }

    u32 src_h = 0u, stride = 0u;
    if (want_grab) {
        int cap = ghost_capture_live_uyvy(io, d, sc, mode, 1u, &src_h, &stride);
        if (cap != 1) {
            sleep_ms(50u);
            return 1;
        }
        ghost_uyvy_decode_planar(sc->live_uyvy, src_h, stride,
                                 sc->ref_r, sc->ref_g, sc->ref_b, sc->ref_y);
        d->ref_h      = src_h;
        d->ref_seq    = d->ref_seq + 1u;
        d->ref_locked = 1u;
        __atomic_store_n(&d->grab_req, 0u, __ATOMIC_RELEASE);
        d->frames_captured++;

        /* Optional clean .PPM export to /DCIM/105REF/REF_NNNN.PPM (0 M4ROOT touches!) */
        if (ghost_export_ref_ppm(sc, src_h, d->ref_seq)) {
            d->ppm_exports++;
        }
        ghost_emit_toast("REF FRAME LOCKED", UX_ACCENT_TEAL);
    }

    /* Mode 6: Real-Time Center 16x16 Spot IRE + S-Log3 Stop Meter */
    if (mode == (u32)GHOST_MODE_SPOT_IRE_STOP) {
        int cap = ghost_capture_live_uyvy(io, d, sc, mode, 0u, &src_h, &stride);
        if (cap == 2) {
            sleep_ms(6u);
            return 1;
        }
        if (cap != 1) {
            sleep_ms(50u);
            return 1;
        }
        ghost_spot_meter_t local_spot;
        local_spot.seq = d->spot.seq;
        ghost_measure_spot_16x16(sc->live_uyvy, src_h, stride, &local_spot);

        /* Seqlock publish into d->spot */
        u32 sq = __atomic_load_n(&d->spot_seqlock, __ATOMIC_RELAXED);
        __atomic_store_n(&d->spot_seqlock, sq + 1u, __ATOMIC_RELEASE);
        {
            const u8 *sp = (const u8 *)&local_spot;
            volatile u8 *dp = (volatile u8 *)&d->spot;
            for (u32 i = 0u; i < (u32)sizeof(ghost_spot_meter_t); i++) dp[i] = sp[i];
        }
        __atomic_store_n(&d->spot_seqlock, sq + 2u, __ATOMIC_RELEASE);

        d->rendered_mode = mode;
        d->frames_captured++;
        ghost_publish_natv_spot_pill(local_spot.ire, local_spot.clip);
        u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
        if (next_seq == 0u) next_seq = 1u;
        __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
        if (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) && !is_rec_transition()) {
            request_appfw_redraw();
        }
        sleep_ms(16u);
        return 1;
    }

    /* Modes 1..4 (Grab Ref confirm / Onion 30% / Onion 50% / Split Wipe 50/50):
     * Static locked Ref overlay -> ZERO ongoing DMM traffic once rendered! */
    if (mode >= (u32)GHOST_MODE_GRAB_REF && mode <= (u32)GHOST_MODE_SPLIT_WIPE_50) {
        if (!d->ref_locked || d->ref_h == 0u) {
            sleep_ms(40u);
            return 1;
        }
        u32 og_eff = probe_peer_og_mode();
        if (og_eff == 0u) og_eff = d->cp_og_mode;
        u32 out_y0 = 0u, out_h = GHOST_HALF_OUT_H;
        ghost_resolve_active_band(sm, og_eff, sid, d->ref_h, &out_y0, &out_h);

        u32 want_alpha = (mode == (u32)GHOST_MODE_SPLIT_WIPE_50) ? 100u : ghost_effective_alpha(d, mode);
        if (d->rendered_mode == mode && d->rendered_ref_seq == d->ref_seq &&
            d->rendered_alpha_pct == want_alpha &&
            d->active_y0_240 == out_y0 && d->active_h_240 == out_h &&
            __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) != 0u) {
            sleep_ms(25u);
            return 1;
        }

        u32 cur_front = __atomic_load_n(&d->front_idx, __ATOMIC_ACQUIRE);
        u32 back = 1u - (cur_front & 1u);
        if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) {
            sleep_ms(2u);
            if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) return 1;
        }

        if (mode == (u32)GHOST_MODE_SPLIT_WIPE_50) {
            ghost_render_split_wipe_240(sc->ref_r, sc->ref_g, sc->ref_b, d->ref_h,
                                        sc->fb[back], out_y0, out_h);
        } else {
            ghost_render_onion_240(sc->ref_r, sc->ref_g, sc->ref_b, d->ref_h, want_alpha,
                                   sc->fb[back], out_y0, out_h);
        }

        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != mode) {
            return 1;
        }

        d->active_y0_240    = out_y0;
        d->active_h_240     = out_h;
        d->rendered_mode      = mode;
        d->rendered_ref_seq   = d->ref_seq;
        d->rendered_alpha_pct = want_alpha;
        __atomic_store_n(&d->front_idx, back, __ATOMIC_RELEASE);
        u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
        if (next_seq == 0u) next_seq = 1u;
        __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
        request_appfw_redraw();
        sleep_ms(20u);
        return 1;
    }

    /* Mode 5: Real-Time ARM64 NEON Edge-Diff Alignment (`uabd` heatmap) */
    if (mode == (u32)GHOST_MODE_EDGE_DIFF) {
        if (!d->ref_locked || d->ref_h == 0u) {
            sleep_ms(40u);
            return 1;
        }
        int cap = ghost_capture_live_uyvy(io, d, sc, mode, 0u, &src_h, &stride);
        if (cap == 2) {
            sleep_ms(6u);
            return 1;
        }
        if (cap != 1) {
            sleep_ms(50u);
            return 1;
        }

        ghost_extract_luma_only(sc->live_uyvy, src_h, stride, sc->live_y);

        u32 cur_front = __atomic_load_n(&d->front_idx, __ATOMIC_ACQUIRE);
        u32 back = 1u - (cur_front & 1u);
        if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) {
            sleep_ms(2u);
            if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_ACQUIRE) == back + 1u) return 1;
        }

        u32 cmp_h  = (src_h < d->ref_h) ? src_h : d->ref_h;
        u32 og_eff = probe_peer_og_mode();
        if (og_eff == 0u) og_eff = d->cp_og_mode;
        u32 out_y0 = 0u, out_h = GHOST_HALF_OUT_H;
        ghost_resolve_active_band(sm, og_eff, sid, cmp_h, &out_y0, &out_h);

        ghost_edge_stats_t est;
        ghost_render_edge_diff_240(sc->live_y, sc->ref_y, cmp_h, sc->fb[back], out_y0, out_h, &est);
        d->edge_stats.total_sad     = est.total_sad;
        d->edge_stats.mean_diff_x10 = est.mean_diff_x10;
        d->edge_stats.divergent_px  = est.divergent_px;
        d->edge_stats.total_px      = est.total_px;

        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != mode) {
            return 1;
        }

        d->active_y0_240    = out_y0;
        d->active_h_240     = out_h;
        d->rendered_mode    = mode;
        d->rendered_ref_seq = d->ref_seq;
        __atomic_store_n(&d->front_idx, back, __ATOMIC_RELEASE);
        u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
        if (next_seq == 0u) next_seq = 1u;
        __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
        d->frames_captured++;
        if (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) && !is_rec_transition()) {
            request_appfw_redraw();
        }
        sleep_ms(8u);
        return 1;
    }

    sleep_ms(40u);
    return 1;
}

/* Lazy worker pthread: maps < 1.15 MB anonymous scratch on start, unmaps cleanly on Off / L38 Put-Back! */
__attribute__((used, noinline))
void *ghost_worker_main(void *arg) {
    (void)arg;
    volatile struct ghost_data *d = DATA();
    __atomic_store_n(&d->worker_state, GHOST_WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc3(119 /* SYS_sched_setscheduler */, 0, 0 /* SCHED_OTHER */, (long)&sp);
    }
#endif

    ghost_scratch_t *sc = alloc_scratch_anon(d);
    if (!sc) {
        d->err = 8u;
        d->worker_exits++;
        __atomic_store_n(&d->worker_state, GHOST_WORKER_STOPPED, __ATOMIC_RELEASE);
        return (void *)0;
    }

    d->has_adam_tok     = 0u;
    d->rendered_mode    = 0u;
    d->rendered_ref_seq = 0u;
    __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    alloc_t al = 0;
    free_t  fr = 0;
    xfer_t  xf = 0;
    if (resolve_sencore_ro_hal(&al, &fr, &xf)) {
        long fd = sc3(56, -100, (long)s_mem, 0 | 0x101000); /* O_RDONLY | O_SYNC */
        if (fd >= 0) {
            struct ghost_worker_io io;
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
            io.yield_held   = 0;

            while (ghost_worker_step(&io, sc)) {
                /* runs until mode == OFF or shutdown == 1 */
            }
            ghost_dmm_release(&io);
            (void)sc1(57, fd);
        } else {
            d->err = 5u;
        }
    } else {
        d->err = 3u;
    }
#else
    struct ghost_worker_io io;
    io.dmm_size = 0u;
    io.dmm_held = 0;
    while (ghost_worker_step(&io, sc)) {
        /* runs until mode == OFF or shutdown == 1 */
    }
    ghost_dmm_release(&io);
#endif

    /* Dekker-safe teardown: revoke ready_seq & scratch_ptr BEFORE waiting for UI blit drain & munmap! */
    __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
    d->ref_locked = 0u;
    d->spot.valid = 0u;
    for (u32 wait = 0u; wait < 50u; wait++) {
        if (__atomic_load_n(&d->ui_reading_idx, __ATOMIC_SEQ_CST) == 0u) break;
        sleep_ms(1u);
    }

    free_scratch_anon(d, sc);
    d->has_adam_tok       = 0u;
    d->rendered_mode      = 0u;
    d->rendered_ref_seq   = 0u;
    d->rendered_alpha_pct = 0u;
    ghost_clear_natv();

    request_appfw_redraw();
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, GHOST_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

/*
 * 0-Cave Standardized Peer OffBitmap Render Hook (`hdr.e_hook @ +0x34`),
 * dispatched lock-free by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(LEAF_VA, 'GHST', 1)`):
 *   - 0 px pure-stock rule when mode == OFF (returns 0 immediately!).
 *   - Yields cleanly when scope_osd full-field mode (FC/IRE/ELZ/AstroRed) is active!
 *   - Composites strictly UNDER Sony HUD & Frame Guides (`dst_hud OVER src_overlay`)!
 */
__attribute__((used, noinline))
u32 ghost_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct ghost_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        ghost_clear_natv();
        return 0u;
    }
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == (u32)GHOST_MODE_OFF || mode >= (u32)GHOST_MODE_COUNT) return 0u;

    /* Wave 41: Live [UP]/[DOWN] Ghost opacity nudge (20% / 35% / 50% / 65%) */
    if (mode >= (u32)GHOST_MODE_GRAB_REF && mode <= (u32)GHOST_MODE_ONION_50) {
        volatile struct natv_bus *nb = ghost_natv_bus();
        if (nb) {
            u32 seq = d->natv_last_seq;
            u32 act = natv_poll_action(nb, NATV_SRC_GHOST, &seq);
            d->natv_last_seq = seq;
            if (act == NATV_KEY_UP || act == NATV_KEY_DOWN) {
                u32 cur_ap = ghost_effective_alpha(d, mode);
                u32 new_ap = ghost_nudge_alpha(cur_ap, (act == NATV_KEY_UP) ? 1 : 0);
                __atomic_store_n(&d->ghost_alpha_pct, new_ap, __ATOMIC_RELEASE);
                ghost_publish_natv_overlay(d, mode, 1);
            } else if (act == NATV_KEY_MENU) {
                (void)natv_clear_card(nb, NATV_SRC_GHOST);
                ghost_publish_natv_overlay(d, mode, 0);
            }
        }
    }

    if (mode != (u32)GHOST_MODE_SPOT_IRE_STOP) {
        u32 scope_mode = probe_peer_scope_info(0);
        if (gh_is_scope_fullfield_mode(scope_mode)) return 0u;
    }

    u32 rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (rseq == 0u) return 0u;

    if (mode == (u32)GHOST_MODE_SPOT_IRE_STOP) {
        if (!d->spot.valid) return 0u;
        if (!dst_virt) return 1u;

        /* Seqlock snapshot of live Spot IRE + Stop reading */
        ghost_spot_meter_t snap;
        u32 ok = 0u;
        for (u32 tries = 0u; tries < 4u; tries++) {
            u32 s1 = __atomic_load_n(&d->spot_seqlock, __ATOMIC_ACQUIRE);
            if ((s1 & 1u) != 0u) continue;
            const volatile u8 *sp = (const volatile u8 *)&d->spot;
            u8 *dp = (u8 *)&snap;
            for (u32 i = 0u; i < (u32)sizeof(ghost_spot_meter_t); i++) dp[i] = sp[i];
            u32 s2 = __atomic_load_n(&d->spot_seqlock, __ATOMIC_ACQUIRE);
            if (s1 == s2) { ok = 1u; break; }
        }
        if (!ok || !snap.valid) return 0u;
        ghost_draw_spot_hud_offbmp(dst_virt, bmp_w, bmp_h, rowpx, fmt, &snap);
        d->drawn_seq = rseq;
        d->frames_blitted++;
        return 1u;
    }

    u64 sp_addr = __atomic_load_n(&d->scratch_ptr, __ATOMIC_ACQUIRE);
    if (sp_addr == 0ULL) return 0u;
    if (!dst_virt) return 1u;

    /* Dekker reader lock */
    u32 fidx = __atomic_load_n(&d->front_idx, __ATOMIC_ACQUIRE) & 1u;
    __atomic_store_n(&d->ui_reading_idx, fidx + 1u, __ATOMIC_SEQ_CST);
    sp_addr = __atomic_load_n(&d->scratch_ptr, __ATOMIC_SEQ_CST);
    rseq    = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (sp_addr == 0ULL || rseq == 0u || __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_store_n(&d->ui_reading_idx, 0u, __ATOMIC_RELEASE);
        return 0u;
    }

    const ghost_scratch_t *sc = (const ghost_scratch_t *)sp_addr;
    u32 ay0 = d->active_y0_240;
    u32 ah  = d->active_h_240;
    if (ah == 0u || ay0 + ah > GHOST_HALF_OUT_H) {
        ay0 = GHOST_ACTIVE_Y0_240;
        ah  = GHOST_ACTIVE_H_240;
    }

    ghost_blit_240_to_offbmp_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, sc->fb[fidx], ay0, ah);

    d->drawn_seq = rseq;
    d->frames_blitted++;
    __atomic_store_n(&d->ui_reading_idx, 0u, __ATOMIC_RELEASE);
    return 1u;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (ghost_avail pinned @ +0x40 for leaf+0xa8 discovery!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ghost_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

__attribute__((used, noinline))
u32 ghost_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((used, noinline))
u32 ghost_get(void) {
    volatile struct ghost_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= GHOST_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < GHOST_NROWS) ? m : 0u;
}

__attribute__((used, noinline))
void ghost_set(u32 raw_val) {
    volatile struct ghost_data *d = DATA();
    ensure_labels();
    if (raw_val < GHOST_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 ghost_commit(u32 alias) {
    static const char toast_msgs[GHOST_NROWS][28] = {
        "GHOST * OFF",
        "GHOST * GRAB REF ON EXIT",
        "GHOST * ONION SKIN 30%",
        "GHOST * ONION SKIN 50%",
        "GHOST * SPLIT WIPE 50/50",
        "GHOST * EDGE DIFF MATCH",
        "SPOT * IRE + S-LOG3 STOP",
    };
    static const u8 toast_acc[GHOST_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_GOLD,
        UX_ACCENT_CYAN,
        UX_ACCENT_CYAN,
        UX_ACCENT_GOLD,
        UX_ACCENT_TEAL,
        UX_ACCENT_CYAN,
    };

    volatile struct ghost_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < GHOST_NROWS; i++) {
        if (GHOST_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= GHOST_NROWS && st >= 1u && st <= GHOST_NROWS) {
        idx = st - 1u;
    }
    if (idx >= GHOST_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);

    if (idx == (u32)GHOST_MODE_OFF) {
        __atomic_store_n(&d->grab_req, 0u, __ATOMIC_RELEASE);
        d->spot.valid = 0u;
        clear_front_ready(d, 1u);
        ghost_clear_natv();
    } else {
        if (idx == (u32)GHOST_MODE_GRAB_REF) {
            __atomic_store_n(&d->grab_req, 1u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->ghost_alpha_pct, 35u, __ATOMIC_RELEASE);
        } else if (idx == (u32)GHOST_MODE_ONION_30) {
            __atomic_store_n(&d->ghost_alpha_pct, 35u, __ATOMIC_RELEASE);
        } else if (idx == (u32)GHOST_MODE_ONION_50) {
            __atomic_store_n(&d->ghost_alpha_pct, 50u, __ATOMIC_RELEASE);
        }
        d->has_adam_tok = 0u;
        ghost_publish_natv_overlay(d, idx, 1);
        ensure_worker_started(d);
    }

    ghost_emit_toast(toast_msgs[idx], (u32)toast_acc[idx]);
    request_appfw_redraw();
    return 1u;
}
