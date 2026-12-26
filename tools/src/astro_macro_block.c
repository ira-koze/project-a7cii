/*
 * astro_macro_block.c — Wave 25 Track B: Astro & Macro Lab (`astro_macro_lab_c2_v1`)
 *                       Native CP Hardware >30s Bulb Intervalometer + Automated Optical-DoF
 *                       A->B Focus Stacker + Real-Time Star HFR/FWHM Focus-Peak Meter
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Resource Allocation (100% Ver. 2.01 Verified, 0 Collisions):
 *   - Donor Leaf : 0x05AE7018 (didx=0x0057, grp=87, sid=0x0544, en9=0, fn88=0x1c2866c)
 *   - Native Rows: 8 exclusive rows 362..369 @ 0x05AB2F28 (0 RB-tree rebinds!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave!
 *   - OffBitmap  : Direct peer render hook at hdr.e_hook (+0x34) called by xpan_stills_c2_v1!
 *   - Toast Bus  : Lock-free UXMB v1 toast bus (UX_SRC_ASTRO = 21u)
 *   - Safety     : 100% RAM-Only, 0 NVRAM, 0 float/libm, 0 ADRP, 0 ARMv8.1 LSE (Cortex-A53 safe).
 */
#include "astro_macro_core.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

/* Verified Ver. 2.01 Cetus IPC structs & function pointer types */
struct ipc_4159_in {
    u32 seq_hdr; /* 0 */
    u32 mode;    /* 0 = ON (bulb timer armed + u16 sec), 1 = OFF (disarm) */
    u32 sec;     /* exposure duration in seconds (1..3600) */
};

struct ipc_4038_in {
    u32 seq_hdr;   /* 0 */
    u32 trig_type; /* 0 -> wire 0x02 (standard still shutter capture) */
    u32 arg8;      /* 0 */
};

struct ipc_4039_in {
    u32 seq_hdr;   /* 0 */
    u32 trig_type; /* 0 -> wire 0x02 */
    u32 arg8;      /* 0 */
};

struct ipc_40ce_in {
    u32 seq_hdr;      /* 0 */
    u32 shutter_type; /* 0=Auto, 1=Mech, 2=Electronic (ONLY when silent_mode==0!) */
    u32 silent_mode;  /* 0=normal shutter_type select, 1=silent sub select */
    u32 silent_sub;   /* 0=Mech, 1=Elec (ONLY when silent_mode==1) */
};

struct ipc_4023_in {
    u32 seq_hdr;    /* 0 */
    u32 focus_mode; /* 0=AF-S, 1=AF-A, 2=AF-C, 4=DMF, 6=MF */
    u32 arg2;       /* 0 */
    u32 arg3;       /* 0 */
    u32 arg4;       /* 0 */
};

struct ipc_414d_out {
    u32 err;                /* 0 if 0xf000 else 1 */
    u32 zoom_pos;           /* u16 */
    u32 internal_focus_pos; /* u32 ul_InternalFocusPos */
    u32 lens_id;            /* u16 us_LensID */
};

struct ipc_4175_in {
    u32 seq_hdr;          /* 0 */
    u32 pad04;            /* 0 */
    u32 cmd;              /* 0=Focus Direct, 6=Instant Stop (NEVER 3,4,5!) */
    u32 focus_speed;      /* 0..7 */
    u32 zoom_speed;       /* 0 */
    u32 target_focus_pos; /* target encoder pos */
    u32 zoom_param2;      /* 0 */
    u32 target_zoom_pos;  /* 0 */
};

struct ipc_4020_in {
    u32 seq_hdr; /* 0 */
    u32 dir;     /* 0=Far (wire 2), 1=Near (wire 1) */
    u32 step;    /* 1..64 */
};

typedef void (*ipc_4159_fn_t)(const struct ipc_4159_in *in, u32 *out_err);
typedef void (*ipc_4038_fn_t)(const struct ipc_4038_in *in, u32 *out_err);
typedef void (*ipc_4039_fn_t)(const struct ipc_4039_in *in, u32 *out_err);
typedef void (*ipc_40ce_fn_t)(const struct ipc_40ce_in *in, u32 *out_err);
typedef void (*ipc_4023_fn_t)(const struct ipc_4023_in *in, u32 *out_err);
typedef void (*ipc_414d_fn_t)(const u32 *seq_in, struct ipc_414d_out *out);
typedef void (*ipc_4175_fn_t)(const struct ipc_4175_in *in, u32 *out_err);
typedef void (*ipc_4020_fn_t)(const struct ipc_4020_in *in, u32 *out_err);

struct astro_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#include "astro_macro_pool.h"
#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define ASTRO_MAGIC              0x52545341u /* 'ASTR' */
#define ASTRO_PEER_SCOPE_LEAF_VA 0x05A196D0ULL
#define ASTRO_PEER_SCOPE_MAGIC   0x504F4353u /* 'SCOP' */
#define ASTRO_SCOPE_MODE_RED     10u         /* Astro Night Red 650nm */
#define ASTRO_VERSION         1u

#define ASTRO_WORKER_STOPPED  0u
#define ASTRO_WORKER_STARTING 1u
#define ASTRO_WORKER_RUNNING  2u

#define ASTRO_TICK_MS         50u  /* 20 Hz background tick for Bulb/Stack/HFR */
#define ASTRO_TOAST_STD_MS    1800u
#define ASTRO_TOAST_WARN_MS   3000u

/* Verified Ver. 2.01 ScreenManager LiveView + Focus Magnifier screen masks (lock-free!) */
#define ASTRO_LCD_SID_MASK    0x00805A2Du /* sids {0,2,3,5,9,11,12,14,23} */
#define ASTRO_EVF_SID_MASK    0x01002412u /* sids {1,4,10,13,24} */
#define ASTRO_MAG_SID_MASK    0x001F8000u /* sids {15,16,17,18,19,20} */

static int astro_is_liveview_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (ASTRO_LCD_SID_MASK | ASTRO_EVF_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u) ? 1 : 0;
}

static int astro_is_shooting_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (ASTRO_LCD_SID_MASK | ASTRO_EVF_SID_MASK | ASTRO_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u || sid == 0x343u) ? 1 : 0;
}

/* Thread-safe 100% lock-free ScreenManager z-order reader matching appFw 0x1e4bd4c / 0x1e77454 */
static u32 astro_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                        const volatile u64 *ctrl3,
                                        const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !astro_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !astro_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !astro_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

/* Read-only CP PRC L0/L1 descriptor addresses (100% dir==0 read-only DMA, matches scope_osd) */
#define ASTRO_CP_PRC_ADAM_BASE 0x01211c80u
#define ASTRO_CP_PRC_ADAM_OFF  0x10u
#define ASTRO_CP_PRC_ADAM_LEN  0x200u
#define ASTRO_DRAM_LO          0x400000000ULL
#define ASTRO_DRAM_HI          0x500000000ULL
#define ASTRO_DMM_SIZE         4096u

/*
 * 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_astro()`):
 *   +0x00: magic   = ASTRO_MAGIC ('ASTR' = 0x52545341)
 *   +0x04: version = 1
 *   +0x08: base    = appFw.so load base
 *   +0x10: data    = 32 KB RW anonymous volatile data region
 *   +0x18: e_avail = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x30: e_worker = astro_worker_main
 *   +0x34: e_hook   = astro_render_offbitmap (probed by xpan_stills!)
 */
struct astro_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: astro_worker_main */
    u32 e_hook;         /* +0x34: astro_render_offbitmap (peer OffBitmap hook!) */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct astro_hdr) == 0x40u, "astro_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct astro_hdr, magic)    == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct astro_hdr, version)  == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct astro_hdr, base)     == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct astro_hdr, data)     == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct astro_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct astro_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct astro_hdr, e_hook)   == 0x34u, "hdr.e_hook");

/*
 * 32 KB anonymous RW volatile state region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics.
 */
struct astro_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;
    u32 shutdown;       /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;   /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 inited;         /* +0x24 (dw[9]) */
    u32 active_mode;    /* +0x28 (dw[10]): ASTRO_MODE_* */
    u32 pending_mode;   /* +0x2c (dw[11]): requested job mode for worker */
    u32 cancel_req;     /* +0x30 (dw[12]): user cancel flag */
    u32 bulb_done_cnt;  /* +0x34 (dw[13]) */
    u32 bulb_abort_cnt; /* +0x38 (dw[14]) */
    u32 stack_done_cnt; /* +0x3c (dw[15]) */
    u32 stack_abort_cnt;/* +0x40 (dw[16]) */
    u32 hfr_samples_cnt;/* +0x44 (dw[17]) */
    u32 hud_renders;    /* +0x48 (dw[18]) */
    u32 worker_spawns;  /* +0x4c (dw[19]) */

    /* 0x50+: Extended volatile state */
    u32 worker_exits;
    u32 bulb_req_exp;
    u32 bulb_req_frames;
    u32 bulb_req_gap;

    /* Focus stack marks & preferences */
    u32 has_a;
    u32 has_b;
    u32 pos_a;
    u32 pos_b;
    u32 dist_a_mm;
    u32 dist_b_mm;
    u32 stored_lens_id;
    u32 stack_alpha_pct;  /* 70 (default) or 50 (Ultra) */
    u32 last_est_shots;
    u32 orig_shutter_type;
    u32 orig_focus_mode;
    u32 modes_saved;      /* 1 while Silent E-Shutter / MF need restore */
    u32 bulb_armed_flag;  /* 1 while PID 0x4159 needs disarm on emergency abort */

    /* IPC call counters (for diagnostics & unit verification) */
    u32 ipc_4159_calls;
    u32 ipc_4038_calls;
    u32 ipc_4039_calls;
    u32 ipc_40ce_calls;
    u32 ipc_4023_calls;
    u32 ipc_414d_calls;
    u32 ipc_4175_calls;
    u32 ipc_4020_calls;

    /* Live state machine instances & HUD snapshot */
    struct astro_bulb_sm  bulb;
    struct astro_stack_sm stack;
    struct astro_hud_snap hud;

    u64 libobj_base;
    u64 rec[2u * ASTRO_NLABELS];

    /* 128x128 luma ROI + 4 KB UYVY row scratch (kept off pthread stack!) */
    u8  roi_y[ASTRO_ROI_W * ASTRO_ROI_H]; /* 16,384 B */
    u8  prc_tmp[4096u];                   /*  4,096 B */
};

_Static_assert(__builtin_offsetof(struct astro_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct astro_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(sizeof(struct astro_data) <= 32768u, "astro_data must fit in 32 KB mapping");

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct astro_hdr H = {
    ASTRO_MAGIC, ASTRO_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, ASTRO_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr)   ((type)(H.base + (addr)))
#define DATA()                 ((volatile struct astro_data *)H.data)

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

static int cetus_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

static u32 read_active_screen_id(void) {
    if (H.base < 0x10000ULL) return 0x4b7u;
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return astro_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static int is_shooting_screen(void) {
    return astro_is_shooting_sid(read_active_screen_id());
}

/* Direct Ver. 2.01 volatile RAM getters (prologue-guarded, 0 syscalls, 0 NVRAM!) */
static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_SYSMODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}
static u32 read_rec_status(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_REC_STAT, G_REC_STAT, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}
static u32 read_bulb_state(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_BULB_STATE, G_BULB_STATE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_BULB_STATE_OFF);
}
static u32 read_still_status(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_STILL_STAT, G_STILL_STAT, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_STILL_STAT_OFF);
}
static u32 read_still_lock(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_STILL_LOCK, G_STILL_LOCK, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_STILL_LOCK_OFF);
}
static u32 read_shutter_type(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_SHUT_TYPE, G_SHUT_TYPE, 5u)) return 0u;
    u32 v = *(const volatile u32 *)(H.base + APPFW_SHUT_TYPE_OFF);
    if (v == 3u) return 2u;
    if (v == 2u) return 1u;
    return 0u;
}
static i32 read_cmos_temp(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_CMOS_TEMP, G_CMOS_TEMP, 5u)) return 0;
    i32 t = *(const volatile i32 *)(H.base + APPFW_CMOS_TEMP_OFF);
    return (t >= -20 && t <= 120) ? t : 0;
}
static u32 read_focal_mm(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_FOCAL_MM, G_FOCAL_MM, 5u)) return 0u;
    return astro_normalize_focal_mm(*(const volatile u32 *)(H.base + APPFW_FOCAL_MM_OFF));
}
static u16 read_aperture_x10(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_APERTURE, G_APERTURE, 5u)) return 0u;
    return astro_normalize_aperture_x10(*(const volatile u16 *)(H.base + APPFW_APERTURE_OFF));
}
static u32 read_focus_dist_mm(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_FOCUS_DIST, G_FOCUS_DIST, 5u)) return 0u;
    u32 raw = *(const volatile u32 *)(H.base + APPFW_FOCUS_DIST_OFF);
    if (raw == ASTRO_DIST_INF_MM) return ASTRO_DIST_INF_MM;
    if ((i32)raw <= 0) return 0u;
    return raw;
}
static u32 read_apsc_mode(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_APSC, G_APSC, 5u)) return 0u;
    return (*(const volatile u32 *)(H.base + APPFW_APSC_OFF) != 0u) ? 1u : 0u;
}
static u32 read_focus_mode(void) {
    if (!prologue_ok(H.base, APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, 5u)) return ASTRO_FMODE_MF;
    return *(const volatile u32 *)(H.base + APPFW_FOCUS_MODE_OFF);
}

/* Hardware Cetus IPC wrappers (prologue-verified, 100% RAM-only, 0 NVRAM!) */
__attribute__((noinline))
static int hw_ipc_4159_bulb(u32 mode, u32 sec) {
    volatile struct astro_data *d = DATA();
    if (mode > 1u) return 0; /* ONLY 0=ON, 1=OFF permitted! */
    if (mode == 0u && (sec == 0u || sec > 3600u)) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4159, G_PID_4159, 6u)) return 0;
    struct ipc_4159_in in;
    in.seq_hdr = 0u;
    in.mode    = mode;
    in.sec     = (mode == 0u) ? sec : 0u;
    u32 err = 1u;
    APPFW_FN(ipc_4159_fn_t, APPFW_PID_4159)(&in, &err);
    d->ipc_4159_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4038_cap_start(void) {
    volatile struct astro_data *d = DATA();
    if (!is_shooting_screen()) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4038, G_PID_4038, 6u)) return 0;
    struct ipc_4038_in in = { 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(ipc_4038_fn_t, APPFW_PID_4038)(&in, &err);
    d->ipc_4038_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4039_cap_end(void) {
    volatile struct astro_data *d = DATA();
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4039, G_PID_4039, 6u)) return 0;
    struct ipc_4039_in in = { 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(ipc_4039_fn_t, APPFW_PID_4039)(&in, &err);
    d->ipc_4039_calls++;
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_40ce_shutter_type(u32 shutter_type) {
    volatile struct astro_data *d = DATA();
    /* Verified appFw 0x03527e78: silent_mode=0 strictly accepts shutter_type in {0, 1, 2}! */
    if (shutter_type > 2u) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_40CE, G_PID_40CE, 6u)) return 0;
    struct ipc_40ce_in in = { 0u, shutter_type, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(ipc_40ce_fn_t, APPFW_PID_40CE)(&in, &err);
    d->ipc_40ce_calls++;
    if (err == 0u && prologue_ok(H.base, APPFW_GETTER_SHUT_TYPE, G_SHUT_TYPE, 5u)) {
        *(volatile u32 *)(H.base + APPFW_SHUT_TYPE_OFF) = shutter_type + 1u;
    }
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4023_focus_mode(u32 focus_mode) {
    volatile struct astro_data *d = DATA();
    if (focus_mode > 6u || focus_mode == 3u || focus_mode == 5u) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4023, G_PID_4023, 6u)) return 0;
    struct ipc_4023_in in = { 0u, focus_mode, 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(ipc_4023_fn_t, APPFW_PID_4023)(&in, &err);
    d->ipc_4023_calls++;
    if (err == 0u && prologue_ok(H.base, APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, 5u)) {
        *(volatile u32 *)(H.base + APPFW_FOCUS_MODE_OFF) = focus_mode;
    }
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_414d_get_pos(u32 *out_pos, u32 *out_lens_id) {
    volatile struct astro_data *d = DATA();
    *out_pos = 0u;
    *out_lens_id = 0u;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_414D, G_PID_414D, 6u)) return 0;
    u32 seq = 0u;
    struct ipc_414d_out r = { 1u, 0u, 0u, 0u };
    APPFW_FN(ipc_414d_fn_t, APPFW_PID_414D)(&seq, &r);
    d->ipc_414d_calls++;
    *out_pos     = r.internal_focus_pos;
    *out_lens_id = r.lens_id & 0xFFFFu;
    return (r.err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_ipc_4175_focus_drive(u32 cmd, u32 target_pos, u32 speed) {
    volatile struct astro_data *d = DATA();
    /* ONLY cmd=0 (Direct) and cmd=6 (Stop) permitted! NEVER 3,4,5! */
    if (cmd != 0u && cmd != 6u) return 0;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4175, G_PID_4175, 6u)) return 0;
    struct ipc_4175_in in;
    in.seq_hdr          = 0u;
    in.pad04            = 0u;
    in.cmd              = cmd;
    in.focus_speed      = (speed <= 7u) ? speed : 4u;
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
static int hw_ipc_4020_mf_step(i32 dir, u32 step) {
    volatile struct astro_data *d = DATA();
    if (dir == 0 || step == 0u) return 0;
    if (step > 64u) step = 64u;
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4020, G_PID_4020, 6u)) return 0;
    struct ipc_4020_in in;
    in.seq_hdr = 0u;
    in.dir     = (dir > 0) ? 0u : 1u; /* 0=Far (wire 2), 1=Near (wire 1) */
    in.step    = step;
    u32 err = 1u;
    APPFW_FN(ipc_4020_fn_t, APPFW_PID_4020)(&in, &err);
    d->ipc_4020_calls++;
    return (err == 0u) ? 1 : 0;
}

static inline u32 rd_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

/* Read-only (dir==0) center 128x128 luma ROI capture from AdamSequencer PRC L0 UYVY ring.
 * Balanced 4096 B DMM alloc/free, strictly read-only DMA, zero CP writes! */
__attribute__((noinline))
static int hw_capture_luma_roi_128(u8 *roi_out) {
    static const char s_alloc[] = "_Z9dmm_allocjPj";
    static const char s_free[]  = "_Z8dmm_freej";
    static const char s_xfer[]  = "sen_dma_transfer";
    static const char s_mem[]   __attribute__((aligned(8))) = "/dev/mem";
    if (!cetus_runtime_ready() || H.base < 0x10000ULL) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    alloc_t fn_alloc = (alloc_t)dl((void *)0, s_alloc);
    free_t  fn_free  = (free_t) dl((void *)0, s_free);
    xfer_t  fn_xfer  = (xfer_t) dl((void *)0, s_xfer);
    if (!fn_alloc || !fn_free || !fn_xfer) return 0;

    long fd = sc3(56, -100, (long)s_mem, 0 | 0x101000); /* O_RDONLY | O_SYNC */
    if (fd < 0) return 0;

    u32 hdl = 0u;
    u64 phys = fn_alloc(ASTRO_DMM_SIZE, &hdl);
    if (phys < ASTRO_DRAM_LO || phys >= ASTRO_DRAM_HI) {
        (void)sc1(57, fd);
        return 0;
    }

    int ok = 0;
    volatile struct astro_data *d = DATA();
    u8 *tmp = (u8 *)d->prc_tmp;
    if (fn_xfer(0u, (u64)ASTRO_CP_PRC_ADAM_BASE, phys, ASTRO_CP_PRC_ADAM_LEN) == 0u &&
        sc4(67, fd, (long)tmp, (long)ASTRO_CP_PRC_ADAM_LEN, (long)phys) == (long)ASTRO_CP_PRC_ADAM_LEN) {
        /* Inspect slot 0..3 of AdamSequencer PRC L0 (640x360/426 UYVY, stride 1280 B) */
        const u8 *ring = tmp + ASTRO_CP_PRC_ADAM_OFF;
        u64 best_y_phys = 0ULL;
        u32 best_w = 0u, best_h = 0u;
        for (u32 slot = 0u; slot < 4u; slot++) {
            const u8 *e = ring + slot * 0x74u;
            u32 w = rd_le32(e + 0x04u);
            u32 h = rd_le32(e + 0x08u);
            u64 p = (u64)rd_le32(e + 0x0cu) | ((u64)rd_le32(e + 0x10u) << 32u);
            if (w >= 320u && w <= 640u && h >= 180u && h <= 480u &&
                p >= ASTRO_DRAM_LO && p + (u64)w * (u64)h * 2ULL < ASTRO_DRAM_HI) {
                best_y_phys = p;
                best_w = w;
                best_h = h;
                break;
            }
        }
        if (best_y_phys != 0ULL && best_w >= ASTRO_ROI_W && best_h >= ASTRO_ROI_H) {
            u32 stride_b = best_w * 2u;
            u32 x_start  = (best_w - ASTRO_ROI_W) >> 1u;
            u32 y_start  = (best_h - ASTRO_ROI_H) >> 1u;
            u32 chunk_b  = ASTRO_ROI_W * 2u; /* 256 B (64B-aligned!) */
            u32 x_off_b  = (x_start * 2u) & ~63u;
            ok = 1;
            for (u32 r = 0u; r < ASTRO_ROI_H; r++) {
                u64 src_row = best_y_phys + (u64)(y_start + r) * (u64)stride_b + (u64)x_off_b;
                if (sc4(67, fd, (long)tmp, (long)chunk_b, (long)src_row) != (long)chunk_b) {
                    ok = 0;
                    break;
                }
                u8 *dst_row = roi_out + r * ASTRO_ROI_W;
                /* Packed UYVY: luma Y lives at odd bytes (1, 3, 5, ...) */
                for (u32 c = 0u; c < ASTRO_ROI_W; c++) {
                    dst_row[c] = tmp[2u * c + 1u];
                }
            }
        }
    }

    (void)fn_free(hdl);
    (void)sc1(57, fd);
    return ok;
}

static void astro_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_ASTRO, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}
static volatile struct natv_bus *astro_natv_bus(void) {
    return (H.base >= 0x10000ULL) ? natv_discover_bus(H.base) : (volatile struct natv_bus *)0;
}
static int astro_is_night_red_active(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 fn_va = *(const volatile u64 *)(H.base + ASTRO_PEER_SCOPE_LEAF_VA + 0xA8ULL);
    if (fn_va < 0x10000ULL || (fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) return 0;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != ASTRO_PEER_SCOPE_MAGIC || (h32[1] != 1u && h32[1] != 2u)) return 0;
    if (h64[1] != H.base) return 0;
    u32 e_avail = h32[10];
    u64 dp = h64[2];
    if (blk + (u64)e_avail != fn_va || dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    const volatile u32 *dw = (const volatile u32 *)dp;
    return (__atomic_load_n(&dw[6], __ATOMIC_ACQUIRE) == ASTRO_SCOPE_MODE_RED) ? 1 : 0;
}

void *astro_worker_main(void *arg);

__attribute__((noinline))
static int spawn_astro_worker(void) {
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
        if (fn_adet) (void)fn_adet(attr, 1); /* PTHREAD_CREATE_DETACHED */
    }
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0UL;
    int rc = fn_pcr(&tid, has_attr ? (const void *)attr : (const void *)0, entry, (void *)0);
    if (has_attr && fn_adest) (void)fn_adest(attr);
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct astro_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < ASTRO_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + ASTRO_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + ASTRO_LABELS[i].va_b);
        if ((cur_a != ASTRO_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != ASTRO_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[ASTRO_NLABELS];
    for (u32 i = 0u; i < ASTRO_NLABELS; i++) {
        int id = mk((void *)table, ASTRO_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < ASTRO_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + ASTRO_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + ASTRO_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct astro_data g_astro_host_data;
#define DATA() ((volatile struct astro_data *)&g_astro_host_data)
extern u32  astro_host_sysmode(void);
extern u32  astro_host_rec_status(void);
extern u32  astro_host_bulb_state(void);
extern u32  astro_host_still_status(void);
extern u32  astro_host_still_lock(void);
extern u32  astro_host_shutter_type(void);
extern i32  astro_host_cmos_temp(void);
extern u32  astro_host_focal_mm(void);
extern u16  astro_host_aperture_x10(void);
extern u32  astro_host_focus_dist_mm(void);
extern u32  astro_host_apsc_mode(void);
extern u32  astro_host_focus_mode(void);
extern u32  astro_host_active_screen_id(void);
extern int  astro_host_ipc_4159(u32 mode, u32 sec);
extern int  astro_host_ipc_4038(void);
extern int  astro_host_ipc_4039(void);
extern int  astro_host_ipc_40ce(u32 shutter_type);
extern int  astro_host_ipc_4023(u32 focus_mode);
extern int  astro_host_ipc_414d(u32 *pos, u32 *lens_id);
extern int  astro_host_ipc_4175(u32 cmd, u32 target_pos, u32 speed);
extern int  astro_host_ipc_4020(i32 dir, u32 step);
extern int  astro_host_capture_roi(u8 *roi_out);
extern void astro_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern void astro_host_sleep_ms(u32 ms);
extern int  astro_host_spawn_worker(void);
extern u32  astro_host_label_make(void);
extern u32  astro_host_scope_mode(void);

static u32  read_sysmode(void)       { return astro_host_sysmode(); }
static u32  read_rec_status(void)    { return astro_host_rec_status(); }
static u32  read_bulb_state(void)    { return astro_host_bulb_state(); }
static u32  read_still_status(void)  { return astro_host_still_status(); }
static u32  read_still_lock(void)    { return astro_host_still_lock(); }
static u32  read_shutter_type(void)  { return astro_host_shutter_type(); }
static i32  read_cmos_temp(void)     { return astro_host_cmos_temp(); }
static u32  read_focal_mm(void)      { return astro_host_focal_mm(); }
static u16  read_aperture_x10(void)  { return astro_host_aperture_x10(); }
static u32  read_focus_dist_mm(void) { return astro_host_focus_dist_mm(); }
static u32  read_apsc_mode(void)     { return astro_host_apsc_mode(); }
static u32  read_focus_mode(void)    { return astro_host_focus_mode(); }
static u32  read_active_screen_id(void) { return astro_host_active_screen_id(); }
static int  is_shooting_screen(void) { return astro_is_shooting_sid(read_active_screen_id()); }
static int  hw_ipc_4159_bulb(u32 m, u32 s) {
    if (m > 1u) return 0;
    DATA()->ipc_4159_calls++;
    return astro_host_ipc_4159(m, s);
}
static int  hw_ipc_4038_cap_start(void) {
    if (!is_shooting_screen()) return 0;
    DATA()->ipc_4038_calls++;
    return astro_host_ipc_4038();
}
static int  hw_ipc_4039_cap_end(void) {
    DATA()->ipc_4039_calls++;
    return astro_host_ipc_4039();
}
static int  hw_ipc_40ce_shutter_type(u32 st) {
    if (st > 2u) return 0;
    DATA()->ipc_40ce_calls++;
    return astro_host_ipc_40ce(st);
}
static int  hw_ipc_4023_focus_mode(u32 fm) {
    if (fm > 6u || fm == 3u || fm == 5u) return 0;
    DATA()->ipc_4023_calls++;
    return astro_host_ipc_4023(fm);
}
static int  hw_ipc_414d_get_pos(u32 *p, u32 *l) {
    DATA()->ipc_414d_calls++;
    return astro_host_ipc_414d(p, l);
}
static int  hw_ipc_4175_focus_drive(u32 c, u32 t, u32 sp) {
    if (c != 0u && c != 6u) return 0;
    DATA()->ipc_4175_calls++;
    return astro_host_ipc_4175(c, t, sp);
}
static int  hw_ipc_4020_mf_step(i32 dir, u32 step) {
    if (dir == 0 || step == 0u) return 0;
    DATA()->ipc_4020_calls++;
    return astro_host_ipc_4020(dir, step);
}
static int  hw_capture_luma_roi_128(u8 *roi) { return astro_host_capture_roi(roi); }
static void astro_emit_toast(const char *m, u32 pr, u32 ac, u32 dm) {
    (void)ux_post_toast(0ULL, UX_SRC_ASTRO, pr, ac, dm, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, m);
    astro_host_emit_toast(m, pr, ac, dm);
}
static volatile struct natv_bus *astro_natv_bus(void) {
    return natv_discover_bus(0ULL);
}
static int astro_is_night_red_active(void) {
    return (astro_host_scope_mode() == ASTRO_SCOPE_MODE_RED) ? 1 : 0;
}
static void sleep_ms(u32 ms) { astro_host_sleep_ms(ms); }
static int  spawn_astro_worker(void) { return astro_host_spawn_worker(); }
static u32  label_make(void) { return astro_host_label_make(); }
#endif

/* Wave 41: Crisp corner pill ("ASTRO NPF" / "MACRO STACK"), STRICTLY suppressed in Astro Night Red! */
static void astro_clear_natv(void) {
    volatile struct natv_bus *nb = astro_natv_bus();
    if (nb) {
        (void)natv_clear_card(nb, NATV_SRC_ASTRO);
        (void)natv_clear_pill(nb, NATV_SRC_ASTRO);
    }
}
__attribute__((noinline))
static void astro_sync_natv_pill(u32 active_mode, u32 prog_cur, u32 prog_max) {
    volatile struct natv_bus *nb = astro_natv_bus();
    if (!nb) return;
    /* Strict 0 non-red glare rule: suppress & clear pill whenever Astro Night Red 650nm is active! */
    if (astro_is_night_red_active() || active_mode == ASTRO_MODE_IDLE) {
        (void)natv_clear_card(nb, NATV_SRC_ASTRO);
        (void)natv_clear_pill(nb, NATV_SRC_ASTRO);
        return;
    }
    u32 pf = (prog_max > 0u) ? NATV_PF_SHOW_PROG : 0u;
    if (active_mode == ASTRO_MODE_STACK) {
        (void)natv_publish_pill(nb, NATV_SRC_ASTRO, NATV_ACCENT_CYAN, pf, prog_cur, prog_max, "MACRO STACK");
    } else {
        (void)natv_publish_pill(nb, NATV_SRC_ASTRO, NATV_ACCENT_GOLD, pf, prog_cur, prog_max, "ASTRO NPF");
    }
}

static void ensure_defaults(volatile struct astro_data *d) {
    if (!__atomic_load_n(&d->inited, __ATOMIC_ACQUIRE)) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->inited, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->stack_alpha_pct = 70u;
            d->active_mode     = ASTRO_MODE_IDLE;
        }
    }
}

static void ensure_labels(void) {
    volatile struct astro_data *d = DATA();
    ensure_defaults(d);
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void copy_hud_to_vol(volatile struct astro_hud_snap *dst, const struct astro_hud_snap *src) {
    const u8 *s = (const u8 *)src;
    volatile u8 *p = (volatile u8 *)dst;
    for (u32 i = 0u; i < (u32)sizeof(*src); i++) p[i] = s[i];
}

static void copy_vol_to_hud(struct astro_hud_snap *dst, const volatile struct astro_hud_snap *src) {
    const volatile u8 *s = (const volatile u8 *)src;
    u8 *p = (u8 *)dst;
    for (u32 i = 0u; i < (u32)sizeof(*dst); i++) p[i] = s[i];
}

static void ensure_worker_running(volatile struct astro_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = ASTRO_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, ASTRO_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_astro_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, ASTRO_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

/* Emergency / clean teardown of active motor, Bulb timer, Shutter Type & Focus Mode */
static void hardware_safe_restore(volatile struct astro_data *d) {
    (void)hw_ipc_4175_focus_drive(6u, 0u, 0u); /* Instant motor stop */
    if (__atomic_exchange_n(&d->bulb_armed_flag, 0u, __ATOMIC_ACQ_REL) != 0u) {
        (void)hw_ipc_4039_cap_end();
        (void)hw_ipc_4159_bulb(1u, 0u);
    }
    if (__atomic_exchange_n(&d->modes_saved, 0u, __ATOMIC_ACQ_REL) != 0u) {
        (void)hw_ipc_40ce_shutter_type(d->orig_shutter_type);
        (void)hw_ipc_4023_focus_mode(d->orig_focus_mode);
    }
}

/* Wait cleanly until user exits Menu onto shooting screen before firing PID 0x4038! */
static int wait_for_shooting_screen(volatile struct astro_data *d, u32 mode_tag) {
    if (is_shooting_screen()) return 1;
    astro_emit_toast((mode_tag == ASTRO_MODE_BULB) ? "BULB * EXIT MENU TO START" : "STACK * EXIT MENU TO START",
                     UX_PRIO_ACTION, UX_ACCENT_GOLD, 2400u);
    for (u32 waited = 0u; waited < 60000u; waited += ASTRO_TICK_MS) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
            read_sysmode() != 2u || read_rec_status() != 0u) {
            return 0;
        }
        if (is_shooting_screen()) {
            /* Settle 150 ms so Sony Menu-exit animation finishes before shutter IPC */
            for (u32 s = 0u; s < 150u; s += ASTRO_TICK_MS) {
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
                    __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u) {
                    return 0;
                }
                sleep_ms(ASTRO_TICK_MS);
            }
            if (is_shooting_screen()) return 1;
        }
        sleep_ms(ASTRO_TICK_MS);
    }
    return 0;
}

/* Execute one background Bulb sequence until DONE or ABORTED */
static void run_bulb_loop(volatile struct astro_data *d) {
    if (!wait_for_shooting_screen(d, ASTRO_MODE_BULB)) {
        d->bulb_abort_cnt++;
        d->err = ASTRO_ERR_USER_ABORT;
        astro_emit_toast("BULB CANCELLED * MENU OPEN", UX_PRIO_ACTION, UX_ACCENT_SLATE, ASTRO_TOAST_STD_MS);
        return;
    }

    struct astro_bulb_sm b;
    astro_bulb_init(&b, d->bulb_req_exp, d->bulb_req_frames, d->bulb_req_gap);

    struct astro_hud_snap snap;
    astro_zero_bytes(&snap, (u32)sizeof(snap));
    snap.active_mode = ASTRO_MODE_BULB;
    __atomic_store_n(&d->active_mode, ASTRO_MODE_BULB, __ATOMIC_RELEASE);

    for (;;) {
        int menu_reentered = !is_shooting_screen();
        struct astro_bulb_obs obs;
        obs.sysmode      = read_sysmode();
        obs.rec_status   = read_rec_status();
        obs.bulb_state   = read_bulb_state();
        obs.still_status = read_still_status();
        obs.still_lock   = read_still_lock();
        obs.cmos_temp_c  = read_cmos_temp();
        obs.cancel_req   = (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u || menu_reentered) ? 1u : 0u;
        obs.shutdown_req = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);

        struct astro_bulb_cmd cmd;
        u32 st = astro_bulb_step(&b, &obs, ASTRO_TICK_MS, &cmd);

        if (cmd.kind == ASTRO_BCMD_ARM_AND_START) {
            __atomic_store_n(&d->bulb_armed_flag, 1u, __ATOMIC_RELEASE);
            (void)hw_ipc_4159_bulb(0u, cmd.exp_sec);
            (void)hw_ipc_4038_cap_start();
        } else if (cmd.kind == ASTRO_BCMD_CAPTURE_END) {
            (void)hw_ipc_4039_cap_end();
        } else if (cmd.kind == ASTRO_BCMD_DISARM) {
            (void)hw_ipc_4159_bulb(1u, 0u);
            __atomic_store_n(&d->bulb_armed_flag, 0u, __ATOMIC_RELEASE);
        } else if (cmd.kind == ASTRO_BCMD_ABORT_CLEAN) {
            if (cmd.send_cap_end) (void)hw_ipc_4039_cap_end();
            (void)hw_ipc_4159_bulb(1u, 0u);
            __atomic_store_n(&d->bulb_armed_flag, 0u, __ATOMIC_RELEASE);
        }

        /* Publish HUD snapshot */
        snap.bulb_state       = st;
        snap.bulb_frame       = b.cur_frame;
        snap.bulb_total       = b.total_frames;
        snap.bulb_thermal_ext = b.thermal_extended;
        snap.bulb_cmos_c      = b.last_cmos_c;
        u32 phase_total_s = (st == ASTRO_BULB_ST_COOLING) ? b.eff_gap_sec : b.exp_sec;
        u32 el_s = b.phase_elapsed_ms / 1000u;
        snap.bulb_rem_sec  = (phase_total_s > el_s) ? (phase_total_s - el_s) : 0u;
        snap.bulb_prog_pct = (phase_total_s > 0u) ? ((el_s * 100u) / phase_total_s) : 100u;
        if (snap.bulb_prog_pct > 100u) snap.bulb_prog_pct = 100u;
        copy_hud_to_vol(&d->hud, &snap);
        astro_sync_natv_pill(ASTRO_MODE_BULB, b.frames_done, b.total_frames);

        if (st == ASTRO_BULB_ST_DONE) {
            d->bulb_done_cnt++;
            char tb[48];
            u32 p = 0u;
            tb[0] = '\0';
            p = astro_append_str(tb, p, sizeof(tb), "BULB DONE * ");
            p = astro_append_u32(tb, p, sizeof(tb), b.frames_done);
            p = astro_append_str(tb, p, sizeof(tb), " FRAMES");
            astro_emit_toast(tb, UX_PRIO_ACTION, UX_ACCENT_TEAL, ASTRO_TOAST_STD_MS);
            break;
        }
        if (st == ASTRO_BULB_ST_ABORTED) {
            d->bulb_abort_cnt++;
            d->err = b.abort_reason;
            if (b.abort_reason == ASTRO_ERR_NOT_BULB) {
                astro_emit_toast("BULB * SET DIAL TO BULB", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            } else if (b.abort_reason == ASTRO_ERR_NOT_STILLS || b.abort_reason == ASTRO_ERR_REC_ACTIVE) {
                astro_emit_toast("BULB * SWITCH TO STILLS", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            } else if (b.abort_reason == ASTRO_ERR_USER_ABORT) {
                astro_emit_toast(menu_reentered ? "BULB CANCELLED * MENU OPEN" : "BULB ABORTED * DISARMED",
                                 UX_PRIO_ACTION, UX_ACCENT_SLATE, ASTRO_TOAST_STD_MS);
            }
            break;
        }
        sleep_ms(ASTRO_TICK_MS);
    }

    if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u) {
        u32 exp = ASTRO_MODE_HFR;
        (void)__atomic_compare_exchange_n(&d->pending_mode, &exp, ASTRO_MODE_IDLE, 0,
                                          __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    __atomic_store_n(&d->active_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
    snap.active_mode = ASTRO_MODE_IDLE;
    copy_hud_to_vol(&d->hud, &snap);
    astro_clear_natv();
}

/* Execute one automated Optical-DoF A->B focus stack until DONE or ABORTED */
static void run_stack_loop(volatile struct astro_data *d) {
    struct astro_stack_plan plan;
    u32 alpha = (d->stack_alpha_pct == 50u) ? 50u : 70u;
    int ok = astro_plan_focus_stack(d->pos_a, d->pos_b, d->dist_a_mm, d->dist_b_mm,
                                    read_focal_mm(), read_aperture_x10(), read_apsc_mode(),
                                    alpha, &plan);
    if (!ok) {
        d->stack_abort_cnt++;
        d->err = ASTRO_ERR_NO_MARKS;
        astro_emit_toast("STACK * SET NEAR A & FAR B", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
        return;
    }

    if (!wait_for_shooting_screen(d, ASTRO_MODE_STACK)) {
        d->stack_abort_cnt++;
        d->err = ASTRO_ERR_USER_ABORT;
        astro_emit_toast("STACK CANCELLED * MENU OPEN", UX_PRIO_ACTION, UX_ACCENT_SLATE, ASTRO_TOAST_STD_MS);
        return;
    }

    struct astro_stack_sm st;
    astro_stack_init(&st, &plan, d->stored_lens_id);

    struct astro_hud_snap snap;
    astro_zero_bytes(&snap, (u32)sizeof(snap));
    snap.active_mode     = ASTRO_MODE_STACK;
    snap.stack_total     = plan.shot_count;
    snap.stack_alpha_pct = alpha;
    snap.dist_a_mm       = d->dist_a_mm;
    snap.dist_b_mm       = d->dist_b_mm;
    __atomic_store_n(&d->active_mode, ASTRO_MODE_STACK, __ATOMIC_RELEASE);

    for (;;) {
        int menu_reentered = !is_shooting_screen();
        u32 cur_pos = 0u, cur_lid = 0u;
        int pos_ok = hw_ipc_414d_get_pos(&cur_pos, &cur_lid);

        struct astro_stack_obs obs;
        obs.sysmode          = read_sysmode();
        obs.rec_status       = read_rec_status();
        obs.still_status     = read_still_status();
        obs.still_lock       = read_still_lock();
        obs.cur_pos          = cur_pos;
        obs.cur_lens_id      = cur_lid;
        obs.pos_read_ok      = (u32)pos_ok;
        obs.cur_shutter_type = read_shutter_type();
        obs.cur_focus_mode   = read_focus_mode();
        obs.cancel_req       = (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u || menu_reentered) ? 1u : 0u;
        obs.shutdown_req     = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);

        struct astro_stack_cmd cmd;
        u32 sstate = astro_stack_step(&st, &obs, ASTRO_TICK_MS, &cmd);

        if (cmd.kind == ASTRO_SCMD_ENGAGE_MODES) {
            d->orig_shutter_type = st.orig_shutter_type;
            d->orig_focus_mode   = st.orig_focus_mode;
            __atomic_store_n(&d->modes_saved, 1u, __ATOMIC_RELEASE);
            (void)hw_ipc_40ce_shutter_type(ASTRO_SHUT_ELEC);
            (void)hw_ipc_4023_focus_mode(ASTRO_FMODE_MF);
        } else if (cmd.kind == ASTRO_SCMD_FOCUS_DIRECT) {
            (void)hw_ipc_4175_focus_drive(0u, cmd.target_pos, 4u);
        } else if (cmd.kind == ASTRO_SCMD_FOCUS_STEP) {
            (void)hw_ipc_4020_mf_step(cmd.step_dir, cmd.step_amt);
        } else if (cmd.kind == ASTRO_SCMD_SHUTTER_PULSE) {
            (void)hw_ipc_4038_cap_start();
            (void)hw_ipc_4039_cap_end();
        } else if (cmd.kind == ASTRO_SCMD_RESTORE_MODES) {
            (void)hw_ipc_4175_focus_drive(6u, 0u, 0u);
            (void)hw_ipc_40ce_shutter_type(cmd.restore_shutter);
            (void)hw_ipc_4023_focus_mode(cmd.restore_fmode);
            __atomic_store_n(&d->modes_saved, 0u, __ATOMIC_RELEASE);
        }

        snap.stack_shot = (st.shots_taken < plan.shot_count) ? (st.shots_taken + 1u) : plan.shot_count;
        copy_hud_to_vol(&d->hud, &snap);
        astro_sync_natv_pill(ASTRO_MODE_STACK, st.shots_taken, plan.shot_count);

        if (sstate == ASTRO_STACK_ST_DONE) {
            d->stack_done_cnt++;
            char tb[48];
            u32 p = 0u;
            tb[0] = '\0';
            p = astro_append_str(tb, p, sizeof(tb), "STACK DONE * ");
            p = astro_append_u32(tb, p, sizeof(tb), st.shots_taken);
            p = astro_append_str(tb, p, sizeof(tb), " SHOTS");
            astro_emit_toast(tb, UX_PRIO_ACTION, UX_ACCENT_TEAL, ASTRO_TOAST_STD_MS);
            break;
        }
        if (sstate == ASTRO_STACK_ST_ABORTED) {
            d->stack_abort_cnt++;
            d->err = st.abort_reason;
            if (st.abort_reason == ASTRO_ERR_NOT_STILLS || st.abort_reason == ASTRO_ERR_REC_ACTIVE) {
                astro_emit_toast("STACK * SWITCH TO STILLS", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            } else if (st.abort_reason == ASTRO_ERR_LENS_SWAP) {
                astro_emit_toast("STACK ABORT * LENS CHANGED", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            } else if (st.abort_reason == ASTRO_ERR_USER_ABORT) {
                astro_emit_toast(menu_reentered ? "STACK CANCELLED * MENU OPEN" : "STACK ABORTED * RESTORED",
                                 UX_PRIO_ACTION, UX_ACCENT_SLATE, ASTRO_TOAST_STD_MS);
            }
            break;
        }
        sleep_ms(ASTRO_TICK_MS);
    }

    if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u) {
        u32 exp = ASTRO_MODE_HFR;
        (void)__atomic_compare_exchange_n(&d->pending_mode, &exp, ASTRO_MODE_IDLE, 0,
                                          __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    __atomic_store_n(&d->active_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
    snap.active_mode = ASTRO_MODE_IDLE;
    copy_hud_to_vol(&d->hud, &snap);
    astro_clear_natv();
}

/* Real-time Star HFR/FWHM focus-peak meter loop (~8 Hz read-only PRC ROI capture) */
static void run_hfr_loop(volatile struct astro_data *d) {
    struct astro_hud_snap snap;
    astro_zero_bytes(&snap, (u32)sizeof(snap));
    snap.active_mode = ASTRO_MODE_HFR;
    astro_vcurve_reset(&snap.vc);
    __atomic_store_n(&d->active_mode, ASTRO_MODE_HFR, __ATOMIC_RELEASE);
    copy_hud_to_vol(&d->hud, &snap);

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->pending_mode, __ATOMIC_ACQUIRE) != ASTRO_MODE_HFR) {
            break;
        }
        u8 *roi = (u8 *)d->roi_y;
        astro_sync_natv_pill(ASTRO_MODE_HFR, 0u, 0u);
        if (hw_capture_luma_roi_128(roi)) {
            struct astro_hfr_result res;
            if (astro_calc_star_hfr(roi, ASTRO_ROI_W, ASTRO_ROI_H, ASTRO_ROI_W, &res)) {
                snap.hfr_found = 1u;
                snap.hfr_q8    = res.hfr_q8;
                snap.fwhm_q8   = res.fwhm_q8;
                astro_vcurve_push(&snap.vc, res.hfr_q8);
                d->hfr_samples_cnt++;
            } else {
                snap.hfr_found = 0u;
            }
            copy_hud_to_vol(&d->hud, &snap);
        }
        sleep_ms(120u);
    }

    if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u) {
        u32 exp = ASTRO_MODE_HFR;
        (void)__atomic_compare_exchange_n(&d->pending_mode, &exp, ASTRO_MODE_IDLE, 0,
                                          __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    }
    __atomic_store_n(&d->active_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
    snap.active_mode = ASTRO_MODE_IDLE;
    copy_hud_to_vol(&d->hud, &snap);
    astro_clear_natv();
}

/* Detached background worker with clean Dekker exit & L38 teardown safety */
void *astro_worker_main(void *arg) {
    (void)arg;
    volatile struct astro_data *d = DATA();
    __atomic_store_n(&d->worker_state, ASTRO_WORKER_RUNNING, __ATOMIC_RELEASE);

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
        u32 job = __atomic_load_n(&d->pending_mode, __ATOMIC_ACQUIRE);
        if (job == ASTRO_MODE_BULB) {
            __atomic_store_n(&d->pending_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
            __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
            run_bulb_loop(d);
            continue;
        }
        if (job == ASTRO_MODE_STACK) {
            __atomic_store_n(&d->pending_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
            __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
            run_stack_loop(d);
            continue;
        }
        if (job == ASTRO_MODE_HFR) {
            __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
            run_hfr_loop(d);
            continue;
        }

        /* Dekker exit check: publish STOPPED then re-check pending_mode */
        __atomic_store_n(&d->worker_state, ASTRO_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
            __atomic_load_n(&d->pending_mode, __ATOMIC_SEQ_CST) != ASTRO_MODE_IDLE) {
            u32 exp = ASTRO_WORKER_STOPPED;
            if (__atomic_compare_exchange_n(&d->worker_state, &exp, ASTRO_WORKER_RUNNING, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                continue;
            }
        }
        d->worker_exits++;
        return (void *)0;
    }

    hardware_safe_restore(d);
    astro_clear_natv();
    __atomic_store_n(&d->active_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
    __atomic_store_n(&d->worker_state, ASTRO_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

/* =========================================================================
 * 8-Row Menu Command Dispatcher (Rows 0..7 -> Aliases 362..369)
 * ========================================================================= */
static void execute_menu_row(volatile struct astro_data *d, u32 row) {
    ensure_defaults(d);
    char tb[48];

    if (row == ASTRO_ROW_ABORT) {
        __atomic_store_n(&d->pending_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        hardware_safe_restore(d);
        __atomic_store_n(&d->active_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
        d->hud.active_mode = ASTRO_MODE_IDLE;
        astro_clear_natv();
        astro_emit_toast("ASTRO/MACRO * OFF / ABORTED", UX_PRIO_ACTION, UX_ACCENT_SLATE, ASTRO_TOAST_STD_MS);
        return;
    }

    if (row == ASTRO_ROW_BULB_60 || row == ASTRO_ROW_BULB_120 || row == ASTRO_ROW_BULB_300) {
        if (read_sysmode() != 2u || read_rec_status() != 0u) {
            d->err = ASTRO_ERR_NOT_STILLS;
            astro_emit_toast("BULB * SWITCH TO STILLS", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            return;
        }
        if (read_bulb_state() == 0u) {
            d->err = ASTRO_ERR_NOT_BULB;
            astro_emit_toast("BULB * SET DIAL TO BULB", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            return;
        }
        struct astro_bulb_preset pr = astro_bulb_preset_for_row(row);
        d->bulb_req_exp    = pr.exp_sec;
        d->bulb_req_frames = pr.total_frames;
        d->bulb_req_gap    = pr.base_gap_sec;
        u32 p = 0u;
        tb[0] = '\0';
        p = astro_append_str(tb, p, sizeof(tb), "BULB * ");
        p = astro_append_u32(tb, p, sizeof(tb), pr.exp_sec);
        p = astro_append_str(tb, p, sizeof(tb), "S X ");
        p = astro_append_u32(tb, p, sizeof(tb), pr.total_frames);
        p = astro_append_str(tb, p, sizeof(tb), " ARMED");
        astro_emit_toast(tb, UX_PRIO_ACTION, UX_ACCENT_GOLD, ASTRO_TOAST_STD_MS);

        astro_sync_natv_pill(ASTRO_MODE_BULB, 0u, pr.total_frames);
        __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_mode, ASTRO_MODE_BULB, __ATOMIC_SEQ_CST);
        ensure_worker_running(d);
        return;
    }

    if (row == ASTRO_ROW_STACK_SET_A) {
        u32 pos = 0u, lid = 0u;
        if (!hw_ipc_414d_get_pos(&pos, &lid) || lid == 0u) {
            d->err = ASTRO_ERR_NO_LENS;
            astro_emit_toast("STACK A * ATTACH AF LENS", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            return;
        }
        if (d->stored_lens_id != 0u && d->stored_lens_id != lid) {
            d->has_b = 0u;
        }
        u32 dist = read_focus_dist_mm();
        d->pos_a          = pos;
        d->dist_a_mm      = dist;
        d->stored_lens_id = lid;
        d->has_a          = 1u;

        u32 p = 0u;
        tb[0] = '\0';
        p = astro_append_str(tb, p, sizeof(tb), "STACK NEAR A * ");
        p = astro_append_dist_m(tb, p, sizeof(tb), dist);
        astro_emit_toast(tb, UX_PRIO_ACTION, UX_ACCENT_CYAN, ASTRO_TOAST_STD_MS);
        return;
    }

    if (row == ASTRO_ROW_STACK_SET_B) {
        u32 pos = 0u, lid = 0u;
        if (!hw_ipc_414d_get_pos(&pos, &lid) || lid == 0u) {
            d->err = ASTRO_ERR_NO_LENS;
            astro_emit_toast("STACK B * ATTACH AF LENS", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            return;
        }
        /* Re-tapping Set Far B at the same focus position toggles 70% DoF <-> 50% Ultra! */
        if (d->has_b && d->stored_lens_id == lid && astro_abs_diff_u32(pos, d->pos_b) <= 8u) {
            d->stack_alpha_pct = (d->stack_alpha_pct == 50u) ? 70u : 50u;
        }
        u32 dist = read_focus_dist_mm();
        d->pos_b          = pos;
        d->dist_b_mm      = dist;
        if (d->stored_lens_id != 0u && d->stored_lens_id != lid) {
            d->has_a = 0u;
        }
        d->stored_lens_id = lid;
        d->has_b          = 1u;

        u32 p = 0u;
        tb[0] = '\0';
        if (d->has_a) {
            struct astro_stack_plan plan;
            u32 alpha = (d->stack_alpha_pct == 50u) ? 50u : 70u;
            if (astro_plan_focus_stack(d->pos_a, d->pos_b, d->dist_a_mm, d->dist_b_mm,
                                       read_focal_mm(), read_aperture_x10(), read_apsc_mode(),
                                       alpha, &plan)) {
                d->last_est_shots = plan.shot_count;
                p = astro_append_str(tb, p, sizeof(tb), "STACK A-B * ");
                p = astro_append_u32(tb, p, sizeof(tb), plan.shot_count);
                p = astro_append_str(tb, p, sizeof(tb), " SHOTS EST");
                if (alpha == 50u) p = astro_append_str(tb, p, sizeof(tb), " 50%");
                astro_sync_natv_pill(ASTRO_MODE_STACK, 0u, plan.shot_count);
                astro_emit_toast(tb, UX_PRIO_ACTION, UX_ACCENT_GOLD, ASTRO_TOAST_STD_MS);
                return;
            }
        }
        p = astro_append_str(tb, p, sizeof(tb), "STACK FAR B * ");
        p = astro_append_dist_m(tb, p, sizeof(tb), dist);
        astro_emit_toast(tb, UX_PRIO_ACTION, UX_ACCENT_CYAN, ASTRO_TOAST_STD_MS);
        return;
    }

    if (row == ASTRO_ROW_STACK_RUN) {
        if (read_sysmode() != 2u || read_rec_status() != 0u) {
            d->err = ASTRO_ERR_NOT_STILLS;
            astro_emit_toast("STACK * SWITCH TO STILLS", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            return;
        }
        if (!d->has_a || !d->has_b) {
            d->err = ASTRO_ERR_NO_MARKS;
            astro_emit_toast("STACK * SET NEAR A & FAR B", UX_PRIO_WARN, UX_ACCENT_WARN, ASTRO_TOAST_WARN_MS);
            return;
        }
        u32 p = 0u;
        tb[0] = '\0';
        p = astro_append_str(tb, p, sizeof(tb), "STACK RUN * ");
        p = astro_append_u32(tb, p, sizeof(tb), (d->stack_alpha_pct == 50u) ? 50u : 70u);
        p = astro_append_str(tb, p, sizeof(tb), "% DOF");
        astro_emit_toast(tb, UX_PRIO_ACTION, UX_ACCENT_GOLD, ASTRO_TOAST_STD_MS);

        astro_sync_natv_pill(ASTRO_MODE_STACK, 0u, d->last_est_shots);
        __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_mode, ASTRO_MODE_STACK, __ATOMIC_SEQ_CST);
        ensure_worker_running(d);
        return;
    }

    if (row == ASTRO_ROW_STAR_HFR) {
        if (__atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE) == ASTRO_MODE_HFR ||
            __atomic_load_n(&d->pending_mode, __ATOMIC_ACQUIRE) == ASTRO_MODE_HFR) {
            __atomic_store_n(&d->pending_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
            __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->active_mode, ASTRO_MODE_IDLE, __ATOMIC_RELEASE);
            d->hud.active_mode = ASTRO_MODE_IDLE;
            astro_clear_natv();
            astro_emit_toast("STAR HFR METER * OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, ASTRO_TOAST_STD_MS);
        } else {
            astro_sync_natv_pill(ASTRO_MODE_HFR, 0u, 0u);
            __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&d->pending_mode, ASTRO_MODE_HFR, __ATOMIC_SEQ_CST);
            ensure_worker_running(d);
            astro_emit_toast("STAR HFR METER * 650NM ON", UX_PRIO_ACTION, UX_ACCENT_CYAN, ASTRO_TOAST_STD_MS);
        }
    }
}

/*
 * 0-Cave Peer OffBitmap Render Hook (`hdr.e_hook @ +0x34`), polled at 60 fps by xpan_stills_c2_v1!
 *   - dst_virt == NULL: lock-free probe returning 1 if any 650 nm HUD badge is active, 0 otherwise.
 *   - dst_virt != NULL: renders 650 nm pure crimson (G==0 && B==0) HUD badge + V-curve / progress strip!
 */
u32 astro_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct astro_data *d = DATA();
    ensure_defaults(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        astro_clear_natv();
        return 0u;
    }
    if (astro_is_night_red_active()) astro_clear_natv();
    u32 am = __atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE);
    if (am == ASTRO_MODE_IDLE) return 0u;
    if (!dst_virt) return 1u;

    struct astro_hud_snap snap;
    copy_vol_to_hud(&snap, &d->hud);
    snap.active_mode = am;
    u32 painted = astro_render_hud_bitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt, &snap);
    if (painted) d->hud_renders++;
    return painted;
}

/* =========================================================================
 * Sony Menu Leaf Callbacks (astro_avail pinned @ +0x40 for leaf+0xa8 discovery!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 astro_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE (Sony inhibit convention!) */
}

u32 astro_cond(void) {
    ensure_labels();
    return 1u;
}

/* Lock-free get() (0 syscalls, 0 bl/blr!) */
u32 astro_get(void) {
    volatile struct astro_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= ASTRO_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < ASTRO_NROWS) ? last : 0u;
}

void astro_set(u32 raw_val) {
    volatile struct astro_data *d = DATA();
    ensure_labels();
    if (raw_val < ASTRO_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

u32 astro_commit(u32 alias) {
    volatile struct astro_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < ASTRO_NROWS; i++) {
        if (ASTRO_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= ASTRO_NROWS && st >= 1u && st <= ASTRO_NROWS) {
        idx = st - 1u;
    }
    if (idx >= ASTRO_NROWS) return 0u;
    d->last = idx;
    execute_menu_row(d, idx);
    return 1u;
}
