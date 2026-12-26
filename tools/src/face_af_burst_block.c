/*
 * face_af_burst_block.c -- Wave 37 Module 2: Face-Only Video AF Hold + Smart Burst Buffer Throttle
 *                          Level 36/37/38 Freestanding PIC Block (`face_af_burst_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions, 0 Hijacks):
 *   - Donor Leaf : 0x05AB8850 (didx=0x0291, grp=648, sid=0x06F1, en9=0->1, nrows=3->6,
 *                  0 Tab refs, dead parent 0x027F vis4c=0/vis4e=0, native scr=(0x02E1,0x04B7),
 *                  native stmv=[1,1], +0x70=0x01BF20E0, +0xBC=0x0B81!)
 *   - Dead Rows  : 6 sole-owned rows from untouched en9=0 leaf 0x01A9 r[0..5] @ 0x0599EBB8
 *                  (aliases 1450..1455, RB-tree 416 -> 648!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP footprint (100% Wake-Heal compatible!)
 *   - Volatile   : 0 NAND, 0 NVRAM! Uses ONLY Ver. 2.01 volatile Cetus IPCs:
 *                  - `PID_SET_FOCUS_HOLD_MODE` (`0x406F @ 0x034CC508 -> 0x03543E38`)
 *                  - `PID_SET_DRIVE_MODE` (`0x4008 @ 0x034CD108 -> 0x035427E0 -> set_drive_mode_i @ 0x0351DCA8`)
 *                  Guaranteed clean restore on Movie/Stills exit, MF, Menu, Off, AND L38 Put-Back!
 *   - ISA Safety : 0 R_AARCH64_ABS64/RELATIVE, 0 Section 1B internal ASCII ptrs,
 *                  0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith, lock-free `fafb_get()`!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "face_af_burst_core.h"

typedef fafb_u8  u8;
typedef fafb_u16 u16;
typedef fafb_u32 u32;
typedef fafb_i32 i32;
typedef fafb_u64 u64;
typedef long long i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u32   (*cetus_sub_id_t)(void);
typedef void  (*pid406f_t)(const void *in, u32 *out_err);
typedef void  (*pid4008_t)(const void *in, u32 *out_err);
typedef int   (*pt_mtx_op_t)(void *mtx);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct fafb_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

/* Exact Ver. 2.01 PID 0x406F (8 B) & PID 0x4008 (28 B) volatile Cetus IPC structs */
struct fafb_pid406f_in {
    u32 sub_id;     /* +0x00: monotonic req_id from 0x0352D794() */
    u32 mode;       /* +0x04: 0 = release AF-Hold, 1 = engage AF-Hold */
};
_Static_assert(sizeof(struct fafb_pid406f_in) == 8u, "pid406f_in must be 8 B");

struct fafb_pid4008_in {
    u32 sub_id;              /* +0x00: monotonic req_id from 0x0352D794() */
    u32 drive_mode;          /* +0x04: 0 = Single Shooting, 1 = Continuous Shooting */
    u32 cont_shooting;       /* +0x08: 0=Hi+ (wire 3), 1=Hi (wire 0), 2=Mid (wire 1), 3=Lo (wire 2) */
    u32 cont_self_timer;     /* +0x0C: 0 (unused when drive_mode in {0,1}) */
    u32 bracket_single;      /* +0x10: 0 */
    u32 cont_bracket;        /* +0x14: 0 */
    u32 focus_bracket_shots; /* +0x18: 0 */
};
_Static_assert(sizeof(struct fafb_pid4008_in) == 28u, "pid4008_in must be 28 B");

#ifndef HOST_TEST
#include "face_af_burst_pool.h"
#else
#ifndef FAFB_NLABELS
#define FAFB_NLABELS 7u
#define FAFB_LEAF_SID 0x06F1u
static const u32 FAFB_ALIASES[FAFB_NROWS] = { 1450u, 1451u, 1452u, 1453u, 1454u, 1455u };
#endif
#endif

#include "ux_toast_bus.h"

#define FAFB_WORKER_STOPPED     0u
#define FAFB_WORKER_STARTING    1u
#define FAFB_WORKER_RUNNING     2u
#define FAFB_PEER_TELEM_OFF     0x0200u

/* Exact hardware-verified Ver. 2.01 ScreenManager SID bitmasks (matches xpan_stills / raw_stack) */
#define FAFB_LCD_SID_MASK       0x00805A2Du /* SIDs {0,2,3,5,9,11,12,14,23} */
#define FAFB_EVF_SID_MASK       0x01002412u /* SIDs {1,4,10,13,24} */
#define FAFB_MAG_SID_MASK       0x001F8000u /* SIDs {15,16,17,18,19,20} */

/* Linux AArch64 syscalls */
#define FAFB_AT_FDCWD           (-100L)
#define FAFB_O_RDONLY           0L
#define FAFB_O_RDWR             2L
#define FAFB_NR_OPENAT          56L
#define FAFB_NR_CLOSE           57L
#define FAFB_NR_READ            63L
#define FAFB_NR_PWRITE64        68L
#define FAFB_NR_NANOSLEEP       101L
#define FAFB_NR_CLOCK_GETTIME   113L

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct fafb_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: fafb_worker_main */
    u32 e_putback;      /* +0x34: fafb_putback (invoked by reclaim_pb_loader L38!) */
    u32 peer_magic;     /* +0x38: 'FAFB' */
    u32 peer_data_off;  /* +0x3c: FAFB_PEER_TELEM_OFF (0x0200) */
};
_Static_assert(sizeof(struct fafb_hdr) == 0x40u, "fafb_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct fafb_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct fafb_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct fafb_data {
    /* 0x00..0x4f: Level 36 20-word telemetry block (dw[0..19]) */
    u32 staged;            /* dw[0]  +0x00 */
    u32 gets;              /* dw[1]  +0x04 */
    u32 commits;           /* dw[2]  +0x08 */
    u32 last;              /* dw[3]  +0x0c */
    u32 label;             /* dw[4]  +0x10 */
    u32 label_id;          /* dw[5]  +0x14 */
    u32 err;               /* dw[6]  +0x18 */
    u32 shutdown;          /* dw[7]  +0x1c */
    u32 worker_state;      /* dw[8]  +0x20 */
    u32 mode;              /* dw[9]  +0x24 */
    u32 af_state;          /* dw[10] +0x28 */
    u32 af_holding;        /* dw[11] +0x2c */
    u32 holds_engaged;     /* dw[12] +0x30 */
    u32 holds_released;    /* dw[13] +0x34 */
    u32 burst_state;       /* dw[14] +0x38 */
    u32 burst_pct;         /* dw[15] +0x3c */
    u32 burst_rem;         /* dw[16] +0x40 */
    u32 burst_throttled;   /* dw[17] +0x44 */
    u32 throttle_events;   /* dw[18] +0x48 */
    u32 ipc_calls;         /* dw[19] +0x4c */

    /* Extended volatile runtime state */
    u32 worker_spawns;
    u32 worker_exits;
    u32 redraw_calls;
    u32 ticks;
    u32 last_sm;
    u32 last_rec;
    u32 face_ttl;
    u32 trk_ttl;
    u32 mode_seq;
    u32 applied_seq;
    u64 libobj_base;
    u64 fn_mtx_trylock;
    u64 fn_mtx_unlock;
    u64 prev_face_ts;
    u64 prev_trk_ts;
    u64 rec[2u * FAFB_NLABELS];
    /* Pad precisely to +0x0200 for peer HUD telemetry! */
    u8  pad_to_peer[FAFB_PEER_TELEM_OFF - (0x50u + 10u * 4u + 5u * 8u + 14u * 8u)];
    fafb_peer_telem_t peer; /* +0x0200 exact! */
    fafb_face_state_t face;
    fafb_burst_state_t burst;
};
_Static_assert(__builtin_offsetof(struct fafb_data, peer) == FAFB_PEER_TELEM_OFF, "fafb_data.peer @ +0x0200");
_Static_assert(sizeof(struct fafb_data) <= 4096u, "fafb_data fits in 4 KB page");

#if !defined(HOST_TEST) && !defined(__APPLE__)
#define FAFB_SEC(s) __attribute__((section(s), noinline, used))
#else
#define FAFB_SEC(s) __attribute__((noinline))
#endif

void *fafb_worker_main(void *arg);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct fafb_hdr H = {
    FAFB_MAGIC, FAFB_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, FAFB_NROWS, 0u, 0u,
    FAFB_MAGIC, FAFB_PEER_TELEM_OFF
};

#define DATA()           ((volatile struct fafb_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))

static inline i64 fafb_sc(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0" : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return (i64)x0;
}

static void fafb_zero(void *dst, u32 n) {
    volatile u8 *p = (volatile u8 *)dst;
    for (u32 i = 0u; i < n; i++) p[i] = 0u;
}

static void fafb_copy_to_vol(volatile void *dst, const void *src, u32 n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8    *s = (const u8 *)src;
    for (u32 i = 0u; i < n; i++) d[i] = s[i];
}

static void fafb_copy_cstr(volatile char *dst, u32 cap, const char *src) {
    u32 i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

static const char *fafb_zstr_nth_tgt(const char *pool, u32 idx) {
    const char *p = pool;
    while (idx > 0u) {
        while (*p != '\0') p++;
        p++;
        idx--;
    }
    return p;
}

static void fafb_sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)fafb_sc(FAFB_NR_NANOSLEEP, (long)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u64 fafb_mono_ms(void) {
    struct { long sec; long nsec; } tm;
    tm.sec = 0L; tm.nsec = 0L;
    if (fafb_sc(FAFB_NR_CLOCK_GETTIME, 1L, (long)&tm, 0L, 0L, 0L, 0L) != 0) return 0ULL;
    return (u64)tm.sec * 1000ULL + (u64)(tm.nsec / 1000000L);
}

static int fafb_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* Guarded dlsym: checks BOTH APPFW_DLSYM prologue AND APPFW_DLSYM_GOT (0x05BC1C10) >= 0x10000! */
__attribute__((noinline))
static void *fafb_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!fafb_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static int fafb_camera_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!fafb_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    return 1;
}

__attribute__((noinline))
static void fafb_request_appfw_redraw(volatile struct fafb_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!fafb_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->redraw_calls++;
            return;
        }
    }
}

static void fafb_emit_toast(volatile struct fafb_data *d, const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL && msg && msg[0]) {
        (void)ux_post_toast(H.base, UX_SRC_FACE_AF, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
        fafb_request_appfw_redraw(d);
    }
}

static u32 fafb_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!fafb_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static u32 fafb_read_u8_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!fafb_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return (u32)(*(const volatile u8 *)(H.base + ram_off));
}

static int fafb_is_liveview_sid(u32 sid) {
    if (sid >= 32u) return 0;
    return (((1u << sid) & (FAFB_LCD_SID_MASK | FAFB_EVF_SID_MASK)) != 0u) ? 1 : 0;
}

static int fafb_is_shooting_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (FAFB_LCD_SID_MASK | FAFB_EVF_SID_MASK | FAFB_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u || sid == 0x343u) ? 1 : 0;
}

static u32 fafb_read_in_menu(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!fafb_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !fafb_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0u;
    const volatile u64 *view9 = (const volatile u64 *)(sm + 0x2E8ULL);
    const volatile u64 *ctrl3 = (const volatile u64 *)(sm + 0x330ULL);
    const volatile u32 *sid3  = (const volatile u32 *)(sm + 0x348ULL);
    u32 top = 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        top = (s2 < 0x4B7u && !fafb_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    } else if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        top = (s1 < 0x4B7u && !fafb_is_liveview_sid(s1)) ? s1 : 0x4B7u;
    } else if (ctrl3[0] != 0ULL || view9[0] != 0ULL || view9[1] != 0ULL || view9[2] != 0ULL) {
        u32 s0 = sid3[0];
        top = (s0 < 0x4B7u) ? s0 : 0x4B7u;
    }
    return (top != 0x4B7u && !fafb_is_shooting_sid(top)) ? 1u : 0u;
}

static int fafb_parse_hex(const char **pp, u64 *out) {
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
    *pp = p; *out = v;
    return n;
}

static int fafb_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = 0u;
    while (suf[w] != '\0') w++;
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static u64 fafb_find_libobj_base(void) {
    static const char s_maps[] = "/proc/self/maps";
    static const char s_lib[]  = "/libObj.so";
    i64 fd = fafb_sc(FAFB_NR_OPENAT, FAFB_AT_FDCWD, (long)s_maps, FAFB_O_RDONLY, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        i64 r = fafb_sc(FAFB_NR_READ, (long)fd, (long)rbuf, (long)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && fafb_ends_with(line, ln, s_lib)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (fafb_parse_hex(&p, &a) && *p++ == '-' && fafb_parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, fafb_parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    (void)fafb_sc(FAFB_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u64 fafb_ensure_libobj(volatile struct fafb_data *d) {
    if (d->libobj_base >= 0x10000ULL) return d->libobj_base;
    u64 b = fafb_find_libobj_base();
    if (b >= 0x10000ULL) d->libobj_base = b;
    return b;
}

static void fafb_ensure_mtx_fns(volatile struct fafb_data *d) {
    if (d->fn_mtx_trylock >= 0x10000ULL && d->fn_mtx_unlock >= 0x10000ULL) return;
    static const char s_mtx[] = "pthread_mutex_trylock\0" "pthread_mutex_unlock\0";
    u64 tl = (u64)fafb_safe_dlsym(fafb_zstr_nth_tgt(s_mtx, 0u));
    u64 ul = (u64)fafb_safe_dlsym(fafb_zstr_nth_tgt(s_mtx, 1u));
    if (tl >= 0x10000ULL && ul >= 0x10000ULL) {
        d->fn_mtx_trylock = tl;
        d->fn_mtx_unlock  = ul;
    }
}

/* 100% RO Ver. 2.01 frame_info_holder probe via pthread_mutex_trylock(mgr + 0x18) */
__attribute__((noinline))
static void fafb_hw_probe_face_rings(volatile struct fafb_data *d, u32 *out_face_fresh, u32 *out_trk_fresh) {
    *out_face_fresh = 0u;
    *out_trk_fresh  = 0u;
    if (!fafb_prologue_ok(H.base, APPFW_FACETRK_GETINST, G_FACETRK_GETINST, 8u) ||
        !fafb_prologue_ok(H.base, APPFW_FACETRK_UPDATE,  G_FACETRK_UPDATE,  8u)) {
        return;
    }
    u8 guard = __atomic_load_n((const volatile u8 *)(H.base + APPFW_FACETRK_GUARD), __ATOMIC_ACQUIRE);
    if ((guard & 1u) == 0u) return;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_FACETRK_MGR_PTR);
    if (mgr < 0x10000ULL) return;

    fafb_ensure_mtx_fns(d);
    if (d->fn_mtx_trylock < 0x10000ULL || d->fn_mtx_unlock < 0x10000ULL) return;

    pt_mtx_op_t p_tl = (pt_mtx_op_t)d->fn_mtx_trylock;
    pt_mtx_op_t p_ul = (pt_mtx_op_t)d->fn_mtx_unlock;
    void *mtx = (void *)(mgr + 0x18ULL);
    if (p_tl(mtx) != 0) return;

    u64 trk_ptr  = *(const volatile u64 *)(mgr + 0x00ULL);
    u64 face_ptr = *(const volatile u64 *)(mgr + 0x08ULL);
    u64 p_fts = d->prev_face_ts, p_tts = d->prev_trk_ts;
    u32 f_ttl = d->face_ttl,     t_ttl = d->trk_ttl;
    fafb_probe_rings_ro(
        (trk_ptr  >= 0x10000ULL) ? (const volatile u8 *)trk_ptr  : (const volatile u8 *)0,
        (face_ptr >= 0x10000ULL) ? (const volatile u8 *)face_ptr : (const volatile u8 *)0,
        &p_fts, &f_ttl, &p_tts, &t_ttl, out_face_fresh, out_trk_fresh);
    (void)p_ul(mtx);
    d->prev_face_ts = p_fts;
    d->prev_trk_ts  = p_tts;
    d->face_ttl     = f_ttl;
    d->trk_ttl      = t_ttl;
}

/* Volatile 0-NVRAM Ver. 2.01 PID_SET_FOCUS_HOLD_MODE (0x406F @ 0x034CC508 -> 0x03543E38) */
__attribute__((noinline))
static int fafb_hw_set_focus_hold(volatile struct fafb_data *d, u32 on) {
    if (!fafb_camera_ready()) return 0;
    if (!fafb_prologue_ok(H.base, APPFW_PID_406F, G_PID_406F, 6u) ||
        !fafb_prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) {
        d->err = FAFB_ERR_IPC_406F;
        return 0;
    }
    struct fafb_pid406f_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.mode   = (on != 0u) ? 1u : 0u;
    APPFW_FN(pid406f_t, APPFW_PID_406F)(&in, &out_err);
    d->ipc_calls++;
    if (out_err != 0u) { d->err = FAFB_ERR_IPC_406F; return 0; }
    return 1;
}

/* Volatile 0-NVRAM Ver. 2.01 PID_SET_DRIVE_MODE (0x4008 @ 0x034CD108 -> 0x035427E0 -> set_drive_mode_i @ 0x0351DCA8) */
__attribute__((noinline))
static int fafb_hw_set_drive_mode(volatile struct fafb_data *d, u32 drive_mode, u32 cont_shooting) {
    if (!fafb_camera_ready()) return 0;
    if (!fafb_prologue_ok(H.base, APPFW_PID_4008, G_PID_4008, 6u) ||
        !fafb_prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) {
        d->err = FAFB_ERR_IPC_4008;
        return 0;
    }
    struct fafb_pid4008_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id              = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.drive_mode          = (drive_mode == FAFB_DRIVE_MODE_SINGLE) ? FAFB_DRIVE_MODE_SINGLE : FAFB_DRIVE_MODE_CONT;
    in.cont_shooting       = fafb_clamp_speed(cont_shooting);
    in.cont_self_timer     = 0u;
    in.bracket_single      = 0u;
    in.cont_bracket        = 0u;
    in.focus_bracket_shots = 0u;
    APPFW_FN(pid4008_t, APPFW_PID_4008)(&in, &out_err);
    d->ipc_calls++;
    if (out_err != 0u) { d->err = FAFB_ERR_IPC_4008; return 0; }
    return 1;
}

static void fafb_sync_telem(volatile struct fafb_data *d) {
    d->af_state        = d->face.state;
    d->af_holding      = d->face.pid_hold_asserted;
    d->holds_engaged   = d->face.holds_engaged;
    d->holds_released  = d->face.holds_released;
    d->burst_state     = d->burst.state;
    d->burst_pct       = d->burst.last_pct;
    d->burst_rem       = d->burst.last_rem;
    d->burst_throttled = d->burst.drive_throttled;
    d->throttle_events = d->burst.throttle_events;

    d->peer.magic           = FAFB_MAGIC;
    d->peer.version         = FAFB_VERSION;
    d->peer.mode            = d->mode;
    d->peer.af_state        = d->face.state;
    d->peer.af_holding      = d->face.pid_hold_asserted;
    d->peer.burst_state     = d->burst.state;
    d->peer.burst_pct       = d->burst.last_pct;
    d->peer.burst_rem       = d->burst.last_rem;
    d->peer.burst_peak      = d->burst.peak_shots;
    d->peer.burst_throttled = d->burst.drive_throttled;
    d->peer.holds_engaged   = d->face.holds_engaged;
    d->peer.throttle_events = d->burst.throttle_events;
}

FAFB_SEC(".text.6worker")
void *fafb_worker_main(void *arg) {
    (void)arg;
    volatile struct fafb_data *d = DATA();
    __atomic_store_n(&d->worker_state, FAFB_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->worker_spawns++;

    fafb_face_state_t  face;
    fafb_burst_state_t burst;
    fafb_face_init(&face);
    fafb_burst_init(&burst);
    d->applied_seq = 0u;
    u32 pill_kind = FAFB_PILL_KIND_NONE;
    u32 pill_pct  = 0xFFFFu;
    u32 pill_acc  = 0xFFFFu;

    for (;;) {
        u32 shut = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
        u32 mseq = __atomic_load_n(&d->mode_seq, __ATOMIC_ACQUIRE);
        u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);

        if (mseq != d->applied_seq || shut != 0u) {
            u32 eff = shut ? FAFB_ROW_OFF : mode;
            fafb_face_action_t fa;
            fafb_burst_action_t ba;
            fafb_face_set_mode(&face, eff, &fa);
            fafb_burst_set_mode(&burst, eff, &ba);
            if (fa.set_focus_hold) (void)fafb_hw_set_focus_hold(d, fa.focus_hold_val);
            if (ba.set_drive_ipc)  (void)fafb_hw_set_drive_mode(d, ba.drive_mode, ba.cont_shooting);
            d->applied_seq = mseq;
            pill_kind = FAFB_PILL_KIND_NONE;
            pill_pct  = 0xFFFFu;
            pill_acc  = 0xFFFFu;
            fafb_copy_to_vol(&d->face, &face, (u32)sizeof(face));
            fafb_copy_to_vol(&d->burst, &burst, (u32)sizeof(burst));
            fafb_sync_telem(d);
            if (shut != 0u || eff == FAFB_ROW_OFF) {
                fafb_natv_clear_all(H.base);
                fafb_request_appfw_redraw(d);
                break;
            }
        }

        u64 now_ms  = fafb_mono_ms();
        u32 sm      = fafb_read_u32_getter(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 0u);
        u32 rec     = fafb_read_u32_getter(APPFW_GETTER_REC_STAT, G_REC_STAT, APPFW_REC_STAT_OFF, 0u);
        u32 in_menu = fafb_read_in_menu();
        d->last_sm  = sm;
        d->last_rec = rec;
        d->ticks++;

        /* Sub-Feature A: Face-Only Video AF Hold (Movie mode sm == 3) */
        if (fafb_mode_has_face(mode)) {
            fafb_face_in_t fi;
            fafb_zero(&fi, (u32)sizeof(fi));
            fi.now_ms     = now_ms;
            fi.sysmode    = sm;
            fi.rec_stat   = (rec >= 1u && rec <= 3u) ? 1u : 0u;
            fi.focus_mode = fafb_read_u32_getter(APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, APPFW_FOCUS_MODE_OFF, 0u);
            fi.in_menu    = in_menu;
            if (sm == 3u && in_menu == 0u) {
                fi.eye_lock     = (fafb_read_u32_getter(APPFW_GETTER_EYE_LOCK, G_EYE_LOCK, APPFW_EYE_LOCK_OFF, 0u) != 0u) ? 1u : 0u;
                /* PRM 0x252 (0x07E65760): ONLY 1 == VAL_AF_LOCKSTATE_CMP (NEVER 2=ALERT, 3=FOCUSING, 4=UNFOCUSING!) */
                fi.af_lock      = (fafb_read_u32_getter(APPFW_GETTER_AF_LOCK,  G_AF_LOCK,  APPFW_AF_LOCK_OFF,  0u) == 1u) ? 1u : 0u;
                fi.track_active = (fafb_read_u32_getter(APPFW_GETTER_TRACK_ACTIVE, G_TRACK_ACTIVE, APPFW_TRACK_ACTIVE_OFF, 0u) != 0u) ? 1u : 0u;
                fafb_hw_probe_face_rings(d, &fi.face_box_fresh, &fi.trk_box_fresh);
            }
            fafb_face_action_t fa;
            fafb_face_step(&face, &fi, &fa);
            if (fa.set_focus_hold) {
                (void)fafb_hw_set_focus_hold(d, fa.focus_hold_val);
            }
            if (fa.toast_kind == FAFB_TOAST_AF_HOLD) {
                static const char s_hold[] = "FACE-AF HOLD";
                u32 dur = fa.toast_quiet_rec ? 1200u : 1600u;
                fafb_emit_toast(d, s_hold, UX_PRIO_INFO, UX_ACCENT_TEAL, dur);
            } else if (fa.toast_kind == FAFB_TOAST_AF_RESUME && !fa.toast_quiet_rec) {
                static const char s_res[] = "FACE-AF TRACK";
                fafb_emit_toast(d, s_res, UX_PRIO_INFO, UX_ACCENT_CYAN, 1100u);
            }
        }

        /* Sub-Feature B: Smart Burst Buffer Throttle & Live Gauge (Stills mode sm == 2) */
        if (fafb_mode_has_burst(mode)) {
            fafb_burst_in_t bi;
            fafb_zero(&bi, (u32)sizeof(bi));
            bi.now_ms  = now_ms;
            bi.sysmode = sm;
            bi.in_menu = in_menu;
            if (sm == 2u && in_menu == 0u) {
                bi.still_shooting = (fafb_read_u8_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u) != 0u) ? 1u : 0u;
                bi.still_writing  = (fafb_read_u32_getter(APPFW_GETTER_STILL_WR_S1, G_STILL_WR_S1, APPFW_STILL_WR_S1_OFF, 0u) != 0u) ? 1u : 0u;
                bi.cont_valid     = (fafb_read_u32_getter(APPFW_GETTER_CONT_VALID, G_CONT_VALID, APPFW_CONT_VALID_OFF, 0u) != 0u) ? 1u : 0u;
                bi.cont_count     = fafb_read_u32_getter(APPFW_GETTER_CONT_COUNT, G_CONT_COUNT, APPFW_CONT_COUNT_OFF, 0u);
                bi.drive_mode     = fafb_read_u32_getter(APPFW_GETTER_DRIVE_MODE, G_DRIVE_MODE, APPFW_DRIVE_MODE_OFF, 0u);
                bi.cont_speed     = fafb_read_u32_getter(APPFW_GETTER_CONT_SPEED, G_CONT_SPEED, APPFW_CONT_SPEED_OFF, FAFB_CONT_MID);
            }
            fafb_burst_action_t ba;
            fafb_burst_step(&burst, &bi, &ba);
            if (ba.set_drive_ipc) {
                (void)fafb_hw_set_drive_mode(d, ba.drive_mode, ba.cont_shooting);
            }
            if (ba.emit_gauge) {
                char gstr[40];
                fafb_format_gauge_toast(gstr, ba.pct, ba.rem, ba.burst_state);
                fafb_copy_cstr(d->peer.gauge_str, (u32)sizeof(d->peer.gauge_str), gstr);
                u32 accent = (ba.burst_state >= FAFB_BURST_PACED) ? UX_ACCENT_WARN : UX_ACCENT_TEAL;
                u32 prio   = (ba.burst_state >= FAFB_BURST_PACED) ? UX_PRIO_WARN   : UX_PRIO_INFO;
                fafb_emit_toast(d, gstr, prio, accent, 900u);
            }
        }

        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != FAFB_ROW_OFF) {
            u32 want_kind = fafb_natv_select_kind(mode, sm, burst.state);
            u32 want_pct  = (want_kind == FAFB_PILL_KIND_BURST) ? burst.last_pct : 0u;
            u32 want_acc  = (want_kind == FAFB_PILL_KIND_BURST)
                                ? fafb_natv_burst_accent(burst.state, want_pct)
                                : NATV_ACCENT_CYAN;
            if (want_kind != pill_kind || want_pct != pill_pct || want_acc != pill_acc) {
                if (fafb_natv_sync_pill(H.base, mode, sm, burst.state, want_pct) != 0u) {
                    fafb_request_appfw_redraw(d);
                }
                pill_kind = want_kind;
                pill_pct  = want_pct;
                pill_acc  = want_acc;
            }
        }

        fafb_copy_to_vol(&d->face, &face, (u32)sizeof(face));
        fafb_copy_to_vol(&d->burst, &burst, (u32)sizeof(burst));
        fafb_sync_telem(d);
        fafb_sleep_ms(FAFB_TICK_MS);
    }

    /* Final belt-and-suspenders release on worker exit */
    if (face.pid_hold_asserted) {
        (void)fafb_hw_set_focus_hold(d, 0u);
        face.pid_hold_asserted = 0u;
    }
    if (burst.drive_throttled) {
        (void)fafb_hw_set_drive_mode(d, FAFB_DRIVE_MODE_CONT,
                                     burst.saved_speed_valid ? burst.saved_cont_speed : FAFB_CONT_MID);
        burst.drive_throttled = 0u;
    }
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == FAFB_ROW_OFF) {
        fafb_natv_clear_all(H.base);
        fafb_request_appfw_redraw(d);
    }
    fafb_copy_to_vol(&d->face, &face, (u32)sizeof(face));
    fafb_copy_to_vol(&d->burst, &burst, (u32)sizeof(burst));
    fafb_sync_telem(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, FAFB_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

__attribute__((noinline))
static int fafb_spawn_worker(void) {
    if (!fafb_camera_ready()) return 0;
    static const char s_pt[] =
        "pthread_attr_init\0" "pthread_attr_setdetachstate\0"
        "pthread_attr_setstacksize\0" "pthread_attr_destroy\0"
        "pthread_create\0" "pthread_detach\0";
    pt_attr_init_t    p_ai = (pt_attr_init_t   )fafb_safe_dlsym(fafb_zstr_nth_tgt(s_pt, 0u));
    pt_attr_setint_t  p_ad = (pt_attr_setint_t )fafb_safe_dlsym(fafb_zstr_nth_tgt(s_pt, 1u));
    pt_attr_setint_t  p_as = (pt_attr_setint_t )fafb_safe_dlsym(fafb_zstr_nth_tgt(s_pt, 2u));
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)fafb_safe_dlsym(fafb_zstr_nth_tgt(s_pt, 3u));
    pt_create_t       p_pc = (pt_create_t      )fafb_safe_dlsym(fafb_zstr_nth_tgt(s_pt, 4u));
    pt_detach_tid_t   p_pd = (pt_detach_tid_t  )fafb_safe_dlsym(fafb_zstr_nth_tgt(s_pt, 5u));
    if (!p_pc) return 0;

    u64 tid = 0ULL, attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        fafb_zero(attr_buf, (u32)sizeof(attr_buf));
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1);
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, fafb_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (const void *)0, fafb_worker_main, (void *)0);
        if (rc == 0 && p_pd && tid) (void)p_pd(tid);
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 fafb_label_make(volatile struct fafb_data *d) {
    static const char s_pm[] = "/proc/self/mem";
    u64 lb = fafb_ensure_libobj(d);
    if (!lb) return 2u;
    if (!fafb_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !fafb_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < FAFB_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + FAFB_LABELS[i].va_a);
        u32 cb = *(const volatile u32 *)(H.base + FAFB_LABELS[i].va_b);
        if ((ca != FAFB_LABELS[i].exp_a && (ca >> 24u) != 1u) ||
            (cb != FAFB_LABELS[i].exp_b && (cb >> 24u) != 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[FAFB_NLABELS];
    for (u32 i = 0u; i < FAFB_NLABELS; i++) {
        int id = mk((void *)table, FAFB_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = fafb_sc(FAFB_NR_OPENAT, FAFB_AT_FDCWD, (long)s_pm, FAFB_O_RDWR, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < FAFB_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (fafb_sc(FAFB_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + FAFB_LABELS[i].va_a), 0L, 0L) != 4 ||
            fafb_sc(FAFB_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + FAFB_LABELS[i].va_b), 0L, 0L) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)fafb_sc(FAFB_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static u64  fafb_appfw_base(void) { return H.base; }
static void fafb_redraw_safe(volatile struct fafb_data *d) { fafb_request_appfw_redraw(d); }
static u32  fafb_read_sysmode_safe(void) {
    return fafb_read_u32_getter(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 3u);
}
#else
/* Host unit-test stubs for callback & NATV pill lifecycle verification */
extern struct fafb_data g_fafb_host_data;
extern u32 fafb_host_sysmode(void);
#define DATA() ((volatile struct fafb_data *)&g_fafb_host_data)
static u32  fafb_label_make(volatile struct fafb_data *d) { (void)d; return 1u; }
static void fafb_emit_toast(volatile struct fafb_data *d, const char *m, u32 p, u32 a, u32 dur) {
    (void)d; (void)m; (void)p; (void)a; (void)dur;
}
static int  fafb_spawn_worker(void) { return 1; }
static void fafb_sleep_ms(u32 ms) { (void)ms; }
static int  fafb_hw_set_focus_hold(volatile struct fafb_data *d, u32 on) { (void)d; (void)on; return 1; }
static int  fafb_hw_set_drive_mode(volatile struct fafb_data *d, u32 dm, u32 cs) { (void)d; (void)dm; (void)cs; return 1; }
static void fafb_sync_telem(volatile struct fafb_data *d) {
    d->af_state        = d->face.state;
    d->af_holding      = d->face.pid_hold_asserted;
    d->burst_state     = d->burst.state;
    d->burst_pct       = d->burst.last_pct;
    d->burst_throttled = d->burst.drive_throttled;
    d->peer.magic      = FAFB_MAGIC;
    d->peer.version    = FAFB_VERSION;
    d->peer.mode       = d->mode;
}
static u64  fafb_appfw_base(void) { return 0ULL; }
static void fafb_redraw_safe(volatile struct fafb_data *d) { (void)d; }
static u32  fafb_read_sysmode_safe(void) { return fafb_host_sysmode(); }
#endif /* !HOST_TEST */

static const char *fafb_zstr_nth(const char *pool, u32 idx) {
    const char *p = pool;
    while (idx > 0u) {
        while (*p != '\0') p++;
        p++;
        idx--;
    }
    return p;
}

FAFB_SEC(".text.1avail")
u32 fafb_avail(void) {
    volatile struct fafb_data *d = DATA();
    if (d->label != 1u) d->label = fafb_label_make(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE fafb_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..5). */
FAFB_SEC(".text.2get")
u32 fafb_get(void) {
    volatile struct fafb_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= FAFB_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < FAFB_NROWS) ? m : 0u;
}

FAFB_SEC(".text.3set")
u32 fafb_set(u32 raw_val) {
    volatile struct fafb_data *d = DATA();
    if (!d) return 1u;
    if (raw_val < FAFB_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

FAFB_SEC(".text.4commit")
u32 fafb_commit(u32 alias) {
    volatile struct fafb_data *d = DATA();
    if (!d) return 0u;
    if (d->label != 1u) d->label = fafb_label_make(d);
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = FAFB_NROWS;
    for (u32 i = 0u; i < FAFB_NROWS; i++) {
        if (FAFB_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= FAFB_NROWS && st >= 1u && st <= FAFB_NROWS) idx = st - 1u;
    if (idx >= FAFB_NROWS) return 0u;

    d->commits++;
    d->last = FAFB_ALIASES[idx];
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);

    static const char s_toasts[] =
        "FACE-AF & BURST \xc2\xb7 OFF\0"
        "FACE-ONLY AF \xc2\xb7 0.5s GRACE\0"
        "FACE-ONLY AF \xc2\xb7 1.5s GRACE\0"
        "BURST THROTTLE \xc2\xb7 SOFT (25%)\0"
        "BURST THROTTLE \xc2\xb7 SAFE (30%)\0"
        "FACE-AF + BURST \xc2\xb7 ACTIVE\0";
    u32 accent = (idx == FAFB_ROW_OFF) ? UX_ACCENT_SLATE : UX_ACCENT_TEAL;
    fafb_emit_toast(d, fafb_zstr_nth(s_toasts, idx), UX_PRIO_ACTION, accent, 1500u);

    if (idx == FAFB_ROW_OFF) {
        __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
        fafb_natv_clear_all(fafb_appfw_base());
        fafb_redraw_safe(d);
    } else {
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
        u32 cur_sm   = fafb_read_sysmode_safe();
        u32 init_pct = (d->burst.peak_shots > 0u) ? d->burst.last_pct : 100u;
        if (fafb_natv_sync_pill(fafb_appfw_base(), idx, cur_sm, d->burst.state, init_pct) != 0u) {
            fafb_redraw_safe(d);
        }
        u32 ws = FAFB_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &ws, FAFB_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (!fafb_spawn_worker()) {
                d->err = FAFB_ERR_PTHREAD;
                __atomic_store_n(&d->worker_state, FAFB_WORKER_STOPPED, __ATOMIC_RELEASE);
            }
        }
    }
    return 1u;
}

FAFB_SEC(".text.5cond")
u32 fafb_cond(void) {
    volatile struct fafb_data *d = DATA();
    if (d->label != 1u) d->label = fafb_label_make(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
FAFB_SEC(".text.7putback")
u32 fafb_putback(void) {
    volatile struct fafb_data *d = DATA();
    if (!d) return 0u;
    __atomic_store_n(&d->mode, FAFB_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 30u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == FAFB_WORKER_STOPPED) break;
        fafb_sleep_ms(10u);
    }
    /* Guaranteed volatile release/restore even if worker never spawned or timed out */
    if (d->face.pid_hold_asserted) {
        (void)fafb_hw_set_focus_hold(d, 0u);
        d->face.pid_hold_asserted = 0u;
    }
    if (d->burst.drive_throttled) {
        (void)fafb_hw_set_drive_mode(d, FAFB_DRIVE_MODE_CONT,
                                     d->burst.saved_speed_valid ? d->burst.saved_cont_speed : FAFB_CONT_MID);
        d->burst.drive_throttled = 0u;
    }
    fafb_sync_telem(d);
    fafb_natv_clear_all(fafb_appfw_base());
    fafb_redraw_safe(d);
    return 0u;
}
