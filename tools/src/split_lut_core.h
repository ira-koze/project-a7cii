/*
 * split_lut_core.h — Shared Volatile-RAM ABI, Geometry & Pure-Integer Helpers for
 *                    Wave 49E Live Split-Screen 50/50 LUT / Film Look Compare (`split_lut_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Strictly Volatile RAM-only:
 *   - 0 NAND, 0 NVRAM, 0 /tmp/, 0 B AP/CP RX cave, 0 float/libm
 *   - Exclusive Donor Leaf : 0x05A44108 (didx=0x0133, grp=306, sid=0x05DC, en9=0 -> 1)
 *   - Native Menu Slot     : MENU > Shooting (Tab 2) > G06 [1] (Container cid=306 @ 0x05A6BE08)
 *   - Dead 4-Row Pool      : 0x05A033B8 (owner 0x025A @ 0x059ECE98 stays en9=0; aliases 2474..2477, RB 593->306)
 *   - NATV / UXMB Source ID: 63u (defined locally; 0 edits to natv_card_bus.h / ux_toast_bus.h)
 *   - Safe Zone Invariant  : y in [42..431] on 480p LCD (0 px overlap on Sony bottom bar y >= 432!)
 */
#ifndef SPLIT_LUT_CORE_H
#define SPLIT_LUT_CORE_H

#include <stdint.h>
#include "mlut_ram_abi.h"

#define SPLIT_MAGIC              0x544C5053u /* 'SPLT' */
#define SPLIT_VERSION            1u
#define SPLIT_NROWS              4u

/* Exclusive NATV & UXMB peer bus source ID (non-overlapping; never modifies shared bus headers) */
#define SPLIT_NATV_SRC_ID        63u
#define SPLIT_UX_SRC_ID          63u

/* Radio Modes (aliases 2474..2477) */
#define SPLIT_MODE_OFF           0u /* 0 B scratch (mmap_live == 0), 0 DMA, ops unhooked */
#define SPLIT_MODE_VERT_50       1u /* Left: Original | Right: Active LUT (50% vertical divider) */
#define SPLIT_MODE_HORIZ_50      2u /* Top: Original / Bottom: Active LUT (50% horizontal divider) */
#define SPLIT_MODE_WIPE_SWEEP    3u /* Vertical wipe cycling 25% -> 50% -> 75% */
#define SPLIT_MODE_COUNT         4u

/* Wipe Sweep stops & Read-Only Live Touch-Drag Wipe Bar Constants */
#define SPLIT_WIPE_STEP_25       0u
#define SPLIT_WIPE_STEP_50       1u
#define SPLIT_WIPE_STEP_75       2u
#define SPLIT_WIPE_STEP_COUNT    3u
#define SPLIT_WIPE_AUTO_MS       3000u /* Auto-step sweep every 3.0 s in LiveView */

#define SPLIT_TOUCH_Y_MIN        80    /* Middle LCD band top (avoids top status/touch icons) */
#define SPLIT_TOUCH_Y_MAX        380   /* Middle LCD band bottom (avoids bottom exposure bar y>=432) */
#define SPLIT_TOUCH_PCT_MIN      10u   /* Smooth live drag range: 10%..90% */
#define SPLIT_TOUCH_PCT_MAX      90u
#define SPLIT_TOUCH_DRAG_PX      10    /* Must drag >= 10 px so single-tap Touch AF is NEVER hijacked! */
#define SPLIT_TOAST_MS           2500u /* Crisp 2.5 s UXMB toast on mode switch */

/* Surface & Safe-Zone Constants */
#define SPLIT_SURF_W             320u
#define SPLIT_SURF_H             240u
#define SPLIT_OUT_W              640u
#define SPLIT_OUT_H              480u
#define SPLIT_SAFE_Y_MIN         42u   /* 0 px above y=42 on 480p LCD (top Sony status bar) */
#define SPLIT_SAFE_Y_MAX         431u  /* 0 px on y >= 432 on 480p LCD (bottom Sony exposure bar!) */

/* Sony 20^3 IPSX 3D-MLUT Constants */
#define SPLIT_CUBE_DIM           20u
#define SPLIT_CUBE_ENTRIES       8000u  /* 20 * 20 * 20 */
#define SPLIT_CUBE_BYTES         32000u /* 8000 * 4 B (R, G, B, 0) */
#define SPLIT_IPSX_SRAM_BYTES    48000u /* 0xBB80 B (3 x 8 x 1000 u16 Q13) */

/* Peer Discovery Constants */
#define SPLIT_MLUT_LEAF_VA       0x059ECA18ULL
#define SPLIT_MLUT_HDR_MAGIC     0x52544C4Du /* 'MLTR' */
#define SPLIT_MLUT_POOL_MAGIC    0x50544C4Du /* 'MLTP' */
#define SPLIT_MLUT_EXT_MAGIC     0x58544C4Du /* 'MLTX' */
#define SPLIT_MLUT_POOL_PTR_OFF  0x0048u
#define SPLIT_MLUT_EXT_OFF       0x0680u

#define SPLIT_PEER_SCOPE_LEAF_VA 0x05A196D0ULL
#define SPLIT_PEER_SCOPE_MAGIC   0x504F4353u /* 'SCOP' */
#define SPLIT_PEER_OG_LEAF_VA    0x05A43BC8ULL
#define SPLIT_PEER_OG_NTSC       0x4E474F4Du /* 'MOGN' */
#define SPLIT_PEER_OG_PAL        0x50474F4Du /* 'MOGP' */
#define SPLIT_PEER_FF60_LEAF_VA  0x05AA80B0ULL
#define SPLIT_PEER_FF60_MAGIC    0x50303646u /* 'F60P' */

/* PRC L1 Read-Only DMA Constants (100% dir == 0!) */
#define SPLIT_DMM_FAST_SIZE      61440u
#define SPLIT_DMM_SAFE_SIZE       4096u
#define SPLIT_MULTI_DMA_MAX       3840u
#define SPLIT_UYVY_MAX_ROWS        224u
#define SPLIT_UYVY_MAX_STRIDE      768u
#define SPLIT_UYVY_BUF_BYTES     (SPLIT_UYVY_MAX_ROWS * SPLIT_UYVY_MAX_STRIDE) /* 172,032 B */

#define SPLIT_CP_PRC_ADAM_BASE   0x01211c80u
#define SPLIT_CP_PRC_ADAM_OFF    0x10u
#define SPLIT_CP_PRC_ADAM_LEN    0x200u
#define SPLIT_CP_PRC_LC_BASE     0x0169d840u
#define SPLIT_CP_PRC_LC_OFF      0x28u
#define SPLIT_CP_PRC_LC_LEN      0xC0u
#define SPLIT_CP_OG_REG_BASE     0x00115780u
#define SPLIT_CP_LINE_A_BASE     0x001f8f40u
#define SPLIT_CP_LINE_A_OFF      0x0cu

#define SPLIT_PRC_LEVEL_BYTES    0x10u
#define SPLIT_PRC_LEVELS         5u
#define SPLIT_PRC_SLOT_BYTES     0x68u
#define SPLIT_PRC_ADAM_RING_OFF  0x20u
#define SPLIT_PRC_ADAM_WIDX_OFF  0x1c0u
#define SPLIT_PRC_ADAM_COUNT_OFF 0x1c8u
#define SPLIT_PRC_ADAM_SPAN      0x1d0u
#define SPLIT_PRC_LC_SPAN        0x70u

#define SPLIT_BANK_INVALID       0u
#define SPLIT_BANK_LINUX_DRAM    1u
#define SPLIT_BANK_CP_DRAM_5G    2u
#define SPLIT_BANK_CP_DRAM_8G    3u

#define SPLIT_RAM_LO             0x400000000ULL
#define SPLIT_RAM_HI             0x500000000ULL

/* Verified Ver. 2.01 LiveView screen IDs (LCD + EVF; strictly excludes Menu / Fn / Playback / Dialogs) */
#define SPLIT_LCD_SID_MASK       0x00805A2Du
#define SPLIT_EVF_SID_MASK       0x01002412u

#define SPLIT_LIBOBJ_BMP_MAGIC   0x00ABCDEFu

#define SPLIT_WORKER_STOPPED     0u
#define SPLIT_WORKER_STARTING    1u
#define SPLIT_WORKER_RUNNING     2u

/* Active LUT source classification */
#define SPLIT_LUT_SRC_FALLBACK_2383 0u /* Built-in Kodak 2383 compare cube (non-Log fallback) */
#define SPLIT_LUT_SRC_FALLBACK_S709 1u /* Built-in S-Log3 -> S-709 compare cube (Log fallback) */
#define SPLIT_LUT_SRC_MLTR_BUILTIN  2u /* Live 20^3 IPSX from mlut_ram_c2_v1 built-in */
#define SPLIT_LUT_SRC_MLTR_RAM      3u /* Live 20^3 IPSX from mlut_ram_c2_v1 USB/SD RAM slot */
#define SPLIT_LUT_SRC_MLTR_EXT      4u /* Live 20^3 IPSX from mlut_ram_c2_v1 MLTX ext_peer */
#define SPLIT_LUT_SRC_HW_DISP_ON    5u /* Sony HW Display LUT ON: Left=PRC Original, Right=HW LUT passthrough */

/* 64-byte Level 37 PIC block header at offset 0x00 (split_avail pinned @ +0x40!) */
struct split_lut_hdr {
    u32 magic;       /* +0x00: SPLIT_MAGIC ('SPLT') */
    u32 version;     /* +0x04: 1 */
    u64 base;        /* +0x08: appFw.so load base (written by L37 loader) */
    u64 data;        /* +0x10: 4 KB anonymous RW control page (written by L37 loader) */
    u32 e_avail;     /* +0x18: 0x40 (pinned .text.1avail) */
    u32 e_get;       /* +0x1c */
    u32 e_set;       /* +0x20 */
    u32 e_commit;    /* +0x24 */
    u32 e_cond;      /* +0x28 */
    u32 e_putback;   /* +0x2c: clean L38 teardown (drain worker, unmap scratch, unhook ops) */
    u32 e_worker;    /* +0x30: split_worker_main */
    u32 e_hook;      /* +0x34: split_lut_render_offbitmap (standardized xpan_stills peer ABI) */
    u32 e_is_dirty;  /* +0x38: split_hook_is_dirty (dynamic libObj ops[+0x20] chain) */
    u32 e_preswap;   /* +0x3c: split_hook_preswap  (dynamic libObj ops[+0xC8] chain) */
};

_Static_assert(sizeof(struct split_lut_hdr) == 0x40u, "split_lut_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct split_lut_hdr, e_avail)   == 0x18u, "e_avail");
_Static_assert(__builtin_offsetof(struct split_lut_hdr, e_putback) == 0x2cu, "e_putback");
_Static_assert(__builtin_offsetof(struct split_lut_hdr, e_worker)  == 0x30u, "e_worker");
_Static_assert(__builtin_offsetof(struct split_lut_hdr, e_hook)    == 0x34u, "e_hook");
_Static_assert(__builtin_offsetof(struct split_lut_hdr, e_is_dirty)== 0x38u, "e_is_dirty");
_Static_assert(__builtin_offsetof(struct split_lut_hdr, e_preswap) == 0x3cu, "e_preswap");

struct split_adam_tok {
    u32 widx;
    u32 ring_count;
    u32 frame_seq;
    u32 frame_id;
    u64 y_phys;
};

/* Lock-free read-only touch-drag wipe bar tracker (0 exclusive grab -> Touch AF preserved!) */
struct split_touch_drag {
    u32 tracking;   /* 1 while finger touched down inside middle band y=80..380 */
    u32 dragging;   /* 1 once directional drag >= 10 px confirmed */
    u32 ignored;    /* 1 while finger touched down outside middle band */
    i32 start_x;
    i32 start_y;
    i32 last_x;
    i32 last_y;
};

struct split_prc_desc {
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
 * Lazy anonymous mmap scratch (~520 KB): allocated ONLY when mode != Off and
 * cleanly munmapped on mode == Off or Level 38 Put-Back -> mmap_live == 0!
 */
struct split_lut_scratch {
    u8  uyvy_buf[SPLIT_UYVY_BUF_BYTES];              /* 172,032 B */
    u8  cube_rgb[SPLIT_CUBE_BYTES];                  /*  32,000 B: flat 20x20x20 RGBA8 lookup cube */
    u8  knot_idx[256u];                              /*     256 B: 0..18 per 8-bit input code */
    u16 knot_frac[256u];                             /*     512 B: 0..256 Q8 fraction per input code */
    u8  row_rgb[SPLIT_SURF_W * 3u + 48u];            /*   1,008 B: NEON unpacked row RGB scratch */
    u32 fb[2][SPLIT_SURF_W * SPLIT_SURF_H];          /* 614,400 B: double-buffered 320x240 8-bit ABGR8888 (0xFFBBGGRR / 0) */
    u32 fb_mode[2];
    u32 fb_wipe_pct[2];
    u32 fb_lut_src[2];
    u32 fb_hw_disp_on[2];
    u32 fb_y0[2];
    u32 fb_y1[2];
    u32 cube_ready;
    u32 cube_is_slog3;
    u32 cube_src_kind;
    u32 cube_sig;                                    /* fast signature of active IPSX LUT */
    u64 cube_src_ptr;
};

#define SPLIT_SCRATCH_MMAP_BYTES (((sizeof(struct split_lut_scratch)) + 4095ULL) & ~4095ULL)

/*
 * 4 KB anonymous RW volatile control page (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics!
 */
struct split_lut_data {
    /* +0x00..+0x17: Standard L36/37/38 summary words (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* +0x18..+0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]) */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0=Off, 1=Vert50, 2=Horiz50, 3=WipeSweep */
    u32 wipe_step;          /* +0x28 (dw[10]): 0=25%, 1=50%, 2=75% */
    u32 mmap_live;          /* +0x2c (dw[11]): 1 while lazy mmap scratch is live, 0 when Off / L38! */
    u32 ready_seq;          /* +0x30 (dw[12]): bumped on publish; 0 when inactive */
    u32 drawn_seq;          /* +0x34 (dw[13]): last ready_seq blitted */
    u32 frames_captured;    /* +0x38 (dw[14]) */
    u32 frames_blitted;     /* +0x3c (dw[15]) */
    u32 lut_src_kind;       /* +0x40 (dw[16]): SPLIT_LUT_SRC_* */
    u32 hw_disp_lut_on;     /* +0x44 (dw[17]): 1 if Sony HW Display LUT ON */
    u32 ops_hooked;         /* +0x48 (dw[18]): 1 while dynamically chained into libObj ops */
    u32 clear_ticks;        /* +0x4c (dw[19]): countdown for 2-FB clean OffBitmap wipe */

    /* +0x50+: Extended volatile state */
    u32 front_idx;
    u32 ui_reading_idx;     /* Dekker lock: 0=idle, 1=fb[0], 2=fb[1] */
    u32 was_drawn;
    u32 last_drawn_mode;
    u32 last_drawn_wipe;
    u32 dup_skips;
    u32 scope_yields;
    u32 rec_pauses;
    u32 dmm_fast_used;
    u32 dmm_fallback_used;
    u32 dmm_yield_skips;
    u32 dma_errors;
    u32 dmm_fail;
    u32 worker_spawns;
    u32 worker_exits;
    u32 wakeup_calls;
    u32 partial_upgrades;
    u32 is_dirty_calls;
    u32 preswap_calls;
    u32 mltr_missing_toasted;
    u32 src_kind;
    u32 prc_w;
    u32 prc_h;
    u32 last_sid;
    u32 last_sm;
    u32 cp_og_mode;
    u32 has_adam_tok;
    u32 lc_dup_streak;
    u32 offbmp_wh_seen;
    u32 offbmp_fmt_seen;
    u32 custom_wipe_pct;    /* 0 = mode default/sweep; 10..90 = live touch-drag divider position */
    u32 touch_drag_events;  /* telemetry: total live touch-drag divider updates */
    struct split_touch_drag touch;

    u64 scratch_ptr;        /* volatile pointer to lazy struct split_lut_scratch (0 when unmapped!) */
    u64 last_wipe_ms;
    u64 libsencore_base;
    u64 libobj_base;
    u64 ops_ptr;            /* *(u64*)(libobj_base + 0x2EC900) */
    u64 prev_is_dirty;      /* saved ops[+0x20] before dynamic chain */
    u64 prev_preswap;       /* saved ops[+0xC8] before dynamic chain */

    struct split_adam_tok last_adam_tok;
    char lut_short_tag[8];  /* e.g. "LUT", "2383", "S709", "RAM", "EXT", "HW" */
    u64 rec[2u * 8u];       /* up to 8 mktext records (container + leaf + 4 rows = 6) */
};

_Static_assert(__builtin_offsetof(struct split_lut_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct split_lut_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct split_lut_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct split_lut_data, mmap_live)    == 0x2cu, "dw[11] mmap_live");
_Static_assert(__builtin_offsetof(struct split_lut_data, ready_seq)    == 0x30u, "dw[12] ready_seq");
_Static_assert(__builtin_offsetof(struct split_lut_data, ops_hooked)   == 0x48u, "dw[18] ops_hooked");
_Static_assert(sizeof(struct split_lut_data) <= 4096u, "split_lut_data must fit in 4 KB control page");

/* =========================================================================
 * Pure Inline Helpers (Safe Zone, Wipe Stops, ScreenManager, PRC Parsers)
 * ========================================================================= */

static inline u16 split_rd16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8u));
}

static inline u32 split_rd32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

static inline u64 split_rd64(const u8 *p) {
    return (u64)split_rd32(p) | ((u64)split_rd32(p + 4u) << 32u);
}

static inline u32 split_wipe_pct_for_step(u32 step) {
    if (step == SPLIT_WIPE_STEP_25) return 25u;
    if (step == SPLIT_WIPE_STEP_75) return 75u;
    return 50u;
}

static inline u32 split_next_wipe_step(u32 step) {
    return (step + 1u) % SPLIT_WIPE_STEP_COUNT;
}

static inline u32 split_effective_wipe_pct(u32 mode, u32 wipe_step, u32 custom_wipe_pct) {
    if (custom_wipe_pct >= SPLIT_TOUCH_PCT_MIN && custom_wipe_pct <= SPLIT_TOUCH_PCT_MAX) {
        return custom_wipe_pct;
    }
    if (mode == SPLIT_MODE_WIPE_SWEEP) return split_wipe_pct_for_step(wipe_step);
    return 50u;
}

/* Bit-exact match to Ver. 2.01 appFw.so:0x01797438 vari-angle flip-screen transform */
static inline void split_transform_panel_xy(i32 raw_w2, i32 raw_w3,
                                            u32 orient, u32 flip,
                                            i32 *out_x, i32 *out_y) {
    u32 f = flip & 1u;
    if (orient == 1u) {
        if (f == 0u) { *out_x = 479 - raw_w3; *out_y = raw_w2; }
        else         { *out_x = raw_w3;       *out_y = 639 - raw_w2; }
    } else if (orient == 2u) {
        if (f != 0u) { *out_x = 479 - raw_w3; *out_y = raw_w2; }
        else         { *out_x = raw_w3;       *out_y = 639 - raw_w2; }
    } else {
        *out_x = raw_w2;
        *out_y = raw_w3;
    }
}

static inline void split_touch_drag_reset(struct split_touch_drag *td) {
    if (!td) return;
    td->tracking = 0u;
    td->dragging = 0u;
    td->ignored  = 0u;
    td->start_x  = 0;
    td->start_y  = 0;
    td->last_x   = 0;
    td->last_y   = 0;
}

/* Step read-only touch-drag wipe bar state machine (0 exclusive grab -> single-tap Touch AF intact!).
 *   - Ignores touches starting outside middle LCD band y=80..380.
 *   - Requires >= 10 px directional drag before moving divider (horizontal for Vert/Wipe, vertical for Horiz).
 *   - Smoothly maps live finger position to 10%..90%. Returns 1u iff *io_pct changed. */
static inline u32 split_touch_drag_step(struct split_touch_drag *td,
                                        u32 mode, u32 is_down,
                                        i32 fb_x, i32 fb_y,
                                        u32 active_y0, u32 active_y1,
                                        u32 *io_pct) {
    if (!td || !io_pct) return 0u;
    if (mode == SPLIT_MODE_OFF || mode >= SPLIT_MODE_COUNT) {
        split_touch_drag_reset(td);
        return 0u;
    }
    if (!is_down) {
        td->tracking = 0u;
        td->dragging = 0u;
        td->ignored  = 0u;
        return 0u;
    }
    if (td->ignored) return 0u;

    if (!td->tracking) {
        if (fb_y < SPLIT_TOUCH_Y_MIN || fb_y > SPLIT_TOUCH_Y_MAX ||
            fb_x < 0 || fb_x >= (i32)SPLIT_OUT_W) {
            td->ignored = 1u;
            return 0u;
        }
        td->tracking = 1u;
        td->dragging = 0u;
        td->start_x  = fb_x;
        td->start_y  = fb_y;
        td->last_x   = fb_x;
        td->last_y   = fb_y;
        return 0u;
    }

    i32 dx  = fb_x - td->start_x;
    i32 dy  = fb_y - td->start_y;
    i32 adx = (dx < 0) ? -dx : dx;
    i32 ady = (dy < 0) ? -dy : dy;
    td->last_x = fb_x;
    td->last_y = fb_y;

    if (!td->dragging) {
        if (mode == SPLIT_MODE_HORIZ_50) {
            if (ady < SPLIT_TOUCH_DRAG_PX || ady < adx) return 0u;
        } else {
            if (adx < SPLIT_TOUCH_DRAG_PX || adx < ady) return 0u;
        }
        td->dragging = 1u;
    }

    u32 pct = 50u;
    if (mode == SPLIT_MODE_HORIZ_50) {
        u32 y0 = (active_y0 < SPLIT_SAFE_Y_MIN) ? SPLIT_SAFE_Y_MIN : active_y0;
        u32 y1 = (active_y1 > SPLIT_SAFE_Y_MAX) ? SPLIT_SAFE_Y_MAX : active_y1;
        if (y1 <= y0) { y0 = SPLIT_SAFE_Y_MIN; y1 = SPLIT_SAFE_Y_MAX; }
        i32 cy = fb_y;
        if (cy < (i32)y0) cy = (i32)y0;
        if (cy > (i32)y1) cy = (i32)y1;
        u32 span = y1 - y0;
        pct = (((u32)(cy - (i32)y0)) * 100u + (span >> 1u)) / span;
    } else {
        i32 cx = fb_x;
        if (cx < 0) cx = 0;
        if (cx >= (i32)SPLIT_OUT_W) cx = (i32)SPLIT_OUT_W - 1;
        pct = (((u32)cx) * 100u + (SPLIT_OUT_W >> 1u)) / SPLIT_OUT_W;
    }
    if (pct < SPLIT_TOUCH_PCT_MIN) pct = SPLIT_TOUCH_PCT_MIN;
    if (pct > SPLIT_TOUCH_PCT_MAX) pct = SPLIT_TOUCH_PCT_MAX;
    if (pct != *io_pct) {
        *io_pct = pct;
        return 1u;
    }
    return 0u;
}

/* Safe-Zone bounds: strictly y = 42..431 on 480p LCD (0 px on y >= 432 bottom bar & y < 42 top bar!),
 * proportionally scaled on EVF (e.g. 1024x768 -> y = 68..689, 0 px on Sony EVF bottom bar y >= 700!). */
static inline void split_compute_safe_zone(u32 bmp_h, u32 *out_y0, u32 *out_y1) {
    u32 y0, y1;
    if (bmp_h == 480u) {
        y0 = SPLIT_SAFE_Y_MIN;
        y1 = SPLIT_SAFE_Y_MAX;
    } else if (bmp_h > 48u) {
        y0 = (bmp_h * SPLIT_SAFE_Y_MIN + 479u) / 480u;
        y1 = (bmp_h * SPLIT_SAFE_Y_MAX) / 480u;
        if (y1 >= bmp_h) y1 = bmp_h - 1u;
        if (y0 >= y1) { y0 = 0u; y1 = bmp_h - 1u; }
    } else {
        y0 = 0u;
        y1 = (bmp_h > 0u) ? (bmp_h - 1u) : 0u;
    }
    *out_y0 = y0;
    *out_y1 = y1;
}

/* Active video viewport in 480p LCD space (0..479 for 3:2 Stills & Open Gate, 106..373 for 2.40:1, 60..419 for 16:9).
 * Composites UNDER Sony's HUD (`dst_hud OVER src_lut`) so 3:2 Open Gate is full-bleed 0..479 with crisp Sony HUD on top! */
static inline void split_compute_active_band(u32 sm, u32 src_h, u32 og_mode, u32 ff60_mode,
                                             u32 *out_y0, u32 *out_y1) {
    u32 vy0, vy1;
    if (sm == 2u || src_h >= 200u ||
        (sm == 3u && (og_mode == 1u || og_mode == 2u || og_mode == 6u || ff60_mode == 2u))) {
        vy0 = 0u; vy1 = 479u;
    } else if (sm == 3u && ((og_mode >= 3u && og_mode <= 5u) || ff60_mode == 3u)) {
        vy0 = 106u; vy1 = 373u;
    } else {
        vy0 = 60u; vy1 = 419u;
    }
    *out_y0 = vy0;
    *out_y1 = vy1;
}

/* Pure lock-free LiveView classifier & ScreenManager z-order resolver (0 ms Playback/Menu preemption!) */
static inline u32 split_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((SPLIT_LCD_SID_MASK | SPLIT_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static inline u32 split_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                               const volatile u64 *ctrl3,
                                               const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !split_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !split_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !split_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

static inline u32 split_should_render_live(u32 sm, u32 top_sid, u32 mode) {
    if (mode == SPLIT_MODE_OFF || mode >= SPLIT_MODE_COUNT) return 0u;
    if (sm != 2u && sm != 3u) return 0u; /* Stills (2) & Movie (3) ONLY; 0 ms Playback preemption! */
    return split_is_liveview_sid(top_sid);
}

/* Strictly poll read-only touch ONLY in Live View (NOT Menu, NOT Playback, NOT active REC 1/2!) */
static inline u32 split_should_poll_touch(u32 sm, u32 top_sid, u32 mode, u32 rec_status) {
    if (rec_status == 1u || rec_status == 2u) return 0u;
    return split_should_render_live(sm, top_sid, mode);
}

static inline u32 split_is_scope_fullfield_mode(u32 scope_mode) {
    return (scope_mode == 4u || scope_mode == 5u || scope_mode == 9u || scope_mode == 10u) ? 1u : 0u;
}

static inline u32 split_classify_phys_bank(u64 phys, u64 min_bytes, u32 *out_cp_addr) {
    if (out_cp_addr) *out_cp_addr = 0u;
    if (phys == 0ULL || (phys & 0x3fULL) != 0ULL || min_bytes == 0ULL) return SPLIT_BANK_INVALID;
    u64 end = phys + min_bytes;
    if (end < phys) return SPLIT_BANK_INVALID;
    if (phys >= SPLIT_RAM_LO && end <= SPLIT_RAM_HI) return SPLIT_BANK_LINUX_DRAM;
    if (phys >= 0x500000000ULL && end <= 0x57e000000ULL) {
        if (out_cp_addr) *out_cp_addr = (u32)(0x80000000ULL + (phys - 0x500000000ULL));
        return SPLIT_BANK_CP_DRAM_5G;
    }
    if (phys >= 0x800000000ULL && end <= 0x880000000ULL) {
        if (out_cp_addr) *out_cp_addr = (u32)(phys - 0x800000000ULL);
        return SPLIT_BANK_CP_DRAM_8G;
    }
    return SPLIT_BANK_INVALID;
}

static inline int split_try_prc_level(const u8 *lvl_16b, u32 level, struct split_prc_desc *out) {
    u64 phys     = split_rd64(lvl_16b + 0x00u);
    u16 canvas_w = split_rd16(lvl_16b + 0x08u);
    u16 height   = split_rd16(lvl_16b + 0x0au);
    u16 valid_w  = split_rd16(lvl_16b + 0x0cu);
    u16 valid_h  = split_rd16(lvl_16b + 0x0eu);
    if (valid_w < 320u || valid_w > canvas_w || canvas_w > 384u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 120u || valid_h > height || height > SPLIT_UYVY_MAX_ROWS) return 0;
    u32 stride = (u32)canvas_w * 2u;
    if (stride > SPLIT_UYVY_MAX_STRIDE) return 0;
    u64 min_bytes = (u64)stride * (u64)valid_h;
    u32 cp_addr = 0u;
    u32 bank = split_classify_phys_bank(phys, min_bytes, &cp_addr);
    if (bank == SPLIT_BANK_INVALID) return 0;
    out->y_phys = phys; out->valid_w = valid_w; out->valid_h = valid_h;
    out->canvas_w = canvas_w; out->row_stride = stride; out->level = level;
    out->bank = bank; out->cp_addr = cp_addr;
    return 1;
}

static inline int split_parse_prc_slot_l1(const u8 *slot_buf, u32 slot_bytes, struct split_prc_desc *out) {
    if (!slot_buf || !out || slot_bytes < SPLIT_PRC_LEVELS * SPLIT_PRC_LEVEL_BYTES) return 0;
    out->frame_seq = (slot_bytes >= 0x54u) ? split_rd32(slot_buf + 0x50u) : 0u;
    out->frame_id  = (slot_bytes >= 0x5cu) ? split_rd32(slot_buf + 0x58u) : 0u;
    if (split_try_prc_level(slot_buf + 1u * SPLIT_PRC_LEVEL_BYTES, 1u, out)) return 1;
    if (split_try_prc_level(slot_buf + 0u * SPLIT_PRC_LEVEL_BYTES, 0u, out)) return 1;
    return 0;
}

static inline int split_parse_adam_ring_l1(const u8 *adam_raw, u32 raw_bytes,
                                           struct split_prc_desc *out_desc,
                                           struct split_adam_tok *out_tok) {
    if (!adam_raw || !out_desc || raw_bytes < SPLIT_PRC_ADAM_SPAN) return 0;
    u32 widx = split_rd32(adam_raw + SPLIT_PRC_ADAM_WIDX_OFF);
    if (widx >= 4u) return 0;
    u32 latest = (widx + 3u) & 3u;
    const u8 *slot = adam_raw + SPLIT_PRC_ADAM_RING_OFF + latest * SPLIT_PRC_SLOT_BYTES;
    if (!split_parse_prc_slot_l1(slot, SPLIT_PRC_SLOT_BYTES, out_desc)) return 0;
    if (out_tok) {
        out_tok->widx       = widx;
        out_tok->ring_count = split_rd32(adam_raw + SPLIT_PRC_ADAM_COUNT_OFF);
        out_tok->frame_seq  = out_desc->frame_seq;
        out_tok->frame_id   = out_desc->frame_id;
        out_tok->y_phys     = out_desc->y_phys;
    }
    return 1;
}

static inline int split_adam_tok_eq(const struct split_adam_tok *a, const volatile struct split_adam_tok *b) {
    return (a->widx == b->widx &&
            a->ring_count == b->ring_count &&
            a->frame_seq == b->frame_seq &&
            a->frame_id == b->frame_id &&
            a->y_phys == b->y_phys) ? 1 : 0;
}

/* =========================================================================
 * Dedicated NEON + Fixed-Point Kernel Prototypes (tools/src/split_lut_neon.c)
 * ========================================================================= */
void split_build_knot_tables(u8 knot_idx[256], u16 knot_frac[256], u32 is_slog3_domain);
void split_unpack_ipsx_20x20x20(const u8 *ipsx_sram, u8 cube_rgb[SPLIT_CUBE_BYTES]);
void split_build_fallback_cube(u8 cube_rgb[SPLIT_CUBE_BYTES], u32 is_slog3);
u32  split_hash_ipsx_quick(const u8 *ipsx_sram);

void split_uyvy_row_to_rgb8(const u8 *uyvy, u32 width_px, u8 *rgb_out);
void split_trilinear_lookup_px(const u8 cube_rgb[SPLIT_CUBE_BYTES],
                               const u8 knot_idx[256], const u16 knot_frac[256],
                               u8 r, u8 g, u8 b,
                               u8 *out_r, u8 *out_g, u8 *out_b);

void split_render_frame_rgba4444(
    const u8 *uyvy_buf, u32 src_h, u32 row_stride,
    const u8 cube_rgb[SPLIT_CUBE_BYTES],
    const u8 knot_idx[256], const u16 knot_frac[256],
    u8 *row_rgb_tmp,
    u32 mode, u32 wipe_pct, u32 hw_disp_lut_on,
    u32 active_y0_480, u32 active_y1_480,
    u32 fb_out[SPLIT_SURF_W * SPLIT_SURF_H]);

u16 split_composite_under_hud_rgba4444(u16 dst_hud, u16 src_lut);
u32 split_composite_under_hud_abgr8888(u32 dst_hud, u32 src_lut);

void split_blit_surface_and_chrome_under_hud(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    const u32 fb[SPLIT_SURF_W * SPLIT_SURF_H],
    u32 mode, u32 wipe_pct, u32 active_y0_480, u32 active_y1_480,
    const char *lut_tag);

#endif /* SPLIT_LUT_CORE_H */
