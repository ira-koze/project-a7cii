/*
 * cine_fiz_cue_block.c — Wave 31 Track 6: In-Camera 4-Point Programmable Cinema FIZ Focus Cue Sequencer
 *                        (`cine_fiz_cue_c2_v1`, Standalone L36/37/38, Cinema Lab Tab 0 G02 #18 of 18)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05AA76F0 (didx=0x03B5 >= 0x200, grp=936 < 1425, sid=0x379E,
 *                  en9=0->1, scr20=0x00B1->0x02E1, scr24=0x04B7, stmv=(1,1), nrows 11->8,
 *                  sole parent cont cid=0x03B3 @ 0x05ABA380 with vis4c=0, vis4e=0!)
 *   - Native Rows: First 8 contiguous iconless rows 0x05A625A0..0x05A62AA8 (aliases 2950..2957,
 *                  grp=936 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
 *   - OffBitmap  : Standardized 6-arg peer hook at hdr.e_hook (+0x34), magic 0x435A4946 ('FIZC'),
 *                  version 1, discovered lock-free via LEAF_VA + 0xA8 (Porter-Duff UNDER Sony HUD!)
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (`UX_SRC_FIZ = 29u`)
 *   - Lens IPCs  : 100% Ver. 2.01 verified Cetus IPCs reused verbatim from focus_rack & astro_macro:
 *                  PID 0x414D (0x034CF548), PID 0x4175 (0x034CF5C8, cmd 0/6 ONLY!),
 *                  PID 0x4020 (0x034CF348), Cetus TX (0x035358B8 -> PID 0x4069 & 0x40DD),
 *                  Focus Distance Getter (0x0287A8B8 -> 0x07E829D8), ScreenManager (0x075B1BB0).
 *   - ISA Safety : 100% RAM-Only, 0 NVRAM, 0 NAND, 0 paid licenses, 0 ADRP, 0 LSE, 0 FP-arith,
 *                  0 FP/SIMD regs, lock-free fiz_get(), bounded 20 KB (< 64 KB) lazy scratch
 *                  (`mmap_live == 0` on Off/Idle/L38!).
 */
#include "cine_fiz_cue_core.h"

typedef fz_u8  u8;
typedef fz_u16 u16;
typedef fz_u32 u32;
typedef fz_i32 i32;
typedef fz_u64 u64;
typedef fz_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

/* Verified Ver. 2.01 Cetus IPC structs & function pointer types (from focus_rack_block.c) */
struct fiz_ipc_414d_out {
    u32 err;                /* 0 if 0xf000 else 1 */
    u32 zoom_pos;           /* u16 */
    u32 internal_focus_pos; /* u32 ul_InternalFocusPos */
    u32 lens_id;            /* u16 us_LensID */
};

struct fiz_ipc_4175_in {
    u32 seq_hdr;            /* 0 */
    u32 pad04;              /* 0 */
    u32 cmd;                /* 0=Focus Direct, 6=Instant Stop (NEVER 3,4,5!) */
    u32 focus_speed;        /* 0..7 */
    u32 zoom_speed;         /* 0 */
    u32 target_focus_pos;   /* target encoder position */
    u32 zoom_param2;        /* 0 */
    u32 target_zoom_pos;    /* 0 */
};

struct fiz_ipc_4020_in {
    u32 seq_hdr;            /* 0 */
    u32 dir;                /* 0=Far (wire 2), 1=Near (wire 1) */
    u32 step;               /* 1..FIZ_MAX_MF_STEP */
};

typedef void (*fiz_ipc_414d_fn_t)(const u32 *seq_in, struct fiz_ipc_414d_out *out);
typedef void (*fiz_ipc_4175_fn_t)(const struct fiz_ipc_4175_in *in, u32 *out_err);
typedef void (*fiz_ipc_4020_fn_t)(const struct fiz_ipc_4020_in *in, u32 *out_err);
typedef void (*fiz_cetus_tx_fn_t)(u32 ch, const void *tx_pkt, u64 tx_len,
                                  u32 rx_pid, void *rx_buf, u64 rx_len);

struct fiz_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "cine_fiz_cue_pool.h"
#else
#ifndef FIZ_NLABELS
#define FIZ_NLABELS 9u
static const u32 FIZ_ALIASES[FIZ_NROWS] = {
    2950u, 2951u, 2952u, 2953u, 2954u, 2955u, 2956u, 2957u
};
#endif
#endif

#include "ux_toast_bus.h"

#define FIZ_WORKER_STOPPED    0u
#define FIZ_WORKER_STARTING   1u
#define FIZ_WORKER_RUNNING    2u

#define FIZ_CETUS_CH_MAIN     0x90030001u

/* Verified Ver. 2.01 LiveView + Focus Magnifier shooting screen masks (lock-free!) */
#define FIZ_LCD_SID_MASK      0x00805A2Du /* sids {0,2,3,5,9,11,12,14,23} */
#define FIZ_EVF_SID_MASK      0x01002412u /* sids {1,4,10,13,24} */
#define FIZ_MAG_SID_MASK      0x001F8000u /* sids {15,16,17,18,19,20} */

#define FIZ_TOAST_STD_MS      1600u
#define FIZ_TOAST_WARN_MS     2400u

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(LEAF_VA, 'FIZC', 1)`):
 *   +0x00: magic    = 'FIZC' (0x435A4946)
 *   +0x04: version  = 1
 *   +0x08: base     = appFw.so load base
 *   +0x10: data     = 4 KB RW anonymous volatile control page
 *   +0x18: e_avail  = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x30: e_worker = fiz_worker_main
 *   +0x34: e_hook   = fiz_render_offbitmap
 */
struct fiz_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: fiz_worker_main */
    u32 e_hook;         /* +0x34: fiz_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct fiz_hdr) == 0x40u, "fiz_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct fiz_hdr, magic)    == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct fiz_hdr, version)  == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct fiz_hdr, base)     == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct fiz_hdr, data)     == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct fiz_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct fiz_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct fiz_hdr, e_hook)   == 0x34u, "hdr.e_hook");

#define FIZ_SCRATCH_MMAP_BYTES (((sizeof(fiz_scratch_t)) + 4095ULL) & ~4095ULL)
_Static_assert(FIZ_SCRATCH_MMAP_BYTES < 65536ULL, "Lazy anonymous scratch MUST stay < 64 KB!");

/*
 * 4 KB anonymous RW volatile control region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics.
 */
struct fiz_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]): FIZ_ERR_* */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0..7 (fiz_mode_t) */
    u32 seq_active;         /* +0x28 (dw[10]): 1 while sequence running or deferred */
    u32 pending_run_mode;   /* +0x2c (dw[11]): FIZ_MODE_RUN_* requested for worker */
    u32 cancel_req;         /* +0x30 (dw[12]): immediate cancel flag */
    u32 cue_mask;           /* +0x34 (dw[13]): bitmask of marked slots A..D */
    u32 stored_lens_id;     /* +0x38 (dw[14]): lens ID locked to cues A..D */
    u32 mmap_live;          /* +0x3c (dw[15]): live anonymous mmap count (0 when Idle/Off/L38!) */
    u32 seq_done_cnt;       /* +0x40 (dw[16]): completed sequences */
    u32 seq_abort_cnt;      /* +0x44 (dw[17]): aborted sequences */
    u32 ready_seq;          /* +0x48 (dw[18]): bumped on HUD update; 0 when OFF */
    u32 frames_blitted;     /* +0x4c (dw[19]): OffBitmap frames rendered */

    /* 0x50+: Extended runtime telemetry & IPC counters */
    u32 menu_deferrals;
    u32 menu_aborts;
    u32 ring_aborts;
    u32 swap_aborts;
    u32 stall_aborts;
    u32 worker_spawns;
    u32 worker_exits;
    u32 wakeup_calls;
    u32 tick_cnt;
    u32 ipc_414d_calls;
    u32 ipc_4175_calls;
    u32 ipc_4020_calls;
    u32 ipc_4069_calls;
    u32 ipc_40dd_calls;
    u32 last_pos;
    u32 last_dist_mm;
    u32 last_lens_id;
    u32 last_sid;
    u32 hud_seqlock;        /* even = stable, odd = writer updating live_hud */
    u32 drawn_seq;

    u64 synth_ms;
    u64 scratch_ptr;        /* volatile pointer to lazy fiz_scratch_t (0 when unmapped!) */
    u64 libobj_base;

    fiz_cue_slot_t cues[FIZ_NCUES];
    fiz_hud_snap_t live_hud;
    u64 rec[2u * FIZ_NLABELS];
};

_Static_assert(__builtin_offsetof(struct fiz_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct fiz_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct fiz_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct fiz_data, seq_active)   == 0x28u, "dw[10] seq_active");
_Static_assert(__builtin_offsetof(struct fiz_data, cancel_req)   == 0x30u, "dw[12] cancel_req");
_Static_assert(__builtin_offsetof(struct fiz_data, mmap_live)    == 0x3cu, "dw[15] mmap_live");
_Static_assert(__builtin_offsetof(struct fiz_data, ready_seq)    == 0x48u, "dw[18] ready_seq");
_Static_assert(sizeof(struct fiz_data) <= 4096u, "fiz_data must fit in 4 KB control page");

/* Lock-free Ver. 2.01 Shooting Screen classifier & ScreenManager z-order resolver */
static u32 fiz_is_liveview_sid(u32 sid) {
    if (sid < 32u) {
        return ((((FIZ_LCD_SID_MASK | FIZ_EVF_SID_MASK) >> sid) & 1u) != 0u) ? 1u : 0u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 fiz_is_shooting_sid(u32 sid) {
    if (sid < 32u) {
        return ((((FIZ_LCD_SID_MASK | FIZ_EVF_SID_MASK | FIZ_MAG_SID_MASK) >> sid) & 1u) != 0u) ? 1u : 0u;
    }
    return (sid == 225u || sid == 226u || sid == 0x343u) ? 1u : 0u;
}

static u32 fiz_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                      const volatile u64 *ctrl3,
                                      const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !fiz_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !fiz_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !fiz_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct fiz_hdr H = {
    FIZ_MAGIC, FIZ_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, FIZ_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct fiz_data *)H.data)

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
    struct { long tv_sec; long tv_nsec; } ts;
    ts.tv_sec = 0L; ts.tv_nsec = 0L;
    if (sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts) == 0L) {
        return (u64)ts.tv_sec * 1000ULL + (u64)(ts.tv_nsec / 1000000L);
    }
    volatile struct fiz_data *d = DATA();
    d->synth_ms += FIZ_TICK_MS;
    return d->synth_ms;
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* True on a real booted camera (ScreenManager initialized); false in offline QEMU harness */
static int cetus_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_focus_mode(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, 5u)) return 6u;
    return *(const volatile u32 *)(H.base + APPFW_FOCUS_MODE_OFF);
}

static u32 read_focus_dist_mm(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_FOCUS_DIST_MM, G_FOCUS_DIST_MM, 5u)) return 0u;
    u32 raw = *(const volatile u32 *)(H.base + APPFW_FOCUS_DIST_MM_OFF);
    if (raw == FIZ_DIST_INF_MM) return FIZ_DIST_INF_MM;
    if ((i32)raw <= 0) return 0u;
    return raw;
}

static u32 read_active_sid(void) {
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return fiz_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static void request_appfw_redraw(void) {
    volatile struct fiz_data *d = DATA();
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

/* Verified Ver. 2.01 Lens Position & Focus Motor IPC Wrappers (prologue-guarded, 0 NVRAM!) */
__attribute__((noinline))
static int hw_ipc_414d_get_pos(u32 *out_pos, u32 *out_lens_id, u32 *out_err) {
    volatile struct fiz_data *d = DATA();
    *out_pos = 0u; *out_lens_id = 0u; *out_err = FIZ_ERR_NO_LENS;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_414D, G_PID_414D, 6u)) {
        *out_err = FIZ_ERR_IPC_GUARD;
        return 0;
    }
    u32 seq = 0u;
    struct fiz_ipc_414d_out r;
    r.err = 1u; r.zoom_pos = 0u; r.internal_focus_pos = 0u; r.lens_id = 0u;
    APPFW_FN(fiz_ipc_414d_fn_t, APPFW_PID_414D)(&seq, &r);
    d->ipc_414d_calls++;
    d->last_pos     = r.internal_focus_pos;
    d->last_lens_id = r.lens_id & 0xFFFFu;
    *out_pos        = r.internal_focus_pos;
    *out_lens_id    = r.lens_id & 0xFFFFu;
    *out_err        = r.err;
    return (r.err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4175_stop(void) {
    volatile struct fiz_data *d = DATA();
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4175, G_PID_4175, 6u)) return 0;
    struct fiz_ipc_4175_in in;
    in.seq_hdr          = 0u;
    in.pad04            = 0u;
    in.cmd              = 6u; /* Instant Stop ONLY (NEVER 3,4,5!) */
    in.focus_speed      = 0u;
    in.zoom_speed       = 0u;
    in.target_focus_pos = 0u;
    in.zoom_param2      = 0u;
    in.target_zoom_pos  = 0u;
    u32 err = 1u;
    APPFW_FN(fiz_ipc_4175_fn_t, APPFW_PID_4175)(&in, &err);
    d->ipc_4175_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4069_cont(u32 wire_dir) {
    volatile struct fiz_data *d = DATA();
    if (wire_dir > 2u) return 0; /* 0=Stop, 1=Near, 2=Far */
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_TX, G_CETUS_TX, 6u)) return 0;
    u8 pkt[12];
    for (u32 i = 0u; i < 12u; i++) pkt[i] = 0u;
    pkt[0] = 0x05u;
    pkt[2] = 0x69u;
    pkt[3] = 0x40u;
    pkt[8] = (u8)wire_dir;
    APPFW_FN(fiz_cetus_tx_fn_t, APPFW_CETUS_TX)(FIZ_CETUS_CH_MAIN, pkt, 12UL, 0u, (void *)0, 0UL);
    d->ipc_4069_calls++;
    return 1;
}

__attribute__((noinline))
static int hw_ipc_4020_step(i32 dir, u32 step) {
    volatile struct fiz_data *d = DATA();
    if (dir == 0 || step == 0u) return 0;
    if (step > FIZ_MAX_MF_STEP) step = FIZ_MAX_MF_STEP;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4020, G_PID_4020, 6u)) return 0;
    struct fiz_ipc_4020_in in;
    in.seq_hdr = 0u;
    in.dir     = (dir > 0) ? 0u : 1u; /* 0=Far (wire 2), 1=Near (wire 1) */
    in.step    = step;
    u32 err = 1u;
    APPFW_FN(fiz_ipc_4020_fn_t, APPFW_PID_4020)(&in, &err);
    d->ipc_4020_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_40dd_micro(i32 dir) {
    volatile struct fiz_data *d = DATA();
    if (dir == 0) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_TX, G_CETUS_TX, 6u)) return 0;
    u8 pkt[12];
    for (u32 i = 0u; i < 12u; i++) pkt[i] = 0u;
    pkt[0] = 0x05u;
    pkt[2] = 0xDDu;
    pkt[3] = 0x40u;
    pkt[8] = (dir > 0) ? 2u : 1u; /* 1=Near, 2=Far */
    APPFW_FN(fiz_cetus_tx_fn_t, APPFW_CETUS_TX)(FIZ_CETUS_CH_MAIN, pkt, 12UL, 0u, (void *)0, 0UL);
    d->ipc_40dd_calls++;
    return 1;
}

static fiz_scratch_t *alloc_scratch_anon(volatile struct fiz_data *d) {
    long p = sc6(222 /* SYS_mmap */, 0, (long)FIZ_SCRATCH_MMAP_BYTES,
                 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANON */, -1, 0);
    if ((p & 0xfffL) != 0L || (u64)p >= 0xfffffffffffff000ULL || (u64)p < 0x10000ULL) {
        return 0;
    }
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (fiz_scratch_t *)(u64)p;
}

static void free_scratch_anon(volatile struct fiz_data *d, fiz_scratch_t *sc) {
    if (sc) {
        (void)sc2(215 /* SYS_munmap */, (long)(u64)sc, (long)FIZ_SCRATCH_MMAP_BYTES);
        u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
        while (cur > 0u) {
            if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                break;
            }
        }
    }
}

static void fiz_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_FIZ, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}

void *fiz_worker_main(void *arg);

__attribute__((noinline))
static int spawn_fiz_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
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
    volatile struct fiz_data *d = DATA();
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

    for (u32 i = 0u; i < FIZ_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + FIZ_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + FIZ_LABELS[i].va_b);
        if ((cur_a != FIZ_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != FIZ_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[FIZ_NLABELS];
    for (u32 i = 0u; i < FIZ_NLABELS; i++) {
        int id = mk((void *)table, FIZ_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < FIZ_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + FIZ_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + FIZ_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct fiz_data g_fiz_host_data;
#define DATA() ((volatile struct fiz_data *)&g_fiz_host_data)

extern int  fiz_host_cetus_ready(void);
extern u32  fiz_host_sysmode(void);
extern u32  fiz_host_focus_mode(void);
extern u32  fiz_host_focus_dist_mm(void);
extern u32  fiz_host_active_sid(void);
extern u64  fiz_host_monotonic_ms(void);
extern void fiz_host_sleep_ms(u32 ms);
extern void fiz_host_request_redraw(void);
extern int  fiz_host_ipc_414d(u32 *pos, u32 *lens_id, u32 *err);
extern int  fiz_host_ipc_4175_stop(void);
extern int  fiz_host_ipc_4069(u32 wire_dir);
extern int  fiz_host_ipc_4020(i32 dir, u32 step);
extern int  fiz_host_ipc_40dd(i32 dir);
extern fiz_scratch_t *fiz_host_scratch_alloc(void);
extern void fiz_host_scratch_free(fiz_scratch_t *sc);
extern void fiz_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int  fiz_host_spawn_worker(void);
extern u32  fiz_host_label_make(void);

static int  cetus_runtime_ready(void)  { return fiz_host_cetus_ready(); }
static u32  read_sysmode(void)         { return fiz_host_sysmode(); }
static u32  read_focus_mode(void)      { return fiz_host_focus_mode(); }
static u32  read_focus_dist_mm(void)   { return fiz_host_focus_dist_mm(); }
static u32  read_active_sid(void)      { return fiz_host_active_sid(); }
static u64  read_monotonic_ms(void)    { return fiz_host_monotonic_ms(); }
static void sleep_ms(u32 ms)           { fiz_host_sleep_ms(ms); }
static void request_appfw_redraw(void) { fiz_host_request_redraw(); DATA()->wakeup_calls++; }
static int  spawn_fiz_worker(void)     { return fiz_host_spawn_worker(); }
static u32  label_make(void)           { return fiz_host_label_make(); }

static int hw_ipc_414d_get_pos(u32 *p, u32 *l, u32 *e) {
    volatile struct fiz_data *d = DATA();
    int ok = fiz_host_ipc_414d(p, l, e);
    d->ipc_414d_calls++;
    d->last_pos = *p; d->last_lens_id = *l;
    return ok;
}
static int hw_ipc_4175_stop(void) {
    DATA()->ipc_4175_calls++;
    return fiz_host_ipc_4175_stop();
}
static int hw_ipc_4069_cont(u32 wd) {
    if (wd > 2u) return 0;
    DATA()->ipc_4069_calls++;
    return fiz_host_ipc_4069(wd);
}
static int hw_ipc_4020_step(i32 dir, u32 step) {
    if (dir == 0 || step == 0u) return 0;
    if (step > FIZ_MAX_MF_STEP) step = FIZ_MAX_MF_STEP;
    DATA()->ipc_4020_calls++;
    return fiz_host_ipc_4020(dir, step);
}
static int hw_ipc_40dd_micro(i32 dir) {
    if (dir == 0) return 0;
    DATA()->ipc_40dd_calls++;
    return fiz_host_ipc_40dd(dir);
}
static fiz_scratch_t *alloc_scratch_anon(volatile struct fiz_data *d) {
    fiz_scratch_t *sc = fiz_host_scratch_alloc();
    if (sc) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return sc;
}
static void free_scratch_anon(volatile struct fiz_data *d, fiz_scratch_t *sc) {
    if (sc) {
        fiz_host_scratch_free(sc);
        if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    }
}
static void fiz_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_FIZ, prio, accent, dur_ms,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    fiz_host_emit_toast(msg, prio, accent, dur_ms);
}
#endif

static void emergency_motor_stop(void) {
    (void)hw_ipc_4069_cont(0u);
    (void)hw_ipc_4175_stop();
}

static void ensure_labels(void) {
    volatile struct fiz_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void publish_hud_snap(volatile struct fiz_data *d, const fiz_hud_snap_t *snap) {
    u32 sq = __atomic_load_n(&d->hud_seqlock, __ATOMIC_RELAXED);
    __atomic_store_n(&d->hud_seqlock, sq + 1u, __ATOMIC_RELEASE);
    {
        const u8 *sp = (const u8 *)snap;
        volatile u8 *dp = (volatile u8 *)&d->live_hud;
        for (u32 i = 0u; i < (u32)sizeof(fiz_hud_snap_t); i++) dp[i] = sp[i];
    }
    __atomic_store_n(&d->hud_seqlock, sq + 2u, __ATOMIC_RELEASE);

    if (snap->valid) {
        u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
        if (next_seq == 0u) next_seq = 1u;
        __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
    } else {
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
    }
}

static void fill_hud_base(volatile struct fiz_data *d, fiz_hud_snap_t *h, u32 phase,
                          u32 live_pos, u32 live_dist_mm) {
    u8 *zp = (u8 *)h;
    for (u32 i = 0u; i < (u32)sizeof(*h); i++) zp[i] = 0u;
    u32 mask = 0u;
    for (u32 i = 0u; i < FIZ_NCUES; i++) {
        if (d->cues[i].valid) {
            mask |= (1u << i);
            h->cue_dist_mm[i] = d->cues[i].dist_mm;
            h->cue_pos[i]     = d->cues[i].pos;
        }
    }
    h->valid        = (d->mode != (u32)FIZ_MODE_OFF && (mask != 0u || phase != FIZ_PHASE_IDLE)) ? 1u : 0u;
    h->mode         = d->mode;
    h->phase        = phase;
    h->cue_mask     = mask;
    h->live_pos     = live_pos;
    h->live_dist_mm = live_dist_mm;
    h->seq          = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
}

static void publish_sm_hud(volatile struct fiz_data *d, const fiz_seq_sm_t *sm,
                           u32 live_pos, u32 live_dist_mm) {
    fiz_hud_snap_t h;
    fill_hud_base(d, &h, sm->phase, live_pos, live_dist_mm);
    h.reverse    = sm->plan.reverse;
    h.slow4s     = sm->plan.slow4s;
    h.total_legs = (sm->plan.count > 1u) ? (sm->plan.count - 1u) : 0u;
    h.leg_idx    = sm->leg_idx;

    u32 vis = 0u;
    for (u32 i = 0u; i < sm->plan.count; i++) {
        if (sm->phase == FIZ_PHASE_DONE || i <= sm->leg_idx) {
            vis |= (1u << sm->plan.wp_slot[i]);
        }
    }
    h.visited_mask = vis;

    if (sm->phase == FIZ_PHASE_PREROLL) {
        h.from_slot      = sm->plan.wp_slot[0];
        h.to_slot        = sm->plan.wp_slot[0];
        h.active_slot    = sm->plan.wp_slot[0];
        h.raw_prog_q16   = sm->leg.last_u_q16;
        h.eased_prog_q16 = sm->leg.last_s_q16;
    } else if (sm->phase == FIZ_PHASE_PULL && sm->leg_idx + 1u < sm->plan.count) {
        h.from_slot      = sm->plan.wp_slot[sm->leg_idx];
        h.to_slot        = sm->plan.wp_slot[sm->leg_idx + 1u];
        h.active_slot    = h.from_slot;
        h.raw_prog_q16   = sm->leg.last_u_q16;
        h.eased_prog_q16 = sm->leg.last_s_q16;
    } else if (sm->phase == FIZ_PHASE_DWELL && sm->leg_idx < sm->plan.count) {
        h.from_slot      = sm->plan.wp_slot[sm->leg_idx];
        h.to_slot        = (sm->leg_idx + 1u < sm->plan.count) ? sm->plan.wp_slot[sm->leg_idx + 1u] : h.from_slot;
        h.active_slot    = sm->plan.wp_slot[sm->leg_idx];
        h.dwell_rem_ms   = (sm->plan.dwell_ms > sm->dwell_elapsed_ms) ? (sm->plan.dwell_ms - sm->dwell_elapsed_ms) : 0u;
    } else if (sm->phase == FIZ_PHASE_DONE && sm->plan.count > 0u) {
        u32 last_s       = sm->plan.wp_slot[sm->plan.count - 1u];
        h.from_slot      = last_s;
        h.to_slot        = last_s;
        h.active_slot    = last_s;
        h.raw_prog_q16   = FIZ_Q16_ONE;
        h.eased_prog_q16 = FIZ_Q16_ONE;
    }
    publish_hud_snap(d, &h);
}

static void record_trace_sample(fiz_scratch_t *sc, u32 t_ms, const fiz_seq_sm_t *sm,
                                u32 meas_pos, u32 cmd_kind) {
    if (sc->trace_count < FIZ_TRACE_CAP) {
        fiz_trace_sample_t *s = &sc->trace[sc->trace_count++];
        s->tick_ms  = t_ms;
        s->leg_idx  = sm->leg_idx;
        s->phase    = sm->phase;
        s->u_q16    = sm->leg.last_u_q16;
        s->s_q16    = sm->leg.last_s_q16;
        s->ref_pos  = sm->leg.last_ref_pos;
        s->meas_pos = meas_pos;
        s->cmd_kind = cmd_kind;
    } else {
        sc->trace_dropped++;
    }
}

static void execute_motor_cmd(const fiz_cmd_t *cmd) {
    if (cmd->stop_cont && cmd->kind != FIZ_CMD_STOP) {
        (void)hw_ipc_4069_cont(0u);
    }
    switch (cmd->kind) {
        case FIZ_CMD_STOP:
            emergency_motor_stop();
            break;
        case FIZ_CMD_CONTINUOUS:
            (void)hw_ipc_4069_cont((cmd->dir > 0) ? 2u : 1u);
            break;
        case FIZ_CMD_MF_STEP:
            (void)hw_ipc_4020_step(cmd->dir, cmd->step);
            break;
        case FIZ_CMD_MICRO_STEP:
            (void)hw_ipc_40dd_micro(cmd->dir);
            break;
        default:
            break;
    }
}

/*
 * Background Motion-Control Sequencer Worker:
 *   1. Lazily maps bounded 20 KB (< 64 KB) anonymous scratch (`mmap_live == 1`).
 *   2. Phase A (Menu-Safe Deferral): If Menu/Dialog is open, waits cleanly for Shooting screen
 *      via lock-free ScreenManager (0x075B1BB0) + 120 ms settle BEFORE moving lens!
 *   3. Phase B (Closed-Loop 50 Hz S-Curve Sequencer): Smoothly executes 2/3/4-cue forward or
 *      reverse trajectory with 0.5 s waypoint dwells, auto-cancelling IMMEDIATELY if Menu opens,
 *      manual focus ring is touched, lens swaps, or Row 0 / L38 shutdown occurs!
 *   4. Unconditionally stops motor & unmaps scratch on exit -> `mmap_live == 0`!
 */
__attribute__((used, noinline))
void *fiz_worker_main(void *arg) {
    (void)arg;
    volatile struct fiz_data *d = DATA();
    __atomic_store_n(&d->worker_state, FIZ_WORKER_RUNNING, __ATOMIC_SEQ_CST);

    fiz_scratch_t *sc = alloc_scratch_anon(d);
    if (!sc) {
        d->err = FIZ_ERR_MMAP_FAIL;
        d->seq_abort_cnt++;
        __atomic_store_n(&d->seq_active, 0u, __ATOMIC_RELEASE);
        d->worker_exits++;
        __atomic_store_n(&d->worker_state, FIZ_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        return (void *)0;
    }
    __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);

worker_restart:
    {
        u32 run_mode = __atomic_exchange_n(&d->pending_run_mode, 0u, __ATOMIC_ACQ_REL);
        if (run_mode < (u32)FIZ_MODE_RUN_SMOOTH || run_mode >= (u32)FIZ_MODE_COUNT ||
            __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u) {
            goto worker_cleanup;
        }

        u32 reverse = (run_mode == (u32)FIZ_MODE_RUN_REVERSE) ? 1u : 0u;
        u32 slow4s  = (run_mode == (u32)FIZ_MODE_RUN_SLOW4S)  ? 1u : 0u;
        __atomic_store_n(&d->seq_active, 1u, __ATOMIC_RELEASE);

        /* Snapshot cue slots safely into local stack array */
        fiz_cue_slot_t local_cues[FIZ_NCUES];
        u32 n_valid = 0u;
        for (u32 i = 0u; i < FIZ_NCUES; i++) {
            local_cues[i].valid   = d->cues[i].valid;
            local_cues[i].pos     = d->cues[i].pos;
            local_cues[i].dist_mm = d->cues[i].dist_mm;
            local_cues[i].lens_id = d->cues[i].lens_id;
            if (local_cues[i].valid) n_valid++;
        }
        if (n_valid < 2u) {
            d->err = FIZ_ERR_NEED_2_CUES;
            d->seq_abort_cnt++;
            fiz_emit_toast("FIZ \xC2\xB7 MARK AT LEAST 2 CUES", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_WARN_MS);
            goto worker_post_run;
        }

        /* Phase A: Menu-Safe Deferral (wait for Shooting LiveView screen before energizing motor!) */
        u32 sid = read_active_sid();
        d->last_sid = sid;
        if (!fiz_is_shooting_sid(sid)) {
            d->menu_deferrals++;
            fiz_hud_snap_t dh;
            fill_hud_base(d, &dh, FIZ_PHASE_DEFER_MENU, d->last_pos, d->last_dist_mm);
            dh.reverse = reverse;
            dh.slow4s  = slow4s;
            publish_hud_snap(d, &dh);
            request_appfw_redraw();

            u32 waited = 0u;
            int ready = 0;
            while (waited < FIZ_DEFER_TIMEOUT_MS) {
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                    __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
                    __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == (u32)FIZ_MODE_OFF) {
                    d->err = FIZ_ERR_USER_CANCEL;
                    goto worker_post_run;
                }
                u32 sm_v = read_sysmode();
                if (sm_v != 2u && sm_v != 3u) {
                    d->err = FIZ_ERR_BAD_MODE;
                    goto worker_post_run;
                }
                sid = read_active_sid();
                d->last_sid = sid;
                if (fiz_is_shooting_sid(sid)) {
                    ready = 1;
                    break;
                }
                sleep_ms(FIZ_DEFER_POLL_MS);
                waited += FIZ_DEFER_POLL_MS;
            }
            if (!ready) {
                d->err = FIZ_ERR_TIMEOUT;
                d->seq_abort_cnt++;
                goto worker_post_run;
            }
            /* Settle delay after Menu closes */
            for (u32 s = 0u; s < FIZ_DEFER_SETTLE_MS; s += FIZ_DEFER_POLL_MS) {
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                    __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
                    __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == (u32)FIZ_MODE_OFF) {
                    d->err = FIZ_ERR_USER_CANCEL;
                    goto worker_post_run;
                }
                sleep_ms(FIZ_DEFER_POLL_MS);
            }
            if (!fiz_is_shooting_sid(read_active_sid())) {
                d->err = FIZ_ERR_MENU_OPEN;
                d->menu_aborts++;
                d->seq_abort_cnt++;
                goto worker_post_run;
            }
        }

        /* Pre-flight MF / DMF guard (0 ms rejection if in AF-C/AF-S) */
        u32 fm = read_focus_mode();
        if (fm != 6u && fm != 4u) {
            d->err = FIZ_ERR_AF_CONFLICT;
            d->seq_abort_cnt++;
            fiz_emit_toast("FIZ \xC2\xB7 SWITCH FOCUS TO MF", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_WARN_MS);
            goto worker_post_run;
        }

        u32 cur_pos = 0u, lens_id = 0u, ipc_err = 0u;
        if (!hw_ipc_414d_get_pos(&cur_pos, &lens_id, &ipc_err) || lens_id == 0u) {
            d->err = (ipc_err == FIZ_ERR_IPC_GUARD) ? FIZ_ERR_IPC_GUARD : FIZ_ERR_NO_LENS;
            d->seq_abort_cnt++;
            fiz_emit_toast("FIZ \xC2\xB7 NO AF LENS", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_WARN_MS);
            goto worker_post_run;
        }
        if (d->stored_lens_id != 0u && lens_id != d->stored_lens_id) {
            for (u32 i = 0u; i < FIZ_NCUES; i++) d->cues[i].valid = 0u;
            d->cue_mask = 0u;
            d->stored_lens_id = 0u;
            d->swap_aborts++;
            d->seq_abort_cnt++;
            d->err = FIZ_ERR_LENS_SWAP;
            fiz_emit_toast("FIZ \xC2\xB7 LENS CHANGED CLEAR", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_WARN_MS);
            goto worker_post_run;
        }

        sc->trace_count   = 0u;
        sc->trace_dropped = 0u;
        if (!fiz_seq_sm_init(&sc->sm, local_cues, reverse, slow4s, cur_pos, lens_id)) {
            d->err = FIZ_ERR_NEED_2_CUES;
            d->seq_abort_cnt++;
            goto worker_post_run;
        }

        fiz_emit_toast(reverse ? "FIZ RUN \xC2\xB7 REVERSE D->A"
                               : (slow4s ? "FIZ RUN \xC2\xB7 A->D SLOW 4S"
                                         : "FIZ RUN \xC2\xB7 A->D SMOOTH"),
                       UX_PRIO_ACTION,
                       reverse ? UX_ACCENT_TEAL : (slow4s ? UX_ACCENT_GOLD : UX_ACCENT_CYAN),
                       FIZ_TOAST_STD_MS);

        u32 live_dist = read_focus_dist_mm();
        d->last_dist_mm = live_dist;
        publish_sm_hud(d, &sc->sm, cur_pos, live_dist);
        request_appfw_redraw();

        u64 t0_ms   = read_monotonic_ms();
        u64 prev_ms = t0_ms;

        for (;;) {
            u32 cancel_reason = FIZ_ERR_OK;
            u32 sm_v = read_sysmode();
            u32 cur_sid = read_active_sid();
            d->last_sid = cur_sid;

            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
                cancel_reason = FIZ_ERR_SHUTDOWN;
            } else if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
                       __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == (u32)FIZ_MODE_OFF) {
                cancel_reason = FIZ_ERR_USER_CANCEL;
            } else if (sm_v != 2u && sm_v != 3u) {
                cancel_reason = FIZ_ERR_BAD_MODE;
            } else if (!fiz_is_shooting_sid(cur_sid)) {
                /* Mid-pull Menu / Dialog / Playback opened -> INSTANT cancel! */
                cancel_reason = FIZ_ERR_MENU_OPEN;
            }

            u32 mpos = cur_pos, mlid = lens_id, merr = 0u;
            if (cancel_reason == FIZ_ERR_OK) {
                (void)hw_ipc_414d_get_pos(&mpos, &mlid, &merr);
                live_dist = read_focus_dist_mm();
                d->last_dist_mm = live_dist;
            }

            u64 now_ms = read_monotonic_ms();
            u32 dt_ms  = (now_ms > prev_ms) ? (u32)(now_ms - prev_ms) : FIZ_TICK_MS;
            prev_ms    = now_ms;
            if (dt_ms < 5u)   dt_ms = FIZ_TICK_MS;
            if (dt_ms > 200u) dt_ms = 200u;

            fiz_cmd_t cmd;
            u32 st = fiz_seq_sm_step(&sc->sm, mpos, mlid, merr, cancel_reason, dt_ms, &cmd);
            d->tick_cnt++;
            execute_motor_cmd(&cmd);
            record_trace_sample(sc, (u32)(now_ms - t0_ms), &sc->sm, mpos, cmd.kind);
            publish_sm_hud(d, &sc->sm, mpos, live_dist);
            if ((d->tick_cnt & 1u) == 0u || st != FIZ_STEP_RUNNING) {
                request_appfw_redraw();
            }

            if (st == FIZ_STEP_DONE) {
                d->err = FIZ_ERR_OK;
                d->seq_done_cnt++;
                fiz_emit_toast(reverse ? "FIZ \xC2\xB7 REVERSE DONE" : "FIZ \xC2\xB7 SEQUENCE DONE",
                               UX_PRIO_INFO, UX_ACCENT_TEAL, FIZ_TOAST_STD_MS);
                break;
            }
            if (st == FIZ_STEP_ABORT) {
                d->err = sc->sm.abort_reason;
                d->seq_abort_cnt++;
                if (sc->sm.abort_reason == FIZ_ERR_MENU_OPEN) {
                    d->menu_aborts++;
                    fiz_emit_toast("FIZ ABORT \xC2\xB7 MENU OPEN", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_STD_MS);
                } else if (sc->sm.abort_reason == FIZ_ERR_RING_OVERRIDE) {
                    d->ring_aborts++;
                    fiz_emit_toast("FIZ CANCEL \xC2\xB7 MANUAL RING", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_STD_MS);
                } else if (sc->sm.abort_reason == FIZ_ERR_LENS_SWAP) {
                    d->swap_aborts++;
                    for (u32 i = 0u; i < FIZ_NCUES; i++) d->cues[i].valid = 0u;
                    d->cue_mask = 0u;
                    d->stored_lens_id = 0u;
                    fiz_emit_toast("FIZ \xC2\xB7 LENS CHANGED CLEAR", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_WARN_MS);
                } else if (sc->sm.abort_reason == FIZ_ERR_STALL) {
                    d->stall_aborts++;
                    fiz_emit_toast("FIZ STOP \xC2\xB7 FOCUS LIMIT", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_STD_MS);
                } else if (sc->sm.abort_reason == FIZ_ERR_USER_CANCEL) {
                    fiz_emit_toast("FIZ \xC2\xB7 CANCELLED", UX_PRIO_ACTION, UX_ACCENT_SLATE, FIZ_TOAST_STD_MS);
                }
                break;
            }
            sleep_ms(FIZ_TICK_MS);
        }
    }

worker_post_run:
    __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->seq_active, 0u, __ATOMIC_RELEASE);
    if (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == (u32)FIZ_MODE_OFF ||
        __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        d->live_hud.valid = 0u;
    }
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
        __atomic_load_n(&d->pending_run_mode, __ATOMIC_ACQUIRE) != 0u) {
        goto worker_restart;
    }

worker_cleanup:
    emergency_motor_stop();
    __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
    free_scratch_anon(d, sc);
    request_appfw_redraw();
    d->worker_exits++;

    /* Dekker SEQ_CST barrier: prevent orphaned pending_run_mode race on worker exit */
    __atomic_store_n(&d->worker_state, FIZ_WORKER_STOPPED, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
        __atomic_load_n(&d->pending_run_mode, __ATOMIC_SEQ_CST) != 0u) {
        u32 exp = FIZ_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &exp, FIZ_WORKER_RUNNING, 0,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
            sc = alloc_scratch_anon(d);
            if (sc) {
                __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);
                goto worker_restart;
            }
            __atomic_store_n(&d->worker_state, FIZ_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        }
    }
    return (void *)0;
}

static void launch_or_requeue_worker(volatile struct fiz_data *d, u32 run_mode) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->pending_run_mode, run_mode, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->seq_active, 1u, __ATOMIC_RELEASE);

    u32 exp = FIZ_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, FIZ_WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (spawn_fiz_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->pending_run_mode, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->seq_active, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->worker_state, FIZ_WORKER_STOPPED, __ATOMIC_RELEASE);
            d->err = FIZ_ERR_SPAWN_FAIL;
        }
    }
}

/* Record live lens encoder position + physical distance into Cue Slot 0..3 (A..D) */
static void mark_cue_slot(volatile struct fiz_data *d, u32 slot) {
    if (slot >= FIZ_NCUES) return;
    if (!cetus_runtime_ready()) {
        /* Headless / Layer-1 smoke safe path (0 hardware IPC) */
        return;
    }
    u32 pos = 0u, lens_id = 0u, ipc_err = 0u;
    if (!hw_ipc_414d_get_pos(&pos, &lens_id, &ipc_err) || lens_id == 0u) {
        d->err = (ipc_err == FIZ_ERR_IPC_GUARD) ? FIZ_ERR_IPC_GUARD : FIZ_ERR_NO_LENS;
        fiz_emit_toast("FIZ \xC2\xB7 NO AF LENS", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_WARN_MS);
        return;
    }
    if (d->stored_lens_id != 0u && d->stored_lens_id != lens_id) {
        for (u32 i = 0u; i < FIZ_NCUES; i++) d->cues[i].valid = 0u;
        d->cue_mask = 0u;
        d->swap_aborts++;
    }
    u32 dist_mm = read_focus_dist_mm();
    d->stored_lens_id     = lens_id;
    d->cues[slot].valid   = 1u;
    d->cues[slot].pos     = pos;
    d->cues[slot].dist_mm = dist_mm;
    d->cues[slot].lens_id = lens_id;
    d->cue_mask          |= (1u << slot);
    d->last_pos           = pos;
    d->last_dist_mm       = dist_mm;
    d->err                = FIZ_ERR_OK;

    char tbuf[48];
    (void)fiz_format_mark_toast(tbuf, sizeof(tbuf), slot, dist_mm, pos);
    fiz_emit_toast(tbuf, UX_PRIO_ACTION, UX_ACCENT_CYAN, FIZ_TOAST_STD_MS);

    fiz_hud_snap_t h;
    fill_hud_base(d, &h, FIZ_PHASE_IDLE, pos, dist_mm);
    h.active_slot = slot;
    publish_hud_snap(d, &h);
    request_appfw_redraw();
}

/*
 * 0-Cave Standardized Peer OffBitmap Render Hook (`hdr.e_hook @ +0x34`),
 * dispatched lock-free by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(LEAF_VA, 'FIZC', 1)`):
 *   - Pure-stock 0 px rule when mode == OFF (returns 0 immediately, ZERO pixel writes!).
 *   - Composites strictly UNDER Sony HUD (`dst_hud OVER src_fiz`) with 0 px overlap on y < 48 & y >= 432!
 */
__attribute__((used, noinline))
u32 fiz_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct fiz_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == (u32)FIZ_MODE_OFF || mode >= (u32)FIZ_MODE_COUNT) return 0u;

    u32 rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (rseq == 0u || !d->live_hud.valid) return 0u;
    if (!dst_virt) return 1u;

    fiz_hud_snap_t snap;
    u32 ok = 0u;
    for (u32 tries = 0u; tries < 4u; tries++) {
        u32 s1 = __atomic_load_n(&d->hud_seqlock, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;
        const volatile u8 *sp = (const volatile u8 *)&d->live_hud;
        u8 *dp = (u8 *)&snap;
        for (u32 i = 0u; i < (u32)sizeof(fiz_hud_snap_t); i++) dp[i] = sp[i];
        u32 s2 = __atomic_load_n(&d->hud_seqlock, __ATOMIC_ACQUIRE);
        if (s1 == s2) { ok = 1u; break; }
    }
    if (!ok || !snap.valid) return 0u;

    fiz_draw_hud_offbmp(dst_virt, bmp_w, bmp_h, rowpx, fmt, &snap);
    d->drawn_seq = rseq;
    d->frames_blitted++;
    return 1u;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`fiz_avail` pinned @ +0x40 for LEAF_VA+0xA8!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 fiz_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

__attribute__((used, noinline))
u32 fiz_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((used, noinline))
u32 fiz_get(void) {
    volatile struct fiz_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= FIZ_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < FIZ_NROWS) ? m : 0u;
}

__attribute__((used, noinline))
void fiz_set(u32 raw_val) {
    volatile struct fiz_data *d = DATA();
    ensure_labels();
    if (raw_val < FIZ_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 fiz_commit(u32 alias) {
    volatile struct fiz_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < FIZ_NROWS; i++) {
        if (FIZ_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= FIZ_NROWS && st >= 1u && st <= FIZ_NROWS) {
        idx = st - 1u;
    }
    if (idx >= FIZ_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);

    if (idx == (u32)FIZ_MODE_OFF) {
        /* 0 px pure-stock rule: cancel active sequence, clear all cues A..D, revoke HUD */
        __atomic_store_n(&d->pending_run_mode, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->seq_active, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        d->live_hud.valid = 0u;
        for (u32 i = 0u; i < FIZ_NCUES; i++) {
            d->cues[i].valid   = 0u;
            d->cues[i].pos     = 0u;
            d->cues[i].dist_mm = 0u;
            d->cues[i].lens_id = 0u;
        }
        d->cue_mask       = 0u;
        d->stored_lens_id = 0u;
        d->err            = FIZ_ERR_OK;
        emergency_motor_stop();
        fiz_emit_toast("FIZ \xC2\xB7 OFF & CUES CLEARED", UX_PRIO_ACTION, UX_ACCENT_SLATE, FIZ_TOAST_STD_MS);
        request_appfw_redraw();
        return 1u;
    }

    if (idx >= (u32)FIZ_MODE_MARK_A && idx <= (u32)FIZ_MODE_MARK_D) {
        mark_cue_slot(d, idx - (u32)FIZ_MODE_MARK_A);
        return 1u;
    }

    /* Rows 5..7: Run Smooth / Run Slow 4s / Reverse D->A */
    if (!cetus_runtime_ready()) {
        /* Safe headless Layer-1 smoke path: do not spawn live motor worker when ScreenManager == 0 */
        return 1u;
    }

    u32 n_marked = 0u;
    for (u32 i = 0u; i < FIZ_NCUES; i++) if (d->cues[i].valid) n_marked++;
    if (n_marked < 2u) {
        d->err = FIZ_ERR_NEED_2_CUES;
        fiz_emit_toast("FIZ \xC2\xB7 MARK AT LEAST 2 CUES", UX_PRIO_WARN, UX_ACCENT_WARN, FIZ_TOAST_WARN_MS);
        return 1u;
    }

    launch_or_requeue_worker(d, idx);
    return 1u;
}
