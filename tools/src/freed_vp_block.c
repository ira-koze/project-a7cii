/*
 * freed_vp_block.c — Wave 43 Track 3: Native FreeD D1 60 Hz Virtual Production Camera Tracker
 *                    + SMPTE RIS camdkit Live Lens Metadata Sidecar Logger
 *                    Level 37 Freestanding PIC Block (`freed_vp_c2_v1`, Tab 0 G04 #16)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Live Twins, 0 Collisions, 0 B RX Caves):
 *   - Donor Leaf : didx=0x03F9 @ 0x05ADA248 (grp=1004, sid=0x07CA, en9=0->1, nrows=2->6,
 *                  native scr=(0x02E1,0x04B7), stmv=(1,1), +0x70=0x01BF20E0, +0xBC=0x0B81,
 *                  0 Tab 0..7 refs, sole parent cid=0x03F8 @ 0x05A8FF78 has vis4c==0 && vis4e==0!)
 *   - Orphan Rows: 6 exclusive rows from 0x05F7 r[33..38] @ 0x05A0AB70..0x05A0AFC0
 *                  (aliases 5234..5239, RB-tree 0x7602f70: 1513 -> 1004):
 *                    Row 0 (5234): "Off"
 *                    Row 1 (5235): "FreeD D1 60Hz (LAN)"
 *                    Row 2 (5236): "FreeD + camdkit Log"
 *                    Row 3 (5237): "camdkit Sidecar Only"
 *                    Row 4 (5238): "Zero / Tare Origin"
 *                    Row 5 (5239): "Live VP Telemetry"
 *   - Peer Optics: 100% RO lock-free appFw.so PRMs + automatic Vintage Lens Bank ('VLNS') fallback!
 *   - SD I/O     : Strict 0-NAND Ver. 2.01 libInfraFsys.so removable SD ONLY (/nondev/rm2 + /dev/mmcaa
 *                  + mount table 0x07E5D0F8; 0 NAND partitions, 0 temp-dir writes, fail-closed if drv==0!)
 *   - Safety     : 0 NVRAM, 0 NAND, 0 /tmp/, 0 paid licenses, 0 ABS64/RELATIVE, 0 Section 1B ptrs,
 *                  0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD insns/regs, lock-free fvp_get(), clean L38!
 */
#include "freed_vp_core.h"

typedef fvp_u8  u8;
typedef fvp_u16 u16;
typedef fvp_i16 i16;
typedef fvp_u32 u32;
typedef fvp_i32 i32;
typedef fvp_u64 u64;
typedef fvp_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

struct fvp_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "freed_vp_pool.h"
#include "ux_toast_bus.h"
#else
#ifndef FVP_NLABELS
#define FVP_NLABELS  7u
#define FVP_LEAF_SID 0x07CAu
static const u32 FVP_ALIASES[FVP_NROWS] = { 5234u, 5235u, 5236u, 5237u, 5238u, 5239u };
#endif
#ifndef UX_PRIO_WARN
#define UX_PRIO_WARN   0u
#define UX_PRIO_ACTION 1u
#define UX_PRIO_INFO   2u
#define UX_ACCENT_GOLD 0u
#define UX_ACCENT_TEAL 1u
#define UX_ACCENT_CYAN 2u
#define UX_ACCENT_WARN 3u
#define UX_ACCENT_SLATE 4u
#endif
#endif

#define FVP_WORKER_STOPPED   0u
#define FVP_WORKER_STARTING  1u
#define FVP_WORKER_RUNNING   2u

/* Linux AArch64 Syscall Numbers */
#define FVP_NR_IOCTL         29L
#define FVP_NR_MKDIRAT       34L
#define FVP_NR_OPENAT        56L
#define FVP_NR_CLOSE         57L
#define FVP_NR_READ          63L
#define FVP_NR_WRITE         64L
#define FVP_NR_PWRITE64      68L
#define FVP_NR_NANOSLEEP     101L
#define FVP_NR_CLOCK_GETTIME 113L
#define FVP_NR_SOCKET        198L
#define FVP_NR_SENDTO        206L
#define FVP_NR_SETSOCKOPT    208L
#define FVP_NR_MUNMAP        215L
#define FVP_NR_MMAP          222L

#define FVP_AT_FDCWD         (-100L)
#define FVP_AF_INET          2
#define FVP_SOCK_DGRAM       2
#define FVP_SOCK_NONBLOCK    04000
#define FVP_SOCK_CLOEXEC     02000000
#define FVP_SOL_SOCKET       1
#define FVP_SO_BROADCAST     6
#define FVP_MSG_NOSIGNAL     0x4000
#define FVP_SIOCGIFADDR      0x8915L

/* Ver. 2.01 libInfraFsys.so Open Flags */
#define FVP_FSYS_O_RDONLY    0x01u
#define FVP_FSYS_O_WR_NEW    0x0Eu /* W | CREAT | TRUNC */
#define FVP_FSYS_CHUNK_MAX   4096u

struct fvp_sockaddr_in {
    u16 sin_family;
    u16 sin_port;
    u32 sin_addr;
    u8  sin_zero[8];
};

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct fvp_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: fvp_worker_main */
    u32 e_putback;      /* +0x34: fvp_putback (invoked by reclaim_pb_loader L38!) */
    u32 hud_magic;      /* +0x38: 'FRVP' */
    u32 hud_data_off;   /* +0x3c: FVP_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct fvp_hdr) == 0x40u, "fvp_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct fvp_hdr, e_avail)   == 0x18u, "e_avail @ +0x18");
_Static_assert(__builtin_offsetof(struct fvp_hdr, e_worker)  == 0x30u, "e_worker @ +0x30");
_Static_assert(__builtin_offsetof(struct fvp_hdr, e_putback) == 0x34u, "e_putback @ +0x34");

/* 4 KB anonymous RW volatile control page (H.data) */
struct fvp_data {
    /* dw[0..5]: standard L36/37/38 summary fields */
    u32 staged, gets, commits, last, label, label_id;

    /* dw[6..23]: core runtime control & telemetry */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 Put-Back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 req_mode;           /* +0x24 (dw[9]): requested FVP_MODE_* */
    u32 active_mode;        /* +0x28 (dw[10]): active worker FVP_MODE_* */
    u32 ui_mode;            /* +0x2c (dw[11]): displayed row 0..5 for lock-free fvp_get() */
    u32 prev_active_mode;   /* +0x30 (dw[12]): restored after 1-tap Tare */
    u32 udp_active;         /* +0x34 (dw[13]): 1 while UDP sender socket live */
    u32 dst_ip_be32;        /* +0x38 (dw[14]): active validated RFC1918 IPv4 */
    u32 dst_port;           /* +0x3c (dw[15]): active UDP destination port */
    u32 pkts_sent;          /* +0x40 (dw[16]): monotonic FreeD D1 packets transmitted */
    u32 log_samples;        /* +0x44 (dw[17]): samples captured in active/last take */
    u32 sidecars_written;   /* +0x48 (dw[18]): camdkit JSON sidecars flushed to SD */
    u32 mmap_live;          /* +0x4c (dw[19]): active scratch mmap count (0 when Off/L38!) */
    u32 tare_count;         /* +0x50 (dw[20]): monotonic origin tare count */
    u32 ip_rejected;        /* +0x54 (dw[21]): 1 when FREED.CFG public IP blocked */
    u32 cfg_loaded;         /* +0x58 (dw[22]): 1 when FREED.CFG parsed */
    u32 vlens_hits;         /* +0x5c (dw[23]): Vintage Lens Bank fallback samples */

    /* Extended volatile runtime state */
    u32 req_seq;
    u32 req_seen;
    u32 tare_req_seq;
    u32 tare_seen_seq;
    u32 worker_spawns;
    u32 worker_exits;
    u32 fsys_inited;
    u32 fsys_avail;         /* 0=absent(host/QEMU), 1=all ok, 2=partial(fail closed!) */
    u32 fsys_drv;
    u32 toasts_posted;
    u32 take_seq;
    u32 io_errors;
    u32 udp_errors;
    u32 natv_action_seq;
    u32 natv_minimized;
    u32 natv_publishes;
    u64 libobj_base;
    void *fsys_fn[8];       /* 0:GetMountDrives 1:GetDriveLetter 2:Open 3:Close 4:Read 5:Write 6:Mkdir 7:Flush */
    u64 rec_labels[2u * FVP_NLABELS]; /* 112 B */

    /* Exact pad to FVP_HUD_DATA_OFF (0x0200) */
    u8 pad_to_hud[FVP_HUD_DATA_OFF - 0x0158u];

    /* +0x0200..+0x023F: lock-free 64 B peer telemetry struct ('FRVP' v1) */
    struct fvp_hud_telemetry hud;

    /* +0x0240+: runtime config, tare origin, smoothing filter & latest pose */
    struct fvp_config     cfg;
    struct fvp_tare_state tare;
    struct fvp_imu_filter filt;
    struct fvp_pose       last_pose;
    char                  clip_stem[FVP_CLIP_STEM_CAP];
};
_Static_assert(__builtin_offsetof(struct fvp_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct fvp_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct fvp_data, mmap_live)    == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct fvp_data, hud)          == FVP_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct fvp_data) <= 4096u, "fvp_data must fit in 4 KB control page");

/* Lazy Anonymous Scratch (~64 KB, mapped ONLY while worker active -> mmap_live == 0 on Off/L38!) */
struct fvp_scratch {
    struct fvp_log_sample samples[FVP_LOG_RING_CAP]; /* 55,296 B */
    char cfg_buf[FVP_CFG_MAX_BYTES];                 /*  2,048 B */
    char json_chunk[4096];                           /*  4,096 B */
    char line_tmp[512];                              /*    512 B */
    char sd_dir_priv[32];
    char sd_dir_lab[48];
    char sd_path[96];
    struct fvp_pose rec_meta;
    char rec_clip[FVP_CLIP_STEM_CAP];
};
#define FVP_SCRATCH_BYTES (((sizeof(struct fvp_scratch)) + 4095ULL) & ~4095ULL)
_Static_assert(FVP_SCRATCH_BYTES <= 131072ULL, "Lazy scratch must stay <= 128 KB");

void *fvp_worker_main(void *arg);

static void fvp_zero(void *p, u32 n) {
    volatile u8 *b = (volatile u8 *)p;
    for (u32 i = 0u; i < n; i++) b[i] = 0u;
}

static void fvp_copy(void *dst, const void *src, u32 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0u; i < n; i++) d[i] = s[i];
}

#ifndef HOST_TEST
static const char *fvp_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) { while (*tbl != '\0') tbl++; tbl++; idx--; }
    return tbl;
}
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#else
__attribute__((used, visibility("hidden")))
#endif
const volatile struct fvp_hdr H = {
    FVP_MAGIC, FVP_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, FVP_NROWS, 0u, 0u,
    FVP_MAGIC, FVP_HUD_DATA_OFF
};

static inline volatile struct fvp_data *D(void) {
    return (volatile struct fvp_data *)(u64)H.data;
}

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

static inline i64 fvp_sc6(i64 nr, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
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

static u64 fvp_mono_us(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    (void)fvp_sc6(FVP_NR_CLOCK_GETTIME, 1L, (i64)(u64)&ts, 0, 0, 0, 0);
    if (ts.sec < 0) return 0ULL;
    return (u64)ts.sec * 1000000ULL + (u64)(ts.nsec / 1000L);
}

static void fvp_sleep_us(u32 us) {
    if (us == 0u) return;
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(us / 1000000u);
    ts.nsec = (i64)((us % 1000000u) * 1000u);
    (void)fvp_sc6(FVP_NR_NANOSLEEP, (i64)(u64)&ts, 0, 0, 0, 0, 0);
}

static void *fvp_mmap_anon(volatile struct fvp_data *d, u64 len) {
    u64 sz = (len + 4095ULL) & ~4095ULL;
    i64 r = fvp_sc6(FVP_NR_MMAP, 0, (i64)sz, 3L, 0x22L, -1L, 0L);
    if (r < 0 && r > -4096) return (void *)0;
    if ((u64)r < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)(u64)r;
}

static void fvp_munmap_anon(volatile struct fvp_data *d, void *p, u64 len) {
    if (!p) return;
    u64 sz = (len + 4095ULL) & ~4095ULL;
    (void)fvp_sc6(FVP_NR_MUNMAP, (i64)(u64)p, (i64)sz, 0, 0, 0, 0);
    if (d && d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static int fvp_check_words(u64 addr, const u32 *exp, u32 n) {
    if (addr < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static dlsym_t fvp_get_dlsym(void) {
    if (H.base < 0x10000ULL) return (dlsym_t)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (dlsym_t)0;
    if (!fvp_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return (dlsym_t)(H.base + APPFW_DLSYM);
}

static void fvp_request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!fvp_check_words(H.base + APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    }
}

static void fvp_post_toast(volatile struct fvp_data *d, u32 prio, u32 accent, const char *msg) {
    if (d) d->toasts_posted++;
    if (H.base >= 0x10000ULL && msg && msg[0] != '\0') {
        (void)ux_post_toast(H.base, UX_SRC_FREED_VP, prio, accent, 2000u, UX_TF_REPLACE_SRC, msg);
        fvp_request_appfw_redraw();
    }
}

static inline volatile struct natv_bus *fvp_natv_bus(void) {
    return natv_discover_bus((natv_u64)H.base);
}

static int fvp_parse_hex(const char **pp, u64 *out) {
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

static int fvp_contains_cstr(const char *hay, u32 hlen, const char *ndl) {
    u32 nl = fvp_strlen(ndl);
    if (nl == 0u || nl > hlen) return 0;
    for (u32 i = 0u; i + nl <= hlen; i++) {
        u32 j = 0u;
        while (j < nl && hay[i + j] == ndl[j]) j++;
        if (j == nl) return 1;
    }
    return 0;
}

static u64 fvp_find_lib_base(const char *so_name) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = fvp_sc6(FVP_NR_OPENAT, FVP_AT_FDCWD, (i64)(u64)s_maps, 0, 0, 0, 0);
    if (fd < 0) return 0ULL;
    char buf[512], line[256];
    u32 ln = 0u;
    u64 found = 0ULL;
    for (;;) {
        i64 r = fvp_sc6(FVP_NR_READ, fd, (i64)(u64)buf, (i64)sizeof(buf), 0, 0, 0);
        if (r <= 0) break;
        for (i64 i = 0; i < r && found == 0ULL; i++) {
            char c = buf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                continue;
            }
            line[ln] = '\0';
            if (fvp_contains_cstr(line, ln, so_name)) {
                const char *p = line;
                u64 lo = 0ULL, hi = 0ULL, off = 1ULL;
                if (fvp_parse_hex(&p, &lo) && *p++ == '-' && fvp_parse_hex(&p, &hi) && *p++ == ' ') {
                    for (int k = 0; k < 4 && *p; k++) p++;
                    if (*p++ == ' ' && fvp_parse_hex(&p, &off) && off == 0ULL) found = lo;
                }
            }
            ln = 0u;
        }
        if (found != 0ULL) break;
    }
    (void)fvp_sc6(FVP_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return found;
}

__attribute__((noinline))
static u32 fvp_label_init_once(volatile struct fvp_data *d) {
    static const char s_obj[] = "/libObj.so";
    static const char s_pm[]  = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) {
        lb = fvp_find_lib_base(s_obj);
        if (lb >= 0x10000ULL) d->libobj_base = lb;
    }
    if (lb < 0x10000ULL) return 2u;
    if (!fvp_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !fvp_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[FVP_NLABELS];
    for (u32 i = 0u; i < FVP_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + (u64)FVP_LABELS[i].va_a);
        if (ca != FVP_LABELS[i].exp_a && (ca >> 24u) != 1u) return 4u;
        if (FVP_LABELS[i].va_b != 0u) {
            u32 cb = *(const volatile u32 *)(H.base + (u64)FVP_LABELS[i].va_b);
            if (cb != FVP_LABELS[i].exp_b && (cb >> 24u) != 1u) return 4u;
        }
        d->rec_labels[2u * i]      = 0ULL;
        d->rec_labels[2u * i + 1u] = 0ULL;
        int tid = mkt((void *)table, FVP_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = fvp_sc6(FVP_NR_OPENAT, FVP_AT_FDCWD, (i64)(u64)s_pm, 2L, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < FVP_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (fvp_sc6(FVP_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + (u64)FVP_LABELS[i].va_a), 0, 0) != 4) {
            rc = 5u; break;
        }
        if (FVP_LABELS[i].va_b != 0u) {
            if (fvp_sc6(FVP_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + (u64)FVP_LABELS[i].va_b), 0, 0) != 4) {
                rc = 5u; break;
            }
        }
    }
    (void)fvp_sc6(FVP_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void fvp_ensure_labels(volatile struct fvp_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 rc = fvp_label_init_once(d);
    __atomic_store_n(&d->label, rc, __ATOMIC_RELEASE);
}

/* Query active camera Wi-Fi IPv4 via SIOCGIFADDR (wlan0 -> p2p0 -> eth0). */
static u32 fvp_query_wifi_ip(void) {
    static const char ifs_z[] = "wlan0\0p2p0\0eth0\0";
    i64 fd = fvp_sc6(FVP_NR_SOCKET, FVP_AF_INET, FVP_SOCK_DGRAM | FVP_SOCK_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return 0u;
    u8 ifr[40];
    u32 found = 0u;
    for (u32 k = 0u; k < 3u && found == 0u; k++) {
        fvp_zero(ifr, (u32)sizeof(ifr));
        const char *nm = fvp_zstr_nth(ifs_z, k);
        for (u32 i = 0u; nm[i] != '\0' && i < 15u; i++) ifr[i] = (u8)nm[i];
        if (fvp_sc6(FVP_NR_IOCTL, fd, FVP_SIOCGIFADDR, (i64)(u64)ifr, 0, 0, 0) == 0) {
            u32 ip = ((u32)ifr[20]) | ((u32)ifr[21] << 8u) | ((u32)ifr[22] << 16u) | ((u32)ifr[23] << 24u);
            if (ip != 0u) found = ip;
        }
    }
    (void)fvp_sc6(FVP_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return found;
}

/* Strict 0-NAND Ver. 2.01 libInfraFsys.so Initialization & Removable-SD Probe */
__attribute__((noinline))
static void fvp_fsys_init(volatile struct fvp_data *d) {
    if (d->fsys_inited) return;
    dlsym_t sym = fvp_get_dlsym();
    if (sym) {
        static const char syms_z[] =
            "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0"
            "Fsys_Open\0"           "Fsys_Close\0"
            "Fsys_Read\0"           "Fsys_Write\0"
            "Fsys_Mkdir\0"          "Fsys_Flush\0";
        static const u32 plt_offs[8] = {
            0u, 0x0165d660u, 0x0165e3f0u, 0x0165fa20u,
            0x0165dcc0u, 0x0165db20u, 0x0165e080u, 0u
        };
        for (u32 i = 0u; i < 8u; i++) {
            d->fsys_fn[i] = sym((void *)0, fvp_zstr_nth(syms_z, i));
        }
        for (u32 i = 1u; i < 7u; i++) {
            if (!d->fsys_fn[i] && plt_offs[i] != 0u &&
                *(const volatile u32 *)(H.base + (u64)plt_offs[i] + 12ULL) == 0xD61F0220u) {
                d->fsys_fn[i] = (void *)(H.base + (u64)plt_offs[i]);
            }
        }
    }
    u32 any_f = 0u;
    for (u32 i = 0u; i < 8u; i++) if (d->fsys_fn[i]) any_f = 1u;
    u32 all_f = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                 d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[6]) ? 1u : 0u;
    d->fsys_avail = all_f ? 1u : (any_f ? 2u : 0u);
    d->fsys_inited = 1u;
}

/* Returns validated removable-SD drive letter ('A'..'Z'), or 0 (fail-closed, 0 NAND!). */
__attribute__((noinline))
static char fvp_probe_sd_drive(volatile struct fvp_data *d) {
    fvp_fsys_init(d);
    if (d->fsys_avail != 1u) return 0;
    int have_mask = (d->fsys_fn[0] != (void *)0) ? 1 : 0;
    u32 mask = have_mask ? ((u32 (*)(void))d->fsys_fn[0])() : 0u;
    int (*gdl)(const char *) = (int (*)(const char *))d->fsys_fn[1];
    char drv = fvp_fsys_probe_removable(gdl, mask, have_mask);
    /* Fallback: Ver. 2.01 appFw.so mount slot table 0x07E5D0F8 (3 slots x 0x70 B), strictly non-NAND! */
    if (drv == 0 && H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        int slot_chk_mask = (have_mask && mask != 0u) ? 1 : 0;
        char cand = 0;
        for (u32 s = 0u; s < 3u; s++) {
            const volatile u8 *sl = (const volatile u8 *)(H.base + 0x07E5D0F8ULL + (u64)s * 0x70ULL);
            char sdev[22];
            for (u32 j = 0u; j < 21u; j++) {
                sdev[j] = (char)sl[0x04u + j];
                if (sdev[j] == '\0') break;
            }
            sdev[21] = '\0';
            /* Reject internal NAND flash devices; allow Ver. 2.01 removable /nondev/rm1..3 & /dev/mmc* */
            int is_forb = (sdev[0] == '/' && sdev[1] == 'd' && sdev[2] == 'e' && sdev[3] == 'v' &&
                           sdev[4] == '/' && sdev[5] == 'n' && sdev[6] == 'f');
            if (is_forb) continue;
            char sdrv = fvp_fsys_validate_one((int)sl[0x19u], mask, slot_chk_mask);
            if (sdrv == 0) continue;
            u32 mtype = *(const volatile u32 *)(sl + 0x1cu);
            u32 st28  = *(const volatile u32 *)(sl + 0x28u);
            if (mtype == 3u || mtype == 9u || fvp_fsys_is_removable_dev(sdev)) {
                drv = sdrv;
                break;
            }
            if (cand == 0 && (mtype != 0u || st28 != 0u || sdev[0] != '\0')) {
                cand = sdrv;
            }
        }
        if (drv == 0) drv = cand;
    }
    d->fsys_drv = (u32)(u8)drv;
    return drv;
}

__attribute__((noinline))
static u32 fvp_hw_read_cfg_file(volatile struct fvp_data *d, char *out_buf, u32 cap) {
    if (!out_buf || cap == 0u) return 0u;
    fvp_fsys_init(d);
    if (d->fsys_avail == 2u) return 0u; /* Partial libInfraFsys -> fail closed (0 NAND!) */
    if (d->fsys_avail == 1u) {
        char drv = fvp_probe_sd_drive(d);
        if (drv == 0) return 0u;
        char path[48];
        u32 p = 0u;
        path[p++] = drv;
        p = fvp_append_str(path, p, (u32)sizeof(path), ":/PRIVATE/CINEMALAB/FREED.CFG");
        (void)p;
        void *fh = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[2])(path, &fh, FVP_FSYS_O_RDONLY) != 0 || !fh) {
            return 0u;
        }
        int r = ((int (*)(void *, void *, int))d->fsys_fn[4])(fh, out_buf, (int)(cap - 1u));
        (void)((int (*)(void *))d->fsys_fn[3])(fh);
        if (r <= 0) return 0u;
        out_buf[r] = '\0';
        return (u32)r;
    }
    /* POSIX fallback strictly ONLY when libInfraFsys.so is absent (host/QEMU test) */
    static const char k_posix_cfg[] = "/mnt/sd/PRIVATE/CINEMALAB/FREED.CFG";
    i64 fd = fvp_sc6(FVP_NR_OPENAT, FVP_AT_FDCWD, (i64)(u64)k_posix_cfg, 0, 0, 0, 0);
    if (fd < 0) return 0u;
    i64 r = fvp_sc6(FVP_NR_READ, fd, (i64)(u64)out_buf, (i64)(cap - 1u), 0, 0, 0);
    (void)fvp_sc6(FVP_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (r <= 0) return 0u;
    out_buf[r] = '\0';
    return (u32)r;
}

struct fvp_write_ctx {
    volatile struct fvp_data *d;
    void *fh;
    int   fd;
    int   is_fsys;
    int   ok;
};

static void fvp_wctx_write(struct fvp_write_ctx *w, const char *buf, u32 len) {
    if (!w || !w->ok || !buf || len == 0u) return;
    u32 done = 0u;
    while (done < len) {
        u32 rem = len - done;
        if (w->is_fsys) {
            int ch = (rem > FVP_FSYS_CHUNK_MAX) ? (int)FVP_FSYS_CHUNK_MAX : (int)rem;
            int wr = ((int (*)(void *, const void *, int))w->d->fsys_fn[5])(w->fh, buf + done, ch);
            if (wr <= 0) { w->ok = 0; return; }
            done += (u32)wr;
        } else {
            i64 wr = fvp_sc6(FVP_NR_WRITE, w->fd, (i64)(u64)(buf + done), (i64)rem, 0, 0, 0);
            if (wr <= 0) { w->ok = 0; return; }
            done += (u32)wr;
        }
    }
}

__attribute__((noinline))
static int fvp_hw_write_camdkit_json(volatile struct fvp_data *d, struct fvp_scratch *sc,
                                     const char *clip_stem, const struct fvp_pose *meta, u32 nsamples) {
    if (!d || !sc || nsamples == 0u) return 0;
    fvp_fsys_init(d);
    if (d->fsys_avail == 2u) { d->err = FVP_ERR_NO_SD; d->io_errors++; return 0; }

    struct fvp_write_ctx w;
    w.d = d; w.fh = (void *)0; w.fd = -1; w.is_fsys = 0; w.ok = 1;

    if (d->fsys_avail == 1u) {
        char drv = fvp_probe_sd_drive(d);
        if (drv == 0) { d->err = FVP_ERR_NO_SD; d->io_errors++; return 0; }
        u32 p = 0u;
        sc->sd_dir_priv[p++] = drv;
        (void)fvp_append_str(sc->sd_dir_priv, p, (u32)sizeof(sc->sd_dir_priv), ":/PRIVATE");
        p = 0u;
        sc->sd_dir_lab[p++] = drv;
        (void)fvp_append_str(sc->sd_dir_lab, p, (u32)sizeof(sc->sd_dir_lab), ":/PRIVATE/CINEMALAB");
        p = 0u;
        sc->sd_path[p++] = drv;
        p = fvp_append_str(sc->sd_path, p, (u32)sizeof(sc->sd_path), ":/PRIVATE/CINEMALAB/FREED_");
        p = fvp_append_str(sc->sd_path, p, (u32)sizeof(sc->sd_path), clip_stem);
        (void)fvp_append_str(sc->sd_path, p, (u32)sizeof(sc->sd_path), ".JSON");

        int (*mkd)(const char *) = (int (*)(const char *))d->fsys_fn[6];
        (void)mkd(sc->sd_dir_priv);
        (void)mkd(sc->sd_dir_lab);
        if (((int (*)(const char *, void **, u32))d->fsys_fn[2])(sc->sd_path, &w.fh, FVP_FSYS_O_WR_NEW) != 0 || !w.fh) {
            d->err = FVP_ERR_SD_IO;
            d->io_errors++;
            return 0;
        }
        w.is_fsys = 1;
    } else {
        static const char d_p[] = "/mnt/sd/PRIVATE";
        static const char d_l[] = "/mnt/sd/PRIVATE/CINEMALAB";
        (void)fvp_sc6(FVP_NR_MKDIRAT, FVP_AT_FDCWD, (i64)(u64)d_p, 0755, 0, 0, 0);
        (void)fvp_sc6(FVP_NR_MKDIRAT, FVP_AT_FDCWD, (i64)(u64)d_l, 0755, 0, 0, 0);
        u32 p = fvp_append_str(sc->sd_path, 0u, (u32)sizeof(sc->sd_path), "/mnt/sd/PRIVATE/CINEMALAB/FREED_");
        p = fvp_append_str(sc->sd_path, p, (u32)sizeof(sc->sd_path), clip_stem);
        (void)fvp_append_str(sc->sd_path, p, (u32)sizeof(sc->sd_path), ".JSON");
        i64 fd = fvp_sc6(FVP_NR_OPENAT, FVP_AT_FDCWD, (i64)(u64)sc->sd_path, 0x241L /* WRONLY|CREAT|TRUNC */, 0644L, 0, 0);
        if (fd < 0) { d->err = FVP_ERR_SD_IO; d->io_errors++; return 0; }
        w.fd = (int)fd;
    }

    struct fvp_config cfg_l;
    struct fvp_tare_state tare_l;
    fvp_copy(&cfg_l, (const void *)&d->cfg, (u32)sizeof(cfg_l));
    fvp_copy(&tare_l, (const void *)&d->tare, (u32)sizeof(tare_l));

    u32 cpos = fvp_camdkit_fmt_header(sc->json_chunk, (u32)sizeof(sc->json_chunk),
                                      &cfg_l, &tare_l, meta, clip_stem, nsamples);
    for (u32 i = 0u; i < nsamples && w.ok; i++) {
        u32 slen = fvp_camdkit_fmt_sample(sc->line_tmp, (u32)sizeof(sc->line_tmp),
                                          &sc->samples[i], &cfg_l, (i + 1u == nsamples) ? 1 : 0);
        if (cpos + slen >= (u32)sizeof(sc->json_chunk)) {
            fvp_wctx_write(&w, sc->json_chunk, cpos);
            cpos = 0u;
        }
        fvp_copy(sc->json_chunk + cpos, sc->line_tmp, slen);
        cpos += slen;
    }
    u32 flen = fvp_camdkit_fmt_footer(sc->line_tmp, (u32)sizeof(sc->line_tmp));
    if (cpos + flen >= (u32)sizeof(sc->json_chunk)) {
        fvp_wctx_write(&w, sc->json_chunk, cpos);
        cpos = 0u;
    }
    fvp_copy(sc->json_chunk + cpos, sc->line_tmp, flen);
    cpos += flen;
    fvp_wctx_write(&w, sc->json_chunk, cpos);

    if (w.is_fsys) {
        if (d->fsys_fn[7]) (void)((int (*)(void *))d->fsys_fn[7])(w.fh);
        (void)((int (*)(void *))d->fsys_fn[3])(w.fh);
    } else if (w.fd >= 0) {
        (void)fvp_sc6(FVP_NR_CLOSE, w.fd, 0, 0, 0, 0, 0);
    }

    if (!w.ok) { d->err = FVP_ERR_SD_IO; d->io_errors++; return 0; }
    d->sidecars_written++;
    return 1;
}

/* Lock-free peer probe of vintage_lens_c2_v1 ('VLNS') at Wave 40 donor leaf 0x05A87150 (+0xA8) */
static int fvp_probe_vintage_lens(u32 *out_focal_x10, u16 *out_fno_x10, char out_name[FVP_LENS_NAME_CAP]) {
    if (H.base < 0x10000ULL) return 0;
    u64 fn_va = *(const volatile u64 *)(H.base + FVP_VLENS_LEAF_VA + 0xA8ULL);
    if (fn_va < 0x10000ULL) return 0;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != FVP_VLENS_MAGIC || h32[1] != 1u || h64[1] != H.base) return 0;
    if (blk + (u64)h32[6] != fn_va) return 0;
    if (h32[14] != FVP_VLENS_MAGIC || h32[15] != FVP_VLENS_HUD_OFF) return 0;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    const volatile u32 *vh = (const volatile u32 *)(dp + (u64)FVP_VLENS_HUD_OFF);
    if (__atomic_load_n(&vh[0], __ATOMIC_ACQUIRE) != FVP_VLENS_MAGIC || vh[1] != 1u || vh[2] == 0u) return 0;
    u32 fm = vh[4]; /* focal_mm */
    u32 ax = vh[5]; /* aperture_x10 */
    if (fm < 4u || fm > 2000u) return 0;
    if (out_focal_x10) *out_focal_x10 = fm * 10u;
    if (out_fno_x10 && ax >= 5u && ax <= 640u) *out_fno_x10 = (u16)ax;
    if (out_name) {
        const volatile char *nm = (const volatile char *)(dp + (u64)FVP_VLENS_HUD_OFF + 0x30ULL);
        for (u32 i = 0u; i + 1u < FVP_LENS_NAME_CAP; i++) {
            char c = nm[i];
            out_name[i] = c;
            if (c == '\0') break;
        }
        out_name[FVP_LENS_NAME_CAP - 1u] = '\0';
    }
    return 1;
}

/* 100% Read-Only Ver. 2.01 appFw.so PRM + Vintage Lens Bank Telemetry Sampler (0 DMA, 0 NVRAM!) */
__attribute__((noinline))
static void fvp_hw_sample_sensors(volatile struct fvp_data *d,
                                  i32 *out_raw_pitch_mdeg, i32 *out_raw_roll_mdeg,
                                  i32 *out_yaw_rate_mdeg_s, struct fvp_pose *pose,
                                  char clip_out[FVP_CLIP_STEM_CAP]) {
    fvp_zero(pose, (u32)sizeof(*pose));
    *out_raw_pitch_mdeg  = 0;
    *out_raw_roll_mdeg   = 0;
    *out_yaw_rate_mdeg_s = 0;

    if (H.base < 0x10000ULL) {
        fvp_sanitize_clip_stem((const char *)0, d->take_seq + 1u, clip_out);
        return;
    }

    /* 1. Ver. 2.01 IMU Pitch/Roll (PRM 0x02D1 / 0x0F92 / 0x0F93) */
    if (fvp_check_words(H.base + APPFW_GETTER_IMU_INV, G_IMU_INV, 5u) &&
        fvp_check_words(H.base + APPFW_GETTER_ROLL,    G_ROLL,    5u) &&
        fvp_check_words(H.base + APPFW_GETTER_PITCH,   G_PITCH,   5u)) {
        u32 inv = *(const volatile u32 *)(H.base + APPFW_IMU_INV_OFF);
        u32 rol = *(const volatile u32 *)(H.base + APPFW_ROLL_OFF);
        i32 pit = *(const volatile i32 *)(H.base + APPFW_PITCH_OFF);
        if (fvp_normalize_imu_201(inv, rol, pit, out_raw_pitch_mdeg, out_raw_roll_mdeg)) {
            pose->imu_valid = 1u;
        }
    }

    /* 2. E-mount Lens Focal, Focus Distance, Focus Encoder & Aperture (with Vintage Lens fallback!) */
    u32 raw_f = 0u, cnum = 0u, cden = 0u;
    u16 raw_a = 0u;
    if (fvp_check_words(H.base + APPFW_GETTER_FOCAL_MM, G_FOCAL_MM, 5u)) {
        raw_f = *(const volatile u32 *)(H.base + APPFW_FOCAL_MM_OFF);
    }
    if (fvp_check_words(H.base + APPFW_GETTER_APERTURE, G_APERTURE, 5u)) {
        raw_a = *(const volatile u16 *)(H.base + APPFW_APERTURE_OFF);
        if (raw_a == 0u && fvp_check_words(H.base + APPFW_GETTER_CINE_IRIS, G_CINE_IRIS, 5u)) {
            cnum = *(const volatile u32 *)(H.base + APPFW_CINE_IRIS_OFF);
            cden = *(const volatile u32 *)(H.base + APPFW_CINE_IRIS_DEN_OFF);
        }
    }
    fvp_normalize_optics(raw_f, raw_a, cnum, cden, &pose->focal_x10, &pose->fno_x10);
    if (pose->focal_x10 > 0u) {
        pose->lens_src = FVP_LENS_SRC_EMOUNT;
        (void)fvp_append_str(pose->lens_name, 0u, FVP_LENS_NAME_CAP, "E-mount");
    } else {
        /* Automatic Vintage Lens Bank fallback for non-CPU / manual cinema lenses! */
        if (fvp_probe_vintage_lens(&pose->focal_x10, &pose->fno_x10, pose->lens_name)) {
            pose->lens_src = FVP_LENS_SRC_VINTAGE;
            d->vlens_hits++;
        }
    }

    if (fvp_check_words(H.base + APPFW_GETTER_FOCUS_DIST_MM, G_FOCUS_DIST_MM, 5u)) {
        u32 fd = *(const volatile u32 *)(H.base + APPFW_FOCUS_DIST_MM_OFF);
        pose->focus_mm = (fd == FVP_DIST_INF_MM) ? FVP_DIST_INF_MM : (((i32)fd > 0) ? fd : 0u);
    }
    if (fvp_check_words(H.base + APPFW_GETTER_FOCUS_POS_CUR, G_FOCUS_POS_CUR, 5u)) {
        pose->focus_enc = *(const volatile u32 *)(H.base + APPFW_FOCUS_POS_CUR_OFF);
    }
    if (fvp_check_words(H.base + APPFW_GETTER_FOCUS_POS_MAX, G_FOCUS_POS_MAX, 5u)) {
        pose->focus_enc_max = *(const volatile u32 *)(H.base + APPFW_FOCUS_POS_MAX_OFF);
    }

    /* 3. Exposure, Sensor Mode, REC State, FPS, SMPTE TC & Clip Stem */
    if (fvp_check_words(H.base + APPFW_GETTER_SHUT, G_SHUT, 5u)) {
        u32 sn = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF);
        u32 sd = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF + 4ULL);
        if (sn > 0u && sn <= 600u && sd > 0u && sd <= 32000u) {
            pose->shutter_num = (u16)sn;
            pose->shutter_den = (u16)sd;
        }
    }
    if (fvp_check_words(H.base + APPFW_GETTER_APSC, G_APSC, 5u)) {
        pose->apsc_mode = (*(const volatile u32 *)(H.base + APPFW_APSC_OFF) != 0u) ? 1u : 0u;
    }
    {
        u32 rec = 0u;
        if (fvp_check_words(H.base + APPFW_GETTER_REC_STAT, G_REC_STAT, 5u)) {
            u32 rp = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
            if (rp >= 1u && rp <= 3u) rec = 1u;
        }
        if (!rec && fvp_check_words(H.base + APPFW_GETTER_REC_MASTER, G_REC_MASTER, 5u)) {
            u32 rm = *(const volatile u32 *)(H.base + APPFW_REC_MASTER_OFF);
            if (rm >= 1u && rm <= 3u) rec = 1u;
        }
        pose->rec_active = (u8)rec;
    }
    if (fvp_check_words(H.base + APPFW_MOV_FMT_FN, G_MOV_FMT, 5u) &&
        fvp_check_words(H.base + APPFW_FPS_FMT5_FN, G_FPS_FMT5, 5u)) {
        u32 mf = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_OFF);
        if (mf == 12u) mf = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_BAK_OFF);
        if (mf >= 5u && mf < 12u) {
            const volatile u32 *slot = (const volatile u32 *)(H.base + APPFW_FPS_FMT5_OFF + (u64)(mf - 5u) * 40ULL);
            u32 fc = slot[0];
            if (fc == 8u) fc = slot[2];
            pose->fps_code = (fc < 8u) ? (u8)fc : 0u;
        }
    }
    if (fvp_check_words(H.base + APPFW_GETTER_SMPTE_TC, G_SMPTE_TC, 5u)) {
        const volatile u32 *tc = (const volatile u32 *)(H.base + APPFW_SMPTE_TC_OFF);
        fvp_decode_smpte_tc(tc[0], tc[1], tc[2], tc[3],
                            &pose->tc_hh, &pose->tc_mm, &pose->tc_ss, &pose->tc_ff, &pose->tc_drop);
    }
    if (fvp_check_words(H.base + APPFW_GETTER_CLIP_NAME, G_CLIP_NAME, 5u)) {
        char raw_c[64];
        const volatile char *src = (const volatile char *)(H.base + APPFW_CLIP_NAME_OFF);
        for (u32 i = 0u; i < 63u; i++) {
            raw_c[i] = src[i];
            if (raw_c[i] == '\0') break;
        }
        raw_c[63] = '\0';
        fvp_sanitize_clip_stem(raw_c, d->take_seq + 1u, clip_out);
    } else {
        fvp_sanitize_clip_stem((const char *)0, d->take_seq + 1u, clip_out);
    }
}

/* Non-blocking UDP socket helpers (strictly LAN-only via fvp_ip_is_lan_only!) */
static int fvp_udp_open(int allow_bcast) {
    i64 fd = fvp_sc6(FVP_NR_SOCKET, FVP_AF_INET, FVP_SOCK_DGRAM | FVP_SOCK_NONBLOCK | FVP_SOCK_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return -1;
    if (allow_bcast) {
        int one = 1;
        (void)fvp_sc6(FVP_NR_SETSOCKOPT, fd, FVP_SOL_SOCKET, FVP_SO_BROADCAST, (i64)(u64)&one, 4L, 0);
    }
    return (int)fd;
}

static int fvp_udp_send(int fd, u32 ip_be32, u16 port, const u8 *pkt, u32 len) {
    if (fd < 0 || !pkt || len == 0u) return 0;
    if (!fvp_ip_is_lan_only(ip_be32)) return 0; /* Defense-in-depth fail-closed LAN guard! */
    struct fvp_sockaddr_in sa;
    fvp_zero(&sa, (u32)sizeof(sa));
    sa.sin_family = FVP_AF_INET;
    sa.sin_port   = fvp_htons(port);
    sa.sin_addr   = ip_be32;
    i64 r = fvp_sc6(FVP_NR_SENDTO, fd, (i64)(u64)pkt, (i64)len, FVP_MSG_NOSIGNAL, (i64)(u64)&sa, (i64)sizeof(sa));
    return (r == (i64)len) ? 1 : 0;
}

static int fvp_udp_close(int fd) {
    if (fd >= 0) (void)fvp_sc6(FVP_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return -1;
}

static int fvp_spawn_worker(volatile struct fvp_data *d) {
    dlsym_t sym = fvp_get_dlsym();
    if (!sym) { d->err = FVP_ERR_NO_DLSYM; return 0; }
    static const char syms_z[] =
        "pthread_attr_init\0" "pthread_attr_setdetachstate\0"
        "pthread_attr_setstacksize\0" "pthread_attr_destroy\0" "pthread_create\0";
    pt_attr_init_t    p_ai = (pt_attr_init_t)sym((void *)0, fvp_zstr_nth(syms_z, 0u));
    pt_attr_setint_t  p_ad = (pt_attr_setint_t)sym((void *)0, fvp_zstr_nth(syms_z, 1u));
    pt_attr_setint_t  p_as = (pt_attr_setint_t)sym((void *)0, fvp_zstr_nth(syms_z, 2u));
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)sym((void *)0, fvp_zstr_nth(syms_z, 3u));
    pt_create_t       p_pc = (pt_create_t)sym((void *)0, fvp_zstr_nth(syms_z, 4u));
    if (!p_pc) { d->err = FVP_ERR_PTHREAD; return 0; }

    u64 tid = 0ULL;
    u64 attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        fvp_zero(attr_buf, (u32)sizeof(attr_buf));
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1); /* PTHREAD_CREATE_DETACHED */
            if (p_as) (void)p_as(attr_buf, 131072);
            rc = p_pc(&tid, attr_buf, fvp_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (void *)0, fvp_worker_main, (void *)0);
    }
    if (rc != 0) { d->err = FVP_ERR_PTHREAD; return 0; }
    d->worker_spawns++;
    return 1;
}

#else
/* ---- Host / Ubuntu GCC / QEMU AArch64 unit-test hooks injected by test_freed_vp_v1.c ---- */
static struct fvp_data *g_host_fvp_d;
static inline volatile struct fvp_data *D(void) { return g_host_fvp_d; }
static u64   fvp_mono_us(void);
static void  fvp_sleep_us(u32 us);
static void *fvp_mmap_anon(volatile struct fvp_data *d, u64 len);
static void  fvp_munmap_anon(volatile struct fvp_data *d, void *p, u64 len);
static void  fvp_post_toast(volatile struct fvp_data *d, u32 prio, u32 accent, const char *msg);
static void  fvp_ensure_labels(volatile struct fvp_data *d);
static u32   fvp_query_wifi_ip(void);
static u32   fvp_hw_read_cfg_file(volatile struct fvp_data *d, char *out_buf, u32 cap);
static int   fvp_hw_write_camdkit_json(volatile struct fvp_data *d, struct fvp_scratch *sc,
                                       const char *clip_stem, const struct fvp_pose *meta, u32 nsamples);
static void  fvp_hw_sample_sensors(volatile struct fvp_data *d,
                                   i32 *out_raw_pitch_mdeg, i32 *out_raw_roll_mdeg,
                                   i32 *out_yaw_rate_mdeg_s, struct fvp_pose *pose,
                                   char clip_out[FVP_CLIP_STEM_CAP]);
static int   fvp_udp_open(int allow_bcast);
static int   fvp_udp_send(int fd, u32 ip_be32, u16 port, const u8 *pkt, u32 len);
static int   fvp_udp_close(int fd);
static int   fvp_spawn_worker(volatile struct fvp_data *d);
static void  fvp_request_appfw_redraw(void);
static inline volatile struct natv_bus *fvp_natv_bus(void) {
    return natv_discover_bus(0ULL);
}
#endif

/* =========================================================================
 * Shared Runtime Logic (Compiled Identically for Ver. 2.01 PIC & HOST_TEST!)
 * ========================================================================= */
static void fvp_sync_hud(volatile struct fvp_data *d) {
    if (!d) return;
    volatile struct fvp_hud_telemetry *h = &d->hud;
    h->version     = FVP_VERSION;
    h->mode        = d->active_mode;
    h->tx_hz       = d->cfg.tx_hz;
    h->dst_ip_be32 = d->dst_ip_be32;
    h->dst_port    = d->dst_port;
    h->pkts_sent   = d->pkts_sent;
    h->log_samples = d->log_samples;
    h->pitch_mdeg  = d->last_pose.pitch_mdeg;
    h->yaw_mdeg    = d->last_pose.yaw_mdeg;
    h->roll_mdeg   = d->last_pose.roll_mdeg;
    h->focal_x10   = d->last_pose.focal_x10;
    h->focus_mm    = d->last_pose.focus_mm;
    h->fno_x10     = (u32)d->last_pose.fno_x10;
    h->tared       = d->tare.active;
    h->sidecars_ok = d->sidecars_written;
    __atomic_store_n(&h->magic, FVP_MAGIC, __ATOMIC_RELEASE);
}

__attribute__((noinline))
static void fvp_natv_clear_all(volatile struct fvp_data *d) {
    volatile struct natv_bus *bus = fvp_natv_bus();
    if (bus) {
        (void)natv_clear_card(bus, NATV_SRC_FREED_VP);
        (void)natv_clear_pill(bus, NATV_SRC_FREED_VP);
    }
    if (d) d->natv_minimized = 0u;
}

__attribute__((noinline))
static void fvp_natv_publish_pill(volatile struct fvp_data *d, u32 mode, u32 rec_active) {
    volatile struct natv_bus *bus = fvp_natv_bus();
    if (!bus || !d) return;
    struct fvp_config cfg_l;
    fvp_copy(&cfg_l, (const void *)&d->cfg, (u32)sizeof(cfg_l));
    char ptxt[NATV_PILL_TEXT_CAP];
    fvp_build_pill_text(ptxt, mode, &cfg_l, rec_active);
    u32 acc = (mode == FVP_MODE_TELEMETRY_RO) ? NATV_ACCENT_CYAN
            : (rec_active ? NATV_ACCENT_GOLD : NATV_ACCENT_TEAL);
    (void)natv_publish_pill(bus, NATV_SRC_FREED_VP, acc, NATV_PF_SHOW_REC, d->pkts_sent, d->log_samples, ptxt);
    fvp_request_appfw_redraw();
}

__attribute__((noinline))
static void fvp_natv_publish_card(volatile struct fvp_data *d, u32 mode, const struct fvp_pose *pose) {
    volatile struct natv_bus *bus = fvp_natv_bus();
    if (!bus || !d || !pose) return;
    struct fvp_config cfg_l;
    fvp_copy(&cfg_l, (const void *)&d->cfg, (u32)sizeof(cfg_l));
    struct natv_card c;
    fvp_build_natv_card(&c, mode, pose, &cfg_l, d->dst_ip_be32, d->pkts_sent, d->log_samples, d->tare.active);
    if (natv_publish_card(bus, &c) != 0u) {
        d->natv_publishes++;
        fvp_request_appfw_redraw();
    }
}

/* =========================================================================
 * Level 37 Menu Callbacks (Ordered .text.1avail .. .text.7putback)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 fvp_avail(void) {
    volatile struct fvp_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) fvp_ensure_labels(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE fvp_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..5). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 fvp_get(void) {
    volatile struct fvp_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= FVP_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < FVP_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 fvp_set(u32 raw_val) {
    volatile struct fvp_data *d = D();
    if (!d) return 1u;
    if (raw_val < FVP_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 fvp_commit(u32 alias) {
    volatile struct fvp_data *d = D();
    if (!d) return 0u;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) fvp_ensure_labels(d);

    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = FVP_NROWS;
    for (u32 i = 0u; i < FVP_NROWS; i++) {
        if (FVP_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= FVP_NROWS && st >= 1u && st <= FVP_NROWS) idx = st - 1u;
    if (idx >= FVP_NROWS) return 0u;

    d->commits++;
    d->last = FVP_ALIASES[idx];
    __atomic_store_n(&d->ui_mode, idx, __ATOMIC_RELEASE);

    if (idx == FVP_MODE_TARE_ORIGIN) {
        __atomic_add_fetch(&d->tare_req_seq, 1u, __ATOMIC_RELEASE);
        u32 ws = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
        if (ws == FVP_WORKER_RUNNING || ws == FVP_WORKER_STARTING) {
            /* Keep active streaming/logging mode running uninterrupted while re-taring! */
            return 1u;
        }
        __atomic_store_n(&d->req_mode, FVP_MODE_TARE_ORIGIN, __ATOMIC_RELEASE);
        __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
    } else {
        __atomic_store_n(&d->req_mode, idx, __ATOMIC_RELEASE);
        __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
        if (idx == FVP_MODE_OFF) {
            fvp_natv_clear_all(d);
            fvp_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "FREED VP: OFF");
            return 1u;
        }
    }

    u32 exp = FVP_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, FVP_WORKER_STARTING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u || !fvp_spawn_worker(d)) {
            __atomic_store_n(&d->worker_state, FVP_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 fvp_cond(void) {
    volatile struct fvp_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) fvp_ensure_labels(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void *fvp_worker_main(void *arg) {
    (void)arg;
    volatile struct fvp_data *d = D();
    __atomic_store_n(&d->worker_state, FVP_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct fvp_scratch *sc = (struct fvp_scratch *)0;
    int udp_fd      = -1;
    u32 cur_mode    = FVP_MODE_OFF;
    u32 rec_was_on  = 0u;
    u32 rec_count   = 0u;
    u64 rec_t0_us   = 0ULL;
    u64 last_tick_us = fvp_mono_us();
    u64 next_ui_us  = 0ULL;
    u64 next_tx_us  = last_tick_us;

    struct fvp_config cfg_l;
    fvp_config_init_defaults(&cfg_l);
    struct fvp_imu_filter filt_l;
    fvp_zero(&filt_l, (u32)sizeof(filt_l));

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        /* Handle mode transition requests */
        u32 seq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        if (seq != d->req_seen) {
            d->req_seen = seq;
            u32 want = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);

            /* Flush any active in-progress REC log cleanly before mode transition or Off */
            if (sc && rec_was_on && rec_count > 0u &&
                (cur_mode == FVP_MODE_FREED_AND_LOG || cur_mode == FVP_MODE_CAMDKIT_ONLY)) {
                (void)fvp_hw_write_camdkit_json(d, sc, sc->rec_clip, &sc->rec_meta, rec_count);
                rec_count = 0u;
                rec_was_on = 0u;
                d->log_samples = 0u;
            }
            if (udp_fd >= 0) {
                udp_fd = fvp_udp_close(udp_fd);
                d->udp_active = 0u;
            }
            d->err = FVP_ERR_OK;
            d->ip_rejected = 0u;
            cur_mode = want;
            d->active_mode = want;

            if (want == FVP_MODE_OFF) {
                break;
            }

            if (!sc) {
                sc = (struct fvp_scratch *)fvp_mmap_anon(d, FVP_SCRATCH_BYTES);
                if (!sc) {
                    d->err = FVP_ERR_MMAP;
                    fvp_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "FREED VP: OOM");
                    cur_mode = FVP_MODE_OFF;
                    d->active_mode = FVP_MODE_OFF;
                    __atomic_store_n(&d->ui_mode, FVP_MODE_OFF, __ATOMIC_RELEASE);
                    break;
                }
                fvp_zero(sc, (u32)sizeof(*sc));
            }

            /* One-shot Tare Origin when started from idle */
            if (want == FVP_MODE_TARE_ORIGIN) {
                i32 rp = 0, rr = 0, yr = 0;
                struct fvp_pose tp;
                char clip_tmp[FVP_CLIP_STEM_CAP];
                fvp_hw_sample_sensors(d, &rp, &rr, &yr, &tp, clip_tmp);
                struct fvp_tare_state tare_l;
                fvp_tare_set(&tare_l, rp, cfg_l.yaw_offset_mdeg, rr);
                fvp_copy((void *)&d->tare, &tare_l, (u32)sizeof(tare_l));
                d->tare_count++;
                d->tare_seen_seq = __atomic_load_n(&d->tare_req_seq, __ATOMIC_ACQUIRE);
                fvp_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "FREED * ORIGIN TARED");
                fvp_sync_hud(d);
                cur_mode = FVP_MODE_OFF;
                d->active_mode = FVP_MODE_OFF;
                break;
            }

            /* Load optional /PRIVATE/CINEMALAB/FREED.CFG for LAN/Log modes (skip in Row 5 RO mode?
             * Row 5 is strictly 0 SD writes, 0 UDP sockets; default cfg is completely read-only!) */
            fvp_config_init_defaults(&cfg_l);
            if (want == FVP_MODE_FREED_LAN || want == FVP_MODE_FREED_AND_LOG || want == FVP_MODE_CAMDKIT_ONLY) {
                u32 clen = fvp_hw_read_cfg_file(d, sc->cfg_buf, FVP_CFG_MAX_BYTES);
                if (clen > 0u) {
                    int cfg_ok = fvp_parse_cfg(sc->cfg_buf, clen, &cfg_l);
                    d->cfg_loaded = cfg_l.cfg_loaded;
                    if (!cfg_ok && (want == FVP_MODE_FREED_LAN || want == FVP_MODE_FREED_AND_LOG)) {
                        /* FAIL CLOSED on public/invalid IP in FREED.CFG! */
                        d->err = FVP_ERR_PUBLIC_IP;
                        d->ip_rejected = 1u;
                        d->dst_ip_be32 = 0u;
                        fvp_copy((void *)&d->cfg, &cfg_l, (u32)sizeof(cfg_l));
                        fvp_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "FREED: PUBLIC IP BLOCKED");
                        fvp_sync_hud(d);
                        cur_mode = FVP_MODE_OFF;
                        d->active_mode = FVP_MODE_OFF;
                        __atomic_store_n(&d->ui_mode, FVP_MODE_OFF, __ATOMIC_RELEASE);
                        break;
                    }
                }
            }

            /* Open non-blocking UDP socket ONLY for modes 1 & 2 (never for Row 3 or Row 5!) */
            if (want == FVP_MODE_FREED_LAN || want == FVP_MODE_FREED_AND_LOG) {
                u32 dst_ip = cfg_l.has_explicit_ip ? cfg_l.dst_ip_be32 : fvp_default_lan_target(fvp_query_wifi_ip());
                if (!fvp_ip_is_lan_only(dst_ip)) {
                    d->err = FVP_ERR_PUBLIC_IP;
                    d->ip_rejected = 1u;
                    fvp_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "FREED: PUBLIC IP BLOCKED");
                    cur_mode = FVP_MODE_OFF;
                    d->active_mode = FVP_MODE_OFF;
                    __atomic_store_n(&d->ui_mode, FVP_MODE_OFF, __ATOMIC_RELEASE);
                    break;
                }
                int bcast = (cfg_l.allow_bcast || fvp_ip_is_subnet_bcast(dst_ip)) ? 1 : 0;
                udp_fd = fvp_udp_open(bcast);
                if (udp_fd < 0) {
                    d->err = FVP_ERR_UDP_SOCK;
                    fvp_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "FREED: UDP SOCKET ERR");
                    cur_mode = FVP_MODE_OFF;
                    d->active_mode = FVP_MODE_OFF;
                    __atomic_store_n(&d->ui_mode, FVP_MODE_OFF, __ATOMIC_RELEASE);
                    break;
                }
                d->dst_ip_be32 = dst_ip;
                d->dst_port    = cfg_l.dst_port;
                d->udp_active  = 1u;
            } else {
                d->dst_ip_be32 = 0u;
                d->dst_port    = 0u;
                d->udp_active  = 0u;
            }

            fvp_copy((void *)&d->cfg, &cfg_l, (u32)sizeof(cfg_l));
            fvp_zero(&filt_l, (u32)sizeof(filt_l));
            rec_was_on = 0u;
            rec_count  = 0u;
            d->log_samples = 0u;
            d->natv_minimized = 0u;
            {
                volatile struct natv_bus *nb = fvp_natv_bus();
                d->natv_action_seq = nb ? __atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE) : 0u;
            }
            next_ui_us   = 0ULL;
            last_tick_us = fvp_mono_us();
            next_tx_us   = last_tick_us;

            if (want == FVP_MODE_FREED_LAN)          fvp_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "FREED D1 60HZ * LIVE");
            else if (want == FVP_MODE_FREED_AND_LOG) fvp_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "FREED + CAMDKIT * ARMED");
            else if (want == FVP_MODE_CAMDKIT_ONLY)  fvp_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, "CAMDKIT LOG * ARMED");
            else if (want == FVP_MODE_TELEMETRY_RO)  fvp_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, "VP TELEMETRY * READ-ONLY");
        }

        if (cur_mode == FVP_MODE_OFF) break;

        /* Sample live Ver. 2.01 sensors (0 DMA, 0 NVRAM, lock-free RAM reads!) */
        u64 now_us = fvp_mono_us();
        u32 dt_ms = (now_us > last_tick_us) ? (u32)((now_us - last_tick_us) / 1000ULL) : 16u;
        if (dt_ms == 0u) dt_ms = 1u;
        if (dt_ms > 250u) dt_ms = 250u;
        last_tick_us = now_us;

        i32 raw_p = 0, raw_r = 0, yaw_rate = 0;
        struct fvp_pose pose;
        char clip_stem[FVP_CLIP_STEM_CAP];
        fvp_hw_sample_sensors(d, &raw_p, &raw_r, &yaw_rate, &pose, clip_stem);

        i32 fp = 0, fy = 0, fr = 0;
        fvp_imu_filter_step(&filt_l, raw_p, raw_r, yaw_rate, dt_ms, cfg_l.smooth_q8, cfg_l.yaw_offset_mdeg,
                            &fp, &fy, &fr);

        /* Poll NATV hardware key mailbox ([CTR] Tare, [MENU] Minimize to REC-persistent pill) + Row 4 Tare */
        int do_tare = 0;
        u32 tseq = __atomic_load_n(&d->tare_req_seq, __ATOMIC_ACQUIRE);
        if (tseq != d->tare_seen_seq) {
            d->tare_seen_seq = tseq;
            do_tare = 1;
        }
        {
            volatile struct natv_bus *nb = fvp_natv_bus();
            if (nb) {
                natv_u32 aseq = d->natv_action_seq;
                natv_u32 akey = natv_poll_action(nb, NATV_SRC_FREED_VP, &aseq);
                d->natv_action_seq = aseq;
                if (akey == NATV_KEY_CENTER) {
                    do_tare = 1;
                } else if (akey == NATV_KEY_MENU) {
                    (void)natv_clear_card(nb, NATV_SRC_FREED_VP);
                    fvp_natv_publish_pill(d, cur_mode, pose.rec_active);
                    __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
                }
            }
        }
        if (do_tare) {
            struct fvp_tare_state tare_l;
            fvp_tare_set(&tare_l, fp, fy, fr);
            fvp_copy((void *)&d->tare, &tare_l, (u32)sizeof(tare_l));
            d->tare_count++;
            fvp_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "FREED * ORIGIN TARED");
            next_ui_us = 0ULL; /* Immediate card/pill refresh */
        }

        /* Apply Tare & World Rig Origin */
        struct fvp_tare_state tare_cur;
        fvp_copy(&tare_cur, (const void *)&d->tare, (u32)sizeof(tare_cur));
        fvp_tare_apply(&tare_cur, fp, fy, fr, &pose.pitch_mdeg, &pose.yaw_mdeg, &pose.roll_mdeg);
        pose.x_mm = cfg_l.origin_x_mm;
        pose.y_mm = cfg_l.origin_y_mm;
        pose.z_mm = cfg_l.origin_z_mm;
        fvp_copy((void *)&d->last_pose, &pose, (u32)sizeof(pose));
        fvp_copy((void *)&d->clip_stem, clip_stem, FVP_CLIP_STEM_CAP);

        /* Transmit exact 29-byte FreeD D1 UDP packet (ONLY in Modes 1 & 2, strictly RFC1918 LAN!) */
        if (udp_fd >= 0 && (cur_mode == FVP_MODE_FREED_LAN || cur_mode == FVP_MODE_FREED_AND_LOG)) {
            u8 pkt[FVP_FREED_PKT_LEN];
            fvp_freed_encode_pose(pkt, cfg_l.cam_id, cfg_l.focus_unit, &pose);
            if (fvp_udp_send(udp_fd, d->dst_ip_be32, (u16)d->dst_port, pkt, FVP_FREED_PKT_LEN)) {
                d->pkts_sent++;
            } else {
                d->udp_errors++;
            }
        }

        /* Offline / Simultaneous SMPTE RIS camdkit REC-Stop Sidecar Capture (Modes 2 & 3 ONLY!) */
        if (sc && (cur_mode == FVP_MODE_FREED_AND_LOG || cur_mode == FVP_MODE_CAMDKIT_ONLY)) {
            if (pose.rec_active && !rec_was_on) {
                /* REC 0 -> 1 edge: start new take sample ring */
                rec_was_on = 1u;
                rec_count  = 0u;
                rec_t0_us  = now_us;
                d->take_seq++;
                fvp_copy(&sc->rec_meta, &pose, (u32)sizeof(pose));
                fvp_copy(sc->rec_clip, clip_stem, FVP_CLIP_STEM_CAP);
                /* Minimize modal card to REC-persistent pill automatically during REC */
                if (!__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE)) {
                    volatile struct natv_bus *nb = fvp_natv_bus();
                    if (nb) (void)natv_clear_card(nb, NATV_SRC_FREED_VP);
                    fvp_natv_publish_pill(d, cur_mode, 1u);
                    __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
                } else {
                    fvp_natv_publish_pill(d, cur_mode, 1u);
                }
            }
            if (pose.rec_active && rec_was_on && rec_count < FVP_LOG_RING_CAP) {
                struct fvp_log_sample *ls = &sc->samples[rec_count];
                ls->frame_idx   = rec_count;
                ls->t_ms        = (now_us >= rec_t0_us) ? (u32)((now_us - rec_t0_us) / 1000ULL) : 0u;
                ls->pitch_mdeg  = pose.pitch_mdeg;
                ls->yaw_mdeg    = pose.yaw_mdeg;
                ls->roll_mdeg   = pose.roll_mdeg;
                ls->focal_x10   = (u16)((pose.focal_x10 > 65535u) ? 65535u : pose.focal_x10);
                ls->fno_x10     = pose.fno_x10;
                ls->focus_mm    = pose.focus_mm;
                ls->shutter_num = pose.shutter_num;
                ls->shutter_den = pose.shutter_den;
                ls->tc_hh       = pose.tc_hh;
                ls->tc_mm       = pose.tc_mm;
                ls->tc_ss       = pose.tc_ss;
                ls->tc_ff       = pose.tc_ff;
                rec_count++;
                d->log_samples = rec_count;
            } else if (!pose.rec_active && rec_was_on) {
                /* REC 1 -> 0 edge: write SMPTE RIS camdkit JSON sidecar via strict 0-NAND libInfraFsys.so */
                rec_was_on = 0u;
                if (rec_count > 0u) {
                    int wok = fvp_hw_write_camdkit_json(d, sc, sc->rec_clip, &sc->rec_meta, rec_count);
                    rec_count = 0u;
                    fvp_post_toast(d, wok ? UX_PRIO_ACTION : UX_PRIO_WARN,
                                   wok ? UX_ACCENT_TEAL : UX_ACCENT_WARN,
                                   wok ? "CAMDKIT * JSON SAVED" : "CAMDKIT * NO SD / IO ERR");
                }
                fvp_natv_publish_pill(d, cur_mode, 0u);
            }
        }

        /* Refresh NATV telemetry card / pill at ~10 Hz (never flood NATV spinlock at 60 Hz!) */
        if (now_us >= next_ui_us) {
            if (!d->natv_minimized) {
                fvp_natv_publish_card(d, cur_mode, &pose);
            } else {
                fvp_natv_publish_pill(d, cur_mode, pose.rec_active);
            }
            next_ui_us = now_us + 100000ULL; /* 100 ms UI refresh */
        }
        fvp_sync_hud(d);

        /* Drift-free monotonic pacing: 60 Hz (16,666 us) for FreeD, 25 Hz (40 ms) for offline/RO */
        u32 period_us = (cur_mode == FVP_MODE_FREED_LAN || cur_mode == FVP_MODE_FREED_AND_LOG)
                            ? (1000000u / (u32)(cfg_l.tx_hz ? cfg_l.tx_hz : FVP_FREED_DEFAULT_HZ))
                            : 40000u;
        next_tx_us += (u64)period_us;
        u64 after_us = fvp_mono_us();
        if (next_tx_us > after_us && (next_tx_us - after_us) <= 250000ULL) {
            fvp_sleep_us((u32)(next_tx_us - after_us));
        } else {
            next_tx_us = after_us;
            fvp_sleep_us(2000u);
        }
    }

    /* Guaranteed Clean Teardown on Off or L38 Put-Back (flush only an in-progress take!) */
    if (sc && rec_was_on && rec_count > 0u &&
        (cur_mode == FVP_MODE_FREED_AND_LOG || cur_mode == FVP_MODE_CAMDKIT_ONLY)) {
        (void)fvp_hw_write_camdkit_json(d, sc, sc->rec_clip, &sc->rec_meta, rec_count);
        rec_count = 0u;
        rec_was_on = 0u;
    }
    if (udp_fd >= 0) udp_fd = fvp_udp_close(udp_fd);
    if (sc) {
        fvp_munmap_anon(d, sc, FVP_SCRATCH_BYTES);
        sc = (struct fvp_scratch *)0;
    }
    d->udp_active  = 0u;
    d->active_mode = FVP_MODE_OFF;
    fvp_natv_clear_all(d);
    fvp_sync_hud(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, FVP_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

/* Level 38 Put-Back Hook (invoked automatically by reclaim_pb_loader.c via H+0x34!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void fvp_putback(void) {
    volatile struct fvp_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, FVP_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  FVP_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
    for (u32 wait = 0u; wait < 120u; wait++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == FVP_WORKER_STOPPED) break;
        fvp_sleep_us(10000u);
    }
    fvp_natv_clear_all(d);
    fvp_sync_hud(d);
}
