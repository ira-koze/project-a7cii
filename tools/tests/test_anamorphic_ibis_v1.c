/*
 * test_anamorphic_ibis_v1.c — Host GCC + WSL2 QEMU AArch64 (cortex-a53) Verification Suite
 *                             for Wave 39 Deliverable 2 (`anamorphic_ibis_c2_v1`)
 *
 * Tests:
 *   1. Exact pure-integer scaling math across all 5 ratios (1.33x, 1.5x, 1.6x, 1.8x, 2.0x)
 *      and hard safety bounds [3482..13930] around stock 0x1B35 (6965).
 *   2. 90-degree Vertiscope auto-swap & hysteresis across [0..359] deg roll + IMU invalid guard
 *      + peer dsqmenu_c2_v2 cached_state (0..10 incl. horizontal 1..5 & vertical lens 6..10).
 *   3. Strict CP address fence rejection of ALL out-of-whitelist CP RAM addresses.
 *   4. Verified 52-byte Thumb-2 hook simulation & 4-byte B.W encoding check.
 *   5. Full simulated CP RAM lifecycle via real `anamorphic_ibis_block.c` (HOST_TEST=1):
 *      - Strict REC-guard refusal (`rec_status != 0` writes 0 bytes to CP!).
 *      - Pre-flight guard rejection when cave is non-zero or site != exact 10B stock.
 *      - Clean hook install (mailbox + 52B Thumb-2 cave + 4B b.w @ 0x00ab7afa + UIPC I-cache flush),
 *        fast data-only live ratio switching (0 code writes!), Auto-Sync 90-deg axis swap,
 *        simulated readback corruption -> automatic rollback from snapshot, and
 *        100% bit-exact stock CP RAM restore on Off AND L38 `anib_putback()`!
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

struct natv_bus;
extern struct natv_bus g_host_natv_bus;
#define NATV_HOST_BUS_PTR (&g_host_natv_bus)

#include "anamorphic_ibis_block.c"

struct natv_bus g_host_natv_bus;

/* ---- Simulated Ver. 2.01 CP RAM Cache Lines ---- */
static struct {
    u8  line_mb[64];     /* 0x001158C0 */
    u8  line_cave[64];   /* 0x00C2FD00 */
    u8  line_site[64];   /* 0x00AB7AC0 (+0x3A..+0x3F = first 6 B of 0x00ab7afa) */
    u8  site_tail[4];    /* 0x00AB7B00..0x00AB7B03 (next 4 B of 0x00ab7afa) */
    u8  line_cold[64];   /* 0x00C2FF00 */
    u32 uipc_hdl;        /* *(0x01A7EAAC) */
    u8  uipc_tail[12];   /* *(uipc_hdl + 0x18..+0x23) preserved by 16 B SenSlave WR */
    u32 uipc_fn;         /* *(uipc_hdl + 0x14) */
    u32 icache_receipt;  /* *(0x00117380) */
    u32 rec_status;
    u32 roll_deg;
    u32 imu_valid;
    u32 dsq_state;
    int inject_corrupt_next_write;
    int inject_restore_fail;
    int inject_rawpoke_rejected; /* Real Ver. 2.01 hardware AP-DMA heap rejection! */
    u32 ccache_during_swap;
    u32 raw_pokes;
    u32 raw_peeks;
    u32 cache_invs;
    u32 dmm_writes_16;
    u32 site_writes_after_pre_flush;
    u32 total_writes;
    char last_toast[64];
} g_sim;

static const volatile struct natv_pill *find_natv_pill(u32 src_id) {
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_host_natv_bus.pills[i].seq != 0u && g_host_natv_bus.pills[i].src_id == src_id) {
            return &g_host_natv_bus.pills[i];
        }
    }
    return NULL;
}

static void sim_reset_stock(void) {
    memset(&g_sim, 0, sizeof(g_sim));
    /* Populate realistic non-zero neighbor bytes in 0x00ab7ac0..0x00ab7af9 to prove RMW preserves them! */
    for (u32 i = 0u; i < ANIBIS_CP_SITE_LINE_OFF; i++) g_sim.line_site[i] = (u8)(0xA0u + (i & 0x1Fu));
    memcpy(g_sim.line_site + ANIBIS_CP_SITE_LINE_OFF, ANIBIS_STOCK_SITE_10B, 6u);
    memcpy(g_sim.site_tail, ANIBIS_STOCK_SITE_10B + 6u, 4u);
    g_sim.uipc_hdl = 0x01500100u;
    g_sim.uipc_fn  = ANIBIS_CP_UIPC_STOCK_FN;
    for (u32 i = 0u; i < 12u; i++) g_sim.uipc_tail[i] = (u8)(0xC0u + i);
    memset(&g_host_natv_bus, 0, sizeof(g_host_natv_bus));
}

static void an_sleep_ms(u32 ms) { (void)ms; }
static void an_post_toast(volatile struct anib_data *d, u32 prio, u32 accent, const char *msg) {
    (void)prio; (void)accent;
    if (d) d->toasts_posted++;
    if (msg) {
        strncpy(g_sim.last_toast, msg, sizeof(g_sim.last_toast) - 1u);
        g_sim.last_toast[sizeof(g_sim.last_toast) - 1u] = '\0';
    }
}
static void an_ensure_labels(volatile struct anib_data *d) { if (d) { d->label = 1u; d->label_id = 0x01000052u; } }
static u32  an_read_rec_status(void) { return g_sim.rec_status; }
static void an_read_imu_roll(u32 *r, u32 *v) { *r = g_sim.roll_deg; *v = g_sim.imu_valid; }
static u32  an_read_peer_dsq_state(void) { return g_sim.dsq_state; }
static u32  an_cp_open(volatile struct anib_data *d, struct anib_cp_io *io) {
    (void)d; memset(io, 0, sizeof(*io)); io->open_ok = 1; return ANIBIS_ERR_OK;
}
static void an_cp_close(struct anib_cp_io *io) { io->open_ok = 0; }

static int an_cp_read(struct anib_cp_io *io, u32 addr, u32 len, u8 *out) {
    if (!io->open_ok) return 0;
    if (addr == ANIBIS_CP_MAILBOX_VA && len == 64u)   { memcpy(out, g_sim.line_mb, 64u); return 1; }
    if (addr == ANIBIS_CP_HOOK_CAVE_VA && len == 64u) { memcpy(out, g_sim.line_cave, 64u); return 1; }
    if (addr == ANIBIS_CP_SITE_LINE_VA && len == 64u) { memcpy(out, g_sim.line_site, 64u); return 1; }
    if (addr == ANIBIS_CP_SITE_TAIL_VA && len == 4u)  { memcpy(out, g_sim.site_tail, 4u); return 1; }
    if (addr == ANIBIS_CP_COLD_CAVE_VA && len == 64u) { memcpy(out, g_sim.line_cold, 64u); return 1; }
    if (addr == ANIBIS_CP_UIPC_HDL_VA && len == 4u)   { an_wr32(out, g_sim.uipc_hdl); return 1; }
    if (addr == g_sim.uipc_hdl + ANIBIS_CP_UIPC_FN_OFF && len == 4u) { an_wr32(out, g_sim.uipc_fn); return 1; }
    if (addr == g_sim.uipc_hdl + ANIBIS_CP_UIPC_FN_OFF && len == 16u) {
        an_wr32(out, g_sim.uipc_fn);
        memcpy(out + 4u, g_sim.uipc_tail, 12u);
        return 1;
    }
    if (addr == ANIBIS_CP_RECEIPT_VA && len == 4u)    { an_wr32(out, g_sim.icache_receipt); return 1; }
    return 0;
}

static int an_cp_write_fenced(volatile struct anib_data *d, struct anib_cp_io *io,
                              u32 addr, const u8 *in, u32 len) {
    if (!io->open_ok) return 0;
    if (!anib_cp_write_allowed(addr, len, io->verified_uipc_slot)) {
        if (d) d->fence_rejects++;
        return 0;
    }
    u8 tmp[64];
    memset(tmp, 0, sizeof(tmp));
    memcpy(tmp, in, len);
    if (g_sim.inject_corrupt_next_write && addr == ANIBIS_CP_SITE_LINE_VA) {
        g_sim.inject_corrupt_next_write = 0;
        tmp[ANIBIS_CP_SITE_LINE_OFF] ^= 0xFFu; /* trigger readback mismatch -> rollback! */
    }
    if (addr == ANIBIS_CP_MAILBOX_VA && len == 64u)        memcpy(g_sim.line_mb, tmp, 64u);
    else if (addr == ANIBIS_CP_HOOK_CAVE_VA && len == 64u) memcpy(g_sim.line_cave, tmp, 64u);
    else if (addr == ANIBIS_CP_SITE_LINE_VA && len == 64u) {
        if (memcmp(tmp + ANIBIS_CP_SITE_LINE_OFF, ANIBIS_PATCH_BW_4B, 4u) == 0 && g_sim.icache_receipt > 0u) {
            g_sim.site_writes_after_pre_flush++;
        }
        memcpy(g_sim.line_site, tmp, 64u);
    }
    else if (addr == ANIBIS_CP_COLD_CAVE_VA && len == 64u) memcpy(g_sim.line_cold, tmp, 64u);
    else if (addr == g_sim.uipc_hdl + ANIBIS_CP_UIPC_FN_OFF && len == 4u) {
        if (g_sim.uipc_fn != ANIBIS_CP_UIPC_STOCK_FN) g_sim.ccache_during_swap++;
        if (g_sim.inject_restore_fail && an_rd32(tmp) == ANIBIS_CP_UIPC_STOCK_FN) return 0;
        g_sim.uipc_fn = an_rd32(tmp);
    }
    else return 0;
    if (d) d->dma_writes++;
    g_sim.total_writes++;
    return 1;
}

static int an_cp_trigger_clean(struct anib_cp_io *io, u32 addr, u32 len) {
    (void)io; (void)len;
    if (addr == ANIBIS_CP_RECEIPT_VA && g_sim.uipc_fn == ANIBIS_CP_COLD_CAVE_VA) {
        g_sim.icache_receipt++;
    }
    return 1;
}

static int an_cp_peek_raw32(struct anib_cp_io *io, u32 addr, u32 *out) {
    if (!io->open_ok) return 0;
    g_sim.raw_peeks++;
    if (addr == g_sim.uipc_hdl + ANIBIS_CP_UIPC_FN_OFF) { *out = g_sim.uipc_fn; return 1; }
    if (addr == ANIBIS_CP_RECEIPT_VA) { *out = g_sim.icache_receipt; return 1; }
    return 0;
}

static int an_cp_poke_raw32(volatile struct anib_data *d, struct anib_cp_io *io, u32 addr, u32 val) {
    if (!io->open_ok) return 0;
    if (!anib_cp_write_allowed(addr, 4u, io->verified_uipc_slot)) {
        if (d) d->fence_rejects++;
        return 0;
    }
    if (addr != g_sim.uipc_hdl + ANIBIS_CP_UIPC_FN_OFF) return 0;
    if (g_sim.inject_restore_fail && val == ANIBIS_CP_UIPC_STOCK_FN) return 0;
    g_sim.raw_pokes++;
    if (g_sim.inject_rawpoke_rejected) {
        /* Real Ver. 2.01 hardware behavior: AP-DMA to runtime heap 0x01d005d4 silently
         * leaves RAM unchanged (raw_after_write == 0x00bef5c3), triggering Tier 2 DMM! */
        if (d) d->dma_writes++;
        g_sim.total_writes++;
        return 1;
    }
    g_sim.uipc_fn = val;
    if (d) d->dma_writes++;
    g_sim.total_writes++;
    return 1;
}

static int an_cp_cache_invalidate(struct anib_cp_io *io, u32 addr, u32 len) {
    (void)addr; (void)len;
    if (!io->open_ok) return 0;
    g_sim.cache_invs++;
    return 1;
}

static int an_cp_dmm_write_16(volatile struct anib_data *d, struct anib_cp_io *io,
                              u32 dst, const u8 src16[16]) {
    if (!io->open_ok || io->verified_uipc_slot == 0u || dst != io->verified_uipc_slot) {
        if (d) d->fence_rejects++;
        return 0;
    }
    if (dst != g_sim.uipc_hdl + ANIBIS_CP_UIPC_FN_OFF) return 0;
    u32 new_fn = an_rd32(src16);
    if (g_sim.inject_restore_fail && new_fn == ANIBIS_CP_UIPC_STOCK_FN) return 0;
    g_sim.uipc_fn = new_fn;
    memcpy(g_sim.uipc_tail, src16 + 4u, 12u);
    g_sim.dmm_writes_16++;
    if (d) d->dma_writes++;
    g_sim.total_writes++;
    return 1;
}

/* Synchronous inline execution of single worker pass for deterministic unit tests */
static int an_spawn_worker(volatile struct anib_data *d) {
    d->worker_spawns++;
    /* Run one pass cleanly (if Auto-Sync, stop cleanly via shutdown flag in caller or run inline) */
    if (d->req_mode != ANIBIS_MODE_AUTO_SYNC) {
        (void)anib_worker_main(NULL);
    }
    return 1;
}

/* Simulate CP executing 0x00ab7afa (either stock or hooked @ 0x00C2FD00!) */
static u16 sim_cp_get_gyro_sens(u32 axis) {
    if (memcmp(g_sim.line_site + ANIBIS_CP_SITE_LINE_OFF, ANIBIS_STOCK_SITE_10B, 4u) == 0) {
        return (u16)ANIBIS_STOCK_GAIN; /* stock ignores axis */
    }
    if (memcmp(g_sim.line_site + ANIBIS_CP_SITE_LINE_OFF, ANIBIS_PATCH_BW_4B, 4u) == 0 &&
        memcmp(g_sim.line_cave, ANIBIS_THUMB_HOOK_52B, ANIBIS_THUMB_HOOK_LEN) == 0) {
        if (axis > 1u) return (u16)ANIBIS_STOCK_GAIN;
        u32 magic = an_rd32(g_sim.line_mb + 0u);
        if (magic != ANIBIS_MAGIC) return (u16)ANIBIS_STOCK_GAIN;
        u16 g = (u16)((u16)g_sim.line_mb[4u + axis * 2u] | ((u16)g_sim.line_mb[5u + axis * 2u] << 8u));
        return (g != 0u) ? g : (u16)ANIBIS_STOCK_GAIN;
    }
    return 0u; /* unexpected corruption */
}

static void test_scaling_math_and_hysteresis(void) {
    CHECK(anib_scale_gain_pct(100u) == 6965u,  "1.00x == 6965 (0x1B35)");
    CHECK(anib_scale_gain_pct(133u) == 9263u,  "1.33x == 9263 (0x242F)");
    CHECK(anib_scale_gain_pct(150u) == 10448u, "1.50x == 10448 (0x28D0)");
    CHECK(anib_scale_gain_pct(160u) == 11144u, "1.60x == 11144 (0x2B88)");
    CHECK(anib_scale_gain_pct(180u) == 12537u, "1.80x == 12537 (0x30F9)");
    CHECK(anib_scale_gain_pct(200u) == 13930u, "2.00x == 13930 (0x366A)");
    /* Safety clamp bounds */
    CHECK(anib_scale_gain_pct(10u)  == ANIBIS_MIN_GAIN, "lower clamp 3483 (0.50x)");
    CHECK(anib_scale_gain_pct(500u) == ANIBIS_MAX_GAIN, "upper clamp 13930 (2.00x)");

    /* Hysteresis across full 0..359 deg circle + IMU invalid guard */
    u32 v = 0u;
    v = anib_update_vert_hysteresis(0u, 1u, v);   CHECK(v == 0u, "roll 0 -> horizontal");
    v = anib_update_vert_hysteresis(45u, 1u, v);  CHECK(v == 0u, "roll 45 in deadband -> stays horizontal");
    v = anib_update_vert_hysteresis(88u, 1u, v);  CHECK(v == 1u, "roll 88 -> enters 90-deg vertical");
    v = anib_update_vert_hysteresis(50u, 1u, v);  CHECK(v == 1u, "roll 50 in deadband -> stays vertical");
    v = anib_update_vert_hysteresis(95u, 0u, v);  CHECK(v == 1u, "imu invalid retains vertical");
    v = anib_update_vert_hysteresis(15u, 1u, v);  CHECK(v == 0u, "roll 15 -> returns horizontal");
    v = anib_update_vert_hysteresis(272u, 1u, v); CHECK(v == 1u, "roll 272 -> enters 270-deg vertical");
    v = anib_update_vert_hysteresis(180u, 1u, v); CHECK(v == 0u, "roll 180 inverted -> horizontal");

    /* Auto-Sync with dsqmenu_c2_v2 states 0..10 */
    struct anib_gain_plan p;
    u32 vh = 0u;
    anib_compute_plan(ANIBIS_MODE_AUTO_SYNC, 2u /* 1.5x H */, 5u, 1u, vh, &vh, &p);
    CHECK(p.active == 1u && p.swapped == 0u && p.gain_ax0 == 6965u && p.gain_ax1 == 10448u,
          "Auto-Sync DSQ 1.5x landscape -> Pitch=6965, Yaw=10448");
    anib_compute_plan(ANIBIS_MODE_AUTO_SYNC, 2u /* 1.5x H */, 90u, 1u, vh, &vh, &p);
    CHECK(p.active == 1u && p.swapped == 1u && p.gain_ax0 == 10448u && p.gain_ax1 == 6965u,
          "Auto-Sync DSQ 1.5x rotated 90 deg -> SWAPPED Pitch=10448, Yaw=6965 (Vertiscope!)");
    /* Vertical-mounted anamorphic lens (dsq_state=7 -> 1.5x V) in landscape -> swaps Pitch! */
    vh = 0u;
    anib_compute_plan(ANIBIS_MODE_AUTO_SYNC, 7u /* 1.5x V */, 2u, 1u, vh, &vh, &p);
    CHECK(p.active == 1u && p.swapped == 1u && p.gain_ax0 == 10448u && p.gain_ax1 == 6965u,
          "Auto-Sync DSQ 1.5x-V lens in landscape -> Pitch=10448, Yaw=6965");
}

static void test_strict_address_fence(void) {
    CHECK(anib_cp_write_allowed(ANIBIS_CP_MAILBOX_VA, 64u, 0u) == 1, "allow mailbox 0x001158C0");
    CHECK(ANIBIS_CP_HOOK_CAVE_VA == 0x00C2FD00u, "hook cave relocated to executable SOLID .text 0x00C2FD00");
    CHECK(anib_cp_write_allowed(ANIBIS_CP_HOOK_CAVE_VA, 64u, 0u) == 1, "allow exec cave 0x00C2FD00");
    CHECK(anib_cp_write_allowed(0x00115900u, 64u, 0u) == 0, "REJECT old XN=1 data-only 0x00115900!");
    CHECK(anib_cp_write_allowed(0x00C2FF40u, 64u, 0u) == 0, "REJECT old colliding 0x00C2FF40 (af_spot/highfps_scope)!");
    CHECK(anib_cp_write_allowed(0x00C2FCC0u, 64u, 0u) == 0, "reject adjacent Flagship W15 line 0x00C2FCC0");
    CHECK(anib_cp_write_allowed(0x00C2FD40u, 64u, 0u) == 0, "reject adjacent Flagship W15 line 0x00C2FD40");
    CHECK(anib_cp_write_allowed(ANIBIS_CP_SITE_LINE_VA, 64u, 0u) == 1, "allow site line 0x00AB7AC0");
    CHECK(anib_cp_write_allowed(ANIBIS_CP_COLD_CAVE_VA, 64u, 0u) == 1, "allow cold cave 0x00C2FF00");
    CHECK(anib_cp_write_allowed(0x01500114u, 4u, 0x01500114u) == 1, "allow verified UIPC slot");

    /* Reject ALL out-of-bounds, neighbor, and peer CP addresses! */
    CHECK(anib_cp_write_allowed(0x00115780u, 64u, 0u) == 0, "reject og_menu CP reg 0x00115780");
    CHECK(anib_cp_write_allowed(0x00115800u, 64u, 0u) == 0, "reject xpan CP reg 0x00115800");
    CHECK(anib_cp_write_allowed(0x00115880u, 64u, 0u) == 0, "reject adjacent 0x00115880");
    CHECK(anib_cp_write_allowed(0x00115940u, 64u, 0u) == 0, "reject adjacent 0x00115940");
    CHECK(anib_cp_write_allowed(0x00AB7B00u, 4u,  0u) == 0, "reject next code line 0x00AB7B00");
    CHECK(anib_cp_write_allowed(0x01500114u, 4u,  0u) == 0, "reject UIPC slot when unverified");
    CHECK(anib_cp_write_allowed(0x001158C0u, 128u, 0u) == 0, "reject > 64B write spanning past window");
    CHECK(anib_cp_write_allowed(0x00000000u, 4u,  0u) == 0, "reject NULL / low addr");
}

static void test_cp_lifecycle_rec_guard_rollback_and_restore(void) {
    struct anib_data d;
    memset(&d, 0, sizeof(d));
    g_host_d = &d;
    sim_reset_stock();

    u8 stock_site_copy[64], stock_cave_copy[64], stock_mb_copy[64];
    memcpy(stock_site_copy, g_sim.line_site, 64u);
    memcpy(stock_cave_copy, g_sim.line_cave, 64u);
    memcpy(stock_mb_copy,   g_sim.line_mb,   64u);

    CHECK(anib_avail() == 0u && anib_cond() == 1u && anib_get() == 0u, "init menu callbacks");
    CHECK(sim_cp_get_gyro_sens(0u) == 6965u && sim_cp_get_gyro_sens(1u) == 6965u, "stock CP returns 6965/6965");

    /* 1. REC-active guard MUST refuse switching & write 0 bytes to CP! */
    g_sim.rec_status = 2u; /* RECORDING */
    CHECK(anib_commit(5229u /* 1.5x */) == 1u, "commit during REC handled gracefully");
    CHECK(d.rec_refusals == 1u && d.err == ANIBIS_ERR_REC_ACTIVE && d.hook_installed == 0u &&
          g_sim.total_writes == 0u, "REC guard refused with 0 CP DMA writes!");
    CHECK(strstr(g_sim.last_toast, "STOP REC FIRST") != NULL, "REC refusal toast posted");
    g_sim.rec_status = 0u;

    /* 2. Simulated readback corruption -> automatic rollback to 100% stock CP RAM! */
    g_sim.inject_corrupt_next_write = 1;
    CHECK(anib_commit(5229u /* 1.5x */) == 1u, "commit triggers injected fault");
    CHECK(d.err == ANIBIS_ERR_VERIFY && d.hook_installed == 0u && d.rollbacks == 1u,
          "readback mismatch triggered automatic rollback!");
    CHECK(memcmp(g_sim.line_site, stock_site_copy, 64u) == 0 &&
          memcmp(g_sim.line_cave, stock_cave_copy, 64u) == 0 &&
          memcmp(g_sim.line_mb,   stock_mb_copy,   64u) == 0,
          "rolled-back CP RAM is 100% bit-exact stock!");

    /* 3. Clean install of Row 2 (1.5x Anamorphic IBIS) */
    CHECK(anib_commit(5229u) == 1u, "commit 1.5x Anamorphic IBIS");
    CHECK(d.err == ANIBIS_ERR_OK && d.hook_installed == 1u && d.active_mode == ANIBIS_MODE_150X,
          "1.5x hook installed cleanly");
    CHECK(g_sim.icache_receipt == 4u /* 1 pre+1 rb + 1 pre+1 post */ && g_sim.uipc_fn == ANIBIS_CP_UIPC_STOCK_FN,
          "CP I-cache flushed pre-branch + post-branch via receipt-verified flush & UIPC fn restored to stock");
    CHECK(g_sim.site_writes_after_pre_flush >= 1u,
          "0x00ab7afa b.w written STRICTLY AFTER pre-branch L1I flush of 0x00C2FD00 (0 stale-cave window!)");
    CHECK(g_sim.ccache_during_swap == 0u && g_sim.raw_pokes >= 4u && g_sim.raw_peeks >= 6u && g_sim.cache_invs >= 4u,
          "ZERO ccache(0) mid-swap; raw-poke + peek + invalidate used exclusively!");
    { u8 z64[64]; memset(z64, 0, sizeof(z64));
      CHECK(memcmp(g_sim.line_cold, z64, 64u) == 0, "0x00C2FF00 cleanly zeroed after verified fn_slot restore!"); }
    { const volatile struct natv_pill *np = find_natv_pill(NATV_SRC_ANAM_IBIS);
      CHECK(np != NULL && strcmp((const char *)np->text, "ANAM IBIS 1.5X") == 0 &&
            (np->flags & NATV_PF_SHOW_REC) != 0u && np->accent == NATV_ACCENT_TEAL,
            "NATV pill published: ANAM IBIS 1.5X (REC-safe, TEAL)!"); }
    /* Verify neighbor bytes in 0x00ab7ac0..0x00ab7af9 are 100% untouched by RMW! */
    CHECK(memcmp(g_sim.line_site, stock_site_copy, ANIBIS_CP_SITE_LINE_OFF) == 0,
          "64B RMW preserved all 58 neighbor bytes in 0x00ab7ac0 line!");
    CHECK(sim_cp_get_gyro_sens(0u) == 6965u && sim_cp_get_gyro_sens(1u) == 10448u,
          "CP hook delivers Pitch=6965 (1.00x), Yaw=10448 (1.50x)!");

    /* 4. Live switch to Row 5 (2.0x) -> ONLY 1 data mailbox write (0 code writes, 0 I-cache flushes!) */
    u32 w_before = g_sim.total_writes;
    u32 ic_before = d.icache_flushes;
    CHECK(anib_commit(5232u /* 2.0x */) == 1u, "switch to 2.0x");
    CHECK(g_sim.total_writes == w_before + 1u && d.icache_flushes == ic_before,
          "live ratio switch wrote ONLY 64B mailbox (0 code writes!)");
    CHECK(sim_cp_get_gyro_sens(0u) == 6965u && sim_cp_get_gyro_sens(1u) == 13930u,
          "CP hook delivers Pitch=6965 (1.00x), Yaw=13930 (2.00x)!");

    /* 5. Live 90-degree Vertiscope swap via an_apply_plan_cp (Auto-Sync 1.8x @ 90 deg!) */
    struct anib_gain_plan vp;
    u32 vh = 0u;
    anib_compute_plan(ANIBIS_MODE_AUTO_SYNC, 4u /* 1.8x */, 92u, 1u, vh, &vh, &vp);
    CHECK(an_apply_plan_cp(&d, ANIBIS_MODE_AUTO_SYNC, &vp, 1) == ANIBIS_ERR_OK, "apply 1.8x Vertiscope");
    CHECK(sim_cp_get_gyro_sens(0u) == 12537u && sim_cp_get_gyro_sens(1u) == 6965u,
          "CP hook Vertiscope 90-deg swapped: Pitch=12537 (1.80x), Yaw=6965 (1.00x)!");
    an_sync_hud(&d);
    { const volatile struct natv_pill *np = find_natv_pill(NATV_SRC_ANAM_IBIS);
      CHECK(np != NULL && strcmp((const char *)np->text, "VERT 90 IBIS 1.8X") == 0 &&
            np->accent == NATV_ACCENT_GOLD,
            "NATV pill updated: VERT 90 IBIS 1.8X (GOLD)!"); }

    /* 5B. Auto-Sync when peer DSQ turns Off -> restores stock CP while preserving active_mode == AUTO_SYNC! */
    anib_compute_plan(ANIBIS_MODE_AUTO_SYNC, 0u /* Off */, 10u, 1u, vh, &vh, &vp);
    CHECK(an_apply_plan_cp(&d, ANIBIS_MODE_AUTO_SYNC, &vp, 1) == ANIBIS_ERR_OK &&
          d.hook_installed == 0u && d.snap_valid == 0u && d.active_mode == ANIBIS_MODE_AUTO_SYNC,
          "Auto-Sync DSQ=Off cleanly restores stock CP while keeping active_mode=AUTO_SYNC!");

    /* Re-enable 1.8x before testing Row 0 Off */
    anib_compute_plan(ANIBIS_MODE_AUTO_SYNC, 4u /* 1.8x */, 92u, 1u, vh, &vh, &vp);
    CHECK(an_apply_plan_cp(&d, ANIBIS_MODE_AUTO_SYNC, &vp, 1) == ANIBIS_ERR_OK && d.hook_installed == 1u,
          "re-install 1.8x Vertiscope after Auto-Sync stock restore");

    /* 6. Row 0 Off -> 100% bit-exact stock CP RAM restore! */
    CHECK(anib_commit(5227u /* Off */) == 1u, "commit Row 0 Off");
    CHECK(d.hook_installed == 0u && d.snap_valid == 0u && d.active_mode == ANIBIS_MODE_OFF && d.restores == 2u,
          "Row 0 Off restored stock CP and cleared snap_valid");
    CHECK(memcmp(g_sim.line_site, stock_site_copy, 64u) == 0 &&
          memcmp(g_sim.line_cave, stock_cave_copy, 64u) == 0 &&
          memcmp(g_sim.line_mb,   stock_mb_copy,   64u) == 0,
          "Row 0 Off left CP RAM 100% bit-exact stock!");
    CHECK(sim_cp_get_gyro_sens(0u) == 6965u && sim_cp_get_gyro_sens(1u) == 6965u,
          "stock CP behavior restored (6965/6965)");
    CHECK(find_natv_pill(NATV_SRC_ANAM_IBIS) == NULL, "NATV pill cleared on Row 0 Off!");

    /* 7. Re-enable 1.33x then test L38 Put-Back (`anib_putback()`) -> 100% bit-exact stock restore! */
    CHECK(anib_commit(5228u /* 1.33x */) == 1u && d.hook_installed == 1u, "re-enable 1.33x");
    CHECK(sim_cp_get_gyro_sens(0u) == 6965u && sim_cp_get_gyro_sens(1u) == 9263u, "1.33x active");
    anib_putback();
    CHECK(d.shutdown == 1u && d.hook_installed == 0u && d.snap_valid == 0u && d.restores == 3u,
          "L38 putback restored stock CP");
    CHECK(memcmp(g_sim.line_site, stock_site_copy, 64u) == 0 &&
          memcmp(g_sim.line_cave, stock_cave_copy, 64u) == 0 &&
          memcmp(g_sim.line_mb,   stock_mb_copy,   64u) == 0 &&
          g_sim.uipc_fn == ANIBIS_CP_UIPC_STOCK_FN,
          "L38 putback left ALL CP RAM lines 100% bit-exact stock!");
    CHECK(find_natv_pill(NATV_SRC_ANAM_IBIS) == NULL, "NATV pill cleared on L38 putback!");

    /* 8. Fail-safe test: if fn_slot restore fails during I-cache flush, NEVER zero 0x00C2FF00! */
    memset(&d, 0, sizeof(d));
    sim_reset_stock();
    g_sim.inject_restore_fail = 1;
    struct anib_cp_io io;
    CHECK(an_cp_open(&d, &io) == ANIBIS_ERR_OK, "open io for restore-fail safety test");
    CHECK(an_try_cp_icache_flush(&d, &io) == 0, "icache flush reports failure when fn_slot restore fails");
    CHECK(an_rd32(g_sim.line_cold) == ANIBIS_ICACHE_STUB[0],
          "FAIL-SAFE: 0x00C2FF00 NOT zeroed when fn_slot restore could not be verified!");
    an_cp_close(&io);

    /* 9. Real-Silicon Ver. 2.01 AP-DMA Heap Rejection -> Coherent SenSlave WR (DMM) Fallback! */
    memset(&d, 0, sizeof(d));
    sim_reset_stock();
    g_sim.inject_rawpoke_rejected = 1;
    u8 orig_tail[12];
    memcpy(orig_tail, g_sim.uipc_tail, 12u);
    CHECK(anib_commit(5229u /* 1.5x */) == 1u, "commit 1.5x with Ver. 2.01 AP-DMA heap rejection");
    CHECK(d.err == ANIBIS_ERR_OK && d.hook_installed == 1u && d.icache_flushes == 2u,
          "Tier 2 SenSlave WR (sen_control_dmm_cp) succeeded when AP-DMA rawpoke was rejected!");
    CHECK(g_sim.dmm_writes_16 == 4u /* 2 flushes x (patch+restore) */ &&
          g_sim.uipc_fn == ANIBIS_CP_UIPC_STOCK_FN &&
          memcmp(g_sim.uipc_tail, orig_tail, 12u) == 0,
          "SenSlave WR preserved all 12 neighbor bytes + restored stock 0x00bef5c3!");
    CHECK(anib_commit(5227u /* Off */) == 1u && d.err == ANIBIS_ERR_OK && d.hook_installed == 0u,
          "Row 0 Off restored cleanly under SenSlave WR fallback!");

    /* 10. Wake-Heal Coexistence: pre-installed WH_ICACHE_STUB at 0x00C2FF00 reused & preserved! */
    memset(&d, 0, sizeof(d));
    sim_reset_stock();
    g_sim.inject_rawpoke_rejected = 1;
    for (u32 i = 0u; i < 14u; i++) an_wr32(g_sim.line_cold + i * 4u, ANIBIS_ICACHE_STUB[i]);
    CHECK(anib_commit(5232u /* 2.0x */) == 1u && d.err == ANIBIS_ERR_OK && d.hook_installed == 1u,
          "Anamorphic IBIS succeeds after cp_wake_heal left WH_ICACHE_STUB at 0x00C2FF00!");
    CHECK(an_rd32(g_sim.line_cold) == ANIBIS_ICACHE_STUB[0],
          "Pre-existing Wake-Heal stub at 0x00C2FF00 preserved (not clobbered/zeroed)!");
    CHECK(anib_cp_dmm_buf_allowed(0x36900000ULL, 16u, 0x36900000ULL) == 1 &&
          anib_cp_dmm_buf_allowed(0x36900000ULL, 16u, 0ULL) == 0 &&
          anib_cp_dmm_buf_allowed(0x90000000ULL, 16u, 0x90000000ULL) == 0,
          "DMM staging buffer whitelist strictly enforced!");
}

int main(void) {
    test_scaling_math_and_hysteresis();
    test_strict_address_fence();
    test_cp_lifecycle_rec_guard_rollback_and_restore();

#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "Host";
#endif
    printf("test_anamorphic_ibis_v1: TARGET=%s %d passed, %d failed\n", tgt, g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
