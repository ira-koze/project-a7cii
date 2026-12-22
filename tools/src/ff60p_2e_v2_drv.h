/*
 * ff60p_2e_v2_drv.h — Gate 2E v2 Native-0x0821 Dual-Core FF 4K 60p driver layout
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin
 *
 * Fixes all 5 proven Gate 2E v1 live-viewer artifact root causes while preserving 100% ABI
 * compatibility with ff60p_menu_c2_v1 (0x00117000 default-OFF 0x46460000, 0x00117040 kind=4 / nprof=1).
 */
#ifndef FF60P_2E_V2_DRV_H
#define FF60P_2E_V2_DRV_H

#include <stdint.h>

#define W15_KIND_DUAL_2E    4u

#define W15_REG_OFF         0x46460000u
#define W15_REG_16X9        0x46460001u

#define W15_TARGET_MODE_ID  0x0821u
#define W15_IDX_0821        23u
#define W15_ZPD_0821_ENTRY  24u
#define W15_ZPD_STOCK_0821  7u
#define W15_ZPD_FF_5002     2u
#define W15_SPI_ROWS        129u

/* Native Sony CamCore 5-stage cached_mode_id bypass flag (0x01210f40 + 0xa):
 * Audited across entire 18 MB Ver. 2.01 binary — read ONLY by the 5 CamCore cache-skip
 * predicates (0x0025e524, 0x0025e62e, 0x0025e97e, 0x0025ece0, 0x00776dcc). */
#define W15_ADDR_CC_NOCACHE 0x01210f4au

struct w15_tbl_desc {
    uint16_t dst_off;
    uint8_t  dp_idx;
    uint8_t  stride;
};

struct w15_profile_desc {
    uint32_t spi_col_va;
    uint32_t row_bundle_va;
    uint32_t cc_base_l;
    uint32_t cc_delta_l;
    uint32_t cc_base_r;
    uint32_t cc_delta_r;
    uint32_t zaf_base_norm;
    uint32_t zaf_delta_norm;
    uint32_t zaf_base_alt;
    uint32_t zaf_delta_alt;
    uint16_t zpd_opb_idx;
    uint16_t pad0;
    uint32_t pad1;
};

struct w15_drv_cfg {
    uint8_t  kind;
    uint8_t  is_dual_core;
    uint8_t  alias_idx;
    uint8_t  num_profiles;
    uint32_t base_delta_l;
    struct w15_profile_desc prof[3];
    struct w15_tbl_desc tbls[11];
};

struct w15_drv_state {
    uint32_t shadow_dp[18];                   /* +0x00..+0x47 (72 B) */
    uint32_t dfe_entry_ff[6];                 /* +0x48..+0x5f (24 B) */
    volatile uint32_t shadow_inited;          /* +0x60 */
    volatile uint32_t synced_key;             /* +0x64 */
    volatile uint32_t cc_unpacked_key;        /* +0x68 */
    volatile uint32_t last_spi_ff;            /* +0x6c: 0=other/unset, 1=stock 0x0821 (8L), 2=FF 0x5002 (6L) */
    volatile uint32_t last_slvsec_ff;         /* +0x70: 0=other/unset, 1=stock 8-lane, 2=FF 6-lane */
    volatile uint32_t slvsec_pending_restart; /* +0x74: 1=armed by WriteSpi mismatch; fires Frame-N+1 restart */
};

_Static_assert(sizeof(struct w15_profile_desc) == 48u, "w15_profile_desc must be 48 B");
_Static_assert(sizeof(struct w15_drv_cfg) == 196u, "w15_drv_cfg must be 196 B (< 0x100 B before STATE)");
_Static_assert(sizeof(struct w15_drv_state) == 0x78u, "w15_drv_state must be 0x78 B (< 0xc0 B before SPI_BASE)");

#define W15_ADDR_REG          0x00117000u
#define W15_ADDR_CFG          0x00117040u
#define W15_ADDR_STATE        0x00117140u
#define W15_ADDR_DFE_ENTRY_FF (W15_ADDR_STATE + 0x48u)
#define W15_ADDR_SPI_BASE     0x00117200u
#define W15_ADDR_ZPD_OPB      0x00117400u
#define W15_ADDR_BUNDLES      0x00117500u

#define W15_ADDR_TBL_IDS      0x00118000u
#define W15_ADDR_TBL_CROP     0x00118080u
#define W15_ADDR_TBL_META     0x00118300u
#define W15_ADDR_TBL_ZALIGN   0x00118680u
#define W15_ADDR_TBL_B        0x00118840u
#define W15_ADDR_TBL_STRIDE   0x00118bc0u
#define W15_ADDR_TBL_NTSC     0x00118d40u
#define W15_ADDR_TBL_PAL      0x00119040u
#define W15_ADDR_TBL_WIN0     0x00119340u
#define W15_ADDR_TBL_WIN1     0x00119800u
#define W15_ADDR_TBL_ZAFOUT   0x00119cc0u
#define W15_ADDR_TBL_RO       0x00119ec0u

#define W15_ADDR_SHADOW_RECS  0x0011a800u
#define W15_ADDR_REC_FF       (W15_ADDR_SHADOW_RECS + 30u * 0x170u)

#define W15_ADDR_CC_HEAD_L    0x0011d800u
#define W15_ADDR_CC_HEAD_R    (W15_ADDR_CC_HEAD_L + 3000u)
#define W15_ADDR_CC_ZAF_NORM  0x0011f800u
#define W15_ADDR_CC_ZAF_ALT   (W15_ADDR_CC_ZAF_NORM + 624u)
#define W15_ADDR_DELTAS       0x00120800u

#endif
