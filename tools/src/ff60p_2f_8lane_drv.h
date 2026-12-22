/*
 * ff60p_2f_8lane_drv.h — Gate 2F v2 Native-0x0821 Dual-Core 8-Lane 3-Profile FF 50p/60p driver layout
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin
 */
#ifndef FF60P_2F_8LANE_DRV_H
#define FF60P_2F_8LANE_DRV_H

#include <stdint.h>

#define W15_KIND_DUAL_2F    4u

#define W15_REG_OFF         0x46460000u
#define W15_REG_16X9        0x00000000u
#define W15_REG_16X9_ALT    0x46460001u
#define W15_REG_3X2         0x46460002u
#define W15_REG_241         0x46460003u

#define W15_TARGET_MODE_ID  0x0821u
#define W15_IDX_0821        23u
#define W15_SPI_COL_0821    14u
#define W15_ZPD_0821_ENTRY  24u
#define W15_ZPD_STOCK_0821  7u
#define W15_ZPD_FF_5002     2u
#define W15_SPI_ROWS        129u
#define W15_BUNDLE_BYTES    264u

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

struct w15_unpack_job {
    uint32_t dst_va;
    uint32_t src_va;
    uint32_t delta_va;
    uint32_t len;
};

/* Hot byte-packed state flags (+0x00..+0x07) AND static pointer pool (+0x08..+0x47) right before
 * dfe_entry_ff (+0x48 = 0x00117188), enabling 2-byte Thumb-1 ldr/ldrb/strb from a single st pointer!
 * Exported fixed addresses for evffill_c2_v1 v2:
 *   active_ff   @ W15_ADDR_STATE + 0x05 = 0x00117145 (0=cold, 1=Stock, 2=FF active)
 *   active_prof @ W15_ADDR_STATE + 0x07 = 0x00117147 (0=16:9, 1=3:2 OG, 2=2.40:1) */
struct w15_drv_state {
    volatile uint8_t synced_key;             /* +0x00: 0=uninit, else 0x80 | (is_pal << 1) | bidx */
    volatile uint8_t cc_unpacked_key;        /* +0x01: 0=none, 1=P0/P2A, 2=P1A */
    volatile uint8_t last_spi_ff;            /* +0x02: 0=other/unset, 1=stock 0821, 2=FF MODE08 */
    volatile uint8_t last_slvsec_ff;         /* +0x03: 0=other/unset, 1=stock pad=0x80, 2=FF pad=0x40 */
    volatile uint8_t slvsec_pending_restart; /* +0x04: 1=armed by SPI update; fires Frame-N+1 restart */
    volatile uint8_t active_ff;              /* +0x05: 0=cold/unset, 1=Stock 0x0821, 2=FF active */
    volatile uint8_t camcore_pending_sync;   /* +0x06: 2->1->0 ON->OFF post-UpdateSlvsec countdown */
    volatile uint8_t active_prof;            /* +0x07: 0=16:9 (P0), 1=3:2 OG (P1A), 2=2.40:1 (P2A) */
    uint32_t rec_ff;                         /* +0x08: 0x0011c960 */
    uint32_t cc_head_l;                      /* +0x0c: 0x0011d800 */
    uint32_t cc_zaf_norm;                    /* +0x10: 0x0011f800 */
    uint32_t build_rec_fn;                   /* +0x14: 0x0039c469 */
    uint32_t live_imx_va;                    /* +0x18: 0x018aeb8c */
    uint32_t spi_tbl_va;                     /* +0x1c: 0x010fdcb0 */
    uint32_t col_tbl_va;                     /* +0x20: 0x010fe8e0 */
    uint32_t cc_nocache_va;                  /* +0x24: 0x01210f4a */
    uint32_t reg_off_magic;                  /* +0x28: 0x46460000 */
    uint32_t shadow_tmpl_va;                 /* +0x2c: W15_ADDR_BUNDLES + 528 (2x72B shadow_dp templates) */
    uint32_t hv_pal_va;                      /* +0x30: W15_ADDR_BUNDLES + 112 */
    volatile uint32_t nocache_ticks;         /* +0x34: bounded 0x01210F4A pulse countdown (2B Thumb-1 ldr/str!) */
    uint32_t jobs_va;                        /* +0x38: W15_ADDR_JOBS (0x00117300) */
    uint32_t zpd_0821_va;                    /* +0x3c: W15_ADDR_ZPD_OPB + 24*8 + 4 */
    uint32_t reg_va;                         /* +0x40: W15_ADDR_REG (0x00117000) */
    uint32_t bundles_va;                     /* +0x44: W15_ADDR_BUNDLES (0x00117500) */
    uint32_t dfe_entry_ff[6];                /* +0x48..+0x5f (24 B) */
    uint32_t shadow_dp[18];                  /* +0x60..+0xa7 (72 B) */
};

_Static_assert(sizeof(struct w15_profile_desc) == 48u, "w15_profile_desc must be 48 B");
_Static_assert(sizeof(struct w15_drv_cfg) == 196u, "w15_drv_cfg must be 196 B (< 0x100 B before STATE)");
_Static_assert(__builtin_offsetof(struct w15_drv_state, dfe_entry_ff) == 0x48u, "dfe_entry_ff must stay @ +0x48");
_Static_assert(sizeof(struct w15_drv_state) == 0xa8u, "w15_drv_state must be 0xa8 B (< 0xc0 B before SPI_BASE)");

#define W15_ADDR_REG          0x00117000u
#define W15_ADDR_CFG          0x00117040u
#define W15_ADDR_STATE        0x00117140u
#define W15_ADDR_ACTIVE_FF    (W15_ADDR_STATE + 0x05u)
#define W15_ADDR_ACTIVE_PROF  (W15_ADDR_STATE + 0x07u)
#define W15_ADDR_DFE_ENTRY_FF (W15_ADDR_STATE + 0x48u)
#define W15_ADDR_SPI_BASE     0x00117200u
#define W15_ADDR_JOBS         0x00117300u
#define W15_ADDR_ZPD_OPB      0x00117400u
#define W15_ADDR_BUNDLES      0x00117500u
#define W15_ADDR_BUNDLE1      (W15_ADDR_BUNDLES + W15_BUNDLE_BYTES)

#define W15_ADDR_SHADOW_RECS  0x0011a800u
#define W15_ADDR_REC_FF       (W15_ADDR_SHADOW_RECS + 30u * 0x170u)

#define W15_ADDR_CC_HEAD_L    0x0011d800u
#define W15_ADDR_CC_HEAD_R    (W15_ADDR_CC_HEAD_L + 3000u)
#define W15_ADDR_CC_ZAF_NORM  0x0011f800u
#define W15_ADDR_CC_ZAF_ALT   (W15_ADDR_CC_ZAF_NORM + 624u)
#define W15_ADDR_DELTAS       0x00120800u

#endif
