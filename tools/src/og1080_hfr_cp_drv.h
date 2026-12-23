/*
 * og1080_hfr_cp_drv.h — Wave 29 Fix: Non-Licensed 1080p 3:2 Open Gate @ 50p / 59.94p / 100p PAL
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin (ARMv7-R Thumb-2, 100% volatile RAM-only)
 *
 * Strictly zero paid Sony commercial license touches:
 *   - 0x0b20 (idx=12, col=8): 50p PAL / 59.94p NTSC -> Single-Core 11-bit 3x3 MODE_SEL=0x09 (8-lane, r0005=0x00),
 *     2334x1554 active (h_mid=1562, S3=1722, vtot=1723, T_ro=8.515..8.525 ms) -> 2160x1440 Active IBIS LRC -> 1920x1280 VENC.
 *     Strictly isolated from 25p/30p HD (0x004c027e clears in_hfr_b20=0) and 24p HD (0x0bc0 idx=13).
 *   - 0x0ae0 (idx=11, col=7): 100p PAL ONLY (orig_dp[0x0c] == 1) -> Single-Core 11-bit 3x3 MODE_SEL=0x09 (8-lane, r0005=0x00),
 *     2334x1554 active (T_ro=8.525 ms < 10.00 ms, +1.475 ms) -> 1920x1280 Direct LRC -> 1920x1280 VENC.
 *     119.88p NTSC (orig_dp[0x0c] == 0) stays 100% Stock 0x0ae0 (1920x1080 16:9)!
 *   - Wave 29 Fixes:
 *     1. og10_is_pal() reads firmware-proven orig_dp[0x0c] via *(u32*)(imx + 0x684) instead of Stills flag imx+0x667!
 *     2. Dynamic evffill_c2_v1 LiveView 3:2 coupling via OG_MODE_REG_CP (0x00115780).
 */
#ifndef OG1080_HFR_CP_DRV_H
#define OG1080_HFR_CP_DRV_H

#include <stdint.h>

#define OG10_ADDR_REG             0x00117000u
#define OG10_REG_ON_MAGIC         0x4F473130u /* 'OG10' armed for 50p / 59.94p / 100p PAL */
#define OG10_REG_OFF_MAGIC        0x46460000u /* Force stock 16:9 fallback */
#define OG10_ADDR_EVF_OG_REG      0x00115780u /* evffill_c2_v1 LiveView aspect reg (0=stock 16:9, 0x4F470001=3:2) */
#define OG10_EVF_MODE_ON          0x4F470001u
#define OG10_ADDR_CFG             0x00117040u
#define OG10_ADDR_STATE           0x00117140u
#define OG10_ADDR_SPI_BASE        0x00117240u /* STATE + 0x100 (129 B 8-lane 0x5020 col 3 SPI) */
#define OG10_ADDR_JOBS            0x00117300u /* 4 x 16 B unpack jobs (HEAD_B20, HEAD_AE0, ZAF_N, ZAF_A) */
#define OG10_ADDR_ZPD_OPB         0x00117400u /* Relocated RW copy of 0x00dee6b4 (31 x 8 B) */
#define OG10_ADDR_ZPD_0AE0        0x00117464u /* entry [12] (0x0ae0) + 4 */
#define OG10_ADDR_ZPD_0B20        0x0011746Cu /* entry [13] (0x0b20) + 4 */
#define OG10_ADDR_BUNDLE_B20      0x00117500u /* 264 B row bundle + 72 B shadow_tmpl @ +264 (0x0b20 50p/59.94p) */
#define OG10_ADDR_SHADOW_TMPL_B20 (OG10_ADDR_BUNDLE_B20 + 264u)
#define OG10_ADDR_BUNDLE_AE0      0x00117680u /* 264 B row bundle + 72 B shadow_tmpl @ +264 (0x0ae0 100p PAL) */
#define OG10_ADDR_SHADOW_TMPL_AE0 (OG10_ADDR_BUNDLE_AE0 + 264u)
#define OG10_ADDR_REC_B20         (0x0011A800u + 29u * 0x170u)
#define OG10_ADDR_REC_AE0         (0x0011A800u + 30u * 0x170u)
#define OG10_ADDR_CC_HEAD_B20     0x0011D800u /* 3000 B Single-Core HEAD_B20 (2160x1440) + 3000 B HEAD_AE0 (1920x1280) */
#define OG10_ADDR_CC_ZAF_NORM     0x0011F800u /* 624 B ZAF norm (0x5020 + 4 video flags) + 624 B ZAF alt */

#define OG10_MODE_0AE0            0x00000AE0u
#define OG10_MODE_0B20            0x00000B20u
#define OG10_IDX_0AE0             11u
#define OG10_IDX_0B20             12u
#define OG10_SPI_COL_0AE0         7u
#define OG10_SPI_COL_0B20         8u
#define OG10_SPI_ROWS             129u
#define OG10_ZPD_3X3_OG           2u          /* Exact match to Stock 0x5020 (MODE_SEL=0x09 3x3) */
#define OG10_ZPD_STOCK_HD         4u          /* Stock 0x0ae0 / 0x0b20 ZPD_OPB */
#define OG10_DRV_KIND             6u          /* Distinct from Gate 2G (4) & Scope120p (5): ff60p_menu passive */

struct og10_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct og10_drv_state {
    volatile uint8_t  cc_unpacked;            /* +0x00: 0=cold, 1=unpacked HEAD_B20/AE0 + ZAF_N/A */
    volatile uint8_t  synced_key_b20;         /* +0x01: 0=cold, 0x80|((pal&1)<<1) */
    volatile uint8_t  synced_key_ae0;         /* +0x02: 0=cold, 0x82 (PAL 100p) */
    volatile uint8_t  active_b20;             /* +0x03: 0=cold, 1=stock 0x0b20, 2=OG 0x0b20 active */
    volatile uint8_t  active_ae0;             /* +0x04: 0=cold, 1=stock 0x0ae0, 2=OG 0x0ae0 PAL 100p active */
    volatile uint8_t  last_spi_b20;           /* +0x05: 0=unknown, 1=stock col8, 2=8L MSEL09 */
    volatile uint8_t  last_spi_ae0;           /* +0x06: 0=unknown, 1=stock col7, 2=8L MSEL09 */
    volatile uint8_t  last_slvsec_tag;        /* +0x07: 0=unknown, 1=stock, 2=8L MSEL09 */
    volatile uint8_t  slvsec_pending_restart; /* +0x08 */
    volatile uint8_t  in_hfr_b20;             /* +0x09: 1 when 50p/59.94p selected 0x0b20; 0 for 25p/30p/24p */
    volatile uint8_t  nocache_ticks;          /* +0x0a: 4 VD ticks of 0x01210F4A=1 on mode flip */
    volatile uint8_t  camcore_pending_sync;   /* +0x0b */
    volatile uint32_t reg_va;                 /* +0x0c: 0x00117000 */
    volatile uint32_t reg_off_magic;          /* +0x10: 0x46460000 */
    volatile uint32_t live_imx_va;            /* +0x14: 0x018aeb8c */
    volatile uint32_t cc_nocache_va;          /* +0x18: 0x01210f4a */
    volatile uint32_t zpd_0ae0_va;            /* +0x1c: 0x00117464 */
    volatile uint32_t zpd_0b20_va;            /* +0x20: 0x0011746c */
    volatile uint32_t spi_tbl_va;             /* +0x24: 0x010fdcb0 */
    volatile uint32_t col_tbl_va;             /* +0x28: 0x010fe8e0 */
    volatile uint32_t build_rec_fn;           /* +0x2c: 0x0039c469 (Thumb) */
    volatile uint32_t bundle_b20_va;          /* +0x30: 0x00117500 */
    volatile uint32_t bundle_ae0_va;          /* +0x34: 0x00117680 */
    volatile uint32_t jobs_va;                /* +0x38: 0x00117300 */
    volatile uint32_t cc_head_b20;            /* +0x3c: 0x0011d800 */
    volatile uint32_t rec_b20;                /* +0x40: OG10_ADDR_REC_B20 */
    volatile uint32_t rec_ae0;                /* +0x44: OG10_ADDR_REC_AE0 */
    volatile uint32_t dfe_entry_b20[6];       /* +0x48..+0x5f: 24 B DfeCoreCtrl entry for 0x0b20 */
    volatile uint32_t dfe_entry_ae0[6];       /* +0x60..+0x77: 24 B DfeCoreCtrl entry for 0x0ae0 */
    volatile uint32_t shadow_dp[18];          /* +0x78..+0xbf: 72 B working shadow DrvParam */
    volatile uint32_t pad_c0[16];             /* +0xc0..+0xff -> 0x00117240 = SPI 129 B */
};

#endif
