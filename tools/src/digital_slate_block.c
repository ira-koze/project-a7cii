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
typedef int   (*fsys_mkdir_t)(const char *path);
typedef int   (*fsys_open_t)(const char *path, void **out_hdl, u32 flags);
typedef int   (*fsys_write_t)(void *hdl, const void *buf, int size);
typedef int   (*fsys_close_t)(void *hdl);
typedef int   (*fsys_remove_t)(const char *path);

/* Verified Ver. 2.01 appFw 0x034c7d98 Hardware Speaker Sync Beep IPC (0 NVRAM!) */
struct ipc_beep_in {
    u32 beep_id; /* 5u = BEEP_ID_RECSTART */
    u32 arg1;    /* 1u */
    u8  flag;    /* 1u */
    u8  pad[3];
};
typedef void (*ipc_beep_fn_t)(const struct ipc_beep_in *in, u32 *out_err);

struct slate_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[16]; };

#include "digital_slate_pool.h"
#include "ux_toast_bus.h"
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
    u32 reserved_r2;     /* +0x94: ABI-preserved */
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
};

_Static_assert(__builtin_offsetof(struct slate_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct slate_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct slate_data, inited)       == 0x24u, "peer ABI inited");
_Static_assert(__builtin_offsetof(struct slate_data, roll)         == 0x28u, "peer ABI roll");
_Static_assert(__builtin_offsetof(struct slate_data, scene)        == 0x2cu, "peer ABI scene");
_Static_assert(__builtin_offsetof(struct slate_data, take)         == 0x30u, "peer ABI take");
_Static_assert(__builtin_offsetof(struct slate_data, auto_log)     == 0x34u, "peer ABI auto_log");
_Static_assert(sizeof(struct slate_data) <= 4096u, "slate_data must fit in 4 KB page");

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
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

/* Strict 0-NAND removable-SD-only resolver via Ver. 2.01 Fsys_GetDriveLetter@0x0321b0:
 * Queries ONLY /dev/mmca and /dev/mmcb (returns 0 if unmounted — NEVER falls back to 'A'!). */
static int resolve_sd_drive_letter(void) {
    if (!plt_ready(APPFW_FSYS_GETDRV, APPFW_FSYS_GETDRV_GOT, G_FSYS_GETDRV)) return 0;
    static const char devs[2][10] = { "/dev/mmca", "/dev/mmcb" };
    fsys_getdrv_t fn_gd = APPFW_FN(fsys_getdrv_t, APPFW_FSYS_GETDRV);
    for (u32 i = 0u; i < 2u; i++) {
        int drv = fn_gd(devs[i]);
        if (drv >= 'a' && drv <= 'z') drv -= ('a' - 'A');
        if (drv >= 'A' && drv <= 'Z') return drv;
    }
    return 0;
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
        if (prologue_ok(H.base, APPFW_GETTER_PITCH, G_PITCH, 5u)) {
            i32 pv = *(const volatile i32 *)(H.base + APPFW_PITCH_OFF);
            if (pv >= -1800 && pv <= 1800) out->pitch_x10 = pv;
        }
        if (prologue_ok(H.base, APPFW_GETTER_ROLL, G_ROLL, 5u)) {
            i32 rv = *(const volatile i32 *)(H.base + APPFW_ROLL_OFF);
            if (rv >= -1800 && rv <= 1800) out->roll_x10 = rv;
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

    /* Primary Ver. 2.01 SD path: libInfraFsys.so PrFILE2 (strict 0-NAND /dev/mmca & /dev/mmcb only!) */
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

    /* Primary Ver. 2.01 SD path: libInfraFsys.so PrFILE2 (strict 0-NAND /dev/mmca & /dev/mmcb only!) */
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

    char tbuf[48];
    (void)sl_format_bench_toast(tbuf, mb_s, mbps, &accent);
    slate_emit_toast(tbuf, accent, 3200u);
    return 1;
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
static int  posix_write_sidecar(volatile struct slate_data *d, const struct slate_snapshot *s) {
    return slate_host_write_sidecar(d, s);
}
static int  slate_run_sd_bench(volatile struct slate_data *d) {
    return slate_host_run_sd_bench(d);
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
        if (__atomic_exchange_n(&d->bench_pending, 0u, __ATOMIC_ACQ_REL) != 0u) {
            if (slate_run_sd_bench(d)) {
                d->bench_ok++;
            } else {
                d->bench_fail++;
                slate_emit_toast("SD BENCH * NO SD CARD", UX_ACCENT_WARN, SLATE_TOAST_STD_MS);
            }
            continue;
        }
        /* Dekker exit check: publish STOPPED then re-check pending queues so zero jobs are orphaned! */
        __atomic_store_n(&d->worker_state, SLATE_WORKER_STOPPED, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&d->shutdown, __ATOMIC_SEQ_CST) == 0u &&
            (__atomic_load_n(&d->io_pending, __ATOMIC_SEQ_CST) != 0u ||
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

    __atomic_store_n(&d->worker_state, SLATE_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->io_exits++;
    return (void *)0;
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
    hw_set_cp_widget_hidden(d, 1u); /* Hide Sony CP Shutter/F-stop/ISO widgets cleanly behind board! */
    d->card_flash_frames = SLATE_CARD_FLASH_FRAMES; /* 6 frames (~100 ms) bright white optical flash */
    __atomic_store_n(&d->card_frames, SLATE_CARD_HOLD_FRAMES, __ATOMIC_RELEASE); /* 120 frames (2.0 s @ 60 fps) */
    queue_sidecar_dump(d, &snap);

    char tbuf[48];
    format_rst_toast(tbuf, "", snap.roll, snap.scene, snap.take,
                     b_ok ? " \xC2\xB7 CLAP 2.0S + BEEP" : " \xC2\xB7 CLAP 2.0S");
    slate_emit_toast(tbuf, UX_ACCENT_GOLD, SLATE_TOAST_STD_MS);

    d->take = (d->take < SLATE_MAX_TAKE) ? (d->take + 1u) : 1u;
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
        slate_emit_toast("SLATE \xC2\xB7 OFF", UX_ACCENT_SLATE, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_CLAP_BEEP) {
        if (is_menu_open() != 0u) {
            /* Wave 31 UX Fix: Defer optical clapboard + sync beep until Sony's opaque Menu closes! */
            struct slate_snapshot prev_snap;
            capture_live_telemetry(&prev_snap, d->roll, d->scene, d->take, d->slate_seq + 1u, 0u, 0u);
            copy_snap_to_vol(&d->card_snap, &prev_snap);
            __atomic_store_n(&d->card_armed, 1u, __ATOMIC_RELEASE);
            d->card_armed_cnt++;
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
        } else {
            d->last = SLATE_ROW_AUTOLOG;
        }
        slate_emit_toast(d->auto_log ? "SLATE AUTO-LOG: ON" : "SLATE AUTO-LOG: OFF",
                         d->auto_log ? UX_ACCENT_TEAL : UX_ACCENT_SLATE, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_NEXT_TAKE) {
        d->take = (d->take < SLATE_MAX_TAKE) ? (d->take + 1u) : 1u;
        format_rst_toast(tbuf, "", d->roll, d->scene, d->take, "");
        slate_emit_toast(tbuf, UX_ACCENT_CYAN, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_NEXT_SCENE) {
        d->scene = (d->scene < SLATE_MAX_SCENE) ? (d->scene + 1u) : 1u;
        d->take  = 1u;
        format_rst_toast(tbuf, "", d->roll, d->scene, d->take, "");
        slate_emit_toast(tbuf, UX_ACCENT_CYAN, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_NEXT_ROLL) {
        d->roll  = (d->roll < SLATE_MAX_ROLL) ? (d->roll + 1u) : 1u;
        d->scene = 1u;
        d->take  = 1u;
        format_rst_toast(tbuf, "", d->roll, d->scene, d->take, "");
        slate_emit_toast(tbuf, UX_ACCENT_CYAN, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_DUMP_JSON) {
        u32 seq = d->slate_seq + 1u;
        d->slate_seq = seq;
        struct slate_snapshot snap;
        capture_live_telemetry(&snap, d->roll, d->scene, d->take, seq, 0u, 0u);
        queue_sidecar_dump(d, &snap);
        format_rst_toast(tbuf, "SLATE JSON: ", snap.roll, snap.scene, snap.take, "");
        slate_emit_toast(tbuf, UX_ACCENT_TEAL, SLATE_TOAST_SHORT_MS);
        return;
    }

    if (row == SLATE_ROW_SD_BENCH) {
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
            }
        }
    }

    /* Strictly defer card activation & countdown while Sony's opaque Menu / Dialog is open! */
    if (is_menu_open() != 0u) {
        hw_set_cp_widget_hidden(d, 0u);
        return 0u;
    }

    u32 armed = __atomic_load_n(&d->card_armed, __ATOMIC_ACQUIRE);
    u32 rem   = __atomic_load_n(&d->card_frames, __ATOMIC_ACQUIRE);
    if (!dst_virt) {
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
    u32 painted = sl_render_card_bitmap_ex(dst_virt, bmp_w, bmp_h, rowpx, fmt, &snap, flash,
                                           rem, SLATE_CARD_HOLD_FRAMES);
    if (rem > 0u) {
        __atomic_store_n(&d->card_frames, rem - 1u, __ATOMIC_RELEASE);
        if (rem == 1u) {
            hw_set_cp_widget_hidden(d, 0u); /* Clap complete -> restore Sony CP exposure bar! */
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
__attribute__((section(".text.1avail"), used))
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
