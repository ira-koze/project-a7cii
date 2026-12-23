/*
 * og6k30p_scope_cp_drv.h — Wave 31 Track 1: True 12-Bit Unbinned 6K (5760x2400) 2.40:1 @ 29.97p CP Driver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f400..0x00c2fd80
 *
 * Strictly volatile RAM-only (0 NAND, 0 NVRAM, 0 paid Sony licenses, 0 hooks outside cp_wake_heal_lab WH_LAB_HOOKS[48]).
 * Never writes 0x01a533b4 (stays stock 0 forever -> 0% FW: FATAL! Mode/GetInfo.cpp:1184 risk).
 */
#ifndef OG6K30P_SCOPE_CP_DRV_H
#define OG6K30P_SCOPE_CP_DRV_H

#include <stdint.h>

#define K6_ADDR_REG          0x00117000u
#define K6_REG_ON_MAGIC      0x364B3330u /* '6K30' */
#define K6_REG_OFF_MAGIC     0x46460000u /* Force-OFF -> 100% stock */
#define K6_ADDR_EVF_OG_REG   0x00115780u /* evffill_c2_v1 dynamic mode register */
#define K6_EVF_MODE_SCOPE    0x4F470005u /* 2.40:1 CinemaScope LiveView framing */

#define K6_ADDR_CFG          0x00117040u
#define K6_ADDR_STATE        0x00117140u
#define K6_ADDR_SPI_BASE     0x00117200u /* STATE + 0xc0 (129 B IMX710 SPI table) */
#define K6_ADDR_JOBS         0x00117300u /* 4 x 16 B unpack jobs (< 0x00117380!) */
/* 0x00117380..0x001173BF strictly RESERVED/ZERO for Wake-Heal receipt! */
#define K6_ADDR_ZPD_OPB      0x00117400u /* 248 B RW shadow of ZPD_OPB table */
#define K6_ADDR_ZPD_0880     0x00117454u /* entry [10] (0x0880) + 4 */
#define K6_ADDR_BUNDLE       0x00117500u /* 264 B row bundle */
#define K6_ADDR_SHADOW_TMPL  0x00117608u /* 72 B shadow DrvParam pointer template */

/* Runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner!) */
#define K6_ADDR_REC_FF       0x00118000u /* 0x170 B lazily built DrvParam record */
#define K6_ADDR_CC_HEAD_L    0x00118400u /* 3000 B L head (+3000 = R head @ 0x00118FB8) */
#define K6_ADDR_CC_ZAF_NORM  0x0011A400u /* 624 B ZAF NORM (+624 = ZAF ALT @ 0x0011A670) */
/* Static delta streams strictly inside 0x0011CF00..0x00122FFF (WH_LAB_SCAN_REGIONS[4]) */
#define K6_ADDR_DELTAS       0x0011CF00u

/* Target mode & sensor constants */
#define K6_TARGET_MODE_ID    0x0880u
#define K6_IDX_0880          9u
#define K6_SPI_ROWS          129u
#define K6_SPI_COL_0880      6u
#define K6_ZPD_STOCK_0880    3u
#define K6_ZPD_ACTIVE        3u          /* 12-bit unbinned MODE_SEL=0x02 uses stock ZPD=3 */
#define K6_EXPECTED_ACT_H    2880u       /* 7008x2880 active 30-block V-ROI */

/* Firmware RW RAM targets for dynamic Stage-2 6K YC pool & DMM Row 241 mapping */
#define K6_YC_POOL_4K_VA     0x01A531CCu /* Stream-0 4K YC pool ID: stock 0x2d9 -> active 0x43f */
#define K6_YC_POOL_STOCK     0x000002D9u /* 13,271,040 B unit */
#define K6_YC_POOL_6K        0x0000043Fu /* 30,824,400 B unit (6 units, key 0x5f2) */
#define K6_DMM_ROW241_ID_VA  0x025B8670u /* stock 0x446 (unopenable) -> 0x43f */
#define K6_DMM_ROW241_KL_VA  0x025B8674u /* stock 0x025ba670 -> 0x025ba748 (key 0x5f2 list) */
#define K6_DMM_KEYLIST_5F2   0x025BA748u
#define K6_DMM_ID_446        0x00000446u
#define K6_DMM_KEY_5F2       0x000005F2u

/* Exact Thumb return address inside 0x00b2a374 after bl #0x98a4ae (-> 0x0098b072) */
#define K6_MODE_COMMIT_LR    0x00B2A3B7u

struct k6_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct k6_drv_state {
    volatile uint8_t  cc_unpacked;            /* +0x00 */
    volatile uint8_t  synced_key;             /* +0x01 */
    volatile uint8_t  active_k6;              /* +0x02: 0=uninit, 1=stock, 2=active 6K 30p */
    volatile uint8_t  last_spi_k6;            /* +0x03: 0=uninit, 1=stock, 2=active 6K 30p */
    volatile uint8_t  last_slvsec_k6;         /* +0x04 */
    volatile uint8_t  slvsec_pending_restart; /* +0x05 */
    volatile uint8_t  nocache_ticks;          /* +0x06 */
    volatile uint8_t  camcore_pending_sync;   /* +0x07 */
    volatile uint32_t reg_va;                 /* +0x08 */
    volatile uint32_t reg_off_magic;          /* +0x0c */
    volatile uint32_t live_imx_va;            /* +0x10 */
    volatile uint32_t cc_nocache_va;          /* +0x14 */
    volatile uint32_t zpd_0880_va;            /* +0x18 */
    volatile uint32_t spi_tbl_va;             /* +0x1c */
    volatile uint32_t col_tbl_va;             /* +0x20 */
    volatile uint32_t build_rec_fn;           /* +0x24 */
    volatile uint32_t hv_ntsc_va;             /* +0x28 */
    volatile uint32_t shadow_tmpl_va;         /* +0x2c */
    volatile uint32_t jobs_va;                /* +0x30 */
    volatile uint32_t cc_head_l;              /* +0x34 */
    volatile uint32_t rec_ff;                 /* +0x38 */
    volatile uint32_t pad0;                   /* +0x3c */
    volatile uint32_t pad1[2];                /* +0x40..0x47 */
    volatile uint32_t dfe_entry_ff[6];        /* +0x48..0x5f */
    volatile uint32_t shadow_dp[18];          /* +0x60..0xa7 */
    volatile uint32_t pad2[6];                /* +0xa8..0xbf */
    volatile uint8_t  spi_k6[129];            /* +0xc0..0x140 */
};

#endif /* OG6K30P_SCOPE_CP_DRV_H */
