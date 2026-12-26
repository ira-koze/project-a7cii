/*
 * qr_labs_block.c -- Wave 39 Deliverable 2: GoPro Labs-Style Optical QR Config,
 *                    Sub-Frame Timecode Sync & On-Screen Crew QR Renderer (`qr_labs_c2_v1`)
 *                    Freestanding AArch64 PIC Block (Levels 36/37/38)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Donor Allocation (0 Collisions, 0 Live-Container Leaks):
 *   - Donor Leaf : didx = 0x026A, LEAF_VA = 0x05AE0B18, grp = 609, sid = 0x06D9,
 *                  en9 = 0 -> 1, 0 Tab 0..7 refs, sole parent cid = 0x0266 @ 0x05AC1E98
 *                  has vis4c == 0 && vis4e == 0, scr = (0x02E1, 0x04B7), stmv = 0101 native.
 *   - Dead Rows  : 6 of 41 100%-orphan sole-owned rows from didx = 0x05F7
 *                  (r[6..11], 0x05A09808..0x05A09BA0, aliases 5207..5212, 0 parents,
 *                   0 Tab refs, RB-tree 1513 -> 609).
 *   - LiveView   : 100% RO DMA (`dir == 0` HARD INVARIANT) `LC PRC` L1 (`0x0169d840`) +
 *                  cooperative `scope_dmm_yield_acquire/release` (`DMYL`).
 *   - OSD QR     : Ver. 2.01 `libObj.so` `GRM_fbrmLockSwap` (`0x0f8f38`) + `GRM_screenGetOnBitmap`
 *                  (`0x0f8e94`) + `LIBOBJ_FBRM_PTR` (`0x2EBDE0`) + `LIBOBJ_GPERM_FINISH` (`0x1074c8`)
 *                  + `GRM_fbrmUnlockSwap` (`0x0f8f54`), clean redraw clear on Off & L38 Put-Back!
 *   - Peer Buses : Reads/updates `digital_slate_c2_v1` (`0x05AE6598`, `'SLAT'`), probes
 *                  `wifi_gallery_c2_v1` (`0x05AE4AD0`, `'WGAL'`), emits toasts on `UXMB` (`UX_SRC_QRLABS = 50u`),
 *                  optional hardware confirm beep via `0x034C7D98` (`BEEP_ID_RECSTART = 5`, 0 NVRAM!).
 *   - Safety     : 0 NAND, 0 NVRAM, 0 ADRP, 0 LSE, 0 FP/SIMD insns/regs, 0 ABS64/Section 1B
 *                  ptrs, 0 libc heap, lock-free `qrlb_get()`, clean L38 Put-Back at `H+0x34`!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "qr_labs_core.h"

typedef qr_u8  u8;
typedef qr_u16 u16;
typedef qr_u32 u32;
typedef qr_i32 i32;
typedef qr_u64 u64;
typedef qr_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*dmm_alloc_t)(u32 size, u32 *handle);
typedef u64   (*dmm_free_t)(u32 handle);
typedef u32   (*sen_xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef int   (*gperm_finish_t)(void);
typedef int   (*grm_lock_t)(void);
typedef int   (*grm_get_onbmp_t)(void **out_bmp);

struct qrlb_ipc_beep_in {
    u32 beep_id; /* 5u = BEEP_ID_RECSTART */
    u32 arg1;    /* 1u */
    u8  flag;    /* 1u */
    u8  pad[3];
};
typedef void (*qrlb_ipc_beep_fn_t)(const struct qrlb_ipc_beep_in *in, u32 *out_err);

struct qrlb_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[32];
};

#ifndef HOST_TEST
#include "qr_labs_pool.h"
#else
#ifndef QRLB_NLABELS
#define QRLB_NLABELS  7u
#define QRLB_LEAF_SID 0x06D9u
static const u32 QRLB_ALIASES[QRLB_NROWS] = { 5207u, 5208u, 5209u, 5210u, 5211u, 5212u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"
#include "natv_card_bus.h"

#define QRLB_WORKER_STOPPED     0u
#define QRLB_WORKER_STARTING    1u
#define QRLB_WORKER_RUNNING     2u

/* Verified Ver. 2.01 peer donor leaf VAs & magics */
#define QRLB_PEER_SLATE_LEAF_VA 0x05AE6598ULL
#define QRLB_PEER_SLATE_MAGIC   0x54414C53u /* 'SLAT' */
#define QRLB_PEER_WGAL_LEAF_VA  0x05AE4AD0ULL
#define QRLB_PEER_WGAL_MAGIC    0x4C414757u /* 'WGAL' */

/* Verified Ver. 2.01 libObj OffBitmap/OnBitmap magic */
#define QRLB_LIBOBJ_BMP_MAGIC   0x00ABCDEFu

/* Verified Ver. 2.01 LiveView Screen ID bitmasks */
#define QRLB_LCD_SID_MASK       0x00805A2Du
#define QRLB_EVF_SID_MASK       0x01002412u

/* Verified Ver. 2.01 RO PRC L1 DMA descriptors (100% dir == 0!) */
#define QRLB_CP_PRC_LC_BASE     0x0169D840u
#define QRLB_CP_PRC_LC_OFF      0x28u
#define QRLB_CP_PRC_LC_LEN      0xC0u
#define QRLB_CP_PRC_ADAM_BASE   0x01211C80u
#define QRLB_CP_PRC_ADAM_OFF    0x10u
#define QRLB_CP_PRC_ADAM_LEN    0x200u
#define QRLB_PRC_LEVEL_BYTES    0x10u
#define QRLB_PRC_SLOT_BYTES     0x68u
#define QRLB_PRC_ADAM_RING_OFF  0x20u
#define QRLB_PRC_ADAM_WIDX_OFF  0x1C0u
#define QRLB_DMM_SAFE_SIZE      4096u
#define QRLB_RAM_LO             0x400000000ULL
#define QRLB_RAM_HI             0x500000000ULL

/* Linux AArch64 syscalls */
#define QRLB_AT_FDCWD           (-100L)
#define QRLB_O_RDONLY           0L
#define QRLB_O_RDWR             2L
#define QRLB_O_SYNC             0x101000L
#define QRLB_NR_IOCTL           29L
#define QRLB_NR_OPENAT          56L
#define QRLB_NR_CLOSE           57L
#define QRLB_NR_READ            63L
#define QRLB_NR_PWRITE64        68L
#define QRLB_NR_NANOSLEEP       101L
#define QRLB_NR_CLOCK_GETTIME   113L
#define QRLB_NR_SOCKET          198L
#define QRLB_NR_MUNMAP          215L
#define QRLB_NR_MMAP            222L
#define QRLB_SIOCGIFADDR        0x8915L

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct qrlb_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: qrlb_worker_main */
    u32 e_putback;      /* +0x34: qrlb_putback (invoked by reclaim_pb_loader L38!) */
    u32 peer_magic;     /* +0x38: 'QRLB' */
    u32 peer_data_off;  /* +0x3c: QRLB_PEER_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct qrlb_hdr) == 0x40u, "qrlb_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct qrlb_hdr, e_avail)       == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct qrlb_hdr, e_worker)      == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct qrlb_hdr, e_putback)     == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct qrlb_hdr, peer_magic)    == 0x38u, "hdr.peer_magic");
_Static_assert(__builtin_offsetof(struct qrlb_hdr, peer_data_off) == 0x3cu, "hdr.peer_data_off");

/* 4 KB anonymous RW volatile control region (H.data) */
struct qrlb_data {
    /* 0x00..0x4f: Level 36 20-word telemetry block (dw[0..19]) */
    u32 staged;          /* dw[0]  +0x00 */
    u32 gets;            /* dw[1]  +0x04 */
    u32 commits;         /* dw[2]  +0x08 */
    u32 last;            /* dw[3]  +0x0c */
    u32 label;           /* dw[4]  +0x10 */
    u32 label_id;        /* dw[5]  +0x14 */
    u32 err;             /* dw[6]  +0x18 */
    u32 shutdown;        /* dw[7]  +0x1c */
    u32 worker_state;    /* dw[8]  +0x20 */
    u32 req_mode;        /* dw[9]  +0x24 */
    u32 active_mode;     /* dw[10] +0x28 */
    u32 qr_visible;      /* dw[11] +0x2c */
    u32 frames_scanned;  /* dw[12] +0x30 */
    u32 scans_ok;        /* dw[13] +0x34 */
    u32 rs_fixed_total;  /* dw[14] +0x38 */
    u32 osd_draws;       /* dw[15] +0x3c */
    u32 loopback_ok;     /* dw[16] +0x40 */
    u32 mmap_live;       /* dw[17] +0x44: MUST be 0 when Off / L38! */
    u32 slate_pushed;    /* dw[18] +0x48 */
    u32 beep_ok;         /* dw[19] +0x4c */

    /* 0x50+: Extended runtime control & state */
    u32 ui_mode;         /* +0x50: lock-free qrlb_get() return */
    u32 req_seq;         /* +0x54 */
    u32 req_seen;        /* +0x58 */
    u32 worker_spawns;   /* +0x5c */
    u32 worker_exits;    /* +0x60 */
    u32 toasts_posted;   /* +0x64 */
    u32 redraw_calls;    /* +0x68 */
    u32 roll;            /* +0x6c: local mirror (1..99) */
    u32 scene;           /* +0x70: local mirror (1..999) */
    u32 take;            /* +0x74: local mirror (1..999) */
    i32 tc_offset_ms;    /* +0x78: synced sub-frame TC delta (ms) */
    u32 last_scan_ms;    /* +0x7c */
    u64 synced_epoch_ms; /* +0x80 */
    u64 libobj_base;     /* +0x88 */
    u64 libsencore_base; /* +0x90 */
    char preset[16];     /* +0x98..+0xa7 */
    char last_qr[56];    /* +0xa8..+0xdf */
    char last_toast[48]; /* +0xe0..+0x10f */
    u64 rec_labels[2u * QRLB_NLABELS]; /* +0x110..+0x17f (112 B) */

    u8  pad_to_peer[QRLB_PEER_DATA_OFF - 0x180u];

    /* +0x0200..+0x023F: Lock-free peer telemetry ('QRLB' v1, 64 B) */
    struct qrlb_peer_telem peer;

    /* Wave 41 NATV interactive QR card & scanner reticle state */
    u32 natv_action_seq;
    u32 natv_card_idx;    /* 0=Timecode, 1=Slate, 2=Wi-Fi, 3=Recipe/Rig */
    u32 natv_publishes;
    u32 scan_confidence;  /* 0..100 live optical reticle meter */
};
_Static_assert(__builtin_offsetof(struct qrlb_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct qrlb_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct qrlb_data, peer)         == QRLB_PEER_DATA_OFF, "peer @ +0x0200");
_Static_assert(sizeof(struct qrlb_data) <= 4096u, "qrlb_data fits in 4 KB page");

/* Lazy anonymous mmap scratch (~120 KB): allocated ONLY while active, unmapped on Off/L38! */
struct qrlb_scratch {
    u8                        luma[QRLB_LUMA_BYTES]; /* 57,600 B (320x180 8-bit Y) */
    u8                        bin[QRLB_LUMA_BYTES];  /* 57,600 B adaptive binarized */
    struct qrlb_matrix        active_qr;             /* ~845 B */
    struct qrlb_decode_result dec;                   /* ~80 B */
    char                      qr_text[64];
    char                      caption[40];
};
#define QRLB_SCRATCH_MMAP_BYTES (((sizeof(struct qrlb_scratch)) + 4095ULL) & ~4095ULL)

/* Verified partial view of peer `wifi_gallery_c2_v1` `wgal_data` (checked by _Static_assert!) */
struct qrlb_wgal_peer_view {
    u32 dw[20];          /* 0x00..0x4f */
    u32 ui_mode;         /* 0x50 */
    u32 req_seq;         /* 0x54 */
    u32 req_seen;        /* 0x58 */
    u32 worker_spawns;   /* 0x5c */
    u32 worker_exits;    /* 0x60 */
    u32 listen_port;     /* 0x64 */
    u32 bind_ipv4_be;    /* 0x68 */
    u32 actual_port;     /* 0x6c */
    u32 server_ready;    /* 0x70 */
    u32 pad_to_auth[13]; /* 0x74..0xa7 */
    char pin[8];         /* 0xa8..0xaf */
    char sid[36];        /* 0xb0..0xd3 */
    u8   pin_valid;      /* 0xd4 */
    u8   sid_valid;      /* 0xd5 */
    u16  pad0;           /* 0xd6 */
    u32  auth_stats[6];  /* 0xd8..0xef */
    u64  lockout_until;  /* 0xf0..0xf7 */
    char ip_str[16];     /* 0xf8..0x107 */
};
_Static_assert(__builtin_offsetof(struct qrlb_wgal_peer_view, actual_port) == 0x6cu, "wgal actual_port");
_Static_assert(__builtin_offsetof(struct qrlb_wgal_peer_view, pin)         == 0xa8u, "wgal auth.pin");
_Static_assert(__builtin_offsetof(struct qrlb_wgal_peer_view, pin_valid)   == 0xd4u, "wgal auth.pin_valid");
_Static_assert(__builtin_offsetof(struct qrlb_wgal_peer_view, ip_str)      == 0xf8u, "wgal ip_str");

/* Verified Ver. 2.01 PRC L1 descriptor parsed from CP RAM */
struct qrlb_prc_desc {
    u64 y_phys;
    u32 cp_addr;
    u32 bank;        /* 1=CP 8G, 2=Linux DRAM, 3=CP 5G */
    u32 valid_w;
    u32 valid_h;
    u32 row_stride;
};

struct qrlb_rig_info {
    u32 focal_mm;
    u32 aperture_x10;
    u32 shutter_num;
    u32 shutter_den;
    u32 iso;
    u32 pp;
    u32 log_shoot;
    u8  tc_hh, tc_mm, tc_ss, tc_ff;
};

void *qrlb_worker_main(void *arg);

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
static const volatile struct qrlb_hdr H = {
    QRLB_MAGIC, QRLB_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, QRLB_NROWS, 0u, 0u,
    QRLB_MAGIC, QRLB_PEER_DATA_OFF
};

#define D()              ((volatile struct qrlb_data *)(u64)H.data)
#define APPFW_FN(T, OFF) ((T)(H.base + (u64)(OFF)))

static inline i64 qrlb_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void qrlb_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)qrlb_sc6(QRLB_NR_NANOSLEEP, (i64)(u64)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u32 qrlb_mono_ms(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (qrlb_sc6(QRLB_NR_CLOCK_GETTIME, 1L, (i64)(u64)&ts, 0L, 0L, 0L, 0L) != 0) return 0u;
    return (u32)((u64)ts.sec * 1000ULL + (u64)ts.nsec / 1000000ULL);
}

static u64 qrlb_realtime_ms(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (qrlb_sc6(QRLB_NR_CLOCK_GETTIME, 0L /* CLOCK_REALTIME */, (i64)(u64)&ts, 0L, 0L, 0L, 0L) != 0) return 0ULL;
    return (u64)ts.sec * 1000ULL + (u64)ts.nsec / 1000000ULL;
}

static int qrlb_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

__attribute__((noinline))
static void *qrlb_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!qrlb_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static void qrlb_request_redraw(volatile struct qrlb_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!qrlb_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    if (*(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT) != H.base + APPFW_DRAW_STATE_B_OFF) return;
    volatile u32 *dsb = (volatile u32 *)(H.base + APPFW_DRAW_STATE_B_OFF);
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (d) d->redraw_calls++;
            return;
        }
    }
}

static void qrlb_post_toast(volatile struct qrlb_data *d, u32 prio, u32 accent, const char *msg) {
    if (!msg || !msg[0]) return;
    if (d) {
        u32 i = 0u;
        while (i < 47u && msg[i] != '\0') { d->last_toast[i] = msg[i]; i++; }
        d->last_toast[i] = '\0';
        d->toasts_posted++;
    }
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_QRLABS, prio, accent, 2200u, UX_TF_REPLACE_SRC, msg);
        qrlb_request_redraw(d);
    }
}

static inline volatile struct natv_bus *qrlb_natv_bus(void) {
    return natv_discover_bus((natv_u64)H.base);
}

static struct qrlb_scratch *qrlb_alloc_scratch(volatile struct qrlb_data *d) {
    i64 p = qrlb_sc6(QRLB_NR_MMAP, 0L, (i64)QRLB_SCRATCH_MMAP_BYTES,
                     3L /* PROT_RW */, 0x22L /* MAP_PRIV|MAP_ANON */, -1L, 0L);
    if ((p & 0xFFFL) != 0L || (u64)p >= 0xFFFFFFFFFFFFF000ULL || (u64)p < 0x10000ULL) return (struct qrlb_scratch *)0;
    if (d) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (struct qrlb_scratch *)(u64)p;
}

static void qrlb_free_scratch(volatile struct qrlb_data *d, struct qrlb_scratch *sc) {
    if (!sc) return;
    (void)qrlb_sc6(QRLB_NR_MUNMAP, (i64)(u64)sc, (i64)QRLB_SCRATCH_MMAP_BYTES, 0L, 0L, 0L, 0L);
    if (d && d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static int qrlb_parse_hex(const char **pp, u64 *out) {
    const char *p = *pp; u64 v = 0ULL; int n = 0;
    for (;; p++, n++) {
        char c = *p; u32 dig;
        if (c >= '0' && c <= '9') dig = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') dig = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4u) | (u64)dig;
    }
    *pp = p; *out = v; return n;
}

static int qrlb_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = 0u; while (suf[w] != '\0') w++;
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) if (s[n - w + i] != suf[i]) return 0;
    return 1;
}

__attribute__((noinline))
static u64 qrlb_find_so_base(const char *suffix) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = qrlb_sc6(QRLB_NR_OPENAT, QRLB_AT_FDCWD, (i64)(u64)s_maps, QRLB_O_RDONLY, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u; int over = 0; u64 found = 0ULL;
    for (;;) {
        i64 r = qrlb_sc6(QRLB_NR_READ, fd, (i64)(u64)rbuf, (i64)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') { if (ln + 1u < (u32)sizeof(line)) line[ln++] = c; else over = 1; continue; }
            if (!over && qrlb_ends_with(line, ln, suffix)) {
                const char *p = line; u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (qrlb_parse_hex(&p, &a) && *p++ == '-' && qrlb_parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, qrlb_parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    (void)qrlb_sc6(QRLB_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u64 qrlb_ensure_libsencore(volatile struct qrlb_data *d) {
    if (d->libsencore_base >= 0x10000ULL) return d->libsencore_base;
    static const char s_sc[] = "/libsencore.so";
    u64 b = qrlb_find_so_base(s_sc);
    if (b >= 0x10000ULL) d->libsencore_base = b;
    return b;
}

static u32 qrlb_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

static int qrlb_parse_prc_lvl(const u8 *lvl, struct qrlb_prc_desc *out) {
    u32 cp_addr = qrlb_le32(lvl + 0x00u);
    u32 wh      = qrlb_le32(lvl + 0x04u);
    u32 st      = qrlb_le32(lvl + 0x08u);
    u32 vw      = wh & 0xFFFFu;
    u32 vh      = wh >> 16u;
    u32 stride  = st & 0xFFFFu;
    if (cp_addr == 0u || (cp_addr & 63u) != 0u) return 0;
    if (vw < 160u || vw > 640u || vh < 90u || vh > 480u) return 0;
    if (stride < vw * 2u || stride > 2048u) return 0;
    u32 bank = 0u;
    u64 phys = 0ULL;
    if (cp_addr >= 0x00100000u && cp_addr < 0x80000000u) {
        bank = 1u; phys = 0x800000000ULL + (u64)cp_addr;
    } else if (cp_addr >= 0x80000000u && cp_addr < 0xC0000000u) {
        bank = 2u; phys = 0x400000000ULL + (u64)(cp_addr - 0x80000000u);
    } else if (cp_addr >= 0xC0000000u && cp_addr < 0xFE000000u) {
        bank = 3u; phys = 0x500000000ULL + (u64)(cp_addr - 0xC0000000u);
    } else {
        return 0;
    }
    out->y_phys     = phys;
    out->cp_addr    = cp_addr;
    out->bank       = bank;
    out->valid_w    = vw;
    out->valid_h    = vh;
    out->row_stride = stride;
    return 1;
}

static int qrlb_dmm_read_ro(sen_xfer_t fn_xfer, u64 dmm_phys, const u8 *dmm_buf,
                            int devmem_fd, const struct qrlb_prc_desc *pd,
                            u64 rel_off, u8 *dst, u32 len) {
    if (!pd || !dst || len == 0u || len > QRLB_DMM_SAFE_SIZE) return 0;
    if (pd->bank == 1u || pd->bank == 3u) {
        u64 lim  = (pd->bank == 1u) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64 = (u64)pd->cp_addr + rel_off;
        u64 alo  = cp64 & ~63ULL;
        u64 ahi  = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n    = (u32)(ahi - alo);
        u32 lead = (u32)(cp64 - alo);
        if (ahi > lim || n == 0u || n > QRLB_DMM_SAFE_SIZE || !dmm_buf || !dmm_phys) return 0;
        if (fn_xfer(0u /* STRICTLY RO dir==0! */, alo, dmm_phys, n) != 0u) return 0;
        qrlb_copy(dst, dmm_buf + lead, len);
        return 1;
    }
    if (pd->bank == 2u) {
        u64 phys = pd->y_phys + rel_off;
        if (phys < QRLB_RAM_LO || phys + (u64)len > QRLB_RAM_HI || devmem_fd < 0) return 0;
        u64 plo  = phys & ~0xFFFULL;
        u64 lead = phys - plo;
        u64 mlen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        i64 m = qrlb_sc6(QRLB_NR_MMAP, 0L, (i64)mlen, 1L /* PROT_READ */, 1L /* MAP_SHARED */,
                         (i64)devmem_fd, (i64)plo);
        if ((m & 0xFFFL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL) return 0;
        qrlb_copy(dst, (const u8 *)((u64)m + lead), len);
        (void)qrlb_sc6(QRLB_NR_MUNMAP, m, (i64)mlen, 0L, 0L, 0L, 0L);
        return 1;
    }
    return 0;
}

/* 100% RO (dir == 0) LiveView 320x180 Luma Capture with cooperative DMYL yield! */
__attribute__((noinline))
static int qrlb_capture_luma_hw(volatile struct qrlb_data *d, u8 out_luma[QRLB_LUMA_BYTES]) {
    u64 sc_base = qrlb_ensure_libsencore(d);
    if (sc_base < 0x10000ULL) return 0;
    if (!qrlb_prologue_ok(sc_base, LIBSC_ALLOC, G_SC_ALLOC, 4u) ||
        !qrlb_prologue_ok(sc_base, LIBSC_FREE,  G_SC_FREE,  4u) ||
        !qrlb_prologue_ok(sc_base, LIBSC_XFER,  G_SC_XFER,  4u)) return 0;

    dmm_alloc_t fn_alloc = (dmm_alloc_t)(sc_base + LIBSC_ALLOC);
    dmm_free_t  fn_free  = (dmm_free_t )(sc_base + LIBSC_FREE);
    sen_xfer_t  fn_xfer  = (sen_xfer_t )(sc_base + LIBSC_XFER);

    static const char s_mem[] = "/dev/mem";
    i64 devmem_fd = qrlb_sc6(QRLB_NR_OPENAT, QRLB_AT_FDCWD, (i64)(u64)s_mem,
                             QRLB_O_RDONLY | QRLB_O_SYNC, 0L, 0L, 0L);
    if (devmem_fd < 0) return 0;

    int yield_held = scope_dmm_yield_acquire(H.base);
    u32 hdl = 0u;
    u64 dmm_phys = fn_alloc(QRLB_DMM_SAFE_SIZE, &hdl);
    u64 map_base = 0ULL, map_len = 0ULL;
    const u8 *dmm_buf = (const u8 *)0;

    if (dmm_phys && hdl != 0u && (dmm_phys & 0x3FULL) == 0ULL &&
        dmm_phys >= QRLB_RAM_LO && dmm_phys + (u64)QRLB_DMM_SAFE_SIZE <= QRLB_RAM_HI) {
        u64 lead = dmm_phys & 0xFFFULL;
        u64 mlen = (lead + (u64)QRLB_DMM_SAFE_SIZE + 0xFFFULL) & ~0xFFFULL;
        i64 m = qrlb_sc6(QRLB_NR_MMAP, 0L, (i64)mlen, 1L /* PROT_READ */, 1L /* MAP_SHARED */,
                         devmem_fd, (i64)(dmm_phys - lead));
        if ((m & 0xFFFL) == 0L && (u64)m < 0xFFFFFFFFFFFFF000ULL) {
            map_base = (u64)m;
            map_len  = mlen;
            dmm_buf  = (const u8 *)(map_base + lead);
        }
    }

    int ok = 0;
    if (dmm_buf && dmm_phys) {
        int got = 0;
        struct qrlb_prc_desc desc;
        qrlb_zero(&desc, (u32)sizeof(desc));

        /* Prefer LC PRC (0x0169d840, 60fps LiveView) then fallback to ADAM PRC (0x01211c80) */
        if (fn_xfer(0u /* RO */, QRLB_CP_PRC_LC_BASE, dmm_phys, QRLB_CP_PRC_LC_LEN) == 0u) {
            const u8 *slot = dmm_buf + QRLB_CP_PRC_LC_OFF;
            if (qrlb_parse_prc_lvl(slot + QRLB_PRC_LEVEL_BYTES, &desc) || qrlb_parse_prc_lvl(slot, &desc)) got = 1;
        }
        if (!got && fn_xfer(0u /* RO */, QRLB_CP_PRC_ADAM_BASE, dmm_phys, QRLB_CP_PRC_ADAM_LEN) == 0u) {
            const u8 *raw = dmm_buf + QRLB_CP_PRC_ADAM_OFF;
            u32 widx = qrlb_le32(raw + QRLB_PRC_ADAM_WIDX_OFF);
            if (widx < 4u) {
                u32 latest = (widx + 3u) & 3u;
                const u8 *slot = raw + QRLB_PRC_ADAM_RING_OFF + latest * QRLB_PRC_SLOT_BYTES;
                if (qrlb_parse_prc_lvl(slot + QRLB_PRC_LEVEL_BYTES, &desc) || qrlb_parse_prc_lvl(slot, &desc)) got = 1;
            }
        }

        if (got && desc.row_stride > 0u && desc.row_stride <= 1536u) {
            u8 row_tmp[1536];
            u32 good_rows = 0u;
            for (u32 y = 0u; y < QRLB_LUMA_H; y++) {
                u32 sy = (y * desc.valid_h) / QRLB_LUMA_H;
                if (sy >= desc.valid_h) sy = desc.valid_h - 1u;
                if (!qrlb_dmm_read_ro(fn_xfer, dmm_phys, dmm_buf, (int)devmem_fd,
                                      &desc, (u64)sy * (u64)desc.row_stride, row_tmp, desc.row_stride)) {
                    break;
                }
                u8 *dst = out_luma + y * QRLB_LUMA_W;
                for (u32 x = 0u; x < QRLB_LUMA_W; x++) {
                    u32 sx = (x * desc.valid_w) / QRLB_LUMA_W;
                    if (sx >= desc.valid_w) sx = desc.valid_w - 1u;
                    /* UYVY 4:2:2 packed -> Y at odd byte (sx*2 + 1) */
                    dst[x] = row_tmp[sx * 2u + 1u];
                }
                good_rows++;
            }
            if (good_rows == QRLB_LUMA_H) ok = 1;
        }
    }

    if (map_base) (void)qrlb_sc6(QRLB_NR_MUNMAP, (i64)map_base, (i64)map_len, 0L, 0L, 0L, 0L);
    if (dmm_phys && hdl) (void)fn_free(hdl);
    if (yield_held) scope_dmm_yield_release(H.base);
    (void)qrlb_sc6(QRLB_NR_CLOSE, devmem_fd, 0L, 0L, 0L, 0L, 0L);
    return ok;
}

/* Discover peer `digital_slate_c2_v1` RAM page (0x05AE6598, 'SLAT' v1) */
static volatile u32 *qrlb_discover_slate_dw(void) {
    if (H.base < 0x10000ULL) return (volatile u32 *)0;
    u64 fn_va = *(const volatile u64 *)(H.base + QRLB_PEER_SLATE_LEAF_VA + 0xA8ULL);
    if (fn_va < 0x10000ULL || (fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) return (volatile u32 *)0;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != QRLB_PEER_SLATE_MAGIC || h32[1] != 1u || h64[1] != H.base) return (volatile u32 *)0;
    if (blk + (u64)h32[6] != fn_va) return (volatile u32 *)0;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return (volatile u32 *)0;
    return (volatile u32 *)dp;
}

static int qrlb_peer_slate_write(u32 roll, u32 scene, u32 take) {
    volatile u32 *dw = qrlb_discover_slate_dw();
    if (!dw) return 0;
    __atomic_store_n(&dw[10], roll,  __ATOMIC_RELEASE); /* +0x28 roll */
    __atomic_store_n(&dw[11], scene, __ATOMIC_RELEASE); /* +0x2c scene */
    __atomic_store_n(&dw[12], take,  __ATOMIC_RELEASE); /* +0x30 take */
    __atomic_store_n(&dw[9],  1u,    __ATOMIC_RELEASE); /* +0x24 inited = 1 */
    return 1;
}

static int qrlb_peer_slate_read(u32 *roll, u32 *scene, u32 *take) {
    volatile u32 *dw = qrlb_discover_slate_dw();
    if (!dw || __atomic_load_n(&dw[9], __ATOMIC_ACQUIRE) == 0u) return 0;
    u32 r = __atomic_load_n(&dw[10], __ATOMIC_ACQUIRE);
    u32 s = __atomic_load_n(&dw[11], __ATOMIC_ACQUIRE);
    u32 t = __atomic_load_n(&dw[12], __ATOMIC_ACQUIRE);
    if (r < 1u || r > 99u || s < 1u || s > 999u || t < 1u || t > 999u) return 0;
    *roll = r; *scene = s; *take = t;
    return 1;
}

/* Discover peer `wifi_gallery_c2_v1` IP/port/PIN or fall back to raw wlan0 SIOCGIFADDR */
static int qrlb_probe_wifi_gallery(char ip_out[16], u32 *port_out, char pin_out[8]) {
    ip_out[0] = '\0'; pin_out[0] = '\0'; *port_out = 8088u;
    if (H.base >= 0x10000ULL) {
        u64 fn_va = *(const volatile u64 *)(H.base + QRLB_PEER_WGAL_LEAF_VA + 0xA8ULL);
        if (fn_va >= 0x10000ULL && !(fn_va >= H.base && fn_va < H.base + 0x08000000ULL)) {
            u64 blk = fn_va & ~0xFFFULL;
            const volatile u32 *h32 = (const volatile u32 *)blk;
            const volatile u64 *h64 = (const volatile u64 *)blk;
            if (h32[0] == QRLB_PEER_WGAL_MAGIC && h32[1] == 1u && h64[1] == H.base &&
                blk + (u64)h32[6] == fn_va) {
                u64 dp = h64[2];
                if (dp >= 0x10000ULL && (dp & 0xFFFULL) == 0ULL) {
                    const volatile struct qrlb_wgal_peer_view *wg =
                        (const volatile struct qrlb_wgal_peer_view *)dp;
                    if (wg->actual_port > 0u && wg->actual_port <= 65535u) *port_out = wg->actual_port;
                    if (wg->ip_str[0] >= '1' && wg->ip_str[0] <= '9') {
                        u32 k = 0u;
                        while (k < 15u && wg->ip_str[k] != '\0') { ip_out[k] = wg->ip_str[k]; k++; }
                        ip_out[k] = '\0';
                    }
                    if (wg->pin_valid != 0u && wg->pin[0] >= '0' && wg->pin[0] <= '9') {
                        for (u32 k = 0u; k < 6u; k++) pin_out[k] = wg->pin[k];
                        pin_out[6] = '\0';
                    }
                    if (ip_out[0] != '\0') return 1;
                }
            }
        }
    }

    /* Fallback: raw SIOCGIFADDR probe on wlan0 / p2p0 */
    static const char k_ifaces[2][8] = { "wlan0", "p2p0" };
    i64 sfd = qrlb_sc6(QRLB_NR_SOCKET, 2L /* AF_INET */, 2L /* SOCK_DGRAM */, 0L, 0L, 0L, 0L);
    if (sfd < 0) return 0;
    for (u32 i = 0u; i < 2u; i++) {
        u8 ifr[40];
        qrlb_zero(ifr, (u32)sizeof(ifr));
        for (u32 k = 0u; k_ifaces[i][k] != '\0'; k++) ifr[k] = (u8)k_ifaces[i][k];
        if (qrlb_sc6(QRLB_NR_IOCTL, sfd, QRLB_SIOCGIFADDR, (i64)(u64)ifr, 0L, 0L, 0L) == 0) {
            /* sockaddr_in at ifr + 16: sin_addr at ifr + 20..23 */
            u32 pos = 0u;
            for (u32 b = 0u; b < 4u; b++) {
                if (b > 0u) pos = qrlb_app_ch(ip_out, pos, 16u, '.');
                pos = qrlb_app_u32(ip_out, pos, 16u, (u32)ifr[20u + b]);
            }
            (void)qrlb_sc6(QRLB_NR_CLOSE, sfd, 0L, 0L, 0L, 0L, 0L);
            return 1;
        }
    }
    (void)qrlb_sc6(QRLB_NR_CLOSE, sfd, 0L, 0L, 0L, 0L, 0L);
    return 0;
}

static void qrlb_read_rig_info(struct qrlb_rig_info *ri) {
    qrlb_zero(ri, (u32)sizeof(*ri));
    if (H.base < 0x10000ULL) return;
    if (qrlb_prologue_ok(H.base, APPFW_GETTER_SMPTE_TC, G_SMPTE_TC, 5u)) {
        const volatile u32 *tc = (const volatile u32 *)(H.base + APPFW_SMPTE_TC_OFF);
        ri->tc_hh = (u8)(tc[0] % 24u);
        ri->tc_mm = (u8)(tc[1] % 60u);
        ri->tc_ss = (u8)(tc[2] % 60u);
        ri->tc_ff = (u8)(tc[3] % 60u);
    }
    if (qrlb_prologue_ok(H.base, APPFW_GETTER_FOCAL, G_FOCAL, 5u)) {
        u32 f = *(const volatile u32 *)(H.base + APPFW_FOCAL_OFF);
        ri->focal_mm = (f > 5000u) ? (f / 100u) : ((f > 2000u) ? (f / 10u) : f);
        if (ri->focal_mm > 2000u) ri->focal_mm = 0u;
    }
    if (qrlb_prologue_ok(H.base, APPFW_GETTER_APERT, G_APERT, 5u)) {
        u32 a = *(const volatile u32 *)(H.base + APPFW_APERT_OFF);
        u32 ax = (a >= 100u) ? ((a + 5u) / 10u) : a;
        if (ax >= 7u && ax <= 640u) ri->aperture_x10 = ax;
    }
    if (qrlb_prologue_ok(H.base, APPFW_GETTER_SHUT, G_SHUT, 5u)) {
        u32 sn = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF);
        u32 sd = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF + 4ULL);
        if (sn > 0u && sn <= 600u && sd > 0u && sd <= 32000u) {
            ri->shutter_num = sn; ri->shutter_den = sd;
        }
    }
    if (qrlb_prologue_ok(H.base, APPFW_GETTER_ISO, G_ISO, 5u)) {
        static const u32 k_iso[41] = {
            40u, 50u, 64u, 80u, 100u, 125u, 160u, 200u, 250u, 320u,
            400u, 500u, 640u, 800u, 1000u, 1250u, 1600u, 2000u, 2500u, 3200u,
            4000u, 5000u, 6400u, 8000u, 10000u, 12800u, 16000u, 20000u, 25600u, 32000u,
            40000u, 51200u, 64000u, 80000u, 102400u, 128000u, 160000u, 204800u, 256000u, 320000u, 409600u
        };
        u32 idx = *(const volatile u32 *)(H.base + APPFW_ISO_OFF);
        if (idx >= 1u && idx <= 41u) ri->iso = k_iso[idx - 1u];
    }
    if (qrlb_prologue_ok(H.base, APPFW_GETTER_PP, G_PP, 5u)) {
        u32 pp = *(const volatile u32 *)(H.base + APPFW_PP_OFF);
        if (pp <= 32u) ri->pp = pp;
    }
    if (qrlb_prologue_ok(H.base, APPFW_GETTER_LOG, G_LOG, 5u)) {
        ri->log_shoot = (*(const volatile u32 *)(H.base + APPFW_LOG_OFF) != 0u) ? 1u : 0u;
    }
}

static int qrlb_play_confirm_beep(void) {
    if (H.base < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    if (!qrlb_prologue_ok(H.base, APPFW_BEEP_SYNC_FN, G_BEEP_SYNC, 8u)) return 0;
    struct qrlb_ipc_beep_in in;
    in.beep_id = 5u; /* BEEP_ID_RECSTART, 0 NVRAM */
    in.arg1    = 1u;
    in.flag    = 1u;
    in.pad[0] = in.pad[1] = in.pad[2] = 0u;
    u32 out_err = 0u;
    APPFW_FN(qrlb_ipc_beep_fn_t, APPFW_BEEP_SYNC_FN)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

static int qrlb_is_liveview_visible(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0;
    /* Read active screen ID directly from verified Ver. 2.01 ScreenManager top slot */
    u64 p2e8 = *(const volatile u64 *)(sm + 0x2E8ULL);
    u64 p330 = *(const volatile u64 *)(sm + 0x330ULL);
    u32 n348 = *(const volatile u32 *)(sm + 0x348ULL);
    u32 sid = 0x4B7u;
    if (p330 >= 0x10000ULL && n348 > 0u && n348 <= 32u) {
        u64 top = *(const volatile u64 *)(p330 + (u64)(n348 - 1u) * 8ULL);
        if (top >= 0x10000ULL) sid = *(const volatile u32 *)(top + 0x08ULL);
    } else if (p2e8 >= 0x10000ULL) {
        sid = *(const volatile u32 *)(p2e8 + 0x08ULL);
    }
    if (sid < 32u) return ((((QRLB_LCD_SID_MASK | QRLB_EVF_SID_MASK) >> sid) & 1u) != 0u) ? 1 : 0;
    return (sid == 225u || sid == 226u) ? 1 : 0;
}

static int qrlb_blit_bmp_ptr(u64 bmp, const struct qrlb_matrix *m, const char *caption) {
    if (bmp < 0x10000ULL) return 0;
    u64 desc = *(const volatile u64 *)(bmp + 0x08ULL);
    u64 virt = *(const volatile u64 *)(bmp + 0x10ULL);
    if (desc < 0x10000ULL || virt < 0x10000ULL) return 0;
    if (*(const volatile u32 *)(desc + 0x00ULL) != QRLB_LIBOBJ_BMP_MAGIC) return 0;
    u32 w     = *(const volatile u16 *)(desc + 0x08ULL);
    u32 h     = *(const volatile u16 *)(desc + 0x0AULL);
    u32 rowpx = *(const volatile u16 *)(desc + 0x18ULL);
    u32 fmt   = *(const volatile u32 *)(desc + 0x1CULL);
    if (w < 320u || w > 1920u || h < 240u || h > 1280u || rowpx < w || rowpx > 2048u) return 0;
    if (fmt != 1u && fmt != 2u) return 0;
    return (qrlb_render_osd_qr((void *)virt, w, h, rowpx, fmt, m, caption) != 0u) ? 1 : 0;
}

/* Lock-protected direct blit onto Sony's live 640x480 OnBitmap + OffBitmap (0 AP RX caves!) */
__attribute__((noinline))
static int qrlb_present_osd_qr_hw(volatile struct qrlb_data *d,
                                  const struct qrlb_matrix *m, const char *caption) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb < 0x10000ULL) return 0;
    if (!qrlb_prologue_ok(lb, LIBOBJ_GPERM_FINISH, G_OBJ_GPERM, 4u) ||
        !qrlb_prologue_ok(lb, LIBOBJ_LOCK_SWAP,    G_OBJ_LOCK,  4u) ||
        !qrlb_prologue_ok(lb, LIBOBJ_UNLOCK_SWAP,  G_OBJ_UNLOCK, 4u)) {
        return 0;
    }
    u64 fbrm = *(const volatile u64 *)(lb + LIBOBJ_FBRM_PTR);
    if (fbrm < 0x10000ULL) return 0;
    u64 fimpl = *(const volatile u64 *)(fbrm + 0x08ULL);
    if (fimpl < 0x10000ULL) return 0;

    ((grm_lock_t)(lb + LIBOBJ_LOCK_SWAP))();
    (void)((gperm_finish_t)(lb + LIBOBJ_GPERM_FINISH))();

    int drew = 0;
    /* Blit to both OnBitmap (fimpl+0x68) and OffBitmap (fimpl+0x70) for flicker-free visibility */
    u64 on_slot  = *(const volatile u64 *)(fimpl + 0x68ULL);
    u64 off_slot = *(const volatile u64 *)(fimpl + 0x70ULL);
    if (on_slot >= 0x10000ULL) {
        u64 on_bmp = *(const volatile u64 *)(on_slot + 0x00ULL);
        drew |= qrlb_blit_bmp_ptr(on_bmp, m, caption);
    }
    if (off_slot >= 0x10000ULL && off_slot != on_slot) {
        u64 off_bmp = *(const volatile u64 *)(off_slot + 0x00ULL);
        drew |= qrlb_blit_bmp_ptr(off_bmp, m, caption);
    }
    __asm__ volatile("dsb sy" ::: "memory");
    ((grm_lock_t)(lb + LIBOBJ_UNLOCK_SWAP))();
    return drew;
}

__attribute__((noinline))
static int qrlb_spawn_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    pt_create_t p_cr = (pt_create_t)qrlb_safe_dlsym(s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)qrlb_safe_dlsym(s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)qrlb_safe_dlsym(s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)qrlb_safe_dlsym(s_adest);
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL, attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1);
            rc = p_cr(&tid, (const void *)attr, entry, (void *)0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, (const void *)0, entry, (void *)0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)qrlb_safe_dlsym(s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 qrlb_label_make(volatile struct qrlb_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 a = (u64)qrlb_safe_dlsym(s_inst);
    if (!a || a < LIBOBJ_INST) return 2u;
    u64 lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 2u;
    if (!qrlb_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !qrlb_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;
    for (u32 k = 0u; k < QRLB_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + QRLB_LABELS[k].va_a);
        u32 vb = QRLB_LABELS[k].va_b ? *(const volatile u32 *)(H.base + QRLB_LABELS[k].va_b) : 0u;
        if (!(va == QRLB_LABELS[k].exp_a || (va >> 24u) == 1u)) return 4u;
        if (QRLB_LABELS[k].va_b && !(vb == QRLB_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }
    i64 fd = qrlb_sc6(QRLB_NR_OPENAT, QRLB_AT_FDCWD, (i64)(u64)s_pm, QRLB_O_RDWR, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 code = 1u;
    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    for (u32 k = 0u; k < QRLB_NLABELS && code == 1u; k++) {
        int id = mk((void *)table, QRLB_LABELS[k].text, (void *)&d->rec_labels[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (qrlb_sc6(QRLB_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + QRLB_LABELS[k].va_a), 0L, 0L) != 4) {
            code = 5u; break;
        }
        if (QRLB_LABELS[k].va_b &&
            qrlb_sc6(QRLB_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + QRLB_LABELS[k].va_b), 0L, 0L) != 4) {
            code = 5u; break;
        }
    }
    (void)qrlb_sc6(QRLB_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return code;
}

static void qrlb_ensure_labels(volatile struct qrlb_data *d) {
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 1u) return;
    u32 exp = 0u;
    if (__atomic_compare_exchange_n(&d->label, &exp, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = qrlb_label_make(d);
        __atomic_store_n(&d->label, (res == 1u) ? 1u : res, __ATOMIC_RELEASE);
    }
}
#else
/* Host / QEMU unit test bindings (implemented in test_qr_labs_v1.c) */
extern struct qrlb_hdr  g_qrlb_hdr;
extern struct qrlb_data g_qrlb_data;
extern void qrlb_host_sleep_ms(u32 ms);
extern u32  qrlb_host_mono_ms(void);
extern u64  qrlb_host_realtime_ms(void);
extern struct qrlb_scratch *qrlb_host_alloc_scratch(volatile struct qrlb_data *d);
extern void qrlb_host_free_scratch(volatile struct qrlb_data *d, struct qrlb_scratch *sc);
extern int  qrlb_host_capture_luma(volatile struct qrlb_data *d, u8 out_luma[QRLB_LUMA_BYTES]);
extern int  qrlb_host_peer_slate_write(u32 roll, u32 scene, u32 take);
extern int  qrlb_host_peer_slate_read(u32 *roll, u32 *scene, u32 *take);
extern int  qrlb_host_probe_wifi(char ip_out[16], u32 *port_out, char pin_out[8]);
extern void qrlb_host_read_rig_info(struct qrlb_rig_info *ri);
extern int  qrlb_host_play_beep(void);
extern int  qrlb_host_is_liveview(void);
extern int  qrlb_host_present_osd_qr(volatile struct qrlb_data *d, const struct qrlb_matrix *m, const char *cap);
extern void qrlb_host_request_redraw(volatile struct qrlb_data *d);
extern int  qrlb_host_spawn_worker(void);
extern void qrlb_host_post_toast(volatile struct qrlb_data *d, u32 prio, u32 accent, const char *msg);

#define H g_qrlb_hdr
static inline volatile struct qrlb_data *D(void) { return &g_qrlb_data; }
static inline void qrlb_sleep_ms(u32 ms) { qrlb_host_sleep_ms(ms); }
static inline u32  qrlb_mono_ms(void) { return qrlb_host_mono_ms(); }
static inline u64  qrlb_realtime_ms(void) { return qrlb_host_realtime_ms(); }
static inline struct qrlb_scratch *qrlb_alloc_scratch(volatile struct qrlb_data *d) { return qrlb_host_alloc_scratch(d); }
static inline void qrlb_free_scratch(volatile struct qrlb_data *d, struct qrlb_scratch *sc) { qrlb_host_free_scratch(d, sc); }
static inline int  qrlb_capture_luma_hw(volatile struct qrlb_data *d, u8 out[QRLB_LUMA_BYTES]) { return qrlb_host_capture_luma(d, out); }
static inline int  qrlb_peer_slate_write(u32 r, u32 s, u32 t) { return qrlb_host_peer_slate_write(r, s, t); }
static inline int  qrlb_peer_slate_read(u32 *r, u32 *s, u32 *t) { return qrlb_host_peer_slate_read(r, s, t); }
static inline int  qrlb_probe_wifi_gallery(char ip[16], u32 *port, char pin[8]) { return qrlb_host_probe_wifi(ip, port, pin); }
static inline void qrlb_read_rig_info(struct qrlb_rig_info *ri) { qrlb_host_read_rig_info(ri); }
static inline int  qrlb_play_confirm_beep(void) { return qrlb_host_play_beep(); }
static inline int  qrlb_is_liveview_visible(void) { return qrlb_host_is_liveview(); }
static inline int  qrlb_present_osd_qr_hw(volatile struct qrlb_data *d, const struct qrlb_matrix *m, const char *c) { return qrlb_host_present_osd_qr(d, m, c); }
static inline void qrlb_request_redraw(volatile struct qrlb_data *d) { qrlb_host_request_redraw(d); }
static inline int  qrlb_spawn_worker(void) { return qrlb_host_spawn_worker(); }
static inline void qrlb_post_toast(volatile struct qrlb_data *d, u32 p, u32 a, const char *m) { qrlb_host_post_toast(d, p, a, m); }
static inline void qrlb_ensure_labels(volatile struct qrlb_data *d) { d->label = 1u; }
static inline volatile struct natv_bus *qrlb_natv_bus(void) {
    return natv_discover_bus(0ULL);
}
#endif /* HOST_TEST */

/* =========================================================================
 * Core QR Labs Mode Handlers (Scan, Show Wi-Fi/Slate/Rig, Loopback Self-Test)
 * ========================================================================= */
static void qrlb_publish_peer(volatile struct qrlb_data *d, u32 mode) {
    d->peer.magic          = QRLB_MAGIC;
    d->peer.version        = QRLB_VERSION;
    d->peer.mode           = mode;
    d->peer.qr_visible     = d->qr_visible;
    d->peer.scans_ok       = d->scans_ok;
    d->peer.rs_corrections = d->rs_fixed_total;
    d->peer.tc_offset_ms   = d->tc_offset_ms;
    d->peer.roll           = d->roll;
    d->peer.scene          = d->scene;
    d->peer.take           = d->take;
    d->peer.loopback_ok    = d->loopback_ok;
    for (u32 i = 0u; i < 16u; i++) d->peer.preset[i] = d->preset[i];
    __atomic_store_n(&d->peer.seq, d->peer.seq + 1u, __ATOMIC_RELEASE);
}

static int qrlb_str_eq_vol(const volatile char *a, const char *b) {
    for (u32 i = 0u; i < 55u; i++) {
        if (a[i] != b[i]) return 0;
        if (a[i] == '\0') return 1;
    }
    return 1;
}

static void qrlb_apply_decoded_payload(volatile struct qrlb_data *d,
                                       const struct qrlb_decode_result *res) {
    u32 now = qrlb_mono_ms();
    if (qrlb_str_eq_vol(d->last_qr, res->payload) && (now - d->last_scan_ms) < 2500u) {
        return; /* Debounce identical QR held in front of lens */
    }
    for (u32 i = 0u; i <= res->payload_len && i < 55u; i++) d->last_qr[i] = res->payload[i];
    d->last_qr[55] = '\0';
    d->last_scan_ms = now;
    d->scans_ok++;
    d->rs_fixed_total += res->rs_errors_fixed;

    struct qrlb_parsed_cmd cmd;
    int is_cmd = qrlb_parse_command(res->payload, &cmd);
    char toast[48];
    u32 tp = 0u;

    if (is_cmd) {
        tp = qrlb_app_str(toast, tp, sizeof(toast), "QR SYNCED");
        if (cmd.flags & QRLB_CMD_HAS_SLATE) {
            d->roll  = cmd.roll;
            d->scene = cmd.scene;
            d->take  = cmd.take;
            if (qrlb_peer_slate_write(cmd.roll, cmd.scene, cmd.take)) d->slate_pushed++;
            tp = qrlb_app_str(toast, tp, sizeof(toast), " | R");
            tp = qrlb_app_u2(toast, tp, sizeof(toast), cmd.roll);
            tp = qrlb_app_str(toast, tp, sizeof(toast), " S");
            tp = qrlb_app_u2(toast, tp, sizeof(toast), cmd.scene);
            tp = qrlb_app_str(toast, tp, sizeof(toast), " T");
            tp = qrlb_app_u2(toast, tp, sizeof(toast), cmd.take);
        }
        if (cmd.flags & QRLB_CMD_HAS_TC) {
            u64 cam_ms = qrlb_realtime_ms();
            i64 diff   = (i64)cmd.epoch_ms - (i64)cam_ms;
            if (diff > 2000000000LL)  diff = 2000000000LL;
            if (diff < -2000000000LL) diff = -2000000000LL;
            d->synced_epoch_ms = cmd.epoch_ms;
            d->tc_offset_ms    = (i32)diff;
            tp = qrlb_app_str(toast, tp, sizeof(toast), " | ");
            i32 abs_ms = (d->tc_offset_ms < 0) ? (-d->tc_offset_ms) : d->tc_offset_ms;
            tp = qrlb_app_ch(toast, tp, sizeof(toast), (d->tc_offset_ms < 0) ? '-' : '+');
            tp = qrlb_app_u32(toast, tp, sizeof(toast), (u32)((abs_ms > 9999) ? 9999 : abs_ms));
            tp = qrlb_app_str(toast, tp, sizeof(toast), "MS");
        }
        if (cmd.flags & QRLB_CMD_HAS_PRESET) {
            for (u32 i = 0u; i < 16u; i++) d->preset[i] = cmd.preset[i];
            tp = qrlb_app_str(toast, tp, sizeof(toast), " | ");
            tp = qrlb_app_str(toast, tp, sizeof(toast), cmd.preset);
        }
    } else {
        tp = qrlb_app_str(toast, tp, sizeof(toast), "QR READ | ");
        tp = qrlb_app_str(toast, tp, sizeof(toast), res->payload);
    }
    (void)tp;
    if (qrlb_play_confirm_beep()) d->beep_ok++;
    qrlb_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, toast);
}

static int qrlb_build_show_payload(volatile struct qrlb_data *d, u32 mode,
                                   char qr_txt[64], char cap[40]) {
    qr_txt[0] = '\0'; cap[0] = '\0';
    u32 qp = 0u, cp = 0u;

    if (mode == QRLB_MODE_SHOW_WIFI) {
        char ip[16], pin[8];
        u32 port = 8088u;
        int ok = qrlb_probe_wifi_gallery(ip, &port, pin);
        if (!ok || ip[0] == '\0') {
            qp = qrlb_app_str(qr_txt, qp, 64u, "http://192.168.122.1:8088/");
            cp = qrlb_app_str(cap, cp, 40u, "WIFI GALLERY :8088");
        } else {
            qp = qrlb_app_str(qr_txt, qp, 64u, "http://");
            qp = qrlb_app_str(qr_txt, qp, 64u, ip);
            qp = qrlb_app_ch(qr_txt, qp, 64u, ':');
            qp = qrlb_app_u32(qr_txt, qp, 64u, port);
            qp = qrlb_app_ch(qr_txt, qp, 64u, '/');
            if (pin[0] != '\0') {
                qp = qrlb_app_str(qr_txt, qp, 64u, "?pin=");
                qp = qrlb_app_str(qr_txt, qp, 64u, pin);
            }
            cp = qrlb_app_str(cap, cp, 40u, ip);
            if (pin[0] != '\0') {
                cp = qrlb_app_str(cap, cp, 40u, " PIN ");
                cp = qrlb_app_str(cap, cp, 40u, pin);
            }
        }
    } else if (mode == QRLB_MODE_SHOW_SLATE) {
        u32 r = (d->roll  >= 1u) ? d->roll  : 1u;
        u32 s = (d->scene >= 1u) ? d->scene : 1u;
        u32 t = (d->take  >= 1u) ? d->take  : 1u;
        (void)qrlb_peer_slate_read(&r, &s, &t);
        struct qrlb_rig_info ri;
        qrlb_read_rig_info(&ri);
        qp = qrlb_app_str(qr_txt, qp, 64u, "!S");
        qp = qrlb_app_u2(qr_txt, qp, 64u, r);
        qp = qrlb_app_ch(qr_txt, qp, 64u, '/');
        qp = qrlb_app_u2(qr_txt, qp, 64u, s);
        qp = qrlb_app_ch(qr_txt, qp, 64u, '/');
        qp = qrlb_app_u2(qr_txt, qp, 64u, t);
        qp = qrlb_app_str(qr_txt, qp, 64u, " TC");
        qp = qrlb_app_u2(qr_txt, qp, 64u, ri.tc_hh);
        qp = qrlb_app_ch(qr_txt, qp, 64u, ':');
        qp = qrlb_app_u2(qr_txt, qp, 64u, ri.tc_mm);
        qp = qrlb_app_ch(qr_txt, qp, 64u, ':');
        qp = qrlb_app_u2(qr_txt, qp, 64u, ri.tc_ss);
        qp = qrlb_app_ch(qr_txt, qp, 64u, ':');
        qp = qrlb_app_u2(qr_txt, qp, 64u, ri.tc_ff);

        cp = qrlb_app_str(cap, cp, 40u, "SLATE R");
        cp = qrlb_app_u2(cap, cp, 40u, r);
        cp = qrlb_app_str(cap, cp, 40u, " S");
        cp = qrlb_app_u2(cap, cp, 40u, s);
        cp = qrlb_app_str(cap, cp, 40u, " T");
        cp = qrlb_app_u2(cap, cp, 40u, t);
    } else if (mode == QRLB_MODE_SHOW_RIG) {
        struct qrlb_rig_info ri;
        qrlb_read_rig_info(&ri);
        qp = qrlb_app_str(qr_txt, qp, 64u, "A7CII V2.01 ");
        if (ri.focal_mm > 0u) {
            qp = qrlb_app_u32(qr_txt, qp, 64u, ri.focal_mm);
            qp = qrlb_app_str(qr_txt, qp, 64u, "MM ");
        }
        if (ri.aperture_x10 > 0u) {
            qp = qrlb_app_ch(qr_txt, qp, 64u, 'F');
            qp = qrlb_app_u32(qr_txt, qp, 64u, ri.aperture_x10 / 10u);
            qp = qrlb_app_ch(qr_txt, qp, 64u, '.');
            qp = qrlb_app_u32(qr_txt, qp, 64u, ri.aperture_x10 % 10u);
            qp = qrlb_app_ch(qr_txt, qp, 64u, ' ');
        }
        if (ri.shutter_den > 0u) {
            qp = qrlb_app_u32(qr_txt, qp, 64u, ri.shutter_num);
            qp = qrlb_app_ch(qr_txt, qp, 64u, '/');
            qp = qrlb_app_u32(qr_txt, qp, 64u, ri.shutter_den);
            qp = qrlb_app_ch(qr_txt, qp, 64u, ' ');
        }
        if (ri.iso > 0u) {
            qp = qrlb_app_str(qr_txt, qp, 64u, "ISO");
            qp = qrlb_app_u32(qr_txt, qp, 64u, ri.iso);
        } else {
            qp = qrlb_app_str(qr_txt, qp, 64u, "ISO-AUTO");
        }
        if (ri.log_shoot) qp = qrlb_app_str(qr_txt, qp, 64u, " LOG");
        cp = qrlb_app_str(cap, cp, 40u, "A7C II V2.01 RIG CARD");
    } else {
        return 0;
    }
    (void)qp; (void)cp;
    return (qr_txt[0] != '\0') ? 1 : 0;
}

/* =========================================================================
 * Wave 41 NATV Interactive QR Card Cycler & Scanner Reticle Helpers
 * ========================================================================= */
static u32 qrlb_app_u64(char *dst, u32 pos, u32 cap, u64 v) {
    char tmp[24];
    u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10ULL)); v /= 10ULL; } while (v != 0ULL && n < 24u);
    while (n > 0u) pos = qrlb_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

__attribute__((noinline))
static void qrlb_natv_clear_all(volatile struct qrlb_data *d) {
    volatile struct natv_bus *bus = qrlb_natv_bus();
    if (bus) {
        (void)natv_clear_card(bus, NATV_SRC_QR_LABS);
        (void)natv_clear_pill(bus, NATV_SRC_QR_LABS);
    }
    if (d) {
        d->qr_visible = 0u;
        d->scan_confidence = 0u;
        qrlb_request_redraw(d);
    }
}

static u32 qrlb_mode_to_card_idx(u32 mode) {
    if (mode == QRLB_MODE_SHOW_SLATE) return 1u;
    if (mode == QRLB_MODE_SHOW_WIFI)  return 2u;
    if (mode == QRLB_MODE_SHOW_RIG)   return 3u;
    return 0u;
}

static int qrlb_build_cycle_card(volatile struct qrlb_data *d, u32 card_idx,
                                 char qr_txt[64], char title[NATV_TITLE_CAP],
                                 char line1[NATV_LINE_CAP], char line2[NATV_LINE_CAP],
                                 char line3[NATV_LINE_CAP]) {
    qr_txt[0] = '\0'; title[0] = '\0'; line1[0] = '\0'; line2[0] = '\0'; line3[0] = '\0';
    char cap[40];
    cap[0] = '\0';
    u32 cidx = card_idx & 3u;

    if (cidx == 0u) {
        /* Card 1/4: Timecode Sync QR */
        struct qrlb_rig_info ri;
        qrlb_read_rig_info(&ri);
        u64 now_ms = qrlb_realtime_ms();
        u32 qp = qrlb_app_str(qr_txt, 0u, 64u, "!T");
        (void)qrlb_app_u64(qr_txt, qp, 64u, (now_ms > 0ULL) ? now_ms : 1735123456789ULL);
        natv_copy_str(title, NATV_TITLE_CAP, "QR CARD * TIMECODE");
        u32 p1 = qrlb_app_str(line1, 0u, NATV_LINE_CAP, "TC ");
        p1 = qrlb_app_u2(line1, p1, NATV_LINE_CAP, ri.tc_hh);
        p1 = qrlb_app_ch(line1, p1, NATV_LINE_CAP, ':');
        p1 = qrlb_app_u2(line1, p1, NATV_LINE_CAP, ri.tc_mm);
        p1 = qrlb_app_ch(line1, p1, NATV_LINE_CAP, ':');
        p1 = qrlb_app_u2(line1, p1, NATV_LINE_CAP, ri.tc_ss);
        p1 = qrlb_app_ch(line1, p1, NATV_LINE_CAP, ':');
        (void)qrlb_app_u2(line1, p1, NATV_LINE_CAP, ri.tc_ff);
        natv_copy_str(line2, NATV_LINE_CAP, qr_txt);
        natv_copy_str(line3, NATV_LINE_CAP, "CARD 1/4 * SUB-FRAME SYNC");
        return 1;
    }
    if (cidx == 1u) {
        /* Card 2/4: Slate QR */
        if (!qrlb_build_show_payload(d, QRLB_MODE_SHOW_SLATE, qr_txt, cap)) return 0;
        natv_copy_str(title, NATV_TITLE_CAP, "QR CARD * SLATE");
        natv_copy_str(line1, NATV_LINE_CAP, cap);
        natv_copy_str(line2, NATV_LINE_CAP, qr_txt);
        natv_copy_str(line3, NATV_LINE_CAP, "CARD 2/4 * CREW SLATE");
        return 1;
    }
    if (cidx == 2u) {
        /* Card 3/4: Wi-Fi Gallery QR */
        if (!qrlb_build_show_payload(d, QRLB_MODE_SHOW_WIFI, qr_txt, cap)) return 0;
        natv_copy_str(title, NATV_TITLE_CAP, "QR CARD * WIFI");
        natv_copy_str(line1, NATV_LINE_CAP, cap);
        natv_copy_str(line2, NATV_LINE_CAP, qr_txt);
        natv_copy_str(line3, NATV_LINE_CAP, "CARD 3/4 * WIFI GALLERY");
        return 1;
    }
    /* Card 4/4: Recipe / Rig Card QR */
    if (!qrlb_build_show_payload(d, QRLB_MODE_SHOW_RIG, qr_txt, cap)) return 0;
    natv_copy_str(title, NATV_TITLE_CAP, "QR CARD * RECIPE");
    natv_copy_str(line1, NATV_LINE_CAP, qr_txt);
    if (d->preset[0] != '\0') {
        char pbuf[16];
        for (u32 i = 0u; i < 15u && d->preset[i] != '\0'; i++) pbuf[i] = d->preset[i];
        pbuf[15] = '\0';
        u32 plen = 0u; while (plen < 15u && d->preset[plen] != '\0') plen++;
        pbuf[plen] = '\0';
        u32 p2 = qrlb_app_str(line2, 0u, NATV_LINE_CAP, "RECIPE * ");
        (void)qrlb_app_str(line2, p2, NATV_LINE_CAP, pbuf);
    } else {
        natv_copy_str(line2, NATV_LINE_CAP, cap);
    }
    natv_copy_str(line3, NATV_LINE_CAP, "CARD 4/4 * CAMERA RECIPE");
    return 1;
}

__attribute__((noinline))
static int qrlb_natv_publish_qr_card(volatile struct qrlb_data *d, u32 card_idx,
                                     const struct qrlb_matrix *m,
                                     const char *title, const char *l1,
                                     const char *l2, const char *l3) {
    volatile struct natv_bus *bus = qrlb_natv_bus();
    if (!bus || !m || m->dim == 0u || m->dim > NATV_QR_MAX_DIM) return 0;

    struct natv_card c;
    natv_zero_card(&c);
    c.src_id   = NATV_SRC_QR_LABS;
    c.kind     = NATV_KIND_CARD_QR;
    c.accent   = NATV_ACCENT_CYAN;
    c.flags    = NATV_F_DISMISS_MENU | NATV_F_CAPTURE_LR |
                 NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
    c.ttl_ms   = 0u;
    c.prog_cur = (card_idx & 3u) + 1u;
    c.prog_max = 4u;
    c.qr_dim   = m->dim;

    natv_copy_str(c.title, NATV_TITLE_CAP, title);
    natv_copy_str(c.line1, NATV_LINE_CAP,  l1);
    natv_copy_str(c.line2, NATV_LINE_CAP,  l2);
    natv_copy_str(c.line3, NATV_LINE_CAP,  l3);
    natv_copy_str(c.hints, NATV_HINTS_CAP, "[L/R] CYCLE CARD  [MENU] HIDE");

    for (u32 y = 0u; y < (u32)m->dim; y++) {
        for (u32 x = 0u; x < (u32)m->dim; x++) {
            natv_qr_set_bit(c.qr_bits, m->dim, x, y, (m->mod[y * m->dim + x] != 0u) ? 1 : 0);
        }
    }
    if (natv_publish_card(bus, &c) != 0u) {
        if (d) d->natv_publishes++;
        qrlb_request_redraw(d);
        return 1;
    }
    return 0;
}

static u32 qrlb_luma_center_confidence(const u8 luma[QRLB_LUMA_BYTES]) {
    u32 lo = 255u, hi = 0u, edges = 0u, samples = 0u;
    for (u32 y = 26u; y < 154u; y += 4u) {
        const u8 *row = luma + y * QRLB_LUMA_W;
        for (u32 x = 96u; x < 224u; x += 4u) {
            u32 v = row[x];
            if (v < lo) lo = v;
            if (v > hi) hi = v;
            if (x > 96u) {
                i32 dv = (i32)v - (i32)row[x - 4u];
                if (dv < 0) dv = -dv;
                if (dv >= 48) edges++;
            }
            samples++;
        }
    }
    u32 span = (hi > lo) ? (hi - lo) : 0u;
    u32 c_span = (span * 45u) / 255u;
    u32 c_edge = (samples > 0u) ? ((edges * 160u) / samples) : 0u;
    if (c_edge > 40u) c_edge = 40u;
    u32 total = c_span + c_edge;
    return (total > 85u) ? 85u : total;
}

__attribute__((noinline))
static int qrlb_natv_publish_scanner(volatile struct qrlb_data *d, u32 confidence, int locked) {
    volatile struct natv_bus *bus = qrlb_natv_bus();
    if (!bus || !d) return 0;

    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_QR_LABS;
    c.kind      = NATV_KIND_RETICLE_METER;
    c.accent    = locked ? NATV_ACCENT_TEAL : NATV_ACCENT_CYAN;
    c.flags     = NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC;
    c.ttl_ms    = 0u;
    c.meter_l   = (confidence <= 100u) ? confidence : 100u;
    c.meter_aux = 60u;
    c.prog_cur  = d->scans_ok;
    c.prog_max  = 0u;

    natv_copy_str(c.title, NATV_TITLE_CAP, "QR SCANNER * CENTER CODE");
    if (d->last_qr[0] != '\0') {
        char lq[NATV_LINE_CAP];
        u32 k = 0u;
        while (k + 1u < NATV_LINE_CAP && d->last_qr[k] != '\0') { lq[k] = d->last_qr[k]; k++; }
        lq[k] = '\0';
        natv_copy_str(c.line1, NATV_LINE_CAP, lq);
    } else {
        natv_copy_str(c.line1, NATV_LINE_CAP, "AIM AT TIMECODE OR SLATE QR");
    }
    u32 p2 = qrlb_app_str(c.line2, 0u, NATV_LINE_CAP, "SCANS ");
    p2 = qrlb_app_u32(c.line2, p2, NATV_LINE_CAP, d->scans_ok);
    p2 = qrlb_app_str(c.line2, p2, NATV_LINE_CAP, " * RS FIX ");
    (void)qrlb_app_u32(c.line2, p2, NATV_LINE_CAP, d->rs_fixed_total);
    natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] EXIT SCAN");

    if (natv_publish_card(bus, &c) != 0u) {
        d->natv_publishes++;
        qrlb_request_redraw(d);
        return 1;
    }
    return 0;
}

static int qrlb_run_loopback_selftest(volatile struct qrlb_data *d, struct qrlb_scratch *sc) {
    static const char s_test[] = "!T1735123456789!S02/07/03!CCINE";
    u32 tlen = qrlb_strlen(s_test);
    if (!qrlb_encode_text(s_test, tlen, &sc->active_qr)) return 0;

    /* Render into 320x180 synthetic luma frame (scale 5 -> 125x125 px) with realistic contrast */
    qrlb_render_matrix_to_luma(&sc->active_qr, sc->luma, QRLB_LUMA_W, QRLB_LUMA_H, 5u, 28u, 226u);
    /* Inject simulated camera sensor noise inside a data module to verify GF(256) RS recovery! */
    u32 ox = (QRLB_LUMA_W - (u32)sc->active_qr.dim * 5u) / 2u;
    u32 oy = (QRLB_LUMA_H - (u32)sc->active_qr.dim * 5u) / 2u;
    for (u32 dy = 0u; dy < 5u; dy++) {
        for (u32 dx = 0u; dx < 5u; dx++) {
            u32 idx = (oy + 12u * 5u + dy) * QRLB_LUMA_W + (ox + 14u * 5u + dx);
            sc->luma[idx] = (sc->luma[idx] < 128u) ? 226u : 28u;
        }
    }

    if (!qrlb_scan_luma_frame(sc->luma, QRLB_LUMA_W, QRLB_LUMA_H, sc->bin, &sc->dec)) return 0;
    if (!sc->dec.ok || sc->dec.payload_len != tlen) return 0;
    for (u32 i = 0u; i < tlen; i++) {
        if (sc->dec.payload[i] != s_test[i]) return 0;
    }

    struct qrlb_parsed_cmd cmd;
    if (!qrlb_parse_command(sc->dec.payload, &cmd)) return 0;
    if ((cmd.flags & (QRLB_CMD_HAS_TC | QRLB_CMD_HAS_SLATE | QRLB_CMD_HAS_PRESET)) !=
        (QRLB_CMD_HAS_TC | QRLB_CMD_HAS_SLATE | QRLB_CMD_HAS_PRESET)) return 0;
    if (cmd.epoch_ms != 1735123456789ULL || cmd.roll != 2u || cmd.scene != 7u || cmd.take != 3u) return 0;
    if (cmd.preset[0] != 'C' || cmd.preset[1] != 'I' || cmd.preset[2] != 'N' || cmd.preset[3] != 'E') return 0;

    d->rs_fixed_total += sc->dec.rs_errors_fixed;
    d->loopback_ok++;
    qrlb_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, "QR LABS | LOOPBACK OK");
    return 1;
}

/* =========================================================================
 * Worker Main Loop (Pinned in .text.6worker, clean teardown on Off / L38!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), noinline, used))
#else
__attribute__((used, noinline))
#endif
void *qrlb_worker_main(void *arg) {
    (void)arg;
    volatile struct qrlb_data *d = D();
    if (!d) return (void *)0;

    __atomic_store_n(&d->worker_state, QRLB_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->worker_spawns++;

    struct qrlb_scratch *sc = qrlb_alloc_scratch(d);
    if (!sc) {
        d->err = QRLB_ERR_MMAP;
        __atomic_store_n(&d->worker_state, QRLB_WORKER_STOPPED, __ATOMIC_RELEASE);
        d->worker_exits++;
        return (void *)0;
    }
    qrlb_zero(sc, (u32)sizeof(*sc));

    u32 qr_encoded_mode = QRLB_MODE_OFF;
    u32 show_tick       = 0u;
    u32 card_idx        = 0u;
    int force_card      = 0;

    {
        volatile struct natv_bus *nb = qrlb_natv_bus();
        d->natv_action_seq = nb ? __atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE) : 0u;
    }

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 mode = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        u32 rseq = __atomic_load_n(&d->req_seq,  __ATOMIC_ACQUIRE);
        if (mode == QRLB_MODE_OFF) break;

        if (rseq != d->req_seen) {
            d->req_seen     = rseq;
            d->active_mode  = mode;
            d->err          = QRLB_ERR_NONE;
            qr_encoded_mode = QRLB_MODE_OFF;
            show_tick       = 0u;
            card_idx        = qrlb_mode_to_card_idx(mode);
            d->natv_card_idx = card_idx;
            force_card      = 1;

            if (mode == QRLB_MODE_SELFTEST) {
                qrlb_natv_clear_all(d);
                if (!qrlb_run_loopback_selftest(d, sc)) {
                    d->err = QRLB_ERR_SELFTEST;
                    qrlb_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "QR LABS | LOOPBACK FAIL");
                }
                qrlb_publish_peer(d, QRLB_MODE_OFF);
                __atomic_store_n(&d->req_mode, QRLB_MODE_OFF, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode,  QRLB_MODE_OFF, __ATOMIC_RELEASE);
                break;
            }
            if (mode == QRLB_MODE_SCAN) {
                (void)qrlb_natv_publish_scanner(d, 0u, 0);
            }
        }

        /* Poll NATV hardware key mailbox */
        {
            volatile struct natv_bus *nb = qrlb_natv_bus();
            if (nb) {
                natv_u32 aseq = d->natv_action_seq;
                natv_u32 akey = natv_poll_action(nb, NATV_SRC_QR_LABS, &aseq);
                d->natv_action_seq = aseq;
                if (akey == NATV_KEY_MENU) {
                    qrlb_natv_clear_all(d);
                    __atomic_store_n(&d->req_mode, QRLB_MODE_OFF, __ATOMIC_RELEASE);
                    __atomic_store_n(&d->ui_mode,  QRLB_MODE_OFF, __ATOMIC_RELEASE);
                    break;
                }
                if (mode != QRLB_MODE_SCAN) {
                    if (akey == NATV_KEY_RIGHT) {
                        card_idx = (card_idx + 1u) & 3u;
                        d->natv_card_idx = card_idx;
                        force_card = 1;
                    } else if (akey == NATV_KEY_LEFT) {
                        card_idx = (card_idx + 3u) & 3u;
                        d->natv_card_idx = card_idx;
                        force_card = 1;
                    }
                }
            }
        }

        if (mode == QRLB_MODE_SCAN) {
            d->qr_visible = 0u;
            u32 conf = 0u;
            int locked = 0;
            if (qrlb_capture_luma_hw(d, sc->luma)) {
                d->frames_scanned++;
                conf = qrlb_luma_center_confidence(sc->luma);
                if (qrlb_scan_luma_frame(sc->luma, QRLB_LUMA_W, QRLB_LUMA_H, sc->bin, &sc->dec)) {
                    qrlb_apply_decoded_payload(d, &sc->dec);
                    conf = 100u;
                    locked = 1;
                }
            }
            d->scan_confidence = conf;
            (void)qrlb_natv_publish_scanner(d, conf, locked);
            qrlb_publish_peer(d, mode);
            qrlb_sleep_ms(120u);
        } else if (mode == QRLB_MODE_SHOW_WIFI || mode == QRLB_MODE_SHOW_SLATE || mode == QRLB_MODE_SHOW_RIG) {
            volatile struct natv_bus *nb = qrlb_natv_bus();
            if (nb) {
                /* Native NATV CARD_QR mode with [L/R] live card cycler (Timecode/Slate/Wi-Fi/Recipe)! */
                if (force_card || qr_encoded_mode != mode || (show_tick % 10u) == 0u) {
                    char title[NATV_TITLE_CAP], l1[NATV_LINE_CAP], l2[NATV_LINE_CAP], l3[NATV_LINE_CAP];
                    if (qrlb_build_cycle_card(d, card_idx, sc->qr_text, title, l1, l2, l3)) {
                        if (qrlb_encode_text(sc->qr_text, qrlb_strlen(sc->qr_text), &sc->active_qr)) {
                            qr_encoded_mode = mode;
                            if (qrlb_natv_publish_qr_card(d, card_idx, &sc->active_qr, title, l1, l2, l3)) {
                                d->osd_draws++;
                                d->qr_visible = 1u;
                            }
                        }
                    }
                    force_card = 0;
                }
            } else {
                /* Direct-OSD fallback when menu_icons_ux NATV bus is not loaded */
                if (qr_encoded_mode != mode || (show_tick % 10u) == 0u) {
                    if (qrlb_build_show_payload(d, mode, sc->qr_text, sc->caption)) {
                        if (qrlb_encode_text(sc->qr_text, qrlb_strlen(sc->qr_text), &sc->active_qr)) {
                            qr_encoded_mode = mode;
                        }
                    }
                }
                if (qr_encoded_mode == mode && qrlb_is_liveview_visible()) {
                    if (qrlb_present_osd_qr_hw(d, &sc->active_qr, sc->caption)) {
                        d->osd_draws++;
                        d->qr_visible = 1u;
                    }
                } else {
                    d->qr_visible = 0u;
                }
            }
            show_tick++;
            qrlb_publish_peer(d, mode);
            qrlb_sleep_ms(120u);
        } else {
            break;
        }
    }

    u32 was_vis = d->qr_visible;
    qrlb_natv_clear_all(d);
    d->active_mode = QRLB_MODE_OFF;
    qrlb_publish_peer(d, QRLB_MODE_OFF);
    if (was_vis) qrlb_request_redraw(d);
    qrlb_free_scratch(d, sc);
    __atomic_store_n(&d->worker_state, QRLB_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

/* =========================================================================
 * Level 37 Menu Callbacks (Exact Ver. 2.01 ABI + Lock-Free qrlb_get()!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), noinline, used))
#else
__attribute__((used, noinline))
#endif
u32 qrlb_avail(void) {
    volatile struct qrlb_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        qrlb_ensure_labels(d);
    }
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% Lock-Free: 0 svc, 0 bl, 0 blr! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), noinline, used))
#else
__attribute__((used, noinline))
#endif
u32 qrlb_get(void) {
    volatile struct qrlb_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= QRLB_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < QRLB_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), noinline, used))
#else
__attribute__((used, noinline))
#endif
u32 qrlb_set(u32 idx) {
    volatile struct qrlb_data *d = D();
    if (d && idx < QRLB_NROWS) {
        __atomic_store_n(&d->staged, idx + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), noinline, used))
#else
__attribute__((used, noinline))
#endif
u32 qrlb_commit(u32 alias) {
    volatile struct qrlb_data *d = D();
    if (!d) return 0u;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        qrlb_ensure_labels(d);
    }
    u32 st  = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = QRLB_NROWS;
    for (u32 k = 0u; k < QRLB_NROWS; k++) {
        if (QRLB_ALIASES[k] == alias) { row = k; break; }
    }
    if (row >= QRLB_NROWS && st >= 1u && st <= QRLB_NROWS) {
        row = st - 1u;
    }
    if (row >= QRLB_NROWS) return 0u;

    d->commits++;
    d->last = QRLB_ALIASES[row];
    __atomic_store_n(&d->ui_mode,  row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_seq,  d->req_seq + 1u, __ATOMIC_RELEASE);

    if (row == QRLB_MODE_OFF) {
        qrlb_natv_clear_all(d);
        qrlb_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "QR LABS | OFF");
        return 1u;
    }
    if (row == QRLB_MODE_SCAN) {
        qrlb_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, "QR SCANNER ARMED | AIM AT QR");
    }

    u32 ws = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (ws == QRLB_WORKER_STOPPED) {
        u32 exp = QRLB_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &exp, QRLB_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u || !qrlb_spawn_worker()) {
                __atomic_store_n(&d->worker_state, QRLB_WORKER_STOPPED, __ATOMIC_RELEASE);
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) d->err = QRLB_ERR_PTHREAD;
            }
        }
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), noinline, used))
#else
__attribute__((used, noinline))
#endif
u32 qrlb_cond(void) {
    volatile struct qrlb_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        qrlb_ensure_labels(d);
    }
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean L38 Put-Back hook invoked by reclaim_pb_loader at H+0x34 BEFORE unmapping pb_block! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), noinline, used))
#else
__attribute__((used, noinline))
#endif
void qrlb_putback(void) {
    volatile struct qrlb_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, QRLB_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  QRLB_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u,            __ATOMIC_RELEASE);
    for (u32 step = 0u; step < 40u; step++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == QRLB_WORKER_STOPPED) {
            break;
        }
        qrlb_sleep_ms(10u);
    }
    qrlb_natv_clear_all(d);
}
