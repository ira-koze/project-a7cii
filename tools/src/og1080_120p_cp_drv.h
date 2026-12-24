/*
 * og1080_120p_cp_drv.h — Wave 32 Dual-Geometry 1080p 3:2 Open Gate CP Driver ABI
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin (ARMv7-R Thumb-2, 100% volatile RAM-only)
 *
 * Strictly zero paid commercial license touches, 0 NAND/NVRAM writes, 0 .rodata writes, 0 HMAX overclock:
 *   - Native Single-Core 0x0ae0 (idx=11, col=7) Dual-Geometry dispatch via live is_pal (orig_dp[0x0c] & 1):
 *     * NTSC 119.88p (is_pal == 0, A1-ZAF65-STK): 95.54%-FF (1.047x crop), 2230x1486 -> 1920x1280 LRC,
 *       IMX710 11-bit 3x3 MODE_SEL=0x09 + decoupled ZAF V-ROI r0005=0x05, r0006/07=179, r0008/09=749,
 *       verbatim stock 0x5021 ZAF triple (r000e=16, r0010=33, r0019=43, zaf_h=65, 67.0% V-PDAF),
 *       100% STOCK H=357.5, V=1680 (S3=1622, T_ro=8.054/8.342 ms, +0.288 ms/+58L, ZAF_ALT=1663/1680, 0E/0W).
 *     * PAL 100.00p (is_pal == 1, PAL-100FF): 100.00%-FF NO-ROI, 2334x1554 -> 1920x1280 LRC,
 *       IMX710 11-bit 3x3 MODE_SEL=0x09 + r0005=0x00 NO-ROI (verbatim stock 0x5020 col 3 + 8L SLVS-EC),
 *       full zaf_h=97 (100.0% V-PDAF), 100% STOCK H=356.436, V=2020 (S3=1722, T_ro=8.525/10.000 ms,
 *       +1.475 ms/+298L, ZAF_ALT=1795/2020, 0E/0W).
 *   - 100% covered by existing compiled cp_wake_heal_lab_c2_v1 (WH_LAB_HOOKS[48] + WH_LAB_SCAN_REGIONS[5]);
 *     runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner);
 *     0x00117380..0x001173BF (Wake-Heal receipt), 0x00c2ff00..3f (cold stub), and 0x01a533b4 untouched!
 */
#ifndef OG1080_120P_CP_DRV_H
#define OG1080_120P_CP_DRV_H

#include <stdint.h>

#define OG12_ADDR_REG           0x00117000u
#define OG12_REG_ON_MAGIC       0x4F473132u /* 'OG12' armed for Dual-Geometry 95.54%-FF NTSC / 100.00%-FF PAL */
#define OG12_REG_OFF_MAGIC      0x46460000u /* Force 100% stock 0x0ae0 16:9 fallback */
#define OG12_ADDR_EVF_OG_REG    0x00115780u /* evffill_c2_v1 LiveView aspect reg (0=stock 16:9, 0x4F470001=3:2) */
#define OG12_EVF_MODE_ON        0x4F470001u

/* Static RW Region 2 (0x00117000..0x0011737F -> WH_LAB_SCAN_REGIONS[2]) */
#define OG12_ADDR_CFG           0x00117040u
#define OG12_ADDR_STATE         0x00117140u /* 0xa0 B <= 0xc0 B -> ends <= 0x00117200 */
#define OG12_ADDR_SPI_NTSC      0x00117200u /* 129 B + 3 pad = 132 B (A1-ZAF65-STK) -> 0x00117284 */
#define OG12_ADDR_SPI_PAL       0x00117284u /* 129 B + 3 pad = 132 B (PAL-100FF)    -> 0x00117308 */
/* 0x00117380..0x001173BF strictly RESERVED/ZERO for Wake-Heal receipt! */

/* Static RW Region 3 (0x00117400..0x00117D7F -> WH_LAB_SCAN_REGIONS[3]) */
#define OG12_ADDR_ZPD_OPB       0x00117400u /* Relocated RW copy of 0x00dee6b4 (31 x 8 = 248 B) */
#define OG12_ADDR_ZPD_0AE0      0x00117464u /* entry [12] (0x0ae0) + 4 */
#define OG12_ADDR_JOBS          0x00117500u /* 6 x 16 = 96 B unpack jobs (3 NTSC + 3 PAL) */
#define OG12_ADDR_BUNDLES       0x00117580u /* 2 x 0x150 = 672 B (Bundle 0=NTSC @ 0x7580, Bundle 1=PAL @ 0x76D0) */

/* Runtime-unpacked scratch strictly inside 0x00118000..0x0011CEFF (skipped by Wake-Heal scanner!) */
#define OG12_ADDR_REC_AE0       0x00118000u /* 0x170 B lazily built DrvParam record */
#define OG12_ADDR_CC_NTSC       0x00118400u /* NTSC: HEAD(3000 B) @ +0x000, ZAF_N(624) @ +0xC00, ZAF_A(624) @ +0xE70 */
#define OG12_ADDR_CC_PAL        0x00119800u /* PAL:  HEAD(3000 B) @ +0x000, ZAF_N(624) @ +0xC00, ZAF_A(624) @ +0xE70 */

/* Static RW Region 4 (0x0011CF00..0x00122FFF -> WH_LAB_SCAN_REGIONS[4]) */
#define OG12_ADDR_DELTAS        0x0011CF00u

#define OG12_BUNDLE_STRIDE      0x0150u     /* 264 B row bundle + 72 B shadow_dp template */
#define OG12_CC_ZAF_OFF         0x0C00u
#define OG12_CC_PAL_STRIDE      0x1400u     /* OG12_ADDR_CC_PAL - OG12_ADDR_CC_NTSC */
#define OG12_NJOBS              6u

#define OG12_TARGET_MODE_ID     0x00000AE0u
#define OG12_IDX_0AE0           11u
#define OG12_SPI_COL_0AE0       7u
#define OG12_SPI_ROWS           129u
#define OG12_ZPD_ACTIVE         2u          /* Exact match to Stock 0x5020 / 0x5021 (MODE_SEL=0x09 3x3) */
#define OG12_ZPD_STOCK_0AE0     4u          /* Stock 0x0ae0 ZPD_OPB */
#define OG12_EXP_H_NTSC         1486u       /* A1-ZAF65-STK 2230x1486 (95.54%-FF) */
#define OG12_EXP_H_PAL          1554u       /* PAL-100FF    2334x1554 (100.00%-FF) */
#define OG12_VENC_W             1920u
#define OG12_VENC_H             1280u
#define OG12_DRV_KIND           10u

/* Hardware state tags for 0x0ae0 */
#define OG12_TAG_STOCK          1u
#define OG12_TAG_NTSC           2u
#define OG12_TAG_PAL            3u

struct og12_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct og12_drv_state {
    volatile uint8_t  cc_unpacked;            /* +0x00: 0=cold, 1=all 6 CamCore buffers unpacked */
    volatile uint8_t  synced_key;             /* +0x01: 0=cold, 0x80|((pal&1)<<1) */
    volatile uint8_t  active_ae0;             /* +0x02: 0=cold, 1=stock, 2=NTSC 95.5%-FF, 3=PAL 100%-FF */
    volatile uint8_t  last_spi_ae0;           /* +0x03: 0=unknown, 1=stock col7, 2=SPI_NTSC, 3=SPI_PAL */
    volatile uint8_t  last_slvsec_ae0;        /* +0x04: 0=unknown, 1=stock, 2=NTSC, 3=PAL */
    volatile uint8_t  slvsec_pending_restart; /* +0x05 */
    volatile uint8_t  camcore_pending_sync;   /* +0x06 */
    volatile uint8_t  nocache_ticks;          /* +0x07: 4 VD ticks of 0x01210F4A=1 on mode/geom flip */
    volatile uint32_t reg_va;                 /* +0x08: 0x00117000 */
    volatile uint32_t reg_off_magic;          /* +0x0c: 0x46460000 */
    volatile uint32_t live_imx_va;            /* +0x10: 0x018aeb8c */
    volatile uint32_t cc_nocache_va;          /* +0x14: 0x01210f4a */
    volatile uint32_t zpd_0ae0_va;            /* +0x18: 0x00117464 */
    volatile uint32_t spi_tbl_va;             /* +0x1c: 0x010fdcb0 */
    volatile uint32_t col_tbl_va;             /* +0x20: 0x010fe8e0 */
    volatile uint32_t build_rec_fn;           /* +0x24: 0x0039c469 (Thumb) */
    volatile uint32_t bundles_va;             /* +0x28: 0x00117580 (NTSC @ +0, PAL @ +0x150) */
    volatile uint32_t jobs_va;                /* +0x2c: 0x00117500 (6 x og12_unpack_job) */
    volatile uint32_t cc_ntsc;                /* +0x30: 0x00118400 (PAL @ +0x1400) */
    volatile uint32_t rec_ae0;                /* +0x34: 0x00118000 */
    volatile uint32_t spi_ntsc_va;            /* +0x38: 0x00117200 */
    volatile uint32_t spi_pal_va;             /* +0x3c: 0x00117284 */
    volatile uint32_t dfe_entry_ae0[6];       /* +0x40..+0x57: 24 B DfeCoreCtrl entry */
    volatile uint32_t shadow_dp[18];          /* +0x58..+0x9f: 72 B working shadow DrvParam */
};

_Static_assert(sizeof(struct og12_unpack_job) == 16u, "unpack_job must be 16 B");
_Static_assert(sizeof(struct og12_drv_state) <= 0xC0u, "drv_state must fit before SPI_NTSC @ +0xc0");

#endif
