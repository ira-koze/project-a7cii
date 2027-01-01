/*
 * step_crop_block.c — Wave 50C RX1R III / Leica Q3 Digital Teleconverter (`1.0x / 1.4x / 2.0x`)
 *                     Freestanding PIC AArch64 Runtime Block (`step_crop_c2_v1`, Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Strictly compiled with `-mgeneral-regs-only -mcpu=cortex_a53-fp_armv8-neon -mno-implicit-float`
 * (0 FP/SIMD registers, 0 ADRP, 0 ARMv8.1 LSE, 0 R_AARCH64_ABS64, 0 NVRAM, 0 NAND, 0 B RX cave!).
 *
 * Features:
 *   - Native Ver. 2.01 Donor Leaf 0x059F91D0 (`didx=0x00B1`, `Step Crop Shooting`, 3 native rows 636..638)
 *     in `MENU > Shooting > Image Quality/Rec` (Container 0x05A9EB08) — 0 RB-tree edits, 0 Cinema Lab edits!
 *   - Dynamic RW `libObj.so` `ops[+0x20]`/`ops[+0xC8]` chaining ONLY while active (CAS-restored after
 *     2-FB clean wipe on Off & L38 Put-Back) + exported 6-arg `hdr.e_hook` @ `+0x34`!
 *   - Live Leica-Q3/RX1R-III semi-transparent outer surround + 1 px white/gold center crop frameline
 *     strictly inside safe zone `y=42..431` (0 px bottom-bar overlap, 0 ms Playback/Menu preemption,
 *     yields cleanly when `xpan_stills` is active).
 *   - Live Ver. 2.01 focal length telemetry (`0x028805A8 -> 0x07EAF728`, 0.1 mm -> mm) driving `NATV`
 *     corner pill (`NATV_SRC=64u`: `"1.4X * 49MM"` / `"2.0X * 70MM"`) and `UXMB` toasts.
 *   - Streaming 100% lossless MCU-aligned center-cropped JPEG export via `libInfraFsys.so` (`<= 2` FDs,
 *     0 NAND, 0 original modification) atomically saved to `<SD>:/DCIM/104CROP/CROP_xxxx.JPG` with
 *     updated EXIF TIFF II/MM (`0x0100/0x0101/0xA002/0xA003/0xA405`).
 */
#include "step_crop_core.h"

typedef sc_u8  u8;
typedef sc_u16 u16;
typedef sc_u32 u32;
typedef sc_i32 i32;
typedef sc_u64 u64;
typedef sc_i64 i64;

struct scrp_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "step_crop_pool.h"
#else
#ifndef SCRP_NLABELS
#define SCRP_NLABELS 5u
static const u32 SCRP_ALIASES[SCRP_NROWS] = { 636u, 637u, 638u };
#endif
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*gperm_finish_t)(void);
typedef u32   (*is_dirty_t)(void);
typedef void  (*preswap_t)(void);
typedef void  (*drain_wgt_t)(void *gfxeng);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

/* Ver. 2.01 libInfraFsys.so ABI (disassembled @ 0x31cb4..0x38c28) */
typedef u32   (*fsys_get_mount_drives_t)(void);
typedef int   (*fsys_get_drive_letter_t)(const char *dev);
typedef int   (*fsys_find_first_t)(const char *pattern, u8 attrib, void *ctx);
typedef int   (*fsys_find_next_t)(void *ctx);
typedef int   (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*fsys_close_t)(void *hdl);
typedef int   (*fsys_read_t)(void *hdl, void *buf, int size);
typedef int   (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*fsys_seek_t)(void *hdl, i64 offset, int whence, u64 *out_pos);
typedef int   (*fsys_flush_t)(void *hdl);
typedef int   (*fsys_flush_vol_t)(char drv);
typedef int   (*fsys_mkdir_t)(const char *path);
typedef int   (*fsys_rename_t)(const char *oldp, const char *newp);
typedef int   (*fsys_remove_t)(const char *path);

#define SC_AT_FDCWD       (-100L)
#define SC_NR_MKDIRAT     34L
#define SC_NR_UNLINKAT    35L
#define SC_NR_RENAMEAT    38L
#define SC_NR_OPENAT      56L
#define SC_NR_CLOSE       57L
#define SC_NR_GETDENTS64  61L
#define SC_NR_LSEEK       62L
#define SC_NR_READ        63L
#define SC_NR_WRITE       64L
#define SC_NR_PWRITE64    68L
#define SC_NR_FSYNC       82L
#define SC_NR_NANOSLEEP   101L
#define SC_NR_CLOCK_GETTIME 113L
#define SC_NR_SETSCHED    119L
#define SC_NR_MUNMAP      215L
#define SC_NR_MMAP        222L

#define SC_O_RDONLY       0x0000L
#define SC_O_WRONLY       0x0001L
#define SC_O_RDWR         0x0002L
#define SC_O_CREAT        0x0040L
#define SC_O_TRUNC        0x0200L
#define SC_O_DIRECTORY    0x4000L
#define SC_O_WR_NEW       (SC_O_WRONLY | SC_O_CREAT | SC_O_TRUNC)

_Static_assert(SC_O_DIRECTORY == SCRP_AARCH64_O_DIRECTORY, "AArch64 O_DIRECTORY must be 0x4000");

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct scrp_hdr H = {
    SCRP_MAGIC, SCRP_VERSION,
    0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct scrp_data *)H.data)
#define DSB_SY()             __asm__ volatile("dsb sy" ::: "memory")

static inline i64 sc_sys(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void scrp_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)sc_sys(SC_NR_NANOSLEEP, (i64)&ts, 0, 0, 0, 0, 0);
}

static u64 scrp_mono_ms(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (sc_sys(SC_NR_CLOCK_GETTIME, 1 /* CLOCK_MONOTONIC */, (i64)&ts, 0, 0, 0, 0) != 0) return 0ULL;
    return (u64)ts.sec * 1000ULL + (u64)(ts.nsec / 1000000L);
}
#else
extern struct scrp_data g_host_scrp_data;
#define DATA()    (&g_host_scrp_data)
#define DSB_SY()  do {} while (0)

extern u32   host_scrp_sysmode(void);
extern u32   host_scrp_top_sid(void);
extern u32   host_scrp_rec_status(void);
extern u32   host_scrp_still_stat(void);
extern u32   host_scrp_focal_x10(void);
extern u32   host_scrp_xpan_active(void);
extern void  host_scrp_sleep_ms(u32 ms);
extern u64   host_scrp_mono_ms(void);
extern u32   host_scrp_c2_held(void);
extern u32   host_scrp_natv_card_open(void);
extern u32   host_scrp_label_make(void);
extern void  host_scrp_request_redraw(void);
extern int   host_scrp_spawn_worker(void *(*fn)(void *));
extern void *host_scrp_alloc_scratch(void);
extern void  host_scrp_free_scratch(void *p);
extern void  host_scrp_emit_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg);
extern void  host_scrp_clear_pill(void);
extern int   host_scrp_ops_attach(volatile struct scrp_data *d);
extern void  host_scrp_ops_detach(volatile struct scrp_data *d);
extern u32   host_scrp_prev_is_dirty(void);
extern void  host_scrp_prev_preswap(void);
extern u32   host_scrp_gfxeng_has_partial(void);
extern void  host_scrp_gfxeng_prepare_full(u32 prev_dirty);
extern u32   host_scrp_gfxeng_was_full_clear(void);
extern int   host_scrp_get_offbitmap(void **virt, u32 *w, u32 *h, u32 *rowpx, u32 *fmt);
extern int   host_scrp_poll_and_crop(volatile struct scrp_data *d, u32 mode);

static void scrp_sleep_ms(u32 ms) { host_scrp_sleep_ms(ms); }
static u64  scrp_mono_ms(void)    { return host_scrp_mono_ms(); }
#endif

/* =========================================================================
 * 1. Atomic FD Cap Tracker (Strictly <= 3 Simultaneous Open Handles!)
 * ========================================================================= */

static inline int scrp_fd_acquire(volatile struct scrp_data *d) {
    u32 cur = __atomic_load_n(&d->open_fds, __ATOMIC_ACQUIRE);
    for (;;) {
        if (cur >= SCRP_MAX_OPEN_FDS) {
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

static inline void scrp_fd_release(volatile struct scrp_data *d) {
    u32 cur = __atomic_load_n(&d->open_fds, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->open_fds, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

/* =========================================================================
 * 2. Ver. 2.01 Platform Inspection, Focal-Length Telemetry & Peer Yield
 * ========================================================================= */

#ifndef HOST_TEST
__attribute__((noinline))
static int scrp_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *scrp_safe_dlsym(const char *sym) {
    if (!scrp_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static u64 resolve_libobj_base(volatile struct scrp_data *d) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb >= 0x10000ULL) return lb;
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    u64 a = (u64)scrp_safe_dlsym(s_inst);
    if (a < LIBOBJ_INST + 0x10000ULL) return 0ULL;
    lb = a - LIBOBJ_INST;
    if ((lb & 0xFFFULL) != 0ULL) return 0ULL;
    if (!scrp_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u)) return 0ULL;
    __atomic_store_n(&d->libobj_base, lb, __ATOMIC_RELEASE);
    return lb;
}

static u64 resolve_valid_gfxeng(volatile struct scrp_data *d) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb < 0x10000ULL) return 0ULL;
    if (!scrp_prologue_ok(lb, LIBOBJ_GFXENG_INST, G_GFXENG_INST, 4u)) return 0ULL;
    if (!scrp_prologue_ok(lb, LIBOBJ_DRAIN_WGT, G_DRAIN_WGT, 8u)) return 0ULL;
    u64 gx = *(const volatile u64 *)(lb + LIBOBJ_GFXENG_PTR);
    return (gx >= 0x10000ULL) ? gx : 0ULL;
}
#endif

static u32 read_sysmode(void) {
#ifndef HOST_TEST
    if (!scrp_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
#else
    return host_scrp_sysmode();
#endif
}

static u32 read_top_sid(void) {
#ifndef HOST_TEST
    if (!scrp_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !scrp_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return scrp_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
#else
    return host_scrp_top_sid();
#endif
}

static u32 read_rec_status(void) {
#ifndef HOST_TEST
    /* Ver. 2.01: rec_status_master 0/4=Standby (1..3=REC); rec_status_procam 0/3/4=Standby (1..2=REC)! */
    if (scrp_prologue_ok(H.base, APPFW_REC_STATUS_MASTER, G_REC_STATUS_MASTER, 5u)) {
        u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_MASTER_OFF);
        if (st >= 1u && st <= 3u) return st;
    }
    if (scrp_prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
        if (st == 1u || st == 2u) return st;
    }
    return 0u;
#else
    return host_scrp_rec_status();
#endif
}

static u32 read_still_stat(void) {
#ifndef HOST_TEST
    if (!scrp_prologue_ok(H.base, APPFW_GETTER_STILL_STAT, G_STILL_STAT, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_STILL_STAT_OFF);
#else
    return host_scrp_still_stat();
#endif
}

static u32 read_live_focal_mm(void) {
#ifndef HOST_TEST
    if (!scrp_prologue_ok(H.base, APPFW_GETTER_FOCAL, G_FOCAL, 5u)) return 0u;
    u32 raw_x10 = *(const volatile u32 *)(H.base + APPFW_FOCAL_OFF);
    return scrp_normalize_focal_x10(raw_x10);
#else
    return scrp_normalize_focal_x10(host_scrp_focal_x10());
#endif
}

/* Lock-free probe of stills_fx_c2_v1 (leaf 0x05A657A8, magic 'STFX'):
 * when loaded, stills_fx calls step_crop_gallery_op() directly inside mpr::RecordStill so
 * cropped shots land directly in Sony's native Playback Gallery with ZERO 150 ms SD polling! */
static u32 probe_peer_stills_fx_loaded(void) {
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0u;
    u64 av = *(const volatile u64 *)(H.base + SCRP_STFX_LEAF_VA + 0xA8ULL);
    if (av < 0x10040ULL || ((av - 0x40ULL) & 0xFFFULL) != 0ULL) return 0u;
    u64 blk = av - 0x40ULL;
    return (*(const volatile u32 *)blk == SCRP_STFX_MAGIC) ? 1u : 0u;
#else
    return 0u;
#endif
}

/* Lock-free probe of xpan_stills_c2_v1 (leaf 0x05A31D60, magic 'XPAN'):
 * yields cleanly whenever XPAN 65:24 / 2.35:1 / custom crop is active! */
static u32 probe_peer_xpan_active(void) {
#ifndef HOST_TEST
    if (H.base < 0x10000ULL) return 0u;
    u64 av = *(const volatile u64 *)(H.base + SCRP_XPAN_LEAF_VA + 0xA8ULL);
    if (av < 0x10040ULL || (av >= H.base && av < H.base + 0x08000000ULL)) return 0u;
    u64 blk = av & ~0xFFFULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != SCRP_XPAN_MAGIC || h32[1] != 1u || h64[1] != H.base) return 0u;
    if (blk + (u64)h32[6] != av) return 0u;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return 0u;
    u32 xm = __atomic_load_n((const volatile u32 *)(dp + SCRP_XPAN_MODE_OFF), __ATOMIC_ACQUIRE);
    u32 xr = __atomic_load_n((const volatile u32 *)(dp + SCRP_XPAN_CROP_RATIO_OFF), __ATOMIC_ACQUIRE);
    return (xm != 0u || xr != 0u) ? 1u : 0u;
#else
    return host_scrp_xpan_active();
#endif
}

/* =========================================================================
 * 3. Redraw Wakeup, UXMB Toast & NATV Corner Pill (`SCRP_NATV_SRC_ID = 64u`)
 * ========================================================================= */

static void request_appfw_redraw(void) {
    volatile struct scrp_data *d = DATA();
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (gx) __atomic_store_n((volatile u8 *)(gx + 0x32aULL), 0u, __ATOMIC_RELEASE);
    if (!scrp_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
#else
    host_scrp_request_redraw();
    d->wakeup_calls++;
#endif
}

static void scrp_emit_toast(u32 prio, u32 accent, const char *msg) {
#ifndef HOST_TEST
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, SCRP_UX_SRC_ID, prio, accent,
                            SCRP_TOAST_MS,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
#else
    host_scrp_emit_toast(prio, accent, SCRP_TOAST_MS, msg);
#endif
}

/* Native Leica/RX1R minimal HUD: NEVER publish bulky permanent NATV corner pills; clear slot for hygiene! */
static void scrp_clear_natv_pill(volatile struct scrp_data *d) {
    d->natv_present = 0u;
#ifndef HOST_TEST
    volatile struct natv_bus *bus = natv_discover_bus(H.base);
    if (!bus) return;
    (void)natv_clear_pill(bus, SCRP_NATV_SRC_ID);
#else
    host_scrp_clear_pill();
#endif
}

static u32 scrp_natv_card_open(void) {
#ifndef HOST_TEST
    volatile struct natv_bus *bus = natv_discover_bus(H.base);
    if (!bus) return 0u;
    return (__atomic_load_n(&bus->card.seq, __ATOMIC_ACQUIRE) != 0u) ? 1u : 0u;
#else
    return host_scrp_natv_card_open();
#endif
}

/* Read-only lock-free InfraInput C2/Delete poll (0 writes, 0 exclusive grab) */
static u32 scrp_read_c2_held(volatile struct scrp_data *d) {
#ifndef HOST_TEST
    u64 lb = resolve_libobj_base(d);
    if (lb < 0x10000ULL) return 0u;
    if (!scrp_prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) ||
        !scrp_prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) ||
        !scrp_prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) {
        return 0u;
    }
    u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
    if (inst < 0x10000ULL) return 0u;
    u64 cfg_tbl   = *(const volatile u64 *)(inst + 0x20ULL);
    u32 n_keys    = *(const volatile u32 *)(inst + 0x2CULL);
    u64 cache_tbl = *(const volatile u64 *)(inst + 0x38ULL);
    return (scrp_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, SCRP_PHY_KEY_DELETE) ||
            scrp_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, SCRP_PHY_KEY_CUSTOM2)) ? 1u : 0u;
#else
    (void)d;
    return host_scrp_c2_held();
#endif
}

/* =========================================================================
 * 4. Runtime Label Seeder (`mktext` for Container + Leaf + 3 Native Rows)
 * ========================================================================= */

#ifndef HOST_TEST
__attribute__((noinline))
static u32 label_make(void) {
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct scrp_data *d = DATA();
    u64 lb = resolve_libobj_base(d);
    if (lb < 0x10000ULL) return 2u;
    if (!scrp_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = (impl >= 0x10000ULL) ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (table < 0x10000ULL) return 3u;

    for (u32 k = 0u; k < SCRP_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + SCRP_LABELS[k].va_a);
        if (!(va == SCRP_LABELS[k].exp_a || (va >> 24u) == 1u)) return 4u;
        if (SCRP_LABELS[k].va_b) {
            u32 vb = *(const volatile u32 *)(H.base + SCRP_LABELS[k].va_b);
            if (!(vb == SCRP_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
        }
    }

    i64 fd = sc_sys(SC_NR_OPENAT, SC_AT_FDCWD, (i64)s_pm, SC_O_RDWR, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 k = 0u; k < SCRP_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, SCRP_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 1u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc_sys(SC_NR_PWRITE64, fd, (i64)&v, 4, (i64)(H.base + SCRP_LABELS[k].va_a), 0, 0) != 4) code = 5u;
        if (code == 1u && SCRP_LABELS[k].va_b) {
            if (sc_sys(SC_NR_PWRITE64, fd, (i64)&v, 4, (i64)(H.base + SCRP_LABELS[k].va_b), 0, 0) != 4) code = 5u;
        }
    }
    (void)sc_sys(SC_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return code;
}
#else
static u32 label_make(void) { return host_scrp_label_make(); }
#endif

static void ensure_labels(void) {
    volatile struct scrp_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (__atomic_compare_exchange_n(&d->label, &exp, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 res = label_make();
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * 5. Dynamic RW `libObj.so` `ops[+0x20]` & `ops[+0xC8]` Hook Chaining
 *    - 0 static libObj patches -> 0 collisions with xpan_stills / scope_osd / split_lut!
 *    - Attached ONLY while mode != Off; CAS-restored cleanly on Off (post-wipe) & L38 Put-Back!
 * ========================================================================= */

static int scrp_ops_attach(volatile struct scrp_data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) != 0u) return 1;
#ifndef HOST_TEST
    u64 lb = resolve_libobj_base(d);
    if (lb < 0x10000ULL) return 0;
    if (!scrp_prologue_ok(lb, LIBOBJ_GPERM_FINISH, G_GPERM, 4u)) return 0;
    if (!scrp_prologue_ok(lb, LIBOBJ_GFXENG_INST, G_GFXENG_INST, 4u)) return 0;
    if (!scrp_prologue_ok(lb, LIBOBJ_DRAIN_WGT, G_DRAIN_WGT, 8u)) return 0;
    if (H.e_is_dirty == 0u || H.e_preswap == 0u) return 0;
    u64 ops = *(const volatile u64 *)(lb + LIBOBJ_OPS_PTR);
    if (ops < 0x10000ULL) return 0;

    u64 our_dirty   = (u64)&H + (u64)H.e_is_dirty;
    u64 our_preswap = (u64)&H + (u64)H.e_preswap;
    volatile u64 *slot_dirty   = (volatile u64 *)(ops + 0x20ULL);
    volatile u64 *slot_preswap = (volatile u64 *)(ops + 0xC8ULL);

    u64 cur_d = __atomic_load_n(slot_dirty, __ATOMIC_ACQUIRE);
    u64 cur_p = __atomic_load_n(slot_preswap, __ATOMIC_ACQUIRE);
    if (cur_d < 0x10000ULL || cur_p < 0x10000ULL) return 0;

    if (cur_d != our_dirty) {
        __atomic_store_n(&d->prev_is_dirty, cur_d, __ATOMIC_RELEASE);
        if (!__atomic_compare_exchange_n(slot_dirty, &cur_d, our_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return 0;
        }
    }
    if (cur_p != our_preswap) {
        __atomic_store_n(&d->prev_preswap, cur_p, __ATOMIC_RELEASE);
        if (!__atomic_compare_exchange_n(slot_preswap, &cur_p, our_preswap, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            u64 tmp = our_dirty;
            (void)__atomic_compare_exchange_n(slot_dirty, &tmp, d->prev_is_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
            return 0;
        }
    }
    d->ops_ptr = ops;
    __atomic_store_n(&d->ops_hooked, 1u, __ATOMIC_RELEASE);
    return 1;
#else
    return host_scrp_ops_attach(d);
#endif
}

static void scrp_ops_detach(volatile struct scrp_data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) == 0u) return;
#ifndef HOST_TEST
    u64 ops = d->ops_ptr;
    if (ops >= 0x10000ULL) {
        u64 our_dirty   = (u64)&H + (u64)H.e_is_dirty;
        u64 our_preswap = (u64)&H + (u64)H.e_preswap;
        volatile u64 *slot_dirty   = (volatile u64 *)(ops + 0x20ULL);
        volatile u64 *slot_preswap = (volatile u64 *)(ops + 0xC8ULL);
        int ok_p = 0, ok_d = 0;
        if (d->prev_preswap >= 0x10000ULL) {
            u64 exp = our_preswap;
            ok_p = __atomic_compare_exchange_n(slot_preswap, &exp, d->prev_preswap, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        }
        if (d->prev_is_dirty >= 0x10000ULL) {
            u64 exp = our_dirty;
            ok_d = __atomic_compare_exchange_n(slot_dirty, &exp, d->prev_is_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
        }
        if (ok_p && ok_d) {
            __atomic_store_n(&d->ops_hooked, 0u, __ATOMIC_RELEASE);
        }
    } else {
        __atomic_store_n(&d->ops_hooked, 0u, __ATOMIC_RELEASE);
    }
#else
    host_scrp_ops_detach(d);
#endif
}

/* =========================================================================
 * 6. Lazy Anonymous Scratch (~640 KB; mmap_live == 0 whenever idle / Off / L38!)
 * ========================================================================= */

static struct scrp_scratch *scrp_alloc_scratch(volatile struct scrp_data *d) {
#ifndef HOST_TEST
    i64 m = sc_sys(SC_NR_MMAP, 0, (i64)SCRP_SCRATCH_MMAP_BYTES,
                   3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANONYMOUS */, -1, 0);
    if ((m & 0xFFFLL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL || m == 0L) return (struct scrp_scratch *)0;
    struct scrp_scratch *sc = (struct scrp_scratch *)m;
#else
    struct scrp_scratch *sc = (struct scrp_scratch *)host_scrp_alloc_scratch();
    if (!sc) return (struct scrp_scratch *)0;
#endif
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);
    return sc;
}

static void scrp_free_scratch(volatile struct scrp_data *d, struct scrp_scratch *sc) {
    if (!sc) return;
    __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
#ifndef HOST_TEST
    (void)sc_sys(SC_NR_MUNMAP, (i64)sc, (i64)SCRP_SCRATCH_MMAP_BYTES, 0, 0, 0, 0);
#else
    host_scrp_free_scratch(sc);
#endif
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

/* =========================================================================
 * 7. Zero-NAND libInfraFsys.so SD Card Watcher & Atomic 104CROP/CROP_xxxx Export
 * ========================================================================= */

#ifndef HOST_TEST
static u64 scrp_fsys_plt_fb(u64 plt_off, u64 got_off) {
    int rdy = (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
    return (u64)fsys_cmn_plt_fallback(H.base, rdy, plt_off, got_off);
}

__attribute__((noinline))
static u32 scrp_ensure_fsys(volatile struct scrp_data *d) {
    if (d->fsys_resolved) return d->fsys_avail;
    d->fsys_resolved = 1u;
    d->fsys_avail    = 0u;
    if (H.base < 0x10000ULL) return 0u;

    dlsym_t dl = (dlsym_t)0;
    if (scrp_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u) &&
        *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    }

    static const char s_gmd[] = "Fsys_GetMountDrives";
    static const char s_gdl[] = "Fsys_GetDriveLetter";
    static const char s_ff[]  = "Fsys_FindFirst";
    static const char s_fn[]  = "Fsys_FindNext";
    static const char s_op[]  = "Fsys_Open";
    static const char s_cl[]  = "Fsys_Close";
    static const char s_rd[]  = "Fsys_Read";
    static const char s_wr[]  = "Fsys_Write";
    static const char s_sk[]  = "Fsys_Seek";
    static const char s_fl[]  = "Fsys_Flush";
    static const char s_fv[]  = "Fsys_FlushVolume";
    static const char s_mk[]  = "Fsys_Mkdir";
    static const char s_rn[]  = "Fsys_Rename";
    static const char s_rm[]  = "Fsys_Remove";

    d->fn_fsys_get_mount_drives = dl ? (u64)dl((void *)0, s_gmd) : 0ULL;
    d->fn_fsys_get_drive_letter = dl ? (u64)dl((void *)0, s_gdl) : 0ULL;
    d->fn_fsys_find_first       = dl ? (u64)dl((void *)0, s_ff)  : 0ULL;
    d->fn_fsys_find_next        = dl ? (u64)dl((void *)0, s_fn)  : 0ULL;
    d->fn_fsys_open             = dl ? (u64)dl((void *)0, s_op)  : 0ULL;
    d->fn_fsys_close            = dl ? (u64)dl((void *)0, s_cl)  : 0ULL;
    d->fn_fsys_read             = dl ? (u64)dl((void *)0, s_rd)  : 0ULL;
    d->fn_fsys_write            = dl ? (u64)dl((void *)0, s_wr)  : 0ULL;
    d->fn_fsys_seek             = dl ? (u64)dl((void *)0, s_sk)  : 0ULL;
    d->fn_fsys_flush            = dl ? (u64)dl((void *)0, s_fl)  : 0ULL;
    d->fn_fsys_flush_vol        = dl ? (u64)dl((void *)0, s_fv)  : 0ULL;
    d->fn_fsys_mkdir            = dl ? (u64)dl((void *)0, s_mk)  : 0ULL;
    d->fn_fsys_rename           = dl ? (u64)dl((void *)0, s_rn)  : 0ULL;
    d->fn_fsys_remove           = dl ? (u64)dl((void *)0, s_rm)  : 0ULL;

    if (d->fn_fsys_get_drive_letter < 0x10000ULL) d->fn_fsys_get_drive_letter = scrp_fsys_plt_fb(FSYS_V201_PLT_GET_DRV,    FSYS_V201_GOT_GET_DRV);
    if (d->fn_fsys_find_first       < 0x10000ULL) d->fn_fsys_find_first       = scrp_fsys_plt_fb(FSYS_V201_PLT_FIND_FIRST, FSYS_V201_GOT_FIND_FIRST);
    if (d->fn_fsys_find_next        < 0x10000ULL) d->fn_fsys_find_next        = scrp_fsys_plt_fb(FSYS_V201_PLT_FIND_NEXT,  FSYS_V201_GOT_FIND_NEXT);
    if (d->fn_fsys_open             < 0x10000ULL) d->fn_fsys_open             = scrp_fsys_plt_fb(FSYS_V201_PLT_OPEN,       FSYS_V201_GOT_OPEN);
    if (d->fn_fsys_close            < 0x10000ULL) d->fn_fsys_close            = scrp_fsys_plt_fb(FSYS_V201_PLT_CLOSE,      FSYS_V201_GOT_CLOSE);
    if (d->fn_fsys_read             < 0x10000ULL) d->fn_fsys_read             = scrp_fsys_plt_fb(FSYS_V201_PLT_READ,       FSYS_V201_GOT_READ);
    if (d->fn_fsys_write            < 0x10000ULL) d->fn_fsys_write            = scrp_fsys_plt_fb(FSYS_V201_PLT_WRITE,      FSYS_V201_GOT_WRITE);
    if (d->fn_fsys_seek             < 0x10000ULL) d->fn_fsys_seek             = scrp_fsys_plt_fb(FSYS_V201_PLT_SEEK,       FSYS_V201_GOT_SEEK);
    if (d->fn_fsys_mkdir            < 0x10000ULL) d->fn_fsys_mkdir            = scrp_fsys_plt_fb(FSYS_V201_PLT_MKDIR,      FSYS_V201_GOT_MKDIR);
    if (d->fn_fsys_rename           < 0x10000ULL) d->fn_fsys_rename           = scrp_fsys_plt_fb(FSYS_V201_PLT_RENAME,     FSYS_V201_GOT_RENAME);
    if (d->fn_fsys_remove           < 0x10000ULL) d->fn_fsys_remove           = scrp_fsys_plt_fb(FSYS_V201_PLT_REMOVE,     FSYS_V201_GOT_REMOVE);

    if (d->fn_fsys_get_drive_letter >= 0x10000ULL &&
        d->fn_fsys_find_first       >= 0x10000ULL &&
        d->fn_fsys_find_next        >= 0x10000ULL &&
        d->fn_fsys_open             >= 0x10000ULL &&
        d->fn_fsys_close            >= 0x10000ULL &&
        d->fn_fsys_read             >= 0x10000ULL &&
        d->fn_fsys_write            >= 0x10000ULL &&
        d->fn_fsys_seek             >= 0x10000ULL &&
        d->fn_fsys_mkdir            >= 0x10000ULL &&
        d->fn_fsys_rename           >= 0x10000ULL &&
        d->fn_fsys_remove           >= 0x10000ULL) {
        d->fsys_avail = 1u;
    }
    return d->fsys_avail;
}

typedef struct {
    u32   is_fsys;
    u32   is_open;
    i64   fd;
    void *hdl;
} scrp_file_t;

static int scrp_file_open_ro(volatile struct scrp_data *d, u32 is_fsys, const char *path, scrp_file_t *out) {
    out->is_fsys = is_fsys; out->is_open = 0u; out->fd = -1; out->hdl = (void *)0;
    if (!scrp_fd_acquire(d)) return 0;
    if (is_fsys) {
        void *h = (void *)0;
        if (((fsys_open_t)d->fn_fsys_open)(path, &h, FSYS_CMN_O_RDONLY) != 0 || !h) {
            scrp_fd_release(d); return 0;
        }
        out->hdl = h; out->is_open = 1u; return 1;
    }
    i64 fd = sc_sys(SC_NR_OPENAT, SC_AT_FDCWD, (i64)path, SC_O_RDONLY, 0, 0, 0);
    if (fd < 0) { scrp_fd_release(d); return 0; }
    out->fd = fd; out->is_open = 1u; return 1;
}

static int scrp_file_open_wr_new(volatile struct scrp_data *d, u32 is_fsys, const char *path, scrp_file_t *out) {
    out->is_fsys = is_fsys; out->is_open = 0u; out->fd = -1; out->hdl = (void *)0;
    if (!scrp_fd_acquire(d)) return 0;
    if (is_fsys) {
        void *h = (void *)0;
        if (((fsys_open_t)d->fn_fsys_open)(path, &h, FSYS_CMN_O_WR_NEW) != 0 || !h) {
            scrp_fd_release(d); return 0;
        }
        out->hdl = h; out->is_open = 1u; return 1;
    }
    i64 fd = sc_sys(SC_NR_OPENAT, SC_AT_FDCWD, (i64)path, SC_O_WR_NEW, 0644, 0, 0);
    if (fd < 0) { scrp_fd_release(d); return 0; }
    out->fd = fd; out->is_open = 1u; return 1;
}

static void scrp_file_close(volatile struct scrp_data *d, scrp_file_t *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) {
        if (f->hdl) (void)((fsys_close_t)d->fn_fsys_close)(f->hdl);
        f->hdl = (void *)0;
    } else {
        if (f->fd >= 0) (void)sc_sys(SC_NR_CLOSE, f->fd, 0, 0, 0, 0, 0);
        f->fd = -1;
    }
    f->is_open = 0u;
    scrp_fd_release(d);
}

static i64 scrp_file_size(volatile struct scrp_data *d, scrp_file_t *f) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        return (((fsys_seek_t)d->fn_fsys_seek)(f->hdl, 0, 2 /* SEEK_END */, &pos) == 0) ? (i64)pos : -1;
    }
    return sc_sys(SC_NR_LSEEK, f->fd, 0, 2, 0, 0, 0);
}

static int scrp_file_flush(volatile struct scrp_data *d, scrp_file_t *f) {
    if (!f || !f->is_open) return 0;
    if (f->is_fsys) return (d->fn_fsys_flush >= 0x10000ULL) ? ((((fsys_flush_t)d->fn_fsys_flush)(f->hdl) == 0) ? 1 : 0) : 1;
    return (sc_sys(SC_NR_FSYNC, f->fd, 0, 0, 0, 0, 0) >= 0) ? 1 : 0;
}

static void scrp_path_unlink(volatile struct scrp_data *d, u32 is_fsys, const char *path) {
    if (is_fsys) (void)((fsys_remove_t)d->fn_fsys_remove)(path);
    else (void)sc_sys(SC_NR_UNLINKAT, SC_AT_FDCWD, (i64)path, 0, 0, 0, 0);
}

static i64 scrp_posix_open_dir(volatile struct scrp_data *d, const char *path) {
    if (!scrp_fd_acquire(d)) return -24;
    i64 fd = sc_sys(SC_NR_OPENAT, SC_AT_FDCWD, (i64)path, SC_O_RDONLY | SC_O_DIRECTORY, 0, 0, 0);
    if (fd < 0) scrp_fd_release(d);
    return fd;
}

static void scrp_posix_close_dir(volatile struct scrp_data *d, i64 fd) {
    if (fd >= 0) {
        (void)sc_sys(SC_NR_CLOSE, fd, 0, 0, 0, 0, 0);
        scrp_fd_release(d);
    }
}

struct sc_dirent64 { u64 d_ino; i64 d_off; u16 d_reclen; u8 d_type; char d_name[1]; };

static int scrp_should_yield_io(volatile struct scrp_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 1;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode != (u32)SCRP_MODE_14X && mode != (u32)SCRP_MODE_20X) return 1;
    u32 sm = read_sysmode();
    d->last_sm = sm;
    if (sm == 4u) {
        __atomic_add_fetch(&d->playback_yields, 1u, __ATOMIC_RELAXED);
        return 1;
    }
    if (read_rec_status() != 0u || read_still_stat() != 0u) return 1;
    return 0;
}

struct scrp_io_ctx {
    volatile struct scrp_data *d;
    scrp_file_t *fin;
    scrp_file_t *fout;
};

static i64 scrp_stream_read_cb(void *vctx, u8 *dst, u32 cap) {
    struct scrp_io_ctx *c = (struct scrp_io_ctx *)vctx;
    if (c->fin->is_fsys) {
        int r = ((fsys_read_t)c->d->fn_fsys_read)(c->fin->hdl, (void *)dst, (int)cap);
        return (r < 0) ? -1 : (i64)r;
    }
    return sc_sys(SC_NR_READ, c->fin->fd, (i64)dst, (i64)cap, 0, 0, 0);
}

static i64 scrp_stream_write_cb(void *vctx, const u8 *src, u32 len) {
    struct scrp_io_ctx *c = (struct scrp_io_ctx *)vctx;
    u32 done = 0u;
    while (done < len) {
        u32 ch = len - done;
        i64 w;
        if (c->fout->is_fsys) {
            w = (i64)((fsys_write_t)c->d->fn_fsys_write)(c->fout->hdl, (const void *)(src + done), (int)ch);
        } else {
            w = sc_sys(SC_NR_WRITE, c->fout->fd, (i64)(src + done), (i64)ch, 0, 0, 0);
        }
        if (w <= 0) return -1;
        done += (u32)w;
    }
    return (i64)done;
}

static int scrp_stream_yield_cb(void *vctx) {
    struct scrp_io_ctx *c = (struct scrp_io_ctx *)vctx;
    return scrp_should_yield_io(c->d);
}

static int scrp_probe_dcim_offstack_cb(char drv, void *vctx) {
    volatile struct scrp_data *d = (volatile struct scrp_data *)vctx;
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
static void scrp_scan_out_seq(volatile struct scrp_data *d, u32 is_fsys, const char *out_dir) {
    u32 max_seq = 0u;
    if (is_fsys) {
        char pat[112];
        u32 p = sc_append_str(pat, 0u, sizeof(pat), out_dir);
        (void)sc_append_str(pat, p, sizeof(pat), "/*");
        void *ctx = (void *)d->scan_buf.fsys_find_ctx;
        if (((fsys_find_first_t)d->fn_fsys_find_first)(pat, FSYS_CMN_ATTR_ALL, ctx) == 0) {
            for (u32 g = 0u; g < 16384u; g++) {
                const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
                u32 seq = 0u;
                if (nm && scrp_parse_out_seq(nm, &seq) && seq > max_seq) max_seq = seq;
                if (((fsys_find_next_t)d->fn_fsys_find_next)(ctx) != 0) break;
            }
        }
    } else {
        i64 dfd = scrp_posix_open_dir(d, out_dir);
        if (dfd < 0) return;
        for (;;) {
            i64 n = sc_sys(SC_NR_GETDENTS64, dfd, (i64)d->scan_buf.dirent_buf,
                           (i64)sizeof(d->scan_buf.dirent_buf), 0, 0, 0);
            if (n <= 0) break;
            i64 off = 0;
            while (off < n) {
                const struct sc_dirent64 *de = (const struct sc_dirent64 *)(d->scan_buf.dirent_buf + off);
                if (de->d_reclen == 0u) break;
                u32 seq = 0u;
                if (scrp_parse_out_seq(de->d_name, &seq) && seq > max_seq) max_seq = seq;
                off += de->d_reclen;
            }
        }
        scrp_posix_close_dir(d, dfd);
    }
    d->seq_scanned = 1u;
    d->out_seq = max_seq;
}

/* Crop one verified stable source JPEG into `<DCIM>/104CROP/CROP_xxxx.JPG` (<= 2 open handles!) */
__attribute__((noinline))
static u32 scrp_export_cropped_jpg(volatile struct scrp_data *d, u32 mode) {
    if (scrp_should_yield_io(d)) return (u32)SCRP_ERR_PREEMPTED;
    u32 is_fsys = d->active_is_fsys;

    struct scrp_scratch *sc = scrp_alloc_scratch(d);
    if (!sc) return (u32)SCRP_ERR_MMAP;

    scrp_file_t fin, fout;
    if (!scrp_file_open_ro(d, is_fsys, (const char *)d->jpg_path, &fin)) {
        scrp_free_scratch(d, sc);
        return (u32)SCRP_ERR_IO;
    }
    if (!scrp_file_open_wr_new(d, is_fsys, (const char *)d->tmp_path, &fout)) {
        scrp_file_close(d, &fin);
        scrp_free_scratch(d, sc);
        return (u32)SCRP_ERR_IO;
    }

    struct scrp_io_ctx io;
    io.d = d; io.fin = &fin; io.fout = &fout;
    u32 ow = 0u, oh = 0u;
    u64 obytes = 0ULL;
    u32 rc = (u32)scrp_crop_jpeg_stream(sc, scrp_stream_read_cb, scrp_stream_write_cb,
                                        scrp_stream_yield_cb, &io,
                                        mode, d->focal_mm, &ow, &oh, &obytes);
    if (rc == (u32)SCRP_OK && !scrp_file_flush(d, &fout)) rc = (u32)SCRP_ERR_IO;

    scrp_file_close(d, &fout);
    scrp_file_close(d, &fin); /* 0 handles open! */
    scrp_free_scratch(d, sc); /* mmap_live == 0! */

    if (rc != (u32)SCRP_OK) {
        scrp_path_unlink(d, is_fsys, (const char *)d->tmp_path);
        return rc;
    }

    /* Atomic `.TMP -> basename` rename + `Fsys_FlushVolume` (Ver. 2.01 basename-only contract!) */
    if (is_fsys) {
        const char *dst_base = scrp_path_basename((const char *)d->dst_path);
        if (((fsys_rename_t)d->fn_fsys_rename)((const char *)d->tmp_path, dst_base) != 0) {
            scrp_path_unlink(d, 1u, (const char *)d->tmp_path);
            return (u32)SCRP_ERR_IO;
        }
        if (d->fn_fsys_flush_vol >= 0x10000ULL && d->fsys_drive_ch >= (u32)'A' && d->fsys_drive_ch <= (u32)'Z') {
            (void)((fsys_flush_vol_t)d->fn_fsys_flush_vol)((char)d->fsys_drive_ch);
        }
    } else {
        if (sc_sys(SC_NR_RENAMEAT, SC_AT_FDCWD, (i64)d->tmp_path, SC_AT_FDCWD, (i64)d->dst_path, 0, 0) < 0) {
            scrp_path_unlink(d, 0u, (const char *)d->tmp_path);
            return (u32)SCRP_ERR_IO;
        }
        i64 pfd = scrp_posix_open_dir(d, (const char *)d->out_dir);
        if (pfd >= 0) {
            (void)sc_sys(SC_NR_FSYNC, pfd, 0, 0, 0, 0, 0);
            scrp_posix_close_dir(d, pfd);
        }
    }

    d->last_out_wh    = (ow << 16u) | (oh & 0xFFFFu);
    d->last_out_bytes = (u32)obytes;
    d->out_seq++;
    d->cropped_cnt++;
    return (u32)SCRP_OK;
}

static int scrp_prepare_export_if_ready(volatile struct scrp_data *d, u32 is_fsys,
                                        const char *dcim_root, const char *best_dir,
                                        const char *cam_dir, const char *best_stem,
                                        i64 jpg_sz, u32 *out_hash) {
    char key_str[56];
    u32 p = sc_append_str(key_str, 0u, sizeof(key_str), best_dir);
    p = sc_append_ch(key_str, p, sizeof(key_str), '/');
    (void)sc_append_str(key_str, p, sizeof(key_str), best_stem);
    u32 h = sc_str_hash(key_str);

    if (!d->baseline_seeded) {
        d->last_shot_hash  = h;
        d->baseline_seeded = 1u;
        return 0; /* Do not crop pre-existing shots already on SD when arming! */
    }
    if (h == d->last_shot_hash) return 0;

    u32 still_st = read_still_stat();
    if (jpg_sz < 64 || !scrp_barrier_step((scrp_size_barrier_t *)&d->barrier, still_st, h, (u64)jpg_sz)) {
        return 0; /* Wait for >= 2 unchanged size polls before reading! */
    }

    p = sc_append_str((char *)d->out_dir, 0u, sizeof(d->out_dir), dcim_root);
    (void)sc_append_str((char *)d->out_dir, p, sizeof(d->out_dir), "/104CROP");
    if (is_fsys) {
        (void)((fsys_mkdir_t)d->fn_fsys_mkdir)((const char *)d->out_dir);
    } else {
        (void)sc_sys(SC_NR_MKDIRAT, SC_AT_FDCWD, (i64)d->out_dir, 0755, 0, 0, 0);
    }
    scrp_scan_out_seq(d, is_fsys, (const char *)d->out_dir);
    u32 next_seq = d->out_seq + 1u;

    char fname[32];
    (void)scrp_format_out_name(fname, sizeof(fname), next_seq, ".TMP");
    p = sc_append_str((char *)d->tmp_path, 0u, sizeof(d->tmp_path), (const char *)d->out_dir);
    p = sc_append_ch((char *)d->tmp_path, p, sizeof(d->tmp_path), '/');
    (void)sc_append_str((char *)d->tmp_path, p, sizeof(d->tmp_path), fname);

    (void)scrp_format_out_name(fname, sizeof(fname), next_seq, ".JPG");
    p = sc_append_str((char *)d->dst_path, 0u, sizeof(d->dst_path), (const char *)d->out_dir);
    p = sc_append_ch((char *)d->dst_path, p, sizeof(d->dst_path), '/');
    (void)sc_append_str((char *)d->dst_path, p, sizeof(d->dst_path), fname);

    p = sc_append_str((char *)d->jpg_path, 0u, sizeof(d->jpg_path), cam_dir);
    p = sc_append_ch((char *)d->jpg_path, p, sizeof(d->jpg_path), '/');
    p = sc_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), best_stem);
    (void)sc_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), ".JPG");

    d->active_is_fsys = is_fsys;
    sc_copy_cstr((char *)d->cam_dir_name, sizeof(d->cam_dir_name), best_dir);
    sc_copy_cstr((char *)d->last_stem, sizeof(d->last_stem), best_stem);
    *out_hash = h;
    return 1;
}

__attribute__((noinline))
static int scrp_poll_newest_jpg_fsys(volatile struct scrp_data *d, u32 *out_hash) {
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
        scrp_probe_dcim_offstack_cb,
        (void *)d);
    if (drv < 'A' || drv > 'Z') return 0;

    char dcim_root[16], pat[128];
    dcim_root[0] = drv; dcim_root[1] = ':'; dcim_root[2] = '/';
    dcim_root[3] = 'D'; dcim_root[4] = 'C'; dcim_root[5] = 'I'; dcim_root[6] = 'M'; dcim_root[7] = '\0';

    u32 p = sc_append_str(pat, 0u, sizeof(pat), dcim_root);
    (void)sc_append_str(pat, p, sizeof(pat), "/*");

    void *ctx = (void *)d->scan_buf.fsys_find_ctx;
    fsys_find_first_t p_ff = (fsys_find_first_t)d->fn_fsys_find_first;
    fsys_find_next_t  p_fn = (fsys_find_next_t)d->fn_fsys_find_next;

    char best_dir[16];
    best_dir[0] = '\0';
    if (p_ff(pat, FSYS_CMN_ATTR_ALL, ctx) == 0) {
        for (u32 g = 0u; g < 1024u; g++) {
            const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
            u8 attr        = *(const u8 *)((const u8 *)ctx + 0x26u);
            if (nm && (attr & 0x10u) != 0u && scrp_is_camera_dcim_dir(nm)) {
                if (best_dir[0] == '\0' || sc_strcmp_lex(nm, best_dir) > 0) {
                    sc_copy_cstr(best_dir, sizeof(best_dir), nm);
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

    char cam_dir[96];
    p = sc_append_str(cam_dir, 0u, sizeof(cam_dir), dcim_root);
    p = sc_append_ch(cam_dir, p, sizeof(cam_dir), '/');
    (void)sc_append_str(cam_dir, p, sizeof(cam_dir), best_dir);

    p = sc_append_str(pat, 0u, sizeof(pat), cam_dir);
    (void)sc_append_str(pat, p, sizeof(pat), "/*");

    char best_jpg[32];
    best_jpg[0] = '\0';
    if (p_ff(pat, FSYS_CMN_ATTR_ALL, ctx) == 0) {
        for (u32 g = 0u; g < 32768u; g++) {
            const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
            u8 attr        = *(const u8 *)((const u8 *)ctx + 0x26u);
            if (nm && (attr & 0x10u) == 0u && nm[0] != '.' && sc_endswith_ci(nm, ".JPG")) {
                u32 ln = 0u;
                while (nm[ln] && ln < 24u) ln++;
                if (ln > 4u && ln < 24u) {
                    char stem[32];
                    for (u32 i = 0u; i < ln - 4u; i++) stem[i] = nm[i];
                    stem[ln - 4u] = '\0';
                    if (best_jpg[0] == '\0' || sc_strcmp_lex(stem, best_jpg) > 0) {
                        sc_copy_cstr(best_jpg, sizeof(best_jpg), stem);
                    }
                }
            }
            if (p_fn(ctx) != 0) break;
        }
    }
    if (best_jpg[0] == '\0') {
        d->baseline_seeded = 1u;
        return 0;
    }

    char jpath[160];
    p = sc_append_str(jpath, 0u, sizeof(jpath), cam_dir);
    p = sc_append_ch(jpath, p, sizeof(jpath), '/');
    p = sc_append_str(jpath, p, sizeof(jpath), best_jpg);
    (void)sc_append_str(jpath, p, sizeof(jpath), ".JPG");

    i64 jsz = -1;
    scrp_file_t jf;
    if (scrp_file_open_ro(d, 1u, jpath, &jf)) {
        jsz = scrp_file_size(d, &jf);
        scrp_file_close(d, &jf);
    }
    return scrp_prepare_export_if_ready(d, 1u, dcim_root, best_dir, cam_dir, best_jpg, jsz, out_hash);
}

__attribute__((noinline))
static int scrp_poll_newest_jpg_posix(volatile struct scrp_data *d, u32 *out_hash) {
    static const char k_dcims[3][16] = { "/mnt/sd/DCIM", "/mnt/sd0/DCIM", "/mnt/sd1/DCIM" };
    for (u32 r = 0u; r < 3u; r++) {
        i64 dfd = scrp_posix_open_dir(d, k_dcims[r]);
        if (dfd < 0) continue;
        char best_dir[16];
        best_dir[0] = '\0';
        for (;;) {
            i64 n = sc_sys(SC_NR_GETDENTS64, dfd, (i64)d->scan_buf.dirent_buf,
                           (i64)sizeof(d->scan_buf.dirent_buf), 0, 0, 0);
            if (n <= 0) break;
            i64 off = 0;
            while (off < n) {
                const struct sc_dirent64 *de = (const struct sc_dirent64 *)(d->scan_buf.dirent_buf + off);
                if (de->d_reclen == 0u) break;
                if (scrp_is_camera_dcim_dir(de->d_name)) {
                    if (best_dir[0] == '\0' || sc_strcmp_lex(de->d_name, best_dir) > 0) {
                        sc_copy_cstr(best_dir, sizeof(best_dir), de->d_name);
                    }
                }
                off += de->d_reclen;
            }
        }
        scrp_posix_close_dir(d, dfd);
        if (best_dir[0] == '\0') continue;

        char cam_dir[96];
        u32 p = sc_append_str(cam_dir, 0u, sizeof(cam_dir), k_dcims[r]);
        p = sc_append_ch(cam_dir, p, sizeof(cam_dir), '/');
        (void)sc_append_str(cam_dir, p, sizeof(cam_dir), best_dir);

        i64 cfd = scrp_posix_open_dir(d, cam_dir);
        if (cfd < 0) continue;
        char best_jpg[32];
        best_jpg[0] = '\0';
        for (;;) {
            i64 n = sc_sys(SC_NR_GETDENTS64, cfd, (i64)d->scan_buf.dirent_buf,
                           (i64)sizeof(d->scan_buf.dirent_buf), 0, 0, 0);
            if (n <= 0) break;
            i64 off = 0;
            while (off < n) {
                const struct sc_dirent64 *de = (const struct sc_dirent64 *)(d->scan_buf.dirent_buf + off);
                if (de->d_reclen == 0u) break;
                const char *nm = de->d_name;
                if (nm[0] != '.' && sc_endswith_ci(nm, ".JPG")) {
                    u32 ln = 0u;
                    while (nm[ln] && ln < 24u) ln++;
                    if (ln > 4u && ln < 24u) {
                        char stem[32];
                        for (u32 i = 0u; i < ln - 4u; i++) stem[i] = nm[i];
                        stem[ln - 4u] = '\0';
                        if (best_jpg[0] == '\0' || sc_strcmp_lex(stem, best_jpg) > 0) {
                            sc_copy_cstr(best_jpg, sizeof(best_jpg), stem);
                        }
                    }
                }
                off += de->d_reclen;
            }
        }
        scrp_posix_close_dir(d, cfd);
        if (best_jpg[0] == '\0') { d->baseline_seeded = 1u; return 0; }

        char jpath[160];
        p = sc_append_str(jpath, 0u, sizeof(jpath), cam_dir);
        p = sc_append_ch(jpath, p, sizeof(jpath), '/');
        p = sc_append_str(jpath, p, sizeof(jpath), best_jpg);
        (void)sc_append_str(jpath, p, sizeof(jpath), ".JPG");

        i64 jsz = -1;
        scrp_file_t jf;
        if (scrp_file_open_ro(d, 0u, jpath, &jf)) {
            jsz = scrp_file_size(d, &jf);
            scrp_file_close(d, &jf);
        }
        return scrp_prepare_export_if_ready(d, 0u, k_dcims[r], best_dir, cam_dir, best_jpg, jsz, out_hash);
    }
    return 0;
}
#endif /* !HOST_TEST */

/* =========================================================================
 * 8. Background Worker Thread (`step_crop_worker_main`)
 * ========================================================================= */

static void ensure_worker_started(volatile struct scrp_data *d);

__attribute__((noinline))
static int scrp_worker_step(volatile struct scrp_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode != (u32)SCRP_MODE_14X && mode != (u32)SCRP_MODE_20X) return 0;

    /* Keep live focal length & in-frame top-right optical tag synced while zooming */
    u32 fl = read_live_focal_mm();
    if (fl != d->focal_mm || scrp_calc_equiv_focal_mm(fl, mode) != d->equiv_focal_mm) {
        d->focal_mm       = fl;
        d->equiv_focal_mm = scrp_calc_equiv_focal_mm(fl, mode);
        request_appfw_redraw();
    }

    u32 sm = read_sysmode();
    u32 sid = read_top_sid();
    d->last_sm  = sm;
    d->last_sid = sid;

    /* Instant 0 ms Playback preemption */
    if (sm == 4u) {
        scrp_key_cycle_reset((scrp_key_cycle_fsm_t *)&d->key_fsm);
        __atomic_add_fetch(&d->playback_yields, 1u, __ATOMIC_RELAXED);
        if (d->was_drawn && d->clear_ticks < 2u) {
            d->clear_ticks = 2u;
            request_appfw_redraw();
        }
        scrp_sleep_ms(120u);
        return 1;
    }

    /* Ensure dynamic libObj ops[+0x20]/[+0xC8] chain is active in Stills LiveView */
    if (sm == 2u) {
        (void)scrp_ops_attach(d);
    }

    u32 rec_st   = read_rec_status();
    u32 still_st = read_still_stat();
    if (rec_st != 0u || still_st != 0u) {
        scrp_key_cycle_reset((scrp_key_cycle_fsm_t *)&d->key_fsm);
        (void)scrp_barrier_step((scrp_size_barrier_t *)&d->barrier, 1u, 0u, 0ULL);
        scrp_sleep_ms(60u);
        return 1;
    }

    /* Non-intrusive C2/Delete live gestures in Stills LiveView ONLY:
     *   - 600 ms continuous hold -> cycles 1.4x <-> 2.0x
     *   - Quick double-tap       -> toggles GFX100RF Surround View OVF scrim ON/OFF */
    u32 key_eligible = (sm == 2u && scrp_is_liveview_sid(sid) &&
                        probe_peer_xpan_active() == 0u &&
                        scrp_natv_card_open() == 0u) ? 1u : 0u;
    u32 c2_down = key_eligible ? scrp_read_c2_held(d) : 0u;
    u32 kact = scrp_key_cycle_step((scrp_key_cycle_fsm_t *)&d->key_fsm, key_eligible, c2_down, scrp_mono_ms());
    if (kact == SCRP_KEY_ACT_CYCLE_MODE) {
        u32 next_mode = scrp_cycle_next_mode(mode);
        mode = next_mode;
        __atomic_store_n(&d->mode, next_mode, __ATOMIC_SEQ_CST);
        d->last           = next_mode;
        d->equiv_focal_mm = scrp_calc_equiv_focal_mm(fl, next_mode);
        d->key_cycles++;
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        char cmsg[48];
        (void)scrp_format_mode_toast(cmsg, next_mode, fl);
        scrp_emit_toast(UX_PRIO_ACTION, (next_mode == (u32)SCRP_MODE_20X) ? UX_ACCENT_CYAN : UX_ACCENT_GOLD, cmsg);
        request_appfw_redraw();
    } else if (kact == SCRP_KEY_ACT_TOGGLE_SURROUND) {
        u32 new_off = (__atomic_load_n(&d->surround_off, __ATOMIC_ACQUIRE) == 0u) ? 1u : 0u;
        __atomic_store_n(&d->surround_off, new_off, __ATOMIC_SEQ_CST);
        d->surround_toggles++;
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        char smsg[48];
        (void)scrp_format_surround_toast(smsg, (new_off == 0u) ? 1u : 0u);
        scrp_emit_toast(UX_PRIO_ACTION, (new_off == 0u) ? UX_ACCENT_TEAL : UX_ACCENT_SLATE, smsg);
        request_appfw_redraw();
    }

    /* When stills_fx_c2_v1 is loaded, mpr::RecordStill crops directly into Sony's native Playback Gallery
     * via step_crop_gallery_op() -> skip 150 ms SD Fsys polling completely (0 SD scans/sec, 0 duplicates)! */
    u32 do_sd_poll = (probe_peer_stills_fx_loaded() == 0u && (d->sd_poll_div % 3u) == 0u) ? 1u : 0u;
    d->sd_poll_div++;
    if (do_sd_poll) {
#ifndef HOST_TEST
        u32 shot_hash = 0u;
        int ready = 0;
        if (scrp_ensure_fsys(d)) {
            ready = scrp_poll_newest_jpg_fsys(d, &shot_hash);
        } else {
            ready = scrp_poll_newest_jpg_posix(d, &shot_hash);
        }
        if (ready) {
            u32 rc = scrp_export_cropped_jpg(d, mode);
            if (rc == (u32)SCRP_OK) {
                d->last_shot_hash = shot_hash;
                (void)scrp_barrier_step((scrp_size_barrier_t *)&d->barrier, 1u, 0u, 0ULL);
                char msg[48];
                (void)scrp_format_save_toast(msg, d->out_seq, mode);
                scrp_emit_toast(UX_PRIO_ACTION, UX_ACCENT_TEAL, msg);
                request_appfw_redraw();
            } else if (rc != (u32)SCRP_ERR_PREEMPTED) {
                d->err = rc;
                d->last_shot_hash = shot_hash;
            }
        }
#else
        (void)host_scrp_poll_and_crop(d, mode);
#endif
    }
    scrp_sleep_ms(50u);
    return 1;
}

__attribute__((used, noinline))
void *step_crop_worker_main(void *arg) {
    (void)arg;
    volatile struct scrp_data *d = DATA();
    __atomic_store_n(&d->worker_state, SCRP_WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc_sys(SC_NR_SETSCHED, 0, 0 /* SCHED_OTHER */, (i64)&sp, 0, 0, 0);
    }
#endif

    while (scrp_worker_step(d)) { /* runs until mode == OFF or shutdown == 1 */ }

    /* 2-FB clean OffBitmap wipe, then detach dynamic libObj ops hooks when Off or shutting down! */
    if (d->was_drawn) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        request_appfw_redraw();
        for (u32 w = 0u; w < 30u; w++) {
            if (__atomic_load_n(&d->clear_ticks, __ATOMIC_ACQUIRE) == 0u) break;
            scrp_sleep_ms(2u);
        }
    }
    scrp_ops_detach(d);

    d->worker_exits++;
    __atomic_store_n(&d->worker_state, SCRP_WORKER_STOPPED, __ATOMIC_SEQ_CST);

    /* Linearizable Off -> Active re-arm closure */
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u) {
        u32 re_m = __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST);
        if (re_m == (u32)SCRP_MODE_14X || re_m == (u32)SCRP_MODE_20X) {
            ensure_worker_started(d);
        }
    }
    return (void *)0;
}

__attribute__((noinline))
static void ensure_worker_started(volatile struct scrp_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = SCRP_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, SCRP_WORKER_STARTING, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
#ifndef HOST_TEST
    static const char s_pt_create[]     = "pthread_create";
    static const char s_pt_init[]       = "pthread_attr_init";
    static const char s_pt_detach[]     = "pthread_attr_setdetachstate";
    static const char s_pt_destroy[]    = "pthread_attr_destroy";
    static const char s_pt_detach_tid[] = "pthread_detach";

    pt_create_t p_create = (pt_create_t)scrp_safe_dlsym(s_pt_create);
    if (!p_create || H.e_worker == 0u) {
        d->err = 6u;
        __atomic_store_n(&d->worker_state, SCRP_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_attr_init_t    p_init    = (pt_attr_init_t)scrp_safe_dlsym(s_pt_init);
    pt_attr_setint_t  p_detach  = (pt_attr_setint_t)scrp_safe_dlsym(s_pt_detach);
    pt_attr_destroy_t p_destroy = (pt_attr_destroy_t)scrp_safe_dlsym(s_pt_destroy);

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
            pt_detach_tid_t p_dt = (pt_detach_tid_t)scrp_safe_dlsym(s_pt_detach_tid);
            if (p_dt) (void)p_dt(tid);
        }
    }
    if (rc != 0) {
        d->err = 7u;
        __atomic_store_n(&d->worker_state, SCRP_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    d->worker_spawns++;
#else
    if (host_scrp_spawn_worker(step_crop_worker_main) != 0) {
        d->err = 7u;
        __atomic_store_n(&d->worker_state, SCRP_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    d->worker_spawns++;
#endif
}

/* =========================================================================
 * 8B. Wave 52D Native Playback Gallery Peer Entrypoint (called by stills_fx_c2_v1)
 *   op == 0: Lossless MCU center-crop JPEG buffer (`in` -> `out`, supports SOI/FFDB/0xA4!)
 *   op == 1: Patch separate Sony BIONZ XR exif_src buffer in-place (W/H/35mm-eq)
 *   op == 2: Post native Gallery confirmation toast & bump telemetry counters
 * ========================================================================= */
__attribute__((used, noinline))
u32 step_crop_gallery_op(u32 op, const u8 *in, u32 in_len, u8 *out, u32 out_cap, u32 *out_len, u32 *out_wh) {
    volatile struct scrp_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return (u32)SCRP_ERR_PREEMPTED;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode != (u32)SCRP_MODE_14X && mode != (u32)SCRP_MODE_20X) return (u32)SCRP_ERR_BAD_ARG;
    if (probe_peer_xpan_active() != 0u) return (u32)SCRP_ERR_PREEMPTED;

    u32 fl = d->focal_mm;
    if (op == 0u) {
        if (!in || !out || in_len < 64u || out_cap < 64u || !out_len) return (u32)SCRP_ERR_BAD_ARG;
        struct scrp_scratch *sc = scrp_alloc_scratch(d);
        if (!sc) return (u32)SCRP_ERR_MMAP;
        sc_u32 cw = 0u, ch = 0u, ol = 0u;
        scrp_err_t er = scrp_crop_jpeg_mem_ex(sc, in, in_len, out, out_cap, &ol, mode, fl, &cw, &ch);
        scrp_free_scratch(d, sc);
        if (er != SCRP_OK) return (u32)er;
        *out_len = ol;
        if (out_wh) *out_wh = (cw << 16u) | (ch & 0xFFFFu);
        return (u32)SCRP_OK;
    }
    if (op == 1u) {
        if (!out || out_cap < 18u || in_len == 0u) return (u32)SCRP_ERR_BAD_ARG;
        scrp_exif_patch_stats_t st;
        (void)scrp_patch_exif_buf_in_place(out, out_cap, in_len >> 16u, in_len & 0xFFFFu, mode, fl, &st);
        return (u32)SCRP_OK;
    }
    if (op == 2u) {
        d->cropped_cnt++;
        d->gallery_crops++;
        d->last_out_wh    = in_len;
        d->last_out_bytes = out_cap;
        scrp_emit_toast(UX_PRIO_ACTION, UX_ACCENT_TEAL,
                        (mode == (u32)SCRP_MODE_14X) ? "STEP CROP 1.4X * SAVED (GALLERY)"
                                                      : "STEP CROP 2.0X * SAVED (GALLERY)");
        request_appfw_redraw();
        return (u32)SCRP_OK;
    }
    return (u32)SCRP_ERR_BAD_ARG;
}

static void scrp_publish_gallery_hook(volatile struct scrp_data *d) {
    u32 (*fn)(u32, const u8 *, u32, u8 *, u32, u32 *, u32 *) = step_crop_gallery_op;
#ifndef HOST_TEST
    __asm__ volatile("" : "+r"(fn));
#endif
    __atomic_store_n(&d->fn_gallery_crop, (sc_u64)(uintptr_t)fn, __ATOMIC_RELEASE);
    __atomic_store_n(&d->gallery_magic,   SCRP_GALLERY_MAGIC,    __ATOMIC_RELEASE);
}

/* =========================================================================
 * 9. UI-Thread OffBitmap Peer Hook (`hdr.e_hook @ +0x34`) + Dynamic `ops` Chain
 * ========================================================================= */

__attribute__((used, noinline))
u32 step_crop_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    volatile struct scrp_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode != (u32)SCRP_MODE_14X && mode != (u32)SCRP_MODE_20X) return 0u;
    if (probe_peer_xpan_active() != 0u) {
        d->xpan_yields++;
        return 0u;
    }
    u32 sid = read_top_sid();
    if (!scrp_should_render_live(sm, sid, mode, 0u)) return 0u;
    if (!dst_virt) return 1u;

    u32 panel    = scrp_liveview_panel_kind(sid);
    u32 fl       = d->focal_mm;
    u32 surr_off = __atomic_load_n(&d->surround_off, __ATOMIC_ACQUIRE);
    u32 drawn = scrp_draw_frameline_offbitmap_ex(dst_virt, bmp_w, bmp_h, rowpx, fmt, panel, mode, fl, 1,
                                                 (surr_off == 0u) ? 1 : 0);
    if (drawn) {
        d->was_drawn           = 1u;
        d->last_drawn_mode     = mode;
        d->last_drawn_focal    = fl;
        d->last_drawn_surround = surr_off;
        d->frames_blitted++;
    }
    return drawn;
}

static u32 gfxeng_drain_check_partial(volatile struct scrp_data *d, u32 prev_dirty) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (!gx) return 0u;
    u64 lb = d->libobj_base;
    if (prev_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310ULL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u)) {
        ((drain_wgt_t)(lb + LIBOBJ_DRAIN_WGT))((void *)gx);
    }
    if (*(const volatile u8 *)(gx + 0x32aULL) != 0u) return 1u;
    if ((*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u) return 1u;
    if (*(const volatile u8 *)(gx + 0x310ULL) == 0u) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9ULL));
    u32 cur_i  = (u32)(*(const volatile u8 *)(gx + 0xfaULL));
    if (nslots >= 1u && nslots <= 8u && cur_i < nslots) {
        if (*(const volatile u8 *)(gx + 0xfcULL + (u64)cur_i * 0x44ULL) != 0u) return 1u;
    }
    return 0u;
#else
    (void)d; (void)prev_dirty;
    return host_scrp_gfxeng_has_partial();
#endif
}

static void gfxeng_prepare_full_clean(volatile struct scrp_data *d, u32 prev_dirty) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (!gx) return;
    u64 lb = d->libobj_base;
    if (prev_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310ULL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u)) {
        ((drain_wgt_t)(lb + LIBOBJ_DRAIN_WGT))((void *)gx);
    }
    *(volatile u8 *)(gx + 0x32aULL) = 0u;
#else
    (void)d;
    host_scrp_gfxeng_prepare_full(prev_dirty);
#endif
}

static u32 gfxeng_was_full_clear(volatile struct scrp_data *d) {
#ifndef HOST_TEST
    u64 gx = resolve_valid_gfxeng(d);
    if (!gx) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9ULL));
    if (nslots < 1u || nslots > 8u) return 1u;
    for (u32 i = 0u; i < nslots; i++) {
        if (*(const volatile u8 *)(gx + 0xfcULL + (u64)i * 0x44ULL + 2ULL) != 0u) return 1u;
    }
    return 0u;
#else
    (void)d;
    return host_scrp_gfxeng_was_full_clear();
#endif
}

__attribute__((used, noinline))
u32 step_crop_hook_is_dirty(void) {
    volatile struct scrp_data *d = DATA();
#ifndef HOST_TEST
    u64 prev_fn = __atomic_load_n(&d->prev_is_dirty, __ATOMIC_ACQUIRE);
    if (prev_fn < 0x10000ULL && d->libobj_base >= 0x10000ULL) prev_fn = d->libobj_base + LIBOBJ_IS_DIRTY;
    u32 prev = (prev_fn >= 0x10000ULL) ? ((is_dirty_t)prev_fn)() : 0u;
#else
    u32 prev = host_scrp_prev_is_dirty();
#endif
    d->is_dirty_calls++;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if ((mode == (u32)SCRP_MODE_OFF || __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) &&
        !d->was_drawn && d->clear_ticks == 0u) {
        return prev;
    }

    u32 sm = read_sysmode(), sid = read_top_sid();
    u32 xpan_on = probe_peer_xpan_active();
    u32 active = (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) &&
                  scrp_should_render_live(sm, sid, mode, xpan_on));

    u32 cur_surr = __atomic_load_n(&d->surround_off, __ATOMIC_ACQUIRE);
    if (d->was_drawn && (!active || mode != d->last_drawn_mode || d->focal_mm != d->last_drawn_focal ||
                         cur_surr != d->last_drawn_surround)) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    }
    if (d->clear_ticks > 0u) {
        gfxeng_prepare_full_clean(d, prev);
        return 1u;
    }
    if (active) {
        if (!d->was_drawn || mode != d->last_drawn_mode || cur_surr != d->last_drawn_surround) {
            gfxeng_prepare_full_clean(d, prev);
            return 1u;
        }
        if (prev != 0u || gfxeng_drain_check_partial(d, prev) != 0u) {
            d->partial_upgrades++;
            gfxeng_prepare_full_clean(d, prev);
            return 1u;
        }
    }
    return prev;
}

__attribute__((used, noinline))
void step_crop_hook_preswap(void) {
    volatile struct scrp_data *d = DATA();
    d->preswap_calls++;
    if (d->clear_ticks > 0u) d->clear_ticks--;

    u32 mode    = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 sm      = read_sysmode();
    u32 sid     = read_top_sid();
    u32 xpan_on = probe_peer_xpan_active();
    u32 active  = (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) &&
                   scrp_should_render_live(sm, sid, mode, xpan_on));

    if (!active) {
        d->was_drawn = 0u;
        goto chain_prev;
    }

    void *dst_virt = (void *)0;
    u32 bmp_w = 0u, bmp_h = 0u, rowpx = 0u, fmt = 0u;
#ifndef HOST_TEST
    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) goto chain_prev;
    u64 fbrm  = *(const volatile u64 *)(lb + LIBOBJ_FBRM_PTR);
    u64 fimpl = (fbrm  >= 0x10000ULL) ? *(const volatile u64 *)(fbrm  + 0x08ULL) : 0ULL;
    u64 slot  = (fimpl >= 0x10000ULL) ? *(const volatile u64 *)(fimpl + 0x70ULL) : 0ULL;
    u64 bmp   = (slot  >= 0x10000ULL) ? *(const volatile u64 *)(slot  + 0x00ULL) : 0ULL;
    u64 desc  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x08ULL) : 0ULL;
    u64 virt  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x10ULL) : 0ULL;
    if (desc < 0x10000ULL || virt < 0x10000ULL) goto chain_prev;
    if (*(const volatile u32 *)(desc + 0x00ULL) != SCRP_LIBOBJ_BMP_MAGIC) goto chain_prev;
    bmp_w = *(const volatile u16 *)(desc + 0x08ULL);
    bmp_h = *(const volatile u16 *)(desc + 0x0aULL);
    rowpx = *(const volatile u16 *)(desc + 0x18ULL);
    fmt   = *(const volatile u32 *)(desc + 0x1cULL);
    if (bmp_w < 320u || bmp_w > 1920u || bmp_h < 240u || bmp_h > 1280u ||
        rowpx < bmp_w || rowpx > 2048u || (fmt != 1u && fmt != 2u)) goto chain_prev;
    dst_virt = (void *)virt;
    (void)((gperm_finish_t)(lb + LIBOBJ_GPERM_FINISH))();
#else
    if (host_scrp_get_offbitmap(&dst_virt, &bmp_w, &bmp_h, &rowpx, &fmt) != 0 || !dst_virt) goto chain_prev;
#endif
    d->offbmp_wh_seen  = (bmp_w << 16u) | (bmp_h & 0xFFFFu);
    d->offbmp_fmt_seen = fmt;

    if (!gfxeng_was_full_clear(d)) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        request_appfw_redraw();
        goto chain_prev;
    }

    (void)step_crop_render_offbitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt, sm);
    DSB_SY();

chain_prev:
#ifndef HOST_TEST
    {
        u64 prev_fn = __atomic_load_n(&d->prev_preswap, __ATOMIC_ACQUIRE);
        if (prev_fn < 0x10000ULL && d->libobj_base >= 0x10000ULL) prev_fn = d->libobj_base + LIBOBJ_PRESWAP;
        if (prev_fn >= 0x10000ULL) ((preswap_t)prev_fn)();
    }
#else
    host_scrp_prev_preswap();
#endif
}

/* =========================================================================
 * 10. Clean Level 38 Put-Back Entrypoint (`hdr.e_putback @ +0x2c`)
 * ========================================================================= */
__attribute__((used, noinline))
void step_crop_putback(void) {
    volatile struct scrp_data *d = DATA();
    __atomic_store_n(&d->mode, (u32)SCRP_MODE_OFF, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->gallery_magic, 0u, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->fn_gallery_crop, 0ULL, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_SEQ_CST);
    scrp_key_cycle_reset((scrp_key_cycle_fsm_t *)&d->key_fsm);
    scrp_clear_natv_pill(d);
    if (d->was_drawn) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        request_appfw_redraw();
    }
    for (u32 w = 0u; w < 60u; w++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_SEQ_CST) == SCRP_WORKER_STOPPED &&
            __atomic_load_n(&d->mmap_live, __ATOMIC_SEQ_CST) == 0u &&
            __atomic_load_n(&d->open_fds, __ATOMIC_SEQ_CST) == 0u) {
            break;
        }
        scrp_sleep_ms(20u);
    }
    scrp_ops_detach(d);
    scrp_sleep_ms(25u);
}

/* =========================================================================
 * 11. 5 Native Sony Menu Callbacks (`step_crop_avail` pinned @ +0x40!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 step_crop_avail(void) {
    ensure_labels();
    return (read_sysmode() == 2u) ? 0u : 1u; /* 0 = ENABLED in Stills, 1 = inhibited in Movie */
}

__attribute__((used, noinline))
u32 step_crop_cond(void) {
    ensure_labels();
    return 1u;
}

/* Strictly lock-free & syscall-free get() (0 svc, 0 bl, 0 blr — Capstone audited!) */
__attribute__((used, noinline))
u32 step_crop_get(void) {
    volatile struct scrp_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= SCRP_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < SCRP_NROWS) ? m : 0u;
}

__attribute__((used, noinline))
void step_crop_set(u32 raw) {
    volatile struct scrp_data *d = DATA();
    ensure_labels();
    if (raw < SCRP_NROWS) {
        __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 step_crop_commit(u32 alias) {
    volatile struct scrp_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    if (read_sysmode() != 2u) {
        return 0u; /* Stills-only guard */
    }

    u32 idx = 99u;
    for (u32 i = 0u; i < SCRP_NROWS; i++) {
        if (SCRP_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= SCRP_NROWS && st >= 1u && st <= SCRP_NROWS) idx = st - 1u;
    if (idx >= SCRP_NROWS) return 0u;

    u32 prev_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 fl = read_live_focal_mm();
    d->last           = idx;
    d->focal_mm       = fl;
    d->equiv_focal_mm = scrp_calc_equiv_focal_mm(fl, idx);

    char tmsg[48];
    (void)scrp_format_mode_toast(tmsg, idx, fl);

    scrp_key_cycle_reset((scrp_key_cycle_fsm_t *)&d->key_fsm);
    if (idx == (u32)SCRP_MODE_OFF) {
        __atomic_store_n(&d->mode, (u32)SCRP_MODE_OFF, __ATOMIC_SEQ_CST);
        d->baseline_seeded = 0u;
        if (d->was_drawn && d->clear_ticks < 2u) d->clear_ticks = 2u;
        scrp_clear_natv_pill(d);
        scrp_emit_toast(UX_PRIO_INFO, UX_ACCENT_SLATE, tmsg);
        request_appfw_redraw();
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == SCRP_WORKER_STOPPED &&
            !d->was_drawn) {
            scrp_ops_detach(d);
        }
        return 1u;
    }

    if (prev_mode == (u32)SCRP_MODE_OFF) {
        d->baseline_seeded = 0u;
    }
    scrp_publish_gallery_hook(d);
    __atomic_store_n(&d->mode, idx, __ATOMIC_SEQ_CST);
    (void)scrp_ops_attach(d);
    ensure_worker_started(d);
    scrp_clear_natv_pill(d);
    scrp_emit_toast(UX_PRIO_ACTION, (idx == (u32)SCRP_MODE_20X) ? UX_ACCENT_CYAN : UX_ACCENT_GOLD, tmsg);
    request_appfw_redraw();
    return 1u;
}
