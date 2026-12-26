/*
 * rec_mag_block.c -- Wave 43 Track 1: Live Focus Magnifier During Active Movie Recording
 *                    (`rec_mag_c2_v1`, Default-ON Flagship `Tab 0 G01 #17`, Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) -- ARMv8.0-A Cortex-A53
 *
 * Exclusive Ver. 2.01 Resource Allocation (0 Collisions, 0 Live-Leaf Leaks, 0 NVRAM):
 *   - Donor Leaf : `0x05AB4BC8` (`didx=0x059F`, `grp=1425`, `sid=0x083D`, `np=0`,
 *                  `en9=0->1`, `scr=(0x02E1, 0x04B7)`, `fn90=1->0`, 4 native contiguous
 *                  rows `0x05997BD0..0x05997EA8`, aliases `4742..4745`, 0 RB-tree rebinds!)
 *   - AP RX Cave : `0x01654800..0x016549FF` (<= 512 B in dead `.rela.dyn` tail), hooking
 *                  `avail_697 @ 0x01BB60A0` (the SINGLE availability predicate shared by
 *                  Menu `0x020D`, Custom Key `0x054B`, Touch `scr0132`, & Resume `0x01B41BF0`).
 *   - NATV / UX  : `NATV_SRC_REC_MAG = 56u` (corner pill with `NATV_PF_SHOW_REC` in Row 2;
 *                  100% read-only `NATV_KIND_CARD_CENTER` CP 0x09->0x65 diagnostic in Row 3).
 *   - CP Probe   : Ephemeral 4096 B `libsencore.so` 100% READ-ONLY DMA (`dir == 0`, NEVER
 *                  `dir == 1`) with `scope_dmm_yield` (`DMYL`) handshake, sampling
 *                  `*(u32*)0x01A52AD4` ONLY in Row 3!
 *   - Safety     : 0 NVRAM, 0 NAND, 0 paid licenses, 0 ADRP, 0 ARMv8.1 LSE,
 *                  0 FP/SIMD, 0 ABS64/RELATIVE relocs, lock-free `rmag_get()`, clean L38 teardown!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "rec_mag_core.h"

typedef rmag_u8  u8;
typedef rmag_u16 u16;
typedef rmag_u32 u32;
typedef rmag_i32 i32;
typedef rmag_u64 u64;
typedef long long i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

typedef u64   (*sc_alloc_t)(u32 size, u32 *handle);
typedef u64   (*sc_free_t)(u32 handle);
typedef int   (*sc_ccache_t)(int dir, u64 addr, u32 size);
typedef u32   (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 size);

struct rmag_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[24];
};

#ifndef HOST_TEST
#include "rec_mag_pool.h"
#else
#define RMAG_NLABELS 5u
static const u32 RMAG_ALIASES[RMAG_NROWS] = { 4742u, 4743u, 4744u, 4745u };
#endif
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define RMAG_TOAST_STD_MS      1600u

#define RMAG_NR_OPENAT         56L
#define RMAG_NR_CLOSE          57L
#define RMAG_NR_READ           63L
#define RMAG_NR_PWRITE64       68L
#define RMAG_NR_NANOSLEEP      101L
#define RMAG_NR_MUNMAP         215L
#define RMAG_NR_MMAP           222L
#define RMAG_AT_FDCWD          (-100L)
#define RMAG_O_RDONLY          0L
#define RMAG_O_RDWR            2L

/* 64-byte RX block header pinned at +0x00 (discovered by rec_mag_cave.S via LEAF_VA + 0xA8!) */
struct rmag_hdr {
    u32 magic;        /* +0x00: 'RMAG' (0x47414D52) */
    u32 version;      /* +0x04: 1 */
    u64 base;         /* +0x08: appFw.so load base (filled by L37 loader) */
    u64 data;         /* +0x10: 4096 B RW data page (filled by L37 loader) */
    u32 e_avail;      /* +0x18: 0x40 (rmag_avail) */
    u32 e_get;        /* +0x1C: rmag_get (100% lock-free!) */
    u32 e_set;        /* +0x20: rmag_set */
    u32 e_commit;     /* +0x24: rmag_commit */
    u32 e_cond;       /* +0x28: rmag_cond */
    u32 nrows;        /* +0x2C: RMAG_NROWS (4) */
    u32 e_worker;     /* +0x30: rmag_worker_main */
    u32 e_haita_hook; /* +0x34: rmag_hook_avail_697 (invoked by rec_mag_cave.S!) */
    u32 e_teardown;   /* +0x38: rmag_teardown_sync (invoked by L38 loader!) */
    u32 pad0;         /* +0x3C */
};
_Static_assert(sizeof(struct rmag_hdr) == 64u, "rmag_hdr must be 64 B");
_Static_assert(__builtin_offsetof(struct rmag_hdr, base)         == 0x08u, "hdr.base");
_Static_assert(__builtin_offsetof(struct rmag_hdr, data)         == 0x10u, "hdr.data");
_Static_assert(__builtin_offsetof(struct rmag_hdr, e_avail)      == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct rmag_hdr, e_haita_hook) == 0x34u, "hdr.e_haita_hook");
_Static_assert(__builtin_offsetof(struct rmag_hdr, e_teardown)   == 0x38u, "hdr.e_teardown");

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct rmag_hdr H = {
    RMAG_MAGIC, RMAG_VERSION, 0ULL, 0ULL,
    0x40u, 0u, 0u, 0u, 0u, RMAG_NROWS, 0u, 0u, 0u, 0u
};

/* 4096 B volatile RW data page (first 11 words match Level 36/37/38 loader layout!) */
struct rmag_data {
    u32 staged;           /* +0x00: dw[0] */
    u32 gets;             /* +0x04: dw[1] */
    u32 commits;          /* +0x08: dw[2] */
    u32 last;             /* +0x0C: dw[3] */
    u32 label;            /* +0x10: dw[4] */
    u32 label_id;         /* +0x14: dw[5] */
    u32 err;              /* +0x18: dw[6] */
    u32 shutdown;         /* +0x1C: dw[7] (checked by rec_mag_cave.S!) */
    u32 worker_state;     /* +0x20: dw[8] (0=STOPPED, 1=STARTING, 2=RUNNING) */
    u32 mode;             /* +0x24: dw[9] (0=Off, 1=Auto, 2=Pill, 3=Probe; checked by cave!) */
    u32 teardown_done;    /* +0x28: dw[10] */
    u32 hook_calls;       /* +0x2C: dw[11] */
    u32 haita_lifts;      /* +0x30: dw[12] */
    u32 haita_fallbacks;  /* +0x34: dw[13] */
    u32 sq_refusals;      /* +0x38: dw[14] */
    u32 rec_stop_exits;   /* +0x3C: dw[15] */
    u32 probe_reads;      /* +0x40: dw[16] */
    u32 last_cp_state;    /* +0x44: dw[17] */
    u32 last_sysmode;     /* +0x48: dw[18] */
    u32 last_rec_status;  /* +0x4C: dw[19] */
    u32 last_smode;
    u32 last_focus_mag;
    u32 last_prm697_inh;
    u32 last_prm604_inh;
    u32 last_sid;
    u32 ticks;
    u32 worker_spawns;
    u32 worker_exits;
    u32 natv_pill_sig;
    u32 natv_card_active;
    u32 natv_action_seq;
    u32 probe_cp_ok;
    u32 probe_tick_div;
    rmag_sm_t sm;
    u64 libobj_base;
    u64 libsencore_base;
    u64 rec[2u * RMAG_NLABELS];
};
_Static_assert(__builtin_offsetof(struct rmag_data, shutdown)      == 0x1Cu, "d->shutdown @ 0x1C");
_Static_assert(__builtin_offsetof(struct rmag_data, worker_state)  == 0x20u, "d->worker_state @ 0x20");
_Static_assert(__builtin_offsetof(struct rmag_data, mode)          == 0x24u, "d->mode @ 0x24");
_Static_assert(__builtin_offsetof(struct rmag_data, teardown_done) == 0x28u, "d->teardown_done @ 0x28");
_Static_assert(sizeof(struct rmag_data) <= 4096u, "rmag_data fits in 4 KB page");

void *rmag_worker_main(void *arg);

#ifndef HOST_TEST
#define DATA()           ((volatile struct rmag_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))
#define RMAG_DSB_SY()    __asm__ volatile("dsb sy" ::: "memory")

static inline i64 rmag_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static void rmag_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)rmag_sc(RMAG_NR_NANOSLEEP, (i64)&ts, 0, 0, 0, 0, 0);
}

static int rmag_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static int rmag_cetus_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    return (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) >= 0x10000ULL) ? 1 : 0;
}

static int rmag_all_ap_prologues_ok(void) {
    if (!rmag_cetus_ready()) return 0;
    return rmag_prologue_ok(H.base, APPFW_SYSTEM_MODE,     G_SYSMODE,    5u) &&
           rmag_prologue_ok(H.base, APPFW_REC_STATUS_FN,   G_REC_STATUS, 5u) &&
           rmag_prologue_ok(H.base, APPFW_SHOOT_MODE_FN,   G_SHOOT_MODE, 5u) &&
           rmag_prologue_ok(H.base, APPFW_FOCUS_MAG_FN,    G_FOCUS_MAG,  5u) &&
           rmag_prologue_ok(H.base, APPFW_PRM_697_PROP_FN, G_PRM697_P,   5u) &&
           rmag_prologue_ok(H.base, APPFW_PRM_604_PROP_FN, G_PRM604_P,   5u) &&
           rmag_prologue_ok(H.base, APPFW_UVC_MODE_FN,     G_UVC_MODE,   5u);
}

static u32 rmag_read_active_sid(void) {
    if (H.base < 0x10000ULL) return 0x4B7u;
    if (!rmag_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR_GET, 8u) ||
        !rmag_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) {
        return 0x4B7u;
    }
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4B7u;
    return rmag_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2E8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static void rmag_capture_ap_snap(volatile struct rmag_data *d, rmag_snap_t *out) {
    out->mode         = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    out->shutdown     = __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE);
    out->cp_state     = d->last_cp_state;
    out->cp_valid     = d->probe_cp_ok;
    out->prologues_ok = (u32)rmag_all_ap_prologues_ok();
    if (out->prologues_ok) {
        out->sysmode        = *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
        out->rec_status     = *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
        out->smode          = *(const volatile u32 *)(H.base + APPFW_SHOOT_MODE_OFF);
        out->focus_mag_mode = *(const volatile u32 *)(H.base + APPFW_FOCUS_MAG_OFF);
        out->prm697_inh     = (u32)(*(const volatile u8 *)(H.base + APPFW_PRM_697_PROP_OFF + 0x14ULL));
        out->prm604_inh     = (u32)(*(const volatile u8 *)(H.base + APPFW_PRM_604_PROP_OFF + 0x14ULL));
        out->uvc_mode       = *(const volatile u32 *)(H.base + APPFW_UVC_MODE_OFF);
        out->active_sid     = rmag_read_active_sid();
    } else {
        out->sysmode        = 0u;
        out->rec_status     = 0u;
        out->smode          = 0u;
        out->focus_mag_mode = 0u;
        out->prm697_inh     = 1u;
        out->prm604_inh     = 1u;
        out->uvc_mode       = 1u; /* fail-closed! */
        out->active_sid     = 0x4B7u;
    }
}

static int rmag_parse_hex(const char **pp, u64 *out) {
    const char *p = *pp;
    u64 v = 0ULL;
    int n = 0;
    for (;; p++, n++) {
        char c = *p;
        u32 digit;
        if (c >= '0' && c <= '9') digit = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (u32)(c - 'a' + 10);
        else break;
        v = (v << 4u) | (u64)digit;
    }
    *pp = p;
    *out = v;
    return n;
}

static int rmag_line_ends_with(const char *s, u32 n, const char *suf) {
    u32 w = 0u;
    while (suf[w]) w++;
    if (n < w) return 0;
    for (u32 i = 0u; i < w; i++) {
        if (s[n - w + i] != suf[i]) return 0;
    }
    return 1;
}

static u64 rmag_find_lib_base(const char *suffix) {
    static const char s_maps[] = "/proc/self/maps";
    i64 fd = rmag_sc(RMAG_NR_OPENAT, RMAG_AT_FDCWD, (i64)(u64)s_maps, RMAG_O_RDONLY, 0, 0, 0);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;
    for (;;) {
        i64 r = rmag_sc(RMAG_NR_READ, fd, (i64)(u64)rbuf, (i64)sizeof(rbuf), 0, 0, 0);
        if (r <= 0) break;
        for (i64 i = 0; i < r && found == 0ULL; i++) {
            char c = rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            if (!over && rmag_line_ends_with(line, ln, suffix)) {
                const char *p = line;
                u64 a = 0ULL, b = 0ULL, foff = 0ULL;
                if (rmag_parse_hex(&p, &a) && *p++ == '-' && rmag_parse_hex(&p, &b) &&
                    *p++ == ' ' && p[0] == 'r' && p[2] == 'x' &&
                    p[4] == ' ' && (p += 5, rmag_parse_hex(&p, &foff)) && foff == 0ULL) {
                    found = a;
                }
            }
            ln = 0u;
            over = 0;
        }
        if (found != 0ULL) break;
    }
    (void)rmag_sc(RMAG_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    return found;
}

/* Ephemeral 4096 B 100% READ-ONLY CP DMA probe (`dir == 0`, NEVER writes CP!).
 * Used exclusively by Row 3 (`CP 0x09->0x65 Probe`) to read `*(u32*)0x01A52AD4`. */
static int rmag_cp_read_state_ro(volatile struct rmag_data *d, u32 *out_state) {
    static const char s_sc[]  = "/libsencore.so";
    static const char s_mem[] = "/dev/mem";
    if (!out_state) return 0;

    u64 sb = d->libsencore_base;
    if (sb < 0x10000ULL) {
        sb = rmag_find_lib_base(s_sc);
        if (sb >= 0x10000ULL) d->libsencore_base = sb;
    }
    if (sb < 0x10000ULL ||
        !rmag_prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) ||
        !rmag_prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) ||
        !rmag_prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) ||
        !rmag_prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        return 0;
    }

    sc_alloc_t  p_alloc  = (sc_alloc_t)(sb + LIBSC_ALLOC);
    sc_free_t   p_free   = (sc_free_t)(sb + LIBSC_FREE);
    sc_ccache_t p_ccache = (sc_ccache_t)(sb + LIBSC_CCACHE);
    sc_xfer_t   p_xfer   = (sc_xfer_t)(sb + LIBSC_XFER);

    int yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 handle = 0u;
    u64 phys = 0ULL;
    for (u32 r = 0u; r < 4u; r++) {
        phys = p_alloc(4096u, &handle);
        if (phys != 0ULL) break;
        rmag_sleep_ms(10u);
    }
    if (phys == 0ULL || (phys & 0x3FULL) != 0ULL ||
        phys < RMAG_AP_RAM_LO || phys + 4096ULL > RMAG_AP_RAM_HI) {
        if (phys != 0ULL) (void)p_free(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }

    i64 fd = rmag_sc(RMAG_NR_OPENAT, RMAG_AT_FDCWD, (i64)(u64)s_mem,
                     RMAG_O_RDONLY | 0x101000L /* O_RDONLY | O_SYNC */, 0, 0, 0);
    if (fd < 0) {
        (void)p_free(handle);
        if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
        return 0;
    }

    u64 lead   = phys & 0xFFFULL;
    u64 maplen = (lead + 4096ULL + 0xFFFULL) & ~0xFFFULL;
    i64 m = rmag_sc(RMAG_NR_MMAP, 0, (i64)maplen, 1L /* PROT_READ ONLY! */,
                    1L /* MAP_SHARED */, fd, (i64)(phys - lead));
    int ok = 0;
    if ((m & 0xFFFL) == 0 && (u64)m < 0xFFFFFFFFFFFFF000ULL) {
        const volatile u8 *buf = (const volatile u8 *)((u64)m + lead);
        u64 lo = (u64)RMAG_CP_STATE_VA & ~63ULL;
        if (p_ccache(0, lo, 64u) == 0 && p_xfer(0u /* CP->AP RO */, lo, phys, 64u) == 0u) {
            RMAG_DSB_SY();
            u32 off = (u32)((u64)RMAG_CP_STATE_VA - lo);
            *out_state = (u32)buf[off]
                       | ((u32)buf[off + 1u] << 8u)
                       | ((u32)buf[off + 2u] << 16u)
                       | ((u32)buf[off + 3u] << 24u);
            ok = 1;
        }
        (void)rmag_sc(RMAG_NR_MUNMAP, m, (i64)maplen, 0, 0, 0, 0);
    }

    (void)rmag_sc(RMAG_NR_CLOSE, fd, 0, 0, 0, 0, 0);
    (void)p_free(handle);
    if (yielded) scope_dmm_yield_release((sdy_u64)H.base);
    return ok;
}

static u32 rmag_label_make(void) {
    static const char s_lib[] = "/libObj.so";
    static const char s_mem[] = "/proc/self/mem";
    volatile struct rmag_data *d = DATA();
    u64 lb = d->libobj_base;
    if (lb < 0x10000ULL) {
        lb = rmag_find_lib_base(s_lib);
        if (lb >= 0x10000ULL) d->libobj_base = lb;
    }
    if (lb < 0x10000ULL ||
        !rmag_prologue_ok(lb, LIBOBJ_INST,   G_INST,   7u) ||
        !rmag_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) {
        return 2u;
    }
    u64 impl = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    if (impl < 0x10000ULL) return 3u;
    u64 tbl = *(const volatile u64 *)(impl + 0x20ULL);
    if (tbl < 0x10000ULL) return 3u;
    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    i64 pm = rmag_sc(RMAG_NR_OPENAT, RMAG_AT_FDCWD, (i64)(u64)s_mem, RMAG_O_RDWR, 0, 0, 0);
    if (pm < 0) return 4u;
    u32 first_id = 0u;
    for (u32 i = 0u; i < RMAG_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + RMAG_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + RMAG_LABELS[i].va_b);
        if (cur_a != RMAG_LABELS[i].exp_a || cur_b != RMAG_LABELS[i].exp_b) continue;
        u64 *rp = (u64 *)&d->rec[2u * i];
        rp[0] = 0ULL;
        rp[1] = 0ULL;
        int id = mk((void *)tbl, RMAG_LABELS[i].text, rp);
        if (id < 0 || (((u32)id) >> 24u) != 1u) {
            (void)rmag_sc(RMAG_NR_CLOSE, pm, 0, 0, 0, 0, 0);
            return 5u;
        }
        u32 tid = (u32)id;
        if (!first_id) first_id = tid;
        (void)rmag_sc(RMAG_NR_PWRITE64, pm, (i64)(u64)&tid, 4, (i64)(H.base + RMAG_LABELS[i].va_a), 0, 0);
        if (RMAG_LABELS[i].va_b != RMAG_LABELS[i].va_a) {
            (void)rmag_sc(RMAG_NR_PWRITE64, pm, (i64)(u64)&tid, 4, (i64)(H.base + RMAG_LABELS[i].va_b), 0, 0);
        }
    }
    (void)rmag_sc(RMAG_NR_CLOSE, pm, 0, 0, 0, 0, 0);
    if (first_id) d->label_id = first_id;
    return 1u;
}

static int rmag_spawn_worker(void) {
    if (!rmag_cetus_ready() || !rmag_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    static const char s_ai[] = "pthread_attr_init";
    static const char s_ad[] = "pthread_attr_setdetachstate";
    static const char s_ax[] = "pthread_attr_destroy";
    static const char s_pc[] = "pthread_create";
    static const char s_pd[] = "pthread_detach";
    dlsym_t ds = APPFW_FN(dlsym_t, APPFW_DLSYM);
    pt_create_t pc = (pt_create_t)ds((void *)0, s_pc);
    if (!pc) return 0;
    pt_attr_init_t    ai = (pt_attr_init_t)ds((void *)0, s_ai);
    pt_attr_setint_t  ad = (pt_attr_setint_t)ds((void *)0, s_ad);
    pt_attr_destroy_t ax = (pt_attr_destroy_t)ds((void *)0, s_ax);
    pt_detach_tid_t   pd = (pt_detach_tid_t)ds((void *)0, s_pd);
    u64 tid = 0ULL;
    u64 attr[16];
    int rc;
    if (ai && ad && ax) {
        for (u32 i = 0u; i < 16u; i++) attr[i] = 0ULL;
        (void)ai(attr);
        (void)ad(attr, 1 /* PTHREAD_CREATE_DETACHED */);
        rc = pc(&tid, attr, rmag_worker_main, (void *)0);
        (void)ax(attr);
    } else {
        rc = pc(&tid, (const void *)0, rmag_worker_main, (void *)0);
        if (rc == 0 && pd) (void)pd(tid);
    }
    return (rc == 0) ? 1 : 0;
}

static void rmag_toast(const char *msg, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(H.base, NATV_SRC_REC_MAG, UX_PRIO_ACTION, accent, dur_ms,
                        UX_TF_REPLACE_SRC, msg);
}

static inline natv_u64 rmag_appfw_base(void) { return (natv_u64)H.base; }

#else /* HOST_TEST mocks */
extern struct rmag_data g_rmag_host_data;
#define DATA() ((volatile struct rmag_data *)(&g_rmag_host_data))
extern void rmag_host_capture_snap(volatile struct rmag_data *d, rmag_snap_t *out);
extern int  rmag_host_cp_read_state_ro(u32 *out_state);
extern void rmag_host_toast(const char *msg, u32 accent, u32 dur_ms);
extern int  rmag_host_spawn_worker(void);
extern void rmag_host_sleep_ms(u32 ms);
static inline void rmag_capture_ap_snap(volatile struct rmag_data *d, rmag_snap_t *out) { rmag_host_capture_snap(d, out); }
static inline int  rmag_cp_read_state_ro(volatile struct rmag_data *d, u32 *out_state) { (void)d; return rmag_host_cp_read_state_ro(out_state); }
static inline void rmag_toast(const char *msg, u32 accent, u32 dur_ms) { rmag_host_toast(msg, accent, dur_ms); }
static inline int  rmag_spawn_worker(void) { return rmag_host_spawn_worker(); }
static inline void rmag_sleep_ms(u32 ms) { rmag_host_sleep_ms(ms); }
static inline u32  rmag_label_make(void) { return 1u; }
static inline natv_u64 rmag_appfw_base(void) { return 0x10000000ULL; }
#endif

/* =========================================================================
 * NATV Corner Pill & Read-Only Probe Card Helpers
 * ========================================================================= */
static void rmag_clear_natv_all(volatile struct rmag_data *d) {
    volatile struct natv_bus *bus = natv_discover_bus(rmag_appfw_base());
    if (bus) {
        (void)natv_clear_pill(bus, NATV_SRC_REC_MAG);
        (void)natv_clear_card(bus, NATV_SRC_REC_MAG);
    }
    d->natv_pill_sig    = 0u;
    d->natv_card_active = 0u;
}

static void rmag_sync_pill(volatile struct rmag_data *d, u32 pill_state) {
    volatile struct natv_bus *bus = natv_discover_bus(rmag_appfw_base());
    if (!bus) return;
    if (pill_state == 0u) {
        if (d->natv_pill_sig != 0u) {
            (void)natv_clear_pill(bus, NATV_SRC_REC_MAG);
            d->natv_pill_sig = 0u;
        }
        return;
    }
    if (d->natv_pill_sig == pill_state) return;
    char text[NATV_PILL_TEXT_CAP];
    u32 accent = NATV_ACCENT_CYAN;
    if (rmag_format_pill(pill_state, text, &accent)) {
        (void)natv_publish_pill(bus, NATV_SRC_REC_MAG, accent, NATV_PF_SHOW_REC, 0u, 0u, text);
        d->natv_pill_sig = pill_state;
    }
}

static void rmag_publish_probe_card(volatile struct rmag_data *d, const rmag_snap_t *s) {
    volatile struct natv_bus *bus = natv_discover_bus(rmag_appfw_base());
    if (!bus) return;
    struct natv_card card;
    rmag_format_probe_card(s, d->probe_reads, d->haita_lifts, &card);
    if (natv_publish_card(bus, &card) != 0u) {
        d->natv_card_active = 1u;
    }
}

/* =========================================================================
 * AP RX Cave Hook Entry (`hdr.e_haita_hook`, invoked from `rec_mag_cave.S`)
 *   Returns 0 (AVAILABLE / LIFTED) ONLY during active Normal Movie REC!
 *   Returns 1 (FALLBACK TO STOCK) for Stills, Standby, Playback, S&Q, UVC!
 *   100% lock-free volatile reads (0 mutexes, 0 DMA, 0 heap, 0 syscalls!).
 * ========================================================================= */
__attribute__((used, noinline))
u32 rmag_hook_avail_697(void) {
    volatile struct rmag_data *d = DATA();
    d->hook_calls++;
    rmag_snap_t snap;
    rmag_capture_ap_snap(d, &snap);

    d->last_sysmode    = snap.sysmode;
    d->last_rec_status = snap.rec_status;
    d->last_smode      = snap.smode;
    d->last_focus_mag  = snap.focus_mag_mode;
    d->last_prm697_inh = snap.prm697_inh;
    d->last_prm604_inh = snap.prm604_inh;
    d->last_sid        = snap.active_sid;

    u32 dec = rmag_eval_haita_gate(snap.mode, snap.shutdown, snap.prologues_ok,
                                   snap.sysmode, snap.rec_status, snap.smode,
                                   snap.uvc_mode);
    if (dec == RMAG_DEC_LIFT_ALLOW) {
        d->haita_lifts++;
        return 0u; /* 0 = AVAILABLE (lift AP HAITA -> native FocusMag -> PID 0x3019 -> CP 0x09->0x65!) */
    }
    if (dec == RMAG_DEC_STOCK_SQ_REFUSED) {
        d->sq_refusals++;
    }
    d->haita_fallbacks++;
    return 1u; /* non-zero -> rec_mag_cave.S runs exact stock avail_697 @ 0x01BB60A4! */
}

/* =========================================================================
 * Detached 10 Hz Monitor Worker (HUD Pill + Clean MOVIE STOP Tracker + RO Probe)
 * ========================================================================= */
static int rmag_worker_tick(volatile struct rmag_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) {
        rmag_clear_natv_all(d);
        return 0;
    }
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == RMAG_ROW_OFF || mode >= RMAG_NROWS) {
        rmag_clear_natv_all(d);
        return 0;
    }
    d->ticks++;

    /* Row 3: 100% read-only CP 0x01A52AD4 DMA probe every 500 ms (5 ticks) */
    if (mode == RMAG_ROW_PROBE) {
        volatile struct natv_bus *bus = natv_discover_bus(rmag_appfw_base());
        if (bus) {
            u32 seq = d->natv_action_seq;
            u32 key = natv_poll_action(bus, NATV_SRC_REC_MAG, &seq);
            d->natv_action_seq = seq;
            if (key == NATV_KEY_MENU) {
                __atomic_store_n(&d->mode, RMAG_ROW_OFF, __ATOMIC_RELEASE);
                d->last = RMAG_ROW_OFF;
                rmag_clear_natv_all(d);
                return 0;
            }
        }
        if (d->probe_tick_div == 0u) {
            u32 cp_st = RMAG_CP_ST_UNKNOWN;
            if (rmag_cp_read_state_ro(d, &cp_st)) {
                d->last_cp_state = cp_st;
                d->probe_cp_ok   = 1u;
                d->probe_reads++;
            } else {
                d->probe_cp_ok = 0u;
            }
            d->probe_tick_div = 5u;
        } else {
            d->probe_tick_div--;
        }
    } else if (d->natv_card_active != 0u) {
        volatile struct natv_bus *bus = natv_discover_bus(rmag_appfw_base());
        if (bus) (void)natv_clear_card(bus, NATV_SRC_REC_MAG);
        d->natv_card_active = 0u;
    }

    rmag_snap_t snap;
    rmag_capture_ap_snap(d, &snap);
    d->last_sysmode    = snap.sysmode;
    d->last_rec_status = snap.rec_status;
    d->last_smode      = snap.smode;
    d->last_focus_mag  = snap.focus_mag_mode;
    d->last_prm697_inh = snap.prm697_inh;
    d->last_prm604_inh = snap.prm604_inh;
    d->last_sid        = snap.active_sid;

    rmag_sm_t sm_local = d->sm;
    if (rmag_sm_step(&sm_local, &snap)) {
        d->rec_stop_exits = sm_local.rec_stop_exits;
    }
    d->sm = sm_local;

    if (mode == RMAG_ROW_PILL) {
        rmag_sync_pill(d, sm_local.pill_state);
    } else if (mode == RMAG_ROW_PROBE) {
        rmag_sync_pill(d, 0u);
        rmag_publish_probe_card(d, &snap);
    } else {
        rmag_sync_pill(d, 0u);
    }
    return 1;
}

#ifdef HOST_TEST
static int rmag_host_worker_step(void) {
    return rmag_worker_tick(DATA());
}
#endif

__attribute__((used, noinline))
void *rmag_worker_main(void *arg) {
    (void)arg;
    volatile struct rmag_data *d = DATA();
    __atomic_store_n(&d->worker_state, RMAG_WORKER_RUNNING, __ATOMIC_RELEASE);
    for (;;) {
        if (!rmag_worker_tick(d)) break;
        rmag_sleep_ms(RMAG_TICK_MS);
    }
    __atomic_store_n(&d->worker_state, RMAG_WORKER_STOPPED, __ATOMIC_RELEASE);
    d->worker_exits++;
    return (void *)0;
}

/* Synchronous L38 teardown (`hdr.e_teardown` @ +0x38): clears NATV pill & card, disarms mode! */
__attribute__((used, noinline))
void rmag_teardown_sync(void) {
    volatile struct rmag_data *d = DATA();
    __atomic_store_n(&d->mode,     RMAG_ROW_OFF, __ATOMIC_RELEASE);
    __atomic_store_n(&d->shutdown, 1u,           __ATOMIC_RELEASE);
    rmag_clear_natv_all(d);
    __atomic_store_n(&d->teardown_done, 1u, __ATOMIC_RELEASE);
}

static void rmag_ensure_labels(void) {
    volatile struct rmag_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = rmag_label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static int rmag_ensure_worker(volatile struct rmag_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0;
    u32 wst = __atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE);
    if (wst == RMAG_WORKER_RUNNING || wst == RMAG_WORKER_STARTING) return 1;
    u32 exp = RMAG_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, RMAG_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (rmag_spawn_worker()) {
            d->worker_spawns++;
            return 1;
        }
        __atomic_store_n(&d->worker_state, RMAG_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
    return (__atomic_load_n(&d->worker_state, __ATOMIC_ACQUIRE) != RMAG_WORKER_STOPPED) ? 1 : 0;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`rmag_avail` pinned @ +0x40; `rmag_get` lock-free!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 rmag_avail(void) {
    rmag_ensure_labels();
    return 0u;
}

__attribute__((used, noinline))
u32 rmag_cond(void) {
    rmag_ensure_labels();
    return 1u;
}

__attribute__((used, noinline))
u32 rmag_get(void) {
    volatile struct rmag_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= RMAG_NROWS) return st - 1u;
    u32 last = d->last;
    return (last < RMAG_NROWS) ? last : 0u;
}

__attribute__((used, noinline))
void rmag_set(u32 raw_val) {
    volatile struct rmag_data *d = DATA();
    rmag_ensure_labels();
    if (raw_val < RMAG_NROWS) {
        __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
    }
}

__attribute__((used, noinline))
u32 rmag_commit(u32 alias) {
    volatile struct rmag_data *d = DATA();
    rmag_ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < RMAG_NROWS; i++) {
        if (RMAG_ALIASES[i] == alias) {
            idx = i;
            break;
        }
    }
    if (idx >= RMAG_NROWS && st >= 1u && st <= RMAG_NROWS) {
        idx = st - 1u;
    }
    if (idx >= RMAG_NROWS) return 0u;

    d->last = idx;
    d->probe_tick_div = 0u;
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);

    if (idx == RMAG_ROW_OFF) {
        rmag_clear_natv_all(d);
        rmag_toast("REC FOCUS MAG * OFF", UX_ACCENT_SLATE, RMAG_TOAST_STD_MS);
        return 1u;
    }

    if (idx == RMAG_ROW_AUTO) {
        rmag_clear_natv_all(d);
        rmag_toast("REC FOCUS MAG * AUTO (0x09->0x65)", UX_ACCENT_TEAL, RMAG_TOAST_STD_MS);
    } else if (idx == RMAG_ROW_PILL) {
        volatile struct natv_bus *bus = natv_discover_bus(rmag_appfw_base());
        if (bus && d->natv_card_active != 0u) {
            (void)natv_clear_card(bus, NATV_SRC_REC_MAG);
            d->natv_card_active = 0u;
        }
        rmag_sync_pill(d, 1u);
        rmag_toast("REC FOCUS MAG * HUD PILL ARMED", UX_ACCENT_CYAN, RMAG_TOAST_STD_MS);
    } else if (idx == RMAG_ROW_PROBE) {
        rmag_sync_pill(d, 0u);
        rmag_toast("CP 0x09->0x65 PROBE * READ-ONLY", UX_ACCENT_CYAN, RMAG_TOAST_STD_MS);
    }

    if (!rmag_ensure_worker(d)) {
        (void)rmag_worker_tick(d);
    }
    return 1u;
}
