/*
 * focus_hold_block.c -- Wave 33: Native Ver. 2.01 Focus-Hold Pro Module
 *                       (`focus_hold_c2_v1`, Levels 36/37/38, 0 B RX cave, 0 NVRAM)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) -- ARMv8.0-A Cortex-A53
 *
 * Clean-room native Ver. 2.01 implementation combining:
 *   1. Occlusion-resistant anti-distractor AF tracking hold inspired by
 *      `z6ii-focus-hold` using LIVE Ver. 2.01 `frame_info_holder` bounding boxes
 *      (`appFw:0x035A60CC / 0x035A7088 -> 0x0955D6E0`, `trk_ring` 5x32 B &
 *      `face_ring` 50x32 B, synchronized via `pthread_mutex_trylock(mgr + 0x18)`),
 *      genuine dual-read snapshot into `primary` & `shadow` for `fh_agree()`,
 *      physical S1/AF-ON/Lens-FH polling via `libObj.so` `InfraInput` (`0x002EB6F8`),
 *      live CP AF/Eye-AF lock (`0x07E65760`/`0x07E657B0`) + AF tracking status
 *      (`0x07E668E8`/`0x07E81F98`), and foreground lens encoder depth-snap rejection
 *      (`0x0287A8B8 -> 0x07E829D8`).
 *   2. Native Sony Focus-Hold / AF-Lock Latch ergonomics via Ver. 2.01 mutex-wrapped
 *      `PID_SET_FOCUS_HOLD_MODE` (`0x406F`, `appFw.so:0x034CC508 -> 0x03543E38`)
 *      with Sony's monotonic Cetus `sub_id` (`appFw.so:0x0352D794()`, identical
 *      to `PID 0x406F` ctor `0x03109E34`) and state getter `0x0285C460 -> 0x07E55CA0`.
 *
 * Exclusive Ver. 2.01 Resource Allocation:
 *   - Donor Leaf : `0x05AE95C0` (`didx=0x0268`, `grp=607 < 1425`, `sid=0x06D7`,
 *     sole parent `0x05AC1E98` `vis4c=0, vis4e=0`, `in_tab=0`, 6 native rows
 *     `0x05AA4C48..0x05AA4FE0` aliases `2632..2637`).
 *   - Safety     : 0 B AP RX cave, 0 B CP RX cave, 0 NVRAM, 0 NAND, 0 FP/SIMD regs,
 *     0 ADRP, 0 ARMv8.1 LSE, lock-free `fh_get()`, guaranteed L38 Focus-Hold release!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "focus_hold_core.h"

typedef fh_u8  u8;
typedef fh_u16 u16;
typedef fh_u32 u32;
typedef fh_i32 i32;
typedef fh_u64 u64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef int   (*pt_mtx_op_t)(void *mtx);
typedef u32   (*cetus_sub_id_t)(void);

/* Ver. 2.01 PID 0x406F ABI (`appFw.so:0x034CC508 -> 0x03543E38`) */
struct fh_pid406f_in {
    u32 sub_id; /* +0x00: monotonic Cetus req_id from `0x0352D794()` */
    u32 mode;   /* +0x04: 0=OFF, 1=ON */
};
_Static_assert(sizeof(struct fh_pid406f_in) == 8u, "fh_pid406f_in size");

typedef void (*pid406f_t)(const struct fh_pid406f_in *in, u32 *out_err);

/* Verified Ver. 2.01 Cetus Focus-Drive IPC ABIs (identical to focus_rack_c2_v1, 0 NVRAM!) */
struct fh_pid414d_out {
    u32 err;
    u32 zoom_pos;
    u32 internal_focus_pos;
    u32 lens_id;
};
struct fh_pid4023_in {
    u32 seq_hdr;
    u32 focus_mode; /* 0=AF-S, 1=AF-A, 2=AF-C, 4=DMF, 6=MF (volatile RAM ONLY!) */
    u32 arg2, arg3, arg4;
};
struct fh_pid4020_in {
    u32 seq_hdr;
    u32 dir;  /* 0=Far (wire 2), 1=Near (wire 1) */
    u32 step; /* 1..48 */
};
typedef void (*pid414d_t)(const u32 *seq_in, struct fh_pid414d_out *out);
typedef void (*pid4023_t)(const struct fh_pid4023_in *in, u32 *out_err);
typedef void (*pid4020_t)(const struct fh_pid4020_in *in, u32 *out_err);
typedef void (*fh_cetus_tx_t)(u32 ch, const void *tx_pkt, u64 tx_len,
                              u32 rx_pid, void *rx_buf, u64 rx_len);
#define FH_CETUS_CH_MAIN 0x90030001u

struct fh_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[28];
};

#include "focus_hold_pool.h"
#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define UX_SRC_FOCUS_HOLD   36u
#define FH_TOAST_STD_MS     1500u
#define FH_TOAST_HOLD_MS    1000u
#define FH_TOAST_WARN_MS    2500u

#define FH_NR_OPENAT        56L
#define FH_NR_CLOSE         57L
#define FH_NR_READ          63L
#define FH_NR_PWRITE64      68L
#define FH_NR_NANOSLEEP     101L
#define FH_NR_CLOCK_GETTIME 113L
#define FH_AT_FDCWD         (-100L)
#define FH_O_RDONLY         0L
#define FH_O_RDWR           2L

/* 64-byte RX block header at +0x00 (reclaim_pb_loader.c +0x34 = e_putback) */
struct fh_hdr {
    u32 magic;      /* +0x00: 'FHLD' (0x444C4846) */
    u32 ver;        /* +0x04: 1 */
    u64 base;       /* +0x08: appFw.so load base */
    u64 data;       /* +0x10: 4096 B RW data page */
    u32 e_avail;    /* +0x18 */
    u32 e_get;      /* +0x1c */
    u32 e_set;      /* +0x20 */
    u32 e_commit;   /* +0x24 */
    u32 rows;       /* +0x28: FH_NROWS (6) */
    u32 nrows;      /* +0x2c: FH_NROWS (6) */
    u32 e_cond;     /* +0x30 */
    u32 e_putback;  /* +0x34: synchronous L38 teardown (`fh_teardown_sync`) */
    u32 e_worker;   /* +0x38: detached 20 Hz monitor (`fh_worker_main`) */
    u32 pad0;       /* +0x3c */
};
_Static_assert(sizeof(struct fh_hdr) == 64u, "fh_hdr must be 64 B");

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct fh_hdr H = {
    0x444C4846u, 1u, 0ULL, 0ULL,
    0u, 0u, 0u, 0u, FH_NROWS, FH_NROWS, 0u, 0u, 0u, 0u
};

/* 4096 B volatile RW data page layout */
struct fh_data {
    u32 staged;          /* +0x00 */
    u32 gets;            /* +0x04 */
    u32 commits;         /* +0x08 */
    u32 last;            /* +0x0c */
    u32 label;           /* +0x10 */
    u32 label_id;        /* +0x14 */
    u32 err;             /* +0x18 */
    u32 shutdown;        /* +0x1c */
    u32 worker_state;    /* +0x20 */
    u32 mode;            /* +0x24: FH_ROW_OFF..FH_ROW_WATCH_ONLY */
    u32 latch;           /* +0x28: 1 when AF-Lock Latch (Row 5) active */
    u32 teardown_done;   /* +0x2c */
    u32 pid_calls;       /* +0x30 */
    u32 pid_errors;      /* +0x34 */
    u32 last_dist_mm;    /* +0x38 */
    u32 last_s1_afon;    /* +0x3c: bit0=S1, bit1=AF-ON, bit2=LensFH */
    u32 ticks;           /* +0x40 */
    u32 worker_spawns;   /* +0x44 */
    u32 worker_exits;    /* +0x48 */
    u32 box_reads;       /* +0x4c: live frame_info_holder snapshots */
    fh_state_t st;       /* +0x50..+0xB7 */
    i32 last_box_x;
    i32 last_box_y;
    u32 last_box_side;
    u32 ring_fresh_ttl;
    u64 libobj_base;
    u64 prev_ring_ts;
    u64 fn_mtx_trylock;
    u64 fn_mtx_unlock;
    /* Wave 39: Ricoh GR Instant Snap Focus state (volatile RAM ONLY, 0 NVRAM!) */
    u32 snap_preset;         /* FH_SNAP_OFF..FH_SNAP_HYP */
    u32 snap_req_seq;        /* bumped whenever user selects/cycles Snap preset */
    u32 snap_done_seq;       /* last snap_req_seq executed */
    u32 snap_saved_fmode;    /* original focus_mode saved before volatile MF=6 switch */
    u32 snap_fmode_saved;    /* 1 = need to restore snap_saved_fmode on Off / L38 */
    u32 snap_prev_lens_fh;   /* edge-detect physical Lens-FH button for quick-cycle */
    u32 snap_snaps_ok;       /* total successful instant snaps */
    u32 snap_aborts;         /* total snap aborts (ring/no-lens/timeout) */
    u32 snap_ipc_steps;      /* total bounded PID 0x4020/0x40DD motor steps */
    u32 snap_last_target_mm; /* last physical snap target (mm) */
    fh_snap_ctrl_t snap_ctrl;
    u32 snap_lv_settle;      /* consecutive LiveView ticks after exiting Sony Menu */
    u32 snap_saw_non_lv;     /* 1 = Snap requested while Menu/non-LV was open */
    u32 last_dist_raw;       /* raw APPFW_FOCUS_DIST_OFF value for forensics */
    u32 natv_pill_sig;       /* cached NATV pill signature to avoid 20 Hz bus churn */
    u32 natv_card_hidden;    /* 1 once user dismisses Snap strip with MENU (pill stays live) */
    u32 natv_last_seq;       /* last NATV action_seq consumed from menu_icons_ux */
    u32 natv_card_sig;       /* cached NATV bottom strip signature to avoid 20 Hz bus churn */
    u32 ui_radio;            /* Wave 45: unlatched radio index (FH_NROWS -> 0x250E when Row 5 Snap active!) */
    u64 rec[FH_NLABELS * 2u];
};
_Static_assert(sizeof(struct fh_data) <= 4096u, "fh_data fits in 4096 B page");

void *fh_worker_main(void *arg);

#ifndef HOST_TEST
#define DATA() ((volatile struct fh_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))

static inline long sc1(long nr, long a0) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory");
    return x0;
}
static inline long sc2(long nr, long a0, long a1) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory");
    return x0;
}
static inline long sc3(long nr, long a0, long a1, long a2) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
    return x0;
}
static inline long sc4(long nr, long a0, long a1, long a2, long a3) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
    return x0;
}

static void sleep_ms(u32 ms) {
    struct { volatile long sec; volatile long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(FH_NR_NANOSLEEP, (long)&ts, 0L);
}

static u64 mono_ms(void) {
    struct { volatile long sec; volatile long nsec; } tm;
    tm.sec = 0L; tm.nsec = 0L;
    if (sc2(FH_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&tm) != 0L) return 0ULL;
    return (u64)tm.sec * 1000ULL + (u64)(tm.nsec / 1000000L);
}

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
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    return 1;
}

static inline natv_u64 fh_appfw_base(void) {
    return (natv_u64)H.base;
}

static void fh_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(H.base, UX_SRC_FOCUS_HOLD, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
}

static int fh_is_liveview_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (FH_LCD_SID_MASK | FH_EVF_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u) ? 1 : 0;
}

static int fh_is_shooting_or_mag_screen(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (FH_LCD_SID_MASK | FH_EVF_SID_MASK | FH_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u || sid == 0x343u) ? 1 : 0;
}

/* Lock-free ScreenManager z-order reader matching appFw 0x1e4bd4c / focus_rack_block.c */
static u32 fh_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                     const volatile u64 *ctrl3,
                                     const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !fh_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !fh_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !fh_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

static int hw_is_liveview_active(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0;
    u32 sid = fh_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
    return fh_is_shooting_or_mag_screen(sid);
}

static int parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4) | (u64)d;
    }
    *pp = p;
    *out = v;
    return n;
}

static int line_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = 0u;
    while (suf[w]) w++;
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

static u64 find_libobj_base(void) {
    static const char s_maps[] = "/proc/self/maps";
    static const char s_lib[]  = "/libObj.so";
    long fd = sc3(FH_NR_OPENAT, FH_AT_FDCWD, (long)s_maps, FH_O_RDONLY);
    if (fd < 0L) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        long r = sc3(FH_NR_READ, fd, (long)rbuf, (long)sizeof(rbuf));
        if (r <= 0L) break;
        for (long i = 0L; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && line_ends_with(line, ln, s_lib)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (parse_hex(&p, &a) && *p++ == '-' && parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u;
            over = 0;
        }
        if (found) break;
    }
    (void)sc1(FH_NR_CLOSE, fd);
    return found;
}

static u64 ensure_libobj_base(volatile struct fh_data *d) {
    u64 lb = d->libobj_base;
    if (lb >= 0x10000ULL) return lb;
    lb = find_libobj_base();
    if (lb >= 0x10000ULL) d->libobj_base = lb;
    return lb;
}

static void ensure_mtx_fns(volatile struct fh_data *d) {
    if (d->fn_mtx_trylock >= 0x10000ULL && d->fn_mtx_unlock >= 0x10000ULL) return;
    if (!camera_runtime_ready()) return;
    static const char s_tl[] = "pthread_mutex_trylock";
    static const char s_ul[] = "pthread_mutex_unlock";
    dlsym_t ds = APPFW_FN(dlsym_t, APPFW_DLSYM);
    u64 tl = (u64)ds((void *)0, s_tl);
    u64 ul = (u64)ds((void *)0, s_ul);
    if (tl >= 0x10000ULL && ul >= 0x10000ULL) {
        d->fn_mtx_trylock = tl;
        d->fn_mtx_unlock  = ul;
    }
}

static void fh_copy_obs(volatile fh_obs_copy_t *dst, const fh_obs_copy_t *src) {
    dst->x            = src->x;
    dst->y            = src->y;
    dst->side         = src->side;
    dst->score        = src->score;
    dst->weak_matches = src->weak_matches;
    dst->lost         = src->lost;
}

__attribute__((noinline))
static int hw_read_live_box(volatile struct fh_data *d,
                            u32 af_lock,
                            u32 eye_lock,
                            fh_obs_copy_t *primary,
                            fh_obs_copy_t *shadow) {
    if (!prologue_ok(H.base, APPFW_FACETRK_GETINST, G_FACETRK_GETINST, 8u) ||
        !prologue_ok(H.base, APPFW_FACETRK_UPDATE,  G_FACETRK_UPDATE,  8u)) {
        return 0;
    }
    u8 guard = __atomic_load_n((const volatile u8 *)(H.base + APPFW_FACETRK_GUARD), __ATOMIC_ACQUIRE);
    if ((guard & 1u) == 0u) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_FACETRK_MGR_PTR);
    if (mgr < 0x10000ULL) return 0;

    ensure_mtx_fns(d);
    if (d->fn_mtx_trylock < 0x10000ULL || d->fn_mtx_unlock < 0x10000ULL) return 0;

    pt_mtx_op_t p_trylock = (pt_mtx_op_t)d->fn_mtx_trylock;
    pt_mtx_op_t p_unlock  = (pt_mtx_op_t)d->fn_mtx_unlock;
    void *mtx = (void *)(mgr + 0x18ULL);
    if (p_trylock(mtx) != 0) return -1; /* busy: skip single tick safely */

    u64 trk_ptr  = *(const volatile u64 *)(mgr + 0x00ULL);
    u64 face_ptr = *(const volatile u64 *)(mgr + 0x08ULL);
    u64 prev_ts  = d->prev_ring_ts;
    u32 ttl      = d->ring_fresh_ttl;
    int got = fh_extract_live_box_dual(
        (trk_ptr  >= 0x10000ULL) ? (const volatile u8 *)trk_ptr  : (const volatile u8 *)0,
        (face_ptr >= 0x10000ULL) ? (const volatile u8 *)face_ptr : (const volatile u8 *)0,
        af_lock, eye_lock, &prev_ts, &ttl, primary, shadow);

    (void)p_unlock(mtx);

    d->prev_ring_ts   = prev_ts;
    d->ring_fresh_ttl = ttl;
    if (got > 0) {
        d->last_box_x    = primary->x;
        d->last_box_y    = primary->y;
        d->last_box_side = primary->side;
        d->box_reads++;
    }
    return got;
}

__attribute__((noinline))
static int hw_read_sample(fh_sample_t *s) {
    volatile struct fh_data *d = DATA();
    volatile u32 *zp = (volatile u32 *)s;
    for (u32 i = 0u; i < (u32)(sizeof(*s) / 4u); i++) zp[i] = 0u;
    s->now_ms        = mono_ms();
    s->sysmode       = 2u;
    s->primary.side  = 64u;
    s->primary.score = 10u;
    fh_copy_obs(&s->shadow, &s->primary);

    if (!camera_runtime_ready()) return 1;

    if (prologue_ok(H.base, APPFW_GETTER_SYSMODE, G_SYSMODE, 5u)) {
        s->sysmode = *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
    }
    if (prologue_ok(H.base, APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, 5u)) {
        s->focus_mode = *(const volatile u32 *)(H.base + APPFW_FOCUS_MODE_OFF);
    }
    if (prologue_ok(H.base, APPFW_GETTER_FOCUS_DIST, G_FOCUS_DIST, 5u)) {
        u32 raw_dist = *(const volatile u32 *)(H.base + APPFW_FOCUS_DIST_OFF);
        d->last_dist_raw = raw_dist;
        s->dist_mm = fh_sanitize_dist_mm(raw_dist);
    }
    if (prologue_ok(H.base, APPFW_GETTER_FOCUS_HOLD, G_FOCUS_HOLD, 5u)) {
        s->hw_fh_state = (*(const volatile u32 *)(H.base + APPFW_FOCUS_HOLD_OFF) != 0u) ? 1u : 0u;
    }

    /* Live S1, AF-ON, and physical Lens Focus-Hold via read-only Ver. 2.01 libObj.so InfraInput */
    u32 lens_fh_held = 0u;
    u64 lb = ensure_libobj_base(d);
    if (lb >= 0x10000ULL &&
        prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) &&
        prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) &&
        prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) {
        u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
        if (inst >= 0x10000ULL) {
            u64 cfg_tbl   = *(const volatile u64 *)(inst + 0x20ULL);
            u32 n_keys    = *(const volatile u32 *)(inst + 0x2CULL);
            u64 cache_tbl = *(const volatile u64 *)(inst + 0x38ULL);
            if (fh_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, FH_PHY_KEY_S1_HALF) ||
                fh_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, FH_PHY_KEY_VGRIP_S1)) {
                s->s1_held = 1u;
            }
            if (fh_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, FH_PHY_KEY_AF_ON)) {
                s->af_on_held = 1u;
            }
            if (fh_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, FH_PHY_KEY_LENS_FH)) {
                lens_fh_held = 1u;
            }
        }
    }
    d->last_s1_afon = (s->s1_held ? 1u : 0u) | (s->af_on_held ? 2u : 0u) | (lens_fh_held ? 4u : 0u);

    /* Live CP AF/Eye-AF lock (`NID_AF_LOCK_STATUS 0x2004`) & Tracking (`NID_TRACKING_STATUS 0x202D`) */
    u32 af_lock = 0u, eye_lock = 0u, trk = 0u;
    if (prologue_ok(H.base, APPFW_GETTER_AF_LOCK, G_AF_LOCK, 5u)) {
        if (*(const volatile u32 *)(H.base + APPFW_AF_LOCK_OFF) != 0u) af_lock = 1u;
    }
    if (prologue_ok(H.base, APPFW_GETTER_EYE_LOCK, G_EYE_LOCK, 5u)) {
        if (*(const volatile u32 *)(H.base + APPFW_EYE_LOCK_OFF) != 0u) eye_lock = 1u;
    }
    if (prologue_ok(H.base, APPFW_GETTER_TRACK_STAT, G_TRACK_STAT, 5u)) {
        if (*(const volatile u32 *)(H.base + APPFW_TRACK_STAT_OFF) != 0u) trk = 1u;
    }
    if (prologue_ok(H.base, APPFW_GETTER_TRACK_ACTIVE, G_TRACK_ACTIVE, 5u)) {
        if (*(const volatile u32 *)(H.base + APPFW_TRACK_ACTIVE_OFF) != 0u) trk = 1u;
    }
    s->tracking_on   = trk;
    s->face_detected = (eye_lock != 0u || af_lock != 0u) ? 1u : 0u;

    /* Live bounding-box dual-read from Ver. 2.01 `frame_info_holder` (`trk_ring` / `face_ring`) */
    int got_box = hw_read_live_box(d, af_lock, eye_lock, &s->primary, &s->shadow);
    if (got_box < 0) return 0; /* mutex busy: skip tick cleanly */
    if (got_box > 0) {
        s->face_detected = 1u;
    } else {
        /* Fallback when no box ring is populated yet: preserve depth-snap guard & reacquisition yield */
        s->primary.x            = d->last_box_x;
        s->primary.y            = d->last_box_y;
        s->primary.side         = (d->last_box_side >= 16u) ? d->last_box_side : 64u;
        s->primary.score        = (s->face_detected || s->tracking_on) ? 10u : 120u;
        s->primary.weak_matches = (s->face_detected == 0u && s->tracking_on == 0u) ? 1u : 0u;
        s->primary.lost         = (s->face_detected == 0u && s->tracking_on == 0u && s->dist_mm == 0u) ? 1u : 0u;
        fh_copy_obs(&s->shadow, &s->primary);
    }
    return 1;
}

__attribute__((noinline))
static int hw_set_focus_hold(u32 on) {
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_406F, G_PID_406F, 6u)) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;

    struct fh_pid406f_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.mode   = (on != 0u) ? 1u : 0u;
    APPFW_FN(pid406f_t, APPFW_PID_406F)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

/* Wave 39: Verified Ver. 2.01 Snap Focus IPC wrappers (0 NVRAM, 0 RX cave!) */
__attribute__((noinline))
static int hw_snap_get_pos(u32 *out_pos, u32 *out_lens_id, u32 *out_err) {
    *out_pos = 0u; *out_lens_id = 0u; *out_err = 1u;
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_414D, G_PID_414D, 6u)) return 0;
    u32 seq = 0u;
    struct fh_pid414d_out r;
    r.err = 1u; r.zoom_pos = 0u; r.internal_focus_pos = 0u; r.lens_id = 0u;
    APPFW_FN(pid414d_t, APPFW_PID_414D)(&seq, &r);
    *out_pos     = r.internal_focus_pos;
    *out_lens_id = r.lens_id & 0xFFFFu;
    *out_err     = r.err;
    return (r.err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_snap_set_focus_mode(u32 fmode) {
    if (fmode > 6u || fmode == 3u || fmode == 5u) return 0;
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4023, G_PID_4023, 8u)) return 0;
    struct fh_pid4023_in in;
    in.seq_hdr = 0u; in.focus_mode = fmode; in.arg2 = 0u; in.arg3 = 0u; in.arg4 = 0u;
    u32 err = 1u;
    APPFW_FN(pid4023_t, APPFW_PID_4023)(&in, &err);
    if (err == 0u && prologue_ok(H.base, APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, 5u)) {
        *(volatile u32 *)(H.base + APPFW_FOCUS_MODE_OFF) = fmode;
    }
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_snap_mf_step(i32 dir, u32 step) {
    if (dir == 0 || step == 0u) return 0;
    if (step > FH_SNAP_MAX_STEP) step = FH_SNAP_MAX_STEP;
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4020, G_PID_4020, 6u)) return 0;
    struct fh_pid4020_in in;
    in.seq_hdr = 0u;
    in.dir     = (dir > 0) ? 0u : 1u;
    in.step    = step;
    u32 err = 1u;
    APPFW_FN(pid4020_t, APPFW_PID_4020)(&in, &err);
    return (err == 0u) ? 1 : 0;
}

__attribute__((noinline))
static int hw_snap_cetus_micro_or_stop(u32 is_stop, i32 dir) {
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_TX, G_CETUS_TX, 6u)) return 0;
    u8 pkt[12];
    for (u32 i = 0u; i < 12u; i++) pkt[i] = 0u;
    pkt[0] = 0x05u;
    pkt[2] = is_stop ? 0x69u : 0xDDu;
    pkt[3] = 0x40u;
    pkt[8] = is_stop ? 0u : (u8)((dir > 0) ? 2u : 1u);
    APPFW_FN(fh_cetus_tx_t, APPFW_CETUS_TX)(FH_CETUS_CH_MAIN, pkt, 12UL, 0u, (void *)0, 0UL);
    return 1;
}

static void hw_snap_read_optics(u32 *out_focal_mm, u16 *out_fno_x10, u32 *out_apsc) {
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
    fh_normalize_optics(raw_f, raw_a, cnum, cden, out_focal_mm, out_fno_x10);
    if (out_apsc) *out_apsc = apsc;
}

__attribute__((noinline))
static int spawn_fh_worker(void) {
    if (!camera_runtime_ready()) return 0;
    dlsym_t ds = APPFW_FN(dlsym_t, APPFW_DLSYM);
    static const char s_ai[] = "pthread_attr_init";
    static const char s_ad[] = "pthread_attr_setdetachstate";
    static const char s_as[] = "pthread_attr_setstacksize";
    static const char s_ax[] = "pthread_attr_destroy";
    static const char s_pc[] = "pthread_create";
    static const char s_pd[] = "pthread_detach";

    pt_attr_init_t    p_ai = (pt_attr_init_t)ds((void *)0, s_ai);
    pt_attr_setint_t  p_ad = (pt_attr_setint_t)ds((void *)0, s_ad);
    pt_attr_setint_t  p_as = (pt_attr_setint_t)ds((void *)0, s_as);
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)ds((void *)0, s_ax);
    pt_create_t       p_pc = (pt_create_t)ds((void *)0, s_pc);
    pt_detach_tid_t   p_pd = (pt_detach_tid_t)ds((void *)0, s_pd);
    if (!p_pc) return 0;

    u64 tid = 0ULL;
    u64 attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        volatile u64 *ap = (volatile u64 *)attr_buf;
        for (u32 i = 0u; i < 16u; i++) ap[i] = 0ULL;
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1);
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, fh_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (const void *)0, fh_worker_main, (void *)0);
        if (rc == 0 && p_pd && tid) (void)p_pd(tid);
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_pm[] = "/proc/self/mem";
    volatile struct fh_data *d = DATA();
    u64 lb = ensure_libobj_base(d);
    if (!lb) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < FH_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + FH_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + FH_LABELS[i].va_b);
        if ((cur_a != FH_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != FH_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[FH_NLABELS];
    for (u32 i = 0u; i < FH_NLABELS; i++) {
        int id = mk((void *)table, FH_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(FH_NR_OPENAT, FH_AT_FDCWD, (long)s_pm, FH_O_RDWR);
    if (fd < 0L) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < FH_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(FH_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + FH_LABELS[i].va_a)) != 4L ||
            sc4(FH_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + FH_LABELS[i].va_b)) != 4L) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(FH_NR_CLOSE, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct fh_data g_fh_host_data;
#define DATA() ((volatile struct fh_data *)&g_fh_host_data)

extern void fh_host_sleep_ms(u32 ms);
extern void fh_host_read_sample(fh_sample_t *s);
extern int  fh_host_set_focus_hold(u32 on);
extern void fh_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int  fh_host_spawn_worker(void);
extern u32  fh_host_label_make(void);
extern int  fh_host_snap_get_pos(u32 *out_pos, u32 *out_lens_id, u32 *out_err);
extern int  fh_host_snap_set_focus_mode(u32 fmode);
extern int  fh_host_snap_mf_step(i32 dir, u32 step);
extern int  fh_host_snap_cetus_micro_or_stop(u32 is_stop, i32 dir);
extern void fh_host_snap_read_optics(u32 *out_focal_mm, u16 *out_fno_x10, u32 *out_apsc);
extern int  fh_host_is_liveview(void);

static void sleep_ms(u32 ms) { fh_host_sleep_ms(ms); }
static int  hw_read_sample(fh_sample_t *s) { fh_host_read_sample(s); return 1; }
static int  hw_set_focus_hold(u32 on) { return fh_host_set_focus_hold(on); }
static int  hw_snap_get_pos(u32 *p, u32 *lid, u32 *e) { return fh_host_snap_get_pos(p, lid, e); }
static int  hw_snap_set_focus_mode(u32 fm) { return fh_host_snap_set_focus_mode(fm); }
static int  hw_snap_mf_step(i32 dir, u32 step) { return fh_host_snap_mf_step(dir, step); }
static int  hw_snap_cetus_micro_or_stop(u32 is_stop, i32 dir) { return fh_host_snap_cetus_micro_or_stop(is_stop, dir); }
static void hw_snap_read_optics(u32 *f, u16 *a, u32 *c) { fh_host_snap_read_optics(f, a, c); }
static void fh_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_FOCUS_HOLD, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    fh_host_emit_toast(msg, prio, accent, dur_ms);
}
static inline natv_u64 fh_appfw_base(void) { return 0ULL; }
static int  hw_is_liveview_active(void) { return fh_host_is_liveview(); }
static int  spawn_fh_worker(void) { return fh_host_spawn_worker(); }
static u32  label_make(void) { return fh_host_label_make(); }
#endif

static void fh_snap_restore_if_saved(volatile struct fh_data *d);

static void fh_clear_natv_pill(volatile struct fh_data *d) {
    if (d) {
        d->natv_pill_sig = 0u;
        d->natv_card_sig = 0u;
    }
    volatile struct natv_bus *bus = natv_discover_bus(fh_appfw_base());
    if (!bus) return;
    (void)natv_clear_pill(bus, NATV_SRC_FOCUS_HOLD);
    (void)natv_clear_card(bus, NATV_SRC_FOCUS_HOLD);
}

static void fh_sync_natv_pill(volatile struct fh_data *d) {
    if (!d) return;
    u32 shut    = __atomic_load_n(&d->shutdown,    __ATOMIC_ACQUIRE);
    u32 mode    = __atomic_load_n(&d->mode,        __ATOMIC_ACQUIRE);
    u32 latch   = __atomic_load_n(&d->latch,       __ATOMIC_ACQUIRE);
    u32 snap    = __atomic_load_n(&d->snap_preset, __ATOMIC_ACQUIRE);
    u32 holding = d->st.holding ? 1u : 0u;
    u32 sstat   = d->snap_ctrl.status;
    u32 sabort  = d->snap_ctrl.abort_reason;
    u32 seeking = (sstat == FH_SNAP_ST_SEEKING) ? 1u : 0u;
    u32 sig = 0u;
    if (shut == 0u && (mode != FH_ROW_OFF || latch != 0u || snap != FH_SNAP_OFF)) {
        sig = 0x80000000u | ((mode & 0xFu) << 16u) | ((latch ? 1u : 0u) << 12u) |
              ((snap & 0xFu) << 8u) | ((holding & 1u) << 4u) | (seeking & 1u);
    }

    u32 want_card = (shut == 0u && d->natv_card_hidden == 0u &&
                     (snap != FH_SNAP_OFF || latch != 0u)) ? 1u : 0u;
    u32 cur_dm = (d->last_dist_mm == FH_SNAP_DIST_INF_MM) ? 0x3FFu : ((d->last_dist_mm + 50u) / 100u);
    if (cur_dm > 0x3FFu) cur_dm = 0x3FFu;
    u32 tgt_mm = d->snap_last_target_mm;
    if (tgt_mm == 0u && snap >= FH_SNAP_1_5M && snap <= FH_SNAP_5_0M) {
        tgt_mm = fh_snap_preset_target_mm(snap, 28u, 80u, 0u);
    }
    u32 tgt_dm = (tgt_mm + 50u) / 100u;
    if (tgt_dm > 0x3FFu) tgt_dm = 0x3FFu;
    u32 csig = 0u;
    if (want_card) {
        csig = 0x40000000u | ((snap & 0x7u) << 25u) | ((latch ? 1u : 0u) << 24u) |
               ((sstat & 0x3u) << 22u) | ((sabort & 0x3u) << 20u) |
               ((cur_dm & 0x3FFu) << 10u) | (tgt_dm & 0x3FFu);
    }

    if (sig == d->natv_pill_sig && csig == d->natv_card_sig) return;
    volatile struct natv_bus *bus = natv_discover_bus(fh_appfw_base());
    if (!bus) return;

    if (sig == 0u) {
        (void)natv_clear_pill(bus, NATV_SRC_FOCUS_HOLD);
        (void)natv_clear_card(bus, NATV_SRC_FOCUS_HOLD);
        d->natv_pill_sig = 0u;
        d->natv_card_sig = 0u;
        return;
    }

    if (sig != d->natv_pill_sig) {
        char ptxt[NATV_PILL_TEXT_CAP];
        u32 acc = NATV_ACCENT_TEAL;
        if (fh_fmt_pill(ptxt, (u32)sizeof(ptxt), mode, latch, snap, holding, seeking, &acc)) {
            if (natv_publish_pill(bus, NATV_SRC_FOCUS_HOLD, acc, NATV_PF_SHOW_REC, 0u, 0u, ptxt) != 0u) {
                d->natv_pill_sig = sig;
            }
        }
    }

    if (csig != d->natv_card_sig) {
        if (csig == 0u) {
            (void)natv_clear_card(bus, NATV_SRC_FOCUS_HOLD);
            d->natv_card_sig = 0u;
        } else {
            struct natv_card card;
            natv_zero_card(&card);
            u32 c_acc = NATV_ACCENT_CYAN;
            u32 c_cur = 2u;
            fh_fmt_snap_strip(card.title, NATV_TITLE_CAP,
                              card.line1, NATV_LINE_CAP,
                              card.hints, NATV_HINTS_CAP,
                              snap, latch, sstat, sabort,
                              d->last_dist_mm, tgt_mm,
                              &c_acc, &c_cur);
            card.src_id   = NATV_SRC_FOCUS_HOLD;
            card.kind     = NATV_KIND_STRIP_BOTTOM;
            card.accent   = c_acc;
            card.flags    = NATV_F_CAPTURE_LR | NATV_F_CAPTURE_CENTER |
                            NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC;
            card.prog_cur = c_cur;
            card.prog_max = 5u;
            if (natv_publish_card(bus, &card) != 0u) {
                d->natv_card_sig = csig;
            }
        }
    }
}

/* Poll interactive [L/R] / [CTR] / [MENU] keys routed by menu_icons_ux to our Snap Focus bottom strip! */
static void fh_poll_natv_strip_keys(volatile struct fh_data *d, u32 shut) {
    if (!d || shut != 0u) return;
    u32 snap  = __atomic_load_n(&d->snap_preset, __ATOMIC_ACQUIRE);
    u32 latch = __atomic_load_n(&d->latch,       __ATOMIC_ACQUIRE);
    if (snap == FH_SNAP_OFF && latch == 0u) return;

    volatile struct natv_bus *bus = natv_discover_bus(fh_appfw_base());
    if (!bus) return;
    u32 lseq = d->natv_last_seq;
    u32 key  = natv_poll_action(bus, NATV_SRC_FOCUS_HOLD, &lseq);
    d->natv_last_seq = lseq;
    if (key == NATV_KEY_NONE) return;

    if (key == NATV_KEY_MENU) {
        d->natv_card_hidden = 1u;
        d->natv_card_sig    = 0u;
        (void)natv_clear_card(bus, NATV_SRC_FOCUS_HOLD);
        return;
    }

    if (key == NATV_KEY_LEFT || key == NATV_KEY_RIGHT) {
        u32 next_snap = FH_SNAP_OFF, next_latch = 0u;
        fh_snap_step_slot(snap, latch, (key == NATV_KEY_RIGHT) ? 1 : -1, &next_snap, &next_latch);
        __atomic_store_n(&d->latch,       next_latch, __ATOMIC_RELEASE);
        __atomic_store_n(&d->snap_preset, next_snap,  __ATOMIC_RELEASE);
        d->natv_card_hidden = 0u;
        if (next_latch != 0u) {
            fh_snap_restore_if_saved(d);
            d->snap_last_target_mm = 0u;
            fh_emit_toast("AF-LOCK LATCHED * [L/R] SNAP", UX_PRIO_ACTION, UX_ACCENT_GOLD, FH_TOAST_STD_MS);
        } else {
            u32 fmm = 0u, apsc = 0u;
            u16 fno = 0u;
            hw_snap_read_optics(&fmm, &fno, &apsc);
            d->snap_last_target_mm = fh_snap_preset_target_mm(next_snap, fmm, fno, apsc);
            __atomic_add_fetch(&d->snap_req_seq, 1u, __ATOMIC_ACQ_REL);
            fh_emit_toast(fh_snap_preset_toast(next_snap), UX_PRIO_ACTION,
                          (next_snap == FH_SNAP_HYP) ? UX_ACCENT_TEAL : UX_ACCENT_CYAN, FH_TOAST_STD_MS);
        }
        return;
    }

    if (key == NATV_KEY_CENTER) {
        if (latch != 0u) {
            /* Center from AF-Lock snaps straight to classic 2.5m */
            __atomic_store_n(&d->latch,       0u,           __ATOMIC_RELEASE);
            __atomic_store_n(&d->snap_preset, FH_SNAP_2_5M, __ATOMIC_RELEASE);
            d->snap_last_target_mm = 2500u;
            __atomic_add_fetch(&d->snap_req_seq, 1u, __ATOMIC_ACQ_REL);
            fh_emit_toast(fh_snap_preset_toast(FH_SNAP_2_5M), UX_PRIO_ACTION, UX_ACCENT_CYAN, FH_TOAST_STD_MS);
        } else {
            /* Re-fire active Snap preset right now */
            __atomic_add_fetch(&d->snap_req_seq, 1u, __ATOMIC_ACQ_REL);
            fh_emit_toast(fh_snap_preset_toast(snap), UX_PRIO_ACTION,
                          (snap == FH_SNAP_HYP) ? UX_ACCENT_TEAL : UX_ACCENT_CYAN, FH_TOAST_STD_MS);
        }
    }
}

static void fh_snap_restore_if_saved(volatile struct fh_data *d) {
    if (d->snap_ctrl.status == FH_SNAP_ST_SEEKING) {
        (void)hw_snap_cetus_micro_or_stop(1u, 0);
        d->snap_ctrl.status = FH_SNAP_ST_IDLE;
    }
    if (d->snap_fmode_saved != 0u) {
        u32 orig = d->snap_saved_fmode;
        d->snap_fmode_saved = 0u;
        if (orig <= 6u && orig != 3u && orig != 5u && orig != 6u) {
            (void)hw_snap_set_focus_mode(orig);
        }
    }
}

static void fh_snap_service_tick(volatile struct fh_data *d, u32 shut, const fh_sample_t *sample) {
    u32 preset = __atomic_load_n(&d->snap_preset, __ATOMIC_ACQUIRE);
    if (shut != 0u || preset == FH_SNAP_OFF) {
        fh_snap_restore_if_saved(d);
        return;
    }
    /* Playback yields motor cleanly without losing armed preset */
    if (sample->sysmode == 4u) {
        if (d->snap_ctrl.status == FH_SNAP_ST_SEEKING) {
            (void)hw_snap_cetus_micro_or_stop(1u, 0);
            d->snap_ctrl.status = FH_SNAP_ST_IDLE;
        }
        return;
    }
    /* Eyes-on-viewfinder quick-cycle: rising edge of physical Lens-FH button (0x000070F4, e.g. 24mm GM)
     * cycles 2.5m -> 5.0m -> Hyperfocal -> 1.5m -> 2.5m directly from hardware InfraInput! */
    u32 lens_fh_now = (d->last_s1_afon & 4u) ? 1u : 0u;
    if (lens_fh_now != 0u && d->snap_prev_lens_fh == 0u) {
        preset = fh_snap_next_preset(preset);
        __atomic_store_n(&d->snap_preset, preset, __ATOMIC_RELEASE);
        __atomic_add_fetch(&d->snap_req_seq, 1u, __ATOMIC_ACQ_REL);
        fh_emit_toast(fh_snap_preset_toast(preset), UX_PRIO_ACTION,
                      (preset == FH_SNAP_HYP) ? UX_ACCENT_TEAL : UX_ACCENT_CYAN, FH_TOAST_STD_MS);
    }
    d->snap_prev_lens_fh = lens_fh_now;

    /* Defer focus-motor IPC while Sony Menu is open! Sony ignores PID 0x4023/0x4020 in Menu. */
    if (!hw_is_liveview_active()) {
        d->snap_lv_settle  = 0u;
        d->snap_saw_non_lv = 1u;
        if (d->snap_ctrl.status == FH_SNAP_ST_SEEKING) {
            (void)hw_snap_cetus_micro_or_stop(1u, 0);
            d->snap_ctrl.status = FH_SNAP_ST_IDLE;
            /* Re-arm request so Snap fires automatically once user exits Menu! */
            if (d->snap_done_seq == __atomic_load_n(&d->snap_req_seq, __ATOMIC_ACQUIRE)) {
                __atomic_add_fetch(&d->snap_req_seq, 1u, __ATOMIC_ACQ_REL);
            }
        }
        return;
    }
    if (d->snap_saw_non_lv != 0u) {
        if (d->snap_lv_settle < FH_SNAP_LV_SETTLE_TICKS) {
            d->snap_lv_settle++;
            return;
        }
        d->snap_saw_non_lv = 0u;
    }

    u32 rseq = __atomic_load_n(&d->snap_req_seq, __ATOMIC_ACQUIRE);
    if (rseq != d->snap_done_seq) {
        /* Switch volatile focus mode to MF=6 once (saving original mode for clean restore, 0 NVRAM!) */
        if (sample->focus_mode != 6u) {
            if (d->snap_fmode_saved == 0u) {
                d->snap_saved_fmode = sample->focus_mode;
                d->snap_fmode_saved = 1u;
            }
            (void)hw_snap_set_focus_mode(6u);
        }
        u32 focal_mm = 0u, apsc = 0u;
        u16 fno_x10 = 0u;
        hw_snap_read_optics(&focal_mm, &fno_x10, &apsc);
        u32 target_mm = fh_snap_preset_target_mm(preset, focal_mm, fno_x10, apsc);
        d->snap_last_target_mm = target_mm;

        u32 pos = 0u, lid = 0u, perr = 1u;
        (void)hw_snap_get_pos(&pos, &lid, &perr);
        fh_snap_ctrl_t local_sc;
        fh_snap_ctrl_init(&local_sc, preset, target_mm, pos, lid);
        const u8 *sp = (const u8 *)&local_sc;
        volatile u8 *dp = (volatile u8 *)&d->snap_ctrl;
        for (u32 i = 0u; i < (u32)sizeof(local_sc); i++) dp[i] = sp[i];
        d->snap_done_seq = rseq;
    }

    if (d->snap_ctrl.status != FH_SNAP_ST_SEEKING) return;

    /* Retry volatile MF=6 switch if camera still reports AF mode while seeking */
    if (sample->focus_mode != 6u) {
        (void)hw_snap_set_focus_mode(6u);
    }

    fh_snap_ctrl_t sc;
    {
        const volatile u8 *sp = (const volatile u8 *)&d->snap_ctrl;
        u8 *dp = (u8 *)&sc;
        for (u32 i = 0u; i < (u32)sizeof(sc); i++) dp[i] = sp[i];
    }
    u32 pos = 0u, lid = 0u, perr = 1u;
    (void)hw_snap_get_pos(&pos, &lid, &perr);
    fh_snap_cmd_t cmd;
    u32 st = fh_snap_ctrl_step(&sc, pos, sample->dist_mm, lid, perr, 0u, FH_TICK_MS, &cmd);
    if (cmd.kind == FH_SNAP_CMD_MF_STEP) {
        if (hw_snap_mf_step(cmd.dir, cmd.step)) d->snap_ipc_steps++;
    } else if (cmd.kind == FH_SNAP_CMD_MICRO) {
        if (hw_snap_cetus_micro_or_stop(0u, cmd.dir)) d->snap_ipc_steps++;
    } else if (cmd.kind == FH_SNAP_CMD_STOP) {
        (void)hw_snap_cetus_micro_or_stop(1u, 0);
    }

    {
        const u8 *sp = (const u8 *)&sc;
        volatile u8 *dp = (volatile u8 *)&d->snap_ctrl;
        for (u32 i = 0u; i < (u32)sizeof(sc); i++) dp[i] = sp[i];
    }

    if (st == FH_SNAP_ST_LOCKED) {
        d->snap_snaps_ok++;
    } else if (st == FH_SNAP_ST_ABORT) {
        d->snap_aborts++;
        if (sc.abort_reason == FH_SNAP_ERR_RING_TOUCH) {
            fh_emit_toast("SNAP FOCUS \xC2\xB7 MANUAL OVERRIDE", UX_PRIO_INFO, UX_ACCENT_SLATE, FH_TOAST_HOLD_MS);
        } else {
            /* Restore original AF mode cleanly so user is never stranded in MF on abort! */
            fh_snap_restore_if_saved(d);
            if (sc.abort_reason == FH_SNAP_ERR_NO_LENS || sc.abort_reason == FH_SNAP_ERR_UNENCODED) {
                __atomic_store_n(&d->snap_preset, FH_SNAP_OFF, __ATOMIC_RELEASE);
                fh_emit_toast("SNAP FOCUS \xC2\xB7 NO ENCODED LENS", UX_PRIO_WARN, UX_ACCENT_WARN, FH_TOAST_HOLD_MS);
            } else if (sc.abort_reason == FH_SNAP_ERR_STALL || sc.abort_reason == FH_SNAP_ERR_TIMEOUT) {
                fh_emit_toast("SNAP FOCUS \xC2\xB7 MOTOR LIMIT", UX_PRIO_WARN, UX_ACCENT_WARN, FH_TOAST_HOLD_MS);
            }
        }
    }
}

static int fh_worker_tick(volatile struct fh_data *d) {
    u32 shut  = __atomic_load_n(&d->shutdown,    __ATOMIC_ACQUIRE);
    u32 want  = __atomic_load_n(&d->mode,        __ATOMIC_ACQUIRE);
    u32 latch = __atomic_load_n(&d->latch,       __ATOMIC_ACQUIRE);
    u32 snap  = __atomic_load_n(&d->snap_preset, __ATOMIC_ACQUIRE);

    fh_sample_t sample;
    int got_sample = hw_read_sample(&sample);
    if (!got_sample && shut == 0u && want != FH_ROW_OFF && latch == 0u && snap == FH_SNAP_OFF) {
        return 1; /* trylock busy: skip one 50ms tick cleanly */
    }
#ifdef HOST_TEST
    d->last_dist_raw = sample.dist_mm;
    sample.dist_mm   = fh_sanitize_dist_mm(sample.dist_mm);
    d->last_s1_afon  = (sample.s1_held ? 1u : 0u) | (sample.af_on_held ? 2u : 0u) | (d->last_s1_afon & 4u);
#endif
    d->last_dist_mm = sample.dist_mm;

    /* Poll interactive [L/R]/[CTR]/[MENU] NATV bottom strip before Snap servo tick! */
    fh_poll_natv_strip_keys(d, shut);
    want  = __atomic_load_n(&d->mode,        __ATOMIC_ACQUIRE);
    latch = __atomic_load_n(&d->latch,       __ATOMIC_ACQUIRE);
    snap  = __atomic_load_n(&d->snap_preset, __ATOMIC_ACQUIRE);

    /* Wave 39: Service Ricoh GR Instant Snap Focus closed-loop servo (when armed) */
    fh_snap_service_tick(d, shut, &sample);

    fh_state_t local_st;
    {
        const volatile u8 *sp = (const volatile u8 *)&d->st;
        u8 *dp = (u8 *)&local_st;
        for (u32 i = 0u; i < (u32)sizeof(local_st); i++) dp[i] = sp[i];
    }

    fh_action_t act;
    fh_step(&local_st, want, latch, shut, &sample, &act);

    if (act.set_pid_406f) {
        if (hw_set_focus_hold(act.pid_406f_val)) {
            d->pid_calls++;
        } else {
            d->pid_errors++;
            d->err = 11u;
        }
    }
    if (act.emit_fault_toast) {
        fh_emit_toast("FOCUS HOLD \xC2\xB7 SAFETY DISARMED", UX_PRIO_WARN, UX_ACCENT_WARN, FH_TOAST_WARN_MS);
    } else if (act.emit_hold_toast) {
        fh_emit_toast("FOCUS HOLD \xC2\xB7 OCCLUSION LOCK", UX_PRIO_INFO, UX_ACCENT_GOLD, FH_TOAST_HOLD_MS);
    }

    {
        const u8 *sp = (const u8 *)&local_st;
        volatile u8 *dp = (volatile u8 *)&d->st;
        for (u32 i = 0u; i < (u32)sizeof(local_st); i++) dp[i] = sp[i];
    }

    fh_sync_natv_pill(d);
    d->ticks++;
    if (shut != 0u) {
        fh_clear_natv_pill(d);
        __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
        return 0;
    }
    return (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != FH_ROW_OFF ||
            __atomic_load_n(&d->latch, __ATOMIC_ACQUIRE) != 0u ||
            __atomic_load_n(&d->snap_preset, __ATOMIC_ACQUIRE) != FH_SNAP_OFF ||
            local_st.pid_hold_asserted != 0u) ? 1 : 0;
}

/* Synchronous Level 38 Put-Back hook (header +0x34) */
__attribute__((used, noinline))
void fh_teardown_sync(void) {
    volatile struct fh_data *d = DATA();
    __atomic_store_n(&d->mode,        FH_ROW_OFF,  __ATOMIC_RELEASE);
    __atomic_store_n(&d->latch,       0u,          __ATOMIC_RELEASE);
    __atomic_store_n(&d->snap_preset, FH_SNAP_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown,    1u,          __ATOMIC_RELEASE);

    for (u32 i = 0u; i < 15u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == FH_WORKER_STOPPED) break;
        sleep_ms(20u);
    }
    if (__atomic_load_n(&d->teardown_done, __ATOMIC_ACQUIRE) == 0u) {
        (void)fh_worker_tick(d);
    }
    fh_snap_restore_if_saved(d);
    if (d->st.pid_hold_asserted != 0u) {
        (void)hw_set_focus_hold(0u);
        d->st.pid_hold_asserted = 0u;
    }
    fh_clear_natv_pill(d);
    __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
}

__attribute__((used))
void *fh_worker_main(void *arg) {
    (void)arg;
    volatile struct fh_data *d = DATA();
    __atomic_store_n(&d->worker_state, FH_WORKER_RUNNING, __ATOMIC_RELEASE);

    u32 resume_settle = 0u;
#ifndef HOST_TEST
    long prev_susp = -1L;
#endif

    for (;;) {
#ifndef HOST_TEST
        {
            struct { volatile long sec; volatile long nsec; } tb, tm;
            tb.sec = 0L; tb.nsec = 0L; tm.sec = 0L; tm.nsec = 0L;
            if (sc2(FH_NR_CLOCK_GETTIME, 7L, (long)&tb) == 0L &&
                sc2(FH_NR_CLOCK_GETTIME, 1L, (long)&tm) == 0L) {
                long susp = ((tb.sec - tm.sec) << 10) + ((tb.nsec - tm.nsec) >> 20);
                if (prev_susp >= 0L && susp > prev_susp + 512L) {
                    resume_settle = 20u; /* 1.0 s wake-settle */
                }
                prev_susp = susp;
            }
        }
#endif
        if (resume_settle > 0u && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
            resume_settle--;
            sleep_ms(FH_TICK_MS);
            continue;
        }
        if (!fh_worker_tick(d)) break;
        sleep_ms(FH_TICK_MS);
    }

    __atomic_store_n(&d->worker_state, FH_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

static void ensure_labels(void) {
    volatile struct fh_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static int ensure_worker_started(volatile struct fh_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 wst = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (wst == FH_WORKER_RUNNING || wst == FH_WORKER_STARTING) return 1;
    u32 exp = FH_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, FH_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_fh_worker()) {
            d->worker_spawns++;
            return 1;
        }
        __atomic_store_n(&d->worker_state, FH_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
    return (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != FH_WORKER_STOPPED) ? 1 : 0;
}

/* 5 Native Menu Callbacks (`fh_avail` pinned @ +0x40; `fh_get` 100% lock-free!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 fh_avail(void) {
    ensure_labels();
    return 0u;
}

__attribute__((used, noinline))
u32 fh_cond(void) {
    ensure_labels();
    return 1u;
}

static int fh_live_ui_ready(void) {
#ifdef HOST_TEST
    return 1;
#else
    return camera_runtime_ready();
#endif
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr).
 * Wave 45: When Row 5 (Snap Focus / Lock) is committed on live camera UI, ui_radio is set to
 * FH_NROWS (6u -> 0x01B5A3A0 returns 0x250E unlatched!) so re-clicking Row 5 ALWAYS runs
 * fh_commit() to cycle 2.5m -> 5.0m -> Hyperfocal -> 1.5m -> AF-Lock -> 2.5m, AND clicking
 * Row 0 (Off) ALSO runs fh_commit() to restore AF-C! */
__attribute__((used, noinline))
u32 fh_get(void) {
    volatile struct fh_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= FH_NROWS) return st - 1u;
    u32 r = __atomic_load_n(&d->ui_radio, __ATOMIC_ACQUIRE);
    return (r <= FH_NROWS) ? r : 0u;
}

__attribute__((used, noinline))
void fh_set(u32 raw_val) {
    volatile struct fh_data *d = DATA();
    ensure_labels();
    if (raw_val < FH_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 fh_commit(u32 alias) {
    volatile struct fh_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < FH_NROWS; i++) {
        if (FH_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= FH_NROWS && st >= 1u && st <= FH_NROWS) {
        idx = st - 1u;
    }
    if (idx >= FH_NROWS) return 0u;

    u32 prev_last = d->last;
    d->last = idx;
    if (idx == FH_ROW_AFLOCK_TOGGLE) {
        __atomic_store_n(&d->ui_radio, fh_live_ui_ready() ? FH_NROWS : idx, __ATOMIC_RELEASE);
    } else {
        __atomic_store_n(&d->ui_radio, idx, __ATOMIC_RELEASE);
    }
    u32 need_worker = 0u;
    if (idx == FH_ROW_OFF) {
        __atomic_store_n(&d->mode,        FH_ROW_OFF,  __ATOMIC_RELEASE);
        __atomic_store_n(&d->latch,       0u,          __ATOMIC_RELEASE);
        __atomic_store_n(&d->snap_preset, FH_SNAP_OFF, __ATOMIC_RELEASE);
        fh_emit_toast("FOCUS HOLD PRO \xC2\xB7 OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, FH_TOAST_STD_MS);
    } else if (idx == FH_ROW_AFLOCK_TOGGLE) {
        __atomic_store_n(&d->mode, FH_ROW_OFF, __ATOMIC_RELEASE);
        d->natv_card_hidden = 0u;
        /* Wave 40 Row 5 ("Snap Focus / Lock"): 1st commit IMMEDIATELY executes classic Ricoh GR 2.5m Snap Focus!
         * Subsequent commits cycle 2.5m -> 5.0m -> Hyperfocal -> 1.5m -> AF-Lock Latch -> 2.5m cleanly with
         * crystal-clear UXMB toasts so any lens (even without Custom Key mapped to Focus Hold!) works instantly! */
        u32 cur_snap  = __atomic_load_n(&d->snap_preset, __ATOMIC_ACQUIRE);
        u32 cur_latch = __atomic_load_n(&d->latch,       __ATOMIC_ACQUIRE);
        if (prev_last != FH_ROW_AFLOCK_TOGGLE || (cur_latch == 0u && cur_snap == FH_SNAP_OFF) ||
            cur_latch != 0u) {
            __atomic_store_n(&d->latch,       0u,           __ATOMIC_RELEASE);
            __atomic_store_n(&d->snap_preset, FH_SNAP_2_5M, __ATOMIC_RELEASE);
            __atomic_add_fetch(&d->snap_req_seq, 1u, __ATOMIC_ACQ_REL);
            fh_emit_toast(fh_snap_preset_toast(FH_SNAP_2_5M), UX_PRIO_ACTION, UX_ACCENT_CYAN, FH_TOAST_STD_MS);
        } else if (cur_snap == FH_SNAP_1_5M) {
            __atomic_store_n(&d->snap_preset, FH_SNAP_OFF, __ATOMIC_RELEASE);
            __atomic_store_n(&d->latch,       1u,          __ATOMIC_RELEASE);
            fh_emit_toast("AF-LOCK LATCHED \xC2\xB7 PRESS TO SNAP", UX_PRIO_ACTION, UX_ACCENT_GOLD, FH_TOAST_STD_MS);
        } else {
            u32 next_snap = fh_snap_next_preset(cur_snap);
            __atomic_store_n(&d->latch,       0u,        __ATOMIC_RELEASE);
            __atomic_store_n(&d->snap_preset, next_snap, __ATOMIC_RELEASE);
            __atomic_add_fetch(&d->snap_req_seq, 1u, __ATOMIC_ACQ_REL);
            fh_emit_toast(fh_snap_preset_toast(next_snap), UX_PRIO_ACTION,
                          (next_snap == FH_SNAP_HYP) ? UX_ACCENT_TEAL : UX_ACCENT_CYAN, FH_TOAST_STD_MS);
        }
        need_worker = 1u;
    } else {
        __atomic_store_n(&d->latch,       0u,          __ATOMIC_RELEASE);
        __atomic_store_n(&d->snap_preset, FH_SNAP_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->mode,        idx,         __ATOMIC_RELEASE);
        if (idx == FH_ROW_STANDARD) {
            fh_emit_toast("FOCUS HOLD \xC2\xB7 STANDARD (500MS)", UX_PRIO_ACTION, UX_ACCENT_TEAL, FH_TOAST_STD_MS);
        } else if (idx == FH_ROW_SPORTS) {
            fh_emit_toast("FOCUS HOLD \xC2\xB7 SPORTS (300MS)", UX_PRIO_ACTION, UX_ACCENT_TEAL, FH_TOAST_STD_MS);
        } else if (idx == FH_ROW_TIGHT) {
            fh_emit_toast("FOCUS HOLD \xC2\xB7 TIGHT (700MS)", UX_PRIO_ACTION, UX_ACCENT_TEAL, FH_TOAST_STD_MS);
        } else {
            fh_emit_toast("FOCUS HOLD \xC2\xB7 WATCH-ONLY LOG", UX_PRIO_ACTION, UX_ACCENT_CYAN, FH_TOAST_STD_MS);
        }
        need_worker = 1u;
    }

    fh_sync_natv_pill(d);
    if (need_worker) {
        if (!ensure_worker_started(d)) {
            (void)fh_worker_tick(d);
        }
    } else if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == FH_WORKER_STOPPED) {
        (void)fh_worker_tick(d);
    }
    return 1u;
}
