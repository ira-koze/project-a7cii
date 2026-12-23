/*
 * gate3_pal50_12b_cp_drv.h — Wave 24 Mode 2: Gate 3 Mode B PAL 50p 28-Block 12-bit Unbinned 2.40:1 CinemaScope
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin (ARMv7-R Thumb-2, 100% volatile RAM-only)
 *
 * Strictly zero paid Sony commercial license (LICENSE_TYPE_*) touches:
 *   - Hooks native Dual-Core ZIT member 0x0821 (idx=23, col=14) STRICTLY ONLY for PAL 50p 4K (in_pal50==1 && is_pal==1):
 *     * 92.1%-FF 7008x2688 active (12-bit unbinned MSEL=0x02, r0005=0x05, r0006_07=1103, r0008_09=1354,
 *       r000e=21, r0010=28, r0019=38, zaf_h=55, 8-lane SLVS-EC pad=0x20, tbl_b[8]=1 vmult=1,
 *       pal_hv=(488, 2950, +1, 59, 8, 0) -> exact 50.000 fps, S3=2844, vtot=2845, T_ro=19.281 ms < 20.00 ms,
 *       +0.719 ms / +106L, ZAF_ALT=2875 < 2950, SLVS=977 MP/s, w_pipe=3520=55x64, full_w=7040=55x128)
 *     * Dual-Core 1:1 square-pixel LRC 4336x1662 -> SyncRCCalc 3840x1600 + Stage-2 Aspect 12:5!
 *     * Clean Normal2Core / PAL 50p isolation: PAL 25p APS-C 4K (0x004c01cc/0x004c02a4 clear in_pal50=0),
 *       PAL 25p FF 4K (0x0880), NTSC 59.94p 4K (is_pal==0), HD, S&Q/TL, and Stills stay 100% Stock!
 */
#ifndef GATE3_PAL50_12B_CP_DRV_H
#define GATE3_PAL50_12B_CP_DRV_H

#include <stdint.h>

#define G3P5_ADDR_REG           0x00117000u
#define G3P5_REG_ON_MAGIC       0x47335035u /* 'G3P5' armed for PAL 50p 4K ONLY */
#define G3P5_REG_OFF_MAGIC      0x46460000u /* Force stock S35 0x0821 fallback */
#define G3P5_ADDR_CFG           0x00117040u
#define G3P5_ADDR_STATE         0x00117140u
#define G3P5_ADDR_SPI_BASE      0x00117200u /* STATE + 0xc0 (129 B 12-bit 28-block MSEL=0x02 V-ROI SPI) */
#define G3P5_ADDR_JOBS          0x00117300u /* 4 x 16 B unpack jobs (HEAD_L, HEAD_R, ZAF_N, ZAF_A) */
#define G3P5_ADDR_ZPD_OPB       0x00117400u /* Relocated RW copy of 0x00dee6b4 (31 x 8 B) */
#define G3P5_ADDR_ZPD_0821      0x001174C4u /* entry [24] (0x0821) + 4 */
#define G3P5_ADDR_BUNDLE        0x00117500u /* 264 B row bundle + 72 B shadow_dp template @ +264 */
#define G3P5_ADDR_SHADOW_TMPL   (G3P5_ADDR_BUNDLE + 264u)
#define G3P5_ADDR_REC_FF        (0x0011A800u + 30u * 0x170u)
#define G3P5_ADDR_CC_HEAD_L     0x0011D800u /* 3000 B Dual-Core HEAD_L + 3000 B HEAD_R */
#define G3P5_ADDR_CC_ZAF_NORM   0x0011F800u /* 624 B ZAF norm (3516x55) + 624 B ZAF alt (3516x110) */

#define G3P5_TARGET_MODE_ID     0x00000821u
#define G3P5_IDX_0821           23u
#define G3P5_SPI_COL_0821       14u
#define G3P5_SPI_ROWS           129u
#define G3P5_ZPD_12B_VROI       3u          /* Exact match to Stock 0x0880 (12-bit Dual-Core) */
#define G3P5_ZPD_STOCK_0821     7u
#define G3P5_DRV_KIND           7u          /* Distinct from Gate 2G (4), Scope120p (5), OG1080 (6) */

struct g3p5_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct g3p5_drv_state {
    volatile uint8_t  cc_unpacked;            /* +0x00: 0=cold, 1=unpacked HEAD_L/R + ZAF_N/A */
    volatile uint8_t  synced_key;             /* +0x01: 0=cold, 0x82 (PAL 50p) */
    volatile uint8_t  active_pal50;           /* +0x02: 0=cold, 1=stock 0x0821, 2=Gate3 12-bit active */
    volatile uint8_t  last_spi_pal50;         /* +0x03: 0=unknown, 1=stock col14, 2=12-bit 28-blk MSEL02 */
    volatile uint8_t  last_slvsec_pal50;      /* +0x04: 0=unknown, 1=stock pad=0x80, 2=12-bit pad=0x20 */
    volatile uint8_t  slvsec_pending_restart; /* +0x05 */
    volatile uint8_t  in_pal50;               /* +0x06: 1 when 50p selector picked 0x0821 in PAL; 0 for 25p/NTSC */
    volatile uint8_t  nocache_ticks;          /* +0x07: 4 VD ticks of 0x01210F4A=1 on mode flip */
    volatile uint32_t reg_va;                 /* +0x08: 0x00117000 */
    volatile uint32_t reg_off_magic;          /* +0x0c: 0x46460000 */
    volatile uint32_t live_imx_va;            /* +0x10: 0x018aeb8c */
    volatile uint32_t cc_nocache_va;          /* +0x14: 0x01210f4a */
    volatile uint32_t zpd_0821_va;            /* +0x18: 0x001174c4 */
    volatile uint32_t spi_tbl_va;             /* +0x1c: 0x010fdcb0 */
    volatile uint32_t col_tbl_va;             /* +0x20: 0x010fe8e0 */
    volatile uint32_t build_rec_fn;           /* +0x24: 0x0039c469 (Thumb) */
    volatile uint32_t hv_pal_va;              /* +0x28: G3P5_ADDR_BUNDLE + 0x70 (NTSC at -24) */
    volatile uint32_t shadow_tmpl_va;         /* +0x2c: 72 B shadow DrvParam template */
    volatile uint32_t jobs_va;                /* +0x30: 4 x g3p5_unpack_job */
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
