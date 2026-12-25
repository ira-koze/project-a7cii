/*
 * evf_auto_debounce_block.c — Wave 24 G2: EVF Auto:1/Auto:2 + 500ms Anti-Chest Debounce
 *                             (`evf_auto_debounce_c2_v1`, Levels 36/37/38 — 0 CP patches, 0 NVRAM)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Modes (donor leaf 0x05AE9440, didx=0x02b, grp=43, sid=0x051c, aliases 210..214, parents=[]):
 *   0 (210): Auto:1 (Stock)    -> w25_override=0, debounce_ms=0   (LCD-open lock @ 0x25fbb38)
 *   1 (211): Auto:2 (Fast EVF) -> w25_override=2, debounce_ms=0   (Always-Ready EVF @ 0x25fbba8)
 *   2 (212): Auto:1 + 500ms    -> w25_override=0, debounce_ms=500 (LCD-open lock + anti-chest debounce)
 *   3 (213): Auto:2 + 500ms    -> w25_override=2, debounce_ms=500 (Always-Ready EVF + anti-chest debounce)
 *   4 (214): LCD-Only Lock     -> w25_override=7, debounce_ms=0   (Monitor lock @ 0x25fbb94)
 *
 * Anti-Chest-Trigger Debounce Protocol:
 *   - EYE_CONTACT_ON (0x268cd88): when debounce_ms > 0, records monotonic eye_seq, sets eye_pending=1,
 *     wakes persistent lightweight debounce worker thread (zero per-event thread spawn churn!), returns early.
 *   - EYE_CONTACT_OFF (0x268cf14): increments eye_seq, clears eye_pending=0, and chains to stock EYE_CONTACT_OFF
 *     (which exits immediately if EVF was never active — zero LCD flicker!).
 *   - Worker thread sleeps in 50 ms chunks while monitoring eye_seq and stop_req. When debounce_ms elapses
 *     with eye_seq unchanged AND eye_pending == 1 AND raw HW eye sensor (*(u32*)0x2880d28() == 1):
 *     clears eye_pending and calls orig_eye_on thunk (0x16565cc) so Sony executes full locked EVF switch.
 *   - Clean Level 38 Put-Back (`evf_putback`): zeroes w25_override & debounce_ms, sets stop_req=1, wakes worker
 *     via FUTEX_WAKE, waits until worker_alive == 0, unmaps worker stack.
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*u32ptr_fn_t)(void);
typedef void  (*void_fn_t)(void);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);

struct evf_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[20];
};

#ifndef EVF_INLINE_HOST_POOL
#include "evf_auto_debounce_pool.h"
#endif
#include "ux_toast_bus.h"

#define EVF_MAGIC            0x46564557u /* 'WEVF' */
#define EVF_NCHOICES         5u
#define EVF_DEBOUNCE_STEP_MS 50u

struct hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond;
    u32 e_putback;  /* +0x34: invoked by reclaim_pb_loader.c on Level 38 Put-Back */
    u32 e_eye_on;   /* +0x38: dispatched from cave tramp_eye_on (0x268cd88) */
    u32 e_eye_off;  /* +0x3c: dispatched from cave tramp_eye_off (0x268cf14) */
};
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/*
 * ABI LOCKED WITH evf_cave.S:
 *   +0x18 (dw[6]): w25_override (0=Stock/Auto:1, 2=Auto:2, 7=LCD-Only) — READ DIRECTLY BY CAVE!
 */
struct data {
    volatile u32 staged;        /* +0x00 dw[0] */
    volatile u32 gets;          /* +0x04 dw[1] */
    volatile u32 commits;       /* +0x08 dw[2] */
    volatile u32 last;          /* +0x0c dw[3] */
    volatile u32 label;         /* +0x10 dw[4] */
    volatile u32 label_id;      /* +0x14 dw[5] */
    volatile u32 w25_override;  /* +0x18 dw[6] (CAVE ABI!) */
    volatile u32 debounce_ms;   /* +0x1c dw[7] */
    volatile u32 cur_mode;      /* +0x20 dw[8] */
    volatile u32 eye_seq;       /* +0x24 dw[9] */
    volatile u32 eye_pending;   /* +0x28 dw[10] */
    volatile u32 wake_futex;    /* +0x2c dw[11] */
    volatile u32 suppressed_cnt;/* +0x30 dw[12] */
    volatile u32 committed_cnt; /* +0x34 dw[13] */
    volatile u32 aborted_raw0;  /* +0x38 dw[14] */
    volatile u32 toast_sent;    /* +0x3c dw[15] */
    volatile u32 worker_state;  /* 0=none, 1=starting, 2=running */
    volatile u32 stop_req;
    volatile u32 putback_cnt;
    volatile u32 err;
    u64 worker_stack;
    u64 rec_labels[2u * EVF_NLABELS];
};
_Static_assert(__builtin_offsetof(struct data, w25_override) == 0x18u, "w25_override must sit at +0x18 for evf_cave.S");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB page");

/* Ver. 2.01 donor rows 210..214 @ 0x05acec78 native row+0x60 raw values */
static const u32 EVF_RAW_VALS[EVF_NCHOICES] = { 0x1fu, 0x02u, 0x20u, 0x09u, 0x1eu };

/* Pure host+target mode & debounce logic */
static u32 evf_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < EVF_NCHOICES; i++) {
        if (EVF_ALIASES[i] == alias) return i;
    }
    return 99u;
}

static __attribute__((unused)) u32 evf_mode_from_raw(u32 raw) {
    for (u32 i = 0u; i < EVF_NCHOICES; i++) {
        if (EVF_RAW_VALS[i] == raw) return i;
    }
    return 99u;
}

static u32 evf_w25_for_mode(u32 mode) {
    if (mode == 1u || mode == 3u) return 2u; /* Auto:2 */
    if (mode == 4u) return 7u;               /* LCD-Only Lock */
    return 0u;                               /* Auto:1 (Stock) */
}

static u32 evf_debounce_for_mode(u32 mode) {
    return (mode == 2u || mode == 3u) ? 500u : 0u;
}

/* Pure availability helper: enabled (0) in Stills & Movie idle; greyed (1) ONLY during active Movie REC (1..3)! */
static u32 evf_avail_for_rec(u32 r0, u32 r1, u32 r2) {
    if ((r0 >= 1u && r0 <= 3u) || (r1 >= 1u && r1 <= 3u) || (r2 >= 1u && r2 <= 3u)) return 1u;
    return 0u;
}

static const char *evf_toast_text(u32 mode) {
    static const char s0[] = "EVF \xc2\xb7 AUTO:1 (LCD LOCK)";
    static const char s1[] = "EVF \xc2\xb7 AUTO:2 (ALWAYS READY)";
    static const char s2[] = "EVF \xc2\xb7 AUTO:1 + 500MS DEBOUNCE";
    static const char s3[] = "EVF \xc2\xb7 AUTO:2 + 500MS DEBOUNCE";
    static const char s4[] = "EVF \xc2\xb7 LCD-ONLY LOCK";
    if (mode == 1u) return s1;
    if (mode == 2u) return s2;
    if (mode == 3u) return s3;
    if (mode == 4u) return s4;
    return s0;
}

static u32 evf_toast_accent(u32 mode) {
    if (mode == 0u) return UX_ACCENT_SLATE;
    if (mode == 4u) return UX_ACCENT_GOLD;
    return UX_ACCENT_CYAN;
}

/* Pure debounce step evaluation (shared identically between HOST_TEST and AArch64 target):
 * Returns: 0=still waiting, 1=cancelled/aborted, 2=commit EYE_CONTACT_ON! */
struct evf_deb_eval_ops {
    u32 (*read_raw_eye)(void *ctx);
    void (*commit_eye_on)(void *ctx);
};

static int evf_on_eye_contact_on(volatile struct data *d, void (*wake_fn)(volatile struct data *)) {
    u32 deb = __atomic_load_n(&d->debounce_ms, __ATOMIC_ACQUIRE);
    if (deb == 0u) return 0; /* passthrough immediately to stock EYE_CONTACT_ON */
    __atomic_fetch_add(&d->eye_seq, 1u, __ATOMIC_ACQ_REL);
    __atomic_store_n(&d->eye_pending, 1u, __ATOMIC_RELEASE);
    __atomic_fetch_add(&d->suppressed_cnt, 1u, __ATOMIC_RELAXED);
    if (wake_fn) wake_fn(d);
    return 1; /* suppressed for debounce window */
}

static void evf_on_eye_contact_off(volatile struct data *d) {
    __atomic_fetch_add(&d->eye_seq, 1u, __ATOMIC_ACQ_REL);
    __atomic_store_n(&d->eye_pending, 0u, __ATOMIC_RELEASE);
}

/* Evaluates a completed debounce window for captured seq `cap_seq`. */
static u32 evf_finish_debounce(volatile struct data *d, u32 cap_seq, const struct evf_deb_eval_ops *ops, void *ctx) {
    if (__atomic_load_n(&d->stop_req, __ATOMIC_ACQUIRE) != 0u) return 1u;
    if (__atomic_load_n(&d->eye_pending, __ATOMIC_ACQUIRE) == 0u) return 1u;
    if (__atomic_load_n(&d->eye_seq, __ATOMIC_ACQUIRE) != cap_seq) return 1u;

    /* Re-verify raw hardware eye sensor (0x2880d28) before switching to EVF! */
    u32 raw = ops->read_raw_eye ? ops->read_raw_eye(ctx) : 0u;
    if (raw != 1u) {
        __atomic_store_n(&d->eye_pending, 0u, __ATOMIC_RELEASE);
        __atomic_fetch_add(&d->aborted_raw0, 1u, __ATOMIC_RELAXED);
        return 1u;
    }

    /* Final sequence check before commit */
    if (__atomic_load_n(&d->eye_seq, __ATOMIC_ACQUIRE) != cap_seq) return 1u;
    __atomic_store_n(&d->eye_pending, 0u, __ATOMIC_RELEASE);
    __atomic_fetch_add(&d->committed_cnt, 1u, __ATOMIC_RELAXED);
    if (ops->commit_eye_on) ops->commit_eye_on(ctx);
    return 2u;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    EVF_MAGIC, 1u, 0UL, 0UL,
    0x40u, 0x80u, 0xc0u, 0x100u, 0u, EVF_NCHOICES,
    0x140u, 0u, 0u, 0u
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)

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

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static void sleep_ms(u32 ms) {
    struct { long sec, nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    sc2(101, (long)&ts, 0L); /* nanosleep */
}

static u32 hw_read_raw_eye(void *ctx) {
    (void)ctx;
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_RAW_EYE_FN, G_RAW_EYE, 5u)) return 0u;
    u32 *p = FN(u32ptr_fn_t, APPFW_RAW_EYE_FN)();
    return p ? (*p ? 1u : 0u) : 0u;
}

static void hw_call_orig_eye_on(void *ctx) {
    (void)ctx;
    if (H.base < 0x10000UL) return;
    FN(void_fn_t, EVF_CAVE_ORIG_ON)();
}

static void hw_call_orig_eye_off(void) {
    if (H.base < 0x10000UL) return;
    FN(void_fn_t, EVF_CAVE_ORIG_OFF)();
}

/* Worker thread main body (invoked inside cloned thread with dedicated 16 KB stack) */
__attribute__((noinline, used)) static void evf_worker_main(void) {
    volatile struct data *d = DATA();
    struct evf_deb_eval_ops ops = { hw_read_raw_eye, hw_call_orig_eye_on };
    __atomic_store_n(&d->worker_state, 2u, __ATOMIC_RELEASE);

    for (;;) {
        if (__atomic_load_n(&d->stop_req, __ATOMIC_ACQUIRE) != 0u) break;
        if (__atomic_load_n(&d->eye_pending, __ATOMIC_ACQUIRE) == 0u) {
            u32 fut = __atomic_load_n(&d->wake_futex, __ATOMIC_ACQUIRE);
            if (__atomic_load_n(&d->stop_req, __ATOMIC_ACQUIRE) != 0u) break;
            if (__atomic_load_n(&d->eye_pending, __ATOMIC_ACQUIRE) == 0u) {
                /* futex(FUTEX_WAIT_PRIVATE = 128) */
                sc6(98, (long)&d->wake_futex, 128L, (long)fut, 0L, 0L, 0L);
            }
            continue;
        }
        u32 cap_seq = __atomic_load_n(&d->eye_seq, __ATOMIC_ACQUIRE);
        u32 target_ms = __atomic_load_n(&d->debounce_ms, __ATOMIC_ACQUIRE);
        u32 elapsed = 0u;
        while (elapsed < target_ms) {
            if (__atomic_load_n(&d->stop_req, __ATOMIC_ACQUIRE) != 0u) break;
            if (__atomic_load_n(&d->eye_seq, __ATOMIC_ACQUIRE) != cap_seq) break;
            if (__atomic_load_n(&d->eye_pending, __ATOMIC_ACQUIRE) == 0u) break;
            u32 step = target_ms - elapsed;
            if (step > EVF_DEBOUNCE_STEP_MS) step = EVF_DEBOUNCE_STEP_MS;
            sleep_ms(step);
            elapsed += step;
        }
        (void)evf_finish_debounce(d, cap_seq, &ops, 0);
    }

    __atomic_store_n(&d->worker_state, 0u, __ATOMIC_RELEASE);
    sc1(93, 0L); /* SYS_exit (thread-only exit, NOT exit_group!) */
    for (;;) {}
}

/* Freestanding AArch64 clone() with ZERO libc, ZERO ADRP, ZERO LSE */
__attribute__((noinline)) static void ensure_worker_started(volatile struct data *d) {
    u32 st = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (st != 0u) return;
    if (__atomic_exchange_n(&d->worker_state, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    __atomic_store_n(&d->stop_req, 0u, __ATOMIC_RELEASE);

    u64 stk = d->worker_stack;
    if (!stk) {
        long m = sc6(222, 0L, 16384L, 3L, 0x22L, -1L, 0L); /* mmap 16 KB RW anon */
        if ((u64)m >= 0xfffffffffffff000UL) {
            __atomic_store_n(&d->worker_state, 0u, __ATOMIC_RELEASE);
            return;
        }
        stk = (u64)m;
        d->worker_stack = stk;
    }
    u64 sp_top = (stk + 16384UL - 32UL) & ~15UL;
    /* CLONE_VM|CLONE_FS|CLONE_FILES|CLONE_SIGHAND|CLONE_THREAD = 0x10f00 */
    register long x8 __asm__("x8") = 220L; /* SYS_clone */
    register long x0 __asm__("x0") = 0x10f00L;
    register long x1 __asm__("x1") = (long)sp_top;
    register long x2 __asm__("x2") = 0L;
    register long x3 __asm__("x3") = 0L;
    register long x4 __asm__("x4") = 0L;
    register void (*fn)(void) __asm__("x9") = evf_worker_main;
    __asm__ volatile(
        "stp %[fn], xzr, [x1]\n\t"
        "svc #0\n\t"
        "cbnz x0, 1f\n\t"
        "ldr x9, [sp]\n\t"
        "blr x9\n\t"
        "mov x8, #93\n\t"
        "mov x0, #0\n\t"
        "svc #0\n\t"
        "1:\n\t"
        : "+r"(x0)
        : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), [fn] "r"(fn)
        : "memory", "cc", "x30"
    );
    if (x0 < 0) {
        __atomic_store_n(&d->worker_state, 0u, __ATOMIC_RELEASE);
    }
}

static void hw_wake_worker(volatile struct data *d) {
    ensure_worker_started(d);
    __atomic_fetch_add(&d->wake_futex, 1u, __ATOMIC_ACQ_REL);
    sc6(98, (long)&d->wake_futex, 129L, 1L, 0L, 0L, 0L); /* FUTEX_WAKE_PRIVATE = 129 */
}

static void trigger_osd_redraw(void) {
    if (H.base < 0x10000UL) return;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            *(volatile u32 *)dsb_va = 1u;
        }
    }
}

static void trigger_display_reapply(void) {
    if (H.base < 0x10000UL) return;
    /* Guard on initialized Sony UI runtime singletons so static/QEMU tests never jump into uninitialized Sony UI objects */
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000UL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (prologue_ok(H.base, APPFW_APPLY_DISP_FN, G_APPLY_DISP, 4u)) {
        FN(void_fn_t, APPFW_APPLY_DISP_FN)();
    }
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000UL) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000UL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(EVF_LEAF_SID);
    }
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0u;

    u64 a  = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[EVF_NLABELS];
    for (u32 i = 0u; i < EVF_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + EVF_LABELS[i].va_a);
        if (!(cur_a == EVF_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (EVF_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + EVF_LABELS[i].va_b);
            if (!(cur_b == EVF_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, EVF_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < EVF_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + EVF_LABELS[i].va_a)) != 4) { code = 5u; break; }
        if (EVF_LABELS[i].va_b) {
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + EVF_LABELS[i].va_b)) != 4) { code = 5u; break; }
        }
    }
    sc1(57, fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (d->label == 0u) d->label = label_init_once();
}

static u32 evf_read_rec_active(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_REC_STAT_FN, G_REC_STAT, 5u)) return 0u;
    u32 r0 = *(const volatile u32 *)(H.base + APPFW_REC_STAT0_OFF);
    u32 r1 = *(const volatile u32 *)(H.base + APPFW_REC_STAT1_OFF);
    u32 r2 = *(const volatile u32 *)(H.base + APPFW_REC_STAT2_OFF);
    return evf_avail_for_rec(r0, r1, r2);
}

__attribute__((section(".text.1avail"), used))
u32 evf_avail(void) {
    ensure_labels();
    /* Sony inhibit ABI: 0=enabled in Stills & Movie idle; 1=greyed out ONLY during active Movie REC (1..3)! */
    return evf_read_rec_active() ? 1u : 0u;
}

__attribute__((section(".text.2get"), used))
u32 evf_get(void) {
    ensure_labels();
    volatile struct data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= EVF_NCHOICES) return EVF_RAW_VALS[st - 1u];
    u32 m = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (m >= EVF_NCHOICES) m = 0u;
    return EVF_RAW_VALS[m];
}

__attribute__((section(".text.3set"), used))
u32 evf_set(u32 raw) {
    volatile struct data *d = DATA();
    u32 m = evf_mode_from_raw(raw);
    if (m < EVF_NCHOICES) __atomic_store_n(&d->staged, m + 1u, __ATOMIC_RELEASE);
    return 1u;
}

__attribute__((section(".text.4commit"), used))
u32 evf_commit(u32 alias) {
    ensure_labels();
    volatile struct data *d = DATA();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last = alias;

    u32 m = evf_mode_from_alias(alias);
    if (m >= EVF_NCHOICES) {
        d->err = 1u;
        return 0u;
    }

    u32 w25 = evf_w25_for_mode(m);
    u32 deb = evf_debounce_for_mode(m);
    __atomic_store_n(&d->w25_override, w25, __ATOMIC_RELEASE);
    __atomic_store_n(&d->debounce_ms,  deb, __ATOMIC_RELEASE);
    __atomic_store_n(&d->cur_mode,     m,   __ATOMIC_RELEASE);
    d->err = 0u;

    if (deb > 0u) {
        ensure_worker_started(d);
    } else {
        /* Cancel any pending eye debounce when switching to instant mode */
        evf_on_eye_contact_off(d);
    }

    /* Immediately re-evaluate display routing so Auto:1/Auto:2/LCD-Only takes effect live! */
    trigger_display_reapply();

    if (ux_post_toast(H.base, UX_SRC_EVF, UX_PRIO_ACTION, evf_toast_accent(m),
                      1500u, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, evf_toast_text(m))) {
        d->toast_sent++;
        trigger_osd_redraw();
    }
    notify_leaf_sid();
    return 1u;
}

__attribute__((section(".text.5cond"), used))
u32 evf_cond(void) {
    ensure_labels();
    return 1u;
}

__attribute__((section(".text.6putback"), used))
void evf_putback(void) {
    volatile struct data *d = DATA();
    d->putback_cnt++;
    __atomic_store_n(&d->w25_override, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->debounce_ms,  0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->eye_pending,  0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->cur_mode,     0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->stop_req,     1u, __ATOMIC_RELEASE);
    __atomic_fetch_add(&d->wake_futex, 1u, __ATOMIC_ACQ_REL);
    sc6(98, (long)&d->wake_futex, 129L, 1L, 0L, 0L, 0L); /* FUTEX_WAKE_PRIVATE */

    for (u32 i = 0u; i < 20u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == 0u) break;
        sleep_ms(10u);
    }
    if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == 0u && d->worker_stack) {
        sc2(215, (long)d->worker_stack, 16384L);
        d->worker_stack = 0UL;
    }
    trigger_display_reapply();
}

__attribute__((section(".text.7eye_on"), used))
void evf_hook_eye_on(void) {
    volatile struct data *d = DATA();
    if (!evf_on_eye_contact_on(d, hw_wake_worker)) {
        hw_call_orig_eye_on(0);
    }
}

__attribute__((section(".text.8eye_off"), used))
void evf_hook_eye_off(void) {
    volatile struct data *d = DATA();
    evf_on_eye_contact_off(d);
    hw_call_orig_eye_off();
}
#endif /* HOST_TEST */
