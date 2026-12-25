/*
 * ddx_badpixel_block.c — Project a7C II v33.0 Freestanding PIC Block (`ddx_badpixel_c2_v1`)
 *                        Auto Hardware Bad-Pixel Projection (DDX) for Open Gate & FF 4K 60p
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53, CXD90057/IMX710)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Exclusive Ver. 2.01 Resource Allocation (Claimed #147, 0 Collisions, 0 Live-Leaf Leaks):
 *   - Donor Leaf : 0x05AE6AD8 (didx=0x02A3, grp=663, k=675<1425, sid=0x06FD unique,
 *                  scr=(0x02E1, 0x04B7) stock, nrows=3 stock, stmv=0101 stock, en9=0->1,
 *                  sole dead parent cont 0x05A823F0 cid=0x0297 vis4c=0 vis4e=0)
 *   - Native Rows: 3 contiguous dead iconless rows 0x05A9C1E0..0x05A9C350 (aliases 2735..2737):
 *                  Row 0 (2735): "Off"           (restores 100% stock CP DDX DB0/DB1 + bumps 0x01AA9F8E)
 *                  Row 1 (2736): "Auto (OG+60p)" (auto-tracks live OG 0x00115780 & FF60p 0x00117000)
 *                  Row 2 (2737): "OG 3:2 Only"   (unconditionally projects OG 0x08C0/0x0880, keeps 0x0821 stock)
 *   - RX Cave    : 0 B AP RX cave, 0 B CP RX cave, 0 NAND/NVRAM/license writes!
 *   - Peer ABI   : Standardized 64-byte header (`magic='DDXP'`, `version=1`, `e_avail=0x40`,
 *                  `e_teardown @ +0x30`, `e_peer_sync @ +0x34`) discoverable via `LEAF_VA + 0xA8`.
 *   - Toast Bus  : UXMB v1 (`UX_SRC_DDX = 34u`)
 *   - Concurrency: Lock-free `ddx_get()`; CAS-serialized `ddx_commit()`/`ddx_peer_sync()`/`ddx_teardown()`;
 *                  cooperative `scope_dmm_yield` (`DMYL`) handshake; transient 16 KB DMM bounce + transient
 *                  ~1 MB `mmap` workspace immediately freed on return (`mmap_live == 0` when idle).
 */
#include "ddx_badpixel_core.h"

typedef ddx_u8  u8;
typedef ddx_u16 u16;
typedef ddx_i16 i16;
typedef ddx_u32 u32;
typedef ddx_i32 i32;
typedef ddx_u64 u64;
typedef ddx_i64 i64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*tid_t_)(void);
typedef void  (*void_fn_t)(void);
typedef u32   (*reqid_t_)(void);
typedef void  (*ipc2_t_)(const void *in, void *out);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*sc_alloc_t)(u32 size, u32 *handle);
typedef int   (*sc_free_t)(u32 handle);
typedef int   (*sc_ccache_t)(int dir, u64 cp_addr, u32 len);
typedef u32   (*sc_xfer_t)(u32 dir, u64 src, u64 dst, u32 len);

struct ddx_label_slot {
    u32  va_a, va_b, exp_a, exp_b;
    char text[20];
};

#ifndef HOST_TEST
#include "ddx_badpixel_pool.h"
#else
#ifndef DDX_NLABELS
#define DDX_NLABELS 4u
static const u32 DDX_ALIASES[DDX_NROWS] = { 2735u, 2736u, 2737u };
#endif
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define DDX_DMA_CHUNK_BYTES   16384u
#define DDX_DMM_MAX_RETRIES   10u
#define DDX_DMM_RETRY_NS      15000000L /* 15 ms */

/* Standardized 64-byte Level 37 PIC block header at offset 0x00 of pb_block */
struct ddx_hdr {
    u32 magic, version; /* +0x00: 'DDXP', +0x04: 1 */
    u64 base;           /* +0x08: appFw.so load base */
    u64 data;           /* +0x10: 4 KB anonymous RW control page */
    u32 e_avail;        /* +0x18: 0x40 (pinned in .text.1avail, stored at LEAF_VA + 0xA8!) */
    u32 e_get;          /* +0x1c: lock-free getter */
    u32 e_set;          /* +0x20: stage alias */
    u32 e_commit;       /* +0x24: ENTER commit */
    u32 e_cond;         /* +0x28: availability/grey-out condition */
    u32 nrows;          /* +0x2c: 3 */
    u32 e_teardown;     /* +0x30: L38 clean CP DDX restore */
    u32 e_peer_sync;    /* +0x34: peer hook called by og_menu / ff60p_menu while quiescent */
    u32 pad0, pad1;     /* +0x38..+0x3f */
};

_Static_assert(sizeof(struct ddx_hdr) == 0x40u, "ddx_hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct ddx_hdr, e_avail)     == 0x18u, "hdr.e_avail");
_Static_assert(__builtin_offsetof(struct ddx_hdr, e_teardown)  == 0x30u, "hdr.e_teardown");
_Static_assert(__builtin_offsetof(struct ddx_hdr, e_peer_sync) == 0x34u, "hdr.e_peer_sync");

/* 4 KB anonymous RW volatile control page (H.data) */
struct ddx_data {
    /* 0x00..0x17: Standard L36/37/38 summary fields (dw[0..5]) */
    u32 staged, gets, commits, last, label, label_id;

    /* 0x18..0x4f: Core runtime status & telemetry (dw[6..19]) */
    u32 err;             /* +0x18 (dw[6]) */
    u32 last_sm;         /* +0x1c (dw[7]) */
    u32 last_alias;      /* +0x20 (dw[8]) */
    u32 mode;            /* +0x24 (dw[9]): 0=Off, 1=Auto(OG+60p), 2=OG Only */
    u32 applied_mask;    /* +0x28 (dw[10]): bit0=OG projected, bit1=FF60 projected */
    u32 ok_cnt;          /* +0x2c (dw[11]) */
    u32 fail_cnt;        /* +0x30 (dw[12]) */
    u32 busy;            /* +0x34 (dw[13]): CAS mutual exclusion */
    u32 mmap_live;       /* +0x38 (dw[14]): 1 only inside active apply, ALWAYS 0 when idle */
    u32 dmyl_held;       /* +0x3c (dw[15]): 1 only inside active DMA, ALWAYS 0 when idle */
    u32 proj_px_og;      /* +0x40 (dw[16]): total projected pixels (DB0+DB1, L+R) for OG */
    u32 proj_px_ff60;    /* +0x44 (dw[17]): total projected pixels (DB0+DB1, L+R) for FF60 */
    u32 gen_bumps;       /* +0x48 (dw[18]): monotonic 0x01AA9F8E reload bumps */
    u32 peer_syncs;      /* +0x4c (dw[19]): monotonic peer sync invocations */

    /* 0x50..0x6f */
    u32 teardown_cnt;    /* +0x50 */
    u32 last_og_reg;     /* +0x54 */
    u32 last_ff60_reg;   /* +0x58 */
    u32 last_crop_y;     /* +0x5c */
    u64 libsencore_base; /* +0x60 */
    u32 pad_ext[2];      /* +0x68..+0x6f */

    /* 0x70+: Exact stock key snapshots for DB0 & DB1 (enables bit-exact restore & PixelMap detect) */
    ddx_db_snapshot_t snap[2];

    /* libObj dynamic label records */
    u64 rec[2u * DDX_NLABELS];
};

_Static_assert(__builtin_offsetof(struct ddx_data, mode)         == 0x24u, "dw[9] mode");
_Static_assert(__builtin_offsetof(struct ddx_data, applied_mask) == 0x28u, "dw[10] applied_mask");
_Static_assert(__builtin_offsetof(struct ddx_data, busy)         == 0x34u, "dw[13] busy");
_Static_assert(__builtin_offsetof(struct ddx_data, mmap_live)    == 0x38u, "dw[14] mmap_live");
_Static_assert(__builtin_offsetof(struct ddx_data, dmyl_held)    == 0x3cu, "dw[15] dmyl_held");
_Static_assert(sizeof(struct ddx_data) <= 4096u, "ddx_data must fit in 4 KB control page");

/* Note: Under target ABI, ddx_get() returns raw_val (0..2) matching row+0x60;
 * ddx_set(raw_val) stages raw_val + 1; ddx_commit(alias) maps alias (2735..2737) -> mode (0..2). */
static u32 ddx_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < DDX_NROWS; i++) {
        if (DDX_ALIASES[i] == alias) return i;
    }
    return 0xFFFFFFFFu;
}

static void ddx_memcpy(void *dst, const void *src, u32 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0u; i < n; i++) d[i] = s[i];
}

static void ddx_memset(void *dst, u8 v, u32 n) {
    u8 *d = (u8 *)dst;
    for (u32 i = 0u; i < n; i++) d[i] = v;
}

/* Format concise integer toast message without libc/snprintf (0 FP/SIMD!) */
static void ddx_fmt_toast(char *out, u32 cap, const char *prefix, u32 px_cnt, const char *suffix) {
    u32 pos = 0u;
    while (*prefix && pos + 1u < cap) out[pos++] = *prefix++;
    if (px_cnt != 0xFFFFFFFFu) {
        char dig[12];
        u32 nd = 0u;
        u32 v = px_cnt;
        if (v == 0u) {
            dig[nd++] = '0';
        } else {
            while (v > 0u && nd < 10u) {
                dig[nd++] = (char)('0' + (v % 10u));
                v /= 10u;
            }
        }
        while (nd > 0u && pos + 1u < cap) out[pos++] = dig[--nd];
    }
    while (*suffix && pos + 1u < cap) out[pos++] = *suffix++;
    out[pos] = '\0';
}

/* ------------------------------------------------------------------ Platform HAL (Target vs Host Test) */
#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct ddx_hdr H = {
    DDX_MAGIC, DDX_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, DDX_NROWS, 0u, 0u, 0u, 0u
};

#define APPFW_FN(type, addr) ((type)(H.base + (addr)))
#define DATA()               ((volatile struct ddx_data *)H.data)

static inline i64 ddx_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static inline i64 ddx_sc(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3) {
    return ddx_sc6(nr, a0, a1, a2, a3, 0, 0);
}

static inline void ddx_dsb_sy(void) { __asm__ volatile("dsb sy" ::: "memory"); }

static void ddx_sleep_retry(void) {
    struct { i64 sec; i64 nsec; } ts = { 0, DDX_DMM_RETRY_NS };
    (void)ddx_sc(101, (i64)&ts, 0, 0, 0);
}

static int ddx_prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) if (p[i] != exp[i]) return 0;
    return 1;
}

static u32 read_sysmode(void) {
    if (!ddx_prologue_ok(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) return 0u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    if (!ddx_prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 1u; /* fail-closed */
    u32 *p = APPFW_FN(mode_t_, APPFW_REC_STAT_FN)();
    return p ? *p : 1u;
}

static int read_normal_movie_mode(u32 *out_smode) {
    if (!ddx_prologue_ok(H.base, APPFW_SHOOT_MODE_FN, G_SHOOTMODE, 2u)) return 0;
    u32 *p = APPFW_FN(mode_t_, APPFW_SHOOT_MODE_FN)();
    if (!p) return 0;
    u32 v = *p;
    if (out_smode) *out_smode = v;
    return ddx_is_normal_movie_shoot_mode(v);
}

static int uvc_streaming_active(void) {
    if (!ddx_prologue_ok(H.base, APPFW_UVC_MODE_FN, G_UVC_MODE, 5u)) return 0;
    return (*(const volatile u32 *)(H.base + APPFW_UVC_MODE_OFF) != 0u) ? 1 : 0;
}

static int movie_switch_prologues_ok(void) {
    return ddx_prologue_ok(H.base, APPFW_MODEL_GET_TID_FN,         G_GET_TID,       2u) &&
           ddx_prologue_ok(H.base, APPFW_RELEASE_MODEL_MUTEX_FN,   G_REL_MMUTEX,    2u) &&
           ddx_prologue_ok(H.base, APPFW_RESTRAINT_MODEL_MUTEX_FN, G_RES_MMUTEX,    2u) &&
           ddx_prologue_ok(H.base, APPFW_GET_IMG_REQ_ID_FN,        G_GET_REQ_ID,    2u) &&
           ddx_prologue_ok(H.base, APPFW_IMG_SET_STILL_EE_FN,      G_SET_STILL_EE,  2u) &&
           ddx_prologue_ok(H.base, APPFW_IMG_SET_MOVIE_EE_FN,      G_SET_MOVIE_EE,  2u) &&
           ddx_prologue_ok(H.base, APPFW_MPR_EXIT_REC_FN,          G_MPR_EXIT_REC,  2u) &&
           ddx_prologue_ok(H.base, APPFW_MPR_ENTER_REC_FN,         G_MPR_ENTER_REC, 2u);
}

static int model_lock_is_owned(void) {
    u64 tid = APPFW_FN(tid_t_, APPFW_MODEL_GET_TID_FN)();
    u64 owner = *(const volatile u64 *)(H.base + APPFW_MODEL_LOCK_OWNER);
    return (tid != 0UL && owner == tid) ? 1 : 0;
}

static void call_release_model_mutex(void)   { APPFW_FN(void_fn_t, APPFW_RELEASE_MODEL_MUTEX_FN)(); }
static void call_restraint_model_mutex(void) { APPFW_FN(void_fn_t, APPFW_RESTRAINT_MODEL_MUTEX_FN)(); }
static u32  call_get_img_req_id(void)        { return APPFW_FN(reqid_t_, APPFW_GET_IMG_REQ_ID_FN)(); }

static void call_img_set_still_ee(u32 req_id, u32 *out_err) {
    u32 in[2] = { req_id, 0u };
    *out_err = 1u;
    APPFW_FN(ipc2_t_, APPFW_IMG_SET_STILL_EE_FN)(in, out_err);
}

static void call_img_set_movie_ee(u32 req_id, u32 *out_err) {
    u32 in[2] = { req_id, 0u };
    *out_err = 1u;
    APPFW_FN(ipc2_t_, APPFW_IMG_SET_MOVIE_EE_FN)(in, out_err);
}

static void call_mpr_exit_rec(u32 *out_err) {
    u32 in[2] = { 0u, 0u };
    *out_err = 1u;
    APPFW_FN(ipc2_t_, APPFW_MPR_EXIT_REC_FN)(in, out_err);
}

static void call_mpr_enter_rec(u32 shoot_mode, u32 *out_err) {
    u32 in[8] = { shoot_mode, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    *out_err = 1u;
    APPFW_FN(ipc2_t_, APPFW_MPR_ENTER_REC_FN)(in, out_err);
}

static void ddx_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (H.base < 0x10000ULL) return;
    (void)ux_post_toast((ux_u64)H.base, UX_SRC_DDX, prio, accent, dur_ms, UX_TF_REPLACE_SRC, msg);
}

static int parse_hex_u64(const char *p, u64 *out, const char **end) {
    u64 v = 0ULL; u32 n = 0u;
    for (;;) {
        char c = *p; u32 d;
        if (c >= '0' && c <= '9') d = (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
        else break;
        v = (v << 4) | (u64)d; p++; n++;
    }
    *out = v; *end = p;
    return n > 0u;
}

static int ends_with_str(const char *s, u32 n, const char *suf, u32 m) {
    if (n < m) return 0;
    for (u32 i = 0u; i < m; i++) if (s[n - m + i] != suf[i]) return 0;
    return 1;
}

__attribute__((noinline))
static u64 resolve_libsencore_base(volatile struct ddx_data *d) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   __attribute__((aligned(8))) = "/libsencore.so";
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached >= 0x10000ULL &&
        ddx_prologue_ok(cached, LIBSC_ALLOC,  G_SC_ALLOC,  8u) &&
        ddx_prologue_ok(cached, LIBSC_FREE,   G_SC_FREE,   8u) &&
        ddx_prologue_ok(cached, LIBSC_CCACHE, G_SC_CCACHE, 8u) &&
        ddx_prologue_ok(cached, LIBSC_XFER,   G_SC_XFER,   8u)) {
        return cached;
    }
    i64 fd = ddx_sc(56, -100, (i64)s_maps, 0, 0);
    if (fd < 0) return 0ULL;
    u8 rbuf[512];
    char line[256];
    u32 ln = 0u; int over = 0; u64 found = 0ULL;
    for (;;) {
        i64 r = ddx_sc(63, fd, (i64)rbuf, (i64)sizeof(rbuf), 0);
        if (r <= 0) break;
        for (i64 i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && ln > 20u) {
                u64 lo = 0ULL, hi = 0ULL, foff = 0ULL;
                const char *p = line;
                if (parse_hex_u64(p, &lo, &p) && *p == '-' &&
                    parse_hex_u64(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] == 'r' && perms[2] == 'x' && perms[4] == ' ' &&
                        parse_hex_u64(perms + 5, &foff, &p) && foff == 0ULL &&
                        lo + LIBSC_MIN_RX <= hi && ends_with_str(line, ln, s_sc, 14u)) {
                        if (*(const volatile u32 *)lo == 0x464c457fu &&
                            ddx_prologue_ok(lo, LIBSC_ALLOC,  G_SC_ALLOC,  8u) &&
                            ddx_prologue_ok(lo, LIBSC_FREE,   G_SC_FREE,   8u) &&
                            ddx_prologue_ok(lo, LIBSC_CCACHE, G_SC_CCACHE, 8u) &&
                            ddx_prologue_ok(lo, LIBSC_XFER,   G_SC_XFER,   8u)) {
                            found = lo;
                        }
                    }
                }
            }
            ln = 0u; over = 0;
        }
        if (found) break;
    }
    (void)ddx_sc(57, fd, 0, 0, 0);
    if (found) __atomic_store_n(&d->libsencore_base, found, __ATOMIC_RELEASE);
    return found;
}

struct ddx_dma_io {
    sc_alloc_t   fn_alloc;
    sc_free_t    fn_free;
    sc_ccache_t  fn_ccache;
    sc_xfer_t    fn_xfer;
    u32          dmm_handle;
    u64          dmm_phys;
    i64          fd_mem;
    i64          map_raw;
    u64          map_len;
    volatile u8 *buf;
    int          dmyl_held;
};

__attribute__((noinline))
static u32 ddx_io_open(volatile struct ddx_data *d, struct ddx_dma_io *io) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    ddx_memset(io, 0, (u32)sizeof(*io));
    io->fd_mem = -1;

    u64 sc = resolve_libsencore_base(d);
    if (sc >= 0x10000ULL) {
        io->fn_alloc  = (sc_alloc_t)(sc + LIBSC_ALLOC);
        io->fn_free   = (sc_free_t)(sc + LIBSC_FREE);
        io->fn_ccache = (sc_ccache_t)(sc + LIBSC_CCACHE);
        io->fn_xfer   = (sc_xfer_t)(sc + LIBSC_XFER);
    } else if (H.base >= 0x10000ULL && ddx_prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) {
        static const char s_alloc[]  = "_Z9dmm_allocjPj";
        static const char s_free[]   = "_Z8dmm_freej";
        static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
        static const char s_xfer[]   = "sen_dma_transfer";
        dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
        io->fn_alloc  = (sc_alloc_t)dl(0, s_alloc);
        io->fn_free   = (sc_free_t)dl(0, s_free);
        io->fn_ccache = (sc_ccache_t)dl(0, s_ccache);
        io->fn_xfer   = (sc_xfer_t)dl(0, s_xfer);
    }
    if (!io->fn_alloc || !io->fn_free || !io->fn_ccache || !io->fn_xfer) return DDX_ERR_NO_SENCORE;

    io->dmyl_held = scope_dmm_yield_acquire((sdy_u64)H.base);
    if (io->dmyl_held) __atomic_store_n(&d->dmyl_held, 1u, __ATOMIC_RELEASE);

    u64 phys = 0ULL;
    u32 hdl  = 0u;
    for (u32 r = 0u; r < DDX_DMM_MAX_RETRIES; r++) {
        hdl = 0u;
        phys = io->fn_alloc(DDX_DMA_CHUNK_BYTES, &hdl);
        if (phys != 0ULL) break;
        ddx_sleep_retry();
    }
    if (phys == 0ULL || (phys & 0x3fULL) != 0ULL ||
        phys < 0x400000000ULL || phys + DDX_DMA_CHUNK_BYTES > 0x500000000ULL) {
        if (phys != 0ULL) (void)io->fn_free(hdl);
        if (io->dmyl_held) {
            scope_dmm_yield_release((sdy_u64)H.base);
            __atomic_store_n(&d->dmyl_held, 0u, __ATOMIC_RELEASE);
            io->dmyl_held = 0;
        }
        return DDX_ERR_DMM_ALLOC;
    }
    io->dmm_phys   = phys;
    io->dmm_handle = hdl;

    i64 fd = ddx_sc(56, -100, (i64)s_mem, 2 | 0x101000 /* O_RDWR | O_SYNC */, 0);
    if (fd < 0) {
        (void)io->fn_free(io->dmm_handle);
        if (io->dmyl_held) {
            scope_dmm_yield_release((sdy_u64)H.base);
            __atomic_store_n(&d->dmyl_held, 0u, __ATOMIC_RELEASE);
            io->dmyl_held = 0;
        }
        return DDX_ERR_DMA_IO;
    }
    io->fd_mem = fd;

    u64 lead   = phys & 0xfffULL;
    u64 maplen = (lead + (u64)DDX_DMA_CHUNK_BYTES + 0xfffULL) & ~0xfffULL;
    i64 m = ddx_sc6(222, 0, (i64)maplen, 3 /* PROT_RW */, 1 /* MAP_SHARED */,
                    fd, (i64)(phys - lead));
    if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL || m == 0L) {
        (void)ddx_sc(57, fd, 0, 0, 0);
        (void)io->fn_free(io->dmm_handle);
        if (io->dmyl_held) {
            scope_dmm_yield_release((sdy_u64)H.base);
            __atomic_store_n(&d->dmyl_held, 0u, __ATOMIC_RELEASE);
            io->dmyl_held = 0;
        }
        io->fd_mem = -1;
        return DDX_ERR_DMA_IO;
    }
    io->map_raw = m;
    io->map_len = maplen;
    io->buf     = (volatile u8 *)(m + (i64)lead);
    return DDX_ERR_OK;
}

__attribute__((noinline))
static void ddx_io_close(volatile struct ddx_data *d, struct ddx_dma_io *io) {
    if (io->map_raw) {
        (void)ddx_sc(215, io->map_raw, (i64)io->map_len, 0, 0);
        io->map_raw = 0;
    }
    if (io->fd_mem >= 0) {
        (void)ddx_sc(57, io->fd_mem, 0, 0, 0);
        io->fd_mem = -1;
    }
    if (io->dmm_phys) {
        (void)io->fn_free(io->dmm_handle);
        io->dmm_phys = 0ULL;
    }
    if (io->dmyl_held) {
        scope_dmm_yield_release((sdy_u64)H.base);
        __atomic_store_n(&d->dmyl_held, 0u, __ATOMIC_RELEASE);
        io->dmyl_held = 0;
    }
}

__attribute__((noinline))
static int ddx_cp_read(struct ddx_dma_io *io, u32 cp_va, void *dst, u32 len) {
    if (len == 0u || cp_va < DDX_CP_LO || cp_va > DDX_CP_DMA_HI - len) return 0;
    u8 *out = (u8 *)dst;
    u32 rem = len;
    u32 cur = cp_va;
    while (rem > 0u) {
        u32 base64 = cur & ~63u;
        u32 lead   = cur - base64;
        /* Keep aligned tail <= DDX_DMA_CHUNK_BYTES */
        u32 take = rem;
        if (ddx_align64(lead + take) > DDX_DMA_CHUNK_BYTES) {
            take = (DDX_DMA_CHUNK_BYTES - lead) & ~63u;
            if (take == 0u) take = DDX_DMA_CHUNK_BYTES - lead;
        }
        u32 span64 = ddx_align64(lead + take);
        if (span64 > DDX_DMA_CHUNK_BYTES) return 0;
        if (io->fn_ccache(0, (u64)base64, span64) != 0) return 0;
        ddx_dsb_sy();
        if (io->fn_xfer(0u, (u64)base64, io->dmm_phys, span64) != 0u) return 0;
        ddx_dsb_sy();
        for (u32 i = 0u; i < take; i++) out[i] = io->buf[lead + i];
        out += take;
        cur += take;
        rem -= take;
    }
    return 1;
}

__attribute__((noinline))
static int ddx_cp_write(struct ddx_dma_io *io, u32 cp_va, const void *src, u32 len) {
    if (len == 0u || cp_va < DDX_CP_LO || cp_va > DDX_CP_DMA_HI - len) return 0;
    const u8 *in = (const u8 *)src;
    u32 rem = len;
    u32 cur = cp_va;
    while (rem > 0u) {
        u32 base64 = cur & ~63u;
        u32 lead   = cur - base64;
        u32 take = rem;
        if (ddx_align64(lead + take) > DDX_DMA_CHUNK_BYTES) {
            take = (DDX_DMA_CHUNK_BYTES - lead) & ~63u;
            if (take == 0u) take = DDX_DMA_CHUNK_BYTES - lead;
        }
        u32 span64 = ddx_align64(lead + take);
        if (span64 > DDX_DMA_CHUNK_BYTES) return 0;
        /* If partial leading or trailing cache line, RMW cleanly from CP first! */
        if (lead != 0u || (lead + take) != span64) {
            if (io->fn_ccache(0, (u64)base64, span64) != 0) return 0;
            ddx_dsb_sy();
            if (io->fn_xfer(0u, (u64)base64, io->dmm_phys, span64) != 0u) return 0;
            ddx_dsb_sy();
        }
        for (u32 i = 0u; i < take; i++) io->buf[lead + i] = in[i];
        ddx_dsb_sy();
        if (io->fn_xfer(1u, io->dmm_phys, (u64)base64, span64) != 0u) return 0;
        if (io->fn_ccache(1, (u64)base64, span64) != 0) return 0;
        in  += take;
        cur += take;
        rem -= take;
    }
    return 1;
}

static ddx_work_t *ddx_work_alloc(volatile struct ddx_data *d) {
    u64 sz = (sizeof(ddx_work_t) + 4095ULL) & ~4095ULL;
    i64 m = ddx_sc6(222 /* SYS_mmap */, 0, (i64)sz, 3 /* PROT_RW */,
                    0x22 /* MAP_PRIVATE | MAP_ANONYMOUS */, -1, 0);
    if ((m & 0xfffL) != 0L || (u64)m >= 0xfffffffffffff000ULL || m == 0L) return 0;
    __atomic_store_n(&d->mmap_live, 1u, __ATOMIC_RELEASE);
    return (ddx_work_t *)m;
}

static void ddx_work_free(volatile struct ddx_data *d, ddx_work_t *w) {
    if (!w) return;
    u64 sz = (sizeof(ddx_work_t) + 4095ULL) & ~4095ULL;
    (void)ddx_sc(215 /* SYS_munmap */, (i64)w, (i64)sz, 0, 0);
    __atomic_store_n(&d->mmap_live, 0u, __ATOMIC_RELEASE);
}

__attribute__((noinline))
static u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct ddx_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;
    dlsym_t dl = APPFW_FN(dlsym_t, APPFW_DLSYM);
    u64 sym_inst = (u64)dl(0, s_inst);
    u64 lb = sym_inst - LIBOBJ_INST;
    if (!sym_inst || (lb & 0xfffULL) != 0ULL) return 2u;
    if (!ddx_prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !ddx_prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;
    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0ULL;
    if (!table) return 3u;

    for (u32 i = 0u; i < DDX_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + (u64)DDX_LABELS[i].va_a);
        u32 cur_b = *(const volatile u32 *)(H.base + (u64)DDX_LABELS[i].va_b);
        if ((cur_a != DDX_LABELS[i].exp_a && (cur_a >> 24u) != 1u) ||
            (cur_b != DDX_LABELS[i].exp_b && (cur_b >> 24u) != 1u)) return 4u;
    }

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[DDX_NLABELS];
    for (u32 i = 0u; i < DDX_NLABELS; i++) {
        d->rec[2u * i] = 0ULL; d->rec[2u * i + 1u] = 0ULL;
        int id = mk((void *)table, DDX_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    i64 fd = ddx_sc(56, -100, (i64)s_pm, 2 /* O_RDWR */, 0);
    if (fd < 0) return 5u;
    u32 rc = 1u;
    for (u32 i = 0u; i < DDX_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (ddx_sc(68, fd, (i64)&v, 4, (i64)(H.base + (u64)DDX_LABELS[i].va_a)) != 4 ||
            ddx_sc(68, fd, (i64)&v, 4, (i64)(H.base + (u64)DDX_LABELS[i].va_b)) != 4) {
            rc = 5u; break;
        }
    }
    (void)ddx_sc(57, fd, 0, 0, 0);
    if (rc == 1u) d->label_id = ids[0];
    return rc;
}

static void ensure_labels(void) {
    volatile struct ddx_data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) == 1u) return;
    u32 exp = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &exp, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return;
    u32 r = label_make();
    __atomic_store_n(&d->label, (r == 1u) ? 1u : 0u, __ATOMIC_RELEASE);
}
#else /* HOST_TEST stubs provided by test_ddx_badpixel_v1.c */
struct ddx_dma_io { int dummy; };
extern volatile struct ddx_data *host_ddx_data(void);
extern u32  host_read_sysmode(void);
extern u32  host_read_rec_status(void);
extern int  host_read_normal_movie_mode(u32 *out_smode);
extern int  host_uvc_active(void);
extern int  host_movie_prologues_ok(void);
extern int  host_model_lock_owned(void);
extern void host_release_model_mutex(void);
extern void host_restraint_model_mutex(void);
extern u32  host_get_img_req_id(void);
extern void host_img_set_still_ee(u32 req_id, u32 *out_err);
extern void host_img_set_movie_ee(u32 req_id, u32 *out_err);
extern void host_mpr_exit_rec(u32 *out_err);
extern void host_mpr_enter_rec(u32 shoot_mode, u32 *out_err);
extern void host_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms);
extern u32  host_io_open(volatile struct ddx_data *d, struct ddx_dma_io *io);
extern void host_io_close(volatile struct ddx_data *d, struct ddx_dma_io *io);
extern int  host_cp_read(struct ddx_dma_io *io, u32 cp_va, void *dst, u32 len);
extern int  host_cp_write(struct ddx_dma_io *io, u32 cp_va, const void *src, u32 len);
extern ddx_work_t *host_work_alloc(volatile struct ddx_data *d);
extern void host_work_free(volatile struct ddx_data *d, ddx_work_t *w);

#define DATA()                       host_ddx_data()
#define read_sysmode                 host_read_sysmode
#define read_rec_status              host_read_rec_status
#define read_normal_movie_mode       host_read_normal_movie_mode
#define uvc_streaming_active         host_uvc_active
#define movie_switch_prologues_ok    host_movie_prologues_ok
#define model_lock_is_owned          host_model_lock_owned
#define call_release_model_mutex     host_release_model_mutex
#define call_restraint_model_mutex   host_restraint_model_mutex
#define call_get_img_req_id          host_get_img_req_id
#define call_img_set_still_ee        host_img_set_still_ee
#define call_img_set_movie_ee        host_img_set_movie_ee
#define call_mpr_exit_rec            host_mpr_exit_rec
#define call_mpr_enter_rec           host_mpr_enter_rec
#define ddx_post_toast               host_post_toast
#define ddx_io_open                  host_io_open
#define ddx_io_close                 host_io_close
#define ddx_cp_read                  host_cp_read
#define ddx_cp_write                 host_cp_write
#define ddx_work_alloc               host_work_alloc
#define ddx_work_free                host_work_free
static void ensure_labels(void) { }
#endif

/* ------------------------------------------------------------------ Ver. 2.01 Movie Live-Switch Quiesce/Restart */
struct ddx_movie_ctx {
    u32 shoot_mode;
    int released_lock;
    int quiesced;
};

__attribute__((noinline))
static int ddx_movie_quiesce(u32 shoot_mode, struct ddx_movie_ctx *mq) {
    mq->shoot_mode    = shoot_mode;
    mq->released_lock = 0;
    mq->quiesced      = 0;
    if (!movie_switch_prologues_ok()) return 0;

    if (model_lock_is_owned()) {
        call_release_model_mutex();
        mq->released_lock = 1;
    }

    u32 mpr_err = 1u;
    call_mpr_exit_rec(&mpr_err);
    if (mpr_err != 0u) {
        if (mq->released_lock) { call_restraint_model_mutex(); mq->released_lock = 0; }
        return 0;
    }

    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_still_ee(req_id, &ee_err);
    if (ee_err != 0u) {
        u32 re_err = 1u;
        call_mpr_enter_rec(shoot_mode, &re_err);
        if (mq->released_lock) { call_restraint_model_mutex(); mq->released_lock = 0; }
        return 0;
    }
    mq->quiesced = 1;
    return 1;
}

__attribute__((noinline))
static int ddx_movie_restart(struct ddx_movie_ctx *mq) {
    if (!mq->quiesced) return 1;
    u32 req_id = call_get_img_req_id();
    u32 ee_err = 1u;
    call_img_set_movie_ee(req_id, &ee_err);

    u32 mpr_err = 1u;
    call_mpr_enter_rec(mq->shoot_mode, &mpr_err);

    if (mq->released_lock) {
        call_restraint_model_mutex();
        mq->released_lock = 0;
    }
    mq->quiesced = 0;
    return (ee_err == 0u && ddx_mpr_enter_err_ok(mpr_err)) ? 1 : 0;
}

/* ------------------------------------------------------------------ Transactional CP DDX Apply / Restore Engine */

static int ddx_bump_gen_counter(struct ddx_dma_io *io, volatile struct ddx_data *d) {
    u16 gen = 0u;
    if (!ddx_cp_read(io, DDX_CP_GEN_VA, &gen, 2u)) return 0;
    /* Increment u16 matching Sony 0x008DFD12..0x008DFD16; low byte changes so 0x008DFE2C reloads SRAM! */
    gen = (u16)(gen + 1u);
    if (!ddx_cp_write(io, DDX_CP_GEN_VA, &gen, 2u)) return 0;
    d->gen_bumps++;
    return 1;
}

/* Write back ONLY the modified fields of a DB header in safe order:
 *   1. span[] + attr[] (private slots >= orig_num_entries, invisible while key[] is stock)
 *   2. num_entries (if growing)
 *   3. key[] (atomically redirects ONLY the target drive_mode keys!)
 *   4. num_entries (if shrinking on restore, AFTER key[] is reverted to orig_entry_idx!) */
__attribute__((noinline))
static int ddx_write_db_hdr_transactional(struct ddx_dma_io *io,
                                          u32 db_va,
                                          const ddx_db_hdr_t *new_hdr,
                                          u32 old_num_entries,
                                          int is_restore) {
    u32 off_num  = (u32)__builtin_offsetof(ddx_db_hdr_t, num_entries);
    u32 off_key  = (u32)__builtin_offsetof(ddx_db_hdr_t, key);
    u32 off_span = (u32)__builtin_offsetof(ddx_db_hdr_t, span);
    u32 off_attr = (u32)__builtin_offsetof(ddx_db_hdr_t, attr);

    if (is_restore) {
        /* Restore order: revert key[] FIRST so CP never references >= orig_num_entries, THEN shrink num_entries! */
        u32 key_bytes = new_hdr->num_keys * (u32)sizeof(ddx_key_t);
        if (!ddx_cp_write(io, db_va + off_key, new_hdr->key, key_bytes)) return 0;
        if (!ddx_cp_write(io, db_va + off_num, &new_hdr->num_entries, 4u)) return 0;
        return 1;
    }

    if (new_hdr->num_entries > old_num_entries) {
        u32 added = new_hdr->num_entries - old_num_entries;
        if (!ddx_cp_write(io, db_va + off_span + old_num_entries * (u32)sizeof(ddx_span_t),
                          &new_hdr->span[old_num_entries], added * (u32)sizeof(ddx_span_t))) return 0;
        if (!ddx_cp_write(io, db_va + off_attr + old_num_entries * (u32)sizeof(ddx_attr_t),
                          &new_hdr->attr[old_num_entries], added * (u32)sizeof(ddx_attr_t))) return 0;
        if (!ddx_cp_write(io, db_va + off_num, &new_hdr->num_entries, 4u)) return 0;
    }
    u32 key_bytes = new_hdr->num_keys * (u32)sizeof(ddx_key_t);
    if (!ddx_cp_write(io, db_va + off_key, new_hdr->key, key_bytes)) return 0;
    return 1;
}

/* Load master 7032x4688 pixel list from a DB (0x8000 primary, 0xA000 L+R fallback).
 * Returns DDX_ERR_OK on success (setting *out_n), or error code. */
__attribute__((noinline))
static u32 ddx_load_master_pixels(struct ddx_dma_io *io,
                                  const ddx_db_hdr_t *db,
                                  ddx_work_t *w,
                                  u32 *out_n) {
    u16 idx_8000 = 0xFFFFu, idx_a000_l = 0xFFFFu, idx_a000_r = 0xFFFFu;
    ddx_find_master_sources(db, &idx_8000, &idx_a000_l, &idx_a000_r);
    *out_n = 0u;

    /* Primary: 0x8000 uncropped full-sensor 7032x4688 */
    if (idx_8000 != 0xFFFFu) {
        u32 va = ddx_entry_va(db, idx_8000);
        u32 sz = db->span[idx_8000].byte_size;
        if (sz >= 8u && (sz >> 2) <= DDX_MAX_RAW_WORDS) {
            if (!ddx_cp_read(io, va, w->ddx_raw, sz)) return DDX_ERR_DMA_IO;
            u32 cnt = 0u;
            i32 dx = (db->attr[idx_8000].flags & 0x02u) ? 0 : (i32)db->attr[idx_8000].x0;
            i32 dy = (db->attr[idx_8000].flags & 0x02u) ? 0 : (i32)db->attr[idx_8000].y0;
            if (!ddx_unpack_words(w->ddx_raw, sz >> 2, dx, dy, DDX_SENSOR_W, DDX_SENSOR_H,
                                  w->master, DDX_MAX_PIXELS, &cnt))
                return DDX_ERR_OVERFLOW;
            if (cnt > 0u || idx_a000_l == 0xFFFFu) {
                *out_n = ddx_sort_dedup_pos(w->master, cnt);
                return DDX_ERR_OK;
            }
        }
    }

    /* Automatic Fallback: merge 0xA000 Pipe 0 Left + Pipe 1 Right -> 7032x4688 */
    if (idx_a000_l != 0xFFFFu && idx_a000_r != 0xFFFFu) {
        u32 cnt = 0u;
        const u16 pair[2] = { idx_a000_l, idx_a000_r };
        for (u32 p = 0u; p < 2u; p++) {
            u16 idx = pair[p];
            u32 va = ddx_entry_va(db, idx);
            u32 sz = db->span[idx].byte_size;
            if (sz < 8u || (sz >> 2) > DDX_MAX_RAW_WORDS) return DDX_ERR_OVERFLOW;
            if (!ddx_cp_read(io, va, w->ddx_raw, sz)) return DDX_ERR_DMA_IO;
            i32 dx = (db->attr[idx].flags & 0x02u) ? 0 : (i32)db->attr[idx].x0;
            i32 dy = (db->attr[idx].flags & 0x02u) ? 0 : (i32)db->attr[idx].y0;
            if (!ddx_unpack_words(w->ddx_raw, sz >> 2, dx, dy, DDX_SENSOR_W, DDX_SENSOR_H,
                                  w->master, DDX_MAX_PIXELS, &cnt))
                return DDX_ERR_OVERFLOW;
        }
        *out_n = ddx_sort_dedup_pos(w->master, cnt);
        return DDX_ERR_OK;
    }

    return DDX_ERR_NO_MASTER;
}

/* Core transactional apply/restore engine. Caller holds d->busy CAS lock AND CP is quiescent
 * (either Stills sm==2, or Movie sm==3 already inside STILL_EE after ddx_movie_quiesce()).
 * If override_regs != 0, uses supplied og_reg_in/ff60_reg_in instead of reading CP 0x115780/0x117000. */
__attribute__((noinline))
static u32 ddx_apply_engine(volatile struct ddx_data *d,
                            u32 target_mode,
                            int override_regs,
                            u32 og_reg_in,
                            u32 ff60_reg_in) {
    struct ddx_dma_io io;
    u32 err = ddx_io_open(d, &io);
    if (err != DDX_ERR_OK) return err;

    ddx_work_t *w = ddx_work_alloc(d);
    if (!w) {
        ddx_io_close(d, &io);
        return DDX_ERR_MMAP;
    }

    /* 1. Pre-flight check global DDX enable flags in CP RAM */
    u32 cp_valid = 0u;
    u8  cp_dis   = 1u;
    if (!ddx_cp_read(&io, DDX_CP_VALID_VA, &cp_valid, 4u) ||
        !ddx_cp_read(&io, DDX_CP_DISABLE_VA, &cp_dis, 1u)) {
        err = DDX_ERR_DMA_IO;
        goto cleanup;
    }
    if (cp_valid == 0u || cp_dis != 0u) {
        err = DDX_ERR_DB_DISABLED;
        goto cleanup;
    }

    /* 2. Read live OG & FF60 mode registers (individually overridable when != 0xFFFFFFFFu) */
    u32 og_reg = og_reg_in, ff60_reg = ff60_reg_in;
    if (!override_regs || og_reg == 0xFFFFFFFFu) {
        if (!ddx_cp_read(&io, DDX_CP_OG_REG_VA, &og_reg, 4u)) og_reg = 0u;
    }
    if (!override_regs || ff60_reg == 0xFFFFFFFFu) {
        if (!ddx_cp_read(&io, DDX_CP_FF60_REG_VA, &ff60_reg, 4u)) ff60_reg = 0u;
    }
    d->last_og_reg   = og_reg;
    d->last_ff60_reg = ff60_reg;

    int want_og = 0, want_ff60 = 0;
    u16 ff60_crop_y = (u16)DDX_FF60_CROP_Y_16X9;
    ddx_resolve_targets(target_mode, og_reg, ff60_reg, &want_og, &want_ff60, &ff60_crop_y);
    d->last_crop_y = (u32)ff60_crop_y;

    /* 3. Read & strictly validate BOTH live CP defect databases (DB0 Factory + DB1 User) */
    if (!ddx_cp_read(&io, DDX_CP_DB0_VA, &w->db_hdr[0], (u32)sizeof(ddx_db_hdr_t)) ||
        !ddx_cp_read(&io, DDX_CP_DB1_VA, &w->db_hdr[1], (u32)sizeof(ddx_db_hdr_t))) {
        err = DDX_ERR_DMA_IO;
        goto cleanup;
    }
    if (!ddx_validate_db_hdr(&w->db_hdr[0], 0u) || !ddx_validate_db_hdr(&w->db_hdr[1], 1u)) {
        err = DDX_ERR_DB_CORRUPT;
        goto cleanup;
    }

    /* 4. Unwind any previous snapshot in-memory (detects Sony Pixel Mapping rebuild cleanly!) */
    ddx_db_snapshot_t cur_snap[2];
    ddx_memcpy(&cur_snap[0], (const void *)&d->snap[0], (u32)sizeof(cur_snap));
    int was_ours[2];
    was_ours[0] = ddx_revert_hdr_from_snapshot(&w->db_hdr[0], &cur_snap[0]);
    was_ours[1] = ddx_revert_hdr_from_snapshot(&w->db_hdr[1], &cur_snap[1]);

    const u32 db_vas[2] = { DDX_CP_DB0_VA, DDX_CP_DB1_VA };

    /* 5. Pure Restore path (Off, or Auto while both OG and FF60p are Off) */
    if (!want_og && !want_ff60) {
        int any_restored = 0;
        for (u32 b = 0u; b < 2u; b++) {
            if (was_ours[b]) {
                if (!ddx_write_db_hdr_transactional(&io, db_vas[b], &w->db_hdr[b],
                                                    w->db_hdr[b].num_entries, 1)) {
                    err = DDX_ERR_DMA_IO;
                    goto cleanup;
                }
                any_restored = 1;
            }
            ddx_memset(&cur_snap[b], 0, (u32)sizeof(ddx_db_snapshot_t));
        }
        ddx_memcpy((void *)&d->snap[0], &cur_snap[0], (u32)sizeof(cur_snap));
        d->applied_mask = 0u;
        d->proj_px_og   = 0u;
        d->proj_px_ff60 = 0u;
        if (any_restored) {
            if (!ddx_bump_gen_counter(&io, d)) { err = DDX_ERR_DMA_IO; goto cleanup; }
        }
        err = DDX_ERR_OK;
        goto cleanup;
    }

    /* 6. Active Projection Path: write ONLY into unused pool slack tail first (invisible to CP!),
     *    tracking exact hardware SRAM budgets across DB0 + DB1 (192 KB L / 128 KB R). */
    ddx_db_snapshot_t new_snap[2];
    ddx_memset(new_snap, 0, (u32)sizeof(new_snap));
    u32 stock_num_entries[2] = { w->db_hdr[0].num_entries, w->db_hdr[1].num_entries };
    int db_dirty[2] = { was_ours[0], was_ours[1] };

    u32 sram_db0_og_l = 0u, sram_db0_og_r = 0u;
    u32 sram_db0_ff_l = 0u, sram_db0_ff_r = 0u;
    u32 total_px_og = 0u, total_px_ff60 = 0u;

    for (u32 b = 0u; b < 2u; b++) {
        ddx_db_hdr_t *db = &w->db_hdr[b];
        u32 orig_ne = stock_num_entries[b];

        /* Count which target pipes actually exist in db->key[] */
        int has_og_l = 0, has_og_r = 0, has_ff_l = 0, has_ff_r = 0;
        for (u32 k = 0u; k < db->num_keys; k++) {
            if ((db->key[k].flags & 0x60u) != 0u) continue;
            u32 dm = db->key[k].drive_mode;
            u8  pp = db->key[k].flags & 3u;
            if (want_og && (dm == DDX_DRV_OG_NTSC || dm == DDX_DRV_OG_PAL)) {
                if (pp == 1u) has_og_l = 1;
                else if (pp == 2u) has_og_r = 1;
            }
            if (want_ff60 && dm == DDX_DRV_FF60) {
                if (pp == 1u) has_ff_l = 1;
                else if (pp == 2u) has_ff_r = 1;
            }
        }
        u32 slots_needed = (u32)(has_og_l + has_og_r + has_ff_l + has_ff_r);
        if (slots_needed == 0u) continue;
        if (orig_ne == 0u || orig_ne + slots_needed > DDX_MAX_ENTRIES) {
            err = DDX_ERR_NO_SLOTS;
            goto cleanup;
        }

        /* Load 7032x4688 master pixel list from camera's own DB */
        u32 n_master = 0u;
        u32 merr = ddx_load_master_pixels(&io, db, w, &n_master);
        if (merr != DDX_ERR_OK) {
            /* DB0 MUST have a master list; DB1 (User Pixel Mapping) may be empty/unpopulated on fresh cameras */
            if (b == 0u || merr != DDX_ERR_NO_MASTER) { err = merr; goto cleanup; }
            n_master = 0u;
        }

        /* Allocate strictly past stock high-water mark + 64 B guard (NEVER overwrites stock spans!) */
        u32 hi_water = ddx_compute_pool_high_water(db, orig_ne);
        u32 cursor   = ddx_align64(hi_water + 64u);
        if (cursor < hi_water || cursor >= db->pool_cap_bytes) {
            err = DDX_ERR_NO_SLACK;
            goto cleanup;
        }

        u16 slot_idx[4] = { 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu };
        const int need_proj[4] = { has_og_l, has_og_r, has_ff_l, has_ff_r };
        u32 next_ne = orig_ne;

        for (u32 p = 0u; p < 4u; p++) {
            if (!need_proj[p]) continue;
            /* Compute exact per-pipe hardware SRAM byte cap (192 KB L / 128 KB R across DB0 + DB1) */
            u32 max_sram;
            if (b == 0u) {
                max_sram = (p == DDX_PROJ_OG_L || p == DDX_PROJ_FF60_L)
                           ? (DDX_SRAM_CAP_L - 16u) : (DDX_SRAM_CAP_R - 16u);
            } else {
                u32 used0 = (p == DDX_PROJ_OG_L) ? sram_db0_og_l :
                            (p == DDX_PROJ_OG_R) ? sram_db0_og_r :
                            (p == DDX_PROJ_FF60_L) ? sram_db0_ff_l : sram_db0_ff_r;
                max_sram = (p == DDX_PROJ_OG_L || p == DDX_PROJ_FF60_L)
                           ? ((DDX_SRAM_CAP_L > used0) ? (DDX_SRAM_CAP_L - used0) : 0u)
                           : ((DDX_SRAM_CAP_R > used0) ? (DDX_SRAM_CAP_R - used0) : 0u);
            }
            if (max_sram > DDX_MAX_OUT_WORDS * 4u) max_sram = DDX_MAX_OUT_WORDS * 4u;

            ddx_attr_t pattr;
            u32 px_cnt = 0u;
            u32 out_bytes = ddx_project_and_pack(w->master, n_master, p, ff60_crop_y,
                                                 w->tmp_pos, DDX_MAX_PIXELS,
                                                 w->ddx_out, max_sram, &pattr, &px_cnt);
            if (out_bytes < 8u) { err = DDX_ERR_OVERFLOW; goto cleanup; }

            u32 need_span = ddx_align64(out_bytes);
            if (cursor > db->pool_cap_bytes || need_span > db->pool_cap_bytes - cursor) {
                err = DDX_ERR_NO_SLACK;
                goto cleanup;
            }

            /* Write projected DDX words into unused pool slack tail (invisible to CP until header commit!) */
            if (!ddx_cp_write(&io, db->pool_base_va + cursor, w->ddx_out, out_bytes)) {
                err = DDX_ERR_DMA_IO;
                goto cleanup;
            }

            u16 si = (u16)next_ne++;
            db->span[si].byte_offset = cursor;
            db->span[si].byte_size   = out_bytes;
            db->attr[si]             = pattr;
            slot_idx[p]              = si;
            cursor += need_span;

            if (b == 0u) {
                if (p == DDX_PROJ_OG_L)        sram_db0_og_l = ddx_align16(out_bytes);
                else if (p == DDX_PROJ_OG_R)   sram_db0_og_r = ddx_align16(out_bytes);
                else if (p == DDX_PROJ_FF60_L) sram_db0_ff_l = ddx_align16(out_bytes);
                else                           sram_db0_ff_r = ddx_align16(out_bytes);
            }
            if (p == DDX_PROJ_OG_L || p == DDX_PROJ_OG_R) total_px_og += px_cnt;
            else total_px_ff60 += px_cnt;
        }

        /* Redirect ONLY target keys in memory & record exact stock snapshot */
        new_snap[b].active           = 1u;
        new_snap[b].orig_pool_base   = db->pool_base_va;
        new_snap[b].orig_pool_cap    = db->pool_cap_bytes;
        new_snap[b].orig_num_entries = orig_ne;
        new_snap[b].new_num_entries  = next_ne;
        new_snap[b].n_saved          = 0u;

        for (u32 k = 0u; k < db->num_keys; k++) {
            if ((db->key[k].flags & 0x60u) != 0u) continue;
            u32 dm = db->key[k].drive_mode;
            u8  pp = db->key[k].flags & 3u;
            u16 target_slot = 0xFFFFu;
            if (want_og && (dm == DDX_DRV_OG_NTSC || dm == DDX_DRV_OG_PAL)) {
                if (pp == 1u) target_slot = slot_idx[DDX_PROJ_OG_L];
                else if (pp == 2u) target_slot = slot_idx[DDX_PROJ_OG_R];
            } else if (want_ff60 && dm == DDX_DRV_FF60) {
                if (pp == 1u) target_slot = slot_idx[DDX_PROJ_FF60_L];
                else if (pp == 2u) target_slot = slot_idx[DDX_PROJ_FF60_R];
            }
            if (target_slot == 0xFFFFu) continue;
            if (new_snap[b].n_saved >= DDX_MAX_SAVED_KEYS) { err = DDX_ERR_NO_SLOTS; goto cleanup; }
            ddx_saved_key_t *sk = &new_snap[b].saved[new_snap[b].n_saved++];
            sk->key_idx        = (u16)k;
            sk->orig_entry_idx = db->key[k].entry_idx;
            sk->new_entry_idx  = target_slot;
            sk->flags          = db->key[k].flags;
            sk->pad            = 0u;
            sk->drive_mode     = dm;
            db->key[k].entry_idx = target_slot;
        }
        db->num_entries = next_ne;
        db_dirty[b] = 1;
    }

    /* 7. Phase 2 Atomic Header Commit with reverse-order rollback if DB1 fails! */
    int db0_committed = 0;
    for (u32 b = 0u; b < 2u; b++) {
        if (!db_dirty[b]) continue;
        int restore_only = (new_snap[b].active == 0u) ? 1 : 0;
        if (!ddx_write_db_hdr_transactional(&io, db_vas[b], &w->db_hdr[b],
                                            stock_num_entries[b], restore_only)) {
            if (b == 1u && db0_committed && new_snap[0].active) {
                /* Transactional rollback of DB0 back to stock! */
                ddx_revert_hdr_from_snapshot(&w->db_hdr[0], &new_snap[0]);
                (void)ddx_write_db_hdr_transactional(&io, db_vas[0], &w->db_hdr[0],
                                                     stock_num_entries[0], 1);
            }
            err = DDX_ERR_DMA_IO;
            goto cleanup;
        }
        if (b == 0u) db0_committed = 1;
    }

    ddx_memcpy((void *)&d->snap[0], &new_snap[0], (u32)sizeof(new_snap));
    d->applied_mask = (want_og ? 1u : 0u) | (want_ff60 ? 2u : 0u);
    d->proj_px_og   = total_px_og;
    d->proj_px_ff60 = total_px_ff60;

    if (!ddx_bump_gen_counter(&io, d)) {
        err = DDX_ERR_DMA_IO;
        goto cleanup;
    }
    err = DDX_ERR_OK;

cleanup:
    ddx_work_free(d, w);
    ddx_io_close(d, &io);
    return err;
}

/* ------------------------------------------------------------------ Menu Callbacks & Peer / L38 Entry Points */

/* Sony appFw.so +0xA8 inhibit callback: 0 = AVAILABLE (enabled), non-zero = GREYED OUT (inhibited)! */
#ifndef HOST_TEST
__attribute__((section(".text.1avail"), used, noinline))
#endif
u32 ddx_avail(void) {
    ensure_labels();
    if (read_rec_status() != 0u) return 1u;
    u32 sm = read_sysmode();
    if (sm == 2u) return 0u;
    if (sm == 3u) {
        u32 smode = 0u;
        if (read_normal_movie_mode(&smode) && !uvc_streaming_active()) return 0u;
    }
    return 1u;
}

/* Sony appFw.so +0x70 visibility condition: 1 = visible in menu */
__attribute__((used, noinline))
u32 ddx_cond(void) {
    ensure_labels();
    return 1u;
}

/* Strictly lock-free getter: returns raw_val (0..2) matching row+0x60; 0 bl, 0 blr, 0 svc! */
__attribute__((used, noinline))
u32 ddx_get(void) {
    volatile struct ddx_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= DDX_NROWS) return st - 1u;
    u32 m = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    return (m < DDX_NROWS) ? m : 0u;
}

/* Sony appFw.so +0x80 setter: receives raw_val (0..2) matching row+0x60 */
__attribute__((used, noinline))
void ddx_set(u32 raw_val) {
    volatile struct ddx_data *d = DATA();
    ensure_labels();
    if (raw_val < DDX_NROWS) __atomic_store_n(&d->staged, raw_val + 1u, __ATOMIC_RELEASE);
}

__attribute__((used, noinline))
u32 ddx_commit(u32 alias) {
    volatile struct ddx_data *d = DATA();
    ensure_labels();
    u32 st = __atomic_exchange_n(&d->staged, 0u, __ATOMIC_ACQ_REL);
    d->commits++;
    d->last_alias = alias;

    u32 sm = read_sysmode();
    d->last_sm = sm;

    u32 target = ddx_mode_from_alias(alias);
    if (target >= DDX_NROWS && st >= 1u && st <= DDX_NROWS) target = st - 1u;
    if (target >= DDX_NROWS) {
        d->err = DDX_ERR_BAD_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (read_rec_status() != 0u) {
        d->err = DDX_ERR_REC_ACTIVE;
        d->fail_cnt++;
        ddx_post_toast("DDX * STOP REC FIRST", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (sm != 2u && sm != 3u) {
        d->err = DDX_ERR_NOT_ALLOWED;
        d->fail_cnt++;
        ddx_post_toast("DDX * STILLS OR MOVIE ONLY", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    u32 shoot_mode = 0u;
    if (sm == 3u && !read_normal_movie_mode(&shoot_mode)) {
        d->err = DDX_ERR_NOT_ALLOWED;
        d->fail_cnt++;
        ddx_post_toast("DDX * NOT IN S&Q / TL", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }
    if (uvc_streaming_active()) {
        d->err = DDX_ERR_UVC_ACTIVE;
        d->fail_cnt++;
        ddx_post_toast("DDX * UVC ACTIVE", UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
        return 0u;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->err = DDX_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    struct ddx_movie_ctx mq = { 0u, 0, 0 };
    u32 err = DDX_ERR_OK;
    if (sm == 3u) {
        if (!ddx_movie_quiesce(shoot_mode, &mq)) {
            err = DDX_ERR_QUIESCE;
            goto out_unlock;
        }
    }

    err = ddx_apply_engine(d, target, 0, 0u, 0u);

    if (mq.quiesced) {
        if (!ddx_movie_restart(&mq) && err == DDX_ERR_OK) {
            err = DDX_ERR_RESTART;
        }
    }

out_unlock:
    d->err = err;
    if (err == DDX_ERR_OK) {
        __atomic_store_n(&d->mode, target, __ATOMIC_RELEASE);
        d->last = alias;
        d->ok_cnt++;
        char msg[44];
        if (target == DDX_MODE_OFF) {
            ddx_fmt_toast(msg, (u32)sizeof(msg), "DDX * STOCK RESTORED", 0xFFFFFFFFu, "");
            ddx_post_toast(msg, UX_PRIO_INFO, UX_ACCENT_TEAL, 2600u);
        } else if (d->applied_mask == 3u) {
            ddx_fmt_toast(msg, (u32)sizeof(msg), "DDX * OG+60P ", d->proj_px_og + d->proj_px_ff60, "px");
            ddx_post_toast(msg, UX_PRIO_INFO, UX_ACCENT_GOLD, 2800u);
        } else if (d->applied_mask == 1u) {
            ddx_fmt_toast(msg, (u32)sizeof(msg), "DDX * OG 3:2 ", d->proj_px_og, "px");
            ddx_post_toast(msg, UX_PRIO_INFO, UX_ACCENT_GOLD, 2800u);
        } else if (d->applied_mask == 2u) {
            ddx_fmt_toast(msg, (u32)sizeof(msg), "DDX * FF 60P ", d->proj_px_ff60, "px");
            ddx_post_toast(msg, UX_PRIO_INFO, UX_ACCENT_CYAN, 2800u);
        } else {
            ddx_fmt_toast(msg, (u32)sizeof(msg), "DDX * AUTO ARMED (STOCK)", 0xFFFFFFFFu, "");
            ddx_post_toast(msg, UX_PRIO_INFO, UX_ACCENT_TEAL, 2600u);
        }
    } else {
        d->fail_cnt++;
        char msg[40];
        ddx_fmt_toast(msg, (u32)sizeof(msg), "DDX * ERR ", err, "");
        ddx_post_toast(msg, UX_PRIO_WARN, UX_ACCENT_WARN, 3000u);
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return (err == DDX_ERR_OK) ? 1u : 0u;
}

/* Standardized 'DDXP' peer sync entry point (+0x34 in ddx_hdr):
 * Invoked by og_menu_c2_v1 and ff60p_menu_c2_v1 WHILE CP is already quiescent (Stills or STILL_EE)!
 * Pass override_og_reg / override_ff60_reg (0xFFFFFFFFu = read live CP register instead). */
__attribute__((used, noinline))
u32 ddx_peer_sync(u32 og_reg_hint, u32 ff60_reg_hint) {
    volatile struct ddx_data *d = DATA();
    u32 cur_mode = __atomic_load_n(&d->mode, __ATOMIC_ACQUIRE);
    if (cur_mode == DDX_MODE_OFF) return DDX_ERR_OK; /* 0-overhead no-op when DDX is Off */

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return DDX_ERR_BUSY;

    d->peer_syncs++;
    int use_ov = (og_reg_hint != 0xFFFFFFFFu || ff60_reg_hint != 0xFFFFFFFFu) ? 1 : 0;
    u32 err = ddx_apply_engine(d, cur_mode, use_ov, og_reg_hint, ff60_reg_hint);
    d->err = err;
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return err;
}

/* Level 38 clean Put-Back entry point (+0x30 in ddx_hdr):
 * Restores CP DB0/DB1 keys & orig_num_entries + bumps 0x01AA9F8E BEFORE unmapping pb_block! */
__attribute__((used, noinline))
u32 ddx_teardown(void) {
    volatile struct ddx_data *d = DATA();
    d->teardown_cnt++;
    if (__atomic_load_n(&d->applied_mask, __ATOMIC_ACQUIRE) == 0u &&
        d->snap[0].active == 0u && d->snap[1].active == 0u) {
        __atomic_store_n(&d->mode, DDX_MODE_OFF, __ATOMIC_RELEASE);
        return DDX_ERR_OK;
    }
    if (read_rec_status() != 0u) return DDX_ERR_REC_ACTIVE;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return DDX_ERR_BUSY;
    u32 err = ddx_apply_engine(d, DDX_MODE_OFF, 1, 0u, 0u);
    if (err == DDX_ERR_OK) {
        __atomic_store_n(&d->mode, DDX_MODE_OFF, __ATOMIC_RELEASE);
    }
    d->err = err;
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return err;
}
