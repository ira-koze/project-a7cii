/*
 * af_spot_custom_block.c — Wave 24 G1: Real CP PDAF/CDAF Spot XS/XL & Custom Cinema Bars
 *                          (`af_spot_custom_c2_v1`, Levels 36/37/38 — 0 NVRAM, 0 ADRP, 0 LSE)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Donor leaf: 0x05AC06D8 (didx=0x43f, grp=1074, sid=0x07fe, 6 iconless rows 3319..3324 @ 0x05a852c0).
 * Drives BOTH:
 *   1. CP BOOT RAM W23_AF_BOX_REG @ 0x00115840 (64 B via sen_dma_transfer + sen_control_cache_cp + verify)
 *      consumed by af_spot_custom_cp_c2_v1's 4 CP chokepoints (leaving 0x0165cf50 100% untouched!).
 *   2. Live AP Reticle H.data->osd_active/osd_half_w/osd_half_h (+0x18/+0x1c/+0x20)
 *      consumed by af_spot_custom_reticle_c2_v1 @ 0x01655f00 (hook @ 0x251c754).
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
#else
typedef unsigned long long u64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef void  (*prop_notify_t)(u32 prop_id);

struct af_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[20];
};

#ifndef AFSPOT_INLINE_HOST_POOL
#include "af_spot_custom_pool.h"
#endif
#include "ux_toast_bus.h"

#define AFBX_MAGIC          0x58424641u /* 'AFBX' */
#define AFSPOT_NCHOICES     6u
#define CP_AF_BOX_REG_ADDR  0x00115840UL

#define AF_ERR_OK           0u
#define AF_ERR_ALIAS        1u
#define AF_ERR_SENCORE      2u
#define AF_ERR_DMM          3u
#define AF_ERR_DMA_WR       4u
#define AF_ERR_BUSY         5u

#define AF_DMM_RETRIES      8u
#define AF_DMM_RETRY_NS     15000000L

struct af_preset {
    u16 active;
    u16 box_w, box_h;
    u16 sat_w, sat_h;
    u16 osd_half_w, osd_half_h;
};

/* 6 verified presets: CP box (in 512x340 AF coord space) + AP reticle half-size (in OSD px) */
static const struct af_preset AF_PRESETS[AFSPOT_NCHOICES] = {
    { 0u,  0u,  0u,  0u,  0u,   0u,   0u }, /* 0: Stock (Off) */
    { 1u, 14u, 16u,  7u,  8u,  22u,  24u }, /* 1: Spot: XS (14x16) */
    { 1u, 79u, 64u, 40u, 32u, 118u,  96u }, /* 2: Spot: XL (79x64) */
    { 1u, 90u, 28u, 45u, 14u, 134u,  42u }, /* 3: Wide Bar (3:1) */
    { 1u, 28u, 90u, 14u, 45u,  42u, 134u }, /* 4: Tall Bar (1:3) */
    { 1u, 10u, 10u,  6u,  6u,  16u,  16u }, /* 5: Micro Spot */
};

/* On-wire 64-byte CP BOOT RAM register layout @ 0x00115840 */
struct cp_af_box_reg {
    u32 magic;      /* +0x00: 'AFBX' when active, 0 when Off */
    u16 box_w;      /* +0x04 */
    u16 box_h;      /* +0x06 */
    u16 sat_w;      /* +0x08 */
    u16 sat_h;      /* +0x0a */
    u16 mode_mask;  /* +0x0c: 0x0007 (Spot S/M/L) */
    u16 flags;      /* +0x0e */
    u32 pad[12];    /* +0x10..+0x3f */
};
_Static_assert(sizeof(struct cp_af_box_reg) == 64u, "cp_af_box_reg must be 64 B");

struct hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond;
    u32 e_putback;  /* +0x34: invoked by reclaim_pb_loader.c on Level 38 Put-Back */
    u32 pad[2];
};
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/*
 * ABI LOCKED WITH af_reticle_cave.S:
 *   +0x18 (dw[6]): osd_active
 *   +0x1c (dw[7]): osd_half_w
 *   +0x20 (dw[8]): osd_half_h
 */
struct data {
    volatile u32 staged;        /* +0x00 dw[0] */
    volatile u32 gets;          /* +0x04 dw[1] */
    volatile u32 commits;       /* +0x08 dw[2] */
    volatile u32 last;          /* +0x0c dw[3] */
    volatile u32 label;         /* +0x10 dw[4] */
    volatile u32 label_id;      /* +0x14 dw[5] */
    volatile u32 osd_active;    /* +0x18 dw[6] (CAVE ABI!) */
    volatile u32 osd_half_w;    /* +0x1c dw[7] (CAVE ABI!) */
    volatile u32 osd_half_h;    /* +0x20 dw[8] (CAVE ABI!) */
    volatile u32 cur_mode;      /* +0x24 dw[9] */
    volatile u32 err;           /* +0x28 dw[10] */
    volatile u32 ok_cnt;        /* +0x2c dw[11] */
    volatile u32 fail_cnt;      /* +0x30 dw[12] */
    volatile u32 busy;          /* +0x34 dw[13] */
    volatile u32 toast_sent;    /* +0x38 dw[14] */
    volatile u32 putback_cnt;   /* +0x3c dw[15] */
    u64 libsencore_base;
    u64 rec_labels[2u * AFSPOT_NLABELS];
};
_Static_assert(__builtin_offsetof(struct data, osd_active) == 0x18u, "osd_active at +0x18");
_Static_assert(__builtin_offsetof(struct data, osd_half_w) == 0x1cu, "osd_half_w at +0x1c");
_Static_assert(__builtin_offsetof(struct data, osd_half_h) == 0x20u, "osd_half_h at +0x20");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB page");

/* Pure host+target helpers */
static u32 af_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < AFSPOT_NCHOICES; i++) {
        if (AFSPOT_ALIASES[i] == alias) return i;
    }
    return 99u;
}

static void af_build_cp_reg(u32 mode, struct cp_af_box_reg *out) {
    u8 *p = (u8 *)out;
    for (u32 i = 0u; i < 64u; i++) p[i] = 0u;
    if (mode == 0u || mode >= AFSPOT_NCHOICES) return;
    const struct af_preset *pr = &AF_PRESETS[mode];
    out->magic     = AFBX_MAGIC;
    out->box_w     = pr->box_w;
    out->box_h     = pr->box_h;
    out->sat_w     = pr->sat_w;
    out->sat_h     = pr->sat_h;
    out->mode_mask = 0x0007u;
    out->flags     = (u16)mode;
}

static const char *af_toast_text(u32 mode) {
    static const char s0[] = "AF SPOT \xc2\xb7 STOCK";
    static const char s1[] = "AF SPOT \xc2\xb7 XS (14x16)";
    static const char s2[] = "AF SPOT \xc2\xb7 XL (79x64)";
    static const char s3[] = "AF SPOT \xc2\xb7 WIDE BAR 3:1";
    static const char s4[] = "AF SPOT \xc2\xb7 TALL BAR 1:3";
    static const char s5[] = "AF SPOT \xc2\xb7 MICRO SPOT";
    if (mode == 1u) return s1;
    if (mode == 2u) return s2;
    if (mode == 3u) return s3;
    if (mode == 4u) return s4;
    if (mode == 5u) return s5;
    return s0;
}

static u32 af_toast_accent(u32 mode) {
    if (mode == 0u) return UX_ACCENT_SLATE;
    if (mode == 5u) return UX_ACCENT_GOLD;
    return UX_ACCENT_CYAN;
}

struct af_dma_ops {
    int (*write_line_verify)(void *ctx, u64 cp_addr, const u8 in64[64]);
};

static u32 af_apply_tx(volatile struct data *d, u32 mode, const struct af_dma_ops *ops, void *ctx) {
    if (mode >= AFSPOT_NCHOICES) return AF_ERR_ALIAS;
    struct cp_af_box_reg reg;
    af_build_cp_reg(mode, &reg);

    if (!ops->write_line_verify(ctx, CP_AF_BOX_REG_ADDR, (const u8 *)&reg)) {
        return AF_ERR_DMA_WR;
    }

    const struct af_preset *pr = &AF_PRESETS[mode];
    __atomic_store_n(&d->osd_half_w, (u32)pr->osd_half_w, __ATOMIC_RELAXED);
    __atomic_store_n(&d->osd_half_h, (u32)pr->osd_half_h, __ATOMIC_RELAXED);
    __atomic_store_n(&d->osd_active, (u32)pr->active,     __ATOMIC_RELEASE);
    __atomic_store_n(&d->cur_mode,   mode,                __ATOMIC_RELEASE);
    d->ok_cnt++;
    return AF_ERR_OK;
}

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    AFBX_MAGIC, 1u, 0UL, 0UL,
    0x40u, 0x80u, 0xc0u, 0x100u, 0u, AFSPOT_NCHOICES,
    0x140u, 0u, { 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)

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
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static int parse_hex(const char *s, u64 *out, const char **end) {
    u64 v = 0UL;
    u32 n = 0u;
    for (;;) {
        char c = s[n];
        u64 d;
        if (c >= '0' && c <= '9') d = (u64)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u64)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u64)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
        n++;
    }
    if (!n) return 0;
    *out = v;
    *end = s + n;
    return 1;
}

static int ends_with(const char *s, u32 n, const char *suf, u32 m) {
    if (m > n) return 0;
    for (u32 i = 0u; i < m; i++) {
        if (s[n - m + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u64 find_sencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) return 0UL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 sc_base = 0UL;

    for (;;) {
        long r = sc3(63, fd, (long)rbuf, (long)sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && !sc_base && ends_with(line, ln, s_sc, 14u)) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p++ == '-' && parse_hex(p, &hi, &p) && *p++ == ' ') {
                    if (p[0] == 'r' && p[2] == 'x' && p[4] == ' ') {
                        p += 5;
                        if (parse_hex(p, &foff, &p) && foff == 0UL && hi - lo >= 0x14000UL) {
                            sc_base = lo;
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    sc1(57, fd);
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
        return sc_base;
    }
    return 0UL;
}

struct sc_io {
    alloc_t  alloc;
    free_t   free_;
    xfer_t   xfer;
    ccache_t ccache;
};

static int resolve_sencore(u64 sb, struct sc_io *io) {
    if (sb &&
        prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) &&
        prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) &&
        prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) &&
        prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        io->alloc  = (alloc_t)(sb + LIBSC_ALLOC);
        io->free_  = (free_t)(sb + LIBSC_FREE);
        io->ccache = (ccache_t)(sb + LIBSC_CCACHE);
        io->xfer   = (xfer_t)(sb + LIBSC_XFER);
        return 1;
    }
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0;
    dlsym_t ds = FN(dlsym_t, APPFW_DLSYM);
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    io->alloc  = (alloc_t)ds(0, s_alloc);
    io->free_  = (free_t)ds(0, s_free);
    io->xfer   = (xfer_t)ds(0, s_xfer);
    io->ccache = (ccache_t)ds(0, s_ccache);
    return (io->alloc && io->free_ && io->xfer && io->ccache) ? 1 : 0;
}

struct hw_dma_ctx {
    struct sc_io io;
    u64 phys;
    volatile u8 *buf;
};

static int hw_write_line_verify(void *vctx, u64 cp_addr, const u8 in64[64]) {
    struct hw_dma_ctx *c = (struct hw_dma_ctx *)vctx;
    for (u32 i = 0u; i < 64u; i++) c->buf[i] = in64[i];
    __asm__ volatile("dsb sy" ::: "memory");
    if (c->io.xfer(1u, c->phys, cp_addr, 64u) != 0u) return 0;
    c->io.ccache(1, cp_addr, 64u);

    for (u32 i = 0u; i < 64u; i++) c->buf[0x80u + i] = (u8)(~in64[i]);
    __asm__ volatile("dsb sy" ::: "memory");
    c->io.ccache(0, cp_addr, 64u);
    if (c->io.xfer(0u, cp_addr, c->phys + 0x80UL, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (u32 i = 0u; i < 64u; i++) {
        if (c->buf[0x80u + i] != in64[i]) return 0;
    }
    return 1;
}

static u32 af_apply_hw(u32 mode) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    volatile struct data *d = DATA();
    struct sc_io io;
    if (!resolve_sencore(find_sencore_base(), &io)) return AF_ERR_SENCORE;

    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 r = 0u; r < AF_DMM_RETRIES; r++) {
        handle = 0u;
        phys = io.alloc(4096u, &handle);
        if (phys) break;
        struct { long sec, nsec; } ts = { 0L, AF_DMM_RETRY_NS };
        sc2(101, (long)&ts, 0L);
    }
    if (!phys || (phys & 0x3fUL) || phys < 0x400000000UL || phys + 4096UL > 0x500000000UL) {
        if (phys) io.free_(handle);
        return AF_ERR_DMM;
    }

    long fd = sc3(56, -100, (long)s_mem, 2 | 0x101000);
    if (fd < 0) {
        io.free_(handle);
        return AF_ERR_DMA_WR;
    }
    u64 lead   = phys & 0xfffUL;
    u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
    long mp = sc6(222, 0, (long)maplen, 3, 1, fd, (long)(phys - lead));
    if ((mp & 0xfffL) != 0 || (u64)mp >= 0xfffffffffffff000UL) {
        sc1(57, fd);
        io.free_(handle);
        return AF_ERR_DMA_WR;
    }

    struct hw_dma_ctx ctx = { io, phys, (volatile u8 *)(mp + (long)lead) };
    struct af_dma_ops ops = { hw_write_line_verify };
    u32 err = af_apply_tx(d, mode, &ops, &ctx);

    sc2(215, mp, (long)maplen);
    sc1(57, fd);
    io.free_(handle);
    return err;
}

static void trigger_osd_redraw(void) {
    if (H.base < 0x10000UL) return;
    if (prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 4u)) {
        u64 dsb_va = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
        if (dsb_va == H.base + APPFW_DRAW_STATE_B_OFF) {
            *(volatile u32 *)dsb_va = 1u;
        }
    }
}

static void notify_leaf_sid(void) {
    if (H.base < 0x10000UL) return;
    u64 obs_map = *(const volatile u64 *)(H.base + APPFW_PROP_OBSMAP);
    if (obs_map < 0x10000UL || *(const volatile u64 *)(obs_map + 8UL) == 0UL) return;
    if (*(const volatile u8 *)(H.base + APPFW_PROP_READY1) == 0u ||
        *(const volatile u8 *)(H.base + APPFW_PROP_READY2) == 0u ||
        *(const volatile u64 *)(H.base + APPFW_PROP_BUCKETS) == 0UL) return;
    if (prologue_ok(H.base, APPFW_PROP_NOTIFY1, G_PROP1, 4u)) {
        FN(prop_notify_t, APPFW_PROP_NOTIFY1)(AFSPOT_LEAF_SID);
    }
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000UL) return 0u;

    u64 a  = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[AFSPOT_NLABELS];
    for (u32 i = 0u; i < AFSPOT_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + AFSPOT_LABELS[i].va_a);
        if (!(cur_a == AFSPOT_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (AFSPOT_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + AFSPOT_LABELS[i].va_b);
            if (!(cur_b == AFSPOT_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, AFSPOT_LABELS[i].text, (void *)&d->rec_labels[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < AFSPOT_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + AFSPOT_LABELS[i].va_a)) != 4) { code = 5u; break; }
        if (AFSPOT_LABELS[i].va_b) {
            if (sc4(68, fd, (long)&v, 4, (long)(H.base + AFSPOT_LABELS[i].va_b)) != 4) { code = 5u; break; }
        }
    }
    sc1(57, fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (d->label == 0u) d->label = label_init_once();
}

__attribute__((section(".text.1avail"), used))
u32 af_avail(void) {
    ensure_labels();
    return 0u; /* Sony inhibit ABI: 0=enabled, 1=greyed out */
}

__attribute__((section(".text.2get"), used))
u32 af_get(void) {
    ensure_labels();
    volatile struct data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= AFSPOT_NCHOICES) return st - 1u;
    u32 m = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    if (m >= AFSPOT_NCHOICES) m = 0u;
    return m;
}

__attribute__((section(".text.3set"), used))
u32 af_set(u32 raw) {
    volatile struct data *d = DATA();
    if (raw < AFSPOT_NCHOICES) __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    return 1u;
}

__attribute__((section(".text.4commit"), used))
u32 af_commit(u32 alias) {
    ensure_labels();
    volatile struct data *d = DATA();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last = alias;

    u32 m = af_mode_from_alias(alias);
    if (m >= AFSPOT_NCHOICES) {
        d->err = AF_ERR_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        d->err = AF_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    u32 err = af_apply_hw(m);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    d->err = err;
    if (err != AF_ERR_OK) {
        d->fail_cnt++;
        static const char s_err[] = "AF SPOT \xc2\xb7 CP DMA ERROR";
        if (ux_post_toast(H.base, UX_SRC_AFSPOT, UX_PRIO_WARN, UX_ACCENT_WARN, 3000u, UX_TF_REPLACE_SRC, s_err)) {
            d->toast_sent++;
            trigger_osd_redraw();
        }
        return 0u;
    }

    if (ux_post_toast(H.base, UX_SRC_AFSPOT, UX_PRIO_ACTION, af_toast_accent(m),
                      1500u, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, af_toast_text(m))) {
        d->toast_sent++;
    }
    trigger_osd_redraw();
    notify_leaf_sid();
    return 1u;
}

__attribute__((section(".text.5cond"), used))
u32 af_cond(void) {
    ensure_labels();
    return 1u;
}

__attribute__((section(".text.6putback"), used))
void af_putback(void) {
    volatile struct data *d = DATA();
    d->putback_cnt++;
    __atomic_store_n(&d->osd_active, 0u, __ATOMIC_RELEASE);
    if (d->cur_mode == 0u) return;
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    (void)af_apply_hw(0u);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    trigger_osd_redraw();
}
#endif /* HOST_TEST */
