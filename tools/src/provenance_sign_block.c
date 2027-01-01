/*
 * provenance_sign_block.c — Wave 54 Freestanding PIC Block (`provenance_sign_c2_v1`)
 *                           Nikon Z6 III-Style Local RFC 8032 Ed25519 + SHA-256 Capture Provenance
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Collisions, 0 Live-Leaf Leaks, 0 RB-Tree Writes):
 *   - Donor Leaf : 0x05A276A8 (didx=0x01B4, grp=427, sid=0x0640, en9=0->1, stmv=0001->0101,
 *                  scr=(0x02E1, 0x04B7), icon60=0xFFFFFFFF, nrows=6 exact, 0 container parents)
 *   - Native Rows: 6 contiguous iconless rows @ 0x059DB690 (aliases 1729..1734, native grp=427)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 NVRAM, 0 NAND, <= 65,520 B L37!
 *   - Worker     : Strictly lazy SCHED_OTHER worker (0 threads & 0 mmap when Off/L38!)
 *   - SD I/O     : 0-NAND libInfraFsys.so via fsys_sd_common.h (`fsys_resolve_sd_drive_v45_ff`),
 *                  atomic .tmp -> flush -> close -> Fsys_Rename(basename) + Fsys_FlushVolume,
 *                  <= 3 simultaneous open handles, bounded 16 KB streaming SHA-256 chunk buffer!
 *   - ISA Safety : 0 R_AARCH64_ABS64/RELATIVE, 0 Section 1B internal ASCII ptrs,
 *                  0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD regs, lock-free prov_get()!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "provenance_sign_core.h"

typedef prov_u8  u8;
typedef prov_u16 u16;
typedef prov_u32 u32;
typedef prov_i32 i32;
typedef prov_u64 u64;
typedef prov_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

struct prov_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "provenance_sign_pool.h"
#else
#ifndef PROV_NLABELS
#define PROV_NLABELS 7u
#define PROV_LEAF_SID 0x0640u
static const u32 PROV_ALIASES[PROV_NROWS] = { 1729u, 1730u, 1731u, 1732u, 1733u, 1734u };
#endif
#endif

#include "ux_toast_bus.h"

#define PROV_WORKER_STOPPED    0u
#define PROV_WORKER_STARTING   1u
#define PROV_WORKER_RUNNING    2u

/* Ver. 2.01 Fsys open/find constants */
#define PROV_FSYS_ATTR_ALL     0x80u
#define PROV_FSYS_O_RDONLY     0x01u
#define PROV_FSYS_O_WR_NEW     0x0Eu /* WRITE | CREATE | TRUNC */

/* Linux AArch64 syscalls */
#define PROV_AT_FDCWD          (-100L)
#define PROV_O_RDONLY          0L
#define PROV_O_RDWR            2L
#define PROV_O_WR_NEW          (1L | 0x40L | 0x200L) /* WRONLY|CREAT|TRUNC */
#define PROV_O_DIRECTORY       0x4000L /* AArch64 O_DIRECTORY */
#define PROV_NR_MKDIRAT        34L
#define PROV_NR_UNLINKAT       35L
#define PROV_NR_RENAMEAT       38L
#define PROV_NR_OPENAT         56L
#define PROV_NR_CLOSE          57L
#define PROV_NR_GETDENTS64     61L
#define PROV_NR_LSEEK          62L
#define PROV_NR_READ           63L
#define PROV_NR_WRITE          64L
#define PROV_NR_PWRITE64       68L
#define PROV_NR_FSYNC          82L
#define PROV_NR_NANOSLEEP      101L
#define PROV_NR_CLOCK_GETTIME  113L
#define PROV_NR_MUNMAP         215L
#define PROV_NR_MMAP           222L
#define PROV_NR_GETRANDOM      278L

_Static_assert(PROV_O_DIRECTORY == PROV_AARCH64_O_DIRECTORY, "AArch64 O_DIRECTORY must be 0x4000");

#define PROV_SCRATCH_MMAP_BYTES (((u64)sizeof(prov_scratch_t) + 4095ULL) & ~4095ULL)
#define PROV_PEER_TELEM_OFF     0x0200u

/* 64-byte Level 37 PIC block header (+0x34 e_putback invoked by reclaim_pb_loader L38!) */
struct prov_hdr {
    u32 magic, version; /* +0x00: 'PROV', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW state page */
    u32 e_avail;        /* +0x18: 0x40 (.text.1avail) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 6 */
    u32 e_worker;       /* +0x30: prov_worker_main */
    u32 e_putback;      /* +0x34: prov_putback (invoked by reclaim_pb_loader L38!) */
    u32 peer_magic;     /* +0x38: 'PROV' */
    u32 peer_data_off;  /* +0x3c: PROV_PEER_TELEM_OFF */
};
_Static_assert(sizeof(struct prov_hdr) == 0x40u, "prov_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct prov_hdr, e_avail)   == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct prov_hdr, e_putback) == 0x34u, "hdr.e_putback");

/* 4 KB anonymous RW volatile control region (H.data) */
struct prov_data {
    /* 0x00..0x4f: Level 36 20-word telemetry block (dw[0..19]) */
    u32 staged;            /* dw[0]  +0x00 */
    u32 gets;              /* dw[1]  +0x04 */
    u32 commits;           /* dw[2]  +0x08 */
    u32 last;              /* dw[3]  +0x0c */
    u32 label;             /* dw[4]  +0x10 */
    u32 label_id;          /* dw[5]  +0x14 */
    u32 err;               /* dw[6]  +0x18 */
    u32 shutdown;          /* dw[7]  +0x1c */
    u32 worker_state;      /* dw[8]  +0x20 */
    u32 mode;              /* dw[9]  +0x24: 0=Off, 1=Stills, 2=All */
    u32 display_row;       /* dw[10] +0x28 */
    u32 mmap_live;         /* dw[11] +0x2c */
    u32 key_loaded;        /* dw[12] +0x30 */
    u32 signed_cnt;        /* dw[13] +0x34 */
    u32 verified_ok_cnt;   /* dw[14] +0x38 */
    u32 verified_fail_cnt; /* dw[15] +0x3c */
    u32 key_rotations;     /* dw[16] +0x40 */
    u32 open_fds;          /* dw[17] +0x44 */
    u32 peak_open_fds;     /* dw[18] +0x48 */
    u32 worker_spawns;     /* dw[19] +0x4c */

    /* Extended volatile runtime state */
    u32 worker_exits;
    u32 ticks;
    u32 playback_yields;
    u32 rec_yields;
    u32 req_sign_now;
    u32 req_rotate_key;
    u32 req_verify_last;
    u32 fsys_inited;
    u32 fsys_avail;
    u32 fsys_drv;
    u32 redraw_calls;
    u32 last_sm;
    u64 libobj_base;
    u64 scratch_ptr;
    u64 last_signed_size;
    u64 rng_salt;
    void *fsys_fn[14]; /* 0:Mount 1:Drv 2:FF 3:FN 4:Open 5:Close 6:Read 7:Write 8:Seek 9:Flush 10:FlushVol 11:Mkdir 12:Rename 13:Remove */
    u64 rec[2u * PROV_NLABELS];
    u8  seed[32u];
    u8  pubkey[32u];
    char sd_root_buf[32u];
    char last_signed_path[160u];
    char last_signed_sidecar[192u];
    prov_stability_t barrier;
};
_Static_assert(sizeof(struct prov_data) <= 4096u, "prov_data must fit in 4 KB control page");

struct prov_sd_file {
    void *fh;
    int   fd;
    u8    is_fsys;
    u8    is_open;
};

struct prov_linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

#if !defined(HOST_TEST) && !defined(__APPLE__)
#define PROV_SEC(s) __attribute__((section(s), noinline, used))
#else
#define PROV_SEC(s) __attribute__((noinline))
#endif

void *prov_worker_main(void *arg);

#ifndef HOST_TEST
#if !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#endif
static const volatile struct prov_hdr H = {
    PROV_MAGIC, PROV_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, PROV_NROWS, 0u, 0u,
    PROV_MAGIC, PROV_PEER_TELEM_OFF
};

#define DATA()           ((volatile struct prov_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))

static inline i64 prov_sc(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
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

static void prov_sleep_ms(u32 ms) {
    struct { long sec; long nsec; } ts;
    ts.sec  = (long)(ms / 1000u);
    ts.nsec = (long)((ms % 1000u) * 1000000u);
    (void)prov_sc(PROV_NR_NANOSLEEP, (long)&ts, 0L, 0L, 0L, 0L, 0L);
}

static u64 prov_utc_epoch(u64 *out_nsec) {
    struct { long sec; long nsec; } tm;
    tm.sec = 0L; tm.nsec = 0L;
    if (prov_sc(PROV_NR_CLOCK_GETTIME, 0L /* CLOCK_REALTIME */, (long)&tm, 0L, 0L, 0L, 0L) != 0) {
        if (out_nsec) *out_nsec = 0ULL;
        return 0ULL;
    }
    if (out_nsec) *out_nsec = (tm.nsec >= 0L) ? (u64)tm.nsec : 0ULL;
    return (tm.sec >= 0L) ? (u64)tm.sec : 0ULL;
}

static void prov_mono_clock(u64 *out_sec, u64 *out_nsec) {
    struct { long sec; long nsec; } tm;
    tm.sec = 0L; tm.nsec = 0L;
    if (prov_sc(PROV_NR_CLOCK_GETTIME, 1L /* CLOCK_MONOTONIC */, (long)&tm, 0L, 0L, 0L, 0L) == 0) {
        *out_sec  = (tm.sec  >= 0L) ? (u64)tm.sec  : 0ULL;
        *out_nsec = (tm.nsec >= 0L) ? (u64)tm.nsec : 0ULL;
    } else {
        *out_sec = 0ULL; *out_nsec = 0ULL;
    }
}

static int prov_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; ++i) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static void *prov_safe_dlsym(const char *sym) {
    if (H.base < 0x10000ULL) return (void *)0;
    if (!prov_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return (void *)0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return (void *)0;
    return APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, sym);
}

static int prov_camera_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!prov_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    return 1;
}

static u32 prov_read_u32_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!prov_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return *(const volatile u32 *)(H.base + ram_off);
}

static u32 prov_read_u8_getter(u64 fn_off, const u32 *sig, u64 ram_off, u32 defv) {
    if (!prov_prologue_ok(H.base, fn_off, sig, 5u)) return defv;
    return (u32)(*(const volatile u8 *)(H.base + ram_off));
}

static u32 prov_read_sysmode(void) {
    return prov_read_u32_getter(APPFW_GETTER_SYSMODE, G_SYSMODE, APPFW_SYSMODE_OFF, 2u);
}

static u32 prov_read_rec_status(void) {
    u32 st = prov_read_u32_getter(APPFW_GETTER_REC_MASTER, G_REC_MASTER, APPFW_REC_MASTER_OFF, 0u);
    if (st >= 1u && st <= 3u) return st;
    st = prov_read_u32_getter(APPFW_GETTER_REC_PROCAM, G_REC_PROCAM, APPFW_REC_PROCAM_OFF, 0u);
    return (st >= 1u && st <= 3u) ? st : 0u;
}

static u32 prov_read_still_busy(void) {
    if (prov_read_u8_getter(APPFW_GETTER_STILL_STAT, G_STILL_STAT, APPFW_STILL_STAT_OFF, 0u) != 0u) return 1u;
    if (prov_read_u32_getter(APPFW_GETTER_STILL_WR_S1, G_STILL_WR_S1, APPFW_STILL_WR_S1_OFF, 0u) != 0u) return 1u;
    return 0u;
}

static int prov_should_yield(volatile struct prov_data *d, int allow_playback) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 1;
    if (prov_read_rec_status() != 0u) {
        d->rec_yields++;
        d->err = PROV_ERR_PREEMPT;
        return 1;
    }
    if (!allow_playback && prov_read_sysmode() == 4u) {
        d->playback_yields++;
        d->err = PROV_ERR_PREEMPT;
        return 1;
    }
    return 0;
}

__attribute__((noinline))
static void prov_request_redraw(volatile struct prov_data *d) {
    if (H.base < 0x10000ULL) return;
    if (!prov_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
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

static void prov_emit_toast(volatile struct prov_data *d, const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL && msg && msg[0] != '\0') {
        (void)ux_post_toast(H.base, PROV_UX_SRC_ID, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
        prov_request_redraw(d);
    }
}

static int prov_parse_hex_u64(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    int n = 0;
    for (;; ++p, ++n) {
        char c = *p;
        u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4u) | (u64)d;
    }
    *pp = p;
    *out = v;
    return n;
}

static int prov_buf_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = prov_strlen(suf);
    if (n < w) return 0;
    for (u32 i = 0u; i < w; ++i) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline))
static u64 prov_find_so_base(const char *suffix) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = prov_sc(PROV_NR_OPENAT, PROV_AT_FDCWD, (long)s_maps, PROV_O_RDONLY, 0L, 0L, 0L);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        i64 r = prov_sc(PROV_NR_READ, (long)fd, (long)rbuf, (long)sizeof(rbuf), 0L, 0L, 0L);
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; ++i) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && prov_buf_ends_with(line, ln, suffix)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (prov_parse_hex_u64(&p, &a) && *p++ == '-' && prov_parse_hex_u64(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, prov_parse_hex_u64(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u;
            over = 0;
        }
        if (found) break;
    }
    (void)prov_sc(PROV_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    return found;
}

static u64 prov_ensure_libobj(volatile struct prov_data *d) {
    if (d->libobj_base >= 0x10000ULL) return d->libobj_base;
    static const char s_lo[] = "/libObj.so";
    u64 b = prov_find_so_base(s_lo);
    if (b >= 0x10000ULL) d->libobj_base = b;
    return b;
}

/* Lazy bounded anonymous mmap scratch (~28 KB; 0 pages live when Off / L38!) */
__attribute__((noinline))
static prov_scratch_t *prov_alloc_scratch(volatile struct prov_data *d) {
    if (d->scratch_ptr >= 0x10000ULL) return (prov_scratch_t *)d->scratch_ptr;
    i64 p = prov_sc(PROV_NR_MMAP, 0L, (long)PROV_SCRATCH_MMAP_BYTES,
                    3L /* PROT_READ|PROT_WRITE */, 0x22L /* MAP_PRIVATE|MAP_ANON */, -1L, 0L);
    if ((p & 0xFFFL) != 0L || (u64)p >= 0xFFFFFFFFFFFFF000ULL || (u64)p < 0x10000ULL) {
        d->err = PROV_ERR_MMAP;
        return (prov_scratch_t *)0;
    }
    d->scratch_ptr = (u64)p;
    __atomic_store_n(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    return (prov_scratch_t *)(u64)p;
}

__attribute__((noinline))
static void prov_free_scratch(volatile struct prov_data *d) {
    u64 p = __atomic_exchange_n(&d->scratch_ptr, 0ULL, __ATOMIC_ACQ_REL);
    if (p >= 0x10000ULL) {
        (void)prov_sc(PROV_NR_MUNMAP, (long)p, (long)PROV_SCRATCH_MMAP_BYTES, 0L, 0L, 0L, 0L);
    }
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
}

/* Generate 32-byte Ed25519 seed via Linux SYS_getrandom(278) + clock_gettime SHA-512 fallback */
__attribute__((noinline))
static void prov_generate_seed(volatile struct prov_data *d, u8 seed_out[32]) {
    u8 raw[32];
    prov_zero(raw, 32u);
    i64 r = prov_sc(PROV_NR_GETRANDOM, (long)raw, 32L, 1L /* GRND_NONBLOCK */, 0L, 0L, 0L);
    if (r < 32) {
        i64 r2 = prov_sc(PROV_NR_GETRANDOM, (long)raw, 32L, 0L, 0L, 0L, 0L);
        if (r2 > r) r = r2;
    }
    u8 any_nz = 0u;
    if (r == 32) {
        for (u32 i = 0u; i < 32u; ++i) any_nz |= raw[i];
    }
    if (r == 32 && any_nz != 0u) {
        ed_copy(seed_out, raw, 32u);
        ed_wipe(raw, 32u);
        return;
    }
    u64 rt_ns = 0ULL, mn_s = 0ULL, mn_ns = 0ULL;
    u64 rt_s  = prov_utc_epoch(&rt_ns);
    prov_mono_clock(&mn_s, &mn_ns);
    d->rng_salt ^= ((u64)d->ticks << 32u) ^ ((u64)d->key_rotations << 16u) ^ H.base ^ H.data;
    prov_mix_fallback_seed(raw, (r > 0) ? (u32)r : 0u,
                           rt_s, rt_ns, mn_s, mn_ns,
                           d->rng_salt, (u64)(uintptr_t)seed_out,
                           seed_out);
    ed_wipe(raw, 32u);
}

/* =========================================================================
 * Strict 0-NAND Ver. 2.01 libInfraFsys.so SD Layer (fsys_sd_common.h!)
 * ========================================================================= */
__attribute__((noinline))
static void prov_fsys_init(volatile struct prov_data *d) {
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
    for (u32 i = 0u; i < 14u; ++i) {
        void *fn = prov_safe_dlsym(prov_zstr_nth(syms_z, i));
        if (!fn && plt_offs[i] != 0u) {
            fn = fsys_cmn_plt_fallback(H.base, rdy, (u64)plt_offs[i], (u64)got_offs[i]);
        }
        d->fsys_fn[i] = fn;
    }
    d->fsys_avail = (d->fsys_fn[1] && d->fsys_fn[2] && d->fsys_fn[3] &&
                     d->fsys_fn[4] && d->fsys_fn[5] && d->fsys_fn[6] && d->fsys_fn[7] &&
                     d->fsys_fn[8] && d->fsys_fn[12]) ? 1u : 0u;
    d->fsys_inited = 1u;
}

__attribute__((noinline))
static const char *prov_find_sd_root(volatile struct prov_data *d) {
    prov_fsys_init(d);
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
        if (drv == '\0') return (const char *)0; /* FAIL CLOSED: 0 NAND! */
        d->sd_root_buf[0] = drv;
        d->sd_root_buf[1] = ':';
        d->sd_root_buf[2] = '\0';
        return (const char *)d->sd_root_buf;
    }
    /* POSIX fallback strictly ONLY when libInfraFsys.so absent (QEMU bench) */
    static const char cands_z[] = "/mnt/sd\0/mnt/sd0\0/mnt/sd1\0";
    for (u32 i = 0u; i < 3u; ++i) {
        const char *c = prov_zstr_nth(cands_z, i);
        i64 fd = prov_sc(PROV_NR_OPENAT, PROV_AT_FDCWD, (long)c, PROV_O_RDONLY | PROV_O_DIRECTORY, 0L, 0L, 0L);
        if (fd >= 0) {
            (void)prov_sc(PROV_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
            prov_copy((void *)d->sd_root_buf, c, prov_strlen(c) + 1u);
            return (const char *)d->sd_root_buf;
        }
    }
    return (const char *)0;
}

static int prov_sd_open_ro(volatile struct prov_data *d, const char *path, struct prov_sd_file *out) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= PROV_MAX_OPEN_FDS) { d->err = PROV_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, PROV_FSYS_O_RDONLY) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = prov_sc(PROV_NR_OPENAT, PROV_AT_FDCWD, (long)path, PROV_O_RDONLY, 0L, 0L, 0L);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

static int prov_sd_open_wr_new(volatile struct prov_data *d, const char *path, struct prov_sd_file *out) {
    out->fh = (void *)0; out->fd = -1; out->is_fsys = 0u; out->is_open = 0u;
    if (d->open_fds >= PROV_MAX_OPEN_FDS) { d->err = PROV_ERR_FD_LIMIT; return 0; }
    if (d->fsys_avail) {
        void *h = (void *)0;
        if (((int (*)(const char *, void **, u32))d->fsys_fn[4])(path, &h, PROV_FSYS_O_WR_NEW) != 0 || !h) return 0;
        out->fh = h; out->is_fsys = 1u; out->is_open = 1u;
    } else {
        i64 fd = prov_sc(PROV_NR_OPENAT, PROV_AT_FDCWD, (long)path, PROV_O_WR_NEW, 0644L, 0L, 0L);
        if (fd < 0) return 0;
        out->fd = (int)fd; out->is_open = 1u;
    }
    u32 cur = __atomic_add_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
    if (cur > d->peak_open_fds) d->peak_open_fds = cur;
    return 1;
}

static void prov_sd_close(volatile struct prov_data *d, struct prov_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) (void)((int (*)(void *))d->fsys_fn[5])(f->fh);
    else            (void)prov_sc(PROV_NR_CLOSE, (long)f->fd, 0L, 0L, 0L, 0L, 0L);
    f->fh = (void *)0; f->fd = -1; f->is_open = 0u;
    if (d->open_fds > 0u) __atomic_sub_fetch(&d->open_fds, 1u, __ATOMIC_RELAXED);
}

static i64 prov_sd_file_size(volatile struct prov_data *d, struct prov_sd_file *f) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        if (((int (*)(void *, i64, int, u64 *))d->fsys_fn[8])(f->fh, 0, 2, &pos) != 0) return -1;
        return (i64)pos;
    }
    return prov_sc(PROV_NR_LSEEK, (long)f->fd, 0L, 2L, 0L, 0L, 0L);
}

static int prov_sd_seek_start(volatile struct prov_data *d, struct prov_sd_file *f) {
    if (!f || !f->is_open) return 0;
    if (f->is_fsys) {
        u64 pos = 0ULL;
        return (((int (*)(void *, i64, int, u64 *))d->fsys_fn[8])(f->fh, 0, 0, &pos) == 0) ? 1 : 0;
    }
    return (prov_sc(PROV_NR_LSEEK, (long)f->fd, 0L, 0L, 0L, 0L, 0L) == 0) ? 1 : 0;
}

static i64 prov_sd_read(volatile struct prov_data *d, struct prov_sd_file *f, void *buf, u32 len) {
    if (!f || !f->is_open) return -1;
    if (f->is_fsys) {
        return (i64)((int (*)(void *, void *, int))d->fsys_fn[6])(f->fh, buf, (int)len);
    }
    return prov_sc(PROV_NR_READ, (long)f->fd, (long)buf, (long)len, 0L, 0L, 0L);
}

static int prov_sd_write_exact(volatile struct prov_data *d, struct prov_sd_file *f, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 done = 0u;
    while (done < len) {
        if (f->is_fsys) {
            int w = ((int (*)(void *, const void *, int))d->fsys_fn[7])(f->fh, p + done, (int)(len - done));
            if (w <= 0) return 0;
            done += (u32)w;
        } else {
            i64 w = prov_sc(PROV_NR_WRITE, (long)f->fd, (long)(p + done), (long)(len - done), 0L, 0L, 0L);
            if (w <= 0) return 0;
            done += (u32)w;
        }
    }
    return 1;
}

static void prov_sd_flush(volatile struct prov_data *d, struct prov_sd_file *f) {
    if (!f || !f->is_open) return;
    if (f->is_fsys) { if (d->fsys_fn[9]) (void)((int (*)(void *))d->fsys_fn[9])(f->fh); }
    else            (void)prov_sc(PROV_NR_FSYNC, (long)f->fd, 0L, 0L, 0L, 0L, 0L);
}

static void prov_sd_flush_vol(volatile struct prov_data *d) {
    if (d->fsys_avail && d->fsys_fn[10] && d->fsys_drv != 0u) {
        (void)((int (*)(char))d->fsys_fn[10])((char)d->fsys_drv);
    }
}

static void prov_sd_mkdir(volatile struct prov_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[11]) (void)((int (*)(const char *))d->fsys_fn[11])(path);
    } else {
        (void)prov_sc(PROV_NR_MKDIRAT, PROV_AT_FDCWD, (long)path, 0755L, 0L, 0L, 0L);
    }
}

static void prov_sd_remove(volatile struct prov_data *d, const char *path) {
    if (d->fsys_avail) {
        if (d->fsys_fn[13]) (void)((int (*)(const char *))d->fsys_fn[13])(path);
    } else {
        (void)prov_sc(PROV_NR_UNLINKAT, PROV_AT_FDCWD, (long)path, 0L, 0L, 0L, 0L);
    }
}

/* Ver. 2.01 contract: Fsys_Rename takes BASENAME ONLY as arg 2! */
static int prov_sd_write_atomic(volatile struct prov_data *d,
                                const char *tmp_path, const char *dst_path,
                                const void *buf, u32 len) {
    struct prov_sd_file wf;
    if (!prov_sd_open_wr_new(d, tmp_path, &wf)) return 0;
    int ok = prov_sd_write_exact(d, &wf, buf, len);
    if (ok) prov_sd_flush(d, &wf);
    prov_sd_close(d, &wf);
    if (!ok) {
        prov_sd_remove(d, tmp_path);
        return 0;
    }
    if (d->fsys_avail) {
        const char *base = prov_basename_only(dst_path);
        if (!base) { prov_sd_remove(d, tmp_path); return 0; }
        int rc = ((int (*)(const char *, const char *))d->fsys_fn[12])(tmp_path, base);
        if (rc != 0) {
            prov_sd_remove(d, dst_path);
            rc = ((int (*)(const char *, const char *))d->fsys_fn[12])(tmp_path, base);
        }
        if (rc != 0) {
            prov_sd_remove(d, tmp_path);
            return 0;
        }
        prov_sd_flush_vol(d);
        return 1;
    }
    if (prov_sc(PROV_NR_RENAMEAT, PROV_AT_FDCWD, (long)tmp_path, PROV_AT_FDCWD, (long)dst_path, 0L, 0L) != 0) {
        prov_sd_remove(d, tmp_path);
        return 0;
    }
    return 1;
}

static int prov_sd_file_exists(volatile struct prov_data *d, const char *path) {
    struct prov_sd_file f;
    if (!prov_sd_open_ro(d, path, &f)) return 0;
    prov_sd_close(d, &f);
    return 1;
}

static i64 prov_sd_stat_size(volatile struct prov_data *d, const char *path) {
    struct prov_sd_file f;
    if (!prov_sd_open_ro(d, path, &f)) return -1;
    i64 sz = prov_sd_file_size(d, &f);
    prov_sd_close(d, &f);
    return sz;
}

typedef void (*prov_dir_cb_t)(prov_scratch_t *sc, const char *name, u8 is_dir, u32 mode);

__attribute__((noinline))
static void prov_sd_foreach_dir(volatile struct prov_data *d, prov_scratch_t *sc,
                                const char *dir_path, prov_dir_cb_t cb, u32 mode) {
    if (!dir_path || !cb || !sc) return;
    if (d->fsys_avail) {
        char pat[128];
        static const char s_star[] = "*";
        if (prov_join_path(pat, (u32)sizeof(pat), dir_path, s_star) == 0u) return;
        u8 *fctx = sc->dir_io.fsys_find_ctx;
        prov_zero(fctx, PROV_FSYS_FIND_CTX_BYTES);
        if (((int (*)(const char *, u8, void *))d->fsys_fn[2])(pat, PROV_FSYS_ATTR_ALL, fctx) == 0) {
            for (u32 g = 0u; g < 4096u; ++g) {
                const char *nm = *(const char * const *)(const void *)(fctx + 0x00u);
                u8 is_dir = ((fctx[0x26u] & 0x10u) != 0u) ? 1u : 0u;
                if (nm && nm[0] != '\0') cb(sc, nm, is_dir, mode);
                if (((int (*)(void *))d->fsys_fn[3])(fctx) != 0) break;
            }
        }
        return;
    }
    i64 fd = prov_sc(PROV_NR_OPENAT, PROV_AT_FDCWD, (long)dir_path, PROV_O_RDONLY | PROV_O_DIRECTORY, 0L, 0L, 0L);
    if (fd < 0) return;
    for (;;) {
        i64 nr = prov_sc(PROV_NR_GETDENTS64, (long)fd, (long)sc->dir_io.dirent_buf, 4096L, 0L, 0L, 0L);
        if (nr <= 0) break;
        i64 pos = 0;
        while (pos < nr) {
            const struct prov_linux_dirent64 *de = (const struct prov_linux_dirent64 *)(sc->dir_io.dirent_buf + pos);
            if (de->d_reclen == 0u) break;
            cb(sc, de->d_name, (de->d_type == 4u) ? 1u : 0u, mode);
            pos += (i64)de->d_reclen;
        }
    }
    (void)prov_sc(PROV_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
}

static void prov_cb_newest_dcim_dir(prov_scratch_t *sc, const char *name, u8 is_dir, u32 mode) {
    (void)mode;
    if (!is_dir || !prov_is_dcim_folder(name)) return;
    if (sc->scan_dir_best[0] == '\0' || prov_strcmp_ascii(name, sc->scan_dir_best) > 0) {
        prov_copy(sc->scan_dir_best, name, prov_strlen(name) + 1u);
    }
}

static void prov_cb_newest_media_file(prov_scratch_t *sc, const char *name, u8 is_dir, u32 mode) {
    if (is_dir || !prov_is_signable_media(name, mode)) return;
    if (prov_strlen(name) >= (u32)sizeof(sc->scan_file_best)) return;
    if (sc->scan_file_best[0] == '\0' || prov_strcmp_ascii(name, sc->scan_file_best) > 0) {
        prov_copy(sc->scan_file_best, name, prov_strlen(name) + 1u);
    }
}

/* =========================================================================
 * Key Management (<drv>:/PRIVATE/CINEMALAB/PROV.KEY + PROV_PUB.KEY)
 * ========================================================================= */
__attribute__((noinline))
static int prov_ensure_key(volatile struct prov_data *d, prov_scratch_t *sc, int force_rotate) {
    if (!force_rotate && d->key_loaded) return 1;
    const char *root = prov_find_sd_root(d);
    if (!root) { d->err = PROV_ERR_NO_SD; return 0; }

    static const char s_priv[] = "PRIVATE";
    static const char s_clab[] = "PRIVATE/CINEMALAB";
    static const char s_key[]  = "PROV.KEY";
    static const char s_ktmp[] = "PROV.KEY.TMP";
    static const char s_pub[]  = "PROV_PUB.KEY";
    static const char s_ptmp[] = "PROV_PUB.KEY.TMP";

    if (prov_join_path(sc->dir_a, (u32)sizeof(sc->dir_a), root, s_priv) == 0u) return 0;
    if (prov_join_path(sc->dir_b, (u32)sizeof(sc->dir_b), root, s_clab) == 0u) return 0;
    prov_sd_mkdir(d, sc->dir_a);
    prov_sd_mkdir(d, sc->dir_b);

    if (prov_join_path(sc->key_path, (u32)sizeof(sc->key_path), sc->dir_b, s_key) == 0u) return 0;
    if (prov_join_path(sc->pub_path, (u32)sizeof(sc->pub_path), sc->dir_b, s_pub) == 0u) return 0;

    u8 seed[32], pk[32];
    int loaded = 0;
    if (!force_rotate) {
        struct prov_sd_file kf;
        if (prov_sd_open_ro(d, sc->key_path, &kf)) {
            i64 r = prov_sd_read(d, &kf, seed, 32u);
            prov_sd_close(d, &kf);
            if (r == 32) {
                u8 nz = 0u;
                for (u32 i = 0u; i < 32u; ++i) nz |= seed[i];
                if (nz != 0u) loaded = 1;
            }
        }
    }

    int rotated = 0;
    if (!loaded) {
        prov_generate_seed(d, seed);
        if (prov_join_path(sc->tmp_path, (u32)sizeof(sc->tmp_path), sc->dir_b, s_ktmp) == 0u) {
            ed_wipe(seed, 32u);
            return 0;
        }
        if (!prov_sd_write_atomic(d, sc->tmp_path, sc->key_path, seed, 32u)) {
            ed_wipe(seed, 32u);
            d->err = PROV_ERR_KEY_IO;
            return 0;
        }
        rotated = 1;
    }

    ed25519_publickey(seed, pk);
    ed_copy((void *)d->seed, seed, 32u);
    ed_copy((void *)d->pubkey, pk, 32u);
    ed_wipe(seed, 32u);
    __atomic_store_n(&d->key_loaded, 1u, __ATOMIC_RELEASE);

    /* Export 64-hex public key whenever rotated or missing */
    if (rotated || !prov_sd_file_exists(d, sc->pub_path)) {
        char pub_txt[66];
        prov_hex_encode(pk, 32u, pub_txt);
        pub_txt[64] = '\n';
        pub_txt[65] = '\0';
        if (prov_join_path(sc->tmp_path, (u32)sizeof(sc->tmp_path), sc->dir_b, s_ptmp) != 0u) {
            (void)prov_sd_write_atomic(d, sc->tmp_path, sc->pub_path, pub_txt, 65u);
        }
    }
    if (rotated) d->key_rotations++;
    return 1;
}

/* =========================================================================
 * Streaming SHA-256 (16 KB chunks) + Canonical Ed25519 Sign & Verify
 * ========================================================================= */
__attribute__((noinline))
static int prov_stream_sha256_file(volatile struct prov_data *d, prov_scratch_t *sc,
                                   const char *media_path, int allow_playback,
                                   u64 *out_size, u8 out_sha[32]) {
    struct prov_sd_file mf;
    if (!prov_sd_open_ro(d, media_path, &mf)) { d->err = PROV_ERR_HASH_IO; return 0; }
    i64 fsz = prov_sd_file_size(d, &mf);
    if (fsz < 0 || !prov_sd_seek_start(d, &mf)) {
        prov_sd_close(d, &mf);
        d->err = PROV_ERR_HASH_IO;
        return 0;
    }

    ed_sha256_ctx ctx;
    ed_sha256_init(&ctx);
    u64 total = 0ULL;
    u64 want  = (u64)fsz;
    int ok = 1;
    while (total < want) {
        if (prov_should_yield(d, allow_playback)) { ok = 0; break; }
        u64 rem = want - total;
        u32 req = (rem > (u64)PROV_IO_CHUNK_BYTES) ? PROV_IO_CHUNK_BYTES : (u32)rem;
        i64 r = prov_sd_read(d, &mf, sc->io_buf, req);
        if (r <= 0) { ok = 0; break; }
        ed_sha256_update(&ctx, sc->io_buf, (size_t)r);
        total += (u64)r;
    }
    prov_sd_close(d, &mf);
    if (!ok || total != want) {
        ed_wipe(&ctx, sizeof(ctx));
        if (d->err == PROV_ERR_NONE) d->err = PROV_ERR_HASH_IO;
        return 0;
    }
    ed_sha256_final(&ctx, out_sha);
    *out_size = want;
    return 1;
}

static int prov_make_sidecar_paths(prov_scratch_t *sc, const char *media_path) {
    static const char s_suf[] = ".prov.json";
    static const char s_tmp[] = ".prov.tmp";
    u32 lm = prov_strlen(media_path);
    if (lm == 0u || lm + 12u >= (u32)sizeof(sc->sc_path)) return 0;
    prov_copy(sc->sc_path, media_path, lm + 1u);
    if (prov_append_str(sc->sc_path, (u32)sizeof(sc->sc_path), lm, s_suf) == 0u) return 0;
    prov_copy(sc->tmp_path, media_path, lm + 1u);
    if (prov_append_str(sc->tmp_path, (u32)sizeof(sc->tmp_path), lm, s_tmp) == 0u) return 0;
    return 1;
}

__attribute__((noinline))
static int prov_sign_media_file(volatile struct prov_data *d, prov_scratch_t *sc,
                                const char *media_path, int allow_playback) {
    if (!prov_ensure_key(d, sc, 0)) return 0;
    const char *fname = prov_basename_only(media_path);
    if (!fname || !prov_is_safe_media_name(fname)) return 0;
    if (!prov_make_sidecar_paths(sc, media_path)) return 0;

    u64 fsz = 0ULL;
    u8 sha[32], sig[64], seed_loc[32], pk_loc[32];
    if (!prov_stream_sha256_file(d, sc, media_path, allow_playback, &fsz, sha)) return 0;

    u64 utc = prov_utc_epoch((u64 *)0);
    ed_copy(seed_loc, (const void *)d->seed, 32u);
    ed_copy(pk_loc,   (const void *)d->pubkey, 32u);
    u32 slen = prov_sign_and_build_sidecar(sc->sidecar_buf, PROV_SIDECAR_CAP,
                                           sc->claim_buf, PROV_CLAIM_CAP,
                                           seed_loc, pk_loc,
                                           fname, fsz, sha, utc, sig);
    ed_wipe(seed_loc, 32u);
    if (slen == 0u) { d->err = PROV_ERR_SIDECAR_IO; return 0; }

    if (!prov_sd_write_atomic(d, sc->tmp_path, sc->sc_path, sc->sidecar_buf, slen)) {
        d->err = PROV_ERR_SIDECAR_IO;
        return 0;
    }

    prov_copy((void *)d->last_signed_path, media_path, prov_strlen(media_path) + 1u);
    prov_copy((void *)d->last_signed_sidecar, sc->sc_path, prov_strlen(sc->sc_path) + 1u);
    d->last_signed_size = fsz;
    d->signed_cnt++;
    d->err = PROV_ERR_NONE;

    static const char s_signed[] = "PROVENANCE \xc2\xb7 SIGNED (ED25519)";
    prov_emit_toast(d, s_signed, UX_PRIO_ACTION, UX_ACCENT_TEAL, 1800u);
    return 1;
}

__attribute__((noinline))
static int prov_discover_newest_media(volatile struct prov_data *d, prov_scratch_t *sc,
                                      u32 mode, int only_unsigned) {
    const char *root = prov_find_sd_root(d);
    if (!root) { d->err = PROV_ERR_NO_SD; return 0; }

    static const char s_dcim[] = "DCIM";
    static const char s_clip[] = "M4ROOT/CLIP";

    /* 1. Scan DCIM/<newest camera folder> for newest still */
    sc->cand_path[0] = '\0';
    if (prov_join_path(sc->dir_a, (u32)sizeof(sc->dir_a), root, s_dcim) != 0u) {
        sc->scan_dir_best[0] = '\0';
        prov_sd_foreach_dir(d, sc, sc->dir_a, prov_cb_newest_dcim_dir, mode);
        if (sc->scan_dir_best[0] != '\0' &&
            prov_join_path(sc->dir_b, (u32)sizeof(sc->dir_b), sc->dir_a, sc->scan_dir_best) != 0u) {
            sc->scan_file_best[0] = '\0';
            prov_sd_foreach_dir(d, sc, sc->dir_b, prov_cb_newest_media_file, PROV_ROW_STILLS);
            if (sc->scan_file_best[0] != '\0' &&
                prov_join_path(sc->cand_path, (u32)sizeof(sc->cand_path), sc->dir_b, sc->scan_file_best) != 0u) {
                if (!only_unsigned) {
                    if (mode == PROV_ROW_STILLS) return 1;
                    /* In ALL / SIGN_NOW: prefer unsigned still first; if already signed, also check video */
                    if (prov_make_sidecar_paths(sc, sc->cand_path) && !prov_sd_file_exists(d, sc->sc_path)) {
                        return 1;
                    }
                } else {
                    if (prov_make_sidecar_paths(sc, sc->cand_path) && !prov_sd_file_exists(d, sc->sc_path)) {
                        return 1;
                    }
                    sc->cand_path[0] = '\0';
                }
            }
        }
    }

    /* 2. Scan M4ROOT/CLIP for newest video when mode == ALL or SIGN_NOW */
    if (mode == PROV_ROW_ALL || mode == PROV_ROW_SIGN_NOW) {
        if (prov_join_path(sc->dir_a, (u32)sizeof(sc->dir_a), root, s_clip) != 0u) {
            sc->scan_file_best[0] = '\0';
            prov_sd_foreach_dir(d, sc, sc->dir_a, prov_cb_newest_media_file, PROV_ROW_ALL);
            if (sc->scan_file_best[0] != '\0') {
                char vpath[160];
                if (prov_join_path(vpath, (u32)sizeof(vpath), sc->dir_a, sc->scan_file_best) != 0u) {
                    if (prov_make_sidecar_paths(sc, vpath) &&
                        (!only_unsigned || !prov_sd_file_exists(d, sc->sc_path))) {
                        if (!only_unsigned && sc->cand_path[0] != '\0' && prov_sd_file_exists(d, sc->sc_path)) {
                            return 1; /* Keep still fallback if video also already signed */
                        }
                        prov_copy(sc->cand_path, vpath, prov_strlen(vpath) + 1u);
                        return 1;
                    }
                }
            }
        }
    }

    return (sc->cand_path[0] != '\0') ? 1 : 0;
}

__attribute__((noinline))
static void prov_verify_last_sidecar(volatile struct prov_data *d, prov_scratch_t *sc) {
    char mpath[160], spath[192];
    mpath[0] = '\0';
    spath[0] = '\0';

    if (d->last_signed_path[0] != '\0' && d->last_signed_sidecar[0] != '\0') {
        prov_copy(mpath, (const void *)d->last_signed_path, prov_strlen((const char *)d->last_signed_path) + 1u);
        prov_copy(spath, (const void *)d->last_signed_sidecar, prov_strlen((const char *)d->last_signed_sidecar) + 1u);
    } else if (prov_discover_newest_media(d, sc, PROV_ROW_SIGN_NOW, 0) &&
               prov_make_sidecar_paths(sc, sc->cand_path) &&
               prov_sd_file_exists(d, sc->sc_path)) {
        prov_copy(mpath, sc->cand_path, prov_strlen(sc->cand_path) + 1u);
        prov_copy(spath, sc->sc_path, prov_strlen(sc->sc_path) + 1u);
    }

    if (mpath[0] == '\0' || spath[0] == '\0') {
        d->err = PROV_ERR_NO_SIDECAR;
        static const char s_nosc[] = "PROVENANCE \xc2\xb7 NO SIDECAR FOUND";
        prov_emit_toast(d, s_nosc, UX_PRIO_INFO, UX_ACCENT_SLATE, 1600u);
        return;
    }

    struct prov_sd_file sf;
    if (!prov_sd_open_ro(d, spath, &sf)) {
        d->err = PROV_ERR_NO_SIDECAR;
        static const char s_nosc2[] = "PROVENANCE \xc2\xb7 NO SIDECAR FOUND";
        prov_emit_toast(d, s_nosc2, UX_PRIO_INFO, UX_ACCENT_SLATE, 1600u);
        return;
    }
    i64 slen = prov_sd_read(d, &sf, sc->verify_buf, PROV_VERIFY_BUF_CAP - 1u);
    prov_sd_close(d, &sf);
    if (slen <= 0) {
        d->verified_fail_cnt++;
        d->err = PROV_ERR_VERIFY_FAIL;
        static const char s_bad1[] = "PROVENANCE \xc2\xb7 TAMPERED / INVALID";
        prov_emit_toast(d, s_bad1, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        return;
    }
    sc->verify_buf[slen] = '\0';

    u64 actual_sz = 0ULL;
    u8 actual_sha[32];
    if (!prov_stream_sha256_file(d, sc, mpath, 1, &actual_sz, actual_sha)) {
        d->verified_fail_cnt++;
        d->err = PROV_ERR_VERIFY_FAIL;
        static const char s_bad2[] = "PROVENANCE \xc2\xb7 TAMPERED / INVALID";
        prov_emit_toast(d, s_bad2, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
        return;
    }

    int ok = prov_verify_sidecar_digest(sc->verify_buf, (u32)slen, actual_sz, actual_sha, (const u8 *)0);
    if (ok) {
        d->verified_ok_cnt++;
        d->err = PROV_ERR_NONE;
        static const char s_ok[] = "PROVENANCE \xc2\xb7 VERIFIED AUTHENTIC";
        prov_emit_toast(d, s_ok, UX_PRIO_ACTION, UX_ACCENT_TEAL, 2000u);
    } else {
        d->verified_fail_cnt++;
        d->err = PROV_ERR_VERIFY_FAIL;
        static const char s_bad3[] = "PROVENANCE \xc2\xb7 TAMPERED / INVALID";
        prov_emit_toast(d, s_bad3, UX_PRIO_WARN, UX_ACCENT_WARN, 2500u);
    }
}

/* =========================================================================
 * Strictly Lazy Background Worker (0 threads & 0 mmap when Off / L38!)
 * ========================================================================= */
PROV_SEC(".text.6worker")
void *prov_worker_main(void *arg) {
    (void)arg;
    volatile struct prov_data *d = DATA();
    __atomic_store_n(&d->worker_state, PROV_WORKER_RUNNING, __ATOMIC_RELEASE);
    d->worker_spawns++;

    for (;;) {
        if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) break;

        u32 mode       = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
        u32 do_sign    = __atomic_exchange_n(&d->req_sign_now,    0u, __ATOMIC_ACQ_REL);
        u32 do_rotate  = __atomic_exchange_n(&d->req_rotate_key,  0u, __ATOMIC_ACQ_REL);
        u32 do_verify  = __atomic_exchange_n(&d->req_verify_last, 0u, __ATOMIC_ACQ_REL);

        if (mode == PROV_ROW_OFF && !do_sign && !do_rotate && !do_verify) {
            prov_free_scratch(d);
            break;
        }

        prov_scratch_t *sc = prov_alloc_scratch(d);
        if (!sc) {
            prov_sleep_ms(250u);
            continue;
        }

        d->ticks++;
        d->last_sm = prov_read_sysmode();

        if (do_rotate) {
            if (prov_ensure_key(d, sc, 1)) {
                static const char s_krot[] = "PROVENANCE \xc2\xb7 KEY READY (ED25519)";
                prov_emit_toast(d, s_krot, UX_PRIO_ACTION, UX_ACCENT_CYAN, 1800u);
            } else {
                static const char s_kerr[] = "PROVENANCE \xc2\xb7 INSERT SD FOR KEY";
                prov_emit_toast(d, s_kerr, UX_PRIO_WARN, UX_ACCENT_WARN, 2000u);
            }
            __atomic_store_n(&d->display_row, mode, __ATOMIC_RELEASE);
            if (mode == PROV_ROW_OFF) { prov_free_scratch(d); break; }
            continue;
        }

        if (do_sign) {
            if (prov_read_rec_status() == 0u && prov_read_still_busy() == 0u) {
                if (prov_discover_newest_media(d, sc, PROV_ROW_SIGN_NOW, 0)) {
                    (void)prov_sign_media_file(d, sc, sc->cand_path, 1);
                } else {
                    d->err = PROV_ERR_NO_MEDIA;
                    static const char s_nom[] = "PROVENANCE \xc2\xb7 NO MEDIA FOUND";
                    prov_emit_toast(d, s_nom, UX_PRIO_INFO, UX_ACCENT_SLATE, 1600u);
                }
            }
            __atomic_store_n(&d->display_row, mode, __ATOMIC_RELEASE);
            if (mode == PROV_ROW_OFF) { prov_free_scratch(d); break; }
            continue;
        }

        if (do_verify) {
            prov_verify_last_sidecar(d, sc);
            __atomic_store_n(&d->display_row, mode, __ATOMIC_RELEASE);
            if (mode == PROV_ROW_OFF) { prov_free_scratch(d); break; }
            continue;
        }

        /* Active background auto-sign loop (mode == STILLS or ALL) */
        if (prov_read_rec_status() == 0u && prov_read_still_busy() == 0u && d->last_sm != 4u) {
            if (prov_discover_newest_media(d, sc, mode, 1)) {
                i64 sz = prov_sd_stat_size(d, sc->cand_path);
                if (sz > 0 && prov_barrier_observe((prov_stability_t *)&d->barrier, sc->cand_path, (u64)sz)) {
                    if (prov_sign_media_file(d, sc, sc->cand_path, 0)) {
                        prov_barrier_reset((prov_stability_t *)&d->barrier);
                    }
                }
            } else {
                prov_barrier_reset((prov_stability_t *)&d->barrier);
            }
        } else {
            prov_barrier_reset((prov_stability_t *)&d->barrier);
        }

        prov_sleep_ms(PROV_TICK_MS);
    }

    prov_free_scratch(d);
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, PROV_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

__attribute__((noinline))
static int prov_spawn_worker(void) {
    if (!prov_camera_ready()) return 0;
    static const char s_pt[] =
        "pthread_attr_init\0" "pthread_attr_setdetachstate\0"
        "pthread_attr_setstacksize\0" "pthread_attr_destroy\0"
        "pthread_create\0" "pthread_detach\0";
    pt_attr_init_t    p_ai = (pt_attr_init_t   )prov_safe_dlsym(prov_zstr_nth(s_pt, 0u));
    pt_attr_setint_t  p_ad = (pt_attr_setint_t )prov_safe_dlsym(prov_zstr_nth(s_pt, 1u));
    pt_attr_setint_t  p_as = (pt_attr_setint_t )prov_safe_dlsym(prov_zstr_nth(s_pt, 2u));
    pt_attr_destroy_t p_ax = (pt_attr_destroy_t)prov_safe_dlsym(prov_zstr_nth(s_pt, 3u));
    pt_create_t       p_pc = (pt_create_t      )prov_safe_dlsym(prov_zstr_nth(s_pt, 4u));
    pt_detach_tid_t   p_pd = (pt_detach_tid_t  )prov_safe_dlsym(prov_zstr_nth(s_pt, 5u));
    if (!p_pc) return 0;

    u64 tid = 0ULL, attr_buf[16];
    int rc = -1;
    if (p_ai && p_ad && p_ax) {
        prov_zero(attr_buf, (u32)sizeof(attr_buf));
        if (p_ai(attr_buf) == 0) {
            (void)p_ad(attr_buf, 1);
            if (p_as) (void)p_as(attr_buf, 65536);
            rc = p_pc(&tid, attr_buf, prov_worker_main, (void *)0);
            (void)p_ax(attr_buf);
        }
    } else {
        rc = p_pc(&tid, (const void *)0, prov_worker_main, (void *)0);
        if (rc == 0 && p_pd && tid) (void)p_pd(tid);
    }
    return (rc == 0) ? 1 : 0;
}

__attribute__((noinline))
static u32 prov_label_make(volatile struct prov_data *d) {
    static const char s_pm[] = "/proc/self/mem";
    u64 lb = prov_ensure_libobj(d);
    if (!lb) return 2u;
    if (!prov_prologue_ok(lb, LIBOBJ_INST, G_OBJ_INST, 7u) ||
        !prov_prologue_ok(lb, LIBOBJ_MKTEXT, G_OBJ_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < PROV_NLABELS; ++i) {
        u32 ca = *(const volatile u32 *)(H.base + PROV_LABELS[i].va_a);
        u32 cb = *(const volatile u32 *)(H.base + PROV_LABELS[i].va_b);
        if ((ca != PROV_LABELS[i].exp_a && (ca >> 24u) != 1u) ||
            (cb != PROV_LABELS[i].exp_b && (cb >> 24u) != 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[PROV_NLABELS];
    for (u32 i = 0u; i < PROV_NLABELS; ++i) {
        int id = mk((void *)table, PROV_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = prov_sc(PROV_NR_OPENAT, PROV_AT_FDCWD, (long)s_pm, PROV_O_RDWR, 0L, 0L, 0L);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < PROV_NLABELS; ++i) {
        volatile u32 v = ids[i];
        if (prov_sc(PROV_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + PROV_LABELS[i].va_a), 0L, 0L) != 4 ||
            prov_sc(PROV_NR_PWRITE64, (long)fd, (long)&v, 4L, (long)(H.base + PROV_LABELS[i].va_b), 0L, 0L) != 4) {
            rc = 5u;
            break;
        }
    }
    (void)prov_sc(PROV_NR_CLOSE, (long)fd, 0L, 0L, 0L, 0L, 0L);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}
#else
/* Host unit-test stubs for callback lifecycle verification */
extern struct prov_data g_prov_host_data;
#define DATA() ((volatile struct prov_data *)&g_prov_host_data)
static u32  prov_label_make(volatile struct prov_data *d) { (void)d; return 1u; }
static void prov_emit_toast(volatile struct prov_data *d, const char *m, u32 p, u32 a, u32 dur) {
    (void)d; (void)m; (void)p; (void)a; (void)dur;
}
static int  prov_spawn_worker(void) { return 1; }
static void prov_sleep_ms(u32 ms) { (void)ms; }
static void prov_free_scratch(volatile struct prov_data *d) {
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
}
#endif /* !HOST_TEST */

/* =========================================================================
 * Standard Ver. 2.01 Radio-List Menu Callbacks (0 eager threads/mmap!)
 * ========================================================================= */
PROV_SEC(".text.1avail")
u32 prov_avail(void) {
    volatile struct prov_data *d = DATA();
    if (d->label != 1u) d->label = prov_label_make(d);
    return 0u; /* Sony Ver. 2.01 ABI: 0 = ENABLED / AVAILABLE */
}

/* 100% LOCK-FREE prov_get(): 0 svc, 0 bl, 0 blr! Returns 0-based row idx (0..5). */
PROV_SEC(".text.2get")
u32 prov_get(void) {
    volatile struct prov_data *d = DATA();
    if (!d) return 0u;
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= PROV_NROWS) return st - 1u;
    u32 r = __atomic_load_n(&d->display_row, __ATOMIC_ACQUIRE);
    return (r < PROV_NROWS) ? r : 0u;
}

PROV_SEC(".text.3set")
u32 prov_set(u32 raw_val) {
    volatile struct prov_data *d = DATA();
    if (!d) return 1u;
    if (raw_val < PROV_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
    return 1u;
}

PROV_SEC(".text.4commit")
u32 prov_commit(u32 alias) {
    volatile struct prov_data *d = DATA();
    if (!d) return 0u;
    if (d->label != 1u) d->label = prov_label_make(d);
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    u32 idx = PROV_NROWS;
    for (u32 i = 0u; i < PROV_NROWS; ++i) {
        if (PROV_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= PROV_NROWS && st >= 1u && st <= PROV_NROWS) idx = st - 1u;
    if (idx >= PROV_NROWS) return 0u;

    d->commits++;
    d->last = PROV_ALIASES[idx];
    __atomic_store_n(&d->display_row, idx, __ATOMIC_RELEASE);

    if (idx == PROV_ROW_OFF) {
        __atomic_store_n(&d->mode, PROV_ROW_OFF, __ATOMIC_RELEASE);
        static const char s_off[] = "PROVENANCE \xc2\xb7 OFF";
        prov_emit_toast(d, s_off, UX_PRIO_ACTION, UX_ACCENT_SLATE, 1500u);
        return 1u; /* Strictly lazy: 0 threads spawned when Off! */
    }

    if (idx == PROV_ROW_STILLS) {
        __atomic_store_n(&d->mode, PROV_ROW_STILLS, __ATOMIC_RELEASE);
        static const char s_st[] = "PROVENANCE \xc2\xb7 STILLS AUTO-SIGN";
        prov_emit_toast(d, s_st, UX_PRIO_ACTION, UX_ACCENT_TEAL, 1600u);
    } else if (idx == PROV_ROW_ALL) {
        __atomic_store_n(&d->mode, PROV_ROW_ALL, __ATOMIC_RELEASE);
        static const char s_all[] = "PROVENANCE \xc2\xb7 ALL MEDIA AUTO-SIGN";
        prov_emit_toast(d, s_all, UX_PRIO_ACTION, UX_ACCENT_TEAL, 1600u);
    } else if (idx == PROV_ROW_SIGN_NOW) {
        __atomic_store_n(&d->req_sign_now, 1u, __ATOMIC_RELEASE);
    } else if (idx == PROV_ROW_ROTATE_KEY) {
        __atomic_store_n(&d->req_rotate_key, 1u, __ATOMIC_RELEASE);
    } else if (idx == PROV_ROW_VERIFY_LAST) {
        __atomic_store_n(&d->req_verify_last, 1u, __ATOMIC_RELEASE);
    }

    /* Lazily spawn worker ONLY on active mode or explicit one-shot action */
    __atomic_store_n(&d->shutdown, 0u, __ATOMIC_RELEASE);
    u32 ws = PROV_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &ws, PROV_WORKER_STARTING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (!prov_spawn_worker()) {
            __atomic_store_n(&d->worker_state, PROV_WORKER_STOPPED, __ATOMIC_RELEASE);
        }
    }
    return 1u;
}

PROV_SEC(".text.5cond")
u32 prov_cond(void) {
    volatile struct prov_data *d = DATA();
    if (d->label != 1u) d->label = prov_label_make(d);
    return 1u; /* Sony Ver. 2.01 ABI: 1 = VISIBLE */
}

PROV_SEC(".text.7putback")
u32 prov_putback(void) {
    volatile struct prov_data *d = DATA();
    if (!d) return 0u;
    __atomic_store_n(&d->mode, PROV_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->display_row, PROV_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u, __ATOMIC_RELEASE);
    for (u32 i = 0u; i < 25u; ++i) {
        if (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) == PROV_WORKER_STOPPED) break;
        prov_sleep_ms(10u);
    }
    prov_free_scratch(d);
    ed_wipe((void *)d->seed, 32u);
    __atomic_store_n(&d->key_loaded, 0u, __ATOMIC_RELEASE);
    return 0u;
}
