/*
 * apple_live_photo_block.c -- Wave 37 Module 1: Full-Frame Apple Live Photo (`DCIM/100LIVE_`)
 *                             Level 36/37/38 Freestanding PIC Block (`apple_live_photo_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Live-Leaf Leaks, 0 Collisions):
 *   - Donor Leaf : 0x05AD08B0 (didx=0x0024, grp=34, sid=0x0515, en9=0->1, nrows=6 exact,
 *                  rows 0x05A9BAB0..0x05A9BEFF, aliases 143..148, 0 peer collisions!)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP footprint (100% Wake-Heal compatible!)
 *   - DMA Safety : 100% Read-Only LiveView PRC L1 DMA (dir == 0 hard invariant!),
 *                  ephemeral DMM freed every tick, cooperative `scope_dmm_yield.h` yield!
 *   - Memory     : Bounded <= 3.6 MiB lazy anon mmap scratch (`mmap_live == 0` when Off/L38!)
 *   - SD I/O     : Strict 0-NAND Ver. 2.01 `libInfraFsys.so` `/dev/mmca`/`/dev/mmcb` ONLY,
 *                  cross-checked with `Fsys_GetMountDrives()`, fail closed if `drv == 0`,
 *                  `APPFW_DLSYM_GOT` 0x05BC1C10 guard, 0xC30 ctx off stack, basename-only
 *                  `Fsys_Rename`, <= 3 simultaneous FDs hard cap, 0 ms Playback preemption!
 *   - ISA Safety : 0 R_AARCH64_ABS64/RELATIVE, 0 Section 1B internal ASCII ptrs,
 *                  0 ADRP, 0 ARMv8.1 LSE, 0 FP-arith, 0 NVRAM, 0 NAND, lock-free `alp_get()`!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "apple_live_photo_core.h"

typedef alp_u8  u8;
typedef alp_u16 u16;
typedef alp_u32 u32;
typedef alp_i32 i32;
typedef alp_u64 u64;
typedef alp_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct alp_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "apple_live_photo_pool.h"
#else
#ifndef ALP_NLABELS
#define ALP_NLABELS 7u
#define ALP_LEAF_SID 0x06EAu
static const u32 ALP_ALIASES[ALP_NROWS] = { 1502u, 1503u, 1504u, 1505u, 1506u, 1507u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define ALP_WORKER_STOPPED     0u
#define ALP_WORKER_STARTING    1u
#define ALP_WORKER_RUNNING     2u

/* Verified Ver. 2.01 cpapp-b.bin Read-Only PRC L1 descriptors (100% dir == 0!) */
#define ALP_CP_PRC_ADAM_BASE   0x01211c80u
#define ALP_CP_PRC_ADAM_OFF    0x10u
#define ALP_CP_PRC_ADAM_LEN    0x200u
#define ALP_CP_PRC_LC_BASE     0x0169d840u
#define ALP_CP_PRC_LC_OFF      0x28u
#define ALP_CP_PRC_LC_LEN      0xC0u
#define ALP_PRC_LEVEL_BYTES    0x10u
#define ALP_PRC_SLOT_BYTES     0x68u
#define ALP_PRC_ADAM_RING_OFF  0x20u
#define ALP_PRC_ADAM_WIDX_OFF  0x1c0u
#define ALP_PRC_ADAM_SPAN      0x1d0u
#define ALP_DMM_FAST_SIZE      32768u
#define ALP_DMM_SAFE_SIZE      4096u
#define ALP_RAM_LO             0x400000000ULL
#define ALP_RAM_HI             0x500000000ULL
#define ALP_O_SYNC             0x101000L /* Linux AArch64 O_SYNC */
#define ALP_PROT_READ          1L
#define ALP_MAP_SHARED         1L

/* Ver. 2.01 Fsys flags (verified against libInfraFsys.so) */
#define ALP_FSYS_ATTR_ALL      0x80u
#define ALP_FSYS_O_RDONLY      0x01u
#define ALP_FSYS_O_WR_NEW      0x0Eu /* WRITE | CREATE | TRUNC */
#define ALP_FSYS_CHUNK_MAX     262144u

/* Linux AArch64 syscalls */
#define ALP_AT_FDCWD           (-100L)
#define ALP_O_RDONLY           0L
#define ALP_O_RDWR             2L
#define ALP_O_WR_NEW           (1L | 0x40L | 0x200L) /* WRONLY|CREAT|TRUNC */
#define ALP_O_DIRECTORY        0x4000L /* AArch64 Linux O_DIRECTORY! */
#define ALP_NR_MKDIRAT         34L
#define ALP_NR_UNLINKAT        35L
#define ALP_NR_OPENAT          56L
#define ALP_NR_CLOSE           57L
#define ALP_NR_GETDENTS64      61L
#define ALP_NR_LSEEK           62L
#define ALP_NR_READ            63L
#define ALP_NR_WRITE           64L
#define ALP_NR_PREAD64         67L
#define ALP_NR_PWRITE64        68L
#define ALP_NR_FSYNC           82L
#define ALP_NR_NANOSLEEP       101L
#define ALP_NR_CLOCK_GETTIME   113L
#define ALP_NR_MUNMAP          215L
#define ALP_NR_MMAP            222L
#define ALP_NR_RENAMEAT        38L
#define ALP_NR_GETRANDOM       278L

#define ALP_SCRATCH_MMAP_BYTES (((u64)sizeof(alp_scratch_t) + 4095ULL) & ~4095ULL)
#define ALP_PEER_TELEM_OFF     0x0200u

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct alp_hdr {
    u32 magic, version; /* +0x00, +0x04 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: alp_worker_main */
    u32 e_putback;      /* +0x34: alp_putback (invoked by reclaim_pb_loader L38!) */
    u32 peer_magic;     /* +0x38: 'ALVP' */
    u32 peer_data_off;  /* +0x3c: ALP_PEER_TELEM_OFF (0x0200) */
};
_Static_assert(sizeof(struct alp_hdr) == 0x40u, "alp_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct alp_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct alp_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct alp_data {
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
    u32 mode;            /* dw[9]  +0x24 */
    u32 phase;           /* dw[10] +0x28 */
    u32 mmap_live;       /* dw[11] +0x2c */
    u32 ring_count;      /* dw[12] +0x30 */
    u32 saved_seq;       /* dw[13] +0x34 */
    u32 saved_count;     /* dw[14] +0x38 */
    u32 playback_yields; /* dw[15] +0x3c */
    u32 open_fds;        /* dw[16] +0x40 */
    u32 peak_open_fds;   /* dw[17] +0x44 */
    u32 preview_active;  /* dw[18] +0x48 */
    u32 preview_runs;    /* dw[19] +0x4c */

    /* Extended volatile runtime state */
    u32 fsys_inited;
    u32 fsys_avail;
    u32 fsys_drv;
    u32 play_req;
    u32 selftest_req;
    u32 prev_still_stat;
    u32 prev_rec_key;
    u32 post_rem;
    u32 post_taken;
    u32 frames_encoded;
    u32 dma_reads;
    u32 dma_errors;
    u32 worker_spawns;
    u32 worker_exits;
    u32 redraw_calls;
    u32 ticks;
    u32 last_sm;
    u32 last_still_idx;
    u32 display_row;
    u32 post_wait_ticks;
    u64 scratch_ptr;
    u64 libobj_base;
    u64 libsencore_base;
    u64 rng_state;
    void *fsys_fn[14]; /* 0:Mount 1:Drv 2:FF 3:FN 4:Open 5:Close 6:Read 7:Write 8:Seek 9:Flush 10:FlushVol 11:Mkdir 12:Rename 13:Remove */
    u64 rec[2u * ALP_NLABELS];
    u8  pad_to_peer[ALP_PEER_TELEM_OFF - (0x50u + 20u * 4u + 4u * 8u + 14u * 8u + 14u * 8u)];
    alp_peer_telem_t peer; /* +0x0200 exact! */
    char dcim_root_buf[32];
    char live_dir_buf[48];
    char latest_dir_buf[32];
    char latest_jpg_name[32];
    char latest_jpg_path[112];
    char last_uuid[40];
};
_Static_assert(__builtin_offsetof(struct alp_data, peer) == ALP_PEER_TELEM_OFF, "alp_data.peer @ +0x0200");
_Static_assert(sizeof(struct alp_data) <= 4096u, "alp_data fits in 4 KB page");

struct alp_sd_file {
    void *fh;
    int   fd;
    u8    is_fsys;
    u8    is_open;
};

struct alp_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

/* alp_prc_desc_t is defined in apple_live_photo_core.h */

#if !defined(HOST_TEST) && !defined(__APPLE__)
#define ALP_SEC(s) __attribute__((section(s), noinline, used))
#else
#define ALP_SEC(s) __attribute__((noinline))
#endif

void *alp_worker_main(void *arg);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct alp_hdr H = {
    ALP_MAGIC, ALP_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, ALP_NROWS, 0u, 0u,
    ALP_MAGIC, ALP_PEER_TELEM_OFF
};

#define DATA()           ((volatile struct alp_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))

static inline i64 alp_sc(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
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

static void alp_sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)alp_sc(ALP_NR_NANOSLEEP, (long)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u64 alp_mono_ms(void) {
    struct { long sec; long nsec; } tm;
    tm.sec = 0L; tm.nsec = 0L;
    if (alp_sc(ALP_NR_CLOCK_GETTIME, 1L, (long)&tm, 0L, 0L, 0L, 0L) != 0) return 0ULL;
    return (u64)tm.sec * 1000ULL + (u64)(tm.nsec / 1000000L);
}

static int alp_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

/* Guarded dlsym: checks BOTH APPFW_DLSYM prologue AND APPFW_DLSYM_GOT (0x05BC1C10) >= 0x10000! */
__attribute__((noinline))
static void *alp_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!alp_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static int alp_camera_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!alp_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    return 1;
}

static u32 alp_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!alp_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static u32 alp_read_u8_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!alp_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return (u32)(*(const volatile u8 *)(H.base + ram_off));
}

static u32 alp_read_sysmode(void) {
    return alp_read_u32_getter(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 2u);
}

static u32 alp_read_still_stat(void) {
    return alp_read_u8_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u);
}

static u32 alp_read_still_writing(void) {
    return alp_read_u32_getter(APPFW_GETTER_STILL_WR_S1, G_STILL_WR_S1, APPFW_STILL_WR_S1_OFF, 0u);
}

static int alp_should_preempt_save(volatile struct alp_data *d) {
    if (d->shutdown) return 1;
    if (alp_read_sysmode() == 4u) {
        d->playback_yields++;
        d->err = ALP_ERR_PREEMPT_PLAY;
        return 1;
    }
    return 0;
}

__attribute__((noinline))
static void alp_request_appfw_redraw(volatile struct alp_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!alp_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            d->redraw_calls++;
            return;
        }
    }
}

static void alp_emit_toast(volatile struct alp_data *d, const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL && msg && msg[0]) {
        (void)ux_post_toast(H.base, UX_SRC_LIVE_PHOTO, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
        alp_request_appfw_redraw(d);
    }
}

static int alp_parse_hex(const char **pp, u64 *out) {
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

static int alp_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = alp_strlen(suf);
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static u64 alp_find_so_base(const char *suffix) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = alp_sc(ALP_NR_OPENAT, ALP_AT_FDCWD, (long)s_maps, ALP_O_RDONLY, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        i64 r = alp_sc(ALP_NR_READ, (long)fd, (long)rbuf, (long)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && alp_ends_with(line, ln, suffix)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (alp_parse_hex(&p, &a) && *p++ == '-' && alp_parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, alp_parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    (void)alp_sc(ALP_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u64 alp_ensure_libobj(volatile struct alp_data *d) {
    if (d->libobj_base >= 0x10000ULL) return d->libobj_base;
    static const char s_lo[] = "/libObj.so";
    u64 b = alp_find_so_base(s_lo);
    if (b >= 0x10000ULL) d->libobj_base = b;
    return b;
}

static u64 alp_ensure_libsencore(volatile struct alp_data *d) {
    if (d->libsencore_base >= 0x10000ULL) return d->libsencore_base;
    static const char s_sc[] = "/libsencore.so";
    u64 b = alp_find_so_base(s_sc);
    if (b >= 0x10000ULL) d->libsencore_base = b;
    return b;
}

/* Lazy bounded anon mmap scratch (<= 4 MiB; freed to 0 when Off/L38!) */
__attribute__((noinline))
static alp_scratch_t *alp_alloc_scratch(volatile struct alp_data *d) {
    if (d->scratch_ptr >= 0x10000ULL) return (alp_scratch_t *)d->scratch_ptr;
    i64 p = alp_sc(ALP_NR_MMAP, 0L, (long)ALP_SCRATCH_MMAP_BYTES,
                   3L /* PROT_READ|PROT_WRITE */, 0x22L /* MAP_PRIVATE|MAP_ANON */, -1L, 0L);
    if ((p & 0xFFFL) != 0L || (u64)p >= 0xFFFFFFFFFFFFF000ULL || (u64)p < 0x10000ULL) {
        d->err = ALP_ERR_MMAP;
        return (alp_scratch_t *)0;
    }
    d->scratch_ptr = (u64)p;
    __atomic_store_n(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    alp_scratch_t *sc = (alp_scratch_t *)(u64)p;
    alp_ring_reset(sc);
    return sc;
}

__attribute__((noinline))
static void alp_free_scratch(volatile struct alp_data *d) {
    u64 p = __atomic_exchange_n(&d->scratch_ptr, 0ULL, __ATOMIC_ACQ_REL);
    if (p >= 0x10000ULL) {
        (void)alp_sc(ALP_NR_MUNMAP, (long)p, (long)ALP_SCRATCH_MMAP_BYTES, 0L, 0L, 0L, 0L);
    }
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
    d->ring_count = 0u;
}

/* RFC-4122 v4 entropy via Linux SYS_getrandom(278) + monotonic SplitMix64 */
static void alp_gen_uuid(volatile struct alp_data *d, char out37[37]) {
    u8 ent[16];
    alp_zero(ent, 16u);
    i64 r = alp_sc(ALP_NR_GETRANDOM, (long)ent, 16L, 1L /* GRND_NONBLOCK */, 0L, 0L, 0L);
    if (r != 16) {
        u64 st = d->rng_state ^ alp_mono_ms() ^ ((u64)d->saved_seq << 32u) ^ ((u64)d->ticks << 16u) ^ 0xA7C2201ULL;
        u64 lo = alp_splitmix64(&st);
        u64 hi = alp_splitmix64(&st);
        d->rng_state = st;
        for (u32 i = 0u; i < 8u; i++) {
            ent[i]      = (u8)((lo >> (i * 8u)) & 0xFFu);
            ent[i + 8u] = (u8)((hi >> (i * 8u)) & 0xFFu);
        }
    }
    alp_format_uuid_v4(ent, out37);
}

/* =========================================================================
 * Strict 0-NAND Ver. 2.01 libInfraFsys.so SD Layer (Fsys_* ONLY on camera!)
 * ========================================================================= */
__attribute__((noinline))
static void alp_fsys_init(volatile struct alp_data *d) {
    if (d->fsys_inited) return;
    static const char syms_z[] =
        "Fsys_GetMountDrives\0" "Fsys_GetDriveLetter\0" "Fsys_FindFirst\0"
        "Fsys_FindNext\0"       "Fsys_Open\0"           "Fsys_Close\0"
        "Fsys_Read\0"           "Fsys_Write\0"          "Fsys_Seek\0"
        "Fsys_Flush\0"          "Fsys_FlushVolume\0"    "Fsys_Mkdir\0"
        "Fsys_Rename\0"         "Fsys_Remove\0";
    static const u32 plt_offs[14] = {
        0u, 0x0165d660u, 0x0165d610u, 0x0165f550u,
        0x0165e3f0u, 0x0165fa20u, 0x0165dcc0u, 0x0165db20u,
        0x0165e460u, 0u, 0u, 0x0165e080u, 0x0165f880u, 0x0165da00u
    };
    for (u32 i = 0u; i < 14u; i++) {
        d->fsys_fn[i] = alp_safe_dlsym(alp_zstr_nth(syms_z, i));
    }
    if (H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        for (u32 i = 1u; i < 14u; i++) {
            if (!d->fsys_fn[i] && plt_offs[i] != 0u &&
                *(const volatile u32 *)(H.base + (u64)plt_offs[i] + 12ULL) == 0xD61F0220u) {
                d->fsys_fn[i] = (void *)(H.base + (u64)plt_offs[i]);
            }
        }
    }
    d->fsys_avail = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                     d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[6] && d->fsys_fn[7] &&
                     d->fsys_fn[8] && d->fsys_fn[12]) ? 1u : 0u;
    d->fsys_inited = 1u;
}

__attribute__((noinline))
static const char *alp_find_dcim_root(volatile struct alp_data *d) {
    alp_fsys_init(d);
    if (d->fsys_avail) {
        int have_mask = (d->fsys_fn[0] != (void *)0) ? 1 : 0;
        u32 mask = have_mask ? ((u32 (*)(void))d->fsys_fn[0])() : 0u;
        int (*gdl)(const char *) = (int (*)(const char *))d->fsys_fn[1];
        char drv = alp_fsys_probe_removable(gdl, mask, have_mask);
        if (drv == 0 && H.base >= 0x10000ULL && *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
            int slot_chk = (have_mask && mask != 0u) ? 1 : 0;
            for (u32 s = 0u; s < 3u; ++s) {
                const volatile u8 *sl = (const volatile u8 *)(H.base + 0x07E5D0F8ULL + (u64)s * 0x70ULL);
                char sdev[22];
                for (u32 j = 0u; j < 21u; ++j) sdev[j] = (char)sl[0x04u + j];
                sdev[21] = '\0';
                if (sdev[0] == '/' && sdev[1] == 'd' && sdev[5] == 'n' && sdev[6] == 'f') continue;
                u32 mtype = *(const volatile u32 *)(sl + 0x1cu);
                if (mtype != 3u && mtype != 9u && !alp_fsys_is_removable_dev(sdev)) continue;
                char sdrv = alp_fsys_validate_one((int)sl[0x19u], mask, slot_chk);
                if (sdrv != 0) { drv = sdrv; break; }
            }
        }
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
        i64 fd = alp_sc(ALP_NR_OPENAT, ALP_AT_FDCWD, (long)cands[i], ALP_O_RDONLY | ALP_O_DIRECTORY, 0L, 0L, 0L);
        if (fd >= 0) {
            (void)alp_sc(ALP_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
            alp_copy((void *)d->dcim_root_buf, cands[i], alp_strlen(cands[i]) + 1u);
            return (const char *)d->dcim_root_buf;
        }
    }
    return (const char *)0;
}

static int alp_sd_open_ro(volatile struct alp_data *d, const char *path, struct alp_sd_file *out) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= ALP_MAX_OPEN_FDS) { d->err = ALP_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, ALP_FSYS_O_RDONLY) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = alp_sc(ALP_NR_OPENAT, ALP_AT_FDCWD, (long)path, ALP_O_RDONLY, 0L, 0L, 0L);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

static int alp_sd_open_wr_new(volatile struct alp_data *d, const char *path, struct alp_sd_file *out) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= ALP_MAX_OPEN_FDS) { d->err = ALP_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, ALP_FSYS_O_WR_NEW) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = alp_sc(ALP_NR_OPENAT, ALP_AT_FDCWD, (long)path, ALP_O_WR_NEW, 0644L, 0L, 0L);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

static void alp_sd_close(volatile struct alp_data *d, struct alp_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) (void)((int (*)(void *))d->fsys_fn[5])(f->fh);
    else            (void)alp_sc(ALP_NR_CLOSE, (long)f->fd, 0L, 0L, 0L, 0L, 0L);
    f->fh = (void *)0; f->fd = -1; f->is_open = 0u;
    if (d->open_fds > 0u) __atomic_sub_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
}

static i64 alp_sd_file_size(volatile struct alp_data *d, struct alp_sd_file *f) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        if (((int (*)(void *, i64, int, u64 *))d->fsys_fn[8])(f->fh, 0, 2, &pos) != 0) return -1;
        return (i64)pos;
    }
    return alp_sc(ALP_NR_LSEEK, (long)f->fd, 0L, 2L, 0L, 0L, 0L);
}

static i64 alp_sd_pread(volatile struct alp_data *d, struct alp_sd_file *f, void *buf, u32 len, u64 off) {
    u8 *p = (u8 *)buf;
    if (f->is_fsys) {
        u64 npos = 0ULL;
        if (((int (*)(void *, i64, int, u64 *))d->fsys_fn[8])(f->fh, (i64)off, 0, &npos) != 0) return -1;
        u32 done = 0u;
        while (done < len) {
            u32 rem = len - done;
            int ch = (rem > ALP_FSYS_CHUNK_MAX) ? (int)ALP_FSYS_CHUNK_MAX : (int)rem;
            int r = ((int (*)(void *, void *, int))d->fsys_fn[6])(f->fh, p + done, ch);
            if (r <= 0) break;
            done += (u32)r;
        }
        return (i64)done;
    }
    return alp_sc(ALP_NR_PREAD64, (long)f->fd, (long)p, (long)len, (long)off, 0L, 0L);
}

static int alp_sd_write_exact(volatile struct alp_data *d, struct alp_sd_file *f, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 done = 0u;
    while (done < len) {
        if (alp_should_preempt_save(d)) return 0;
        if (f->is_fsys) {
            u32 rem = len - done;
            int ch = (rem > ALP_FSYS_CHUNK_MAX) ? (int)ALP_FSYS_CHUNK_MAX : (int)rem;
            int w = ((int (*)(void *, const void *, int))d->fsys_fn[7])(f->fh, p + done, ch);
            if (w <= 0) return 0;
            done += (u32)w;
        } else {
            i64 w = alp_sc(ALP_NR_WRITE, (long)f->fd, (long)(p + done), (long)(len - done), 0L, 0L, 0L);
            if (w <= 0) return 0;
            done += (u32)w;
        }
    }
    return 1;
}

static void alp_sd_flush(volatile struct alp_data *d, struct alp_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) { if (d->fsys_fn[9]) (void)((int (*)(void *))d->fsys_fn[9])(f->fh); }
    else            (void)alp_sc(ALP_NR_FSYNC, (long)f->fd, 0L, 0L, 0L, 0L, 0L);
}

static void alp_sd_flush_vol(volatile struct alp_data *d) {
    if (d->fsys_avail && d->fsys_fn[10] && d->fsys_drv != 0u) {
        (void)((int (*)(char))d->fsys_fn[10])((char)d->fsys_drv);
    }
}

static void alp_sd_mkdir(volatile struct alp_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[11]) (void)((int (*)(const char *))d->fsys_fn[11])(path);
    } else {
        (void)alp_sc(ALP_NR_MKDIRAT, ALP_AT_FDCWD, (long)path, 0755L, 0L, 0L, 0L);
    }
}

static void alp_sd_remove(volatile struct alp_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[13]) (void)((int (*)(const char *))d->fsys_fn[13])(path);
    } else {
        (void)alp_sc(ALP_NR_UNLINKAT, ALP_AT_FDCWD, (long)path, 0L, 0L, 0L, 0L);
    }
}

/* CRITICAL Ver. 2.01 contract: Fsys_Rename takes BASENAME ONLY as arg 2! */
static int alp_sd_rename_atomic(volatile struct alp_data *d, const char *tmp_full, const char *dst_full) {
    if (d->fsys_avail) {
        const char *base = alp_fsys_basename_only(dst_full);
        if (!base) return 0;
        return (((int (*)(const char *, const char *))d->fsys_fn[12])(tmp_full, base) == 0) ? 1 : 0;
    }
    return (alp_sc(ALP_NR_RENAMEAT, ALP_AT_FDCWD, (long)tmp_full, ALP_AT_FDCWD, (long)dst_full, 0L, 0L) == 0) ? 1 : 0;
}

typedef void (*alp_dir_cb_t)(volatile struct alp_data *d, const char *name, u8 is_dir, void *ctx);

__attribute__((noinline))
static void alp_sd_foreach_dir(volatile struct alp_data *d, alp_scratch_t *sc,
                               const char *dir_path, alp_dir_cb_t cb, void *ctx) {
    if (!dir_path || !cb || !sc) return;
    if (d->fsys_avail) {
        char pat[112];
        static const char s_star[] = "*";
        alp_join_path(pat, (u32)sizeof(pat), dir_path, s_star);
        u8 *fctx = sc->dir_io.fsys_find_ctx;
        if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, ALP_FSYS_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 4096u; g++) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                if (nm && nm[0] != '\0') cb(d, nm, is_dir, ctx);
                if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
            }
        }
        return;
    }
    i64 fd = alp_sc(ALP_NR_OPENAT, ALP_AT_FDCWD, (long)dir_path, ALP_O_RDONLY | ALP_O_DIRECTORY, 0L, 0L, 0L);
    if (fd < 0) return;
    for (;;) {
        i64 nr = alp_sc(ALP_NR_GETDENTS64, (long)fd, (long)sc->dir_io.dirent_buf, 4096L, 0L, 0L, 0L);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct alp_linux_dirent64 *de = (const struct alp_linux_dirent64 *)(sc->dir_io.dirent_buf + pos);
            if (de->d_reclen == 0u) break;
            cb(d, de->d_name, (de->d_type == 4u) ? 1u : 0u, ctx);
            pos += (i64)de->d_reclen;
        }
    }
    (void)alp_sc(ALP_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
}

static void alp_cb_max_live_seq(volatile struct alp_data *d, const char *name, u8 is_dir, void *ctx) {
    (void)d; (void)is_dir;
    u32 *max_seq = (u32 *)ctx;
    u32 s = alp_parse_live_seq(name);
    if (s > *max_seq) *max_seq = s;
}

static void alp_cb_latest_dcim_dir(volatile struct alp_data *d, const char *name, u8 is_dir, void *ctx) {
    (void)ctx;
    if (!is_dir || !alp_is_dcim_camera_folder(name)) return;
    if (d->latest_dir_buf[0] == '\0' || alp_strcmp_ascii(name, (const char *)d->latest_dir_buf) > 0) {
        alp_copy((void *)d->latest_dir_buf, name, alp_strlen(name) + 1u);
    }
}

static void alp_cb_latest_jpg(volatile struct alp_data *d, const char *name, u8 is_dir, void *ctx) {
    (void)ctx;
    if (is_dir || !alp_is_upper_ascii_jpg(name)) return;
    if (alp_strlen(name) >= 31u) return;
    if (d->latest_jpg_name[0] == '\0' || alp_strcmp_ascii(name, (const char *)d->latest_jpg_name) > 0) {
        alp_copy((void *)d->latest_jpg_name, name, alp_strlen(name) + 1u);
    }
}

/* =========================================================================
 * 100% RO LiveView PRC L1 Grabber (dir == 0 HARD INVARIANT, /dev/mem mmap!)
 *   - _Z9dmm_allocjPj returns a 64-bit LPDDR4 physical address (0x400000000..0x500000000)
 *     which MUST be mapped via /dev/mem (O_RDONLY|O_SYNC, PROT_READ, MAP_SHARED)!
 *   - Cooperates cleanly with scope_osd via scope_dmm_yield_acquire()/release().
 *   - Supports ALL 3 Ver. 2.01 RAM banks (Bank 1 Linux DRAM /dev/mem, Bank 2 5G, Bank 3 8G)
 *     and uses true multi-row chunked DMA (rows_per_dma -> ~5 DMAs/frame at 32 KiB)!
 * ========================================================================= */
static int alp_dmm_read_chunk_ro(xfer_t fn_xfer, u64 dmm_phys, const u8 *dmm_buf, u32 dmm_cap,
                                 int devmem_fd, const alp_prc_desc_t *pd,
                                 u64 rel_off, u8 *dst, u32 len) {
    if (!pd || !dst || len == 0u || len > dmm_cap) return 0;
    u64 phys = pd->y_phys + rel_off;
    if (phys < pd->y_phys) return 0;

    if (pd->bank == ALP_BANK_CP_DRAM_8G || pd->bank == ALP_BANK_CP_DRAM_5G) {
        u64 cp_lim = (pd->bank == ALP_BANK_CP_DRAM_8G) ? 0x80000000ULL : 0xFE000000ULL;
        u64 cp64   = (u64)pd->cp_addr + rel_off;
        u64 a_lo   = cp64 & ~63ULL;
        u64 a_hi   = (cp64 + (u64)len + 63ULL) & ~63ULL;
        u32 n      = (u32)(a_hi - a_lo);
        u32 lead   = (u32)(cp64 - a_lo);
        if (a_hi > cp_lim || n == 0u || n > dmm_cap || !dmm_buf || !dmm_phys) return 0;
        /* HARD INVARIANT: dir == 0 ALWAYS (100% RO, 0% LV DMA writes!) */
        if (fn_xfer(0u /* STRICTLY RO! */, a_lo, dmm_phys, n) != 0u) return 0;
        alp_copy(dst, dmm_buf + lead, len);
        return 1;
    }

    if (pd->bank == ALP_BANK_LINUX_DRAM) {
        if (phys < ALP_RAM_LO || phys + (u64)len > ALP_RAM_HI || devmem_fd < 0) return 0;
        u64 p_lo   = phys & ~0xFFFULL;
        u64 lead   = phys - p_lo;
        u64 maplen = (lead + (u64)len + 0xFFFULL) & ~0xFFFULL;
        i64 m = alp_sc(ALP_NR_MMAP, 0L, (long)maplen, ALP_PROT_READ, ALP_MAP_SHARED,
                       (long)devmem_fd, (long)p_lo);
        if ((m & 0xFFFLL) != 0LL || (u64)m >= 0xFFFFFFFFFFFFF000ULL) return 0;
        alp_copy(dst, (const u8 *)((u64)m + lead), len);
        (void)alp_sc(ALP_NR_MUNMAP, (long)m, (long)maplen, 0L, 0L, 0L, 0L);
        return 1;
    }
    return 0;
}

/* Ephemeral /dev/mem-mapped RO DMM grabber (32 KiB fast / 4 KiB fallback, multi-row chunked!) */
__attribute__((noinline))
static int alp_grab_liveview_ro(volatile struct alp_data *d, alp_scratch_t *sc, u32 *out_h) {
    if (!sc) return 0;
    u64 sc_base = alp_ensure_libsencore(d);
    if (sc_base < 0x10000ULL) return 0;
    if (!alp_prologue_ok(sc_base, LIBSC_ALLOC, G_SC_ALLOC, 4u) ||
        !alp_prologue_ok(sc_base, LIBSC_FREE,  G_SC_FREE,  4u) ||
        !alp_prologue_ok(sc_base, LIBSC_XFER,  G_SC_XFER,  4u)) {
        return 0;
    }
    alloc_t fn_alloc = (alloc_t)(sc_base + LIBSC_ALLOC);
    free_t  fn_free  = (free_t )(sc_base + LIBSC_FREE);
    xfer_t  fn_xfer  = (xfer_t )(sc_base + LIBSC_XFER);

    static const char s_devmem[] = "/dev/mem";
    i64 devmem_fd = alp_sc(ALP_NR_OPENAT, ALP_AT_FDCWD, (long)s_devmem, ALP_O_RDONLY | ALP_O_SYNC, 0L, 0L, 0L);
    if (devmem_fd < 0) return 0;

    int yield_held = scope_dmm_yield_acquire(H.base);

    u32 try_sizes[2] = { ALP_DMM_FAST_SIZE, ALP_DMM_SAFE_SIZE };
    u32 dmm_sz = 0u, hdl = 0u;
    u64 dmm_phys = 0ULL, map_base = 0ULL, map_len = 0ULL;
    const u8 *dmm_buf = (const u8 *)0;

    for (u32 k = 0u; k < 2u; k++) {
        u32 req_sz = try_sizes[k];
        u32 thdl = 0u;
        u64 phys = fn_alloc(req_sz, &thdl);
        if (!phys || thdl == 0u || (phys & 0x3FULL) != 0ULL ||
            phys < ALP_RAM_LO || phys + (u64)req_sz > ALP_RAM_HI) {
            if (phys && thdl != 0u) (void)fn_free(thdl);
            continue;
        }
        u64 lead = phys & 0xFFFULL;
        u64 mlen = (lead + (u64)req_sz + 0xFFFULL) & ~0xFFFULL;
        i64 m = alp_sc(ALP_NR_MMAP, 0L, (long)mlen, ALP_PROT_READ, ALP_MAP_SHARED,
                       (long)devmem_fd, (long)(phys - lead));
        if ((m & 0xFFFLL) != 0LL || (u64)m >= 0xFFFFFFFFFFFFF000ULL) {
            (void)fn_free(thdl);
            continue;
        }
        dmm_sz   = req_sz;
        hdl      = thdl;
        dmm_phys = phys;
        map_base = (u64)m;
        map_len  = mlen;
        dmm_buf  = (const u8 *)(map_base + lead);
        break;
    }

    int ok = 0;
    if (dmm_buf && dmm_phys) {
        int got_desc = 0;
        alp_prc_desc_t desc;
        alp_zero(&desc, (u32)sizeof(desc));

        /* Read ADAM PRC ring descriptor strictly RO (dir == 0, phys dst -> /dev/mem view!) */
        if (fn_xfer(0u /* RO */, ALP_CP_PRC_ADAM_BASE, dmm_phys, ALP_CP_PRC_ADAM_LEN) == 0u) {
            const u8 *raw = dmm_buf + ALP_CP_PRC_ADAM_OFF;
            u32 widx = alp_le32(raw + ALP_PRC_ADAM_WIDX_OFF);
            if (widx < 4u) {
                u32 latest = (widx + 3u) & 3u;
                const u8 *slot = raw + ALP_PRC_ADAM_RING_OFF + latest * ALP_PRC_SLOT_BYTES;
                if (alp_parse_prc_lvl(slot + ALP_PRC_LEVEL_BYTES, &desc) || alp_parse_prc_lvl(slot, &desc)) {
                    got_desc = 1;
                }
            }
        }
        if (!got_desc && fn_xfer(0u /* RO */, ALP_CP_PRC_LC_BASE, dmm_phys, ALP_CP_PRC_LC_LEN) == 0u) {
            const u8 *slot = dmm_buf + ALP_CP_PRC_LC_OFF;
            if (alp_parse_prc_lvl(slot + ALP_PRC_LEVEL_BYTES, &desc) || alp_parse_prc_lvl(slot, &desc)) {
                got_desc = 1;
            }
        }

        if (got_desc && desc.row_stride > 0u && desc.row_stride + 128u <= dmm_sz && desc.valid_h <= ALP_LV_H_MAX) {
            u32 dst_h = (desc.valid_h >= 200u) ? 216u : 184u;
            u32 cw = ALP_LV_W >> 1u;
            /* True multi-row chunked DMA: cap strip to both dmm_sz-128 and sc->io_buf (32 KiB)! */
            u32 strip_cap = (dmm_sz - 128u < ALP_IO_CHUNK_BYTES) ? (dmm_sz - 128u) : ALP_IO_CHUNK_BYTES;
            u32 rows_per_dma = strip_cap / desc.row_stride;
            if (rows_per_dma == 0u) rows_per_dma = 1u;
            ok = 1;
            u32 dst_y = 0u;
            for (u32 cy0 = 0u; cy0 < desc.valid_h && dst_y < dst_h && ok; cy0 += rows_per_dma) {
                u32 n_rows = desc.valid_h - cy0;
                if (n_rows > rows_per_dma) n_rows = rows_per_dma;
                /* Skip chunk if no destination row maps into [cy0, cy0 + n_rows) */
                u32 sy_next = (dst_y * desc.valid_h) / dst_h;
                if (sy_next >= cy0 + n_rows) continue;

                u32 chunk_bytes = n_rows * desc.row_stride;
                u64 rel_off = (u64)cy0 * (u64)desc.row_stride;
                if (!alp_dmm_read_chunk_ro(fn_xfer, dmm_phys, dmm_buf, dmm_sz,
                                           (int)devmem_fd, &desc, rel_off, sc->io_buf, chunk_bytes)) {
                    d->dma_errors++;
                    ok = 0;
                    break;
                }
                while (dst_y < dst_h) {
                    u32 sy = (dst_y * desc.valid_h) / dst_h;
                    if (sy >= desc.valid_h) sy = desc.valid_h - 1u;
                    if (sy >= cy0 + n_rows) break;
                    const u8 *row = sc->io_buf + (sy - cy0) * desc.row_stride;
                    for (u32 x = 0u; x < ALP_LV_W; x += 2u) {
                        u32 sx = ((x * desc.valid_w) / ALP_LV_W) & ~1u;
                        const u8 *p = row + sx * 2u;
                        sc->lv_y[dst_y * ALP_LV_W + x]      = p[1];
                        sc->lv_y[dst_y * ALP_LV_W + x + 1u] = p[3];
                        if ((dst_y & 1u) == 0u) {
                            u32 ci = (dst_y >> 1u) * cw + (x >> 1u);
                            sc->lv_cb[ci] = p[0];
                            sc->lv_cr[ci] = p[2];
                        }
                    }
                    dst_y++;
                }
            }
            if (ok && dst_y == dst_h) {
                *out_h = dst_h;
                d->dma_reads++;
            } else {
                ok = 0;
            }
        }
    }

    if (map_base) (void)alp_sc(ALP_NR_MUNMAP, (long)map_base, (long)map_len, 0L, 0L, 0L, 0L);
    if (dmm_phys && hdl) (void)fn_free(hdl);
    if (yield_held) scope_dmm_yield_release(H.base);
    (void)alp_sc(ALP_NR_CLOSE, (long)devmem_fd, 0L, 0L, 0L, 0L, 0L);
    return ok;
}

/* =========================================================================
 * Live Photo Paired Asset Writer (`100LIVE_/LIVE####.MOV` + `LIVE####.JPG`)
 * ========================================================================= */
__attribute__((noinline))
static int alp_write_mov_asset(volatile struct alp_data *d, alp_scratch_t *sc,
                               const char *live_dir, u32 seq, const char uuid36[37]) {
    if (!sc || sc->snap_count == 0u || sc->snap_count > ALP_RING_SLOTS) {
        d->err = ALP_ERR_EMPTY_RING;
        return 0;
    }
    u32 n = sc->snap_count;
    u32 f_sizes[ALP_RING_SLOTS], f_offs[ALP_RING_SLOTS];
    u32 cur_off = ALP_MOV_FTYP_SIZE + ALP_MOV_MDAT_HDR_SIZE;
    for (u32 i = 0u; i < n; i++) {
        u32 si = sc->snap_order[i];
        u32 fl = sc->ring[si].len;
        if (fl < 4u || fl > ALP_FRAME_MAX_BYTES) { d->err = ALP_ERR_EMPTY_RING; return 0; }
        f_offs[i]  = cur_off;
        f_sizes[i] = fl;
        cur_off += fl;
    }
    u32 still_meta_off = cur_off;
    u32 mdat_pay = (cur_off - (ALP_MOV_FTYP_SIZE + ALP_MOV_MDAT_HDR_SIZE)) + ALP_MOV_STILL_META_LEN;

    u32 moov_len = alp_mov_build_moov(sc->moov_buf, ALP_MOOV_BUF_CAP,
                                      f_sizes, f_offs, n,
                                      sc->snap_still_idx, still_meta_off,
                                      sc->snap_width, sc->snap_height, uuid36);
    if (moov_len == 0u) { d->err = ALP_ERR_IO; return 0; }

    char nm_tmp[16], nm_mov[16], p_tmp[96], p_mov[96];
    static const char e_tmp[3] = { 'T','M','P' };
    static const char e_mov[3] = { 'M','O','V' };
    alp_format_live_name(nm_tmp, seq, e_tmp);
    alp_format_live_name(nm_mov, seq, e_mov);
    alp_join_path(p_tmp, (u32)sizeof(p_tmp), live_dir, nm_tmp);
    alp_join_path(p_mov, (u32)sizeof(p_mov), live_dir, nm_mov);

    struct alp_sd_file wf;
    if (!alp_sd_open_wr_new(d, p_tmp, &wf)) { d->err = ALP_ERR_IO; return 0; }

    u8 hdr28[28], meta9[9];
    alp_mov_write_ftyp_and_mdat_hdr(hdr28, mdat_pay);
    alp_mov_write_still_meta_sample(meta9);

    int ok = alp_sd_write_exact(d, &wf, hdr28, 28u);
    u32 save_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (ok) {
        (void)alp_natv_publish_saving(H.base, save_mode, 10u, 100u);
        alp_request_appfw_redraw(d);
    }
    for (u32 i = 0u; ok && i < n; i++) {
        u32 si = sc->snap_order[i];
        ok = alp_sd_write_exact(d, &wf, sc->ring[si].jpeg, sc->ring[si].len);
        if (ok && (i == 0u || ((i + 1u) & 3u) == 0u || (i + 1u) == n)) {
            u32 pct = 10u + (((i + 1u) * 60u) / n);
            (void)alp_natv_publish_saving(H.base, save_mode, pct, 100u);
            alp_request_appfw_redraw(d);
        }
    }
    if (ok) ok = alp_sd_write_exact(d, &wf, meta9, 9u);
    if (ok) ok = alp_sd_write_exact(d, &wf, sc->moov_buf, moov_len);
    if (ok) alp_sd_flush(d, &wf);
    alp_sd_close(d, &wf);

    if (!ok) {
        alp_sd_remove(d, p_tmp);
        if (d->err == ALP_OK) d->err = ALP_ERR_IO;
        return 0;
    }
    alp_sd_remove(d, p_mov);
    if (!alp_sd_rename_atomic(d, p_tmp, p_mov)) {
        alp_sd_remove(d, p_tmp);
        d->err = ALP_ERR_IO;
        return 0;
    }
    return 1;
}

static int alp_sd_stream_copy(volatile struct alp_data *d, alp_scratch_t *sc,
                              struct alp_sd_file *rf, struct alp_sd_file *wf,
                              u64 src_off, u64 len) {
    u64 done = 0ULL;
    while (done < len) {
        if (alp_should_preempt_save(d)) return 0;
        u64 rem = len - done;
        u32 want = (rem > ALP_IO_CHUNK_BYTES) ? ALP_IO_CHUNK_BYTES : (u32)rem;
        i64 r = alp_sd_pread(d, rf, sc->io_buf, want, src_off + done);
        if (r <= 0) return 0;
        if (!alp_sd_write_exact(d, wf, sc->io_buf, (u32)r)) return 0;
        done += (u64)r;
    }
    return 1;
}

/* Streaming lossless JPEG cloner preserving Sony's full original APP0 + APP1 Exif (up to 65,535 B!):
 *   - If source already contains APP1 Exif (e.g. a7C II full-frame JPEG with EXIF + thumbnail):
 *     copies the ENTIRE original APP1 Exif intact (0 lost EXIF tags, 0 duplicate APP1 Exif!)
 *     and injects ONLY our paired APP1 XMP (`Apple:ContentIdentifier`).
 *   - If source has NO APP1 Exif (e.g. synthetic test or fallback MJPEG frame):
 *     injects BOTH our Apple MakerNote APP1 Exif (tag 0x0011) + APP1 XMP! */
__attribute__((noinline))
static int alp_clone_jpg_with_apple_uuid(volatile struct alp_data *d, alp_scratch_t *sc,
                                         const char *src_jpg_path, const u8 *fallback_jpg, u32 fallback_len,
                                         const char *live_dir, u32 seq, const char uuid36[37]) {
    char nm_tmp[16], nm_jpg[16], p_tmp[96], p_jpg[96];
    static const char e_tmp[3] = { 'T','M','P' };
    static const char e_jpg[3] = { 'J','P','G' };
    alp_format_live_name(nm_tmp, seq, e_tmp);
    alp_format_live_name(nm_jpg, seq, e_jpg);
    alp_join_path(p_tmp, (u32)sizeof(p_tmp), live_dir, nm_tmp);
    alp_join_path(p_jpg, (u32)sizeof(p_jpg), live_dir, nm_jpg);

    u8 soi[2] = { 0xFFu, 0xD8u };
    struct alp_sd_file rf, wf;
    rf.is_open = 0u; wf.is_open = 0u;

    int have_src = (src_jpg_path && src_jpg_path[0] && alp_sd_open_ro(d, src_jpg_path, &rf));
    if (!alp_sd_open_wr_new(d, p_tmp, &wf)) {
        if (have_src) alp_sd_close(d, &rf);
        d->err = ALP_ERR_IO;
        return 0;
    }

    int ok = alp_sd_write_exact(d, &wf, soi, 2u);

    if (ok && have_src) {
        i64 fsz = alp_sd_file_size(d, &rf);
        u8 hdr_chk[36];
        if (fsz < 4 || alp_sd_pread(d, &rf, hdr_chk, 2u, 0ULL) != 2 ||
            hdr_chk[0] != 0xFFu || hdr_chk[1] != 0xD8u) {
            ok = 0; d->err = ALP_ERR_BAD_JPEG;
        } else {
            u64 pos = 2ULL;
            int saw_exif = 0;
            while (ok && pos + 4ULL <= (u64)fsz) {
                if (alp_should_preempt_save(d)) { ok = 0; break; }
                u32 peek = ((u64)fsz - pos >= 36ULL) ? 36u : (u32)((u64)fsz - pos);
                if (alp_sd_pread(d, &rf, hdr_chk, peek, pos) < 4) break;
                if (hdr_chk[0] != 0xFFu) break;
                u8 mk = hdr_chk[1];
                if (mk == 0xDAu || mk == 0xD9u) break;
                if (mk == 0x00u || mk == 0x01u || (mk >= 0xD0u && mk <= 0xD8u)) { pos += 2ULL; continue; }
                u16 seglen = alp_get_be16(hdr_chk + 2u);
                u64 seg_total = 2ULL + (u64)seglen;
                if (seglen < 2u || pos + seg_total > (u64)fsz) break;
                if (mk == 0xE0u) {
                    /* Stream-copy APP0 JFIF verbatim (arbitrary length <= 65,535 B) */
                    ok = alp_sd_stream_copy(d, sc, &rf, &wf, pos, seg_total);
                    pos += seg_total;
                    continue;
                }
                if (mk == 0xE1u) {
                    u32 kind = alp_classify_app1_prefix(hdr_chk + 4u, (peek > 4u) ? (peek - 4u) : 0u);
                    if (kind == 1u) {
                        /* Stream-copy Sony original APP1 Exif verbatim (handles > 32 KiB up to 65,535 B!) */
                        ok = alp_sd_stream_copy(d, sc, &rf, &wf, pos, seg_total);
                        pos += seg_total;
                        saw_exif = 1;
                        continue;
                    }
                    if (kind == 2u) {
                        /* Skip stale XMP so our fresh paired Apple XMP is authoritative */
                        pos += seg_total;
                        continue;
                    }
                }
                break;
            }
            if (ok) {
                u32 inj_len = saw_exif
                    ? alp_build_apple_xmp_app1(sc->app1_buf, ALP_HDR_BUF_CAP, uuid36)
                    : alp_build_apple_jpg_app1_pair(sc->app1_buf, ALP_HDR_BUF_CAP, uuid36);
                if (inj_len == 0u) {
                    ok = 0; d->err = ALP_ERR_IO;
                } else {
                    ok = alp_sd_write_exact(d, &wf, sc->app1_buf, inj_len) &&
                         alp_sd_stream_copy(d, sc, &rf, &wf, pos, (u64)fsz - pos);
                }
            }
        }
    } else if (ok && fallback_jpg && fallback_len >= 4u) {
        u32 out_len = alp_jpeg_inject_preserving_exif(fallback_jpg, fallback_len, uuid36,
                                                      sc->io_buf, ALP_IO_CHUNK_BYTES);
        if (out_len > 2u) {
            /* soi already written -> write everything after soi */
            ok = alp_sd_write_exact(d, &wf, sc->io_buf + 2u, out_len - 2u);
        } else {
            u32 app1_len = alp_build_apple_jpg_app1_pair(sc->app1_buf, ALP_HDR_BUF_CAP, uuid36);
            u32 body_off = alp_jpeg_find_body_offset(fallback_jpg, fallback_len);
            if (app1_len == 0u || body_off < 2u || body_off >= fallback_len) {
                ok = 0; d->err = ALP_ERR_BAD_JPEG;
            } else {
                ok = alp_sd_write_exact(d, &wf, sc->app1_buf, app1_len) &&
                     alp_sd_write_exact(d, &wf, fallback_jpg + body_off, fallback_len - body_off);
            }
        }
    } else {
        ok = 0;
        if (d->err == ALP_OK) d->err = ALP_ERR_NO_JPEG;
    }

    if (have_src) alp_sd_close(d, &rf);
    if (ok) alp_sd_flush(d, &wf);
    alp_sd_close(d, &wf);

    if (!ok) {
        alp_sd_remove(d, p_tmp);
        return 0;
    }
    alp_sd_remove(d, p_jpg);
    if (!alp_sd_rename_atomic(d, p_tmp, p_jpg)) {
        alp_sd_remove(d, p_tmp);
        d->err = ALP_ERR_IO;
        return 0;
    }
    alp_sd_flush_vol(d);
    return 1;
}

__attribute__((noinline))
static int alp_save_live_photo_pair(volatile struct alp_data *d, alp_scratch_t *sc, int synthetic_mode) {
    d->phase = ALP_PHASE_SAVING;
    d->err   = ALP_OK;
    u32 save_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    (void)alp_natv_publish_saving(H.base, save_mode, 5u, 100u);
    alp_request_appfw_redraw(d);

    int saved = 0;
    const char *dcim = alp_find_dcim_root(d);
    if (!dcim) {
        d->err = ALP_ERR_NO_SD;
        static const char s_nosd[] = "LIVE PHOTO \xc2\xb7 INSERT SD CARD";
        alp_emit_toast(d, s_nosd, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    } else {
        static const char s_sub[] = "100LIVE_";
        alp_join_path((char *)d->live_dir_buf, (u32)sizeof(d->live_dir_buf), dcim, s_sub);
        alp_sd_mkdir(d, dcim);
        alp_sd_mkdir(d, (const char *)d->live_dir_buf);

        /* Next LIVE#### sequence number */
        u32 max_seq = d->saved_seq;
        alp_sd_foreach_dir(d, sc, (const char *)d->live_dir_buf, alp_cb_max_live_seq, &max_seq);
        u32 next_seq = (max_seq < 9999u) ? (max_seq + 1u) : 1u;

        /* Locate newest full-frame DCIM JPEG if capturing real Stills */
        d->latest_dir_buf[0]  = '\0';
        d->latest_jpg_name[0] = '\0';
        d->latest_jpg_path[0] = '\0';
        if (!synthetic_mode) {
            alp_sd_foreach_dir(d, sc, dcim, alp_cb_latest_dcim_dir, (void *)0);
            if (d->latest_dir_buf[0] != '\0') {
                char cam_dir[80];
                alp_join_path(cam_dir, (u32)sizeof(cam_dir), dcim, (const char *)d->latest_dir_buf);
                alp_sd_foreach_dir(d, sc, cam_dir, alp_cb_latest_jpg, (void *)0);
                if (d->latest_jpg_name[0] != '\0') {
                    alp_join_path((char *)d->latest_jpg_path, (u32)sizeof(d->latest_jpg_path),
                                  cam_dir, (const char *)d->latest_jpg_name);
                }
            }
        }

        char uuid36[37];
        alp_gen_uuid(d, uuid36);

        if (alp_write_mov_asset(d, sc, (const char *)d->live_dir_buf, next_seq, uuid36)) {
            (void)alp_natv_publish_saving(H.base, save_mode, 80u, 100u);
            alp_request_appfw_redraw(d);

            u32 still_slot = sc->snap_order[sc->snap_still_idx];
            if (!alp_clone_jpg_with_apple_uuid(d, sc,
                    synthetic_mode ? (const char *)0 : (const char *)d->latest_jpg_path,
                    sc->ring[still_slot].jpeg, sc->ring[still_slot].len,
                    (const char *)d->live_dir_buf, next_seq, uuid36)) {
                /* Never leave an orphan .MOV if .JPG clone fails or is preempted */
                char nm_mov[16], p_mov[96];
                static const char e_mov[3] = { 'M','O','V' };
                alp_format_live_name(nm_mov, next_seq, e_mov);
                alp_join_path(p_mov, (u32)sizeof(p_mov), (const char *)d->live_dir_buf, nm_mov);
                alp_sd_remove(d, p_mov);
            } else {
                (void)alp_natv_publish_saving(H.base, save_mode, 100u, 100u);
                alp_request_appfw_redraw(d);
                d->saved_seq      = next_seq;
                d->saved_count++;
                d->last_still_idx = sc->snap_still_idx;
                alp_copy((void *)d->last_uuid, uuid36, ALP_UUID_LEN + 1u);
                alp_copy((void *)d->peer.last_uuid, uuid36, ALP_UUID_LEN + 1u);
                d->peer.saved_seq   = next_seq;
                d->peer.saved_count = d->saved_count;

                char toast[48];
                alp_format_saved_toast(toast, next_seq);
                alp_emit_toast(d, toast, UX_PRIO_ACTION, UX_ACCENT_TEAL, 2000u);
                saved = 1;
            }
        }
    }

    alp_natv_restore_or_clear(H.base,
                              __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE),
                              __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE));
    alp_request_appfw_redraw(d);
    return saved;
}

static int alp_read_rec_key_held(volatile struct alp_data *d) {
    u64 lb = alp_ensure_libobj(d);
    if (lb < 0x10000ULL) return 0;
    if (!alp_prologue_ok(lb, LIBOBJ_INFRA_GETINST,  G_INFRA_GETINST,  8u) ||
        !alp_prologue_ok(lb, LIBOBJ_INFRA_FINDIDX,  G_INFRA_FINDIDX,  8u) ||
        !alp_prologue_ok(lb, LIBOBJ_INFRA_GETCACHE, G_INFRA_GETCACHE, 8u)) {
        return 0;
    }
    u64 inst = *(const volatile u64 *)(lb + LIBOBJ_INFRA_INST_PTR);
    if (inst < 0x10000ULL) return 0;
    u64 cfg_tbl   = *(const volatile u64 *)(inst + 0x20ULL);
    u32 n_keys    = *(const volatile u32 *)(inst + 0x2CULL);
    u64 cache_tbl = *(const volatile u64 *)(inst + 0x38ULL);
    return (alp_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, ALP_PHY_KEY_REC) ||
            alp_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, ALP_PHY_KEY_VG_REC) ||
            alp_infra_key_held_ro(cfg_tbl, n_keys, cache_tbl, ALP_PHY_KEY_REC_TRIG)) ? 1 : 0;
}

/* =========================================================================
 * Background SCHED_OTHER Worker + Runtime Labels + Standard L37 Callbacks
 * ========================================================================= */
ALP_SEC(".text.6worker")
void *alp_worker_main(void *arg) {
    (void)arg;
    volatile struct alp_data *d = DATA();
    __atomic_store_n(&d->worker_state, ALP_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->worker_spawns++;
    d->peer.magic   = ALP_MAGIC;
    d->peer.version = ALP_VERSION;

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
        u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
        u32 do_play = __atomic_exchange_n(&d->play_req, 0u, __ATOMIC_ACQ_REL);
        u32 do_test = __atomic_exchange_n(&d->selftest_req, 0u, __ATOMIC_ACQ_REL);

        if (mode == ALP_ROW_OFF && !do_play && !do_test) {
            alp_free_scratch(d);
            d->phase = ALP_PHASE_IDLE;
            d->peer.phase = ALP_PHASE_IDLE;
            d->peer.ring_count = 0u;
            alp_natv_clear_all(H.base);
            alp_request_appfw_redraw(d);
            break;
        }

        alp_scratch_t *sc = alp_alloc_scratch(d);
        if (!sc) {
            alp_sleep_ms(200u);
            continue;
        }

        u32 sm = alp_read_sysmode();
        d->last_sm = sm;
        d->ticks++;

        /* Playback REC button motion preview trigger */
        int rec_held = (sm == 4u) ? alp_read_rec_key_held(d) : 0;
        if (sm == 4u && rec_held && d->prev_rec_key == 0u && d->saved_seq > 0u) {
            do_play = 1u;
        }
        d->prev_rec_key = (u32)rec_held;

        if (do_play) {
            if (sc->snap_count == 0u && sc->ring_count == 0u) {
                d->err = ALP_ERR_NO_CLIP;
                static const char s_noclip[] = "LIVE PHOTO \xc2\xb7 NO CLIP YET";
                alp_emit_toast(d, s_noclip, UX_PRIO_INFO, UX_ACCENT_SLATE, 1600u);
            } else {
                u32 total = (sc->snap_count > 0u) ? sc->snap_count : sc->ring_count;
                d->phase = ALP_PHASE_PREVIEW;
                d->preview_active = 1u;
                d->preview_runs++;
                d->peer.phase = ALP_PHASE_PREVIEW;
                d->peer.preview_active = 1u;
                d->peer.preview_total = total;
                char ptoast[48];
                alp_format_play_toast(ptoast, d->saved_seq ? d->saved_seq : 1u);
                alp_emit_toast(d, ptoast, UX_PRIO_ACTION, UX_ACCENT_CYAN, 1800u);
                for (u32 fi = 0u; fi < total; fi++) {
                    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;
                    d->peer.preview_frame = fi;
                    if (fi == 0u || ((fi + 1u) & 3u) == 0u || (fi + 1u) == total) {
                        (void)alp_natv_publish_preview(H.base, fi + 1u, total);
                        alp_request_appfw_redraw(d);
                    }
                    alp_sleep_ms(ALP_TICK_MS);
                }
                d->preview_active = 0u;
                d->peer.preview_active = 0u;
                d->phase = (mode == ALP_ROW_OFF) ? ALP_PHASE_IDLE : ALP_PHASE_BUFFERING;
                alp_natv_restore_or_clear(H.base,
                                          __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE),
                                          __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE));
                alp_request_appfw_redraw(d);
            }
            __atomic_store_n(&d->display_row, mode, __ATOMIC_RELEASE);
            if (mode == ALP_ROW_OFF) { alp_free_scratch(d); break; }
            continue;
        }

        if (do_test) {
            alp_ring_reset(sc);
            for (u32 fi = 0u; fi < 15u; fi++) {
                alp_synth_test_frame(sc->lv_y, sc->lv_cb, sc->lv_cr, ALP_LV_W, 184u, fi);
                (void)alp_ring_push_encoded(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                            ALP_LV_W, 184u, 72u, alp_mono_ms());
                d->frames_encoded++;
            }
            (void)alp_ring_collect_ordered(sc, 15u, 7u);
            (void)alp_save_live_photo_pair(d, sc, 1);
            d->ring_count = sc->ring_count;
            d->peer.ring_count = sc->ring_count;
            __atomic_store_n(&d->display_row, mode, __ATOMIC_RELEASE);
            if (mode == ALP_ROW_OFF) { alp_free_scratch(d); break; }
            d->phase = ALP_PHASE_BUFFERING;
            continue;
        }

        /* Active Stills Live Photo rolling buffer (sm == 2 ONLY!) */
        if (sm == 2u) {
            u32 lv_h = 184u;
            int pushed = 0;
            if (alp_grab_liveview_ro(d, sc, &lv_h)) {
                if (alp_ring_push_encoded(sc, sc->lv_y, sc->lv_cb, sc->lv_cr,
                                          ALP_LV_W, lv_h, alp_quality_for_mode(mode), alp_mono_ms()) > 0u) {
                    d->frames_encoded++;
                    d->ring_count = sc->ring_count;
                    d->peer.ring_count = sc->ring_count;
                    pushed = 1;
                }
            }
            u32 st = alp_read_still_stat();
            if (d->phase != ALP_PHASE_POST_CAP) {
                d->phase = ALP_PHASE_BUFFERING;
                if (st != 0u && d->prev_still_stat == 0u) {
                    d->phase           = ALP_PHASE_POST_CAP;
                    d->post_rem        = alp_post_frames_for_mode(mode);
                    d->post_taken      = 0u;
                    d->post_wait_ticks = 0u;
                }
            } else {
                /* ONLY count actual pushed LiveView frames (skip shutter-blackout ticks so snap_still_idx stays exact!) */
                if (pushed && d->post_rem > 0u) {
                    d->post_rem--;
                    d->post_taken++;
                }
                d->post_wait_ticks++;
                if ((d->post_rem == 0u || d->post_wait_ticks >= 60u) && st == 0u && alp_read_still_writing() == 0u) {
                    u32 want = alp_pre_frames_for_mode(mode) + 1u + d->post_taken;
                    if (alp_ring_collect_ordered(sc, want, d->post_taken) > 0u) {
                        (void)alp_save_live_photo_pair(d, sc, 0);
                    }
                    d->phase = ALP_PHASE_BUFFERING;
                }
            }
            d->prev_still_stat = st;
        } else {
            d->prev_still_stat = 0u;
            d->phase = ALP_PHASE_IDLE;
        }
        d->peer.phase = d->phase;
        d->peer.err   = d->err;
        alp_sleep_ms(ALP_TICK_MS);
    }

    alp_free_scratch(d);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE) == ALP_ROW_OFF) {
        alp_natv_clear_all(H.base);
        alp_request_appfw_redraw(d);
    }
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, ALP_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

__attribute__((noinline))
static int alp_spawn_worker(void) {
    if (!alp_camera_ready()) return 0;
    static const char s_pt[] =
        "pthread_attr_init\0" "pthread_attr_setdetachstate\0"
        "pthread_attr_setstacksize\0" "pthread_attr_destroy\0"
        "pthread_create\0" "pthread_detach\0";
    pt_attr_init_t    p_ai = (pt_attr_init_t   )alp_safe_dlsym(alp_zstr_nth(s_pt, 0u));
    pt_attr_setint_t  p_ad = (pt_attr_setint_t )alp_safe_dlsym(alp_zstr_nth(s_pt, 1u));
    pt_attr_setint_t  p_as = (pt_attr_setint_t )alp_safe_dlsym(alp_zstr_nth(s_pt, 2u));
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)alp_safe_dlsym(alp_zstr_nth(s_pt, 3u));
    pt_create_t       p_pc = (pt_create_t      )alp_safe_dlsym(alp_zstr_nth(s_pt, 4u));
    pt_detach_tid_t   p_pd = (pt_detach_tid_t  )alp_safe_dlsym(alp_zstr_nth(s_pt, 5u));
    if (!p_pc) return 0;

    u64 tid = 0ULL, attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        alp_zero(attr_buf, (u32)sizeof(attr_buf));
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1);
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, alp_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (const void *)0, alp_worker_main, (void *)0);
        if (rc == 0 && p_pd && tid) (void)p_pd(tid);
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 alp_label_make(volatile struct alp_data *d) {
    static const char s_pm[] = "/proc/self/mem";
    u64 lb = alp_ensure_libobj(d);
    if (!lb) return 2u;
    if (!alp_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !alp_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < ALP_NLABELS; i++) {
        u32 ca = *(const volatile u32 *)(H.base + ALP_LABELS[i].va_a);
        u32 cb = *(const volatile u32 *)(H.base + ALP_LABELS[i].va_b);
        if ((ca != ALP_LABELS[i].exp_a && (ca >> 24u) != 1u) ||
            (cb != ALP_LABELS[i].exp_b && (cb >> 24u) != 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[ALP_NLABELS];
    for (u32 i = 0u; i < ALP_NLABELS; i++) {
        int id = mk((void *)table, ALP_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = alp_sc(ALP_NR_OPENAT, ALP_AT_FDCWD, (long)s_pm, ALP_O_RDWR, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < ALP_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (alp_sc(ALP_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + ALP_LABELS[i].va_a), 0L, 0L) != 4 ||
            alp_sc(ALP_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + ALP_LABELS[i].va_b), 0L, 0L) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)alp_sc(ALP_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static u64  alp_appfw_base(void) { return H.base; }
static void alp_redraw_safe(volatile struct alp_data *d) { alp_request_appfw_redraw(d); }
#else
/* Host unit-test stubs for callback & NATV pill lifecycle verification */
extern struct alp_data g_alp_host_data;
#define DATA() ((volatile struct alp_data *)&g_alp_host_data)
static u32  alp_label_make(volatile struct alp_data *d) { (void)d; return 1u; }
static void alp_emit_toast(volatile struct alp_data *d, const char *m, u32 p, u32 a, u32 dur) {
    (void)d; (void)m; (void)p; (void)a; (void)dur;
}
static int  alp_spawn_worker(void) { return 1; }
static void alp_sleep_ms(u32 ms) { (void)ms; }
static void alp_free_scratch(volatile struct alp_data *d) {
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
    d->ring_count = 0u;
}
static u64  alp_appfw_base(void) { return 0ULL; }
static void alp_redraw_safe(volatile struct alp_data *d) { (void)d; }
#endif /* !HOST_TEST */

ALP_SEC(".text.1avail")
u32 alp_avail(void) {
    volatile struct alp_data *d = DATA();
    if (d->label != 1u) d->label = alp_label_make(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE alp_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..5). */
ALP_SEC(".text.2get")
u32 alp_get(void) {
    volatile struct alp_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= ALP_NROWS) return st - 1u;
    u32 r = __atomic_load_n(&d->display_row, __ATOMIC_ACQUIRE);
    return (r < ALP_NROWS) ? r : 0u;
}

ALP_SEC(".text.3set")
u32 alp_set(u32 raw_val) {
    volatile struct alp_data *d = DATA();
    if (!d) return 1u;
    if (raw_val < ALP_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

ALP_SEC(".text.4commit")
u32 alp_commit(u32 alias) {
    volatile struct alp_data *d = DATA();
    if (!d) return 0u;
    if (d->label != 1u) d->label = alp_label_make(d);
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = ALP_NROWS;
    for (u32 i = 0u; i < ALP_NROWS; i++) {
        if (ALP_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= ALP_NROWS && st >= 1u && st <= ALP_NROWS) idx = st - 1u;
    if (idx >= ALP_NROWS) return 0u;

    d->commits++;
    d->last = ALP_ALIASES[idx];
    __atomic_store_n(&d->display_row, idx, __ATOMIC_RELEASE);

    if (idx == ALP_ROW_OFF) {
        __atomic_store_n(&d->mode, ALP_ROW_OFF, __ATOMIC_RELEASE);
        alp_natv_clear_all(alp_appfw_base());
        alp_redraw_safe(d);
        static const char s_off[] = "LIVE PHOTO \xc2\xb7 OFF";
        alp_emit_toast(d, s_off, UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
    } else if (idx == ALP_ROW_PLAY_LAST) {
        __atomic_store_n(&d->play_req, 1u, __ATOMIC_RELEASE);
    } else if (idx == ALP_ROW_SELFTEST_SAVE) {
        __atomic_store_n(&d->selftest_req, 1u, __ATOMIC_RELEASE);
        (void)alp_natv_publish_saving(alp_appfw_base(),
                                      __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE), 5u, 100u);
        alp_redraw_safe(d);
    } else {
        __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
        (void)alp_natv_publish_armed(alp_appfw_base(), idx);
        alp_redraw_safe(d);
        static const char s_on_pool[] =
            "LIVE PHOTO \xc2\xb7 1.5s+1.5s ON\0"
            "LIVE PHOTO \xc2\xb7 1.0s+1.0s ON\0"
            "LIVE PHOTO \xc2\xb7 HQ 15fps ON\0";
        alp_emit_toast(d, alp_zstr_nth(s_on_pool, idx - 1u), UX_PRIO_ACTION, UX_ACCENT_TEAL, 1600u);
    }

    if (idx != ALP_ROW_OFF) {
        __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
        u32 ws = ALP_WORKER_STOPPED;
        if (__atomic_compare_exchange_n(&d->worker_state, &ws, ALP_WORKER_STARTING,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (!alp_spawn_worker()) {
                __atomic_store_n(&d->worker_state, ALP_WORKER_STOPPED, __ATOMIC_RELEASE);
            }
        }
    }
    return 1u;
}

ALP_SEC(".text.5cond")
u32 alp_cond(void) {
    volatile struct alp_data *d = DATA();
    if (d->label != 1u) d->label = alp_label_make(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

ALP_SEC(".text.7putback")
u32 alp_putback(void) {
    volatile struct alp_data *d = DATA();
    if (!d) return 0u;
    __atomic_store_n(&d->mode, ALP_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->display_row, ALP_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 25u; i++) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == ALP_WORKER_STOPPED) break;
        alp_sleep_ms(10u);
    }
    alp_free_scratch(d);
    alp_natv_clear_all(alp_appfw_base());
    alp_redraw_safe(d);
    return 0u;
}
