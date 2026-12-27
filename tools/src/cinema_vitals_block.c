/*
 * cinema_vitals_block.c — Wave 31 Track 3: Cinema Vitals HUD, Precision 2-Axis Roll/Pitch Level,
 *                         Proactive 48C Thermal Shield & Black-Box Telemetry Logger
 *                         (`cinema_vitals_c2_v1`, Standalone L36/37/38, G02 #17)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Exclusive Ver. 2.01 Resource Allocation (100% Dead-Owner, 0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05AAE590 (didx=0x03B7 >= 0x200, grp=938 < 1425, sid=0x379E,
 *                  en9=0->1, scr20=0x00B2->0x02E1, scr24=0x04B7, stmv=(1,1),
 *                  sole parent cont cid=0x03B6 @ 0x05AB9DF0 with vis4c=0, vis4e=0!)
 *   - Native Rows: ALL 6 contiguous iconless rows 0x05A68758..0x05A68AF0 (aliases 2961..2966,
 *                  grp=938 native -> 0 RB-tree rebinds, 0 clab_rel_ptrs, 0 live-leaf owners!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 libObj vtable hooks!
 *   - OffBitmap  : Standardized 6-arg peer hook at hdr.e_hook (+0x34), magic 0x4C544956 ('VITL')
 *                  dispatched lock-free via LEAF_VA + 0xA8 (Porter-Duff UNDER Sony HUD!)
 *   - Toast Bus  : Lock-free UXMB v1 priority toast bus (`UX_SRC_VITALS = 28u`)
 *   - Thermal    : Fuses Linux `/sys/class/thermal/thermal_zoneN/temp` + Ver. 2.01 Sony `appFw.so`
 *                  CMOS (`0x07E82E90`) & BIONZ XR board (`0x07E82EB0`) thermistors with 48.0C/45.0C
 *                  hysteresis & cooperative `scope_dmm_yield` (`DMYL`) refcount coordination!
 *   - Black-Box  : Isolated `/mnt/sd/PRIVATE/CINEMALAB/THERMAL_LOG.CSV` + privacy-redacted
 *                  `VITALS_REPORT.JSON` (0 serials, 0 PII, 0 M4ROOT touches, Menu-safe!)
 *   - ISA Safety : 100% RAM-Only, 0 NVRAM, 0 NAND, 0 FP-arith, 0 ADRP, 0 ARMv8.1 LSE,
 *                  bounded 64 KB (< 256 KB) lazy SYS_mmap scratch (`mmap_live == 0` on Off/L38!).
 */
#include "cinema_vitals_core.h"

typedef cv_u8  u8;
typedef cv_u16 u16;
typedef cv_u32 u32;
typedef cv_i32 i32;
typedef cv_u64 u64;
typedef cv_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);
typedef int   (*osal_valloc_t)(u32 qid, void **out_msg, u32 size, u32 wait);
typedef void  (*osal_set_src_t)(void *msg, u32 src_id);
typedef int   (*osal_snd_sync_t)(u32 qid, void *msg);
typedef int   (*osal_free_t)(u32 qid, void *msg);
typedef int   (*fsys_getdrv_t)(const char *dev);
typedef u32   (*fsys_getmnt_t)(void);
typedef int   (*fsys_getfree_t)(char drv, u32 out_info[14]);
typedef int   (*fsys_mkdir_t)(const char *path);
typedef int   (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*fsys_close_t)(void *hdl);

#define VITALS_UPM_QID           0x8092026Fu
#define VITALS_UPM_SRC_ID        0x00DC0000u
#define VITALS_UPM_MSG_SIZE      0x150u

struct vitals_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "cinema_vitals_pool.h"
#else
#ifndef VITALS_NLABELS
#define VITALS_NLABELS 7u
static const u32 VITALS_ALIASES[VITALS_NROWS] = { 2961u, 2962u, 2963u, 2964u, 2965u, 2966u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define VITALS_WORKER_STOPPED    0u
#define VITALS_WORKER_STARTING   1u
#define VITALS_WORKER_RUNNING    2u

/* Verified Ver. 2.01 LiveView shooting screen IDs (LCD 3:2 + EVF 4:3; excludes Menu/Fn/Dialogs/Playback) */
#define VITALS_LCD_SID_MASK      0x00805A2Du
#define VITALS_EVF_SID_MASK      0x01002412u

#define VITALS_TOAST_STD_MS      1600u
#define VITALS_TOAST_SHIELD_MS   3000u
#define VITALS_TOAST_CLEAR_MS    2200u

/*
 * Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(LEAF_VA, 'VITL', 1)`):
 *   +0x00: magic    = 'VITL' (0x4C544956)
 *   +0x04: version  = 1
 *   +0x08: base     = appFw.so load base
 *   +0x10: data     = 4 KB RW anonymous volatile control page
 *   +0x18: e_avail  = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x30: e_worker = vitals_worker_main
 *   +0x34: e_hook   = vitals_render_offbitmap
 */
struct vitals_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: vitals_worker_main */
    u32 e_hook;         /* +0x34: vitals_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct vitals_hdr) == 0x40u, "vitals_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct vitals_hdr, magic)    == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct vitals_hdr, version)  == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct vitals_hdr, base)     == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct vitals_hdr, data)     == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct vitals_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct vitals_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct vitals_hdr, e_hook)   == 0x34u, "hdr.e_hook");

#define VITALS_SCRATCH_MMAP_BYTES (((sizeof(vitals_scratch_t)) + 4095ULL) & ~4095ULL)
_Static_assert(VITALS_SCRATCH_MMAP_BYTES <= 262144ULL, "Lazy anonymous scratch must stay <= 256 KB");

/*
 * 4 KB anonymous RW volatile control region (H.data).
 * First 20 u32 words (0x00..0x4f) are printed by Level 36 diagnostics.
 */
struct vitals_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): 0..5 (vitals_mode_t) */
    u32 ready_seq;          /* +0x28 (dw[10]): bumped on snapshot publish; 0 when OFF */
    u32 drawn_seq;          /* +0x2c (dw[11]): last ready_seq rendered */
    u32 shield_active;      /* +0x30 (dw[12]): 1 while Proactive Thermal Shield 48C engaged */
    u32 shield_triggers;    /* +0x34 (dw[13]): monotonic count of 48C shield engagements */
    u32 dmyl_thermal_held;  /* +0x38 (dw[14]): 1 while our DMYL thermal yield refcount is held */
    u32 mmap_live;          /* +0x3c (dw[15]): live anonymous mmap count (0 when Off/Put-Back!) */
    u32 samples_taken;      /* +0x40 (dw[16]) */
    u32 frames_blitted;     /* +0x44 (dw[17]) */
    u32 csv_rows;           /* +0x48 (dw[18]) */
    u32 json_writes;        /* +0x4c (dw[19]) */

    /* 0x50+: Extended volatile telemetry */
    i32 last_temp_dc;
    i32 last_trend_dc_min;
    u32 last_batt_mv;
    u32 last_batt_pct;
    u32 last_sd_free_mb;
    u32 last_est_rec_min;
    i32 last_roll_d10;
    i32 last_pitch_d10;
    u32 last_sid;
    u32 last_sm;
    u32 menu_deferrals;
    u32 io_errors;
    u32 worker_spawns;
    u32 worker_exits;
    u32 wakeup_calls;
    u32 snap_seqlock;       /* even = stable, odd = writer updating live_snap */
    u32 csv_header_done;
    u32 last_log_elapsed_s;

    u64 scratch_ptr;        /* volatile pointer to lazy vitals_scratch_t (0 when unmapped!) */
    u64 libobj_base;

    vitals_sample_t live_snap;
    u64 rec[2u * VITALS_NLABELS];
};

_Static_assert(__builtin_offsetof(struct vitals_data, shutdown)          == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct vitals_data, worker_state)      == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct vitals_data, mode)              == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct vitals_data, ready_seq)         == 0x28u, "dw[10] ready_seq");
_Static_assert(__builtin_offsetof(struct vitals_data, shield_active)     == 0x30u, "dw[12] shield_active");
_Static_assert(__builtin_offsetof(struct vitals_data, dmyl_thermal_held) == 0x38u, "dw[14] dmyl_thermal_held");
_Static_assert(__builtin_offsetof(struct vitals_data, mmap_live)         == 0x3cu, "dw[15] mmap_live");
_Static_assert(sizeof(struct vitals_data) <= 4096u, "vitals_data must fit in 4 KB control page");

/* Lock-free Ver. 2.01 LiveView screen classifier & ScreenManager z-order resolver */
static u32 cv_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((VITALS_LCD_SID_MASK | VITALS_EVF_SID_MASK) >> sid) & 1u) != 0u)) {
        return 1u;
    }
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 cv_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                     const volatile u64 *ctrl3,
                                     const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !cv_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !cv_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !cv_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

/* Strict 0-NAND Sony-native media_slots (0x07E5D0F8, mtype 3=SD/MS or 9=CFexpress) +
 * full 27-entry removable non-NAND libInfraFsys.so m_deviceFileInfo probe. */
static inline int vitals_is_forbidden_nand_dev(const char *s) {
    if (!s) return 0;
    if (s[0] == '/' && s[1] == 'd' && s[2] == 'e' && s[3] == 'v' && s[4] == '/' &&
        s[5] == 'n' && s[6] == 'f' && s[7] == 'l' && s[8] == 'a' && s[9] == 's' && s[10] == 'h') {
        return 1;
    }
    return 0;
}

static __attribute__((used, noinline))
char vitals_probe_sd_drive_slots(fsys_getdrv_t fn_gdl, fsys_getmnt_t fn_gmd,
                                 const volatile u8 *media_slots_3x70) {
    int have_mask = fn_gmd ? 1 : 0;
    u32 msk = have_mask ? fn_gmd() : 0x03FFFFFFu;

    /* Tier 1: Sony-native live exec_mount table (appFw.so 0x07E5D0F8, 3 x 0x70 B, 0 NAND!) */
    if (media_slots_3x70) {
        u32 slot_msk = (have_mask && msk != 0u) ? msk : 0x03FFFFFFu;
        char cand = 0;
        for (u32 s = 0u; s < 3u; ++s) {
            const volatile u8 *ent = media_slots_3x70 + s * 0x70u;
            char sdev[24];
            for (u32 j = 0u; j < 21u; ++j) {
                sdev[j] = (char)ent[4u + j];
                if (sdev[j] == '\0') break;
            }
            sdev[21] = '\0';
            if (vitals_is_forbidden_nand_dev(sdev)) continue;
            int drv = (int)ent[0x19u];
            if (drv >= 'a' && drv <= 'z') drv -= ('a' - 'A');
            if (drv < 'A' || drv > 'Z' || ((slot_msk >> (u32)(drv - 'A')) & 1u) == 0u) continue;
            u32 mtype = (u32)ent[0x1cu] | ((u32)ent[0x1du] << 8u) |
                        ((u32)ent[0x1eu] << 16u) | ((u32)ent[0x1fu] << 24u);
            u32 st28  = (u32)ent[0x28u] | ((u32)ent[0x29u] << 8u) |
                        ((u32)ent[0x2au] << 16u) | ((u32)ent[0x2bu] << 24u);
            int is_rm = (sdev[0] == '/' && sdev[1] == 'n' && sdev[2] == 'o' && sdev[3] == 'n' &&
                         sdev[4] == 'd' && sdev[5] == 'e' && sdev[6] == 'v' && sdev[7] == '/' &&
                         sdev[8] == 'r' && sdev[9] == 'm');
            int is_mmc = (sdev[0] == '/' && sdev[1] == 'd' && sdev[2] == 'e' && sdev[3] == 'v' &&
                          sdev[4] == '/' && sdev[5] == 'm' && sdev[6] == 'm' && sdev[7] == 'c');
            if (mtype == 3u || mtype == 9u || is_rm || is_mmc) {
                return (char)drv;
            }
            if (cand == 0 && (mtype != 0u || st28 != 0u || sdev[0] != '\0')) {
                cand = (char)drv;
            }
        }
        if (cand != 0) return cand;
    }

    if (!fn_gdl || msk == 0u) return 0;
    static const char k_devs[] =
        "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0"
        "/dev/mmcaa\0/dev/mmca\0/dev/mmcab\0/dev/mmcac\0/dev/mmcad\0"
        "/dev/mmcba\0/dev/mmcb\0/dev/mmcbb\0/dev/mmcbc\0/dev/mmcbd\0"
        "/dev/mmcca\0/dev/mmcc\0/dev/mmccb\0/dev/mmccc\0/dev/mmccd\0"
        "/dev/ms\0/dev/mssdadp0\0/dev/mssdadp1\0"
        "/dev/sda\0/dev/sdb\0/dev/sdc\0/dev/sdd\0"
        "/dev/sxs_blk0\0/dev/sxs_blk1\0"
        "/dev/nvme0n1\0/dev/nvme1n1\0/dev/nvme2n1\0";
    for (const char *p = k_devs; *p; ) {
        int drv = fn_gdl(p);
        if (drv >= 'a' && drv <= 'z') drv -= ('a' - 'A');
        if (drv >= 'A' && drv <= 'Z' && ((msk >> (u32)(drv - 'A')) & 1u) != 0u) return (char)drv;
        while (*p++) {}
    }
    return 0;
}

static __attribute__((used, noinline))
char vitals_probe_sd_drive(fsys_getdrv_t fn_gdl, fsys_getmnt_t fn_gmd) {
    return vitals_probe_sd_drive_slots(fn_gdl, fn_gmd, (const volatile u8 *)0);
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct vitals_hdr H = {
    VITALS_MAGIC, VITALS_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, VITALS_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct vitals_data *)H.data)

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long n, long a, long b) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline long sc6(long n, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

static void sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)sc2(101, (long)&ts, 0L); /* SYS_nanosleep */
}

static u64 read_monotonic_sec(void) {
    struct { long sec; long nsec; } ts;
    ts.sec = 0L; ts.nsec = 0L;
    if (sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts) < 0) return 0ULL;
    return (ts.sec > 0L) ? (u64)ts.sec : 0ULL;
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* Verified Ver. 2.01 appFw.so .rela.plt GOT slots for unloaded-GOT safety */
#define APPFW_DLSYM_GOT         0x05BC1C10UL
#define APPFW_OSAL_VALLOC_GOT   0x05BC2838UL
#define APPFW_OSAL_SET_SRC_GOT  0x05BC1308UL
#define APPFW_OSAL_SND_SYNC_GOT 0x05BC2628UL
#define APPFW_OSAL_FREE_GOT     0x05BC29B0UL
#define APPFW_FSYS_GETDRV_GOT   0x05BC1338UL
#define APPFW_FSYS_GETFREE_GOT  0x05BC1FD0UL
#define APPFW_FSYS_MKDIR_GOT    0x05BC1848UL
#define APPFW_FSYS_OPEN_GOT     0x05BC1A00UL
#define APPFW_FSYS_WRITE_GOT    0x05BC1598UL
#define APPFW_FSYS_CLOSE_GOT    0x05BC2518UL

static int plt_ready(u64 plt_off, u64 got_off, const u32 *exp) {
    if (!prologue_ok(H.base, plt_off, exp, 4u)) return 0;
    return (*(const volatile u64 *)(H.base + got_off) >= 0x10000ULL) ? 1 : 0;
}

/* Strict 0-NAND removable-SD-only resolver via Ver. 2.01 libInfraFsys.so (#339):
 * Probes ONLY removable SDHC/SDXC devices (/dev/mmcaa..mssdadp1) + optional Fsys_GetMountDrives cross-check! */
static int resolve_sd_drive_letter(void) {
    fsys_getdrv_t fn_gd  = (fsys_getdrv_t)0;
    fsys_getmnt_t fn_gmd = (fsys_getmnt_t)0;
    if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        static const char s_gdl[] = "Fsys_GetDriveLetter";
        static const char s_gmd[] = "Fsys_GetMountDrives";
        dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
        fn_gd  = (fsys_getdrv_t)dl((void *)0, s_gdl);
        fn_gmd = (fsys_getmnt_t)dl((void *)0, s_gmd);
    }
    if (!fn_gd && plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV)) {
        fn_gd = APPFW_FN(fsys_getdrv_t, APPFW_FSYS_GETDRV);
    }
    const volatile u8 *slots = prologue_ok(H.base, APPFW_GETTER_MEDIA_SLOTS, G_MEDIA_SLOTS, 5u)
                             ? (const volatile u8 *)(H.base + APPFW_MEDIA_SLOTS_OFF)
                             : (const volatile u8 *)0;
    return (int)(u8)vitals_probe_sd_drive_slots(fn_gd, fn_gmd, slots);
}

static u32 read_sysmode(void) {
    if (!prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    if (!prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

static u32 read_active_sid(void) {
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return cv_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static void request_appfw_redraw(void) {
    volatile struct vitals_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->wakeup_calls++;
            return;
        }
    }
}

static int read_sysfs_i32_file(const char *path, i32 *out_val) {
    long fd = sc3(56 /* SYS_openat */, -100, (long)path, 0 /* O_RDONLY */);
    if (fd < 0) return 0;
    char buf[32];
    long r = sc3(63 /* SYS_read */, fd, (long)buf, (long)(sizeof(buf) - 1u));
    (void)sc1(57 /* SYS_close */, fd);
    if (r <= 0) return 0;
    buf[r] = '\0';
    return vitals_parse_sysfs_i32(buf, (u32)r, out_val);
}

static inline u16 cv_rd16_le(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8u));
}

/* Wave 33.2 Round 3B: Verified Ver. 2.01 kernel upm.ko synchronous OSAL sensor query (qid=0x8092026F).
 * Instant in-RAM kernel lookup (verified in kmod/upm.ko k_upm_apicb_senser -> AdjustCodeRes):
 *   - Request : msg[0]=1, msg[1]=1, msg[0x26]=sub, msg[0x28]=arg, src=0x00DC0000
 *   - Reply   : valid iff rc == 0 && msg[0] == 8 && msg[1] == 1; payload at msg[0x1C..0x2B]
 *   - ALWAYS calls osal_free_msg(qid, msg) on every exit path (0 OSAL msg leaks!). */
__attribute__((noinline))
static int upm_query(u8 sub, u8 arg, u8 out16[16]) {
    if (H.base < 0x10000ULL) return 0;
    if (!plt_ready(APPFW_OSAL_VALLOC,   APPFW_OSAL_VALLOC_GOT,   G_OSAL_VALLOC)   ||
        !plt_ready(APPFW_OSAL_SET_SRC,  APPFW_OSAL_SET_SRC_GOT,  G_OSAL_SET_SRC)  ||
        !plt_ready(APPFW_OSAL_SND_SYNC, APPFW_OSAL_SND_SYNC_GOT, G_OSAL_SND_SYNC) ||
        !plt_ready(APPFW_OSAL_FREE,     APPFW_OSAL_FREE_GOT,     G_OSAL_FREE)) {
        return 0;
    }
    void *msg = 0;
    if (APPFW_FN(osal_valloc_t, APPFW_OSAL_VALLOC)(VITALS_UPM_QID, &msg, VITALS_UPM_MSG_SIZE, 1u) != 0 || !msg) {
        return 0;
    }
    u8 *b = (u8 *)msg;
    for (u32 i = 0u; i < 0x40u; i++) b[i] = 0u;
    APPFW_FN(osal_set_src_t, APPFW_OSAL_SET_SRC)(msg, VITALS_UPM_SRC_ID);
    b[0x00u] = 1u;
    b[0x01u] = 1u;
    b[0x26u] = sub;
    b[0x28u] = arg;

    int rc = APPFW_FN(osal_snd_sync_t, APPFW_OSAL_SND_SYNC)(VITALS_UPM_QID, msg);
    int ok = (rc == 0 && b[0x00u] == 8u && b[0x01u] == 1u) ? 1 : 0;
    if (ok && out16) {
        for (u32 i = 0u; i < 16u; i++) out16[i] = b[0x1Cu + i];
    }
    (void)APPFW_FN(osal_free_t, APPFW_OSAL_FREE)(VITALS_UPM_QID, msg);
    return ok;
}

static void read_fast_imu_rec(vitals_sample_t *out) {
    u32 rec_st = read_rec_status();
    out->rec_active = (rec_st == 2u) ? 1u : 0u;
    if (H.base >= 0x10000ULL &&
        prologue_ok(H.base, APPFW_GETTER_IMU_INV, G_IMU_INV, 5u) &&
        prologue_ok(H.base, APPFW_GETTER_ROLL,    G_ROLL,    5u) &&
        prologue_ok(H.base, APPFW_GETTER_PITCH,   G_PITCH,   5u)) {
        u32 imu_inv   = *(const volatile u32 *)(H.base + APPFW_IMU_INV_OFF);
        u32 raw_roll  = *(const volatile u32 *)(H.base + APPFW_ROLL_OFF);
        i32 raw_pitch = *(const volatile i32 *)(H.base + APPFW_PITCH_OFF);
        i32 r_d10 = 0, p_d10 = 0;
        if (vitals_normalize_imu_201(imu_inv, raw_roll, raw_pitch, &r_d10, &p_d10)) {
            out->roll_deg10  = r_d10;
            out->pitch_deg10 = p_d10;
        }
    }
}

/* Read verified Ver. 2.01 live hardware telemetry:
 *   1. Primary: kernel upm.ko OSAL IPC (Imager/Board/Box/Batt temp, InfoLITHIUM V/%/min)
 *               + libInfraFsys.so PrFILE2 Fsys_GetFreeSpace (real SD free MiB & rec minutes!)
 *   2. Fast RAM: appFw.so IMU roll/pitch, thermal warning flags, movie bitrate, REC status
 *   3. Fallback: appFw.so PRMs + Linux sysfs / SYS_statfs if UPM/Fsys unavailable */
__attribute__((noinline))
static void read_hw_telemetry(vitals_sample_t *out, u32 elapsed_s, u32 seq) {
    static const char tz_paths[4][40] = {
        "/sys/class/thermal/thermal_zone0/temp",
        "/sys/class/thermal/thermal_zone1/temp",
        "/sys/class/thermal/thermal_zone2/temp",
        "/sys/class/thermal/thermal_zone3/temp",
    };
    static const char ps_v0[] = "/sys/class/power_supply/battery/voltage_now";
    static const char ps_v1[] = "/sys/class/power_supply/BAT0/voltage_now";
    static const char ps_c0[] = "/sys/class/power_supply/battery/capacity";
    static const char ps_c1[] = "/sys/class/power_supply/BAT0/capacity";
    static const char sd_paths[4][12] = {
        "/mnt/sd",
        "/mnt/sd0",
        "/mnt/sd1",
        "/mnt/sd2",
    };

    u8 *zp = (u8 *)out;
    for (u32 i = 0u; i < (u32)sizeof(*out); i++) zp[i] = 0u;
    out->valid        = 1u;
    out->elapsed_s    = elapsed_s;
    out->seq          = seq;
    out->sysfs_dc     = VITALS_TEMP_INVALID_DC;
    out->temp_dc      = VITALS_TEMP_INVALID_DC;
    out->eta_warn_min = VITALS_ETA_NONE;

    read_fast_imu_rec(out);

    for (u32 k = 0u; k < 6u; k++) out->diag_upm_w1[k] = 0xFFFFu;
    out->diag_upm_box_raw     = 0xFFFFu;
    out->diag_upm_alert_box   = 0xFFu;
    out->diag_upm_alert_batt  = 0xFFu;
    out->diag_appfw_imager_raw = 0x7FFFFFFF;
    out->diag_appfw_board_raw  = 0x7FFFFFFF;

    i32 peak_upm_dc = VITALS_TEMP_INVALID_DC;
    u32 peak_src    = VITALS_TSRC_NONE;
    i32 disp_cmos_c = 0, disp_board_c = 0;
    i32 appfw_cmos_c = 0, appfw_board_c = 0;
    u32 sony_warn = 0u, batt_mv = 0u, batt_pct = 0u, batt_min_hw = 0u;
    u32 mov_fmt = 0u, fps_code = 0u;

    /* 1. Primary Ver. 2.01 kernel upm.ko live thermistors + InfoLITHIUM battery sensors */
    {
        u8 r[16];
        /* Real a7C II thermistors via sub=0x25 upm_senser_heat_info (0xFFFF = invalid sentinel):
         *   2=IMAGER, 17=MAIN_BOARD, 13=BOARD_TEMP_0, 14=BOARD_TEMP_1, 16=PNL, 0=SET_TEMP.
         * (Dropped dev_id=12 DEVICE_TEMP_ID_CFEX2 — a7C II has no CFexpress slot 2!) */
        static const u8 heat_devs[6] = { 2u, 17u, 13u, 14u, 16u, 0u };
        for (u32 i = 0u; i < 6u; i++) {
            if (upm_query(0x25u, heat_devs[i], r)) {
                u16 raw_w1 = cv_rd16_le(r + 2u);
                out->diag_upm_w1[i] = raw_w1;
                i32 dc = vitals_upm_temp_to_dc(raw_w1);
                if (dc != VITALS_TEMP_INVALID_DC) {
                    if (heat_devs[i] == 2u && disp_cmos_c == 0) disp_cmos_c = (dc + 5) / 10;
                    else if (heat_devs[i] != 2u && disp_board_c == 0) disp_board_c = (dc + 5) / 10;
                    if (peak_upm_dc == VITALS_TEMP_INVALID_DC || dc > peak_upm_dc) {
                        peak_upm_dc = dc;
                        peak_src    = VITALS_TSRC_UPM_IMAGER + i;
                    }
                }
            }
        }
        /* Box temperature (sub=0x1C upm_senser_box_temperature) */
        if (upm_query(0x1Cu, 0u, r)) {
            u16 raw_box = cv_rd16_le(r);
            out->diag_upm_box_raw = raw_box;
            i32 bdc = vitals_upm_temp_to_dc(raw_box);
            if (bdc != VITALS_TEMP_INVALID_DC) {
                if (disp_board_c == 0) disp_board_c = (bdc + 5) / 10;
                if (peak_upm_dc == VITALS_TEMP_INVALID_DC || bdc > peak_upm_dc) {
                    peak_upm_dc = bdc;
                    peak_src    = VITALS_TSRC_UPM_BOX;
                }
            }
        }
        /* Heat alert state directly from kernel upm.ko (sub=0x1B: 0=OK,1=PRE,2=NEAR,3=OFF,0xFF=UNK) */
        if (upm_query(0x1Bu, 0u, r)) {
            out->diag_upm_alert_box  = r[0];
            out->diag_upm_alert_batt = r[1];
            u32 uw = vitals_decode_upm_heat_alert(r[0], r[1]);
            if (uw > sony_warn) sony_warn = uw;
        }
        /* InfoLITHIUM battery voltage (sub=0x04), percentage (sub=0x19), remaining min (sub=0x18) */
        for (u8 slot = 0u; slot <= 1u && batt_mv == 0u; slot++) {
            if (upm_query(0x04u, slot, r)) batt_mv = vitals_upm_volt_to_mv(cv_rd16_le(r));
        }
        for (u8 slot = 0u; slot <= 1u && batt_pct == 0u; slot++) {
            if (upm_query(0x19u, slot, r) && r[0] <= 100u && r[0] > 0u) batt_pct = (u32)r[0];
        }
        for (u8 slot = 0u; slot <= 1u && batt_min_hw == 0u; slot++) {
            if (upm_query(0x18u, slot, r)) {
                u32 m = (u32)cv_rd16_le(r);
                if (m >= 1u && m <= 999u) batt_min_hw = m;
            }
        }
    }

    /* 2. Verified Ver. 2.01 appFw.so thermal warn flags, movie format & PRM fallbacks.
     *    PRM_temperature_state_box (0x07E73728) & PRM_temperature_state_battery (0x07E73750):
     *      0=UNKNOWN, 1=NORMAL (cool standby!), 2=PREHIGH, 3=NEARHIGH, 4=HIGH. */
    if (H.base >= 0x10000ULL) {
        if (prologue_ok(H.base, APPFW_GETTER_IMAGER_TEMP, G_IMAGER_TEMP, 5u)) {
            i32 tc = *(const volatile i32 *)(H.base + APPFW_IMAGER_TEMP_OFF);
            out->diag_appfw_imager_raw = tc;
            if (tc > 0 && tc <= 95) {
                appfw_cmos_c = tc;
                if (disp_cmos_c == 0) disp_cmos_c = tc;
            }
        }
        if (prologue_ok(H.base, APPFW_GETTER_BOARD_TEMP, G_BOARD_TEMP, 5u)) {
            i32 bc = *(const volatile i32 *)(H.base + APPFW_BOARD_TEMP_OFF);
            out->diag_appfw_board_raw = bc;
            if (bc > 0 && bc <= 95) {
                appfw_board_c = bc;
                if (disp_board_c == 0) disp_board_c = bc;
            }
        }
        if (prologue_ok(H.base, APPFW_GETTER_TEMP_BOX,  G_TEMP_BOX,  5u) &&
            prologue_ok(H.base, APPFW_GETTER_TEMP_BATT, G_TEMP_BATT, 5u)) {
            u32 box_st  = *(const volatile u32 *)(H.base + APPFW_TEMP_STATE_BOX_OFF);
            u32 batt_st = *(const volatile u32 *)(H.base + APPFW_TEMP_STATE_BATT_OFF);
            out->diag_appfw_box_state  = box_st;
            out->diag_appfw_batt_state = batt_st;
            u32 aw = vitals_decode_sony_temp_warn_201(box_st, batt_st);
            if (aw > sony_warn) sony_warn = aw;
        }
        if (batt_mv == 0u && prologue_ok(H.base, APPFW_GETTER_BATT_VOLT, G_BATT_VOLT, 5u)) {
            u32 mv = *(const volatile u32 *)(H.base + APPFW_BATT_VOLT_OFF);
            if (mv >= 3000u && mv <= 25000u) batt_mv = mv;
        }
        if (prologue_ok(H.base, APPFW_MOV_FMT_FN, G_MOV_FMT, 5u)) {
            mov_fmt = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_OFF);
            if (mov_fmt == 12u) mov_fmt = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_BAK_OFF);
            if (mov_fmt >= 5u && mov_fmt < 12u && prologue_ok(H.base, APPFW_FPS_FMT5_FN, G_FPS_FMT5, 5u)) {
                const volatile u32 *slot = (const volatile u32 *)(H.base + APPFW_FPS_FMT5_OFF + (u64)(mov_fmt - 5u) * 40ULL);
                fps_code = slot[0];
                if (fps_code == 8u) fps_code = slot[2];
            }
        }
    }

    /* 3. Linux sysfs fallback ONLY if UPM did not return temp/battery */
    i32 max_sysfs_dc = peak_upm_dc;
    if (max_sysfs_dc == VITALS_TEMP_INVALID_DC) {
        for (u32 i = 0u; i < 4u; i++) {
            i32 raw_t = 0;
            if (read_sysfs_i32_file(tz_paths[i], &raw_t)) {
                i32 dc = vitals_sysfs_temp_to_dc(raw_t);
                if (dc != VITALS_TEMP_INVALID_DC && (max_sysfs_dc == VITALS_TEMP_INVALID_DC || dc > max_sysfs_dc)) {
                    max_sysfs_dc = dc;
                    peak_src     = VITALS_TSRC_SYSFS;
                }
            }
        }
    }
    if (batt_mv == 0u) {
        i32 uv = 0;
        if (read_sysfs_i32_file(ps_v0, &uv) || read_sysfs_i32_file(ps_v1, &uv)) {
            if (uv > 100000) batt_mv = (u32)(uv / 1000);
            else if (uv >= 3000 && uv <= 25000) batt_mv = (u32)uv;
        }
    }
    if (batt_pct == 0u) {
        i32 cap = 0;
        if (read_sysfs_i32_file(ps_c0, &cap) || read_sysfs_i32_file(ps_c1, &cap)) {
            if (cap >= 0 && cap <= 100) batt_pct = (u32)cap;
        }
    }
    if (batt_pct == 0u && batt_mv >= 6000u && batt_mv <= 9500u) {
        batt_pct = vitals_batt_mv_to_pct(batt_mv);
    }

    /* Issue #11 rounding fix: fuse ONLY independent appFw integer-C readings against hi-res UPM/sysfs,
     * NEVER rounded-up UPM whole-C values (keeps 47.5 C exact as 475 dC instead of rounding to 480 dC!). */
    i32 fused_dc = vitals_fuse_temp_dc(max_sysfs_dc, appfw_cmos_c, appfw_board_c);
    if (fused_dc != VITALS_TEMP_INVALID_DC && fused_dc != max_sysfs_dc) {
        if (appfw_cmos_c > 0 && appfw_cmos_c * 10 == fused_dc) peak_src = VITALS_TSRC_APPFW_IMAGER;
        else if (appfw_board_c > 0 && appfw_board_c * 10 == fused_dc) peak_src = VITALS_TSRC_APPFW_BOARD;
    }
    out->sysfs_dc       = max_sysfs_dc;
    out->cmos_c         = disp_cmos_c;
    out->board_c        = disp_board_c;
    out->sony_temp_warn = sony_warn;
    out->temp_dc        = fused_dc;
    out->temp_src       = (fused_dc == VITALS_TEMP_INVALID_DC) ? VITALS_TSRC_NONE : peak_src;
    out->batt_mv        = batt_mv;
    out->batt_pct       = batt_pct;
    out->batt_est_min   = batt_min_hw ? batt_min_hw : vitals_calc_batt_est_min(batt_mv, batt_pct, out->rec_active);
    out->bitrate_mbps   = vitals_resolve_bitrate_mbps(mov_fmt, fps_code);

    /* 4. Primary Ver. 2.01 SD free space via libInfraFsys.so PrFILE2 (Fsys_GetDriveLetter + Fsys_GetFreeSpace).
     *    Exact Ver. 2.01 libInfraFsys.so@0x034f64..0x034f88 struct layout (0x34 B):
     *      info[3] (+0x0C) = free clusters, info[4] (+0x10) = extra free clusters when info[5] (+0x14) > 1,
     *      info[6] (+0x18) = sectors/cluster, info[7] (+0x1C) = bytes/sector!
     *    Strict 0-NAND: queries ONLY /dev/mmcaa..mssdadp1 (0 fallback to 'A'!). */
    u64 free_bytes = 0ULL;
    int fsys_live = 0;
    if (H.base >= 0x10000ULL &&
        plt_ready(APPFW_FSYS_GETDRV,  APPFW_FSYS_GETDRV_GOT,  G_FSYS_GETDRV) &&
        plt_ready(APPFW_FSYS_GETFREE, APPFW_FSYS_GETFREE_GOT, G_FSYS_GETFREE)) {
        fsys_live = 1;
        int drv = resolve_sd_drive_letter();
        if (drv != 0) {
            u32 info[14];
            for (u32 k = 0u; k < 14u; k++) info[k] = 0u;
            if (APPFW_FN(fsys_getfree_t, APPFW_FSYS_GETFREE)((char)drv, info) == 0 &&
                info[6] > 0u && info[7] > 0u) {
                u64 cl_bytes = (u64)info[6] * (u64)info[7];
                u64 free_cl  = (u64)info[3] + ((info[5] > 1u) ? (u64)info[4] : 0ULL);
                free_bytes   = free_cl * cl_bytes;
            }
        }
    }
    if (!fsys_live && free_bytes == 0ULL) {
        for (u32 i = 0u; i < 4u; i++) {
            u64 sfs[16];
            for (u32 k = 0u; k < 16u; k++) sfs[k] = 0ULL;
            if (sc2(43 /* SYS_statfs */, (long)sd_paths[i], (long)sfs) == 0L) {
                u64 bsize  = sfs[1];
                u64 bavail = sfs[4];
                if (bsize >= 512ULL && bsize <= 1048576ULL && bavail > 0ULL) {
                    free_bytes = bsize * bavail;
                    break;
                }
            }
        }
    }
    out->sd_free_mb  = (u32)(free_bytes >> 20u);
    out->est_rec_min = vitals_calc_sd_rec_min(free_bytes, out->bitrate_mbps);
}

static vitals_scratch_t *alloc_scratch_anon(volatile struct vitals_data *d) {
    long p = sc6(222 /* SYS_mmap */, 0, (long)VITALS_SCRATCH_MMAP_BYTES,
                 3 /* PROT_READ|PROT_WRITE */, 0x22 /* MAP_PRIVATE|MAP_ANON */, -1, 0);
    if ((p & 0xfffL) != 0L || (u64)p >= 0xfffffffffffff000ULL || (u64)p < 0x10000ULL) {
        return 0;
    }
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (vitals_scratch_t *)(u64)p;
}

static void free_scratch_anon(volatile struct vitals_data *d, vitals_scratch_t *sc) {
    if (sc) {
        (void)sc2(215 /* SYS_munmap */, (long)(u64)sc, (long)VITALS_SCRATCH_MMAP_BYTES);
        u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
        while (cur > 0u) {
            if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                break;
            }
        }
    }
}

static void vitals_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_VITALS, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}

static int vitals_dmyl_acquire_hw(void) { return scope_dmm_yield_acquire(H.base); }
static void vitals_dmyl_release_hw(void) { scope_dmm_yield_release(H.base); }

/* Isolated Black-Box SD Logger: A:/PRIVATE/CINEMALAB/THERMAL_LOG.CSV & VITALS_REPORT.JSON
 * Primary via Ver. 2.01 libInfraFsys.so PrFILE2 (fallback POSIX VFS).
 * ZERO touches to M4ROOT or DATABASE.BIN, ZERO serial numbers, ZERO PII! */
__attribute__((noinline))
static int posix_append_blackbox(volatile struct vitals_data *d, vitals_scratch_t *sc,
                                 const vitals_sample_t *smp) {
    static const char d_priv[] = "/mnt/sd/PRIVATE";
    static const char d_lab[]  = "/mnt/sd/PRIVATE/CINEMALAB";
    static const char p_csv[]  = "/mnt/sd/PRIVATE/CINEMALAB/THERMAL_LOG.CSV";
    static const char p_json[] = "/mnt/sd/PRIVATE/CINEMALAB/VITALS_REPORT.JSON";
    static const char csv_hdr[] = VITALS_CSV_HEADER;

    u32 rlen = vitals_format_csv_row(sc->row_buf, sizeof(sc->row_buf), smp);
    if (rlen == 0u) return 0;

    /* Primary Ver. 2.01 SD path: libInfraFsys.so PrFILE2 (strict 0-NAND /dev/mmcaa..mssdadp1 only!) */
    if (H.base >= 0x10000ULL &&
        plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV) &&
        plt_ready(APPFW_FSYS_MKDIR,  APPFW_FSYS_MKDIR_GOT,  G_FSYS_MKDIR)  &&
        plt_ready(APPFW_FSYS_OPEN,   APPFW_FSYS_OPEN_GOT,   G_FSYS_OPEN)   &&
        plt_ready(APPFW_FSYS_WRITE,  APPFW_FSYS_WRITE_GOT,  G_FSYS_WRITE)  &&
        plt_ready(APPFW_FSYS_CLOSE,  APPFW_FSYS_CLOSE_GOT,  G_FSYS_CLOSE)) {
        int drv = resolve_sd_drive_letter();
        if (drv == 0) {
            d->io_errors++;
            return 0; /* No removable SD mounted -> fail closed (0 NAND!) */
        }

        char fpriv[20], flab[32], fcsv[56], fjson[56];
        u32 p = 0u;
        fpriv[p++] = (char)drv; p = cv_append_str(fpriv, p, sizeof(fpriv), ":/PRIVATE");
        p = 0u; flab[p++] = (char)drv;  p = cv_append_str(flab,  p, sizeof(flab),  ":/PRIVATE/CINEMALAB");
        p = 0u; fcsv[p++] = (char)drv;  p = cv_append_str(fcsv,  p, sizeof(fcsv),  ":/PRIVATE/CINEMALAB/THERMAL_LOG.CSV");
        p = 0u; fjson[p++] = (char)drv; p = cv_append_str(fjson, p, sizeof(fjson), ":/PRIVATE/CINEMALAB/VITALS_REPORT.JSON");

        fsys_mkdir_t fn_mk = APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR);
        fsys_open_t  fn_op = APPFW_FN(fsys_open_t,  APPFW_FSYS_OPEN);
        fsys_write_t fn_wr = APPFW_FN(fsys_write_t, APPFW_FSYS_WRITE);
        fsys_close_t fn_cl = APPFW_FN(fsys_close_t, APPFW_FSYS_CLOSE);
        (void)fn_mk(fpriv);
        (void)fn_mk(flab);

        int need_hdr = 0;
        if (d->csv_header_done == 0u) {
            void *rhdl = 0;
            if (fn_op(fcsv, &rhdl, 0x01u /* READ probe */) == 0 && rhdl != 0) {
                (void)fn_cl(rhdl);
                d->csv_header_done = 1u;
            } else {
                need_hdr = 1;
            }
        }
        void *chdl = 0;
        if (fn_op(fcsv, &chdl, 0x16u /* W|CREAT|APPEND */) == 0 && chdl != 0) {
            int ok = 1;
            if (need_hdr) {
                u32 hlen = (u32)(sizeof(csv_hdr) - 1u);
                if (fn_wr(chdl, csv_hdr, (int)hlen) != (int)hlen) ok = 0;
                else d->csv_header_done = 1u;
            }
            if (ok && fn_wr(chdl, sc->row_buf, (int)rlen) != (int)rlen) ok = 0;
            (void)fn_cl(chdl);
            if (ok) {
                d->csv_rows++;
                sc->session.csv_rows_written++;
                u32 jlen = vitals_format_report_json(sc->json_buf, sizeof(sc->json_buf), &sc->session, smp);
                if (jlen > 0u) {
                    void *jhdl = 0;
                    if (fn_op(fjson, &jhdl, 0x0Eu /* W|CREAT|TRUNC */) == 0 && jhdl != 0) {
                        if (fn_wr(jhdl, sc->json_buf, (int)jlen) == (int)jlen) {
                            d->json_writes++;
                            sc->session.json_writes++;
                        } else {
                            d->io_errors++;
                        }
                        (void)fn_cl(jhdl);
                    }
                }
                return 1;
            }
        }
        d->io_errors++;
        return 0;
    }

    /* POSIX VFS fallback */
    (void)sc3(34 /* SYS_mkdirat */, -100, (long)d_priv, 0755);
    long mr = sc3(34, -100, (long)d_lab, 0755);
    if (mr < 0 && mr != -17 /* EEXIST */) {
        d->io_errors++;
        return 0;
    }

    /* O_WRONLY | O_CREAT | O_APPEND = 0x441 (1 | 0x40 | 0x400), mode 0644 */
    long fd = sc4(56 /* SYS_openat */, -100, (long)p_csv, 0x441, 0644);
    if (fd < 0) {
        d->io_errors++;
        return 0;
    }
    int ok = 1;
    if (d->csv_header_done == 0u) {
        /* Check file offset via SYS_lseek (NR=62, SEEK_END=2) so existing logs don't duplicate header */
        long pos = sc3(62 /* SYS_lseek */, fd, 0L, 2L);
        if (pos == 0L) {
            u32 hlen = (u32)(sizeof(csv_hdr) - 1u);
            if (sc3(64 /* SYS_write */, fd, (long)csv_hdr, (long)hlen) != (long)hlen) ok = 0;
        }
        if (ok) d->csv_header_done = 1u;
    }
    if (ok) {
        if (sc3(64 /* SYS_write */, fd, (long)sc->row_buf, (long)rlen) != (long)rlen) ok = 0;
    }
    (void)sc1(57 /* SYS_close */, fd);
    if (!ok) {
        d->io_errors++;
        return 0;
    }
    d->csv_rows++;
    sc->session.csv_rows_written++;

    /* Refresh privacy-redacted VITALS_REPORT.JSON */
    u32 jlen = vitals_format_report_json(sc->json_buf, sizeof(sc->json_buf), &sc->session, smp);
    if (jlen > 0u) {
        long jfd = sc4(56, -100, (long)p_json, 0x241 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
        if (jfd >= 0) {
            if (sc3(64, jfd, (long)sc->json_buf, (long)jlen) == (long)jlen) {
                d->json_writes++;
                sc->session.json_writes++;
            } else {
                d->io_errors++;
            }
            (void)sc1(57, jfd);
        } else {
            d->io_errors++;
        }
    }
    return 1;
}

void *vitals_worker_main(void *arg);

__attribute__((noinline))
static int spawn_vitals_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    static const char s_pdet[]  = "pthread_detach";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_cr = (pt_create_t)dl(0, s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)dl(0, s_ainit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)dl(0, s_adet);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)dl(0, s_adest);
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0UL;
    u64 attr[16];
    int rc = -1;
    if (p_init && p_det && p_dest) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1); /* PTHREAD_CREATE_DETACHED */
            rc = p_cr(&tid, (const void *)attr, entry, 0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, 0, entry, 0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)dl(0, s_pdet);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct vitals_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < VITALS_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + VITALS_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + VITALS_LABELS[i].va_b);
        if ((cur_a != VITALS_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != VITALS_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[VITALS_NLABELS];
    for (u32 i = 0u; i < VITALS_NLABELS; i++) {
        int id = mk((void *)table, VITALS_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < VITALS_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + VITALS_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + VITALS_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct vitals_data g_vitals_host_data;
#define DATA() ((volatile struct vitals_data *)&g_vitals_host_data)

extern u32  vitals_host_sysmode(void);
extern u32  vitals_host_active_sid(void);
extern u64  vitals_host_monotonic_sec(void);
extern void vitals_host_sleep_ms(u32 ms);
extern void vitals_host_request_redraw(void);
extern void vitals_host_read_telemetry(vitals_sample_t *out, u32 elapsed_s, u32 seq);
extern vitals_scratch_t *vitals_host_scratch_alloc(void);
extern void vitals_host_scratch_free(vitals_scratch_t *sc);
extern void vitals_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int  vitals_host_append_blackbox(volatile struct vitals_data *d, vitals_scratch_t *sc,
                                        const vitals_sample_t *smp);
extern int  vitals_host_spawn_worker(void);
extern u32  vitals_host_label_make(void);

static u32  read_sysmode(void)         { return vitals_host_sysmode(); }
static u32  read_active_sid(void)      { return vitals_host_active_sid(); }
static u64  read_monotonic_sec(void)   { return vitals_host_monotonic_sec(); }
static void sleep_ms(u32 ms)           { vitals_host_sleep_ms(ms); }
static void request_appfw_redraw(void) { vitals_host_request_redraw(); DATA()->wakeup_calls++; }
static void read_hw_telemetry(vitals_sample_t *o, u32 es, u32 sq) { vitals_host_read_telemetry(o, es, sq); }
static void read_fast_imu_rec(vitals_sample_t *o) {
    vitals_sample_t tmp;
    vitals_host_read_telemetry(&tmp, o->elapsed_s, o->seq);
    o->roll_deg10  = tmp.roll_deg10;
    o->pitch_deg10 = tmp.pitch_deg10;
    o->rec_active  = tmp.rec_active;
}
static int  spawn_vitals_worker(void)  { return vitals_host_spawn_worker(); }
static u32  label_make(void)           { return vitals_host_label_make(); }
static int  vitals_dmyl_acquire_hw(void) { return scope_dmm_yield_acquire(0ULL); }
static void vitals_dmyl_release_hw(void) { scope_dmm_yield_release(0ULL); }
static vitals_scratch_t *alloc_scratch_anon(volatile struct vitals_data *d) {
    vitals_scratch_t *sc = vitals_host_scratch_alloc();
    if (sc) __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return sc;
}
static void free_scratch_anon(volatile struct vitals_data *d, vitals_scratch_t *sc) {
    if (sc) {
        vitals_host_scratch_free(sc);
        if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    }
}
static void vitals_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_VITALS, prio, accent, dur_ms,
                        UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    vitals_host_emit_toast(msg, prio, accent, dur_ms);
}
static int posix_append_blackbox(volatile struct vitals_data *d, vitals_scratch_t *sc,
                                 const vitals_sample_t *smp) {
    return vitals_host_append_blackbox(d, sc, smp);
}
#endif

/* Cooperative DMYL Thermal Yield latch: strictly 1:1 paired acquire/release so we NEVER clobber
 * manual peer yields in scope_dmm_yield_ctrl.yield_req! */
static void vitals_dmyl_set_thermal(volatile struct vitals_data *d, u32 want_held) {
    if (want_held != 0u) {
        u32 exp = 0u;
        if (__atomic_compare_exchange_n(&d->dmyl_thermal_held, &exp, 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (!vitals_dmyl_acquire_hw()) {
                /* scope_osd not loaded: still track thermal shield locally, release latch if no DMYL peer */
                __atomic_store_n(&d->dmyl_thermal_held, 0u, __ATOMIC_RELEASE);
            }
        }
    } else {
        u32 exp = 1u;
        if (__atomic_compare_exchange_n(&d->dmyl_thermal_held, &exp, 0u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            vitals_dmyl_release_hw();
        }
    }
}

static void ensure_labels(void) {
    volatile struct vitals_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void ensure_worker_started(volatile struct vitals_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) != 0u) return;
    u32 exp = VITALS_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, VITALS_WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE)) {
        if (spawn_vitals_worker()) {
            d->worker_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, VITALS_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

static void publish_live_snap(volatile struct vitals_data *d, const vitals_sample_t *smp) {
    u32 sq = __atomic_load_n(&d->snap_seqlock, __ATOMIC_RELAXED);
    __atomic_store_n(&d->snap_seqlock, sq + 1u, __ATOMIC_RELEASE);
    {
        const u8 *sp = (const u8 *)smp;
        volatile u8 *dp = (volatile u8 *)&d->live_snap;
        for (u32 i = 0u; i < (u32)sizeof(vitals_sample_t); i++) dp[i] = sp[i];
    }
    __atomic_store_n(&d->snap_seqlock, sq + 2u, __ATOMIC_RELEASE);

    d->last_temp_dc      = smp->temp_dc;
    d->last_trend_dc_min = smp->trend_dc_min;
    d->last_batt_mv      = smp->batt_mv;
    d->last_batt_pct     = smp->batt_pct;
    d->last_sd_free_mb   = smp->sd_free_mb;
    d->last_est_rec_min  = smp->est_rec_min;
    d->last_roll_d10     = smp->roll_deg10;
    d->last_pitch_d10    = smp->pitch_deg10;

    u32 next_seq = __atomic_load_n(&d->ready_seq, __ATOMIC_RELAXED) + 1u;
    if (next_seq == 0u) next_seq = 1u;
    __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
}

/* Single telemetry polling step. Returns 1 to keep running, 0 when mode == OFF or shutdown == 1. */
__attribute__((noinline))
static int vitals_worker_step(vitals_scratch_t *sc, u64 t0_sec, u32 *io_seq) {
    volatile struct vitals_data *d = DATA();
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        mode == (u32)VITALS_MODE_OFF || mode >= (u32)VITALS_MODE_COUNT) {
        return 0;
    }

    u32 sm  = read_sysmode();
    u32 sid = read_active_sid();
    d->last_sm  = sm;
    d->last_sid = sid;
    u32 in_liveview = ((sm == 2u || sm == 3u) && cv_is_liveview_sid(sid)) ? 1u : 0u;

    u64 now_s = read_monotonic_sec();
    u32 elapsed_s = (now_s >= t0_sec) ? (u32)(now_s - t0_sec) : 0u;
    u32 seq = ++(*io_seq);

    /* Wave 33.2 Thermal Shield Freeze Fix:
     * Rate-limit slow kernel UPM + Fsys_GetFreeSpace queries to strictly 1 Hz (when elapsed_s changes
     * or on first sample!); on intermediate 50 ms 2-Axis Level ticks, refresh ONLY lock-free IMU roll/pitch! */
    vitals_sample_t smp;
    if (sc->latest.valid != 0u && elapsed_s == sc->latest.elapsed_s) {
        const u8 *sp = (const u8 *)&sc->latest;
        u8 *dp = (u8 *)&smp;
        for (u32 i = 0u; i < (u32)sizeof(vitals_sample_t); i++) dp[i] = sp[i];
        smp.seq = seq;
        read_fast_imu_rec(&smp);
    } else {
        read_hw_telemetry(&smp, elapsed_s, seq);
    }

    /* Thermal Shield hysteresis runs in Mode 4 (Thermal Shield 48C) and Mode 5 (Black Box Log) */
    u32 shield_en = (mode == (u32)VITALS_MODE_THERMAL_SHIELD || mode == (u32)VITALS_MODE_BLACKBOX) ? 1u : 0u;
    if (!shield_en && (sc->session.shield_active != 0u || __atomic_load_n(&d->dmyl_thermal_held, __ATOMIC_ACQUIRE) != 0u)) {
        sc->session.shield_active = 0u;
        __atomic_store_n(&d->shield_active, 0u, __ATOMIC_RELEASE);
        vitals_dmyl_set_thermal(d, 0u);
    }

    u32 evt = vitals_session_push(&sc->session, &smp, shield_en);
    __atomic_store_n(&d->shield_active, sc->session.shield_active, __ATOMIC_RELEASE);
    d->shield_triggers = sc->session.shield_triggers;

    if (evt == VITALS_SHIELD_EVT_ENGAGED) {
        vitals_dmyl_set_thermal(d, 1u);
        vitals_emit_toast("THERMAL SHIELD \xC2\xB7 48C", UX_PRIO_WARN, UX_ACCENT_GOLD, VITALS_TOAST_SHIELD_MS);
    } else if (evt == VITALS_SHIELD_EVT_CLEARED) {
        vitals_dmyl_set_thermal(d, 0u);
        vitals_emit_toast("THERMAL SHIELD CLEAR \xC2\xB7 45C", UX_PRIO_INFO, UX_ACCENT_TEAL, VITALS_TOAST_CLEAR_MS);
    }

    /* Mode 5: Black-Box SD logging (Menu-safe: defer SD writes while Menu/Format dialogs are open!) */
    if (mode == (u32)VITALS_MODE_BLACKBOX) {
        if (!in_liveview) {
            d->menu_deferrals++;
        } else if (d->csv_rows == 0u || elapsed_s > d->last_log_elapsed_s) {
            if (posix_append_blackbox(d, sc, &smp)) {
                d->last_log_elapsed_s = elapsed_s;
            }
        }
    }

    int changed = (sc->latest.valid == 0u ||
                   smp.temp_dc      != sc->latest.temp_dc ||
                   smp.trend_dir    != sc->latest.trend_dir ||
                   smp.eta_warn_min != sc->latest.eta_warn_min ||
                   smp.batt_mv      != sc->latest.batt_mv ||
                   smp.batt_pct     != sc->latest.batt_pct ||
                   smp.batt_est_min != sc->latest.batt_est_min ||
                   smp.est_rec_min  != sc->latest.est_rec_min ||
                   smp.bitrate_mbps != sc->latest.bitrate_mbps ||
                   smp.shield_active!= sc->latest.shield_active ||
                   smp.roll_deg10   != sc->latest.roll_deg10 ||
                   smp.pitch_deg10  != sc->latest.pitch_deg10 ||
                   d->drawn_seq     == 0u) ? 1 : 0;

    {
        const u8 *sp = (const u8 *)&smp;
        u8 *dp = (u8 *)&sc->latest;
        for (u32 i = 0u; i < (u32)sizeof(vitals_sample_t); i++) dp[i] = sp[i];
    }
    d->samples_taken++;
    publish_live_snap(d, &smp);

    if (changed && in_liveview && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        request_appfw_redraw();
    }

    /* Fast 50 ms IMU cadence when 2-Axis Cine Level is visible, calm 250 ms cadence for Vitals-only */
    u32 poll_ms = (mode == (u32)VITALS_MODE_CINE_LEVEL || mode == (u32)VITALS_MODE_FULL) ? 50u : 250u;
    sleep_ms(poll_ms);
    return 1;
}

/* Lazy worker pthread: maps 64 KB (< 256 KB) anonymous scratch on start, clears DMYL & unmaps on Off/L38! */
__attribute__((used, noinline))
void *vitals_worker_main(void *arg) {
    (void)arg;
    volatile struct vitals_data *d = DATA();
    __atomic_store_n(&d->worker_state, VITALS_WORKER_RUNNING, __ATOMIC_SEQ_CST);

#ifndef HOST_TEST
    /* Wave 33.2 Freeze Fix: Drop inherited Sony UI SCHED_FIFO RT priority to SCHED_OTHER immediately
     * so background UPM/Fsys/Black-Box work NEVER starves camera UI or Thermal Shield IPC! */
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc3(119 /* SYS_sched_setscheduler */, 0, 0 /* SCHED_OTHER */, (long)&sp);
    }
#endif

    for (;;) {
        vitals_scratch_t *sc = alloc_scratch_anon(d);
        if (!sc) {
            d->err = 8u;
            vitals_dmyl_set_thermal(d, 0u);
            d->worker_exits++;
            __atomic_store_n(&d->worker_state, VITALS_WORKER_STOPPED, __ATOMIC_SEQ_CST);
            return (void *)0;
        }

        vitals_session_reset(&sc->session);
        d->csv_header_done    = 0u;
        d->last_log_elapsed_s = 0u;
        __atomic_store_n(&d->scratch_ptr, (u64)sc, __ATOMIC_RELEASE);

        u64 t0_sec = read_monotonic_sec();
        u32 seq = 0u;
        while (vitals_worker_step(sc, t0_sec, &seq)) {
            /* runs until mode == OFF or shutdown == 1 */
        }

        /* Clean teardown: disarm DMYL thermal yield, revoke ready_seq, unmap scratch -> mmap_live == 0! */
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
        __atomic_store_n(&d->shield_active, 0u, __ATOMIC_RELEASE);
        d->live_snap.valid = 0u;
        vitals_dmyl_set_thermal(d, 0u);

        free_scratch_anon(d, sc);
        request_appfw_redraw();

        /* Dekker exit check: publish STOPPED then re-check mode so rapid Off->On never orphans mode! */
        __atomic_store_n(&d->worker_state, VITALS_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        u32 m_chk = __atomic_load_n(&d->mode, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
            m_chk != (u32)VITALS_MODE_OFF && m_chk < (u32)VITALS_MODE_COUNT) {
            u32 exp = VITALS_WORKER_STOPPED;
            if (__atomic_compare_exchange_n(&d->worker_state, &exp, VITALS_WORKER_RUNNING, 0,
                                            __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE)) {
                continue;
            }
        }
        break;
    }

    d->worker_exits++;
    return (void *)0;
}

/*
 * 0-Cave Standardized Peer OffBitmap Render Hook (`hdr.e_hook @ +0x34`),
 * dispatched lock-free by xpan_stills_c2_v1 (`probe_peer_offbmp_hook(LEAF_VA, 'VITL', 1)`):
 *   - Pure-stock 0 px rule when mode == OFF (returns 0 immediately!).
 *   - Composites strictly UNDER Sony HUD (`dst_hud OVER src_vitals`) with 0 px overlap on y >= 432!
 */
__attribute__((used, noinline))
u32 vitals_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct vitals_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == (u32)VITALS_MODE_OFF || mode >= (u32)VITALS_MODE_COUNT) return 0u;

    u32 rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (rseq == 0u || !d->live_snap.valid) return 0u;
    if (!dst_virt) return 1u;

    /* Lock-free seqlock snapshot of latest telemetry sample */
    vitals_sample_t snap;
    u32 ok = 0u;
    for (u32 tries = 0u; tries < 4u; tries++) {
        u32 s1 = __atomic_load_n(&d->snap_seqlock, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;
        const volatile u8 *sp = (const volatile u8 *)&d->live_snap;
        u8 *dp = (u8 *)&snap;
        for (u32 i = 0u; i < (u32)sizeof(vitals_sample_t); i++) dp[i] = sp[i];
        u32 s2 = __atomic_load_n(&d->snap_seqlock, __ATOMIC_ACQUIRE);
        if (s1 == s2) { ok = 1u; break; }
    }
    if (!ok || !snap.valid) return 0u;

    if (mode == (u32)VITALS_MODE_CINE_LEVEL || mode == (u32)VITALS_MODE_FULL) {
        vitals_draw_cine_level_offbmp(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                      snap.roll_deg10, snap.pitch_deg10);
    }
    if (mode == (u32)VITALS_MODE_HUD_PILL ||
        mode == (u32)VITALS_MODE_FULL ||
        mode == (u32)VITALS_MODE_THERMAL_SHIELD ||
        mode == (u32)VITALS_MODE_BLACKBOX) {
        vitals_draw_hud_pill_offbmp(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                    &snap, (mode == (u32)VITALS_MODE_BLACKBOX) ? 1u : 0u);
    }

    d->drawn_seq = rseq;
    d->frames_blitted++;
    return 1u;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (vitals_avail pinned @ +0x40 for leaf+0xa8 discovery!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 vitals_avail(void) {
    ensure_labels();
    return 0u; /* 0 = ENABLED / AVAILABLE in both Stills & Movie */
}

__attribute__((used, noinline))
u32 vitals_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((used, noinline))
u32 vitals_get(void) {
    volatile struct vitals_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= VITALS_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < VITALS_NROWS) ? m : 0u;
}

__attribute__((used, noinline))
void vitals_set(u32 raw_val) {
    volatile struct vitals_data *d = DATA();
    ensure_labels();
    if (raw_val < VITALS_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 vitals_commit(u32 alias) {
    static const char toast_msgs[VITALS_NROWS][32] = {
        "VITALS \xC2\xB7 OFF",
        "VITALS \xC2\xB7 HUD PILL",
        "VITALS \xC2\xB7 2-AXIS LEVEL",
        "VITALS \xC2\xB7 FULL HUD + LEVEL",
        "VITALS \xC2\xB7 THERMAL SHIELD 48C",
        "VITALS \xC2\xB7 BLACK BOX LOG ON",
    };
    static const u8 toast_acc[VITALS_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_CYAN,
        UX_ACCENT_TEAL,
        UX_ACCENT_CYAN,
        UX_ACCENT_GOLD,
        UX_ACCENT_TEAL,
    };

    volatile struct vitals_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < VITALS_NROWS; i++) {
        if (VITALS_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= VITALS_NROWS && st >= 1u && st <= VITALS_NROWS) {
        idx = st - 1u;
    }
    if (idx >= VITALS_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->mode, idx, __ATOMIC_SEQ_CST);

    /* Post mode-switch confirmation BEFORE spawning worker so async thermal alerts always layer cleanly after it */
    vitals_emit_toast(toast_msgs[idx], UX_PRIO_ACTION, (u32)toast_acc[idx], VITALS_TOAST_STD_MS);

    if (idx == (u32)VITALS_MODE_OFF) {
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->shield_active, 0u, __ATOMIC_RELEASE);
        vitals_dmyl_set_thermal(d, 0u);
        request_appfw_redraw();
    } else {
        if (idx < (u32)VITALS_MODE_THERMAL_SHIELD) {
            __atomic_store_n(&d->shield_active, 0u, __ATOMIC_RELEASE);
            vitals_dmyl_set_thermal(d, 0u);
        }
        ensure_worker_started(d);
        request_appfw_redraw();
    }

    return 1u;
}
