/*
 * cp_wake_heal_block.c — Wave 21: RAM-Only Automatic CP Wake-Heal Engine
 *                        (`cp_wake_heal_c2_v1` NTSC / `cp_wake_heal_pal_c2_v1` PAL)
 *                        Freestanding PIC AArch64 runtime block (Levels 36/37/38,
 *                        0 B RX cave, 0 NAND, 0 NVRAM, 0 LSE, 0 ADRP).
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Problem Solved:
 *   On Sony ILCE-7CM2, Power-Switch OFF->ON and Auto-Sleep->Wake enter Linux Suspend-to-RAM:
 *   AP DRAM (im.elf, appFw.so, libmpr.so, av-cam.bin, all L37 menus) survives in LPDDR4
 *   self-refresh, while CP (ARMv7-A/R coprocessor) powers off and cold-reloads stock
 *   /cp/cpapp-b.bin from flash on resume. Without Wake-Heal, AP remains modded while CP
 *   is stock, causing half-modded mismatches until a USB re-apply.
 *
 * How Wave 21 Solves It (100% Volatile RAM-Only, Unbrickable):
 *   1. Zero-overhead wake detection (< 60 ns per LiveView/OSD frame while awake, 0 DMA):
 *      Invoked lock-free from xpan_stills_c2_v1's xpan_hook_draw_fb via dead en9=0 donor
 *      leaf 0x05a053e0 (+0xa8). Monitors CLOCK_MONOTONIC / CLOCK_BOOTTIME / CLOCK_REALTIME
 *      for Suspend-to-RAM deltas, Sony utimer resets, or >= 500 ms frame gaps.
 *   2. Fail-closed probe + Safe Stills gate:
 *      Probes CP[0x00117040] & CP[0x00c2fe30] (read-only, retrying up to 2.5 s while CP
 *      PCIe EP initializes). If CP mods are already intact, writes 0 bytes and clears.
 *      If CP reloaded stock while in Movie/Playback (sm != 2), writes 0 bytes and displays
 *      an amber OSD toast ("CP Woke: Switch Stills to Heal"), then heals automatically the
 *      instant the camera enters Stills (sm == 2, rec == 0).
 *   3. Strict pre-flight verification across ALL 9 CP modules + UIPC SenSlave node:
 *      Verifies 0x01a7eaac -> node+0x14 == 0x00bef5c3, cold cave 0x00c2ff00..3f == 0,
 *      L13 dmmwb4688 4x20B records, L5 ogsq split0/split1/11 small sites/DrvParam 31B,
 *      and every L16 cave (all-zero) & hook site (exact stock bytes). 0 bytes written if
 *      any guard fails.
 *   4. Hardware-guaranteed CP L1 I-Cache + Branch Predictor invalidation:
 *      Writes a 56-byte ARMv7 stub into unused cold RX cave 0x00c2ff00 (never executed by
 *      stock cpapp-b.bin after cold boot), swaps RW .data UIPC callback node+0x14 from
 *      0x00bef5c3 -> 0x00c2ff00 (100% D-cache coherent via DCIMVAC + PL310), triggers
 *      sen_control_cache_cp(0, 0x00117380, 64) so CP executes ICIALLUIS + BPIALLIS +
 *      increments hardware receipt *(0x00117380) + cleans it to DRAM via tail-call to
 *      0x00bef5c3, restores node+0x14 = 0x00bef5c3, and verifies receipt > prev!
 *   5. Live AP peer re-synchronization:
 *      Restores CP directly into the exact surviving AP mode across og_menu (modes 0..5),
 *      ff60p_menu (0..3), dsqmenu (0..10), and xpan_stills (0..2), clears stale CP-reload
 *      error flags, and posts a green OSD toast ("Wake-Heal: CP Restored").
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
typedef void  (*prop_notify_t)(u32 prop_id);

#ifndef WH_TYPES_FROM_POOL
struct wh_dmm_rec {
    u32 rec_addr;
    u32 site_off;
    u32 new_val;
    u8  stock[20];
};

struct wh_small_site {
    u32 addr;
    u8  len;
    u8  pad[3];
    u8  stock[4];
    u8  og[4];
};
#endif

#ifndef WH_INLINE_HOST_POOL
#include "cp_wake_heal_pool.h"
#endif

#include "ux_toast_bus.h"
#include "natv_card_bus.h"
#include "scope_dmm_yield.h"

/* ---- Magic & Constants ---- */
#define WH_VER                  1u
#define WH_CP_LO                0x00108000UL
#define WH_CP_HI                0x10000000UL
#define WH_CP_DMM_HI            0x80000000UL /* CP DMM staging pool (observed 0x36900000 on Ver. 2.01) */

#define WH_CP_OG_REG            0x00115780UL
#define WH_CP_DSQ_REG           0x001157c0UL
#define WH_CP_XPAN_REG          0x00115800UL
#define WH_CP_FF60_REG          0x00117000UL
#define WH_CP_FF60_CFG          0x00117040UL
#define WH_CP_RECEIPT_VA        0x00117380UL
/* First nonzero word of evffill_c2_v1's deployed cold cave.  0x00c2ffe0 is
 * deliberately NOT used as a signature: it is the 16-byte zero collision
 * guard shared by og_multi_cp and evffill, and must remain zero. */
#define WH_CP_EVFFILL_SIG_VA    0x00c2fe30UL
#define WH_CP_COLD_CAVE_VA      0x00c2ff00UL

#define WH_CP_UIPC_HDL_VA       0x01a7eaacUL
#define WH_CP_UIPC_FN_OFF       0x14UL
#define WH_CP_UIPC_STOCK_FN     0x00bef5c3u

#define WH_CP_IMAGER_VA         0x018aeb8cUL
#define WH_CP_CTRL_DRVPARAM     0x684UL
#define WH_CP_REC_LEN           0x170u
#define WH_CP_SPLIT0_VA         0x00d57c18UL
#define WH_CP_SPLIT1_VA         0x00d587d0UL
#define WH_CP_SPLIT_LEN         3000u

#define WH_CP_LCD_A_VA          0x001f8f4cUL
#define WH_CP_LCD_T0_VA         0x00ec4350UL
#define WH_CP_LCD_T1_VA         0x00ec43c8UL
#define WH_CP_LCD_T2_VA         0x00ec4440UL

#define WH_LM_OG_REG_OFF        0x00459f00UL
#define WH_LM_FF60_REG_OFF      0x00459f04UL
#define WH_LIBSC_MIN_RX         0x00014000UL

/* Peer leaf VAs & magics */
#define WH_PEER_OG_LEAF         0x05A43BC8UL
#define WH_PEER_OG_MAGIC_NTSC   0x4E474F4Du /* 'MOGN' */
#define WH_PEER_OG_MAGIC_PAL    0x50474F4Du /* 'MOGP' */
#define WH_PEER_OG_ERR_RELOAD   19u

#define WH_PEER_FF60_LEAF       0x05AA80B0UL
#define WH_PEER_FF60_MAGIC      0x50303646u /* 'F60P' */

#define WH_PEER_DSQ_LEAF        0x05A10C08UL
#define WH_PEER_DSQ_MAGIC       0x32515344u /* 'DSQ2' */

#define WH_PEER_XPAN_LEAF       0x05A31D60UL
#define WH_PEER_XPAN_MAGIC      0x4E415058u /* 'XPAN' */
#define WH_PEER_XPAN_ERR_RELOAD 12u

#define WH_PEER_FILM_LEAF       0x05A22440UL
#define WH_PEER_FILM_MAGIC      0x4D4C4946u /* 'FILM' */
#define WH_FILM_TOAST_CAP       0x544D4232u /* '2BMT' */

/* Error codes (0 = OK) */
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
#define WH_ERR_DRV_CHAIN        10u
#define WH_ERR_DRV_GUARD        11u
#define WH_ERR_SPLIT_GUARD      12u
#define WH_ERR_SMALL_GUARD      13u
#define WH_ERR_LZSS_CRC         14u
#define WH_ERR_L16_GUARD        15u
#define WH_ERR_ICACHE_FLUSH     16u
#define WH_ERR_VERIFY           17u
#define WH_ERR_SCRATCH_MMAP     18u
#define WH_ERR_REC_ACTIVE       19u

/* Wake detection thresholds (nanoseconds) */
#define WH_JUMP_NS              100000000ULL  /* 100 ms clock delta jump */
#define WH_FRAME_GAP_NS         1500000000ULL /* 1.5 s frame gap (fallback wake signal) */
#define WH_PROBE_INTERVAL_NS    100000000ULL  /* 100 ms between CP probe retries */
#define WH_PROBE_BUDGET_INIT    50u           /* up to 5.0 s while CP PCIe EP / UIPC / IMAGER boots */
#define WH_STILLS_BUDGET_INIT   30u           /* up to 3.0 s retry budget upon entering Stills */
#define WH_DMM_MAX_RETRIES      6u
#define WH_DMM_RETRY_NS         15000000L     /* 15 ms */

/* Toast accents (UX-03 FIX: aligned 1:1 with xpan_stills & ux_toast_bus.h) */
#define WH_ACCENT_GREEN         UX_ACCENT_TEAL /* 1u: #10C890 Teal/Green success */
#define WH_ACCENT_AMBER         UX_ACCENT_GOLD /* 0u: #F5A623 Amber/Gold pending */
#define WH_ACCENT_RED           UX_ACCENT_WARN /* 3u: #F43F5E Red/Warn error */

_Static_assert(WH_ACCENT_GREEN == 1u, "UX-03: WH_ACCENT_GREEN must equal UX_ACCENT_TEAL (1)");
_Static_assert(WH_ACCENT_AMBER == 0u, "UX-03: WH_ACCENT_AMBER must equal UX_ACCENT_GOLD (0)");
_Static_assert(WH_ACCENT_RED   == 3u, "UX-03: WH_ACCENT_RED must equal UX_ACCENT_WARN (3)");

/* Span flags in decompressed L16 stream */
#define WH_SPAN_CAVE            1u
#define WH_SPAN_LCD             2u

/* ---- Header (64 B @ block + 0x00) ---- */
struct hdr {
    u32 magic;       /* +0x00: WH_MAGIC ('WHAL' NTSC / 'WHAP' PAL) */
    u32 version;     /* +0x04: 1u */
    u64 base;        /* +0x08: appFw.so load base (patched by L37) */
    u64 data;        /* +0x10: 4 KB anonymous RW data page (patched by L37) */
    u32 tick_off;    /* +0x18: offset of wake_heal_tick (0x40u) */
    u32 is_pal;      /* +0x1c: 0=NTSC, 1=PAL */
    u32 pad[8];      /* +0x20..+0x3f */
};

/* Generic peer header layout (first 0x40 B of all L37 blocks) */
struct peer_hdr {
    u32 magic;
    u32 version;
    u64 base;
    u64 data;
    u32 f0, f1, f2, f3, f4;
    u32 pad[3]; /* pad[0] @ +0x34 = capability magic ('2BMT' for film_rolls) */
};

/* ---- Volatile Runtime Data Page (4 KB anonymous RW, first 32 words dumped by L36) ---- */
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
    /* dw[8..15] */
    volatile u32 heal_pending;
    volatile u32 probe_budget;
    volatile u32 icache_receipt;
    volatile u32 last_sm;
    volatile u32 last_og_mode;
    volatile u32 last_ff60_mode;
    volatile u32 last_dsq_mode;
    volatile u32 last_xpan_mode;
    /* dw[16..23] */
    volatile u32 last_uipc_node;
    volatile u32 last_drv_addr;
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
    u64          libmpr_base;
    u64          libsencore_base;
    /* +0x80: 64-bit monotonic/boottime/realtime anchors */
    u64          last_mono_ns;
    u64          last_boot_ns;
    u64          last_real_ns;
    u64          last_probe_ns;
    /* dw[40..47]: I-cache flush diagnostics (L36 now dumps 48 words). */
    volatile u32 icache_step;
    volatile u32 icache_trig_ok;
    volatile u32 icache_rest_ok;
    volatile u32 icache_rb_ok;
    volatile u32 icache_fn_rb;
    volatile u32 icache_before;
    volatile u32 icache_after;
    volatile u32 icache_stub_rb;
    /* dw[48..55]: callback-swap visibility and pre-restore receipt probes. */
    volatile u32 icache_swap_rb;
    volatile u32 icache_swap_rb_ok;
    volatile u32 icache_swap_receipt;
    volatile u32 icache_swap_receipt_ok;
    volatile u32 icache_pre_restore_receipt;
    volatile u32 icache_pre_restore_receipt_ok;
    volatile u32 icache_swap_slot;
    volatile u32 icache_reserved;
    /* dw[56..79]: raw-DMA callback visibility and no-cache-maintenance poke. */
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
    /* dw[80..103]: CP-side DMM copy fallback and callback restore. */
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
    volatile u32 dmm_reserved[7];
};

_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");
_Static_assert(__builtin_offsetof(struct data, libmpr_base) == 0x70u, "u64 alignment");
_Static_assert(sizeof(struct data) <= 0x200u, "data fits easily in 4 KB page");

#ifndef HOST_TEST
__attribute__((section(".rodata.0hdr"), used))
static const volatile struct hdr H = {
    WH_MAGIC, WH_VER, 0UL, 0UL, 0x40u, WH_IS_PAL,
    { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u }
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

/* ---- Static Peer Lookup Tables ---- */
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
static inline u16 rd_le16(const u8 *p) {
    return (u16)((u32)p[0] | ((u32)p[1] << 8));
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
static inline u32 decode_og_mode(u32 w) {
    if (w == 0u || w == 0x4f470001u) return 1u;
    if (w == 0x4f470000u) return 0u;
    if (w == 0x4f470002u) return 2u;
    if (w == 0x4f470003u) return 3u;
    if (w == 0x4f470004u) return 4u;
    if (w == 0x4f470005u) return 5u;
    return 1u;
}
static inline u32 lcd_family(u32 mode) {
    if (mode == 0u) return 0u;
    if (mode <= 2u) return 1u;
    return 2u;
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

/* Freestanding LZSS decoder (4 KB sliding window, len 3..18, 0 external deps) */
static int lzss_decompress(const u8 *src, u32 src_len, u8 *dst, u32 dst_cap, u32 expect_len) {
    if (expect_len > dst_cap) return 0;
    u32 sp = 0u, dp = 0u;
    while (dp < expect_len) {
        if (sp >= src_len) return 0;
        u8 flags = src[sp++];
        for (u32 bit = 0u; bit < 8u && dp < expect_len; bit++) {
            if ((flags & (1u << bit)) == 0u) {
                if (sp >= src_len) return 0;
                dst[dp++] = src[sp++];
            } else {
                if (sp + 2u > src_len) return 0;
                u32 b0 = src[sp++];
                u32 b1 = src[sp++];
                u32 dist = (b0 | ((b1 & 0x0fu) << 8)) + 1u;
                u32 len  = (b1 >> 4) + 3u;
                if (dist > dp || dp + len > expect_len) return 0;
                for (u32 k = 0u; k < len; k++) {
                    dst[dp] = dst[dp - dist];
                    dp++;
                }
            }
        }
    }
    return (dp == expect_len) ? 1 : 0;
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

__attribute__((noinline)) static void find_lib_bases(u64 *out_mpr, u64 *out_sc) {
    static const char s_maps[] __attribute__((aligned(8))) = "/proc/self/maps";
    static const char s_mpr[]  = "/libmpr.so";
    static const char s_sc[]   = "/libsencore.so";
    volatile struct data *d = DATA();
    u64 cm = __atomic_load_n(&d->libmpr_base, __ATOMIC_ACQUIRE);
    u64 cs = __atomic_load_n(&d->libsencore_base, __ATOMIC_ACQUIRE);
    if (cm && cs) { *out_mpr = cm; *out_sc = cs; return; }

    long fd = sc3(56, -100, (long)s_maps, 0);
    if (fd < 0) { *out_mpr = cm; *out_sc = cs; return; }

    u8 rbuf[512];
    char line[256];
    u32 ln = 0u;
    int over = 0;
    u64 mpr_base = cm;
    int bss_rw = mpr_base ? 1 : 0;
    u64 sc_base = cs;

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
            if (!over && ln > 20u) {
                u64 lo = 0UL, hi = 0UL, foff = 0UL;
                const char *p = line;
                if (parse_hex(p, &lo, &p) && *p == '-' && parse_hex(p + 1, &hi, &p) && *p == ' ') {
                    const char *perms = p + 1;
                    if (perms[0] && perms[1] && perms[2] && perms[3] && perms[4] == ' ') {
                        if (parse_hex(perms + 5, &foff, &p)) {
                            if (!mpr_base && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                ends_with(line, ln, s_mpr, 10u)) {
                                mpr_base = lo;
                            }
                            if (mpr_base && !bss_rw && perms[0] == 'r' && perms[1] == 'w' &&
                                lo <= mpr_base + WH_LM_OG_REG_OFF && mpr_base + WH_LM_FF60_REG_OFF + 4UL <= hi) {
                                bss_rw = 1;
                            }
                            if (!sc_base && foff == 0UL && perms[0] == 'r' && perms[2] == 'x' &&
                                lo + WH_LIBSC_MIN_RX <= hi && ends_with(line, ln, s_sc, 14u)) {
                                sc_base = lo;
                            }
                        }
                    }
                }
            }
            ln = 0u;
            over = 0;
        }
    }
    sc1(57, fd);

    if (mpr_base && bss_rw && *(const volatile u32 *)mpr_base == 0x464c457fu) {
        __atomic_store_n(&d->libmpr_base, mpr_base, __ATOMIC_RELEASE);
    } else {
        mpr_base = 0UL;
    }
    if (sc_base && *(const volatile u32 *)sc_base == 0x464c457fu) {
        __atomic_store_n(&d->libsencore_base, sc_base, __ATOMIC_RELEASE);
    } else {
        sc_base = 0UL;
    }
    *out_mpr = mpr_base;
    *out_sc  = sc_base;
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
    u64      lm_base;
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

    u64 mpr_base = 0UL, sc_base = 0UL;
    find_lib_bases(&mpr_base, &sc_base);
    io->lm_base = mpr_base;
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
    if (io->dma_map) {
        sc2(215, io->dma_map, (long)io->dma_maplen);
        io->dma_map = 0L;
    }
    if (io->fd_mem >= 0) {
        sc1(57, io->fd_mem);
        io->fd_mem = -1L;
    }
    if (io->dmm_handle) {
        io->free_(io->dmm_handle);
        io->dmm_handle = 0u;
    }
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

/* Read [addr .. addr+len) via 64B-aligned cache-clean + DMA into io->dma_buf (len <= 3968) */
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

/* Write [addr .. addr+len) via 64B-aligned RMW + DMA + mandatory L1D+L2 invalidate */
static int cp_write(struct wh_io *io, u64 addr, const u8 *in, u32 len) {
    if (len == 0u || len > 3968u) return 0;
    if (addr < WH_CP_LO || addr + len > WH_CP_DMM_HI) return 0;
    u64 lo = addr & ~63UL;
    u64 hi = (addr + len + 63UL) & ~63UL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    u32 off = (u32)(addr - lo);
    /* Always RMW partial head/tail cache lines cleanly */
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

/* Raw DMA peek: deliberately performs NO cache maintenance before the transfer. */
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

/* Raw DMA full-line RMW + word poke, with NO cache maintenance at all. */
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

/* Invalidate-only CP data-cache line (sen_control_cache_cp direction 1). */
static int cp_cache_invalidate(struct wh_io *io, u64 addr, u32 len) {
    if (len == 0u || len > 4096u) return 0;
    if (addr < WH_CP_LO || addr + len > WH_CP_HI) return 0;
    u64 lo = addr & ~63UL;
    u64 hi = (addr + len + 63UL) & ~63UL;
    u32 n  = (u32)(hi - lo);
    if (n > 4096u) return 0;
    return (io->ccache(1, lo, n) == 0) ? 1 : 0;
}

/* Read peer data block safely via its leaf_va + ptr_off */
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
    if (ph->base != H.base) return 0;
    if (ph->data < 0x10000UL) return 0;
    return (volatile u32 *)ph->data;
}

static u32 read_lm_og_raw(struct wh_io *io) {
    if (!io->lm_base) return 0u;
    return *(const volatile u32 *)(io->lm_base + WH_LM_OG_REG_OFF);
}

static void post_film_toast(const char *msg, u32 accent, u32 dur_ms) {
    if (H.base < 0x10000UL) return;
    u64 ptrs[2];
    ptrs[0] = *(const volatile u64 *)(H.base + WH_PEER_FILM_LEAF + 0xa8UL); /* avail (pinned @ +0x40) */
    ptrs[1] = *(const volatile u64 *)(H.base + WH_PEER_FILM_LEAF + 0x70UL); /* cond fallback */
    u64 fd = 0UL;
    for (u32 pi = 0u; pi < 2u; pi++) {
        u64 fn_va = ptrs[pi];
        if (fn_va < 0x10000UL) continue;
        if (fn_va >= H.base && fn_va < H.base + 0x08000000UL) continue;
        u64 film_hdr = fn_va & ~0xfffUL;
        if (film_hdr < 0x10000UL) continue;
        const volatile struct peer_hdr *fh = (const volatile struct peer_hdr *)film_hdr;
        u32 cap = *(const volatile u32 *)(film_hdr + 0x34UL); /* '2BMT' @ hdr+0x34! */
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
struct wh_io {
    int dummy;
    int dmm_yielded;
};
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
extern u32  host_read_lm_og_raw(struct wh_io *io);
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
#define read_lm_og_raw(io)             host_read_lm_og_raw(io)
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

static void wh_publish_pill(u32 accent, const char *text) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (bus) {
        (void)natv_publish_pill(bus, UX_SRC_WAKEHEAL, accent, NATV_PF_SHOW_REC, 0u, 0u, text);
    }
}

static void wh_clear_pill(void) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)H.base);
    if (bus) {
        (void)natv_clear_pill(bus, UX_SRC_WAKEHEAL);
    }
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

#ifndef HOST_TEST
static int cp_dmm_cp(struct wh_io *io, int mode, int op, u64 *ptr, u32 size) {
    return io->dmm_cp(mode, op, ptr, size);
}
#endif

static int bytes_equal(const u8 *a, const u8 *b, u32 len) {
    for (u32 i = 0u; i < len; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

/* Copy an AP-owned buffer into CP RAM using the CP DMM handler's own CPU
 * stores.  mode=1/op=1 records dst and allocates the CP buffer; op=8 copies
 * the filled buffer to dst and frees it.  Raw destination readback is only
 * diagnostic because the CP store may sit in CP D-cache until cp_read32()
 * asks CP to clean that line. */
static int cp_dmm_write_block(struct wh_io *io, u64 dst, const u8 *src,
                              u32 len, u32 restore) {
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
    if (!restore) d->dmm_alloc_rc = (u32)rc;
    else          d->dmm_rest_alloc_rc = (u32)rc;
    if (!restore) d->dmm_buf = (u32)buf;
    else          d->dmm_rest_buf = (u32)buf;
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

/* ---- L5 Split Table Helpers (exact og_menu_block.c 6-mode compact table ABI) ---- */
static int split_tbl_matches_stock(const u8 *cur_buf, const u8 *tbl) {
    const u8 *p = tbl;
    for (;;) {
        u16 rel = (u16)((u32)p[0] | ((u32)p[1] << 8));
        u8  len = p[2];
        if (!len) break;
        p += 3;
        if ((u32)rel + (u32)len > WH_CP_SPLIT_LEN) return 0;
        /* mode 0 (stock) sits at offset 0 of the 6-mode run */
        for (u32 i = 0u; i < (u32)len; i++) {
            if (cur_buf[rel + i] != p[i]) return 0;
        }
        p += 6u * (u32)len;
    }
    return 1;
}

static void split_tbl_apply_mode(u8 *buf, const u8 *tbl, u32 mode) {
    const u8 *p = tbl;
    for (;;) {
        u16 rel = (u16)((u32)p[0] | ((u32)p[1] << 8));
        u8  len = p[2];
        if (!len) break;
        p += 3;
        const u8 *src = p + mode * (u32)len;
        for (u32 i = 0u; i < (u32)len; i++) {
            buf[rel + i] = src[i];
        }
        p += 6u * (u32)len;
    }
}

/* ---- L5 DrvParam Chain Finder ----
 * 0x018aeb8c holds the control object, +0x684 holds the driver object, and
 * the driver object header is {unknown, count, ids, ?, base} at +0x18.
 * Returns:  1 = valid record VA found,
 *          -1 = transient CP boot / DMA not-ready state (NULL pointer or DMA fail),
 *           0 = hard corrupt / non-stock chain. */
static int find_drv_record(struct wh_io *io, u64 *out_rec_va) {
    u32 ctrl = 0u;
    if (!cp_read32(io, WH_CP_IMAGER_VA, &ctrl)) return -1;
    if (ctrl == 0u) return -1;
    if (bad_cp_ptr(ctrl)) return 0;
    u32 obj = 0u;
    if (!cp_read32(io, (u64)ctrl + WH_CP_CTRL_DRVPARAM, &obj)) return -1;
    if (obj == 0u) return -1;
    if (bad_cp_ptr(obj)) return 0;
    u8 hdr_b[0x18];
    if (!cp_read(io, (u64)obj, 0x18u, hdr_b)) return -1;
    u32 count = rd_le32(hdr_b + 4);
    u32 ids   = rd_le32(hdr_b + 8);
    u32 base  = rd_le32(hdr_b + 0x10);
    if (count == 0u || ids == 0u || base == 0u) return -1;
    if (count > 64u || bad_cp_ptr(ids) || bad_cp_ptr(base)) return 0;

    u8 id_buf[256];
    if (!cp_read(io, (u64)ids, count * 4u, id_buf)) return -1;
    u32 idx = 0xffu;
    for (u32 i = 0u; i < count; i++) {
        if (rd_le32(id_buf + i * 4u) == WH_DRV_MODE_ID) { idx = i; break; }
    }
    if (idx == 0xffu) return 0;
    u64 rec_va = (u64)base + (u64)idx * (u64)WH_CP_REC_LEN;
    if (rec_va < WH_CP_LO || rec_va + WH_CP_REC_LEN > WH_CP_HI) return 0;
    *out_rec_va = rec_va;
    return 1;
}

/* ---- Core Fail-Closed CP Wake-Heal Execution ---- */
__attribute__((noinline)) static u32 do_wake_heal_inner(struct wh_io *io, u32 sm) {
    volatile struct data *d = DATA();
    u8 *scratch = 0;
    u32 err = WH_ERR_OK;
    u64 t0_ns = read_clock_ns(1u);

    /* 1. Read-Only CP Probe: check W15_ADDR_CFG (0x00117040) & evffill cave sig (0x00c2fe30) */
    u32 cfg_word = 0u, sig_word = 0u;
    if (!cp_read32(io, WH_CP_FF60_CFG, &cfg_word) || !cp_read32(io, WH_CP_EVFFILL_SIG_VA, &sig_word)) {
        d->probe_dma_retry++;
        return WH_ERR_DMA_RD;
    }

    if (cfg_word != 0u || sig_word != 0u) {
        /* CP mods are STILL intact in RAM — false-alarm clock jump, 0 bytes written! */
        d->probe_intact_cnt++;
        d->probe_budget = 0u;
        d->heal_pending = 0u;
        d->toast_pending_sent = 0u;
        wh_clear_pill();
        return WH_ERR_OK;
    }

    /* CP definitively cold-reloaded stock cpapp-b.bin! */
    d->heal_pending = 1u;

    /* 2. Safe Stills Gate (Ver. 2.01 hardware wall: wake_heal_tick runs inside OSD draw thread
     *    xpan_hook_draw_fb — cannot suspend ModelLock/run Movie teardown IPC — AND patches L16
     *    CP .text hooks + UIPC I-cache flush, strictly requiring quiescent Stills sm == 2!). */
    if (sm != 2u) {
        if (!d->toast_pending_sent) {
            d->toast_pending_sent = 1u;
            wh_post_toast("WAKE-HEAL * FLIP STILLS 1S", UX_PRIO_WARN, WH_ACCENT_AMBER, 3000u);
        }
        wh_publish_pill(NATV_ACCENT_GOLD, "WAKE * FLIP STILLS");
        /* Keep heal_pending=1, drop probe_budget=0 so 0 DMA runs while waiting for sm == 2 */
        d->probe_budget = 0u;
        return WH_ERR_OK;
    }

    if (read_rec_status() != 0u) {
        return WH_ERR_REC_ACTIVE;
    }
    wh_publish_pill(NATV_ACCENT_CYAN, "WAKE-HEAL * HEALING");

    /* 3. Allocate 20 KB temporary scratch:
     *    [0..16383]: decompressed L16 stream (<= 16 KB)
     *    [16384..19999]: 3000B split buffer + 616B temp compare buffer */
    scratch = alloc_scratch(20480UL);
    if (!scratch) { err = WH_ERR_SCRATCH_MMAP; goto fail; }
    u8 *l16_stream = scratch;
    u8 *tmp_buf    = scratch + 16384u;

    /* 3A. Verify LZSS payload integrity BEFORE touching CP */
    if (!lzss_decompress(WH_L16_LZSS, WH_L16_LZSS_LEN, l16_stream, 16384u, WH_L16_RAW_LEN) ||
        calc_crc32(l16_stream, WH_L16_RAW_LEN) != WH_L16_RAW_CRC) {
        err = WH_ERR_LZSS_CRC;
        goto fail;
    }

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
    if (!cp_read(io, WH_CP_COLD_CAVE_VA, 64u, tmp_buf)) {
        err = WH_ERR_DMA_RD;
        goto retry_or_fail;
    }
    for (u32 i = 0u; i < 64u; i++) {
        if (tmp_buf[i] != 0u) {
            d->last_guard_addr = (u32)WH_CP_COLD_CAVE_VA + i;
            err = WH_ERR_COLD_CAVE;
            goto fail;
        }
    }

    /* 3D. Verify L13 dmmwb4688: all 4x20B stock records must match bit-for-bit */
    for (u32 i = 0u; i < 4u; i++) {
        if (!cp_read(io, (u64)WH_DMM_RECS[i].rec_addr, 20u, tmp_buf)) {
            err = WH_ERR_DMA_RD;
            goto retry_or_fail;
        }
        for (u32 j = 0u; j < 20u; j++) {
            if (tmp_buf[j] != WH_DMM_RECS[i].stock[j]) {
                d->last_guard_addr = WH_DMM_RECS[i].rec_addr + j;
                err = WH_ERR_DMM_GUARD;
                goto fail;
            }
        }
    }

    /* 3E. Verify L5 DrvParam chain + all 31 stock bytes */
    u64 drv_va = 0UL;
    int drv_rc = find_drv_record(io, &drv_va);
    if (drv_rc <= 0) {
        d->last_guard_addr = (u32)WH_CP_IMAGER_VA;
        err = WH_ERR_DRV_CHAIN;
        if (drv_rc < 0) goto retry_or_fail;
        goto fail;
    }
    d->last_drv_addr = (u32)drv_va;
    if (!cp_read(io, drv_va, WH_CP_REC_LEN, tmp_buf)) {
        err = WH_ERR_DMA_RD;
        goto retry_or_fail;
    }
    for (u32 i = 0u; i < 31u; i++) {
        if (tmp_buf[WH_DRV_OFFS[i]] != WH_DRV_STOCK[i]) {
            d->last_guard_addr = (u32)drv_va + (u32)WH_DRV_OFFS[i];
            err = WH_ERR_DRV_GUARD;
            goto fail;
        }
    }

    /* 3F. Verify L5 split0 & split1 match stock Mode 0 */
    if (!cp_read(io, WH_CP_SPLIT0_VA, WH_CP_SPLIT_LEN, tmp_buf)) {
        err = WH_ERR_DMA_RD;
        goto retry_or_fail;
    }
    if (!split_tbl_matches_stock(tmp_buf, WH_SPLIT0_TBL)) {
        d->last_guard_addr = (u32)WH_CP_SPLIT0_VA;
        err = WH_ERR_SPLIT_GUARD;
        goto fail;
    }
    if (!cp_read(io, WH_CP_SPLIT1_VA, WH_CP_SPLIT_LEN, tmp_buf)) {
        err = WH_ERR_DMA_RD;
        goto retry_or_fail;
    }
    if (!split_tbl_matches_stock(tmp_buf, WH_SPLIT1_TBL)) {
        d->last_guard_addr = (u32)WH_CP_SPLIT1_VA;
        err = WH_ERR_SPLIT_GUARD;
        goto fail;
    }

    /* 3G. Verify L5 11 small sites match stock */
    for (u32 i = 0u; i < WH_NSMALL; i++) {
        u32 slen = WH_SMALL[i].len;
        if (!cp_read(io, (u64)WH_SMALL[i].addr, slen, tmp_buf)) {
            err = WH_ERR_DMA_RD;
            goto retry_or_fail;
        }
        for (u32 j = 0u; j < slen; j++) {
            if (tmp_buf[j] != WH_SMALL[i].stock[j]) {
                d->last_guard_addr = WH_SMALL[i].addr + j;
                err = WH_ERR_SMALL_GUARD;
                goto fail;
            }
        }
    }

    /* 3H. Verify EVERY SINGLE L16 CP span (all caves == 0, all hooks/data == exact stock!) */
    {
        u32 pos = 0u;
        while (pos < WH_L16_RAW_LEN) {
            if (pos + 8u > WH_L16_RAW_LEN) { err = WH_ERR_LZSS_CRC; goto fail; }
            u32 s_addr  = rd_le32(l16_stream + pos);
            u32 s_len   = (u32)rd_le16(l16_stream + pos + 4u);
            u32 s_flags = (u32)rd_le16(l16_stream + pos + 6u);
            pos += 8u;
            u32 is_cave = s_flags & WH_SPAN_CAVE;
            u32 need    = is_cave ? s_len : (s_len * 2u);
            if (s_len == 0u || s_len > 2048u || pos + need > WH_L16_RAW_LEN) {
                err = WH_ERR_LZSS_CRC;
                goto fail;
            }
            const u8 *old_b = is_cave ? 0 : (l16_stream + pos + s_len);
            if (!cp_read(io, (u64)s_addr, s_len, tmp_buf)) {
                err = WH_ERR_DMA_RD;
                goto retry_or_fail;
            }
            if (is_cave) {
                for (u32 k = 0u; k < s_len; k++) {
                    if (tmp_buf[k] != 0u) {
                        d->last_guard_addr = s_addr + k;
                        err = WH_ERR_L16_GUARD;
                        goto fail;
                    }
                }
            } else {
                for (u32 k = 0u; k < s_len; k++) {
                    if (tmp_buf[k] != old_b[k]) {
                        d->last_guard_addr = s_addr + k;
                        err = WH_ERR_L16_GUARD;
                        goto fail;
                    }
                }
            }
            pos += need;
        }
    }

    /* ============================================================================
     * ALL PRE-FLIGHT GUARDS PASSED 100%! BEGIN ORDERED VOLATILE CP RESTORE!
     * ============================================================================ */

    /* Determine surviving AP modes across all peers */
    u32 og_mode = decode_og_mode(read_lm_og_raw(io));
    u32 ff60_mode = 0u;
    volatile u32 *ff60_dw = resolve_peer_data(WH_PEER_FF60_LEAF, 0xa8UL, WH_PEER_FF60_MAGIC, WH_PEER_FF60_MAGIC);
    if (ff60_dw) {
        u32 m = ff60_dw[9]; /* cur_mode @ data + 0x24 */
        if (m < 4u) ff60_mode = m;
    }
    u32 dsq_mode = 0u;
    volatile u32 *dsq_dw = resolve_peer_data(WH_PEER_DSQ_LEAF, 0xa8UL, WH_PEER_DSQ_MAGIC, WH_PEER_DSQ_MAGIC);
    if (dsq_dw) {
        u32 m = dsq_dw[15]; /* cached_state @ data + 0x3c */
        if (m < 11u) dsq_mode = m;
    }
    u32 xpan_mode = 0u;
    volatile u32 *xpan_dw = resolve_peer_data(WH_PEER_XPAN_LEAF, 0xa8UL, WH_PEER_XPAN_MAGIC, WH_PEER_XPAN_MAGIC);
    if (xpan_dw) {
        u32 m = xpan_dw[15]; /* mode @ data + 0x3c */
        if (m < 3u) xpan_mode = m;
    }

    /* 4A. Apply L13 dmmwb4688 (4 words in 4 DMM records) */
    for (u32 i = 0u; i < 4u; i++) {
        u64 wa = (u64)WH_DMM_RECS[i].rec_addr + (u64)WH_DMM_RECS[i].site_off;
        if (!cp_write32(io, wa, WH_DMM_RECS[i].new_val)) {
            err = WH_ERR_DMA_WR;
            goto fail;
        }
    }

    /* 4B. Apply L5 ogsq/ogsq880 directly into surviving og_mode (0=Stock, 1..5=OG) */
    if (og_mode != 0u) {
        if (!cp_read(io, WH_CP_SPLIT0_VA, WH_CP_SPLIT_LEN, tmp_buf)) { err = WH_ERR_DMA_RD; goto fail; }
        split_tbl_apply_mode(tmp_buf, WH_SPLIT0_TBL, og_mode);
        if (!cp_write(io, WH_CP_SPLIT0_VA, tmp_buf, WH_CP_SPLIT_LEN)) { err = WH_ERR_DMA_WR; goto fail; }

        if (!cp_read(io, WH_CP_SPLIT1_VA, WH_CP_SPLIT_LEN, tmp_buf)) { err = WH_ERR_DMA_RD; goto fail; }
        split_tbl_apply_mode(tmp_buf, WH_SPLIT1_TBL, og_mode);
        if (!cp_write(io, WH_CP_SPLIT1_VA, tmp_buf, WH_CP_SPLIT_LEN)) { err = WH_ERR_DMA_WR; goto fail; }

        for (u32 i = 0u; i < WH_NSMALL; i++) {
            if (!cp_write(io, (u64)WH_SMALL[i].addr, WH_SMALL[i].og, WH_SMALL[i].len)) {
                err = WH_ERR_DMA_WR;
                goto fail;
            }
        }

        if (!cp_read(io, drv_va, WH_CP_REC_LEN, tmp_buf)) { err = WH_ERR_DMA_RD; goto fail; }
        for (u32 i = 0u; i < 31u; i++) tmp_buf[WH_DRV_OFFS[i]] = WH_DRV_OG[i];
        if (!cp_write(io, drv_va, tmp_buf, WH_CP_REC_LEN)) { err = WH_ERR_DMA_WR; goto fail; }
    }

    /* 4C. Apply L16 Pass 1 (CAVES & DATA FIRST — zero live branch hooks yet!)
     *     then L16 Pass 2 (TEXT BRANCH HOOKS SECOND — skipping LCD sites handled mode-exact in 4D!) */
    u32 spans_wrote = 0u;
    for (u32 pass = 0u; pass < 2u; pass++) {
        u32 want_cave = (pass == 0u) ? 1u : 0u;
        u32 pos = 0u;
        while (pos < WH_L16_RAW_LEN) {
            u32 s_addr  = rd_le32(l16_stream + pos);
            u32 s_len   = (u32)rd_le16(l16_stream + pos + 4u);
            u32 s_flags = (u32)rd_le16(l16_stream + pos + 6u);
            pos += 8u;
            u32 is_cave = s_flags & WH_SPAN_CAVE;
            u32 is_lcd  = s_flags & WH_SPAN_LCD;
            u32 need    = is_cave ? s_len : (s_len * 2u);
            const u8 *new_b = l16_stream + pos;
            if (is_cave == want_cave && !is_lcd) {
                if (!cp_write(io, (u64)s_addr, new_b, s_len)) {
                    err = WH_ERR_DMA_WR;
                    goto fail;
                }
                spans_wrote++;
            }
            pos += need;
        }
    }
    d->l16_spans_wrote = spans_wrote;

    /* 4D. Write mode-exact lcdfill_c2_v2 tables matching lcd_family(og_mode) */
    {
        u32 fam = lcd_family(og_mode);
        u32 wa = (fam == 1u) ? 0u : 3u;
        u8 tpair[8];
        if (fam == 1u) {
            wr_le32(tpair + 0, 0x00000000u);
            wr_le32(tpair + 4, 0x01e00280u); /* 3:2 OG: (0, 0, 640, 480) */
        } else if (fam == 0u) {
            wr_le32(tpair + 0, 0x00260000u);
            wr_le32(tpair + 4, 0x01940280u); /* 16:9 Stock: (0, 38, 640, 404) */
        } else {
            wr_le32(tpair + 0, 0x005a0000u);
            wr_le32(tpair + 4, 0x012c0280u); /* 2.4:1 Scope: (0, 90, 640, 300) */
        }
        if (fam != 0u) {
            if (!cp_write32(io, WH_CP_LCD_A_VA, wa) ||
                !cp_write(io, WH_CP_LCD_T0_VA, tpair, 8u) ||
                !cp_write(io, WH_CP_LCD_T1_VA, tpair, 8u) ||
                !cp_write(io, WH_CP_LCD_T2_VA, tpair, 8u)) {
                err = WH_ERR_DMA_WR;
                goto fail;
            }
        }
    }

    /* 4E. Hardware-Guaranteed CP L1 I-Cache + Branch Predictor Flush (ICIALLUIS + BPIALLIS)
     *     via unused cold RX cave 0x00c2ff00 + RW .data UIPC callback swap (node+0x14)! */
    {
        u8 stub_bytes[56];
        for (u32 i = 0u; i < 14u; i++) wr_le32(stub_bytes + i * 4u, WH_ICACHE_STUB[i]);
        d->icache_step = 1u;
        if (!cp_write(io, WH_CP_COLD_CAVE_VA, stub_bytes, 56u)) {
            err = WH_ERR_ICACHE_FLUSH;
            goto fail;
        }
        d->icache_step = 2u;
        {
            u8 stub_rb[56];
            u32 stub_ok = 1u;
            if (!cp_read(io, WH_CP_COLD_CAVE_VA, 56u, stub_rb)) {
                stub_ok = 0u;
            } else {
                for (u32 i = 0u; i < 56u; i++) {
                    if (stub_rb[i] != stub_bytes[i]) { stub_ok = 0u; break; }
                }
            }
            d->icache_stub_rb = stub_ok;
            if (!stub_ok) {
                err = WH_ERR_ICACHE_FLUSH;
                goto fail;
            }
        }
        u32 r_before = 0u;
        d->icache_step = 3u;
        if (!cp_read32(io, WH_CP_RECEIPT_VA, &r_before)) {
            err = WH_ERR_ICACHE_FLUSH;
            goto fail;
        }
        d->icache_before = r_before;
        /* Swap RW .data pointer node+0x14 -> 0x00c2ff00 (ARM mode, bit0=0) */
        u64 fn_slot = (u64)uipc_node + WH_CP_UIPC_FN_OFF;
        d->icache_step = 4u;
        if (!cp_write32(io, fn_slot, (u32)WH_CP_COLD_CAVE_VA)) {
            err = WH_ERR_ICACHE_FLUSH;
            goto fail;
        }
        /* Raw peek immediately after cp_write32() performs no cache maintenance.
         * Comparing it with cp_read32() separates a rejected/rolled-back DMA write
         * from a stale CP cache line being cleaned back over DRAM. */
        d->icache_step = 5u;
        {
            u32 raw0 = 0u;
            int raw0_ok = cp_peek_raw32(io, fn_slot, &raw0);
            d->raw_after_write_ok = (u32)(raw0_ok != 0);
            d->raw_after_write = raw0;

            u32 swap_rb = 0u;
            int swap_rb_ok = cp_read32(io, fn_slot, &swap_rb);
            d->icache_swap_rb_ok = (u32)(swap_rb_ok != 0);
            d->icache_swap_rb = swap_rb;
            d->icache_swap_slot = (u32)fn_slot;

            u32 raw1 = 0u;
            int raw1_ok = cp_peek_raw32(io, fn_slot, &raw1);
            d->raw_after_read_ok = (u32)(raw1_ok != 0);
            d->raw_after_read = raw1;

            u32 swap_receipt = 0u;
            int swap_receipt_ok = cp_read32(io, WH_CP_RECEIPT_VA, &swap_receipt);
            d->icache_swap_receipt_ok = (u32)(swap_receipt_ok != 0);
            d->icache_swap_receipt = swap_receipt;
        }
        /* Trigger UIPC 0x928a0770 clean on receipt line -> CP executes ICIALLUIS + BPIALLIS
         * + increments *(0x00117380) + tail-calls 0x00bef5c3 (which cleans 0x00117380 to DRAM!) */
        d->icache_step = 6u;
        int trig_ok = cp_trigger_cache_clean(io, WH_CP_RECEIPT_VA, 64u);
        d->icache_trig_ok = (u32)(trig_ok != 0);
        {
            u32 after_trig = 0u;
            int after_trig_ok = cp_peek_raw32(io, fn_slot, &after_trig);
            d->raw_after_trigger_rb_ok = (u32)(after_trig_ok != 0);
            d->raw_after_trigger_rb = after_trig;
        }
        u32 pre_restore = 0u;
        int pre_restore_ok = cp_read32(io, WH_CP_RECEIPT_VA, &pre_restore);
        d->icache_pre_restore_receipt_ok = (u32)(pre_restore_ok != 0);
        d->icache_pre_restore_receipt = pre_restore;

        /* If the normal cached write did not make the cave visible, try a raw
         * 64-byte DMA RMW with NO cache clean, then invalidate only the CP line.
         * The receipt remains the sole success criterion. */
        int first_success = (pre_restore_ok && pre_restore > r_before) ? 1 : 0;
        int rawpoke_used = 0;
        int rawpoke_success = 0;
        if (trig_ok && !first_success) {
            rawpoke_used = 1;
            d->rawpoke_used = 1u;
            int rp_ok = cp_poke_raw32(io, fn_slot, (u32)WH_CP_COLD_CAVE_VA);
            d->rawpoke_write_ok = (u32)(rp_ok != 0);
            u32 rp_rb = 0u;
            int rp_rb_ok = cp_peek_raw32(io, fn_slot, &rp_rb);
            d->rawpoke_rb_ok = (u32)(rp_rb_ok != 0);
            d->rawpoke_rb = rp_rb;
            int rp_inv_ok = cp_cache_invalidate(io, fn_slot, 4u);
            d->rawpoke_inv_ok = (u32)(rp_inv_ok != 0);
            u32 rp_inv_rb = 0u;
            int rp_inv_rb_ok = cp_peek_raw32(io, fn_slot, &rp_inv_rb);
            d->rawpoke_after_inv_rb_ok = (u32)(rp_inv_rb_ok != 0);
            d->rawpoke_after_inv_rb = rp_inv_rb;
            int rp_trig_ok = cp_trigger_cache_clean(io, WH_CP_RECEIPT_VA, 64u);
            d->rawpoke_trigger_ok = (u32)(rp_trig_ok != 0);
            u32 rp_receipt = 0u;
            int rp_receipt_ok = cp_read32(io, WH_CP_RECEIPT_VA, &rp_receipt);
            d->rawpoke_receipt_ok = (u32)(rp_receipt_ok != 0);
            d->rawpoke_receipt = rp_receipt;
            rawpoke_success = (rp_ok && rp_rb_ok && rp_rb == (u32)WH_CP_COLD_CAVE_VA &&
                               rp_inv_ok && rp_inv_rb_ok && rp_inv_rb == (u32)WH_CP_COLD_CAVE_VA &&
                               rp_trig_ok && rp_receipt_ok && rp_receipt > r_before) ? 1 : 0;
            d->rawpoke_success = (u32)(rawpoke_success != 0);

            /* The raw poke path is restored immediately.  If it did not make
             * the callback visible, the DMM copy fallback below starts from
             * the stock pointer again. */
            d->icache_step = 7u;
            int rp_rest_ok = cp_poke_raw32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
            d->raw_restore_write_ok = (u32)(rp_rest_ok != 0);
            u32 restore_rb = 0u;
            int restore_rb_ok = cp_peek_raw32(io, fn_slot, &restore_rb);
            d->raw_restore_rb_ok = (u32)(restore_rb_ok != 0);
            d->raw_restore_rb = restore_rb;
            int restore_inv_ok = cp_cache_invalidate(io, fn_slot, 4u);
            d->raw_restore_inv_ok = (u32)(restore_inv_ok != 0);
            u32 final_rb = 0u;
            int final_rb_ok = cp_peek_raw32(io, fn_slot, &final_rb);
            d->raw_final_rb_ok = (u32)(final_rb_ok != 0);
            d->raw_final_rb = final_rb;
            rp_rest_ok = (rp_rest_ok && restore_rb_ok && restore_rb == WH_CP_UIPC_STOCK_FN &&
                          restore_inv_ok && final_rb_ok && final_rb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
            if (!rp_rest_ok) {
                int wr_ok = cp_write32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
                final_rb = 0u;
                final_rb_ok = cp_peek_raw32(io, fn_slot, &final_rb);
                d->raw_final_rb_ok = (u32)(final_rb_ok != 0);
                d->raw_final_rb = final_rb;
                rp_rest_ok = (wr_ok && final_rb_ok && final_rb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
            }
            d->icache_rest_ok = (u32)(rp_rest_ok != 0);
        }

        /* If both the cached write and raw DMA poke failed, use the CP DMM
         * copy service.  It writes the 16-byte node window with CP CPU stores,
         * which bypasses the AP-DMA rejection on the runtime-allocated node. */
        int dmm_success = 0;
        int dmm_commit_tried = 0;
        if (!first_success && !rawpoke_success) {
            u8 node_orig[16];
            u8 node_patch[16];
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
                    d->dmm_final_rb_ok = (u32)(dfrb_ok != 0);
                    d->dmm_final_rb = dfrb;
                    int stock_ok = (drest && dfrb_ok && dfrb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
                    if (!stock_ok) {
                        int nw = cp_write32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
                        u32 nrb = 0u;
                        int nrb_ok = cp_read32(io, fn_slot, &nrb);
                        d->dmm_final_rb_ok = (u32)(nrb_ok != 0);
                        d->dmm_final_rb = nrb;
                        stock_ok = (nw && nrb_ok && nrb == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
                    }
                    d->icache_rest_ok = (u32)((drest && stock_ok) != 0);
                }
            }
        }

        /* The normal cached path still needs its immediate restore (unless rawpoke or DMM already restored). */
        if (!rawpoke_used && !dmm_commit_tried) {
            d->icache_step = 7u;
            int rest_ok = cp_write32(io, fn_slot, WH_CP_UIPC_STOCK_FN);
            u32 final_rb = 0u;
            int final_rb_ok = cp_peek_raw32(io, fn_slot, &final_rb);
            d->raw_final_rb_ok = (u32)(final_rb_ok != 0);
            d->raw_final_rb = final_rb;
            if (final_rb_ok && final_rb != WH_CP_UIPC_STOCK_FN) rest_ok = 0;
            d->icache_rest_ok = (u32)(rest_ok != 0);
        }
        u32 fn_rb = 0u;
        d->icache_step = 8u;
        int rb_ok = cp_read32(io, fn_slot, &fn_rb);
        d->icache_rb_ok = (u32)(rb_ok != 0);
        d->icache_fn_rb = fn_rb;
        u32 r_after = 0u;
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

    /* 4F. Re-sync ALL 4 live AP peer mode registers back into CP RAM */
    {
        u32 og_reg   = 0x4f470000u | og_mode;
        u32 ff60_reg = 0x46460000u | ff60_mode;
        u32 dsq_reg  = WH_DSQ_WORDS[dsq_mode];
        u32 xpan_reg = WH_XPAN_WORDS[xpan_mode];

        if (!cp_write32(io, WH_CP_OG_REG,   og_reg)   ||
            !cp_write32(io, WH_CP_FF60_REG, ff60_reg) ||
            !cp_write32(io, WH_CP_DSQ_REG,  dsq_reg)  ||
            !cp_write32(io, WH_CP_XPAN_REG, xpan_reg)) {
            err = WH_ERR_DMA_WR;
            goto fail;
        }

        /* 4G. Final readback verification of CP signatures & live registers */
        u32 v_cfg = 0u, v_sig = 0u, v_og = 0u, v_ff = 0u;
        if (!cp_read32(io, WH_CP_FF60_CFG,  &v_cfg) || v_cfg == 0u ||
            !cp_read32(io, WH_CP_EVFFILL_SIG_VA, &v_sig) || v_sig == 0u ||
            !cp_read32(io, WH_CP_OG_REG,    &v_og)  || v_og  != og_reg ||
            !cp_read32(io, WH_CP_FF60_REG,  &v_ff)  || v_ff  != ff60_reg) {
            err = WH_ERR_VERIFY;
            goto fail;
        }

        /* Clear any stale CP-reloaded error flags on og_menu & xpan_stills peers */
        volatile u32 *og_dw = resolve_peer_data(WH_PEER_OG_LEAF, 0xa8UL, WH_PEER_OG_MAGIC_NTSC, WH_PEER_OG_MAGIC_PAL);
        if (og_dw && og_dw[6] == WH_PEER_OG_ERR_RELOAD) {
            og_dw[6]  = 0u;
            og_dw[14] = og_reg;
        }
        if (xpan_dw && xpan_dw[6] == WH_PEER_XPAN_ERR_RELOAD) {
            xpan_dw[6]  = 0u;
            xpan_dw[14] = xpan_reg;
        }
    }

    /* Success! Update telemetry & post green OSD toast! */
    d->last_og_mode   = og_mode;
    d->last_ff60_mode = ff60_mode;
    d->last_dsq_mode  = dsq_mode;
    d->last_xpan_mode = xpan_mode;
    d->last_err       = WH_ERR_OK;
    d->heal_pending   = 0u;
    d->probe_budget   = 0u;
    d->toast_pending_sent = 0u;
    d->heal_ok_cnt++;
    {
        u64 t1_ns = read_clock_ns(1u);
        d->last_heal_ms = (t1_ns >= t0_ns) ? (u32)((t1_ns - t0_ns) / 1000000ULL) : 0u;
    }
    free_scratch(scratch, 20480UL);
    wh_clear_pill();
    wh_post_toast("WAKE-HEAL * CP RESTORED (OK)", UX_PRIO_ACTION, WH_ACCENT_GREEN, 2000u);
    return WH_ERR_OK;

retry_or_fail:
    if (d->probe_budget > 0u) {
        if (scratch) free_scratch(scratch, 20480UL);
        d->last_err = err;
        d->probe_dma_retry++;
        return err;
    }

fail:
    if (scratch) free_scratch(scratch, 20480UL);
    d->last_err = err;
    d->heal_fail_cnt++;
    d->heal_pending = 0u;
    d->probe_budget = 0u;
    d->toast_pending_sent = 0u;
    wh_clear_pill();
    wh_post_toast("WAKE-HEAL * SKIPPED (RE-APPLY USB)", UX_PRIO_WARN, WH_ACCENT_RED, 3000u);
    return err;
}

/* ---- Pinned Entrypoint @ pb_block + 0x40 (.text.1tick) ----
 * Invoked once per OSD/LiveView frame by xpan_stills_c2_v1's xpan_hook_draw_fb(sm).
 * Normal awake fast path: 3 clock reads + integer compares (~60 ns), ZERO DMA, ZERO allocs! */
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

    /* 1. Read Linux clocks (CLOCK_REALTIME=0, CLOCK_MONOTONIC=1, CLOCK_BOOTTIME=7) */
    u64 real_ns = read_clock_ns(0u);
    u64 mono_ns = read_clock_ns(1u);
    u64 boot_ns = read_clock_ns(7u);

    if (!d->armed) {
        d->last_mono_ns  = mono_ns;
        d->last_boot_ns  = boot_ns;
        d->last_real_ns  = real_ns;
        d->last_probe_ns = mono_ns;
        d->armed = 1u;
        return 0u;
    }

    /* 2. Detect Suspend-to-RAM / Power-Switch OFF->ON via 4 independent zero-DMA signals */
    u32 trig = 0u;
    if (mono_ns < d->last_mono_ns) {
        /* Signal 1: Sony utimer reset CLOCK_MONOTONIC backward on resume */
        trig |= 1u;
    } else {
        u64 d_mono = mono_ns - d->last_mono_ns;
        if (boot_ns < d->last_boot_ns) {
            trig |= 2u;
        } else {
            u64 d_boot = boot_ns - d->last_boot_ns;
            if (d_boot > d_mono + WH_JUMP_NS) trig |= 2u; /* Signal 2: BOOTTIME advanced over MONO */
        }
        if (real_ns < d->last_real_ns) {
            trig |= 4u;
        } else {
            u64 d_real = real_ns - d->last_real_ns;
            if (d_real > d_mono + WH_JUMP_NS) trig |= 4u; /* Signal 3: REALTIME advanced over MONO */
            if (d_real >= WH_FRAME_GAP_NS)    trig |= 8u; /* Signal 4: >= 1.5 s frame gap */
        }
        if (d_mono >= WH_FRAME_GAP_NS) trig |= 8u; /* Signal 4b: monotonic frame gap (even if RTC stepped back) */
    }

    if (d->force_probe) {
        d->force_probe = 0u;
        trig |= 16u;
    }

    d->last_mono_ns = mono_ns;
    d->last_boot_ns = boot_ns;
    d->last_real_ns = real_ns;

    if (trig != 0u) {
        d->wake_triggers++;
        d->trig_mask = trig;
        d->probe_budget = WH_PROBE_BUDGET_INIT;
        d->last_probe_ns = 0ULL; /* probe immediately on first eligible frame */
    }

    /* 3. Fast exit when idle (99.99% of frames while awake!) */
    int want_heal_now = (d->heal_pending != 0u && sm == 2u);
    if (want_heal_now && d->probe_budget == 0u) {
        /* Fresh retry budget when entering Stills after a Movie-mode wake */
        d->probe_budget  = WH_STILLS_BUDGET_INIT;
        d->last_probe_ns = 0ULL;
    }
    if (!want_heal_now && d->probe_budget == 0u) {
        return 0u;
    }

    /* 4. Rate-limit probe retries to once per 100 ms while CP PCIe EP / DMM initializes */
    if (d->last_probe_ns != 0ULL &&
        mono_ns >= d->last_probe_ns && (mono_ns - d->last_probe_ns) < WH_PROBE_INTERVAL_NS) {
        return 0u;
    }

    /* Never touch CP while recording */
    if (read_rec_status() != 0u) return 0u;

    /* Non-blocking lock so nested calls never re-enter */
    if (__atomic_exchange_n(&d->busy, 1u, __ATOMIC_ACQ_REL) != 0u) return 0u;

    d->last_probe_ns = mono_ns;
    d->probe_attempts++;
    if (d->probe_budget > 0u) d->probe_budget--;

    struct wh_io io;
    u32 oerr = wh_open_io(&io, want_heal_now ? WH_DMM_MAX_RETRIES : 1u);
    u32 res = 0u;
    if (oerr == WH_ERR_OK) {
        u32 herr = do_wake_heal_inner(&io, sm);
        wh_close_io(&io);
        res = (herr == WH_ERR_OK && d->heal_pending == 0u) ? 1u : 0u;
    } else {
        /* DMM/PCIe EP might still be coming up right after resume; retry while probe_budget > 0 */
        d->probe_dma_retry++;
        if (d->probe_budget == 0u && want_heal_now) {
            d->last_err = oerr;
            d->heal_fail_cnt++;
            d->heal_pending = 0u;
            wh_clear_pill();
        }
    }

    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    return res;
}
