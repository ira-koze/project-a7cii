/*
 * ntsc30p_cp_drv.h — Wave 29 Fix: IMX710 Positive-Margin 29.97p / 30p Silicon Lab CP Driver ABI
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin (ARMv7-R Thumb-2, 100% volatile RAM-only)
 *
 * Strictly zero paid Sony commercial license touches, 0 NAND/NVRAM writes:
 *   Variant 1 (NTSC30P_VARIANT_OG4K — og30p_4k_cp_c2_v1):
 *     - Native Dual-Core ZIT member 0x0880 (idx=9, col=6) gated STRICTLY on NTSC (orig_dp[0x0c] == 0):
 *       * 100.00% Full-Frame 3504x2328 active (11-bit 8-lane MODE_SEL=0x08, r0005=0x00 NO-ROI!,
 *         Gate 2G silicon-proven SPI & Dual-Core L/R head, H=356.01667, V=3374*2=6748 -> 29.970030 fps,
 *         S3=2510, vtot=2511, T_ro=12.411 ms / 33.367 ms -> +20.956 ms / +4,238L margin, 37.2% duty,
 *         ZAF_ALT=2581 << 6748, w_pipe=1792=28x64, full_w=3584=28x128, LRC 4336x2438,
 *         rec_ff+6 = 0x101bu [27/16 V-sampling PAR_Q12=4096] -> SyncRCCalc 3840x2560 + EVF 3:2!)
 *   Variant 2 (NTSC30P_VARIANT_SCOPE12B — scope30p_12b_cp_c2_v1):
 *     - Native Dual-Core ZIT member 0x0880 (idx=9, col=6) gated STRICTLY on NTSC (orig_dp[0x0c] == 0):
 *       * 100.00% Full-Frame 7008x2880 active (12-bit unbinned MODE_SEL=0x02 + 30-block V-ROI r0005=0x05,
 *         100% STOCK H=500.500 V=2400*2=4800 -> 29.970030 fps, ZERO HMAX overclock!, S3=3040, vtot=3041,
 *         T_ro=21.132 ms / 33.367 ms -> +12.234 ms / +1,760L margin, 63.3% duty, ZAF_ALT=3075 << 4800,
 *         w_pipe=3520=55x64, full_w=7040=55x128, LRC 4336x1782 -> SyncRCCalc 3840x1600 + Aspect 12:5 + EVF 2.4:1!)
 *   Strict isolation in BOTH variants:
 *     PAL 25p (orig_dp[0x0c]==1), NTSC 23.98p (0x08c0), NTSC 59.94p (0x0821), HD, S&Q/TL, and Stills stay 100% Stock!
 */
#ifndef NTSC30P_CP_DRV_H
#define NTSC30P_CP_DRV_H

#include <stdint.h>

#define N30_ADDR_REG           0x00117000u
#define N30_REG_OFF_MAGIC      0x46460000u /* Force 100% stock 0x0880 fallback */
#define N30_ADDR_CFG           0x00117040u
#define N30_ADDR_STATE         0x00117140u
#define N30_ADDR_SPI_BASE      0x00117200u /* STATE + 0xc0 (129 B active SPI column) */
#define N30_ADDR_JOBS          0x00117300u /* 4 x 16 B unpack jobs (HEAD_L, HEAD_R, ZAF_N, ZAF_A) */
#define N30_ADDR_ZPD_OPB       0x00117400u /* Relocated RW copy of 0x00dee6b4 (31 x 8 B) */
#define N30_ADDR_ZPD_0880      0x00117454u /* entry [10] (0x0880) + 4 */
#define N30_ADDR_BUNDLE        0x00117500u /* 264 B row bundle + 72 B shadow_dp template @ +264 */
#define N30_ADDR_SHADOW_TMPL   (N30_ADDR_BUNDLE + 264u)
#define N30_ADDR_REC_FF        (0x0011A800u + 30u * 0x170u)
#define N30_ADDR_CC_HEAD_L     0x0011D800u /* 3000 B Dual-Core HEAD_L + 3000 B HEAD_R */
#define N30_ADDR_CC_ZAF_NORM   0x0011F800u /* 624 B ZAF norm + 624 B ZAF alt */

/* Shared LiveView aspect register read by evffill_c2_v1 CAVE2 @ 0x00c2ffac (0 = stock 16:9). */
#define N30_ADDR_EVF_OG_REG    0x00115780u

#define N30_TARGET_MODE_ID     0x00000880u
#define N30_IDX_0880           9u
#define N30_SPI_COL_0880       6u
#define N30_SPI_ROWS           129u
#define N30_ZPD_STOCK_0880     3u

#ifdef NTSC30P_VARIANT_SCOPE12B
#define N30_REG_ON_MAGIC       0x53333050u /* 'S30P' armed for 29.97p 12-bit 2.40:1 */
#define N30_EVF_MODE_ON        0x4F470005u /* evffill_c2_v1 Mode 5: 2.4:1 CinemaScope LiveView */
#define N30_ZPD_ACTIVE         3u          /* 12-bit Dual-Core */
#define N30_EXPECTED_ACT_H     2880u
#define N30_VENC_W             3840u
#define N30_VENC_H             1600u
#define N30_DRV_KIND           9u
#else
#define N30_REG_ON_MAGIC       0x4F473330u /* 'OG30' armed for 29.97p 4K 3:2 Open Gate */
#define N30_EVF_MODE_ON        0x4F470001u /* evffill_c2_v1 Mode 1: 3:2 Open Gate LiveView */
#define N30_ZPD_ACTIVE         2u          /* 11-bit MODE_SEL=0x08 (exact match to Stock 0x5002!) */
#define N30_EXPECTED_ACT_H     2328u
#define N30_VENC_W             3840u
#define N30_VENC_H             2560u
#define N30_DRV_KIND           8u
#endif

struct n30_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct n30_drv_state {
    volatile uint8_t  cc_unpacked;            /* +0x00: 0=cold, 1=unpacked HEAD_L/R + ZAF_N/A */
    volatile uint8_t  synced_key;             /* +0x01: 0=cold, 0x80 (NTSC 29.97p) */
    volatile uint8_t  active_n30;             /* +0x02: 0=cold, 1=stock 0x0880, 2=active */
    volatile uint8_t  last_spi_n30;           /* +0x03: 0=unknown, 1=stock col6, 2=active SPI */
    volatile uint8_t  last_slvsec_n30;        /* +0x04: 0=unknown, 1=stock pad=0x20, 2=active pad */
    volatile uint8_t  slvsec_pending_restart; /* +0x05 */
    volatile uint8_t  pad_06;                 /* +0x06 */
    volatile uint8_t  nocache_ticks;          /* +0x07: 4 VD ticks of 0x01210F4A=1 on mode flip */
    volatile uint32_t reg_va;                 /* +0x08: 0x00117000 */
    volatile uint32_t reg_off_magic;          /* +0x0c: 0x46460000 */
    volatile uint32_t live_imx_va;            /* +0x10: 0x018aeb8c */
    volatile uint32_t cc_nocache_va;          /* +0x14: 0x01210f4a */
    volatile uint32_t zpd_0880_va;            /* +0x18: 0x00117454 */
    volatile uint32_t spi_tbl_va;             /* +0x1c: 0x010fdcb0 */
    volatile uint32_t col_tbl_va;             /* +0x20: 0x010fe8e0 */
    volatile uint32_t build_rec_fn;           /* +0x24: 0x0039c469 (Thumb) */
    volatile uint32_t hv_ntsc_va;             /* +0x28: N30_ADDR_BUNDLE + 0x58 (PAL at +24) */
    volatile uint32_t shadow_tmpl_va;         /* +0x2c: 72 B shadow DrvParam template */
    volatile uint32_t jobs_va;                /* +0x30: 4 x n30_unpack_job */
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
