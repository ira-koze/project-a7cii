/*
 * usb_ssd_rec_block.c — Wave 47/48 Direct External USB-C SSD Movie Recording PIC Block
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 /tmp/, 0 paid Sony licenses,
 * 0 B RX cave in appFw.so/libmpr.so/libInfraFsys.so/libUsbControl.so, 0 ADRP, 0 ARMv8.1 LSE,
 * 0 FP/SIMD, 0 R_AARCH64_ABS64, 0 Section 1B internal string ptrs):
 *   - Native 5-row radio-list menu on exclusive Ver. 2.01 dead donor leaf 0x045E
 *     (Tab 7 Setup > Setup Option G13 Item [8], 0x05A974D8) + 5 sole-owned dead rows
 *     from 0x0221 r[0..4] (aliases 2299..2303, RB-tree 536 -> 1105):
 *       0: Off (Internal SD)     (REC-guarded disarm + unmount + restore stock USB-C role/Host)
 *       1: Probe USB-C SSD       (Safe reversible 5V/900mA VBUS Source + DWC3 Host activation +
 *                                 /proc/modules + sysfs USB/SCSI + live Beets PD telemetry)
 *       2: Mount & Bench SSD     (Auto Host/VBUS if needed + Fsys_Mount + exFAT verify + 4 MiB bench)
 *       3: Movie Rec -> SSD      (Auto Host/VBUS + RW .got.plt movie-only M4ROOT routing + auto-flush)
 *       4: Safe Eject SSD        (REC-guarded disarm + Fsys_FlushVolume + Fsys_Unmount + BLKFLSBUF +
 *                                 clean StopHost & Beets DRP stock role restore)
 *   - Hardware Safety (Ver. 2.01 silicon-verified):
 *       * /dev/usb/buspwr ioctl 0xf20d (2 = 5V/900mA Source, 1 = restore stock DRP/Sink-default).
 *       * Cypress CCG3 (fw2_normal_cfg.cyacd) HW OCP/OVP remains 100% enabled at 5V/900mA max.
 *       * NEVER calls ioctl 0xf20a (unsafe raw ptr deref); ioctl 0xf20e uses __arch_copy_to_user.
 *       * Only invokes UsbIfWrapper::StartHost(0)/StopHost() when CUsbSvc is verified IDLE (5)
 *         with non-empty host_list (zero deadlock risk, zero collision with active PC Gadget).
 *   - Zero stills redirection: C:/DCIM/... and C:/PRIVATE/CINEMALAB/... stay 100% on internal SD.
 *   - Zero collision with sd_speed_unlock_c2_v1 (touches RW .got.plt only, never 0x1056b0 / 0x3551a9c).
 *   - Clean Level 38 Put-Back hook @ H+0x34 restores all saved .got.plt slots, unmounts & restores USB role.
 */

#include <stdint.h>
#include "usb_ssd_rec_core.h"
#include "fsys_sd_common.h"
#include "ux_toast_bus.h"
#include "natv_card_bus.h"

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t  i64;

/* Linux AArch64 Syscall Numbers (100% libc-free freestanding) */
#define USSD_NR_IOCTL          29L
#define USSD_NR_OPENAT         56L
#define USSD_NR_CLOSE          57L
#define USSD_NR_GETDENTS64     61L
#define USSD_NR_READ           63L
#define USSD_NR_WRITE          64L
#define USSD_NR_PWRITE64       68L
#define USSD_NR_NANOSLEEP      101L
#define USSD_NR_CLOCK_GETTIME  113L
#define USSD_NR_SYSLOG         116L
#define USSD_NR_MUNMAP         215L
#define USSD_NR_MMAP           222L

#define USSD_AT_FDCWD          (-100L)
#define USSD_O_RDONLY          0L
#define USSD_O_WRONLY          1L
#define USSD_O_RDWR            2L
#define USSD_O_DIRECTORY       0x4000L
#define USSD_O_CLOEXEC         0x80000L
#define USSD_BLKFLSBUF         0x1261L
#define USSD_CLOCK_MONOTONIC   1L
#define USSD_SYSLOG_READ_ALL   3L
#define USSD_DMESG_BUF_BYTES   4096u

/* Ver. 2.01 PrFILE2 error for already-mounted device (libInfraFsys.so @ 0x2e37c) */
#define USSD_FSYS_ERR_ALREADY_MOUNTED  0x80000021u

/* Indices into real_fsys[] table (17 hooked libmpr + 7 direct helpers = 24; Fsys_SetFileTime takes handle!) */
enum {
    FS_OPEN = 0,
    FS_MKDIR,
    FS_STAT,
    FS_REMOVE,
    FS_RENAME,
    FS_CHMOD,
    FS_FINDFIRST,
    FS_RMDIRREC,
    FS_COMBINE,
    FS_GETDRVINFO,
    FS_GETFREE,
    FS_ENTERMOV,
    FS_EXITMOV,
    FS_PGENTER,
    FS_PGEXIT,
    FS_PGSTARTWT,
    FS_PGSTOPWT,
    /* Direct-only (not hooked in libmpr.so) */
    FS_MOUNT,
    FS_UNMOUNT,
    FS_FLUSHVOL,
    FS_CLOSE,
    FS_WRITE,
    FS_READ,
    FS_GETDRVLET,
    FS_TOTAL_FNS
};

#define USSD_N_MPR_HOOKS 17u
#define USSD_N_APP_HOOKS 2u

/* Function pointer typedefs matching exact Ver. 2.01 libInfraFsys.so & libUsbControl.so ABIs */
typedef int (*fs_open_t)(const char *path, void **out_hdl, u32 mode);
typedef int (*fs_mkdir_t)(const char *path);
typedef int (*fs_stat_t)(const char *path, void *stat_buf);
typedef int (*fs_remove_t)(const char *path);
typedef int (*fs_rename_t)(const char *old_p, const char *new_p);
typedef int (*fs_chmod_t)(const char *path, u8 attr);
typedef int (*fs_findfirst_t)(const char *pat, u8 attr, void *find_ctx);
typedef int (*fs_rmdirrec_t)(const char *path);
typedef int (*fs_combine_t)(const char *dst_p, const char *src_p);
typedef int (*fs_getdrvinfo_t)(u8 drv, void *info_7c);
typedef int (*fs_getfree_t)(u8 drv, void *info_34);
typedef int (*fs_drv_op_t)(u8 drv);
typedef int (*fs_mount_t)(const char *dev, u32 flags, u8 *out_drv, void *extra);
typedef int (*fs_unmount_t)(u8 drv, u32 flags);
typedef int (*fs_close_t)(void *hdl);
typedef int (*fs_write_t)(void *hdl, const void *buf, int len);
typedef int (*fs_read_t)(void *hdl, void *buf, int len);
typedef int (*fs_getdrvlet_t)(const char *dev);

typedef int (*usbctrl_starthost_t)(void *inst, int port);
typedef int (*usbctrl_stophost_t)(void *inst);

typedef void *(*dlsym_t)(void *, const char *);
typedef int   (*mktext_t)(void *, const char *, void *);
typedef u32  *(*mode_fn_t)(void);
typedef void  (*prop_notify_t)(u32);

/* Inline label slot (0 internal string pointers — 100% Section 1B clean!) */
struct ussd_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[24];
};

#ifndef USSD_INLINE_HOST_POOL
#include "usb_ssd_rec_pool.h"
#endif

/* Standard 64-byte Level 37 PIC block header (reclaim_pb_loader.c ABI) */
struct ussd_hdr {
    u32 magic;       /* +0x00: 'USSD' */
    u32 version;     /* +0x04: 1 */
    u64 base;        /* +0x08: appFw.so load base (filled by L37) */
    u64 data;        /* +0x10: 4 KB anonymous RW state page (filled by L37) */
    u32 e_avail;     /* +0x18: 0x40 */
    u32 e_get;       /* +0x1c */
    u32 e_set;       /* +0x20 */
    u32 e_commit;    /* +0x24 */
    u32 rows_off;    /* +0x28 */
    u32 nrows;       /* +0x2c: 5 */
    u32 e_cond;      /* +0x30 */
    u32 e_putback;   /* +0x34: invoked by reclaim_pb_loader L38 BEFORE unhooking */
    u32 pad[2];      /* +0x38..+0x3f */
};
_Static_assert(sizeof(struct ussd_hdr) == 0x40u, "ussd_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct ussd_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct ussd_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB volatile RAM state page (H.data) */
struct ussd_data {
    /* 0x00..0x4f: L36 20-word telemetry header (dw[0..19]) */
    u32 staged;          /* dw[0]  +0x00 */
    u32 gets;            /* dw[1]  +0x04 */
    u32 commits;         /* dw[2]  +0x08 */
    u32 last;            /* dw[3]  +0x0c */
    u32 label;           /* dw[4]  +0x10 */
    u32 label_id;        /* dw[5]  +0x14 */
    u32 err;             /* dw[6]  +0x18 */
    u32 cur_mode;        /* dw[7]  +0x1c */
    u32 busy;            /* dw[8]  +0x20 */
    u32 ssd_mounted;     /* dw[9]  +0x24 */
    u32 ssd_rec_active;  /* dw[10] +0x28 */
    u32 hooks_installed; /* dw[11] +0x2c */
    u32 rec_in_flight;   /* dw[12] +0x30 */
    u32 ssd_drv;         /* dw[13] +0x34: ASCII 'D'..'Z' or 0 */
    u32 sd_drv;          /* dw[14] +0x38: ASCII 'C' or resolved SD drive */
    u32 usb_speed_mbps;  /* dw[15] +0x3c: 5000 / 480 / 12 / 0 */
    u32 free_mb;         /* dw[16] +0x40 */
    u32 bench_mbps_x10;  /* dw[17] +0x44 */
    u32 routed_ops;      /* dw[18] +0x48 */
    u32 clips_flushed;   /* dw[19] +0x4c */

    /* Extended diagnostics & runtime handles */
    u32 ok_cnt;
    u32 fail_cnt;
    u32 putback_calls;
    u32 toast_sent;
    u32 last_alias;
    u32 last_sm;
    u32 fsys_fs_type;
    u32 ssd_is_ro;
    u32 kmod_mask;
    u32 mmap_live;       /* MUST be 0 when idle / Off / L38! */
    u32 fsys_ready;
    u32 mpr_ready;
    u32 disarm_pending;  /* Set by L38 ussd_putback() if REC is active; completed in ExitMovieRec! */

    /* Wave 48: Reversible USB-C Host + 5V VBUS Source state (restored strictly if we changed it!) */
    u32 vbus_role_changed;   /* 1 iff WE issued ioctl("/dev/usb/buspwr", 0xf20d, 2) */
    u32 host_started_by_us;  /* 1 iff WE invoked UsbIfWrapper::StartHost(0) */
    u32 dwc3_pm_forced_on;   /* 1 iff WE wrote "on" to f10c0000.usb/power/control (fallback) */
    u32 host_act_attempts;
    u32 host_act_ok;
    u32 host_last_rc;        /* USB_SSD_HOST_ACT_* */
    u32 usbctrl_ready;       /* 1 if libUsbControl.so StartHost/StopHost prologues verified */

    u64 libobj_base;
    u64 libfsys_base;
    u64 libmpr_base;
    u64 libusbctrl_base;

    u64 saved_mpr_got[USSD_N_MPR_HOOKS];
    u64 saved_app_got[USSD_N_APP_HOOKS];
    u64 real_fsys[FS_TOTAL_FNS];

    u64 rec_labels[2u * USSD_NLABELS];
    struct usb_ssd_probe_info probe;
    char mounted_dev[16];
};
_Static_assert(__builtin_offsetof(struct ussd_data, err)           == 0x18u, "dw[6] err");
_Static_assert(__builtin_offsetof(struct ussd_data, cur_mode)      == 0x1cu, "dw[7] cur_mode");
_Static_assert(__builtin_offsetof(struct ussd_data, clips_flushed) == 0x4cu, "dw[19] clips_flushed");
_Static_assert(sizeof(struct ussd_data) <= 4096u, "ussd_data must fit in 4 KB page");

/* Forward declarations for ABI entry points & shims */
u32  ussd_avail(void);
u32  ussd_get(void);
u32  ussd_set(u32 raw_val);
u32  ussd_commit(u32 alias);
u32  ussd_cond(void);
void ussd_putback(void);

static int shim_fsys_open(const char *path, void **out_hdl, u32 mode);
static int shim_fsys_mkdir(const char *path);
static int shim_fsys_stat(const char *path, void *stat_buf);
static int shim_fsys_remove(const char *path);
static int shim_fsys_rename(const char *old_p, const char *new_p);
static int shim_fsys_chmod(const char *path, u8 attr);
static int shim_fsys_findfirst(const char *pat, u8 attr, void *find_ctx);
static int shim_fsys_rmdirrec(const char *path);
static int shim_fsys_combine(const char *dst_p, const char *src_p);
static int shim_fsys_getdrvinfo(u8 drv, void *info_7c);
static int shim_fsys_getfree(u8 drv, void *info_34);
static int shim_fsys_entermov(u8 drv);
static int shim_fsys_exitmov(u8 drv);
static int shim_fsys_pgenter(u8 drv);
static int shim_fsys_pgexit(u8 drv);
static int shim_fsys_pgstartwt(u8 drv);
static int shim_fsys_pgstopwt(u8 drv);
static int shim_app_getdrvinfo(u8 drv, void *info_7c);
static int shim_app_getfree(u8 drv, void *info_34);

static void ussd_restore_hooks(void);
static u32  ussd_flush_and_unmount(void);
static void ussd_deactivate_host_vbus(void);

static inline u32 ussd_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < USB_SSD_NROWS; i++) {
        if (USSD_ALIASES[i] == alias) return i;
    }
    return 0xFFFFFFFFu;
}

static inline void ussd_zero_mem(void *p, u32 n) {
    volatile u8 *b = (volatile u8 *)p;
    for (u32 i = 0u; i < n; i++) b[i] = 0u;
}

static inline void ussd_copy_cstr(volatile char *dst, u32 cap, const char *src) {
    if (!dst || cap == 0u) return;
    u32 i = 0u;
    if (src) {
        while (src[i] != '\0' && i + 1u < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static inline void ussd_store_probe(volatile struct usb_ssd_probe_info *dst, const struct usb_ssd_probe_info *src) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8    *s = (const u8 *)src;
    for (u32 i = 0u; i < (u32)sizeof(*src); i++) d[i] = s[i];
}

/* ================================================================== TARGET AArch64 RUNTIME */
#ifndef HOST_TEST

#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used, visibility("hidden")))
#endif
static const volatile struct ussd_hdr H = {
    USB_SSD_MAGIC, USB_SSD_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, USB_SSD_NROWS, 0u, 0u,
    { 0u, 0u }
};

#define DATA()       ((volatile struct ussd_data *)(u64)H.data)
#define FN(T, OFF)   ((T)(H.base + (u64)(OFF)))
#define USSD_DSB()   __asm__ volatile("dsb sy" ::: "memory")

static inline i64 ussd_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static inline ux_u64 ussd_appfw_base(void) { return (ux_u64)H.base; }

static int ussd_prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != want[i]) return 0;
    }
    return 1;
}

static u64 ussd_mono_ns(void) {
    struct { i64 sec; i64 nsec; } ts = { 0L, 0L };
    if (ussd_sc6(USSD_NR_CLOCK_GETTIME, USSD_CLOCK_MONOTONIC, (i64)(u64)&ts, 0L, 0L, 0L, 0L) != 0L) {
        return 0ULL;
    }
    if (ts.sec < 0L || ts.nsec < 0L) return 0ULL;
    return (u64)ts.sec * 1000000000ULL + (u64)ts.nsec;
}

static void ussd_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } req;
    req.sec  = (i64)(ms / 1000u);
    req.nsec = (i64)(ms % 1000u) * 1000000L;
    (void)ussd_sc6(USSD_NR_NANOSLEEP, (i64)(u64)&req, 0L, 0L, 0L, 0L, 0L);
}

static int ussd_read_file_small(const char *path, char *out, u32 cap, u32 *out_len) {
    if (!path || !out || cap < 2u) return 0;
    out[0] = '\0';
    if (out_len) *out_len = 0u;
    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)path, USSD_O_RDONLY | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (fd < 0L) return 0;
    u32 total = 0u;
    while (total + 1u < cap) {
        i64 r = ussd_sc6(USSD_NR_READ, fd, (i64)(u64)(out + total), (i64)(cap - 1u - total), 0L, 0L, 0L);
        if (r <= 0L) break;
        total += (u32)r;
    }
    (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    out[total] = '\0';
    if (out_len) *out_len = total;
    return 1;
}

static int ussd_write_file_small(const char *path, const char *data, u32 len) {
    if (!path || !data || len == 0u) return 0;
    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)path, USSD_O_WRONLY | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (fd < 0L) return 0;
    i64 w = ussd_sc6(USSD_NR_WRITE, fd, (i64)(u64)data, (i64)len, 0L, 0L, 0L);
    (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return (w > 0L) ? 1 : 0;
}

static int ussd_file_exists_ro(const char *path) {
    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)path, USSD_O_RDONLY | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (fd < 0L) return 0;
    (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return 1;
}

static void ussd_blk_flush_buf(const char *dev_path) {
    if (!dev_path || dev_path[0] == '\0') return;
    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)dev_path, USSD_O_RDONLY | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (fd >= 0L) {
        (void)ussd_sc6(USSD_NR_IOCTL, fd, USSD_BLKFLSBUF, 0L, 0L, 0L, 0L);
        (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    }
}

static int ussd_hex_u64(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4u) | (u64)d;
    }
    *pp = p;
    *out = v;
    return n;
}

static int ussd_ends_with(const char *s, u32 n, const char *suf, u32 sn) {
    if (n < sn) return 0;
    for (u32 i = 0u; i < sn; i++) {
        if (s[n - sn + i] != suf[i]) return 0;
    }
    return 1;
}

/* Single read-only /proc/self/maps scan for libObj.so, libInfraFsys.so, libmpr.so, libUsbControl.so */
__attribute__((noinline))
static void ussd_find_lib_bases(u64 *out_obj, u64 *out_fsys, u64 *out_mpr, u64 *out_usbctrl) {
    static const char s_maps[]    = "/proc/self/maps";
    static const char s_obj[]     = "/libObj.so";
    static const char s_fsys[]    = "/libInfraFsys.so";
    static const char s_mpr[]     = "/libmpr.so";
    static const char s_usbctrl[] = "/libUsbControl.so";

    volatile struct ussd_data *d = DATA();
    u64 obj_b  = __atomic_load_n(&d->libobj_base,     __ATOMIC_ACQUIRE);
    u64 fsys_b = __atomic_load_n(&d->libfsys_base,    __ATOMIC_ACQUIRE);
    u64 mpr_b  = __atomic_load_n(&d->libmpr_base,     __ATOMIC_ACQUIRE);
    u64 uc_b   = __atomic_load_n(&d->libusbctrl_base, __ATOMIC_ACQUIRE);

    if ((!out_obj || obj_b) && (!out_fsys || fsys_b) &&
        (!out_mpr || mpr_b) && (!out_usbctrl || uc_b)) {
        if (out_obj)     *out_obj     = obj_b;
        if (out_fsys)    *out_fsys    = fsys_b;
        if (out_mpr)     *out_mpr     = mpr_b;
        if (out_usbctrl) *out_usbctrl = uc_b;
        return;
    }

    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)s_maps, USSD_O_RDONLY | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (fd < 0L) {
        if (out_obj)     *out_obj     = obj_b;
        if (out_fsys)    *out_fsys    = fsys_b;
        if (out_mpr)     *out_mpr     = mpr_b;
        if (out_usbctrl) *out_usbctrl = uc_b;
        return;
    }

    u8   rbuf[512];
    char line[256];
    u32  ln = 0u;
    int  over = 0;

    for (;;) {
        i64 r = ussd_sc6(USSD_NR_READ, fd, (i64)(u64)rbuf, (i64)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0L) break;
        for (i64 i = 0L; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && ln >= 16u) {
                int is_obj  = (!obj_b  && ussd_ends_with(line, ln, s_obj,     10u));
                int is_fsys = (!fsys_b && ussd_ends_with(line, ln, s_fsys,    16u));
                int is_mpr  = (!mpr_b  && ussd_ends_with(line, ln, s_mpr,     10u));
                int is_uc   = (!uc_b   && ussd_ends_with(line, ln, s_usbctrl, 17u));
                if (is_obj || is_fsys || is_mpr || is_uc) {
                    const char *p = line;
                    u64 lo = 0ULL, hi = 0ULL, off = 1ULL;
                    if (ussd_hex_u64(&p, &lo) && *p++ == '-' && ussd_hex_u64(&p, &hi) && *p++ == ' ') {
                        if (p[0] == 'r' && p[4] == ' ') {
                            p += 5;
                            if (ussd_hex_u64(&p, &off) && off == 0ULL && hi > lo) {
                                if (is_obj)  obj_b  = lo;
                                if (is_fsys) fsys_b = lo;
                                if (is_mpr)  mpr_b  = lo;
                                if (is_uc)   uc_b   = lo;
                            }
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);

    if (obj_b && *(const volatile u32 *)obj_b == 0x464c457fu) {
        __atomic_store_n(&d->libobj_base, obj_b, __ATOMIC_RELEASE);
    } else obj_b = 0ULL;

    if (fsys_b && *(const volatile u32 *)fsys_b == 0x464c457fu) {
        __atomic_store_n(&d->libfsys_base, fsys_b, __ATOMIC_RELEASE);
    } else fsys_b = 0ULL;

    if (mpr_b && *(const volatile u32 *)mpr_b == 0x464c457fu) {
        __atomic_store_n(&d->libmpr_base, mpr_b, __ATOMIC_RELEASE);
    } else mpr_b = 0ULL;

    if (uc_b && *(const volatile u32 *)uc_b == 0x464c457fu) {
        __atomic_store_n(&d->libusbctrl_base, uc_b, __ATOMIC_RELEASE);
    } else uc_b = 0ULL;

    if (out_obj)     *out_obj     = obj_b;
    if (out_fsys)    *out_fsys    = fsys_b;
    if (out_mpr)     *out_mpr     = mpr_b;
    if (out_usbctrl) *out_usbctrl = uc_b;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!ussd_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 2u)) return 0u;
    u32 *p = FN(mode_fn_t, APPFW_SYSTEM_MODE)();
    return p ? *p : 0u;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000ULL) return 1u; /* fail-closed */
    if (!ussd_prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 1u;
    u32 *p = FN(mode_fn_t, APPFW_REC_STAT_FN)();
    return p ? *p : 1u;
}

static void ussd_kick_draw_state_b(void) {
    if (H.base < 0x10000ULL) return;
    if (ussd_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            *(volatile u32 *)dsb_va = 1u;
        }
    }
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000ULL) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000ULL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (ussd_prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(USSD_LEAF_SID);
    }
}

__attribute__((noinline))
static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct ussd_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;

    u64 lb = 0ULL;
    ussd_find_lib_bases(&lb, (u64 *)0, (u64 *)0, (u64 *)0);
    if (!lb && ussd_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u) &&
        *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
        if (a > LIBOBJ_INST && ((a - LIBOBJ_INST) & 0xfffULL) == 0ULL) {
            lb = a - LIBOBJ_INST;
            __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
        }
    }
    if (!lb) return 0u;
    if (!ussd_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !ussd_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[USSD_NLABELS];
    for (u32 i = 0u; i < USSD_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + USSD_LABELS[i].va_a);
        if (!(cur_a == USSD_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (USSD_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + USSD_LABELS[i].va_b);
            if (!(cur_b == USSD_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, USSD_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)s_pm, USSD_O_RDWR, 0L, 0L, 0L);
    if (fd < 0L) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < USSD_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (ussd_sc6(USSD_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + USSD_LABELS[i].va_a), 0L, 0L) != 4L) {
            code = 5u;
            break;
        }
        if (USSD_LABELS[i].va_b) {
            if (ussd_sc6(USSD_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + USSD_LABELS[i].va_b), 0L, 0L) != 4L) {
                code = 5u;
                break;
            }
        }
    }
    (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct ussd_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 0u) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u32 r = label_init_once();
            __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
        }
    }
}

/* Resolve & prologue-verify ALL 24 libInfraFsys.so exports + libmpr.so untouched anchor */
__attribute__((noinline))
static int ussd_resolve_fsys_and_mpr(int need_mpr) {
    volatile struct ussd_data *d = DATA();
    u64 fb = 0ULL, mb = 0ULL;
    ussd_find_lib_bases((u64 *)0, &fb, &mb, (u64 *)0);

    if (!d->fsys_ready) {
        if (!fb) return 0;
        for (u32 i = 0u; i < FS_TOTAL_FNS; i++) {
            u32 off = LIBFSYS_OFFS[i];
            if (!ussd_prologue_ok(fb, (u64)off, LIBFSYS_PROLOGS[i], 2u)) {
                return 0;
            }
            d->real_fsys[i] = fb + (u64)off;
        }
        __atomic_store_n(&d->fsys_ready, 1u, __ATOMIC_RELEASE);
    }

    if (need_mpr && !d->mpr_ready) {
        if (!mb) return 0;
        /* Verify untouched libmpr.so anchor MakeM4RootSubFolder (0 collision w/ sd_speed_unlock!) */
        if (!ussd_prologue_ok(mb, LIBMPR_ANCHOR_VA, G_MPR_ANCHOR, 4u)) {
            return 0;
        }
        __atomic_store_n(&d->mpr_ready, 1u, __ATOMIC_RELEASE);
    }
    return 1;
}

static char ussd_resolve_sd_drive(void) {
    volatile struct ussd_data *d = DATA();
    if (!d->fsys_ready) return '\0';
    fsys_cmn_getdrv_fn_t    fn_gd = (fsys_cmn_getdrv_fn_t)(u64)d->real_fsys[FS_GETDRVLET];
    fsys_cmn_findfirst_fn_t fn_ff = (fsys_cmn_findfirst_fn_t)(u64)d->real_fsys[FS_FINDFIRST];
    const volatile fsys_u8 *slots = (H.base >= 0x10000ULL)
        ? (const volatile fsys_u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF)
        : (const volatile fsys_u8 *)0;
    char drv = fsys_resolve_sd_drive_v45_ff(fn_gd, (fsys_cmn_getmnt_fn_t)0, slots, fn_ff);
    if (drv != '\0') d->sd_drv = (u32)(u8)drv;
    return drv;
}

/* ------------------------------------------------------------------ Wave 48 Native USB-C Host & VBUS Primitives */

/*
 * Verified Ver. 2.01 /dev/usb/buspwr ioctl 0xf20d (by-value arg: 2 = Source 5V/900mA, 1 = restore stock DRP).
 * Keeps Cypress CCG3 hardware OCP/OVP strictly enabled (0 NVRAM, 0 Backup_write).
 */
static int ussd_buspwr_set_role(u32 role) {
    static const char s_buspwr[] = "/dev/usb/buspwr";
    if (role != USB_SSD_PORT_ROLE_RESTORE_DRP && role != USB_SSD_PORT_ROLE_HOST_SOURCE) {
        return 0;
    }
    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)s_buspwr,
                      USSD_O_RDWR | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (fd < 0L) return 0;
    i64 rc = ussd_sc6(USSD_NR_IOCTL, fd, (i64)USB_SSD_BUSPWR_IOCTL_SET_ROLE, (i64)role, 0L, 0L, 0L);
    (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return (rc == 0L) ? 1 : 0;
}

/* Verified Ver. 2.01 /dev/usb/buspwr ioctl 0xf20e (__arch_copy_to_user safe!) -> 0..3 Type-C current state */
static int ussd_buspwr_get_typec_cur(u32 *out_cur) {
    static const char s_buspwr[] = "/dev/usb/buspwr";
    if (!out_cur) return 0;
    *out_cur = 0u;
    i64 fd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)s_buspwr,
                      USSD_O_RDONLY | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (fd < 0L) return 0;
    u32 val = 0u;
    i64 rc = ussd_sc6(USSD_NR_IOCTL, fd, (i64)USB_SSD_BUSPWR_IOCTL_GET_CUR, (i64)(u64)&val, 0L, 0L, 0L);
    (void)ussd_sc6(USSD_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    if (rc == 0L && val <= USB_SSD_TYPEC_CUR_3000MA) {
        *out_cur = val;
        return 1;
    }
    return 0;
}

static int ussd_dwc3_pm_write(int force_on) {
    static const char s_pm[]   = "/sys/devices/platform/soc/f1080000.usbs/f10c0000.usb/power/control";
    static const char s_on[]   = "on";
    static const char s_auto[] = "auto";
    return ussd_write_file_small(s_pm, force_on ? s_on : s_auto, force_on ? 2u : 4u);
}

static int ussd_resolve_usbctrl(u64 *out_base) {
    volatile struct ussd_data *d = DATA();
    u64 uc_b = 0ULL;
    ussd_find_lib_bases((u64 *)0, (u64 *)0, (u64 *)0, &uc_b);
    if (out_base) *out_base = uc_b;
    if (!uc_b) return 0;
    if (!d->usbctrl_ready) {
        if (!ussd_prologue_ok(uc_b, LIBUSBCTRL_GETINST,   G_USBCTRL_GETINST,   4u) ||
            !ussd_prologue_ok(uc_b, LIBUSBCTRL_STARTHOST, G_USBCTRL_STARTHOST, 4u) ||
            !ussd_prologue_ok(uc_b, LIBUSBCTRL_STOPHOST,  G_USBCTRL_STOPHOST,  4u)) {
            return 0;
        }
        __atomic_store_n(&d->usbctrl_ready, 1u, __ATOMIC_RELEASE);
    }
    return 1;
}

/*
 * Read-only CUsbSvc pre-check BEFORE touching /dev/usb/buspwr so an active PC Gadget
 * (MTP / MSC / UVC / PC Remote) is NEVER momentarily bounced by role=2 -> role=1!
 */
__attribute__((noinline))
static int ussd_usbctrl_is_otg_busy(void) {
    u64 uc_b = 0ULL;
    if (!ussd_resolve_usbctrl(&uc_b)) return 0;

    u64 inst  = *(const volatile u64 *)(uc_b + LIBUSBCTRL_INST_PTR);
    u64 usbif = *(const volatile u64 *)(uc_b + LIBUSBCTRL_USBIF_PTR);
    if (inst < 0x10000ULL || usbif < 0x10000ULL) return 0;

    u64 svc = *(const volatile u64 *)(usbif + LIBUSBIF_SVC_OFF);
    if (svc < 0x10000ULL) return 0;

    u32 state    = *(const volatile u32 *)(svc + LIBUSBSVC_STATE_OFF);
    u32 host_did = *(const volatile u32 *)(svc + LIBUSBSVC_HOST_DID_OFF);
    if (state == 5u) return 0;                      /* IDLE -> safe */
    if (state == 3u && host_did == 0x64u) return 0; /* Already Host -> safe */
    return 1;                                       /* Active PC Gadget / busy -> DO NOT bounce VBUS! */
}

/*
 * Check CUsbSvc live state & invoke UsbIfWrapper::StartHost(0) ONLY when verified safe:
 *   Returns:
 *     1  = StartHost(0) succeeded (caller owns StopHost() cleanup!)
 *     2  = Host (0x64) is ALREADY running (do NOT stop on exit)
 *    -1  = OTG busy (active PC Gadget — MUST NOT disrupt!)
 *    -2  = libUsbControl unavailable or host_list empty (fallback to PM/VBUS-only; zero StopHost hang!)
 *    -3  = StartHost(0) returned non-zero error
 */
__attribute__((noinline))
static int ussd_usbctrl_start_host(void) {
    u64 uc_b = 0ULL;
    if (!ussd_resolve_usbctrl(&uc_b)) return -2;

    u64 inst  = *(const volatile u64 *)(uc_b + LIBUSBCTRL_INST_PTR);
    u64 usbif = *(const volatile u64 *)(uc_b + LIBUSBCTRL_USBIF_PTR);
    if (inst < 0x10000ULL || usbif < 0x10000ULL) return -2;

    u64 svc = *(const volatile u64 *)(usbif + LIBUSBIF_SVC_OFF);
    if (svc < 0x10000ULL) return -2;

    u32 state    = *(const volatile u32 *)(svc + LIBUSBSVC_STATE_OFF);
    u32 host_did = *(const volatile u32 *)(svc + LIBUSBSVC_HOST_DID_OFF);
    u64 hlist    = *(const volatile u64 *)(svc + LIBUSBSVC_HOST_LIST_OFF);

    if (state == 3u && host_did == 0x64u) return 2;  /* Already in Host mode */
    if (state != 5u) return -1;                      /* OTG busy (active PC Gadget or transitioning) */
    if (hlist < 0x10000ULL) return -2;               /* Empty host_list -> skip StartHost to guarantee 0 StopHost hang */

    usbctrl_starthost_t fn_start = (usbctrl_starthost_t)(uc_b + LIBUSBCTRL_STARTHOST);
    int rc = fn_start((void *)inst, 0);
    return (rc == 0) ? 1 : -3;
}

__attribute__((noinline))
static void ussd_usbctrl_stop_host(void) {
    u64 uc_b = 0ULL;
    if (!ussd_resolve_usbctrl(&uc_b)) return;

    u64 inst  = *(const volatile u64 *)(uc_b + LIBUSBCTRL_INST_PTR);
    u64 usbif = *(const volatile u64 *)(uc_b + LIBUSBCTRL_USBIF_PTR);
    if (inst < 0x10000ULL || usbif < 0x10000ULL) return;

    u64 svc = *(const volatile u64 *)(usbif + LIBUSBIF_SVC_OFF);
    if (svc < 0x10000ULL) return;

    u32 state    = *(const volatile u32 *)(svc + LIBUSBSVC_STATE_OFF);
    u32 host_did = *(const volatile u32 *)(svc + LIBUSBSVC_HOST_DID_OFF);
    u64 hlist    = *(const volatile u64 *)(svc + LIBUSBSVC_HOST_LIST_OFF);
    if (state == 3u && host_did == 0x64u && hlist >= 0x10000ULL) {
        usbctrl_stophost_t fn_stop = (usbctrl_stophost_t)(uc_b + LIBUSBCTRL_STOPHOST);
        (void)fn_stop((void *)inst);
    }
}

/* Quick non-intrusive /sys/block/sd[a-d]/size check used inside bounded enumeration poll loop */
static int ussd_quick_blk_present(void) {
    for (u32 bi = 0u; bi < 4u; bi++) {
        char sp[40], vbuf[32];
        u32 vlen = 0u, p = 0u;
        p = ussd_append_str(sp, (u32)sizeof(sp), p, "/sys/block/sd");
        p = ussd_append_char(sp, (u32)sizeof(sp), p, (char)('a' + bi));
        (void)ussd_append_str(sp, (u32)sizeof(sp), p, "/size");
        if (ussd_read_file_small(sp, vbuf, (u32)sizeof(vbuf), &vlen) &&
            usb_ssd_parse_u64_dec(vbuf, vlen) > 0ULL) {
            return 1;
        }
    }
    return 0;
}

/*
 * Safe live Beets USB-PD telemetry probe:
 *   1) ioctl("/dev/usb/buspwr", 0xf20e, &cur) — __arch_copy_to_user verified safe!
 *   2) Trigger cmd '3' (GetPortStatus) & '4' (GetReceivingPower) via /proc/udm/usb_beets
 *      (pure RAM struct copies under g_beets+0x90 mutex -> printk) and read the newest 4 KB tail
 *      via Linux syslog(SYSLOG_ACTION_READ_ALL=3) into an ephemeral anon mmap (freed immediately!).
 */
__attribute__((noinline))
static void ussd_probe_beets_live(struct usb_ssd_probe_info *out) {
    static const char s_beets[] = "/proc/udm/usb_beets";
    static const char s_c3[]    = "3";
    static const char s_c4[]    = "4";
    volatile struct ussd_data *d = DATA();

    u32 cur = 0u;
    if (ussd_buspwr_get_typec_cur(&cur)) {
        out->beets_typec_cur = cur;
        if (cur != USB_SSD_TYPEC_CUR_NONE) out->beets_connected = 1u;
    }

    if (out->kmod_mask & USB_SSD_KMOD_USB_BEETS) {
        (void)ussd_write_file_small(s_beets, s_c3, 1u);
        (void)ussd_write_file_small(s_beets, s_c4, 1u);

        i64 p = ussd_sc6(USSD_NR_MMAP, 0L, (i64)USSD_DMESG_BUF_BYTES, 3L, 0x22L, -1L, 0L);
        if ((p & 0xfffL) == 0L && (u64)p >= 0x10000ULL && (u64)p < 0xfffffffffffff000ULL) {
            __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
            char *kbuf = (char *)(u64)p;
            i64 n = ussd_sc6(USSD_NR_SYSLOG, USSD_SYSLOG_READ_ALL,
                             (i64)(u64)kbuf, (i64)(USSD_DMESG_BUF_BYTES - 1u), 0L, 0L, 0L);
            if (n > 0L) {
                if ((u64)n >= (u64)USSD_DMESG_BUF_BYTES) n = (i64)(USSD_DMESG_BUF_BYTES - 1u);
                kbuf[n] = '\0';
                usb_ssd_parse_beets_text(kbuf, (u32)n, out);
            }
            (void)ussd_sc6(USSD_NR_MUNMAP, (i64)(u64)kbuf, (i64)USSD_DMESG_BUF_BYTES, 0L, 0L, 0L, 0L);
            __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
        }
    }

    out->vbus_source_on = d->vbus_role_changed;
    out->host_act_state = d->host_last_rc;
}

/* Linux sysfs/proc hardware + live Beets telemetry probe (0 NAND, 0 NVRAM, 0 /tmp/) */
__attribute__((noinline))
static void ussd_probe_hardware(struct usb_ssd_probe_info *out) {
    static const char s_pmod[]   = "/proc/modules";
    static const char s_beets[]  = "/proc/udm/usb_beets";
    static const char s_usbdir[] = "/sys/bus/usb/devices";

    ussd_zero_mem(out, (u32)sizeof(*out));

    /* 1. /proc/modules — streamed line-by-line so arbitrarily long module lists never truncate */
    {
        i64 mfd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)s_pmod,
                           USSD_O_RDONLY | USSD_O_CLOEXEC, 0L, 0L, 0L);
        if (mfd >= 0L) {
            u8   rbuf[512];
            char line[128];
            u32  ln = 0u;
            int  over = 0;
            for (;;) {
                i64 r = ussd_sc6(USSD_NR_READ, mfd, (i64)(u64)rbuf, (i64)sizeof(rbuf), 0L, 0L, 0L);
                if (r <= 0L) break;
                for (i64 i = 0L; i < r; i++) {
                    char c = (char)rbuf[i];
                    if (c != '\n') {
                        if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                        else over = 1;
                        continue;
                    }
                    if (!over && ln > 0u) {
                        line[ln] = '\0';
                        out->kmod_mask |= usb_ssd_parse_proc_modules(line, ln);
                    }
                    ln = 0u;
                    over = 0;
                }
            }
            if (!over && ln > 0u) {
                line[ln] = '\0';
                out->kmod_mask |= usb_ssd_parse_proc_modules(line, ln);
            }
            (void)ussd_sc6(USSD_NR_CLOSE, mfd, 0L, 0L, 0L, 0L, 0L);
        }
    }

    /* 2. /proc/udm/usb_beets presence + safe live Beets USB-PD telemetry */
    if (ussd_file_exists_ro(s_beets)) {
        out->kmod_mask |= USB_SSD_KMOD_USB_BEETS;
    }
    ussd_probe_beets_live(out);

    /* 3. /sys/block/sda..sdd scan */
    for (u32 bi = 0u; bi < 4u; bi++) {
        char sp[64];
        char vbuf[64];
        u32  vlen = 0u;
        char letter = (char)('a' + bi);
        u32 p = 0u;
        p = ussd_append_str(sp, (u32)sizeof(sp), p, "/sys/block/sd");
        p = ussd_append_char(sp, (u32)sizeof(sp), p, letter);
        (void)ussd_append_str(sp, (u32)sizeof(sp), p, "/size");

        if (!ussd_read_file_small(sp, vbuf, (u32)sizeof(vbuf), &vlen)) continue;
        u64 secs = usb_ssd_parse_u64_dec(vbuf, vlen);
        if (secs == 0ULL) continue;

        out->blk_found   = 1u;
        out->blk_idx     = bi;
        out->blk_sectors = secs;
        out->blk_cap_gb  = usb_ssd_sectors_to_gb(secs);
        out->blk_sec_sz  = 512u;

        u32 dp = 0u;
        dp = ussd_append_str(out->blk_dev, (u32)sizeof(out->blk_dev), dp, "/dev/sd");
        (void)ussd_append_char(out->blk_dev, (u32)sizeof(out->blk_dev), dp, letter);

        p = 0u;
        p = ussd_append_str(sp, (u32)sizeof(sp), p, "/sys/block/sd");
        p = ussd_append_char(sp, (u32)sizeof(sp), p, letter);
        (void)ussd_append_str(sp, (u32)sizeof(sp), p, "/ro");
        if (ussd_read_file_small(sp, vbuf, (u32)sizeof(vbuf), &vlen)) {
            out->blk_ro = usb_ssd_parse_u32_dec(vbuf, vlen) ? 1u : 0u;
        }

        p = 0u;
        p = ussd_append_str(sp, (u32)sizeof(sp), p, "/sys/block/sd");
        p = ussd_append_char(sp, (u32)sizeof(sp), p, letter);
        (void)ussd_append_str(sp, (u32)sizeof(sp), p, "/queue/logical_block_size");
        if (ussd_read_file_small(sp, vbuf, (u32)sizeof(vbuf), &vlen)) {
            u32 ssz = usb_ssd_parse_u32_dec(vbuf, vlen);
            if (ssz >= 512u && ssz <= 4096u) out->blk_sec_sz = ssz;
        }

        p = 0u;
        p = ussd_append_str(sp, (u32)sizeof(sp), p, "/sys/block/sd");
        p = ussd_append_char(sp, (u32)sizeof(sp), p, letter);
        (void)ussd_append_str(sp, (u32)sizeof(sp), p, "/device/model");
        if (ussd_read_file_small(sp, vbuf, (u32)sizeof(vbuf), &vlen)) {
            ussd_sanitize_ascii(out->blk_model, (u32)sizeof(out->blk_model), vbuf, vlen);
        }
        break;
    }

    /* 4. /sys/bus/usb/devices scan for Mass Storage Class (bInterfaceClass == 08) + parent speed/VID/PID */
    i64 dfd = ussd_sc6(USSD_NR_OPENAT, USSD_AT_FDCWD, (i64)(u64)s_usbdir,
                       USSD_O_RDONLY | USSD_O_DIRECTORY | USSD_O_CLOEXEC, 0L, 0L, 0L);
    if (dfd >= 0L) {
        u8 dent_buf[1024];
        for (;;) {
            i64 nr = ussd_sc6(USSD_NR_GETDENTS64, dfd, (i64)(u64)dent_buf, (i64)sizeof(dent_buf), 0L, 0L, 0L);
            if (nr <= 0L) break;
            i64 off = 0L;
            while (off + 19L < nr) {
                u16 reclen = (u16)dent_buf[off + 16L] | ((u16)dent_buf[off + 17L] << 8u);
                if (reclen < 20u || off + (i64)reclen > nr) break;
                const char *nm = (const char *)(dent_buf + off + 19L);
                off += (i64)reclen;
                if (nm[0] == '.' || nm[0] == 'u') continue; /* skip ".", "..", "usb1" root hubs */

                /* Check if interface entry (contains ':') for bInterfaceClass == 08 */
                int colon = -1;
                for (int k = 0; nm[k] != '\0' && k < 32; k++) {
                    if (nm[k] == ':') { colon = k; break; }
                }
                if (colon > 0) {
                    char path[96], vbuf[32];
                    u32  vlen = 0u, p = 0u;
                    p = ussd_append_str(path, (u32)sizeof(path), p, "/sys/bus/usb/devices/");
                    p = ussd_append_str(path, (u32)sizeof(path), p, nm);
                    (void)ussd_append_str(path, (u32)sizeof(path), p, "/bInterfaceClass");
                    if (ussd_read_file_small(path, vbuf, (u32)sizeof(vbuf), &vlen) &&
                        usb_ssd_parse_u32_hex(vbuf, vlen) == 0x08u) {
                        out->usb_msc_found   = 1u;
                        out->beets_role      = USB_SSD_ROLE_DFP_HOST;
                        out->beets_connected = 1u;

                        p = 0u;
                        p = ussd_append_str(path, (u32)sizeof(path), p, "/sys/bus/usb/devices/");
                        p = ussd_append_str(path, (u32)sizeof(path), p, nm);
                        (void)ussd_append_str(path, (u32)sizeof(path), p, "/bInterfaceProtocol");
                        if (ussd_read_file_small(path, vbuf, (u32)sizeof(vbuf), &vlen) &&
                            usb_ssd_parse_u32_hex(vbuf, vlen) == 0x62u) {
                            out->usb_uas_cap = 1u;
                        }

                        /* Read parent device speed / idVendor / idProduct / bMaxPower */
                        char devnm[32];
                        int dl = (colon < 31) ? colon : 31;
                        for (int k = 0; k < dl; k++) devnm[k] = nm[k];
                        devnm[dl] = '\0';

                        p = 0u;
                        p = ussd_append_str(path, (u32)sizeof(path), p, "/sys/bus/usb/devices/");
                        p = ussd_append_str(path, (u32)sizeof(path), p, devnm);
                        (void)ussd_append_str(path, (u32)sizeof(path), p, "/speed");
                        if (ussd_read_file_small(path, vbuf, (u32)sizeof(vbuf), &vlen)) {
                            u32 spd = usb_ssd_parse_u32_dec(vbuf, vlen);
                            if (spd > out->usb_speed_mbps) out->usb_speed_mbps = spd;
                        }

                        p = 0u;
                        p = ussd_append_str(path, (u32)sizeof(path), p, "/sys/bus/usb/devices/");
                        p = ussd_append_str(path, (u32)sizeof(path), p, devnm);
                        (void)ussd_append_str(path, (u32)sizeof(path), p, "/idVendor");
                        if (ussd_read_file_small(path, vbuf, (u32)sizeof(vbuf), &vlen)) {
                            out->usb_vid = usb_ssd_parse_u32_hex(vbuf, vlen);
                        }

                        p = 0u;
                        p = ussd_append_str(path, (u32)sizeof(path), p, "/sys/bus/usb/devices/");
                        p = ussd_append_str(path, (u32)sizeof(path), p, devnm);
                        (void)ussd_append_str(path, (u32)sizeof(path), p, "/idProduct");
                        if (ussd_read_file_small(path, vbuf, (u32)sizeof(vbuf), &vlen)) {
                            out->usb_pid = usb_ssd_parse_u32_hex(vbuf, vlen);
                        }

                        p = 0u;
                        p = ussd_append_str(path, (u32)sizeof(path), p, "/sys/bus/usb/devices/");
                        p = ussd_append_str(path, (u32)sizeof(path), p, devnm);
                        (void)ussd_append_str(path, (u32)sizeof(path), p, "/bMaxPower");
                        if (ussd_read_file_small(path, vbuf, (u32)sizeof(vbuf), &vlen)) {
                            out->usb_max_ma = usb_ssd_parse_u32_dec(vbuf, vlen);
                        }
                    }
                }
            }
        }
        (void)ussd_sc6(USSD_NR_CLOSE, dfd, 0L, 0L, 0L, 0L, 0L);
    }
}

static u8 *ussd_alloc_bench_buf(volatile struct ussd_data *d) {
    i64 p = ussd_sc6(USSD_NR_MMAP, 0L, (i64)USB_SSD_BENCH_CHUNK_BYTES, 3L, 0x22L, -1L, 0L);
    if ((p & 0xfffL) != 0L || (u64)p >= 0xfffffffffffff000ULL || (u64)p < 0x10000ULL) {
        return (u8 *)0;
    }
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (u8 *)(u64)p;
}

static void ussd_free_bench_buf(volatile struct ussd_data *d, u8 *buf) {
    if (!buf) return;
    (void)ussd_sc6(USSD_NR_MUNMAP, (i64)(u64)buf, (i64)USB_SSD_BENCH_CHUNK_BYTES, 0L, 0L, 0L, 0L);
    __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static inline u64 ussd_mpr_got_addr(u64 mpr_base, u32 idx) {
    return mpr_base + (u64)LIBMPR_GOT_OFFS[idx];
}

static inline u64 ussd_app_got_addr(u32 idx) {
    return H.base + (u64)APPFW_GOT_OFFS[idx];
}

#else /* HOST_TEST */

extern struct ussd_data g_ussd_host_data;
#define DATA()       (&g_ussd_host_data)
#define USSD_DSB()   do {} while (0)

extern u32   host_read_sysmode(void);
extern u32   host_read_rec_status(void);
extern void  host_notify_sid(void);
extern void  host_ensure_labels(void);
extern void  host_kick_draw_state_b(void);
extern int   host_resolve_fsys_and_mpr(int need_mpr);
extern char  host_resolve_sd_drive(void);
extern void  host_probe_hardware(struct usb_ssd_probe_info *out);
extern u64   host_mono_ns(void);
extern void  host_sleep_ms(u32 ms);
extern int   host_quick_blk_present(void);
extern int   host_buspwr_set_role(u32 role);
extern int   host_dwc3_pm_write(int force_on);
extern int   host_usbctrl_is_otg_busy(void);
extern int   host_usbctrl_start_host(void);
extern void  host_usbctrl_stop_host(void);
extern void  host_blk_flush_buf(const char *dev_path);
extern int   host_file_exists_ro(const char *path);
extern u8   *host_alloc_bench_buf(volatile struct ussd_data *d);
extern void  host_free_bench_buf(volatile struct ussd_data *d, u8 *buf);
extern u64   host_mpr_got_addr(u32 idx);
extern u64   host_app_got_addr(u32 idx);

#define read_sysmode()              host_read_sysmode()
#define read_rec_status()           host_read_rec_status()
#define notify_leaf_sid()           host_notify_sid()
#define ensure_labels()             host_ensure_labels()
#define ussd_kick_draw_state_b()    host_kick_draw_state_b()
#define ussd_resolve_fsys_and_mpr(n) host_resolve_fsys_and_mpr(n)
#define ussd_resolve_sd_drive()     host_resolve_sd_drive()
#define ussd_probe_hardware(o)      host_probe_hardware(o)
#define ussd_mono_ns()              host_mono_ns()
#define ussd_sleep_ms(m)            host_sleep_ms(m)
#define ussd_quick_blk_present()    host_quick_blk_present()
#define ussd_buspwr_set_role(r)     host_buspwr_set_role(r)
#define ussd_dwc3_pm_write(f)       host_dwc3_pm_write(f)
#define ussd_usbctrl_is_otg_busy()  host_usbctrl_is_otg_busy()
#define ussd_usbctrl_start_host()   host_usbctrl_start_host()
#define ussd_usbctrl_stop_host()    host_usbctrl_stop_host()
#define ussd_blk_flush_buf(p)       host_blk_flush_buf(p)
#define ussd_file_exists_ro(p)      host_file_exists_ro(p)
#define ussd_alloc_bench_buf(d)     host_alloc_bench_buf(d)
#define ussd_free_bench_buf(d, b)   host_free_bench_buf(d, b)
static inline ux_u64 ussd_appfw_base(void) { return 0ULL; }
static inline u64 ussd_mpr_got_addr(u64 mpr_base, u32 idx) { (void)mpr_base; return host_mpr_got_addr(idx); }
static inline u64 ussd_app_got_addr(u32 idx) { return host_app_got_addr(idx); }

#endif /* HOST_TEST */

/* ================================================================== PORTABLE HOST / VBUS ORCHESTRATION */

/*
 * Activate Sony's native USB-C 5V/900mA VBUS Source + DWC3 Host mode in exact Ver. 2.01
 * Hotplug order (libObj.so 0x1cc12c -> 0x1cc174):
 *   1. ioctl("/dev/usb/buspwr", 0xf20d, 2) -> Cypress CCG3 Source (5V/900mA max w/ HW OCP!)
 *   2. UsbIfWrapper::StartHost(0) -> DWC3 xHCI Host mode (only if CUsbSvc IDLE + non-empty host_list)
 *   3. Gracefully rolls back role=2 -> role=1 immediately if OTG is busy with an active PC Gadget!
 * Returns 1 if VBUS Source and/or Host mode is active and ready to poll for /sys/block/sd*, 0 otherwise.
 */
__attribute__((noinline))
static int ussd_activate_host_vbus(void) {
    volatile struct ussd_data *d = DATA();
    if (d->vbus_role_changed || d->host_started_by_us) {
        return 1;
    }

    d->host_act_attempts++;
    /* Read-only OTG pre-check: NEVER bounce an active PC Gadget with a VBUS role flip! */
    if (ussd_usbctrl_is_otg_busy()) {
        d->host_last_rc = USB_SSD_HOST_ACT_BUSY;
        return 0;
    }

    int set_role_here = 0;
    if (ussd_buspwr_set_role(USB_SSD_PORT_ROLE_HOST_SOURCE)) {
        d->vbus_role_changed = 1u;
        set_role_here = 1;
    }

    int hrc = ussd_usbctrl_start_host();
    if (hrc == 1) {
        d->host_started_by_us = 1u;
        d->host_last_rc       = USB_SSD_HOST_ACT_OK;
        d->host_act_ok++;
        return 1;
    }
    if (hrc == 2) {
        /* Host already active; VBUS Source (if set) is now supplying 5V/900mA */
        d->host_last_rc = USB_SSD_HOST_ACT_VBUS_ONLY;
        d->host_act_ok++;
        return 1;
    }
    if (hrc == -1) {
        /* OTG busy with active PC Gadget — immediately undo our role change and never disrupt! */
        if (set_role_here) {
            (void)ussd_buspwr_set_role(USB_SSD_PORT_ROLE_RESTORE_DRP);
            d->vbus_role_changed = 0u;
        }
        d->host_last_rc = USB_SSD_HOST_ACT_BUSY;
        return 0;
    }
    if (hrc == -2) {
        /* Fallback when libUsbControl unavailable or host_list empty: wake DWC3 runtime PM */
        if (ussd_dwc3_pm_write(1)) {
            d->dwc3_pm_forced_on = 1u;
        }
        if (d->vbus_role_changed || d->dwc3_pm_forced_on) {
            d->host_last_rc = USB_SSD_HOST_ACT_VBUS_ONLY;
            d->host_act_ok++;
            return 1;
        }
        d->host_last_rc = USB_SSD_HOST_ACT_FAIL;
        return 0;
    }

    /* hrc == -3 (StartHost returned error): keep VBUS Source if it succeeded, else FAIL */
    if (d->vbus_role_changed) {
        d->host_last_rc = USB_SSD_HOST_ACT_VBUS_ONLY;
        return 1;
    }
    d->host_last_rc = USB_SSD_HOST_ACT_FAIL;
    return 0;
}

/*
 * Strictly reversible teardown in exact Sony Ver. 2.01 Hotplug stop order (libObj.so 0x1cd230 -> 0x1cd3e4):
 *   1. UsbIfWrapper::StopHost() (ONLY if host_started_by_us == 1)
 *   2. DWC3 runtime PM -> "auto" (ONLY if dwc3_pm_forced_on == 1)
 *   3. ioctl("/dev/usb/buspwr", 0xf20d, 1) -> stock DRP/Sink-default (ONLY if vbus_role_changed == 1)
 */
__attribute__((noinline))
static void ussd_deactivate_host_vbus(void) {
    volatile struct ussd_data *d = DATA();
    if (d->host_started_by_us) {
        ussd_usbctrl_stop_host();
        d->host_started_by_us = 0u;
    }
    if (d->dwc3_pm_forced_on) {
        (void)ussd_dwc3_pm_write(0);
        d->dwc3_pm_forced_on = 0u;
    }
    if (d->vbus_role_changed) {
        (void)ussd_buspwr_set_role(USB_SSD_PORT_ROLE_RESTORE_DRP);
        d->vbus_role_changed = 0u;
    }
    d->host_last_rc = USB_SSD_HOST_ACT_IDLE;
}

/*
 * Probe hardware; if no /dev/sd* is present yet, activate native USB-C Host + 5V/900mA VBUS Source
 * and poll cleanly for up to 2.5 s (25 x 100 ms ticks, exiting immediately when /sys/block/sd* appears).
 * If still no SSD/MSC enumerates, cleanly restores stock USB-C DRP & OTG IDLE (zero stranded VBUS!).
 */
__attribute__((noinline))
static void ussd_probe_with_host_activation(struct usb_ssd_probe_info *pr) {
    volatile struct ussd_data *d = DATA();
    ussd_probe_hardware(pr);
    if (pr->blk_found) {
        return;
    }

    int activated = ussd_activate_host_vbus();
    if (activated) {
        u64 t0 = ussd_mono_ns();
        for (u32 tick = 0u; tick < USB_SSD_ENUM_MAX_TICKS; tick++) {
            if (ussd_quick_blk_present()) {
                break;
            }
            ussd_sleep_ms(USB_SSD_ENUM_POLL_MS);
            u64 now = ussd_mono_ns();
            if (t0 > 0ULL && now > t0 && (now - t0) >= USB_SSD_ENUM_MAX_NS) {
                break;
            }
        }
        ussd_probe_hardware(pr);
    }

    u32 saved_act = d->host_last_rc;
    if (!pr->blk_found && !pr->usb_msc_found) {
        ussd_deactivate_host_vbus();
        pr->vbus_source_on = 0u;
    } else {
        pr->vbus_source_on = d->vbus_role_changed;
    }
    pr->host_act_state = saved_act;
}

/* ================================================================== SHIM DISPATCHER (0 ABS64!) */

static u64 ussd_get_mpr_shim_va(u32 idx) {
    switch (idx) {
        case FS_OPEN:        return (u64)(uintptr_t)&shim_fsys_open;
        case FS_MKDIR:       return (u64)(uintptr_t)&shim_fsys_mkdir;
        case FS_STAT:        return (u64)(uintptr_t)&shim_fsys_stat;
        case FS_REMOVE:      return (u64)(uintptr_t)&shim_fsys_remove;
        case FS_RENAME:      return (u64)(uintptr_t)&shim_fsys_rename;
        case FS_CHMOD:       return (u64)(uintptr_t)&shim_fsys_chmod;
        case FS_FINDFIRST:   return (u64)(uintptr_t)&shim_fsys_findfirst;
        case FS_RMDIRREC:    return (u64)(uintptr_t)&shim_fsys_rmdirrec;
        case FS_COMBINE:     return (u64)(uintptr_t)&shim_fsys_combine;
        case FS_GETDRVINFO:  return (u64)(uintptr_t)&shim_fsys_getdrvinfo;
        case FS_GETFREE:     return (u64)(uintptr_t)&shim_fsys_getfree;
        case FS_ENTERMOV:    return (u64)(uintptr_t)&shim_fsys_entermov;
        case FS_EXITMOV:     return (u64)(uintptr_t)&shim_fsys_exitmov;
        case FS_PGENTER:     return (u64)(uintptr_t)&shim_fsys_pgenter;
        case FS_PGEXIT:      return (u64)(uintptr_t)&shim_fsys_pgexit;
        case FS_PGSTARTWT:   return (u64)(uintptr_t)&shim_fsys_pgstartwt;
        case FS_PGSTOPWT:    return (u64)(uintptr_t)&shim_fsys_pgstopwt;
        default:             return 0ULL;
    }
}

static u64 ussd_get_app_shim_va(u32 idx) {
    if (idx == 0u) return (u64)(uintptr_t)&shim_app_getdrvinfo;
    if (idx == 1u) return (u64)(uintptr_t)&shim_app_getfree;
    return 0ULL;
}

/* ================================================================== UXMB & NATV HUD HELPERS */

static void ussd_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (ux_post_toast(ussd_appfw_base(), USB_SSD_UX_SRC, prio, accent, dur_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
        ussd_kick_draw_state_b();
        DATA()->toast_sent++;
    }
}

static void ussd_publish_card(const char *title, const char *l1, const char *l2, const char *l3,
                              const char *hints, u32 accent, u32 ttl_ms) {
    volatile struct natv_bus *nbus = natv_discover_bus((natv_u64)ussd_appfw_base());
    if (!nbus) return;
    struct natv_card c;
    ussd_zero_mem(&c, (u32)sizeof(c));
    c.src_id = USB_SSD_UX_SRC;
    c.kind   = NATV_KIND_CARD_CENTER;
    c.accent = accent;
    c.flags  = NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC;
    c.ttl_ms = ttl_ms;
    (void)ussd_append_str(c.title, NATV_TITLE_CAP, 0u, title);
    (void)ussd_append_str(c.line1, NATV_LINE_CAP,  0u, l1);
    (void)ussd_append_str(c.line2, NATV_LINE_CAP,  0u, l2);
    (void)ussd_append_str(c.line3, NATV_LINE_CAP,  0u, l3);
    (void)ussd_append_str(c.hints, NATV_HINTS_CAP, 0u, hints);
    if (natv_publish_card(nbus, &c) != 0u) {
        ussd_kick_draw_state_b();
    }
}

static void ussd_update_pill(u32 active, u32 speed_mbps, u32 free_gb) {
    volatile struct natv_bus *nbus = natv_discover_bus((natv_u64)ussd_appfw_base());
    if (!nbus) return;
    if (!active) {
        (void)natv_clear_pill(nbus, USB_SSD_UX_SRC);
    } else {
        char ptxt[NATV_PILL_TEXT_CAP];
        usb_ssd_format_pill(ptxt, (u32)sizeof(ptxt), speed_mbps, free_gb);
        (void)natv_publish_pill(nbus, USB_SSD_UX_SRC, NATV_ACCENT_TEAL, NATV_PF_SHOW_REC, 0u, 0u, ptxt);
    }
    ussd_kick_draw_state_b();
}

static void ussd_clear_all_hud(void) {
    volatile struct natv_bus *nbus = natv_discover_bus((natv_u64)ussd_appfw_base());
    if (!nbus) return;
    (void)natv_clear_pill(nbus, USB_SSD_UX_SRC);
    (void)natv_clear_card(nbus, USB_SSD_UX_SRC);
    ussd_kick_draw_state_b();
}

/* ================================================================== RUNTIME FSYS GOT SHIMS */

static inline int ussd_shim_active(volatile struct ussd_data *d, char *out_sd, char *out_ssd) {
    if (!d) return 0;
    if (__atomic_load_n(&d->ssd_rec_active, __ATOMIC_ACQUIRE) == 0u) return 0;
    if (__atomic_load_n(&d->ssd_mounted, __ATOMIC_ACQUIRE) == 0u) return 0;
    char sd  = (char)(d->sd_drv & 0xFFu);
    char ssd = (char)(d->ssd_drv & 0xFFu);
    if (sd == '\0' || ssd == '\0' || sd == ssd) return 0;
    *out_sd  = sd;
    *out_ssd = ssd;
    return 1;
}

static int shim_fsys_open(const char *path, void **out_hdl, u32 mode) {
    volatile struct ussd_data *d = DATA();
    fs_open_t real_fn = (fs_open_t)(u64)d->real_fsys[FS_OPEN];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char rbuf[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd) &&
        usb_ssd_route_movie_path(path, sd, ssd, 1, rbuf, (u32)sizeof(rbuf))) {
        __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
        return real_fn(rbuf, out_hdl, mode);
    }
    return real_fn(path, out_hdl, mode);
}

static int shim_fsys_mkdir(const char *path) {
    volatile struct ussd_data *d = DATA();
    fs_mkdir_t real_fn = (fs_mkdir_t)(u64)d->real_fsys[FS_MKDIR];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char rbuf[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd) &&
        usb_ssd_route_movie_path(path, sd, ssd, 1, rbuf, (u32)sizeof(rbuf))) {
        __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
        return real_fn(rbuf);
    }
    return real_fn(path);
}

static int shim_fsys_stat(const char *path, void *stat_buf) {
    volatile struct ussd_data *d = DATA();
    fs_stat_t real_fn = (fs_stat_t)(u64)d->real_fsys[FS_STAT];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char rbuf[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd) &&
        usb_ssd_route_movie_path(path, sd, ssd, 1, rbuf, (u32)sizeof(rbuf))) {
        __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
        return real_fn(rbuf, stat_buf);
    }
    return real_fn(path, stat_buf);
}

static int shim_fsys_remove(const char *path) {
    volatile struct ussd_data *d = DATA();
    fs_remove_t real_fn = (fs_remove_t)(u64)d->real_fsys[FS_REMOVE];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char rbuf[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd) &&
        usb_ssd_route_movie_path(path, sd, ssd, 1, rbuf, (u32)sizeof(rbuf))) {
        __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
        return real_fn(rbuf);
    }
    return real_fn(path);
}

static int shim_fsys_rename(const char *old_p, const char *new_p) {
    volatile struct ussd_data *d = DATA();
    fs_rename_t real_fn = (fs_rename_t)(u64)d->real_fsys[FS_RENAME];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char b1[USB_SSD_PATH_CAP], b2[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd)) {
        int m1 = usb_ssd_route_movie_path(old_p, sd, ssd, 1, b1, (u32)sizeof(b1));
        int m2 = usb_ssd_route_movie_path(new_p, sd, ssd, 1, b2, (u32)sizeof(b2));
        if (m1 && m2) {
            __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
            return real_fn(b1, b2);
        }
    }
    return real_fn(old_p, new_p);
}

static int shim_fsys_chmod(const char *path, u8 attr) {
    volatile struct ussd_data *d = DATA();
    fs_chmod_t real_fn = (fs_chmod_t)(u64)d->real_fsys[FS_CHMOD];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char rbuf[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd) &&
        usb_ssd_route_movie_path(path, sd, ssd, 1, rbuf, (u32)sizeof(rbuf))) {
        __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
        return real_fn(rbuf, attr);
    }
    return real_fn(path, attr);
}

static int shim_fsys_findfirst(const char *pat, u8 attr, void *find_ctx) {
    volatile struct ussd_data *d = DATA();
    fs_findfirst_t real_fn = (fs_findfirst_t)(u64)d->real_fsys[FS_FINDFIRST];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char rbuf[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd) &&
        usb_ssd_route_movie_path(pat, sd, ssd, 1, rbuf, (u32)sizeof(rbuf))) {
        __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
        return real_fn(rbuf, attr, find_ctx);
    }
    return real_fn(pat, attr, find_ctx);
}

static int shim_fsys_rmdirrec(const char *path) {
    volatile struct ussd_data *d = DATA();
    fs_rmdirrec_t real_fn = (fs_rmdirrec_t)(u64)d->real_fsys[FS_RMDIRREC];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char rbuf[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd) &&
        usb_ssd_route_movie_path(path, sd, ssd, 1, rbuf, (u32)sizeof(rbuf))) {
        __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
        return real_fn(rbuf);
    }
    return real_fn(path);
}

static int shim_fsys_combine(const char *dst_p, const char *src_p) {
    volatile struct ussd_data *d = DATA();
    fs_combine_t real_fn = (fs_combine_t)(u64)d->real_fsys[FS_COMBINE];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    char b1[USB_SSD_PATH_CAP], b2[USB_SSD_PATH_CAP];
    if (ussd_shim_active(d, &sd, &ssd)) {
        int m1 = usb_ssd_route_movie_path(dst_p, sd, ssd, 1, b1, (u32)sizeof(b1));
        int m2 = usb_ssd_route_movie_path(src_p, sd, ssd, 1, b2, (u32)sizeof(b2));
        if (m1 && m2) {
            __atomic_add_fetch(&d->routed_ops, 1u, __ATOMIC_RELAXED);
            return real_fn(b1, b2);
        }
    }
    return real_fn(dst_p, src_p);
}

/* Gate drive-level queries on Movie mode (sysmode == 3) OR active in-flight movie REC so Stills keeps SD metrics! */
static inline int ussd_movie_drive_query_active(volatile struct ussd_data *d) {
    return (read_sysmode() == 3u || __atomic_load_n(&d->rec_in_flight, __ATOMIC_ACQUIRE) != 0u) ? 1 : 0;
}

static int shim_fsys_getdrvinfo(u8 drv, void *info_7c) {
    volatile struct ussd_data *d = DATA();
    fs_getdrvinfo_t real_fn = (fs_getdrvinfo_t)(u64)d->real_fsys[FS_GETDRVINFO];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    if (ussd_shim_active(d, &sd, &ssd) && ussd_movie_drive_query_active(d)) {
        u8 mapped = usb_ssd_route_drive_letter(drv, sd, ssd, 1);
        if (mapped != drv) {
            int r = real_fn(mapped, info_7c);
            if (r == 0 && info_7c) {
                (void)usb_ssd_patch_drive_info((u8 *)info_7c, USB_SSD_RATE_FLOOR_MBPS, (int)d->ssd_is_ro);
            }
            return r;
        }
    }
    return real_fn(drv, info_7c);
}

static int shim_fsys_getfree(u8 drv, void *info_34) {
    volatile struct ussd_data *d = DATA();
    fs_getfree_t real_fn = (fs_getfree_t)(u64)d->real_fsys[FS_GETFREE];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    if (ussd_shim_active(d, &sd, &ssd) && ussd_movie_drive_query_active(d)) {
        u8 mapped = usb_ssd_route_drive_letter(drv, sd, ssd, 1);
        if (mapped != drv) {
            return real_fn(mapped, info_34);
        }
    }
    return real_fn(drv, info_34);
}

static int shim_fsys_entermov(u8 drv) {
    volatile struct ussd_data *d = DATA();
    fs_drv_op_t real_fn = (fs_drv_op_t)(u64)d->real_fsys[FS_ENTERMOV];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    if (ussd_shim_active(d, &sd, &ssd)) {
        u8 mapped = usb_ssd_route_drive_letter(drv, sd, ssd, 1);
        if (mapped != drv) {
            __atomic_store_n(&d->rec_in_flight, 1u, __ATOMIC_RELEASE);
            (void)real_fn(mapped); /* SCSI devctrl+0x65f8 may return 0x80000011; tolerate cleanly */
            return 0;
        }
    }
    return real_fn(drv);
}

static int shim_fsys_exitmov(u8 drv) {
    volatile struct ussd_data *d = DATA();
    fs_drv_op_t real_fn = (fs_drv_op_t)(u64)d->real_fsys[FS_EXITMOV];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    if (ussd_shim_active(d, &sd, &ssd)) {
        u8 mapped = usb_ssd_route_drive_letter(drv, sd, ssd, 1);
        if (mapped != drv) {
            (void)real_fn(mapped);
            fs_drv_op_t flush_fn = (fs_drv_op_t)(u64)d->real_fsys[FS_FLUSHVOL];
            if (flush_fn) {
                (void)flush_fn(mapped); /* fsync() via mcmn_drv_scsi_sync -> commits MP4 + exFAT FAT! */
                __atomic_add_fetch(&d->clips_flushed, 1u, __ATOMIC_RELAXED);
            }
            __atomic_store_n(&d->rec_in_flight, 0u, __ATOMIC_RELEASE);
            if (__atomic_exchange_n(&d->disarm_pending, 0u, __ATOMIC_ACQ_REL) != 0u) {
                /* Complete deferred L38 Put-Back cleanly now that recording & flush finished! */
                ussd_restore_hooks();
                if (ussd_flush_and_unmount() == USB_SSD_ERR_OK) {
                    ussd_deactivate_host_vbus();
                }
                d->cur_mode = USB_SSD_MODE_OFF;
                ussd_clear_all_hud();
                return 0;
            }
            /* Refresh remaining free space on corner pill */
            fs_getfree_t gf = (fs_getfree_t)(u64)d->real_fsys[FS_GETFREE];
            if (gf) {
                u32 finfo[USB_SSD_FSYS_FREE_WORDS];
                ussd_zero_mem(finfo, (u32)sizeof(finfo));
                if (gf(mapped, finfo) == 0) {
                    u64 fb = usb_ssd_calc_free_bytes(finfo);
                    d->free_mb = usb_ssd_bytes_to_mb(fb);
                    ussd_update_pill(1u, d->usb_speed_mbps, usb_ssd_bytes_to_gb(fb));
                }
            }
            return 0;
        }
    }
    return real_fn(drv);
}

static int shim_fsys_pg_common(u32 fn_idx, u8 drv) {
    volatile struct ussd_data *d = DATA();
    fs_drv_op_t real_fn = (fs_drv_op_t)(u64)d->real_fsys[fn_idx];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    if (ussd_shim_active(d, &sd, &ssd)) {
        u8 mapped = usb_ssd_route_drive_letter(drv, sd, ssd, 1);
        if (mapped != drv) {
            (void)real_fn(mapped); /* PrFILE2 PG mode is SD-specific; return 0 cleanly on SCSI */
            return 0;
        }
    }
    return real_fn(drv);
}

static int shim_fsys_pgenter(u8 drv)   { return shim_fsys_pg_common(FS_PGENTER,   drv); }
static int shim_fsys_pgexit(u8 drv)    { return shim_fsys_pg_common(FS_PGEXIT,    drv); }
static int shim_fsys_pgstartwt(u8 drv) { return shim_fsys_pg_common(FS_PGSTARTWT, drv); }
static int shim_fsys_pgstopwt(u8 drv)  { return shim_fsys_pg_common(FS_PGSTOPWT,  drv); }

/* appFw.so shims: route ONLY in Movie mode (sysmode == 3) or active movie REC so Stills HUD keeps SD count! */
static int shim_app_getdrvinfo(u8 drv, void *info_7c) {
    volatile struct ussd_data *d = DATA();
    fs_getdrvinfo_t real_fn = (fs_getdrvinfo_t)(u64)d->real_fsys[FS_GETDRVINFO];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    if (ussd_shim_active(d, &sd, &ssd) && ussd_movie_drive_query_active(d)) {
        u8 mapped = usb_ssd_route_drive_letter(drv, sd, ssd, 1);
        if (mapped != drv) {
            int r = real_fn(mapped, info_7c);
            if (r == 0 && info_7c) {
                (void)usb_ssd_patch_drive_info((u8 *)info_7c, USB_SSD_RATE_FLOOR_MBPS, (int)d->ssd_is_ro);
            }
            return r;
        }
    }
    return real_fn(drv, info_7c);
}

static int shim_app_getfree(u8 drv, void *info_34) {
    volatile struct ussd_data *d = DATA();
    fs_getfree_t real_fn = (fs_getfree_t)(u64)d->real_fsys[FS_GETFREE];
    if (!real_fn) return -1;
    char sd = '\0', ssd = '\0';
    if (ussd_shim_active(d, &sd, &ssd) && ussd_movie_drive_query_active(d)) {
        u8 mapped = usb_ssd_route_drive_letter(drv, sd, ssd, 1);
        if (mapped != drv) {
            return real_fn(mapped, info_34);
        }
    }
    return real_fn(drv, info_34);
}

/* ================================================================== GOT HOOK INSTALL / RESTORE */

static int ussd_install_hooks(void) {
    volatile struct ussd_data *d = DATA();
    if (__atomic_load_n(&d->hooks_installed, __ATOMIC_ACQUIRE) != 0u) return 1;
    if (!d->fsys_ready || !d->mpr_ready) return 0;

    u64 mb = d->libmpr_base;
    /* Validate all 17 libmpr.so + 2 appFw.so RW .got.plt slots before mutating any */
    for (u32 i = 0u; i < USSD_N_MPR_HOOKS; i++) {
        u64 ga = ussd_mpr_got_addr(mb, i);
        if (ga < 0x10000ULL) return 0;
        u64 cur = *(const volatile u64 *)(uintptr_t)ga;
        if (cur < 0x10000ULL) return 0;
        d->saved_mpr_got[i] = cur;
    }
    for (u32 i = 0u; i < USSD_N_APP_HOOKS; i++) {
        u64 ga = ussd_app_got_addr(i);
        if (ga < 0x10000ULL) return 0;
        u64 cur = *(const volatile u64 *)(uintptr_t)ga;
        if (cur < 0x10000ULL) return 0;
        d->saved_app_got[i] = cur;
    }

    for (u32 i = 0u; i < USSD_N_MPR_HOOKS; i++) {
        u64 ga = ussd_mpr_got_addr(mb, i);
        u64 sv = ussd_get_mpr_shim_va(i);
        __atomic_store_n((volatile u64 *)(uintptr_t)ga, sv, __ATOMIC_RELEASE);
    }
    for (u32 i = 0u; i < USSD_N_APP_HOOKS; i++) {
        u64 ga = ussd_app_got_addr(i);
        u64 sv = ussd_get_app_shim_va(i);
        __atomic_store_n((volatile u64 *)(uintptr_t)ga, sv, __ATOMIC_RELEASE);
    }
    USSD_DSB();
    __atomic_store_n(&d->hooks_installed, 1u, __ATOMIC_RELEASE);
    return 1;
}

static void ussd_restore_hooks(void) {
    volatile struct ussd_data *d = DATA();
    __atomic_store_n(&d->ssd_rec_active, 0u, __ATOMIC_RELEASE);
    USSD_DSB();
    if (__atomic_load_n(&d->hooks_installed, __ATOMIC_ACQUIRE) == 0u) return;

    u64 mb = d->libmpr_base;
    for (u32 i = 0u; i < USSD_N_APP_HOOKS; i++) {
        u64 ga = ussd_app_got_addr(i);
        u64 orig = d->saved_app_got[i];
        if (ga >= 0x10000ULL && orig >= 0x10000ULL) {
            __atomic_store_n((volatile u64 *)(uintptr_t)ga, orig, __ATOMIC_RELEASE);
        }
    }
    for (u32 i = 0u; i < USSD_N_MPR_HOOKS; i++) {
        u64 ga = ussd_mpr_got_addr(mb, i);
        u64 orig = d->saved_mpr_got[i];
        if (ga >= 0x10000ULL && orig >= 0x10000ULL) {
            __atomic_store_n((volatile u64 *)(uintptr_t)ga, orig, __ATOMIC_RELEASE);
        }
    }
    USSD_DSB();
    __atomic_store_n(&d->hooks_installed, 0u, __ATOMIC_RELEASE);
}

/* ================================================================== MOUNT / UNMOUNT / BENCHMARK */

static u32 ussd_ensure_mounted(struct usb_ssd_probe_info *pr) {
    volatile struct ussd_data *d = DATA();
    if (!ussd_resolve_fsys_and_mpr(0)) return USB_SSD_ERR_NO_FSYS;

    ussd_probe_with_host_activation(pr);
    d->kmod_mask      = pr->kmod_mask;
    d->usb_speed_mbps = pr->usb_speed_mbps;
    d->ssd_is_ro      = pr->blk_ro;

    if (d->ssd_mounted && d->ssd_drv != 0u) {
        if (pr->blk_ro) return USB_SSD_ERR_RO_MEDIA;
        /* Confirm still mounted & inspect free space + fs_type */
        u8 dinfo[USB_SSD_FSYS_DRVINFO_BYTES];
        ussd_zero_mem(dinfo, (u32)sizeof(dinfo));
        fs_getdrvinfo_t gdi = (fs_getdrvinfo_t)(u64)d->real_fsys[FS_GETDRVINFO];
        if (gdi((u8)d->ssd_drv, dinfo) == 0) {
            d->fsys_fs_type = usb_ssd_drvinfo_fstype(dinfo);
            u32 finfo[USB_SSD_FSYS_FREE_WORDS];
            ussd_zero_mem(finfo, (u32)sizeof(finfo));
            fs_getfree_t gf = (fs_getfree_t)(u64)d->real_fsys[FS_GETFREE];
            if (gf((u8)d->ssd_drv, finfo) == 0) {
                d->free_mb = usb_ssd_bytes_to_mb(usb_ssd_calc_free_bytes(finfo));
            }
            return USB_SSD_ERR_OK;
        }
        d->ssd_mounted = 0u;
        d->ssd_drv     = 0u;
    }

    /* Candidate block devices: probed /dev/sdX first, then /dev/sda..sdd fallback */
    char cand[16];
    cand[0] = '\0';
    if (pr->blk_found && pr->blk_dev[0] != '\0') {
        (void)ussd_append_str(cand, (u32)sizeof(cand), 0u, pr->blk_dev);
    } else {
        for (u32 i = 0u; i < 4u; i++) {
            char dp[16];
            u32 p = ussd_append_str(dp, (u32)sizeof(dp), 0u, "/dev/sd");
            (void)ussd_append_char(dp, (u32)sizeof(dp), p, (char)('a' + i));
            if (ussd_file_exists_ro(dp)) {
                (void)ussd_append_str(cand, (u32)sizeof(cand), 0u, dp);
                break;
            }
        }
    }
    if (cand[0] == '\0') return USB_SSD_ERR_NO_SSD;
    if (pr->blk_ro) return USB_SSD_ERR_RO_MEDIA;

    /* Resolve internal SD drive BEFORE mounting /dev/sdX so Tier 2 never sees SSD first! */
    char sd = (d->sd_drv != 0u) ? (char)(d->sd_drv & 0xFFu) : ussd_resolve_sd_drive();

    fs_mount_t     fn_mnt = (fs_mount_t)(u64)d->real_fsys[FS_MOUNT];
    fs_getdrvlet_t fn_gdl = (fs_getdrvlet_t)(u64)d->real_fsys[FS_GETDRVLET];
    u8  out_drv = 0u;
    u32 extra[16];
    ussd_zero_mem(extra, (u32)sizeof(extra));

    int mr = fn_mnt(cand, 0u, &out_drv, extra);
    if (mr != 0 && (u32)mr == USSD_FSYS_ERR_ALREADY_MOUNTED) {
        int existing = fn_gdl(cand);
        out_drv = (u8)ussd_norm_drv(existing);
        if (out_drv != 0u) mr = 0;
    }
    char nd = ussd_norm_drv((int)out_drv);
    if (mr != 0 || nd == '\0') return USB_SSD_ERR_MOUNT_FAIL;

    /* Never allow ssd_drv to alias internal SD card drive! */
    if (sd != '\0' && nd == sd) return USB_SSD_ERR_MOUNT_FAIL;

    d->ssd_drv     = (u32)(u8)nd;
    d->ssd_mounted = 1u;
    ussd_copy_cstr(d->mounted_dev, (u32)sizeof(d->mounted_dev), cand);

    /* Query filesystem type & free space */
    u8 dinfo[USB_SSD_FSYS_DRVINFO_BYTES];
    ussd_zero_mem(dinfo, (u32)sizeof(dinfo));
    fs_getdrvinfo_t gdi = (fs_getdrvinfo_t)(u64)d->real_fsys[FS_GETDRVINFO];
    if (gdi((u8)nd, dinfo) == 0) {
        d->fsys_fs_type = usb_ssd_drvinfo_fstype(dinfo);
    } else {
        d->fsys_fs_type = 0u;
    }

    u32 finfo[USB_SSD_FSYS_FREE_WORDS];
    ussd_zero_mem(finfo, (u32)sizeof(finfo));
    fs_getfree_t gf = (fs_getfree_t)(u64)d->real_fsys[FS_GETFREE];
    if (gf((u8)nd, finfo) == 0) {
        d->free_mb = usb_ssd_bytes_to_mb(usb_ssd_calc_free_bytes(finfo));
    } else {
        d->free_mb = 0u;
    }
    return USB_SSD_ERR_OK;
}

static u32 ussd_flush_and_unmount(void) {
    volatile struct ussd_data *d = DATA();
    if (!d->ssd_mounted || d->ssd_drv == 0u) {
        d->ssd_mounted = 0u;
        d->ssd_drv     = 0u;
        return USB_SSD_ERR_OK;
    }
    u8 drv = (u8)d->ssd_drv;
    int um_rc = -1;
    if (d->fsys_ready) {
        fs_drv_op_t  fn_fl = (fs_drv_op_t)(u64)d->real_fsys[FS_FLUSHVOL];
        fs_unmount_t fn_um = (fs_unmount_t)(u64)d->real_fsys[FS_UNMOUNT];
        if (fn_fl) (void)fn_fl(drv);
        if (fn_um) um_rc = fn_um(drv, 0u);
    }
    if (um_rc != 0) {
        /* Keep ssd_mounted=1 & ssd_drv=drv intact so retry / Off actually retries Fsys_Unmount! */
        return USB_SSD_ERR_UNMOUNT_FAIL;
    }

    char mdev[16];
    for (u32 i = 0u; i < 16u; i++) mdev[i] = d->mounted_dev[i];
    mdev[15] = '\0';
    ussd_blk_flush_buf(mdev);

    d->ssd_mounted    = 0u;
    d->ssd_drv        = 0u;
    d->free_mb        = 0u;
    d->mounted_dev[0] = '\0';
    return USB_SSD_ERR_OK;
}

static void ussd_mkdir_tree(char drv, int for_movie) {
    volatile struct ussd_data *d = DATA();
    if (!d->fsys_ready || drv < 'A' || drv > 'Z') return;
    fs_mkdir_t fn_mk = (fs_mkdir_t)(u64)d->real_fsys[FS_MKDIR];
    if (!fn_mk) return;

    char p[48];
    (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "PRIVATE", (const char *)0);
    (void)fn_mk(p);

    if (for_movie) {
        (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "PRIVATE/M4ROOT", (const char *)0);
        (void)fn_mk(p);
        (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "PRIVATE/M4ROOT", "CLIP");
        (void)fn_mk(p);
        (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "PRIVATE/M4ROOT", "SUB");
        (void)fn_mk(p);
        (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "PRIVATE/M4ROOT", "THMBNL");
        (void)fn_mk(p);
        (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "PRIVATE/M4ROOT", "GENERAL");
        (void)fn_mk(p);
    } else {
        (void)fsys_cmn_build_path(p, (u32)sizeof(p), drv, "PRIVATE/CINEMALAB", (const char *)0);
        (void)fn_mk(p);
    }
}

__attribute__((noinline))
static u32 ussd_run_benchmark(char drv, u32 *out_mbps_x10) {
    volatile struct ussd_data *d = DATA();
    *out_mbps_x10 = 0u;
    if (!d->fsys_ready) return USB_SSD_ERR_NO_FSYS;

    fs_open_t   fn_op = (fs_open_t)(u64)d->real_fsys[FS_OPEN];
    fs_write_t  fn_wr = (fs_write_t)(u64)d->real_fsys[FS_WRITE];
    fs_read_t   fn_rd = (fs_read_t)(u64)d->real_fsys[FS_READ];
    fs_close_t  fn_cl = (fs_close_t)(u64)d->real_fsys[FS_CLOSE];
    fs_remove_t fn_rm = (fs_remove_t)(u64)d->real_fsys[FS_REMOVE];
    fs_drv_op_t fn_fl = (fs_drv_op_t)(u64)d->real_fsys[FS_FLUSHVOL];

    u8 *buf = ussd_alloc_bench_buf(d);
    if (!buf) return USB_SSD_ERR_BENCH_IO;

    ussd_mkdir_tree(drv, 0);
    char bpath[64];
    (void)fsys_cmn_build_path(bpath, (u32)sizeof(bpath), drv, "PRIVATE/CINEMALAB", "SSD_BENCH.TMP");

    void *hdl = (void *)0;
    u32 err = USB_SSD_ERR_OK;

    u64 t0 = ussd_mono_ns();
    if (fn_op(bpath, &hdl, FSYS_CMN_O_WR_NEW) != 0 || !hdl) {
        ussd_free_bench_buf(d, buf);
        return USB_SSD_ERR_BENCH_IO;
    }

    for (u32 c = 0u; c < USB_SSD_BENCH_CHUNKS; c++) {
        usb_ssd_bench_fill_pattern(buf, USB_SSD_BENCH_CHUNK_BYTES, c);
        if (fn_wr(hdl, buf, (int)USB_SSD_BENCH_CHUNK_BYTES) != (int)USB_SSD_BENCH_CHUNK_BYTES) {
            err = USB_SSD_ERR_BENCH_IO;
            break;
        }
    }
    (void)fn_cl(hdl);
    if (fn_fl) (void)fn_fl((u8)drv);
    u64 t1 = ussd_mono_ns();

    if (err == USB_SSD_ERR_OK) {
        u64 dt = (t1 > t0) ? (t1 - t0) : 1ULL;
        *out_mbps_x10 = usb_ssd_bench_mbps_x10(USB_SSD_BENCH_TOTAL_BYTES, dt);

        /* Verify chunk 0 readback integrity */
        hdl = (void *)0;
        ussd_zero_mem(buf, 256u);
        if (fn_op(bpath, &hdl, FSYS_CMN_O_RDONLY) != 0 || !hdl) {
            err = USB_SSD_ERR_BENCH_VERIFY;
        } else {
            int rr = fn_rd(hdl, buf, (int)USB_SSD_BENCH_CHUNK_BYTES);
            (void)fn_cl(hdl);
            if (rr != (int)USB_SSD_BENCH_CHUNK_BYTES ||
                !usb_ssd_bench_verify_pattern(buf, USB_SSD_BENCH_CHUNK_BYTES, 0u)) {
                err = USB_SSD_ERR_BENCH_VERIFY;
            }
        }
    }

    (void)fn_rm(bpath);
    if (fn_fl) (void)fn_fl((u8)drv);
    ussd_free_bench_buf(d, buf);
    return err;
}

/* ================================================================== ROW ACTIONS & COMMIT */

static void ussd_show_probe_card(const struct usb_ssd_probe_info *pr) {
    char l1[NATV_LINE_CAP], l2[NATV_LINE_CAP], l3[NATV_LINE_CAP];
    char tmsg[48];
    u32 p;

    p = 0u; l1[0] = '\0';
    if (pr->usb_msc_found || pr->blk_found) {
        if (pr->usb_speed_mbps >= 5000u)      p = ussd_append_str(l1, NATV_LINE_CAP, p, "USB 3.2 5G ");
        else if (pr->usb_speed_mbps >= 480u)  p = ussd_append_str(l1, NATV_LINE_CAP, p, "USB 2.0 480M ");
        else                                  p = ussd_append_str(l1, NATV_LINE_CAP, p, "USB MSC ");
        if (pr->blk_found) {
            p = ussd_append_str(l1, NATV_LINE_CAP, p, pr->blk_dev);
            p = ussd_append_char(l1, NATV_LINE_CAP, p, ' ');
            p = ussd_append_u32(l1, NATV_LINE_CAP, p, pr->blk_cap_gb);
            (void)ussd_append_str(l1, NATV_LINE_CAP, p, "GB");
        } else {
            (void)ussd_append_str(l1, NATV_LINE_CAP, p, "NO /dev/sdX");
        }
    } else {
        (void)ussd_append_str(l1, NATV_LINE_CAP, 0u, "NO USB-C SSD DETECTED");
    }

    p = 0u; l2[0] = '\0';
    if (pr->blk_found && pr->blk_model[0] != '\0') {
        p = ussd_append_str(l2, NATV_LINE_CAP, p, pr->blk_model);
        if (pr->usb_vid != 0u) {
            p = ussd_append_str(l2, NATV_LINE_CAP, p, " ");
            p = ussd_append_hex4(l2, NATV_LINE_CAP, p, pr->usb_vid);
            p = ussd_append_char(l2, NATV_LINE_CAP, p, ':');
            (void)ussd_append_hex4(l2, NATV_LINE_CAP, p, pr->usb_pid);
        }
    } else {
        p = ussd_append_str(l2, NATV_LINE_CAP, p, "KMOD ");
        p = ussd_append_str(l2, NATV_LINE_CAP, p,
                            ((pr->kmod_mask & USB_SSD_KMOD_ALL_MSC) == USB_SSD_KMOD_ALL_MSC) ? "MSC OK" : "MISSING");
        (void)ussd_append_str(l2, NATV_LINE_CAP, p,
                              (pr->kmod_mask & USB_SSD_KMOD_USB_BEETS) ? " * PD OK" : "");
    }

    l3[0] = '\0';
    if (pr->blk_found && pr->blk_ro) {
        (void)ussd_append_str(l3, NATV_LINE_CAP, 0u, "READ-ONLY! CHECK SWITCH");
    } else {
        usb_ssd_format_beets_line(l3, NATV_LINE_CAP, pr);
    }

    u32 acc = pr->blk_found ? NATV_ACCENT_TEAL : NATV_ACCENT_GOLD;
    ussd_publish_card("USB-C SSD PROBE", l1, l2, l3,
                      pr->blk_found ? "SELECT MOUNT & BENCH OR REC" : "NEED PD HUB FOR >900MA NVME",
                      acc, 6000u);
    if (pr->blk_found) {
        ussd_post_toast(l1, UX_PRIO_ACTION, UX_ACCENT_TEAL, 2500u);
    } else {
        usb_ssd_format_no_ssd_toast(tmsg, (u32)sizeof(tmsg), pr);
        ussd_post_toast(tmsg, UX_PRIO_WARN, UX_ACCENT_GOLD, 3000u);
    }
}

__attribute__((noinline))
static u32 ussd_do_commit_inner(u32 alias) {
    volatile struct ussd_data *d = DATA();
    u32 prev_staged = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;
    d->last_alias = alias;
    u32 sm = read_sysmode();
    d->last_sm = sm;

    u32 target = ussd_mode_from_alias(alias);
    if (target >= USB_SSD_NROWS && prev_staged >= 1u && prev_staged <= USB_SSD_NROWS) {
        target = prev_staged - 1u;
    }

    u32 rec = read_rec_status();
    u32 rif = __atomic_load_n(&d->rec_in_flight, __ATOMIC_ACQUIRE);
    u32 chk = usb_ssd_check_transition_safe(target, rec, rif, sm);
    if (chk != USB_SSD_ERR_OK) {
        d->err = chk;
        d->fail_cnt++;
        if (chk == USB_SSD_ERR_REC_ACTIVE) {
            ussd_post_toast("SSD * STOP REC FIRST!", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else if (chk == USB_SSD_ERR_BAD_SYSMODE) {
            ussd_post_toast("SSD * STILLS OR MOVIE ONLY", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        }
        return 0u;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->err = USB_SSD_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    u32 err = USB_SSD_ERR_OK;

    if (target == USB_SSD_MODE_OFF) {
        __atomic_store_n(&d->disarm_pending, 0u, __ATOMIC_RELEASE);
        ussd_restore_hooks();
        err = ussd_flush_and_unmount();
        if (err == USB_SSD_ERR_OK) {
            ussd_deactivate_host_vbus();
        }
        d->cur_mode = USB_SSD_MODE_OFF;
        ussd_clear_all_hud();
        if (err == USB_SSD_ERR_OK) {
            ussd_post_toast("USB-C SSD * OFF (INTERNAL SD)", UX_PRIO_ACTION, UX_ACCENT_SLATE, 1800u);
        } else {
            ussd_post_toast("SSD * UNMOUNT BUSY (RETRY)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        }
    } else if (target == USB_SSD_MODE_PROBE) {
        struct usb_ssd_probe_info pr;
        ussd_probe_with_host_activation(&pr);
        d->kmod_mask      = pr.kmod_mask;
        d->usb_speed_mbps = pr.usb_speed_mbps;
        d->ssd_is_ro      = pr.blk_ro;
        ussd_store_probe(&d->probe, &pr);
        if (!d->ssd_rec_active) {
            d->cur_mode = USB_SSD_MODE_PROBE;
        }
        ussd_show_probe_card(&pr);
    } else if (target == USB_SSD_MODE_BENCH) {
        struct usb_ssd_probe_info pr;
        err = ussd_ensure_mounted(&pr);
        ussd_store_probe(&d->probe, &pr);
        if (err == USB_SSD_ERR_OK) {
            if (d->fsys_fs_type != USB_SSD_FS_EXFAT) {
                (void)ussd_flush_and_unmount();
                err = USB_SSD_ERR_NOT_EXFAT;
                ussd_post_toast("SSD * FORMAT AS EXFAT!", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
            } else {
                u32 mbps_x10 = 0u;
                err = ussd_run_benchmark((char)d->ssd_drv, &mbps_x10);
                if (err == USB_SSD_ERR_OK) {
                    d->bench_mbps_x10 = mbps_x10;
                    if (!d->ssd_rec_active) d->cur_mode = USB_SSD_MODE_BENCH;
                    char tmsg[48];
                    usb_ssd_format_bench_toast(tmsg, (u32)sizeof(tmsg), mbps_x10, d->free_mb >> 10u);
                    ussd_publish_card("USB-C SSD BENCHMARK", tmsg,
                                      pr.blk_model[0] ? pr.blk_model : pr.blk_dev,
                                      "4MB SEQ WRITE + VERIFY PASS",
                                      "SELECT MOVIE REC -> SSD", NATV_ACCENT_TEAL, 6000u);
                    ussd_post_toast(tmsg, UX_PRIO_ACTION, UX_ACCENT_TEAL, 3000u);
                } else {
                    ussd_post_toast(err == USB_SSD_ERR_BENCH_VERIFY ? "SSD * BENCH VERIFY FAIL!" : "SSD * BENCH I/O FAIL!",
                                    UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
                }
            }
        } else if (err == USB_SSD_ERR_NO_SSD) {
            char tmsg[48];
            usb_ssd_format_no_ssd_toast(tmsg, (u32)sizeof(tmsg), &pr);
            ussd_post_toast(tmsg, UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else {
            ussd_post_toast("SSD * MOUNT FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        }
    } else if (target == USB_SSD_MODE_REC) {
        struct usb_ssd_probe_info pr;
        if (!ussd_resolve_fsys_and_mpr(1)) {
            err = d->fsys_ready ? USB_SSD_ERR_NO_MPR : USB_SSD_ERR_NO_FSYS;
            ussd_post_toast("SSD * FSYS/MPR RESOLVE FAIL", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        } else {
            err = ussd_ensure_mounted(&pr);
            ussd_store_probe(&d->probe, &pr);
            if (err == USB_SSD_ERR_OK) {
                if (d->fsys_fs_type != USB_SSD_FS_EXFAT) {
                    (void)ussd_flush_and_unmount();
                    err = USB_SSD_ERR_NOT_EXFAT;
                    ussd_post_toast("SSD * EXFAT REQUIRED!", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
                } else if (d->free_mb < USB_SSD_MIN_FREE_MB) {
                    err = USB_SSD_ERR_LOW_SPACE;
                    ussd_post_toast("SSD * LOW SPACE (<256MB)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
                } else if (d->sd_drv == 0u && ussd_resolve_sd_drive() == '\0') {
                    err = USB_SSD_ERR_NO_FSYS;
                    ussd_post_toast("SSD * INSERT INTERNAL SD", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
                } else {
                    ussd_mkdir_tree((char)d->ssd_drv, 1);
                    if (!ussd_install_hooks()) {
                        err = USB_SSD_ERR_HOOK_FAIL;
                        ussd_post_toast("SSD * GOT HOOK FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
                    } else {
                        __atomic_store_n(&d->ssd_rec_active, 1u, __ATOMIC_RELEASE);
                        d->cur_mode = USB_SSD_MODE_REC;
                        u32 free_gb = d->free_mb >> 10u;
                        ussd_update_pill(1u, d->usb_speed_mbps, free_gb);
                        char tmsg[48];
                        u32 p = ussd_append_str(tmsg, (u32)sizeof(tmsg), 0u, "SSD REC ARMED ");
                        p = ussd_append_char(tmsg, (u32)sizeof(tmsg), p, (char)d->ssd_drv);
                        p = ussd_append_str(tmsg, (u32)sizeof(tmsg), p, ": ");
                        p = ussd_append_u32(tmsg, (u32)sizeof(tmsg), p, free_gb);
                        (void)ussd_append_str(tmsg, (u32)sizeof(tmsg), p, "GB");
                        ussd_post_toast(tmsg, UX_PRIO_ACTION, UX_ACCENT_TEAL, 2500u);
                    }
                }
            } else if (err == USB_SSD_ERR_NO_SSD) {
                char tmsg[48];
                usb_ssd_format_no_ssd_toast(tmsg, (u32)sizeof(tmsg), &pr);
                ussd_post_toast(tmsg, UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
            } else {
                ussd_post_toast("SSD * MOUNT FAILED", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
            }
        }
    } else if (target == USB_SSD_MODE_EJECT) {
        ussd_restore_hooks();
        err = ussd_flush_and_unmount();
        d->cur_mode = USB_SSD_MODE_EJECT;
        ussd_update_pill(0u, 0u, 0u);
        if (err == USB_SSD_ERR_OK) {
            ussd_deactivate_host_vbus();
            ussd_publish_card("USB-C SSD EJECTED", "SSD SAFE TO UNPLUG",
                              "EXFAT FLUSHED & UNMOUNTED", "VBUS & ROLE RESTORED TO STOCK",
                              "UNPLUG USB-C CABLE NOW", NATV_ACCENT_TEAL, 5000u);
            ussd_post_toast("SSD SAFE TO UNPLUG", UX_PRIO_ACTION, UX_ACCENT_TEAL, 2500u);
        } else {
            ussd_post_toast("SSD * UNMOUNT BUSY (RETRY)", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        }
    }

    d->err = err;
    if (err == USB_SSD_ERR_OK) {
        d->last = target;
        d->ok_cnt++;
        notify_leaf_sid();
    } else {
        d->fail_cnt++;
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return (err == USB_SSD_ERR_OK) ? 1u : 0u;
}

/* ================================================================== FIXED SONY MENU ABI */

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ussd_avail(void) {
    ensure_labels();
    u32 rec = read_rec_status();
    volatile struct ussd_data *d = DATA();
    u32 rif = d ? __atomic_load_n(&d->rec_in_flight, __ATOMIC_ACQUIRE) : 0u;
    if (rec == 0u && rif == 0u) {
        return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED */
    }
    return 1u; /* Greyed out during active REC */
}

/* 100% lock-free, syscall-free getter (0 svc, 0 bl, 0 blr — verified by Capstone!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.2get"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ussd_get(void) {
    volatile struct ussd_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= USB_SSD_NROWS) return st - 1u;
    u32 m = d->cur_mode;
    return (m < USB_SSD_NROWS) ? m : 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.3set"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ussd_set(u32 raw_val) {
    ensure_labels();
    volatile struct ussd_data *d = DATA();
    if (d && raw_val < USB_SSD_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.4commit"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ussd_commit(u32 alias) {
    ensure_labels();
    return ussd_do_commit_inner(alias);
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.5cond"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ussd_cond(void) {
    ensure_labels();
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.6putback"), used, noinline))
#else
__attribute__((used, noinline))
#endif
void ussd_putback(void) {
    volatile struct ussd_data *d = DATA();
    if (!d) return;
    d->putback_calls++;
    ussd_clear_all_hud();

    /* Always disarm routing & restore RW .got.plt slots cleanly if not actively recording */
    u32 rec = read_rec_status();
    u32 rif = __atomic_load_n(&d->rec_in_flight, __ATOMIC_ACQUIRE);
    if (rec != 0u || rif != 0u) {
        /* Never rip out mounted drive or VBUS mid-recording; mark disarm pending for ExitMovieRec! */
        __atomic_store_n(&d->disarm_pending, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
        return;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    __atomic_store_n(&d->disarm_pending, 0u, __ATOMIC_RELEASE);
    ussd_restore_hooks();
    if (ussd_flush_and_unmount() == USB_SSD_ERR_OK) {
        ussd_deactivate_host_vbus();
    }
    d->cur_mode = USB_SSD_MODE_OFF;
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}
