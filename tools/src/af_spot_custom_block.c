/*
 * af_spot_custom_block.c — Wave 24 G1 + Wave 51A: Real CP PDAF/CDAF Spot XS/XL & Custom Cinema Bars
 *                          with Pure-RAM 0-NVRAM Native Sony Focus Area Vertical Integration
 *                          (`af_spot_custom_c2_v1`, Levels 36/37/38 — 0 NVRAM, 0 ADRP, 0 LSE)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Donor leaf: 0x05AC06D8 (didx=0x43f, grp=1074, sid=0x07fe, 6 iconless rows 3319..3324 @ 0x05a852c0).
 * Drives ALL THREE layers cleanly with ZERO NVRAM writes:
 *   1. CP BOOT RAM W23_AF_BOX_REG @ 0x00115840 (64 B via sen_dma_transfer + sen_control_cache_cp + verify)
 *      consumed by af_spot_custom_cp_c2_v1's 5 CP hooks (leaving 0x0165cf50 100% untouched!).
 *   2. Live AP Reticle H.data->osd_active/osd_half_w/osd_half_h (+0x18/+0x1c/+0x20, 640x480 Sony OSD scale)
 *      consumed by af_spot_custom_reticle_c2_v1 @ 0x01655f00 (hook @ 0x251c754) + volatile PRM 0x2246/0x2247.
 *   3. Pure-RAM Sony Focus Area vertical integration via Cetus IPC PID_SET_AF_AREA (0x4022 @ 0x034CDAC8)
 *      + volatile PRM 0x0680/0x08B4 sync (auto-switches Focus Area -> Spot: M when selecting presets 1..5,
 *      restores prior Focus Area + OSD reticle size cleanly on Off or Level 38 Put-Back; 0 Backup_write!).
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef u32   (*cetus_sub_id_t)(void);
typedef void  (*prm_lock_t)(void *guard);
typedef void  (*prm_mirror_t)(u32 prm_id);
typedef void  (*prm_notify_t)(u32 prm_id);
typedef u32   (*af_is_dirty_t)(void);
typedef void  (*af_preswap_t)(void);
typedef int   (*af_gperm_finish_t)(void);
typedef void  (*af_drain_wgt_t)(void *gfxeng);

struct af_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[20];
};

#ifndef AFSPOT_INLINE_HOST_POOL
#include "af_spot_custom_pool.h"
#endif
#include "ux_toast_bus.h"

#define AFBX_MAGIC          0x58424641u /* 'AFBX' */
#define AFSPOT_NCHOICES     6u
#define CP_AF_BOX_REG_ADDR  0x00115840UL

#define AF_ERR_OK           0u
#define AF_ERR_ALIAS        1u
#define AF_ERR_SENCORE      2u
#define AF_ERR_DMM          3u
#define AF_ERR_DMA_WR       4u
#define AF_ERR_BUSY         5u

#define AF_DMM_RETRIES      8u
#define AF_DMM_RETRY_NS     15000000L

/* Ver. 2.01 Focus Area (PRM 0x0680 @ 0x07E708A8) & Spot Size (PRM 0x08B4 @ 0x07E755B8) enums */
#define AF_FA_WIDE          0u
#define AF_FA_ZONE          1u
#define AF_FA_CENTER        2u
#define AF_FA_SPOT          3u
#define AF_FA_EXPAND        4u
#define AF_FA_CUSTOM        5u /* Forbidden in PID 0x4022 encoder 0x03529A4C (asserts!) */
#define AF_FA_TRACKING      6u

#define AF_SS_S             0u
#define AF_SS_M             1u
#define AF_SS_L             2u

#define AF_PRM_FOCUS_AREA   0x0680u
#define AF_PRM_SPOT_SIZE    0x08B4u
#define AF_PRM_OSD_W        0x2246u
#define AF_PRM_OSD_H        0x2247u

/* Focus Area vertical-integration outcomes */
#define AF_FA_RES_UNCHANGED 0u /* Already in Spot S/M/L (or Off with nothing to restore) */
#define AF_FA_RES_SWITCHED  1u /* Auto-switched Focus Area -> Spot: M via pure-RAM PID 0x4022 */
#define AF_FA_RES_RESTORED  2u /* Restored prior Focus Area on Off or Level 38 Put-Back */
#define AF_FA_RES_DEFERRED  3u /* In Playback/REC or runtime unready while not in Spot */
#define AF_FA_RES_IPC_FAIL  4u /* PID 0x4022 returned non-zero error */

#define AF_TOAST_MS_OK      3200u
#define AF_TOAST_MS_WARN    3500u

/* LiveView OSD Custom AF Bracket Overlay constants (LCD 640x480 + EVF 1024x768) */
#define AF_LCD_SID_MASK     0x00805A2Du
#define AF_EVF_SID_MASK     0x01002412u
#define AF_LIBOBJ_BMP_MAGIC 0x00ABCDEFu
#define AF_SAFE_Y_MIN_480   42u
#define AF_SAFE_Y_MAX_480   431u

/* Verified Ver. 2.01 InfraInput key codes (read-only binary search, 0 writes) */
#define AF_PHY_KEY_LEFT     0x00000015u
#define AF_PHY_KEY_RIGHT    0x000001AFu
#define AF_PHY_KEY_UP       0x00000003u
#define AF_PHY_KEY_DOWN     0x00000030u
#define AF_PHY_KEY_DELETE   0x000001F8u
#define AF_PHY_KEY_C2       0x000070E7u

#define AF_DIR_LEFT         (1u << 0u)
#define AF_DIR_RIGHT        (1u << 1u)
#define AF_DIR_UP           (1u << 2u)
#define AF_DIR_DOWN         (1u << 3u)

#define AF_RESIZE_W_MIN     10u
#define AF_RESIZE_W_MAX     120u
#define AF_RESIZE_H_MIN     10u
#define AF_RESIZE_H_MAX     110u
#define AF_RESIZE_STEP      6u

#define AF_RSZ_NONE         0u
#define AF_RSZ_CHANGED      1u
#define AF_RSZ_COMMIT       2u

struct af_preset {
    u16 active;
    u16 box_w, box_h;
    u16 sat_w, sat_h;
    u16 osd_half_w, osd_half_h;
};

/*
 * 6 verified presets:
 *   - CP box (512x340 AF coord space)
 *   - AP reticle half-size in exact Sony 640x480 OSD coordinate scale (matching appFw 0x048c1088:
 *     Spot S = 19x19 -> 38x38, Spot M = 34x30 -> 68x60, Spot L = 49x41 -> 98x82,
 *     native sz3 XS = 14x16 -> 28x32, native sz4 XL = 79x64 -> 158x128).
 */
static const struct af_preset AF_PRESETS[AFSPOT_NCHOICES] = {
    { 0u,  0u,  0u,  0u,  0u,  0u,  0u }, /* 0: Stock (Off) */
    { 1u, 14u, 16u,  7u,  8u, 14u, 16u }, /* 1: Spot: XS (14x16) -> 28x32 OSD px */
    { 1u, 79u, 64u, 40u, 32u, 79u, 64u }, /* 2: Spot: XL (79x64) -> 158x128 OSD px */
    { 1u, 90u, 28u, 45u, 14u, 90u, 28u }, /* 3: Wide Bar (3:1)   -> 180x56 OSD px */
    { 1u, 28u, 90u, 14u, 45u, 28u, 90u }, /* 4: Tall Bar (1:3)   -> 56x180 OSD px */
    { 1u, 10u, 10u,  6u,  6u, 10u, 10u }, /* 5: Micro Spot       -> 20x20 OSD px */
};

/* On-wire 64-byte CP BOOT RAM register layout @ 0x00115840 */
struct cp_af_box_reg {
    u32 magic;      /* +0x00: 'AFBX' when active, 0 when Off */
    u16 box_w;      /* +0x04 */
    u16 box_h;      /* +0x06 */
    u16 sat_w;      /* +0x08 */
    u16 sat_h;      /* +0x0a */
    u16 mode_mask;  /* +0x0c: 0x0007 (Spot S/M/L) */
    u16 flags;      /* +0x0e */
    u32 pad[12];    /* +0x10..+0x3f */
};
_Static_assert(sizeof(struct cp_af_box_reg) == 64u, "cp_af_box_reg must be 64 B");

/* Exact 100-byte (0x64 B) Ver. 2.01 Cetus PID_SET_AF_AREA (0x4022) input struct (0x034CDAC8 -> 0x03540FA4) */
struct af_pid4022_in {
    u32 sub_id;         /* +0x00: monotonic sub_id from 0x0352D794 */
    u32 focus_area;     /* +0x04: 0=Wide,1=Zone,2=Center,3=Spot,4=Expand,6=Tracking (NEVER 5!) */
    u32 spot_size;      /* +0x08: 0=S, 1=M, 2=L (clamped <= 2) */
    u32 tracking_opt;   /* +0x0c: 0..5 or 8 (NEVER 6,7 -> asserts in 0x03529A4C!) */
    u32 f10;            /* +0x10: 0 */
    u32 f14;            /* +0x14: 0 */
    u32 orientation;    /* +0x18: 0..2 (clamped <= 2) */
    u32 f1c;            /* +0x1c: 0 (custom mode off) */
    u32 custom_arr[4];  /* +0x20..+0x2f: 0 */
    u32 zone_idx;       /* +0x30: 0..8 (clamped <= 8) */
    u32 spot_x;         /* +0x34: live spot X (0x07E5B4D0) */
    u32 spot_y;         /* +0x38: live spot Y (0x07E5B4F0) */
    u32 pad[8];         /* +0x3c..+0x5b: 0 (keeps custom override flags +0x4c/+0x50 == 0!) */
    u32 aspect_a;       /* +0x5c: live aspect_a (0x07E81AF0) */
    u32 aspect_b;       /* +0x60: live aspect_b (0x07E6FB60) */
};
_Static_assert(sizeof(struct af_pid4022_in) == 0x64u, "af_pid4022_in must be 100 B");

typedef void (*pid4022_t)(const struct af_pid4022_in *in, u32 *out_err);

struct hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond;
    u32 e_putback;  /* +0x34: invoked by reclaim_pb_loader.c on Level 38 Put-Back */
    u32 e_is_dirty; /* +0x38: dynamic libObj ops[+0x20] chain (attached ONLY when cur_mode != 0) */
    u32 e_preswap;  /* +0x3c: dynamic libObj ops[+0xC8] chain (live custom AF bracket overlay) */
};
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/*
 * ABI LOCKED WITH af_reticle_cave.S:
 *   +0x18 (dw[6]): osd_active
 *   +0x1c (dw[7]): osd_half_w
 *   +0x20 (dw[8]): osd_half_h
 */
struct data {
    volatile u32 staged;        /* +0x00 dw[0] */
    volatile u32 gets;          /* +0x04 dw[1] */
    volatile u32 commits;       /* +0x08 dw[2] */
    volatile u32 last;          /* +0x0c dw[3] */
    volatile u32 label;         /* +0x10 dw[4] */
    volatile u32 label_id;      /* +0x14 dw[5] */
    volatile u32 osd_active;    /* +0x18 dw[6] (CAVE ABI!) */
    volatile u32 osd_half_w;    /* +0x1c dw[7] (CAVE ABI!) */
    volatile u32 osd_half_h;    /* +0x20 dw[8] (CAVE ABI!) */
    volatile u32 cur_mode;      /* +0x24 dw[9] */
    volatile u32 err;           /* +0x28 dw[10] */
    volatile u32 ok_cnt;        /* +0x2c dw[11] */
    volatile u32 fail_cnt;      /* +0x30 dw[12] */
    volatile u32 busy;          /* +0x34 dw[13] */
    volatile u32 toast_sent;    /* +0x38 dw[14] */
    volatile u32 putback_cnt;   /* +0x3c dw[15] */
    u64 libsencore_base;
    /* Pure-RAM Focus Area vertical integration state (saved once on 0 -> custom, restored on Off / Put-Back) */
    volatile u32 saved_fa_valid;
    volatile u32 saved_fa;
    volatile u32 saved_ss;
    volatile u32 saved_osd_w;
    volatile u32 saved_osd_h;
    volatile u32 fa_switched_cnt;
    volatile u32 fa_restored_cnt;
    volatile u32 prm_sync_cnt;
    /* Wave 52C live custom AF Spot bracket overlay state (0 overhead when Off!) */
    volatile u32 ops_hooked;
    volatile u32 was_drawn;
    volatile u32 clear_ticks;
    volatile u32 drawn_sig;
    volatile u32 frames_drawn;
    u64 libobj_base;
    u64 ops_ptr;
    u64 prev_is_dirty;
    u64 prev_preswap;
    /* Wave 53 live interactive WxH resizing & guaranteed CP reload telemetry */
    volatile u32 fa_reloaded_cnt;
    volatile u32 custom_resized;
    volatile u32 resize_dirty;
    volatile u32 prev_c2;
    volatile u32 prev_dir_mask;
    volatile u32 resize_commits;
    volatile u32 drawn_wh;
    u64 rec_labels[2u * AFSPOT_NLABELS];
};
_Static_assert(__builtin_offsetof(struct data, osd_active) == 0x18u, "osd_active at +0x18");
_Static_assert(__builtin_offsetof(struct data, osd_half_w) == 0x1cu, "osd_half_w at +0x1c");
_Static_assert(__builtin_offsetof(struct data, osd_half_h) == 0x20u, "osd_half_h at +0x20");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB page");

/* ---------------- Pure Host + Target Helpers ---------------- */

static u32 af_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < AFSPOT_NCHOICES; i++) {
        if (AFSPOT_ALIASES[i] == alias) return i;
    }
    return 99u;
}

static u32 af_clamp_u32(u32 v, u32 lo, u32 hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void af_build_cp_reg_wh(u32 active, u32 bw, u32 bh, u32 flags, struct cp_af_box_reg *out) {
    u8 *p = (u8 *)out;
    for (u32 i = 0u; i < 64u; i++) p[i] = 0u;
    if (!active) return;
    u32 cw = af_clamp_u32(bw, AF_RESIZE_W_MIN, AF_RESIZE_W_MAX);
    u32 ch = af_clamp_u32(bh, AF_RESIZE_H_MIN, AF_RESIZE_H_MAX);
    u32 sw = (cw + 1u) >> 1u;
    u32 sh = (ch + 1u) >> 1u;
    if (sw < 6u) sw = 6u;
    if (sh < 6u) sh = 6u;
    out->magic     = AFBX_MAGIC;
    out->box_w     = (u16)cw;
    out->box_h     = (u16)ch;
    out->sat_w     = (u16)sw;
    out->sat_h     = (u16)sh;
    out->mode_mask = 0x0007u;
    out->flags     = (u16)flags;
}

static void af_build_cp_reg(u32 mode, struct cp_af_box_reg *out) {
    u8 *p = (u8 *)out;
    for (u32 i = 0u; i < 64u; i++) p[i] = 0u;
    if (mode == 0u || mode >= AFSPOT_NCHOICES) return;
    const struct af_preset *pr = &AF_PRESETS[mode];
    out->magic     = AFBX_MAGIC;
    out->box_w     = pr->box_w;
    out->box_h     = pr->box_h;
    out->sat_w     = pr->sat_w;
    out->sat_h     = pr->sat_h;
    out->mode_mask = 0x0007u;
    out->flags     = (u16)mode;
}

static u32 af_append_u32_dec(char *dst, u32 pos, u32 max_len, u32 val) {
    char tmp[12];
    u32 n = 0u;
    if (val == 0u) {
        tmp[n++] = '0';
    } else {
        while (val > 0u && n < 10u) {
            tmp[n++] = (char)('0' + (val % 10u));
            val /= 10u;
        }
    }
    while (n > 0u && pos + 1u < max_len) {
        dst[pos++] = tmp[--n];
    }
    dst[pos] = '\0';
    return pos;
}

static void af_fmt_wh_tag(char out[10], u32 w, u32 h) {
    u32 p = af_append_u32_dec(out, 0u, 10u, w);
    if (p + 1u < 10u) { out[p++] = 'X'; out[p] = '\0'; }
    (void)af_append_u32_dec(out, p, 10u, h);
}

static void af_fmt_custom_toast(char out[44], u32 w, u32 h) {
    static const char pfx[] = "AF SPOT \xc2\xb7 CUSTOM ";
    u32 p = 0u;
    while (pfx[p] != '\0' && p < 30u) { out[p] = pfx[p]; p++; }
    p = af_append_u32_dec(out, p, 44u, w);
    if (p + 1u < 44u) { out[p++] = 'x'; out[p] = '\0'; }
    (void)af_append_u32_dec(out, p, 44u, h);
}

/* Pure host-testable live C2/Delete + D-pad WxH resize FSM */
static u32 af_resize_step_keys(volatile struct data *d, u32 c2_held, u32 dir_mask) {
    u32 mode = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (mode == 0u || mode >= AFSPOT_NCHOICES) {
        d->prev_c2 = 0u;
        d->prev_dir_mask = 0u;
        d->resize_dirty = 0u;
        return AF_RSZ_NONE;
    }
    u32 prev_c2 = d->prev_c2;
    u32 prev_dir = d->prev_dir_mask;
    d->prev_c2 = c2_held ? 1u : 0u;
    d->prev_dir_mask = c2_held ? (dir_mask & 0xFu) : 0u;

    if (c2_held) {
        u32 edge = (dir_mask & 0xFu) & (~prev_dir);
        if (!edge) return (prev_c2 == 0u) ? AF_RSZ_CHANGED : AF_RSZ_NONE;
        u32 w = __atomic_load_n(&d->osd_half_w, __ATOMIC_RELAXED);
        u32 h = __atomic_load_n(&d->osd_half_h, __ATOMIC_RELAXED);
        if (w < AF_RESIZE_W_MIN || w > AF_RESIZE_W_MAX) w = (u32)AF_PRESETS[mode].osd_half_w;
        if (h < AF_RESIZE_H_MIN || h > AF_RESIZE_H_MAX) h = (u32)AF_PRESETS[mode].osd_half_h;
        u32 nw = w, nh = h;
        if (edge & AF_DIR_RIGHT) nw = (w + AF_RESIZE_STEP <= AF_RESIZE_W_MAX) ? (w + AF_RESIZE_STEP) : AF_RESIZE_W_MAX;
        if (edge & AF_DIR_LEFT)  nw = (w >= AF_RESIZE_W_MIN + AF_RESIZE_STEP) ? (w - AF_RESIZE_STEP) : AF_RESIZE_W_MIN;
        if (edge & AF_DIR_UP)    nh = (h + AF_RESIZE_STEP <= AF_RESIZE_H_MAX) ? (h + AF_RESIZE_STEP) : AF_RESIZE_H_MAX;
        if (edge & AF_DIR_DOWN)  nh = (h >= AF_RESIZE_H_MIN + AF_RESIZE_STEP) ? (h - AF_RESIZE_STEP) : AF_RESIZE_H_MIN;
        if (nw != w || nh != h) {
            __atomic_store_n(&d->osd_half_w, nw, __ATOMIC_RELAXED);
            __atomic_store_n(&d->osd_half_h, nh, __ATOMIC_RELAXED);
            d->custom_resized = 1u;
            d->resize_dirty = 1u;
            return AF_RSZ_CHANGED;
        }
        return AF_RSZ_NONE;
    }

    if (prev_c2) {
        if (d->resize_dirty) {
            d->resize_dirty = 0u;
            return AF_RSZ_COMMIT;
        }
        return AF_RSZ_CHANGED; /* clear Gold highlight if C2 held & released without arrow press */
    }
    return AF_RSZ_NONE;
}

static int af_fa_can_send_pid4022(u32 fa) {
    return (fa <= AF_FA_TRACKING && fa != AF_FA_CUSTOM) ? 1 : 0;
}

static u32 af_sanitize_trk_opt(u32 trk) {
    /* 0x03529A4C switch table: 0..5 & 8 valid; 6, 7, and >8 assert! */
    return (trk <= 5u || trk == 8u) ? trk : 4u;
}

static int af_build_pid4022(struct af_pid4022_in *out,
                            u32 sub_id, u32 fa, u32 ss,
                            u32 trk, u32 orient, u32 zone,
                            u32 spot_x, u32 spot_y,
                            u32 aspect_a, u32 aspect_b) {
    u8 *p = (u8 *)out;
    for (u32 i = 0u; i < (u32)sizeof(*out); i++) p[i] = 0u;
    if (!af_fa_can_send_pid4022(fa)) return 0;
    out->sub_id       = sub_id;
    out->focus_area   = fa;
    out->spot_size    = (ss <= AF_SS_L) ? ss : AF_SS_M;
    out->tracking_opt = af_sanitize_trk_opt(trk);
    out->orientation  = (orient <= 2u) ? orient : 0u;
    out->f1c          = 0u;
    out->zone_idx     = (zone <= 8u) ? zone : 0u;
    out->spot_x       = spot_x;
    out->spot_y       = spot_y;
    out->aspect_a     = aspect_a;
    out->aspect_b     = aspect_b;
    return 1;
}

/* Volatile 0-NVRAM PRM write helper: shadow_slot is NULL for PRM 0x2246/0x2247 (single-slot)! */
static void af_prm_write_pair_u32(volatile u32 *val_slot, volatile u32 *shadow_slot, u32 val) {
    if (val_slot)    *val_slot    = val;
    if (shadow_slot) *shadow_slot = val;
}

/* Stock Sony Spot S/M/L full OSD dimensions (2 * table 0x048c1088) for fallback restore */
static void af_stock_spot_osd_wh(u32 ss, u32 *out_w, u32 *out_h) {
    if (ss == AF_SS_S)      { *out_w = 38u; *out_h = 38u; }
    else if (ss == AF_SS_L) { *out_w = 98u; *out_h = 82u; }
    else                    { *out_w = 68u; *out_h = 60u; }
}

/* =========================================================================
 * Wave 52C Pure-Integer Custom AF Spot LiveView Bracket Renderer
 * (0 FP/SIMD, supports LCD 640x480 RGBA4444 + EVF 1024x768 + ABGR8888)
 * ========================================================================= */

static inline u32 af_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((AF_LCD_SID_MASK | AF_EVF_SID_MASK) >> sid) & 1u) != 0u)) return 1u;
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static inline u32 af_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                            const volatile u64 *ctrl3,
                                            const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !af_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !af_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !af_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

static inline u32 af_should_draw_bracket(u32 mode, u32 sm, u32 top_sid, u32 fa) {
    if (mode == 0u || mode >= AFSPOT_NCHOICES) return 0u;
    if (sm != 2u && sm != 3u) return 0u; /* Stills & Movie ONLY; 0 px in Playback! */
    if (fa != AF_FA_SPOT) return 0u;
    return af_is_liveview_sid(top_sid);
}

static inline u32 af_clamp_spot_x(u32 raw_x) {
    return (raw_x >= 32u && raw_x <= 608u) ? raw_x : 320u;
}

static inline u32 af_clamp_spot_y(u32 raw_y) {
    return (raw_y >= 28u && raw_y <= 452u) ? raw_y : 240u;
}

static inline u32 af_pack_abgr8888_from_4444(u16 c16) {
    u32 r = ((u32)(c16 >> 12u) & 0xFu) * 17u;
    u32 g = ((u32)(c16 >>  8u) & 0xFu) * 17u;
    u32 b = ((u32)(c16 >>  4u) & 0xFu) * 17u;
    u32 a = ((u32)(c16 >>  0u) & 0xFu) * 17u;
    return (a << 24u) | (b << 16u) | (g << 8u) | r;
}

static void af_plot_px(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                       u32 x, u32 y, u32 sy0, u32 sy1, u16 c16) {
    if (x >= bmp_w || y >= bmp_h || y < sy0 || y > sy1) return;
    if (fmt == 1u) {
        ((u16 *)dst_virt)[y * rowpx + x] = c16;
    } else if (fmt == 2u) {
        ((u32 *)dst_virt)[y * rowpx + x] = af_pack_abgr8888_from_4444(c16);
    }
}

static void af_fill_rect(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                         u32 x0, u32 y0, u32 x1, u32 y1, u32 sy0, u32 sy1, u16 c16) {
    if (x0 > x1 || y0 > y1) return;
    if (x1 >= bmp_w) x1 = bmp_w - 1u;
    if (y0 < sy0) y0 = sy0;
    if (y1 > sy1) y1 = sy1;
    if (y1 >= bmp_h) y1 = bmp_h - 1u;
    if (x0 > x1 || y0 > y1) return;
    if (fmt == 1u) {
        u16 *d16 = (u16 *)dst_virt;
        for (u32 y = y0; y <= y1; y++) {
            u16 *row = d16 + y * rowpx;
            for (u32 x = x0; x <= x1; x++) row[x] = c16;
        }
    } else if (fmt == 2u) {
        u32 c32 = af_pack_abgr8888_from_4444(c16);
        u32 *d32 = (u32 *)dst_virt;
        for (u32 y = y0; y <= y1; y++) {
            u32 *row = d32 + y * rowpx;
            for (u32 x = x0; x <= x1; x++) row[x] = c32;
        }
    }
}

/* Compact 5x7 glyphs for preset & live WxH tags: "0..9", ":", "C,I,L,M,S,X" */
static void af_tag_glyph_5x7(char ch, u8 rows[7]) {
    static const char k_ch[18] = "0123456789:CILMSX";
    static const u8 k_bm[17][7] = {
        {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
        {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
        {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, /* 2 */
        {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, /* 3 */
        {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
        {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
        {0x0E,0x10,0x1E,0x11,0x11,0x11,0x0E}, /* 6 */
        {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
        {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
        {0x0E,0x11,0x11,0x0F,0x01,0x01,0x0E}, /* 9 */
        {0x00,0x04,0x04,0x00,0x04,0x04,0x00}, /* : */
        {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
        {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
        {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
        {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
        {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
        {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
    };
    for (u32 r = 0u; r < 7u; r++) rows[r] = 0u;
    for (u32 i = 0u; i < 17u; i++) {
        if (k_ch[i] == ch) {
            for (u32 r = 0u; r < 7u; r++) rows[r] = k_bm[i][r];
            return;
        }
    }
}

static void af_draw_tag(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                        u32 x0, u32 y0, u32 sc, u32 sy0, u32 sy1,
                        const char *txt, u16 fg, u16 sh) {
    u32 x = x0;
    for (u32 i = 0u; txt[i] != '\0' && i < 8u; i++) {
        u8 rows[7];
        af_tag_glyph_5x7(txt[i], rows);
        for (u32 r = 0u; r < 7u; r++) {
            u8 bits = rows[r];
            for (u32 c = 0u; c < 5u; c++) {
                if ((bits >> (4u - c)) & 1u) {
                    for (u32 dy = 0u; dy < sc; dy++) {
                        for (u32 dx = 0u; dx < sc; dx++) {
                            af_plot_px(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                       x + c * sc + dx + sc, y0 + r * sc + dy + sc, sy0, sy1, sh);
                            af_plot_px(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                       x + c * sc + dx, y0 + r * sc + dy, sy0, sy1, fg);
                        }
                    }
                }
            }
        }
        x += 6u * sc;
    }
}

/* Render unmistakable native-Sony-style custom AF Spot brackets + live WxH / preset tag. */
static void af_draw_bracket_offbitmap_ex(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                         u32 mode, u32 spot_x_640, u32 spot_y_480, u32 af_locked,
                                         u32 hw_640, u32 hh_480, u32 is_custom, u32 resizing) {
    static const char k_tags[AFSPOT_NCHOICES][4] = { "", "XS", "XL", "3:1", "1:3", "MIC" };
    if (!dst_virt || mode == 0u || mode >= AFSPOT_NCHOICES) return;
    if (bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w || (fmt != 1u && fmt != 2u)) return;

    u32 sy0 = (bmp_h * AF_SAFE_Y_MIN_480 + 479u) / 480u;
    u32 sy1 = (bmp_h * AF_SAFE_Y_MAX_480) / 480u;
    if (sy1 >= bmp_h) sy1 = bmp_h - 1u;
    if (sy0 >= sy1) { sy0 = 0u; sy1 = bmp_h - 1u; }

    u32 sc = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;
    const struct af_preset *pr = &AF_PRESETS[mode];
    u32 rw = (hw_640 >= AF_RESIZE_W_MIN && hw_640 <= AF_RESIZE_W_MAX) ? hw_640 : (u32)pr->osd_half_w;
    u32 rh = (hh_480 >= AF_RESIZE_H_MIN && hh_480 <= AF_RESIZE_H_MAX) ? hh_480 : (u32)pr->osd_half_h;
    u32 sx = af_clamp_spot_x(spot_x_640);
    u32 sy = af_clamp_spot_y(spot_y_480);

    u32 cx = (sx * bmp_w + 320u) / 640u;
    u32 cy = (sy * bmp_h + 240u) / 480u;
    u32 hw = (rw * bmp_w + 320u) / 640u;
    u32 hh = (rh * bmp_h + 240u) / 480u;
    if (hw < 6u * sc) hw = 6u * sc;
    if (hh < 6u * sc) hh = 6u * sc;

    u32 x0 = (cx > hw + 2u * sc) ? (cx - hw) : (2u * sc);
    u32 x1 = (cx + hw + 2u * sc < bmp_w) ? (cx + hw) : (bmp_w - 1u - 2u * sc);
    u32 y0 = (cy > hh + sy0 + sc) ? (cy - hh) : (sy0 + sc);
    u32 y1 = (cy + hh + sc <= sy1) ? (cy + hh) : (sy1 - sc);
    if (x1 <= x0 + 4u * sc || y1 <= y0 + 4u * sc) return;

    /* Cinema Gold (0xFA2F) while live-resizing; Sony AF Green (0x0E4F) when locked; Cyan-White (0x4EFF) standby */
    u16 fg = resizing ? 0xFA2Fu : (af_locked ? 0x0E4Fu : 0x4EFFu);
    u16 hi = resizing ? 0xFFE0u : (af_locked ? 0x8F8Fu : 0xFFFFu);
    u16 sh = 0x111Eu;

    /* 1. Subtle dark outer shadow outline around full custom ROI frame */
    u32 sx0 = (x0 > sc) ? (x0 - sc) : x0;
    u32 sy_t = (y0 > sy0 + sc) ? (y0 - sc) : y0;
    u32 sx1 = (x1 + sc < bmp_w) ? (x1 + sc) : x1;
    u32 sy_b = (y1 + sc <= sy1) ? (y1 + sc) : y1;
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, sx0, sy_t, sx1, sy_t + sc - 1u, sy0, sy1, sh);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, sx0, sy_b - sc + 1u, sx1, sy_b, sy0, sy1, sh);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, sx0, sy_t, sx0 + sc - 1u, sy_b, sy0, sy1, sh);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, sx1 - sc + 1u, sy_t, sx1, sy_b, sy0, sy1, sh);

    /* 2. Crisp 1*sc full perimeter hairline showing the exact custom PDAF/CDAF ROI dimensions */
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y0, x1, y0 + sc - 1u, sy0, sy1, fg);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y1 - sc + 1u, x1, y1, sy0, sy1, fg);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y0, x0 + sc - 1u, y1, sy0, sy1, fg);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - sc + 1u, y0, x1, y1, sy0, sy1, fg);

    /* 3. Bold 2*sc Sony-style corner L-brackets */
    u32 bw = (x1 - x0) / 3u;
    u32 bh = (y1 - y0) / 3u;
    u32 arm = (bw < bh) ? bw : bh;
    if (arm > 14u * sc) arm = 14u * sc;
    if (arm < 4u * sc)  arm = 4u * sc;
    u32 th = 2u * sc;
    /* Top-Left */
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y0, x0 + arm, y0 + th - 1u, sy0, sy1, hi);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y0, x0 + th - 1u, y0 + arm, sy0, sy1, hi);
    /* Top-Right */
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - arm, y0, x1, y0 + th - 1u, sy0, sy1, hi);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - th + 1u, y0, x1, y0 + arm, sy0, sy1, hi);
    /* Bottom-Left */
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y1 - th + 1u, x0 + arm, y1, sy0, sy1, hi);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y1 - arm, x0 + th - 1u, y1, sy0, sy1, hi);
    /* Bottom-Right */
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - arm, y1 - th + 1u, x1, y1, sy0, sy1, hi);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - th + 1u, y1 - arm, x1, y1, sy0, sy1, hi);

    /* 4. Center precision pip (especially crisp on XS & Micro Spot!) */
    u32 pip = (mode == 1u || mode == 5u) ? (2u * sc) : (3u * sc);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx - pip, cy, cx + pip, cy + sc - 1u, sy0, sy1, fg);
    af_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx, cy - pip, cx + sc - 1u, cy + pip, sy0, sy1, fg);

    /* 5. Crisp compact preset or live WxH tag tucked on top-left or bottom-left corner */
    u32 ty = (y0 >= sy0 + 10u * sc) ? (y0 - 9u * sc) : (y1 + 3u * sc);
    if (ty + 8u * sc <= sy1) {
        if (is_custom || resizing) {
            char wh_tag[10];
            af_fmt_wh_tag(wh_tag, rw, rh);
            af_draw_tag(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, ty, sc, sy0, sy1, wh_tag, fg, sh);
        } else {
            af_draw_tag(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, ty, sc, sy0, sy1, k_tags[mode], fg, sh);
        }
    }
}

__attribute__((unused)) static void af_draw_bracket_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
                                      u32 mode, u32 spot_x_640, u32 spot_y_480, u32 af_locked) {
    if (mode == 0u || mode >= AFSPOT_NCHOICES) return;
    const struct af_preset *pr = &AF_PRESETS[mode];
    af_draw_bracket_offbitmap_ex(dst_virt, bmp_w, bmp_h, rowpx, fmt, mode, spot_x_640, spot_y_480,
                                 af_locked, (u32)pr->osd_half_w, (u32)pr->osd_half_h, 0u, 0u);
}

/* Fixed-stride char table (0 pointers -> 0 .data.rel.ro / 0 R_AARCH64_ABS64 relocs!) */
static const char AF_TOAST_STR[17][44] = {
    "AF SPOT \xc2\xb7 STOCK",                             /*  0: plain Off */
    "AF SPOT \xc2\xb7 STOCK \xc2\xb7 FOCUS AREA RESTORED", /*  1: restored Off */
    "AF SPOT \xc2\xb7 XS (14x16) \xc2\xb7 SPOT:M",         /*  2: switched 1 */
    "AF SPOT \xc2\xb7 XL (79x64) \xc2\xb7 SPOT:M",         /*  3: switched 2 */
    "AF SPOT \xc2\xb7 WIDE 3:1 \xc2\xb7 SPOT:M",           /*  4: switched 3 */
    "AF SPOT \xc2\xb7 TALL 1:3 \xc2\xb7 SPOT:M",           /*  5: switched 4 */
    "AF SPOT \xc2\xb7 MICRO 10x10 \xc2\xb7 SPOT:M",        /*  6: switched 5 */
    "AF SPOT \xc2\xb7 XS (14x16) \xc2\xb7 ACTIVE",         /*  7: active 1 */
    "AF SPOT \xc2\xb7 XL (79x64) \xc2\xb7 ACTIVE",         /*  8: active 2 */
    "AF SPOT \xc2\xb7 WIDE 3:1 \xc2\xb7 ACTIVE",           /*  9: active 3 */
    "AF SPOT \xc2\xb7 TALL 1:3 \xc2\xb7 ACTIVE",           /* 10: active 4 */
    "AF SPOT \xc2\xb7 MICRO 10x10 \xc2\xb7 ACTIVE",        /* 11: active 5 */
    "AF SPOT \xc2\xb7 XS \xc2\xb7 SET FOCUS AREA: SPOT",   /* 12: warn 1 */
    "AF SPOT \xc2\xb7 XL \xc2\xb7 SET FOCUS AREA: SPOT",   /* 13: warn 2 */
    "AF SPOT \xc2\xb7 WIDE \xc2\xb7 SET FOCUS AREA: SPOT", /* 14: warn 3 */
    "AF SPOT \xc2\xb7 TALL \xc2\xb7 SET FOCUS AREA: SPOT", /* 15: warn 4 */
    "AF SPOT \xc2\xb7 MICRO \xc2\xb7 SET FOCUS AREA: SPOT" /* 16: warn 5 */
};

static const char *af_toast_text_ex(u32 mode, u32 fa_res) {
    if (mode == 0u) return AF_TOAST_STR[(fa_res == AF_FA_RES_RESTORED) ? 1u : 0u];
    if (mode >= AFSPOT_NCHOICES) return AF_TOAST_STR[0];
    if (fa_res == AF_FA_RES_DEFERRED || fa_res == AF_FA_RES_IPC_FAIL) {
        return AF_TOAST_STR[11u + mode];
    }
    if (fa_res == AF_FA_RES_SWITCHED) {
        return AF_TOAST_STR[1u + mode];
    }
    return AF_TOAST_STR[6u + mode];
}

__attribute__((unused)) static const char *af_toast_text(u32 mode) {
    return af_toast_text_ex(mode, AF_FA_RES_UNCHANGED);
}

static u32 af_toast_accent_ex(u32 mode, u32 fa_res) {
    if (mode != 0u && (fa_res == AF_FA_RES_DEFERRED || fa_res == AF_FA_RES_IPC_FAIL)) {
        return UX_ACCENT_WARN;
    }
    if (mode == 0u) return UX_ACCENT_SLATE;
    if (mode == 5u) return UX_ACCENT_GOLD;
    return UX_ACCENT_CYAN;
}

__attribute__((unused)) static u32 af_toast_accent(u32 mode) {
    return af_toast_accent_ex(mode, AF_FA_RES_UNCHANGED);
}

static u32 af_toast_dur_ms(u32 mode, u32 fa_res) {
    if (mode != 0u && (fa_res == AF_FA_RES_DEFERRED || fa_res == AF_FA_RES_IPC_FAIL)) {
        return AF_TOAST_MS_WARN;
    }
    return AF_TOAST_MS_OK;
}

struct af_dma_ops {
    int (*write_line_verify)(void *ctx, u64 cp_addr, const u8 in64[64]);
};

static u32 af_apply_tx(volatile struct data *d, u32 mode, const struct af_dma_ops *ops, void *ctx) {
    if (mode >= AFSPOT_NCHOICES) return AF_ERR_ALIAS;
    struct cp_af_box_reg reg;
    af_build_cp_reg(mode, &reg);

    if (!ops->write_line_verify(ctx, CP_AF_BOX_REG_ADDR, (const u8 *)&reg)) {
        return AF_ERR_DMA_WR;
    }

    const struct af_preset *pr = &AF_PRESETS[mode];
    __atomic_store_n(&d->osd_half_w, (u32)pr->osd_half_w, __ATOMIC_RELAXED);
    __atomic_store_n(&d->osd_half_h, (u32)pr->osd_half_h, __ATOMIC_RELAXED);
    __atomic_store_n(&d->osd_active, (u32)pr->active,     __ATOMIC_RELEASE);
    __atomic_store_n(&d->cur_mode,   mode,                __ATOMIC_RELEASE);
    d->custom_resized = 0u;
    d->resize_dirty   = 0u;
    d->ok_cnt++;
    return AF_ERR_OK;
}

static u32 af_apply_tx_wh(volatile struct data *d, u32 mode, u32 bw, u32 bh,
                          const struct af_dma_ops *ops, void *ctx) {
    if (mode == 0u || mode >= AFSPOT_NCHOICES) return AF_ERR_ALIAS;
    u32 cw = af_clamp_u32(bw, AF_RESIZE_W_MIN, AF_RESIZE_W_MAX);
    u32 ch = af_clamp_u32(bh, AF_RESIZE_H_MIN, AF_RESIZE_H_MAX);
    struct cp_af_box_reg reg;
    af_build_cp_reg_wh(1u, cw, ch, mode | 0x80u, &reg);

    if (!ops->write_line_verify(ctx, CP_AF_BOX_REG_ADDR, (const u8 *)&reg)) {
        return AF_ERR_DMA_WR;
    }

    __atomic_store_n(&d->osd_half_w, cw,   __ATOMIC_RELAXED);
    __atomic_store_n(&d->osd_half_h, ch,   __ATOMIC_RELAXED);
    __atomic_store_n(&d->osd_active, 1u,   __ATOMIC_RELEASE);
    __atomic_store_n(&d->cur_mode,   mode, __ATOMIC_RELEASE);
    d->custom_resized = 1u;
    d->ok_cnt++;
    return AF_ERR_OK;
}

struct af_fa_state_snap {
    u32 ready;      /* 1 when runtime ready && !Playback && !Movie REC */
    u32 cur_fa;     /* live PRM 0x0680 */
    u32 cur_ss;     /* live PRM 0x08B4 */
    u32 cur_osd_w;  /* live PRM 0x2246 */
    u32 cur_osd_h;  /* live PRM 0x2247 */
};

struct af_fa_ops {
    void (*read_snap)(void *ctx, struct af_fa_state_snap *out);
    int  (*set_fa_spot)(void *ctx, u32 fa, u32 ss);
    void (*sync_osd_wh)(void *ctx, u32 osd_w, u32 osd_h);
};

static u32 af_fa_on_restore(volatile struct data *d, const struct af_fa_ops *ops, void *ctx) {
    if (!d->saved_fa_valid) return AF_FA_RES_UNCHANGED;
    struct af_fa_state_snap sn;
    ops->read_snap(ctx, &sn);
    u32 orig_fa = d->saved_fa;
    u32 orig_ss = d->saved_ss;
    u32 orig_w  = d->saved_osd_w;
    u32 orig_h  = d->saved_osd_h;
    d->saved_fa_valid = 0u;
    if (!sn.ready) return AF_FA_RES_UNCHANGED;

    if (orig_w >= 10u && orig_w <= 640u && orig_h >= 10u && orig_h <= 480u) {
        ops->sync_osd_wh(ctx, orig_w, orig_h);
    } else if (orig_fa == AF_FA_SPOT || sn.cur_fa == AF_FA_SPOT) {
        u32 fw = 68u, fh = 60u;
        af_stock_spot_osd_wh(orig_ss, &fw, &fh);
        ops->sync_osd_wh(ctx, fw, fh);
    }

    u32 rs = (orig_ss <= AF_SS_L) ? orig_ss : AF_SS_M;
    if (orig_fa != AF_FA_SPOT && af_fa_can_send_pid4022(orig_fa)) {
        if (ops->set_fa_spot(ctx, orig_fa, rs)) {
            d->fa_restored_cnt++;
            return AF_FA_RES_RESTORED;
        }
        return AF_FA_RES_IPC_FAIL;
    }
    /* Returning to stock Spot: force CP reload of stock Spot S/M/L dimensions via PID 0x4022 edge */
    if (orig_fa == AF_FA_SPOT) {
        if (sn.cur_ss == rs) {
            (void)ops->set_fa_spot(ctx, AF_FA_SPOT, (rs == AF_SS_M) ? AF_SS_S : AF_SS_M);
        }
        if (ops->set_fa_spot(ctx, AF_FA_SPOT, rs)) {
            d->fa_reloaded_cnt++;
        }
    }
    return AF_FA_RES_UNCHANGED;
}

static u32 af_fa_reload_spot_wh(volatile struct data *d, u32 osd_half_w, u32 osd_half_h,
                                const struct af_fa_ops *ops, void *ctx) {
    struct af_fa_state_snap sn;
    ops->read_snap(ctx, &sn);
    if (!sn.ready) {
        return (sn.cur_fa == AF_FA_SPOT) ? AF_FA_RES_UNCHANGED : AF_FA_RES_DEFERRED;
    }
    u32 res = AF_FA_RES_UNCHANGED;
    if (sn.cur_fa != AF_FA_SPOT) {
        if (ops->set_fa_spot(ctx, AF_FA_SPOT, AF_SS_M)) {
            d->fa_switched_cnt++;
            res = AF_FA_RES_SWITCHED;
        } else {
            return AF_FA_RES_IPC_FAIL;
        }
    } else {
        /* Wave 53 fix: ALWAYS toggle Spot M<->S on PID 0x4022 so Sony CP's change-detector
         * re-runs all 5 AF box hooks and immediately loads the new ROI from 0x00115840! */
        u32 next_ss = (sn.cur_ss == AF_SS_M) ? AF_SS_S : AF_SS_M;
        if (ops->set_fa_spot(ctx, AF_FA_SPOT, next_ss)) {
            d->fa_reloaded_cnt++;
        } else {
            return AF_FA_RES_IPC_FAIL;
        }
    }
    ops->sync_osd_wh(ctx, osd_half_w * 2u, osd_half_h * 2u);
    return res;
}

static u32 af_fa_on_select(volatile struct data *d, u32 mode, const struct af_fa_ops *ops, void *ctx) {
    if (mode == 0u) return af_fa_on_restore(d, ops, ctx);
    if (mode >= AFSPOT_NCHOICES) return AF_FA_RES_UNCHANGED;

    struct af_fa_state_snap sn;
    ops->read_snap(ctx, &sn);
    if (!sn.ready) {
        return (sn.cur_fa == AF_FA_SPOT) ? AF_FA_RES_UNCHANGED : AF_FA_RES_DEFERRED;
    }

    /* Capture user's original Focus Area + OSD reticle size once on 0 -> custom */
    if (!d->saved_fa_valid) {
        d->saved_fa       = sn.cur_fa;
        d->saved_ss       = sn.cur_ss;
        d->saved_osd_w    = sn.cur_osd_w;
        d->saved_osd_h    = sn.cur_osd_h;
        d->saved_fa_valid = 1u;
    }

    const struct af_preset *pr = &AF_PRESETS[mode];
    return af_fa_reload_spot_wh(d, (u32)pr->osd_half_w, (u32)pr->osd_half_h, ops, ctx);
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    AFBX_MAGIC, 1u, 0UL, 0UL,
    0x40u, 0x80u, 0xc0u, 0x100u, 0u, AFSPOT_NCHOICES,
    0x140u, 0u, 0u, 0u
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)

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

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    if (base < 0x10000UL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static int camera_runtime_ready(void) {
    if (H.base < 0x10000UL) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000UL) return 0;
    return 1;
}

static int prop_bus_ready(void) {
    if (H.base < 0x10000UL) return 0;
    u64 obs_map = *(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP);
    if (obs_map < 0x10000UL || *(const volatile u64 *)(obs_map + 8UL) == 0UL) return 0;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY1) == 0u ||
        *(const volatile u8 *)(H.base + APPFW_PROP_READY2) == 0u ||
        *(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS) == 0UL) return 0;
    return 1;
}

static int parse_hex(const char *s, u64 *out, const char **end) {
    u64 v = 0UL;
    u32 n = 0u;
    for (;;) {
        char c = s[n];
        u64 d;
        if (c >= '0' && c <= '9') d = (u64)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u64)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u64)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
        n++;
    }
    if (!n) return 0;
    *out = v;
    *end = s + n;
    return 1;
}

static int ends_with(const char *s, u32 n, const char *suf, u32 m) {
    if (m > n) return 0;
    for (u32 i = 0u; i < m; i++) {
        if (s[n - m + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u64 find_sencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) return 0UL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 sc_base = 0UL;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, (long)sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && !sc_base && ends_with(line, ln, s_sc, 14u)) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p++ == '-' && parse_hex(p, &hi, &p) && *p++ == ' ') {
                    if (p[0] == 'r' && p[2] == 'x' && p[4] == ' ') {
                        p += 5;
                        if (parse_hex(p, &foff, &p) && foff == 0UL && hi - lo >= 0x14000UL) {
                            sc_base = lo;
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    sc1(57, fd);
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
        return sc_base;
    }
    return 0UL;
}

struct sc_io {
    alloc_t  alloc;
    free_t   free_;
    xfer_t   xfer;
    ccache_t ccache;
};

static int resolve_sencore(u64 sb, struct sc_io *io) {
    if (sb &&
        prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) &&
        prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) &&
        prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) &&
        prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        io->alloc  = (alloc_t)(sb + LIBSC_ALLOC);
        io->free_  = (free_t)(sb + LIBSC_FREE);
        io->ccache = (ccache_t)(sb + LIBSC_CCACHE);
        io->xfer   = (xfer_t)(sb + LIBSC_XFER);
        return 1;
    }
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0;
    dlsym_t ds = FN(dlsym_t, APPFW_DLSYM);
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    io->alloc  = (alloc_t)ds(0, s_alloc);
    io->free_  = (free_t)ds(0, s_free);
    io->xfer   = (xfer_t)ds(0, s_xfer);
    io->ccache = (ccache_t)ds(0, s_ccache);
    return (io->alloc && io->free_ && io->xfer && io->ccache) ? 1 : 0;
}

struct hw_dma_ctx {
    struct sc_io io;
    u64 phys;
    volatile u8 *buf;
};

static int hw_write_line_verify(void *vctx, u64 cp_addr, const u8 in64[64]) {
    struct hw_dma_ctx *c = (struct hw_dma_ctx *)vctx;
    for (u32 i = 0u; i < 64u; i++) c->buf[i] = in64[i];
    __asm__ volatile("dsb sy" ::: "memory");
    if (c->io.xfer(1u, c->phys, cp_addr, 64u) != 0u) return 0;
    c->io.ccache(1, cp_addr, 64u);

    for (u32 i = 0u; i < 64u; i++) c->buf[0x80u + i] = (u8)(~in64[i]);
    __asm__ volatile("dsb sy" ::: "memory");
    c->io.ccache(0, cp_addr, 64u);
    if (c->io.xfer(0u, cp_addr, c->phys + 0x80UL, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (u32 i = 0u; i < 64u; i++) {
        if (c->buf[0x80u + i] != in64[i]) return 0;
    }
    return 1;
}

static u32 af_apply_hw_ex(u32 mode, u32 custom_wh, u32 bw, u32 bh, u32 retries) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    volatile struct data *d = DATA();
    struct sc_io io;
    if (!resolve_sencore(find_sencore_base(), &io)) return AF_ERR_SENCORE;

    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 r = 0u; r < retries; r++) {
        handle = 0u;
        phys = io.alloc(4096u, &handle);
        if (phys) break;
        if (r + 1u < retries) {
            struct { long sec, nsec; } ts = { 0L, AF_DMM_RETRY_NS };
            sc2(101, (long)&ts, 0L);
        }
    }
    if (!phys || (phys & 0x3fUL) || phys < 0x400000000UL || phys + 4096UL > 0x500000000UL) {
        if (phys) io.free_(handle);
        return AF_ERR_DMM;
    }

    long fd = sc3(56, -100, (long)s_mem, 2 | 0x101000);
    if (fd < 0) {
        io.free_(handle);
        return AF_ERR_DMA_WR;
    }
    u64 lead   = phys & 0xfffUL;
    u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
    long mp = sc6(222, 0, (long)maplen, 3, 1, fd, (long)(phys - lead));
    if ((mp & 0xfffL) != 0 || (u64)mp >= 0xfffffffffffff000UL) {
        sc1(57, fd);
        io.free_(handle);
        return AF_ERR_DMA_WR;
    }

    struct hw_dma_ctx ctx = { io, phys, (volatile u8 *)(mp + (long)lead) };
    int (*p_wr)(void *, u64, const u8[64]) = hw_write_line_verify;
    __asm__ volatile("" : "+r"(p_wr));
    struct af_dma_ops ops = { p_wr };
    u32 err = custom_wh ? af_apply_tx_wh(d, mode, bw, bh, &ops, &ctx)
                        : af_apply_tx(d, mode, &ops, &ctx);

    sc2(215, mp, (long)maplen);
    sc1(57, fd);
    io.free_(handle);
    return err;
}

static u32 af_apply_hw(u32 mode) {
    return af_apply_hw_ex(mode, 0u, 0u, 0u, AF_DMM_RETRIES);
}

/* Strict 0-NVRAM Volatile appFw PRM sync:
 *   1. Writes RAM val (+ shadow for 0x0680/0x08B4; NULL shadow for single-slot 0x2246/0x2247) under PRM lock.
 *   2. Calls ONLY APPFW_PRM_NOTIFY (0x02506218 -> 0x02506054(prm_id, 1)) — NEVER 0x02506FF0 (which enqueues
 *      ExclusionManager/0x02490E18 -> Backup dirty bitmask 0x088540D0 -> NVRAM Backup_write!).
 *   3. Sets bit `prm_id` via ARMv8.0 LL/SC in UI dirty bitmasks 0x07E4D308 & 0x07E4DC70 (`0x126` u64 words)
 *      so Sony's native LiveView HUD icon & AF reticle refresh instantaneously with 0 NVRAM writes! */
__attribute__((noinline))
static void hw_sync_prm_volatile(volatile struct data *d, u32 prm_id, u64 val_off, u64 shadow_off, u32 val) {
    if (!camera_runtime_ready()) return;
    if (!prologue_ok(H.base, APPFW_PRM_LOCK,   G_PRM_LOCK,   6u)) return;
    if (!prologue_ok(H.base, APPFW_PRM_UNLOCK, G_PRM_UNLOCK, 6u)) return;

    u64 lock_guard[4];
    volatile u64 *lg = (volatile u64 *)lock_guard;
    for (u32 i = 0u; i < 4u; i++) lg[i] = 0UL;

    FN(prm_lock_t, APPFW_PRM_LOCK)(lock_guard);
    af_prm_write_pair_u32(
        (volatile u32 *)(H.base + val_off),
        shadow_off ? (volatile u32 *)(H.base + shadow_off) : (volatile u32 *)0,
        val);
    FN(prm_lock_t, APPFW_PRM_UNLOCK)(lock_guard);

    if (prop_bus_ready() && prologue_ok(H.base, APPFW_PRM_NOTIFY, G_PRM_NOTIFY, 2u)) {
        FN(prm_notify_t, APPFW_PRM_NOTIFY)(prm_id);
    }

    u32 word_idx = prm_id >> 6u;
    if (word_idx < 0x126u) {
        u64 bit = 1UL << (prm_id & 63u);
        if (prologue_ok(H.base, APPFW_UIDIRTY_A_FN, G_UIDIRTY_A, 5u)) {
            volatile u64 *m_a = (volatile u64 *)(H.base + APPFW_UIDIRTY_A_OFF) + word_idx;
            (void)__atomic_fetch_or(m_a, bit, __ATOMIC_ACQ_REL);
        }
        if (prologue_ok(H.base, APPFW_UIDIRTY_B_FN, G_UIDIRTY_B, 5u)) {
            volatile u64 *m_b = (volatile u64 *)(H.base + APPFW_UIDIRTY_B_OFF) + word_idx;
            (void)__atomic_fetch_or(m_b, bit, __ATOMIC_ACQ_REL);
        }
    }
    d->prm_sync_cnt++;
}

static u32 hw_read_u32_guarded(u64 getter_off, const u32 *g_words, u64 ram_off, u32 fallback) {
    if (!prologue_ok(H.base, getter_off, g_words, 5u)) return fallback;
    return *(const volatile u32 *)(H.base + ram_off);
}

__attribute__((noinline))
static void hw_fa_read_snap(void *ctx, struct af_fa_state_snap *out) {
    (void)ctx;
    out->ready     = 0u;
    out->cur_fa    = AF_FA_WIDE;
    out->cur_ss    = AF_SS_M;
    out->cur_osd_w = 0u;
    out->cur_osd_h = 0u;

    if (!camera_runtime_ready()) return;
    if (!prologue_ok(H.base, APPFW_GETTER_FA_VAL, G_FA_VAL, 5u) ||
        !prologue_ok(H.base, APPFW_GETTER_SS_VAL, G_SS_VAL, 5u)) {
        return;
    }

    out->cur_fa    = *(const volatile u32 *)(H.base + APPFW_FA_VAL_OFF);
    out->cur_ss    = *(const volatile u32 *)(H.base + APPFW_SS_VAL_OFF);
    out->cur_osd_w = hw_read_u32_guarded(APPFW_GETTER_OSDW_VAL, G_OSDW_VAL, APPFW_OSDW_VAL_OFF, 0u);
    out->cur_osd_h = hw_read_u32_guarded(APPFW_GETTER_OSDH_VAL, G_OSDH_VAL, APPFW_OSDH_VAL_OFF, 0u);

    u32 sysmode = hw_read_u32_guarded(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 2u);
    if (sysmode == 4u) return; /* Playback mode: never send Cetus AF IPC */

    u32 rec_m = hw_read_u32_guarded(APPFW_GETTER_REC_MASTER, G_REC_MASTER, APPFW_REC_MASTER_OFF, 0u);
    u32 rec_p = hw_read_u32_guarded(APPFW_GETTER_REC_PROCAM, G_REC_PROCAM, APPFW_REC_PROCAM_OFF, 0u);
    /* Ver. 2.01 0x048b1778: on rec_status_procam (0x07E54C38), 3 & 4 are Standby; ONLY 1/2 are active REC! */
    if ((rec_m >= 1u && rec_m <= 3u) || rec_p == 1u || rec_p == 2u) return; /* Active Movie REC */

    out->ready = 1u;
}

__attribute__((noinline))
static int hw_fa_set_spot(void *ctx, u32 fa, u32 ss) {
    (void)ctx;
    volatile struct data *d = DATA();
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4022,     G_PID_4022,     6u)) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;

    u32 trk      = hw_read_u32_guarded(APPFW_GETTER_TRK_VAL,    G_TRK_VAL,    APPFW_TRK_VAL_OFF,    4u);
    u32 orient   = hw_read_u32_guarded(APPFW_GETTER_ORIENT_VAL, G_ORIENT_VAL, APPFW_ORIENT_VAL_OFF, 0u);
    u32 zone     = hw_read_u32_guarded(APPFW_GETTER_ZONE_VAL,   G_ZONE_VAL,   APPFW_ZONE_VAL_OFF,   0u);
    u32 spot_x   = hw_read_u32_guarded(APPFW_GETTER_SPOTX_VAL,  G_SPOTX_VAL,  APPFW_SPOTX_VAL_OFF,  0u);
    u32 spot_y   = hw_read_u32_guarded(APPFW_GETTER_SPOTY_VAL,  G_SPOTY_VAL,  APPFW_SPOTY_VAL_OFF,  0u);
    u32 aspect_a = hw_read_u32_guarded(APPFW_GETTER_ASPECT_A,   G_ASPECT_A,   APPFW_ASPECT_A_OFF,   0u);
    u32 aspect_b = hw_read_u32_guarded(APPFW_GETTER_ASPECT_B,   G_ASPECT_B,   APPFW_ASPECT_B_OFF,   0u);

    u32 sub_id = FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    struct af_pid4022_in in;
    if (!af_build_pid4022(&in, sub_id, fa, ss, trk, orient, zone, spot_x, spot_y, aspect_a, aspect_b)) {
        return 0;
    }

    u32 out_err = 0xFFFFFFFFu;
    FN(pid4022_t, APPFW_PID_4022)(&in, &out_err);
    if (out_err != 0u) return 0;

    hw_sync_prm_volatile(d, AF_PRM_FOCUS_AREA, APPFW_FA_VAL_OFF, APPFW_FA_SHADOW_OFF, fa);
    hw_sync_prm_volatile(d, AF_PRM_SPOT_SIZE,  APPFW_SS_VAL_OFF, APPFW_SS_SHADOW_OFF, in.spot_size);
    return 1;
}

__attribute__((noinline))
static void hw_fa_sync_osd_wh(void *ctx, u32 osd_w, u32 osd_h) {
    (void)ctx;
    volatile struct data *d = DATA();
    if (!prologue_ok(H.base, APPFW_GETTER_OSDW_VAL, G_OSDW_VAL, 5u) ||
        !prologue_ok(H.base, APPFW_GETTER_OSDH_VAL, G_OSDH_VAL, 5u)) {
        return;
    }
    /* PRM 0x2246 & 0x2247 are single-slot u32s (0x07EF3998/0x07EF39B8 are 24 B meta structs -> shadow=0!) */
    hw_sync_prm_volatile(d, AF_PRM_OSD_W, APPFW_OSDW_VAL_OFF, 0UL, osd_w);
    hw_sync_prm_volatile(d, AF_PRM_OSD_H, APPFW_OSDH_VAL_OFF, 0UL, osd_h);
}

static void trigger_osd_redraw(void) {
    if (H.base < 0x10000UL) return;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            volatile u32 *dsb = (volatile u32 *)dsb_va;
            u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
            while (cur > 0u && cur <= 3u) {
                if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                    return;
                }
            }
        }
    }
}

static void notify_leaf_sid(void) {
    if (!prop_bus_ready()) return;
    if (prologue_ok(H.base, APPFW_PRM_NOTIFY, G_PRM_NOTIFY, 2u)) {
        FN(prm_notify_t, APPFW_PRM_NOTIFY)(AFSPOT_LEAF_SID);
    }
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0u;

    u64 a  = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[AFSPOT_NLABELS];
    for (u32 i = 0u; i < AFSPOT_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + AFSPOT_LABELS[i].va_a);
        if (!(cur_a == AFSPOT_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (AFSPOT_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + AFSPOT_LABELS[i].va_b);
            if (!(cur_b == AFSPOT_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, AFSPOT_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < AFSPOT_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + AFSPOT_LABELS[i].va_a)) != 4) { code = 5u; break; }
        if (AFSPOT_LABELS[i].va_b) {
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + AFSPOT_LABELS[i].va_b)) != 4) { code = 5u; break; }
        }
    }
    sc1(57, fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (d->label == 0u) d->label = label_init_once();
}

/* =========================================================================
 * Wave 52C Dynamic Cycle-Proof libObj ops[+0x20]/[+0xC8] Live AF Overlay
 * ========================================================================= */

static u64 af_resolve_libobj_base(volatile struct data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    u64 cached = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (cached >= 0x10000UL) return cached;
    if (H.base < 0x10000UL || !prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0UL;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0UL;
    u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 0UL;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 0UL;
    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    return lb;
}

static u64 af_resolve_gfxeng(volatile struct data *d) {
    u64 lb = af_resolve_libobj_base(d);
    if (lb < 0x10000UL) return 0UL;
    if (!prologue_ok(lb, LIBOBJ_GFXENG_INST, G_GFXENG_INST, 4u)) return 0UL;
    if (!prologue_ok(lb, LIBOBJ_DRAIN_WGT, G_DRAIN_WGT, 8u)) return 0UL;
    u64 gx = *(const volatile u64 *)(lb + LIBOBJ_GFXENG_PTR);
    return (gx >= 0x10000UL) ? gx : 0UL;
}

static u32 af_read_top_sid(void) {
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000UL) return 0x4b7u;
    return af_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8UL),
        (const volatile u64 *)(sm + 0x330UL),
        (const volatile u32 *)(sm + 0x348UL));
}

static void af_gfxeng_prepare_full(volatile struct data *d, u32 prev_dirty) {
    u64 gx = af_resolve_gfxeng(d);
    if (!gx) return;
    u64 lb = d->libobj_base;
    if (prev_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310UL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0UL) & 1u) != 0u)) {
        ((af_drain_wgt_t)(lb + LIBOBJ_DRAIN_WGT))((void *)gx);
    }
    *(volatile u8 *)(gx + 0x32aUL) = 0u;
}

static u32 af_gfxeng_was_full_clear(volatile struct data *d) {
    u64 gx = af_resolve_gfxeng(d);
    if (!gx) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9UL));
    if (nslots < 1u || nslots > 8u) return 1u;
    for (u32 i = 0u; i < nslots; i++) {
        if (*(const volatile u8 *)(gx + 0xfcUL + (u64)i * 0x44UL + 2UL) != 0u) return 1u;
    }
    return 0u;
}

static int af_ops_attach(volatile struct data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) != 0u) return 1;
    u64 lb = af_resolve_libobj_base(d);
    if (lb < 0x10000UL) return 0;
    if (!prologue_ok(lb, LIBOBJ_GPERM_FINISH, G_GPERM, 4u)) return 0;
    if (!prologue_ok(lb, LIBOBJ_GFXENG_INST,  G_GFXENG_INST, 4u)) return 0;
    if (!prologue_ok(lb, LIBOBJ_DRAIN_WGT,    G_DRAIN_WGT, 8u)) return 0;
    if (H.e_is_dirty == 0u || H.e_preswap == 0u) return 0;
    u64 ops = *(const volatile u64 *)(lb + LIBOBJ_OPS_PTR);
    if (ops < 0x10000UL) return 0;

    u64 our_dirty   = (u64)&H + (u64)H.e_is_dirty;
    u64 our_preswap = (u64)&H + (u64)H.e_preswap;
    volatile u64 *slot_dirty   = (volatile u64 *)(ops + 0x20UL);
    volatile u64 *slot_preswap = (volatile u64 *)(ops + 0xC8UL);

    u64 cur_d = __atomic_load_n(slot_dirty, __ATOMIC_ACQUIRE);
    u64 cur_p = __atomic_load_n(slot_preswap, __ATOMIC_ACQUIRE);
    if (cur_d < 0x10000UL || cur_p < 0x10000UL) return 0;
    if (cur_d == our_dirty || cur_p == our_preswap) return 0;

    __atomic_store_n(&d->prev_is_dirty, cur_d, __ATOMIC_RELEASE);
    if (!__atomic_compare_exchange_n(slot_dirty, &cur_d, our_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return 0;
    }
    __atomic_store_n(&d->prev_preswap, cur_p, __ATOMIC_RELEASE);
    if (!__atomic_compare_exchange_n(slot_preswap, &cur_p, our_preswap, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u64 tmp = our_dirty;
        (void)__atomic_compare_exchange_n(slot_dirty, &tmp, d->prev_is_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        return 0;
    }
    d->ops_ptr = ops;
    __atomic_store_n(&d->ops_hooked, 1u, __ATOMIC_RELEASE);
    return 1;
}

/* Cycle-proof CAS detach: only clears ops_hooked when BOTH slots cleanly popped off head! */
static void af_ops_detach(volatile struct data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) == 0u) return;
    u64 ops = d->ops_ptr;
    if (ops < 0x10000UL) return;
    u64 our_dirty   = (u64)&H + (u64)H.e_is_dirty;
    u64 our_preswap = (u64)&H + (u64)H.e_preswap;
    volatile u64 *slot_dirty   = (volatile u64 *)(ops + 0x20UL);
    volatile u64 *slot_preswap = (volatile u64 *)(ops + 0xC8UL);
    int ok_p = 0, ok_d = 0;
    if (d->prev_preswap >= 0x10000UL) {
        u64 exp = our_preswap;
        ok_p = __atomic_compare_exchange_n(slot_preswap, &exp, d->prev_preswap, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    if (d->prev_is_dirty >= 0x10000UL) {
        u64 exp = our_dirty;
        ok_d = __atomic_compare_exchange_n(slot_dirty, &exp, d->prev_is_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    if (ok_p && ok_d) {
        __atomic_store_n(&d->ops_hooked, 0u, __ATOMIC_RELEASE);
    }
}

static int af_infra_key_held_ro(u64 cfg_tbl, u32 n_keys, u64 cache_tbl, u32 key_code) {
    if (cfg_tbl < 0x10000UL || cache_tbl < 0x10000UL || n_keys == 0u || n_keys > 2048u) return 0;
    int lo = 0, hi = (int)n_keys - 1;
    while (lo <= hi) {
        int mid = lo + ((hi - lo) >> 1);
        u32 kc = *(const volatile u32 *)(cfg_tbl + (u64)(u32)mid * 0x30UL + 0x08UL);
        if (kc == key_code) {
            u32 st = *(const volatile u32 *)(cache_tbl + (u64)(u32)mid * 0x2CUL + 0x08UL);
            return (((st + 0x80000004u) > 3u) && st == 1u) ? 1 : 0;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

static void af_read_infra_keys_ro(volatile struct data *d, u32 *out_c2, u32 *out_dir) {
    *out_c2 = 0u;
    *out_dir = 0u;
    u64 lb = d->libobj_base;
    if (lb < 0x10000UL) return;
    if (!prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) return;
    u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
    if (inst < 0x10000UL) return;
    u64 cfg    = *(const volatile u64 *)(inst + 0x20UL);
    u32 n_keys = *(const volatile u32 *)(inst + 0x2CUL);
    u64 cache  = *(const volatile u64 *)(inst + 0x38UL);
    if (af_infra_key_held_ro(cfg, n_keys, cache, AF_PHY_KEY_C2) ||
        af_infra_key_held_ro(cfg, n_keys, cache, AF_PHY_KEY_DELETE)) {
        *out_c2 = 1u;
        u32 dm = 0u;
        if (af_infra_key_held_ro(cfg, n_keys, cache, AF_PHY_KEY_LEFT))  dm |= AF_DIR_LEFT;
        if (af_infra_key_held_ro(cfg, n_keys, cache, AF_PHY_KEY_RIGHT)) dm |= AF_DIR_RIGHT;
        if (af_infra_key_held_ro(cfg, n_keys, cache, AF_PHY_KEY_UP))    dm |= AF_DIR_UP;
        if (af_infra_key_held_ro(cfg, n_keys, cache, AF_PHY_KEY_DOWN))  dm |= AF_DIR_DOWN;
        *out_dir = dm;
    }
}

__attribute__((noinline))
static void af_commit_custom_resize_hw(volatile struct data *d) {
    u32 mode = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (mode == 0u || mode >= AFSPOT_NCHOICES) return;
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    u32 w = af_clamp_u32(__atomic_load_n(&d->osd_half_w, __ATOMIC_RELAXED), AF_RESIZE_W_MIN, AF_RESIZE_W_MAX);
    u32 h = af_clamp_u32(__atomic_load_n(&d->osd_half_h, __ATOMIC_RELAXED), AF_RESIZE_H_MIN, AF_RESIZE_H_MAX);
    u32 err = af_apply_hw_ex(mode, 1u, w, h, 2u);
    if (err == AF_ERR_OK) {
        struct af_fa_ops fa_ops;
        void (*p_read)(void *, struct af_fa_state_snap *) = hw_fa_read_snap;
        int  (*p_set)(void *, u32, u32)                   = hw_fa_set_spot;
        void (*p_osd)(void *, u32, u32)                   = hw_fa_sync_osd_wh;
        __asm__ volatile("" : "+r"(p_read), "+r"(p_set), "+r"(p_osd));
        fa_ops.read_snap   = p_read;
        fa_ops.set_fa_spot = p_set;
        fa_ops.sync_osd_wh = p_osd;
        (void)af_fa_reload_spot_wh(d, w, h, &fa_ops, (void *)0);
        d->resize_commits++;
        char msg[44];
        af_fmt_custom_toast(msg, w, h);
        if (ux_post_toast(H.base, UX_SRC_AFSPOT, UX_PRIO_ACTION, UX_ACCENT_GOLD,
                          AF_TOAST_MS_OK, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
            d->toast_sent++;
        }
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}

__attribute__((used, noinline))
u32 af_hook_is_dirty(void) {
    volatile struct data *d = DATA();
    u64 prev_fn = __atomic_load_n(&d->prev_is_dirty, __ATOMIC_ACQUIRE);
    if (prev_fn < 0x10000UL && d->libobj_base >= 0x10000UL) prev_fn = d->libobj_base + LIBOBJ_IS_DIRTY;
    u32 prev = (prev_fn >= 0x10000UL) ? ((af_is_dirty_t)prev_fn)() : 0u;

    u32 mode = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (mode == 0u && !d->was_drawn && d->clear_ticks == 0u) return prev;

    u32 sm   = hw_read_u32_guarded(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 0u);
    u32 sid  = af_read_top_sid();
    u32 fa   = hw_read_u32_guarded(APPFW_GETTER_FA_VAL, G_FA_VAL, APPFW_FA_VAL_OFF, AF_FA_WIDE);
    u32 active = af_should_draw_bracket(mode, sm, sid, fa);

    if (!active) {
        d->prev_c2 = 0u;
        d->prev_dir_mask = 0u;
        d->resize_dirty = 0u;
        if (d->was_drawn) {
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        }
        if (d->clear_ticks > 0u) {
            af_gfxeng_prepare_full(d, prev);
            return 1u;
        }
        return prev;
    }

    u32 c2_held = 0u, dir_mask = 0u;
    af_read_infra_keys_ro(d, &c2_held, &dir_mask);
    u32 rsz_ev = af_resize_step_keys(d, c2_held, dir_mask);
    if (rsz_ev == AF_RSZ_COMMIT) {
        af_commit_custom_resize_hw(d);
    }

    u32 sx = af_clamp_spot_x(hw_read_u32_guarded(APPFW_GETTER_SPOTX_VAL, G_SPOTX_VAL, APPFW_SPOTX_VAL_OFF, 320u));
    u32 sy = af_clamp_spot_y(hw_read_u32_guarded(APPFW_GETTER_SPOTY_VAL, G_SPOTY_VAL, APPFW_SPOTY_VAL_OFF, 240u));
    u32 lk = (hw_read_u32_guarded(APPFW_GETTER_AF_LOCK, G_AF_LOCK, APPFW_AF_LOCK_OFF, 0u) != 0u) ? 1u : 0u;
    u32 cur_w = __atomic_load_n(&d->osd_half_w, __ATOMIC_RELAXED);
    u32 cur_h = __atomic_load_n(&d->osd_half_h, __ATOMIC_RELAXED);
    u32 sig = (mode << 24u) | (lk << 23u) | ((c2_held & 1u) << 22u) | ((d->custom_resized & 1u) << 21u) |
              ((sx & 0x3FFu) << 10u) | (sy & 0x3FFu);
    u32 wh_sig = ((cur_w & 0xFFFFu) << 16u) | (cur_h & 0xFFFFu);

    if (rsz_ev != AF_RSZ_NONE || d->clear_ticks > 0u || sig != d->drawn_sig || wh_sig != d->drawn_wh || prev != 0u) {
        af_gfxeng_prepare_full(d, prev);
        return 1u;
    }
    return prev;
}

__attribute__((used, noinline))
void af_hook_preswap(void) {
    volatile struct data *d = DATA();
    if (d->clear_ticks > 0u) d->clear_ticks--;

    u32 mode = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (mode == 0u) {
        d->was_drawn = 0u;
        d->drawn_sig = 0u;
        d->drawn_wh  = 0u;
        goto chain_prev;
    }

    u32 sm  = hw_read_u32_guarded(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 0u);
    u32 sid = af_read_top_sid();
    u32 fa  = hw_read_u32_guarded(APPFW_GETTER_FA_VAL, G_FA_VAL, APPFW_FA_VAL_OFF, AF_FA_WIDE);
    if (!af_should_draw_bracket(mode, sm, sid, fa)) {
        d->was_drawn = 0u;
        d->drawn_sig = 0u;
        d->drawn_wh  = 0u;
        goto chain_prev;
    }

    u64 lb = d->libobj_base;
    if (lb < 0x10000UL) goto chain_prev;
    u64 fbrm  = *(const volatile u64 *)(lb + LIBOBJ_FBRM_PTR);
    u64 fimpl = (fbrm  >= 0x10000UL) ? *(const volatile u64 *)(fbrm  + 0x08UL) : 0UL;
    u64 slot  = (fimpl >= 0x10000UL) ? *(const volatile u64 *)(fimpl + 0x70UL) : 0UL;
    u64 bmp   = (slot  >= 0x10000UL) ? *(const volatile u64 *)(slot  + 0x00UL) : 0UL;
    u64 desc  = (bmp   >= 0x10000UL) ? *(const volatile u64 *)(bmp   + 0x08UL) : 0UL;
    u64 virt  = (bmp   >= 0x10000UL) ? *(const volatile u64 *)(bmp   + 0x10UL) : 0UL;
    if (desc < 0x10000UL || virt < 0x10000UL) goto chain_prev;
    if (*(const volatile u32 *)(desc + 0x00UL) != AF_LIBOBJ_BMP_MAGIC) goto chain_prev;
    u32 bmp_w = *(const volatile u16 *)(desc + 0x08UL);
    u32 bmp_h = *(const volatile u16 *)(desc + 0x0aUL);
    u32 rowpx = *(const volatile u16 *)(desc + 0x18UL);
    u32 fmt   = *(const volatile u32 *)(desc + 0x1cUL);
    if (bmp_w < 320u || bmp_w > 1920u || bmp_h < 240u || bmp_h > 1280u ||
        rowpx < bmp_w || rowpx > 2048u || (fmt != 1u && fmt != 2u)) goto chain_prev;

    if (!af_gfxeng_was_full_clear(d)) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        trigger_osd_redraw();
        goto chain_prev;
    }

    ((af_gperm_finish_t)(lb + LIBOBJ_GPERM_FINISH))();
    u32 sx = af_clamp_spot_x(hw_read_u32_guarded(APPFW_GETTER_SPOTX_VAL, G_SPOTX_VAL, APPFW_SPOTX_VAL_OFF, 320u));
    u32 sy = af_clamp_spot_y(hw_read_u32_guarded(APPFW_GETTER_SPOTY_VAL, G_SPOTY_VAL, APPFW_SPOTY_VAL_OFF, 240u));
    u32 lk = (hw_read_u32_guarded(APPFW_GETTER_AF_LOCK, G_AF_LOCK, APPFW_AF_LOCK_OFF, 0u) != 0u) ? 1u : 0u;
    u32 cur_w = __atomic_load_n(&d->osd_half_w, __ATOMIC_RELAXED);
    u32 cur_h = __atomic_load_n(&d->osd_half_h, __ATOMIC_RELAXED);
    u32 rsz   = d->prev_c2 ? 1u : 0u;
    u32 cust  = d->custom_resized ? 1u : 0u;
    af_draw_bracket_offbitmap_ex((void *)virt, bmp_w, bmp_h, rowpx, fmt, mode, sx, sy, lk,
                                 cur_w, cur_h, cust, rsz);
    __asm__ volatile("dsb sy" ::: "memory");

    d->drawn_sig = (mode << 24u) | (lk << 23u) | (rsz << 22u) | (cust << 21u) |
                   ((sx & 0x3FFu) << 10u) | (sy & 0x3FFu);
    d->drawn_wh  = ((cur_w & 0xFFFFu) << 16u) | (cur_h & 0xFFFFu);
    d->was_drawn = 1u;
    d->frames_drawn++;

chain_prev:
    {
        u64 prev_fn = __atomic_load_n(&d->prev_preswap, __ATOMIC_ACQUIRE);
        if (prev_fn < 0x10000UL && d->libobj_base >= 0x10000UL) prev_fn = d->libobj_base + LIBOBJ_PRESWAP;
        if (prev_fn >= 0x10000UL) ((af_preswap_t)prev_fn)();
    }
}

__attribute__((section(".text.1avail"), used))
u32 af_avail(void) {
    ensure_labels();
    return 0u; /* Sony inhibit ABI: 0=enabled, 1=greyed out */
}

__attribute__((section(".text.2get"), used))
u32 af_get(void) {
    ensure_labels();
    volatile struct data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= AFSPOT_NCHOICES) return st - 1u;
    u32 m = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (m >= AFSPOT_NCHOICES) m = 0u;
    return m;
}

__attribute__((section(".text.3set"), used))
u32 af_set(u32 raw) {
    volatile struct data *d = DATA();
    if (raw < AFSPOT_NCHOICES) __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    return 1u;
}

__attribute__((section(".text.4commit"), used))
u32 af_commit(u32 alias) {
    ensure_labels();
    volatile struct data *d = DATA();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last = alias;

    u32 m = af_mode_from_alias(alias);
    if (m >= AFSPOT_NCHOICES) {
        d->err = AF_ERR_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        d->err = AF_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    u32 err = af_apply_hw(m);
    if (err != AF_ERR_OK) {
        __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        d->err = err;
        d->fail_cnt++;
        static const char s_err[] = "AF SPOT \xc2\xb7 CP DMA ERROR";
        if (ux_post_toast(H.base, UX_SRC_AFSPOT, UX_PRIO_WARN, UX_ACCENT_WARN, 3200u, UX_TF_REPLACE_SRC, s_err)) {
            d->toast_sent++;
            trigger_osd_redraw();
        }
        return 0u;
    }

    /* Native vertical integration: pure-RAM Focus Area auto-switch/restore + immediate OSD reticle snap! */
    struct af_fa_ops fa_ops;
    void (*p_read)(void *, struct af_fa_state_snap *) = hw_fa_read_snap;
    int  (*p_set)(void *, u32, u32)                   = hw_fa_set_spot;
    void (*p_osd)(void *, u32, u32)                   = hw_fa_sync_osd_wh;
    __asm__ volatile("" : "+r"(p_read), "+r"(p_set), "+r"(p_osd));
    fa_ops.read_snap   = p_read;
    fa_ops.set_fa_spot = p_set;
    fa_ops.sync_osd_wh = p_osd;
    u32 fa_res = af_fa_on_select(d, m, &fa_ops, (void *)0);
    if (m != 0u) {
        (void)af_ops_attach(d);
        d->drawn_sig = 0u;
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    } else {
        d->drawn_sig = 0u;
        if (d->was_drawn && d->clear_ticks < 2u) d->clear_ticks = 2u;
        if (!d->was_drawn) af_ops_detach(d);
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    d->err = AF_ERR_OK;

    u32 prio = (m != 0u && (fa_res == AF_FA_RES_DEFERRED || fa_res == AF_FA_RES_IPC_FAIL))
        ? UX_PRIO_WARN : UX_PRIO_ACTION;
    if (ux_post_toast(H.base, UX_SRC_AFSPOT, prio, af_toast_accent_ex(m, fa_res),
                      af_toast_dur_ms(m, fa_res), UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG,
                      af_toast_text_ex(m, fa_res))) {
        d->toast_sent++;
    }
    trigger_osd_redraw();
    notify_leaf_sid();
    return 1u;
}

__attribute__((section(".text.5cond"), used))
u32 af_cond(void) {
    ensure_labels();
    return 1u;
}

__attribute__((section(".text.6putback"), used))
void af_putback(void) {
    volatile struct data *d = DATA();
    d->putback_cnt++;
    u32 was_mode = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    __atomic_store_n(&d->osd_active, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->cur_mode,   0u, __ATOMIC_RELEASE);
    d->custom_resized = 0u;
    d->resize_dirty   = 0u;
    d->prev_c2        = 0u;
    d->prev_dir_mask  = 0u;
    d->drawn_sig = 0u;
    d->drawn_wh  = 0u;
    if (d->was_drawn && d->clear_ticks < 2u) d->clear_ticks = 2u;
    af_ops_detach(d);
    if (d->saved_fa_valid == 0u && was_mode == 0u && d->ok_cnt == 0u) return;
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    if (was_mode != 0u) {
        (void)af_apply_hw(0u);
    }
    if (d->saved_fa_valid != 0u) {
        struct af_fa_ops fa_ops;
    void (*p_read)(void *, struct af_fa_state_snap *) = hw_fa_read_snap;
    int  (*p_set)(void *, u32, u32)                   = hw_fa_set_spot;
    void (*p_osd)(void *, u32, u32)                   = hw_fa_sync_osd_wh;
    __asm__ volatile("" : "+r"(p_read), "+r"(p_set), "+r"(p_osd));
    fa_ops.read_snap   = p_read;
    fa_ops.set_fa_spot = p_set;
    fa_ops.sync_osd_wh = p_osd;
        (void)af_fa_on_restore(d, &fa_ops, (void *)0);
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    trigger_osd_redraw();
}
#endif /* HOST_TEST */
