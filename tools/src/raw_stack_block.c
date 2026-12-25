/*
 * raw_stack_block.c — Wave 32 Level 37 Freestanding PIC Block (`raw_stack_c2_v1` v3)
 *                     In-Camera 14-Bit RAW Lab (NEON v3 + 6 Real-Silicon Fixes):
 *                       Row 0..3: Static 4f/8f/16f RAW NR (+6/+9/+12 dB .DNG 1.4, 64-row band I/O)
 *                       Row 4   : Handheld 8f 3x3 Multi-Tile +-64px Align + Adaptive Ghost Rejector
 *                       Row 5   : Lossless 14-Bit Bit-Packed CinemaDNG 1.4 Sequence Recorder
 *                                 (/DCIM/104CDNG/Cxxxx/ + Cxxxx_CDNG.JSON, -12.5% BW, Hi+ Burst,
 *                                  Live PAL 25p / NTSC 23.976p, Live Digital Slate 'SLAT' ReelName!)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53 NEON)
 *
 * Non-Overlapping Ver. 2.01 Resource Allocation (Zero New Menus, Zero Collisions):
 *   - Donor Leaf : 0x05AC0618 (didx=0x043e >= 0x200, grp=1073 < 1425, sid=0x07fd, en9=0->1, nrows=6!)
 *   - Native Rows: ALL 6 exclusive iconless rows 3313..3318 @ 0x05A84E70..0x05A85208
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave!
 *   - OffBitmap  : Peer HUD render hook at hdr.e_hook (+0x34), y = 54..66, fmt 1 & 2 Porter-Duff UNDER
 *   - Toast Bus  : UXMB v1 (UX_SRC_RAWNR = 25u, Cinema Lab Group 2 Tools Item #14)
 *   - Peer Sync  : Digital Slate 'SLAT' (0x05AE6598) + Session Snapshot 'CSNP' (0x05A9EA48) ABI
 *   - Safety     : 100% RAM+SD Only, 0 NAND, 0 NVRAM, 0 paid licenses, 0 FP, 0 libc heap
 *                  (< 4 MB anon mmap unmapped -> mmap_live==0!), 0 ADRP, 0 LSE, <= 65,520 B
 */
#include "raw_stack_core.h"

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);

/* Verified Ver. 2.01 Cetus IPC structs (0 NVRAM!) */
struct rs_ipc_40ce_in { u32 seq_hdr, shutter_type, silent_mode, silent_sub; };
struct rs_ipc_4038_in { u32 seq_hdr, trig_type, arg8; };
struct rs_ipc_4039_in { u32 seq_hdr, trig_type, arg8; };

typedef void (*rs_ipc_40ce_fn_t)(const struct rs_ipc_40ce_in *in, u32 *out_err);
typedef void (*rs_ipc_4038_fn_t)(const struct rs_ipc_4038_in *in, u32 *out_err);
typedef void (*rs_ipc_4039_fn_t)(const struct rs_ipc_4039_in *in, u32 *out_err);

struct rs_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#include "raw_stack_pool.h"
#include "ux_toast_bus.h"

/* Include pure-integer ARM64 NEON v3 stacker, ghost rejector, pack14, SR2 parser, HUD & guards */
#include "raw_stack_neon.c"

#define RAWNR_MAGIC           0x4E574152u /* 'RAWN' */
#define RAWNR_VERSION         1u          /* ABI-compatible header v1 with 6 rows */

#define RS_WORKER_STOPPED     0u
#define RS_WORKER_STARTING    1u
#define RS_WORKER_RUNNING     2u
#define RS_TICK_MS            50u

/* Exact Linux AArch64 ABI syscall numbers & fcntl.h flags (Bug 1 Fix: O_DIRECTORY = 0x4000!) */
#define RS_AT_FDCWD           (-100L)
#define RS_NR_MKDIRAT         34L
#define RS_NR_UNLINKAT        35L
#define RS_NR_RENAMEAT        38L
#define RS_NR_OPENAT          56L
#define RS_NR_CLOSE           57L
#define RS_NR_GETDENTS64      61L
#define RS_NR_LSEEK           62L
#define RS_NR_WRITE           64L
#define RS_NR_PREAD64         67L
#define RS_NR_PWRITE64        68L
#define RS_NR_FSYNC           82L
#define RS_NR_NANOSLEEP       101L
#define RS_NR_MUNMAP          215L
#define RS_NR_MMAP            222L

#define RS_O_RDONLY           0x0000L
#define RS_O_WRONLY           0x0001L
#define RS_O_RDWR             0x0002L
#define RS_O_CREAT            0x0040L
#define RS_O_TRUNC            0x0200L
#define RS_O_DIRECTORY        0x4000L /* AArch64 O_DIRECTORY = 0x4000 (0x10000 is O_DIRECT!) */
#define RS_O_WR_NEW           (RS_O_WRONLY | RS_O_CREAT | RS_O_TRUNC) /* 0x241 */

#define RS_APPFW_SPAN         0x098A2000ULL

struct rs_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08 */
    u64 data;           /* +0x10 */
    u32 e_avail;        /* +0x18: 0x40 */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: rawnr_worker_main */
    u32 e_hook;         /* +0x34: rawnr_render_offbitmap */
    u32 pad[2];         /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct rs_hdr) == 0x40u, "rs_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct rs_hdr, e_hook)   == 0x34u, "hdr.e_hook");

/* 32 KB anonymous RW volatile state region (H.data) — preserves ALL CSNP/L36 ABI offsets! */
struct rs_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;            /* +0x18 (dw[6]) */
    u32 shutdown;       /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;   /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 inited;         /* +0x24 (dw[9]) */
    u32 active_mode;    /* +0x28 (dw[10]): RS_MODE_* */
    u32 pending_mode;   /* +0x2c (dw[11]): requested job mode */
    u32 cancel_req;     /* +0x30 (dw[12]): abort & restore flag */
    u32 stacks_done;    /* +0x34 (dw[13]) */
    u32 stacks_abort;   /* +0x38 (dw[14]) */
    u32 menu_aborts;    /* +0x3c (dw[15]) */
    u32 comp_skipped;   /* +0x40 (dw[16]): compressed ARWs cleanly skipped */
    u32 align_runs;     /* +0x44 (dw[17]) */
    u32 hud_renders;    /* +0x48 (dw[18]) */
    u32 mmap_live;      /* +0x4c (dw[19]): active anonymous mmap scratch count (0 when idle!) */

    /* 0x50..0x7f: CSNP-preserved sequence counters & v3 telemetry (dw[20..31]) */
    u32 out_seq;        /* +0x50 (dw[20]): Monotonic RAWNxxxx.DNG counter (CSNP reserved_tail[0]) */
    u32 cdng_clip_seq;  /* +0x54 (dw[21]): Monotonic 104CDNG/Cxxxx counter (CSNP reserved_tail[1]) */
    u32 cdng_clips_done;/* +0x58 (dw[22]): Completed CinemaDNG 1.4 sequences */
    u32 cdng_frames_ok; /* +0x5c (dw[23]): Total lossless 14-bit CinemaDNG frames written */
    u32 v3_flags;       /* +0x60 (dw[24]): RS_V3_FLAG_* (CSNP reserved_tail[2]) */
    u32 seq_scanned;    /* +0x64 (dw[25]): 1 once reboot-safe SD directory scan ran */
    u32 flush_polls;    /* +0x68 (dw[26]): Total SD flush stability poll ticks */
    u32 sr2_wb_hits;    /* +0x6c (dw[27]): ARWs with Sony SR2SubIFD WB (0x7313) extracted */
    u32 slate_sync_hits;/* +0x70 (dw[28]): CinemaDNG clips synced with live Digital Slate 'SLAT' */
    u32 pack14_frames;  /* +0x74 (dw[29]): Lossless 14-bit bit-packed DNG frames written */
    u32 worker_spawns;  /* +0x78 (dw[30]) */
    u32 worker_exits;   /* +0x7c (dw[31]) */
    u32 last_out_bytes;
    u32 ipc_40ce_calls;
    u32 ipc_4038_calls;
    u32 ipc_4039_calls;

    struct rs_saved_hw      saved;
    struct rs_capture_guard guard;
    struct rs_hud_snap      hud;
    struct rs_flush_poll    flush;

    u64 libobj_base;
    u64 rec[2u * RS_NLABELS];

    /* Read-only DCIM scan buffer, path scratch & parsed ARW table (kept off pthread stack!) */
    u8                 dirent_buf[4096u];
    char               last_out_path[128u];
    char               scan_paths[RS_CDNG_MAX_FRAMES][128u];
    struct rs_arw_info arw_infos[RS_MAX_FRAMES];
    struct rs_shift    shifts[RS_MAX_FRAMES];
    u8                 dng_hdr[RS_DNG_HDR_MAX_BYTES];
    char               cdng_json[RS_CDNG_SIDECAR_CAP];
    char               baseline_arw[128u];
    char               scan_dirs[16u][32u];
};

_Static_assert(__builtin_offsetof(struct rs_data, shutdown)        == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct rs_data, worker_state)    == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct rs_data, cancel_req)      == 0x30u, "dw[12] cancel_req");
_Static_assert(__builtin_offsetof(struct rs_data, mmap_live)       == 0x4cu, "dw[19] mmap_live");
_Static_assert(__builtin_offsetof(struct rs_data, out_seq)         == RS_DATA_OFF_OUT_SEQ,  "CSNP out_seq @ +0x50");
_Static_assert(__builtin_offsetof(struct rs_data, cdng_clip_seq)   == RS_DATA_OFF_CDNG_SEQ, "CSNP cdng_seq @ +0x54");
_Static_assert(__builtin_offsetof(struct rs_data, cdng_clips_done) == 0x58u, "dw[22] cdng_clips_done");
_Static_assert(__builtin_offsetof(struct rs_data, cdng_frames_ok)  == 0x5cu, "dw[23] cdng_frames_ok");
_Static_assert(__builtin_offsetof(struct rs_data, v3_flags)        == RS_DATA_OFF_V3_FLAGS, "CSNP v3_flags @ +0x60");
_Static_assert(sizeof(struct rs_data) <= 32768u, "rs_data must fit in 32 KB mapping");

__attribute__((section(".text.0hdr"), used))
static const volatile struct rs_hdr H = {
    RAWNR_MAGIC, RAWNR_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, RS_NROWS, 0u, 0u, { 0u, 0u }
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct rs_data *)H.data)

/* Raw AArch64 Linux syscalls (0 libc dependency) */
static inline i64 rs_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void rs_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)rs_sc(RS_NR_NANOSLEEP, (i64)&ts, 0, 0, 0, 0, 0);
}

static void *rs_anon_mmap(volatile struct rs_data *d, u64 bytes) {
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    i64 p = rs_sc(RS_NR_MMAP, 0, (i64)sz, 3 /* PROT_RW */, 0x22 /* PRIV|ANON */, -1, 0);
    if (p < 0 || (u64)p < 0x10000ULL) return (void *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    return (void *)p;
}

static void rs_anon_munmap(volatile struct rs_data *d, void *p, u64 bytes) {
    if (!p) return;
    u64 sz = (bytes + 4095ULL) & ~4095ULL;
    (void)rs_sc(RS_NR_MUNMAP, (i64)p, (i64)sz, 0, 0, 0, 0);
    if (d->mmap_live > 0u) __atomic_sub_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
}

static int rs_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

static int rs_cetus_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

static int rs_is_outside_appfw(u64 ptr) {
    if (ptr < 0x10000ULL || H.base < 0x10000ULL) return 0;
    if (ptr >= H.base && ptr < H.base + RS_APPFW_SPAN) return 0;
    return 1;
}

/* Lock-free Ver. 2.01 ScreenManager active screen ID reader (Menu-Safe Guard!) */
static u32 rs_read_active_screen_id(void) {
    if (H.base < 0x10000ULL) return 0x4B7u;
    if (!rs_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !rs_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return rs_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

/* =========================================================================
 * Live Ver. 2.01 RAM Getters, Cross-Module Peer Readers ('SLAT' & 'CSNP'),
 * and Silent E-Shutter / Continuous Hi+ S2 Hold Cetus IPC (0 NVRAM!)
 * ========================================================================= */
static i32 rs_read_temp_c(void) {
    if (!rs_prologue_ok(H.base, APPFW_GETTER_TEMP, G_TEMP, 5u)) return 30;
    i32 t = *(const volatile i32 *)(H.base + APPFW_TEMP_OFF);
    return (t >= -20 && t <= 120) ? t : 30;
}

static u32 rs_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!rs_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

/* Bug 6 Fix: Live Ver. 2.01 PRM_setting_ntsc_pal_selector reader (0 = NTSC 23.976p, 1 = PAL 25p) */
static u32 rs_read_is_pal(void) {
    u32 v = rs_read_u32_getter(APPFW_GETTER_NTSC_PAL, G_NTSC_PAL, APPFW_NTSC_PAL_OFF, 0u);
    return (v == 1u) ? 1u : 0u;
}

/* Bug 6 Fix: Lock-free live Digital Slate 'SLAT' (0x05AE6598) Roll/Scene/Take reader (0 PII!) */
static void rs_read_slate_peer(struct rs_slate_info *out) {
    rs_zero(out, (u32)sizeof(*out));
    if (H.base < 0x10000ULL) return;
    u64 fn_avail = *(const volatile u64 *)(H.base + RS_SLATE_LEAF_VA + 0xA8ULL);
    if (!rs_is_outside_appfw(fn_avail) || (fn_avail & 0xFFFULL) != 0x40ULL) return;
    u64 blk = fn_avail - 0x40ULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != RS_SLATE_MAGIC || h64[1] != H.base) return;
    u64 dp = h64[2];
    if (dp < 0x10000ULL || (dp & 0xFFFULL) != 0ULL) return;

    u32 inited = __atomic_load_n((const volatile u32 *)(dp + RS_SLATE_OFF_INITED), __ATOMIC_ACQUIRE);
    if (inited != 0u) {
        u32 r  = *(const volatile u32 *)(dp + RS_SLATE_OFF_ROLL);
        u32 sc = *(const volatile u32 *)(dp + RS_SLATE_OFF_SCENE);
        u32 tk = *(const volatile u32 *)(dp + RS_SLATE_OFF_TAKE);
        out->roll  = (r  >= 1u && r  <= RS_SLATE_MAX_ROLL)  ? r  : 1u;
        out->scene = (sc >= 1u && sc <= RS_SLATE_MAX_SCENE) ? sc : 1u;
        out->take  = (tk >= 1u && tk <= RS_SLATE_MAX_TAKE)  ? tk : 1u;
    } else {
        out->roll = 1u; out->scene = 1u; out->take = 1u;
    }
    out->present = 1u;
}

/* Bug 6 Fix: Optional lock-free monotonic sync from Session Snapshot 'CSNP' (0x05A9EA48) if loaded */
static void rs_sync_from_csnp_peer(volatile struct rs_data *d) {
    if (H.base < 0x10000ULL) return;
    u64 fn_avail = *(const volatile u64 *)(H.base + RS_CSNP_LEAF_VA + 0xA8ULL);
    if (!rs_is_outside_appfw(fn_avail) || (fn_avail & 0xFFFULL) != 0x40ULL) return;
    u64 blk = fn_avail - 0x40ULL;
    const volatile u32 *h32 = (const volatile u32 *)blk;
    const volatile u64 *h64 = (const volatile u64 *)blk;
    if (h32[0] != RS_CSNP_MAGIC || h64[1] != H.base) return;
    /* CSNP peer reads/writes our +0x50/+0x54/+0x60 directly when idle (worker_state == 0).
     * Nothing further to mutate here — preserve monotonic values safely! */
    (void)d;
}

static int rs_ipc_shutter_type(volatile struct rs_data *d, u32 stype) {
    if (!rs_cetus_ready() || !rs_prologue_ok(H.base, APPFW_PID_40CE, G_PID_40CE, 3u)) return 0;
    struct rs_ipc_40ce_in in = { 0u, (stype <= 2u) ? stype : 0u, 0u, 0u };
    u32 err = 1u;
    APPFW_FN(rs_ipc_40ce_fn_t, APPFW_PID_40CE)(&in, &err);
    d->ipc_40ce_calls++;
    return (err == 0u);
}

static int rs_ipc_s2_press(volatile struct rs_data *d) {
    if (!rs_cetus_ready() || !rs_prologue_ok(H.base, APPFW_PID_4038, G_PID_4038, 3u)) return 0;
    struct rs_ipc_4038_in i38 = { 0u, 0u, 0u };
    u32 e1 = 1u;
    APPFW_FN(rs_ipc_4038_fn_t, APPFW_PID_4038)(&i38, &e1);
    d->ipc_4038_calls++;
    return (e1 == 0u);
}

static int rs_ipc_s2_release(volatile struct rs_data *d) {
    if (!rs_cetus_ready() || !rs_prologue_ok(H.base, APPFW_PID_4039, G_PID_4039, 3u)) return 0;
    struct rs_ipc_4039_in i39 = { 0u, 0u, 0u };
    u32 e2 = 1u;
    APPFW_FN(rs_ipc_4039_fn_t, APPFW_PID_4039)(&i39, &e2);
    d->ipc_4039_calls++;
    return (e2 == 0u);
}

/* Bug 5 Fix: Continuous Hi+ E-Shutter S2 hold burst (~10 fps, 3x faster than v2 single-shot loop!),
 * with automatic fallback re-trigger if Drive Mode is Single-Shot & guaranteed S2 release on ANY exit! */
static u32 rs_capture_burst_v3(volatile struct rs_data *d, u32 n_frames, int *menu_cancelled_out) {
    u32 cap_ok = 0u;
    int menu_cancelled = 0;
    u32 hi_plus = ((d->v3_flags & RS_V3_FLAG_HI_PLUS_BURST) != 0u && n_frames > 1u) ? 1u : 0u;

    if (hi_plus) {
        /* Guard check before asserting continuous S2 */
        u32 sid0 = rs_read_active_screen_id();
        u32 chk0 = rs_guard_check_before_shot((struct rs_capture_guard *)&d->guard, sid0,
                                              (d->cancel_req || d->shutdown) ? 1u : 0u);
        if (chk0 != RS_GUARD_READY) {
            if (chk0 == RS_GUARD_ABORT_MENU) { menu_cancelled = 1; d->menu_aborts++; d->hud.last_err = RS_ERR_MENU_ABORT; }
            if (menu_cancelled_out) *menu_cancelled_out = menu_cancelled;
            return 0u;
        }
        i32 tc0 = rs_read_temp_c();
        d->hud.temp_c = tc0;
        if (tc0 >= RS_TEMP_ABORT_C) {
            d->hud.last_err = RS_ERR_THERMAL_ABORT;
            if (menu_cancelled_out) *menu_cancelled_out = 0;
            return 0u;
        }

        int s2_held = rs_ipc_s2_press(d);
        if (s2_held) {
            cap_ok = 1u;
            d->hud.done_frames = 1u;
            u32 idle_ticks = 0u;
            u32 sub_ticks  = 0u;
            /* Hold S2 continuously at ~10 fps (100 ms/frame = 4 x 25 ms ticks) while monitoring
             * Menu screen, Thermal ceiling, Cancel, and STILL_STAT! */
            while (cap_ok < n_frames) {
                rs_sleep_ms(25u);
                sub_ticks++;

                u32 sid = rs_read_active_screen_id();
                if (!rs_is_shooting_screen(sid)) {
                    menu_cancelled = 1;
                    d->menu_aborts++;
                    d->hud.last_err = RS_ERR_MENU_ABORT;
                    break;
                }
                if (d->cancel_req || d->shutdown) break;

                i32 tc = rs_read_temp_c();
                d->hud.temp_c = tc;
                if (tc >= RS_TEMP_ABORT_C) {
                    d->hud.last_err = RS_ERR_THERMAL_ABORT;
                    break;
                }

                u32 st = rs_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
                if (st == 0u) idle_ticks++;
                else idle_ticks = 0u;

                /* If camera is in Single-Shot drive mode (still_stat stays 0 for 150 ms after frame 1),
                 * smoothly release S2 and switch to rapid single-shot re-trigger for remaining frames! */
                if (idle_ticks >= 6u) {
                    (void)rs_ipc_s2_release(d);
                    s2_held = 0;
                    break;
                }
                if (sub_ticks >= 4u) { /* ~100 ms Hi+ E-Shutter cadence */
                    sub_ticks = 0u;
                    cap_ok++;
                    d->hud.done_frames = cap_ok;
                }
            }
            /* Guaranteed S2 release on ANY completion / abort / cancel / thermal exit */
            if (s2_held) {
                (void)rs_ipc_s2_release(d);
            }
        }
    }

    /* Rapid single-shot pulse loop for Single-Shot drive mode fallback or when hi_plus == 0 */
    while (cap_ok < n_frames && !menu_cancelled && !d->cancel_req && !d->shutdown && d->hud.last_err == RS_OK) {
        u32 sid = rs_read_active_screen_id();
        u32 chk = rs_guard_check_before_shot((struct rs_capture_guard *)&d->guard, sid,
                                             (d->cancel_req || d->shutdown) ? 1u : 0u);
        if (chk != RS_GUARD_READY) {
            if (chk == RS_GUARD_ABORT_MENU) { menu_cancelled = 1; d->menu_aborts++; d->hud.last_err = RS_ERR_MENU_ABORT; }
            break;
        }
        i32 tc = rs_read_temp_c();
        d->hud.temp_c = tc;
        if (tc >= RS_TEMP_ABORT_C) { d->hud.last_err = RS_ERR_THERMAL_ABORT; break; }

        int ok1 = rs_ipc_s2_press(d);
        rs_sleep_ms(40u);
        int ok2 = rs_ipc_s2_release(d);
        for (u32 w = 0u; w < 30u; w++) {
            if (d->cancel_req || d->shutdown) break;
            u32 st = rs_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
            if (st == 0u && w >= 2u) break;
            rs_sleep_ms(30u);
        }
        if (ok1 && ok2) cap_ok++;
        else break;
        d->hud.done_frames = cap_ok;
    }

    if (menu_cancelled_out) *menu_cancelled_out = menu_cancelled;
    return cap_ok;
}

static void rs_save_stock_hw(volatile struct rs_data *d) {
    if (d->saved.valid) return;
    d->saved.orig_shutter_type = rs_read_u32_getter(APPFW_GETTER_SHUT_TYPE, G_SHUT_TYPE, APPFW_SHUT_TYPE_OFF, 0u);
    d->saved.valid = 1u;
}

static void rs_restore_stock_hw(volatile struct rs_data *d) {
    if (!d->saved.valid) return;
    (void)rs_ipc_shutter_type(d, d->saved.orig_shutter_type);
    d->saved.valid = 0u;
}

static void rs_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_RAWNR, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    }
}

/* =========================================================================
 * AArch64 POSIX SD I/O (O_DIRECTORY=0x4000, /mnt/sd/DCIM first, Reboot-Safe
 * Sequence Scanner, SD Flush Stability Barrier & Atomic *.TMP -> renameat!)
 * ========================================================================= */
struct rs_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[1];
};

static u32 rs_strlen(const char *s) {
    u32 n = 0u;
    while (s[n]) n++;
    return n;
}

static int rs_str_cmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (int)(u8)*a - (int)(u8)*b;
}

static u32 rs_fnv1a_str(const char *s) {
    u32 h = 2166136261u;
    for (; *s; s++) {
        h ^= (u32)(u8)(*s);
        h *= 16777619u;
    }
    return h;
}

static int rs_is_arw_name(const char *nm) {
    u32 n = rs_strlen(nm);
    if (n < 5u) return 0;
    char a = nm[n - 4u], b = nm[n - 3u], c = nm[n - 2u], d = nm[n - 1u];
    return (a == '.') && ((b == 'A' || b == 'a') && (c == 'R' || c == 'r') && (d == 'W' || d == 'w'));
}

static void rs_join_path(char *dst, u32 cap, const char *a, const char *b) {
    u32 p = 0u;
    for (u32 i = 0u; a[i] && p + 2u < cap; i++) dst[p++] = a[i];
    if (p > 0u && dst[p - 1u] != '/' && p + 2u < cap) dst[p++] = '/';
    for (u32 i = 0u; b[i] && p + 1u < cap; i++) dst[p++] = b[i];
    dst[p] = '\0';
}

static void rs_fmt_digits(char *dst, u32 val, u32 width) {
    for (u32 k = width; k > 0u; k--) {
        dst[k - 1u] = (char)('0' + (val % 10u));
        val /= 10u;
    }
}

static void rs_fsync_dir(const char *dir_path) {
    if (!dir_path) return;
    i64 dfd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)dir_path, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
    if (dfd >= 0) {
        (void)rs_sc(RS_NR_FSYNC, dfd, 0, 0, 0, 0, 0);
        (void)rs_sc(RS_NR_CLOSE, dfd, 0, 0, 0, 0, 0);
    }
}

/* Bug 1 Fix: Probe /mnt/sd/DCIM first, then /mnt/sd0/DCIM, then /mnt/sd1/DCIM using AArch64 O_DIRECTORY=0x4000! */
static const char *rs_find_dcim_root(void) {
    static const char cands[3][16] = {
        "/mnt/sd/DCIM",
        "/mnt/sd0/DCIM",
        "/mnt/sd1/DCIM",
    };
    for (u32 i = 0u; i < 3u; i++) {
        i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)cands[i], RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
        if (fd >= 0) {
            (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
            return cands[i];
        }
    }
    return (const char *)0;
}

/* Bug 4 Fix: Scan existing /DCIM/103RAWN/ & /DCIM/104CDNG/ on init so sequences NEVER clobber after reboot! */
static void rs_init_seq_from_sd(volatile struct rs_data *d, const char *dcim_root) {
    if (!dcim_root || d->seq_scanned != 0u) return;
    rs_sync_from_csnp_peer(d);

    char dir_p[96];
    /* 1. Scan /DCIM/103RAWN/ for max RAWNxxxx.DNG */
    rs_join_path(dir_p, sizeof(dir_p), dcim_root, RS_OUT_DIR_NAME);
    i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)dir_p, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
    if (fd >= 0) {
        u32 max_seq = d->out_seq;
        for (;;) {
            i64 nr = rs_sc(RS_NR_GETDENTS64, fd, (i64)d->dirent_buf, 4096, 0, 0, 0);
            if (nr <= 0) break;
            i64 pos = 0;
            while (pos < nr) {
                const struct rs_linux_dirent64 *de = (const struct rs_linux_dirent64 *)((const u8 *)d->dirent_buf + pos);
                u32 v = 0u;
                if (rs_parse_rawn_seq(de->d_name, &v) && v > max_seq) max_seq = v;
                if (de->d_reclen == 0u) break;
                pos += de->d_reclen;
            }
        }
        (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
        d->out_seq = max_seq;
    }

    /* 2. Scan /DCIM/104CDNG/ for max Cxxxx */
    rs_join_path(dir_p, sizeof(dir_p), dcim_root, RS_CDNG_DIR_NAME);
    fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)dir_p, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
    if (fd >= 0) {
        u32 max_c = d->cdng_clip_seq;
        for (;;) {
            i64 nr = rs_sc(RS_NR_GETDENTS64, fd, (i64)d->dirent_buf, 4096, 0, 0, 0);
            if (nr <= 0) break;
            i64 pos = 0;
            while (pos < nr) {
                const struct rs_linux_dirent64 *de = (const struct rs_linux_dirent64 *)((const u8 *)d->dirent_buf + pos);
                u32 v = 0u;
                if (rs_parse_cdng_seq(de->d_name, &v) && v > max_c) max_c = v;
                if (de->d_reclen == 0u) break;
                pos += de->d_reclen;
            }
        }
        (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
        d->cdng_clip_seq = max_c;
    }
    d->seq_scanned = 1u;
}

/* Scan newest max_n .ARW files strictly newer than after_path (if non-empty).
 * Excludes 101CLEAN/102MOTN/103RAWN/104CDNG/105UHDR and iterates candidate DCIM folders
 * descending until a folder with matching .ARW files is found (read-only!). */
static u32 rs_scan_latest_dcim_arws(volatile struct rs_data *d, const char *dcim_root,
                                    u32 max_n, const char *after_path) {
    if (!dcim_root || max_n == 0u) return 0u;
    if (max_n > RS_CDNG_MAX_FRAMES) max_n = RS_CDNG_MAX_FRAMES;

    i64 dfd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)dcim_root, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
    if (dfd < 0) return 0u;
    u32 n_dirs = 0u;
    for (;;) {
        i64 nr = rs_sc(RS_NR_GETDENTS64, dfd, (i64)d->dirent_buf, 4096, 0, 0, 0);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct rs_linux_dirent64 *de = (const struct rs_linux_dirent64 *)((const u8 *)d->dirent_buf + pos);
            const char *nm = de->d_name;
            if (!rs_is_excluded_dcim_dir(nm)) {
                char cand[32];
                u32 k = 0u;
                while (nm[k] && k < 31u) { cand[k] = nm[k]; k++; }
                cand[k] = '\0';
                if (n_dirs < 16u) {
                    rs_copy((void *)d->scan_dirs[n_dirs], cand, 32u);
                    n_dirs++;
                } else {
                    u32 min_i = 0u;
                    for (u32 i = 1u; i < 16u; i++) {
                        if (rs_str_cmp((const char *)d->scan_dirs[i], (const char *)d->scan_dirs[min_i]) < 0) min_i = i;
                    }
                    if (rs_str_cmp(cand, (const char *)d->scan_dirs[min_i]) > 0) {
                        rs_copy((void *)d->scan_dirs[min_i], cand, 32u);
                    }
                }
            }
            if (de->d_reclen == 0u) break;
            pos += de->d_reclen;
        }
    }
    (void)rs_sc(RS_NR_CLOSE, dfd, 0, 0, 0, 0, 0);
    if (n_dirs == 0u) return 0u;

    /* Sort candidate DCIM subfolders descending (newest folder checked first!) */
    for (u32 i = 1u; i < n_dirs; i++) {
        char key[32];
        rs_copy(key, (const void *)d->scan_dirs[i], 32u);
        u32 j = i;
        while (j > 0u && rs_str_cmp((const char *)d->scan_dirs[j - 1u], key) < 0) {
            rs_copy((void *)d->scan_dirs[j], (const void *)d->scan_dirs[j - 1u], 32u);
            j--;
        }
        rs_copy((void *)d->scan_dirs[j], key, 32u);
    }

    u32 cnt = 0u;
    for (u32 di = 0u; di < n_dirs && cnt == 0u; di++) {
        char sub_path[96];
        rs_join_path(sub_path, 96u, dcim_root, (const char *)d->scan_dirs[di]);
        i64 sfd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)sub_path, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
        if (sfd < 0) continue;

        for (;;) {
            i64 nr = rs_sc(RS_NR_GETDENTS64, sfd, (i64)d->dirent_buf, 4096, 0, 0, 0);
            if (nr <= 0) break;
            i64 pos = 0;
            while (pos < nr) {
                const struct rs_linux_dirent64 *de = (const struct rs_linux_dirent64 *)((const u8 *)d->dirent_buf + pos);
                if (rs_is_arw_name(de->d_name)) {
                    char full[128];
                    rs_join_path(full, 128u, sub_path, de->d_name);
                    if (rs_arw_path_is_newer(full, after_path)) {
                        if (cnt < max_n) {
                            rs_copy((void *)d->scan_paths[cnt], full, 128u);
                            cnt++;
                        } else {
                            u32 min_i = 0u;
                            for (u32 i = 1u; i < cnt; i++) {
                                if (rs_str_cmp((const char *)d->scan_paths[i], (const char *)d->scan_paths[min_i]) < 0) min_i = i;
                            }
                            if (rs_str_cmp(full, (const char *)d->scan_paths[min_i]) > 0) {
                                rs_copy((void *)d->scan_paths[min_i], full, 128u);
                            }
                        }
                    }
                }
                if (de->d_reclen == 0u) break;
                pos += de->d_reclen;
            }
        }
        (void)rs_sc(RS_NR_CLOSE, sfd, 0, 0, 0, 0, 0);
    }

    for (u32 i = 1u; i < cnt; i++) {
        char key[128];
        rs_copy(key, (const void *)d->scan_paths[i], 128u);
        u32 j = i;
        while (j > 0u && rs_str_cmp((const char *)d->scan_paths[j - 1u], key) > 0) {
            rs_copy((void *)d->scan_paths[j], (const void *)d->scan_paths[j - 1u], 128u);
            j--;
        }
        rs_copy((void *)d->scan_paths[j], key, 128u);
    }
    return cnt;
}

/* Bug 3 + Round-2 Fix: Async SD burst-completion stability poll strictly accepting ONLY newly
 * captured ARW files newer than after_path (never pre-existing SD files!), waiting until
 * STILL_STAT==0, expected new ARW count appears, and sizes stop growing for 200 ms! */
static u32 rs_wait_sd_burst_flush(volatile struct rs_data *d, const char *dcim_root,
                                  u32 expected_n, const char *after_path) {
    if (!dcim_root || expected_n == 0u) return 0u;
    d->hud.phase = RS_PHASE_FLUSHING_SD;
    rs_toast("RAW Lab: Flushing SD...", UX_PRIO_INFO, UX_ACCENT_GOLD, 1800u);

    rs_flush_poll_init((struct rs_flush_poll *)&d->flush, expected_n);
    u32 found = 0u;
    u32 zero_idle = 0u;
    for (;;) {
        found = rs_scan_latest_dcim_arws(d, dcim_root, expected_n, after_path);
        u64 size_sum = 0ULL;
        u32 ready_cnt = 0u;
        for (u32 i = 0u; i < found; i++) {
            i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)d->scan_paths[i], RS_O_RDONLY, 0, 0, 0);
            if (fd >= 0) {
                i64 fsz = rs_sc(RS_NR_LSEEK, fd, 0, 2 /* SEEK_END */, 0, 0, 0);
                (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
                if (fsz >= 65536) {
                    size_sum += (u64)fsz;
                    ready_cnt++;
                }
            }
        }
        u32 newest_h = (found > 0u) ? rs_fnv1a_str((const char *)d->scan_paths[found - 1u]) : 0u;
        u32 st = rs_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
        u32 fstate = rs_flush_poll_step((struct rs_flush_poll *)&d->flush, st, ready_cnt, size_sum,
                                        newest_h, (d->cancel_req || d->shutdown) ? 1u : 0u);
        d->flush_polls++;
        d->hud.done_frames = ready_cnt;
        if (fstate == RS_FLUSH_READY) return found;
        if (fstate == RS_FLUSH_CANCELLED) return 0u;
        if (fstate == RS_FLUSH_TIMEOUT) return found; /* Graceful partial proceed if >= 1 stable */
        /* Fast exit (5 s) if camera is completely idle and ZERO new ARW files appeared (e.g. JPEG-only) */
        if (st == 0u && ready_cnt == 0u) {
            zero_idle++;
            if (zero_idle >= 100u) return 0u;
        } else {
            zero_idle = 0u;
        }
        rs_sleep_ms(RS_TICK_MS);
    }
}

static int rs_pread_exact(int fd, void *buf, u64 len, u64 off) {
    u8 *p = (u8 *)buf;
    u64 done = 0ULL;
    while (done < len) {
        i64 r = rs_sc(RS_NR_PREAD64, fd, (i64)(p + done), (i64)(len - done), (i64)(off + done), 0, 0);
        if (r <= 0) return 0;
        done += (u64)r;
    }
    return 1;
}

static int rs_write_exact(int fd, const void *buf, u64 len) {
    const u8 *p = (const u8 *)buf;
    u64 done = 0ULL;
    while (done < len) {
        i64 w = rs_sc(RS_NR_WRITE, fd, (i64)(p + done), (i64)(len - done), 0, 0, 0);
        if (w <= 0) return 0;
        done += (u64)w;
    }
    return 1;
}

/* Read one full 64-row band (with Bayer-safe top/bottom clamping for dy != 0) in ONE single pread64! */
static int rs_pread_band_shifted(int fd, u32 strip_offset, u32 ref_w, u32 ref_h,
                                 u32 y0, u32 bh, i32 dy, u16 *dst_band) {
    dy &= ~1;
    u64 row_bytes = (u64)ref_w * 2ULL;
    i32 sy0 = (i32)y0 + dy;
    i32 sy1 = sy0 + (i32)bh; /* exclusive */

    /* Fast path (99%+ of bands): completely in-bounds -> ONE contiguous pread64 (64x fewer syscalls!) */
    if (sy0 >= 0 && sy1 <= (i32)ref_h) {
        return rs_pread_exact(fd, dst_band, (u64)bh * row_bytes, (u64)strip_offset + (u64)(u32)sy0 * row_bytes);
    }

    /* Boundary band: single pread64 of overlapping in-bounds slice + Bayer-parity row edge replicate */
    i32 r_lo = (sy0 < 0) ? 0 : sy0;
    i32 r_hi = (sy1 > (i32)ref_h) ? (i32)ref_h : sy1;
    if (r_hi > r_lo) {
        u32 dst_r = (u32)(r_lo - sy0);
        u32 n_rows = (u32)(r_hi - r_lo);
        if (!rs_pread_exact(fd, dst_band + (u64)dst_r * (u64)ref_w, (u64)n_rows * row_bytes,
                            (u64)strip_offset + (u64)(u32)r_lo * row_bytes)) {
            return 0;
        }
    }
    /* Replicate clamped rows from row 0..1 (top) or ref_h-2..ref_h-1 (bottom) preserving Bayer parity */
    for (u32 r = 0u; r < bh; r++) {
        i32 sy = sy0 + (i32)r;
        if (sy < 0) {
            u32 src_row = (y0 + r) & 1u;
            if (!rs_pread_exact(fd, dst_band + (u64)r * (u64)ref_w, row_bytes,
                                (u64)strip_offset + (u64)src_row * row_bytes)) return 0;
        } else if (sy >= (i32)ref_h) {
            u32 src_row = (ref_h - 2u) + ((y0 + r) & 1u);
            if (!rs_pread_exact(fd, dst_band + (u64)r * (u64)ref_w, row_bytes,
                                (u64)strip_offset + (u64)src_row * row_bytes)) return 0;
        }
    }
    return 1;
}

/* Extract one 2x2 superpixel tile from an open ARW fd using fast band pread64 (<= 4 syscalls/tile!) */
static int rs_pread_superpixel_tile(int fd, u32 strip_offset, u32 ref_w,
                                    u32 x0_even, u32 y0_even, u32 pw, u32 ph,
                                    u16 *band_tmp, u32 band_rows, u16 *out_tile) {
    u64 row_bytes = (u64)ref_w * 2ULL;
    u32 chunk_super = band_rows >> 1;
    if (chunk_super < 1u) chunk_super = 1u;
    for (u32 v0 = 0u; v0 < ph; v0 += chunk_super) {
        u32 vh = (v0 + chunk_super <= ph) ? chunk_super : (ph - v0);
        u64 roff = (u64)strip_offset + (u64)(y0_even + v0 * 2u) * row_bytes;
        if (!rs_pread_exact(fd, band_tmp, (u64)(vh * 2u) * row_bytes, roff)) return 0;
        for (u32 v = 0u; v < vh; v++) {
            const u16 *r0 = band_tmp + (u64)(v * 2u) * (u64)ref_w + x0_even;
            const u16 *r1 = r0 + ref_w;
            u16 *prow = out_tile + (v0 + v) * pw;
            for (u32 u = 0u; u < pw; u++) {
                u32 s = (u32)r0[u * 2u] + (u32)r0[u * 2u + 1u]
                      + (u32)r1[u * 2u] + (u32)r1[u * 2u + 1u] + 2u;
                prow[u] = (u16)(s >> 2);
            }
        }
    }
    return 1;
}

/* Stream-stack validated uncompressed 14-bit .ARW files into /DCIM/103RAWN/RAWNxxxx.DNG (atomic!).
 * Uses 64-row band pread64 (64x fewer syscalls!), 3x3 multi-tile +-64px alignment, NEON ghost
 * rejection, Q32 reciprocal divide, and bounded < 4 MB anon mmap unconditionally unmapped on return! */
static u32 rs_stream_stack_arws_to_dng(volatile struct rs_data *d, const char *dcim_root,
                                       u32 found, u32 do_align) {
    int fds[RS_MAX_FRAMES];
    u32 n_valid = 0u;
    for (u32 i = 0u; i < RS_MAX_FRAMES; i++) fds[i] = -1;

    /* Bug 6 Fix: 256 KB header probe captures full Sony SR2SubIFD WB (0x7313) & BlackLevel (0x7310)! */
    const u64 hdr_cap = RS_ARW_HDR_PROBE_BYTES;
    u8 *hdr_buf = (u8 *)rs_anon_mmap(d, hdr_cap);
    if (!hdr_buf) return RS_ERR_MMAP_FAIL;

    u32 ref_w = 0u, ref_h = 0u;
    u32 job_comp_skip = 0u;
    for (u32 i = 0u; i < found && n_valid < RS_MAX_FRAMES; i++) {
        i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)d->scan_paths[i], RS_O_RDONLY, 0, 0, 0);
        if (fd < 0) continue;
        i64 fsz = rs_sc(RS_NR_LSEEK, fd, 0, 2 /* SEEK_END */, 0, 0, 0);
        if (fsz < 64) { (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0); continue; }
        u64 rd_n = ((u64)fsz < hdr_cap) ? (u64)fsz : hdr_cap;
        i64 got = rs_sc(RS_NR_PREAD64, fd, (i64)hdr_buf, (i64)rd_n, 0, 0, 0);
        if (got < 64) { (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0); continue; }

        struct rs_arw_info info;
        u32 rc = rs_arw_parse_header(hdr_buf, (u32)got, (u64)fsz, &info);
        if (rc != RS_OK) {
            if (rc == RS_ERR_UNSUP_COMP) { d->comp_skipped++; job_comp_skip++; }
            (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
            continue;
        }
        if (info.wb_from_sr2) d->sr2_wb_hits++;
        if (n_valid == 0u) {
            ref_w = info.width;
            ref_h = info.height;
        } else if (info.width != ref_w || info.height != ref_h) {
            (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
            continue;
        }
        fds[n_valid] = (int)fd;
        rs_copy((void *)&d->arw_infos[n_valid], &info, (u32)sizeof(info));
        n_valid++;
    }
    rs_anon_munmap(d, hdr_buf, hdr_cap);

    if (n_valid == 0u) {
        if (job_comp_skip > 0u) rs_toast("RAW LAB: SET UNCOMPRESSED RAW!", UX_PRIO_WARN, UX_ACCENT_WARN, 3500u);
        else rs_toast("RAW LAB: USE STILLS + UNCOMP RAW", UX_PRIO_WARN, UX_ACCENT_WARN, 3500u);
        return (job_comp_skip > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    u32 band_rows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
    band_rows &= ~1u;
    if (band_rows < 2u) band_rows = 2u;

    /* Peak 33 MP (7008x64) scratch = 3.85 MiB (< 4 MiB!) unconditionally unmapped on return! */
    u64 scratch_sz = rs_stack_scratch_bytes(ref_w, band_rows);
    u8 *scratch = (u8 *)rs_anon_mmap(d, scratch_sz);
    if (!scratch) {
        for (u32 i = 0u; i < n_valid; i++) (void)rs_sc(RS_NR_CLOSE, fds[i], 0, 0, 0, 0, 0);
        return RS_ERR_MMAP_FAIL;
    }

    u64 band_px = (u64)ref_w * (u64)band_rows;
    u64 acc_sz  = (band_px * 4ULL + 63ULL) & ~63ULL;
    u64 ref_sz  = (band_px * 2ULL + 63ULL) & ~63ULL;
    u64 cur_sz  = (band_px * 2ULL + 63ULL) & ~63ULL;

    u32 *acc_band  = (u32 *)scratch;
    u16 *ref_band  = (u16 *)(scratch + acc_sz);
    u16 *cur_band  = (u16 *)(scratch + acc_sz + ref_sz); /* reused as out_band! */
    u8  *wacc_band = (u8  *)(scratch + acc_sz + ref_sz + cur_sz);

    for (u32 f = 0u; f < n_valid; f++) {
        rs_zero((void *)&d->shifts[f], (u32)sizeof(d->shifts[f]));
    }

    /* Phase 4: 3x3 Multi-Tile 3-Level Pyramid Alignment (+-64 px + Q4 sub-pixel + outlier median!) */
    if (do_align && n_valid > 1u && ref_w >= 48u && ref_h >= 48u) {
        d->hud.phase = RS_PHASE_ALIGNING;
        d->align_runs++;
        /* Alias acc_band for tile pyramid buffers (finished before stacking begins!) */
        u16 *ref_s2 = (u16 *)scratch;
        u16 *cur_s2 = ref_s2 + (RS_ALIGN_PATCH_MAX * RS_ALIGN_PATCH_MAX);
        u16 *ref_s4 = cur_s2 + (RS_ALIGN_PATCH_MAX * RS_ALIGN_PATCH_MAX);
        u16 *cur_s4 = ref_s4 + ((RS_ALIGN_PATCH_MAX / 2u) * (RS_ALIGN_PATCH_MAX / 2u));

        if (ref_w >= 768u && ref_h >= 768u) {
            const u32 pw = RS_ALIGN_PATCH_MAX, ph = RS_ALIGN_PATCH_MAX;
            const u32 tw = pw * 2u, th = ph * 2u;
            i32 tile_dx[RS_MAX_FRAMES][9];
            i32 tile_dy[RS_MAX_FRAMES][9];
            for (u32 ty = 0u; ty < 3u && !d->cancel_req && !d->shutdown; ty++) {
                u32 cy = (ref_h * (ty + 1u)) / 4u;
                u32 y0 = (cy > th / 2u) ? (cy - th / 2u) : 0u;
                if (y0 + th > ref_h) y0 = ref_h - th;
                y0 &= ~1u;
                for (u32 tx = 0u; tx < 3u && !d->cancel_req && !d->shutdown; tx++) {
                    u32 cx = (ref_w * (tx + 1u)) / 4u;
                    u32 x0 = (cx > tw / 2u) ? (cx - tw / 2u) : 0u;
                    if (x0 + tw > ref_w) x0 = ref_w - tw;
                    x0 &= ~1u;

                    (void)rs_pread_superpixel_tile(fds[0], d->arw_infos[0].strip_offset, ref_w,
                                                   x0, y0, pw, ph, cur_band, band_rows, ref_s2);
                    u32 tidx = ty * 3u + tx;
                    for (u32 f = 1u; f < n_valid && !d->cancel_req && !d->shutdown; f++) {
                        (void)rs_pread_superpixel_tile(fds[f], d->arw_infos[f].strip_offset, ref_w,
                                                       x0, y0, pw, ph, cur_band, band_rows, cur_s2);
                        struct rs_shift sh = rs_align_tile_c2f(ref_s2, cur_s2, pw, ph, ref_s4, cur_s4, RS_ALIGN_MAX_C4);
                        tile_dx[f][tidx] = sh.dx;
                        tile_dy[f][tidx] = sh.dy;
                    }
                }
            }
            for (u32 f = 1u; f < n_valid; f++) {
                i32 mdx = rs_median9_i32(tile_dx[f]) & ~1;
                i32 mdy = rs_median9_i32(tile_dy[f]) & ~1;
                d->shifts[f].dx = mdx;
                d->shifts[f].dy = mdy;
                d->hud.last_dx = mdx;
                d->hud.last_dy = mdy;
                d->hud.done_frames = f + 1u;
            }
        } else {
            u32 pw = (ref_w / 2u) & ~3u; if (pw > RS_ALIGN_PATCH_MAX) pw = RS_ALIGN_PATCH_MAX;
            u32 ph = (ref_h / 2u) & ~3u; if (ph > RS_ALIGN_PATCH_MAX) ph = RS_ALIGN_PATCH_MAX;
            u32 x0 = ((ref_w - pw * 2u) / 2u) & ~1u;
            u32 y0 = ((ref_h - ph * 2u) / 2u) & ~1u;
            (void)rs_pread_superpixel_tile(fds[0], d->arw_infos[0].strip_offset, ref_w,
                                           x0, y0, pw, ph, cur_band, band_rows, ref_s2);
            for (u32 f = 1u; f < n_valid && !d->cancel_req && !d->shutdown; f++) {
                (void)rs_pread_superpixel_tile(fds[f], d->arw_infos[f].strip_offset, ref_w,
                                               x0, y0, pw, ph, cur_band, band_rows, cur_s2);
                struct rs_shift sh = rs_align_tile_c2f(ref_s2, cur_s2, pw, ph, ref_s4, cur_s4, 8);
                d->shifts[f].dx = sh.dx;
                d->shifts[f].dy = sh.dy;
                d->shifts[f].dx_q4 = sh.dx_q4;
                d->shifts[f].dy_q4 = sh.dy_q4;
                d->hud.last_dx = sh.dx;
                d->hud.last_dy = sh.dy;
                d->hud.done_frames = f + 1u;
            }
        }
    }

    d->hud.phase = RS_PHASE_STACKING_DNG;
    u32 use_ghost = (do_align && n_valid > 1u && ((d->v3_flags & RS_V3_FLAG_GHOST_REJECT) != 0u)) ? 1u : 0u;

    struct rs_dng_params dp;
    rs_zero(&dp, (u32)sizeof(dp));
    dp.width       = ref_w;
    dp.height      = ref_h;
    dp.black_level = d->arw_infos[0].black_level;
    dp.white_level = d->arw_infos[0].white_level;
    for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = d->arw_infos[0].cfa_pattern[k];
    if (d->arw_infos[0].has_neutral) {
        for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = d->arw_infos[0].as_shot_neutral[k];
    }

    u32 hdr_len = 0u, pix_off = 0u;
    u32 rc = rs_dng_build_header(&dp, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off);
    if (rc == RS_OK && !d->cancel_req && !d->shutdown) {
        char out_dir[96], fname[16], tname[16], fpath[128], tpath[128];
        rs_join_path(out_dir, 96u, dcim_root, RS_OUT_DIR_NAME);
        (void)rs_sc(RS_NR_MKDIRAT, RS_AT_FDCWD, (i64)out_dir, 0755, 0, 0, 0);

        /* Bug 4 Fix: Monotonic reboot-safe seq + atomic *.TMP -> fsync -> renameat! */
        d->out_seq++;
        u32 seq = d->out_seq % 10000u;
        if (seq == 0u) seq = 1u;
        fname[0] = 'R'; fname[1] = 'A'; fname[2] = 'W'; fname[3] = 'N';
        rs_fmt_digits(fname + 4u, seq, 4u);
        fname[8] = '.'; fname[9] = 'D'; fname[10] = 'N'; fname[11] = 'G'; fname[12] = '\0';
        rs_copy(tname, fname, 13u);
        tname[9] = 'T'; tname[10] = 'M'; tname[11] = 'P';
        rs_join_path(fpath, 128u, out_dir, fname);
        rs_join_path(tpath, 128u, out_dir, tname);

        i64 ofd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)tpath, RS_O_WR_NEW, 0644, 0, 0);
        if (ofd < 0) {
            rc = RS_ERR_IO_FAIL;
        } else {
            int ok = rs_write_exact((int)ofd, (const void *)d->dng_hdr, hdr_len);
            u16 g_bl = (u16)d->arw_infos[0].black_level;
            for (u32 y0 = 0u; y0 < ref_h && ok && !d->cancel_req && !d->shutdown; y0 += band_rows) {
                u32 bh  = (y0 + band_rows <= ref_h) ? band_rows : (ref_h - y0);
                u32 bpx = bh * ref_w;

                if (use_ghost) {
                    /* Read frame 0 band in ONE pread64 -> initialize weighted accumulator */
                    if (!rs_pread_band_shifted(fds[0], d->arw_infos[0].strip_offset, ref_w, ref_h, y0, bh, 0, ref_band)) {
                        ok = 0; break;
                    }
                    rs_neon_ghost_init_band(acc_band, wacc_band, ref_band, bpx);
                    for (u32 f = 1u; f < n_valid && ok; f++) {
                        i32 dx = d->shifts[f].dx & ~1;
                        i32 dy = d->shifts[f].dy & ~1;
                        if (!rs_pread_band_shifted(fds[f], d->arw_infos[f].strip_offset, ref_w, ref_h, y0, bh, dy, cur_band)) {
                            ok = 0; break;
                        }
                        if (dx == 0) {
                            rs_neon_ghost_accum_u16(acc_band, wacc_band, ref_band, cur_band,
                                                    bpx, g_bl, (u16)RS_GHOST_DEFAULT_THR, RS_GHOST_DEFAULT_SHIFT);
                        } else {
                            for (u32 r = 0u; r < bh; r++) {
                                rs_neon_ghost_accum_row_shifted(acc_band + r * ref_w, wacc_band + r * ref_w,
                                                                ref_band + r * ref_w, cur_band + r * ref_w,
                                                                ref_w, dx, g_bl, (u16)RS_GHOST_DEFAULT_THR, RS_GHOST_DEFAULT_SHIFT);
                            }
                        }
                    }
                    if (ok) {
                        rs_neon_ghost_finalize_u16(cur_band, acc_band, wacc_band, bpx);
                        ok = rs_write_exact((int)ofd, cur_band, (u64)bpx * 2ULL);
                    }
                } else {
                    rs_neon_zero(acc_band, bpx * 4u);
                    for (u32 f = 0u; f < n_valid && ok; f++) {
                        i32 dx = d->shifts[f].dx & ~1;
                        i32 dy = d->shifts[f].dy & ~1;
                        if (!rs_pread_band_shifted(fds[f], d->arw_infos[f].strip_offset, ref_w, ref_h, y0, bh, dy, cur_band)) {
                            ok = 0; break;
                        }
                        if (dx == 0) {
                            rs_neon_accum_u16_to_u32(acc_band, cur_band, bpx);
                        } else {
                            for (u32 r = 0u; r < bh; r++) {
                                rs_neon_accum_row_shifted(acc_band + r * ref_w, cur_band + r * ref_w, ref_w, dx);
                            }
                        }
                    }
                    if (ok) {
                        rs_neon_finalize_div_u32_to_u16(cur_band, acc_band, bpx, n_valid);
                        ok = rs_write_exact((int)ofd, cur_band, (u64)bpx * 2ULL);
                    }
                }
            }

            if (ok && !d->cancel_req && !d->shutdown) {
                (void)rs_sc(RS_NR_FSYNC, ofd, 0, 0, 0, 0, 0);
                (void)rs_sc(RS_NR_CLOSE, ofd, 0, 0, 0, 0, 0);
                i64 rr = rs_sc(RS_NR_RENAMEAT, RS_AT_FDCWD, (i64)tpath, RS_AT_FDCWD, (i64)fpath, 0, 0);
                if (rr == 0) {
                    rs_fsync_dir(out_dir);
                    rs_copy((void *)d->last_out_path, fpath, 128u);
                    d->last_out_bytes = hdr_len + ref_w * ref_h * 2u;
                    rc = RS_OK;
                } else {
                    (void)rs_sc(RS_NR_UNLINKAT, RS_AT_FDCWD, (i64)tpath, 0, 0, 0, 0);
                    rc = RS_ERR_IO_FAIL;
                }
            } else {
                (void)rs_sc(RS_NR_CLOSE, ofd, 0, 0, 0, 0, 0);
                (void)rs_sc(RS_NR_UNLINKAT, RS_AT_FDCWD, (i64)tpath, 0, 0, 0, 0);
                rc = (d->cancel_req || d->shutdown) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL;
            }
        }
    }

    rs_anon_munmap(d, scratch, scratch_sz);
    for (u32 i = 0u; i < n_valid; i++) (void)rs_sc(RS_NR_CLOSE, fds[i], 0, 0, 0, 0, 0);
    return rc;
}

/* Stream validated 14-bit uncompressed .ARW burst into DaVinci Resolve-native CinemaDNG 1.4 sequence:
 *   /DCIM/104CDNG/Cxxxx/Cxxxx_000001.DNG .. + Cxxxx_CDNG.JSON (all atomic *.TMP -> fsync -> renameat!)
 *   - Bug 5 Fix: Lossless 14-bit NEON bit-packed DNG (-12.5% SD bandwidth!)
 *   - Bug 6 Fix: Live PAL 25p vs NTSC 23.976p, Live Digital Slate 'SLAT' ReelName & JSON Roll/Scene/Take,
 *                Sony SR2SubIFD WB (0x7313) via 256 KB header probe! */
static u32 rs_stream_arws_to_cinemadng_seq(volatile struct rs_data *d, const char *dcim_root, u32 found) {
    if (!dcim_root || found == 0u) return RS_ERR_NO_FRAMES;
    if (found > RS_CDNG_MAX_FRAMES) found = RS_CDNG_MAX_FRAMES;

    const u64 hdr_cap = RS_ARW_HDR_PROBE_BYTES;
    u8 *hdr_buf = (u8 *)rs_anon_mmap(d, hdr_cap);
    if (!hdr_buf) return RS_ERR_MMAP_FAIL;

    /* Read live PAL vs NTSC & Digital Slate 'SLAT' peer metadata */
    u32 is_pal = rs_read_is_pal();
    if (is_pal) d->v3_flags |= RS_V3_FLAG_PAL_25P_TC;
    else d->v3_flags &= ~RS_V3_FLAG_PAL_25P_TC;
    i32 fps_num  = is_pal ? RS_CDNG_FPS_NUM_25 : RS_CDNG_FPS_NUM_23976;
    i32 fps_den  = is_pal ? RS_CDNG_FPS_DEN_25 : RS_CDNG_FPS_DEN_23976;
    u32 timebase = is_pal ? RS_CDNG_TB_25      : RS_CDNG_TB_24;
    u32 pack14   = ((d->v3_flags & RS_V3_FLAG_PACK14_CDNG) != 0u) ? 1u : 0u;

    struct rs_slate_info slate;
    rs_read_slate_peer(&slate);
    if (slate.present) d->slate_sync_hits++;

    /* Lazy clip dir creation: only increment cdng_clip_seq & mkdir Cxxxx after >=1 valid uncompressed ARW! */
    char cdng_root[96], clip_id[8], clip_dir[112], reel[32];
    cdng_root[0] = '\0'; clip_id[0] = '\0'; clip_dir[0] = '\0'; reel[0] = '\0';
    rs_join_path(cdng_root, 96u, dcim_root, RS_CDNG_DIR_NAME);

    u8 *band_buf = (u8 *)0;
    u8 *pack_buf = (u8 *)0;
    u64 band_mmap_sz = 0ULL;
    u32 ref_w = 0u, ref_h = 0u, ref_bl = RS_DEFAULT_BLACK_LEVEL, ref_wl = RS_DEFAULT_WHITE_LEVEL;
    u32 written = 0u;
    u32 job_comp_skip = 0u;
    u32 rc = RS_OK;
    u8 start_bcd[8], end_bcd[8];
    rs_smpte_frames_to_bcd(0u, timebase, 0u, start_bcd);
    rs_smpte_frames_to_bcd(0u, timebase, 0u, end_bcd);

    d->hud.phase = RS_PHASE_CINEMADNG;
    for (u32 i = 0u; i < found && !d->cancel_req && !d->shutdown; i++) {
        i64 ifd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)d->scan_paths[i], RS_O_RDONLY, 0, 0, 0);
        if (ifd < 0) continue;
        i64 fsz = rs_sc(RS_NR_LSEEK, ifd, 0, 2 /* SEEK_END */, 0, 0, 0);
        if (fsz < 64) { (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0); continue; }
        u64 rd_n = ((u64)fsz < hdr_cap) ? (u64)fsz : hdr_cap;
        i64 got = rs_sc(RS_NR_PREAD64, ifd, (i64)hdr_buf, (i64)rd_n, 0, 0, 0);
        if (got < 64) { (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0); continue; }

        struct rs_arw_info info;
        u32 prc = rs_arw_parse_header(hdr_buf, (u32)got, (u64)fsz, &info);
        if (prc != RS_OK) {
            if (prc == RS_ERR_UNSUP_COMP) { d->comp_skipped++; job_comp_skip++; }
            (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0);
            continue;
        }
        if (info.wb_from_sr2) d->sr2_wb_hits++;

        if (written == 0u) {
            (void)rs_sc(RS_NR_MKDIRAT, RS_AT_FDCWD, (i64)cdng_root, 0755, 0, 0, 0);
            d->cdng_clip_seq++;
            u32 cseq = d->cdng_clip_seq % 10000u;
            if (cseq == 0u) cseq = 1u;
            clip_id[0] = 'C';
            rs_fmt_digits(clip_id + 1u, cseq, 4u);
            clip_id[5] = '\0';
            rs_join_path(clip_dir, 112u, cdng_root, clip_id);
            (void)rs_sc(RS_NR_MKDIRAT, RS_AT_FDCWD, (i64)clip_dir, 0755, 0, 0, 0);
            rs_format_cdng_reel_name(reel, clip_id, &slate);
            ref_w = info.width;
            ref_h = info.height;
            ref_bl = info.black_level;
            ref_wl = info.white_level;
            u32 brows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
            u64 raw_b = ((u64)ref_w * (u64)brows * 2ULL + 63ULL) & ~63ULL;
            u64 pk_b  = pack14 ? (((u64)rs_pack14_row_bytes(ref_w) * (u64)brows + 63ULL) & ~63ULL) : 0ULL;
            band_mmap_sz = raw_b + pk_b;
            band_buf = (u8 *)rs_anon_mmap(d, band_mmap_sz);
            if (!band_buf) {
                (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0);
                rc = RS_ERR_MMAP_FAIL;
                break;
            }
            pack_buf = pack14 ? (band_buf + raw_b) : (u8 *)0;
        } else if (info.width != ref_w || info.height != ref_h) {
            (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0);
            continue;
        }

        struct rs_dng_params dp;
        rs_zero(&dp, (u32)sizeof(dp));
        dp.width            = ref_w;
        dp.height           = ref_h;
        dp.black_level      = info.black_level;
        dp.white_level      = info.white_level;
        dp.is_cinemadng     = 1u;
        dp.pack_14bit       = (u8)pack14;
        dp.baseline_exp_num = 0;
        dp.baseline_exp_den = 100;
        dp.fps_num          = fps_num;
        dp.fps_den          = fps_den;
        for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = info.cfa_pattern[k];
        if (info.has_neutral) {
            for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = info.as_shot_neutral[k];
        }
        rs_smpte_frames_to_bcd(written, timebase, 0u, dp.timecode_bcd);
        rs_copy(dp.reel_name, reel, rs_strlen(reel) + 1u);

        u32 hdr_len = 0u, pix_off = 0u;
        if (rs_cdng_build_header(&dp, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off) != RS_OK) {
            (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0);
            rc = RS_ERR_IO_FAIL;
            break;
        }

        /* Atomic per-frame write: C0001_000001.TMP -> fsync -> close -> renameat -> C0001_000001.DNG */
        char fname[24], tname[24], fpath[128], tpath[128];
        rs_copy(fname, clip_id, 5u);
        fname[5] = '_';
        rs_fmt_digits(fname + 6u, written + 1u, 6u);
        fname[12] = '.'; fname[13] = 'D'; fname[14] = 'N'; fname[15] = 'G'; fname[16] = '\0';
        rs_copy(tname, fname, 17u);
        tname[13] = 'T'; tname[14] = 'M'; tname[15] = 'P';
        rs_join_path(fpath, 128u, clip_dir, fname);
        rs_join_path(tpath, 128u, clip_dir, tname);

        i64 ofd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)tpath, RS_O_WR_NEW, 0644, 0, 0);
        if (ofd < 0) {
            (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0);
            rc = RS_ERR_IO_FAIL;
            break;
        }

        int ok = rs_write_exact((int)ofd, (const void *)d->dng_hdr, hdr_len);
        u32 brows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
        u64 row_bytes = (u64)ref_w * 2ULL;
        u32 pk_row_b  = pack14 ? rs_pack14_row_bytes(ref_w) : (ref_w * 2u);
        for (u32 y0 = 0u; y0 < ref_h && ok && !d->cancel_req && !d->shutdown; y0 += brows) {
            u32 bh = (y0 + brows <= ref_h) ? brows : (ref_h - y0);
            u64 bbytes = (u64)bh * row_bytes;
            if (!rs_pread_exact((int)ifd, band_buf, bbytes, (u64)info.strip_offset + (u64)y0 * row_bytes)) {
                ok = 0; break;
            }
            if (pack14 && pack_buf) {
                if ((ref_w & 7u) == 0u) {
                    rs_neon_pack14_u16(pack_buf, (const u16 *)band_buf, bh * ref_w);
                } else {
                    for (u32 r = 0u; r < bh; r++) {
                        rs_neon_pack14_u16(pack_buf + (u64)r * (u64)pk_row_b,
                                           (const u16 *)band_buf + (u64)r * (u64)ref_w, ref_w);
                    }
                }
                ok = rs_write_exact((int)ofd, pack_buf, (u64)bh * (u64)pk_row_b);
            } else {
                rs_neon_clamp14_copy_u16((u16 *)band_buf, (const u16 *)band_buf, bh * ref_w);
                ok = rs_write_exact((int)ofd, band_buf, bbytes);
            }
        }
        (void)rs_sc(RS_NR_CLOSE, ifd, 0, 0, 0, 0, 0);

        if (ok && !d->cancel_req && !d->shutdown) {
            (void)rs_sc(RS_NR_FSYNC, ofd, 0, 0, 0, 0, 0);
            (void)rs_sc(RS_NR_CLOSE, ofd, 0, 0, 0, 0, 0);
            i64 rr = rs_sc(RS_NR_RENAMEAT, RS_AT_FDCWD, (i64)tpath, RS_AT_FDCWD, (i64)fpath, 0, 0);
            if (rr == 0) {
                rs_copy(end_bcd, dp.timecode_bcd, 8u);
                rs_copy((void *)d->last_out_path, fpath, 128u);
                d->last_out_bytes = hdr_len + (pack14 ? rs_pack14_image_bytes(ref_w, ref_h) : (ref_w * ref_h * 2u));
                written++;
                d->cdng_frames_ok++;
                if (pack14) d->pack14_frames++;
                d->hud.done_frames = written;
            } else {
                (void)rs_sc(RS_NR_UNLINKAT, RS_AT_FDCWD, (i64)tpath, 0, 0, 0, 0);
                rc = RS_ERR_IO_FAIL;
                break;
            }
        } else {
            (void)rs_sc(RS_NR_CLOSE, ofd, 0, 0, 0, 0, 0);
            (void)rs_sc(RS_NR_UNLINKAT, RS_AT_FDCWD, (i64)tpath, 0, 0, 0, 0);
            rc = (d->cancel_req || d->shutdown) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL;
            break;
        }
    }

    /* Atomic sidecar JSON emission: Cxxxx_CDNG.TMP -> fsync -> renameat -> Cxxxx_CDNG.JSON */
    if (written > 0u) {
        u32 jlen = rs_cdng_format_sidecar_json(
            (char *)d->cdng_json, RS_CDNG_SIDECAR_CAP,
            clip_id, reel, ref_w, ref_h, written,
            fps_num, fps_den, start_bcd, end_bcd, ref_bl, ref_wl, pack14, &slate);
        if (jlen > 0u) {
            char jname[24], jtname[24], jpath[128], jtpath[128];
            rs_copy(jname, clip_id, 5u);
            rs_copy(jname + 5u, "_CDNG.JSON", 11u);
            rs_copy(jtname, clip_id, 5u);
            rs_copy(jtname + 5u, "_CDNG.TMP", 10u);
            rs_join_path(jpath, 128u, clip_dir, jname);
            rs_join_path(jtpath, 128u, clip_dir, jtname);
            i64 jfd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)jtpath, RS_O_WR_NEW, 0644, 0, 0);
            if (jfd >= 0) {
                int jok = rs_write_exact((int)jfd, (const void *)d->cdng_json, jlen);
                if (jok) (void)rs_sc(RS_NR_FSYNC, jfd, 0, 0, 0, 0, 0);
                (void)rs_sc(RS_NR_CLOSE, jfd, 0, 0, 0, 0, 0);
                if (jok) (void)rs_sc(RS_NR_RENAMEAT, RS_AT_FDCWD, (i64)jtpath, RS_AT_FDCWD, (i64)jpath, 0, 0);
                else (void)rs_sc(RS_NR_UNLINKAT, RS_AT_FDCWD, (i64)jtpath, 0, 0, 0, 0);
            }
        }
        rs_fsync_dir(clip_dir);
    } else if (rc == RS_OK) {
        if (job_comp_skip > 0u) rs_toast("RAW LAB: SET UNCOMPRESSED RAW!", UX_PRIO_WARN, UX_ACCENT_WARN, 3500u);
        else rs_toast("RAW LAB: USE STILLS + UNCOMP RAW", UX_PRIO_WARN, UX_ACCENT_WARN, 3500u);
        rc = (job_comp_skip > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    rs_anon_munmap(d, band_buf, band_mmap_sz);
    rs_anon_munmap(d, hdr_buf, hdr_cap);
    return rc;
}

/* =========================================================================
 * Worker Job Runner with Menu-Safe Guard, Hi+ Burst & SD Flush Stability Barrier
 * ========================================================================= */
static void rs_run_raw_stack_job(volatile struct rs_data *d, u32 mode) {
    u32 n_frames = 4u;
    u32 do_align = 0u;
    u32 is_cdng  = (mode == RS_MODE_CINEMADNG_SEQ) ? 1u : 0u;
    if (mode == RS_MODE_STACK_8F)          { n_frames = 8u;  do_align = 0u; }
    else if (mode == RS_MODE_STACK_16F)    { n_frames = 16u; do_align = 0u; }
    else if (mode == RS_MODE_HANDHELD_8F)  { n_frames = 8u;  do_align = 1u; }
    else if (mode == RS_MODE_CINEMADNG_SEQ){ n_frames = RS_CDNG_MAX_FRAMES; do_align = 0u; }

    rs_guard_init((struct rs_capture_guard *)&d->guard, n_frames);
    d->hud.active = 1u;
    d->hud.mode = mode;
    d->hud.phase = RS_PHASE_WAIT_MENU;
    d->hud.done_frames = 0u;
    d->hud.total_frames = n_frames;
    d->err = RS_OK;
    d->hud.last_err = RS_OK;
    rs_toast(is_cdng ? "CDNG 14b: Exit Menu to Roll" : "RAW NR: Exit Menu to Start",
             UX_PRIO_ACTION, UX_ACCENT_GOLD, 2500u);

    /* Phase 1: Strictly defer PID 0x4038 burst until user exits Menu to Live View! */
    u32 gst = RS_GUARD_WAIT_EXIT;
    while (gst == RS_GUARD_WAIT_EXIT || gst == RS_GUARD_SETTLING) {
        u32 sid = rs_read_active_screen_id();
        gst = rs_guard_tick_wait((struct rs_capture_guard *)&d->guard, sid, (d->cancel_req || d->shutdown) ? 1u : 0u);
        if (gst == RS_GUARD_READY || gst == RS_GUARD_ABORT_MENU || gst == RS_GUARD_ABORT_CANCEL) break;
        rs_sleep_ms(RS_TICK_MS);
    }
    if (gst != RS_GUARD_READY) {
        d->stacks_abort++;
        if (gst == RS_GUARD_ABORT_MENU) {
            d->menu_aborts++;
            d->err = RS_ERR_MENU_ABORT;
            d->hud.last_err = RS_ERR_MENU_ABORT;
            rs_toast(is_cdng ? "CDNG 14b: Cancelled (Menu)" : "RAW NR: Cancelled (Menu)",
                     UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
        } else {
            d->err = RS_ERR_CANCELLED;
            d->hud.last_err = RS_ERR_CANCELLED;
        }
        d->hud.active = 0u;
        d->hud.phase = RS_PHASE_IDLE;
        return;
    }

    /* Phase 1.5: Verify camera is in STILLS mode (PID 0x4038 requires sysmode == 2!) */
    u32 sysmode = rs_read_u32_getter(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, RS_SYSMODE_STILLS);
    if (sysmode != RS_SYSMODE_STILLS) {
        d->stacks_abort++;
        d->err = RS_ERR_NOT_STILLS;
        d->hud.last_err = RS_ERR_NOT_STILLS;
        rs_toast("RAW LAB: SWITCH TO STILLS!", UX_PRIO_WARN, UX_ACCENT_WARN, 3500u);
        d->hud.active = 0u;
        d->hud.phase = RS_PHASE_IDLE;
        return;
    }

    /* Phase 1.75: Snapshot pre-burst latest ARW path so post-burst flush ONLY collects NEW burst ARWs! */
    const char *dcim = rs_find_dcim_root();
    rs_init_seq_from_sd(d, dcim);
    d->baseline_arw[0] = '\0';
    if (dcim && rs_scan_latest_dcim_arws(d, dcim, 1u, (const char *)0) > 0u) {
        rs_copy((void *)d->baseline_arw, (const void *)d->scan_paths[0], 128u);
    }

    /* Phase 2: Silent E-Shutter Continuous Hi+ Burst (auto-cancels cleanly if Menu opens!) */
    rs_save_stock_hw(d);
    (void)rs_ipc_shutter_type(d, 2u /* Silent E-Shutter via PID 0x40CE */);
    d->hud.phase = RS_PHASE_CAPTURING;
    rs_toast(is_cdng ? "CDNG 14b: Hi+ Burst Roll" : (do_align ? "RAW NR: Handheld 8f Burst" : "RAW NR: Silent Hi+ Burst"),
             UX_PRIO_ACTION, UX_ACCENT_CYAN, 1800u);

    int menu_cancelled = 0;
    u32 cap_ok = rs_capture_burst_v3(d, n_frames, &menu_cancelled);

    /* Restore stock shutter immediately after burst finishes or aborts */
    rs_restore_stock_hw(d);

    /* Phase 3: Async SD Flush Stability Barrier (strictly NEW ARWs > baseline) + NEON v3 Processing */
    if (!menu_cancelled && !d->cancel_req && !d->shutdown && d->hud.last_err == RS_OK && cap_ok > 0u) {
        if (!dcim) {
            dcim = rs_find_dcim_root();
            rs_init_seq_from_sd(d, dcim);
        }
        u32 found = rs_wait_sd_burst_flush(d, dcim, cap_ok, (const char *)d->baseline_arw);
        if (found > 0u && !d->cancel_req && !d->shutdown) {
            u32 rc = is_cdng
                   ? rs_stream_arws_to_cinemadng_seq(d, dcim, found)
                   : rs_stream_stack_arws_to_dng(d, dcim, found, do_align);
            if (rc == RS_OK) {
                char ok_msg[48];
                d->err = RS_OK;
                if (is_cdng) {
                    d->cdng_clips_done++;
                    rs_format_saved_toast(ok_msg, 1u, d->cdng_clip_seq);
                } else {
                    d->stacks_done++;
                    rs_format_saved_toast(ok_msg, 0u, d->out_seq);
                }
                rs_toast(ok_msg, UX_PRIO_ACTION, UX_ACCENT_TEAL, 3500u);
            } else {
                d->stacks_abort++;
                d->err = rc;
                d->hud.last_err = rc;
            }
        } else if (d->cancel_req || d->shutdown) {
            d->stacks_abort++;
            d->err = RS_ERR_CANCELLED;
            d->hud.last_err = RS_ERR_CANCELLED;
        } else {
            d->stacks_abort++;
            d->err = RS_ERR_NO_FRAMES;
            d->hud.last_err = RS_ERR_NO_FRAMES;
            rs_toast("RAW LAB: USE STILLS + UNCOMP RAW", UX_PRIO_WARN, UX_ACCENT_WARN, 3500u);
        }
    } else {
        d->stacks_abort++;
        if (d->hud.last_err != RS_OK) {
            d->err = d->hud.last_err;
        } else if (d->cancel_req || d->shutdown) {
            d->err = RS_ERR_CANCELLED;
        } else {
            d->err = RS_ERR_NO_FRAMES;
        }
        if (menu_cancelled) {
            rs_toast(is_cdng ? "CDNG 14b: Cancelled (Menu)" : "RAW NR: Cancelled (Menu)",
                     UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
        }
    }

    d->hud.active = 0u;
    d->hud.phase = RS_PHASE_IDLE;
}

__attribute__((noinline))
void *rawnr_worker_main(void *arg) {
    (void)arg;
    volatile struct rs_data *d = DATA();
    __atomic_store_n(&d->worker_state, RS_WORKER_RUNNING, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        u32 req = __atomic_exchange_n(&d->pending_mode, 0u, __ATOMIC_ACQ_REL);
        if (req == 0u) {
            rs_sleep_ms(RS_TICK_MS);
            continue;
        }
        __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
        d->active_mode = req;
        rs_run_raw_stack_job(d, req);
        d->active_mode = RS_MODE_OFF_RESTORE;
    }
    rs_restore_stock_hw(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

static void rs_ensure_worker(volatile struct rs_data *d) {
    if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != RS_WORKER_STOPPED) return;
    u32 exp = RS_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, RS_WORKER_STARTING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (H.base < 0x10000ULL || H.e_worker == 0u) {
        __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    static const char s_ainit[] = "pthread_attr_init";
    static const char s_adet[]  = "pthread_attr_setdetachstate";
    static const char s_adest[] = "pthread_attr_destroy";
    static const char s_pcr[]   = "pthread_create";
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_attr_init_t    fn_init = (pt_attr_init_t)dl((void *)0, s_ainit);
    pt_attr_setint_t  fn_det  = (pt_attr_setint_t)dl((void *)0, s_adet);
    pt_attr_destroy_t fn_dest = (pt_attr_destroy_t)dl((void *)0, s_adest);
    pt_create_t       fn_cr   = (pt_create_t)dl((void *)0, s_pcr);
    if (!fn_cr) {
        __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
        return;
    }
    u64 attr[16];
    rs_zero(attr, (u32)sizeof(attr));
    if (fn_init) (void)fn_init(attr);
    if (fn_det)  (void)fn_det(attr, 1 /* PTHREAD_CREATE_DETACHED */);
    u64 tid = 0ULL;
    u64 entry = (u64)(const void *)&H + (u64)H.e_worker;
    int rc = fn_cr(&tid, fn_init ? (const void *)attr : (const void *)0, (void *(*)(void *))entry, (void *)0);
    if (fn_dest) (void)fn_dest(attr);
    if (rc != 0) __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
    else d->worker_spawns++;
}

/* =========================================================================
 * Runtime Menu Label Seeder (libObj.so mktext + /proc/self/mem RELRO write)
 * ========================================================================= */
__attribute__((noinline))
static u32 rs_seed_labels(volatile struct rs_data *d) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    if (H.base < 0x10000ULL) return 2u;
    u64 fn_inst = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
    u64 obj_base = fn_inst - LIBOBJ_INST;
    if (!fn_inst || (obj_base & 0xFFFULL)) return 2u;
    if (!rs_prologue_ok(obj_base, LIBOBJ_INST, G_INST, 7u) ||
        !rs_prologue_ok(obj_base, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(obj_base + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = obj_base;

    for (u32 i = 0u; i < RS_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + RS_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + RS_LABELS[i].va_b);
        if ((cur_a != RS_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != RS_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) {
            return 4u;
        }
    }

    mktext_t mk = (mktext_t)(obj_base + LIBOBJ_MKTEXT);
    u32 ids[RS_NLABELS];
    for (u32 i = 0u; i < RS_NLABELS; i++) {
        int id = mk((void *)table, RS_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)s_pm, RS_O_RDWR, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < RS_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (rs_sc(RS_NR_PWRITE64, fd, (i64)&v, 4, (i64)(H.base + RS_LABELS[i].va_a), 0, 0) != 4 ||
            rs_sc(RS_NR_PWRITE64, fd, (i64)&v, 4, (i64)(H.base + RS_LABELS[i].va_b), 0, 0) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void rs_ensure_labels(volatile struct rs_data *d) {
    if (!__atomic_load_n(&d->inited, __ATOMIC_ACQUIRE)) {
        u32 z = 0u;
        if (__atomic_compare_exchange_n(&d->inited, &z, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->last     = 0u;
            d->staged   = 0u;
            d->v3_flags = RS_V3_FLAGS_DEFAULT;
        }
    }
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 z = 0u;
    if (__atomic_compare_exchange_n(&d->label, &z, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = rs_seed_labels(d);
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (Ver. 2.01 ABI: avail @ +0x40 returns 0 = ON)
 * ========================================================================= */
__attribute__((section(".text.1avail"), used, noinline))
u32 rawnr_avail(void) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    return 0u; /* Sony inhibit convention: 0 = ENABLED / AVAILABLE */
}

__attribute__((noinline))
u32 rawnr_cond(void) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    return 1u;
}

/* 100% Lock-Free Menu Getter (0 svc, 0 bl, 0 blr — audited by Capstone!) */
__attribute__((noinline))
u32 rawnr_get(void) {
    volatile struct rs_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= RS_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < RS_NROWS) ? last : 0u;
}

__attribute__((noinline))
void rawnr_set(u32 raw_val) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    if (raw_val < RS_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((noinline))
u32 rawnr_commit(u32 alias) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    d->commits++;
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = (st >= 1u && st <= RS_NROWS) ? (st - 1u) : d->last;
    for (u32 i = 0u; i < RS_NROWS; i++) {
        if (RS_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= RS_NROWS) idx = 0u;
    d->last = idx;

    if (idx == RS_MODE_OFF_RESTORE) {
        __atomic_store_n(&d->pending_mode, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        rs_toast("RAW Lab: Off & Stock Restored", UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
    } else if (rs_cetus_ready()) {
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_mode, idx, __ATOMIC_RELEASE);
        rs_ensure_worker(d);
    } else {
        __atomic_store_n(&d->pending_mode, idx, __ATOMIC_RELEASE);
    }
    return 1u; /* Sony Ver. 2.01 commit convention: non-zero = accepted */
}

/* Bug 2 Fix: 0-Cave Peer OffBitmap HUD Hook (hdr.e_hook @ +0x34, 6-arg peer ABI)
 * Strictly safe-zone y = 54..66 (0 px on y < 48 & y >= 432!) + BOTH fmt==1 (RGBA4444)
 * and fmt==2 (ABGR8888) via Porter-Duff UNDER compositing! */
__attribute__((noinline))
u32 rawnr_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct rs_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    if (!d->hud.active) return 0u;
    if (!dst_virt) return 1u; /* Lock-free active probe */

    struct rs_hud_snap snap;
    snap.active       = d->hud.active;
    snap.mode         = d->hud.mode;
    snap.phase        = d->hud.phase;
    snap.done_frames  = d->hud.done_frames;
    snap.total_frames = d->hud.total_frames;
    snap.temp_c       = d->hud.temp_c;
    snap.last_dx      = d->hud.last_dx;
    snap.last_dy      = d->hud.last_dy;
    snap.last_err     = d->hud.last_err;

    u32 ok = rs_render_hud_offbitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt, &snap);
    if (ok) d->hud_renders++;
    return ok;
}
