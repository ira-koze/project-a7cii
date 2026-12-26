/*
 * usb_audio_mic_block.c -- Wave 39: USB-C UAC2 Digital Wireless Mic (`usb_audio_mic_c2_v1`)
 *                          Freestanding AArch64 PIC Block (Levels 36/37/38)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, Linux 4.9.337-scel+ Cortex-A53)
 *
 * Exclusive Ver. 2.01 Donor Allocation (0 Collisions, 0 Live-Container Leaks):
 *   - Donor Leaf : didx = 0x0269, LEAF_VA = 0x05AE9680, grp = 608, sid = 0x06D8,
 *                  en9 = 0 -> 1, 0 Tab 0..7 refs, sole parent cid = 0x0266 @ 0x05AC1E98
 *                  has vis4c == 0 && vis4e == 0, scr = (0x02E1, 0x04B7), stmv = 0101 native.
 *   - Dead Rows  : 6 of 41 100%-orphan sole-owned rows from didx = 0x05F7
 *                  (r[0..5], 0x05A093B8..0x05A09750, aliases 5201..5206, 0 parents,
 *                   0 Tab refs, RB-tree 1513 -> 608).
 *   - Audio Sink : Proven `avcam_bt_audio_c2_v1` `BTAB` v1 mailbox (`0x40146BF00`) +
 *                  ephemeral 48 KB DMM ring (`libsencore.so`), cleanly released on Off & L38.
 *   - Toast Bus  : Lock-free `UXMB` v1 (`UX_SRC_USBMIC = 49u`).
 *   - Safety     : 0 NAND, 0 NVRAM, 0 ADRP, 0 LSE, 0 FP/SIMD insns/regs, 0 ABS64/Section 1B
 *                  ptrs, 0 libc heap, lock-free `umic_get()`, clean L38 Put-Back at `H+0x34`!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "usb_audio_mic_core.h"

typedef um_u8  u8;
typedef um_u16 u16;
typedef um_i16 i16;
typedef um_u32 u32;
typedef um_i32 i32;
typedef um_u64 u64;
typedef um_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*dmm_alloc_t)(u32 size, u32 *handle);
typedef u64   (*dmm_free_t)(u32 handle);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct umic_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[40];
};

#ifndef HOST_TEST
#include "usb_audio_mic_pool.h"
#else
#ifndef UMIC_NLABELS
#define UMIC_NLABELS  7u
#define UMIC_LEAF_SID 0x06D8u
static const u32 UMIC_ALIASES[UMIC_NROWS] = { 5201u, 5202u, 5203u, 5204u, 5205u, 5206u };
#endif
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define UMIC_WORKER_STOPPED     0u
#define UMIC_WORKER_STARTING    1u
#define UMIC_WORKER_RUNNING     2u

#define UMIC_RAM_LO             0x400000000ULL
#define UMIC_RAM_HI             0x500000000ULL

/* Linux AArch64 syscalls */
#define UMIC_AT_FDCWD           (-100L)
#define UMIC_O_RDONLY           0L
#define UMIC_O_RDWR             2L
#define UMIC_O_NONBLOCK         0x0800L
#define UMIC_NR_IOCTL           29L
#define UMIC_NR_OPENAT          56L
#define UMIC_NR_CLOSE           57L
#define UMIC_NR_READ            63L
#define UMIC_NR_PWRITE64        68L
#define UMIC_NR_NANOSLEEP       101L
#define UMIC_NR_INIT_MODULE     105L
#define UMIC_NR_CLOCK_GETTIME   113L
#define UMIC_NR_MUNMAP          215L
#define UMIC_NR_MMAP            222L
#define UMIC_NR_FINIT_MODULE    273L

#define UMIC_ERRNO_EAGAIN       11
#define UMIC_ERRNO_EEXIST       17
#define UMIC_ERRNO_ENODEV       19
#define UMIC_ERRNO_EPIPE        32
#define UMIC_ERRNO_ENOSYS       38
#define UMIC_ERRNO_ESTRPIPE     86

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct umic_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: umic_worker_main */
    u32 e_putback;      /* +0x34: umic_putback (invoked by reclaim_pb_loader L38!) */
    u32 hud_magic;      /* +0x38: 'UMIC' */
    u32 hud_data_off;   /* +0x3c: UMIC_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct umic_hdr) == 0x40u, "umic_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct umic_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct umic_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct umic_hdr, e_putback)    == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct umic_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct umic_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/* 4 KB anonymous RW volatile control region (H.data) */
struct umic_data {
    /* 0x00..0x4f: Standard L36 20-word telemetry block (dw[0..19]) */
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
    u32 link_state;      /* dw[11] +0x2c */
    u32 probe_flags;     /* dw[12] +0x30 */
    u32 card_idx;        /* dw[13] +0x34 */
    u32 sample_rate;     /* dw[14] +0x38 */
    u32 alsa_fmt;        /* dw[15] +0x3c */
    u32 slots_pushed;    /* dw[16] +0x40 */
    u32 frames_read;     /* dw[17] +0x44 */
    u32 xrun_count;      /* dw[18] +0x48 */
    u32 peak_dbfs_abs;   /* dw[19] +0x4c */

    /* 0x50+: Extended runtime control & telemetry */
    u32 ui_mode;         /* +0x50: lock-free umic_get() return */
    u32 req_seq;         /* +0x54 */
    u32 req_seen;        /* +0x58 */
    u32 worker_spawns;   /* +0x5c */
    u32 worker_exits;    /* +0x60 */
    u32 mmap_live;       /* +0x64: MUST be 0 when Off / L38! */
    u32 kmod_loaded_cnt; /* +0x68 */
    u32 avcam_linked;    /* +0x6c */
    u32 channels;        /* +0x70 */
    u32 clip_events;     /* +0x74 */
    u32 toasts_posted;   /* +0x78 */
    u32 redraw_calls;    /* +0x7c */
    u32 probe_runs;      /* +0x80 */
    u32 alsa_fd_open;    /* +0x84: 1 while capture FD is open, 0 when closed */
    u64 libobj_base;     /* +0x88 */
    u64 libsencore_base; /* +0x90 */
    char card_name[20];  /* +0x98..+0xab */
    char last_toast[48]; /* +0xac..+0xdb */
    u32 pad_align0;      /* +0xdc */
    u64 rec_labels[2u * UMIC_NLABELS]; /* +0xe0..+0x14f (112 B) */

    u8  pad_to_hud[UMIC_HUD_DATA_OFF - 0x150u];

    /* +0x0200..+0x023F: Lock-free HUD peer telemetry ('UMIC' v1, 64 B) */
    struct umic_hud_telemetry hud;

    /* Wave 41 NATV interactive strip & corner pill state */
    u32 natv_minimized;
    u32 natv_action_seq;
};
_Static_assert(__builtin_offsetof(struct umic_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct umic_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct umic_data, hud)          == UMIC_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct umic_data) <= 4096u, "umic_data fits in 4 KB page");

/* Lazy anonymous mmap scratch (~20 KB): allocated ONLY while worker active, unmapped on Off/L38! */
struct umic_scratch {
    struct umic_btab_feeder       feeder;
    struct umic_resamp_44_48      resamp;
    struct umic_snd_pcm_hw_params hw;
    struct umic_snd_pcm_sw_params sw;
    u8                            raw_pcm[UMIC_PCM_MAX_PERIOD_FRAMES * 8u];
    i16                           dec_pcm[UMIC_PCM_MAX_PERIOD_FRAMES * 2u];
    i16                           rs_pcm[(UMIC_PCM_MAX_PERIOD_FRAMES + 128u) * 2u];
    char                          proc_buf[4096];
};
#define UMIC_SCRATCH_MMAP_BYTES (((sizeof(struct umic_scratch)) + 4095ULL) & ~4095ULL)

/* Active runtime session on worker stack (0 mutable static globals!) */
struct umic_worker_io {
    int                           pcm_fd;
    u32                           card_idx;
    u32                           alsa_fmt;
    u32                           channels;
    u32                           rate_hz;
    u32                           period_frames;

    volatile struct btab_mailbox *mbox;
    u64                           mbox_map_base;
    volatile u8                  *ring_va;
    u64                           ring_phys;
    u64                           ring_map_base;
    u32                           dmm_handle;
    u64                           max_age_ticks;
    i64                           devmem_fd;
    dmm_alloc_t                   fn_dmm_alloc;
    dmm_free_t                    fn_dmm_free;
};

void *umic_worker_main(void *arg);

/*
 * Exact Ver. 2.01 ALSA + xHCI kernel module dependency load order
 * (verified from ELF `.modinfo` of all 11 `.ko` files in `nflasha15_unpacked/kmod/`):
 * Pure inline 2D char array -> 0 ABS64 pointers, 0 Section 1B relocations!
 */
#define UMIC_N_KMODS 11u
static const char UMIC_KMOD_NAMES[UMIC_N_KMODS][20] = {
    "xhci-hcd.ko",
    "xhci-plat-hcd.ko",
    "soundcore.ko",
    "snd.ko",
    "snd-timer.ko",
    "snd-pcm.ko",
    "snd-hwdep.ko",
    "snd-seq-device.ko",
    "snd-rawmidi.ko",
    "snd-usbmidi-lib.ko",
    "snd-usb-audio.ko",
};

static const char UMIC_KMOD_PROC_NAMES[UMIC_N_KMODS][20] = {
    "xhci_hcd",
    "xhci_plat_hcd",
    "soundcore",
    "snd",
    "snd_timer",
    "snd_pcm",
    "snd_hwdep",
    "snd_seq_device",
    "snd_rawmidi",
    "snd_usbmidi_lib",
    "snd_usb_audio",
};

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
static const volatile struct umic_hdr H = {
    UMIC_MAGIC, UMIC_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, UMIC_NROWS, 0u, 0u,
    UMIC_MAGIC, UMIC_HUD_DATA_OFF
};

#define D()              ((volatile struct umic_data *)(u64)H.data)
#define APPFW_FN(T, OFF) ((T)(H.base + (u64)(OFF)))

static inline i64 umic_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static inline u64 umic_read_cntvct(void) {
    u64 v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v;
}
static inline u64 umic_read_cntfrq(void) {
    u64 v; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v)); return v;
}

static void umic_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)umic_sc6(UMIC_NR_NANOSLEEP, (i64)(u64)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u32 umic_now_ms(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (umic_sc6(UMIC_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (i64)(u64)&ts, 0L, 0L, 0L, 0L) != 0) {
        return 0u;
    }
    return (u32)((u64)ts.sec * 1000ULL + (u64)ts.nsec / 1000000ULL);
}

static int umic_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *umic_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!umic_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static void umic_request_redraw(volatile struct umic_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!umic_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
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

static void umic_post_toast(volatile struct umic_data *d, u32 prio, u32 accent, const char *msg) {
    if (!msg || !msg[0]) return;
    if (d) {
        u32 i = 0u;
        while (i < 47u && msg[i] != '\0') { d->last_toast[i] = msg[i]; i++; }
        d->last_toast[i] = '\0';
        d->toasts_posted++;
    }
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_USBMIC, prio, accent, 2000u, UX_TF_REPLACE_SRC, msg);
        umic_request_redraw(d);
    }
}

static struct umic_scratch *umic_alloc_scratch(volatile struct umic_data *d) {
    i64 p = umic_sc6(UMIC_NR_MMAP, 0L, (i64)UMIC_SCRATCH_MMAP_BYTES,
                     3L /* PROT_RW */, 0x22L /* MAP_PRIV|MAP_ANON */, -1L, 0L);
    if ((p & 0xFFFL) != 0L || (u64)p >= 0xFFFFFFFFFFFFF000ULL || (u64)p < 0x10000ULL) return (struct umic_scratch *)0;
    if (d) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (struct umic_scratch *)(u64)p;
}

static void umic_free_scratch(volatile struct umic_data *d, struct umic_scratch *sc) {
    if (!sc) return;
    (void)umic_sc6(UMIC_NR_MUNMAP, (i64)(u64)sc, (i64)UMIC_SCRATCH_MMAP_BYTES, 0L, 0L, 0L, 0L);
    if (d && d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static i64 umic_sys_open(const char *path, i64 flags) {
    return umic_sc6(UMIC_NR_OPENAT, UMIC_AT_FDCWD, (i64)(u64)path, flags, 0L, 0L, 0L);
}
static i64 umic_sys_read(int fd, void *buf, u32 len) {
    return umic_sc6(UMIC_NR_READ, (i64)fd, (i64)(u64)buf, (i64)len, 0L, 0L, 0L);
}
static i64 umic_sys_ioctl(int fd, u64 req, void *arg) {
    return umic_sc6(UMIC_NR_IOCTL, (i64)fd, (i64)req, (i64)(u64)arg, 0L, 0L, 0L);
}
static void umic_sys_close(int fd) {
    if (fd >= 0) (void)umic_sc6(UMIC_NR_CLOSE, (i64)fd, 0L, 0L, 0L, 0L, 0L);
}

static int umic_sys_load_ko_fd(int fd) {
    static const char s_empty[1] = { '\0' };
    i64 r = umic_sc6(UMIC_NR_FINIT_MODULE, (i64)fd, (i64)(u64)s_empty, 0L, 0L, 0L, 0L);
    if (r == 0 || r == -(i64)UMIC_ERRNO_EEXIST) return 1;
    return 0;
}

static int umic_parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 dig;
        if (c >= '0' && c <= '9') dig = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') dig = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4u) | (u64)dig;
    }
    *pp = p; *out = v;
    return n;
}

static int umic_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = 0u;
    while (suf[w] != '\0') w++;
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static u64 umic_find_so_base(const char *suffix) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = umic_sys_open(s_maps, UMIC_O_RDONLY);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        i64 r = umic_sys_read((int)fd, rbuf, (u32)sizeof(rbuf));
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && umic_ends_with(line, ln, suffix)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (umic_parse_hex(&p, &a) && *p++ == '-' && umic_parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, umic_parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    umic_sys_close((int)fd);
    return found;
}

static int umic_resolve_sencore_dmm(volatile struct umic_data *d,
                                    dmm_alloc_t *out_al, dmm_free_t *out_fr) {
    u64 sc = d->libsencore_base;
    if (sc < 0x10000ULL) {
        static const char s_sc[] = "/libsencore.so";
        sc = umic_find_so_base(s_sc);
        if (sc >= 0x10000ULL) d->libsencore_base = sc;
    }
    if (sc >= 0x10000ULL &&
        umic_prologue_ok(sc, LIBSC_ALLOC, G_SC_ALLOC, 4u) &&
        umic_prologue_ok(sc, LIBSC_FREE,  G_SC_FREE,  4u)) {
        *out_al = (dmm_alloc_t)(sc + LIBSC_ALLOC);
        *out_fr = (dmm_free_t)(sc + LIBSC_FREE);
        return 1;
    }
    static const char s_al[] = "_Z9dmm_allocjPj";
    static const char s_fr[] = "_Z8dmm_freej";
    *out_al = (dmm_alloc_t)umic_safe_dlsym(s_al);
    *out_fr = (dmm_free_t)umic_safe_dlsym(s_fr);
    return (*out_al && *out_fr) ? 1 : 0;
}

static int umic_btab_probe_ro(void) {
    static const char s_mem[] = "/dev/mem";
    i64 fd = umic_sys_open(s_mem, UMIC_O_RDONLY);
    if (fd < 0) return 0;
    i64 m = umic_sc6(UMIC_NR_MMAP, 0L, 4096L, 1L /* PROT_READ */, 1L /* MAP_SHARED */,
                     fd, (i64)(BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE));
    int ok = 0;
    if ((m & 0xFFFL) == 0L && (u64)m < 0xFFFFFFFFFFFFF000ULL) {
        const volatile struct btab_mailbox *mb =
            (const volatile struct btab_mailbox *)((u64)m + (u64)BTAB_MBOX_PAGE_REL);
        if (__atomic_load_n(&mb->magic, __ATOMIC_ACQUIRE) == BTAB_MAGIC &&
            mb->version == BTAB_VERSION) {
            ok = 1;
        }
        (void)umic_sc6(UMIC_NR_MUNMAP, m, 4096L, 0L, 0L, 0L, 0L);
    }
    umic_sys_close((int)fd);
    return ok;
}

static u64 umic_devmem_mmap(i64 fd, u64 phys, u64 len) {
    i64 m = umic_sc6(UMIC_NR_MMAP, 0L, (i64)len, 3L /* PROT_RW */, 1L /* MAP_SHARED */,
                     fd, (i64)phys);
    if ((m & 0xFFFL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL) return 0ULL;
    return (u64)m;
}

static void umic_devmem_munmap(u64 addr, u64 len) {
    if (addr) (void)umic_sc6(UMIC_NR_MUNMAP, (i64)addr, (i64)len, 0L, 0L, 0L, 0L);
}

__attribute__((noinline))
static int umic_spawn_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    pt_create_t p_cr = (pt_create_t)umic_safe_dlsym(s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)umic_safe_dlsym(s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)umic_safe_dlsym(s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)umic_safe_dlsym(s_adest);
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
            pt_detach_tid_t p_dt = (pt_detach_tid_t)umic_safe_dlsym(s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 umic_label_make(volatile struct umic_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 a = (u64)umic_safe_dlsym(s_inst);
    if (!a || a < LIBOBJ_INST) return 2u;
    u64 lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 2u;
    if (!umic_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !umic_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;
    for (u32 k = 0u; k < UMIC_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + UMIC_LABELS[k].va_a);
        u32 vb = UMIC_LABELS[k].va_b ? *(const volatile u32 *)(H.base + UMIC_LABELS[k].va_b) : 0u;
        if (!(va == UMIC_LABELS[k].exp_a || (va >> 24u) == 1u)) return 4u;
        if (UMIC_LABELS[k].va_b && !(vb == UMIC_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }
    i64 fd = umic_sys_open(s_pm, UMIC_O_RDWR);
    if (fd < 0) return 5u;
    u32 code = 1u;
    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    for (u32 k = 0u; k < UMIC_NLABELS && code == 1u; k++) {
        int id = mk((void *)table, UMIC_LABELS[k].text, (void *)&d->rec_labels[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (umic_sc6(UMIC_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + UMIC_LABELS[k].va_a), 0L, 0L) != 4) {
            code = 5u; break;
        }
        if (UMIC_LABELS[k].va_b &&
            umic_sc6(UMIC_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + UMIC_LABELS[k].va_b), 0L, 0L) != 4) {
            code = 5u; break;
        }
    }
    umic_sys_close((int)fd);
    return code;
}

static void umic_ensure_labels(volatile struct umic_data *d) {
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 1u) return;
    u32 expected = 0u;
    if (__atomic_compare_exchange_n(&d->label, &expected, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = umic_label_make(d);
        __atomic_store_n(&d->label, (res == 1u) ? 1u : res, __ATOMIC_RELEASE);
    }
}
#else
/* Host / QEMU unit test bindings (implemented in test_usb_audio_mic_v1.c) */
extern struct umic_hdr  g_umic_hdr;
extern struct umic_data g_umic_data;
extern u64  umic_host_cntvct(void);
extern u64  umic_host_cntfrq(void);
extern u32  umic_host_now_ms(void);
extern void umic_host_sleep_ms(u32 ms);
extern struct umic_scratch *umic_host_alloc_scratch(volatile struct umic_data *d);
extern void umic_host_free_scratch(volatile struct umic_data *d, struct umic_scratch *sc);
extern i64  umic_host_open(const char *path, i64 flags);
extern i64  umic_host_read(int fd, void *buf, u32 len);
extern i64  umic_host_ioctl(int fd, u64 req, void *arg);
extern void umic_host_close(int fd);
extern int  umic_host_load_ko_fd(int fd);
extern int  umic_host_btab_probe_ro(void);
extern u64  umic_host_devmem_mmap(i64 fd, u64 phys, u64 len);
extern void umic_host_devmem_munmap(u64 addr, u64 len);
extern int  umic_host_resolve_sencore_dmm(volatile struct umic_data *d, dmm_alloc_t *out_alloc, dmm_free_t *out_free);
extern int  umic_host_spawn_worker(void);
extern void umic_host_post_toast(volatile struct umic_data *d, u32 prio, u32 accent, const char *msg);

#define H g_umic_hdr
static inline volatile struct umic_data *D(void) { return &g_umic_data; }
static inline u64  umic_read_cntvct(void) { return umic_host_cntvct(); }
static inline u64  umic_read_cntfrq(void) { return umic_host_cntfrq(); }
static inline u32  umic_now_ms(void)      { return umic_host_now_ms(); }
static inline void umic_sleep_ms(u32 ms)  { umic_host_sleep_ms(ms); }
static inline struct umic_scratch *umic_alloc_scratch(volatile struct umic_data *d) { return umic_host_alloc_scratch(d); }
static inline void umic_free_scratch(volatile struct umic_data *d, struct umic_scratch *sc) { umic_host_free_scratch(d, sc); }
static inline i64  umic_sys_open(const char *p, i64 f) { return umic_host_open(p, f); }
static inline i64  umic_sys_read(int fd, void *b, u32 l) { return umic_host_read(fd, b, l); }
static inline i64  umic_sys_ioctl(int fd, u64 r, void *a) { return umic_host_ioctl(fd, r, a); }
static inline void umic_sys_close(int fd) { umic_host_close(fd); }
static inline int  umic_sys_load_ko_fd(int fd) { return umic_host_load_ko_fd(fd); }
static inline int  umic_btab_probe_ro(void) { return umic_host_btab_probe_ro(); }
static inline u64  umic_devmem_mmap(i64 fd, u64 phys, u64 len) { return umic_host_devmem_mmap(fd, phys, len); }
static inline void umic_devmem_munmap(u64 addr, u64 len) { umic_host_devmem_munmap(addr, len); }
static inline int  umic_resolve_sencore_dmm(volatile struct umic_data *d, dmm_alloc_t *a, dmm_free_t *f) { return umic_host_resolve_sencore_dmm(d, a, f); }
static inline int  umic_spawn_worker(void) { return umic_host_spawn_worker(); }
static inline void umic_post_toast(volatile struct umic_data *d, u32 p, u32 a, const char *m) { umic_host_post_toast(d, p, a, m); }
static inline void umic_ensure_labels(volatile struct umic_data *d) { d->label = 1u; }
static inline void umic_request_redraw(volatile struct umic_data *d) { (void)d; }
#endif /* HOST_TEST */

/* =========================================================================
 * Wave 41 NATV Unified Bottom Audio Strip & Corner Pill Integration
 * ========================================================================= */
__attribute__((noinline))
static void umic_natv_clear_all(volatile struct umic_data *d) {
    if (d) __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    int c1 = natv_clear_card(bus, NATV_SRC_USB_MIC);
    int c2 = natv_clear_pill(bus, NATV_SRC_USB_MIC);
    if (c1 || c2) umic_request_redraw(d);
}

__attribute__((noinline))
static void umic_natv_publish_pill(volatile struct umic_data *d, u32 rate_hz) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    const char *txt = (rate_hz == UMIC_PCM_ALT_RATE) ? "USB-C 44K" : "USB-C 48K";
    (void)natv_publish_pill(bus, NATV_SRC_USB_MIC, NATV_ACCENT_TEAL,
                            NATV_PF_SHOW_REC, 0u, 0u, txt);
    umic_request_redraw(d);
}

__attribute__((noinline))
static void umic_natv_publish_card(volatile struct umic_data *d,
                                   u32 mode, u32 rate_hz, u32 alsa_fmt,
                                   u32 peak_l, u32 peak_r, u32 is_clip, int force) {
    if (!d || mode == UMIC_MODE_OFF || mode >= UMIC_NROWS) return;
    if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) != 0u) return;
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    if (!force && bus->card.seq != 0u && bus->card.src_id != NATV_SRC_USB_MIC) return;

    u32 dbl = umic_peak_to_dbfs_abs(peak_l);
    u32 dbr = umic_peak_to_dbfs_abs(peak_r);
    u32 ml  = umic_dbfs_to_meter(dbl);
    u32 mr  = umic_dbfs_to_meter(dbr);

    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_USB_MIC;
    c.kind      = NATV_KIND_STRIP_BOTTOM;
    c.accent    = is_clip ? NATV_ACCENT_WARN : NATV_ACCENT_TEAL;
    c.flags     = NATV_F_DUAL_METERS | NATV_F_DISMISS_MENU;
    c.ttl_ms    = 0u;
    c.meter_l   = ml;
    c.meter_r   = mr;
    c.meter_aux = UMIC_METER_HEADROOM_6DB;

    natv_copy_str(c.title, NATV_TITLE_CAP, "USB-C DIGITAL MIC");

    /* Route / rate / bit-depth / live status (pure 7-bit ASCII) */
    u32 p1 = 0u;
    p1 = umic_app_str(c.line1, p1, NATV_LINE_CAP, "USB-C ");
    p1 = umic_app_str(c.line1, p1, NATV_LINE_CAP, (rate_hz == UMIC_PCM_ALT_RATE) ? "44KHZ " : "48KHZ ");
    if (alsa_fmt == UMIC_PCM_FORMAT_S24_3LE || alsa_fmt == UMIC_PCM_FORMAT_S24_LE) {
        p1 = umic_app_str(c.line1, p1, NATV_LINE_CAP, "24B * ");
    } else if (alsa_fmt == UMIC_PCM_FORMAT_S32_LE) {
        p1 = umic_app_str(c.line1, p1, NATV_LINE_CAP, "32B * ");
    } else {
        p1 = umic_app_str(c.line1, p1, NATV_LINE_CAP, "16B * ");
    }
    if (mode == UMIC_MODE_PROBE) {
        (void)umic_app_str(c.line1, p1, NATV_LINE_CAP, "PROBE");
    } else if (d->link_state == UMIC_STATE_STREAMING || d->link_state == UMIC_STATE_METERING) {
        (void)umic_app_str(c.line1, p1, NATV_LINE_CAP, "LIVE");
    } else {
        (void)umic_app_str(c.line1, p1, NATV_LINE_CAP, "WAIT MIC");
    }

    u32 p2 = 0u;
    p2 = umic_app_str(c.line2, p2, NATV_LINE_CAP, "L -");
    p2 = umic_app_u32(c.line2, p2, NATV_LINE_CAP, dbl);
    p2 = umic_app_str(c.line2, p2, NATV_LINE_CAP, "DB  R -");
    p2 = umic_app_u32(c.line2, p2, NATV_LINE_CAP, dbr);
    p2 = umic_app_str(c.line2, p2, NATV_LINE_CAP, "DB");
    if (is_clip) {
        (void)umic_app_str(c.line2, p2, NATV_LINE_CAP, " * CLIP!");
    } else if (mode == UMIC_MODE_DUAL_SAFETY) {
        (void)umic_app_str(c.line2, p2, NATV_LINE_CAP, " * SAFE -6DB");
    } else if (mode == UMIC_MODE_GAIN_6DB) {
        (void)umic_app_str(c.line2, p2, NATV_LINE_CAP, " * +6DB LIM");
    } else if (mode == UMIC_MODE_TEST_METER) {
        (void)umic_app_str(c.line2, p2, NATV_LINE_CAP, " * METER");
    } else {
        (void)umic_app_str(c.line2, p2, NATV_LINE_CAP, " * STEREO");
    }

    if (d->avcam_linked) {
        natv_copy_str(c.line3, NATV_LINE_CAP, "BTAB AUDIO BRIDGE LIVE");
    }
    natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] MINIMIZE");

    (void)natv_publish_card(bus, &c);
    if (force) umic_request_redraw(d);
}

__attribute__((noinline))
static void umic_natv_poll_keys(volatile struct umic_data *d, u32 rate_hz) {
    if (!d) return;
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (!bus) return;
    natv_u32 seq = (natv_u32)__atomic_load_n(&d->natv_action_seq, __ATOMIC_ACQUIRE);
    for (u32 i = 0u; i < 4u; i++) {
        natv_u32 key = natv_poll_action(bus, NATV_SRC_USB_MIC, &seq);
        if (key == NATV_KEY_NONE) break;
        if (key == NATV_KEY_MENU) {
            __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
            (void)natv_clear_card(bus, NATV_SRC_USB_MIC);
            umic_natv_publish_pill(d, rate_hz);
        }
    }
    __atomic_store_n(&d->natv_action_seq, (u32)seq, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Transactional BTAB Mailbox + DMM Ring Acquire / Release (Zero Partial Leaks!)
 * ========================================================================= */
static int umic_avcam_acquire(volatile struct umic_data *d, struct umic_worker_io *io) {
    static const char s_mem[] = "/dev/mem";
    i64 fd = umic_sys_open(s_mem, UMIC_O_RDWR);
    if (fd < 0) return 0;

    u64 m = umic_devmem_mmap(fd, BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE, 4096ULL);
    if (!m) {
        umic_sys_close((int)fd);
        return 0;
    }

    volatile struct btab_mailbox *mb =
        (volatile struct btab_mailbox *)(m + (u64)BTAB_MBOX_PAGE_REL);
    if (__atomic_load_n(&mb->magic, __ATOMIC_ACQUIRE) != BTAB_MAGIC ||
        mb->version != BTAB_VERSION) {
        umic_devmem_munmap(m, 4096ULL);
        umic_sys_close((int)fd);
        return 0;
    }

    dmm_alloc_t fn_alloc = (dmm_alloc_t)0;
    dmm_free_t  fn_free  = (dmm_free_t)0;
    if (!umic_resolve_sencore_dmm(d, &fn_alloc, &fn_free) || !fn_alloc || !fn_free) {
        umic_devmem_munmap(m, 4096ULL);
        umic_sys_close((int)fd);
        return 0;
    }

    u32 handle = 0u;
    u64 phys = fn_alloc(BTAB_RING_BYTES, &handle);
    if (!phys || (phys & 0xFFFULL) != 0ULL || phys < UMIC_RAM_LO || phys + BTAB_RING_BYTES > UMIC_RAM_HI) {
        if (phys) (void)fn_free(handle);
        umic_devmem_munmap(m, 4096ULL);
        umic_sys_close((int)fd);
        return 0;
    }

    u64 rm = umic_devmem_mmap(fd, phys, (u64)BTAB_RING_BYTES);
    if (!rm) {
        (void)fn_free(handle);
        umic_devmem_munmap(m, 4096ULL);
        umic_sys_close((int)fd);
        return 0;
    }

    /* ALL resources acquired! Commit atomically to `io` without clobbering on any earlier failure. */
    io->devmem_fd     = fd;
    io->mbox_map_base = m;
    io->mbox          = mb;
    io->fn_dmm_alloc  = fn_alloc;
    io->fn_dmm_free   = fn_free;
    io->dmm_handle    = handle;
    io->ring_phys     = phys;
    io->ring_map_base = rm;
    io->ring_va       = (volatile u8 *)rm;
    for (u32 i = 0u; i < BTAB_RING_BYTES; i++) io->ring_va[i] = 0u;

    u64 frq = umic_read_cntfrq();
    io->max_age_ticks = (frq >= 4ULL) ? (frq / 4ULL) : 6000000ULL;

    u32 rp = __atomic_load_n(&mb->bt_rp, __ATOMIC_ACQUIRE);
    __atomic_store_n(&mb->bt_enable,        0u,                __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_ring_phys,     io->ring_phys,     __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_ring_bytes,    BTAB_RING_BYTES,   __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_wp,            rp,                __ATOMIC_RELEASE);
    __atomic_store_n(&mb->bt_max_age_ticks, io->max_age_ticks, __ATOMIC_RELEASE);
    __atomic_store_n(&mb->gain_q8,          BTAB_GAIN_0DB_Q8,  __ATOMIC_RELEASE);
    __atomic_store_n(&mb->ap_magic,         UMIC_MAGIC,        __ATOMIC_RELEASE);
    __atomic_store_n(&mb->ap_flags,         0u,                __ATOMIC_RELEASE);
    return 1;
}

static void umic_avcam_release(struct umic_worker_io *io) {
    if (io->mbox && io->ring_va) {
        __atomic_store_n(&io->mbox->bt_enable, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&io->mbox->ap_flags,  0u, __ATOMIC_RELEASE);
        umic_sleep_ms(40u); /* Wait 1+ 32 ms av-cam slot before freeing DMM ring */
        __atomic_store_n(&io->mbox->bt_ring_phys,  0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&io->mbox->bt_ring_bytes, 0u,   __ATOMIC_RELEASE);
    }
    io->mbox = (volatile struct btab_mailbox *)0;
    if (io->ring_map_base) {
        umic_devmem_munmap(io->ring_map_base, (u64)BTAB_RING_BYTES);
        io->ring_map_base = 0ULL;
        io->ring_va       = (volatile u8 *)0;
    }
    if (io->ring_phys && io->fn_dmm_free) {
        (void)io->fn_dmm_free(io->dmm_handle);
        io->ring_phys  = 0ULL;
        io->dmm_handle = 0u;
    }
    if (io->mbox_map_base) {
        umic_devmem_munmap(io->mbox_map_base, 4096ULL);
        io->mbox_map_base = 0ULL;
    }
    if (io->devmem_fd >= 0) {
        umic_sys_close((int)io->devmem_fd);
        io->devmem_fd = -1;
    }
}

/* =========================================================================
 * Kernel Module Probe & Dependency Loader (0 rmmod / 0 NAND / 0 NVRAM!)
 * ========================================================================= */
static u32 umic_read_small_file(const char *path, char *buf, u32 cap) {
    if (!buf || cap < 2u) return 0u;
    i64 fd = umic_sys_open(path, UMIC_O_RDONLY);
    if (fd < 0) { buf[0] = '\0'; return 0u; }
    u32 total = 0u;
    while (total + 1u < cap) {
        i64 r = umic_sys_read((int)fd, buf + total, cap - 1u - total);
        if (r <= 0) break;
        total += (u32)r;
    }
    buf[total] = '\0';
    umic_sys_close((int)fd);
    return total;
}

static void umic_build_kmod_path(char out[48], int use_usr, u32 idx) {
    u32 p = 0u;
    p = umic_app_str(out, p, 48u, use_usr ? "/usr/kmod/" : "/kmod/");
    (void)umic_app_str(out, p, 48u, UMIC_KMOD_NAMES[idx]);
}

static void umic_build_pcm_path(char out[32], u32 card_idx) {
    u32 p = 0u;
    p = umic_app_str(out, p, 32u, "/dev/snd/pcmC");
    p = umic_app_u32(out, p, 32u, card_idx & 7u);
    (void)umic_app_str(out, p, 32u, "D0c");
}

static int umic_open_kmod_ro(u32 idx) {
    char path[48];
    umic_build_kmod_path(path, 1, idx);
    i64 fd = umic_sys_open(path, UMIC_O_RDONLY);
    if (fd >= 0) return (int)fd;
    umic_build_kmod_path(path, 0, idx);
    fd = umic_sys_open(path, UMIC_O_RDONLY);
    return (fd >= 0) ? (int)fd : -1;
}

/* Load Ver. 2.01 xhci + ALSA + snd-usb-audio chain ONLY if not already in /proc/modules */
static int umic_ensure_usb_audio_kmods(volatile struct umic_data *d, struct umic_scratch *sc) {
    static const char s_mods[] = "/proc/modules";
    u32 mlen = umic_read_small_file(s_mods, sc->proc_buf, (u32)sizeof(sc->proc_buf));
    if (umic_proc_modules_has(sc->proc_buf, mlen, "snd_usb_audio")) {
        return 1;
    }
    u32 loaded_now = 0u;
    for (u32 i = 0u; i < UMIC_N_KMODS; i++) {
        if (umic_proc_modules_has(sc->proc_buf, mlen, UMIC_KMOD_PROC_NAMES[i])) {
            continue;
        }
        int fd = umic_open_kmod_ro(i);
        if (fd < 0) {
            if (i >= 2u) {
                d->err = UMIC_ERR_KMOD_LOAD;
                return 0;
            }
            continue;
        }
        int ok = umic_sys_load_ko_fd(fd);
        umic_sys_close(fd);
        if (ok) {
            loaded_now++;
        } else if (i == UMIC_N_KMODS - 1u) {
            d->err = UMIC_ERR_KMOD_LOAD;
            return 0;
        }
    }
    d->kmod_loaded_cnt += loaded_now;
    if (loaded_now > 0u) umic_sleep_ms(120u);
    return 1;
}

/* =========================================================================
 * Non-Invasive Read-Only Probe (Row 1: "Probe USB-C Audio")
 * ========================================================================= */
static void umic_run_readonly_probe(volatile struct umic_data *d, struct umic_scratch *sc) {
    static const char s_mods[]  = "/proc/modules";
    static const char s_cards[] = "/proc/asound/cards";
    u32 pf = 0u;
    d->link_state = UMIC_STATE_PROBING;

    int kfd = umic_open_kmod_ro(UMIC_N_KMODS - 1u);
    if (kfd >= 0) {
        pf |= UMIC_PF_KMOD_FILE;
        umic_sys_close(kfd);
    }

    u32 mlen = umic_read_small_file(s_mods, sc->proc_buf, (u32)sizeof(sc->proc_buf));
    if (umic_proc_modules_has(sc->proc_buf, mlen, "snd_usb_audio")) pf |= UMIC_PF_KMOD_LOADED;
    if (umic_proc_modules_has(sc->proc_buf, mlen, "xhci_hcd"))      pf |= UMIC_PF_XHCI_LOADED;

    u32 best_card = 0xFFFFFFFFu, is_usb = 0u;
    char cname[20];
    cname[0] = '\0';
    u32 clen = umic_read_small_file(s_cards, sc->proc_buf, (u32)sizeof(sc->proc_buf));
    if (clen > 0u) {
        pf |= UMIC_PF_ASOUND_CARDS;
        (void)umic_parse_asound_cards(sc->proc_buf, clen, &best_card, &is_usb, cname);
        if (is_usb && best_card != 0xFFFFFFFFu) pf |= UMIC_PF_USB_CARD_FOUND;
    }

    u32 probed_card = 0xFFFFFFFFu;
    for (u32 attempt = 0u; attempt < 5u; attempt++) {
        u32 cid = (attempt == 0u && best_card <= 7u) ? best_card : (attempt - 1u);
        if (attempt == 0u && best_card > 7u) continue;
        char ppath[32];
        umic_build_pcm_path(ppath, cid);
        i64 pfd = umic_sys_open(ppath, UMIC_O_RDONLY | UMIC_O_NONBLOCK);
        if (pfd >= 0) {
            u32 pver = 0u;
            if (umic_sys_ioctl((int)pfd, UMIC_SNDRV_PCM_IOCTL_PVERSION, &pver) == 0 && pver >= 0x20000u) {
                pf |= UMIC_PF_PCM_CAP_NODE;
                probed_card = cid;
                umic_sys_close((int)pfd);
                break;
            }
            umic_sys_close((int)pfd);
        }
    }

    if (umic_btab_probe_ro()) pf |= UMIC_PF_BTAB_READY;

    d->probe_flags = pf;
    d->card_idx    = (probed_card != 0xFFFFFFFFu) ? probed_card : best_card;
    for (u32 i = 0u; i < 20u; i++) d->card_name[i] = cname[i];
    d->probe_runs++;

    char toast[48];
    u32 pos = 0u;
    if ((pf & UMIC_PF_PCM_CAP_NODE) != 0u) {
        pos = umic_app_str(toast, pos, sizeof(toast), "USB MIC READY C");
        pos = umic_app_u32(toast, pos, sizeof(toast), d->card_idx);
        pos = umic_app_str(toast, pos, sizeof(toast), (pf & UMIC_PF_BTAB_READY) ? " BTAB OK" : " NO BTAB");
        umic_post_toast(d, UX_PRIO_ACTION, (pf & UMIC_PF_BTAB_READY) ? UX_ACCENT_TEAL : UX_ACCENT_GOLD, toast);
    } else if ((pf & UMIC_PF_KMOD_FILE) != 0u) {
        pos = umic_app_str(toast, pos, sizeof(toast), "USB MIC KMOD OK | NO MIC (OTG)");
        umic_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, toast);
    } else {
        pos = umic_app_str(toast, pos, sizeof(toast), "USB MIC NO KMOD / NO PCM NODE");
        umic_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, toast);
    }
    (void)pos;
    d->link_state = UMIC_STATE_OFF;
}

/* =========================================================================
 * Raw Linux ALSA Capture Open + Negotiate + Read Loop (0 libc heap!)
 * ========================================================================= */
static void umic_alsa_close(volatile struct umic_data *d, struct umic_worker_io *io) {
    if (io->pcm_fd >= 0) {
        (void)umic_sys_ioctl(io->pcm_fd, UMIC_SNDRV_PCM_IOCTL_DROP, (void *)0);
        umic_sys_close(io->pcm_fd);
        io->pcm_fd = -1;
    }
    if (d) d->alsa_fd_open = 0u;
}

static int umic_alsa_open_and_configure(volatile struct umic_data *d,
                                        struct umic_worker_io *io,
                                        struct umic_scratch *sc) {
    static const char s_cards[] = "/proc/asound/cards";
    static const u32 k_fmts[4]  = {
        UMIC_PCM_FORMAT_S24_3LE,
        UMIC_PCM_FORMAT_S32_LE,
        UMIC_PCM_FORMAT_S24_LE,
        UMIC_PCM_FORMAT_S16_LE,
    };
    static const u32 k_rates[2] = { UMIC_PCM_TARGET_RATE, UMIC_PCM_ALT_RATE };
    static const u32 k_chs[2]   = { 2u, 1u };

    u32 best_card = 0xFFFFFFFFu, is_usb = 0u;
    char cname[20];
    cname[0] = '\0';
    u32 clen = umic_read_small_file(s_cards, sc->proc_buf, (u32)sizeof(sc->proc_buf));
    if (clen > 0u) {
        (void)umic_parse_asound_cards(sc->proc_buf, clen, &best_card, &is_usb, cname);
    }

    int fd = -1;
    u32 chosen_card = 0xFFFFFFFFu;
    for (u32 pass = 0u; pass < 5u && fd < 0; pass++) {
        u32 cid;
        if (pass == 0u) {
            if (best_card > 7u) continue;
            cid = best_card;
        } else {
            cid = pass - 1u;
            if (cid == best_card) continue;
        }
        char ppath[32];
        umic_build_pcm_path(ppath, cid);
        i64 rfd = umic_sys_open(ppath, UMIC_O_RDWR | UMIC_O_NONBLOCK);
        if (rfd < 0) rfd = umic_sys_open(ppath, UMIC_O_RDONLY | UMIC_O_NONBLOCK);
        if (rfd >= 0) {
            u32 pver = 0u;
            if (umic_sys_ioctl((int)rfd, UMIC_SNDRV_PCM_IOCTL_PVERSION, &pver) == 0 && pver >= 0x20000u) {
                fd = (int)rfd;
                chosen_card = cid;
            } else {
                umic_sys_close((int)rfd);
            }
        }
    }
    if (fd < 0) {
        d->err = UMIC_ERR_NO_CARD;
        return 0;
    }

    int hw_ok = 0;
    u32 neg_fmt = 0u, neg_ch = 0u, neg_rate = 0u, neg_per = UMIC_PCM_PERIOD_FRAMES, neg_buf = UMIC_PCM_PERIOD_FRAMES * 4u;

    for (u32 ri = 0u; ri < 2u && !hw_ok; ri++) {
        for (u32 fi = 0u; fi < 4u && !hw_ok; fi++) {
            for (u32 ci = 0u; ci < 2u && !hw_ok; ci++) {
                umic_hw_params_configure(&sc->hw, k_fmts[fi], k_chs[ci], k_rates[ri], UMIC_PCM_PERIOD_FRAMES);
                if (umic_sys_ioctl(fd, UMIC_SNDRV_PCM_IOCTL_HW_PARAMS, &sc->hw) == 0) {
                    neg_fmt  = k_fmts[fi];
                    neg_ch   = k_chs[ci];
                    neg_rate = k_rates[ri];
                    u32 pmin = umic_hw_params_get_min(&sc->hw, UMIC_HW_PARAM_PERIOD_SIZE);
                    u32 bmin = umic_hw_params_get_min(&sc->hw, UMIC_HW_PARAM_BUFFER_SIZE);
                    if (pmin >= 32u && pmin <= UMIC_PCM_MAX_PERIOD_FRAMES) neg_per = pmin;
                    if (bmin >= neg_per * 2u) neg_buf = bmin;
                    hw_ok = 1;
                }
            }
        }
    }

    if (!hw_ok) {
        umic_sys_close(fd);
        d->err = UMIC_ERR_ALSA_HW;
        return 0;
    }

    umic_sw_params_configure(&sc->sw, neg_per, neg_buf);
    if (umic_sys_ioctl(fd, UMIC_SNDRV_PCM_IOCTL_SW_PARAMS, &sc->sw) != 0) {
        umic_sys_close(fd);
        d->err = UMIC_ERR_ALSA_SW;
        return 0;
    }

    if (umic_sys_ioctl(fd, UMIC_SNDRV_PCM_IOCTL_PREPARE, (void *)0) != 0) {
        umic_sys_close(fd);
        d->err = UMIC_ERR_ALSA_PREPARE;
        return 0;
    }
    (void)umic_sys_ioctl(fd, UMIC_SNDRV_PCM_IOCTL_START, (void *)0);

    io->pcm_fd        = fd;
    io->card_idx      = chosen_card;
    io->alsa_fmt      = neg_fmt;
    io->channels      = neg_ch;
    io->rate_hz       = neg_rate;
    io->period_frames = neg_per;

    d->card_idx     = chosen_card;
    d->alsa_fmt     = neg_fmt;
    d->channels     = neg_ch;
    d->sample_rate  = neg_rate;
    d->alsa_fd_open = 1u;
    for (u32 i = 0u; i < 20u; i++) d->card_name[i] = cname[i];
    return 1;
}

static void umic_publish_hud(volatile struct umic_data *d,
                             const struct umic_worker_io *io,
                             u32 mode, u32 peak_l, u32 peak_r, u32 is_clip) {
    u32 max_pk = (peak_l >= peak_r) ? peak_l : peak_r;
    u32 dbfs   = umic_peak_to_dbfs_abs(max_pk);
    u32 flags  = 0u;
    if (io->pcm_fd >= 0) flags |= UMIC_HUD_F_CONNECTED;
    if (is_clip)         flags |= UMIC_HUD_F_CLIPPING;
    if (mode == UMIC_MODE_DUAL_SAFETY) flags |= UMIC_HUD_F_SAFETY_6DB;
    if (mode == UMIC_MODE_GAIN_6DB)    flags |= UMIC_HUD_F_GAIN_6DB;
    if (io->mbox && io->ring_va)       flags |= UMIC_HUD_F_BTAB_LIVE;

    d->peak_dbfs_abs     = dbfs;
    d->hud.magic         = UMIC_MAGIC;
    d->hud.version       = UMIC_VERSION;
    d->hud.state         = d->link_state;
    d->hud.mode          = mode;
    d->hud.card_idx      = io->card_idx;
    d->hud.sample_rate   = io->rate_hz;
    d->hud.channels      = io->channels;
    d->hud.alsa_fmt      = io->alsa_fmt;
    d->hud.peak_l_q15    = peak_l;
    d->hud.peak_r_q15    = peak_r;
    d->hud.peak_dbfs_abs = dbfs;
    d->hud.flags         = flags;
    d->hud.slots_pushed  = d->slots_pushed;
    d->hud.xrun_count    = d->xrun_count;
    __atomic_store_n(&d->hud.seq, d->hud.seq + 1u, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Worker Main Loop (Pinned in .text.6worker, clean teardown on Off / L38!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), noinline, used))
#endif
void *umic_worker_main(void *arg) {
    (void)arg;
    volatile struct umic_data *d = D();
    if (!d) return (void *)0;

    __atomic_store_n(&d->worker_state, UMIC_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->worker_spawns++;

    struct umic_scratch *sc = umic_alloc_scratch(d);
    if (!sc) {
        d->err = UMIC_ERR_MMAP;
        d->link_state = UMIC_STATE_ERROR;
        __atomic_store_n(&d->worker_state, UMIC_WORKER_STOPPED, __ATOMIC_RELEASE);
        d->worker_exits++;
        return (void *)0;
    }
    umic_zero(sc, (u32)sizeof(*sc));

    struct umic_worker_io io;
    umic_zero(&io, (u32)sizeof(io));
    io.pcm_fd    = -1;
    io.devmem_fd = -1;
    io.card_idx  = 0xFFFFFFFFu;

    u32 last_meter_ms = 0u;
    u32 kmod_tried    = 0u;
    u32 peak_l_hold   = 0u;
    u32 peak_r_hold   = 0u;
    u32 clip_hold     = 0u;

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 mode = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
        u32 rseq = __atomic_load_n(&d->req_seq,  __ATOMIC_ACQUIRE);
        if (mode == UMIC_MODE_OFF) break;

        if (rseq != d->req_seen) {
            d->req_seen    = rseq;
            d->active_mode = mode;
            d->err         = UMIC_ERR_NONE;
            peak_l_hold    = 0u;
            peak_r_hold    = 0u;
            clip_hold      = 0u;
            __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
            volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
            if (nb) (void)natv_clear_pill(nb, NATV_SRC_USB_MIC);
            umic_natv_publish_card(d, mode, io.rate_hz, io.alsa_fmt, 0u, 0u, 0u, 1);

            if (mode == UMIC_MODE_PROBE) {
                umic_alsa_close(d, &io);
                umic_avcam_release(&io);
                d->avcam_linked = 0u;
                umic_run_readonly_probe(d, sc);
                __atomic_store_n(&d->req_mode, UMIC_MODE_OFF, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode,  UMIC_MODE_OFF, __ATOMIC_RELEASE);
                break;
            }
        }

        umic_natv_poll_keys(d, io.rate_hz);

        int need_btab = (mode == UMIC_MODE_STEREO_48K ||
                         mode == UMIC_MODE_DUAL_SAFETY ||
                         mode == UMIC_MODE_GAIN_6DB) ? 1 : 0;

        if (!kmod_tried) {
            kmod_tried = 1u;
            (void)umic_ensure_usb_audio_kmods(d, sc);
        }

        if (need_btab && !io.mbox) {
            if (umic_avcam_acquire(d, &io)) {
                d->avcam_linked = 1u;
                sc->feeder.avcam_wp     = __atomic_load_n(&io.mbox->bt_rp, __ATOMIC_ACQUIRE);
                sc->feeder.fill_frames  = 0u;
                sc->feeder.primed_slots = 0u;
            } else {
                d->avcam_linked = 0u;
            }
        } else if (!need_btab && io.mbox) {
            umic_avcam_release(&io);
            d->avcam_linked = 0u;
        }

        if (io.pcm_fd < 0) {
            d->link_state = UMIC_STATE_WAITING_MIC;
            if (!umic_alsa_open_and_configure(d, &io, sc)) {
                umic_publish_hud(d, &io, mode, 0u, 0u, 0u);
                umic_natv_poll_keys(d, io.rate_hz);
                umic_natv_publish_card(d, mode, io.rate_hz, io.alsa_fmt, 0u, 0u, 0u, 0);
                umic_sleep_ms(200u);
                continue;
            }
            umic_zero(&sc->resamp, (u32)sizeof(sc->resamp));
            char tmsg[48];
            u32 tp = 0u;
            tp = umic_app_str(tmsg, tp, sizeof(tmsg), "USB MIC LIVE ");
            tp = umic_app_u32(tmsg, tp, sizeof(tmsg), io.rate_hz / 1000u);
            tp = umic_app_str(tmsg, tp, sizeof(tmsg), "K ");
            tp = umic_app_str(tmsg, tp, sizeof(tmsg),
                              (mode == UMIC_MODE_DUAL_SAFETY) ? "SAFE -6DB" :
                              (mode == UMIC_MODE_GAIN_6DB)    ? "+6DB LIM" :
                              (mode == UMIC_MODE_TEST_METER)  ? "METER" : "STEREO");
            (void)tp;
            umic_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, tmsg);
        }

        d->link_state = need_btab ? UMIC_STATE_STREAMING : UMIC_STATE_METERING;

        struct umic_snd_xferi xf;
        xf.result = 0;
        xf.buf    = sc->raw_pcm;
        xf.frames = (u64)((io.period_frames <= UMIC_PCM_MAX_PERIOD_FRAMES) ? io.period_frames : UMIC_PCM_PERIOD_FRAMES);

        i64 rc = umic_sys_ioctl(io.pcm_fd, UMIC_SNDRV_PCM_IOCTL_READI_FRAMES, &xf);
        if (rc < 0) {
            i32 errn = (i32)(-rc);
            if (errn == UMIC_ERRNO_EAGAIN) {
                umic_sleep_ms(4u);
                continue;
            }
            if (errn == UMIC_ERRNO_EPIPE || errn == UMIC_ERRNO_ESTRPIPE) {
                d->xrun_count++;
                (void)umic_sys_ioctl(io.pcm_fd, UMIC_SNDRV_PCM_IOCTL_PREPARE, (void *)0);
                (void)umic_sys_ioctl(io.pcm_fd, UMIC_SNDRV_PCM_IOCTL_START, (void *)0);
                continue;
            }
            d->err = UMIC_ERR_ALSA_IO;
            umic_alsa_close(d, &io);
            if (io.mbox) {
                __atomic_store_n(&io.mbox->bt_enable, 0u, __ATOMIC_RELEASE);
                sc->feeder.fill_frames  = 0u;
                sc->feeder.primed_slots = 0u;
            }
            umic_post_toast(d, UX_PRIO_WARN, UX_ACCENT_WARN, "USB MIC UNPLUGGED | STOCK MIC");
            umic_sleep_ms(200u);
            continue;
        }

        u32 got = (xf.result > 0) ? (u32)xf.result : 0u;
        if (got == 0u) {
            umic_sleep_ms(4u);
            continue;
        }
        if (got > UMIC_PCM_MAX_PERIOD_FRAMES) got = UMIC_PCM_MAX_PERIOD_FRAMES;
        d->frames_read += got;

        struct umic_dsp_stats dst;
        umic_zero(&dst, (u32)sizeof(dst));
        u32 dec_n = umic_decode_and_process_frames(sc->raw_pcm, got, io.alsa_fmt,
                                                   io.channels, mode, sc->dec_pcm, &dst);
        if (dst.peak_l > peak_l_hold) peak_l_hold = dst.peak_l;
        if (dst.peak_r > peak_r_hold) peak_r_hold = dst.peak_r;
        if (dst.clip_samples > 0u) {
            clip_hold = 1u;
            d->clip_events++;
        }

        const i16 *out_ptr = sc->dec_pcm;
        u32 out_frames     = dec_n;
        if (io.rate_hz == UMIC_PCM_ALT_RATE && dec_n > 0u) {
            out_frames = umic_resample_44k_to_48k(&sc->resamp, sc->dec_pcm, dec_n,
                                                  sc->rs_pcm, UMIC_PCM_MAX_PERIOD_FRAMES + 128u);
            out_ptr    = sc->rs_pcm;
        }

        if (need_btab && io.mbox && io.ring_va && out_frames > 0u) {
            u32 pushed = umic_btab_push_frames(&sc->feeder, io.mbox, io.ring_va,
                                               out_ptr, out_frames, umic_read_cntvct(), 0u);
            d->slots_pushed += pushed;
        }

        umic_publish_hud(d, &io, mode, dst.peak_l, dst.peak_r, (dst.clip_samples > 0u) ? 1u : 0u);
        umic_natv_poll_keys(d, io.rate_hz);
        if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) == 0u) {
            umic_natv_publish_card(d, mode, io.rate_hz, io.alsa_fmt,
                                   dst.peak_l, dst.peak_r, (dst.clip_samples > 0u) ? 1u : 0u, 0);
        }

        u32 now = umic_now_ms();
        if (mode == UMIC_MODE_TEST_METER && (last_meter_ms == 0u || (now - last_meter_ms) >= 350u)) {
            char mtoast[48];
            umic_format_meter_toast(mtoast, (u32)sizeof(mtoast), peak_l_hold, peak_r_hold, clip_hold, 0u);
            umic_post_toast(d, clip_hold ? UX_PRIO_WARN : UX_PRIO_INFO,
                            clip_hold ? UX_ACCENT_WARN : UX_ACCENT_CYAN, mtoast);
            last_meter_ms = now;
            peak_l_hold = 0u;
            peak_r_hold = 0u;
            clip_hold   = 0u;
        }
    }

    /* Clean teardown: drop & close ALSA FD, disengage BTAB & free DMM, unmap scratch! */
    umic_alsa_close(d, &io);
    umic_avcam_release(&io);
    d->avcam_linked = 0u;
    d->active_mode  = UMIC_MODE_OFF;
    d->link_state   = UMIC_STATE_OFF;
    umic_natv_clear_all(d);
    umic_publish_hud(d, &io, UMIC_MODE_OFF, 0u, 0u, 0u);
    umic_free_scratch(d, sc);
    __atomic_store_n(&d->worker_state, UMIC_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

/* =========================================================================
 * Level 37 Menu Callbacks (Exact Ver. 2.01 ABI + Lock-Free umic_get()!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), noinline, used))
#endif
u32 umic_avail(void) {
    volatile struct umic_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        umic_ensure_labels(d);
    }
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% Lock-Free: 0 svc, 0 bl, 0 blr! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), noinline, used))
#endif
u32 umic_get(void) {
    volatile struct umic_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= UMIC_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < UMIC_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), noinline, used))
#endif
u32 umic_set(u32 idx) {
    volatile struct umic_data *d = D();
    if (d && idx < UMIC_NROWS) {
        __atomic_store_n(&d->staged, idx + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), noinline, used))
#endif
u32 umic_commit(u32 alias) {
    volatile struct umic_data *d = D();
    if (!d) return 0u;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        umic_ensure_labels(d);
    }
    u32 st  = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = UMIC_NROWS;
    for (u32 k = 0u; k < UMIC_NROWS; k++) {
        if (UMIC_ALIASES[k] == alias) { row = k; break; }
    }
    if (row >= UMIC_NROWS && st >= 1u && st <= UMIC_NROWS) {
        row = st - 1u;
    }
    if (row >= UMIC_NROWS) return 0u;

    d->commits++;
    d->last = UMIC_ALIASES[row];
    __atomic_store_n(&d->ui_mode,  row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, row, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_seq,  d->req_seq + 1u, __ATOMIC_RELEASE);

    if (row == UMIC_MODE_OFF) {
        umic_natv_clear_all(d);
        umic_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "USB-C MIC OFF | STOCK MIC");
        return 1u;
    }

    __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
    volatile struct natv_bus *nb = natv_discover_bus((natv_u64)H.base);
    if (nb) {
        (void)natv_clear_pill(nb, NATV_SRC_USB_MIC);
        umic_natv_publish_card(d, row, d->sample_rate, d->alsa_fmt, 0u, 0u, 0u, 1);
        if (__atomic_load_n(&nb->magic, __ATOMIC_ACQUIRE) == NATV_MAGIC) {
            __atomic_store_n(&d->natv_action_seq,
                             (u32)__atomic_load_n(&nb->action_seq, __ATOMIC_ACQUIRE),
                             __ATOMIC_RELEASE);
        }
    }

    u32 ws = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (ws == UMIC_WORKER_STOPPED) {
        u32 exp = UMIC_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &exp, UMIC_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u || !umic_spawn_worker()) {
                __atomic_store_n(&d->worker_state, UMIC_WORKER_STOPPED, __ATOMIC_RELEASE);
                if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) d->err = UMIC_ERR_PTHREAD;
            }
        }
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), noinline, used))
#endif
u32 umic_cond(void) {
    volatile struct umic_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        umic_ensure_labels(d);
    }
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean L38 Put-Back hook invoked by reclaim_pb_loader at H+0x34 BEFORE unmapping pb_block! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), noinline, used))
#endif
void umic_putback(void) {
    volatile struct umic_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_mode, UMIC_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_mode,  UMIC_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u,            __ATOMIC_RELEASE);
    for (u32 step = 0u; step < 40u; step++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == UMIC_WORKER_STOPPED) {
            break;
        }
        umic_sleep_ms(10u);
    }
    umic_natv_clear_all(d);
}
