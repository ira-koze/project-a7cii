/*
 * motion_lab_block.c — Wave 28/42 Level 37 Freestanding PIC Block (`motion_lab_c2_v1`)
 *                      Zero-ND Smooth Reflection (8/16f ARM64 NEON Stacker) +
 *                      Ultra-Fast 1/12800 s IMX710 Silicon-Safe E-Shutter (14-bit & 12-bit) +
 *                      Holy-Grail Day-to-Night Exposure-Ramping Timelapse +
 *                      Focus-Bracketed Hypertimelapse + Abort & Restore Stock
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Non-Overlapping Ver. 2.01 Resource Allocation:
 *   - Donor Leaf : 0x05AF3EA8 (didx=0x044b >= 0x200, grp=1086, sid=0x0808, en9=0, fn88=0, fn90=1->0)
 *   - Native Rows: 7 exclusive iconless rows 3377..3383 @ 0x05A91BE0 (0 RB-tree rebinds!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave (pure volatile CP data RAM RMW!)
 *   - OffBitmap  : Peer HUD render hook at hdr.e_hook (+0x34), magic 0x4E544F4D ('MOTN')
 *   - Toast+NATV : UXMB v1 + NATV v1 corner pill (UX_SRC_MOTION = 24u, Cinema Lab Slot #25)
 *   - Safety     : 100% RAM-Only, 0 NVRAM, 0 float, 0 libc heap (anonymous mmap unmapped on finish!),
 *                  0 ADRP, 0 ARMv8.1 LSE, <= 65,520 B, DT_SONAME=libJit.so
 */
#include "motion_lab_core.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef u64   (*sc_alloc_t)(u32 size, u32 *handle);
typedef u64   (*sc_free_t)(u32 handle);
typedef u32   (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*sc_ccache_t)(int dir, u64 addr, u32 size);

/* Verified Ver. 2.01 Cetus IPC structs (0 NVRAM!) */
struct ipc_40ce_in { u32 seq_hdr, shutter_type, silent_mode, silent_sub; };
struct ipc_4038_in { u32 seq_hdr, trig_type, arg8; };
struct ipc_4039_in { u32 seq_hdr, trig_type, arg8; };
struct ipc_4159_in { u32 seq_hdr, mode, sec; };
struct ipc_4048_in { u32 seq_hdr, idx, step_mode; };
struct ipc_401c_in { u32 seq_hdr, steps, dir; };
struct ipc_4029_in { u32 words[15]; };
struct ipc_4023_in { u32 seq_hdr, focus_mode, arg2, arg3, arg4; };
struct ipc_414d_out{ u32 err, zoom_pos, internal_focus_pos, lens_id; };
struct ipc_4175_in { u32 seq_hdr, pad04, cmd, focus_speed, zoom_speed, target_focus_pos, zoom_param2, target_zoom_pos; };
struct ipc_4020_in { u32 seq_hdr, dir, step; };

typedef void (*ipc_40ce_fn_t)(const struct ipc_40ce_in *in, u32 *out_err);
typedef void (*ipc_4038_fn_t)(const struct ipc_4038_in *in, u32 *out_err);
typedef void (*ipc_4039_fn_t)(const struct ipc_4039_in *in, u32 *out_err);
typedef void (*ipc_4159_fn_t)(const struct ipc_4159_in *in, u32 *out_err);
typedef void (*ipc_4048_fn_t)(const struct ipc_4048_in *in, u32 *out_err);
typedef void (*ipc_401c_fn_t)(const struct ipc_401c_in *in, u32 *out_err);
typedef void (*ipc_4029_fn_t)(const struct ipc_4029_in *in, u32 *out_err);
typedef void (*ipc_4023_fn_t)(const struct ipc_4023_in *in, u32 *out_err);
typedef void (*ipc_414d_fn_t)(const u32 *seq_in, struct ipc_414d_out *out);
typedef void (*ipc_4175_fn_t)(const struct ipc_4175_in *in, u32 *out_err);
typedef void (*ipc_4020_fn_t)(const struct ipc_4020_in *in, u32 *out_err);

struct ml_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#include "motion_lab_pool.h"
#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

/* Include pure-integer NEON & JPEG & Holy-Grail core directly into PIC TU */
#include "motion_lab_neon.c"

#define MOTION_MAGIC          0x4E544F4Du /* 'MOTN' */
#define MOTION_VERSION        1u

#define ML_WORKER_STOPPED     0u
#define ML_WORKER_STARTING    1u
#define ML_WORKER_RUNNING     2u
#define ML_TICK_MS            50u

struct ml_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 7 */
    u32 e_worker;       /* +0x30: motion_worker_main */
    u32 e_hook;         /* +0x34: motion_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct ml_hdr) == 0x40u, "ml_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct ml_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct ml_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct ml_hdr, e_hook)   == 0x34u, "hdr.e_hook");

/* 32 KB anonymous RW volatile state region (H.data) */
struct ml_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;            /* +0x18 (dw[6]) */
    u32 shutdown;       /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;   /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 inited;         /* +0x24 (dw[9]) */
    u32 active_mode;    /* +0x28 (dw[10]): ML_MODE_* */
    u32 pending_mode;   /* +0x2c (dw[11]): requested job mode */
    u32 cancel_req;     /* +0x30 (dw[12]): abort & restore flag */
    u32 smooth_done;    /* +0x34 (dw[13]) */
    u32 smooth_abort;   /* +0x38 (dw[14]) */
    u32 hg_steps;       /* +0x3c (dw[15]) */
    u32 hg_bulb_cnt;    /* +0x40 (dw[16]) */
    u32 htl_done;       /* +0x44 (dw[17]) */
    u32 hud_renders;    /* +0x48 (dw[18]) */
    u32 mmap_live;      /* +0x4c (dw[19]): active anonymous mmap scratch count (0 when idle!) */

    /* Extended telemetry & state */
    u32 out_seq;        /* Monotonic composite JPEG sequence MOTN0001.JPG.. */
    u32 worker_spawns;
    u32 worker_exits;
    u32 last_out_bytes;
    u32 ipc_40ce_calls;
    u32 ipc_4038_calls;
    u32 ipc_4039_calls;
    u32 ipc_4159_calls;
    u32 ipc_4048_calls;
    u32 ipc_401c_calls;
    u32 ipc_4029_calls;
    u32 ipc_4023_calls;
    u32 ipc_414d_calls;
    u32 ipc_4175_calls;
    u32 ipc_4020_calls;

    struct ml_saved_hw saved;
    struct ml_hg_sm    hg;
    struct ml_htl_sm   htl;
    struct ml_hud_snap hud;

    u64 libobj_base;
    u64 libsencore_base;
    u32 eshut_armed;
    u32 eshut_restore_req;
    u32 eshut_applies;
    u32 eshut_restores;
    u32 eshut_guard_fails;
    u32 eshut_fence_rejects;
    u64 rec[2u * ML_NLABELS];

    /* Wave 49 Track 49E: Strict 0-NAND libInfraFsys.so SD state (<= 3 FDs hard cap!) */
    u32   fsys_inited;
    u32   fsys_avail;
    u32   fsys_drv;
    u32   open_fds;
    u32   peak_open_fds;
    u32   seq_scanned;
    void *fsys_fn[14]; /* 0:Mount 1:Drv 2:FF 3:FN 4:Open 5:Close 6:Read 7:Write 8:Seek 9:Flush 10:FlushVol 11:Mkdir 12:Rename 13:Remove */

    /* Read-only DCIM scan buffer unioned with Fsys_FindFirst 0xC80 ctx (STRICTLY off stack!) */
    union {
        u8 dirent_buf[4096u];
        u8 fsys_find_ctx[ML_FSYS_FIND_CTX_BYTES];
    } dir_io;
    char dcim_root_buf[32u];
    char last_out_path[128u];
    char scan_paths[ML_MAX_FRAMES][128u];
    struct ml_stack_ws ws;
};

_Static_assert(__builtin_offsetof(struct ml_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct ml_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct ml_data, cancel_req)   == 0x30u, "dw[12] cancel_req");
_Static_assert(sizeof(struct ml_data) <= 32768u, "ml_data must fit in 32 KB mapping");

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct ml_hdr H = {
    MOTION_MAGIC, MOTION_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, ML_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct ml_data *)H.data)

/* Raw AArch64 Linux syscalls (0 libc dependency) */
static inline i64 ml_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static void ml_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)ml_sc(101, (i64)&ts, 0, 0, 0, 0, 0); /* SYS_nanosleep */
}

static void *ml_anon_mmap(volatile struct ml_data *d, u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    i64 p = ml_sc(222 /* SYS_mmap */, 0, (i64)sz, 3 /* PROT_RW */, 0x22 /* PRIV|ANON */, -1, 0);
    if (p < 0 || (u64)p < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)p;
}

static void ml_anon_munmap(volatile struct ml_data *d, void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    (void)ml_sc(215 /* SYS_munmap */, (i64)p, (i64)sz, 0, 0, 0, 0);
    if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static int ml_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

static int ml_cetus_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

static void ml_toast(const char *msg, u32 accent, u32 dur_ms);

/* Lock-free Ver. 2.01 ScreenManager active screen ID reader (0 virtual calls, worker-safe!) */
static u32 ml_read_active_screen_id(void) {
    if (H.base < 0x10000ULL) return 0x4b7u;
    if (!ml_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !ml_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return ml_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static int ml_is_shooting_screen(void) {
    return ml_is_shooting_sid(ml_read_active_screen_id());
}

/* Wait cleanly until user exits Menu onto Live View before firing PID 0x4038 captures! */
static int ml_wait_for_shooting_screen(volatile struct ml_data *d) {
    if (ml_is_shooting_screen()) return 1;
    ml_toast("Motion Lab: Exit Menu to Start", UX_ACCENT_GOLD, 2400u);
    for (u32 waited = 0u; waited < 60000u; waited += ML_TICK_MS) {
        if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
            d->hud.last_err = ML_ERR_CANCELLED;
            return 0;
        }
        if (ml_is_shooting_screen()) {
            /* Settle 150 ms so Sony Menu-exit animation finishes before shutter IPC */
            for (u32 s = 0u; s < 150u; s += ML_TICK_MS) {
                if (__atomic_load_n(&d->cancel_req, __ATOMIC_ACQUIRE) != 0u ||
                    __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
                    d->hud.last_err = ML_ERR_CANCELLED;
                    return 0;
                }
                ml_sleep_ms(ML_TICK_MS);
            }
            if (ml_is_shooting_screen()) return 1;
        }
        ml_sleep_ms(ML_TICK_MS);
    }
    d->hud.last_err = ML_ERR_CANCELLED;
    ml_toast("Motion Lab: Timed Out in Menu", UX_ACCENT_SLATE, 1800u);
    return 0;
}

/* =========================================================================
 * Live Ver. 2.01 RAM Getters & Cetus IPC Wrappers (0 NVRAM!)
 * ========================================================================= */
static i32 ml_read_temp_c(void) {
    if (!ml_prologue_ok(H.base, APPFW_GETTER_TEMP, G_TEMP, 5u)) return 30;
    i32 t = *(const volatile i32 *)(H.base + APPFW_TEMP_OFF);
    return (t >= -20 && t <= 120) ? t : 30;
}

static u32 ml_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!ml_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static void ml_read_shutter_frac(u32 *sn, u32 *sd) {
    *sn = 1u; *sd = 30u;
    if (ml_prologue_ok(H.base, APPFW_GETTER_SHUT, G_SHUT, 5u)) {
        u32 a = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF);
        u32 b = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF + 4ULL);
        if (a > 0u && a <= 600u && b > 0u && b <= 32000u) { *sn = a; *sd = b; }
    }
}

static void ml_read_hwhist(u16 out[128]) {
    ml_zero(out, 256u);
    if (!ml_prologue_ok(H.base, APPFW_HWHIST_FN, G_HWHIST, 5u)) return;
    const volatile u16 *src = (const volatile u16 *)(H.base + APPFW_HWHIST_OFF);
    for (u32 i = 0u; i < 128u; i++) out[i] = src[i];
}

static int ml_ipc_shutter_type(volatile struct ml_data *d, u32 stype) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_40CE, G_PID_40CE, 3u)) return 0;
    struct ipc_40ce_in in = { 0u, (stype <= 2u) ? stype : 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(ipc_40ce_fn_t, APPFW_PID_40CE)(&in, &err);
    d->ipc_40ce_calls++;
    return (err == 0u);
}

static int ml_ipc_capture_once(volatile struct ml_data *d) {
    if (!ml_is_shooting_screen()) return 0;
    if (!ml_cetus_ready() ||
        !ml_prologue_ok(H.base, APPFW_PID_4038, G_PID_4038, 3u) ||
        !ml_prologue_ok(H.base, APPFW_PID_4039, G_PID_4039, 3u)) return 0;
    struct ipc_4038_in i38 = { 0u, 0u, 0u };
    struct ipc_4039_in i39 = { 0u, 0u, 0u };
    u32 e1 = 1u, e2 = 1u;
    APPFW_FN(ipc_4038_fn_t, APPFW_PID_4038)(&i38, &e1);
    d->ipc_4038_calls++;
    ml_sleep_ms(60u);
    APPFW_FN(ipc_4039_fn_t, APPFW_PID_4039)(&i39, &e2);
    d->ipc_4039_calls++;
    /* Wait for still capture completion (STILL_STAT == 0, max 1500 ms) */
    for (u32 w = 0u; w < 30u; w++) {
        if (d->cancel_req || d->shutdown) break;
        u32 st = ml_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
        if (st == 0u && w >= 2u) break;
        ml_sleep_ms(50u);
    }
    return (e1 == 0u && e2 == 0u);
}

static int ml_ipc_bulb(volatile struct ml_data *d, u32 enable, u32 sec) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_4159, G_PID_4159, 3u)) return 0;
    struct ipc_4159_in in = { 0u, enable ? 0u : 1u, enable ? sec : 0u };
    u32 err = 1u;
    APPFW_FN(ipc_4159_fn_t, APPFW_PID_4159)(&in, &err);
    d->ipc_4159_calls++;
    if (err == 0u) d->saved.bulb_armed = enable ? 1u : 0u;
    return (err == 0u);
}

static int ml_ipc_ev_comp(volatile struct ml_data *d, u32 idx) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_4048, G_PID_4048, 3u)) return 0;
    struct ipc_4048_in in = { 0u, (idx <= 40u) ? idx : 20u, 1u };
    u32 err = 1u;
    APPFW_FN(ipc_4048_fn_t, APPFW_PID_4048)(&in, &err);
    d->ipc_4048_calls++;
    return (err == 0u);
}

static int ml_ipc_shutter_drive(volatile struct ml_data *d, u32 steps, u32 dir_darker) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_401C, G_PID_401C, 3u)) return 0;
    struct ipc_401c_in in = { 0u, steps ? steps : 1u, dir_darker ? 1u : 0u };
    u32 err = 1u;
    APPFW_FN(ipc_401c_fn_t, APPFW_PID_401C)(&in, &err);
    d->ipc_401c_calls++;
    return (err == 0u);
}

static int ml_ipc_iso(volatile struct ml_data *d, u32 iso_idx) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_4029, G_PID_4029, 3u)) return 0;
    struct ipc_4029_in in;
    ml_zero(&in, (u32)sizeof(in));
    u32 clamped = (iso_idx >= 1u && iso_idx <= 41u) ? iso_idx : 4u;
    in.words[1] = clamped; in.words[2] = clamped; in.words[3] = clamped;
    u32 err = 1u;
    APPFW_FN(ipc_4029_fn_t, APPFW_PID_4029)(&in, &err);
    d->ipc_4029_calls++;
    return (err == 0u);
}

static int ml_ipc_focus_mode(volatile struct ml_data *d, u32 fmode) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_4023, G_PID_4023, 3u)) return 0;
    struct ipc_4023_in in = { 0u, fmode, 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(ipc_4023_fn_t, APPFW_PID_4023)(&in, &err);
    d->ipc_4023_calls++;
    return (err == 0u);
}

static u32 ml_ipc_lens_id(volatile struct ml_data *d) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_414D, G_PID_414D, 3u)) return 0u;
    u32 seq = 0u;
    struct ipc_414d_out out = { 1u, 0u, 0u, 0u };
    APPFW_FN(ipc_414d_fn_t, APPFW_PID_414D)(&seq, &out);
    d->ipc_414d_calls++;
    return (out.err == 0u) ? (out.lens_id & 0xFFFFu) : 0u;
}

static void ml_ipc_focus_stop(volatile struct ml_data *d) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_4175, G_PID_4175, 3u)) return;
    struct ipc_4175_in in = { 0u, 0u, 6u /* Instant Stop */, 0u, 0u, 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(ipc_4175_fn_t, APPFW_PID_4175)(&in, &err);
    d->ipc_4175_calls++;
}

static int ml_ipc_mf_step(volatile struct ml_data *d, u32 dir, u32 step) {
    if (!ml_cetus_ready() || !ml_prologue_ok(H.base, APPFW_PID_4020, G_PID_4020, 3u)) return 0;
    struct ipc_4020_in in = { 0u, dir ? 1u : 0u, (step >= 1u && step <= 64u) ? step : 4u };
    u32 err = 1u;
    APPFW_FN(ipc_4020_fn_t, APPFW_PID_4020)(&in, &err);
    d->ipc_4020_calls++;
    return (err == 0u);
}

static void ml_save_stock_hw(volatile struct ml_data *d) {
    if (d->saved.valid) return;
    {
        u32 prm = ml_read_u32_getter(APPFW_GETTER_SHUT_TYPE, G_SHUT_TYPE, APPFW_SHUT_TYPE_OFF, 1u);
        d->saved.orig_shutter_type = (prm == 3u) ? 2u : ((prm == 2u) ? 1u : 0u);
    }
    d->saved.orig_focus_mode   = ml_read_u32_getter(APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, APPFW_FOCUS_MODE_OFF, 0u);
    d->saved.orig_ev_idx       = ml_read_u32_getter(APPFW_EXP_COMP_FN, G_EXP_COMP, APPFW_EXP_COMP_OFF, 20u);
    d->saved.orig_iso_idx      = ml_read_u32_getter(APPFW_ISO_FN, G_ISO, APPFW_ISO_OFF, 4u);
    d->saved.bulb_armed        = 0u;
    d->saved.valid             = 1u;
}

static void ml_restore_stock_hw(volatile struct ml_data *d) {
    ml_ipc_focus_stop(d);
    if (d->saved.bulb_armed) (void)ml_ipc_bulb(d, 0u, 0u);
    if (!d->saved.valid) return;
    (void)ml_ipc_shutter_type(d, d->saved.orig_shutter_type);
    (void)ml_ipc_focus_mode(d, d->saved.orig_focus_mode);
    (void)ml_ipc_ev_comp(d, d->saved.orig_ev_idx);
    if (d->saved.orig_iso_idx >= 1u && d->saved.orig_iso_idx <= 41u) {
        (void)ml_ipc_iso(d, d->saved.orig_iso_idx);
    }
    d->saved.valid = 0u;
}

static void ml_toast(const char *msg, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_MOTION, UX_PRIO_ACTION, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    }
}

static void ml_natv_pill_set(const char *txt, u32 accent) {
    if (H.base < 0x10000ULL) return;
    volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
    if (nb) (void)natv_publish_pill(nb, UX_SRC_MOTION, accent, 0u, 0u, 0u, txt);
}

static void ml_natv_pill_clear(void) {
    if (H.base < 0x10000ULL) return;
    volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
    if (nb) (void)natv_clear_pill(nb, UX_SRC_MOTION);
}

/* =========================================================================
 * Wave 42 Target B: Ephemeral 4096 B libsencore.so CP DMA for 1/12800 s E-Shutter
 *   - 0 B CP code cave, 0 I-cache flush, 0 NVRAM, DMYL yield-aware!
 *   - Strictly fenced by ml_eshut_write_allowed() to 4 volatile u16 slots ONLY.
 *   - Mechanical Shutter 1/4000 s (0x1C00 @ 0x01AA4BEA & 0x01AA4C02) is RO-guarded!
 * ========================================================================= */
#define ML_CP_RAM_LO        0x00108000u
#define ML_CP_RAM_HI        0x04000000u
#define ML_AP_RAM_LO        0x80000000ULL
#define ML_AP_RAM_HI        0x500000000ULL /* Ver. 2.01 CXD90057/58 dmm_alloc phys range 0x400000000..0x500000000 */
#define ML_DSB_SY()         __asm__ volatile("dsb sy" ::: "memory")

struct ml_cp_io {
    sc_alloc_t   alloc;
    sc_free_t    dfree;
    sc_ccache_t  ccache;
    sc_xfer_t    xfer;
    u32          dmm_handle;
    u64          dma_phys;
    i64          fd_mem;
    i64          dma_map;
    u64          dma_maplen;
    volatile u8 *dma_buf;
    int          dmm_yielded;
};

static u32 ml_read_rec_status(void) {
    int ok = (H.base >= 0x10000ULL &&
              ml_prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) ? 1 : 0;
    u32 raw = ok ? *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF) : 1u;
    return ml_rec_status_or_fail_closed(ok, raw);
}

static int ml_parse_hex(const char **pp, u64 *out) {
    const char *p = *pp; u64 v = 0ULL; int n = 0;
    for (;; p++, n++) {
        char c = *p; u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4u) | d;
    }
    *pp = p; *out = v;
    return n;
}

static int ml_contains_cstr(const char *hay, u32 hlen, const char *ndl) {
    u32 nl = 0u; while (ndl[nl]) nl++;
    if (nl == 0u || nl > hlen) return 0;
    for (u32 i = 0u; i + nl <= hlen; i++) {
        u32 j = 0u;
        while (j < nl && hay[i + j] == ndl[j]) j++;
        if (j == nl) return 1;
    }
    return 0;
}

static u64 ml_find_sencore_base(void) {
    static const char s_maps[] = "/proc/self/maps";
    static const char s_sc[]   = "libsencore.so";
    i64 fd = ml_sc(56 /* openat */, -100, (i64)(u64)s_maps, 0, 0, 0, 0);
    if (fd < 0) return 0ULL;
    char buf[512], line[256];
    u32 lpos = 0u; u64 found = 0ULL;
    for (;;) {
        i64 n = ml_sc(63 /* read */, fd, (i64)(u64)buf, (i64)sizeof(buf), 0, 0, 0);
        if (n <= 0) break;
        for (i64 i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n') {
                line[lpos] = '\0';
                if (ml_contains_cstr(line, lpos, s_sc)) {
                    const char *p = line;
                    u64 lo = 0ULL, hi = 0ULL, foff = 0ULL;
                    if (ml_parse_hex(&p, &lo) && *p == '-') {
                        p++;
                        if (ml_parse_hex(&p, &hi)) {
                            while (*p == ' ') p++;
                            while (*p && *p != ' ') p++;
                            while (*p == ' ') p++;
                            if (ml_parse_hex(&p, &foff) && foff == 0ULL && lo >= 0x10000ULL) {
                                found = lo; break;
                            }
                        }
                    }
                }
                lpos = 0u;
            } else if (lpos + 1u < sizeof(line)) {
                line[lpos++] = c;
            }
        }
        if (found != 0ULL) break;
    }
    (void)ml_sc(57 /* close */, fd, 0, 0, 0, 0, 0);
    return found;
}

static u32 ml_cp_open(volatile struct ml_data *d, struct ml_cp_io *io) {
    static const char s_mem[] = "/dev/mem";
    ml_zero(io, (u32)sizeof(*io));
    io->fd_mem = -1;

    u64 sb = d->libsencore_base;
    if (sb < 0x10000ULL) {
        sb = ml_find_sencore_base();
        if (sb >= 0x10000ULL) d->libsencore_base = sb;
    }
    if (sb < 0x10000ULL ||
        !ml_prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) ||
        !ml_prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) ||
        !ml_prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) ||
        !ml_prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        return ML_ERR_NO_SENCORE;
    }
    io->alloc  = (sc_alloc_t)(sb + LIBSC_ALLOC);
    io->dfree  = (sc_free_t)(sb + LIBSC_FREE);
    io->ccache = (sc_ccache_t)(sb + LIBSC_CCACHE);
    io->xfer   = (sc_xfer_t)(sb + LIBSC_XFER);

    io->dmm_yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 handle = 0u;
    u64 phys = 0ULL;
    for (u32 r = 0u; r < 4u; r++) {
        phys = io->alloc(4096u, &handle);
        if (phys) break;
        ml_sleep_ms(10u);
    }
    if (!phys || (phys & 0x3FULL) || phys < ML_AP_RAM_LO || phys + 4096ULL > ML_AP_RAM_HI) {
        if (phys) (void)io->dfree(handle);
        if (io->dmm_yielded) { scope_dmm_yield_release((sdy_u64)H.base); io->dmm_yielded = 0; }
        return ML_ERR_DMA_FAIL;
    }

    i64 fd = ml_sc(56 /* openat */, -100, (i64)(u64)s_mem, 2L | 0x101000L /* O_RDWR|O_SYNC */, 0, 0, 0);
    if (fd < 0) {
        (void)io->dfree(handle);
        if (io->dmm_yielded) { scope_dmm_yield_release((sdy_u64)H.base); io->dmm_yielded = 0; }
        return ML_ERR_DMA_FAIL;
    }
    u64 lead   = phys & 0xFFFULL;
    u64 maplen = (lead + 4096ULL + 0xFFFULL) & ~0xFFFULL;
    i64 m = ml_sc(222 /* mmap */, 0, (i64)maplen, 3L /* PROT_RW */, 1L /* MAP_SHARED */, fd, (i64)(phys - lead));
    if ((m & 0xFFFL) != 0 || (u64)m >= 0xFFFFFFFFFFFFF000ULL) {
        (void)ml_sc(57 /* close */, fd, 0, 0, 0, 0, 0);
        (void)io->dfree(handle);
        if (io->dmm_yielded) { scope_dmm_yield_release((sdy_u64)H.base); io->dmm_yielded = 0; }
        return ML_ERR_DMA_FAIL;
    }
    io->dmm_handle = handle;
    io->dma_phys   = phys;
    io->fd_mem     = fd;
    io->dma_map    = m;
    io->dma_maplen = maplen;
    io->dma_buf    = (volatile u8 *)((u64)m + lead);
    return ML_OK;
}

static void ml_cp_close(struct ml_cp_io *io) {
    if (io->dma_map) {
        (void)ml_sc(215 /* munmap */, io->dma_map, (i64)io->dma_maplen, 0, 0, 0, 0);
        io->dma_map = 0;
    }
    if (io->fd_mem >= 0) {
        (void)ml_sc(57 /* close */, io->fd_mem, 0, 0, 0, 0, 0);
        io->fd_mem = -1;
    }
    if (io->dmm_handle && io->dfree) {
        (void)io->dfree(io->dmm_handle);
        io->dmm_handle = 0u;
    }
    if (io->dmm_yielded) {
        scope_dmm_yield_release((sdy_u64)H.base);
        io->dmm_yielded = 0;
    }
}

static int ml_cp_read_u16(struct ml_cp_io *io, u32 addr, u16 *out) {
    if ((addr & 1u) != 0u || addr < ML_CP_RAM_LO || addr + 2u > ML_CP_RAM_HI) return 0;
    u64 lo = (u64)addr & ~63ULL;
    u64 hi = ((u64)addr + 2ULL + 63ULL) & ~63ULL;
    u32 n  = (u32)(hi - lo);
    if (n > 128u) return 0;
    if (io->ccache(0, lo, n) != 0) return 0;
    if (io->xfer(0u, lo, io->dma_phys, n) != 0u) return 0;
    ML_DSB_SY();
    u32 off = (u32)((u64)addr - lo);
    *out = (u16)((u32)io->dma_buf[off] | ((u32)io->dma_buf[off + 1u] << 8u));
    return 1;
}

static int ml_cp_write_u16_fenced(volatile struct ml_data *d, struct ml_cp_io *io, u32 addr, u16 val) {
    if (!ml_eshut_write_allowed(addr, 2u)) {
        d->eshut_fence_rejects++;
        return 0;
    }
    u64 lo = (u64)addr & ~63ULL;
    u64 hi = ((u64)addr + 2ULL + 63ULL) & ~63ULL;
    u32 n  = (u32)(hi - lo);
    if (n != 64u) return 0;
    if (io->ccache(0, lo, 64u) != 0) return 0;
    if (io->xfer(0u, lo, io->dma_phys, 64u) != 0u) return 0;
    ML_DSB_SY();
    u32 off = (u32)((u64)addr - lo);
    io->dma_buf[off]      = (u8)(val & 0xFFu);
    io->dma_buf[off + 1u] = (u8)((val >> 8u) & 0xFFu);
    ML_DSB_SY();
    if (io->xfer(1u, io->dma_phys, lo, 64u) != 0u) return 0;
    if (io->ccache(1, lo, 64u) != 0) return 0;
    return 1;
}

static int ml_cp_read_eshut_snap(struct ml_cp_io *io, struct ml_eshut_snap *s) {
    return ml_cp_read_u16(io, ML_CP_ESHUT_BASE_VA,       &s->s_base)     &&
           ml_cp_read_u16(io, ML_CP_ESHUT_TVMAX_VA,      &s->s_tvmax)    &&
           ml_cp_read_u16(io, ML_CP_MECH_VAR_GUARD_VA,   &s->s_mech_var) &&
           ml_cp_read_u16(io, ML_CP_ESHUT_VAR_VA,        &s->s_var)      &&
           ml_cp_read_u16(io, ML_CP_MECH_TVMAX_GUARD_VA, &s->s_mech_max) &&
           ml_cp_read_u16(io, ML_CP_AE_FLOOR_GUARD_VA,   &s->s_ae_floor) &&
           ml_cp_read_u16(io, ML_CP_ESHUT_AE_VA,         &s->s_ae_max);
}

static u32 ml_eshut_apply(volatile struct ml_data *d) {
    if (!ml_eshut_exp_ns_safe_14b(ML_IMX710_12800_EXP_NS)) return ML_ERR_CP_GUARD;
    if (ml_read_rec_status() != 0u) {
        d->err = ML_ERR_REC_ACTIVE;
        ml_toast("E-SHUT BLOCKED: REC ACTIVE", UX_ACCENT_WARN, 2200u);
        return ML_ERR_REC_ACTIVE;
    }
    struct ml_cp_io io;
    u32 rc = ml_cp_open(d, &io);
    if (rc != ML_OK) {
        d->err = rc;
        ml_toast("E-SHUT: CP DMA UNAVAILABLE", UX_ACCENT_WARN, 2200u);
        return rc;
    }
    struct ml_eshut_snap before;
    if (!ml_cp_read_eshut_snap(&io, &before) || !ml_eshut_guards_ok(&before)) {
        d->eshut_guard_fails++;
        d->err = ML_ERR_CP_GUARD;
        ml_cp_close(&io);
        ml_toast("E-SHUT: CP GUARD MISMATCH", UX_ACCENT_WARN, 2200u);
        return ML_ERR_CP_GUARD;
    }
    if (!ml_eshut_is_armed(&before)) {
        int wok = ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_BASE_VA,  ML_TV_ESHUT_12800)     &&
                  ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_TVMAX_VA, ML_TV_ESHUT_12800)     &&
                  ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_VAR_VA,   ML_TV_ESHUT_VAR_12800) &&
                  ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_AE_VA,    ML_TV_ESHUT_12800);
        struct ml_eshut_snap after;
        if (!wok || !ml_cp_read_eshut_snap(&io, &after) || !ml_eshut_is_armed(&after)) {
            (void)ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_BASE_VA,  ML_TV_ESHUT_STOCK);
            (void)ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_TVMAX_VA, ML_TV_ESHUT_STOCK);
            (void)ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_VAR_VA,   ML_TV_ESHUT_VAR_STOCK);
            (void)ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_AE_VA,    ML_TV_ESHUT_STOCK);
            d->err = ML_ERR_CP_VERIFY;
            ml_cp_close(&io);
            ml_toast("E-SHUT: VERIFY FAILED", UX_ACCENT_WARN, 2200u);
            return ML_ERR_CP_VERIFY;
        }
    }
    ml_cp_close(&io);
    d->eshut_armed = 1u;
    d->eshut_applies++;
    d->err = ML_OK;
    ml_natv_pill_set("E-SHUT 1/12800", NATV_ACCENT_CYAN);
    ml_toast("E-SHUT 1/12800 * 14B SAFE", UX_ACCENT_CYAN, 2200u);
    return ML_OK;
}

static u32 ml_eshut_restore(volatile struct ml_data *d, u32 show_toast) {
    ml_natv_pill_clear();
    if (d->eshut_armed == 0u) return ML_OK;
    struct ml_cp_io io;
    u32 rc = ml_cp_open(d, &io);
    if (rc != ML_OK) {
        d->err = rc;
        return rc;
    }
    struct ml_eshut_snap cur;
    if (!ml_cp_read_eshut_snap(&io, &cur) || !ml_eshut_guards_ok(&cur)) {
        d->eshut_guard_fails++;
        d->err = ML_ERR_CP_GUARD;
        ml_cp_close(&io);
        return ML_ERR_CP_GUARD;
    }
    if (!ml_eshut_is_stock(&cur)) {
        int wok = ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_BASE_VA,  ML_TV_ESHUT_STOCK)     &&
                  ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_TVMAX_VA, ML_TV_ESHUT_STOCK)     &&
                  ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_VAR_VA,   ML_TV_ESHUT_VAR_STOCK) &&
                  ml_cp_write_u16_fenced(d, &io, ML_CP_ESHUT_AE_VA,    ML_TV_ESHUT_STOCK);
        struct ml_eshut_snap after;
        if (!wok || !ml_cp_read_eshut_snap(&io, &after) || !ml_eshut_is_stock(&after)) {
            d->err = ML_ERR_CP_VERIFY;
            ml_cp_close(&io);
            return ML_ERR_CP_VERIFY;
        }
    }
    ml_cp_close(&io);
    d->eshut_armed = 0u;
    d->eshut_restores++;
    d->err = ML_OK;
    if (show_toast) ml_toast("E-SHUT STOCK (1/8000)", UX_ACCENT_SLATE, 1800u);
    return ML_OK;
}

/* =========================================================================
 * Strict 0-NAND Ver. 2.01 libInfraFsys.so SD Card I/O (<= 3 FDs Hard Cap!)
 * POSIX fallback strictly ONLY when libInfraFsys.so is absent (host/QEMU),
 * using exact AArch64 O_DIRECTORY = 0x4000 (NEVER x86_64 O_DIRECTORY/O_DIRECT!).
 * ========================================================================= */
#define ML_AT_FDCWD       (-100L)
#define ML_NR_MKDIRAT     34L
#define ML_NR_UNLINKAT    35L
#define ML_NR_RENAMEAT    38L
#define ML_NR_OPENAT      56L
#define ML_NR_CLOSE       57L
#define ML_NR_GETDENTS64  61L
#define ML_NR_READ        63L
#define ML_NR_WRITE       64L
#define ML_NR_FSYNC       82L

#define ML_O_RDONLY       0x0000L
#define ML_O_WRONLY       0x0001L
#define ML_O_CREAT        0x0040L
#define ML_O_TRUNC        0x0200L
#define ML_O_DIRECTORY    0x4000L /* Exact Linux AArch64 ABI O_DIRECTORY! */
#define ML_O_WR_NEW       (ML_O_WRONLY | ML_O_CREAT | ML_O_TRUNC)

struct linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[1];
};

struct ml_sd_file {
    void *fh;
    int   fd;
    u8    is_fsys;
    u8    is_open;
};

static u32 ml_strlen(const char *s) {
    u32 n = 0u;
    while (s[n]) n++;
    return n;
}

static int ml_is_jpg_name(const char *nm) {
    u32 n = ml_strlen(nm);
    if (n < 5u) return 0;
    char a = nm[n - 4u], b = nm[n - 3u], c = nm[n - 2u], d = nm[n - 1u];
    return (a == '.') && ((b == 'J' || b == 'j') && (c == 'P' || c == 'p') && (d == 'G' || d == 'g'));
}

static int ml_str_cmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (int)(u8)*a - (int)(u8)*b;
}

__attribute__((noinline))
static void ml_join_path(char *dst, u32 cap, const char *a, const char *b) {
    u32 p = 0u;
    for (u32 i = 0u; a[i] && p + 2u < cap; i++) dst[p++] = a[i];
    if (p > 0u && dst[p - 1u] != '/' && p + 2u < cap) dst[p++] = '/';
    for (u32 i = 0u; b[i] && p + 1u < cap; i++) dst[p++] = b[i];
    dst[p] = '\0';
}

/* Guarded dlsym: verifies BOTH APPFW_DLSYM prologue AND APPFW_DLSYM_GOT >= 0x10000ULL! */
__attribute__((noinline))
static void *ml_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!ml_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static void *ml_plt_fallback(u64 plt_off, u64 got_off) {
    return fsys_cmn_plt_fallback(H.base, ml_cetus_ready(), plt_off, got_off);
}

__attribute__((noinline))
static void ml_fsys_init(volatile struct ml_data *d) {
    if (d->fsys_inited && d->fsys_avail) return;
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0"
        "Fsys_FindNext\0"       "Fsys_Open\0"           "Fsys_Close\0"
        "Fsys_Read\0"           "Fsys_Write\0"          "Fsys_Seek\0"
        "Fsys_Flush\0"          "Fsys_FlushVolume\0"    "Fsys_Mkdir\0"
        "Fsys_Rename\0"         "Fsys_Remove\0";
    static const u32 plt_offs[14] = {
        0u,
        (u32)FSYS_V201_PLT_GET_DRV,
        (u32)FSYS_V201_PLT_FIND_FIRST,
        (u32)FSYS_V201_PLT_FIND_NEXT,
        (u32)FSYS_V201_PLT_OPEN,
        (u32)FSYS_V201_PLT_CLOSE,
        (u32)FSYS_V201_PLT_READ,
        (u32)FSYS_V201_PLT_WRITE,
        (u32)FSYS_V201_PLT_SEEK,
        0u,
        0u,
        (u32)FSYS_V201_PLT_MKDIR,
        (u32)FSYS_V201_PLT_RENAME,
        (u32)FSYS_V201_PLT_REMOVE,
    };
    static const u32 got_offs[14] = {
        0u,
        (u32)FSYS_V201_GOT_GET_DRV,
        (u32)FSYS_V201_GOT_FIND_FIRST,
        (u32)FSYS_V201_GOT_FIND_NEXT,
        (u32)FSYS_V201_GOT_OPEN,
        (u32)FSYS_V201_GOT_CLOSE,
        (u32)FSYS_V201_GOT_READ,
        (u32)FSYS_V201_GOT_WRITE,
        (u32)FSYS_V201_GOT_SEEK,
        0u,
        0u,
        (u32)FSYS_V201_GOT_MKDIR,
        (u32)FSYS_V201_GOT_RENAME,
        (u32)FSYS_V201_GOT_REMOVE,
    };
    for (u32 i = 0u; i < 14u; i++) {
        void *fn = ml_safe_dlsym(ml_zstr_nth(syms_z, i));
        if (!fn && plt_offs[i] != 0u) fn = ml_plt_fallback((u64)plt_offs[i], (u64)got_offs[i]);
        d->fsys_fn[i] = fn;
    }
    d->fsys_avail = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                     d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[6] && d->fsys_fn[7] &&
                     d->fsys_fn[11] && d->fsys_fn[12]) ? 1u : 0u;
    if (d->fsys_avail) d->fsys_inited = 1u;
}

static int ml_fsys_probe_dcim_cb(char drv, void *ctx) {
    volatile struct ml_data *d = (volatile struct ml_data *)ctx;
    int (*ff)(const char *, u8, void *) = (int (*)(const char *, u8, void *))d->fsys_fn[2];
    if (!ff) return 0;
    u8 *fctx = (u8 *)d->dir_io.fsys_find_ctx;
    ml_zero(fctx, ML_FSYS_FIND_CTX_BYTES);
    char p[12];
    if (!fsys_cmn_build_path(p, sizeof(p), drv, "DCIM", (const char *)0)) return 0;
    if (ff(p, FSYS_CMN_ATTR_ALL, fctx) == 0 && (fctx[0x26u] & 0x10u) != 0u) return 1;
    ml_zero(fctx, ML_FSYS_FIND_CTX_BYTES);
    if (!fsys_cmn_build_path(p, sizeof(p), drv, "DCIM", "*")) return 0;
    return (ff(p, FSYS_CMN_ATTR_ALL, fctx) == 0) ? 1 : 0;
}

__attribute__((noinline))
static const char *ml_find_dcim_root(volatile struct ml_data *d) {
    ml_fsys_init(d);
    if (d->fsys_avail) {
        const volatile u8 *slots = ml_prologue_ok(H.base, FSYS_V201_GETTER_MEDIA_SLOTS, G_MEDIA_SLOTS, 5u)
                                 ? (const volatile u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF)
                                 : (const volatile u8 *)0;
        char drv = ml_resolve_sd_drive_3tier((ml_fsys_getdrv_fn_t)d->fsys_fn[1],
                                             (ml_fsys_getmnt_fn_t)d->fsys_fn[0],
                                             slots, ml_fsys_probe_dcim_cb, (void *)d);
        d->fsys_drv = (u32)(u8)drv;
        if (drv == '\0') return (const char *)0; /* FAIL CLOSED: 0 NAND, NEVER fallback to /mnt/sd*! */
        if (!fsys_cmn_build_path((char *)d->dcim_root_buf, sizeof(d->dcim_root_buf), drv, "DCIM", (const char *)0)) {
            return (const char *)0;
        }
        return (const char *)d->dcim_root_buf;
    }
    if (ml_cetus_ready()) return (const char *)0; /* Real camera without Fsys: fail closed! */
    /* POSIX fallback strictly ONLY when libInfraFsys.so absent (host/QEMU), using AArch64 O_DIRECTORY=0x4000! */
    static const char cands_z[] = "/mnt/sd/DCIM\0/mnt/sd0/DCIM\0/mnt/sd1/DCIM\0";
    for (u32 i = 0u; i < 3u; i++) {
        const char *c = ml_zstr_nth(cands_z, i);
        i64 fd = ml_sc(ML_NR_OPENAT, ML_AT_FDCWD, (i64)c, ML_O_RDONLY | ML_O_DIRECTORY, 0, 0, 0);
        if (fd >= 0) {
            (void)ml_sc(ML_NR_CLOSE, fd, 0, 0, 0, 0, 0);
            ml_copy((void *)d->dcim_root_buf, c, ml_strlen(c) + 1u);
            return (const char *)d->dcim_root_buf;
        }
    }
    return (const char *)0;
}

__attribute__((noinline))
static int ml_sd_open_ex(volatile struct ml_data *d, const char *path, struct ml_sd_file *out,
                         u32 fsys_fl, i64 posix_fl, i64 posix_mode) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= ML_MAX_OPEN_FDS) { d->err = ML_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, fsys_fl) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = ml_sc(ML_NR_OPENAT, ML_AT_FDCWD, (i64)path, posix_fl, posix_mode, 0, 0);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

__attribute__((noinline))
static void ml_sd_close(volatile struct ml_data *d, struct ml_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) (void)((int (*)(void *))d->fsys_fn[5])(f->fh);
    else            (void)ml_sc(ML_NR_CLOSE, f->fd, 0, 0, 0, 0, 0);
    f->fh = (void *)0; f->fd = -1; f->is_open = 0u;
    if (d->open_fds > 0u) __atomic_sub_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
}

static void ml_sd_mkdir(volatile struct ml_data *d, const char *dir_path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[11]) (void)((int (*)(const char *))d->fsys_fn[11])(dir_path);
    } else {
        (void)ml_sc(ML_NR_MKDIRAT, ML_AT_FDCWD, (i64)dir_path, 0755, 0, 0, 0);
    }
}

static void ml_sd_remove(volatile struct ml_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[13]) (void)((int (*)(const char *))d->fsys_fn[13])(path);
    } else {
        (void)ml_sc(ML_NR_UNLINKAT, ML_AT_FDCWD, (i64)path, 0, 0, 0, 0);
    }
}

static void ml_sd_flush(volatile struct ml_data *d, struct ml_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) { if (d->fsys_fn[9]) (void)((int (*)(void *))d->fsys_fn[9])(f->fh); }
    else            (void)ml_sc(ML_NR_FSYNC, f->fd, 0, 0, 0, 0, 0);
}

static void ml_sd_flush_vol(volatile struct ml_data *d, const char *dir_path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[10] && d->fsys_drv != 0u) (void)((int (*)(char))d->fsys_fn[10])((char)d->fsys_drv);
        return;
    }
    if (!dir_path) return;
    i64 dfd = ml_sc(ML_NR_OPENAT, ML_AT_FDCWD, (i64)dir_path, ML_O_RDONLY | ML_O_DIRECTORY, 0, 0, 0);
    if (dfd >= 0) {
        (void)ml_sc(ML_NR_FSYNC, dfd, 0, 0, 0, 0, 0);
        (void)ml_sc(ML_NR_CLOSE, dfd, 0, 0, 0, 0, 0);
    }
}

/* CRITICAL Ver. 2.01 contract: Fsys_Rename takes BASENAME ONLY as arg 2 & fails EEXIST if dst exists! */
static int ml_sd_rename_atomic(volatile struct ml_data *d, const char *tmp_full, const char *dst_full) {
    if (d->fsys_avail) {
        const char *base = ml_fsys_basename_only(dst_full);
        if (!base) return 0;
        ml_sd_remove(d, dst_full);
        return (((int (*)(const char *, const char *))d->fsys_fn[12])(tmp_full, base) == 0) ? 1 : 0;
    }
    return (ml_sc(ML_NR_RENAMEAT, ML_AT_FDCWD, (i64)tmp_full, ML_AT_FDCWD, (i64)dst_full, 0, 0) == 0) ? 1 : 0;
}

typedef void (*ml_dir_cb_t)(volatile struct ml_data *d, const char *name, u8 is_dir, void *ctx);

__attribute__((noinline))
static void ml_sd_foreach_dir(volatile struct ml_data *d, const char *dir_path, ml_dir_cb_t cb, void *ctx) {
    if (!dir_path || !cb) return;
    if (d->fsys_avail) {
        char pat[112];
        ml_join_path(pat, sizeof(pat), dir_path, "*");
        u8 *fctx = (u8 *)d->dir_io.fsys_find_ctx;
        ml_zero(fctx, ML_FSYS_FIND_CTX_BYTES);
        if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, FSYS_CMN_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 4096u; g++) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                if (nm && nm[0] != '\0') cb(d, nm, is_dir, ctx);
                if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
            }
        }
        return;
    }
    i64 fd = ml_sc(ML_NR_OPENAT, ML_AT_FDCWD, (i64)dir_path, ML_O_RDONLY | ML_O_DIRECTORY, 0, 0, 0);
    if (fd < 0) return;
    for (;;) {
        i64 nr = ml_sc(ML_NR_GETDENTS64, fd, (i64)d->dir_io.dirent_buf, 4096, 0, 0, 0);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct linux_dirent64 *de = (const struct linux_dirent64 *)((const u8 *)d->dir_io.dirent_buf + pos);
            cb(d, de->d_name, (de->d_type == 4u) ? 1u : 0u, ctx);
            if (de->d_reclen == 0u) break;
            pos += de->d_reclen;
        }
    }
    (void)ml_sc(ML_NR_CLOSE, fd, 0, 0, 0, 0, 0);
}

static void ml_cb_scan_motn(volatile struct ml_data *d, const char *nm, u8 is_dir, void *ctx) {
    (void)is_dir; (void)ctx;
    u32 v = 0u;
    if (ml_parse_motn_seq(nm, &v) && v > d->out_seq) d->out_seq = v;
}

static void ml_init_seq_from_sd(volatile struct ml_data *d, const char *dcim_root) {
    if (!dcim_root || d->seq_scanned != 0u) return;
    char out_dir[96];
    ml_join_path(out_dir, sizeof(out_dir), dcim_root, ML_OUT_DIR_NAME);
    ml_sd_foreach_dir(d, out_dir, ml_cb_scan_motn, (void *)0);
    d->seq_scanned = 1u;
}

struct ml_best_sub_ctx { char best_sub[32]; };
static void ml_cb_pick_best_sub(volatile struct ml_data *d, const char *nm, u8 is_dir, void *ctx) {
    (void)d; (void)is_dir;
    struct ml_best_sub_ctx *c = (struct ml_best_sub_ctx *)ctx;
    if (ml_is_excluded_dcim_dir(nm)) return;
    if (c->best_sub[0] == '\0' || ml_str_cmp(nm, c->best_sub) > 0) {
        u32 k = 0u;
        while (nm[k] && k < 31u) { c->best_sub[k] = nm[k]; k++; }
        c->best_sub[k] = '\0';
    }
}

struct ml_jpg_scan_ctx { const char *sub_path; u32 max_n; u32 cnt; };
static void ml_cb_collect_jpg(volatile struct ml_data *d, const char *nm, u8 is_dir, void *ctx) {
    struct ml_jpg_scan_ctx *c = (struct ml_jpg_scan_ctx *)ctx;
    if (is_dir || !ml_is_jpg_name(nm)) return;
    char full[128];
    ml_join_path(full, 128u, c->sub_path, nm);
    if (c->cnt < c->max_n) {
        ml_copy((void *)d->scan_paths[c->cnt], full, 128u);
        c->cnt++;
    } else {
        u32 min_i = 0u;
        for (u32 i = 1u; i < c->cnt; i++) {
            if (ml_str_cmp((const char *)d->scan_paths[i], (const char *)d->scan_paths[min_i]) < 0) min_i = i;
        }
        if (ml_str_cmp(full, (const char *)d->scan_paths[min_i]) > 0) {
            ml_copy((void *)d->scan_paths[min_i], full, 128u);
        }
    }
}

/* Scan the newest N .JPG files from <dcim>/<folder>/ (excluding 102MOTN!), read-only! */
static u32 ml_scan_latest_dcim_jpegs(volatile struct ml_data *d, const char *dcim_root, u32 max_n) {
    if (!dcim_root || max_n == 0u) return 0u;
    if (max_n > ML_MAX_FRAMES) max_n = ML_MAX_FRAMES;

    struct ml_best_sub_ctx bctx;
    bctx.best_sub[0] = '\0';
    ml_sd_foreach_dir(d, dcim_root, ml_cb_pick_best_sub, &bctx);
    if (bctx.best_sub[0] == '\0') return 0u;

    char sub_path[96];
    ml_join_path(sub_path, 96u, dcim_root, bctx.best_sub);
    struct ml_jpg_scan_ctx jctx = { sub_path, max_n, 0u };
    ml_sd_foreach_dir(d, sub_path, ml_cb_collect_jpg, &jctx);
    return jctx.cnt;
}

__attribute__((noinline))
static u32 ml_read_file_into(volatile struct ml_data *d, const char *path, u8 *buf, u32 cap) {
    struct ml_sd_file sf;
    if (!ml_sd_open_ex(d, path, &sf, FSYS_CMN_O_RDONLY, ML_O_RDONLY, 0)) return 0u;
    u32 tot = 0u;
    while (tot < cap) {
        u32 rem = cap - tot;
        if (sf.is_fsys) {
            int chunk = (rem > ML_FSYS_CHUNK_MAX) ? (int)ML_FSYS_CHUNK_MAX : (int)rem;
            int r = ((int (*)(void *, void *, int))d->fsys_fn[6])(sf.fh, buf + tot, chunk);
            if (r <= 0) break;
            tot += (u32)r;
        } else {
            i64 r = ml_sc(ML_NR_READ, sf.fd, (i64)(buf + tot), (i64)rem, 0, 0, 0);
            if (r <= 0) break;
            tot += (u32)r;
        }
    }
    ml_sd_close(d, &sf);
    return tot;
}

__attribute__((noinline))
static int ml_write_motn_jpeg(volatile struct ml_data *d, const char *dcim_root, const u8 *buf, u32 len) {
    char out_dir[96];
    ml_join_path(out_dir, 96u, dcim_root, ML_OUT_DIR_NAME);
    ml_sd_mkdir(d, dcim_root);
    ml_sd_mkdir(d, out_dir);

    d->out_seq++;
    u32 seq = d->out_seq % 10000u;
    char fname[16], tname[16];
    fname[0] = 'M'; fname[1] = 'O'; fname[2] = 'T'; fname[3] = 'N';
    fname[4] = (char)('0' + ((seq / 1000u) % 10u));
    fname[5] = (char)('0' + ((seq / 100u)  % 10u));
    fname[6] = (char)('0' + ((seq / 10u)   % 10u));
    fname[7] = (char)('0' + (seq % 10u));
    fname[8] = '.'; fname[9] = 'J'; fname[10] = 'P'; fname[11] = 'G'; fname[12] = '\0';

    ml_copy(tname, fname, 13u);
    tname[9] = 'T'; tname[10] = 'M'; tname[11] = 'P';

    char fpath[128], tpath[128];
    ml_join_path(fpath, 128u, out_dir, fname);
    ml_join_path(tpath, 128u, out_dir, tname);

    struct ml_sd_file sf;
    if (!ml_sd_open_ex(d, tpath, &sf, FSYS_CMN_O_WR_NEW, ML_O_WR_NEW, 0644)) return 0;
    u32 off = 0u;
    int ok = 1;
    while (off < len) {
        u32 rem = len - off;
        if (sf.is_fsys) {
            int chunk = (rem > ML_FSYS_CHUNK_MAX) ? (int)ML_FSYS_CHUNK_MAX : (int)rem;
            int w = ((int (*)(void *, const void *, int))d->fsys_fn[7])(sf.fh, buf + off, chunk);
            if (w <= 0) { ok = 0; break; }
            off += (u32)w;
        } else {
            i64 w = ml_sc(ML_NR_WRITE, sf.fd, (i64)(buf + off), (i64)rem, 0, 0, 0);
            if (w <= 0) { ok = 0; break; }
            off += (u32)w;
        }
    }
    if (ok) ml_sd_flush(d, &sf);
    ml_sd_close(d, &sf);
    if (ok) {
        if (!ml_sd_rename_atomic(d, tpath, fpath)) {
            ml_sd_remove(d, tpath);
            ok = 0;
        } else {
            ml_sd_flush_vol(d, out_dir);
            ml_copy((void *)d->last_out_path, fpath, 128u);
            d->last_out_bytes = len;
        }
    } else {
        ml_sd_remove(d, tpath);
    }
    return ok;
}

/* =========================================================================
 * Worker Job Runners (Smooth Reflection, Holy-Grail, Focus Hypertimelapse)
 * ========================================================================= */
static void ml_run_smooth_reflection(volatile struct ml_data *d, u32 n_frames) {
    if (!ml_wait_for_shooting_screen(d)) {
        d->smooth_abort++;
        return;
    }
    ml_save_stock_hw(d);
    (void)ml_ipc_shutter_type(d, 2u /* Silent E-Shutter via PID 0x40CE! */);
    d->hud.active = 1u; d->hud.mode = d->active_mode;
    d->hud.done_frames = 0u; d->hud.total_frames = n_frames;
    ml_toast("Motion Lab: Smooth Refl Burst", UX_ACCENT_CYAN, 1800u);

    /* 1. Trigger N Silent E-Shutter frames (auto-cancels cleanly if user opens Menu!) */
    u32 cap_ok = 0u;
    for (u32 f = 0u; f < n_frames; f++) {
        if (d->cancel_req || d->shutdown) break;
        if (!ml_is_shooting_screen()) {
            d->hud.last_err = ML_ERR_CANCELLED;
            __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
            ml_toast("Motion Lab: Menu Opened - Cancelled", UX_ACCENT_WARN, 2200u);
            break;
        }
        i32 tc = ml_read_temp_c();
        d->hud.temp_c = tc;
        if (tc >= ML_TEMP_ABORT_C) { d->hud.last_err = ML_ERR_THERMAL_ABORT; break; }
        if (ml_ipc_capture_once(d)) cap_ok++;
        d->hud.done_frames = f + 1u;
        for (u32 w = 0u; w < 120u && !d->cancel_req && !d->shutdown; w += 40u) {
            if (!ml_is_shooting_screen()) {
                d->hud.last_err = ML_ERR_CANCELLED;
                __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
                ml_toast("Motion Lab: Menu Opened - Cancelled", UX_ACCENT_WARN, 2200u);
                break;
            }
            ml_sleep_ms(40u);
        }
    }

    /* 2. Scan captured JPEGs via 0-NAND libInfraFsys.so (read-only!) & NEON-stack in anonymous mmap scratch */
    if (!d->cancel_req && !d->shutdown && cap_ok > 0u) {
        const char *dcim = ml_find_dcim_root(d);
        if (!dcim) {
            d->err = ML_ERR_NO_SD;
            d->hud.last_err = ML_ERR_NO_SD;
            d->smooth_abort++;
            ml_toast("Motion Lab: No SD Card", UX_ACCENT_WARN, 2000u);
        } else {
            ml_init_seq_from_sd(d, dcim);
            u32 found = ml_scan_latest_dcim_jpegs(d, dcim, n_frames);
            if (found > 0u) {
                const u64 io_cap = 16ULL * 1024ULL * 1024ULL;
                u8 *io_buf = (u8 *)ml_anon_mmap(d, io_cap);
                if (io_buf) {
                    u32 first_len = ml_read_file_into(d, (const char *)d->scan_paths[0], io_buf, (u32)io_cap);
                    if (first_len > 0u && ml_jpeg_parse_header((struct ml_jpeg_dec *)&d->ws.dec, io_buf, first_len) == ML_OK) {
                        u32 w = d->ws.dec.width, h = d->ws.dec.height;
                        u64 ws_sz = ml_stack_ws_bytes(w, h);
                        void *ws_mem = ml_anon_mmap(d, ws_sz);
                        if (ws_mem) {
                            if (ml_stack_ws_init((struct ml_stack_ws *)&d->ws, ws_mem, ws_sz, w, h, found) == ML_OK) {
                                (void)ml_stack_add_jpeg((struct ml_stack_ws *)&d->ws, io_buf, first_len);
                                for (u32 i = 1u; i < found && !d->cancel_req && !d->shutdown; i++) {
                                    u32 fl = ml_read_file_into(d, (const char *)d->scan_paths[i], io_buf, (u32)io_cap);
                                    if (fl > 0u) (void)ml_stack_add_jpeg((struct ml_stack_ws *)&d->ws, io_buf, fl);
                                }
                                u32 out_len = 0u;
                                if (!d->cancel_req && !d->shutdown &&
                                    ml_stack_finish_jpeg((struct ml_stack_ws *)&d->ws, 92u, io_buf, (u32)io_cap, &out_len) == ML_OK) {
                                    if (ml_write_motn_jpeg(d, dcim, io_buf, out_len)) {
                                        d->smooth_done++;
                                        ml_toast("Motion Lab: 102MOTN Saved", UX_ACCENT_TEAL, 2000u);
                                    }
                                }
                            }
                            /* ALWAYS unmap scratch on finish (0 leak!) */
                            ml_anon_munmap(d, ws_mem, ws_sz);
                        }
                    }
                    ml_anon_munmap(d, io_buf, io_cap);
                }
            }
        }
    } else {
        d->smooth_abort++;
    }

    ml_restore_stock_hw(d);
    d->hud.active = 0u;
}

static void ml_run_holygrail(volatile struct ml_data *d, u32 is_sunrise) {
    if (!ml_wait_for_shooting_screen(d)) return;
    ml_save_stock_hw(d);
    (void)ml_ipc_shutter_type(d, 2u /* Silent E-Shutter */);
    u32 exp_mode = ml_read_u32_getter(APPFW_EXP_MODE_FN, G_EXP_MODE, APPFW_EXP_MODE_OFF, 3u);
    u32 sn = 1u, sd = 30u;
    ml_read_shutter_frac(&sn, &sd);
    ml_hg_init((struct ml_hg_sm *)&d->hg, is_sunrise, exp_mode,
               d->saved.orig_ev_idx, d->saved.orig_iso_idx, sn, sd);

    d->hud.active = 1u; d->hud.mode = d->active_mode;
    d->hud.done_frames = 0u; d->hud.total_frames = 240u;
    ml_toast(is_sunrise ? "Holy-Grail Sunrise Armed" : "Holy-Grail Sunset Armed", UX_ACCENT_GOLD, 1800u);

    u16 hist[128];
    while (d->hg.active && !d->cancel_req && !d->shutdown && d->hg.frame_idx < 240u) {
        if (!ml_is_shooting_screen()) {
            d->hud.last_err = ML_ERR_CANCELLED;
            __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
            ml_toast("Motion Lab: Menu Opened - Cancelled", UX_ACCENT_WARN, 2200u);
            break;
        }
        (void)ml_ipc_capture_once(d);
        ml_read_hwhist(hist);
        i32 tc = ml_read_temp_c();
        struct ml_hg_action act;
        ml_hg_step((struct ml_hg_sm *)&d->hg, hist, tc, &act);

        d->hud.done_frames  = d->hg.frame_idx;
        d->hud.bulb_sec     = d->hg.bulb_sec;
        d->hud.temp_c       = tc;
        d->hud.ev_shift_mev = d->hg.filt_err_mev;
        d->hud.thermal_warn = act.thermal_throttled;

        if (act.thermal_abort) {
            d->hud.last_err = ML_ERR_THERMAL_ABORT;
            ml_toast("Motion Lab: >=55C Thermal Abort", UX_ACCENT_WARN, 3000u);
            break;
        }
        if (act.kind == ML_HG_ACT_EV_STEP)           { (void)ml_ipc_ev_comp(d, act.new_ev_idx); d->hg_steps++; }
        else if (act.kind == ML_HG_ACT_SHUTTER_STEP) { (void)ml_ipc_shutter_drive(d, 1u, (act.delta_step < 0) ? 1u : 0u); d->hg_steps++; }
        else if (act.kind == ML_HG_ACT_ISO_STEP)     { (void)ml_ipc_iso(d, act.new_iso_idx); d->hg_steps++; }
        else if (act.kind == ML_HG_ACT_BULB_SET)     { (void)ml_ipc_bulb(d, 1u, act.bulb_sec); d->hg_steps++; d->hg_bulb_cnt++; }
        else if (act.kind == ML_HG_ACT_BULB_DISARM)  { (void)ml_ipc_bulb(d, 0u, 0u); d->hg_steps++; }

        /* Interruptible interval wait (auto-cancels cleanly if user opens Menu!) */
        for (u32 elapsed = 0u; elapsed < act.interval_ms && !d->cancel_req && !d->shutdown; elapsed += ML_TICK_MS) {
            if (!ml_is_shooting_screen()) {
                d->hud.last_err = ML_ERR_CANCELLED;
                __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
                ml_toast("Motion Lab: Menu Opened - Cancelled", UX_ACCENT_WARN, 2200u);
                break;
            }
            ml_sleep_ms(ML_TICK_MS);
        }
    }

    ml_restore_stock_hw(d);
    d->hud.active = 0u;
}

static void ml_run_focus_hypertl(volatile struct ml_data *d) {
    if (!ml_wait_for_shooting_screen(d)) return;
    ml_save_stock_hw(d);
    (void)ml_ipc_shutter_type(d, 2u /* Silent E-Shutter */);
    (void)ml_ipc_focus_mode(d, 6u /* MF */);
    u32 lid = ml_ipc_lens_id(d);
    ml_htl_init((struct ml_htl_sm *)&d->htl, 24u, 2000u, 0u /* Far */, 4u, lid);
    d->hud.active = 1u; d->hud.mode = ML_MODE_FOCUS_HYPERTL;
    d->hud.done_frames = 0u; d->hud.total_frames = 24u;
    ml_toast("Focus Hypertimelapse Armed", UX_ACCENT_CYAN, 1800u);

    while (d->htl.active && !d->cancel_req && !d->shutdown) {
        if (!ml_is_shooting_screen()) {
            d->hud.last_err = ML_ERR_CANCELLED;
            __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
            ml_toast("Motion Lab: Menu Opened - Cancelled", UX_ACCENT_WARN, 2200u);
            break;
        }
        (void)ml_ipc_capture_once(d);
        u32 cur_lid = ml_ipc_lens_id(d);
        i32 tc = ml_read_temp_c();
        u32 iv_ms = 2000u;
        u32 rc = ml_htl_should_step((struct ml_htl_sm *)&d->htl, cur_lid, tc, &iv_ms);
        d->hud.done_frames = d->htl.frame_idx;
        d->hud.temp_c = tc;
        if (rc != ML_OK) { d->hud.last_err = rc; break; }
        if (d->htl.active) {
            (void)ml_ipc_mf_step(d, d->htl.focus_dir, d->htl.focus_step_units);
            d->htl.steps_issued++;
        }
        for (u32 e = 0u; e < iv_ms && !d->cancel_req && !d->shutdown; e += ML_TICK_MS) {
            if (!ml_is_shooting_screen()) {
                d->hud.last_err = ML_ERR_CANCELLED;
                __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
                ml_toast("Motion Lab: Menu Opened - Cancelled", UX_ACCENT_WARN, 2200u);
                break;
            }
            ml_sleep_ms(ML_TICK_MS);
        }
    }
    if (!d->cancel_req && !d->shutdown && d->hud.last_err == ML_OK) {
        d->htl_done++;
        ml_toast("Focus HyperTL Complete", UX_ACCENT_TEAL, 1800u);
    }
    ml_restore_stock_hw(d);
    d->hud.active = 0u;
}

__attribute__((noinline))
void *motion_worker_main(void *arg) {
    (void)arg;
    volatile struct ml_data *d = DATA();
    __atomic_store_n(&d->worker_state, ML_WORKER_RUNNING, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        if (__atomic_exchange_n(&d->eshut_restore_req, 0u, __ATOMIC_ACQ_REL) != 0u) {
            (void)ml_eshut_restore(d, 1u);
            if (d->active_mode == ML_MODE_ESHUT_12800 && d->eshut_armed == 0u) {
                d->active_mode = ML_MODE_OFF_RESTORE;
            }
        }
        u32 req = __atomic_exchange_n(&d->pending_mode, 0u, __ATOMIC_ACQ_REL);
        if (req == 0u) {
            ml_sleep_ms(ML_TICK_MS);
            continue;
        }
        __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
        d->active_mode = req;
        if (req == ML_MODE_SMOOTH_8F)          ml_run_smooth_reflection(d, 8u);
        else if (req == ML_MODE_SMOOTH_16F)    ml_run_smooth_reflection(d, 16u);
        else if (req == ML_MODE_ESHUT_12800) {
            if (ml_eshut_apply(d) == ML_OK) continue;
            d->last = ML_MODE_OFF_RESTORE;
        }
        else if (req == ML_MODE_HG_SUNSET)     ml_run_holygrail(d, 0u);
        else if (req == ML_MODE_HG_SUNRISE)    ml_run_holygrail(d, 1u);
        else if (req == ML_MODE_FOCUS_HYPERTL) ml_run_focus_hypertl(d);
        d->active_mode = d->eshut_armed ? ML_MODE_ESHUT_12800 : ML_MODE_OFF_RESTORE;
    }
    ml_restore_stock_hw(d);
    (void)ml_eshut_restore(d, 0u);
    ml_natv_pill_clear();
    d->active_mode = ML_MODE_OFF_RESTORE;
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, ML_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

static void ml_ensure_worker(volatile struct ml_data *d) {
    if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != ML_WORKER_STOPPED) return;
    u32 exp = ML_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, ML_WORKER_STARTING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (H.base < 0x10000ULL || H.e_worker == 0u) {
        __atomic_store_n(&d->worker_state, ML_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_attr_init_t    fn_init = (pt_attr_init_t)dl((void *)0, s_ainit);
    pt_attr_setint_t  fn_det  = (pt_attr_setint_t)dl((void *)0, s_adet);
    pt_attr_destroy_t fn_dest = (pt_attr_destroy_t)dl((void *)0, s_adest);
    pt_create_t       fn_cr   = (pt_create_t)dl((void *)0, s_pcr);
    if (!fn_cr) {
        __atomic_store_n(&d->worker_state, ML_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    ml_zero(attr, (u32)sizeof(attr));
    if (fn_init) (void)fn_init(attr);
    if (fn_det)  (void)fn_det(attr, 1 /* PTHREAD_CREATE_DETACHED */);
    u64 tid = 0ULL;
    u64 entry = (u64)(const void *)&H + (u64)H.e_worker;
    int rc = fn_cr(&tid, fn_init ? (const void *)attr : (const void *)0, (void *(*)(void *))entry, (void *)0);
    if (fn_dest) (void)fn_dest(attr);
    if (rc != 0) __atomic_store_n(&d->worker_state, ML_WORKER_STOPPED, __ATOMIC_RELEASE);
    else d->worker_spawns++;
}

/* =========================================================================
 * Runtime Menu Label Seeder (libObj.so mktext + /proc/self/mem RELRO write)
 * ========================================================================= */
__attribute__((noinline))
static u32 ml_seed_labels(volatile struct ml_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 fn_inst = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    u64 obj_base = fn_inst - LIBOBJ_INST;
    if (!fn_inst || (obj_base & 0xFFFULL)) return 2u;
    if (!ml_prologue_ok(obj_base, LIBOBJ_INST, G_INST, 7u) ||
        !ml_prologue_ok(obj_base, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(obj_base + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = obj_base;

    for (u32 i = 0u; i < ML_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + ML_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + ML_LABELS[i].va_b);
        if ((cur_a != ML_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != ML_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(obj_base + LIBOBJ_MKTEXT);
    u32 ids[ML_NLABELS];
    for (u32 i = 0u; i < ML_NLABELS; i++) {
        int id = mk((void *)table, ML_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = ml_sc(56 /* openat */, -100, (i64)s_pm, 2 /* O_RDWR */, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < ML_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (ml_sc(68 /* pwrite64 */, fd, (i64)&v, 4, (i64)(H.base + ML_LABELS[i].va_a), 0, 0) != 4 ||
            ml_sc(68 /* pwrite64 */, fd, (i64)&v, 4, (i64)(H.base + ML_LABELS[i].va_b), 0, 0) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)ml_sc(57 /* close */, fd, 0, 0, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void ml_ensure_labels(volatile struct ml_data *d) {
    if (!__atomic_load_n(&d->inited, __ATOMIC_ACQUIRE)) {
        u32 z = 0u;
        if (__atomic_compare_exchange_n(&d->inited, &z, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->last = 0u;
            d->staged = 0u;
        }
    }
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 z = 0u;
    if (__atomic_compare_exchange_n(&d->label, &z, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = ml_seed_labels(d);
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (Ver. 2.01 ABI: avail @ +0x40 returns 0 = ON)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 motion_avail(void) {
    volatile struct ml_data *d = DATA();
    ml_ensure_labels(d);
    return 0u; /* Sony inhibit convention: 0 = ENABLED / AVAILABLE */
}

__attribute__((noinline))
u32 motion_cond(void) {
    volatile struct ml_data *d = DATA();
    ml_ensure_labels(d);
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((noinline))
u32 motion_get(void) {
    volatile struct ml_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= ML_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < ML_NROWS) ? last : 0u;
}

__attribute__((noinline))
void motion_set(u32 raw_val) {
    volatile struct ml_data *d = DATA();
    ml_ensure_labels(d);
    if (raw_val < ML_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((noinline))
u32 motion_commit(u32 alias) {
    volatile struct ml_data *d = DATA();
    ml_ensure_labels(d);
    d->commits++;
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = (st >= 1u && st <= ML_NROWS) ? (st - 1u) : d->last;
    for (u32 i = 0u; i < ML_NROWS; i++) {
        if (ML_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= ML_NROWS) idx = 0u;
    d->last = idx;

    if (idx == ML_MODE_OFF_RESTORE) {
        __atomic_store_n(&d->pending_mode, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        ml_natv_pill_clear();
        if (d->eshut_armed != 0u) {
            __atomic_store_n(&d->eshut_restore_req, 1u, __ATOMIC_RELEASE);
            ml_ensure_worker(d);
        } else {
            ml_toast("Motion Lab: Aborted & Stock Restored", UX_ACCENT_SLATE, 1800u);
        }
    } else if (idx == ML_MODE_ESHUT_12800) {
        __atomic_store_n(&d->eshut_restore_req, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_mode, idx, __ATOMIC_RELEASE);
        if (ml_cetus_ready()) ml_ensure_worker(d);
    } else if (ml_cetus_ready()) {
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_mode, idx, __ATOMIC_RELEASE);
        ml_ensure_worker(d);
    } else {
        /* Safe headless / pre-Cetus mode: record requested mode without invoking unmapped IPCs */
        __atomic_store_n(&d->pending_mode, idx, __ATOMIC_RELEASE);
    }
    return 1u; /* Sony Ver. 2.01 commit convention: non-zero = accepted */
}

/* 0-Cave Peer OffBitmap HUD Hook (hdr.e_hook @ +0x34, 6-arg peer ABI) */
__attribute__((noinline))
u32 motion_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)fmt; (void)sm;
    volatile struct ml_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    if (!d->hud.active) return 0u;
    if (!dst_virt) return 1u; /* Lock-free active probe */
    if (bmp_w < 160u || bmp_h < 64u) return 0u;
    u16 *fb = (u16 *)dst_virt;
    u32 x0 = 16u, y0 = 16u, pw = 120u, ph = 10u;
    u16 col = d->hud.thermal_warn ? 0xFF44u : 0xF3BCu;
    u32 fill = (d->hud.total_frames > 0u) ? ((d->hud.done_frames * pw) / d->hud.total_frames) : pw;
    if (fill > pw) fill = pw;
    for (u32 dy = 0u; dy < ph && (y0 + dy) < bmp_h; dy++) {
        u16 *row = fb + (y0 + dy) * rowpx + x0;
        for (u32 dx = 0u; dx < pw && (x0 + dx) < bmp_w; dx++) {
            row[dx] = (dx < fill) ? col : 0xA222u;
        }
    }
    d->hud_renders++;
    return 1u;
}
