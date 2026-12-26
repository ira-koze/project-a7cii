/*
 * ibis_assist_block.c — Project a7C II v33.0 Freestanding PIC Block (`ibis_assist_c2_v1`)
 *                       Handheld IBIS Stability Assist + 1.5 s Zoom Focal-Length Telemetry
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Exclusive Ver. 2.01 Resource Allocation (Claimed #130, 0 Collisions, 0 Live-Leaf Leaks):
 *   - Donor Leaf : 0x05AB8B50 (didx=0x02A6, grp=666, sid=0x0700, scr=(0x02E1, 0x04B7) stock,
 *                  nrows=4 stock, en9: 0->1, sole parent cont cid=0x0297 @ 0x05A823F0 vis=0/0)
 *   - Native Rows: ALL 4 contiguous iconless rows 0x05A9BF00..0x05A9C128 (aliases 2744..2747)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 CP code patches, 0 CP writes!
 *   - CP ReadOnly: Transient 4 KB DMMCP read-only DMA (`dir=0` ONLY!) paired with cooperative
 *                  `scope_dmm_yield` (`DMYL`) refcount handshake.
 *   - Peer ABI   : Standardized 64-byte header (`magic='IBIS'`, `e_avail=0x40`, `e_hook @ +0x34`)
 *                  matching `'AUDL'`/`'VITL'`/`'FIZC'` in `xpan_stills_block.c`, plus clean
 *                  64-byte `'IBIS'` peer telemetry block @ H.data + 0x0080!
 *   - Toast Bus  : UXMB v1 (`UX_SRC_IBIS_ASSIST = 39u`)
 */
#include "ibis_assist_core.h"

typedef ib_u8  u8;
typedef ib_u16 u16;
typedef ib_u32 u32;
typedef ib_i32 i32;
typedef ib_u64 u64;
typedef ib_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef int   (*pt_attr_init_t)(void *attr);
typedef int   (*pt_attr_setint_t)(void *attr, int val);
typedef int   (*pt_attr_destroy_t)(void *attr);
typedef int   (*pt_create_t)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int   (*pt_detach_tid_t)(u64 tid);

typedef u64 (*sc_alloc_t)(u32 size, u32 *handle);
typedef int (*sc_free_t)(u32 handle);
typedef int (*sc_ccache_t)(int dir, u64 cp_addr, u32 len);
typedef u32 (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 len);

struct ibis_label_slot { u32 va_a, va_b, exp_a, exp_b; char text[24]; };

#ifndef HOST_TEST
#include "ibis_assist_pool.h"
#else
#ifndef IBIS_NLABELS
#define IBIS_NLABELS 5u
static const u32 IBIS_ALIASES[IBIS_NROWS] = { 2744u, 2745u, 2746u, 2747u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define IBIS_WORKER_STOPPED   0u
#define IBIS_WORKER_STARTING  1u
#define IBIS_WORKER_RUNNING   2u

#define IBIS_DMM_UNIT         0x192u
#define IBIS_DMM_BUF_BYTES    4096u
#define IBIS_DMA_DIR_READ     0u /* STRICTLY READ-ONLY CP -> AP! (0 CP writes anywhere in module!) */

#define IBIS_LCD_SID_MASK     0x00805A2Du
#define IBIS_EVF_SID_MASK     0x01002412u

/* Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block */
struct ibis_hdr {
    u32 magic, version; /* +0x00: 'IBIS', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW control page */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!) */
    u32 e_get;          /* +0x1c */
    u32 e_set;          /* +0x20 */
    u32 e_commit;       /* +0x24 */
    u32 e_cond;         /* +0x28 */
    u32 nrows;          /* +0x2c: 4 */
    u32 e_worker;       /* +0x30: ibis_worker_main */
    u32 e_hook;         /* +0x34: ibis_render_offbitmap */
    u32 peer_off;       /* +0x38: 0x0080 */
    u32 pad0;           /* +0x3c */
};

_Static_assert(sizeof(struct ibis_hdr) == 0x40u, "ibis_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct ibis_hdr, e_avail)  == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct ibis_hdr, e_worker) == 0x30u, "hdr.e_worker");
_Static_assert(__builtin_offsetof(struct ibis_hdr, e_hook)   == 0x34u, "hdr.e_hook");
_Static_assert(__builtin_offsetof(struct ibis_hdr, peer_off) == 0x38u, "hdr.peer_off");

/* 4 KB anonymous RW volatile control page (H.data) */
struct ibis_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime control & telemetry (dw[6..19]) */
    u32 err;                /* +0x18 (dw[6]) */
    u32 shutdown;           /* +0x1c (dw[7]): set to 1 by L38 loader before put-back */
    u32 worker_state;       /* +0x20 (dw[8]): 0=STOPPED, 1=STARTING, 2=RUNNING */
    u32 mode;               /* +0x24 (dw[9]): ibis_mode_t (0..3) */
    u32 ready_seq;          /* +0x28 (dw[10]): bumped on snapshot publish; 0 when OFF */
    u32 drawn_seq;          /* +0x2c (dw[11]) */
    u32 dmyl_held;          /* +0x30 (dw[12]): 1 only during transient <0.2 ms CP DMA read */
    u32 mmap_live;          /* +0x34 (dw[13]): ALWAYS 0 (uses zero extra anonymous mmaps!) */
    u32 cp_dma_reads;       /* +0x38 (dw[14]): monotonic CP read-only DMA count */
    u32 cp_dma_fails;       /* +0x3c (dw[15]) */
    u32 zoom_triggers;      /* +0x40 (dw[16]): transient 1.5 s zoom-pill triggers */
    u32 frames_blitted;     /* +0x44 (dw[17]) */
    u32 worker_spawns;      /* +0x48 (dw[18]) */
    u32 worker_exits;       /* +0x4c (dw[19]) */

    /* 0x50..0x7f: Extended state & alignment to exact +0x80 peer struct */
    u32 snap_seqlock;       /* +0x50: even=stable, odd=updating */
    u32 last_sm;            /* +0x54 */
    u32 last_sid;           /* +0x58 */
    u32 wakeup_calls;       /* +0x5c */
    u64 libobj_base;        /* +0x60 */
    u64 libsencore_base;    /* +0x68 */
    u32 pad_ext[4];         /* +0x70..+0x7f */

    /* 0x80..0xbf: Clean 64-byte 'IBIS' Peer Snapshot for compositor (`integrator-v33`) */
    ibis_peer_snap_t peer;

    /* 0xc0+: Filter state & libObj label records (all inside 4 KB page!) */
    ibis_filter_t filt;
    u64 rec[2u * IBIS_NLABELS];
};

_Static_assert(__builtin_offsetof(struct ibis_data, shutdown)     == 0x1cu, "dw[7] shutdown");
_Static_assert(__builtin_offsetof(struct ibis_data, worker_state) == 0x20u, "dw[8] worker_state");
_Static_assert(__builtin_offsetof(struct ibis_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct ibis_data, ready_seq)    == 0x28u, "dw[10] ready_seq");
_Static_assert(__builtin_offsetof(struct ibis_data, dmyl_held)    == 0x30u, "dw[12] dmyl_held");
_Static_assert(__builtin_offsetof(struct ibis_data, mmap_live)    == 0x34u, "dw[13] mmap_live");
_Static_assert(__builtin_offsetof(struct ibis_data, peer)         == IBIS_PEER_DATA_OFF, "peer @ +0x80");
_Static_assert(sizeof(struct ibis_data) <= 4096u, "ibis_data must fit in 4 KB control page");

static u32 ib_is_liveview_sid(u32 sid) {
    if (sid < 32u && ((((IBIS_LCD_SID_MASK | IBIS_EVF_SID_MASK) >> sid) & 1u) != 0u)) return 1u;
    return (sid == 225u || sid == 226u) ? 1u : 0u;
}

static u32 ib_resolve_scrmgr_top_sid(const volatile u64 *view9,
                                     const volatile u64 *ctrl3,
                                     const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && !ib_is_liveview_sid(s2)) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && !ib_is_liveview_sid(s1)) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && !ib_is_liveview_sid(s0)) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) return sid3[0];
    return 0x4b7u;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct ibis_hdr H = {
    IBIS_MAGIC, IBIS_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, IBIS_NROWS, 0u, 0u, IBIS_PEER_DATA_OFF, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct ibis_data *)H.data)

static inline i64 ib_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static inline void ib_dsb_sy(void) { __asm__ volatile("dsb sy" ::: "memory"); }

static inline i64 ib_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3) {
    return ib_sc6(nr, a0, a1, a2, a3, 0, 0);
}

static void ib_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)ib_sc(101, (i64)&ts, 0, 0, 0);
}

static u64 read_monotonic_ms(void) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = 0; ts.nsec = 0;
    if (ib_sc(113, 1 /* CLOCK_MONOTONIC */, (i64)&ts, 0, 0) < 0) return 0ULL;
    if (ts.sec < 0) return 0ULL;
    return (u64)ts.sec * 1000ULL + (u64)(ts.nsec / 1000000L);
}

static int ib_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

static u32 read_sysmode(void) {
    if (!ib_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_active_sid(void) {
    if (!ib_prologue_ok(H.base, APPFW_SCRMGR_GETID, G_SCRMGR, 8u) ||
        !ib_prologue_ok(H.base, APPFW_SCRMGR_TOPID, G_SCRMGR_TOP, 8u)) return 0x4b7u;
    u64 sm = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    if (sm < 0x10000ULL) return 0x4b7u;
    return ib_resolve_scrmgr_top_sid(
        (const volatile u64 *)(sm + 0x2e8ULL),
        (const volatile u64 *)(sm + 0x330ULL),
        (const volatile u32 *)(sm + 0x348ULL));
}

static void read_ap_optics(u32 *shut_num, u32 *shut_den, u32 *focal_x10) {
    *shut_num = 0u; *shut_den = 0u; *focal_x10 = 0u;
    if (ib_prologue_ok(H.base, APPFW_GETTER_SHUT, G_SHUT, 5u)) {
        const volatile u32 *sp = (const volatile u32 *)(H.base + APPFW_SHUT_OFF);
        *shut_num = sp[0];
        *shut_den = sp[1];
    }
    if (ib_prologue_ok(H.base, APPFW_GETTER_FOCAL, G_FOCAL, 5u)) {
        *focal_x10 = *(const volatile u32 *)(H.base + APPFW_FOCAL_OFF);
    }
}

static void request_appfw_redraw(void) {
    volatile struct ibis_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!ib_prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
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

static void ibis_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base >= 0x10000ULL) {
        (void)ux_post_toast(H.base, UX_SRC_IBIS_ASSIST, prio, accent, dur_ms,
                            UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    }
}

/* Locate libsencore.so RX base via /proc/self/maps (read-only, same verified Ver. 2.01 pattern as lcd_d65_cal) */
static u64 resolve_libsencore_base(volatile struct ibis_data *d) {
    if (d->libsencore_base >= 0x10000ULL) return d->libsencore_base;
    static const char s_maps[] = "/proc/self/maps";
    static const char s_suf[]  = "/libsencore.so";
    i64 fd = ib_sc(56, -100, (i64)s_maps, 0, 0);
    if (fd < 0) return 0ULL;
    char rbuf[512], line[256];
    u32 ln = 0u; int over = 0; u64 found = 0ULL;
    for (;;) {
        i64 r = ib_sc(63, fd, (i64)rbuf, (i64)sizeof(rbuf), 0);
        if (r <= 0) break;
        for (i64 i = 0; i < r && !found; i++) {
            char c = rbuf[i];
            if (c != '\n') { if (ln + 1u < sizeof(line)) line[ln++] = c; else over = 1; continue; }
            if (!over && ln >= 28u) {
                /* Check suffix "/libsencore.so" and executable segment at file offset 0 */
                int suf_ok = 1;
                for (u32 k = 0u; k < 14u; k++) if (line[ln - 14u + k] != s_suf[k]) { suf_ok = 0; break; }
                if (suf_ok) {
                    u64 lo = 0ULL, hi = 0ULL; u32 p = 0u;
                    while (p < ln && line[p] != '-') {
                        char h = line[p++]; u32 dig = (h <= '9') ? (u32)(h - '0') : (u32)(h - 'a' + 10);
                        lo = (lo << 4u) | dig;
                    }
                    if (p < ln && line[p] == '-') p++;
                    while (p < ln && line[p] != ' ') {
                        char h = line[p++]; u32 dig = (h <= '9') ? (u32)(h - '0') : (u32)(h - 'a' + 10);
                        hi = (hi << 4u) | dig;
                    }
                    if (p + 13u < ln && line[p + 1u] == 'r' && line[p + 3u] == 'x' && line[p + 5u] == ' ' &&
                        hi > lo && (hi - lo) >= LIBSC_MIN_RX) {
                        u64 foff = 0ULL; u32 fp = p + 6u;
                        while (fp < ln && line[fp] != ' ') {
                            char h = line[fp++];
                            u32 dig = (h >= '0' && h <= '9') ? (u32)(h - '0')
                                    : ((h >= 'a' && h <= 'f') ? (u32)(h - 'a' + 10) : 16u);
                            if (dig >= 16u) { foff = 1ULL; break; }
                            foff = (foff << 4u) | dig;
                        }
                        if (foff == 0ULL && *(const volatile u32 *)lo == 0x464c457fu &&
                            ib_prologue_ok(lo, LIBSC_ALLOC, G_SC_ALLOC, 8u) &&
                            ib_prologue_ok(lo, LIBSC_FREE,  G_SC_FREE,  8u) &&
                            ib_prologue_ok(lo, LIBSC_CCACHE, G_SC_CCACHE, 8u) &&
                            ib_prologue_ok(lo, LIBSC_XFER,  G_SC_XFER,  8u)) {
                            found = lo;
                        }
                    }
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    (void)ib_sc(57, fd, 0, 0, 0);
    if (found) d->libsencore_base = found;
    return found;
}

/* 100% READ-ONLY CP IBIS Hall-Sensor Telemetry DMA via verified Ver. 2.01 libsencore.so ABI
 * (`_Z9dmm_allocjPj`, `_Z8dmm_freej`, `_Z20sen_control_cache_cpimj`, `sen_dma_transfer(0, cp, phys, n)`)
 * + `/dev/mem` O_SYNC mapping + cooperative `scope_dmm_yield` (`DMYL`) handshake!
 * Guaranteed 0 CP writes: ONLY invokes `sen_dma_transfer(0 [CP->AP READ], cp_addr, phys, len)`! */
__attribute__((noinline))
static int read_cp_ibis_readonly(volatile struct ibis_data *d, ibis_cp_raw_t *out) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    u64 sc = resolve_libsencore_base(d);
    if (sc < 0x10000ULL) return 0;
    sc_alloc_t  fn_alloc  = (sc_alloc_t)(sc + LIBSC_ALLOC);
    sc_free_t   fn_free   = (sc_free_t)(sc + LIBSC_FREE);
    sc_ccache_t fn_ccache = (sc_ccache_t)(sc + LIBSC_CCACHE);
    sc_xfer_t   fn_xfer   = (sc_xfer_t)(sc + LIBSC_XFER);

    int dmyl = scope_dmm_yield_acquire(H.base);
    if (dmyl) __atomic_store_n(&d->dmyl_held, 1u, __ATOMIC_RELEASE);

    u32 handle = 0u;
    u64 phys = fn_alloc(IBIS_DMM_BUF_BYTES, &handle);
    int ok = 0;
    if (phys != 0ULL && !(phys & 0x3fULL) &&
        phys >= 0x400000000ULL && phys + IBIS_DMM_BUF_BYTES <= 0x500000000ULL) {
        i64 fd_mem = ib_sc(56, -100, (i64)s_mem, 2 | 0x101000 /* O_RDWR | O_SYNC */, 0);
        if (fd_mem >= 0) {
            u64 lead   = phys & 0xfffULL;
            u64 maplen = (lead + (u64)IBIS_DMM_BUF_BYTES + 0xfffULL) & ~0xfffULL;
            i64 m_dma  = ib_sc6(222, 0, (i64)maplen, 3 /* PROT_RW */, 1 /* MAP_SHARED */,
                                fd_mem, (i64)(phys - lead));
            if ((m_dma & 0xfffL) == 0 && (u64)m_dma < 0xfffffffffffff000ULL && m_dma != 0L) {
                volatile u8 *b = (volatile u8 *)(m_dma + (i64)lead);
                /* Clean CP D-cache (dir=0) before each CP->AP read-only DMA transfer (dir=0)! */
                (void)fn_ccache(0, CP_IBIS_CFG_DMA_BASE,  CP_IBIS_CFG_DMA_LEN);
                (void)fn_ccache(0, CP_IBIS_ROLL_DMA_BASE, CP_IBIS_ROLL_DMA_LEN);
                (void)fn_ccache(0, CP_IBIS_XY_DMA_BASE,   CP_IBIS_XY_DMA_LEN);
                ib_dsb_sy();
                u32 r1 = fn_xfer(IBIS_DMA_DIR_READ, CP_IBIS_CFG_DMA_BASE,  phys + 0x000ULL, CP_IBIS_CFG_DMA_LEN);
                u32 r2 = fn_xfer(IBIS_DMA_DIR_READ, CP_IBIS_ROLL_DMA_BASE, phys + 0x040ULL, CP_IBIS_ROLL_DMA_LEN);
                u32 r3 = fn_xfer(IBIS_DMA_DIR_READ, CP_IBIS_XY_DMA_BASE,   phys + 0x080ULL, CP_IBIS_XY_DMA_LEN);
                ib_dsb_sy();
                if (r1 == 0u && r2 == 0u && r3 == 0u) {
                    u8 cfg_c[CP_IBIS_CFG_DMA_LEN], roll_c[CP_IBIS_ROLL_DMA_LEN], xy_c[CP_IBIS_XY_DMA_LEN];
                    for (u32 i = 0u; i < CP_IBIS_CFG_DMA_LEN; i++)  cfg_c[i]  = b[0x000u + i];
                    for (u32 i = 0u; i < CP_IBIS_ROLL_DMA_LEN; i++) roll_c[i] = b[0x040u + i];
                    for (u32 i = 0u; i < CP_IBIS_XY_DMA_LEN; i++)   xy_c[i]   = b[0x080u + i];
                    ibis_decode_cp_buffers(cfg_c, xy_c, roll_c, out);
                    d->cp_dma_reads++;
                    ok = 1;
                } else {
                    d->cp_dma_fails++;
                }
                (void)ib_sc(215 /* SYS_munmap */, m_dma, (i64)maplen, 0, 0);
            } else {
                d->cp_dma_fails++;
            }
            (void)ib_sc(57 /* SYS_close */, fd_mem, 0, 0, 0);
        } else {
            d->cp_dma_fails++;
        }
        (void)fn_free(handle);
    } else {
        if (phys != 0ULL) (void)fn_free(handle);
        d->cp_dma_fails++;
    }

    if (dmyl) {
        scope_dmm_yield_release(H.base);
        __atomic_store_n(&d->dmyl_held, 0u, __ATOMIC_RELEASE);
    }
    return ok;
}

__attribute__((noinline))
static int spawn_ibis_worker(void) {
    static const char s_pinit[]  = "pthread_attr_init";
    static const char s_pdet[]   = "pthread_attr_setdetachstate";
    static const char s_ppol[]   = "pthread_attr_setschedpolicy";
    static const char s_pdest[]  = "pthread_attr_destroy";
    static const char s_pcr[]    = "pthread_create";
    static const char s_pdtid[]  = "pthread_detach";
    if (H.base < 0x10000ULL) return 0;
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
            if (p_pol) (void)p_pol(attr, 0); /* SCHED_OTHER */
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
    volatile struct ibis_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    u64 a  = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xFFFULL)) return 2u;
    if (!ib_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !ib_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;
    d->libobj_base = lb;

    for (u32 i = 0u; i < IBIS_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + IBIS_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + IBIS_LABELS[i].va_b);
        if ((cur_a != IBIS_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != IBIS_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[IBIS_NLABELS];
    for (u32 i = 0u; i < IBIS_NLABELS; i++) {
        int id = mk((void *)table, IBIS_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = ib_sc(56, -100, (i64)s_pm, 2, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < IBIS_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (ib_sc(68, fd, (i64)&v, 4, (i64)(H.base + IBIS_LABELS[i].va_a)) != 4 ||
            ib_sc(68, fd, (i64)&v, 4, (i64)(H.base + IBIS_LABELS[i].va_b)) != 4) {
            rc = 5u; break;
        }
    }
    (void)ib_sc(57, fd, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}
#else
extern struct ibis_data g_ibis_host_data;
#define DATA() ((volatile struct ibis_data *)&g_ibis_host_data)
extern u32  ibis_host_sysmode(void);
extern u32  ibis_host_active_sid(void);
extern u64  ibis_host_monotonic_ms(void);
extern void ibis_host_sleep_ms(u32 ms);
extern void ibis_host_read_ap_optics(u32 *sn, u32 *sd, u32 *fx10);
extern int  ibis_host_read_cp_ibis(ibis_cp_raw_t *out);
extern void ibis_host_request_redraw(void);
extern int  ibis_host_spawn_worker(void);
extern void ibis_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
static u32  read_sysmode(void)       { return ibis_host_sysmode(); }
static u32  read_active_sid(void)    { return ibis_host_active_sid(); }
static u64  read_monotonic_ms(void)  { return ibis_host_monotonic_ms(); }
static void ib_sleep_ms(u32 ms)      { ibis_host_sleep_ms(ms); }
static void read_ap_optics(u32 *sn, u32 *sd, u32 *fx10) { ibis_host_read_ap_optics(sn, sd, fx10); }
static int  read_cp_ibis_readonly(volatile struct ibis_data *d, ibis_cp_raw_t *out) {
    int dmyl = scope_dmm_yield_acquire(0ULL);
    if (dmyl) __atomic_store_n(&d->dmyl_held, 1u, __ATOMIC_RELEASE);
    int ok = ibis_host_read_cp_ibis(out);
    if (ok) d->cp_dma_reads++; else d->cp_dma_fails++;
    if (dmyl) { scope_dmm_yield_release(0ULL); __atomic_store_n(&d->dmyl_held, 0u, __ATOMIC_RELEASE); }
    return ok;
}
static void request_appfw_redraw(void) { ibis_host_request_redraw(); DATA()->wakeup_calls++; }
static int  spawn_ibis_worker(void)    { return ibis_host_spawn_worker(); }
static u32  label_make(void)           { return 1u; }
static void ibis_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)ux_post_toast(0ULL, UX_SRC_IBIS_ASSIST, prio, accent, dur_ms, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg);
    ibis_host_emit_toast(msg, prio, accent, dur_ms);
}
#endif

static void ensure_labels(void) {
    volatile struct ibis_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_make();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

static void ensure_worker_started(volatile struct ibis_data *d) {
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return;
    u32 exp = IBIS_WORKER_STOPPED;
    if (__atomic_compare_exchange_n(&d->worker_state, &exp, IBIS_WORKER_STARTING, 0,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (spawn_ibis_worker()) d->worker_spawns++;
        else __atomic_store_n(&d->worker_state, IBIS_WORKER_STOPPED, __ATOMIC_RELEASE);
    }
}

static void publish_peer_snap(volatile struct ibis_data *d, u32 mode, u32 sn, u32 sd, const ibis_filter_t *f) {
    ibis_peer_snap_t snap;
    u8 *zp = (u8 *)&snap;
    for (u32 i = 0u; i < (u32)sizeof(snap); i++) zp[i] = 0u;
    snap.magic         = IBIS_MAGIC;
    snap.version       = IBIS_VERSION;
    snap.mode          = mode;
    snap.util_pct      = f->util_pct;
    snap.zone          = f->zone;
    snap.norm_x_pct    = (ib_i16)(f->x_q8 / 256);
    snap.norm_y_pct    = (ib_i16)(f->y_q8 / 256);
    snap.norm_roll_pct = (ib_i16)(f->roll_q8 / 256);
    snap.hw_sat        = (u16)f->hw_sat;
    snap.ibis_visible  = f->ibis_visible;
    snap.zoom_visible  = f->zoom_visible;
    snap.zoom_mm       = f->pill_focal_mm;
    snap.zoom_rem_pct  = f->zoom_rem_pct;
    snap.shutter_num   = sn;
    snap.shutter_den   = sd;
    snap.seq           = d->peer.seq + 1u;
    if (snap.seq == 0u) snap.seq = 1u;

    u32 sq = __atomic_load_n(&d->snap_seqlock, __ATOMIC_RELAXED);
    __atomic_store_n(&d->snap_seqlock, sq + 1u, __ATOMIC_RELEASE);
    const u8 *sp = (const u8 *)&snap;
    volatile u8 *dp = (volatile u8 *)&d->peer;
    for (u32 i = 0u; i < (u32)sizeof(snap); i++) dp[i] = sp[i];
    __atomic_store_n(&d->snap_seqlock, sq + 2u, __ATOMIC_RELEASE);

    d->zoom_triggers = f->zoom_triggers;
    u32 next_seq = (snap.ibis_visible || snap.zoom_visible) ? (d->ready_seq + 1u) : 0u;
    if ((snap.ibis_visible || snap.zoom_visible) && next_seq == 0u) next_seq = 1u;
    __atomic_store_n(&d->ready_seq, next_seq, __ATOMIC_RELEASE);
}

/* Single 60 Hz worker tick (returns 1 to keep running, 0 on Off/shutdown) */
__attribute__((noinline))
static int ibis_worker_step(volatile struct ibis_data *d) {
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u ||
        mode == (u32)IBIS_MODE_OFF || mode >= (u32)IBIS_MODE_COUNT) {
        return 0;
    }

    u32 sm  = read_sysmode();
    u32 sid = read_active_sid();
    d->last_sm  = sm;
    d->last_sid = sid;
    u32 in_lv = ((sm == 2u || sm == 3u) && ib_is_liveview_sid(sid)) ? 1u : 0u;
    if (!in_lv) {
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        ib_sleep_ms(100u);
        return 1;
    }

    u32 sn = 0u, sd = 0u, fx10 = 0u;
    read_ap_optics(&sn, &sd, &fx10);

    /* Only perform transient CP read-only DMA when IBIS gauge is actually active! */
    int need_cp = (mode == (u32)IBIS_MODE_ALWAYS_ON) ||
                  (mode == (u32)IBIS_MODE_AUTO_15 && ibis_shutter_is_slow(sn, sd));
    ibis_cp_raw_t cp;
    { u8 *zp = (u8 *)&cp; for (u32 i = 0u; i < (u32)sizeof(cp); i++) zp[i] = 0u; }
    if (need_cp) {
        (void)read_cp_ibis_readonly(d, &cp);
    }

    u64 now_ms = read_monotonic_ms();
    ibis_filter_t f;
    {
        const volatile u8 *sp = (const volatile u8 *)&d->filt;
        u8 *dp = (u8 *)&f;
        for (u32 i = 0u; i < (u32)sizeof(f); i++) dp[i] = sp[i];
    }
    u32 was_vis = (f.ibis_visible || f.zoom_visible) ? 1u : 0u;
    ibis_filter_step(&f, mode, now_ms, sn, sd, fx10, need_cp ? &cp : (const ibis_cp_raw_t *)0);
    {
        const u8 *sp = (const u8 *)&f;
        volatile u8 *dp = (volatile u8 *)&d->filt;
        for (u32 i = 0u; i < (u32)sizeof(f); i++) dp[i] = sp[i];
    }
    publish_peer_snap(d, mode, sn, sd, &f);

    u32 now_vis = (f.ibis_visible || f.zoom_visible) ? 1u : 0u;
    if ((now_vis || was_vis) && __atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) == 0u) {
        request_appfw_redraw();
    }

    /* 60 Hz (16 ms) when gauge or zoom pill animating, calm 50 ms standby when watching shutter/zoom */
    ib_sleep_ms(now_vis ? IBIS_TICK_MS : 50u);
    return 1;
}

__attribute__((used, noinline))
void *ibis_worker_main(void *arg) {
    (void)arg;
    volatile struct ibis_data *d = DATA();
    __atomic_store_n(&d->worker_state, IBIS_WORKER_RUNNING, __ATOMIC_RELEASE);
    while (ibis_worker_step(d)) { /* runs until mode == OFF or shutdown == 1 */ }

    __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_SEQ_CST);
    d->peer.ibis_visible = 0u;
    d->peer.zoom_visible = 0u;
    request_appfw_redraw();
    d->worker_exits++;
    __atomic_store_n(&d->worker_state, IBIS_WORKER_STOPPED, __ATOMIC_RELEASE);
    return (void *)0;
}

/* Standardized 6-arg OffBitmap Peer Hook (`hdr.e_hook @ +0x34`) matching 'AUDL'/'VITL'/'FIZC' */
__attribute__((used, noinline))
u32 ibis_render_offbitmap(void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt, u32 sm) {
    if (sm != 2u && sm != 3u) return 0u; /* LiveView Shooting only (0 px in Menu/Playback!) */
    volatile struct ibis_data *d = DATA();
    if (__atomic_load_n(&d->shutdown, __ATOMIC_ACQUIRE) != 0u) return 0u;
    u32 mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (mode == (u32)IBIS_MODE_OFF || mode >= (u32)IBIS_MODE_COUNT) return 0u;
    u32 rseq = __atomic_load_n(&d->ready_seq, __ATOMIC_ACQUIRE);
    if (rseq == 0u) return 0u;
    if (!dst_virt) return 1u;

    ibis_peer_snap_t snap;
    u32 ok = 0u;
    for (u32 tries = 0u; tries < 4u; tries++) {
        u32 s1 = __atomic_load_n(&d->snap_seqlock, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;
        const volatile u8 *sp = (const volatile u8 *)&d->peer;
        u8 *dp = (u8 *)&snap;
        for (u32 i = 0u; i < (u32)sizeof(snap); i++) dp[i] = sp[i];
        u32 s2 = __atomic_load_n(&d->snap_seqlock, __ATOMIC_ACQUIRE);
        if (s1 == s2) { ok = 1u; break; }
    }
    if (!ok || snap.magic != IBIS_MAGIC) return 0u;

    u32 drawn = ibis_draw_offbitmap(dst_virt, bmp_w, bmp_h, rowpx, fmt, &snap);
    if (drawn) {
        d->drawn_seq = rseq;
        d->frames_blitted++;
    }
    return drawn;
}

/* =========================================================================
 * 5 Native Sony Menu Callbacks (`ibis_avail` pinned @ +0x40!)
 * ========================================================================= */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used, noinline))
#else
__attribute__((used, noinline))
#endif
u32 ibis_avail(void) {
    ensure_labels();
    return 0u;
}

__attribute__((used, noinline))
u32 ibis_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% Lock-Free & Syscall-Free Getter (0 svc, 0 bl, 0 blr — Capstone audited!) */
__attribute__((used, noinline))
u32 ibis_get(void) {
    volatile struct ibis_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= IBIS_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < IBIS_NROWS) ? m : 0u;
}

__attribute__((used, noinline))
void ibis_set(u32 raw_val) {
    volatile struct ibis_data *d = DATA();
    ensure_labels();
    if (raw_val < IBIS_NROWS) __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
}

__attribute__((used, noinline))
u32 ibis_commit(u32 alias) {
    static const char toast_msgs[IBIS_NROWS][32] = {
        "IBIS ASSIST \xC2\xB7 OFF",
        "IBIS ASSIST \xC2\xB7 AUTO <=1/15S",
        "IBIS ASSIST \xC2\xB7 ALWAYS ON",
        "IBIS ASSIST \xC2\xB7 ZOOM PILL ONLY",
    };
    static const u8 toast_acc[IBIS_NROWS] = {
        UX_ACCENT_SLATE,
        UX_ACCENT_TEAL,
        UX_ACCENT_CYAN,
        UX_ACCENT_CYAN,
    };

    volatile struct ibis_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;

    u32 idx = 99u;
    for (u32 i = 0u; i < IBIS_NROWS; i++) {
        if (IBIS_ALIASES[i] == alias) { idx = i; break; }
    }
    if (idx >= IBIS_NROWS && st >= 1u && st <= IBIS_NROWS) idx = st - 1u;
    if (idx >= IBIS_NROWS) return 0u;

    d->last = idx;
    __atomic_store_n(&d->mode, idx, __ATOMIC_RELEASE);
    ibis_emit_toast(toast_msgs[idx], UX_PRIO_ACTION, (u32)toast_acc[idx], 1500u);

    if (idx == (u32)IBIS_MODE_OFF) {
        __atomic_store_n(&d->ready_seq, 0u, __ATOMIC_RELEASE);
        d->peer.ibis_visible = 0u;
        d->peer.zoom_visible = 0u;
        request_appfw_redraw();
    } else {
        ensure_worker_started(d);
    }
    return 1u;
}
