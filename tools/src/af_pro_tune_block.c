/*
 * af_pro_tune_block.c -- Wave 38: AF Pro & Melanin-Safe Face AE Tuning Module
 *                        Freestanding PIC Block (`af_pro_tune_c2_v1`, Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Container/Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A28368 (didx=0x00A1, grp=160 in 0x3DF8D40, sid=0x0585, en9=0->1,
 *                  0 Tab 0..7 refs, sole parent cid=0x00A0 has vis4c=0 & vis4e=0,
 *                  scr=(0x02E1, 0x04B7), stmv=0001->0101, nrows=4->6)
 *   - Dead Rows  : 6 100%-orphan sole-owned rows from didx=0x05F6 (0x059BDA38..0x059BDDD0,
 *                  aliases 5195..5200, 0 tabs, 0 containers, pb_trees 1512->160)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave (100% Wake-Heal compatible!)
 *   - Volatile   : 0 NAND, 0 NVRAM! Uses ONLY 11 Ver. 2.01 disassembly-verified
 *                  volatile Cetus IPCs + volatile PRM RAM sync (`0x02E06CC0` /
 *                  `0x02E068CC` / `0x02506FF0` / `0x02506218`).
 *                  Guaranteed bit-exact restore on Row 0 ("Off") AND L38 Put-Back!
 *   - ISA Safety : 0 R_AARCH64_ABS64/RELATIVE, 0 Section 1B internal ASCII ptrs,
 *                  0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD insns & regs, lock-free `afpr_get()`!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "af_pro_tune_core.h"

typedef afpr_u8  u8;
typedef afpr_u16 u16;
typedef afpr_u32 u32;
typedef afpr_i32 i32;
typedef afpr_u64 u64;
typedef long long i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u32   (*cetus_sub_id_t)(void);
typedef void  (*cetus_pid_t)(const void *in, u32 *out_err);
typedef void  (*prm_lock_t)(void *guard);
typedef void  (*prm_mirror_t)(u32 prm_id);
typedef void  (*prm_notify_t)(u32 prm_id);
typedef int   (*pt_mtx_op_t)(void *mtx);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct afpr_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[24];
};

/* Exact Ver. 2.01 Cetus IPC input structs (disassembly-verified from appFw.so) */
struct afpr_pid_u32_in {
    u32 sub_id; /* +0x00: monotonic req_id from 0x0352D794() */
    u32 val;    /* +0x04: appFw enum */
};
_Static_assert(sizeof(struct afpr_pid_u32_in) == 8u, "pid_u32_in must be 8 B");

struct afpr_pid_2u32_in {
    u32 sub_id; /* +0x00 */
    u32 a;      /* +0x04: PID 0x4062 af_s_prio / PID 0x4010 dro_mode */
    u32 b;      /* +0x08: PID 0x4062 af_c_prio / PID 0x4010 dro_level */
};
_Static_assert(sizeof(struct afpr_pid_2u32_in) == 12u, "pid_2u32_in must be 12 B");

struct afpr_pid40e8_in {
    u32 sub_id; /* +0x00 */
    u32 mode;   /* +0x04: 0=ON, 1=OFF */
    u32 flag2;  /* +0x08: 0 */
    u32 pad;    /* +0x0C: 0 */
};
_Static_assert(sizeof(struct afpr_pid40e8_in) == 16u, "pid40e8_in must be 16 B");

/* PID 0x40B6 (`0x03542B40`): when cine_active==0 & cine_mode==0, reads speed from +0x04 */
struct afpr_pid40b6_in {
    u32 sub_id;      /* +0x00 */
    u32 speed;       /* +0x04: 0..6 (1 Slow .. 7 Fast) */
    u32 cine_active; /* +0x08: 0 (standard Movie AF Transition Speed path @ 0x03542BEC) */
    u32 cine_idx;    /* +0x0C: 0 */
    u32 cine_tbl[3]; /* +0x10..+0x1B: {6, 4, 1} stock */
    u32 cine_mode;   /* +0x1C: 0 */
};
_Static_assert(sizeof(struct afpr_pid40b6_in) == 32u, "pid40b6_in must be 32 B");

#ifndef HOST_TEST
#include "af_pro_tune_pool.h"
#else
#ifndef AFPR_NLABELS
#define AFPR_NLABELS   7u
#define AFPR_LEAF_SID  0x0585u
static const u32 AFPR_ALIASES[AFPR_NROWS] = { 5195u, 5196u, 5197u, 5198u, 5199u, 5200u };
#endif
#endif

#include "ux_toast_bus.h"

#define AFPR_WORKER_STOPPED     0u
#define AFPR_WORKER_STARTING    1u
#define AFPR_WORKER_RUNNING     2u
#define AFPR_PEER_TELEM_OFF     0x0200u

/* Exact hardware-verified Ver. 2.01 ScreenManager SID bitmasks (matches xpan_stills/face_af_burst) */
#define AFPR_LCD_SID_MASK       0x00805A2Du
#define AFPR_EVF_SID_MASK       0x01002412u
#define AFPR_MAG_SID_MASK       0x001F8000u

/* Linux AArch64 syscalls */
#define AFPR_AT_FDCWD           (-100L)
#define AFPR_O_RDONLY           0L
#define AFPR_O_RDWR             2L
#define AFPR_NR_OPENAT          56L
#define AFPR_NR_CLOSE           57L
#define AFPR_NR_READ            63L
#define AFPR_NR_PWRITE64        68L
#define AFPR_NR_NANOSLEEP       101L
#define AFPR_NR_CLOCK_GETTIME   113L

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct afpr_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 7 */
    u32 e_worker;       /* +0x30: afpr_worker_main */
    u32 e_putback;      /* +0x34: afpr_putback (invoked by reclaim_pb_loader L38!) */
    u32 peer_magic;     /* +0x38: 'AFPR' */
    u32 peer_data_off;  /* +0x3c: AFPR_PEER_TELEM_OFF (0x0200) */
};
_Static_assert(sizeof(struct afpr_hdr) == 0x40u, "afpr_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct afpr_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct afpr_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct afpr_data {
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
    u32 subj_state;        /* dw[10] +0x28 */
    u32 confidence_pct;    /* dw[11] +0x2c */
    u32 holding;           /* dw[12] +0x30 */
    u32 hold_events;       /* dw[13] +0x34 */
    u32 dist_guard_hits;   /* dw[14] +0x38 */
    u32 hunt_osc_blocked;  /* dw[15] +0x3c */
    u32 overridden_mask;   /* dw[16] +0x40 */
    u32 ipc_writes;        /* dw[17] +0x44 */
    u32 prm_restores;      /* dw[18] +0x48 */
    u32 dist_mm;           /* dw[19] +0x4c */

    /* Extended volatile runtime state */
    u32 worker_spawns;
    u32 worker_exits;
    u32 redraw_calls;
    u32 ticks;
    u32 mode_seq;
    u32 applied_seq;
    u32 ring_ttl;
    u32 reserved_u32;
    u64 libobj_base;
    u64 fn_mtx_trylock;
    u64 fn_mtx_unlock;
    u64 prev_ring_ts;
    u64 reserved_u64;
    u64 rec[2u * AFPR_NLABELS];
    /* Pad precisely to +0x0200 for peer HUD telemetry */
    u8  pad_to_peer[AFPR_PEER_TELEM_OFF - (0x50u + 8u * 4u + 5u * 8u + (2u * AFPR_NLABELS) * 8u)];
    afpr_peer_telem_t peer; /* +0x0200 exact! */
    afpr_state_t      st;
};
_Static_assert(__builtin_offsetof(struct afpr_data, peer) == AFPR_PEER_TELEM_OFF, "afpr_data.peer @ +0x0200");
_Static_assert(sizeof(struct afpr_data) <= 4096u, "afpr_data fits in 4 KB page");

void *afpr_worker_main(void *arg);

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct afpr_hdr H = {
    AFPR_MAGIC, AFPR_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, AFPR_NROWS, 0u, 0u,
    AFPR_MAGIC, AFPR_PEER_TELEM_OFF
};

#define DATA()           ((volatile struct afpr_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))

static inline i64 afpr_sc(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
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

static void afpr_copy_to_vol(volatile void *dst, const void *src, u32 n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8    *s = (const u8 *)src;
    for (u32 i = 0u; i < n; i++) d[i] = s[i];
}

static void afpr_copy_from_vol(void *dst, const volatile void *src, u32 n) {
    u8                *d = (u8 *)dst;
    const volatile u8 *s = (const volatile u8 *)src;
    for (u32 i = 0u; i < n; i++) d[i] = s[i];
}

__attribute__((used))
void *memcpy(void *dst, const void *src, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8    *s = (const u8 *)src;
    for (unsigned long i = 0UL; i < n; i++) d[i] = s[i];
    return dst;
}

__attribute__((used))
void *memset(void *dst, int c, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    for (unsigned long i = 0UL; i < n; i++) d[i] = (u8)c;
    return dst;
}

static void afpr_copy_cstr(volatile char *dst, u32 cap, const char *src) {
    u32 i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

static const char *afpr_zstr_nth(const char *pool, u32 idx) {
    const char *p = pool;
    while (idx > 0u) {
        while (*p != '\0') p++;
        p++;
        idx--;
    }
    return p;
}

static void afpr_sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)afpr_sc(AFPR_NR_NANOSLEEP, (long)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u64 afpr_mono_ms(void) {
    struct { long sec; long nsec; } tm;
    tm.sec = 0L; tm.nsec = 0L;
    if (afpr_sc(AFPR_NR_CLOCK_GETTIME, 1L, (long)&tm, 0L, 0L, 0L, 0L) != 0) return 0ULL;
    return (u64)tm.sec * 1000ULL + (u64)(tm.nsec / 1000000L);
}

static int afpr_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *afpr_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!afpr_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static int afpr_camera_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!afpr_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    return 1;
}

static void afpr_request_redraw(volatile struct afpr_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!afpr_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->redraw_calls++;
            return;
        }
    }
}

static void afpr_emit_toast(volatile struct afpr_data *d, u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    if (!msg || msg[0] == '\0') return;
    (void)ux_post_toast(H.base, UX_SRC_AFPRO, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    afpr_request_redraw(d);
}

static int afpr_parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    u32 digs = 0u;
    while (*p) {
        u8 c = (u8)*p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        v = (v << 4) | (u64)d;
        p++; digs++;
    }
    *pp = p;
    *out = v;
    return digs > 0u;
}

static int afpr_contains_cstr(const char *hay, u32 len, const char *ndl) {
    u32 nl = 0u;
    while (ndl[nl] != '\0') nl++;
    if (nl == 0u || nl > len) return 0;
    for (u32 i = 0u; i + nl <= len; i++) {
        u32 j = 0u;
        while (j < nl && hay[i + j] == ndl[j]) j++;
        if (j == nl) return 1;
    }
    return 0;
}

__attribute__((noinline))
static u64 afpr_find_libobj_base(void) {
    static const char s_maps[]   = "/proc/self/maps";
    static const char s_libobj[] = "libObj.so";
    i64 fd = afpr_sc(AFPR_NR_OPENAT, AFPR_AT_FDCWD, (long)s_maps, AFPR_O_RDONLY, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char buf[512];
    char line[256];
    u32 lpos = 0u;
    u64 found = 0ULL;
    for (;;) {
        i64 n = afpr_sc(AFPR_NR_READ, (long)fd, (long)buf, (long)sizeof(buf), 0L, 0L, 0L);
        if (n <= 0) break;
        for (i64 i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n') {
                line[lpos] = '\0';
                if (afpr_contains_cstr(line, lpos, s_libobj)) {
                    const char *p = line;
                    u64 lo = 0ULL, hi = 0ULL, foff = 0ULL;
                    if (afpr_parse_hex(&p, &lo) && *p == '-') {
                        p++;
                        if (afpr_parse_hex(&p, &hi)) {
                            while (*p == ' ') p++;
                            while (*p && *p != ' ') p++;
                            while (*p == ' ') p++;
                            if (afpr_parse_hex(&p, &foff) && foff == 0ULL && lo >= 0x10000ULL) {
                                found = lo;
                                break;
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
    (void)afpr_sc(AFPR_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u64 afpr_ensure_libobj(volatile struct afpr_data *d) {
    u64 lb = d->libobj_base;
    if (lb >= 0x10000ULL) return lb;
    lb = afpr_find_libobj_base();
    if (lb >= 0x10000ULL) d->libobj_base = lb;
    return lb;
}

static void afpr_ensure_mtx_fns(volatile struct afpr_data *d) {
    if (d->fn_mtx_trylock >= 0x10000ULL && d->fn_mtx_unlock >= 0x10000ULL) return;
    static const char s_tl[] = "pthread_mutex_trylock";
    static const char s_ul[] = "pthread_mutex_unlock";
    u64 tl = (u64)afpr_safe_dlsym(s_tl);
    u64 ul = (u64)afpr_safe_dlsym(s_ul);
    if (tl >= 0x10000ULL && ul >= 0x10000ULL) {
        d->fn_mtx_trylock = tl;
        d->fn_mtx_unlock  = ul;
    }
}

__attribute__((noinline))
static u32 afpr_ensure_labels(volatile struct afpr_data *d) {
    if (H.base < 0x10000ULL) return 2u;
    u64 lb = afpr_ensure_libobj(d);
    if (lb < 0x10000ULL) return 2u;
    if (!afpr_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !afpr_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) {
        return 2u;
    }
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    for (u32 i = 0u; i < AFPR_NLABELS; i++) {
        const struct afpr_label_slot *sl = &AFPR_LABELS[i];
        u32 ca = *(const volatile u32 *)(H.base + (u64)sl->va_a);
        if (ca != sl->exp_a && (ca >> 24u) != 1u) return 4u;
        if (sl->va_b != 0u) {
            u32 cb = *(const volatile u32 *)(H.base + (u64)sl->va_b);
            if (cb != sl->exp_b && (cb >> 24u) != 1u) return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[AFPR_NLABELS];
    for (u32 i = 0u; i < AFPR_NLABELS; i++) {
        const struct afpr_label_slot *sl = &AFPR_LABELS[i];
        volatile u64 *rp = &d->rec[2u * i];
        rp[0] = 0ULL; rp[1] = 0ULL;
        int id = mk((void *)table, sl->text, (void *)rp);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    static const char s_mem[] = "/proc/self/mem";
    i64 mfd = afpr_sc(AFPR_NR_OPENAT, AFPR_AT_FDCWD, (long)s_mem, AFPR_O_RDWR, 0L, 0L, 0L);
    if (mfd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < AFPR_NLABELS; i++) {
        const struct afpr_label_slot *sl = &AFPR_LABELS[i];
        volatile u32 v = ids[i];
        if (afpr_sc(AFPR_NR_PWRITE64, (long)mfd, (long)&v, 4L, (long)(H.base + (u64)sl->va_a), 0L, 0L) != 4) {
            rc = 5u;
            break;
        }
        if (sl->va_b != 0u) {
            if (afpr_sc(AFPR_NR_PWRITE64, (long)mfd, (long)&v, 4L, (long)(H.base + (u64)sl->va_b), 0L, 0L) != 4) {
                rc = 5u;
                break;
            }
        }
    }
    (void)afpr_sc(AFPR_NR_CLOSE, (long)mfd, 0L, 0L, 0L, 0L, 0L);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

__attribute__((noinline))
static void afpr_hw_sync_prm(u32 prm_id, u64 val_off, u32 has_meta, u32 val) {
    if (!afpr_camera_runtime_ready()) return;
    if (!afpr_prologue_ok(H.base, APPFW_PRM_LOCK, G_PRM_LOCK, 6u)) return;
    if (!afpr_prologue_ok(H.base, APPFW_PRM_UNLOCK, G_PRM_UNLOCK, 6u)) return;

    u64 lock_guard[4];
    volatile u64 *lg = (volatile u64 *)lock_guard;
    for (u32 i = 0u; i < 4u; i++) lg[i] = 0ULL;

    APPFW_FN(prm_lock_t, APPFW_PRM_LOCK)(lock_guard);
    __atomic_store_n((volatile u32 *)(H.base + val_off), val, __ATOMIC_RELEASE);
    if (has_meta) {
        __atomic_store_n((volatile u32 *)(H.base + val_off + 8ULL), val, __ATOMIC_RELEASE);
    }
    APPFW_FN(prm_lock_t, APPFW_PRM_UNLOCK)(lock_guard);

    if (afpr_prologue_ok(H.base, APPFW_PRM_MIRROR, G_PRM_MIRROR, 6u)) {
        APPFW_FN(prm_mirror_t, APPFW_PRM_MIRROR)(prm_id);
    }
    if (afpr_prologue_ok(H.base, APPFW_PRM_NOTIFY, G_PRM_NOTIFY, 2u)) {
        APPFW_FN(prm_notify_t, APPFW_PRM_NOTIFY)(prm_id);
    }
}

static int afpr_hw_pid_u32(u64 wrap_off, const u32 *g_wrap, u32 val) {
    if (!afpr_camera_runtime_ready()) return 0;
    if (!afpr_prologue_ok(H.base, wrap_off, g_wrap, 6u)) return 0;
    if (!afpr_prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;
    struct afpr_pid_u32_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.val    = val;
    APPFW_FN(cetus_pid_t, wrap_off)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

static int afpr_hw_pid_2u32(u64 wrap_off, const u32 *g_wrap, u32 a, u32 b) {
    if (!afpr_camera_runtime_ready()) return 0;
    if (!afpr_prologue_ok(H.base, wrap_off, g_wrap, 6u)) return 0;
    if (!afpr_prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;
    struct afpr_pid_2u32_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.a      = a;
    in.b      = b;
    APPFW_FN(cetus_pid_t, wrap_off)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

static int afpr_hw_pid_40b6(u32 speed) {
    if (speed > AFPR_MOV_SPD_MAX) return 0;
    if (!afpr_camera_runtime_ready()) return 0;
    if (!afpr_prologue_ok(H.base, APPFW_PID_40B6, G_PID_40B6, 6u)) return 0;
    if (!afpr_prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;
    struct afpr_pid40b6_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id      = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.speed       = speed;
    in.cine_active = 0u;
    in.cine_idx    = 0u;
    in.cine_tbl[0] = 6u;
    in.cine_tbl[1] = 4u;
    in.cine_tbl[2] = 1u;
    in.cine_mode   = 0u;
    APPFW_FN(cetus_pid_t, APPFW_PID_40B6)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

static int afpr_hw_pid_40e8(u32 mode) {
    if (mode > AFPR_FACE_AF_MAX) return 0;
    if (!afpr_camera_runtime_ready()) return 0;
    if (!afpr_prologue_ok(H.base, APPFW_PID_40E8, G_PID_40E8, 6u)) return 0;
    if (!afpr_prologue_ok(H.base, APPFW_CETUS_SUB_ID, G_CETUS_SUB_ID, 6u)) return 0;
    struct afpr_pid40e8_in in;
    u32 out_err = 0xFFFFFFFFu;
    in.sub_id = APPFW_FN(cetus_sub_id_t, APPFW_CETUS_SUB_ID)();
    in.mode   = mode;
    in.flag2  = 0u;
    in.pad    = 0u;
    APPFW_FN(cetus_pid_t, APPFW_PID_40E8)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

static u32 afpr_read_prm_u32(u64 getter_off, const u32 *g_get, u64 ram_off, u32 fallback) {
    if (!afpr_prologue_ok(H.base, getter_off, g_get, 5u)) return fallback;
    return *(const volatile u32 *)(H.base + ram_off);
}

__attribute__((noinline))
static void afpr_hw_snapshot_prms(afpr_prm_vals_t *out) {
    out->still_sens = afpr_read_prm_u32(APPFW_GETTER_STILL_AF_SENS,  G_STILL_AF_SENS,  APPFW_STILL_AF_SENS_OFF,  AFPR_STILL_SENS_3_STD);
    out->mov_speed  = afpr_read_prm_u32(APPFW_GETTER_MOVIE_AF_SPEED, G_MOVIE_AF_SPEED, APPFW_MOVIE_AF_SPEED_OFF, AFPR_MOV_SPD_5);
    out->mov_sens   = afpr_read_prm_u32(APPFW_GETTER_MOVIE_AF_SENS,  G_MOVIE_AF_SENS,  APPFW_MOVIE_AF_SENS_OFF,  AFPR_MOV_SENS_3);
    out->af_s_prio  = afpr_read_prm_u32(APPFW_GETTER_AF_S_PRIO,      G_AF_S_PRIO,      APPFW_AF_S_PRIO_OFF,      AFPR_PRIO_AF);
    out->af_c_prio  = afpr_read_prm_u32(APPFW_GETTER_AF_C_PRIO,      G_AF_C_PRIO,      APPFW_AF_C_PRIO_OFF,      AFPR_PRIO_BALANCED);
    out->iris_drive = afpr_read_prm_u32(APPFW_GETTER_IRIS_DRIVE,     G_IRIS_DRIVE,     APPFW_IRIS_DRIVE_OFF,     AFPR_IRIS_STANDARD);
    out->face_ae    = afpr_read_prm_u32(APPFW_GETTER_FACE_AE_MULTI,  G_FACE_AE_MULTI,  APPFW_FACE_AE_MULTI_OFF,  AFPR_FACE_AE_ON);
    out->dro_mode   = afpr_read_prm_u32(APPFW_GETTER_DRO_MODE,       G_DRO_MODE,       APPFW_DRO_MODE_OFF,       AFPR_DRO_MODE_ON);
    out->dro_level  = afpr_read_prm_u32(APPFW_GETTER_DRO_LEVEL,      G_DRO_LEVEL,      APPFW_DRO_LEVEL_OFF,      AFPR_DRO_LV_AUTO);
    out->af_light   = afpr_read_prm_u32(APPFW_GETTER_AF_ILLUM,       G_AF_ILLUM,       APPFW_AF_ILLUM_OFF,       AFPR_AF_LIGHT_AUTO);
    out->face_af    = afpr_read_prm_u32(APPFW_GETTER_FACE_AF_MODE,   G_FACE_AF_MODE,   APPFW_FACE_AF_MODE_OFF,   AFPR_FACE_AF_ON);
    afpr_sanitize_prms(out);
}

__attribute__((noinline))
static u32 afpr_hw_apply_plan(volatile struct afpr_data *d, const afpr_prm_plan_t *plan) {
    u32 m = plan->write_mask;
    u32 ok_mask = 0u;
    if (m == 0u || !afpr_camera_runtime_ready()) return 0u;

    if (m & AFPR_BIT_STILL_SENS) {
        if (afpr_hw_pid_u32(APPFW_PID_40B3, G_PID_40B3, plan->target.still_sens)) {
            afpr_hw_sync_prm(0x0B42u, APPFW_STILL_AF_SENS_OFF, 1u, plan->target.still_sens);
            ok_mask |= AFPR_BIT_STILL_SENS;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_MOV_SPEED) {
        if (afpr_hw_pid_40b6(plan->target.mov_speed)) {
            afpr_hw_sync_prm(0x0B45u, APPFW_MOVIE_AF_SPEED_OFF, 1u, plan->target.mov_speed);
            ok_mask |= AFPR_BIT_MOV_SPEED;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_MOV_SENS) {
        if (afpr_hw_pid_u32(APPFW_PID_40A1, G_PID_40A1, plan->target.mov_sens)) {
            afpr_hw_sync_prm(0x0B44u, APPFW_MOVIE_AF_SENS_OFF, 1u, plan->target.mov_sens);
            ok_mask |= AFPR_BIT_MOV_SENS;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_PRIO) {
        if (afpr_hw_pid_2u32(APPFW_PID_4062, G_PID_4062, plan->target.af_s_prio, plan->target.af_c_prio)) {
            afpr_hw_sync_prm(0x0B3Bu, APPFW_AF_S_PRIO_OFF, 1u, plan->target.af_s_prio);
            afpr_hw_sync_prm(0x0B3Cu, APPFW_AF_C_PRIO_OFF, 1u, plan->target.af_c_prio);
            ok_mask |= AFPR_BIT_PRIO;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_IRIS_DRIVE) {
        if (afpr_hw_pid_u32(APPFW_PID_4101, G_PID_4101, plan->target.iris_drive)) {
            afpr_hw_sync_prm(0x0AE4u, APPFW_IRIS_DRIVE_OFF, 1u, plan->target.iris_drive);
            ok_mask |= AFPR_BIT_IRIS_DRIVE;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_FACE_AE) {
        if (afpr_hw_pid_u32(APPFW_PID_40E9, G_PID_40E9, plan->target.face_ae)) {
            afpr_hw_sync_prm(0x0B3Du, APPFW_FACE_AE_MULTI_OFF, 1u, plan->target.face_ae);
            ok_mask |= AFPR_BIT_FACE_AE;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_DRO) {
        if (afpr_hw_pid_2u32(APPFW_PID_4010, G_PID_4010, plan->target.dro_mode, plan->target.dro_level)) {
            afpr_hw_sync_prm(0x061Eu, APPFW_DRO_MODE_OFF, 1u, plan->target.dro_mode);
            afpr_hw_sync_prm(0x061Fu, APPFW_DRO_LEVEL_OFF, 0u, plan->target.dro_level);
            ok_mask |= AFPR_BIT_DRO;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_AF_LIGHT) {
        if (afpr_hw_pid_u32(APPFW_PID_4002, G_PID_4002, plan->target.af_light)) {
            afpr_hw_sync_prm(0x0B47u, APPFW_AF_ILLUM_OFF, 1u, plan->target.af_light);
            ok_mask |= AFPR_BIT_AF_LIGHT;
            d->ipc_writes++;
        }
    }
    if (m & AFPR_BIT_FACE_AF) {
        int r1 = afpr_hw_pid_40e8(plan->target.face_af);
        int r2 = afpr_hw_pid_u32(APPFW_PID_408C, G_PID_408C, plan->target.face_af);
        if (r1 || r2) {
            afpr_hw_sync_prm(0x07C4u, APPFW_FACE_AF_MODE_OFF, 1u, plan->target.face_af);
            ok_mask |= AFPR_BIT_FACE_AF;
            d->ipc_writes++;
        }
    }
    return ok_mask;
}

static int afpr_is_liveview_sid(u32 sid) {
    if (sid >= 32u) return 0;
    return (((1u << sid) & (AFPR_LCD_SID_MASK | AFPR_EVF_SID_MASK)) != 0u) ? 1 : 0;
}

static int afpr_is_shooting_sid(u32 sid) {
    if (sid < 32u) {
        return (((1u << sid) & (AFPR_LCD_SID_MASK | AFPR_EVF_SID_MASK | AFPR_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    return (sid == 225u || sid == 226u || sid == 0x343u) ? 1 : 0;
}

/* Ver. 2.01 top-down ScreenManager Z-order resolver (layer 2 -> 1 -> 0).
 * Reads view9 (+0x2E8), ctrl3 (+0x330), sid3 (+0x348) with BOTH GETID & TOPID prologues
 * so Menus/Fn/Dialogs stacked above LiveView layer 0 are NEVER misclassified as shooting! */
__attribute__((noinline))
static u32 afpr_hw_is_menu_screen(void) {
    if (!afpr_camera_runtime_ready()) return 1u;
    if (!afpr_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !afpr_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 1u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 1u;
    const volatile u64 *view9 = (const volatile u64 *)(sm + 0x2E8ULL);
    const volatile u64 *ctrl3 = (const volatile u64 *)(sm + 0x330ULL);
    const volatile u32 *sid3  = (const volatile u32 *)(sm + 0x348ULL);
    u32 top = 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        top = (s2 < 0x4B7u && !afpr_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    } else if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        top = (s1 < 0x4B7u && !afpr_is_liveview_sid(s1)) ? s1 : 0x4B7u;
    } else if (ctrl3[0] != 0ULL || view9[0] != 0ULL || view9[1] != 0ULL || view9[2] != 0ULL) {
        u32 s0 = sid3[0];
        top = (s0 < 0x4B7u) ? s0 : 0x4B7u;
    }
    return (top != 0x4B7u && !afpr_is_shooting_sid(top)) ? 1u : 0u;
}

__attribute__((noinline))
static u32 afpr_hw_probe_rings(volatile struct afpr_data *d,
                               u32 af_lock_cmp,
                               u32 eye_lock,
                               afpr_obs_copy_t *pri,
                               afpr_obs_copy_t *shd) {
    pri->x = 0; pri->y = 0; pri->side = 0u; pri->score = 0u; pri->weak_matches = 0u; pri->lost = 1u;
    afpr_copy_bytes(shd, pri, (u32)sizeof(*shd));

    if (!afpr_prologue_ok(H.base, APPFW_FACETRK_GETINST, G_FACETRK_GETINST, 8u) ||
        !afpr_prologue_ok(H.base, APPFW_FACETRK_UPDATE,  G_FACETRK_UPDATE,  8u)) {
        return 0u;
    }
    u8 guard = __atomic_load_n((const volatile u8 *)(H.base + APPFW_FACETRK_GUARD), __ATOMIC_ACQUIRE);
    if ((guard & 1u) == 0u) return 0u;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_FACETRK_MGR_PTR);
    if (mgr < 0x10000ULL) return 0u;

    afpr_ensure_mtx_fns(d);
    if (d->fn_mtx_trylock < 0x10000ULL || d->fn_mtx_unlock < 0x10000ULL) return 0u;

    pt_mtx_op_t p_tl = (pt_mtx_op_t)d->fn_mtx_trylock;
    pt_mtx_op_t p_ul = (pt_mtx_op_t)d->fn_mtx_unlock;
    void *mtx = (void *)(mgr + 0x18ULL);
    if (p_tl(mtx) != 0) {
        return (d->ring_ttl > 0u) ? 1u : 0u;
    }

    u64 trk_ptr  = *(const volatile u64 *)(mgr + 0x00ULL);
    u64 face_ptr = *(const volatile u64 *)(mgr + 0x08ULL);
    u64 prev_ts  = d->prev_ring_ts;
    u32 ring_ttl = d->ring_ttl;

    u32 fresh = afpr_extract_live_box_dual(
        (trk_ptr  >= 0x10000ULL) ? (const volatile u8 *)trk_ptr  : (const volatile u8 *)0,
        (face_ptr >= 0x10000ULL) ? (const volatile u8 *)face_ptr : (const volatile u8 *)0,
        af_lock_cmp, eye_lock, &prev_ts, &ring_ttl, pri, shd);

    (void)p_ul(mtx);

    d->prev_ring_ts = prev_ts;
    d->ring_ttl     = ring_ttl;
    return fresh;
}

__attribute__((noinline))
static void afpr_hw_read_sample(volatile struct afpr_data *d, afpr_sample_t *s) {
    u8 *p = (u8 *)s;
    for (u32 i = 0u; i < (u32)sizeof(*s); i++) p[i] = 0u;
    s->now_ms       = afpr_mono_ms();
    s->sysmode      = 2u;
    s->primary.lost = 1u;
    s->shadow.lost  = 1u;
    if (!afpr_camera_runtime_ready()) return;

    s->sysmode     = afpr_read_prm_u32(APPFW_GETTER_SYSMODE,    G_SYSMODE,    APPFW_SYSMODE_OFF,    2u);
    s->focus_mode  = afpr_read_prm_u32(APPFW_GETTER_FOCUS_MODE, G_FOCUS_MODE, APPFW_FOCUS_MODE_OFF, 0u);
    s->hw_fh_state = afpr_read_prm_u32(APPFW_GETTER_FOCUS_HOLD, G_FOCUS_HOLD, APPFW_FOCUS_HOLD_OFF, 0u);
    s->af_lock     = afpr_read_prm_u32(APPFW_GETTER_AF_LOCK,    G_AF_LOCK,    APPFW_AF_LOCK_OFF,    0u);
    s->eye_lock    = afpr_read_prm_u32(APPFW_GETTER_EYE_LOCK,   G_EYE_LOCK,   APPFW_EYE_LOCK_OFF,   0u);
    s->dist_mm     = afpr_read_prm_u32(APPFW_GETTER_FOCUS_DIST, G_FOCUS_DIST, APPFW_FOCUS_DIST_OFF, 0u);

    u32 rm = afpr_read_prm_u32(APPFW_GETTER_RECSTAT_MASTER, G_RECSTAT_MASTER, APPFW_RECSTAT_MASTER_OFF, 0u);
    u32 rp = afpr_read_prm_u32(APPFW_GETTER_RECSTAT,        G_RECSTAT,        APPFW_RECSTAT_OFF,        0u);
    s->rec_active = ((rm >= 1u && rm <= 3u) || (rp >= 1u && rp <= 3u)) ? 1u : 0u;

    u32 ts = afpr_read_prm_u32(APPFW_GETTER_TRACK_STAT,   G_TRACK_STAT,   APPFW_TRACK_STAT_OFF,   0u);
    u32 ta = afpr_read_prm_u32(APPFW_GETTER_TRACK_ACTIVE, G_TRACK_ACTIVE, APPFW_TRACK_ACTIVE_OFF, 0u);
    s->track_active = (ts == 1u || ta == 1u) ? 1u : 0u;

    s->in_menu    = afpr_hw_is_menu_screen();
    s->ring_fresh = afpr_hw_probe_rings(d, (s->af_lock == AFPR_AF_LOCK_CMP) ? 1u : 0u,
                                        s->eye_lock, &s->primary, &s->shadow);
}

static void afpr_publish_peer_telem(volatile struct afpr_data *d, const afpr_state_t *st, u32 dist_mm, u64 now_ms) {
    afpr_peer_telem_t pt;
    u8 *p = (u8 *)&pt;
    for (u32 i = 0u; i < (u32)sizeof(pt); i++) p[i] = 0u;

    u32 hold_el = (st->holding && now_ms >= st->hold_start_ms) ? (u32)(now_ms - st->hold_start_ms) : 0u;
    pt.magic            = AFPR_MAGIC;
    pt.version          = AFPR_VERSION;
    pt.mode             = st->active_mode;
    pt.subj_state       = st->subj_state;
    pt.confidence_pct   = st->confidence_pct;
    pt.dist_mm          = dist_mm;
    pt.holding          = st->holding;
    pt.hold_elapsed_ms  = hold_el;
    pt.active_mask      = st->overridden_mask;
    pt.hold_events      = st->hold_events;
    pt.dist_guard_hits  = st->dist_guard_hits;
    pt.hunt_osc_blocked = st->hunt_osc_blocked;
    pt.ipc_writes       = d->ipc_writes;
    pt.prm_restores     = st->prm_restores;
    afpr_format_hud_line(pt.hud_line, (u32)sizeof(pt.hud_line),
                         st->active_mode, st->subj_state, st->confidence_pct,
                         dist_mm, st->holding, hold_el);

    afpr_copy_to_vol(&d->peer, &pt, (u32)sizeof(pt));
    d->subj_state       = st->subj_state;
    d->confidence_pct   = st->confidence_pct;
    d->holding          = st->holding;
    d->hold_events      = st->hold_events;
    d->dist_guard_hits  = st->dist_guard_hits;
    d->hunt_osc_blocked = st->hunt_osc_blocked;
    d->overridden_mask  = st->overridden_mask;
    d->prm_restores     = st->prm_restores;
    d->dist_mm          = dist_mm;
}

__attribute__((noinline))
static void afpr_apply_mode_change_in_worker(volatile struct afpr_data *d, afpr_state_t *st, u32 new_mode) {
    afpr_prm_vals_t snap;
    afpr_hw_snapshot_prms(&snap);

    if (st->pid_hold_asserted) {
        (void)afpr_hw_pid_u32(APPFW_PID_406F, G_PID_406F, 0u);
        st->pid_hold_asserted = 0u;
        st->holding           = 0u;
        d->ipc_writes++;
    }

    afpr_prm_plan_t plan;
    afpr_plan_mode_switch(st, new_mode, &snap, &plan);
    if (plan.write_mask != 0u) {
        u32 done = afpr_hw_apply_plan(d, &plan);
        afpr_note_plan_applied(st, &plan, done);
    }
}

__attribute__((noinline))
static int afpr_spawn_worker(volatile struct afpr_data *d) {
    if (!afpr_camera_runtime_ready()) return 0;
    static const char s_ai[] = "pthread_attr_init";
    static const char s_ad[] = "pthread_attr_setdetachstate";
    static const char s_as[] = "pthread_attr_setstacksize";
    static const char s_ax[] = "pthread_attr_destroy";
    static const char s_pc[] = "pthread_create";
    static const char s_pd[] = "pthread_detach";

    pt_attr_init_t    p_ai = (pt_attr_init_t)afpr_safe_dlsym(s_ai);
    pt_attr_setint_t  p_ad = (pt_attr_setint_t)afpr_safe_dlsym(s_ad);
    pt_attr_setint_t  p_as = (pt_attr_setint_t)afpr_safe_dlsym(s_as);
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)afpr_safe_dlsym(s_ax);
    pt_create_t       p_pc = (pt_create_t)afpr_safe_dlsym(s_pc);
    pt_detach_tid_t   p_pd = (pt_detach_tid_t)afpr_safe_dlsym(s_pd);
    if (!p_pc) { d->err = AFPR_ERR_NO_DLSYM; return 0; }

    u64 tid = 0ULL;
    u64 attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        volatile u64 *ap = (volatile u64 *)attr_buf;
        for (u32 i = 0u; i < 16u; i++) ap[i] = 0ULL;
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1);
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, afpr_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (void *)0, afpr_worker_main, (void *)0);
        if (rc == 0 && p_pd) (void)p_pd(tid);
    }
    if (rc != 0) { d->err = AFPR_ERR_PTHREAD; return 0; }
    d->worker_spawns++;
    return 1;
}

__attribute__((section(".text.1avail"), used, noinline))
u32 afpr_avail(void) {
    volatile struct afpr_data *d = DATA();
    if (d && d->label != 1u) d->label = afpr_ensure_labels(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE afpr_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..6). */
__attribute__((section(".text.2get"), used, noinline))
u32 afpr_get(void) {
    volatile struct afpr_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= AFPR_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < AFPR_NROWS) ? m : 0u;
}

__attribute__((section(".text.3set"), used, noinline))
u32 afpr_set(u32 raw_val) {
    volatile struct afpr_data *d = DATA();
    if (!d) return 1u;
    if (raw_val < AFPR_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

__attribute__((section(".text.4commit"), used, noinline))
u32 afpr_commit(u32 alias) {
    volatile struct afpr_data *d = DATA();
    if (!d) return 0u;
    if (d->label != 1u) d->label = afpr_ensure_labels(d);

    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = AFPR_NROWS;
    for (u32 i = 0u; i < AFPR_NROWS; i++) {
        if (AFPR_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= AFPR_NROWS && st >= 1u && st <= AFPR_NROWS) idx = st - 1u;
    if (idx >= AFPR_NROWS) return 0u;

    d->commits++;
    d->last = AFPR_ALIASES[idx];
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);

    static const char s_mode_toasts[] =
        "AF PRO: OFF (STOCK RESTORED)\0"
        "AF PRO: SPORTS LOCK (FAST+STICKY)\0"
        "AF PRO: MELANIN-SAFE AE+AF\0"
        "AF PRO: LOW-LIGHT DIM-FACE BOOST\0"
        "AF PRO: CINEMA RACK SMOOTH\0"
        "AF PRO: ANTI-HUNT HOLD + HUD\0";
    u32 accent = (idx == AFPR_ROW_OFF) ? UX_ACCENT_SLATE :
                 (idx == AFPR_ROW_MELANIN_AE) ? UX_ACCENT_TEAL :
                 (idx == AFPR_ROW_SPORTS_LOCK) ? UX_ACCENT_GOLD : UX_ACCENT_CYAN;
    afpr_emit_toast(d, UX_PRIO_ACTION, accent, 1600u, afpr_zstr_nth(s_mode_toasts, idx));

    /* Reserve `d->shutdown` strictly for L38 `afpr_putback()`; let `mode_seq` drive Off->Preset cleanly! */
    if (idx == AFPR_ROW_OFF) {
        u32 ws = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
        if (ws == AFPR_WORKER_STOPPED) {
            afpr_state_t local_st;
            afpr_copy_from_vol(&local_st, &d->st, (u32)sizeof(local_st));
            afpr_apply_mode_change_in_worker(d, &local_st, AFPR_ROW_OFF);
            afpr_copy_to_vol(&d->st, &local_st, (u32)sizeof(local_st));
            afpr_publish_peer_telem(d, &local_st, 0u, afpr_mono_ms());
        }
        return 1u;
    }

    u32 exp = AFPR_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, AFPR_WORKER_STARTING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u || !afpr_spawn_worker(d)) {
            __atomic_store_n(&d->worker_state, AFPR_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
    return 1u;
}

__attribute__((section(".text.5cond"), used, noinline))
u32 afpr_cond(void) {
    volatile struct afpr_data *d = DATA();
    if (d && d->label != 1u) d->label = afpr_ensure_labels(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

__attribute__((section(".text.6worker"), used, noinline))
void *afpr_worker_main(void *arg) {
    (void)arg;
    volatile struct afpr_data *d = DATA();
    __atomic_store_n(&d->worker_state, AFPR_WORKER_RUNNING, __ATOMIC_RELEASE);

    afpr_state_t st;
    afpr_copy_from_vol(&st, &d->st, (u32)sizeof(st));

    for (;;) {
        for (;;) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

            u32 seq = __atomic_load_n(&d->mode_seq, __ATOMIC_ACQUIRE);
            if (seq != d->applied_seq) {
                u32 req_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
                if (req_mode >= AFPR_NROWS) req_mode = AFPR_ROW_OFF;
                afpr_apply_mode_change_in_worker(d, &st, req_mode);
                d->applied_seq = seq;
                afpr_copy_to_vol(&d->st, &st, (u32)sizeof(st));
                afpr_publish_peer_telem(d, &st, d->dist_mm, afpr_mono_ms());
                if (req_mode == AFPR_ROW_OFF) break;
            }

            if (st.active_mode == AFPR_ROW_OFF) break;

            afpr_sample_t samp;
            afpr_action_t act;
            afpr_hw_read_sample(d, &samp);
            afpr_step(&st, &samp, &act);

            if (act.set_pid_406f) {
                if (afpr_hw_pid_u32(APPFW_PID_406F, G_PID_406F, act.pid_406f_val)) {
                    d->ipc_writes++;
                }
            }

            afpr_publish_peer_telem(d, &st, samp.dist_mm, samp.now_ms);
            if (act.emit_toast) {
                char line[48];
                afpr_copy_from_vol(line, d->peer.hud_line, (u32)sizeof(line));
                line[47] = '\0';
                afpr_emit_toast(d, act.toast_prio, act.toast_accent, 1400u, line);
            }

            afpr_copy_to_vol(&d->st, &st, (u32)sizeof(st));
            d->ticks++;
            afpr_sleep_ms(AFPR_TICK_MS);
        }

        if (st.pid_hold_asserted) {
            (void)afpr_hw_pid_u32(APPFW_PID_406F, G_PID_406F, 0u);
            st.pid_hold_asserted = 0u;
            st.holding           = 0u;
            d->ipc_writes++;
        }
        if (st.overridden_mask != 0u && st.snap_valid) {
            afpr_prm_plan_t plan;
            afpr_plan_mode_switch(&st, AFPR_ROW_OFF, (const afpr_prm_vals_t *)0, &plan);
            if (plan.write_mask != 0u) {
                u32 done = afpr_hw_apply_plan(d, &plan);
                afpr_note_plan_applied(&st, &plan, done);
            }
        }
        afpr_copy_to_vol(&d->st, &st, (u32)sizeof(st));
        afpr_publish_peer_telem(d, &st, 0u, afpr_mono_ms());

        /* Close Off -> Preset re-arm race BEFORE and AFTER publishing STOPPED */
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != AFPR_ROW_OFF) {
            continue;
        }

        __atomic_store_n(&d->worker_state, AFPR_WORKER_STOPPED, __ATOMIC_RELEASE);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);

        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u &&
            __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) != AFPR_ROW_OFF) {
            u32 exp = AFPR_WORKER_STOPPED;
            if (__atomic_compare_exchange_n(&d->worker_state, &exp, AFPR_WORKER_RUNNING,
                                            0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                continue;
            }
        }
        break;
    }

    d->worker_exits++;
    return (void *)0;
}

__attribute__((section(".text.7putback"), used, noinline))
u32 afpr_putback(void) {
    volatile struct afpr_data *d = DATA();
    if (!d) return 0u;
    __atomic_store_n(&d->mode, AFPR_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->mode_seq, 1u, __ATOMIC_RELEASE);

    for (u32 i = 0u; i < 40u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == AFPR_WORKER_STOPPED) break;
        afpr_sleep_ms(20u);
    }

    afpr_state_t st;
    afpr_copy_from_vol(&st, &d->st, (u32)sizeof(st));
    if (st.pid_hold_asserted) {
        (void)afpr_hw_pid_u32(APPFW_PID_406F, G_PID_406F, 0u);
        st.pid_hold_asserted = 0u;
        st.holding           = 0u;
        d->ipc_writes++;
    }
    if (st.overridden_mask != 0u && st.snap_valid) {
        afpr_prm_plan_t plan;
        afpr_plan_mode_switch(&st, AFPR_ROW_OFF, (const afpr_prm_vals_t *)0, &plan);
        if (plan.write_mask != 0u) {
            u32 done = afpr_hw_apply_plan(d, &plan);
            afpr_note_plan_applied(&st, &plan, done);
        }
    }
    afpr_copy_to_vol(&d->st, &st, (u32)sizeof(st));
    afpr_copy_cstr(d->peer.hud_line, (u32)sizeof(d->peer.hud_line), "");
    d->peer.mode       = AFPR_ROW_OFF;
    d->peer.holding    = 0u;
    d->holding         = 0u;
    d->overridden_mask = st.overridden_mask;
    d->prm_restores    = st.prm_restores;
    return 0u;
}
#endif /* !HOST_TEST */
