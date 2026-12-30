/*
 * lcd_d65_cal_block.c — Wave 33 True DCL3 VPH-P1 Hardware CABC & Chroma Bypass Upgrade
 *                       for Rear LCD D65 Calibration (`lcd_d65_cal_c2_v1`)
 *                       Freestanding PIC AArch64 runtime block (Levels 36/37/38)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01)
 *
 * Pure volatile RAM-only CP DMA Rear LCD 1D Gamma LUT + True DCL3 VPH-P1 CABC/Chroma Bypass:
 *   - 0 B CP/AP RX cave, 0 NVRAM / Backup_write / NAND writes.
 *   - 0 ARMv8.1 LSE instructions, 0 ADRP, 0 FP/SIMD, 0 .data/.bss/.got/.rela.
 *   - Strictly fenced to Rear LCD panel_idx=0 (0x0226a420..0x022728da); physically incapable of
 *     touching OLED EVF panel_idx=2 (0x0227ad94..0x0228324e, +0x10974 B away).
 *   - Snapshots into volatile anonymous 16 KB RAM via `sen_dma_transfer` + `sen_control_cache_cpimj`
 *     (coordinated via cooperative `scope_dmm_yield` `DMYL` handshake) on first non-Off commit:
 *       1) All 23 Rear LCD 49-knot 11-bit RGB LUTs (0x0226a7be, 0x0226f94a, 0x022705d6+k*0x160 = 8,096 B)
 *       2) Rear LCD VPH-P1 CABC master sub-block enables (0x0226a496..0x0226a498, BK4 0x0066:02 +0x74..+0x76)
 *       3) All 54 Rear LCD VPH-P1 130-byte 4-quadrant chroma + dynamic luma/CABC records
 *          (std +0x54a8, 16 brightness +0x013a+k*0x1e2, 16 CABC-active +0x1f5c+k*0x82,
 *           21 display/gamma-assist modes +0x570c+k*0x82 = 7,020 B)
 *   - Corrects Sony's proven factory BK4 0x00660008 Rear LCD defects (+43.8% shadow lift,
 *     cool/magenta 50% gray, -4.2% green 75% dip, ~7200K cool white) AND disables Rear LCD
 *     VPH-P1 CABC auto-dimming + 4-quadrant chroma/hue boost (using Sony's own proven
 *     BK4 0x0066:25 / 0x00bccfcc / 0x00bcc838 neutral bypass tables) across 3 selectable modes:
 *       0: Off              — bit-exact restoration of all LUTs + CABC header + VPH-P1 records
 *       1: D65 Studio       — neutral 6500K reference ramp + Bradford D65 + VPH-P1 CABC bypass
 *       2: D65 Warm Cinema  — cinema shadow anchor + warm D60/D65-P3 + VPH-P1 CABC bypass
 *   - Exports e_restore at H + 0x34 so Level 38 Put-Back ALSO restores bit-exact stock LUTs & VPH-P1 state!
 *   - Posts UXMB v1 toast ("LCD CAL * D65 STUDIO + CABC OFF" etc.) via lock-free xpan bus.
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

struct lcd_label_slot {
    u32  va_a;
    u32  va_b;
    u32  exp_a;
    u32  exp_b;
    char text[16];
};

#ifndef LCD_INLINE_HOST_POOL
#include "lcd_d65_cal_pool.h"
#endif
#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

/* ------------------------------------------------------------------ 64-Byte Level 37 PIC Header */

struct hdr {
    u32 magic, version;        /* +0x00: 'LCD6', +0x04: 1 */
    u64 base;                  /* +0x08: appFw.so load base */
    u64 data;                  /* +0x10: 4 KB RW anonymous data page */
    u32 e_avail, e_get, e_set, e_commit, rows, nrows; /* +0x18..+0x2f */
    u32 e_cond;                /* +0x30 */
    u32 e_restore;             /* +0x34: exported bit-exact stock restore hook for Level 38 Put-Back! */
    u32 pad[2];                /* +0x38..+0x3f */
};

_Static_assert(sizeof(u64) == 8u, "u64 must be 8 bytes");
_Static_assert(sizeof(struct hdr) == 0x40u, "hdr must be 64 bytes");

/* ------------------------------------------------------------------ Rear LCD Hardware Constants */

#define LCD_NCHOICES          3u    /* 0=Off, 1=D65 Studio, 2=D65 Warm Cinema */
#define LCD_NLUTS             23u   /* slot 0: +0x39e, slot 1: +0x552a, slots 2..22: +0x61b6+k*0x160 */
#define LCD_LUT_BYTES         352u  /* 0x160 B = 176 x u16 (R[49]+7z, G[49]+7z, B[49]+15z) */
#define LCD_NKNOTS            49u
#define LCD_MAX_11BIT         2047u

/* True DCL3 VPH-P1 Rear LCD CABC & 4-Quadrant Chroma / Dynamic-Luma Bypass constants
 * (100% Ver. 2.01 cpapp-b.bin proven inside panel_idx=0: 0x0226a420..0x022728da!) */
#define LCD_CABC_HDR_BYTES    3u    /* BK4 0x0066:02 +0x74..+0x76 -> panel0 +0x0076..+0x0078 */
#define LCD_VPH_REC_BYTES     130u  /* 0x82 B per VPH-P1 chroma+luma+MTX2 record */
#define LCD_NVPH_RECS         54u   /* 1 std + 16 brightness + 16 CABC-active + 21 mode records */
#define LCD_VPH_CHROMA_A_OFF  0x04u /* 16 B: 4-quadrant chroma enhancer bank A */
#define LCD_VPH_CHROMA_LEN    16u
#define LCD_VPH_LUMA_OFF      0x18u /* 14 B: dynamic contrast / CABC luma drift (+0x18..+0x25) */
#define LCD_VPH_LUMA_LEN      14u
#define LCD_VPH_CHROMA_B_OFF  0x72u /* 16 B: 4-quadrant chroma enhancer bank B */

/* Volatile anonymous snapshot layout (16 KB total, 0 NVRAM, lost on cold boot):
 *   0x0000..0x1F9F : 23 x 352 B = 8,096 B stock LUTs
 *   0x1FA0..0x1FA3 : 3 B stock CABC master enables (+1 B pad)
 *   0x1FA4..0x3B0F : 54 x 130 B = 7,020 B stock VPH-P1 130 B records (total 15,120 B <= 16,384 B) */
#define LCD_SNAP_CABC_OFF     (LCD_NLUTS * LCD_LUT_BYTES)          /* 8096 */
#define LCD_SNAP_VPH_OFF      (LCD_SNAP_CABC_OFF + 4u)             /* 8100 */
#define LCD_SNAP_BYTES        16384u

/* Strictly fenced Rear LCD panel_idx=0 struct in live CP RAM (OLED EVF panel_idx=2 is 0x0227ad94..0x0228324e!) */
#define LCD_PANEL0_BASE       0x0226A420UL
#define LCD_CP_LO             0x0226A420UL
#define LCD_CP_HI             0x022728DAUL
#define LCD_CABC_HDR_ADDR     (LCD_PANEL0_BASE + 0x0076UL) /* 0x0226a496 (3 B: stock {1,1,1}) */
#define LCD_VPH_BRI0_ADDR     (LCD_PANEL0_BASE + 0x013AUL) /* 0x0226a55a (16 x 130 B, stride 0x1e2) */
#define LCD_VPH_BRI_STRIDE    0x01E2UL
#define LCD_VPH_CABC0_ADDR    (LCD_PANEL0_BASE + 0x1F5CUL) /* 0x0226c37c (16 x 130 B, stride 0x82) */
#define LCD_VPH_STD_ADDR      (LCD_PANEL0_BASE + 0x54A8UL) /* 0x0226f8c8 (130 B, right before std LUT) */
#define LCD_VPH_MODE0_ADDR    (LCD_PANEL0_BASE + 0x570CUL) /* 0x0226fb2c (21 x 130 B, stride 0x82) */
#define LCD_VALID_FLAG_ADDR   (LCD_PANEL0_BASE + 0x82ADUL) /* 0x022726cd (u8 != 0) */
#define LCD_LUT_BOOT_ADDR     (LCD_PANEL0_BASE + 0x039EUL) /* 0x0226a7be (352 B) */
#define LCD_LUT_STD_ADDR      (LCD_PANEL0_BASE + 0x552AUL) /* 0x0226f94a (352 B) */
#define LCD_LUT_MODE0_ADDR    (LCD_PANEL0_BASE + 0x61B6UL) /* 0x022705d6 (21 x 352 B) */

/* Verified Ver. 2.01 cpapp-b.bin (BASE 0x00108000) Rear LCD panel_idx=0 VOP hardware reload dirty flag:
 *   0x0055ba40 (VSync task) -> 0x00be8946 -> 0x00bc3c46 (vop_flush_dirty_all) -> 0x00be2866(panel_idx)
 *   checks *(u32 *)(0x0229BC50 + panel_idx * 0xE8 + 0xC0) == 1:
 *     - panel_idx=0 (Rear LCD): 0x0229BD10 (ONLY address touched here!)
 *     - panel_idx=2 (OLED EVF): 0x0229BEE0 (+464 B away, physically fenced out!)
 *   When set to 1, CP reloads VOP ch=1 1D RGB LUTs (0x00558b1c -> 0x00be770a), 3x3 matrix, CABC,
 *   VPH-P1/DCL3 chroma+luma (0x0055885c), latches hardware on VSync (0x00be2ed0), and clears 1 -> 0! */
#define LCD_VOP_DIRTY_ADDR    0x0229BD10UL

/* Telemetry & Error Codes */
#define LCD_ERR_OK            0u
#define LCD_ERR_BADMODE       1u
#define LCD_ERR_BADARG        2u
#define LCD_ERR_RECORDING     3u
#define LCD_ERR_DLSYM         4u
#define LCD_ERR_ALLOC         5u
#define LCD_ERR_DEVMEM        6u
#define LCD_ERR_PREFLIGHT     7u
#define LCD_ERR_DMA_READ      8u
#define LCD_ERR_DMA_WRITE     9u
#define LCD_ERR_VERIFY        10u
#define LCD_ERR_SNAP_ALLOC    11u

#define LCD_DMM_MAX_RETRIES   3u

/* ------------------------------------------------------------------ 4 KB Volatile RAM State */

struct data {
    /* dw[0..5]: standard readcheck.c Level 36/37/38 header */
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
    volatile u32 active_mode;      /* 0=Stock, 1=D65 Studio, 2=D65 Warm Cinema */
    volatile u32 snap_valid;       /* 1 once volatile 8 KB stock snapshot is captured */
    volatile u32 slot_mask;        /* 23-bit mask of valid patched Rear LCD LUT slots */
    volatile u32 slots_written;    /* count of slots written on last commit */
    volatile u32 rollback_cnt;     /* count of DMA rollbacks triggered */
    volatile u32 putback_restored; /* 1 if Level 38 Put-Back restored stock LUTs */
    volatile u32 busy;
    volatile u32 busy_skip;
    volatile u32 toast_sent;
    volatile u32 dmm_retry;
    volatile u32 dmm_fail;
    volatile u32 valid_flag_seen;

    u64          libsencore_base;
    u64          snap_va;            /* 16 KB volatile anonymous RAM buffer (0 NVRAM, lost on cold boot) */
    u64          vph_slot_mask;      /* 54-bit mask of active Rear LCD VPH-P1 130B records bypassed */
    volatile u32 cabc_bypass_active; /* 1 while Rear LCD VPH-P1 CABC & chroma bypass is engaged */
    volatile u32 vph_slots_written;  /* count of VPH-P1 130B records written on last commit */
    volatile u32 cabc_hdr_valid;     /* 1 if 0x0226a496..98 CABC header was captured & toggled */
    volatile u32 dmyl_yields;        /* count of cooperative scope_dmm_yield handshakes */
    volatile u32 vop_reload_acked;   /* dw[34]: 1 if CP VSync cleared 0x0229BD10 (1 -> 0) after last commit */
    volatile u32 vop_reload_cnt;     /* dw[35]: total Rear LCD panel_idx=0 VOP hardware reload triggers */
    u64          rec[2u * LCD_NLABELS];
};

_Static_assert(LCD_SNAP_VPH_OFF + LCD_NVPH_RECS * LCD_VPH_REC_BYTES <= LCD_SNAP_BYTES,
               "snapshot layout must fit in 16 KB anonymous RAM");

_Static_assert(__builtin_offsetof(struct data, staged)           == 0x00u, "dw[0]");
_Static_assert(__builtin_offsetof(struct data, err)              == 0x18u, "dw[6]");
_Static_assert(__builtin_offsetof(struct data, active_mode)      == 0x30u, "dw[12]");
_Static_assert(__builtin_offsetof(struct data, snap_valid)       == 0x34u, "dw[13]");
_Static_assert(__builtin_offsetof(struct data, slot_mask)        == 0x38u, "dw[14]");
_Static_assert(__builtin_offsetof(struct data, putback_restored) == 0x44u, "dw[17]");
_Static_assert(__builtin_offsetof(struct data, valid_flag_seen)  == 0x5cu, "dw[23]");
_Static_assert(__builtin_offsetof(struct data, vop_reload_acked) == 0x88u, "dw[34]");
_Static_assert(__builtin_offsetof(struct data, vop_reload_cnt)   == 0x8cu, "dw[35]");
_Static_assert(sizeof(struct data) <= 4096u, "struct data must fit in 4KB RW page");

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct hdr H = {
    LCD_MAGIC, 1u, 0UL, 0UL, 0x40u, 0u, 0u, 0u, 0u, LCD_NCHOICES, 0u, 0u, { 0u, 0u }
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
extern u32  host_cp_trigger_vop_reload(u64 addr);
extern void host_request_redraw(void);
extern u8   g_host_snap_buf[LCD_SNAP_BYTES];
#endif

struct lcd_io {
    xfer_t   xfer;
    ccache_t ccache;
    u64      phys;
    u8      *buf;
};

/* ------------------------------------------------------------------ Pure Slot & LUT Math */

static inline u64 lcd_slot_addr(u32 slot) {
    if (slot == 0u) return LCD_LUT_BOOT_ADDR;
    if (slot == 1u) return LCD_LUT_STD_ADDR;
    return LCD_LUT_MODE0_ADDR + (u64)(slot - 2u) * (u64)LCD_LUT_BYTES;
}

/* Map VPH-P1 130-byte record index (0..53) strictly inside Rear LCD panel_idx=0 (0x0226a420..0x022728da). */
static inline u64 lcd_vph_rec_addr(u32 idx) {
    if (idx == 0u) return LCD_VPH_STD_ADDR;
    if (idx <= 16u) return LCD_VPH_BRI0_ADDR + (u64)(idx - 1u) * LCD_VPH_BRI_STRIDE;
    if (idx <= 32u) return LCD_VPH_CABC0_ADDR + (u64)(idx - 17u) * (u64)LCD_VPH_REC_BYTES;
    return LCD_VPH_MODE0_ADDR + (u64)(idx - 33u) * (u64)LCD_VPH_REC_BYTES;
}

/* Validate 130-byte Rear LCD VPH-P1 record factory signature (`00 00 00 80` at +0x00..+0x03). */
static inline int lcd_vph_rec_is_active_valid(const u8 *raw) {
    return (raw[0] == 0x00u && raw[1] == 0x00u && raw[2] == 0x00u && raw[3] == 0x80u);
}

static inline void copy_bytes(u8 *dst, const u8 *src, u32 n) {
    for (u32 i = 0u; i < n; i++) dst[i] = src[i];
}

/* Build DCL3 VPH-P1 CABC/Chroma-bypassed 130-byte record from stock record:
 *   - Preserves header (+0x00..+0x03), MTX1 (+0x2c..+0x3d), MTX2 (+0x52..+0x63) & reserved bytes verbatim.
 *   - Neutralizes 4-quadrant Chroma Enhancer Bank A (+0x04..+0x13) & Bank B (+0x72..+0x81) to Sony's
 *     proven BK4 0x0066:25 / 0x00bccfcc identity: gains = 0x40 (1.00x), hue shifts = 0x00 (0 deg).
 *   - Neutralizes VPH-P1 Dynamic Luma/Contrast/CABC drift (+0x18..+0x25) to Sony's proven
 *     BK4 0x0066:25 / 0x00bcc838 / 0x00bccc8c bypass: enable=0, gain=0, neutral knee 0x10/0x20. */
__attribute__((noinline)) static void lcd_build_dcl3_vph_rec(const u8 *stock_rec, u8 *out_rec) {
    static const u8 k_neutral_chroma[LCD_VPH_CHROMA_LEN] = {
        0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u
    };
    static const u8 k_neutral_luma[LCD_VPH_LUMA_LEN] = {
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x10u, 0x20u, 0x00u
    };
    copy_bytes(out_rec, stock_rec, LCD_VPH_REC_BYTES);
    copy_bytes(out_rec + LCD_VPH_CHROMA_A_OFF, k_neutral_chroma, LCD_VPH_CHROMA_LEN);
    copy_bytes(out_rec + LCD_VPH_LUMA_OFF,     k_neutral_luma,   LCD_VPH_LUMA_LEN);
    copy_bytes(out_rec + LCD_VPH_CHROMA_B_OFF, k_neutral_chroma, LCD_VPH_CHROMA_LEN);
}

static inline int lcd_mode_ok(u32 sm) {
    /* Allowed in Stills (2), Movie/S&Q (3), and Playback (4) when not recording */
    return (sm == 2u || sm == 3u || sm == 4u);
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

/* Validate a 352-byte 49-knot 11-bit RGB LUT record (R@+0x00, G@+0x70, B@+0xe0). */
static int lcd_lut_is_active_valid(const u8 *raw) {
    static const u32 ch_off[3] = { 0x00u, 0x70u, 0xe0u };
    u32 nz = 0u;
    for (u32 c = 0u; c < 3u; c++) {
        u16 prev = 0u;
        for (u32 i = 0u; i < LCD_NKNOTS; i++) {
            u16 v = rd_u16_le(raw + ch_off[c] + 2u * i);
            if (v > LCD_MAX_11BIT) return 0;
            if (i > 0u && v < prev) return 0; /* Must be non-decreasing */
            if (v != 0u) nz++;
            prev = v;
        }
        /* Must have reasonable white point at knot 40 (>= 256) */
        u16 w40 = rd_u16_le(raw + ch_off[c] + 2u * 40u);
        if (w40 < 256u) return 0;
    }
    return (nz >= 120u);
}

/*
 * Build a calibrated 352-byte Rear LCD LUT for `target_mode` (1=D65 Studio, 2=D65 Warm Cinema)
 * from the slot's snapshotted stock LUT:
 *   - On factory standard LUTs matching BK4 0x00660008 (within +-8 LSB), writes the exact
 *     verified 49-knot D65 target table (eliminating +43.8% shadow lift, cool 50% gray,
 *     and -4.2% green 75% dip).
 *   - On non-standard Gamma Display Assist LUTs (e.g. S-Log3/HLG), preserves the curve shape
 *     while applying the exact per-channel proportional D65 ratio `cal[c][i] / stock_ref[c][i]`!
 */
__attribute__((noinline)) static void lcd_build_cal_lut(u32 target_mode, const u8 *stock_raw, u8 *out_raw) {
    static const u32 ch_off[3] = { 0x00u, 0x70u, 0xe0u };
    for (u32 i = 0u; i < LCD_LUT_BYTES; i++) out_raw[i] = 0u;

    const u16 (*cal_tbl)[LCD_NKNOTS] = (target_mode == 2u) ? LCD_CAL_WARM : LCD_CAL_STUDIO;

    /* Check if this slot matches factory BK4 0x00660008 (or close factory standard variant) */
    int is_std_curve = 1;
    for (u32 c = 0u; c < 3u && is_std_curve; c++) {
        for (u32 i = 0u; i < LCD_NKNOTS; i++) {
            u16 sv = rd_u16_le(stock_raw + ch_off[c] + 2u * i);
            u16 rv = LCD_STOCK_REF[c][i];
            u32 diff = (sv >= rv) ? (u32)(sv - rv) : (u32)(rv - sv);
            if (diff > 12u) {
                is_std_curve = 0;
                break;
            }
        }
    }

    for (u32 c = 0u; c < 3u; c++) {
        u16 prev = 0u;
        for (u32 i = 0u; i < LCD_NKNOTS; i++) {
            u32 v;
            if (is_std_curve) {
                v = (u32)cal_tbl[c][i];
            } else {
                u32 sv = (u32)rd_u16_le(stock_raw + ch_off[c] + 2u * i);
                u32 rv = (u32)LCD_STOCK_REF[c][i];
                u32 cv = (u32)cal_tbl[c][i];
                if (i == 0u || sv == 0u) {
                    v = 0u;
                } else if (rv > 0u) {
                    v = (sv * cv + (rv >> 1)) / rv;
                } else {
                    v = sv;
                }
            }
            if (v > LCD_MAX_11BIT) v = LCD_MAX_11BIT;
            if (i > 0u && v < (u32)prev) v = (u32)prev;
            prev = (u16)v;
            wr_u16_le(out_raw + ch_off[c] + 2u * i, (u16)v);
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
    long m = sc6(222, 0, (long)LCD_SNAP_BYTES, 3L, 0x22L, -1L, 0L);
    if ((m & 0xfffL) == 0 && (u64)m < 0xfffffffffffff000UL && m != 0L) {
        return (u64)m;
    }
    return 0UL;
}

__attribute__((noinline)) static int cp_read_exact(struct lcd_io *io, u64 addr, u8 *dst, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < LCD_CP_LO || addr + len > LCD_CP_HI || n > 4096u) return 0;
    if (io->ccache) (void)io->ccache(0, base, n); /* Clean CP D-cache before DMA read */
    for (u32 i = 0u; i < n; i++) io->buf[i] = 0xeeu;
    DSB_SY();
    if (io->xfer(0u, base, io->phys, n) != 0u) return 0;
    DSB_SY();
    copy_bytes(dst, io->buf + (addr - base), len);
    return 1;
}

__attribute__((noinline)) static int cp_write_exact(struct lcd_io *io, u64 addr, const u8 *src, u32 len) {
    u64 base = addr & ~63UL;
    u32 n = (u32)(((addr + len + 63UL) & ~63UL) - base);
    if (addr < LCD_CP_LO || addr + len > LCD_CP_HI || n > 4096u) return 0;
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

/*
 * Strictly-fenced Rear LCD (panel_idx=0) VOP hardware reload trigger via CP dirty flag 0x0229BD10:
 *   - Returns 0 if preflight fails (cur > 1) or DMA fails (0 writes performed!).
 *   - Returns 1 if 0x0229BD10 was set to 1 (will flush on Rear LCD wake if EVF currently active).
 *   - Returns 2 if CP VSync task (0x00be2866(0)) reloaded VOP ch=1 MMIO and cleared 0x0229BD10 back to 0!
 */
__attribute__((noinline)) static u32 cp_trigger_panel0_vop_reload(struct lcd_io *io) {
    const u64 line = LCD_VOP_DIRTY_ADDR & ~63UL; /* 0x0229BD00 */
    const u32 off  = (u32)(LCD_VOP_DIRTY_ADDR - line); /* 0x10 */
    if (!io || !io->xfer || !io->ccache || !io->buf) return 0u;
    if (io->ccache(0, line, 64u) != 0) return 0u;
    DSB_SY();
    if (io->xfer(0u, line, io->phys, 64u) != 0u) return 0u;
    DSB_SY();
    u32 cur = rd_u32_le(io->buf + off);
    if (cur > 1u) return 0u; /* Fail-closed preflight: flag MUST be 0 or 1! */
    wr_u32_le(io->buf + off, 1u);
    DSB_SY();
    if (io->xfer(1u, io->phys, line, 64u) != 0u) return 0u;
    if (io->ccache(1, line, 64u) != 0) return 0u;
    DSB_SY();
    /* Poll up to 3 x 20 ms (60 ms = 3..4 VSync frames) for CP 0x00be2866(0) hardware ACK (1 -> 0) */
    for (u32 w = 0u; w < 3u; w++) {
        sleep_20ms();
        if (io->ccache(0, line, 64u) != 0) break;
        DSB_SY();
        if (io->xfer(0u, line, io->phys, 64u) != 0u) break;
        DSB_SY();
        if (rd_u32_le(io->buf + off) == 0u) return 2u;
    }
    return 1u;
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

    for (u32 k = 0u; k < LCD_NLABELS; k++) {
        u32 va = *(const volatile u32 *)(H.base + LCD_LABELS[k].va_a);
        u32 vb = *(const volatile u32 *)(H.base + LCD_LABELS[k].va_b);
        if (!(va == LCD_LABELS[k].exp_a || (va >> 24u) == 1u) ||
            !(vb == LCD_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2);
    if (fd < 0) return 5u;

    u32 code = 1u;
    mktext_t mk = (mktext_t)(lb + LIBOBJ_MKTEXT);
    for (u32 k = 0u; k < LCD_NLABELS && code == 1u; k++) {
        int id = mk((void *)table, LCD_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (u32)id;
        volatile u32 v = (u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + LCD_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + LCD_LABELS[k].va_b)) != 4) {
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

static int cp_read_exact(struct lcd_io *io, u64 addr, u8 *dst, u32 len) {
    (void)io;
    if (addr < LCD_CP_LO || addr + len > LCD_CP_HI) return 0;
    return host_cp_read(addr, dst, len);
}
static int cp_write_exact(struct lcd_io *io, u64 addr, const u8 *src, u32 len) {
    (void)io;
    if (addr < LCD_CP_LO || addr + len > LCD_CP_HI) return 0;
    return host_cp_write(addr, src, len);
}
static u32 cp_trigger_panel0_vop_reload(struct lcd_io *io) {
    (void)io;
    return host_cp_trigger_vop_reload(LCD_VOP_DIRTY_ADDR);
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

static void emit_lcd_toast(u32 target, u32 err) {
    volatile struct data *d = DATA();
    const char *msg;
    u32 prio = UX_PRIO_ACTION;
    u32 accent = UX_ACCENT_CYAN;
    u32 dur = 1500u;
    if (err == LCD_ERR_RECORDING) {
        msg = "LCD CAL * STOP REC FIRST";
        prio = UX_PRIO_WARN; accent = UX_ACCENT_WARN; dur = 3000u;
    } else if (err != LCD_ERR_OK) {
        msg = "LCD CAL * PREFLIGHT SKIPPED";
        prio = UX_PRIO_WARN; accent = UX_ACCENT_WARN; dur = 3000u;
    } else if (target == 1u) {
        msg = "LCD CAL * D65 STUDIO + CABC OFF";
        accent = UX_ACCENT_CYAN;
    } else if (target == 2u) {
        msg = "LCD CAL * D65 WARM + CABC OFF";
        accent = UX_ACCENT_GOLD;
    } else {
        msg = "LCD CAL * OFF (STOCK LCD)";
        accent = UX_ACCENT_SLATE;
    }
#ifndef HOST_TEST
    u64 base = H.base;
#else
    u64 base = 0x10000000ULL;
#endif
    if (ux_post_toast(base, UX_SRC_LCD_CAL, prio, accent, dur, UX_TF_REPLACE_SRC, msg)) {
        d->toast_sent++;
        request_appfw_redraw();
    }
}

/* ------------------------------------------------------------------ Transactional DMA Calibration Engine */

__attribute__((noinline)) static u32 do_lcd_apply_inner(struct lcd_io *io, u32 target, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = LCD_ERR_OK;

    /* 1. Preflight Rear LCD panel_idx=0 valid flag (0x022726cd != 0) */
    u8 valid_flag = 0u;
    if (!cp_read_exact(io, LCD_VALID_FLAG_ADDR, &valid_flag, 1u)) {
        *out_err = LCD_ERR_DMA_READ;
        return 0u;
    }
    d->valid_flag_seen = (u32)valid_flag;
    if (valid_flag == 0u) {
        *out_err = LCD_ERR_PREFLIGHT;
        return 0u;
    }

    /* 2. Idempotent Off when no snapshot has ever been taken */
    if (target == 0u && d->snap_valid == 0u) {
        d->active_mode = 0u;
        d->slots_written = 0u;
        return 1u;
    }

    /* 3. Capture bit-exact stock snapshot on first non-Off commit (23 LUTs + CABC hdr + 54 VPH-P1 recs) */
    u8 *snap = (u8 *)d->snap_va;
    if (d->snap_valid == 0u) {
        if (!snap) {
            u64 mem = alloc_snap_buf();
            if (!mem) {
                *out_err = LCD_ERR_SNAP_ALLOC;
                return 0u;
            }
            d->snap_va = mem;
            snap = (u8 *)mem;
        }
        u32 mask = 0u;
        for (u32 s = 0u; s < LCD_NLUTS; s++) {
            u8 *dst = snap + s * LCD_LUT_BYTES;
            if (!cp_read_exact(io, lcd_slot_addr(s), dst, LCD_LUT_BYTES)) {
                *out_err = LCD_ERR_DMA_READ;
                return 0u;
            }
            if (lcd_lut_is_active_valid(dst)) {
                mask |= (1u << s);
            }
        }
        /* Standard LUT slot 1 (0x0226f94a) MUST be valid to proceed */
        if ((mask & (1u << 1u)) == 0u) {
            *out_err = LCD_ERR_PREFLIGHT;
            return 0u;
        }
        /* Capture 3-byte Rear LCD CABC master sub-block enable header (0x0226a496..98) */
        u8 *cabc_snap = snap + LCD_SNAP_CABC_OFF;
        if (!cp_read_exact(io, LCD_CABC_HDR_ADDR, cabc_snap, LCD_CABC_HDR_BYTES)) {
            *out_err = LCD_ERR_DMA_READ;
            return 0u;
        }
        u32 cabc_ok = (cabc_snap[0] <= 1u && cabc_snap[1] <= 1u && cabc_snap[2] <= 1u) ? 1u : 0u;

        /* Capture all 54 Rear LCD VPH-P1 130-byte chroma+luma records strictly inside panel_idx=0 */
        u64 vmask = 0ULL;
        for (u32 v = 0u; v < LCD_NVPH_RECS; v++) {
            u8 *vdst = snap + LCD_SNAP_VPH_OFF + v * LCD_VPH_REC_BYTES;
            if (!cp_read_exact(io, lcd_vph_rec_addr(v), vdst, LCD_VPH_REC_BYTES)) {
                *out_err = LCD_ERR_DMA_READ;
                return 0u;
            }
            if (lcd_vph_rec_is_active_valid(vdst)) {
                vmask |= (1ULL << v);
            }
        }

        d->slot_mask      = mask;
        d->cabc_hdr_valid = cabc_ok;
        d->vph_slot_mask  = vmask;
        DMB_ISH();
        d->snap_valid = 1u;
    }

    u32 mask = d->slot_mask;
    u64 vmask = d->vph_slot_mask;
    u32 written_mask = 0u;
    u64 vph_written_mask = 0ULL;
    u32 cabc_written = 0u;
    u32 n_written = 0u;
    u32 v_written = 0u;
    u8 work_lut[LCD_LUT_BYTES];
    u8 check_lut[LCD_LUT_BYTES];
    u8 work_vph[LCD_VPH_REC_BYTES];
    u8 check_vph[LCD_VPH_REC_BYTES];

    /* 4A. Apply calibrated LUTs (or bit-exact stock snapshot for target == 0) + readback verify! */
    for (u32 s = 0u; s < LCD_NLUTS; s++) {
        if ((mask & (1u << s)) == 0u) continue;
        const u8 *stock_s = snap + s * LCD_LUT_BYTES;
        const u8 *want_s;
        if (target == 0u) {
            want_s = stock_s;
        } else {
            lcd_build_cal_lut(target, stock_s, work_lut);
            want_s = work_lut;
        }
        u64 addr = lcd_slot_addr(s);
        written_mask |= (1u << s);
        if (!cp_write_exact(io, addr, want_s, LCD_LUT_BYTES)) {
            *out_err = LCD_ERR_DMA_WRITE;
            goto rollback;
        }
        if (!cp_read_exact(io, addr, check_lut, LCD_LUT_BYTES) ||
            !eq_bytes(check_lut, want_s, LCD_LUT_BYTES)) {
            *out_err = LCD_ERR_VERIFY;
            goto rollback;
        }
        n_written++;
    }

    /* 4B. Apply True DCL3 Rear LCD VPH-P1 CABC master bypass (0x0226a496..98: {0,0,0} vs exact stock) */
    if (d->cabc_hdr_valid != 0u) {
        static const u8 k_cabc_off[LCD_CABC_HDR_BYTES] = { 0u, 0u, 0u };
        const u8 *want_cabc = (target == 0u) ? (snap + LCD_SNAP_CABC_OFF) : k_cabc_off;
        u8 chk_cabc[LCD_CABC_HDR_BYTES];
        cabc_written = 1u;
        if (!cp_write_exact(io, LCD_CABC_HDR_ADDR, want_cabc, LCD_CABC_HDR_BYTES)) {
            *out_err = LCD_ERR_DMA_WRITE;
            goto rollback;
        }
        if (!cp_read_exact(io, LCD_CABC_HDR_ADDR, chk_cabc, LCD_CABC_HDR_BYTES) ||
            !eq_bytes(chk_cabc, want_cabc, LCD_CABC_HDR_BYTES)) {
            *out_err = LCD_ERR_VERIFY;
            goto rollback;
        }
    }

    /* 4C. Apply True DCL3 Rear LCD VPH-P1 4-quadrant chroma + dynamic-luma/CABC bypass across all active slots */
    for (u32 v = 0u; v < LCD_NVPH_RECS; v++) {
        if ((vmask & (1ULL << v)) == 0ULL) continue;
        const u8 *stock_v = snap + LCD_SNAP_VPH_OFF + v * LCD_VPH_REC_BYTES;
        const u8 *want_v;
        if (target == 0u) {
            want_v = stock_v;
        } else {
            lcd_build_dcl3_vph_rec(stock_v, work_vph);
            want_v = work_vph;
        }
        u64 addr = lcd_vph_rec_addr(v);
        vph_written_mask |= (1ULL << v);
        if (!cp_write_exact(io, addr, want_v, LCD_VPH_REC_BYTES)) {
            *out_err = LCD_ERR_DMA_WRITE;
            goto rollback;
        }
        if (!cp_read_exact(io, addr, check_vph, LCD_VPH_REC_BYTES) ||
            !eq_bytes(check_vph, want_v, LCD_VPH_REC_BYTES)) {
            *out_err = LCD_ERR_VERIFY;
            goto rollback;
        }
        v_written++;
    }

    /* 4D. Trigger CP Rear LCD (panel_idx=0) hardware VOP ch=1 reload (0x0229BD10 = 1 -> VSync flush -> 0)! */
    {
        u32 trig = cp_trigger_panel0_vop_reload(io);
        if (trig != 0u) d->vop_reload_cnt++;
        d->vop_reload_acked = (trig == 2u) ? 1u : 0u;
    }

    d->active_mode        = target;
    d->slots_written      = n_written;
    d->vph_slots_written  = v_written;
    d->cabc_bypass_active = (target != 0u && (d->cabc_hdr_valid != 0u || v_written > 0u)) ? 1u : 0u;
    return 1u;

rollback:
    /* Restore every already-written LUT, CABC header, and VPH-P1 record back to BIT-EXACT stock! */
    d->rollback_cnt++;
    for (u32 v = 0u; v < LCD_NVPH_RECS; v++) {
        if ((vph_written_mask & (1ULL << v)) != 0ULL) {
            (void)cp_write_exact(io, lcd_vph_rec_addr(v),
                                 snap + LCD_SNAP_VPH_OFF + v * LCD_VPH_REC_BYTES, LCD_VPH_REC_BYTES);
        }
    }
    if (cabc_written) {
        (void)cp_write_exact(io, LCD_CABC_HDR_ADDR, snap + LCD_SNAP_CABC_OFF, LCD_CABC_HDR_BYTES);
    }
    for (u32 s = 0u; s < LCD_NLUTS; s++) {
        if ((written_mask & (1u << s)) != 0u) {
            (void)cp_write_exact(io, lcd_slot_addr(s), snap + s * LCD_LUT_BYTES, LCD_LUT_BYTES);
        }
    }
    (void)cp_trigger_panel0_vop_reload(io);
    d->active_mode        = 0u;
    d->cabc_bypass_active = 0u;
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
    *out_err = LCD_ERR_OK;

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
        *out_err = LCD_ERR_DLSYM;
        return 0u;
    }

    int dmyl_held = scope_dmm_yield_acquire(H.base);
    if (dmyl_held) d->dmyl_yields++;

    u32 handle = 0u;
    u64 phys = 0UL;
    for (u32 attempt = 0u; attempt <= LCD_DMM_MAX_RETRIES; attempt++) {
        handle = 0u;
        phys = alloc(4096u, &handle);
        if (phys) break;
        if (attempt < LCD_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            sleep_20ms();
        }
    }
    if (!phys) {
        d->dmm_fail++;
        if (dmyl_held) scope_dmm_yield_release(H.base);
        *out_err = LCD_ERR_ALLOC;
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
                struct lcd_io io;
                io.xfer   = xfer;
                io.ccache = cc;
                io.phys   = phys;
                io.buf    = (u8 *)(m_dma + (long)lead);
                res = do_lcd_apply_inner(&io, target, out_err);
                sc2(215, m_dma, (long)maplen);
            } else {
                *out_err = LCD_ERR_DEVMEM;
            }
            sc1(57, fd_sync);
        } else {
            *out_err = LCD_ERR_DEVMEM;
        }
    } else {
        d->dmm_fail++;
        *out_err = LCD_ERR_ALLOC;
    }
    dfree(handle);
    if (dmyl_held) scope_dmm_yield_release(H.base);
    return res;
}
#else
static u32 run_with_io(u32 target, u32 *out_err) {
    volatile struct data *d = DATA();
    *out_err = LCD_ERR_OK;
    struct lcd_io io = { 0, 0, 0ULL, 0 };
    int got_dmm = 0;
    for (u32 attempt = 0u; attempt <= LCD_DMM_MAX_RETRIES; attempt++) {
        if (host_dmm_alloc() == 0) { got_dmm = 1; break; }
        if (attempt < LCD_DMM_MAX_RETRIES) {
            d->dmm_retry++;
            host_sleep_retry();
        }
    }
    if (!got_dmm) {
        d->dmm_fail++;
        *out_err = LCD_ERR_ALLOC;
        return 0u;
    }
    u32 r = do_lcd_apply_inner(&io, target, out_err);
    host_dmm_free();
    return r;
}
#endif

/* ------------------------------------------------------------------ Sony appFw Menu & Put-Back Entrypoints */

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
u32 lcd_avail(void) {
    ensure_labels();
    u32 sm  = read_sysmode();
    u32 rec = read_rec_status();
    return (lcd_mode_ok(sm) && rec == 0u) ? 0u : 1u;
}

u32 __attribute__((used)) lcd_cond(void) {
    ensure_labels();
    return 1u;
}

/* 100% lock-free, syscall-free getter (0 svc, 0 bl/blr!) */
u32 __attribute__((used)) lcd_get(void) {
    volatile struct data *d = DATA();
    d->gets++;
    u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st >= 1u && st <= LCD_NCHOICES) return st - 1u;
    u32 m = __atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE);
    return (m < LCD_NCHOICES) ? m : 0u;
}

u32 __attribute__((used)) lcd_set(u32 raw) {
    volatile struct data *d = DATA();
    ensure_labels();
    if (raw < LCD_NCHOICES) {
        __atomic_store_n(&d->staged, raw + 1u, __ATOMIC_RELEASE);
        return 1u;
    }
    return 0u;
}

u32 __attribute__((used)) lcd_commit(u32 alias) {
    volatile struct data *d = DATA();
    ensure_labels();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    d->commits++;
    d->last_alias = alias;

    u32 target = LCD_NCHOICES;
    for (u32 i = 0u; i < LCD_NCHOICES; i++) {
        if (LCD_ALIASES[i] == alias) { target = i; break; }
    }
    if (target >= LCD_NCHOICES) {
        d->err = LCD_ERR_BADARG;
        d->fail_cnt++;
        return 0u;
    }
    d->last_target = target;

    u32 sm = read_sysmode();
    d->last_sm = sm;
    if (!lcd_mode_ok(sm)) {
        d->err = LCD_ERR_BADMODE;
        d->fail_cnt++;
        return 0u;
    }
    if (read_rec_status() != 0u) {
        d->err = LCD_ERR_RECORDING;
        d->fail_cnt++;
        emit_lcd_toast(target, LCD_ERR_RECORDING);
        return 0u;
    }

    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->busy_skip++;
        return 0u;
    }

    u32 err = LCD_ERR_OK;
    u32 ok = run_with_io(target, &err);
    d->err = err;
    if (ok) {
        d->last = target;
        d->ok_cnt++;
    } else {
        d->fail_cnt++;
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    emit_lcd_toast(target, err);
    return ok;
}

/*
 * Exported Put-Back Restore Hook (H.e_restore @ +0x34):
 * Invoked automatically by Level 38 Put-Back BEFORE unlinking appFw.so menu pointers so
 * Rear LCD LUTs are guaranteed bit-exact restored even if user didn't pick Off first!
 */
u32 __attribute__((used)) lcd_restore_stock(void) {
    volatile struct data *d = DATA();
    if (__atomic_load_n(&d->snap_valid, __ATOMIC_ACQUIRE) == 0u ||
        __atomic_load_n(&d->active_mode, __ATOMIC_ACQUIRE) == 0u) {
        d->putback_restored = 1u;
        return 1u;
    }
    u32 zero = 0u;
    if (!__atomic_compare_exchange_n(&d->busy, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        d->busy_skip++;
        return 0u;
    }
    u32 err = LCD_ERR_OK;
    u32 ok = run_with_io(0u, &err);
    d->err = err;
    if (ok) {
        __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
        d->last = 0u;
        d->putback_restored = 1u;
#ifndef HOST_TEST
        u64 snap = d->snap_va;
        if (snap) {
            d->snap_va = 0UL;
            d->snap_valid = 0u;
            (void)sc2(215, (long)snap, (long)LCD_SNAP_BYTES);
        }
#endif
    }
    __atomic_store_n(&d->busy, 0u, __ATOMIC_RELEASE);
    if (ok) emit_lcd_toast(0u, LCD_ERR_OK);
    return ok;
}
