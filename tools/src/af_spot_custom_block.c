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
    u32 pad[2];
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

    if (orig_fa != AF_FA_SPOT && af_fa_can_send_pid4022(orig_fa)) {
        u32 rs = (orig_ss <= AF_SS_L) ? orig_ss : AF_SS_M;
        if (ops->set_fa_spot(ctx, orig_fa, rs)) {
            d->fa_restored_cnt++;
            return AF_FA_RES_RESTORED;
        }
        return AF_FA_RES_IPC_FAIL;
    }
    return AF_FA_RES_UNCHANGED;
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

    u32 res = AF_FA_RES_UNCHANGED;
    if (sn.cur_fa != AF_FA_SPOT) {
        if (ops->set_fa_spot(ctx, AF_FA_SPOT, AF_SS_M)) {
            d->fa_switched_cnt++;
            res = AF_FA_RES_SWITCHED;
        } else {
            return AF_FA_RES_IPC_FAIL;
        }
    }

    const struct af_preset *pr = &AF_PRESETS[mode];
    ops->sync_osd_wh(ctx, (u32)pr->osd_half_w * 2u, (u32)pr->osd_half_h * 2u);
    return res;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    AFBX_MAGIC, 1u, 0UL, 0UL,
    0x40u, 0x80u, 0xc0u, 0x100u, 0u, AFSPOT_NCHOICES,
    0x140u, 0u, { 0u, 0u }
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

static u32 af_apply_hw(u32 mode) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    volatile struct data *d = DATA();
    struct sc_io io;
    if (!resolve_sencore(find_sencore_base(), &io)) return AF_ERR_SENCORE;

    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 r = 0u; r < AF_DMM_RETRIES; r++) {
        handle = 0u;
        phys = io.alloc(4096u, &handle);
        if (phys) break;
        struct { long sec, nsec; } ts = { 0L, AF_DMM_RETRY_NS };
        sc2(101, (long)&ts, 0L);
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
    struct af_dma_ops ops = { hw_write_line_verify };
    u32 err = af_apply_tx(d, mode, &ops, &ctx);

    sc2(215, mp, (long)maplen);
    sc1(57, fd);
    io.free_(handle);
    return err;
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
    if ((rec_m >= 1u && rec_m <= 3u) || (rec_p >= 1u && rec_p <= 3u)) return; /* Active Movie REC */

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
    __atomic_store_n(&d->osd_active, 0u, __ATOMIC_RELEASE);
    if (d->cur_mode == 0u && d->saved_fa_valid == 0u) return;
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    if (d->cur_mode != 0u) {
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
