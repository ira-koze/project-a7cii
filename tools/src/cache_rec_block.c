/*
 * cache_rec_block.c — Wave 50 Track 50A: In-Camera Video Pre-Record ("Cache Rec", 3s / 5s / 10s)
 *                     Level 36/37/38 Freestanding PIC Block (`cache_rec_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Collisions, 0 Cinema Lab Edits):
 *   - Native Menu : MENU > Shooting (Tab 2) > Media (G01 @ 0x051E5220) > [1/4]
 *                   Container cid=189 @ 0x05A8EEC8 ("Video Pre-Record", v4c 0->1,
 *                   +0x20 cond / +0x30 avail overridden for single-slot a7C II!)
 *                   > child[2] Donor Leaf didx=0x00C0 @ 0x05A8D7F8 ("Cache Rec (Pre-Rec)",
 *                   grp=191, sid=0x05A0 globally unique Gate-1D clean, nrows 2->6, en9 0->1)
 *                   (Sibling dead children 0x00BE/0x00BF stay en9=0, guarded in pb_ds!)
 *   - Dead 6-Row  : Sole-owned by dead leaf 0x00F3 (0x059FA490, stays en9=0, guarded in pb_ds!):
 *                   r[17..22] @ 0x0598EA30..0x0598EE7F (aliases 765..770, RB-tree 242->191)
 *   - Peer Bus ID : NATV_SRC = 62u / UX_SRC = 62u (defined locally in cache_rec_core.h)
 *   - Dual-TU ISA : This TU compiles strictly `-mgeneral-regs-only -mcpu=cortex_a53-fp_armv8-neon`
 *                   (0 FP/SIMD regs!); `cache_rec_neon.c` provides Cortex-A53 integer NEON
 *                   UYVY->4:2:0 + 4-lane parallel Loeffler 8x8 FDCT + Baseline MJPEG encoder.
 *   - Safety      : 0 NAND, 0 NVRAM, 0 BKID writes, 0 B AP/CP RX cave, 100% RO LiveView DMA
 *                   (dir == 0 hard invariant), 100% RO BTAB audio tap, <= 24 MiB lazy anon mmap
 *                   (`mmap_live == 0` when Off or L38 Put-Back), <= 3 concurrent FDs, <= 32 KiB
 *                   SD write chunks, 0 ms Playback preemption, zero interference with 4K REC!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "cache_rec_core.h"
#include "bt_audio_bridge_abi.h"

typedef crec_u8  u8;
typedef crec_u16 u16;
typedef crec_u32 u32;
typedef crec_i32 i32;
typedef crec_u64 u64;
typedef crec_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*gperm_finish_t)(void);
typedef u32   (*is_dirty_t)(void);
typedef void  (*preswap_t)(void);
typedef void  (*drain_wgt_t)(void *gfxeng);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct crec_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "cache_rec_pool.h"
#else
#ifndef CREC_NLABELS
#define CREC_NLABELS 8u
#define CREC_LEAF_SID 0x05A0u
static const u32 CREC_ALIASES[CREC_NROWS] = { 765u, 766u, 767u, 768u, 769u, 770u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define CREC_WORKER_STOPPED     0u
#define CREC_WORKER_STARTING    1u
#define CREC_WORKER_RUNNING     2u

/* Verified Ver. 2.01 cpapp-b.bin Read-Only PRC descriptors (100% dir == 0!) */
#define CREC_CP_PRC_ADAM_BASE   0x01211c80u
#define CREC_CP_PRC_ADAM_OFF    0x10u
#define CREC_CP_PRC_ADAM_LEN    0x200u
#define CREC_CP_PRC_LC_BASE     0x0169d840u
#define CREC_CP_PRC_LC_OFF      0x28u
#define CREC_CP_PRC_LC_LEN      0xC0u
#define CREC_PRC_SLOT_BYTES     0x68u
#define CREC_PRC_ADAM_RING_OFF  0x20u
#define CREC_PRC_ADAM_WIDX_OFF  0x1c0u
#define CREC_DMM_FAST_SIZE      32768u
#define CREC_DMM_SAFE_SIZE      4096u
#define CREC_RAM_LO             0x400000000ULL
#define CREC_RAM_HI             0x500000000ULL
#define CREC_O_SYNC             0x101000L /* Linux AArch64 O_SYNC */
#define CREC_PROT_READ          1L
#define CREC_MAP_SHARED         1L

/* Linux AArch64 syscalls */
#define CREC_AT_FDCWD           (-100L)
#define CREC_O_RDONLY           0L
#define CREC_O_RDWR             2L
#define CREC_O_WR_NEW           (1L | 0x40L | 0x200L) /* WRONLY|CREAT|TRUNC */
#define CREC_O_DIRECTORY        0x4000L /* AArch64 Linux O_DIRECTORY */
#define CREC_NR_MKDIRAT         34L
#define CREC_NR_UNLINKAT        35L
#define CREC_NR_RENAMEAT        38L
#define CREC_NR_OPENAT          56L
#define CREC_NR_CLOSE           57L
#define CREC_NR_GETDENTS64      61L
#define CREC_NR_LSEEK           62L
#define CREC_NR_READ            63L
#define CREC_NR_WRITE           64L
#define CREC_NR_PWRITE64        68L
#define CREC_NR_FSYNC           82L
#define CREC_NR_NANOSLEEP       101L
#define CREC_NR_CLOCK_GETTIME   113L
#define CREC_NR_MUNMAP          215L
#define CREC_NR_MMAP            222L

#define CREC_SCRATCH_MMAP_BYTES (((u64)sizeof(crec_scratch_t) + 4095ULL) & ~4095ULL)

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by cache_rec_loader L38!) */
struct crec_hdr {
    u32 magic, version; /* +0x00 'CREC', +0x04 1 */
    u64 base;           /* +0x08 appFw.so load base */
    u64 data;           /* +0x10 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c 6 */
    u32 e_worker;       /* +0x30 crec_worker_main */
    u32 e_putback;      /* +0x34 crec_putback (invoked by cache_rec_loader L38!) */
    u32 peer_magic;     /* +0x38 'CREC' */
    u32 peer_data_off;  /* +0x3c CREC_PEER_TELEM_OFF (0x0200) */
};
_Static_assert(sizeof(struct crec_hdr) == 0x40u, "crec_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct crec_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct crec_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct crec_data {
    /* 0x00..0x4f: Level 36 20-word telemetry block (dw[0..19]) */
    u32 staged;          /* dw[0]  +0x00 */
    u32 gets;            /* dw[1]  +0x04 */
    u32 commits;         /* dw[2]  +0x08 */
    u32 last;            /* dw[3]  +0x0c */
    u32 label;           /* dw[4]  +0x10 */
    u32 label_id;        /* dw[5]  +0x14 */
    u32 err;             /* dw[6]  +0x18 */
    u32 shutdown;        /* dw[7]  +0x1c */
    u32 worker_state;    /* dw[8]  +0x20 */
    u32 mode;            /* dw[9]  +0x24: armed mode (0=Off, 1=3s, 2=5s, 3=10s) */
    u32 phase;           /* dw[10] +0x28: CREC_PHASE_* */
    u32 mmap_live;       /* dw[11] +0x2c: 1 while scratch mapped, 0 when Off/L38 */
    u32 ring_count;      /* dw[12] +0x30: frames currently buffered */
    u32 saved_seq;       /* dw[13] +0x34: last PREC_#### number */
    u32 saved_count;     /* dw[14] +0x38: total pre-roll clips saved */
    u32 rec_triggers;    /* dw[15] +0x3c: total Movie REC rising-edge snapshots */
    u32 open_fds;        /* dw[16] +0x40: live concurrent SD FDs (<= 3) */
    u32 peak_open_fds;   /* dw[17] +0x44: peak concurrent SD FDs */
    u32 audio_live;      /* dw[18] +0x48: 1 if live BTAB PCM active, 0 if silence */
    u32 playback_yields; /* dw[19] +0x4c: 0 ms Playback preemptions */

    /* Extended volatile runtime state (20 u32s = 80 B, 0x50..0x9F) */
    u32 fsys_inited;
    u32 fsys_avail;
    u32 fsys_drv;
    u32 save_now_req;
    u32 selftest_req;
    u32 prev_rec_active;
    u32 prev_rec_key;
    u32 pending_rec_flush;
    u32 key_snap_armed;
    u32 frames_encoded;
    u32 dma_reads;
    u32 dma_errors;
    u32 worker_spawns;
    u32 worker_exits;
    u32 redraw_calls;
    u32 ticks;
    u32 last_sm;
    u32 display_row;
    u32 last_width;
    u32 last_height;

    /* 4 u64s = 32 B (0xA0..0xBF) */
    u64 scratch_ptr;
    u64 libobj_base;
    u64 libsencore_base;
    u64 key_snap_ts_ms;

    /* 14 Fsys fn pointers (112 B, 0xC0..0x12F) */
    void *fsys_fn[14]; /* 0:Mount 1:Drv 2:FF 3:FN 4:Open 5:Close 6:Read 7:Write 8:Seek 9:Flush 10:FlushVol 11:Mkdir 12:Rename 13:Remove */

    /* 16 u64 libObj runtime text record pairs (128 B, 0x130..0x1AF) */
    u64 rec[2u * CREC_NLABELS];

    u8  pad_to_peer[CREC_PEER_TELEM_OFF - (0x50u + 20u * 4u + 4u * 8u + 14u * 8u + 2u * CREC_NLABELS * 8u)];
    crec_peer_telem_t peer; /* +0x0200 exact! */
    char dcim_root_buf[32];
    char prec_dir_buf[48];

    /* Dynamic RW libObj ops[+0x20]/[+0xC8] Cinema Line `PRE` indicator & Review Player state */
    u32 ops_hooked;
    u32 clear_ticks;
    u32 was_drawn;
    u32 last_drawn_mode;
    u32 last_drawn_phase;
    u32 last_drawn_full;
    u32 last_drawn_flash;
    u32 hud_blits;
    u32 review_req;
    u32 review_frame_seq;
    u32 last_drawn_rev_seq;
    u32 review_clips_played;
    u64 ops_ptr;
    u64 prev_is_dirty;
    u64 prev_preswap;
};
_Static_assert(__builtin_offsetof(struct crec_data, peer) == CREC_PEER_TELEM_OFF, "crec_data.peer @ +0x0200");
_Static_assert(sizeof(struct crec_data) <= 4096u, "crec_data fits in 4 KB page");

struct crec_sd_file {
    void *fh;
    int   fd;
    u8    is_fsys;
    u8    is_open;
};

struct crec_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

#if !defined(HOST_TEST) && !defined(__APPLE__)
#define CREC_SEC(s) __attribute__((section(s), noinline, used))
#else
#define CREC_SEC(s) __attribute__((noinline))
#endif

void *crec_worker_main(void *arg);
u32   crec_hook_is_dirty(void);
void  crec_hook_preswap(void);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct crec_hdr H = {
    CREC_MAGIC, CREC_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, CREC_NROWS, 0u, 0u,
    CREC_MAGIC, CREC_PEER_TELEM_OFF
};

#define DATA()           ((volatile struct crec_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))

static inline i64 crec_sc(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0" : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return (i64)x0;
}

static void crec_sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)crec_sc(CREC_NR_NANOSLEEP, (long)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u64 crec_mono_ms(void) {
    struct { long sec; long nsec; } tm;
    tm.sec = 0L; tm.nsec = 0L;
    if (crec_sc(CREC_NR_CLOCK_GETTIME, 1L, (long)&tm, 0L, 0L, 0L, 0L) != 0) return 0ULL;
    return (u64)tm.sec * 1000ULL + (u64)(tm.nsec / 1000000L);
}

static int crec_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* Guarded dlsym: checks BOTH APPFW_DLSYM prologue AND APPFW_DLSYM_GOT >= 0x10000! */
__attribute__((noinline))
static void *crec_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!crec_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static int crec_camera_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!crec_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    return 1;
}

static u32 crec_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!crec_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return __atomic_load_n((const volatile u32 *)(H.base + ram_off), __ATOMIC_ACQUIRE);
}

static u32 crec_read_sysmode(void) {
    return crec_read_u32_getter(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 0u);
}

static u32 crec_read_rec_status(void) {
    u32 rm = crec_read_u32_getter(APPFW_GETTER_REC_MASTER, G_REC_MASTER, APPFW_REC_MASTER_OFF, 0u);
    u32 rs = crec_read_u32_getter(APPFW_GETTER_REC_STATUS, G_REC_STATUS, APPFW_REC_STATUS_OFF, 0u);
    u32 r1 = crec_read_u32_getter(APPFW_GETTER_REC_SLOT1,  G_REC_SLOT1,  APPFW_REC_SLOT1_OFF,  0u);
    return crec_fuse_rec_status3(rm, rs, r1);
}

static u32 crec_read_top_sid(void) {
    if (!crec_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !crec_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4b7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return crec_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static void crec_read_sony_tc(crec_smpte_tc_t *out_tc) {
    out_tc->hh = 1u; out_tc->mm = 0u; out_tc->ss = 0u; out_tc->ff = 0u;
    if (!crec_prologue_ok(H.base, APPFW_GETTER_SMPTE_TC, G_SMPTE_TC, 5u)) return;
    const volatile u32 *p = (const volatile u32 *)(H.base + APPFW_SMPTE_TC_OFF);
    crec_decode_sony_tc(p[0], p[1], p[2], p[3], out_tc);
}

static int crec_should_preempt_save(volatile struct crec_data *d, int yield_on_rec) {
    if (d->shutdown) return 1;
    if (crec_read_sysmode() == 4u) {
        d->playback_yields++;
        d->err = CREC_ERR_PREEMPT;
        return 1;
    }
    if (yield_on_rec && crec_is_rec_active(crec_read_rec_status())) {
        d->err = CREC_ERR_PREEMPT;
        return 1;
    }
    return 0;
}

static u64 crec_resolve_valid_gfxeng(volatile struct crec_data *d) {
    u64 lb = __atomic_load_n(&d->libobj_base, __ATOMIC_ACQUIRE);
    if (lb < 0x10000ULL) return 0ULL;
    if (!crec_prologue_ok(lb, LIBOBJ_GFXENG_INST, G_GFXENG_INST, 4u)) return 0ULL;
    if (!crec_prologue_ok(lb, LIBOBJ_DRAIN_WGT,   G_DRAIN_WGT,   8u)) return 0ULL;
    u64 gx = *(const volatile u64 *)(lb + LIBOBJ_GFXENG_PTR);
    return (gx >= 0x10000ULL) ? gx : 0ULL;
}

__attribute__((noinline))
static void crec_request_appfw_redraw(volatile struct crec_data *d) {
    if (H.base < 0x10000ULL) return;
    u64 gx = crec_resolve_valid_gfxeng(d);
    if (gx) __atomic_store_n((volatile u8 *)(gx + 0x32aULL), 0u, __ATOMIC_RELEASE);
    if (!crec_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 0u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->redraw_calls++;
            return;
        }
    }
}

static void crec_emit_toast(volatile struct crec_data *d, const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL && msg && msg[0]) {
        (void)ux_post_toast(H.base, CREC_UX_SRC_ID, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
        crec_request_appfw_redraw(d);
    }
}

static int crec_parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4) | (u64)d;
    }
    *pp = p; *out = v;
    return n;
}

static int crec_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = crec_strlen(suf);
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static u64 crec_find_so_base(const char *suffix) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = crec_sc(CREC_NR_OPENAT, CREC_AT_FDCWD, (long)s_maps, CREC_O_RDONLY, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        i64 r = crec_sc(CREC_NR_READ, (long)fd, (long)rbuf, (long)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && crec_ends_with(line, ln, suffix)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (crec_parse_hex(&p, &a) && *p++ == '-' && crec_parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, crec_parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    (void)crec_sc(CREC_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u64 crec_ensure_libobj(volatile struct crec_data *d) {
    if (d->libobj_base >= 0x10000ULL) return d->libobj_base;
    static const char s_lo[] = "/libObj.so";
    u64 b = crec_find_so_base(s_lo);
    if (b >= 0x10000ULL) d->libobj_base = b;
    return b;
}

static u64 crec_ensure_libsencore(volatile struct crec_data *d) {
    if (d->libsencore_base >= 0x10000ULL) return d->libsencore_base;
    static const char s_sc[] = "/libsencore.so";
    u64 b = crec_find_so_base(s_sc);
    if (b >= 0x10000ULL) d->libsencore_base = b;
    return b;
}

/* Dynamic RW libObj.so ops[+0x20]/[+0xC8] chaining ONLY while armed/saving (0 static libObj patches!) */
__attribute__((noinline))
static int crec_ops_attach(volatile struct crec_data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) != 0u) return 1;
    u64 lb = crec_ensure_libobj(d);
    if (lb < 0x10000ULL) return 0;
    if (!crec_prologue_ok(lb, LIBOBJ_GPERM_FINISH, G_GPERM,       4u) ||
        !crec_prologue_ok(lb, LIBOBJ_GFXENG_INST,  G_GFXENG_INST, 4u) ||
        !crec_prologue_ok(lb, LIBOBJ_DRAIN_WGT,    G_DRAIN_WGT,   8u)) {
        return 0;
    }
    u64 ops = *(const volatile u64 *)(lb + LIBOBJ_OPS_PTR);
    if (ops < 0x10000ULL) return 0;

    u64 our_dirty   = (u64)crec_hook_is_dirty;
    u64 our_preswap = (u64)crec_hook_preswap;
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
}

__attribute__((noinline))
static void crec_ops_detach(volatile struct crec_data *d) {
    if (__atomic_load_n(&d->ops_hooked, __ATOMIC_ACQUIRE) == 0u) return;
    u64 ops = d->ops_ptr;
    int ok_p = 0, ok_d = 0;
    if (ops >= 0x10000ULL) {
        u64 our_dirty   = (u64)crec_hook_is_dirty;
        u64 our_preswap = (u64)crec_hook_preswap;
        volatile u64 *slot_dirty   = (volatile u64 *)(ops + 0x20ULL);
        volatile u64 *slot_preswap = (volatile u64 *)(ops + 0xC8ULL);
        if (d->prev_preswap >= 0x10000ULL) {
            u64 exp = our_preswap;
            ok_p = __atomic_compare_exchange_n(slot_preswap, &exp, d->prev_preswap, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ? 1 : 0;
        }
        if (d->prev_is_dirty >= 0x10000ULL) {
            u64 exp = our_dirty;
            ok_d = __atomic_compare_exchange_n(slot_dirty, &exp, d->prev_is_dirty, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ? 1 : 0;
        }
    }
    /* Cycle-proof: only clear ops_hooked when BOTH CAS pops succeeded so a peer above us never loops! */
    if (ok_p && ok_d) {
        __atomic_store_n(&d->ops_hooked, 0u, __ATOMIC_RELEASE);
    }
}

static u32 crec_gfxeng_drain_partial(volatile struct crec_data *d, u32 prev_dirty) {
    u64 gx = crec_resolve_valid_gfxeng(d);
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
}

static void crec_gfxeng_prepare_full(volatile struct crec_data *d, u32 prev_dirty) {
    u64 gx = crec_resolve_valid_gfxeng(d);
    if (!gx) return;
    u64 lb = d->libobj_base;
    if (prev_dirty == 0u &&
        (*(const volatile u8 *)(gx + 0x310ULL) == 0u ||
         (*(const volatile u8 *)(gx + 0x2e0ULL) & 1u) != 0u)) {
        ((drain_wgt_t)(lb + LIBOBJ_DRAIN_WGT))((void *)gx);
    }
    *(volatile u8 *)(gx + 0x32aULL) = 0u;
}

static u32 crec_gfxeng_was_full_clear(volatile struct crec_data *d) {
    u64 gx = crec_resolve_valid_gfxeng(d);
    if (!gx) return 1u;
    u32 nslots = (u32)(*(const volatile u8 *)(gx + 0xf9ULL));
    if (nslots < 1u || nslots > 8u) return 1u;
    for (u32 i = 0u; i < nslots; i++) {
        if (*(const volatile u8 *)(gx + 0xfcULL + (u64)i * 0x44ULL + 2ULL) != 0u) return 1u;
    }
    return 0u;
}

static int crec_should_draw_pre_hud(volatile struct crec_data *d, u32 *out_mode, u32 *out_phase) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 mode  = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    u32 phase = __atomic_load_n(&d->phase, __ATOMIC_ACQUIRE);
    if (phase != CREC_PHASE_REVIEW && phase != CREC_PHASE_FLUSHING &&
        phase != CREC_PHASE_REC_YIELD && !crec_mode_is_armed(mode)) {
        return 0;
    }
    u32 sm = crec_read_sysmode();
    u32 sid = crec_read_top_sid();
    if (!crec_should_buffer_live(sm, sid)) return 0;
    *out_mode = mode;
    *out_phase = phase;
    return 1;
}

CREC_SEC(".text.8hud")
u32 crec_hook_is_dirty(void) {
    volatile struct crec_data *d = DATA();
    u64 prev_fn = __atomic_load_n(&d->prev_is_dirty, __ATOMIC_ACQUIRE);
    if (prev_fn < 0x10000ULL && d->libobj_base >= 0x10000ULL) prev_fn = d->libobj_base + LIBOBJ_IS_DIRTY;
    u32 prev = (prev_fn >= 0x10000ULL) ? ((is_dirty_t)prev_fn)() : 0u;

    u32 mode = 0u, phase = 0u;
    int active = crec_should_draw_pre_hud(d, &mode, &phase);
    if (!active && !d->was_drawn && d->clear_ticks == 0u) return prev;

    u32 tgt   = crec_target_frames_for_mode(mode);
    u32 full  = (tgt > 0u && d->ring_count >= tgt) ? 1u : 0u;
    u32 flash = (phase == CREC_PHASE_FLUSHING) ? (u32)((crec_mono_ms() >> 8u) & 1ULL) : 1u;
    u32 rseq  = __atomic_load_n(&d->review_frame_seq, __ATOMIC_ACQUIRE);

    if (d->was_drawn && (!active || mode != d->last_drawn_mode || phase != d->last_drawn_phase ||
                         full != d->last_drawn_full || flash != d->last_drawn_flash ||
                         (phase == CREC_PHASE_REVIEW && rseq != d->last_drawn_rev_seq))) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    }
    if (d->clear_ticks > 0u) {
        crec_gfxeng_prepare_full(d, prev);
        return 1u;
    }
    if (active) {
        if (!d->was_drawn || prev != 0u ||
            (phase == CREC_PHASE_REVIEW && rseq != d->last_drawn_rev_seq) ||
            crec_gfxeng_drain_partial(d, prev) != 0u) {
            crec_gfxeng_prepare_full(d, prev);
            return 1u;
        }
    }
    return prev;
}

CREC_SEC(".text.9hud")
void crec_hook_preswap(void) {
    volatile struct crec_data *d = DATA();
    if (d->clear_ticks > 0u) d->clear_ticks--;

    u32 mode = 0u, phase = 0u;
    if (!crec_should_draw_pre_hud(d, &mode, &phase)) {
        d->was_drawn = 0u;
        goto chain_prev;
    }
    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) goto chain_prev;
    u64 fbrm  = *(const volatile u64 *)(lb + LIBOBJ_FBRM_PTR);
    u64 fimpl = (fbrm  >= 0x10000ULL) ? *(const volatile u64 *)(fbrm  + 0x08ULL) : 0ULL;
    u64 slot  = (fimpl >= 0x10000ULL) ? *(const volatile u64 *)(fimpl + 0x70ULL) : 0ULL;
    u64 bmp   = (slot  >= 0x10000ULL) ? *(const volatile u64 *)(slot  + 0x00ULL) : 0ULL;
    u64 desc  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x08ULL) : 0ULL;
    u64 virt  = (bmp   >= 0x10000ULL) ? *(const volatile u64 *)(bmp   + 0x10ULL) : 0ULL;
    if (desc < 0x10000ULL || virt < 0x10000ULL) goto chain_prev;
    if (*(const volatile u32 *)(desc + 0x00ULL) != CREC_LIBOBJ_BMP_MAGIC) goto chain_prev;
    u32 bmp_w = *(const volatile u16 *)(desc + 0x08ULL);
    u32 bmp_h = *(const volatile u16 *)(desc + 0x0aULL);
    u32 rowpx = *(const volatile u16 *)(desc + 0x18ULL);
    u32 fmt   = *(const volatile u32 *)(desc + 0x1cULL);
    if (bmp_w < 320u || bmp_w > 1920u || bmp_h < 240u || bmp_h > 1280u ||
        rowpx < bmp_w || rowpx > 2048u || (fmt != 1u && fmt != 2u)) goto chain_prev;

    if (phase != CREC_PHASE_REVIEW && !crec_gfxeng_was_full_clear(d)) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        crec_request_appfw_redraw(d);
        goto chain_prev;
    }

    (void)((gperm_finish_t)(lb + LIBOBJ_GPERM_FINISH))();
    u32 drew = 0u;
    u32 tgt   = crec_target_frames_for_mode(mode);
    u32 rc    = d->ring_count;
    u32 full  = (tgt > 0u && rc >= tgt) ? 1u : 0u;
    u32 flash = (phase == CREC_PHASE_FLUSHING) ? (u32)((crec_mono_ms() >> 8u) & 1ULL) : 1u;
    u32 rseq  = __atomic_load_n(&d->review_frame_seq, __ATOMIC_ACQUIRE);
    if (phase == CREC_PHASE_REVIEW) {
        u64 sp = __atomic_load_n(&d->scratch_ptr, __ATOMIC_ACQUIRE);
        if (sp >= 0x10000ULL) {
            const crec_scratch_t *sc = (const crec_scratch_t *)sp;
            u32 fbi = __atomic_load_n(&sc->rev_fb_idx, __ATOMIC_ACQUIRE) & 1u;
            drew = crec_draw_review_overlay_offbitmap_ex(
                (void *)virt, bmp_w, bmp_h, rowpx, fmt,
                sc->rev_fb[fbi], sc->rev_w, sc->rev_h,
                sc->rev_seq, sc->rev_from_sd, sc->rev_frame, sc->rev_total,
                sc->rev_cur_ms, sc->rev_tot_ms, sc->rev_paused);
        }
    } else {
        drew = crec_draw_pre_indicator_offbitmap((void *)virt, bmp_w, bmp_h, rowpx, fmt,
                                                 mode, phase, rc, tgt, flash);
    }
    if (drew) {
        d->was_drawn          = 1u;
        d->last_drawn_mode    = mode;
        d->last_drawn_phase   = phase;
        d->last_drawn_full    = full;
        d->last_drawn_flash   = flash;
        d->last_drawn_rev_seq = rseq;
        d->hud_blits++;
        __asm__ volatile("dsb sy" ::: "memory");
    }

chain_prev:
    {
        u64 prev_fn = __atomic_load_n(&d->prev_preswap, __ATOMIC_ACQUIRE);
        if (prev_fn < 0x10000ULL && d->libobj_base >= 0x10000ULL) prev_fn = d->libobj_base + LIBOBJ_PRESWAP;
        if (prev_fn >= 0x10000ULL) ((preswap_t)prev_fn)();
    }
}

/* Lazy bounded <= 24 MiB anon mmap scratch (~18.1 MiB; strictly freed to 0 on Off/L38!) */
__attribute__((noinline))
static crec_scratch_t *crec_alloc_scratch(volatile struct crec_data *d) {
    if (d->scratch_ptr >= 0x10000ULL) return (crec_scratch_t *)d->scratch_ptr;
    i64 p = crec_sc(CREC_NR_MMAP, 0L, (long)CREC_SCRATCH_MMAP_BYTES,
                    3L /* PROT_READ|PROT_WRITE */, 0x22L /* MAP_PRIVATE|MAP_ANON */, -1L, 0L);
    if ((p & 0xFFFL) != 0L || (u64)p >= 0xFFFFFFFFFFFFF000ULL || (u64)p < 0x10000ULL) {
        d->err = CREC_ERR_MMAP;
        return (crec_scratch_t *)0;
    }
    d->scratch_ptr = (u64)p;
    __atomic_store_n(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    d->peer.mmap_live = 1u;
    crec_scratch_t *sc = (crec_scratch_t *)(u64)p;
    crec_ring_reset(sc);
    return sc;
}

__attribute__((noinline))
static void crec_free_scratch(volatile struct crec_data *d) {
    u64 p = __atomic_exchange_n(&d->scratch_ptr, 0ULL, __ATOMIC_ACQ_REL);
    if (p >= 0x10000ULL) {
        (void)crec_sc(CREC_NR_MUNMAP, (long)p, (long)CREC_SCRATCH_MMAP_BYTES, 0L, 0L, 0L, 0L);
    }
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
    d->peer.mmap_live  = 0u;
    d->ring_count      = 0u;
    d->peer.ring_count = 0u;
}

/* =========================================================================
 * Strict 0-NAND Ver. 2.01 libInfraFsys.so SD Layer (<= 32 KiB chunks, <= 3 FDs!)
 * ========================================================================= */
__attribute__((noinline))
static void crec_fsys_init(volatile struct crec_data *d) {
    if (d->fsys_inited) return;
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0"
        "Fsys_FindNext\0"       "Fsys_Open\0"           "Fsys_Close\0"
        "Fsys_Read\0"           "Fsys_Write\0"          "Fsys_Seek\0"
        "Fsys_Flush\0"          "Fsys_FlushVolume\0"    "Fsys_Mkdir\0"
        "Fsys_Rename\0"         "Fsys_Remove\0";
    static const u32 plt_offs[14] = {
        0u,
        (u32)FSYS_V201_PLT_GET_DRV,    (u32)FSYS_V201_PLT_FIND_FIRST, (u32)FSYS_V201_PLT_FIND_NEXT,
        (u32)FSYS_V201_PLT_OPEN,       (u32)FSYS_V201_PLT_CLOSE,      (u32)FSYS_V201_PLT_READ,
        (u32)FSYS_V201_PLT_WRITE,      (u32)FSYS_V201_PLT_SEEK,       0u, 0u,
        (u32)FSYS_V201_PLT_MKDIR,      (u32)FSYS_V201_PLT_RENAME,     (u32)FSYS_V201_PLT_REMOVE
    };
    static const u32 got_offs[14] = {
        0u,
        (u32)FSYS_V201_GOT_GET_DRV,    (u32)FSYS_V201_GOT_FIND_FIRST, (u32)FSYS_V201_GOT_FIND_NEXT,
        (u32)FSYS_V201_GOT_OPEN,       (u32)FSYS_V201_GOT_CLOSE,      (u32)FSYS_V201_GOT_READ,
        (u32)FSYS_V201_GOT_WRITE,      (u32)FSYS_V201_GOT_SEEK,       0u, 0u,
        (u32)FSYS_V201_GOT_MKDIR,      (u32)FSYS_V201_GOT_RENAME,     (u32)FSYS_V201_GOT_REMOVE
    };
    int rdy = (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
    for (u32 i = 0u; i < 14u; i++) {
        void *fn = crec_safe_dlsym(crec_zstr_nth(syms_z, i));
        if (!fn && plt_offs[i] != 0u) {
            fn = fsys_cmn_plt_fallback(H.base, rdy, (u64)plt_offs[i], (u64)got_offs[i]);
        }
        d->fsys_fn[i] = fn;
    }
    d->fsys_avail = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                     d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[7] &&
                     d->fsys_fn[12]) ? 1u : 0u;
    d->fsys_inited = 1u;
}

__attribute__((noinline))
static const char *crec_find_dcim_root(volatile struct crec_data *d) {
    crec_fsys_init(d);
    if (d->fsys_avail) {
        int rdy = (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) ? 1 : 0;
        const volatile u8 *slots = rdy
            ? (const volatile u8 *)(H.base + FSYS_V201_MEDIA_SLOTS_OFF)
            : (const volatile u8 *)0;
        char drv = fsys_resolve_sd_drive_v45_ff(
            (fsys_cmn_getdrv_fn_t)d->fsys_fn[1],
            (fsys_cmn_getmnt_fn_t)d->fsys_fn[0],
            slots,
            (fsys_cmn_findfirst_fn_t)d->fsys_fn[2]);
        d->fsys_drv = (u32)(u8)drv;
        if (drv == 0) return (const char *)0; /* FAIL CLOSED: 0 NAND! */
        d->dcim_root_buf[0] = drv; d->dcim_root_buf[1] = ':'; d->dcim_root_buf[2] = '/';
        d->dcim_root_buf[3] = 'D'; d->dcim_root_buf[4] = 'C'; d->dcim_root_buf[5] = 'I';
        d->dcim_root_buf[6] = 'M'; d->dcim_root_buf[7] = '\0';
        return (const char *)d->dcim_root_buf;
    }
    /* POSIX fallback strictly ONLY when libInfraFsys.so absent (host/QEMU) */
    static const char cands[3][16] = { "/mnt/sd/DCIM", "/mnt/sd0/DCIM", "/mnt/sd1/DCIM" };
    for (u32 i = 0u; i < 3u; i++) {
        i64 fd = crec_sc(CREC_NR_OPENAT, CREC_AT_FDCWD, (long)cands[i], CREC_O_RDONLY | CREC_O_DIRECTORY, 0L, 0L, 0L);
        if (fd >= 0) {
            (void)crec_sc(CREC_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
            crec_copy((void *)d->dcim_root_buf, cands[i], crec_strlen(cands[i]) + 1u);
            return (const char *)d->dcim_root_buf;
        }
    }
    return (const char *)0;
}

static int crec_sd_open_rd(volatile struct crec_data *d, const char *path, struct crec_sd_file *out) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= CREC_MAX_OPEN_FDS) { d->err = CREC_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        if (!d->fsys_fn[6] || !d->fsys_fn[8]) return 0;
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, FSYS_CMN_O_RDONLY) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = crec_sc(CREC_NR_OPENAT, CREC_AT_FDCWD, (long)path, CREC_O_RDONLY, 0L, 0L, 0L);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

static int crec_sd_seek_abs(volatile struct crec_data *d, struct crec_sd_file *f, u32 off) {
    if (!f || !f->is_open) return 0;
    if (f->is_fsys) {
        u64 npos = 0ULL;
        return (((int (*)(void *, i64, int, u64 *))d->fsys_fn[8])(f->fh, (i64)off, 0, &npos) == 0) ? 1 : 0;
    }
    return (crec_sc(CREC_NR_LSEEK, (long)f->fd, (long)off, 0L, 0L, 0L, 0L) >= 0) ? 1 : 0;
}

static u32 crec_sd_read_some(volatile struct crec_data *d, struct crec_sd_file *f, void *buf, u32 len) {
    u8 *p = (u8 *)buf;
    u32 done = 0u;
    while (done < len) {
        u32 rem = len - done;
        u32 ch = (rem > CREC_IO_CHUNK_BYTES) ? CREC_IO_CHUNK_BYTES : rem;
        int r = f->is_fsys
            ? ((int (*)(void *, void *, int))d->fsys_fn[6])(f->fh, p + done, (int)ch)
            : (int)crec_sc(CREC_NR_READ, (long)f->fd, (long)(p + done), (long)ch, 0L, 0L, 0L);
        if (r <= 0) break;
        done += (u32)r;
    }
    return done;
}

static int crec_sd_open_wr_new(volatile struct crec_data *d, const char *path, struct crec_sd_file *out) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= CREC_MAX_OPEN_FDS) { d->err = CREC_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, FSYS_CMN_O_WR_NEW) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = crec_sc(CREC_NR_OPENAT, CREC_AT_FDCWD, (long)path, CREC_O_WR_NEW, 0644L, 0L, 0L);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

static void crec_sd_close(volatile struct crec_data *d, struct crec_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) (void)((int (*)(void *))d->fsys_fn[5])(f->fh);
    else            (void)crec_sc(CREC_NR_CLOSE, (long)f->fd, 0L, 0L, 0L, 0L, 0L);
    f->fh = (void *)0; f->fd = -1; f->is_open = 0u;
    if (d->open_fds > 0u) __atomic_sub_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
}

/* Chunked <= 32 KiB SD writes with 0 ms Playback / REC preemption! */
static int crec_sd_write_exact(volatile struct crec_data *d, struct crec_sd_file *f,
                               const void *buf, u32 len, int yield_on_rec) {
    const u8 *p = (const u8 *)buf;
    u32 done = 0u;
    while (done < len) {
        if (crec_should_preempt_save(d, yield_on_rec)) return 0;
        u32 rem = len - done;
        u32 ch  = (rem > CREC_IO_CHUNK_BYTES) ? CREC_IO_CHUNK_BYTES : rem;
        if (f->is_fsys) {
            int w = ((int (*)(void *, const void *, int))d->fsys_fn[7])(f->fh, p + done, (int)ch);
            if (w <= 0) return 0;
            done += (u32)w;
        } else {
            i64 w = crec_sc(CREC_NR_WRITE, (long)f->fd, (long)(p + done), (long)ch, 0L, 0L, 0L);
            if (w <= 0) return 0;
            done += (u32)w;
        }
    }
    return 1;
}

static void crec_sd_flush(volatile struct crec_data *d, struct crec_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) { if (d->fsys_fn[9]) (void)((int (*)(void *))d->fsys_fn[9])(f->fh); }
    else            (void)crec_sc(CREC_NR_FSYNC, (long)f->fd, 0L, 0L, 0L, 0L, 0L);
}

static void crec_sd_flush_vol(volatile struct crec_data *d) {
    if (d->fsys_avail && d->fsys_fn[10] && d->fsys_drv != 0u) {
        (void)((int (*)(char))d->fsys_fn[10])((char)d->fsys_drv);
    }
}

static void crec_sd_mkdir(volatile struct crec_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[11]) (void)((int (*)(const char *))d->fsys_fn[11])(path);
    } else {
        (void)crec_sc(CREC_NR_MKDIRAT, CREC_AT_FDCWD, (long)path, 0755L, 0L, 0L, 0L);
    }
}

static void crec_sd_remove(volatile struct crec_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[13]) (void)((int (*)(const char *))d->fsys_fn[13])(path);
    } else {
        (void)crec_sc(CREC_NR_UNLINKAT, CREC_AT_FDCWD, (long)path, 0L, 0L, 0L, 0L);
    }
}

/* CRITICAL Ver. 2.01 contract: Fsys_Rename takes BASENAME ONLY as arg 2! */
static int crec_sd_rename_atomic(volatile struct crec_data *d, const char *tmp_full, const char *dst_full) {
    if (d->fsys_avail) {
        const char *base = crec_fsys_basename_only(dst_full);
        if (!base) return 0;
        return (((int (*)(const char *, const char *))d->fsys_fn[12])(tmp_full, base) == 0) ? 1 : 0;
    }
    return (crec_sc(CREC_NR_RENAMEAT, CREC_AT_FDCWD, (long)tmp_full, CREC_AT_FDCWD, (long)dst_full, 0L, 0L) == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 crec_scan_max_prec_seq(volatile struct crec_data *d, crec_scratch_t *sc, const char *dir_path) {
    u32 max_seq = d->saved_seq;
    if (!dir_path || !sc) return max_seq;
    if (d->fsys_avail) {
        char pat[112];
        static const char s_star[] = "*";
        crec_join_path(pat, (u32)sizeof(pat), dir_path, s_star);
        u8 *fctx = sc->dir_io.fsys_find_ctx;
        if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, FSYS_CMN_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 4096u; g++) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                if (nm && nm[0] != '\0') {
                    u32 s = crec_parse_prec_seq(nm);
                    if (s > max_seq) max_seq = s;
                }
                if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
            }
        }
        return max_seq;
    }
    i64 fd = crec_sc(CREC_NR_OPENAT, CREC_AT_FDCWD, (long)dir_path, CREC_O_RDONLY | CREC_O_DIRECTORY, 0L, 0L, 0L);
    if (fd < 0) return max_seq;
    for (;;) {
        i64 nr = crec_sc(CREC_NR_GETDENTS64, (long)fd, (long)sc->dir_io.dirent_buf, 4096L, 0L, 0L, 0L);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct crec_linux_dirent64 *de = (const struct crec_linux_dirent64 *)(sc->dir_io.dirent_buf + pos);
            if (de->d_reclen == 0u) break;
            u32 s = crec_parse_prec_seq(de->d_name);
            if (s > max_seq) max_seq = s;
            pos += (i64)de->d_reclen;
        }
    }
    (void)crec_sc(CREC_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return max_seq;
}

/* =========================================================================
 * Persistent RO /dev/mem + DMM + BTAB Handle (0 per-frame open/alloc churn!)
 * Released immediately on Playback / Menu / REC / Review / Off / Shutdown!
 * ========================================================================= */
struct crec_dma_ctx {
    int       devmem_fd;
    int       yield_held;
    u32       dmm_sz;
    u32       dmm_hdl;
    u64       dmm_phys;
    u64       map_base;
    u64       map_len;
    const u8 *dmm_buf;
    u64       btab_map;
    alloc_t   fn_alloc;
    free_t    fn_free;
    xfer_t    fn_xfer;
};

static void crec_dma_init(struct crec_dma_ctx *c) {
    crec_zero(c, (u32)sizeof(*c));
    c->devmem_fd = -1;
}

__attribute__((noinline))
static void crec_dma_release(struct crec_dma_ctx *c) {
    if (!c) return;
    if (c->btab_map) {
        (void)crec_sc(CREC_NR_MUNMAP, (long)c->btab_map, 4096L, 0L, 0L, 0L, 0L);
        c->btab_map = 0ULL;
    }
    if (c->map_base) {
        (void)crec_sc(CREC_NR_MUNMAP, (long)c->map_base, (long)c->map_len, 0L, 0L, 0L, 0L);
        c->map_base = 0ULL; c->map_len = 0ULL; c->dmm_buf = (const u8 *)0;
    }
    if (c->dmm_phys && c->dmm_hdl && c->fn_free) {
        (void)c->fn_free(c->dmm_hdl);
    }
    c->dmm_phys = 0ULL; c->dmm_hdl = 0u; c->dmm_sz = 0u;
    if (c->yield_held) {
        scope_dmm_yield_release(H.base);
        c->yield_held = 0;
    }
    if (c->devmem_fd >= 0) {
        (void)crec_sc(CREC_NR_CLOSE, (long)c->devmem_fd, 0L, 0L, 0L, 0L, 0L);
        c->devmem_fd = -1;
    }
}

__attribute__((noinline))
static int crec_dma_ensure(volatile struct crec_data *d, struct crec_dma_ctx *c) {
    if (c->devmem_fd >= 0 && c->dmm_buf && c->dmm_phys && c->fn_xfer) return 1;
    crec_dma_release(c);
    u64 sc_base = crec_ensure_libsencore(d);
    if (sc_base < 0x10000ULL) return 0;
    if (!crec_prologue_ok(sc_base, LIBSC_ALLOC, G_SC_ALLOC, 4u) ||
        !crec_prologue_ok(sc_base, LIBSC_FREE,  G_SC_FREE,  4u) ||
        !crec_prologue_ok(sc_base, LIBSC_XFER,  G_SC_XFER,  4u)) {
        return 0;
    }
    c->fn_alloc = (alloc_t)(sc_base + LIBSC_ALLOC);
    c->fn_free  = (free_t )(sc_base + LIBSC_FREE);
    c->fn_xfer  = (xfer_t )(sc_base + LIBSC_XFER);

    static const char s_devmem[] = "/dev/mem";
    i64 fd = crec_sc(CREC_NR_OPENAT, CREC_AT_FDCWD, (long)s_devmem, CREC_O_RDONLY | CREC_O_SYNC, 0L, 0L, 0L);
    if (fd < 0) return 0;
    c->devmem_fd = (int)fd;
    c->yield_held = scope_dmm_yield_acquire(H.base);

    u32 try_sizes[2] = { CREC_DMM_FAST_SIZE, CREC_DMM_SAFE_SIZE };
    for (u32 k = 0u; k < 2u; k++) {
        u32 req_sz = try_sizes[k], thdl = 0u;
        u64 phys = c->fn_alloc(req_sz, &thdl);
        if (!phys || thdl == 0u || (phys & 0x3FULL) != 0ULL ||
            phys < CREC_RAM_LO || phys + (u64)req_sz > CREC_RAM_HI) {
            if (phys && thdl != 0u) (void)c->fn_free(thdl);
            continue;
        }
        u64 lead = phys & 0xFFFULL;
        u64 mlen = (lead + (u64)req_sz + 0xFFFULL) & ~0xFFFULL;
        i64 m = crec_sc(CREC_NR_MMAP, 0L, (long)mlen, CREC_PROT_READ, CREC_MAP_SHARED,
                        (long)fd, (long)(phys - lead));
        if ((m & 0xFFFL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL) {
            (void)c->fn_free(thdl);
            continue;
        }
        c->dmm_sz   = req_sz;
        c->dmm_hdl  = thdl;
        c->dmm_phys = phys;
        c->map_base = (u64)m;
        c->map_len  = mlen;
        c->dmm_buf  = (const u8 *)(c->map_base + lead);
        break;
    }
    if (!c->dmm_buf) { crec_dma_release(c); return 0; }

    u64 mbox_pa = BTAB_AVCAM_PHYS_BASE + (u64)BTAB_MBOX_PAGE;
    i64 mp = crec_sc(CREC_NR_MMAP, 0L, 4096L, CREC_PROT_READ, CREC_MAP_SHARED, (long)fd, (long)mbox_pa);
    if ((mp & 0xFFFL) == 0L && (u64)mp < 0xFFFFFFFFFFFFF000ULL) c->btab_map = (u64)mp;
    return 1;
}

/* 100% Read-Only Live 48 kHz Stereo PCM Tap via Persistent BTAB Mailbox (0 writes!) */
__attribute__((noinline))
static u32 crec_poll_btab_audio_ro(crec_scratch_t *sc, const struct crec_dma_ctx *c) {
    if (!sc || !c || c->devmem_fd < 0 || !c->btab_map) return 0u;
    u32 got_live = 0u;
    const volatile struct btab_mailbox *mb =
        (const volatile struct btab_mailbox *)(c->btab_map + (u64)BTAB_MBOX_PAGE_REL);
    if (mb->magic != BTAB_MAGIC || mb->version != BTAB_VERSION) return 0u;
    u32 bt_en = __atomic_load_n(&mb->bt_enable, __ATOMIC_ACQUIRE);
    u32 bt_rb = mb->bt_ring_bytes;
    u64 bt_pa = mb->bt_ring_phys;
    if (bt_en == 1u && bt_rb == BTAB_RING_BYTES &&
        bt_pa >= CREC_RAM_LO && bt_pa + (u64)bt_rb <= CREC_RAM_HI && (bt_pa & 0xFFFULL) == 0ULL) {
        u32 wp = __atomic_load_n(&mb->bt_wp, __ATOMIC_ACQUIRE);
        if (!sc->aud_bt_synced) { sc->aud_bt_rp_cursor = wp; sc->aud_bt_synced = 1u; }
        u32 delta = wp - sc->aud_bt_rp_cursor;
        if (delta > BTAB_RING_BYTES) { sc->aud_bt_rp_cursor = wp - BTAB_SLOT_BYTES; delta = BTAB_SLOT_BYTES; }
        if (delta > 16384u) delta = 16384u;
        delta &= ~3u;
        if (delta >= 4u) {
            i64 rp = crec_sc(CREC_NR_MMAP, 0L, (long)BTAB_RING_BYTES, CREC_PROT_READ,
                             CREC_MAP_SHARED, (long)c->devmem_fd, (long)bt_pa);
            if ((rp & 0xFFFL) == 0L && (u64)rp < 0xFFFFFFFFFFFFF000ULL) {
                const u8 *rbuf = (const u8 *)(u64)rp;
                u32 start = sc->aud_bt_rp_cursor % BTAB_RING_BYTES;
                u32 first = BTAB_RING_BYTES - start;
                if (first > delta) first = delta;
                crec_copy(sc->io_buf, rbuf + start, first);
                if (delta > first) crec_copy(sc->io_buf + first, rbuf, delta - first);
                (void)crec_sc(CREC_NR_MUNMAP, (long)rp, (long)BTAB_RING_BYTES, 0L, 0L, 0L, 0L);
                crec_aud_fifo_push(sc, (const crec_i16 *)(const void *)sc->io_buf, delta >> 2u);
                sc->aud_bt_rp_cursor += delta;
                got_live = 1u;
            }
        }
    } else {
        sc->aud_bt_synced = 0u;
        u64 lpa = mb->lpcm_phys; u32 lsz = mb->lpcm_size; u32 csz = mb->chunk_bytes;
        u32 tks = __atomic_load_n(&mb->avcam_ticks, __ATOMIC_ACQUIRE);
        if (tks != sc->aud_last_avcam_ticks && csz == BTAB_SLOT_BYTES &&
            lsz >= BTAB_SLOT_BYTES && lsz <= 0x40000u &&
            lpa >= CREC_RAM_LO && lpa + (u64)lsz <= CREC_RAM_HI) {
            u32 sl = mb->active_slot;
            if ((u64)(sl + 1u) * (u64)BTAB_SLOT_BYTES <= (u64)lsz) {
                u64 spa = lpa + (u64)sl * (u64)BTAB_SLOT_BYTES;
                u64 plo = spa & ~0xFFFULL, lead = spa - plo;
                u64 mlen = (lead + (u64)BTAB_SLOT_BYTES + 0xFFFULL) & ~0xFFFULL;
                i64 lp = crec_sc(CREC_NR_MMAP, 0L, (long)mlen, CREC_PROT_READ,
                                 CREC_MAP_SHARED, (long)c->devmem_fd, (long)plo);
                if ((lp & 0xFFFL) == 0L && (u64)lp < 0xFFFFFFFFFFFFF000ULL) {
                    crec_copy(sc->io_buf, (const u8 *)((u64)lp + lead), BTAB_SLOT_BYTES);
                    (void)crec_sc(CREC_NR_MUNMAP, (long)lp, (long)mlen, 0L, 0L, 0L, 0L);
                    crec_aud_fifo_push(sc, (const crec_i16 *)(const void *)sc->io_buf, BTAB_SLOT_FRAMES);
                    sc->aud_last_avcam_ticks = tks;
                    got_live = 1u;
                }
            }
        }
    }
    return got_live;
}

/* 100% RO LiveView PRC L0/L1 Grabber (dir == 0 HARD INVARIANT!) */
static int crec_dmm_read_chunk_ro(xfer_t fn_xfer, u64 dmm_phys, const u8 *dmm_buf, u32 dmm_cap,
                                  int devmem_fd, const crec_prc_desc_t *pd,
                                  u64 rel_off, u8 *dst, u32 len) {
    if (!pd || !dst || len == 0u || len > dmm_cap) return 0;
    u64 phys = pd->y_phys + rel_off;
    if (phys < pd->y_phys) return 0;
    if (pd->bank == CREC_BANK_CP_DRAM_8G || pd->bank == CREC_BANK_CP_DRAM_5G) {
        u64 cp_lim = (pd->bank == CREC_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64 = (u64)pd->cp_addr + rel_off;
        u64 a_lo = cp64 & ~63ULL, a_hi = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n = (u32)(a_hi - a_lo), lead = (u32)(cp64 - a_lo);
        if (a_hi > cp_lim || n == 0u || n > dmm_cap || !dmm_buf || !dmm_phys) return 0;
        if (fn_xfer(0u /* STRICTLY RO! */, a_lo, dmm_phys, n) != 0u) return 0;
        crec_copy(dst, dmm_buf + lead, len);
        return 1;
    }
    if (pd->bank == CREC_BANK_LINUX_DRAM) {
        if (phys < CREC_RAM_LO || phys + (u64)len > CREC_RAM_HI || devmem_fd < 0) return 0;
        u64 p_lo = phys & ~0xFFFULL, lead = phys - p_lo;
        u64 maplen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        i64 m = crec_sc(CREC_NR_MMAP, 0L, (long)maplen, CREC_PROT_READ, CREC_MAP_SHARED,
                        (long)devmem_fd, (long)p_lo);
        if ((m & 0xFFFL) != 0L || (u64)m >= 0xFFFFFFFFFFFFF000ULL) return 0;
        crec_copy(dst, (const u8 *)((u64)m + lead), len);
        (void)crec_sc(CREC_NR_MUNMAP, (long)m, (long)maplen, 0L, 0L, 0L, 0L);
        return 1;
    }
    return 0;
}

__attribute__((noinline))
static int crec_grab_liveview_ro(volatile struct crec_data *d, crec_scratch_t *sc,
                                 struct crec_dma_ctx *c, u32 *out_w, u32 *out_h) {
    if (!sc || !c || !out_w || !out_h || !crec_dma_ensure(d, c)) return 0;
    xfer_t fn_xfer = c->fn_xfer;
    int got_desc = 0;
    crec_prc_desc_t desc;
    crec_zero(&desc, (u32)sizeof(desc));
    if (fn_xfer(0u /* STRICTLY RO! */, CREC_CP_PRC_ADAM_BASE, c->dmm_phys, CREC_CP_PRC_ADAM_LEN) == 0u) {
        const u8 *raw = c->dmm_buf + CREC_CP_PRC_ADAM_OFF;
        u32 widx = crec_le32(raw + CREC_PRC_ADAM_WIDX_OFF);
        if (widx < 4u) {
            u32 latest = (widx + 3u) & 3u;
            const u8 *slot = raw + CREC_PRC_ADAM_RING_OFF + latest * CREC_PRC_SLOT_BYTES;
            if (crec_parse_prc_slot_l0_first(slot, c->dmm_sz, &desc)) got_desc = 1;
        }
    }
    if (!got_desc && fn_xfer(0u /* STRICTLY RO! */, CREC_CP_PRC_LC_BASE, c->dmm_phys, CREC_CP_PRC_LC_LEN) == 0u) {
        const u8 *slot = c->dmm_buf + CREC_CP_PRC_LC_OFF;
        if (crec_parse_prc_slot_l0_first(slot, c->dmm_sz, &desc)) got_desc = 1;
    }
    if (!got_desc || desc.row_stride == 0u || desc.row_stride + 128u > c->dmm_sz) {
        crec_dma_release(c);
        return 0;
    }
    u32 dst_w = 640u, dst_h = 360u;
    crec_choose_output_dims(&desc, &dst_w, &dst_h);
    u32 cw = dst_w >> 1u;
    u32 strip_cap = (c->dmm_sz - 128u < CREC_IO_CHUNK_BYTES) ? (c->dmm_sz - 128u) : CREC_IO_CHUNK_BYTES;
    u32 rows_per_dma = strip_cap / desc.row_stride;
    if (rows_per_dma == 0u) rows_per_dma = 1u;
    int ok = 1;
    u32 dst_y = 0u;
    for (u32 cy0 = 0u; cy0 < desc.valid_h && dst_y < dst_h && ok; cy0 += rows_per_dma) {
        u32 n_rows = desc.valid_h - cy0;
        if (n_rows > rows_per_dma) n_rows = rows_per_dma;
        u32 sy_next = (dst_y * desc.valid_h) / dst_h;
        if (sy_next >= cy0 + n_rows) continue;
        u32 chunk_bytes = n_rows * desc.row_stride;
        u64 rel_off = (u64)cy0 * (u64)desc.row_stride;
        if (!crec_dmm_read_chunk_ro(fn_xfer, c->dmm_phys, c->dmm_buf, c->dmm_sz,
                                    c->devmem_fd, &desc, rel_off, sc->io_buf, chunk_bytes)) {
            d->dma_errors++;
            ok = 0;
            break;
        }
        while (dst_y < dst_h) {
            u32 sy = (dst_y * desc.valid_h) / dst_h;
            if (sy >= desc.valid_h) sy = desc.valid_h - 1u;
            if (sy >= cy0 + n_rows) break;
            const u8 *row = sc->io_buf + (sy - cy0) * desc.row_stride;
            u32 emit_c = ((dst_y & 1u) == 0u) ? 1u : 0u;
            u32 ci = (dst_y >> 1u) * cw;
            crec_uyvy_row_to_420(row, desc.valid_w, dst_w,
                                 sc->lv_y + dst_y * dst_w,
                                 emit_c ? (sc->lv_cb + ci) : (crec_u8 *)0,
                                 emit_c ? (sc->lv_cr + ci) : (crec_u8 *)0,
                                 emit_c);
            dst_y++;
        }
    }
    if (ok && dst_y == dst_h) {
        *out_w = dst_w; *out_h = dst_h;
        d->dma_reads++;
        return 1;
    }
    crec_dma_release(c);
    return 0;
}

/* =========================================================================
 * Atomic QuickTime `.MOV` Pre-Roll Flush (`DCIM/103PREC/PREC_####.MOV`)
 * ========================================================================= */
__attribute__((noinline))
static int crec_flush_snapshot_mov(volatile struct crec_data *d, crec_scratch_t *sc, int yield_on_rec) {
    if (!sc || sc->snap_count == 0u || sc->snap_count > CREC_RING_SLOTS) {
        d->err = CREC_ERR_EMPTY_RING;
        return 0;
    }

    d->phase      = CREC_PHASE_FLUSHING;
    d->peer.phase = CREC_PHASE_FLUSHING;
    d->err        = CREC_OK;
    (void)crec_ops_attach(d);
    crec_natv_clear(H.base);
    crec_request_appfw_redraw(d);

    const char *dcim = crec_find_dcim_root(d);
    if (!dcim) {
        d->err = CREC_ERR_NO_SD;
        static const char s_nosd[] = "PRE-REC * INSERT SD CARD";
        crec_emit_toast(d, s_nosd, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        return 0;
    }

    static const char s_sub[] = "103PREC";
    crec_join_path((char *)d->prec_dir_buf, (u32)sizeof(d->prec_dir_buf), dcim, s_sub);
    crec_sd_mkdir(d, dcim);
    crec_sd_mkdir(d, (const char *)d->prec_dir_buf);

    u32 max_seq  = crec_scan_max_prec_seq(d, sc, (const char *)d->prec_dir_buf);
    u32 next_seq = (max_seq < 9999u) ? (max_seq + 1u) : 1u;

    /* Derive exact wall-clock per-frame durations so saved .MOV plays back at true 1.00x real time! */
    u32 n = sc->snap_count;
    u32 total_ms = 0u;
    u32 is_vfr = crec_compute_frame_durs_ms(sc, sc->mov_v_durs_ms, &total_ms);
    u32 base_audio_bytes = sc->snap_audio_spf * CREC_AUDIO_FRAME_BYTES;
    u32 cur_off = CREC_MOV_FTYP_SIZE + CREC_MOV_MDAT_HDR_SIZE;
    for (u32 i = 0u; i < n; i++) {
        u32 si = sc->snap_order[i];
        u32 vl = sc->meta[si].jpeg_len;
        if (vl < 4u || vl > CREC_FRAME_MAX_BYTES) {
            d->err = CREC_ERR_EMPTY_RING;
            return 0;
        }
        u32 ab = is_vfr ? (sc->mov_v_durs_ms[i] * 48u * CREC_AUDIO_FRAME_BYTES) : base_audio_bytes;
        sc->mov_v_offs[i]  = cur_off;
        sc->mov_v_sizes[i] = vl;
        cur_off += vl;
        sc->mov_a_offs[i]  = cur_off;
        cur_off += ab;
    }
    u32 tmcd_off = cur_off;
    u32 mdat_pay = (cur_off - (CREC_MOV_FTYP_SIZE + CREC_MOV_MDAT_HDR_SIZE)) + CREC_MOV_TMCD_SAMPLE_LEN;

    u32 moov_len = crec_mov_build_moov_ex(sc->moov_buf, CREC_MOOV_BUF_CAP,
                                          sc->mov_v_sizes, sc->mov_v_offs, sc->mov_a_offs,
                                          is_vfr ? sc->mov_v_durs_ms : (const crec_u32 *)0,
                                          n, sc->snap_width, sc->snap_height,
                                          sc->snap_ntsc_23976, tmcd_off);
    if (moov_len == 0u) {
        d->err = CREC_ERR_MOOV;
        return 0;
    }

    char nm_tmp[16], nm_mov[16], p_tmp[96], p_mov[96];
    static const char e_tmp[3] = { 'T','M','P' };
    static const char e_mov[3] = { 'M','O','V' };
    crec_format_prec_name(nm_tmp, next_seq, e_tmp);
    crec_format_prec_name(nm_mov, next_seq, e_mov);
    crec_join_path(p_tmp, (u32)sizeof(p_tmp), (const char *)d->prec_dir_buf, nm_tmp);
    crec_join_path(p_mov, (u32)sizeof(p_mov), (const char *)d->prec_dir_buf, nm_mov);

    struct crec_sd_file wf;
    if (!crec_sd_open_wr_new(d, p_tmp, &wf)) {
        if (d->err == CREC_OK) d->err = CREC_ERR_IO;
        return 0;
    }

    u8 hdr28[28], tmcd4[4];
    crec_mov_write_ftyp_and_mdat_hdr(hdr28, mdat_pay);
    crec_put_be32(tmcd4, sc->snap_start_tc_frame);

    if (is_vfr) crec_zero(sc->io_buf, CREC_IO_CHUNK_BYTES);
    int ok = crec_sd_write_exact(d, &wf, hdr28, 28u, yield_on_rec);
    for (u32 i = 0u; ok && i < n; i++) {
        u32 si = sc->snap_order[i];
        u32 ab = is_vfr ? (sc->mov_v_durs_ms[i] * 48u * CREC_AUDIO_FRAME_BYTES) : base_audio_bytes;
        u32 first_a = (ab < base_audio_bytes) ? ab : base_audio_bytes;
        ok = crec_sd_write_exact(d, &wf, sc->video_ring[si], sc->meta[si].jpeg_len, yield_on_rec) &&
             crec_sd_write_exact(d, &wf, sc->audio_ring[si], first_a, yield_on_rec);
        u32 pad_rem = (ab > first_a) ? (ab - first_a) : 0u;
        while (ok && pad_rem > 0u) {
            u32 ch = (pad_rem > CREC_IO_CHUNK_BYTES) ? CREC_IO_CHUNK_BYTES : pad_rem;
            ok = crec_sd_write_exact(d, &wf, sc->io_buf, ch, yield_on_rec);
            pad_rem -= ch;
        }
        if (ok && (i == 0u || ((i + 1u) & 3u) == 0u || (i + 1u) == n)) {
            crec_request_appfw_redraw(d);
        }
    }
    if (ok) ok = crec_sd_write_exact(d, &wf, tmcd4, 4u, yield_on_rec);
    if (ok) ok = crec_sd_write_exact(d, &wf, sc->moov_buf, moov_len, yield_on_rec);
    if (ok) crec_sd_flush(d, &wf);
    crec_sd_close(d, &wf);

    if (!ok) {
        crec_sd_remove(d, p_tmp);
        if (d->err == CREC_OK) d->err = CREC_ERR_IO;
        return 0;
    }

    crec_sd_remove(d, p_mov);
    if (!crec_sd_rename_atomic(d, p_tmp, p_mov)) {
        crec_sd_remove(d, p_tmp);
        d->err = CREC_ERR_IO;
        return 0;
    }
    crec_sd_flush_vol(d);

    d->saved_seq        = next_seq;
    d->saved_count++;
    d->peer.saved_seq   = next_seq;
    d->peer.saved_count = d->saved_count;
    d->peer.last_width  = sc->snap_width;
    d->peer.last_height = sc->snap_height;

    char toast[48];
    crec_format_saved_toast_ms(toast, next_seq, total_ms);
    crec_emit_toast(d, toast, UX_PRIO_ACTION, UX_ACCENT_TEAL, CREC_TOAST_MS);
    return 1;
}

static int crec_get_infra_tables(volatile struct crec_data *d, u64 *cfg, u32 *n_keys, u64 *cache) {
    u64 lb = crec_ensure_libobj(d);
    if (lb < 0x10000ULL) return 0;
    if (!crec_prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) ||
        !crec_prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) ||
        !crec_prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) return 0;
    u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
    if (inst < 0x10000ULL) return 0;
    *cfg = *(const volatile u64 *)(inst + 0x20ULL);
    *n_keys = *(const volatile u32 *)(inst + 0x2CULL);
    *cache = *(const volatile u64 *)(inst + 0x38ULL);
    return 1;
}

static int crec_read_rec_key_held(volatile struct crec_data *d) {
    u64 cfg = 0ULL, cache = 0ULL; u32 n_keys = 0u;
    if (!crec_get_infra_tables(d, &cfg, &n_keys, &cache)) return 0;
    return (crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_REC) ||
            crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_VG_REC) ||
            crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_REC_TRIG)) ? 1 : 0;
}

/* Native on-camera Pre-Rec Clip Review Player (plays newest DCIM/103PREC/PREC_####.MOV or live RAM ring!) */
__attribute__((noinline))
static void crec_run_review_player(volatile struct crec_data *d, crec_scratch_t *sc) {
    if (!sc) return;
    struct crec_sd_file rf;
    rf.fh = (void *)0; rf.fd = -1; rf.is_fsys = 0u; rf.is_open = 0u;
    u32 total = 0u, from_sd = 0u, seq = 0u;

    /* Source A: Newest saved PREC_####.MOV on SD card */
    const char *dcim = crec_find_dcim_root(d);
    if (dcim) {
        static const char s_sub[] = "103PREC";
        crec_join_path((char *)d->prec_dir_buf, (u32)sizeof(d->prec_dir_buf), dcim, s_sub);
        u32 max_seq = crec_scan_max_prec_seq(d, sc, (const char *)d->prec_dir_buf);
        if (max_seq > 0u) {
            char nm[16], full[96];
            static const char e_mov[3] = { 'M','O','V' };
            crec_format_prec_name(nm, max_seq, e_mov);
            crec_join_path(full, (u32)sizeof(full), (const char *)d->prec_dir_buf, nm);
            if (crec_sd_open_rd(d, full, &rf)) {
                u8 hdr28[28];
                if (crec_sd_read_some(d, &rf, hdr28, 28u) == 28u &&
                    hdr28[4] == 'f' && hdr28[5] == 't' && hdr28[24] == 'm' && hdr28[25] == 'd') {
                    u32 mdat_sz = crec_get_be32(hdr28 + 20u);
                    u32 moov_off = 20u + mdat_sz;
                    if (mdat_sz > 28u && crec_sd_seek_abs(d, &rf, moov_off)) {
                        u32 mlen = crec_sd_read_some(d, &rf, sc->moov_buf, CREC_MOOV_BUF_CAP);
                        u32 mw = 0u, mh = 0u;
                        u32 nf = crec_mov_parse_video_index_ex(sc->moov_buf, mlen,
                                                               sc->rev_v_offs, sc->rev_v_sizes,
                                                               sc->rev_v_durs_ms, CREC_RING_SLOTS, &mw, &mh);
                        if (nf > 0u) { total = nf; from_sd = 1u; seq = max_seq; }
                    }
                }
                if (!from_sd) crec_sd_close(d, &rf);
            }
        }
    }

    /* Source B: Live rolling RAM pre-roll ring if no saved .MOV yet */
    if (total == 0u && sc->ring_count > 0u) {
        crec_smpte_tc_t dummy_tc = { 1u, 0u, 0u, 0u };
        u32 sn = crec_ring_snapshot(sc, sc->ring_count, &dummy_tc, 0u);
        if (sn > 0u) {
            u32 dummy_tot = 0u;
            (void)crec_compute_frame_durs_ms(sc, sc->rev_v_durs_ms, &dummy_tot);
            total = sn; from_sd = 0u; seq = 0u;
        }
    }
    if (total == 0u) {
        static const char s_noclip[] = "PRE-REC * NO SAVED CLIP YET";
        crec_emit_toast(d, s_noclip, UX_PRIO_INFO, UX_ACCENT_SLATE, 2400u);
        return;
    }

    /* Wait up to 8 s for user to exit Menu to LiveView before taking over LCD OffBitmap */
    u64 w0 = crec_mono_ms();
    while (!crec_should_buffer_live(crec_read_sysmode(), crec_read_top_sid())) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
            crec_read_sysmode() == 4u || crec_is_rec_busy(crec_read_rec_status()) ||
            (crec_mono_ms() - w0) > 8000ULL) {
            crec_sd_close(d, &rf);
            return;
        }
        crec_sleep_ms(25u);
    }

    u32 rev_tot_ms = 0u;
    for (u32 i = 0u; i < total; i++) {
        u32 dm = sc->rev_v_durs_ms[i];
        if (dm < 20u) dm = 42u; else if (dm > 500u) dm = 500u;
        sc->rev_v_durs_ms[i] = dm;
        rev_tot_ms += dm;
    }
    sc->rev_seq = seq; sc->rev_from_sd = from_sd; sc->rev_total = total;
    sc->rev_tot_ms = rev_tot_ms; sc->rev_cur_ms = sc->rev_v_durs_ms[0];
    sc->rev_frame = 0u; sc->rev_paused = 0u;
    (void)crec_ops_attach(d);
    d->phase = CREC_PHASE_REVIEW; d->peer.phase = CREC_PHASE_REVIEW;
    d->review_clips_played++;

    u32 step_f = (total > 24u) ? (total / 10u) : 1u;
    u32 fi = 0u, paused = 0u, need_dec = 1u;
    u32 prev_l = 0u, prev_r = 0u, prev_ok = 0u;
    u64 t_enter = crec_mono_ms();
    for (;;) {
        u64 t0 = crec_mono_ms();
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
        u32 sm = crec_read_sysmode(), sid = crec_read_top_sid();
        if (!crec_should_buffer_live(sm, sid) || crec_is_rec_busy(crec_read_rec_status())) break;

        /* RO InfraInput controls (350 ms arming grace so menu-exit S1/MENU press never cancels!) */
        u64 cfg = 0ULL, cache = 0ULL; u32 n_keys = 0u;
        if (crec_get_infra_tables(d, &cfg, &n_keys, &cache)) {
            if ((t0 - t_enter) >= 350ULL) {
                if (crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_DELETE) ||
                    crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_C2) ||
                    crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_MENU) ||
                    crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_PLAY) ||
                    crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_S1) ||
                    crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_REC)) {
                    break;
                }
            }
            u32 kl = (u32)crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_LEFT);
            u32 kr = (u32)crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_RIGHT);
            u32 ko = (u32)crec_infra_key_held_ro(cfg, n_keys, cache, CREC_PHY_KEY_ENTER);
            if (ko && !prev_ok) { paused ^= 1u; sc->rev_paused = paused; need_dec = 1u; }
            if (kl && !prev_l) { fi = (fi >= step_f) ? (fi - step_f) : 0u; need_dec = 1u; }
            if (kr && !prev_r) { fi = (fi + step_f < total) ? (fi + step_f) : (total - 1u); need_dec = 1u; }
            prev_l = kl; prev_r = kr; prev_ok = ko;
        }

        u32 frame_dt = sc->rev_v_durs_ms[fi];
        if (need_dec) {
            const u8 *jptr = (const u8 *)0; u32 jlen = 0u;
            if (from_sd) {
                u32 vof = sc->rev_v_offs[fi], vsz = sc->rev_v_sizes[fi];
                if (vsz <= CREC_FRAME_MAX_BYTES && crec_sd_seek_abs(d, &rf, vof) &&
                    crec_sd_read_some(d, &rf, sc->rev_jpg, vsz) == vsz) {
                    jptr = sc->rev_jpg; jlen = vsz;
                }
            } else {
                u32 si = sc->snap_order[fi];
                jptr = sc->video_ring[si]; jlen = sc->meta[si].jpeg_len;
            }
            if (jptr && jlen >= 64u) {
                u32 back = (__atomic_load_n(&sc->rev_fb_idx, __ATOMIC_ACQUIRE) ^ 1u) & 1u;
                u32 ow = 0u, oh = 0u;
                if (crec_decode_mjpeg_to_rgba4444(jptr, jlen, sc->rev_fb[back], CREC_REV_FB_PX, &ow, &oh)) {
                    u32 cms = 0u;
                    for (u32 k = 0u; k <= fi; k++) cms += sc->rev_v_durs_ms[k];
                    sc->rev_w = ow; sc->rev_h = oh; sc->rev_frame = fi;
                    sc->rev_cur_ms = cms; sc->rev_paused = paused;
                    __atomic_store_n(&sc->rev_fb_idx, back, __ATOMIC_RELEASE);
                    __atomic_fetch_add(&d->review_frame_seq, 1u, __ATOMIC_ACQ_REL);
                    crec_request_appfw_redraw(d);
                }
            }
            need_dec = 0u;
        }

        if (!paused) {
            fi = (fi + 1u < total) ? (fi + 1u) : 0u;
            need_dec = 1u;
        }
        u64 wait_ms = paused ? 32ULL : (u64)frame_dt;
        u64 el = crec_mono_ms() - t0;
        crec_sleep_ms((el < wait_ms) ? (u32)(wait_ms - el) : 4u);
    }

    crec_sd_close(d, &rf);
    if (d->clear_ticks < 2u) d->clear_ticks = 2u;
    crec_request_appfw_redraw(d);
}

/* =========================================================================
 * Background SCHED_OTHER Rolling Pre-Record Worker
 * ========================================================================= */
CREC_SEC(".text.6worker")
void *crec_worker_main(void *arg) {
    (void)arg;
    volatile struct crec_data *d = DATA();
    __atomic_store_n(&d->worker_state, CREC_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->worker_spawns++;
    d->peer.magic   = CREC_MAGIC;
    d->peer.version = CREC_VERSION;

    u32 pace_idx = 0u;
    u32 pill_div = 0u;
    struct crec_dma_ctx dma;
    crec_dma_init(&dma);

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 mode       = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
        u32 do_save    = __atomic_exchange_n(&d->save_now_req, 0u, __ATOMIC_ACQ_REL);
        u32 do_rev     = __atomic_exchange_n(&d->review_req,   0u, __ATOMIC_ACQ_REL);
        u32 target_f   = crec_target_frames_for_mode(mode);
        d->peer.mode        = mode;
        d->peer.ring_target = target_f;

        if (!crec_mode_is_armed(mode) && !do_save && !do_rev) {
            crec_dma_release(&dma);
            crec_free_scratch(d);
            d->phase             = CREC_PHASE_IDLE;
            d->peer.phase        = CREC_PHASE_IDLE;
            d->pending_rec_flush = 0u;
            d->key_snap_armed    = 0u;
            crec_natv_clear(H.base);
            crec_request_appfw_redraw(d);
            break;
        }

        crec_scratch_t *sc = crec_alloc_scratch(d);
        if (!sc) {
            crec_sleep_ms(200u);
            continue;
        }

        u64 t0 = crec_mono_ms();
        u32 sm = crec_read_sysmode();
        u32 top_sid = crec_read_top_sid();
        u32 rst = crec_read_rec_status();
        int rec_now = crec_is_rec_active(rst);
        int rec_key = crec_should_buffer_live(sm, top_sid) ? crec_read_rec_key_held(d) : 0;
        d->last_sm = sm;
        d->ticks++;

        /* Row 5: Native In-Camera Clip Review Player (newest DCIM/103PREC/PREC_####.MOV or RAM buffer!) */
        if (do_rev) {
            crec_dma_release(&dma);
            crec_run_review_player(d, sc);
            __atomic_store_n(&d->display_row, mode, __ATOMIC_RELEASE);
            if (!crec_mode_is_armed(mode)) {
                crec_free_scratch(d);
                d->phase = CREC_PHASE_IDLE; d->peer.phase = CREC_PHASE_IDLE;
                crec_natv_clear(H.base);
                crec_request_appfw_redraw(d);
                break;
            }
            d->phase = CREC_PHASE_ROLLING; d->peer.phase = CREC_PHASE_ROLLING;
            crec_request_appfw_redraw(d);
            continue;
        }

        /* Row 4: Save Pre-Roll Now (instant manual dump of live rolling buffer!) */
        if (do_save) {
            crec_dma_release(&dma);
            if (sc->ring_count == 0u) {
                d->err = CREC_ERR_EMPTY_RING;
                static const char s_empty[] = "PRE-REC * NO BUFFER YET";
                crec_emit_toast(d, s_empty, UX_PRIO_INFO, UX_ACCENT_SLATE, 1600u);
            } else {
                crec_smpte_tc_t cur_tc;
                crec_read_sony_tc(&cur_tc);
                u32 want = (target_f > 0u) ? target_f : CREC_FRAMES_5S;
                if (crec_ring_snapshot(sc, want, &cur_tc, 0u) > 0u) {
                    (void)crec_flush_snapshot_mov(d, sc, 1);
                }
            }
            __atomic_store_n(&d->display_row, mode, __ATOMIC_RELEASE);
            if (!crec_mode_is_armed(mode)) {
                crec_free_scratch(d);
                crec_natv_clear(H.base);
                crec_request_appfw_redraw(d);
                break;
            }
            d->phase      = CREC_PHASE_ROLLING;
            d->peer.phase = CREC_PHASE_ROLLING;
            crec_request_appfw_redraw(d);
            continue;
        }

        /* Key-edge pre-snapshot (< 5 us) so TC & last frame freeze at exact REC button press */
        if (!d->pending_rec_flush && !d->key_snap_armed &&
            rec_key && d->prev_rec_key == 0u && sc->ring_count > 0u) {
            crec_smpte_tc_t end_tc;
            crec_read_sony_tc(&end_tc);
            if (crec_ring_snapshot(sc, target_f, &end_tc, 0u) > 0u) {
                d->key_snap_armed = 1u;
                d->key_snap_ts_ms = t0;
            }
        }
        d->prev_rec_key = (u32)rec_key;

        /* Movie REC rising edge: lock in snapshot and yield DMA + SD to Sony 4K REC! */
        if (rec_now && d->prev_rec_active == 0u && !d->pending_rec_flush) {
            crec_dma_release(&dma);
            int have_snap = 0;
            if (d->key_snap_armed && sc->snap_count > 0u && (t0 - d->key_snap_ts_ms) <= 1500ULL) {
                have_snap = 1;
            } else if (sc->ring_count > 0u) {
                crec_smpte_tc_t end_tc;
                crec_read_sony_tc(&end_tc);
                have_snap = (crec_ring_snapshot(sc, target_f, &end_tc, 0u) > 0u) ? 1 : 0;
            }
            d->key_snap_armed = 0u;
            if (have_snap) {
                d->pending_rec_flush = 1u;
                d->rec_triggers++;
                d->peer.rec_triggers = d->rec_triggers;
                d->phase      = CREC_PHASE_REC_YIELD;
                d->peer.phase = CREC_PHASE_REC_YIELD;
                crec_request_appfw_redraw(d);
            }
        }
        d->prev_rec_active = (u32)rec_now;

        /* Expire unconfirmed key-only pre-snapshot after 1200 ms */
        if (d->key_snap_armed && !rec_now && (t0 - d->key_snap_ts_ms) > 1200ULL) {
            d->key_snap_armed = 0u;
        }

        /* Yield 100% DMA & SD bandwidth while Sony's primary Movie REC is active/closing */
        if (d->pending_rec_flush) {
            crec_dma_release(&dma);
            if (crec_is_rec_busy(rst)) {
                d->phase      = CREC_PHASE_REC_YIELD;
                d->peer.phase = CREC_PHASE_REC_YIELD;
                crec_sleep_ms(40u);
                continue;
            }
            /* REC finished cleanly -> flush pre-roll .MOV atomically to DCIM/103PREC/! */
            (void)crec_flush_snapshot_mov(d, sc, 1);
            d->pending_rec_flush = 0u;
            crec_ring_reset(sc);
            d->ring_count      = 0u;
            d->peer.ring_count = 0u;
            d->phase           = CREC_PHASE_ROLLING;
            d->peer.phase      = CREC_PHASE_ROLLING;
            crec_request_appfw_redraw(d);
            continue;
        }

        if (crec_is_rec_busy(rst)) {
            crec_dma_release(&dma);
            d->phase      = CREC_PHASE_REC_YIELD;
            d->peer.phase = CREC_PHASE_REC_YIELD;
            crec_sleep_ms(40u);
            continue;
        }

        /* Active rolling capture strictly in Stills/Movie LiveView (releases DMA immediately in Menus/Playback!) */
        if (crec_should_buffer_live(sm, top_sid)) {
            d->phase      = CREC_PHASE_ROLLING;
            d->peer.phase = CREC_PHASE_ROLLING;

            u32 lv_w = 0u, lv_h = 0u;
            if (crec_grab_liveview_ro(d, sc, &dma, &lv_w, &lv_h)) {
                u32 aud_live = crec_poll_btab_audio_ro(sc, &dma);
                if (aud_live) {
                    d->audio_live      = 1u;
                    d->peer.audio_live = 1u;
                }
                if (crec_ring_push_frame(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                         lv_w, lv_h, CREC_JPEG_QUALITY_STD,
                                         (const crec_i16 *)0, CREC_AUDIO_SPF_24P, 0u, t0) > 0u) {
                    d->frames_encoded++;
                    d->last_width       = lv_w;
                    d->last_height      = lv_h;
                    d->ring_count       = sc->ring_count;
                    d->peer.ring_count  = sc->ring_count;
                    d->peer.last_width  = lv_w;
                    d->peer.last_height = lv_h;
                }
            }

            (void)crec_ops_attach(d);
            pill_div++;
            if (pill_div == 1u || sc->ring_count == target_f || (pill_div & 15u) == 0u) {
                crec_request_appfw_redraw(d);
            }
        } else {
            crec_dma_release(&dma);
            d->phase      = CREC_PHASE_IDLE;
            d->peer.phase = CREC_PHASE_IDLE;
        }
        d->peer.err = d->err;

        /* Rational 24.000 fps pacing (42, 42, 41 ms = 125 ms / 3 frames) */
        u32 target_ms = (pace_idx == 2u) ? 41u : 42u;
        pace_idx = (pace_idx == 2u) ? 0u : (pace_idx + 1u);
        u64 elapsed = crec_mono_ms() - t0;
        u32 sleep_ms = (elapsed < (u64)target_ms) ? (u32)((u64)target_ms - elapsed) : 2u;
        crec_sleep_ms(sleep_ms);
    }

    crec_dma_release(&dma);
    crec_free_scratch(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        !crec_mode_is_armed(__atomic_load_n(&d->mode, __ATOMIC_ACQUIRE))) {
        crec_natv_clear(H.base);
        if (d->was_drawn) {
            if (d->clear_ticks < 2u) d->clear_ticks = 2u;
            crec_request_appfw_redraw(d);
            for (u32 w = 0u; w < 25u; w++) {
                if (__atomic_load_n(&d->clear_ticks, __ATOMIC_ACQUIRE) == 0u) break;
                crec_sleep_ms(2u);
            }
        }
        crec_ops_detach(d);
        crec_request_appfw_redraw(d);
    }
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, CREC_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

__attribute__((noinline))
static int crec_spawn_worker(void) {
    if (!crec_camera_ready()) return 0;
    static const char s_pt[] =
        "pthread_attr_init\0" "pthread_attr_setdetachstate\0"
        "pthread_attr_setstacksize\0" "pthread_attr_destroy\0"
        "pthread_create\0" "pthread_detach\0";
    pt_attr_init_t    p_ai = (pt_attr_init_t   )crec_safe_dlsym(crec_zstr_nth(s_pt, 0u));
    pt_attr_setint_t  p_ad = (pt_attr_setint_t )crec_safe_dlsym(crec_zstr_nth(s_pt, 1u));
    pt_attr_setint_t  p_as = (pt_attr_setint_t )crec_safe_dlsym(crec_zstr_nth(s_pt, 2u));
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)crec_safe_dlsym(crec_zstr_nth(s_pt, 3u));
    pt_create_t       p_pc = (pt_create_t      )crec_safe_dlsym(crec_zstr_nth(s_pt, 4u));
    pt_detach_tid_t   p_pd = (pt_detach_tid_t  )crec_safe_dlsym(crec_zstr_nth(s_pt, 5u));
    if (!p_pc) return 0;

    u64 tid = 0ULL, attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        crec_zero(attr_buf, (u32)sizeof(attr_buf));
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1);
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, crec_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (const void *)0, crec_worker_main, (void *)0);
        if (rc == 0 && p_pd && tid) (void)p_pd(tid);
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 crec_label_make(volatile struct crec_data *d) {
    static const char s_pm[] = "/proc/self/mem";
    u64 lb = crec_ensure_libobj(d);
    if (!lb) return 2u;
    if (!crec_prologue_ok(lb, LIBOBJ_INST,   G_OBJ_INST,   7u) ||
        !crec_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < CREC_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + CREC_LABELS[i].va_a);
        u32 cb = *(const volatile u32 *)(H.base + CREC_LABELS[i].va_b);
        if ((ca != CREC_LABELS[i].exp_a && (ca >> 24u) != 1u) ||
            (cb != CREC_LABELS[i].exp_b && (cb >> 24u) != 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[CREC_NLABELS];
    for (u32 i = 0u; i < CREC_NLABELS; i++) {
        int id = mk((void *)table, CREC_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = crec_sc(CREC_NR_OPENAT, CREC_AT_FDCWD, (long)s_pm, CREC_O_RDWR, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < CREC_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (crec_sc(CREC_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + CREC_LABELS[i].va_a), 0L, 0L) != 4 ||
            crec_sc(CREC_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + CREC_LABELS[i].va_b), 0L, 0L) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)crec_sc(CREC_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static u64  crec_appfw_base(void) { return H.base; }
static void crec_redraw_safe(volatile struct crec_data *d) { crec_request_appfw_redraw(d); }
static int  crec_ops_attach_safe(volatile struct crec_data *d) { return crec_ops_attach(d); }
static void crec_ops_detach_safe(volatile struct crec_data *d) { crec_ops_detach(d); }
#else
/* Host unit-test stubs for callback & native PRE HUD lifecycle verification */
extern struct crec_data g_crec_host_data;
#define DATA() ((volatile struct crec_data *)&g_crec_host_data)
static u32  crec_label_make(volatile struct crec_data *d) { (void)d; return 1u; }
static void crec_emit_toast(volatile struct crec_data *d, const char *m, u32 p, u32 a, u32 dur) {
    (void)d;
    (void)ux_post_toast(0ULL, CREC_UX_SRC_ID, p, a, dur, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, m);
}
static int  crec_spawn_worker(void) { return 1; }
static void crec_sleep_ms(u32 ms) { (void)ms; }
static void crec_free_scratch(volatile struct crec_data *d) {
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
    d->peer.mmap_live  = 0u;
    d->ring_count      = 0u;
    d->peer.ring_count = 0u;
}
static u64  crec_appfw_base(void) { return 0ULL; }
static void crec_redraw_safe(volatile struct crec_data *d) { (void)d; }
static int  crec_ops_attach_safe(volatile struct crec_data *d) { __atomic_store_n(&d->ops_hooked, 1u, __ATOMIC_RELEASE); return 1; }
static void crec_ops_detach_safe(volatile struct crec_data *d) { __atomic_store_n(&d->ops_hooked, 0u, __ATOMIC_RELEASE); }
#endif /* !HOST_TEST */

/* =========================================================================
 * Standard Ver. 2.01 Menu Callbacks + Graceful L38 Put-Back Cleanup Hook
 * ========================================================================= */
CREC_SEC(".text.1avail")
u32 crec_avail(void) {
    volatile struct crec_data *d = DATA();
    if (d->label != 1u) d->label = crec_label_make(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE crec_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..5). */
CREC_SEC(".text.2get")
u32 crec_get(void) {
    volatile struct crec_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= CREC_NROWS) return st - 1u;
    u32 r = __atomic_load_n(&d->display_row, __ATOMIC_ACQUIRE);
    return (r < CREC_NROWS) ? r : 0u;
}

CREC_SEC(".text.3set")
u32 crec_set(u32 raw_val) {
    volatile struct crec_data *d = DATA();
    if (!d) return 1u;
    if (raw_val < CREC_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

CREC_SEC(".text.4commit")
u32 crec_commit(u32 alias) {
    volatile struct crec_data *d = DATA();
    if (!d) return 0u;
    if (d->label != 1u) d->label = crec_label_make(d);
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = CREC_NROWS;
    for (u32 i = 0u; i < CREC_NROWS; i++) {
        if (CREC_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= CREC_NROWS && st >= 1u && st <= CREC_NROWS) idx = st - 1u;
    if (idx >= CREC_NROWS) return 0u;

    d->commits++;
    d->last = CREC_ALIASES[idx];
    __atomic_store_n(&d->display_row, idx, __ATOMIC_RELEASE);

    if (idx == CREC_ROW_OFF) {
        __atomic_store_n(&d->mode, CREC_ROW_OFF, __ATOMIC_RELEASE);
        d->peer.mode  = CREC_ROW_OFF;
        d->phase      = CREC_PHASE_IDLE;
        d->peer.phase = CREC_PHASE_IDLE;
        if (d->was_drawn && d->clear_ticks < 2u) d->clear_ticks = 2u;
        crec_natv_clear(crec_appfw_base());
        crec_redraw_safe(d);
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == CREC_WORKER_STOPPED && !d->was_drawn) {
            crec_ops_detach_safe(d);
        }
        static const char s_off[] = "PRE-REC * OFF";
        crec_emit_toast(d, s_off, UX_PRIO_ACTION, UX_ACCENT_SLATE, 1800u);
    } else if (idx == CREC_ROW_SAVE_NOW) {
        __atomic_store_n(&d->save_now_req, 1u, __ATOMIC_RELEASE);
    } else if (idx == CREC_ROW_REVIEW) {
        __atomic_store_n(&d->review_req, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&d->selftest_req, 1u, __ATOMIC_RELEASE);
        (void)crec_ops_attach_safe(d);
        crec_natv_clear(crec_appfw_base());
        static const char s_rev[] = "PRE-REC REVIEW * EXIT MENU TO WATCH";
        crec_emit_toast(d, s_rev, UX_PRIO_ACTION, UX_ACCENT_TEAL, CREC_TOAST_MS);
    } else {
        __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
        d->peer.mode        = idx;
        d->peer.ring_target = crec_target_frames_for_mode(idx);
        d->phase            = CREC_PHASE_ROLLING;
        d->peer.phase       = CREC_PHASE_ROLLING;
        (void)crec_ops_attach_safe(d);
        crec_natv_clear(crec_appfw_base());
        crec_redraw_safe(d);
        static const char s_arm_pool[] =
            "PRE-REC ARMED * 3S ROLLING\0"
            "PRE-REC ARMED * 5S ROLLING\0"
            "PRE-REC ARMED * 10S ROLLING\0";
        crec_emit_toast(d, crec_zstr_nth(s_arm_pool, idx - 1u), UX_PRIO_ACTION, UX_ACCENT_TEAL, CREC_TOAST_MS);
    }

    if (idx != CREC_ROW_OFF) {
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
        u32 ws = CREC_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &ws, CREC_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (!crec_spawn_worker()) {
                __atomic_store_n(&d->worker_state, CREC_WORKER_STOPPED, __ATOMIC_RELEASE);
            }
        }
    }
    return 1u;
}

CREC_SEC(".text.5cond")
u32 crec_cond(void) {
    volatile struct crec_data *d = DATA();
    if (d->label != 1u) d->label = crec_label_make(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

CREC_SEC(".text.7putback")
u32 crec_putback(void) {
    volatile struct crec_data *d = DATA();
    if (!d) return 0u;
    __atomic_store_n(&d->mode, CREC_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->display_row, CREC_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 30u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == CREC_WORKER_STOPPED) break;
        crec_sleep_ms(10u);
    }
    crec_free_scratch(d);
    if (d->was_drawn) {
        if (d->clear_ticks < 2u) d->clear_ticks = 2u;
        crec_redraw_safe(d);
    }
    crec_ops_detach_safe(d);
    crec_natv_clear(crec_appfw_base());
    crec_redraw_safe(d);
    return 0u;
}
