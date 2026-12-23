/*
 * ff60p_0820_drv.c â€” Gate 2D-Fixed Thumb-2 driver core for IMX710 0x0820 modes
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f5c0..0x00c2fc40 (1664 B)
 *
 * Local hardened copy inside wave19_cp_oracle/fix_gate2d/:
 *   - Identical ABI & layout to Wave 15.1 (100% compatible with ff60p_menu_c2_v1).
 *   - Adds stock-matching req[8]/req[9]==0 validation in w15_get_camcore_zaf().
 *   - Paired with defensive cbz r2 null guards in tramp_dfe_get / tramp_dfe_ptr.
 *   - Pure freestanding Thumb-2 C (-mno-unaligned-access): 0 .data, 0 .bss, 0 .rodata.
 */
#include "ff60p_0820_fixed_drv.h"

#define VA_PTR(t, a) ((t *)(uintptr_t)(a))
typedef void (*build_rec_fn_t)(void *dp, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1);
#define CALL_BUILD_REC(dp, info, hv, idx, r0, r1) \
    (((build_rec_fn_t)0x0039c469u)((dp), (info), (hv), (idx), (r0), (r1)))

static inline uint32_t get_live_imx(void) {
    return *(const volatile uint32_t *)0x018aeb8cu;
}
static inline uint32_t *get_live_orig_dp(void) {
    uint32_t imx = get_live_imx();
    if (!imx) return (uint32_t *)0;
    return *(uint32_t *const volatile *)(uintptr_t)(imx + 0x684u);
}
#define GET_LIVE_ORIG_DP() get_live_orig_dp()
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static void w15_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

__attribute__((noinline))
static void w15_apply_delta(uint32_t *dst, uint32_t delta_va) {
    if (!delta_va) return;
    const volatile uint32_t *p = VA_PTR(const volatile uint32_t, delta_va);
    uint32_t n = *p++;
    while (n--) {
        uint32_t idx = p[0];
        uint32_t val = p[1];
        p += 2;
        dst[idx] = val;
    }
}

__attribute__((noinline))
static void w15_clone_and_apply(uint32_t dst_va, uint32_t src_va, uint32_t len, uint32_t d1, uint32_t d2) {
    if (!(d1 | d2)) return;
    uint8_t *dst = VA_PTR(uint8_t, dst_va);
    w15_memcpy(dst, VA_PTR(const uint8_t, src_va), len);
    w15_apply_delta((uint32_t *)(void *)dst, d1);
    w15_apply_delta((uint32_t *)(void *)dst, d2);
}

__attribute__((noinline))
static uint32_t w15_active_prof(const struct w15_drv_cfg *cfg) {
    uint32_t reg = *VA_PTR(volatile uint32_t, W15_ADDR_REG);
    if (cfg->kind == W15_KIND_MODE_C && cfg->num_profiles >= 3u) {
        if (reg == W15_REG_3X2) return 1u;
        if (reg == W15_REG_241) return 2u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t w15_is_enabled(const uint32_t *orig_dp) {
    uint32_t reg = *VA_PTR(volatile uint32_t, W15_ADDR_REG);
    if (reg == W15_REG_OFF) return 0u;
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    if (cfg->kind == W15_KIND_MODE_B) {
        uint32_t is_pal = orig_dp ? ((const uint8_t *)orig_dp)[0x0cu] : 0u;
        if (is_pal == 0u) return 0u;
    }
    return 1u;
}

__attribute__((noinline))
uint32_t w15_should_override_ff(void) {
    const uint32_t *orig_dp = GET_LIVE_ORIG_DP();
    return w15_is_enabled(orig_dp);
}

static void w15_copy_table_row30(uint32_t dst_va, uint32_t src_va, uint32_t stride,
                                 const uint8_t *row30, uint32_t copy_base) {
    uint8_t *dst = VA_PTR(uint8_t, dst_va);
    if (copy_base) {
        w15_memcpy(dst, VA_PTR(const uint8_t, src_va), 30u * stride);
    }
    w15_memcpy(dst + 30u * stride, row30, stride);
}

__attribute__((noinline))
void w15_sync_shadow(const uint32_t *orig_dp) {
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    struct w15_drv_state *st      = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t prof   = w15_active_prof(cfg);
    uint32_t key    = 0x80000000u | (prof << 8) | is_pal;
    uint32_t first  = (st->shadow_inited != 0x57313531u) ? 1u : 0u;
    if (!first && st->synced_key == key) return;

    const struct w15_profile_desc *pd = &cfg->prof[prof];
    const uint8_t *rb_p = VA_PTR(const uint8_t, pd->row_bundle_va);

    if (first) {
        w15_memcpy((uint8_t *)st->shadow_dp, (const uint8_t *)orig_dp, 0x48u);
        volatile uint32_t *sdp = (volatile uint32_t *)st->shadow_dp;
        sdp[1] = 31u;
        sdp[2] = W15_ADDR_TBL_IDS;
        sdp[4] = W15_ADDR_SHADOW_RECS;
        uint32_t mid = W15_TARGET_MODE_ID;
        w15_copy_table_row30(W15_ADDR_TBL_IDS, orig_dp[2], 4u, (const uint8_t *)&mid, 1u);
    }

    ((volatile uint8_t *)st->shadow_dp)[0x0cu] = (uint8_t)is_pal;

    for (uint32_t i = 0u; i < 11u; i++) {
        uint32_t dst_va = W15_ADDR_TBL_IDS + cfg->tbls[i].dst_off;
        uint32_t dp_idx = cfg->tbls[i].dp_idx;
        uint32_t stride = cfg->tbls[i].stride;
        if (first) ((volatile uint32_t *)st->shadow_dp)[dp_idx] = dst_va;
        w15_copy_table_row30(dst_va, orig_dp[dp_idx], stride, rb_p, first);
        rb_p += stride;
    }

    VA_PTR(volatile uint16_t, W15_ADDR_ZPD_OPB)[31u * 4u + 2u] = pd->zpd_opb_idx;

    if (first) st->shadow_inited = 0x57313531u;
    st->synced_key = key;
    CP_DMB();

    uint32_t imx = get_live_imx();
    const void *info = imx ? (const void *)(uintptr_t)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint8_t imx_667 = imx ? *(const volatile uint8_t *)(uintptr_t)(imx + 0x667u) : 0u;
    const void *hv30 = VA_PTR(const void, (is_pal ? W15_ADDR_TBL_PAL : W15_ADDR_TBL_NTSC) + 30u * 24u);
    CALL_BUILD_REC(st->shadow_dp, info, hv30, W15_IDX_CUSTOM, VA_PTR(void, W15_ADDR_REC30), (void *)0);
    VA_PTR(volatile uint8_t, W15_ADDR_REC30)[0x118u] = imx_667;
    CP_DMB();
}

__attribute__((noinline))
void *w15_get_rec30(const uint32_t *orig_dp) {
    w15_sync_shadow(orig_dp);
    return VA_PTR(void, W15_ADDR_REC30);
}

__attribute__((noinline))
void *w15_get_hv30(const uint32_t *orig_dp) {
    w15_sync_shadow(orig_dp);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    return VA_PTR(void, (is_pal ? W15_ADDR_TBL_PAL : W15_ADDR_TBL_NTSC) + 30u * 24u);
}

__attribute__((noinline))
void *w15_get_tblb30(const uint32_t *orig_dp) {
    w15_sync_shadow(orig_dp);
    return VA_PTR(void, W15_ADDR_TBL_B + 30u * 28u);
}

__attribute__((noinline))
void *w15_dfe_ptr(void) {
    const uint32_t *orig_dp = GET_LIVE_ORIG_DP();
    if (!orig_dp || !w15_is_enabled(orig_dp)) return (void *)0;
    w15_sync_shadow(orig_dp);
    return VA_PTR(void, W15_ADDR_DFE_ENTRY30);
}

__attribute__((noinline))
uint32_t w15_dfe_get(uint8_t *out_24b) {
    const uint8_t *src = (const uint8_t *)w15_dfe_ptr();
    if (!src) return 1u;
    w15_memcpy(out_24b, src, 24u);
    return 0u;
}

__attribute__((noinline))
void w15_write_spi30(void) {
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    struct w15_drv_state *st      = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    uint32_t prof = w15_active_prof(cfg);
    const uint8_t *col = VA_PTR(const uint8_t, cfg->prof[prof].spi_col_va);
    const uint8_t *row = VA_PTR(const uint8_t, 0x010fdcb0u);
    for (uint32_t i = 0u; i < W15_SPI_ROWS; i++) {
        uint32_t dst_va = *(const uint32_t *)(const void *)row;
        if (!dst_va) break;
        *VA_PTR(uint8_t, dst_va) = col[i];
        row += 0x18u;
    }
    st->last_spi_prof = 0x80000000u | prof;
}

__attribute__((noinline))
uint32_t w15_is_col_changed(const uint8_t *p_b, const uint8_t *p_a) {
    uint32_t a = *p_a;
    uint32_t b = *p_b;
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    struct w15_drv_state *st      = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    if (a == W15_IDX_CUSTOM && b == W15_IDX_CUSTOM) {
        return (st->last_spi_prof != (0x80000000u | w15_active_prof(cfg))) ? 1u : 0u;
    }
    if (a == W15_IDX_CUSTOM || b == W15_IDX_CUSTOM) {
        return 1u;
    }
    const uint32_t *col_tbl = VA_PTR(const uint32_t, 0x010fe8e0u);
    return (col_tbl[a] != col_tbl[b]) ? 1u : 0u;
}

static void w15_ensure_camcore_unpacked(uint32_t prof) {
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    struct w15_drv_state *st      = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    uint32_t key = 0x80000000u | prof;
    if (st->cc_unpacked_prof == key) return;
    const volatile struct w15_profile_desc *pd = &cfg->prof[prof];

    w15_clone_and_apply(W15_ADDR_CC_HEAD_L, pd->cc_base_l, 3000u, cfg->base_delta_l, pd->cc_delta_l);
    if (cfg->is_dual_core && pd->cc_base_r) {
        w15_clone_and_apply(W15_ADDR_CC_HEAD_R, pd->cc_base_r, 3000u, 0u, pd->cc_delta_r);
    }
    w15_clone_and_apply(W15_ADDR_CC_ZAF_NORM, pd->zaf_base_norm, 624u, 0u, pd->zaf_delta_norm);
    w15_clone_and_apply(W15_ADDR_CC_ZAF_ALT,  pd->zaf_base_alt,  624u, 0u, pd->zaf_delta_alt);
    CP_DMB();
    st->cc_unpacked_prof = key;
}

__attribute__((noinline))
uint32_t w15_get_camcore_head(const uint8_t *req) {
    if (req[0x0cu] != 0u || req[0x0du] != 0u) return 0u;
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    uint32_t prof = w15_active_prof(cfg);
    w15_ensure_camcore_unpacked(prof);
    const struct w15_profile_desc *pd = &cfg->prof[prof];
    uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
    if (cfg->is_dual_core) {
        if (side == 0x0eu) return (cfg->base_delta_l || pd->cc_delta_l) ? W15_ADDR_CC_HEAD_L : pd->cc_base_l;
        if (side == 0x1au) return pd->cc_delta_r ? W15_ADDR_CC_HEAD_R : pd->cc_base_r;
        return 0u;
    }
    if (side != 3u) return 0u;
    return (cfg->base_delta_l || pd->cc_delta_l) ? W15_ADDR_CC_HEAD_L : pd->cc_base_l;
}

__attribute__((noinline))
uint32_t w15_get_camcore_zaf(const uint8_t *req) {
    if (req[8u] != 0u || req[9u] != 0u) return 0u;
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    uint32_t prof = w15_active_prof(cfg);
    w15_ensure_camcore_unpacked(prof);
    const struct w15_profile_desc *pd = &cfg->prof[prof];
    if (req[0x0au] == 0u) {
        return pd->zaf_delta_norm ? W15_ADDR_CC_ZAF_NORM : pd->zaf_base_norm;
    }
    return pd->zaf_delta_alt ? W15_ADDR_CC_ZAF_ALT : pd->zaf_base_alt;
}
