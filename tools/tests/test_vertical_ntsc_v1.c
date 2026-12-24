/*
 * test_vertical_ntsc_v1.c — Standalone Clean-Room Unit Tests for Wave 32 Community Parity:
 *                           `vertical_ntsc_c2_v1`
 * Compiled & executed natively on Host x86_64 AND under WSL2 qemu-aarch64-static Cortex-A53
 * with `-O2 -Wall -Wextra -Werror`.
 *
 * Covers:
 *   1. Vertical Display ON/OFF toggle via set/commit/get with live volatile RAM state
 *      (`0x07E732B8` + mirror + shadow) and ZERO NVRAM calls!
 *   2. Live `sid=0x07E3` notification dispatch when observer registry is ready, and safe
 *      deferral when uninitialized (QEMU minimal stub).
 *   3. Sony TC/U-Bit mutual exclusion (`TC=1`, `U-Bit=2`): avail() returns 1 (inhibited),
 *      commit(ON) safely refuses & forces OFF (never crashes), commit(OFF) succeeds, and
 *      returning to Counter (0) re-enables Vertical Display immediately!
 *   4. Standalone vs Coexistence (with sleeper_pack owning en9=1) dynamic en9 ownership &
 *      bit-exact Level 38 Put-Back!
 *   5. NTSC/PAL wake-resume branch skip on Site A (0x020617A4) & Site B (0x02061D08) for
 *      both PAL-on-NTSC and NTSC-on-PAL bodies, plus bit-exact L38 restoration!
 *   6. Out-of-range alias/value rejection & NULL-pointer safety.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vertical_ntsc_core.h"

static int g_checks = 0;

#define CHK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
} while (0)

struct ntf_log {
    vn_u32 count;
    vn_u32 sids[32];
};

static void record_notify(void *ctx, vn_u32 sid) {
    struct ntf_log *nl = (struct ntf_log *)ctx;
    if (nl->count < 32u) nl->sids[nl->count] = sid;
    nl->count++;
}

static void init_stock_ram(struct vertical_ntsc_sim_ram *ram, vn_u32 init_vd, vn_u16 init_en9, vn_u8 ntf_rdy) {
    memset(ram, 0, sizeof(*ram));
    ram->setting_vd     = init_vd;
    ram->meta_mirror    = init_vd;
    ram->shadow_val     = init_vd;
    ram->has_shadow     = 1u;
    ram->meta_avail[0]  = 1u; /* stock PP may initialize avail inhibited */
    ram->meta_avail[1]  = 1u;
    ram->meta_avail[2]  = 0u;
    ram->setting_tc_ub  = VNTSC_TCUB_COUNTER;
    ram->notify_ready_a = ntf_rdy;
    ram->notify_ready_b = ntf_rdy;
    ram->leaf_en9       = init_en9;
    ram->row0_en9       = init_en9;
    ram->row1_en9       = init_en9;
    ram->ntsc_insn_a    = APPFW_NTSC_SITE_A_STOCK;
    ram->ntsc_insn_b    = APPFW_NTSC_SITE_B_STOCK;
    ram->nvram_write_calls = 0u;
}

static void test_vertical_display_standalone_and_live_notify(void) {
    struct vertical_ntsc_sim_ram ram, stock_copy;
    struct vertical_ntsc_data d;
    struct ntf_log nl;

    init_stock_ram(&ram, VNTSC_VAL_OFF, 0u, 1u);
    stock_copy = ram;
    memset(&d, 0, sizeof(d));
    memset(&nl, 0, sizeof(nl));

    /* Apply standalone (sleeper_pack NOT loaded -> leaf/row0/row1 en9 flipped 0->1 and owned by us) */
    vn_sim_apply(&ram, &d);
    CHK(d.saved_valid == 1u, "saved_valid set");
    CHK(d.magic_echo == VNTSC_MAGIC, "magic echo VNTS");
    CHK(d.owned_en9_mask == (VNTSC_OWN_LEAF_EN9 | VNTSC_OWN_ROW0_EN9 | VNTSC_OWN_ROW1_EN9), "standalone owns all 3 en9");
    CHK(ram.leaf_en9 == 1u && ram.row0_en9 == 1u && ram.row1_en9 == 1u, "leaf + 2 rows visible");
    CHK(vn_sim_cond(&d) == 1u, "cond() == 1");
    CHK(vn_sim_avail(&ram, &d) == 0u, "avail() == 0 in Counter mode");
    CHK(ram.meta_avail[0] == 0u && ram.meta_avail[1] == 0u && ram.meta_avail[2] == 0u, "meta avail cleared");
    CHK(vn_sim_get(&d) == VNTSC_VAL_OFF, "preserves stock OFF initially");
    CHK(ram.nvram_write_calls == 0u, "zero NVRAM calls on apply");

    /* Toggle ON (alias 3148 -> val 0) */
    vn_sim_set(&ram, &d, VNTSC_VAL_ON);
    CHK(vn_sim_get(&d) == VNTSC_VAL_ON, "set(ON) visible in get()");
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_ON, record_notify, &nl) == 1u, "commit(ON) succeeds");
    CHK(ram.setting_vd == VNTSC_VAL_ON && ram.meta_mirror == VNTSC_VAL_ON && ram.shadow_val == VNTSC_VAL_ON,
        "volatile RAM + mirror + shadow updated to ON");
    CHK(nl.count == 1u && nl.sids[0] == VNTSC_LEAF_SID, "live sid=0x07E3 notify fired");
    CHK(d.notify_sent == 1u && d.notify_deferred == 0u, "notify_sent == 1");
    CHK(ram.nvram_write_calls == 0u, "zero NVRAM calls on commit(ON)");

    /* Toggle OFF (alias 3149 -> val 1) */
    vn_sim_set(&ram, &d, VNTSC_VAL_OFF);
    CHK(vn_sim_get(&d) == VNTSC_VAL_OFF, "set(OFF) visible in get()");
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_OFF, record_notify, &nl) == 1u, "commit(OFF) succeeds");
    CHK(ram.setting_vd == VNTSC_VAL_OFF && ram.meta_mirror == VNTSC_VAL_OFF && ram.shadow_val == VNTSC_VAL_OFF,
        "volatile RAM + mirror + shadow updated to OFF");
    CHK(nl.count == 2u && nl.sids[1] == VNTSC_LEAF_SID, "second live sid=0x07E3 notify fired");
    CHK(ram.nvram_write_calls == 0u, "zero NVRAM calls on commit(OFF)");

    /* Toggle back ON, then verify Level 38 Put-Back restores exact stock state + fires restore notify */
    vn_sim_set(&ram, &d, VNTSC_VAL_ON);
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_ON, record_notify, &nl) == 1u, "commit(ON) again");
    vn_sim_putback(&ram, &d, record_notify, &nl);
    CHK(memcmp(&ram, &stock_copy, sizeof(ram)) == 0, "standalone L38 put-back restores RAM bit-for-bit");
    CHK(d.putback_restored == 1u && d.ntsc_sites_patched == 0u, "put-back telemetry updated");
    CHK(nl.count == 4u && nl.sids[3] == VNTSC_LEAF_SID, "L38 restore fired sid=0x07E3 notify");
    CHK(ram.nvram_write_calls == 0u, "zero NVRAM calls across entire lifecycle");
}

static void test_tc_ubit_mutual_exclusion_guard(void) {
    struct vertical_ntsc_sim_ram ram;
    struct vertical_ntsc_data d;
    struct ntf_log nl;

    init_stock_ram(&ram, VNTSC_VAL_OFF, 0u, 1u);
    memset(&d, 0, sizeof(d));
    memset(&nl, 0, sizeof(nl));
    vn_sim_apply(&ram, &d);

    /* Case A: TC Display active (setting_tc_ub == 1) -> Vertical Display inhibited & ON refused! */
    ram.setting_tc_ub = VNTSC_TCUB_TC;
    CHK(vn_sim_avail(&ram, &d) == 1u, "avail() returns 1 (inhibited) when TC active");
    CHK(ram.meta_avail[0] == 1u && ram.meta_avail[1] == 1u && ram.meta_avail[2] == 0u,
        "meta_avail greys leaf & ON row, keeps OFF row safe");
    CHK(d.tc_ub_inhibits == 1u, "tc_ub_inhibits incremented");

    vn_sim_set(&ram, &d, VNTSC_VAL_ON);
    CHK(vn_sim_get(&d) == VNTSC_VAL_OFF && ram.setting_vd == VNTSC_VAL_OFF,
        "set(ON) under TC safely forces OFF");
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_ON, record_notify, &nl) == 0u,
        "commit(ON) under TC safely refused (returns 0)");
    CHK(d.tc_ub_blocked == 1u && ram.setting_vd == VNTSC_VAL_OFF && nl.count == 0u,
        "tc_ub_blocked incremented, RAM stays OFF, no spurious notify");

    /* Turning OFF while TC is active MUST always succeed cleanly */
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_OFF, record_notify, &nl) == 1u,
        "commit(OFF) under TC always allowed");
    CHK(ram.setting_vd == VNTSC_VAL_OFF && nl.count == 1u, "OFF commit succeeded cleanly");

    /* Case B: U-Bit Display active (setting_tc_ub == 2) -> also inhibited & ON refused! */
    ram.setting_tc_ub = VNTSC_TCUB_UBIT;
    CHK(vn_sim_avail(&ram, &d) == 1u, "avail() returns 1 when U-Bit active");
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_ON, record_notify, &nl) == 0u,
        "commit(ON) under U-Bit safely refused");
    CHK(d.tc_ub_blocked == 2u && ram.setting_vd == VNTSC_VAL_OFF, "U-Bit refusal recorded");

    /* Case C: Switch back to Counter (0) -> Vertical Display immediately re-enabled! */
    ram.setting_tc_ub = VNTSC_TCUB_COUNTER;
    CHK(vn_sim_avail(&ram, &d) == 0u, "avail() returns 0 once back in Counter mode");
    vn_sim_set(&ram, &d, VNTSC_VAL_ON);
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_ON, record_notify, &nl) == 1u,
        "commit(ON) succeeds once back in Counter mode");
    CHK(ram.setting_vd == VNTSC_VAL_ON && vn_sim_get(&d) == VNTSC_VAL_ON, "ON active in Counter mode");
    CHK(ram.nvram_write_calls == 0u, "zero NVRAM calls under TC/U-Bit guard");
}

static void test_sleeper_pack_coexistence_and_deferred_notify(void) {
    struct vertical_ntsc_sim_ram ram, pre_vntsc_copy;
    struct vertical_ntsc_data d;
    struct ntf_log nl;

    /* Simulate sleeper_pack_c2_v1 already loaded (en9 == 1) + minimal QEMU stub (notify_ready == 0) */
    init_stock_ram(&ram, VNTSC_VAL_ON, 1u, 0u);
    ram.has_shadow = 0u; /* NULL shadow ptr must never crash */
    pre_vntsc_copy = ram;
    memset(&d, 0, sizeof(d));
    memset(&nl, 0, sizeof(nl));

    vn_sim_apply(&ram, &d);
    CHK(d.owned_en9_mask == 0u, "does NOT claim en9 ownership when sleeper_pack already enabled en9");
    CHK(ram.leaf_en9 == 1u && ram.row0_en9 == 1u && ram.row1_en9 == 1u, "en9 preserved == 1");
    CHK(vn_sim_commit(&ram, &d, VNTSC_ALIAS_OFF, record_notify, &nl) == 1u, "commit works with uninit notify & NULL shadow");
    CHK(d.notify_sent == 0u && d.notify_deferred == 1u && nl.count == 0u, "notify cleanly deferred when uninitialized");

    /* Put-Back must restore our sites/RAM while preserving sleeper_pack's en9 == 1! */
    vn_sim_putback(&ram, &d, record_notify, &nl);
    CHK(memcmp(&ram, &pre_vntsc_copy, sizeof(ram)) == 0, "coexistence L38 put-back preserves sleeper_pack en9 == 1");
    CHK(ram.leaf_en9 == 1u && ram.row0_en9 == 1u && ram.row1_en9 == 1u, "sleeper_pack en9 untouched on L38");
}

static void test_ntsc_pal_branch_skip(void) {
    struct vertical_ntsc_sim_ram ram;
    struct vertical_ntsc_data d;

    init_stock_ram(&ram, VNTSC_VAL_OFF, 0u, 1u);
    memset(&d, 0, sizeof(d));

    /* Stock Ver. 2.01 behavior: mismatched region triggers 0x36B ("Running on NTSC.") / 0x373 ("Running on PAL.") */
    CHK(vn_sim_ntsc_site_a(ram.ntsc_insn_a, 1u, 0u, 1u, 0u) == 0x36Bu, "Stock Site A: NTSC on PAL body shows 0x36B");
    CHK(vn_sim_ntsc_site_a(ram.ntsc_insn_a, 1u, 1u, 0u, 0u) == 0x373u, "Stock Site A: PAL on NTSC body shows 0x373");
    CHK(vn_sim_ntsc_site_a(ram.ntsc_insn_a, 1u, 0u, 0u, 0u) == 0u,     "Stock Site A: matching region skips");
    CHK(vn_sim_ntsc_site_b(ram.ntsc_insn_b, 1u, 3u, 0u, 1u) == 0x36Bu, "Stock Site B: wake-resume NTSC on PAL shows 0x36B");
    CHK(vn_sim_ntsc_site_b(ram.ntsc_insn_b, 1u, 3u, 1u, 0u) == 0x373u, "Stock Site B: wake-resume PAL on NTSC shows 0x373");
    CHK(vn_sim_ntsc_site_b(ram.ntsc_insn_b, 1u, 0u, 1u, 0u) == 0u,     "Stock Site B: non-resume boot skips");

    /* Apply vertical_ntsc_c2_v1 -> BOTH Site A & Site B unconditionally skip popup! */
    vn_sim_apply(&ram, &d);
    CHK(ram.ntsc_insn_a == APPFW_NTSC_SITE_A_PATCH, "Site A patched to 0x1400003E (b #0x206189c)");
    CHK(ram.ntsc_insn_b == APPFW_NTSC_SITE_B_PATCH, "Site B patched to 0x14000032 (b #0x2061dd0)");
    CHK(vn_sim_ntsc_site_a(ram.ntsc_insn_a, 1u, 0u, 1u, 0u) == 0u, "Patched Site A suppresses NTSC popup");
    CHK(vn_sim_ntsc_site_a(ram.ntsc_insn_a, 1u, 1u, 0u, 0u) == 0u, "Patched Site A suppresses PAL popup");
    CHK(vn_sim_ntsc_site_b(ram.ntsc_insn_b, 1u, 3u, 0u, 1u) == 0u, "Patched Site B suppresses wake-resume NTSC popup");
    CHK(vn_sim_ntsc_site_b(ram.ntsc_insn_b, 1u, 3u, 1u, 0u) == 0u, "Patched Site B suppresses wake-resume PAL popup");

    /* L38 Put-Back restores exact stock conditional branches */
    vn_sim_putback(&ram, &d, NULL, NULL);
    CHK(ram.ntsc_insn_a == APPFW_NTSC_SITE_A_STOCK, "L38 restores Site A 0x540007C1");
    CHK(ram.ntsc_insn_b == APPFW_NTSC_SITE_B_STOCK, "L38 restores Site B 0x54000641");
    CHK(vn_sim_ntsc_site_b(ram.ntsc_insn_b, 1u, 3u, 0u, 1u) == 0x36Bu, "Stock Site B behavior restored after L38");
}

static void test_bounds_and_null_guards(void) {
    struct vertical_ntsc_sim_ram ram;
    struct vertical_ntsc_data d;

    init_stock_ram(&ram, VNTSC_VAL_OFF, 0u, 1u);
    memset(&d, 0, sizeof(d));
    vn_sim_apply(&ram, &d);

    CHK(vn_alias_to_val(VNTSC_ALIAS_ON)  == VNTSC_VAL_ON,  "alias 3148 -> 0");
    CHK(vn_alias_to_val(VNTSC_ALIAS_OFF) == VNTSC_VAL_OFF, "alias 3149 -> 1");
    CHK(vn_val_to_alias(VNTSC_VAL_ON)    == VNTSC_ALIAS_ON,  "0 -> alias 3148");
    CHK(vn_val_to_alias(VNTSC_VAL_OFF)   == VNTSC_ALIAS_OFF, "1 -> alias 3149");
    CHK(vn_alias_to_val(3147u) == 0xFFFFFFFFu && vn_alias_to_val(3150u) == 0xFFFFFFFFu, "invalid aliases rejected");
    CHK(vn_val_to_alias(2u) == 0u, "invalid val -> 0");
    CHK(vn_sim_get(NULL) == VNTSC_VAL_OFF, "NULL data get() safe fallback");
    CHK(vn_sim_commit(&ram, NULL, VNTSC_ALIAS_ON, NULL, NULL) == 0u, "NULL data commit() safe");
    CHK(vn_sim_commit(&ram, &d, 3147u, NULL, NULL) == 0u, "bad alias commit() rejected");
    CHK(vn_sim_commit(&ram, &d, 3150u, NULL, NULL) == 0u, "bad alias commit() rejected");

    vn_sim_set(&ram, &d, 2u);
    vn_sim_set(&ram, &d, 0xFFFFFFFFu);
    CHK(vn_sim_get(&d) == VNTSC_VAL_OFF, "out-of-range set() ignored");
}

int main(void) {
    test_vertical_display_standalone_and_live_notify();
    test_tc_ubit_mutual_exclusion_guard();
    test_sleeper_pack_coexistence_and_deferred_notify();
    test_ntsc_pal_branch_skip();
    test_bounds_and_null_guards();
    printf("ALL %d VERTICAL_NTSC UNIT ASSERTIONS PASSED (VD ON/OFF + 0 NVRAM + TC/U-BIT GUARD + NTSC/PAL SKIP + PUT-BACK)!\n",
           g_checks);
    return 0;
}
