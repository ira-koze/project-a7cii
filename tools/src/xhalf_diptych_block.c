/*
 * xhalf_diptych_block.c — Wave 54: Fujifilm X-Half "2-in-1 Diptych" & Analog Film Roll (24/36-exp)
 *                         Freestanding AArch64 PIC Runtime Block (`xhalf_diptych_c2_v1`, Levels 36/37/38)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Strictly compiled with `-mgeneral-regs-only -mcpu=cortex_a53-fp_armv8-neon -mno-implicit-float`
 * (0 FP/SIMD registers, 0 ADRP, 0 ARMv8.1 LSE, 0 R_AARCH64_ABS64, 0 NVRAM, 0 NAND, 0 B RX cave!).
 *
 * Architecture:
 *   - Exclusive Ver. 2.01 Donor Leaf: didx=0x02A7, LEAF_VA=0x05AD0A30, grp=667, sid=0x0701,
 *     scr=(0x02E1, 0x04B7), 7 plain iconless dead rows 784..790 @ 0x059B3620 (RB 244->667).
 *   - Zero hook collision with stills_fx / xpan_stills / step_crop: strictly lazy background worker
 *     (0 threads & 0 mmap when Off!) watching SD DCIM/ newest .JPG via 0-NAND libInfraFsys.so.
 *   - 2-in-1 Diptych: Frame 1/2 -> toast "X-HALF · FRAME 1/2 CAPTURED"; Frame 2/2 -> lazy anon mmap
 *     scratch -> integer IDCT/FDCT 1920x1280 diptych with 24 px White or Matte-Black border +
 *     subtle center film divider -> atomic .TMP -> rename + Fsys_FlushVolume to
 *     <drv>:/DCIM/105DIPT/DIPT_####.JPG -> immediate munmap (mmap_live == 0) -> toast
 *     "X-HALF · DIPT_0001.JPG SAVED".
 *   - Analog Film Roll (24 or 36 exp): counts every new still cleanly ("X-HALF · ROLL 07/24"),
 *     writes atomic <drv>:/DCIM/105DIPT/ROLL_###.TXT manifest, and celebrates completion
 *     ("ROLL COMPLETE · 24/24") with clean reset!
 *   - Instant 0 ms Playback/REC yield & graceful L38 putback shutdown @ H+0x34.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "xhalf_diptych_core.h"

typedef xh_u8  u8;
typedef xh_u16 u16;
typedef xh_u32 u32;
typedef xh_i32 i32;
typedef xh_u64 u64;
typedef xh_i64 i64;

struct xhalf_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[28]; };

#ifndef HOST_TEST
#include "xhalf_diptych_pool.h"
#else
#ifndef XHALF_NLABELS
#define XHALF_NLABELS 8u
static const u32 XHALF_ALIASES[XHALF_NROWS] = { 784u, 785u, 786u, 787u, 788u, 789u, 790u };
#endif
#endif

#include "ux_toast_bus.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

/* Ver. 2.01 libInfraFsys.so ABI */
typedef u32 (*fsys_get_mount_drives_t)(void);
typedef int (*fsys_get_drive_letter_t)(const char *dev);
typedef int (*fsys_find_first_t)(const char *pattern, u8 attrib, void *ctx);
typedef int (*fsys_find_next_t)(void *ctx);
typedef int (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int (*fsys_close_t)(void *hdl);
typedef int (*fsys_read_t)(void *hdl, void *buf, int size);
typedef int (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int (*fsys_seek_t)(void *hdl, i64 offset, int whence, u64 *out_pos);
typedef int (*fsys_flush_t)(void *hdl);
typedef int (*fsys_flush_vol_t)(char drv);
typedef int (*fsys_mkdir_t)(const char *path);
typedef int (*fsys_rename_t)(const char *oldp, const char *newp);
typedef int (*fsys_remove_t)(const char *path);

#define XH_AT_FDCWD       (-100L)
#define XH_NR_MKDIRAT     34L
#define XH_NR_UNLINKAT    35L
#define XH_NR_RENAMEAT    38L
#define XH_NR_OPENAT      56L
#define XH_NR_CLOSE       57L
#define XH_NR_GETDENTS64  61L
#define XH_NR_LSEEK       62L
#define XH_NR_READ        63L
#define XH_NR_WRITE       64L
#define XH_NR_PWRITE64    68L
#define XH_NR_FSYNC       82L
#define XH_NR_NANOSLEEP   101L
#define XH_NR_SETSCHED    119L
#define XH_NR_MUNMAP      215L
#define XH_NR_MMAP        222L

#define XH_O_RDONLY       0x0000L
#define XH_O_WRONLY       0x0001L
#define XH_O_RDWR         0x0002L
#define XH_O_CREAT        0x0040L
#define XH_O_TRUNC        0x0200L
#define XH_O_DIRECTORY    0x4000L
#define XH_O_WR_NEW       (XH_O_WRONLY | XH_O_CREAT | XH_O_TRUNC)

_Static_assert(XH_O_DIRECTORY == XHALF_AARCH64_O_DIRECTORY, "AArch64 O_DIRECTORY must be 0x4000");

void *xhalf_worker_main(void *arg);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
static const volatile struct xhalf_hdr H = {
    XHALF_MAGIC, XHALF_VERSION,
    0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, XHALF_NROWS, 0u, 0u,
    0u, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct xhalf_data *)(u64)H.data)

static inline i64 xh_sys(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void xh_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)xh_sys(XH_NR_NANOSLEEP, (i64)(u64)&ts, 0, 0, 0, 0, 0);
}
#else
extern struct xhalf_data g_host_xhalf_data;
#define DATA() (&g_host_xhalf_data)

extern u32   host_xh_sysmode(void);
extern u32   host_xh_rec_status(void);
extern u32   host_xh_still_stat(void);
extern void  host_xh_sleep_ms(u32 ms);
extern u32   host_xh_label_make(void);
extern int   host_xh_spawn_worker(void *(*fn)(void *));
extern void  host_xh_emit_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg);
extern void *host_xh_alloc_scratch(void);
extern void  host_xh_free_scratch(void *p);
extern int   host_xh_poll_and_process(volatile struct xhalf_data *d, u32 mode);

static void xh_sleep_ms(u32 ms) { host_xh_sleep_ms(ms); }
#endif

/* =========================================================================
 * 1. Atomic FD Cap Tracker (Strictly <= 3 Simultaneous Open Handles!)
 * ========================================================================= */
static inline int xh_fd_acquire(volatile struct xhalf_data *d) {
    u32 cur = __atomic_load_n(&d->open_fds, __ATOMIC_ACQUIRE);
    for (;;) {
        if (cur >= XHALF_MAX_OPEN_FDS) {
            __atomic_add_fetch(&d->fd_cap_blocks, 1u, __ATOMIC_RELAXED);
            return 0;
        }
        if (__atomic_compare_exchange_n(&d->open_fds, &cur, cur + 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 pk = __atomic_load_n(&d->peak_open_fds, __ATOMIC_RELAXED);
            if (cur + 1u > pk) __atomic_store_n(&d->peak_open_fds, cur + 1u, __ATOMIC_RELAXED);
            return 1;
        }
    }
}

static inline void xh_fd_release(volatile struct xhalf_data *d) {
    u32 cur = __atomic_load_n(&d->open_fds, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->open_fds, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

static inline const char *xh_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) { while (*tbl != '\0') tbl++; tbl++; idx--; }
    return tbl;
}

static u32 xh_alias_to_row(u32 alias) {
    for (u32 i = 0u; i < XHALF_NROWS; i++) {
        if (XHALF_ALIASES[i] == alias) return i;
    }
    return XHALF_NROWS;
}

/* =========================================================================
 * 2. Ver. 2.01 Platform Inspection, UXMB Toast & Runtime Label Seeder
 * ========================================================================= */
#ifndef HOST_TEST
__attribute__((noinline))
static int xh_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *xh_safe_dlsym(const char *sym) {
    if (!xh_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static u64 xh_resolve_libobj_base(volatile struct xhalf_data *d) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb >= 0x10000ULL) return lb;
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    u64 a = (u64)xh_safe_dlsym(s_inst);
    if (a < LIBOBJ_INST + 0x10000ULL) return 0ULL;
    lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 0ULL;
    if (!xh_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 0ULL;
    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    return lb;
}
#endif

static u32 xh_read_sysmode(void) {
#ifndef HOST_TEST
    if (!xh_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
#else
    return host_xh_sysmode();
#endif
}

static u32 xh_read_rec_status(void) {
#ifndef HOST_TEST
    if (xh_prologue_ok(H.base, APPFW_REC_STATUS_MASTER, G_REC_STATUS_MASTER, 5u)) {
        u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_MASTER_OFF);
        if (st >= 1u && st <= 3u) return st;
    }
    if (xh_prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
        if (st == 1u || st == 2u) return st;
    }
    return 0u;
#else
    return host_xh_rec_status();
#endif
}

static u32 xh_read_still_stat(void) {
#ifndef HOST_TEST
    if (!xh_prologue_ok(H.base, APPFW_GETTER_STILL_STAT, G_STILL_STAT, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_STILL_STAT_OFF);
#else
    return host_xh_still_stat();
#endif
}

static void xh_emit_toast(volatile struct xhalf_data *d, u32 prio, u32 accent, const char *msg) {
    if (!msg || msg[0] == '\0') return;
#ifndef HOST_TEST
    if (H.base >= 0x10000ULL) {
        if (ux_post_toast(H.base, XHALF_UX_SRC_ID, prio, accent,
                          XHALF_TOAST_MS, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
            if (d) d->toasts_posted++;
        }
    }
#else
    host_xh_emit_toast(prio, accent, XHALF_TOAST_MS, msg);
    if (d) d->toasts_posted++;
#endif
}

#ifndef HOST_TEST
__attribute__((noinline))
static u32 xh_label_make(void) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct xhalf_data *d = DATA();
    u64 lb = xh_resolve_libobj_base(d);
    if (lb < 0x10000ULL) return 2u;
    if (!xh_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    for (u32 k = 0u; k < XHALF_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + XHALF_LABELS[k].va_a);
        if (!(va == XHALF_LABELS[k].exp_a || (va >> 24u) == 1u)) return 4u;
        if (XHALF_LABELS[k].va_b) {
            u32 vb = *(const volatile u32 *)(H.base + XHALF_LABELS[k].va_b);
            if (!(vb == XHALF_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
        }
    }

    i64 fd = xh_sys(XH_NR_OPENAT, XH_AT_FDCWD, (i64)(u64)s_pm, XH_O_RDWR, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 k = 0u; k < XHALF_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, XHALF_LABELS[k].text,
                                                  (void *)&d->rec_labels[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (xh_sys(XH_NR_PWRITE64, fd, (i64)(u64)&v, 4, (i64)(H.base + XHALF_LABELS[k].va_a), 0, 0) != 4) {
            code = 5u;
        }
        if (code == 1u && XHALF_LABELS[k].va_b) {
            if (xh_sys(XH_NR_PWRITE64, fd, (i64)(u64)&v, 4, (i64)(H.base + XHALF_LABELS[k].va_b), 0, 0) != 4) {
                code = 5u;
            }
        }
    }
    (void)xh_sys(XH_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return code;
}
#else
static u32 xh_label_make(void) { return host_xh_label_make(); }
#endif

static void xh_ensure_labels(void) {
    volatile struct xhalf_data *d = DATA();
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (__atomic_compare_exchange_n(&d->label, &exp, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = xh_label_make();
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * 3. Zero-NAND libInfraFsys.so SD Card I/O, Diptych Stitch & Roll Manifest
 * ========================================================================= */
#ifndef HOST_TEST
static struct xhalf_scratch *xh_alloc_scratch(volatile struct xhalf_data *d) {
    i64 m = xh_sys(XH_NR_MMAP, 0, (i64)XHALF_SCRATCH_MMAP_BYTES,
                   3L /* PROT_RW */, 0x22L /* MAP_PRIVATE|MAP_ANONYMOUS */, -1L, 0L);
    if ((m & 0xFFFLL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL || m == 0L) {
        return (struct xhalf_scratch *)0;
    }
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    return (struct xhalf_scratch *)(u64)m;
}

static void xh_free_scratch(volatile struct xhalf_data *d, struct xhalf_scratch *sc) {
    if (!sc) return;
    (void)xh_sys(XH_NR_MUNMAP, (i64)(u64)sc, (i64)XHALF_SCRATCH_MMAP_BYTES, 0, 0, 0, 0);
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

static u64 xh_fsys_plt_fb(u64 plt_off, u64 got_off) {
    int rdy = (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
    return (u64)fsys_cmn_plt_fallback(H.base, rdy, plt_off, got_off);
}

__attribute__((noinline))
static u32 xh_ensure_fsys(volatile struct xhalf_data *d) {
    if (d->fsys_resolved) return d->fsys_avail;
    d->fsys_resolved = 1u;
    d->fsys_avail    = 0u;
    if (H.base < 0x10000ULL) return 0u;

    dlsym_t dl = (dlsym_t)0;
    if (xh_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u) &&
        *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    }

    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0" "Fsys_FindNext\0"
        "Fsys_Open\0"           "Fsys_Close\0"          "Fsys_Read\0"      "Fsys_Write\0"
        "Fsys_Seek\0"           "Fsys_Flush\0"          "Fsys_FlushVolume\0"
        "Fsys_Mkdir\0"          "Fsys_Rename\0"         "Fsys_Remove\0";

    u64 fns[14];
    for (u32 i = 0u; i < 14u; i++) {
        fns[i] = dl ? (u64)dl((void *)0, xh_zstr_nth(syms_z, i)) : 0ULL;
    }

    if (fns[1]  < 0x10000ULL) fns[1]  = xh_fsys_plt_fb(FSYS_V201_PLT_GET_DRV,    FSYS_V201_GOT_GET_DRV);
    if (fns[2]  < 0x10000ULL) fns[2]  = xh_fsys_plt_fb(FSYS_V201_PLT_FIND_FIRST, FSYS_V201_GOT_FIND_FIRST);
    if (fns[3]  < 0x10000ULL) fns[3]  = xh_fsys_plt_fb(FSYS_V201_PLT_FIND_NEXT,  FSYS_V201_GOT_FIND_NEXT);
    if (fns[4]  < 0x10000ULL) fns[4]  = xh_fsys_plt_fb(FSYS_V201_PLT_OPEN,       FSYS_V201_GOT_OPEN);
    if (fns[5]  < 0x10000ULL) fns[5]  = xh_fsys_plt_fb(FSYS_V201_PLT_CLOSE,      FSYS_V201_GOT_CLOSE);
    if (fns[6]  < 0x10000ULL) fns[6]  = xh_fsys_plt_fb(FSYS_V201_PLT_READ,       FSYS_V201_GOT_READ);
    if (fns[7]  < 0x10000ULL) fns[7]  = xh_fsys_plt_fb(FSYS_V201_PLT_WRITE,      FSYS_V201_GOT_WRITE);
    if (fns[8]  < 0x10000ULL) fns[8]  = xh_fsys_plt_fb(FSYS_V201_PLT_SEEK,       FSYS_V201_GOT_SEEK);
    if (fns[11] < 0x10000ULL) fns[11] = xh_fsys_plt_fb(FSYS_V201_PLT_MKDIR,      FSYS_V201_GOT_MKDIR);
    if (fns[12] < 0x10000ULL) fns[12] = xh_fsys_plt_fb(FSYS_V201_PLT_RENAME,     FSYS_V201_GOT_RENAME);
    if (fns[13] < 0x10000ULL) fns[13] = xh_fsys_plt_fb(FSYS_V201_PLT_REMOVE,     FSYS_V201_GOT_REMOVE);

    d->fn_fsys_get_mount_drives = fns[0];
    d->fn_fsys_get_drive_letter = fns[1];
    d->fn_fsys_find_first       = fns[2];
    d->fn_fsys_find_next        = fns[3];
    d->fn_fsys_open             = fns[4];
    d->fn_fsys_close            = fns[5];
    d->fn_fsys_read             = fns[6];
    d->fn_fsys_write            = fns[7];
    d->fn_fsys_seek             = fns[8];
    d->fn_fsys_flush            = fns[9];
    d->fn_fsys_flush_vol        = fns[10];
    d->fn_fsys_mkdir            = fns[11];
    d->fn_fsys_rename           = fns[12];
    d->fn_fsys_remove           = fns[13];

    if (fns[1] >= 0x10000ULL && fns[2] >= 0x10000ULL && fns[3] >= 0x10000ULL &&
        fns[4] >= 0x10000ULL && fns[5] >= 0x10000ULL && fns[6] >= 0x10000ULL &&
        fns[7] >= 0x10000ULL && fns[8] >= 0x10000ULL && fns[11] >= 0x10000ULL &&
        fns[12] >= 0x10000ULL && fns[13] >= 0x10000ULL) {
        d->fsys_avail = 1u;
    }
    return d->fsys_avail;
}

typedef struct {
    u32   is_fsys;
    u32   is_open;
    i64   fd;
    void *hdl;
} xh_file_t;

static int xh_file_open_ro(volatile struct xhalf_data *d, u32 is_fsys, const char *path, xh_file_t *out) {
    out->is_fsys = is_fsys; out->is_open = 0u; out->fd = -1; out->hdl = (void *)0;
    if (!xh_fd_acquire(d)) return 0;
    if (is_fsys) {
        void *h = (void *)0;
        if (((fsys_open_t)d->fn_fsys_open)(path, &h, FSYS_CMN_O_RDONLY) != 0 || !h) {
            xh_fd_release(d); return 0;
        }
        out->hdl = h; out->is_open = 1u; return 1;
    }
    i64 fd = xh_sys(XH_NR_OPENAT, XH_AT_FDCWD, (i64)(u64)path, XH_O_RDONLY, 0, 0, 0);
    if (fd < 0) { xh_fd_release(d); return 0; }
    out->fd = fd; out->is_open = 1u; return 1;
}

static int xh_file_open_wr_new(volatile struct xhalf_data *d, u32 is_fsys, const char *path, xh_file_t *out) {
    out->is_fsys = is_fsys; out->is_open = 0u; out->fd = -1; out->hdl = (void *)0;
    if (!xh_fd_acquire(d)) return 0;
    if (is_fsys) {
        void *h = (void *)0;
        if (((fsys_open_t)d->fn_fsys_open)(path, &h, FSYS_CMN_O_WR_NEW) != 0 || !h) {
            xh_fd_release(d); return 0;
        }
        out->hdl = h; out->is_open = 1u; return 1;
    }
    i64 fd = xh_sys(XH_NR_OPENAT, XH_AT_FDCWD, (i64)(u64)path, XH_O_WR_NEW, 0644, 0, 0);
    if (fd < 0) { xh_fd_release(d); return 0; }
    out->fd = fd; out->is_open = 1u; return 1;
}

static void xh_file_close(volatile struct xhalf_data *d, xh_file_t *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) {
        if (f->hdl) (void)((fsys_close_t)d->fn_fsys_close)(f->hdl);
        f->hdl = (void *)0;
    } else {
        if (f->fd >= 0) (void)xh_sys(XH_NR_CLOSE, f->fd, 0, 0, 0, 0, 0);
        f->fd = -1;
    }
    f->is_open = 0u;
    xh_fd_release(d);
}

static i64 xh_file_size(volatile struct xhalf_data *d, xh_file_t *f) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        return (((fsys_seek_t)d->fn_fsys_seek)(f->hdl, 0, 2 /* SEEK_END */, &pos) == 0) ? (i64)pos : -1;
    }
    return xh_sys(XH_NR_LSEEK, f->fd, 0, 2, 0, 0, 0);
}

static int xh_file_seek_abs(volatile struct xhalf_data *d, xh_file_t *f, u64 off) {
    if (!f || !f->is_open) return 0;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        return (((fsys_seek_t)d->fn_fsys_seek)(f->hdl, (i64)off, 0 /* SEEK_SET */, &pos) == 0) ? 1 : 0;
    }
    return (xh_sys(XH_NR_LSEEK, f->fd, (i64)off, 0, 0, 0, 0) >= 0) ? 1 : 0;
}

static u32 xh_file_read_exact(volatile struct xhalf_data *d, xh_file_t *f, u8 *dst, u32 max_bytes) {
    u32 total = 0u;
    while (total < max_bytes) {
        u32 chunk = max_bytes - total;
        if (chunk > 65536u) chunk = 65536u;
        i64 r = f->is_fsys
            ? (i64)((fsys_read_t)d->fn_fsys_read)(f->hdl, (void *)(dst + total), (int)chunk)
            : xh_sys(XH_NR_READ, f->fd, (i64)(u64)(dst + total), (i64)chunk, 0, 0, 0);
        if (r <= 0) break;
        total += (u32)r;
    }
    return total;
}

static int xh_file_write_all(volatile struct xhalf_data *d, xh_file_t *f, const u8 *src, u32 len) {
    u32 done = 0u;
    while (done < len) {
        u32 chunk = len - done;
        if (chunk > 32768u) chunk = 32768u;
        i64 w = f->is_fsys
            ? (i64)((fsys_write_t)d->fn_fsys_write)(f->hdl, (const void *)(src + done), (int)chunk)
            : xh_sys(XH_NR_WRITE, f->fd, (i64)(u64)(src + done), (i64)chunk, 0, 0, 0);
        if (w <= 0) return 0;
        done += (u32)w;
    }
    return 1;
}

static int xh_file_flush(volatile struct xhalf_data *d, xh_file_t *f) {
    if (!f || !f->is_open) return 0;
    if (f->is_fsys) {
        return (d->fn_fsys_flush >= 0x10000ULL) ? ((((fsys_flush_t)d->fn_fsys_flush)(f->hdl) == 0) ? 1 : 0) : 1;
    }
    return (xh_sys(XH_NR_FSYNC, f->fd, 0, 0, 0, 0, 0) >= 0) ? 1 : 0;
}

static void xh_path_unlink(volatile struct xhalf_data *d, u32 is_fsys, const char *path) {
    if (is_fsys) (void)((fsys_remove_t)d->fn_fsys_remove)(path);
    else (void)xh_sys(XH_NR_UNLINKAT, XH_AT_FDCWD, (i64)(u64)path, 0, 0, 0, 0);
}

/* Atomic write: .TMP -> Fsys_Flush -> Fsys_Close -> Fsys_Rename(basename) -> Fsys_FlushVolume! */
static int xh_atomic_write_file(volatile struct xhalf_data *d, u32 is_fsys,
                                const char *tmp_path, const char *dst_path,
                                const u8 *buf, u32 len) {
    xh_file_t fout;
    if (!xh_file_open_wr_new(d, is_fsys, tmp_path, &fout)) return 0;
    int ok = xh_file_write_all(d, &fout, buf, len) && xh_file_flush(d, &fout);
    xh_file_close(d, &fout);
    if (!ok) { xh_path_unlink(d, is_fsys, tmp_path); return 0; }

    if (is_fsys) {
        const char *dst_base = xhalf_path_basename(dst_path);
        (void)((fsys_remove_t)d->fn_fsys_remove)(dst_path);
        if (((fsys_rename_t)d->fn_fsys_rename)(tmp_path, dst_base) != 0) {
            xh_path_unlink(d, 1u, tmp_path);
            return 0;
        }
        if (d->fn_fsys_flush_vol >= 0x10000ULL && d->fsys_drive_ch >= (u32)'A' && d->fsys_drive_ch <= (u32)'Z') {
            (void)((fsys_flush_vol_t)d->fn_fsys_flush_vol)((char)d->fsys_drive_ch);
        }
    } else {
        if (xh_sys(XH_NR_RENAMEAT, XH_AT_FDCWD, (i64)(u64)tmp_path,
                   XH_AT_FDCWD, (i64)(u64)dst_path, 0, 0) < 0) {
            xh_path_unlink(d, 0u, tmp_path);
            return 0;
        }
    }
    return 1;
}

static int xh_should_yield_io(void *vctx) {
    volatile struct xhalf_data *d = (volatile struct xhalf_data *)vctx;
    if (!d) return 1;
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 1;
    if (__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == (u32)XHALF_MODE_OFF) return 1;
    u32 sm = xh_read_sysmode();
    d->last_sm = sm;
    if (sm == 4u) {
        __atomic_add_fetch(&d->playback_yields, 1u, __ATOMIC_RELAXED);
        return 1;
    }
    if (xh_read_rec_status() != 0u || xh_read_still_stat() != 0u) return 1;
    return 0;
}

/* Load a JPEG into sc->src_buf: primary JPEG directly if <= 4 MiB, else Sony MPF 1616x1080 screennail! */
static u32 xh_load_jpg_for_diptych(volatile struct xhalf_data *d, u32 is_fsys,
                                   const char *path, struct xhalf_scratch *sc, u32 *out_ori) {
    if (out_ori) *out_ori = 1u;
    xh_file_t fin;
    if (!xh_file_open_ro(d, is_fsys, path, &fin)) return 0u;
    i64 fsz = xh_file_size(d, &fin);
    if (fsz < 64 || !xh_file_seek_abs(d, &fin, 0ULL)) {
        xh_file_close(d, &fin);
        return 0u;
    }

    u32 loaded = 0u;
    if ((u64)fsz <= (u64)XHALF_MAX_SRC_JPG_BYTES) {
        loaded = xh_file_read_exact(d, &fin, sc->src_buf, (u32)fsz);
        if (loaded >= 20u && out_ori) {
            *out_ori = xhalf_probe_exif_orientation(sc->src_buf, loaded);
        }
    } else {
        /* Large 33MP Sony .JPG: probe first 64 KB for EXIF orientation & MPF 1616x1080 screennail */
        u32 plen = xh_file_read_exact(d, &fin, sc->src_buf, XHALF_MPF_PROBE_BYTES);
        if (plen >= 32u) {
            if (out_ori) *out_ori = xhalf_probe_exif_orientation(sc->src_buf, plen);
            u32 poff = 0u, psz = 0u;
            if (xhalf_probe_mpf_preview(sc->src_buf, plen, (u64)fsz, &poff, &psz)) {
                if (xh_file_seek_abs(d, &fin, (u64)poff)) {
                    loaded = xh_file_read_exact(d, &fin, sc->src_buf, psz);
                }
            }
        }
    }
    xh_file_close(d, &fin);
    if (loaded < 64u || sc->src_buf[0] != 0xFFu || sc->src_buf[1] != 0xD8u) return 0u;
    return loaded;
}

static int xh_verify_jpg_readable(volatile struct xhalf_data *d, u32 is_fsys, const char *path) {
    xh_file_t fin;
    if (!xh_file_open_ro(d, is_fsys, path, &fin)) return 0;
    u8 hdr[4] = { 0u, 0u, 0u, 0u };
    u32 n = xh_file_read_exact(d, &fin, hdr, 2u);
    xh_file_close(d, &fin);
    return (n == 2u && hdr[0] == 0xFFu && hdr[1] == 0xD8u) ? 1 : 0;
}

static int xh_probe_dcim_offstack_cb(char drv, void *vctx) {
    volatile struct xhalf_data *d = (volatile struct xhalf_data *)vctx;
    if (!d || d->fn_fsys_find_first < 0x10000ULL || drv < 'A' || drv > 'Z') return 0;
    fsys_find_first_t p_ff = (fsys_find_first_t)d->fn_fsys_find_first;
    u8 *fctx = (u8 *)(void *)d->scan_buf.fsys_find_ctx;
    for (u32 i = 0u; i < 64u; ++i) fctx[i] = 0u;
    char pat[12];
    pat[0] = drv; pat[1] = ':'; pat[2] = '/'; pat[3] = 'D';
    pat[4] = 'C'; pat[5] = 'I'; pat[6] = 'M'; pat[7] = '\0';
    if (p_ff(pat, FSYS_CMN_ATTR_ALL, fctx) == 0 && (fctx[0x26u] & 0x10u) != 0u) return 1;
    pat[7] = '/'; pat[8] = '*'; pat[9] = '\0';
    return (p_ff(pat, FSYS_CMN_ATTR_ALL, fctx) == 0) ? 1 : 0;
}

__attribute__((noinline))
static void xh_scan_out_dir_seqs(volatile struct xhalf_data *d, u32 is_fsys, const char *out_dir) {
    u32 max_dipt = d->dipt_seq;
    u32 max_roll = d->roll_id;
    if (is_fsys) {
        char pat[64];
        u32 p = xh_append_str(pat, 0u, sizeof(pat), out_dir);
        (void)xh_append_str(pat, p, sizeof(pat), "/*");
        void *ctx = (void *)d->scan_buf.fsys_find_ctx;
        if (((fsys_find_first_t)d->fn_fsys_find_first)(pat, FSYS_CMN_ATTR_ALL, ctx) == 0) {
            for (u32 g = 0u; g < 16384u; g++) {
                const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
                u32 seq = 0u;
                if (nm) {
                    if (xhalf_parse_dipt_seq(nm, &seq) && seq > max_dipt) max_dipt = seq;
                    if (xhalf_parse_roll_seq(nm, &seq) && seq > max_roll) max_roll = seq;
                }
                if (((fsys_find_next_t)d->fn_fsys_find_next)(ctx) != 0) break;
            }
        }
    }
    d->dipt_seq     = max_dipt;
    d->seq_scanned  = 1u;
    if (!d->roll_scanned) {
        d->roll_id      = max_roll + 1u;
        d->roll_scanned = 1u;
    }
}

__attribute__((noinline))
static int xh_write_roll_manifest_sd(volatile struct xhalf_data *d, u32 is_fsys,
                                     u32 roll_id, u32 exp_cur, u32 exp_target,
                                     const char *status_str, u32 mode, const char *shot_rel) {
    char m_prev[1536];
    char m_next[1792];
    char rname[24], tmp_p[96], dst_p[96];

    (void)xhalf_format_roll_name(rname, sizeof(rname), roll_id, ".TXT");
    u32 p = xh_append_str(dst_p, 0u, sizeof(dst_p), (const char *)d->out_dir);
    p = xh_append_ch(dst_p, p, sizeof(dst_p), '/');
    (void)xh_append_str(dst_p, p, sizeof(dst_p), rname);

    (void)xhalf_format_roll_name(rname, sizeof(rname), roll_id, ".TMP");
    p = xh_append_str(tmp_p, 0u, sizeof(tmp_p), (const char *)d->out_dir);
    p = xh_append_ch(tmp_p, p, sizeof(tmp_p), '/');
    (void)xh_append_str(tmp_p, p, sizeof(tmp_p), rname);

    u32 prev_len = 0u;
    if (exp_cur > 1u || (!shot_rel || shot_rel[0] == '\0')) {
        xh_file_t fin;
        if (xh_file_open_ro(d, is_fsys, dst_p, &fin)) {
            prev_len = xh_file_read_exact(d, &fin, (u8 *)m_prev, (u32)sizeof(m_prev) - 1u);
            xh_file_close(d, &fin);
        }
    }
    m_prev[prev_len] = '\0';

    u32 next_len = xhalf_build_roll_manifest(
        m_prev, prev_len, roll_id, exp_cur, exp_target,
        status_str, mode, shot_rel, m_next, (u32)sizeof(m_next));
    if (next_len == 0u) return 0;
    return xh_atomic_write_file(d, is_fsys, tmp_p, dst_p, (const u8 *)m_next, next_len);
}

/* Stitch Frame A + Frame B into 1920x1280 Diptych JPEG atomically at <out_dir>/DIPT_####.JPG */
__attribute__((noinline))
static u32 xh_stitch_diptych_sd(volatile struct xhalf_data *d, u32 mode) {
    if (xh_should_yield_io((void *)d)) return (u32)XHALF_ERR_PREEMPTED;
    u32 is_fsys = d->active_is_fsys;
    u32 theme   = xhalf_mode_border_theme(mode);

    struct xhalf_scratch *sc = xh_alloc_scratch(d);
    if (!sc) return (u32)XHALF_ERR_MMAP;

    xhalf_layout_t lay;
    (void)xhalf_make_layout(XHALF_CANVAS_W, XHALF_CANVAS_H, XHALF_BORDER_PX, XHALF_DIVIDER_PX, &lay);
    xhalf_fill_diptych_border(sc->rgb_canvas, &lay, theme);

    u32 ori_a = 1u;
    u32 len_a = xh_load_jpg_for_diptych(d, is_fsys, (const char *)d->frame_a_path, sc, &ori_a);
    if (len_a == 0u) {
        xh_free_scratch(d, sc);
        return (u32)XHALF_ERR_IO;
    }
    xhalf_err_t er = xhalf_jpeg_decode_into_rect(
        sc->src_buf, len_a, ori_a,
        sc->rgb_canvas, lay.canvas_w, lay.canvas_h,
        lay.left_x, lay.left_y, lay.half_w, lay.half_h,
        &sc->dec, xh_should_yield_io, (void *)d);
    if (er != XHALF_OK) {
        xh_free_scratch(d, sc);
        return (u32)er;
    }

    u32 ori_b = 1u;
    u32 len_b = xh_load_jpg_for_diptych(d, is_fsys, (const char *)d->frame_b_path, sc, &ori_b);
    if (len_b == 0u) {
        xh_free_scratch(d, sc);
        return (u32)XHALF_ERR_IO;
    }
    er = xhalf_jpeg_decode_into_rect(
        sc->src_buf, len_b, ori_b,
        sc->rgb_canvas, lay.canvas_w, lay.canvas_h,
        lay.right_x, lay.right_y, lay.half_w, lay.half_h,
        &sc->dec, xh_should_yield_io, (void *)d);
    if (er != XHALF_OK) {
        xh_free_scratch(d, sc);
        return (u32)er;
    }

    u32 out_len = 0u;
    er = xhalf_jpeg_encode_rgb(
        sc->rgb_canvas, lay.canvas_w, lay.canvas_h, XHALF_JPEG_QUALITY,
        sc->out_jpg, XHALF_MAX_OUT_JPG_BYTES, &out_len,
        &sc->enc, xh_should_yield_io, (void *)d);
    if (er == XHALF_ERR_OUT_CAP) {
        er = xhalf_jpeg_encode_rgb(
            sc->rgb_canvas, lay.canvas_w, lay.canvas_h, 80u,
            sc->out_jpg, XHALF_MAX_OUT_JPG_BYTES, &out_len,
            &sc->enc, xh_should_yield_io, (void *)d);
    }
    if (er != XHALF_OK || out_len < 64u) {
        xh_free_scratch(d, sc);
        return (er != XHALF_OK) ? (u32)er : (u32)XHALF_ERR_ENCODE;
    }

    xh_scan_out_dir_seqs(d, is_fsys, (const char *)d->out_dir);
    u32 next_seq = d->dipt_seq + 1u;

    char fname[24], tmp_p[96], dst_p[96];
    (void)xhalf_format_dipt_name(fname, sizeof(fname), next_seq, ".TMP");
    u32 p = xh_append_str(tmp_p, 0u, sizeof(tmp_p), (const char *)d->out_dir);
    p = xh_append_ch(tmp_p, p, sizeof(tmp_p), '/');
    (void)xh_append_str(tmp_p, p, sizeof(tmp_p), fname);

    (void)xhalf_format_dipt_name(fname, sizeof(fname), next_seq, ".JPG");
    p = xh_append_str(dst_p, 0u, sizeof(dst_p), (const char *)d->out_dir);
    p = xh_append_ch(dst_p, p, sizeof(dst_p), '/');
    (void)xh_append_str(dst_p, p, sizeof(dst_p), fname);

    int wr_ok = xh_atomic_write_file(d, is_fsys, tmp_p, dst_p, sc->out_jpg, out_len);
    xh_free_scratch(d, sc); /* mmap_live -> 0 immediately! */
    if (!wr_ok) return (u32)XHALF_ERR_IO;

    d->dipt_seq       = next_seq;
    d->diptychs_saved++;
    d->last_out_bytes = out_len;
    return (u32)XHALF_OK;
}

__attribute__((noinline))
static int xh_poll_newest_jpg_fsys(volatile struct xhalf_data *d, u32 *out_hash) {
    if (d->fn_fsys_get_drive_letter < 0x10000ULL) return 0;
    fsys_get_mount_drives_t p_gmd = (d->fn_fsys_get_mount_drives >= 0x10000ULL)
        ? (fsys_get_mount_drives_t)d->fn_fsys_get_mount_drives : (fsys_get_mount_drives_t)0;
    const volatile u8 *slots = (const volatile u8 *)0;
    if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        slots = (const volatile u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF);
    }
    char drv = fsys_resolve_sd_drive_v45(
        (fsys_cmn_getdrv_fn_t)d->fn_fsys_get_drive_letter,
        (fsys_cmn_getmnt_fn_t)p_gmd,
        slots,
        xh_probe_dcim_offstack_cb,
        (void *)d);
    if (drv < 'A' || drv > 'Z') return 0;

    char dcim_root[12], pat[96];
    dcim_root[0] = drv; dcim_root[1] = ':'; dcim_root[2] = '/';
    dcim_root[3] = 'D'; dcim_root[4] = 'C'; dcim_root[5] = 'I'; dcim_root[6] = 'M'; dcim_root[7] = '\0';

    u32 p = xh_append_str(pat, 0u, sizeof(pat), dcim_root);
    (void)xh_append_str(pat, p, sizeof(pat), "/*");

    void *ctx = (void *)d->scan_buf.fsys_find_ctx;
    fsys_find_first_t p_ff = (fsys_find_first_t)d->fn_fsys_find_first;
    fsys_find_next_t  p_fn = (fsys_find_next_t)d->fn_fsys_find_next;

    char best_dir[16];
    best_dir[0] = '\0';
    if (p_ff(pat, FSYS_CMN_ATTR_ALL, ctx) == 0) {
        for (u32 g = 0u; g < 1024u; g++) {
            const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
            u8 attr        = *(const u8 *)((const u8 *)ctx + 0x26u);
            if (nm && (attr & 0x10u) != 0u && xhalf_is_camera_dcim_dir(nm)) {
                if (best_dir[0] == '\0' || xh_strcmp_lex(nm, best_dir) > 0) {
                    xh_copy_cstr(best_dir, sizeof(best_dir), nm);
                }
            }
            if (p_fn(ctx) != 0) break;
        }
    }
    if (best_dir[0] == '\0') {
        d->baseline_seeded = 1u;
        return 0;
    }
    d->fsys_drive_ch = (u32)(u8)drv;

    char cam_dir[48];
    p = xh_append_str(cam_dir, 0u, sizeof(cam_dir), dcim_root);
    p = xh_append_ch(cam_dir, p, sizeof(cam_dir), '/');
    (void)xh_append_str(cam_dir, p, sizeof(cam_dir), best_dir);

    p = xh_append_str(pat, 0u, sizeof(pat), cam_dir);
    (void)xh_append_str(pat, p, sizeof(pat), "/*");

    char best_jpg[24];
    best_jpg[0] = '\0';
    if (p_ff(pat, FSYS_CMN_ATTR_ALL, ctx) == 0) {
        for (u32 g = 0u; g < 32768u; g++) {
            const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
            u8 attr        = *(const u8 *)((const u8 *)ctx + 0x26u);
            if (nm && (attr & 0x10u) == 0u && nm[0] != '.' && xh_endswith_ci(nm, ".JPG")) {
                if (best_jpg[0] == '\0' || xh_strcmp_lex(nm, best_jpg) > 0) {
                    xh_copy_cstr(best_jpg, sizeof(best_jpg), nm);
                }
            }
            if (p_fn(ctx) != 0) break;
        }
    }
    if (best_jpg[0] == '\0') {
        d->baseline_seeded = 1u;
        return 0;
    }

    char rel[32];
    p = xh_append_str(rel, 0u, sizeof(rel), best_dir);
    p = xh_append_ch(rel, p, sizeof(rel), '/');
    (void)xh_append_str(rel, p, sizeof(rel), best_jpg);
    u32 h = xh_str_hash(rel);

    if (!d->baseline_seeded) {
        d->last_shot_hash  = h;
        d->baseline_seeded = 1u;
        return 0;
    }
    if (h == d->last_shot_hash) return 0;

    char full_p[96];
    p = xh_append_str(full_p, 0u, sizeof(full_p), cam_dir);
    p = xh_append_ch(full_p, p, sizeof(full_p), '/');
    (void)xh_append_str(full_p, p, sizeof(full_p), best_jpg);

    i64 jsz = -1;
    xh_file_t jf;
    if (xh_file_open_ro(d, 1u, full_p, &jf)) {
        jsz = xh_file_size(d, &jf);
        xh_file_close(d, &jf);
    }
    u32 still_st = xh_read_still_stat();
    if (jsz < 64 || !xhalf_barrier_step((xhalf_size_barrier_t *)&d->barrier, still_st, h, (u64)jsz)) {
        return 0;
    }

    p = xh_append_str((char *)d->out_dir, 0u, sizeof(d->out_dir), dcim_root);
    (void)xh_append_str((char *)d->out_dir, p, sizeof(d->out_dir), "/105DIPT");
    (void)((fsys_mkdir_t)d->fn_fsys_mkdir)((const char *)d->out_dir);
    xh_scan_out_dir_seqs(d, 1u, (const char *)d->out_dir);

    xh_copy_cstr((char *)d->frame_b_path, sizeof(d->frame_b_path), full_p);
    xh_copy_cstr((char *)d->frame_b_rel,  sizeof(d->frame_b_rel),  rel);
    d->active_is_fsys = 1u;
    *out_hash = h;
    return 1;
}
#else
static inline struct xhalf_scratch *xh_alloc_scratch(volatile struct xhalf_data *d) {
    struct xhalf_scratch *sc = (struct xhalf_scratch *)host_xh_alloc_scratch();
    if (!sc) return (struct xhalf_scratch *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    return sc;
}

static inline void xh_free_scratch(volatile struct xhalf_data *d, struct xhalf_scratch *sc) {
    if (!sc) return;
    host_xh_free_scratch((void *)sc);
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}
#endif /* !HOST_TEST */

/* =========================================================================
 * 4. Lazy Background Worker Thread (`xhalf_worker_main`)
 * ========================================================================= */
static void xh_ensure_worker(volatile struct xhalf_data *d);

__attribute__((noinline))
static int xh_worker_step(volatile struct xhalf_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == (u32)XHALF_MODE_OFF) return 0;

    u32 sm = xh_read_sysmode();
    d->last_sm = sm;
    if (sm == 4u) {
        __atomic_add_fetch(&d->playback_yields, 1u, __ATOMIC_RELAXED);
        xh_sleep_ms(120u);
        return 1;
    }

    u32 rec_st   = xh_read_rec_status();
    u32 still_st = xh_read_still_stat();
    if (rec_st != 0u || still_st != 0u) {
        (void)xhalf_barrier_step((xhalf_size_barrier_t *)&d->barrier, 1u, 0u, 0ULL);
        xh_sleep_ms(60u);
        return 1;
    }

    /* Handle explicit Finish / Reset Roll request from menu Row 6 */
    u32 rreq = __atomic_load_n(&d->reset_req_seq, __ATOMIC_ACQUIRE);
    if (rreq != d->reset_seen_seq) {
        d->reset_seen_seq = rreq;
#ifndef HOST_TEST
        if (d->roll_exp > 0u && d->out_dir[0] != '\0' && d->fsys_avail) {
            (void)xh_write_roll_manifest_sd(d, d->active_is_fsys, d->roll_id ? d->roll_id : 1u,
                                            d->roll_exp, d->roll_target ? d->roll_target : 24u,
                                            "FINISHED", mode, "");
            d->rolls_completed++;
            d->roll_id++;
        }
#endif
        d->roll_exp     = 0u;
        d->has_frame_a  = 0u;
        d->frame_a_hash = 0u;
        d->frame_a_path[0] = '\0';
    }

#ifndef HOST_TEST
    if (xh_ensure_fsys(d)) {
        u32 shot_hash = 0u;
        if (xh_poll_newest_jpg_fsys(d, &shot_hash)) {
            d->last_shot_hash = shot_hash;
            (void)xhalf_barrier_step((xhalf_size_barrier_t *)&d->barrier, 1u, 0u, 0ULL);

            u32 roll_tgt   = xhalf_mode_roll_target(mode);
            u32 roll_done  = 0u;
            u32 cur_exp    = 0u;
            if (roll_tgt > 0u) {
                d->roll_target = roll_tgt;
                if (d->roll_id == 0u) d->roll_id = 1u;
                d->roll_exp++;
                cur_exp = d->roll_exp;
                roll_done = (cur_exp >= roll_tgt) ? 1u : 0u;
                (void)xh_write_roll_manifest_sd(d, 1u, d->roll_id, cur_exp, roll_tgt,
                                                roll_done ? "COMPLETE" : "ACTIVE",
                                                mode, (const char *)d->frame_b_rel);
                if (roll_done) {
                    d->rolls_completed++;
                    d->roll_exp = 0u;
                    d->roll_id++;
                }
            }

            char tmsg[48];
            if (xhalf_mode_uses_diptych(mode)) {
                if (!d->has_frame_a) {
                    if (xh_verify_jpg_readable(d, 1u, (const char *)d->frame_b_path)) {
                        xh_copy_cstr((char *)d->frame_a_path, sizeof(d->frame_a_path), (const char *)d->frame_b_path);
                        d->frame_a_hash = shot_hash;
                        d->has_frame_a  = 1u;
                        (void)xhalf_format_frame1_toast(tmsg, cur_exp, roll_tgt);
                        xh_emit_toast(d, UX_PRIO_ACTION, UX_ACCENT_GOLD, tmsg);
                    }
                } else {
                    u32 rc = xh_stitch_diptych_sd(d, mode);
                    if (rc == (u32)XHALF_OK) {
                        d->has_frame_a     = 0u;
                        d->frame_a_hash    = 0u;
                        d->frame_a_path[0] = '\0';
                        if (roll_done) {
                            (void)xhalf_format_roll_complete_toast(tmsg, roll_tgt);
                        } else {
                            (void)xhalf_format_dipt_saved_toast(tmsg, d->dipt_seq);
                        }
                        xh_emit_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, tmsg);
                    } else if (rc == (u32)XHALF_ERR_PREEMPTED) {
                        /* Keep Frame A & retry after Playback/REC finishes */
                    } else {
                        d->err = rc;
                        /* Promote Frame B as fresh Frame A so user never gets stuck */
                        xh_copy_cstr((char *)d->frame_a_path, sizeof(d->frame_a_path), (const char *)d->frame_b_path);
                        d->frame_a_hash = shot_hash;
                        d->has_frame_a  = 1u;
                    }
                }
                if (roll_done) {
                    d->has_frame_a     = 0u;
                    d->frame_a_hash    = 0u;
                    d->frame_a_path[0] = '\0';
                }
            } else if (roll_tgt > 0u) {
                if (roll_done) {
                    (void)xhalf_format_roll_complete_toast(tmsg, roll_tgt);
                    xh_emit_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, tmsg);
                } else {
                    (void)xhalf_format_roll_exp_toast(tmsg, cur_exp, roll_tgt);
                    xh_emit_toast(d, UX_PRIO_ACTION, UX_ACCENT_CYAN, tmsg);
                }
            }
        }
    }
#else
    (void)host_xh_poll_and_process(d, mode);
#endif
    xh_sleep_ms(150u);
    return 1;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6worker"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void *xhalf_worker_main(void *arg) {
    (void)arg;
    volatile struct xhalf_data *d = DATA();
    __atomic_store_n(&d->worker_state, XHALF_WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)xh_sys(XH_NR_SETSCHED, 0, 0 /* SCHED_OTHER */, (i64)(u64)&sp, 0, 0, 0);
    }
#endif

    while (xh_worker_step(d)) { /* runs until mode == OFF or shutdown == 1 */ }

    d->worker_exits++;
    __atomic_store_n(&d->worker_state, XHALF_WORKER_STOPPED, __ATOMIC_SEQ_CST);

    /* Linearizable Off -> Active re-arm closure */
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
        __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST) != (u32)XHALF_MODE_OFF) {
        xh_ensure_worker(d);
    }
    return (void *)0;
}

__attribute__((noinline))
static void xh_ensure_worker(volatile struct xhalf_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = XHALF_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, XHALF_WORKER_STARTING, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
#ifndef HOST_TEST
    static const char s_pt_create[]     = "pthread_create";
    static const char s_pt_init[]       = "pthread_attr_init";
    static const char s_pt_detach[]     = "pthread_attr_setdetachstate";
    static const char s_pt_destroy[]    = "pthread_attr_destroy";
    static const char s_pt_detach_tid[] = "pthread_detach";

    pt_create_t p_create = (pt_create_t)xh_safe_dlsym(s_pt_create);
    if (!p_create || H.e_worker == 0u) {
        d->err = 11u;
        __atomic_store_n(&d->worker_state, XHALF_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_attr_init_t    p_init    = (pt_attr_init_t)xh_safe_dlsym(s_pt_init);
    pt_attr_setint_t  p_detach  = (pt_attr_setint_t)xh_safe_dlsym(s_pt_detach);
    pt_attr_destroy_t p_destroy = (pt_attr_destroy_t)xh_safe_dlsym(s_pt_destroy);

    void *(*fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0ULL, attr[16];
    int rc = -1;
    if (p_init && p_detach && p_destroy) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_detach(attr, 1);
            rc = p_create(&tid, attr, fn, 0);
            (void)p_destroy(attr);
        }
    }
    if (rc != 0) {
        rc = p_create(&tid, 0, fn, 0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)xh_safe_dlsym(s_pt_detach_tid);
            if (p_dt) (void)p_dt(tid);
        }
    }
    if (rc != 0) {
        d->err = 12u;
        __atomic_store_n(&d->worker_state, XHALF_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    d->worker_spawns++;
#else
    if (host_xh_spawn_worker(xhalf_worker_main) != 0) {
        d->err = 12u;
        __atomic_store_n(&d->worker_state, XHALF_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    d->worker_spawns++;
#endif
}

/* =========================================================================
 * 5. Clean Level 38 Put-Back Entrypoint (`hdr.e_putback @ +0x34`)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.7putback"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void xhalf_putback(void) {
    volatile struct xhalf_data *d = DATA();
    if (!d) return;
    __atomic_store_n(&d->mode, (u32)XHALF_MODE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->ui_mode, (u32)XHALF_MODE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_SEQ_CST);
    d->has_frame_a  = 0u;
    d->frame_a_hash = 0u;
    for (u32 w = 0u; w < 60u; w++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_SEQ_CST) == XHALF_WORKER_STOPPED &&
            __atomic_load_n(&d->mmap_live, __ATOMIC_SEQ_CST) == 0u &&
            __atomic_load_n(&d->open_fds, __ATOMIC_SEQ_CST) == 0u) {
            break;
        }
        xh_sleep_ms(20u);
    }
}

/* =========================================================================
 * 6. 5 Native Sony Menu Callbacks (`xhalf_avail` pinned @ +0x40!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 xhalf_avail(void) {
    xh_ensure_labels();
    return 0u; /* Ver. 2.01 ABI: 0 = ENABLED */
}

/* 100% lock-free & syscall-free get(): 0 svc, 0 bl, 0 blr (Capstone audited!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 xhalf_get(void) {
    volatile struct xhalf_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= XHALF_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < XHALF_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 xhalf_set(u32 raw_val) {
    volatile struct xhalf_data *d = DATA();
    if (!d) return 1u;
    xh_ensure_labels();
    if (raw_val < XHALF_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 xhalf_commit(u32 alias) {
    volatile struct xhalf_data *d = DATA();
    if (!d) return 0u;
    xh_ensure_labels();
    u32 st  = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = xh_alias_to_row(alias);
    if (row >= XHALF_NROWS && st >= 1u && st <= XHALF_NROWS) row = st - 1u;
    if (row >= XHALF_NROWS) return 0u;

    d->commits++;
    d->last = XHALF_ALIASES[row];
    d->err  = (u32)XHALF_OK;

    char tmsg[48];
    (void)xhalf_format_mode_toast(tmsg, row);

    if (row == (u32)XHALF_MODE_FINISH_RESET) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != XHALF_WORKER_STOPPED) {
            __atomic_add_fetch(&d->reset_req_seq, 1u, __ATOMIC_RELEASE);
        } else {
            if (d->roll_exp > 0u) {
                d->rolls_completed++;
                d->roll_id++;
            }
            d->roll_exp        = 0u;
            d->has_frame_a     = 0u;
            d->frame_a_hash    = 0u;
            d->frame_a_path[0] = '\0';
        }
        __atomic_store_n(&d->ui_mode, (u32)XHALF_MODE_FINISH_RESET, __ATOMIC_RELEASE);
        xh_emit_toast(d, UX_PRIO_ACTION, UX_ACCENT_TEAL, tmsg);
        return 1u;
    }

    if (row == (u32)XHALF_MODE_OFF) {
        __atomic_store_n(&d->mode, (u32)XHALF_MODE_OFF, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->ui_mode, (u32)XHALF_MODE_OFF, __ATOMIC_RELEASE);
        d->has_frame_a     = 0u;
        d->frame_a_hash    = 0u;
        d->frame_a_path[0] = '\0';
        d->baseline_seeded = 0u;
        d->roll_target     = 0u;
        xh_emit_toast(d, UX_PRIO_INFO, UX_ACCENT_SLATE, tmsg);
        return 1u;
    }

    u32 prev_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 new_tgt   = xhalf_mode_roll_target(row);
    if (prev_mode == (u32)XHALF_MODE_OFF) {
        d->baseline_seeded = 0u;
    }
    if (new_tgt != d->roll_target) {
        if (d->roll_exp > 0u && new_tgt > 0u) d->roll_id++;
        d->roll_exp    = 0u;
        d->roll_target = new_tgt;
    }
    if (!xhalf_mode_uses_diptych(row)) {
        d->has_frame_a     = 0u;
        d->frame_a_hash    = 0u;
        d->frame_a_path[0] = '\0';
    }

    __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->mode, row, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->ui_mode, row, __ATOMIC_RELEASE);
    xh_ensure_worker(d);
    xh_emit_toast(d, UX_PRIO_ACTION, xhalf_mode_uses_diptych(row) ? UX_ACCENT_GOLD : UX_ACCENT_CYAN, tmsg);
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 xhalf_cond(void) {
    xh_ensure_labels();
    return 1u; /* Ver. 2.01 ABI: 1 = VISIBLE */
}
