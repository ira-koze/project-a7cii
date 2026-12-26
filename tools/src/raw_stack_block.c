/*
 * raw_stack_block.c — Wave 35 Level 37 Freestanding PIC Block (`raw_stack_c2_v1` v4)
 *                     In-Camera 14-Bit Computational RAW Lab:
 *                       - Strict 0-NAND Ver. 2.01 `libInfraFsys.so` SD I/O (`/dev/mmca`/`/dev/mmcb` ONLY,
 *                         cross-checked with `Fsys_GetMountDrives()`, fail closed if drv==0,
 *                         `APPFW_DLSYM_GOT` 0x05BC1C10 guard, 0xC30 `Fsys_FindFirst` ctx in H.data,
 *                         basename-only `Fsys_Rename`, <= 3 simultaneous FDs hard cap, 0 ms Playback yield!)
 *                       - Row 0 (3313): Off / Restore Stock
 *                       - Row 1 (3314): RAW NR 4f/8f/16f DNG (+6/+9/+12 dB -> /DCIM/103RAWN/RAWNxxxx.DNG)
 *                       - Row 2 (3315): Handheld 8f Align DNG (3x3 +-64px + Ghost Reject -> /DCIM/103RAWN/)
 *                       - Row 3 (3316): 3-Shot RAW HDR (.DNG) (raw_hdr_merge_core.c -> /DCIM/103RAWN/HDR0xxxx.DNG)
 *                       - Row 4 (3317): 4-Shot Pixel Shift RGB (32-row True-RGB + Dual-Factor Anti-Ghost -> /DCIM/109PXSH/PXSHxxxx.DNG)
 *                       - Row 5 (3318): CinemaDNG Seq (14b) (14b Packed + Slate Reel -> /DCIM/104CDNG/Cxxxx/)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53 NEON)
 *
 * Strictly 0 new leaves, 0 leaks, 0 B RX cave, 0 NAND, 0 NVRAM, 0 FP, 0 ADRP, 0 LSE, 0 ABS64, <= 65,520 B!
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
#include "natv_card_bus.h"

/* Include pure-integer ARM64 NEON v3 core + Wave 35 Pixel Shift True-RGB + read-only HDR core */
#include "raw_stack_neon.c"
#include "raw_stack_ps_merge.h"
#include "raw_hdr_merge_core.c"

#define RAWNR_MAGIC           0x4E574152u /* 'RAWN' */
#define RAWNR_VERSION         1u

#define RS_WORKER_STOPPED     0u
#define RS_WORKER_STARTING    1u
#define RS_WORKER_RUNNING     2u
#define RS_TICK_MS            50u

/* Exact Linux AArch64 ABI syscall numbers & flags (POSIX fallback ONLY when libInfraFsys.so absent!) */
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
#define RS_O_DIRECTORY        0x4000L
#define RS_O_WR_NEW           (RS_O_WRONLY | RS_O_CREAT | RS_O_TRUNC)

/* Ver. 2.01 libInfraFsys.so constants */
#define RS_FSYS_ATTR_ALL      0x80u
#define RS_FSYS_O_RDONLY      0x01u
#define RS_FSYS_O_WR_NEW      0x0Eu   /* WRITE | CREATE | TRUNC */
#define RS_FSYS_CHUNK_MAX     262144u /* 256 KB safe Fsys_Read / Fsys_Write chunk */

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

/* 32 KB anonymous RW volatile state region (H.data) — preserves ALL CSNP/L36/L38 ABI offsets! */
struct rs_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;            /* +0x18 (dw[6]) */
    u32 shutdown;       /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;   /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 inited;         /* +0x24 (dw[9]) */
    u32 active_mode;    /* +0x28 (dw[10]): RS_MODE_* (0..7) */
    u32 pending_mode;   /* +0x2c (dw[11]): requested job mode */
    u32 cancel_req;     /* +0x30 (dw[12]): abort & restore flag */
    u32 stacks_done;    /* +0x34 (dw[13]) */
    u32 stacks_abort;   /* +0x38 (dw[14]) */
    u32 menu_aborts;    /* +0x3c (dw[15]) */
    u32 comp_skipped;   /* +0x40 (dw[16]): compressed ARWs cleanly skipped */
    u32 align_runs;     /* +0x44 (dw[17]) */
    u32 hud_renders;    /* +0x48 (dw[18]) */
    u32 mmap_live;      /* +0x4c (dw[19]): active anonymous mmap scratch count (0 when idle!) */

    /* 0x50..0x7f: CSNP-preserved sequence counters & v3/v4 telemetry (dw[20..31]) */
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

    /* Wave 35 v4 telemetry & strict 0-NAND Fsys/FD/Playback guards */
    u32 fsys_inited;
    u32 fsys_avail;
    u32 fsys_drv;
    u32 open_fds;
    u32 peak_open_fds;
    u32 playback_yields;
    u32 hdr_seq;
    u32 pxsh_seq;
    u32 hdr_done;
    u32 pxsh_done;
    u32 nr_sub_idx;     /* Row 1 compact cycle: 0=4f, 1=8f, 2=16f */
    u32 pad_v4;
    void *fsys_fn[14];  /* 0:Mount 1:Drv 2:FF 3:FN 4:Open 5:Close 6:Read 7:Write 8:Seek 9:Flush 10:FlushVol 11:Mkdir 12:Rename 13:Remove */

    struct rs_saved_hw      saved;
    struct rs_capture_guard guard;
    struct rs_hud_snap      hud;
    struct rs_flush_poll    flush;

    u64 libobj_base;
    u64 rec[2u * RS_NLABELS];

    /* Read-only DCIM scan buffer unioned with Fsys_FindFirst 0xC30 ctx (STRICTLY off stack!) */
    union {
        u8 dirent_buf[4096u];
        u8 fsys_find_ctx[0xC30u];
    } dir_io;

    char               dcim_root_buf[32u];
    char               last_out_path[128u];
    char               scan_paths[RS_CDNG_MAX_FRAMES][128u];
    struct rs_arw_info arw_infos[RS_MAX_FRAMES];
    struct rs_shift    shifts[RS_MAX_FRAMES];
    u8                 valid_idx[RS_MAX_FRAMES];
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

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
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

/* Guarded dlsym: checks BOTH APPFW_DLSYM prologue AND APPFW_DLSYM_GOT (0x05BC1C10) >= 0x10000! */
__attribute__((noinline))
static void *rs_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!rs_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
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

static u32 rs_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!rs_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static u32 rs_read_sysmode(void) {
    return rs_read_u32_getter(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, RS_SYSMODE_STILLS);
}

/* 0 ms Playback preemption + shutdown/cancel check! */
static int rs_should_preempt(volatile struct rs_data *d) {
    if (d->shutdown || d->cancel_req) return 1;
    if (rs_read_sysmode() == 4u) {
        d->playback_yields++;
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        return 1;
    }
    return 0;
}

__attribute__((noinline))
static void rs_request_appfw_redraw(void) {
    if (H.base < 0x10000ULL) return;
    if (!rs_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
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

static i32 rs_read_temp_c(void) {
    if (!rs_prologue_ok(H.base, APPFW_GETTER_TEMP, G_TEMP, 5u)) return 30;
    i32 t = *(const volatile i32 *)(H.base + APPFW_TEMP_OFF);
    return (t >= -20 && t <= 120) ? t : 30;
}

static u32 rs_read_is_pal(void) {
    u32 v = rs_read_u32_getter(APPFW_GETTER_NTSC_PAL, G_NTSC_PAL, APPFW_NTSC_PAL_OFF, 0u);
    return (v == 1u) ? 1u : 0u;
}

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

static void rs_sync_from_csnp_peer(volatile struct rs_data *d) {
    (void)d;
    if (H.base < 0x10000ULL) return;
    u64 fn_avail = *(const volatile u64 *)(H.base + RS_CSNP_LEAF_VA + 0xA8ULL);
    if (!rs_is_outside_appfw(fn_avail) || (fn_avail & 0xFFFULL) != 0x40ULL) return;
}

/* Decode Ver. 2.01 EXTERN_VAL_SHUTTER_TYPE (0x07E6F220: 1=AUTO, 2=MECHA, 3=ELEC)
 * -> Cetus PID 0x40CE wire enum (appFw:0x03527E78 strictly asserts 0=Auto, 1=Mech, 2=Elec when silent_mode=0!). */
static u32 rs_decode_prm_shutter_type(u32 prm_val) {
    if (prm_val == 3u) return 2u;
    if (prm_val == 2u) return 1u;
    return 0u;
}

static int rs_ipc_shutter_type(volatile struct rs_data *d, u32 stype) {
    if (stype > 2u) return 0;
    if (!rs_cetus_ready() || !rs_prologue_ok(H.base, APPFW_PID_40CE, G_PID_40CE, 3u)) return 0;
    struct rs_ipc_40ce_in in = { 0u, stype, 0u, 0u };
    u32 err = 0u;
    APPFW_FN(rs_ipc_40ce_fn_t, APPFW_PID_40CE)(&in, &err);
    d->ipc_40ce_calls++;
    return (err == 0u) ? 1 : 0;
}

static int rs_ipc_s2_press(volatile struct rs_data *d) {
    if (!rs_cetus_ready() || !rs_prologue_ok(H.base, APPFW_PID_4038, G_PID_4038, 3u)) return 0;
    struct rs_ipc_4038_in in = { 0u, 1u, 0u };
    u32 err = 0u;
    APPFW_FN(rs_ipc_4038_fn_t, APPFW_PID_4038)(&in, &err);
    d->ipc_4038_calls++;
    return (err == 0u) ? 1 : 0;
}

static int rs_ipc_s2_release(volatile struct rs_data *d) {
    if (!rs_cetus_ready() || !rs_prologue_ok(H.base, APPFW_PID_4039, G_PID_4039, 3u)) return 0;
    struct rs_ipc_4039_in in = { 0u, 1u, 0u };
    u32 err = 0u;
    APPFW_FN(rs_ipc_4039_fn_t, APPFW_PID_4039)(&in, &err);
    d->ipc_4039_calls++;
    return (err == 0u) ? 1 : 0;
}

static void rs_natv_pill(u32 mode, u32 done, u32 total);

static u32 rs_capture_burst_v3(volatile struct rs_data *d, u32 n_frames, int *menu_cancelled_out) {
    *menu_cancelled_out = 0;
    u32 captured = 0u;
    if (n_frames == 0u) return 0u;
    int hi_plus = ((d->v3_flags & RS_V3_FLAG_HI_PLUS_BURST) != 0u && n_frames >= 4u) ? 1 : 0;

    if (hi_plus) {
        u32 sid0 = rs_read_active_screen_id();
        i32 tc0  = rs_read_temp_c();
        d->hud.temp_c = tc0;
        u32 chk0 = rs_guard_check_before_shot((struct rs_capture_guard *)&d->guard, sid0,
                                              rs_should_preempt(d) ? 1u : 0u);
        if (chk0 != RS_GUARD_READY || tc0 >= RS_TEMP_ABORT_C) {
            if (chk0 == RS_GUARD_ABORT_MENU) { *menu_cancelled_out = 1; d->menu_aborts++; d->hud.last_err = RS_ERR_MENU_ABORT; }
            else if (tc0 >= RS_TEMP_ABORT_C) d->hud.last_err = RS_ERR_THERMAL_ABORT;
            return 0u;
        }
        if (rs_ipc_s2_press(d)) {
            u32 prev_st = 0u, hold_ticks = 0u, idle_ticks = 0u;
            while (captured < n_frames && hold_ticks < 240u) {
                rs_sleep_ms(RS_TICK_MS);
                hold_ticks++;
                u32 sid = rs_read_active_screen_id();
                i32 tc  = rs_read_temp_c();
                d->hud.temp_c = tc;
                if (rs_should_preempt(d)) break;
                if (!rs_is_shooting_screen(sid)) { *menu_cancelled_out = 1; d->menu_aborts++; d->hud.last_err = RS_ERR_MENU_ABORT; break; }
                if (tc >= RS_TEMP_ABORT_C) { d->hud.last_err = RS_ERR_THERMAL_ABORT; break; }
                u32 st = rs_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
                if (st != 0u && prev_st == 0u) { captured++; d->hud.done_frames = captured; rs_natv_pill(d->active_mode, captured, n_frames); idle_ticks = 0u; }
                else if (st == 0u) { idle_ticks++; if (idle_ticks >= 12u) break; }
                else { idle_ticks = 0u; }
                prev_st = st;
            }
            (void)rs_ipc_s2_release(d);
            if (*menu_cancelled_out || d->hud.last_err != RS_OK || rs_should_preempt(d)) return captured;
        }
    }

    while (captured < n_frames) {
        u32 sid = rs_read_active_screen_id();
        i32 tc  = rs_read_temp_c();
        d->hud.temp_c = tc;
        u32 chk = rs_guard_check_before_shot((struct rs_capture_guard *)&d->guard, sid,
                                             rs_should_preempt(d) ? 1u : 0u);
        if (chk != RS_GUARD_READY || tc >= RS_TEMP_ABORT_C) {
            if (chk == RS_GUARD_ABORT_MENU) { *menu_cancelled_out = 1; d->menu_aborts++; d->hud.last_err = RS_ERR_MENU_ABORT; }
            else if (tc >= RS_TEMP_ABORT_C) d->hud.last_err = RS_ERR_THERMAL_ABORT;
            break;
        }
        (void)rs_ipc_s2_press(d);
        rs_sleep_ms(90u);
        (void)rs_ipc_s2_release(d);
        captured++;
        d->hud.done_frames = captured;
        rs_natv_pill(d->active_mode, captured, n_frames);

        for (u32 w = 0u; w < 60u; w++) {
            if (rs_should_preempt(d)) break;
            if (!rs_is_shooting_screen(rs_read_active_screen_id())) {
                *menu_cancelled_out = 1; d->menu_aborts++; d->hud.last_err = RS_ERR_MENU_ABORT;
                break;
            }
            u32 st = rs_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
            if (st == 0u && w >= 2u) break;
            rs_sleep_ms(RS_TICK_MS);
        }
        if (*menu_cancelled_out || rs_should_preempt(d)) break;
    }
    return captured;
}

static void rs_save_stock_hw(volatile struct rs_data *d) {
    if (d->saved.valid) return;
    u32 prm = rs_read_u32_getter(APPFW_GETTER_SHUT_TYPE, G_SHUT_TYPE, APPFW_SHUT_TYPE_OFF, 1u);
    d->saved.orig_shutter_type = rs_decode_prm_shutter_type(prm);
    d->saved.valid = 1u;
}

static void rs_restore_stock_hw(volatile struct rs_data *d) {
    if (!d->saved.valid) return;
    (void)rs_ipc_shutter_type(d, d->saved.orig_shutter_type);
    d->saved.valid = 0u;
}

static void rs_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base < 0x10000ULL) return;
    (void)ux_post_toast(H.base, UX_SRC_RAWNR, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
    rs_request_appfw_redraw();
}

/* Wave 41: Ultra-compact NATV progress/armed corner pill ("RAW STACK 4F" etc., NATV_PF_SHOW_PROG) */
__attribute__((noinline))
static void rs_natv_pill(u32 mode, u32 done, u32 total) {
    static const char k_lbl[7][16] = {
        "RAW STACK 4F", "RAW STACK 8F", "RAW STACK 16F",
        "RAW ALIGN 8F", "CINEMADNG 14B", "RAW HDR 3F", "PSHIFT 4F RGB"
    };
    if (H.base < 0x10000ULL) return;
    volatile struct natv_bus *nb = natv_discover_bus(H.base);
    if (!nb) return;
    if (mode == RS_MODE_OFF_RESTORE || mode > RS_MODE_PS4_RGB) {
        (void)natv_clear_card(nb, NATV_SRC_RAWNR);
        (void)natv_clear_pill(nb, NATV_SRC_RAWNR);
        return;
    }
    (void)natv_publish_pill(nb, NATV_SRC_RAWNR, NATV_ACCENT_CYAN, NATV_PF_SHOW_PROG,
                            done, total, k_lbl[mode - 1u]);
}

/* =========================================================================
 * String / Path Utilities
 * ========================================================================= */
static u32 rs_strlen(const char *s) { u32 n = 0u; while (s[n]) n++; return n; }
static int rs_str_cmp(const char *a, const char *b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (int)(u8)*a - (int)(u8)*b;
}
static u32 rs_fnv1a_str(const char *s) {
    u32 h = 2166136261u;
    for (; *s; s++) { h ^= (u32)(u8)(*s); h *= 16777619u; }
    return h;
}
static int rs_is_arw_name(const char *nm) {
    u32 n = rs_strlen(nm);
    if (n < 5u || nm[n - 4u] != '.') return 0;
    return (((u8)nm[n - 3u] & ~0x20u) == 'A' && ((u8)nm[n - 2u] & ~0x20u) == 'R' && ((u8)nm[n - 1u] & ~0x20u) == 'W');
}
static void rs_join_path(char *dst, u32 cap, const char *a, const char *b) {
    u32 p = 0u;
    for (u32 i = 0u; a[i] && p + 2u < cap; i++) dst[p++] = a[i];
    if (p > 0u && dst[p - 1u] != '/' && p + 2u < cap) dst[p++] = '/';
    for (u32 i = 0u; b[i] && p + 1u < cap; i++) dst[p++] = b[i];
    dst[p] = '\0';
}
static void rs_fmt_digits(char *dst, u32 val, u32 width) {
    for (u32 k = width; k > 0u; k--) { dst[k - 1u] = (char)('0' + (val % 10u)); val /= 10u; }
}
static const char *rs_zstr_nth(const char *tbl, u32 idx) {
    while (idx > 0u) { while (*tbl != '\0') tbl++; tbl++; idx--; }
    return tbl;
}

/* =========================================================================
 * Strict 0-NAND Ver. 2.01 libInfraFsys.so SD Abstraction (<= 3 FDs Hard Cap!)
 * POSIX fallback ONLY when libInfraFsys.so is absent (host/QEMU).
 * ========================================================================= */
struct rs_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

struct rs_sd_file {
    void *fh;
    int   fd;
    u8    is_fsys;
    u8    is_open;
};

static int rs_pfx(const char *s, const char *p) {
    while (*p) { if (*s++ != *p++) return 0; }
    return 1;
}

static int rs_is_forbidden_nand_dev_name(const char *s) {
    return (s && rs_pfx(s, "/dev/nflash")) ? 1 : 0;
}

static int rs_is_removable_sd_dev_name(const char *s) {
    if (!s || rs_is_forbidden_nand_dev_name(s)) return 0;
    if (rs_pfx(s, "/nondev/rm") && s[10] >= '0' && s[10] <= '3' && s[11] == '\0') return 1;
    if (!rs_pfx(s, "/dev/")) return 0;
    s += 5;
    if (rs_pfx(s, "mmc") && s[3] >= 'a' && s[3] <= 'e') return 1;
    if (rs_pfx(s, "ms") && (s[2] == '\0' || rs_pfx(s + 2, "sdadp"))) return 1;
    if (rs_pfx(s, "sd") && s[2] >= 'a' && s[2] <= 'd' && s[3] == '\0') return 1;
    return (rs_pfx(s, "sxs_blk") || rs_pfx(s, "nvme") || rs_pfx(s, "usb_ext")) ? 1 : 0;
}

static char rs_norm_sd_drive(int raw_letter, u32 mount_mask, int have_mask) {
    char c = (char)(raw_letter & 0xFF);
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return 0;
    if (have_mask && ((mount_mask >> (u32)(c - 'A')) & 1u) == 0u) return 0;
    return c;
}

static void *rs_plt_fallback(u64 plt_off) {
    if (!rs_cetus_ready() || plt_off == 0ULL) return (void *)0;
    const volatile u32 *p = (const volatile u32 *)(H.base + plt_off);
    if (p[3] != 0xD61F0220u) return (void *)0;
    return (void *)(H.base + plt_off);
}

__attribute__((noinline))
static void rs_fsys_init(volatile struct rs_data *d) {
    if (d->fsys_inited) return;
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0"
        "Fsys_FindNext\0"       "Fsys_Open\0"           "Fsys_Close\0"
        "Fsys_Read\0"           "Fsys_Write\0"          "Fsys_Seek\0"
        "Fsys_Flush\0"          "Fsys_FlushVolume\0"    "Fsys_Mkdir\0"
        "Fsys_Rename\0"         "Fsys_Remove\0";
    static const u32 plt_offs[14] = {
        0u,
        (u32)APPFW_PLT_FSYS_GET_DRV,
        (u32)APPFW_PLT_FSYS_FIND_FIRST,
        (u32)APPFW_PLT_FSYS_FIND_NEXT,
        (u32)APPFW_PLT_FSYS_OPEN,
        (u32)APPFW_PLT_FSYS_CLOSE,
        (u32)APPFW_PLT_FSYS_READ,
        (u32)APPFW_PLT_FSYS_WRITE,
        (u32)APPFW_PLT_FSYS_SEEK,
        0u,
        0u,
        (u32)APPFW_PLT_FSYS_MKDIR,
        (u32)APPFW_PLT_FSYS_RENAME,
        (u32)APPFW_PLT_FSYS_REMOVE,
    };
    for (u32 i = 0u; i < 14u; i++) {
        void *fn = rs_safe_dlsym(rs_zstr_nth(syms_z, i));
        if (!fn && plt_offs[i] != 0u) fn = rs_plt_fallback((u64)plt_offs[i]);
        d->fsys_fn[i] = fn;
    }
    /* Strict 0-NAND rule: require Fsys_GetDriveLetter (fn[1]) + complete Fsys_* core
     * (Fsys_GetMountDrives fn[0], Fsys_Flush fn[9], Fsys_FlushVolume fn[10] are optional!) */
    d->fsys_avail = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                     d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[6] && d->fsys_fn[7] &&
                     d->fsys_fn[8] && d->fsys_fn[12]) ? 1u : 0u;
    d->fsys_inited = 1u;
}

__attribute__((noinline))
static const char *rs_find_dcim_root(volatile struct rs_data *d) {
    /* Verified Ver. 2.01 Sony-native media_slots (0x07E5D0F8, mtype 3=SD/MS or 9=CFexpress)
     * + full 27-entry non-NAND libInfraFsys.so m_deviceFileInfo fallback (0 /dev/nflash* NAND!). */
    static const char sd_sufs_z[] =
        "mmcaa\0" "mmca\0" "mmcab\0" "mmcac\0" "mmcad\0"
        "mmcba\0" "mmcb\0" "mmcbb\0" "mmcbc\0" "mmcbd\0"
        "mmcca\0" "mmcc\0" "mmccb\0" "mmccc\0" "mmccd\0"
        "ms\0"    "mssdadp0\0" "mssdadp1\0"
        "sda\0"   "sdb\0"  "sdc\0"   "sdd\0"
        "sxs_blk0\0" "sxs_blk1\0" "nvme0n1\0" "nvme1n1\0" "nvme2n1\0";
    rs_fsys_init(d);
    if (d->fsys_avail) {
        int have_mask = (d->fsys_fn[0] != (void *)0) ? 1 : 0;
        u32 mask = have_mask ? ((u32 (*)(void))d->fsys_fn[0])() : 0u;
        int (*get_drv)(const char *) = (int (*)(const char *))d->fsys_fn[1];
        char drv = 0, cand_drv = 0;

        /* Tier 1 + Tier 3 candidate in one compact 3-slot pass over Sony media_slots (0x07E5D0F8) */
        if (rs_prologue_ok(H.base, APPFW_GETTER_MEDIA_SLOTS, G_MEDIA_SLOTS, 5u)) {
            const volatile u8 *slots = (const volatile u8 *)(H.base + APPFW_MEDIA_SLOTS_OFF);
            int slot_chk_mask = (have_mask && mask != 0u) ? 1 : 0;
            for (u32 s = 0u; s < 3u; s++) {
                const volatile u8 *ent = slots + s * 0x70u;
                char sdev[24];
                for (u32 j = 0u; j < 21u; j++) {
                    sdev[j] = (char)ent[4u + j];
                    if (sdev[j] == '\0') break;
                }
                sdev[21] = '\0';
                if (rs_is_forbidden_nand_dev_name(sdev)) continue;
                char sd = rs_norm_sd_drive((int)ent[0x19u], mask, slot_chk_mask);
                if (sd == 0) continue;
                u32 mtype = *(const volatile u32 *)(ent + 0x1cu);
                u32 st28  = *(const volatile u32 *)(ent + 0x28u);
                if (mtype == 3u || mtype == 9u || rs_is_removable_sd_dev_name(sdev)) {
                    drv = sd;
                    break;
                } else if (cand_drv == 0 && (mtype != 0u || st28 != 0u || sdev[0] != '\0')) {
                    cand_drv = sd;
                }
            }
        }
        /* Tier 2: Ver. 2.01 /nondev/rm2..3 + 27-entry /dev/ non-NAND m_deviceFileInfo probe */
        if (drv == 0 && get_drv) {
            static const char rm_devs_z[] = "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0";
            for (u32 i = 0u; i < 3u && drv == 0; i++) {
                drv = rs_norm_sd_drive(get_drv(rs_zstr_nth(rm_devs_z, i)), mask, have_mask);
            }
            char devp[20];
            devp[0] = '/'; devp[1] = 'd'; devp[2] = 'e'; devp[3] = 'v'; devp[4] = '/';
            for (u32 i = 0u; i < 27u && drv == 0; i++) {
                const char *suf = rs_zstr_nth(sd_sufs_z, i);
                u32 k = 0u;
                while (suf[k] && k < 14u) { devp[5u + k] = suf[k]; k++; }
                devp[5u + k] = '\0';
                drv = rs_norm_sd_drive(get_drv(devp), mask, have_mask);
                if (drv != 0) break;
            }
        }
        if (drv == 0) drv = cand_drv;
        d->fsys_drv = (u32)(u8)drv;
        if (drv == 0) return (const char *)0; /* FAIL CLOSED: 0 NAND, NEVER fallback to /mnt/sd*! */
        rs_copy((void *)d->dcim_root_buf, "A:/DCIM", 8u);
        d->dcim_root_buf[0] = drv;
        return (const char *)d->dcim_root_buf;
    }
    /* POSIX fallback strictly ONLY when libInfraFsys.so absent (host/QEMU)! */
    static const char cands_z[] = "/mnt/sd/DCIM\0/mnt/sd0/DCIM\0/mnt/sd1/DCIM\0";
    for (u32 i = 0u; i < 3u; i++) {
        const char *c = rs_zstr_nth(cands_z, i);
        i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)c, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
        if (fd >= 0) {
            (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
            rs_copy((void *)d->dcim_root_buf, c, rs_strlen(c) + 1u);
            return (const char *)d->dcim_root_buf;
        }
    }
    return (const char *)0;
}

__attribute__((noinline))
static int rs_sd_open_ex(volatile struct rs_data *d, const char *path, struct rs_sd_file *out,
                         u32 fsys_fl, i64 posix_fl, i64 posix_mode) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= RS_MAX_OPEN_FDS) { d->err = RS_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, fsys_fl) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)path, posix_fl, posix_mode, 0, 0);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

static int rs_sd_open_ro(volatile struct rs_data *d, const char *path, struct rs_sd_file *out) {
    return rs_sd_open_ex(d, path, out, RS_FSYS_O_RDONLY, RS_O_RDONLY, 0);
}

static int rs_sd_open_wr_new(volatile struct rs_data *d, const char *path, struct rs_sd_file *out) {
    return rs_sd_open_ex(d, path, out, RS_FSYS_O_WR_NEW, RS_O_WR_NEW, 0644);
}

static void rs_sd_close(volatile struct rs_data *d, struct rs_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) (void)((int (*)(void *))d->fsys_fn[5])(f->fh);
    else            (void)rs_sc(RS_NR_CLOSE, f->fd, 0, 0, 0, 0, 0);
    f->fh = (void *)0; f->fd = -1; f->is_open = 0u;
    if (d->open_fds > 0u) __atomic_sub_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
}

static i64 rs_sd_file_size(volatile struct rs_data *d, struct rs_sd_file *f) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        if (((int (*)(void *, i64, int, u64 *))d->fsys_fn[8])(f->fh, 0, 2 /* SEEK_END */, &pos) != 0) return -1;
        return (i64)pos;
    }
    return rs_sc(RS_NR_LSEEK, f->fd, 0, 2, 0, 0, 0);
}

static int rs_sd_pread_exact(volatile struct rs_data *d, struct rs_sd_file *f, void *buf, u64 len, u64 off) {
    u8 *p = (u8 *)buf;
    if (f->is_fsys) {
        u64 npos = 0ULL;
        if (((int (*)(void *, i64, int, u64 *))d->fsys_fn[8])(f->fh, (i64)off, 0 /* SEEK_SET */, &npos) != 0) return 0;
        u64 done = 0ULL;
        while (done < len) {
            u64 rem = len - done;
            int chunk = (rem > RS_FSYS_CHUNK_MAX) ? (int)RS_FSYS_CHUNK_MAX : (int)rem;
            int r = ((int (*)(void *, void *, int))d->fsys_fn[6])(f->fh, p + done, chunk);
            if (r <= 0) return 0;
            done += (u64)r;
        }
        return 1;
    }
    u64 done = 0ULL;
    while (done < len) {
        i64 r = rs_sc(RS_NR_PREAD64, f->fd, (i64)(p + done), (i64)(len - done), (i64)(off + done), 0, 0);
        if (r <= 0) return 0;
        done += (u64)r;
    }
    return 1;
}

static int rs_sd_write_exact(volatile struct rs_data *d, struct rs_sd_file *f, const void *buf, u64 len) {
    const u8 *p = (const u8 *)buf;
    u64 done = 0ULL;
    while (done < len) {
        if (f->is_fsys) {
            u64 rem = len - done;
            int chunk = (rem > RS_FSYS_CHUNK_MAX) ? (int)RS_FSYS_CHUNK_MAX : (int)rem;
            int w = ((int (*)(void *, const void *, int))d->fsys_fn[7])(f->fh, p + done, chunk);
            if (w <= 0) return 0;
            done += (u64)w;
        } else {
            i64 w = rs_sc(RS_NR_WRITE, f->fd, (i64)(p + done), (i64)(len - done), 0, 0, 0);
            if (w <= 0) return 0;
            done += (u64)w;
        }
    }
    return 1;
}

static void rs_sd_flush(volatile struct rs_data *d, struct rs_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) { if (d->fsys_fn[9]) (void)((int (*)(void *))d->fsys_fn[9])(f->fh); }
    else            (void)rs_sc(RS_NR_FSYNC, f->fd, 0, 0, 0, 0, 0);
}

static void rs_sd_flush_vol_or_dir(volatile struct rs_data *d, const char *dir_path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[10] && d->fsys_drv != 0u) (void)((int (*)(char))d->fsys_fn[10])((char)d->fsys_drv);
        return;
    }
    if (!dir_path) return;
    i64 dfd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)dir_path, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
    if (dfd >= 0) { (void)rs_sc(RS_NR_FSYNC, dfd, 0, 0, 0, 0, 0); (void)rs_sc(RS_NR_CLOSE, dfd, 0, 0, 0, 0, 0); }
}

static void rs_sd_mkdir(volatile struct rs_data *d, const char *dir_path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[11]) (void)((int (*)(const char *))d->fsys_fn[11])(dir_path);
    } else {
        (void)rs_sc(RS_NR_MKDIRAT, RS_AT_FDCWD, (i64)dir_path, 0755, 0, 0, 0);
    }
}

static void rs_sd_remove(volatile struct rs_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[13]) (void)((int (*)(const char *))d->fsys_fn[13])(path);
    } else {
        (void)rs_sc(RS_NR_UNLINKAT, RS_AT_FDCWD, (i64)path, 0, 0, 0, 0);
    }
}

/* CRITICAL Ver. 2.01 contract: Fsys_Rename takes BASENAME ONLY as arg 2! */
static int rs_sd_rename_atomic(volatile struct rs_data *d, const char *tmp_full, const char *dst_full) {
    if (d->fsys_avail) {
        const char *base = rs_fsys_basename_only(dst_full);
        if (!base) return 0;
        return (((int (*)(const char *, const char *))d->fsys_fn[12])(tmp_full, base) == 0) ? 1 : 0;
    }
    return (rs_sc(RS_NR_RENAMEAT, RS_AT_FDCWD, (i64)tmp_full, RS_AT_FDCWD, (i64)dst_full, 0, 0) == 0) ? 1 : 0;
}

typedef void (*rs_dir_cb_t)(volatile struct rs_data *d, const char *name, u8 is_dir, void *ctx);

__attribute__((noinline))
static void rs_sd_foreach_dir(volatile struct rs_data *d, const char *dir_path, rs_dir_cb_t cb, void *ctx) {
    if (!dir_path || !cb) return;
    if (d->fsys_avail) {
        char pat[112];
        rs_join_path(pat, sizeof(pat), dir_path, "*");
        u8 *fctx = (u8 *)d->dir_io.fsys_find_ctx;
        if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, RS_FSYS_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 4096u; g++) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                if (nm && nm[0] != '\0') cb(d, nm, is_dir, ctx);
                if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
            }
        }
        return;
    }
    i64 fd = rs_sc(RS_NR_OPENAT, RS_AT_FDCWD, (i64)dir_path, RS_O_RDONLY | RS_O_DIRECTORY, 0, 0, 0);
    if (fd < 0) return;
    for (;;) {
        i64 nr = rs_sc(RS_NR_GETDENTS64, fd, (i64)d->dir_io.dirent_buf, 4096, 0, 0, 0);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct rs_linux_dirent64 *de = (const struct rs_linux_dirent64 *)((const u8 *)d->dir_io.dirent_buf + pos);
            cb(d, de->d_name, (de->d_type == 4u) ? 1u : 0u, ctx);
            if (de->d_reclen == 0u) break;
            pos += de->d_reclen;
        }
    }
    (void)rs_sc(RS_NR_CLOSE, fd, 0, 0, 0, 0, 0);
}

/* =========================================================================
 * Reboot-Safe Sequence Scan & DCIM .ARW Scanner (Fsys_* + POSIX fallback)
 * ========================================================================= */
static void rs_cb_scan_103(volatile struct rs_data *d, const char *nm, u8 is_dir, void *ctx) {
    (void)is_dir; (void)ctx;
    u32 v = 0u;
    if (rs_parse_rawn_seq(nm, &v) && v > d->out_seq) d->out_seq = v;
    if (rs_parse_hdr_seq(nm, &v)  && v > d->hdr_seq) d->hdr_seq = v;
}
static void rs_cb_scan_104(volatile struct rs_data *d, const char *nm, u8 is_dir, void *ctx) {
    (void)is_dir; (void)ctx;
    u32 v = 0u;
    if (rs_parse_cdng_seq(nm, &v) && v > d->cdng_clip_seq) d->cdng_clip_seq = v;
}
static void rs_cb_scan_109(volatile struct rs_data *d, const char *nm, u8 is_dir, void *ctx) {
    (void)is_dir; (void)ctx;
    u32 v = 0u;
    if (rs_parse_pxsh_seq(nm, &v) && v > d->pxsh_seq) d->pxsh_seq = v;
}

static void rs_init_seq_from_sd(volatile struct rs_data *d, const char *dcim_root) {
    if (!dcim_root || d->seq_scanned != 0u) return;
    rs_sync_from_csnp_peer(d);
    char dir_p[96];
    rs_join_path(dir_p, sizeof(dir_p), dcim_root, RS_OUT_DIR_NAME);
    rs_sd_foreach_dir(d, dir_p, rs_cb_scan_103, (void *)0);
    rs_join_path(dir_p, sizeof(dir_p), dcim_root, RS_CDNG_DIR_NAME);
    rs_sd_foreach_dir(d, dir_p, rs_cb_scan_104, (void *)0);
    rs_join_path(dir_p, sizeof(dir_p), dcim_root, RS_PXSH_DIR_NAME);
    rs_sd_foreach_dir(d, dir_p, rs_cb_scan_109, (void *)0);
    d->seq_scanned = 1u;
}

struct rs_dir_collect_ctx { u32 n_dirs; };
static void rs_cb_collect_dcim_dirs(volatile struct rs_data *d, const char *nm, u8 is_dir, void *ctx) {
    (void)is_dir;
    struct rs_dir_collect_ctx *c = (struct rs_dir_collect_ctx *)ctx;
    if (rs_is_excluded_dcim_dir(nm)) return;
    char cand[32];
    u32 k = 0u; while (nm[k] && k < 31u) { cand[k] = nm[k]; k++; } cand[k] = '\0';
    if (c->n_dirs < 16u) {
        rs_copy((void *)d->scan_dirs[c->n_dirs], cand, 32u);
        c->n_dirs++;
    } else {
        u32 min_i = 0u;
        for (u32 i = 1u; i < 16u; i++) {
            if (rs_str_cmp((const char *)d->scan_dirs[i], (const char *)d->scan_dirs[min_i]) < 0) min_i = i;
        }
        if (rs_str_cmp(cand, (const char *)d->scan_dirs[min_i]) > 0) rs_copy((void *)d->scan_dirs[min_i], cand, 32u);
    }
}

struct rs_arw_collect_ctx { const char *sub_path; const char *after_path; u32 max_n; u32 cnt; };
static void rs_cb_collect_arws(volatile struct rs_data *d, const char *nm, u8 is_dir, void *ctx) {
    struct rs_arw_collect_ctx *c = (struct rs_arw_collect_ctx *)ctx;
    if (is_dir || !rs_is_arw_name(nm)) return;
    char full[128];
    rs_join_path(full, 128u, c->sub_path, nm);
    if (!rs_arw_path_is_newer(full, c->after_path)) return;
    if (c->cnt < c->max_n) {
        rs_copy((void *)d->scan_paths[c->cnt], full, 128u);
        c->cnt++;
    } else {
        u32 min_i = 0u;
        for (u32 i = 1u; i < c->cnt; i++) {
            if (rs_str_cmp((const char *)d->scan_paths[i], (const char *)d->scan_paths[min_i]) < 0) min_i = i;
        }
        if (rs_str_cmp(full, (const char *)d->scan_paths[min_i]) > 0) rs_copy((void *)d->scan_paths[min_i], full, 128u);
    }
}

static u32 rs_scan_latest_dcim_arws(volatile struct rs_data *d, const char *dcim_root,
                                    u32 max_n, const char *after_path) {
    if (!dcim_root || max_n == 0u) return 0u;
    if (max_n > RS_CDNG_MAX_FRAMES) max_n = RS_CDNG_MAX_FRAMES;

    struct rs_dir_collect_ctx dctx = { 0u };
    rs_sd_foreach_dir(d, dcim_root, rs_cb_collect_dcim_dirs, &dctx);
    if (dctx.n_dirs == 0u) return 0u;

    for (u32 i = 1u; i < dctx.n_dirs; i++) {
        char key[32]; rs_copy(key, (const void *)d->scan_dirs[i], 32u);
        u32 j = i;
        while (j > 0u && rs_str_cmp((const char *)d->scan_dirs[j - 1u], key) < 0) {
            rs_copy((void *)d->scan_dirs[j], (const void *)d->scan_dirs[j - 1u], 32u);
            j--;
        }
        rs_copy((void *)d->scan_dirs[j], key, 32u);
    }

    struct rs_arw_collect_ctx actx = { (const char *)0, after_path, max_n, 0u };
    for (u32 di = 0u; di < dctx.n_dirs && actx.cnt == 0u; di++) {
        char sub_path[96];
        rs_join_path(sub_path, 96u, dcim_root, (const char *)d->scan_dirs[di]);
        actx.sub_path = sub_path;
        rs_sd_foreach_dir(d, sub_path, rs_cb_collect_arws, &actx);
    }

    for (u32 i = 1u; i < actx.cnt; i++) {
        char key[128]; rs_copy(key, (const void *)d->scan_paths[i], 128u);
        u32 j = i;
        while (j > 0u && rs_str_cmp((const char *)d->scan_paths[j - 1u], key) > 0) {
            rs_copy((void *)d->scan_paths[j], (const void *)d->scan_paths[j - 1u], 128u);
            j--;
        }
        rs_copy((void *)d->scan_paths[j], key, 128u);
    }
    return actx.cnt;
}

static u32 rs_wait_sd_burst_flush(volatile struct rs_data *d, const char *dcim_root,
                                  u32 expected_n, const char *after_path) {
    if (!dcim_root || expected_n == 0u) return 0u;
    d->hud.phase = RS_PHASE_FLUSHING_SD;
    rs_toast("RAW LAB \xC2\xB7 FLUSHING SD...", UX_PRIO_INFO, UX_ACCENT_GOLD, 1800u);

    rs_flush_poll_init((struct rs_flush_poll *)&d->flush, expected_n);
    u32 found = 0u, zero_idle = 0u;
    for (;;) {
        if (rs_should_preempt(d)) return 0u;
        found = rs_scan_latest_dcim_arws(d, dcim_root, expected_n, after_path);
        u64 size_sum = 0ULL;
        u32 ready_cnt = 0u;
        for (u32 i = 0u; i < found; i++) {
            struct rs_sd_file sf;
            if (rs_sd_open_ro(d, (const char *)d->scan_paths[i], &sf)) {
                i64 fsz = rs_sd_file_size(d, &sf);
                rs_sd_close(d, &sf);
                if (fsz >= 65536) { size_sum += (u64)fsz; ready_cnt++; }
            }
        }
        u32 newest_h = (found > 0u) ? rs_fnv1a_str((const char *)d->scan_paths[found - 1u]) : 0u;
        u32 st = rs_read_u32_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
        u32 fstate = rs_flush_poll_step((struct rs_flush_poll *)&d->flush, st, ready_cnt, size_sum,
                                        newest_h, rs_should_preempt(d) ? 1u : 0u);
        d->flush_polls++;
        d->hud.done_frames = ready_cnt;
        if (fstate == RS_FLUSH_READY) return found;
        if (fstate == RS_FLUSH_CANCELLED) return 0u;
        if (fstate == RS_FLUSH_TIMEOUT) return found;
        if (st == 0u && ready_cnt == 0u) {
            zero_idle++;
            if (zero_idle >= 100u) return 0u; /* 5s idle with 0 new ARWs -> JPEG-only! */
        } else {
            zero_idle = 0u;
        }
        rs_sleep_ms(RS_TICK_MS);
    }
}

/* =========================================================================
 * Bounded <= 2 FD Single-Source Band / Strip Readers (Never > 3 Open FDs!)
 * ========================================================================= */
static int rs_sd_pread_band_shifted_path(volatile struct rs_data *d, const char *path,
                                         u32 strip_offset, u32 ref_w, u32 ref_h,
                                         u32 y0, u32 bh, i32 dy, u16 *dst_band) {
    struct rs_sd_file sf;
    if (!rs_sd_open_ro(d, path, &sf)) return 0;
    dy &= ~1;
    u64 row_bytes = (u64)ref_w * 2ULL;
    i32 sy0 = (i32)y0 + dy;
    i32 sy1 = sy0 + (i32)bh;
    int ok = 1;

    if (sy0 >= 0 && sy1 <= (i32)ref_h) {
        ok = rs_sd_pread_exact(d, &sf, dst_band, (u64)bh * row_bytes, (u64)strip_offset + (u64)(u32)sy0 * row_bytes);
    } else {
        i32 r_lo = (sy0 < 0) ? 0 : sy0;
        i32 r_hi = (sy1 > (i32)ref_h) ? (i32)ref_h : sy1;
        if (r_hi > r_lo) {
            u32 dst_r = (u32)(r_lo - sy0), n_rows = (u32)(r_hi - r_lo);
            ok = rs_sd_pread_exact(d, &sf, dst_band + (u64)dst_r * (u64)ref_w, (u64)n_rows * row_bytes,
                                   (u64)strip_offset + (u64)(u32)r_lo * row_bytes);
        }
        for (u32 r = 0u; r < bh && ok; r++) {
            i32 sy = sy0 + (i32)r;
            if (sy < 0) {
                u32 sr = (y0 + r) & 1u;
                ok = rs_sd_pread_exact(d, &sf, dst_band + (u64)r * (u64)ref_w, row_bytes,
                                       (u64)strip_offset + (u64)sr * row_bytes);
            } else if (sy >= (i32)ref_h) {
                u32 sr = (ref_h - 2u) + ((y0 + r) & 1u);
                ok = rs_sd_pread_exact(d, &sf, dst_band + (u64)r * (u64)ref_w, row_bytes,
                                       (u64)strip_offset + (u64)sr * row_bytes);
            }
        }
    }
    rs_sd_close(d, &sf);
    return ok;
}

static int rs_sd_pread_superpixel_tile(volatile struct rs_data *d, const char *path,
                                       u32 strip_offset, u32 ref_w,
                                       u32 x0_even, u32 y0_even, u32 pw, u32 ph,
                                       u16 *band_tmp, u32 band_rows, u16 *out_tile) {
    struct rs_sd_file sf;
    if (!rs_sd_open_ro(d, path, &sf)) return 0;
    u64 row_bytes = (u64)ref_w * 2ULL;
    u32 chunk_super = band_rows >> 1;
    if (chunk_super < 1u) chunk_super = 1u;
    int ok = 1;
    for (u32 v0 = 0u; v0 < ph && ok; v0 += chunk_super) {
        u32 vh = (v0 + chunk_super <= ph) ? chunk_super : (ph - v0);
        u64 roff = (u64)strip_offset + (u64)(y0_even + v0 * 2u) * row_bytes;
        if (!rs_sd_pread_exact(d, &sf, band_tmp, (u64)(vh * 2u) * row_bytes, roff)) { ok = 0; break; }
        for (u32 v = 0u; v < vh; v++) {
            const u16 *r0 = band_tmp + (u64)(v * 2u) * (u64)ref_w + x0_even;
            const u16 *r1 = r0 + ref_w;
            u16 *prow = out_tile + (v0 + v) * pw;
            for (u32 u = 0u; u < pw; u++) {
                u32 s = (u32)r0[u * 2u] + (u32)r0[u * 2u + 1u] + (u32)r1[u * 2u] + (u32)r1[u * 2u + 1u] + 2u;
                prow[u] = (u16)(s >> 2);
            }
        }
    }
    rs_sd_close(d, &sf);
    return ok;
}

/* Validate up to max_frames uncompressed 14-bit ARWs with strictly <= 1 FD open at a time! */
static u32 rs_validate_arw_headers(volatile struct rs_data *d, u32 found, u32 max_frames,
                                   u32 *out_ref_w, u32 *out_ref_h, u32 *out_comp_skip) {
    *out_ref_w = 0u; *out_ref_h = 0u; *out_comp_skip = 0u;
    if (max_frames > RS_MAX_FRAMES) max_frames = RS_MAX_FRAMES;
    u8 *hdr_buf = (u8 *)rs_anon_mmap(d, RS_ARW_HDR_PROBE_BYTES);
    if (!hdr_buf) return 0xFFFFFFFFu;

    u32 n_valid = 0u;
    for (u32 i = 0u; i < found && n_valid < max_frames; i++) {
        if (rs_should_preempt(d)) break;
        struct rs_sd_file sf;
        if (!rs_sd_open_ro(d, (const char *)d->scan_paths[i], &sf)) continue;
        i64 fsz = rs_sd_file_size(d, &sf);
        u64 rd_n = (fsz > 64) ? (((u64)fsz < RS_ARW_HDR_PROBE_BYTES) ? (u64)fsz : RS_ARW_HDR_PROBE_BYTES) : 0ULL;
        int got = (rd_n >= 64ULL) ? rs_sd_pread_exact(d, &sf, hdr_buf, rd_n, 0ULL) : 0;
        rs_sd_close(d, &sf);
        if (!got) continue;

        struct rs_arw_info info;
        u32 rc = rs_arw_parse_header(hdr_buf, (u32)rd_n, (u64)fsz, &info);
        if (rc != RS_OK) {
            if (rc == RS_ERR_UNSUP_COMP) { d->comp_skipped++; (*out_comp_skip)++; }
            continue;
        }
        if (info.wb_from_sr2) d->sr2_wb_hits++;
        if (n_valid == 0u) {
            *out_ref_w = info.width;
            *out_ref_h = info.height;
        } else if (info.width != *out_ref_w || info.height != *out_ref_h) {
            continue;
        }
        d->valid_idx[n_valid] = (u8)i;
        rs_copy((void *)&d->arw_infos[n_valid], &info, (u32)sizeof(info));
        n_valid++;
    }
    rs_anon_munmap(d, hdr_buf, RS_ARW_HDR_PROBE_BYTES);
    return n_valid;
}

/* =========================================================================
 * Pipeline 1: Multi-Frame RAW NR & Handheld 8f Align -> /DCIM/103RAWN/RAWNxxxx.DNG
 * ========================================================================= */
static u32 rs_stream_stack_arws_to_dng(volatile struct rs_data *d, const char *dcim_root,
                                       u32 found, u32 do_align) {
    u32 ref_w = 0u, ref_h = 0u, job_comp_skip = 0u;
    u32 n_valid = rs_validate_arw_headers(d, found, RS_MAX_FRAMES, &ref_w, &ref_h, &job_comp_skip);
    if (n_valid == 0xFFFFFFFFu) return RS_ERR_MMAP_FAIL;
    if (n_valid == 0u) {
        rs_toast("RAW LAB \xC2\xB7 SET UNCOMPRESSED RAW", UX_PRIO_ACTION, UX_ACCENT_WARN, 3500u);
        return (job_comp_skip > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    u32 band_rows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
    band_rows &= ~1u; if (band_rows < 2u) band_rows = 2u;
    u64 scratch_sz = rs_stack_scratch_bytes(ref_w, band_rows);
    u8 *scratch = (u8 *)rs_anon_mmap(d, scratch_sz);
    if (!scratch) return RS_ERR_MMAP_FAIL;

    u64 band_px = (u64)ref_w * (u64)band_rows;
    u64 acc_sz  = (band_px * 4ULL + 63ULL) & ~63ULL;
    u64 ref_sz  = (band_px * 2ULL + 63ULL) & ~63ULL;
    u64 cur_sz  = (band_px * 2ULL + 63ULL) & ~63ULL;
    u32 *acc_band  = (u32 *)scratch;
    u16 *ref_band  = (u16 *)(scratch + acc_sz);
    u16 *cur_band  = (u16 *)(scratch + acc_sz + ref_sz);
    u8  *wacc_band = (u8  *)(scratch + acc_sz + ref_sz + cur_sz);

    for (u32 f = 0u; f < n_valid; f++) rs_zero((void *)&d->shifts[f], (u32)sizeof(d->shifts[f]));

    if (do_align && n_valid > 1u && ref_w >= 48u && ref_h >= 48u && !rs_should_preempt(d)) {
        d->hud.phase = RS_PHASE_ALIGNING;
        d->align_runs++;
        u16 *ref_s2 = (u16 *)scratch;
        u16 *cur_s2 = ref_s2 + (RS_ALIGN_PATCH_MAX * RS_ALIGN_PATCH_MAX);
        u16 *ref_s4 = cur_s2 + (RS_ALIGN_PATCH_MAX * RS_ALIGN_PATCH_MAX);
        u16 *cur_s4 = ref_s4 + ((RS_ALIGN_PATCH_MAX / 2u) * (RS_ALIGN_PATCH_MAX / 2u));

        if (ref_w >= 768u && ref_h >= 768u) {
            const u32 pw = RS_ALIGN_PATCH_MAX, ph = RS_ALIGN_PATCH_MAX, tw = pw * 2u, th = ph * 2u;
            i32 tile_dx[RS_MAX_FRAMES][9], tile_dy[RS_MAX_FRAMES][9];
            for (u32 ty = 0u; ty < 3u && !rs_should_preempt(d); ty++) {
                u32 cy = (ref_h * (ty + 1u)) / 4u;
                u32 y0 = (cy > th / 2u) ? (cy - th / 2u) : 0u;
                if (y0 + th > ref_h) y0 = ref_h - th;
                y0 &= ~1u;
                for (u32 tx = 0u; tx < 3u && !rs_should_preempt(d); tx++) {
                    u32 cx = (ref_w * (tx + 1u)) / 4u;
                    u32 x0 = (cx > tw / 2u) ? (cx - tw / 2u) : 0u;
                    if (x0 + tw > ref_w) x0 = ref_w - tw;
                    x0 &= ~1u;
                    (void)rs_sd_pread_superpixel_tile(d, (const char *)d->scan_paths[d->valid_idx[0]],
                                                      d->arw_infos[0].strip_offset, ref_w, x0, y0, pw, ph, cur_band, band_rows, ref_s2);
                    u32 tidx = ty * 3u + tx;
                    for (u32 f = 1u; f < n_valid && !rs_should_preempt(d); f++) {
                        (void)rs_sd_pread_superpixel_tile(d, (const char *)d->scan_paths[d->valid_idx[f]],
                                                          d->arw_infos[f].strip_offset, ref_w, x0, y0, pw, ph, cur_band, band_rows, cur_s2);
                        struct rs_shift sh = rs_align_tile_c2f(ref_s2, cur_s2, pw, ph, ref_s4, cur_s4, RS_ALIGN_MAX_C4);
                        tile_dx[f][tidx] = sh.dx; tile_dy[f][tidx] = sh.dy;
                    }
                }
            }
            for (u32 f = 1u; f < n_valid; f++) {
                i32 mdx = rs_median9_i32(tile_dx[f]) & ~1, mdy = rs_median9_i32(tile_dy[f]) & ~1;
                d->shifts[f].dx = mdx; d->shifts[f].dy = mdy;
                d->hud.last_dx = mdx; d->hud.last_dy = mdy; d->hud.done_frames = f + 1u;
            }
        } else {
            u32 pw = (ref_w / 2u) & ~3u; if (pw > RS_ALIGN_PATCH_MAX) pw = RS_ALIGN_PATCH_MAX;
            u32 ph = (ref_h / 2u) & ~3u; if (ph > RS_ALIGN_PATCH_MAX) ph = RS_ALIGN_PATCH_MAX;
            u32 x0 = ((ref_w - pw * 2u) / 2u) & ~1u, y0 = ((ref_h - ph * 2u) / 2u) & ~1u;
            (void)rs_sd_pread_superpixel_tile(d, (const char *)d->scan_paths[d->valid_idx[0]],
                                              d->arw_infos[0].strip_offset, ref_w, x0, y0, pw, ph, cur_band, band_rows, ref_s2);
            for (u32 f = 1u; f < n_valid && !rs_should_preempt(d); f++) {
                (void)rs_sd_pread_superpixel_tile(d, (const char *)d->scan_paths[d->valid_idx[f]],
                                                  d->arw_infos[f].strip_offset, ref_w, x0, y0, pw, ph, cur_band, band_rows, cur_s2);
                struct rs_shift sh = rs_align_tile_c2f(ref_s2, cur_s2, pw, ph, ref_s4, cur_s4, 8);
                d->shifts[f].dx = sh.dx; d->shifts[f].dy = sh.dy;
                d->hud.last_dx = sh.dx; d->hud.last_dy = sh.dy; d->hud.done_frames = f + 1u;
            }
        }
    }

    d->hud.phase = RS_PHASE_STACKING_DNG;
    u32 use_ghost = (do_align && n_valid > 1u && ((d->v3_flags & RS_V3_FLAG_GHOST_REJECT) != 0u)) ? 1u : 0u;
    struct rs_dng_params dp;
    rs_zero(&dp, (u32)sizeof(dp));
    dp.width = ref_w; dp.height = ref_h;
    dp.black_level = d->arw_infos[0].black_level;
    dp.white_level = d->arw_infos[0].white_level;
    for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = d->arw_infos[0].cfa_pattern[k];
    if (d->arw_infos[0].has_neutral) for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = d->arw_infos[0].as_shot_neutral[k];

    u32 hdr_len = 0u, pix_off = 0u;
    u32 rc = rs_dng_build_header(&dp, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off);
    if (rc == RS_OK && !rs_should_preempt(d)) {
        char out_dir[96], fname[16], tname[16], fpath[128], tpath[128];
        rs_join_path(out_dir, 96u, dcim_root, RS_OUT_DIR_NAME);
        rs_sd_mkdir(d, out_dir);
        d->out_seq++;
        u32 seq = d->out_seq % 10000u; if (seq == 0u) seq = 1u;
        fname[0]='R'; fname[1]='A'; fname[2]='W'; fname[3]='N';
        rs_fmt_digits(fname + 4u, seq, 4u);
        fname[8]='.'; fname[9]='D'; fname[10]='N'; fname[11]='G'; fname[12]='\0';
        rs_copy(tname, fname, 13u); tname[9]='T'; tname[10]='M'; tname[11]='P';
        rs_join_path(fpath, 128u, out_dir, fname);
        rs_join_path(tpath, 128u, out_dir, tname);

        struct rs_sd_file of;
        if (!rs_sd_open_wr_new(d, tpath, &of)) {
            rc = RS_ERR_IO_FAIL;
        } else {
            int ok = rs_sd_write_exact(d, &of, (const void *)d->dng_hdr, hdr_len);
            u16 g_bl = (u16)d->arw_infos[0].black_level;
            for (u32 y0 = 0u; y0 < ref_h && ok && !rs_should_preempt(d); y0 += band_rows) {
                u32 bh = (y0 + band_rows <= ref_h) ? band_rows : (ref_h - y0);
                u32 bpx = bh * ref_w;
                if (use_ghost) {
                    if (!rs_sd_pread_band_shifted_path(d, (const char *)d->scan_paths[d->valid_idx[0]],
                                                       d->arw_infos[0].strip_offset, ref_w, ref_h, y0, bh, 0, ref_band)) { ok = 0; break; }
                    rs_neon_ghost_init_band(acc_band, wacc_band, ref_band, bpx);
                    for (u32 f = 1u; f < n_valid && ok && !rs_should_preempt(d); f++) {
                        i32 dx = d->shifts[f].dx & ~1, dy = d->shifts[f].dy & ~1;
                        if (!rs_sd_pread_band_shifted_path(d, (const char *)d->scan_paths[d->valid_idx[f]],
                                                           d->arw_infos[f].strip_offset, ref_w, ref_h, y0, bh, dy, cur_band)) { ok = 0; break; }
                        if (dx == 0) rs_neon_ghost_accum_u16(acc_band, wacc_band, ref_band, cur_band, bpx, g_bl, (u16)RS_GHOST_DEFAULT_THR, RS_GHOST_DEFAULT_SHIFT);
                        else for (u32 r = 0u; r < bh; r++) rs_neon_ghost_accum_row_shifted(acc_band + r * ref_w, wacc_band + r * ref_w, ref_band + r * ref_w, cur_band + r * ref_w, ref_w, dx, g_bl, (u16)RS_GHOST_DEFAULT_THR, RS_GHOST_DEFAULT_SHIFT);
                    }
                    if (ok && !rs_should_preempt(d)) {
                        rs_neon_ghost_finalize_u16(cur_band, acc_band, wacc_band, bpx);
                        ok = rs_sd_write_exact(d, &of, cur_band, (u64)bpx * 2ULL);
                    }
                } else {
                    rs_neon_zero(acc_band, bpx * 4u);
                    for (u32 f = 0u; f < n_valid && ok && !rs_should_preempt(d); f++) {
                        i32 dx = d->shifts[f].dx & ~1, dy = d->shifts[f].dy & ~1;
                        if (!rs_sd_pread_band_shifted_path(d, (const char *)d->scan_paths[d->valid_idx[f]],
                                                           d->arw_infos[f].strip_offset, ref_w, ref_h, y0, bh, dy, cur_band)) { ok = 0; break; }
                        if (dx == 0) rs_neon_accum_u16_to_u32(acc_band, cur_band, bpx);
                        else for (u32 r = 0u; r < bh; r++) rs_neon_accum_row_shifted(acc_band + r * ref_w, cur_band + r * ref_w, ref_w, dx);
                    }
                    if (ok && !rs_should_preempt(d)) {
                        rs_neon_finalize_div_u32_to_u16(cur_band, acc_band, bpx, n_valid);
                        ok = rs_sd_write_exact(d, &of, cur_band, (u64)bpx * 2ULL);
                    }
                }
            }
            if (ok && !rs_should_preempt(d)) {
                rs_sd_flush(d, &of);
                rs_sd_close(d, &of);
                if (rs_sd_rename_atomic(d, tpath, fpath)) {
                    rs_sd_flush_vol_or_dir(d, out_dir);
                    rs_copy((void *)d->last_out_path, fpath, 128u);
                    d->last_out_bytes = hdr_len + ref_w * ref_h * 2u;
                    rc = RS_OK;
                } else { rs_sd_remove(d, tpath); rc = RS_ERR_IO_FAIL; }
            } else {
                rs_sd_close(d, &of);
                rs_sd_remove(d, tpath);
                rc = rs_should_preempt(d) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL;
            }
        }
    }
    rs_anon_munmap(d, scratch, scratch_sz);
    return rc;
}

/* =========================================================================
 * Pipeline 2 (Wave 35): In-Camera 3-Shot Exposure-Bracketed RAW HDR Merge
 * Reuses proven read-only `raw_hdr_merge_core.c` -> /DCIM/103RAWN/HDR0xxxx.DNG
 * Strictly <= 2 simultaneous FDs, 32-row streaming bands (< 2 MiB RAM!), 0 ms Playback yield!
 * ========================================================================= */
static u32 rs_stream_arws_to_hdr_dng(volatile struct rs_data *d, const char *dcim_root, u32 found) {
    u32 ref_w = 0u, ref_h = 0u, job_comp_skip = 0u;
    u32 n_valid = rs_validate_arw_headers(d, found, 3u, &ref_w, &ref_h, &job_comp_skip);
    if (n_valid == 0xFFFFFFFFu) return RS_ERR_MMAP_FAIL;
    if (n_valid < 2u) {
        rs_toast("RAW LAB \xC2\xB7 SET UNCOMPRESSED RAW", UX_PRIO_ACTION, UX_ACCENT_WARN, 3500u);
        return (job_comp_skip > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    const u32 strip_rows = (ref_h < 32u) ? (ref_h & ~1u) : 32u;
    u64 one_b = ((u64)ref_w * (u64)strip_rows * 2ULL + 63ULL) & ~63ULL;
    u64 scratch_sz = one_b * 4ULL; /* 3 input strips + 1 output strip = 1.79 MiB on 33 MP! */
    u8 *scratch = (u8 *)rs_anon_mmap(d, scratch_sz);
    if (!scratch) return RS_ERR_MMAP_FAIL;

    u16 *src_b[3] = { (u16 *)scratch, (u16 *)(scratch + one_b), (u16 *)(scratch + one_b * 2ULL) };
    u16 *out_b    = (u16 *)(scratch + one_b * 3ULL);

    /* Measure center strip mean signal to auto-order darkest -> brightest & estimate exposure ratios */
    u64 means[3] = { 0ULL, 0ULL, 0ULL };
    u32 order[3] = { 0u, 1u, 2u };
    u32 cy0 = (ref_h > strip_rows) ? ((ref_h - strip_rows) >> 1u) & ~1u : 0u;
    u32 bl = d->arw_infos[0].black_level;
    for (u32 k = 0u; k < n_valid && !rs_should_preempt(d); k++) {
        if (rs_sd_pread_band_shifted_path(d, (const char *)d->scan_paths[d->valid_idx[k]],
                                          d->arw_infos[k].strip_offset, ref_w, ref_h, cy0, strip_rows, 0, src_b[0])) {
            u64 sum = 0ULL;
            u32 n = ref_w * strip_rows;
            for (u32 i = 0u; i < n; i += 4u) {
                u32 v = src_b[0][i] & RS_RAW14_MAX;
                if (v > bl) sum += (u64)(v - bl);
            }
            means[k] = sum / ((u64)(n >> 2u) + 1ULL);
        }
    }
    for (u32 i = 0u; i < n_valid; i++) {
        for (u32 j = i + 1u; j < n_valid; j++) {
            if (means[order[j]] < means[order[i]]) { u32 tmp = order[i]; order[i] = order[j]; order[j] = tmp; }
        }
    }

    struct hdr_merge_cfg hcfg;
    hdr_cfg_init_default_3shot(&hcfg, ref_w, ref_h);
    hcfg.n_frames = n_valid;
    if (n_valid == 2u) hcfg.anchor_idx = 0u;
    hcfg.black_level = bl;
    hcfg.white_level = d->arw_infos[0].white_level;
    for (u32 k = 0u; k < 4u; k++) hcfg.cfa_pattern[k] = d->arw_infos[0].cfa_pattern[k];
    if (d->arw_infos[0].has_neutral) for (u32 k = 0u; k < 6u; k++) hcfg.as_shot_neutral[k] = d->arw_infos[0].as_shot_neutral[k];

    u64 m0 = means[order[0]];
    if (m0 >= 16ULL) {
        hcfg.exp_ratio_q8[0] = 256u;
        for (u32 k = 1u; k < n_valid; k++) {
            u64 r = (means[order[k]] * 256ULL + (m0 >> 1u)) / m0;
            u64 lo = (u64)hcfg.exp_ratio_q8[k - 1u] + 64ULL;
            if (r < lo) r = lo;
            if (r > 4096ULL) r = 4096ULL;
            hcfg.exp_ratio_q8[k] = (u32)r;
        }
    }

    d->hud.phase = RS_PHASE_HDR_MERGE;
    u32 hdr_len = 0u, pix_off = 0u;
    u32 rc = hdr_dng16_build_header(&hcfg, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off);
    if (rc == HDR_OK && !rs_should_preempt(d)) {
        char out_dir[96], fname[16], tname[16], fpath[128], tpath[128];
        rs_join_path(out_dir, 96u, dcim_root, RS_OUT_DIR_NAME);
        rs_sd_mkdir(d, out_dir);
        d->hdr_seq++;
        u32 seq = d->hdr_seq % 10000u; if (seq == 0u) seq = 1u;
        fname[0]='H'; fname[1]='D'; fname[2]='R'; fname[3]='0';
        rs_fmt_digits(fname + 4u, seq, 4u);
        fname[8]='.'; fname[9]='D'; fname[10]='N'; fname[11]='G'; fname[12]='\0';
        rs_copy(tname, fname, 13u); tname[9]='T'; tname[10]='M'; tname[11]='P';
        rs_join_path(fpath, 128u, out_dir, fname);
        rs_join_path(tpath, 128u, out_dir, tname);

        struct rs_sd_file of;
        if (!rs_sd_open_wr_new(d, tpath, &of)) {
            rc = RS_ERR_IO_FAIL;
        } else {
            int ok = rs_sd_write_exact(d, &of, (const void *)d->dng_hdr, hdr_len);
            struct hdr_merge_cfg bcfg; rs_copy(&bcfg, &hcfg, (u32)sizeof(bcfg));
            const u16 *src_ptrs[3] = { src_b[0], src_b[1], src_b[2] };
            for (u32 y0 = 0u; y0 < ref_h && ok && !rs_should_preempt(d); y0 += strip_rows) {
                u32 bh = (y0 + strip_rows <= ref_h) ? strip_rows : (ref_h - y0);
                for (u32 k = 0u; k < n_valid && ok && !rs_should_preempt(d); k++) {
                    u32 idx = order[k];
                    ok = rs_sd_pread_band_shifted_path(d, (const char *)d->scan_paths[d->valid_idx[idx]],
                                                       d->arw_infos[idx].strip_offset, ref_w, ref_h, y0, bh, 0, src_b[k]);
                }
                if (ok && !rs_should_preempt(d)) {
                    bcfg.height = bh;
                    if (hdr_merge_band_u14_to_u16(&bcfg, src_ptrs, (const struct hdr_shift *)0, 0u, bh, out_b, (struct hdr_merge_stats *)0) != HDR_OK) {
                        ok = 0; break;
                    }
                    ok = rs_sd_write_exact(d, &of, out_b, (u64)bh * (u64)ref_w * 2ULL);
                }
            }
            if (ok && !rs_should_preempt(d)) {
                rs_sd_flush(d, &of); rs_sd_close(d, &of);
                if (rs_sd_rename_atomic(d, tpath, fpath)) {
                    rs_sd_flush_vol_or_dir(d, out_dir);
                    rs_copy((void *)d->last_out_path, fpath, 128u);
                    d->last_out_bytes = hdr_len + ref_w * ref_h * 2u;
                    d->hdr_done++;
                    rc = RS_OK;
                } else { rs_sd_remove(d, tpath); rc = RS_ERR_IO_FAIL; }
            } else {
                rs_sd_close(d, &of); rs_sd_remove(d, tpath);
                rc = rs_should_preempt(d) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL;
            }
        }
    } else if (rc != HDR_OK) {
        rc = RS_ERR_IO_FAIL;
    }
    rs_anon_munmap(d, scratch, scratch_sz);
    return rc;
}

/* =========================================================================
 * Pipeline 3 (Wave 35): 4-Shot Pixel Shift True-RGB Bayer Merge
 * 32-row streaming strips, <= 2 simultaneous FDs, dual-factor anti-ghosting
 * -> 33 MP 16-bit LinearRaw True-RGB DNG 1.4 in /DCIM/109PXSH/PXSHxxxx.DNG!
 * ========================================================================= */
static u32 rs_stream_arws_to_ps4_dng(volatile struct rs_data *d, const char *dcim_root, u32 found) {
    u32 ref_w = 0u, ref_h = 0u, job_comp_skip = 0u;
    u32 n_valid = rs_validate_arw_headers(d, found, 4u, &ref_w, &ref_h, &job_comp_skip);
    if (n_valid == 0xFFFFFFFFu) return RS_ERR_MMAP_FAIL;
    if (n_valid < 4u) {
        rs_toast("RAW LAB \xC2\xB7 SET UNCOMPRESSED RAW", UX_PRIO_ACTION, UX_ACCENT_WARN, 3500u);
        return (job_comp_skip > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    const u32 strip_rows = (ref_h < RS_PS4_STRIP_ROWS) ? (ref_h & ~1u) : RS_PS4_STRIP_ROWS;
    u64 in_rows = (u64)strip_rows + 3ULL;
    u64 one_in  = ((u64)ref_w * in_rows * 2ULL + 63ULL) & ~63ULL;
    u64 scratch_sz = rs_ps4_scratch_bytes(ref_w, strip_rows);
    u8 *scratch = (u8 *)rs_anon_mmap(d, scratch_sz);
    if (!scratch) return RS_ERR_MMAP_FAIL;

    u16 *src_s[4] = {
        (u16 *)(scratch + one_in * 0ULL),
        (u16 *)(scratch + one_in * 1ULL),
        (u16 *)(scratch + one_in * 2ULL),
        (u16 *)(scratch + one_in * 3ULL),
    };
    u16 *out_rgb = (u16 *)(scratch + one_in * 4ULL);

    struct rs_ps4_config pcfg;
    rs_ps4_config_init_default(&pcfg, ref_w, ref_h);
    pcfg.black_level = d->arw_infos[0].black_level;
    pcfg.white_level = d->arw_infos[0].white_level;
    for (u32 k = 0u; k < 4u; k++) pcfg.cfa_pattern[k] = d->arw_infos[0].cfa_pattern[k];
    if (d->arw_infos[0].has_neutral) for (u32 k = 0u; k < 6u; k++) pcfg.as_shot_neutral[k] = d->arw_infos[0].as_shot_neutral[k];

    d->hud.phase = RS_PHASE_PS4_RGB;
    u32 hdr_len = 0u, pix_off = 0u;
    u32 rc = rs_ps4_dng16_build_header(&pcfg, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off);
    if (rc == RS_OK && !rs_should_preempt(d)) {
        char out_dir[96], fname[16], tname[16], fpath[128], tpath[128];
        rs_join_path(out_dir, 96u, dcim_root, RS_PXSH_DIR_NAME);
        rs_sd_mkdir(d, out_dir);
        d->pxsh_seq++;
        u32 seq = d->pxsh_seq % 10000u; if (seq == 0u) seq = 1u;
        fname[0]='P'; fname[1]='X'; fname[2]='S'; fname[3]='H';
        rs_fmt_digits(fname + 4u, seq, 4u);
        fname[8]='.'; fname[9]='D'; fname[10]='N'; fname[11]='G'; fname[12]='\0';
        rs_copy(tname, fname, 13u); tname[9]='T'; tname[10]='M'; tname[11]='P';
        rs_join_path(fpath, 128u, out_dir, fname);
        rs_join_path(tpath, 128u, out_dir, tname);

        struct rs_sd_file of;
        if (!rs_sd_open_wr_new(d, tpath, &of)) {
            rc = RS_ERR_IO_FAIL;
        } else {
            int ok = rs_sd_write_exact(d, &of, (const void *)d->dng_hdr, hdr_len);
            const u16 *src_ptrs[4] = { src_s[0], src_s[1], src_s[2], src_s[3] };
            for (u32 y0 = 0u; y0 < ref_h && ok && !rs_should_preempt(d); y0 += strip_rows) {
                u32 bh   = (y0 + strip_rows <= ref_h) ? strip_rows : (ref_h - y0);
                u32 y_lo = (y0 > 0u) ? (y0 - 1u) : 0u;
                u32 y_hi = (y0 + bh + 2u <= ref_h) ? (y0 + bh + 2u) : ref_h;
                u32 sh   = y_hi - y_lo;
                for (u32 k = 0u; k < 4u && ok && !rs_should_preempt(d); k++) {
                    ok = rs_sd_pread_band_shifted_path(d, (const char *)d->scan_paths[d->valid_idx[k]],
                                                       d->arw_infos[k].strip_offset, ref_w, ref_h, y_lo, sh, 0, src_s[k]);
                }
                if (ok && !rs_should_preempt(d)) {
                    if (rs_ps4_merge_strip_u14_to_rgb16(&pcfg, src_ptrs, y_lo, sh, y0, bh, out_rgb, (struct rs_ps4_stats *)0) != RS_OK) {
                        ok = 0; break;
                    }
                    ok = rs_sd_write_exact(d, &of, out_rgb, (u64)bh * (u64)ref_w * 6ULL);
                }
            }
            if (ok && !rs_should_preempt(d)) {
                rs_sd_flush(d, &of); rs_sd_close(d, &of);
                if (rs_sd_rename_atomic(d, tpath, fpath)) {
                    rs_sd_flush_vol_or_dir(d, out_dir);
                    rs_copy((void *)d->last_out_path, fpath, 128u);
                    d->last_out_bytes = hdr_len + ref_w * ref_h * 6u;
                    d->pxsh_done++;
                    rc = RS_OK;
                } else { rs_sd_remove(d, tpath); rc = RS_ERR_IO_FAIL; }
            } else {
                rs_sd_close(d, &of); rs_sd_remove(d, tpath);
                rc = rs_should_preempt(d) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL;
            }
        }
    }
    rs_anon_munmap(d, scratch, scratch_sz);
    return rc;
}

/* =========================================================================
 * Pipeline 4: Lossless 14-Bit Packed CinemaDNG 1.4 Seq -> /DCIM/104CDNG/Cxxxx/
 * ========================================================================= */
static u32 rs_stream_arws_to_cinemadng_seq(volatile struct rs_data *d, const char *dcim_root, u32 found) {
    if (!dcim_root || found == 0u) return RS_ERR_NO_FRAMES;
    if (found > RS_CDNG_MAX_FRAMES) found = RS_CDNG_MAX_FRAMES;

    const u64 hdr_cap = RS_ARW_HDR_PROBE_BYTES;
    u8 *hdr_buf = (u8 *)rs_anon_mmap(d, hdr_cap);
    if (!hdr_buf) return RS_ERR_MMAP_FAIL;

    u32 is_pal = rs_read_is_pal();
    if (is_pal) d->v3_flags |= RS_V3_FLAG_PAL_25P_TC; else d->v3_flags &= ~RS_V3_FLAG_PAL_25P_TC;
    i32 fps_num = is_pal ? RS_CDNG_FPS_NUM_25 : RS_CDNG_FPS_NUM_23976;
    i32 fps_den = is_pal ? RS_CDNG_FPS_DEN_25 : RS_CDNG_FPS_DEN_23976;
    u32 timebase = is_pal ? RS_CDNG_TB_25 : RS_CDNG_TB_24;
    u32 pack14 = ((d->v3_flags & RS_V3_FLAG_PACK14_CDNG) != 0u) ? 1u : 0u;

    struct rs_slate_info slate;
    rs_read_slate_peer(&slate);
    if (slate.present) d->slate_sync_hits++;

    char cdng_root[96], clip_id[8], clip_dir[112], reel[32];
    cdng_root[0] = '\0'; clip_id[0] = '\0'; clip_dir[0] = '\0'; reel[0] = '\0';
    rs_join_path(cdng_root, 96u, dcim_root, RS_CDNG_DIR_NAME);

    u8 *band_buf = (u8 *)0, *pack_buf = (u8 *)0;
    u64 band_mmap_sz = 0ULL;
    u32 ref_w = 0u, ref_h = 0u, ref_bl = RS_DEFAULT_BLACK_LEVEL, ref_wl = RS_DEFAULT_WHITE_LEVEL;
    u32 written = 0u, job_comp_skip = 0u, rc = RS_OK;
    u8 start_bcd[8], end_bcd[8];
    rs_smpte_frames_to_bcd(0u, timebase, 0u, start_bcd);
    rs_smpte_frames_to_bcd(0u, timebase, 0u, end_bcd);

    d->hud.phase = RS_PHASE_CINEMADNG;
    for (u32 i = 0u; i < found && !rs_should_preempt(d); i++) {
        struct rs_sd_file inf;
        if (!rs_sd_open_ro(d, (const char *)d->scan_paths[i], &inf)) continue;
        i64 fsz = rs_sd_file_size(d, &inf);
        u64 rd_n = (fsz > 64) ? (((u64)fsz < hdr_cap) ? (u64)fsz : hdr_cap) : 0ULL;
        int got = (rd_n >= 64ULL) ? rs_sd_pread_exact(d, &inf, hdr_buf, rd_n, 0ULL) : 0;
        if (!got) { rs_sd_close(d, &inf); continue; }

        struct rs_arw_info info;
        u32 prc = rs_arw_parse_header(hdr_buf, (u32)rd_n, (u64)fsz, &info);
        if (prc != RS_OK) {
            if (prc == RS_ERR_UNSUP_COMP) { d->comp_skipped++; job_comp_skip++; }
            rs_sd_close(d, &inf); continue;
        }
        if (info.wb_from_sr2) d->sr2_wb_hits++;

        if (written == 0u) {
            rs_sd_mkdir(d, cdng_root);
            d->cdng_clip_seq++;
            u32 cseq = d->cdng_clip_seq % 10000u; if (cseq == 0u) cseq = 1u;
            clip_id[0] = 'C'; rs_fmt_digits(clip_id + 1u, cseq, 4u); clip_id[5] = '\0';
            rs_join_path(clip_dir, 112u, cdng_root, clip_id);
            rs_sd_mkdir(d, clip_dir);
            rs_format_cdng_reel_name(reel, clip_id, &slate);
            ref_w = info.width; ref_h = info.height; ref_bl = info.black_level; ref_wl = info.white_level;
            u32 brows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
            u64 raw_b = ((u64)ref_w * (u64)brows * 2ULL + 63ULL) & ~63ULL;
            u64 pk_b  = pack14 ? (((u64)rs_pack14_row_bytes(ref_w) * (u64)brows + 63ULL) & ~63ULL) : 0ULL;
            band_mmap_sz = raw_b + pk_b;
            band_buf = (u8 *)rs_anon_mmap(d, band_mmap_sz);
            if (!band_buf) { rs_sd_close(d, &inf); rc = RS_ERR_MMAP_FAIL; break; }
            pack_buf = pack14 ? (band_buf + raw_b) : (u8 *)0;
        } else if (info.width != ref_w || info.height != ref_h) {
            rs_sd_close(d, &inf); continue;
        }

        struct rs_dng_params dp;
        rs_zero(&dp, (u32)sizeof(dp));
        dp.width = ref_w; dp.height = ref_h; dp.black_level = info.black_level; dp.white_level = info.white_level;
        dp.is_cinemadng = 1u; dp.pack_14bit = (u8)pack14;
        dp.baseline_exp_num = 0; dp.baseline_exp_den = 100; dp.fps_num = fps_num; dp.fps_den = fps_den;
        for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = info.cfa_pattern[k];
        if (info.has_neutral) for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = info.as_shot_neutral[k];
        rs_smpte_frames_to_bcd(written, timebase, 0u, dp.timecode_bcd);
        rs_copy(dp.reel_name, reel, rs_strlen(reel) + 1u);

        u32 hdr_len = 0u, pix_off = 0u;
        if (rs_cdng_build_header(&dp, (u8 *)d->dng_hdr, RS_DNG_HDR_MAX_BYTES, &hdr_len, &pix_off) != RS_OK) {
            rs_sd_close(d, &inf); rc = RS_ERR_IO_FAIL; break;
        }

        char fname[24], tname[24], fpath[128], tpath[128];
        rs_copy(fname, clip_id, 5u); fname[5] = '_'; rs_fmt_digits(fname + 6u, written + 1u, 6u);
        fname[12]='.'; fname[13]='D'; fname[14]='N'; fname[15]='G'; fname[16]='\0';
        rs_copy(tname, fname, 17u); tname[13]='T'; tname[14]='M'; tname[15]='P';
        rs_join_path(fpath, 128u, clip_dir, fname);
        rs_join_path(tpath, 128u, clip_dir, tname);

        struct rs_sd_file of;
        if (!rs_sd_open_wr_new(d, tpath, &of)) { rs_sd_close(d, &inf); rc = RS_ERR_IO_FAIL; break; }

        int ok = rs_sd_write_exact(d, &of, (const void *)d->dng_hdr, hdr_len);
        u32 brows = (ref_h < RS_BAND_ROWS) ? ref_h : RS_BAND_ROWS;
        u64 row_bytes = (u64)ref_w * 2ULL;
        u32 pk_row_b  = pack14 ? rs_pack14_row_bytes(ref_w) : (ref_w * 2u);
        for (u32 y0 = 0u; y0 < ref_h && ok && !rs_should_preempt(d); y0 += brows) {
            u32 bh = (y0 + brows <= ref_h) ? brows : (ref_h - y0);
            u64 bbytes = (u64)bh * row_bytes;
            if (!rs_sd_pread_exact(d, &inf, band_buf, bbytes, (u64)info.strip_offset + (u64)y0 * row_bytes)) { ok = 0; break; }
            if (pack14 && pack_buf) {
                if ((ref_w & 7u) == 0u) rs_neon_pack14_u16(pack_buf, (const u16 *)band_buf, bh * ref_w);
                else for (u32 r = 0u; r < bh; r++) rs_neon_pack14_u16(pack_buf + (u64)r * (u64)pk_row_b, (const u16 *)band_buf + (u64)r * (u64)ref_w, ref_w);
                ok = rs_sd_write_exact(d, &of, pack_buf, (u64)bh * (u64)pk_row_b);
            } else {
                rs_neon_clamp14_copy_u16((u16 *)band_buf, (const u16 *)band_buf, bh * ref_w);
                ok = rs_sd_write_exact(d, &of, band_buf, bbytes);
            }
        }
        rs_sd_close(d, &inf);
        if (ok && !rs_should_preempt(d)) {
            rs_sd_flush(d, &of); rs_sd_close(d, &of);
            if (rs_sd_rename_atomic(d, tpath, fpath)) {
                rs_copy(end_bcd, dp.timecode_bcd, 8u);
                rs_copy((void *)d->last_out_path, fpath, 128u);
                d->last_out_bytes = hdr_len + (pack14 ? rs_pack14_image_bytes(ref_w, ref_h) : (ref_w * ref_h * 2u));
                written++; d->cdng_frames_ok++; if (pack14) d->pack14_frames++; d->hud.done_frames = written;
                rs_natv_pill(RS_MODE_CINEMADNG_SEQ, written, found);
            } else { rs_sd_remove(d, tpath); rc = RS_ERR_IO_FAIL; break; }
        } else {
            rs_sd_close(d, &of); rs_sd_remove(d, tpath);
            rc = rs_should_preempt(d) ? RS_ERR_CANCELLED : RS_ERR_IO_FAIL; break;
        }
    }

    if (written > 0u) {
        u32 jlen = rs_cdng_format_sidecar_json((char *)d->cdng_json, RS_CDNG_SIDECAR_CAP, clip_id, reel,
                                               ref_w, ref_h, written, fps_num, fps_den, start_bcd, end_bcd, ref_bl, ref_wl, pack14, &slate);
        if (jlen > 0u) {
            char jname[24], jtname[24], jpath[128], jtpath[128];
            rs_copy(jname, clip_id, 5u); rs_copy(jname + 5u, "_CDNG.JSON", 11u);
            rs_copy(jtname, clip_id, 5u); rs_copy(jtname + 5u, "_CDNG.TMP", 10u);
            rs_join_path(jpath, 128u, clip_dir, jname); rs_join_path(jtpath, 128u, clip_dir, jtname);
            struct rs_sd_file jf;
            if (rs_sd_open_wr_new(d, jtpath, &jf)) {
                int jok = rs_sd_write_exact(d, &jf, (const void *)d->cdng_json, jlen);
                if (jok) rs_sd_flush(d, &jf);
                rs_sd_close(d, &jf);
                if (jok) (void)rs_sd_rename_atomic(d, jtpath, jpath); else rs_sd_remove(d, jtpath);
            }
        }
        rs_sd_flush_vol_or_dir(d, clip_dir);
    } else if (rc == RS_OK) {
        rs_toast("RAW LAB \xC2\xB7 SET UNCOMPRESSED RAW", UX_PRIO_ACTION, UX_ACCENT_WARN, 3500u);
        rc = (job_comp_skip > 0u) ? RS_ERR_UNSUP_COMP : RS_ERR_NO_FRAMES;
    }

    rs_anon_munmap(d, band_buf, band_mmap_sz);
    rs_anon_munmap(d, hdr_buf, hdr_cap);
    return rc;
}

/* =========================================================================
 * Worker Job Runner (Menu-Safe Guard + 0-NAND Fsys Check + 0ms Playback Yield)
 * ========================================================================= */
static void rs_run_raw_stack_job(volatile struct rs_data *d, u32 mode) {
    u32 n_frames = 4u, do_align = 0u;
    if (mode == RS_MODE_STACK_8F)          { n_frames = 8u; }
    else if (mode == RS_MODE_STACK_16F)    { n_frames = 16u; }
    else if (mode == RS_MODE_HANDHELD_8F)  { n_frames = 8u;  do_align = 1u; }
    else if (mode == RS_MODE_HDR_3F)       { n_frames = 3u; }
    else if (mode == RS_MODE_PS4_RGB)      { n_frames = 4u; }
    else if (mode == RS_MODE_CINEMADNG_SEQ){ n_frames = RS_CDNG_MAX_FRAMES; }

    rs_guard_init((struct rs_capture_guard *)&d->guard, n_frames);
    d->hud.active = 1u; d->hud.mode = mode; d->hud.phase = RS_PHASE_WAIT_MENU;
    d->hud.done_frames = 0u; d->hud.total_frames = n_frames;
    d->err = RS_OK; d->hud.last_err = RS_OK;
    rs_natv_pill(mode, 0u, n_frames);

    static const char k_wait_z[] =
        "RAW LAB \xC2\xB7 EXIT MENU TO START\0"
        "RAW HDR 3F \xC2\xB7 EXIT MENU TO START\0"
        "PIXEL SHIFT 4F \xC2\xB7 EXIT MENU\0"
        "CDNG 14B \xC2\xB7 EXIT MENU TO ROLL\0";
    u32 widx = (mode == RS_MODE_HDR_3F) ? 1u : ((mode == RS_MODE_PS4_RGB) ? 2u : ((mode == RS_MODE_CINEMADNG_SEQ) ? 3u : 0u));
    rs_toast(rs_zstr_nth(k_wait_z, widx), UX_PRIO_ACTION, UX_ACCENT_GOLD, 2500u);

    u32 gst = RS_GUARD_WAIT_EXIT;
    while (gst == RS_GUARD_WAIT_EXIT || gst == RS_GUARD_SETTLING) {
        if (rs_should_preempt(d)) { gst = RS_GUARD_ABORT_CANCEL; break; }
        u32 sid = rs_read_active_screen_id();
        gst = rs_guard_tick_wait((struct rs_capture_guard *)&d->guard, sid, 0u);
        if (gst == RS_GUARD_READY || gst == RS_GUARD_ABORT_MENU || gst == RS_GUARD_ABORT_CANCEL) break;
        rs_sleep_ms(RS_TICK_MS);
    }
    if (gst != RS_GUARD_READY) {
        d->stacks_abort++;
        if (gst == RS_GUARD_ABORT_MENU) {
            d->menu_aborts++; d->err = RS_ERR_MENU_ABORT; d->hud.last_err = RS_ERR_MENU_ABORT;
            rs_toast("RAW LAB \xC2\xB7 CANCELLED (MENU)", UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
        } else { d->err = RS_ERR_CANCELLED; d->hud.last_err = RS_ERR_CANCELLED; }
        d->hud.active = 0u; d->hud.phase = RS_PHASE_IDLE; rs_natv_pill(0u, 0u, 0u); return;
    }

    if (rs_read_sysmode() != RS_SYSMODE_STILLS) {
        d->stacks_abort++; d->err = RS_ERR_NOT_STILLS; d->hud.last_err = RS_ERR_NOT_STILLS;
        rs_toast("RAW LAB \xC2\xB7 SWITCH TO STILLS", UX_PRIO_ACTION, UX_ACCENT_WARN, 3500u);
        d->hud.active = 0u; d->hud.phase = RS_PHASE_IDLE; rs_natv_pill(0u, 0u, 0u); return;
    }

    /* Fail closed immediately if SD card is absent (0 NAND risk + unmistakable guidance!) */
    const char *dcim = rs_find_dcim_root(d);
    if (!dcim) {
        d->stacks_abort++; d->err = RS_ERR_NO_SD; d->hud.last_err = RS_ERR_NO_SD;
        rs_toast("RAW LAB \xC2\xB7 INSERT SD CARD", UX_PRIO_ACTION, UX_ACCENT_WARN, 3500u);
        d->hud.active = 0u; d->hud.phase = RS_PHASE_IDLE; rs_natv_pill(0u, 0u, 0u); return;
    }
    rs_init_seq_from_sd(d, dcim);
    d->baseline_arw[0] = '\0';
    if (rs_scan_latest_dcim_arws(d, dcim, 1u, (const char *)0) > 0u) {
        rs_copy((void *)d->baseline_arw, (const void *)d->scan_paths[0], 128u);
    }

    rs_save_stock_hw(d);
    (void)rs_ipc_shutter_type(d, 2u /* Silent E-Shutter */);
    d->hud.phase = RS_PHASE_CAPTURING;
    static const char k_cap_z[] =
        "RAW LAB \xC2\xB7 CAPTURING RAW BURST\0"
        "RAW LAB \xC2\xB7 HANDHELD 8F BURST\0"
        "RAW HDR \xC2\xB7 CAPTURING 3F BRACKET\0"
        "PIXEL SHIFT \xC2\xB7 CAPTURING 4F RGB\0"
        "CDNG 14B \xC2\xB7 HI+ BURST ROLL\0";
    u32 cidx = (mode == RS_MODE_HDR_3F) ? 2u : ((mode == RS_MODE_PS4_RGB) ? 3u : ((mode == RS_MODE_CINEMADNG_SEQ) ? 4u : (do_align ? 1u : 0u)));
    rs_toast(rs_zstr_nth(k_cap_z, cidx), UX_PRIO_ACTION, UX_ACCENT_CYAN, 1800u);

    int menu_cancelled = 0;
    u32 cap_ok = rs_capture_burst_v3(d, n_frames, &menu_cancelled);
    rs_restore_stock_hw(d);

    if (!menu_cancelled && !rs_should_preempt(d) && d->hud.last_err == RS_OK && cap_ok > 0u) {
        u32 found = rs_wait_sd_burst_flush(d, dcim, cap_ok, (const char *)d->baseline_arw);
        if (found > 0u && !rs_should_preempt(d)) {
            u32 rc = RS_OK;
            u32 tkind = RS_TOAST_KIND_RAWN;
            u32 tseq = 0u;
            if (mode == RS_MODE_CINEMADNG_SEQ) {
                rc = rs_stream_arws_to_cinemadng_seq(d, dcim, found);
                tkind = RS_TOAST_KIND_CDNG; tseq = d->cdng_clip_seq;
                if (rc == RS_OK) d->cdng_clips_done++;
            } else if (mode == RS_MODE_HDR_3F) {
                rc = rs_stream_arws_to_hdr_dng(d, dcim, found);
                tkind = RS_TOAST_KIND_HDR; tseq = d->hdr_seq;
                if (rc == RS_OK) d->stacks_done++;
            } else if (mode == RS_MODE_PS4_RGB) {
                rc = rs_stream_arws_to_ps4_dng(d, dcim, found);
                tkind = RS_TOAST_KIND_PXSH; tseq = d->pxsh_seq;
                if (rc == RS_OK) d->stacks_done++;
            } else {
                rc = rs_stream_stack_arws_to_dng(d, dcim, found, do_align);
                tkind = RS_TOAST_KIND_RAWN; tseq = d->out_seq;
                if (rc == RS_OK) d->stacks_done++;
            }
            if (rc == RS_OK) {
                char ok_msg[48];
                d->err = RS_OK;
                rs_format_guided_saved_toast(ok_msg, tkind, tseq);
                rs_toast(ok_msg, UX_PRIO_ACTION, UX_ACCENT_TEAL, 3500u);
            } else {
                d->stacks_abort++; d->err = rc; d->hud.last_err = rc;
            }
        } else if (rs_should_preempt(d)) {
            d->stacks_abort++; d->err = RS_ERR_CANCELLED; d->hud.last_err = RS_ERR_CANCELLED;
        } else {
            d->stacks_abort++; d->err = RS_ERR_NO_FRAMES; d->hud.last_err = RS_ERR_NO_FRAMES;
            rs_toast("RAW LAB \xC2\xB7 SET UNCOMPRESSED RAW", UX_PRIO_ACTION, UX_ACCENT_WARN, 3500u);
        }
    } else {
        d->stacks_abort++;
        d->err = (d->hud.last_err != RS_OK) ? d->hud.last_err : (rs_should_preempt(d) ? RS_ERR_CANCELLED : RS_ERR_NO_FRAMES);
        if (menu_cancelled) rs_toast("RAW LAB \xC2\xB7 CANCELLED (MENU)", UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
    }

    d->hud.active = 0u;
    d->hud.phase = RS_PHASE_IDLE;
    rs_natv_pill(0u, 0u, 0u);
}

__attribute__((noinline))
void *rawnr_worker_main(void *arg) {
    (void)arg;
    volatile struct rs_data *d = DATA();
    __atomic_store_n(&d->worker_state, RS_WORKER_RUNNING, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE)) {
        u32 req = __atomic_exchange_n(&d->pending_mode, 0u, __ATOMIC_ACQ_REL);
        if (req == 0u) { rs_sleep_ms(RS_TICK_MS); continue; }
        __atomic_store_n(&d->cancel_req, 0u, __ATOMIC_RELEASE);
        d->active_mode = req;
        rs_run_raw_stack_job(d, req);
        d->active_mode = RS_MODE_OFF_RESTORE;
    }
    rs_restore_stock_hw(d);
    rs_natv_pill(0u, 0u, 0u);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

static void rs_ensure_worker(volatile struct rs_data *d) {
    if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != RS_WORKER_STOPPED) return;
    u32 exp = RS_WORKER_STOPPED;
    if (!__atomic_compare_exchange_n(&d->worker_state, &exp, RS_WORKER_STARTING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    if (H.base < 0x10000ULL || H.e_worker == 0u) {
        __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE); return;
    }
    pt_attr_init_t    fn_init = (pt_attr_init_t)rs_safe_dlsym("pthread_attr_init");
    pt_attr_setint_t  fn_det  = (pt_attr_setint_t)rs_safe_dlsym("pthread_attr_setdetachstate");
    pt_attr_destroy_t fn_dest = (pt_attr_destroy_t)rs_safe_dlsym("pthread_attr_destroy");
    pt_create_t       fn_cr   = (pt_create_t)rs_safe_dlsym("pthread_create");
    if (!fn_cr) { __atomic_store_n(&d->worker_state, RS_WORKER_STOPPED, __ATOMIC_RELEASE); return; }
    u64 attr[16]; rs_zero(attr, (u32)sizeof(attr));
    if (fn_init) (void)fn_init(attr);
    if (fn_det)  (void)fn_det(attr, 1);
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
    u64 fn_inst = (u64)rs_safe_dlsym(s_inst);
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
            (cur_b != RS_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) return 4u;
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
            rc = 5u; break;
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
            d->last = 0u; d->staged = 0u; d->v3_flags = RS_V3_FLAGS_DEFAULT;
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
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 rawnr_avail(void) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    return 0u;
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
    if (raw_val < RS_NROWS) __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
}

__attribute__((noinline))
u32 rawnr_commit(u32 alias) {
    volatile struct rs_data *d = DATA();
    rs_ensure_labels(d);
    d->commits++;
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 row_idx = (st >= 1u && st <= RS_NROWS) ? (st - 1u) : d->last;
    for (u32 i = 0u; i < RS_NROWS; i++) {
        if (RS_ALIASES[i] == alias) { row_idx = i; break; }
    }
    if (row_idx >= RS_NROWS) row_idx = 0u;
    u32 prev_row = d->last;
    d->last = row_idx;

    /* Map 6 exclusive rows (3313..3318) cleanly to all computational modes (0 new leaves/rows/leaks!):
     *   Row 0 (3313): Off
     *   Row 1 (3314): RAW NR 4f/8f/16f DNG (re-click cycles 4f -> 8f -> 16f)
     *   Row 2 (3315): Handheld 8f Align DNG
     *   Row 3 (3316): 3-Shot RAW HDR (.DNG)
     *   Row 4 (3317): 4-Shot Pixel Shift RGB
     *   Row 5 (3318): CinemaDNG Seq (14b) */
    u32 job_mode = RS_MODE_OFF_RESTORE;
    if (row_idx == 1u) {
        u32 sub = (prev_row == 1u) ? ((d->nr_sub_idx + 1u) % 3u) : 0u;
        d->nr_sub_idx = sub;
        job_mode = (sub == 0u) ? RS_MODE_STACK_4F : ((sub == 1u) ? RS_MODE_STACK_8F : RS_MODE_STACK_16F);
    } else if (row_idx == 2u) {
        job_mode = RS_MODE_HANDHELD_8F;
    } else if (row_idx == 3u) {
        job_mode = RS_MODE_HDR_3F;
    } else if (row_idx == 4u) {
        job_mode = RS_MODE_PS4_RGB;
    } else if (row_idx == 5u) {
        job_mode = RS_MODE_CINEMADNG_SEQ;
    }

    if (job_mode == RS_MODE_OFF_RESTORE) {
        __atomic_store_n(&d->pending_mode, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        rs_natv_pill(0u, 0u, 0u);
        rs_toast("RAW LAB \xC2\xB7 OFF & STOCK RESTORED", UX_PRIO_INFO, UX_ACCENT_SLATE, 1800u);
    } else if (rs_cetus_ready()) {
        __atomic_store_n(&d->cancel_req, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->pending_mode, job_mode, __ATOMIC_RELEASE);
        rs_natv_pill(job_mode, 0u, 1u);
        rs_ensure_worker(d);
    } else {
        __atomic_store_n(&d->pending_mode, job_mode, __ATOMIC_RELEASE);
        rs_natv_pill(job_mode, 0u, 1u);
    }
    return 1u;
}

__attribute__((noinline))
u32 rawnr_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    (void)sm;
    volatile struct rs_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    if (!d->hud.active) return 0u;
    if (!dst_virt) return 1u;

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
