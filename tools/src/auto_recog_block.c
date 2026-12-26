/*
 * auto_recog_block.c -- Wave 33: Native Auto 6-Subject Recognition Switcher
 *                       (`auto_recog_c2_v1`, Levels 36/37/38, 0 B RX cave, 0 NVRAM)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) -- ARMv8.0-A Cortex-A53
 *
 * Executable-Proven Ver. 2.01 Architecture:
 *   - Drives Sony's built-in AI Processing Unit recognition target via mutex-wrapped
 *     Cetus IPC `PID_SET_DETECTION_TARGET_MODE` (`0x4103`, `appFw.so:0x034CC188` ->
 *     `0x03544A80`, enum converter `0x03524E28`, CP handler `cpapp:0x0035A2F4`)
 *     using Sony's monotonic Cetus `sub_id` generator (`appFw.so:0x0352D794`)
 *     AND volatile 0-NVRAM `appFw` PRM `0x68C` (`0x07E70A30`) + `PRM_MIRROR`
 *     (`0x02506FF0`) + `PRM_NOTIFY` (`0x02506218`) so LiveView OSD subject icons
 *     flip immediately and `appFw` never reverts CP back to Human!
 *   - Auto-enables Subject Recognition in AF (`PRM 0x7C4` @ `0x07E72E88`, `0=ON`,
 *     `1=OFF`) via `PID_SET_FACE_AF_MODE` (`0x40E8`, `appFw.so:0x034CC308`) +
 *     volatile PRM `0x7C4` sync when user had it Off, restoring cleanly on Off / L38.
 *   - Reads live Ver. 2.01 `appFw.so` & `libObj.so` telemetry (every VA prologue-guarded):
 *       * `PRM_system_mode`        `0x0285F040 -> 0x07E5D428` (2=Stills, 3=Movie, 4=PB)
 *       * `rec_status_master`      `0x0285C1B8 -> 0x07E54C20` (1..3 = active REC)
 *       * `rec_status_procam`      `0x0285C1E0 -> 0x07E54C38` (1..3 = active REC)
 *       * `subject_detection`      `0x02869B74 -> 0x07E70A30` (`PRM 0x68C`, 0..6)
 *       * `face_af_mode`           `0x0286C5C8 -> 0x07E72E88` (`PRM 0x7C4`, 0=ON, 1=OFF)
 *       * `af_lock_status`         `0x02860828 -> 0x07E65760` (`NID 0x2004 -> 0x0352110C`: ONLY 1=CMP!)
 *       * `eye_subject_lock`       `0x02860878 -> 0x07E657B0` (`NID 0x2004 -> 0x0352110C`: 1..2)
 *       * `af_tracking_status`     `0x02861A44 -> 0x07E668E8` (`NID 0x202D -> 0xE6`: 0=OFF, 1=ON)
 *       * `af_tracking_active`     `0x02879D2C -> 0x07E81F98` (`NID 0x202D -> 0xE6`: 0=OFF, 1=ON)
 *       * `frame_info_holder`      `0x035A60CC / 0x035A7088 -> 0x0955D6E0` (trylock `mgr+0x18`)
 *       * `libObj.so InfraInput`   `0x000CD77C / 0x000CE77C / 0x000CE7D0 -> 0x002EB6F8`
 *   - Exclusive Dead-Owner Donor Leaf: `0x05ADDDD8` (`didx=0x00A8`, `grp=167 < 1425`,
 *     `sid=0x058B`, 6 native rows `0x05A2D3F8..0x05A2D790` aliases `611..616`).
 *   - Safety: 0 B AP RX cave, 0 B CP RX cave, 0 NVRAM, 0 NAND, 0 paid licenses,
 *     0 FP/SIMD regs, 0 ADRP, 0 ARMv8.1 LSE, lock-free `ar_get()`, exact L38 restore!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "auto_recog_core.h"

typedef ar_u8  u8;
typedef ar_u16 u16;
typedef ar_u32 u32;
typedef ar_i32 i32;
typedef ar_u64 u64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef int   (*pt_mtx_op_t)(void *mtx);
typedef u32   (*cetus_sub_id_t)(void);
typedef void  (*prm_lock_t)(void *guard);
typedef void  (*prm_mirror_t)(u32 prm_id);
typedef void  (*prm_notify_t)(u32 prm_id);

/* Ver. 2.01 PID 0x4103 ABI (`appFw.so:0x034CC188 -> 0x03544A80`) */
struct ar_pid4103_in {
    u32 sub_id;   /* +0x00: monotonic Cetus req_id from `0x0352D794()` */
    u32 app_enum; /* +0x04: 0..6 (`model::setting_subject_detection_t`) */
};
_Static_assert(sizeof(struct ar_pid4103_in) == 8u, "ar_pid4103_in size");

/* Ver. 2.01 PID 0x40E8 ABI (`appFw.so:0x034CC308 -> 0x035445CC`, caller `0x034495A4`) */
struct ar_pid40e8_in {
    u32 sub_id;   /* +0x00: monotonic Cetus req_id */
    u32 mode;     /* +0x04: 0=ON, 1=OFF, 2=PRIORITY */
    u32 flag2;    /* +0x08: 0 */
    u32 pad;      /* +0x0c: 0 */
};
_Static_assert(sizeof(struct ar_pid40e8_in) == 16u, "ar_pid40e8_in size");

typedef void (*pid4103_t)(const struct ar_pid4103_in *in, u32 *out_err);
typedef void (*pid40e8_t)(const struct ar_pid40e8_in *in, u32 *out_err);

struct ar_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[28];
};

#include "auto_recog_pool.h"
#include "ux_toast_bus.h"

#define UX_SRC_AUTO_RECOG   35u
#define AR_TOAST_STD_MS     1400u
#define AR_TOAST_LOCK_MS    1500u

/* Linux AArch64 syscall numbers */
#define AR_NR_OPENAT        56L
#define AR_NR_CLOSE         57L
#define AR_NR_READ          63L
#define AR_NR_PWRITE64      68L
#define AR_NR_NANOSLEEP     101L
#define AR_NR_CLOCK_GETTIME 113L
#define AR_AT_FDCWD         (-100L)
#define AR_O_RDONLY         0L
#define AR_O_RDWR           2L

/* 64-byte RX block header at offset 0x00 (reclaim_pb_loader.c compatible: +0x34 = e_putback) */
struct ar_hdr {
    u32 magic;      /* +0x00: 'ARRG' (0x47525241) */
    u32 ver;        /* +0x04: 1 */
    u64 base;       /* +0x08: appFw.so load base (patched by L37 loader) */
    u64 data;       /* +0x10: 4096 B RW data page (patched by L37 loader) */
    u32 e_avail;    /* +0x18 */
    u32 e_get;      /* +0x1c */
    u32 e_set;      /* +0x20 */
    u32 e_commit;   /* +0x24 */
    u32 rows;       /* +0x28: AR_NROWS (6) */
    u32 nrows;      /* +0x2c: AR_NROWS (6) */
    u32 e_cond;     /* +0x30 */
    u32 e_putback;  /* +0x34: synchronous L38 teardown (`ar_teardown_sync`) */
    u32 e_worker;   /* +0x38: detached 10 Hz worker (`ar_worker_main`) */
    u32 pad0;       /* +0x3c */
};
_Static_assert(sizeof(struct ar_hdr) == 64u, "ar_hdr must be 64 B");

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct ar_hdr H = {
    0x47525241u, 1u, 0ULL, 0ULL,
    0u, 0u, 0u, 0u, AR_NROWS, AR_NROWS, 0u, 0u, 0u, 0u
};

/* 4096 B volatile RW data page layout (zero-initialized by L37 loader) */
struct ar_data {
    u32 staged;          /* +0x00 */
    u32 gets;            /* +0x04 */
    u32 commits;         /* +0x08 */
    u32 last;            /* +0x0c */
    u32 label;           /* +0x10 */
    u32 label_id;        /* +0x14 */
    u32 err;             /* +0x18 */
    u32 shutdown;        /* +0x1c */
    u32 worker_state;    /* +0x20 */
    u32 mode;            /* +0x24 */
    u32 manual_step_req; /* +0x28 */
    u32 teardown_done;   /* +0x2c */
    u32 ipc_calls;       /* +0x30 */
    u32 ipc_errors;      /* +0x34 */
    u32 last_target;     /* +0x38 */
    u32 last_sysmode;    /* +0x3c */
    u32 last_s1;         /* +0x40 */
    u32 last_af_on;      /* +0x44 */
    u32 last_face;       /* +0x48 */
    u32 last_track;      /* +0x4c */
    u32 ticks;           /* +0x50 */
    u32 worker_spawns;   /* +0x54 */
    u32 worker_exits;    /* +0x58 */
    u32 trk_fresh_ttl;   /* +0x5c */
    ar_fsm_t fsm;        /* +0x60..+0xa3 (68 B) */
    u32 face_fresh_ttl;  /* +0xa4 */
    u32 ring_hits;       /* +0xa8 */
    u32 last_face_af;    /* +0xac */
    u32 prm_sync_calls;  /* +0xb0 */
    u32 wakeup_calls;    /* +0xb4 */
    u64 libobj_base;     /* +0xb8 */
    u64 prev_trk_ts;     /* +0xc0 */
    u64 prev_face_ts;    /* +0xc8 */
    u64 fn_mtx_trylock;  /* +0xd0 */
    u64 fn_mtx_unlock;   /* +0xd8 */
    u64 rec[AR_NLABELS * 2u];
};
_Static_assert(sizeof(struct ar_data) <= 4096u, "ar_data fits in 4096 B page");

void *ar_worker_main(void *arg);

#ifndef HOST_TEST
#define DATA() ((volatile struct ar_data *)(H.data))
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
    (void)sc2(AR_NR_NANOSLEEP, (long)&ts, 0L);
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

static void request_appfw_redraw(void) {
    volatile struct ar_data *d = DATA();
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

static void ar_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(H.base, UX_SRC_AUTO_RECOG, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    request_appfw_redraw();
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
    long fd = sc3(AR_NR_OPENAT, AR_AT_FDCWD, (long)s_maps, AR_O_RDONLY);
    if (fd < 0L) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        long r = sc3(AR_NR_READ, fd, (long)rbuf, (long)sizeof(rbuf));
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
    (void)sc1(AR_NR_CLOSE, fd);
    return found;
}

static u64 ensure_libobj_base(volatile struct ar_data *d) {
    u64 lb = d->libobj_base;
    if (lb >= 0x10000ULL) return lb;
    lb = find_libobj_base();
    if (lb >= 0x10000ULL) d->libobj_base = lb;
    return lb;
}

static void ensure_mtx_fns(volatile struct ar_data *d) {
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

/* 0-NVRAM Volatile appFw PRM mirror + observer notify (updates LiveView OSD icon immediately!) */
__attribute__((noinline))
static void hw_sync_prm_volatile(volatile struct ar_data *d, u32 prm_id, u64 val_off, u64 meta_off, u32 val) {
    if (!camera_runtime_ready()) return;
    if (!prologue_ok(H.base, APPFW_PRM_LOCK,   G_PRM_LOCK,   6u)) return;
    if (!prologue_ok(H.base, APPFW_PRM_UNLOCK, G_PRM_UNLOCK, 6u)) return;

    u64 lock_guard[4];
    volatile u64 *lg = (volatile u64 *)lock_guard;
    for (u32 i = 0u; i < 4u; i++) lg[i] = 0ULL;

    APPFW_FN(prm_lock_t, APPFW_PRM_LOCK)(lock_guard);
    ar_prm_write_pair_u32((volatile u32 *)(H.base + val_off),
                          (volatile u32 *)(H.base + meta_off), val);
    APPFW_FN(prm_lock_t, APPFW_PRM_UNLOCK)(lock_guard);

    if (prologue_ok(H.base, APPFW_PRM_MIRROR, G_PRM_MIRROR, 6u)) {
        APPFW_FN(prm_mirror_t, APPFW_PRM_MIRROR)(prm_id);
    }
    if (prologue_ok(H.base, APPFW_PRM_NOTIFY, G_PRM_NOTIFY, 2u)) {
        APPFW_FN(prm_notify_t, APPFW_PRM_NOTIFY)(prm_id);
    }
    d->prm_sync_calls++;
}

__attribute__((noinline))
static u32 hw_probe_live_rings(volatile struct ar_data *d) {
    if (!prologue_ok(H.base, APPFW_FACETRK_GETINST, G_FACETRK_GETINST, 8u) ||
        !prologue_ok(H.base, APPFW_FACETRK_UPDATE,  G_FACETRK_UPDATE,  8u)) {
        return 0u;
    }
    u8 guard = __atomic_load_n((const volatile u8 *)(H.base + APPFW_FACETRK_GUARD), __ATOMIC_ACQUIRE);
    if ((guard & 1u) == 0u) return 0u;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_FACETRK_MGR_PTR);
    if (mgr < 0x10000ULL) return 0u;

    ensure_mtx_fns(d);
    if (d->fn_mtx_trylock < 0x10000ULL || d->fn_mtx_unlock < 0x10000ULL) return 0u;

    pt_mtx_op_t p_trylock = (pt_mtx_op_t)d->fn_mtx_trylock;
    pt_mtx_op_t p_unlock  = (pt_mtx_op_t)d->fn_mtx_unlock;
    void *mtx = (void *)(mgr + 0x18ULL);
    if (p_trylock(mtx) != 0) {
        return (d->trk_fresh_ttl > 0u || d->face_fresh_ttl > 0u) ? 1u : 0u;
    }

    u64 trk_ptr  = *(const volatile u64 *)(mgr + 0x00ULL);
    u64 face_ptr = *(const volatile u64 *)(mgr + 0x08ULL);
    u64 p_trk_ts = d->prev_trk_ts, p_face_ts = d->prev_face_ts;
    u32 trk_ttl  = d->trk_fresh_ttl, face_ttl = d->face_fresh_ttl;
    u32 fresh = ar_check_ring_box_fresh(
        (trk_ptr  >= 0x10000ULL) ? (const volatile u8 *)trk_ptr  : (const volatile u8 *)0,
        (face_ptr >= 0x10000ULL) ? (const volatile u8 *)face_ptr : (const volatile u8 *)0,
        &p_trk_ts, &trk_ttl, &p_face_ts, &face_ttl);

    (void)p_unlock(mtx);

    d->prev_trk_ts    = p_trk_ts;
    d->trk_fresh_ttl  = trk_ttl;
    d->prev_face_ts   = p_face_ts;
    d->face_fresh_ttl = face_ttl;
    if (fresh) d->ring_hits++;
    return fresh;
}

__attribute__((noinline))
static void hw_read_telemetry(ar_telemetry_t *tel) {
    volatile struct ar_data *d = DATA();
    tel->sysmode        = 2u;
    tel->rec_active     = 0u;
    tel->s1_held        = 0u;
    tel->af_on_held     = 0u;
    tel->tracking_on    = 0u;
    tel->face_detected  = 0u;
    tel->current_target = AR_SUBJ_HUMAN;
    tel->face_af_mode   = AR_FACE_AF_ON;

    if (!camera_runtime_ready()) return;

    if (prologue_ok(H.base, APPFW_GETTER_SYSMODE, G_SYSMODE, 5u)) {
        tel->sysmode = *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
    }
    {
        u32 rec = 0u;
        if (prologue_ok(H.base, APPFW_GETTER_RECSTAT_MASTER, G_RECSTAT_MASTER, 5u)) {
            u32 st = *(const volatile u32 *)(H.base + APPFW_RECSTAT_MASTER_OFF);
            if (st >= 1u && st <= 3u) rec = 1u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_RECSTAT, G_RECSTAT, 5u)) {
            u32 st = *(const volatile u32 *)(H.base + APPFW_RECSTAT_OFF);
            if (st >= 1u && st <= 3u) rec = 1u;
        }
        tel->rec_active = rec;
    }
    if (prologue_ok(H.base, APPFW_GETTER_SUBJ_DET, G_SUBJ_DET, 5u)) {
        u32 t = *(const volatile u32 *)(H.base + APPFW_SUBJ_DET_OFF);
        tel->current_target = ar_clamp_subj(t);
    }
    if (prologue_ok(H.base, APPFW_GETTER_FACE_AF, G_FACE_AF, 5u)) {
        tel->face_af_mode = *(const volatile u32 *)(H.base + APPFW_FACE_AF_OFF);
    }

    /* Live S1 & AF-ON physical half-press keys via read-only Ver. 2.01 libObj.so InfraInput cache */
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
            if (ar_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, AR_PHY_KEY_S1_HALF) ||
                ar_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, AR_PHY_KEY_VGRIP_S1)) {
                tel->s1_held = 1u;
            }
            if (ar_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, AR_PHY_KEY_AF_ON)) {
                tel->af_on_held = 1u;
            }
        }
    }

    /* Live CP AF Tracking status (`NID_TRACKING_STATUS 0x202D -> Event 0xE6 -> 0x03519E2C`: 0=OFF, 1=ON) */
    u32 trk = 0u;
    if (prologue_ok(H.base, APPFW_GETTER_TRACK_STAT, G_TRACK_STAT, 5u)) {
        if (*(const volatile u32 *)(H.base + APPFW_TRACK_STAT_OFF) == 1u) trk = 1u;
    }
    if (prologue_ok(H.base, APPFW_GETTER_TRACK_ACTIVE, G_TRACK_ACTIVE, 5u)) {
        if (*(const volatile u32 *)(H.base + APPFW_TRACK_ACTIVE_OFF) == 1u) trk = 1u;
    }
    tel->tracking_on = trk;

    /* Strict Ver. 2.01 Subject/Eye/AF Lock (`NID 0x2004 -> 0x0352110C`: ONLY 1=CMP, NOT 4=UNFOCUSING!) + live ring */
    u32 det = 0u;
    if (prologue_ok(H.base, APPFW_GETTER_EYE_LOCK, G_EYE_LOCK, 5u)) {
        u32 el = *(const volatile u32 *)(H.base + APPFW_EYE_LOCK_OFF);
        if (el == 1u || el == 2u) det = 1u;
    }
    if (prologue_ok(H.base, APPFW_GETTER_AF_LOCK, G_AF_LOCK, 5u)) {
        u32 al = *(const volatile u32 *)(H.base + APPFW_AF_LOCK_OFF);
        if (ar_af_lock_is_locked(al)) det = 1u;
    }
    if (hw_probe_live_rings(d) != 0u) det = 1u;
    tel->face_detected = det;
}

__attribute__((noinline))
static int hw_set_target(u32 app_enum) {
    volatile struct ar_data *d = DATA();
    if (app_enum >= AR_SUBJ_COUNT) return 0;
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_4103, G_PID_4103, 6u)) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;

    struct ar_pid4103_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id   = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.app_enum = app_enum;
    APPFW_FN(pid4103_t, APPFW_PID_4103)(&in, &out_err);
    if (out_err != 0u) return 0;

    /* Volatile 0-NVRAM sync of appFw PRM 0x68C + LiveView OSD observer notify */
    if (prologue_ok(H.base, APPFW_GETTER_SUBJ_DET, G_SUBJ_DET, 5u) &&
        prologue_ok(H.base, APPFW_GETTER_SUBJ_META, G_SUBJ_META, 5u)) {
        hw_sync_prm_volatile(d, 0x068Cu, APPFW_SUBJ_DET_OFF, APPFW_SUBJ_META_OFF, app_enum);
    }
    return 1;
}

__attribute__((noinline))
static int hw_set_face_af_mode(u32 mode_val) {
    volatile struct ar_data *d = DATA();
    if (mode_val > 2u) return 0;
    if (!camera_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_PID_40E8, G_PID_40E8, 6u)) return 0;
    if (!prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;

    struct ar_pid40e8_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.mode   = mode_val;
    in.flag2  = 0u;
    in.pad    = 0u;
    APPFW_FN(pid40e8_t, APPFW_PID_40E8)(&in, &out_err);
    if (out_err != 0u) return 0;

    /* Volatile 0-NVRAM sync of appFw PRM 0x7C4 + LiveView OSD observer notify */
    if (prologue_ok(H.base, APPFW_GETTER_FACE_AF, G_FACE_AF, 5u) &&
        prologue_ok(H.base, APPFW_GETTER_FACE_AF_META, G_FACE_AF_META, 5u)) {
        hw_sync_prm_volatile(d, 0x07C4u, APPFW_FACE_AF_OFF, APPFW_FACE_AF_META_OFF, mode_val);
    }
    return 1;
}

__attribute__((noinline))
static int spawn_ar_worker(void) {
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
            (void)p_ad(attr_buf, 1); /* PTHREAD_CREATE_DETACHED */
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, ar_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (const void *)0, ar_worker_main, (void *)0);
        if (rc == 0 && p_pd && tid) (void)p_pd(tid);
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_pm[] = "/proc/self/mem";
    volatile struct ar_data *d = DATA();
    u64 lb = ensure_libobj_base(d);
    if (!lb) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < AR_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + AR_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + AR_LABELS[i].va_b);
        if ((cur_a != AR_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != AR_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[AR_NLABELS];
    for (u32 i = 0u; i < AR_NLABELS; i++) {
        int id = mk((void *)table, AR_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(AR_NR_OPENAT, AR_AT_FDCWD, (long)s_pm, AR_O_RDWR);
    if (fd < 0L) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < AR_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(AR_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + AR_LABELS[i].va_a)) != 4L ||
            sc4(AR_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + AR_LABELS[i].va_b)) != 4L) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(AR_NR_CLOSE, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct ar_data g_ar_host_data;
#define DATA() ((volatile struct ar_data *)&g_ar_host_data)

extern void ar_host_sleep_ms(u32 ms);
extern void ar_host_read_telemetry(ar_telemetry_t *tel);
extern int  ar_host_set_target(u32 app_enum);
extern int  ar_host_set_face_af_mode(u32 mode_val);
extern void ar_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int  ar_host_spawn_worker(void);
extern u32  ar_host_label_make(void);

static void sleep_ms(u32 ms) { ar_host_sleep_ms(ms); }
static void hw_read_telemetry(ar_telemetry_t *tel) { ar_host_read_telemetry(tel); }
static int  hw_set_target(u32 app_enum) { return ar_host_set_target(app_enum); }
static int  hw_set_face_af_mode(u32 mode_val) { return ar_host_set_face_af_mode(mode_val); }
static void ar_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_AUTO_RECOG, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    ar_host_emit_toast(msg, prio, accent, dur_ms);
}
static int  spawn_ar_worker(void) { return ar_host_spawn_worker(); }
static u32  label_make(void) { return ar_host_label_make(); }
#endif

static void emit_subject_toast(u32 subj, u32 is_lock) {
    u32 prio   = UX_PRIO_ACTION;
    u32 accent = is_lock ? UX_ACCENT_TEAL : UX_ACCENT_CYAN;
    u32 dur    = is_lock ? AR_TOAST_LOCK_MS : AR_TOAST_STD_MS;
    if (is_lock) {
        switch (subj) {
            case AR_SUBJ_HUMAN:       ar_emit_toast("AI \xC2\xB7 LOCKED HUMAN",     prio, accent, dur); break;
            case AR_SUBJ_ANIMAL_BIRD: ar_emit_toast("AI \xC2\xB7 LOCKED ANI/BIRD",  prio, accent, dur); break;
            case AR_SUBJ_ANIMAL:      ar_emit_toast("AI \xC2\xB7 LOCKED ANIMAL",    prio, accent, dur); break;
            case AR_SUBJ_BIRD:        ar_emit_toast("AI \xC2\xB7 LOCKED BIRD",      prio, accent, dur); break;
            case AR_SUBJ_INSECT:      ar_emit_toast("AI \xC2\xB7 LOCKED INSECT",    prio, accent, dur); break;
            case AR_SUBJ_CAR_TRAIN:   ar_emit_toast("AI \xC2\xB7 LOCKED CAR/TRAIN", prio, accent, dur); break;
            case AR_SUBJ_AIRPLANE:    ar_emit_toast("AI \xC2\xB7 LOCKED AIRPLANE",  prio, accent, dur); break;
            default: break;
        }
    } else {
        switch (subj) {
            case AR_SUBJ_HUMAN:       ar_emit_toast("AI \xC2\xB7 HUMAN",     prio, accent, dur); break;
            case AR_SUBJ_ANIMAL_BIRD: ar_emit_toast("AI \xC2\xB7 ANI/BIRD",  prio, accent, dur); break;
            case AR_SUBJ_ANIMAL:      ar_emit_toast("AI \xC2\xB7 ANIMAL",    prio, accent, dur); break;
            case AR_SUBJ_BIRD:        ar_emit_toast("AI \xC2\xB7 BIRD",      prio, accent, dur); break;
            case AR_SUBJ_INSECT:      ar_emit_toast("AI \xC2\xB7 INSECT",    prio, accent, dur); break;
            case AR_SUBJ_CAR_TRAIN:   ar_emit_toast("AI \xC2\xB7 CAR/TRAIN", prio, accent, dur); break;
            case AR_SUBJ_AIRPLANE:    ar_emit_toast("AI \xC2\xB7 AIRPLANE",  prio, accent, dur); break;
            default: break;
        }
    }
}

static int ar_worker_tick(volatile struct ar_data *d) {
    u32 shut = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
    u32 want = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 step = __atomic_exchange_n(&d->manual_step_req, 0u, __ATOMIC_ACQ_REL);

    ar_telemetry_t tel;
    hw_read_telemetry(&tel);
    d->last_sysmode = tel.sysmode;
    d->last_s1      = tel.s1_held;
    d->last_af_on   = tel.af_on_held;
    d->last_face    = tel.face_detected;
    d->last_track   = tel.tracking_on;
    d->last_target  = tel.current_target;
    d->last_face_af = tel.face_af_mode;

    ar_fsm_t local_fsm;
    {
        const volatile u8 *sp = (const volatile u8 *)&d->fsm;
        u8 *dp = (u8 *)&local_fsm;
        for (u32 i = 0u; i < (u32)sizeof(local_fsm); i++) dp[i] = sp[i];
    }

    ar_actions_t act;
    ar_fsm_step(&local_fsm, want, step, shut, &tel, &act);

    if (act.do_set_face_af) {
        if (hw_set_face_af_mode(act.new_face_af)) {
            d->ipc_calls++;
            d->last_face_af = act.new_face_af;
        } else {
            d->ipc_errors++;
            d->err = 11u;
        }
    }
    if (act.do_set_target) {
        if (hw_set_target(act.new_target)) {
            d->ipc_calls++;
            d->last_target = act.new_target;
        } else {
            d->ipc_errors++;
            d->err = 10u;
        }
    }
    if (act.do_toast_subject) {
        emit_subject_toast(act.new_target, act.toast_is_lock);
    }

    {
        const u8 *sp = (const u8 *)&local_fsm;
        volatile u8 *dp = (volatile u8 *)&d->fsm;
        for (u32 i = 0u; i < (u32)sizeof(local_fsm); i++) dp[i] = sp[i];
    }

    d->ticks++;
    if (shut != 0u) {
        __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
        return 0;
    }
    return (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != AR_ROW_OFF ||
            __atomic_load_n(&d->manual_step_req, __ATOMIC_ACQUIRE) != 0u ||
            local_fsm.saved_valid != 0u ||
            local_fsm.saved_face_af_valid != 0u) ? 1 : 0;
}

/* Synchronous Level 38 Put-Back hook (header +0x34) */
__attribute__((used, noinline))
void ar_teardown_sync(void) {
    volatile struct ar_data *d = DATA();
    __atomic_store_n(&d->mode,            AR_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->manual_step_req, 0u,         __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown,        1u,         __ATOMIC_RELEASE);

    for (u32 i = 0u; i < 15u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == AR_WORKER_STOPPED) break;
        sleep_ms(20u);
    }
    if (__atomic_load_n(&d->teardown_done, __ATOMIC_ACQUIRE) == 0u) {
        (void)ar_worker_tick(d);
    }
    __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
}

__attribute__((used))
void *ar_worker_main(void *arg) {
    (void)arg;
    volatile struct ar_data *d = DATA();
    __atomic_store_n(&d->worker_state, AR_WORKER_RUNNING, __ATOMIC_RELEASE);

    u32 resume_settle = 0u;
#ifndef HOST_TEST
    long prev_susp = -1L;
#endif

    for (;;) {
#ifndef HOST_TEST
        {
            struct { volatile long sec; volatile long nsec; } tb, tm;
            tb.sec = 0L; tb.nsec = 0L; tm.sec = 0L; tm.nsec = 0L;
            if (sc2(AR_NR_CLOCK_GETTIME, 7L /* CLOCK_BOOTTIME */, (long)&tb) == 0L &&
                sc2(AR_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&tm) == 0L) {
                long susp = ((tb.sec - tm.sec) << 10) + ((tb.nsec - tm.nsec) >> 20);
                if (prev_susp >= 0L && susp > prev_susp + 512L) {
                    resume_settle = 15u; /* 1.5 s wake-settle after Linux suspend */
                }
                prev_susp = susp;
            }
        }
#endif
        if (resume_settle > 0u && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
            resume_settle--;
            sleep_ms(AR_TICK_MS);
            continue;
        }
        if (!ar_worker_tick(d)) break;
        sleep_ms(AR_TICK_MS);
    }

    __atomic_store_n(&d->worker_state, AR_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

static void ensure_labels(void) {
    volatile struct ar_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static int ensure_worker_started(volatile struct ar_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 wst = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (wst == AR_WORKER_RUNNING || wst == AR_WORKER_STARTING) return 1;
    u32 exp = AR_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, AR_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_ar_worker()) {
            d->worker_spawns++;
            return 1;
        }
        __atomic_store_n(&d->worker_state, AR_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
    return (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != AR_WORKER_STOPPED) ? 1 : 0;
}

/* 5 Native Menu Callbacks (`ar_avail` pinned @ +0x40; `ar_get` 100% lock-free!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ar_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED */
}

__attribute__((used, noinline))
u32 ar_cond(void) {
    ensure_labels();
    return 1u; /* 1 = VISIBLE */
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr -- Capstone audited!) */
__attribute__((used, noinline))
u32 ar_get(void) {
    volatile struct ar_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= AR_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < AR_NROWS) ? last : 0u;
}

__attribute__((used, noinline))
void ar_set(u32 raw_val) {
    volatile struct ar_data *d = DATA();
    ensure_labels();
    if (raw_val < AR_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 ar_commit(u32 alias) {
    volatile struct ar_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < AR_NROWS; i++) {
        if (AR_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= AR_NROWS && st >= 1u && st <= AR_NROWS) {
        idx = st - 1u;
    }
    if (idx >= AR_NROWS) return 0u;

    u32 need_worker = 0u;
    if (idx == AR_ROW_OFF) {
        d->last = AR_ROW_OFF;
        __atomic_store_n(&d->mode,            AR_ROW_OFF, __ATOMIC_RELEASE);
        __atomic_store_n(&d->manual_step_req, 0u,         __ATOMIC_RELEASE);
        ar_emit_toast("AI AUTO SUBJECT \xC2\xB7 OFF", UX_PRIO_ACTION, UX_ACCENT_SLATE, AR_TOAST_STD_MS);
    } else if (idx == AR_ROW_CYCLE_NOW) {
        d->last = idx;
        if (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == AR_ROW_OFF) {
            __atomic_store_n(&d->mode, AR_ROW_AUTO_LIVE, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&d->manual_step_req, 1u, __ATOMIC_RELEASE);
        need_worker = 1u;
    } else {
        d->last = idx;
        __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
        if (idx == AR_ROW_AUTO_LIVE) {
            ar_emit_toast("AI AUTO \xC2\xB7 6-SUBJ (LIVE)", UX_PRIO_ACTION, UX_ACCENT_GOLD, AR_TOAST_STD_MS);
        } else if (idx == AR_ROW_AUTO_S1) {
            ar_emit_toast("AI AUTO \xC2\xB7 6-SUBJ (S1 SAVE)", UX_PRIO_ACTION, UX_ACCENT_TEAL, AR_TOAST_STD_MS);
        } else if (idx == AR_ROW_WILDLIFE) {
            ar_emit_toast("AI AUTO \xC2\xB7 PEOPLE+WILDLIFE", UX_PRIO_ACTION, UX_ACCENT_TEAL, AR_TOAST_STD_MS);
        } else {
            ar_emit_toast("AI AUTO \xC2\xB7 VEHICLES (LIVE)", UX_PRIO_ACTION, UX_ACCENT_CYAN, AR_TOAST_STD_MS);
        }
        need_worker = 1u;
    }

    if (need_worker) {
        if (!ensure_worker_started(d)) {
            (void)ar_worker_tick(d);
        }
    } else if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == AR_WORKER_STOPPED) {
        (void)ar_worker_tick(d);
    }
    return 1u;
}
