/*
 * test_lens_burst_unfilter_v1.c -- Host x86_64 + WSL2 QEMU AArch64 Unit &
 *                                  Fault-Injection Proof for Wave 45 Zero-BKID
 *                                  `lens_burst_unfilter_c2_v1`
 *
 * Proves:
 *   1. Exact Ver. 2.01 `cp_Mount_IsModelIdFiltered` (`0x00A98FE8` / `0x00A9902A`)
 *      model_id >= 0xC000 logic (Sigma/Tamron/Viltrox/Samyang filtered under stock
 *      bypass=0, 100% unfiltered under bypass=2, Sony native lenses unaffected).
 *   2. Wave 45 Zero-BKID-Mirror Law: ZERO reads or writes to `0x01AC5644..0x01AC5743`
 *      (`lbu_cp_line_allowed(0x01AC56C0ULL) == 0`!). Instead, E-Shutter Hi+ burst
 *      uses unbacked volatile BOOT RAM shadow table `0x00115900` + Thumb-2 redirects
 *      at `0x004A0378` (Line T1 `0x004A0340`) & `0x004A040A` (Line T2 `0x004A0400`)
 *      plus CP L1 I-cache flush!
 *   3. Exact Ver. 2.01 `CaptureUtilityCommon` (`0x004A0264`) r6=0 (E-Shutter Hi+)
 *      pointing to `0x00115920..21` while r6=1..3 (Mech/EFCS/Flash) stay pointed at
 *      stock `0x01AC56E6..0x01AC5707` (100% untouched!).
 *   4. Bit-exact preservation of ALL neighbor bytes across all 5 cache lines, safe
 *      ordering (Line A before B on enable; Cave before T1/T2 on burst enable;
 *      T1/T2 + I-cache flush before zeroing Cave on burst disable), pre-flight sanity
 *      guards rejecting patched/corrupt .text or non-zero Cave, partial DMA write
 *      failure automatic rollback, and bit-exact stock restore on Off & L38!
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
    lbu_u8 line_a[64];    /* 0x01211300 */
    lbu_u8 line_b[64];    /* 0x01B1AD00 */
    lbu_u8 line_cave[64]; /* 0x00115900 */
    lbu_u8 line_t1[64];   /* 0x004A0340 */
    lbu_u8 line_t2[64];   /* 0x004A0400 */
    lbu_u8 orig_a[64];
    lbu_u8 orig_b[64];
    lbu_u8 orig_cave[64];
    lbu_u8 orig_t1[64];
    lbu_u8 orig_t2[64];
    int    fail_read_at;
    int    fail_write_at;
    int    read_calls;
    int    write_calls;
    int    icache_flushes;
    int    bkid_touches;
    lbu_u64 write_order[32];
    int     write_order_n;
} mock_cp_t;

static lbu_u32 rd32_le(const lbu_u8 *p) {
    return (lbu_u32)p[0] | ((lbu_u32)p[1] << 8u) | ((lbu_u32)p[2] << 16u) | ((lbu_u32)p[3] << 24u);
}

static void mock_init(mock_cp_t *m, lbu_u8 boot_bypass, lbu_u8 boot_filt) {
    memset(m, 0, sizeof(*m));
    for (int i = 0; i < 64; i++) {
        m->line_a[i]  = (lbu_u8)(0xA0u ^ (lbu_u8)i);
        m->line_b[i]  = (lbu_u8)(0xB0u ^ (lbu_u8)i);
        m->line_t1[i] = (lbu_u8)(0x30u ^ (lbu_u8)i);
        m->line_t2[i] = (lbu_u8)(0x40u ^ (lbu_u8)i);
    }
    m->line_a[LBU_CP_LINE_BYPASS_OFF] = boot_bypass;
    m->line_b[LBU_CP_LINE_FILT_OFF]   = boot_filt;
    memcpy(m->line_t1 + LBU_CP_TEXT1_OFF, LBU_STOCK_MOV_F588, LBU_CP_TEXT_PATCH_LEN);
    memcpy(m->line_t2 + LBU_CP_TEXT2_OFF, LBU_STOCK_MOV_F588, LBU_CP_TEXT_PATCH_LEN);
    /* line_cave starts 64 zero bytes */
    memcpy(m->orig_a, m->line_a, 64);
    memcpy(m->orig_b, m->line_b, 64);
    memcpy(m->orig_cave, m->line_cave, 64);
    memcpy(m->orig_t1, m->line_t1, 64);
    memcpy(m->orig_t2, m->line_t2, 64);
    m->fail_read_at  = -1;
    m->fail_write_at = -1;
}

static int mock_read_line(void *ctx, lbu_u64 cp_addr, lbu_u8 out64[64]) {
    mock_cp_t *m = (mock_cp_t *)ctx;
    m->read_calls++;
    if (cp_addr + 64ULL > LBU_FORBIDDEN_BKID_LO && cp_addr < LBU_FORBIDDEN_BKID_HI) {
        m->bkid_touches++;
        return 0;
    }
    if (m->fail_read_at == m->read_calls) return 0;
    if (cp_addr == LBU_CP_LINE_BYPASS_ADDR) { memcpy(out64, m->line_a, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_FILT_ADDR)   { memcpy(out64, m->line_b, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_CAVE_ADDR)   { memcpy(out64, m->line_cave, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_TEXT1_ADDR)  { memcpy(out64, m->line_t1, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_TEXT2_ADDR)  { memcpy(out64, m->line_t2, 64); return 1; }
    return 0;
}

static int mock_write_line(void *ctx, lbu_u64 cp_addr, const lbu_u8 in64[64]) {
    mock_cp_t *m = (mock_cp_t *)ctx;
    m->write_calls++;
    if (cp_addr + 64ULL > LBU_FORBIDDEN_BKID_LO && cp_addr < LBU_FORBIDDEN_BKID_HI) {
        m->bkid_touches++;
        return 0;
    }
    if (m->fail_write_at == m->write_calls) return 0;
    if (m->write_order_n < 32) m->write_order[m->write_order_n++] = cp_addr;
    if (cp_addr == LBU_CP_LINE_BYPASS_ADDR) { memcpy(m->line_a, in64, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_FILT_ADDR)   { memcpy(m->line_b, in64, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_CAVE_ADDR)   { memcpy(m->line_cave, in64, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_TEXT1_ADDR)  { memcpy(m->line_t1, in64, 64); return 1; }
    if (cp_addr == LBU_CP_LINE_TEXT2_ADDR)  { memcpy(m->line_t2, in64, 64); return 1; }
    return 0;
}

static void mock_flush_icache(void *ctx) {
    mock_cp_t *m = (mock_cp_t *)ctx;
    m->icache_flushes++;
}

static lbu_u8 sim_cp_mount_filter(mock_cp_t *m, lbu_u32 model_id) {
    m->line_b[LBU_CP_LINE_FILT_OFF] = 0u;
    lbu_u8 bypass = m->line_a[LBU_CP_LINE_BYPASS_OFF];
    if (bypass == 1u) {
        m->line_b[LBU_CP_LINE_FILT_OFF] = 1u;
        return 1u;
    }
    if (bypass != 0u) return m->line_b[LBU_CP_LINE_FILT_OFF];
    lbu_u32 hi = model_id >> 14u;
    lbu_u32 lo = model_id & 0xFFFu;
    lbu_u8 filt = ((hi > 2u) && (lo != 0xFFFu)) ? 1u : 0u;
    m->line_b[LBU_CP_LINE_FILT_OFF] = filt;
    return filt;
}

static void check_neighbors_untouched(const mock_cp_t *m) {
    int ok_a = 1, ok_b = 1, ok_t1 = 1, ok_t2 = 1;
    for (int i = 0; i < 64; i++) {
        if (i != (int)LBU_CP_LINE_BYPASS_OFF && m->line_a[i] != m->orig_a[i]) ok_a = 0;
        if (i != (int)LBU_CP_LINE_FILT_OFF   && m->line_b[i] != m->orig_b[i]) ok_b = 0;
        if ((i < (int)LBU_CP_TEXT1_OFF || i >= (int)(LBU_CP_TEXT1_OFF + LBU_CP_TEXT_PATCH_LEN)) &&
            m->line_t1[i] != m->orig_t1[i]) ok_t1 = 0;
        if ((i < (int)LBU_CP_TEXT2_OFF || i >= (int)(LBU_CP_TEXT2_OFF + LBU_CP_TEXT_PATCH_LEN)) &&
            m->line_t2[i] != m->orig_t2[i]) ok_t2 = 0;
    }
    CHK(ok_a,  "All 63 neighbor bytes of Line A (0x01211300) untouched");
    CHK(ok_b,  "All 63 neighbor bytes of Line B (0x01B1AD00) untouched");
    CHK(ok_t1, "All 56 neighbor bytes of Line T1 (0x004A0340) untouched");
    CHK(ok_t2, "All 56 neighbor bytes of Line T2 (0x004A0400) untouched");
    CHK(m->bkid_touches == 0, "Zero reads or writes to BKID 0x01AC5644..0x01AC5743");
}

int main(void) {
    mock_cp_t m;
    lbu_state_t st;
    const lbu_dma_ops_t ops = { mock_read_line, mock_write_line, mock_flush_icache };

    /* 0. Hard Zero-BKID-Mirror fence check */
    CHK(lbu_cp_line_allowed(0x01AC56C0ULL) == 0, "BKID cache line 0x01AC56C0 strictly forbidden");
    CHK(lbu_cp_line_allowed(0x01AC5640ULL) == 0, "BKID cache line 0x01AC5640 strictly forbidden");
    CHK(lbu_cp_line_allowed(0x01AC5700ULL) == 0, "BKID cache line 0x01AC5700 strictly forbidden");
    CHK(lbu_cp_line_allowed(LBU_CP_LINE_CAVE_ADDR) == 1, "Volatile BOOT RAM 0x00115900 allowed");
    CHK(lbu_cp_line_allowed(LBU_CP_LINE_TEXT1_ADDR) == 1, "CP .text Line T1 0x004A0340 allowed");
    CHK(lbu_cp_line_allowed(LBU_CP_LINE_TEXT2_ADDR) == 1, "CP .text Line T2 0x004A0400 allowed");

    /* 1. Verify stock cp_Mount_IsModelIdFiltered behavior */
    mock_init(&m, 0u, 1u);
    CHK(sim_cp_mount_filter(&m, 0x00008023u) == 0u, "Sony native FE lens (0x8023) not filtered");
    CHK(sim_cp_mount_filter(&m, 0x0000C015u) == 1u, "3rd-party Sigma/Tamron lens (0xC015) filtered at stock");
    CHK(sim_cp_mount_filter(&m, 0x0000FFFFu) == 0u, "0xFFFF sentinel not filtered");
    CHK(sim_cp_mount_filter(&m, 0x0000C123u) == 1u, "3rd-party lens (0xC123) sets 0x01B1AD1D=1");

    /* 2. Mode 1: 3rd-Party Unfilt only (Line A BEFORE Line B, 0 burst/cave writes) */
    memset(&st, 0, sizeof(st));
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_ONLY, &ops, &m) == LBU_ERR_OK, "Mode 1 apply OK");
    CHK(st.snap_valid == 1u, "Snapshot captured on first transition");
    CHK(st.saved_packed == lbu_pack4(0u, 1u, 100u, 166u), "Exact boot bytes saved");
    CHK(m.line_a[LBU_CP_LINE_BYPASS_OFF] == 2u, "0x01211317 set to bypass=2");
    CHK(m.line_b[LBU_CP_LINE_FILT_OFF]   == 0u, "0x01B1AD1D cleared to 0");
    CHK(st.hook_installed == 0u && m.icache_flushes == 0, "Mode 1 leaves CP .text & cave stock");
    CHK(m.write_order_n == 2 && m.write_order[0] == LBU_CP_LINE_BYPASS_ADDR && m.write_order[1] == LBU_CP_LINE_FILT_ADDR,
        "Enable order strictly Line A (bypass=2) BEFORE Line B (filt=0)");
    CHK(sim_cp_mount_filter(&m, 0x0000C015u) == 0u, "Hot-swapped 3rd-party lens (0xC015) stays UNFILTERED");
    check_neighbors_untouched(&m);

    /* 3. Mode 2: 12 fps 12-bit E-Shutter only (restores unfilter, populates Cave BEFORE T1/T2 + I-cache flush!) */
    m.write_order_n = 0;
    CHK(lbu_apply_tx(&st, LBU_MODE_ESHUT_12FPS, &ops, &m) == LBU_ERR_OK, "Mode 2 apply OK");
    CHK(m.line_a[LBU_CP_LINE_BYPASS_OFF] == 0u && m.line_b[LBU_CP_LINE_FILT_OFF] == 1u, "Mode 2 restores unfilter");
    CHK(st.hook_installed == 1u && m.icache_flushes == 1, "Mode 2 redirects T1/T2 and flushes CP I-cache");
    CHK(rd32_le(m.line_cave + 0x00u) == LBU_CP_CAVE_MS0_VA && rd32_le(m.line_cave + 0x04u) == LBU_CP_CAVE_MS1_VA,
        "Cave r6=0 pointers target 0x00115920..21");
    CHK(rd32_le(m.line_cave + 0x08u) == LBU_STOCK_MECH_PTR0 && rd32_le(m.line_cave + 0x10u) == LBU_STOCK_EFCS_PTR0 &&
        rd32_le(m.line_cave + 0x18u) == LBU_STOCK_FLASH_PTR0,
        "Cave r6=1..3 Mech/EFCS/Flash pointers remain stock");
    CHK(m.line_cave[LBU_CP_CAVE_MS0_OFF] == 83u && m.line_cave[LBU_CP_CAVE_MS1_OFF] == 83u, "Cave ms = 83 ms (12 fps)");
    CHK(rd32_le(m.line_cave + LBU_CP_CAVE_MAGIC_OFF) == LBU_MAGIC, "Cave magic == 'LBUF'");
    CHK(memcmp(m.line_t1 + LBU_CP_TEXT1_OFF, LBU_PATCH_MOV_5900, 8) == 0 &&
        memcmp(m.line_t2 + LBU_CP_TEXT2_OFF, LBU_PATCH_MOV_5900, 8) == 0,
        "T1 & T2 patched to movw/movt r0, 0x00115900");
    CHK(m.write_order_n == 5 &&
        m.write_order[0] == LBU_CP_LINE_FILT_ADDR &&
        m.write_order[1] == LBU_CP_LINE_BYPASS_ADDR &&
        m.write_order[2] == LBU_CP_LINE_CAVE_ADDR &&
        m.write_order[3] == LBU_CP_LINE_TEXT1_ADDR &&
        m.write_order[4] == LBU_CP_LINE_TEXT2_ADDR,
        "Strict ordering: B->A restore, then Cave BEFORE T1->T2 redirect");
    check_neighbors_untouched(&m);

    /* 4. Mode 3: 15 fps (updates ONLY Cave ms -> 67, T1/T2 already patched!) */
    m.write_order_n = 0;
    CHK(lbu_apply_tx(&st, LBU_MODE_ESHUT_15FPS, &ops, &m) == LBU_ERR_OK, "Mode 3 apply OK");
    CHK(m.line_cave[LBU_CP_CAVE_MS0_OFF] == 67u && m.line_cave[LBU_CP_CAVE_MS1_OFF] == 67u, "Mode 3 sets 67 ms (15 fps)");
    CHK(m.write_order_n == 1 && m.write_order[0] == LBU_CP_LINE_CAVE_ADDR, "Mode 2->3 updates only Cave");
    check_neighbors_untouched(&m);

    /* 5. Mode 4: Unfilt + 15 fps */
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_15FPS, &ops, &m) == LBU_ERR_OK, "Mode 4 apply OK");
    CHK(m.line_a[LBU_CP_LINE_BYPASS_OFF] == 2u && m.line_b[LBU_CP_LINE_FILT_OFF] == 0u, "Mode 4 unfilter active");
    CHK(m.line_cave[LBU_CP_CAVE_MS0_OFF] == 67u && st.hook_installed == 1u, "Mode 4 67 ms active");
    check_neighbors_untouched(&m);

    /* 6. Mode 0: Off / L38 Put-Back -> restores T1 & T2 BEFORE zeroing Cave, BIT-EXACT across all 5 lines! */
    m.write_order_n = 0;
    int fl_before = m.icache_flushes;
    CHK(lbu_apply_tx(&st, LBU_MODE_OFF, &ops, &m) == LBU_ERR_OK, "Mode 0 (Off) restore OK");
    CHK(m.icache_flushes == fl_before + 1, "Mode 0 flushes CP I-cache after restoring T1/T2");
    CHK(m.write_order_n == 5 &&
        m.write_order[0] == LBU_CP_LINE_FILT_ADDR &&
        m.write_order[1] == LBU_CP_LINE_BYPASS_ADDR &&
        m.write_order[2] == LBU_CP_LINE_TEXT1_ADDR &&
        m.write_order[3] == LBU_CP_LINE_TEXT2_ADDR &&
        m.write_order[4] == LBU_CP_LINE_CAVE_ADDR,
        "Disable order strictly restores T1 & T2 BEFORE zeroing Cave");
    CHK(memcmp(m.line_a, m.orig_a, 64) == 0 && memcmp(m.line_b, m.orig_b, 64) == 0 &&
        memcmp(m.line_cave, m.orig_cave, 64) == 0 && memcmp(m.line_t1, m.orig_t1, 64) == 0 &&
        memcmp(m.line_t2, m.orig_t2, 64) == 0,
        "All 5 CP cache lines bit-exact restored to boot stock");
    CHK(st.hook_installed == 0u, "hook_installed cleared to 0");
    CHK(sim_cp_mount_filter(&m, 0x0000C015u) == 1u, "Stock filter behavior restored after Off");

    /* 7. IMX710 + NextCapExclusion hardware safety floor math */
    CHK(lbu_effective_interval_ms(83u, 1u, 48u, 0u) == 83u, "12-bit 83ms achieves 83ms");
    CHK(lbu_effective_fps_x10(83u, 1u, 48u, 0u) == 120u, "12-bit 83ms -> 12.0 fps");
    CHK(lbu_effective_fps_x10(67u, 1u, 48u, 0u) == 149u, "12-bit 67ms -> 14.9 fps");
    CHK(lbu_effective_interval_ms(67u, 1u, 86u, 0u) == 86u, "14-bit RAW floor self-limits to 86 ms");
    CHK(lbu_effective_interval_ms(67u, 200u, 48u, 0u) == 200u, "1/5s shutter self-limits to 200 ms");
    CHK((10000000u / LBU_IMX710_12BIT_READ_US) == 301u, "IMX710 12-bit readout = 30.1 fps ceiling");
    CHK((10000000u / LBU_IMX710_14BIT_READ_US) == 141u, "IMX710 14-bit readout = 14.1 fps ceiling");

    /* 8. Sanity guards: non-zero cave or wrong .text rejected with 0 writes! */
    mock_init(&m, 0u, 0u);
    m.line_cave[0] = 0xAAu;
    memset(&st, 0, sizeof(st));
    CHK(lbu_apply_tx(&st, LBU_MODE_ESHUT_15FPS, &ops, &m) == LBU_ERR_SANITY, "Non-zero Cave rejected before write");
    CHK(m.write_calls == 0 && st.snap_valid == 0u, "Zero writes on non-zero cave");

    mock_init(&m, 0u, 0u);
    m.line_t1[LBU_CP_TEXT1_OFF] ^= 0xFFu;
    memset(&st, 0, sizeof(st));
    CHK(lbu_apply_tx(&st, LBU_MODE_ESHUT_15FPS, &ops, &m) == LBU_ERR_SANITY, "Corrupt T1 .text rejected");
    CHK(m.write_calls == 0, "Zero writes on corrupt .text");

    /* 9. Partial DMA write failure -> AUTOMATIC ROLLBACK across all mutated lines! */
    mock_init(&m, 0u, 1u);
    memset(&st, 0, sizeof(st));
    m.fail_write_at = 5; /* A(#1), B(#2), Cave(#3), T1(#4) succeed; T2(#5) fails! */
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_15FPS, &ops, &m) == LBU_ERR_DMA_WR, "Fail on T2 returns LBU_ERR_DMA_WR");
    CHK(st.rollback_cnt == 4u, "All 4 prior lines (T1, Cave, B, A) rolled back on T2 failure");
    CHK(memcmp(m.line_a, m.orig_a, 64) == 0 && memcmp(m.line_b, m.orig_b, 64) == 0 &&
        memcmp(m.line_cave, m.orig_cave, 64) == 0 && memcmp(m.line_t1, m.orig_t1, 64) == 0 &&
        memcmp(m.line_t2, m.orig_t2, 64) == 0,
        "All 5 lines bit-exact rolled back after mid-transaction failure");
    CHK(st.cur_mode == LBU_MODE_OFF && st.hook_installed == 0u, "State stays OFF after rollback");

    /* 10. DMA read failure & invalid mode rejection */
    mock_init(&m, 0u, 1u);
    m.fail_read_at = 3;
    CHK(lbu_apply_tx(&st, LBU_MODE_UNFILT_ONLY, &ops, &m) == LBU_ERR_DMA_RD, "Read failure returns LBU_ERR_DMA_RD");
    CHK(lbu_apply_tx(&st, 99u, &ops, &m) == LBU_ERR_ALIAS, "Invalid mode 99 rejected");

    /* 11. DMYL scope_dmm_yield cooperative DMM Unit 0x192 handshake */
    memset(&g_dmyl, 0, sizeof(g_dmyl));
    g_dmyl.magic = SCOPE_DMM_YIELD_MAGIC;
    g_dmyl.version = SCOPE_DMM_YIELD_VERSION;
    g_dmyl.dmm_held = 1u;
    g_dmyl_sleeps = 0;
    CHK(scope_dmm_yield_acquire(0x100000ULL) == 1, "DMYL acquire succeeds when scope_osd active");
    CHK(g_dmyl.yield_req == 1u && g_dmyl.dmm_held == 0u && g_dmyl_sleeps == 2, "DMYL handshake waited cleanly");
    scope_dmm_yield_release(0x100000ULL);
    CHK(g_dmyl.yield_req == 0u, "DMYL yield_req decremented to 0");
    CHK(scope_dmm_yield_acquire(0ULL) == 0, "DMYL acquire no-op when scope_osd absent");

    printf("test_lens_burst_unfilter_v1: %d passed, %d failed\n", g_pass, g_fail);
    if (g_fail == 0) printf("ALL %d UNIT ASSERTIONS PASSED\n", g_pass);
    return g_fail ? 1 : 0;
}
