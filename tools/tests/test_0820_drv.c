/*
 * test_0820_drv.c — Exhaustive host C unit test for shared Wave 15.1 0x0820 driver (ff60p_0820_drv.c)
 * Verifies:
 *   1. Mode B (PAL-only 95%-FF 2.4:1, dual-core L/R, 0x00117000 OFF gate, NTSC gate, DfeCoreCtrl!)
 *   2. Mode C (FF 60p/50p MODE_SEL=0x08, live 16:9 / 3:2 / 2.4:1 switching via 0x00117000,
 *              SPI reload on profile switch, ZpdOpb[31] dynamic update, CamCore Head + ZAF unpacking
 *              with strictly 4B-aligned 8B-entry delta streams, rec30[0x118] mirror, DfeCoreCtrl
 *              w15_dfe_ptr/w15_dfe_get, 0 mutation of live orig_dp!)
 *   3. Control Baseline (0x0b20 verbatim CamCore 0xd5aaf8 + verbatim ZAF 0xd6c240/0xd6c4b0 + DfeCoreCtrl!)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff60p_0820_drv.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

#define CP_BASE 0x00108000u
#define CP_SIZE (18090880u + 0x20000u)
static uint8_t vmem[CP_SIZE];
static uint8_t spi_shadow_buf[0x1000];
static uint32_t g_orig_dp_va = 0x01220000u;
static uint8_t g_imx_667 = 0x5au;
static int g_build_rec_calls = 0;
static uint32_t g_last_build_idx = 0;
static uint32_t g_last_build_is_pal = 0;
static uint32_t g_last_build_mode_id = 0;

uint8_t *host_mem_ptr(uint32_t va) {
    if (va >= 0x011f8000u && va < 0x011f9000u) {
        return &spi_shadow_buf[va - 0x011f8000u];
    }
    CHECK(va >= CP_BASE && va < CP_BASE + CP_SIZE);
    return &vmem[va - CP_BASE];
}

uint32_t host_get_orig_dp_va(void) { return g_orig_dp_va; }
uint8_t  host_get_imx_667(void)    { return g_imx_667; }

void host_build_rec(void *dp_v, const void *info, const void *hv, uint32_t idx, void *rec0, void *rec1) {
    const uint32_t *dp = (const uint32_t *)dp_v;
    CHECK(dp[1] == 31u);
    CHECK(idx == 30u);
    CHECK(rec1 == NULL);
    CHECK(info == (const void *)(host_mem_ptr(g_orig_dp_va) - 0x140u));
    const uint32_t *mids = (const uint32_t *)host_mem_ptr(dp[2]);
    CHECK(mids[30] == 0x0820u);
    CHECK(mids[9] == 0x0880u);
    g_build_rec_calls++;
    g_last_build_idx = idx;
    g_last_build_is_pal = ((const uint8_t *)dp)[0x0cu];
    g_last_build_mode_id = mids[idx];
    memcpy(rec0, hv, 24u);
    ((uint32_t *)rec0)[6] = g_last_build_is_pal;
}

extern uint32_t w15_is_enabled(const uint32_t *orig_dp);
extern uint32_t w15_should_override_ff(void);
extern void *w15_get_rec30(const uint32_t *orig_dp);
extern void *w15_get_hv30(const uint32_t *orig_dp);
extern void *w15_get_tblb30(const uint32_t *orig_dp);
extern void *w15_dfe_ptr(void);
extern uint32_t w15_dfe_get(uint8_t *out_24b);
extern void w15_write_spi30(void);
extern uint32_t w15_is_col_changed(const uint8_t *p_b, const uint8_t *p_a);
extern uint32_t w15_get_camcore_head(const uint8_t *req);
extern uint32_t w15_get_camcore_zaf(const uint8_t *req);

static void write_delta1(uint32_t va, uint32_t word_idx, uint32_t val) {
    uint32_t *p = (uint32_t *)host_mem_ptr(va);
    p[0] = 1u;
    p[1] = word_idx;
    p[2] = val;
}

static void reset_orig_dp(uint8_t is_pal) {
    uint32_t *dp = (uint32_t *)host_mem_ptr(g_orig_dp_va);
    memset(dp, 0, 0x48u);
    dp[0]  = 0x00deac48u;
    dp[1]  = 30u;
    dp[2]  = 0x00de99d4u;
    ((uint8_t *)dp)[0x0cu] = is_pal;
    dp[4]  = 0x01221000u;
    dp[5]  = 0x00de9a4cu;
    dp[6]  = 0x00ee01d2u;
    dp[7]  = 0x00dea8d4u;
    dp[8]  = 0x00ee0abeu;
    dp[9]  = 0x00de9ca4u;
    dp[10] = 0x00de9fecu;
    dp[11] = 0x00dea154u;
    dp[12] = 0x00dea424u;
    dp[13] = 0x00ee01d6u;
    dp[14] = 0x00ee064au;
    dp[15] = 0x00dea6f4u;
    dp[16] = 0x00deac1cu;
    dp[17] = 0x00ee0c62u;
}

static void clear_w15_ram(void) {
    memset(host_mem_ptr(0x00117000u), 0, 0x00123000u - 0x00117000u);
    memset(spi_shadow_buf, 0, sizeof(spi_shadow_buf));
    g_build_rec_calls = 0;
    struct w15_drv_cfg *cfg = (struct w15_drv_cfg *)host_mem_ptr(W15_ADDR_CFG);
    static const struct w15_tbl_desc k_tbls[11] = {
        { 0x0080u,  5, 20 }, { 0x0300u,  7, 28 }, { 0x0680u,  8, 14 },
        { 0x0840u,  9, 28 }, { 0x0bc0u, 10, 12 }, { 0x0d40u, 11, 24 },
        { 0x1040u, 12, 24 }, { 0x1340u, 13, 38 }, { 0x1800u, 14, 38 },
        { 0x1cc0u, 15, 16 }, { 0x1ec0u, 17, 20 },
    };
    memcpy(cfg->tbls, k_tbls, sizeof(k_tbls));
    /* Static DfeCoreCtrl entry30 pre-populated by build_modes_b_c_base.py @ W15_ADDR_DFE_ENTRY30 */
    uint32_t *de = (uint32_t *)host_mem_ptr(W15_ADDR_DFE_ENTRY30);
    de[0] = W15_ADDR_REC30;
    de[1] = W15_ADDR_REC30 + 0x24u;
    de[2] = W15_ADDR_REC30 + 0xf0u;
    de[3] = W15_ADDR_REC30 + 0x15cu;
    de[4] = 0x00ecb40au;
    de[5] = 0x01000000u;
}

static void check_dfe_entry(const uint32_t *de) {
    CHECK(de[0] == W15_ADDR_REC30);
    CHECK(de[1] == W15_ADDR_REC30 + 0x24u);
    CHECK(de[2] == W15_ADDR_REC30 + 0xf0u);
    CHECK(de[3] == W15_ADDR_REC30 + 0x15cu);
    CHECK(de[4] == 0x00ecb40au);
    CHECK(de[5] == 0x01000000u);
    CHECK(host_mem_ptr(W15_ADDR_REC30)[0x118u] == g_imx_667);
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    CHECK(f != NULL);
    CHECK(fread(vmem, 1, 18090880u, f) == 18090880u);
    fclose(f);

    /* ---------- Test 1: Mode B (PAL-only dual-core + DfeCoreCtrl!) ---------- */
    clear_w15_ram();
    reset_orig_dp(0u); /* NTSC first */
    struct w15_drv_cfg *cfg = (struct w15_drv_cfg *)host_mem_ptr(W15_ADDR_CFG);
    cfg->kind = W15_KIND_MODE_B;
    cfg->is_dual_core = 1u;
    cfg->alias_idx = 9u;
    cfg->num_profiles = 1u;
    cfg->prof[0].spi_col_va = W15_ADDR_SPI_BASE;
    cfg->prof[0].row_bundle_va = W15_ADDR_BUNDLES;
    cfg->prof[0].cc_base_l = 0x00d57c18u;
    cfg->prof[0].cc_delta_l = W15_ADDR_DELTAS;
    cfg->prof[0].cc_base_r = 0x00d587d0u;
    cfg->prof[0].cc_delta_r = W15_ADDR_DELTAS + 16u;
    cfg->prof[0].zaf_base_norm = 0x00d6bd60u;
    cfg->prof[0].zaf_delta_norm = W15_ADDR_DELTAS + 32u;
    cfg->prof[0].zaf_base_alt = 0x00d6bfd0u;
    cfg->prof[0].zaf_delta_alt = W15_ADDR_DELTAS + 48u;
    cfg->prof[0].zpd_opb_idx = 3u;
    write_delta1(W15_ADDR_DELTAS,       0x95cu / 4u, 0x03ae0101u);
    write_delta1(W15_ADDR_DELTAS + 16u, 0x95cu / 4u, 0x03ae0101u);
    write_delta1(W15_ADDR_DELTAS + 32u, 0x00cu / 4u, (57u << 16) | 0x0dc0u);
    write_delta1(W15_ADDR_DELTAS + 48u, 0x00cu / 4u, (114u << 16) | 0x0dc0u);

    CHECK(w15_should_override_ff() == 0u);
    CHECK(w15_dfe_ptr() == NULL);
    uint32_t dfe_out[6] = {0};
    CHECK(w15_dfe_get((uint8_t *)dfe_out) == 1u);

    reset_orig_dp(1u);
    CHECK(w15_should_override_ff() == 1u);
    *(uint32_t *)host_mem_ptr(W15_ADDR_REG) = W15_REG_OFF;
    CHECK(w15_should_override_ff() == 0u);
    CHECK(w15_dfe_ptr() == NULL);
    *(uint32_t *)host_mem_ptr(W15_ADDR_REG) = 0u;
    CHECK(w15_should_override_ff() == 1u);

    /* DfeCoreCtrl resolves 0x0820 directly & builds rec30 + rec30[0x118]! */
    const uint32_t *de = (const uint32_t *)w15_dfe_ptr();
    CHECK(de == (const uint32_t *)host_mem_ptr(W15_ADDR_DFE_ENTRY30));
    check_dfe_entry(de);
    CHECK(w15_dfe_get((uint8_t *)dfe_out) == 0u);
    check_dfe_entry(dfe_out);
    CHECK(g_build_rec_calls == 1 && g_last_build_is_pal == 1u);

    uint32_t *orig_dp = (uint32_t *)host_mem_ptr(g_orig_dp_va);
    void *r30 = w15_get_rec30(orig_dp);
    CHECK(r30 == host_mem_ptr(W15_ADDR_REC30));
    CHECK(orig_dp[1] == 30u);
    CHECK(g_build_rec_calls == 1); /* cached! */

    uint8_t req[16];
    memset(req, 0, sizeof(req));
    *(uint32_t *)(req + 0) = 0x0820u;
    *(uint32_t *)(req + 8) = 0x0eu;
    CHECK(w15_get_camcore_head(req) == W15_ADDR_CC_HEAD_L);
    CHECK(*(uint32_t *)host_mem_ptr(W15_ADDR_CC_HEAD_L + 0x95cu) == 0x03ae0101u);
    *(uint32_t *)(req + 8) = 0x1au;
    CHECK(w15_get_camcore_head(req) == W15_ADDR_CC_HEAD_R);
    CHECK(*(uint32_t *)host_mem_ptr(W15_ADDR_CC_HEAD_R + 0x95cu) == 0x03ae0101u);
    *(uint32_t *)(req + 8) = 3u;
    CHECK(w15_get_camcore_head(req) == 0u);
    req[0x0au] = 0u;
    CHECK(w15_get_camcore_zaf(req) == W15_ADDR_CC_ZAF_NORM);
    CHECK(*(uint32_t *)host_mem_ptr(W15_ADDR_CC_ZAF_NORM + 0x0cu) == ((57u << 16) | 0x0dc0u));
    req[0x0au] = 1u;
    CHECK(w15_get_camcore_zaf(req) == W15_ADDR_CC_ZAF_ALT);
    CHECK(*(uint32_t *)host_mem_ptr(W15_ADDR_CC_ZAF_ALT + 0x0cu) == ((114u << 16) | 0x0dc0u));

    /* ---------- Test 2: Mode C (3-profile runtime switching + SPI + ZpdOpb + DfeCoreCtrl) ---------- */
    clear_w15_ram();
    reset_orig_dp(0u);
    cfg->kind = W15_KIND_MODE_C;
    cfg->is_dual_core = 0u;
    cfg->alias_idx = 23u;
    cfg->num_profiles = 3u;
    cfg->base_delta_l = W15_ADDR_DELTAS;
    for (uint32_t p = 0; p < 3; p++) {
        cfg->prof[p].spi_col_va = W15_ADDR_SPI_BASE + p * 144u;
        memset(host_mem_ptr(cfg->prof[p].spi_col_va), (int)(0xa0u + p), 129u);
        cfg->prof[p].row_bundle_va = W15_ADDR_BUNDLES + p * sizeof(struct w15_row_bundle);
        struct w15_row_bundle *rb = (struct w15_row_bundle *)host_mem_ptr(cfg->prof[p].row_bundle_va);
        *(uint32_t *)rb->ntsc_hv = 356u + p;
        *(uint32_t *)rb->pal_hv  = 400u + p;
        cfg->prof[p].cc_base_l = 0x00d5aaf8u;
    }
    cfg->prof[0].cc_delta_l = 0u;
    cfg->prof[0].zaf_base_norm = 0x00d6c240u; cfg->prof[0].zaf_delta_norm = 0u;
    cfg->prof[0].zaf_base_alt  = 0x00d6c4b0u; cfg->prof[0].zaf_delta_alt  = 0u;
    cfg->prof[0].zpd_opb_idx = 4u;

    cfg->prof[1].cc_delta_l = W15_ADDR_DELTAS + 16u;
    cfg->prof[1].zaf_base_norm = 0x00d6cc00u; cfg->prof[1].zaf_delta_norm = W15_ADDR_DELTAS + 48u;
    cfg->prof[1].zaf_base_alt  = 0x00d6ce70u; cfg->prof[1].zaf_delta_alt  = W15_ADDR_DELTAS + 48u;
    cfg->prof[1].zpd_opb_idx = 2u;

    cfg->prof[2].cc_delta_l = W15_ADDR_DELTAS + 32u;
    cfg->prof[2].zaf_base_norm = 0x00d6d0e0u; cfg->prof[2].zaf_delta_norm = W15_ADDR_DELTAS + 48u;
    cfg->prof[2].zaf_base_alt  = 0x00d6d350u; cfg->prof[2].zaf_delta_alt  = W15_ADDR_DELTAS + 48u;
    cfg->prof[2].zpd_opb_idx = 6u;

    write_delta1(W15_ADDR_DELTAS,       0x014u / 4u, (1968u << 16) | 3504u);
    write_delta1(W15_ADDR_DELTAS + 16u, 0x014u / 4u, (2336u << 16) | 3504u);
    write_delta1(W15_ADDR_DELTAS + 32u, 0x014u / 4u, (1488u << 16) | 3504u);
    write_delta1(W15_ADDR_DELTAS + 48u, 0x074u / 4u, 0x00000100u);

    orig_dp = (uint32_t *)host_mem_ptr(g_orig_dp_va);
    CHECK(*(uint32_t *)w15_get_hv30(orig_dp) == 356u);
    CHECK(((uint16_t *)host_mem_ptr(W15_ADDR_ZPD_OPB))[31 * 4 + 2] == 4u);
    check_dfe_entry((const uint32_t *)w15_dfe_ptr());
    memset(req, 0, sizeof(req));
    *(uint32_t *)(req + 8) = 3u;
    CHECK(w15_get_camcore_head(req) == W15_ADDR_CC_HEAD_L);
    CHECK(*(uint32_t *)host_mem_ptr(W15_ADDR_CC_HEAD_L + 0x014u) == ((1968u << 16) | 3504u));
    req[0x0au] = 0u; CHECK(w15_get_camcore_zaf(req) == 0x00d6c240u);
    req[0x0au] = 1u; CHECK(w15_get_camcore_zaf(req) == 0x00d6c4b0u);
    req[0x0au] = 0u;

    uint8_t i30 = 30u, i23 = 23u;
    CHECK(w15_is_col_changed(&i30, &i23) == 1u);
    w15_write_spi30();
    CHECK(spi_shadow_buf[0x011f82d6u - 0x011f8000u] == 0xa0u);
    CHECK(w15_is_col_changed(&i30, &i30) == 0u);

    *(uint32_t *)host_mem_ptr(W15_ADDR_REG) = W15_REG_3X2;
    CHECK(w15_is_col_changed(&i30, &i30) == 1u);
    w15_write_spi30();
    CHECK(spi_shadow_buf[0x011f82d6u - 0x011f8000u] == 0xa1u);
    CHECK(*(uint32_t *)w15_get_hv30(orig_dp) == 357u);
    CHECK(((uint16_t *)host_mem_ptr(W15_ADDR_ZPD_OPB))[31 * 4 + 2] == 2u);
    CHECK(w15_get_camcore_head(req) == W15_ADDR_CC_HEAD_L);
    CHECK(*(uint32_t *)host_mem_ptr(W15_ADDR_CC_HEAD_L + 0x014u) == ((2336u << 16) | 3504u));
    req[0x0au] = 0u; CHECK(w15_get_camcore_zaf(req) == W15_ADDR_CC_ZAF_NORM);

    *(uint32_t *)host_mem_ptr(W15_ADDR_REG) = W15_REG_241;
    reset_orig_dp(1u);
    CHECK(*(uint32_t *)w15_get_hv30(orig_dp) == 402u);
    CHECK(((uint16_t *)host_mem_ptr(W15_ADDR_ZPD_OPB))[31 * 4 + 2] == 6u);
    CHECK(w15_get_camcore_head(req) == W15_ADDR_CC_HEAD_L);
    CHECK(*(uint32_t *)host_mem_ptr(W15_ADDR_CC_HEAD_L + 0x014u) == ((1488u << 16) | 3504u));

    /* ---------- Test 3: Control Baseline (verbatim 0x0b20 ROM pointers + DfeCoreCtrl!) ---------- */
    clear_w15_ram();
    reset_orig_dp(0u);
    cfg->kind = W15_KIND_BASELINE;
    cfg->is_dual_core = 0u;
    cfg->alias_idx = 12u;
    cfg->num_profiles = 1u;
    cfg->base_delta_l = 0u;
    cfg->prof[0].row_bundle_va = W15_ADDR_BUNDLES;
    cfg->prof[0].cc_base_l = 0x00d5aaf8u; cfg->prof[0].cc_delta_l = 0u;
    cfg->prof[0].zaf_base_norm = 0x00d6c240u; cfg->prof[0].zaf_delta_norm = 0u;
    cfg->prof[0].zaf_base_alt  = 0x00d6c4b0u; cfg->prof[0].zaf_delta_alt  = 0u;
    cfg->prof[0].zpd_opb_idx = 4u;
    CHECK(w15_get_camcore_head(req) == 0x00d5aaf8u);
    req[0x0au] = 0u; CHECK(w15_get_camcore_zaf(req) == 0x00d6c240u);
    req[0x0au] = 1u; CHECK(w15_get_camcore_zaf(req) == 0x00d6c4b0u);
    req[0x0au] = 0u;
    CHECK(w15_dfe_get((uint8_t *)dfe_out) == 0u);
    check_dfe_entry(dfe_out);

    printf("ALL WAVE 15.1 0x0820 DRIVER HOST TESTS PASSED: ModeB + ModeC + Baseline + DfeCoreCtrl + 8B-Aligned Deltas!\n");
    return 0;
}
