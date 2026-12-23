/*
 * og_allfps_cp_drv.h — Wave 30 Unified All-FPS Open Gate Engine (og_allfps_cp_c2_v1)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin
 *   RX Cave : 0x00C2F400..0x00C2FD80 (2,432 B, strictly < af_spot_custom_cp @ 0x00C2FD98 & evffill @ 0x00C2FE30)
 *   RW RAM  : 0x00117000..0x00123000 (keeps 0x00117380..0x001173BF FREE for Wake-Heal receipt!)
 *
 * Slot mapping (contiguous idx 9,10,11 -> slots 0,1,2; idx 23 -> slot 3):
 *   slot 0: idx=9  (0x0880) -> PAL 25p Eng A (bundle 1) / NTSC 29.97p Eng B (bundle 2)
 *   slot 1: idx=10 (0x08c0) -> NTSC 23.98p Eng A (bundle 0)
 *   slot 2: idx=11 (0x0ae0) -> 100p/119.88p Eng C (bundle 4)
 *   slot 3: idx=23 (0x0821) -> 50p/59.94p Eng B (bundle 3) when in_5060p==1; APS-C stock when 0
 */
#ifndef OG_ALLFPS_CP_DRV_H
#define OG_ALLFPS_CP_DRV_H

#include <stdint.h>

#define AFPS_REG_VA            0x00117000u
#define AFPS_REG_ON            0x41465053u /* 'AFPS' */
#define AFPS_REG_OFF           0x46460000u

#define AFPS_EVF_REG_VA        0x00115780u /* OG_MODE_REG_CP read by evffill_c2_v1 */
#define AFPS_EVF_3X2           0x4F470001u /* 3:2 Open Gate LiveView framing */

#define AFPS_ADDR_STATE        0x00117140u /* 0xc4 B -> 0x00117204 */
#define AFPS_ADDR_SPI_B        0x00117210u /* 129 B + 3 pad = 132 B -> 0x00117294 */
#define AFPS_ADDR_SPI_C        0x00117294u /* 129 B + 3 pad = 132 B -> 0x00117318 */
/* 0x00117380..0x001173BF strictly RESERVED/FREE (64 B cache line for Wake-Heal receipt!) */
#define AFPS_ADDR_ZPD_OPB      0x00117400u /* 31 x 8 = 248 B relocated RW copy of 0x00DEE6B4 */
#define AFPS_ADDR_JOBS         0x00117500u /* 11 x 16 = 176 B unpack job descriptors */
#define AFPS_ADDR_BUNDLES      0x001175C0u /* 5 x 0x150 = 1,680 B (bundles 0..4 + shadow_tmpl) */
#define AFPS_ADDR_DFE_BASE     0x00117CC0u /* 4 x 24 = 96 B (per-slot DFE descriptors) */
#define AFPS_ADDR_REC_BASE     0x00117E00u /* 4 x 0x170 = 1,472 B (per-slot rec_ff buffers) */
#define AFPS_ADDR_CC_A         0x00118500u /* Engine A: L(3000)+R(3000)+ZN(624)+ZA(624) = 7248 B */
#define AFPS_ADDR_CC_B         0x0011A150u /* Engine B: L(3000)+R(3000)+ZN(624)+ZA(624) = 7248 B */
#define AFPS_ADDR_CC_C         0x0011BDA0u /* Engine C: H(3000)+ZN(624)+ZA(624) = 4248 B */
#define AFPS_ADDR_DELTAS       0x0011CF00u /* RLE 32-bit delta streams up to 0x00123000 */
#define AFPS_ADDR_DELTAS_LIM   0x00123000u

#define AFPS_BUNDLE_STRIDE     0x150u
#define AFPS_REC_STRIDE        0x170u
#define AFPS_DFE_STRIDE        24u
#define AFPS_SPI_ROWS          129u
#define AFPS_NJOBS             11u

#define AFPS_IDX_0880          9u
#define AFPS_IDX_08C0          10u
#define AFPS_IDX_0AE0          11u
#define AFPS_IDX_0821          23u

#define AFPS_MODE_0880         0x0880u
#define AFPS_MODE_08C0         0x08C0u
#define AFPS_MODE_0AE0         0x0AE0u
#define AFPS_MODE_0821         0x0821u

#define AFPS_ENG_STOCK         0u
#define AFPS_ENG_A             1u
#define AFPS_ENG_B             2u
#define AFPS_ENG_C             3u

struct allfps_unpack_job {
    volatile uint32_t src_va;
    volatile uint32_t dst_va;
    volatile uint32_t len;
    volatile uint32_t delta_va;
};

struct allfps_drv_state {
    volatile uint32_t reg_va;         /* +0x00 */
    volatile uint32_t reg_off_magic;  /* +0x04 */
    volatile uint32_t live_imx_va;    /* +0x08 */
    volatile uint32_t cc_nocache_va;  /* +0x0c */
    volatile uint32_t zpd_base_va;    /* +0x10 */
    volatile uint32_t spi_tbl_va;     /* +0x14 */
    volatile uint32_t col_tbl_va;     /* +0x18 */
    volatile uint32_t build_rec_fn;   /* +0x1c */
    volatile uint32_t bundles_va;     /* +0x20 */
    volatile uint32_t dfe_base_va;    /* +0x24 */
    volatile uint32_t rec_base_va;    /* +0x28 */
    volatile uint32_t jobs_va;        /* +0x2c */
    volatile uint32_t cc_va[4];       /* +0x30..+0x3f: [0]=0, [1]=CC_A, [2]=CC_B, [3]=CC_C */
    volatile uint32_t spi_b_va;       /* +0x40 */
    volatile uint32_t spi_c_va;       /* +0x44 */
    volatile uint32_t evf_reg_va;     /* +0x48 */
    uint16_t eng_exp_h[4];            /* +0x4c..+0x53: {0, 4672, 2328, 1422} */
    uint16_t eng_par[4];              /* +0x54..+0x5b: {0, 0x201b, 0x101b, 0} */
    uint16_t slot_mode[4];            /* +0x5c..+0x63: {0x0880, 0x08c0, 0x0ae0, 0x0821} */
    uint8_t  slot_idx[4];             /* +0x64..+0x67: {9, 10, 11, 23} */
    uint8_t  zpd_off[4];              /* +0x68..+0x6b: {0x54, 0x5c, 0x64, 0xc4} */
    uint8_t  zpd_stock[4];            /* +0x6c..+0x6f: {3, 3, 4, 7} */
    uint32_t shadow_dp[18];           /* +0x70..+0xb7 (72 B scratch dp) */
    uint8_t  in_5060p;                /* +0xb8: init=1; cleared to 0 by APS-C 4K 24/25/30p selector */
    uint8_t  cc_unpacked;             /* +0xb9 */
    uint8_t  nocache_ticks;           /* +0xba */
    uint8_t  slvsec_pending_restart;  /* +0xbb */
    uint8_t  last_spi_eng;            /* +0xbc */
    uint8_t  last_slvsec_eng;         /* +0xbd */
    uint8_t  active_eng;              /* +0xbe */
    uint8_t  synced_key[4];           /* +0xbf..+0xc2 */
    uint8_t  pad0;                    /* +0xc3 */
};

_Static_assert(sizeof(struct allfps_unpack_job) == 16u, "unpack_job must be 16 B");
_Static_assert(sizeof(struct allfps_drv_state) == 0xc4u, "drv_state size check");

uint32_t afps_reg_enabled(void);
void     afps_set_evf_aspect(uint32_t on);
void     afps_set_in_5060p(uint32_t want);
void    *afps_vt_dispatch(const uint32_t *orig_dp, uint32_t idx, uint32_t sub, uint32_t kind);
uint32_t afps_otp_skip(uint32_t idx);
uint32_t afps_write_spi_dispatch(uint32_t idx);
uint32_t afps_is_col_changed(void *unused, const uint8_t *p_b, const uint8_t *p_a);
uint32_t afps_slvsec_hold(const uint8_t *imx);
uint32_t afps_slvsec_restart(uint8_t *imx);
uint32_t afps_get_cc(const uint8_t *req, uint32_t is_zaf);
void    *afps_dfe_common(void *unused, uint32_t r1, const uint32_t *mode_p, uint8_t *out_24b);
uint32_t afps_stage2_ok(const uint8_t *sq_holder);
uint32_t afps_syncrc_eval(const uint8_t *ctx, const uint8_t *sq_holder, uint32_t orig_wh);
void     afps_aspect_eval(const uint8_t *ctx, const uint8_t *sq_holder, uint16_t *wh_pair);

#endif
