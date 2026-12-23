/*
 * ff60p_0820_drv.h — Shared data-driven Wave 15.1 / Gate 2D-Fixed IMX710 0x0820 driver layout
 * Local copy in wave19_cp_oracle/fix_gate2d/ for Gate 2D hardware fix.
 */
#ifndef FF60P_0820_DRV_H
#define FF60P_0820_DRV_H

#include <stdint.h>

#define W15_KIND_MODE_B    1u
#define W15_KIND_MODE_C    2u
#define W15_KIND_BASELINE  3u
#define W15_KIND_DUAL_2D   4u

#define W15_REG_OFF        0x46460000u
#define W15_REG_16X9       0x46460001u
#define W15_REG_3X2        0x46460002u
#define W15_REG_241        0x46460003u

#define W15_TARGET_MODE_ID 0x0820u
#define W15_IDX_CUSTOM     30u
#define W15_SPI_ROWS       129u

struct w15_tbl_desc {
    uint16_t dst_off;
    uint8_t  dp_idx;
    uint8_t  stride;
};

struct w15_row_bundle {
    uint8_t crop[20];
    uint8_t meta[28];
    uint8_t zaf_align[14];
    uint8_t tbl_b[28];
    uint8_t tbl_stride[12];
    uint8_t ntsc_hv[24];
    uint8_t pal_hv[24];
    uint8_t win0[38];
    uint8_t win1[38];
    uint8_t zaf_out[16];
    uint8_t ro[20];
    uint8_t pad_tail[2];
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
    uint32_t shadow_dp[18];
    uint32_t dfe_entry30[6];
    uint32_t shadow_inited;
    uint32_t synced_key;
    uint32_t cc_unpacked_prof;
    uint32_t last_spi_prof;
};

_Static_assert(sizeof(struct w15_profile_desc) == 48u, "w15_profile_desc must be 48 B (8B-aligned)");
_Static_assert(sizeof(struct w15_drv_cfg) == 196u, "w15_drv_cfg must be 196 B (< 0x100 B before STATE)");
_Static_assert(sizeof(struct w15_drv_state) == 0x70u, "w15_drv_state must be 0x70 B (< 0xc0 B before SPI_BASE)");

#define W15_ADDR_REG         0x00117000u
#define W15_ADDR_CFG         0x00117040u
#define W15_ADDR_STATE       0x00117140u
#define W15_ADDR_DFE_ENTRY30 (W15_ADDR_STATE + 0x48u)
#define W15_ADDR_SPI_BASE    0x00117200u
#define W15_ADDR_ZPD_OPB     0x00117400u
#define W15_ADDR_BUNDLES     0x00117500u

#define W15_ADDR_TBL_IDS     0x00118000u
#define W15_ADDR_TBL_CROP    0x00118080u
#define W15_ADDR_TBL_META    0x00118300u
#define W15_ADDR_TBL_ZALIGN  0x00118680u
#define W15_ADDR_TBL_B       0x00118840u
#define W15_ADDR_TBL_STRIDE  0x00118bc0u
#define W15_ADDR_TBL_NTSC    0x00118d40u
#define W15_ADDR_TBL_PAL     0x00119040u
#define W15_ADDR_TBL_WIN0    0x00119340u
#define W15_ADDR_TBL_WIN1    0x00119800u
#define W15_ADDR_TBL_ZAFOUT  0x00119cc0u
#define W15_ADDR_TBL_RO      0x00119ec0u

#define W15_ADDR_SHADOW_RECS 0x0011a800u
#define W15_ADDR_REC30       (W15_ADDR_SHADOW_RECS + 30u * 0x170u)

#define W15_ADDR_CC_HEAD_L   0x0011d800u
#define W15_ADDR_CC_HEAD_R   (W15_ADDR_CC_HEAD_L + 3000u)
#define W15_ADDR_CC_ZAF_NORM 0x0011f800u
#define W15_ADDR_CC_ZAF_ALT  (W15_ADDR_CC_ZAF_NORM + 624u)
#define W15_ADDR_DELTAS      0x00120800u

#endif
