/*
 * test_rs_lab_menu_v1.c -- Exhaustive Host + QEMU AArch64 Pure-C Verification Suite
 *                          for Wave 46/49/51C `rs_lab_menu_c2_v1` (Unified "Rolling Shutter Lab"
 *                          + One-Click Zero-NVRAM Movie SteadyShot Auto-Active/Restore).
 *
 * Covers:
 *   1. Default-OFF boot & zero DMA / zero SteadyShot IPC during Playback / Active REC.
 *   2. ALL 7 row selections when BOTH low_rs_cp_c2_v1 + rs_gyro_rtmd_cp_c2_v1 are loaded
 *      (exact register writes, lock-free rs_get(), clean native pill policy, UXMB toasts, notify_leaf_sid).
 *   3. Sentinel guard -- Low-RS ONLY loaded (RS-Gyro RAM = 0x00000000):
 *      0 writes to RS_GYRO_CTRL_REG and 0 SteadyShot flips across ALL 7 rows.
 *   4. Sentinel guard -- RS-Gyro ONLY loaded + Flagship ff60p_2f_8lane_c2_v1 (0x46460001)
 *      at 0x00117000: 0 writes to 0x00117000 across ALL 7 rows + Put-Back!
 *   5. Sentinel guard -- NEITHER loaded (0x00000000 / 0xCAFEBABE): 0 CP writes & 0 SS flips!
 *   6. Transactional Stage-2 DMA fault rollback: restores LOW_RS_CTRL_REG cleanly!
 *   7. Wave 51C One-Click Zero-NVRAM Movie SteadyShot Auto-Active & Auto-Restore:
 *      - Standard (3) / Off (4) -> Active (2) on RS-Gyro 1.04x/1.06x, MAX, Horizon Lock +-10d/+-15d
 *      - Single-save invariant across mode switches; zero redundant floating nag pills when Active ON
 *      - Clean restore back to saved Standard/Off on Off (0), Low-RS (1), and L38 Put-Back (Movie & Playback)
 *      - Respects manual user SteadyShot override (does not clobber non-Active user choice on restore)
 *      - Dynamic Active (1) already satisfies prerequisite (0 switches, 0 restores)
 *      - Inhibited/failed auto-switch graceful fallback (3.2s toast + compact warning pill, auto-cleared by rs_avail)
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

static u32 g_sysmode        = 3u; /* Movie */
static u32 g_rec_stat       = 0u;
static u32 g_msteady        = RS_MSTEADY_ACTIVE;
static u32 g_ss_inhibited   = 0u;
static u32 g_ss_set_cnt     = 0u;
static u32 g_ss_last_new    = 0u;
static u32 g_ss_last_cur    = 0u;
static u32 g_ss_last_ipc    = 0u;
static u32 g_lrs_word       = 0u;
static u32 g_rsg_word       = 0u;
static u32 g_lrs_rd_cnt     = 0u;
static u32 g_lrs_wr_cnt     = 0u;
static u32 g_rsg_rd_cnt     = 0u;
static u32 g_rsg_wr_cnt     = 0u;
static u32 g_fail_rd_addr   = 0u;
static u32 g_fail_wr_addr   = 0u;
static u32 g_notify_cnt     = 0u;
static u32 g_draw_kicks     = 0u;
static u32 g_sdy_sleeps     = 0u;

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

u32 host_read_sysmode(void)          { return g_sysmode; }
u32 host_read_rec_status(void)       { return g_rec_stat; }
u32 host_read_movie_steadyshot(void) { return g_msteady; }
void host_notify_sid(void)           { g_notify_cnt++; }
void host_ensure_labels(void)        { g_rs_host_data.label = 1u; }
void host_kick_draw_state_b(void)    { g_draw_kicks++; }

int host_set_movie_steadyshot(u32 new_ss, u32 cur_ss, u32 send_ipc) {
    assert(new_ss == RS_MSTEADY_ACTIVE || new_ss == RS_MSTEADY_STANDARD || new_ss == RS_MSTEADY_OFF);
    assert(cur_ss == g_msteady);
    if (send_ipc && g_ss_inhibited) return 0;
    g_ss_set_cnt++;
    g_ss_last_new = new_ss;
    g_ss_last_cur = cur_ss;
    g_ss_last_ipc = send_ipc;
    g_msteady     = new_ss;
    g_draw_kicks++;
    return 1;
}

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
    g_ss_inhibited = 0u;
    g_ss_set_cnt   = 0u;
    g_ss_last_new  = 0u;
    g_ss_last_cur  = 0u;
    g_ss_last_ipc  = 0u;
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
    g_msteady = RS_MSTEADY_OFF;
    assert(rs_get() == RS_MODE_OFF);
    assert(rs_avail() == 1u);
    assert(rs_cond() == 1u);
    assert(g_lrs_rd_cnt == 0u && g_rsg_rd_cnt == 0u);
    assert(rs_commit(RS_ALIASES[5]) == 0u);
    assert(g_rs_host_data.err == RS_ERR_BAD_SYSMODE);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u);

    /* Active REC (1=Start, 2=Active) in Movie mode MUST refuse and never DMA-write or touch SteadyShot */
    g_sysmode  = 3u;
    g_rec_stat = 1u;
    assert(rs_avail() == 1u);
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_rs_host_data.err == RS_ERR_REC_ACTIVE);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "STOP REC FIRST") != NULL);
    g_rec_stat = 2u;
    assert(rs_avail() == 1u);
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_rs_host_data.err == RS_ERR_REC_ACTIVE);

    /* Ver. 2.01 Movie Standby rec_status_procam 3 & 4 MUST remain ENABLED (rs_avail == 0)! */
    g_rec_stat = 3u;
    assert(rs_avail() == 0u);
    assert(rs_commit(RS_ALIASES[1]) == 1u);
    assert(g_rs_host_data.cur_mode == RS_MODE_LOWRS);
    g_rec_stat = 4u;
    assert(rs_avail() == 0u);
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    g_lrs_wr_cnt = 0u; g_rsg_wr_cnt = 0u;

    /* Invalid alias refusal (with no staged selection) */
    g_rec_stat = 0u;
    assert(rs_commit(99999u) == 0u);
    assert(g_rs_host_data.err == RS_ERR_BAD_ALIAS);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u);

    g_tests_passed++;
}

static void test_both_loaded_all_7_rows(void) {
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);

    /* Initial read-only sync via rs_avail() + DMYL yield release verified */
    assert(rs_avail() == 0u);
    assert(g_rs_host_data.inited_mode == 1u);
    assert(g_rs_host_data.lrs_present == 1u && g_rs_host_data.rsg_present == 1u);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u);
    assert(g_sdy_ctrl.yield_req == 0u && g_sdy_ctrl.yield_releases == 1u);
    assert(rs_get() == RS_MODE_OFF);

    /* Staging browse preview via rs_set() */
    assert(rs_set(RS_MODE_MAX_STACK) == 1u);
    assert(rs_get() == RS_MODE_MAX_STACK);

    /* Row 1: Low-RS 9.75ms (FF) -> LOW_RS_ON + RS_GYRO_OFF + clean minimal pill */
    assert(rs_commit(RS_ALIASES[1]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_OFF);
    assert(g_rs_host_data.cur_mode == RS_MODE_LOWRS && rs_get() == RS_MODE_LOWRS);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "LOW-RS 9.75MS") == 0);
    assert(g_lrs_wr_cnt == 1u && g_rsg_wr_cnt == 0u);

    /* Row 2: RS-Gyro 1.04x (Active already ON -> skips redundant floating pill!) */
    assert(rs_commit(RS_ALIASES[2]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_104);
    assert(g_rs_host_data.cur_mode == RS_MODE_GYRO_104 && rs_get() == RS_MODE_GYRO_104);
    assert(find_rs_pill() == NULL);
    assert(g_lrs_wr_cnt == 2u && g_rsg_wr_cnt == 1u);

    /* Row 3: MAX: 9.75ms + 1.04x -> LOW_RS_ON + RS_GYRO_104 (skip redundant RSG write & pill!) */
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_104);
    assert(g_rs_host_data.cur_mode == RS_MODE_MAX_STACK && rs_get() == RS_MODE_MAX_STACK);
    assert(find_rs_pill() == NULL);
    assert(g_lrs_wr_cnt == 3u && g_rsg_wr_cnt == 1u);

    /* Row 4: RS-Gyro 1.06x (6%) -> LOW_RS_OFF + RS_GYRO_106 */
    assert(rs_commit(RS_ALIASES[4]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_106);
    assert(g_rs_host_data.cur_mode == RS_MODE_GYRO_106 && rs_get() == RS_MODE_GYRO_106);
    assert(find_rs_pill() == NULL);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 2u);

    /* Row 5: Horizon Lock +-10d -> LOW_RS_OFF + RS_GYRO_HL10 */
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_HL10);
    assert(g_rs_host_data.cur_mode == RS_MODE_HLOCK_10 && rs_get() == RS_MODE_HLOCK_10);
    assert(find_rs_pill() == NULL);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK ON * +-10D HW ROLL") != NULL);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 3u);

    /* Row 6: Horizon Lock +-15d -> LOW_RS_OFF + RS_GYRO_HL15 */
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_HL15);
    assert(g_rs_host_data.cur_mode == RS_MODE_HLOCK_15 && rs_get() == RS_MODE_HLOCK_15);
    assert(find_rs_pill() == NULL);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK ON * +-15D HW ROLL") != NULL);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 4u);

    /* Row 0: Off (Stock 27ms) -> LOW_RS_OFF + RS_GYRO_OFF + NATV pill cleared */
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_OFF);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF && rs_get() == RS_MODE_OFF);
    assert(find_rs_pill() == NULL);
    assert(g_lrs_wr_cnt == 4u && g_rsg_wr_cnt == 5u && g_ss_set_cnt == 0u);
    assert(g_rs_host_data.ok_cnt == 7u && g_rs_host_data.fail_cnt == 0u);
    assert(g_notify_cnt == 7u);

    g_tests_passed++;
}

static void test_lowrs_only_sentinel_guard(void) {
    /* Low-RS loaded ('LRS0'), RS-Gyro NOT loaded (0x00000000), SteadyShot = Standard (3) */
    reset_env(RS_LOW_RS_OFF, 0x00000000u);
    g_msteady = RS_MSTEADY_STANDARD;

    /* Row 1: Low-RS 9.75ms -> succeeds, 0 writes to RS_GYRO_CTRL_REG, 0 SteadyShot flips */
    assert(rs_commit(RS_ALIASES[1]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u && g_rs_host_data.cur_mode == RS_MODE_LOWRS);

    /* Row 2: RS-Gyro 1.04x -> turns Low-RS OFF, NEVER writes RS_GYRO, NEVER flips SteadyShot! */
    assert(rs_commit(RS_ALIASES[2]) == 0u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u && g_msteady == RS_MSTEADY_STANDARD);
    assert(g_rs_host_data.err == RS_ERR_NO_RSG && g_rs_host_data.cur_mode == RS_MODE_OFF);

    /* Row 3: MAX -> turns Low-RS ON, NEVER writes RS_GYRO, NEVER flips SteadyShot! */
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u && g_rs_host_data.err == RS_ERR_NO_RSG);
    assert(g_rs_host_data.cur_mode == RS_MODE_LOWRS);

    /* Row 4..6: RS-Gyro / Horizon Lock -> turns Low-RS OFF, NEVER writes RS_GYRO or SteadyShot */
    for (u32 r = 4u; r < RS_LAB_NCHOICES; r++) {
        assert(rs_commit(RS_ALIASES[r]) == 0u);
        assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == 0x00000000u);
        assert(g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u && g_rs_host_data.err == RS_ERR_NO_RSG);
    }

    /* Row 0: Off -> clean OK, still 0 RS_GYRO writes */
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == 0x00000000u);
    assert(g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u);

    g_tests_passed++;
}

static void test_rsgyro_only_protects_flagship_ff60p(void) {
    /* CRITICAL SAFETY TEST: Flagship ff60p_2f_8lane_c2_v1 holds 0x46460001 at 0x00117000!
     * RS-Gyro IS loaded (RS_GYRO_OFF). Across ALL 7 rows + Put-Back, 0x00117000 MUST NEVER BE WRITTEN! */
    const u32 flagship_ff60p = 0x46460001u;
    reset_env(flagship_ff60p, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_OFF;

    /* Row 2: RS-Gyro 1.04x -> succeeds, auto-switches SS Off->Active, Flagship untouched! */
    assert(rs_commit(RS_ALIASES[2]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_104 && g_rs_host_data.cur_mode == RS_MODE_GYRO_104);
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_OFF);

    /* Row 4..6: RS-Gyro 1.06x & Horizon Lock -> succeed, Flagship untouched, saved_ss_mode preserved! */
    assert(rs_commit(RS_ALIASES[4]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u && g_rsg_word == RS_GYRO_106);
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u && g_rsg_word == RS_GYRO_HL10);
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u && g_rsg_word == RS_GYRO_HL15);
    assert(g_rs_host_data.saved_ss_mode == RS_MSTEADY_OFF);

    /* Row 1: Low-RS 9.75ms -> disables RS-Gyro, restores SS -> Off, NEVER writes 0x00117000! */
    assert(rs_commit(RS_ALIASES[1]) == 0u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_OFF && g_rs_host_data.err == RS_ERR_NO_LRS);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_msteady == RS_MSTEADY_OFF && g_rs_host_data.saved_ss_mode == 0u);

    /* Row 3: MAX -> enables RS-Gyro 1.04x, auto-switches SS Off->Active, NEVER writes 0x00117000! */
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_104 && g_rs_host_data.err == RS_ERR_NO_LRS);
    assert(g_rs_host_data.cur_mode == RS_MODE_GYRO_104);
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_OFF);
    assert(latest_toast() && strstr(latest_toast()->text, "RS 1.04X * ACTIVE SS AUTO-ON") != NULL);

    /* Level 38 Put-Back resets RS-Gyro -> OFF & restores SS -> Off while leaving Flagship 100% untouched! */
    rs_putback();
    assert(g_lrs_word == flagship_ff60p && g_lrs_wr_cnt == 0u);
    assert(g_rsg_word == RS_GYRO_OFF && g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_msteady == RS_MSTEADY_OFF && g_rs_host_data.saved_ss_mode == 0u);
    assert(find_rs_pill() == NULL);

    g_tests_passed++;
}

static void test_neither_loaded_safe_noop(void) {
    /* Neither CP module loaded: arbitrary stock/zero words -> 0 CP writes & 0 SS switches */
    reset_env(0x00000000u, 0xCAFEBABEu);
    g_msteady = RS_MSTEADY_STANDARD;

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

    assert(g_lrs_wr_cnt == 0u && g_rsg_wr_cnt == 0u && g_ss_set_cnt == 0u);
    assert(g_msteady == RS_MSTEADY_STANDARD);
    assert(g_lrs_word == 0x00000000u && g_rsg_word == 0xCAFEBABEu);

    g_tests_passed++;
}

static void test_stage2_fault_rollback_and_putback(void) {
    /* Both loaded at OFF, SteadyShot=Standard -> Stage-2 RS-Gyro DMA write failure rolls back LOW_RS & leaves SS untouched! */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady      = RS_MSTEADY_STANDARD;
    g_fail_wr_addr = (u32)RS_GYRO_REG_ADDR;

    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(g_rs_host_data.err == RS_ERR_DMA_WR);
    assert(g_lrs_word == RS_LOW_RS_OFF); /* Rolled back! */
    assert(g_rsg_word == RS_GYRO_OFF);
    assert(g_msteady == RS_MSTEADY_STANDARD && g_ss_set_cnt == 0u);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_sdy_ctrl.yield_req == 0u);

    /* Clear fault, enable MAX -> auto-switches SS Standard->Active! */
    g_fail_wr_addr = 0u;
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_104);
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_STANDARD);
    assert(g_rs_host_data.cur_mode == RS_MODE_MAX_STACK);
    assert(find_rs_pill() == NULL);

    /* Active REC prevents putback CP DMA writes & SteadyShot restore (still clears NATV pill safely) */
    g_rec_stat = 1u;
    rs_putback();
    assert(g_lrs_word == RS_LOW_RS_ON && g_rsg_word == RS_GYRO_104);
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_STANDARD);
    assert(find_rs_pill() == NULL);
    assert(g_rs_host_data.putback_calls == 1u);

    /* Put-Back from Playback/USB sysmode (sm=4) once REC == 0: resets CP & restores SS RAM-only (send_ipc == 0)! */
    g_rec_stat = 0u;
    g_sysmode  = 4u;
    rs_putback();
    assert(g_lrs_word == RS_LOW_RS_OFF && g_rsg_word == RS_GYRO_OFF);
    assert(g_msteady == RS_MSTEADY_STANDARD && g_ss_last_ipc == 0u);
    assert(g_rs_host_data.saved_ss_mode == 0u && g_rs_host_data.ss_restores == 1u);
    assert(g_rs_host_data.cur_mode == RS_MODE_OFF);
    assert(g_rs_host_data.putback_calls == 2u);
    assert(find_rs_pill() == NULL);

    g_tests_passed++;
}

static void test_steadyshot_auto_switch_and_restore(void) {
    /* Case A: Standard (3) -> One-Click Horizon Lock +-10d -> Auto-Active (2), 0 nag pill, then switch modes, then Off restores (3) */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_STANDARD;

    assert(rs_commit(RS_ALIASES[5]) == 1u); /* Horizon Lock +-10d */
    assert(g_msteady == RS_MSTEADY_ACTIVE);
    assert(g_rs_host_data.saved_ss_mode == RS_MSTEADY_STANDARD);
    assert(g_rs_host_data.ss_auto_switches == 1u && g_ss_set_cnt == 1u && g_ss_last_ipc == 1u);
    assert(g_rs_host_data.ss_ipc_400c_cnt == 1u && g_rs_host_data.ss_ipc_400d_cnt == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK +-10D * ACTIVE SS AUTO-ON") != NULL);
    assert(find_rs_pill() == NULL);

    /* Switching to Horizon Lock +-15d while already Active keeps saved_ss_mode == Standard & avoids redundant IPC */
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_STANDARD);
    assert(g_ss_set_cnt == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK ON * +-15D HW ROLL") != NULL);
    assert(find_rs_pill() == NULL);

    /* Switching back to Off (0) restores Movie SteadyShot -> Standard (3) cleanly! */
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_msteady == RS_MSTEADY_STANDARD && g_ss_last_ipc == 1u);
    assert(g_rs_host_data.saved_ss_mode == 0u && g_rs_host_data.ss_restores == 1u);
    assert(g_rs_host_data.ss_ipc_400c_cnt == 2u && g_rs_host_data.ss_ipc_400d_cnt == 2u);
    assert(latest_toast() && strstr(latest_toast()->text, "RS LAB OFF * STEADYSHOT RESTORED") != NULL);
    assert(find_rs_pill() == NULL);

    /* Case B: Off (4) -> One-Click RS-Gyro 1.04x -> Auto-Active (2), then Low-RS 9.75ms restores Off (4)! */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_OFF;
    assert(rs_commit(RS_ALIASES[2]) == 1u); /* RS-Gyro 1.04x */
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_OFF);
    assert(latest_toast() && strstr(latest_toast()->text, "RS-GYRO 1.04X * ACTIVE SS AUTO-ON") != NULL);
    assert(find_rs_pill() == NULL);

    assert(rs_commit(RS_ALIASES[1]) == 1u); /* Low-RS 9.75ms -> restores Off (4)! */
    assert(g_msteady == RS_MSTEADY_OFF && g_rs_host_data.saved_ss_mode == 0u && g_rs_host_data.ss_restores == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "RS 9.75MS ON * STEADYSHOT RESTORED") != NULL);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "LOW-RS 9.75MS") == 0);

    /* Case C: Off (4) -> One-Click RS-Gyro 1.06x & Horizon Lock +-15d + L38 Put-Back in Movie restores with IPC */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_OFF;
    assert(rs_commit(RS_ALIASES[4]) == 1u); /* RS-Gyro 1.06x */
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_OFF);
    assert(latest_toast() && strstr(latest_toast()->text, "RS-GYRO 1.06X * ACTIVE SS AUTO-ON") != NULL);
    assert(find_rs_pill() == NULL);

    rs_putback();
    assert(g_msteady == RS_MSTEADY_OFF && g_ss_last_ipc == 1u);
    assert(g_rs_host_data.saved_ss_mode == 0u && g_rs_host_data.ss_restores == 1u);

    /* Direct Horizon Lock +-15d from Standard (3) */
    g_msteady = RS_MSTEADY_STANDARD;
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_STANDARD);
    assert(latest_toast() && strstr(latest_toast()->text, "HORIZON LOCK +-15D * ACTIVE SS AUTO-ON") != NULL);
    assert(find_rs_pill() == NULL);

    /* Case D: Respect manual user SteadyShot override (user manually flips to Dynamic Active -> Off must NOT overwrite!) */
    g_msteady = RS_MSTEADY_DYN_ACTIVE;
    u32 prev_sets = g_ss_set_cnt;
    assert(rs_commit(RS_ALIASES[0]) == 1u);
    assert(g_msteady == RS_MSTEADY_DYN_ACTIVE);
    assert(g_ss_set_cnt == prev_sets);
    assert(g_rs_host_data.saved_ss_mode == 0u);

    /* Case E: Dynamic Active (1) already satisfies Active prerequisite (0 switches, 0 restores, 0 pills) */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady = RS_MSTEADY_DYN_ACTIVE;
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(g_ss_set_cnt == 0u && g_rs_host_data.saved_ss_mode == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "RS MAX ACTIVE") != NULL);
    assert(find_rs_pill() == NULL);

    /* Case F: Inhibited / Failed auto-switch fallback (e.g. 120p) -> clear 3.2s toast + compact warning pill, auto-cleared by rs_avail() */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_msteady      = RS_MSTEADY_STANDARD;
    g_ss_inhibited = 1u;
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(g_msteady == RS_MSTEADY_STANDARD && g_rs_host_data.saved_ss_mode == 0u);
    assert(latest_toast() && latest_toast()->dur_ms == 3200u);
    assert(strstr(latest_toast()->text, "HORIZON LOCK * SET STEADYSHOT: ACTIVE") != NULL);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "SET SS: ACTIVE!") == 0);
    assert(find_rs_pill()->accent == NATV_ACCENT_WARN);

    /* MAX inhibited fallback -> gold compact warning pill */
    g_msteady = RS_MSTEADY_OFF;
    assert(rs_commit(RS_ALIASES[3]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "SET STEADYSHOT: ACTIVE") != NULL);
    assert(find_rs_pill() && strcmp(find_rs_pill()->text, "9.75+SET SS ACT") == 0);

    /* User manually switches SteadyShot -> Active (2): rs_avail() clears the warning pill! */
    g_ss_inhibited = 0u;
    g_msteady      = RS_MSTEADY_ACTIVE;
    assert(rs_avail() == 0u);
    assert(find_rs_pill() == NULL);

    /* Case G: Stills mode (sm=2) auto-switch & already-Active toast + missing-driver CLI hints */
    reset_env(RS_LOW_RS_OFF, RS_GYRO_OFF);
    g_sysmode = 2u;
    g_msteady = RS_MSTEADY_STANDARD;
    assert(rs_commit(RS_ALIASES[5]) == 1u);
    assert(g_msteady == RS_MSTEADY_ACTIVE && g_rs_host_data.saved_ss_mode == RS_MSTEADY_STANDARD);
    assert(latest_toast() && strstr(latest_toast()->text, "HLOCK +-10D * SS AUTO-ON (MOVIE)") != NULL);
    assert(rs_commit(RS_ALIASES[6]) == 1u);
    assert(latest_toast() && strstr(latest_toast()->text, "SWITCH TO MOVIE") != NULL);
    assert(rs_commit(RS_ALIASES[1]) == 1u);
    assert(g_msteady == RS_MSTEADY_STANDARD && g_rs_host_data.saved_ss_mode == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "SWITCH TO MOVIE") != NULL);

    reset_env(0x00000000u, 0x00000000u);
    assert(rs_commit(RS_ALIASES[1]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --lab-lowrs") != NULL);
    assert(rs_commit(RS_ALIASES[2]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --rs-gyro") != NULL);
    assert(rs_commit(RS_ALIASES[3]) == 0u);
    assert(latest_toast() && strstr(latest_toast()->text, "NEEDS --lab-lowrs / --rs-gyro") != NULL);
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
    test_steadyshot_auto_switch_and_restore();

#if defined(__aarch64__)
    printf("TARGET=AArch64 rs_lab_menu_c2_v1 tests: %u passed, 0 failed!\n", g_tests_passed);
#else
    printf("TARGET=Host rs_lab_menu_c2_v1 tests: %u passed, 0 failed!\n", g_tests_passed);
#endif
    return 0;
}
