/*
 * menu_icons_ux_block.c — Wave 33 Custom Menu Icons & Daily UX Craft PIC Runtime Block
 *                         (`menu_icons_ux_c2_v1`, Levels 36/37/38, Tab 0 G03 candidate)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A98018 (didx=0x0171, grp=366 < 1425, sid=0x060D, en9=0->1,
 *                  scr20=0x02E1, scr24=0x00F0->0x04B7, stmv=(1,1), in_tab=0,
 *                  sole parent cont cid=0x016E @ 0x05A60218 with vis4c=0, vis4e=0!)
 *   - Native Rows: ALL 8 contiguous iconless rows 0x05A8C078..0x05A8C580 (aliases 1265..1272,
 *                  grp=366 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
 *   - AP RX Cave : 0x01655C00..0x01655DFF (512 B budget inside .rela.dyn tail, ~244 B used)
 *                  hooks 0x01B638FC (`getItemIconId`) & 0x01E79E88 (`bl #0x01791c38`)
 *   - Peer ABI   : Standardized 6-arg OffBitmap hook at hdr.e_hook (+0x34), magic 'UXER' (v1),
 *                  discovered lock-free via LEAF_VA + 0xA8 (handles BOTH LiveView sm in {2,3}
 *                  for Dual Histogram+2-Axis Level AND Playback sm==4 for Film-Roll ID Badge!)
 *   - Toast Bus  : Lock-free UXMB v1 (`UX_SRC_UX_ERGO = 40u`)
 *   - Safety     : 0 threads, 0 lazy mmap, 0 NVRAM, 0 NAND, 0 paid licenses, 0 ADRP,
 *                  0 ARMv8.1 LSE, 0 FP/SIMD, plain "Off" Row 0 label, instant L38 putback!
 */
#include "menu_icons_ux_core.h"

typedef uxer_u8  u8;
typedef uxer_u16 u16;
typedef uxer_u32 u32;
typedef uxer_i32 i32;
typedef uxer_u64 u64;
typedef uxer_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u32   (*ipc_seq_fn_t)(void);
typedef void  (*iso_ipc_fn_t)(const void *in, u32 *out_err);
typedef void  (*prop_notify_t)(u32 prm_id);
typedef void  (*prop_flush_t)(void);
typedef u32   (*peer_commit_fn_t)(u32 alias);

struct uxer_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "menu_icons_ux_pool.h"
#else
#ifndef UXER_NLABELS
#define UXER_NLABELS 9u
static const u32 UXER_ALIASES[UXER_NROWS] = {
    1265u, 1266u, 1267u, 1268u, 1269u, 1270u, 1271u, 1272u
};
#endif
#endif

#include "ux_toast_bus.h"

/* Peer discovery constants (read-only lock-free volatile RAM reads, 0 writes!) */
#define UXER_FILM_LEAF_VA     0x05A22440UL
#define UXER_FILM_MAGIC       0x4D4C4946u /* 'FILM' */
#define UXER_FILM_ROLL_OFF    0x38ULL     /* film_rolls struct data.cur_roll */

#define UXER_VITALS_LEAF_VA   0x05AAE590UL
#define UXER_VITALS_MAGIC     0x4C544956u /* 'VITL' */
#define UXER_VITALS_MODE_OFF  0x24ULL     /* vitals_data.mode */

#define UXER_SCOPE_LEAF_VA    0x05A196D0UL
#define UXER_SCOPE_MAGIC      0x504F4353u /* 'SCOP' */
#define UXER_SCOPE_MODE_OFF   0x18ULL     /* scope_state.mode @ +0x18 (dw[6]) */

#define UXER_FG_LEAF_VA       0x05A59068UL
#define UXER_FG_MAGIC         0x44474D46u /* 'FMGD' */
#define UXER_FG_LAST_OFF      0x0CULL     /* fg_data.last (guide_mode 0..11) */

#define UXER_DSQ_LEAF_VA      0x05A10C08UL
#define UXER_DSQ_MAGIC        0x32515344u /* 'DSQ2' */
#define UXER_DSQ_STATE_OFF    0x3CULL     /* dsq data.cached_state (0..10) */

#define UXER_FRCP_LEAF_VA     0x05A534F0UL
#define UXER_FRCP_MAGIC       0x50435246u /* 'FRCP' */
#define UXER_FRCP_ACTIVE_OFF  0x30ULL     /* film_recipes data.active_recipe (0..9) */

#define UXER_SLATE_LEAF_VA    0x05AE6598UL
#define UXER_SLATE_MAGIC      0x54414C53u /* 'SLAT' */
#define UXER_SLATE_INITED_OFF 0x24ULL     /* slate_data.inited */
#define UXER_SLATE_ROLL_OFF   0x28ULL     /* slate_data.roll */
#define UXER_SLATE_SCENE_OFF  0x2CULL     /* slate_data.scene */
#define UXER_SLATE_TAKE_OFF   0x30ULL     /* slate_data.take */
#define UXER_SLATE_AUTO_OFF   0x34ULL     /* slate_data.auto_log */

#define UXER_XPAN_CLEAR_OFF   0x0058ULL   /* xpan_stills data.clear_ticks */
#define UXER_XPAN_HUD_OFF     0x0D98ULL   /* xpan_stills data.hud_mode (4 == Off) */
#define UXER_XPAN_SWIPE_OFF   0x0FE4ULL   /* xpan_stills data.swipe_clean_mute */

#define UXER_TOAST_STD_MS     2200u
#define UXER_TOAST_ISO_MS     1600u

/* Linux AArch64 syscalls */
#define UXER_AT_FDCWD         (-100L)
#define UXER_NR_OPENAT        56L
#define UXER_NR_CLOSE         57L
#define UXER_NR_PWRITE64      68L
#define UXER_NR_CLOCK_GETTIME 113L

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Matched by menu_icons_ux_cave.S (+0x30 e_icon_hook, +0x38 e_iso_hook) AND
 * xpan_stills_block.c (+0x34 e_hook 6-arg OffBitmap peer compositor!).
 */
struct uxer_hdr {
    u32 magic, version; /* +0x00: 'UXER', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4096 B RW anonymous volatile control page */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_icon_hook;    /* +0x30: uxer_hook_get_item_icon (called from cave 0x01655C08) */
    u32 e_hook;         /* +0x34: uxer_render_offbitmap (6-arg LiveView + Playback peer!) */
    u32 e_iso_hook;     /* +0x38: uxer_hook_iso_event (called from cave 0x01655C90+) */
    u32 pad;            /* +0x3c */
};

_Static_assert(sizeof(struct uxer_hdr) == 0x40u, "uxer_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct uxer_hdr, magic)       == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct uxer_hdr, version)     == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct uxer_hdr, base)        == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct uxer_hdr, data)        == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct uxer_hdr, e_avail)     == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct uxer_hdr, e_icon_hook) == 0x30u, "hdr.e_icon_hook");
_Static_assert(__builtin_offsetof(struct uxer_hdr, e_hook)      == 0x34u, "hdr.e_hook");
_Static_assert(__builtin_offsetof(struct uxer_hdr, e_iso_hook)  == 0x38u, "hdr.e_iso_hook");

/*
 * 4096 B anonymous RW volatile control & telemetry page (H.data).
 * First 20 u32 words (dw[0..19]) printed by Level 36 read-only diagnostics.
 */
struct uxer_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime controls & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before putback */
    u32 feature_mask;       /* +0x20 (dw[8]): UXER_F_* bitmask (0 = all Off) */
    u32 dual_mode;          /* +0x24 (dw[9]): UXER_DUAL_* (0=Off, 1=AutoPair, 2=AlwaysBoth) */
    u32 icon_hits;          /* +0x28 (dw[10]): curated Cinema Lab icon lookups served */
    u32 icon_misses;        /* +0x2c (dw[11]): stock Sony passthrough lookups */
    u32 pb_badge_draws;     /* +0x30 (dw[12]): Playback Film-Roll ID badge draws */
    u32 dual_level_draws;   /* +0x34 (dw[13]): Dual-DISP 2-Axis Level draws */
    u32 dual_hist_draws;    /* +0x38 (dw[14]): Dual-DISP 128-bin HW Histogram draws */
    u32 iso_dtap_toggles;   /* +0x3c (dw[15]): 350ms double-tap ISO <-> Auto-ISO toggles */
    u32 iso_ipc_ok;         /* +0x40 (dw[16]): successful volatile PID 0x4029 calls */
    u32 iso_ipc_fail;       /* +0x44 (dw[17]): failed/guarded PID 0x4029 calls */
    u32 last_target_iso;    /* +0x48 (dw[18]): last ISO index sent (0=AUTO, 1..41=manual) */
    u32 last_pb_roll;       /* +0x4c (dw[19]): last Film Roll observed in Playback */

    /* 0x50+: Extended volatile state */
    u32 last_pb_cl;
    u32 last_disp_mode;
    u32 last_sid;
    u32 iso_busy;           /* ARMv8.0 LL/SC re-entrancy guard for ISO IPC */
    u32 synth_ms_lo;
    u32 defaults_applied;   /* +0x64: 1 once default-ON Cinema Lab Icons (Row 2) initialized */
    u64 libobj_base;
    uxer_iso_dtap_fsm_t iso_fsm;
    u64 rec[2u * UXER_NLABELS];

    /* Pad strictly to NATV_BUS_DATA_OFF (0x0800) so peer L37 modules discover struct natv_bus at H.data + 0x0800 */
    u8  pad_to_natv[NATV_BUS_DATA_OFF - 0x120u];
    struct natv_bus natv;               /* +0x0800..+0x0AFF (768 B, magic 'NATV' v1) */

    /* Wave 41 NATV key router & legend telemetry (+0x0B00..+0x0B1F) */
    uxer_natv_key_state_t natv_ks;
    u32 legend_draws;
    u32 natv_ev_neutralized;

    /* Wave 42 LiveView Cinema Command Deck state (+0x0B20+, 0 shift to 0x0000..0x0B1F!) */
    u32 deck_open;                      /* +0x0B20: read by menu_icons_ux_cave.S! */
    u32 deck_sel;                       /* +0x0B24: 0..5 cursor index in 3x2 grid */
    u32 deck_opens;                     /* +0x0B28: telemetry */
    u32 deck_actions;                   /* +0x0B2C: telemetry */
    u32 deck_draws;                     /* +0x0B30: telemetry */
    u32 deck_ev_neutralized;            /* +0x0B34: telemetry */
    u64 deck_last_key_ms;               /* +0x0B38: 110 ms debounce timestamp */
    uxer_c2_dtap_fsm_t c2_fsm;          /* +0x0B40: 350 ms 2x C2/Trash FSM */
};

_Static_assert(__builtin_offsetof(struct uxer_data, last)             == 0x0Cu, "dw[3] last");
_Static_assert(__builtin_offsetof(struct uxer_data, shutdown)         == 0x1Cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct uxer_data, defaults_applied) == 0x64u, "defaults_applied");
_Static_assert(__builtin_offsetof(struct uxer_data, feature_mask)     == 0x20u, "dw[8] feature_mask");
_Static_assert(__builtin_offsetof(struct uxer_data, dual_mode)        == 0x24u, "dw[9] dual_mode");
_Static_assert(__builtin_offsetof(struct uxer_data, icon_hits)        == 0x28u, "dw[10] icon_hits");
_Static_assert(__builtin_offsetof(struct uxer_data, pb_badge_draws)   == 0x30u, "dw[12] pb_badge_draws");
_Static_assert(__builtin_offsetof(struct uxer_data, iso_dtap_toggles) == 0x3Cu, "dw[15] iso_dtap_toggles");
_Static_assert(__builtin_offsetof(struct uxer_data, natv)             == NATV_BUS_DATA_OFF, "natv_bus ABI offset 0x0800");
_Static_assert(__builtin_offsetof(struct uxer_data, natv) + __builtin_offsetof(struct natv_bus, card) == 0x0840u, "cave natv.card.seq offset 0x0840");
_Static_assert(__builtin_offsetof(struct uxer_data, deck_open)        == 0x0B20u, "cave deck_open offset 0x0B20");
_Static_assert(sizeof(struct uxer_data) <= 4096u, "uxer_data must fit in 4096 B page");

static u32 uxer_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                       const volatile u64 *ctrl3,
                                       const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4B7u && !uxer_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4B7u && !uxer_is_liveview_sid(s1)) ? s1 : 0x31Au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4B7u && !uxer_is_liveview_sid(s0)) ? s0 : 0x2E1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4B7u;
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct uxer_hdr H = {
    UXER_MAGIC, UXER_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, UXER_NROWS, 0u, 0u, 0u, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct uxer_data *)H.data)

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

static u64 read_monotonic_ms(void) {
    struct { long sec; long nsec; } ts;
    ts.sec = 0L; ts.nsec = 0L;
    if (sc2(UXER_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&ts) == 0L && ts.sec >= 0L) {
        return (u64)ts.sec * 1000ULL + (u64)(ts.nsec / 1000000L);
    }
    volatile struct uxer_data *d = DATA();
    d->synth_ms_lo += 50u;
    return (u64)d->synth_ms_lo;
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static int cetus_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_active_sid(void) {
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return uxer_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

/* Read live Ver. 2.01 PRM_setting_iso_sensitivity (PRM 0x063B @ 0x02868ECC -> 0x07E6FE08).
 * Returns 0..41 when valid and uninhibited, or UXER_ISO_INVALID_IDX (42) if unset ("-") / inhibited. */
static u32 read_iso_idx_direct(void) {
    if (!prologue_ok(H.base, APPFW_ISO_FN, G_ISO, 5u) ||
        !prologue_ok(H.base, APPFW_ISO_META_FN, G_ISO_META, 5u)) {
        return UXER_ISO_INVALID_IDX;
    }
    /* Honor Sony ISO leaf availability inhibit byte (meta + 0x14 @ 0x07E6FE24, e.g. Cine EI lock) */
    if (*(const volatile u8 *)(H.base + APPFW_ISO_INHIBIT_OFF) != 0u) {
        return UXER_ISO_INVALID_IDX;
    }
    u32 v = *(const volatile u32 *)(H.base + APPFW_ISO_OFF);
    return (v <= UXER_ISO_MAX_IDX) ? v : UXER_ISO_INVALID_IDX;
}

/* Volatile PID 0x4029 ISO Speed Rate IPC + Volatile Model/UI Sync (0 NVRAM, 0 Backup_write!):
 *   1. Populates all 15 words in[0..14] mirroring sequence_set_iso_speed_rate (0x0310BEA8 -> 0x0344DA24),
 *      preserving live ISO Auto Min/Max, Flash Min/Max, ISO Auto Min-SS, and mode conditions in in[2..14]!
 *   2. Calls 0x034CD088(in, &err).
 *   3. On err == 0, updates volatile appFw RAM (0x07E6FE08 + 0x07E6FE10 shadow) and invokes Sony's
 *      volatile observer notify/flush (0x02506FF0, 0x02506218, 0x024CB494 — 0 Backup_write calls!)
 *      so Sony's native ISO HUD and subsequent double-taps stay 100% in sync! */
__attribute__((noinline))
static int send_volatile_iso_ipc(u32 iso_idx) {
    if (iso_idx > UXER_ISO_MAX_IDX) return 0;
    if (!cetus_runtime_ready() ||
        !prologue_ok(H.base, APPFW_PID_4029,     G_PID_4029,     8u) ||
        !prologue_ok(H.base, APPFW_IPC_SEQ_FN,   G_IPC_SEQ,      6u) ||
        !prologue_ok(H.base, APPFW_SEQ_ISO_CTOR, G_SEQ_ISO_CTOR, 8u) ||
        !prologue_ok(H.base, APPFW_ISO_FN,       G_ISO,          5u) ||
        !prologue_ok(H.base, APPFW_ISO_META_FN,  G_ISO_META,     5u)) {
        return 0;
    }

    /* Read all 13 live companion PRMs used by sequence_set_iso_speed_rate (0x0310BEA8 -> 0x0344DA24) */
    u32 live13[13];
    live13[0]  = *(const volatile u32 *)(H.base + APPFW_ISO_AUTO_MIN_OFF);   /* in[2]: 0x07EAE468 */
    live13[1]  = *(const volatile u32 *)(H.base + APPFW_ISO_AUTO_MAX_OFF);   /* in[3]: 0x07EAE540 */
    live13[2]  = *(const volatile u32 *)(H.base + APPFW_ISO_FLASH_MIN_OFF);  /* in[4]: 0x07EAE048 */
    live13[3]  = *(const volatile u32 *)(H.base + APPFW_ISO_FLASH_MAX_OFF);  /* in[5]: 0x07EAE090 */
    live13[4]  = *(const volatile u32 *)(H.base + APPFW_ISO_P6_OFF);         /* in[6]: 0x07E705F0 */
    live13[5]  = *(const volatile u32 *)(H.base + APPFW_ISO_MINSS_MODE_OFF); /* in[7]: 0x07EEBFD8 */
    live13[6]  = *(const volatile u32 *)(H.base + APPFW_ISO_MINSS_VAL_OFF);  /* in[8]: 0x07EEBF58 */
    live13[7]  = *(const volatile u32 *)(H.base + APPFW_ISO_P9_OFF);         /* in[9]: 0x07E6E478 */
    live13[8]  = *(const volatile u32 *)(H.base + APPFW_ISO_P10_OFF);        /* in[10]: 0x07E6E4E0 */
    live13[9]  = *(const volatile u32 *)(H.base + APPFW_ISO_P11_OFF);        /* in[11]: 0x07E81AF0 */
    live13[10] = *(const volatile u32 *)(H.base + APPFW_ISO_P12_OFF);        /* in[12]: 0x07E67850 */
    live13[11] = *(const volatile u32 *)(H.base + APPFW_ISO_P13_OFF);        /* in[13]: 0x07E6FB60 */
    live13[12] = *(const volatile u32 *)(H.base + APPFW_ISO_P14_OFF);        /* in[14]: 0x07E74CE0 */

    u32 seq_hdr = APPFW_FN(ipc_seq_fn_t, APPFW_IPC_SEQ_FN)();
    u32 in[15];
    uxer_pack_iso_4029_in(in, seq_hdr, iso_idx, live13);

    u32 err = 1u;
    APPFW_FN(iso_ipc_fn_t, APPFW_PID_4029)(in, &err);
    if (err != 0u) return 0;

    /* Sync appFw.so volatile RAM for PRM 0x063B (0x07E6FE08 live + 0x07E6FE10 shadow; 0 NVRAM!) */
    *(volatile u32 *)(H.base + APPFW_ISO_OFF)        = iso_idx;
    *(volatile u32 *)(H.base + APPFW_ISO_SHADOW_OFF) = iso_idx;
    u64 shadow_ptr = *(const volatile u64 *)(H.base + APPFW_ISO_SHADOW_OFF + 8ULL);
    if (shadow_ptr >= H.base + 0x05C00000ULL && shadow_ptr < H.base + 0x09800000ULL &&
        (shadow_ptr & 3ULL) == 0ULL) {
        *(volatile u32 *)shadow_ptr = iso_idx;
    }

    /* Volatile RAM UI/model observer notification & deferred queue flush (0 Backup_write!) */
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) >= 0x10000ULL &&
        prologue_ok(H.base, APPFW_PROP_NOTIFY1,  G_PROP_NOTIFY1, 8u) &&
        prologue_ok(H.base, APPFW_PROP_NOTIFY2,  G_PROP_NOTIFY2, 2u) &&
        prologue_ok(H.base, APPFW_PROP_FLUSH_FN, G_PROP_FLUSH,   8u)) {
        APPFW_FN(prop_notify_t, APPFW_PROP_NOTIFY1)(APPFW_PRM_ISO_SENS);
        APPFW_FN(prop_notify_t, APPFW_PROP_NOTIFY2)(APPFW_PRM_ISO_SENS);
        APPFW_FN(prop_flush_t,  APPFW_PROP_FLUSH_FN)();
    }
    return 1;
}

static u32 read_disp_mode_direct(u32 sm, u32 is_evf) {
    if (!prologue_ok(H.base, APPFW_DISP_STILL_MON_FN, G_DISP_SM, 5u)) return UXER_DISP_ALL_INFO;
    u64 off = APPFW_DISP_STILL_MON_OFF;
    if (sm == 3u) off = is_evf ? APPFW_DISP_MOVIE_EVF_OFF : APPFW_DISP_MOVIE_MON_OFF;
    else          off = is_evf ? APPFW_DISP_STILL_EVF_OFF : APPFW_DISP_STILL_MON_OFF;
    return *(const volatile u32 *)(H.base + off);
}

static void read_imu_roll_pitch(i32 *out_roll, i32 *out_pitch) {
    *out_roll = 0; *out_pitch = 0;
    if (prologue_ok(H.base, APPFW_GETTER_ROLL, G_ROLL, 5u)) {
        i32 rv = *(const volatile i32 *)(H.base + APPFW_ROLL_OFF);
        if (rv >= -1800 && rv <= 1800) *out_roll = rv;
    }
    if (prologue_ok(H.base, APPFW_GETTER_PITCH, G_PITCH, 5u)) {
        i32 pv = *(const volatile i32 *)(H.base + APPFW_PITCH_OFF);
        if (pv >= -1800 && pv <= 1800) *out_pitch = pv;
    }
}

static int read_hw_hist128(u16 out_bins[128]) {
    if (!prologue_ok(H.base, APPFW_HWHIST_FN, G_HWHIST, 5u)) return 0;
    const volatile u16 *src = (const volatile u16 *)(H.base + APPFW_HWHIST_OFF);
    for (u32 i = 0u; i < 128u; i++) out_bins[i] = src[i];
    return 1;
}

static u32 read_creative_look_direct(u32 *out_inh) {
    *out_inh = 1u;
    if (!prologue_ok(H.base, APPFW_CL_VAL_FN, G_CL_VAL, 5u)) return 16u;
    *out_inh = (u32)(*(const volatile u8 *)(H.base + APPFW_CL_INH_OFF));
    return *(const volatile u32 *)(H.base + APPFW_CL_VAL_OFF);
}

/* Lock-free peer discovery of any standard L37 module's 4 KB RW data page via leaf+0xA8 */
static u64 discover_peer_data_page(u64 leaf_va, u32 expected_magic) {
    if (H.base < 0x10000ULL) return 0ULL;
    u64 fn_va = *(const volatile u64 *)(H.base + leaf_va + 0xA8ULL);
    if (fn_va < 0x10000ULL) return 0ULL;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0ULL;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != expected_magic || h64[1] != H.base) return 0ULL;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0ULL;
    return dp;
}

static u32 read_peer_film_roll(void) {
    u64 dp = discover_peer_data_page(UXER_FILM_LEAF_VA, UXER_FILM_MAGIC);
    if (!dp) return 0u;
    u32 r = __atomic_load_n((const volatile u32 *)(dp + UXER_FILM_ROLL_OFF), __ATOMIC_ACQUIRE);
    return (r <= 2u) ? r : 0u;
}

static u32 read_peer_vitals_level_active(void) {
    u64 dp = discover_peer_data_page(UXER_VITALS_LEAF_VA, UXER_VITALS_MAGIC);
    if (!dp) return 0u;
    u32 m = __atomic_load_n((const volatile u32 *)(dp + UXER_VITALS_MODE_OFF), __ATOMIC_ACQUIRE);
    /* cinema_vitals modes 2 (Cine Level) & 3 (Vitals+Level) draw a center level */
    return (m == 2u || m == 3u) ? 1u : 0u;
}

static u32 read_rec_active(void) {
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
    return (st == 1u || st == 2u) ? 1u : 0u;
}

static u32 read_peer_scope_mode(void) {
    u64 dp = discover_peer_data_page(UXER_SCOPE_LEAF_VA, UXER_SCOPE_MAGIC);
    if (!dp) return 0u;
    return __atomic_load_n((const volatile u32 *)(dp + UXER_SCOPE_MODE_OFF), __ATOMIC_ACQUIRE);
}

static u32 read_peer_swipe_mute(void) {
    u64 dp = discover_peer_data_page(UXMB_XPAN_LEAF_VA, UXMB_XPAN_MAGIC);
    if (!dp) return 0u;
    return __atomic_load_n((const volatile u32 *)(dp + UXER_XPAN_SWIPE_OFF), __ATOMIC_ACQUIRE) ? 1u : 0u;
}

static u32 read_peer_hud_off(void) {
    u64 dp = discover_peer_data_page(UXMB_XPAN_LEAF_VA, UXMB_XPAN_MAGIC);
    if (!dp) return 0u;
    return (__atomic_load_n((const volatile u32 *)(dp + UXER_XPAN_HUD_OFF), __ATOMIC_ACQUIRE) == 4u) ? 1u : 0u;
}

/* Wave 42 Fail-Closed L37 Peer Discovery (magic, version, base, e_avail, e_commit bounds) */
__attribute__((noinline))
static int discover_peer_block(u64 leaf_va, u32 magic, u32 max_ver,
                               u32 avail_idx, u32 commit_idx, uxer_peer_info_t *out) {
    if (H.base < 0x10000ULL) return 0;
    u64 fn_va = *(const volatile u64 *)(H.base + leaf_va + 0xA8ULL);
    return uxer_validate_peer_block(fn_va, H.base, magic, max_ver, avail_idx, commit_idx, out);
}

static int deck_read_scope(u32 *out_mode) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_SCOPE_LEAF_VA, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi)) return 0;
    *out_mode = __atomic_load_n((const volatile u32 *)(pi.data + UXER_SCOPE_MODE_OFF), __ATOMIC_ACQUIRE);
    return 1;
}
static int deck_commit_scope(u32 alias) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_SCOPE_LEAF_VA, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi)) return 0;
    peer_commit_fn_t fn = (peer_commit_fn_t)(uxer_uintptr)(pi.blk + (u64)pi.e_commit);
    return fn(alias) ? 1 : 0;
}

static int deck_read_guide(u32 *out_mode) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_FG_LEAF_VA, UXER_FG_MAGIC, 2u, 6u, 9u, &pi)) return 0;
    *out_mode = __atomic_load_n((const volatile u32 *)(pi.data + UXER_FG_LAST_OFF), __ATOMIC_ACQUIRE);
    return 1;
}
static int deck_commit_guide(u32 alias) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_FG_LEAF_VA, UXER_FG_MAGIC, 2u, 6u, 9u, &pi)) return 0;
    peer_commit_fn_t fn = (peer_commit_fn_t)(uxer_uintptr)(pi.blk + (u64)pi.e_commit);
    return fn(alias) ? 1 : 0;
}

static int deck_read_dsq(u32 *out_ratio) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_DSQ_LEAF_VA, UXER_DSQ_MAGIC, 1u, 6u, 9u, &pi)) return 0;
    *out_ratio = __atomic_load_n((const volatile u32 *)(pi.data + UXER_DSQ_STATE_OFF), __ATOMIC_ACQUIRE);
    return 1;
}
static int deck_commit_dsq(u32 alias) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_DSQ_LEAF_VA, UXER_DSQ_MAGIC, 1u, 6u, 9u, &pi)) return 0;
    peer_commit_fn_t fn = (peer_commit_fn_t)(uxer_uintptr)(pi.blk + (u64)pi.e_commit);
    return fn(alias) ? 1 : 0;
}

static int deck_read_film(u32 *out_row) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_FRCP_LEAF_VA, UXER_FRCP_MAGIC, 1u, 6u, 9u, &pi)) return 0;
    *out_row = __atomic_load_n((const volatile u32 *)(pi.data + UXER_FRCP_ACTIVE_OFF), __ATOMIC_ACQUIRE);
    return 1;
}
static int deck_commit_film(u32 alias) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_FRCP_LEAF_VA, UXER_FRCP_MAGIC, 1u, 6u, 9u, &pi)) return 0;
    peer_commit_fn_t fn = (peer_commit_fn_t)(uxer_uintptr)(pi.blk + (u64)pi.e_commit);
    return fn(alias) ? 1 : 0;
}

static int deck_read_slate(u32 *out_roll, u32 *out_scene, u32 *out_take, u32 *out_auto) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXER_SLATE_LEAF_VA, UXER_SLATE_MAGIC, 1u, 6u, 9u, &pi)) return 0;
    u32 inited = __atomic_load_n((const volatile u32 *)(pi.data + UXER_SLATE_INITED_OFF), __ATOMIC_ACQUIRE);
    if (!inited) {
        *out_roll  = 1u;
        *out_scene = 1u;
        *out_take  = 1u;
        *out_auto  = 0u;
    } else {
        *out_roll  = __atomic_load_n((const volatile u32 *)(pi.data + UXER_SLATE_ROLL_OFF),  __ATOMIC_ACQUIRE);
        *out_scene = __atomic_load_n((const volatile u32 *)(pi.data + UXER_SLATE_SCENE_OFF), __ATOMIC_ACQUIRE);
        *out_take  = __atomic_load_n((const volatile u32 *)(pi.data + UXER_SLATE_TAKE_OFF),  __ATOMIC_ACQUIRE);
        *out_auto  = __atomic_load_n((const volatile u32 *)(pi.data + UXER_SLATE_AUTO_OFF),  __ATOMIC_ACQUIRE);
    }
    return 1;
}

static int deck_read_clean(u32 *out_mute) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXMB_XPAN_LEAF_VA, UXMB_XPAN_MAGIC, 1u, 6u, 9u, &pi)) return 0;
    *out_mute = __atomic_load_n((const volatile u32 *)(pi.data + UXER_XPAN_SWIPE_OFF), __ATOMIC_ACQUIRE) ? 1u : 0u;
    return 1;
}
static int deck_set_clean(u32 mute, u32 clear_ticks) {
    uxer_peer_info_t pi;
    if (!discover_peer_block(UXMB_XPAN_LEAF_VA, UXMB_XPAN_MAGIC, 1u, 6u, 9u, &pi)) return 0;
    __atomic_store_n((volatile u32 *)(pi.data + UXER_XPAN_SWIPE_OFF), mute ? 1u : 0u, __ATOMIC_RELEASE);
    __atomic_store_n((volatile u32 *)(pi.data + UXER_XPAN_CLEAR_OFF), clear_ticks, __ATOMIC_RELEASE);
    return 1;
}

static u64 resolve_libobj_base_cached(volatile struct uxer_data *d) {
    u64 lb = d->libobj_base;
    if (lb >= 0x10000ULL) return lb;
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    if (H.base < 0x10000ULL) return 0ULL;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0ULL;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0ULL;
    u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    if (!a || a <= LIBOBJ_INST) return 0ULL;
    lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 0ULL;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 0ULL;
    d->libobj_base = lb;
    return lb;
}

static int uxer_infra_lookup_ro(u64 cfg_tbl, u32 n_keys, u64 cache_tbl, u32 key_code, u32 *out_status) {
    i32 lo = 0, hi = (i32)n_keys - 1;
    while (lo <= hi) {
        i32 mid = lo + ((hi - lo) >> 1);
        u32 kc = *(const volatile u32 *)(cfg_tbl + (u64)(u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            u64 ent = cache_tbl + (u64)(u32)mid * 0x2CULL;
            if (out_status) *out_status = *(const volatile u32 *)(ent + 0x08ULL);
            return 1;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

/* 100% Read-Only Ver. 2.01 InfraInput key poller (libObj + 0x002EB6F8, 0 writes!) */
__attribute__((noinline))
static u32 read_natv_hw_keys(volatile struct uxer_data *d) {
    u64 lb = resolve_libobj_base_cached(d);
    if (lb < 0x10000ULL) return 0u;
    if (!prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) ||
        !prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) {
        return 0u;
    }
    u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
    if (inst < 0x10000ULL) return 0u;
    u64 cfg_tbl   = *(const volatile u64 *)(inst + 0x20ULL);
    u32 n_keys    = *(const volatile u32 *)(inst + 0x2CULL);
    u64 cache_tbl = *(const volatile u64 *)(inst + 0x38ULL);
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0u;

    static const u32 k_codes[7] = {
        UXER_PHY_KEY_CENTER, UXER_PHY_KEY_LEFT, UXER_PHY_KEY_RIGHT,
        UXER_PHY_KEY_UP, UXER_PHY_KEY_DOWN, UXER_PHY_KEY_MENU, UXER_PHY_KEY_TRASH
    };
    static const u32 k_bits[7] = {
        UXER_KM_CENTER, UXER_KM_LEFT, UXER_KM_RIGHT,
        UXER_KM_UP, UXER_KM_DOWN, UXER_KM_MENU, UXER_KM_TRASH
    };
    u32 held = 0u;
    for (u32 i = 0u; i < 7u; i++) {
        u32 st = 0u;
        if (uxer_infra_lookup_ro(cfg_tbl, n_keys, cache_tbl, k_codes[i], &st)) {
            if (((st + 0x80000004u) > 3u) && st == 1u) {
                held |= k_bits[i];
            }
        }
    }
    return held;
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    }
}

static void post_ux_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)ux_post_toast(H.base, UX_SRC_UX_ERGO, prio, accent, dur_ms,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
}

__attribute__((noinline))
static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct uxer_data *d = DATA();

    if (H.base < 0x10000ULL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0u;

    u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    if (!a || a <= LIBOBJ_INST) return 2u;
    u64 lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 0u;
    d->libobj_base = lb;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[UXER_NLABELS];
    for (u32 i = 0u; i < UXER_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + (u64)UXER_LABELS[i].va_a);
        u32 cb = *(const volatile u32 *)(H.base + (u64)UXER_LABELS[i].va_b);
        if (!((ca == UXER_LABELS[i].exp_a || (ca >> 24u) == 1u) &&
              (cb == UXER_LABELS[i].exp_b || (cb >> 24u) == 1u))) {
            return 4u;
        }
        int tid = mk((void *)table, UXER_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (tid == -1 || (((u32)tid) >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    long fd = sc3(UXER_NR_OPENAT, UXER_AT_FDCWD, (long)s_pm, 2L /* O_RDWR */);
    if (fd < 0L) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < UXER_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(UXER_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + (u64)UXER_LABELS[i].va_a)) != 4L ||
            sc4(UXER_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + (u64)UXER_LABELS[i].va_b)) != 4L) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(UXER_NR_CLOSE, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void ensure_labels(void) {
    volatile struct uxer_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_init_once();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}
#else
extern struct uxer_data g_uxer_host_data;
#define DATA() (&g_uxer_host_data)
extern u64  host_monotonic_ms(void);
extern u32  host_sysmode(void);
extern u32  host_active_sid(void);
extern u32  host_iso_idx(void);
extern int  host_send_iso_ipc(u32 iso_idx);
extern u32  host_disp_mode(u32 sm, u32 is_evf);
extern void host_imu_roll_pitch(i32 *r, i32 *p);
extern int  host_hw_hist128(u16 out[128]);
extern u32  host_creative_look(u32 *out_inh);
extern u32  host_peer_film_roll(void);
extern u32  host_peer_vitals_level(void);
extern u32  host_rec_active(void);
extern u32  host_peer_scope_mode(void);
extern u32  host_peer_swipe_mute(void);
extern u32  host_peer_hud_off(void);
extern u32  host_natv_hw_keys(void);
extern void host_post_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg);
extern void host_request_redraw(void);
extern void host_ensure_labels(void);

static u64  read_monotonic_ms(void) { return host_monotonic_ms(); }
static u32  read_sysmode(void) { return host_sysmode(); }
static u32  read_active_sid(void) { return host_active_sid(); }
static u32  read_rec_active(void) { return host_rec_active(); }
static u32  read_iso_idx_direct(void) { return host_iso_idx(); }
static int  send_volatile_iso_ipc(u32 idx) { return host_send_iso_ipc(idx); }
static u32  read_disp_mode_direct(u32 sm, u32 is_evf) { return host_disp_mode(sm, is_evf); }
static void read_imu_roll_pitch(i32 *r, i32 *p) { host_imu_roll_pitch(r, p); }
static int  read_hw_hist128(u16 out[128]) { return host_hw_hist128(out); }
static u32  read_creative_look_direct(u32 *inh) { return host_creative_look(inh); }
static u32  read_peer_film_roll(void) { return host_peer_film_roll(); }
static u32  read_peer_vitals_level_active(void) { return host_peer_vitals_level(); }
static u32  read_peer_scope_mode(void) { return host_peer_scope_mode(); }
static u32  read_peer_swipe_mute(void) { return host_peer_swipe_mute(); }
static u32  read_peer_hud_off(void) { return host_peer_hud_off(); }
static u32  read_natv_hw_keys(volatile struct uxer_data *d) { (void)d; return host_natv_hw_keys(); }
static void post_ux_toast(u32 p, u32 a, u32 d, const char *m) { host_post_toast(p, a, d, m); }
extern int host_deck_read_scope(u32 *out_mode);
extern int host_deck_commit_scope(u32 alias);
extern int host_deck_read_guide(u32 *out_mode);
extern int host_deck_commit_guide(u32 alias);
extern int host_deck_read_dsq(u32 *out_ratio);
extern int host_deck_commit_dsq(u32 alias);
extern int host_deck_read_film(u32 *out_row);
extern int host_deck_commit_film(u32 alias);
extern int host_deck_read_slate(u32 *out_roll, u32 *out_scene, u32 *out_take, u32 *out_auto);
extern int host_deck_read_clean(u32 *out_mute);
extern int host_deck_set_clean(u32 mute, u32 clear_ticks);

static void request_appfw_redraw(void) { host_request_redraw(); }
static void ensure_labels(void) { host_ensure_labels(); }
static int  deck_read_scope(u32 *m) { return host_deck_read_scope(m); }
static int  deck_commit_scope(u32 a) { return host_deck_commit_scope(a); }
static int  deck_read_guide(u32 *m) { return host_deck_read_guide(m); }
static int  deck_commit_guide(u32 a) { return host_deck_commit_guide(a); }
static int  deck_read_dsq(u32 *r) { return host_deck_read_dsq(r); }
static int  deck_commit_dsq(u32 a) { return host_deck_commit_dsq(a); }
static int  deck_read_film(u32 *r) { return host_deck_read_film(r); }
static int  deck_commit_film(u32 a) { return host_deck_commit_film(a); }
static int  deck_read_slate(u32 *ro, u32 *sc, u32 *tk, u32 *au) { return host_deck_read_slate(ro, sc, tk, au); }
static int  deck_read_clean(u32 *m) { return host_deck_read_clean(m); }
static int  deck_set_clean(u32 m, u32 ct) { return host_deck_set_clean(m, ct); }
#endif

/* Activate 43-icon Cinema Lab catalog by default (Row 2) on first open/lookup,
 * while strictly respecting an explicit Row 0 "Off" commit! */
static void uxer_ensure_natv_magic(volatile struct uxer_data *d) {
    if (__atomic_load_n(&d->natv.magic, __ATOMIC_ACQUIRE) == 0u) {
        d->natv.version = NATV_VERSION;
        __atomic_store_n(&d->natv.magic, NATV_MAGIC, __ATOMIC_RELEASE);
    }
}

static void uxer_ensure_defaults(volatile struct uxer_data *d) {
    uxer_ensure_natv_magic(d);
    if (__atomic_load_n(&d->defaults_applied, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->defaults_applied, &zero, 1u, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&d->commits, __ATOMIC_ACQUIRE) == 0u &&
            __atomic_load_n(&d->feature_mask, __ATOMIC_ACQUIRE) == 0u &&
            __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
            __atomic_store_n(&d->feature_mask, UXER_F_ICONS, __ATOMIC_RELEASE);
            __atomic_store_n(&d->last, 2u, __ATOMIC_RELEASE);
        }
    }
}

/* =========================================================================
 * Runtime Hook 1: MenuDataMgr::getItemIconId(mid) (from cave 0x01655C08)
 * ========================================================================= */
u32 uxer_hook_get_item_icon(u32 mid) {
    volatile struct uxer_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    uxer_ensure_defaults(d);
    u32 mask = __atomic_load_n(&d->feature_mask, __ATOMIC_ACQUIRE);
    u32 icon = uxer_lookup_menu_icon(mid, (mask & UXER_F_ICONS) != 0u);
    if (icon != 0u) d->icon_hits++;
    else            d->icon_misses++;
    return icon;
}

static u32 uxer_is_clean_sid(u32 sid) {
    return (sid == 2u || sid == 4u || sid == 9u || sid == 10u || sid == 11u) ? 1u : 0u;
}

static void uxer_expire_natv_card_locked(volatile struct natv_bus *bus, u64 now_ms) {
    if (bus->card.seq == 0u || bus->card.kind == NATV_KIND_NONE || bus->card.ttl_ms == 0u) return;
    u32 now32 = (u32)now_ms;
    if (now32 == 0u) now32 = 1u;
    if (bus->card.stamp_ms == 0u) {
        bus->card.stamp_ms = now32;
    } else if ((now32 - bus->card.stamp_ms) >= bus->card.ttl_ms) {
        bus->card.seq  = 0u;
        bus->card.kind = NATV_KIND_NONE;
        u32 nseq = bus->card_seq + 1u;
        if (nseq == 0u) nseq = 1u;
        __atomic_store_n(&bus->card_seq, nseq, __ATOMIC_RELEASE);
    }
}

static void uxer_tick_natv_ttl(volatile struct natv_bus *bus, u64 now_ms) {
    if (__atomic_load_n(&bus->card.seq, __ATOMIC_ACQUIRE) == 0u ||
        __atomic_load_n(&bus->card.ttl_ms, __ATOMIC_ACQUIRE) == 0u) return;
    if (!natv_bus_lock(bus)) return;
    uxer_expire_natv_card_locked(bus, now_ms);
    natv_bus_unlock(bus);
}

/* =========================================================================
 * Wave 42 LiveView Cinema Command Deck: Live Peer Snapshot & Main-UI Dispatch
 * ========================================================================= */
__attribute__((noinline))
static void uxer_deck_build_view(volatile struct uxer_data *d, u32 sm, uxer_deck_view_t *v) {
    v->sysmode = sm;
    u32 sel = __atomic_load_n(&d->deck_sel, __ATOMIC_ACQUIRE);
    v->sel = (sel < UXER_DECK_NTILES) ? sel : 0u;

    u32 val = 0u;
    int ok = deck_read_scope(&val);
    uxer_deck_fill_tile_scope(&v->tiles[UXER_DECK_TILE_SCOPES], ok, val);

    val = 0u;
    ok = deck_read_guide(&val);
    uxer_deck_fill_tile_guide(&v->tiles[UXER_DECK_TILE_GUIDES], ok, val);

    val = 0u;
    ok = deck_read_dsq(&val);
    uxer_deck_fill_tile_dsq(&v->tiles[UXER_DECK_TILE_DSQ], ok, val);

    val = 0u;
    ok = deck_read_film(&val);
    uxer_deck_fill_tile_film(&v->tiles[UXER_DECK_TILE_FILM], ok, val);

    u32 roll = 1u, scene = 1u, take = 1u, auto_log = 0u;
    ok = deck_read_slate(&roll, &scene, &take, &auto_log);
    uxer_deck_fill_tile_slate(&v->tiles[UXER_DECK_TILE_SLATE], ok, roll, scene, take, auto_log);

    val = 0u;
    ok = deck_read_clean(&val);
    uxer_deck_fill_tile_clean(&v->tiles[UXER_DECK_TILE_CLEAN], ok, val);
}

__attribute__((noinline))
static int uxer_deck_execute_tile(volatile struct uxer_data *d, u32 tile, u64 now_ms) {
    if (tile == UXER_DECK_TILE_SCOPES) {
        u32 cur = 0u;
        if (!deck_read_scope(&cur)) return 0;
        return deck_commit_scope(uxer_deck_next_scope_alias(cur));
    }
    if (tile == UXER_DECK_TILE_GUIDES) {
        u32 cur = 0u;
        if (!deck_read_guide(&cur)) return 0;
        return deck_commit_guide(uxer_deck_next_guide_alias(cur));
    }
    if (tile == UXER_DECK_TILE_DSQ) {
        u32 cur = 0u;
        if (!deck_read_dsq(&cur)) return 0;
        return deck_commit_dsq(uxer_deck_next_dsq_alias(cur));
    }
    if (tile == UXER_DECK_TILE_FILM) {
        u32 cur = 0u;
        if (!deck_read_film(&cur)) return 0;
        int ok = deck_commit_film(uxer_deck_next_film_alias(cur));
        /* Dismiss film_recipes' 3s bottom confirmation strip while Deck stays open (keep corner pill!) */
        if (__atomic_load_n(&d->natv.card.src_id, __ATOMIC_ACQUIRE) == NATV_SRC_RECIPE) {
            (void)natv_clear_card(&d->natv, NATV_SRC_RECIPE);
        }
        return ok;
    }
    if (tile == UXER_DECK_TILE_SLATE) {
        u32 roll = 1u, scene = 1u, take = 1u, auto_log = 0u;
        if (!deck_read_slate(&roll, &scene, &take, &auto_log)) return 0;
        if (roll == 0u)  roll  = 1u;
        if (scene == 0u) scene = 1u;
        if (take == 0u)  take  = 1u;
        __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
        struct natv_card c;
        natv_zero_card(&c);
        c.src_id = NATV_SRC_SLATE;
        c.kind   = NATV_KIND_CARD_CENTER;
        c.accent = NATV_ACCENT_GOLD;
        c.flags  = NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR | NATV_F_DISMISS_MENU |
                   NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
        c.ttl_ms = 0u;
        natv_copy_str(c.title, sizeof(c.title), "DIGITAL SLATE");
        {
            u32 p = 0u;
            c.line1[0] = '\0';
            p = uxer_append_str(c.line1, p, sizeof(c.line1), "ROLL R");
            p = uxer_deck_append_u2(c.line1, p, sizeof(c.line1), roll);
            p = uxer_append_str(c.line1, p, sizeof(c.line1), " * SC ");
            p = uxer_deck_append_u2(c.line1, p, sizeof(c.line1), scene);
            p = uxer_append_str(c.line1, p, sizeof(c.line1), " * TK ");
            (void)uxer_deck_append_u2(c.line1, p, sizeof(c.line1), take);
        }
        natv_copy_str(c.line2, sizeof(c.line2), auto_log ? "AUTO-LOG ON * READY" : "AUTO-LOG OFF * READY");
        natv_copy_str(c.line3, sizeof(c.line3), "OPTICAL CLAP * SYNC BEEP * JSON");
        natv_copy_str(c.hints, sizeof(c.hints), "[CTR] CLAP  [R] TK+1  [L] SC+1  [MENU] HIDE");
        (void)natv_publish_card(&d->natv, &c);
        /* Seed key router so the opening [CTR] press cannot misfire as an instant Clap */
        d->natv_ks.card_was_active = 1u;
        d->natv_ks.last_card_src   = NATV_SRC_SLATE;
        d->natv_ks.prev_held      |= UXER_KM_CENTER;
        d->natv_ks.last_key_ms     = now_ms;
        return 1;
    }
    if (tile == UXER_DECK_TILE_CLEAN) {
        u32 cur_mute = 0u;
        if (!deck_read_clean(&cur_mute)) return 0;
        u32 next_mute = cur_mute ? 0u : 1u;
        if (!deck_set_clean(next_mute, 2u)) return 0;
        if (next_mute != 0u) {
            /* Close Deck cleanly so the user sees 100% uninterrupted zero-icon Clean Glass */
            __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
        }
        return 1;
    }
    return 0;
}

/* =========================================================================
 * Runtime Hook 2: Main UI Thread Event Dispatcher (cave 0x01655C90+)
 *   - Wave 42 Cinema Command Deck (2x C2/Trash -> 3x2 Deck + D-pad/Center/Menu)
 *   - Wave 41 NATV Logical Event Neutralizer (clean_ui + ttl_ms guarded)
 *   - Wave 33 350 ms Double-Tap ISO Button -> Auto-ISO Toggle
 * ========================================================================= */
void uxer_hook_iso_event(void *ev_ptr) {
    if (!ev_ptr) return;
    volatile struct uxer_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    uxer_ensure_defaults(d);

    volatile u32 *ev_words = (volatile u32 *)ev_ptr;
    u32 ev_id = ev_words[2];
    u32 mask  = __atomic_load_n(&d->feature_mask, __ATOMIC_ACQUIRE);

    /* Wave 42 Block A: Active LiveView Cinema Command Deck key router & neutralizer */
    if (__atomic_load_n(&d->deck_open, __ATOMIC_ACQUIRE) != 0u) {
        u32 sm_d  = read_sysmode();
        u32 sid_d = read_active_sid();
        if (mask == 0u || (sm_d != 2u && sm_d != 3u) || !uxer_is_liveview_sid(sid_d) ||
            uxer_is_clean_sid(sid_d) != 0u || read_rec_active() != 0u) {
            __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
            request_appfw_redraw();
        } else {
            u32 is_rep = 0u;
            u32 dkey   = uxer_deck_match_ev_key(ev_id, &is_rep);
            if (dkey != NATV_KEY_NONE) {
                ev_words[2] = UXER_EV_NOOP_SENTINEL;
                d->deck_ev_neutralized++;
                u64 now_d = read_monotonic_ms();
                if (dkey == NATV_KEY_MENU) {
                    __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
                    d->deck_last_key_ms = now_d;
                    request_appfw_redraw();
                    return;
                }
                if (dkey == NATV_KEY_TRASH) {
                    if (ev_id == UXER_EV_TACT_DELETE_ON) {
                        uxer_c2_dtap_fsm_t c2_loc = d->c2_fsm;
                        if (uxer_c2_dtap_step(&c2_loc, now_d) != 0u) {
                            __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
                            request_appfw_redraw();
                        }
                        d->c2_fsm = c2_loc;
                    }
                    return;
                }
                if (!is_rep) {
                    u64 last_k = d->deck_last_key_ms;
                    if (last_k == 0ULL || now_d < last_k || (now_d - last_k) >= (u64)UXER_DECK_KEY_DEBOUNCE_MS) {
                        d->deck_last_key_ms = now_d;
                        if (dkey == NATV_KEY_CENTER) {
                            if (uxer_deck_execute_tile(d, __atomic_load_n(&d->deck_sel, __ATOMIC_ACQUIRE), now_d)) {
                                d->deck_actions++;
                            }
                        } else {
                            u32 nsel = uxer_deck_nav_step(__atomic_load_n(&d->deck_sel, __ATOMIC_ACQUIRE), dkey);
                            __atomic_store_n(&d->deck_sel, nsel, __ATOMIC_RELEASE);
                        }
                        request_appfw_redraw();
                    }
                }
                return;
            }
        }
    }

    /* Wave 41 NATV Logical Event Neutralizer: while an interactive NATV card is VISIBLE and captures
     * keys on LiveView (!rec_active), neutralize matching Sony logical events (0x20000001) so Menu/
     * ISO/Drive/ExpComp/Delete never fire underneath our active card!
     * Strictly honors clean_ui (swipe_mute / hud_off / DISP=No Info) and ticks ttl_ms expiry even
     * while hidden so invisible or expired cards NEVER swallow physical camera buttons! */
    if (__atomic_load_n(&d->natv.card.seq, __ATOMIC_ACQUIRE) != 0u) {
        if (__atomic_load_n(&d->natv.card.ttl_ms, __ATOMIC_ACQUIRE) != 0u) {
            uxer_tick_natv_ttl(&d->natv, read_monotonic_ms());
        }
        if (__atomic_load_n(&d->natv.card.seq, __ATOMIC_ACQUIRE) != 0u) {
            u32 sm_n = read_sysmode();
            if (sm_n == 2u || sm_n == 3u) {
                u32 sid_n = read_active_sid();
                if (uxer_is_liveview_sid(sid_n) != 0u && read_rec_active() == 0u) {
                    u32 is_clean_sid = uxer_is_clean_sid(sid_n);
                    u32 clean_ui     = (is_clean_sid != 0u ||
                                        read_peer_swipe_mute() != 0u ||
                                        read_peer_hud_off() != 0u) ? 1u : 0u;
                    u32 cflags = __atomic_load_n(&d->natv.card.flags, __ATOMIC_ACQUIRE);
                    u32 csrc   = __atomic_load_n(&d->natv.card.src_id, __ATOMIC_ACQUIRE);
                    if (!is_clean_sid && (!clean_ui || (cflags & NATV_F_HOLD_IN_CLEAN) != 0u)) {
                        u32 mkey = uxer_natv_match_ev_key(ev_id, cflags);
                        if (mkey != NATV_KEY_NONE) {
                            ev_words[2] = UXER_EV_NOOP_SENTINEL;
                            d->natv_ev_neutralized++;
                            if (mkey == NATV_KEY_MENU && csrc != 0u) {
                                /* Instant MENU dismissal even for ultra-short taps between display frames */
                                u64 now_m = read_monotonic_ms();
                                (void)natv_clear_card(&d->natv, csrc);
                                (void)natv_push_action(&d->natv, csrc, NATV_KEY_MENU);
                                d->natv_ks.last_key_ms     = now_m;
                                d->natv_ks.card_was_active = 0u;
                                d->natv_ks.last_card_src   = 0u;
                                d->natv_ks.prev_held      |= UXER_KM_MENU;
                                request_appfw_redraw();
                            }
                            return;
                        }
                    }
                }
            }
        }
    }

    /* Wave 42 Block C: 350 ms Double-Tap C2/Trash (0x02030001) -> Open Cinema Command Deck!
     * Single-tap stays 100% stock Sony! Requires LiveView (sm in {2,3}), !rec, !is_clean_sid,
     * no active NATV modal card, and non-Off menu_icons_ux state. */
    if (ev_id == UXER_EV_TACT_DELETE_ON) {
        if (mask == 0u || __atomic_load_n(&d->natv.card.seq, __ATOMIC_ACQUIRE) != 0u) return;
        u32 sm_c = read_sysmode();
        if (sm_c != 2u && sm_c != 3u) return;
        u32 sid_c = read_active_sid();
        d->last_sid = sid_c;
        if (!uxer_is_liveview_sid(sid_c) || uxer_is_clean_sid(sid_c) != 0u || read_rec_active() != 0u) return;
        u64 now_c = read_monotonic_ms();
        uxer_c2_dtap_fsm_t c2_loc = d->c2_fsm;
        u32 trig = uxer_c2_dtap_step(&c2_loc, now_c);
        d->c2_fsm = c2_loc;
        if (trig != 0u) {
            ev_words[2] = UXER_EV_NOOP_SENTINEL;
            d->deck_ev_neutralized++;
            if (__atomic_load_n(&d->deck_sel, __ATOMIC_ACQUIRE) >= UXER_DECK_NTILES) {
                __atomic_store_n(&d->deck_sel, 0u, __ATOMIC_RELEASE);
            }
            d->deck_last_key_ms = now_c;
            d->deck_opens++;
            __atomic_store_n(&d->deck_open, 1u, __ATOMIC_RELEASE);
            request_appfw_redraw();
        }
        return;
    }

    if ((mask & UXER_F_ISO_DTAP) == 0u) return;
    if (ev_id != UXER_EV_ISO_ON) return;

    u32 sm = read_sysmode();
    if (sm != 2u && sm != 3u) return;

    /* Allow tap 1 on LiveView and tap 2 on either LiveView or ISO popup (sid 0xD7) */
    u32 sid = read_active_sid();
    d->last_sid = sid;
    int in_lv  = (uxer_is_liveview_sid(sid) != 0u);
    int in_iso = (sid == UXER_SID_ISO_POPUP);
    if (!in_lv && !in_iso) return;

    /* Non-blocking LL/SC lock avoids re-entrancy */
    if (__atomic_exchange_n(&d->iso_busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;

    u64 now_ms  = read_monotonic_ms();
    u32 cur_iso = read_iso_idx_direct();
    if (cur_iso > UXER_ISO_MAX_IDX) {
        __atomic_store_n(&d->iso_busy, 0u, __ATOMIC_RELEASE);
        return;
    }
    u32 tgt_iso = cur_iso;
    uxer_iso_dtap_fsm_t fsm_local = d->iso_fsm;
    u32 act = uxer_iso_dtap_step(&fsm_local, now_ms, cur_iso, &tgt_iso);
    d->iso_fsm = fsm_local;

    if (act == UXER_DTAP_TO_AUTO || act == UXER_DTAP_TO_MANUAL) {
        /* Neutralize the 2nd tap on LiveView so no redundant ISO popup opens */
        if (in_lv) ev_words[2] = UXER_EV_NOOP_SENTINEL;
        d->iso_dtap_toggles++;
        d->last_target_iso = tgt_iso;
        if (send_volatile_iso_ipc(tgt_iso)) {
            d->iso_ipc_ok++;
            char tbuf[32];
            uxer_format_iso_toast(tbuf, sizeof(tbuf), tgt_iso);
            post_ux_toast(UX_PRIO_ACTION,
                          (tgt_iso == 0u) ? UX_ACCENT_TEAL : UX_ACCENT_CYAN,
                          UXER_TOAST_ISO_MS, tbuf);
            request_appfw_redraw();
        } else {
            d->iso_ipc_fail++;
        }
    }

    __atomic_store_n(&d->iso_busy, 0u, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Runtime Hook 3: Standardized 6-Arg OffBitmap Peer Compositor (`hdr.e_hook`)
 *   - Playback (sm == 4): Custom Film-Roll ID Badge with bespoke 14x12 film icon
 *   - LiveView (sm in {2, 3}): Simultaneous Histogram + 2-Axis Roll/Pitch Level
 *   - Probe convention: dst_virt == NULL returns 1 if active for this sm, 0 if idle!
 * ========================================================================= */
static void uxer_snapshot_natv(volatile struct natv_bus *bus,
                               struct natv_card *out_card,
                               struct natv_pill out_pills[NATV_MAX_PILLS],
                               u64 now_ms, int do_expiry) {
    natv_zero_card(out_card);
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        out_pills[i].seq = 0u;
        out_pills[i].text[0] = '\0';
    }
    if (!natv_bus_lock(bus)) return;

    if (bus->card.seq != 0u && bus->card.kind != NATV_KIND_NONE) {
        if (do_expiry) uxer_expire_natv_card_locked(bus, now_ms);
        if (bus->card.seq != 0u && bus->card.kind != NATV_KIND_NONE) {
            const volatile u8 *src = (const volatile u8 *)&bus->card;
            u8 *dst = (u8 *)out_card;
            for (u32 i = 0u; i < (u32)sizeof(*out_card); i++) dst[i] = src[i];
        }
    }
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (bus->pills[i].seq != 0u && bus->pills[i].text[0] != '\0') {
            const volatile u8 *src = (const volatile u8 *)&bus->pills[i];
            u8 *dst = (u8 *)&out_pills[i];
            for (u32 b = 0u; b < (u32)sizeof(out_pills[i]); b++) dst[b] = src[b];
        }
    }
    natv_bus_unlock(bus);
}

u32 uxer_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h,
                          u32 rowpx, u32 fmt, u32 sm) {
    volatile struct uxer_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    uxer_ensure_natv_magic(d);
    u32 mask = __atomic_load_n(&d->feature_mask, __ATOMIC_ACQUIRE);

    u32 sid = read_active_sid();
    d->last_sid = sid;

    /* Auto-close Cinema Command Deck immediately if camera leaves LiveView Shooting */
    if (sm != 2u && sm != 3u && __atomic_load_n(&d->deck_open, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
    }

    /* Mode A: Playback (sm == 4) -> Custom Film-Roll ID Badge */
    if (sm == 4u) {
        if ((mask & UXER_F_PB_BADGE) == 0u) return 0u;
        if (!uxer_is_playback_badge_sid(sid)) return 0u;
        u32 roll = read_peer_film_roll();
        u32 cl_inh = 1u;
        u32 cl_val = read_creative_look_direct(&cl_inh);
        char label[32];
        u16 accent = UXER_C_BORDER_SLATE;
        if (uxer_format_film_badge(roll, cl_val, cl_inh, label, sizeof(label), &accent) == 0u) {
            return 0u;
        }
        if (!dst_virt) return 1u; /* Probe query: active in Playback! */
        d->last_pb_roll = roll;
        d->last_pb_cl   = cl_val;
        if (uxer_render_playback_film_badge(dst_virt, bmp_w, bmp_h, rowpx, fmt, label, accent)) {
            d->pb_badge_draws++;
            return 1u;
        }
        return 0u;
    }

    /* Mode B: LiveView (sm in {2, 3}) -> Wave 42 Cinema Command Deck + Unified NATV + Legend + Dual-DISP */
    if (sm == 2u || sm == 3u) {
        if (!uxer_is_liveview_sid(sid)) {
            if (__atomic_load_n(&d->deck_open, __ATOMIC_ACQUIRE) != 0u) {
                __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
            }
            return 0u;
        }
        u32 is_clean_sid = uxer_is_clean_sid(sid);
        u32 swipe_mute   = read_peer_swipe_mute();
        u32 hud_off      = read_peer_hud_off();
        u32 clean_ui     = (swipe_mute != 0u || hud_off != 0u || is_clean_sid != 0u) ? 1u : 0u;
        u32 rec_active   = read_rec_active();
        u32 scope_mode   = read_peer_scope_mode();
        u32 scope_active = (scope_mode != 0u) ? 1u : 0u;
        u32 astro_red    = (scope_mode == 10u) ? 1u : 0u;

        /* Wave 42: Active LiveView Cinema Command Deck (auto-closes on REC, DISP=No Info, or Row 0 Off) */
        u32 deck_vis = __atomic_load_n(&d->deck_open, __ATOMIC_ACQUIRE) ? 1u : 0u;
        if (deck_vis && (rec_active != 0u || is_clean_sid != 0u || mask == 0u)) {
            __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
            deck_vis = 0u;
        }
        if (deck_vis) {
            d->natv_ks.card_was_active = 0u;
            d->natv_ks.last_card_src   = 0u;
            if (!dst_virt) return 1u; /* Probe query: Deck active! */
            uxer_deck_view_t dview;
            uxer_deck_build_view(d, sm, &dview);
            if (uxer_render_command_deck(dst_virt, bmp_w, bmp_h, rowpx, fmt, &dview)) {
                d->deck_draws++;
                return 1u;
            }
            return 0u;
        }

        /* 1. Snapshot NATV card & corner pills (runs EVEN when feature_mask == 0!).
         *    Always tick ttl_ms expiry even on probe (dst_virt == NULL) and even while hidden by
         *    clean_ui / rec_active so timed cards never linger in the background! */
        int need_ttl = (__atomic_load_n(&d->natv.card.seq, __ATOMIC_ACQUIRE) != 0u &&
                        __atomic_load_n(&d->natv.card.ttl_ms, __ATOMIC_ACQUIRE) != 0u);
        u64 now_ms = (dst_virt || need_ttl) ? read_monotonic_ms() : 0ULL;
        struct natv_card card;
        struct natv_pill pills[NATV_MAX_PILLS];
        uxer_snapshot_natv(&d->natv, &card, pills, now_ms, (dst_virt || need_ttl) ? 1 : 0);

        u32 card_vis = (card.seq != 0u && card.kind != NATV_KIND_NONE) ? 1u : 0u;
        if (card_vis && rec_active && (card.flags & NATV_F_AUTO_HIDE_REC) != 0u) card_vis = 0u;
        if (card_vis && is_clean_sid) card_vis = 0u;
        if (card_vis && clean_ui && (card.flags & NATV_F_HOLD_IN_CLEAN) == 0u) card_vis = 0u;

        /* Count visible passive corner pills (yield automatically to Swipe Clean View, HUD=Off, Astro Red) */
        u32 pills_vis = 0u;
        if (!clean_ui && !astro_red) {
            for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
                if (pills[i].seq != 0u && pills[i].text[0] != '\0') {
                    if (!rec_active || (pills[i].flags & NATV_PF_SHOW_REC) != 0u) {
                        pills_vis++;
                    }
                }
            }
        }

        /* Vertical EL Zone (mode 9) / False Color (mode 4) / IRE Spectrum (mode 5) right-edge legend */
        u32 legend_vis = (!clean_ui && (scope_mode == 4u || scope_mode == 5u || scope_mode == 9u)) ? 1u : 0u;

        /* Existing Dual-DISP plan (gated by UXER_F_DUAL_DISP & yields cleanly to centered NATV cards) */
        uxer_dual_plan_t plan;
        plan.draw_level = 0u;
        plan.draw_hist  = 0u;
        if ((mask & UXER_F_DUAL_DISP) != 0u && !hud_off && !astro_red) {
            u32 dmode = __atomic_load_n(&d->dual_mode, __ATOMIC_ACQUIRE);
            if (dmode != UXER_DUAL_OFF) {
                u32 is_evf = uxer_is_evf_sid(sid);
                u32 disp_m = read_disp_mode_direct(sm, is_evf);
                d->last_disp_mode = disp_m;
                plan = uxer_plan_dual_disp(
                    dmode, disp_m, is_clean_sid, swipe_mute,
                    read_peer_vitals_level_active(), scope_active);
                if (card_vis && card.kind != NATV_KIND_STRIP_BOTTOM) plan.draw_level = 0u;
                if (card_vis && card.kind == NATV_KIND_STRIP_BOTTOM) plan.draw_hist  = 0u;
            }
        }

        if (!card_vis && pills_vis == 0u && !legend_vis && !plan.draw_level && !plan.draw_hist) {
            d->natv_ks.card_was_active = 0u;
            d->natv_ks.last_card_src   = 0u;
            if (dst_virt) {
                d->natv.active_kind  = 0u;
                d->natv.active_pills = 0u;
            }
            return 0u;
        }
        if (!dst_virt) return 1u; /* Probe query: active in LiveView! */

        /* 2. Hardware Key Router via read-only InfraInput singleton (LiveView & !rec_active) */
        if (card_vis && !rec_active) {
            u32 held = read_natv_hw_keys(d);
            uxer_natv_key_state_t ks_local = d->natv_ks;
            u32 routed = uxer_natv_key_step(&d->natv, &ks_local, held, now_ms, 1u, card.src_id, card.flags);
            d->natv_ks = ks_local;
            if (routed == NATV_KEY_MENU) {
                card_vis = 0u;
                request_appfw_redraw();
            }
        } else {
            d->natv_ks.card_was_active = 0u;
            d->natv_ks.last_card_src   = 0u;
        }

        /* 3. Composite in clean z-order: Dual-DISP -> Scale Legend -> Corner Pills -> Primary NATV Card */
        u32 drawn = 0u;
        if (plan.draw_level) {
            i32 roll_d10 = 0, pitch_d10 = 0;
            read_imu_roll_pitch(&roll_d10, &pitch_d10);
            if (uxer_render_2axis_level(dst_virt, bmp_w, bmp_h, rowpx, fmt, roll_d10, pitch_d10)) {
                d->dual_level_draws++;
                drawn = 1u;
            }
        }
        if (plan.draw_hist) {
            u16 bins[128];
            if (read_hw_hist128(bins) &&
                uxer_render_hw_histogram(dst_virt, bmp_w, bmp_h, rowpx, fmt, bins)) {
                d->dual_hist_draws++;
                drawn = 1u;
            }
        }
        if (legend_vis) {
            if (uxer_render_scope_scale_legend(dst_virt, bmp_w, bmp_h, rowpx, fmt, scope_mode)) {
                d->legend_draws++;
                drawn = 1u;
            }
        }
        u32 drawn_pills = 0u;
        if (pills_vis > 0u) {
            drawn_pills = uxer_render_natv_pills(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                                 pills, rec_active, legend_vis ? 38u : 0u);
            if (drawn_pills > 0u) drawn = 1u;
        }
        u32 natv_drew = (drawn_pills > 0u) ? 1u : 0u;
        if (card_vis) {
            if (uxer_render_natv_card(dst_virt, bmp_w, bmp_h, rowpx, fmt, &card)) {
                drawn = 1u;
                natv_drew = 1u;
            }
        }
        d->natv.active_kind  = card_vis ? card.kind : 0u;
        d->natv.active_pills = drawn_pills;
        if (natv_drew) d->natv.render_draws++;
        return drawn;
    }

    return 0u;
}

/* =========================================================================
 * Menu Callbacks (Pinned uxer_avail @ +0x40; Lock-Free 0-Syscall uxer_get!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#endif
u32 uxer_avail(void) {
    uxer_ensure_defaults(DATA());
    ensure_labels();
    return 0u; /* Always available in Stills & Movie */
}

u32 uxer_cond(void) {
    uxer_ensure_defaults(DATA());
    ensure_labels();
    return 1u;
}

/* Lock-free, 0-syscall getter returning active row index 0..7 (exact 1-to-1 Sony menu radio bijection!) */
u32 uxer_get(void) {
    volatile struct uxer_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= UXER_NROWS) return st - 1u;
    u32 r = __atomic_load_n(&d->last, __ATOMIC_ACQUIRE);
    return (r < UXER_NROWS) ? r : 0u;
}

void uxer_set(u32 raw) {
    uxer_ensure_defaults(DATA());
    ensure_labels();
    if (raw < UXER_NROWS) {
        __atomic_store_n(&DATA()->staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

/*
 * 8 Clean Deterministic Daily Ergonomics Profiles (Row 0 strictly plain "Off"):
 *   0: Off                 -> 0 features, zero runtime hook overhead
 *   1: All UX Pro          -> Icons + Playback Film Badge + 2x ISO Auto-ISO + Dual Hist+Level (Auto Pair)
 *   2: Cinema Menu Icons   -> Curated 70x60 Sony UXC icons across all 42 Cinema Lab items
 *   3: Playback Film Badge -> Active Film Roll stock badge + 14x12 35mm canister icon in Playback
 *   4: 2x ISO -> Auto-ISO  -> 350 ms double-tap ISO button volatile Auto-ISO <-> Manual toggle
 *   5: Dual Hist + Level   -> Auto-Pair 2-Axis Level on DISP=Hist & 128-bin HW Hist on DISP=Level
 *   6: Icons+Badge+Dual    -> Icons + Playback Film Badge + Dual Hist+Level (2x ISO cleanly OFF!)
 *   7: All + Always H+L    -> All 4 UX features + Always-Both Histogram & 2-Axis Level on LiveView
 */
u32 uxer_commit(u32 alias) {
    volatile struct uxer_data *d = DATA();
    ensure_labels();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);

    u32 row = UXER_NONE;
    for (u32 k = 0u; k < UXER_NROWS; k++) {
        if (UXER_ALIASES[k] == alias) { row = k; break; }
    }
    if (row >= UXER_NROWS) return 0u;

    u32 m  = 0u;
    u32 dm = UXER_DUAL_OFF;
    u32 acc = UX_ACCENT_CYAN;
    const char *msg = "MENU ICONS & UX * OFF";

    if (row == 0u) {
        m   = 0u;
        dm  = UXER_DUAL_OFF;
        acc = UX_ACCENT_SLATE;
        msg = "MENU ICONS & UX * OFF";
        __atomic_store_n(&d->deck_open, 0u, __ATOMIC_RELEASE);
    } else if (row == 1u) {
        m   = UXER_F_ALL;
        dm  = UXER_DUAL_AUTO_PAIR;
        acc = UX_ACCENT_TEAL;
        msg = "UX PRO * ICONS+ROLL+2xISO+DUAL";
    } else if (row == 2u) {
        m   = UXER_F_ICONS;
        dm  = UXER_DUAL_OFF;
        acc = UX_ACCENT_TEAL;
        msg = "CINEMA MENU ICONS * 43 ON";
    } else if (row == 3u) {
        m   = UXER_F_PB_BADGE;
        dm  = UXER_DUAL_OFF;
        acc = UX_ACCENT_GOLD;
        msg = "PLAYBACK ROLL ID BADGE * ON";
    } else if (row == 4u) {
        m   = UXER_F_ISO_DTAP;
        dm  = UXER_DUAL_OFF;
        acc = UX_ACCENT_CYAN;
        msg = "2x ISO -> AUTO-ISO * ON";
    } else if (row == 5u) {
        m   = UXER_F_DUAL_DISP;
        dm  = UXER_DUAL_AUTO_PAIR;
        acc = UX_ACCENT_CYAN;
        msg = "DUAL-DISP HIST+LEVEL * AUTO";
    } else if (row == 6u) {
        m   = UXER_F_ICONS | UXER_F_PB_BADGE | UXER_F_DUAL_DISP;
        dm  = UXER_DUAL_AUTO_PAIR;
        acc = UX_ACCENT_GOLD;
        msg = "UX * ICONS + ROLL ID + DUAL";
    } else {
        m   = UXER_F_ALL;
        dm  = UXER_DUAL_ALWAYS_BOTH;
        acc = UX_ACCENT_TEAL;
        msg = "UX PRO * ALWAYS HIST+LEVEL";
    }

    __atomic_store_n(&d->defaults_applied, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->dual_mode,    dm,  __ATOMIC_RELEASE);
    __atomic_store_n(&d->feature_mask, m,   __ATOMIC_RELEASE);
    __atomic_store_n(&d->last,         row, __ATOMIC_RELEASE);
    d->commits++;
    post_ux_toast(UX_PRIO_ACTION, acc, UXER_TOAST_STD_MS, msg);
    request_appfw_redraw();
    return 1u;
}
