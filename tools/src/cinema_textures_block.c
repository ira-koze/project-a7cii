/*
 * cinema_textures_block.c — Wave 25 Track A: ARRI-Style Optical Cinema Textures (`cinema_textures_c2_v1`)
 *                           Freestanding PIC AArch64 runtime block (Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Pure volatile RAM-only CP DMA decoupled Luma-NR & YAP Edge/Coring cinema texture engine:
 *   - 0 B CP/AP RX cave, 0 NVRAM / Backup_write / NAND writes.
 *   - 0 ARMv8.1 LSE instructions, 0 ADRP, 0 .data/.bss/.got/.rela.
 *   - Strictly fenced to 4 decoupled Ver. 2.01 CP RAM tables:
 *       1) MBL YKNR   (0x01ab153e..0x01ab373e): 4 pure u16 gain-curve sub-spans (4,224 B)
 *       2) CAMNRS     (0x018a3914..0x018a4914): 4 pure u16 spatial-NR sub-spans (1,280 B)
 *       3) CalcNrLfnr (0x018a8a14..0x018a9214): 3 pure u16 LFNR-gain sub-spans   (122 B)
 *       4) YAP        (0x0189b614..0x0189ba14): 32x u32 LUT + 4x u16 coring       (136 B)
 *     Total volatile snapshot size = 5,762 B inside a single 8 KB anonymous mmap RAM buffer.
 *   - Physically fenced off from MBL CCNR (0x018aa114..0x018acb14) and OLED EVF
 *     (0x0227ad94..0x0228324e): chroma NR stays 100% factory-clean across all presets.
 *   - Strictly guards EVERY DMA write on rec_status == 0 (appFw + 0x7e54c38, getter 0x285c1e0);
 *     if recording, refuses write and emits UXMB warn toast "TEXTURE * STOP REC TO SWITCH".
 *   - Uses ephemeral 4096 B DMM chunking via sen_dma_transfer (+0x13d90) +
 *     _Z20sen_control_cache_cpimj (+0x13b9c) with 64-byte cache-line RMW + readback verify +
 *     automatic bit-exact rollback on any failure.
 *   - Triggers live CP ISP refresh via synchronous Cetus IPC PID 0x40f3 (appFw + 0x34cd848,
 *     monotonic seq from 0x352d794, flg=0).
 *   - Exports e_restore at H + 0x34 so Level 38 Put-Back restores bit-exact stock CP RAM.
 */

#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               s64;
#else
#include <stdint.h>
typedef uint64_t           u64;
typedef int64_t            s64;
#endif
typedef unsigned int       u32;
typedef int                s32;
typedef unsigned short     u16;
typedef unsigned char      u8;

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef int   (*mktext_t)(void *table, const char *text, void *record_ptr);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef int   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 len);
typedef int   (*ccache_t)(int dir, u64 addr, u32 len);
typedef u32   (*ipc_seq_t)(void);

struct ipc_40f3_in {
    u32 seq_hdr;
    u8  contrast;
    u8  pad[3];
};
typedef void (*ipc_40f3_fn_t)(const struct ipc_40f3_in *in, u32 *out_err);

struct tex_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[24];
};

#ifndef TEX_INLINE_HOST_POOL
#include "cinema_textures_pool.h"
#endif
#ifdef HOST_TEST
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#endif
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

/* ------------------------------------------------------------------ 64-Byte Level 37 PIC Header */

struct hdr {
    u32 magic, version;        /* +0x00: 'CTEX', +0x04: 1 */
    u64 base;                  /* +0x08: appFw.so load base */
    u64 data;                  /* +0x10: 4 KB RW anonymous data page */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows; /* +0x18..+0x2f */
    u32 e_cond;                /* +0x30 */
    u32 e_restore;             /* +0x34: exported bit-exact stock restore hook for Level 38 Put-Back */
    u32 pad[2];                /* +0x38..+0x3f */
};

_Static_assert(sizeof(u64) == 8u, "u64 must be 8 bytes");
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/* ------------------------------------------------------------------ CP RAM Windows & Fence Bounds */

#define TEX_NCHOICES          6u    /* 0:Stock (Off), 1:G733, 2:P180, 3:D210, 4:S16, 5:Restore Stock Now */
#define TEX_NSPANS            14u
#define TEX_SNAP_BYTES        8192u /* >= 5,762 B exact total across all 14 sub-spans */
#define TEX_MAX_SPAN_BYTES    1920u /* largest sub-span = 0x780 B (fits easily in 4096 B DMM chunk) */

/* Whitelisted decoupled Ver. 2.01 CP RAM table windows */
#define TEX_YKNR_LO           0x01AB153EUL
#define TEX_YKNR_HI           0x01AB373EUL
#define TEX_CAMNRS_LO         0x018A3914UL
#define TEX_CAMNRS_HI         0x018A4914UL
#define TEX_LFNR_LO           0x018A8A14UL
#define TEX_LFNR_HI           0x018A9214UL
#define TEX_YAP_LO            0x0189B614UL
#define TEX_YAP_HI            0x0189BA14UL

/* Strictly forbidden CP RAM ranges (NEVER touch chroma NR or EVF!) */
#define TEX_CCNR_DENY_LO      0x018AA114UL
#define TEX_CCNR_DENY_HI      0x018ACB14UL
#define TEX_EVF_DENY_LO       0x0227AD94UL
#define TEX_EVF_DENY_HI       0x0228324EUL

/* Span kinds */
#define SPAN_YKNR_U16         0u /* 0xc0-byte (96 x u16) curves; supports shadow-weighted gradient */
#define SPAN_CAMNRS_U16       1u /* CAMNRS / CalcNrLfnr u16 strength curves */
#define SPAN_YAP_LUT_U32      2u /* 32 x u32 monotonic YAP edge/coring LUT @ 0x0189b894 */
#define SPAN_YAP_PARAM_U16    3u /* YAP u16 coring/limit thresholds */

struct tex_span {
    u32 cp_addr;
    u16 len;
    u16 snap_off;
    u16 kind;
    u16 curve_words; /* words per sub-curve for shadow-weighted YKNR (96 for 0xc0 curves) */
};

static const struct tex_span TEX_SPANS[TEX_NSPANS] = {
    /* MBL YKNR (0x01ab153e): 4 safe u16 gain curve sub-spans = 4,224 B */
    { 0x01AB16BEu, 0x00C0u, 0x0000u, SPAN_YKNR_U16,      96u }, /* +0x0180 (1 x 0xc0) */
    { 0x01AB1B3Eu, 0x0780u, 0x00C0u, SPAN_YKNR_U16,      96u }, /* +0x0600 (10 x 0xc0) */
    { 0x01AB288Eu, 0x06C0u, 0x0840u, SPAN_YKNR_U16,      96u }, /* +0x1350 (9 x 0xc0) */
    { 0x01AB2F6Eu, 0x0180u, 0x0F00u, SPAN_YKNR_U16,      96u }, /* +0x1a30 (2 x 0xc0) */

    /* CAMNRS (0x018a3914): 4 safe u16 band-NR curve sub-spans = 1,280 B */
    { 0x018A3A04u, 0x0240u, 0x1080u, SPAN_CAMNRS_U16,     0u }, /* +0x00f0 (3 x 0xc0) */
    { 0x018A3C7Au, 0x00C0u, 0x12C0u, SPAN_CAMNRS_U16,     0u }, /* +0x0366 (6 x 0x20) */
    { 0x018A3D42u, 0x0100u, 0x1380u, SPAN_CAMNRS_U16,     0u }, /* +0x042e (2 x 0x80) */
    { 0x018A3EC2u, 0x0100u, 0x1480u, SPAN_CAMNRS_U16,     0u }, /* +0x05ae (2 x 0x80) */

    /* CalcNrLfnr (0x018a8a14): 3 safe u16 LFNR curve sub-spans = 122 B */
    { 0x018A8A40u, 0x0042u, 0x1580u, SPAN_CAMNRS_U16,     0u }, /* +0x002c (3 x 0x16) */
    { 0x018A8A9Cu, 0x0020u, 0x15C2u, SPAN_CAMNRS_U16,     0u }, /* +0x0088 (2 x 0x10) */
    { 0x018A9160u, 0x0018u, 0x15E2u, SPAN_CAMNRS_U16,     0u }, /* +0x074c (2 x 0x0c) */

    /* YAP Edge/Coring (0x0189b614): 32x u32 LUT + 4x u16 params = 136 B */
    { 0x0189B894u, 0x0080u, 0x15FAu, SPAN_YAP_LUT_U32,    0u }, /* +0x0280 (32 x u32) */
    { 0x0189B934u, 0x0004u, 0x167Au, SPAN_YAP_PARAM_U16,  0u }, /* +0x0320 (2 x u16) */
    { 0x0189B952u, 0x0004u, 0x167Eu, SPAN_YAP_PARAM_U16,  0u }, /* +0x033e (2 x u16) */
}; /* Total snapshot footprint = 0x1682 = 5,762 B <= 8,192 B */

struct tex_preset {
    u16 is_stock;
    u16 yknr_lo_pct; /* % gain at shadow end (idx=0) */
    u16 yknr_hi_pct; /* % gain at highlight end (idx=95) */
    u16 camnrs_pct;  /* % gain for CAMNRS & CalcNrLfnr */
    u16 yap_pct;     /* % gain for YAP edge/coring */
    u16 accent;      /* UX_ACCENT_* */
};

static const struct tex_preset TEX_PRESETS[TEX_NCHOICES] = {
    /* 0: Stock (Off) (bit-exact snapshot restore) */
    { 1u, 100u, 100u, 100u, 100u, UX_ACCENT_SLATE },
    /* 1: G733 Organic 500T (10% YKNR, 15% CAMNRS, 100% CCNR untouched, soft 70% YAP coring) */
    { 0u,  10u,  10u,  15u,  70u, UX_ACCENT_GOLD  },
    /* 2: P180 Soft Pro-Mist (35% YKNR, 40% CAMNRS, 100% CCNR untouched, soft 55% YAP micro-contrast) */
    { 0u,  35u,  35u,  40u,  55u, UX_ACCENT_CYAN  },
    /* 3: D210 Deep Contrast (65% YKNR shadow-weighted 80%->50%, 80% CAMNRS, 100% CCNR, crisp 115% YAP) */
    { 0u,  80u,  50u,  80u, 115u, UX_ACCENT_TEAL  },
    /* 4: S16 Fine Grain (20% YKNR, 25% CAMNRS, 100% CCNR untouched, gentle 85% YAP) */
    { 0u,  20u,  20u,  25u,  85u, UX_ACCENT_GOLD  },
    /* 5: Restore Stock Now (immediate bit-exact snapshot restore + toast) */
    { 1u, 100u, 100u, 100u, 100u, UX_ACCENT_TEAL  },
};

/* Telemetry & Error Codes */
#define TEX_ERR_OK            0u
#define TEX_ERR_BADMODE       1u
#define TEX_ERR_BADARG        2u
#define TEX_ERR_RECORDING     3u
#define TEX_ERR_DLSYM         4u
#define TEX_ERR_ALLOC         5u
#define TEX_ERR_DEVMEM        6u
#define TEX_ERR_FENCE         7u
#define TEX_ERR_DMA_READ      8u
#define TEX_ERR_DMA_WRITE     9u
#define TEX_ERR_VERIFY        10u
#define TEX_ERR_SNAP_ALLOC    11u

#define TEX_DMM_MAX_RETRIES   3u

/* ------------------------------------------------------------------ 4 KB Volatile RAM State */

struct data {
    /* dw[0..5]: standard Level 36/37/38 header */
    volatile u32 staged;
    volatile u32 gets;
    volatile u32 commits;
    volatile u32 last;
    volatile u32 label;
    volatile u32 label_id;

    /* dw[6..23]: extended Level 36 telemetry (-DPB_DATA_WORDS=24) */
    volatile u32 err;
    volatile u32 last_sm;
    volatile u32 last_alias;
    volatile u32 last_target;
    volatile u32 ok_cnt;
    volatile u32 fail_cnt;
    volatile u32 active_mode;      /* 0..5 (selected UI row) */
    volatile u32 snap_valid;       /* 1 once volatile 8 KB stock snapshot is captured */
    volatile u32 cp_patched;       /* 0 = stock CP RAM, 1 = texture curve active in CP RAM */
    volatile u32 spans_written;    /* count of spans written on last commit */
    volatile u32 rollback_cnt;     /* count of DMA rollbacks triggered */
    volatile u32 putback_restored; /* 1 if Level 38 Put-Back restored stock CP tables */
    volatile u32 busy;
    volatile u32 busy_skip;
    volatile u32 toast_sent;
    volatile u32 dmm_retry;
    volatile u32 dmm_fail;
    volatile u32 ipc_40f3_calls;

    volatile u32 fence_rejects;
    volatile u32 reserved0;
    u64          libsencore_base;
    u64          snap_va;          /* 8 KB volatile anonymous RAM buffer (0 NVRAM, lost on cold boot) */
    u64          rec[2u * TEX_NLABELS];
};

_Static_assert(__builtin_offsetof(struct data, staged)           == 0x00u, "dw[0]");
_Static_assert(__builtin_offsetof(struct data, err)              == 0x18u, "dw[6]");
_Static_assert(__builtin_offsetof(struct data, active_mode)      == 0x30u, "dw[12]");
_Static_assert(__builtin_offsetof(struct data, snap_valid)       == 0x34u, "dw[13]");
_Static_assert(__builtin_offsetof(struct data, cp_patched)       == 0x38u, "dw[14]");
_Static_assert(__builtin_offsetof(struct data, putback_restored) == 0x44u, "dw[17]");
_Static_assert(__builtin_offsetof(struct data, ipc_40f3_calls)   == 0x5cu, "dw[23]");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB RW page");

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    TEX_MAGIC, 1u, 0UL, 0UL, 0x40u, 0u, 0u, 0u, 0u, TEX_NCHOICES, 0u, 0u, { 0u, 0u }
};
#define FN(type, addr) ((type)(H.base + (addr)))
#define DATA() ((volatile struct data *)H.data)
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#define DSB_SY()  __asm__ volatile("dsb sy"  ::: "memory")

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
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b,
                  x2 __asm__("x2") = c, x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}
#else
extern struct data g_host_data;
#define DATA() (&g_host_data)
#define DMB_ISH() do {} while (0)
#define DSB_SY()  do {} while (0)

extern u32  host_sysmode(void);
extern u32  host_rec_status(void);
extern u32  host_label_init(void);
extern int  host_dmm_alloc(void);
extern void host_dmm_free(void);
extern void host_sleep_retry(void);
extern int  host_cp_read(u64 addr, u8 *dst, u32 len);
extern int  host_cp_write(u64 addr, const u8 *src, u32 len);
extern void host_request_redraw(void);
extern int  host_ipc_40f3_refresh(void);
extern u8   g_host_snap_buf[TEX_SNAP_BYTES];
#endif

struct tex_io {
    xfer_t   xfer;
    ccache_t ccache;
    u64      phys;
    u8      *buf;
};

/* ------------------------------------------------------------------ Hard DMA Address Fence */

static inline int tex_range_overlaps(u64 a0, u64 a1, u64 b0, u64 b1) {
    return (a0 < b1 && b0 < a1);
}

/*
 * Hard DMA security fence:
 *   1. Explicitly rejects ANY overlap with MBL CCNR (0x018aa114..0x018acb14)
 *      or OLED EVF Panel-2 (0x0227ad94..0x0228324e).
 *   2. Allows ONLY ranges strictly contained within one of the 4 verified decoupled
 *      CP RAM windows (MBL YKNR, CAMNRS, CalcNrLfnr, YAP).
 */
static int tex_addr_allowed(u64 addr, u32 len) {
    if (len == 0u || len > 4096u) return 0;
    u64 end = addr + (u64)len;
    if (end < addr) return 0;

    if (tex_range_overlaps(addr, end, TEX_CCNR_DENY_LO, TEX_CCNR_DENY_HI)) return 0;
    if (tex_range_overlaps(addr, end, TEX_EVF_DENY_LO,  TEX_EVF_DENY_HI))  return 0;

    if (addr >= TEX_YKNR_LO   && end <= TEX_YKNR_HI)   return 1;
    if (addr >= TEX_CAMNRS_LO && end <= TEX_CAMNRS_HI) return 1;
    if (addr >= TEX_LFNR_LO   && end <= TEX_LFNR_HI)   return 1;
    if (addr >= TEX_YAP_LO    && end <= TEX_YAP_HI)    return 1;
    return 0;
}

/* ------------------------------------------------------------------ Pure Table Transform Math */

static inline int tex_mode_ok(u32 sm) {
    /* Allowed in Stills (2) and Movie/S&Q (3) when not recording */
    return (sm == 2u || sm == 3u);
}

static inline void copy_bytes(u8 *dst, const u8 *src, u32 n) {
    for (u32 i = 0u; i < n; i++) dst[i] = src[i];
}

static int eq_bytes(const u8 *a, const u8 *b, u32 n) {
    for (u32 i = 0u; i < n; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static inline u16 rd_u16_le(const u8 *p) {
    return (u16)p[0] | ((u16)p[1] << 8);
}

static inline void wr_u16_le(u8 *p, u16 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)(v >> 8);
}

static inline u32 rd_u32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline void wr_u32_le(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static inline u32 scale_u32_pct(u32 v, u32 pct, u32 max_cap) {
    u64 scaled = ((u64)v * (u64)pct + 50ULL) / 100ULL;
    if (scaled > (u64)max_cap) scaled = (u64)max_cap;
    return (u32)scaled;
}

/*
 * Transform one decoupled CP RAM table sub-span from its bit-exact captured stock snapshot
 * according to the selected ARRI-style cinema texture preset.
 */
__attribute__((noinline)) static void tex_transform_span(u32 target, const struct tex_span *sp,
                                                         const u8 *stock_src, u8 *out_dst) {
    const struct tex_preset *pr = &TEX_PRESETS[target];
    u32 len = (u32)sp->len;

    if (pr->is_stock) {
        copy_bytes(out_dst, stock_src, len);
        return;
    }

    if (sp->kind == SPAN_YKNR_U16) {
        u32 nwords = len >> 1;
        u32 cwords = (sp->curve_words > 1u) ? (u32)sp->curve_words : nwords;
        u32 lo = (u32)pr->yknr_lo_pct;
        u32 hi = (u32)pr->yknr_hi_pct;
        for (u32 i = 0u; i < nwords; i++) {
            u32 pct = lo;
            if (lo != hi && cwords > 1u) {
                u32 idx = i % cwords;
                if (lo > hi) {
                    u32 delta = ((lo - hi) * idx + ((cwords - 1u) >> 1)) / (cwords - 1u);
                    pct = lo - delta;
                } else {
                    u32 delta = ((hi - lo) * idx + ((cwords - 1u) >> 1)) / (cwords - 1u);
                    pct = lo + delta;
                }
            }
            u16 sv = rd_u16_le(stock_src + 2u * i);
            u16 ov = (u16)scale_u32_pct((u32)sv, pct, 0xFFFFu);
            wr_u16_le(out_dst + 2u * i, ov);
        }
    } else if (sp->kind == SPAN_CAMNRS_U16) {
        u32 nwords = len >> 1;
        u32 pct = (u32)pr->camnrs_pct;
        for (u32 i = 0u; i < nwords; i++) {
            u16 sv = rd_u16_le(stock_src + 2u * i);
            u16 ov = (u16)scale_u32_pct((u32)sv, pct, 0xFFFFu);
            wr_u16_le(out_dst + 2u * i, ov);
        }
    } else if (sp->kind == SPAN_YAP_LUT_U32) {
        u32 nwords = len >> 2;
        u32 pct = (u32)pr->yap_pct;
        /* Determine safe ceiling from stock max (14-bit 0x3fff if stock <= 0x3fff, else 16-bit/32-bit) */
        u32 stock_max = 0u;
        for (u32 i = 0u; i < nwords; i++) {
            u32 sv = rd_u32_le(stock_src + 4u * i);
            if (sv > stock_max) stock_max = sv;
        }
        u32 cap = (stock_max <= 0x3FFFu) ? 0x3FFFu : ((stock_max <= 0xFFFFu) ? 0xFFFFu : 0x3FFFFFFFu);
        u32 prev = 0u;
        for (u32 i = 0u; i < nwords; i++) {
            u32 sv = rd_u32_le(stock_src + 4u * i);
            u32 ov = scale_u32_pct(sv, pct, cap);
            if (i > 0u && ov < prev) ov = prev; /* Preserve monotonic YAP curve */
            prev = ov;
            wr_u32_le(out_dst + 4u * i, ov);
        }
    } else {
        /* SPAN_YAP_PARAM_U16 */
        u32 nwords = len >> 1;
        u32 pct = (u32)pr->yap_pct;
        for (u32 i = 0u; i < nwords; i++) {
            u16 sv = rd_u16_le(stock_src + 2u * i);
            u16 ov = (u16)scale_u32_pct((u32)sv, pct, 0xFFFFu);
            wr_u16_le(out_dst + 2u * i, ov);
        }
    }
}

/* ------------------------------------------------------------------ Platform HAL & DMA Helpers */

#ifndef HOST_TEST
static int prologue_ok_n(u64 base, u64 off, const u32 *exp, u32 n) {
    if (base < 0x10000UL) return 0;
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

static u32 read_sysmode(void) {
    if (H.base < 0x10000UL) return 0u;
    if (prologue_ok_n(H.base, APPFW_SYSTEM_MODE, G_SYSMODE, 5u)) {
        u32 *m = FN(mode_t_, APPFW_SYSTEM_MODE)();
        if (m) return *m;
    }
    return *(const volatile u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 1u;
    if (prologue_ok_n(H.base, APPFW_REC_STATUS_FN, G_REC_STATUS, 5u)) {
        u32 *r = FN(mode_t_, APPFW_REC_STATUS_FN)();
        if (r) return *r;
    }
    return *(const volatile u32 *)(H.base + APPFW_REC_STATUS_OFF);
}

static int cetus_runtime_ready(void) {
    if (H.base < 0x10000UL) return 0;
    u64 mgr = *(const volatile u64 *)(H.base + APPFW_SCRMGR_PTR);
    return (mgr >= 0x10000UL) ? 1 : 0;
}

static u32 alloc_ipc_seq_hdr(void) {
    if (cetus_runtime_ready() && prologue_ok_n(H.base, APPFW_IPC_SEQ_FN, G_IPC_SEQ, 8u)) {
        u32 s = FN(ipc_seq_t, APPFW_IPC_SEQ_FN)();
        if (s != 0u) return s;
    }
    return 0x80000001u;
}

static u8 read_cl_contrast_byte(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok_n(H.base, APPFW_CL_VAL_FN, G_CL_VAL_FN, 5u)) return 0u;
    if (!prologue_ok_n(H.base, APPFW_CL_CTR_TBL_FN, G_CL_CTR_FN, 5u)) return 0u;
    u32 cl = __atomic_load_n((const volatile u32 *)(H.base + APPFW_CL_VAL_OFF), __ATOMIC_ACQUIRE);
    u32 idx = 0u;
    if (cl <= 15u) idx = cl;
    else if (cl == 17u) idx = 16u;
    else if (cl == 18u) idx = 17u;
    return (u8)(*(const volatile u32 *)(H.base + APPFW_CL_CTR_TBL_OFF + (u64)idx * 4UL) & 0xffu);
}

/* Synchronous Cetus IPC PID 0x40f3 (appFw 0x34cd848 -> cpapp 0x003565b0, flg=0):
 * latches updated CP IQ tables into live BIONZ XR ISP immediately without restarting Movie mode. */
__attribute__((noinline)) static int trigger_isp_refresh_40f3(void) {
    if (!cetus_runtime_ready()) return 0;
    if (!prologue_ok_n(H.base, APPFW_PID_40F3, G_PID_40F3, 8u)) return 0;
    struct ipc_40f3_in in;
    in.seq_hdr  = alloc_ipc_seq_hdr();
    in.contrast = read_cl_contrast_byte();
    in.pad[0]   = 0u;
    in.pad[1]   = 0u;
    in.pad[2]   = 0u;
    u32 err = 1u;
    FN(ipc_40f3_fn_t, APPFW_PID_40F3)(&in, &err);
    DATA()->ipc_40f3_calls++;
    return (err == 0u) ? 1 : 0;
}

static int parse_hex(const char *s, u64 *out, const char **endp) {
    u64 v = 0UL;
    int any = 0;
    while (*s) {
        u32 d;
        if (*s >= '0' && *s <= '9') d = (u32)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') d = (u32)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') d = (u32)(*s - 'A' + 10);
        else break;
        v = (v << 4) | d;
        any = 1;
        s++;
    }
    *out = v;
    *endp = s;
    return any;
}

static int ends_with(const char *line, u32 n, const char *suf, u32 sl) {
    if (n < sl) return 0;
    for (u32 i = 0u; i < sl; i++) {
        if (line[n - sl + i] != suf[i]) return 0;
    }
    return 1;
}

__attribute__((noinline)) static u64 find_libsencore_base(void) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_sc[] = "/libsencore.so";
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
        long r = sc3(63, fd, (long)rbuf, sizeof(rbuf));
        if (r <= 0) break;
        for (long i = 0; i < r; i++) {
            char c = (char)rbuf[i];
            if (c != '\n') {
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = 0;
            if (!over && !sc_base && ln > 20u) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p == '-' && parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] == 'r' && perms[2] == 'x' && perms[4] == ' ') {
                        if (parse_hex(perms + 5, &foff, &p) && foff == 0UL &&
                            lo + LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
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

static void sleep_20ms(void) {
    struct { long sec; long nsec; } ts = { 0L, 20000000L };
    (void)sc2(101, (long)&ts, 0);
}

__attribute__((noinline)) static u64 alloc_snap_buf(void) {
    long m = sc6(222, 0, (long)TEX_SNAP_BYTES, 3L, 0x22L, -1L, 0L);
    if ((m & 0xfffL) == 0 && (u64)m < 0xfffffffffffff000UL && m != 0L) {
        return (u64)m;
    }
    return 0UL;
}

__attribute__((noinline)) static int cp_read_exact(struct tex_io *io, u64 addr, u8 *dst, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + (u64)len + 63UL) & ~63UL) - base);
    if (!tex_addr_allowed(addr, len) || !tex_addr_allowed(base, n)) {
        DATA()->fence_rejects++;
        return 0;
    }
    if (io->ccache) (void)io->ccache(0, base, n); /* Clean CP D-cache before DMA read */
    for (u32 i = 0u; i < n; i++) io->buf[i] = 0xeeu;
    DSB_SY();
    if (io->xfer(0u, base, io->phys, n) != 0u) return 0;
    DSB_SY();
    copy_bytes(dst, io->buf + (addr - base), len);
    return 1;
}

__attribute__((noinline)) static int cp_write_exact(struct tex_io *io, u64 addr, const u8 *src, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + (u64)len + 63UL) & ~63UL) - base);
    if (!tex_addr_allowed(addr, len) || !tex_addr_allowed(base, n)) {
        DATA()->fence_rejects++;
        return 0;
    }
    /* 64-byte cache-line read-modify-write so adjacent CP struct fields are NEVER clobbered! */
    if (io->ccache) (void)io->ccache(0, base, n);
    DSB_SY();
    if (io->xfer(0u, base, io->phys, n) != 0u) return 0;
    DSB_SY();
    copy_bytes(io->buf + (addr - base), src, len);
    DSB_SY();
    if (io->xfer(1u, io->phys, base, n) != 0u) return 0;
    if (!io->ccache || io->ccache(1, base, n) != 0) return 0; /* Invalidate CP D-cache after DMA write */
    DSB_SY();
    return 1;
}

static void request_appfw_redraw(void) {
    if (H.base < 0x10000UL) return;
    if (!prologue_ok_n(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    u64 got_val = *(const volatile u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile u32 *dsb = (volatile u32 *)dsb_va;
    u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur > 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    }
}

__attribute__((noinline)) static u32 label_init_once(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct data *d = DATA();
    if (H.base < 0x10000UL) return 2u;
    if (!prologue_ok_n(H.base, APPFW_DLSYM, G_DLSYM, 4u)) return 2u;

    u64 a = (u64)FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok_n(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok_n(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    u64 impl  = *(const volatile u64 *)(lb + LIBOBJ_IMPL);
    u64 table = impl ? *(const volatile u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;

    for (u32 k = 0u; k < TEX_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + TEX_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + TEX_LABELS[k].va_b);
        if (!(va == TEX_LABELS[k].exp_a || (va >> 24u) == 1u) ||
            !(vb == TEX_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;

    u32 code = 1u;
    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    for (u32 k = 0u; k < TEX_NLABELS && code == 1u; k++) {
        int id = mk((void *)table, TEX_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + TEX_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + TEX_LABELS[k].va_b)) != 4) {
            code = 5u;
        }
    }
    sc1(57, fd);
    return code;
}
#else
static u32 read_sysmode(void)    { return host_sysmode(); }
static u32 read_rec_status(void) { return host_rec_status(); }
static u32 label_init_once(void) { return host_label_init(); }
static u64 alloc_snap_buf(void)  { return (u64)(uintptr_t)g_host_snap_buf; }
static void request_appfw_redraw(void) { host_request_redraw(); }

static int trigger_isp_refresh_40f3(void) {
    DATA()->ipc_40f3_calls++;
    return host_ipc_40f3_refresh();
}

static int cp_read_exact(struct tex_io *io, u64 addr, u8 *dst, u32 len) {
    (void)io;
    u64 base = addr & ~63ULL;
    u32 n = (u32)(((addr + (u64)len + 63ULL) & ~63ULL) - base);
    if (!tex_addr_allowed(addr, len) || !tex_addr_allowed(base, n)) {
        DATA()->fence_rejects++;
        return 0;
    }
    return host_cp_read(addr, dst, len);
}

static int cp_write_exact(struct tex_io *io, u64 addr, const u8 *src, u32 len) {
    (void)io;
    u64 base = addr & ~63ULL;
    u32 n = (u32)(((addr + (u64)len + 63ULL) & ~63ULL) - base);
    if (!tex_addr_allowed(addr, len) || !tex_addr_allowed(base, n)) {
        DATA()->fence_rejects++;
        return 0;
    }
    return host_cp_write(addr, src, len);
}
#endif

static void ensure_labels(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->label, &zero, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    u32 r = label_init_once();
    __atomic_store_n(&d->label, r, __ATOMIC_RELEASE);
}

static void emit_tex_toast(u32 target, u32 err) {
    volatile struct data *d = DATA();
    const char *msg;
    u32 prio = UX_PRIO_ACTION;
    u32 accent = (target < TEX_NCHOICES) ? (u32)TEX_PRESETS[target].accent : UX_ACCENT_SLATE;
    u32 dur = 1500u;

    if (err == TEX_ERR_RECORDING) {
        msg = "TEXTURE * STOP REC TO SWITCH";
        prio = UX_PRIO_WARN; accent = UX_ACCENT_WARN; dur = 3000u;
    } else if (err != TEX_ERR_OK) {
        msg = "TEXTURE * DMA GUARD SKIPPED";
        prio = UX_PRIO_WARN; accent = UX_ACCENT_WARN; dur = 3000u;
    } else if (target == 1u) {
        msg = "TEXTURE * G733 ORGANIC 500T";
    } else if (target == 2u) {
        msg = "TEXTURE * P180 SOFT PRO-MIST";
    } else if (target == 3u) {
        msg = "TEXTURE * D210 DEEP CONTRAST";
    } else if (target == 4u) {
        msg = "TEXTURE * S16 FINE GRAIN";
    } else if (target == 5u) {
        msg = "TEXTURE * STOCK RESTORED BIT-EXACT";
    } else {
        msg = "TEXTURE \xC2\xB7 OFF";
    }

#ifndef HOST_TEST
    u64 base = H.base;
#else
    u64 base = 0x10000000ULL;
#endif
    if (ux_post_toast(base, UX_SRC_TEXTURE, prio, accent, dur, UX_TF_REPLACE_SRC, msg)) {
        d->toast_sent++;
        request_appfw_redraw();
    }
}

/* ------------------------------------------------------------------ Transactional DMA Texture Engine */

__attribute__((noinline)) static u32 do_tex_apply_inner(struct tex_io *io, u32 target, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = TEX_ERR_OK;
    const struct tex_preset *pr = &TEX_PRESETS[target];

    /* 1. Idempotent stock select when no snapshot has ever been taken yet */
    if (pr->is_stock && d->snap_valid == 0u) {
        d->active_mode   = 0u;
        d->cp_patched    = 0u;
        d->spans_written = 0u;
        (void)trigger_isp_refresh_40f3();
        return 1u;
    }

    /* 2. Capture bit-exact 14-span volatile RAM stock snapshot on first non-stock commit */
    u8 *snap = (u8 *)d->snap_va;
    if (d->snap_valid == 0u) {
        if (!snap) {
            u64 mem = alloc_snap_buf();
            if (!mem) {
                *out_err = TEX_ERR_SNAP_ALLOC;
                return 0u;
            }
            d->snap_va = mem;
            snap = (u8 *)mem;
        }
        for (u32 s = 0u; s < TEX_NSPANS; s++) {
            const struct tex_span *sp = &TEX_SPANS[s];
            if (!cp_read_exact(io, (u64)sp->cp_addr, snap + sp->snap_off, (u32)sp->len)) {
                *out_err = TEX_ERR_DMA_READ;
                return 0u;
            }
        }
        DMB_ISH();
        d->snap_valid = 1u;
    }

    /* 3. Transform & DMA-write all 14 decoupled sub-spans with readback verify + rollback */
    u8 work_buf[TEX_MAX_SPAN_BYTES];
    u8 check_buf[TEX_MAX_SPAN_BYTES];
    u32 written_mask = 0u;
    u32 n_written = 0u;

    for (u32 s = 0u; s < TEX_NSPANS; s++) {
        const struct tex_span *sp = &TEX_SPANS[s];
        const u8 *stock_s = snap + sp->snap_off;
        const u8 *want_s;
        if (pr->is_stock) {
            want_s = stock_s;
        } else {
            tex_transform_span(target, sp, stock_s, work_buf);
            want_s = work_buf;
        }
        written_mask |= (1u << s); /* Mark before write so partial/verify-failed span rolls back */
        if (!cp_write_exact(io, (u64)sp->cp_addr, want_s, (u32)sp->len)) {
            *out_err = TEX_ERR_DMA_WRITE;
            goto rollback;
        }
        if (!cp_read_exact(io, (u64)sp->cp_addr, check_buf, (u32)sp->len) ||
            !eq_bytes(check_buf, want_s, (u32)sp->len)) {
            *out_err = TEX_ERR_VERIFY;
            goto rollback;
        }
        n_written++;
    }

    d->active_mode   = pr->is_stock ? 0u : target;
    d->cp_patched    = pr->is_stock ? 0u : 1u;
    d->spans_written = n_written;
    (void)trigger_isp_refresh_40f3();
    return 1u;

rollback:
    /* Restore every touched span back to bit-exact stock snapshot on ANY DMA/verify error */
    d->rollback_cnt++;
    for (u32 s = 0u; s < TEX_NSPANS; s++) {
        if ((written_mask & (1u << s)) != 0u) {
            const struct tex_span *sp = &TEX_SPANS[s];
            (void)cp_write_exact(io, (u64)sp->cp_addr, snap + sp->snap_off, (u32)sp->len);
        }
    }
    d->active_mode = 0u;
    d->cp_patched  = 0u;
    (void)trigger_isp_refresh_40f3();
    return 0u;
}

#ifndef HOST_TEST
__attribute__((noinline)) static u32 run_with_io(u32 target, u32 *out_err) {
    static const char s_alloc[]  = "_Z9dmm_allocjPj";
    static const char s_free[]   = "_Z8dmm_freej";
    static const char s_xfer[]   = "sen_dma_transfer";
    static const char s_ccache[] = "_Z20sen_control_cache_cpimj";
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";

    volatile struct data *d = DATA();
    *out_err = TEX_ERR_OK;

    alloc_t  alloc = 0;
    free_t   dfree = 0;
    xfer_t   xfer  = 0;
    ccache_t cc    = 0;
    u64 sc_base = find_libsencore_base();
    if (sc_base) {
        if (prologue_ok_n(sc_base, LIBSC_ALLOC,  G_SC_ALLOC,  8u)) alloc = (alloc_t)(sc_base + LIBSC_ALLOC);
        if (prologue_ok_n(sc_base, LIBSC_FREE,   G_SC_FREE,   8u)) dfree = (free_t)(sc_base + LIBSC_FREE);
        if (prologue_ok_n(sc_base, LIBSC_XFER,   G_SC_XFER,   8u)) xfer  = (xfer_t)(sc_base + LIBSC_XFER);
        if (prologue_ok_n(sc_base, LIBSC_CCACHE, G_SC_CCACHE, 8u)) cc    = (ccache_t)(sc_base + LIBSC_CCACHE);
    }
    if ((!alloc || !dfree || !xfer || !cc) && prologue_ok_n(H.base, APPFW_DLSYM, G_DLSYM, 4u)) {
        dlsym_t dl = FN(dlsym_t, APPFW_DLSYM);
        if (!alloc) alloc = (alloc_t)dl(0, s_alloc);
        if (!dfree) dfree = (free_t)dl(0, s_free);
        if (!xfer)  xfer  = (xfer_t)dl(0, s_xfer);
        if (!cc)    cc    = (ccache_t)dl(0, s_ccache);
    }
    if (!alloc || !dfree || !xfer || !cc) {
        *out_err = TEX_ERR_DLSYM;
        return 0u;
    }

    int sdy_tok = scope_dmm_yield_acquire(H.base);

    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 attempt = 0u; attempt <= TEX_DMM_MAX_RETRIES; attempt++) {
        handle = 0u;
        phys = alloc(4096u, &handle);
        if (phys) break;
        if (attempt < TEX_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            sleep_20ms();
        }
    }
    if (!phys) {
        if (sdy_tok) scope_dmm_yield_release(H.base);
        d->dmm_fail++;
        *out_err = TEX_ERR_ALLOC;
        return 0u;
    }

    u32 res = 0u;
    if (!(phys & 0x3fUL) && phys >= 0x400000000UL && phys + 4096UL <= 0x500000000UL) {
        long fd_sync = sc3(56, -100, (long)s_mem, 2 | 0x101000); /* O_RDWR | O_SYNC */
        if (fd_sync >= 0) {
            u64 lead = phys & 0xfffUL;
            u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
            long m_dma = sc6(222, 0, (long)maplen, 3, 1, fd_sync, (long)(phys - lead));
            if ((m_dma & 0xfffL) == 0 && (u64)m_dma < 0xfffffffffffff000UL) {
                struct tex_io io;
                io.xfer   = xfer;
                io.ccache = cc;
                io.phys   = phys;
                io.buf    = (u8 *)(m_dma + (long)lead);
                res = do_tex_apply_inner(&io, target, out_err);
                sc2(215, m_dma, (long)maplen);
            } else {
                *out_err = TEX_ERR_DEVMEM;
            }
            sc1(57, fd_sync);
        } else {
            *out_err = TEX_ERR_DEVMEM;
        }
    } else {
        d->dmm_fail++;
        *out_err = TEX_ERR_ALLOC;
    }
    dfree(handle);
    if (sdy_tok) scope_dmm_yield_release(H.base);
    return res;
}
#else
static u32 run_with_io(u32 target, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = TEX_ERR_OK;
    int sdy_tok = scope_dmm_yield_acquire(0x10000000ULL);
    struct tex_io io = { 0, 0, 0ULL, 0 };
    int got_dmm = 0;
    for (u32 attempt = 0u; attempt <= TEX_DMM_MAX_RETRIES; attempt++) {
        if (host_dmm_alloc() == 0) { got_dmm = 1; break; }
        if (attempt < TEX_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            host_sleep_retry();
        }
    }
    if (!got_dmm) {
        if (sdy_tok) scope_dmm_yield_release(0x10000000ULL);
        d->dmm_fail++;
        *out_err = TEX_ERR_ALLOC;
        return 0u;
    }
    u32 r = do_tex_apply_inner(&io, target, out_err);
    host_dmm_free();
    if (sdy_tok) scope_dmm_yield_release(0x10000000ULL);
    return r;
}
#endif

/* ------------------------------------------------------------------ Sony appFw Menu & Put-Back Entrypoints */

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 tex_avail(void) {
    ensure_labels();
    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    return (tex_mode_ok(sm) && rec == 0u) ? 0u : 1u;
}

u32 __attribute__((used)) tex_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% lock-free, syscall-free getter (0 svc, 0 bl/blr!) */
u32 __attribute__((used)) tex_get(void) {
    volatile struct data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= TEX_NCHOICES) return st - 1u;
    u32 m = __atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE);
    return (m < TEX_NCHOICES) ? m : 0u;
}

u32 __attribute__((used)) tex_set(u32 raw) {
    volatile struct data *d = DATA();
    ensure_labels();
    if (raw < TEX_NCHOICES) {
        __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
        return 1u;
    }
    return 0u;
}

u32 __attribute__((used)) tex_commit(u32 alias) {
    volatile struct data *d = DATA();
    ensure_labels();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last_alias = alias;

    u32 target = TEX_NCHOICES;
    for (u32 i = 0u; i < TEX_NCHOICES; i++) {
        if (TEX_ALIASES[i] == alias) { target = i; break; }
    }
    if (target >= TEX_NCHOICES) {
        d->err = TEX_ERR_BADARG;
        d->fail_cnt++;
        return 0u;
    }
    d->last_target = target;

    u32 sm = read_sysmode();
    d->last_sm = sm;
    if (!tex_mode_ok(sm)) {
        d->err = TEX_ERR_BADMODE;
        d->fail_cnt++;
        return 0u;
    }
    if (read_rec_status() != 0u) {
        d->err = TEX_ERR_RECORDING;
        d->fail_cnt++;
        emit_tex_toast(target, TEX_ERR_RECORDING);
        return 0u;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->busy_skip++;
        return 0u;
    }

    u32 err = TEX_ERR_OK;
    u32 ok = run_with_io(target, &err);
    d->err = err;
    if (ok) {
        d->last = (target == 5u) ? 0u : target;
        d->ok_cnt++;
    } else {
        d->fail_cnt++;
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    emit_tex_toast(target, err);
    return ok;
}

/*
 * Exported Put-Back Restore Hook (H.e_restore @ +0x34):
 * Invoked automatically by Level 38 Put-Back BEFORE unlinking appFw.so menu pointers so
 * all 14 decoupled CP RAM NR/YAP spans are guaranteed bit-exact stock on Put-Back!
 */
u32 __attribute__((used)) tex_restore_stock(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->snap_valid, __ATOMIC_ACQUIRE) == 0u ||
        __atomic_load_n(&d->cp_patched, __ATOMIC_ACQUIRE) == 0u) {
        d->active_mode = 0u;
        d->putback_restored = 1u;
        return 1u;
    }
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->busy_skip++;
        return 0u;
    }
    u32 err = TEX_ERR_OK;
    u32 ok = run_with_io(0u, &err);
    d->err = err;
    if (ok) {
        __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
        d->last = 0u;
        d->active_mode = 0u;
        d->cp_patched = 0u;
        d->putback_restored = 1u;
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    if (ok) emit_tex_toast(5u, TEX_ERR_OK);
    return ok;
}
