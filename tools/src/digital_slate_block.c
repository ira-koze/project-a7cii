/*
 * digital_slate_block.c — Wave 24 Frontier Cinema Feature #4:
 *                         Digital TC Slate + Hardware Speaker Sync Beep + On-Set JSON Sidecar
 *                         (`digital_slate_c2_v1`, Standalone L36/37/38, 0 B appFw RX cave!)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Resource Allocation (100% Ver. 2.01 Verified, 0 Collisions Across All 122+ Headers):
 *   - Donor Leaf : 0x05AE6598 (didx=0x0A7, grp=166, sid=0x58A, en9=0, in_tab=0)
 *   - Native Rows: 8 iconless rows 603..610 @ 0x05A55990 (0 grp=417 donor rows, 0 RB-tree rebinds!)
 *   - Cinema Lab : Wired into Cinema Lab Hub Slot #16 (17 children total)
 *   - OffBitmap  : 0 B RX cave! Direct peer render hook at hdr.e_hook (+0x34) called by xpan_stills_c2_v1!
 *   - Hardware   : 1-call speaker sync beep appFw 0x034c7d98 (BEEP_ID_RECSTART = 5, 0 NVRAM!)
 *   - Sidecar I/O: Isolated /mnt/sd/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON via POSIX syscalls
 *                  (0 M4ROOT touches, 0 DATABASE.BIN touches, 0 NVRAM touches!)
 *   - Freestanding PIC: 0 .data, 0 .bss, 0 .got, 0 .rela, 0 ADRP, 0 ARMv8.1 LSE (Cortex-A53 safe).
 */
#include "digital_slate_core.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef void *(*cpw_inst_t)(void);
typedef void  (*cpw_hide_t)(void *mgr, u32 mode);
typedef int   (*fsys_getdrv_t)(const char *dev);
typedef u32   (*fsys_getmnt_t)(void);
typedef int   (*fsys_mkdir_t)(const char *path);
typedef int   (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*fsys_close_t)(void *hdl);
typedef int   (*fsys_remove_t)(const char *path);
typedef int   (*fsys_read_t)(void *hdl, void *buf, int size);
typedef int   (*fsys_rename_t)(const char *old_path, const char *new_basename);
typedef int   (*fsys_findnext_t)(void *find_ctx);
typedef int   (*fsys_flush_t)(void *hdl);
typedef int   (*fsys_flushvol_t)(char drv);

/* Verified Ver. 2.01 appFw 0x034c7d98 Hardware Speaker Sync Beep IPC (0 NVRAM!) */
struct ipc_beep_in {
    u32 beep_id; /* 5u = BEEP_ID_RECSTART */
    u32 arg1;    /* 1u */
    u8  flag;    /* 1u */
    u8  pad[3];
};
typedef void (*ipc_beep_fn_t)(const struct ipc_beep_in *in, u32 *out_err);

struct slate_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#include "digital_slate_pool.h"
#include "ux_toast_bus.h"
#include "fsys_sd_common.h"
#include "natv_card_bus.h"
#include "wave24_frontier_peer.h"

#define SLATE_WORKER_STOPPED   0u
#define SLATE_WORKER_STARTING  1u
#define SLATE_WORKER_RUNNING   2u

#define SLATE_TOAST_STD_MS     2000u
#define SLATE_TOAST_SHORT_MS   1400u

/*
 * 64-byte Level 37 PIC block header at offset 0x00 of pb_block.
 * Exact peer ABI matched by xpan_stills_c2_v1 (`probe_peer_slate()`):
 *   +0x00: magic   = PEER_SLATE_MAGIC ('SLAT')
 *   +0x04: version = PEER_SLATE_VERSION (1)
 *   +0x08: base    = appFw.so load base
 *   +0x10: data    = 4096 B RW anonymous volatile data page
 *   +0x18: e_avail = 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!)
 *   +0x34: e_hook  = offset of slate_render_offbitmap() from &H
 */
struct slate_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 8 */
    u32 e_worker;       /* +0x30: slate_io_worker_main */
    u32 e_hook;         /* +0x34: slate_render_offbitmap (probed by xpan_stills!) */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct slate_hdr) == 0x40u, "slate_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct slate_hdr, magic)    == 0x00u, "hdr.magic");
_Static_assert(__builtin_offsetof(struct slate_hdr, version)  == 0x04u, "hdr.version");
_Static_assert(__builtin_offsetof(struct slate_hdr, base)     == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct slate_hdr, data)     == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct slate_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct slate_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct slate_hdr, e_hook)   == 0x34u, "hdr.e_hook");

/*
 * 4096 B anonymous RW volatile state page (H.data).
 */
struct slate_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Slate state & telemetry (dw[6..19]) */
    u32 err;
    u32 shutdown;
    u32 worker_state;
    u32 inited;
    u32 roll;
    u32 scene;
    u32 take;
    u32 auto_log;
    u32 card_frames;
    u32 card_flash_frames;
    u32 beep_ok;
    u32 beep_fail;
    u32 json_ok;
    u32 json_fail;

    /* 0x50..0x7f: Extended telemetry & REC-edge state */
    u32 slate_seq;
    u32 io_pending;
    u32 io_spawns;
    u32 io_exits;
    u32 prev_rec_stat;
    u32 rec_edge_in;
    u32 rec_edge_out;
    u32 card_renders;
    u32 last_io_errno;
    u32 last_json_bytes;
    u32 bench_pending;
    u32 bench_ok;

    /* 0x80..0x9f: Wave 25 SD Write Benchmark + ABI-preserved slots + Wave 31 Menu-Exit Arming */
    u32 bench_fail;
    u32 bench_mb_s;
    u32 bench_mbps;
    u32 cp_widget_hidden;/* +0x8c: Wave 33.2: 1 while we hid Sony CP hardware exposure widgets during 2.0s clap */
    u32 cp_widget_orig;  /* +0x90: Wave 33.2: saved [osd_transfer_sender+0x50] prior hide state */
    u32 live_fps;        /* +0x94: Wave 39: active movie FPS (24/25/30/50/60/120, 0=default 24P) */
    u32 card_armed;      /* +0x98: Wave 31: 1 = armed from Menu, deferred until !menu_open */
    u32 card_armed_cnt;  /* +0x9c: Wave 31: telemetry count of deferred Menu-exit claps */

    /* 0xa0+: Captured live card snapshot + pending I/O snapshot + libObj records */
    struct slate_snapshot card_snap;
    struct slate_snapshot io_snap;
    struct slate_snapshot rec_in_snap;
    u64 libobj_base;
    u64 rec[2u * SLATE_NLABELS];
    char last_path[SLATE_PATH_MAX];
    char json_buf[SLATE_JSON_MAX];
    /* Wave 41: Native Interactive Clapper Card & Corner Pill state */
    u32  natv_card_open;
    u32  natv_last_seq;
    u32  natv_tc_div;

    /* Wave 54: Sony A1 II v3.00 Instant Clip Flagging (KEEP / OK / NG) state */
    u32  flag_pending;
    u32  flag_req_rating;
    u32  flag_last_rating;
    u32  flag_ok;
    u32  flag_fail;
    u32  flag_seq;
    char flag_last_clip[SLATE_CLIP_NAME_MAX];
    char flag_csv_path[SLATE_PATH_MAX];
    char flag_last_row[SLATE_CSV_ROW_MAX];
    struct slate_snapshot flag_snap;
};

_Static_assert(__builtin_offsetof(struct slate_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct slate_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct slate_data, inited)       == 0x24u, "peer ABI inited");
_Static_assert(__builtin_offsetof(struct slate_data, roll)         == 0x28u, "peer ABI roll");
_Static_assert(__builtin_offsetof(struct slate_data, scene)        == 0x2cu, "peer ABI scene");
_Static_assert(__builtin_offsetof(struct slate_data, take)         == 0x30u, "peer ABI take");
_Static_assert(__builtin_offsetof(struct slate_data, auto_log)     == 0x34u, "peer ABI auto_log");
_Static_assert(__builtin_offsetof(struct slate_data, card_snap) == 0xa0u, "peer ABI card_snap");
_Static_assert(sizeof(struct slate_data) <= 4096u, "slate_data must fit in 4 KB page");

/* Strict 0-NAND Sony-native media_slots (0x07E5D0F8, mtype 3=SD/MS or 9=CFexpress) +
 * full 27-entry removable non-NAND libInfraFsys.so m_deviceFileInfo probe. */
static __attribute__((used, noinline))
char slate_probe_sd_drive_slots(fsys_getdrv_t fn_gdl, fsys_getmnt_t fn_gmd,
                                const volatile u8 *media_slots_3x70) {
    if (!media_slots_3x70 && fn_gmd && fn_gmd() == 0u) return 0;
    return fsys_resolve_sd_drive_v45(fn_gdl, fn_gmd, media_slots_3x70,
                                     (fsys_cmn_probe_dcim_fn_t)0, (void *)0);
}

static __attribute__((used, noinline))
char slate_probe_sd_drive(fsys_getdrv_t fn_gdl, fsys_getmnt_t fn_gmd) {
    return slate_probe_sd_drive_slots(fn_gdl, fn_gmd, (const volatile u8 *)0);
}


/* Wave 54: Shared Fsys_FindFirst / Fsys_FindNext read-only latest clip scanner
 * (strictly read-only on M4ROOT/CLIP and DCIM; zero writes to M4ROOT/DATABASE.BIN!). */
struct slate_flag_scratch {
    u64  fctx_u64[400];       /* 3,200 B (> 0xC28 B memset by Ver. 2.01 Fsys_FindFirst!) */
    u8   dirent_buf[4096u];   /* POSIX fallback getdents64 buffer */
    char best_mp4[SLATE_CLIP_NAME_MAX];
    char best_jpg[SLATE_CLIP_NAME_MAX];
    char best_dir[SLATE_CLIP_NAME_MAX];
    char existing_csv[16384u];
    char out_csv[16384u];
};
#define SLATE_FLAG_SCRATCH_BYTES (((sizeof(struct slate_flag_scratch)) + 4095ULL) & ~4095ULL)

static __attribute__((used, noinline))
int slate_scan_latest_clip_fsys(char drv,
                                fsys_cmn_findfirst_fn_t fn_ff,
                                fsys_findnext_t fn_fn,
                                struct slate_flag_scratch *sc,
                                u32 sysmode,
                                u32 has_rec_out,
                                const char *hint_stem,
                                u32 fallback_num,
                                char out_clip[SLATE_CLIP_NAME_MAX]) {
    if (!sc || !out_clip) return 0;
    sc->best_mp4[0] = '\0';
    sc->best_jpg[0] = '\0';
    sc->best_dir[0] = '\0';

    if (drv >= 'A' && drv <= 'Z' && fn_ff && fn_fn) {
        u8 *fctx = (u8 *)(void *)sc->fctx_u64;
        char pat[80];
        u32 p;

        /* 1. Read-only scan of <drv>:/PRIVATE/M4ROOT/CLIP for newest .MP4 */
        for (u32 i = 0u; i < 400u; i++) sc->fctx_u64[i] = 0ULL;
        p = 0u;
        pat[p++] = drv;
        p = sl_append_str(pat, p, sizeof(pat), ":/PRIVATE/M4ROOT/CLIP/*");
        if (fn_ff(pat, FSYS_CMN_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 2048u; g++) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                if (!is_dir && nm && sl_classify_media_ext(nm) == 2u) {
                    if (sl_name_is_newer(nm, sc->best_mp4)) {
                        (void)sl_append_str(sc->best_mp4, 0u, SLATE_CLIP_NAME_MAX, nm);
                    }
                }
                if (fn_fn(fctx) != 0) break;
            }
        }

        /* 2. Read-only scan of <drv>:/DCIM -> newest camera folder -> newest .JPG/.JPEG */
        for (u32 i = 0u; i < 400u; i++) sc->fctx_u64[i] = 0ULL;
        p = 0u;
        pat[p++] = drv;
        p = sl_append_str(pat, p, sizeof(pat), ":/DCIM/*");
        if (fn_ff(pat, FSYS_CMN_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 512u; g++) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                if (is_dir && nm && sl_is_dcim_camera_dir(nm)) {
                    if (sl_name_is_newer(nm, sc->best_dir)) {
                        (void)sl_append_str(sc->best_dir, 0u, SLATE_CLIP_NAME_MAX, nm);
                    }
                }
                if (fn_fn(fctx) != 0) break;
            }
        }
        if (sc->best_dir[0] != '\0') {
            for (u32 i = 0u; i < 400u; i++) sc->fctx_u64[i] = 0ULL;
            p = 0u;
            pat[p++] = drv;
            p = sl_append_str(pat, p, sizeof(pat), ":/DCIM/");
            p = sl_append_str(pat, p, sizeof(pat), sc->best_dir);
            p = sl_append_str(pat, p, sizeof(pat), "/*");
            if (fn_ff(pat, FSYS_CMN_ATTR_ALL, fctx) == 0) {
                for (u32 g = 0u; g < 2048u; g++) {
                    const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                    u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                    if (!is_dir && nm && sl_classify_media_ext(nm) == 1u) {
                        if (sl_name_is_newer(nm, sc->best_jpg)) {
                            (void)sl_append_str(sc->best_jpg, 0u, SLATE_CLIP_NAME_MAX, nm);
                        }
                    }
                    if (fn_fn(fctx) != 0) break;
                }
            }
        }
    }

    const char *chosen = (const char *)0;
    if (sc->best_mp4[0] != '\0' && hint_stem && sl_fname_matches_stem_ci(sc->best_mp4, hint_stem)) {
        chosen = sc->best_mp4;
    } else if (sc->best_jpg[0] != '\0' && hint_stem && sl_fname_matches_stem_ci(sc->best_jpg, hint_stem)) {
        chosen = sc->best_jpg;
    } else if (sc->best_mp4[0] != '\0' && (sc->best_jpg[0] == '\0' || sysmode == 3u || has_rec_out != 0u)) {
        chosen = sc->best_mp4;
    } else if (sc->best_jpg[0] != '\0') {
        chosen = sc->best_jpg;
    } else if (sc->best_mp4[0] != '\0') {
        chosen = sc->best_mp4;
    }

    if (chosen) {
        sl_sanitize_clip_filename(chosen, fallback_num, out_clip);
        return 1;
    }
    sl_sanitize_clip_filename((const char *)0, fallback_num, out_clip);
    return 0;
}

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct slate_hdr H = {
    PEER_SLATE_MAGIC, PEER_SLATE_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, SLATE_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr)   ((type)(H.base + (addr)))
#define DATA()                 ((volatile struct slate_data *)H.data)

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
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c,
                  x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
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
#define APPFW_DLSYM_GOT       0x05BC1C10UL
#define APPFW_FSYS_GETDRV_GOT 0x05BC1338UL
#define APPFW_FSYS_MKDIR_GOT  0x05BC1848UL
#define APPFW_FSYS_OPEN_GOT   0x05BC1A00UL
#define APPFW_FSYS_WRITE_GOT  0x05BC1598UL
#define APPFW_FSYS_CLOSE_GOT  0x05BC2518UL
#define APPFW_FSYS_REMOVE_GOT 0x05BC1508UL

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
    fsys_cmn_findfirst_fn_t fn_ff = (fsys_cmn_findfirst_fn_t)0;
    if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        static const char s_ff[] = "Fsys_FindFirst";
        fn_ff = (fsys_cmn_findfirst_fn_t)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_ff);
    }
    if (!fn_ff) {
        fn_ff = (fsys_cmn_findfirst_fn_t)fsys_cmn_plt_fallback(
            H.base, 1, FSYS_V201_PLT_FIND_FIRST, FSYS_V201_GOT_FIND_FIRST);
    }
    return (int)(u8)fsys_resolve_sd_drive_v45_ff(fn_gd, fn_gmd, slots, fn_ff);
}

static int cetus_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000ULL) ? 1 : 0;
}

/* Wave 31: Lock-free Ver. 2.01 ScreenManager active screen detector (menu_open == !LiveView).
 * Guarantees Show Slate Card triggered inside Sony's Menu defers until Menu exit (!menu_open)! */
static u32 read_active_sid(void) {
    if (H.base < 0x10000ULL) return 0x4b7u;
    if (!prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return sl_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static u32 is_menu_open(void) {
    return sl_is_liveview_sid(read_active_sid()) ? 0u : 1u;
}

static u32 read_rec_status_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, APPFW_GETTER_REC_STAT, G_REC_STAT, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

static u32 read_sysmode_direct(void) {
    if (H.base < 0x10000ULL) return 0u;
    if (!prologue_ok(H.base, APPFW_GETTER_SYSMODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u64 read_utc_epoch_direct(void) {
    struct { long tv_sec; long tv_nsec; } ts;
    ts.tv_sec = 0L;
    ts.tv_nsec = 0L;
    if (sc2(113 /* SYS_clock_gettime */, 0L /* CLOCK_REALTIME */, (long)&ts) == 0 && ts.tv_sec > 0L) {
        return (u64)ts.tv_sec;
    }
    return 0ULL;
}

static void capture_live_telemetry(struct slate_snapshot *out,
                                   u32 roll, u32 scene, u32 take,
                                   u32 seq, u32 beep_sync, u32 auto_log) {
    for (u32 i = 0u; i < (u32)sizeof(*out); i++) ((u8 *)out)[i] = 0u;
    out->roll      = roll;
    out->scene     = scene;
    out->take      = take;
    out->slate_seq = seq;
    out->beep_sync = beep_sync;
    out->auto_log  = auto_log;

    u32 w0 = 0u, w1 = 0u, w2 = 0u, w3 = 0u;
    u32 rec_s = 0u;
    if (H.base >= 0x10000ULL) {
        if (prologue_ok(H.base, APPFW_GETTER_REC_TIME, G_REC_TIME, 5u)) {
            rec_s = *(const volatile u32 *)(H.base + APPFW_REC_TIME_OFF);
            if (rec_s > 86400u) rec_s = 0u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_SMPTE_TC, G_SMPTE_TC, 5u)) {
            const volatile u32 *tc = (const volatile u32 *)(H.base + APPFW_SMPTE_TC_OFF);
            w0 = tc[0]; w1 = tc[1]; w2 = tc[2]; w3 = tc[3];
        }
        if (prologue_ok(H.base, APPFW_GETTER_FOCAL, G_FOCAL, 5u)) {
            u32 fraw = *(const volatile u32 *)(H.base + APPFW_FOCAL_OFF);
            out->focal_mm = (fraw > 5000u) ? (fraw / 100u) : ((fraw > 2000u) ? (fraw / 10u) : fraw);
            if (out->focal_mm > 2000u) out->focal_mm = 0u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_APERT, G_APERT, 5u)) {
            u32 araw = *(const volatile u32 *)(H.base + APPFW_APERT_OFF);
            u32 ax10 = (araw >= 100u) ? ((araw + 5u) / 10u) : araw;
            if (ax10 >= 7u && ax10 <= 640u) out->aperture_x10 = ax10;
        }
        if (prologue_ok(H.base, APPFW_GETTER_SHUT, G_SHUT, 5u)) {
            u32 sn = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF);
            u32 sd = *(const volatile u32 *)(H.base + APPFW_SHUT_OFF + 4UL);
            if (sn > 0u && sn <= 600u && sd > 0u && sd <= 32000u) {
                out->shutter_num = sn;
                out->shutter_den = sd;
            }
        }
        if (prologue_ok(H.base, APPFW_GETTER_ISO, G_ISO, 5u)) {
            /* Verified Ver. 2.01 PRM 0x063B (appFw+0x07E6FE08) -> exact 0x04C67038[0..40] ISO values (0=AUTO) */
            static const u32 k_iso_vals[41] = {
                40u, 50u, 64u, 80u, 100u, 125u, 160u, 200u, 250u, 320u,
                400u, 500u, 640u, 800u, 1000u, 1250u, 1600u, 2000u, 2500u, 3200u,
                4000u, 5000u, 6400u, 8000u, 10000u, 12800u, 16000u, 20000u, 25600u, 32000u,
                40000u, 51200u, 64000u, 80000u, 102400u, 128000u, 160000u, 204800u, 256000u, 320000u, 409600u
            };
            u32 iso_idx = *(const volatile u32 *)(H.base + APPFW_ISO_OFF);
            if (iso_idx >= 1u && iso_idx <= 41u) out->iso = k_iso_vals[iso_idx - 1u];
        }
        if (prologue_ok(H.base, APPFW_GETTER_WB_LIVE, G_WB_LIVE, 5u)) {
            u32 wbl = *(const volatile u32 *)(H.base + APPFW_WB_LIVE_OFF);
            if (wbl >= 2000u && wbl <= 15000u) out->wb_k = wbl;
        }
        if (out->wb_k == 0u && prologue_ok(H.base, APPFW_GETTER_WB_K, G_WB_K, 5u)) {
            u32 wbk = *(const volatile u32 *)(H.base + APPFW_WB_K_OFF);
            if (wbk >= 2000u && wbk <= 15000u) out->wb_k = wbk;
        }
        if (prologue_ok(H.base, APPFW_GETTER_PP, G_PP, 5u)) {
            u32 pp = *(const volatile u32 *)(H.base + APPFW_PP_OFF);
            if (pp <= 32u) out->pp = pp;
        }
        if (prologue_ok(H.base, APPFW_GETTER_LOG, G_LOG, 5u)) {
            out->log_shoot = (*(const volatile u32 *)(H.base + APPFW_LOG_OFF) != 0u) ? 1u : 0u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_APSC, G_APSC, 5u)) {
            out->apsc = (*(const volatile u32 *)(H.base + APPFW_APSC_OFF) != 0u) ? 1u : 0u;
        }
        if (prologue_ok(H.base, APPFW_GETTER_TEMP, G_TEMP, 5u)) {
            i32 tc_val = *(const volatile i32 *)(H.base + APPFW_TEMP_OFF);
            if (tc_val >= -20 && tc_val <= 120) out->temp_c = tc_val;
        }
        if (prologue_ok(H.base, APPFW_GETTER_BOARD_TEMP, G_BOARD_TEMP, 5u)) {
            i32 bt_val = *(const volatile i32 *)(H.base + APPFW_BOARD_TEMP_OFF);
            if (bt_val >= -20 && bt_val <= 120) out->board_c = bt_val;
        }
        if (prologue_ok(H.base, APPFW_GETTER_HOURS_M, G_HOURS_M, 5u)) {
            u32 hm = *(const volatile u32 *)(H.base + APPFW_HOURS_M_OFF);
            if (hm <= 1000000u) out->hours_m = hm;
        }
        /* Wave 39: Exact Ver. 2.01 IMU PRMs:
         *   IMU_INV (0x02861BFC -> 0x07E66A50, PRM 0x02D1, 0 = valid)
         *   ROLL    (0x0287A598 -> 0x07E82758, PRM 0x0F92, [0..359] whole deg -> [-179..+180]*10)
         *   PITCH   (0x0287A5C0 -> 0x07E82778, PRM 0x0F93, signed whole deg * 10) */
        if (prologue_ok(H.base, APPFW_GETTER_IMU_INV, G_IMU_INV, 5u) &&
            prologue_ok(H.base, APPFW_GETTER_ROLL,    G_ROLL,    5u) &&
            prologue_ok(H.base, APPFW_GETTER_PITCH,   G_PITCH,   5u)) {
            u32 imu_inv   = *(const volatile u32 *)(H.base + APPFW_IMU_INV_OFF);
            u32 raw_roll  = *(const volatile u32 *)(H.base + APPFW_ROLL_OFF);
            i32 raw_pitch = *(const volatile i32 *)(H.base + APPFW_PITCH_OFF);
            if (imu_inv == 0u && raw_roll < 360u && raw_pitch >= -180 && raw_pitch <= 180) {
                i32 rdeg = (raw_roll > 180u) ? ((i32)raw_roll - 360) : (i32)raw_roll;
                i32 pdeg = (raw_pitch > 90) ? 90 : ((raw_pitch < -90) ? -90 : raw_pitch);
                out->roll_x10  = rdeg * 10;
                out->pitch_x10 = pdeg * 10;
            }
        }
        /* Wave 39: Live Movie FPS readback (appFw+0x07E6CBD8 / 0x07E6CC28) */
        if (prologue_ok(H.base, APPFW_MOV_FMT_FN, G_MOV_FMT, 5u) &&
            prologue_ok(H.base, APPFW_FPS_FMT5_FN, G_FPS_FMT5, 5u)) {
            u32 mf = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_OFF);
            if (mf == 12u) mf = *(const volatile u32 *)(H.base + APPFW_MOV_FMT_BAK_OFF);
            if (mf >= 5u && mf < 12u) {
                const volatile u32 *slot = (const volatile u32 *)(H.base + APPFW_FPS_FMT5_OFF + (u64)(mf - 5u) * 40ULL);
                u32 fc = slot[0];
                if (fc == 8u) fc = slot[2];
                static const u8 k_fps_tbl[8] = { 24u, 24u, 30u, 60u, 50u, 120u, 100u, 25u };
                DATA()->live_fps = (fc < 8u) ? (u32)k_fps_tbl[fc] : 24u;
            }
        }
        if (prologue_ok(H.base, APPFW_GETTER_CLIP_NAME, G_CLIP_NAME, 5u)) {
            char raw_clip[64];
            const volatile char *src = (const volatile char *)(H.base + APPFW_CLIP_NAME_OFF);
            for (u32 i = 0u; i < 63u; i++) {
                char c = src[i];
                raw_clip[i] = c;
                if (c == '\0') break;
            }
            raw_clip[63] = '\0';
            sl_sanitize_clip_stem(raw_clip, 63u, roll, scene, take, out->clip_stem);
        } else {
            sl_sanitize_clip_stem((const char *)0, 0u, roll, scene, take, out->clip_stem);
        }
    } else {
        sl_sanitize_clip_stem((const char *)0, 0u, roll, scene, take, out->clip_stem);
    }

    out->rec_time_s = rec_s;
    sl_decode_smpte_tc(w0, w1, w2, w3, rec_s,
                       &out->tc_hh, &out->tc_mm, &out->tc_ss, &out->tc_ff, &out->tc_drop);
}

__attribute__((noinline))
static int hw_fire_sync_beep(void) {
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok(H.base, APPFW_BEEP_SYNC_FN, G_BEEP_SYNC, 8u)) return 0;
    struct ipc_beep_in in;
    in.beep_id = SLATE_BEEP_ID_RECSTART; /* 5 = BEEP_ID_RECSTART */
    in.arg1    = 1u;
    in.flag    = 1u;
    in.pad[0]  = 0u; in.pad[1] = 0u; in.pad[2] = 0u;
    u32 out_err = 1u;
    APPFW_FN(ipc_beep_fn_t, APPFW_BEEP_SYNC_FN)(&in, &out_err);
    return (out_err == 0u) ? 1 : 0;
}

/* Wave 33.2 Round 3B: Hide/Restore Sony CP hardware exposure widgets (Shutter/F-stop/ISO)
 * via verified Ver. 2.01 osd_transfer_sender::hideCpWidget (0x017937FC / 0x01793BB4, async non-blocking
 * OSAL IPC 0x8280074D, 0 NVRAM!) so Shutter/F-stop/ISO cleanly go behind/off during the 2.0 s clap! */
__attribute__((noinline))
static void hw_set_cp_widget_hidden(volatile struct slate_data *d, u32 hide) {
    if (!cetus_runtime_ready()) return;
    if (!prologue_ok(H.base, APPFW_CPW_INST, G_CPW_INST, 4u) ||
        !prologue_ok(H.base, APPFW_CPW_HIDE, G_CPW_HIDE, 4u)) {
        return;
    }
    if (hide != 0u) {
        u32 exp = 0u;
        if (!__atomic_compare_exchange_n(&d->cp_widget_hidden, &exp, 1u, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
        void *mgr = APPFW_FN(cpw_inst_t, APPFW_CPW_INST)();
        if ((u64)mgr < 0x10000ULL) {
            __atomic_store_n(&d->cp_widget_hidden, 0u, __ATOMIC_RELEASE);
            return;
        }
        u32 orig = *(const volatile u32 *)((const volatile u8 *)mgr + 0x50u);
        d->cp_widget_orig = orig;
        if (orig == 0u) {
            APPFW_FN(cpw_hide_t, APPFW_CPW_HIDE)(mgr, 1u);
        }
    } else {
        u32 exp = 1u;
        if (!__atomic_compare_exchange_n(&d->cp_widget_hidden, &exp, 0u, 0,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return;
        }
        if (d->cp_widget_orig == 0u) {
            void *mgr = APPFW_FN(cpw_inst_t, APPFW_CPW_INST)();
            if ((u64)mgr >= 0x10000ULL) {
                APPFW_FN(cpw_hide_t, APPFW_CPW_HIDE)(mgr, 0u);
            }
        }
        d->cp_widget_orig = 0u;
    }
}

static void slate_emit_toast(const char *msg, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_SLATE, UX_PRIO_ACTION, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}
static volatile struct natv_bus *slate_natv_bus(void) {
    return (H.base >= 0x10000ULL) ? natv_discover_bus(H.base) : (volatile struct natv_bus *)0;
}

/* Isolated sidecar write: A:/PRIVATE/CINEMALAB/<CLIP>_SLATE.JSON via Ver. 2.01 libInfraFsys.so
 * PrFILE2 (fallback POSIX /mnt/sd/...). ZERO touches to M4ROOT or DATABASE.BIN! */
__attribute__((noinline))
static int posix_write_sidecar(volatile struct slate_data *d, const struct slate_snapshot *snap) {
    static const char d_priv[] = "/mnt/sd/PRIVATE";
    static const char d_lab[]  = "/mnt/sd/PRIVATE/CINEMALAB";

    char path[SLATE_PATH_MAX];
    char jbuf[SLATE_JSON_MAX];
    u32 jlen = sl_format_json(jbuf, snap);
    if (jlen == 0u) return 0;

    /* Primary Ver. 2.01 SD path: libInfraFsys.so PrFILE2 (strict 0-NAND /dev/mmcaa..mssdadp1 only!) */
    if (H.base >= 0x10000ULL &&
        plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV) &&
        plt_ready(APPFW_FSYS_MKDIR,  APPFW_FSYS_MKDIR_GOT,  G_FSYS_MKDIR)  &&
        plt_ready(APPFW_FSYS_OPEN,   APPFW_FSYS_OPEN_GOT,   G_FSYS_OPEN)   &&
        plt_ready(APPFW_FSYS_WRITE,  APPFW_FSYS_WRITE_GOT,  G_FSYS_WRITE)  &&
        plt_ready(APPFW_FSYS_CLOSE,  APPFW_FSYS_CLOSE_GOT,  G_FSYS_CLOSE)) {
        int drv = resolve_sd_drive_letter();
        if (drv == 0) {
            d->last_io_errno = 19u; /* ENODEV: no removable SD mounted (0 NAND!) */
            return 0;
        }

        char fpriv[20], flab[32];
        u32 p = 0u;
        fpriv[p++] = (char)drv; p = sl_append_str(fpriv, p, sizeof(fpriv), ":/PRIVATE");
        p = 0u; flab[p++] = (char)drv; p = sl_append_str(flab, p, sizeof(flab), ":/PRIVATE/CINEMALAB");
        (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(fpriv);
        (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(flab);
        (void)sl_format_sidecar_path(path, flab, snap);

        void *hdl = 0;
        if (APPFW_FN(fsys_open_t, APPFW_FSYS_OPEN)(path, &hdl, 0x0Eu /* W|CREAT|TRUNC */) == 0 && hdl != 0) {
            int ok = (APPFW_FN(fsys_write_t, APPFW_FSYS_WRITE)(hdl, jbuf, (int)jlen) == (int)jlen);
            (void)APPFW_FN(fsys_close_t, APPFW_FSYS_CLOSE)(hdl);
            if (ok) {
                for (u32 i = 0u; i < SLATE_PATH_MAX; i++) d->last_path[i] = path[i];
                for (u32 i = 0u; i <= jlen && i < SLATE_JSON_MAX; i++) d->json_buf[i] = jbuf[i];
                d->last_json_bytes = jlen;
                d->last_io_errno   = 0u;
                return 1;
            }
        }
        d->last_io_errno = 5u; /* EIO */
        return 0;
    }

    /* POSIX VFS fallback */
    (void)sc3(34, -100, (long)d_priv, 0755);
    long mr = sc3(34, -100, (long)d_lab, 0755);
    if (mr < 0 && mr != -17) {
        d->last_io_errno = (u32)(-mr);
        return 0;
    }
    (void)sl_format_sidecar_path(path, d_lab, snap);

    /* SYS_openat = 56, O_WRONLY|O_CREAT|O_TRUNC = 0x241 (1 | 0x40 | 0x200), mode 0644 */
    long fd = sc4(56, -100, (long)path, 0x241, 0644);
    if (fd < 0) {
        d->last_io_errno = (u32)(-fd);
        return 0;
    }
    u32 off = 0u;
    int ok = 1;
    while (off < jlen) {
        long w = sc3(64, fd, (long)(jbuf + off), (long)(jlen - off)); /* SYS_write = 64 */
        if (w <= 0) {
            d->last_io_errno = (w < 0) ? (u32)(-w) : 5u;
            ok = 0;
            break;
        }
        off += (u32)w;
    }
    if (ok) (void)sc1(82, fd); /* SYS_fsync = 82 */
    (void)sc1(57, fd);         /* SYS_close = 57 */

    if (ok) {
        for (u32 i = 0u; i < SLATE_PATH_MAX; i++) d->last_path[i] = path[i];
        for (u32 i = 0u; i <= jlen && i < SLATE_JSON_MAX; i++) d->json_buf[i] = jbuf[i];
        d->last_json_bytes = jlen;
        d->last_io_errno   = 0u;
    }
    return ok;
}

/* Wave 25/33.2: In-Camera Real SD Write Speed Benchmark (8 MiB in 256 KiB sequential chunks,
 * Primary via Ver. 2.01 libInfraFsys.so PrFILE2 + unconditional Fsys_Remove, fallback POSIX!) */
__attribute__((noinline))
static int slate_run_sd_bench(volatile struct slate_data *d) {
    static const char d_priv[] = "/mnt/sd/PRIVATE";
    static const char d_lab[]  = "/mnt/sd/PRIVATE/CINEMALAB";

    /* Allocate 256 KiB sequential buffer via SYS_mmap (0 stack bloat, freed via SYS_munmap!) */
    long map_r = sc6(222, 0, (long)SLATE_BENCH_CHUNK_BYTES, 3 /* RW */, 0x22 /* PRIV|ANON */, -1, 0);
    if (map_r < 0 || (u64)map_r < 0x10000ULL) {
        d->last_io_errno = 12u; /* ENOMEM */
        return 0;
    }
    u8 *chunk = (u8 *)map_r;
    for (u32 i = 0u; i < SLATE_BENCH_CHUNK_BYTES; i++) {
        chunk[i] = (u8)(((i * 131u) ^ (i >> 8u) ^ 0xA5u) & 0xFFu);
    }

    char path[SLATE_PATH_MAX];
    struct { long tv_sec; long tv_nsec; } ts0, ts1;
    ts0.tv_sec = 0L; ts0.tv_nsec = 0L;
    ts1.tv_sec = 0L; ts1.tv_nsec = 0L;
    u64 written = 0ULL;
    int ok = 0;

    /* Primary Ver. 2.01 SD path: libInfraFsys.so PrFILE2 (strict 0-NAND /dev/mmcaa..mssdadp1 only!) */
    int fsys_live = 0;
    if (H.base >= 0x10000ULL &&
        plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV) &&
        plt_ready(APPFW_FSYS_MKDIR,  APPFW_FSYS_MKDIR_GOT,  G_FSYS_MKDIR)  &&
        plt_ready(APPFW_FSYS_OPEN,   APPFW_FSYS_OPEN_GOT,   G_FSYS_OPEN)   &&
        plt_ready(APPFW_FSYS_WRITE,  APPFW_FSYS_WRITE_GOT,  G_FSYS_WRITE)  &&
        plt_ready(APPFW_FSYS_CLOSE,  APPFW_FSYS_CLOSE_GOT,  G_FSYS_CLOSE)  &&
        plt_ready(APPFW_FSYS_REMOVE, APPFW_FSYS_REMOVE_GOT, G_FSYS_REMOVE)) {
        fsys_live = 1;
        int drv = resolve_sd_drive_letter();
        if (drv != 0) {
            char fpriv[20], flab[32];
            u32 p = 0u;
            fpriv[p++] = (char)drv; p = sl_append_str(fpriv, p, sizeof(fpriv), ":/PRIVATE");
            p = 0u; flab[p++] = (char)drv; p = sl_append_str(flab, p, sizeof(flab), ":/PRIVATE/CINEMALAB");
            (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(fpriv);
            (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(flab);
            (void)sl_format_bench_path(path, flab);

            (void)sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts0);
            void *hdl = 0;
            if (APPFW_FN(fsys_open_t, APPFW_FSYS_OPEN)(path, &hdl, 0x0Eu /* W|CREAT|TRUNC */) == 0 && hdl != 0) {
                fsys_write_t fn_wr = APPFW_FN(fsys_write_t, APPFW_FSYS_WRITE);
                ok = 1;
                while (written < (u64)SLATE_BENCH_TOTAL_BYTES) {
                    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
                        ok = 0;
                        break;
                    }
                    int w = fn_wr(hdl, chunk, (int)SLATE_BENCH_CHUNK_BYTES);
                    if (w != (int)SLATE_BENCH_CHUNK_BYTES) {
                        ok = 0;
                        break;
                    }
                    written += (u64)w;
                }
                (void)APPFW_FN(fsys_close_t, APPFW_FSYS_CLOSE)(hdl);
                (void)sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts1);
                /* UNCONDITIONALLY remove BENCH.TMP via Fsys_Remove (0 bytes left on SD!) */
                (void)APPFW_FN(fsys_remove_t, APPFW_FSYS_REMOVE)(path);
            }
        } else {
            d->last_io_errno = 19u; /* ENODEV: no removable SD mounted (0 NAND!) */
        }
    }

    /* POSIX VFS fallback ONLY when libInfraFsys.so is absent (QEMU / Linux host) */
    if (!fsys_live && !ok && written == 0ULL) {
        (void)sc3(34, -100, (long)d_priv, 0755);
        long mr = sc3(34, -100, (long)d_lab, 0755);
        if (mr == 0 || mr == -17) {
            (void)sl_format_bench_path(path, d_lab);
            (void)sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts0);
            long fd = sc4(56, -100, (long)path, 0x241 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
            if (fd >= 0) {
                ok = 1;
                while (written < (u64)SLATE_BENCH_TOTAL_BYTES) {
                    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
                        ok = 0;
                        break;
                    }
                    u32 off = 0u;
                    while (off < SLATE_BENCH_CHUNK_BYTES) {
                        long w = sc3(64, fd, (long)(chunk + off), (long)(SLATE_BENCH_CHUNK_BYTES - off));
                        if (w <= 0) {
                            d->last_io_errno = (w < 0) ? (u32)(-w) : 5u;
                            ok = 0;
                            break;
                        }
                        off += (u32)w;
                        written += (u64)w;
                    }
                    if (!ok) break;
                }
                if (ok) (void)sc1(82, fd); /* SYS_fsync = 82 */
                (void)sc1(57, fd);         /* SYS_close = 57 */
                (void)sc2(113, 1L /* CLOCK_MONOTONIC */, (long)&ts1);
                (void)sc4(35, -100, (long)path, 0, 0);
            } else {
                d->last_io_errno = (u32)(-fd);
            }
        } else {
            d->last_io_errno = (u32)(-mr);
        }
    }
    (void)sc2(215, map_r, (long)SLATE_BENCH_CHUNK_BYTES); /* SYS_munmap = 215 */

    if (!ok || written == 0ULL) return 0;

    u64 ns0 = (u64)ts0.tv_sec * 1000000000ULL + (u64)ts0.tv_nsec;
    u64 ns1 = (u64)ts1.tv_sec * 1000000000ULL + (u64)ts1.tv_nsec;
    u64 dt_ns = (ns1 > ns0) ? (ns1 - ns0) : 1000000ULL;
    u32 mb_s = 0u, mbps = 0u, accent = UX_ACCENT_TEAL;
    sl_calc_bench_rates(written, dt_ns, &mb_s, &mbps);
    d->bench_mb_s = mb_s;
    d->bench_mbps = mbps;
    d->last_io_errno = 0u;

    char tbuf[48], clean_buf[52];
    (void)sl_format_bench_toast(tbuf, mb_s, mbps, &accent);
    u32 cp = 0u;
    for (u32 i = 0u; tbuf[i] != '\0' && cp + 2u < sizeof(clean_buf); i++) {
        if (tbuf[i] == '*') {
            clean_buf[cp++] = (char)0xC2u;
            clean_buf[cp++] = (char)0xB7u;
        } else {
            clean_buf[cp++] = tbuf[i];
        }
    }
    clean_buf[cp] = '\0';
    slate_emit_toast(clean_buf, accent, 3200u);
    return 1;
}


/* Linux AArch64 dirent64 layout for POSIX fallback (used ONLY when libInfraFsys.so absent!) */
struct slate_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

static void slate_scan_posix_dir(const char *dir_path, u8 *dbuf, u32 dbuf_cap,
                                 int want_dirs, u32 want_ext_kind, char best[SLATE_CLIP_NAME_MAX]) {
    long fd = sc4(56 /* SYS_openat */, -100, (long)dir_path, 0x4000L /* O_RDONLY|O_DIRECTORY */, 0);
    if (fd < 0) return;
    for (;;) {
        long nr = sc3(61 /* SYS_getdents64 */, fd, (long)dbuf, (long)dbuf_cap);
        if (nr <= 0) break;
        long pos = 0;
        while (pos < nr) {
            const struct slate_linux_dirent64 *de = (const struct slate_linux_dirent64 *)(dbuf + pos);
            if (de->d_reclen == 0u) break;
            if (de->d_type != 10u) {
                if (want_dirs) {
                    if ((de->d_type == 4u || de->d_type == 0u) && sl_is_dcim_camera_dir(de->d_name)) {
                        if (sl_name_is_newer(de->d_name, best)) {
                            (void)sl_append_str(best, 0u, SLATE_CLIP_NAME_MAX, de->d_name);
                        }
                    }
                } else {
                    if ((de->d_type == 8u || de->d_type == 0u) && sl_classify_media_ext(de->d_name) == want_ext_kind) {
                        if (sl_name_is_newer(de->d_name, best)) {
                            (void)sl_append_str(best, 0u, SLATE_CLIP_NAME_MAX, de->d_name);
                        }
                    }
                }
            }
            pos += (long)de->d_reclen;
        }
    }
    (void)sc1(57 /* SYS_close */, fd);
}

/* Wave 54: Atomic 0-NAND CLIP_FLAGS.CSV writer via libInfraFsys.so (fsys_sd_common.h!) */
__attribute__((noinline))
static int slate_write_clip_flag(volatile struct slate_data *d, u32 rating, const struct slate_snapshot *snap) {
    static const char d_priv[] = "/mnt/sd/PRIVATE";
    static const char d_lab[]  = "/mnt/sd/PRIVATE/CINEMALAB";

    long map_r = sc6(222 /* SYS_mmap */, 0, (long)SLATE_FLAG_SCRATCH_BYTES,
                     3 /* PROT_RW */, 0x22 /* PRIV|ANON */, -1, 0);
    if (map_r < 0 || (u64)map_r < 0x10000ULL) {
        d->last_io_errno = 12u;
        return 0;
    }
    struct slate_flag_scratch *sc = (struct slate_flag_scratch *)map_r;
    u32 fseq = d->flag_seq + 1u;
    d->flag_seq = fseq;
    u32 fb_num = (snap && snap->take >= 1u) ? snap->take : fseq;
    u32 sysmode = read_sysmode_direct();
    u64 utc_ep = read_utc_epoch_direct();

    char clip_name[SLATE_CLIP_NAME_MAX];
    char csv_path[SLATE_PATH_MAX];
    char tmp_path[SLATE_PATH_MAX];
    char row_buf[SLATE_CSV_ROW_MAX];
    int ok = 0;
    int fsys_live = 0;

    if (H.base >= 0x10000ULL &&
        plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV) &&
        plt_ready(APPFW_FSYS_MKDIR,  APPFW_FSYS_MKDIR_GOT,  G_FSYS_MKDIR)  &&
        plt_ready(APPFW_FSYS_OPEN,   APPFW_FSYS_OPEN_GOT,   G_FSYS_OPEN)   &&
        plt_ready(APPFW_FSYS_WRITE,  APPFW_FSYS_WRITE_GOT,  G_FSYS_WRITE)  &&
        plt_ready(APPFW_FSYS_CLOSE,  APPFW_FSYS_CLOSE_GOT,  G_FSYS_CLOSE)) {
        fsys_live = 1;
        int drv = resolve_sd_drive_letter();
        if (drv != 0) {
            dlsym_t dl = (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL)
                       ? APPFW_FN(dlsym_t, APPFW_DLSYM) : (dlsym_t)0;
            fsys_cmn_findfirst_fn_t fn_ff = (fsys_cmn_findfirst_fn_t)0;
            fsys_findnext_t         fn_fn = (fsys_findnext_t)0;
            fsys_read_t             fn_rd = (fsys_read_t)0;
            fsys_rename_t           fn_rn = (fsys_rename_t)0;
            fsys_flush_t            fn_fl = (fsys_flush_t)0;
            fsys_flushvol_t         fn_fv = (fsys_flushvol_t)0;
            if (dl) {
                static const char s_ff[] = "Fsys_FindFirst";
                static const char s_fn[] = "Fsys_FindNext";
                static const char s_rd[] = "Fsys_Read";
                static const char s_rn[] = "Fsys_Rename";
                static const char s_fl[] = "Fsys_Flush";
                static const char s_fv[] = "Fsys_FlushVolume";
                fn_ff = (fsys_cmn_findfirst_fn_t)dl((void *)0, s_ff);
                fn_fn = (fsys_findnext_t)dl((void *)0, s_fn);
                fn_rd = (fsys_read_t)dl((void *)0, s_rd);
                fn_rn = (fsys_rename_t)dl((void *)0, s_rn);
                fn_fl = (fsys_flush_t)dl((void *)0, s_fl);
                fn_fv = (fsys_flushvol_t)dl((void *)0, s_fv);
            }
            if (!fn_ff) fn_ff = (fsys_cmn_findfirst_fn_t)fsys_cmn_plt_fallback(H.base, 1, FSYS_V201_PLT_FIND_FIRST, FSYS_V201_GOT_FIND_FIRST);
            if (!fn_fn) fn_fn = (fsys_findnext_t)fsys_cmn_plt_fallback(H.base, 1, FSYS_V201_PLT_FIND_NEXT, FSYS_V201_GOT_FIND_NEXT);
            if (!fn_rd) fn_rd = (fsys_read_t)fsys_cmn_plt_fallback(H.base, 1, FSYS_V201_PLT_READ, FSYS_V201_GOT_READ);
            if (!fn_rn) fn_rn = (fsys_rename_t)fsys_cmn_plt_fallback(H.base, 1, FSYS_V201_PLT_RENAME, FSYS_V201_GOT_RENAME);

            (void)slate_scan_latest_clip_fsys((char)drv, fn_ff, fn_fn, sc, sysmode, d->rec_edge_out,
                                              snap ? snap->clip_stem : (const char *)0, fb_num, clip_name);

            char fpriv[20], flab[32];
            u32 p = 0u;
            fpriv[p++] = (char)drv; p = sl_append_str(fpriv, p, sizeof(fpriv), ":/PRIVATE");
            p = 0u; flab[p++] = (char)drv; p = sl_append_str(flab, p, sizeof(flab), ":/PRIVATE/CINEMALAB");
            (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(fpriv);
            (void)APPFW_FN(fsys_mkdir_t, APPFW_FSYS_MKDIR)(flab);
            (void)sl_format_flag_csv_path(csv_path, flab);
            (void)sl_format_flag_tmp_path(tmp_path, flab);

            u32 ex_len = 0u;
            if (fn_rd) {
                void *rh = 0;
                if (APPFW_FN(fsys_open_t, APPFW_FSYS_OPEN)(csv_path, &rh, FSYS_CMN_O_RDONLY) == 0 && rh != 0) {
                    while (ex_len + 1u < (u32)sizeof(sc->existing_csv)) {
                        int nr = fn_rd(rh, sc->existing_csv + ex_len, (int)(sizeof(sc->existing_csv) - 1u - ex_len));
                        if (nr <= 0) break;
                        ex_len += (u32)nr;
                    }
                    (void)APPFW_FN(fsys_close_t, APPFW_FSYS_CLOSE)(rh);
                }
            }
            sc->existing_csv[ex_len] = '\0';

            u32 row_len = sl_format_flag_csv_row(row_buf, clip_name, rating, snap, utc_ep);
            u32 out_len = sl_build_updated_flag_csv(sc->out_csv, (u32)sizeof(sc->out_csv),
                                                    sc->existing_csv, ex_len, row_buf, row_len);
            if (out_len > 0u) {
                void *wh = 0;
                if (APPFW_FN(fsys_open_t, APPFW_FSYS_OPEN)(tmp_path, &wh, FSYS_CMN_O_WR_NEW) == 0 && wh != 0) {
                    int wr_ok = (APPFW_FN(fsys_write_t, APPFW_FSYS_WRITE)(wh, sc->out_csv, (int)out_len) == (int)out_len);
                    if (wr_ok && fn_fl) (void)fn_fl(wh);
                    (void)APPFW_FN(fsys_close_t, APPFW_FSYS_CLOSE)(wh);
                    if (wr_ok) {
                        /* CRITICAL Ver. 2.01 contract: Fsys_Rename takes BASENAME ONLY as arg 2! */
                        static const char s_base[] = "CLIP_FLAGS.CSV";
                        if (fn_rn && fn_rn(tmp_path, s_base) == 0) {
                            ok = 1;
                        } else if (fn_rn && plt_ready(APPFW_FSYS_REMOVE, APPFW_FSYS_REMOVE_GOT, G_FSYS_REMOVE)) {
                            (void)APPFW_FN(fsys_remove_t, APPFW_FSYS_REMOVE)(csv_path);
                            if (fn_rn(tmp_path, s_base) == 0) ok = 1;
                        }
                        if (!ok) {
                            void *dh = 0;
                            if (APPFW_FN(fsys_open_t, APPFW_FSYS_OPEN)(csv_path, &dh, FSYS_CMN_O_WR_NEW) == 0 && dh != 0) {
                                ok = (APPFW_FN(fsys_write_t, APPFW_FSYS_WRITE)(dh, sc->out_csv, (int)out_len) == (int)out_len);
                                if (ok && fn_fl) (void)fn_fl(dh);
                                (void)APPFW_FN(fsys_close_t, APPFW_FSYS_CLOSE)(dh);
                            }
                            if (plt_ready(APPFW_FSYS_REMOVE, APPFW_FSYS_REMOVE_GOT, G_FSYS_REMOVE)) {
                                (void)APPFW_FN(fsys_remove_t, APPFW_FSYS_REMOVE)(tmp_path);
                            }
                        }
                        if (ok && fn_fv) (void)fn_fv((char)drv);
                    }
                }
            }
            if (!ok) d->last_io_errno = 5u;
        } else {
            d->last_io_errno = 19u; /* ENODEV: no removable SD mounted (0 NAND!) */
        }
    }

    /* POSIX VFS fallback ONLY when libInfraFsys.so is absent (QEMU / Linux host) */
    if (!fsys_live) {
        sc->best_mp4[0] = '\0';
        sc->best_jpg[0] = '\0';
        sc->best_dir[0] = '\0';
        static const char d_clip[] = "/mnt/sd/PRIVATE/M4ROOT/CLIP";
        static const char d_dcim[] = "/mnt/sd/DCIM";
        slate_scan_posix_dir(d_clip, sc->dirent_buf, (u32)sizeof(sc->dirent_buf), 0, 2u, sc->best_mp4);
        slate_scan_posix_dir(d_dcim, sc->dirent_buf, (u32)sizeof(sc->dirent_buf), 1, 0u, sc->best_dir);
        if (sc->best_dir[0] != '\0') {
            char sub[80];
            u32 sp = sl_append_str(sub, 0u, sizeof(sub), d_dcim);
            sp = sl_append_ch(sub, sp, sizeof(sub), '/');
            (void)sl_append_str(sub, sp, sizeof(sub), sc->best_dir);
            slate_scan_posix_dir(sub, sc->dirent_buf, (u32)sizeof(sc->dirent_buf), 0, 1u, sc->best_jpg);
        }
        const char *chosen = (const char *)0;
        if (sc->best_mp4[0] != '\0' && (sc->best_jpg[0] == '\0' || sysmode == 3u || d->rec_edge_out != 0u)) {
            chosen = sc->best_mp4;
        } else if (sc->best_jpg[0] != '\0') {
            chosen = sc->best_jpg;
        } else if (sc->best_mp4[0] != '\0') {
            chosen = sc->best_mp4;
        }
        sl_sanitize_clip_filename(chosen, fb_num, clip_name);

        (void)sc3(34, -100, (long)d_priv, 0755);
        long mr = sc3(34, -100, (long)d_lab, 0755);
        if (mr == 0 || mr == -17) {
            (void)sl_format_flag_csv_path(csv_path, d_lab);
            (void)sl_format_flag_tmp_path(tmp_path, d_lab);
            u32 ex_len = 0u;
            long rfd = sc4(56, -100, (long)csv_path, 0 /* O_RDONLY */, 0);
            if (rfd >= 0) {
                while (ex_len + 1u < (u32)sizeof(sc->existing_csv)) {
                    long nr = sc3(63 /* SYS_read */, rfd, (long)(sc->existing_csv + ex_len),
                                  (long)(sizeof(sc->existing_csv) - 1u - ex_len));
                    if (nr <= 0) break;
                    ex_len += (u32)nr;
                }
                (void)sc1(57, rfd);
            }
            sc->existing_csv[ex_len] = '\0';

            u32 row_len = sl_format_flag_csv_row(row_buf, clip_name, rating, snap, utc_ep);
            u32 out_len = sl_build_updated_flag_csv(sc->out_csv, (u32)sizeof(sc->out_csv),
                                                    sc->existing_csv, ex_len, row_buf, row_len);
            if (out_len > 0u) {
                long wfd = sc4(56, -100, (long)tmp_path, 0x241 /* O_WRONLY|O_CREAT|O_TRUNC */, 0644);
                if (wfd >= 0) {
                    u32 off = 0u;
                    int wr_ok = 1;
                    while (off < out_len) {
                        long w = sc3(64, wfd, (long)(sc->out_csv + off), (long)(out_len - off));
                        if (w <= 0) { wr_ok = 0; break; }
                        off += (u32)w;
                    }
                    if (wr_ok) (void)sc1(82 /* SYS_fsync */, wfd);
                    (void)sc1(57, wfd);
                    if (wr_ok && sc4(38 /* SYS_renameat */, -100, (long)tmp_path, -100, (long)csv_path) == 0) {
                        ok = 1;
                    } else {
                        (void)sc4(35 /* SYS_unlinkat */, -100, (long)tmp_path, 0, 0);
                    }
                }
            }
        }
    }

    if (ok) {
        for (u32 i = 0u; i < SLATE_CLIP_NAME_MAX; i++) d->flag_last_clip[i] = clip_name[i];
        for (u32 i = 0u; i < SLATE_PATH_MAX; i++) d->flag_csv_path[i] = csv_path[i];
        for (u32 i = 0u; i < SLATE_CSV_ROW_MAX; i++) d->flag_last_row[i] = row_buf[i];
        d->flag_last_rating = rating;
        d->last_io_errno = 0u;
        char tbuf[48];
        u32 accent = UX_ACCENT_TEAL;
        (void)sl_format_flag_toast(tbuf, clip_name, rating, &accent);
        slate_emit_toast(tbuf, accent, SLATE_TOAST_STD_MS);
    }
    (void)sc2(215 /* SYS_munmap */, map_r, (long)SLATE_FLAG_SCRATCH_BYTES);
    return ok;
}

void *slate_io_worker_main(void *arg);

__attribute__((noinline))
static int spawn_io_worker(void) {
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    if (H.base < 0x10000ULL || H.e_worker == 0u) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_attr_init_t    fn_ainit = (pt_attr_init_t)dl((void *)0, s_ainit);
    pt_attr_setint_t  fn_adet  = (pt_attr_setint_t)dl((void *)0, s_adet);
    pt_attr_destroy_t fn_adest = (pt_attr_destroy_t)dl((void *)0, s_adest);
    pt_create_t       fn_pcr   = (pt_create_t)dl((void *)0, s_pcr);
    if (!fn_pcr) return 0;

    u8 attr[128];
    for (u32 i = 0u; i < sizeof(attr); i++) attr[i] = 0u;
    int has_attr = 0;
    if (fn_ainit && fn_ainit(attr) == 0) {
        has_attr = 1;
        if (fn_adet) (void)fn_adet(attr, 1); /* PTHREAD_CREATE_DETACHED */
    }
    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0UL;
    int rc = fn_pcr(&tid, has_attr ? (const void *)attr : (const void *)0, entry, (void *)0);
    if (has_attr && fn_adest) (void)fn_adest(attr);
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct slate_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 2u;
    u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < SLATE_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + SLATE_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + SLATE_LABELS[i].va_b);
        if ((cur_a != SLATE_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != SLATE_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[SLATE_NLABELS];
    for (u32 i = 0u; i < SLATE_NLABELS; i++) {
        int id = mk((void *)table, SLATE_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < SLATE_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + SLATE_LABELS[i].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + SLATE_LABELS[i].va_b)) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)sc1(57, fd);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

#else /* HOST_TEST stubs */
extern struct slate_data g_slate_host_data;
#define DATA() (&g_slate_host_data)
extern u32  slate_host_is_menu_open(void);
extern u32  slate_host_read_rec_status(void);
extern void slate_host_capture_telemetry(struct slate_snapshot *out, u32 roll, u32 scene, u32 take,
                                         u32 seq, u32 beep_sync, u32 auto_log);
extern int  slate_host_fire_beep(void);
extern void slate_host_set_cp_hidden(u32 hide);
extern void slate_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern int  slate_host_write_sidecar(volatile struct slate_data *d, const struct slate_snapshot *snap);
extern int  slate_host_run_sd_bench(volatile struct slate_data *d);
extern int  slate_host_write_clip_flag(volatile struct slate_data *d, u32 rating, const struct slate_snapshot *snap);
extern int  slate_host_spawn_worker(void);
extern u32  slate_host_label_make(void);

static u32  is_menu_open(void) { return slate_host_is_menu_open(); }
static u32  read_rec_status_direct(void) { return slate_host_read_rec_status(); }
static void capture_live_telemetry(struct slate_snapshot *o, u32 r, u32 sc, u32 t, u32 sq, u32 bp, u32 al) {
    slate_host_capture_telemetry(o, r, sc, t, sq, bp, al);
}
static int  hw_fire_sync_beep(void) { return slate_host_fire_beep(); }
static void hw_set_cp_widget_hidden(volatile struct slate_data *d, u32 hide) {
    if (hide != 0u) {
        if (d->cp_widget_hidden == 0u) { d->cp_widget_hidden = 1u; slate_host_set_cp_hidden(1u); }
    } else {
        if (d->cp_widget_hidden != 0u) { d->cp_widget_hidden = 0u; slate_host_set_cp_hidden(0u); }
    }
}
static void slate_emit_toast(const char *m, u32 a, u32 dm) { slate_host_emit_toast(m, UX_PRIO_ACTION, a, dm); }
static volatile struct natv_bus *slate_natv_bus(void) { return natv_discover_bus(0ULL); }
static int  posix_write_sidecar(volatile struct slate_data *d, const struct slate_snapshot *s) {
    return slate_host_write_sidecar(d, s);
}
static int  slate_run_sd_bench(volatile struct slate_data *d) {
    return slate_host_run_sd_bench(d);
}
static int  slate_write_clip_flag(volatile struct slate_data *d, u32 rating, const struct slate_snapshot *snap) {
    return slate_host_write_clip_flag(d, rating, snap);
}
static int  spawn_io_worker(void) { return slate_host_spawn_worker(); }
static u32  label_make(void) { return slate_host_label_make(); }
#endif

static void ensure_defaults(volatile struct slate_data *d) {
    if (!__atomic_load_n(&d->inited, __ATOMIC_ACQUIRE)) {
        u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->inited, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->roll     = 1u;
            d->scene    = 1u;
            d->take     = 1u;
            d->auto_log = 0u; /* Starts cleanly Off until user turns Auto-Log On or triggers Show Slate Card */
            d->last     = SLATE_ROW_OFF;
        }
    }
}

static void ensure_labels(void) {
    volatile struct slate_data *d = DATA();
    ensure_defaults(d);
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void copy_snap_to_vol(volatile struct slate_snapshot *dst, const struct slate_snapshot *src) {
    const u8 *s = (const u8 *)src;
    volatile u8 *p = (volatile u8 *)dst;
    for (u32 i = 0u; i < (u32)sizeof(*src); i++) p[i] = s[i];
}

static void copy_vol_to_snap(struct slate_snapshot *dst, const volatile struct slate_snapshot *src) {
    const volatile u8 *s = (const volatile u8 *)src;
    u8 *p = (u8 *)dst;
    for (u32 i = 0u; i < (u32)sizeof(*dst); i++) p[i] = s[i];
}

static void wake_io_worker(volatile struct slate_data *d) {
    u32 expected = SLATE_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &expected, SLATE_WORKER_STARTING, 0,
                                    __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (spawn_io_worker()) {
            d->io_spawns++;
        } else {
            __atomic_store_n(&d->worker_state, SLATE_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
}

static void queue_sidecar_dump(volatile struct slate_data *d, const struct slate_snapshot *snap) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    copy_snap_to_vol(&d->io_snap, snap);
    __atomic_store_n(&d->io_pending, 1u, __ATOMIC_SEQ_CST);
    wake_io_worker(d);
}

static void queue_sd_bench(volatile struct slate_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    __atomic_store_n(&d->bench_pending, 1u, __ATOMIC_SEQ_CST);
    wake_io_worker(d);
}

static u32 next_flag_rating_for_snap(volatile struct slate_data *d, const struct slate_snapshot *snap) {
    u32 prev_r = d->flag_last_rating;
    if (prev_r == SLATE_FLAG_NONE || d->flag_last_clip[0] == '\0') {
        return SLATE_FLAG_KEEP;
    }
    char last_clip[SLATE_CLIP_NAME_MAX];
    for (u32 i = 0u; i < SLATE_CLIP_NAME_MAX; i++) last_clip[i] = d->flag_last_clip[i];
    last_clip[SLATE_CLIP_NAME_MAX - 1u] = '\0';
    if (snap && snap->clip_stem[0] != '\0' && !sl_fname_matches_stem_ci(last_clip, snap->clip_stem)) {
        if (!(snap->clip_stem[0] == 'R' && snap->clip_stem[3] == '_' && snap->clip_stem[4] == 'S')) {
            return SLATE_FLAG_KEEP;
        }
    }
    return sl_flag_next_cycle(prev_r);
}

static void queue_clip_flag(volatile struct slate_data *d, u32 rating, const struct slate_snapshot *snap) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    copy_snap_to_vol(&d->flag_snap, snap);
    __atomic_store_n(&d->flag_req_rating, rating, __ATOMIC_RELEASE);
    __atomic_store_n(&d->flag_pending, 1u, __ATOMIC_SEQ_CST);
    wake_io_worker(d);
}

/* Detached background POSIX JSON sidecar writer & SD speed benchmark worker (never blocks GUI!) */
void *slate_io_worker_main(void *arg) {
    (void)arg;
    volatile struct slate_data *d = DATA();
    __atomic_store_n(&d->worker_state, SLATE_WORKER_RUNNING, __ATOMIC_RELEASE);

#ifndef HOST_TEST
    {
        struct { int sched_priority; } sp;
        sp.sched_priority = 0;
        (void)sc3(119 /* SYS_sched_setscheduler */, 0, 0 /* SCHED_OTHER */, (long)&sp);
    }
#endif

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
        if (__atomic_exchange_n(&d->io_pending, 0u, __ATOMIC_ACQ_REL) != 0u) {
            struct slate_snapshot local_snap;
            copy_vol_to_snap(&local_snap, &d->io_snap);
            if (posix_write_sidecar(d, &local_snap)) {
                d->json_ok++;
            } else {
                d->json_fail++;
            }
            continue;
        }
        if (__atomic_exchange_n(&d->flag_pending, 0u, __ATOMIC_ACQ_REL) != 0u) {
            struct slate_snapshot f_snap;
            copy_vol_to_snap(&f_snap, &d->flag_snap);
            u32 req_r = __atomic_load_n(&d->flag_req_rating, __ATOMIC_ACQUIRE);
            if (slate_write_clip_flag(d, req_r, &f_snap)) {
                d->flag_ok++;
            } else {
                d->flag_fail++;
                slate_emit_toast("CLIP FLAG \xC2\xB7 NO SD CARD", UX_ACCENT_WARN, SLATE_TOAST_STD_MS);
            }
            continue;
        }
        if (__atomic_exchange_n(&d->bench_pending, 0u, __ATOMIC_ACQ_REL) != 0u) {
            if (slate_run_sd_bench(d)) {
                d->bench_ok++;
            } else {
                d->bench_fail++;
                slate_emit_toast("SD BENCH \xC2\xB7 NO SD CARD", UX_ACCENT_WARN, SLATE_TOAST_STD_MS);
            }
            continue;
        }
        /* Dekker exit check: publish STOPPED then re-check pending queues so zero jobs are orphaned! */
        __atomic_store_n(&d->worker_state, SLATE_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
            (__atomic_load_n(&d->io_pending, __ATOMIC_SEQ_CST) != 0u ||
             __atomic_load_n(&d->flag_pending, __ATOMIC_SEQ_CST) != 0u ||
             __atomic_load_n(&d->bench_pending, __ATOMIC_SEQ_CST) != 0u)) {
            u32 exp = SLATE_WORKER_STOPPED;
            if (__atomic_compare_exchange_n(&d->worker_state, &exp, SLATE_WORKER_RUNNING, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                continue;
            }
        }
        d->io_exits++;
        return (void *)0;
    }

    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        volatile struct natv_bus *nb = slate_natv_bus();
        if (nb) {
            (void)natv_clear_card(nb, NATV_SRC_SLATE);
            (void)natv_clear_pill(nb, NATV_SRC_SLATE);
        }
    }
    __atomic_store_n(&d->worker_state, SLATE_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->io_exits++;
    return (void *)0;
}

/* Wave 39: Full-Bleed Open-Gate-Aware Digital Clapboard Renderer (640x480 LCD & 1024x768 EVF):
 *   - 100% flush edge-to-edge top-to-bottom (ZERO wasted letterbox bottom margin!)
 *   - Crisp Cinema Clapboard Chevron Top Bar (turns solid optical flash bar for first 6 frames)
 *   - Subtle Corner Alignment Ticks inside all 4 board corners
 *   - High-contrast bold ROLL / SCENE / TAKE, giant live SMPTE TC, live FPS, LENS, COLOR profile
 *   - Flush bottom-edge 2.0 s countdown progress rail (CP exposure widgets hidden during clap!) */
static u32 slate_resolve_color_tag(const struct slate_snapshot *s, char out[16]) {
    u32 p = 0u;
    if (s->log_shoot != 0u) {
        p = sl_append_str(out, p, 16u, "S-LOG3");
    } else if (s->pp == 11u) {
        p = sl_append_str(out, p, 16u, "S-CINE");
    } else if (s->pp == 8u || s->pp == 9u) {
        p = sl_append_str(out, p, 16u, "S-LOG3");
    } else if (s->pp == 10u) {
        p = sl_append_str(out, p, 16u, "HLG3");
    } else if (s->pp > 0u) {
        p = sl_append_str(out, p, 16u, "PP");
        p = sl_append_u32(out, p, 16u, s->pp);
    } else {
        p = sl_append_str(out, p, 16u, "REC709");
    }
    out[p] = '\0';
    return p;
}

static u32 slate_text_width_utf8(const char *s, u32 scale) {
    if (!s || scale == 0u) return 0u;
    u32 n = 0u;
    for (u32 i = 0u; s[i] != '\0'; i++) {
        if ((u8)s[i] == 0xC2u && (u8)s[i + 1u] == 0xB7u) { i++; }
        n++;
    }
    return (n > 0u) ? ((n * 6u - 1u) * scale) : 0u;
}

static u32 slate_center_x_utf8(u32 x0, u32 w, const char *s, u32 scale) {
    u32 tw = slate_text_width_utf8(s, scale);
    return (tw >= w) ? x0 : (x0 + ((w - tw) >> 1u));
}

static void slate_draw_text_utf8(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                 u32 x0, u32 y0, u32 scale, const char *s,
                                 u16 px4444, u32 px8888) {
    if (!s || scale == 0u) return;
    u32 cx = x0;
    for (u32 i = 0u; s[i] != '\0'; i++) {
        char ch = s[i];
        if ((u8)ch == 0xC2u && (u8)s[i + 1u] == 0xB7u) {
            ch = '*'; /* crisp centered cinema middot glyph in sl_glyph_5x7 */
            i++;
        }
        u8 g[7];
        sl_glyph_5x7(ch, g);
        for (u32 ry = 0u; ry < 7u; ry++) {
            u8 bits = g[ry];
            for (u32 rx = 0u; rx < 5u; rx++) {
                if ((bits & (1u << (4u - rx))) != 0u) {
                    sl_fill_rect(dst, bw, bh, rowpx, fmt,
                                 cx + rx * scale, y0 + ry * scale, scale, scale,
                                 px4444, px8888);
                }
            }
        }
        cx += 6u * scale;
        if (cx >= bw) break;
    }
}

__attribute__((noinline))
static u32 slate_render_fullbleed_v39(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                      const struct slate_snapshot *s, u32 live_fps,
                                      u32 flash_inv, u32 rem_frames, u32 total_frames) {
    if (!dst || !s || bw < 160u || bh < 120u || rowpx < bw) return 0u;
    if (total_frames == 0u) total_frames = SLATE_CARD_HOLD_FRAMES;
    if (rem_frames > total_frames) rem_frames = total_frames;

    const u16 C4_BG    = 0x111Fu;  const u32 C8_BG    = 0xFF121010u;
    const u16 C4_PANEL = 0x223Fu;  const u32 C8_PANEL = 0xFF26201Eu;
    const u16 C4_WHITE = 0xFFFFu;  const u32 C8_WHITE = 0xFFFFFFFFu;
    const u16 C4_BLACK = 0x000Fu;  const u32 C8_BLACK = 0xFF000000u;
    const u16 C4_GOLD  = 0xFA2Fu;  const u32 C8_GOLD  = 0xFF23A6F5u;
    const u16 C4_CYAN  = 0x3BFFu;  const u32 C8_CYAN  = 0xFFF8BD38u;
    const u16 C4_TEAL  = 0x1C9Fu;  const u32 C8_TEAL  = 0xFF90C810u;
    const u16 C4_DIM   = 0x99AFu;  const u32 C8_DIM   = 0xFFA8A098u;
    const u16 C4_RULE  = 0x556Fu;  const u32 C8_RULE  = 0xFF645E5Au;

    /* 100% Full-Bleed Flush: x = 0..bw-1, y = 0..bh-1 (ZERO letterbox waste!) */
    u32 rim  = flash_inv ? 4u : 3u;
    u32 ix   = rim, iy = rim;
    u32 iw   = (bw > 2u * rim) ? (bw - 2u * rim) : bw;
    u32 ih   = (bh > 2u * rim) ? (bh - 2u * rim) : bh;
    u32 rule = (bh >= 640u) ? 3u : 2u;

    sl_fill_rect(dst, bw, bh, rowpx, fmt, 0u, 0u, bw, bh,
                 flash_inv ? C4_GOLD : C4_WHITE, flash_inv ? C8_GOLD : C8_WHITE);
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy, iw, ih, C4_BG, C8_BG);

    u32 sc_sm = (bw >= 900u && bh >= 640u) ? 2u : 1u;
    u32 sc_md = (bw >= 900u && bh >= 640u) ? 3u : ((bw >= 560u) ? 2u : 1u);
    u32 sc_lg = (bw >= 900u && bh >= 640u) ? 7u : ((bw >= 560u) ? 5u : 2u);
    u32 sc_tc = (bw >= 900u && bh >= 640u) ? 7u : ((bw >= 560u) ? 5u : 3u);

    /* ZONE 1: Top Cinema Clapboard Chevron Bar (flush to top rim!) */
    u32 bar_h = (ih * 14u) / 100u;
    if (bar_h < 36u) bar_h = 36u;
    if (bar_h > 112u) bar_h = 112u;
    u32 stripe = bw / 18u;
    if (stripe < 18u) stripe = 18u;

    if (flash_inv) {
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy, iw, bar_h, C4_WHITE, C8_WHITE);
        const char *fl_txt = "SYNC CLAP FLASH \xC2\xB7 OPTICAL MARK";
        u32 sc_fl = (bw >= 900u && bh >= 640u) ? 3u : ((bw >= 560u) ? 2u : 1u);
        u32 fx = slate_center_x_utf8(ix, iw, fl_txt, sc_fl);
        u32 fy = iy + ((bar_h > 7u * sc_fl) ? ((bar_h - 7u * sc_fl) >> 1u) : 2u);
        slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, fx, fy, sc_fl, fl_txt, C4_BLACK, C8_BLACK);
    } else {
        /* Crisp symmetric cinema chevron bars meeting cleanly at frame center */
        u32 half_w = iw >> 1u;
        for (u32 y = 0u; y < bar_h; y++) {
            u32 py = iy + y;
            for (u32 x = 0u; x < iw; x++) {
                u32 dx = (x < half_w) ? (half_w - 1u - x) : (x - half_w);
                u32 phase = ((dx + y) / stripe) & 1u;
                sl_put_px(dst, rowpx, fmt, ix + x, py,
                          phase ? C4_WHITE : C4_BLACK,
                          phase ? C8_WHITE : C8_BLACK);
            }
        }
    }
    u32 div_h = rule + 1u;
    sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, iy + bar_h, iw, div_h,
                 flash_inv ? C4_GOLD : C4_WHITE, flash_inv ? C8_GOLD : C8_WHITE);

    /* Full-bleed vertical budget from top hinge down to exact bottom rim (0 wasted letterbox margin!) */
    u32 body_y = iy + bar_h + div_h;
    u32 body_h = (iy + ih > body_y) ? (iy + ih - body_y) : 0u;
    if (body_h < 80u) return 1u;

    u32 h_hdr  = (body_h * 12u) / 100u; /* Zone 2: PROD | CLIP + FPS + COLOR */
    u32 h_tc   = (body_h * 28u) / 100u; /* Zone 3: Giant SMPTE TC LED Band */
    u32 h_rst  = (body_h * 34u) / 100u; /* Zone 4: Maximized ROLL | SCENE | TAKE Grid */
    u32 h_meta = (body_h * 14u) / 100u; /* Zone 5: Live FPS / LENS / EXP / COLOR strip */
    u32 y_hdr  = body_y;
    u32 y_tc   = y_hdr + h_hdr;
    u32 y_rst  = y_tc + h_tc;
    u32 y_meta = y_rst + h_rst;
    u32 y_foot = y_meta + h_meta;
    u32 foot_end = body_y + body_h;
    u32 h_foot = (foot_end > y_foot) ? (foot_end - y_foot) : 0u;
    u32 pad_x  = (bw >= 900u) ? 24u : 14u;

    /* ZONE 2: Production Header + Clip Stem */
    {
        const char *prod_txt = flash_inv ? "A7CII SLATE \xC2\xB7 SYNC CLAP" : "A7CII DIGITAL SLATE";
        char clp[40];
        u32 p = 0u;
        p = sl_append_str(clp, p, sizeof(clp), "CLIP ");
        p = sl_append_str(clp, p, sizeof(clp), s->clip_stem);
        clp[p] = '\0';

        u32 ty = y_hdr + ((h_hdr > 7u * sc_md) ? ((h_hdr - 7u * sc_md) >> 1u) : 2u);
        u32 tw_l = slate_text_width_utf8(prod_txt, sc_md);
        u32 tw_r = slate_text_width_utf8(clp, sc_md);
        if (tw_l + tw_r + 3u * pad_x <= iw) {
            slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, ix + pad_x, ty, sc_md, prod_txt,
                                 flash_inv ? C4_GOLD : C4_WHITE, flash_inv ? C8_GOLD : C8_WHITE);
            slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, ix + iw - pad_x - tw_r, ty, sc_md, clp,
                                 C4_CYAN, C8_CYAN);
        } else {
            slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, slate_center_x_utf8(ix, iw, prod_txt, sc_md),
                                 ty, sc_md, prod_txt,
                                 flash_inv ? C4_GOLD : C4_CYAN, flash_inv ? C8_GOLD : C8_CYAN);
        }
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_tc - rule, iw, rule, C4_RULE, C8_RULE);
    }

    /* ZONE 3: Giant Centered SMPTE TC LED Display */
    {
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_tc, iw, h_tc, C4_PANEL, C8_PANEL);
        char tcb[32];
        u32 p = 0u;
        p = sl_append_str(tcb, p, sizeof(tcb), "TC ");
        p = sl_format_tc(tcb, p, sizeof(tcb), s);
        tcb[p] = '\0';
        u32 sc_use = sc_tc;
        while (sc_use > 1u && (slate_text_width_utf8(tcb, sc_use) + 16u > iw || 7u * sc_use + 8u > h_tc)) {
            sc_use--;
        }
        u32 ty = y_tc + ((h_tc > 7u * sc_use) ? ((h_tc - 7u * sc_use) >> 1u) : 2u);
        slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, slate_center_x_utf8(ix, iw, tcb, sc_use), ty,
                             sc_use, tcb, C4_GOLD, C8_GOLD);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_rst - rule, iw, rule, C4_WHITE, C8_WHITE);
    }

    /* ZONE 4: High-Contrast Bold 3-Column ROLL | SCENE | TAKE Grid */
    {
        u32 c1 = iw / 3u;
        u32 c2 = (iw * 2u) / 3u;
        u32 cell_x[3] = { ix, ix + c1, ix + c2 };
        u32 cell_w[3] = { c1, c2 - c1, iw - c2 };
        static const char hdrs[3][8] = { "ROLL", "SCENE", "TAKE" };

        char v_roll[12], v_scn[12], v_tk[12];
        u32 p = 0u;
        p = sl_append_roll_code(v_roll, p, sizeof(v_roll), s->roll); v_roll[p] = '\0';
        p = 0u; p = sl_append_u2(v_scn, p, sizeof(v_scn), s->scene); v_scn[p]  = '\0';
        p = 0u; p = sl_append_u2(v_tk,  p, sizeof(v_tk),  s->take);  v_tk[p]   = '\0';
        const char *vals[3] = { v_roll, v_scn, v_tk };

        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix + c1, y_rst, rule, h_rst, C4_RULE, C8_RULE);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix + c2, y_rst, rule, h_rst, C4_RULE, C8_RULE);

        u32 lbl_y = y_rst + ((h_rst > 7u * sc_sm + 7u * sc_lg + 20u) ? 12u : 5u);
        u32 val_area_y = lbl_y + 7u * sc_sm + 6u;
        u32 val_area_h = (y_meta > val_area_y + rule) ? (y_meta - rule - val_area_y) : 1u;
        u32 sc_v = sc_lg;
        while (sc_v > 1u && 7u * sc_v + 4u > val_area_h) sc_v--;
        u32 val_y = val_area_y + ((val_area_h > 7u * sc_v) ? ((val_area_h - 7u * sc_v) >> 1u) : 0u);

        for (u32 k = 0u; k < 3u; k++) {
            slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, slate_center_x_utf8(cell_x[k], cell_w[k], hdrs[k], sc_sm),
                                 lbl_y, sc_sm, hdrs[k], C4_DIM, C8_DIM);
            slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, slate_center_x_utf8(cell_x[k], cell_w[k], vals[k], sc_v),
                                 val_y, sc_v, vals[k], C4_WHITE, C8_WHITE);
        }
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_meta - rule, iw, rule, C4_RULE, C8_RULE);
    }

    /* ZONE 5: Live FPS · LENS · SHUTTER · ISO · COLOR · SENSOR Metadata Strip */
    {
        char meta[88], col_tag[16];
        (void)slate_resolve_color_tag(s, col_tag);
        u32 fps_use = (live_fps >= 12u && live_fps <= 240u) ? live_fps : 24u;
        u32 p = 0u;
        p = sl_append_u32(meta, p, sizeof(meta), fps_use);
        p = sl_append_str(meta, p, sizeof(meta), "P \xC2\xB7 ");
        if (s->focal_mm > 0u) {
            p = sl_append_u32(meta, p, sizeof(meta), s->focal_mm);
            p = sl_append_str(meta, p, sizeof(meta), "MM");
        } else {
            p = sl_append_str(meta, p, sizeof(meta), "LENS");
        }
        if (s->aperture_x10 > 0u) {
            p = sl_append_str(meta, p, sizeof(meta), " F");
            p = sl_append_u32(meta, p, sizeof(meta), s->aperture_x10 / 10u);
            p = sl_append_ch(meta, p, sizeof(meta), '.');
            p = sl_append_ch(meta, p, sizeof(meta), (char)('0' + (s->aperture_x10 % 10u)));
        }
        if (s->shutter_num > 0u && s->shutter_den > 0u) {
            p = sl_append_str(meta, p, sizeof(meta), " \xC2\xB7 ");
            p = sl_append_u32(meta, p, sizeof(meta), s->shutter_num);
            if (s->shutter_den > 1u) {
                p = sl_append_ch(meta, p, sizeof(meta), '/');
                p = sl_append_u32(meta, p, sizeof(meta), s->shutter_den);
            }
        }
        if (s->iso > 0u) {
            p = sl_append_str(meta, p, sizeof(meta), " \xC2\xB7 ISO");
            p = sl_append_u32(meta, p, sizeof(meta), s->iso);
        }
        p = sl_append_str(meta, p, sizeof(meta), " \xC2\xB7 ");
        p = sl_append_str(meta, p, sizeof(meta), col_tag);
        p = sl_append_str(meta, p, sizeof(meta), s->apsc ? " \xC2\xB7 S35" : " \xC2\xB7 FF");
        meta[p] = '\0';

        u32 sc_m = sc_md;
        while (sc_m > 1u && (slate_text_width_utf8(meta, sc_m) + 2u * pad_x > iw || 7u * sc_m + 6u > h_meta)) {
            sc_m--;
        }
        u32 ty = y_meta + ((h_meta > 7u * sc_m) ? ((h_meta - 7u * sc_m) >> 1u) : 2u);
        slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, slate_center_x_utf8(ix, iw, meta, sc_m), ty,
                             sc_m, meta, C4_TEAL, C8_TEAL);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, y_foot - rule, iw, rule, C4_RULE, C8_RULE);
    }

    /* ZONE 6: Flush Bottom-Edge Status Line + Full-Bleed 2.0 s Countdown Rail (0 wasted margin!) */
    if (h_foot >= 12u) {
        u32 prog_h = (bh >= 640u) ? 10u : 6u;
        u32 txt_h  = (h_foot > prog_h + 2u) ? (h_foot - prog_h - 2u) : 0u;
        if (txt_h >= 7u * sc_sm) {
            char ft[48];
            u32 p = 0u;
            p = sl_append_str(ft, p, sizeof(ft), "ILCE-7CM2 \xC2\xB7 CLAP #");
            p = sl_append_u32(ft, p, sizeof(ft), s->slate_seq);
            if (s->wb_k >= 2000u && s->wb_k <= 15000u) {
                p = sl_append_str(ft, p, sizeof(ft), " \xC2\xB7 ");
                p = sl_append_u32(ft, p, sizeof(ft), s->wb_k);
                p = sl_append_ch(ft, p, sizeof(ft), 'K');
            }
            ft[p] = '\0';
            u32 ty = y_foot + ((txt_h - 7u * sc_sm) >> 1u);
            slate_draw_text_utf8(dst, bw, bh, rowpx, fmt, slate_center_x_utf8(ix, iw, ft, sc_sm), ty,
                                 sc_sm, ft, C4_DIM, C8_DIM);
        }
        u32 py = foot_end - prog_h;
        u32 fill_w = (iw * rem_frames) / total_frames;
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, py, iw, prog_h, C4_PANEL, C8_PANEL);
        if (fill_w > 0u) {
            sl_fill_rect(dst, bw, bh, rowpx, fmt, ix, py, fill_w, prog_h, C4_GOLD, C8_GOLD);
        }
    }

    /* Subtle Cinema Corner Alignment Ticks inset cleanly inside all 4 corners */
    {
        u32 tk_len = (bw >= 900u) ? 20u : 12u;
        u32 tk_t   = (bw >= 900u) ? 2u : 1u;
        u32 ins    = rim + 4u;
        u16 tc4    = flash_inv ? C4_BLACK : C4_GOLD;
        u32 tc8    = flash_inv ? C8_BLACK : C8_GOLD;
        /* Top-left & Top-right */
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ins, ins, tk_len, tk_t, tc4, tc8);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ins, ins, tk_t, tk_len, tc4, tc8);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, bw - ins - tk_len, ins, tk_len, tk_t, tc4, tc8);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, bw - ins - tk_t,   ins, tk_t, tk_len, tc4, tc8);
        /* Bottom-left & Bottom-right (above bottom progress rail) */
        u32 by = bh - ins;
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ins, by - tk_t, tk_len, tk_t, C4_GOLD, C8_GOLD);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, ins, by - tk_len, tk_t, tk_len, C4_GOLD, C8_GOLD);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, bw - ins - tk_len, by - tk_t, tk_len, tk_t, C4_GOLD, C8_GOLD);
        sl_fill_rect(dst, bw, bh, rowpx, fmt, bw - ins - tk_t,   by - tk_len, tk_t, tk_len, C4_GOLD, C8_GOLD);
    }
    return 1u;
}

/* Wave 41: Native Interactive Clapper Card + Auto-Log Corner Pill helpers */
static void slate_sync_natv_pill(volatile struct slate_data *d) {
    volatile struct natv_bus *nb = slate_natv_bus();
    if (!nb) return;
    if (d->auto_log != 0u) {
        char pbuf[NATV_PILL_TEXT_CAP];
        u32 p = 0u;
        p = sl_append_str(pbuf, p, sizeof(pbuf), "SLATE R");
        p = sl_append_u2(pbuf, p, sizeof(pbuf), d->roll);
        p = sl_append_str(pbuf, p, sizeof(pbuf), " S");
        p = sl_append_u2(pbuf, p, sizeof(pbuf), d->scene);
        p = sl_append_str(pbuf, p, sizeof(pbuf), " T");
        p = sl_append_u2(pbuf, p, sizeof(pbuf), d->take);
        pbuf[p] = '\0';
        (void)natv_publish_pill(nb, NATV_SRC_SLATE, NATV_ACCENT_GOLD,
                                NATV_PF_SHOW_REC, 0u, 0u, pbuf);
    } else {
        (void)natv_clear_pill(nb, NATV_SRC_SLATE);
    }
}

__attribute__((noinline))
static void slate_publish_natv_card(volatile struct slate_data *d) {
    volatile struct natv_bus *nb = slate_natv_bus();
    if (!nb) return;
    struct slate_snapshot snap;
    capture_live_telemetry(&snap, d->roll, d->scene, d->take, d->slate_seq, 0u, d->auto_log);
    struct natv_card c;
    natv_zero_card(&c);
    c.src_id = NATV_SRC_SLATE;
    c.kind   = NATV_KIND_CARD_CENTER;
    c.accent = NATV_ACCENT_GOLD;
    c.flags  = NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR | NATV_F_CAPTURE_UD |
               NATV_F_CAPTURE_TRASH | NATV_F_DISMISS_MENU |
               NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN;
    c.ttl_ms = 0u;
    natv_copy_str(c.title, sizeof(c.title), "DIGITAL SLATE");
    {
        u32 p = 0u;
        p = sl_append_str(c.line1, p, sizeof(c.line1), "ROLL R");
        p = sl_append_u2(c.line1, p, sizeof(c.line1), d->roll);
        p = sl_append_str(c.line1, p, sizeof(c.line1), " * SC ");
        p = sl_append_u2(c.line1, p, sizeof(c.line1), d->scene);
        p = sl_append_str(c.line1, p, sizeof(c.line1), " * TK ");
        p = sl_append_u2(c.line1, p, sizeof(c.line1), d->take);
        c.line1[p] = '\0';
    }
    {
        u32 p = 0u;
        p = sl_append_str(c.line2, p, sizeof(c.line2), "TC ");
        p = sl_format_tc(c.line2, p, sizeof(c.line2), &snap);
        p = sl_append_str(c.line2, p, sizeof(c.line2),
                          d->auto_log ? " * AUTO-LOG ON" : " * AUTO-LOG OFF");
        c.line2[p] = '\0';
    }
    {
        u32 p = 0u;
        p = sl_append_str(c.line3, p, sizeof(c.line3), "CLIP ");
        p = sl_append_str(c.line3, p, sizeof(c.line3), snap.clip_stem);
        if (d->flag_last_rating != SLATE_FLAG_NONE) {
            p = sl_append_str(c.line3, p, sizeof(c.line3), " * FLAG ");
            p = sl_append_str(c.line3, p, sizeof(c.line3), sl_flag_rating_str(d->flag_last_rating));
        } else {
            p = sl_append_str(c.line3, p, sizeof(c.line3), " * CLAP #");
            p = sl_append_u32(c.line3, p, sizeof(c.line3), d->slate_seq);
        }
        c.line3[p] = '\0';
    }
    natv_copy_str(c.hints, sizeof(c.hints), "[CTR]CLAP [U]FLAG [D]NG [R]TK+ [L]SC+");
    (void)natv_publish_card(nb, &c);
    slate_sync_natv_pill(d);
}

static void slate_clear_natv_all(volatile struct slate_data *d) {
    d->natv_card_open = 0u;
    volatile struct natv_bus *nb = slate_natv_bus();
    if (nb) {
        (void)natv_clear_card(nb, NATV_SRC_SLATE);
        (void)natv_clear_pill(nb, NATV_SRC_SLATE);
    }
}

static void format_rst_toast(char out[48], const char *prefix, u32 roll, u32 scene, u32 take, const char *suffix) {
    u32 p = 0u;
    out[0] = '\0';
    if (prefix && prefix[0]) p = sl_append_str(out, p, 48u, prefix);
    p = sl_format_rst_label(out, p, 48u, roll, scene, take);
    if (suffix && suffix[0]) p = sl_append_str(out, p, 48u, suffix);
    out[p] = '\0';
}

/* Execute live optical clapboard trigger (called immediately if already on LiveView, or on first
 * LiveView frame after Menu exit when armed from Sony's Menu!).
 * Fires hardware sync beep + captures live SMPTE TC + arms 6-frame (~100 ms) white flash &
 * 120-frame (2.0 s @ 60 fps) readable optical clapboard + queues isolated JSON sidecar + bumps take. */
static void trigger_clap_now(volatile struct slate_data *d) {
    u32 seq = d->slate_seq + 1u;
    d->slate_seq = seq;
    int b_ok = hw_fire_sync_beep();
    if (b_ok) d->beep_ok++; else d->beep_fail++;

    struct slate_snapshot snap;
    capture_live_telemetry(&snap, d->roll, d->scene, d->take, seq, (u32)b_ok, 0u);
    copy_snap_to_vol(&d->card_snap, &snap);
    { volatile struct natv_bus *nb = slate_natv_bus(); if (nb) (void)natv_clear_card(nb, NATV_SRC_SLATE); }
    hw_set_cp_widget_hidden(d, 1u); /* Hide Sony CP Shutter/F-stop/ISO widgets cleanly behind board! */
    d->card_flash_frames = SLATE_CARD_FLASH_FRAMES; /* 6 frames (~100 ms) bright white optical flash */
    __atomic_store_n(&d->card_frames, SLATE_CARD_HOLD_FRAMES, __ATOMIC_RELEASE); /* 120 frames (2.0 s @ 60 fps) */
    queue_sidecar_dump(d, &snap);

    char tbuf[48];
    format_rst_toast(tbuf, "", snap.roll, snap.scene, snap.take,
                     b_ok ? " \xC2\xB7 CLAP 2.0S + BEEP" : " \xC2\xB7 CLAP 2.0S");
    slate_emit_toast(tbuf, UX_ACCENT_GOLD, SLATE_TOAST_STD_MS);

    d->take = (d->take < SLATE_MAX_TAKE) ? (d->take + 1u) : 1u;
    slate_sync_natv_pill(d);
}

static void execute_menu_row(volatile struct slate_data *d, u32 row) {
    ensure_defaults(d);
    char tbuf[48];

    if (row == SLATE_ROW_OFF) {
        __atomic_store_n(&d->card_armed, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->card_frames, 0u, __ATOMIC_RELEASE);
        d->card_flash_frames = 0u;
        hw_set_cp_widget_hidden(d, 0u);
        d->auto_log = 0u;
        d->last = SLATE_ROW_OFF;
        slate_clear_natv_all(d);
        slate_emit_toast("SLATE \xC2\xB7 OFF", UX_ACCENT_SLATE, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_CLAP_BEEP) {
        d->natv_card_open = 1u;
        if (is_menu_open() != 0u) {
            /* Wave 31 UX Fix: Defer optical clapboard + sync beep until Sony's opaque Menu closes! */
            struct slate_snapshot prev_snap;
            capture_live_telemetry(&prev_snap, d->roll, d->scene, d->take, d->slate_seq + 1u, 0u, 0u);
            copy_snap_to_vol(&d->card_snap, &prev_snap);
            __atomic_store_n(&d->card_armed, 1u, __ATOMIC_RELEASE);
            d->card_armed_cnt++;
            slate_publish_natv_card(d);
            slate_emit_toast("SLATE ARMED \xE2\x80\x94 EXIT MENU TO CLAP", UX_ACCENT_GOLD, 2400u);
            return;
        }
        trigger_clap_now(d);
        return;
    }

    if (row == SLATE_ROW_AUTOLOG) {
        d->auto_log = d->auto_log ? 0u : 1u;
        if (!d->auto_log &&
            __atomic_load_n(&d->card_armed, __ATOMIC_ACQUIRE) == 0u &&
            __atomic_load_n(&d->card_frames, __ATOMIC_ACQUIRE) == 0u) {
            d->last = SLATE_ROW_OFF;
            slate_clear_natv_all(d);
        } else {
            d->last = SLATE_ROW_AUTOLOG;
            d->natv_card_open = 1u;
            slate_publish_natv_card(d);
        }
        slate_emit_toast(d->auto_log ? "SLATE AUTO-LOG: ON" : "SLATE AUTO-LOG: OFF",
                         d->auto_log ? UX_ACCENT_TEAL : UX_ACCENT_SLATE, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_NEXT_TAKE) {
        d->take = (d->take < SLATE_MAX_TAKE) ? (d->take + 1u) : 1u;
        d->natv_card_open = 1u;
        slate_publish_natv_card(d);
        format_rst_toast(tbuf, "", d->roll, d->scene, d->take, "");
        slate_emit_toast(tbuf, UX_ACCENT_CYAN, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_NEXT_SCENE) {
        d->scene = (d->scene < SLATE_MAX_SCENE) ? (d->scene + 1u) : 1u;
        d->take  = 1u;
        d->natv_card_open = 1u;
        slate_publish_natv_card(d);
        format_rst_toast(tbuf, "", d->roll, d->scene, d->take, "");
        slate_emit_toast(tbuf, UX_ACCENT_CYAN, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_NEXT_ROLL) {
        d->roll  = (d->roll < SLATE_MAX_ROLL) ? (d->roll + 1u) : 1u;
        d->scene = 1u;
        d->take  = 1u;
        d->natv_card_open = 1u;
        slate_publish_natv_card(d);
        format_rst_toast(tbuf, "", d->roll, d->scene, d->take, "");
        slate_emit_toast(tbuf, UX_ACCENT_CYAN, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_FLAG_CLIP) {
        u32 seq = d->slate_seq + 1u;
        d->slate_seq = seq;
        struct slate_snapshot snap;
        capture_live_telemetry(&snap, d->roll, d->scene, d->take, seq, 0u, 0u);
        u32 rating = next_flag_rating_for_snap(d, &snap);
        queue_sidecar_dump(d, &snap);
        queue_clip_flag(d, rating, &snap);
        d->natv_card_open = 1u;
        slate_publish_natv_card(d);
        return;
    }

    if (row == SLATE_ROW_SD_BENCH) {
        d->natv_card_open = 1u;
        slate_publish_natv_card(d);
        slate_emit_toast("SD BENCH \xC2\xB7 TESTING 8MB...", UX_ACCENT_CYAN, SLATE_TOAST_SHORT_MS);
        queue_sd_bench(d);
        return;
    }
}

/*
 * 0-Cave OffBitmap Peer Render Hook (`hdr.e_hook @ +0x34`), polled at 60 fps by xpan_stills_c2_v1!
 *   - Menu-Exit Deferral: while menu_open != 0, returns 0 without consuming card_armed or card_frames!
 *   - On first LiveView frame (!menu_open) with card_armed == 1: fires sync beep, captures live TC,
 *     arms 6-frame (~100 ms) white sync flash + 120-frame (2.0 s @ 60 fps) readable optical clapboard!
 *   - dst_virt == NULL: tick REC-edge auto-log watcher; return 1 if armed/active on LiveView!
 *   - dst_virt != NULL: paint 2.0 s high-contrast optical clapboard card onto OffBitmap, decrement frame count!
 */
u32 slate_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct slate_data *d = DATA();
    ensure_defaults(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        hw_set_cp_widget_hidden(d, 0u);
        slate_clear_natv_all(d);
        return 0u;
    }

    /* REC-edge Auto-Log watcher (0->2 capture TC-in/clip; 2->0 queue isolated JSON sidecar + bump take) */
    u32 rec = read_rec_status_direct();
    u32 prev = d->prev_rec_stat;
    if (rec != prev) {
        d->prev_rec_stat = rec;
        if (d->auto_log) {
            if (prev == 0u && (rec == 1u || rec == 2u)) {
                d->rec_edge_in++;
                struct slate_snapshot s_in;
                capture_live_telemetry(&s_in, d->roll, d->scene, d->take, d->slate_seq, 0u, 1u);
                copy_snap_to_vol(&d->rec_in_snap, &s_in);
            } else if ((prev == 1u || prev == 2u) && rec == 0u) {
                d->rec_edge_out++;
                u32 seq = d->slate_seq + 1u;
                d->slate_seq = seq;
                struct slate_snapshot s_out;
                capture_live_telemetry(&s_out, d->roll, d->scene, d->take, seq, 0u, 1u);
                /* Preserve TC-in if live TC reset to 0 on REC stop */
                if ((s_out.tc_hh | s_out.tc_mm | s_out.tc_ss | s_out.tc_ff) == 0u) {
                    struct slate_snapshot s_in;
                    copy_vol_to_snap(&s_in, &d->rec_in_snap);
                    s_out.tc_hh = s_in.tc_hh; s_out.tc_mm = s_in.tc_mm;
                    s_out.tc_ss = s_in.tc_ss; s_out.tc_ff = s_in.tc_ff;
                    s_out.tc_drop = s_in.tc_drop;
                }
                queue_sidecar_dump(d, &s_out);
                char lbuf[48];
                format_rst_toast(lbuf, "LOGGED: ", s_out.roll, s_out.scene, s_out.take, "");
                slate_emit_toast(lbuf, UX_ACCENT_TEAL, SLATE_TOAST_SHORT_MS);
                d->take = (d->take < SLATE_MAX_TAKE) ? (d->take + 1u) : 1u;
                slate_sync_natv_pill(d);
                if (d->natv_card_open != 0u) slate_publish_natv_card(d);
            }
        }
    }

    /* Strictly defer card activation & countdown while Sony's opaque Menu / Dialog is open! */
    if (is_menu_open() != 0u) {
        hw_set_cp_widget_hidden(d, 0u);
        return 0u;
    }

    /* Wave 41: Poll NATV key mailbox for live [CTR] clap / [R] TK+1 / [L] SC+1 / [MENU] hide */
    {
        volatile struct natv_bus *nb = slate_natv_bus();
        if (nb) {
            u32 last_seq = d->natv_last_seq;
            u32 act = natv_poll_action(nb, NATV_SRC_SLATE, &last_seq);
            d->natv_last_seq = last_seq;
            if (act == NATV_KEY_CENTER) {
                __atomic_store_n(&d->card_armed, 0u, __ATOMIC_RELEASE);
                trigger_clap_now(d);
            } else if (act == NATV_KEY_RIGHT) {
                d->take = (d->take < SLATE_MAX_TAKE) ? (d->take + 1u) : 1u;
                d->natv_card_open = 1u;
                slate_publish_natv_card(d);
            } else if (act == NATV_KEY_LEFT) {
                d->scene = (d->scene < SLATE_MAX_SCENE) ? (d->scene + 1u) : 1u;
                d->take  = 1u;
                d->natv_card_open = 1u;
                slate_publish_natv_card(d);
            } else if (act == NATV_KEY_UP) {
                struct slate_snapshot fsnap;
                capture_live_telemetry(&fsnap, d->roll, d->scene, d->take, d->slate_seq, 0u, 0u);
                u32 rating = next_flag_rating_for_snap(d, &fsnap);
                queue_clip_flag(d, rating, &fsnap);
                d->natv_card_open = 1u;
                slate_publish_natv_card(d);
            } else if (act == NATV_KEY_DOWN || act == NATV_KEY_TRASH) {
                struct slate_snapshot fsnap;
                capture_live_telemetry(&fsnap, d->roll, d->scene, d->take, d->slate_seq, 0u, 0u);
                queue_clip_flag(d, SLATE_FLAG_NG, &fsnap);
                d->natv_card_open = 1u;
                slate_publish_natv_card(d);
            } else if (act == NATV_KEY_MENU) {
                d->natv_card_open = 0u;
                (void)natv_clear_card(nb, NATV_SRC_SLATE);
                slate_sync_natv_pill(d);
            }
        }
    }

    u32 armed = __atomic_load_n(&d->card_armed, __ATOMIC_ACQUIRE);
    u32 rem   = __atomic_load_n(&d->card_frames, __ATOMIC_ACQUIRE);
    if (!dst_virt) {
        if (d->natv_card_open != 0u && armed == 0u && rem == 0u) {
            if (++d->natv_tc_div >= 10u) {
                d->natv_tc_div = 0u;
                volatile struct natv_bus *nb = slate_natv_bus();
                if (nb && nb->card.seq != 0u && nb->card.src_id == NATV_SRC_SLATE) {
                    slate_publish_natv_card(d);
                }
            }
        }
        return (armed != 0u || rem > 0u) ? 1u : 0u;
    }

    if (armed != 0u && __atomic_exchange_n(&d->card_armed, 0u, __ATOMIC_ACQ_REL) != 0u) {
        trigger_clap_now(d);
        rem = __atomic_load_n(&d->card_frames, __ATOMIC_ACQUIRE);
    }
    if (rem == 0u) return 0u;

    struct slate_snapshot snap;
    copy_vol_to_snap(&snap, &d->card_snap);
    u32 flash = 0u;
    if (d->card_flash_frames > 0u) {
        flash = 1u;
        d->card_flash_frames--;
    }
    u32 painted = slate_render_fullbleed_v39(dst_virt, bmp_w, bmp_h, rowpx, fmt, &snap,
                                             d->live_fps, flash, rem, SLATE_CARD_HOLD_FRAMES);
    if (rem > 0u) {
        __atomic_store_n(&d->card_frames, rem - 1u, __ATOMIC_RELEASE);
        if (rem == 1u) {
            hw_set_cp_widget_hidden(d, 0u); /* Clap complete -> restore Sony CP exposure bar! */
            if (d->natv_card_open != 0u) {
                slate_publish_natv_card(d);
            }
        }
    }
    if (painted) d->card_renders++;
    return painted;
}

/* =========================================================================
 * Sony Menu Leaf Callbacks (pinned @ +0x40 for peer leaf+0xa8 discovery!)
 * Exact Sony appFw.so Ver. 2.01 ABI:
 *   - avail()  : inhibit predicate (0 = enabled, 1 = greyed out)
 *   - cond()   : visibility predicate (1 = visible)
 *   - get()    : returns raw row value (row + 0x60 = 0..7)
 *   - set(raw) : stages raw row value (0..7)
 *   - commit(alias): commits alias (603..610), stores last raw, returns 1
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 slate_avail(void) {
    ensure_labels();
    return 0u; /* 0 = AVAILABLE / ENABLED (Sony inhibit convention!) */
}

u32 slate_cond(void) {
    ensure_labels();
    return 1u;
}

u32 slate_get(void) {
    volatile struct slate_data *d = DATA();
    ensure_labels();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= SLATE_NROWS) return st - 1u;
    u32 last = d->last;
    if (last == SLATE_ROW_CLAP_BEEP &&
        __atomic_load_n(&d->card_armed, __ATOMIC_ACQUIRE) == 0u &&
        __atomic_load_n(&d->card_frames, __ATOMIC_ACQUIRE) == 0u) {
        return d->auto_log ? SLATE_ROW_AUTOLOG : SLATE_ROW_OFF;
    }
    if (last == SLATE_ROW_OFF && d->auto_log != 0u) {
        return SLATE_ROW_AUTOLOG;
    }
    return (last < SLATE_NROWS) ? last : SLATE_ROW_OFF;
}

void slate_set(u32 raw_val) {
    volatile struct slate_data *d = DATA();
    ensure_labels();
    if (raw_val < SLATE_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

u32 slate_commit(u32 alias) {
    volatile struct slate_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < SLATE_NROWS; i++) {
        if (SLATE_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= SLATE_NROWS && st >= 1u && st <= SLATE_NROWS) {
        idx = st - 1u;
    }
    if (idx >= SLATE_NROWS) return 0u;
    d->last = idx;
    execute_menu_row(d, idx);
    return 1u;
}
