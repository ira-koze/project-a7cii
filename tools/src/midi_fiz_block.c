/*
 * midi_fiz_block.c -- Wave 43 Track 4: Zero-Motor USB-C MIDI / HID Cinema FIZ Deck (`midi_fiz_c2_v1`)
 *                     Freestanding AArch64 PIC Block (Levels 36/37/38)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, Linux 4.9.337-scel+ Cortex-A53)
 *
 * Exclusive Ver. 2.01 Donor Allocation (0 Collisions, 0 Live-Container Leaks):
 *   - Donor Leaf : didx = 0x0319, LEAF_VA = 0x05A3C4B8, grp = 780 (in 0x3DF8D40), sid = 0x0730,
 *                  en9 = 0 -> 1, 0 Tab 0..7 refs, 0 live twins, scr = (0x02E1, 0x04B7), stmv = 0101 native,
 *                  +0x48 = 0x00010000, nrows = 2 -> 6, stock commit = 0x01C2A9EC.
 *   - Dead Rows  : 6 orphan sole-owned rows from didx = 0x059B r[2..7] (0 Tab refs, 0 parents)
 *                  (ROW_BASE_VA = 0x059A19B8, aliases 1514..1519, RB-tree 416 -> 780).
 *   - Kmods      : Signed Ver. 2.01 `/usr/kmod/` chain loaded via `SYS_finit_module` (0 rmmod!):
 *                  xhci-hcd -> xhci-plat-hcd -> soundcore -> snd -> snd-timer -> snd-seq-device ->
 *                  snd-rawmidi -> snd-usbmidi-lib -> snd-pcm -> snd-hwdep -> snd-usb-audio +
 *                  input -> usbhid.
 *   - Controls   : E-mount Focus Pull (`PID 0x4020` + `PID 0x414D` + `FCRK` A/B hard stops),
 *                  Iris Dial (`PID 0x40AE`), ISO (`PID 0x4029` volatile), Shutter (`PID 0x401C`),
 *                  WB Kelvin (`PID 0x4006` volatile), Recipes (`FRCP`), Scopes (`SCOP`),
 *                  Movie REC (OSAL `0x1C`) / Stills S2 (`PID 0x4038`/`0x4039`).
 *   - SD Config  : Optional `/PRIVATE/CINEMALAB/MIDI.CFG` via strict 0-NAND `libInfraFsys.so`
 *                  (`/dev/mmcaa` + `0x07E5D0F8` + `Fsys_GetMountDrives`, fail-closed if drv==0).
 *   - UI Surface : Unified `NATV` v1 (`NATV_SRC_MIDI_FIZ = 59u`):
 *                  Row 1 RO Center Card, Row 2/3 Corner Pill `"MIDI FIZ * ACTIVE"`,
 *                  Row 4 Bottom Ruler Strip (`NATV_F_RULER_MODE`), Row 5 RO CC Strip (`[MENU]` minimize).
 *   - Safety     : 0 NAND, 0 NVRAM, 0 `/tmp/`, 0 ADRP, 0 LSE, 0 FP/SIMD, 0 ABS64/RELATIVE,
 *                  0 Section 1B internal string ptrs, 0 B AP/CP RX cave, lock-free `mfiz_get()`,
 *                  clean Row 0 Off & L38 `mfiz_putback()` at `H+0x34`!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "midi_fiz_core.h"

typedef mf_u8  u8;
typedef mf_u16 u16;
typedef mf_i16 i16;
typedef mf_u32 u32;
typedef mf_i32 i32;
typedef mf_u64 u64;
typedef mf_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u32   (*ipc_seq_fn_t)(void);
typedef void  (*prop_notify_t)(u32 prop_id);
typedef void  (*prop_flush_t)(void);
typedef u32   (*peer_commit_t)(u32 alias);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

/* Verified Ver. 2.01 Cetus IPC structs */
struct mfiz_ipc_414d_out {
    u32 err;
    u32 pos;
    u32 lens_id;
    u32 extra[5];
};
struct mfiz_ipc_4020_in {
    u32 seq_hdr;
    u32 dir;   /* 0=Far, 1=Near */
    u32 step;  /* 1..64 */
};
struct mfiz_ipc_40ae_in {
    u32 seq_hdr;
    u32 pad4;
    u32 dir;   /* 0=open/brighter, 1=close/darker */
};
struct mfiz_ipc_401c_in {
    u32 seq_hdr;
    u32 steps; /* 1..4 */
    u32 dir;   /* 0=brighter, 1=darker */
};
struct mfiz_ipc_s2_in {
    u32 seq_hdr;
    u32 arg1;
    u32 arg2;
};
struct mfiz_ipc_4006_in {
    u32 seq_hdr;
    u32 wb_mode;         /* 11 = Color Temp */
    i32 wb_ab;
    i32 wb_gm;
    u32 kelvin;          /* 2500..9900 K */
    u32 awb_prio;
    u8  custom_flag;
    u8  pad19[3];
    u32 custom_slot;
    u8  custom_data[48];
    u32 pad50;
    u32 pad54;
    u32 custom_valid;
};
_Static_assert(sizeof(struct mfiz_ipc_4006_in) == 0x5cu, "mfiz_ipc_4006_in must be 0x5c B");

typedef void (*mfiz_ipc_414d_fn_t)(const u32 *seq_in, struct mfiz_ipc_414d_out *out);
typedef void (*mfiz_ipc_4020_fn_t)(const struct mfiz_ipc_4020_in *in, u32 *out_err);
typedef void (*mfiz_ipc_40ae_fn_t)(const struct mfiz_ipc_40ae_in *in, u32 *out_err);
typedef void (*mfiz_ipc_401c_fn_t)(const struct mfiz_ipc_401c_in *in, u32 *out_err);
typedef void (*mfiz_ipc_4029_fn_t)(const u32 in15[15], u32 *out_err);
typedef void (*mfiz_ipc_4006_fn_t)(const struct mfiz_ipc_4006_in *in, u32 *out_err);
typedef void (*mfiz_ipc_s2_fn_t)(const struct mfiz_ipc_s2_in *in, u32 *out_err);

struct mfiz_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[32];
};

#ifndef HOST_TEST
#include "midi_fiz_pool.h"
#else
#ifndef MFIZ_NLABELS
#define MFIZ_NLABELS  7u
#define MFIZ_LEAF_SID 0x0730u
static const u32 MFIZ_ALIASES[MFIZ_NROWS] = { 1514u, 1515u, 1516u, 1517u, 1518u, 1519u };
#endif
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"

#define MFIZ_WORKER_STOPPED     0u
#define MFIZ_WORKER_STARTING    1u
#define MFIZ_WORKER_RUNNING     2u

/* Linux AArch64 syscalls */
#define MFIZ_AT_FDCWD           (-100L)
#define MFIZ_O_RDONLY           0L
#define MFIZ_O_RDWR             2L
#define MFIZ_O_NONBLOCK         0x0800L
#define MFIZ_NR_OPENAT          56L
#define MFIZ_NR_CLOSE           57L
#define MFIZ_NR_READ            63L
#define MFIZ_NR_PWRITE64        68L
#define MFIZ_NR_NANOSLEEP       101L
#define MFIZ_NR_INIT_MODULE     105L
#define MFIZ_NR_CLOCK_GETTIME   113L
#define MFIZ_NR_MUNMAP          215L
#define MFIZ_NR_MMAP            222L
#define MFIZ_NR_FINIT_MODULE    273L

#define MFIZ_ERRNO_EAGAIN       11
#define MFIZ_ERRNO_EEXIST       17
#define MFIZ_ERRNO_ENODEV       19
#define MFIZ_ERRNO_ENOSYS       38

#define MFIZ_FSYS_O_RDONLY      0x01u

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct mfiz_hdr {
    u32 magic, version; /* +0x00: 'MFIZ', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: mfiz_worker_main */
    u32 e_putback;      /* +0x34: mfiz_putback (L38 clean teardown) */
    u32 hud_magic;      /* +0x38: 'MFIZ' */
    u32 hud_data_off;   /* +0x3c: MFIZ_HUD_DATA_OFF (0x0200u) */
};
_Static_assert(sizeof(struct mfiz_hdr) == 0x40u, "mfiz_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct mfiz_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct mfiz_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct mfiz_hdr, e_putback)    == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct mfiz_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct mfiz_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/* 4 KB anonymous RW volatile state page (H.data) */
struct mfiz_data {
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
    u32 dev_card;        /* dw[13] +0x34 */
    u32 msgs_rx;         /* dw[14] +0x38 */
    u32 focus_cmds;      /* dw[15] +0x3c */
    u32 ctrl_cmds;       /* dw[16] +0x40 */
    u32 rec_toggles;     /* dw[17] +0x44 */
    u32 ab_valid;        /* dw[18] +0x48 */
    u32 mmap_live;       /* dw[19] +0x4c: MUST be 0 when Off / L38! */

    /* 0x50+: Extended runtime state */
    u32 ui_mode;         /* +0x50: lock-free mfiz_get() return */
    u32 req_seq;         /* +0x54 */
    u32 req_seen;        /* +0x58 */
    u32 worker_spawns;   /* +0x5c */
    u32 worker_exits;    /* +0x60 */
    u32 midi_fd_open;    /* +0x64: 1 while /dev/snd/midiC*D0 is open, 0 when closed */
    u32 kmod_loaded_cnt; /* +0x68 */
    u32 cfg_loaded;      /* +0x6c */
    u32 cfg_keys;        /* +0x70 */
    u32 fsys_inited;     /* +0x74 */
    u32 fsys_avail;      /* +0x78 */
    u32 fsys_drv;        /* +0x7c */
    u32 last_status;     /* +0x80 */
    u32 last_cc;         /* +0x84 */
    u32 last_val;        /* +0x88 */
    u32 last_val14;      /* +0x8c */
    u32 dev_sub;         /* +0x90 */
    u32 toasts_posted;   /* +0x94 */
    u32 redraw_calls;    /* +0x98 */
    u32 natv_minimized;  /* +0x9c */
    u32 natv_action_seq; /* +0xa0 */
    u32 pad_align0;      /* +0xa4 */
    u64 libobj_base;     /* +0xa8 */
    void *fsys_fn[5];    /* +0xb0..+0xd7 */
    char dev_path[28];   /* +0xd8..+0xf3 */
    char card_name[20];  /* +0xf4..+0x107 */
    char cfg_path[40];   /* +0x108..+0x12f */
    char last_toast[48]; /* +0x130..+0x15f */
    u64 rec_labels[2u * MFIZ_NLABELS]; /* +0x160..+0x1cf (112 B) */

    u8  pad_to_hud[MFIZ_HUD_DATA_OFF - 0x1d0u];

    /* +0x0200..+0x023F: Lock-free HUD peer telemetry ('MFIZ' v1, 64 B) */
    struct mfiz_hud_telemetry hud;

    /* +0x0240+: Runtime parser, config, focus damper & router (strictly off stack!) */
    struct mfiz_cfg            cfg;
    struct mfiz_midi_parser    parser;
    struct mfiz_focus_smoother focus;
    struct mfiz_router_state   router;
};
_Static_assert(__builtin_offsetof(struct mfiz_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct mfiz_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct mfiz_data, mmap_live)    == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct mfiz_data, hud)          == MFIZ_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct mfiz_data) <= 4096u, "mfiz_data must fit in 4 KB page");

/* Lazy 8 KB anonymous mmap scratch: allocated ONLY while worker active, unmapped on Off/L38! */
struct mfiz_scratch {
    char proc_buf[4096];
    char cfg_buf[2048];
    u8   midi_rx[256];
};
#define MFIZ_SCRATCH_MMAP_BYTES (((sizeof(struct mfiz_scratch)) + 4095ULL) & ~4095ULL)

void *mfiz_worker_main(void *arg);

/*
 * Exact Ver. 2.01 USB-C MIDI + HID kernel module dependency load order
 * (verified from ELF `.modinfo` of all 13 `.ko` files in `nflasha15_unpacked/kmod/`):
 * Packed NUL-delimited literals -> 0 ABS64 ptrs, 0 padded 64-bit slots, 100% Section 1B clean!
 */
#define MFIZ_N_KMODS 13u
static const char MFIZ_KMOD_NAMES_Z[] =
    "xhci-hcd.ko\0xhci-plat-hcd.ko\0soundcore.ko\0snd.ko\0snd-timer.ko\0"
    "snd-seq-device.ko\0snd-rawmidi.ko\0snd-usbmidi-lib.ko\0snd-pcm.ko\0"
    "snd-hwdep.ko\0snd-usb-audio.ko\0input.ko\0usbhid.ko\0";

static const char MFIZ_KMOD_PROC_Z[] =
    "xhci_hcd\0xhci_plat_hcd\0soundcore\0snd\0snd_timer\0"
    "snd_seq_device\0snd_rawmidi\0snd_usbmidi_lib\0snd_pcm\0"
    "snd_hwdep\0snd_usb_audio\0input\0usbhid\0";

static const char *mfiz_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) { while (*tbl != '\0') tbl++; tbl++; idx--; }
    return tbl;
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
static const volatile struct mfiz_hdr H = {
    MFIZ_MAGIC, MFIZ_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, MFIZ_NROWS, 0u, 0u,
    MFIZ_MAGIC, MFIZ_HUD_DATA_OFF
};

#define D()              ((volatile struct mfiz_data *)(u64)H.data)
#define APPFW_FN(T, OFF) ((T)(H.base + (u64)(OFF)))
static inline natv_u64 mfiz_appfw_base(void) { return (natv_u64)H.base; }

static inline i64 mfiz_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void mfiz_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)mfiz_sc6(MFIZ_NR_NANOSLEEP, (i64)(u64)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u32 mfiz_now_ms(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (mfiz_sc6(MFIZ_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (i64)(u64)&ts, 0L, 0L, 0L, 0L) != 0) {
        return 0u;
    }
    return (u32)((u64)ts.sec * 1000ULL + (u64)ts.nsec / 1000000ULL);
}

static int mfiz_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *mfiz_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    if (!mfiz_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static int mfiz_cetus_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

static u32 mfiz_read_sysmode(void) {
    if (!mfiz_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static void mfiz_request_redraw(volatile struct mfiz_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!mfiz_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 5u)) return;
    volatile u32 *st = (volatile u32 *)(H.base + APPFW_DRAW_STATE_B_OFF);
    u32 cur = __atomic_load_n(st, __ATOMIC_ACQUIRE);
    if (cur == 2u || cur == 3u) {
        (void)__atomic_compare_exchange_n(st, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
        if (d) d->redraw_calls++;
    }
}

static i64 mfiz_sys_open(const char *path, i64 flags) {
    return mfiz_sc6(MFIZ_NR_OPENAT, MFIZ_AT_FDCWD, (i64)(u64)path, flags, 0L, 0L, 0L);
}
static i64 mfiz_sys_read(int fd, void *buf, u32 len) {
    return mfiz_sc6(MFIZ_NR_READ, (i64)fd, (i64)(u64)buf, (i64)len, 0L, 0L, 0L);
}
static void mfiz_sys_close(int fd) {
    if (fd >= 0) (void)mfiz_sc6(MFIZ_NR_CLOSE, (i64)fd, 0L, 0L, 0L, 0L, 0L);
}

static struct mfiz_scratch *mfiz_alloc_scratch(volatile struct mfiz_data *d) {
    i64 p = mfiz_sc6(MFIZ_NR_MMAP, 0L, (i64)MFIZ_SCRATCH_MMAP_BYTES,
                     3L /* PROT_RW */, 0x22L /* MAP_PRIVATE|MAP_ANONYMOUS */, -1L, 0L);
    if (p < 0 || (u64)p < 0x10000ULL) return (struct mfiz_scratch *)0;
    if (d) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (struct mfiz_scratch *)(u64)p;
}

static void mfiz_free_scratch(volatile struct mfiz_data *d, struct mfiz_scratch *sc) {
    if (!sc) return;
    (void)mfiz_sc6(MFIZ_NR_MUNMAP, (i64)(u64)sc, (i64)MFIZ_SCRATCH_MMAP_BYTES, 0L, 0L, 0L, 0L);
    if (d && d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

/* Load a signed Ver. 2.01 kernel module via SYS_finit_module (0 rmmod, 0 NAND writes!) */
static int mfiz_sys_load_ko_fd(int fd) {
    static const char s_empty[] = "";
    i64 r = mfiz_sc6(MFIZ_NR_FINIT_MODULE, (i64)fd, (i64)(u64)s_empty, 0L, 0L, 0L, 0L);
    if (r == 0 || r == -MFIZ_ERRNO_EEXIST) return 1;
    if (r != -MFIZ_ERRNO_ENOSYS) return 0;

    const u64 cap = 512ULL * 1024ULL;
    i64 buf = mfiz_sc6(MFIZ_NR_MMAP, 0L, (i64)cap, 3L, 0x22L, -1L, 0L);
    if (buf < 0 || (u64)buf < 0x10000ULL) return 0;
    u64 tot = 0ULL;
    while (tot < cap) {
        i64 rd = mfiz_sys_read(fd, (void *)(u64)(buf + (i64)tot), (u32)(cap - tot));
        if (rd <= 0) break;
        tot += (u64)rd;
    }
    int ok = 0;
    if (tot > 0ULL && tot < cap) {
        i64 ir = mfiz_sc6(MFIZ_NR_INIT_MODULE, buf, (i64)tot, (i64)(u64)s_empty, 0L, 0L, 0L);
        if (ir == 0 || ir == -MFIZ_ERRNO_EEXIST) ok = 1;
    }
    (void)mfiz_sc6(MFIZ_NR_MUNMAP, buf, (i64)cap, 0L, 0L, 0L, 0L);
    return ok;
}

static void mfiz_post_toast(volatile struct mfiz_data *d, u32 prio, u32 accent, const char *msg) {
    if (!d || !msg) return;
    (void)mfiz_app_str((char *)d->last_toast, 0u, 48u, msg);
    if (ux_post_toast(H.base, NATV_SRC_MIDI_FIZ, prio, accent, 2000u, UX_TF_REPLACE_SRC, msg)) {
        d->toasts_posted++;
    }
}

/* =========================================================================
 * Strict 0-NAND libInfraFsys.so Read-Only SD Loader (`<drv>:/PRIVATE/CINEMALAB/MIDI.CFG`)
 * ========================================================================= */
__attribute__((noinline))
static void mfiz_fsys_init(volatile struct mfiz_data *d) {
    if (d->fsys_inited) return;
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0"
        "Fsys_Open\0"           "Fsys_Close\0" "Fsys_Read\0\xFF";
    static const u32 plt_offs[5] = {
        0u, 0x0165d660u, 0x0165e3f0u, 0x0165fa20u, 0x0165dcc0u
    };
    for (u32 i = 0u; i < 5u; i++) {
        d->fsys_fn[i] = mfiz_safe_dlsym(mfiz_zstr_nth(syms_z, i));
    }
    for (u32 i = 1u; i < 5u; i++) {
        if (!d->fsys_fn[i] && H.base >= 0x10000ULL &&
            *(const volatile u32 *)(H.base + (u64)plt_offs[i] + 12ULL) == 0xD61F0220u) {
            d->fsys_fn[i] = (void *)(H.base + (u64)plt_offs[i]);
        }
    }
    u32 any_fsys = (d->fsys_fn[0] || d->fsys_fn[1] || d->fsys_fn[2] ||
                    d->fsys_fn[3] || d->fsys_fn[4]) ? 1u : 0u;
    u32 all_fsys = (d->fsys_fn[1] && d->fsys_fn[2] &&
                    d->fsys_fn[3] && d->fsys_fn[4]) ? 1u : 0u;
    d->fsys_avail  = all_fsys ? 1u : (any_fsys ? 2u : 0u);
    d->fsys_inited = 1u;
}

__attribute__((noinline))
static u32 mfiz_hw_read_midi_cfg(volatile struct mfiz_data *d, char *out_buf, u32 cap) {
    if (!d || !out_buf || cap == 0u) return 0u;
    mfiz_fsys_init(d);
    if (d->fsys_avail == 2u) {
        /* Partial libInfraFsys.so -> FAIL CLOSED (0 NAND, 0 POSIX fallback!) */
        return 0u;
    }
    if (d->fsys_avail == 1u) {
        int have_mask = (d->fsys_fn[0] != (void *)0) ? 1 : 0;
        u32 mask = have_mask ? ((u32 (*)(void))d->fsys_fn[0])() : 0u;
        int (*gdl)(const char *) = (int (*)(const char *))d->fsys_fn[1];
        char drv = mfiz_fsys_probe_removable(gdl, mask, have_mask);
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
                /* Reject internal NAND /dev/nflash*; allow Ver. 2.01 removable /nondev/rm1..3 & /dev/mmc* */
                int is_forb = (sdev[0] == '/' && sdev[1] == 'd' && sdev[2] == 'e' && sdev[3] == 'v' &&
                               sdev[4] == '/' && sdev[5] == 'n' && sdev[6] == 'f');
                if (is_forb) continue;
                char sdrv = mfiz_fsys_validate_one((int)sl[0x19u], mask, slot_chk_mask);
                if (sdrv == 0) continue;
                u32 mtype = *(const volatile u32 *)(sl + 0x1cu);
                u32 st28  = *(const volatile u32 *)(sl + 0x28u);
                if (mtype == 3u || mtype == 9u || mfiz_fsys_is_removable_dev(sdev)) {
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
        if (drv == 0) return 0u; /* Fail closed: 0 NAND! */

        static const char rel_p[] = ":/PRIVATE/CINEMALAB/MIDI.CFG";
        d->cfg_path[0] = drv;
        u32 p = 1u;
        for (u32 i = 0u; rel_p[i] && p + 1u < sizeof(d->cfg_path); i++) d->cfg_path[p++] = rel_p[i];
        d->cfg_path[p] = '\0';

        void *fh = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[2])((const char *)d->cfg_path, &fh, MFIZ_FSYS_O_RDONLY) != 0 || !fh) {
            return 0u;
        }
        u32 total = 0u;
        while (total < cap) {
            int r = ((int (*)(void *, void *, int))d->fsys_fn[4])(fh, out_buf + total, (int)(cap - total));
            if (r <= 0) break;
            total += (u32)r;
        }
        (void)((int (*)(void *))d->fsys_fn[3])(fh);
        return total;
    }

    /* POSIX fallback strictly ONLY when libInfraFsys.so is absent (host/QEMU) */
    static const char cands_z[] =
        "/mnt/sd/PRIVATE/CINEMALAB/MIDI.CFG\0"
        "/mnt/sd0/PRIVATE/CINEMALAB/MIDI.CFG\0"
        "/mnt/sd1/PRIVATE/CINEMALAB/MIDI.CFG\0";
    for (u32 i = 0u; i < 3u; i++) {
        i64 fd = mfiz_sys_open(mfiz_zstr_nth(cands_z, i), MFIZ_O_RDONLY);
        if (fd >= 0) {
            u32 total = 0u;
            while (total < cap) {
                i64 r = mfiz_sys_read((int)fd, out_buf + total, cap - total);
                if (r <= 0) break;
                total += (u32)r;
            }
            mfiz_sys_close((int)fd);
            return total;
        }
    }
    return 0u;
}

/* =========================================================================
 * Ver. 2.01 Camera Hardware Dispatchers (0 NVRAM, Prologue-Guarded!)
 * ========================================================================= */
static u32 mfiz_next_seq_hdr(void) {
    if (mfiz_prologue_ok(H.base, APPFW_IPC_SEQ_FN, G_IPC_SEQ, 6u)) {
        return APPFW_FN(ipc_seq_fn_t, APPFW_IPC_SEQ_FN)();
    }
    return 0u;
}

/* 1. Read Focus Rack (FCRK) A & B marks lock-free via donor leaf 0x05A7F400 */
static int mfiz_hw_read_ab_marks(u32 *out_a, u32 *out_b, u32 *out_lens_id) {
    if (out_a) *out_a = 0u;
    if (out_b) *out_b = 0u;
    if (out_lens_id) *out_lens_id = 0u;
    if (H.base < 0x10000ULL) return 0;
    u64 fn_va = *(const volatile u64 *)(H.base + MFIZ_FCRK_LEAF_VA + 0xA8ULL);
    if (fn_va < 0x10000ULL) return 0;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != MFIZ_FCRK_MAGIC || h32[1] != 1u || h64[1] != H.base) return 0;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0;
    u32 ha = __atomic_load_n((const volatile u32 *)(dp + MFIZ_FCRK_HAS_A_OFF), __ATOMIC_ACQUIRE);
    u32 hb = __atomic_load_n((const volatile u32 *)(dp + MFIZ_FCRK_HAS_B_OFF), __ATOMIC_ACQUIRE);
    if (!ha || !hb) return 0;
    u32 pa = __atomic_load_n((const volatile u32 *)(dp + MFIZ_FCRK_POS_A_OFF), __ATOMIC_ACQUIRE);
    u32 pb = __atomic_load_n((const volatile u32 *)(dp + MFIZ_FCRK_POS_B_OFF), __ATOMIC_ACQUIRE);
    u32 lid = __atomic_load_n((const volatile u32 *)(dp + MFIZ_FCRK_LENS_ID_OFF), __ATOMIC_ACQUIRE);
    if (pa == pb) return 0;
    if (out_a) *out_a = pa;
    if (out_b) *out_b = pb;
    if (out_lens_id) *out_lens_id = lid;
    return 1;
}

/* 2. Query current E-mount focus position via PID 0x414D (0x034CF548) */
static int mfiz_hw_read_focus_pos(u32 *out_pos, u32 *out_lens_id) {
    if (!mfiz_cetus_ready()) return 0;
    if (!mfiz_prologue_ok(H.base, APPFW_PID_414D, G_PID_414D, 8u)) return 0;
    u32 seq = 0u;
    struct mfiz_ipc_414d_out out;
    u8 *p = (u8 *)&out;
    for (u32 i = 0u; i < (u32)sizeof(out); i++) p[i] = 0u;
    out.err = 1u;
    APPFW_FN(mfiz_ipc_414d_fn_t, APPFW_PID_414D)(&seq, &out);
    if (out.err != 0u) return 0;
    if (out_pos)     *out_pos     = out.pos;
    if (out_lens_id) *out_lens_id = out.lens_id;
    return 1;
}

/* 3. Drive E-mount Focus Pull via PID 0x4020 (0x034CF348, bounded step 1..64) */
__attribute__((noinline))
static int mfiz_hw_focus_step(u32 dir, u32 step) {
    if (!mfiz_cetus_ready()) return 0;
    if (step == 0u) return 0;
    if (step > MFIZ_FOCUS_STEP_MAX) step = MFIZ_FOCUS_STEP_MAX;
    if (!mfiz_prologue_ok(H.base, APPFW_PID_4020, G_PID_4020, 8u)) return 0;
    struct mfiz_ipc_4020_in in;
    in.seq_hdr = mfiz_next_seq_hdr();
    in.dir     = dir ? 1u : 0u;
    in.step    = step;
    u32 err = 1u;
    APPFW_FN(mfiz_ipc_4020_fn_t, APPFW_PID_4020)(&in, &err);
    return (err == 0u) ? 1 : 0;
}

/* 4. Step Aperture / Iris Dial via PID 0x40AE (0x034CC108, sequence_set_iris_dial, 0 NVRAM!) */
__attribute__((noinline))
static int mfiz_hw_iris_step(u32 dir, u32 steps) {
    if (!mfiz_cetus_ready() || steps == 0u) return 0;
    if (steps > MFIZ_IRIS_MAX_STEPS) steps = MFIZ_IRIS_MAX_STEPS;
    if (!mfiz_prologue_ok(H.base, APPFW_PID_40AE, G_PID_40AE, 8u)) return 0;
    u32 ok_any = 0u;
    for (u32 i = 0u; i < steps; i++) {
        struct mfiz_ipc_40ae_in in;
        in.seq_hdr = mfiz_next_seq_hdr();
        in.pad4    = 0u;
        in.dir     = dir ? 1u : 0u;
        u32 err = 1u;
        APPFW_FN(mfiz_ipc_40ae_fn_t, APPFW_PID_40AE)(&in, &err);
        if (err == 0u) ok_any = 1u;
    }
    return (int)ok_any;
}

/* 5. Volatile ISO Setter via PID 0x4029 (0x034CD088) + Volatile Model Sync (0 NVRAM!) */
__attribute__((noinline))
static int mfiz_hw_set_iso(u32 iso_idx) {
    if (iso_idx > 41u || !mfiz_cetus_ready()) return 0;
    if (!mfiz_prologue_ok(H.base, APPFW_PID_4029, G_PID_4029, 8u) ||
        !mfiz_prologue_ok(H.base, APPFW_ISO_FN,   G_ISO,      5u)) {
        return 0;
    }
    if (*(const volatile u8 *)(H.base + APPFW_ISO_INHIBIT_OFF) != 0u) return 0;

    u32 in[15];
    in[0]  = mfiz_next_seq_hdr();
    in[1]  = iso_idx;
    in[2]  = *(const volatile u32 *)(H.base + APPFW_ISO_AUTO_MIN_OFF);
    in[3]  = *(const volatile u32 *)(H.base + APPFW_ISO_AUTO_MAX_OFF);
    in[4]  = *(const volatile u32 *)(H.base + APPFW_ISO_FLASH_MIN_OFF);
    in[5]  = *(const volatile u32 *)(H.base + APPFW_ISO_FLASH_MAX_OFF);
    in[6]  = *(const volatile u32 *)(H.base + APPFW_ISO_P6_OFF);
    in[7]  = *(const volatile u32 *)(H.base + APPFW_ISO_MINSS_MODE_OFF);
    in[8]  = *(const volatile u32 *)(H.base + APPFW_ISO_MINSS_VAL_OFF);
    in[9]  = *(const volatile u32 *)(H.base + APPFW_ISO_P9_OFF);
    in[10] = *(const volatile u32 *)(H.base + APPFW_ISO_P10_OFF);
    in[11] = *(const volatile u32 *)(H.base + APPFW_ISO_P11_OFF);
    in[12] = *(const volatile u32 *)(H.base + APPFW_ISO_P12_OFF);
    in[13] = *(const volatile u32 *)(H.base + APPFW_ISO_P13_OFF);
    in[14] = *(const volatile u32 *)(H.base + APPFW_ISO_P14_OFF);

    u32 err = 1u;
    APPFW_FN(mfiz_ipc_4029_fn_t, APPFW_PID_4029)(in, &err);
    if (err != 0u) return 0;

    *(volatile u32 *)(H.base + APPFW_ISO_OFF)        = iso_idx;
    *(volatile u32 *)(H.base + APPFW_ISO_SHADOW_OFF) = iso_idx;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) >= 0x10000ULL &&
        mfiz_prologue_ok(H.base, APPFW_PROP_NOTIFY1,  G_PROP_NOTIFY1, 8u) &&
        mfiz_prologue_ok(H.base, APPFW_PROP_NOTIFY2,  G_PROP_NOTIFY2, 2u) &&
        mfiz_prologue_ok(H.base, APPFW_PROP_FLUSH_FN, G_PROP_FLUSH,   8u)) {
        APPFW_FN(prop_notify_t, APPFW_PROP_NOTIFY1)(0x063Bu);
        APPFW_FN(prop_notify_t, APPFW_PROP_NOTIFY2)(0x063Bu);
        APPFW_FN(prop_flush_t,  APPFW_PROP_FLUSH_FN)();
    }
    return 1;
}

/* 6. Step Shutter Speed via PID 0x401C (0x034CD208, 0 NVRAM!) */
__attribute__((noinline))
static int mfiz_hw_shutter_step(u32 dir, u32 steps) {
    if (!mfiz_cetus_ready() || steps == 0u) return 0;
    if (steps > MFIZ_SHUTTER_MAX_STEPS) steps = MFIZ_SHUTTER_MAX_STEPS;
    if (!mfiz_prologue_ok(H.base, APPFW_PID_401C, G_PID_401C, 8u)) return 0;
    struct mfiz_ipc_401c_in in;
    in.seq_hdr = mfiz_next_seq_hdr();
    in.steps   = steps;
    in.dir     = dir ? 1u : 0u;
    u32 err = 1u;
    APPFW_FN(mfiz_ipc_401c_fn_t, APPFW_PID_401C)(&in, &err);
    return (err == 0u) ? 1 : 0;
}

/* 7. Volatile WB Kelvin Setter via PID 0x4006 (0x034CCE88, 0 NVRAM!) */
__attribute__((noinline))
static int mfiz_hw_set_wb_kelvin(u32 kelvin) {
    if (!mfiz_cetus_ready() || kelvin < MFIZ_WB_KELVIN_MIN || kelvin > MFIZ_WB_KELVIN_MAX) return 0;
    if (!mfiz_prologue_ok(H.base, APPFW_PID_4006, G_PID_4006, 8u)) return 0;
    struct mfiz_ipc_4006_in req;
    u8 *p = (u8 *)&req;
    for (u32 i = 0u; i < (u32)sizeof(req); i++) p[i] = 0u;
    req.seq_hdr = mfiz_next_seq_hdr();
    req.wb_mode = 11u; /* Color Temp */
    req.kelvin  = kelvin;
    u32 err = 1u;
    APPFW_FN(mfiz_ipc_4006_fn_t, APPFW_PID_4006)(&req, &err);
    return (err == 0u) ? 1 : 0;
}

/* 8. Peer Recipe / Scope Commit (lock-free peer discovery via leaf +0xA8) */
static int mfiz_hw_commit_peer(u64 leaf_va, u32 magic, u32 max_ver, u32 avail_idx, u32 commit_idx, u32 alias) {
    if (H.base < 0x10000ULL) return 0;
    u64 fn_va = *(const volatile u64 *)(H.base + leaf_va + 0xA8ULL);
    if (fn_va < 0x10000ULL) return 0;
    if (fn_va >= H.base && fn_va < H.base + 0x08000000ULL) return 0;
    u64 blk = fn_va & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != magic || h32[1] < 1u || h32[1] > max_ver || h64[1] != H.base) return 0;
    if (blk + (u64)h32[avail_idx] != fn_va) return 0;
    u32 e_commit = h32[commit_idx];
    if (e_commit < 0x40u || e_commit >= 0x10000u || (e_commit & 3u) != 0u) return 0;
    peer_commit_t fn = (peer_commit_t)(blk + (u64)e_commit);
    return fn(alias) ? 1 : 0;
}

/* 9. REC Toggle (Movie: OSAL Key 0x1C; Stills: PID 0x4038/0x4039 S2 pulse) */
__attribute__((noinline))
static int mfiz_hw_toggle_rec(void) {
    if (!mfiz_cetus_ready()) return 0;
    u32 sm = mfiz_read_sysmode();
    if (sm == MFIZ_SYSMODE_STILLS) {
        if (!mfiz_prologue_ok(H.base, APPFW_PID_4038, G_PID_4038, 6u) ||
            !mfiz_prologue_ok(H.base, APPFW_PID_4039, G_PID_4039, 6u)) {
            return 0;
        }
        struct mfiz_ipc_s2_in i38 = { 0u, 0u, 0u };
        struct mfiz_ipc_s2_in i39 = { 0u, 0u, 0u };
        u32 e1 = 1u, e2 = 1u;
        APPFW_FN(mfiz_ipc_s2_fn_t, APPFW_PID_4038)(&i38, &e1);
        mfiz_sleep_ms(45u);
        APPFW_FN(mfiz_ipc_s2_fn_t, APPFW_PID_4039)(&i39, &e2);
        return (e1 == 0u && e2 == 0u) ? 1 : 0;
    }
    /* Movie mode (or default): Ver. 2.01 OSAL Key 0x1C STARTSTOP pulse */
    if (*(const volatile u64 *)(H.base + APPFW_OSAL_VALLOC_GOT) < 0x10000ULL ||
        *(const volatile u64 *)(H.base + APPFW_OSAL_SND_GOT)    < 0x10000ULL ||
        *(const volatile u64 *)(H.base + APPFW_OSAL_FREE_GOT)   < 0x10000ULL ||
        !mfiz_prologue_ok(H.base, APPFW_OSAL_VALLOC, G_OSAL_VALLOC, 4u) ||
        !mfiz_prologue_ok(H.base, APPFW_OSAL_SND,    G_OSAL_SND,    4u) ||
        !mfiz_prologue_ok(H.base, APPFW_OSAL_FREE,   G_OSAL_FREE,   4u)) {
        return 0;
    }
    mfiz_osal_valloc_t fn_alloc = APPFW_FN(mfiz_osal_valloc_t, APPFW_OSAL_VALLOC);
    mfiz_osal_snd_t    fn_snd   = APPFW_FN(mfiz_osal_snd_t,    APPFW_OSAL_SND);
    mfiz_osal_free_t   fn_free  = APPFW_FN(mfiz_osal_free_t,   APPFW_OSAL_FREE);
    for (u32 phase = 0u; phase < 2u; phase++) {
        if (!mfiz_osal_send_key_pulse(fn_alloc, fn_snd, fn_free,
                                      MFIZ_KEY_TACT_STARTSTOP, (phase == 0u) ? 1u : 0u)) {
            return 0;
        }
        if (phase == 0u) mfiz_sleep_ms(40u);
    }
    return 1;
}

/* =========================================================================
 * Runtime Label Registration (libObj mktext + /proc/self/mem pwrite64)
 * ========================================================================= */
static u64 mfiz_resolve_libobj_base(volatile struct mfiz_data *d) {
    if (d->libobj_base >= 0x10000ULL) return d->libobj_base;
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    void *a = mfiz_safe_dlsym(s_inst);
    if (!a || (u64)a <= (u64)LIBOBJ_INST) return 0ULL;
    u64 lb = (u64)a - (u64)LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 0ULL;
    if (!mfiz_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 0ULL;
    d->libobj_base = lb;
    return lb;
}

__attribute__((noinline))
static u32 mfiz_label_init_once(volatile struct mfiz_data *d) {
    static const char s_pm[] = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 lb = mfiz_resolve_libobj_base(d);
    if (!lb) return 2u;
    if (!mfiz_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 4u)) return 2u;

    u64 impl = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    if (impl < 0x10000ULL) return 3u;
    u64 table = *(const volatile u64 *)(impl + 0x20ULL);
    if (table < 0x10000ULL) return 3u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[MFIZ_NLABELS];
    for (u32 i = 0u; i < MFIZ_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + MFIZ_LABELS[i].va_a);
        if (!(cur_a == MFIZ_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (MFIZ_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + MFIZ_LABELS[i].va_b);
            if (!(cur_b == MFIZ_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int tid = mkt((void *)table, MFIZ_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = mfiz_sys_open(s_pm, MFIZ_O_RDWR);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < MFIZ_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (mfiz_sc6(MFIZ_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + MFIZ_LABELS[i].va_a), 0L, 0L) != 4) {
            code = 5u; break;
        }
        if (MFIZ_LABELS[i].va_b) {
            if (mfiz_sc6(MFIZ_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + MFIZ_LABELS[i].va_b), 0L, 0L) != 4) {
                code = 5u; break;
            }
        }
    }
    mfiz_sys_close((int)fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void mfiz_ensure_labels(volatile struct mfiz_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = mfiz_label_init_once(d);
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}

static void mfiz_spawn_worker(volatile struct mfiz_data *d) {
    if (!d || H.base < 0x10000ULL || H.e_worker == 0u) return;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return;
    u32 exp = MFIZ_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, MFIZ_WORKER_STARTING, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    static const char s_ai[] = "pthread_attr_init";
    static const char s_as[] = "pthread_attr_setstacksize";
    static const char s_ad[] = "pthread_attr_destroy";
    static const char s_pc[] = "pthread_create";
    static const char s_pd[] = "pthread_detach";

    pt_attr_init_t    fn_ai = (pt_attr_init_t)   mfiz_safe_dlsym(s_ai);
    pt_attr_setint_t  fn_as = (pt_attr_setint_t) mfiz_safe_dlsym(s_as);
    pt_attr_destroy_t fn_ad = (pt_attr_destroy_t)mfiz_safe_dlsym(s_ad);
    pt_create_t       fn_pc = (pt_create_t)      mfiz_safe_dlsym(s_pc);
    pt_detach_tid_t   fn_pd = (pt_detach_tid_t)  mfiz_safe_dlsym(s_pd);
    if (!fn_pc) {
        d->err = MFIZ_ERR_NO_DLSYM;
        __atomic_store_n(&d->worker_state, MFIZ_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
    int has_attr = 0;
    if (fn_ai && fn_ai((void *)attr) == 0) {
        has_attr = 1;
        if (fn_as) (void)fn_as((void *)attr, 131072);
    }
    u64 tid = 0ULL;
    void *(*wfn)(void *) = (void *(*)(void *))((const u8 *)&H + H.e_worker);
    int rc = fn_pc(&tid, has_attr ? (const void *)attr : (const void *)0, wfn, (void *)0);
    if (has_attr && fn_ad) (void)fn_ad((void *)attr);
    if (rc != 0) {
        d->err = MFIZ_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, MFIZ_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    if (fn_pd) (void)fn_pd(tid);
    d->worker_spawns++;
}

#else /* HOST_TEST stubs */
extern struct mfiz_data g_mfiz_host_data;
#define D() ((volatile struct mfiz_data *)&g_mfiz_host_data)
static inline natv_u64 mfiz_appfw_base(void) { return 0ULL; }

extern void mfiz_host_sleep_ms(u32 ms);
extern u32  mfiz_host_now_ms(void);
extern i64  mfiz_host_open(const char *path, i64 flags);
extern i64  mfiz_host_read(int fd, void *buf, u32 len);
extern void mfiz_host_close(int fd);
extern int  mfiz_host_load_ko(int fd);
extern u32  mfiz_host_read_cfg(char *out_buf, u32 cap);
extern int  mfiz_host_read_ab_marks(u32 *out_a, u32 *out_b, u32 *out_lens_id);
extern int  mfiz_host_read_focus_pos(u32 *out_pos, u32 *out_lens_id);
extern int  mfiz_host_focus_step(u32 dir, u32 step);
extern int  mfiz_host_iris_step(u32 dir, u32 steps);
extern int  mfiz_host_set_iso(u32 iso_idx);
extern int  mfiz_host_shutter_step(u32 dir, u32 steps);
extern int  mfiz_host_set_wb_kelvin(u32 kelvin);
extern int  mfiz_host_commit_peer(u32 magic, u32 alias);
extern int  mfiz_host_toggle_rec(void);
extern void mfiz_host_toast(u32 prio, u32 accent, const char *msg);
extern struct mfiz_scratch *mfiz_host_alloc_scratch(volatile struct mfiz_data *d);
extern void mfiz_host_free_scratch(volatile struct mfiz_data *d, struct mfiz_scratch *sc);
extern void mfiz_host_spawn_worker(volatile struct mfiz_data *d);

static void mfiz_sleep_ms(u32 ms)                         { mfiz_host_sleep_ms(ms); }
static u32  mfiz_now_ms(void)                             { return mfiz_host_now_ms(); }
static i64  mfiz_sys_open(const char *p, i64 f)           { return mfiz_host_open(p, f); }
static i64  mfiz_sys_read(int fd, void *b, u32 n)         { return mfiz_host_read(fd, b, n); }
static void mfiz_sys_close(int fd)                        { mfiz_host_close(fd); }
static int  mfiz_sys_load_ko_fd(int fd)                   { return mfiz_host_load_ko(fd); }
static u32  mfiz_hw_read_midi_cfg(volatile struct mfiz_data *d, char *b, u32 cap) { (void)d; return mfiz_host_read_cfg(b, cap); }
static int  mfiz_hw_read_ab_marks(u32 *a, u32 *b, u32 *l) { return mfiz_host_read_ab_marks(a, b, l); }
static int  mfiz_hw_read_focus_pos(u32 *p, u32 *l)        { return mfiz_host_read_focus_pos(p, l); }
static int  mfiz_hw_focus_step(u32 dir, u32 step)         { return mfiz_host_focus_step(dir, step); }
static int  mfiz_hw_iris_step(u32 dir, u32 steps)         { return mfiz_host_iris_step(dir, steps); }
static int  mfiz_hw_set_iso(u32 idx)                      { return mfiz_host_set_iso(idx); }
static int  mfiz_hw_shutter_step(u32 dir, u32 steps)      { return mfiz_host_shutter_step(dir, steps); }
static int  mfiz_hw_set_wb_kelvin(u32 k)                  { return mfiz_host_set_wb_kelvin(k); }
static int  mfiz_hw_commit_peer(u64 lv, u32 mag, u32 mv, u32 ai, u32 ci, u32 al) {
    (void)lv; (void)mv; (void)ai; (void)ci; return mfiz_host_commit_peer(mag, al);
}
static int  mfiz_hw_toggle_rec(void)                      { return mfiz_host_toggle_rec(); }
static void mfiz_post_toast(volatile struct mfiz_data *d, u32 pr, u32 ac, const char *m) {
    if (d && m) (void)mfiz_app_str((char *)d->last_toast, 0u, 48u, m);
    (void)ux_post_toast(0ULL, NATV_SRC_MIDI_FIZ, pr, ac, 2000u, UX_TF_REPLACE_SRC, m);
    mfiz_host_toast(pr, ac, m);
    if (d) d->toasts_posted++;
}
static struct mfiz_scratch *mfiz_alloc_scratch(volatile struct mfiz_data *d) { return mfiz_host_alloc_scratch(d); }
static void mfiz_free_scratch(volatile struct mfiz_data *d, struct mfiz_scratch *sc) { mfiz_host_free_scratch(d, sc); }
static void mfiz_request_redraw(volatile struct mfiz_data *d) { if (d) d->redraw_calls++; }
static void mfiz_ensure_labels(volatile struct mfiz_data *d)  { (void)d; }
static void mfiz_spawn_worker(volatile struct mfiz_data *d)   { mfiz_host_spawn_worker(d); }
#endif

/* =========================================================================
 * NATV Interactive Cards, Ruler Strip, CC Strip & Corner Pill Surface
 * ========================================================================= */
static void mfiz_natv_clear_all(volatile struct mfiz_data *d) {
    volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
    if (bus) {
        (void)natv_clear_card(bus, NATV_SRC_MIDI_FIZ);
        (void)natv_clear_pill(bus, NATV_SRC_MIDI_FIZ);
    }
    if (d) {
        __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
        mfiz_request_redraw(d);
    }
}

static void mfiz_natv_publish_pill(volatile struct mfiz_data *d, u32 mode, u32 connected) {
    volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
    if (!bus || !d) return;
    u32 accent = connected ? NATV_ACCENT_TEAL : NATV_ACCENT_GOLD;
    const char *txt;
    if (mode == MFIZ_MODE_AB_STOPS) {
        txt = connected ? "MIDI FIZ * A-B" : "MIDI A-B * WAIT";
    } else if (mode == MFIZ_MODE_CC_MON) {
        txt = "MIDI CC * MON";
    } else if (mode == MFIZ_MODE_8KNOB) {
        txt = connected ? "MIDI 8-KNOB * LIVE" : "MIDI 8-KNOB * WAIT";
    } else {
        txt = connected ? "MIDI FIZ * ACTIVE" : "MIDI FIZ * WAIT";
    }
    (void)natv_publish_pill(bus, NATV_SRC_MIDI_FIZ, accent, NATV_PF_SHOW_REC, 0u, 0u, txt);
    mfiz_request_redraw(d);
}

static void mfiz_natv_publish_probe_card(volatile struct mfiz_data *d, int connected) {
    volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
    if (!bus || !d) return;
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id = NATV_SRC_MIDI_FIZ;
    c.kind   = NATV_KIND_CARD_CENTER;
    c.accent = connected ? NATV_ACCENT_TEAL : NATV_ACCENT_CYAN;
    c.flags  = NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
    c.ttl_ms = 0u;
    natv_copy_str(c.title, NATV_TITLE_CAP, "USB-C MIDI PROBE (RO)");
    if (connected) {
        natv_copy_str(c.line1, NATV_LINE_CAP, (const char *)d->dev_path);
    } else {
        natv_copy_str(c.line1, NATV_LINE_CAP, "NO /DEV/SND/MIDIC*D0 (PLUG OTG)");
    }
    mfiz_format_last_ev_line(c.line2, d->msgs_rx, d->last_status, d->last_cc, d->last_val, d->last_val14);
    {
        u32 p = 0u;
        p = mfiz_app_str(c.line3, p, NATV_LINE_CAP, "RX ");
        p = mfiz_app_u32(c.line3, p, NATV_LINE_CAP, d->msgs_rx);
        p = mfiz_app_str(c.line3, p, NATV_LINE_CAP, " * 0 CAMERA WRITES");
        (void)p;
    }
    natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] HIDE * ZERO MOTOR/EXP WRITES");
    (void)natv_publish_card(bus, &c);
    mfiz_request_redraw(d);
}

static void mfiz_natv_publish_ab_strip(volatile struct mfiz_data *d, int connected, u32 a_pct, u32 cur_pct, u32 b_pct) {
    volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
    if (!bus || !d) return;
    if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) != 0u) return;
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id    = NATV_SRC_MIDI_FIZ;
    c.kind      = NATV_KIND_STRIP_BOTTOM;
    c.accent    = (connected && d->ab_valid) ? NATV_ACCENT_TEAL : NATV_ACCENT_GOLD;
    c.flags     = NATV_F_RULER_MODE | NATV_F_DISMISS_MENU;
    c.ttl_ms    = 0u;
    c.meter_l   = a_pct;
    c.meter_r   = cur_pct;
    c.meter_aux = b_pct;
    natv_copy_str(c.title, NATV_TITLE_CAP, "MIDI FIZ A-B STOPS");
    if (!d->ab_valid) {
        natv_copy_str(c.line1, NATV_LINE_CAP, "SET FOCUS RACK A & B MARKS FIRST");
    } else {
        u32 p = 0u;
        p = mfiz_app_str(c.line1, p, NATV_LINE_CAP, "A=");
        p = mfiz_app_u32(c.line1, p, NATV_LINE_CAP, d->focus.ab_a);
        p = mfiz_app_str(c.line1, p, NATV_LINE_CAP, "  CUR=");
        p = mfiz_app_u32(c.line1, p, NATV_LINE_CAP, d->focus.cur_lens_pos);
        p = mfiz_app_str(c.line1, p, NATV_LINE_CAP, "  B=");
        p = mfiz_app_u32(c.line1, p, NATV_LINE_CAP, d->focus.ab_b);
        (void)p;
    }
    mfiz_format_last_ev_line(c.line2, d->msgs_rx, d->last_status, d->last_cc, d->last_val, d->last_val14);
    natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] MINIMIZE TO PILL");
    (void)natv_publish_card(bus, &c);
    mfiz_request_redraw(d);
}

static void mfiz_natv_publish_cc_strip(volatile struct mfiz_data *d, int connected) {
    volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
    if (!bus || !d) return;
    if (__atomic_load_n(&d->natv_minimized, __ATOMIC_ACQUIRE) != 0u) return;
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id  = NATV_SRC_MIDI_FIZ;
    c.kind    = NATV_KIND_STRIP_BOTTOM;
    c.accent  = connected ? NATV_ACCENT_CYAN : NATV_ACCENT_SLATE;
    c.flags   = NATV_F_DISMISS_MENU;
    c.ttl_ms  = 0u;
    c.meter_l = mfiz_val14_to_pct(d->last_val14);
    natv_copy_str(c.title, NATV_TITLE_CAP, "LIVE MIDI CC MONITOR");
    mfiz_format_last_ev_line(c.line1, d->msgs_rx, d->last_status, d->last_cc, d->last_val, d->last_val14);
    {
        u32 p = 0u;
        p = mfiz_app_str(c.line2, p, NATV_LINE_CAP, connected ? (const char *)d->dev_path : "WAITING USB-C MIDI");
        p = mfiz_app_str(c.line2, p, NATV_LINE_CAP, " * RX ");
        p = mfiz_app_u32(c.line2, p, NATV_LINE_CAP, d->msgs_rx);
        (void)p;
    }
    natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] MINIMIZE");
    (void)natv_publish_card(bus, &c);
    mfiz_request_redraw(d);
}

static void mfiz_natv_poll_keys(volatile struct mfiz_data *d, u32 mode, int connected) {
    volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
    if (!bus || !d) return;
    natv_u32 seq = (natv_u32)__atomic_load_n(&d->natv_action_seq, __ATOMIC_ACQUIRE);
    for (u32 i = 0u; i < 4u; i++) {
        natv_u32 key = natv_poll_action(bus, NATV_SRC_MIDI_FIZ, &seq);
        if (key == NATV_KEY_NONE) break;
        if (key == NATV_KEY_MENU) {
            __atomic_store_n(&d->natv_minimized, 1u, __ATOMIC_RELEASE);
            (void)natv_clear_card(bus, NATV_SRC_MIDI_FIZ);
            mfiz_natv_publish_pill(d, mode, (u32)(connected ? 1u : 0u));
        }
    }
    __atomic_store_n(&d->natv_action_seq, (u32)seq, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Kmod Dependency Loader & Non-Blocking `/dev/snd/midiC*D0` Scanner
 * ========================================================================= */
static u32 mfiz_read_small_file(const char *path, char *buf, u32 cap) {
    if (!buf || cap < 2u) return 0u;
    i64 fd = mfiz_sys_open(path, MFIZ_O_RDONLY);
    if (fd < 0) { buf[0] = '\0'; return 0u; }
    u32 tot = 0u;
    while (tot + 1u < cap) {
        i64 r = mfiz_sys_read((int)fd, buf + tot, cap - 1u - tot);
        if (r <= 0) break;
        tot += (u32)r;
    }
    buf[tot] = '\0';
    mfiz_sys_close((int)fd);
    return tot;
}

static void mfiz_build_kmod_path(char out[48], int use_usr, u32 idx) {
    u32 p = 0u;
    p = mfiz_app_str(out, p, 48u, use_usr ? "/usr/kmod/" : "/kmod/");
    (void)mfiz_app_str(out, p, 48u, mfiz_zstr_nth(MFIZ_KMOD_NAMES_Z, idx));
}

static int mfiz_open_kmod_ro(u32 idx) {
    char path[48];
    mfiz_build_kmod_path(path, 1, idx);
    i64 fd = mfiz_sys_open(path, MFIZ_O_RDONLY);
    if (fd >= 0) return (int)fd;
    mfiz_build_kmod_path(path, 0, idx);
    fd = mfiz_sys_open(path, MFIZ_O_RDONLY);
    return (fd >= 0) ? (int)fd : -1;
}

static u32 mfiz_probe_env_ro(volatile struct mfiz_data *d, struct mfiz_scratch *sc) {
    static const char s_mods[]  = "/proc/modules";
    static const char s_cards[] = "/proc/asound/cards";
    u32 pf = 0u;

    int fd_um = mfiz_open_kmod_ro(7u);  /* snd-usbmidi-lib.ko */
    if (fd_um >= 0) { pf |= MFIZ_PF_KMOD_USBMIDI_F; mfiz_sys_close(fd_um); }
    int fd_rm = mfiz_open_kmod_ro(6u);  /* snd-rawmidi.ko */
    if (fd_rm >= 0) { pf |= MFIZ_PF_KMOD_RAWMIDI_F; mfiz_sys_close(fd_rm); }
    int fd_hd = mfiz_open_kmod_ro(12u); /* usbhid.ko */
    if (fd_hd >= 0) { pf |= MFIZ_PF_KMOD_USBHID_F;  mfiz_sys_close(fd_hd); }

    u32 mlen = mfiz_read_small_file(s_mods, sc->proc_buf, (u32)sizeof(sc->proc_buf));
    if (mfiz_proc_modules_has(sc->proc_buf, mlen, "xhci_hcd"))        pf |= MFIZ_PF_XHCI_LD;
    if (mfiz_proc_modules_has(sc->proc_buf, mlen, "snd_rawmidi"))     pf |= MFIZ_PF_KMOD_RAWMIDI_LD;
    if (mfiz_proc_modules_has(sc->proc_buf, mlen, "snd_usbmidi_lib")) pf |= MFIZ_PF_KMOD_USBMIDI_LD;
    if (mfiz_proc_modules_has(sc->proc_buf, mlen, "snd_usb_audio"))   pf |= MFIZ_PF_SND_USB_AUDIO_LD;
    if (mfiz_proc_modules_has(sc->proc_buf, mlen, "usbhid"))          pf |= MFIZ_PF_KMOD_USBHID_LD;

    u32 best_card = 0xFFFFFFFFu, is_usb = 0u;
    char cname[20];
    cname[0] = '\0';
    u32 clen = mfiz_read_small_file(s_cards, sc->proc_buf, (u32)sizeof(sc->proc_buf));
    if (clen > 0u) {
        (void)mfiz_parse_asound_cards(sc->proc_buf, clen, &best_card, &is_usb, cname);
        for (u32 i = 0u; i < 20u; i++) d->card_name[i] = cname[i];
    }

    static const char s_hid0[] = "/dev/hidraw0";
    i64 hfd = mfiz_sys_open(s_hid0, MFIZ_O_RDONLY | MFIZ_O_NONBLOCK);
    if (hfd >= 0) {
        pf |= MFIZ_PF_HID_DEV_FOUND;
        mfiz_sys_close((int)hfd);
    }

    d->probe_flags = pf;
    return best_card;
}

static void mfiz_ensure_midi_kmods(volatile struct mfiz_data *d, struct mfiz_scratch *sc) {
    static const char s_mods[] = "/proc/modules";
    u32 mlen = mfiz_read_small_file(s_mods, sc->proc_buf, (u32)sizeof(sc->proc_buf));
    if (mfiz_proc_modules_has(sc->proc_buf, mlen, "snd_usb_audio") &&
        mfiz_proc_modules_has(sc->proc_buf, mlen, "snd_usbmidi_lib")) {
        return;
    }
    u32 loaded = 0u;
    for (u32 i = 0u; i < MFIZ_N_KMODS; i++) {
        if (mfiz_proc_modules_has(sc->proc_buf, mlen, mfiz_zstr_nth(MFIZ_KMOD_PROC_Z, i))) continue;
        int fd = mfiz_open_kmod_ro(i);
        if (fd < 0) continue;
        if (mfiz_sys_load_ko_fd(fd)) loaded++;
        mfiz_sys_close(fd);
    }
    d->kmod_loaded_cnt += loaded;
    if (loaded > 0u) mfiz_sleep_ms(120u);
}

/* Open first available `/dev/snd/midiC<card>D<dev>` non-blocking read-only */
static int mfiz_open_rawmidi_nb(volatile struct mfiz_data *d, u32 pref_card) {
    for (u32 pass = 0u; pass < 9u; pass++) {
        u32 cid;
        if (pass == 0u) {
            if (pref_card > 7u) continue;
            cid = pref_card;
        } else {
            cid = pass - 1u;
            if (cid == pref_card) continue;
        }
        for (u32 sub = 0u; sub < 2u; sub++) {
            char path[28];
            mfiz_format_midi_path(path, cid, sub);
            i64 fd = mfiz_sys_open(path, MFIZ_O_RDONLY | MFIZ_O_NONBLOCK);
            if (fd >= 0) {
                d->dev_card     = cid;
                d->dev_sub      = sub;
                d->midi_fd_open = 1u;
                d->probe_flags |= MFIZ_PF_MIDI_DEV_FOUND;
                (void)mfiz_app_str((char *)d->dev_path, 0u, 28u, path);
                return (int)fd;
            }
        }
    }
    return -1;
}

static void mfiz_close_rawmidi(volatile struct mfiz_data *d, int *pfd) {
    if (pfd && *pfd >= 0) {
        mfiz_sys_close(*pfd);
        *pfd = -1;
    }
    if (d) d->midi_fd_open = 0u;
}

static void mfiz_sync_hud(volatile struct mfiz_data *d, u32 mode, u32 ruler_cur) {
    d->hud.magic       = MFIZ_MAGIC;
    d->hud.version     = MFIZ_VERSION;
    d->hud.state       = d->link_state;
    d->hud.mode        = mode;
    d->hud.dev_card    = d->dev_card;
    d->hud.last_status = d->last_status;
    d->hud.last_cc     = d->last_cc;
    d->hud.last_val    = d->last_val;
    d->hud.last_val14  = d->last_val14;
    d->hud.ab_valid    = d->ab_valid;
    d->hud.ruler_cur   = ruler_cur;
    d->hud.msgs_rx     = d->msgs_rx;
    d->hud.focus_cmds  = d->focus_cmds;
    d->hud.ctrl_cmds   = d->ctrl_cmds;
    d->hud.cfg_loaded  = d->cfg_loaded;
    __atomic_store_n(&d->hud.seq, d->hud.seq + 1u, __ATOMIC_RELEASE);
}

/* =========================================================================
 * Worker Main Loop (Pure Polling, Clean Teardown on Row 0 Off & L38 Put-Back)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), noinline, used))
#else
__attribute__((noinline))
#endif
void *mfiz_worker_main(void *arg) {
    (void)arg;
    volatile struct mfiz_data *d = D();
    __atomic_store_n(&d->worker_state, MFIZ_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct mfiz_scratch *sc = mfiz_alloc_scratch(d);
    if (!sc) {
        d->err = MFIZ_ERR_MMAP;
        d->link_state = MFIZ_STATE_ERROR;
        __atomic_store_n(&d->worker_state, MFIZ_WORKER_STOPPED, __ATOMIC_RELEASE);
        d->worker_exits++;
        return (void *)0;
    }

    int midi_fd = -1;
    u32 cur_mode = MFIZ_MODE_OFF;
    u32 rescan_div = 0u;
    u32 ui_div = 0u;
    u32 ruler_cur = 50u;
    u32 cached_pos = 0u;
    u32 cached_a = 0u, cached_b = 0u, cached_lid = 0u;
    mfiz_cfg_defaults((struct mfiz_cfg *)&d->cfg);
    mfiz_midi_parser_init((struct mfiz_midi_parser *)&d->parser);
    mfiz_focus_init((struct mfiz_focus_smoother *)&d->focus);
    mfiz_router_init((struct mfiz_router_state *)&d->router);
    d->dev_card = 0xFFFFFFFFu;

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 seq = __atomic_load_n(&d->req_seq, __ATOMIC_ACQUIRE);
        if (seq != d->req_seen) {
            d->req_seen = seq;
            u32 req = __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);
            if (req == MFIZ_MODE_OFF) {
                cur_mode = MFIZ_MODE_OFF;
                d->active_mode = MFIZ_MODE_OFF;
                break;
            }
            cur_mode       = req;
            d->active_mode = req;
            d->err         = MFIZ_ERR_NONE;
            __atomic_store_n(&d->natv_minimized, 0u, __ATOMIC_RELEASE);
            mfiz_router_init((struct mfiz_router_state *)&d->router);
            mfiz_focus_init((struct mfiz_focus_smoother *)&d->focus);

            /* Load optional /PRIVATE/CINEMALAB/MIDI.CFG (strict 0-NAND Fsys) */
            u32 clen = mfiz_hw_read_midi_cfg(d, sc->cfg_buf, (u32)sizeof(sc->cfg_buf) - 1u);
            if (clen > 0u) {
                sc->cfg_buf[clen] = '\0';
                u32 nkeys = mfiz_parse_cfg(sc->cfg_buf, clen, (struct mfiz_cfg *)&d->cfg);
                d->cfg_loaded = (nkeys > 0u) ? 1u : 0u;
                d->cfg_keys   = nkeys;
                if (nkeys > 0u) d->probe_flags |= MFIZ_PF_CFG_LOADED;
            } else {
                mfiz_cfg_defaults((struct mfiz_cfg *)&d->cfg);
                d->cfg_loaded = 0u;
                d->cfg_keys   = 0u;
            }

            /* Ensure Ver. 2.01 USB-MIDI kmods are loaded (skip kmod load in pure RO Probe) */
            if (req != MFIZ_MODE_PROBE) {
                mfiz_ensure_midi_kmods(d, sc);
            }
            u32 pref_card = mfiz_probe_env_ro(d, sc);
            if (midi_fd < 0) {
                midi_fd = mfiz_open_rawmidi_nb(d, pref_card);
            }
            d->link_state = (midi_fd >= 0) ? MFIZ_STATE_ACTIVE : MFIZ_STATE_WAITING_DEV;

            if (req == MFIZ_MODE_PROBE) {
                volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
                if (bus) (void)natv_clear_pill(bus, NATV_SRC_MIDI_FIZ);
                mfiz_natv_publish_probe_card(d, midi_fd >= 0);
                mfiz_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN,
                                (midi_fd >= 0) ? "USB-C MIDI PROBE * CONNECTED (RO)" : "USB-C MIDI PROBE * WAIT OTG");
            } else if (req == MFIZ_MODE_AB_STOPS) {
                d->ab_valid = (u32)mfiz_hw_read_ab_marks(&cached_a, &cached_b, &cached_lid);
                if (d->ab_valid) d->probe_flags |= MFIZ_PF_FCRK_AB_VALID;
                (void)mfiz_hw_read_focus_pos(&cached_pos, (u32 *)0);
                u32 ap = 10u, cp = 50u, bp = 90u;
                mfiz_ab_ruler_pct(cached_a, cached_b, cached_pos, &ap, &cp, &bp);
                ruler_cur = cp;
                mfiz_natv_publish_ab_strip(d, midi_fd >= 0, ap, cp, bp);
                mfiz_post_toast(d, UX_PRIO_ACTION, d->ab_valid ? UX_ACCENT_TEAL : UX_ACCENT_GOLD,
                                d->ab_valid ? "MIDI FIZ * A-B HARD STOPS LIVE" : "MIDI FIZ * SET FOCUS RACK A/B");
            } else if (req == MFIZ_MODE_CC_MON) {
                mfiz_natv_publish_cc_strip(d, midi_fd >= 0);
                mfiz_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, "MIDI LIVE CC MONITOR (RO)");
            } else {
                volatile struct natv_bus *bus = natv_discover_bus(mfiz_appfw_base());
                if (bus) (void)natv_clear_card(bus, NATV_SRC_MIDI_FIZ);
                mfiz_natv_publish_pill(d, req, (u32)(midi_fd >= 0 ? 1u : 0u));
                mfiz_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL,
                                (req == MFIZ_MODE_8KNOB) ? "MIDI 8-KNOB CINEMA MAP LIVE" : "MIDI FIZ * FOCUS + IRIS LIVE");
            }
            ui_div = 0u;
            rescan_div = 0u;
        }

        if (cur_mode == MFIZ_MODE_OFF) break;

        /* Hot-plug discovery if USB-C MIDI controller not yet plugged */
        if (midi_fd < 0) {
            rescan_div++;
            if (rescan_div >= 25u) {
                rescan_div = 0u;
                u32 pref = mfiz_probe_env_ro(d, sc);
                midi_fd = mfiz_open_rawmidi_nb(d, pref);
                if (midi_fd >= 0) {
                    d->link_state = MFIZ_STATE_ACTIVE;
                    if (cur_mode == MFIZ_MODE_FIZ || cur_mode == MFIZ_MODE_8KNOB) {
                        mfiz_natv_publish_pill(d, cur_mode, 1u);
                    }
                    ui_div = 99u;
                }
            }
        }

        /* Drain non-blocking MIDI stream */
        int got_ev = 0;
        if (midi_fd >= 0) {
            i64 nr = mfiz_sys_read(midi_fd, sc->midi_rx, (u32)sizeof(sc->midi_rx));
            if (nr > 0) {
                u32 now = mfiz_now_ms();
                for (i64 i = 0; i < nr; i++) {
                    struct mfiz_midi_event ev;
                    if (mfiz_midi_feed_byte((struct mfiz_midi_parser *)&d->parser, sc->midi_rx[i], &ev)) {
                        got_ev = 1;
                        d->msgs_rx++;
                        d->last_status = ev.raw_status;
                        d->last_cc     = ev.d1;
                        d->last_val    = ev.d2;
                        d->last_val14  = ev.val14;

                        struct mfiz_routed_cmd cmd;
                        u32 act = mfiz_route_event((struct mfiz_router_state *)&d->router,
                                                   (struct mfiz_focus_smoother *)&d->focus,
                                                   (const struct mfiz_cfg *)&d->cfg,
                                                   cur_mode, &ev, now, &cmd);
                        if (act != MFIZ_ACT_NONE) {
                            if ((act & MFIZ_ACT_IRIS) != 0u) {
                                if (mfiz_hw_iris_step(cmd.iris_dir, cmd.iris_steps)) d->ctrl_cmds++;
                            }
                            if ((act & MFIZ_ACT_ISO) != 0u) {
                                if (mfiz_hw_set_iso(cmd.iso_idx)) d->ctrl_cmds++;
                            }
                            if ((act & MFIZ_ACT_SHUTTER) != 0u) {
                                if (mfiz_hw_shutter_step(cmd.shutter_dir, cmd.shutter_steps)) d->ctrl_cmds++;
                            }
                            if ((act & MFIZ_ACT_WB) != 0u) {
                                if (mfiz_hw_set_wb_kelvin(cmd.wb_kelvin)) d->ctrl_cmds++;
                            }
                            if ((act & MFIZ_ACT_RECIPE) != 0u) {
                                if (mfiz_hw_commit_peer(MFIZ_FRCP_LEAF_VA, MFIZ_FRCP_MAGIC, 1u, 6u, 9u,
                                                        MFIZ_FRCP_ALIAS_BASE + cmd.recipe_idx)) {
                                    d->ctrl_cmds++;
                                }
                            }
                            if ((act & MFIZ_ACT_SCOPE) != 0u) {
                                if (mfiz_hw_commit_peer(MFIZ_SCOP_LEAF_VA, MFIZ_SCOP_MAGIC, 2u, 10u, 13u,
                                                        mfiz_scope_idx_to_alias(cmd.scope_idx))) {
                                    d->ctrl_cmds++;
                                }
                            }
                            if ((act & MFIZ_ACT_REC_TOGGLE) != 0u) {
                                if (mfiz_hw_toggle_rec()) {
                                    d->rec_toggles++;
                                    d->ctrl_cmds++;
                                }
                            }
                        }
                    }
                }
            } else if (nr == 0 || (nr < 0 && nr != -MFIZ_ERRNO_EAGAIN)) {
                /* USB-C MIDI hot-unplug: close FD cleanly and wait for replug */
                mfiz_close_rawmidi(d, &midi_fd);
                d->link_state = MFIZ_STATE_WAITING_DEV;
                if (cur_mode == MFIZ_MODE_FIZ || cur_mode == MFIZ_MODE_8KNOB) {
                    mfiz_natv_publish_pill(d, cur_mode, 0u);
                }
                ui_div = 99u;
            }
        }

        /* Velocity-damped Focus Pull tick (ONLY in active FIZ modes — NEVER in RO Probe / CC Mon!) */
        if (cur_mode == MFIZ_MODE_FIZ || cur_mode == MFIZ_MODE_8KNOB || cur_mode == MFIZ_MODE_AB_STOPS) {
            u32 ab_mode = (cur_mode == MFIZ_MODE_AB_STOPS) ? 1u : 0u;
            if (ab_mode) {
                d->ab_valid = (u32)mfiz_hw_read_ab_marks(&cached_a, &cached_b, &cached_lid);
                if (d->ab_valid) {
                    (void)mfiz_hw_read_focus_pos(&cached_pos, (u32 *)0);
                }
            }
            u32 f_dir = 0u, f_step = 0u;
            if (mfiz_focus_tick((struct mfiz_focus_smoother *)&d->focus,
                                (const struct mfiz_cfg *)&d->cfg,
                                ab_mode, d->ab_valid, cached_a, cached_b, cached_pos,
                                &f_dir, &f_step)) {
                if (mfiz_hw_focus_step(f_dir, f_step)) {
                    d->focus_cmds++;
                    if (f_dir == 0u) cached_pos += f_step;
                    else cached_pos = (cached_pos > f_step) ? (cached_pos - f_step) : 0u;
                }
            }
        }

        mfiz_natv_poll_keys(d, cur_mode, midi_fd >= 0);

        ui_div++;
        if (got_ev || ui_div >= 10u) {
            ui_div = 0u;
            if (cur_mode == MFIZ_MODE_PROBE) {
                mfiz_natv_publish_probe_card(d, midi_fd >= 0);
            } else if (cur_mode == MFIZ_MODE_AB_STOPS) {
                u32 ap = 10u, cp = 50u, bp = 90u;
                mfiz_ab_ruler_pct(cached_a, cached_b, cached_pos, &ap, &cp, &bp);
                ruler_cur = cp;
                mfiz_natv_publish_ab_strip(d, midi_fd >= 0, ap, cp, bp);
            } else if (cur_mode == MFIZ_MODE_CC_MON) {
                mfiz_natv_publish_cc_strip(d, midi_fd >= 0);
            }
            mfiz_sync_hud(d, cur_mode, ruler_cur);
        }

        mfiz_sleep_ms(10u);
    }

    /* Clean Teardown: close rawmidi FD, clear NATV card & pill, unmap scratch (mmap_live == 0!) */
    mfiz_close_rawmidi(d, &midi_fd);
    mfiz_natv_clear_all(d);
    d->active_mode = MFIZ_MODE_OFF;
    d->link_state  = MFIZ_STATE_OFF;
    mfiz_sync_hud(d, MFIZ_MODE_OFF, 0u);
    mfiz_free_scratch(d, sc);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, MFIZ_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

/* =========================================================================
 * Standard Sony Ver. 2.01 Menu Leaf Callbacks (Pinned Sections, Lock-Free get!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), noinline, used))
#endif
u32 mfiz_avail(void) {
    volatile struct mfiz_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        mfiz_ensure_labels(d);
    }
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% Lock-Free, Syscall-Free get(): 0 svc, 0 bl/blr! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), noinline, used))
#endif
u32 mfiz_get(void) {
    volatile struct mfiz_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= MFIZ_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < MFIZ_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), noinline, used))
#endif
u32 mfiz_set(u32 idx) {
    volatile struct mfiz_data *d = D();
    if (d && idx < MFIZ_NROWS) {
        __atomic_store_n(&d->staged, idx + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), noinline, used))
#endif
u32 mfiz_commit(u32 alias) {
    volatile struct mfiz_data *d = D();
    if (!d) return 0u;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        mfiz_ensure_labels(d);
    }
    u32 st   = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 mode = MFIZ_NROWS;
    for (u32 i = 0u; i < MFIZ_NROWS; i++) {
        if (MFIZ_ALIASES[i] == alias) {
            mode = i;
            break;
        }
    }
    if (mode >= MFIZ_NROWS && st >= 1u && st <= MFIZ_NROWS) {
        mode = st - 1u;
    }
    if (mode >= MFIZ_NROWS) return 0u;

    d->commits++;
    d->last = MFIZ_ALIASES[mode];
    __atomic_store_n(&d->ui_mode,  mode, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, mode, __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_ACQ_REL);

    if (mode == MFIZ_MODE_OFF) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == MFIZ_WORKER_STOPPED) {
            mfiz_natv_clear_all(d);
            d->active_mode = MFIZ_MODE_OFF;
            d->link_state  = MFIZ_STATE_OFF;
            mfiz_sync_hud(d, MFIZ_MODE_OFF, 0u);
        }
        mfiz_post_toast(d, UX_PRIO_ACTION, UX_ACCENT_SLATE, "MIDI FIZ * OFF");
        return 1u;
    }

    __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
    mfiz_spawn_worker(d);
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), noinline, used))
#endif
u32 mfiz_cond(void) {
    volatile struct mfiz_data *d = D();
    if (d && __atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        mfiz_ensure_labels(d);
    }
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Level 38 Put-Back Teardown Entry (H+0x34, invoked by reclaim_pb_loader L38 before unlinking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), noinline, used))
#endif
int mfiz_putback(void) {
    volatile struct mfiz_data *d = D();
    if (!d) return 0;
    __atomic_store_n(&d->ui_mode,  MFIZ_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->req_mode, MFIZ_MODE_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u,            __ATOMIC_RELEASE);
    __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_ACQ_REL);

    for (u32 w = 0u; w < 60u; w++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == MFIZ_WORKER_STOPPED) break;
        mfiz_sleep_ms(10u);
    }
    mfiz_natv_clear_all(d);
    d->active_mode = MFIZ_MODE_OFF;
    d->link_state  = MFIZ_STATE_OFF;
    mfiz_sync_hud(d, MFIZ_MODE_OFF, 0u);
    return (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == MFIZ_WORKER_STOPPED &&
            d->midi_fd_open == 0u && d->mmap_live == 0u) ? 1 : 0;
}
