/*
 * ff60p_2e_v2_drv.c — Gate 2E v2 Native-0x0821 Dual-Core FF 4K 60p Thumb-2 driver core
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) cpapp-b.bin RX cave 0x00c2f5c0..0x00c2fc40 (1664 B)
 *
 * Key Gate 2E v2 Artifact Fixes (on top of Gate 2E v1 zero-crash Native-0x0821 architecture):
 *   1. Eliminates Live-Toggle SLVS-EC 8-Lane <-> 6-Lane / pad=0x40 vs 0x80 Race:
 *      w15_slvsec_hold NEVER triggers prematurely on 0x00117000 change before WriteSpi runs!
 *      Instead it compares st->last_spi_ff (written strictly by WriteSpi) vs st->last_slvsec_ff
 *      (updated strictly when w15_slvsec_restart actually executes), guaranteeing 0x011f845e (r0111)
 *      and W15_ADDR_REC_FF (pad) are 100% synchronized when CetusSlvsecDriver::start executes.
 *   2. Eliminates 5-Stage CamCore cached_mode_id == 0x0821 Reconfig Skip:
 *      Once FF 60p is toggled ON, sets Sony's native CamCore cache-bypass flag *(uint8_t*)0x01210f4a = 1
 *      so all 5 CamCore stages (0x0025e524, 0x0025e62e, 0x0025e97e, 0x0025ece0, 0x00776dcc) always
 *      reprogram IifPre/IifCam/CamHead/CamArc/CamCas/CamNrv/CamLrc on 0x0821 -> 0x0821 re-entry.
 *      Default-OFF (never toggled) leaves 0x01210f4a == 0 (100% stock).
 *   3. Pure freestanding Thumb-2 C (-mno-unaligned-access): 0 .data, 0 .bss, 0 .rodata, 0 live DrvParam writes.
 */
#include "ff60p_2e_v2_drv.h"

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
#define CP_DMB() __asm__ volatile("dmb ish" ::: "memory")

__attribute__((noinline))
static void w15_memcpy(uint8_t *dst, const uint8_t *src, uint32_t n) {
    while (n--) *dst++ = *src++;
}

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
static void w15_clone_and_apply(uint32_t dst_va, uint32_t src_va, uint32_t len, uint32_t delta_va) {
    if (!delta_va) return;
    uint8_t *dst = VA_PTR(uint8_t, dst_va);
    w15_memcpy(dst, VA_PTR(const uint8_t, src_va), len);
    w15_apply_delta((uint32_t *)(void *)dst, delta_va);
}

__attribute__((noinline))
uint32_t w15_is_enabled_raw(void) {
    uint8_t *base = VA_PTR(uint8_t, W15_ADDR_REG);
    uint32_t en = (*(volatile uint32_t *)(void *)base != W15_REG_OFF) ? 1u : 0u;
    if (en) {
        *VA_PTR(volatile uint8_t, W15_ADDR_CC_NOCACHE) = 1u;
    }
    volatile uint16_t *zpd = (volatile uint16_t *)(void *)(base + 0x400u + W15_ZPD_0821_ENTRY * 8u + 4u);
    uint16_t want = en ? (uint16_t)W15_ZPD_FF_5002 : (uint16_t)W15_ZPD_STOCK_0821;
    if (*zpd != want) {
        *zpd = want;
        CP_DMB();
    }
    return en;
}

static void w15_copy_table_row23(uint32_t dst_va, uint32_t src_va, uint32_t stride,
                                 const uint8_t *row23, uint32_t copy_base) {
    uint8_t *dst = VA_PTR(uint8_t, dst_va);
    if (copy_base) {
        w15_memcpy(dst, VA_PTR(const uint8_t, src_va), 30u * stride);
    }
    w15_memcpy(dst + W15_IDX_0821 * stride, row23, stride);
}

__attribute__((noinline))
void w15_sync_shadow(const uint32_t *orig_dp) {
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    struct w15_drv_state *st      = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    uint32_t key    = 0x80000000u | is_pal;
    uint32_t first  = (st->shadow_inited != 0x57324532u) ? 1u : 0u;
    if (!first && st->synced_key == key) return;

    const struct w15_profile_desc *pd = &cfg->prof[0];
    const uint8_t *rb_p = VA_PTR(const uint8_t, pd->row_bundle_va);

    if (first) {
        w15_memcpy((uint8_t *)st->shadow_dp, (const uint8_t *)orig_dp, 0x48u);
        volatile uint32_t *sdp = (volatile uint32_t *)st->shadow_dp;
        sdp[1] = 30u;
        sdp[2] = W15_ADDR_TBL_IDS;
        sdp[4] = W15_ADDR_SHADOW_RECS;
        w15_memcpy(VA_PTR(uint8_t, W15_ADDR_TBL_IDS), VA_PTR(const uint8_t, orig_dp[2]), 30u * 4u);
    }

    ((volatile uint8_t *)st->shadow_dp)[0x0cu] = (uint8_t)is_pal;

    for (uint32_t i = 0u; i < 11u; i++) {
        uint32_t dst_va = W15_ADDR_TBL_IDS + cfg->tbls[i].dst_off;
        uint32_t dp_idx = cfg->tbls[i].dp_idx;
        uint32_t stride = cfg->tbls[i].stride;
        if (first) ((volatile uint32_t *)st->shadow_dp)[dp_idx] = dst_va;
        w15_copy_table_row23(dst_va, orig_dp[dp_idx], stride, rb_p, first);
        rb_p += stride;
    }

    if (first) st->shadow_inited = 0x57324532u;
    st->synced_key = key;
    CP_DMB();

    uint32_t imx = get_live_imx();
    const void *info = imx ? (const void *)(uintptr_t)(imx + 0x54cu) : (const void *)((const uint8_t *)orig_dp - 0x140u);
    uint8_t imx_667 = imx ? *(const volatile uint8_t *)(uintptr_t)(imx + 0x667u) : 0u;
    const void *hv23 = VA_PTR(const void, (is_pal ? W15_ADDR_TBL_PAL : W15_ADDR_TBL_NTSC) + W15_IDX_0821 * 24u);
    CALL_BUILD_REC(st->shadow_dp, info, hv23, W15_IDX_0821, VA_PTR(void, W15_ADDR_REC_FF), (void *)0);
    VA_PTR(volatile uint8_t, W15_ADDR_REC_FF)[0x118u] = imx_667;
    CP_DMB();
}

__attribute__((noinline))
void *w15_get_rec_ff(const uint32_t *orig_dp) {
    w15_sync_shadow(orig_dp);
    return VA_PTR(void, W15_ADDR_REC_FF);
}

__attribute__((noinline))
void *w15_get_hv_ff(const uint32_t *orig_dp) {
    w15_sync_shadow(orig_dp);
    uint32_t is_pal = ((const uint8_t *)orig_dp)[0x0cu] & 1u;
    return VA_PTR(void, (is_pal ? W15_ADDR_TBL_PAL : W15_ADDR_TBL_NTSC) + W15_IDX_0821 * 24u);
}

__attribute__((noinline))
void *w15_get_tblb_ff(const uint32_t *orig_dp) {
    w15_sync_shadow(orig_dp);
    return VA_PTR(void, W15_ADDR_TBL_B + W15_IDX_0821 * 28u);
}

__attribute__((noinline))
void *w15_dfe_ptr(void) {
    const uint32_t *orig_dp = get_live_orig_dp();
    if (!orig_dp || !w15_is_enabled_raw()) return (void *)0;
    w15_sync_shadow(orig_dp);
    return VA_PTR(void, W15_ADDR_DFE_ENTRY_FF);
}

__attribute__((noinline))
uint32_t w15_dfe_get(uint8_t *out_24b) {
    const uint8_t *src = (const uint8_t *)w15_dfe_ptr();
    if (!src) return 1u;
    w15_memcpy(out_24b, src, 24u);
    return 0u;
}

/* Unified WriteSpi dispatcher: returns 1 if FF 0x5002 SPI was written, 0 to fall through to stock WriteSpi.
 * Tracks exact SPI state in st->last_spi_ff (0=non-0821, 1=stock 0821 8L, 2=FF 5002 6L). */
__attribute__((noinline))
uint32_t w15_write_spi_dispatch(uint32_t idx) {
    struct w15_drv_state *st = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    if (idx != W15_IDX_0821) {
        st->last_spi_ff = 0u;
        return 0u;
    }
    if (!w15_is_enabled_raw()) {
        st->last_spi_ff = 1u;
        CP_DMB();
        return 0u;
    }
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    const uint8_t *col = VA_PTR(const uint8_t, cfg->prof[0].spi_col_va);
    const uint8_t *row = VA_PTR(const uint8_t, 0x010fdcb0u);
    for (uint32_t i = 0u; i < W15_SPI_ROWS; i++) {
        uint32_t dst_va = *(const uint32_t *)(const void *)row;
        if (!dst_va) break;
        *VA_PTR(uint8_t, dst_va) = col[i];
        row += 0x18u;
    }
    st->last_spi_ff = 2u;
    CP_DMB();
    return 1u;
}

__attribute__((noinline))
uint32_t w15_is_col_changed(const uint8_t *p_b, const uint8_t *p_a) {
    uint32_t a = *p_a;
    uint32_t b = *p_b;
    const uint32_t *col_tbl = VA_PTR(const uint32_t, 0x010fe8e0u);
    struct w15_drv_state *st = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    uint32_t en = w15_is_enabled_raw();
    uint32_t cur_tag = en ? 2u : 1u;
    if (a == W15_IDX_0821 && b == W15_IDX_0821) {
        uint32_t prev = st->last_spi_ff ? st->last_spi_ff : 1u;
        return (prev != cur_tag) ? 1u : 0u;
    }
    if ((a == W15_IDX_0821 || b == W15_IDX_0821) && (en || st->last_spi_ff == 2u)) {
        return 1u;
    }
    return (col_tbl[a] != col_tbl[b]) ? 1u : 0u;
}

__attribute__((noinline))
uint32_t w15_slvsec_hold(const uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct w15_drv_state *st = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    if (m0 != m1) {
        if (m0 != W15_TARGET_MODE_ID) st->last_slvsec_ff = 0u;
        st->slvsec_pending_restart = 0u;
        return 1u;
    }
    if (m0 != W15_TARGET_MODE_ID || m1 != m[2] || st->slvsec_pending_restart || imx[0x681u]) {
        return 0u;
    }
    /* Race-free live-toggle check: ONLY trigger 2-frame hold+restart AFTER WriteSpi(23)
     * actually wrote the new SPI (and r0111 lane bit) into RAM shadow 0x011f845e! */
    uint32_t spi_tag = st->last_spi_ff ? st->last_spi_ff : 1u;
    uint32_t slv_tag = st->last_slvsec_ff ? st->last_slvsec_ff : 1u;
    if (spi_tag != slv_tag) {
        st->slvsec_pending_restart = 1u;
        return 1u;
    }
    return 0u;
}

__attribute__((noinline))
uint32_t w15_slvsec_restart(uint8_t *imx) {
    const volatile uint32_t *m = (const volatile uint32_t *)(const void *)(imx + 0x534u);
    uint32_t m0 = m[0], m1 = m[1];
    struct w15_drv_state *st = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    uint32_t do_rst = 0u;
    if (imx[0x681u]) {
        imx[0x681u] = 0u;
        do_rst = 1u;
    } else if ((m0 == W15_TARGET_MODE_ID && st->slvsec_pending_restart) || (m0 == m1 && m1 != m[2])) {
        do_rst = 1u;
    }
    if (do_rst && m0 == W15_TARGET_MODE_ID) {
        st->slvsec_pending_restart = 0u;
        st->last_slvsec_ff = st->last_spi_ff ? st->last_spi_ff : 1u;
    }
    return do_rst;
}

static void w15_ensure_camcore_unpacked(void) {
    const struct w15_drv_cfg *cfg = VA_PTR(const struct w15_drv_cfg, W15_ADDR_CFG);
    struct w15_drv_state *st      = VA_PTR(struct w15_drv_state, W15_ADDR_STATE);
    if (st->cc_unpacked_key == 0x80000002u) return;
    const volatile struct w15_profile_desc *pd = &cfg->prof[0];

    w15_clone_and_apply(W15_ADDR_CC_HEAD_L,   pd->cc_base_l,     3000u, pd->cc_delta_l);
    w15_clone_and_apply(W15_ADDR_CC_HEAD_R,   pd->cc_base_r,     3000u, pd->cc_delta_r);
    w15_clone_and_apply(W15_ADDR_CC_ZAF_NORM, pd->zaf_base_norm,  624u, pd->zaf_delta_norm);
    w15_clone_and_apply(W15_ADDR_CC_ZAF_ALT,  pd->zaf_base_alt,   624u, pd->zaf_delta_alt);
    CP_DMB();
    st->cc_unpacked_key = 0x80000002u;
}

__attribute__((noinline))
uint32_t w15_get_camcore_head(const uint8_t *req) {
    if (req[0x0cu] != 0u || req[0x0du] != 0u) return 0u;
    w15_ensure_camcore_unpacked();
    uint32_t side = *(const uint32_t *)(const void *)(req + 8u);
    if (side == 0x0eu) return W15_ADDR_CC_HEAD_L;
    if (side == 0x1au) return W15_ADDR_CC_HEAD_R;
    return 0u;
}

__attribute__((noinline))
uint32_t w15_get_camcore_zaf(const uint8_t *req) {
    if (req[8u] != 0u || req[9u] != 0u) return 0u;
    w15_ensure_camcore_unpacked();
    if (req[0x0au] == 0u) return W15_ADDR_CC_ZAF_NORM;
    if (req[0x0au] == 1u) return W15_ADDR_CC_ZAF_ALT;
    return 0u;
}
