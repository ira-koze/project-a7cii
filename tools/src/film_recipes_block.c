/*
 * film_recipes_block.c — Wave 15 Track 2: True One-Click Film Recipes (`film_recipes_c2_v1`)
 *                        Freestanding PIC AArch64 runtime block (Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Menu Placement:
 *   - Unified Hub: MENU > Tab 0 (My Menu) > Cinema Lab > Film Recipes
 *                  AND Cinema Lab Popup (cid=0x008, Custom Key / Fn / Main 2)
 *   - Native Slot: Dead en9=0 donor leaf 0x05a534f0 (didx=0x42f, grp=1058, sid=0x07f2,
 *                  scr0=0x02e1 ENTER-to-commit, scr1=0x00d4 Live View quick picker,
 *                  10 native iconless rows 3244..3253 @ 0x05a02a60..0x05a0318f).
 *   - Custom Key : Exclusive dead event donor 0x05a04720 (0x021600c3/0x021600c4,
 *                  rebound in 0x7603030 from 401 -> 1058) + T0/G13 slot #3 (0x3e52760,
 *                  0x19a -> 0x42f, 0 group count bumps, 0 peer collisions!).
 *
 * Strictly 100% Volatile RAM-Only Safety Invariants:
 *   - ZERO NVRAM / Backup_write / 0x02cfXXXX / NAND writes.
 *   - ZERO calls to blacklisted Sony NVRAM writers (0x36830a8, 0x250bb00, 0x26191e4,
 *     0x2619264, 0x2619404, 0x26199c8, 0x2619a3c, 0x2619ab0, 0x2619370, 0x1c00a04, 0x25704fc).
 *   - ZERO appFw.so RX cave bytes.
 *   - ZERO ARMv8.1 LSE instructions (Cortex-A53 ARMv8.0-A LL/SC only).
 *   - ZERO .data/.bss/.got/.rela, ZERO ADRP instructions.
 *   - Lock-free, syscall-free rec_get() (0 svc, 0 bl/blr).
 *   - Missing-peer resilience: safely skips Film Roll, Stills FX, or XPAN if absent;
 *     gracefully skips Stills-only FX/XPAN when in Movie mode (sysmode == 3).
 *   - Snapshot on first activation (0 -> N); atomic full restore on 0: Off (Restore).
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               s64;
#else
typedef unsigned long long u64;
typedef long long          s64;
#endif
typedef unsigned int       u32;
typedef int                s32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef u32   (*peer_commit_t)(u32 alias);

struct rec_ipc_402f_in {
    u32 seq_hdr;    /* 0 */
    u32 cl_val;     /* 0..18 (16=OFF, 17=FL2, 18=FL3) */
    u32 base_look;  /* 0..9 */
};
typedef void (*rec_ipc_402f_fn_t)(const struct rec_ipc_402f_in *in, u32 *out_err);

/* Exact 0x5c-byte request struct for appFw 0x34cce88 (PID 0x4006 SET_WB_MODE -> cpapp 0x00354910).
 * Verified against appFw 0x3471144..0x34711a4 and 0x3542c74..0x3542d98 (0 NVRAM writes!). */
struct rec_ipc_4006_in {
    u32 seq_hdr;         /* +0x00: 0 */
    u32 wb_mode;         /* +0x04: standard WB mode 0..11 */
    s32 wb_ab;           /* +0x08: A-B in milli-units [-7000..+7000] */
    s32 wb_gm;           /* +0x0c: G-M in milli-units [-7000..+7000] */
    u32 kelvin;          /* +0x10: color temp in K (e.g. 5500) */
    u32 awb_prio;        /* +0x14: AWB priority (0=Std, 1=Amb, 2=White) */
    u8  custom_flag;     /* +0x18: 0 -> takes standard WB path @ 0x3542d44 */
    u8  pad19[3];
    u32 custom_slot;     /* +0x1c: 0 */
    u8  custom_data[48]; /* +0x20..+0x4f: 0 */
    u32 pad50;           /* +0x50: 0 */
    u32 pad54;           /* +0x54: 0 */
    u32 custom_valid;    /* +0x58: 0 */
};
typedef void (*rec_ipc_4006_fn_t)(const struct rec_ipc_4006_in *in, u32 *out_err);
_Static_assert(sizeof(struct rec_ipc_4006_in) == 0x5cu, "rec_ipc_4006_in must be 0x5c bytes");

struct rec_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[16];
};

struct film_recipe_spec {
    u8   roll;         /* Film Roll target: 0=Stock, 1=Fuji/Ricoh, 2=Kodak/Cine */
    u8   cl_val;       /* Creative Look (0x066b): 4=VV2, 5=FL, 6=IN, 7=SH, 17=FL2, 18=FL3 */
    u8   sfx_mode;     /* Stills FX target (0..6, Stills-only) */
    u8   xpan_mode;    /* XPAN Pano Crop target (0..2, Stills-only) */
    u8   wb_mode_ov;   /* 0xFF=preserve user WB mode; 11=Color Temp (Tungsten 3200K for 800T!) */
    u8   pad_spec;
    u16  wb_kelvin;    /* 0=preserve; 2500..9900 K (3200K for CineStill 800T!) */
    s32  wb_ab;        /* WB Shift A-B (0x0fcb): [-7000..+7000], step 500 (+A / -B) */
    s32  wb_gm;        /* WB Shift G-M (0x0fce): [-7000..+7000], step 250 (+G / -M) */
    u32  accent;       /* UXMB toast accent: 0=GOLD, 1=TEAL, 2=CYAN, 3=WARN, 4=SLATE */
    char toast[36];    /* Unified 60 fps Cinema OSD toast banner */
};

#ifndef REC_INLINE_HOST_POOL
#include "film_recipes_pool.h"
#endif
#include "ux_toast_bus.h"
#include "natv_card_bus.h"

/* ------------------------------------------------------------------ 64-Byte Level 37 PIC Header */

struct hdr {
    u32 magic, version;        /* +0x00: REC_MAGIC ('FRCP'), +0x04: 1 */
    u64 base;                  /* +0x08: appFw.so load base (filled by Level 37 readcheck.c) */
    u64 data;                  /* +0x10: 4 KB RW anonymous data page (filled by Level 37 readcheck.c) */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows; /* +0x18..+0x2f */
    u32 e_cond, pad[3];        /* +0x30..+0x3f */
};

_Static_assert(sizeof(u64) == 8u, "u64 must be 8 bytes");
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/* ------------------------------------------------------------------ 4 KB Volatile RAM State */

/*
 * First 6 u32 words match readcheck.c Level 36/37/38 summary printer verbatim:
 *   dw[0..5]:  staged, gets, commits, last, label, label_id
 * Extended Level 36 telemetry (-DPB_DATA_WORDS=24):
 *   dw[6..23]: err, last_sm, last_alias, last_target, ok_cnt, fail_cnt,
 *              active_recipe, snap_valid, snap_wb_mode, snap_ab, snap_gm,
 *              cur_ab, cur_gm, peer_mask, busy, busy_skip, toast_sent, wb_skipped
 */
struct data {
    /* dw[0..5] */
    volatile u32 staged;
    volatile u32 gets;
    volatile u32 commits;
    volatile u32 last;
    volatile u32 label;
    volatile u32 label_id;

    /* dw[6..23] */
    volatile u32 err;
    volatile u32 last_sm;
    volatile u32 last_alias;
    volatile u32 last_target;
    volatile u32 ok_cnt;
    volatile u32 fail_cnt;
    volatile u32 active_recipe;
    volatile u32 snap_valid;
    volatile u32 snap_wb_mode;
    volatile s32 snap_ab;
    volatile s32 snap_gm;
    volatile s32 cur_ab;
    volatile s32 cur_gm;
    volatile u32 peer_mask;    /* bit0=film_rolls, bit1=stills_fx, bit2=xpan_stills, bit3=CL, bit4=WB */
    volatile u32 busy;
    volatile u32 busy_skip;
    volatile u32 toast_sent;
    volatile u32 wb_skipped;

    /* Pre-recipe snapshot (never persisted to NVRAM) */
    u32 snap_roll;
    u32 snap_cl;
    u32 snap_cl_valid;
    u32 snap_wb_valid;
    u32 snap_sfx;
    u32 snap_xpan;
    u32 snap_roll_valid;
    u32 snap_sfx_valid;
    u32 snap_xpan_valid;

    /* Wave 15.3 live Cetus IPC & Log telemetry (volatile RAM only) */
    volatile u32 ipc_402f_calls;
    volatile u32 ipc_4006_calls;
    volatile u32 last_log_on;

    /* Wave 24 CineStill 800T Tungsten 3200K WB Mode/Kelvin volatile snapshot & state (0 NVRAM!) */
    u32          snap_kelvin;
    u32          snap_kelvin_valid;
    u32          snap_wb_mode_raw; /* Original WB mode even if Custom 13..15 */
    u32          wb_overridden;    /* 1 while active recipe overrode WB mode/Kelvin (e.g. 800T 3200K) */
    volatile u32 cur_wb_mode;
    volatile u32 cur_kelvin;

    /* libObj mktext RecordPtr slots (2 x u64 per label) */
    u64 rec[2u * REC_NLABELS];
};

_Static_assert(__builtin_offsetof(struct data, staged)        == 0x00u, "dw[0]");
_Static_assert(__builtin_offsetof(struct data, gets)          == 0x04u, "dw[1]");
_Static_assert(__builtin_offsetof(struct data, commits)       == 0x08u, "dw[2]");
_Static_assert(__builtin_offsetof(struct data, last)          == 0x0cu, "dw[3]");
_Static_assert(__builtin_offsetof(struct data, label)         == 0x10u, "dw[4]");
_Static_assert(__builtin_offsetof(struct data, label_id)      == 0x14u, "dw[5]");
_Static_assert(__builtin_offsetof(struct data, err)           == 0x18u, "dw[6]");
_Static_assert(__builtin_offsetof(struct data, active_recipe) == 0x30u, "dw[12]");
_Static_assert(__builtin_offsetof(struct data, snap_valid)    == 0x34u, "dw[13]");
_Static_assert(__builtin_offsetof(struct data, peer_mask)     == 0x4cu, "dw[19]");
_Static_assert(__builtin_offsetof(struct data, busy)          == 0x50u, "dw[20]");
_Static_assert(__builtin_offsetof(struct data, wb_skipped)    == 0x5cu, "dw[23]");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit inside 4KB RW page");

/* Mirror of xpan_stills_block.c volatile toast/watch offsets (verified against Wave 14/15 xpan_stills_block.c) */
struct xpan_toast_view {
    u32 dw[18];                 /* 0x00..0x47 */
    u32 osd_fields[10];         /* 0x48..0x6f */
    u32 toast_watch_init;       /* 0x70 */
    u32 toast_pending;          /* 0x74 */
    u32 toast_active;           /* 0x78 */
    u32 had_toast_drawn;        /* 0x7c */
    u32 toast_accent;           /* 0x80 */
    u32 toast_dur_ms;           /* 0x84 */
    u32 toast_draws;            /* 0x88 */
    u32 toast_triggers;         /* 0x8c */
    u64 toast_start_ms;         /* 0x90 */
    u64 synth_clock_ms;         /* 0x98 */
    char toast_text[36];        /* 0xa0..0xc3 */
    u32 watch_xpan_mode;        /* 0xc4 */
    u32 watch_xpan_badmode;     /* 0xc8 */
    u32 watch_cl_val;           /* 0xcc */
    u32 watch_og_ok;            /* 0xd0 */
    u32 watch_og_fail;          /* 0xd4 */
    u32 watch_film_ok;          /* 0xd8 */
    u32 watch_dsq_ok;           /* 0xdc */
    u32 watch_sfx_commits;      /* 0xe0 */
    u32 watch_sfx_dexp;         /* 0xe4 */
    u32 badmode_seq;            /* 0xe8 */
    u32 watch_xpan_ok;          /* 0xec */
};

_Static_assert(__builtin_offsetof(struct xpan_toast_view, toast_watch_init)  == 0x70u, "xpan toast_watch_init");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, toast_pending)     == 0x74u, "xpan toast_pending");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, toast_accent)      == 0x80u, "xpan toast_accent");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, toast_text)        == 0xa0u, "xpan toast_text");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, watch_xpan_mode)   == 0xc4u, "xpan watch_xpan_mode");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, watch_cl_val)      == 0xccu, "xpan watch_cl_val");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, watch_film_ok)     == 0xd8u, "xpan watch_film_ok");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, watch_sfx_commits) == 0xe0u, "xpan watch_sfx_commits");
_Static_assert(__builtin_offsetof(struct xpan_toast_view, watch_xpan_ok)     == 0xecu, "xpan watch_xpan_ok");

#define REC_NCHOICES          10u
#define REC_NONE              99u

#define REC_ERR_OK            0u
#define REC_ERR_BADMODE       1u
#define REC_ERR_BADARG        2u
#define REC_ERR_RECORDING     3u
#define REC_ERR_PEER_FAIL     4u

#define REC_WB_MIN            (-7000)
#define REC_WB_MAX            (7000)
#define REC_WB_AB_STEP        500
#define REC_WB_GM_STEP        250
#define REC_WB_STD_MAX        11u
#define REC_WB_MODE_CTEMP     11u
#define REC_WB_MODE_KEEP      0xFFu
#define REC_WB_SLOT_STRIDE    0x60UL
#define REC_WB_KELVIN_MIN     2500u
#define REC_WB_KELVIN_MAX     9900u

#define REC_PROP_WB_MODE      0x0665u
#define REC_PROP_CL           0x066bu
#define REC_PROP_WB_AB        0x0fcbu
#define REC_PROP_WB_GM        0x0fceu
#define REC_PROP_WB_KELVIN    0x0fd1u

#define REC_ACCENT_GOLD       UX_ACCENT_GOLD
#define REC_ACCENT_TEAL       UX_ACCENT_TEAL
#define REC_ACCENT_CYAN       UX_ACCENT_CYAN
#define REC_ACCENT_WARN       UX_ACCENT_WARN
#define REC_ACCENT_SLATE      UX_ACCENT_SLATE
#define REC_TOAST_MS          1500u
#define REC_TOAST_WARN_MS     3000u

/* Curated 10-row Film Recipe Matrix (Index 0 = Off/Restore; Indices 1..9 = Curated Recipes) */
static const struct film_recipe_spec REC_TABLE[REC_NCHOICES] = {
    /* 0: Off (Restore) — values unused; restores exact pre-recipe volatile snapshot */
    { 0u,  0u, 0u, 0u, REC_WB_MODE_KEEP,  0u,    0u,     0,     0, UX_ACCENT_SLATE, "RECIPE * OFF (RESTORED)" },
    /* 1: Leica Chrome Street — Roll 1 Fuji Classic Chrome (VV2=4), A1.0 G0.5, 35mm Fine, 3:2 */
    { 1u,  4u, 1u, 0u, REC_WB_MODE_KEEP,  0u,    0u,  1000,   500, UX_ACCENT_GOLD,  "RECIPE * LEICA CHROME" },
    /* 2: Kodak Portra 400 — Roll 2 Portra 400 (VV2=4), A1.5 M0.5, 35mm Fine, 3:2 */
    { 2u,  4u, 1u, 0u, REC_WB_MODE_KEEP,  0u,    0u,  1500,  -500, UX_ACCENT_GOLD,  "RECIPE * KODAK PORTRA 400" },
    /* 3: CineStill 800T Night — Roll 2 CineStill 800T (FL3=18), Color Temp 3200K + B1.5 G0.5, 800T+Hal, 3:2 */
    { 2u, 18u, 3u, 0u, REC_WB_MODE_CTEMP, 0u, 3200u, -1500,   500, UX_ACCENT_GOLD,  "RECIPE * CINESTILL 800T 3200K" },
    /* 4: XPAN Classic Neg — Roll 1 Classic Neg (FL=5), A0.5 G0.75, 35mm Classic, 65:24 XPAN */
    { 1u,  5u, 2u, 1u, REC_WB_MODE_KEEP,  0u,    0u,   500,   750, UX_ACCENT_GOLD,  "RECIPE * XPAN CLASSIC NEG" },
    /* 5: Kodachrome 64 — Roll 2 Kodachrome 64 (FL2=17), A2.0 M0.25, 35mm Classic, 3:2 */
    { 2u, 17u, 2u, 0u, REC_WB_MODE_KEEP,  0u,    0u,  2000,  -250, UX_ACCENT_GOLD,  "RECIPE * KODACHROME 64" },
    /* 6: Velvia 50 Landscape — Roll 1 Velvia 50 (IN=6), A0.5 M0.5, Off crisp, 2.35:1 Scope */
    { 1u,  6u, 0u, 2u, REC_WB_MODE_KEEP,  0u,    0u,   500,  -500, UX_ACCENT_TEAL,  "RECIPE * VELVIA 50 SCOPE" },
    /* 7: Aerocolor 2460 — Roll 2 Aerocolor 2460 (SH=7), A1.0 M0.75, 35mm Fine, 3:2 */
    { 2u,  7u, 1u, 0u, REC_WB_MODE_KEEP,  0u,    0u,  1000,  -750, UX_ACCENT_GOLD,  "RECIPE * AEROCOLOR 2460" },
    /* 8: Ricoh Positive Street — Roll 1 Ricoh Positive (SH=7), A1.0 M0.25, 35mm Fine, 3:2 */
    { 1u,  7u, 1u, 0u, REC_WB_MODE_KEEP,  0u,    0u,  1000,  -250, UX_ACCENT_TEAL,  "RECIPE * RICOH POSITIVE" },
    /* 9: Kodak Gold 200 Summer — Roll 2 Kodak Gold 200 (FL=5), A2.0 G0.25, 35mm Classic, 3:2 */
    { 2u,  5u, 2u, 0u, REC_WB_MODE_KEEP,  0u,    0u,  2000,   250, UX_ACCENT_GOLD,  "RECIPE * KODAK GOLD 200" },
};

static const u32 PEER_FR_ALIASES[3]   = { 1534u, 1535u, 1536u };
static const u32 PEER_SFX_ALIASES[7]  = { 1034u, 1035u, 1525u, 1526u, 1527u, 1528u, 1529u };
static const u32 PEER_XPAN_ALIASES[3] = { 1531u, 1532u, 1533u };
static const char REC_SHORT_NAMES[REC_NCHOICES][18] = {
    "",
    "LEICA CHROME",
    "KODAK PORTRA",
    "CINESTILL 800T",
    "XPAN CLASSIC",
    "KODACHROME 64",
    "VELVIA 50",
    "AEROCOLOR 2460",
    "RICOH POSITIVE",
    "KODAK GOLD 200",
};

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct hdr H = {
    REC_MAGIC, 1u, 0UL, 0UL, 0x40u, 0u, 0u, 0u, 0u, REC_NCHOICES, 0u, { 0u, 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")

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
#else
extern struct data g_host_data;
#define DATA() (&g_host_data)
#define DMB_ISH() do {} while (0)

extern u32  host_sysmode(void);
extern u32  host_rec_status(void);
extern u32  host_label_init(void);
extern int  host_peer_roll_get(u32 *out_roll, u32 *out_ok_cnt);
extern u32  host_peer_roll_commit(u32 alias);
extern int  host_peer_sfx_get(u32 *out_sfx, u32 *out_commits);
extern u32  host_peer_sfx_commit(u32 alias);
extern int  host_peer_xpan_get(u32 *out_xpan, u32 *out_ok_cnt);
extern u32  host_peer_xpan_commit(u32 alias);
extern int  host_cl_read(u32 *out_cl, u32 *out_inh);
extern int  host_cl_write_ram(u32 cl_val, u32 log_on);
extern int  host_wb_read(u32 *out_mode, s32 *out_ab, s32 *out_gm, u32 *out_kelvin);
extern int  host_wb_write_ram(u32 wb_mode, s32 ab_val, s32 gm_val, u32 kelvin_val, int set_mode_kelvin);
extern u32  host_log_on(u32 sm);
extern int  host_push_recipe_toast(const char *msg, u32 accent, u32 dur_ms,
                                   u32 xpan_mode, u32 xpan_ok, u32 film_ok, u32 cl_val, u32 sfx_commits);
#endif

/* ------------------------------------------------------------------ Pure Helper Math */

static inline s32 clamp_wb_step(s32 v, s32 step) {
    if (v < REC_WB_MIN) v = REC_WB_MIN;
    if (v > REC_WB_MAX) v = REC_WB_MAX;
    if (step > 0) {
        /* Quantize toward zero to an exact Sony UI step (500 for A-B, 250 for G-M) */
        v = (v / step) * step;
    }
    return v;
}

static inline int shooting_mode_ok(u32 sm) {
    return (sm == 2u || sm == 3u);
}

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

#ifndef REC_INLINE_HOST_POOL
/* Pure volatile-RAM Creative Look (prop 0x066b) read — ZERO NVRAM writes!
 * W23-P1 FIX: checks 4 words of APPFW_CL_SHAD_FN (0x2869660..0x286966f) so fx3_pack_c2_v3's
 * word-4 branch hook at 0x2869670 (ret -> b) coexists cleanly! */
static inline int cl_read_ram_at(u64 base, u32 *out_cl, u32 *out_inh) {
    *out_cl = 0u;
    *out_inh = 1u;
    if (base < 0x10000ULL) return 0;
    if (!prologue_ok(base, APPFW_CL_VAL_FN, G_CL_VAL_FN, 5u) ||
        !prologue_ok(base, APPFW_CL_SHAD_FN, G_CL_SHAD_FN, 4u)) {
        return 0;
    }
    u32 inh = (u32)(*(const volatile u8 *)(base + APPFW_CL_INH_OFF));
    *out_inh = inh;
    *out_cl = __atomic_load_n((const volatile u32 *)(base + APPFW_CL_VAL_OFF), __ATOMIC_ACQUIRE);
    return 1;
}
#endif

#ifndef HOST_TEST

static u32 read_sysmode(void) {
    if (H.base < 0x10000UL) return 0u;
    if (prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) {
        u32 *m = FN(mode_t_, APPFW_SYSTEM_MODE)();
        if (m) return *m;
    }
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 1u;
    if (prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        u32 *r = FN(mode_t_, APPFW_REC_STATUS_FN)();
        if (r) return *r;
    }
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

/* Safely verify that appFw's live C++ property observer singletons are ready (prevents NULL deref in QEMU/boot). */
static int prop_notify_ready(void) {
    if (H.base < 0x10000UL) return 0;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY1) == 0u) return 0;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY2) == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS) == 0UL) return 0;
    u64 obs_map = *(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP);
    if (!obs_map || *(const volatile u64 *)(obs_map + 8UL) == 0UL) return 0;
    if (!prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP_NOTIFY1, 8u)) return 0;
    if (!prologue_ok(H.base, APPFW_PROP_NOTIFY2, G_PROP_NOTIFY2, 2u)) return 0;
    return 1;
}

/* Safely validate a Sony property slot's optional shadow pointer (+0x10) before writing. */
static volatile u32 *safe_shadow_ptr(u64 slot_va, u32 cur_val) {
    u64 shad_va = *(const volatile u64 *)(slot_va + 0x10UL);
    if (shad_va >= 0x10000UL && shad_va < 0xffffffffffff0000UL && (shad_va & 3UL) == 0UL) {
        volatile u32 *cand = (volatile u32 *)shad_va;
        if (__atomic_load_n(cand, __ATOMIC_ACQUIRE) == cur_val) {
            return cand;
        }
    }
    return 0;
}

/* Resolve a loaded peer Level 37 pb_block header safely via leaf +0xa8 (avail) or +0x70 (cond). */
static const volatile struct hdr *resolve_peer_hdr(u64 leaf_va, u32 magic) {
    if (H.base < 0x10000UL) return 0;
    u64 ptrs[2];
    ptrs[0] = *(const volatile u64 *)(H.base + leaf_va + 0xa8UL); /* avail */
    ptrs[1] = *(const volatile u64 *)(H.base + leaf_va + 0x70UL); /* cond */
    for (u32 i = 0u; i < 2u; i++) {
        u64 fn_va = ptrs[i];
        if (fn_va < 0x10000UL) continue;
        if (fn_va >= H.base && fn_va < H.base + 0x08000000UL) continue; /* stock appFw.so = peer not loaded */
        u64 blk = fn_va & ~0xfffUL;
        const volatile struct hdr *ph = (const volatile struct hdr *)blk;
        if (ph->magic == magic && ph->version == 1u && ph->base == H.base) {
            u32 exp_off = (i == 0u) ? ph->e_avail : ph->e_cond;
            u64 dp = ph->data;
            if (blk + (u64)exp_off == fn_va &&
                dp >= 0x10000UL && (dp & 0xfffUL) == 0UL &&
                ph->e_commit >= 0x40u && ph->e_commit < 0x10000u) {
                return ph;
            }
        }
    }
    return 0;
}

static int cetus_runtime_ready(void) {
    if (H.base < 0x10000UL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000UL) ? 1 : 0;
}

static void sleep_ms(long ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = ms / 1000L;
    ts.nsec = (ms % 1000L) * 1000000L;
    sc2(101, (long)&ts, 0); /* SYS_nanosleep */
}

static u32 read_log_on(u32 sm) {
    if (H.base < 0x10000UL) return 0u;
    if (sm == 3u) {
        if (!prologue_ok(H.base, APPFW_LOG_MOVIE_FN, G_LOG_MOVIE_FN, 5u)) return 0u;
        return (*(const volatile u32 *)(H.base + APPFW_LOG_MOVIE_OFF) != 0u) ? 1u : 0u;
    }
    if (sm == 2u) {
        if (!prologue_ok(H.base, APPFW_LOG_STILL_FN, G_LOG_STILL_FN, 5u)) return 0u;
        return (*(const volatile u32 *)(H.base + APPFW_LOG_STILL_OFF) != 0u) ? 1u : 0u;
    }
    return 0u;
}

/* Direct synchronous Cetus IPC PID 0x402f (appFw 0x34cd7c8 -> cpapp 0x00356484 -> *(0x0165a720 + 0x964)).
 * Updates live ISP Creative Look in BOTH Video AND Stills with ZERO NVRAM writes! */
__attribute__((noinline)) static int hw_ipc_402f(u32 cl_val, u32 base_look) {
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_402F, G_PID_402F, 8u)) return 0;
    struct rec_ipc_402f_in in;
    in.seq_hdr   = 0u;
    in.cl_val    = cl_val;
    in.base_look = base_look;
    u32 err = 1u;
    FN(rec_ipc_402f_fn_t, APPFW_PID_402F)(&in, &err);
    DATA()->ipc_402f_calls++;
    return (err == 0u) ? 1 : 0;
}

/* Direct synchronous Cetus IPC PID 0x4006 (appFw 0x34cce88 -> cpapp 0x00354910 -> *(0x0165a720 + 0x934..0x942)).
 * Pushes live WB Mode + Kelvin (e.g. Color Temp 11 @ 3200K for CineStill 800T) + Shift A-B/G-M directly
 * to cpapp ISP in BOTH Video AND Stills with ZERO NVRAM writes! */
__attribute__((noinline)) static int hw_ipc_4006(u32 wb_mode, s32 ab_val, s32 gm_val, u32 kelvin_opt) {
    if (!cetus_runtime_ready() || wb_mode > REC_WB_STD_MAX) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4006, G_PID_4006, 8u)) return 0;
    u32 kelvin = 5500u;
    if (kelvin_opt >= REC_WB_KELVIN_MIN && kelvin_opt <= REC_WB_KELVIN_MAX) {
        kelvin = kelvin_opt;
    } else if (prologue_ok(H.base, APPFW_WB_KELVIN_FN, G_WB_KELVIN_FN, 5u)) {
        u32 k = __atomic_load_n((const volatile u32 *)(H.base + APPFW_WB_KELVIN_OFF), __ATOMIC_ACQUIRE);
        if (k >= REC_WB_KELVIN_MIN && k <= REC_WB_KELVIN_MAX) kelvin = k;
    }
    u32 awb_prio = 0u;
    if (prologue_ok(H.base, APPFW_WB_AWBPRIO_FN, G_WB_AWBPRIO_FN, 5u)) {
        u32 p = __atomic_load_n((const volatile u32 *)(H.base + APPFW_WB_AWBPRIO_OFF), __ATOMIC_ACQUIRE);
        if (p <= 2u) awb_prio = p;
    }
    struct rec_ipc_4006_in req;
    u8 *rp = (u8 *)&req;
    for (u32 i = 0u; i < (u32)sizeof(req); i++) rp[i] = 0u;
    req.wb_mode  = wb_mode;
    req.wb_ab    = ab_val;
    req.wb_gm    = gm_val;
    req.kelvin   = kelvin;
    req.awb_prio = awb_prio;
    u32 err = 1u;
    FN(rec_ipc_4006_fn_t, APPFW_PID_4006)(&req, &err);
    DATA()->ipc_4006_calls++;
    return (err == 0u) ? 1 : 0;
}

/* Pure volatile-RAM Creative Look (prop 0x066b) read & write + live Cetus PID 0x402f push — ZERO NVRAM writes! */
static int cl_read_ram(u32 *out_cl, u32 *out_inh) {
    return cl_read_ram_at(H.base, out_cl, out_inh);
}

__attribute__((noinline)) static int cl_write_ram(u32 cl_val, u32 log_on) {
    u32 cur_cl = 0u, inh = 1u;
    if (!cl_read_ram(&cur_cl, &inh)) return 0;
    if (inh != 0u || cl_val > 18u || cl_val == 16u) return 0;
    u64 slot_va = H.base + APPFW_CL_VAL_OFF;
    volatile u32 *cl_ptr = (volatile u32 *)slot_va;
    volatile u32 *shad_ptr = safe_shadow_ptr(slot_va, cur_cl);
    if (shad_ptr) __atomic_store_n(shad_ptr, cl_val, __ATOMIC_RELEASE);
    __atomic_store_n(cl_ptr, cl_val, __ATOMIC_RELEASE);
    DMB_ISH();
    /* Force immediate cpapp live ISP reload via synchronous Cetus PID 0x402f (ST -> 80ms -> target; 0 NVRAM!) */
    if (log_on == 0u) {
        u32 base_look = (cl_val <= 9u) ? cl_val : 0u;
        if (cl_val == 0u) {
            (void)hw_ipc_402f(0u, 0u);
        } else if (hw_ipc_402f(0u, 0u)) {
            sleep_ms(80L);
            (void)hw_ipc_402f(cl_val, base_look);
        }
    }
    if (prop_notify_ready()) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(REC_PROP_CL);
        FN(prop_notify_t, APPFW_PROP_NOTIFY2)(REC_PROP_CL);
    }
    return 1;
}

/* Pure volatile-RAM White Balance Shift A-B (0x0fcb) & G-M (0x0fce) — ZERO NVRAM writes! */
static int wb_prologues_ok(void) {
    if (H.base < 0x10000UL) return 0;
    return prologue_ok(H.base, APPFW_WB_MODE_FN, G_WB_MODE_FN, 5u) &&
           prologue_ok(H.base, APPFW_WB_AB0_FN,  G_WB_AB0_FN,  5u) &&
           prologue_ok(H.base, APPFW_WB_GM0_FN,  G_WB_GM0_FN,  5u);
}

static int wb_read_ram(u32 *out_mode, s32 *out_ab, s32 *out_gm, u32 *out_kelvin) {
    *out_mode = 0xFFu;
    *out_ab = 0;
    *out_gm = 0;
    *out_kelvin = 5500u;
    if (!wb_prologues_ok()) return 0;
    u32 wb_mode = __atomic_load_n((const volatile u32 *)(H.base + APPFW_WB_MODE_OFF), __ATOMIC_ACQUIRE);
    *out_mode = wb_mode;
    if (prologue_ok(H.base, APPFW_WB_KELVIN_FN, G_WB_KELVIN_FN, 5u)) {
        u32 k = __atomic_load_n((const volatile u32 *)(H.base + APPFW_WB_KELVIN_OFF), __ATOMIC_ACQUIRE);
        if (k >= REC_WB_KELVIN_MIN && k <= REC_WB_KELVIN_MAX) *out_kelvin = k;
    }
    if (wb_mode > REC_WB_STD_MAX) return 0; /* Preserve Custom WB 13..15 & unused 12 unless recipe overrides */
    u64 ab_slot = H.base + APPFW_WB_PER_AB_OFF + (u64)wb_mode * REC_WB_SLOT_STRIDE;
    u64 gm_slot = H.base + APPFW_WB_PER_GM_OFF + (u64)wb_mode * REC_WB_SLOT_STRIDE;
    *out_ab = (s32)__atomic_load_n((const volatile u32 *)ab_slot, __ATOMIC_ACQUIRE);
    *out_gm = (s32)__atomic_load_n((const volatile u32 *)gm_slot, __ATOMIC_ACQUIRE);
    return 1;
}

__attribute__((noinline)) static int wb_write_ram(u32 wb_mode, s32 ab_in, s32 gm_in, u32 kelvin_in, int set_mode_kelvin) {
    if (!wb_prologues_ok()) return 0;
    if (wb_mode > REC_WB_STD_MAX) {
        /* Restoring a snapshotted Custom WB 13..15 mode pointer (when returning from 800T 3200K) */
        if (set_mode_kelvin && wb_mode >= 13u && wb_mode <= 15u) {
            u64 mode_va = H.base + APPFW_WB_MODE_OFF;
            u32 cur_m = __atomic_load_n((const volatile u32 *)mode_va, __ATOMIC_ACQUIRE);
            volatile u32 *sh_m = safe_shadow_ptr(mode_va, cur_m);
            if (sh_m) __atomic_store_n(sh_m, wb_mode, __ATOMIC_RELEASE);
            __atomic_store_n((volatile u32 *)mode_va, wb_mode, __ATOMIC_RELEASE);
            if (kelvin_in >= REC_WB_KELVIN_MIN && kelvin_in <= REC_WB_KELVIN_MAX &&
                prologue_ok(H.base, APPFW_WB_KELVIN_FN, G_WB_KELVIN_FN, 5u)) {
                u64 k_va = H.base + APPFW_WB_KELVIN_OFF;
                u32 cur_k = __atomic_load_n((const volatile u32 *)k_va, __ATOMIC_ACQUIRE);
                volatile u32 *sh_k = safe_shadow_ptr(k_va, cur_k);
                if (sh_k) __atomic_store_n(sh_k, kelvin_in, __ATOMIC_RELEASE);
                __atomic_store_n((volatile u32 *)k_va, kelvin_in, __ATOMIC_RELEASE);
            }
            DMB_ISH();
            if (prop_notify_ready()) {
                FN(prop_notify_t, APPFW_PROP_NOTIFY1)(REC_PROP_WB_MODE);
                FN(prop_notify_t, APPFW_PROP_NOTIFY1)(REC_PROP_WB_KELVIN);
                FN(prop_notify_t, APPFW_PROP_NOTIFY2)(REC_PROP_WB_MODE);
                FN(prop_notify_t, APPFW_PROP_NOTIFY2)(REC_PROP_WB_KELVIN);
            }
            return 1;
        }
        return 0;
    }

    s32 ab_val = clamp_wb_step(ab_in, REC_WB_AB_STEP);
    s32 gm_val = clamp_wb_step(gm_in, REC_WB_GM_STEP);

    /* 0. Optional WB Mode (0x0665) & Color Temp Kelvin (0x0fd1) update (CineStill 800T 3200K / restore!) */
    if (set_mode_kelvin) {
        u64 mode_va = H.base + APPFW_WB_MODE_OFF;
        u32 cur_m = __atomic_load_n((const volatile u32 *)mode_va, __ATOMIC_ACQUIRE);
        volatile u32 *sh_m = safe_shadow_ptr(mode_va, cur_m);
        if (sh_m) __atomic_store_n(sh_m, wb_mode, __ATOMIC_RELEASE);
        __atomic_store_n((volatile u32 *)mode_va, wb_mode, __ATOMIC_RELEASE);

        if (kelvin_in >= REC_WB_KELVIN_MIN && kelvin_in <= REC_WB_KELVIN_MAX &&
            prologue_ok(H.base, APPFW_WB_KELVIN_FN, G_WB_KELVIN_FN, 5u)) {
            u64 k_va = H.base + APPFW_WB_KELVIN_OFF;
            u32 cur_k = __atomic_load_n((const volatile u32 *)k_va, __ATOMIC_ACQUIRE);
            volatile u32 *sh_k = safe_shadow_ptr(k_va, cur_k);
            if (sh_k) __atomic_store_n(sh_k, kelvin_in, __ATOMIC_RELEASE);
            __atomic_store_n((volatile u32 *)k_va, kelvin_in, __ATOMIC_RELEASE);
        }
    }

    u64 per_ab = H.base + APPFW_WB_PER_AB_OFF + (u64)wb_mode * REC_WB_SLOT_STRIDE;
    u64 per_gm = H.base + APPFW_WB_PER_GM_OFF + (u64)wb_mode * REC_WB_SLOT_STRIDE;
    u64 act_ab = H.base + APPFW_WB_ACT_AB_OFF;
    u64 act_gm = H.base + APPFW_WB_ACT_GM_OFF;

    u32 cur_per_ab = __atomic_load_n((const volatile u32 *)per_ab, __ATOMIC_ACQUIRE);
    u32 cur_per_gm = __atomic_load_n((const volatile u32 *)per_gm, __ATOMIC_ACQUIRE);
    u32 cur_act_ab = __atomic_load_n((const volatile u32 *)act_ab, __ATOMIC_ACQUIRE);
    u32 cur_act_gm = __atomic_load_n((const volatile u32 *)act_gm, __ATOMIC_ACQUIRE);

    volatile u32 *sh_per_ab = safe_shadow_ptr(per_ab, cur_per_ab);
    volatile u32 *sh_per_gm = safe_shadow_ptr(per_gm, cur_per_gm);
    volatile u32 *sh_act_ab = safe_shadow_ptr(act_ab, cur_act_ab);
    volatile u32 *sh_act_gm = safe_shadow_ptr(act_gm, cur_act_gm);

    /* 1. Per-WB-mode slots (read by 0x310baf8 CP/HAL WB IPC!) */
    if (sh_per_ab) __atomic_store_n(sh_per_ab, (u32)ab_val, __ATOMIC_RELEASE);
    __atomic_store_n((volatile u32 *)per_ab, (u32)ab_val, __ATOMIC_RELEASE);
    if (sh_per_gm) __atomic_store_n(sh_per_gm, (u32)gm_val, __ATOMIC_RELEASE);
    __atomic_store_n((volatile u32 *)per_gm, (u32)gm_val, __ATOMIC_RELEASE);

    /* 2. Active WB Shift cache slots (read by Sony LiveView HUD & WB grid UI) */
    u32 live_mode = __atomic_load_n((const volatile u32 *)(H.base + APPFW_WB_MODE_OFF), __ATOMIC_ACQUIRE);
    if (live_mode == wb_mode) {
        if (sh_act_ab) __atomic_store_n(sh_act_ab, (u32)ab_val, __ATOMIC_RELEASE);
        __atomic_store_n((volatile u32 *)act_ab, (u32)ab_val, __ATOMIC_RELEASE);
        if (sh_act_gm) __atomic_store_n(sh_act_gm, (u32)gm_val, __ATOMIC_RELEASE);
        __atomic_store_n((volatile u32 *)act_gm, (u32)gm_val, __ATOMIC_RELEASE);
    }

    DMB_ISH();
    /* Push live WB Mode + Kelvin + Shift immediately to cpapp ISP via synchronous Cetus PID 0x4006 (0 NVRAM writes!) */
    if (live_mode == wb_mode) {
        (void)hw_ipc_4006(wb_mode, ab_val, gm_val, set_mode_kelvin ? kelvin_in : 0u);
    }
    if (prop_notify_ready()) {
        if (set_mode_kelvin) {
            FN(prop_notify_t, APPFW_PROP_NOTIFY1)(REC_PROP_WB_MODE);
            FN(prop_notify_t, APPFW_PROP_NOTIFY1)(REC_PROP_WB_KELVIN);
        }
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(REC_PROP_WB_AB);
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(REC_PROP_WB_GM);
        if (set_mode_kelvin) {
            FN(prop_notify_t, APPFW_PROP_NOTIFY2)(REC_PROP_WB_MODE);
            FN(prop_notify_t, APPFW_PROP_NOTIFY2)(REC_PROP_WB_KELVIN);
        }
        FN(prop_notify_t, APPFW_PROP_NOTIFY2)(REC_PROP_WB_AB);
        FN(prop_notify_t, APPFW_PROP_NOTIFY2)(REC_PROP_WB_GM);
    }
    return 1;
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000UL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
    }
}

/* Queue ONE unified recipe banner into xpan_stills's 60 fps OSD toast engine (suppressing intermediate toasts). */
__attribute__((noinline)) static int push_recipe_toast(
    const volatile struct hdr *xpan_hdr,
    const char *msg, u32 accent, u32 dur_ms,
    u32 xpan_mode, u32 xpan_ok, u32 film_ok, u32 cl_val, u32 sfx_commits)
{
    if (!xpan_hdr || !xpan_hdr->data || !msg) return 0;
    volatile struct xpan_toast_view *xd = (volatile struct xpan_toast_view *)xpan_hdr->data;
    if (xd->toast_watch_init != 0u) {
        xd->watch_xpan_mode   = xpan_mode;
        xd->watch_xpan_ok     = xpan_ok;
        xd->watch_film_ok     = film_ok;
        xd->watch_cl_val      = cl_val;
        xd->watch_sfx_commits = sfx_commits;
    }
    u32 i = 0u;
    while (i < 35u && msg[i] != '\0') {
        xd->toast_text[i] = msg[i];
        i++;
    }
    xd->toast_text[i] = '\0';
    xd->toast_accent  = accent;
    xd->toast_dur_ms  = dur_ms;
    DMB_ISH();
    xd->toast_pending = 1u;
    xd->toast_triggers++;
    request_appfw_redraw();
    return 1;
}

/* Synthesize runtime 0x01xxxxxx labels for leaf 0x05a534f0 ("Film Recipes") and 10 native rows 3244..3253.
 * CRITICAL: ONLY writes appFw.so RELRO label slots. NEVER writes to pb_block! */
__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;

    u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;

    for (u32 k = 0u; k < REC_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + REC_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + REC_LABELS[k].va_b);
        if (!(va == REC_LABELS[k].exp_a || (va >> 24u) == 1u) ||
            !(vb == REC_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;

    u32 code = 1u;
    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    for (u32 k = 0u; k < REC_NLABELS && code == 1u; k++) {
        int id = mk((void *)table, REC_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + REC_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + REC_LABELS[k].va_b)) != 4) {
            code = 5u;
        }
    }
    sc1(57, fd);
    return code;
}
#else
static u32 read_sysmode(void)    { return host_sysmode(); }
static u32 read_rec_status(void) { return host_rec_status(); }
static u32 read_log_on(u32 sm)   { return host_log_on(sm); }
static u32 label_init_once(void) { return host_label_init(); }
#endif

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 r = label_init_once();
    __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
}

/* ------------------------------------------------------------------ Core Atomic Recipe Engine */

__attribute__((noinline)) static u32 apply_recipe_inner(u32 target, u32 sm, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = REC_ERR_OK;

    u32 peer_mask = 0u;

    /* Probe live peers (gracefully handles any unloaded peer!) */
#ifndef HOST_TEST
    const volatile struct hdr *fr_hdr   = resolve_peer_hdr(PEER_FILM_LEAF_VA, PEER_FILM_MAGIC);
    const volatile struct hdr *sfx_hdr  = resolve_peer_hdr(PEER_SFX_LEAF_VA,  PEER_SFX_MAGIC);
    const volatile struct hdr *xpan_hdr = resolve_peer_hdr(PEER_XPAN_LEAF_VA, PEER_XPAN_MAGIC);

    int has_fr   = (fr_hdr != 0);
    int has_sfx  = (sfx_hdr != 0);
    int has_xpan = (xpan_hdr != 0);

    u32 cur_roll = 0u, fr_ok_cnt = 0u;
    if (has_fr) {
        const volatile u32 *dw = (const volatile u32 *)fr_hdr->data;
        cur_roll  = dw[14]; /* cur_roll */
        if (cur_roll > 2u) cur_roll = dw[3];
        fr_ok_cnt = dw[10]; /* ok_cnt */
        peer_mask |= 1u;
    }
    u32 cur_sfx = 0u, sfx_commits = 0u;
    if (has_sfx) {
        const volatile u32 *dw = (const volatile u32 *)sfx_hdr->data;
        cur_sfx     = dw[6]; /* mode */
        sfx_commits = dw[2]; /* commits */
        peer_mask |= 2u;
    }
    u32 cur_xpan = 0u, xpan_ok_cnt = 0u;
    if (has_xpan) {
        const volatile u32 *dw = (const volatile u32 *)xpan_hdr->data;
        cur_xpan    = dw[15]; /* mode */
        xpan_ok_cnt = dw[10]; /* ok_cnt */
        peer_mask |= 4u;
    }

    u32 cur_cl = 0u, cl_inh = 1u;
    int has_cl = cl_read_ram(&cur_cl, &cl_inh) && (cl_inh == 0u);
    if (has_cl) peer_mask |= 8u;

    u32 wb_mode = 0xFFu, cur_kelvin = 5500u;
    s32 cur_ab = 0, cur_gm = 0;
    int has_wb = wb_read_ram(&wb_mode, &cur_ab, &cur_gm, &cur_kelvin);
    if (has_wb) peer_mask |= 16u;
#else
    u32 cur_roll = 0u, fr_ok_cnt = 0u;
    int has_fr = host_peer_roll_get(&cur_roll, &fr_ok_cnt);
    if (has_fr) peer_mask |= 1u;

    u32 cur_sfx = 0u, sfx_commits = 0u;
    int has_sfx = host_peer_sfx_get(&cur_sfx, &sfx_commits);
    if (has_sfx) peer_mask |= 2u;

    u32 cur_xpan = 0u, xpan_ok_cnt = 0u;
    int has_xpan = host_peer_xpan_get(&cur_xpan, &xpan_ok_cnt);
    if (has_xpan) peer_mask |= 4u;

    u32 cur_cl = 0u, cl_inh = 1u;
    int has_cl = host_cl_read(&cur_cl, &cl_inh) && (cl_inh == 0u);
    if (has_cl) peer_mask |= 8u;

    u32 wb_mode = 0xFFu, cur_kelvin = 5500u;
    s32 cur_ab = 0, cur_gm = 0;
    int has_wb = host_wb_read(&wb_mode, &cur_ab, &cur_gm, &cur_kelvin);
    if (has_wb) peer_mask |= 16u;
#endif

    d->peer_mask = peer_mask;

    /* Snapshot original user state ONLY on first activation (Off -> Recipe) */
    if (target != 0u && d->active_recipe == 0u && d->snap_valid == 0u) {
        d->snap_roll_valid   = has_fr ? 1u : 0u;
        d->snap_roll         = (cur_roll <= 2u) ? cur_roll : 0u;
        d->snap_cl_valid     = has_cl ? 1u : 0u;
        d->snap_cl           = cur_cl;
        d->snap_wb_valid     = has_wb ? 1u : 0u;
        d->snap_wb_mode      = wb_mode;
        d->snap_wb_mode_raw  = wb_mode;
        d->snap_kelvin       = cur_kelvin;
        d->snap_kelvin_valid = (wb_mode != 0xFFu) ? 1u : 0u;
        d->snap_ab           = cur_ab;
        d->snap_gm           = cur_gm;
        d->wb_overridden     = 0u;
        d->snap_sfx_valid    = has_sfx ? 1u : 0u;
        d->snap_sfx          = (cur_sfx <= 6u) ? cur_sfx : 0u;
        d->snap_xpan_valid   = has_xpan ? 1u : 0u;
        d->snap_xpan         = (cur_xpan <= 2u) ? cur_xpan : 0u;
        d->snap_valid        = 1u;
    }

    /* Idempotent no-op if Off selected when already Off & no snapshot to restore */
    if (target == 0u && d->snap_valid == 0u) {
        d->active_recipe = 0u;
        {
#ifndef HOST_TEST
            volatile struct natv_bus *nb = (H.base >= 0x10000UL) ? natv_discover_bus(H.base) : (volatile struct natv_bus *)0;
#else
            volatile struct natv_bus *nb = natv_discover_bus(0ULL);
#endif
            if (nb) {
                (void)natv_clear_card(nb, NATV_SRC_RECIPE);
                (void)natv_clear_pill(nb, NATV_SRC_RECIPE);
            }
        }
        return 1u;
    }

    u32 want_roll = 0u, want_cl = 0u, want_sfx = 0u, want_xpan = 0u;
    u32 want_wb_mode = wb_mode;
    u32 want_kelvin  = cur_kelvin;
    int want_set_mk  = 0;
    s32 want_ab = 0, want_gm = 0;
    int do_roll = 0, do_cl = 0, do_wb = 0, do_sfx = 0, do_xpan = 0;

    if (target == 0u) {
        /* 0: Off (Restore exact pre-recipe volatile snapshot including WB Mode & Kelvin!) */
        do_roll      = (has_fr && d->snap_roll_valid != 0u);
        want_roll    = d->snap_roll;
        do_cl        = (has_cl && d->snap_cl_valid != 0u);
        want_cl      = d->snap_cl;
        if (d->wb_overridden != 0u && d->snap_kelvin_valid != 0u) {
            do_wb        = 1;
            want_wb_mode = d->snap_wb_mode_raw;
            want_kelvin  = d->snap_kelvin;
            want_set_mk  = 1;
            want_ab      = d->snap_ab;
            want_gm      = d->snap_gm;
        } else {
            do_wb        = (d->snap_wb_valid != 0u && d->snap_wb_mode <= REC_WB_STD_MAX);
            want_wb_mode = d->snap_wb_mode;
            want_kelvin  = d->snap_kelvin;
            want_set_mk  = 0;
            want_ab      = d->snap_ab;
            want_gm      = d->snap_gm;
        }
        do_sfx       = (sm == 2u && has_sfx && d->snap_sfx_valid != 0u);
        want_sfx     = d->snap_sfx;
        do_xpan      = (sm == 2u && has_xpan && d->snap_xpan_valid != 0u);
        want_xpan    = d->snap_xpan;
    } else {
        const struct film_recipe_spec *sp = &REC_TABLE[target];
        do_roll      = has_fr;
        want_roll    = sp->roll;
        do_cl        = has_cl;
        want_cl      = sp->cl_val;
        if (sp->wb_mode_ov != REC_WB_MODE_KEEP && wb_mode != 0xFFu) {
            /* Recipe explicitly overrides WB Mode & Kelvin (e.g. CineStill 800T -> Color Temp 11 @ 3200K!) */
            do_wb        = 1;
            want_wb_mode = sp->wb_mode_ov;
            want_kelvin  = sp->wb_kelvin;
            want_set_mk  = 1;
            want_ab      = sp->wb_ab;
            want_gm      = sp->wb_gm;
        } else if (d->wb_overridden != 0u && d->snap_kelvin_valid != 0u) {
            /* Switching out of an override recipe (e.g. 800T 3200K -> Portra 400): restore user's WB Mode & Kelvin first! */
            do_wb        = (d->snap_wb_mode_raw <= REC_WB_STD_MAX) ? 1 : 1;
            want_wb_mode = d->snap_wb_mode_raw;
            want_kelvin  = d->snap_kelvin;
            want_set_mk  = 1;
            want_ab      = sp->wb_ab;
            want_gm      = sp->wb_gm;
        } else {
            do_wb        = has_wb;
            want_wb_mode = wb_mode;
            want_kelvin  = cur_kelvin;
            want_set_mk  = 0;
            want_ab      = sp->wb_ab;
            want_gm      = sp->wb_gm;
        }
        do_sfx       = (sm == 2u && has_sfx);
        want_sfx     = sp->sfx_mode;
        do_xpan      = (sm == 2u && has_xpan);
        want_xpan    = sp->xpan_mode;
    }

    u32 peer_failures = 0u;

    /* Step 1: Film Roll (runs BEFORE Creative Look so film_rolls bounce never overrides our target CL!) */
    if (do_roll && want_roll <= 2u && cur_roll != want_roll) {
#ifndef HOST_TEST
        u64 fr_blk = (u64)fr_hdr;
        peer_commit_t fr_fn = (peer_commit_t)(fr_blk + (u64)fr_hdr->e_commit);
        if (!fr_fn(PEER_FR_ALIASES[want_roll])) {
            peer_failures++;
        }
        fr_ok_cnt = ((const volatile u32 *)fr_hdr->data)[10];
#else
        if (!host_peer_roll_commit(PEER_FR_ALIASES[want_roll])) {
            peer_failures++;
        }
        (void)host_peer_roll_get(&cur_roll, &fr_ok_cnt);
#endif
    }

    u32 log_on = (read_log_on(sm) != 0u) ? 1u : 0u;
    d->last_log_on = log_on;

    /* Step 2: Creative Look (0x066b, pure volatile RAM + live Cetus PID 0x402f push!) */
    u32 final_cl = cur_cl;
    if (do_cl && want_cl <= 18u && want_cl != 16u) {
#ifndef HOST_TEST
        if (cl_write_ram(want_cl, log_on)) final_cl = want_cl;
#else
        if (host_cl_write_ram(want_cl, log_on)) final_cl = want_cl;
#endif
    }

    /* Step 3: White Balance Mode/Kelvin (0x0665 / 0x0fd1) & Shift (0x0fcb / 0x0fce), pure volatile RAM, ZERO NVRAM! */
    if (do_wb) {
        s32 q_ab = clamp_wb_step(want_ab, REC_WB_AB_STEP);
        s32 q_gm = clamp_wb_step(want_gm, REC_WB_GM_STEP);
#ifndef HOST_TEST
        if (wb_write_ram(want_wb_mode, q_ab, q_gm, want_kelvin, want_set_mk)) {
            d->cur_ab      = q_ab;
            d->cur_gm      = q_gm;
            d->cur_wb_mode = want_wb_mode;
            d->cur_kelvin  = want_kelvin;
            d->wb_overridden = (target != 0u && REC_TABLE[target].wb_mode_ov != REC_WB_MODE_KEEP) ? 1u : 0u;
        } else {
            d->wb_skipped++;
        }
#else
        if (host_wb_write_ram(want_wb_mode, q_ab, q_gm, want_kelvin, want_set_mk)) {
            d->cur_ab      = q_ab;
            d->cur_gm      = q_gm;
            d->cur_wb_mode = want_wb_mode;
            d->cur_kelvin  = want_kelvin;
            d->wb_overridden = (target != 0u && REC_TABLE[target].wb_mode_ov != REC_WB_MODE_KEEP) ? 1u : 0u;
        } else {
            d->wb_skipped++;
        }
#endif
    } else {
        d->wb_skipped++;
    }

    /* Step 4: Stills FX (Stills mode only; gracefully skipped in Movie!) */
    if (do_sfx && want_sfx <= 6u && cur_sfx != want_sfx) {
#ifndef HOST_TEST
        u64 sfx_blk = (u64)sfx_hdr;
        peer_commit_t sfx_fn = (peer_commit_t)(sfx_blk + (u64)sfx_hdr->e_commit);
        if (!sfx_fn(PEER_SFX_ALIASES[want_sfx])) {
            peer_failures++;
        }
        sfx_commits = ((const volatile u32 *)sfx_hdr->data)[2];
#else
        if (!host_peer_sfx_commit(PEER_SFX_ALIASES[want_sfx])) {
            peer_failures++;
        }
        (void)host_peer_sfx_get(&cur_sfx, &sfx_commits);
#endif
    }

    /* Step 5: Pano Crop / XPAN (Stills mode only; gracefully skipped in Movie!) */
    u32 final_xpan = cur_xpan;
    if (do_xpan && want_xpan <= 2u && cur_xpan != want_xpan) {
#ifndef HOST_TEST
        u64 xpan_blk = (u64)xpan_hdr;
        peer_commit_t xpan_fn = (peer_commit_t)(xpan_blk + (u64)xpan_hdr->e_commit);
        if (!xpan_fn(PEER_XPAN_ALIASES[want_xpan])) {
            peer_failures++;
        } else {
            final_xpan = want_xpan;
        }
        xpan_ok_cnt = ((const volatile u32 *)xpan_hdr->data)[10];
#else
        if (!host_peer_xpan_commit(PEER_XPAN_ALIASES[want_xpan])) {
            peer_failures++;
        } else {
            final_xpan = want_xpan;
        }
        (void)host_peer_xpan_get(&final_xpan, &xpan_ok_cnt);
#endif
    }

    /* Update active recipe state & snapshot validity */
    d->active_recipe = target;
    if (target == 0u) {
        d->snap_valid = 0u;
    }

    /* Step 6: Unified 60 fps Cinema OSD Toast (UXMB v1 ring bus primary, legacy xpan_stills fallback) */
    const struct film_recipe_spec *sp = &REC_TABLE[target];
    const char *toast_msg = sp->toast;
    u32 toast_prio = UX_PRIO_ACTION;
    u32 toast_acc  = sp->accent;
    u32 toast_ms   = REC_TOAST_MS;
    if (target != 0u && log_on != 0u) {
        toast_msg  = "TURN LOG OFF FOR FILM LOOKS";
        toast_prio = UX_PRIO_WARN;
        toast_acc  = UX_ACCENT_WARN;
        toast_ms   = REC_TOAST_WARN_MS;
    } else if (target != 0u && !has_cl) {
        toast_msg  = "TURN PIC PROF OFF FOR LOOKS";
        toast_prio = UX_PRIO_WARN;
        toast_acc  = UX_ACCENT_WARN;
        toast_ms   = REC_TOAST_WARN_MS;
    }
#ifndef HOST_TEST
    if (has_xpan && xpan_hdr->data) {
        volatile struct xpan_toast_view *xd = (volatile struct xpan_toast_view *)xpan_hdr->data;
        if (xd->toast_watch_init != 0u) {
            xd->watch_xpan_mode   = final_xpan;
            xd->watch_xpan_ok     = xpan_ok_cnt;
            xd->watch_film_ok     = fr_ok_cnt;
            xd->watch_cl_val      = final_cl;
            xd->watch_sfx_commits = sfx_commits;
        }
    }
    if (ux_post_toast(H.base, UX_SRC_RECIPE, toast_prio, toast_acc, toast_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, toast_msg)) {
        request_appfw_redraw();
        d->toast_sent++;
    } else if (has_xpan) {
        u32 leg_acc = (toast_acc <= REC_ACCENT_WARN) ? toast_acc : REC_ACCENT_GOLD;
        if (push_recipe_toast(xpan_hdr, toast_msg, leg_acc, toast_ms,
                              final_xpan, xpan_ok_cnt, fr_ok_cnt, final_cl, sfx_commits)) {
            d->toast_sent++;
        }
    }
#else
    if (ux_post_toast(0ULL, UX_SRC_RECIPE, toast_prio, toast_acc, toast_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, toast_msg)) {
        d->toast_sent++;
    } else if (has_xpan) {
        u32 leg_acc = (toast_acc <= REC_ACCENT_WARN) ? toast_acc : REC_ACCENT_GOLD;
        if (host_push_recipe_toast(toast_msg, leg_acc, toast_ms,
                                   final_xpan, xpan_ok_cnt, fr_ok_cnt, final_cl, sfx_commits)) {
            d->toast_sent++;
        }
    }
#endif

    /* Step 7 (Wave 41 Option A — strictly 0-thread, non-capturing 3s confirmation strip + persistent corner pill):
     * rec_commit() calls UI-thread-only peer e_commit() / libObj / APPFW_PROP_NOTIFY* / DMM DMA, so film_recipes
     * intentionally stays 0-thread and does NOT set NATV_F_CAPTURE_LR (zero swallowed LiveView keys, zero delayed
     * Menu triggers!). Users see a crisp 3s bottom confirmation bar (row/9) + persistent corner pill until Off/L38. */
    {
#ifndef HOST_TEST
        volatile struct natv_bus *nb = (H.base >= 0x10000UL) ? natv_discover_bus(H.base) : (volatile struct natv_bus *)0;
#else
        volatile struct natv_bus *nb = natv_discover_bus(0ULL);
#endif
        if (nb) {
            if (target == 0u) {
                (void)natv_clear_card(nb, NATV_SRC_RECIPE);
                (void)natv_clear_pill(nb, NATV_SRC_RECIPE);
            } else {
                struct natv_card c;
                natv_zero_card(&c);
                c.src_id   = NATV_SRC_RECIPE;
                c.kind     = NATV_KIND_STRIP_BOTTOM;
                c.accent   = NATV_ACCENT_GOLD;
                c.flags    = NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC;
                c.ttl_ms   = 3000u;
                c.prog_cur = target;
                c.prog_max = REC_NCHOICES - 1u;
                {
                    static const char pfx[] = "FILM RECIPE * ";
                    u32 p = 0u;
                    for (u32 i = 0u; pfx[i] != '\0' && p + 1u < sizeof(c.title); i++) c.title[p++] = pfx[i];
                    const char *nm = REC_SHORT_NAMES[target];
                    for (u32 i = 0u; nm[i] != '\0' && p + 1u < sizeof(c.title); i++) c.title[p++] = nm[i];
                    c.title[p] = '\0';
                }
                natv_copy_str(c.line1, sizeof(c.line1), toast_msg);
                natv_copy_str(c.hints, sizeof(c.hints), "ACTIVE * 9 FILM LOOKS  [MENU] OK");
                (void)natv_publish_card(nb, &c);
                (void)natv_publish_pill(nb, NATV_SRC_RECIPE, sp->accent, NATV_PF_SHOW_REC,
                                        target, REC_NCHOICES - 1u, REC_SHORT_NAMES[target]);
            }
        }
    }

    if (peer_failures != 0u) {
        *out_err = REC_ERR_PEER_FAIL;
    }
    return 1u;
}

/* ------------------------------------------------------------------ 5 Native Sony Menu Entrypoints */

#ifndef HOST_TEST
/* Read-only UI-thread nudge for companion Cinema Lab hub (Container 0x008 +0x20 cond()):
 * if cinema_lab_label_c2_v1 is loaded and hasn't synthesized its "Cinema Lab" runtime text yet,
 * invoke clab_cond() on the UI thread when Tab 0 -> G01 renders Film Recipes. Zero writes if absent. */
static void kick_cinema_lab_labels(void) {
    if (H.base < 0x10000UL) return;
    u64 cfn = *(const volatile u64 *)(H.base + 0x05acd2e8UL);
    if (cfn < 0x10000UL || (cfn >= H.base && cfn < H.base + 0x098a2000UL)) return;
    if ((cfn & 0xfffUL) != 0x40UL) return;
    u64 blk = cfn - 0x40UL;
    if (*(const volatile u32 *)(blk + 0x00UL) != 0x42414C43u ||
        *(const volatile u32 *)(blk + 0x04UL) != 1u ||
        *(const volatile u64 *)(blk + 0x08UL) != H.base) {
        return;
    }
    u64 cdata = *(const volatile u64 *)(blk + 0x10UL);
    if (cdata < 0x10000UL || (cdata & 0xfffUL) != 0UL) return;
    if (__atomic_load_n((const volatile u32 *)(cdata + 0x10UL), __ATOMIC_ACQUIRE) == 0u) {
        typedef u32 (*clab_cond_t)(void);
        (void)((clab_cond_t)cfn)();
    }
}
#else
static void kick_cinema_lab_labels(void) {}
#endif

/* Pinned at pb_block + 0x40 (.text.1avail): leaf +0xa8 & rows +0x98 (0 = enabled, 1 = greyed). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 rec_avail(void) {
    ensure_labels();
    kick_cinema_lab_labels();
    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    return (shooting_mode_ok(sm) && rec == 0u) ? 0u : 1u;
}

/* leaf +0x70: visible in Stills & Movie */
__attribute__((used))
u32 rec_cond(void) {
    ensure_labels();
    kick_cinema_lab_labels();
    return 1u;
}

/* leaf +0x78: 100% lock-free, syscall-free RAM getter (0 svc, 0 bl/blr!) */
__attribute__((used))
u32 rec_get(void) {
    volatile struct data *d = DATA();
    u32 s = d->staged;
    d->gets++;
    if (s) return s - 1u;
    u32 cur = __atomic_load_n(&d->active_recipe, __ATOMIC_ACQUIRE);
    if (cur >= REC_NCHOICES) cur = 0u;
    d->last = cur;
    return cur;
}

/* leaf +0x80: stage browsed choice (0..9) */
__attribute__((used))
void rec_set(u32 raw) {
    ensure_labels();
    if (raw < REC_NCHOICES) DATA()->staged = raw + 1u;
}

/* leaf +0x88: confirm alias (3244..3253 -> 0..9) -> atomic multi-module Film Recipe commit! */
__attribute__((used))
u32 rec_commit(u32 alias) {
    volatile struct data *d = DATA();
    ensure_labels();

    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        d->busy_skip++;
        return 0u;
    }

    u32 target = REC_NONE;
    for (u32 k = 0u; k < REC_NCHOICES; k++) {
        if (REC_ALIASES[k] == alias) target = k;
    }

    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    d->staged      = 0u;
    d->commits++;
    d->last_sm     = sm;
    d->last_alias  = alias;
    d->last_target = target;

    u32 ok  = 0u;
    u32 err = REC_ERR_OK;
    if (target >= REC_NCHOICES) {
        err = REC_ERR_BADARG;
    } else if (!shooting_mode_ok(sm)) {
        err = REC_ERR_BADMODE;
    } else if (rec != 0u) {
        err = REC_ERR_RECORDING;
    } else {
        ok = apply_recipe_inner(target, sm, &err);
    }

    d->err = err;
    if (ok) {
        d->last = target;
        d->ok_cnt++;
    } else {
        d->fail_cnt++;
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return ok;
}
