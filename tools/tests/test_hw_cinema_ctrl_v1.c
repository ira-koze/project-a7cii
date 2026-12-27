/*
 * test_hw_cinema_ctrl_v1.c — Exhaustive Host x86_64 & QEMU AArch64 Unit Test Suite
 *                            for Wave 32 Hardware Cinema Control (`hw_cinema_ctrl_c2_v1`)
 *
 * Compiles with `-O2 -Wall -Wextra -Werror` on BOTH x86_64 and AArch64 (`cortex_a53`).
 * Verifies:
 *   1. Exact Ver. 2.01 UIPC 0x90B80904 (slot=2), Cetus 0x90030001 (0x40B1/0x40CE/0x40D4/0x40B8),
 *      and VDF BB 0x92840747 (0x013D slope-off + 0x011A LCD panel brightness) wire layouts
 *   2. Feature 1: Front Physical REC Tally Lamp (Ver. 2.01 enum 3=RECORDING, fused procam+slot1,
 *      Steady + 1 Hz keep-alive, 1 Hz Pulse, Playback 4/5/6 & STOP_PROC=4 & L38 OFF invariants, Pulse Test)
 *   3. Feature 2: Auto Bokeh-Safe Hybrid Shutter (dual-PID 0x40B1 + 0x40CE, <=1/800 EFCS <-> >=1/1000 Elec,
 *      deadband hysteresis, flash guard, live UXMB switch toasts, exact Auto=0 / Elec=2 baseline restore)
 *   4. Feature 3: Thermal Shield v2 & Stealth LCD Dim (real VDF LCD panel brightness level 1 dim floor,
 *      exact live PRM restore levels 2/6/10/14, 48.0 C / 45.0 C hysteresis, Menu/Playback safe undim,
 *      EVF->LCD wake re-assert, and L38 teardown restore)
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
    u32 last_aux;
    u32 vals[64];
    u32 auxs[64];
} mock_ipc_log_t;

static mock_ipc_log_t g_log_tally;
static mock_ipc_log_t g_log_tally_rear;
static mock_ipc_log_t g_log_shutter;
static mock_ipc_log_t g_log_backlight;
static mock_ipc_log_t g_log_evf;

static u32  g_sync_label_calls = 0u;
static u32  g_sleep_total_ms   = 0u;
static u32  g_toast_calls      = 0u;
static u32  g_last_toast_prio  = 0u;
static char g_last_toast[64];

static void reset_env(void) {
    memset(&g_hwctrl_host_data, 0, sizeof(g_hwctrl_host_data));
    memset(&g_toast_bus,        0, sizeof(g_toast_bus));
    memset(&g_mock_sensors,     0, sizeof(g_mock_sensors));
    memset(&g_log_tally,        0, sizeof(g_log_tally));
    memset(&g_log_tally_rear,   0, sizeof(g_log_tally_rear));
    memset(&g_log_shutter,      0, sizeof(g_log_shutter));
    memset(&g_log_backlight,    0, sizeof(g_log_backlight));
    memset(&g_log_evf,          0, sizeof(g_log_evf));
    g_sync_label_calls = 0u;
    g_sleep_total_ms   = 0u;
    g_toast_calls      = 0u;
    g_last_toast_prio  = 0u;
    g_last_toast[0]    = '\0';

    g_mock_sensors.now_ms            = 1000ULL;
    g_mock_sensors.sysmode           = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.rec_stat          = 0u;
    g_mock_sensors.is_menu_open      = 0u;
    g_mock_sensors.evf_active        = 0u;
    g_mock_sensors.tv_num            = 1u;
    g_mock_sensors.tv_den            = 250u;
    g_mock_sensors.flash_active      = 0u;
    g_mock_sensors.temp_dc           = 350; /* 35.0 C */
    g_mock_sensors.sony_temp_warn    = 0u;
    g_mock_sensors.cur_evf_fr        = HWCTRL_EVF_FR_60HZ;
    g_mock_sensors.orig_shutter      = HWCTRL_SHUTTER_EFCS;
    g_mock_sensors.orig_shutter_anti = HWCTRL_40CE_AUTO;
    g_mock_sensors.user_lcd_level    = HWCTRL_LCD_LEVEL_NORMAL;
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

static void log_ipc2(mock_ipc_log_t *log, u32 val, u32 aux) {
    if (log->count < 64u) {
        log->vals[log->count] = val;
        log->auxs[log->count] = aux;
    }
    log->count++;
    log->last_val = val;
    log->last_aux = aux;
}

static void log_ipc(mock_ipc_log_t *log, u32 val) {
    log_ipc2(log, val, 0u);
}

int hwctrl_host_send_tally(volatile struct hwctrl_data *d, u32 led_on) {
    u8 payload[4], pmic[5];
    hwctrl_pack_afled_uipc(payload, led_on);
    hwctrl_pack_afled_pmic(pmic, led_on);
    /* Verify isolated slot=2 UIPC + direct PMIC 0x902801D4 payload on every emitted call! */
    CHECK(payload[0] == 2u && payload[1] == 0u && payload[3] == 0u);
    CHECK(payload[2] == (led_on ? 3u : 2u));
    CHECK(pmic[0] == 1u && pmic[1] == 0u && pmic[2] == 0u && pmic[3] == 0u);
    CHECK(pmic[4] == (led_on ? 2u : 0u));
    log_ipc(&g_log_tally, led_on ? 1u : 0u);
    d->ipc_tally_calls++;
    d->ipc_pmic_calls++;
    d->tally_hw_on = led_on ? 1u : 0u;
    return 1;
}

int hwctrl_host_send_tally_rear(volatile struct hwctrl_data *d, u32 led_on) {
    u32 msg[16];
    hwctrl_pack_indctr_rear(msg, led_on);
    CHECK(msg[0] == HWCTRL_INDCTR_CMD_SET_STATE && msg[1] == 0u);
    CHECK(msg[2] == HWCTRL_INDCTR_PHYS_REAR_ACC && msg[3] == (led_on ? 1u : 0u));
    for (u32 i = 4u; i < 16u; i++) CHECK(msg[i] == 0u);
    log_ipc(&g_log_tally_rear, led_on ? 1u : 0u);
    d->ipc_rear_calls++;
    d->tally_rear_on = led_on ? 1u : 0u;
    return 1;
}

int hwctrl_host_send_shutter(volatile struct hwctrl_data *d, u32 val_40b1, u32 val_40ce) {
    u8 p1[12], p2[12];
    u8 v1 = (val_40b1 != 0u) ? (u8)HWCTRL_SHUTTER_ELEC : (u8)HWCTRL_SHUTTER_EFCS;
    u8 v2 = (val_40ce <= HWCTRL_40CE_ELEC) ? (u8)val_40ce : (u8)hwctrl_shutter_to_40ce(v1);
    hwctrl_pack_cetus_u8(p1, HWCTRL_PID_SILENT_SHUTTER, v1);
    hwctrl_pack_cetus_u8(p2, HWCTRL_PID_SHUTTER_TYPE,   v2);
    CHECK(p1[0] == 0x05u && p1[2] == 0xB1u && p1[3] == 0x40u && p1[8] == v1);
    CHECK(p2[0] == 0x05u && p2[2] == 0xCEu && p2[3] == 0x40u && p2[8] == v2);
    log_ipc2(&g_log_shutter, (u32)v1, (u32)v2);
    d->ipc_40ce_calls++;
    d->bokeh_hw_type = (u32)v1;
    d->bokeh_hw_40ce = (u32)v2;
    return 1;
}

int hwctrl_host_send_backlight(volatile struct hwctrl_data *d, u32 level) {
    u8 slope[10], bright[14];
    hwctrl_pack_vdf_slope_off(slope);
    hwctrl_pack_vdf_lcd_brightness(bright, level);
    /* Verify exact Ver. 2.01 VDF 0x013D slope-off + 0x011A LCD panel brightness bytes! */
    CHECK(slope[0] == 0x0Du && slope[1] == 0x20u && slope[2] == 0x3Du && slope[3] == 0x01u);
    CHECK(slope[4] == 0x0Au && slope[5] == 0x00u && slope[6] == 0x01u && slope[7] == 0x80u);
    CHECK(slope[8] == 0x00u && slope[9] == 0x01u);
    CHECK(bright[0] == 0x0Du && bright[1] == 0x20u && bright[2] == 0x1Au && bright[3] == 0x01u);
    CHECK(bright[4] == 0x0Eu && bright[5] == 0x00u && bright[6] == 0x01u && bright[7] == 0x80u);
    CHECK(bright[8] == 0x01u && bright[9] == 0x0Eu && bright[10] == 0x00u && bright[11] == 0x0Eu);
    CHECK(bright[12] >= HWCTRL_LCD_LEVEL_DIM && bright[12] <= HWCTRL_LCD_LEVEL_MAX && bright[13] == 0x00u);
    u32 lvl = (u32)bright[12];
    log_ipc(&g_log_backlight, lvl);
    d->ipc_404d_calls++;
    d->last_lcd_level = lvl;
    d->lcd_hw_dimmed  = (lvl <= HWCTRL_LCD_LEVEL_DIM) ? 1u : 0u;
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
    (void)accent; (void)dur_ms;
    g_toast_calls++;
    g_last_toast_prio = prio;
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
    g_hwctrl_host_data.label_id       = 0x01000001u;
    g_hwctrl_host_data.id_tally_off   = 0x01000002u;
    g_hwctrl_host_data.id_tally_both  = 0x01000010u;
    g_hwctrl_host_data.id_tally_pulse = 0x01000011u;
    g_hwctrl_host_data.id_tally_rear  = 0x01000012u;
    g_hwctrl_host_data.id_tally_front = 0x01000013u;
    g_hwctrl_host_data.id_bokeh_off   = 0x01000003u;
    g_hwctrl_host_data.id_bokeh_on    = 0x01000014u;
    g_hwctrl_host_data.id_therm_off   = 0x01000004u;
    g_hwctrl_host_data.id_therm_on    = 0x01000015u;
    g_hwctrl_host_data.id_stealth_off = 0x01000005u;
    g_hwctrl_host_data.id_stealth_on  = 0x01000016u;
    g_hwctrl_host_data.id_evf_off     = 0x01000006u;
    g_hwctrl_host_data.id_evf_on      = 0x01000017u;
    return 1u;
}

/* =========================================================================
 * Test 1: Wire Packet Encoding, VDF LCD PRM Resolution, Rec Fusion & ScreenManager
 * ========================================================================= */
static void test_packets_and_helpers(void) {
    u8 af[4], pm[5];
    u32 rear[16];
    hwctrl_pack_afled_uipc(af, 1u);
    CHECK(af[0] == 2u && af[1] == 0u && af[2] == 3u && af[3] == 0u);
    hwctrl_pack_afled_uipc(af, 0u);
    CHECK(af[0] == 2u && af[1] == 0u && af[2] == 2u && af[3] == 0u);
    hwctrl_pack_afled_pmic(pm, 1u);
    CHECK(pm[0] == 1u && pm[1] == 0u && pm[2] == 0u && pm[3] == 0u && pm[4] == 2u);
    hwctrl_pack_afled_pmic(pm, 0u);
    CHECK(pm[0] == 1u && pm[4] == 0u);
    hwctrl_pack_indctr_rear(rear, 1u);
    CHECK(rear[0] == 2u && rear[1] == 0u && rear[2] == 2u && rear[3] == 1u);
    hwctrl_pack_indctr_rear(rear, 0u);
    CHECK(rear[0] == 2u && rear[2] == 2u && rear[3] == 0u);

    u8 pkt[12];
    hwctrl_pack_cetus_u8(pkt, 0x40B1u, 1u);
    CHECK(pkt[0] == 5u && pkt[1] == 0u && pkt[2] == 0xB1u && pkt[3] == 0x40u && pkt[8] == 1u);
    hwctrl_pack_cetus_u8(pkt, 0x40CEu, 2u);
    CHECK(pkt[0] == 5u && pkt[1] == 0u && pkt[2] == 0xCEu && pkt[3] == 0x40u);
    CHECK(pkt[4] == 0u && pkt[5] == 0u && pkt[6] == 0u && pkt[7] == 0u);
    CHECK(pkt[8] == 2u && pkt[9] == 0u && pkt[10] == 0u && pkt[11] == 0u);
    hwctrl_pack_cetus_u8(pkt, 0x40D4u, 1u);
    CHECK(pkt[0] == 5u && pkt[2] == 0xD4u && pkt[3] == 0x40u && pkt[8] == 1u);
    hwctrl_pack_cetus_u8(pkt, 0x40B8u, 1u);
    CHECK(pkt[0] == 5u && pkt[2] == 0xB8u && pkt[3] == 0x40u && pkt[8] == 1u);

    /* Exact Ver. 2.01 VDF 0x013D slope-off & 0x011A panel brightness wire packets */
    u8 slope[10];
    static const u8 exp_slope[10] = { 0x0Du, 0x20u, 0x3Du, 0x01u, 0x0Au, 0x00u, 0x01u, 0x80u, 0x00u, 0x01u };
    hwctrl_pack_vdf_slope_off(slope);
    CHECK(memcmp(slope, exp_slope, 10u) == 0);

    u8 br[14];
    static const u8 exp_br1[14] = { 0x0Du, 0x20u, 0x1Au, 0x01u, 0x0Eu, 0x00u, 0x01u, 0x80u, 0x01u, 0x0Eu, 0x00u, 0x0Eu, 0x01u, 0x00u };
    hwctrl_pack_vdf_lcd_brightness(br, HWCTRL_LCD_LEVEL_DIM);
    CHECK(memcmp(br, exp_br1, 14u) == 0);
    /* Clamp safety: 0 -> 1 (never blanks panel!), 99 -> 14 */
    hwctrl_pack_vdf_lcd_brightness(br, 0u);
    CHECK(br[12] == HWCTRL_LCD_LEVEL_DIM);
    hwctrl_pack_vdf_lcd_brightness(br, 99u);
    CHECK(br[12] == HWCTRL_LCD_LEVEL_MAX);

    /* Exact Ver. 2.01 live LCD PRM level mapper (matches appFw.so:0x034E8280) */
    CHECK(hwctrl_resolve_user_lcd_level(1u, 0u, 0u, 0u) == 2u);  /* Manual -2 */
    CHECK(hwctrl_resolve_user_lcd_level(1u, 1u, 0u, 0u) == 4u);  /* Manual -1 */
    CHECK(hwctrl_resolve_user_lcd_level(1u, 2u, 0u, 0u) == 6u);  /* Manual  0 */
    CHECK(hwctrl_resolve_user_lcd_level(1u, 3u, 0u, 0u) == 8u);  /* Manual +1 */
    CHECK(hwctrl_resolve_user_lcd_level(1u, 4u, 0u, 0u) == 10u); /* Manual +2 */
    CHECK(hwctrl_resolve_user_lcd_level(0u, 0u, 0u, 0u) == 6u);  /* Auto Normal */
    CHECK(hwctrl_resolve_user_lcd_level(0u, 0u, 1u, 0u) == 10u); /* Auto Bright */
    CHECK(hwctrl_resolve_user_lcd_level(2u, 0u, 0u, 0u) == 14u); /* Sunny Weather */
    CHECK(hwctrl_resolve_user_lcd_level(1u, 0u, 0u, 1u) == 10u); /* Force High override */
    CHECK(hwctrl_resolve_user_lcd_level(9u, 9u, 0u, 0u) == 6u);  /* Unknown fallback */

    /* Ver. 2.01 recording active classifier (appFw.so:0x0588B7F8):
     * 0=STANDBY, 1=START_PROC, 2=START_DELAY, 3=RECORDING, 4=STOP_PROC */
    CHECK(hwctrl_is_rec_active(0u) == 0u);
    CHECK(hwctrl_is_rec_active(1u) == 1u);
    CHECK(hwctrl_is_rec_active(2u) == 1u);
    CHECK(hwctrl_is_rec_active(3u) == 1u); /* RECORDING! */
    CHECK(hwctrl_is_rec_active(4u) == 0u); /* STOP_PROCESSING! */
    CHECK(hwctrl_is_rec_active(5u) == 0u);

    /* Master (0x07E54C20) + Procam (0x07E54C38) + Slot1 (0x07E54C60) 3-way REC status fusion */
    CHECK(hwctrl_fuse_rec_status(0u, 0u) == 0u);
    CHECK(hwctrl_fuse_rec_status(1u, 0u) == 1u);
    CHECK(hwctrl_fuse_rec_status(0u, 2u) == 2u);
    CHECK(hwctrl_fuse_rec_status(3u, 0u) == 3u);
    CHECK(hwctrl_fuse_rec_status(0u, 3u) == 3u);
    CHECK(hwctrl_fuse_rec_status(4u, 3u) == 3u);
    CHECK(hwctrl_fuse_rec_status(4u, 0u) == 4u);
    CHECK(hwctrl_fuse_rec_status(4u, 4u) == 4u);
    CHECK(hwctrl_fuse_rec_status3(0u, 0u, 0u) == 0u);
    CHECK(hwctrl_fuse_rec_status3(2u, 0u, 0u) == 2u);
    CHECK(hwctrl_fuse_rec_status3(3u, 0u, 0u) == 3u);
    CHECK(hwctrl_fuse_rec_status3(1u, 0u, 0u) == 1u);
    CHECK(hwctrl_fuse_rec_status3(4u, 0u, 0u) == 4u);
    CHECK(hwctrl_fuse_rec_status3(4u, 3u, 0u) == 3u);

    /* Ver. 2.01 1-based PRM Shutter enum decoders (0x07E6F200 & 0x07E6F220) */
    CHECK(hwctrl_decode_prm_silent(0u) == HWCTRL_SHUTTER_EFCS);
    CHECK(hwctrl_decode_prm_silent(1u) == HWCTRL_SHUTTER_EFCS);
    CHECK(hwctrl_decode_prm_silent(2u) == HWCTRL_SHUTTER_ELEC);
    CHECK(hwctrl_decode_prm_shutter_type(0u) == HWCTRL_40CE_AUTO);
    CHECK(hwctrl_decode_prm_shutter_type(1u) == HWCTRL_40CE_AUTO);
    CHECK(hwctrl_decode_prm_shutter_type(2u) == HWCTRL_40CE_MECH);
    CHECK(hwctrl_decode_prm_shutter_type(3u) == HWCTRL_40CE_ELEC);

    /* Shooting mode classifier (excludes Boot=0/1 and Playback=4/5/6) */
    CHECK(hwctrl_is_shoot_mode(0u) == 0u);
    CHECK(hwctrl_is_shoot_mode(2u) == 1u);
    CHECK(hwctrl_is_shoot_mode(3u) == 1u);
    CHECK(hwctrl_is_shoot_mode(4u) == 0u);
    CHECK(hwctrl_is_shoot_mode(5u) == 0u);
    CHECK(hwctrl_is_shoot_mode(6u) == 0u);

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
    CHECK(hwctrl_fuse_temp_dc(HWCTRL_TEMP_INVALID_DC, 104, 0) == HWCTRL_TEMP_INVALID_DC);
    CHECK(hwctrl_decode_sony_temp_warn_201(0u, 0u) == 0u);
    CHECK(hwctrl_decode_sony_temp_warn_201(1u, 1u) == 0u);
    CHECK(hwctrl_decode_sony_temp_warn_201(2u, 1u) == 1u);
    CHECK(hwctrl_decode_sony_temp_warn_201(1u, 4u) == 3u);

    /* ScreenManager z-order resolver & Focus Magnifier / EVF SID classifiers */
    u64 view9[9] = { 0 };
    u64 ctrl3[3] = { 0 };
    u32 sid3[3]  = { 0u, 0x31Au, 0x4B7u };
    ctrl3[0] = 0x100000ULL;
    CHECK(hwctrl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u);
    CHECK(hwctrl_is_liveview_sid(0u) == 1u);
    CHECK(hwctrl_is_liveview_sid(15u) == 1u && hwctrl_is_liveview_sid(20u) == 1u);
    CHECK(hwctrl_is_evf_sid(0u) == 0u && hwctrl_is_evf_sid(1u) == 1u && hwctrl_is_evf_sid(226u) == 1u);
    ctrl3[1] = 0x200000ULL;
    CHECK(hwctrl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31Au);
    CHECK(hwctrl_is_liveview_sid(0x31Au) == 0u);
    ctrl3[2] = 0x300000ULL;
    CHECK(hwctrl_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x4B7u);
}

/* =========================================================================
 * Test 2: Feature 1 — Real Physical Front REC Tally Lamp (Ver. 2.01 3=RECORDING)
 * ========================================================================= */
static void test_front_tally_lamp(void) {
    reset_env();
    g_mock_sensors.sysmode  = HWCTRL_SYSMODE_MOVIE;
    g_mock_sensors.rec_stat = 3u; /* RECORDING, but Tally is OFF by default */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 0u && g_hwctrl_host_data.tally_hw_on == 0u);

    /* Enable Front+Rear Steady mode via Row 0 commit while idle (rec_stat == 0) */
    g_mock_sensors.rec_stat = 0u;
    hwctrl_set(HWCTRL_ROW_TALLY);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_BOTH_STEADY);
    CHECK(g_log_tally.count == 0u && g_log_tally_rear.count == 0u); /* Must stay OFF when idle! */

    /* Real Ver. 2.01 REC transition: 0 (STANDBY) -> 1 (START_PROC) -> 3 (RECORDING)!
     * Must turn BOTH Front AND Rear Access LEDs ON at 1 and STAY ON through 3! */
    g_mock_sensors.now_ms   = 2000ULL;
    g_mock_sensors.rec_stat = 1u; /* START_PROCESSING */
    CHECK(hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC) == 1);
    CHECK(g_log_tally.count == 1u && g_log_tally.last_val == 1u && g_hwctrl_host_data.tally_hw_on == 1u);
    CHECK(g_log_tally_rear.count == 1u && g_log_tally_rear.last_val == 1u && g_hwctrl_host_data.tally_rear_on == 1u);

    g_mock_sensors.rec_stat = 3u; /* RECORDING! */
    for (int i = 0; i < 3; i++) { /* t = 2050..2150 ms (< 200 ms keep-alive window) */
        g_mock_sensors.now_ms += 50ULL;
        CHECK(hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC) == 1);
        CHECK(g_hwctrl_host_data.tally_hw_on == 1u && g_hwctrl_host_data.tally_rear_on == 1u);
    }
    CHECK(g_log_tally.count == 1u && g_log_tally_rear.count == 1u); /* Zero redundant calls within <200 ms! */

    /* At t = 2200 ms (dt == 200 ms), 5 Hz Steady self-heal refreshes BOTH Front & Rear ON! */
    g_mock_sensors.now_ms = 2200ULL;
    CHECK(hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC) == 1);
    CHECK(g_log_tally.count == 2u && g_log_tally.last_val == 1u);
    CHECK(g_log_tally_rear.count == 2u && g_log_tally_rear.last_val == 1u);

    /* Playback safety invariant (sysmode 4/5/6): MUST turn BOTH LEDs OFF immediately! */
    g_mock_sensors.sysmode = 5u; /* PLAY_MOVIE_STREAM */
    g_mock_sensors.now_ms = 2550ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 3u && g_log_tally.last_val == 0u && g_hwctrl_host_data.tally_hw_on == 0u);
    CHECK(g_log_tally_rear.count == 3u && g_log_tally_rear.last_val == 0u && g_hwctrl_host_data.tally_rear_on == 0u);

    /* Back to Movie REC (3) -> turns BOTH ON again, then STOP_PROC (4) -> turns BOTH OFF immediately! */
    g_mock_sensors.sysmode  = HWCTRL_SYSMODE_MOVIE;
    g_mock_sensors.rec_stat = 3u;
    g_mock_sensors.now_ms   = 2600ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 4u && g_log_tally.last_val == 1u);
    CHECK(g_log_tally_rear.count == 4u && g_log_tally_rear.last_val == 1u);
    g_mock_sensors.rec_stat = 4u; /* STOP_PROCESSING */
    g_mock_sensors.now_ms   = 2650ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 5u && g_log_tally.last_val == 0u && g_hwctrl_host_data.tally_hw_on == 0u);
    CHECK(g_log_tally_rear.count == 5u && g_log_tally_rear.last_val == 0u && g_hwctrl_host_data.tally_rear_on == 0u);

    /* Cycle Row 0 -> 1 Hz Pulse mode (500 ms ON / 500 ms OFF while rec_stat == 3 RECORDING!) */
    g_mock_sensors.rec_stat = 0u;
    hwctrl_set(HWCTRL_ROW_TALLY);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_BOTH_PULSE);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u && g_hwctrl_host_data.tally_rear_on == 0u);

    g_mock_sensors.now_ms   = 5000ULL;
    g_mock_sensors.rec_stat = 1u; /* START_PROC -> t=0: ON */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 6u && g_log_tally.last_val == 1u);
    CHECK(g_log_tally_rear.count == 6u && g_log_tally_rear.last_val == 1u);
    g_mock_sensors.now_ms   = 5150ULL;
    g_mock_sensors.rec_stat = 3u; /* RECORDING -> t=150: stays ON! */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 6u && g_hwctrl_host_data.tally_hw_on == 1u && g_hwctrl_host_data.tally_rear_on == 1u);
    g_mock_sensors.now_ms   = 5500ULL; /* t=500: OFF */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 7u && g_log_tally.last_val == 0u && g_log_tally_rear.last_val == 0u);
    g_mock_sensors.now_ms   = 6000ULL; /* t=1000: ON */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 8u && g_log_tally.last_val == 1u && g_log_tally_rear.last_val == 1u);
    g_mock_sensors.now_ms   = 6500ULL; /* t=1500: OFF */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 9u && g_log_tally.last_val == 0u && g_log_tally_rear.last_val == 0u);
    g_mock_sensors.now_ms   = 7000ULL; /* t=2000: ON */
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_tally.count == 10u && g_log_tally.last_val == 1u && g_log_tally_rear.last_val == 1u);

    /* Cycle Row 0 -> Rear Only: Front turns OFF immediately, Rear stays ON! */
    hwctrl_set(HWCTRL_ROW_TALLY);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_REAR_STEADY);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u && g_hwctrl_host_data.tally_rear_on == 1u);

    /* Cycle Row 0 -> Front Only: Rear turns OFF immediately, Front turns ON! */
    hwctrl_set(HWCTRL_ROW_TALLY);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_FRONT_STEADY);
    CHECK(g_hwctrl_host_data.tally_hw_on == 1u && g_hwctrl_host_data.tally_rear_on == 0u);

    /* Stop recording -> Front turns OFF immediately! */
    g_mock_sensors.rec_stat = 4u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u && g_hwctrl_host_data.tally_rear_on == 0u);

    /* Safe 1-shot 300 ms Dual Tally Pulse Test while idle -> sends BOTH ON, sleeps 300 ms, BOTH OFF! */
    g_mock_sensors.rec_stat = 0u;
    u32 before_f = g_log_tally.count;
    u32 before_r = g_log_tally_rear.count;
    g_sleep_total_ms = 0u;
    hwctrl_set(HWCTRL_ROW_TALLY_TEST);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_TALLY_TEST]) == 1u);
    CHECK(g_log_tally.count == before_f + 2u && g_log_tally_rear.count == before_r + 2u);
    CHECK(g_log_tally.vals[before_f] == 1u && g_log_tally.vals[before_f + 1u] == 0u);
    CHECK(g_log_tally_rear.vals[before_r] == 1u && g_log_tally_rear.vals[before_r + 1u] == 0u);
    CHECK(g_sleep_total_ms == HWCTRL_TALLY_TEST_MS);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u && g_hwctrl_host_data.tally_rear_on == 0u);
    CHECK(g_hwctrl_host_data.tally_test_runs == 1u);
    CHECK(strcmp(g_last_toast, "TALLY TEST \xC2\xB7 FRONT+REAR OK") == 0);

    /* L38 Teardown Safety Invariant: while actively recording (3) BOTH ON, teardown forces BOTH OFF! */
    g_hwctrl_host_data.tally_mode = HWCTRL_TALLY_BOTH_STEADY;
    g_mock_sensors.rec_stat = 3u;
    g_mock_sensors.now_ms   = 8000ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_hwctrl_host_data.tally_hw_on == 1u && g_hwctrl_host_data.tally_rear_on == 1u);
    hwctrl_teardown_sync();
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u && g_log_tally.last_val == 0u);
    CHECK(g_hwctrl_host_data.tally_rear_on == 0u && g_log_tally_rear.last_val == 0u);
    CHECK(g_hwctrl_host_data.teardown_done == 1u);
}

/* =========================================================================
 * Test 3: Feature 2 — Auto Bokeh-Safe Hybrid Shutter (Dual-PID 0x40B1 + 0x40CE)
 * ========================================================================= */
static void test_bokeh_hybrid_shutter(void) {
    reset_env();
    g_mock_sensors.sysmode           = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.rec_stat          = 0u;
    g_mock_sensors.flash_active      = 0u;
    g_mock_sensors.orig_shutter      = HWCTRL_SHUTTER_EFCS; /* 0x40B1 = 0 */
    g_mock_sensors.orig_shutter_anti = HWCTRL_40CE_AUTO;    /* 0x40CE = 0 (Stock Sony Auto!) */
    g_mock_sensors.tv_num            = 1u;
    g_mock_sensors.tv_den            = 500u; /* 1/500 s -> EFCS */

    /* Enable Bokeh Hybrid Shutter while Menu is OPEN: MUST defer switch & live toast until Menu exits! */
    g_mock_sensors.is_menu_open = 1u;
    hwctrl_set(HWCTRL_ROW_BOKEH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_BOKEH]) == 1u);
    CHECK(g_hwctrl_host_data.bokeh_en == 1u);
    CHECK(g_log_shutter.count == 0u);
    CHECK(g_hwctrl_host_data.fsm.bokeh_announced == 0u);

    /* Exit Menu to LiveView -> emits initial EFCS confirmation toast at UX_PRIO_ACTION! */
    g_mock_sensors.is_menu_open = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 0u); /* Already EFCS -> 0 redundant IPC! */
    CHECK(g_hwctrl_host_data.fsm.bokeh_announced == 1u);
    CHECK(strcmp(g_last_toast, "BOKEH \xC2\xB7 EFCS (<=1/800)") == 0 && g_last_toast_prio == UX_PRIO_ACTION);

    /* 1/800 s & deadband 1/900 s approaching from EFCS -> stays EFCS (zero chatter!) */
    g_mock_sensors.tv_den = 800u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    g_mock_sensors.tv_den = 900u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 0u && g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_EFCS);

    /* Cross >= 1/1000 s -> sends (0x40B1=1, 0x40CE=2) + UX_PRIO_ACTION E-SHUTTER toast! */
    g_mock_sensors.tv_den = 1000u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 1u);
    CHECK(g_log_shutter.last_val == HWCTRL_SHUTTER_ELEC && g_log_shutter.last_aux == HWCTRL_40CE_ELEC);
    CHECK(g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_ELEC && g_hwctrl_host_data.bokeh_hw_40ce == HWCTRL_40CE_ELEC);
    CHECK(strcmp(g_last_toast, "BOKEH \xC2\xB7 E-SHUTTER (>=1/1000)") == 0 && g_last_toast_prio == UX_PRIO_ACTION);

    /* Fast speeds 1/1600, 1/4000, 1/8000 & deadband 1/900 -> holds Elec with 0 extra IPCs */
    u32 fast_dens[4] = { 1600u, 4000u, 8000u, 900u };
    for (int i = 0; i < 4; i++) {
        g_mock_sensors.tv_den = fast_dens[i];
        (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    }
    CHECK(g_log_shutter.count == 1u && g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_ELEC);

    /* Drop to <= 1/800 s -> sends (0x40B1=0, 0x40CE=1) + live EFCS toast! */
    g_mock_sensors.tv_den = 800u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 2u);
    CHECK(g_log_shutter.last_val == HWCTRL_SHUTTER_EFCS && g_log_shutter.last_aux == HWCTRL_40CE_MECH);
    CHECK(strcmp(g_last_toast, "BOKEH \xC2\xB7 EFCS (<=1/800)") == 0 && g_last_toast_prio == UX_PRIO_ACTION);

    /* Slow multi-second exposure 13/10 (1.3 s) -> stays EFCS */
    g_mock_sensors.tv_num = 13u; g_mock_sensors.tv_den = 10u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 2u);

    /* Flash safety guard: at 1/4000 s (Elec), enabling flash forces (0, 1 EFCS) immediately! */
    g_mock_sensors.tv_num = 1u; g_mock_sensors.tv_den = 4000u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 3u && g_log_shutter.last_val == 1u && g_log_shutter.last_aux == 2u);
    g_mock_sensors.flash_active = 1u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 4u && g_log_shutter.last_val == 0u && g_log_shutter.last_aux == 1u);
    CHECK(strcmp(g_last_toast, "BOKEH \xC2\xB7 EFCS (<=1/800)") == 0);
    g_mock_sensors.flash_active = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 5u && g_log_shutter.last_val == 1u && g_log_shutter.last_aux == 2u);
    CHECK(strcmp(g_last_toast, "BOKEH \xC2\xB7 E-SHUTTER (>=1/1000)") == 0);

    /* Movie mode reminder: switching to Movie emits "BOKEH · SWITCH TO STILLS" once! */
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_MOVIE;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(strcmp(g_last_toast, "BOKEH \xC2\xB7 SWITCH TO STILLS") == 0);
    CHECK(g_log_shutter.count == 6u && g_log_shutter.last_val == 0u && g_log_shutter.last_aux == HWCTRL_40CE_AUTO);
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_STILLS;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 7u && g_log_shutter.last_val == 1u && g_log_shutter.last_aux == HWCTRL_40CE_ELEC);

    /* Recording guard (rec_stat=3 RECORDING): restores exact user baseline (0, 0 Auto)! */
    g_mock_sensors.rec_stat = 3u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 8u && g_log_shutter.last_val == 0u && g_log_shutter.last_aux == HWCTRL_40CE_AUTO);
    g_mock_sensors.rec_stat = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_shutter.count == 9u && g_log_shutter.last_val == 1u && g_log_shutter.last_aux == HWCTRL_40CE_ELEC);

    /* Disabling Bokeh Hybrid restores exact user baseline (0x40B1=0, 0x40CE=0 Auto)! */
    hwctrl_set(HWCTRL_ROW_BOKEH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_BOKEH]) == 1u);
    CHECK(g_hwctrl_host_data.bokeh_en == 0u);
    CHECK(g_log_shutter.count == 10u && g_log_shutter.last_val == 0u && g_log_shutter.last_aux == HWCTRL_40CE_AUTO);

    /* Verify restoration when user's original shutter type was Pure Electronic (Silent=1, 40CE=2)! */
    reset_env();
    g_mock_sensors.sysmode           = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.orig_shutter      = HWCTRL_SHUTTER_ELEC;
    g_mock_sensors.orig_shutter_anti = HWCTRL_40CE_ELEC;
    g_mock_sensors.tv_num            = 1u;
    g_mock_sensors.tv_den            = 250u; /* slow -> forces (0, 1 EFCS) */
    hwctrl_set(HWCTRL_ROW_BOKEH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_BOKEH]) == 1u);
    CHECK(g_log_shutter.count == 1u && g_log_shutter.last_val == 0u && g_log_shutter.last_aux == HWCTRL_40CE_MECH);
    hwctrl_teardown_sync();
    CHECK(g_log_shutter.count == 2u && g_log_shutter.last_val == 1u && g_log_shutter.last_aux == HWCTRL_40CE_ELEC);

    /* Verify restoration when Shutter Type=Electronic (40CE=2) while Silent Mode=Off (40B1=0)! */
    reset_env();
    g_mock_sensors.sysmode           = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.orig_shutter      = HWCTRL_SHUTTER_EFCS;
    g_mock_sensors.orig_shutter_anti = HWCTRL_40CE_ELEC;
    g_mock_sensors.tv_num            = 1u;
    g_mock_sensors.tv_den            = 250u;
    hwctrl_set(HWCTRL_ROW_BOKEH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_BOKEH]) == 1u);
    CHECK(g_log_shutter.count == 1u && g_log_shutter.last_val == 0u && g_log_shutter.last_aux == HWCTRL_40CE_MECH);
    hwctrl_teardown_sync();
    CHECK(g_log_shutter.count == 2u && g_log_shutter.last_val == 0u && g_log_shutter.last_aux == HWCTRL_40CE_ELEC);
}

/* =========================================================================
 * Test 4: Feature 3 — Real Volatile VDF LCD Panel Brightness Dim (0x013D + 0x011A)
 * ========================================================================= */
static void test_thermal_lcd_dim(void) {
    reset_env();
    g_mock_sensors.sysmode        = HWCTRL_SYSMODE_MOVIE;
    g_mock_sensors.temp_dc        = 479; /* 47.9 C (just below 48.0 C) */
    g_mock_sensors.user_lcd_level = HWCTRL_LCD_LEVEL_BRIGHT; /* User set Manual +2 (level 10) */

    /* Enable Thermal Auto 48C Dim via Row 2 */
    hwctrl_set(HWCTRL_ROW_THERMAL);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_THERMAL]) == 1u);
    CHECK(g_hwctrl_host_data.therm_dim_en == 1u);
    CHECK(g_log_backlight.count == 0u && g_hwctrl_host_data.lcd_hw_dimmed == 0u);

    /* Hit 48.0 C -> engages VDF LCD dim floor (level 1) + toast! */
    g_mock_sensors.temp_dc = 480;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 1u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 1u && g_hwctrl_host_data.last_lcd_level == HWCTRL_LCD_LEVEL_DIM);
    CHECK(strstr(g_last_toast, "48C") != NULL);

    /* Deadband 47.0 C -> 45.1 C: stays dimmed at level 1, zero chatter! */
    g_mock_sensors.temp_dc = 451;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 1u && g_hwctrl_host_data.lcd_hw_dimmed == 1u);

    /* Menu-safe auto-undim: opening Menu restores exact user level 10, closing re-dims to level 1! */
    g_mock_sensors.is_menu_open = 1u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 2u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_BRIGHT);
    g_mock_sensors.is_menu_open = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 3u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);

    /* Playback-safe undim (sysmode 5 PLAY_MOVIE_STREAM): restores exact user level 10! */
    g_mock_sensors.sysmode = 5u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 4u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_BRIGHT);
    g_mock_sensors.sysmode = HWCTRL_SYSMODE_MOVIE;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 5u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);

    /* EVF -> LCD eye-sensor transition re-asserts dim floor (level 1) cleanly! */
    g_mock_sensors.evf_active = 1u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 5u);
    g_mock_sensors.evf_active = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 6u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);

    /* Cool down to 45.0 C -> clears thermal latch & restores exact user level 10 + toast! */
    g_mock_sensors.temp_dc = 450;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 7u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_BRIGHT);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 0u && g_hwctrl_host_data.last_lcd_level == HWCTRL_LCD_LEVEL_BRIGHT);
    CHECK(strstr(g_last_toast, "45C") != NULL);

    /* Manual Stealth Dim LCD (Row 3) with Sunny Weather (level 14):
     *   - Toggling ON inside Menu waits for Menu exit
     *   - On Menu exit: dims immediately + emits STEALTH LCD toast
     *   - At +300 ms: post-menu settle re-assert beats Sony Menu-close brightness restore!
     *   - At +1800 ms (dt=1500 ms): keep-alive re-assert beats Sony Auto-Brightness!
     *   - L38 teardown restores exact Sunny Weather (level 14)! */
    g_mock_sensors.temp_dc        = 340;
    g_mock_sensors.user_lcd_level = HWCTRL_LCD_LEVEL_SUNNY;
    g_mock_sensors.is_menu_open   = 1u;
    g_mock_sensors.now_ms         = 10000ULL;
    hwctrl_set(HWCTRL_ROW_STEALTH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_STEALTH]) == 1u);
    CHECK(g_hwctrl_host_data.stealth_dim == 1u && g_log_backlight.count == 7u);
    CHECK(strcmp(g_last_toast, "STEALTH LCD ARMED \xC2\xB7 DIMS ON EXIT") == 0);
    g_mock_sensors.is_menu_open   = 0u;
    g_mock_sensors.now_ms         = 10050ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 8u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);
    CHECK(strcmp(g_last_toast, "STEALTH LCD \xC2\xB7 DIMMED") == 0);
    /* +300 ms post-menu settle re-assert */
    g_mock_sensors.now_ms         = 10350ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 9u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);
    /* +1500 ms keep-alive re-assert */
    g_mock_sensors.now_ms         = 11850ULL;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_log_backlight.count == 10u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);
    hwctrl_teardown_sync();
    CHECK(g_log_backlight.count == 11u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_SUNNY);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 0u);

    /* Verify Manual -2 (level 2) still visibly dims to level 1 and restores exact level 2! */
    reset_env();
    g_mock_sensors.sysmode        = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.user_lcd_level = HWCTRL_LCD_LEVEL_MIN_USER; /* Manual -2 = 2 */
    hwctrl_set(HWCTRL_ROW_STEALTH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_STEALTH]) == 1u);
    CHECK(g_log_backlight.count == 1u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_DIM);
    hwctrl_set(HWCTRL_ROW_STEALTH);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_STEALTH]) == 1u);
    CHECK(g_log_backlight.count == 2u && g_log_backlight.last_val == HWCTRL_LCD_LEVEL_MIN_USER);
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
    g_mock_sensors.sysmode        = HWCTRL_SYSMODE_STILLS;
    g_mock_sensors.rec_stat       = 3u; /* RECORDING */
    g_mock_sensors.temp_dc        = 495;
    g_mock_sensors.tv_num         = 1u;
    g_mock_sensors.tv_den         = 2000u;
    g_mock_sensors.user_lcd_level = HWCTRL_LCD_LEVEL_NORMAL;

    hwctrl_set(HWCTRL_ROW_PRESET_ALL);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_PRESET_ALL]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == HWCTRL_TALLY_STEADY);
    CHECK(g_hwctrl_host_data.bokeh_en == 1u);
    CHECK(g_hwctrl_host_data.therm_dim_en == 1u);
    CHECK(g_hwctrl_host_data.evf_120_en == 1u);
    CHECK(g_hwctrl_host_data.tally_hw_on == 1u);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 1u && g_hwctrl_host_data.last_lcd_level == HWCTRL_LCD_LEVEL_DIM);
    CHECK(g_hwctrl_host_data.evf_hw_locked == 1u);

    /* Stop REC -> Bokeh engages Pure e-Shutter (40B1=1, 40CE=2) & Tally turns OFF */
    g_mock_sensors.rec_stat = 0u;
    (void)hwctrl_worker_tick(&g_hwctrl_host_data, HWCTRL_TEMP_INVALID_DC);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u);
    CHECK(g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_ELEC && g_hwctrl_host_data.bokeh_hw_40ce == HWCTRL_40CE_ELEC);

    /* Row 7 (All Controls: Off) cleanly disarms & restores ALL 4 hardware states! */
    hwctrl_set(HWCTRL_ROW_ALL_OFF);
    CHECK(hwctrl_commit(HWCTRL_ALIASES[HWCTRL_ROW_ALL_OFF]) == 1u);
    CHECK(g_hwctrl_host_data.tally_mode == 0u && g_hwctrl_host_data.bokeh_en == 0u);
    CHECK(g_hwctrl_host_data.therm_dim_en == 0u && g_hwctrl_host_data.stealth_dim == 0u);
    CHECK(g_hwctrl_host_data.evf_120_en == 0u);
    CHECK(g_hwctrl_host_data.tally_hw_on == 0u);
    CHECK(g_hwctrl_host_data.bokeh_hw_type == HWCTRL_SHUTTER_EFCS && g_hwctrl_host_data.bokeh_hw_40ce == HWCTRL_40CE_AUTO);
    CHECK(g_hwctrl_host_data.lcd_hw_dimmed == 0u && g_hwctrl_host_data.last_lcd_level == HWCTRL_LCD_LEVEL_NORMAL);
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
