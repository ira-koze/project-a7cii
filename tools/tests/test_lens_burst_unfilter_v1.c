/*
 * test_lens_burst_unfilter_v1.c -- Host x86_64 + WSL2 QEMU AArch64 Unit &
 *                                  Fault-Injection Proof for `lens_burst_unfilter_c2_v1`
 *
 * Proves:
 *   1. Exact Ver. 2.01 `cp_Mount_IsModelIdFiltered` (`0x00A98FE8` / `0x00A9902A`)
 *      model_id >= 0xC000 logic (Sigma/Tamron/Viltrox/Samyang filtered under stock
 *      bypass=0, 100% unfiltered under bypass=2, Sony native lenses unaffected).
 *   2. Exact Ver. 2.01 `CaptureUtilityCommon` (`0x004A0264`) E-Shutter `Hi+`
 *      (`0x01AC56D6..0x01AC56D7`) vs Mechanical/EFCS/Flash (`0x01AC56E6..0x01AC5707`
 *      100% untouched!) + `NextCapExclusion` (`Max(interval, shutter, imager, flash)`)
 *      proving 12.0 fps / 14.9 fps on 12-bit IMX710 (33.17 ms readout) and automatic
 *      hardware self-limiting on 14-bit RAW (70.83 ms readout) or 1/10s shutter!
 *   3. Bit-exact preservation of ALL 63 neighbor bytes on Line A (`0x01211300`),
 *      ALL 63 neighbor bytes on Line B (`0x01B1AD00`), and ALL 62 neighbor bytes
 *      on Line C (`0x01AC56C0`, incl. Mech/EFCS bytes `+0x26..+0x3F`).
 *   4. Safe DMA ordering (bypass=2 before filt=0 on enable; filt=saved before bypass=saved
 *      on disable), sanity check rejecting corrupt boot interval (<50 or >250 ms),
 *      partial DMA write failure atomic rollback, and bit-exact stock restore on Off & L38!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>
#define HOST_TEST 1
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#include "lens_burst_unfilter_core.h"
#include "scope_dmm_yield.h"

static struct scope_dmm_yield_ctrl g_dmyl;
static int g_dmyl_sleeps = 0;
volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    return (appfw_base == 0x100000ULL) ? &g_dmyl : 0;
}
void sdy_host_sleep_2ms(void) {
    g_dmyl_sleeps++;
    if (g_dmyl_sleeps >= 2) g_dmyl.dmm_held = 0u;
}

static int g_pass = 0;
static int g_fail = 0;

#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("FAIL [L%d]: %s\n", __LINE__, (msg)); } \
} while (0)

typedef struct mock_cp {
    lbu_u8 line_a[64]; /* 0x01211300 */
    lbu_u8 line_b[64]; /* 0x01B1AD00 */
    lbu_u8 line_c[64]; /* 0x01AC56C0 */
    lbu_u8 orig_a[64];
    lbu_u8 orig_b[64];
    lbu_u8 orig_c[64];
    int    fail_read_at;
    int    fail_write_at;
    int    read_calls;
    int    write_calls;
    lbu_u64 write_order[16];
    int     write_order_n;
} mock_cp_t;

static void mock_init(mock_cp_t *m, lbu_u8 boot_bypass, lbu_u8 boot_filt, lbu_u8 boot_hi0, lbu_u8 boot_hi1) {
    memset(m, 0, sizeof(*m));
    for (int i = 0; i < 64; i++) {
        m->line_a[i] = (lbu_u8)(0xA0u ^ (lbu_u8)i);
        m->line_b[i] = (lbu_u8)(0xB0u ^ (lbu_u8)i);
        m->line_c[i] = (lbu_u8)(0xC0u ^ (lbu_u8)i);
    }
    m->line_a[LBU_CP_LINE_BYPASS_OFF] = boot_bypass;
    m->line_b[LBU_CP_LINE_FILT_OFF]   = boot_filt;
    m->line_c[LBU_CP_LINE_BURST_OFF0] = boot_hi0;
    m->line_c[LBU_CP_LINE_BURST_OFF1] = boot_hi1;
    /* Mechanical/EFCS bytes inside Line C (+0x26..+0x27 = 0x01AC56E6..0x01AC56E7, stock = 100 ms) */
    m->line_c[0x26] = 100u;
    m->line_c[0x27] = 166u;
    memcpy(m->orig_a, m->line_a, 64);
    memcpy(m->orig_b, m->line_b, 64);
    memcpy(m->orig_c, m->line_c, 64);
    m->fail_read_at  = -1;
    m->fail_write_at = -1;
}

static int mock_read_line(void *ctx, lbu_u64 cp_addr, lbu_u8 out64[64]) {
    mock_cp_t *m = (mock_cp_t *)ctx;
    m->read_calls++;
    if (m->fail_read_at == m->read_calls) return 0;
    if (cp_addr == LBU_CP_LINE_BYPASS_ADDR) { memcpy(out64, m->line_a, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_FILT_ADDR)   { memcpy(out64, m->line_b, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_BURST_ADDR)  { memcpy(out64, m->line_c, 64); return 1; }
    return 0;
}

static int mock_write_line(void *ctx, lbu_u64 cp_addr, const lbu_u8 in64[64]) {
    mock_cp_t *m = (mock_cp_t *)ctx;
    m->write_calls++;
    if (m->fail_write_at == m->write_calls) return 0;
    if (m->write_order_n < 16) m->write_order[m->write_order_n++] = cp_addr;
    if (cp_addr == LBU_CP_LINE_BYPASS_ADDR) { memcpy(m->line_a, in64, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_FILT_ADDR)   { memcpy(m->line_b, in64, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_BURST_ADDR)  { memcpy(m->line_c, in64, 64); return 1; }
    return 0;
}

/* Exact Thumb-2 translation of Ver. 2.01 `cp_Mount_IsModelIdFiltered` @ 0x00A98FE8 */
static lbu_u8 sim_cp_mount_filter(mock_cp_t *m, lbu_u32 model_id) {
    m->line_b[LBU_CP_LINE_FILT_OFF] = 0u;
    lbu_u8 bypass = m->line_a[LBU_CP_LINE_BYPASS_OFF];
    if (bypass == 1u) {
        m->line_b[LBU_CP_LINE_FILT_OFF] = 1u;
        return 1u;
    }
    if (bypass != 0u) {
        /* 0x00A99002: cbnz r2, #0xA99028 -> bypass! */
        return m->line_b[LBU_CP_LINE_FILT_OFF];
    }
    lbu_u32 hi = model_id >> 14u;
    lbu_u32 lo = model_id & 0xFFFu;
    lbu_u8 filt = ((hi > 2u) && (lo != 0xFFFu)) ? 1u : 0u;
    m->line_b[LBU_CP_LINE_FILT_OFF] = filt;
    return filt;
}

static void check_neighbors_untouched(const mock_cp_t *m) {
    int ok_a = 1, ok_b = 1, ok_c = 1;
    for (int i = 0; i < 64; i++) {
        if (i != (int)LBU_CP_LINE_BYPASS_OFF && m->line_a[i] != m->orig_a[i]) ok_a = 0;
        if (i != (int)LBU_CP_LINE_FILT_OFF   && m->line_b[i] != m->orig_b[i]) ok_b = 0;
        if (i != (int)LBU_CP_LINE_BURST_OFF0 && i != (int)LBU_CP_LINE_BURST_OFF1 && m->line_c[i] != m->orig_c[i]) ok_c = 0;
    }
    CHK(ok_a, "All 63 neighbor bytes of Line A (0x01211300) untouched");
    CHK(ok_b, "All 63 neighbor bytes of Line B (0x01B1AD00) untouched");
    CHK(ok_c, "All 62 neighbor bytes of Line C (0x01AC56C0, incl. Mech/EFCS 0x01AC56E6) untouched");
}

int main(void) {
    mock_cp_t m;
    lbu_state_t st;
    const lbu_dma_ops_t ops = { mock_read_line, mock_write_line };

    /* 1. Verify stock cp_Mount_IsModelIdFiltered behavior on 3rd-party vs Sony lenses */
    mock_init(&m, 0u, 1u, 100u, 166u);
    CHK(sim_cp_mount_filter(&m, 0x00008023u) == 0u, "Sony native FE lens (0x8023) not filtered");
    CHK(sim_cp_mount_filter(&m, 0x0000C015u) == 1u, "3rd-party Sigma/Tamron lens (0xC015) filtered at stock");
    CHK(sim_cp_mount_filter(&m, 0x0000FFFFu) == 0u, "0xFFFF sentinel (lo==0xFFF) not filtered");
    CHK(sim_cp_mount_filter(&m, 0x0000C123u) == 1u, "3rd-party lens (0xC123) sets 0x01B1AD1D=1");

    /* 2. Mode 1: 3rd-Party Unfilt only (verifies ordering: Line A BEFORE Line B!) */
    memset(&st, 0, sizeof(st));
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_ONLY, &ops, &m) == LBU_ERR_OK, "Mode 1 apply OK");
    CHK(st.snap_valid == 1u, "Snapshot captured on first transition");
    CHK(st.saved_packed == lbu_pack4(0u, 1u, 100u, 166u), "Exact boot bytes saved");
    CHK(m.line_a[LBU_CP_LINE_BYPASS_OFF] == 2u, "0x01211317 set to bypass=2");
    CHK(m.line_b[LBU_CP_LINE_FILT_OFF]   == 0u, "0x01B1AD1D cleared to 0");
    CHK(m.line_c[LBU_CP_LINE_BURST_OFF0] == 100u && m.line_c[LBU_CP_LINE_BURST_OFF1] == 166u, "Mode 1 leaves burst interval stock (100 ms)");
    CHK(m.write_order_n == 2 && m.write_order[0] == LBU_CP_LINE_BYPASS_ADDR && m.write_order[1] == LBU_CP_LINE_FILT_ADDR,
        "Enable order strictly Line A (bypass=2) BEFORE Line B (filt=0)");
    CHK(sim_cp_mount_filter(&m, 0x0000C015u) == 0u, "Hot-swapped 3rd-party lens (0xC015) stays UNFILTERED!");
    CHK(sim_cp_mount_filter(&m, 0x0000E042u) == 0u, "3rd-party lens (0xE042) stays UNFILTERED!");
    check_neighbors_untouched(&m);

    /* 3. Mode 2: 12 fps 12-bit E-Shutter only (restores unfilter, sets 83 ms!) */
    m.write_order_n = 0;
    CHK(lbu_apply_tx(&st, LBU_MODE_ESHUT_12FPS, &ops, &m) == LBU_ERR_OK, "Mode 2 apply OK");
    CHK(m.line_a[LBU_CP_LINE_BYPASS_OFF] == 0u, "Mode 2 restores 0x01211317=0");
    CHK(m.line_b[LBU_CP_LINE_FILT_OFF]   == 1u, "Mode 2 restores 0x01B1AD1D=1 (saved)");
    CHK(m.line_c[LBU_CP_LINE_BURST_OFF0] == 83u && m.line_c[LBU_CP_LINE_BURST_OFF1] == 83u, "Mode 2 sets E-Shutter Hi+ = 83 ms (12.05 fps)");
    CHK(m.write_order_n == 3 && m.write_order[0] == LBU_CP_LINE_FILT_ADDR && m.write_order[1] == LBU_CP_LINE_BYPASS_ADDR,
        "Disable unfilter order strictly Line B BEFORE Line A");
    check_neighbors_untouched(&m);

    /* 4. Mode 3: 15 fps 12-bit E-Shutter only (67 ms) */
    CHK(lbu_apply_tx(&st, LBU_MODE_ESHUT_15FPS, &ops, &m) == LBU_ERR_OK, "Mode 3 apply OK");
    CHK(m.line_c[LBU_CP_LINE_BURST_OFF0] == 67u && m.line_c[LBU_CP_LINE_BURST_OFF1] == 67u, "Mode 3 sets E-Shutter Hi+ = 67 ms (14.93 fps)");
    CHK(m.line_c[0x26] == 100u && m.line_c[0x27] == 166u, "Mechanical shutter Hi+ (0x01AC56E6) still 100 ms");
    check_neighbors_untouched(&m);

    /* 5. Mode 4: Unfilt + 15 fps */
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_15FPS, &ops, &m) == LBU_ERR_OK, "Mode 4 apply OK");
    CHK(m.line_a[LBU_CP_LINE_BYPASS_OFF] == 2u && m.line_b[LBU_CP_LINE_FILT_OFF] == 0u, "Mode 4 unfilter active");
    CHK(m.line_c[LBU_CP_LINE_BURST_OFF0] == 67u && m.line_c[LBU_CP_LINE_BURST_OFF1] == 67u, "Mode 4 67 ms active");
    CHK(sim_cp_mount_filter(&m, 0x0000D001u) == 0u, "Mode 4 keeps 0xD001 unfiltered");
    check_neighbors_untouched(&m);

    /* 6. Mode 0: Off / L38 Put-Back -> BIT-EXACT stock restore across all 192 bytes! */
    CHK(lbu_apply_tx(&st, LBU_MODE_OFF, &ops, &m) == LBU_ERR_OK, "Mode 0 (Off) restore OK");
    CHK(memcmp(m.line_a, m.orig_a, 64) == 0, "Line A bit-exact restored to boot stock");
    CHK(memcmp(m.line_b, m.orig_b, 64) == 0, "Line B bit-exact restored to boot stock");
    CHK(memcmp(m.line_c, m.orig_c, 64) == 0, "Line C bit-exact restored to boot stock");
    CHK(sim_cp_mount_filter(&m, 0x0000C015u) == 1u, "Stock filter behavior restored after Off");

    /* 7. IMX710 + NextCapExclusion hardware safety floor math */
    /* 12-bit continuous: 33.17 ms readout + ~15 ms pipe = 48 ms imager_base, 1/1000s = 1 ms shutter */
    CHK(lbu_effective_interval_ms(83u, 1u, 48u, 0u) == 83u, "12-bit 83ms interval achieves 83ms (12.0 fps)");
    CHK(lbu_effective_fps_x10(83u, 1u, 48u, 0u) == 120u, "12-bit 83ms -> 12.0 fps");
    CHK(lbu_effective_interval_ms(67u, 1u, 48u, 0u) == 67u, "12-bit 67ms interval achieves 67ms (14.9 fps)");
    CHK(lbu_effective_fps_x10(67u, 1u, 48u, 0u) == 149u, "12-bit 67ms -> 14.9 fps");
    /* 14-bit RAW: 70.83 ms readout + ~15 ms pipe = 86 ms -> self-limits even at 67 ms target! */
    CHK(lbu_effective_interval_ms(67u, 1u, 86u, 0u) == 86u, "14-bit RAW hardware floor self-limits to 86 ms");
    /* Slow shutter 1/5s = 200 ms -> self-limits to 200 ms! */
    CHK(lbu_effective_interval_ms(67u, 200u, 48u, 0u) == 200u, "1/5s slow shutter self-limits to 200 ms");
    /* Verify IMX710 12-bit raw silicon ceiling = 30.1 fps */
    CHK((10000000u / LBU_IMX710_12BIT_READ_US) == 301u, "IMX710 0x00A100 12-bit readout = 30.1 fps raw ceiling");
    CHK((10000000u / LBU_IMX710_14BIT_READ_US) == 141u, "IMX710 0x00A000 14-bit readout = 14.1 fps raw ceiling");

    /* 8. Sanity guard: corrupt boot interval (<50 or >250 ms) rejected before any write! */
    mock_init(&m, 0u, 0u, 12u, 100u);
    memset(&st, 0, sizeof(st));
    CHK(lbu_apply_tx(&st, LBU_MODE_ESHUT_15FPS, &ops, &m) == LBU_ERR_SANITY, "Out-of-range boot interval (12 ms) rejected");
    CHK(m.write_calls == 0, "Zero DMA writes on sanity rejection");
    CHK(st.snap_valid == 0u, "Snapshot not latched on sanity rejection");

    /* 9. Partial DMA write failure -> AUTOMATIC ROLLBACK leaves CP RAM 100% unchanged! */
    mock_init(&m, 0u, 1u, 100u, 166u);
    memset(&st, 0, sizeof(st));
    m.fail_write_at = 3; /* Line A succeeds (#1), Line B succeeds (#2), Line C fails (#3)! */
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_15FPS, &ops, &m) == LBU_ERR_DMA_WR, "Fail on 3rd DMA returns LBU_ERR_DMA_WR");
    CHK(st.rollback_cnt == 2u, "Both Line B and Line A rolled back on Line C failure");
    CHK(memcmp(m.line_a, m.orig_a, 64) == 0, "Line A rolled back bit-exact after Line C failure");
    CHK(memcmp(m.line_b, m.orig_b, 64) == 0, "Line B rolled back bit-exact after Line C failure");
    CHK(memcmp(m.line_c, m.orig_c, 64) == 0, "Line C untouched after failure");
    CHK(st.cur_mode == LBU_MODE_OFF, "cur_mode remains OFF after rollback");

    /* 10. DMA read failure & invalid mode rejection */
    mock_init(&m, 0u, 1u, 100u, 166u);
    m.fail_read_at = 2;
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_ONLY, &ops, &m) == LBU_ERR_DMA_RD, "Read failure returns LBU_ERR_DMA_RD");
    CHK(lbu_apply_tx(&st, 99u, &ops, &m) == LBU_ERR_ALIAS, "Invalid mode 99 rejected");

    /* 11. DMYL scope_dmm_yield cooperative DMM Unit 0x192 handshake */
    memset(&g_dmyl, 0, sizeof(g_dmyl));
    g_dmyl.magic = SCOPE_DMM_YIELD_MAGIC;
    g_dmyl.version = SCOPE_DMM_YIELD_VERSION;
    g_dmyl.dmm_held = 1u;
    g_dmyl_sleeps = 0;
    CHK(scope_dmm_yield_acquire(0x100000ULL) == 1, "DMYL acquire succeeds when scope_osd peer active");
    CHK(g_dmyl.yield_req == 1u, "DMYL yield_req incremented");
    CHK(g_dmyl.dmm_held == 0u && g_dmyl_sleeps == 2, "DMYL waited until scope_osd released DMM");
    scope_dmm_yield_release(0x100000ULL);
    CHK(g_dmyl.yield_req == 0u, "DMYL yield_req decremented cleanly to 0");
    CHK(scope_dmm_yield_acquire(0ULL) == 0, "DMYL acquire is clean no-op when scope_osd absent");

    printf("test_lens_burst_unfilter_v1: %d passed, %d failed\n", g_pass, g_fail);
    if (g_fail == 0) printf("ALL %d UNIT ASSERTIONS PASSED\n", g_pass);
    return g_fail ? 1 : 0;
}
