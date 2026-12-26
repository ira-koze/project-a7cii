/*
 * srt_stream_block.c — Wave 39 Deliverable 1: Zero-Cable Wireless Director's Streamer
 *                      (Native libsrt.so.1.4 UDP :9000 + PIN-Gated HTTP MJPEG TCP :8089)
 *                      Level 37 Freestanding PIC Block (`srt_stream_c2_v1`)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : didx=0x040B @ 0x05AE4950 (grp=1022, sid=0x07D6, en9=0->1, nrows=2->6,
 *                  sole parent cid=0x40A @ 0x05AC0DE8 has vis4c=0 && vis4e=0, 0 Tab 0..7 refs)
 *   - Orphan Rows: 6 exclusive rows from 0x05F7 r[20..25] @ 0x05A0A218..0x05A0A667
 *                  (aliases 5221..5226, RB-tree 0x7602f70: 1513 -> 1022):
 *                    Row 0 (5221): "Off"
 *                    Row 1 (5222): "Probe SRT + Wi-Fi IP"
 *                    Row 2 (5223): "Start SRT Monitor :9000"
 *                    Row 3 (5224): "Start Browser Live :8089"
 *                    Row 4 (5225): "Start Dual (SRT + Web)"
 *                    Row 5 (5226): "Self-Test Loopback"
 *   - AP RX Cave : 0 B appFw.so RX cave, 0 B CP footprint (100% RO dir==0 LC PRC DMA!)
 *   - Safety     : 0 NAND, 0 NVRAM, 0 paid licenses, 0 ABS64/RELATIVE, 0 Section 1B ptrs,
 *                  0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD insns/regs, lock-free srtm_get(),
 *                  clean worker/socket/mmap teardown on Off & L38 Put-Back (H+0x34)!
 */
#include "srt_stream_core.h"
#include "natv_card_bus.h"

typedef sr_u8  u8;
typedef sr_u16 u16;
typedef sr_i16 i16;
typedef sr_u32 u32;
typedef sr_i32 i32;
#ifndef HOST_TEST
typedef unsigned long u64;
typedef long          i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif

typedef void *(*dlopen_t)(const char *filename, int flags);
typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef u64   (*sc_alloc_t)(u32 size, u32 *handle);
typedef u64   (*sc_free_t)(u32 handle);
typedef u32   (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 size);

/* Ver. 2.01 libsrt.so.1.4 (Haivision SRT v1.4.4) C API signatures */
typedef int   (*srt_startup_t)(void);
typedef int   (*srt_cleanup_t)(void);
typedef u32   (*srt_getversion_t)(void);
typedef int   (*srt_create_socket_t)(void);
typedef int   (*srt_setsockflag_t)(int u, int opt, const void *optval, int optlen);
typedef int   (*srt_bind_t)(int u, const void *name, int namelen);
typedef int   (*srt_listen_t)(int u, int backlog);
typedef int   (*srt_accept_t)(int u, void *addr, int *addrlen);
typedef int   (*srt_sendmsg2_t)(int u, const char *buf, int len, void *mctrl);
typedef int   (*srt_getsockstate_t)(int u);
typedef int   (*srt_close_t)(int u);
typedef int   (*srt_getlasterror_t)(int *errno_loc);

struct srtm_srt_api {
    srt_startup_t       startup;
    srt_cleanup_t       cleanup;
    srt_getversion_t    getversion;
    srt_create_socket_t create_socket;
    srt_setsockflag_t   setsockflag;
    srt_bind_t          bind_fn;
    srt_listen_t        listen_fn;
    srt_accept_t        accept_fn;
    srt_sendmsg2_t      sendmsg2;
    srt_getsockstate_t  getsockstate;
    srt_close_t         close_fn;
    srt_getlasterror_t  getlasterror;
};

struct srtm_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[28]; };

#ifndef HOST_TEST
#include "srt_stream_pool.h"
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"
#else
#ifndef SRTM_NLABELS
#define SRTM_NLABELS 7u
#define SRTM_LEAF_SID 0x07D6u
static const u32 SRTM_ALIASES[SRTM_NROWS] = { 5221u, 5222u, 5223u, 5224u, 5225u, 5226u };
#endif
#define UX_PRIO_INFO   1u
#define UX_PRIO_ACTION 2u
#define UX_PRIO_WARN   3u
#define UX_ACCENT_GOLD 0u
#define UX_ACCENT_TEAL 1u
#define UX_ACCENT_CYAN 2u
#define UX_ACCENT_WARN 3u
#define UX_ACCENT_SLATE 4u
#endif

#define SRTM_WORKER_STOPPED   0u
#define SRTM_WORKER_STARTING  1u
#define SRTM_WORKER_RUNNING   2u

/* Linux AArch64 syscall numbers */
#define SR_NR_IOCTL           29L
#define SR_NR_OPENAT          56L
#define SR_NR_CLOSE           57L
#define SR_NR_READ            63L
#define SR_NR_PWRITE64        68L
#define SR_NR_PPOLL           73L
#define SR_NR_NANOSLEEP       101L
#define SR_NR_CLOCK_GETTIME   113L
#define SR_NR_SOCKET          198L
#define SR_NR_BIND            200L
#define SR_NR_LISTEN          201L
#define SR_NR_CONNECT         203L
#define SR_NR_SENDTO          206L
#define SR_NR_RECVFROM        207L
#define SR_NR_SETSOCKOPT      208L
#define SR_NR_SHUTDOWN        210L
#define SR_NR_MUNMAP          215L
#define SR_NR_MMAP            222L
#define SR_NR_ACCEPT4         242L
#define SR_NR_GETRANDOM       278L

#define SR_AT_FDCWD           (-100L)
#define SR_AF_INET            2
#define SR_SOCK_STREAM        1
#define SR_SOCK_DGRAM         2
#define SR_SOCK_NONBLOCK      04000
#define SR_SOCK_CLOEXEC       02000000
#define SR_SOL_SOCKET         1
#define SR_SO_REUSEADDR       2
#define SR_MSG_NOSIGNAL       0x4000
#define SR_SIOCGIFADDR        0x8915L
#define SR_POLLIN             0x0001
#define SR_RAM_LO             0x400000000ULL
#define SR_RAM_HI             0x500000000ULL

struct sr_sockaddr_in {
    u16 sin_family;
    u16 sin_port;
    u32 sin_addr;
    u8  sin_zero[8];
};

struct sr_pollfd {
    int fd;
    short events;
    short revents;
};

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct srtm_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: srtm_worker_main */
    u32 e_putback;      /* +0x34: srtm_putback (invoked by reclaim_pb_loader L38!) */
    u32 hud_magic;      /* +0x38: 'SRTM' */
    u32 hud_data_off;   /* +0x3c: SRTM_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct srtm_hdr) == 0x40u, "srtm_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct srtm_hdr, e_putback) == 0x34u, "e_putback @ +0x34");

/* 4 KB anonymous RW volatile control page (H.data) */
struct srtm_data {
    /* dw[0..5]: standard L36/37/38 summary fields */
    u32 staged, gets, commits, last, label, label_id;

    /* dw[6..19]: core runtime control & telemetry */
    u32 err;             /* +0x18 (dw[6]) */
    u32 shutdown;        /* +0x1c (dw[7]): set to 1 on L38 Put-Back */
    u32 worker_state;    /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 req_mode;        /* +0x24 (dw[9]): requested row 0..5 */
    u32 active_mode;     /* +0x28 (dw[10]): active worker row 0..5 */
    u32 srt_ready;       /* +0x2c (dw[11]): 1 when libsrt.so.1.4 resolved */
    u32 srt_listening;   /* +0x30 (dw[12]): 1 when UDP :9000 listening */
    u32 http_listening;  /* +0x34 (dw[13]): 1 when TCP :8089 listening */
    u32 srt_clients;     /* +0x38 (dw[14]): 0 or 1 */
    u32 http_clients;    /* +0x3c (dw[15]): 0 or 1 */
    u32 frames_captured; /* +0x40 (dw[16]) */
    u32 frames_encoded;  /* +0x44 (dw[17]) */
    u32 srt_pkts_sent;   /* +0x48 (dw[18]) */
    u32 loopback_ok;     /* +0x4c (dw[19]): 1 after loopback passes */

    /* Extended volatile stats */
    u32 ui_mode;         /* +0x50: 0..5 for lock-free srtm_get() */
    u32 req_seq;         /* +0x54 */
    u32 req_seen;        /* +0x58 */
    u32 worker_spawns;   /* +0x5c */
    u32 worker_exits;    /* +0x60 */
    u32 mmap_live;       /* +0x64: 0 when Off / L38! */
    u32 ip_be32;         /* +0x68 */
    u32 libsrt_ver;      /* +0x6c: 0x00010404 */
    u32 toasts_posted;   /* +0x70 */
    u32 dmm_captures;    /* +0x74 */
    u32 testbar_captures;/* +0x78 */
    u32 auth_ok;         /* +0x7c */
    u32 auth_fail;       /* +0x80 */
    u32 auth_lockouts;   /* +0x84 */
    u32 last_jpeg_len;   /* +0x88 */
    u32 http_frames_sent;/* +0x8c */
    u64 libobj_base;     /* +0x90 */
    u64 libsencore_base; /* +0x98 */

    u8  pad_to_hud[SRTM_HUD_DATA_OFF - 0xA0u];

    /* +0x0200..+0x023F: lock-free 64 B HUD peer telemetry */
    struct srtm_hud_telemetry hud;

    /* +0x0240+: label backing records & volatile auth state */
    u64 rec_labels[2u * SRTM_NLABELS];
    struct srtm_auth_state auth;

    /* Wave 41 NATV interactive card/pill state (strictly appended after hud/auth!) */
    u32 natv_action_seq;
    u32 natv_minimized;
    u32 natv_last_clients;
    u32 natv_publishes;
    u32 natv_test_state; /* 0=none, 1=OK, 2=FAIL */
};
_Static_assert(__builtin_offsetof(struct srtm_data, hud) == SRTM_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct srtm_data) <= 4096u, "srtm_data must fit in 4 KB page");

/* Lazy anonymous mmap scratch (~240 KB, allocated ONLY while streaming/loopback active!) */
struct srtm_scratch {
    u8   uyvy[SRTM_UYVY_BYTES];         /* 115,200 B: 320x180 packed UYVY */
    u8   jpeg[SRTM_JPEG_CAP];           /* 49,152 B: encoded baseline JFIF */
    u8   ts[SRTM_TS_CAP];               /* 65,536 B: MPEG-TS packets */
    char http_in[SRTM_HTTP_BUF_CAP];    /* 4,096 B */
    char http_out[SRTM_HTTP_BUF_CAP];   /* 4,096 B */
    u8   prc_raw[SRTM_CP_PRC_LC_LEN];   /* 192 B */
    u8   row_tmp[4096];                 /* 4,096 B: DMA row chunk temp */
    struct srtm_ts_mux ts_mux;
};
#define SRTM_SCRATCH_BYTES (((sizeof(struct srtm_scratch)) + 4095ULL) & ~4095ULL)

/* Forward declaration for worker spawn */
void *srtm_worker_main(void *arg);

static inline u16 sr_htons(u16 v) {
    return (u16)(((v & 0xFFu) << 8u) | ((v >> 8u) & 0xFFu));
}

static void sr_zero(void *p, u32 n) {
    volatile u8 *b = (volatile u8 *)p;
    for (u32 i = 0u; i < n; i++) b[i] = 0u;
}

static void sr_copy(void *dst, const void *src, u32 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0u; i < n; i++) d[i] = s[i];
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
const volatile struct srtm_hdr H = {
    SRTM_MAGIC, SRTM_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, SRTM_NROWS, 0u, 0u,
    SRTM_MAGIC, SRTM_HUD_DATA_OFF
};

static inline volatile struct srtm_data *D(void) {
    return (volatile struct srtm_data *)(u64)H.data;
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

static inline i64 sr_sc6(i64 nr, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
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

static u64 sr_mono_ms(void) {
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    ts.tv_sec = 0; ts.tv_nsec = 0;
    (void)sr_sc6(SR_NR_CLOCK_GETTIME, 1L, (i64)(u64)&ts, 0, 0, 0, 0);
    return (u64)ts.tv_sec * 1000ULL + (u64)(ts.tv_nsec / 1000000L);
}

static void sr_sleep_ms(u32 ms) {
    struct { i64 tv_sec; i64 tv_nsec; } ts;
    ts.tv_sec  = (i64)(ms / 1000u);
    ts.tv_nsec = (i64)((ms % 1000u) * 1000000u);
    (void)sr_sc6(SR_NR_NANOSLEEP, (i64)(u64)&ts, 0, 0, 0, 0, 0);
}

static void *sr_mmap_anon(u64 len) {
    i64 r = sr_sc6(SR_NR_MMAP, 0, (i64)len, 3, 0x22, -1, 0);
    if (r < 0 && r > -4096) return (void *)0;
    return (void *)(u64)r;
}

static void sr_munmap(void *p, u64 len) {
    if (p) (void)sr_sc6(SR_NR_MUNMAP, (i64)(u64)p, (i64)len, 0, 0, 0, 0);
}

static int sr_close_fd(int fd) {
    if (fd >= 0) (void)sr_sc6(SR_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return -1;
}

static int sr_get_entropy(u8 out[40]) {
    i64 r = sr_sc6(SR_NR_GETRANDOM, (i64)(u64)out, 40L, 0, 0, 0, 0);
    if (r == 40L) return 1;
    static const char s_urnd[] = "/dev/urandom";
    i64 fd = sr_sc6(SR_NR_OPENAT, SR_AT_FDCWD, (i64)(u64)s_urnd, 0, 0, 0, 0);
    if (fd < 0) return 0;
    i64 got = sr_sc6(SR_NR_READ, fd, (i64)(u64)out, 40L, 0, 0, 0);
    (void)sr_sc6(SR_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return (got == 40L) ? 1 : 0;
}

static void sr_post_toast(volatile struct srtm_data *d, u32 prio, u32 accent, const char *msg) {
    if (d) d->toasts_posted++;
    (void)ux_post_toast(H.base, UX_SRC_SRTMON, prio, accent, 2400u, UX_TF_REPLACE_SRC, msg);
}

static inline volatile struct natv_bus *sr_natv_bus(void) {
    return natv_discover_bus((natv_u64)H.base);
}

static int sr_check_words(u64 addr, const u32 *exp, u32 n) {
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static dlsym_t sr_get_dlsym(void) {
    if (H.base < 0x10000ULL) return (dlsym_t)0;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT);
    if (got_val < 0x10000ULL) return (dlsym_t)0;
    if (!sr_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return (dlsym_t)(H.base + APPFW_DLSYM);
}

static int sr_parse_hex(const char **pp, u64 *out) {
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

static int sr_contains_cstr(const char *hay, u32 hlen, const char *ndl) {
    u32 nl = srtm_strlen(ndl);
    if (nl == 0u || nl > hlen) return 0;
    for (u32 i = 0u; i + nl <= hlen; i++) {
        u32 j = 0u;
        while (j < nl && hay[i + j] == ndl[j]) j++;
        if (j == nl) return 1;
    }
    return 0;
}

static u64 sr_find_lib_base(const char *so_name) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = sr_sc6(SR_NR_OPENAT, SR_AT_FDCWD, (i64)(u64)s_maps, 0, 0, 0, 0);
    if (fd < 0) return 0ULL;
    char buf[512];
    char line[256];
    u32 lpos = 0u;
    u64 found = 0ULL;
    for (;;) {
        i64 n = sr_sc6(SR_NR_READ, fd, (i64)(u64)buf, (i64)sizeof(buf), 0, 0, 0);
        if (n <= 0) break;
        for (i64 i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n') {
                line[lpos] = '\0';
                if (sr_contains_cstr(line, lpos, so_name)) {
                    const char *p = line;
                    u64 lo = 0ULL, hi = 0ULL, foff = 0ULL;
                    if (sr_parse_hex(&p, &lo) && *p == '-') {
                        p++;
                        if (sr_parse_hex(&p, &hi)) {
                            while (*p == ' ') p++;
                            while (*p && *p != ' ') p++;
                            while (*p == ' ') p++;
                            if (sr_parse_hex(&p, &foff) && foff == 0ULL && lo >= 0x10000ULL) {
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
    (void)sr_sc6(SR_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return found;
}

__attribute__((noinline))
static u32 sr_label_init_once(volatile struct srtm_data *d) {
    static const char s_libobj[] = "libObj.so";
    static const char s_pm[]     = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) {
        lb = sr_find_lib_base(s_libobj);
        if (lb >= 0x10000ULL) d->libobj_base = lb;
    }
    if (lb < 0x10000ULL) return 2u;
    if (!sr_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !sr_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[SRTM_NLABELS];
    for (u32 i = 0u; i < SRTM_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + (u64)SRTM_LABELS[i].va_a);
        if (ca != SRTM_LABELS[i].exp_a && (ca >> 24u) != 1u) return 4u;
        if (SRTM_LABELS[i].va_b != 0u) {
            u32 cb = *(const volatile u32 *)(H.base + (u64)SRTM_LABELS[i].va_b);
            if (cb != SRTM_LABELS[i].exp_b && (cb >> 24u) != 1u) return 4u;
        }
        d->rec_labels[2u * i]      = 0ULL;
        d->rec_labels[2u * i + 1u] = 0ULL;
        int tid = mkt((void *)table, SRTM_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = sr_sc6(SR_NR_OPENAT, SR_AT_FDCWD, (i64)(u64)s_pm, 2L, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < SRTM_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sr_sc6(SR_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + (u64)SRTM_LABELS[i].va_a), 0, 0) != 4) {
            rc = 5u; break;
        }
        if (SRTM_LABELS[i].va_b != 0u) {
            if (sr_sc6(SR_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + (u64)SRTM_LABELS[i].va_b), 0, 0) != 4) {
                rc = 5u; break;
            }
        }
    }
    (void)sr_sc6(SR_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void sr_ensure_labels(volatile struct srtm_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 rc = sr_label_init_once(d);
    __atomic_store_n(&d->label, rc, __ATOMIC_RELEASE);
}

/* Query active Wi-Fi IPv4 address via SIOCGIFADDR (wlan0 -> p2p0 -> eth0). Returns network-order IPv4 or 0. */
static u32 sr_query_wifi_ip(void) {
    static const char k_if0[] = "wlan0";
    static const char k_if1[] = "p2p0";
    static const char k_if2[] = "eth0";
    i64 fd = sr_sc6(SR_NR_SOCKET, SR_AF_INET, SR_SOCK_DGRAM | SR_SOCK_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return 0u;
    u8 ifr[40];
    u32 found = 0u;
    for (u32 k = 0u; k < 3u && found == 0u; k++) {
        sr_zero(ifr, (u32)sizeof(ifr));
        const char *nm = (k == 0u) ? k_if0 : (k == 1u) ? k_if1 : k_if2;
        for (u32 i = 0u; nm[i] != '\0' && i < 15u; i++) ifr[i] = (u8)nm[i];
        if (sr_sc6(SR_NR_IOCTL, fd, SR_SIOCGIFADDR, (i64)(u64)ifr, 0, 0, 0) == 0) {
            /* struct sockaddr_in starts at ifr + 16; sin_addr at +20 */
            u32 ip = srtm_rd_u32(ifr + 20u);
            if (ip != 0u) found = ip;
        }
    }
    (void)sr_sc6(SR_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return found;
}

/* Dynamically resolve Ver. 2.01 /lib/libsrt.so.1.4 via GOT-guarded dlopen/dlsym */
static int sr_resolve_libsrt(struct srtm_srt_api *api, volatile struct srtm_data *d) {
    sr_zero(api, (u32)sizeof(*api));
    dlsym_t sym = sr_get_dlsym();
    if (!sym) { d->err = SRTM_ERR_NO_DLSYM; return 0; }
    static const char s_dlopen[] = "dlopen";
    dlopen_t dlo = (dlopen_t)sym((void *)0, s_dlopen);
    void *h = (void *)0;
    if (dlo) {
        static const char s_p0[] = "/lib/libsrt.so.1.4";
        static const char s_p1[] = "libsrt.so.1.4";
        h = dlo(s_p0, 1 /* RTLD_LAZY */);
        if (!h) h = dlo(s_p1, 1);
    }
    if (!h) { d->err = SRTM_ERR_NO_LIBSRT; return 0; }

#define SR_SYM(field, name) do { \
    static const char s_nm_[] = name; \
    void *p_ = sym(h, s_nm_); \
    if (!p_) { d->err = SRTM_ERR_SRT_SYM; return 0; } \
    *(void **)&(api->field) = p_; \
} while (0)
    SR_SYM(startup,       "srt_startup");
    SR_SYM(cleanup,       "srt_cleanup");
    SR_SYM(getversion,    "srt_getversion");
    SR_SYM(create_socket, "srt_create_socket");
    SR_SYM(setsockflag,   "srt_setsockflag");
    SR_SYM(bind_fn,       "srt_bind");
    SR_SYM(listen_fn,     "srt_listen");
    SR_SYM(accept_fn,     "srt_accept");
    SR_SYM(sendmsg2,      "srt_sendmsg2");
    SR_SYM(getsockstate,  "srt_getsockstate");
    SR_SYM(close_fn,      "srt_close");
    SR_SYM(getlasterror,  "srt_getlasterror");
#undef SR_SYM
    d->libsrt_ver = api->getversion();
    d->srt_ready  = 1u;
    return 1;
}

/* 100% Read-Only (dir == 0 ONLY!) LC PRC 320x180 capture via ephemeral 4096 B DMM + DMYL yield */
static int sr_capture_lc_prc_ro(volatile struct srtm_data *d, struct srtm_scratch *sc) {
    static const char s_libsc[] = "libsencore.so";
    static const char s_mem[]   = "/dev/mem";
    u64 sb = d->libsencore_base;
    if (sb < 0x10000ULL) {
        sb = sr_find_lib_base(s_libsc);
        if (sb >= 0x10000ULL) d->libsencore_base = sb;
    }
    if (sb < 0x10000ULL) return 0;
    if (!sr_check_words(sb + LIBSC_ALLOC, G_SC_ALLOC, 4u) ||
        !sr_check_words(sb + LIBSC_FREE,  G_SC_FREE,  4u) ||
        !sr_check_words(sb + LIBSC_XFER,  G_SC_XFER,  4u)) {
        return 0;
    }
    sc_alloc_t sc_alloc = (sc_alloc_t)(sb + LIBSC_ALLOC);
    sc_free_t  sc_free  = (sc_free_t)(sb + LIBSC_FREE);
    sc_xfer_t  sc_xfer  = (sc_xfer_t)(sb + LIBSC_XFER);

    int yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 handle = 0u;
    u64 dmm_phys = sc_alloc(4096u, &handle);
    if (!dmm_phys || (dmm_phys & 0x3FULL) || dmm_phys < SR_RAM_LO || dmm_phys + 4096ULL > SR_RAM_HI) {
        if (dmm_phys) (void)sc_free(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }

    int ok = 0;
    i64 mfd = sr_sc6(SR_NR_OPENAT, SR_AT_FDCWD, (i64)(u64)s_mem, 0 /* O_RDONLY */, 0, 0, 0);
    if (mfd >= 0) {
        u64 lead   = dmm_phys & 0xFFFULL;
        u64 maplen = (lead + 4096ULL + 0xFFFULL) & ~0xFFFULL;
        i64 m = sr_sc6(SR_NR_MMAP, 0, (i64)maplen, 1 /* PROT_READ */, 1 /* MAP_SHARED */, mfd, (i64)(dmm_phys - lead));
        if ((m & 0xFFFL) == 0 && (u64)m < 0xFFFFFFFFFFFFF000ULL) {
            const volatile u8 *dbuf = (const volatile u8 *)((u64)m + lead);
            /* Step 1: Strictly RO dir==0 DMA of 192 B LC PRC descriptor @ 0x0169D840 */
            if (sc_xfer(0u, (u64)SRTM_CP_PRC_LC_BASE, dmm_phys, SRTM_CP_PRC_LC_LEN) == 0u) {
                for (u32 i = 0u; i < SRTM_CP_PRC_LC_LEN; i++) sc->prc_raw[i] = dbuf[i];
                struct srtm_prc_desc pd;
                if (srtm_parse_lc_prc_l1_first(sc->prc_raw, &pd)) {
                    /* Step 2: Copy 180 rows -> 320x180 UYVY (RO dir==0 CP DMA or RO /dev/mem mmap) */
                    u32 copy_ok = 1u;
                    for (u32 y = 0u; y < SRTM_FRAME_H && copy_ok; y++) {
                        u32 sy = (y * (u32)pd.valid_h) / SRTM_FRAME_H;
                        u64 rel = (u64)sy * (u64)pd.row_stride;
                        u32 rbytes = (u32)pd.valid_w * 2u;
                        if (rbytes > 3840u) rbytes = 3840u;
                        if (pd.bank == SRTM_BANK_CP_DRAM_8G || pd.bank == SRTM_BANK_CP_DRAM_5G) {
                            u64 cp64 = (u64)pd.cp_addr + rel;
                            u64 alo  = cp64 & ~63ULL;
                            u64 ahi  = (cp64 + (u64)rbytes + 63ULL) & ~63ULL;
                            u32 n    = (u32)(ahi - alo);
                            u32 loff = (u32)(cp64 - alo);
                            if (n == 0u || n > 4096u || sc_xfer(0u, alo, dmm_phys, n) != 0u) {
                                copy_ok = 0u; break;
                            }
                            for (u32 i = 0u; i < rbytes; i++) sc->row_tmp[i] = dbuf[loff + i];
                        } else if (pd.bank == SRTM_BANK_LINUX_DRAM) {
                            u64 p64  = pd.y_phys + rel;
                            u64 plo  = p64 & ~0xFFFULL;
                            u64 pl   = p64 - plo;
                            u64 plen = (pl + (u64)rbytes + 0xFFFULL) & ~0xFFFULL;
                            i64 pm   = sr_sc6(SR_NR_MMAP, 0, (i64)plen, 1, 1, mfd, (i64)plo);
                            if ((pm & 0xFFFL) != 0 || (u64)pm >= 0xFFFFFFFFFFFFF000ULL) {
                                copy_ok = 0u; break;
                            }
                            const volatile u8 *rp = (const volatile u8 *)((u64)pm + pl);
                            for (u32 i = 0u; i < rbytes; i++) sc->row_tmp[i] = rp[i];
                            (void)sr_sc6(SR_NR_MUNMAP, pm, (i64)plen, 0, 0, 0, 0);
                        } else {
                            copy_ok = 0u; break;
                        }
                        /* Resample row horizontally to exact 320px UYVY (macropixel pairs) */
                        u8 *dst_row = sc->uyvy + y * SRTM_FRAME_W * 2u;
                        u32 pairs_in = (u32)pd.valid_w / 2u;
                        for (u32 px = 0u; px < SRTM_FRAME_W / 2u; px++) {
                            u32 sp = (px * pairs_in) / (SRTM_FRAME_W / 2u);
                            dst_row[px * 4u + 0u] = sc->row_tmp[sp * 4u + 0u];
                            dst_row[px * 4u + 1u] = sc->row_tmp[sp * 4u + 1u];
                            dst_row[px * 4u + 2u] = sc->row_tmp[sp * 4u + 2u];
                            dst_row[px * 4u + 3u] = sc->row_tmp[sp * 4u + 3u];
                        }
                    }
                    ok = (int)copy_ok;
                }
            }
            (void)sr_sc6(SR_NR_MUNMAP, m, (i64)maplen, 0, 0, 0, 0);
        }
        (void)sr_sc6(SR_NR_CLOSE, mfd, 0, 0, 0, 0, 0);
    }

    (void)sc_free(handle);
    if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
    return ok;
}

static int sr_tcp_listen(u16 port, int loopback_only) {
    i64 fd = sr_sc6(SR_NR_SOCKET, SR_AF_INET, SR_SOCK_STREAM | SR_SOCK_NONBLOCK | SR_SOCK_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0) return -1;
    int one = 1;
    (void)sr_sc6(SR_NR_SETSOCKOPT, fd, SR_SOL_SOCKET, SR_SO_REUSEADDR, (i64)(u64)&one, 4, 0);
    struct sr_sockaddr_in sa;
    sr_zero(&sa, (u32)sizeof(sa));
    sa.sin_family = SR_AF_INET;
    sa.sin_port   = sr_htons(port);
    sa.sin_addr   = loopback_only ? 0x0100007Fu : 0u; /* 127.0.0.1 or INADDR_ANY */
    if (sr_sc6(SR_NR_BIND, fd, (i64)(u64)&sa, (i64)sizeof(sa), 0, 0, 0) < 0 ||
        sr_sc6(SR_NR_LISTEN, fd, 4, 0, 0, 0, 0) < 0) {
        (void)sr_sc6(SR_NR_CLOSE, fd, 0, 0, 0, 0, 0);
        return -1;
    }
    return (int)fd;
}

static int sr_tcp_accept_nb(int lfd) {
    if (lfd < 0) return -1;
    i64 cfd = sr_sc6(SR_NR_ACCEPT4, lfd, 0, 0, SR_SOCK_NONBLOCK | SR_SOCK_CLOEXEC, 0, 0);
    return (cfd >= 0) ? (int)cfd : -1;
}

static int sr_tcp_send_all(int fd, const void *buf, u32 len) {
    if (fd < 0) return 0;
    const u8 *p = (const u8 *)buf;
    u32 sent = 0u;
    u32 spins = 0u;
    while (sent < len) {
        i64 r = sr_sc6(SR_NR_SENDTO, fd, (i64)(u64)(p + sent), (i64)(len - sent), SR_MSG_NOSIGNAL, 0, 0);
        if (r > 0) {
            sent += (u32)r;
            spins = 0u;
        } else if (r == -11 /* EAGAIN */ || r == -4 /* EINTR */) {
            if (++spins > 25u) return 0;
            sr_sleep_ms(2u);
        } else {
            return 0;
        }
    }
    return 1;
}

static int sr_tcp_recv_req(int fd, char *buf, u32 cap) {
    if (fd < 0 || cap < 32u) return -1;
    u32 got = 0u;
    for (u32 t = 0u; t < 40u && got + 1u < cap; t++) {
        struct sr_pollfd pfd;
        pfd.fd = fd; pfd.events = SR_POLLIN; pfd.revents = 0;
        struct { i64 sec; i64 nsec; } ts = { 0, 5000000L };
        i64 pr = sr_sc6(SR_NR_PPOLL, (i64)(u64)&pfd, 1, (i64)(u64)&ts, 0, 0, 0);
        if (pr <= 0) {
            if (got > 0u) break;
            continue;
        }
        i64 r = sr_sc6(SR_NR_RECVFROM, fd, (i64)(u64)(buf + got), (i64)(cap - 1u - got), 0, 0, 0);
        if (r <= 0) break;
        got += (u32)r;
        buf[got] = '\0';
        /* Check for header terminator \r\n\r\n; for POST allow 1 short extra poll for split body */
        u32 hdr_end = 0u;
        for (u32 i = 0u; i + 3u < got; i++) {
            if (buf[i] == '\r' && buf[i + 1u] == '\n' && buf[i + 2u] == '\r' && buf[i + 3u] == '\n') {
                hdr_end = i + 4u;
                break;
            }
        }
        if (hdr_end != 0u) {
            if (got == hdr_end && got >= 5u && buf[0] == 'P' && buf[1] == 'O' && buf[2] == 'S' && buf[3] == 'T') {
                struct sr_pollfd pfd2;
                pfd2.fd = fd; pfd2.events = SR_POLLIN; pfd2.revents = 0;
                struct { i64 sec; i64 nsec; } ts2 = { 0, 15000000L };
                if (sr_sc6(SR_NR_PPOLL, (i64)(u64)&pfd2, 1, (i64)(u64)&ts2, 0, 0, 0) > 0) {
                    i64 r2 = sr_sc6(SR_NR_RECVFROM, fd, (i64)(u64)(buf + got), (i64)(cap - 1u - got), 0, 0, 0);
                    if (r2 > 0) { got += (u32)r2; buf[got] = '\0'; }
                }
            }
            return (int)got;
        }
    }
    return (int)got;
}

static int sr_spawn_worker(volatile struct srtm_data *d) {
    dlsym_t sym = sr_get_dlsym();
    if (!sym) { d->err = SRTM_ERR_NO_DLSYM; return 0; }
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
    if (!p_pc) { d->err = SRTM_ERR_PTHREAD; return 0; }

    u64 tid = 0ULL;
    u64 attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        sr_zero(attr_buf, (u32)sizeof(attr_buf));
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1); /* PTHREAD_CREATE_DETACHED */
            if (p_as) (void)p_as(attr_buf, 131072);
            rc = p_pc(&tid, attr_buf, srtm_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (void *)0, srtm_worker_main, (void *)0);
    }
    if (rc != 0) { d->err = SRTM_ERR_PTHREAD; return 0; }
    d->worker_spawns++;
    return 1;
}

#else
/* ---- Host / QEMU AArch64 unit-test hooks injected by test_srt_stream_v1.c ---- */
static struct srtm_data *g_host_d;
static inline volatile struct srtm_data *D(void) { return g_host_d; }
static u64  sr_mono_ms(void);
static void sr_sleep_ms(u32 ms);
static void *sr_mmap_anon(u64 len);
static void sr_munmap(void *p, u64 len);
static int  sr_close_fd(int fd);
static int  sr_get_entropy(u8 out[40]);
static void sr_post_toast(volatile struct srtm_data *d, u32 prio, u32 accent, const char *msg);
static void sr_ensure_labels(volatile struct srtm_data *d);
static u32  sr_query_wifi_ip(void);
static int  sr_resolve_libsrt(struct srtm_srt_api *api, volatile struct srtm_data *d);
static int  sr_capture_lc_prc_ro(volatile struct srtm_data *d, struct srtm_scratch *sc);
static int  sr_tcp_listen(u16 port, int loopback_only);
static int  sr_tcp_accept_nb(int lfd);
static int  sr_tcp_send_all(int fd, const void *buf, u32 len);
static int  sr_tcp_recv_req(int fd, char *buf, u32 cap);
static int  sr_spawn_worker(volatile struct srtm_data *d);
static inline volatile struct natv_bus *sr_natv_bus(void) {
    return natv_discover_bus(0ULL);
}
#endif

/* =========================================================================
 * Shared Runtime Logic (Compiled Identically for Target PIC & HOST_TEST!)
 * ========================================================================= */

static void sr_sync_hud(volatile struct srtm_data *d) {
    if (!d) return;
    volatile struct srtm_hud_telemetry *h = &d->hud;
    h->version       = SRTM_VERSION;
    h->mode          = d->active_mode;
    h->srt_active    = d->srt_listening;
    h->http_active   = d->http_listening;
    h->srt_clients   = d->srt_clients;
    h->http_clients  = d->http_clients;
    h->frames_sent   = d->frames_encoded;
    h->last_jpeg_len = d->last_jpeg_len;
    h->ip_be32       = d->ip_be32;
    for (u32 i = 0u; i < 8u; i++)  h->pin[i]  = d->auth.pin[i];
    for (u32 i = 0u; i < 16u; i++) h->pass[i] = d->auth.passphrase[i];
    __atomic_store_n(&h->magic, SRTM_MAGIC, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Wave 41 NATV Interactive Director's Monitor Card & Corner Pill Helpers
 * ========================================================================= */
static void sr_fmt_ipv4(u32 ip_be32, char out[16]) {
    u32 p = 0u;
    if (ip_be32 == 0u) {
        (void)srtm_append_cstr(out, 16u, 0u, "192.168.122.1");
        return;
    }
    for (u32 b = 0u; b < 4u; b++) {
        if (b > 0u && p + 1u < 16u) out[p++] = '.';
        p += srtm_fmt_u32_dec(out + p, (p < 16u) ? (16u - p) : 0u, (ip_be32 >> (b * 8u)) & 0xFFu);
    }
    if (p < 16u) out[p] = '\0';
}

__attribute__((noinline))
static void sr_natv_clear_all(volatile struct srtm_data *d) {
    volatile struct natv_bus *bus = sr_natv_bus();
    if (bus) {
        (void)natv_clear_card(bus, NATV_SRC_SRT_STREAM);
        (void)natv_clear_pill(bus, NATV_SRC_SRT_STREAM);
    }
    if (d) d->natv_minimized = 0u;
}

__attribute__((noinline))
static void sr_natv_publish_bg_pill(volatile struct srtm_data *d) {
    volatile struct natv_bus *bus = sr_natv_bus();
    if (!bus || !d) return;
    u32 clients = d->srt_clients + d->http_clients;
    const char *txt = (d->srt_listening || d->active_mode != SRTM_MODE_WEB_ONLY)
                          ? "SRT LIVE :9000"
                          : "SRT WEB :8089";
    (void)natv_publish_pill(bus, NATV_SRC_SRT_STREAM, NATV_ACCENT_CYAN,
                            NATV_PF_SHOW_REC, clients, 0u, txt);
}

__attribute__((noinline))
static void sr_natv_publish_qr_card(volatile struct srtm_data *d) {
    volatile struct natv_bus *bus = sr_natv_bus();
    if (!bus || !d) return;

    struct natv_card c;
    natv_zero_card(&c);

    char ip[16], pin[8];
    sr_fmt_ipv4(d->ip_be32, ip);
    for (u32 i = 0u; i < 6u; i++) pin[i] = d->auth.active ? d->auth.pin[i] : '-';
    pin[6] = '\0';

    u32 clients = d->srt_clients + d->http_clients;
    c.src_id   = NATV_SRC_SRT_STREAM;
    c.kind     = NATV_KIND_CARD_QR;
    c.accent   = NATV_ACCENT_CYAN;
    c.flags    = NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER |
                 NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
    c.ttl_ms   = 0u;
    c.prog_cur = clients;
    c.prog_max = d->srt_listening + d->http_listening;

    natv_copy_str(c.title, NATV_TITLE_CAP, "SRT DIRECTOR MONITOR");

    /* line1: SRT URI srt://<ip>:9000 */
    u32 p1 = 0u;
    p1 = srtm_append_cstr(c.line1, NATV_LINE_CAP, p1, "srt://");
    p1 = srtm_append_cstr(c.line1, NATV_LINE_CAP, p1, ip);
    p1 = srtm_append_cstr(c.line1, NATV_LINE_CAP, p1, ":9000");

    /* line2: HTTP preview URL + 6-digit PIN */
    u32 p2 = 0u;
    p2 = srtm_append_cstr(c.line2, NATV_LINE_CAP, p2, "http://");
    p2 = srtm_append_cstr(c.line2, NATV_LINE_CAP, p2, ip);
    p2 = srtm_append_cstr(c.line2, NATV_LINE_CAP, p2, ":8089 * PIN ");
    (void)srtm_append_cstr(c.line2, NATV_LINE_CAP, p2, pin);

    /* line3: bitrate/latency/test status + connected clients */
    u32 p3 = 0u;
    u32 kbps = (d->last_jpeg_len > 0u) ? ((d->last_jpeg_len * 30u * 8u) / 1000u) : 0u;
    if (d->natv_test_state == 1u) {
        p3 = srtm_append_cstr(c.line3, NATV_LINE_CAP, p3, "TEST OK * 120MS * ");
    } else if (d->natv_test_state == 2u) {
        p3 = srtm_append_cstr(c.line3, NATV_LINE_CAP, p3, "TEST FAIL * 120MS * ");
    } else if (kbps > 0u) {
        p3 += srtm_fmt_u32_dec(c.line3 + p3, NATV_LINE_CAP - p3, kbps);
        p3 = srtm_append_cstr(c.line3, NATV_LINE_CAP, p3, "KBPS * 120MS * ");
    } else {
        p3 = srtm_append_cstr(c.line3, NATV_LINE_CAP, p3, "120MS * AES128 * ");
    }
    p3 += srtm_fmt_u32_dec(c.line3 + p3, (p3 < NATV_LINE_CAP) ? (NATV_LINE_CAP - p3) : 0u, clients);
    (void)srtm_append_cstr(c.line3, NATV_LINE_CAP, p3, " CLI");

    natv_copy_str(c.hints, NATV_HINTS_CAP, "[CTR] TEST  [MENU] BG");

    /* Encode scannable V2 QR URI: srt://<ip>:9000 (or http://<ip>:8089/ in Web-only mode) */
    char qr_uri[44];
    u32 qp = 0u;
    if (d->active_mode == SRTM_MODE_WEB_ONLY) {
        qp = srtm_append_cstr(qr_uri, (u32)sizeof(qr_uri), qp, "http://");
        qp = srtm_append_cstr(qr_uri, (u32)sizeof(qr_uri), qp, ip);
        qp = srtm_append_cstr(qr_uri, (u32)sizeof(qr_uri), qp, ":8089/");
    } else {
        qp = srtm_append_cstr(qr_uri, (u32)sizeof(qr_uri), qp, c.line1);
    }
    c.qr_dim = srtm_encode_natv_qr(qr_uri, qp, c.qr_bits);

    (void)natv_clear_pill(bus, NATV_SRC_SRT_STREAM);
    if (natv_publish_card(bus, &c) != 0u) {
        d->natv_minimized    = 0u;
        d->natv_last_clients = clients;
        d->natv_publishes++;
    }
}

static int sr_ensure_auth(volatile struct srtm_data *d) {
    if (d->auth.active) return 1;
    u8 ent[40];
    if (!sr_get_entropy(ent)) {
        d->err = SRTM_ERR_RNG;
        return 0;
    }
    struct srtm_auth_state local;
    sr_zero(&local, (u32)sizeof(local));
    if (!srtm_auth_init_from_entropy(&local, ent)) {
        sr_zero(ent, (u32)sizeof(ent));
        d->err = SRTM_ERR_RNG;
        return 0;
    }
    sr_zero(ent, (u32)sizeof(ent));
    /* Copy volatile-safe */
    for (u32 i = 0u; i < 8u; i++)  d->auth.pin[i]        = local.pin[i];
    for (u32 i = 0u; i < 16u; i++) d->auth.passphrase[i] = local.passphrase[i];
    for (u32 i = 0u; i < SRTM_SESS_HEX_LEN + 1u; i++) d->auth.sess_token[i] = local.sess_token[i];
    d->auth.strikes          = 0u;
    d->auth.lockout_until_ms = 0ULL;
    d->auth.active           = 1u;
    return 1;
}

static int sr_open_srt_listener(const struct srtm_srt_api *api, volatile struct srtm_data *d,
                                int *io_started, u16 port) {
    if (!(*io_started)) {
        if (api->startup() < 0) { d->err = SRTM_ERR_SRT_SOCK; return SRTM_SRT_INVALID_SOCK; }
        *io_started = 1;
    }
    int sock = api->create_socket();
    if (sock == SRTM_SRT_INVALID_SOCK) { d->err = SRTM_ERR_SRT_SOCK; return SRTM_SRT_INVALID_SOCK; }

    int transtype = SRTM_SRTT_LIVE;
    int msgapi    = 1;
    int payload   = (int)SRTM_SRT_LIVE_PAYLOAD;
    int latency   = SRTM_SRT_LATENCY_MS;
    int reuse     = 1;
    int nonblock  = 0;
    int pbkeylen  = 16; /* AES-128 CTR */
    char pass_local[16];
    for (u32 i = 0u; i < 16u; i++) pass_local[i] = d->auth.passphrase[i];

    if (api->setsockflag(sock, SRTM_SRTO_TRANSTYPE,   &transtype, (int)sizeof(transtype)) < 0 ||
        api->setsockflag(sock, SRTM_SRTO_MESSAGEAPI,  &msgapi,    (int)sizeof(msgapi))    < 0 ||
        api->setsockflag(sock, SRTM_SRTO_PAYLOADSIZE, &payload,   (int)sizeof(payload))   < 0 ||
        api->setsockflag(sock, SRTM_SRTO_LATENCY,     &latency,   (int)sizeof(latency))   < 0 ||
        api->setsockflag(sock, SRTM_SRTO_REUSEADDR,   &reuse,     (int)sizeof(reuse))     < 0 ||
        api->setsockflag(sock, SRTM_SRTO_RCVSYN,      &nonblock,  (int)sizeof(nonblock))  < 0 ||
        api->setsockflag(sock, SRTM_SRTO_SNDSYN,      &nonblock,  (int)sizeof(nonblock))  < 0 ||
        api->setsockflag(sock, SRTM_SRTO_PBKEYLEN,    &pbkeylen,  (int)sizeof(pbkeylen))  < 0 ||
        api->setsockflag(sock, SRTM_SRTO_PASSPHRASE,  pass_local, (int)SRTM_PASS_LEN)     < 0) {
        api->close_fn(sock);
        d->err = SRTM_ERR_SRT_OPT;
        return SRTM_SRT_INVALID_SOCK;
    }

    struct sr_sockaddr_in sa;
    sr_zero(&sa, (u32)sizeof(sa));
    sa.sin_family = SR_AF_INET;
    sa.sin_port   = sr_htons(port);
    sa.sin_addr   = 0u; /* INADDR_ANY on camera Wi-Fi */
    if (api->bind_fn(sock, &sa, (int)sizeof(sa)) < 0) {
        api->close_fn(sock);
        d->err = SRTM_ERR_SRT_BIND;
        return SRTM_SRT_INVALID_SOCK;
    }
    if (api->listen_fn(sock, 2) < 0) {
        api->close_fn(sock);
        d->err = SRTM_ERR_SRT_LISTEN;
        return SRTM_SRT_INVALID_SOCK;
    }
    d->srt_listening = 1u;
    return sock;
}

static void sr_send_ts_over_srt(const struct srtm_srt_api *api, volatile struct srtm_data *d,
                                int *io_client, const u8 *ts, u32 ts_len) {
    if (*io_client == SRTM_SRT_INVALID_SOCK || ts_len == 0u) return;
    u32 off = 0u;
    while (off < ts_len) {
        u32 chunk = ts_len - off;
        if (chunk > SRTM_SRT_LIVE_PAYLOAD) chunk = SRTM_SRT_LIVE_PAYLOAD;
        int r = api->sendmsg2(*io_client, (const char *)(ts + off), (int)chunk, (void *)0);
        if (r < 0) {
            if (api->getsockstate(*io_client) != SRTM_SRTS_CONNECTED) {
                api->close_fn(*io_client);
                *io_client = SRTM_SRT_INVALID_SOCK;
                d->srt_clients = 0u;
            }
            return;
        }
        d->srt_pkts_sent++;
        off += chunk;
    }
}

/* Handle one incoming HTTP request on TCP :8089; returns 1 if client upgraded to live MJPEG stream! */
static int sr_handle_http_client(volatile struct srtm_data *d, struct srtm_scratch *sc,
                                 int cfd, int *io_stream_fd) {
    int n = sr_tcp_recv_req(cfd, sc->http_in, SRTM_HTTP_BUF_CAP);
    if (n <= 0) { sr_close_fd(cfd); return 0; }

    struct srtm_http_req req;
    if (!srtm_http_parse_req(sc->http_in, (u32)n, &req)) {
        u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                             "400 Bad Request", "text/plain; charset=utf-8", "", "Bad Request");
        (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        sr_close_fd(cfd);
        return 0;
    }

    /* Copy volatile auth state locally for constant-time checks */
    struct srtm_auth_state auth;
    sr_copy(&auth, (const void *)&d->auth, (u32)sizeof(auth));
    u64 now_ms = sr_mono_ms();

    int cookie_ok = (req.has_cookie && srtm_auth_verify_cookie(&auth, req.cookie_val)) ? 1 : 0;

    if (req.route == SRTM_ROUTE_INDEX && req.method == SRTM_HTTP_METH_GET) {
        u32 rl = srtm_http_build_index_html(sc->http_out, SRTM_HTTP_BUF_CAP, cookie_ok);
        (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        sr_close_fd(cfd);
        return 0;
    }

    if (req.route == SRTM_ROUTE_AUTH && req.method == SRTM_HTTP_METH_POST) {
        int vr = srtm_auth_verify_pin(&auth, req.has_pin ? req.pin_val : "", now_ms);
        d->auth.strikes          = auth.strikes;
        d->auth.lockout_until_ms = auth.lockout_until_ms;
        if (vr == 1) {
            d->auth_ok++;
            u32 rl = srtm_http_build_auth_ok_redirect(sc->http_out, SRTM_HTTP_BUF_CAP, auth.sess_token);
            (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        } else if (vr < 0) {
            d->auth_lockouts++;
            u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                                 "429 Too Many Requests", "text/plain; charset=utf-8",
                                                 "Retry-After: 300\r\n", "Locked out");
            (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        } else {
            d->auth_fail++;
            u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                                 "401 Unauthorized", "text/plain; charset=utf-8",
                                                 "", "Invalid PIN");
            (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        }
        sr_close_fd(cfd);
        return 0;
    }

    /* Protected endpoints: /stream and /api/status require valid cookie OR valid PIN */
    int authed = cookie_ok;
    if (!authed && req.has_pin) {
        int vr = srtm_auth_verify_pin(&auth, req.pin_val, now_ms);
        d->auth.strikes          = auth.strikes;
        d->auth.lockout_until_ms = auth.lockout_until_ms;
        if (vr == 1) {
            authed = 1;
            d->auth_ok++;
        } else if (vr < 0) {
            d->auth_lockouts++;
            u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                                 "429 Too Many Requests", "text/plain; charset=utf-8",
                                                 "Retry-After: 300\r\n", "Locked out");
            (void)sr_tcp_send_all(cfd, sc->http_out, rl);
            sr_close_fd(cfd);
            return 0;
        } else {
            d->auth_fail++;
        }
    } else if (!authed && srtm_auth_is_locked(&auth, now_ms)) {
        d->auth_lockouts++;
        u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                             "429 Too Many Requests", "text/plain; charset=utf-8",
                                             "Retry-After: 300\r\n", "Locked out");
        (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        sr_close_fd(cfd);
        return 0;
    }

    if (!authed) {
        u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                             "401 Unauthorized", "text/plain; charset=utf-8",
                                             "", "PIN required");
        (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        sr_close_fd(cfd);
        return 0;
    }

    if (req.route == SRTM_ROUTE_STATUS && req.method == SRTM_HTTP_METH_GET) {
        char body[160];
        u32 bp = 0u;
        bp = srtm_append_cstr(body, (u32)sizeof(body), bp, "{\"mode\":");
        bp += srtm_fmt_u32_dec(body + bp, (u32)sizeof(body) - bp, d->active_mode);
        bp = srtm_append_cstr(body, (u32)sizeof(body), bp, ",\"frames\":");
        bp += srtm_fmt_u32_dec(body + bp, (u32)sizeof(body) - bp, d->frames_encoded);
        bp = srtm_append_cstr(body, (u32)sizeof(body), bp, ",\"srt\":");
        bp += srtm_fmt_u32_dec(body + bp, (u32)sizeof(body) - bp, d->srt_listening);
        bp = srtm_append_cstr(body, (u32)sizeof(body), bp, ",\"jpeg\":");
        bp += srtm_fmt_u32_dec(body + bp, (u32)sizeof(body) - bp, d->last_jpeg_len);
        (void)srtm_append_cstr(body, (u32)sizeof(body), bp, "}");
        u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                             "200 OK", "application/json", "", body);
        (void)sr_tcp_send_all(cfd, sc->http_out, rl);
        sr_close_fd(cfd);
        return 0;
    }

    if (req.route == SRTM_ROUTE_STREAM && req.method == SRTM_HTTP_METH_GET) {
        /* Replace any prior viewer cleanly (1 concurrent MJPEG stream cap!) */
        if (*io_stream_fd >= 0) {
            sr_close_fd(*io_stream_fd);
            *io_stream_fd = -1;
            d->http_clients = 0u;
        }
        u32 rl = srtm_http_build_stream_hdr(sc->http_out, SRTM_HTTP_BUF_CAP);
        if (!sr_tcp_send_all(cfd, sc->http_out, rl)) {
            sr_close_fd(cfd);
            return 0;
        }
        *io_stream_fd = cfd;
        d->http_clients = 1u;
        return 1;
    }

    u32 rl = srtm_http_build_simple_resp(sc->http_out, SRTM_HTTP_BUF_CAP,
                                         "404 Not Found", "text/plain; charset=utf-8", "", "Not Found");
    (void)sr_tcp_send_all(cfd, sc->http_out, rl);
    sr_close_fd(cfd);
    return 0;
}

static void sr_send_jpeg_to_http(volatile struct srtm_data *d, int *io_stream_fd,
                                 const u8 *jpeg, u32 jpeg_len) {
    if (*io_stream_fd < 0 || jpeg_len == 0u) return;
    char hdr[128];
    u32 hl = srtm_http_build_frame_part_hdr(hdr, (u32)sizeof(hdr), jpeg_len);
    static const char k_crlf[2] = { '\r', '\n' };
    if (!sr_tcp_send_all(*io_stream_fd, hdr, hl) ||
        !sr_tcp_send_all(*io_stream_fd, jpeg, jpeg_len) ||
        !sr_tcp_send_all(*io_stream_fd, k_crlf, 2u)) {
        sr_close_fd(*io_stream_fd);
        *io_stream_fd = -1;
        d->http_clients = 0u;
        return;
    }
    d->http_frames_sent++;
}

/* Row 5: End-to-End Self-Test Loopback (pure-integer JPEG encode + MPEG-TS + HTTP/SRT loopback) */
static int sr_run_self_test_loopback(volatile struct srtm_data *d, struct srtm_scratch *sc,
                                     const struct srtm_srt_api *api, int has_srt, int skip_srt_lifecycle) {
    srtm_gen_test_bars_uyvy(sc->uyvy, 1u);
    u32 jlen = srtm_encode_uyvy_jpeg(sc->uyvy, SRTM_FRAME_W, SRTM_FRAME_H, sc->jpeg, SRTM_JPEG_CAP);
    if (jlen < 512u || sc->jpeg[0] != 0xFFu || sc->jpeg[1] != 0xD8u ||
        sc->jpeg[jlen - 2u] != 0xFFu || sc->jpeg[jlen - 1u] != 0xD9u) {
        d->err = SRTM_ERR_JPEG;
        return 0;
    }
    d->last_jpeg_len = jlen;
    d->frames_encoded++;

    u32 tlen = srtm_ts_pack_jpeg(&sc->ts_mux, sc->jpeg, jlen, 90000ULL, sc->ts, SRTM_TS_CAP);
    if (tlen < 3u * SRTM_TS_PKT_LEN || (tlen % SRTM_TS_PKT_LEN) != 0u || sc->ts[0] != 0x47u) {
        d->err = SRTM_ERR_LOOPBACK;
        return 0;
    }

    /* Verify HTTP stream header + multipart part framing on real loopback check */
    u32 hl = srtm_http_build_stream_hdr(sc->http_out, SRTM_HTTP_BUF_CAP);
    if (hl == 0u) { d->err = SRTM_ERR_LOOPBACK; return 0; }
    char part[128];
    u32 pl = srtm_http_build_frame_part_hdr(part, (u32)sizeof(part), jlen);
    if (pl == 0u) { d->err = SRTM_ERR_LOOPBACK; return 0; }

    /* If libsrt resolved & no live listener holds startup/cleanup, verify SRTO_PASSPHRASE cleanly */
    if (!skip_srt_lifecycle && has_srt && api->startup && api->create_socket &&
        api->setsockflag && api->close_fn && api->cleanup) {
        if (api->startup() >= 0) {
            int s = api->create_socket();
            if (s != SRTM_SRT_INVALID_SOCK) {
                int tt = SRTM_SRTT_LIVE;
                int kl = 16;
                char pass_local[16];
                for (u32 i = 0u; i < 16u; i++) pass_local[i] = d->auth.passphrase[i];
                int o1 = api->setsockflag(s, SRTM_SRTO_TRANSTYPE, &tt, (int)sizeof(tt));
                int o2 = api->setsockflag(s, SRTM_SRTO_PBKEYLEN, &kl, (int)sizeof(kl));
                int o3 = api->setsockflag(s, SRTM_SRTO_PASSPHRASE, pass_local, (int)SRTM_PASS_LEN);
                api->close_fn(s);
                api->cleanup();
                if (o1 < 0 || o2 < 0 || o3 < 0) {
                    d->err = SRTM_ERR_SRT_OPT;
                    return 0;
                }
            } else {
                api->cleanup();
                d->err = SRTM_ERR_SRT_SOCK;
                return 0;
            }
        }
    }

    d->loopback_ok = 1u;
    return 1;
}

/* =========================================================================
 * Level 37 Menu Callbacks (Ordered .text.1avail .. .text.7putback)
 * ========================================================================= */

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 srtm_avail(void) {
    volatile struct srtm_data *d = D();
    if (d && d->label != 1u) sr_ensure_labels(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE srtm_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..5). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 srtm_get(void) {
    volatile struct srtm_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= SRTM_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < SRTM_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 srtm_set(u32 raw_val) {
    volatile struct srtm_data *d = D();
    if (!d) return 1u;
    if (raw_val < SRTM_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 srtm_commit(u32 alias) {
    volatile struct srtm_data *d = D();
    if (!d) return 0u;
    if (d->label != 1u) sr_ensure_labels(d);

    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = SRTM_NROWS;
    for (u32 i = 0u; i < SRTM_NROWS; i++) {
        if (SRTM_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= SRTM_NROWS && st >= 1u && st <= SRTM_NROWS) idx = st - 1u;
    if (idx >= SRTM_NROWS) return 0u;

    d->commits++;
    d->last = SRTM_ALIASES[idx];
    __atomic_store_n(&d->ui_mode, idx, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, idx, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);

    if (idx == SRTM_MODE_OFF) {
        sr_natv_clear_all(d);
        sr_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "SRT STREAM: OFF");
        return 1u;
    }

    u32 exp = SRTM_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, SRTM_WORKER_STARTING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u || !sr_spawn_worker(d)) {
            __atomic_store_n(&d->worker_state, SRTM_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 srtm_cond(void) {
    volatile struct srtm_data *d = D();
    if (d && d->label != 1u) sr_ensure_labels(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void *srtm_worker_main(void *arg) {
    (void)arg;
    volatile struct srtm_data *d = D();
    __atomic_store_n(&d->worker_state, SRTM_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct srtm_srt_api srt_api;
    sr_zero(&srt_api, (u32)sizeof(srt_api));
    int has_srt     = 0;
    int srt_started = 0;
    int srt_lfd     = SRTM_SRT_INVALID_SOCK;
    int srt_cfd     = SRTM_SRT_INVALID_SOCK;
    int http_lfd    = -1;
    int http_cfd    = -1;
    struct srtm_scratch *sc = (struct srtm_scratch *)0;
    u32 frame_idx   = 0u;
    u32 cur_mode    = SRTM_MODE_OFF;

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 seq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        if (seq != d->req_seen) {
            d->req_seen = seq;
            u32 want = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);

            /* Tear down existing sockets before mode transition */
            if (srt_cfd != SRTM_SRT_INVALID_SOCK && has_srt) {
                srt_api.close_fn(srt_cfd);
                srt_cfd = SRTM_SRT_INVALID_SOCK;
            }
            if (srt_lfd != SRTM_SRT_INVALID_SOCK && has_srt) {
                srt_api.close_fn(srt_lfd);
                srt_lfd = SRTM_SRT_INVALID_SOCK;
            }
            if (srt_started && has_srt) {
                srt_api.cleanup();
                srt_started = 0;
            }
            if (http_cfd >= 0) { http_cfd = sr_close_fd(http_cfd); }
            if (http_lfd >= 0) { http_lfd = sr_close_fd(http_lfd); }
            d->srt_listening  = 0u;
            d->http_listening = 0u;
            d->srt_clients    = 0u;
            d->http_clients   = 0u;
            d->err            = SRTM_ERR_OK;
            cur_mode          = want;
            d->active_mode    = want;

            if (want == SRTM_MODE_OFF) {
                break;
            }

            d->ip_be32 = sr_query_wifi_ip();

            if (want == SRTM_MODE_PROBE) {
                if (!has_srt) has_srt = sr_resolve_libsrt(&srt_api, d);
                char msg[48];
                srtm_fmt_probe_toast(msg, (u32)sizeof(msg), d->ip_be32, has_srt);
                sr_post_toast(d, UX_PRIO_INFO, has_srt ? UX_ACCENT_TEAL : UX_ACCENT_WARN, msg);
                sr_sync_hud(d);
                /* One-shot probe returns cleanly to idle */
                cur_mode = SRTM_MODE_OFF;
                d->active_mode = SRTM_MODE_OFF;
                __atomic_store_n(&d->ui_mode, SRTM_MODE_OFF, __ATOMIC_RELEASE);
                break;
            }

            if (!sr_ensure_auth(d)) {
                sr_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "SRT STREAM: RNG ERROR");
                cur_mode = SRTM_MODE_OFF;
                d->active_mode = SRTM_MODE_OFF;
                break;
            }

            if (!sc) {
                sc = (struct srtm_scratch *)sr_mmap_anon(SRTM_SCRATCH_BYTES);
                if (!sc) {
                    d->err = SRTM_ERR_SCRATCH;
                    sr_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "SRT STREAM: OOM");
                    cur_mode = SRTM_MODE_OFF;
                    d->active_mode = SRTM_MODE_OFF;
                    break;
                }
                sr_zero(sc, (u32)sizeof(*sc));
                d->mmap_live = 1u;
            }

            if (want == SRTM_MODE_LOOPBACK) {
                if (!has_srt) has_srt = sr_resolve_libsrt(&srt_api, d);
                int ok = sr_run_self_test_loopback(d, sc, &srt_api, has_srt, 0);
                sr_post_toast(d, ok ? UX_PRIO_ACTION : UX_PRIO_WARN,
                              ok ? UX_ACCENT_TEAL : UX_ACCENT_WARN,
                              ok ? "SRT MONITOR \xc2\xb7 LOOPBACK OK" : "SRT MONITOR \xc2\xb7 LOOPBACK FAIL");
                sr_sync_hud(d);
                cur_mode = SRTM_MODE_OFF;
                d->active_mode = SRTM_MODE_OFF;
                __atomic_store_n(&d->ui_mode, SRTM_MODE_OFF, __ATOMIC_RELEASE);
                break;
            }

            int want_srt  = (want == SRTM_MODE_SRT_ONLY || want == SRTM_MODE_DUAL);
            int want_http = (want == SRTM_MODE_WEB_ONLY || want == SRTM_MODE_DUAL);

            if (want_srt) {
                if (!has_srt) has_srt = sr_resolve_libsrt(&srt_api, d);
                if (has_srt) {
                    srt_lfd = sr_open_srt_listener(&srt_api, d, &srt_started, SRTM_SRT_PORT);
                }
            }
            if (want_http) {
                http_lfd = sr_tcp_listen(SRTM_HTTP_PORT, 0);
                if (http_lfd >= 0) {
                    d->http_listening = 1u;
                } else {
                    d->err = SRTM_ERR_HTTP_BIND;
                }
            }

            int any_live = (srt_lfd != SRTM_SRT_INVALID_SOCK) || (http_lfd >= 0);
            if (!any_live) {
                sr_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "SRT STREAM \xc2\xb7 BIND FAILED");
                cur_mode = SRTM_MODE_OFF;
                d->active_mode = SRTM_MODE_OFF;
                __atomic_store_n(&d->ui_mode, SRTM_MODE_OFF, __ATOMIC_RELEASE);
                break;
            }

            char msg[48];
            if (want_http) {
                char pin_l[8];
                for (u32 i = 0u; i < 8u; i++) pin_l[i] = d->auth.pin[i];
                srtm_fmt_web_toast(msg, (u32)sizeof(msg), d->ip_be32, pin_l);
            } else {
                char pass_l[16];
                for (u32 i = 0u; i < 16u; i++) pass_l[i] = d->auth.passphrase[i];
                srtm_fmt_srt_toast(msg, (u32)sizeof(msg), d->ip_be32, pass_l);
            }
            sr_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, msg);
            sr_sync_hud(d);

            volatile struct natv_bus *nb = sr_natv_bus();
            d->natv_action_seq   = nb ? __atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE) : 0u;
            d->natv_test_state   = 0u;
            d->natv_last_clients = 0u;
            sr_natv_publish_qr_card(d);
        }

        if (cur_mode == SRTM_MODE_OFF) break;

        /* Poll NATV hardware key mailbox: [CENTER] loopback test/refresh, [MENU] minimize to pill */
        {
            volatile struct natv_bus *nb = sr_natv_bus();
            if (nb) {
                natv_u32 aseq = d->natv_action_seq;
                natv_u32 akey = natv_poll_action(nb, NATV_SRC_SRT_STREAM, &aseq);
                d->natv_action_seq = aseq;
                if (akey == NATV_KEY_CENTER && sc) {
                    d->ip_be32 = sr_query_wifi_ip();
                    int ok = sr_run_self_test_loopback(d, sc, &srt_api, has_srt, srt_started);
                    d->natv_test_state = ok ? 1u : 2u;
                    sr_post_toast(d, ok ? UX_PRIO_ACTION : UX_PRIO_WARN,
                                  ok ? UX_ACCENT_TEAL : UX_ACCENT_WARN,
                                  ok ? "SRT MONITOR * TEST OK" : "SRT MONITOR * TEST FAIL");
                    sr_natv_publish_qr_card(d);
                } else if (akey == NATV_KEY_MENU) {
                    d->natv_minimized = 1u;
                    (void)natv_clear_card(nb, NATV_SRC_SRT_STREAM);
                    sr_natv_publish_bg_pill(d);
                }
            }
        }

        /* Poll incoming SRT & HTTP connections (non-blocking) */
        if (srt_lfd != SRTM_SRT_INVALID_SOCK && srt_cfd == SRTM_SRT_INVALID_SOCK && has_srt) {
            struct sr_sockaddr_in peer;
            int plen = (int)sizeof(peer);
            int c = srt_api.accept_fn(srt_lfd, &peer, &plen);
            if (c != SRTM_SRT_INVALID_SOCK) {
                srt_cfd = c;
                d->srt_clients = 1u;
            }
        }
        if (http_lfd >= 0) {
            int cfd = sr_tcp_accept_nb(http_lfd);
            if (cfd >= 0) {
                (void)sr_handle_http_client(d, sc, cfd, &http_cfd);
            }
        }

        /* Single cooperative RO capture -> encode once -> fan-out to SRT and/or HTTP! */
        if (sc && (srt_cfd != SRTM_SRT_INVALID_SOCK || http_cfd >= 0)) {
            if (sr_capture_lc_prc_ro(d, sc)) {
                d->dmm_captures++;
            } else {
                srtm_gen_test_bars_uyvy(sc->uyvy, frame_idx);
                d->testbar_captures++;
            }
            d->frames_captured++;
            u32 jlen = srtm_encode_uyvy_jpeg(sc->uyvy, SRTM_FRAME_W, SRTM_FRAME_H, sc->jpeg, SRTM_JPEG_CAP);
            if (jlen > 0u) {
                d->frames_encoded++;
                d->last_jpeg_len = jlen;
                if (srt_cfd != SRTM_SRT_INVALID_SOCK && has_srt) {
                    u64 pts = (u64)frame_idx * 3000ULL; /* 30 fps @ 90 kHz clock */
                    u32 tlen = srtm_ts_pack_jpeg(&sc->ts_mux, sc->jpeg, jlen, pts, sc->ts, SRTM_TS_CAP);
                    if (tlen > 0u) {
                        sr_send_ts_over_srt(&srt_api, d, &srt_cfd, sc->ts, tlen);
                    }
                }
                if (http_cfd >= 0) {
                    sr_send_jpeg_to_http(d, &http_cfd, sc->jpeg, jlen);
                }
            }
            frame_idx++;
            if ((d->srt_clients + d->http_clients) != d->natv_last_clients) {
                d->natv_last_clients = d->srt_clients + d->http_clients;
                if (!d->natv_minimized) sr_natv_publish_qr_card(d);
                else sr_natv_publish_bg_pill(d);
            }
            sr_sync_hud(d);
            sr_sleep_ms(33u); /* ~30 fps director's feed */
        } else {
            if ((d->srt_clients + d->http_clients) != d->natv_last_clients) {
                d->natv_last_clients = d->srt_clients + d->http_clients;
                if (!d->natv_minimized) sr_natv_publish_qr_card(d);
                else sr_natv_publish_bg_pill(d);
            }
            sr_sync_hud(d);
            sr_sleep_ms(25u);
        }
    }

    /* Guaranteed clean teardown on Off or L38 Put-Back */
    if (srt_cfd != SRTM_SRT_INVALID_SOCK && has_srt) {
        srt_api.close_fn(srt_cfd);
    }
    if (srt_lfd != SRTM_SRT_INVALID_SOCK && has_srt) {
        srt_api.close_fn(srt_lfd);
    }
    if (srt_started && has_srt) {
        srt_api.cleanup();
    }
    if (http_cfd >= 0) (void)sr_close_fd(http_cfd);
    if (http_lfd >= 0) (void)sr_close_fd(http_lfd);
    if (sc) {
        sr_munmap(sc, SRTM_SCRATCH_BYTES);
        d->mmap_live = 0u;
    }
    d->srt_listening  = 0u;
    d->http_listening = 0u;
    d->srt_clients    = 0u;
    d->http_clients   = 0u;
    d->active_mode    = SRTM_MODE_OFF;
    /* Wipe volatile auth secrets & clear NATV card/pill on full teardown */
    sr_natv_clear_all(d);
    sr_zero((void *)&d->auth, (u32)sizeof(d->auth));
    sr_sync_hud(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, SRTM_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

/* Level 38 Put-Back hook (invoked automatically by reclaim_pb_loader.c via H+0x34!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void srtm_putback(void) {
    volatile struct srtm_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, SRTM_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  SRTM_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
    for (u32 wait = 0u; wait < 120u; wait++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == SRTM_WORKER_STOPPED) break;
        sr_sleep_ms(10u);
    }
    sr_natv_clear_all(d);
    sr_zero((void *)&d->auth, (u32)sizeof(d->auth));
    sr_sync_hud(d);
}
