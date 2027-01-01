/*
 * raw_video_block.c — Wave 34 Path A: True Continuous 24p Internal Bayer RAW Video
 *                     Level 37 Freestanding PIC Block (`raw_video_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53 NEON)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x059D9FE8 (didx=0x0221 >= 0x200, grp=536 < 1425, sid=0x06A2 [unique],
 *                  en9=0->1, scr20=0x011F->0x02E1, stmv=(1,1), nrows=6 native!)
 *   - Native Rows: ALL 6 exclusive iconless rows 0x05987398..0x05987730 (aliases 2299..2304):
 *                    Row 0 (2299): "Off"
 *                    Row 1 (2300): "Silicon Probe (1f)"
 *                    Row 2 (2301): "2.3K OG 12b 24p"
 *                    Row 3 (2302): "2.3K 16:9 12b 24p"
 *                    Row 4 (2303): "3.5K LJ92 24p"
 *                    Row 5 (2304): "Probe Report Toast"
 *   - AP RX Cave : 0 B appFw.so RX cave!
 *   - CP Control : 128 B Strongly-Ordered RW mailbox @ 0x00116900 (`magic='RAWV'`).
 *   - Frame Read : Linux /dev/pcidma ioctl 0x40185001 (pcidma_transfer_async, 0% CP CPU load)
 *                  into lazily-mmapped AP bounce buffers (mmap_live == 0 when Off / L38!).
 *   - SD Output  : Strict 0-NAND libInfraFsys.so Fsys_* APIs (Fsys_GetDriveLetter on
 *                  "/dev/mmca" & "/dev/mmcb" ONLY, Fsys_GetMountDrives() cross-check, fail closed
 *                  if drv==0, APPFW_DLSYM_GOT 0x05BC1C10 guard; POSIX fallback ONLY if absent!).
 *                  Writes <drv>:/DCIM/107RAWV/RAWV0001.MLV (.MLV v2.0 + NEON LJ92 lossless).
 *   - Safety     : 100% volatile RAM-only, 0 NAND, 0 NVRAM, 0 paid licenses, 0 ABS64/RELATIVE,
 *                  0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith, lock-free rawv_get(), <= 65,520 B .so!
 */
#include "raw_video_core.h"

typedef rv_u8  u8;
typedef rv_u16 u16;
typedef rv_u32 u32;
typedef rv_u64 u64;
typedef rv_i32 i32;
typedef rv_i64 i64;

#ifndef RAWV_SKIP_NEON_IMPL
#include "raw_video_neon.c"
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 sid);
typedef u64   (*sc_alloc_t)(u32 size, u32 *handle);
typedef void  (*sc_free_t)(u32 handle);
typedef u32   (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 len);
typedef void  (*sc_ccache_t)(int dir, u64 cp_addr, u32 len);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_setsize_t)(void *attr, u64 val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

typedef u32   (*fsys_get_mount_drives_t)(void);
typedef int   (*fsys_get_drive_letter_t)(const char *dev);
typedef int   (*fsys_mkdir_t)(const char *path);
typedef int   (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*fsys_flush_t)(void *hdl);
typedef int   (*fsys_close_t)(void *hdl);

/* Verified Ver. 2.01 eSOL PrFILE2 Fsys_Open flags */
#define RAWV_FSYS_O_RDONLY  0x01u
#define RAWV_FSYS_O_WRCREAT 0x0Eu /* write | create | trunc */

/* UXMB v1 toast bus source ID for Wave 34 Path A */
#define UX_SRC_RAWV         33u

struct rawv_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "raw_video_pool.h"
#else
#ifndef RAWV_NLABELS
#define RAWV_NLABELS 7u
static const u32 RAWV_ALIASES[RAWV_NROWS] = { 1462u, 1463u, 1464u, 1465u, 1466u, 1467u };
#endif
#endif
#include "ux_toast_bus.h"
#include "fsys_sd_common.h"
#ifndef HOST_TEST
#include "scope_dmm_yield.h"
#endif

#define RAWV_WORKER_STOPPED   0u
#define RAWV_WORKER_STARTING  1u
#define RAWV_WORKER_RUNNING   2u

#define RV_AT_FDCWD           (-100L)
#define RV_NR_IOCTL           29L
#define RV_NR_MKDIRAT         34L
#define RV_NR_OPENAT          56L
#define RV_NR_CLOSE           57L
#define RV_NR_READ            63L
#define RV_NR_WRITE           64L
#define RV_NR_PWRITE64        68L
#define RV_NR_FSYNC           82L
#define RV_NR_NANOSLEEP       101L
#define RV_NR_MUNMAP          215L
#define RV_NR_MMAP            222L

/* Standardized 64-byte Level 37 PIC block header (reclaim_pb_loader.c invokes +0x34 on L38!) */
struct rawv_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: rawv_worker_main */
    u32 e_putback;      /* +0x34: rawv_putback (invoked by reclaim_pb_loader L38!) */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct rawv_hdr) == 0x40u, "rawv_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct rawv_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct rawv_hdr, e_worker)  == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct rawv_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct rawv_data {
    u32 staged, gets, commits, last, label, label_id;
    u32 err;             /* +0x18 (dw[6]) */
    u32 shutdown;        /* +0x1c (dw[7]) */
    u32 worker_state;    /* +0x20 (dw[8]) */
    u32 active_mode;     /* +0x24 (dw[9]) */
    u32 req_mode;        /* +0x28 (dw[10]) */
    u32 mmap_live;       /* +0x2c (dw[11]): 0 when Off / L38! */
    u32 frames_written;  /* +0x30 (dw[12]) */
    u32 frames_dropped;  /* +0x34 (dw[13]) */
    u32 clips_written;   /* +0x38 (dw[14]) */
    u32 pcidma_xfers;    /* +0x3c (dw[15]) */
    u32 lj92_frames;     /* +0x40 (dw[16]) */
    u32 probe_ok;        /* +0x44 (dw[17]) */
    u32 probe_width;     /* +0x48 (dw[18]) */
    u32 probe_height;    /* +0x4c (dw[19]) */

    u32 probe_bpp;
    u32 probe_stride;
    u32 probe_phys_lo;
    u32 probe_crc32;
    u32 probe_otf_ok;
    u32 probe_nonzero;
    u32 probe_mean;
    u32 probe_err;
    u32 clip_seq;
    u32 worker_spawns;
    u32 worker_exits;
    u32 last_io_errno;
    u32 ui_mode;         /* 0..5 for lock-free rawv_get() */
    u32 cp_armed;        /* 1 while CP 0x00116900 holds non-zero RAWV command */

    u64 libsencore_base;
    u64 rec_labels[2u * RAWV_NLABELS];
    char last_mlv_path[96];
    struct rawv_cp_mbox last_mbox;
};

_Static_assert(__builtin_offsetof(struct rawv_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct rawv_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct rawv_data, active_mode)  == 0x24u, "dw[9] active_mode");
_Static_assert(__builtin_offsetof(struct rawv_data, mmap_live)    == 0x2cu, "dw[11] mmap_live");
_Static_assert(sizeof(struct rawv_data) <= 4096u, "rawv_data must fit in 4 KB control page");

static u32 rawv_format_probe_toast(const volatile struct rawv_data *d, char out[48]) {
    u32 p = 0u;
    if (!d || (!d->probe_ok && d->probe_width == 0u && d->probe_err == 0u)) {
        return rawv_app_str(out, 0u, 48u, "RAWV \xc2\xb7 RUN PROBE FIRST");
    }
    if (d->probe_err != 0u) {
        if (d->probe_err == RAWV_ERR_POOL_BUSY) {
            u32 mb_sz = d->last_mbox.pool_bytes >> 20;
            u32 key   = d->last_mbox.dmm_key;
            p = rawv_app_str(out, p, 48u, "RAWV \xc2\xb7 BUSY MAX ");
            p = rawv_app_u32(out, p, 48u, mb_sz);
            p = rawv_app_str(out, p, 48u, "M k=");
            p = rawv_app_hex(out, p, 48u, key);
            return p;
        }
        if (d->probe_err == RAWV_ERR_SENSOR_BIG) {
            return rawv_app_str(out, 0u, 48u, "RAWV \xc2\xb7 SET HD 60p/120p");
        }
        p = rawv_app_str(out, p, 48u, "RAWV \xc2\xb7 PROBE ERR ");
        p = rawv_app_u32(out, p, 48u, d->probe_err);
        return p;
    }
    p = rawv_app_str(out, p, 48u, "RAWV \xc2\xb7 ");
    p = rawv_app_u32(out, p, 48u, d->probe_width);
    p = rawv_app_ch(out, p, 48u, 'x');
    p = rawv_app_u32(out, p, 48u, d->probe_height);
    p = rawv_app_ch(out, p, 48u, ' ');
    p = rawv_app_u32(out, p, 48u, d->probe_bpp);
    p = rawv_app_str(out, p, 48u, d->probe_otf_ok ? "b OTF:OK" : "b OTF:ERR");
    return p;
}

static u32 rawv_alias_to_row(int alias) {
    for (u32 i = 0u; i < RAWV_NROWS; ++i) {
        if ((int)RAWV_ALIASES[i] == alias) return i;
    }
    return 0xFFFFFFFFu;
}

static void rawv_prepare_mbox_cmd(struct rawv_cp_mbox *mb, u32 mode, u32 inhibit_stills) {
    rawv_zero(mb, (u32)sizeof(*mb));
    mb->magic       = RAWV_MAGIC;
    mb->version     = RAWV_VERSION;
    mb->mode        = (mode <= RAWV_MODE_35K_LJ92_24P) ? mode : RAWV_MODE_OFF;
    mb->slot_count  = rawv_slot_count_for_mode(mb->mode);
    mb->slot_stride = rawv_slot_stride_for_mode(mb->mode);
    mb->active_slot = 0xFFFFFFFFu;
    if (inhibit_stills) mb->flags |= RAWV_FLAG_STILLS_INHIB;
    u32 w = 0u, h = 0u, enc = 0u, sens = 0u, lj92 = 0u;
    rawv_mode_defaults(mb->mode, &w, &h, &enc, &sens, &lj92);
    mb->enc_type        = enc;
    mb->target_sensor   = sens;
    mb->cooldown        = 0u;
    mb->cooldown_reload = (mb->mode >= RAWV_MODE_23K_OG_24P) ? 1u : 0u;
    (void)w; (void)h; (void)lj92;
}

#ifndef HOST_TEST

__attribute__((section(".text.0hdr"), used))
static const volatile struct rawv_hdr H = {
    RAWV_MAGIC, RAWV_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, RAWV_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct rawv_data *)H.data)

static inline i64 rv_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void rv_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)rv_sc(RV_NR_NANOSLEEP, (i64)&ts, 0, 0, 0, 0, 0);
}

static void *rv_anon_mmap(volatile struct rawv_data *d, u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    i64 p = rv_sc(RV_NR_MMAP, 0, (i64)sz, 3, 0x22, -1, 0);
    if (p < 0 || (u64)p < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)(u64)p;
}

static void rv_anon_munmap(volatile struct rawv_data *d, void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    (void)rv_sc(RV_NR_MUNMAP, (i64)(u64)p, (i64)sz, 0, 0, 0, 0);
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            break;
        }
    }
}

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) if (p[k] != want[k]) return 0;
    return 1;
}

static int dlsym_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            *(volatile u32 *)dsb_va = 1u;
        }
    }
}

static void rawv_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_RAWV, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
        request_appfw_redraw();
    }
}

static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_SYSMODE_FN, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_still_stat(void) {
    if (!prologue_ok(H.base, APPFW_STILL_STAT_FN, G_STILL_STAT, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_STILL_STAT_OFF);
}

static u32 read_is_pal(void) {
    if (!prologue_ok(H.base, APPFW_NTSC_PAL_FN, G_NTSC_PAL, 5u)) return 0u;
    return (*(const volatile u32 *)(H.base + APPFW_NTSC_PAL_OFF) == 1u) ? 1u : 0u;
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000ULL) return;
    if (*(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP) < 0x10000ULL) return;
    if (!*(const volatile u64 *)(H.base + APPFW_PROP_READY1) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_READY2) ||
        !*(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS)) return;
    if (prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        APPFW_FN(prop_notify_t, APPFW_PROP_NOTIFY1)(RAWV_LEAF_SID);
    }
}
/* =========================================================================
 * Strict 0-NAND libInfraFsys.so Fsys_* Removable-SD-Only Writer
 *   - Requires Fsys_GetDriveLetter + APPFW_DLSYM_GOT guard (0x05BC1C10)
 *   - Queries ONLY "/dev/mmca" & "/dev/mmcb" (inline 2D char array -> 0 ABS64!)
 *   - Cross-checks Fsys_GetMountDrives() bitmask, fails closed if drv == 0!
 *   - POSIX fallback ONLY when libInfraFsys.so is absent (host/QEMU test).
 * ========================================================================= */
struct rawv_fsys_api {
    fsys_get_drive_letter_t get_drive_letter;
    fsys_get_mount_drives_t get_mount_drives;
    fsys_cmn_findfirst_fn_t find_first;
    fsys_mkdir_t            mkdir_fn;
    fsys_open_t             open_fn;
    fsys_write_t            write_fn;
    fsys_flush_t            flush_fn;
    fsys_close_t            close_fn;
};

static int rawv_fsys_resolve(struct rawv_fsys_api *api) {
    static const char s_gdl[]   = "Fsys_GetDriveLetter";
    static const char s_gmd[]   = "Fsys_GetMountDrives";
    static const char s_ff[]    = "Fsys_FindFirst";
    static const char s_mkdir[] = "Fsys_Mkdir";
    static const char s_open[]  = "Fsys_Open";
    static const char s_write[] = "Fsys_Write";
    static const char s_flush[] = "Fsys_Flush";
    static const char s_close[] = "Fsys_Close";
    int rt_ok = dlsym_ready();
    if (!rt_ok) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    api->get_drive_letter = (fsys_get_drive_letter_t)dl(0, s_gdl);
    api->get_mount_drives = (fsys_get_mount_drives_t)dl(0, s_gmd);
    api->find_first       = (fsys_cmn_findfirst_fn_t)dl(0, s_ff);
    api->mkdir_fn         = (fsys_mkdir_t)dl(0, s_mkdir);
    api->open_fn          = (fsys_open_t)dl(0, s_open);
    api->write_fn         = (fsys_write_t)dl(0, s_write);
    api->flush_fn         = (fsys_flush_t)dl(0, s_flush);
    api->close_fn         = (fsys_close_t)dl(0, s_close);
    /* Verified Ver. 2.01 appFw.so PLT fallbacks (guarded by BOTH GOT != 0 AND br x17 == 0xD61F0220) */
    if (!api->get_drive_letter)
        api->get_drive_letter = (fsys_get_drive_letter_t)fsys_cmn_plt_fallback(H.base, rt_ok, FSYS_V201_PLT_GET_DRV, FSYS_V201_GOT_GET_DRV);
    if (!api->find_first)
        api->find_first = (fsys_cmn_findfirst_fn_t)fsys_cmn_plt_fallback(H.base, rt_ok, FSYS_V201_PLT_FIND_FIRST, FSYS_V201_GOT_FIND_FIRST);
    if (!api->mkdir_fn)
        api->mkdir_fn = (fsys_mkdir_t)fsys_cmn_plt_fallback(H.base, rt_ok, FSYS_V201_PLT_MKDIR, FSYS_V201_GOT_MKDIR);
    if (!api->open_fn)
        api->open_fn = (fsys_open_t)fsys_cmn_plt_fallback(H.base, rt_ok, FSYS_V201_PLT_OPEN, FSYS_V201_GOT_OPEN);
    if (!api->write_fn)
        api->write_fn = (fsys_write_t)fsys_cmn_plt_fallback(H.base, rt_ok, FSYS_V201_PLT_WRITE, FSYS_V201_GOT_WRITE);
    if (!api->close_fn)
        api->close_fn = (fsys_close_t)fsys_cmn_plt_fallback(H.base, rt_ok, FSYS_V201_PLT_CLOSE, FSYS_V201_GOT_CLOSE);
    return (api->mkdir_fn && api->open_fn && api->write_fn && api->close_fn) ? 1 : 0;
}

static char rawv_fsys_sd_drive(const struct rawv_fsys_api *api) {
    /* Canonical Wave 45 3-Tier Zero-NAND SD Resolver (/nondev/rm2 'C', /dev/mmca..nvme, Tier 3 FindFirst) */
    static const u32 G_MSLOT[2] = { 0xB002B000u, 0x9103E000u }; /* adrp x0, #0x7e5d000; add x0, x0, #0xf8 */
    const volatile fsys_u8 *mslots = (const volatile fsys_u8 *)0;
    if (H.base >= 0x10000ULL && prologue_ok(H.base, FSYS_V201_GETTER_MEDIA_SLOTS, G_MSLOT, 2u)) {
        mslots = (const volatile fsys_u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF);
    }
    return fsys_resolve_sd_drive_v45_ff(
        (fsys_cmn_getdrv_fn_t)api->get_drive_letter,
        (fsys_cmn_getmnt_fn_t)api->get_mount_drives,
        mslots,
        api->find_first
    );
}

struct rawv_file_out {
    int                   use_fsys;
    struct rawv_fsys_api  fs;
    void                 *fs_hdl;
    i64                   posix_fd;
    char                  path[96];
};

static int rawv_file_write_all(struct rawv_file_out *fo, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 off = 0u;
    while (off < len) {
        u32 chunk = len - off;
        if (fo->use_fsys) {
            if (chunk > 65536u) chunk = 65536u;
            int w = fo->fs.write_fn(fo->fs_hdl, (const void *)(p + off), (int)chunk);
            if (w <= 0) return 0;
            off += (u32)w;
        } else {
            i64 w = rv_sc(RV_NR_WRITE, fo->posix_fd, (i64)(u64)(p + off), (i64)chunk, 0, 0, 0);
            if (w <= 0) return 0;
            off += (u32)w;
        }
    }
    return 1;
}

static void rawv_file_close(struct rawv_file_out *fo) {
    if (fo->use_fsys) {
        if (fo->fs_hdl) {
            if (fo->fs.flush_fn) (void)fo->fs.flush_fn(fo->fs_hdl);
            (void)fo->fs.close_fn(fo->fs_hdl);
            fo->fs_hdl = 0;
        }
    } else if (fo->posix_fd >= 0) {
        (void)rv_sc(RV_NR_FSYNC, fo->posix_fd, 0, 0, 0, 0, 0);
        (void)rv_sc(RV_NR_CLOSE, fo->posix_fd, 0, 0, 0, 0, 0);
        fo->posix_fd = -1;
    }
}

__attribute__((noinline))
static int rawv_file_open_mlv(volatile struct rawv_data *d, struct rawv_file_out *fo) {
    static const char s_dcim[]   = "/DCIM";
    static const char s_rawdir[] = "/DCIM/107RAWV";
    static const char s_nosd[]   = "RAWV \xc2\xb7 INSERT SD CARD";
    rawv_zero(fo, (u32)sizeof(*fo));
    fo->posix_fd = -1;

    u32 n = (d->clip_seq == 0u) ? 1u : ((d->clip_seq % 9999u) + 1u);
    char fname[16];

    if (rawv_fsys_resolve(&fo->fs)) {
        char drv = rawv_fsys_sd_drive(&fo->fs);
        if (drv == '\0') {
            d->err = RAWV_ERR_NO_SD;
            d->last_io_errno = 2u;
            rawv_emit_toast(s_nosd, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
            return 0;
        }
        char dirp[48];
        (void)rawv_fsys_build_path(dirp, (u32)sizeof(dirp), drv, s_dcim, 0);
        (void)fo->fs.mkdir_fn(dirp);
        (void)rawv_fsys_build_path(dirp, (u32)sizeof(dirp), drv, s_rawdir, 0);
        (void)fo->fs.mkdir_fn(dirp);

        for (u32 probe = 0u; probe < 32u; ++probe) {
            rawv_fmt_mlv_name(n, fname);
            (void)rawv_fsys_build_path(fo->path, (u32)sizeof(fo->path), drv, s_rawdir, fname);
            void *ph = 0;
            if (fo->fs.open_fn(fo->path, &ph, RAWV_FSYS_O_RDONLY) == 0 && ph) {
                (void)fo->fs.close_fn(ph);
                n = (n >= 9999u) ? 1u : (n + 1u);
            } else {
                break;
            }
        }
        int rc = fo->fs.open_fn(fo->path, &fo->fs_hdl, RAWV_FSYS_O_WRCREAT);
        if (rc != 0 || !fo->fs_hdl) {
            d->err = RAWV_ERR_SD_WRITE_FAIL;
            d->last_io_errno = (u32)(rc ? -rc : 5);
            return 0;
        }
        fo->use_fsys = 1;
        d->clip_seq = n;
        for (u32 i = 0u; i < (u32)sizeof(d->last_mlv_path); ++i) d->last_mlv_path[i] = fo->path[i];
        return 1;
    }

    /* POSIX fallback ONLY when libInfraFsys.so is absent (host/QEMU synthetic harness) */
    static const char roots[4][16] = { "/mnt/sd/DCIM", "/mnt/sd0/DCIM", "/mnt/sd1/DCIM", "/DCIM" };
    const char *root = 0;
    for (u32 i = 0u; i < 4u; ++i) {
        i64 dfd = rv_sc(RV_NR_OPENAT, RV_AT_FDCWD, (i64)(u64)roots[i], 0x4000L, 0, 0, 0);
        if (dfd >= 0) { (void)rv_sc(RV_NR_CLOSE, dfd, 0, 0, 0, 0, 0); root = roots[i]; break; }
    }
    if (!root) {
        d->err = RAWV_ERR_NO_SD;
        d->last_io_errno = 2u;
        rawv_emit_toast(s_nosd, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        return 0;
    }
    u32 pos = 0u;
    pos = rawv_app_str(fo->path, pos, (u32)sizeof(fo->path), root);
    pos = rawv_app_str(fo->path, pos, (u32)sizeof(fo->path), "/107RAWV");
    (void)rv_sc(RV_NR_MKDIRAT, RV_AT_FDCWD, (i64)(u64)fo->path, 0755, 0, 0, 0);
    rawv_fmt_mlv_name(n, fname);
    pos = rawv_app_ch(fo->path, pos, (u32)sizeof(fo->path), '/');
    (void)rawv_app_str(fo->path, pos, (u32)sizeof(fo->path), fname);
    i64 fd = rv_sc(RV_NR_OPENAT, RV_AT_FDCWD, (i64)(u64)fo->path, 0x241L, 0644, 0, 0);
    if (fd < 0) {
        d->err = RAWV_ERR_SD_WRITE_FAIL;
        d->last_io_errno = (u32)(-fd);
        return 0;
    }
    fo->posix_fd = fd;
    d->clip_seq = n;
    for (u32 i = 0u; i < (u32)sizeof(d->last_mlv_path); ++i) d->last_mlv_path[i] = fo->path[i];
    return 1;
}

static int parse_hex(const char *s, u64 *out, const char **end) {
    u64 v = 0UL; u32 n = 0u;
    for (;;) {
        char c = s[n]; u64 d;
        if (c >= '0' && c <= '9') d = (u64)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u64)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u64)(c - 'A' + 10);
        else break;
        v = (v << 4) | d; n++;
    }
    if (!n) return 0;
    *out = v; *end = s + n; return 1;
}

static int ends_with(const char *s, u32 n, const char *suf, u32 m) {
    if (m > n) return 0;
    for (u32 i = 0u; i < m; i++) if (s[n - m + i] != suf[i]) return 0;
    return 1;
}

__attribute__((noinline))
static u64 find_sencore_base(volatile struct rawv_data *d) {
    static const char s_maps[] = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;
    i64 fd = rv_sc(RV_NR_OPENAT, RV_AT_FDCWD, (i64)(u64)s_maps, 0, 0, 0, 0);
    if (fd < 0) return 0UL;
    u8 rbuf[512]; char line[256]; u32 ln = 0u; int over = 0; u64 sc_base = 0UL;
    for (;;) {
        i64 r = rv_sc(RV_NR_READ, fd, (i64)(u64)rbuf, (i64)sizeof(rbuf), 0, 0, 0);
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') { if (ln + 1u < (u32)sizeof(line)) line[ln++] = c; else over = 1; continue; }
            line[ln] = '\0';
            if (!over && !sc_base && ends_with(line, ln, s_sc, 14u)) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL; const char *p = line;
                if (parse_hex(p, &lo, &p) && *p++ == '-' && parse_hex(p, &hi, &p) && *p++ == ' ') {
                    if (p[0] == 'r' && p[2] == 'x' && p[4] == ' ') {
                        p += 5;
                        if (parse_hex(p, &foff, &p) && foff == 0UL && hi - lo >= 0x14000UL) sc_base = lo;
                    }
                }
            }
            ln = 0u; over = 0;
        }
    }
    (void)rv_sc(RV_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
        return sc_base;
    }
    return 0UL;
}

struct rawv_sc_io { sc_alloc_t alloc; sc_free_t free_; sc_xfer_t xfer; sc_ccache_t ccache; };

static int resolve_sencore(u64 sb, struct rawv_sc_io *io) {
    if (sb &&
        prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) &&
        prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) &&
        prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) &&
        prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        io->alloc  = (sc_alloc_t)(sb + LIBSC_ALLOC);
        io->free_  = (sc_free_t)(sb + LIBSC_FREE);
        io->ccache = (sc_ccache_t)(sb + LIBSC_CCACHE);
        io->xfer   = (sc_xfer_t)(sb + LIBSC_XFER);
        return 1;
    }
    return 0;
}

__attribute__((noinline))
static int rawv_cp_mbox_io(volatile struct rawv_data *d, int write_cmd, struct rawv_cp_mbox *mb) {
    static const char s_devmem[] __attribute__((aligned(8))) = "/dev/mem";
    struct rawv_sc_io io;
    if (!resolve_sencore(find_sencore_base(d), &io)) return 0;
    int yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 hdl = 0u;
    u64 phys = io.alloc(4096u, &hdl);
    if (!phys || (phys & 0x3fULL) || phys < 0x400000000ULL || phys + 4096ULL > 0x500000000ULL) {
        if (phys) io.free_(hdl);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }
    i64 mfd = rv_sc(RV_NR_OPENAT, RV_AT_FDCWD, (i64)(u64)s_devmem, 2L | 0x101000L, 0, 0, 0);
    if (mfd < 0) {
        io.free_(hdl);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }
    u64 lead   = phys & 0xfffULL;
    u64 maplen = (lead + 4096ULL + 0xfffULL) & ~0xfffULL;
    i64 mp = rv_sc(RV_NR_MMAP, 0, (i64)maplen, 3L, 1L, mfd, (i64)(phys - lead));
    if ((mp & 0xfffL) != 0 || (u64)mp >= 0xfffffffffffff000ULL) {
        (void)rv_sc(RV_NR_CLOSE, mfd, 0, 0, 0, 0, 0);
        io.free_(hdl);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }
    volatile u8 *buf = (volatile u8 *)(u64)(mp + (i64)lead);
    int ok = 0;
    if (write_cmd == 1) {
        /* Fresh arm (CP mode==0): zero stale Cache Line 1 (+0x40..+0x7F) FIRST so prior Probe wr_seq/err cannot leak! */
        for (u32 i = 0u; i < 64u; ++i) buf[i] = 0u;
        __asm__ volatile("dsb sy" ::: "memory");
        int ok1 = (io.xfer(1u, phys, (u64)(RAWV_CP_MBOX_VA + 64u), 64u) == 0u);
        if (ok1) io.ccache(1, (u64)(RAWV_CP_MBOX_VA + 64u), 64u);
        const u8 *src = (const u8 *)mb;
        for (u32 i = 0u; i < 64u; ++i) buf[i] = src[i];
        __asm__ volatile("dsb sy" ::: "memory");
        ok = ok1 && (io.xfer(1u, phys, (u64)RAWV_CP_MBOX_VA, 64u) == 0u);
        if (ok) {
            io.ccache(1, (u64)RAWV_CP_MBOX_VA, 64u);
            __atomic_store_n(&d->cp_armed, (mb && mb->mode != 0u) ? 1u : 0u, __ATOMIC_RELEASE);
        }
    } else if (write_cmd == 3) {
        /* Disarm / L38 cleanup: zero Cache Line 0 (magic=0, mode=0) FIRST, settle 25 ms, then zero Cache Line 1! */
        for (u32 i = 0u; i < 64u; ++i) buf[i] = 0u;
        __asm__ volatile("dsb sy" ::: "memory");
        ok = (io.xfer(1u, phys, (u64)RAWV_CP_MBOX_VA, 64u) == 0u);
        if (ok) {
            io.ccache(1, (u64)RAWV_CP_MBOX_VA, 64u);
            __atomic_store_n(&d->cp_armed, 0u, __ATOMIC_RELEASE);
            rv_sleep_ms(25u);
            if (io.xfer(1u, phys, (u64)(RAWV_CP_MBOX_VA + 64u), 64u) == 0u) {
                io.ccache(1, (u64)(RAWV_CP_MBOX_VA + 64u), 64u);
            }
        }
    } else if (write_cmd == 2) {
        /* 64-byte aligned Cache Line 0 RMW updating ONLY rd_seq (+0x1C) so CP auto-disarm & telemetry survive. */
        io.ccache(0, (u64)RAWV_CP_MBOX_VA, 64u);
        if (io.xfer(0u, (u64)RAWV_CP_MBOX_VA, phys, 64u) == 0u) {
            __asm__ volatile("dsb sy" ::: "memory");
            const u8 *src = (const u8 *)&mb->rd_seq;
            u32 roff = (u32)__builtin_offsetof(struct rawv_cp_mbox, rd_seq);
            for (u32 i = 0u; i < 4u; ++i) buf[roff + i] = src[i];
            __asm__ volatile("dsb sy" ::: "memory");
            ok = (io.xfer(1u, phys, (u64)RAWV_CP_MBOX_VA, 64u) == 0u);
            if (ok) io.ccache(1, (u64)RAWV_CP_MBOX_VA, 64u);
        }
    } else {
        io.ccache(0, (u64)RAWV_CP_MBOX_VA, RAWV_CP_MBOX_BYTES);
        ok = (io.xfer(0u, (u64)RAWV_CP_MBOX_VA, phys, RAWV_CP_MBOX_BYTES) == 0u);
        __asm__ volatile("dsb sy" ::: "memory");
        if (ok) {
            u8 *dst = (u8 *)mb;
            for (u32 i = 0u; i < RAWV_CP_MBOX_BYTES; ++i) dst[i] = buf[i];
        }
    }
    (void)rv_sc(RV_NR_MUNMAP, mp, (i64)maplen, 0, 0, 0, 0);
    (void)rv_sc(RV_NR_CLOSE, mfd, 0, 0, 0, 0, 0);
    io.free_(hdl);
    if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
    return ok;
}

/* Multi-MB Zero-CP-CPU /dev/pcidma ioctl 0x40185001 frame reader into AP bounce buffer */
__attribute__((noinline))
static int rawv_pcidma_pull_frame(volatile struct rawv_data *d, i64 pcidma_fd,
                                  u64 src_cp_phys, u8 *dst_ap_buf, u32 nbytes) {
    static const char s_devmem[] __attribute__((aligned(8))) = "/dev/mem";
    if (pcidma_fd < 0 || !dst_ap_buf || nbytes == 0u) return 0;
    struct rawv_sc_io io;
    if (!resolve_sencore(find_sencore_base(d), &io)) return 0;

    const u32 slab_sz = 61440u;
    int yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 hdl = 0u;
    u64 ap_phys = io.alloc(slab_sz, &hdl);
    if (!ap_phys || (ap_phys & 0x3fULL) || ap_phys < 0x400000000ULL || ap_phys + (u64)slab_sz > 0x500000000ULL) {
        if (ap_phys) io.free_(hdl);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }
    i64 mfd = rv_sc(RV_NR_OPENAT, RV_AT_FDCWD, (i64)(u64)s_devmem, 2L | 0x101000L, 0, 0, 0);
    if (mfd < 0) {
        io.free_(hdl);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }
    u64 lead   = ap_phys & 0xfffULL;
    u64 maplen = (lead + (u64)slab_sz + 0xfffULL) & ~0xfffULL;
    i64 mp = rv_sc(RV_NR_MMAP, 0, (i64)maplen, 3L, 1L, mfd, (i64)(ap_phys - lead));
    if ((mp & 0xfffL) != 0 || (u64)mp >= 0xfffffffffffff000ULL) {
        (void)rv_sc(RV_NR_CLOSE, mfd, 0, 0, 0, 0, 0);
        io.free_(hdl);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }
    const volatile u8 *slab = (const volatile u8 *)(u64)(mp + (i64)lead);

    int ok = 1;
    u32 off = 0u;
    while (off < nbytes) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) { ok = 0; break; }
        u32 chunk = nbytes - off;
        if (chunk > slab_sz) chunk = slab_sz;
        struct rawv_pcidma_req req;
        req.pci_ch   = RAWV_PCIDMA_PCI_CH_I;
        req.dma_ch   = RAWV_PCIDMA_DMA_CH_DEF;
        req.dir      = RAWV_PCIDMA_DIR_CP2AP;
        req.pad      = 0u;
        req.size     = chunk;
        req.src_phys = src_cp_phys + (u64)off;
        req.dst_phys = ap_phys;
        i64 rc = rv_sc(RV_NR_IOCTL, pcidma_fd, (i64)RAWV_PCIDMA_IOCTL_XFER, (i64)(u64)&req, 0, 0, 0);
        if (rc != 0) { ok = 0; break; }
        /* /dev/mem is opened O_RDWR|O_SYNC (uncached): barrier only, NEVER call CP ccache IPC on AP phys! */
        __asm__ volatile("dsb sy" ::: "memory");
        for (u32 i = 0u; i < chunk; ++i) dst_ap_buf[off + i] = slab[i];
        off += chunk;
    }
    if (ok) d->pcidma_xfers++;
    (void)rv_sc(RV_NR_MUNMAP, mp, (i64)maplen, 0, 0, 0, 0);
    (void)rv_sc(RV_NR_CLOSE, mfd, 0, 0, 0, 0, 0);
    io.free_(hdl);
    if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
    return ok;
}
static int rawv_write_mlv_preamble(struct rawv_file_out *fo, u32 mode, u32 width, u32 height,
                                   u32 bpp, u32 pitch, u32 frame_size, u32 use_lj92,
                                   u32 is_pal, u32 nframes, u64 guid) {
    static const char s_info_og[]  = "ILCE-7CM2 Ver.2.01 RAWV PathA 2.3K-OG";
    static const char s_info_169[] = "ILCE-7CM2 Ver.2.01 RAWV PathA 2.3K-16:9";
    static const char s_info_35k[] = "ILCE-7CM2 Ver.2.01 RAWV PathA 3.5K-LJ92";
    static const char s_info_prb[] = "ILCE-7CM2 Ver.2.01 RAWV PathA SiliconProbe";
    static const char s_lens_nm[]  = "Sony E-Mount";
    u8 blk[192];
    u32 vclass = use_lj92 ? MLV_CLASS_RAW_LJ92 : MLV_CLASS_RAW_UNCOMP;
    u32 fps_n  = is_pal ? 25000u : 24000u;
    u32 fps_d  = is_pal ? 1000u  : 1001u;
    u32 n;

    n = rawv_mlv_write_mlvi(blk, guid, vclass, 0u, nframes, 0u, fps_n, fps_d);
    if (!rawv_file_write_all(fo, blk, n)) return 0;
    n = rawv_mlv_write_rawi(blk, 0ULL, width, height, bpp, pitch, frame_size,
                            (bpp <= 12u) ? 32u : 512u,
                            (bpp <= 12u) ? 4095u : 65535u);
    if (!rawv_file_write_all(fo, blk, n)) return 0;
    n = rawv_mlv_write_wavi(blk, 0ULL, 48000u, 16u, 2u);
    if (!rawv_file_write_all(fo, blk, n)) return 0;
    const char *inf = (mode == RAWV_MODE_PROBE_1F) ? s_info_prb
                    : (mode == RAWV_MODE_23K_OG_24P) ? s_info_og
                    : (mode == RAWV_MODE_35K_LJ92_24P) ? s_info_35k : s_info_169;
    n = rawv_mlv_write_info(blk, (u32)sizeof(blk), 0ULL, inf);
    if (!n || !rawv_file_write_all(fo, blk, n)) return 0;
    n = rawv_mlv_write_rtci(blk, 0ULL, 126u, 11u, 25u, 0u, 0u, 0u);
    if (!rawv_file_write_all(fo, blk, n)) return 0;
    n = rawv_mlv_write_expo(blk, 0ULL, 800u, is_pal ? 20000ULL : 20833ULL);
    if (!rawv_file_write_all(fo, blk, n)) return 0;
    n = rawv_mlv_write_lens(blk, 0ULL, 35u, 280u, s_lens_nm);
    if (!rawv_file_write_all(fo, blk, n)) return 0;
    return 1;
}

__attribute__((section(".text.6worker"), used, noinline))
void *rawv_worker_main(void *arg) {
    static const char s_pcidma[]     = "/dev/pcidma";
    static const char s_probe_err[]  = "RAWV \xc2\xb7 PROBE ERR";
    static const char s_err_clash[]  = "RAWV \xc2\xb7 DUALREC CLASH";
    static const char s_err_cfg[]    = "RAWV \xc2\xb7 CFG ERR";
    static const char s_err_sensor[] = "RAWV \xc2\xb7 SET HD 60p/120p";
    static const char s_rec_og[]     = "RAWV \xc2\xb7 REC 2.3K OG 12b";
    static const char s_rec_169[]    = "RAWV \xc2\xb7 REC 2.3K 16:9 12b";
    static const char s_rec_35k[]    = "RAWV \xc2\xb7 REC 3.5K LJ92";
    static const char s_sw_movie[]   = "RAWV \xc2\xb7 SWITCH TO MOVIE MODE";
    static const char s_sd_err[]     = "RAWV \xc2\xb7 SD WRITE ERR";
    (void)arg;
    volatile struct rawv_data *d = DATA();
    __atomic_store_n(&d->worker_state, RAWV_WORKER_RUNNING, __ATOMIC_RELEASE);

    u8  *raw_bounce = 0; u64 raw_bounce_sz = 0ULL;
    u16 *u16_bounce = 0; u64 u16_bounce_sz = 0ULL;
    u8  *lj92_out   = 0; u64 lj92_out_sz   = 0ULL;
    i64  pcidma_fd  = -1;
    struct rawv_file_out fout;
    int  file_open  = 0;
    u32  cur_mode   = RAWV_MODE_OFF;
    u32  local_rd_seq = 0u;
    u32  clip_frames  = 0u;

restart_worker:
    for (;;) {
        u32 shut = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
        u32 want = shut ? RAWV_MODE_OFF : __atomic_load_n(&d->req_mode, __ATOMIC_ACQUIRE);

        if (want != RAWV_MODE_OFF) {
            u32 sm = read_sysmode();
            u32 st = read_still_stat();
            /* Strictly require Movie mode (sm == 3) AND idle Stills (st == 0) before borrowing idle CP DMM pool! */
            if (sm != 3u || st != 0u) {
                if (cur_mode != RAWV_MODE_OFF) {
                    struct rawv_cp_mbox stop_mb;
                    rawv_prepare_mbox_cmd(&stop_mb, RAWV_MODE_OFF, 1u);
                    (void)rawv_cp_mbox_io(d, 3, &stop_mb);
                }
                d->err = RAWV_ERR_NOT_MOVIE;
                if (cur_mode == RAWV_MODE_OFF) {
                    rawv_emit_toast(s_sw_movie, UX_PRIO_WARN, UX_ACCENT_WARN, 2200u);
                    __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                    __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                    notify_leaf_sid();
                }
                want = RAWV_MODE_OFF;
            }
        }

        if (want != cur_mode) {
            if (cur_mode != RAWV_MODE_OFF) {
                struct rawv_cp_mbox disarm_mb;
                rawv_prepare_mbox_cmd(&disarm_mb, RAWV_MODE_OFF, 0u);
                (void)rawv_cp_mbox_io(d, 3, &disarm_mb);
            }
            if (file_open) {
                rawv_file_close(&fout);
                file_open = 0;
                if (clip_frames > 0u) {
                    d->clips_written++;
                    if (cur_mode != RAWV_MODE_PROBE_1F) {
                        char smsg[48];
                        u32 sp = rawv_app_str(smsg, 0u, 48u, "RAWV \xc2\xb7 SAVED ");
                        sp = rawv_app_u32(smsg, sp, 48u, clip_frames);
                        (void)rawv_app_str(smsg, sp, 48u, "F MLV");
                        rawv_emit_toast(smsg, UX_PRIO_ACTION, UX_ACCENT_TEAL, 2600u);
                    }
                }
            }
            if (pcidma_fd >= 0) { (void)rv_sc(RV_NR_CLOSE, pcidma_fd, 0, 0, 0, 0, 0); pcidma_fd = -1; }
            if (lj92_out)   { rv_anon_munmap(d, lj92_out, lj92_out_sz);     lj92_out = 0;   lj92_out_sz = 0ULL; }
            if (u16_bounce) { rv_anon_munmap(d, u16_bounce, u16_bounce_sz); u16_bounce = 0; u16_bounce_sz = 0ULL; }
            if (raw_bounce) { rv_anon_munmap(d, raw_bounce, raw_bounce_sz); raw_bounce = 0; raw_bounce_sz = 0ULL; }
            cur_mode = RAWV_MODE_OFF;
            __atomic_store_n(&d->active_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
            clip_frames = 0u;
            local_rd_seq = 0u;

            if (shut || want == RAWV_MODE_OFF) break;

            u32 def_w = 0u, def_h = 0u, enc = 0u, sens = 0u, use_lj92 = 0u;
            rawv_mode_defaults(want, &def_w, &def_h, &enc, &sens, &use_lj92);
            /* AP bounce stays 16 MiB max for PROBE_1F (full frame for HD 60p/120p; top 16 MiB slice for 7K!). */
            raw_bounce_sz = (want == RAWV_MODE_PROBE_1F)
                ? (u64)rawv_slot_stride_for_mode(RAWV_MODE_35K_LJ92_24P)
                : (u64)rawv_slot_stride_for_mode(want);
            raw_bounce = (u8 *)rv_anon_mmap(d, raw_bounce_sz);
            if (!raw_bounce) {
                __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                notify_leaf_sid();
                break;
            }
            {
                u64 u16_need = (3648ULL * 2064ULL * 2ULL);
                u16_bounce_sz = u16_need;
                u16_bounce = (u16 *)rv_anon_mmap(d, u16_bounce_sz);
                if (!u16_bounce) {
                    d->err = RAWV_ERR_BAD_CFG;
                    __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                    __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                    notify_leaf_sid();
                    break;
                }
                if (use_lj92) {
                    lj92_out_sz = raw_bounce_sz + (raw_bounce_sz >> 1) + 65536ULL;
                    lj92_out = (u8 *)rv_anon_mmap(d, lj92_out_sz);
                    if (!lj92_out) {
                        d->err = RAWV_ERR_BAD_CFG;
                        __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                        __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                        notify_leaf_sid();
                        break;
                    }
                }
            }
            pcidma_fd = rv_sc(RV_NR_OPENAT, RV_AT_FDCWD, (i64)(u64)s_pcidma, 2L, 0, 0, 0);
            if (pcidma_fd < 0) {
                d->err = RAWV_ERR_PCIDMA_FAIL;
                __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                notify_leaf_sid();
                break;
            }
            /* Lazy .MLV open: file is opened ONLY after the first valid Bayer frame is pulled (0 empty .MLV files!). */
            file_open = 0;
            struct rawv_cp_mbox arm_mb;
            rawv_prepare_mbox_cmd(&arm_mb, want, 0u);
            if (!rawv_cp_mbox_io(d, 1, &arm_mb)) {
                d->err = RAWV_ERR_PCIDMA_FAIL;
                __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                notify_leaf_sid();
                break;
            }
            cur_mode = want;
            __atomic_store_n(&d->active_mode, cur_mode, __ATOMIC_RELEASE);
            if (cur_mode == RAWV_MODE_23K_OG_24P)       rawv_emit_toast(s_rec_og,  UX_PRIO_ACTION, UX_ACCENT_CYAN, 2000u);
            else if (cur_mode == RAWV_MODE_23K_169_24P) rawv_emit_toast(s_rec_169, UX_PRIO_ACTION, UX_ACCENT_CYAN, 2000u);
            else if (cur_mode == RAWV_MODE_35K_LJ92_24P)rawv_emit_toast(s_rec_35k, UX_PRIO_ACTION, UX_ACCENT_CYAN, 2000u);
        }
        /* Never spin polling CP mailbox while idle (e.g. refused in Stills/Playback mode)! */
        if (cur_mode == RAWV_MODE_OFF) break;

        struct rawv_cp_mbox mb;
        if (!rawv_cp_mbox_io(d, 0, &mb)) { rv_sleep_ms(10u); continue; }
        { const u32 *sm = (const u32 *)&mb; volatile u32 *dm = (volatile u32 *)&d->last_mbox; for (u32 k = 0u; k < (RAWV_CP_MBOX_BYTES / 4u); ++k) dm[k] = sm[k]; }
        d->frames_dropped = mb.drop_cnt;

        if (mb.err != 0u) {
            d->err = mb.err;
            d->probe_err = mb.err;
            char bmsg[48];
            const char *emsg = s_probe_err;
            if (mb.err == RAWV_ERR_POOL_BUSY) {
                (void)rawv_format_probe_toast(d, bmsg);
                emsg = bmsg;
            } else if (mb.err == RAWV_ERR_MEMOUT_CLASH) {
                emsg = s_err_clash;
            } else if (mb.err == RAWV_ERR_BAD_CFG) {
                emsg = s_err_cfg;
            } else if (mb.err == RAWV_ERR_SENSOR_BIG) {
                emsg = s_err_sensor;
            }
            rawv_emit_toast(emsg, UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
            __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
            __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
            notify_leaf_sid();
            rv_sleep_ms(10u);
            continue;
        }

        /* Wait until CP completes its first armed VSYNC & locks a Bank-1 DMM ring base! */
        if (mb.ring_phys_lo == 0u || mb.ring_phys_hi != RAWV_CP_DRAM_PHYS_HI) {
            rv_sleep_ms(4u);
            continue;
        }

        u32 min_stride = (mb.bpp == 12u)
            ? rawv_line_stride(mb.width, RAWV_ENC_12B_PACKED)
            : rawv_line_stride(mb.width, RAWV_ENC_16B_UNCOMP);
        if (mb.wr_seq != local_rd_seq &&
            (mb.bpp == 12u || mb.bpp == 16u) &&
            mb.width >= 64u && mb.width <= 8192u && (mb.width & 1u) == 0u &&
            mb.height >= 64u && mb.height <= 6144u && (mb.height & 1u) == 0u &&
            mb.line_stride >= min_stride && mb.line_stride <= 16384u) {
            u32 slot_idx = 0u;
            u32 nslots = mb.slot_count;
            if (nslots < 1u || nslots > RAWV_RING_SLOTS || (nslots & (nslots - 1u)) != 0u) {
                nslots = rawv_slot_count_for_mode(cur_mode);
            }
            if (cur_mode == RAWV_MODE_PROBE_1F) {
                /* Let hardware RawOut DMA finish full sensor frame scanout before /dev/pcidma pull. */
                rv_sleep_ms(35u);
                slot_idx = 0u;
                local_rd_seq = mb.wr_seq;
            } else {
                /* Tear-free ring lag: >=2 slots waits for next VSYNC; 1-slot waits 20ms for full sensor DMA scanout! */
                if (nslots >= 2u && (u32)(mb.wr_seq - local_rd_seq) < 2u) {
                    rv_sleep_ms(4u);
                    continue;
                }
                if (nslots == 1u) {
                    rv_sleep_ms(20u);
                }
                if (!rawv_ring_try_consume(mb.wr_seq, &local_rd_seq, nslots, &slot_idx)) {
                    rv_sleep_ms(4u);
                    continue;
                }
            }

            u64 fbytes64 = (u64)mb.line_stride * (u64)mb.height;
            u64 slot_off = (u64)slot_idx * (u64)mb.slot_stride;
            int addr_bad = (fbytes64 == 0ULL || mb.slot_stride < 65536u ||
                            fbytes64 > (u64)mb.slot_stride ||
                            mb.ring_phys_hi != RAWV_CP_DRAM_PHYS_HI || mb.ring_phys_lo == 0u ||
                            (mb.pool_bytes != 0u && (slot_off > (u64)mb.pool_bytes ||
                                                     fbytes64 > (u64)mb.pool_bytes - slot_off)));
            if (addr_bad || (cur_mode != RAWV_MODE_PROBE_1F && fbytes64 > raw_bounce_sz)) {
                mb.rd_seq = local_rd_seq;
                (void)rawv_cp_mbox_io(d, 2, &mb);
                d->probe_width  = mb.width;
                d->probe_height = mb.height;
                d->probe_bpp    = mb.bpp;
                if (fbytes64 > raw_bounce_sz || fbytes64 > (u64)mb.slot_stride) {
                    d->err = RAWV_ERR_SENSOR_BIG;
                    rawv_emit_toast(s_err_sensor, UX_PRIO_WARN, UX_ACCENT_WARN, 3200u);
                } else {
                    d->err = RAWV_ERR_BAD_CFG;
                    rawv_emit_toast(s_err_cfg, UX_PRIO_WARN, UX_ACCENT_WARN, 2600u);
                }
                __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                notify_leaf_sid();
                continue;
            }
            /* In PROBE_1F on 7K sensor modes (fbytes > 16 MiB), pull top bounce-sized slice for live Bayer stats! */
            int full_frame = (fbytes64 <= raw_bounce_sz) ? 1 : 0;
            u32 pull_rows  = full_frame ? mb.height : (u32)(raw_bounce_sz / (u64)mb.line_stride);
            if (pull_rows > mb.height) pull_rows = mb.height;
            u32 pull_bytes = full_frame ? (u32)fbytes64 : (pull_rows * mb.line_stride);
            u64 src_phys   = (((u64)mb.ring_phys_hi) << 32) + (u64)mb.ring_phys_lo + slot_off;

            int pulled = (pull_bytes > 0u) ? rawv_pcidma_pull_frame(d, pcidma_fd, src_phys, raw_bounce, pull_bytes) : 0;
            mb.rd_seq = local_rd_seq;
            (void)rawv_cp_mbox_io(d, 2, &mb);

            if (pulled) {
                /* Lazily open .MLV ONLY when we have a complete valid frame ready to write! */
                if (!file_open && full_frame) {
                    if (rawv_file_open_mlv(d, &fout)) {
                        file_open = 1;
                    } else if (cur_mode != RAWV_MODE_PROBE_1F) {
                        __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                        __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                        notify_leaf_sid();
                        continue;
                    }
                }

                if (file_open && full_frame) {
                    u32 fbytes = (u32)fbytes64;
                    int can_u16 = (u16_bounce && (u64)mb.width * (u64)mb.height * 2ULL <= u16_bounce_sz) ? 1 : 0;
                    u32 use_lj92 = (cur_mode == RAWV_MODE_35K_LJ92_24P && can_u16 && lj92_out) ? 1u : 0u;
                    u32 pack_12b = (!use_lj92 && cur_mode != RAWV_MODE_PROBE_1F && mb.bpp == 16u && can_u16) ? 1u : 0u;
                    u32 out_bpp    = (use_lj92 || pack_12b) ? 12u : mb.bpp;
                    u32 out_stride = (use_lj92 || pack_12b) ? rawv_line_stride(mb.width, RAWV_ENC_12B_PACKED) : mb.line_stride;
                    u32 out_fbytes = out_stride * mb.height;
                    if (clip_frames == 0u) {
                        u64 guid = ((u64)RAWV_MAGIC << 32) | (u64)d->clip_seq;
                        (void)rawv_write_mlv_preamble(&fout, cur_mode, mb.width, mb.height,
                                                      out_bpp, out_stride, out_fbytes, use_lj92,
                                                      read_is_pal(), (cur_mode == RAWV_MODE_PROBE_1F) ? 1u : 0u, guid);
                    }

                    const u8 *payload = raw_bounce;
                    u32 payload_sz = fbytes;
                    int frame_ok = 1;
                    if (use_lj92 || pack_12b) {
                        /* Convert native 16-bit AIF30 linear RGGB (0..65535) -> clean 12-bit (0..4095) via >>4! */
                        if (mb.bpp == 12u) {
                            for (u32 y = 0u; y < mb.height; ++y) {
                                (void)rawv_unpack12_line_neon(raw_bounce + (u64)y * mb.line_stride,
                                                              u16_bounce + (u64)y * mb.width, mb.width);
                            }
                        } else {
                            for (u32 y = 0u; y < mb.height; ++y) {
                                const u16 *sr = (const u16 *)(raw_bounce + (u64)y * mb.line_stride);
                                u16 *dr = u16_bounce + (u64)y * mb.width;
                                for (u32 x = 0u; x < mb.width; ++x) dr[x] = (u16)(sr[x] >> 4);
                            }
                        }
                        if (use_lj92) {
                            u32 csz = rawv_lj92_encode_neon(u16_bounce, mb.width, mb.height, lj92_out, (u32)lj92_out_sz);
                            if (csz > 0u) { payload = lj92_out; payload_sz = csz; d->lj92_frames++; }
                            else { frame_ok = 0; }
                        } else {
                            /* In-place NEON 12-bit pack back into raw_bounce (out_stride <= mb.line_stride)! */
                            for (u32 y = 0u; y < mb.height; ++y) {
                                (void)rawv_pack12_line_neon(u16_bounce + (u64)y * mb.width,
                                                            raw_bounce + (u64)y * out_stride, mb.width);
                            }
                            payload = raw_bounce;
                            payload_sz = out_fbytes;
                        }
                    }

                    if (frame_ok) {
                        u8 vhdr[MLV_SIZE_VIDF_HDR];
                        u32 pad = 0u;
                        u64 ts_us = (u64)clip_frames * 41708ULL;
                        (void)rawv_mlv_write_vidf_hdr(vhdr, ts_us, clip_frames, payload_sz, &pad);
                        u8 zpad[4] = { 0u, 0u, 0u, 0u };
                        if (rawv_file_write_all(&fout, vhdr, MLV_SIZE_VIDF_HDR) &&
                            rawv_file_write_all(&fout, payload, payload_sz) &&
                            (pad == 0u || rawv_file_write_all(&fout, zpad, pad))) {
                            clip_frames++;
                            d->frames_written++;
                        } else {
                            d->err = RAWV_ERR_SD_WRITE_FAIL;
                            rawv_emit_toast(s_sd_err, UX_PRIO_WARN, UX_ACCENT_WARN, 2600u);
                            __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                            __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                            notify_leaf_sid();
                            continue;
                        }
                    }
                }

                if (cur_mode == RAWV_MODE_PROBE_1F) {
                    struct rawv_bayer_stats st;
                    u32 stat_rows = pull_rows;
                    if (u16_bounce && mb.width > 0u) {
                        u32 max_rows = (u32)((u16_bounce_sz / 2ULL) / (u64)mb.width);
                        if (stat_rows > max_rows) stat_rows = max_rows;
                    }
                    u32 n_px = mb.width * stat_rows;
                    if (u16_bounce && n_px > 0u && (u64)n_px * 2ULL <= u16_bounce_sz) {
                        if (mb.bpp == 12u) {
                            for (u32 y = 0u; y < stat_rows; ++y) {
                                (void)rawv_unpack12_line_neon(raw_bounce + (u64)y * mb.line_stride,
                                                              u16_bounce + (u64)y * mb.width, mb.width);
                            }
                            rawv_compute_bayer_stats(u16_bounce, n_px, &st);
                        } else if (mb.line_stride == mb.width * 2u) {
                            rawv_compute_bayer_stats((const u16 *)raw_bounce, n_px, &st);
                        } else {
                            u8 *db = (u8 *)u16_bounce;
                            u32 row_b = mb.width * 2u;
                            for (u32 y = 0u; y < stat_rows; ++y) {
                                const u8 *sb = raw_bounce + (u64)y * mb.line_stride;
                                u8 *dst_row = db + (u64)y * row_b;
                                for (u32 x = 0u; x < row_b; ++x) dst_row[x] = sb[x];
                            }
                            rawv_compute_bayer_stats(u16_bounce, n_px, &st);
                        }
                        d->probe_nonzero = st.nonzero_px;
                        d->probe_mean    = st.mean_val;
                    }
                    u32 exp_crc = rawv_mbox_desc_crc32(mb.width, mb.height, mb.bpp,
                                                       mb.line_stride, mb.last_phys_lo, mb.wr_seq);
                    d->probe_width   = mb.width;
                    d->probe_height  = mb.height;
                    d->probe_bpp     = mb.bpp;
                    d->probe_stride  = mb.line_stride;
                    d->probe_phys_lo = mb.last_phys_lo;
                    d->probe_crc32   = mb.crc32;
                    d->probe_otf_ok  = mb.otf_ok;
                    d->probe_err     = (mb.otf_ok && mb.crc32 == exp_crc) ? 0u : RAWV_ERR_PCIDMA_FAIL;
                    d->probe_ok      = (d->probe_err == 0u) ? 1u : 0u;
                    char pmsg[48];
                    (void)rawv_format_probe_toast(d, pmsg);
                    rawv_emit_toast(pmsg,
                                    d->probe_ok ? UX_PRIO_ACTION : UX_PRIO_WARN,
                                    d->probe_ok ? UX_ACCENT_TEAL : UX_ACCENT_WARN, 3200u);
                    __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                    __atomic_store_n(&d->ui_mode, RAWV_MODE_OFF, __ATOMIC_RELEASE);
                    notify_leaf_sid();
                }
            }
        } else {
            rv_sleep_ms(4u);
        }
    }

    if (file_open) rawv_file_close(&fout);
    if (pcidma_fd >= 0) (void)rv_sc(RV_NR_CLOSE, pcidma_fd, 0, 0, 0, 0, 0);
    if (lj92_out)   rv_anon_munmap(d, lj92_out, lj92_out_sz);
    if (u16_bounce) rv_anon_munmap(d, u16_bounce, u16_bounce_sz);
    if (raw_bounce) rv_anon_munmap(d, raw_bounce, raw_bounce_sz);
    __atomic_store_n(&d->active_mode, RAWV_MODE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->worker_state, RAWV_WORKER_STOPPED, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
        __atomic_load_n(&d->req_mode, __ATOMIC_SEQ_CST) != RAWV_MODE_OFF) {
        u32 st_exp = RAWV_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &st_exp, RAWV_WORKER_RUNNING,
                                         0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
            goto restart_worker;
        }
    }
    d->worker_exits++;
    return (void *)0;
}

__attribute__((noinline))
static void rawv_ensure_worker(volatile struct rawv_data *d) {
    static const char s_ai[]  = "pthread_attr_init";
    static const char s_ads[] = "pthread_attr_setdetachstate";
    static const char s_ass[] = "pthread_attr_setstacksize";
    static const char s_ad[]  = "pthread_attr_destroy";
    static const char s_pc[]  = "pthread_create";

    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 expected = RAWV_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &expected, RAWV_WORKER_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (!dlsym_ready()) {
        __atomic_store_n(&d->worker_state, RAWV_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_attr_init_t    p_ai  = (pt_attr_init_t)dl(0, s_ai);
    pt_attr_setint_t  p_ads = (pt_attr_setint_t)dl(0, s_ads);
    pt_attr_setsize_t p_ass = (pt_attr_setsize_t)dl(0, s_ass);
    pt_attr_destroy_t p_ad  = (pt_attr_destroy_t)dl(0, s_ad);
    pt_create_t       p_pc  = (pt_create_t)dl(0, s_pc);
    if (!p_ai || !p_ads || !p_ad || !p_pc) {
        __atomic_store_n(&d->worker_state, RAWV_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    for (u32 i = 0u; i < 16u; ++i) attr[i] = 0ULL;
    u64 tid = 0ULL;
    int rc = -1;
    if (p_ai(attr) == 0) {
        (void)p_ads(attr, 1);
        if (p_ass) (void)p_ass(attr, 131072ULL);
        u64 self_blk = ((u64)&H);
        void *(*fn)(void *) = (void *(*)(void *))(self_blk + (u64)H.e_worker);
        rc = p_pc(&tid, attr, fn, (void *)0);
        (void)p_ad(attr);
    }
    if (rc == 0) d->worker_spawns++;
    else __atomic_store_n(&d->worker_state, RAWV_WORKER_STOPPED, __ATOMIC_RELEASE);
}

__attribute__((noinline))
static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct rawv_data *d = DATA();
    if (!dlsym_ready()) return 0u;

    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[RAWV_NLABELS];
    for (u32 i = 0u; i < RAWV_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + RAWV_LABELS[i].va_a);
        if (!(cur_a == RAWV_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (RAWV_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + RAWV_LABELS[i].va_b);
            if (!(cur_b == RAWV_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, RAWV_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = rv_sc(RV_NR_OPENAT, RV_AT_FDCWD, (i64)(u64)s_pm, 2L, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < RAWV_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (rv_sc(RV_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + RAWV_LABELS[i].va_a), 0, 0) != 4) { code = 5u; break; }
        if (RAWV_LABELS[i].va_b) {
            if (rv_sc(RV_NR_PWRITE64, fd, (i64)(u64)&v, 4L, (i64)(H.base + RAWV_LABELS[i].va_b), 0, 0) != 4) { code = 5u; break; }
        }
    }
    (void)rv_sc(RV_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct rawv_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = label_init_once();
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}

__attribute__((section(".text.1avail"), used, noinline))
u32 rawv_avail(void) {
    ensure_labels();
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* STRICTLY LOCK-FREE: 0 svc, 0 bl, 0 blr! */
__attribute__((section(".text.2get"), used, noinline))
u32 rawv_get(void) {
    volatile struct rawv_data *d = DATA();
    d->gets = d->gets + 1u;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= RAWV_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->ui_mode, __ATOMIC_ACQUIRE);
    return (m < RAWV_NROWS) ? m : 0u;
}

__attribute__((section(".text.3set"), used, noinline))
u32 rawv_set(u32 raw_val) {
    volatile struct rawv_data *d = DATA();
    if (raw_val < RAWV_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

__attribute__((section(".text.4commit"), used, noinline))
u32 rawv_commit(u32 alias) {
    static const char s_off[]       = "RAWV \xc2\xb7 OFF";
    static const char s_probe_arm[] = "RAWV \xc2\xb7 PROBE ARMED (1F)";

    volatile struct rawv_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = rawv_alias_to_row((int)alias);
    if (idx >= RAWV_NROWS && st >= 1u && st <= RAWV_NROWS) idx = st - 1u;
    if (idx >= RAWV_NROWS) return 0u;

    d->commits++;
    d->last = (u32)RAWV_ALIASES[idx];
    __atomic_store_n(&d->ui_mode, idx, __ATOMIC_SEQ_CST);

    if (idx == RAWV_ROW_PROBE_REPORT) {
        char msg[48];
        (void)rawv_format_probe_toast(d, msg);
        rawv_emit_toast(msg, UX_PRIO_ACTION, d->probe_ok ? UX_ACCENT_TEAL : UX_ACCENT_GOLD, 2600u);
        notify_leaf_sid();
        return 1u;
    }

    d->err = RAWV_ERR_OK;
    __atomic_store_n(&d->req_mode, idx, __ATOMIC_SEQ_CST);

    if (idx == RAWV_MODE_OFF) {
        /* Only disarm synchronously on UI thread if worker is stopped; active worker disarms on its own thread! */
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == RAWV_WORKER_STOPPED &&
            __atomic_load_n(&d->cp_armed, __ATOMIC_ACQUIRE) != 0u) {
            struct rawv_cp_mbox zmb;
            rawv_zero(&zmb, sizeof(zmb));
            (void)rawv_cp_mbox_io(d, 3, &zmb);
        }
        rawv_emit_toast(s_off, UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
    } else {
        if (idx == RAWV_MODE_PROBE_1F) {
            rawv_emit_toast(s_probe_arm, UX_PRIO_ACTION, UX_ACCENT_GOLD, 2000u);
        }
        rawv_ensure_worker(d);
    }
    notify_leaf_sid();
    return 1u;
}

__attribute__((section(".text.5cond"), used, noinline))
u32 rawv_cond(void) {
    ensure_labels();
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Level 38 Put-Back Cleanup Hook (invoked at hdr+0x34 by reclaim_pb_loader.c BEFORE unhooking!) */
__attribute__((section(".text.7putback"), used, noinline))
void rawv_putback(void) {
    volatile struct rawv_data *d = DATA();
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->req_mode, RAWV_MODE_OFF, __ATOMIC_SEQ_CST);
    u32 was_spawned = d->worker_spawns;
    for (u32 t = 0u; t < 100u; ++t) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == RAWV_WORKER_STOPPED) break;
        rv_sleep_ms(5u);
    }
    if (was_spawned) {
        rv_sleep_ms(20u);
    }
    if (__atomic_load_n(&d->cp_armed, __ATOMIC_ACQUIRE) != 0u) {
        struct rawv_cp_mbox zmb;
        rawv_zero(&zmb, sizeof(zmb));
        (void)rawv_cp_mbox_io(d, 3, &zmb);
    }
}

#endif /* !HOST_TEST */
