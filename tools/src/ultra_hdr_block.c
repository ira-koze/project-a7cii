/*
 * ultra_hdr_block.c — Project a7C II v33.2 Freestanding PIC Block (`ultra_hdr_c2_v1`)
 *                     In-Camera ISO 21496-1 Ultra HDR (Gain Map JPEG) + 15MP Night Pure HDR
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, IMX710 33MP 14-bit ARW + JPEG)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Real-Silicon Data-Integrity & Fsys Safety Guarantees:
 *   - Real-silicon SD I/O via Sony's eSOL PrFILE2 `libInfraFsys.so` (`Fsys_GetDriveLetter("/dev/mmcaa".."/dev/mssdadp1")`,
 *     `Fsys_GetMountDrives`, `Fsys_FindFirst` w/ 0xC30 B ctx in H.data, `Fsys_FindNext`, `Fsys_Open`
 *     `0x01u`/`0x0Eu`, `Fsys_Read`, `Fsys_Write`, `Fsys_Seek`, `Fsys_Flush`, `Fsys_FlushVolume`,
 *     `Fsys_Mkdir`, `Fsys_Rename`, `Fsys_Remove`), with POSIX `/mnt/sd*` fallback only when `libInfraFsys.so`
 *     is absent (QEMU bench). Strictly removable SD only — 0 NAND!
 *   - Clear UX_PRIO_ACTION Feedback:
 *       * Detects JPEG-only or RAW-only captures and emits `"UHDR · SET RAW+JPEG TO GENERATE"`.
 *       * Emits `"UHDR · SAVED 105UHDR/UHDR0001"` / `"UHDR · IN-PLACE +2EV SAVED"` on real save.
 *       * Emits `"UHDR · SET UNCOMPRESSED RAW"` when compressed ARW is skipped.
 *       * Calls `request_appfw_redraw()` on every toast & keeps Playback `UHDR` badge visibly lit.
 *   - STILL_STAT (`0x0285F25C -> 0x07E5D5F8`) == 0 gate + 2-poll (>= 250 ms) ARW & JPG size
 *     stability barrier + strict MPF/EOI/SOI verification + safe In-Place `.BAK` swap!
 *   - Strict `<= 3` simultaneous open handles (`uhdr_fd_track_acquire`), `O_DIRECTORY=0x4000`,
 *     instant `0 ms` Playback preemption (`sysmode == 4`), fused REC check (`0x07E54C20` + `0x07E54C38`),
 *     `< 1.7 MB` unioned anonymous mmap unmapped (`mmap_live == 0`) when idle / Off / L38!
 */
#if defined(HOST_TEST) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#endif
#include "ultra_hdr_core.h"
#if defined(HOST_TEST) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

typedef uh_u8  u8;
typedef uh_u16 u16;
typedef uh_u32 u32;
typedef uh_i32 i32;
typedef uh_u64 u64;
typedef uh_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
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

#define FSYS_O_RDONLY         0x01u /* READ */
#define FSYS_O_WR_NEW         0x0Eu /* WRITE(0x02) | CREATE(0x04) | TRUNCATE(0x08) */
#define FSYS_FIND_ATTR_ALL    0x80u /* Verified @ IFSYS_DirLong 0x28f1c */
#define FSYS_FIND_CTX_BYTES   0xC30u /* Fsys_FindFirst 0x336d8 memsets 0xC28 bytes! */

struct uhdr_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "ultra_hdr_pool.h"
#else
#ifndef UHDR_NLABELS
#define UHDR_NLABELS 7u
static const u32 UHDR_ALIASES[UHDR_NROWS] = { 1289u, 1290u, 1291u, 1292u, 1293u, 1294u };
#endif
#endif

#include "ux_toast_bus.h"

#define UHDR_WORKER_STOPPED   0u
#define UHDR_WORKER_STARTING  1u
#define UHDR_WORKER_RUNNING   2u

#define UH_AT_FDCWD           (-100L)
#define UH_NR_MKDIRAT         34L
#define UH_NR_UNLINKAT        35L
#define UH_NR_RENAMEAT        38L
#define UH_NR_OPENAT          56L
#define UH_NR_CLOSE           57L
#define UH_NR_GETDENTS64      61L
#define UH_NR_LSEEK           62L
#define UH_NR_PREAD64         67L
#define UH_NR_PWRITE64        68L
#define UH_NR_FSYNC           82L
#define UH_NR_NANOSLEEP       101L
#define UH_NR_MUNMAP          215L
#define UH_NR_MMAP            222L

#define UH_O_RDONLY           0x0000L
#define UH_O_WRONLY           0x0001L
#define UH_O_RDWR             0x0002L
#define UH_O_CREAT            0x0040L
#define UH_O_TRUNC            0x0200L
#define UH_O_DIRECTORY        0x4000L
#define UH_O_WR_NEW           (UH_O_WRONLY | UH_O_CREAT | UH_O_TRUNC)

_Static_assert(UH_O_DIRECTORY == UHDR_AARCH64_O_DIRECTORY, "AArch64 O_DIRECTORY must be 0x4000");

struct uhdr_hdr {
    u32 magic, version; /* +0x00: 'UHDR', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 8 KB anonymous RW control block */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: uhdr_worker_main */
    u32 e_hook;         /* +0x34: uhdr_render_offbitmap */
    u32 peer_off;       /* +0x38: 0x0080 (offset of uhdr_peer_status_t in H.data) */
    u32 pad0;           /* +0x3c */
};

_Static_assert(sizeof(struct uhdr_hdr) == 0x40u, "uhdr_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct uhdr_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct uhdr_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct uhdr_hdr, e_hook)   == 0x34u, "hdr.e_hook");
_Static_assert(__builtin_offsetof(struct uhdr_hdr, peer_off) == 0x38u, "hdr.peer_off");

#define UHDR_SCRATCH_MMAP_BYTES (((sizeof(uhdr_scratch_t)) + 4095ULL) & ~4095ULL)

/* 8 KB anonymous RW volatile control page (H.data) */
struct uhdr_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & safety telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): uhdr_mode_t (0..5) */
    u32 open_fds;           /* +0x28 (dw[10]): current open handle count (ALWAYS <= 3!) */
    u32 peak_open_fds;      /* +0x2c (dw[11]): lifetime peak simultaneous open handles (<= 3!) */
    u32 mmap_live;          /* +0x30 (dw[12]): active anonymous mmap scratch count (0 on Off/L38!) */
    u32 encoded_cnt;        /* +0x34 (dw[13]): completed ISO 21496-1 Ultra HDR JPEGs */
    u32 playback_yields;    /* +0x38 (dw[14]): instant 0 ms Playback preemptions */
    u32 comp_skipped;       /* +0x3c (dw[15]): unsupported compressed ARWs skipped safely */
    u32 fd_cap_blocks;      /* +0x40 (dw[16]): refused opens if handle cap reached */
    u32 frames_blitted;     /* +0x44 (dw[17]): Playback/LiveView UHDR badges rendered */
    u32 worker_spawns;      /* +0x48 (dw[18]) */
    u32 worker_exits;       /* +0x4c (dw[19]) */

    /* 0x50..0x7f: Extended counters & alignment to exact 0x0080 peer struct offset */
    u32 out_seq;            /* +0x50: reboot-safe monotonic 105UHDR/UHDRxxxx.JPG sequence */
    u32 last_pair_hash;     /* +0x54: deduplicate last encoded stem */
    u32 last_out_bytes;     /* +0x58 */
    u32 wakeup_calls;       /* +0x5c */
    u64 libobj_base;        /* +0x60 */
    u64 scratch_ptr;        /* +0x68 */
    u32 last_sysmode;       /* +0x70 */
    u32 peer_seqlock;       /* +0x74: even=stable, odd=updating d->peer */
    u32 seq_scanned;        /* +0x78: 1 once reboot-safe 105UHDR scan ran */
    u32 fsys_avail;         /* +0x7c: 1 when libInfraFsys.so resolved */

    /* 0x80..0xbf: Clean 64-byte 'UHDR' Peer Struct for Playback HUD (`integrator-v33`) */
    uhdr_peer_status_t peer;

    /* 0xc0+: Stability barrier, Fsys resolver state, runtime label slots & scan scratch */
    uhdr_size_barrier_t barrier;
    u32 fsys_resolved;
    u32 active_is_fsys;
    u32 fsys_drive_ch;
    u32 last_mismatch_hash;
    u32 startup_grace_ticks;
    u32 no_sd_toasted;
    u64 fn_fsys_get_mount_drives;
    u64 fn_fsys_get_drive_letter;
    u64 fn_fsys_find_first;
    u64 fn_fsys_find_next;
    u64 fn_fsys_open;
    u64 fn_fsys_close;
    u64 fn_fsys_read;
    u64 fn_fsys_write;
    u64 fn_fsys_seek;
    u64 fn_fsys_flush;
    u64 fn_fsys_flush_vol;
    u64 fn_fsys_mkdir;
    u64 fn_fsys_rename;
    u64 fn_fsys_remove;
    u64  rec[2u * UHDR_NLABELS];
    union {
        u8 dirent_buf[2048u];
        u8 fsys_find_ctx[FSYS_FIND_CTX_BYTES]; /* 0xC30 >= 0xC28 bytes for Fsys_FindFirst! */
    } scan_buf;
    char last_stem[32u];
    char cam_dir_name[16u];
    char out_parent_dir[96u];
    char arw_path[160u];
    char jpg_path[160u];
    char tmp_path[160u];
    char dst_path[160u];
    char bak_path[160u];
};

_Static_assert(__builtin_offsetof(struct uhdr_data, shutdown)        == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct uhdr_data, worker_state)    == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct uhdr_data, mode)            == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct uhdr_data, open_fds)        == 0x28u, "dw[10] open_fds");
_Static_assert(__builtin_offsetof(struct uhdr_data, peak_open_fds)   == 0x2cu, "dw[11] peak_open_fds");
_Static_assert(__builtin_offsetof(struct uhdr_data, mmap_live)       == 0x30u, "dw[12] mmap_live");
_Static_assert(__builtin_offsetof(struct uhdr_data, encoded_cnt)     == 0x34u, "dw[13] encoded_cnt");
_Static_assert(__builtin_offsetof(struct uhdr_data, playback_yields) == 0x38u, "dw[14] playback_yields");
_Static_assert(__builtin_offsetof(struct uhdr_data, peer)            == UHDR_PEER_DATA_OFF, "peer @ +0x80");
_Static_assert(sizeof(struct uhdr_data) <= 8192u, "uhdr_data must fit in 8 KB control page");

static inline int uhdr_fd_track_acquire(volatile struct uhdr_data *d) {
    u32 cur = __atomic_load_n(&d->open_fds, __ATOMIC_ACQUIRE);
    for (;;) {
        if (cur >= UHDR_MAX_OPEN_FDS) {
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

static inline void uhdr_fd_track_release(volatile struct uhdr_data *d) {
    u32 cur = __atomic_load_n(&d->open_fds, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->open_fds, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

static inline void uhdr_peer_publish(volatile struct uhdr_data *d, u32 mode, u32 state,
                                     u32 prog_pct, u32 badge_vis) {
    uhdr_peer_status_t st;
    uh_zero(&st, (u32)sizeof(st));
    st.magic             = UHDR_MAGIC;
    st.version           = UHDR_VERSION;
    st.active_mode       = mode;
    st.worker_state      = state;
    st.headroom_ev_milli = uhdr_mode_headroom_milli(mode);
    st.badge_visible     = badge_vis;
    st.is_night_15mp     = (mode == (u32)UHDR_MODE_NIGHT_15MP) ? 1u : 0u;
    st.encoded_count     = d->encoded_cnt;
    st.progress_pct      = (prog_pct <= 100u) ? prog_pct : 100u;
    st.seq               = d->peer.seq + 1u;
    if (st.seq == 0u) st.seq = 1u;
    uhdr_format_badge(st.badge_label, &st);

    u32 sq = __atomic_load_n(&d->peer_seqlock, __ATOMIC_RELAXED);
    __atomic_store_n(&d->peer_seqlock, sq + 1u, __ATOMIC_RELEASE);
    const u8 *sp = (const u8 *)&st;
    volatile u8 *dp = (volatile u8 *)&d->peer;
    for (u32 i = 0u; i < (u32)sizeof(st); i++) dp[i] = sp[i];
    __atomic_store_n(&d->peer_seqlock, sq + 2u, __ATOMIC_RELEASE);
}

/* Wave 40 (#339): Strict 0-NAND removable-SD-only probe via Ver. 2.01 libInfraFsys.so.
 * MBR SDHC/SDXC mounts at /dev/mmcaa (dev_idx 14), NOT superfloppy /dev/mmca (dev_idx 11).
 * Collects unique mounted removable SD drive letters into out_drvs[0..7] (strictly fail-closed, 0 NAND!). */
static __attribute__((used, noinline))
u32 uhdr_collect_sd_drives(fsys_get_drive_letter_t fn_gdl, fsys_get_mount_drives_t fn_gmd, char out_drvs[8]) {
    if (!fn_gdl || !out_drvs) return 0u;
    u32 mask = fn_gmd ? fn_gmd() : 0x03FFFFFFu;
    if (mask == 0u) return 0u;
    static const char k_sd_devs[] =
        "/nondev/rm2\0/nondev/rm1\0/nondev/rm3\0"
        "/dev/mmcaa\0/dev/mmca\0/dev/mmcab\0/dev/mmcac\0/dev/mmcad\0"
        "/dev/mmcba\0/dev/mmcb\0/dev/mmcbb\0/dev/mmcbc\0/dev/mmcbd\0"
        "/dev/mmcca\0/dev/mmcc\0/dev/mssdadp0\0/dev/mssdadp1\0";
    u32 n_cand = 0u;
    for (const char *p = k_sd_devs; *p && n_cand < 8u; ) {
        int raw_d = fn_gdl(p);
        char ch = uh_upper((char)(raw_d & 0xFF));
        if (ch >= 'A' && ch <= 'Z' && ((mask >> (u32)(ch - 'A')) & 1u) != 0u) {
            u32 dup = 0u;
            for (u32 k = 0u; k < n_cand; k++) if (out_drvs[k] == ch) { dup = 1u; break; }
            if (!dup) out_drvs[n_cand++] = ch;
        }
        while (*p++) {}
    }
    return n_cand;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct uhdr_hdr H = {
    UHDR_MAGIC, UHDR_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, UHDR_NROWS, 0u, 0u, UHDR_PEER_DATA_OFF, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct uhdr_data *)H.data)

static inline i64 uh_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void uh_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)uh_sc(UH_NR_NANOSLEEP, (i64)&ts, 0, 0, 0, 0, 0);
}

static int uh_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

static u32 read_sysmode(void) {
    if (!uh_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    if (uh_prologue_ok(H.base, APPFW_REC_STATUS_MASTER, G_REC_STATUS_MASTER, 5u)) {
        u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_MASTER_OFF);
        if (st >= 1u && st <= 3u) return st;
    }
    if (uh_prologue_ok(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        u32 st = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
        if (st >= 1u && st <= 3u) return st;
    }
    return 0u;
}

static u32 read_still_stat(void) {
    if (!uh_prologue_ok(H.base, APPFW_GETTER_STILL_STAT, G_STILL_STAT, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_STILL_STAT_OFF);
}

static void request_appfw_redraw(void) {
    volatile struct uhdr_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!uh_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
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
}

static void uhdr_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_ULTRA_HDR, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
        request_appfw_redraw();
    }
}

static u64 uhdr_fsys_plt_fallback(u32 plt_off, u32 got_off) {
    int rdy = (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
    return (u64)fsys_cmn_plt_fallback(H.base, rdy, (u64)plt_off, (u64)got_off);
}

/* Resolve Sony Ver. 2.01 libInfraFsys.so symbols once via dlsym(0, "Fsys_*") + verified appFw.so PLT fallbacks */
__attribute__((noinline))
static u32 uhdr_ensure_fsys(volatile struct uhdr_data *d) {
    if (d->fsys_resolved) return d->fsys_avail;
    d->fsys_resolved = 1u;
    d->fsys_avail    = 0u;
    if (H.base < 0x10000ULL) return 0u;

    dlsym_t dl = (dlsym_t)0;
    if (uh_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u) &&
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

    if (d->fn_fsys_get_drive_letter < 0x10000ULL) d->fn_fsys_get_drive_letter = uhdr_fsys_plt_fallback(0x0165d660u, 0x05bc1338u);
    if (d->fn_fsys_find_first       < 0x10000ULL) d->fn_fsys_find_first       = uhdr_fsys_plt_fallback(0x0165d610u, 0x05bc1310u);
    if (d->fn_fsys_find_next        < 0x10000ULL) d->fn_fsys_find_next        = uhdr_fsys_plt_fallback(0x0165f550u, 0x05bc22b0u);
    if (d->fn_fsys_open             < 0x10000ULL) d->fn_fsys_open             = uhdr_fsys_plt_fallback(0x0165e3f0u, 0x05bc1a00u);
    if (d->fn_fsys_close            < 0x10000ULL) d->fn_fsys_close            = uhdr_fsys_plt_fallback(0x0165fa20u, 0x05bc2518u);
    if (d->fn_fsys_read             < 0x10000ULL) d->fn_fsys_read             = uhdr_fsys_plt_fallback(0x0165dcc0u, 0x05bc1668u);
    if (d->fn_fsys_write            < 0x10000ULL) d->fn_fsys_write            = uhdr_fsys_plt_fallback(0x0165db20u, 0x05bc1598u);
    if (d->fn_fsys_seek             < 0x10000ULL) d->fn_fsys_seek             = uhdr_fsys_plt_fallback(0x0165e460u, 0x05bc1a38u);
    if (d->fn_fsys_mkdir            < 0x10000ULL) d->fn_fsys_mkdir            = uhdr_fsys_plt_fallback(0x0165e080u, 0x05bc1848u);
    if (d->fn_fsys_rename           < 0x10000ULL) d->fn_fsys_rename           = uhdr_fsys_plt_fallback(0x0165f880u, 0x05bc2448u);
    if (d->fn_fsys_remove           < 0x10000ULL) d->fn_fsys_remove           = uhdr_fsys_plt_fallback(0x0165da00u, 0x05bc1508u);

    /* Make Fsys_GetMountDrives / Fsys_Flush / Fsys_FlushVolume optional (#339) */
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

/* Unified SD File Handle (Fsys primary on real silicon, POSIX fallback on QEMU/Linux) */
typedef struct {
    u32   is_fsys;
    u32   is_open;
    i64   fd;
    void *hdl;
} uhdr_file_t;

static int uhdr_file_open_ro(volatile struct uhdr_data *d, u32 is_fsys, const char *path, uhdr_file_t *out) {
    out->is_fsys = is_fsys;
    out->is_open = 0u;
    out->fd      = -1;
    out->hdl     = (void *)0;
    if (!uhdr_fd_track_acquire(d)) return 0;
    if (is_fsys) {
        void *h = (void *)0;
        int rc = ((fsys_open_t)d->fn_fsys_open)(path, &h, FSYS_O_RDONLY);
        if (rc != 0 || !h) { uhdr_fd_track_release(d); return 0; }
        out->hdl     = h;
        out->is_open = 1u;
        return 1;
    }
    i64 fd = uh_sc(UH_NR_OPENAT, UH_AT_FDCWD, (i64)path, UH_O_RDONLY, 0, 0, 0);
    if (fd < 0) { uhdr_fd_track_release(d); return 0; }
    out->fd      = fd;
    out->is_open = 1u;
    return 1;
}

static int uhdr_file_open_wr_new(volatile struct uhdr_data *d, u32 is_fsys, const char *path, uhdr_file_t *out) {
    out->is_fsys = is_fsys;
    out->is_open = 0u;
    out->fd      = -1;
    out->hdl     = (void *)0;
    if (!uhdr_fd_track_acquire(d)) return 0;
    if (is_fsys) {
        void *h = (void *)0;
        int rc = ((fsys_open_t)d->fn_fsys_open)(path, &h, FSYS_O_WR_NEW);
        if (rc != 0 || !h) { uhdr_fd_track_release(d); return 0; }
        out->hdl     = h;
        out->is_open = 1u;
        return 1;
    }
    i64 fd = uh_sc(UH_NR_OPENAT, UH_AT_FDCWD, (i64)path, UH_O_WR_NEW, 0644, 0, 0);
    if (fd < 0) { uhdr_fd_track_release(d); return 0; }
    out->fd      = fd;
    out->is_open = 1u;
    return 1;
}

static void uhdr_file_close(volatile struct uhdr_data *d, uhdr_file_t *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) {
        if (f->hdl) (void)((fsys_close_t)d->fn_fsys_close)(f->hdl);
        f->hdl = (void *)0;
    } else {
        if (f->fd >= 0) (void)uh_sc(UH_NR_CLOSE, f->fd, 0, 0, 0, 0, 0);
        f->fd = -1;
    }
    f->is_open = 0u;
    uhdr_fd_track_release(d);
}

static i64 uhdr_file_size(volatile struct uhdr_data *d, uhdr_file_t *f) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        int rc = ((fsys_seek_t)d->fn_fsys_seek)(f->hdl, 0, 2 /* SEEK_END */, &pos);
        return (rc == 0) ? (i64)pos : -1;
    }
    return uh_sc(UH_NR_LSEEK, f->fd, 0, 2, 0, 0, 0);
}

static i64 uhdr_file_pread_all(volatile struct uhdr_data *d, uhdr_file_t *f, u8 *buf, u32 len, u64 off) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 npos = 0ULL;
        if (((fsys_seek_t)d->fn_fsys_seek)(f->hdl, (i64)off, 0 /* SEEK_SET */, &npos) != 0) return -1;
        u32 done = 0u;
        while (done < len) {
            u32 ch = len - done;
            if (ch > 262144u) ch = 262144u;
            int r = ((fsys_read_t)d->fn_fsys_read)(f->hdl, (void *)(buf + done), (int)ch);
            if (r <= 0) return -1;
            done += (u32)r;
        }
        return (i64)done;
    }
    u32 done = 0u;
    while (done < len) {
        i64 r = uh_sc(UH_NR_PREAD64, f->fd, (i64)(buf + done), (i64)(len - done), (i64)(off + done), 0, 0);
        if (r <= 0) return -1;
        done += (u32)r;
    }
    return (i64)done;
}

static i64 uhdr_file_pwrite_all(volatile struct uhdr_data *d, uhdr_file_t *f, const u8 *buf, u32 len, u64 off) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 npos = 0ULL;
        if (((fsys_seek_t)d->fn_fsys_seek)(f->hdl, (i64)off, 0 /* SEEK_SET */, &npos) != 0) return -1;
        u32 done = 0u;
        while (done < len) {
            u32 ch = len - done;
            if (ch > 262144u) ch = 262144u;
            int w = ((fsys_write_t)d->fn_fsys_write)(f->hdl, (const void *)(buf + done), (int)ch);
            if (w <= 0) return -1;
            done += (u32)w;
        }
        return (i64)done;
    }
    u32 done = 0u;
    while (done < len) {
        i64 w = uh_sc(UH_NR_PWRITE64, f->fd, (i64)(buf + done), (i64)(len - done), (i64)(off + done), 0, 0);
        if (w <= 0) return -1;
        done += (u32)w;
    }
    return (i64)done;
}

static int uhdr_file_flush(volatile struct uhdr_data *d, uhdr_file_t *f) {
    if (!f || !f->is_open) return 0;
    if (f->is_fsys) return (d->fn_fsys_flush >= 0x10000ULL) ? ((((fsys_flush_t)d->fn_fsys_flush)(f->hdl) == 0) ? 1 : 0) : 1;
    return (uh_sc(UH_NR_FSYNC, f->fd, 0, 0, 0, 0, 0) >= 0) ? 1 : 0;
}

static void uhdr_path_unlink(volatile struct uhdr_data *d, u32 is_fsys, const char *path) {
    if (is_fsys) (void)((fsys_remove_t)d->fn_fsys_remove)(path);
    else (void)uh_sc(UH_NR_UNLINKAT, UH_AT_FDCWD, (i64)path, 0, 0, 0, 0);
}

static i64 uhdr_posix_open_dir(volatile struct uhdr_data *d, const char *path) {
    if (!uhdr_fd_track_acquire(d)) return -24;
    i64 fd = uh_sc(UH_NR_OPENAT, UH_AT_FDCWD, (i64)path, UH_O_RDONLY | UH_O_DIRECTORY, 0, 0, 0);
    if (fd < 0) uhdr_fd_track_release(d);
    return fd;
}

static void uhdr_posix_close_dir(volatile struct uhdr_data *d, i64 fd) {
    if (fd >= 0) {
        (void)uh_sc(UH_NR_CLOSE, fd, 0, 0, 0, 0, 0);
        uhdr_fd_track_release(d);
    }
}

static uhdr_scratch_t *uhdr_alloc_scratch(volatile struct uhdr_data *d) {
    i64 p = uh_sc(UH_NR_MMAP, 0, (i64)UHDR_SCRATCH_MMAP_BYTES, 3, 0x22, -1, 0);
    if (p < 0 || (u64)p < 0x10000ULL) return (uhdr_scratch_t *)0;
    __atomic_add_fetch(&d->mmap_live, 1u, __ATOMIC_RELAXED);
    __atomic_store_n(&d->scratch_ptr, (u64)p, __ATOMIC_RELEASE);
    return (uhdr_scratch_t *)p;
}

static void uhdr_free_scratch(volatile struct uhdr_data *d, uhdr_scratch_t *sc) {
    if (!sc) return;
    __atomic_store_n(&d->scratch_ptr, 0ULL, __ATOMIC_SEQ_CST);
    (void)uh_sc(UH_NR_MUNMAP, (i64)sc, (i64)UHDR_SCRATCH_MMAP_BYTES, 0, 0, 0, 0);
    u32 cur = __atomic_load_n(&d->mmap_live, __ATOMIC_ACQUIRE);
    while (cur > 0u) {
        if (__atomic_compare_exchange_n(&d->mmap_live, &cur, cur - 1u, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) break;
    }
}

struct uh_dirent64 { u64 d_ino; i64 d_off; u16 d_reclen; u8 d_type; char d_name[1]; };

static int uhdr_should_yield_now(volatile struct uhdr_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 1;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == (u32)UHDR_MODE_OFF || mode >= (u32)UHDR_MODE_COUNT) return 1;
    u32 sm = read_sysmode();
    d->last_sysmode = sm;
    if (sm == 4u) {
        __atomic_add_fetch(&d->playback_yields, 1u, __ATOMIC_RELAXED);
        return 1;
    }
    if (read_rec_status() != 0u || read_still_stat() != 0u) return 1;
    return 0;
}

static u32 uh_str_hash(const char *s) {
    u32 h = 2166136261u;
    while (*s) { h ^= (u8)*s++; h *= 16777619u; }
    return h ? h : 1u;
}

static int uh_endswith_ci(const char *s, const char *suf) {
    u32 ls = 0u, lt = 0u;
    while (s[ls]) ls++;
    while (suf[lt]) lt++;
    if (ls < lt) return 0;
    for (u32 i = 0u; i < lt; i++) {
        if (uh_upper(s[ls - lt + i]) != uh_upper(suf[i])) return 0;
    }
    return 1;
}

static void uh_copy_cstr(char *dst, u32 cap, const char *src) {
    u32 i = 0u;
    if (!dst || cap == 0u) return;
    if (src) {
        while (src[i] != '\0' && i + 1u < cap) { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

/* Reboot- & card-swap-safe scan of `<dcim_root>/105UHDR` right before emitting a new file */
__attribute__((noinline))
static void uhdr_scan_out_seq_once(volatile struct uhdr_data *d, u32 is_fsys, const char *out_dir) {
    u32 max_seq = 0u;
    if (is_fsys) {
        char pat[112];
        u32 p = 0u;
        p = uh_append_str(pat, p, sizeof(pat), out_dir);
        (void)uh_append_str(pat, p, sizeof(pat), "/*");
        void *ctx = (void *)d->scan_buf.fsys_find_ctx;
        if (((fsys_find_first_t)d->fn_fsys_find_first)(pat, FSYS_FIND_ATTR_ALL, ctx) == 0) {
            for (u32 guard = 0u; guard < 16384u; guard++) {
                const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
                u32 seq = 0u;
                if (nm && uhdr_parse_out_seq(nm, &seq) && seq > max_seq) max_seq = seq;
                if (((fsys_find_next_t)d->fn_fsys_find_next)(ctx) != 0) break;
            }
        }
    } else {
        i64 dfd = uhdr_posix_open_dir(d, out_dir);
        if (dfd < 0) return;
        for (;;) {
            i64 n = uh_sc(UH_NR_GETDENTS64, dfd, (i64)d->scan_buf.dirent_buf,
                          (i64)sizeof(d->scan_buf.dirent_buf), 0, 0, 0);
            if (n <= 0) break;
            i64 off = 0;
            while (off < n) {
                const struct uh_dirent64 *de = (const struct uh_dirent64 *)(d->scan_buf.dirent_buf + off);
                if (de->d_reclen == 0u) break;
                u32 seq = 0u;
                if (uhdr_parse_out_seq(de->d_name, &seq) && seq > max_seq) max_seq = seq;
                off += de->d_reclen;
            }
        }
        uhdr_posix_close_dir(d, dfd);
    }
    d->seq_scanned = 1u;
    d->out_seq = max_seq;
}

/* Stream-encode one paired ARW + JPG on SD with strictly <= 2 simultaneous open handles,
 * 256 KB header probes, 32 KB scratch SR2 decrypt, EOI/SOI verification & safe Fsys/POSIX rename! */
__attribute__((noinline))
static u32 uhdr_encode_file_pair(volatile struct uhdr_data *d, uhdr_scratch_t *sc, u32 mode) {
    if (uhdr_should_yield_now(d)) return (u32)UHDR_ERR_PREEMPTED;
    u32 is_fsys = d->active_is_fsys;

    /* Pass 1 (1 handle open): Parse ARW header (256 KB probe) + stream 64-row bands, then CLOSE .ARW! */
    uhdr_file_t f_arw;
    if (!uhdr_file_open_ro(d, is_fsys, (const char *)d->arw_path, &f_arw)) return (u32)UHDR_ERR_IO;

    i64 arw_sz = uhdr_file_size(d, &f_arw);
    if (arw_sz < 4096) { uhdr_file_close(d, &f_arw); return (u32)UHDR_ERR_BAD_ARW; }
    u32 probe_n = ((u64)arw_sz < (u64)UHDR_ARW_HDR_PROBE) ? (u32)arw_sz : UHDR_ARW_HDR_PROBE;
    if (uhdr_file_pread_all(d, &f_arw, sc->hdr_probe, probe_n, 0ULL) < 0) {
        uhdr_file_close(d, &f_arw);
        return (u32)UHDR_ERR_IO;
    }

    uhdr_arw_info_t arw;
    u32 rc = uhdr_parse_arw_header(sc->hdr_probe, probe_n, (u64)arw_sz, sc->work.sr2_dec, &arw);
    if (rc != (u32)UHDR_OK) {
        if (rc == (u32)UHDR_ERR_UNSUP_COMP) d->comp_skipped++;
        uhdr_file_close(d, &f_arw);
        return rc;
    }

    uhdr_params_t p;
    uhdr_configure_params(mode, arw.width, arw.height, &p);
    uh_zero(sc->gm_buf, p.gm_w * p.gm_h);

    for (u32 y0 = 0u; y0 < arw.height; y0 += UHDR_BAND_ROWS) {
        if (uhdr_should_yield_now(d)) { uhdr_file_close(d, &f_arw); return (u32)UHDR_ERR_PREEMPTED; }
        u32 bh = arw.height - y0;
        if (bh > UHDR_BAND_ROWS) bh = UHDR_BAND_ROWS;
        u32 bytes = bh * arw.width * 2u;
        u64 foff  = (u64)arw.strip_offset + (u64)y0 * (u64)arw.width * 2ULL;
        if (uhdr_file_pread_all(d, &f_arw, (u8 *)sc->work.raw_band, bytes, foff) < 0) {
            uhdr_file_close(d, &f_arw);
            return (u32)UHDR_ERR_IO;
        }
        uhdr_process_raw_band(sc->work.raw_band, y0, bh, &arw, &p, sc->gm_buf);
        u32 pct = ((y0 + bh) * 75u) / arw.height;
        uhdr_peer_publish(d, mode, (u32)UHDR_STATE_ENCODING, pct, 1u);
    }
    uhdr_file_close(d, &f_arw); /* 0 handles open! */

    if (uhdr_should_yield_now(d)) return (u32)UHDR_ERR_PREEMPTED;
    if (p.is_night_15mp) uhdr_smooth_gain_map_3x3(sc->gm_buf, sc->work.post.gm_tmp, p.gm_w, p.gm_h);

    u32 gm_jpeg_len = uhdr_encode_gainmap_jpeg(sc->gm_buf, p.gm_w, p.gm_h,
                                               p.headroom_ev_milli,
                                               sc->work.post.gm_jpeg, UHDR_GM_JPEG_CAP,
                                               sc->xmp_gm, sc->iso_gm);
    if (gm_jpeg_len == 0u) return (u32)UHDR_ERR_OUT_CAP;
    uhdr_peer_publish(d, mode, (u32)UHDR_STATE_ENCODING, 85u, 1u);

    /* Pass 2 (max 2 handles open simultaneously: src .JPG + dst .TMP) */
    uhdr_file_t f_jpg;
    if (!uhdr_file_open_ro(d, is_fsys, (const char *)d->jpg_path, &f_jpg)) return (u32)UHDR_ERR_IO;
    i64 jpg_sz = uhdr_file_size(d, &f_jpg);
    if (jpg_sz < 64 || jpg_sz > 67108864L) { uhdr_file_close(d, &f_jpg); return (u32)UHDR_ERR_BAD_JPEG; }
    u32 jprobe = ((u64)jpg_sz < (u64)UHDR_JPG_HDR_PROBE) ? (u32)jpg_sz : UHDR_JPG_HDR_PROBE;
    if (uhdr_file_pread_all(d, &f_jpg, sc->hdr_probe, jprobe, 0ULL) < 0) {
        uhdr_file_close(d, &f_jpg);
        return (u32)UHDR_ERR_IO;
    }

    uhdr_jpeg_info_t jpg;
    rc = uhdr_parse_sony_jpeg_buf(sc->hdr_probe, jprobe, (u32)jpg_sz, &jpg);
    if (rc != (u32)UHDR_OK || jpg.has_xmp) {
        uhdr_file_close(d, &f_jpg);
        return (rc == (u32)UHDR_OK) ? (u32)UHDR_ERR_ALREADY_HDR : rc;
    }

    /* MANDATORY 2-byte EOI/SOI integrity checks before touching .TMP or rename! */
    {
        u8 eoi[2] = { 0u, 0u };
        if (jpg.primary_end < 4u || (u64)jpg.primary_end > (u64)jpg_sz ||
            uhdr_file_pread_all(d, &f_jpg, eoi, 2u, (u64)jpg.primary_end - 2ULL) < 0 ||
            eoi[0] != 0xFFu || eoi[1] != 0xD9u) {
            uhdr_file_close(d, &f_jpg);
            return (u32)UHDR_ERR_BAD_JPEG;
        }
        if (jpg.preview_len > 0u) {
            u8 psoi[2] = { 0u, 0u }, peoi[2] = { 0u, 0u };
            if ((u64)jpg.preview_off + (u64)jpg.preview_len > (u64)jpg_sz ||
                uhdr_file_pread_all(d, &f_jpg, psoi, 2u, (u64)jpg.preview_off) < 0 ||
                uhdr_file_pread_all(d, &f_jpg, peoi, 2u, (u64)jpg.preview_off + (u64)jpg.preview_len - 2ULL) < 0 ||
                psoi[0] != 0xFFu || psoi[1] != 0xD8u || peoi[0] != 0xFFu || peoi[1] != 0xD9u) {
                uhdr_file_close(d, &f_jpg);
                return (u32)UHDR_ERR_BAD_JPEG;
            }
        }
    }

    static const u8 k_min_prev_stub[20] = {
        0xFFu, 0xD8u, 0xFFu, 0xE0u, 0x00u, 0x0Eu, 'J','F','I','F', 0x00u,
        0x01u, 0x01u, 0x00u, 0x00u, 0x01u, 0x00u, 0x01u, 0xFFu, 0xD9u
    };
    u32 prev_len = (jpg.preview_len > 0u) ? jpg.preview_len : (u32)sizeof(k_min_prev_stub);
    u32 xmp_pri_len = uhdr_build_primary_xmp_app1(sc->xmp_pri, sizeof(sc->xmp_pri),
                                                  prev_len, gm_jpeg_len, p.headroom_ev_milli,
                                                  p.is_night_15mp);
    u32 iso_pri_len = uhdr_build_iso21496_primary_app2(sc->iso_gm, sizeof(sc->iso_gm));
    u32 mpf_len     = 4u + UHDR_MPF_APP2_PAYLOAD_LEN;
    u32 old_mpf_len = (jpg.mpf_seg_off >= jpg.insert_off &&
                       jpg.mpf_seg_off + jpg.mpf_seg_len <= jpg.primary_end)
                      ? jpg.mpf_seg_len : 0u;
    u32 pri_out_len   = jpg.primary_end - old_mpf_len + xmp_pri_len + iso_pri_len + mpf_len;
    u32 mpf_tiff_base = jpg.insert_off + xmp_pri_len + iso_pri_len + 8u;
    u32 prev_out_off  = pri_out_len;
    u32 gm_out_off    = prev_out_off + prev_len;

    (void)uhdr_build_mpf_3entry_app2(sc->mpf_app2, sizeof(sc->mpf_app2),
                                     pri_out_len,
                                     prev_len, prev_out_off - mpf_tiff_base,
                                     gm_jpeg_len, gm_out_off - mpf_tiff_base);

    uhdr_file_t f_tmp;
    if (!uhdr_file_open_wr_new(d, is_fsys, (const char *)d->tmp_path, &f_tmp)) {
        uhdr_file_close(d, &f_jpg);
        return (u32)UHDR_ERR_IO;
    }

    u64 wpos = 0ULL;
    int io_ok = 1;
    #define STREAM_COPY_JPG(soff_, slen_) do { \
        u32 rem_ = (slen_); u64 cur_ = (soff_); \
        while (rem_ > 0u && io_ok > 0) { \
            if (uhdr_should_yield_now(d)) { io_ok = -1; break; } \
            u32 ch_ = (rem_ > UHDR_JPG_HDR_PROBE) ? UHDR_JPG_HDR_PROBE : rem_; \
            if (uhdr_file_pread_all(d, &f_jpg, sc->hdr_probe, ch_, cur_) < 0 || \
                uhdr_file_pwrite_all(d, &f_tmp, sc->hdr_probe, ch_, wpos) < 0) { io_ok = 0; break; } \
            cur_ += ch_; wpos += ch_; rem_ -= ch_; \
        } \
    } while (0)

    STREAM_COPY_JPG(0ULL, jpg.insert_off);
    if (io_ok > 0 && uhdr_file_pwrite_all(d, &f_tmp, sc->xmp_pri, xmp_pri_len, wpos) > 0) wpos += xmp_pri_len; else if (io_ok > 0) io_ok = 0;
    if (io_ok > 0 && uhdr_file_pwrite_all(d, &f_tmp, sc->iso_gm,  iso_pri_len, wpos) > 0) wpos += iso_pri_len; else if (io_ok > 0) io_ok = 0;
    if (io_ok > 0 && uhdr_file_pwrite_all(d, &f_tmp, sc->mpf_app2, mpf_len,    wpos) > 0) wpos += mpf_len;     else if (io_ok > 0) io_ok = 0;

    if (old_mpf_len > 0u) {
        STREAM_COPY_JPG((u64)jpg.insert_off, jpg.mpf_seg_off - jpg.insert_off);
        u32 after = jpg.mpf_seg_off + jpg.mpf_seg_len;
        STREAM_COPY_JPG((u64)after, jpg.primary_end - after);
    } else {
        STREAM_COPY_JPG((u64)jpg.insert_off, jpg.primary_end - jpg.insert_off);
    }
    if (jpg.preview_len > 0u) {
        STREAM_COPY_JPG((u64)jpg.preview_off, jpg.preview_len);
    } else if (io_ok > 0) {
        if (uhdr_file_pwrite_all(d, &f_tmp, k_min_prev_stub, prev_len, wpos) > 0) wpos += prev_len;
        else io_ok = 0;
    }
    if (io_ok > 0) {
        if (uhdr_file_pwrite_all(d, &f_tmp, sc->work.post.gm_jpeg, gm_jpeg_len, wpos) > 0) wpos += gm_jpeg_len;
        else io_ok = 0;
    }
    #undef STREAM_COPY_JPG

    /* Re-verify source JPG length unchanged + flush .TMP before commit rename! */
    if (io_ok > 0) {
        i64 rechk_sz = uhdr_file_size(d, &f_jpg);
        if (rechk_sz != jpg_sz || !uhdr_file_flush(d, &f_tmp)) io_ok = 0;
    }
    uhdr_file_close(d, &f_tmp);
    uhdr_file_close(d, &f_jpg); /* 0 handles open! */

    if (io_ok <= 0) {
        uhdr_path_unlink(d, is_fsys, (const char *)d->tmp_path);
        return (io_ok < 0) ? (u32)UHDR_ERR_PREEMPTED : (u32)UHDR_ERR_IO;
    }

    /* Atomic rename (.TMP -> .JPG) with safe FAT/PrFILE2 In-Place .BAK dance when overwriting!
     * Ver. 2.01 libInfraFsys.so Fsys_Rename @ 0x33e7c takes (old_full_path, new_BASENAME_ONLY)! */
    if (is_fsys) {
        fsys_rename_t p_ren = (fsys_rename_t)d->fn_fsys_rename;
        const char *dst_base = uhdr_path_basename((const char *)d->dst_path);
        const char *bak_base = uhdr_path_basename((const char *)d->bak_path);
        int ren_ok = (p_ren((const char *)d->tmp_path, dst_base) == 0);
        if (!ren_ok && mode == (u32)UHDR_MODE_INPLACE_20 && bak_base[0] != '\0') {
            uhdr_path_unlink(d, 1u, (const char *)d->bak_path);
            if (p_ren((const char *)d->dst_path, bak_base) == 0) {
                if (p_ren((const char *)d->tmp_path, dst_base) == 0) {
                    uhdr_path_unlink(d, 1u, (const char *)d->bak_path);
                    ren_ok = 1;
                } else {
                    (void)p_ren((const char *)d->bak_path, dst_base);
                }
            }
        }
        if (!ren_ok) {
            uhdr_path_unlink(d, 1u, (const char *)d->tmp_path);
            return (u32)UHDR_ERR_IO;
        }
        if (d->fn_fsys_flush_vol >= 0x10000ULL && d->fsys_drive_ch >= (u32)'A' && d->fsys_drive_ch <= (u32)'Z') {
            (void)((fsys_flush_vol_t)d->fn_fsys_flush_vol)((char)d->fsys_drive_ch);
        }
    } else {
        if (uh_sc(UH_NR_RENAMEAT, UH_AT_FDCWD, (i64)d->tmp_path, UH_AT_FDCWD, (i64)d->dst_path, 0, 0) < 0) {
            uhdr_path_unlink(d, 0u, (const char *)d->tmp_path);
            return (u32)UHDR_ERR_IO;
        }
        i64 pfd = uhdr_posix_open_dir(d, (const char *)d->out_parent_dir);
        if (pfd >= 0) {
            (void)uh_sc(UH_NR_FSYNC, pfd, 0, 0, 0, 0, 0);
            uhdr_posix_close_dir(d, pfd);
        }
    }

    d->last_out_bytes = (u32)wpos;
    d->encoded_cnt++;
    uhdr_peer_publish(d, mode, (u32)UHDR_STATE_DONE, 100u, 1u);
    request_appfw_redraw();
    return (u32)UHDR_OK;
}

static void uhdr_maybe_toast_unpaired(volatile struct uhdr_data *d, const char *best_dir, const char *unpaired_stem) {
    char key_str[56];
    u32 p = 0u;
    p = uh_append_str(key_str, p, sizeof(key_str), best_dir);
    p = uh_append_ch(key_str, p, sizeof(key_str), '/');
    (void)uh_append_str(key_str, p, sizeof(key_str), unpaired_stem);
    u32 mh = uh_str_hash(key_str);

    /* Wait ~1.8s grace on initial armed scan so mode toast isn't clobbered; notify IMMEDIATELY on new shots! */
    if (d->last_mismatch_hash == 0u && d->startup_grace_ticks < 12u) return;
    if (mh != d->last_mismatch_hash) {
        d->last_mismatch_hash = mh;
        uhdr_emit_toast("UHDR \xC2\xB7 SET RAW+JPEG TO GENERATE", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2600u);
    }
}

static int uhdr_finalize_pair_paths(volatile struct uhdr_data *d, u32 is_fsys, u32 mode,
                                    const char *dcim_root, const char *best_dir,
                                    const char *cam_dir, const char *best_stem, u32 pair_hash,
                                    i64 arw_sz, i64 jpg_sz) {
    u32 still_st = read_still_stat();
    if (arw_sz <= 0 || jpg_sz <= 0 ||
        !uhdr_barrier_step((uhdr_size_barrier_t *)&d->barrier, still_st, pair_hash, (u64)arw_sz, (u64)jpg_sz)) {
        return 0; /* Wait for SD flush stability before touching files! */
    }

    u32 p = 0u;
    if (mode == (u32)UHDR_MODE_INPLACE_20) {
        (void)uh_append_str((char *)d->out_parent_dir, 0u, sizeof(d->out_parent_dir), cam_dir);
        /* FAT/PrFILE2-safe 8.3 side paths (NO leading dot: `<cam_dir>/<stem>.TMP` & `<stem>.BAK`) */
        (void)uhdr_format_inplace_side_path((char *)d->tmp_path, sizeof(d->tmp_path), cam_dir, best_stem, ".TMP");
        (void)uhdr_format_inplace_side_path((char *)d->bak_path, sizeof(d->bak_path), cam_dir, best_stem, ".BAK");
        (void)uh_append_str((char *)d->dst_path, 0u, sizeof(d->dst_path), (const char *)d->jpg_path);
    } else {
        p = 0u;
        p = uh_append_str((char *)d->out_parent_dir, p, sizeof(d->out_parent_dir), dcim_root);
        (void)uh_append_str((char *)d->out_parent_dir, p, sizeof(d->out_parent_dir), "/105UHDR");
        if (is_fsys) {
            (void)((fsys_mkdir_t)d->fn_fsys_mkdir)((const char *)d->out_parent_dir);
        } else {
            (void)uh_sc(UH_NR_MKDIRAT, UH_AT_FDCWD, (i64)d->out_parent_dir, 0755, 0, 0, 0);
        }
        uhdr_scan_out_seq_once(d, is_fsys, (const char *)d->out_parent_dir);
        u32 next_seq = d->out_seq + 1u;
        char fname[32];
        (void)uhdr_format_out_name(fname, sizeof(fname), next_seq, ".TMP");
        p = 0u;
        p = uh_append_str((char *)d->tmp_path, p, sizeof(d->tmp_path), (const char *)d->out_parent_dir);
        p = uh_append_ch((char *)d->tmp_path, p, sizeof(d->tmp_path), '/');
        (void)uh_append_str((char *)d->tmp_path, p, sizeof(d->tmp_path), fname);

        (void)uhdr_format_out_name(fname, sizeof(fname), next_seq, ".JPG");
        p = 0u;
        p = uh_append_str((char *)d->dst_path, p, sizeof(d->dst_path), (const char *)d->out_parent_dir);
        p = uh_append_ch((char *)d->dst_path, p, sizeof(d->dst_path), '/');
        (void)uh_append_str((char *)d->dst_path, p, sizeof(d->dst_path), fname);
        d->bak_path[0] = '\0';
    }
    d->active_is_fsys = is_fsys;
    uh_copy_cstr((char *)d->cam_dir_name, sizeof(d->cam_dir_name), best_dir);
    uh_copy_cstr((char *)d->last_stem, sizeof(d->last_stem), best_stem);
    return 1;
}

static int uhdr_probe_dcim_offstack_cb(char drv, void *vctx) {
    volatile struct uhdr_data *d = (volatile struct uhdr_data *)vctx;
    if (!d || d->fn_fsys_find_first < 0x10000ULL || drv < 'A' || drv > 'Z') return 0;
    fsys_find_first_t p_ff = (fsys_find_first_t)d->fn_fsys_find_first;
    u8 *fctx = (u8 *)(void *)d->scan_buf.fsys_find_ctx;
    for (u32 i = 0u; i < 64u; ++i) fctx[i] = 0u;
    char pat[12];
    pat[0] = drv; pat[1] = ':'; pat[2] = '/'; pat[3] = 'D';
    pat[4] = 'C'; pat[5] = 'I'; pat[6] = 'M'; pat[7] = '\0';
    if (p_ff(pat, FSYS_FIND_ATTR_ALL, fctx) == 0 && (fctx[0x26u] & 0x10u) != 0u) return 1;
    pat[7] = '/'; pat[8] = '*'; pat[9] = '\0';
    return (p_ff(pat, FSYS_FIND_ATTR_ALL, fctx) == 0) ? 1 : 0;
}

/* Wave 45 canonical 3-Tier zero-NAND SD resolver + multi-slot scan via libInfraFsys.so */
__attribute__((noinline))
static int uhdr_find_newest_pair_fsys(volatile struct uhdr_data *d, u32 mode, int *out_sd_found) {
    *out_sd_found = 0;
    if (d->fn_fsys_get_drive_letter < 0x10000ULL) return 0;

    char cand_drvs[8];
    u32 n_cand = 0u;
    fsys_get_mount_drives_t p_gmd = (d->fn_fsys_get_mount_drives >= 0x10000ULL)
        ? (fsys_get_mount_drives_t)d->fn_fsys_get_mount_drives : (fsys_get_mount_drives_t)0;
    const volatile u8 *slots = (const volatile u8 *)0;
#ifndef HOST_TEST
    if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        slots = (const volatile u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF);
    }
#endif
    char primary = fsys_resolve_sd_drive_v45(
        (fsys_cmn_getdrv_fn_t)d->fn_fsys_get_drive_letter,
        (fsys_cmn_getmnt_fn_t)p_gmd,
        slots,
        uhdr_probe_dcim_offstack_cb,
        (void *)d);
    if (primary != '\0') {
        cand_drvs[n_cand++] = primary;
    }
    char extra_drvs[8];
    u32 n_extra = uhdr_collect_sd_drives((fsys_get_drive_letter_t)d->fn_fsys_get_drive_letter, p_gmd, extra_drvs);
    for (u32 ei = 0u; ei < n_extra && n_cand < 8u; ++ei) {
        int seen = 0;
        for (u32 k = 0u; k < n_cand; ++k) if (cand_drvs[k] == extra_drvs[ei]) seen = 1;
        if (!seen) cand_drvs[n_cand++] = extra_drvs[ei];
    }
    if (n_cand == 0u) return 0;

    void *ctx = (void *)d->scan_buf.fsys_find_ctx;
    fsys_find_first_t p_ff = (fsys_find_first_t)d->fn_fsys_find_first;
    fsys_find_next_t  p_fn = (fsys_find_next_t)d->fn_fsys_find_next;

    for (u32 ci = 0u; ci < n_cand; ci++) {
        char drv = cand_drvs[ci];
        char dcim_root[16], pat[128];
        if (!uhdr_format_fsys_dcim_root(dcim_root, sizeof(dcim_root), drv)) continue;

        u32 p = 0u;
        p = uh_append_str(pat, p, sizeof(pat), dcim_root);
        (void)uh_append_str(pat, p, sizeof(pat), "/*");

        char best_dir[16];
        best_dir[0] = '\0';
        if (p_ff(pat, FSYS_FIND_ATTR_ALL, ctx) == 0) {
            for (u32 g = 0u; g < 1024u; g++) {
                const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
                u8 attr        = *(const u8 *)((const u8 *)ctx + 0x26u);
                if (nm && (attr & 0x10u) != 0u && uhdr_is_camera_dcim_dir(nm)) {
                    if (best_dir[0] == '\0' || uh_strcmp_lex(nm, best_dir) > 0) {
                        uh_copy_cstr(best_dir, sizeof(best_dir), nm);
                    }
                }
                if (p_fn(ctx) != 0) break;
            }
        }
        if (best_dir[0] == '\0') continue;

        *out_sd_found = 1;
        d->fsys_drive_ch = (u32)(u8)drv;

        char cam_dir[96];
        p = 0u;
        p = uh_append_str(cam_dir, p, sizeof(cam_dir), dcim_root);
        p = uh_append_ch(cam_dir, p, sizeof(cam_dir), '/');
        (void)uh_append_str(cam_dir, p, sizeof(cam_dir), best_dir);

        p = 0u;
        p = uh_append_str(pat, p, sizeof(pat), cam_dir);
        (void)uh_append_str(pat, p, sizeof(pat), "/*");

        char best_arw[32], best_jpg[32];
        best_arw[0] = '\0'; best_jpg[0] = '\0';
        i64 best_arw_sz = 0;

        if (p_ff(pat, FSYS_FIND_ATTR_ALL, ctx) == 0) {
            for (u32 g = 0u; g < 32768u; g++) {
                const char *nm = *(const char * const *)((const u8 *)ctx + 0x00u);
                u64 fsz        = *(const u64 *)((const u8 *)ctx + 0x08u);
                u8 attr        = *(const u8 *)((const u8 *)ctx + 0x26u);
                if (nm && (attr & 0x10u) == 0u && nm[0] != '.') {
                    u32 ln = 0u;
                    while (nm[ln] && ln < 24u) ln++;
                    if (ln > 4u && ln < 24u) {
                        char stem[32];
                        for (u32 i = 0u; i < ln - 4u; i++) stem[i] = nm[i];
                        stem[ln - 4u] = '\0';
                        if (uh_endswith_ci(nm, ".ARW")) {
                            if (best_arw[0] == '\0' || uh_strcmp_lex(stem, best_arw) > 0) {
                                uh_copy_cstr(best_arw, sizeof(best_arw), stem);
                                best_arw_sz = (i64)fsz;
                            }
                        } else if (uh_endswith_ci(nm, ".JPG")) {
                            if (best_jpg[0] == '\0' || uh_strcmp_lex(stem, best_jpg) > 0) {
                                uh_copy_cstr(best_jpg, sizeof(best_jpg), stem);
                            }
                        }
                    }
                }
                if (p_fn(ctx) != 0) break;
            }
        }

        int has_arw = (best_arw[0] != '\0') ? 1 : 0;
        int has_jpg = (best_jpg[0] != '\0') ? 1 : 0;
        int arw_has_jpg = 0, jpg_has_arw = 0;
        i64 pair_jpg_sz = 0;

        if (has_arw) {
            p = 0u;
            p = uh_append_str((char *)d->arw_path, p, sizeof(d->arw_path), cam_dir);
            p = uh_append_ch((char *)d->arw_path, p, sizeof(d->arw_path), '/');
            p = uh_append_str((char *)d->arw_path, p, sizeof(d->arw_path), best_arw);
            (void)uh_append_str((char *)d->arw_path, p, sizeof(d->arw_path), ".ARW");

            p = 0u;
            p = uh_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), cam_dir);
            p = uh_append_ch((char *)d->jpg_path, p, sizeof(d->jpg_path), '/');
            p = uh_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), best_arw);
            (void)uh_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), ".JPG");

            uhdr_file_t jf;
            if (uhdr_file_open_ro(d, 1u, (const char *)d->jpg_path, &jf)) {
                pair_jpg_sz = uhdr_file_size(d, &jf);
                uhdr_file_close(d, &jf);
                if (pair_jpg_sz > 0) arw_has_jpg = 1;
            }
        }
        if (has_jpg) {
            if (has_arw && uh_streq_ci(best_jpg, best_arw)) {
                jpg_has_arw = 1;
            } else {
                char probe_arw[160];
                p = 0u;
                p = uh_append_str(probe_arw, p, sizeof(probe_arw), cam_dir);
                p = uh_append_ch(probe_arw, p, sizeof(probe_arw), '/');
                p = uh_append_str(probe_arw, p, sizeof(probe_arw), best_jpg);
                (void)uh_append_str(probe_arw, p, sizeof(probe_arw), ".ARW");
                uhdr_file_t af;
                if (uhdr_file_open_ro(d, 1u, probe_arw, &af)) {
                    uhdr_file_close(d, &af);
                    jpg_has_arw = 1;
                }
            }
        }

        u32 cls = uhdr_classify_dcim_pair(has_arw, best_arw, has_jpg, best_jpg, arw_has_jpg, jpg_has_arw);
        if (cls == (u32)UHDR_SCAN_JPG_ONLY) {
            uhdr_maybe_toast_unpaired(d, best_dir, best_jpg);
            return 0;
        }
        if (cls == (u32)UHDR_SCAN_RAW_ONLY) {
            uhdr_maybe_toast_unpaired(d, best_dir, best_arw);
            return 0;
        }
        if (cls != (u32)UHDR_SCAN_PAIR_READY) continue;

        char key_str[56];
        p = 0u;
        p = uh_append_str(key_str, p, sizeof(key_str), best_dir);
        p = uh_append_ch(key_str, p, sizeof(key_str), '/');
        (void)uh_append_str(key_str, p, sizeof(key_str), best_arw);
        u32 h = uh_str_hash(key_str);
        if (h == d->last_pair_hash) return 0;

        /* Re-verify ARW size directly via open+seek (1 handle) for stability barrier */
        uhdr_file_t af;
        if (uhdr_file_open_ro(d, 1u, (const char *)d->arw_path, &af)) {
            best_arw_sz = uhdr_file_size(d, &af);
            uhdr_file_close(d, &af);
        }
        return uhdr_finalize_pair_paths(d, 1u, mode, dcim_root, best_dir, cam_dir, best_arw, h, best_arw_sz, pair_jpg_sz);
    }
    return 0;
}

/* POSIX fallback scanner when libInfraFsys.so is absent (QEMU/Linux bench) */
__attribute__((noinline))
static int uhdr_find_newest_pair_posix(volatile struct uhdr_data *d, u32 mode, int *out_sd_found) {
    static const char k_dcims[3][16] = {
        "/mnt/sd/DCIM",
        "/mnt/sd0/DCIM",
        "/mnt/sd1/DCIM"
    };
    *out_sd_found = 0;

    for (u32 r = 0u; r < 3u; r++) {
        i64 dcim_fd = uhdr_posix_open_dir(d, k_dcims[r]);
        if (dcim_fd < 0) continue;
        char best_dir[16];
        best_dir[0] = '\0';
        for (;;) {
            i64 n = uh_sc(UH_NR_GETDENTS64, dcim_fd, (i64)d->scan_buf.dirent_buf,
                          (i64)sizeof(d->scan_buf.dirent_buf), 0, 0, 0);
            if (n <= 0) break;
            i64 off = 0;
            while (off < n) {
                const struct uh_dirent64 *de = (const struct uh_dirent64 *)(d->scan_buf.dirent_buf + off);
                if (de->d_reclen == 0u) break;
                if (uhdr_is_camera_dcim_dir(de->d_name)) {
                    if (best_dir[0] == '\0' || uh_strcmp_lex(de->d_name, best_dir) > 0) {
                        uh_copy_cstr(best_dir, sizeof(best_dir), de->d_name);
                    }
                }
                off += de->d_reclen;
            }
        }
        uhdr_posix_close_dir(d, dcim_fd);
        if (best_dir[0] == '\0') continue;
        *out_sd_found = 1;

        char cam_dir[96];
        u32 p = 0u;
        p = uh_append_str(cam_dir, p, sizeof(cam_dir), k_dcims[r]);
        p = uh_append_ch(cam_dir, p, sizeof(cam_dir), '/');
        (void)uh_append_str(cam_dir, p, sizeof(cam_dir), best_dir);

        i64 dfd = uhdr_posix_open_dir(d, cam_dir);
        if (dfd < 0) continue;
        char best_arw[32], best_jpg[32];
        best_arw[0] = '\0'; best_jpg[0] = '\0';
        for (;;) {
            i64 n = uh_sc(UH_NR_GETDENTS64, dfd, (i64)d->scan_buf.dirent_buf,
                          (i64)sizeof(d->scan_buf.dirent_buf), 0, 0, 0);
            if (n <= 0) break;
            i64 off = 0;
            while (off < n) {
                const struct uh_dirent64 *de = (const struct uh_dirent64 *)(d->scan_buf.dirent_buf + off);
                if (de->d_reclen == 0u) break;
                const char *nm = de->d_name;
                if (nm[0] != '.') {
                    u32 ln = 0u;
                    while (nm[ln] && ln < 24u) ln++;
                    if (ln > 4u && ln < 24u) {
                        char stem[32];
                        for (u32 i = 0u; i < ln - 4u; i++) stem[i] = nm[i];
                        stem[ln - 4u] = '\0';
                        if (uh_endswith_ci(nm, ".ARW")) {
                            if (best_arw[0] == '\0' || uh_strcmp_lex(stem, best_arw) > 0) uh_copy_cstr(best_arw, sizeof(best_arw), stem);
                        } else if (uh_endswith_ci(nm, ".JPG")) {
                            if (best_jpg[0] == '\0' || uh_strcmp_lex(stem, best_jpg) > 0) uh_copy_cstr(best_jpg, sizeof(best_jpg), stem);
                        }
                    }
                }
                off += de->d_reclen;
            }
        }
        uhdr_posix_close_dir(d, dfd);

        int has_arw = (best_arw[0] != '\0') ? 1 : 0;
        int has_jpg = (best_jpg[0] != '\0') ? 1 : 0;
        int arw_has_jpg = 0, jpg_has_arw = 0;
        i64 asz = 0, jsz = 0;

        if (has_arw) {
            p = 0u;
            p = uh_append_str((char *)d->arw_path, p, sizeof(d->arw_path), cam_dir);
            p = uh_append_ch((char *)d->arw_path, p, sizeof(d->arw_path), '/');
            p = uh_append_str((char *)d->arw_path, p, sizeof(d->arw_path), best_arw);
            (void)uh_append_str((char *)d->arw_path, p, sizeof(d->arw_path), ".ARW");

            p = 0u;
            p = uh_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), cam_dir);
            p = uh_append_ch((char *)d->jpg_path, p, sizeof(d->jpg_path), '/');
            p = uh_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), best_arw);
            (void)uh_append_str((char *)d->jpg_path, p, sizeof(d->jpg_path), ".JPG");

            uhdr_file_t jf;
            if (uhdr_file_open_ro(d, 0u, (const char *)d->jpg_path, &jf)) {
                jsz = uhdr_file_size(d, &jf);
                uhdr_file_close(d, &jf);
                if (jsz > 0) arw_has_jpg = 1;
            }
        }
        if (has_jpg) {
            if (has_arw && uh_streq_ci(best_jpg, best_arw)) {
                jpg_has_arw = 1;
            } else {
                char probe_arw[160];
                p = 0u;
                p = uh_append_str(probe_arw, p, sizeof(probe_arw), cam_dir);
                p = uh_append_ch(probe_arw, p, sizeof(probe_arw), '/');
                p = uh_append_str(probe_arw, p, sizeof(probe_arw), best_jpg);
                (void)uh_append_str(probe_arw, p, sizeof(probe_arw), ".ARW");
                uhdr_file_t af;
                if (uhdr_file_open_ro(d, 0u, probe_arw, &af)) {
                    uhdr_file_close(d, &af);
                    jpg_has_arw = 1;
                }
            }
        }

        u32 cls = uhdr_classify_dcim_pair(has_arw, best_arw, has_jpg, best_jpg, arw_has_jpg, jpg_has_arw);
        if (cls == (u32)UHDR_SCAN_JPG_ONLY) {
            uhdr_maybe_toast_unpaired(d, best_dir, best_jpg);
            return 0;
        }
        if (cls == (u32)UHDR_SCAN_RAW_ONLY) {
            uhdr_maybe_toast_unpaired(d, best_dir, best_arw);
            return 0;
        }
        if (cls != (u32)UHDR_SCAN_PAIR_READY) continue;

        char key_str[56];
        p = 0u;
        p = uh_append_str(key_str, p, sizeof(key_str), best_dir);
        p = uh_append_ch(key_str, p, sizeof(key_str), '/');
        (void)uh_append_str(key_str, p, sizeof(key_str), best_arw);
        u32 h = uh_str_hash(key_str);
        if (h == d->last_pair_hash) return 0;

        uhdr_file_t af;
        if (uhdr_file_open_ro(d, 0u, (const char *)d->arw_path, &af)) {
            asz = uhdr_file_size(d, &af);
            uhdr_file_close(d, &af);
        }
        return uhdr_finalize_pair_paths(d, 0u, mode, k_dcims[r], best_dir, cam_dir, best_arw, h, asz, jsz);
    }
    return 0;
}

__attribute__((noinline))
static int uhdr_find_newest_pair(volatile struct uhdr_data *d, u32 mode) {
    u32 still_st = read_still_stat();
    if (still_st != 0u) {
        (void)uhdr_barrier_step((uhdr_size_barrier_t *)&d->barrier, still_st, 0u, 0ULL, 0ULL);
        return 0;
    }

    int sd_found = 0;
    if (uhdr_ensure_fsys(d)) {
        int r = uhdr_find_newest_pair_fsys(d, mode, &sd_found);
        if (r) return 1;
        if (sd_found) {
            d->no_sd_toasted = 0u;
            return 0;
        }
    }
    int pr = uhdr_find_newest_pair_posix(d, mode, &sd_found);
    if (pr) return 1;
    if (sd_found) {
        d->no_sd_toasted = 0u;
        return 0;
    }
    if (d->startup_grace_ticks >= 12u && d->no_sd_toasted == 0u) {
        d->no_sd_toasted = 1u;
        uhdr_emit_toast("UHDR \xC2\xB7 INSERT SD CARD", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2200u);
    }
    return 0;
}

__attribute__((noinline))
static int spawn_uhdr_worker(void) {
    static const char s_pinit[]  = "pthread_attr_init";
    static const char s_pdet[]   = "pthread_attr_setdetachstate";
    static const char s_ppol[]   = "pthread_attr_setschedpolicy";
    static const char s_pdest[]  = "pthread_attr_destroy";
    static const char s_pcr[]    = "pthread_create";
    static const char s_pdtid[]  = "pthread_detach";
    if (H.base < 0x10000ULL) return 0;
    if (!uh_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t p_cr = (pt_create_t)dl(0, s_pcr);
    if (!p_cr) return 0;
    pt_attr_init_t    p_init = (pt_attr_init_t)dl(0, s_pinit);
    pt_attr_setint_t  p_det  = (pt_attr_setint_t)dl(0, s_pdet);
    pt_attr_setint_t  p_pol  = (pt_attr_setint_t)dl(0, s_ppol);
    pt_attr_destroy_t p_dest = (pt_attr_destroy_t)dl(0, s_pdest);

    void *(*entry)(void *) = (void *(*)(void *))((u64)&H + (u64)H.e_worker);
    u64 tid = 0UL; u64 attr[16]; int rc = -1;
    if (p_init && p_det && p_dest) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        if (p_init(attr) == 0) {
            (void)p_det(attr, 1);
            if (p_pol) (void)p_pol(attr, 0);
            rc = p_cr(&tid, (const void *)attr, entry, 0);
            (void)p_dest(attr);
        }
    }
    if (rc != 0) {
        rc = p_cr(&tid, 0, entry, 0);
        if (rc == 0) {
            pt_detach_tid_t p_dt = (pt_detach_tid_t)dl(0, s_pdtid);
            if (p_dt) (void)p_dt(tid);
        }
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct uhdr_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    if (!uh_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!uh_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !uh_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < UHDR_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + UHDR_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + UHDR_LABELS[i].va_b);
        if ((cur_a != UHDR_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != UHDR_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[UHDR_NLABELS];
    for (u32 i = 0u; i < UHDR_NLABELS; i++) {
        int id = mk((void *)table, UHDR_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = uh_sc(UH_NR_OPENAT, UH_AT_FDCWD, (i64)s_pm, UH_O_RDWR, 0, 0, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < UHDR_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (uh_sc(UH_NR_PWRITE64, fd, (i64)&v, 4, (i64)(H.base + UHDR_LABELS[i].va_a), 0, 0) != 4 ||
            uh_sc(UH_NR_PWRITE64, fd, (i64)&v, 4, (i64)(H.base + UHDR_LABELS[i].va_b), 0, 0) != 4) {
            rc = 5u; break;
        }
    }
    (void)uh_sc(UH_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

__attribute__((used, noinline))
void *uhdr_worker_main(void *arg) {
    (void)arg;
    volatile struct uhdr_data *d = DATA();
    __atomic_store_n(&d->worker_state, UHDR_WORKER_RUNNING, __ATOMIC_RELEASE);

    while (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
        if (mode == (u32)UHDR_MODE_OFF || mode >= (u32)UHDR_MODE_COUNT) break;

        if (d->startup_grace_ticks < 1000u) d->startup_grace_ticks++;

        u32 sm = read_sysmode();
        d->last_sysmode = sm;
        if (sm == 4u) {
            __atomic_add_fetch(&d->playback_yields, 1u, __ATOMIC_RELAXED);
            uhdr_peer_publish(d, mode, (u32)UHDR_STATE_PAUSED_PB, 0u, (d->encoded_cnt > 0u) ? 1u : 0u);
            uh_sleep_ms(120u);
            continue;
        }
        if (read_rec_status() != 0u || read_still_stat() != 0u) {
            (void)uhdr_barrier_step((uhdr_size_barrier_t *)&d->barrier, 1u, 0u, 0ULL, 0ULL);
            uh_sleep_ms(150u);
            continue;
        }

        uhdr_peer_publish(d, mode, (u32)UHDR_STATE_SCANNING, 0u, (d->encoded_cnt > 0u) ? 1u : 0u);
        if (uhdr_find_newest_pair(d, mode)) {
            char key_str[56]; u32 kp = 0u;
            kp = uh_append_str(key_str, kp, sizeof(key_str), (const char *)d->cam_dir_name);
            kp = uh_append_ch(key_str, kp, sizeof(key_str), '/');
            (void)uh_append_str(key_str, kp, sizeof(key_str), (const char *)d->last_stem);
            u32 pair_hash = uh_str_hash(key_str);

            uhdr_scratch_t *sc = uhdr_alloc_scratch(d);
            if (!sc) {
                d->err = (u32)UHDR_ERR_OUT_CAP;
            } else {
                u32 rc = uhdr_encode_file_pair(d, sc, mode);
                uhdr_free_scratch(d, sc); /* Immediately release anonymous scratch -> mmap_live == 0! */
                if (rc == (u32)UHDR_OK) {
                    u32 saved_seq = 0u;
                    if (mode != (u32)UHDR_MODE_INPLACE_20) {
                        d->out_seq++;
                        saved_seq = d->out_seq;
                    }
                    d->last_pair_hash = pair_hash;
                    (void)uhdr_barrier_step((uhdr_size_barrier_t *)&d->barrier, 1u, 0u, 0ULL, 0ULL);
                    char msg[48];
                    (void)uhdr_format_save_toast(msg, sizeof(msg), mode, saved_seq);
                    uhdr_emit_toast(msg, UX_PRIO_ACTION, UX_ACCENT_TEAL, 2400u);
                } else if (rc == (u32)UHDR_ERR_ALREADY_HDR) {
                    d->last_pair_hash = pair_hash;
                } else if (rc == (u32)UHDR_ERR_UNSUP_COMP) {
                    d->last_pair_hash = pair_hash;
                    uhdr_emit_toast("UHDR \xC2\xB7 SET UNCOMPRESSED RAW", UX_PRIO_ACTION, UX_ACCENT_GOLD, 2600u);
                } else if (rc != (u32)UHDR_ERR_PREEMPTED) {
                    d->err = rc;
                }
            }
        }
        uh_sleep_ms(150u); /* 2 consecutive stable polls = 300 ms >= 200 ms stability window */
    }

    uhdr_peer_publish(d, (u32)UHDR_MODE_OFF, (u32)UHDR_STATE_IDLE, 0u, 0u);
    request_appfw_redraw();
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, UHDR_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}
#else
extern struct uhdr_data g_uhdr_host_data;
#define DATA() ((volatile struct uhdr_data *)&g_uhdr_host_data)
extern int  uhdr_host_spawn_worker(void);
extern void uhdr_host_request_redraw(void);
extern void uhdr_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
static int  spawn_uhdr_worker(void)    { return uhdr_host_spawn_worker(); }
static void request_appfw_redraw(void) { uhdr_host_request_redraw(); DATA()->wakeup_calls++; }
static u32  label_make(void)           { return 1u; }
static void uhdr_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_ULTRA_HDR, prio, accent, dur_ms, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    uhdr_host_emit_toast(msg, prio, accent, dur_ms);
    request_appfw_redraw();
}
#endif

static void ensure_labels(void) {
    volatile struct uhdr_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void ensure_worker_started(volatile struct uhdr_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = UHDR_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, UHDR_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_uhdr_worker()) d->worker_spawns++;
        else __atomic_store_n(&d->worker_state, UHDR_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 uhdr_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    volatile struct uhdr_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == (u32)UHDR_MODE_OFF || mode >= (u32)UHDR_MODE_COUNT) return 0u;

    uhdr_peer_status_t st;
    u32 ok = 0u;
    for (u32 tries = 0u; tries < 4u; tries++) {
        u32 s1 = __atomic_load_n(&d->peer_seqlock, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;
        const volatile u8 *sp = (const volatile u8 *)&d->peer;
        u8 *dp = (u8 *)&st;
        for (u32 i = 0u; i < (u32)sizeof(st); i++) dp[i] = sp[i];
        u32 s2 = __atomic_load_n(&d->peer_seqlock, __ATOMIC_ACQUIRE);
        if (s1 == s2) { ok = 1u; break; }
    }
    if (!ok || st.magic != UHDR_MAGIC || st.version != UHDR_VERSION) return 0u;

    int show = 0;
    if (sm == 4u && st.badge_visible != 0u) show = 1;
    else if (sm == 2u && st.worker_state == (u32)UHDR_STATE_ENCODING) show = 1;
    if (!show) return 0u;
    if (!dst_virt) return 1u;

    u32 drawn = uhdr_draw_badge_offbmp(dst_virt, bmp_w, bmp_h, rowpx, fmt, &st);
    if (drawn) d->frames_blitted++;
    return drawn;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 uhdr_avail(void) {
    ensure_labels();
    return 0u;
}

__attribute__((used, noinline))
u32 uhdr_cond(void) {
    ensure_labels();
    return 1u;
}

__attribute__((used, noinline))
u32 uhdr_get(void) {
    volatile struct uhdr_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= UHDR_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < UHDR_NROWS) ? m : 0u;
}

__attribute__((used, noinline))
void uhdr_set(u32 raw_val) {
    volatile struct uhdr_data *d = DATA();
    ensure_labels();
    if (raw_val < UHDR_NROWS) __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
}

__attribute__((used, noinline))
u32 uhdr_commit(u32 alias) {
    static const char toast_msgs[UHDR_NROWS][36] = {
        "ULTRA HDR \xC2\xB7 OFF",
        "ULTRA HDR \xC2\xB7 +1.5 EV (RAW+JPG)",
        "ULTRA HDR \xC2\xB7 +2.0 EV (RAW+JPG)",
        "ULTRA HDR \xC2\xB7 +3.0 EV (RAW+JPG)",
        "ULTRA HDR \xC2\xB7 NIGHT 15MP (RAW+JPG)",
        "ULTRA HDR \xC2\xB7 IN-PLACE +2EV",
    };
    static const u8 toast_acc[UHDR_NROWS] = {
        UX_ACCENT_SLATE, UX_ACCENT_CYAN, UX_ACCENT_CYAN,
        UX_ACCENT_GOLD, UX_ACCENT_TEAL, UX_ACCENT_GOLD,
    };

    volatile struct uhdr_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < UHDR_NROWS; i++) {
        if (UHDR_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= UHDR_NROWS && st >= 1u && st <= UHDR_NROWS) idx = st - 1u;
    if (idx >= UHDR_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
    uhdr_emit_toast(toast_msgs[idx], UX_PRIO_ACTION, (u32)toast_acc[idx], 1800u);

    if (idx == (u32)UHDR_MODE_OFF) {
        uhdr_peer_publish(d, idx, (u32)UHDR_STATE_IDLE, 0u, 0u);
        request_appfw_redraw();
    } else {
        d->last_pair_hash      = 0u;
        d->last_mismatch_hash  = 0u;
        d->startup_grace_ticks = 0u;
        d->no_sd_toasted       = 0u;
        uhdr_peer_publish(d, idx, (u32)UHDR_STATE_SCANNING, 0u, (d->encoded_cnt > 0u) ? 1u : 0u);
        ensure_worker_started(d);
    }
    return 1u;
}
