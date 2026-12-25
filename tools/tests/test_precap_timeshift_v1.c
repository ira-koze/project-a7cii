/*
 * test_precap_timeshift_v1.c — Host + WSL2 QEMU AArch64 unit tests for precap_timeshift_c2_v1
 */
#define HOST_TEST 1
#define PRECAP_INLINE_HOST_POOL 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define PRECAP_NLABELS 6u
static const unsigned int PRECAP_ALIASES[5] = { 2726u, 2727u, 2728u, 2729u, 2730u };

#include "ux_toast_bus.h"

static struct ux_toast_bus g_bus;
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_bus;
}

#include "precap_timeshift_block.c"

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
    cp.line_cfg[0x14]          = 0x5Au; /* 0x01a53494 debug byte MUST stay untouched! */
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
    CHK(cp.line_cfg[0x14] == 0x5Au, "0x01a53494 debug byte preserved");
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
    CHK(cp.line_cfg[0x14] == 0x5Au, "0x01a53494 still untouched");
    CHK(cp.line_cfg[0x15] == 0x02u && cp.line_cfg[0x16] == 0x03u && cp.line_cfg[0x17] == 0x04u, "0x01a53495..97 restored bit-exact");
    CHK(sh[0] == 0u && sh[1] == 0u, "shadow reg cleared on Off");

    /* 5. Error paths & toast bus */
    cp.fail_next_rd = 1;
    CHK(precap_apply_tx(&d, 2u, &ops, &cp) == PRECAP_ERR_DMA_RD, "DMA read error surfaced");
    cp.fail_next_wr = 1;
    CHK(precap_apply_tx(&d, 2u, &ops, &cp) == PRECAP_ERR_DMA_WR, "DMA write error surfaced");
    CHK(precap_apply_tx(&d, 9u, &ops, &cp) == PRECAP_ERR_ALIAS, "OOB mode rejected");

    memset(&g_bus, 0, sizeof g_bus);
    CHK(ux_post_toast(0x100000ULL, UX_SRC_PRECAP, UX_PRIO_ACTION, precap_toast_accent(2u), 1500u, UX_TF_REPLACE_SRC, precap_toast_text(2u)) == 1,
        "UXMB toast post armed");
    CHK(strstr(g_bus.slots[0].text, "0.5S S1 ARMED") != NULL && g_bus.slots[0].accent == UX_ACCENT_GOLD, "toast text/accent armed");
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

    u32 acc = 0u, dur = 0u;
    const char *m_esh = precap_commit_toast(2u, 2u, 0u, &acc, &dur);
    CHK(strstr(m_esh, "E-SHUTTER+CONT") != NULL && acc == UX_ACCENT_GOLD && dur == 3000u, "EFCS guidance toast");
    const char *m_mov = precap_commit_toast(2u, 3u, 1u, &acc, &dur);
    CHK(strstr(m_mov, "STILLS") != NULL && acc == UX_ACCENT_GOLD && dur == 3000u, "Movie standby guidance toast");
    const char *m_ok = precap_commit_toast(2u, 2u, 1u, &acc, &dur);
    CHK(strstr(m_ok, "0.5S S1 ARMED") != NULL && acc == UX_ACCENT_TEAL && dur == 2200u, "Stills+e-Shutter armed toast");
    const char *m_off = precap_commit_toast(0u, 2u, 0u, &acc, &dur);
    CHK(strstr(m_off, "OFF") != NULL && acc == UX_ACCENT_SLATE && dur == 1500u, "Off toast");

    printf("test_precap_timeshift_v1: PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
