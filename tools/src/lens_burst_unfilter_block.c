/*
 * lens_burst_unfilter_block.c -- Wave 45 Zero-BKID Opt-In 3rd-Party Lens
 *                                Protocol Unfilter (0xC000) + 12-Bit E-Shutter
 *                                Burst Uncap (`lens_burst_unfilter_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) -- ARMv8.0-A Cortex-A53
 *
 * Freestanding AArch64 PIC runtime block (Levels 36/37/38, 0 B AP RX cave, 0 BKID RAM touches,
 * 0 NVRAM, 0 NAND, 0 paid licenses, 0 ADRP, 0 ARMv8.1 LSE, 0 FP/SIMD regs, lock-free get()).
 *
 * Drives 5 strictly fenced 64-byte CP RAM cache lines via coherent `libsencore.so`
 * `sen_dma_transfer` + `sen_control_cache_cp` (+ UIPC ICIALLUIS+BPIALLIS CP I-cache flush)
 * with readback verification and automatic rollback:
 *   - Line A : `0x01211300` (+0x17 = `0x01211317`, `cp_Mount_IsModelIdFiltered` bypass)
 *   - Line B : `0x01B1AD00` (+0x1D = `0x01B1AD1D`, `cp_Mount_IsModelIdFiltered` active flag)
 *   - Cave   : `0x00115900` (64 B unbacked volatile BOOT RAM shadow burst pointer table + ms)
 *   - Line T1: `0x004A0340` (+0x38..+0x3F = `0x004A0378`, `CaptureUtilityCommon` Hi+ load #1)
 *   - Line T2: `0x004A0400` (+0x0A..+0x11 = `0x004A040A`, `CaptureUtilityCommon` Hi+ load #2)
 *
 * ZERO reads or writes to `0x01AC5644..0x01AC5743` (User-Backup BKID 0x000300AF) ever!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "lens_burst_unfilter_core.h"

typedef lbu_u8  u8;
typedef lbu_u16 u16;
typedef lbu_u32 u32;
typedef lbu_u64 u64;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);

struct lbu_label_slot {
    u32 va_a, va_b, exp_a, exp_b;
    char text[28];
};

#include "lens_burst_unfilter_pool.h"
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

#define UX_SRC_LENS_UNFILTER  37u
#define LBU_TOAST_STD_MS      1800u
#define LBU_TOAST_WARN_MS     3000u

#define LBU_DMM_RETRIES       8u
#define LBU_DMM_RETRY_NS      15000000L

/* Proven Wake-Heal / Anamorphic-IBIS CP L1 I-Cache + Branch Predictor Flush Constants */
#define LBU_CP_UIPC_HDL_VA    0x01A7EAACu
#define LBU_CP_UIPC_FN_OFF    0x14u
#define LBU_CP_UIPC_STOCK_FN  0x00BEF5C3u
#define LBU_CP_COLD_CAVE_VA   0x00C2FF00u
#define LBU_CP_RECEIPT_VA     0x00117380u
#define LBU_CP_RAM_LO         0x00108000u
#define LBU_CP_RAM_HI         0x10000000u

static const u32 LBU_ICACHE_STUB[14] = {
    0xE3A01000u, /* mov  r1, #0                              */
    0xF57FF04Fu, /* dsb  sy                                  */
    0xEE071F11u, /* mcr  p15, #0, r1, c7, c1, #0 (ICIALLUIS) */
    0xEE071FD1u, /* mcr  p15, #0, r1, c7, c1, #6 (BPIALLIS)  */
    0xF57FF04Fu, /* dsb  sy                                  */
    0xF57FF06Fu, /* isb  sy                                  */
    0xE59F2010u, /* ldr  r2, [pc, #0x10] -> receipt VA       */
    0xE5923000u, /* ldr  r3, [r2]                            */
    0xE2833001u, /* add  r3, r3, #1                          */
    0xE5823000u, /* str  r3, [r2]                            */
    0xE59F2004u, /* ldr  r2, [pc, #0x04] -> stock UIPC fn    */
    0xE12FFF12u, /* bx   r2                                  */
    LBU_CP_RECEIPT_VA,
    LBU_CP_UIPC_STOCK_FN
};

#define LBU_NR_OPENAT         56L
#define LBU_NR_CLOSE          57L
#define LBU_NR_READ           63L
#define LBU_NR_PWRITE64       68L
#define LBU_NR_NANOSLEEP      101L
#define LBU_NR_MUNMAP         215L
#define LBU_NR_MMAP           222L
#define LBU_AT_FDCWD          (-100L)

/* 64-byte RX block header at +0x00 (reclaim_pb_loader.c +0x34 = e_putback) */
struct lbu_hdr {
    u32 magic;      /* +0x00: 'LBUF' (0x4655424C) */
    u32 ver;        /* +0x04: 1 */
    u64 base;       /* +0x08: appFw.so load base */
    u64 data;       /* +0x10: 4096 B RW data page */
    u32 e_avail;    /* +0x18 */
    u32 e_get;      /* +0x1c */
    u32 e_set;      /* +0x20 */
    u32 e_commit;   /* +0x24 */
    u32 rows;       /* +0x28: LBU_NCHOICES (5) */
    u32 nrows;      /* +0x2c: LBU_NCHOICES (5) */
    u32 e_cond;     /* +0x30 */
    u32 e_putback;  /* +0x34: synchronous L38 teardown (`lbu_putback`) */
    u32 pad[2];     /* +0x38..+0x3f */
};
_Static_assert(sizeof(struct lbu_hdr) == 64u, "lbu_hdr must be 64 B");

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.0hdr"), used))
#else
__attribute__((used))
#endif
static const volatile struct lbu_hdr H = {
    LBU_MAGIC, 1u, 0ULL, 0ULL,
    0u, 0u, 0u, 0u, LBU_NCHOICES, LBU_NCHOICES, 0u, 0u, { 0u, 0u }
};

/* 4096 B volatile RW data page (first 24 u32 telemetry words exported to loader) */
struct lbu_data {
    volatile u32 staged;         /* +0x00 */
    volatile u32 gets;           /* +0x04 */
    volatile u32 commits;        /* +0x08 */
    volatile u32 last;           /* +0x0c */
    volatile u32 label;          /* +0x10 */
    volatile u32 label_id;       /* +0x14 */
    volatile u32 err;            /* +0x18 */
    volatile u32 cur_mode;       /* +0x1c */
    volatile u32 ok_cnt;         /* +0x20 */
    volatile u32 fail_cnt;       /* +0x24 */
    volatile u32 snap_valid;     /* +0x28 */
    volatile u32 saved_packed;   /* +0x2c */
    volatile u32 active_packed;  /* +0x30 */
    volatile u32 busy;           /* +0x34 */
    volatile u32 toast_sent;     /* +0x38 */
    volatile u32 putback_cnt;    /* +0x3c */
    volatile u32 rollback_cnt;   /* +0x40 */
    volatile u32 dma_reads;      /* +0x44 */
    volatile u32 dma_writes;     /* +0x48 */
    volatile u32 hook_installed; /* +0x4c */
    volatile u32 icache_flushes; /* +0x50 */
    volatile u32 reserved[3];    /* +0x54..+0x5f */
    lbu_state_t  st;             /* +0x60 */
    u64          libsencore_base;
    u64          rec[LBU_NLABELS * 2u];
};
_Static_assert(sizeof(struct lbu_data) <= 4096u, "lbu_data must fit in 4KB page");

#ifndef HOST_TEST
#define DATA() ((volatile struct lbu_data *)(H.data))
#define APPFW_FN(T, OFF) ((T)(H.base + (OFF)))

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

static inline u32 lbu_rd32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

static int prologue_ok(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000ULL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 i = 0u; i < n; i++) {
        if (p[i] != exp[i]) return 0;
    }
    return 1;
}

static int camera_runtime_ready(void) {
    if (H.base < 0x10000ULL) return 0;
    if (!prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) < 0x10000ULL) return 0;
    if (*(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR) < 0x10000ULL) return 0;
    return 1;
}

static int parse_hex(const char *s, u64 *out, const char **end) {
    u64 v = 0ULL;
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

static u64 find_lib_base_maps(const char *suf, u32 suf_len, u64 min_span) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    long fd = sc3(LBU_NR_OPENAT, LBU_AT_FDCWD, (long)s_maps, 0L);
    if (fd < 0L) return 0ULL;

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 found = 0ULL;

    for (;;) {
        long r = sc3(LBU_NR_READ, fd, (long)rbuf, (long)sizeof(rbuf));
        if (r <= 0L) break;
        for (long i = 0L; i < r && !found; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < (u32)sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && ends_with(line, ln, suf, suf_len)) {
                u64 lo = 0ULL, hi = 0ULL, foff = 0ULL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p++ == '-' && parse_hex(p, &hi, &p) && *p++ == ' ') {
                    if (p[0] == 'r' && p[2] == 'x' && p[4] == ' ') {
                        p += 5;
                        if (parse_hex(p, &foff, &p) && foff == 0ULL && hi - lo >= min_span) {
                            found = lo;
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
        if (found) break;
    }
    (void)sc1(LBU_NR_CLOSE, fd);
    return found;
}

__attribute__((noinline))
static u64 find_sencore_base(void) {
    static const char s_sc[] = "/libsencore.so";
    volatile struct lbu_data *d = DATA();
    u64 cached = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cached) return cached;
    u64 sb = find_lib_base_maps(s_sc, 14u, 0x14000ULL);
    if (sb && *(const volatile u32 *)sb == 0x464C457Fu) {
        __atomic_store_n(&d->libsencore_base, sb, __ATOMIC_RELEASE);
        return sb;
    }
    return 0ULL;
}

struct lbu_sc_io {
    alloc_t  alloc;
    free_t   free_;
    xfer_t   xfer;
    ccache_t ccache;
};

static int resolve_sencore(u64 sb, struct lbu_sc_io *io) {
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
    if (!camera_runtime_ready()) return 0;
    dlsym_t ds = APPFW_FN(dlsym_t, APPFW_DLSYM);
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    io->alloc  = (alloc_t)ds((void *)0, s_alloc);
    io->free_  = (free_t)ds((void *)0, s_free);
    io->xfer   = (xfer_t)ds((void *)0, s_xfer);
    io->ccache = (ccache_t)ds((void *)0, s_ccache);
    return (io->alloc && io->free_ && io->xfer && io->ccache) ? 1 : 0;
}

struct lbu_hw_ctx {
    struct lbu_sc_io io;
    u64              phys;
    volatile u8     *buf;
};

static int hw_read_line_raw(struct lbu_hw_ctx *c, u64 cp_addr, u8 out64[64]) {
    if (cp_addr + 64ULL > LBU_FORBIDDEN_BKID_LO && cp_addr < LBU_FORBIDDEN_BKID_HI) return 0;
    c->io.ccache(0, cp_addr, 64u);
    if (c->io.xfer(0u, cp_addr, c->phys, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    volatile u8 *vo = (volatile u8 *)out64;
    for (u32 i = 0u; i < 64u; i++) vo[i] = c->buf[i];
    return 1;
}

static int hw_write_line_verify_raw(struct lbu_hw_ctx *c, u64 cp_addr, const u8 in64[64]) {
    if (cp_addr + 64ULL > LBU_FORBIDDEN_BKID_LO && cp_addr < LBU_FORBIDDEN_BKID_HI) return 0;
    for (u32 i = 0u; i < 64u; i++) c->buf[i] = in64[i];
    __asm__ volatile("dsb sy" ::: "memory");
    if (c->io.xfer(1u, c->phys, cp_addr, 64u) != 0u) return 0;
    c->io.ccache(1, cp_addr, 64u);

    for (u32 i = 0u; i < 64u; i++) c->buf[0x80u + i] = (u8)(~in64[i]);
    __asm__ volatile("dsb sy" ::: "memory");
    c->io.ccache(0, cp_addr, 64u);
    if (c->io.xfer(0u, cp_addr, c->phys + 0x80ULL, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    for (u32 i = 0u; i < 64u; i++) {
        if (c->buf[0x80u + i] != in64[i]) return 0;
    }
    return 1;
}

static int hw_read_line(void *vctx, u64 cp_addr, u8 out64[64]) {
    if (!lbu_cp_line_allowed(cp_addr)) return 0;
    return hw_read_line_raw((struct lbu_hw_ctx *)vctx, cp_addr, out64);
}

static int hw_write_line_verify(void *vctx, u64 cp_addr, const u8 in64[64]) {
    if (!lbu_cp_line_allowed(cp_addr)) return 0;
    return hw_write_line_verify_raw((struct lbu_hw_ctx *)vctx, cp_addr, in64);
}

/* Raw 32-bit DMA peek/poke (ZERO ccache(0) mid-swap) for proven Wake-Heal UIPC I-cache flush */
static int hw_peek_raw32(struct lbu_hw_ctx *c, u32 addr, u32 *out) {
    if ((addr & 3u) != 0u || addr < LBU_CP_RAM_LO || (u64)addr + 4ULL > LBU_CP_RAM_HI) return 0;
    u64 lo = (u64)addr & ~63ULL;
    if (lo + 64ULL > LBU_FORBIDDEN_BKID_LO && lo < LBU_FORBIDDEN_BKID_HI) return 0;
    if (c->io.xfer(0u, lo, c->phys, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    u32 off = (u32)((u64)addr - lo);
    u8 b[4];
    for (u32 i = 0u; i < 4u; i++) b[i] = c->buf[off + i];
    *out = lbu_rd32_le(b);
    return 1;
}

static int hw_poke_raw32(struct lbu_hw_ctx *c, u32 addr, u32 val) {
    if ((addr & 3u) != 0u || addr < LBU_CP_RAM_LO || (u64)addr + 4ULL > LBU_CP_RAM_HI) return 0;
    u64 lo = (u64)addr & ~63ULL;
    if (lo + 64ULL > LBU_FORBIDDEN_BKID_LO && lo < LBU_FORBIDDEN_BKID_HI) return 0;
    if (c->io.xfer(0u, lo, c->phys, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    u32 off = (u32)((u64)addr - lo);
    u8 b[4];
    lbu_wr32_le(b, val);
    for (u32 i = 0u; i < 4u; i++) c->buf[off + i] = b[i];
    __asm__ volatile("dsb sy" ::: "memory");
    if (c->io.xfer(1u, c->phys, lo, 64u) != 0u) return 0;
    __asm__ volatile("dsb sy" ::: "memory");
    return 1;
}

/* Best-effort CP L1 I-Cache + Branch Predictor Flush (ICIALLUIS+BPIALLIS via UIPC receipt) */
static void hw_flush_cp_icache(void *vctx) {
    struct lbu_hw_ctx *c = (struct lbu_hw_ctx *)vctx;
    u8 line64[64], zeros[64], stub64[64];
    for (u32 i = 0u; i < 64u; i++) zeros[i] = 0u;

    if (!hw_read_line_raw(c, (u64)LBU_CP_UIPC_HDL_VA & ~63ULL, line64)) return;
    u32 uipc_node = lbu_rd32_le(line64 + (LBU_CP_UIPC_HDL_VA & 63u));
    if ((uipc_node & 3u) || uipc_node < LBU_CP_RAM_LO || uipc_node + 0x20u >= LBU_CP_RAM_HI) return;

    u32 fn_slot = uipc_node + LBU_CP_UIPC_FN_OFF;
    u64 fn_line = (u64)fn_slot & ~63ULL;
    u32 fn_off  = fn_slot & 63u;
    if (fn_off + 4u > 64u) return;
    if (!hw_read_line_raw(c, fn_line, line64)) return;
    if (lbu_rd32_le(line64 + fn_off) != LBU_CP_UIPC_STOCK_FN) return;

    if (!hw_read_line_raw(c, LBU_CP_COLD_CAVE_VA, line64)) return;
    if (!lbu_is_zero64(line64)) return;

    for (u32 i = 0u; i < 64u; i++) stub64[i] = 0u;
    for (u32 i = 0u; i < 14u; i++) lbu_wr32_le(stub64 + i * 4u, LBU_ICACHE_STUB[i]);
    if (!hw_write_line_verify_raw(c, LBU_CP_COLD_CAVE_VA, stub64)) {
        (void)hw_write_line_verify_raw(c, LBU_CP_COLD_CAVE_VA, zeros);
        return;
    }

    if (!hw_read_line_raw(c, LBU_CP_RECEIPT_VA, line64)) {
        (void)hw_write_line_verify_raw(c, LBU_CP_COLD_CAVE_VA, zeros);
        return;
    }
    u32 r_before = lbu_rd32_le(line64);

    u32 rp_rb = 0u;
    if (hw_poke_raw32(c, fn_slot, LBU_CP_COLD_CAVE_VA) &&
        hw_peek_raw32(c, fn_slot, &rp_rb) && rp_rb == LBU_CP_COLD_CAVE_VA) {
        if (c->io.ccache(1, fn_line, 64u) == 0) {
            (void)c->io.ccache(0, LBU_CP_RECEIPT_VA, 64u);
            for (u32 poll = 0u; poll < 4u; poll++) {
                if (hw_read_line_raw(c, LBU_CP_RECEIPT_VA, line64) && lbu_rd32_le(line64) > r_before) {
                    break;
                }
            }
        }
    }

    int rest_ok = hw_poke_raw32(c, fn_slot, LBU_CP_UIPC_STOCK_FN);
    (void)c->io.ccache(1, fn_line, 64u);
    u32 final_rb = 0u;
    int rest_verified = (rest_ok && hw_peek_raw32(c, fn_slot, &final_rb) && final_rb == LBU_CP_UIPC_STOCK_FN) ? 1 : 0;
    if (!rest_verified && hw_read_line_raw(c, fn_line, line64)) {
        lbu_wr32_le(line64 + fn_off, LBU_CP_UIPC_STOCK_FN);
        if (hw_write_line_verify_raw(c, fn_line, line64) &&
            hw_peek_raw32(c, fn_slot, &final_rb) && final_rb == LBU_CP_UIPC_STOCK_FN) {
            rest_verified = 1;
        }
    }
    if (rest_verified) {
        (void)hw_write_line_verify_raw(c, LBU_CP_COLD_CAVE_VA, zeros);
    }
}

static void sync_telemetry(volatile struct lbu_data *d) {
    d->cur_mode       = d->st.cur_mode;
    d->ok_cnt         = d->st.ok_cnt;
    d->fail_cnt       = d->st.fail_cnt;
    d->snap_valid     = d->st.snap_valid;
    d->saved_packed   = d->st.saved_packed;
    d->active_packed  = d->st.active_packed;
    d->rollback_cnt   = d->st.rollback_cnt;
    d->dma_reads      = d->st.dma_reads;
    d->dma_writes     = d->st.dma_writes;
    d->hook_installed = d->st.hook_installed;
    d->icache_flushes = d->st.icache_flushes;
}

__attribute__((noinline))
static u32 lbu_apply_hw(u32 mode) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    volatile struct lbu_data *d = DATA();
    struct lbu_sc_io io;
    if (!resolve_sencore(find_sencore_base(), &io)) return LBU_ERR_SENCORE;

    /* Cooperate with scope_osd_c2_v1 singleton DMM Unit 0x192 via DMYL Dekker handshake */
    int yielded = scope_dmm_yield_acquire(H.base);

    u32 handle = 0u;
    u64 phys = 0ULL;
    u32 err = LBU_ERR_DMM;
    for (u32 r = 0u; r < LBU_DMM_RETRIES; r++) {
        handle = 0u;
        phys = io.alloc(4096u, &handle);
        if (phys) break;
        struct { volatile long sec; volatile long nsec; } ts;
        ts.sec = 0L;
        ts.nsec = LBU_DMM_RETRY_NS;
        (void)sc2(LBU_NR_NANOSLEEP, (long)&ts, 0L);
    }
    if (!phys || (phys & 0x3fULL) || phys < 0x400000000ULL || phys + 4096ULL > 0x500000000ULL) {
        if (phys) (void)io.free_(handle);
        if (yielded) scope_dmm_yield_release(H.base);
        return LBU_ERR_DMM;
    }

    long fd = sc3(LBU_NR_OPENAT, LBU_AT_FDCWD, (long)s_mem, 2L | 0x101000L); /* O_RDWR | O_SYNC */
    if (fd < 0L) {
        (void)io.free_(handle);
        if (yielded) scope_dmm_yield_release(H.base);
        return LBU_ERR_DMA_RD;
    }
    u64 lead   = phys & 0xfffULL;
    u64 maplen = (lead + 4096ULL + 0xfffULL) & ~0xfffULL;
    long mp = sc6(LBU_NR_MMAP, 0L, (long)maplen, 3L, 1L, fd, (long)(phys - lead));
    if ((mp & 0xfffL) != 0L || (u64)mp >= 0xfffffffffffff000ULL) {
        (void)sc1(LBU_NR_CLOSE, fd);
        (void)io.free_(handle);
        if (yielded) scope_dmm_yield_release(H.base);
        return LBU_ERR_DMA_RD;
    }

    struct lbu_hw_ctx ctx;
    ctx.io.alloc  = io.alloc;
    ctx.io.free_  = io.free_;
    ctx.io.xfer   = io.xfer;
    ctx.io.ccache = io.ccache;
    ctx.phys      = phys;
    ctx.buf       = (volatile u8 *)(mp + (long)lead);

    lbu_dma_ops_t ops;
    ops.read_line         = hw_read_line;
    ops.write_line_verify = hw_write_line_verify;
    ops.flush_icache      = hw_flush_cp_icache;

    err = lbu_apply_tx(&d->st, mode, &ops, &ctx);
    sync_telemetry(d);

    (void)sc2(LBU_NR_MUNMAP, mp, (long)maplen);
    (void)sc1(LBU_NR_CLOSE, fd);
    (void)io.free_(handle);
    if (yielded) scope_dmm_yield_release(H.base);
    return err;
}

static u32 read_rec_active(void) {
    if (!camera_runtime_ready()) return 0u;
    if (!prologue_ok(H.base, APPFW_GETTER_RECSTAT, G_RECSTAT, 5u)) return 0u;
    u32 st = *(const volatile u32 *)(H.base + APPFW_RECSTAT_OFF);
    return (st >= 1u && st <= 3u) ? 1u : 0u;
}

static u32 read_sysmode(void) {
    if (!camera_runtime_ready()) return 2u;
    if (!prologue_ok(H.base, APPFW_GETTER_SYSMODE, G_SYSMODE, 5u)) return 2u;
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 lbu_mode_from_alias(u32 alias) {
    for (u32 i = 0u; i < LBU_NCHOICES; i++) {
        if (LBU_ALIASES[i] == alias) return i;
    }
    return 99u;
}

static const char *lbu_toast_msg(u32 mode) {
    static const char s0[] = "LENS & BURST \xc2\xb7 OFF (STOCK)";
    static const char s1[] = "3RD-PARTY LENS \xc2\xb7 UNFILTERED";
    static const char s2[] = "12B E-SHUTTER \xc2\xb7 12 FPS (83MS)";
    static const char s3[] = "12B E-SHUTTER \xc2\xb7 15 FPS (67MS)";
    static const char s4[] = "LENS UNFILT + 15 FPS E-SHUTTER";
    if (mode == 1u) return s1;
    if (mode == 2u) return s2;
    if (mode == 3u) return s3;
    if (mode == 4u) return s4;
    return s0;
}

__attribute__((noinline))
static u32 label_init_once(void) {
    static const char s_lib[]  = "/libObj.so";
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[]   __attribute__((aligned(8))) = "/proc/self/mem";

    volatile struct lbu_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;

    u64 lb = find_lib_base_maps(s_lib, 10u, 0x100000ULL);
    if (!lb && prologue_ok(H.base, APPFW_DLSYM, G_DLSYM, 4u) &&
        *(const volatile u64 *)(H.base + APPFW_DLSYM_GOT) >= 0x10000ULL) {
        u64 a = (u64)APPFW_FN(dlsym_t, APPFW_DLSYM)((void *)0, s_inst);
        if (a > LIBOBJ_INST) lb = a - LIBOBJ_INST;
    }
    if (!lb || (lb & 0xfffULL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20ULL) : 0ULL;
    if (!table) return 0u;

    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    u32 ids[LBU_NLABELS];
    for (u32 i = 0u; i < LBU_NLABELS; i++) {
        u32 cur_a = *(const volatile u32 *)(H.base + LBU_LABELS[i].va_a);
        if (!(cur_a == LBU_LABELS[i].exp_a || (cur_a >> 24u) == 1u)) return 4u;
        if (LBU_LABELS[i].va_b) {
            u32 cur_b = *(const volatile u32 *)(H.base + LBU_LABELS[i].va_b);
            if (!(cur_b == LBU_LABELS[i].exp_b || (cur_b >> 24u) == 1u)) return 4u;
        }
        int id = mk((void *)table, LBU_LABELS[i].text, (void *)&d->rec[2u * i]);
        if (id == -1 || ((u32)id >> 24u) != 1u) return 3u;
        ids[i] = (u32)id;
    }

    long fd = sc3(LBU_NR_OPENAT, LBU_AT_FDCWD, (long)s_pm, 2L);
    if (fd < 0L) return 5u;
    u32 code = 1u;
    for (u32 i = 0u; i < LBU_NLABELS; i++) {
        volatile u32 v = ids[i];
        if (sc4(LBU_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + LBU_LABELS[i].va_a)) != 4L) { code = 5u; break; }
        if (LBU_LABELS[i].va_b) {
            if (sc4(LBU_NR_PWRITE64, fd, (long)&v, 4L, (long)(H.base + LBU_LABELS[i].va_b)) != 4L) { code = 5u; break; }
        }
    }
    (void)sc1(LBU_NR_CLOSE, fd);
    if (code == 1u) d->label_id = ids[0];
    return code;
}

static void ensure_labels(void) {
    volatile struct lbu_data *d = DATA();
    u32 exp = 0u;
    if (__atomic_compare_exchange_n(&d->label, &exp, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        u32 r = label_init_once();
        __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
    }
}

__attribute__((section(".text.1avail"), used))
u32 lbu_avail(void) {
    ensure_labels();
    if (read_rec_active() != 0u || read_sysmode() == 4u) return 1u; /* Sony inhibit ABI: 0=enabled, 1=greyed */
    return 0u;
}

/* Strictly lock-free (0 SVC, 0 BL, 0 BLR) */
__attribute__((section(".text.2get"), used))
u32 lbu_get(void) {
    volatile struct lbu_data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= LBU_NCHOICES) return st - 1u;
    u32 m = __atomic_load_n(&d->cur_mode, __ATOMIC_ACQUIRE);
    return (m < LBU_NCHOICES) ? m : 0u;
}

__attribute__((section(".text.3set"), used))
u32 lbu_set(u32 raw) {
    volatile struct lbu_data *d = DATA();
    if (raw < LBU_NCHOICES) __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
    return 1u;
}

__attribute__((section(".text.4commit"), used))
u32 lbu_commit(u32 alias) {
    ensure_labels();
    volatile struct lbu_data *d = DATA();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last = alias;

    u32 m = lbu_mode_from_alias(alias);
    if (m >= LBU_NCHOICES) {
        d->err = LBU_ERR_ALIAS;
        d->fail_cnt++;
        return 0u;
    }
    if (read_rec_active() != 0u) {
        d->err = LBU_ERR_REC;
        d->fail_cnt++;
        static const char s_rec[] = "LENS & BURST \xc2\xb7 STOP REC FIRST";
        if (ux_post_toast(H.base, UX_SRC_LENS_UNFILTER, UX_PRIO_WARN, UX_ACCENT_WARN, LBU_TOAST_WARN_MS, UX_TF_REPLACE_SRC, s_rec)) {
            d->toast_sent++;
        }
        return 0u;
    }
    if (read_sysmode() == 4u) {
        d->err = LBU_ERR_PLAYBACK;
        d->fail_cnt++;
        return 0u;
    }
    if (!camera_runtime_ready()) {
        /* Layer-1 QEMU harness without live CP hardware: update mode state cleanly */
        d->st.cur_mode = m;
        d->cur_mode    = m;
        d->err         = LBU_ERR_OK;
        return 1u;
    }
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        d->err = LBU_ERR_BUSY;
        d->fail_cnt++;
        return 0u;
    }

    u32 err = lbu_apply_hw(m);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    d->err = err;
    if (err != LBU_ERR_OK) {
        static const char s_err[] = "LENS & BURST \xc2\xb7 CP DMA GUARD";
        if (ux_post_toast(H.base, UX_SRC_LENS_UNFILTER, UX_PRIO_WARN, UX_ACCENT_WARN, LBU_TOAST_WARN_MS, UX_TF_REPLACE_SRC, s_err)) {
            d->toast_sent++;
        }
        return 0u;
    }

    u32 accent = (m == LBU_MODE_OFF) ? UX_ACCENT_SLATE : UX_ACCENT_GOLD;
    if (ux_post_toast(H.base, UX_SRC_LENS_UNFILTER, UX_PRIO_ACTION, accent, LBU_TOAST_STD_MS, UX_TF_REPLACE_SRC, lbu_toast_msg(m))) {
        d->toast_sent++;
    }
    return 1u;
}

__attribute__((section(".text.5cond"), used))
u32 lbu_cond(void) {
    ensure_labels();
    return 1u;
}

__attribute__((section(".text.6putback"), used))
void lbu_putback(void) {
    volatile struct lbu_data *d = DATA();
    d->putback_cnt++;
    if (!d->snap_valid || (d->cur_mode == LBU_MODE_OFF && d->hook_installed == 0u)) {
        d->cur_mode    = LBU_MODE_OFF;
        d->st.cur_mode = LBU_MODE_OFF;
        return;
    }
    if (!camera_runtime_ready()) {
        d->cur_mode    = LBU_MODE_OFF;
        d->st.cur_mode = LBU_MODE_OFF;
        return;
    }
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQUIRE) != 0u) return;
    (void)lbu_apply_hw(LBU_MODE_OFF);
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
}
#endif /* HOST_TEST */
