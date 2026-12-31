/*
 * test_rs_lab_menu_v1.c -- Exhaustive Host + QEMU AArch64 Pure-C Verification Suite
 *                          for Wave 46 `rs_lab_menu_c2_v1` (Unified "Rolling Shutter Lab").
 *
 * Covers:
 *   1. Default-OFF boot & zero DMA during Playback / Active REC.
 *   2. ALL 5 row selections when BOTH low_rs_cp_c2_v1 + rs_gyro_rtmd_cp_c2_v1 are loaded
 *      (exact register writes, lock-free rs_get(), NATV pills, UXMB toasts, notify_leaf_sid).
 *   3. Sentinel guard -- Low-RS ONLY loaded (RS-Gyro RAM = 0x00000000 / unrelated magic):
 *      0 writes to RS_GYRO_CTRL_REG across ALL 5 rows, honest error reporting + live state.
 *   4. Sentinel guard -- RS-Gyro ONLY loaded + Flagship ff60p_2f_8lane_c2_v1 (0x46460001)
 *      at 0x00117000: 0 writes to 0x00117000 across ALL 5 rows (NEVER clobbers Flagship!).
 *   5. Sentinel guard -- NEITHER loaded (0x00000000 / 0xCAFEBABE): 0 CP writes across ALL 5 rows!
 *   6. Transactional Stage-2 DMA fault rollback: restores LOW_RS_CTRL_REG cleanly!
 *   7. Active REC / Playback refusal + bad-alias refusal + DMYL yield handshake!
 *   8. Clean Level 38 rs_putback(): resets both active mailboxes to OFF and clears NATV pill,
 *      while respecting sentinel guards (never clobbers Flagship 0x46460001 on Put-Back!).
 */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
#define SCOPE_DMM_YIELD_HOST_HOOK 1

struct natv_bus;
extern struct natv_bus g_rs_natv_bus;
#define NATV_HOST_BUS_PTR (&g_rs_natv_bus)

typedef unsigned long long u64;
typedef long long          i64;
typedef unsigned int       u32;
typedef unsigned short     u16;
typedef unsigned char      u8;

#include "natv_card_bus.h"
struct natv_bus g_rs_natv_bus;
#include "rs_lab_menu_block.c"

struct rs_data g_rs_host_data;
static struct ux_toast_bus g_uxmb_bus;
static struct scope_dmm_yield_ctrl g_sdy_ctrl;

static u32 g_sysmode      = 3u; /* Movie */
static u32 g_rec_stat     = 0u;
static u32 g_msteady      = RS_MSTEADY_ACTIVE;
static u32 g_lrs_word     = 0u;
static u32 g_rsg_word     = 0u;
static u32 g_lrs_rd_cnt   = 0u;
static u32 g_lrs_wr_cnt   = 0u;
static u32 g_rsg_rd_cnt   = 0u;
static u32 g_rsg_wr_cnt   = 0u;
static u32 g_fail_rd_addr = 0u;
static u32 g_fail_wr_addr = 0u;
static u32 g_notify_cnt   = 0u;
static u32 g_draw_kicks   = 0u;
static u32 g_sdy_sleeps   = 0u;

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return (g_sdy_ctrl.magic == SCOPE_DMM_YIELD_MAGIC) ? &g_sdy_ctrl : NULL;
}

void sdy_host_sleep_2ms(void) {
    g_sdy_sleeps++;
    if (g_sdy_ctrl.dmm_held) {
        g_sdy_ctrl.dmm_held = 0u;
        g_sdy_ctrl.yield_releases++;
    }
}

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_uxmb_bus;
}

static const struct ux_toast_slot *latest_toast(void) {
    u32 best_seq = 0u;
    const struct ux_toast_slot *best = NULL;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_uxmb_bus.slots[k].seq > best_seq) {
            best_seq = g_uxmb_bus.slots[k].seq;
            best = &g_uxmb_bus.slots[k];
        }
    }
    return best;
}

static const struct natv_pill *find_rs_pill(void) {
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_rs_natv_bus.pills[i].seq != 0u && g_rs_natv_bus.pills[i].src_id == RS_LAB_UX_SRC) {
            return &g_rs_natv_bus.pills[i];
        }
    }
    return NULL;
}

u32 host_read_sysmode(void)       { return g_sysmode; }
u32 host_read_rec_status(void)    { return g_rec_stat; }
u32 host_read_movie_steadyshot(void) { return g_msteady; }
void host_notify_sid(void)        { g_notify_cnt++; }
void host_ensure_labels(void)     { g_rs_host_data.label = 1u; }
void host_kick_draw_state_b(void) { g_draw_kicks++; }

u32 host_cp_read_u32(u64 cp_addr, u32 *out_val) {
    if (g_sdy_ctrl.magic == SCOPE_DMM_YIELD_MAGIC) {
        assert(g_sdy_ctrl.yield_req >= 1u && g_sdy_ctrl.dmm_held == 0u);
    }
    if (g_fail_rd_addr && (u32)cp_addr == g_fail_rd_addr) return RS_ERR_DMA_RD;
    if (cp_addr == RS_LOW_RS_REG_ADDR) {
        g_lrs_rd_cnt++;
        *out_val = g_lrs_word;
        return RS_ERR_OK;
    }
    if (cp_addr == RS_GYRO_REG_ADDR) {
        g_rsg_rd_cnt++;
        *out_val = g_rsg_word;
        return RS_ERR_OK;
    }
    assert(0 && "Unexpected CP read address!");
    return RS_ERR_DMA_RD;
}

u32 host_cp_write_u32(u64 cp_addr, u32 new_val) {
    if (g_sdy_ctrl.magic == SCOPE_DMM_YIELD_MAGIC) {
        assert(g_sdy_ctrl.yield_req >= 1u && g_sdy_ctrl.dmm_held == 0u);
    }
    if (g_fail_wr_addr && (u32)cp_addr == g_fail_wr_addr) return RS_ERR_DMA_WR;
    if (cp_addr == RS_LOW_RS_REG_ADDR) {
        /* Hard invariant: NEVER write LOW_RS_CTRL_REG unless sentinel matched! */
        assert(rs_lrs_sentinel_ok(g_lrs_word) == 1u);
        g_lrs_wr_cnt++;
        g_lrs_word = new_val;
        return RS_ERR_OK;
    }
    if (cp_addr == RS_GYRO_REG_ADDR) {
        /* Hard invariant: NEVER write RS_GYRO_CTRL_REG unless sentinel matched! */
        assert(rs_rsg_sentinel_ok(g_rsg_word) == 1u);
        g_rsg_wr_cnt++;
        g_rsg_word = new_val;
        return RS_ERR_OK;
    }
    assert(0 && "Unexpected CP write address!");
    return RS_ERR_DMA_WR;
}

static void reset_env(u32 lrs_init, u32 rsg_init) {
    memset(&g_rs_host_data, 0, sizeof(g_rs_host_data));
    memset(&g_uxmb_bus, 0, sizeof(g_uxmb_bus));
    memset(&g_rs_natv_bus, 0, sizeof(g_rs_natv_bus));
    memset(&g_sdy_ctrl, 0, sizeof(g_sdy_ctrl));
    g_sdy_ctrl.magic    = SCOPE_DMM_YIELD_MAGIC;
    g_sdy_ctrl.version  = SCOPE_DMM_YIELD_VERSION;
    g_sdy_ctrl.dmm_held = 1u;
    g_sysmode      = 3u;
    g_rec_stat     = 0u;
    g_msteady      = RS_MSTEADY_ACTIVE;
    g_lrs_word     = lrs_init;
    g_rsg_word     = rsg_init;
    g_lrs_rd_cnt   = 0u;
    g_lrs_wr_cnt   = 0u;
    g_rsg_rd_cnt   = 0u;
    g_rsg_wr_cnt   = 0u;
    g_fail_rd_addr = 0u;
    g_fail_wr_addr = 0u;
    g_notify_cnt   = 0u;
    g_draw_kicks   = 0u;
    g_sdy_sleeps   = 0u;
}

static u32 g_tests_passed = 0u;

static void test_playback_and_rec_guards(void) {
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_sysmode = 4u; /* Playback */
    assert(rs_get() == RS_MODE_OFF);
    assert(rs_avail() == 1u);
    assert(rs_cond() == 1u);
    assert(g_lrs_rd_cnt == 0u && g_rsg_rd_cnt == 0u);
    assert(rs_commit(RS_ALIASES[1]) == 0u);
    assert(g_rs_host_data.err == RS_ERR_BAD_SYSMODE);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u);

    /* Active REC in Movie mode MUST refuse and never DMA-write */
    g_sysmode  = 3u;
    g_rec_stat = 1u;
    assert(rs_avail() == 1u);
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_rs_host_data.err == RS_ERR_REC_ACTIVE);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "STOP REC FIRST") != NULL);

    /* Invalid alias refusal (with no staged selection) */
    g_rec_stat = 0u;
    assert(rs_commit(99999u) == 0u);
    assert(g_rs_host_data.err == RS_ERR_BAD_ALIAS);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u);

    g_tests_passed++;
}

static void test_both_loaded_all_7_rows(void) {
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);

    /* Initial read-only sync via rs_avail() + DMYL yield release verified */
    assert(rs_avail() == 0u);
    assert(g_rs_host_data.inited_mode == 1u);
    assert(g_rs_host_data.lrs_present == 1u && g_rs_host_data.rsg_present == 1u);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u);
    assert(g_sdy_ctrl.yield_req == 0u && g_sdy_ctrl.yield_releases == 1u);
    assert(rs_get() == RS_MODE_OFF);

    /* Staging browse preview via rs_set() */
    assert(rs_set(RS_MODE_MAX_STACK) == 1u);
    assert(rs_get() == RS_MODE_MAX_STACK);

    /* Row 1: Low-RS 9.75ms (FF) -> LOW_RS_ON + RS_GYRO_OFF */
    assert(rs_commit(RS_ALIASES[1]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_OFF);
    assert(g_rs_host_data.cur_mode == RS_MODE_LOWRS && rs_get() == RS_MODE_LOWRS);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "LOW-RS 9.75MS") == 0);
    assert(g_lrs_wr_cnt == 1u && g_rsg_wr_cnt == 0u);

    /* Row 2: RS-Gyro 1.04x (4%) -> LOW_RS_OFF + RS_GYRO_104 */
    assert(rs_commit(RS_ALIASES[2]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_104);
    assert(g_rs_host_data.cur_mode == RS_MODE_GYRO_104 && rs_get() == RS_MODE_GYRO_104);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "RS-GYRO 1.04X") == 0);
    assert(g_lrs_wr_cnt == 2u && g_rsg_wr_cnt == 1u);

    /* Row 3: MAX: 9.75ms + 1.04x -> LOW_RS_ON + RS_GYRO_104 (skip redundant RSG write!) */
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_104);
    assert(g_rs_host_data.cur_mode == RS_MODE_MAX_STACK && rs_get() == RS_MODE_MAX_STACK);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "RS MAX 9.75+1.04") == 0);
    assert(g_lrs_wr_cnt == 3u && g_rsg_wr_cnt == 1u);

    /* Row 4: RS-Gyro 1.06x (6%) -> LOW_RS_OFF + RS_GYRO_106 */
    assert(rs_commit(RS_ALIASES[4]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_106);
    assert(g_rs_host_data.cur_mode == RS_MODE_GYRO_106 && rs_get() == RS_MODE_GYRO_106);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "RS-GYRO 1.06X") == 0);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 2u);

    /* Row 5: Horizon Lock +-10d -> LOW_RS_OFF + RS_GYRO_HL10 */
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_HL10);
    assert(g_rs_host_data.cur_mode == RS_MODE_HLOCK_10 && rs_get() == RS_MODE_HLOCK_10);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "HLOCK +-10D") == 0);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK ON * +-10D HW ROLL") != NULL);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 3u);

    /* Row 6: Horizon Lock +-15d -> LOW_RS_OFF + RS_GYRO_HL15 */
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_HL15);
    assert(g_rs_host_data.cur_mode == RS_MODE_HLOCK_15 && rs_get() == RS_MODE_HLOCK_15);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "HLOCK +-15D") == 0);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK ON * +-15D HW ROLL") != NULL);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 4u);

    /* Row 0: Off (Stock 27ms) -> LOW_RS_OFF + RS_GYRO_OFF + NATV pill cleared */
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_OFF);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF && rs_get() == RS_MODE_OFF);
    assert(find_rs_pill() == NULL);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 5u);
    assert(g_rs_host_data.ok_cnt == 7u && g_rs_host_data.fail_cnt == 0u);
    assert(g_notify_cnt == 7u);

    g_tests_passed++;
}

static void test_lowrs_only_sentinel_guard(void) {
    /* Low-RS loaded ('LRS0'), RS-Gyro NOT loaded (0x00000000) */
    reset_env(RS_LOW_RS_OFF, 0x00000000u);

    /* Row 1: Low-RS 9.75ms -> succeeds, 0 writes to RS_GYRO_CTRL_REG */
    assert(rs_commit(RS_ALIASES[1]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u && g_rs_host_data.cur_mode == RS_MODE_LOWRS);

    /* Row 2: RS-Gyro 1.04x -> turns Low-RS OFF, NEVER writes RS_GYRO, reports RS_ERR_NO_RSG */
    assert(rs_commit(RS_ALIASES[2]) == 0u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u && g_rs_host_data.err == RS_ERR_NO_RSG);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);

    /* Row 3: MAX -> turns Low-RS ON, NEVER writes RS_GYRO, reflects honest LOWRS active state */
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u && g_rs_host_data.err == RS_ERR_NO_RSG);
    assert(g_rs_host_data.cur_mode == RS_MODE_LOWRS);

    /* Row 4..6: RS-Gyro / Horizon Lock -> turns Low-RS OFF, NEVER writes RS_GYRO */
    for (u32 r = 4u; r < RS_LAB_NCHOICES; r++) {
        assert(rs_commit(RS_ALIASES[r]) == 0u);
        assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == 0x00000000u);
        assert(g_rsg_wr_cnt == 0u && g_rs_host_data.err == RS_ERR_NO_RSG);
    }

    /* Row 0: Off -> clean OK, still 0 RS_GYRO writes */
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u);

    g_tests_passed++;
}

static void test_rsgyro_only_protects_flagship_ff60p(void) {
    /* CRITICAL SAFETY TEST: Flagship ff60p_2f_8lane_c2_v1 holds 0x46460001 at 0x00117000!
     * RS-Gyro IS loaded (RS_GYRO_OFF). Across ALL 5 rows + Put-Back, 0x00117000 MUST NEVER BE WRITTEN! */
    const u32 flagship_ff60p = 0x46460001u;
    reset_env(flagship_ff60p, RS_GYRO_OFF);

    /* Row 2: RS-Gyro 1.04x -> succeeds, Flagship 0x00117000 untouched! */
    assert(rs_commit(RS_ALIASES[2]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_104 && g_rs_host_data.cur_mode == RS_MODE_GYRO_104);

    /* Row 4: RS-Gyro 1.06x -> succeeds, Flagship 0x00117000 untouched! */
    assert(rs_commit(RS_ALIASES[4]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_106 && g_rs_host_data.cur_mode == RS_MODE_GYRO_106);

    /* Row 5 & 6: Horizon Lock +-10d / +-15d -> succeed, Flagship 0x00117000 untouched! */
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_HL10 && g_rs_host_data.cur_mode == RS_MODE_HLOCK_10);
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_HL15 && g_rs_host_data.cur_mode == RS_MODE_HLOCK_15);

    /* Row 1: Low-RS 9.75ms -> disables RS-Gyro, NEVER writes 0x00117000, reports RS_ERR_NO_LRS */
    assert(rs_commit(RS_ALIASES[1]) == 0u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_OFF && g_rs_host_data.err == RS_ERR_NO_LRS);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);

    /* Row 3: MAX -> enables RS-Gyro 1.04x, NEVER writes 0x00117000, reports honest GYRO_104 state */
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_104 && g_rs_host_data.err == RS_ERR_NO_LRS);
    assert(g_rs_host_data.cur_mode == RS_MODE_GYRO_104);

    /* Level 38 Put-Back resets RS-Gyro -> OFF while leaving Flagship 0x00117000 100% untouched! */
    rs_putback();
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_OFF && g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(find_rs_pill() == NULL);

    g_tests_passed++;
}

static void test_neither_loaded_safe_noop(void) {
    /* Neither CP module loaded: arbitrary stock/zero words -> 0 CP writes across all 5 rows + putback */
    reset_env(0x00000000u, 0xCAFEBABEu);

    assert(rs_avail() == 0u);
    assert(g_rs_host_data.lrs_present == 0u && g_rs_host_data.rsg_present == 0u);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);

    for (u32 row = 1u; row < RS_LAB_NCHOICES; row++) {
        assert(rs_commit(RS_ALIASES[row]) == 0u);
        assert(g_rs_host_data.err == RS_ERR_NO_DRV);
        assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    }
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_rs_host_data.err == RS_ERR_OK);
    rs_putback();

    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u);
    assert(g_lrs_word == 0x00000000u && g_rsg_word == 0xCAFEBABEu);

    g_tests_passed++;
}

static void test_stage2_fault_rollback_and_putback(void) {
    /* Both loaded at OFF -> request Row 3 (MAX), inject Stage-2 RS-Gyro DMA write failure ->
     * Stage-1 LOW_RS write MUST be rolled back to LOW_RS_OFF cleanly! */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_fail_wr_addr = (u32)RS_GYRO_REG_ADDR;

    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_rs_host_data.err == RS_ERR_DMA_WR);
    assert(g_lrs_word == RS_LOW_RS_OFF); /* Rolled back! */
    assert(g_rsg_word == RS_GYRO_OFF);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_sdy_ctrl.yield_req == 0u);

    /* Clear fault, enable MAX, verify clean L38 rs_putback() restores BOTH to OFF! */
    g_fail_wr_addr = 0u;
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_104);
    assert(g_rs_host_data.cur_mode == RS_MODE_MAX_STACK);
    assert(find_rs_pill() != NULL);

    /* Active REC prevents putback CP DMA writes (still clears NATV pill safely) */
    g_rec_stat = 1u;
    rs_putback();
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_104);
    assert(find_rs_pill() == NULL);
    assert(g_rs_host_data.putback_calls == 1u);

    /* Put-Back works cleanly even from Playback/USB sysmode (sm=4) once REC == 0! */
    g_rec_stat = 0u;
    g_sysmode  = 4u;
    rs_putback();
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_OFF);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_rs_host_data.putback_calls == 2u);
    assert(find_rs_pill() == NULL);

    g_tests_passed++;
}

static void test_steadyshot_and_prereq_toasts(void) {
    /* Case A: Both loaded, SteadyShot = Standard (3) -> RS-Gyro & MAX warn SET STEADYSHOT: ACTIVE! */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_STANDARD;

    assert(rs_commit(RS_ALIASES[2]) == 1u); /* RS-Gyro 1.04x */
    assert(latest_toast() && strstr(latest_toast()->text, "SET STEADYSHOT: ACTIVE") != NULL);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "SET SS: ACTIVE!") == 0);
    assert(find_rs_pill()->accent == NATV_ACCENT_WARN);

    /* User switches SteadyShot -> Active (2): rs_avail() auto-refreshes pill to RS-GYRO 1.04X! */
    g_msteady = RS_MSTEADY_ACTIVE;
    assert(rs_avail() == 0u);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "RS-GYRO 1.04X") == 0);
    assert(find_rs_pill()->accent == NATV_ACCENT_TEAL);

    /* Case B: MAX with SteadyShot = Off (4) -> warns SET STEADYSHOT: ACTIVE + gold pill */
    g_msteady = RS_MSTEADY_OFF;
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "SET STEADYSHOT: ACTIVE") != NULL);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "9.75+SET SS ACT") == 0);

    /* Case C: Dynamic Active (1) also satisfies Active SteadyShot prerequisite */
    g_msteady = RS_MSTEADY_DYN_ACTIVE;
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "RS MAX ACTIVE") != NULL);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "RS MAX 9.75+1.04") == 0);

    /* Case D: Stills mode (sm=2) -> Low-RS shows SWITCH TO MOVIE */
    g_sysmode = 2u;
    assert(rs_commit(RS_ALIASES[1]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "SWITCH TO MOVIE") != NULL);

    /* Case E: Neither CP driver loaded -> exact CLI flag hints! */
    reset_env(0x00000000u, 0x00000000u);
    assert(rs_commit(RS_ALIASES[1]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --lab-lowrs") != NULL);
    assert(rs_commit(RS_ALIASES[2]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --rs-gyro") != NULL);
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --lab-lowrs / --rs-gyro") != NULL);

    /* Case F: Only RS-Gyro loaded, MAX clicked with SteadyShot=Off -> warns SET STEADYSHOT: ACTIVE */
    reset_env(0x46460001u, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_OFF;
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "SET STEADYSHOT: ACTIVE") != NULL);
    g_msteady = RS_MSTEADY_ACTIVE;
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --lab-lowrs") != NULL);

    /* Case G: Horizon Lock +-10d & +-15d SteadyShot Active prerequisite + rs_avail() auto-refresh + Stills */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_STANDARD;
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK * SET STEADYSHOT: ACTIVE") != NULL);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "SET SS: ACTIVE!") == 0);
    assert(find_rs_pill()->accent == NATV_ACCENT_WARN);
    g_msteady = RS_MSTEADY_ACTIVE;
    assert(rs_avail() == 0u);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "HLOCK +-10D") == 0);
    assert(find_rs_pill()->accent == NATV_ACCENT_TEAL);
    g_msteady = RS_MSTEADY_OFF;
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK * SET STEADYSHOT: ACTIVE") != NULL);
    g_msteady = RS_MSTEADY_DYN_ACTIVE;
    assert(rs_avail() == 0u);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "HLOCK +-15D") == 0);
    assert(find_rs_pill()->accent == NATV_ACCENT_GOLD);
    g_sysmode = 2u;
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "SWITCH TO MOVIE") != NULL);
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "SWITCH TO MOVIE") != NULL);
    reset_env(0x00000000u, 0x00000000u);
    assert(rs_commit(RS_ALIASES[5]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --rs-gyro") != NULL);
    assert(rs_commit(RS_ALIASES[6]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --rs-gyro") != NULL);

    g_tests_passed++;
}

int main(void) {
    test_playback_and_rec_guards();
    test_both_loaded_all_7_rows();
    test_lowrs_only_sentinel_guard();
    test_rsgyro_only_protects_flagship_ff60p();
    test_neither_loaded_safe_noop();
    test_stage2_fault_rollback_and_putback();
    test_steadyshot_and_prereq_toasts();

#if defined(__aarch64__)
    printf("TARGET=AArch64 rs_lab_menu_c2_v1 tests: %u passed, 0 failed!\n", g_tests_passed);
#else
    printf("TARGET=Host rs_lab_menu_c2_v1 tests: %u passed, 0 failed!\n", g_tests_passed);
#endif
    return 0;
}
