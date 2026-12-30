/*
 * focus_rack_block.c — Wave 15 Track 4: 1:1 Focus Magnifier Punch-In + Universal Closed-Loop
 *                      Programmable A<->B Electronic Focus Rack (`focus_rack_c2_v1`)
 *                      Freestanding PIC AArch64 runtime block (Level 37 anonymous RX + 4 KB RW page)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Menu Placement:
 *   MENU > Cinema Lab > Focus Rack A-B (dead donor leaf 0x05a7f400, didx=0x25e, grp=597, sid=0x6d1,
 *   15 native iconless rows 2509..2523 @ 0x05a35fe8 — Row 0 neutral "Off" + 14 actions!)
 * Custom Key Placement:
 *   MENU > Setup > Operation Customize > Custom Key/Dial Set. > Focus > AF/MF > Focus Rack A-B
 *   (slot[18] @ 0x03e6f65c, cnt @ 0x03e6e338 18->19; unique en9=0 pair (0x02160098, 0x02160099), mid=365)
 *   Intercepted cleanly via single BL hook @ 0x01e79e7c -> exclusive RX cave 0x01656750..0x01656800 (0 ADRP!).
 *
 * 1-Press Custom Key Ergonomics (Shooting LiveView & Focus Magnifier screens):
 *   - Press while in 1:1   : INSTANT 1-TAP EXIT from 1:1 Focus Magnifier (no hold, never sets A/B!)
 *   - Press while Racking  : INSTANT STOP / CANCEL (PID 0x4069 Stop + PID 0x4175 Stop) + Toast
 *   - Short Tap (< 600 ms) : Set Point A -> Set Point B -> Rack A<->B (auto alternates!)
 *   - Med Hold (0.6..1.8s) : Toggle 1:1 Focus Magnifier Punch-In (4.0x FF / 2.7x S35, Standby only!)
 *   - Long Hold (>= 1.8 s) : Clear Point A & Point B
 *
 * Safety & Coherency Invariants:
 *   - 100% RAM-Only, ZERO NVRAM writes (0 Backup_write / 0x036830a8 / 0x1c032cc), ZERO cpapp patches.
 *   - Movie REC 1:1 Focus Mag (PID 0x3019) strictly gated OFF when rec_status != 0 (Spec Sec 2B).
 *   - Instant manual focus ring touch abort, us_LensID swap invalidation, non-AF lens guard,
 *     bounded velocity clamp, stall & hard-timeout guards, clean L38 worker teardown.
 *   - Lock-free Toast Mailbox at data+0x50 (exact #289 ABI for xpan_stills_c2_v1 v2 60 fps OSD).
 *   - Freestanding PIC: 0 .data, 0 .bss, 0 .got, 0 .rela, 0 ADRP, 0 ARMv8.1 LSE (Cortex-A53 safe).
 */
#include "focus_rack_core.c"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u32   (*scrmgr_top_t)(void *mgr, int kind);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

/* Verified Ver. 2.01 Cetus IPC structs & function pointer types */
struct ipc_414d_out {
    u32 err;                /* 0 if 0xf000 else 1 */
    u32 zoom_pos;           /* u16 */
    u32 internal_focus_pos; /* u32 ul_InternalFocusPos */
    u32 lens_id;            /* u16 us_LensID */
};

struct ipc_4175_in {
    u32 seq_hdr;            /* 0 */
    u32 pad04;              /* 0 */
    u32 cmd;                /* 0=Focus Direct, 6=Instant Stop (NEVER 3,4,5!) */
    u32 focus_speed;        /* 0..7 */
    u32 zoom_speed;         /* 0 */
    u32 target_focus_pos;   /* u32 target ul_InternalFocusPos (clamped to lens stops in cpapp) */
    u32 zoom_param2;        /* 0 */
    u32 target_zoom_pos;    /* 0 */
};

struct ipc_4020_in {
    u32 seq_hdr;            /* 0 */
    u32 dir;                /* 0=Far (wire 2), 1=Near (wire 1); NEVER other values! */
    u32 step;               /* 1..255 (clamped <= FR_MAX_MF_STEP=64) */
};

struct ipc_3019_in {
    u32 seq_hdr;            /* 0 */
    u32 mode;               /* 0=OFF, 2=ON_MAG1 (4.0x FF / 2.7x S35), 3=ON_MAG2 */
    u32 pos_x;              /* u16 center X (0) */
    u32 pos_y;              /* u16 center Y (0) */
    u32 sub_arg;            /* 2 for OFF, 0 for ON_MAG1 */
    u8  flag;               /* 0 */
    u8  pad[3];
};

/* Verified Ver. 2.01 appFw 0x034cc548 (PID 0x4023 volatile Focus Mode setter, 0 NVRAM!) */
struct ipc_4023_in {
    u32 seq_hdr;            /* 0 */
    u32 focus_mode;         /* 0=AF-S, 1=AF-A, 2=AF-C, 4=DMF, 6=MF */
    u32 arg2;               /* 0 */
    u32 arg3;               /* 0 */
    u32 arg4;               /* 0 */
};

typedef void (*ipc_414d_fn_t)(const u32 *seq_in, struct ipc_414d_out *out);
typedef void (*ipc_4175_fn_t)(const struct ipc_4175_in *in, u32 *out_err);
typedef void (*ipc_4020_fn_t)(const struct ipc_4020_in *in, u32 *out_err);
typedef void (*ipc_3019_fn_t)(const struct ipc_3019_in *in, u32 *out_err);
typedef void (*ipc_4023_fn_t)(const struct ipc_4023_in *in, u32 *out_err);
typedef void (*cetus_tx_fn_t)(u32 ch, const void *tx_pkt, u64 tx_len,
                              u32 rx_pid, void *rx_buf, u64 rx_len);

struct focus_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[16]; };

#include "focus_rack_pool.h"
#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "wave24_frontier_peer.h"

#define FR_DIST_INF_MM   0x7FFFFFFFu

#define WORKER_STOPPED   0u
#define WORKER_STARTING  1u
#define WORKER_RUNNING   2u

#define FR_JOB_NONE       0u
#define FR_JOB_RACK       1u
#define FR_JOB_HYPERFOCAL 2u

#define CETUS_CH_MAIN    0x90030001u
#define EV_NOOP_SENTINEL 0x20000001u

/* Verified Ver. 2.01 LiveView + Focus Magnifier screen masks (matches xpan_stills_block.c L180) */
#define FR_LCD_SID_MASK  0x00805A2Du /* sids {0,2,3,5,9,11,12,14,23} */
#define FR_EVF_SID_MASK  0x01002412u /* sids {1,4,10,13,24} */
#define FR_MAG_SID_MASK  0x001F8000u /* sids {15,16,17,18,19,20} */

/*
 * 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact ABI confirmed in board #289 with xpan_stills_c2_v1 v2:
 *   +0x00: magic   = 0x4B524346 ('FCRK')
 *   +0x04: version = 1
 *   +0x08: base    = appFw.so load base
 *   +0x10: data    = 4096 B RW volatile data page
 *   +0x18: e_avail = 0x40 (pinned in .text.1avail)
 */
#define FOCUS_HUD_CAP_MAGIC 0x48554432u /* '2DUH' @ hdr+0x38: advertises LiveView Armed HUD Pill @ data+0x100 */

struct focus_hdr {
    u32 magic, version;   /* +0x00: FOCUS_MAGIC ('FCRK'), +0x04: 1 */
    u64 base;             /* +0x08: appFw.so load base (filled by L37 loader) */
    u64 data;             /* +0x10: 4096 B RW data page (filled by L37 loader) */
    u32 e_avail;          /* +0x18: 0x40 */
    u32 e_get;            /* +0x1c */
    u32 e_set;            /* +0x20 */
    u32 e_commit;         /* +0x24 */
    u32 e_cond;           /* +0x28 */
    u32 e_ck_hook;        /* +0x2c: called by RX cave 0x01656750 */
    u32 e_worker;         /* +0x30: offset of focus_worker_main from &H */
    u32 nrows;            /* +0x34: 15 (Row 0 neutral Off + 14 actions) */
    u32 pad[2];           /* +0x38: FOCUS_HUD_CAP_MAGIC ('2DUH'), +0x3c: 0 */
};

_Static_assert(sizeof(struct focus_hdr) == 0x40u, "focus_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct focus_hdr, magic)     == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct focus_hdr, version)   == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct focus_hdr, base)      == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct focus_hdr, data)      == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct focus_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct focus_hdr, e_ck_hook) == 0x2cu, "hdr.e_ck_hook");
_Static_assert(__builtin_offsetof(struct focus_hdr, e_worker)  == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct focus_hdr, pad)       == 0x38u, "hdr.pad[0] @ +0x38");

/*
 * 4096 B anonymous RW volatile state page (H.data).
 *   dw[0..5]   (0x00..0x17): Standard L36/37/38 summary fields
 *   dw[6..19]  (0x18..0x4f): Focus Rack & safety telemetry
 *   0x50..0x7f             : Lock-free Toast Mailbox polled by xpan_stills_c2_v1 v2 (#289)
 *   0x80..0xff             : Extended runtime state, IPC telemetry & deferred Menu auto-fire
 *   0x100..0x133           : Lock-free Live View Armed HUD Pill (exact #310 ABI!)
 */
struct focus_data {
    /* 0x00..0x17: Standard L36/37/38 header */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Focus Rack core state & telemetry */
    u32 err;
    u32 shutdown;
    u32 worker_state;
    u32 rack_active;
    u32 has_a;
    u32 has_b;
    u32 pos_a;
    u32 pos_b;
    u32 stored_lens_id;
    u32 speed_idx;
    u32 target_mark;
    u32 punch_active;
    u32 ok_cnt;
    u32 abort_cnt;

    /* 0x50..0x7f: Lock-free Cinema OSD Toast Mailbox (exact #289 ABI!) */
    u32  toast_seq;       /* +0x50: incremented with RELEASE after writing accent/dur/text */
    u32  toast_accent;    /* +0x54: 0=GOLD, 1=TEAL, 2=CYAN, 3=WARN */
    u32  toast_dur_ms;    /* +0x58: 500..4000 ms */
    char toast_text[36];  /* +0x5c..+0x7f: NUL-terminated ASCII (<= 35 chars) */

    /* 0x80..0xef: Extended volatile runtime state & IPC telemetry (28 u32s = 0x70 B) */
    u32 cancel_req;
    u32 speed_init;
    u32 last_pos;
    u32 last_lens_id;
    u32 last_414d_err;
    u32 ck_press_cnt;
    u32 ck_rel_cnt;
    u32 ck_intercepted;
    u32 rec_mag_blocked;
    u32 orig_init_mag;
    u32 init_mag_saved;
    u32 spawns;
    u32 exits;
    u32 ring_aborts;
    u32 swap_aborts;
    u32 stall_aborts;
    u32 native_fallbacks;
    u32 tick_cnt;
    u32 ipc_414d_calls;
    u32 ipc_4175_calls;
    u32 ipc_4069_calls;
    u32 ipc_4020_calls;
    u32 ipc_40dd_calls;
    u32 ipc_3019_calls;
    u32 job_src_pos;
    u32 job_dst_pos;
    u32 job_lens_id;
    u32 job_speed_idx;

    /* 0xf0..0xff: Deferred Menu-Exit Auto-Fire & active job flags */
    u32 deferred_action;  /* +0xf0: FR_DEF_* (auto-fires on LiveView return!) */
    u32 job_target_mark;  /* +0xf4 */
    u32 job_used_native;  /* +0xf8 */
    u32 defer_fires;      /* +0xfc */

    /* 0x100..0x133: Lock-free Live View Armed HUD Pill (exact #310 ABI for xpan_stills v2.1!) */
    u32  hud_active;      /* +0x100 (dw[64]): 0=hidden, 1=visible compact pill */
    u32  hud_accent;      /* +0x104 (dw[65]): 0=GOLD, 1=TEAL, 2=CYAN, 3=WARN */
    u32  hud_prog_pct;    /* +0x108 (dw[66]): 0..100 live progress bar, or 0xFFFFFFFFu=none */
    char hud_text[36];    /* +0x10c..+0x12f : NUL-terminated ASCII (<= 35 chars) */
    u32  hud_seq;         /* +0x130 (dw[76]): incremented with RELEASE on every update */

    /* 0x134+: Remaining internal state */
    u32 defer_cancels;
    u32 lv_armed;         /* Wave 19 F-05: 1 when user armed LiveView Focus Rack mode from Menu */
    u32 dist_a_mm;        /* +0x13c: Wave 23A UX-05 physical distance A (mm; 0x7FFFFFFF=INF, 0=unavail) */
    u32 dist_b_mm;        /* +0x140: Wave 23A UX-05 physical distance B (mm; 0x7FFFFFFF=INF, 0=unavail) */
    struct fr_ck_state ck;
    u64 synth_ms;
    u64 libobj_base;
    u64 rec_reserved[30];   /* Preserves fixed +0x260 lim_active & +0x0300 hyp peer ABI across row growth */
    u32 job_kind;           /* FR_JOB_NONE=0, FR_JOB_RACK=1, FR_JOB_HYPERFOCAL=2 */
    u32 ipc_4023_calls;
    /* Wave 25: Universal Software AF Focus Range Limiter state (+0x260..+0x283, 36 B) */
    u32 lim_active;         /* +0x260: 1 = closed-loop [lim_lo..lim_hi] limiter armed */
    u32 lim_lo;             /* +0x264: min(pos_a, pos_b) */
    u32 lim_hi;             /* +0x268: max(pos_a, pos_b) */
    u32 lim_clamps;         /* +0x26c: total PID 0x4175 zone clamps issued */
    u32 lim_last_clamp_pos; /* +0x270: last clamp target issued */
    u32 lim_ring_skips;     /* +0x274: ticks yielded to manual MF / ring override */
    u32 lim_poll_ticks;     /* +0x278: total 50 Hz limiter poll ticks */
    u32 lim_dist_lo_mm;     /* +0x27c: near limit physical distance (mm) */
    u32 lim_dist_hi_mm;     /* +0x280: far limit physical distance (mm) */
    u8  pad_to_hyp[W24_HYPF_PEER_OFF - 0x284u];
    struct w24_hyp_peer hyp; /* Fixed +0x0300: Wave 24 Hyperfocal + Wave 25 AF Limiter peer ABI! */
    u64 rec[2u * FOCUS_NLABELS]; /* Internal MakeText records (+0x0340; safely decoupled from peer ABI) */
};

_Static_assert(__builtin_offsetof(struct focus_data, staged)          == 0x00u, "dw[0]");
_Static_assert(__builtin_offsetof(struct focus_data, shutdown)        == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct focus_data, worker_state)    == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct focus_data, rack_active)     == 0x24u, "dw[9] rack_active");
_Static_assert(__builtin_offsetof(struct focus_data, toast_seq)       == 0x50u, "toast_seq @ +0x50");
_Static_assert(__builtin_offsetof(struct focus_data, toast_accent)    == 0x54u, "toast_accent @ +0x54");
_Static_assert(__builtin_offsetof(struct focus_data, toast_dur_ms)    == 0x58u, "toast_dur_ms @ +0x58");
_Static_assert(__builtin_offsetof(struct focus_data, toast_text)      == 0x5cu, "toast_text @ +0x5c");
_Static_assert(__builtin_offsetof(struct focus_data, cancel_req)      == 0x80u, "cancel_req @ +0x80");
_Static_assert(__builtin_offsetof(struct focus_data, orig_init_mag)   == 0xa4u, "orig_init_mag @ +0xa4");
_Static_assert(__builtin_offsetof(struct focus_data, init_mag_saved)  == 0xa8u, "init_mag_saved @ +0xa8");
_Static_assert(__builtin_offsetof(struct focus_data, deferred_action) == 0xf0u, "deferred_action @ +0xf0");
_Static_assert(__builtin_offsetof(struct focus_data, hud_active)      == 0x100u, "hud_active @ +0x100");
_Static_assert(__builtin_offsetof(struct focus_data, hud_accent)      == 0x104u, "hud_accent @ +0x104");
_Static_assert(__builtin_offsetof(struct focus_data, hud_prog_pct)    == 0x108u, "hud_prog_pct @ +0x108");
_Static_assert(__builtin_offsetof(struct focus_data, hud_text)        == 0x10cu, "hud_text @ +0x10c");
_Static_assert(__builtin_offsetof(struct focus_data, hud_seq)         == 0x130u, "hud_seq @ +0x130");
_Static_assert(__builtin_offsetof(struct focus_data, lv_armed)        == 0x138u, "lv_armed @ +0x138");
_Static_assert(__builtin_offsetof(struct focus_data, dist_a_mm)       == 0x13cu, "dist_a_mm @ +0x13c");
_Static_assert(__builtin_offsetof(struct focus_data, dist_b_mm)       == 0x140u, "dist_b_mm @ +0x140");
_Static_assert(__builtin_offsetof(struct focus_data, lim_active)      == 0x260u, "lim_active @ +0x260");
_Static_assert(__builtin_offsetof(struct focus_data, hyp)             == W24_HYPF_PEER_OFF, "hyp peer @ +0x0300");
_Static_assert(sizeof(struct focus_data) <= 4096u, "focus_data must fit in 4KB page");

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct focus_hdr H = {
    FOCUS_MAGIC, 1u, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, 0u, 0u, FOCUS_NROWS, { FOCUS_HUD_CAP_MAGIC, 0u }
};

#define APPFW_FN(type, addr)   ((type)(H.base + (addr)))
#define DATA()                 ((volatile struct focus_data *)H.data)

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

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static u32 read_sysmode_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

static u32 read_apsc_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_APSC_OFF);
}

static u32 read_mag_mode_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    u32 m1 = *(const volatile u32 *)(H.base + APPFW_MAG_MODE_OFF);
    u32 m2 = *(const volatile u32 *)(H.base + APPFW_MAG_STATE_OFF);
    return (m1 != 0u) ? m1 : m2;
}

static u32 read_focus_mode_direct(void) {
    if (H.base < 0x10000ULL) return 6u; /* default MF if unmapped */
    return *(const volatile u32 *)(H.base + APPFW_FOCUS_MODE_OFF);
}

static u32 read_focus_dist_mm_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, APPFW_GETTER_FOCUS_DIST_MM, G_FOCUS_DIST_MM, 5u)) return 0u;
    u32 raw = *(const volatile u32 *)(H.base + APPFW_FOCUS_DIST_MM_OFF);
    if (raw == FR_DIST_INF_MM) return FR_DIST_INF_MM;
    if ((i32)raw <= 0) return 0u;
    return raw;
}

static void read_optics_direct(u32 *out_focal_mm, u16 *out_fno_x10, u32 *out_apsc) {
    u32 raw_f = 0u, cnum = 0u, cden = 0u, apsc = 0u;
    u16 raw_a = 0u;
    if (H.base >= 0x10000ULL) {
        if (prologue_ok(H.base, APPFW_GETTER_FOCAL_MM, G_FOCAL_MM, 5u)) {
            raw_f = *(const volatile u32 *)(H.base + APPFW_FOCAL_MM_OFF);
        }
        if (prologue_ok(H.base, APPFW_GETTER_APERTURE, G_APERTURE, 5u)) {
            raw_a = *(const volatile u16 *)(H.base + APPFW_APERTURE_OFF);
            if (raw_a == 0u) {
                cnum = *(const volatile u32 *)(H.base + APPFW_CINE_IRIS_OFF);
                cden = *(const volatile u32 *)(H.base + APPFW_CINE_IRIS_DEN_OFF);
            }
        }
        if (prologue_ok(H.base, APPFW_GETTER_APSC, G_APSC, 5u)) {
            apsc = (*(const volatile u32 *)(H.base + APPFW_APSC_OFF) != 0u) ? 1u : 0u;
        }
    }
    fr_normalize_optics(raw_f, raw_a, cnum, cden, out_focal_mm, out_fno_x10);
    if (out_apsc) *out_apsc = apsc;
}

static int cetus_runtime_ready(void);

__attribute__((noinline))
static int hw_ipc_4023_focus_mode(u32 focus_mode) {
    volatile struct focus_data *d = DATA();
    /* Permitted Sony focus mode values: 0=AF-S, 1=AF-A, 2=AF-C, 4=DMF, 6=MF (volatile RAM ONLY!) */
    if (focus_mode > 6u || focus_mode == 3u || focus_mode == 5u) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4023, G_PID_4023, 8u)) return 0;
    struct ipc_4023_in in;
    in.seq_hdr    = 0u;
    in.focus_mode = focus_mode;
    in.arg2       = 0u;
    in.arg3       = 0u;
    in.arg4       = 0u;
    u32 err = 1u;
    APPFW_FN(ipc_4023_fn_t, APPFW_PID_4023)(&in, &err);
    d->ipc_4023_calls++;
    if (err == 0u && prologue_ok(H.base, APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, 5u)) {
        /* Keep volatile RAM mirror synced immediately (0 NVRAM!) */
        *(volatile u32 *)(H.base + APPFW_FOCUS_MODE_OFF) = focus_mode;
    }
    return (err == 0u) ? 1 : 0;
}

static inline ux_u64 focus_appfw_base(void) {
    return (ux_u64)H.base;
}

static void write_init_mag_ram_only(volatile struct focus_data *d, u32 val) {
    /* 100% VOLATILE RAM WRITE ONLY — NEVER calls stock 0x1c032cc / Backup_write 0x36830a8! */
    if (H.base < 0x10000ULL) return;
    volatile u32 *p = (volatile u32 *)(H.base + APPFW_INIT_MAG_OFF);
    if (!__atomic_load_n(&d->init_mag_saved, __ATOMIC_ACQUIRE)) {
        d->orig_init_mag = *p;
        __atomic_store_n(&d->init_mag_saved, 1u, __ATOMIC_RELEASE);
    }
    *p = val;
}

static int is_liveview_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (FR_LCD_SID_MASK | FR_EVF_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u) ? 1 : 0;
}

/* Thread-safe 100% lock-free ScreenManager z-order reader matching appFw 0x1e4bd4c / 0x1e77454
 * (ZERO virtual calls -> safe from BOTH UI thread AND background 50 Hz worker thread!). */
static u32 focus_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                        const volatile u64 *ctrl3,
                                        const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

static u32 read_active_screen_id(void) {
    if (H.base < 0x10000ULL) return 0x4b7u;
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return focus_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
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

static u64 read_monotonic_ms(void) {
    struct { long tv_sec; long tv_nsec; } ts;
    ts.tv_sec = 0L; ts.tv_nsec = 0L;
    if (sc2(113, 1L, (long)&ts) == 0L) { /* SYS_clock_gettime(CLOCK_MONOTONIC) */
        return (u64)ts.tv_sec * 1000ULL + (u64)(ts.tv_nsec / 1000000L);
    }
    volatile struct focus_data *d = DATA();
    d->synth_ms += 20ULL;
    return d->synth_ms;
}

static void sleep_ms(u32 ms) {
    struct { long tv_sec; long tv_nsec; } ts;
    ts.tv_sec  = (long)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(101, (long)&ts, 0L); /* SYS_nanosleep */
}

/* True on a real booted im.elf camera (ScreenManager initialized); false in offline/headless harness */
static int cetus_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

/* Cetus IPC hardware wrappers with prologue & runtime readiness verification */
__attribute__((noinline))
static int hw_ipc_414d_get_pos(u32 *out_pos, u32 *out_lens_id, u32 *out_err) {
    volatile struct focus_data *d = DATA();
    if (!cetus_runtime_ready()) {
        *out_pos = 0u; *out_lens_id = 0u; *out_err = FR_ERR_NO_LENS;
        return 0;
    }
    if (!prologue_ok(H.base, APPFW_PID_414D, G_PID_414D, 6u)) {
        *out_err = FR_ERR_IPC_GUARD;
        return 0;
    }
    u32 seq = 0u;
    struct ipc_414d_out r;
    r.err = 1u; r.zoom_pos = 0u; r.internal_focus_pos = 0u; r.lens_id = 0u;
    APPFW_FN(ipc_414d_fn_t, APPFW_PID_414D)(&seq, &r);
    d->ipc_414d_calls++;
    d->last_pos      = r.internal_focus_pos;
    d->last_lens_id  = r.lens_id & 0xFFFFu;
    d->last_414d_err = r.err;
    *out_pos     = r.internal_focus_pos;
    *out_lens_id = r.lens_id & 0xFFFFu;
    *out_err     = r.err;
    return (r.err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4175_preset(u32 cmd, u32 target_pos, u32 speed) {
    volatile struct focus_data *d = DATA();
    /* Strict safety guard: ONLY cmd 0 (Focus Direct) and cmd 6 (Stop) permitted! NEVER 3,4,5! */
    if (cmd != 0u && cmd != 6u) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4175, G_PID_4175, 6u)) return 0;
    struct ipc_4175_in in;
    in.seq_hdr          = 0u;
    in.pad04            = 0u;
    in.cmd              = cmd;
    in.focus_speed      = (speed <= 7u) ? speed : 7u;
    in.zoom_speed       = 0u;
    in.target_focus_pos = target_pos;
    in.zoom_param2      = 0u;
    in.target_zoom_pos  = 0u;
    u32 err = 1u;
    APPFW_FN(ipc_4175_fn_t, APPFW_PID_4175)(&in, &err);
    d->ipc_4175_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4069_cont(u32 wire_dir) {
    volatile struct focus_data *d = DATA();
    /* wire_dir: 0=Stop, 1=Near, 2=Far */
    if (wire_dir > 2u) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_TX, G_CETUS_TX, 6u)) return 0;
    u8 pkt[12];
    for (u32 i = 0u; i < 12u; i++) pkt[i] = 0u;
    pkt[0] = 0x05u;
    pkt[2] = 0x69u;
    pkt[3] = 0x40u;
    pkt[8] = (u8)wire_dir;
    APPFW_FN(cetus_tx_fn_t, APPFW_CETUS_TX)(CETUS_CH_MAIN, pkt, 12UL, 0u, (void *)0, 0UL);
    d->ipc_4069_calls++;
    return 1;
}

__attribute__((noinline))
static int hw_ipc_4020_step(i32 dir, u32 step) {
    volatile struct focus_data *d = DATA();
    if (dir == 0 || step == 0u) return 0;
    if (step > FR_MAX_MF_STEP) step = FR_MAX_MF_STEP;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4020, G_PID_4020, 6u)) return 0;
    struct ipc_4020_in in;
    in.seq_hdr = 0u;
    /* Verified appFw 0x3539574: in.dir==0 -> wire 2 (Far), in.dir==1 -> wire 1 (Near) */
    in.dir     = (dir > 0) ? 0u : 1u;
    in.step    = step;
    u32 err = 1u;
    APPFW_FN(ipc_4020_fn_t, APPFW_PID_4020)(&in, &err);
    d->ipc_4020_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_40dd_micro(i32 dir) {
    volatile struct focus_data *d = DATA();
    if (dir == 0) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_TX, G_CETUS_TX, 6u)) return 0;
    u8 pkt[12];
    for (u32 i = 0u; i < 12u; i++) pkt[i] = 0u;
    pkt[0] = 0x05u;
    pkt[2] = 0xDDu;
    pkt[3] = 0x40u;
    /* Verified cpapp 0x0359b8c: 1=Near, 2=Far */
    pkt[8] = (dir > 0) ? 2u : 1u;
    APPFW_FN(cetus_tx_fn_t, APPFW_CETUS_TX)(CETUS_CH_MAIN, pkt, 12UL, 0u, (void *)0, 0UL);
    d->ipc_40dd_calls++;
    return 1;
}

__attribute__((noinline))
static int hw_ipc_3019_mag(u32 mode, u32 sub_arg) {
    volatile struct focus_data *d = DATA();
    /* Only mode 0 (OFF), 2 (ON_MAG1 4.0x/2.7x), 3 (ON_MAG2) permitted */
    if (mode != 0u && mode != 2u && mode != 3u) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_3019, G_PID_3019, 6u)) return 0;
    struct ipc_3019_in in;
    in.seq_hdr = 0u;
    in.mode    = mode;
    /* Read current Sony volatile FocusMag center-relative pos (defaults 0,0 = exact frame center) */
    i32 px = *(const volatile i32 *)(H.base + APPFW_MAG_POSX_OFF);
    i32 py = *(const volatile i32 *)(H.base + APPFW_MAG_POSY_OFF);
    in.pos_x   = (px >= -640 && px <= 640) ? (u32)(u16)(px & 0xFFFF) : 0u;
    in.pos_y   = (py >= -480 && py <= 480) ? (u32)(u16)(py & 0xFFFF) : 0u;
    in.sub_arg = sub_arg;
    in.flag    = 0u;
    in.pad[0] = 0u; in.pad[1] = 0u; in.pad[2] = 0u;
    u32 err = 1u;
    APPFW_FN(ipc_3019_fn_t, APPFW_PID_3019)(&in, &err);
    d->ipc_3019_calls++;
    if (err == 0u) {
        /* Sync volatile RAM magnifier state (0 NVRAM!) so native & custom toggles stay aligned */
        *(volatile u32 *)(H.base + APPFW_MAG_STATE_OFF) = mode;
        *(volatile u32 *)(H.base + APPFW_MAG_MODE_OFF)  = mode;
    }
    return (err == 0u) ? 1 : 0;
}

void *focus_worker_main(void *arg);

__attribute__((noinline))
static int spawn_worker_thread(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_attr_init_t    fn_ainit = (pt_attr_init_t)dl((void *)0, s_ainit);
    pt_attr_setint_t  fn_adet  = (pt_attr_setint_t)dl((void *)0, s_adet);
    pt_attr_destroy_t fn_adest = (pt_attr_destroy_t)dl((void *)0, s_adest);
    pt_create_t       fn_pcr   = (pt_create_t)dl((void *)0, s_pcr);
    if (!fn_pcr) return 0;

    u8 attr[128];
    for (u32 i = 0u; i < sizeof(attr); i++) attr[i] = 0u;
    int has_attr = 0;
    if (fn_ainit && fn_ainit(attr) == 0) {
        has_attr = 1;
        if (fn_adet) (void)fn_adet(attr, 1); /* PTHREAD_CREATE_DETACHED = 1 */
    }
    /* Compute PIC entry address via &H + H.e_worker (0 GOT, 0 relocs!) */
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0UL;
    int rc = fn_pcr(&tid, has_attr ? (const void *)attr : (const void *)0, entry, (void *)0);
    if (has_attr && fn_adest) (void)fn_adest(attr);
    return (rc == 0) ? 1 : 0;
}

/* Synthesize runtime 0x01xxxxxx labels for leaf 0x5a7f400 & native rows 2509..2519.
   CRITICAL: ONLY writes to appFw.so RELRO label slots! NEVER writes to pb_block! */
__attribute__((noinline)) static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct focus_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;

    u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;

    for (u32 k = 0u; k < FOCUS_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + FOCUS_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + FOCUS_LABELS[k].va_b);
        if (!(va == FOCUS_LABELS[k].exp_a || (va >> 24u) == 1u) ||
            !(vb == FOCUS_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;

    u32 code = 1u;
    for (u32 k = 0u; k < FOCUS_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, FOCUS_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + FOCUS_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + FOCUS_LABELS[k].va_b)) != 4) {
            code = 5u;
        }
    }
    sc1(57, fd);
    return code;
}

#else /* HOST_TEST hooks */
extern struct focus_data g_host_data;
#define DATA() ((volatile struct focus_data *)&g_host_data)
static u32  host_sysmode(void);
static u32  host_rec_status(void);
static u32  host_apsc(void);
static u32  host_mag_mode(void);
static u32  host_focus_mode(void);
static u32  host_focus_dist_mm(void);
static void host_read_optics(u32 *out_focal_mm, u16 *out_fno_x10, u32 *out_apsc);
static int  host_ipc_4023(u32 focus_mode);
static void host_write_init_mag(u32 val);
static u32  host_read_init_mag(void);
static u32  host_active_screen_id(void);
static void host_request_redraw(void);
static u64  host_monotonic_ms(void);
static void host_sleep_ms(u32 ms);
static int  host_ipc_414d(u32 *pos, u32 *lens_id, u32 *err);
static int  host_ipc_4175(u32 cmd, u32 target_pos, u32 speed);
static int  host_ipc_4069(u32 wire_dir);
static int  host_ipc_4020(i32 dir, u32 step);
static int  host_ipc_40dd(i32 dir);
static int  host_ipc_3019(u32 mode, u32 sub_arg);
static int  host_spawn_worker(void *(*fn)(void *));
static u32  host_label_make(void);

static u32  read_sysmode_direct(void)    { return host_sysmode(); }
static u32  read_rec_status_direct(void) { return host_rec_status(); }
static u32  read_apsc_direct(void)       { return host_apsc(); }
static u32  read_mag_mode_direct(void)   { return host_mag_mode(); }
static u32  read_focus_mode_direct(void) { return host_focus_mode(); }
static u32  read_focus_dist_mm_direct(void) { return host_focus_dist_mm(); }
static void read_optics_direct(u32 *out_focal_mm, u16 *out_fno_x10, u32 *out_apsc) {
    host_read_optics(out_focal_mm, out_fno_x10, out_apsc);
}
static int  hw_ipc_4023_focus_mode(u32 focus_mode) {
    if (focus_mode > 6u || focus_mode == 3u || focus_mode == 5u) return 0;
    DATA()->ipc_4023_calls++;
    return host_ipc_4023(focus_mode);
}
static inline ux_u64 focus_appfw_base(void) { return 0ULL; }
static void write_init_mag_ram_only(volatile struct focus_data *d, u32 val) {
    if (!d->init_mag_saved) {
        d->orig_init_mag  = host_read_init_mag();
        d->init_mag_saved = 1u;
    }
    host_write_init_mag(val);
}
static u32  read_active_screen_id(void)  { return host_active_screen_id(); }
static void request_appfw_redraw(void)   { host_request_redraw(); }
static u64  read_monotonic_ms(void)      { return host_monotonic_ms(); }
static void sleep_ms(u32 ms)             { host_sleep_ms(ms); }
static int  hw_ipc_414d_get_pos(u32 *p, u32 *l, u32 *e) {
    volatile struct focus_data *d = DATA();
    int ok = host_ipc_414d(p, l, e);
    d->ipc_414d_calls++;
    d->last_pos = *p; d->last_lens_id = *l; d->last_414d_err = *e;
    return ok;
}
static int  hw_ipc_4175_preset(u32 cmd, u32 tgt, u32 spd) {
    if (cmd != 0u && cmd != 6u) return 0;
    DATA()->ipc_4175_calls++;
    return host_ipc_4175(cmd, tgt, spd);
}
static int  hw_ipc_4069_cont(u32 wd) {
    if (wd > 2u) return 0;
    DATA()->ipc_4069_calls++;
    return host_ipc_4069(wd);
}
static int  hw_ipc_4020_step(i32 dir, u32 step) {
    if (dir == 0 || step == 0u) return 0;
    if (step > FR_MAX_MF_STEP) step = FR_MAX_MF_STEP;
    DATA()->ipc_4020_calls++;
    return host_ipc_4020(dir, step);
}
static int  hw_ipc_40dd_micro(i32 dir) {
    if (dir == 0) return 0;
    DATA()->ipc_40dd_calls++;
    return host_ipc_40dd(dir);
}
static int  hw_ipc_3019_mag(u32 mode, u32 sub_arg) {
    if (mode != 0u && mode != 2u && mode != 3u) return 0;
    DATA()->ipc_3019_calls++;
    return host_ipc_3019(mode, sub_arg);
}
void *focus_worker_main(void *arg);
static int  spawn_worker_thread(void)    { return host_spawn_worker(focus_worker_main); }
static u32  label_make(void)             { return host_label_make(); }
#endif

/* =========================================================================
 * Lock-Free Toast & Live View Armed HUD Pill Publishers (UXMB v1 + #289/#310 ABIs)
 * ========================================================================= */

static void focus_post_toast(volatile struct focus_data *d, const char *msg,
                             u32 prio, u32 accent, u32 dur_ms) {
    if (dur_ms < 500u)  dur_ms = 500u;
    if (dur_ms > 4000u) dur_ms = 4000u;
    /* 1. Wave 23A UXMB v1 ring bus publish (47-char text, priority tier, full 5-accent palette) */
    (void)ux_post_toast(focus_appfw_base(), UX_SRC_RACK, prio, accent, dur_ms,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    /* 2. Legacy +0x50 mailbox publish (100% Wave 15-21 compatibility!) */
    u32 i = 0u;
    while (i < 35u && msg[i] != '\0') {
        d->toast_text[i] = msg[i];
        i++;
    }
    d->toast_text[i] = '\0';
    d->toast_accent  = (accent <= FR_ACCENT_WARN) ? accent : FR_ACCENT_CYAN;
    d->toast_dur_ms  = dur_ms;
    u32 seq = __atomic_load_n(&d->toast_seq, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&d->toast_seq, seq, __ATOMIC_RELEASE);
    request_appfw_redraw();
}

static void focus_emit_toast(volatile struct focus_data *d, const char *msg,
                             u32 accent, u32 dur_ms) {
    u32 prio = (accent == UX_ACCENT_WARN) ? UX_PRIO_WARN : UX_PRIO_ACTION;
    focus_post_toast(d, msg, prio, accent, dur_ms);
}

static void focus_set_hud(volatile struct focus_data *d, u32 active, u32 accent,
                          u32 prog_pct, const char *msg) {
    u32 i = 0u;
    if (active && msg) {
        while (i < 35u && msg[i] != '\0') {
            d->hud_text[i] = msg[i];
            i++;
        }
    }
    d->hud_text[i] = '\0';
    d->hud_accent   = accent;
    d->hud_prog_pct = prog_pct;
    __atomic_store_n(&d->hud_active, active ? 1u : 0u, __ATOMIC_RELEASE);
    u32 seq = __atomic_load_n(&d->hud_seq, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&d->hud_seq, seq, __ATOMIC_RELEASE);
    request_appfw_redraw();
}

/* Append unsigned decimal (0..99999) into buf[pos..cap-1] (0 libc!) */
static u32 fr_append_str(char *buf, u32 pos, u32 cap, const char *s) {
    while (*s != '\0' && pos + 1u < cap) buf[pos++] = *s++;
    return pos;
}
static u32 fr_append_u32(char *buf, u32 pos, u32 cap, u32 v) {
    char tmp[12];
    u32 n = 0u;
    if (v == 0u) {
        if (pos + 1u < cap) buf[pos++] = '0';
        return pos;
    }
    while (v > 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u && pos + 1u < cap) buf[pos++] = tmp[--n];
    return pos;
}

/* Format physical focus distance ("1.2M", "3.8M", "INF"), falling back cleanly to
   encoder ticks when dist_mm == 0 (unencoded / vintage lens). 0 libc, 0 floating-point! */
static u32 fr_append_mark_dist(char *buf, u32 pos, u32 cap, u32 dist_mm, u32 enc_pos) {
    if (dist_mm == 0u) {
        return fr_append_u32(buf, pos, cap, enc_pos);
    }
    if (dist_mm >= FR_DIST_INF_MM) {
        return fr_append_str(buf, pos, cap, "INF");
    }
    if (dist_mm >= 99950u) {
        u32 meters = (dist_mm + 500u) / 1000u;
        pos = fr_append_u32(buf, pos, cap, meters);
        return fr_append_str(buf, pos, cap, "M");
    }
    u32 d10 = (dist_mm + 50u) / 100u;
    if (d10 == 0u) d10 = 1u;
    pos = fr_append_u32(buf, pos, cap, d10 / 10u);
    if (pos + 1u < cap) buf[pos++] = '.';
    if (pos + 1u < cap) buf[pos++] = (char)('0' + (d10 % 10u));
    return fr_append_str(buf, pos, cap, "M");
}

static const char *fr_speed_tag(u32 spd) {
    static const char spd_tags[FR_SPEED_COUNT][6] = { "1.0S", "2.5S", "5.0S", "8.0S", "SNAP" };
    return spd_tags[(spd < FR_SPEED_COUNT) ? spd : FR_SPEED_MED];
}

/* Wave 41: Native Optical Focus Ruler Strip (NATV_KIND_STRIP_BOTTOM | NATV_F_RULER_MODE) */
static void focus_clear_natv(void) {
    volatile struct natv_bus *nb = natv_discover_bus(focus_appfw_base());
    if (nb) {
        (void)natv_clear_card(nb, NATV_SRC_RACK);
        (void)natv_clear_pill(nb, NATV_SRC_RACK);
    }
}

__attribute__((noinline))
static void focus_publish_natv_ruler(volatile struct focus_data *d, u32 tgt_mark, u32 ruler_pos, u32 pulling) {
    volatile struct natv_bus *nb = natv_discover_bus(focus_appfw_base());
    if (!nb) return;
    if (ruler_pos > 100u) ruler_pos = 100u;
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_RACK;
    c.kind      = NATV_KIND_STRIP_BOTTOM;
    c.accent    = pulling ? NATV_ACCENT_TEAL : NATV_ACCENT_CYAN;
    c.flags     = NATV_F_RULER_MODE | NATV_F_DISMISS_MENU;
    c.ttl_ms    = 0u;
    c.meter_l   = 0u;
    c.meter_r   = ruler_pos;
    c.meter_aux = 100u;
    c.prog_cur  = ruler_pos;
    c.prog_max  = 100u;
    {
        u32 spd = (d->speed_idx < FR_SPEED_COUNT) ? d->speed_idx : FR_SPEED_MED;
        u32 p = 0u;
        p = fr_append_str(c.title, p, sizeof(c.title),
                          pulling ? ((tgt_mark == 2u) ? "FOCUS RACK A->B * " : "FOCUS RACK B->A * ")
                                  : "FOCUS RACK A-B * ");
        p = fr_append_str(c.title, p, sizeof(c.title), fr_speed_tag(spd));
        c.title[p] = '\0';
    }
    {
        u32 p = 0u;
        u32 dot = (ruler_pos * 10u + 50u) / 100u;
        if (dot > 10u) dot = 10u;
        p = fr_append_str(c.line1, p, sizeof(c.line1), "A ");
        p = fr_append_mark_dist(c.line1, p, sizeof(c.line1), d->dist_a_mm, d->pos_a);
        p = fr_append_str(c.line1, p, sizeof(c.line1), " ");
        for (u32 k = 0u; k < 11u && p + 1u < sizeof(c.line1); k++) {
            c.line1[p++] = (k == dot) ? '*' : '-';
        }
        p = fr_append_str(c.line1, p, sizeof(c.line1), " B ");
        p = fr_append_mark_dist(c.line1, p, sizeof(c.line1), d->dist_b_mm, d->pos_b);
        c.line1[p] = '\0';
    }
    natv_copy_str(c.hints, sizeof(c.hints),
                  pulling ? "[CK] STOP PULL  [MENU] HIDE" : "[CK] PULL A<->B  [MENU] HIDE");
    (void)natv_publish_card(nb, &c);
}

/* Format active pull HUD pill: "A:1.2M|B:3.8M|2.5S" (A->B) / "B:3.8M|A:1.2M|2.5S" (B->A)
   with live hud_prog_pct 0..100 for xpan_stills visual A 1.2M ━━━●━━ 3.8M B bar rendering! */
static void focus_set_hud_rack_progress(volatile struct focus_data *d, u32 tgt_mark, u32 pct) {
    if (pct > 100u) pct = 100u;
    u32 spd = (d->job_speed_idx < FR_SPEED_COUNT) ? d->job_speed_idx :
              ((d->speed_idx < FR_SPEED_COUNT) ? d->speed_idx : FR_SPEED_MED);
    char buf[36];
    u32 p = 0u;
    if (tgt_mark == 2u) {
        p = fr_append_str(buf, p, 36u, "A:");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_a_mm, d->pos_a);
        p = fr_append_str(buf, p, 36u, "|B:");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_b_mm, d->pos_b);
    } else {
        p = fr_append_str(buf, p, 36u, "B:");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_b_mm, d->pos_b);
        p = fr_append_str(buf, p, 36u, "|A:");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_a_mm, d->pos_a);
    }
    p = fr_append_str(buf, p, 36u, "|");
    p = fr_append_str(buf, p, 36u, fr_speed_tag(spd));
    buf[p] = '\0';
    focus_set_hud(d, 1u, FR_ACCENT_TEAL, pct, buf);
    focus_publish_natv_ruler(d, tgt_mark, (tgt_mark == 2u) ? pct : (100u - pct), 1u);
}

/* Pre-flight focus-mode check (F-08 FIX):
   - S-curve modes (Fast/Med/Slow/Ultra) REQUIRE MF (6) or DMF (4) -> reject AF-C/AF-S in 0 ms!
     (NEVER silently force Snap speed=7 in AF-C discarding user's selected S-curve duration!)
   - Snap AF mode (FR_SPEED_SNAP) permits MF (6), DMF (4), or AF-C (2) -> reject AF-S/AF-A in 0 ms! */
static int is_focus_mode_ok_for_speed(u32 fm, u32 spd_idx) {
    if (fm == 6u || fm == 4u) return 1;
    if (spd_idx == FR_SPEED_SNAP && fm == 2u) return 1;
    return 0;
}

/* Sync persistent Live View Armed HUD Pill with live cpapp mag state, MF pre-flight cue & physical meter A/B scale (UX-05) */
static void focus_refresh_hud(volatile struct focus_data *d) {
    /* F-07 FIX: Always sync punch_active from live cpapp magnification readback (never stale sticky flag!) */
    u32 live_mag = read_mag_mode_direct();
    d->punch_active = (live_mag != 0u) ? 1u : 0u;

    u32 def = __atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE);
    if (def == FR_DEF_PUNCH_IN) {
        focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, "[ARMED] EXIT MENU -> 1:1");
        return;
    }
    if (def == FR_DEF_RACK_AB) {
        focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, "[ARMED] EXIT MENU -> RACK");
        if (d->has_a && d->has_b) {
            focus_publish_natv_ruler(d, (d->target_mark == 2u) ? 1u : 2u,
                                     (d->target_mark == 2u) ? 100u : 0u, 0u);
        }
        return;
    }
    if (def == FR_DEF_SET_A) {
        focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, "[ARMED] EXIT MENU -> SET A");
        return;
    }
    if (def == FR_DEF_SET_B) {
        focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, "[ARMED] EXIT MENU -> SET B");
        return;
    }
    if (def == FR_DEF_HYPERFOCAL) {
        focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, "[ARMED] EXIT MENU -> HYPERFOCAL");
        return;
    }
    if (d->hyp.locked != 0u && d->hyp.hyperfocal_mm != 0u) {
        char hbuf[36];
        u32 hp = 0u;
        hp = fr_append_str(hbuf, hp, 36u, "HYP ");
        hp = fr_append_mark_dist(hbuf, hp, 36u, d->hyp.hyperfocal_mm, 0u);
        hp = fr_append_str(hbuf, hp, 36u, " LOCK (");
        hp = fr_append_mark_dist(hbuf, hp, 36u, d->hyp.near_mm, 0u);
        hp = fr_append_str(hbuf, hp, 36u, "-INF)");
        hbuf[hp] = '\0';
        focus_set_hud(d, 1u, FR_ACCENT_TEAL, FR_HUD_NO_PROG, hbuf);
        return;
    }
    if (live_mag != 0u) {
        focus_set_hud(d, 1u, FR_ACCENT_TEAL, FR_HUD_NO_PROG, "1:1 ON \xC2\xB7 HALF-SHUTTER EXIT");
        return;
    }
    if (__atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u) {
        char lbuf[36];
        u32 lp = 0u;
        lp = fr_append_str(lbuf, lp, 36u, "AF LIM: ");
        lp = fr_append_mark_dist(lbuf, lp, 36u, d->lim_dist_lo_mm, d->lim_lo);
        lp = fr_append_str(lbuf, lp, 36u, " - ");
        lp = fr_append_mark_dist(lbuf, lp, 36u, d->lim_dist_hi_mm, d->lim_hi);
        lbuf[lp] = '\0';
        focus_set_hud(d, 1u, FR_ACCENT_TEAL, FR_HUD_NO_PROG, lbuf);
        return;
    }

    u32 spd = (d->speed_idx < FR_SPEED_COUNT) ? d->speed_idx : FR_SPEED_MED;
    u32 fm  = read_focus_mode_direct();
    if ((d->has_a || d->has_b || d->lv_armed) && !is_focus_mode_ok_for_speed(fm, spd)) {
        focus_set_hud(d, 1u, FR_ACCENT_WARN, FR_HUD_NO_PROG, "[FOCUS RACK: SWITCH TO MF]");
        return;
    }

    char buf[36];
    u32 p = 0u;
    if (d->has_a && d->has_b) {
        p = fr_append_str(buf, p, 36u, "RACK: A ");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_a_mm, d->pos_a);
        p = fr_append_str(buf, p, 36u, " <-> B ");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_b_mm, d->pos_b);
        p = fr_append_str(buf, p, 36u, " (");
        p = fr_append_str(buf, p, 36u, fr_speed_tag(spd));
        p = fr_append_str(buf, p, 36u, ")");
        buf[p] = '\0';
        focus_set_hud(d, 1u, FR_ACCENT_CYAN, FR_HUD_NO_PROG, buf);
        focus_publish_natv_ruler(d, (d->target_mark == 2u) ? 1u : 2u,
                                 (d->target_mark == 2u) ? 100u : 0u, 0u);
        return;
    }
    if (d->has_a) {
        p = fr_append_str(buf, p, 36u, "A:");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_a_mm, d->pos_a);
        p = fr_append_str(buf, p, 36u, " | --- (SET B)");
        buf[p] = '\0';
        focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, buf);
        return;
    }
    if (d->has_b) {
        p = fr_append_str(buf, p, 36u, "--- | B:");
        p = fr_append_mark_dist(buf, p, 36u, d->dist_b_mm, d->pos_b);
        p = fr_append_str(buf, p, 36u, " (SET A)");
        buf[p] = '\0';
        focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, buf);
        return;
    }
    if (d->lv_armed) {
        p = fr_append_str(buf, p, 36u, "[RACK ");
        p = fr_append_str(buf, p, 36u, fr_speed_tag(spd));
        p = fr_append_str(buf, p, 36u, "] TAP:SET A");
        buf[p] = '\0';
        focus_set_hud(d, 1u, FR_ACCENT_CYAN, FR_HUD_NO_PROG, buf);
        return;
    }
    focus_set_hud(d, 0u, FR_ACCENT_CYAN, FR_HUD_NO_PROG, "");
    focus_clear_natv();
}

static int is_shooting_or_mag_screen(u32 sid) {
    if (sid < 32u) {
        u32 bit = 1u << sid;
        if ((bit & (FR_LCD_SID_MASK | FR_EVF_SID_MASK | FR_MAG_SID_MASK)) != 0u) return 1;
        return 0;
    }
    if (sid == 225u || sid == 226u || sid == 0x343u) return 1;
    return 0;
}

static void execute_set_point_now(volatile struct focus_data *d, u32 which_mark, int in_menu);
static void execute_toggle_punch_in_now(volatile struct focus_data *d);

static void ensure_defaults(volatile struct focus_data *d) {
    if (!__atomic_load_n(&d->speed_init, __ATOMIC_ACQUIRE)) {
        u32 expected = 0u;
        if (__atomic_compare_exchange_n(&d->speed_init, &expected, 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->speed_idx = FR_SPEED_MED; /* Default: Med 2.5s smooth cinema S-curve */
            /* Volatile RAM unlock of Initial Focus Mag (MID 0x215, 0 NVRAM!) */
            write_init_mag_ram_only(d, 1u);
        }
    }
}

static void ensure_labels(void) {
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 expected = 0u;
    if (__atomic_compare_exchange_n(&d->label, &expected, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = label_make();
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
}

static void emergency_motor_stop(u32 also_native_stop) {
    (void)hw_ipc_4069_cont(0u);
    if (also_native_stop) {
        (void)hw_ipc_4175_preset(6u, 0u, 0u);
    }
}

/* Publish live thin-lens Near/Far/Hyperfocal telemetry into lock-free peer struct @ +0x0300! */
static int focus_publish_hyp_peer(volatile struct focus_data *d, u32 locked_val, u32 err_code,
                                  u32 *out_h_mm, u32 *out_near_mm, u32 *out_far_mm) {
    u32 focal_mm = 0u, apsc = 0u;
    u16 fno_x10 = 0u;
    read_optics_direct(&focal_mm, &fno_x10, &apsc);
    u32 dist_mm = read_focus_dist_mm_direct();
    u32 h_mm = 0u, near_mm = 0u, far_mm = 0u;
    int ok = fr_calc_dof_mm(focal_mm, fno_x10, dist_mm, apsc, &h_mm, &near_mm, &far_mm);
    d->hyp.magic         = W24_HYPF_MAGIC;
    d->hyp.version       = W24_HYPF_VERSION;
    d->hyp.locked        = locked_val;
    d->hyp.hyperfocal_mm = h_mm;
    d->hyp.near_mm       = near_mm;
    d->hyp.far_mm        = far_mm;
    d->hyp.focus_dist_mm = dist_mm;
    d->hyp.focal_mm      = focal_mm;
    d->hyp.aperture_x10  = fno_x10;
    d->hyp.coc_um        = (u16)(apsc ? W24_COC_APSC_UM : W24_COC_FF_UM);
    d->hyp.last_err      = err_code;
    u32 lim_on = __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) ? 1u : 0u;
    d->hyp.lim_active    = lim_on;
    d->hyp.lim_lo_dm     = lim_on ? fr_mm_to_dm_u16(d->lim_dist_lo_mm) : 0u;
    d->hyp.lim_hi_dm     = lim_on ? fr_mm_to_dm_u16(d->lim_dist_hi_mm) : 0u;
    u32 seq = __atomic_load_n(&d->hyp.seq, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&d->hyp.seq, seq, __ATOMIC_RELEASE);
    if (out_h_mm)    *out_h_mm    = h_mm;
    if (out_near_mm) *out_near_mm = near_mm;
    if (out_far_mm)  *out_far_mm  = far_mm;
    return ok;
}

/* Format dynamic Wave 24 Hyperfocal toast: "HYPERFOCAL \xC2\xB7 3.4M LOCKED (1.7M-INF)" */
static void focus_format_hyp_toast(char out_buf[48], u32 h_mm, u32 near_mm) {
    u32 p = 0u;
    p = fr_append_str(out_buf, p, 48u, "HYPERFOCAL \xC2\xB7 ");
    p = fr_append_mark_dist(out_buf, p, 48u, h_mm, 0u);
    p = fr_append_str(out_buf, p, 48u, " LOCKED (");
    p = fr_append_mark_dist(out_buf, p, 48u, near_mm, 0u);
    p = fr_append_str(out_buf, p, 48u, "-INF)");
    out_buf[p] = '\0';
}

/* Wave 24 Closed-Loop Hyperfocal Servo Lock:
 *   1. Compute exact thin-lens H = f^2 / (N * CoC) + f (CoC = 29 um FF / 19 um APS-C)
 *   2. Save original Sony focus mode & engage volatile MF via PID 0x4023 (0 NVRAM!)
 *   3. Drive E-mount stepper in diopter space to [H .. 1.125*H] (guaranteeing far == INF)
 *   4. Publish live Near/Far/H peer telemetry @ +0x0300 & post UXMB v1 confirmation toast! */
static void run_hyperfocal_servo(volatile struct focus_data *d) {
    __atomic_store_n(&d->rack_active, 1u, __ATOMIC_RELEASE);

    u32 h_mm = 0u, near_mm = 0u, far_mm = 0u;
    if (!focus_publish_hyp_peer(d, 0u, W24_HYP_ERR_NO_OPTICS, &h_mm, &near_mm, &far_mm) || h_mm == 0u) {
        d->err = FR_ERR_NO_OPTICS;
        d->hyp.snap_abort++;
        d->abort_cnt++;
        focus_emit_toast(d, "HYPERFOCAL * NO LENS OPTICS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        __atomic_store_n(&d->rack_active, 0u, __ATOMIC_RELEASE);
        return;
    }

    u32 start_pos = 0u, lens_id = 0u, ipc_err = 0u;
    if (!hw_ipc_414d_get_pos(&start_pos, &lens_id, &ipc_err) || lens_id == 0u) {
        (void)focus_publish_hyp_peer(d, 0u, W24_HYP_ERR_UNENCODED, 0, 0, 0);
        d->err = FR_ERR_NO_LENS;
        d->hyp.snap_abort++;
        d->abort_cnt++;
        focus_emit_toast(d, "NO AF LENS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        __atomic_store_n(&d->rack_active, 0u, __ATOMIC_RELEASE);
        return;
    }

    /* Save current focus mode and lock volatile MF via PID 0x4023 BEFORE requiring
     * focus_dist_mm (in AF-C, 0x07E829D8 holds -1 until MF + wake nudges wake Event 0x1D5!).
     * If the lens truly lacks distance telemetry, fr_hyp_ctrl_step aborts cleanly and
     * restores prev_fm via PID 0x4023 (0 NVRAM!). */
    u32 prev_fm = read_focus_mode_direct();
    d->hyp.orig_focus_mode = prev_fm;
    int switched_mf = 0;
    if (prev_fm != 6u) {
        if (!hw_ipc_4023_focus_mode(6u)) {
            (void)focus_publish_hyp_peer(d, 0u, W24_HYP_ERR_MF_FAIL, 0, 0, 0);
            d->err = FR_ERR_MF_FAIL;
            d->hyp.snap_abort++;
            d->abort_cnt++;
            focus_emit_toast(d, "HYPERFOCAL * SWITCH TO MF", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            __atomic_store_n(&d->rack_active, 0u, __ATOMIC_RELEASE);
            return;
        }
        switched_mf = 1;
        sleep_ms(80u); /* Allow CP to settle AF-C/AF-S -> MF transition before driving PID 0x4020 */
    }

    u32 start_dist = read_focus_dist_mm_direct();
    struct fr_hyp_ctrl hctrl;
    fr_hyp_ctrl_init(&hctrl, h_mm, start_pos, start_dist, lens_id);
    u64 prev_ms = read_monotonic_ms();

    for (;;) {
        u32 sm = read_sysmode_direct();
        u32 cancel_reason = FR_ERR_OK;
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
            cancel_reason = FR_ERR_SHUTDOWN;
        } else if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u) {
            cancel_reason = FR_ERR_USER_CANCEL;
        } else if (sm != 2u && sm != 3u) {
            cancel_reason = FR_ERR_BAD_MODE;
        }

        u32 meas_pos = 0u, meas_lens = 0u, r_err = 0u, meas_dist = 0u;
        if (cancel_reason == FR_ERR_OK) {
            (void)hw_ipc_414d_get_pos(&meas_pos, &meas_lens, &r_err);
            meas_dist = read_focus_dist_mm_direct();
        }

        u64 now_ms = read_monotonic_ms();
        u32 dt_ms  = (now_ms > prev_ms) ? (u32)(now_ms - prev_ms) : FR_TICK_MS;
        prev_ms    = now_ms;
        if (dt_ms < 5u)   dt_ms = FR_TICK_MS;
        if (dt_ms > 200u) dt_ms = 200u;

        struct fr_cmd cmd;
        u32 st = fr_hyp_ctrl_step(&hctrl, meas_pos, meas_dist, meas_lens, r_err, cancel_reason, dt_ms, &cmd);
        d->tick_cnt++;

        switch (cmd.kind) {
            case FR_CMD_STOP:
                emergency_motor_stop(0u);
                break;
            case FR_CMD_MF_STEP:
                (void)hw_ipc_4020_step(cmd.dir, cmd.step);
                break;
            case FR_CMD_MICRO_STEP:
                (void)hw_ipc_40dd_micro(cmd.dir);
                break;
            default:
                break;
        }

        if (st == FR_STEP_DONE) {
            u32 fh = 0u, fn = 0u, ff = 0u;
            (void)focus_publish_hyp_peer(d, 1u, W24_HYP_ERR_OK, &fh, &fn, &ff);
            if (fh == 0u) fh = h_mm;
            if (fn == 0u) fn = fh >> 1u;
            d->hyp.snap_ok++;
            d->err = FR_ERR_OK;
            d->ok_cnt++;
            char tbuf[48];
            focus_format_hyp_toast(tbuf, fh, fn);
            focus_post_toast(d, tbuf, UX_PRIO_ACTION, UX_ACCENT_TEAL, 2200u);
            break;
        }
        if (st == FR_STEP_ABORT) {
            if (switched_mf && prev_fm != 6u) {
                (void)hw_ipc_4023_focus_mode(prev_fm);
            }
            u32 herr = W24_HYP_ERR_TIMEOUT;
            if (hctrl.abort_reason == FR_ERR_RING_TOUCH)          { herr = W24_HYP_ERR_RING_TOUCH; d->ring_aborts++; }
            else if (hctrl.abort_reason == FR_ERR_LENS_SWAP)      { herr = W24_HYP_ERR_LENS_SWAP;  d->swap_aborts++; }
            else if (hctrl.abort_reason == FR_ERR_UNENCODED_LENS) { herr = W24_HYP_ERR_UNENCODED; }
            else if (hctrl.abort_reason == FR_ERR_STALL)          { herr = W24_HYP_ERR_TIMEOUT;    d->stall_aborts++; }
            (void)focus_publish_hyp_peer(d, 0u, herr, 0, 0, 0);
            d->hyp.snap_abort++;
            d->err = hctrl.abort_reason;
            d->abort_cnt++;
            if (hctrl.abort_reason == FR_ERR_RING_TOUCH) {
                focus_emit_toast(d, "HYPERFOCAL * CANCELLED RING", FR_ACCENT_WARN, FR_TOAST_STD_MS);
            } else if (hctrl.abort_reason == FR_ERR_UNENCODED_LENS) {
                focus_emit_toast(d, "HYPERFOCAL * NO DIST DATA", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (hctrl.abort_reason == FR_ERR_STALL) {
                focus_emit_toast(d, "HYPERFOCAL * STALLED (CHECK MF)", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (hctrl.abort_reason == FR_ERR_TIMEOUT) {
                focus_emit_toast(d, "HYPERFOCAL * TIMEOUT", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (hctrl.abort_reason == FR_ERR_USER_CANCEL) {
                focus_emit_toast(d, "HYPERFOCAL * CANCELLED", FR_ACCENT_WARN, FR_TOAST_STD_MS);
            } else if (hctrl.abort_reason == FR_ERR_NO_LENS) {
                focus_emit_toast(d, "HYPERFOCAL * NO AF LENS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (hctrl.abort_reason == FR_ERR_LENS_SWAP) {
                focus_emit_toast(d, "HYPERFOCAL * LENS CHANGED", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (hctrl.abort_reason == FR_ERR_BAD_MODE) {
                focus_emit_toast(d, "HYPERFOCAL * STILLS/MOVIE ONLY", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (hctrl.abort_reason != FR_ERR_SHUTDOWN) {
                focus_emit_toast(d, "HYPERFOCAL * ABORTED", FR_ACCENT_WARN, FR_TOAST_STD_MS);
            }
            break;
        }
        sleep_ms(FR_TICK_MS);
    }

    __atomic_store_n(&d->rack_active, 0u, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Unified Background Worker:
 *   Phase A (optional): Deferred Menu-Exit Auto-Fire watcher (40 ms lock-free
 *     ScreenManager poll -> 120 ms settle -> fires 1:1 Punch-In, Set A/B, or
 *     falls straight into Phase B Rack A<->B the instant Live View returns!)
 *   Phase B: 50 Hz Closed-Loop S-Curve Focus Rack Servo + Live HUD % Pill
 * ========================================================================= */

static void run_focus_rack_servo(volatile struct focus_data *d) {
    __atomic_store_n(&d->rack_active, 1u, __ATOMIC_RELEASE);

    struct fr_ctrl ctrl;
    u32 src_pos  = d->job_src_pos;
    u32 dst_pos  = d->job_dst_pos;
    u32 lens_id  = d->job_lens_id;
    u32 spd_idx  = d->job_speed_idx;
    u32 tgt_mark = d->job_target_mark;

    fr_ctrl_init(&ctrl, src_pos, dst_pos, lens_id, spd_idx);
    /* F-08 FIX: NEVER silently override user's S-curve duration with native Snap speed=7 in AF-C!
       Pre-flight check already verified MF/DMF (or AF-C for explicit FR_SPEED_SNAP). */
    d->job_used_native = ctrl.use_native;

    u32 last_hud_pct = 999u;
    focus_set_hud_rack_progress(d, tgt_mark, 0u);
    last_hud_pct = 0u;

    u64 prev_ms = read_monotonic_ms();

    for (;;) {
        u32 sm = read_sysmode_direct();
        u32 cancel_reason = FR_ERR_OK;
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
            cancel_reason = FR_ERR_SHUTDOWN;
        } else if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u) {
            cancel_reason = FR_ERR_USER_CANCEL;
        } else if (sm != 2u && sm != 3u) {
            cancel_reason = FR_ERR_BAD_MODE;
        }

        u32 meas_pos = 0u, meas_lens = 0u, ipc_err = 0u;
        if (cancel_reason == FR_ERR_OK) {
            (void)hw_ipc_414d_get_pos(&meas_pos, &meas_lens, &ipc_err);
        }

        u64 now_ms = read_monotonic_ms();
        u32 dt_ms  = (now_ms > prev_ms) ? (u32)(now_ms - prev_ms) : FR_TICK_MS;
        prev_ms    = now_ms;
        if (dt_ms < 5u)   dt_ms = FR_TICK_MS;
        if (dt_ms > 200u) dt_ms = 200u;

        struct fr_cmd cmd;
        u32 st = fr_ctrl_step(&ctrl, meas_pos, meas_lens, ipc_err, cancel_reason, dt_ms, &cmd);
        d->tick_cnt++;

        if (ctrl.native_fallback && d->job_used_native == 1u) {
            d->job_used_native = 2u; /* mark fallback occurred */
            d->native_fallbacks++;
        }

        /* Update Live View HUD Pill % smoothly during rack */
        if (st == FR_STEP_RUNNING && ctrl.total_dist > 0u) {
            u32 rem = fr_abs_u32_diff(dst_pos, meas_pos);
            u32 done_d = (rem < ctrl.total_dist) ? (ctrl.total_dist - rem) : 0u;
            u32 pct = (u32)(((u64)done_d * 100ULL) / (u64)ctrl.total_dist);
            if (pct > 99u) pct = 99u;
            if (pct != last_hud_pct && (d->tick_cnt % 2u == 0u || pct >= last_hud_pct + 4u)) {
                focus_set_hud_rack_progress(d, tgt_mark, pct);
                last_hud_pct = pct;
            }
        }

        /* Execute hardware motor command cleanly */
        if (cmd.stop_cont && cmd.kind != FR_CMD_STOP) {
            (void)hw_ipc_4069_cont(0u);
        }
        switch (cmd.kind) {
            case FR_CMD_STOP:
                emergency_motor_stop(d->job_used_native != 0u);
                break;
            case FR_CMD_NATIVE_PRESET:
                (void)hw_ipc_4175_preset(0u, cmd.step, cmd.speed);
                break;
            case FR_CMD_CONTINUOUS:
                (void)hw_ipc_4069_cont((cmd.dir > 0) ? 2u : 1u);
                break;
            case FR_CMD_MF_STEP:
                (void)hw_ipc_4020_step(cmd.dir, cmd.step);
                break;
            case FR_CMD_MICRO_STEP:
                (void)hw_ipc_40dd_micro(cmd.dir);
                break;
            default:
                break;
        }

        if (st == FR_STEP_DONE) {
            d->target_mark = tgt_mark;
            d->err         = FR_ERR_OK;
            d->ok_cnt++;
            focus_emit_toast(d, (tgt_mark == 2u) ? "RACK A->B DONE" : "RACK B->A DONE",
                             FR_ACCENT_TEAL, FR_TOAST_SHORT_MS);
            break;
        }
        if (st == FR_STEP_ABORT) {
            d->err = ctrl.abort_reason;
            d->abort_cnt++;
            if (ctrl.abort_reason == FR_ERR_RING_TOUCH) {
                d->ring_aborts++;
                focus_emit_toast(d, "RACK CANCELLED * RING", FR_ACCENT_WARN, FR_TOAST_STD_MS);
            } else if (ctrl.abort_reason == FR_ERR_LENS_SWAP) {
                d->swap_aborts++;
                d->has_a = 0u;
                d->has_b = 0u;
                d->dist_a_mm = 0u;
                d->dist_b_mm = 0u;
                d->stored_lens_id = 0u;
                focus_emit_toast(d, "LENS CHANGED - CLEAR A/B", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (ctrl.abort_reason == FR_ERR_NO_LENS) {
                focus_emit_toast(d, "NO AF LENS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            } else if (ctrl.abort_reason == FR_ERR_STALL) {
                d->stall_aborts++;
                u32 fm = read_focus_mode_direct();
                if (fm != 6u && fm != 4u) {
                    d->err = FR_ERR_AF_CONFLICT;
                    focus_emit_toast(d, "SET FOCUS MODE TO MF", FR_ACCENT_WARN, 2800u);
                } else {
                    focus_emit_toast(d, "RACK STOPPED * LIMIT", FR_ACCENT_WARN, FR_TOAST_STD_MS);
                }
            } else if (ctrl.abort_reason == FR_ERR_USER_CANCEL) {
                focus_emit_toast(d, "RACK CANCELLED", FR_ACCENT_WARN, FR_TOAST_SHORT_MS);
            } else if (ctrl.abort_reason != FR_ERR_SHUTDOWN) {
                focus_emit_toast(d, "RACK ABORTED", FR_ACCENT_WARN, FR_TOAST_STD_MS);
            }
            break;
        }

        sleep_ms(FR_TICK_MS);
    }

    __atomic_store_n(&d->rack_active, 0u, __ATOMIC_RELEASE);
}

/* Wave 25: Sync AF Limiter bounds & peer struct @ +0x0300 from current A/B marks */
static void focus_sync_limiter_bounds(volatile struct focus_data *d) {
    u32 lo = (d->pos_a <= d->pos_b) ? d->pos_a : d->pos_b;
    u32 hi = (d->pos_a <= d->pos_b) ? d->pos_b : d->pos_a;
    u32 d_lo = d->dist_a_mm;
    u32 d_hi = d->dist_b_mm;
    if (d_lo != 0u && d_hi != 0u) {
        if (d_lo > d_hi) { u32 tmp = d_lo; d_lo = d_hi; d_hi = tmp; }
    } else if (d->pos_a > d->pos_b) {
        u32 tmp = d_lo; d_lo = d_hi; d_hi = tmp;
    }
    d->lim_lo         = lo;
    d->lim_hi         = hi;
    d->lim_dist_lo_mm = d_lo;
    d->lim_dist_hi_mm = d_hi;
    if (__atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u) {
        d->hyp.magic      = W24_HYPF_MAGIC;
        d->hyp.version    = W24_HYPF_VERSION;
        d->hyp.lim_active = 1u;
        d->hyp.lim_lo_dm  = fr_mm_to_dm_u16(d_lo);
        d->hyp.lim_hi_dm  = fr_mm_to_dm_u16(d_hi);
        u32 seq = __atomic_load_n(&d->hyp.seq, __ATOMIC_RELAXED) + 1u;
        __atomic_store_n(&d->hyp.seq, seq, __ATOMIC_RELEASE);
    }
}

static void focus_disarm_limiter(volatile struct focus_data *d, u32 emit_toast) {
    u32 was_on = __atomic_exchange_n(&d->lim_active, 0u, __ATOMIC_ACQ_REL);
    d->hyp.lim_active = 0u;
    d->hyp.lim_lo_dm  = 0u;
    d->hyp.lim_hi_dm  = 0u;
    u32 seq = __atomic_load_n(&d->hyp.seq, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&d->hyp.seq, seq, __ATOMIC_RELEASE);
    if (was_on) {
        focus_refresh_hud(d);
        if (emit_toast) {
            focus_post_toast(d, "AF LIMIT * OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, FR_TOAST_SHORT_MS);
        }
    }
}

static void focus_format_lim_on_toast(char out_buf[48], volatile struct focus_data *d) {
    u32 p = 0u;
    p = fr_append_str(out_buf, p, 48u, "AF LIMIT * ");
    p = fr_append_mark_dist(out_buf, p, 48u, d->lim_dist_lo_mm, d->lim_lo);
    p = fr_append_str(out_buf, p, 48u, " - ");
    p = fr_append_mark_dist(out_buf, p, 48u, d->lim_dist_hi_mm, d->lim_hi);
    p = fr_append_str(out_buf, p, 48u, " ON");
    out_buf[p] = '\0';
}

/* Wave 25: 50 Hz Closed-Loop Software AF Focus Range Limiter [lim_lo .. lim_hi]
 * Strictly pauses whenever rack_active != 0, deferred_action != NONE, job_kind != NONE,
 * Menu/Playback is open, or operator is in MF / manually overriding the focus ring! */
static void run_af_limiter_loop(volatile struct focus_data *d) {
    struct fr_lim_ctrl lctrl;
    u32 cur_lo = d->lim_lo;
    u32 cur_hi = d->lim_hi;
    u32 cur_lid = d->stored_lens_id;
    fr_lim_ctrl_init(&lctrl, cur_lo, cur_hi, cur_lid);

    while (__atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u &&
           __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        /* Yield immediately to higher-priority Rack A<->B, Hyperfocal, or Deferred Menu actions */
        if (__atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE) != FR_DEF_NONE ||
            __atomic_load_n(&d->job_kind, __ATOMIC_ACQUIRE) != FR_JOB_NONE) {
            return;
        }
        if (!d->has_a || !d->has_b) {
            focus_disarm_limiter(d, 0u);
            return;
        }
        /* Re-sync bounds cleanly if user moved Point A or B while armed */
        if (d->lim_lo != cur_lo || d->lim_hi != cur_hi || d->stored_lens_id != cur_lid) {
            cur_lo  = d->lim_lo;
            cur_hi  = d->lim_hi;
            cur_lid = d->stored_lens_id;
            fr_lim_ctrl_init(&lctrl, cur_lo, cur_hi, cur_lid);
        }

        u32 sm = read_sysmode_direct();
        if ((sm == 2u || sm == 3u) &&
            __atomic_load_n(&d->rack_active, __ATOMIC_ACQUIRE) == 0u &&
            is_shooting_or_mag_screen(read_active_screen_id())) {
            u32 pos = 0u, lid = 0u, r_err = 0u;
            (void)hw_ipc_414d_get_pos(&pos, &lid, &r_err);
            u32 clamp_tgt = 0u;
            u32 act = fr_lim_ctrl_step(&lctrl, pos, lid, r_err, read_focus_mode_direct(), &clamp_tgt);
            d->lim_poll_ticks++;
            d->tick_cnt++;

            if (act == FR_LIM_ACT_CLAMP) {
                (void)hw_ipc_4175_preset(0u, clamp_tgt, 7u);
                d->lim_clamps++;
                d->lim_last_clamp_pos = clamp_tgt;
            } else if (act == FR_LIM_ACT_RING_PAUSE) {
                d->lim_ring_skips++;
            } else if (act == FR_LIM_ACT_LENS_SWAP) {
                d->has_a = 0u; d->has_b = 0u;
                d->dist_a_mm = 0u; d->dist_b_mm = 0u;
                d->stored_lens_id = 0u;
                d->swap_aborts++;
                d->err = FR_ERR_LENS_SWAP;
                focus_disarm_limiter(d, 0u);
                focus_emit_toast(d, "LENS CHANGED - AF LIM OFF", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
                return;
            }
        }
        sleep_ms(FR_TICK_MS);
    }
}

void *focus_worker_main(void *arg) {
    (void)arg;
    volatile struct focus_data *d = DATA();
    __atomic_store_n(&d->worker_state, WORKER_RUNNING, __ATOMIC_SEQ_CST);

worker_loop:
    /* Phase A: If a Menu action was deferred, wait cleanly until Live View returns! */
    if (__atomic_load_n(&d->deferred_action, __ATOMIC_SEQ_CST) != FR_DEF_NONE) {
        u32 waited_ms = 0u;
        int lv_ready = 0;
        while (waited_ms < FR_DEFER_TIMEOUT_MS) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE) == FR_DEF_NONE) {
                d->defer_cancels++;
                goto worker_post_task;
            }
            u32 sm = read_sysmode_direct();
            if (sm != 2u && sm != 3u) {
                __atomic_store_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_RELEASE);
                d->defer_cancels++;
                goto worker_post_task;
            }
            if (is_shooting_or_mag_screen(read_active_screen_id())) {
                lv_ready = 1;
                break;
            }
            sleep_ms(FR_DEFER_POLL_MS);
            waited_ms += FR_DEFER_POLL_MS;
        }

        if (!lv_ready) {
            __atomic_store_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_RELEASE);
            d->defer_cancels++;
            goto worker_post_task;
        }

        /* Settle delay so Sony Menu-exit animation & CP state complete before firing IPC */
        for (u32 s = 0u; s < FR_DEFER_SETTLE_MS; s += FR_DEFER_POLL_MS) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE) == FR_DEF_NONE) {
                d->defer_cancels++;
                goto worker_post_task;
            }
            sleep_ms(FR_DEFER_POLL_MS);
        }

        u32 act = __atomic_exchange_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_ACQ_REL);
        if (act == FR_DEF_NONE || !is_shooting_or_mag_screen(read_active_screen_id())) {
            d->defer_cancels++;
            goto worker_post_task;
        }

        d->defer_fires++;
        if (act == FR_DEF_PUNCH_IN) {
            execute_toggle_punch_in_now(d);
            goto worker_post_task;
        }
        if (act == FR_DEF_SET_A) {
            execute_set_point_now(d, 1u, 0);
            goto worker_post_task;
        }
        if (act == FR_DEF_SET_B) {
            execute_set_point_now(d, 2u, 0);
            goto worker_post_task;
        }
        if (act == FR_DEF_HYPERFOCAL) {
            run_hyperfocal_servo(d);
            goto worker_post_task;
        }
        if (act == FR_DEF_RACK_AB) {
            /* Refresh live position & target right as Live View settles, then fall straight into Phase B! */
            u32 cur_pos = 0u, lens_id = 0u, ipc_err = 0u;
            u32 spd_idx = (d->speed_idx < FR_SPEED_COUNT) ? d->speed_idx : FR_SPEED_MED;
            if (!d->has_a || !d->has_b) {
                d->err = FR_ERR_NO_MARKS;
                focus_emit_toast(d, "SET POINT A & B FIRST", FR_ACCENT_WARN, FR_TOAST_STD_MS);
                goto worker_post_task;
            }
            if (!is_focus_mode_ok_for_speed(read_focus_mode_direct(), spd_idx)) {
                d->err = FR_ERR_AF_CONFLICT;
                d->abort_cnt++;
                focus_emit_toast(d, (spd_idx == FR_SPEED_SNAP) ? "SWITCH TO MF OR AF-C" : "SWITCH FOCUS TO MF",
                                 FR_ACCENT_WARN, FR_TOAST_WARN_MS);
                goto worker_post_task;
            }
            if (fr_abs_u32_diff(d->pos_a, d->pos_b) < FR_MIN_MARK_DIST) {
                d->err = FR_ERR_SAME_MARK;
                d->abort_cnt++;
                focus_emit_toast(d, "A & B TOO CLOSE * MOVE RING", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
                goto worker_post_task;
            }
            if (!hw_ipc_414d_get_pos(&cur_pos, &lens_id, &ipc_err) || lens_id == 0u) {
                d->err = FR_ERR_NO_LENS;
                d->abort_cnt++;
                focus_emit_toast(d, "NO AF LENS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
                goto worker_post_task;
            }
            if (d->stored_lens_id != 0u && lens_id != d->stored_lens_id) {
                d->has_a = 0u; d->has_b = 0u; d->dist_a_mm = 0u; d->dist_b_mm = 0u; d->stored_lens_id = 0u;
                focus_disarm_limiter(d, 0u);
                d->swap_aborts++; d->abort_cnt++;
                d->err = FR_ERR_LENS_SWAP;
                focus_emit_toast(d, "LENS CHANGED - CLEAR A/B", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
                goto worker_post_task;
            }
            u32 tgt_mark = fr_choose_rack_target(cur_pos, d->pos_a, d->pos_b, d->target_mark);
            d->job_src_pos     = cur_pos;
            d->job_dst_pos     = (tgt_mark == 2u) ? d->pos_b : d->pos_a;
            d->job_lens_id     = lens_id;
            d->job_speed_idx   = spd_idx;
            d->job_target_mark = tgt_mark;
            focus_emit_toast(d, (tgt_mark == 2u) ? "RACK A->B STARTED" : "RACK B->A STARTED",
                             FR_ACCENT_CYAN, FR_TOAST_SHORT_MS);
            run_focus_rack_servo(d);
            goto worker_post_task;
        }
        goto worker_post_task;
    }

    /* Phase B (direct live-view start): run 50 Hz rack or hyperfocal servo immediately */
    {
        u32 jk = __atomic_exchange_n(&d->job_kind, FR_JOB_NONE, __ATOMIC_ACQ_REL);
        if (jk == FR_JOB_HYPERFOCAL) {
            run_hyperfocal_servo(d);
            goto worker_post_task;
        }
        if (jk == FR_JOB_RACK) {
            run_focus_rack_servo(d);
            goto worker_post_task;
        }
    }

    /* Phase C (Wave 25): Passive 50 Hz Software AF Focus Range Limiter [A..B] */
    if (__atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u &&
        __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        run_af_limiter_loop(d);
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
            (__atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE) != FR_DEF_NONE ||
             __atomic_load_n(&d->job_kind, __ATOMIC_ACQUIRE) != FR_JOB_NONE ||
             __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u)) {
            goto worker_loop;
        }
    }

worker_post_task:
    __atomic_store_n(&d->cancel_req,   0u,             __ATOMIC_RELEASE);
    __atomic_store_n(&d->rack_active,  0u,             __ATOMIC_RELEASE);
    focus_refresh_hud(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
        (__atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE) != FR_DEF_NONE ||
         __atomic_load_n(&d->job_kind, __ATOMIC_ACQUIRE) != FR_JOB_NONE ||
         __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u)) {
        goto worker_loop;
    }

    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        focus_clear_natv();
    }
    d->exits++;
    /* F-06 FIX (Dekker SEQ_CST barrier): publish WORKER_STOPPED, then re-check pending work!
       If arm_deferred_action / limiter / rack raced right before WORKER_STOPPED and saw CAS failure,
       we re-claim worker_state here and handle it immediately — ZERO orphaned actions! */
    __atomic_store_n(&d->worker_state, WORKER_STOPPED, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
        (__atomic_load_n(&d->deferred_action, __ATOMIC_SEQ_CST) != FR_DEF_NONE ||
         __atomic_load_n(&d->job_kind, __ATOMIC_SEQ_CST) != FR_JOB_NONE ||
         __atomic_load_n(&d->lim_active, __ATOMIC_SEQ_CST) != 0u)) {
        u32 exp = WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &exp, WORKER_RUNNING, 0,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
            goto worker_loop;
        }
    }
    return (void *)0;
}

/* Arm a deferred Menu-exit auto-fire trigger, reusing an already-waiting watcher if active.
   F-05 FIX: Sets HUD pill cleanly WITHOUT queueing a stale "EXIT MENU" toast that flashes for 120ms and gets clobbered!
   F-06 FIX: SEQ_CST store to deferred_action BEFORE SEQ_CST CAS on worker_state guarantees zero orphan races! */
static void arm_deferred_action(volatile struct focus_data *d, u32 def_act,
                                const char *toast_msg, u32 accent) {
    (void)toast_msg;
    (void)accent;
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        d->err = FR_ERR_SHUTDOWN;
        return;
    }
    __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->deferred_action, def_act, __ATOMIC_SEQ_CST);
    focus_refresh_hud(d);

    u32 expected = WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &expected, WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (!spawn_worker_thread()) {
            __atomic_store_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_RELEASE);
            __atomic_store_n(&d->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
            d->err = FR_ERR_SPAWN_FAIL;
            d->abort_cnt++;
            focus_refresh_hud(d);
            focus_emit_toast(d, "RACK WORKER FAILED", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            return;
        }
        d->spawns++;
    }
}

/* =========================================================================
 * Core User Actions (Invoked from BOTH Menu Commit & 1-Press Custom Key!)
 * ========================================================================= */

static void action_stop_rack(u32 reason, u32 emit_toast_if_idle) {
    volatile struct focus_data *d = DATA();
    u32 prev_def = __atomic_exchange_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_ACQ_REL);
    u32 rack_on  = __atomic_load_n(&d->rack_active, __ATOMIC_ACQUIRE);
    u32 lim_on   = __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE);
    if (!rack_on && prev_def == FR_DEF_NONE && lim_on) {
        focus_disarm_limiter(d, emit_toast_if_idle);
        d->err = reason;
        return;
    }
    u32 was_active = rack_on ||
                     (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != WORKER_STOPPED) ||
                     (prev_def != FR_DEF_NONE);
    __atomic_store_n(&d->job_kind, FR_JOB_NONE, __ATOMIC_RELEASE);
    __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
    emergency_motor_stop(1u);
    d->err = reason;
    focus_refresh_hud(d);
    if (was_active || emit_toast_if_idle) {
        focus_emit_toast(d, (prev_def != FR_DEF_NONE) ? "ARMED ACTION CANCELLED" : "RACK CANCELLED",
                         FR_ACCENT_WARN, FR_TOAST_SHORT_MS);
    }
}

static void execute_set_point_now(volatile struct focus_data *d, u32 which_mark, int in_menu) {
    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) {
        d->err = FR_ERR_BAD_MODE;
        focus_emit_toast(d, "USE IN STILLS OR MOVIE", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }

    u32 pos = 0u, lens_id = 0u, ipc_err = 0u;
    if (!hw_ipc_414d_get_pos(&pos, &lens_id, &ipc_err) || lens_id == 0u) {
        /* If Menu blocked 414d transiently (ipc_err != 0, not IPC_GUARD), defer until Menu exit! */
        if (in_menu && ipc_err != FR_ERR_IPC_GUARD && ipc_err != FR_ERR_NO_LENS) {
            arm_deferred_action(d, (which_mark == 1u) ? FR_DEF_SET_A : FR_DEF_SET_B,
                                (which_mark == 1u) ? "EXIT MENU -> SET POINT A" : "EXIT MENU -> SET POINT B",
                                FR_ACCENT_GOLD);
            return;
        }
        d->err = (ipc_err == FR_ERR_IPC_GUARD) ? FR_ERR_IPC_GUARD : FR_ERR_NO_LENS;
        d->abort_cnt++;
        focus_emit_toast(d, "NO AF LENS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    /* Lens changed since previous mark? Clear stale marks cleanly! */
    if ((d->has_a || d->has_b) && d->stored_lens_id != 0u && d->stored_lens_id != lens_id) {
        d->has_a = 0u;
        d->has_b = 0u;
        d->dist_a_mm = 0u;
        d->dist_b_mm = 0u;
        focus_disarm_limiter(d, 0u);
        d->swap_aborts++;
    }
    /* F-18 FIX: Reject silent zero-distance A==B marks (< FR_MIN_MARK_DIST) with clear ring-move prompt! */
    if (which_mark == 1u && d->has_b && fr_abs_u32_diff(pos, d->pos_b) < FR_MIN_MARK_DIST) {
        d->err = FR_ERR_SAME_MARK;
        focus_refresh_hud(d);
        focus_emit_toast(d, "MOVE FOCUS RING FOR A", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }
    if (which_mark == 2u && d->has_a && fr_abs_u32_diff(pos, d->pos_a) < FR_MIN_MARK_DIST) {
        d->err = FR_ERR_SAME_MARK;
        focus_refresh_hud(d);
        focus_emit_toast(d, "MOVE FOCUS RING FOR B", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }

    d->stored_lens_id = lens_id;
    d->err = FR_ERR_OK;
    d->ok_cnt++;

    u32 dist_mm = read_focus_dist_mm_direct();
    char tbuf[48];
    u32 tp = 0u;
    if (which_mark == 1u) {
        d->pos_a = pos;
        d->dist_a_mm = dist_mm;
        d->has_a = 1u;
        d->target_mark = 1u;
        if (d->has_b && __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u) focus_sync_limiter_bounds(d);
        focus_refresh_hud(d);
        tp = fr_append_str(tbuf, tp, sizeof(tbuf), "RACK * A LOCKED (");
        tp = fr_append_mark_dist(tbuf, tp, sizeof(tbuf), dist_mm, pos);
        tp = fr_append_str(tbuf, tp, sizeof(tbuf), d->has_b ? ") - READY" : ") - SET B");
        tbuf[tp] = '\0';
        focus_emit_toast(d, tbuf, d->has_b ? UX_ACCENT_CYAN : UX_ACCENT_GOLD, FR_TOAST_STD_MS);
    } else {
        d->pos_b = pos;
        d->dist_b_mm = dist_mm;
        d->has_b = 1u;
        d->target_mark = 2u;
        if (d->has_a && __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u) focus_sync_limiter_bounds(d);
        focus_refresh_hud(d);
        tp = fr_append_str(tbuf, tp, sizeof(tbuf), "RACK * B LOCKED (");
        tp = fr_append_mark_dist(tbuf, tp, sizeof(tbuf), dist_mm, pos);
        tp = fr_append_str(tbuf, tp, sizeof(tbuf), d->has_a ? ") - READY" : ") - SET A");
        tbuf[tp] = '\0';
        focus_emit_toast(d, tbuf, d->has_a ? UX_ACCENT_CYAN : UX_ACCENT_GOLD, FR_TOAST_STD_MS);
    }
}

static void action_set_point(u32 which_mark, int from_menu) {
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);
    int in_menu = from_menu && !is_shooting_or_mag_screen(read_active_screen_id());
    execute_set_point_now(d, which_mark, in_menu);
}

static void action_clear_ab(void) {
    volatile struct focus_data *d = DATA();
    if (__atomic_load_n(&d->rack_active, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE) != FR_DEF_NONE) {
        action_stop_rack(FR_ERR_USER_CANCEL, 0u);
    }
    focus_disarm_limiter(d, 0u);
    d->has_a = 0u;
    d->has_b = 0u;
    d->pos_a = 0u;
    d->pos_b = 0u;
    d->dist_a_mm = 0u;
    d->dist_b_mm = 0u;
    d->stored_lens_id = 0u;
    d->target_mark    = 0u;
    d->lv_armed       = 0u;
    d->err = FR_ERR_OK;
    d->ok_cnt++;
    focus_refresh_hud(d);
    focus_emit_toast(d, "RACK * A & B CLEARED", UX_ACCENT_SLATE, FR_TOAST_SHORT_MS);
}

static void action_set_speed(u32 spd) {
    static const char spd_toasts[FR_SPEED_COUNT][24] = {
        "RACK SPEED * FAST 1.0S",
        "RACK SPEED * MED 2.5S",
        "RACK SPEED * SLOW 5.0S",
        "RACK SPEED * ULTRA 8.0S",
        "RACK SPEED * SNAP AF",
    };
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);
    if (spd >= FR_SPEED_COUNT) spd = FR_SPEED_MED;
    d->speed_idx = spd;
    d->lv_armed  = 1u; /* F-05 FIX: Arm Apple/ARRI LiveView HUD immediately on speed pick! */
    d->err = FR_ERR_OK;
    d->ok_cnt++;
    focus_refresh_hud(d);
    focus_emit_toast(d, spd_toasts[spd], FR_ACCENT_CYAN, FR_TOAST_SHORT_MS);
}

static void execute_toggle_punch_in_now(volatile struct focus_data *d) {
    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) {
        d->err = FR_ERR_BAD_MODE;
        focus_emit_toast(d, "USE IN STILLS OR MOVIE", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }

    /* Spec Section 2B Ironclad Safety Gate: Movie REC PID 0x3019 MUST remain gated OFF! */
    u32 rec = read_rec_status_direct();
    if (sm == 3u && rec != 0u) {
        d->rec_mag_blocked++;
        d->err = FR_ERR_REC_MAG_GATED;
        focus_emit_toast(d, "REC MAG GATED OFF", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    /* Ensure volatile RAM MID 0x215 (Initial Focus Mag) = 1 (direct 1:1 crop, 0 NVRAM!) */
    write_init_mag_ram_only(d, 1u);

    /* F-07 FIX: Derive punch state strictly from live cpapp magnification readback (never stale d->punch_active!) */
    u32 cur_mag = read_mag_mode_direct();
    if (cur_mag != 0u) {
        /* Exit Focus Magnifier cleanly: mode=0 (OFF), sub_arg=2 -> pkt[0x0e]=0 */
        if (!hw_ipc_3019_mag(0u, 2u)) {
            d->err = FR_ERR_IPC_GUARD;
            return;
        }
        d->punch_active = 0u;
        d->err = FR_ERR_OK;
        d->ok_cnt++;
        focus_refresh_hud(d);
        focus_emit_toast(d, "1:1 PUNCH-IN OFF", FR_ACCENT_CYAN, FR_TOAST_SHORT_MS);
    } else {
        /* Punch straight to ON_MAG1 (4.0x FF / 2.7x S35): mode=2, sub_arg=0 */
        if (!hw_ipc_3019_mag(2u, 0u)) {
            d->err = FR_ERR_IPC_GUARD;
            return;
        }
        d->punch_active = 1u;
        d->err = FR_ERR_OK;
        d->ok_cnt++;
        focus_refresh_hud(d);
        u32 apsc = read_apsc_direct();
        focus_emit_toast(d, (apsc != 0u) ? "1:1 ON 2.7X \xC2\xB7 HALF-SHUTTER EXIT"
                                         : "1:1 ON 4.0X \xC2\xB7 HALF-SHUTTER EXIT",
                         FR_ACCENT_TEAL, FR_TOAST_STD_MS);
    }
}

static void action_toggle_punch_in(int from_menu) {
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);

    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) {
        d->err = FR_ERR_BAD_MODE;
        focus_emit_toast(d, "USE IN STILLS OR MOVIE", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }
    u32 rec = read_rec_status_direct();
    if (sm == 3u && rec != 0u) {
        d->rec_mag_blocked++;
        d->err = FR_ERR_REC_MAG_GATED;
        focus_emit_toast(d, "REC MAG GATED OFF", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    /* When clicked inside Menu, Sony suppresses/wipes PID 0x3019 on Menu exit!
       Arm clean Deferred Menu-Exit Auto-Fire so 1:1 Punch-In fires automatically upon Live View return! */
    if (from_menu && !is_shooting_or_mag_screen(read_active_screen_id())) {
        arm_deferred_action(d, FR_DEF_PUNCH_IN, "EXIT MENU -> 1:1 PUNCH-IN", FR_ACCENT_GOLD);
        return;
    }

    execute_toggle_punch_in_now(d);
}

static void action_start_or_toggle_rack(int from_menu) {
    static const char ab_toasts[FR_SPEED_COUNT][20] = {
        "RACK A->B * 1.0S",
        "RACK A->B * 2.5S",
        "RACK A->B * 5.0S",
        "RACK A->B * 8.0S",
        "RACK A->B * SNAP",
    };
    static const char ba_toasts[FR_SPEED_COUNT][20] = {
        "RACK B->A * 1.0S",
        "RACK B->A * 2.5S",
        "RACK B->A * 5.0S",
        "RACK B->A * 8.0S",
        "RACK B->A * SNAP",
    };

    volatile struct focus_data *d = DATA();
    ensure_defaults(d);

    /* If already actively racking, pressing Rack A<->B toggles instant stop! */
    if (__atomic_load_n(&d->rack_active, __ATOMIC_ACQUIRE)) {
        action_stop_rack(FR_ERR_USER_CANCEL, 1u);
        return;
    }

    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        d->err = FR_ERR_SHUTDOWN;
        return;
    }

    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) {
        d->err = FR_ERR_BAD_MODE;
        focus_emit_toast(d, "USE IN STILLS OR MOVIE", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }

    if (!d->has_a || !d->has_b) {
        d->err = FR_ERR_NO_MARKS;
        focus_emit_toast(d, !d->has_a ? "SET POINT A FIRST" : "SET POINT B FIRST",
                         FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }

    u32 spd_idx_pre = (d->speed_idx < FR_SPEED_COUNT) ? d->speed_idx : FR_SPEED_MED;
    /* F-08 FIX: Immediate 0 ms pre-flight MF check (zero 1.0s stall on AF-S / no silent speed discard in AF-C!) */
    if (!is_focus_mode_ok_for_speed(read_focus_mode_direct(), spd_idx_pre)) {
        d->err = FR_ERR_AF_CONFLICT;
        d->abort_cnt++;
        focus_refresh_hud(d);
        focus_emit_toast(d, (spd_idx_pre == FR_SPEED_SNAP) ? "SWITCH TO MF OR AF-C" : "SWITCH FOCUS TO MF",
                         FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    /* F-18 FIX: Reject silent zero-distance rack when |pos_a - pos_b| < FR_MIN_MARK_DIST */
    if (fr_abs_u32_diff(d->pos_a, d->pos_b) < FR_MIN_MARK_DIST) {
        d->err = FR_ERR_SAME_MARK;
        d->abort_cnt++;
        focus_refresh_hud(d);
        focus_emit_toast(d, "A & B TOO CLOSE * MOVE RING", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    /* If clicked inside Menu, arm clean Deferred Menu-Exit Auto-Fire so the rack runs in Live View! */
    if (from_menu && !is_shooting_or_mag_screen(read_active_screen_id())) {
        u32 tgt_hint = (d->target_mark == 2u) ? 1u : 2u;
        arm_deferred_action(d, FR_DEF_RACK_AB,
                            (tgt_hint == 2u) ? "EXIT MENU -> RACK A->B" : "EXIT MENU -> RACK B->A",
                            FR_ACCENT_CYAN);
        return;
    }

    /* Cancel any pending deferred watcher before direct LiveView rack start */
    u32 wst = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (wst != WORKER_STOPPED && __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) == 0u) {
        action_stop_rack(FR_ERR_USER_CANCEL, 1u);
        return;
    }

    u32 cur_pos = 0u, lens_id = 0u, ipc_err = 0u;
    if (!hw_ipc_414d_get_pos(&cur_pos, &lens_id, &ipc_err) || lens_id == 0u) {
        d->err = (ipc_err == FR_ERR_IPC_GUARD) ? FR_ERR_IPC_GUARD : FR_ERR_NO_LENS;
        d->abort_cnt++;
        focus_emit_toast(d, "NO AF LENS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    /* Lens-swap guard BEFORE starting motor */
    if (d->stored_lens_id != 0u && lens_id != d->stored_lens_id) {
        d->has_a = 0u;
        d->has_b = 0u;
        d->dist_a_mm = 0u;
        d->dist_b_mm = 0u;
        d->stored_lens_id = 0u;
        focus_disarm_limiter(d, 0u);
        d->swap_aborts++;
        d->abort_cnt++;
        d->err = FR_ERR_LENS_SWAP;
        focus_refresh_hud(d);
        focus_emit_toast(d, "LENS CHANGED - CLEAR A/B", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    u32 tgt_mark = fr_choose_rack_target(cur_pos, d->pos_a, d->pos_b, d->target_mark);
    u32 dst_pos  = (tgt_mark == 2u) ? d->pos_b : d->pos_a;
    u32 spd_idx  = (d->speed_idx < FR_SPEED_COUNT) ? d->speed_idx : FR_SPEED_MED;

    __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_RELEASE);
    d->job_src_pos     = cur_pos;
    d->job_dst_pos     = dst_pos;
    d->job_lens_id     = lens_id;
    d->job_speed_idx   = spd_idx;
    d->job_target_mark = tgt_mark;
    __atomic_store_n(&d->job_kind, FR_JOB_RACK, __ATOMIC_SEQ_CST);

    focus_emit_toast(d, (tgt_mark == 2u) ? ab_toasts[spd_idx] : ba_toasts[spd_idx],
                     FR_ACCENT_CYAN, FR_TOAST_STD_MS);

    /* Atomically claim worker slot (ARMv8.0 ldaxr/stlxr, 0 LSE!) or reuse live limiter worker */
    u32 expected = WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &expected, WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (!spawn_worker_thread()) {
            __atomic_store_n(&d->job_kind, FR_JOB_NONE, __ATOMIC_RELEASE);
            __atomic_store_n(&d->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
            d->err = FR_ERR_SPAWN_FAIL;
            d->abort_cnt++;
            focus_refresh_hud(d);
            focus_emit_toast(d, "RACK WORKER FAILED", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            return;
        }
        d->spawns++;
    }
}

static void action_snap_hyperfocal(int from_menu) {
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        d->err = FR_ERR_SHUTDOWN;
        return;
    }
    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) {
        d->err = FR_ERR_BAD_MODE;
        focus_emit_toast(d, "USE IN STILLS OR MOVIE", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }
    /* Refresh live DoF peer immediately so Zone D3 has current H/Near/Far even before seek completes */
    u32 h_mm = 0u, near_mm = 0u, far_mm = 0u;
    if (!focus_publish_hyp_peer(d, d->hyp.locked, W24_HYP_ERR_OK, &h_mm, &near_mm, &far_mm) || h_mm == 0u) {
        d->err = FR_ERR_NO_OPTICS;
        d->hyp.snap_abort++;
        d->abort_cnt++;
        focus_emit_toast(d, "HYPERFOCAL * NO LENS OPTICS", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }
    if (from_menu && !is_shooting_or_mag_screen(read_active_screen_id())) {
        arm_deferred_action(d, FR_DEF_HYPERFOCAL, "EXIT MENU -> HYPERFOCAL", FR_ACCENT_GOLD);
        return;
    }
    if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != WORKER_STOPPED &&
        __atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) == 0u) {
        action_stop_rack(FR_ERR_USER_CANCEL, 1u);
        return;
    }
    __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_RELEASE);
    __atomic_store_n(&d->job_kind, FR_JOB_HYPERFOCAL, __ATOMIC_SEQ_CST);
    u32 expected = WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &expected, WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (!spawn_worker_thread()) {
            __atomic_store_n(&d->job_kind, FR_JOB_NONE, __ATOMIC_RELEASE);
            __atomic_store_n(&d->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
            d->err = FR_ERR_SPAWN_FAIL;
            d->abort_cnt++;
            focus_emit_toast(d, "RACK WORKER FAILED", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            return;
        }
        d->spawns++;
    }
}

static void action_unlock_hyperfocal(void) {
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);
    u32 was_locked = d->hyp.locked;
    u32 restore_fm = d->hyp.orig_focus_mode;
    if (was_locked && restore_fm != 6u && restore_fm <= 6u && restore_fm != 3u && restore_fm != 5u) {
        (void)hw_ipc_4023_focus_mode(restore_fm);
    }
    (void)focus_publish_hyp_peer(d, 0u, W24_HYP_ERR_OK, 0, 0, 0);
    d->err = FR_ERR_OK;
    d->ok_cnt++;
    focus_refresh_hud(d);
    focus_post_toast(d, "HYPERFOCAL \xC2\xB7 UNLOCKED", UX_PRIO_ACTION, UX_ACCENT_SLATE, FR_TOAST_SHORT_MS);
}

/* Row 0 (alias 2509): Neutral default "Off" — cleanly cancels any active rack pull,
   pending deferred action, 1:1 Punch-In, AF Limiter, Hyperfocal lock, and armed LV HUD! */
static void action_off_standby(void) {
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);

    /* 1. Cancel any pending deferred action & active rack/hyperfocal motor job */
    u32 prev_def = __atomic_exchange_n(&d->deferred_action, FR_DEF_NONE, __ATOMIC_ACQ_REL);
    u32 rack_on  = __atomic_load_n(&d->rack_active, __ATOMIC_ACQUIRE);
    u32 job_on   = __atomic_exchange_n(&d->job_kind, FR_JOB_NONE, __ATOMIC_ACQ_REL);
    if (rack_on || job_on != FR_JOB_NONE || prev_def != FR_DEF_NONE) {
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        if (rack_on || job_on != FR_JOB_NONE) {
            emergency_motor_stop(1u);
        }
    }

    /* 2. Disarm AF Limiter silently (clears lim_active + w24_hyp_peer.lim_active) */
    if (__atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u) {
        focus_disarm_limiter(d, 0u);
    }

    /* 3. Unlock Hyperfocal silently if locked (restore original focus mode via volatile PID 0x4023) */
    if (d->hyp.locked != 0u) {
        u32 restore_fm = d->hyp.orig_focus_mode;
        if (restore_fm != 6u && restore_fm <= 6u && restore_fm != 3u && restore_fm != 5u) {
            (void)hw_ipc_4023_focus_mode(restore_fm);
        }
        (void)focus_publish_hyp_peer(d, 0u, W24_HYP_ERR_OK, 0, 0, 0);
    }

    /* 4. Exit 1:1 Punch-In cleanly if active (strictly honoring Spec Sec 2B Movie REC gate!) */
    if (read_mag_mode_direct() != 0u) {
        u32 sm  = read_sysmode_direct();
        u32 rec = read_rec_status_direct();
        if (!(sm == 3u && rec != 0u)) {
            (void)hw_ipc_3019_mag(0u, 2u);
        }
    }
    d->punch_active = 0u;

    /* 5. Disarm LiveView armed HUD state and post calm standby toast */
    d->lv_armed = 0u;
    d->err      = FR_ERR_OK;
    d->ok_cnt++;
    focus_refresh_hud(d);
    focus_clear_natv();
    focus_post_toast(d, "FOCUS RACK \xC2\xB7 OFF",
                     UX_PRIO_ACTION, UX_ACCENT_SLATE, FR_TOAST_SHORT_MS);
}

/* Wave 25: Row 14 (alias 2523) — Universal Software AF Focus Range Limiter [pos_A .. pos_B] */
static void action_toggle_af_limiter(void) {
    volatile struct focus_data *d = DATA();
    ensure_defaults(d);

    if (__atomic_load_n(&d->lim_active, __ATOMIC_ACQUIRE) != 0u) {
        focus_disarm_limiter(d, 1u);
        d->err = FR_ERR_OK;
        d->ok_cnt++;
        return;
    }
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        d->err = FR_ERR_SHUTDOWN;
        return;
    }
    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) {
        d->err = FR_ERR_BAD_MODE;
        focus_emit_toast(d, "USE IN STILLS OR MOVIE", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }
    if (!d->has_a || !d->has_b) {
        d->err = FR_ERR_NO_MARKS;
        focus_emit_toast(d, "SET POINT A & B FIRST", FR_ACCENT_WARN, FR_TOAST_STD_MS);
        return;
    }
    if (fr_abs_u32_diff(d->pos_a, d->pos_b) < FR_MIN_MARK_DIST) {
        d->err = FR_ERR_SAME_MARK;
        focus_emit_toast(d, "A & B TOO CLOSE * MOVE RING", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
        return;
    }

    __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->lim_active, 1u, __ATOMIC_SEQ_CST);
    focus_sync_limiter_bounds(d);
    focus_refresh_hud(d);
    d->err = FR_ERR_OK;
    d->ok_cnt++;

    char tbuf[48];
    focus_format_lim_on_toast(tbuf, d);
    focus_post_toast(d, tbuf, UX_PRIO_ACTION, UX_ACCENT_TEAL, FR_TOAST_STD_MS);

    u32 expected = WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &expected, WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (!spawn_worker_thread()) {
            focus_disarm_limiter(d, 0u);
            __atomic_store_n(&d->worker_state, WORKER_STOPPED, __ATOMIC_RELEASE);
            d->err = FR_ERR_SPAWN_FAIL;
            d->abort_cnt++;
            focus_emit_toast(d, "RACK WORKER FAILED", FR_ACCENT_WARN, FR_TOAST_WARN_MS);
            return;
        }
        d->spawns++;
    }
}

/* =========================================================================
 * Custom Key Shooting-Screen Interceptor (called from RX cave 0x01656750)
 * ========================================================================= */

void focus_hook_ck_event(void *ev_ptr) {
    if (!ev_ptr) return;
    volatile struct focus_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;

    volatile u32 *ev_words = (volatile u32 *)ev_ptr;
    u32 ev = ev_words[2]; /* *(u32*)(ev_ptr + 8) */
    if (ev != FOCUS_EV_ON && ev != FOCUS_EV_OFF) return;

    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) return;

    /* Only intercept directly on LiveView / Focus-Mag shooting screens (let menus work normally!) */
    u32 sid = read_active_screen_id();
    if (!is_shooting_or_mag_screen(sid)) return;

    ensure_labels();

    /* Neutralize Sony's event code so NO blocking menu popup opens over LiveView! */
    ev_words[2] = EV_NOOP_SENTINEL;
    d->ck_intercepted++;

    u64 now_ms = read_monotonic_ms();
    struct fr_ck_state ck_local = d->ck;
    u32 act = FR_CK_ACT_NONE;

    if (ev == FOCUS_EV_ON) {
        d->ck_press_cnt++;
        if (read_mag_mode_direct() != 0u) {
            /* Instant 1-tap exit from 1:1 Punch-In on press: no 0.6s hold needed, never sets A/B,
               and resets ck_local press state so subsequent FOCUS_EV_OFF release cannot double-fire! */
            if (__atomic_load_n(&d->rack_active, __ATOMIC_ACQUIRE) != 0u) {
                action_stop_rack(FR_ERR_USER_CANCEL, 0u);
            }
            ck_local.pressed         = 0u;
            ck_local.consumed_cancel = 0u;
            d->ck                    = ck_local;
            execute_toggle_punch_in_now(d);
            return;
        }
        u32 active = __atomic_load_n(&d->rack_active, __ATOMIC_ACQUIRE) ||
                     (__atomic_load_n(&d->deferred_action, __ATOMIC_ACQUIRE) != FR_DEF_NONE);
        act = fr_ck_on_press(&ck_local, now_ms, active);
        /* F-18 FIX: Show immediate tactile hold-threshold guide on press while idle so user never wipes A/B blindly */
        if (act == FR_CK_ACT_NONE) {
            focus_set_hud(d, 1u, FR_ACCENT_GOLD, FR_HUD_NO_PROG, "[0.6S: 1:1 | 1.8S: CLEAR]");
        }
    } else {
        d->ck_rel_cnt++;
        act = fr_ck_on_release(&ck_local, now_ms, d->has_a, d->has_b);
        if (act == FR_CK_ACT_NONE) focus_refresh_hud(d);
    }
    d->ck = ck_local;

    switch (act) {
        case FR_CK_ACT_CANCEL_RACK: action_stop_rack(FR_ERR_USER_CANCEL, 1u); break;
        case FR_CK_ACT_SET_A:       action_set_point(1u, 0); break;
        case FR_CK_ACT_SET_B:       action_set_point(2u, 0); break;
        case FR_CK_ACT_RACK_AB:     action_start_or_toggle_rack(0); break;
        case FR_CK_ACT_PUNCH_IN:    action_toggle_punch_in(0); break;
        case FR_CK_ACT_CLEAR_AB:    action_clear_ab(); break;
        default: break;
    }
}

/* =========================================================================
 * 5 Native Sony Menu Entrypoints (leaf 0x05a7f400 & native rows 2509..2523)
 * ========================================================================= */

/* Pinned at pb_block + 0x40 (.text.1avail) for RX cave & xpan_stills toast discovery! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 focus_avail(void) {
    ensure_labels();
    (void)focus_publish_hyp_peer(DATA(), DATA()->hyp.locked, DATA()->hyp.last_err, 0, 0, 0);
    u32 sm = read_sysmode_direct();
    return (sm == 2u || sm == 3u) ? 0u : 1u;
}

u32 focus_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% LOCK-FREE RAM-only getter (0 syscalls, 0 bl/blr, 0 IPC on menu paint!)
   Speaks exact Sony raw_val (row+0x60 = 0..14): returns staged if set, else last committed row (default 0 = Off (Standby)). */
u32 focus_get(void) {
    volatile struct focus_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= FOCUS_NROWS) {
        return st - 1u;
    }
    u32 last = d->last;
    return (last < FOCUS_NROWS) ? last : 0u;
}

void focus_set(u32 raw_val) {
    volatile struct focus_data *d = DATA();
    if (raw_val < FOCUS_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

static int alias_to_row(u32 alias) {
    for (u32 i = 0u; i < FOCUS_NROWS; i++) {
        if (FOCUS_ALIASES[i] == alias) return (int)i;
    }
    return -1;
}

u32 focus_commit(u32 alias) {
    volatile struct focus_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 sm = read_sysmode_direct();
    if (sm != 2u && sm != 3u) {
        d->err = FR_ERR_BAD_MODE;
        return 0u;
    }

    int idx = alias_to_row(alias);
    if (idx < 0 && st >= 1u && st <= FOCUS_NROWS) {
        idx = (int)(st - 1u);
    }
    if (idx < 0) return 0u;

    d->last = (u32)idx;
    switch ((u32)idx) {
        case 0u:  action_off_standby(); break;                 /* Off — neutral default */
        case 1u:  action_set_point(1u, 1); break;              /* 1. Set Point A */
        case 2u:  action_set_point(2u, 1); break;              /* 2. Set Point B */
        case 3u:  action_start_or_toggle_rack(1); break;       /* 3. Pull A<->B (auto-defers if Menu open!) */
        case 4u:  action_toggle_punch_in(1); break;            /* 1:1 Focus Check (auto-defers if Menu open!) */
        case 5u:  action_set_speed(FR_SPEED_FAST); break;      /* Speed: 1.0s */
        case 6u:  action_set_speed(FR_SPEED_MED); break;       /* Speed: 2.5s */
        case 7u:  action_set_speed(FR_SPEED_SLOW); break;      /* Speed: 5.0s */
        case 8u:  action_set_speed(FR_SPEED_ULTRA); break;     /* Speed: 8.0s */
        case 9u:  action_set_speed(FR_SPEED_SNAP); break;      /* Speed: Snap AF */
        case 10u: action_stop_rack(FR_ERR_USER_CANCEL, 1u); break; /* Stop Pull / Cancel Armed */
        case 11u: action_clear_ab(); break;                    /* Clear A & B */
        case 12u: action_snap_hyperfocal(1); break;            /* Wave 24: 1-Click Hyperfocal Servo Lock */
        case 13u: action_unlock_hyperfocal(); break;           /* Wave 24: Unlock Hyperfocal & restore AF/MF */
        case 14u: action_toggle_af_limiter(); break;           /* Wave 25: Universal Software AF Focus Range Limiter */
        default: return 0u;
    }
    return 1u;
}
