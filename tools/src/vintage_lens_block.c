/*
 * vintage_lens_block.c — Wave 36 Module 2: Non-CPU Vintage Lens Live Sharpness Bar +
 *                        8-Slot Auto-IBIS & EXIF Lens Bank
 *                        Level 37 Freestanding PIC Block (`vintage_lens_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05A3C0F8 (didx=0x01BD, grp=436 < 1425, sid=0x0649, en9=0->1,
 *                  nrows=9->8, scr=(0x00D4,0x00D4)->(0x02E1,0x04B7), stmv=0001->0101,
 *                  icons cleared -> 0x20000001)
 *   - Native Rows: 8 exclusive rows 0x059918E8..0x05991EA7 (aliases 1807..1814,
 *                  stock idx60 = {0..7} exact!, row 8 untouched en9 == 0):
 *                    Row 0 (1807): "Off"
 *                    Row 1 (1808): "1: 28mm f/2"
 *                    Row 2 (1809): "2: 35mm f/1.4"
 *                    Row 3 (1810): "3: 50mm f/1.4"
 *                    Row 4 (1811): "4: 58mm Helios"
 *                    Row 5 (1812): "5: 85mm f/1.8"
 *                    Row 6 (1813): "6: 135mm f/2.8"
 *                    Row 7 (1814): "7/8: Custom + SD" (cycles Slot 7/8 & reloads LENSES.CFG!)
 *   - Auto-IBIS  : Disassembly-verified Ver. 2.01 volatile CP IPCs PID 0x40CA (0x034CDA08, Still)
 *                  and PID 0x40CB (0x034CD788, Movie) -> UIPC 0x90030001 (0 NVRAM!).
 *                  Saves original PRM_setting_steadyshot_adjustment (0x07E6F5E8) &
 *                  PRM_setting_steady_focal_length (0x07E6F608) and restores cleanly on Off/L38!
 *   - SD Config  : Strict 0-NAND Ver. 2.01 libInfraFsys.so `/dev/mmca`/`/dev/mmcb` ONLY
 *                  (`<drv>:/PRIVATE/CINEMALAB/LENSES.CFG`), fail closed if drv==0,
 *                  APPFW_DLSYM_GOT (0x05BC1C10) guard, POSIX fallback ONLY when libInfraFsys.so
 *                  is absent (host/QEMU)!
 *   - Sharpness  : RO LiveView focus-box Tenengrad/Sobel gauge (0% writes to LV DMA!) +
 *                  peer OffBitmap sharpness bar renderer + UXMB live toast feedback!
 *   - Safety     : 100% volatile RAM-only, 0 NAND, 0 NVRAM, 0 paid licenses, 0 ABS64/RELATIVE,
 *                  0 Section 1B ptrs, 0 ADRP, 0 LSE, 0 FP-arith, lock-free vlens_get(), clean L38!
 */
#include "vintage_lens_core.h"

typedef vl_u8  u8;
typedef vl_u16 u16;
typedef vl_u32 u32;
typedef vl_i32 i32;
typedef vl_u64 u64;
#ifndef HOST_TEST
typedef long      i64;
#else
typedef long long i64;
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef u64   (*dmm_alloc_t)(u32 size, u32 *hdl_out);
typedef int   (*dmm_free_t)(u32 hdl);
typedef u32   (*sen_dma_xfer_t)(u32 dir, u64 cp_addr, u64 ap_phys, u32 len);

/* Verified Ver. 2.01 Volatile SteadyShot Manual Focal Length IPC (PID 0x40CA & PID 0x40CB, 0 NVRAM!) */
struct vlens_ipc_steady_in {
    u32 seq_hdr;    /* +0x00: 0 */
    u32 adjust;     /* +0x04: 0=Auto, 1=Manual */
    u32 focal_enum; /* +0x08: 0..46 (VLENS_IBIS_MM jump table 0x04C7CC88) */
};
typedef void (*vlens_ipc_steady_fn_t)(const struct vlens_ipc_steady_in *in, u32 *out_err);

struct vl_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "vintage_lens_pool.h"
#else
#ifndef VLENS_NLABELS
#define VLENS_NLABELS  9u
#define VLENS_LEAF_SID 0x07FFu
static const u32 VLENS_ALIASES[VLENS_NROWS] = { 1480u, 1481u, 1482u, 1483u, 1484u, 1485u, 1486u, 1487u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define VL_WORKER_STOPPED     0u
#define VL_WORKER_STARTING    1u
#define VL_WORKER_RUNNING     2u

#define VL_AT_FDCWD           (-100L)
#define VL_NR_OPENAT          56L
#define VL_NR_CLOSE           57L
#define VL_NR_READ            63L
#define VL_NR_PREAD64         67L
#define VL_NR_PWRITE64        68L
#define VL_NR_NANOSLEEP       101L
#define VL_NR_MUNMAP          215L
#define VL_NR_MMAP            222L
#define VL_FSYS_O_RDONLY      0x01u

/* Dynamic anonymous scratch mmap (8 KB = 2 pages, mapped ONLY while worker active!) */
struct vl_roi_scratch {
    u8   roi_y[VLENS_ROI_PIXELS];    /* 4,096 B */
    u8   prc_tmp[2048u];             /* 2,048 B */
    char cfg_buf[VLENS_CFG_MAX_BYTES]; /* 2,048 B */
};
#define VL_SCRATCH_BYTES 8192ULL
_Static_assert(sizeof(struct vl_roi_scratch) == 8192u, "vl_roi_scratch must be 8 KB");

/* Standardized 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct vlens_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: vlens_worker_main */
    u32 e_putback;      /* +0x34: vlens_putback (invoked by reclaim_pb_loader L38!) */
    u32 hud_magic;      /* +0x38: 'VLNS' */
    u32 hud_data_off;   /* +0x3c: VLENS_HUD_DATA_OFF (0x0200u) */
};

_Static_assert(sizeof(struct vlens_hdr) == 0x40u, "vlens_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct vlens_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct vlens_hdr, e_worker)     == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct vlens_hdr, e_putback)    == 0x34u, "hdr.e_putback");
_Static_assert(__builtin_offsetof(struct vlens_hdr, hud_magic)    == 0x38u, "hdr.hud_magic");
_Static_assert(__builtin_offsetof(struct vlens_hdr, hud_data_off) == 0x3cu, "hdr.hud_data_off");

/* 4 KB anonymous RW volatile control region (H.data — exact fit for reclaim_pb_loader 0x1000 mmap!) */
struct vlens_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by Off / L38 Put-Back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 ui_row;             /* +0x24 (dw[9]): committed menu row 0..7 */
    u32 req_slot;           /* +0x28 (dw[10]): requested lens bank slot 0 (Off) or 1..8 */
    u32 active_slot;        /* +0x2c (dw[11]): active lens bank slot 0 or 1..8 */
    u32 row7_toggle;        /* +0x30 (dw[12]): 0 -> Slot 7, 1 -> Slot 8 */
    u32 ibis_applied_mm;    /* +0x34 (dw[13]): last configured SteadyShot focal mm */
    u32 ibis_applied_enum;  /* +0x38 (dw[14]): last configured SteadyShot enum 0..46 */
    u32 sd_slots_loaded;    /* +0x3c (dw[15]): custom slots loaded from LENSES.CFG */
    u32 sd_reload_req;      /* +0x40 (dw[16]): 1 -> reload LENSES.CFG on worker tick */
    u32 fsys_drv;           /* +0x44 (dw[17]): validated libInfraFsys drive letter (0 if none) */
    u32 sharp_pct;          /* +0x48 (dw[18]): live sharpness bar 0..100% */
    u32 mmap_live;          /* +0x4c (dw[19]): active scratch mmap count (0 when idle!) */

    /* 0x50..0x1ff: Saved stock IBIS, Fsys handles, counters & label records */
    u32 bank_inited;
    u32 saved_valid;
    u32 orig_steady_adj;
    u32 orig_steady_fl;
    u32 req_seq;
    u32 applied_seq;
    u32 fsys_inited;
    u32 fsys_avail;     /* 1 = all 5 Fsys_* symbols resolved, 2 = partial Fsys_* present (fail closed!) */
    u32 ipc_40ca_calls;
    u32 ipc_40cb_calls;
    u32 roi_reads_ok;
    u32 roi_reads_fail;
    u32 worker_spawns;
    u32 worker_exits;
    u32 last_toast_pct;
    u32 toast_cooldown;
    void *fsys_fn[5];       /* 0:GetMountDrives 1:GetDriveLetter 2:Open 3:Close 4:Read */
    u64 libobj_base;
    u64 rec_labels[2u * VLENS_NLABELS]; /* 144 B */

    /* Pad to exact VLENS_HUD_DATA_OFF (0x0200) */
    u8  pad_to_hud[VLENS_HUD_DATA_OFF - 0x0150u];

    /* +0x0200..+0x023f: Lock-free peer HUD & EXIF telemetry struct ('VLNS' v1) */
    struct vlens_hud_telemetry hud;

    /* +0x0240+: 8-Slot Vintage Lens Bank (192 B), Sharpness Gauge & Toast Buffer */
    struct vlens_profile     bank[VLENS_NSLOTS];
    struct vlens_sharp_gauge gauge;
    char cfg_path[64];
    char toast_buf[48];
};

_Static_assert(__builtin_offsetof(struct vlens_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct vlens_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct vlens_data, mmap_live)    == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct vlens_data, hud)          == VLENS_HUD_DATA_OFF, "hud @ +0x0200");
_Static_assert(sizeof(struct vlens_data) <= 4096u, "vlens_data must fit in 4 KB mapping");

#if !defined(HOST_TEST) && !defined(__APPLE__)
#define VLENS_SEC(s) __attribute__((section(s), used, noinline))
#else
#define VLENS_SEC(s) __attribute__((noinline))
#endif

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct vlens_hdr H = {
    VLENS_MAGIC, VLENS_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, VLENS_NROWS, 0u, 0u,
    VLENS_MAGIC, VLENS_HUD_DATA_OFF
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define D()                  ((volatile struct vlens_data *)H.data)

static inline i64 vl_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void vl_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)vl_sc6(VL_NR_NANOSLEEP, (i64)&ts, 0, 0, 0, 0, 0);
}

static void *vl_anon_mmap(volatile struct vlens_data *d, u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    i64 p = vl_sc6(VL_NR_MMAP, 0, (i64)sz, 3L /* PROT_RW */, 0x22L /* PRIV|ANON */, -1L, 0L);
    if (p < 0 || (u64)p < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)p;
}

static void vl_anon_munmap(volatile struct vlens_data *d, void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    (void)vl_sc6(VL_NR_MUNMAP, (i64)p, (i64)sz, 0L, 0L, 0L, 0L);
    if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static int vl_check_words(u64 addr, const u32 *exp, u32 n) {
    if (addr < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)addr;
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* Guarded dlsym: checks BOTH APPFW_DLSYM prologue AND APPFW_DLSYM_GOT (0x05BC1C10) >= 0x10000! */
__attribute__((noinline))
static dlsym_t vl_get_dlsym(void) {
    if (H.base < 0x10000ULL) return (dlsym_t)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (dlsym_t)0;
    if (!vl_check_words(H.base + APPFW_DLSYM, G_DLSYM, 4u)) return (dlsym_t)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM);
}

static int vl_cetus_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

__attribute__((noinline))
static void vl_request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!vl_check_words(H.base + APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
    }
}

static void vl_post_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    if (H.base < 0x10000ULL || !msg || !msg[0]) return;
    (void)ux_post_toast(H.base, UX_SRC_VINTAGE_LENS, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    vl_request_appfw_redraw();
}

static u32 vl_read_active_sid(void) {
    if (H.base < 0x10000ULL) return 0x4B7u;
    if (!vl_check_words(H.base + APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !vl_check_words(H.base + APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return vlens_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static u32 vl_read_u32_ram(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (H.base < 0x10000ULL || !vl_check_words(H.base + fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static u32 vl_read_sysmode(void) {
    return vl_read_u32_ram(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 0u);
}

static u32 vl_read_rec_active(void) {
    u32 rm  = vl_read_u32_ram(APPFW_GETTER_REC_MASTER, G_REC_MASTER, APPFW_REC_MASTER_OFF, 0u);
    u32 rp  = vl_read_u32_ram(APPFW_GETTER_REC_PROCAM, G_REC_PROCAM, APPFW_REC_PROCAM_OFF, 0u);
    u32 rs1 = vl_read_u32_ram(APPFW_GETTER_REC_SLOT1,  G_REC_SLOT1,  APPFW_REC_SLOT1_OFF,  0u);
    u32 rs2 = vl_read_u32_ram(APPFW_GETTER_REC_SLOT2,  G_REC_SLOT2,  APPFW_REC_SLOT2_OFF,  0u);
    return ((rm >= 1u && rm <= 3u) || (rp >= 1u && rp <= 3u) ||
            (rs1 >= 1u && rs1 <= 3u) || (rs2 >= 1u && rs2 <= 3u)) ? 1u : 0u;
}

static u32 vl_read_steady_adj(void) {
    u32 v = vl_read_u32_ram(APPFW_GETTER_STEADY_ADJ, G_STEADY_ADJ, APPFW_STEADY_ADJ_OFF, 0u);
    return (v <= 1u) ? v : 0u;
}

static u32 vl_read_steady_fl(void) {
    u32 v = vl_read_u32_ram(APPFW_GETTER_STEADY_FL, G_STEADY_FL, APPFW_STEADY_FL_OFF, 22u);
    return (v < VLENS_IBIS_TABLE_LEN) ? v : 22u;
}

/* Volatile Ver. 2.01 SteadyShot Manual Focal Length IPC (PID 0x40CA Still & PID 0x40CB Movie, 0 NVRAM!) */
__attribute__((noinline))
static int vl_hw_apply_steadyshot(volatile struct vlens_data *d, u32 adjust, u32 focal_enum) {
    if (adjust > 1u || focal_enum >= VLENS_IBIS_TABLE_LEN) return 0;
    if (vl_read_rec_active() != 0u) return 0; /* Never disturb active Movie REC! */
    if (!vl_cetus_ready()) return 0;
    int ok = 0;
    struct vlens_ipc_steady_in in;
    in.seq_hdr    = 0u;
    in.adjust     = adjust;
    in.focal_enum = focal_enum;

    if (vl_check_words(H.base + APPFW_PID_40CA, G_PID_40CA, 6u)) {
        u32 e_still = 1u;
        APPFW_FN(vlens_ipc_steady_fn_t, APPFW_PID_40CA)(&in, &e_still);
        d->ipc_40ca_calls++;
        if (e_still == 0u) ok = 1;
    }
    if (vl_check_words(H.base + APPFW_PID_40CB, G_PID_40CB, 6u)) {
        u32 e_movie = 1u;
        APPFW_FN(vlens_ipc_steady_fn_t, APPFW_PID_40CB)(&in, &e_movie);
        d->ipc_40cb_calls++;
        if (e_movie == 0u) ok = 1;
    }
    if (!ok) d->err = VLENS_ERR_IPC_IBIS;
    return ok;
}

static const char *vl_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) { while (*tbl != '\0') tbl++; tbl++; idx--; }
    return tbl;
}

/* Strict 0-NAND Ver. 2.01 libInfraFsys.so Read-Only SD Loader (`<drv>:/PRIVATE/CINEMALAB/LENSES.CFG`)
 * Queries ONLY `/dev/mmca` & `/dev/mmcb`, cross-checks `Fsys_GetMountDrives()`, FAILS CLOSED if drv==0!
 * POSIX fallback strictly ONLY when `libInfraFsys.so` is absent (host/QEMU). */
__attribute__((noinline))
static void vl_fsys_init(volatile struct vlens_data *d) {
    if (d->fsys_inited) return;
    dlsym_t sym = vl_get_dlsym();
    if (sym) {
        static const char syms_z[] =
            "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0"
            "Fsys_Open\0"           "Fsys_Close\0" "Fsys_Read\0";
        static const u32 plt_offs[5] = {
            0u, 0x0165d660u, 0x0165e3f0u, 0x0165fa20u, 0x0165dcc0u
        };
        for (u32 i = 0u; i < 5u; i++) {
            d->fsys_fn[i] = sym((void *)0, vl_zstr_nth(syms_z, i));
        }
        for (u32 i = 1u; i < 5u; i++) {
            if (!d->fsys_fn[i] && plt_offs[i] != 0u &&
                *(const volatile u32 *)(H.base + (u64)plt_offs[i] + 12ULL) == 0xD61F0220u) {
                d->fsys_fn[i] = (void *)(H.base + (u64)plt_offs[i]);
            }
        }
    }
    u32 any_fsys = (d->fsys_fn[0] || d->fsys_fn[1] || d->fsys_fn[2] ||
                    d->fsys_fn[3] || d->fsys_fn[4]) ? 1u : 0u;
    u32 all_fsys = (d->fsys_fn[1] && d->fsys_fn[2] &&
                    d->fsys_fn[3] && d->fsys_fn[4]) ? 1u : 0u;
    d->fsys_avail = all_fsys ? 1u : (any_fsys ? 2u : 0u);
    d->fsys_inited = 1u;
}

__attribute__((noinline))
static u32 vl_hw_read_lenses_cfg(volatile struct vlens_data *d, char *out_buf, u32 cap) {
    if (!out_buf || cap == 0u) return 0u;
    vl_fsys_init(d);
    if (d->fsys_avail == 2u) {
        /* libInfraFsys.so partially detected on camera -> FAIL CLOSED (0 NAND, no POSIX fallback!) */
        d->err = VLENS_ERR_NO_SD;
        return 0u;
    }
    if (d->fsys_avail == 1u) {
        int have_mask = (d->fsys_fn[0] != (void *)0) ? 1 : 0;
        u32 mask = have_mask ? ((u32 (*)(void))d->fsys_fn[0])() : 0u;
        int (*gdl)(const char *) = (int (*)(const char *))d->fsys_fn[1];
        char drv = vlens_fsys_probe_removable(gdl, mask, have_mask);
        if (drv == 0 && H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
            int slot_chk = (have_mask && mask != 0u) ? 1 : 0;
            for (u32 s = 0u; s < 3u; ++s) {
                const volatile u8 *sl = (const volatile u8 *)(H.base + 0x07E5D0F8ULL + (u64)s * 0x70ULL);
                char sdev[22];
                for (u32 j = 0u; j < 21u; ++j) sdev[j] = (char)sl[0x04u + j];
                sdev[21] = '\0';
                if (sdev[0] == '/' && sdev[1] == 'd' && sdev[5] == 'n' && sdev[6] == 'f') continue;
                u32 mtype = *(const volatile u32 *)(sl + 0x1cu);
                if (mtype != 3u && mtype != 9u && !vlens_fsys_is_removable_dev(sdev)) continue;
                char sdrv = vlens_fsys_validate_one((int)sl[0x19u], mask, slot_chk);
                if (sdrv != 0) { drv = sdrv; break; }
            }
        }
        d->fsys_drv = (u32)(u8)drv;
        if (drv == 0) {
            /* FAIL CLOSED: 0 NAND, NEVER fallback to /mnt/sd* when libInfraFsys.so present! */
            d->err = VLENS_ERR_NO_SD;
            return 0u;
        }
        static const char rel_p[] = ":/PRIVATE/CINEMALAB/LENSES.CFG";
        d->cfg_path[0] = drv;
        u32 p = 1u;
        for (u32 i = 0u; rel_p[i] && p + 1u < sizeof(d->cfg_path); i++) d->cfg_path[p++] = rel_p[i];
        d->cfg_path[p] = '\0';

        void *fh = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[2])((const char *)d->cfg_path, &fh, VL_FSYS_O_RDONLY) != 0 || !fh) {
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

    /* POSIX fallback strictly ONLY when libInfraFsys.so is absent (host/QEMU)! */
    static const char cands[3][44] = {
        "/mnt/sd/PRIVATE/CINEMALAB/LENSES.CFG",
        "/mnt/sd0/PRIVATE/CINEMALAB/LENSES.CFG",
        "/mnt/sd1/PRIVATE/CINEMALAB/LENSES.CFG"
    };
    for (u32 i = 0u; i < 3u; i++) {
        i64 fd = vl_sc6(VL_NR_OPENAT, VL_AT_FDCWD, (i64)cands[i], 0L /* O_RDONLY */, 0L, 0L, 0L);
        if (fd >= 0) {
            u32 total = 0u;
            while (total < cap) {
                i64 r = vl_sc6(VL_NR_READ, fd, (i64)(out_buf + total), (i64)(cap - total), 0L, 0L, 0L);
                if (r <= 0) break;
                total += (u32)r;
            }
            (void)vl_sc6(VL_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
            return total;
        }
    }
    return 0u;
}

static inline u32 vl_rd_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

/* Strictly Read-Only (dir==0, 0% writes to LV DMA!) Center Focus-Box 64x64 Luma Capture */
__attribute__((noinline))
static int vl_hw_capture_focus_box_roi(struct vl_roi_scratch *sc, u8 *roi_out) {
    static const char s_alloc[] = "_Z9dmm_allocjPj";
    static const char s_free[]  = "_Z8dmm_freej";
    static const char s_xfer[]  = "sen_dma_transfer";
    static const char s_mem[]   __attribute__((aligned(8))) = "/dev/mem";

    if (!sc || !roi_out || !vl_cetus_ready()) return 0;
    dlsym_t dl = vl_get_dlsym();
    if (!dl) return 0;
    dmm_alloc_t    fn_alloc = (dmm_alloc_t)   dl((void *)0, s_alloc);
    dmm_free_t     fn_free  = (dmm_free_t)    dl((void *)0, s_free);
    sen_dma_xfer_t fn_xfer  = (sen_dma_xfer_t)dl((void *)0, s_xfer);
    if (!fn_alloc || !fn_free || !fn_xfer) return 0;

    i64 fd = vl_sc6(VL_NR_OPENAT, VL_AT_FDCWD, (i64)s_mem, 0L | 0x101000L /* O_RDONLY|O_SYNC */, 0L, 0L, 0L);
    if (fd < 0) return 0;

    int yielded = scope_dmm_yield_acquire(H.base);
    u32 hdl = 0u;
    u64 phys = fn_alloc(VLENS_DMM_SIZE, &hdl);
    int ok = 0;
    if (phys >= VLENS_DRAM_LO && phys < VLENS_DRAM_HI) {
        if (fn_xfer(0u, (u64)VLENS_CP_PRC_ADAM_BASE, phys, VLENS_CP_PRC_ADAM_LEN) == 0u &&
            vl_sc6(VL_NR_PREAD64, fd, (i64)sc->prc_tmp, (i64)VLENS_CP_PRC_ADAM_LEN, (i64)phys, 0L, 0L)
                == (i64)VLENS_CP_PRC_ADAM_LEN) {
            const u8 *ring = sc->prc_tmp + VLENS_CP_PRC_ADAM_OFF;
            u64 best_p = 0ULL;
            u32 best_w = 0u, best_h = 0u;
            for (u32 slot = 0u; slot < 4u; slot++) {
                const u8 *e = ring + slot * 0x74u;
                u32 w = vl_rd_le32(e + 0x04u);
                u32 h = vl_rd_le32(e + 0x08u);
                u64 p = (u64)vl_rd_le32(e + 0x0cu) | ((u64)vl_rd_le32(e + 0x10u) << 32u);
                if (w >= 320u && w <= 640u && h >= 180u && h <= 480u &&
                    p >= VLENS_DRAM_LO && p + (u64)w * (u64)h * 2ULL < VLENS_DRAM_HI) {
                    best_p = p; best_w = w; best_h = h;
                    break;
                }
            }
            if (best_p != 0ULL && best_w >= VLENS_ROI_W && best_h >= VLENS_ROI_H) {
                /* Tight 1:1 native-pixel center 64x64 focus box for maximum f/1.2 edge acuity! */
                u32 stride_b = best_w * 2u;
                u32 x_start  = (best_w - VLENS_ROI_W) >> 1u;
                u32 y_start  = (best_h - VLENS_ROI_H) >> 1u;
                u32 x_off_b  = (x_start * 2u) & ~63u;
                u32 chunk_b  = ((VLENS_ROI_W * 2u) + 63u) & ~63u;
                if (x_off_b + chunk_b > stride_b) chunk_b = stride_b - x_off_b;
                u32 x_bias   = (x_start * 2u) - x_off_b;
                ok = 1;
                for (u32 r = 0u; r < VLENS_ROI_H; r++) {
                    u64 src_row = best_p + (u64)(y_start + r) * (u64)stride_b + (u64)x_off_b;
                    if (vl_sc6(VL_NR_PREAD64, fd, (i64)sc->prc_tmp, (i64)chunk_b, (i64)src_row, 0L, 0L)
                            != (i64)chunk_b) {
                        ok = 0;
                        break;
                    }
                    u8 *dst = roi_out + r * VLENS_ROI_W;
                    for (u32 c = 0u; c < VLENS_ROI_W; c++) {
                        u32 bi = x_bias + c * 2u + 1u;
                        dst[c] = (bi < chunk_b) ? sc->prc_tmp[bi] : 0u;
                    }
                }
            }
        }
        (void)fn_free(hdl);
    }
    if (yielded) scope_dmm_yield_release(H.base);
    (void)vl_sc6(VL_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    return ok;
}

static u32 vl_label_init_once(volatile struct vlens_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    dlsym_t sym = vl_get_dlsym();
    if (!sym) return 0u;
    u64 a  = (u64)sym((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!vl_check_words(lb + LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !vl_check_words(lb + LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    d->libobj_base = lb;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mkt = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[VLENS_NLABELS];
    for (u32 i = 0u; i < VLENS_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + VLENS_LABELS[i].va_a);
        if (!(cur_a == VLENS_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (VLENS_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + VLENS_LABELS[i].va_b);
            if (!(cur_b == VLENS_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int tid = mkt((void *)table, VLENS_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (tid == -1 || ((u32)tid >> 24u) != 1u) return 3u;
        ids[i] = (u32)tid;
    }

    i64 fd = vl_sc6(VL_NR_OPENAT, VL_AT_FDCWD, (i64)s_pm, 2L /* O_RDWR */, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < VLENS_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (vl_sc6(VL_NR_PWRITE64, fd, (i64)&v, 4L, (i64)(H.base + VLENS_LABELS[i].va_a), 0L, 0L) != 4) {
            code = 5u; break;
        }
        if (VLENS_LABELS[i].va_b) {
            if (vl_sc6(VL_NR_PWRITE64, fd, (i64)&v, 4L, (i64)(H.base + VLENS_LABELS[i].va_b), 0L, 0L) != 4) {
                code = 5u; break;
            }
        }
    }
    (void)vl_sc6(VL_NR_CLOSE, fd, 0L, 0L, 0L, 0L, 0L);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void vl_ensure_labels(volatile struct vlens_data *d) {
    if (!d) return;
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 0xFFu, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 res = vl_label_init_once(d);
    __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
}

static u64  vl_appfw_base(void) { return H.base; }
static void vl_redraw_safe(void) { vl_request_appfw_redraw(); }

#else /* HOST_TEST stubs */
extern struct vlens_data g_vlens_host_data;
#define D() ((volatile struct vlens_data *)&g_vlens_host_data)
extern u32  vlens_host_active_sid(void);
extern u32  vlens_host_sysmode(void);
extern u32  vlens_host_rec_active(void);
extern u32  vlens_host_steady_adj(void);
extern u32  vlens_host_steady_fl(void);
extern int  vlens_host_apply_steadyshot(u32 adjust, u32 focal_enum);
extern u32  vlens_host_read_lenses_cfg(char *out_buf, u32 cap);
extern int  vlens_host_capture_roi(u8 *roi_out);
extern void vlens_host_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg);
extern void vlens_host_sleep_ms(u32 ms);

static u32 vl_read_active_sid(void)  { return vlens_host_active_sid(); }
static u32 vl_read_sysmode(void)     { return vlens_host_sysmode(); }
static u32 vl_read_rec_active(void)  { return vlens_host_rec_active(); }
static u32 vl_read_steady_adj(void)  { return vlens_host_steady_adj(); }
static u32 vl_read_steady_fl(void)   { return vlens_host_steady_fl(); }
static int vl_hw_apply_steadyshot(volatile struct vlens_data *d, u32 adj, u32 fl) {
    if (vl_read_rec_active() != 0u) return 0;
    d->ipc_40ca_calls++; d->ipc_40cb_calls++;
    return vlens_host_apply_steadyshot(adj, fl);
}
static u32 vl_hw_read_lenses_cfg(volatile struct vlens_data *d, char *out_buf, u32 cap) {
    (void)d;
    return vlens_host_read_lenses_cfg(out_buf, cap);
}
static int vl_hw_capture_focus_box_roi(struct vl_roi_scratch *sc, u8 *out) {
    (void)sc;
    return vlens_host_capture_roi(out);
}
static void vl_post_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)ux_post_toast(0ULL, UX_SRC_VINTAGE_LENS, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    vlens_host_toast(prio, accent, dur_ms, msg);
}
static void vl_sleep_ms(u32 ms) { vlens_host_sleep_ms(ms); }
static u64  vl_appfw_base(void) { return 0ULL; }
static void vl_redraw_safe(void) {}
#endif

static void vl_publish_natv_slot(const struct vlens_profile *p) {
    if (vlens_natv_publish_pill(vl_appfw_base(), p) != 0u) {
        vl_redraw_safe();
    }
}

static void vl_clear_natv(void) {
    vlens_natv_clear_all(vl_appfw_base());
    vl_redraw_safe();
}

static void vl_ensure_bank(volatile struct vlens_data *d) {
    if (!__atomic_load_n(&d->bank_inited, __ATOMIC_ACQUIRE)) {
        u32 z = 0u;
        if (__atomic_compare_exchange_n(&d->bank_inited, &z, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            vlens_init_default_bank((struct vlens_profile *)d->bank);
            vlens_gauge_reset((struct vlens_sharp_gauge *)&d->gauge);
        }
    }
}

static u32 vl_alias_to_row(int alias) {
    for (u32 i = 0u; i < VLENS_NROWS; i++) {
        if ((int)VLENS_ALIASES[i] == alias) return i;
    }
    return VLENS_NROWS;
}

static void vl_sync_hud(volatile struct vlens_data *d) {
    u32 sl = d->active_slot;
    d->hud.version     = VLENS_VERSION;
    d->hud.active      = (sl >= 1u && sl <= VLENS_NSLOTS) ? 1u : 0u;
    d->hud.slot_1based = sl;
    d->hud.sd_loaded   = d->sd_slots_loaded;
    d->hud.sharp_pct   = d->gauge.pct;
    d->hud.sharp_peak  = d->gauge.peak_pct;
    d->hud.sharp_locked= d->gauge.is_peak;
    if (sl >= 1u && sl <= VLENS_NSLOTS) {
        const struct vlens_profile *p = (const struct vlens_profile *)&d->bank[sl - 1u];
        d->hud.focal_mm     = p->focal_mm;
        d->hud.aperture_x10 = p->aperture_x10;
        d->hud.ibis_mm      = p->ibis_mm;
        d->hud.ibis_enum    = p->ibis_enum;
        vlens_copy_name((char *)d->hud.lens_name, p->name);
    } else {
        d->hud.focal_mm     = 0u;
        d->hud.aperture_x10 = 0u;
        d->hud.ibis_mm      = 0u;
        d->hud.ibis_enum    = 0u;
        d->hud.lens_name[0] = '\0';
    }
    __atomic_store_n(&d->hud.magic, VLENS_MAGIC, __ATOMIC_RELEASE);
}

static void vl_restore_stock_ibis(volatile struct vlens_data *d) {
    if (d->saved_valid) {
        (void)vl_hw_apply_steadyshot(d, d->orig_steady_adj, d->orig_steady_fl);
        d->saved_valid = 0u;
    }
}

static void vl_reload_sd_cfg_if_needed(volatile struct vlens_data *d, struct vl_roi_scratch *sc) {
    if (!sc) return;
    if (__atomic_exchange_n(&d->sd_reload_req, 0u, __ATOMIC_ACQ_REL) == 0u) return;
    u32 n = vl_hw_read_lenses_cfg(d, sc->cfg_buf, VLENS_CFG_MAX_BYTES);
    if (n > 0u) {
        vlens_init_default_bank((struct vlens_profile *)d->bank);
        d->sd_slots_loaded = vlens_parse_lenses_cfg(sc->cfg_buf, n, (struct vlens_profile *)d->bank);
    }
}

/* Single worker step (shared verbatim by target SCHED_OTHER worker and HOST_TEST!) */
static void vl_worker_step_once(volatile struct vlens_data *d, struct vl_roi_scratch *sc) {
    vl_ensure_bank(d);
    vl_reload_sd_cfg_if_needed(d, sc);

    u32 req_sl = __atomic_load_n(&d->req_slot, __ATOMIC_ACQUIRE);
    u32 rseq   = __atomic_load_n(&d->req_seq,  __ATOMIC_ACQUIRE);
    if (req_sl == 0u || req_sl > VLENS_NSLOTS) {
        vl_restore_stock_ibis(d);
        d->active_slot = 0u;
        vlens_gauge_reset((struct vlens_sharp_gauge *)&d->gauge);
        d->sharp_pct = 0u;
        vl_sync_hud(d);
        vl_clear_natv();
        return;
    }

    if (req_sl != d->active_slot || rseq != d->applied_seq) {
        if (!d->saved_valid) {
            d->orig_steady_adj = vl_read_steady_adj();
            d->orig_steady_fl  = vl_read_steady_fl();
            d->saved_valid     = 1u;
        }
        const struct vlens_profile *p = (const struct vlens_profile *)&d->bank[req_sl - 1u];
        (void)vl_hw_apply_steadyshot(d, VLENS_STEADY_MANUAL, (u32)p->ibis_enum);
        d->active_slot       = req_sl;
        d->applied_seq       = rseq;
        d->ibis_applied_mm   = p->ibis_mm;
        d->ibis_applied_enum = p->ibis_enum;
        vlens_gauge_reset((struct vlens_sharp_gauge *)&d->gauge);
        vl_publish_natv_slot(p);
        vlens_format_lens_toast((char *)d->toast_buf, p);
        vl_post_toast(UX_PRIO_ACTION, UX_ACCENT_CYAN, 2000u, (const char *)d->toast_buf);
        d->toast_cooldown = 16u; /* Hold lens toast before live sharpness updates */
    }

    /* Live Focus-Box Sharpness Gauge (only when on shooting LiveView, NOT in Menu/Playback/REC) */
    u32 sid = vl_read_active_sid();
    u32 sm  = vl_read_sysmode();
    u32 rec = vl_read_rec_active();
    if (sc && vlens_is_shooting_sid(sid) && sm != VLENS_SYSMODE_PLAYBACK) {
        if (vl_hw_capture_focus_box_roi(sc, sc->roi_y)) {
            d->roi_reads_ok++;
            u32 score = vlens_tenengrad_score(sc->roi_y, VLENS_ROI_W, VLENS_ROI_H);
            vlens_gauge_update((struct vlens_sharp_gauge *)&d->gauge, score);
            d->sharp_pct = d->gauge.pct;

            if (d->toast_cooldown > 0u) {
                d->toast_cooldown--;
            } else if (rec == 0u && d->gauge.peak_score >= VLENS_SHARP_MIN_VALID) {
                u32 diff = (d->gauge.pct >= d->last_toast_pct)
                           ? (d->gauge.pct - d->last_toast_pct)
                           : (d->last_toast_pct - d->gauge.pct);
                if (diff >= 12u || (d->gauge.is_peak && d->last_toast_pct < VLENS_SHARP_PEAK_PCT)) {
                    const struct vlens_profile *p = (const struct vlens_profile *)&d->bank[d->active_slot - 1u];
                    vlens_format_sharp_toast((char *)d->toast_buf, p, d->gauge.pct, d->gauge.is_peak);
                    vl_post_toast(UX_PRIO_INFO,
                                  d->gauge.is_peak ? UX_ACCENT_TEAL : UX_ACCENT_GOLD,
                                  900u, (const char *)d->toast_buf);
                    d->last_toast_pct = d->gauge.pct;
                    d->toast_cooldown = 4u;
                }
            }
        } else {
            d->roi_reads_fail++;
        }
    }

    vl_sync_hud(d);
}

VLENS_SEC(".text.6worker")
void *vlens_worker_main(void *arg) {
    (void)arg;
    volatile struct vlens_data *d = D();
    if (!d) return (void *)0;
restart_worker:
    __atomic_store_n(&d->worker_state, VL_WORKER_RUNNING, __ATOMIC_RELEASE);

    struct vl_roi_scratch *sc = (struct vl_roi_scratch *)0;
#ifndef HOST_TEST
    sc = (struct vl_roi_scratch *)vl_anon_mmap(d, VL_SCRATCH_BYTES);
    if (!sc) d->err = VLENS_ERR_MMAP;
#endif

    while (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&d->req_slot, __ATOMIC_ACQUIRE) == 0u) break;
        vl_worker_step_once(d, sc);
        vl_sleep_ms(50u); /* 20 Hz crisp LiveView focus-bar sampling */
    }

    vl_restore_stock_ibis(d);
#ifndef HOST_TEST
    if (sc) vl_anon_munmap(d, sc, VL_SCRATCH_BYTES);
#endif
    d->active_slot = 0u;
    d->sharp_pct   = 0u;
    vlens_gauge_reset((struct vlens_sharp_gauge *)&d->gauge);
    vl_sync_hud(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->req_slot, __ATOMIC_ACQUIRE) == 0u) {
        vl_clear_natv();
    }
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, VL_WORKER_STOPPED, __ATOMIC_SEQ_CST);
    /* Dekker race guard: re-enter if a new lens slot was committed during teardown! */
    if (!__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) &&
        __atomic_load_n(&d->req_slot, __ATOMIC_SEQ_CST) != 0u) {
        u32 exp = VL_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &exp, VL_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            goto restart_worker;
        }
    }
    return (void *)0;
}

#ifndef HOST_TEST
static void vl_ensure_worker(volatile struct vlens_data *d) {
    u32 exp = VL_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, VL_WORKER_STARTING,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return;
    }
    dlsym_t sym = vl_get_dlsym();
    if (!sym) {
        d->err = VLENS_ERR_NO_DLSYM;
        __atomic_store_n(&d->worker_state, VL_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    pt_create_t       p_create = (pt_create_t)      sym((void *)0, "pthread_create");
    pt_attr_init_t    p_ainit  = (pt_attr_init_t)   sym((void *)0, "pthread_attr_init");
    pt_attr_setint_t  p_detach = (pt_attr_setint_t) sym((void *)0, "pthread_attr_setdetachstate");
    pt_attr_setint_t  p_policy = (pt_attr_setint_t) sym((void *)0, "pthread_attr_setschedpolicy");
    pt_attr_destroy_t p_adest  = (pt_attr_destroy_t)sym((void *)0, "pthread_attr_destroy");
    if (!p_create) {
        d->err = VLENS_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, VL_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
    const void *ap = (const void *)0;
    if (p_ainit && p_detach && p_ainit(attr) == 0) {
        (void)p_detach(attr, 1); /* PTHREAD_CREATE_DETACHED */
        if (p_policy) (void)p_policy(attr, 0); /* SCHED_OTHER */
        ap = attr;
    }
    u64 tid = 0ULL;
    void *(*fn)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    int rc = p_create(&tid, ap, fn, (void *)0);
    if (ap && p_adest) (void)p_adest(attr);
    if (rc != 0) {
        d->err = VLENS_ERR_PTHREAD;
        __atomic_store_n(&d->worker_state, VL_WORKER_STOPPED, __ATOMIC_RELEASE);
    } else {
        d->worker_spawns++;
    }
}
#endif

/* =========================================================================
 * Sony AppFW Menu Callbacks (avail / lock-free get / set / commit / cond / putback)
 * ========================================================================= */
VLENS_SEC(".text.1avail")
u32 vlens_avail(void) {
    volatile struct vlens_data *d = D();
#ifndef HOST_TEST
    vl_ensure_labels(d);
#else
    (void)d;
#endif
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% Lock-Free get(): 0 svc, 0 bl, 0 blr! Exact 0..7 match to stock idx60! */
VLENS_SEC(".text.2get")
u32 vlens_get(void) {
    volatile struct vlens_data *d = D();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= VLENS_NROWS) return st - 1u;
    u32 r = __atomic_load_n(&d->ui_row, __ATOMIC_ACQUIRE);
    return (r < VLENS_NROWS) ? r : 0u;
}

VLENS_SEC(".text.3set")
u32 vlens_set(u32 raw_val) {
    volatile struct vlens_data *d = D();
    if (!d) return 1u;
    if (raw_val < VLENS_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

VLENS_SEC(".text.4commit")
u32 vlens_commit(u32 alias) {
    volatile struct vlens_data *d = D();
    if (!d) return 0u;
#ifndef HOST_TEST
    vl_ensure_labels(d);
#endif
    vl_ensure_bank(d);

    u32 st  = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row = vl_alias_to_row((int)alias);
    if (row >= VLENS_NROWS && st >= 1u && st <= VLENS_NROWS) row = st - 1u;
    if (row >= VLENS_NROWS) return 0u;

    d->commits++;
    d->last = VLENS_ALIASES[row];
    d->err  = VLENS_ERR_NONE;
    __atomic_store_n(&d->ui_row, row, __ATOMIC_RELEASE);

    if (row == 0u) {
        __atomic_store_n(&d->req_slot, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
        vl_clear_natv();
        vlens_format_lens_toast((char *)d->toast_buf, (const struct vlens_profile *)0);
        vl_post_toast(UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u, (const char *)d->toast_buf);
    } else {
        u32 slot = row; /* Rows 1..6 -> Slots 1..6 */
        if (row == 7u) {
            /* Row 7 accesses Slot 7 & Slot 8 (alternating on repeat press) + forces LENSES.CFG reload! */
            slot = (d->row7_toggle == 0u) ? 7u : 8u;
            d->row7_toggle ^= 1u;
            __atomic_store_n(&d->sd_reload_req, 1u, __ATOMIC_RELEASE);
        } else if (d->sd_slots_loaded == 0u && d->fsys_inited == 0u) {
            /* Auto-load SD LENSES.CFG once on first activation */
            __atomic_store_n(&d->sd_reload_req, 1u, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&d->req_slot, slot, __ATOMIC_RELEASE);
        __atomic_add_fetch(&d->req_seq, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
        vl_publish_natv_slot((const struct vlens_profile *)&d->bank[slot - 1u]);
#ifndef HOST_TEST
        vl_ensure_worker(d);
#endif
    }
    vl_sync_hud(d);
    return 1u;
}

VLENS_SEC(".text.5cond")
u32 vlens_cond(void) {
    volatile struct vlens_data *d = D();
#ifndef HOST_TEST
    vl_ensure_labels(d);
#else
    (void)d;
#endif
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

/* Clean Level 38 Put-Back hook (invoked by reclaim_pb_loader.c @ H+0x34 BEFORE unhooking!) */
VLENS_SEC(".text.7putback")
void vlens_putback(void) {
    volatile struct vlens_data *d = D();
    if (!d) return;
    __atomic_store_n(&d->req_slot, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->ui_row,   0u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 30u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == VL_WORKER_STOPPED) break;
        vl_sleep_ms(20u);
    }
    vl_restore_stock_ibis(d);
    d->active_slot = 0u;
    d->sharp_pct   = 0u;
    vl_sync_hud(d);
    vl_clear_natv();
}
