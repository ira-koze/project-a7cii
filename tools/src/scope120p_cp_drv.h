/*
 * scope120p_cp_drv.h — Wave 22 Non-Licensed 100% Full-Frame 2x2-Binned 2.40:1 CinemaScope @ 119.88p / 100p
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin (ARMv7-R Thumb-2, 100% volatile RAM-only)
 *
 * Strictly zero paid Sony commercial license (LICENSE_TYPE_*) bypasses:
 *   Hooks ONLY Sony's stock FREE XAVC S HD 120p / 100p path (0x00b29c20 -> 0x0ae0),
 *   redirecting it to Native Dual-Core 0x0b21 (idx=26, already populated in ZIT & CamCore_Route)
 *   with 8-lane MODE_SEL=0x08 + IMX710 V-ROI (r0005=0x05, 3504x1440 active, 3504x1460 crop ->
 *   4336x1806 1:1 square-pixel Dual-Core LRC -> 3840x1600 2.40:1 CinemaScope, T_ro=7.95 ms < 8.34 ms).
 */
#ifndef SCOPE120P_CP_DRV_H
#define SCOPE120P_CP_DRV_H

#include <stdint.h>

#define S120_ADDR_REG           0x00117000u
#define S120_REG_ON_MAGIC       0x53313230u /* 'S120' armed for XAVC S HD 120p/100p */
#define S120_REG_OFF_MAGIC      0x46460000u /* Force stock 0x0ae0 fallback */
#define S120_ADDR_CFG           0x00117040u
#define S120_ADDR_STATE         0x00117140u
#define S120_ADDR_SPI_BASE      0x00117200u /* S120_ADDR_STATE + 0xc0 (129 B 8-lane V-ROI SPI) */
#define S120_ADDR_ZPD_OPB       0x00117400u /* Relocated RW copy of 0x00dee6b4 (31 x 8 B) */
#define S120_ADDR_ZPD_0B21      0x001174DCu /* entry [27] (0x0b21) + 4 */
#define S120_ADDR_BUNDLE        0x00117500u /* 264 B row bundle (0x0b21 120p/100p tables) */
#define S120_ADDR_CC_HEAD_L     0x0011D800u /* 3000 B Dual-Core L + 3000 B R */
#define S120_ADDR_CC_ZAF_NORM   0x0011F800u /* 624 B ZAF norm (3516x61) + 624 B ZAF alt (3516x122) */

#define S120_TARGET_MODE_ID     0x00000B21u
#define S120_IDX_0B21           26u
#define S120_SPI_COL_0B21       14u
#define S120_SPI_ROWS           129u
#define S120_ZPD_VROI_61        6u          /* Matches 0x5004 (MODE_SEL=0x08 V-ROI 65r) & Mode C 61r */
#define S120_ZPD_STOCK_0B21     7u
#define S120_DRV_KIND           5u          /* Distinct from Gate 2F (4): ff60p_menu stays passive */

struct s120_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct s120_drv_state {
    volatile uint8_t  cc_unpacked;            /* +0x00: 0=cold, 1=unpacked HEAD_L/R + ZAF_NORM/ALT */
    volatile uint8_t  synced_key;             /* +0x01: 0=cold, 0x80|((pal&1)<<1) */
    volatile uint8_t  active_120p;            /* +0x02: 0=cold, 1=stock 0x0b21, 2=120p Scope active */
    volatile uint8_t  last_spi_120p;          /* +0x03: 0=unknown, 1=stock col14, 2=8L V-ROI MODE08 */
    volatile uint8_t  last_slvsec_120p;       /* +0x04: 0=unknown, 1=stock pad=0x80, 2=8L pad=0x40 */
    volatile uint8_t  slvsec_pending_restart; /* +0x05 */
    volatile uint8_t  in_120p;                /* +0x06: 1 when 0x00b29c20 selected 0x0b21 for 120p/100p */
    volatile uint8_t  nocache_ticks;          /* +0x07: 4 VD ticks of 0x01210F4A=1 on mode flip */
    volatile uint32_t reg_va;                 /* +0x08: 0x00117000 */
    volatile uint32_t reg_off_magic;          /* +0x0c: 0x46460000 */
    volatile uint32_t live_imx_va;            /* +0x10: 0x018aeb8c */
    volatile uint32_t cc_nocache_va;          /* +0x14: 0x01210f4a */
    volatile uint32_t zpd_0b21_va;            /* +0x18: 0x001174dc */
    volatile uint32_t spi_tbl_va;             /* +0x1c: 0x010fdcb0 */
    volatile uint32_t col_tbl_va;             /* +0x20: 0x010fe8e0 */
    volatile uint32_t build_rec_fn;           /* +0x24: 0x0039c469 (Thumb) */
    volatile uint32_t hv_pal_va;              /* +0x28: S120_ADDR_BUNDLE + 0x70 (NTSC at -24) */
    volatile uint32_t shadow_tmpl_va;         /* +0x2c: 72 B shadow DrvParam template */
    volatile uint32_t jobs_va;                /* +0x30: 4 x s120_unpack_job */
    volatile uint32_t cc_head_l;              /* +0x34: 0x0011d800 */
    volatile uint32_t rec_ff;                 /* +0x38: 0x0011a800 + 30*0x170 */
    volatile uint32_t pad_3c;                 /* +0x3c */
    volatile uint32_t camcore_pending_sync;   /* +0x40 */
    volatile uint32_t pad_44;                 /* +0x44 */
    volatile uint32_t dfe_entry_ff[6];        /* +0x48..+0x5f: 24 B DfeCoreCtrl entry */
    volatile uint32_t shadow_dp[18];          /* +0x60..+0xa7: 72 B working shadow DrvParam */
    volatile uint32_t pad_a8[6];              /* +0xa8..+0xbf -> 0x00117200 = SPI 129 B */
};

#endif
