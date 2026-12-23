/*
 * og1080_120p_cp_drv.h — Wave 28 Silicon Limit Breaker: 1080p 3:2 Open Gate @ 119.88p NTSC & 100p PAL
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin (ARMv7-R Thumb-2, 100% volatile RAM-only)
 *
 * Strictly zero paid commercial license touches, 0 NAND/NVRAM writes, 0 .rodata writes:
 *   - Native Single-Core 0x0ae0 (idx=11, col=7) for BOTH 119.88p NTSC & 100p PAL (Candidate A4):
 *     * IMX710 11-bit 3x3 MODE_SEL=0x09 (cloned from Stock 0x5020 col 3) + 4-block V-ROI r0005=0x05
 *       (stock precedent 0x5021 col 11), r0006/07=275, r0008/09=717, r000e=4, r0010=45, r0019=55,
 *       8-lane SLVS-EC (r0111=0, r0652=3, r07d9=0).
 *     * 2134x1422 active (91.4% Full-Frame = 1.094x crop), Single-Core IIF_CAM_A +0x33c H-crop [108..2253],
 *       w_pipe=2176 (34x64), ZPD_OPB=2, LRC 1920x1280 (1.111x oversampled, h_scale=0x11c9, v_scale=0x11c6).
 *     * 100% STOCK 0x0ae0 HMAX/VMAX (ZERO HMAX overclock!):
 *         NTSC 119.88p: H=357.5, V=1680, S3=1582, vtot=1583, T_ro=7.855 ms < 8.342 ms (+0.487 ms / +98L), ZAF_ALT=1647 < 1680 (+33L)!
 *         PAL  100.00p: H=356.436, V=2020, S3=1582, vtot=1583, T_ro=7.832 ms < 10.000 ms (+2.168 ms / +438L), ZAF_ALT=1647 < 2020 (+373L)!
 *     * Strict isolation: 0x0b20 (50p/59.94p/25p/30p HD), 0x0bc0 (24p HD), 4K (0x0880/0x08c0/0x0821),
 *       S35 HD (0x0b21/0x0ae1), S&Q/Time-Lapse, and Force-OFF (0x46460000) stay 100% Stock!
 */
#ifndef OG1080_120P_CP_DRV_H
#define OG1080_120P_CP_DRV_H

#include <stdint.h>

#define OG12_ADDR_REG           0x00117000u
#define OG12_REG_ON_MAGIC       0x4F473132u /* 'OG12' armed for 1080p 3:2 @ 119.88p NTSC & 100p PAL */
#define OG12_REG_OFF_MAGIC      0x46460000u /* Force 100% stock 0x0ae0 16:9 fallback */
#define OG12_ADDR_CFG           0x00117040u
#define OG12_ADDR_STATE         0x00117140u
#define OG12_ADDR_SPI_BASE      0x00117200u /* STATE + 0xc0 (129 B active SPI col) */
#define OG12_ADDR_JOBS          0x00117300u /* 3 x 16 B unpack jobs (HEAD_AE0, ZAF_N, ZAF_A) */
#define OG12_ADDR_ZPD_OPB       0x00117400u /* Relocated RW copy of 0x00dee6b4 (31 x 8 B) */
#define OG12_ADDR_ZPD_0AE0      0x00117464u /* entry [12] (0x0ae0) + 4 */
#define OG12_ADDR_BUNDLE        0x00117500u /* 264 B row bundle + 72 B shadow_dp template @ +264 */
#define OG12_ADDR_SHADOW_TMPL   (OG12_ADDR_BUNDLE + 264u)
#define OG12_ADDR_REC_AE0       (0x0011A800u + 30u * 0x170u)
#define OG12_ADDR_CC_HEAD       0x0011D800u /* 3000 B Single-Core HEAD_AE0 (2134x1422 -> 1920x1280) */
#define OG12_ADDR_CC_ZAF_NORM   0x0011F800u /* 624 B ZAF norm + 624 B ZAF alt */

#define OG12_TARGET_MODE_ID     0x00000AE0u
#define OG12_IDX_0AE0           11u
#define OG12_SPI_COL_0AE0       7u
#define OG12_SPI_ROWS           129u
#define OG12_ZPD_ACTIVE         2u          /* Exact match to Stock 0x5020 / 0x5021 (MODE_SEL=0x09 3x3) */
#define OG12_ZPD_STOCK_0AE0     4u          /* Stock 0x0ae0 ZPD_OPB */
#define OG12_EXPECTED_ACT_H     1422u
#define OG12_VENC_W             1920u
#define OG12_VENC_H             1280u
#define OG12_DRV_KIND           10u         /* Distinct from all prior Silicon Lab modes (4..9) */

struct og12_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct og12_drv_state {
    volatile uint8_t  cc_unpacked;            /* +0x00: 0=cold, 1=unpacked HEAD_AE0 + ZAF_N/A */
    volatile uint8_t  synced_key;             /* +0x01: 0=cold, 0x80|((pal&1)<<1) */
    volatile uint8_t  active_ae0;             /* +0x02: 0=cold, 1=stock 0x0ae0, 2=active OG12 */
    volatile uint8_t  last_spi_ae0;           /* +0x03: 0=unknown, 1=stock col7, 2=active SPI */
    volatile uint8_t  last_slvsec_ae0;        /* +0x04: 0=unknown, 1=stock, 2=active 8L MSEL09 */
    volatile uint8_t  slvsec_pending_restart; /* +0x05 */
    volatile uint8_t  pad_06;                 /* +0x06 */
    volatile uint8_t  nocache_ticks;          /* +0x07: 4 VD ticks of 0x01210F4A=1 on mode flip */
    volatile uint32_t reg_va;                 /* +0x08: 0x00117000 */
    volatile uint32_t reg_off_magic;          /* +0x0c: 0x46460000 */
    volatile uint32_t live_imx_va;            /* +0x10: 0x018aeb8c */
    volatile uint32_t cc_nocache_va;          /* +0x14: 0x01210f4a */
    volatile uint32_t zpd_0ae0_va;            /* +0x18: 0x00117464 */
    volatile uint32_t spi_tbl_va;             /* +0x1c: 0x010fdcb0 */
    volatile uint32_t col_tbl_va;             /* +0x20: 0x010fe8e0 */
    volatile uint32_t build_rec_fn;           /* +0x24: 0x0039c469 (Thumb) */
    volatile uint32_t hv_ntsc_va;             /* +0x28: OG12_ADDR_BUNDLE + 0x58 (PAL at +24) */
    volatile uint32_t shadow_tmpl_va;         /* +0x2c: 72 B shadow DrvParam template */
    volatile uint32_t jobs_va;                /* +0x30: 3 x og12_unpack_job */
    volatile uint32_t cc_head;                /* +0x34: 0x0011d800 */
    volatile uint32_t rec_ae0;                /* +0x38: OG12_ADDR_REC_AE0 */
    volatile uint32_t pad_3c;                 /* +0x3c */
    volatile uint32_t camcore_pending_sync;   /* +0x40 */
    volatile uint32_t pad_44;                 /* +0x44 */
    volatile uint32_t dfe_entry_ae0[6];       /* +0x48..+0x5f: 24 B DfeCoreCtrl entry */
    volatile uint32_t shadow_dp[18];          /* +0x60..+0xa7: 72 B working shadow DrvParam */
    volatile uint32_t pad_a8[6];              /* +0xa8..+0xbf -> 0x00117200 = SPI 129 B */
};

#endif
