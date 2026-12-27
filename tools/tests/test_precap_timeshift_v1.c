/*
 * test_precap_timeshift_v1.c — Host + WSL2 QEMU AArch64 unit tests for precap_timeshift_c2_v1
 */
#define HOST_TEST 1
#define PRECAP_INLINE_HOST_POOL 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define PRECAP_NLABELS 6u
static const unsigned int PRECAP_ALIASES[5] = { 2726u, 2727u, 2728u, 2729u, 2730u };

#include "ux_toast_bus.h"

static struct ux_toast_bus g_bus;
static unsigned int g_h_sm = 2u, g_h_rec = 0u, g_h_sid = 0u;
static unsigned int g_h_esh = 1u, g_h_cont = 1u;
static unsigned int g_h_key_s1 = 0u, g_h_key_s2 = 0u, g_h_key_afon = 0u, g_h_still_wr = 0u, g_h_still_stat = 0u, g_h_redraws = 0u;
static unsigned int g_h_cp_probe_val = 0x54012101u;
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_bus;
}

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
static unsigned int g_h_sync_calls = 0u, g_h_last_sync_mode = 99u;
void precap_host_probe_cp(volatile struct data *d) {
    d->cp_live_packed = g_h_cp_probe_val;
    d->cp_live_94 = d->cp_armed ? 0x10u : 0x00u;
    d->cp_probe_ok = 1u;
}
u32 precap_host_sync_cp(volatile struct data *d, u32 hw_mode) {
    g_h_sync_calls++;
    g_h_last_sync_mode = hw_mode;
    d->cp_armed = (hw_mode != 0u) ? 1u : 0u;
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

struct sim_cp {
    u8 line_en[64];
    u8 line_cfg[64];
    u8 line_sh[64];
    u64 write_order[16];
    u32 write_cnt;
    int fail_next_wr;
    int fail_next_rd;
};

static int sim_rd(void *vctx, u64 addr, u8 out64[64]) {
    struct sim_cp *s = (struct sim_cp *)vctx;
    if (s->fail_next_rd) { s->fail_next_rd = 0; return 0; }
    if (addr == CP_LINE_EN_ADDR)  { memcpy(out64, s->line_en, 64);  return 1; }
    if (addr == CP_LINE_CFG_ADDR) { memcpy(out64, s->line_cfg, 64); return 1; }
    if (addr == CP_SHADOW_ADDR)   { memcpy(out64, s->line_sh, 64);  return 1; }
    return 0;
}

static int sim_wr(void *vctx, u64 addr, const u8 in64[64]) {
    struct sim_cp *s = (struct sim_cp *)vctx;
    if (s->fail_next_wr) { s->fail_next_wr = 0; return 0; }
    if (s->write_cnt < 16u) s->write_order[s->write_cnt++] = addr;
    if (addr == CP_LINE_EN_ADDR)  { memcpy(s->line_en, in64, 64);  return 1; }
    if (addr == CP_LINE_CFG_ADDR) { memcpy(s->line_cfg, in64, 64); return 1; }
    if (addr == CP_SHADOW_ADDR)   { memcpy(s->line_sh, in64, 64);  return 1; }
    return 0;
}

int main(void) {
    struct sim_cp cp;
    memset(&cp, 0, sizeof cp);
    /* Populate non-zero sentinel neighbors to prove strict preservation (incl. +0x14 debug byte!) */
    for (int i = 0; i < 64; i++) {
        cp.line_en[i]  = (u8)(0xA0 + i);
        cp.line_cfg[i] = (u8)(0x30 + i);
    }
    /* Stock Ver. 2.01 values */
    cp.line_en[CP_LINE_EN_OFF] = 0x00u;
    cp.line_cfg[0x14]          = 0x04u; /* stock 0x01a53494: bit 4=0, other bits MUST be preserved! */
    cp.line_cfg[0x15]          = 0x02u; /* arbitrary stock snapshot value */
    cp.line_cfg[0x16]          = 0x03u;
    cp.line_cfg[0x17]          = 0x04u;

    struct data d;
    memset(&d, 0, sizeof d);
    struct precap_dma_ops ops = { sim_rd, sim_wr };

    /* 1. Alias mapping */
    CHK(precap_mode_from_alias(2726u) == 0u, "alias 2726 -> Off");
    CHK(precap_mode_from_alias(2727u) == 1u, "alias 2727 -> 0.3s S1");
    CHK(precap_mode_from_alias(2728u) == 2u, "alias 2728 -> 0.5s S1");
    CHK(precap_mode_from_alias(2729u) == 3u, "alias 2729 -> 1.0s S1");
    CHK(precap_mode_from_alias(2730u) == 4u, "alias 2730 -> 0.5s AF-ON");
    CHK(precap_mode_from_alias(9999u) == 99u, "bad alias rejected");

    /* 2. Arm 0.5s S1: verify snapshot captured, ARM order is CFG -> EN -> SHADOW, exact bitfields */
    cp.write_cnt = 0;
    u32 err = precap_apply_tx(&d, 2u, &ops, &cp);
    CHK(err == PRECAP_ERR_OK, "arm 0.5s S1 ok");
    CHK(d.snap_valid == 1u, "snapshot captured");
    CHK(d.saved_packed == precap_pack4(0x00u, 0x02u, 0x03u, 0x04u), "exact stock snapshot saved");
    CHK(cp.write_cnt == 3u, "3 DMA lines written");
    CHK(cp.write_order[0] == CP_LINE_CFG_ADDR && cp.write_order[1] == CP_LINE_EN_ADDR && cp.write_order[2] == CP_SHADOW_ADDR,
        "ARM write order is CFG -> EN -> SHADOW");
    CHK(cp.line_en[CP_LINE_EN_OFF] == 1u, "0x01a5317c == 1");
    CHK(cp.line_cfg[0x14] == 0x14u && d.saved_gate_94 == 0x04u, "0x01a53494 sets ONLY bit 4 (0x10) while preserving stock bits");
    CHK(cp.line_cfg[0x15] == 0x11u, "0x01a53495 == 0x11 (enable|S1)");
    CHK(cp.line_cfg[0x16] == 0x01u, "0x01a53496 == 1 (time mode)");
    CHK(cp.line_cfg[0x17] == 50u,   "0x01a53497 == 50 (500 ms)");
    u32 *sh = (u32 *)cp.line_sh;
    CHK(sh[0] == PRECAP_MAGIC && sh[1] == 2u && sh[2] == precap_pack4(1u, 0x11u, 1u, 50u), "shadow reg matches 0.5s S1");

    /* Verify all 63 other bytes of Line A and 61 other bytes of Line B are untouched */
    int neigh_ok = 1;
    for (int i = 0; i < 64; i++) {
        if (i != (int)CP_LINE_EN_OFF && cp.line_en[i] != (u8)(0xA0 + i)) neigh_ok = 0;
        if (i != 0x14 && i != 0x15 && i != 0x16 && i != 0x17 && cp.line_cfg[i] != (u8)(0x30 + i)) neigh_ok = 0;
    }
    CHK(neigh_ok, "neighboring cache-line bytes 100% preserved");

    /* 3. Switch to 0.3s S1, 1.0s S1, 0.5s AF-ON (snapshot must NOT be overwritten!) */
    CHK(precap_apply_tx(&d, 1u, &ops, &cp) == PRECAP_ERR_OK && cp.line_cfg[0x15] == 0x11u && cp.line_cfg[0x17] == 30u, "0.3s S1 exact");
    CHK(precap_apply_tx(&d, 3u, &ops, &cp) == PRECAP_ERR_OK && cp.line_cfg[0x15] == 0x11u && cp.line_cfg[0x17] == 100u, "1.0s S1 exact");
    CHK(precap_apply_tx(&d, 4u, &ops, &cp) == PRECAP_ERR_OK && cp.line_cfg[0x15] == 0x21u && cp.line_cfg[0x17] == 50u, "0.5s AF-ON exact");
    CHK(d.saved_packed == precap_pack4(0x00u, 0x02u, 0x03u, 0x04u), "stock snapshot immutable after re-arms");

    /* 4. Disarm (Off / Put-Back): DISARM order EN -> CFG -> SHADOW + bit-exact stock restore */
    cp.write_cnt = 0;
    CHK(precap_apply_tx(&d, 0u, &ops, &cp) == PRECAP_ERR_OK, "disarm ok");
    CHK(cp.write_order[0] == CP_LINE_EN_ADDR && cp.write_order[1] == CP_LINE_CFG_ADDR && cp.write_order[2] == CP_SHADOW_ADDR,
        "DISARM write order is EN -> CFG -> SHADOW");
    CHK(cp.line_en[CP_LINE_EN_OFF] == 0x00u, "0x01a5317c restored bit-exact");
    CHK(cp.line_cfg[0x14] == 0x04u, "0x01a53494 restored bit-exact on Off");
    CHK(cp.line_cfg[0x15] == 0x02u && cp.line_cfg[0x16] == 0x03u && cp.line_cfg[0x17] == 0x04u, "0x01a53495..97 restored bit-exact");
    CHK(sh[0] == 0u && sh[1] == 0u, "shadow reg cleared on Off");

    /* 5. Error paths & toast bus */
    cp.fail_next_rd = 1;
    CHK(precap_apply_tx(&d, 2u, &ops, &cp) == PRECAP_ERR_DMA_RD, "DMA read error surfaced");
    cp.fail_next_wr = 1;
    CHK(precap_apply_tx(&d, 2u, &ops, &cp) == PRECAP_ERR_DMA_WR, "DMA write error surfaced");
    CHK(precap_apply_tx(&d, 9u, &ops, &cp) == PRECAP_ERR_ALIAS, "OOB mode rejected");

    memset(&g_bus, 0, sizeof g_bus);
    CHK(ux_post_toast(0x100000ULL, UX_SRC_PRECAP, UX_PRIO_ACTION, precap_toast_accent(2u), 2600u, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG, precap_toast_text(2u)) == 1,
        "UXMB toast post armed");
    CHK(strstr(g_bus.slots[0].text, "0.5s READY") != NULL && strstr(g_bus.slots[0].text, "HOLD S1") != NULL && g_bus.slots[0].accent == UX_ACCENT_TEAL, "toast text/accent ready");
    CHK(ux_post_toast(0x100000ULL, UX_SRC_PRECAP, UX_PRIO_ACTION, precap_toast_accent(0u), 1500u, UX_TF_REPLACE_SRC, precap_toast_text(0u)) == 1,
        "UXMB toast coalesce OFF");
    CHK(strstr(g_bus.slots[0].text, "OFF") != NULL && g_bus.slots[0].accent == UX_ACCENT_SLATE && g_bus.write_seq == 2u, "toast coalesced in-place");

    /* 6. Ver. 2.01 fused REC active classifier & 1-based e-Shutter guidance toast */
    CHK(precap_is_rec_active(0u, 0u, 0u) == 0u, "STANDBY -> enabled");
    CHK(precap_is_rec_active(4u, 4u, 4u) == 0u, "STOP_PROC -> not active REC");
    CHK(precap_is_rec_active(2u, 0u, 0u) == 1u, "master RECORDING -> blocks");
    CHK(precap_is_rec_active(0u, 3u, 0u) == 1u, "procam RECORDING -> blocks");
    CHK(precap_is_rec_active(0u, 0u, 1u) == 1u, "slot1 START_PROC -> blocks");

    CHK(precap_is_eshutter_active(1u, 1u) == 0u, "Silent=OFF(1) + Shutter=AUTO(1) -> not e-shutter");
    CHK(precap_is_eshutter_active(1u, 2u) == 0u, "Silent=OFF(1) + Shutter=MECHA(2) -> not e-shutter");
    CHK(precap_is_eshutter_active(2u, 1u) == 1u, "Silent=ON(2) -> e-shutter active");
    CHK(precap_is_eshutter_active(1u, 3u) == 1u, "Shutter=ELEC(3) -> e-shutter active");

    /* 6b. Ver. 2.01 Drive Mode PRM continuous classifier (0=Single, 1=Cont Lo/Mid/Hi/Hi+, 5..12=Timer/Brk) */
    CHK(precap_is_cont_drive(0u) == 0u, "DriveMode=0 Single -> not cont");
    CHK(precap_is_cont_drive(1u) == 1u, "DriveMode=1 Continuous -> cont");
    CHK(precap_is_cont_drive(5u) == 0u && precap_is_cont_drive(7u) == 0u && precap_is_cont_drive(12u) == 0u, "Timer/Bracket -> not cont");

    u32 acc = 0u, dur = 0u;
    const char *m_esh = precap_commit_toast(2u, 2u, 0u, 1u, &acc, &dur);
    CHK(strstr(m_esh, "0.5s") != NULL && strstr(m_esh, "SET E-SHUTTER + CONT") != NULL && acc == UX_ACCENT_GOLD && dur == 3200u, "EFCS guidance toast");
    const char *m_sng = precap_commit_toast(2u, 2u, 1u, 0u, &acc, &dur);
    CHK(strstr(m_sng, "0.5s") != NULL && strstr(m_sng, "SET E-SHUTTER + CONT") != NULL && acc == UX_ACCENT_GOLD && dur == 3200u, "Single-drive guidance toast");
    const char *m_mov = precap_commit_toast(2u, 3u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_mov, "STILLS") != NULL && acc == UX_ACCENT_GOLD && dur == 3200u, "Movie standby guidance toast");
    const char *m_ok1 = precap_commit_toast(1u, 2u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_ok1, "0.3s READY") != NULL && strstr(m_ok1, "HOLD S1") != NULL && acc == UX_ACCENT_TEAL && dur == 2600u, "0.3s Ready toast");
    const char *m_ok2 = precap_commit_toast(2u, 2u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_ok2, "0.5s READY") != NULL && strstr(m_ok2, "HOLD S1") != NULL && acc == UX_ACCENT_TEAL && dur == 2600u, "0.5s Ready toast");
    const char *m_ok3 = precap_commit_toast(3u, 2u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_ok3, "1.0s READY") != NULL && strstr(m_ok3, "HOLD S1") != NULL && acc == UX_ACCENT_TEAL && dur == 2600u, "1.0s Ready toast");
    const char *m_ok4 = precap_commit_toast(4u, 2u, 1u, 1u, &acc, &dur);
    CHK(strstr(m_ok4, "0.5s READY") != NULL && strstr(m_ok4, "HOLD AF-ON") != NULL && acc == UX_ACCENT_TEAL && dur == 2600u, "0.5s AF-ON Ready toast");
    const char *m_off = precap_commit_toast(0u, 2u, 0u, 0u, &acc, &dur);
    CHK(strstr(m_off, "OFF") != NULL && acc == UX_ACCENT_SLATE && dur == 1500u, "Off toast");

    /* 7. Live S1 / AF-ON Half-Press Buffering Feedback Worker + Read-Only InfraInput Binary Search */
    {
        u8 cfg[2u * 0x30u];
        u8 cache[2u * 0x2Cu];
        memset(cfg, 0, sizeof cfg);
        memset(cache, 0, sizeof cache);
        *(u32 *)(cfg + 0u * 0x30u + 0x08u) = PHY_KEY_TACT_LOCK;
        *(u32 *)(cfg + 1u * 0x30u + 0x08u) = PHY_KEY_TACT_AFON;
        *(u32 *)(cache + 0u * 0x2Cu + 0x08u) = 1u; /* S1 held */
        *(u32 *)(cache + 1u * 0x2Cu + 0x08u) = 0x7FFFFFFEu; /* invalid sentinel -> must read 0 */
        CHK(precap_infra_key_held_ro((u64)(uintptr_t)cfg, 2u, (u64)(uintptr_t)cache, PHY_KEY_TACT_LOCK) == 1u, "InfraInput S1 held");
        CHK(precap_infra_key_held_ro((u64)(uintptr_t)cfg, 2u, (u64)(uintptr_t)cache, PHY_KEY_TACT_AFON) == 0u, "InfraInput sentinel rejected");
        *(u32 *)(cache + 1u * 0x2Cu + 0x08u) = 1u;
        CHK(precap_infra_key_held_ro((u64)(uintptr_t)cfg, 2u, (u64)(uintptr_t)cache, PHY_KEY_TACT_AFON) == 1u, "InfraInput AF-ON held");
    }
    {
        struct data wd;
        memset(&wd, 0, sizeof wd);
        memset(&g_bus, 0, sizeof g_bus);
        g_h_sm = 2u; g_h_rec = 0u; g_h_sid = 0u; g_h_esh = 1u; g_h_cont = 1u;
        g_h_key_s1 = 0u; g_h_key_afon = 0u; g_h_redraws = 0u;

        /* Mode 0 Off -> worker exits immediately */
        CHK(precap_worker_step(&wd) == 0, "worker exits when Off");

        /* Armed 0.5s S1: rising edge S1 emits PRE-CAP BUFFERING 0.5s + redraw! */
        wd.cur_mode = 2u;
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 0u, "idle S1 -> 0 toasts");
        g_h_key_s1 = 1u;
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 1u && g_h_redraws == 1u, "S1 half-press emits buffering toast + redraw");
        CHK(strcmp(g_bus.slots[0].text, "PRE-CAP BUFFERING 0.5s") == 0 && g_bus.slots[0].accent == UX_ACCENT_TEAL, "exact buffering toast 0.5s");
        /* Sustained S1 hold stays quiet until PRECAP_HOLD_REFRESH_T (~1.2 s), then refreshes! */
        for (u32 t = 0u; t < PRECAP_HOLD_REFRESH_T - 1u; t++) CHK(precap_worker_step(&wd) == 1, "hold tick");
        CHK(wd.buf_toast_cnt == 1u, "no spam before refresh interval");
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 2u, "sustained hold refreshes buffering cue");

        /* Missing Cont Drive on S1 half-press -> warns SET E-SHUTTER + CONT */
        g_h_key_s1 = 0u; CHK(precap_worker_step(&wd) == 1, "release S1");
        g_h_cont = 0u; g_h_key_s1 = 1u;
        u32 r_before = g_h_redraws;
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 2u && g_h_redraws == r_before + 1u, "missing cont warns on S1");
        CHK(strstr(g_bus.slots[0].text, "SET E-SHUTTER + CONT") != NULL && g_bus.slots[0].accent == UX_ACCENT_GOLD, "warn toast exact");
        g_h_cont = 1u; g_h_key_s1 = 0u; CHK(precap_worker_step(&wd) == 1, "reset S1");

        /* Menu open (sid=0x2E1) suppresses buffering toast cleanly */
        g_h_sid = 0x2E1u; g_h_key_s1 = 1u;
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 2u, "menu open suppresses buffering toast");
        g_h_sid = 0u; g_h_key_s1 = 0u; CHK(precap_worker_step(&wd) == 1, "return LV");

        /* Row 4 (0.5s AF-ON): ignores S1, triggers on AF-ON! */
        wd.cur_mode = 4u;
        g_h_key_s1 = 1u; CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 2u, "AF-ON mode ignores S1");
        g_h_key_s1 = 0u; g_h_key_afon = 1u;
        CHK(precap_worker_step(&wd) == 1 && wd.buf_toast_cnt == 3u, "AF-ON triggers buffering toast");
        CHK(strcmp(g_bus.slots[0].text, "PRE-CAP BUFFERING 0.5s") == 0, "AF-ON buffering text");

        /* Issue #17: S1/S2/AF-ON/Still-Write edge counters + CP probe + diag_flags */
        g_h_key_afon = 0u; g_h_key_s2 = 1u; g_h_still_wr = 1u; g_h_still_stat = 3u;
        g_h_cp_probe_val = precap_pack4(1u, 0x21u, 1u, 50u);
        CHK(precap_worker_step(&wd) == 1, "S2 + still_wr edge step");
        CHK(wd.s1_edges == 4u && wd.s2_edges == 1u && wd.afon_edges == 1u && wd.still_wr_edges == 1u,
            "S1/S2/AF-ON/still_wr rising-edge counts exact");
        CHK(wd.cp_live_packed == precap_pack4(1u, 0x21u, 1u, 50u), "live CP packed probe updated");
        CHK((wd.diag_flags & 0xFFu) == (2u | 8u | 16u | 32u | 64u), "diag_flags low bits exact (incl cp_armed)");
        CHK(((wd.diag_flags >> 8u) & 0xFFu) == 3u && ((wd.diag_flags >> 16u) & 1u) == 1u && ((wd.diag_flags >> 24u) & 0xFFu) == 0x10u,
            "diag_flags still_stat, cp_probe_ok, and cp_live_94 exact");
        /* Issue #17 safety gate: Single Shooting (cont=0) auto-disarms CP so S1/AF-ON never fires a photo! */
        g_h_cont = 0u;
        CHK(precap_worker_step(&wd) == 1 && wd.cp_armed == 0u && g_h_last_sync_mode == 0u,
            "Single Shooting auto-disarms CP Timeshift");
        g_h_cont = 1u;
        CHK(precap_worker_step(&wd) == 1 && wd.cp_armed == 1u && g_h_last_sync_mode == 4u,
            "Returning to Continuous E-Shutter auto-rearms CP Timeshift");
        g_h_key_s2 = 0u; g_h_still_wr = 0u; g_h_still_stat = 0u;

        /* L38 shutdown == 1 exits worker immediately! */
        wd.shutdown = 1u;
        CHK(precap_worker_step(&wd) == 0, "L38 shutdown stops worker immediately");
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
