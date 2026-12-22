/*
 * ff60p_0820_drv.h — Shared data-driven Wave 15.1 IMX710 0x0820 driver layout
 * Used identically by:
 *   - Mode B (pal50_ff241_lab_c2_v1): PAL 50p 95%-FF 2.4:1 (7008x2784, dual-core L/R, 12-bit)
 *   - Mode C (ff60p_lab_c2_v1):       Uncropped FF 60p/50p MODE_SEL=0x08 (3504px, single-core, 11-bit Mconv, 16:9 / 3:2 / 2.4:1)
 *   - Baseline (ff60p_base_c2_v1):    Instant 0x0b20 Control Baseline (2334x1314, single-core, 12-bit, 100% stock CamCore+ZAF)
 *
 * WAVE 15.1 CRITICAL MMU INVARIANT (binary-proven from Ver. 2.01 cpapp-b.bin @ 0x00108398):
 *   0x00109000..0x00127fff is mapped STRONGLY-ORDERED (L2 = 0x001xx433, TEX=000, C=0, B=0, XN=1)!
 *   Per ARMv7-AR A3.2.1, ANY unaligned access to Strongly-Ordered RAM triggers an immediate
 *   synchronous Hardware Alignment Fault (Data Abort, DFSR=0x001) regardless of SCTLR.A!
 *   Therefore:
 *     1. ALL C code touching 0x00117000..0x00122fff MUST compile with -mno-unaligned-access.
 *     2. Delta streams use strictly 4B-aligned { u32 count } + count * { u32 idx, u32 val }.
 *     3. struct w15_profile_desc is padded to 48 B (8B-aligned) and W15_ADDR_STATE @ 0x00117140
 *        is 64B-aligned (so shadow_dp+0x18/+0x20 and dfe_entry30 @ +0x48 are all 8B-aligned).
 *     4. DfeCoreCtrl (0x00873fb0 & 0x00874094) is hooked so all 11 DFE callers resolve 0x0820
 *        instead of returning ERR=1 / all-zero fallback 0x010f8d74!
 */
#ifndef FF60P_0820_DRV_H
#define FF60P_0820_DRV_H

#include <stdint.h>

#define W15_KIND_MODE_B    1u
#define W15_KIND_MODE_C    2u
#define W15_KIND_BASELINE  3u

#define W15_REG_OFF        0x46460000u
#define W15_REG_16X9       0x46460001u
#define W15_REG_3X2        0x46460002u
#define W15_REG_241        0x46460003u

#define W15_TARGET_MODE_ID 0x0820u
#define W15_IDX_CUSTOM     30u
#define W15_SPI_ROWS       129u

/* Compact 11-table copy descriptor (4 B/entry, stored in RW RAM -> 0 B .rodata) */
struct w15_tbl_desc {
    uint16_t dst_off;          /* offset from W15_ADDR_TBL_IDS (0x00118000) */
    uint8_t  dp_idx;           /* u32 index inside ImagerDrvParam (5..17) */
    uint8_t  stride;           /* row stride in bytes (12..38) */
}; /* 4 B */

/* Packed row bundle for idx=30 across the 11 custom-data IMX710 tables (mode_id is always 0x0820).
 * Total = 262 B (+2 B tail pad = 264 B). Copied byte-by-byte via w15_memcpy (100% alignment-safe). */
struct w15_row_bundle {
    uint8_t crop[20];      /* +0x000 (stride 20 @ +0x14) */
    uint8_t meta[28];      /* +0x014 (stride 28 @ +0x1c) */
    uint8_t zaf_align[14]; /* +0x030 (stride 14 @ +0x20) */
    uint8_t tbl_b[28];     /* +0x03e (stride 28 @ +0x24) */
    uint8_t tbl_stride[12];/* +0x05a (stride 12 @ +0x28) */
    uint8_t ntsc_hv[24];   /* +0x066 (stride 24 @ +0x2c) */
    uint8_t pal_hv[24];    /* +0x07e (stride 24 @ +0x30) */
    uint8_t win0[38];      /* +0x096 (stride 38 @ +0x34) */
    uint8_t win1[38];      /* +0x0bc (stride 38 @ +0x38) */
    uint8_t zaf_out[16];   /* +0x0e2 (stride 16 @ +0x3c) */
    uint8_t ro[20];        /* +0x0f2 (stride 20 @ +0x44) */
    uint8_t pad_tail[2];   /* +0x106 -> 0x108 = 264 B */
};

/* Padded to 48 B (0x30, 8B-aligned!) so prof[0..2] @ 0x00117048/+0x30/+0x60 are ALL 8B-aligned! */
struct w15_profile_desc {
    uint32_t spi_col_va;       /* +0x00: 129-byte custom SPI column */
    uint32_t row_bundle_va;    /* +0x04: struct w15_row_bundle* */
    uint32_t cc_base_l;        /* +0x08: ROM CamCore Head L (or single core) */
    uint32_t cc_delta_l;       /* +0x0c: 0 = verbatim cc_base_l (if base_delta_l==0); else 8B-aligned delta stream */
    uint32_t cc_base_r;        /* +0x10: ROM CamCore Head R (0 if single core) */
    uint32_t cc_delta_r;       /* +0x14: 8B-aligned delta stream for R */
    uint32_t zaf_base_norm;    /* +0x18: ROM CamCore ZAF normal (req[0xa]==0) */
    uint32_t zaf_delta_norm;   /* +0x1c: 0 = verbatim zaf_base_norm; else 8B-aligned delta stream */
    uint32_t zaf_base_alt;     /* +0x20: ROM CamCore ZAF alt (req[0xa]!=0) */
    uint32_t zaf_delta_alt;    /* +0x24: 0 = verbatim zaf_base_alt; else 8B-aligned delta stream */
    uint16_t zpd_opb_idx;      /* +0x28: ZpdOpb[31].opb_idx */
    uint16_t pad0;             /* +0x2a */
    uint32_t pad1;             /* +0x2c -> 48 B (0x30) */
};

struct w15_drv_cfg {
    uint8_t  kind;             /* +0x00: W15_KIND_* */
    uint8_t  is_dual_core;     /* +0x01: 1 = L/R dual-core (0x0e/0x1a); 0 = single-core (0x03) */
    uint8_t  alias_idx;        /* +0x02: 0x012112c0[alias_idx] GPIO/power rail alias */
    uint8_t  num_profiles;     /* +0x03: 1 (Mode B / Baseline) or 3 (Mode C) */
    uint32_t base_delta_l;     /* +0x04: optional shared base delta applied to cc_base_l before cc_delta_l */
    struct w15_profile_desc prof[3]; /* +0x08..+0x97 (144 B, every element 8B-aligned!) */
    struct w15_tbl_desc tbls[11];    /* +0x98..+0xc3 (44 B -> total 196 B @ 0x00117040..0x00117103) */
};

struct w15_drv_state {
    uint32_t shadow_dp[18];    /* +0x00..+0x47 (0x00117140..0x00117187, 64B-aligned -> +0x18/+0x20 8B-aligned!) */
    uint32_t dfe_entry30[6];   /* +0x48..+0x5f (0x00117188..0x0011719f, 8B-aligned DfeCoreCtrl entry!) */
    uint32_t shadow_inited;    /* +0x60: 0x57313531 ("W151") */
    uint32_t synced_key;       /* +0x64: 0x80000000 | (prof<<8) | is_pal */
    uint32_t cc_unpacked_prof; /* +0x68: 0xffffffff until unpacked */
    uint32_t last_spi_prof;    /* +0x6c: 0xffffffff until WriteSPI(30) */
}; /* 0x70 B @ 0x00117140..0x001171af (< 0x00117200!) */

_Static_assert(sizeof(struct w15_profile_desc) == 48u, "w15_profile_desc must be 48 B (8B-aligned)");
_Static_assert(sizeof(struct w15_drv_cfg) == 196u, "w15_drv_cfg must be 196 B (< 0x100 B before STATE)");
_Static_assert(sizeof(struct w15_drv_state) == 0x70u, "w15_drv_state must be 0x70 B (< 0xc0 B before SPI_BASE)");

/* Fixed RW BOOT RAM addresses (0 overlap with Wave 14 0x00113ff0..0x0011583f & Wave 15 LZSS 0x00116000..0x00116807) */
#define W15_ADDR_REG         0x00117000u
#define W15_ADDR_CFG         0x00117040u
#define W15_ADDR_STATE       0x00117140u
#define W15_ADDR_DFE_ENTRY30 (W15_ADDR_STATE + 0x48u)               /* 0x00117188 (8B-aligned!) */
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
#define W15_ADDR_REC30       (W15_ADDR_SHADOW_RECS + 30u * 0x170u)  /* 0x0011d320 (32B-aligned!) */

#define W15_ADDR_CC_HEAD_L   0x0011d800u
#define W15_ADDR_CC_HEAD_R   (W15_ADDR_CC_HEAD_L + 3000u)           /* 0x0011e3b8 (8B-aligned!) */
#define W15_ADDR_CC_ZAF_NORM 0x0011f800u
#define W15_ADDR_CC_ZAF_ALT  (W15_ADDR_CC_ZAF_NORM + 624u)          /* 0x0011fa70 (16B-aligned!) */
#define W15_ADDR_DELTAS      0x00120800u

#endif
