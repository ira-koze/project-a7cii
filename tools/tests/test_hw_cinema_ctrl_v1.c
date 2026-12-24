/*
 * test_hw_cinema_ctrl_v1.c — Exhaustive Host x86_64 & QEMU AArch64 Unit Test Suite
 *                            for Wave 32 Hardware Cinema Control (`hw_cinema_ctrl_c2_v1`)
 *
 * Compiles with `-O2 -Wall -Wextra -Werror` on BOTH x86_64 and AArch64 (`cortex_a53`).
 * Verifies:
 *   1. Exact Ver. 2.01 UIPC 0x90B80904 (slot=2) & Cetus 0x90030001 (0x40CE/0x404D/0x40D4/0x40B8) wire layouts
 *   2. Feature 1: Front Physical REC Tally Lamp (Steady, 1 Hz Pulse, Playback/Idle/Menu/L38 OFF invariants, Pulse Test)
 *   3. Feature 2: Auto Bokeh-Safe Hybrid Shutter (<=1/800 EFCS <-> >=1/1000 Elec, deadband hysteresis, flash guard, orig restore)
 *   4. Feature 3: Thermal Shield v2 (sysfs/CMOS/Board fusion, 48.0 C / 45.0 C hysteresis, Menu-safe undim, Stealth LCD Dim)
 *   5. Feature 4: Force 120 Hz EVF Lock (0x40D4 + 0x40B8 pair, mode-change re-assert, clean 60/120 Hz orig restore)
 *   6. All 8 menu rows (avail/cond/get/set/commit), dynamic label sync, UXMB v1 toast bus (UX_SRC_HWCTRL=31u),
 *      ScreenManager z-order resolution, and full Level 38 synchronous teardown safety!
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "hw_cinema_ctrl_block.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond) do { \
    if (cond) { g_pass++; } \
    else { \
        g_fail++; \
        fprintf(stderr, "FAIL @ line %d: %s\n", __LINE__, #cond); \
    } \
} while (0)

struct hwctrl_data g_hwctrl_host_data;
static struct ux_toast_bus g_toast_bus;

/* Mock sensors & recorded IPC call logs */
static hwctrl_sensors_t g_mock_sensors;

typedef struct {
    u32 count;
    u32 last_val;
    u32 vals[64];
} mock_ipc_log_t;

static mock_ipc_log_t g_log_tally;
static mock_ipc_log_t g_log_shutter;
static mock_ipc_log_t g_log_backlight;
static mock_ipc_log_t g_log_evf;

static u32  g_sync_label_calls = 0u;
static u32  g_sleep_total_ms   = 0u;
static u32  g_toast_calls      = 0u;
static char g_last_toast[64];

static void reset_env(void) {
    memset(&g_hwctrl_host_data, 0, sizeof(g_hwctrl_host_data));
    memset(&g_toast_bus,        0, sizeof(g_toast_bus));
    memset(&g_mock_sensors,     0, sizeof(g_mock_sensors));
    memset(&g_log_tally,        0, sizeof(g_log_tally));
    memset(&g_log_shutter,      0, sizeof(g_log_shutter));
    memset(&g_log_backlight,    0, sizeof(g_log_backlight));
    memset(&g_log_evf,          0, sizeof(g_log_evf));
    g_sync_label_calls = 0u;
    g_sleep_total_ms   = 0u;
    g_toast_calls      = 0u;
    g_last_toast[0]    = '\0';

    g_mock_sensors.now_ms       = 1000ULL;
    g_mock_sensors.sysmode      = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.rec_stat     = 0u;
    g_mock_sensors.is_menu_open = 0u;
    g_mock_sensors.tv_num       = 1u;
    g_mock_sensors.tv_den       = 250u;
    g_mock_sensors.flash_active = 0u;
    g_mock_sensors.temp_dc      = 350; /* 35.0 C */
    g_mock_sensors.sony_temp_warn = 0u;
    g_mock_sensors.cur_evf_fr   = HWCTRL_EVF_FR_60HZ;
    g_mock_sensors.orig_shutter = HWCTRL_SHUTTER_EFCS;
}

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_toast_bus;
}

void hwctrl_host_sleep_ms(u32 ms) {
    g_sleep_total_ms += ms;
    g_mock_sensors.now_ms += (u64)ms;
}

void hwctrl_host_read_sensors(hwctrl_sensors_t *out) {
    *out = g_mock_sensors;
}

static void log_ipc(mock_ipc_log_t *log, u32 val) {
    if (log->count < 64u) log->vals[log->count] = val;
    log->count++;
    log->last_val = val;
}

int hwctrl_host_send_tally(volatile struct hwctrl_data *d, u32 led_on) {
    u8 payload[4];
    hwctrl_pack_afled_uipc(payload, led_on);
    /* Verify isolated slot=2 & level 2/3 on every single emitted UIPC packet! */
    CHECK(payload[0] == 2u && payload[1] == 0u && payload[3] == 0u);
    CHECK(payload[2] == (led_on ? 3u : 2u));
    log_ipc(&g_log_tally, led_on ? 1u : 0u);
    d->ipc_tally_calls++;
    d->tally_hw_on = led_on ? 1u : 0u;
    return 1;
}

int hwctrl_host_send_shutter(volatile struct hwctrl_data *d, u32 val) {
    u8 pkt[12];
    hwctrl_pack_cetus_u8(pkt, HWCTRL_PID_SHUTTER_TYPE, (u8)(val ? 1u : 0u));
    CHECK(pkt[0] == 0x05u && pkt[2] == 0xCEu && pkt[3] == 0x40u && pkt[8] == (u8)(val ? 1u : 0u));
    log_ipc(&g_log_shutter, val ? 1u : 0u);
    d->ipc_40ce_calls++;
    d->bokeh_hw_type = val ? 1u : 0u;
    return 1;
}

int hwctrl_host_send_backlight(volatile struct hwctrl_data *d, u32 val) {
    u8 pkt[12];
    hwctrl_pack_cetus_u8(pkt, HWCTRL_PID_AUTO_BACKLIGHT, (u8)(val ? 1u : 0u));
    CHECK(pkt[0] == 0x05u && pkt[2] == 0x4Du && pkt[3] == 0x40u && pkt[8] == (u8)(val ? 1u : 0u));
    log_ipc(&g_log_backlight, val ? 1u : 0u);
    d->ipc_404d_calls++;
    d->lcd_hw_dimmed = (val == 0u) ? 1u : 0u;
    return 1;
}

int hwctrl_host_send_evf(volatile struct hwctrl_data *d, u32 val) {
    u8 p1[12], p2[12];
    hwctrl_pack_cetus_u8(p1, HWCTRL_PID_STILL_HI_EE_FR, (u8)(val ? 1u : 0u));
    hwctrl_pack_cetus_u8(p2, HWCTRL_PID_EE_FR_BY_EVF,   (u8)(val ? 1u : 0u));
    CHECK(p1[0] == 0x05u && p1[2] == 0xD4u && p1[3] == 0x40u && p1[8] == (u8)(val ? 1u : 0u));
    CHECK(p2[0] == 0x05u && p2[2] == 0xB8u && p2[3] == 0x40u && p2[8] == (u8)(val ? 1u : 0u));
    log_ipc(&g_log_evf, val ? 1u : 0u);
    d->ipc_evf_calls++;
    d->evf_hw_locked = (val != 0u) ? 1u : 0u;
    return 1;
}

void hwctrl_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)prio; (void)accent; (void)dur_ms;
    g_toast_calls++;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
}

void hwctrl_host_sync_labels(volatile struct hwctrl_data *d) {
    (void)d;
    g_sync_label_calls++;
}

int hwctrl_host_spawn_worker(void) {
    return 0; /* Deterministic single-threaded tick execution in unit tests */
}

u32 hwctrl_host_label_make(void) {
    g_hwctrl_host_data.label_id        = 0x01000001u;
    g_hwctrl_host_data.id_tally_off    = 0x01000002u;
    g_hwctrl_host_data.id_tally_steady = 0x01000010u;
    g_hwctrl_host_data.id_tally_pulse  = 0x01000011u;
    g_hwctrl_host_data.id_bokeh_off    = 0x01000003u;
    g_hwctrl_host_data.id_bokeh_on     = 0x01000012u;
    g_hwctrl_host_data.id_therm_off    = 0x01000004u;
    g_hwctrl_host_data.id_therm_on     = 0x01000013u;
    g_hwctrl_host_data.id_stealth_off  = 0x01000005u;
    g_hwctrl_host_data.id_stealth_on   = 0x01000014u;
    g_hwctrl_host_data.id_evf_off      = 0x01000006u;
    g_hwctrl_host_data.id_evf_on       = 0x01000015u;
    return 1u;
}

/* =========================================================================
 * Test 1: Wire Packet Encoding, Sysfs Parsing, Temp Fusion & ScreenManager
 * ========================================================================= */
static void test_packets_and_helpers(void) {
    u8 af[4];
    hwctrl_pack_afled_uipc(af, 1u);
    CHECK(af[0] == 2u && af[1] == 0u && af[2] == 3u && af[3] == 0u);
    hwctrl_pack_afled_uipc(af, 0u);
    CHECK(af[0] == 2u && af[1] == 0u && af[2] == 2u && af[3] == 0u);

    u8 pkt[12];
    hwctrl_pack_cetus_u8(pkt, 0x40CEu, 1u);
    CHECK(pkt[0] == 5u && pkt[1] == 0u && pkt[2] == 0xCEu && pkt[3] == 0x40u);
    CHECK(pkt[4] == 0u && pkt[5] == 0u && pkt[6] == 0u && pkt[7] == 0u);
    CHECK(pkt[8] == 1u && pkt[9] == 0u && pkt[10] == 0u && pkt[11] == 0u);

    hwctrl_pack_cetus_u8(pkt, 0x404Du, 0u);
    CHECK(pkt[0] == 5u && pkt[2] == 0x4Du && pkt[3] == 0x40u && pkt[8] == 0u);
    hwctrl_pack_cetus_u8(pkt, 0x40D4u, 1u);
    CHECK(pkt[0] == 5u && pkt[2] == 0xD4u && pkt[3] == 0x40u && pkt[8] == 1u);
    hwctrl_pack_cetus_u8(pkt, 0x40B8u, 1u);
    CHECK(pkt[0] == 5u && pkt[2] == 0xB8u && pkt[3] == 0x40u && pkt[8] == 1u);

    /* Recording active classifier (0=STBY, 1=START_PROC, 2=REC, 3=STOP_PROC, 4=DELAY) */
    CHECK(hwctrl_is_rec_active(0u) == 0u);
    CHECK(hwctrl_is_rec_active(1u) == 1u);
    CHECK(hwctrl_is_rec_active(2u) == 1u);
    CHECK(hwctrl_is_rec_active(3u) == 0u);
    CHECK(hwctrl_is_rec_active(4u) == 0u);

    /* Sysfs integer parser & temp fusion (0 FP!) */
    i32 val = 0;
    CHECK(hwctrl_parse_sysfs_i32("48150\n", 6u, &val) == 1 && val == 48150);
    CHECK(hwctrl_sysfs_temp_to_dc(48150) == 482);
    CHECK(hwctrl_sysfs_temp_to_dc(47949) == 479);
    CHECK(hwctrl_sysfs_temp_to_dc(48)    == 480);
    CHECK(hwctrl_sysfs_temp_to_dc(999999) == HWCTRL_TEMP_INVALID_DC);
    CHECK(hwctrl_parse_sysfs_i32("  -12500\r\n", 10u, &val) == 1 && val == -12500);
    CHECK(hwctrl_sysfs_temp_to_dc(-12500) == -125);
    CHECK(hwctrl_parse_sysfs_i32("abc", 3u, &val) == 0);
    CHECK(hwctrl_fuse_temp_dc(412, 46, 44) == 460);
    CHECK(hwctrl_fuse_temp_dc(483, 46, 44) == 483);
    CHECK(hwctrl_fuse_temp_dc(HWCTRL_TEMP_INVALID_DC, 0, 49) == 490);
    CHECK(hwctrl_fuse_temp_dc(HWCTRL_TEMP_INVALID_DC, 0, 0)  == HWCTRL_TEMP_INVALID_DC);

    /* ScreenManager z-order resolver */
    u64 view9[9] = { 0 };
    u64 ctrl3[3] = { 0 };
    u32 sid3[3]  = { 0u, 0x31Au, 0x4B7u };
    ctrl3[0] = 0x100000ULL;
    CHECK(hwctrl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u);
    CHECK(hwctrl_is_liveview_sid(0u) == 1u);
    ctrl3[1] = 0x200000ULL;
    CHECK(hwctrl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31Au);
    CHECK(hwctrl_is_liveview_sid(0x31Au) == 0u);
    ctrl3[2] = 0x300000ULL;
    CHECK(hwctrl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x4B7u);
}

/* =========================================================================
 * Test 2: Feature 1 — Real Physical Front REC Tally Lamp (slot=2, Steady + 1 Hz Pulse)
 * ========================================================================= */
static void test_front_tally_lamp(void) {
    reset_env();
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_MOVIE;
    g_mock_sensors.rec_stat = 2u; /* Recording, but Tally is OFF by default */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 0u && g_hwctrl_host_data.tally_hw_on == 0u);

    /* Enable Steady mode via Row 0 commit while idle (rec_stat == 0) */
    g_mock_sensors.rec_stat = 0u;
    hwctrl_set(HWCTRL_ROW_TALLY);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_STEADY);
    CHECK(g_log_tally.count == 0u && g_hwctrl_host_data.tally_hw_on == 0u); /* Must stay OFF when idle! */

    /* Start recording (rec_stat=1 START_PROC -> 2 RECORDING): lights ONCE, zero chatter! */
    g_mock_sensors.rec_stat = 1u;
    CHECK(hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC) == 1);
    CHECK(g_log_tally.count == 1u && g_log_tally.last_val == 1u && g_hwctrl_host_data.tally_hw_on == 1u);

    g_mock_sensors.rec_stat = 2u;
    for (int i = 0; i < 5; i++) {
        g_mock_sensors.now_ms += 50ULL;
        CHECK(hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC) == 1);
    }
    CHECK(g_log_tally.count == 1u); /* Idempotent: zero redundant UIPC calls while steady ON! */

    /* Playback safety invariant: entering Playback MUST turn LED OFF immediately! */
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_PLAYBACK;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 2u && g_log_tally.last_val == 0u && g_hwctrl_host_data.tally_hw_on == 0u);

    /* Back to Movie REC -> turns ON again, then STOP_PROC (3) -> turns OFF immediately! */
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_MOVIE;
    g_mock_sensors.rec_stat = 2u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 3u && g_log_tally.last_val == 1u);
    g_mock_sensors.rec_stat = 3u; /* STOP_PROC */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 4u && g_log_tally.last_val == 0u && g_hwctrl_host_data.tally_hw_on == 0u);

    /* Cycle Row 0 -> 1 Hz Pulse mode (500 ms ON / 500 ms OFF) */
    g_mock_sensors.rec_stat = 0u;
    hwctrl_set(HWCTRL_ROW_TALLY);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_PULSE);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u); /* Menu-safe idle: still OFF! */

    g_mock_sensors.now_ms = 5000ULL;
    g_mock_sensors.rec_stat = 2u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC); /* t=0: ON */
    CHECK(g_log_tally.count == 5u && g_log_tally.last_val == 1u);
    g_mock_sensors.now_ms = 5450ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC); /* t=450: still ON */
    CHECK(g_log_tally.count == 5u && g_hwctrl_host_data.tally_hw_on == 1u);
    g_mock_sensors.now_ms = 5500ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC); /* t=500: OFF */
    CHECK(g_log_tally.count == 6u && g_log_tally.last_val == 0u);
    g_mock_sensors.now_ms = 6000ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC); /* t=1000: ON */
    CHECK(g_log_tally.count == 7u && g_log_tally.last_val == 1u);

    /* Stop recording mid-ON pulse -> MUST turn OFF immediately! */
    g_mock_sensors.rec_stat = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 8u && g_log_tally.last_val == 0u && g_hwctrl_host_data.tally_hw_on == 0u);

    /* Safe 1-shot Tally Pulse Test while idle -> sends ON, sleeps 150 ms, sends OFF! */
    u32 before_cnt = g_log_tally.count;
    g_sleep_total_ms = 0u;
    hwctrl_set(HWCTRL_ROW_TALLY_TEST);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY_TEST]) == 1u);
    CHECK(g_log_tally.count == before_cnt + 2u);
    CHECK(g_log_tally.vals[before_cnt] == 1u && g_log_tally.vals[before_cnt + 1u] == 0u);
    CHECK(g_sleep_total_ms == HWCTRL_TALLY_TEST_MS && g_hwctrl_host_data.tally_hw_on == 0u);
    CHECK(g_hwctrl_host_data.tally_test_runs == 1u);

    /* L38 Teardown Safety Invariant: while actively recording ON, teardown MUST force slot=2 OFF! */
    g_mock_sensors.rec_stat = 2u;
    g_mock_sensors.now_ms = 7000ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_hwctrl_host_data.tally_hw_on == 1u);
    hwctrl_teardown_sync();
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u && g_log_tally.last_val == 0u);
    CHECK(g_hwctrl_host_data.teardown_done == 1u);
}

/* =========================================================================
 * Test 3: Feature 2 — Auto Bokeh-Safe Hybrid Shutter (1/800 <-> 1/1000 Hysteresis)
 * ========================================================================= */
static void test_bokeh_hybrid_shutter(void) {
    reset_env();
    g_mock_sensors.sysmode      = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.rec_stat     = 0u;
    g_mock_sensors.flash_active = 0u;
    g_mock_sensors.orig_shutter = HWCTRL_SHUTTER_EFCS;
    g_mock_sensors.tv_num       = 1u;
    g_mock_sensors.tv_den       = 500u; /* 1/500 s -> EFCS */

    /* Enable Bokeh Hybrid Shutter via Row 1 */
    hwctrl_set(HWCTRL_ROW_BOKEH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_BOKEH]) == 1u);
    CHECK(g_hwctrl_host_data.bokeh_en == 1u);
    CHECK(g_log_shutter.count == 0u); /* Already EFCS -> 0 redundant IPC! */

    /* 1/800 s -> stays EFCS */
    g_mock_sensors.tv_den = 800u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 0u && g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_EFCS);

    /* Deadband 1/900 s approaching from EFCS -> holds EFCS (zero chatter!) */
    g_mock_sensors.tv_den = 900u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 0u && g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_EFCS);

    /* Cross >= 1/1000 s -> switches immediately to Pure e-Shutter (1)! */
    g_mock_sensors.tv_den = 1000u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 1u && g_log_shutter.last_val == HWCTRL_SHUTTER_ELEC);
    CHECK(g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_ELEC);

    /* Fast speeds 1/1600, 1/4000, 1/8000 -> stays Pure e-Shutter with 0 extra IPCs */
    u32 fast_dens[3] = { 1600u, 4000u, 8000u };
    for (int i = 0; i < 3; i++) {
        g_mock_sensors.tv_den = fast_dens[i];
        (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    }
    CHECK(g_log_shutter.count == 1u);

    /* Drop into hysteresis deadband 1/900 s from Elec -> HOLDS Elec (1/3-stop hysteresis!) */
    g_mock_sensors.tv_den = 900u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 1u && g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_ELEC);

    /* Drop to <= 1/800 s -> switches cleanly back to EFCS (0)! */
    g_mock_sensors.tv_den = 800u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 2u && g_log_shutter.last_val == HWCTRL_SHUTTER_EFCS);

    /* Slow multi-second exposure 13/10 (1.3 s) -> stays EFCS */
    g_mock_sensors.tv_num = 13u; g_mock_sensors.tv_den = 10u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 2u);

    /* Flash safety guard: at 1/4000 s (Elec), enabling flash forces EFCS immediately! */
    g_mock_sensors.tv_num = 1u; g_mock_sensors.tv_den = 4000u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 3u && g_log_shutter.last_val == HWCTRL_SHUTTER_ELEC);
    g_mock_sensors.flash_active = 1u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 4u && g_log_shutter.last_val == HWCTRL_SHUTTER_EFCS);
    g_mock_sensors.flash_active = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 5u && g_log_shutter.last_val == HWCTRL_SHUTTER_ELEC);

    /* Recording guard: starting Movie Quick-Rec cleanly restores original shutter type (EFCS)! */
    g_mock_sensors.rec_stat = 2u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 6u && g_log_shutter.last_val == HWCTRL_SHUTTER_EFCS);
    g_mock_sensors.rec_stat = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 7u && g_log_shutter.last_val == HWCTRL_SHUTTER_ELEC);

    /* Disabling Bokeh Hybrid restores user's original shutter type (EFCS) cleanly! */
    hwctrl_set(HWCTRL_ROW_BOKEH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_BOKEH]) == 1u);
    CHECK(g_hwctrl_host_data.bokeh_en == 0u);
    CHECK(g_log_shutter.count == 8u && g_log_shutter.last_val == HWCTRL_SHUTTER_EFCS);

    /* Also verify restoration when user's original shutter type was Pure Electronic (1)! */
    reset_env();
    g_mock_sensors.sysmode      = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.orig_shutter = HWCTRL_SHUTTER_ELEC;
    g_mock_sensors.tv_num       = 1u;
    g_mock_sensors.tv_den       = 250u; /* slow -> forces EFCS (0) */
    hwctrl_set(HWCTRL_ROW_BOKEH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_BOKEH]) == 1u);
    CHECK(g_log_shutter.count == 1u && g_log_shutter.last_val == HWCTRL_SHUTTER_EFCS);
    hwctrl_teardown_sync();
    CHECK(g_log_shutter.count == 2u && g_log_shutter.last_val == HWCTRL_SHUTTER_ELEC);
}

/* =========================================================================
 * Test 4: Feature 3 — Thermal Shield v2 LCD Backlight Dim (PID 0x404D)
 * ========================================================================= */
static void test_thermal_lcd_dim(void) {
    reset_env();
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_MOVIE;
    g_mock_sensors.temp_dc = 479; /* 47.9 C (just below 48.0 C) */

    /* Enable Thermal Auto 48C Dim via Row 2 */
    hwctrl_set(HWCTRL_ROW_THERMAL);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_THERMAL]) == 1u);
    CHECK(g_hwctrl_host_data.therm_dim_en == 1u);
    CHECK(g_log_backlight.count == 0u && g_hwctrl_host_data.lcd_hw_dimmed == 0u);

    /* Hit 48.0 C -> engages LCD dim (PID 0x404D = 0) + toast! */
    g_mock_sensors.temp_dc = 480;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 1u && g_log_backlight.last_val == HWCTRL_BACKLIGHT_DIM);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 1u);
    CHECK(strstr(g_last_toast, "48C") != NULL);

    /* Deadband 47.0 C -> 45.1 C: stays dimmed, zero chatter! */
    g_mock_sensors.temp_dc = 451;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 1u && g_hwctrl_host_data.lcd_hw_dimmed == 1u);

    /* Menu-safe auto-undim: opening Menu temporarily restores NORMAL (1), closing re-dims (0)! */
    g_mock_sensors.is_menu_open = 1u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 2u && g_log_backlight.last_val == HWCTRL_BACKLIGHT_NORMAL);
    g_mock_sensors.is_menu_open = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 3u && g_log_backlight.last_val == HWCTRL_BACKLIGHT_DIM);

    /* Cool down to 45.0 C -> clears thermal latch & restores NORMAL (1) + toast! */
    g_mock_sensors.temp_dc = 450;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 4u && g_log_backlight.last_val == HWCTRL_BACKLIGHT_NORMAL);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 0u);
    CHECK(strstr(g_last_toast, "45C") != NULL);

    /* Manual Stealth Dim LCD toggle (Row 3) at cool 34.0 C -> immediate dim & L38 restore! */
    g_mock_sensors.temp_dc = 340;
    hwctrl_set(HWCTRL_ROW_STEALTH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_STEALTH]) == 1u);
    CHECK(g_hwctrl_host_data.stealth_dim == 1u);
    CHECK(g_log_backlight.count == 5u && g_log_backlight.last_val == HWCTRL_BACKLIGHT_DIM);
    hwctrl_teardown_sync();
    CHECK(g_log_backlight.count == 6u && g_log_backlight.last_val == HWCTRL_BACKLIGHT_NORMAL);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 0u);
}

/* =========================================================================
 * Test 5: Feature 4 — Force 120 Hz EVF Lock (PID 0x40D4 + PID 0x40B8)
 * ========================================================================= */
static void test_force_120hz_evf(void) {
    reset_env();
    g_mock_sensors.sysmode    = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.cur_evf_fr = HWCTRL_EVF_FR_60HZ; /* User started at 60 Hz */

    /* Enable Force 120Hz EVF via Row 4 */
    hwctrl_set(HWCTRL_ROW_EVF120);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_EVF120]) == 1u);
    CHECK(g_hwctrl_host_data.evf_120_en == 1u);
    CHECK(g_log_evf.count == 1u && g_log_evf.last_val == HWCTRL_EVF_FR_120HZ);
    CHECK(g_hwctrl_host_data.evf_hw_locked == 1u);

    /* Steady ticks in Stills -> 0 extra IPCs */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_evf.count == 1u);

    /* Switching Stills -> Movie re-asserts 120 Hz cleanly */
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_MOVIE;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_evf.count == 2u && g_log_evf.last_val == HWCTRL_EVF_FR_120HZ);

    /* Disabling cleanly restores user's original 60 Hz */
    hwctrl_set(HWCTRL_ROW_EVF120);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_EVF120]) == 1u);
    CHECK(g_hwctrl_host_data.evf_120_en == 0u);
    CHECK(g_log_evf.count == 3u && g_log_evf.last_val == HWCTRL_EVF_FR_60HZ);
    CHECK(g_hwctrl_host_data.evf_hw_locked == 0u);

    /* Verify L38 teardown restores 120 Hz if user originally had 120 Hz! */
    reset_env();
    g_mock_sensors.cur_evf_fr = HWCTRL_EVF_FR_120HZ;
    hwctrl_set(HWCTRL_ROW_EVF120);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_EVF120]) == 1u);
    CHECK(g_log_evf.count == 1u && g_log_evf.last_val == HWCTRL_EVF_FR_120HZ);
    hwctrl_teardown_sync();
    CHECK(g_log_evf.count == 2u && g_log_evf.last_val == HWCTRL_EVF_FR_120HZ);
}

/* =========================================================================
 * Test 6: Full 8-Row Menu Callbacks, Preset All-On, All-Off & UXMB Toast Bus
 * ========================================================================= */
static void test_menu_and_uxmb(void) {
    reset_env();
    CHECK(hwctrl_cond() == 1u);
    CHECK(hwctrl_avail() == 0u);
    CHECK(hwctrl_get() == 0u);

    /* Exercise all 8 rows like Sony Menu / Layer-1 pb_callbacks */
    for (u32 r = 0u; r < HWCTRL_NROWS; r++) {
        hwctrl_set(r);
        CHECK(hwctrl_get() == r);
        CHECK(hwctrl_commit(HWCTRL_ALIASES[r]) == 1u);
        CHECK(hwctrl_get() == r);
    }

    /* Verify Row 5 (Cinema Preset: All On) arms all 4 controls & Row 7 (All Controls: Off) restores all 4! */
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.rec_stat = 2u;
    g_mock_sensors.temp_dc = 495;
    g_mock_sensors.tv_num = 1u; g_mock_sensors.tv_den = 2000u;

    hwctrl_set(HWCTRL_ROW_PRESET_ALL);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_PRESET_ALL]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_STEADY);
    CHECK(g_hwctrl_host_data.bokeh_en == 1u);
    CHECK(g_hwctrl_host_data.therm_dim_en == 1u);
    CHECK(g_hwctrl_host_data.evf_120_en == 1u);
    CHECK(g_hwctrl_host_data.tally_hw_on == 1u);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 1u);
    CHECK(g_hwctrl_host_data.evf_hw_locked == 1u);

    /* Stop REC -> Bokeh engages Pure e-Shutter (1/2000 s) & Tally turns OFF */
    g_mock_sensors.rec_stat = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u);
    CHECK(g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_ELEC);

    /* Row 7 (All Controls: Off) cleanly disarms & restores ALL 4 hardware states! */
    hwctrl_set(HWCTRL_ROW_ALL_OFF);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_ALL_OFF]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == 0u && g_hwctrl_host_data.bokeh_en == 0u);
    CHECK(g_hwctrl_host_data.therm_dim_en == 0u && g_hwctrl_host_data.stealth_dim == 0u);
    CHECK(g_hwctrl_host_data.evf_120_en == 0u);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u);
    CHECK(g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_EFCS);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 0u);
    CHECK(g_hwctrl_host_data.evf_hw_locked == 0u);

    /* Verify UXMB v1 toast bus published with UX_SRC_HWCTRL == 31u */
    CHECK(g_toast_bus.magic == UXMB_MAGIC);
    CHECK(g_toast_bus.write_seq > 0u);
    int found_src31 = 0;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_toast_bus.slots[k].seq > 0u && g_toast_bus.slots[k].source_id == UX_SRC_HWCTRL) {
            found_src31 = 1;
        }
    }
    CHECK(found_src31 == 1);
    CHECK(g_sync_label_calls > 0u);
    CHECK(g_toast_calls > 0u);
}

int main(void) {
    test_packets_and_helpers();
    test_front_tally_lamp();
    test_bokeh_hybrid_shutter();
    test_thermal_lcd_dim();
    test_force_120hz_evf();
    test_menu_and_uxmb();

    if (g_fail != 0) {
        fprintf(stderr, "FAILED: %d failed, %d passed\n", g_fail, g_pass);
        return 1;
    }
    printf("ALL %d UNIT ASSERTIONS PASSED (hw_cinema_ctrl_c2_v1, UX_SRC_HWCTRL=%u)\n",
           g_pass, (unsigned)UX_SRC_HWCTRL);
    return 0;
}
