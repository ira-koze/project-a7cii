/*
 * arcade_optin_block.c — Opt-In Camera Arcade Level 37 Runtime PIC Block
 *                        (`arcade_optin_c2_v1`, Levels 36/37/38, Strictly Opt-In `--arcade`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A980D8 (didx=0x0172, grp=367 < 1425, sid=0x060E [unique!],
 *                  en9=0->1, scr20=0x02E1, scr24=0x00F0->0x04B7, stmv=(1,1), nrows 8->6,
 *                  in_tab=0, sole parent cont cid=0x016E @ 0x05A60218 with vis4c=0, vis4e=0!)
 *   - Native Rows: First 6 contiguous rows 0x05A8C638..0x05A8C9D0 (aliases 1273..1278,
 *                  grp=367 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
 *   - RX Cave    : Disjoint AP RX cave 0x01655400..0x016554FF (~176 B in dead .rela.dyn tail),
 *                  hooking appFw+0x0179A20C (`bl #0x01E7A054` -> `tramp_arcade_key_guard`)!
 *                  Zero collision with menu_icons_ux (0x01E79E88 / 0x01655C00) or ANY peer!
 *   - OffBitmap  : Standardized 6-arg peer hook at hdr.e_hook (+0x34), magic 0x44435241 ('ARCD'),
 *                  version 1, discovered lock-free via LEAF_VA + 0xA8 by xpan_stills_c2_v1!
 *   - Input Read : 100% read-only lock-free polling of Ver. 2.01 libObj.so InfraInput singleton
 *                  (libObj + 0x002EB6F8 -> cfg_tbl [+0x20, stride 0x30] & cache_tbl [+0x38, stride 0x2C])
 *                  with exact Ver. 2.01 key_codes proven from appFw.so 0x058C1408 + 0x03706E98!
 *   - Toast Bus  : Lock-free UXMB v1 (`UX_SRC_ARCADE = 41u`)
 *   - ISA Safety : 100% volatile RAM-only, 0 NVRAM, 0 NAND, 0 paid licenses, 0 ADRP, 0 LSE,
 *                  0 FP-arith, 0 FP/SIMD regs, lock-free arcade_get(), bounded 8 KB lazy scratch
 *                  (`mmap_live == 0` when Off/Exited/L38!), instant Menu/REC/Playback/Off/L38 auto-exit!
 */
#include "arcade_optin_core.h"

typedef ar_u8  u8;
typedef ar_u16 u16;
typedef ar_u32 u32;
typedef ar_i32 i32;
typedef ar_u64 u64;
typedef ar_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void *(*cpw_inst_t)(void);
typedef void  (*cpw_hide_t)(void *mgr, u32 hide);
typedef u32   (*touch_prep_t)(void *mgr, u32 key_id, const void *raw_pkt);

/* Verified Ver. 2.01 appFw 0x034C7D98 adf_sys_request Speaker SFX ABI (0 NVRAM!) */
struct arcade_adf_req_in {
    u32 kind_id; /* +0x00: 2=SHA, 3=KASHA, 4=FOCUSLOCK, 5=RECSTART, 6=RECSTOP */
    u32 arg1;    /* +0x04: 1=play */
    u8  sync;    /* +0x08: 1=synchronous UIPC ACK */
    u8  pad[3];  /* +0x09 */
};
_Static_assert(sizeof(struct arcade_adf_req_in) == 0x0Cu, "arcade_adf_req_in size");
typedef void  (*arcade_adf_request_t)(const struct arcade_adf_req_in *in, u32 *out_err);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct arcade_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "arcade_optin_pool.h"
#else
#ifndef ARCADE_NLABELS
#define ARCADE_NLABELS 7u
static const u32 ARCADE_ALIASES[ARCADE_NROWS] = {
    1273u, 1274u, 1275u, 1276u, 1277u, 1278u
};
#endif
#endif

#include "ux_toast_bus.h"

#ifndef UX_SRC_ARCADE
#define UX_SRC_ARCADE            41u
#endif

#define ARCADE_WORKER_STOPPED    0u
#define ARCADE_WORKER_STARTING   1u
#define ARCADE_WORKER_RUNNING    2u

/* Verified Ver. 2.01 LiveView shooting screen IDs (LCD 3:2 + EVF 4:3; excludes Menu/Fn/Dialogs/Playback) */
#define ARCADE_LCD_SID_MASK      0x00805A2Du
#define ARCADE_EVF_SID_MASK      0x01002412u

/* Disassembly-proven Ver. 2.01 Sony ILCE-7CM2 physical InfraInput key_codes (appFw 0x058C1408 + 0x03706E98) */
#define PHY_KEY_TACT_UP          0x00000003u /* log 0x0002 UIBIZ_KEY_TACT_UP */
#define PHY_KEY_TACT_LEFT        0x00000015u /* log 0x0004 UIBIZ_KEY_TACT_LEFT */
#define PHY_KEY_TACT_DOWN        0x00000030u /* log 0x0006 UIBIZ_KEY_TACT_DOWN */
#define PHY_KEY_TACT_CUSTOM      0x00000066u /* log 0x000E UIBIZ_KEY_TACT_CUSTOM (C1) */
#define PHY_KEY_TACT_MENU        0x000001ABu /* log 0x0013 UIBIZ_KEY_TACT_MENU */
#define PHY_KEY_TACT_ENTER       0x000001ACu /* log 0x0014 UIBIZ_KEY_TACT_ENTER (Center) */
#define PHY_KEY_TACT_RIGHT       0x000001AFu /* log 0x0016 UIBIZ_KEY_TACT_RIGHT */
#define PHY_KEY_TACT_STARTSTOP   0x000001F0u /* log 0x001C UIBIZ_KEY_TACT_STARTSTOP (REC) */
#define PHY_KEY_TACT_PLAY        0x000001F7u /* log 0x0022 UIBIZ_KEY_TACT_PLAY */
#define PHY_KEY_TACT_DELETE      0x000001F8u /* log 0x0023 UIBIZ_KEY_TACT_DELETE (Trash/C2) */
#define PHY_KEY_TACT_CUSTOM2     0x000070E7u /* log 0x00DF UIBIZ_KEY_TACT_CUSTOM2 (C2) */

/* Disassembly-proven Ver. 2.01 wheel / dial physical key_codes (libObj InfraDial -> InfraInput cache) */
#define PHY_DIAL_KURU_LEFT       0x10000000u /* log 0x02D8 Control Wheel CCW */
#define PHY_DIAL_KURU_RIGHT      0x10000001u /* log 0x02D9 Control Wheel CW */
#define PHY_DIAL_WHEEL_LEFT      0x10000003u /* log 0x02DA Rear/Main Dial CCW */
#define PHY_DIAL_WHEEL_RIGHT     0x10000004u /* log 0x02DB Rear/Main Dial CW */
#define PHY_DIAL_WHEEL2_LEFT     0x10000009u /* log 0x02E0 Front/Sub Dial CCW */
#define PHY_DIAL_WHEEL2_RIGHT    0x1000000Au /* log 0x02E1 Front/Sub Dial CW */
#define PHY_DIAL_REAR_SIGNED     0x10000016u /* log 0x02EA Rear Dial signed status (<0 CCW, >0 CW) */
#define PHY_DIAL_FRONT_SIGNED    0x1000001Cu /* log 0x02F5 Front Dial signed status */
#define PHY_DIAL_CTRL_SIGNED     0x1000001Du /* log 0x02F6 Control Wheel signed status */

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(0x05A980D8UL, 'ARCD', 1)`):
 *   +0x00: magic      = 'ARCD' (0x44435241)
 *   +0x04: version    = 1
 *   +0x08: base       = appFw.so load base
 *   +0x10: data       = 4 KB RW anonymous volatile control page
 *   +0x18: e_avail    = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x30: e_worker   = arcade_worker_main
 *   +0x34: e_hook     = arcade_render_offbitmap (exact 6-arg peer_offbmp_render_fn_t)
 *   +0x38: e_teardown = arcade_teardown_sync (called by L38 loader for guaranteed cleanup)
 */
struct arcade_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: arcade_worker_main */
    u32 e_hook;         /* +0x34: arcade_render_offbitmap */
    u32 e_teardown;     /* +0x38: arcade_teardown_sync */
    u32 e_key_hook;     /* +0x3c: arcade_hook_key_event (called by RX cave 0x01655400) */
};

_Static_assert(sizeof(struct arcade_hdr) == 0x40u, "arcade_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct arcade_hdr, magic)      == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct arcade_hdr, version)    == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct arcade_hdr, base)       == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct arcade_hdr, data)       == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct arcade_hdr, e_avail)    == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct arcade_hdr, e_worker)   == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct arcade_hdr, e_hook)     == 0x34u, "hdr.e_hook");
_Static_assert(__builtin_offsetof(struct arcade_hdr, e_teardown) == 0x38u, "hdr.e_teardown");
_Static_assert(__builtin_offsetof(struct arcade_hdr, e_key_hook) == 0x3cu, "hdr.e_key_hook");

#define ARCADE_SCRATCH_MMAP_BYTES (((sizeof(arcade_scratch_t)) + 4095ULL) & ~4095ULL)
_Static_assert(ARCADE_SCRATCH_MMAP_BYTES <= 16384ULL, "Lazy anonymous scratch must stay <= 16 KB!");

/*
 * 4 KB anonymous RW volatile control region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 read-only diagnostics.
 */
struct arcade_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0..5 (ARCADE_MODE_*) */
    u32 phase;              /* +0x28 (dw[10]): 0=OFF, 1=ARMED, 2=ACTIVE, 3=WIPE */
    u32 ready_seq;          /* +0x2c (dw[11]): bumped on active tick; 0 when OFF/Wiped */
    u32 mmap_live;          /* +0x30 (dw[12]): live anonymous mmap count (0 when Off/L38!) */
    u32 exit_reason;        /* +0x34 (dw[13]): ARCADE_EXIT_* */
    u32 frames_rendered;    /* +0x38 (dw[14]) */
    u32 ticks;              /* +0x3c (dw[15]) */
    u32 last_score;         /* +0x40 (dw[16]) */
    u32 high_score;         /* +0x44 (dw[17]) */
    u32 input_events;       /* +0x48 (dw[18]) */
    u32 teardown_ok;        /* +0x4c (dw[19]) */

    /* 0x50+: Synchronization, input edge memory & label cache */
    u32 render_inflight;    /* atomic active render count blocking premature munmap */
    u32 state_lock;         /* ARMv8.0 LL/SC lock protecting scratch step vs render */
    u32 wipe_frames;        /* remaining clean framebuffer wipe frames (2 -> 1 -> 0) */
    u32 prev_btn_held;
    u32 wheel_init;
    u32 prev_wheel_rep[9];    /* repeat counters for 6 discrete + 3 signed dial channels */
    u32 prev_wheel_status[9]; /* latched status baseline (libObj does NOT clear dial status!) */
    u32 last_sm;
    u32 last_sid;
    u32 last_rec;
    u32 worker_spawns;
    u32 worker_exits;
    u32 wakeup_calls;
    u32 armed_ticks;
    u32 hook_held;          /* lock-free bitmask latched by arcade_hook_key_event */
    u32 hook_pressed_latch; /* lock-free rising-edge bitmask drained per worker tick */
    i32 hook_wheel_accum;   /* lock-free signed dial ticks accumulated by key-guard hook */
    u32 hook_dial_suppress; /* avoids double-counting InfraInput dial poll after hook tick */
    u32 swallowed_events;   /* telemetry: total gameplay keys/dials swallowed before LiveView */
    u32 exit_pass_events;   /* telemetry: total MENU/REC/PLAY auto-exit passthroughs */
    u32 prev_comb_held;     /* combined held baseline for rising-edge dedup */
    u32 cp_widget_hidden;   /* 1 while CP exposure widgets hidden via osd_transfer_sender::hideCpWidget */
    u32 cp_widget_orig;     /* original *(mgr + 0x50) value captured before hiding */
    u32 sfx_calls;          /* total gated hardware speaker SFX cues fired via 0x034C7D98 */
    u32 sfx_muted_skips;    /* cues skipped due to Silent Mode / Audio Signals Off / User Mute */
    u32 sfx_cooldown;       /* rate-limit ticks (>= 4 ticks between UIPC calls) */
    u32 last_silent_mode;   /* cached Ver. 2.01 Silent Mode (0=ON muted, 1=OFF audible) */
    u32 last_audio_sig;     /* cached Ver. 2.01 Audio Signals (0=ON, 1=SHUTTER, 2=OTHER, 3=OFF) */
    u32 touch_lock;         /* fast ARMv8.0 spinlock protecting touch_tr (<50 ns, 0 sleeps) */
    u32 touch_events;       /* telemetry: total capacitive multi-touch packets captured */
    u32 touch_move_events;  /* telemetry: MOVE/DRAG touch packets captured */
    u32 touch_last_state;   /* telemetry: last raw Sony touch packet state (pkt+0x08) */
    ar_touch_tracker_t touch_tr;

    u64 scratch_ptr;        /* volatile pointer to lazy arcade_scratch_t (0 when unmapped!) */
    u64 libobj_base;
    u64 rec[2u * ARCADE_NLABELS];
};

_Static_assert(__builtin_offsetof(struct arcade_data, shutdown)        == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct arcade_data, worker_state)    == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct arcade_data, mode)            == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct arcade_data, phase)           == 0x28u, "dw[10] phase");
_Static_assert(__builtin_offsetof(struct arcade_data, ready_seq)       == 0x2cu, "dw[11] ready_seq");
_Static_assert(__builtin_offsetof(struct arcade_data, mmap_live)       == 0x30u, "dw[12] mmap_live");
_Static_assert(__builtin_offsetof(struct arcade_data, exit_reason)     == 0x34u, "dw[13] exit_reason");
_Static_assert(__builtin_offsetof(struct arcade_data, teardown_ok)     == 0x4cu, "dw[19] teardown_ok");
_Static_assert(__builtin_offsetof(struct arcade_data, touch_events)    == 0x104u, "touch_events @ +0x104");
_Static_assert(__builtin_offsetof(struct arcade_data, touch_move_events) == 0x108u, "touch_move_events @ +0x108");
_Static_assert(__builtin_offsetof(struct arcade_data, touch_last_state)  == 0x10cu, "touch_last_state @ +0x10c");
_Static_assert(sizeof(struct arcade_data) <= 4096u, "arcade_data must fit inside 4 KB page");

/* Lock-free Ver. 2.01 LiveView screen classifier & ScreenManager z-order resolver */
static u32 ar_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((ARCADE_LCD_SID_MASK | ARCADE_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

#ifdef HOST_TEST
__attribute__((unused))
#endif
static u32 ar_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                     const volatile u64 *ctrl3,
                                     const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !ar_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !ar_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !ar_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

/* Pure read-only binary search mirroring Ver. 2.01 libObj.so 0x000CE77C + 0x000CE7D0 (0 locks!) */
static inline int ar_infra_status_valid(u32 status) {
    /* Exact Ver. 2.01 validity predicate (appFw 0x01795fcc & libObj 0x000ce924): rejects 0x7ffffffc..0x7fffffff */
    return ((status + 0x80000004u) > 3u) ? 1 : 0;
}

__attribute__((noinline))
static int ar_infra_lookup_ro(u64 cfg_tbl, u32 n_keys, u64 cache_tbl,
                              u32 key_code, u32 *out_status, u32 *out_rep) {
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return 0;
    i32 lo = 0;
    i32 hi = (i32)n_keys - 1;
    while (lo <= hi) {
        i32 mid = lo + ((hi - lo) >> 1);
        u32 kc = *(const volatile u32 *)(cfg_tbl + (u64)(u32)mid * 0x30ULL + 0x08ULL);
        if (kc == key_code) {
            u64 ent = cache_tbl + (u64)(u32)mid * 0x2CULL;
            if (out_status) *out_status = *(const volatile u32 *)(ent + 0x08ULL);
            if (out_rep)    *out_rep    = *(const volatile u32 *)(ent + 0x20ULL);
            return 1;
        }
        if (kc < key_code) lo = mid + 1;
        else               hi = mid - 1;
    }
    return 0;
}

/* 100% Read-Only Lock-Free Physical Button & Wheel Decoder over Ver. 2.01 InfraInput Tables.
 * Ver. 2.01 libObj.so:0x000d0860..0x000d0c8c proves cache_tbl (+0x08 status) latches the last
 * dial click and does NOT auto-clear to 0 when spinning stops! Therefore we baseline both
 * prev_wheel_rep[9] and prev_wheel_status[9] on first_init and emit wstep strictly on an
 * actual edge/delta (rep != prev_rep || st != prev_st) while valid & non-zero. */
#ifdef HOST_TEST
__attribute__((noinline, unused))
#else
__attribute__((noinline))
#endif
static void ar_poll_infra_tables(volatile struct arcade_data *d,
                                 u64 cfg_tbl, u32 n_keys, u64 cache_tbl,
                                 arcade_input_t *out) {
    static const u32 k_btn_codes[11] = {
        PHY_KEY_TACT_UP, PHY_KEY_TACT_DOWN, PHY_KEY_TACT_LEFT, PHY_KEY_TACT_RIGHT,
        PHY_KEY_TACT_ENTER, PHY_KEY_TACT_CUSTOM, PHY_KEY_TACT_CUSTOM2, PHY_KEY_TACT_DELETE,
        PHY_KEY_TACT_MENU, PHY_KEY_TACT_PLAY, PHY_KEY_TACT_STARTSTOP
    };
    static const u32 k_btn_bits[11] = {
        AR_BTN_UP, AR_BTN_DOWN, AR_BTN_LEFT, AR_BTN_RIGHT,
        AR_BTN_ACTION, AR_BTN_ACTION, AR_BTN_ACTION, AR_BTN_ACTION,
        AR_BTN_MENU, AR_BTN_PLAY, AR_BTN_REC
    };
    static const u32 k_dial_codes[9] = {
        PHY_DIAL_KURU_LEFT, PHY_DIAL_KURU_RIGHT,
        PHY_DIAL_WHEEL_LEFT, PHY_DIAL_WHEEL_RIGHT,
        PHY_DIAL_WHEEL2_LEFT, PHY_DIAL_WHEEL2_RIGHT,
        PHY_DIAL_REAR_SIGNED, PHY_DIAL_FRONT_SIGNED, PHY_DIAL_CTRL_SIGNED
    };

    out->held        = 0u;
    out->pressed     = 0u;
    out->wheel_step  = 0;
    out->touch_down  = 0u;
    out->touch2_down = 0u;
    out->touch_tap   = 0u;
    out->touch2_tap  = 0u;
    out->touch_x       = 0;
    out->touch_y       = 0;
    out->touch_dx      = 0;
    out->touch_dy      = 0;
    out->touch_start_x = 0;
    out->touch_start_y = 0;
    out->touch_drag_x  = 0;
    out->touch_drag_y  = 0;
    if (cfg_tbl < 0x10000ULL || cache_tbl < 0x10000ULL || n_keys == 0u || n_keys > 2048u) return;

    u32 held = 0u;
    for (u32 i = 0u; i < 11u; i++) {
        u32 st = 0u, rep = 0u;
        if (ar_infra_lookup_ro(cfg_tbl, n_keys, cache_tbl, k_btn_codes[i], &st, &rep)) {
            if (ar_infra_status_valid(st) && st == 1u) {
                held |= k_btn_bits[i];
            }
        }
    }

    i32 wstep = 0;
    u32 first_init = (d->wheel_init == 0u) ? 1u : 0u;
    for (u32 i = 0u; i < 9u; i++) {
        u32 st = 0u, rep = 0u;
        if (!ar_infra_lookup_ro(cfg_tbl, n_keys, cache_tbl, k_dial_codes[i], &st, &rep)) continue;
        u32 prev_rep = d->prev_wheel_rep[i];
        u32 prev_st  = d->prev_wheel_status[i];
        d->prev_wheel_rep[i]    = rep;
        d->prev_wheel_status[i] = st;
        if (first_init || !ar_infra_status_valid(st)) continue;
        if (rep == prev_rep && st == prev_st) continue;

        if (i < 6u) {
            /* Discrete directional wheel keys (even=CCW/-1, odd=CW/+1): edge-only while non-zero */
            if (st != 0u) {
                wstep += ((i & 1u) != 0u) ? 1 : -1;
            }
        } else {
            /* Signed dial channels (status < 0 => CCW, status > 0 => CW): edge-only while non-zero */
            i32 sst = (i32)st;
            if (sst != 0) {
                wstep += (sst > 0) ? 1 : -1;
            }
        }
    }
    d->wheel_init = 1u;
    if (wstep > 4)  wstep = 4;
    if (wstep < -4) wstep = -4;

    out->held       = held;
    out->pressed    = held & ~d->prev_btn_held;
    out->wheel_step = wstep;
    d->prev_btn_held = held;
    if (out->pressed != 0u || wstep != 0) d->input_events++;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct arcade_hdr H = {
    ARCADE_MAGIC, ARCADE_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, ARCADE_NROWS, 0u, 0u, 0u, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct arcade_data *)H.data)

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

__attribute__((noinline))
static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static int camera_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000ULL) return 2u;
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 2u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_active(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
    /* Ver. 2.01 REC status: 2 = actively recording, 1 = starting/stopping */
    return (st == 1u || st == 2u) ? 1u : 0u;
}

static u32 read_active_sid(void) {
    if (H.base < 0x10000ULL) return 0x4b7u;
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) return 0x4b7u;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (mgr < 0x10000ULL) return 0x4b7u;
    return ar_resolve_scrmgr_top_sid(
        (const volatile u64 *)(mgr + 0x2e8UL),
        (const volatile u64 *)(mgr + 0x330UL),
        (const volatile u32 *)(mgr + 0x348UL));
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_ptr = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    if (got_ptr != H.base + APPFW_DRAW_STATE_B_OFF) return;
    volatile u32 *dsb = (volatile u32 *)got_ptr;
    u32 v = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    if (v == 2u || v == 3u) {
        (void)__atomic_compare_exchange_n(dsb, &v, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        DATA()->wakeup_calls++;
    }
}

static void read_panel_orient_flip(u32 *out_orient, u32 *out_flip) {
    u32 orient = 0u, flip = 0u;
    if (H.base >= 0x10000ULL &&
        prologue_ok(H.base, APPFW_GETTER_TOUCH_ORIENT, G_TOUCH_ORIENT, 5u) &&
        prologue_ok(H.base, APPFW_GETTER_MON_FLIP,     G_MON_FLIP,     5u)) {
        orient = *(const volatile u32 *)(H.base + APPFW_TOUCH_ORIENT_OFF);
        flip   = (*(const volatile u32 *)(H.base + APPFW_MON_FLIP_OFF) == 4u) ? 1u : 0u;
    }
    *out_orient = orient;
    *out_flip   = flip;
}

__attribute__((noinline))
static int ar_touch_spin_try(volatile struct arcade_data *d) {
    for (u32 s = 0u; s < 512u; s++) {
        if (__atomic_exchange_n(&d->touch_lock, 1u, __ATOMIC_ACQUIRE) == 0u) return 1;
    }
    return 0;
}
static inline void ar_touch_spin_rel(volatile struct arcade_data *d) {
    __atomic_store_n(&d->touch_lock, 0u, __ATOMIC_RELEASE);
}

/* 100% Read-Only Physical Button, Wheel & 2-Finger Touch Sampler */
__attribute__((noinline))
static void read_hw_input(volatile struct arcade_data *d, arcade_input_t *out) {
    u8 *op = (u8 *)out;
    for (u32 i = 0u; i < (u32)sizeof(*out); i++) op[i] = 0u;

    u64 lb = d->libobj_base;
    if (lb >= 0x10000ULL &&
        prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) &&
        prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) &&
        prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) {
        u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
        if (inst >= 0x10000ULL) {
            u64 cfg_tbl   = *(const volatile u64 *)(inst + 0x20ULL);
            u32 n_keys    = *(const volatile u32 *)(inst + 0x2CULL);
            u64 cache_tbl = *(const volatile u64 *)(inst + 0x38ULL);
            ar_poll_infra_tables(d, cfg_tbl, n_keys, cache_tbl, out);
        }
    }

    /* Drain event-driven capacitive 2-finger touch tracker (hooked @ 0x0179A0C8) */
    if (ar_touch_spin_try(d)) {
        ar_touch_drain_tick((ar_touch_tracker_t *)&d->touch_tr, out);
        ar_touch_spin_rel(d);
    }
}

static arcade_scratch_t *alloc_scratch_anon(volatile struct arcade_data *d) {
    /* Linux AArch64 SYS_mmap (NR=222): PROT_READ|PROT_WRITE=3, MAP_PRIVATE|MAP_ANONYMOUS=0x22 */
    long p = sc6(222, 0L, (long)ARCADE_SCRATCH_MMAP_BYTES, 3L, 0x22L, -1L, 0L);
    if (p < 0 || (u64)p < 0x10000ULL) return (arcade_scratch_t *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (arcade_scratch_t *)p;
}

static void free_scratch_anon(volatile struct arcade_data *d, arcade_scratch_t *sc) {
    if (!sc) return;
    (void)sc2(215 /* SYS_munmap */, (long)sc, (long)ARCADE_SCRATCH_MMAP_BYTES);
    if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

__attribute__((noinline))
static void arcade_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(H.base, UX_SRC_ARCADE, prio, accent, dur_ms,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
}

/* Hide/Restore Sony CP hardware exposure widgets (Shutter/F-stop/ISO) while Camera Arcade
 * is active via verified Ver. 2.01 osd_transfer_sender::hideCpWidget (0x017937FC / 0x01793BB4,
 * async non-blocking OSAL IPC 0x8280074D, 0 NVRAM!). */
__attribute__((noinline))
static void hw_set_cp_widget_hidden(volatile struct arcade_data *d, u32 hide) {
    if (hide != 0u) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) != 0u ||
            __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST) == ARCADE_MODE_OFF ||
            __atomic_load_n(&d->phase, __ATOMIC_SEQ_CST) != ARCADE_PHASE_ACTIVE) {
            return;
        }
        if (!camera_runtime_ready()) return;
        if (!prologue_ok(H.base, APPFW_CPW_INST, G_CPW_INST, 4u) ||
            !prologue_ok(H.base, APPFW_CPW_HIDE, G_CPW_HIDE, 4u)) {
            return;
        }
        /* Wave 45 Photo 1 fix: Sony's async Menu->LiveView layout transition
         * (hide_cp_widget_by_upper_layer_screen_layout) calls hideCpWidget(mgr, 0)
         * right after MENU closes, resetting *(mgr + 0x50) to 0 and exposing
         * 180.0 / F1.6 / ISO 3200 over MINI-DOOM 3D. Re-assert hideCpWidget(mgr, 1)
         * whenever *(mgr + 0x50) drops back to 0 while Arcade is ACTIVE! */
        if (__atomic_load_n(&d->cp_widget_hidden, __ATOMIC_ACQUIRE) != 0u) {
            void *mgr = APPFW_FN(cpw_inst_t, APPFW_CPW_INST)();
            if ((u64)mgr >= 0x10000ULL &&
                *(const volatile u32 *)((const volatile u8 *)mgr + 0x50u) == 0u) {
                d->cp_widget_orig = 0u;
                APPFW_FN(cpw_hide_t, APPFW_CPW_HIDE)(mgr, 1u);
            }
            return;
        }
        u32 exp = 0u;
        if (!__atomic_compare_exchange_n(&d->cp_widget_hidden, &exp, 1u, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
        void *mgr = APPFW_FN(cpw_inst_t, APPFW_CPW_INST)();
        if ((u64)mgr < 0x10000ULL) {
            __atomic_store_n(&d->cp_widget_hidden, 0u, __ATOMIC_RELEASE);
            return;
        }
        u32 orig = *(const volatile u32 *)((const volatile u8 *)mgr + 0x50u);
        /* If entering from MENU (armed_ticks > 0) while LiveView DISP (PRM 0x0F3B @ 0x07E81B50)
         * is NOT NO_INFO(1)/MON_OFF(6), orig==1 was transient from MENU -> record orig=0! */
        if (orig != 0u && d->armed_ticks > 0u) {
            u32 lv_disp = *(const volatile u32 *)(H.base + 0x07E81B50ULL);
            if (lv_disp != 1u && lv_disp != 6u) orig = 0u;
        }
        d->cp_widget_orig = orig;
        APPFW_FN(cpw_hide_t, APPFW_CPW_HIDE)(mgr, 1u);
        /* Race guard: if Arcade exited concurrently while hiding, immediately restore! */
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) != 0u ||
            __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST) == ARCADE_MODE_OFF ||
            __atomic_load_n(&d->phase, __ATOMIC_SEQ_CST) != ARCADE_PHASE_ACTIVE) {
            __atomic_store_n(&d->cp_widget_hidden, 0u, __ATOMIC_SEQ_CST);
            if (orig == 0u) {
                APPFW_FN(cpw_hide_t, APPFW_CPW_HIDE)(mgr, 0u);
            }
            d->cp_widget_orig = 0u;
        }
    } else {
        if (__atomic_load_n(&d->cp_widget_hidden, __ATOMIC_ACQUIRE) == 0u) return;
        if (!camera_runtime_ready()) return;
        if (!prologue_ok(H.base, APPFW_CPW_INST, G_CPW_INST, 4u) ||
            !prologue_ok(H.base, APPFW_CPW_HIDE, G_CPW_HIDE, 4u)) {
            return;
        }
        u32 exp = 1u;
        if (!__atomic_compare_exchange_n(&d->cp_widget_hidden, &exp, 0u, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
        if (d->cp_widget_orig == 0u) {
            void *mgr = APPFW_FN(cpw_inst_t, APPFW_CPW_INST)();
            if ((u64)mgr >= 0x10000ULL) {
                APPFW_FN(cpw_hide_t, APPFW_CPW_HIDE)(mgr, 0u);
            }
        }
        d->cp_widget_orig = 0u;
    }
}

/* Gated Sony Speaker SFX via proven Ver. 2.01 adf_sys_request @ 0x034C7D98 (0 NVRAM!):
 * Strictly silenced when Silent Mode is ON (0x07E6F140 != 1), Audio Signals is OFF
 * (0x07E735B8 == 3), user mute is toggled, REC is active, or outside live camera runtime! */
__attribute__((noinline))
static int hw_play_sfx_cue(volatile struct arcade_data *d, u32 cue, u32 user_muted) {
    u32 kind_id = arcade_sfx_cue_to_kind(cue);
    if (kind_id == 0u) return 0;
    if (d->sfx_cooldown > 0u) return 0;
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == ARCADE_MODE_OFF ||
        __atomic_load_n(&d->phase, __ATOMIC_ACQUIRE) != ARCADE_PHASE_ACTIVE ||
        read_rec_active() != 0u) {
        return 0;
    }
    if (!camera_runtime_ready()) return 0;

    u32 sm = AR_SILENT_ON;
    u32 asig = AR_ASIG_OFF;
    if (prologue_ok(H.base, APPFW_GETTER_SILENT_MODE, G_SILENT_MODE, 5u) &&
        prologue_ok(H.base, APPFW_GETTER_AUDIO_SIG,   G_AUDIO_SIG,   5u)) {
        sm   = *(const volatile u32 *)(H.base + APPFW_SILENT_MODE_OFF);
        asig = *(const volatile u32 *)(H.base + APPFW_AUDIO_SIG_OFF);
    }
    d->last_silent_mode = sm;
    d->last_audio_sig   = asig;
    if (!arcade_sfx_kind_allowed(sm, asig, user_muted, kind_id)) {
        d->sfx_muted_skips++;
        return 0;
    }
    if (!prologue_ok(H.base, APPFW_ADF_REQUEST, G_ADF_REQUEST, 6u)) return 0;

    struct arcade_adf_req_in req;
    req.kind_id = kind_id;
    req.arg1    = 1u;
    req.sync    = 1u;
    req.pad[0]  = 0u; req.pad[1] = 0u; req.pad[2] = 0u;
    u32 err = 1u;
    APPFW_FN(arcade_adf_request_t, APPFW_ADF_REQUEST)(&req, &err);
    d->sfx_cooldown = 4u;
    if (err == 0u) {
        d->sfx_calls++;
        return 1;
    }
    return 0;
}

void *arcade_worker_main(void *arg);

__attribute__((noinline))
static int spawn_arcade_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (!camera_runtime_ready() || H.e_worker == 0u) return 0;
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
    volatile struct arcade_data *d = DATA();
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

    for (u32 i = 0u; i < ARCADE_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + ARCADE_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + ARCADE_LABELS[i].va_b);
        if ((cur_a != ARCADE_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != ARCADE_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[ARCADE_NLABELS];
    for (u32 i = 0u; i < ARCADE_NLABELS; i++) {
        int id = mk((void *)table, ARCADE_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < ARCADE_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + ARCADE_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + ARCADE_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct arcade_data g_arcade_host_data;
#define DATA() ((volatile struct arcade_data *)&g_arcade_host_data)

extern u32  arcade_host_sysmode(void);
extern u32  arcade_host_rec_active(void);
extern u32  arcade_host_active_sid(void);
extern void arcade_host_sleep_ms(u32 ms);
extern void arcade_host_request_redraw(void);
extern void arcade_host_read_input(arcade_input_t *out);
extern arcade_scratch_t *arcade_host_scratch_alloc(void);
extern void arcade_host_scratch_free(arcade_scratch_t *sc);
extern void arcade_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int  arcade_host_spawn_worker(void);
extern u32  arcade_host_label_make(void);
extern u32  arcade_host_cp_widget_orig(void);
extern void arcade_host_set_cp_widget_hidden(u32 hide);
extern u32  arcade_host_silent_mode(void);
extern u32  arcade_host_audio_sig(void);
extern int  arcade_host_play_sfx(u32 kind_id);

static u32  read_sysmode(void)         { return arcade_host_sysmode(); }
static u32  read_rec_active(void)      { return arcade_host_rec_active(); }
static u32  read_active_sid(void)      { return arcade_host_active_sid(); }
static void sleep_ms(u32 ms)           { arcade_host_sleep_ms(ms); }
static void request_appfw_redraw(void) { arcade_host_request_redraw(); DATA()->wakeup_calls++; }
static int  spawn_arcade_worker(void)  { return arcade_host_spawn_worker(); }
static u32  label_make(void)           { return arcade_host_label_make(); }

extern u32  arcade_host_touch_orient(void);
extern u32  arcade_host_mon_flip(void);
extern u32  arcade_host_touch_prep(void *mgr, u32 key_id, const void *raw_pkt);

static void read_panel_orient_flip(u32 *out_orient, u32 *out_flip) {
    *out_orient = arcade_host_touch_orient();
    *out_flip   = (arcade_host_mon_flip() == 4u) ? 1u : 0u;
}
static inline int ar_touch_spin_try(volatile struct arcade_data *d) {
    for (u32 s = 0u; s < 512u; s++) {
        if (__atomic_exchange_n(&d->touch_lock, 1u, __ATOMIC_ACQUIRE) == 0u) return 1;
    }
    return 0;
}
static inline void ar_touch_spin_rel(volatile struct arcade_data *d) {
    __atomic_store_n(&d->touch_lock, 0u, __ATOMIC_RELEASE);
}

static void read_hw_input(volatile struct arcade_data *d, arcade_input_t *out) {
    arcade_host_read_input(out);
    if (ar_touch_spin_try(d)) {
        ar_touch_tracker_t *tr = (ar_touch_tracker_t *)&d->touch_tr;
        if (tr->pri_down || tr->sec_down || tr->tap_latch || tr->tap2_latch ||
            tr->accum_dx != 0 || tr->accum_dy != 0 || tr->hook_seen != 0u) {
            ar_touch_drain_tick(tr, out);
        }
        ar_touch_spin_rel(d);
    }
    if (out->pressed != 0u || out->wheel_step != 0 || out->touch_tap || out->touch2_tap) {
        d->input_events++;
    }
}
static arcade_scratch_t *alloc_scratch_anon(volatile struct arcade_data *d) {
    arcade_scratch_t *sc = arcade_host_scratch_alloc();
    if (sc) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return sc;
}
static void free_scratch_anon(volatile struct arcade_data *d, arcade_scratch_t *sc) {
    if (sc) {
        arcade_host_scratch_free(sc);
        if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    }
}
static void arcade_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_ARCADE, prio, accent, dur_ms,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    arcade_host_emit_toast(msg, prio, accent, dur_ms);
}
static void hw_set_cp_widget_hidden(volatile struct arcade_data *d, u32 hide) {
    if (hide != 0u) {
        if (__atomic_load_n(&d->cp_widget_hidden, __ATOMIC_ACQUIRE) != 0u) return;
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) != 0u ||
            __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST) == ARCADE_MODE_OFF ||
            __atomic_load_n(&d->phase, __ATOMIC_SEQ_CST) != ARCADE_PHASE_ACTIVE) {
            return;
        }
        u32 exp = 0u;
        if (!__atomic_compare_exchange_n(&d->cp_widget_hidden, &exp, 1u, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
        u32 orig = arcade_host_cp_widget_orig();
        d->cp_widget_orig = orig;
        if (orig == 0u) arcade_host_set_cp_widget_hidden(1u);
    } else {
        if (__atomic_load_n(&d->cp_widget_hidden, __ATOMIC_ACQUIRE) == 0u) return;
        u32 exp = 1u;
        if (!__atomic_compare_exchange_n(&d->cp_widget_hidden, &exp, 0u, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
        if (d->cp_widget_orig == 0u) arcade_host_set_cp_widget_hidden(0u);
        d->cp_widget_orig = 0u;
    }
}
static int hw_play_sfx_cue(volatile struct arcade_data *d, u32 cue, u32 user_muted) {
    u32 kind_id = arcade_sfx_cue_to_kind(cue);
    if (kind_id == 0u || d->sfx_cooldown > 0u) return 0;
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == ARCADE_MODE_OFF ||
        __atomic_load_n(&d->phase, __ATOMIC_ACQUIRE) != ARCADE_PHASE_ACTIVE ||
        read_rec_active() != 0u) {
        return 0;
    }
    u32 sm   = arcade_host_silent_mode();
    u32 asig = arcade_host_audio_sig();
    d->last_silent_mode = sm;
    d->last_audio_sig   = asig;
    if (!arcade_sfx_kind_allowed(sm, asig, user_muted, kind_id)) {
        d->sfx_muted_skips++;
        return 0;
    }
    d->sfx_cooldown = 4u;
    if (arcade_host_play_sfx(kind_id)) {
        d->sfx_calls++;
        return 1;
    }
    return 0;
}
#endif

static u32 is_menu_open(void) {
    return ar_is_liveview_sid(read_active_sid()) ? 0u : 1u;
}

/* =========================================================================
 * Synchronization, Worker Loop & 2-Frame Clean Framebuffer Wipe
 * ========================================================================= */
static int ar_lock_tryacquire(volatile struct arcade_data *d, u32 max_spins) {
    for (u32 spin = 0u; spin < max_spins; spin++) {
        if (__atomic_exchange_n(&d->state_lock, 1u, __ATOMIC_ACQUIRE) == 0u) return 1;
    }
    return 0;
}
static int ar_lock_acquire_worker(volatile struct arcade_data *d) {
    if (ar_lock_tryacquire(d, 4096u)) return 1;
    for (u32 retry = 0u; retry < 10u; retry++) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
        sleep_ms(2u);
        if (ar_lock_tryacquire(d, 4096u)) return 1;
    }
    return 0;
}
static void ar_lock_release(volatile struct arcade_data *d) {
    __atomic_store_n(&d->state_lock, 0u, __ATOMIC_RELEASE);
}

static void ensure_labels(void) {
    volatile struct arcade_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void ensure_worker_started(volatile struct arcade_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = ARCADE_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, ARCADE_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_arcade_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, ARCADE_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

static void arcade_clear_hook_latches(volatile struct arcade_data *d) {
    __atomic_store_n(&d->hook_held, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->hook_pressed_latch, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->hook_wheel_accum, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&d->hook_dial_suppress, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->prev_comb_held, 0u, __ATOMIC_RELEASE);
    if (ar_touch_spin_try(d)) {
        ar_touch_tracker_reset((ar_touch_tracker_t *)&d->touch_tr);
        ar_touch_spin_rel(d);
    }
}

/* Non-blocking instant auto-exit for UI event thread (0 sleeps, 2-frame redraw trigger!) */
__attribute__((noinline))
static void arcade_request_exit_nonblock(volatile struct arcade_data *d, u32 reason) {
    __atomic_store_n(&d->exit_reason, reason, __ATOMIC_RELEASE);
    __atomic_store_n(&d->mode, ARCADE_MODE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->phase, ARCADE_PHASE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->wipe_frames, 2u, __ATOMIC_RELEASE);
    hw_set_cp_widget_hidden(d, 0u);
    arcade_clear_hook_latches(d);
    request_appfw_redraw();
}

/* Trigger 2-frame clean framebuffer clear across double-buffered OffBitmap */
static void trigger_two_frame_wipe(volatile struct arcade_data *d, u32 reason) {
    __atomic_store_n(&d->exit_reason, reason, __ATOMIC_RELEASE);
    __atomic_store_n(&d->mode, ARCADE_MODE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->phase, ARCADE_PHASE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->wipe_frames, 2u, __ATOMIC_RELEASE);
    hw_set_cp_widget_hidden(d, 0u);
    arcade_clear_hook_latches(d);
    request_appfw_redraw();
    sleep_ms(24u);
    request_appfw_redraw();
    __atomic_store_n(&d->wipe_frames, 0u, __ATOMIC_RELEASE);
}

/*
 * Upstream Key-Guard Hook (`hdr.e_key_hook @ +0x3C`, called by AP RX cave 0x01655400
 * hooked from appFw+0x0179A20C `bl #0x01E7A054`):
 *   - Returns 1u (SWALLOW) to drop gameplay keys/dials BEFORE Sony LiveView sees them,
 *     latching them lock-free into Arcade's input state!
 *   - Returns 0u (PASSTHROUGH) for MENU/REC/PLAY (after instant non-blocking auto-exit
 *     with 2-frame wipe trigger), S1/S2 Shutter, Power, Mode Dial, EVF, or when Off/Armed!
 */
static u32 call_stock_touch_prep(void *mgr, u32 key_id, const void *raw_pkt) {
#ifndef HOST_TEST
    if (H.base >= 0x10000ULL && prologue_ok(H.base, APPFW_TOUCH_PREP, G_TOUCH_PREP, 4u)) {
        return APPFW_FN(touch_prep_t, APPFW_TOUCH_PREP)(mgr, key_id, raw_pkt) & 0xFFu;
    }
    return 0u;
#else
    return arcade_host_touch_prep(mgr, key_id, raw_pkt) & 0xFFu;
#endif
}

/* Unified Dual Cave Entrypoint (`hdr.e_key_hook @ +0x3C`):
 *   - kind == 0 (`tramp_arcade_key_guard` @ 0x0179A20C): (void*)a1 = const KeyEvent *ev
 *   - kind == 1 (`tramp_arcade_touch_guard` @ 0x0179A0C8): a0 = mgr, (u32)a1 = 0x270, a2 = raw_pkt */
__attribute__((used, noinline))
u32 arcade_hook_event(void *a0, u64 a1, const void *a2, u32 kind) {
    volatile struct arcade_data *d = DATA();
    if (kind == 1u) {
        u32 stock_sup = call_stock_touch_prep(a0, (u32)a1, a2);
        if (!a2 || (u32)a1 != LOG_KEY_TOUCH_PANEL) return stock_sup;
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return stock_sup;
        u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
        if (mode == ARCADE_MODE_OFF || mode >= ARCADE_NROWS) return stock_sup;
        if (__atomic_load_n(&d->phase, __ATOMIC_ACQUIRE) != ARCADE_PHASE_ACTIVE) return stock_sup;

        u32 sm  = read_sysmode();
        u32 rec = read_rec_active();
        u32 sid = read_active_sid();
        u32 in_lv = ((sm == 2u || sm == 3u) && ar_is_liveview_sid(sid)) ? 1u : 0u;
        if (!in_lv || rec != 0u) {
            u32 rsn = rec ? ARCADE_EXIT_REC_START
                          : ((sm == 4u) ? ARCADE_EXIT_PLAYBACK : ARCADE_EXIT_SCREEN_LEFT);
            arcade_request_exit_nonblock(d, rsn);
            return stock_sup;
        }

        const volatile u8 *pkt = (const volatile u8 *)a2;
        i32 raw_w3 = (i32)(*(const volatile ar_i16 *)(pkt + 0x04u));
        i32 raw_w2 = (i32)(*(const volatile ar_i16 *)(pkt + 0x06u));
        u32 state  = *(const volatile u32 *)(pkt + 0x08u);
        u32 slot   = *(const volatile u32 *)(pkt + 0x10u) & 0xFu;

        u32 orient = 0u, flip = 0u;
        read_panel_orient_flip(&orient, &flip);
        i32 fb_x = 0, fb_y = 0;
        ar_transform_panel_xy(raw_w2, raw_w3, orient, flip, &fb_x, &fb_y);

        u32 captured = 0u, was_held = 0u;
        if (ar_touch_spin_try(d)) {
            ar_touch_tracker_t *tr = (ar_touch_tracker_t *)&d->touch_tr;
            was_held = ((tr->pri_down && tr->pri_slot == (ar_u8)slot) ||
                        (tr->sec_down && tr->sec_slot == (ar_u8)slot)) ? 1u : 0u;
            captured = ar_touch_feed_slot_event(tr, slot, state, fb_x, fb_y);
            ar_touch_spin_rel(d);
        }
        if (captured) {
            d->touch_last_state = state;
            __atomic_add_fetch(&d->touch_events, 1u, __ATOMIC_RELAXED);
            if (state >= 2u || (state == 1u && was_held)) {
                __atomic_add_fetch(&d->touch_move_events, 1u, __ATOMIC_RELAXED);
            } else if (state == 1u) {
                __atomic_add_fetch(&d->input_events, 1u, __ATOMIC_RELAXED);
            }
            return 1u; /* Suppress WidgetSystem & LiveView Touch Shutter / Touch AF! */
        }
        return stock_sup;
    }

    const void *key_ev = (const void *)(ar_u64)a1;
    if (!key_ev) return 0u;
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == ARCADE_MODE_OFF || mode >= ARCADE_NROWS) return 0u;
    if (__atomic_load_n(&d->phase, __ATOMIC_ACQUIRE) != ARCADE_PHASE_ACTIVE) return 0u;

    /* Live safety guard: NEVER swallow if camera left LiveView or REC started! */
    u32 sm  = read_sysmode();
    u32 rec = read_rec_active();
    u32 sid = read_active_sid();
    u32 in_lv = ((sm == 2u || sm == 3u) && ar_is_liveview_sid(sid)) ? 1u : 0u;
    if (!in_lv || rec != 0u) {
        u32 rsn = rec ? ARCADE_EXIT_REC_START
                      : ((sm == 4u) ? ARCADE_EXIT_PLAYBACK : ARCADE_EXIT_SCREEN_LEFT);
        arcade_request_exit_nonblock(d, rsn);
        return 0u;
    }

    const volatile u32 *ev_u32 = (const volatile u32 *)key_ev;
    u32 key_id = ev_u32[0];       /* +0x00: Ver. 2.01 UIBIZ_KEY_* logical key ID */
    i32 status = (i32)ev_u32[2];  /* +0x08: 1=press, 0=release, signed=dial delta */
    u32 repeat = ev_u32[5];       /* +0x14: 0=initial edge, !=0=repeat/hold */

    u32 btn_bit = 0u, exit_r = ARCADE_EXIT_NONE;
    i32 wdelta  = 0;
    u32 act = arcade_classify_key_event(key_id, status, &btn_bit, &wdelta, &exit_r);

    if (act == ARCADE_KEY_EXIT_PASS) {
        if (status != 0) {
            arcade_request_exit_nonblock(d, exit_r);
            __atomic_add_fetch(&d->exit_pass_events, 1u, __ATOMIC_RELAXED);
        }
        return 0u; /* ALWAYS pass through MENU / REC / PLAY to Sony! */
    }
    if (act != ARCADE_KEY_SWALLOW) {
        return 0u; /* S1/S2 Shutter, Power, Mode Dial, EVF, System -> ALWAYS pass through! */
    }

    /* Gameplay key or dial: latch lock-free for Arcade worker & SWALLOW! */
    if (btn_bit != 0u) {
        if (status != 0) {
            u32 prev_h = __atomic_fetch_or(&d->hook_held, btn_bit, __ATOMIC_ACQ_REL);
            if (repeat == 0u || (prev_h & btn_bit) == 0u) {
                (void)__atomic_fetch_or(&d->hook_pressed_latch, btn_bit, __ATOMIC_ACQ_REL);
            }
        } else {
            (void)__atomic_fetch_and(&d->hook_held, ~btn_bit, __ATOMIC_ACQ_REL);
        }
    }
    if (wdelta != 0) {
        (void)__atomic_fetch_add(&d->hook_wheel_accum, wdelta, __ATOMIC_ACQ_REL);
    }
    __atomic_add_fetch(&d->swallowed_events, 1u, __ATOMIC_RELAXED);
    if ((btn_bit != 0u && status != 0 && repeat == 0u) || wdelta != 0) {
        __atomic_add_fetch(&d->input_events, 1u, __ATOMIC_RELAXED);
    }
    return 1u; /* SWALLOW before Sony LiveView sees it! */
}

#ifdef HOST_TEST
__attribute__((unused))
static u32 arcade_hook_key_event(const void *key_ev) {
    return arcade_hook_event((void *)0, (u64)(uintptr_t)key_ev, (const void *)0, 0u);
}
#endif

/* Single 33 ms (~30 Hz) arcade tick. Returns 1 to continue, 0 to exit & release scratch. */
__attribute__((noinline))
static int arcade_worker_step(arcade_scratch_t *sc) {
    volatile struct arcade_data *d = DATA();
    u32 sh   = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 ph   = __atomic_load_n(&d->phase, __ATOMIC_ACQUIRE);
    u32 sm   = read_sysmode();
    u32 rec  = read_rec_active();
    u32 sid  = read_active_sid();
    u32 in_lv = ((sm == 2u || sm == 3u) && ar_is_liveview_sid(sid)) ? 1u : 0u;

    d->last_sm  = sm;
    d->last_sid = sid;
    d->last_rec = rec;

    arcade_input_t inp;
    read_hw_input(d, &inp);

    /* Merge lock-free upstream key-guard latches (0 missed taps, 1:1 dial ticks!) */
    u32 h_held  = __atomic_load_n(&d->hook_held, __ATOMIC_ACQUIRE);
    u32 h_edge  = __atomic_exchange_n(&d->hook_pressed_latch, 0u, __ATOMIC_ACQ_REL);
    i32 h_wstep = __atomic_exchange_n(&d->hook_wheel_accum, 0, __ATOMIC_ACQ_REL);
    if (h_wstep > 4)  h_wstep = 4;
    if (h_wstep < -4) h_wstep = -4;

    u32 comb_held = inp.held | h_held;
    u32 comb_edge = inp.pressed | h_edge | (comb_held & ~d->prev_comb_held);
    d->prev_comb_held = comb_held;
    inp.held    = comb_held;
    inp.pressed = comb_edge;

    if (h_wstep != 0) {
        inp.wheel_step = h_wstep;
        d->hook_dial_suppress = 2u;
    } else if (d->hook_dial_suppress > 0u) {
        d->hook_dial_suppress--;
        inp.wheel_step = 0;
    }

    u32 exit_r = arcade_eval_auto_exit(ph, mode, sh, sm, rec, in_lv, &inp);
    if (exit_r != ARCADE_EXIT_NONE) {
        u32 prev_r = __atomic_load_n(&d->exit_reason, __ATOMIC_ACQUIRE);
        if (exit_r == ARCADE_EXIT_USER_OFF && prev_r != ARCADE_EXIT_NONE) {
            exit_r = prev_r;
        } else {
            __atomic_store_n(&d->exit_reason, exit_r, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&d->phase, ARCADE_PHASE_OFF, __ATOMIC_SEQ_CST);
        hw_set_cp_widget_hidden(d, 0u);
        if (exit_r == ARCADE_EXIT_MENU_KEY || exit_r == ARCADE_EXIT_SCREEN_LEFT) {
            arcade_emit_toast("ARCADE * EXITED", UX_PRIO_INFO, UX_ACCENT_SLATE, 1200u);
        }
        return 0;
    }

    /* Phase A (ARMED): Selected in Sony Menu -> wait cleanly until user returns to LiveView */
    if (ph == ARCADE_PHASE_ARMED) {
        d->armed_ticks++;
        if (in_lv && (inp.held & AR_BTN_MENU) == 0u) {
            if (ar_lock_acquire_worker(d)) {
                arcade_scratch_init_mode(sc, mode);
                ar_lock_release(d);
                arcade_clear_hook_latches(d);
                __atomic_store_n(&d->phase, ARCADE_PHASE_ACTIVE, __ATOMIC_SEQ_CST);
                __atomic_store_n(&d->ready_seq, 1u, __ATOMIC_RELEASE);
                hw_set_cp_widget_hidden(d, 1u);
                request_appfw_redraw();
            }
        }
        sleep_ms(33u);
        return 1;
    }

    if (ph != ARCADE_PHASE_ACTIVE) {
        hw_set_cp_widget_hidden(d, 0u);
        return 0;
    }

    hw_set_cp_widget_hidden(d, 1u);

    /* Active Gameplay / Rain Physics Step (strict mutual exclusion with GFX renderer!) */
    if (!ar_lock_acquire_worker(d)) {
        /* GFX render still holds state_lock (or shutdown asserted): never mutate sc or release! */
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
        sleep_ms(5u);
        return 1;
    }
    if (sc->initialized_mode != mode) {
        arcade_scratch_init_mode(sc, mode);
    }
    arcade_scratch_step(sc, mode, &inp);
    u32 sc_score = 0u, sc_hi = d->high_score;
    u32 sfx_cue  = AR_SFX_NONE, sfx_mute = 0u;
    if (mode == ARCADE_MODE_DOOM3D) {
        sc_score = sc->doom.score;
        if (sc_score > sc_hi) sc_hi = sc_score;
        sfx_cue  = sc->doom.sfx_pending;
        sfx_mute = sc->doom.sfx_muted;
        sc->doom.sfx_pending = AR_SFX_NONE;
    } else if (mode == ARCADE_MODE_RAIN_BLACK || mode == ARCADE_MODE_RAIN_LIVE) {
        sfx_cue  = sc->rain.sfx_pending;
        sfx_mute = sc->rain.sfx_muted;
        sc->rain.sfx_pending = AR_SFX_NONE;
    } else if (mode == ARCADE_MODE_SNAKE) {
        sc_score = sc->snake.score;
        if (sc->snake.high_score > sc_hi) sc_hi = sc->snake.high_score;
        sfx_cue  = sc->snake.sfx_pending;
        sfx_mute = sc->snake.sfx_muted;
        sc->snake.sfx_pending = AR_SFX_NONE;
    } else if (mode == ARCADE_MODE_BREAKOUT) {
        sc_score = sc->brk.score;
        if (sc->brk.high_score > sc_hi) sc_hi = sc->brk.high_score;
        sfx_cue  = sc->brk.sfx_pending;
        sfx_mute = sc->brk.sfx_muted;
        sc->brk.sfx_pending = AR_SFX_NONE;
    }
    ar_lock_release(d);

    if (d->sfx_cooldown > 0u) d->sfx_cooldown--;
    if (sfx_cue != AR_SFX_NONE) {
        (void)hw_play_sfx_cue(d, sfx_cue, sfx_mute);
    }

    d->last_score = sc_score;
    d->high_score = sc_hi;
    d->ticks++;
    u32 nseq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
    if (nseq == 0u) nseq = 1u;
    __atomic_store_n(&d->ready_seq, nseq, __ATOMIC_RELEASE);

    request_appfw_redraw();
    sleep_ms(33u);
    return 1;
}

__attribute__((used, noinline))
void *arcade_worker_main(void *arg) {
    (void)arg;
    volatile struct arcade_data *d = DATA();
    __atomic_store_n(&d->worker_state, ARCADE_WORKER_RUNNING, __ATOMIC_RELEASE);

    arcade_scratch_t *sc = alloc_scratch_anon(d);
    if (!sc) {
        d->err = 8u;
        __atomic_store_n(&d->mode, ARCADE_MODE_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->phase, ARCADE_PHASE_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        d->worker_exits++;
        __atomic_store_n(&d->worker_state, ARCADE_WORKER_STOPPED, __ATOMIC_RELEASE);
        return (void *)0;
    }

    d->prev_btn_held = 0u;
    d->wheel_init    = 0u;
    arcade_clear_hook_latches(d);
    for (u32 i = 0u; i < 9u; i++) {
        d->prev_wheel_rep[i]    = 0u;
        d->prev_wheel_status[i] = 0u;
    }
    d->armed_ticks   = 0u;
    u32 init_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    arcade_scratch_init_mode(sc, init_mode);
    __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);

    while (arcade_worker_step(sc)) {
        /* runs until Off / Menu / REC / Playback / Screen Left / L38 shutdown */
    }

    /* Revoke peer render hook FIRST & wait for any in-flight render before munmap! */
    u32 reason = d->exit_reason ? d->exit_reason : ARCADE_EXIT_USER_OFF;
    trigger_two_frame_wipe(d, reason);
    __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);

    for (u32 w = 0u; w < 40u; w++) {
        if (__atomic_load_n(&d->render_inflight, __ATOMIC_ACQUIRE) == 0u) break;
        sleep_ms(5u);
    }
    if (__atomic_load_n(&d->render_inflight, __ATOMIC_ACQUIRE) == 0u) {
        free_scratch_anon(d, sc);
    }
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, ARCADE_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

/* Guaranteed Synchronous Teardown Entrypoint (hdr.e_teardown @ +0x38, called by L38 loader!) */
__attribute__((used, noinline))
void arcade_teardown_sync(void) {
    volatile struct arcade_data *d = DATA();
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_SEQ_CST);
    trigger_two_frame_wipe(d, ARCADE_EXIT_L38_SHUTDOWN);
    u64 sc_u64 = __atomic_exchange_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
    if (sc_u64 >= 0x10000ULL && __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == ARCADE_WORKER_STOPPED) {
        if (__atomic_load_n(&d->render_inflight, __ATOMIC_ACQUIRE) == 0u) {
            free_scratch_anon(d, (arcade_scratch_t *)sc_u64);
        }
    }
    __atomic_store_n(&d->teardown_ok, 1u, __ATOMIC_RELEASE);
}

/*
 * 0-Cave Standardized Peer OffBitmap Render Hook (`hdr.e_hook @ +0x34`),
 * dispatched lock-free by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(0x05A980D8UL, 'ARCD', 1)`):
 *   - Pure 0 CPU / 0 px rule when Off, Armed, Shutdown, REC, Playback, or Menu!
 *   - Probe convention (`dst_virt == NULL`): returns 1 iff Arcade is ACTIVE and ready to draw!
 *   - Render convention (`dst_virt != NULL`): renders into RGBA4444 (fmt=1) or ABGR8888 (fmt=2)
 *     strictly clamped inside bmp_w x bmp_h (640x480 LCD & 1024x768 EVF safe!).
 */
__attribute__((used, noinline))
u32 arcade_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    volatile struct arcade_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        hw_set_cp_widget_hidden(d, 0u);
        return 0u;
    }
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == ARCADE_MODE_OFF || mode >= ARCADE_NROWS) {
        hw_set_cp_widget_hidden(d, 0u);
        return 0u;
    }
    if (__atomic_load_n(&d->phase, __ATOMIC_ACQUIRE) != ARCADE_PHASE_ACTIVE) {
        hw_set_cp_widget_hidden(d, 0u);
        return 0u;
    }
    if (is_menu_open() != 0u) {
        arcade_request_exit_nonblock(d, ARCADE_EXIT_SCREEN_LEFT);
        return 0u;
    }
    if (__atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE) == 0u) return 0u;

    /* Instant lock-free real-time safety check on GFX thread (0 ms lag on REC/Playback!) */
    if ((sm != 2u && sm != 3u) || read_rec_active() != 0u) {
        __atomic_store_n(&d->mode, ARCADE_MODE_OFF, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->phase, ARCADE_PHASE_OFF, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
        hw_set_cp_widget_hidden(d, 0u);
        return 0u;
    }

    u64 sc_ptr = __atomic_load_n(&d->scratch_ptr, __ATOMIC_ACQUIRE);
    if (sc_ptr < 0x10000ULL) return 0u;
    if (!dst_virt) return 1u; /* xpan_peer_ready() probe */

    __atomic_add_fetch(&d->render_inflight, 1u, __ATOMIC_ACQ_REL);
    u32 rc = 0u;
    sc_ptr = __atomic_load_n(&d->scratch_ptr, __ATOMIC_ACQUIRE);
    if (sc_ptr >= 0x10000ULL &&
        __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
        __atomic_load_n(&d->phase, __ATOMIC_ACQUIRE) == ARCADE_PHASE_ACTIVE) {
        /* Worker critical section is <50 us; 65536 spins yields safe acquire with zero deadlock risk.
         * If still held, skip frame cleanly WITHOUT touching sc or releasing lock! */
        if (ar_lock_tryacquire(d, 65536u)) {
            rc = arcade_scratch_render((arcade_scratch_t *)sc_ptr, mode,
                                       dst_virt, bmp_w, bmp_h, rowpx, fmt);
            ar_lock_release(d);
            if (rc != 0u) d->frames_rendered++;
        }
    }
    __atomic_sub_fetch(&d->render_inflight, 1u, __ATOMIC_RELEASE);
    return rc;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`arcade_avail` pinned @ +0x40 for leaf+0xA8!)
 * ========================================================================= */
#ifndef HOST_TEST
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 arcade_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

__attribute__((used, noinline))
u32 arcade_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((used, noinline))
u32 arcade_get(void) {
    volatile struct arcade_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= ARCADE_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < ARCADE_NROWS) ? m : 0u;
}

__attribute__((used, noinline))
void arcade_set(u32 raw_val) {
    volatile struct arcade_data *d = DATA();
    ensure_labels();
    if (raw_val < ARCADE_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 arcade_commit(u32 alias) {
    static const char toast_msgs[ARCADE_NROWS][36] = {
        "ARCADE * OFF",
        "ARCADE * MINI-DOOM 3D (EXIT MENU)",
        "ARCADE * DIGITAL RAIN (EXIT MENU)",
        "ARCADE * RAIN LIVEVIEW (EXIT MENU)",
        "ARCADE * CINEMA SNAKE (EXIT MENU)",
        "ARCADE * LENS BREAKOUT (EXIT MENU)",
    };
    static const u8 toast_acc[ARCADE_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_GOLD,
        UX_ACCENT_TEAL,
        UX_ACCENT_TEAL,
        UX_ACCENT_CYAN,
        UX_ACCENT_CYAN,
    };

    volatile struct arcade_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < ARCADE_NROWS; i++) {
        if (ARCADE_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= ARCADE_NROWS && st >= 1u && st <= ARCADE_NROWS) {
        idx = st - 1u;
    }
    if (idx >= ARCADE_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);

    if (idx == ARCADE_MODE_OFF) {
        d->exit_reason = ARCADE_EXIT_USER_OFF;
        __atomic_store_n(&d->phase, ARCADE_PHASE_OFF, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
        hw_set_cp_widget_hidden(d, 0u);
        arcade_emit_toast(toast_msgs[0], UX_PRIO_ACTION, (u32)toast_acc[0], 1400u);
        request_appfw_redraw();
    } else {
        d->exit_reason = ARCADE_EXIT_NONE;
        __atomic_store_n(&d->phase, ARCADE_PHASE_ARMED, __ATOMIC_RELEASE);
        arcade_emit_toast(toast_msgs[idx], UX_PRIO_ACTION, (u32)toast_acc[idx], 1800u);
        ensure_worker_started(d);
    }
    return 1u;
}
