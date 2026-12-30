/*
 * anamorphic_ibis_block.c — Wave 39 Deliverable 2: True 2-Axis Anamorphic IBIS Directional
 *                           Scaling + 90-Degree Vertiscope Auto-Sync (`anamorphic_ibis_c2_v1`)
 *                           Level 37 Freestanding PIC Block (Pure Volatile AP->CP DMA,
 *                           0 NAND, 0 NVRAM, 0 B AP RX Cave, 0 Collisions Across All Peers)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A AP + ARMv7 Thumb-2 CP)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : didx=0x040D @ 0x05ADE0D8 (grp=1024, sid=0x07D8, en9=0->1, nrows=2->7,
 *                  sole parent cid=0x40A @ 0x05AC0DE8 has vis4c=0 && vis4e=0, 0 Tab 0..7 refs, 0 hijack refs!)
 *   - Orphan Rows: 7 exclusive rows from 0x05F7 r[26..32] @ 0x05A0A668..0x05A0AB6F
 *                  (aliases 5227..5233, RB-tree 0x7602f70: 1513 -> 1024):
 *                    Row 0 (5227): "Off"
 *                    Row 1 (5228): "1.33x Anamorphic IBIS"
 *                    Row 2 (5229): "1.5x Anamorphic IBIS"
 *                    Row 3 (5230): "1.6x Anamorphic IBIS"
 *                    Row 4 (5231): "1.8x Anamorphic IBIS"
 *                    Row 5 (5232): "2.0x Anamorphic IBIS"
 *                    Row 6 (5233): "Auto-Sync De-Sq + 90deg"
 *   - CP RAM     : Ephemeral 4096 B DMM via sen_dma_transfer + _Z20sen_control_cache_cpimj
 *                  (DMYL yield-aware!) + strict whitelist fence on:
 *                    0x001158C0..0x001158FF (64 B pure-data volatile per-axis mailbox)
 *                    0x00C2FF40..0x00C2FF7F (52 B executable SOLID .text Thumb-2 hook)
 *                    0x00AB7AC0..0x00AB7AFF (4 B b.w @ 0x00ab7afa via 64 B RMW)
 *                  Strict rec_status == 0 guard, volatile RAM snapshot before first write,
 *                  readback verification + automatic rollback on fault, and 100% bit-exact
 *                  stock CP RAM restore on Off AND L38 Put-Back (H+0x34)!
 */
#include "anamorphic_ibis_core.h"
#include "natv_card_bus.h"

typedef ai_u8  u8;
typedef ai_u16 u16;
typedef ai_u32 u32;
typedef ai_i32 i32;
#ifndef HOST_TEST
typedef unsigned long u64;
typedef long          i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*sc_alloc_t)(u32 size, u32 *handle);
typedef u64   (*sc_free_t)(u32 handle);
typedef u32   (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*sc_ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*sc_dmmcp_t)(int mode, int op, u64 *ptr, u32 size);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

struct anib_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[28]; };

#ifndef HOST_TEST
#include "anamorphic_ibis_pool.h"
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"
#else
#ifndef ANIBIS_NLABELS
#define ANIBIS_NLABELS 8u
#define ANIBIS_LEAF_SID 0x07D8u
static const u32 ANIBIS_ALIASES[ANIBIS_NROWS] = { 5227u, 5228u, 5229u, 5230u, 5231u, 5232u, 5233u };
#endif
#define UX_PRIO_INFO    1u
#define UX_PRIO_ACTION  2u
#define UX_PRIO_WARN    3u
#define UX_ACCENT_GOLD  0u
#define UX_ACCENT_TEAL  1u
#define UX_ACCENT_CYAN  2u
#define UX_ACCENT_WARN  3u
#define UX_ACCENT_SLATE 4u
#endif

#define AN_WORKER_STOPPED   0u
#define AN_WORKER_STARTING  1u
#define AN_WORKER_RUNNING   2u

#define AN_NR_OPENAT        56L
#define AN_NR_CLOSE         57L
#define AN_NR_READ          63L
#define AN_NR_PWRITE64      68L
#define AN_NR_NANOSLEEP     101L
#define AN_NR_MUNMAP        215L
#define AN_NR_MMAP          222L
#define AN_AT_FDCWD         (-100L)
#define AN_RAM_LO           0x400000000ULL
#define AN_RAM_HI           0x500000000ULL

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct anib_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 7 */
    u32 e_worker;       /* +0x30: anib_worker_main */
    u32 e_putback;      /* +0x34: anib_putback (invoked by reclaim_pb_loader L38!) */
    u32 hud_magic;      /* +0x38: 'ABIS' */
    u32 hud_data_off;   /* +0x3c: ANIBIS_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct anib_hdr) == 0x40u, "anib_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct anib_hdr, e_putback) == 0x34u, "e_putback @ +0x34");

/* 4 KB anonymous RW volatile control page (H.data) */
struct anib_data {
    /* dw[0..5]: standard L36/37/38 summary fields */
    u32 staged, gets, commits, last, label, label_id;

    /* dw[6..19]: core runtime control & telemetry */
    u32 err;             /* +0x18 (dw[6]) */
    u32 shutdown;        /* +0x1c (dw[7]): set to 1 on L38 Put-Back */
    u32 worker_state;    /* +0x20 (dw[8]) */
    u32 req_mode;        /* +0x24 (dw[9]): requested row 0..6 */
    u32 active_mode;     /* +0x28 (dw[10]): applied row 0..6 */
    u32 hook_installed;  /* +0x2c (dw[11]): 1 while 0x00ab7afa patched */
    u32 snap_valid;      /* +0x30 (dw[12]): 1 once stock CP snapshots saved */
    u32 cur_ratio_pct;   /* +0x34 (dw[13]) */
    u32 cur_gain_ax0;    /* +0x38 (dw[14]): Pitch */
    u32 cur_gain_ax1;    /* +0x3c (dw[15]): Yaw */
    u32 vert_swapped;    /* +0x40 (dw[16]) */
    u32 rec_refusals;    /* +0x44 (dw[17]) */
    u32 dma_writes;      /* +0x48 (dw[18]) */
    u32 restores;        /* +0x4c (dw[19]) */

    /* Extended stats */
    u32 ui_mode;         /* +0x50: 0..6 for lock-free anib_get() */
    u32 req_seq;         /* +0x54 */
    u32 req_seen;        /* +0x58 */
    u32 worker_spawns;   /* +0x5c */
    u32 worker_exits;    /* +0x60 */
    u32 rollbacks;       /* +0x64 */
    u32 fence_rejects;   /* +0x68 */
    u32 icache_flushes;  /* +0x6c */
    u32 dsq_state;       /* +0x70 */
    u32 roll_deg;        /* +0x74 */
    u32 imu_valid;       /* +0x78 */
    u32 vert_hyst_state; /* +0x7c */
    u32 mb_seq;          /* +0x80 */
    u32 toasts_posted;   /* +0x84 */
    u64 libobj_base;     /* +0x88 */
    u64 libsencore_base; /* +0x90 */

    u8  pad_to_hud[ANIBIS_HUD_DATA_OFF - 0x98u];

    /* +0x0200..+0x023F: lock-free 64 B HUD peer telemetry */
    struct anib_hud_telemetry hud;

    /* +0x0240+: label records + exact stock 64 B CP RAM snapshots for bit-exact restore! */
    u64 rec_labels[2u * ANIBIS_NLABELS];
    u8  snap_mailbox[64];   /* stock 0x001158C0..0x001158FF */
    u8  snap_cave[64];      /* stock 0x00C2FF40..0x00C2FF7F */
    u8  snap_site_line[64]; /* stock 0x00AB7AC0..0x00AB7AFF */
    u32 natv_pill_sig;      /* cached NATV pill signature to avoid redundant bus churn */
};
_Static_assert(__builtin_offsetof(struct anib_data, hud) == ANIBIS_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct anib_data) <= 4096u, "anib_data must fit in 4 KB page");

struct anib_cp_io {
    u32 verified_uipc_slot;
    u64 verified_dmm_buf;
#ifndef HOST_TEST
    sc_alloc_t  alloc;
    sc_free_t   dfree;
    sc_xfer_t   xfer;
    sc_ccache_t ccache;
    sc_dmmcp_t  dmm_cp;
    u32         dmm_handle;
    u64         dma_phys;
    i64         fd_mem;
    i64         dma_map;
    u64         dma_maplen;
    volatile u8 *dma_buf;
    int         dmm_yielded;
#else
    int         open_ok;
#endif
};

void *anib_worker_main(void *arg);

static void an_zero(void *p, u32 n) {
    volatile u8 *b = (volatile u8 *)p;
    for (u32 i = 0u; i < n; i++) b[i] = 0u;
}

static int an_eq(const u8 *a, const u8 *b, u32 n) {
    for (u32 i = 0u; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static inline u32 an_rd32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

static inline void an_wr32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)((v >> 8u) & 0xFFu);
    p[2] = (u8)((v >> 16u) & 0xFFu);
    p[3] = (u8)((v >> 24u) & 0xFFu);
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#else
__attribute__((used, visibility("hidden")))
#endif
const volatile struct anib_hdr H = {
    ANIBIS_MAGIC, ANIBIS_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, ANIBIS_NROWS, 0u, 0u,
    ANIBIS_MAGIC, ANIBIS_HUD_DATA_OFF
};

static inline volatile struct anib_data *D(void) {
    return (volatile struct anib_data *)(u64)H.data;
}

static inline natv_u64 an_appfw_base(void) {
    return (natv_u64)H.base;
}

#define AN_DSB_SY() __asm__ volatile("dsb sy" ::: "memory")

__attribute__((used))
void *memcpy(void *dst, const void *src, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (unsigned long i = 0UL; i < n; i++) d[i] = s[i];
    return dst;
}

__attribute__((used))
void *memset(void *dst, int c, unsigned long n) {
    volatile u8 *d = (volatile u8 *)dst;
    for (unsigned long i = 0UL; i < n; i++) d[i] = (u8)c;
    return dst;
}

static inline i64 an_sc6(i64 nr, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 x8 __asm__("x8") = nr;
    register i64 x0 __asm__("x0") = a;
    register i64 x1 __asm__("x1") = b;
    register i64 x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d;
    register i64 x4 __asm__("x4") = e;
    register i64 x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}

static void an_sleep_ms(u32 ms) {
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    ts.tv_sec  = (i64)(ms / 1000u);
    ts.tv_nsec = (i64)((ms % 1000u) * 1000000u);
    (void)an_sc6(AN_NR_NANOSLEEP, (i64)(u64)&ts, 0, 0, 0, 0, 0);
}

static void an_post_toast(volatile struct anib_data *d, u32 prio, u32 accent, const char *msg) {
    if (d) d->toasts_posted++;
    (void)ux_post_toast(H.base, UX_SRC_ANIBIS, prio, accent, 2000u, UX_TF_REPLACE_SRC, msg);
}

static int an_check_words(u64 addr, const u32 *exp, u32 n) {
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

static dlsym_t an_get_dlsym(void) {
    if (H.base < 0x10000ULL) return (dlsym_t)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (dlsym_t)0;
    if (!an_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return (dlsym_t)(H.base + APPFW_DLSYM);
}

static int an_parse_hex(const char **pp, u64 *out) {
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

static int an_contains_cstr(const char *hay, u32 hlen, const char *ndl) {
    u32 nl = 0u; while (ndl[nl]) nl++;
    if (nl == 0u || nl > hlen) return 0;
    for (u32 i = 0u; i + nl <= hlen; i++) {
        u32 j = 0u;
        while (j < nl && hay[i + j] == ndl[j]) j++;
        if (j == nl) return 1;
    }
    return 0;
}

static u64 an_find_lib_base(const char *so_name) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = an_sc6(AN_NR_OPENAT, AN_AT_FDCWD, (i64)(u64)s_maps, 0, 0, 0, 0);
    if (fd < 0) return 0ULL;
    char buf[512], line[256];
    u32 lpos = 0u; u64 found = 0ULL;
    for (;;) {
        i64 n = an_sc6(AN_NR_READ, fd, (i64)(u64)buf, (i64)sizeof(buf), 0, 0, 0);
        if (n <= 0) break;
        for (i64 i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n') {
                line[lpos] = '\0';
                if (an_contains_cstr(line, lpos, so_name)) {
                    const char *p = line;
                    u64 lo = 0ULL, hi = 0ULL, foff = 0ULL;
                    if (an_parse_hex(&p, &lo) && *p == '-') {
                        p++;
                        if (an_parse_hex(&p, &hi)) {
                            while (*p == ' ') p++;
                            while (*p && *p != ' ') p++;
                            while (*p == ' ') p++;
                            if (an_parse_hex(&p, &foff) && foff == 0ULL && lo >= 0x10000ULL) {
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
    (void)an_sc6(AN_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return found;
}

__attribute__((noinline))
static u32 an_label_init_once(volatile struct anib_data *d) {
    static const char s_libobj[] = "libObj.so";
    static const char s_pm[]     = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) {
        lb = an_find_lib_base(s_libobj);
        if (lb >= 0x10000ULL) d->libobj_base = lb;
    }
    if (lb < 0x10000ULL) return 2u;
    if (!an_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !an_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[ANIBIS_NLABELS];
    for (u32 i = 0u; i < ANIBIS_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + (u64)ANIBIS_LABELS[i].va_a);
        if (ca != ANIBIS_LABELS[i].exp_a && (ca >> 24u) != 1u) return 4u;
        if (ANIBIS_LABELS[i].va_b != 0u) {
            u32 cb = *(const volatile u32 *)(H.base + (u64)ANIBIS_LABELS[i].va_b);
            if (cb != ANIBIS_LABELS[i].exp_b && (cb >> 24u) != 1u) return 4u;
        }
        d->rec_labels[2u * i] = 0ULL;
        d->rec_labels[2u * i + 1u] = 0ULL;
        int tid = mkt((void *)table, ANIBIS_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = an_sc6(AN_NR_OPENAT, AN_AT_FDCWD, (i64)(u64)s_pm, 2L, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < ANIBIS_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (an_sc6(AN_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + (u64)ANIBIS_LABELS[i].va_a), 0, 0) != 4) {
            rc = 5u; break;
        }
        if (ANIBIS_LABELS[i].va_b != 0u) {
            if (an_sc6(AN_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + (u64)ANIBIS_LABELS[i].va_b), 0, 0) != 4) {
                rc = 5u; break;
            }
        }
    }
    (void)an_sc6(AN_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void an_ensure_labels(volatile struct anib_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 rc = an_label_init_once(d);
    __atomic_store_n(&d->label, rc, __ATOMIC_RELEASE);
}

/* Ver. 2.01 Read-Only PRM Getters (Prologue-Guarded!) */
static u32 an_read_rec_status(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!an_check_words(H.base + APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

static void an_read_imu_roll(u32 *out_roll, u32 *out_valid) {
    *out_roll  = 0u;
    *out_valid = 0u;
    if (H.base < 0x10000ULL) return;
    if (!an_check_words(H.base + APPFW_GETTER_ROLL, G_ROLL, 5u) ||
        !an_check_words(H.base + APPFW_GETTER_IMU_INV, G_IMU_INV, 5u)) return;
    u32 inv = *(const volatile u32 *)(H.base + APPFW_IMU_INV_OFF);
    u32 rol = *(const volatile u32 *)(H.base + APPFW_ROLL_OFF);
    if (inv == 0u && rol < 360u) {
        *out_roll  = rol;
        *out_valid = 1u;
    }
}

/* Lock-free peer discovery of dsqmenu_c2_v2 cached_state (0..10) */
static u32 an_read_peer_dsq_state(void) {
    if (H.base < 0x10000ULL) return 0u;
    u64 fn_va = *(const volatile u64 *)(H.base + ANIBIS_PEER_DSQ_LEAF + 0xA8ULL);
    if (fn_va < 0x10000ULL) return 0u;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0u;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != ANIBIS_PEER_DSQ_MAGIC || h64[1] != H.base) return 0u;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0u;
    const volatile u32 *dw = (const volatile u32 *)dp;
    u32 st = __atomic_load_n(&dw[ANIBIS_PEER_DSQ_STATE_W], __ATOMIC_ACQUIRE);
    return (st <= 10u) ? st : 0u;
}

/* Ephemeral 4096 B DMM AP->CP DMA session (DMYL yield-aware!) */
static u32 an_cp_open(volatile struct anib_data *d, struct anib_cp_io *io) {
    static const char s_libsc[] = "libsencore.so";
    static const char s_mem[]   = "/dev/mem";
    an_zero(io, (u32)sizeof(*io));
    io->fd_mem = -1L;

    u64 sb = d->libsencore_base;
    if (sb < 0x10000ULL) {
        sb = an_find_lib_base(s_libsc);
        if (sb >= 0x10000ULL) d->libsencore_base = sb;
    }
    if (sb < 0x10000ULL ||
        !an_check_words(sb + LIBSC_ALLOC,  G_SC_ALLOC,  4u) ||
        !an_check_words(sb + LIBSC_FREE,   G_SC_FREE,   4u) ||
        !an_check_words(sb + LIBSC_CCACHE, G_SC_CCACHE, 4u) ||
        !an_check_words(sb + LIBSC_DMMCP,  G_SC_DMMCP,  4u) ||
        !an_check_words(sb + LIBSC_XFER,   G_SC_XFER,   4u)) {
        return ANIBIS_ERR_NO_SENCORE;
    }
    io->alloc  = (sc_alloc_t)(sb + LIBSC_ALLOC);
    io->dfree  = (sc_free_t)(sb + LIBSC_FREE);
    io->ccache = (sc_ccache_t)(sb + LIBSC_CCACHE);
    io->dmm_cp = (sc_dmmcp_t)(sb + LIBSC_DMMCP);
    io->xfer   = (sc_xfer_t)(sb + LIBSC_XFER);

    io->dmm_yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 handle = 0u;
    u64 phys = 0ULL;
    for (u32 r = 0u; r < 4u; r++) {
        phys = io->alloc(4096u, &handle);
        if (phys) break;
        an_sleep_ms(10u);
    }
    if (!phys || (phys & 0x3FULL) || phys < AN_RAM_LO || phys + 4096ULL > AN_RAM_HI) {
        if (phys) (void)io->dfree(handle);
        if (io->dmm_yielded) { scope_dmm_yield_release((sdy_u64)H.base); io->dmm_yielded = 0; }
        return ANIBIS_ERR_DMM_ALLOC;
    }

    i64 fd = an_sc6(AN_NR_OPENAT, AN_AT_FDCWD, (i64)(u64)s_mem, 2L | 0x101000L /* O_RDWR|O_SYNC */, 0, 0, 0);
    if (fd < 0) {
        (void)io->dfree(handle);
        if (io->dmm_yielded) { scope_dmm_yield_release((sdy_u64)H.base); io->dmm_yielded = 0; }
        return ANIBIS_ERR_DEVMEM;
    }
    u64 lead   = phys & 0xFFFULL;
    u64 maplen = (lead + 4096ULL + 0xFFFULL) & ~0xFFFULL;
    i64 m = an_sc6(AN_NR_MMAP, 0, (i64)maplen, 3L, 1L, fd, (i64)(phys - lead));
    if ((m & 0xFFFL) != 0 || (u64)m >= 0xFFFFFFFFFFFFF000ULL) {
        (void)an_sc6(AN_NR_CLOSE, fd, 0, 0, 0, 0, 0);
        (void)io->dfree(handle);
        if (io->dmm_yielded) { scope_dmm_yield_release((sdy_u64)H.base); io->dmm_yielded = 0; }
        return ANIBIS_ERR_DEVMEM;
    }
    io->dmm_handle = handle;
    io->dma_phys   = phys;
    io->fd_mem     = fd;
    io->dma_map    = m;
    io->dma_maplen = maplen;
    io->dma_buf    = (volatile u8 *)((u64)m + lead);
    return ANIBIS_ERR_OK;
}

static void an_cp_close(struct anib_cp_io *io) {
    if (io->dma_map) {
        (void)an_sc6(AN_NR_MUNMAP, io->dma_map, (i64)io->dma_maplen, 0, 0, 0, 0);
        io->dma_map = 0L;
    }
    if (io->fd_mem >= 0) {
        (void)an_sc6(AN_NR_CLOSE, io->fd_mem, 0, 0, 0, 0, 0);
        io->fd_mem = -1L;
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

static int an_cp_read(struct anib_cp_io *io, u32 addr, u32 len, u8 *out) {
    if (len == 0u || len > 256u || addr < ANIBIS_CP_RAM_LO || (u64)addr + len > ANIBIS_CP_RAM_HI) return 0;
    u64 lo = (u64)addr & ~63ULL;
    u64 hi = ((u64)addr + (u64)len + 63ULL) & ~63ULL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    if (io->ccache(0, lo, n) != 0) return 0;
    if (io->xfer(0u, lo, io->dma_phys, n) != 0u) return 0;
    AN_DSB_SY();
    u32 off = (u32)((u64)addr - lo);
    for (u32 i = 0u; i < len; i++) out[i] = io->dma_buf[off + i];
    return 1;
}

/* Fence-enforced 64-byte cache-line RMW AP->CP DMA write + L1D/L2 invalidate + readback verify! */
static int an_cp_write_fenced(volatile struct anib_data *d, struct anib_cp_io *io,
                              u32 addr, const u8 *in, u32 len) {
    if (!anib_cp_write_allowed(addr, len, io->verified_uipc_slot)) {
        if (d) d->fence_rejects++;
        return 0;
    }
    u64 lo = (u64)addr & ~63ULL;
    u64 hi = ((u64)addr + (u64)len + 63ULL) & ~63ULL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    u32 off = (u32)((u64)addr - lo);
    if (off != 0u || (off + len) != n) {
        if (io->ccache(0, lo, n) != 0) return 0;
        if (io->xfer(0u, lo, io->dma_phys, n) != 0u) return 0;
        AN_DSB_SY();
    }
    for (u32 i = 0u; i < len; i++) io->dma_buf[off + i] = in[i];
    AN_DSB_SY();
    if (io->xfer(1u, io->dma_phys, lo, n) != 0u) return 0;
    if (io->ccache(1, lo, n) != 0) return 0;
    if (d) d->dma_writes++;
    return 1;
}

static int an_cp_trigger_clean(struct anib_cp_io *io, u32 addr, u32 len) {
    return (io->ccache(0, (u64)addr, len) == 0) ? 1 : 0;
}

/* Raw DMA 32-bit peek: deliberately performs NO CP cache maintenance before transfer. */
static int an_cp_peek_raw32(struct anib_cp_io *io, u32 addr, u32 *out) {
    if ((addr & 3u) != 0u || addr < ANIBIS_CP_RAM_LO || (u64)addr + 4ULL > ANIBIS_CP_RAM_HI) return 0;
    u64 lo = (u64)addr & ~63ULL;
    u64 hi = ((u64)addr + 4ULL + 63ULL) & ~63ULL;
    if (hi - lo != 64ULL) return 0;
    if (io->xfer(0u, lo, io->dma_phys, 64u) != 0u) return 0;
    AN_DSB_SY();
    u32 off = (u32)((u64)addr - lo);
    u8 b[4];
    for (u32 i = 0u; i < 4u; i++) b[i] = io->dma_buf[off + i];
    *out = an_rd32(b);
    return 1;
}

/* Fence-enforced raw 64-byte DMA RMW 32-bit poke with ZERO ccache calls (cp_wake_heal proven!). */
static int an_cp_poke_raw32(volatile struct anib_data *d, struct anib_cp_io *io, u32 addr, u32 val) {
    if (!anib_cp_write_allowed(addr, 4u, io->verified_uipc_slot)) {
        if (d) d->fence_rejects++;
        return 0;
    }
    if ((addr & 3u) != 0u || addr < ANIBIS_CP_RAM_LO || (u64)addr + 4ULL > ANIBIS_CP_RAM_HI) return 0;
    u64 lo = (u64)addr & ~63ULL;
    u64 hi = ((u64)addr + 4ULL + 63ULL) & ~63ULL;
    if (hi - lo != 64ULL) return 0;
    if (io->xfer(0u, lo, io->dma_phys, 64u) != 0u) return 0;
    AN_DSB_SY();
    u32 off = (u32)((u64)addr - lo);
    u8 b[4];
    an_wr32(b, val);
    for (u32 i = 0u; i < 4u; i++) io->dma_buf[off + i] = b[i];
    AN_DSB_SY();
    if (io->xfer(1u, io->dma_phys, lo, 64u) != 0u) return 0;
    AN_DSB_SY();
    if (d) d->dma_writes++;
    return 1;
}

/* Invalidate-only CP data-cache line (sen_control_cache_cp direction 1). */
static int an_cp_cache_invalidate(struct anib_cp_io *io, u32 addr, u32 len) {
    if (len == 0u || len > 4096u || addr < ANIBIS_CP_RAM_LO || (u64)addr + len > ANIBIS_CP_RAM_HI) return 0;
    u64 lo = (u64)addr & ~63ULL;
    u64 hi = ((u64)addr + (u64)len + 63ULL) & ~63ULL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    return (io->ccache(1, lo, n) == 0) ? 1 : 0;
}

/* Silicon-proven coherent CP-side SenSlave WR (sen_control_dmm_cp mode=1 op=1/8):
 * Allocates a DMA-writable CP DMM staging buffer (~0x36900000), DMA-writes + readback-verifies
 * the 16-byte UIPC node window, and commits via CP's own Cortex-R5 memcpy(dst, buf, 16) —
 * bypassing Ver. 2.01 AP-DMA rejection on runtime heap slot uipc_node+0x14 (0x01d005d4)! */
static int an_cp_dmm_write_16(volatile struct anib_data *d, struct anib_cp_io *io,
                              u32 dst, const u8 src16[16]) {
    if (!io->dmm_cp || io->verified_uipc_slot == 0u || dst != io->verified_uipc_slot) {
        if (d) d->fence_rejects++;
        return 0;
    }
    if ((dst & 3u) != 0u || dst < ANIBIS_CP_RAM_LO || (u64)dst + 16ULL > ANIBIS_CP_RAM_HI) return 0;

    u64 buf = (u64)dst;
    if (io->dmm_cp(1, 1, &buf, 16u) != 0) return 0;
    if (buf < (u64)ANIBIS_CP_RAM_LO || buf + 16ULL > (u64)ANIBIS_CP_DMM_HI) return 0;

    io->verified_dmm_buf = buf;
    if (!anib_cp_dmm_buf_allowed(buf, 16u, io->verified_dmm_buf)) {
        io->verified_dmm_buf = 0ULL;
        if (d) d->fence_rejects++;
        return 0;
    }

    u64 lo = buf & ~63ULL;
    u64 hi = (buf + 16ULL + 63ULL) & ~63ULL;
    u32 n  = (u32)(hi - lo);
    u32 off = (u32)(buf - lo);
    int ok = 0;
    if (n <= 4096u) {
        int prep_ok = 1;
        if (off != 0u || off + 16u != n) {
            if (io->ccache(0, lo, n) != 0 || io->xfer(0u, lo, io->dma_phys, n) != 0u) prep_ok = 0;
            else AN_DSB_SY();
        }
        if (prep_ok) {
            for (u32 i = 0u; i < 16u; i++) io->dma_buf[off + i] = src16[i];
            AN_DSB_SY();
            if (io->xfer(1u, io->dma_phys, lo, n) == 0u && io->ccache(1, lo, n) == 0) {
                /* Raw readback of staging buffer before committing to CP heap! */
                if (io->xfer(0u, lo, io->dma_phys, n) == 0u) {
                    AN_DSB_SY();
                    u8 rb[16];
                    for (u32 i = 0u; i < 16u; i++) rb[i] = io->dma_buf[off + i];
                    if (an_eq(rb, src16, 16u)) ok = 1;
                }
            }
        }
    }
    io->verified_dmm_buf = 0ULL;
    if (!ok) return 0;

    u64 dummy = (u64)dst;
    if (io->dmm_cp(1, 8, &dummy, 16u) != 0) return 0;
    if (d) d->dma_writes++;
    return 1;
}

static int an_spawn_worker(volatile struct anib_data *d) {
    dlsym_t sym = an_get_dlsym();
    if (!sym) { d->err = ANIBIS_ERR_PTHREAD; return 0; }
    static const char s_ai[] = "pthread_attr_init";
    static const char s_ad[] = "pthread_attr_setdetachstate";
    static const char s_as[] = "pthread_attr_setstacksize";
    static const char s_ax[] = "pthread_attr_destroy";
    static const char s_pc[] = "pthread_create";
    pt_attr_init_t    p_ai = (pt_attr_init_t)sym((void *)0, s_ai);
    pt_attr_setint_t  p_ad = (pt_attr_setint_t)sym((void *)0, s_ad);
    pt_attr_setint_t  p_as = (pt_attr_setint_t)sym((void *)0, s_as);
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)sym((void *)0, s_ax);
    pt_create_t       p_pc = (pt_create_t)sym((void *)0, s_pc);
    if (!p_pc) { d->err = ANIBIS_ERR_PTHREAD; return 0; }

    u64 tid = 0ULL;
    u64 attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        an_zero(attr_buf, (u32)sizeof(attr_buf));
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1);
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, anib_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (void *)0, anib_worker_main, (void *)0);
    }
    if (rc != 0) { d->err = ANIBIS_ERR_PTHREAD; return 0; }
    d->worker_spawns++;
    return 1;
}

#else
/* ---- Host / QEMU unit-test hooks injected by test_anamorphic_ibis_v1.c ---- */
static struct anib_data *g_host_d;
static inline volatile struct anib_data *D(void) { return g_host_d; }
static inline natv_u64 an_appfw_base(void) { return 0ULL; }
static void an_sleep_ms(u32 ms);
static void an_post_toast(volatile struct anib_data *d, u32 prio, u32 accent, const char *msg);
static void an_ensure_labels(volatile struct anib_data *d);
static u32  an_read_rec_status(void);
static void an_read_imu_roll(u32 *out_roll, u32 *out_valid);
static u32  an_read_peer_dsq_state(void);
static u32  an_cp_open(volatile struct anib_data *d, struct anib_cp_io *io);
static void an_cp_close(struct anib_cp_io *io);
static int  an_cp_read(struct anib_cp_io *io, u32 addr, u32 len, u8 *out);
static int  an_cp_write_fenced(volatile struct anib_data *d, struct anib_cp_io *io,
                               u32 addr, const u8 *in, u32 len);
static int  an_cp_trigger_clean(struct anib_cp_io *io, u32 addr, u32 len);
static int  an_cp_peek_raw32(struct anib_cp_io *io, u32 addr, u32 *out);
static int  an_cp_poke_raw32(volatile struct anib_data *d, struct anib_cp_io *io, u32 addr, u32 val);
static int  an_cp_cache_invalidate(struct anib_cp_io *io, u32 addr, u32 len);
static int  an_cp_dmm_write_16(volatile struct anib_data *d, struct anib_cp_io *io,
                               u32 dst, const u8 src16[16]);
static int  an_spawn_worker(volatile struct anib_data *d);
#endif

/* =========================================================================
 * Core CP Hook Install / Mailbox Update / I-Cache Flush / Bit-Exact Restore
 * ========================================================================= */

static void an_clear_natv_pill(volatile struct anib_data *d) {
    if (d) d->natv_pill_sig = 0u;
    volatile struct natv_bus *bus = natv_discover_bus(an_appfw_base());
    if (!bus) return;
    (void)natv_clear_pill(bus, NATV_SRC_ANAM_IBIS);
    (void)natv_clear_card(bus, NATV_SRC_ANAM_IBIS);
}

static void an_sync_natv_pill(volatile struct anib_data *d) {
    if (!d) return;
    u32 active = (d->hook_installed != 0u && d->cur_ratio_pct != 100u && d->shutdown == 0u) ? 1u : 0u;
    u32 sig = active ? (0x80000000u | ((d->vert_swapped ? 1u : 0u) << 16u) | (d->cur_ratio_pct & 0xFFFFu)) : 0u;
    if (sig == d->natv_pill_sig) return;
    volatile struct natv_bus *bus = natv_discover_bus(an_appfw_base());
    if (!bus) return;
    if (!active) {
        (void)natv_clear_pill(bus, NATV_SRC_ANAM_IBIS);
        (void)natv_clear_card(bus, NATV_SRC_ANAM_IBIS);
        d->natv_pill_sig = 0u;
        return;
    }
    char ptxt[NATV_PILL_TEXT_CAP];
    if (anib_fmt_pill(ptxt, (u32)sizeof(ptxt), active, d->cur_ratio_pct, d->vert_swapped)) {
        u32 acc = d->vert_swapped ? NATV_ACCENT_GOLD : NATV_ACCENT_TEAL;
        if (natv_publish_pill(bus, NATV_SRC_ANAM_IBIS, acc, NATV_PF_SHOW_REC, 0u, 0u, ptxt) != 0u) {
            d->natv_pill_sig = sig;
        }
    }
}

static void an_sync_hud(volatile struct anib_data *d) {
    if (!d) return;
    volatile struct anib_hud_telemetry *h = &d->hud;
    h->version      = ANIBIS_VERSION;
    h->mode         = d->active_mode;
    h->hook_active  = d->hook_installed;
    h->ratio_pct    = d->cur_ratio_pct;
    h->gain_pitch   = d->cur_gain_ax0;
    h->gain_yaw     = d->cur_gain_ax1;
    h->vert_swapped = d->vert_swapped;
    h->roll_deg     = d->roll_deg;
    h->imu_valid    = d->imu_valid;
    h->dsq_state    = d->dsq_state;
    h->last_err     = d->err;
    h->dma_writes   = d->dma_writes;
    h->restores     = d->restores;
    h->rollbacks    = d->rollbacks;
    h->seq          = d->mb_seq;
    __atomic_store_n(&h->magic, ANIBIS_MAGIC, __ATOMIC_RELEASE);
    an_sync_natv_pill(d);
}

/* Readback-verified fenced write of a full 64-byte cache line */
static int an_cp_write_verify_64(volatile struct anib_data *d, struct anib_cp_io *io,
                                 u32 line_va, const u8 want64[64]) {
    u8 rb[64];
    if (!an_cp_write_fenced(d, io, line_va, want64, 64u)) return 0;
    if (!an_cp_read(io, line_va, 64u, rb)) return 0;
    return an_eq(rb, want64, 64u);
}

/* Hardware-verified Wake-Heal CP L1 I-Cache + Branch Predictor Flush (ICIALLUIS+BPIALLIS).
 * Uses cp_wake_heal_block.c's exact proven raw-poke flow (ZERO ccache(0) mid-swap!):
 *   1. Verify uipc_node+0x14 == 0x00BEF5C3 and cold cave 0x00C2FF00 == 64 zero bytes.
 *   2. Write & readback-verify 56 B ICIALLUIS+BPIALLIS+receipt stub at 0x00C2FF00.
 *   3. Read r_before from 0x00117380.
 *   4. Raw-poke fn_slot = 0x00C2FF00 (NO ccache!), raw-peek verify, invalidate fn_slot,
 *      trigger ccache(0, 0x00117380, 64), poll/verify receipt r_after > r_before.
 *   5. Raw-poke restore fn_slot = 0x00BEF5C3, invalidate fn_slot, dual readback verify
 *      (raw peek + cached read, with fenced fallback if needed).
 *   6. ONLY zero 0x00C2FF00 after final_rb == 0x00BEF5C3 is verified! */
static int an_try_cp_icache_flush(volatile struct anib_data *d, struct anib_cp_io *io) {
    u8 b4[4], cold[64], zeros[64], stub64[64];
    an_zero(zeros, 64u);
    if (!an_cp_read(io, ANIBIS_CP_UIPC_HDL_VA, 4u, b4)) return 0;
    u32 uipc_node = an_rd32(b4);
    if ((uipc_node & 3u) || uipc_node < ANIBIS_CP_RAM_LO || uipc_node + 0x24u >= ANIBIS_CP_RAM_HI) return 0;

    u32 fn_slot = uipc_node + ANIBIS_CP_UIPC_FN_OFF;
    if (!an_cp_read(io, fn_slot, 4u, b4)) return 0;
    if (an_rd32(b4) != ANIBIS_CP_UIPC_STOCK_FN) return 0;

    an_zero(stub64, 64u);
    for (u32 i = 0u; i < 14u; i++) an_wr32(stub64 + i * 4u, ANIBIS_ICACHE_STUB[i]);

    /* Coexist cleanly with cp_wake_heal: 0x00C2FF00 may be either all-zero stock OR already
     * hold the exact identical 56 B ICIALLUIS+BPIALLIS tail-call stub left by Wake-Heal! */
    if (!an_cp_read(io, ANIBIS_CP_COLD_CAVE_VA, 64u, cold)) return 0;
    int cold_was_zero = an_eq(cold, zeros, 64u);
    int cold_has_stub = an_eq(cold, stub64, 64u);
    if (!cold_was_zero && !cold_has_stub) return 0;

    if (cold_was_zero) {
        if (!an_cp_write_verify_64(d, io, ANIBIS_CP_COLD_CAVE_VA, stub64)) {
            (void)an_cp_write_fenced(d, io, ANIBIS_CP_COLD_CAVE_VA, zeros, 64u);
            return 0;
        }
    }

    if (!an_cp_read(io, ANIBIS_CP_RECEIPT_VA, 4u, b4)) {
        if (cold_was_zero) (void)an_cp_write_fenced(d, io, ANIBIS_CP_COLD_CAVE_VA, zeros, 64u);
        return 0;
    }
    u32 r_before = an_rd32(b4);

    io->verified_uipc_slot = fn_slot;

    /* Tier 1: Fast raw-poke fn_slot -> 0x00C2FF00 WITHOUT calling ccache(0) mid-swap! */
    int flushed = 0;
    int rp_ok = an_cp_poke_raw32(d, io, fn_slot, ANIBIS_CP_COLD_CAVE_VA);
    u32 rp_rb = 0u;
    int rp_rb_ok = rp_ok ? an_cp_peek_raw32(io, fn_slot, &rp_rb) : 0;
    if (rp_ok && rp_rb_ok && rp_rb == ANIBIS_CP_COLD_CAVE_VA) {
        int inv_ok = an_cp_cache_invalidate(io, fn_slot, 4u);
        u32 inv_rb = 0u;
        int inv_rb_ok = inv_ok ? an_cp_peek_raw32(io, fn_slot, &inv_rb) : 0;
        if (inv_ok && inv_rb_ok && inv_rb == ANIBIS_CP_COLD_CAVE_VA) {
            if (an_cp_trigger_clean(io, ANIBIS_CP_RECEIPT_VA, 64u)) {
                for (u32 poll = 0u; poll < 4u; poll++) {
                    if (an_cp_read(io, ANIBIS_CP_RECEIPT_VA, 4u, b4) && an_rd32(b4) > r_before) {
                        flushed = 1;
                        break;
                    }
                }
            }
        }
    }

    /* Immediate restore after Tier 1 attempt + dual readback verify */
    int rest_ok = an_cp_poke_raw32(d, io, fn_slot, ANIBIS_CP_UIPC_STOCK_FN);
    u32 rest_rb = 0u, final_rb = 0u;
    int rest_rb_ok  = rest_ok ? an_cp_peek_raw32(io, fn_slot, &rest_rb) : 0;
    int rest_inv_ok = an_cp_cache_invalidate(io, fn_slot, 4u);
    int final_rb_ok = an_cp_peek_raw32(io, fn_slot, &final_rb);
    int rest_verified = (rest_ok && rest_rb_ok && rest_rb == ANIBIS_CP_UIPC_STOCK_FN &&
                         rest_inv_ok && final_rb_ok && final_rb == ANIBIS_CP_UIPC_STOCK_FN) ? 1 : 0;
    if (!rest_verified) {
        u8 stock_b[4];
        an_wr32(stock_b, ANIBIS_CP_UIPC_STOCK_FN);
        int wr_ok = an_cp_write_fenced(d, io, fn_slot, stock_b, 4u);
        final_rb = 0u;
        final_rb_ok = an_cp_peek_raw32(io, fn_slot, &final_rb);
        rest_verified = (wr_ok && final_rb_ok && final_rb == ANIBIS_CP_UIPC_STOCK_FN) ? 1 : 0;
    }
    if (!rest_verified) {
        /* If Tier 1 rawpoke never took effect (e.g. Ver. 2.01 AP-DMA heap rejection),
         * cached read confirms fn_slot is still stock 0x00BEF5C3 so Tier 2 can run cleanly. */
        if (an_cp_read(io, fn_slot, 4u, b4) && an_rd32(b4) == ANIBIS_CP_UIPC_STOCK_FN) {
            rest_verified = 1;
        }
    } else {
        if (!an_cp_read(io, fn_slot, 4u, b4) || an_rd32(b4) != ANIBIS_CP_UIPC_STOCK_FN) {
            rest_verified = 0;
        }
    }

    /* Tier 2 (Silicon-Proven Ver. 2.01 Path): On physical ILCE-7CM2 hardware, direct AP-DMA
     * writes to runtime heap uipc_node+0x14 (0x01d005d4) are silently ignored. Fall back to
     * CP's own coherent SenSlave WR (sen_control_dmm_cp mode=1 op=1/8, Cortex-R5 memcpy)! */
    if (!flushed && rest_verified) {
        u8 node_orig[16], node_patch[16];
        if (an_cp_read(io, fn_slot, 16u, node_orig) && an_rd32(node_orig) == ANIBIS_CP_UIPC_STOCK_FN) {
            for (u32 i = 0u; i < 16u; i++) node_patch[i] = node_orig[i];
            an_wr32(node_patch, ANIBIS_CP_COLD_CAVE_VA);
            if (an_cp_dmm_write_16(d, io, fn_slot, node_patch)) {
                if (an_cp_trigger_clean(io, ANIBIS_CP_RECEIPT_VA, 64u)) {
                    for (u32 poll = 0u; poll < 4u; poll++) {
                        if (an_cp_read(io, ANIBIS_CP_RECEIPT_VA, 4u, b4) && an_rd32(b4) > r_before) {
                            flushed = 1;
                            break;
                        }
                    }
                }
                int dmm_rest_ok = an_cp_dmm_write_16(d, io, fn_slot, node_orig);
                int rb_stock = (an_cp_read(io, fn_slot, 4u, b4) && an_rd32(b4) == ANIBIS_CP_UIPC_STOCK_FN) ? 1 : 0;
                if (!dmm_rest_ok || !rb_stock) {
                    u8 stock_b[4];
                    an_wr32(stock_b, ANIBIS_CP_UIPC_STOCK_FN);
                    (void)an_cp_write_fenced(d, io, fn_slot, stock_b, 4u);
                    rb_stock = (an_cp_read(io, fn_slot, 4u, b4) && an_rd32(b4) == ANIBIS_CP_UIPC_STOCK_FN) ? 1 : 0;
                }
                rest_verified = rb_stock;
            }
        }
    }

    io->verified_uipc_slot = 0u;

    /* CRITICAL FAIL-SAFE: ONLY zero 0x00C2FF00 if it was originally zero AND fn_slot == 0x00BEF5C3
     * is verified! Leaving the valid tail-call stub intact is safe; zeroing live code crashes CP! */
    if (cold_was_zero && rest_verified) {
        (void)an_cp_write_fenced(d, io, ANIBIS_CP_COLD_CAVE_VA, zeros, 64u);
    }
    if (flushed && rest_verified) {
        d->icache_flushes++;
        return 1;
    }
    return 0;
}

/* Roll back any partially written CP cache lines from exact volatile RAM snapshots */
static void an_rollback_from_snap(volatile struct anib_data *d, struct anib_cp_io *io, int restore_site) {
    if (!d->snap_valid) return;
    u8 s_site[64], s_cave[64], s_mb[64];
    for (u32 i = 0u; i < 64u; i++) {
        s_site[i] = d->snap_site_line[i];
        s_cave[i] = d->snap_cave[i];
        s_mb[i]   = d->snap_mailbox[i];
    }
    int cave_safe_to_clear = 1;
    if (restore_site) {
        (void)an_cp_write_fenced(d, io, ANIBIS_CP_SITE_LINE_VA, s_site, 64u);
        cave_safe_to_clear = an_try_cp_icache_flush(d, io);
    }
    /* Always clear mailbox first (magic!=ABIS makes hook fail-closed to exact stock 0x1B35).
     * Only zero executable hook cave if I-cache flush succeeded or site was never patched! */
    (void)an_cp_write_fenced(d, io, ANIBIS_CP_MAILBOX_VA, s_mb, 64u);
    if (cave_safe_to_clear) {
        (void)an_cp_write_fenced(d, io, ANIBIS_CP_HOOK_CAVE_VA, s_cave, 64u);
    }
    d->hook_installed = 0u;
    d->snap_valid     = 0u;
    d->rollbacks++;
}

/* Restore 100% bit-exact stock CP RAM (called on Row 0 Off AND L38 Put-Back!) */
static u32 an_restore_stock_cp(volatile struct anib_data *d) {
    if (!d->hook_installed && !d->snap_valid) {
        d->cur_ratio_pct = 100u;
        d->cur_gain_ax0  = ANIBIS_STOCK_GAIN;
        d->cur_gain_ax1  = ANIBIS_STOCK_GAIN;
        d->vert_swapped  = 0u;
        d->active_mode   = ANIBIS_MODE_OFF;
        return ANIBIS_ERR_OK;
    }
    struct anib_cp_io io;
    u32 oerr = an_cp_open(d, &io);
    if (oerr != ANIBIS_ERR_OK) return oerr;

    u8 s_site[64], s_cave[64], s_mb[64];
    for (u32 i = 0u; i < 64u; i++) {
        s_site[i] = d->snap_site_line[i];
        s_cave[i] = d->snap_cave[i];
        s_mb[i]   = d->snap_mailbox[i];
    }

    /* Order: restore branch site FIRST -> flush CP I-cache -> zero hook cave & mailbox! */
    u32 err = ANIBIS_ERR_OK;
    if (!an_cp_write_verify_64(d, &io, ANIBIS_CP_SITE_LINE_VA, s_site)) {
        err = ANIBIS_ERR_VERIFY;
    } else {
        int flushed = an_try_cp_icache_flush(d, &io);
        if (!an_cp_write_verify_64(d, &io, ANIBIS_CP_MAILBOX_VA, s_mb)) {
            err = ANIBIS_ERR_VERIFY;
        } else if (!flushed) {
            err = ANIBIS_ERR_ICACHE;
        } else if (!an_cp_write_verify_64(d, &io, ANIBIS_CP_HOOK_CAVE_VA, s_cave)) {
            err = ANIBIS_ERR_VERIFY;
        }
    }
    an_cp_close(&io);

    if (err == ANIBIS_ERR_OK) {
        d->hook_installed = 0u;
        d->snap_valid     = 0u;
        d->cur_ratio_pct  = 100u;
        d->cur_gain_ax0   = ANIBIS_STOCK_GAIN;
        d->cur_gain_ax1   = ANIBIS_STOCK_GAIN;
        d->vert_swapped   = 0u;
        d->active_mode    = ANIBIS_MODE_OFF;
        d->restores++;
    }
    return err;
}

/* Apply a directional IBIS plan to CP RAM (with strict rec_status == 0 guard!) */
static u32 an_apply_plan_cp(volatile struct anib_data *d, u32 mode,
                            const struct anib_gain_plan *plan, int is_live_autosync_update) {
    /* Strict REC guard: refuse hook install/removal/mode switches while recording! */
    if (!is_live_autosync_update && an_read_rec_status() != 0u) {
        d->rec_refusals++;
        return ANIBIS_ERR_REC_ACTIVE;
    }

    if (!plan->active) {
        if (d->hook_installed) {
            u32 rerr = an_restore_stock_cp(d);
            if (rerr == ANIBIS_ERR_OK) d->active_mode = mode;
            return rerr;
        }
        d->cur_ratio_pct = 100u;
        d->cur_gain_ax0  = ANIBIS_STOCK_GAIN;
        d->cur_gain_ax1  = ANIBIS_STOCK_GAIN;
        d->vert_swapped  = 0u;
        d->active_mode   = mode;
        return ANIBIS_ERR_OK;
    }

    struct anib_cp_io io;
    u32 oerr = an_cp_open(d, &io);
    if (oerr != ANIBIS_ERR_OK) return oerr;

    /* Fast path: hook already installed -> ONLY update 64 B data mailbox (0 code writes!) */
    if (d->hook_installed) {
        u8 mb64[64];
        u32 next_seq = d->mb_seq + 1u;
        anib_pack_mailbox_64b(mb64, plan, next_seq, (mode == ANIBIS_MODE_AUTO_SYNC) ? 1u : 0u);
        if (!an_cp_write_verify_64(d, &io, ANIBIS_CP_MAILBOX_VA, mb64)) {
            an_cp_close(&io);
            return ANIBIS_ERR_VERIFY;
        }
        an_cp_close(&io);
        d->mb_seq        = next_seq;
        d->cur_ratio_pct = plan->ratio_pct;
        d->cur_gain_ax0  = plan->gain_ax0;
        d->cur_gain_ax1  = plan->gain_ax1;
        d->vert_swapped  = plan->swapped;
        d->active_mode   = mode;
        return ANIBIS_ERR_OK;
    }

    /* First-time hook installation: snapshot exact stock CP cache lines & verify pre-flight guards! */
    u8 cur_mb[64], cur_cave[64], cur_site[64], cur_tail[4], zeros[64];
    an_zero(zeros, 64u);
    if (!an_cp_read(&io, ANIBIS_CP_MAILBOX_VA, 64u, cur_mb) ||
        !an_cp_read(&io, ANIBIS_CP_HOOK_CAVE_VA, 64u, cur_cave) ||
        !an_cp_read(&io, ANIBIS_CP_SITE_LINE_VA, 64u, cur_site) ||
        !an_cp_read(&io, ANIBIS_CP_SITE_TAIL_VA, 4u, cur_tail)) {
        an_cp_close(&io);
        return ANIBIS_ERR_DMA_RD;
    }

    /* Pre-flight Guard 1: mailbox 0x001158C0 (+64B) & executable cave 0x00C2FF40 (+64B) MUST be 100% zero stock */
    if (!an_eq(cur_mb, zeros, 64u) || !an_eq(cur_cave, zeros, 64u)) {
        an_cp_close(&io);
        return ANIBIS_ERR_GUARD_CAVE;
    }
    /* Pre-flight Guard 2: 0x00ab7afa..0x00ab7b03 MUST match exact 10 B Ver. 2.01 stock bytes */
    if (!an_eq(cur_site + ANIBIS_CP_SITE_LINE_OFF, ANIBIS_STOCK_SITE_10B, 6u) ||
        !an_eq(cur_tail, ANIBIS_STOCK_SITE_10B + 6u, 4u)) {
        an_cp_close(&io);
        return ANIBIS_ERR_GUARD_SITE;
    }

    /* Save exact volatile RAM snapshots BEFORE first write! */
    for (u32 i = 0u; i < 64u; i++) {
        d->snap_mailbox[i]   = cur_mb[i];
        d->snap_cave[i]      = cur_cave[i];
        d->snap_site_line[i] = cur_site[i];
    }
    d->snap_valid = 1u;

    /* Ordered crash-proof install (ZERO stale-L1I window!):
     *   Step 1: Write & verify 64 B pure-data mailbox (0x001158C0)
     *   Step 2: Write & verify 56 B zero-clobber executable Thumb-2 hook (0x00C2FF40)
     *   Step 3: Pre-branch CP L1 I-cache flush -> guarantees 0x00C2FF40 is live in L1I
     *           BEFORE 0x00ab7afa ever jumps to it (0 stale-zero execution risk!)
     *   Step 4: Write & verify 4 B b.w #0x00C2FF40 at 0x00ab7afa (via 64 B line RMW)
     *   Step 5: Post-branch CP L1 I-cache flush -> activates 0x00ab7afa immediately!
     * Any failure rolls back ALL cache lines cleanly from snapshot! */
    u8 mb64[64], cave64[64], patched_site[64];
    u32 next_seq = d->mb_seq + 1u;
    anib_pack_mailbox_64b(mb64, plan, next_seq, (mode == ANIBIS_MODE_AUTO_SYNC) ? 1u : 0u);
    an_zero(cave64, 64u);
    for (u32 i = 0u; i < ANIBIS_THUMB_HOOK_LEN; i++) cave64[i] = ANIBIS_THUMB_HOOK_52B[i];
    for (u32 i = 0u; i < 64u; i++) patched_site[i] = cur_site[i];
    for (u32 i = 0u; i < 4u; i++)  patched_site[ANIBIS_CP_SITE_LINE_OFF + i] = ANIBIS_PATCH_BW_4B[i];

    if (!an_cp_write_verify_64(d, &io, ANIBIS_CP_MAILBOX_VA, mb64) ||
        !an_cp_write_verify_64(d, &io, ANIBIS_CP_HOOK_CAVE_VA, cave64)) {
        an_rollback_from_snap(d, &io, 0);
        an_cp_close(&io);
        return ANIBIS_ERR_VERIFY;
    }
    if (!an_try_cp_icache_flush(d, &io)) {
        an_rollback_from_snap(d, &io, 0);
        an_cp_close(&io);
        return ANIBIS_ERR_ICACHE;
    }
    if (!an_cp_write_verify_64(d, &io, ANIBIS_CP_SITE_LINE_VA, patched_site)) {
        an_rollback_from_snap(d, &io, 1);
        an_cp_close(&io);
        return ANIBIS_ERR_VERIFY;
    }

    if (!an_try_cp_icache_flush(d, &io)) {
        an_rollback_from_snap(d, &io, 1);
        an_cp_close(&io);
        return ANIBIS_ERR_ICACHE;
    }
    an_cp_close(&io);

    d->hook_installed = 1u;
    d->mb_seq         = next_seq;
    d->cur_ratio_pct  = plan->ratio_pct;
    d->cur_gain_ax0   = plan->gain_ax0;
    d->cur_gain_ax1   = plan->gain_ax1;
    d->vert_swapped   = plan->swapped;
    d->active_mode    = mode;
    return ANIBIS_ERR_OK;
}

/* =========================================================================
 * Level 37 Menu Callbacks (Ordered .text.1avail .. .text.7putback)
 * ========================================================================= */

#if !defined(HOST_TEST) && !defined(__APPLE__)
#define ANIB_SEC(s) __attribute__((section(s), used, noinline))
#else
#define ANIB_SEC(s) __attribute__((noinline))
#endif

ANIB_SEC(".text.1avail")
u32 anib_avail(void) {
    volatile struct anib_data *d = D();
    if (d && d->label != 1u) an_ensure_labels(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE anib_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..6). */
ANIB_SEC(".text.2get")
u32 anib_get(void) {
    volatile struct anib_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= ANIBIS_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < ANIBIS_NROWS) ? m : 0u;
}

ANIB_SEC(".text.3set")
u32 anib_set(u32 raw_val) {
    volatile struct anib_data *d = D();
    if (!d) return 1u;
    if (raw_val < ANIBIS_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

ANIB_SEC(".text.4commit")
u32 anib_commit(u32 alias) {
    volatile struct anib_data *d = D();
    if (!d) return 0u;
    if (d->label != 1u) an_ensure_labels(d);

    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = ANIBIS_NROWS;
    for (u32 i = 0u; i < ANIBIS_NROWS; i++) {
        if (ANIBIS_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= ANIBIS_NROWS && st >= 1u && st <= ANIBIS_NROWS) idx = st - 1u;
    if (idx >= ANIBIS_NROWS) return 0u;

    /* Immediate REC-active guard before accepting any mode transition! */
    if (an_read_rec_status() != 0u) {
        d->rec_refusals++;
        d->err = ANIBIS_ERR_REC_ACTIVE;
        an_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "IBIS LOCKED \xc2\xb7 STOP REC FIRST");
        an_sync_hud(d);
        return 1u;
    }

    d->commits++;
    d->last = ANIBIS_ALIASES[idx];
    __atomic_store_n(&d->ui_mode, idx, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, idx, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);

    /* Ensure worker processes the mode switch (and stays alive ONLY during Row 6 Auto-Sync!) */
    u32 exp = AN_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, AN_WORKER_STARTING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u || !an_spawn_worker(d)) {
            __atomic_store_n(&d->worker_state, AN_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
    return 1u;
}

ANIB_SEC(".text.5cond")
u32 anib_cond(void) {
    volatile struct anib_data *d = D();
    if (d && d->label != 1u) an_ensure_labels(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

ANIB_SEC(".text.6worker")
void *anib_worker_main(void *arg) {
    (void)arg;
    volatile struct anib_data *d = D();
    __atomic_store_n(&d->worker_state, AN_WORKER_RUNNING, __ATOMIC_RELEASE);

    u32 cur_mode = d->active_mode;
    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 seq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        if (seq != d->req_seen) {
            d->req_seen = seq;
            u32 want = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
            cur_mode = want;

            u32 dsq = (want == ANIBIS_MODE_AUTO_SYNC) ? an_read_peer_dsq_state() : 0u;
            u32 roll = 0u, valid = 0u;
            if (want == ANIBIS_MODE_AUTO_SYNC) an_read_imu_roll(&roll, &valid);
            d->dsq_state = dsq;
            d->roll_deg  = roll;
            d->imu_valid = valid;

            u32 vh = d->vert_hyst_state;
            struct anib_gain_plan plan;
            anib_compute_plan(want, dsq, roll, valid, vh, &vh, &plan);
            d->vert_hyst_state = vh;

            u32 err = (want == ANIBIS_MODE_OFF)
                      ? an_restore_stock_cp(d)
                      : an_apply_plan_cp(d, want, &plan, 0);
            d->err = err;

            if (err == ANIBIS_ERR_REC_ACTIVE) {
                __atomic_store_n(&d->ui_mode, d->active_mode, __ATOMIC_RELEASE);
                an_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "IBIS LOCKED \xc2\xb7 STOP REC FIRST");
            } else if (err != ANIBIS_ERR_OK) {
                __atomic_store_n(&d->ui_mode, d->active_mode, __ATOMIC_RELEASE);
                an_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "ANAMORPHIC IBIS: CP GUARD FAIL");
            } else {
                char msg[48];
                anib_fmt_toast(msg, (u32)sizeof(msg), want, &plan);
                u32 acc = (want == ANIBIS_MODE_OFF) ? UX_ACCENT_SLATE :
                          (plan.swapped ? UX_ACCENT_GOLD : UX_ACCENT_TEAL);
                an_post_toast(d, UX_PRIO_ACTION, acc, msg);
            }
            an_sync_hud(d);

            /* Only Row 6 (Auto-Sync + 90 deg Vertiscope) needs background polling! */
            if (want != ANIBIS_MODE_AUTO_SYNC) {
                break;
            }
        }

        if (cur_mode != ANIBIS_MODE_AUTO_SYNC) break;

        /* Row 6 live poll (every 200 ms): sync peer dsqmenu_c2_v2 + PRM 0x0F92 Roll! */
        u32 dsq = an_read_peer_dsq_state();
        u32 roll = 0u, valid = 0u;
        an_read_imu_roll(&roll, &valid);
        d->dsq_state = dsq;
        d->roll_deg  = roll;
        d->imu_valid = valid;

        u32 vh = d->vert_hyst_state;
        struct anib_gain_plan plan;
        anib_compute_plan(ANIBIS_MODE_AUTO_SYNC, dsq, roll, valid, vh, &vh, &plan);
        d->vert_hyst_state = vh;

        if (plan.gain_ax0 != d->cur_gain_ax0 || plan.gain_ax1 != d->cur_gain_ax1 ||
            plan.active != (d->hook_installed ? 1u : 0u)) {
            /* If recording, defer any hook install/uninstall; live mailbox gain swap allowed only if idle! */
            if (an_read_rec_status() == 0u) {
                u32 err = an_apply_plan_cp(d, ANIBIS_MODE_AUTO_SYNC, &plan, 1);
                d->err = err;
                if (err == ANIBIS_ERR_OK) {
                    char msg[48];
                    anib_fmt_toast(msg, (u32)sizeof(msg), ANIBIS_MODE_AUTO_SYNC, &plan);
                    an_post_toast(d, UX_PRIO_INFO, plan.swapped ? UX_ACCENT_GOLD : UX_ACCENT_CYAN, msg);
                }
            }
        }
        an_sync_hud(d);
        an_sleep_ms(200u);
    }

    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u && d->hook_installed) {
        d->err = an_restore_stock_cp(d);
    }
    an_sync_hud(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, AN_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

/* Level 38 Put-Back hook (invoked automatically by reclaim_pb_loader.c via H+0x34!) */
ANIB_SEC(".text.7putback")
void anib_putback(void) {
    volatile struct anib_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, ANIBIS_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  ANIBIS_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
    for (u32 wait = 0u; wait < 120u; wait++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == AN_WORKER_STOPPED) break;
        an_sleep_ms(10u);
    }
    if (d->hook_installed || d->snap_valid) {
        d->err = an_restore_stock_cp(d);
    }
    an_clear_natv_pill(d);
    an_sync_hud(d);
}
