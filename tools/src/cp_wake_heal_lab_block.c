/*
 * cp_wake_heal_lab_block.c — Wave 30 Track 1: Universal Lab Suspend-to-RAM CP Wake-Heal Engine
 *                            (`cp_wake_heal_lab_c2_v1`, Levels 36/37/38 — 0 B AP RX cave,
 *                             0 NAND, 0 NVRAM, 0 LSE, 0 ADRP, 0 FP/SIMD)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Strictly mutually exclusive with Flagship cp_wake_heal[_pal]_c2_v1 (shares dead en9=0
 * donor leaf 0x05a053e0 +0xa8 and 'WHAL' v1 ABI so xpan_stills_c2_v1 discovers and drives
 * wake_heal_tick(sm) automatically with 0 changes to xpan_stills_c2_v1!).
 *
 * Supports EVERY opt-in --lab-* CP mode + ALL co-resident CP modules via Dynamic Live CP Snapshot:
 *   - Active Lab CP modes: --lab-allfps, --lab-og30p-4k, --lab-scope30p-12b,
 *                          --lab-og1080-120p, --lab-og1080-hfr, --lab-gate3-pal50
 *   - Co-resident CP peers: evffill_c2_v1, lcdfill_c2_v2, focusmap_og_c2_v1,
 *                           xpan_cp_c2_v1, af_spot_custom_cp_c2_v1, cineei_cp_c2_v1, dmmwb4688_c2_v1
 *
 * Architecture:
 *   1. On first awake Stills tick (sm==2, rec==0), snapshots live CP RAM into a persistent
 *      40 KB anonymous RW mmap buffer in AP LPDDR4 (which survives Linux Suspend-to-RAM!):
 *        - Captures ONLY hooks in WH_LAB_HOOKS[] whose live bytes differ from stock
 *        - Captures ONLY non-zero static cave/RW spans across 0x00C2F3E0..0x00C30000 (skipping
 *          cold cave 0x00C2FF00..3F) and 0x00117000..0x00123000 (skipping receipt 0x00117380..BF
 *          and runtime-unpacked scratch 0x00117D80..0x0011CEFF)
 *        - Auto-detects optional L13 dmmwb4688_c2_v1 (4 x 20 B DMM records)
 *        - Seals snapshot with CRC-32
 *   2. Zero-overhead (~60 ns/frame, 0 DMA) Suspend-to-RAM detection while awake (4 clock signals).
 *   3. Fail-closed wake probe -> Safe Stills gate (sm==2, rec==0) -> strict pre-flight stock
 *      verification across UIPC node, cold cave 0x00C2FF00, optional DMM, every snapshotted
 *      cave (all-zero), and every snapshotted hook (exact stock bytes) -> ordered restore
 *      (DMM -> Caves/RW first -> Hooks second) -> proven 3-stage Cortex-R5 I-cache + BPIALLIS
 *      flush via 0x00C2FF00 + sen_control_dmm_cp staging (0x36900000) + receipt proof ->
 *      live AP peer re-sync (dsqmenu, xpan_stills) -> green UXMB toast!
 */

#ifndef WH_TYPES_FROM_POOL
#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef u32  *(*mode_t_)(void);
typedef u64   (*alloc_t)(u32 size, u32 *handle);
typedef u64   (*free_t)(u32 handle);
typedef u32   (*xfer_t)(u32 dir, u64 src, u64 dst, u32 size);
typedef int   (*ccache_t)(int dir, u64 addr, u32 size);
typedef int   (*dmmcp_t)(int mode, int op, u64 *ptr, u32 size);

#ifndef WH_TYPES_FROM_POOL
struct wh_dmm_rec {
    u32 rec_addr;
    u32 site_off;
    u32 new_val;
    u8  stock[20];
};

struct wh_hook_spec {
    u32 addr;
    u16 len;
    u16 pad;
    u8  stock[12];
};
#endif

#ifndef WH_INLINE_HOST_POOL
#include "cp_wake_heal_lab_pool.h"
#endif

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

/* ---- Constants & ABI ---- */
#define WH_VER                  1u
#define WH_LAB_TAG              0x42414C57u /* 'WLAB' in H.pad[0] */
#define WH_CP_LO                0x00108000UL
#define WH_CP_HI                0x10000000UL
#define WH_CP_DMM_HI            0x80000000UL

#define WH_CP_DSQ_REG           0x001157c0UL
#define WH_CP_XPAN_REG          0x00115800UL
#define WH_CP_LAB_REG           0x00117000UL
#define WH_CP_RECEIPT_VA        0x00117380UL
#define WH_CP_LAB_RX_SIG_VA     0x00c2f400UL
#define WH_CP_EVFFILL_SIG_VA    0x00c2fe30UL
#define WH_CP_COLD_CAVE_VA      0x00c2ff00UL

#define WH_CP_UIPC_HDL_VA       0x01a7eaacUL
#define WH_CP_UIPC_FN_OFF       0x14UL
#define WH_CP_UIPC_STOCK_FN     0x00bef5c3u

#define WH_LIBSC_MIN_RX         0x00014000UL

#define WH_PEER_DSQ_LEAF        0x05A10C08UL
#define WH_PEER_DSQ_MAGIC       0x32515344u /* 'DSQ2' */

#define WH_PEER_XPAN_LEAF       0x05A31D60UL
#define WH_PEER_XPAN_MAGIC      0x4E415058u /* 'XPAN' */
#define WH_PEER_XPAN_ERR_RELOAD 12u

#define WH_PEER_SQ2M_LEAF       0x059E3C88UL
#define WH_PEER_SQ2M_MAGIC      0x4D325153u /* 'SQ2M' */
#define WH_CP_SQ24_EN_REG       0x00117004UL

#define WH_PEER_FILM_LEAF       0x05A22440UL
#define WH_PEER_FILM_MAGIC      0x4D4C4946u /* 'FILM' */
#define WH_FILM_TOAST_CAP       0x544D4232u /* '2BMT' */

/* Snapshot buffer sizing (40 KB persistent anonymous RW mmap in AP LPDDR4) */
#define WH_SNAP_MAGIC           0x504E534Cu /* 'LSNP' */
#define WH_SNAP_MMAP_BYTES      40960UL
#define WH_SNAP_MAX_HOOKS       96u         /* covers all Lab CP modes incl. scope120p + sq240p + pal50_ff241 */
#define WH_SNAP_MAX_CAVES       64u
#define WH_SNAP_DATA_CAP        36864u      /* 36 KB raw cave payload cap (max Lab mode ~14 KB) */
#define WH_CHUNK_MAX            2048u

/* Error codes (0 = OK; 1..19 aligned with cp_wake_heal_c2_v1, 20..23 Lab snapshot codes) */
#define WH_ERR_OK               0u
#define WH_ERR_NO_SENCORE       1u
#define WH_ERR_DMM_ALLOC        2u
#define WH_ERR_DEVMEM           3u
#define WH_ERR_DMA_RD           4u
#define WH_ERR_DMA_WR           5u
#define WH_ERR_UIPC_NODE        6u
#define WH_ERR_UIPC_FN          7u
#define WH_ERR_COLD_CAVE        8u
#define WH_ERR_DMM_GUARD        9u
#define WH_ERR_SNAP_CRC         14u
#define WH_ERR_L16_GUARD        15u
#define WH_ERR_ICACHE_FLUSH     16u
#define WH_ERR_VERIFY           17u
#define WH_ERR_SCRATCH_MMAP     18u
#define WH_ERR_REC_ACTIVE       19u
#define WH_ERR_NO_SNAP          20u
#define WH_ERR_SNAP_EMPTY       21u
#define WH_ERR_SNAP_OVERFLOW    22u

/* Wake detection thresholds (nanoseconds) */
#define WH_JUMP_NS              100000000ULL  /* 100 ms clock delta jump */
#define WH_FRAME_GAP_NS         1500000000ULL /* 1.5 s frame gap */
#define WH_PROBE_INTERVAL_NS    100000000ULL  /* 100 ms between probe retries */
#define WH_PROBE_BUDGET_INIT    50u           /* up to 5.0 s while CP PCIe EP / UIPC boots */
#define WH_STILLS_BUDGET_INIT   30u           /* up to 3.0 s retry budget upon entering Stills */
#define WH_DMM_MAX_RETRIES      6u
#define WH_DMM_RETRY_NS         15000000L     /* 15 ms */

#define WH_ACCENT_GREEN         UX_ACCENT_TEAL /* 1u */
#define WH_ACCENT_AMBER         UX_ACCENT_GOLD /* 0u */
#define WH_ACCENT_RED           UX_ACCENT_WARN /* 3u */

/* ---- Header (64 B @ block + 0x00, matches xpan_stills probe_wake_heal ABI!) ---- */
struct hdr {
    u32 magic;       /* +0x00: WH_MAGIC ('WHAL' = 0x4C414857) */
    u32 version;     /* +0x04: 1u */
    u64 base;        /* +0x08: appFw.so load base (patched by L37) */
    u64 data;        /* +0x10: 4 KB anonymous RW data page (patched by L37) */
    u32 tick_off;    /* +0x18: 0x40u */
    u32 is_pal;      /* +0x1c: 0u (region-agnostic) */
    u32 pad[8];      /* +0x20: pad[0] = WH_LAB_TAG ('WLAB') */
};

struct peer_hdr {
    u32 magic;
    u32 version;
    u64 base;
    u64 data;
    u32 f0, f1, f2, f3, f4;
    u32 pad[3];
};

/* Persistent AP-side snapshot layout inside WH_SNAP_MMAP_BYTES anonymous RW mmap */
struct wh_snap_hook {
    u32 addr;
    u16 len;
    u16 pad;
    u8  stock[12];
    u8  live[12];
};

struct wh_snap_cave {
    u32 addr;
    u32 len;
    u32 data_off;
};

struct wh_lab_snapshot {
    u32 magic;           /* WH_SNAP_MAGIC */
    u32 crc32;           /* CRC-32 of bytes [8 .. payload_end) */
    u32 lab_magic;       /* CP[0x00117000] observed at snapshot time (e.g. 'AFPS'/'OG30'/...) */
    u32 has_dmmwb;       /* 1 if L13 dmmwb4688_c2_v1 active at snapshot time */
    u32 sig_va[2];       /* Two non-zero probe addresses for fast wake check */
    u32 sig_val[2];      /* Expected non-zero u32 values at sig_va[0..1] */
    u32 nhooks;
    u32 ncaves;
    u32 data_used;
    u32 pad;
    struct wh_snap_hook hooks[WH_SNAP_MAX_HOOKS]; /* 64 * 32 = 2048 B */
    struct wh_snap_cave caves[WH_SNAP_MAX_CAVES]; /* 64 * 12 =  768 B */
    u8  data[WH_SNAP_DATA_CAP];                   /* 36864 B          */
};

_Static_assert(sizeof(struct wh_lab_snapshot) <= WH_SNAP_MMAP_BYTES, "snapshot fits in 40 KB mmap");

/* ---- Volatile Runtime Data Page (4 KB anonymous RW, 104 words dumped by L36) ---- */
struct data {
    /* dw[0..7] */
    volatile u32 ticks;
    volatile u32 wake_triggers;
    volatile u32 probe_attempts;
    volatile u32 probe_intact_cnt;
    volatile u32 probe_dma_retry;
    volatile u32 heal_ok_cnt;
    volatile u32 heal_fail_cnt;
    volatile u32 last_err;
    /* dw[8..15] — dw[8]=heal_pending read by xpan_stills_c2_v1! */
    volatile u32 heal_pending;
    volatile u32 probe_budget;
    volatile u32 icache_receipt;
    volatile u32 last_sm;
    volatile u32 snap_lab_magic;
    volatile u32 snap_has_dmmwb;
    volatile u32 last_dsq_mode;
    volatile u32 last_xpan_mode;
    /* dw[16..23] */
    volatile u32 last_uipc_node;
    volatile u32 snap_hook_cnt;
    volatile u32 last_heal_ms;
    volatile u32 busy;
    volatile u32 toast_sent;
    volatile u32 toast_pending_sent;
    volatile u32 trig_mask;
    volatile u32 armed;
    /* dw[24..31] */
    volatile u32 force_probe;
    volatile u32 auto_disabled;
    volatile u32 l16_spans_wrote;
    volatile u32 last_guard_addr;
    u64          snap_ptr;       /* +0x70: persistent 40 KB AP mmap pointer */
    u64          libsencore_base;/* +0x78 */
    /* +0x80: 64-bit clock anchors */
    u64          last_mono_ns;
    u64          last_boot_ns;
    u64          last_real_ns;
    u64          last_probe_ns;
    /* dw[40..47]: I-cache flush diagnostics */
    volatile u32 icache_step;
    volatile u32 icache_trig_ok;
    volatile u32 icache_rest_ok;
    volatile u32 icache_rb_ok;
    volatile u32 icache_fn_rb;
    volatile u32 icache_before;
    volatile u32 icache_after;
    volatile u32 icache_stub_rb;
    /* dw[48..55]: callback swap probes */
    volatile u32 icache_swap_rb;
    volatile u32 icache_swap_rb_ok;
    volatile u32 icache_swap_receipt;
    volatile u32 icache_swap_receipt_ok;
    volatile u32 icache_pre_restore_receipt;
    volatile u32 icache_pre_restore_receipt_ok;
    volatile u32 icache_swap_slot;
    volatile u32 icache_reserved;
    /* dw[56..79]: raw-DMA poke diagnostics */
    volatile u32 raw_after_write;
    volatile u32 raw_after_write_ok;
    volatile u32 raw_after_read;
    volatile u32 raw_after_read_ok;
    volatile u32 rawpoke_write_ok;
    volatile u32 rawpoke_rb;
    volatile u32 rawpoke_rb_ok;
    volatile u32 rawpoke_inv_ok;
    volatile u32 rawpoke_after_inv_rb;
    volatile u32 rawpoke_after_inv_rb_ok;
    volatile u32 rawpoke_trigger_ok;
    volatile u32 rawpoke_receipt;
    volatile u32 rawpoke_receipt_ok;
    volatile u32 raw_restore_write_ok;
    volatile u32 raw_restore_rb;
    volatile u32 raw_restore_rb_ok;
    volatile u32 raw_restore_inv_ok;
    volatile u32 raw_final_rb;
    volatile u32 raw_final_rb_ok;
    volatile u32 rawpoke_used;
    volatile u32 rawpoke_success;
    volatile u32 raw_after_trigger_rb;
    volatile u32 raw_after_trigger_rb_ok;
    volatile u32 raw_reserved;
    /* dw[80..103]: CP-side DMM copy fallback + Lab snapshot telemetry */
    volatile u32 dmm_used;
    volatile u32 dmm_alloc_rc;
    volatile u32 dmm_buf;
    volatile u32 dmm_write_ok;
    volatile u32 dmm_buf_rb_ok;
    volatile u32 dmm_commit_rc;
    volatile u32 dmm_dst_rb_ok;
    volatile u32 dmm_set_ok;
    volatile u32 dmm_trigger_ok;
    volatile u32 dmm_receipt;
    volatile u32 dmm_rest_alloc_rc;
    volatile u32 dmm_rest_buf;
    volatile u32 dmm_rest_commit_rc;
    volatile u32 dmm_rest_ok;
    volatile u32 dmm_final_rb;
    volatile u32 dmm_final_rb_ok;
    volatile u32 dmm_success;
    /* dw[97..103]: Lab snapshot summary */
    volatile u32 snap_ok;
    volatile u32 snap_cave_cnt;
    volatile u32 snap_cave_bytes;
    volatile u32 snap_crc32;
    volatile u32 snap_sig0_va;
    volatile u32 snap_sig1_va;
    volatile u32 force_resnap;
};

_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct data, heal_pending) == 0x20u, "xpan_stills ABI dw[8]");
_Static_assert(__builtin_offsetof(struct data, snap_ptr) == 0x70u, "u64 alignment");
_Static_assert(sizeof(struct data) <= 0x200u, "data fits easily in 4 KB page");

#ifndef HOST_TEST
__attribute__((section(".rodata.0hdr"), used))
static const volatile struct hdr H = {
    WH_MAGIC, WH_VER, 0UL, 0UL, 0x40u, 0u,
    { WH_LAB_TAG, 0u, 0u, 0u, 0u, 0u, 0u, 0u }
};
#define DATA()    ((volatile struct data *)H.data)
#define FN(T, O)  ((T)(H.base + (u64)(O)))
#define DMB_ISH() __asm__ volatile("dmb ish" ::: "memory")
#define DSB_SY()  __asm__ volatile("dsb sy"  ::: "memory")
#else
extern struct hdr  host_hdr;
extern struct data host_data;
#define H         host_hdr
#define DATA()    (&host_data)
#define DMB_ISH() do { } while (0)
#define DSB_SY()  do { } while (0)
#endif

/* Static scan regions for dynamic Lab CP cave/RW capture (strictly skips 0x00117380..BF & 0x00C2FF00..3F!) */
struct wh_scan_region { u32 start; u32 len; };
static const struct wh_scan_region WH_LAB_SCAN_REGIONS[5] = {
    { 0x00c2f3e0u, 0x0b20u }, /* 0x00C2F3E0..0x00C2FF00 (2848 B RX caves: Lab + af_spot + evffill + xpan_cp) */
    { 0x00c2ff40u, 0x00c0u }, /* 0x00C2FF40..0x00C30000 ( 192 B RX caves: af_spot + evffill CAVE2)           */
    { 0x00117000u, 0x0380u }, /* 0x00117000..0x00117380 ( 896 B RW: reg + cfg + drv_state + SPI + jobs)      */
    { 0x00117400u, 0x0980u }, /* 0x00117400..0x00117D80 (2432 B RW: ZPD_OPB + jobs + bundles + DFE)          */
    { 0x0011cf00u, 0x6100u }, /* 0x0011CF00..0x00123000 (24832 B RW: RLE/word delta streams for all Lab CP)  */
};

static const u32 WH_DSQ_WORDS[11] = {
    0x00000000u, 0x00010304u, 0x00020203u, 0x00030508u,
    0x00040509u, 0x00050102u, 0x00060403u, 0x00070302u,
    0x00080805u, 0x00090905u, 0x000a0201u
};

static const u32 WH_XPAN_WORDS[3] = {
    0x00000000u, 0x58500001u, 0x58500002u
};

/* Cold-Cave 56-byte ARMv7 ICIALLUIS + BPIALLIS + Hardware Receipt Stub @ 0x00c2ff00 */
static const u32 WH_ICACHE_STUB[14] = {
    0xe3a01000u, /* 0x00: mov  r1, #0                             */
    0xf57ff04fu, /* 0x04: dsb  sy                                 */
    0xee071f11u, /* 0x08: mcr  p15, #0, r1, c7, c1, #0 (ICIALLUIS)*/
    0xee071fd1u, /* 0x0c: mcr  p15, #0, r1, c7, c1, #6 (BPIALLIS) */
    0xf57ff04fu, /* 0x10: dsb  sy                                 */
    0xf57ff06fu, /* 0x14: isb  sy                                 */
    0xe59f2010u, /* 0x18: ldr  r2, [pc, #0x10] -> 0x00c2ff30      */
    0xe5923000u, /* 0x1c: ldr  r3, [r2]                           */
    0xe2833001u, /* 0x20: add  r3, r3, #1                         */
    0xe5823000u, /* 0x24: str  r3, [r2]                           */
    0xe59f2004u, /* 0x28: ldr  r2, [pc, #0x04] -> 0x00c2ff34      */
    0xe12fff12u, /* 0x2c: bx   r2                                 */
    (u32)WH_CP_RECEIPT_VA, /* 0x30: .word 0x00117380              */
    WH_CP_UIPC_STOCK_FN    /* 0x34: .word 0x00bef5c3 (Thumb)      */
};

/* ---- Utility Helpers ---- */
static inline u32 rd_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
static inline void wr_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}
static inline int bad_cp_ptr(u32 v) {
    return (v & 3u) || (u64)v < WH_CP_LO || (u64)v >= WH_CP_HI;
}
static int bytes_equal(const u8 *a, const u8 *b, u32 len) {
    for (u32 i = 0u; i < len; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}
static u32 calc_crc32(const u8 *buf, u32 len) {
    u32 crc = 0xffffffffu;
    for (u32 i = 0u; i < len; i++) {
        crc ^= (u32)buf[i];
        for (u32 b = 0u; b < 8u; b++) {
            u32 m = (u32)(-(int)(crc & 1u));
            crc = (crc >> 1) ^ (0xedb88320u & m);
        }
    }
    return ~crc;
}
static u32 snap_calc_crc(const struct wh_lab_snapshot *s) {
    u32 body_len = (u32)((u64)&s->data[0] - (u64)&s->lab_magic) + s->data_used;
    return calc_crc32((const u8 *)&s->lab_magic, body_len);
}

/* ---- Platform Syscalls & Hardware Abstraction ---- */
#ifndef HOST_TEST
static inline long sc1(long nr, long a) {
    register long x8 __asm__("x8") = nr, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc2(long nr, long a, long b) {
    register long x8 __asm__("x8") = nr, x0 __asm__("x0") = a, x1 __asm__("x1") = b;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline long sc3(long nr, long a, long b, long c) {
    register long x8 __asm__("x8") = nr, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc6(long nr, long a, long b, long c, long d, long e, long f) {
    register long x8 __asm__("x8") = nr, x0 __asm__("x0") = a, x1 __asm__("x1") = b,
                  x2 __asm__("x2") = c, x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

static u64 read_clock_ns(u32 clk_id) {
    struct { i64 sec, nsec; } ts = { 0, 0 };
    if (sc2(113, (long)clk_id, (long)&ts) != 0) return 0ULL;
    if (ts.sec < 0 || ts.nsec < 0) return 0ULL;
    return (u64)ts.sec * 1000000000ULL + (u64)ts.nsec;
}

static int prologue_ok(u64 base, u64 off, const u32 *want, u32 n) {
    const volatile u32 *p = (const volatile u32 *)(base + off);
    for (u32 k = 0u; k < n; k++) {
        if (p[k] != want[k]) return 0;
    }
    return 1;
}

static u32 read_rec_status(void) {
    if (H.base < 0x10000UL) return 0u;
    if (!prologue_ok(H.base, APPFW_REC_STAT_FN, G_RECSTAT, 2u)) return 0u;
    u32 *p = FN(mode_t_, APPFW_REC_STAT_FN)();
    return p ? *p : 0u;
}

static void sleep_retry(void) {
    struct { long sec, nsec; } ts = { 0L, WH_DMM_RETRY_NS };
    sc2(101, (long)&ts, 0L);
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
    u64 cs = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cs) return cs;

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
                if (ln + 1u < sizeof(line)) line[ln++] = c;
                else over = 1;
                continue;
            }
            line[ln] = '\0';
            if (!over && ln > 20u && !sc_base) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p == '-' && parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] && perms[1] && perms[2] && perms[3] && perms[4] == ' ') {
                        if (parse_hex(perms + 5, &foff, &p) && foff == 0UL &&
                            perms[0] == 'r' && perms[2] == 'x' &&
                            lo + WH_LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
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

struct wh_io {
    alloc_t  alloc;
    free_t   free_;
    xfer_t   xfer;
    ccache_t ccache;
    dmmcp_t  dmm_cp;
    u32      dmm_handle;
    u64      dma_phys;
    long     fd_mem;
    long     dma_map;
    u64      dma_maplen;
    volatile u8 *dma_buf;
    int      dmm_yielded;
};

static int resolve_sencore(u64 sb, struct wh_io *io) {
    if (sb &&
        prologue_ok(sb, LIBSC_ALLOC,  G_SC_ALLOC,  4u) &&
        prologue_ok(sb, LIBSC_FREE,   G_SC_FREE,   4u) &&
        prologue_ok(sb, LIBSC_CCACHE, G_SC_CCACHE, 4u) &&
        prologue_ok(sb, LIBSC_DMMCP,  G_SC_DMMCP,  4u) &&
        prologue_ok(sb, LIBSC_XFER,   G_SC_XFER,   4u)) {
        io->alloc  = (alloc_t)(sb + LIBSC_ALLOC);
        io->free_  = (free_t)(sb + LIBSC_FREE);
        io->ccache = (ccache_t)(sb + LIBSC_CCACHE);
        io->dmm_cp = (dmmcp_t)(sb + LIBSC_DMMCP);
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
    static const char s_dmmcp[]  = "_Z18sen_control_dmm_cpiiPmj";
    io->alloc  = (alloc_t)ds(0, s_alloc);
    io->free_  = (free_t)ds(0, s_free);
    io->xfer   = (xfer_t)ds(0, s_xfer);
    io->ccache = (ccache_t)ds(0, s_ccache);
    io->dmm_cp = (dmmcp_t)ds(0, s_dmmcp);
    return (io->alloc && io->free_ && io->xfer && io->ccache && io->dmm_cp) ? 1 : 0;
}

static u32 open_io(struct wh_io *io, u32 max_tries) {
    static const char s_mem[] __attribute__((aligned(8))) = "/dev/mem";
    io->dmm_handle = 0u;
    io->dma_phys   = 0UL;
    io->fd_mem     = -1L;
    io->dma_map    = 0L;
    io->dma_maplen = 0UL;
    io->dma_buf    = 0;

    u64 sc_base = find_sencore_base();
    if (!resolve_sencore(sc_base, io)) return WH_ERR_NO_SENCORE;

    for (u32 r = 0u; r < max_tries; r++) {
        io->dmm_handle = 0u;
        io->dma_phys = io->alloc(4096u, &io->dmm_handle);
        if (io->dma_phys) break;
        if (r + 1u < max_tries) sleep_retry();
    }
    if (!io->dma_phys) return WH_ERR_DMM_ALLOC;
    if ((io->dma_phys & 0x3fUL) || io->dma_phys < 0x400000000UL || io->dma_phys + 4096UL > 0x500000000UL) {
        io->free_(io->dmm_handle);
        io->dmm_handle = 0u;
        return WH_ERR_DMM_ALLOC;
    }

    long fd = sc3(56, -100, (long)s_mem, 2 | 0x101000); /* O_RDWR | O_SYNC */
    if (fd < 0) {
        io->free_(io->dmm_handle);
        io->dmm_handle = 0u;
        return WH_ERR_DEVMEM;
    }
    u64 lead   = io->dma_phys & 0xfffUL;
    u64 maplen = (lead + 4096UL + 0xfffUL) & ~0xfffUL;
    long m = sc6(222, 0, (long)maplen, 3, 1, fd, (long)(io->dma_phys - lead));
    if ((m & 0xfffL) != 0 || (u64)m >= 0xfffffffffffff000UL) {
        sc1(57, fd);
        io->free_(io->dmm_handle);
        io->dmm_handle = 0u;
        return WH_ERR_DEVMEM;
    }
    io->fd_mem     = fd;
    io->dma_map    = m;
    io->dma_maplen = maplen;
    io->dma_buf    = (volatile u8 *)(m + (long)lead);
    return WH_ERR_OK;
}

static void close_io(struct wh_io *io) {
    if (io->dma_map) { sc2(215, io->dma_map, (long)io->dma_maplen); io->dma_map = 0L; }
    if (io->fd_mem >= 0) { sc1(57, io->fd_mem); io->fd_mem = -1L; }
    if (io->dmm_handle) { io->free_(io->dmm_handle); io->dmm_handle = 0u; }
}

static u8 *alloc_scratch(u64 len) {
    u64 alen = (len + 0xfffUL) & ~0xfffUL;
    long m = sc6(222, 0, (long)alen, 3, 0x22, -1L, 0L); /* PROT_RW, MAP_PRIVATE|MAP_ANON */
    if ((m & 0xfffL) != 0 || (u64)m >= 0xfffffffffffff000UL) return 0;
    return (u8 *)m;
}

static void free_scratch(u8 *p, u64 len) {
    if (!p) return;
    u64 alen = (len + 0xfffUL) & ~0xfffUL;
    sc2(215, (long)p, (long)alen);
}

static int cp_read(struct wh_io *io, u64 addr, u32 len, u8 *out) {
    if (len == 0u || len > 3968u) return 0;
    if (addr < WH_CP_LO || addr + len > WH_CP_HI) return 0;
    u64 lo = addr & ~63UL;
    u64 hi = (addr + len + 63UL) & ~63UL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    if (io->ccache(0, lo, n) != 0) return 0;
    if (io->xfer(0u, lo, io->dma_phys, n) != 0u) return 0;
    DSB_SY();
    u32 off = (u32)(addr - lo);
    for (u32 i = 0u; i < len; i++) out[i] = io->dma_buf[off + i];
    return 1;
}

static int cp_write(struct wh_io *io, u64 addr, const u8 *in, u32 len) {
    if (len == 0u || len > 3968u) return 0;
    if (addr < WH_CP_LO || addr + len > WH_CP_DMM_HI) return 0;
    u64 lo = addr & ~63UL;
    u64 hi = (addr + len + 63UL) & ~63UL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    u32 off = (u32)(addr - lo);
    if (off != 0u || (off + len) != n) {
        if (io->ccache(0, lo, n) != 0) return 0;
        if (io->xfer(0u, lo, io->dma_phys, n) != 0u) return 0;
        DSB_SY();
    }
    for (u32 i = 0u; i < len; i++) io->dma_buf[off + i] = in[i];
    DSB_SY();
    if (io->xfer(1u, io->dma_phys, lo, n) != 0u) return 0;
    if (io->ccache(1, lo, n) != 0) return 0;
    return 1;
}

static int cp_trigger_cache_clean(struct wh_io *io, u64 addr, u32 len) {
    return (io->ccache(0, addr, len) == 0) ? 1 : 0;
}

static int cp_peek_raw(struct wh_io *io, u64 addr, u32 len, u8 *out) {
    if (len == 0u || len > 3968u) return 0;
    if (addr < WH_CP_LO || addr + len > WH_CP_DMM_HI) return 0;
    u64 lo = addr & ~63UL;
    u64 hi = (addr + len + 63UL) & ~63UL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    if (io->xfer(0u, lo, io->dma_phys, n) != 0u) return 0;
    DSB_SY();
    u32 off = (u32)(addr - lo);
    for (u32 i = 0u; i < len; i++) out[i] = io->dma_buf[off + i];
    return 1;
}

static int cp_peek_raw32(struct wh_io *io, u64 addr, u32 *out) {
    u8 b[4];
    if (!cp_peek_raw(io, addr, 4u, b)) return 0;
    *out = rd_le32(b);
    return 1;
}

static int cp_poke_raw32(struct wh_io *io, u64 addr, u32 val) {
    if (addr < WH_CP_LO || addr + 4UL > WH_CP_HI) return 0;
    u64 lo = addr & ~63UL;
    u64 hi = (addr + 4UL + 63UL) & ~63UL;
    u32 n  = (u32)(hi - lo);
    if (n != 64u) return 0;
    if (io->xfer(0u, lo, io->dma_phys, n) != 0u) return 0;
    DSB_SY();
    u32 off = (u32)(addr - lo);
    u8 b[4];
    wr_le32(b, val);
    for (u32 i = 0u; i < 4u; i++) io->dma_buf[off + i] = b[i];
    DSB_SY();
    if (io->xfer(1u, io->dma_phys, lo, n) != 0u) return 0;
    DSB_SY();
    return 1;
}

static int cp_cache_invalidate(struct wh_io *io, u64 addr, u32 len) {
    if (len == 0u || len > 4096u) return 0;
    if (addr < WH_CP_LO || addr + len > WH_CP_HI) return 0;
    u64 lo = addr & ~63UL;
    u64 hi = (addr + len + 63UL) & ~63UL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    return (io->ccache(1, lo, n) == 0) ? 1 : 0;
}

static int cp_dmm_cp(struct wh_io *io, int mode, int op, u64 *ptr, u32 size) {
    return io->dmm_cp(mode, op, ptr, size);
}

static volatile u32 *resolve_peer_data(u64 leaf_va, u64 ptr_off, u32 magic_a, u32 magic_b) {
    if (H.base < 0x10000UL) return 0;
    u64 fn_va = *(const volatile u64 *)(H.base + leaf_va + ptr_off);
    if (fn_va < 0x10000UL) return 0;
    u64 hdr_va = fn_va & ~0xfffUL;
    if (hdr_va < 0x10000UL) return 0;
    const volatile struct peer_hdr *ph = (const volatile struct peer_hdr *)hdr_va;
    u32 mg = ph->magic;
    if (mg != magic_a && mg != magic_b) return 0;
    if (ph->version != 1u && ph->version != 2u) return 0;
    if (ph->base != H.base || ph->data < 0x10000UL) return 0;
    return (volatile u32 *)ph->data;
}

static void post_film_toast(const char *msg, u32 accent, u32 dur_ms) {
    if (H.base < 0x10000UL) return;
    u64 ptrs[2];
    ptrs[0] = *(const volatile u64 *)(H.base + WH_PEER_FILM_LEAF + 0xa8UL);
    ptrs[1] = *(const volatile u64 *)(H.base + WH_PEER_FILM_LEAF + 0x70UL);
    u64 fd = 0UL;
    for (u32 pi = 0u; pi < 2u; pi++) {
        u64 fn_va = ptrs[pi];
        if (fn_va < 0x10000UL || (fn_va >= H.base && fn_va < H.base + 0x08000000UL)) continue;
        u64 film_hdr = fn_va & ~0xfffUL;
        if (film_hdr < 0x10000UL) continue;
        const volatile struct peer_hdr *fh = (const volatile struct peer_hdr *)film_hdr;
        u32 cap = *(const volatile u32 *)(film_hdr + 0x34UL);
        if (fh->magic == WH_PEER_FILM_MAGIC && fh->base == H.base &&
            cap == WH_FILM_TOAST_CAP && fh->data >= 0x10000UL && (fh->data & 0xfffUL) == 0UL) {
            fd = fh->data;
            break;
        }
    }
    if (!fd) return;
    volatile u32  *p_seq = (volatile u32 *)(fd + 0x50UL);
    volatile u32  *p_acc = (volatile u32 *)(fd + 0x54UL);
    volatile u32  *p_dur = (volatile u32 *)(fd + 0x58UL);
    volatile char *p_txt = (volatile char *)(fd + 0x5cUL);
    u32 i = 0u;
    while (i < 35u && msg[i]) { p_txt[i] = msg[i]; i++; }
    while (i < 36u) { p_txt[i++] = '\0'; }
    *p_acc = accent;
    *p_dur = dur_ms;
    DMB_ISH();
    *p_seq = (*p_seq) + 1u;
    DATA()->toast_sent++;
}

#else /* HOST_TEST */
struct wh_io { int dummy; int dmm_yielded; };
extern u64  host_read_clock_ns(u32 clk_id);
extern u32  host_read_rec_status(void);
extern u32  host_open_io(struct wh_io *io, u32 max_tries);
extern void host_close_io(struct wh_io *io);
extern u8  *host_alloc_scratch(u64 len);
extern void host_free_scratch(u8 *p, u64 len);
extern int  host_cp_read(struct wh_io *io, u64 addr, u32 len, u8 *out);
extern int  host_cp_write(struct wh_io *io, u64 addr, const u8 *in, u32 len);
extern int  host_cp_dmm_cp(struct wh_io *io, int mode, int op, u64 *ptr, u32 size);
extern int  host_cp_trigger_cache_clean(struct wh_io *io, u64 addr, u32 len);
extern int  host_cp_peek_raw(struct wh_io *io, u64 addr, u32 len, u8 *out);
extern int  host_cp_peek_raw32(struct wh_io *io, u64 addr, u32 *out);
extern int  host_cp_poke_raw32(struct wh_io *io, u64 addr, u32 val);
extern int  host_cp_cache_invalidate(struct wh_io *io, u64 addr, u32 len);
extern volatile u32 *host_resolve_peer_data(u64 leaf_va, u64 ptr_off, u32 magic_a, u32 magic_b);
extern void host_post_toast(const char *msg, u32 accent, u32 dur_ms);

#define read_clock_ns(c)               host_read_clock_ns(c)
#define read_rec_status()              host_read_rec_status()
#define open_io(io, t)                 host_open_io((io), (t))
#define close_io(io)                   host_close_io(io)
#define alloc_scratch(l)               host_alloc_scratch(l)
#define free_scratch(p, l)             host_free_scratch((p), (l))
#define cp_read(io, a, l, o)           host_cp_read((io), (a), (l), (o))
#define cp_write(io, a, i, l)          host_cp_write((io), (a), (i), (l))
#define cp_dmm_cp(io,m,o,p,s)          host_cp_dmm_cp((io), (m), (o), (p), (s))
#define cp_trigger_cache_clean(io,a,l) host_cp_trigger_cache_clean((io), (a), (l))
#define cp_peek_raw(io,a,l,o)          host_cp_peek_raw((io), (a), (l), (o))
#define cp_peek_raw32(io,a,o)          host_cp_peek_raw32((io), (a), (o))
#define cp_poke_raw32(io,a,v)          host_cp_poke_raw32((io), (a), (v))
#define cp_cache_invalidate(io,a,l)    host_cp_cache_invalidate((io), (a), (l))
#define resolve_peer_data(l,o,ma,mb)   host_resolve_peer_data((l),(o),(ma),(mb))
static void post_film_toast(const char *msg, u32 accent, u32 dur_ms) {
    DATA()->toast_sent++;
    host_post_toast(msg, accent, dur_ms);
}
#endif

static void wh_post_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    if (ux_post_toast((ux_u64)H.base, UX_SRC_WAKEHEAL, prio, accent, dur_ms,
                      UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, msg)) {
        DATA()->toast_sent++;
        return;
    }
    post_film_toast(msg, accent, dur_ms);
}

/* Wave 32.2: Yield `scope_osd` persistent 61 KB DMM Unit 0x192 cleanly before
 * allocating our 4 KB DMM buffer, and release strictly after `dmm_free`. */
static u32 wh_open_io(struct wh_io *io, u32 max_tries) {
    io->dmm_yielded = scope_dmm_yield_acquire((sdy_u64)H.base);
    u32 oerr = open_io(io, max_tries);
    if (oerr != WH_ERR_OK && io->dmm_yielded) {
        scope_dmm_yield_release((sdy_u64)H.base);
        io->dmm_yielded = 0;
    }
    return oerr;
}

static void wh_close_io(struct wh_io *io) {
    close_io(io);
    if (io->dmm_yielded) {
        scope_dmm_yield_release((sdy_u64)H.base);
        io->dmm_yielded = 0;
    }
}

static int cp_read32(struct wh_io *io, u64 addr, u32 *out) {
    u8 b[4];
    if (!cp_read(io, addr, 4u, b)) return 0;
    *out = rd_le32(b);
    return 1;
}

static int cp_write32(struct wh_io *io, u64 addr, u32 val) {
    u8 b[4];
    wr_le32(b, val);
    return cp_write(io, addr, b, 4u);
}

/* Chunked CP write for arbitrary cave sizes (> 2048 B) */
static int cp_write_span(struct wh_io *io, u64 addr, const u8 *in, u32 len) {
    u32 off = 0u;
    while (off < len) {
        u32 n = len - off;
        if (n > WH_CHUNK_MAX) n = WH_CHUNK_MAX;
        if (!cp_write(io, addr + off, in + off, n)) return 0;
        off += n;
    }
    return 1;
}

static int cp_dmm_write_block(struct wh_io *io, u64 dst, const u8 *src, u32 len, u32 restore) {
    volatile struct data *d = DATA();
    if (len == 0u || len > 64u) return 0;
    if (dst < WH_CP_LO || dst + len > WH_CP_HI) return 0;
    if (!restore) {
        d->dmm_alloc_rc = 0xffffffffu;
        d->dmm_buf = 0u;
        d->dmm_write_ok = 0u;
        d->dmm_buf_rb_ok = 0u;
        d->dmm_commit_rc = 0xffffffffu;
        d->dmm_dst_rb_ok = 0u;
    } else {
        d->dmm_rest_alloc_rc = 0xffffffffu;
        d->dmm_rest_buf = 0u;
        d->dmm_rest_commit_rc = 0xffffffffu;
    }

    u64 buf = dst;
    int rc = cp_dmm_cp(io, 1, 1, &buf, len);
    if (!restore) { d->dmm_alloc_rc = (u32)rc; d->dmm_buf = (u32)buf; }
    else          { d->dmm_rest_alloc_rc = (u32)rc; d->dmm_rest_buf = (u32)buf; }
    if (rc != 0 || buf < WH_CP_LO || buf + len > WH_CP_DMM_HI) return 0;

    int wok = cp_write(io, buf, src, len);
    if (!restore) d->dmm_write_ok = (u32)(wok != 0);
    if (!wok) return 0;

    u8 rb[64];
    int rbok = cp_peek_raw(io, buf, len, rb);
    int same = rbok && bytes_equal(rb, src, len);
    if (!restore) d->dmm_buf_rb_ok = (u32)(same != 0);
    if (!same) return 0;

    u64 dummy = dst;
    rc = cp_dmm_cp(io, 1, 8, &dummy, len);
    if (!restore) d->dmm_commit_rc = (u32)rc;
    else          d->dmm_rest_commit_rc = (u32)rc;
    if (rc != 0) return 0;

    u8 drb[64];
    int drbok = cp_peek_raw(io, dst, len, drb);
    same = drbok && bytes_equal(drb, src, len);
    if (!restore) d->dmm_dst_rb_ok = (u32)(same != 0);
    return 1;
}

/* ============================================================================
 * Phase 1: Dynamic Live CP Snapshot (captures ANY active --lab-* mode + peers)
 * ============================================================================ */
__attribute__((noinline)) static u32 do_take_snapshot(struct wh_io *io) {
    volatile struct data *d = DATA();
    struct wh_lab_snapshot *snap = (struct wh_lab_snapshot *)(u64)d->snap_ptr;
    if (!snap) {
        snap = (struct wh_lab_snapshot *)alloc_scratch(WH_SNAP_MMAP_BYTES);
        if (!snap) return WH_ERR_SCRATCH_MMAP;
        d->snap_ptr = (u64)snap;
    }

    u8 *chunk = alloc_scratch(WH_CHUNK_MAX);
    if (!chunk) return WH_ERR_SCRATCH_MMAP;

    /* Zero header counters */
    snap->magic      = 0u;
    snap->crc32      = 0u;
    snap->lab_magic  = 0u;
    snap->has_dmmwb  = 0u;
    snap->sig_va[0]  = 0u;
    snap->sig_va[1]  = 0u;
    snap->sig_val[0] = 0u;
    snap->sig_val[1] = 0u;
    snap->nhooks     = 0u;
    snap->ncaves     = 0u;
    snap->data_used  = 0u;

    /* 1. Scan all 48 union hook spans -> capture ONLY active (live != stock) hooks! */
    for (u32 i = 0u; i < WH_LAB_NHOOKS; i++) {
        u32 addr = WH_LAB_HOOKS[i].addr;
        u32 len  = WH_LAB_HOOKS[i].len;
        u8 live[12];
        if (!cp_read(io, (u64)addr, len, live)) { free_scratch(chunk, WH_CHUNK_MAX); return WH_ERR_DMA_RD; }
        if (!bytes_equal(live, WH_LAB_HOOKS[i].stock, len)) {
            if (snap->nhooks >= WH_SNAP_MAX_HOOKS) { free_scratch(chunk, WH_CHUNK_MAX); return WH_ERR_SNAP_OVERFLOW; }
            struct wh_snap_hook *sh = &snap->hooks[snap->nhooks++];
            sh->addr = addr;
            sh->len  = (u16)len;
            sh->pad  = 0u;
            for (u32 k = 0u; k < len; k++) {
                sh->stock[k] = WH_LAB_HOOKS[i].stock[k];
                sh->live[k]  = live[k];
            }
            for (u32 k = len; k < 12u; k++) { sh->stock[k] = 0u; sh->live[k] = 0u; }
        }
    }

    /* 2. Scan all 5 static cave/RW regions -> coalesce non-zero 4B-aligned runs (gap <= 16 B) */
    for (u32 r = 0u; r < 5u; r++) {
        u32 r_start = WH_LAB_SCAN_REGIONS[r].start;
        u32 r_len   = WH_LAB_SCAN_REGIONS[r].len;
        u32 off = 0u;
        while (off < r_len) {
            u32 n = r_len - off;
            if (n > WH_CHUNK_MAX) n = WH_CHUNK_MAX;
            if (!cp_read(io, (u64)r_start + off, n, chunk)) {
                free_scratch(chunk, WH_CHUNK_MAX);
                return WH_ERR_DMA_RD;
            }
            u32 p = 0u;
            while (p + 4u <= n) {
                if (rd_le32(chunk + p) == 0u) { p += 4u; continue; }
                u32 run_s = p;
                u32 run_e = p + 4u;
                p += 4u;
                while (p + 4u <= n) {
                    if (rd_le32(chunk + p) != 0u) {
                        run_e = p + 4u;
                        p += 4u;
                    } else if (p - run_e < 16u) {
                        p += 4u;
                    } else {
                        break;
                    }
                }
                u32 run_addr = r_start + off + run_s;
                u32 run_len  = run_e - run_s;
                /* Merge seamlessly across chunk boundaries if contiguous with previous cave */
                if (snap->ncaves > 0u) {
                    struct wh_snap_cave *prev = &snap->caves[snap->ncaves - 1u];
                    if (prev->addr + prev->len == run_addr &&
                        snap->data_used + run_len <= WH_SNAP_DATA_CAP) {
                        for (u32 k = 0u; k < run_len; k++) snap->data[snap->data_used + k] = chunk[run_s + k];
                        prev->len += run_len;
                        snap->data_used += run_len;
                        continue;
                    }
                }
                if (snap->ncaves >= WH_SNAP_MAX_CAVES || snap->data_used + run_len > WH_SNAP_DATA_CAP) {
                    free_scratch(chunk, WH_CHUNK_MAX);
                    return WH_ERR_SNAP_OVERFLOW;
                }
                struct wh_snap_cave *sc = &snap->caves[snap->ncaves++];
                sc->addr     = run_addr;
                sc->len      = run_len;
                sc->data_off = snap->data_used;
                for (u32 k = 0u; k < run_len; k++) snap->data[snap->data_used + k] = chunk[run_s + k];
                snap->data_used += run_len;
            }
            off += n;
        }
    }

    /* 3. Auto-detect optional L13 dmmwb4688_c2_v1 (all 4 x 20 B records active) */
    {
        u32 dmm_act = 0u;
        for (u32 i = 0u; i < 4u; i++) {
            u8 rec[20];
            if (!cp_read(io, (u64)WH_DMM_RECS[i].rec_addr, 20u, rec)) {
                free_scratch(chunk, WH_CHUNK_MAX);
                return WH_ERR_DMA_RD;
            }
            u32 so = WH_DMM_RECS[i].site_off;
            if (rd_le32(rec + so) == WH_DMM_RECS[i].new_val) {
                int other_ok = 1;
                for (u32 j = 0u; j < 20u; j++) {
                    if (j >= so && j < so + 4u) continue;
                    if (rec[j] != WH_DMM_RECS[i].stock[j]) { other_ok = 0; break; }
                }
                if (other_ok) dmm_act++;
            }
        }
        snap->has_dmmwb = (dmm_act == 4u) ? 1u : 0u;
    }

    free_scratch(chunk, WH_CHUNK_MAX);

    if (snap->nhooks == 0u && snap->ncaves == 0u && !snap->has_dmmwb) {
        return WH_ERR_SNAP_EMPTY;
    }

    /* 4. Choose two non-zero wake-probe signatures (preferring Lab REG 0x00117000 + Lab RX 0x00C2F400 / evffill 0x00C2FE30) */
    u32 w_reg = 0u, w_rx = 0u, w_evf = 0u;
    (void)cp_read32(io, WH_CP_LAB_REG, &w_reg);
    (void)cp_read32(io, WH_CP_LAB_RX_SIG_VA, &w_rx);
    (void)cp_read32(io, WH_CP_EVFFILL_SIG_VA, &w_evf);
    snap->lab_magic = w_reg;

    u32 nsig = 0u;
    if (w_reg != 0u) { snap->sig_va[nsig] = (u32)WH_CP_LAB_REG; snap->sig_val[nsig] = w_reg; nsig++; }
    if (w_rx  != 0u && nsig < 2u) { snap->sig_va[nsig] = (u32)WH_CP_LAB_RX_SIG_VA; snap->sig_val[nsig] = w_rx; nsig++; }
    if (w_evf != 0u && nsig < 2u) { snap->sig_va[nsig] = (u32)WH_CP_EVFFILL_SIG_VA; snap->sig_val[nsig] = w_evf; nsig++; }
    for (u32 i = 0u; i < snap->ncaves && nsig < 2u; i++) {
        u32 v = rd_le32(snap->data + snap->caves[i].data_off);
        if (v != 0u && (nsig == 0u || snap->caves[i].addr != snap->sig_va[0])) {
            snap->sig_va[nsig] = snap->caves[i].addr;
            snap->sig_val[nsig] = v;
            nsig++;
        }
    }
    if (nsig == 0u && snap->nhooks > 0u) {
        snap->sig_va[0]  = snap->hooks[0].addr;
        snap->sig_val[0] = rd_le32(snap->hooks[0].live);
        nsig = 1u;
    }
    if (nsig == 0u && snap->has_dmmwb) {
        snap->sig_va[0]  = WH_DMM_RECS[0].rec_addr + WH_DMM_RECS[0].site_off;
        snap->sig_val[0] = WH_DMM_RECS[0].new_val;
        nsig = 1u;
    }
    if (nsig == 1u) {
        snap->sig_va[1]  = snap->sig_va[0];
        snap->sig_val[1] = snap->sig_val[0];
    }

    snap->crc32 = snap_calc_crc(snap);
    DMB_ISH();
    snap->magic = WH_SNAP_MAGIC;

    d->snap_ok         = 1u;
    d->snap_lab_magic  = snap->lab_magic;
    d->snap_has_dmmwb  = snap->has_dmmwb;
    d->snap_hook_cnt   = snap->nhooks;
    d->snap_cave_cnt   = snap->ncaves;
    d->snap_cave_bytes = snap->data_used;
    d->snap_crc32      = snap->crc32;
    d->snap_sig0_va    = snap->sig_va[0];
    d->snap_sig1_va    = snap->sig_va[1];
    return WH_ERR_OK;
}

/* ============================================================================
 * Phase 3: Fail-Closed Wake Probe, Verification, Ordered Restore & I-Cache Flush
 * ============================================================================ */
__attribute__((noinline)) static u32 do_wake_heal_inner(struct wh_io *io, u32 sm) {
    volatile struct data *d = DATA();
    u8 *tmp_buf = 0;
    u32 err = WH_ERR_OK;
    u64 t0_ns = read_clock_ns(1u);

    const struct wh_lab_snapshot *snap = (const struct wh_lab_snapshot *)(u64)d->snap_ptr;
    if (!d->snap_ok || !snap || snap->magic != WH_SNAP_MAGIC) {
        return WH_ERR_NO_SNAP;
    }

    /* 1. Read-Only CP Probe on snapshotted signature addresses */
    u32 s0 = 0u, s1 = 0u;
    if (!cp_read32(io, (u64)snap->sig_va[0], &s0) || !cp_read32(io, (u64)snap->sig_va[1], &s1)) {
        d->probe_dma_retry++;
        return WH_ERR_DMA_RD;
    }
    if (s0 == snap->sig_val[0] || s1 == snap->sig_val[1]) {
        /* CP mods are STILL intact — false-alarm clock jump, 0 bytes written! */
        d->probe_intact_cnt++;
        d->probe_budget = 0u;
        d->heal_pending = 0u;
        d->toast_pending_sent = 0u;
        return WH_ERR_OK;
    }

    /* CP cold-reloaded stock cpapp-b.bin! */
    d->heal_pending = 1u;

    /* 2. Safe Stills Gate */
    if (sm != 2u) {
        if (!d->toast_pending_sent) {
            d->toast_pending_sent = 1u;
            wh_post_toast("CP WOKE * SWITCH STILLS TO HEAL", UX_PRIO_WARN, WH_ACCENT_AMBER, 3000u);
        }
        d->probe_budget = 0u;
        return WH_ERR_OK;
    }
    { u32 _r = read_rec_status(); if (_r == 1u || _r == 2u) return WH_ERR_REC_ACTIVE; }

    /* 3A. Verify AP snapshot CRC-32 BEFORE touching CP */
    if (snap->nhooks > WH_SNAP_MAX_HOOKS || snap->ncaves > WH_SNAP_MAX_CAVES ||
        snap->data_used > WH_SNAP_DATA_CAP || snap_calc_crc(snap) != snap->crc32) {
        err = WH_ERR_SNAP_CRC;
        goto fail;
    }

    tmp_buf = alloc_scratch(WH_CHUNK_MAX);
    if (!tmp_buf) { err = WH_ERR_SCRATCH_MMAP; goto fail; }

    /* 3B. Verify UIPC SenSlave handle chain (0x01a7eaac -> node+0x14 == 0x00bef5c3).
     *     During early CP boot after Suspend-to-RAM resume, DMA reads or NULL pointers
     *     are transient (0 bytes written to CP yet) -> retry while probe_budget > 0. */
    u32 uipc_node = 0u, uipc_fn = 0u;
    if (!cp_read32(io, WH_CP_UIPC_HDL_VA, &uipc_node)) {
        d->last_guard_addr = (u32)WH_CP_UIPC_HDL_VA;
        err = WH_ERR_DMA_RD;
        goto retry_or_fail;
    }
    if (uipc_node == 0u) {
        d->last_guard_addr = (u32)WH_CP_UIPC_HDL_VA;
        err = WH_ERR_UIPC_NODE;
        goto retry_or_fail;
    }
    if (bad_cp_ptr(uipc_node)) {
        d->last_guard_addr = (u32)WH_CP_UIPC_HDL_VA;
        err = WH_ERR_UIPC_NODE;
        goto fail;
    }
    d->last_uipc_node = uipc_node;
    if (!cp_read32(io, (u64)uipc_node + WH_CP_UIPC_FN_OFF, &uipc_fn)) {
        d->last_guard_addr = uipc_node + (u32)WH_CP_UIPC_FN_OFF;
        err = WH_ERR_DMA_RD;
        goto retry_or_fail;
    }
    if (uipc_fn == 0u) {
        d->last_guard_addr = uipc_node + (u32)WH_CP_UIPC_FN_OFF;
        err = WH_ERR_UIPC_FN;
        goto retry_or_fail;
    }
    if (uipc_fn != WH_CP_UIPC_STOCK_FN) {
        d->last_guard_addr = uipc_node + (u32)WH_CP_UIPC_FN_OFF;
        err = WH_ERR_UIPC_FN;
        goto fail;
    }

    /* 3C. Verify Cold Cave 0x00c2ff00..0x00c2ff3f is 64 zero bytes */
    if (!cp_read(io, WH_CP_COLD_CAVE_VA, 64u, tmp_buf)) { err = WH_ERR_DMA_RD; goto retry_or_fail; }
    for (u32 i = 0u; i < 64u; i++) {
        if (tmp_buf[i] != 0u) {
            d->last_guard_addr = (u32)WH_CP_COLD_CAVE_VA + i;
            err = WH_ERR_COLD_CAVE;
            goto fail;
        }
    }

    /* 3D. If dmmwb4688 was active at snapshot time, verify all 4x20B stock records match bit-for-bit */
    if (snap->has_dmmwb) {
        for (u32 i = 0u; i < 4u; i++) {
            if (!cp_read(io, (u64)WH_DMM_RECS[i].rec_addr, 20u, tmp_buf)) { err = WH_ERR_DMA_RD; goto retry_or_fail; }
            for (u32 j = 0u; j < 20u; j++) {
                if (tmp_buf[j] != WH_DMM_RECS[i].stock[j]) {
                    d->last_guard_addr = WH_DMM_RECS[i].rec_addr + j;
                    err = WH_ERR_DMM_GUARD;
                    goto fail;
                }
            }
        }
    }

    /* 3E. Verify EVERY snapshotted cave/RW span is currently all-zero in CP RAM! */
    for (u32 i = 0u; i < snap->ncaves; i++) {
        u32 addr = snap->caves[i].addr;
        u32 len  = snap->caves[i].len;
        u32 off  = 0u;
        while (off < len) {
            u32 n = len - off;
            if (n > WH_CHUNK_MAX) n = WH_CHUNK_MAX;
            if (!cp_read(io, (u64)addr + off, n, tmp_buf)) { err = WH_ERR_DMA_RD; goto retry_or_fail; }
            for (u32 k = 0u; k < n; k++) {
                if (tmp_buf[k] != 0u) {
                    d->last_guard_addr = addr + off + k;
                    err = WH_ERR_L16_GUARD;
                    goto fail;
                }
            }
            off += n;
        }
    }

    /* 3F. Verify EVERY snapshotted hook span currently matches exact stock bytes! */
    for (u32 i = 0u; i < snap->nhooks; i++) {
        u32 addr = snap->hooks[i].addr;
        u32 len  = snap->hooks[i].len;
        if (!cp_read(io, (u64)addr, len, tmp_buf)) { err = WH_ERR_DMA_RD; goto retry_or_fail; }
        for (u32 k = 0u; k < len; k++) {
            if (tmp_buf[k] != snap->hooks[i].stock[k]) {
                d->last_guard_addr = addr + k;
                err = WH_ERR_L16_GUARD;
                goto fail;
            }
        }
    }

    /* ============================================================================
     * ALL PRE-FLIGHT GUARDS PASSED 100%! BEGIN ORDERED VOLATILE CP RESTORE!
     * ============================================================================ */

    /* 4A. Restore optional L13 dmmwb4688 (4 words) */
    if (snap->has_dmmwb) {
        for (u32 i = 0u; i < 4u; i++) {
            u64 wa = (u64)WH_DMM_RECS[i].rec_addr + (u64)WH_DMM_RECS[i].site_off;
            if (!cp_write32(io, wa, WH_DMM_RECS[i].new_val)) { err = WH_ERR_DMA_WR; goto fail; }
        }
    }

    /* 4B. Pass 1: CAVES & RW TABLES FIRST (zero live branch hooks yet!) */
    u32 spans_wrote = 0u;
    for (u32 i = 0u; i < snap->ncaves; i++) {
        if (!cp_write_span(io, (u64)snap->caves[i].addr, snap->data + snap->caves[i].data_off, snap->caves[i].len)) {
            err = WH_ERR_DMA_WR;
            goto fail;
        }
        spans_wrote++;
    }

    /* 4C. Pass 2: TEXT HOOKS SECOND */
    for (u32 i = 0u; i < snap->nhooks; i++) {
        if (!cp_write(io, (u64)snap->hooks[i].addr, snap->hooks[i].live, snap->hooks[i].len)) {
            err = WH_ERR_DMA_WR;
            goto fail;
        }
        spans_wrote++;
    }
    d->l16_spans_wrote = spans_wrote;

    /* 4D. Hardware-Guaranteed Cortex-R5 L1 I-Cache + BPIALLIS Flush (3-stage proven fallback incl. DMM copy!) */
    {
        u8 stub_bytes[56];
        for (u32 i = 0u; i < 14u; i++) wr_le32(stub_bytes + i * 4u, WH_ICACHE_STUB[i]);
        d->icache_step = 1u;
        if (!cp_write(io, WH_CP_COLD_CAVE_VA, stub_bytes, 56u)) { err = WH_ERR_ICACHE_FLUSH; goto fail; }
        d->icache_step = 2u;
        {
            u8 stub_rb[56];
            u32 stub_ok = (cp_read(io, WH_CP_COLD_CAVE_VA, 56u, stub_rb) && bytes_equal(stub_rb, stub_bytes, 56u)) ? 1u : 0u;
            d->icache_stub_rb = stub_ok;
            if (!stub_ok) { err = WH_ERR_ICACHE_FLUSH; goto fail; }
        }
        u32 r_before = 0u;
        d->icache_step = 3u;
        if (!cp_read32(io, WH_CP_RECEIPT_VA, &r_before)) { err = WH_ERR_ICACHE_FLUSH; goto fail; }
        d->icache_before = r_before;

        u64 fn_slot = (u64)uipc_node + WH_CP_UIPC_FN_OFF;
        d->icache_step = 4u;
        if (!cp_write32(io, fn_slot, (u32)WH_CP_COLD_CAVE_VA)) { err = WH_ERR_ICACHE_FLUSH; goto fail; }

        d->icache_step = 5u;
        {
            u32 raw0 = 0u, swap_rb = 0u, raw1 = 0u, swap_rcpt = 0u;
            d->raw_after_write_ok    = (u32)(cp_peek_raw32(io, fn_slot, &raw0) != 0);
            d->raw_after_write       = raw0;
            d->icache_swap_rb_ok     = (u32)(cp_read32(io, fn_slot, &swap_rb) != 0);
            d->icache_swap_rb        = swap_rb;
            d->icache_swap_slot      = (u32)fn_slot;
            d->raw_after_read_ok     = (u32)(cp_peek_raw32(io, fn_slot, &raw1) != 0);
            d->raw_after_read        = raw1;
            d->icache_swap_receipt_ok = (u32)(cp_read32(io, WH_CP_RECEIPT_VA, &swap_rcpt) != 0);
            d->icache_swap_receipt   = swap_rcpt;
        }

        d->icache_step = 6u;
        int trig_ok = cp_trigger_cache_clean(io, WH_CP_RECEIPT_VA, 64u);
        d->icache_trig_ok = (u32)(trig_ok != 0);
        {
            u32 at = 0u;
            d->raw_after_trigger_rb_ok = (u32)(cp_peek_raw32(io, fn_slot, &at) != 0);
            d->raw_after_trigger_rb    = at;
        }
        u32 pre_restore = 0u;
        int pre_restore_ok = cp_read32(io, WH_CP_RECEIPT_VA, &pre_restore);
        d->icache_pre_restore_receipt_ok = (u32)(pre_restore_ok != 0);
        d->icache_pre_restore_receipt    = pre_restore;

        int first_success   = (pre_restore_ok && pre_restore > r_before) ? 1 : 0;
        int rawpoke_used    = 0;
        int rawpoke_success = 0;
        if (trig_ok && !first_success) {
            rawpoke_used = 1;
            d->rawpoke_used = 1u;
            int rp_ok = cp_poke_raw32(io, fn_slot, (u32)WH_CP_COLD_CAVE_VA);
            d->rawpoke_write_ok = (u32)(rp_ok != 0);
            u32 rp_rb = 0u;
            int rp_rb_ok = cp_peek_raw32(io, fn_slot, &rp_rb);
            d->rawpoke_rb_ok = (u32)(rp_rb_ok != 0); d->rawpoke_rb = rp_rb;
            int rp_inv_ok = cp_cache_invalidate(io, fn_slot, 4u);
            d->rawpoke_inv_ok = (u32)(rp_inv_ok != 0);
            u32 rp_inv_rb = 0u;
            int rp_inv_rb_ok = cp_peek_raw32(io, fn_slot, &rp_inv_rb);
            d->rawpoke_after_inv_rb_ok = (u32)(rp_inv_rb_ok != 0); d->rawpoke_after_inv_rb = rp_inv_rb;
            int rp_trig_ok = cp_trigger_cache_clean(io, WH_CP_RECEIPT_VA, 64u);
            d->rawpoke_trigger_ok = (u32)(rp_trig_ok != 0);
            u32 rp_rcpt = 0u;
            int rp_rcpt_ok = cp_read32(io, WH_CP_RECEIPT_VA, &rp_rcpt);
            d->rawpoke_receipt_ok = (u32)(rp_rcpt_ok != 0); d->rawpoke_receipt = rp_rcpt;
            rawpoke_success = (rp_ok && rp_rb_ok && rp_rb == (u32)WH_CP_COLD_CAVE_VA &&
                               rp_inv_ok && rp_inv_rb_ok && rp_inv_rb == (u32)WH_CP_COLD_CAVE_VA &&
                               rp_trig_ok && rp_rcpt_ok && rp_rcpt > r_before) ? 1 : 0;
            d->rawpoke_success = (u32)(rawpoke_success != 0);

            d->icache_step = 7u;
            int rp_rest_ok = cp_poke_raw32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
            d->raw_restore_write_ok = (u32)(rp_rest_ok != 0);
            u32 rest_rb = 0u, final_rb = 0u;
            int rest_rb_ok = cp_peek_raw32(io, fn_slot, &rest_rb);
            d->raw_restore_rb_ok = (u32)(rest_rb_ok != 0); d->raw_restore_rb = rest_rb;
            int rest_inv_ok = cp_cache_invalidate(io, fn_slot, 4u);
            d->raw_restore_inv_ok = (u32)(rest_inv_ok != 0);
            int final_rb_ok = cp_peek_raw32(io, fn_slot, &final_rb);
            d->raw_final_rb_ok = (u32)(final_rb_ok != 0); d->raw_final_rb = final_rb;
            rp_rest_ok = (rp_rest_ok && rest_rb_ok && rest_rb == WH_CP_UIPC_STOCK_FN &&
                          rest_inv_ok && final_rb_ok && final_rb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
            if (!rp_rest_ok) {
                int wr_ok = cp_write32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
                final_rb_ok = cp_peek_raw32(io, fn_slot, &final_rb);
                d->raw_final_rb_ok = (u32)(final_rb_ok != 0); d->raw_final_rb = final_rb;
                rp_rest_ok = (wr_ok && final_rb_ok && final_rb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
            }
            d->icache_rest_ok = (u32)(rp_rest_ok != 0);
        }

        int dmm_success = 0;
        int dmm_commit_tried = 0;
        if (!first_success && !rawpoke_success) {
            u8 node_orig[16], node_patch[16];
            if (cp_read(io, fn_slot, 16u, node_orig)) {
                for (u32 i = 0u; i < 16u; i++) node_patch[i] = node_orig[i];
                wr_le32(node_patch, (u32)WH_CP_COLD_CAVE_VA);
                d->dmm_used = 1u;
                int set_ok = cp_dmm_write_block(io, fn_slot, node_patch, 16u, 0u);
                d->dmm_set_ok = (u32)(set_ok != 0);
                dmm_commit_tried = (d->dmm_commit_rc != 0xffffffffu) ? 1 : 0;
                if (set_ok) {
                    int dt_ok = cp_trigger_cache_clean(io, WH_CP_RECEIPT_VA, 64u);
                    d->dmm_trigger_ok = (u32)(dt_ok != 0);
                    u32 dr = 0u;
                    int dr_ok = cp_read32(io, WH_CP_RECEIPT_VA, &dr);
                    d->dmm_receipt = dr;
                    dmm_success = (dt_ok && dr_ok && dr > r_before) ? 1 : 0;
                }
                d->dmm_success = (u32)(dmm_success != 0);
                if (dmm_commit_tried) {
                    int drest = cp_dmm_write_block(io, fn_slot, node_orig, 16u, 1u);
                    d->dmm_rest_ok = (u32)(drest != 0);
                    u32 dfrb = 0u;
                    int dfrb_ok = cp_read32(io, fn_slot, &dfrb);
                    d->dmm_final_rb_ok = (u32)(dfrb_ok != 0); d->dmm_final_rb = dfrb;
                    int stock_ok = (drest && dfrb_ok && dfrb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
                    if (!stock_ok) {
                        int nw = cp_write32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
                        int nrb_ok = cp_read32(io, fn_slot, &dfrb);
                        d->dmm_final_rb_ok = (u32)(nrb_ok != 0); d->dmm_final_rb = dfrb;
                        stock_ok = (nw && nrb_ok && dfrb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
                    }
                    d->icache_rest_ok = (u32)((drest && stock_ok) != 0);
                }
            }
        }

        if (!rawpoke_used && !dmm_commit_tried) {
            d->icache_step = 7u;
            int rest_ok = cp_write32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
            u32 final_rb = 0u;
            int final_rb_ok = cp_peek_raw32(io, fn_slot, &final_rb);
            d->raw_final_rb_ok = (u32)(final_rb_ok != 0); d->raw_final_rb = final_rb;
            if (final_rb_ok && final_rb != WH_CP_UIPC_STOCK_FN) rest_ok = 0;
            d->icache_rest_ok = (u32)(rest_ok != 0);
        }

        u32 fn_rb = 0u, r_after = 0u;
        d->icache_step = 8u;
        int rb_ok = cp_read32(io, fn_slot, &fn_rb);
        d->icache_rb_ok = (u32)(rb_ok != 0); d->icache_fn_rb = fn_rb;
        d->icache_step = 9u;
        int ra_ok = cp_read32(io, WH_CP_RECEIPT_VA, &r_after);
        d->icache_after = r_after;
        int any_trig_ok = (trig_ok || rawpoke_success || dmm_success) ? 1 : 0;
        if (!any_trig_ok || !d->icache_rest_ok || !rb_ok || fn_rb != WH_CP_UIPC_STOCK_FN ||
            !ra_ok || r_after <= r_before) {
            err = WH_ERR_ICACHE_FLUSH;
            goto fail;
        }
        d->icache_step = 10u;
        d->icache_receipt = r_after;
    }

    /* 4E. Re-sync surviving live AP peer mode registers (dsqmenu, xpan_stills) */
    {
        u32 dsq_mode = 0u, xpan_mode = 0u;
        volatile u32 *dsq_dw = resolve_peer_data(WH_PEER_DSQ_LEAF, 0xa8UL, WH_PEER_DSQ_MAGIC, WH_PEER_DSQ_MAGIC);
        if (dsq_dw && dsq_dw[15] < 11u) dsq_mode = dsq_dw[15];
        volatile u32 *xpan_dw = resolve_peer_data(WH_PEER_XPAN_LEAF, 0xa8UL, WH_PEER_XPAN_MAGIC, WH_PEER_XPAN_MAGIC);
        if (xpan_dw && xpan_dw[15] < 3u) xpan_mode = xpan_dw[15];

        if (!cp_write32(io, WH_CP_DSQ_REG,  WH_DSQ_WORDS[dsq_mode]) ||
            !cp_write32(io, WH_CP_XPAN_REG, WH_XPAN_WORDS[xpan_mode])) {
            err = WH_ERR_DMA_WR;
            goto fail;
        }
        if (snap->lab_magic == 0x53513234u) {
            volatile u32 *sq2m_dw = resolve_peer_data(WH_PEER_SQ2M_LEAF, 0xa8UL, WH_PEER_SQ2M_MAGIC, WH_PEER_SQ2M_MAGIC);
            if (sq2m_dw && sq2m_dw[9] == 1u) {
                (void)cp_write32(io, WH_CP_SQ24_EN_REG, 0x53513234u);
            }
        }
        if (xpan_dw && xpan_dw[6] == WH_PEER_XPAN_ERR_RELOAD) {
            xpan_dw[6]  = 0u;
            xpan_dw[14] = WH_XPAN_WORDS[xpan_mode];
        }
        d->last_dsq_mode  = dsq_mode;
        d->last_xpan_mode = xpan_mode;
    }

    /* 4F. Final readback verification of restored signatures */
    {
        u32 v0 = 0u, v1 = 0u;
        if (!cp_read32(io, (u64)snap->sig_va[0], &v0) || v0 != snap->sig_val[0] ||
            !cp_read32(io, (u64)snap->sig_va[1], &v1) || v1 != snap->sig_val[1]) {
            err = WH_ERR_VERIFY;
            goto fail;
        }
    }

    d->last_err           = WH_ERR_OK;
    d->heal_pending       = 0u;
    d->probe_budget       = 0u;
    d->toast_pending_sent = 0u;
    d->heal_ok_cnt++;
    {
        u64 t1_ns = read_clock_ns(1u);
        d->last_heal_ms = (t1_ns >= t0_ns) ? (u32)((t1_ns - t0_ns) / 1000000ULL) : 0u;
    }
    free_scratch(tmp_buf, WH_CHUNK_MAX);
    wh_post_toast("LAB WAKE-HEAL * CP RESTORED (OK)", UX_PRIO_ACTION, WH_ACCENT_GREEN, 2000u);
    return WH_ERR_OK;

retry_or_fail:
    if (d->probe_budget > 0u) {
        if (tmp_buf) free_scratch(tmp_buf, WH_CHUNK_MAX);
        d->last_err = err;
        d->probe_dma_retry++;
        return err;
    }

fail:
    if (tmp_buf) free_scratch(tmp_buf, WH_CHUNK_MAX);
    d->last_err = err;
    d->heal_fail_cnt++;
    d->heal_pending = 0u;
    d->probe_budget = 0u;
    d->toast_pending_sent = 0u;
    wh_post_toast("LAB WAKE-HEAL * SKIPPED (RE-APPLY USB)", UX_PRIO_WARN, WH_ACCENT_RED, 3000u);
    return err;
}

/* ---- Pinned Entrypoint @ pb_block + 0x40 (.text.1tick) ---- */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1tick"), used))
#else
__attribute__((used))
#endif
u32 wake_heal_tick(u32 sm) {
    volatile struct data *d = DATA();
    d->ticks++;
    d->last_sm = sm;
    if (d->auto_disabled) return 0u;

    u64 real_ns = read_clock_ns(0u);
    u64 mono_ns = read_clock_ns(1u);
    u64 boot_ns = read_clock_ns(7u);

    if (!d->armed) {
        d->last_mono_ns  = mono_ns;
        d->last_boot_ns  = boot_ns;
        d->last_real_ns  = real_ns;
        d->last_probe_ns = mono_ns;
        d->armed = 1u;
    }

    /* Take one-time live CP snapshot in Stills mode (sm==2, rec==0) right after install */
    if ((!d->snap_ok || d->force_resnap) && sm == 2u && !(read_rec_status() == 1u || read_rec_status() == 2u)) {
        if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) == 0u) {
            struct wh_io io;
            u32 oerr = wh_open_io(&io, 2u);
            if (oerr == WH_ERR_OK) {
                u32 serr = do_take_snapshot(&io);
                wh_close_io(&io);
                d->last_err = serr;
                if (serr == WH_ERR_OK) d->force_resnap = 0u;
            } else {
                d->probe_dma_retry++;
            }
            __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
        }
        d->last_mono_ns = mono_ns;
        d->last_boot_ns = boot_ns;
        d->last_real_ns = real_ns;
        return 0u;
    }

    /* Detect real Suspend-to-RAM / Power-Switch OFF->ON via 3 zero-DMA clock-divergence signals
     * (Wave 52F: removed false-positive >=1.5s awake gap that stalled Gallery/Menu exit!) */
    u32 trig = 0u;
    if (mono_ns < d->last_mono_ns) {
        trig |= 1u;
    } else {
        u64 d_mono = mono_ns - d->last_mono_ns;
        if (boot_ns < d->last_boot_ns) trig |= 2u;
        else if ((boot_ns - d->last_boot_ns) > d_mono + WH_JUMP_NS) trig |= 2u;
        if (real_ns < d->last_real_ns) {
            trig |= 4u;
        } else {
            u64 d_real = real_ns - d->last_real_ns;
            if (d_real > d_mono + WH_JUMP_NS) trig |= 4u;
        }
    }
    if (d->force_probe) { d->force_probe = 0u; trig |= 16u; }

    d->last_mono_ns = mono_ns;
    d->last_boot_ns = boot_ns;
    d->last_real_ns = real_ns;

    if (trig != 0u) {
        d->wake_triggers++;
        d->trig_mask = trig;
        d->probe_budget = WH_PROBE_BUDGET_INIT;
        d->last_probe_ns = 0ULL;
    }

    int want_heal_now = (d->heal_pending != 0u && sm == 2u);
    if (want_heal_now && d->probe_budget == 0u) {
        d->probe_budget  = WH_STILLS_BUDGET_INIT;
        d->last_probe_ns = 0ULL;
    }
    if (!want_heal_now && d->probe_budget == 0u) return 0u;

    if (d->last_probe_ns != 0ULL && mono_ns >= d->last_probe_ns &&
        (mono_ns - d->last_probe_ns) < WH_PROBE_INTERVAL_NS) {
        return 0u;
    }
    { u32 _r = read_rec_status(); if (_r == 1u || _r == 2u) return 0u; }
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) != 0u) return 0u;

    d->last_probe_ns = mono_ns;
    d->probe_attempts++;
    if (d->probe_budget > 0u) d->probe_budget--;

    struct wh_io io;
    u32 oerr = wh_open_io(&io, want_heal_now ? WH_DMM_MAX_RETRIES : 1u);
    u32 res = 0u;
    if (oerr == WH_ERR_OK) {
        u32 prev_ok = d->heal_ok_cnt;
        u32 herr = do_wake_heal_inner(&io, sm);
        wh_close_io(&io);
        res = (herr == WH_ERR_OK && d->heal_ok_cnt > prev_ok) ? 1u : 0u;
    } else {
        d->probe_dma_retry++;
        if (d->probe_budget == 0u && want_heal_now) {
            d->last_err = oerr;
            d->heal_fail_cnt++;
            d->heal_pending = 0u;
        }
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return res;
}
