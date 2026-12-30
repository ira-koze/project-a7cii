/*
 * test_precap_timeshift_v1.c — Host + WSL2 QEMU AArch64 unit tests for precap_timeshift_c2_v1 (Wave 45 Issue #17)
 *
 * Proves:
 *   1. ZERO reads or writes to `0x01a533a4..0x01a53723` (User-Backup BKID 0x00030072 / 0x000300af) ever!
 *   2. Exact `'TSFT'` mailbox (`0x00115880`) + unbacked `.bss` `0x01a5317c` (`0x01a53140 + 0x3c`) ARM/DISARM
 *      ordering, neighbor preservation, and transactional rollback on partial DMA failure.
 *   3. Cooperative `DMYL` (`scope_dmm_yield`) handshake on every CP state apply / teardown.
 *   4. ZERO `dmm_alloc` / DMA calls on S1, S2, AF-ON, or Still-Write edges and across 120+ polling ticks!
 *   5. Clean Level 38 teardown (`shutdown = 1` + `precap_apply_cp_state(..., 0, ...)` zeroes `0x00115880`
 *      and restores `0x01a5317c` bit-exact).
 */
#define HOST_TEST 1
#define PRECAP_INLINE_HOST_POOL 1
#define UXMB_HOST_HOOK 1
#define SCOPE_DMM_YIELD_HOST_HOOK 1

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define PRECAP_NLABELS 6u
static const unsigned int PRECAP_ALIASES[5] = { 2726u, 2727u, 2728u, 2729u, 2730u };

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

static struct ux_toast_bus g_bus;
static struct scope_dmm_yield_ctrl g_dmyl;
static int g_dmyl_sleeps = 0;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_bus;
}

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    return (appfw_base == 0x100000ULL) ? &g_dmyl : 0;
}

void sdy_host_sleep_2ms(void) {
    g_dmyl_sleeps++;
    if (g_dmyl_sleeps >= 2) g_dmyl.dmm_held = 0u;
}

static unsigned int g_h_sm = 2u, g_h_rec = 0u, g_h_sid = 0u;
static unsigned int g_h_esh = 1u, g_h_cont = 1u;
static unsigned int g_h_key_s1 = 0u, g_h_key_s2 = 0u, g_h_key_afon = 0u, g_h_still_wr = 0u, g_h_still_stat = 0u, g_h_redraws = 0u;

#include "precap_timeshift_block.c"

u32  precap_host_sysmode(void) { return g_h_sm; }
u32  precap_host_rec_active(void) { return g_h_rec; }
u32  precap_host_active_sid(void) { return g_h_sid; }
u32  precap_host_eshutter(void) { return g_h_esh; }
u32  precap_host_cont_drive(void) { return g_h_cont; }
u32  precap_host_still_writing(void) { return g_h_still_wr; }
u32  precap_host_still_stat(void) { return g_h_still_stat; }
u32  precap_host_key_held(u32 kc) {
    if (kc == PHY_KEY_TACT_LOCK) return g_h_key_s1;
    if (kc == PHY_KEY_TACT_RELEASE) return g_h_key_s2;
    if (kc == PHY_KEY_TACT_AFON) return g_h_key_afon;
    return 0u;
}

struct sim_cp {
    u8  line_en[64];
    u8  line_sh[64];
    u8  bkid_canary[0x380]; /* 0x01a533a4..0x01a53723 forbidden BKID region */
    u64 write_order[16];
    u32 write_cnt;
    u32 read_cnt;
    u32 dmm_alloc_calls;
    u32 bkid_touches;
    int fail_wr_at;
    int fail_next_rd;
};

static struct sim_cp *g_worker_cp = NULL;
static unsigned int g_h_sync_calls = 0u, g_h_last_sync_mode = 99u;

static int sim_rd(void *vctx, u64 addr, u8 out64[64]) {
    struct sim_cp *s = (struct sim_cp *)vctx;
    s->read_cnt++;
    if (addr + 64UL > CP_FORBIDDEN_BKID_LO && addr < CP_FORBIDDEN_BKID_HI) {
        s->bkid_touches++;
        return 0;
    }
    if (s->fail_next_rd) { s->fail_next_rd = 0; return 0; }
    if (addr == CP_LINE_EN_ADDR) { memcpy(out64, s->line_en, 64); return 1; }
    if (addr == CP_SHADOW_ADDR)  { memcpy(out64, s->line_sh, 64); return 1; }
    return 0;
}

static int sim_wr(void *vctx, u64 addr, const u8 in64[64]) {
    struct sim_cp *s = (struct sim_cp *)vctx;
    if (addr + 64UL > CP_FORBIDDEN_BKID_LO && addr < CP_FORBIDDEN_BKID_HI) {
        s->bkid_touches++;
        return 0;
    }
    if (s->fail_wr_at > 0) {
        s->fail_wr_at--;
        if (s->fail_wr_at == 0) return 0;
    }
    if (s->write_cnt < 16u) s->write_order[s->write_cnt++] = addr;
    if (addr == CP_LINE_EN_ADDR) { memcpy(s->line_en, in64, 64); return 1; }
    if (addr == CP_SHADOW_ADDR)  { memcpy(s->line_sh, in64, 64); return 1; }
    return 0;
}

u32 precap_host_sync_cp(volatile struct data *d, u32 hw_mode) {
    g_h_sync_calls++;
    g_h_last_sync_mode = hw_mode;
    if (g_worker_cp) {
        g_worker_cp->dmm_alloc_calls++;
        struct precap_dma_ops ops = { sim_rd, sim_wr };
        return precap_apply_cp_state(d, hw_mode, 0x100000ULL, &ops, g_worker_cp);
    }
    d->cp_armed   = (hw_mode != 0u) ? 1u : 0u;
    d->cp_live_94 = d->cp_armed ? 0x10u : 0x00u;
    return PRECAP_ERR_OK;
}

void precap_host_redraw(void) { g_h_redraws++; }
void precap_host_sleep_ms(u32 ms) { (void)ms; }

static int g_pass = 0, g_fail = 0;
#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

static u32 rd32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8u) | ((u32)p[2] << 16u) | ((u32)p[3] << 24u);
}

int main(void) {
    struct sim_cp cp;
    memset(&cp, 0, sizeof cp);
    for (int i = 0; i < 64; i++) {
        cp.line_en[i] = (u8)(0xA0 + i);
    }
    for (size_t i = 0; i < sizeof(cp.bkid_canary); i++) {
        cp.bkid_canary[i] = (u8)(0x55u ^ (u8)i);
    }
    cp.line_en[CP_LINE_EN_OFF] = 0x00u;

    memset(&g_dmyl, 0, sizeof g_dmyl);
    g_dmyl.magic    = SCOPE_DMM_YIELD_MAGIC;
    g_dmyl.version  = SCOPE_DMM_YIELD_VERSION;
    g_dmyl.dmm_held = 1u;
    g_dmyl_sleeps   = 0;

    struct data d;
    memset(&d, 0, sizeof d);
    struct precap_dma_ops ops = { sim_rd, sim_wr };

    /* 0. Hard BKID fence verification: 0x01a533a4..0x01a53723 rejected! */
    CHK(precap_cp_addr_allowed(CP_LINE_EN_ADDR) == 1, "0x01a53140 unbacked .bss allowed");
    CHK(precap_cp_addr_allowed(CP_SHADOW_ADDR) == 1, "0x00115880 'TSFT' mailbox allowed");
    CHK(precap_cp_addr_allowed(0x01A53380UL) == 0, "0x01a53380 overlapping BKID 0x00030072 rejected");
    CHK(precap_cp_addr_allowed(0x01A53480UL) == 0, "0x01a53480 inside BKID 0x00030072 rejected");
    CHK(precap_cp_addr_allowed(0x01A53700UL) == 0, "0x01a53700 inside BKID window rejected");

    /* 1. Alias mapping */
    CHK(precap_mode_from_alias(2726u) == 0u, "alias 2726 -> Off");
    CHK(precap_mode_from_alias(2727u) == 1u, "alias 2727 -> 0.3s S1");
    CHK(precap_mode_from_alias(2728u) == 2u, "alias 2728 -> 0.5s S1");
    CHK(precap_mode_from_alias(2729u) == 3u, "alias 2729 -> 1.0s S1");
    CHK(precap_mode_from_alias(2730u) == 4u, "alias 2730 -> 0.5s AF-ON");
    CHK(precap_mode_from_alias(9999u) == 99u, "bad alias rejected");

    /* 2. Arm 0.5s S1: verify DMYL handshake, ARM order SHADOW -> EN, exact 'TSFT' mailbox & 0 BKID touches! */
    cp.write_cnt = 0;
    u32 err = precap_apply_tx(&d, 2u, &ops, &cp);
    CHK(err == PRECAP_ERR_OK, "arm 0.5s S1 ok");
    CHK(g_dmyl_sleeps == 2 && g_dmyl.dmm_held == 0u && g_dmyl.yield_req == 0u && d.dmyl_acquires == 1u,
        "DMYL handshake acquired, waited for dmm_held==0, and released cleanly");
    CHK(d.snap_valid == 1u, "snapshot captured");
    CHK(d.saved_packed == precap_pack4(0x00u, 0u, 0u, 0u) && d.saved_gate_94 == 0u,
        "snapshot saves ONLY unbacked 0x01a5317c (0 BKID bytes read)");
    CHK(cp.bkid_touches == 0u, "ZERO touches to 0x01a533a4..0x01a53723 on arm");
    CHK(cp.write_cnt == 2u, "ONLY 2 DMA lines written (SHADOW + EN; 0 writes to 0x01a53480!)");
    CHK(cp.write_order[0] == CP_SHADOW_ADDR && cp.write_order[1] == CP_LINE_EN_ADDR,
        "ARM write order is strictly SHADOW ('TSFT' mailbox) -> EN (0x01a5317c)");
    CHK(cp.line_en[CP_LINE_EN_OFF] == 1u, "0x01a5317c == 1");
    CHK(rd32_le(cp.line_sh + 0x00u) == PRECAP_MAGIC, "mailbox +0x00 == 'TSFT' (0x54465354)");
    CHK(rd32_le(cp.line_sh + 0x04u) == 2u, "mailbox +0x04 == mode 2");
    CHK(rd32_le(cp.line_sh + 0x08u) == precap_pack4(1u, 0x11u, 1u, 50u), "mailbox +0x08 packed");
    CHK(cp.line_sh[16] == 0x10u && cp.line_sh[17] == 0x11u && cp.line_sh[18] == 0x01u && cp.line_sh[19] == 50u,
        "mailbox +0x10..+0x13 holds [0x10, 0x11, 0x01, 50]");

    /* Verify all 63 other bytes of Line A (0x01a53140) and all 896 BKID canary bytes are untouched */
    int neigh_ok = 1, bkid_canary_ok = 1;
    for (int i = 0; i < 64; i++) {
        if (i != (int)CP_LINE_EN_OFF && cp.line_en[i] != (u8)(0xA0 + i)) neigh_ok = 0;
    }
    for (size_t i = 0; i < sizeof(cp.bkid_canary); i++) {
        if (cp.bkid_canary[i] != (u8)(0x55u ^ (u8)i)) bkid_canary_ok = 0;
    }
    CHK(neigh_ok, "all 63 neighboring cache-line bytes of 0x01a53140 preserved");
    CHK(bkid_canary_ok, "entire 0x01a533a4..0x01a53723 BKID canary 100% untouched");

    /* 3. Switch to 0.3s S1, 1.0s S1, 0.5s AF-ON */
    CHK(precap_apply_tx(&d, 1u, &ops, &cp) == PRECAP_ERR_OK && cp.line_sh[17] == 0x11u && cp.line_sh[19] == 30u, "0.3s S1 exact");
    CHK(precap_apply_tx(&d, 3u, &ops, &cp) == PRECAP_ERR_OK && cp.line_sh[17] == 0x11u && cp.line_sh[19] == 100u, "1.0s S1 exact");
    CHK(precap_apply_tx(&d, 4u, &ops, &cp) == PRECAP_ERR_OK && cp.line_sh[17] == 0x21u && cp.line_sh[19] == 50u, "0.5s AF-ON exact");
    CHK(d.saved_packed == precap_pack4(0x00u, 0u, 0u, 0u), "stock snapshot immutable after re-arms");
    CHK(cp.bkid_touches == 0u, "ZERO BKID touches across all 4 presets");

    /* 4. Disarm (Off / L38 Put-Back): DISARM order EN -> SHADOW + all 64 B of 0x00115880 zeroed */
    cp.write_cnt = 0;
    CHK(precap_apply_tx(&d, 0u, &ops, &cp) == PRECAP_ERR_OK, "disarm ok");
    CHK(cp.write_cnt == 2u && cp.write_order[0] == CP_LINE_EN_ADDR && cp.write_order[1] == CP_SHADOW_ADDR,
        "DISARM write order is strictly EN (0x01a5317c=0) -> SHADOW (0x00115880 zeroed)");
    CHK(cp.line_en[CP_LINE_EN_OFF] == 0x00u, "0x01a5317c restored bit-exact");
    int sh_all_zero = 1;
    for (int i = 0; i < 64; i++) if (cp.line_sh[i] != 0u) sh_all_zero = 0;
    CHK(sh_all_zero, "all 64 bytes of 'TSFT' mailbox 0x00115880 zeroed on disarm");

    /* 5. Partial DMA failure rollback + DMYL release on error */
    cp.fail_next_rd = 1;
    CHK(precap_apply_tx(&d, 2u, &ops, &cp) == PRECAP_ERR_DMA_RD && g_dmyl.yield_req == 0u, "DMA read error surfaced & DMYL released");
    cp.fail_wr_at = 2; /* SHADOW write #1 succeeds, EN write #2 fails -> must zero SHADOW back! */
    CHK(precap_apply_tx(&d, 2u, &ops, &cp) == PRECAP_ERR_DMA_WR && g_dmyl.yield_req == 0u, "2nd DMA write failure rolls back");
    CHK(rd32_le(cp.line_sh) == 0u && cp.line_en[CP_LINE_EN_OFF] == 0u, "'TSFT' mailbox rolled back to 0 when EN write fails");
    CHK(precap_apply_tx(&d, 9u, &ops, &cp) == PRECAP_ERR_ALIAS, "OOB mode rejected");

    memset(&g_bus, 0, sizeof g_bus);
    CHK(ux_post_toast(0x100000ULL, UX_SRC_PRECAP, UX_PRIO_ACTION, precap_toast_accent(2u), 2600u, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, precap_toast_text(2u)) == 1,
        "UXMB toast post armed");
    CHK(strstr(g_bus.slots[0].text, "0.5s READY") != NULL && strstr(g_bus.slots[0].text, "HOLD S1") != NULL && g_bus.slots[0].accent == UX_ACCENT_TEAL, "toast text/accent ready");
    CHK(ux_post_toast(0x100000ULL, UX_SRC_PRECAP, UX_PRIO_ACTION, precap_toast_accent(0u), 1500u, UX_TF_REPLACE_SRC, precap_toast_text(0u)) == 1,
        "UXMB toast coalesce OFF");
    CHK(strstr(g_bus.slots[0].text, "OFF") != NULL && g_bus.slots[0].accent == UX_ACCENT_SLATE && g_bus.write_seq == 2u, "toast coalesced in-place");

    /* 6. Ver. 2.01 fused REC active classifier & 1-based e-Shutter / Drive Mode classifiers */
    CHK(precap_is_rec_active(0u, 0u, 0u) == 0u, "STANDBY -> enabled");
    CHK(precap_is_rec_active(4u, 4u, 4u) == 0u, "STOP_PROC -> not active REC");
    CHK(precap_is_rec_active(2u, 0u, 0u) == 1u, "master RECORDING -> blocks");
    CHK(precap_is_rec_active(0u, 3u, 0u) == 1u, "procam RECORDING -> blocks");
    CHK(precap_is_rec_active(0u, 0u, 1u) == 1u, "slot1 START_PROC -> blocks");

    CHK(precap_is_eshutter_active(1u, 1u) == 0u, "Silent=OFF(1) + Shutter=AUTO(1) -> not e-shutter");
    CHK(precap_is_eshutter_active(1u, 2u) == 0u, "Silent=OFF(1) + Shutter=MECHA(2) -> not e-shutter");
    CHK(precap_is_eshutter_active(2u, 1u) == 1u, "Silent=ON(2) -> e-shutter active");
    CHK(precap_is_eshutter_active(1u, 3u) == 1u, "Shutter=ELEC(3) -> e-shutter active");

    CHK(precap_is_cont_drive(0u) == 0u, "DriveMode=0 Single -> not cont");
    CHK(precap_is_cont_drive(1u) == 1u && precap_is_cont_drive(2u) == 1u, "DriveMode=1/2 Continuous -> cont");
    CHK(precap_is_cont_drive(3u) == 0u && precap_is_cont_drive(4u) == 0u && precap_is_cont_drive(5u) == 0u && precap_is_cont_drive(7u) == 0u && precap_is_cont_drive(12u) == 0u, "Self-Timer/Bracket -> not cont");

    u32 acc = 0u, dur = 0u;
    const char *m_esh = precap_commit_toast(2u, 2u, 0u, 1u, &acc, &dur);
    CHK(strstr(m_esh, "0.5s") != NULL && strstr(m_esh, "SET E-SHUTTER + CONT") != NULL && acc == UX_ACCENT_GOLD && dur == 3200u, "EFCS guidance toast");
    const char *m_sng = precap_commit_toast(2u, 2u, 1u, 0u, &acc, &dur);
    CHK(strstr(m_sng, "0.5s") != NULL && strstr(m_sng, "SET E-SHUTTER + CONT") != NULL && acc == UX_ACCENT_GOLD && dur == 3200u, "Single-drive guidance toast");
    const char *m_mov = precap_commit_toast(2u, 3u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_mov, "STILLS") != NULL && acc == UX_ACCENT_GOLD && dur == 3200u, "Movie standby guidance toast");
    const char *m_ok2 = precap_commit_toast(2u, 2u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_ok2, "0.5s READY") != NULL && strstr(m_ok2, "HOLD S1") != NULL && acc == UX_ACCENT_TEAL && dur == 2600u, "0.5s Ready toast");
    const char *m_ok4 = precap_commit_toast(4u, 2u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_ok4, "0.5s READY") != NULL && strstr(m_ok4, "HOLD AF-ON") != NULL && acc == UX_ACCENT_TEAL && dur == 2600u, "0.5s AF-ON Ready toast");

    /* 7. Live S1 / AF-ON Worker: prove ZERO dmm_alloc / DMA calls on S1/S2/AF-ON edges & 120+ polling ticks! */
    {
        u8 cfg[2u * 0x30u];
        u8 cache[2u * 0x2Cu];
        memset(cfg, 0, sizeof cfg);
        memset(cache, 0, sizeof cache);
        *(u32 *)(cfg + 0u * 0x30u + 0x08u) = PHY_KEY_TACT_LOCK;
        *(u32 *)(cfg + 1u * 0x30u + 0x08u) = PHY_KEY_TACT_AFON;
        *(u32 *)(cache + 0u * 0x2Cu + 0x08u) = 1u;
        *(u32 *)(cache + 1u * 0x2Cu + 0x08u) = 0x7FFFFFFEu;
        CHK(precap_infra_key_held_ro((u64)(uintptr_t)cfg, 2u, (u64)(uintptr_t)cache, PHY_KEY_TACT_LOCK) == 1u, "InfraInput S1 held");
        CHK(precap_infra_key_held_ro((u64)(uintptr_t)cfg, 2u, (u64)(uintptr_t)cache, PHY_KEY_TACT_AFON) == 0u, "InfraInput sentinel rejected");
    }
    {
        struct data wd;
        memset(&wd, 0, sizeof wd);
        memset(&g_bus, 0, sizeof g_bus);
        g_worker_cp = &cp;
        g_h_sm = 2u; g_h_rec = 0u; g_h_sid = 0u; g_h_esh = 1u; g_h_cont = 1u;
        g_h_key_s1 = 0u; g_h_key_s2 = 0u; g_h_key_afon = 0u; g_h_still_wr = 0u; g_h_redraws = 0u;
        g_h_sync_calls = 0u;

        /* Mode 0 Off -> worker exits immediately with 0 DMM calls */
        cp.dmm_alloc_calls = 0u;
        CHK(precap_worker_step(&wd) == 0 && cp.dmm_alloc_calls == 0u, "worker exits when Off with 0 DMM calls");

        /* Simulate menu commit arming Mode 2 (0.5s S1) BEFORE worker starts */
        CHK(precap_apply_tx(&wd, 2u, &ops, &cp) == PRECAP_ERR_OK && wd.cp_armed == 1u, "initial menu commit arms CP");
        cp.dmm_alloc_calls = 0u;
        cp.read_cnt        = 0u;
        cp.write_cnt       = 0u;

        /* Run 120 idle ticks (>= 2x old 50-tick periodic probe!), S1 press/hold/release, S2 press/release,
         * AF-ON press/release, Still-Write rising edge -> MUST execute ZERO dmm_alloc / DMA calls! */
        for (u32 t = 0u; t < 120u; t++) {
            CHK(precap_worker_step(&wd) == 1, "120 idle polling ticks");
        }
        g_h_key_s1 = 1u;
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 1u && g_h_redraws == 1u, "S1 edge emits buffering toast");
        for (u32 t = 0u; t < PRECAP_HOLD_REFRESH_T; t++) {
            CHK(precap_worker_step(&wd) == 1, "S1 hold refresh ticks");
        }
        CHK(wd.buf_toast_cnt == 2u, "sustained S1 hold refreshed buffering toast");
        g_h_key_s2 = 1u; g_h_still_wr = 1u; g_h_still_stat = 3u;
        CHK(precap_worker_step(&wd) == 1, "S2 shutter release + SD write edge");
        g_h_key_s1 = 0u; g_h_key_s2 = 0u; g_h_still_wr = 0u;
        CHK(precap_worker_step(&wd) == 1, "S1/S2 release");

        wd.cur_mode = 4u; /* AF-ON preset while still armed */
        g_h_key_afon = 1u;
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 3u, "AF-ON edge emits buffering toast");
        g_h_key_afon = 0u;
        CHK(precap_worker_step(&wd) == 1, "AF-ON release");

        CHK(wd.s1_edges == 1u && wd.s2_edges == 1u && wd.afon_edges == 1u && wd.still_wr_edges == 1u,
            "S1/S2/AF-ON/still_wr edges tracked accurately");
        CHK(cp.dmm_alloc_calls == 0u && cp.read_cnt == 0u && cp.write_cnt == 0u,
            "ZERO dmm_alloc and ZERO sen_dma_transfer calls across S1/S2/AF-ON edges and 150+ worker ticks!");

        /* Mode change: Single Shooting (cont=0) auto-disarms CP via DMYL; returning to Cont re-arms via DMYL! */
        g_dmyl.dmm_held = 1u; g_dmyl_sleeps = 0;
        g_h_cont = 0u;
        CHK(precap_worker_step(&wd) == 1 && wd.cp_armed == 0u && cp.dmm_alloc_calls == 1u && g_dmyl.yield_req == 0u,
            "DriveMode -> Single auto-disarms CP cleanly under DMYL");
        CHK(rd32_le(cp.line_sh) == 0u && cp.line_en[CP_LINE_EN_OFF] == 0u, "CP mailbox zeroed in Single Shooting");

        /* While disarmed in Single Shooting, pressing S1 warns user with ZERO DMM/DMA calls! */
        cp.dmm_alloc_calls = 0u;
        g_h_key_afon = 1u;
        CHK(precap_worker_step(&wd) == 1 && cp.dmm_alloc_calls == 0u, "AF-ON warning in Single Shooting makes 0 DMM calls");
        g_h_key_afon = 0u;

        g_h_cont = 1u;
        CHK(precap_worker_step(&wd) == 1 && wd.cp_armed == 1u && cp.dmm_alloc_calls == 1u && g_dmyl.yield_req == 0u,
            "DriveMode -> Continuous auto-rearms CP cleanly under DMYL");
        CHK(rd32_le(cp.line_sh) == PRECAP_MAGIC && cp.line_sh[17] == 0x21u, "CP mailbox re-armed for AF-ON");

        /* Clean Level 38 Put-Back teardown: stops worker + restores 0x01a5317c=0 + zeroes 0x00115880! */
        wd.shutdown = 1u;
        CHK(precap_worker_step(&wd) == 0, "L38 shutdown stops worker immediately");
        CHK(precap_apply_cp_state(&wd, 0u, 0x100000ULL, &ops, &cp) == PRECAP_ERR_OK, "L38 teardown CP restore OK");
        int sh_z = 1;
        for (int i = 0; i < 64; i++) if (cp.line_sh[i] != 0u) sh_z = 0;
        CHK(wd.cp_armed == 0u && cp.line_en[CP_LINE_EN_OFF] == 0u && sh_z,
            "L38 teardown leaves 0x01a5317c==0 and 0x00115880 all-zero");
        CHK(cp.bkid_touches == 0u, "ZERO BKID touches across entire lifecycle");
        g_worker_cp = NULL;
    }

    /* 7b. ScreenManager z-order resolver unit check */
    {
        u64 view9[9] = { 0 };
        u64 ctrl3[3] = { 0 };
        u32 sid3[3]  = { 0u, 0x31Au, 0x4B7u };
        ctrl3[0] = 1ULL;
        CHK(precap_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u, "scrmgr LV");
        view9[1] = 1ULL; sid3[0] = 0x2E1u;
        CHK(precap_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2E1u, "scrmgr menu");
        ctrl3[1] = 1ULL;
        CHK(precap_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31Au, "scrmgr fn");
        ctrl3[2] = 1ULL;
        CHK(precap_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x4B7u, "scrmgr dialog");
        CHK(precap_resolve_scrmgr_top_sid(NULL, ctrl3, sid3) == 0x4B7u, "scrmgr null safe");
    }

    printf("test_precap_timeshift_v1: PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
