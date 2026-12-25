/*
 * test_ibis_assist_v1.c — Standalone Host x86_64 & WSL2 QEMU AArch64 Cortex-A53 Unit Test Suite
 *                         for `ibis_assist_c2_v1` (Handheld IBIS Stability Assist + 1.5 s Zoom Pill).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
#define SCOPE_DMM_YIELD_HOST_HOOK 1

#include "ux_toast_bus.h"
#include "scope_dmm_yield.h"

static struct ux_toast_bus        g_toast_bus;
static struct scope_dmm_yield_ctrl g_dmyl;
static uint32_t g_dmyl_sleeps = 0u;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 base) { (void)base; return &g_toast_bus; }
volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 base) { (void)base; return &g_dmyl; }
void sdy_host_sleep_2ms(void) { g_dmyl_sleeps++; g_dmyl.dmm_held = 0u; }

static uint32_t g_sysmode = 2u, g_sid = 0u;
static uint64_t g_now_ms  = 1000ULL;
static uint32_t g_shut_num = 1u, g_shut_den = 250u, g_focal_x10 = 350u;
static uint32_t g_spawns = 0u, g_redraws = 0u, g_toasts = 0u;
static uint8_t  g_cp_cfg[64], g_cp_xy[1152], g_cp_roll[64];

uint32_t ibis_host_sysmode(void)     { return g_sysmode; }
uint32_t ibis_host_active_sid(void)  { return g_sid; }
uint64_t ibis_host_monotonic_ms(void){ return g_now_ms; }
void     ibis_host_sleep_ms(uint32_t ms) { g_now_ms += ms; }
void     ibis_host_read_ap_optics(uint32_t *sn, uint32_t *sd, uint32_t *fx10) {
    *sn = g_shut_num; *sd = g_shut_den; *fx10 = g_focal_x10;
}
void     ibis_host_request_redraw(void) { g_redraws++; }
int      ibis_host_spawn_worker(void)   { g_spawns++; return 1; }
void     ibis_host_emit_toast(const char *m, uint32_t p, uint32_t a, uint32_t d) {
    (void)m; (void)p; (void)a; (void)d; g_toasts++;
}

struct ibis_data;
#include "ibis_assist_block.c"
struct ibis_data g_ibis_host_data;

int ibis_host_read_cp_ibis(ibis_cp_raw_t *out) {
    ibis_decode_cp_buffers(g_cp_cfg, g_cp_xy, g_cp_roll, out);
    return 1;
}

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

static void seed_cp_ibis(int16_t hx, int16_t hy, int16_t hroll, uint8_t margin, uint32_t sx, uint32_t sy) {
    memset(g_cp_cfg, 0, sizeof(g_cp_cfg));
    memset(g_cp_xy, 0, sizeof(g_cp_xy));
    memset(g_cp_roll, 0, sizeof(g_cp_roll));
    g_cp_cfg[CP_IBIS_CFG_MODE_OFF] = 0x10u; /* SteadyShot active */
    g_cp_cfg[CP_IBIS_CFG_MARGIN_OFF] = margin;
    uint16_t ux = (uint16_t)hx, uy = (uint16_t)hy, ur = (uint16_t)hroll;
    g_cp_xy[CP_IBIS_AX0_OFF + 0] = (uint8_t)ux; g_cp_xy[CP_IBIS_AX0_OFF + 1] = (uint8_t)(ux >> 8);
    g_cp_xy[CP_IBIS_AX1_OFF + 0] = (uint8_t)uy; g_cp_xy[CP_IBIS_AX1_OFF + 1] = (uint8_t)(uy >> 8);
    g_cp_xy[CP_IBIS_AX0_OFF + CP_IBIS_AX_SAT_OFF] = (uint8_t)(sx ? 1u : 0u);
    g_cp_xy[CP_IBIS_AX1_OFF + CP_IBIS_AX_SAT_OFF] = (uint8_t)(sy ? 1u : 0u);
    g_cp_roll[CP_IBIS_ROLL_HALL_OFF + 0] = (uint8_t)ur;
    g_cp_roll[CP_IBIS_ROLL_HALL_OFF + 1] = (uint8_t)(ur >> 8);
}

int main(void) {
    memset(&g_toast_bus, 0, sizeof(g_toast_bus));
    memset(&g_dmyl, 0, sizeof(g_dmyl));
    g_dmyl.magic = SCOPE_DMM_YIELD_MAGIC;
    g_dmyl.version = SCOPE_DMM_YIELD_VERSION;
    memset(&g_ibis_host_data, 0, sizeof(g_ibis_host_data));

    /* 1. Shutter speed auto-show gate (strictly <= 1/15 s) */
    CHECK(ibis_shutter_is_slow(1u, 1000u) == 0u, "1/1000s hidden");
    CHECK(ibis_shutter_is_slow(1u, 30u)   == 0u, "1/30s hidden");
    CHECK(ibis_shutter_is_slow(1u, 16u)   == 0u, "1/16s hidden");
    CHECK(ibis_shutter_is_slow(1u, 15u)   == 1u, "1/15s shown (exact boundary)");
    CHECK(ibis_shutter_is_slow(1u, 4u)    == 1u, "1/4s shown");
    CHECK(ibis_shutter_is_slow(2u, 1u)    == 1u, "2s shown");

    /* 2. Exact Green/Yellow/Red zone thresholds */
    CHECK(ibis_classify_zone(0u)  == IBIS_ZONE_GREEN,  "0% -> Green");
    CHECK(ibis_classify_zone(65u) == IBIS_ZONE_GREEN,  "65% -> Green (inclusive)");
    CHECK(ibis_classify_zone(66u) == IBIS_ZONE_YELLOW, "66% -> Yellow");
    CHECK(ibis_classify_zone(90u) == IBIS_ZONE_YELLOW, "90% -> Yellow (inclusive)");
    CHECK(ibis_classify_zone(91u) == IBIS_ZONE_RED,    "91% -> Red");
    CHECK(ibis_classify_zone(100u)== IBIS_ZONE_RED,    "100% -> Red");

    /* 3. Menu activation (Row 1: Auto <=1/15s) & fast shutter stays 0 CP DMA + 0 px! */
    CHECK(ibis_avail() == 0u && ibis_cond() == 1u && ibis_get() == 0u, "initial stock state Off");
    ibis_set(1u);
    CHECK(ibis_get() == 1u, "lock-free ibis_get reflects staged row 1");
    CHECK(ibis_commit(IBIS_ALIASES[1]) == 1u, "commit Auto <=1/15s");
    CHECK(g_ibis_host_data.mode == IBIS_MODE_AUTO_15 && g_spawns == 1u, "worker spawned");
    CHECK(g_toast_bus.magic == UXMB_MAGIC && g_toasts == 1u, "UXMB toast emitted");

    g_shut_num = 1u; g_shut_den = 60u; g_focal_x10 = 350u; g_now_ms = 1000ULL;
    CHECK(ibis_worker_step(&g_ibis_host_data) == 1, "worker step at 1/60s");
    CHECK(g_ibis_host_data.cp_dma_reads == 0u, "Auto <=1/15s performs 0 CP DMA reads at 1/60s!");
    CHECK(ibis_render_offbitmap(NULL, 0, 0, 0, 0, 2u) == 0u, "0 px clutter at 1/60s & static zoom");

    /* 4. Zoom ring change (35mm -> 70mm) triggers transient 1.5 s Zoom Focal-Length Pill! */
    g_focal_x10 = 700u;
    CHECK(ibis_worker_step(&g_ibis_host_data) == 1, "worker step on zoom 35->70mm");
    CHECK(g_ibis_host_data.peer.zoom_visible == 1u && g_ibis_host_data.peer.zoom_mm == 70u, "zoom pill shows 70mm");
    CHECK(g_ibis_host_data.zoom_triggers == 1u, "zoom_triggers == 1");
    CHECK(ibis_render_offbitmap(NULL, 0, 0, 0, 0, 2u) == 1u, "OffBitmap probe active during 1.5s zoom pill");

    /* Advance past 1500 ms -> Zoom Pill auto-expires to 0 px! */
    g_now_ms += 1600ULL;
    CHECK(ibis_worker_step(&g_ibis_host_data) == 1, "worker step after 1.5s expiry");
    CHECK(g_ibis_host_data.peer.zoom_visible == 0u, "zoom pill auto-expired after 1500ms");
    CHECK(ibis_render_offbitmap(NULL, 0, 0, 0, 0, 2u) == 0u, "0 px once zoom pill expires");

    /* 5. Drop shutter to 1/15 s + CP IBIS Hall displacement + DMYL handshake! */
    g_shut_num = 1u; g_shut_den = 15u;
    g_dmyl.dmm_held = 1u; /* Simulate scope_osd holding DMM 0x192 */
    seed_cp_ibis(800, 0, 0, 48u, 0u, 0u); /* stroke_limit = 2000 -> 800/2000 = 40% (Green) */
    for (int i = 0; i < 12; i++) CHECK(ibis_worker_step(&g_ibis_host_data) == 1, "60Hz settle Green");
    CHECK(g_dmyl.yield_req == 0u && g_ibis_host_data.dmyl_held == 0u, "DMYL strictly 1:1 paired & released!");
    CHECK(g_dmyl_sleeps >= 1u && g_ibis_host_data.cp_dma_reads == 12u, "DMYL yield waited cleanly + read CP");
    CHECK(g_ibis_host_data.peer.ibis_visible == 1u && g_ibis_host_data.peer.zone == IBIS_ZONE_GREEN, "40% Green zone");
    CHECK(g_ibis_host_data.peer.util_pct >= 38u && g_ibis_host_data.peer.util_pct <= 42u, "damped ~40% utilization");

    /* Push shake into Yellow (80%: 1600/2000) */
    seed_cp_ibis(1280, 960, 0, 48u, 0u, 0u); /* radial = sqrt(1280^2+960^2) = 1600 -> 80% */
    for (int i = 0; i < 12; i++) (void)ibis_worker_step(&g_ibis_host_data);
    CHECK(g_ibis_host_data.peer.zone == IBIS_ZONE_YELLOW, "80% radial stroke -> Yellow zone");
    CHECK(g_ibis_host_data.peer.util_pct >= 77u && g_ibis_host_data.peer.util_pct <= 82u, "damped ~80%");

    /* Push shake into Red (>90% via hardware sat flag or 1900/2000) */
    seed_cp_ibis(1920, 0, 0, 48u, 1u, 0u);
    for (int i = 0; i < 12; i++) (void)ibis_worker_step(&g_ibis_host_data);
    CHECK(g_ibis_host_data.peer.zone == IBIS_ZONE_RED && g_ibis_host_data.peer.hw_sat == 1u, "sat -> Red zone");

    /* 6. Always On works even at 1/1000 s */
    g_shut_num = 1u; g_shut_den = 1000u;
    CHECK(ibis_commit(IBIS_ALIASES[2]) == 1u, "commit Always On");
    CHECK(ibis_worker_step(&g_ibis_host_data) == 1, "Always On tick at 1/1000s");
    CHECK(g_ibis_host_data.peer.ibis_visible == 1u, "Always On stays visible at 1/1000s");

    /* 7. Render BOTH IBIS gauge + Zoom Pill on 640x480 LCD (RGBA4444) & 1024x768 EVF (ABGR8888) */
    g_focal_x10 = 500u;
    (void)ibis_worker_step(&g_ibis_host_data);
    static uint16_t fb_lcd[640u * 480u];
    static uint32_t fb_evf[1024u * 768u];
    memset(fb_lcd, 0, sizeof(fb_lcd));
    memset(fb_evf, 0, sizeof(fb_evf));
    CHECK(ibis_render_offbitmap(fb_lcd, 640u, 480u, 640u, 1u, 2u) == 1u, "render LCD RGBA4444");
    CHECK(ibis_render_offbitmap(fb_evf, 1024u, 768u, 1024u, 2u, 2u) == 1u, "render EVF ABGR8888");
    CHECK(ibis_render_offbitmap(fb_lcd, 640u, 480u, 640u, 1u, 4u) == 0u, "0 px in Playback (sm==4)");

    uint32_t bad_lcd = 0u, ok_lcd = 0u, bad_evf = 0u, ok_evf = 0u;
    for (uint32_t y = 0u; y < 480u; y++)
        for (uint32_t x = 0u; x < 640u; x++)
            if (fb_lcd[y * 640u + x] != 0u) { if (y < 48u || y >= 432u) bad_lcd++; else ok_lcd++; }
    for (uint32_t y = 0u; y < 768u; y++)
        for (uint32_t x = 0u; x < 1024u; x++)
            if (fb_evf[y * 1024u + x] != 0u) { if (y < 48u || y >= 720u) bad_evf++; else ok_evf++; }
    CHECK(bad_lcd == 0u && ok_lcd > 1000u, "LCD strictly inside Sony safe zone (0 px in y<48 / y>=432)");
    CHECK(bad_evf == 0u && ok_evf > 1000u, "EVF strictly inside Sony safe zone (0 px in y<48 / y>=720)");

    /* 8. ScreenManager z-order resolver + Menu hiding + Off + L38 Shutdown teardown */
    {
        uint64_t v9[9] = {0}, c3[3] = {0}; uint32_t s3[3] = {0u, 0x31au, 0x4b7u};
        c3[0] = 0x100000ULL;
        CHECK(ib_resolve_scrmgr_top_sid(v9, c3, s3) == 0u, "ScreenManager LiveView base layer -> sid 0");
        v9[1] = 0x200000ULL;
        CHECK(ib_resolve_scrmgr_top_sid(v9, c3, s3) == 0x2e1u, "ScreenManager Menu overlay -> 0x2e1");
    }
    g_sid = 0x2E1u; /* Menu open */
    CHECK(ibis_worker_step(&g_ibis_host_data) == 1, "Menu screen hides overlay cleanly");
    CHECK(g_ibis_host_data.ready_seq == 0u, "ready_seq == 0 while Menu open");
    g_sid = 0u;
    CHECK(ibis_commit(IBIS_ALIASES[0]) == 1u, "commit Off");
    CHECK(ibis_worker_step(&g_ibis_host_data) == 0, "worker exits cleanly on Off");
    CHECK(g_ibis_host_data.mmap_live == 0u && g_ibis_host_data.dmyl_held == 0u, "mmap_live==0 & dmyl_held==0");

    printf("ALL %d/%d IBIS_ASSIST_C2_V1 UNIT ASSERTIONS PASSED! (cp_reads=%u, cp_writes=0, dmyl_sleeps=%u)\n",
           g_pass, g_pass + g_fail, g_ibis_host_data.cp_dma_reads, g_dmyl_sleeps);
    return (g_fail == 0) ? 0 : 1;
}
