/*
 * test_vintage_lens_v1.c — Host x86_64 & WSL2 QEMU AArch64 Unit Tests
 *                          for Wave 36 Module 2 (`vintage_lens_c2_v1`)
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <string.h>
#include <stdint.h>

struct natv_bus;
static volatile struct natv_bus *g_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_natv_bus_ptr)

#include "vintage_lens_block.c"

/* Host mock state */
struct vlens_data g_vlens_host_data;
static volatile struct ux_toast_bus g_mock_uxmb;
static struct natv_bus g_mock_natv;
static struct vl_roi_scratch g_mock_scratch;

static u32  g_sid        = 4u; /* LCD Live View */
static u32  g_sysmode    = VLENS_SYSMODE_STILLS;
static u32  g_rec_active = 0u;
static u32  g_steady_adj = VLENS_STEADY_AUTO;
static u32  g_steady_fl  = 22u; /* 50mm */
static u32  g_last_adj   = 99u;
static u32  g_last_fl    = 99u;
static u32  g_ibis_calls = 0u;
static u8   g_next_roi[VLENS_ROI_PIXELS];
static char g_cfg_file[512];
static u32  g_cfg_len    = 0u;
static u32  g_toast_cnt  = 0u;
static char g_last_toast[48];

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_uxmb;
}
u32 vlens_host_active_sid(void) { return g_sid; }
u32 vlens_host_sysmode(void)    { return g_sysmode; }
u32 vlens_host_rec_active(void) { return g_rec_active; }
u32 vlens_host_steady_adj(void) { return g_steady_adj; }
u32 vlens_host_steady_fl(void)  { return g_steady_fl; }
int vlens_host_apply_steadyshot(u32 adj, u32 fl) {
    g_last_adj = adj;
    g_last_fl  = fl;
    g_steady_adj = adj;
    g_steady_fl  = fl;
    g_ibis_calls++;
    return 1;
}
u32 vlens_host_read_lenses_cfg(char *out_buf, u32 cap) {
    u32 n = (g_cfg_len < cap) ? g_cfg_len : cap;
    if (n > 0u) memcpy(out_buf, g_cfg_file, n);
    return n;
}
int vlens_host_capture_roi(u8 *roi_out) {
    memcpy(roi_out, g_next_roi, VLENS_ROI_PIXELS);
    return 1;
}
void vlens_host_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)prio; (void)accent; (void)dur_ms;
    g_toast_cnt++;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1u);
    g_last_toast[sizeof(g_last_toast) - 1u] = '\0';
}
void vlens_host_sleep_ms(u32 ms) { (void)ms; }

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, (msg)); } \
} while (0)

static int vl_find_pill(const struct natv_bus *bus, u32 src_id) {
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (bus->pills[i].seq != 0u && bus->pills[i].src_id == src_id) return (int)i;
    }
    return -1;
}

static int vl_is_pure_ascii_pill(const char *s) {
    if (!s || s[0] == '\0') return 0;
    size_t n = strlen(s);
    if (n == 0u || n >= NATV_PILL_TEXT_CAP) return 0;
    for (size_t i = 0u; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c > 0x7Eu) return 0;
    }
    return 1;
}

static void reset_env(void) {
    memset(&g_vlens_host_data, 0, sizeof(g_vlens_host_data));
    memset((void *)&g_mock_uxmb, 0, sizeof(g_mock_uxmb));
    memset(&g_mock_natv, 0, sizeof(g_mock_natv));
    g_natv_bus_ptr = &g_mock_natv;
    memset(&g_mock_scratch, 0, sizeof(g_mock_scratch));
    memset(g_next_roi, 128, sizeof(g_next_roi));
    g_sid = 4u;
    g_sysmode = VLENS_SYSMODE_STILLS;
    g_rec_active = 0u;
    g_steady_adj = VLENS_STEADY_AUTO;
    g_steady_fl  = 22u;
    g_last_adj   = 99u;
    g_last_fl    = 99u;
    g_ibis_calls = 0u;
    g_cfg_len    = 0u;
    g_toast_cnt  = 0u;
    g_last_toast[0] = '\0';
}

static void fill_pattern_roi(u8 *dst, u32 contrast, u32 cell) {
    for (u32 y = 0u; y < VLENS_ROI_H; y++) {
        for (u32 x = 0u; x < VLENS_ROI_W; x++) {
            u32 hi = 128u + contrast;
            u32 lo = 128u - contrast;
            dst[y * VLENS_ROI_W + x] = (u8)((((x / cell) + (y / cell)) & 1u) ? hi : lo);
        }
    }
}

static int g_vl_mock_mmcaa = 0, g_vl_mock_calls = 0, g_vl_mock_bad = 0;
static int vl_mock_gdl(const char *dev) {
    g_vl_mock_calls++;
    if (!vlens_fsys_is_removable_dev(dev)) { g_vl_mock_bad++; return 'A'; }
    if (strcmp(dev, "/dev/mmcaa") == 0) return g_vl_mock_mmcaa;
    return 0;
}

int main(void) {
    /* 1. Exact Ver. 2.01 47-entry SteadyShot focal length enum snapping */
    vl_u16 snapped = 0u;
    CHECK(vlens_mm_to_steady_enum(8u,   &snapped) == 0u  && snapped == 8u,    "8mm -> enum 0");
    CHECK(vlens_mm_to_steady_enum(28u,  &snapped) == 16u && snapped == 28u,   "28mm -> enum 16");
    CHECK(vlens_mm_to_steady_enum(35u,  &snapped) == 19u && snapped == 35u,   "35mm -> enum 19");
    CHECK(vlens_mm_to_steady_enum(40u,  &snapped) == 20u && snapped == 40u,   "40mm -> enum 20");
    CHECK(vlens_mm_to_steady_enum(50u,  &snapped) == 22u && snapped == 50u,   "50mm -> enum 22");
    CHECK(vlens_mm_to_steady_enum(58u,  &snapped) == 24u && snapped == 60u,   "58mm Helios -> nearest 60mm enum 24");
    CHECK(vlens_mm_to_steady_enum(85u,  &snapped) == 28u && snapped == 85u,   "85mm -> enum 28");
    CHECK(vlens_mm_to_steady_enum(135u, &snapped) == 33u && snapped == 135u,  "135mm -> enum 33");
    CHECK(vlens_mm_to_steady_enum(200u, &snapped) == 36u && snapped == 200u,  "200mm -> enum 36");
    CHECK(vlens_mm_to_steady_enum(1000u,&snapped) == 46u && snapped == 1000u, "1000mm -> enum 46");
    CHECK(vlens_mm_to_steady_enum(1u,   &snapped) == 0u  && snapped == 8u,    "underflow clamped 8mm");
    CHECK(vlens_mm_to_steady_enum(2500u,&snapped) == 46u && snapped == 1000u, "overflow clamped 1000mm");

    /* 2. Strict 0-NAND libInfraFsys.so drive validation (MBR /dev/mmcaa + 14 removable paths ONLY, fail closed!) */
    CHECK(vlens_fsys_is_removable_dev("/nondev/rm2") == 1 && vlens_fsys_is_removable_dev("/nondev/rm1") == 1, "Ver. 2.01 /nondev/rm1..3 allowed");
    CHECK(vlens_fsys_is_removable_dev("/dev/mmcaa") == 1 && vlens_fsys_is_removable_dev("/dev/mmca") == 1, "mmcaa/mmca allowed");
    CHECK(vlens_fsys_is_removable_dev("/dev/mssdadp0") == 1, "mssdadp0 allowed");
    CHECK(vlens_fsys_is_removable_dev("/dev/nflasha15") == 0 && vlens_fsys_is_removable_dev("/dev/nflasha1") == 0, "NAND nflash blocked");
    g_vl_mock_mmcaa = 'A'; g_vl_mock_calls = 0; g_vl_mock_bad = 0;
    CHECK(vlens_fsys_probe_removable(vl_mock_gdl, (1u << 0u), 1) == 'A' && g_vl_mock_calls == 4 && g_vl_mock_bad == 0, "MBR /dev/mmcaa resolved A cleanly");
    CHECK(vlens_fsys_probe_removable(vl_mock_gdl, (1u << 1u), 1) == 0, "Unmounted /dev/mmcaa bit fails closed");
    CHECK(vlens_fsys_probe_removable(vl_mock_gdl, 0u, 0) == 'A', "Optional GetMountDrives (have_mask=0) works");
    g_vl_mock_mmcaa = 0; g_vl_mock_calls = 0;
    CHECK(vlens_fsys_probe_removable(vl_mock_gdl, 0xFFFFFFFFu, 1) == 0 && g_vl_mock_calls == 17 && g_vl_mock_bad == 0, "No SD fails closed after 17 removable probes (0 NAND)");
    CHECK(vlens_fsys_validate_drive('A', -1,  (1u << 0u)) == 'A', "mmca 'A' mounted bit 0 valid");
    CHECK(vlens_fsys_validate_drive(-1,  'b', (1u << 1u)) == 'B', "mmcb 'b' normalized 'B' valid");
    CHECK(vlens_fsys_validate_drive('A', -1,  0u)         == 0,   "unmounted bit fails closed (0 NAND!)");
    CHECK(vlens_fsys_validate_drive(-1,  -1,  0xFFFFFFFFu)== 0,   "no SD card fails closed (0 NAND!)");
    CHECK(vlens_fsys_validate_drive('1', '?', 0xFFFFFFFFu)== 0,   "non-alpha drive fails closed");

    /* 3. Pure-Integer LENSES.CFG Parser (comments, custom slots 1..8, malformed line resilience!) */
    struct vlens_profile bank[VLENS_NSLOTS];
    vlens_init_default_bank(bank);
    CHECK(bank[3].focal_mm == 58u && bank[3].ibis_mm == 60u && bank[3].ibis_enum == 24u, "default Helios 58mm");
    const char *cfg_txt =
        "# Vintage Lens Bank Override\n"
        "2, 35, f/1.4, Leica Lux 35\n"
        "7, 40, 1.2, Voigt Nokton\n"
        "8, 105, 2.5, Nikkor 105\n"
        "99, 50, 1.4, BadSlot\n"
        "3, 9999, 1.4, BadFocal\n"
        "4, 58, 0.2, BadAperture\n"
        "garbage line with no commas\n";
    u32 applied = vlens_parse_lenses_cfg(cfg_txt, (u32)strlen(cfg_txt), bank);
    CHECK(applied == 3u, "parsed exactly 3 valid custom slots, ignored 4 malformed");
    CHECK(bank[1].focal_mm == 35u && bank[1].aperture_x10 == 14u && strcmp(bank[1].name, "Leica Lux 35") == 0, "Slot 2 custom");
    CHECK(bank[6].focal_mm == 40u && bank[6].aperture_x10 == 12u && bank[6].ibis_enum == 20u, "Slot 7 custom Voigt 40 f/1.2");
    CHECK(bank[7].focal_mm == 105u && bank[7].aperture_x10 == 25u && bank[7].ibis_enum == 31u, "Slot 8 custom Nikkor 105 f/2.5");
    CHECK(bank[3].focal_mm == 58u && bank[3].from_sd == 0u, "malformed Slot 4 kept built-in default");

    /* 4. Menu callbacks (8/8 rows) + Auto-IBIS PID 0x40CA/0x40CB + Toast format + Restore Stock */
    reset_env();
    memcpy(g_cfg_file, cfg_txt, strlen(cfg_txt));
    g_cfg_len = (u32)strlen(cfg_txt);
    CHECK(vlens_avail() == 0u && vlens_cond() == 1u && vlens_get() == 0u, "initial menu callbacks");
    for (u32 r = 0u; r < VLENS_NROWS; r++) {
        CHECK(vlens_set(r) == 1u && vlens_get() == r, "staged row matches");
        CHECK(vlens_commit(VLENS_ALIASES[r]) == 1u && vlens_get() == r, "committed row matches");
    }
    /* Select Row 2 (35mm f/1.4) -> worker loads LENSES.CFG, configures Manual IBIS 35mm (enum 19), emits toast! */
    reset_env();
    memcpy(g_cfg_file, cfg_txt, strlen(cfg_txt));
    g_cfg_len = (u32)strlen(cfg_txt);
    g_steady_adj = VLENS_STEADY_AUTO;
    g_steady_fl  = 22u; /* stock 50mm */
    CHECK(vlens_commit(VLENS_ALIASES[2]) == 1u, "commit Row 2 (35mm f/1.4)");
    vl_worker_step_once(&g_vlens_host_data, &g_mock_scratch);
    CHECK(g_last_adj == VLENS_STEADY_MANUAL && g_last_fl == 19u, "PID 0x40CA/0x40CB set Manual 35mm (enum 19)");
    CHECK(g_vlens_host_data.ipc_40ca_calls == 1u && g_vlens_host_data.ipc_40cb_calls == 1u, "both Still+Movie IPCs invoked");
    CHECK(strstr(g_last_toast, "35mm f/1.4") != NULL && strstr(g_last_toast, "IBIS 35mm") != NULL,
          "toast shows LENS · 35mm f/1.4 · IBIS 35mm");
    CHECK(g_vlens_host_data.sd_slots_loaded == 3u, "auto-loaded 3 SD slots");

    /* Row 7 cycles Slot 7 (40mm) -> Slot 8 (105mm from SD!) */
    CHECK(vlens_commit(VLENS_ALIASES[7]) == 1u, "Row 7 press 1 -> Slot 7");
    vl_worker_step_once(&g_vlens_host_data, &g_mock_scratch);
    CHECK(g_vlens_host_data.active_slot == 7u && g_last_fl == 20u, "Slot 7 set 40mm IBIS (enum 20)");
    CHECK(vlens_commit(VLENS_ALIASES[7]) == 1u, "Row 7 press 2 -> Slot 8");
    vl_worker_step_once(&g_vlens_host_data, &g_mock_scratch);
    CHECK(g_vlens_host_data.active_slot == 8u && g_last_fl == 31u, "Slot 8 set 105mm IBIS (enum 31)");

    /* 5. Live Sharpness Gauge ordering: blurred < medium < sharp + peak-lock + OffBitmap bar renderer */
    u8 blur_roi[VLENS_ROI_PIXELS], med_roi[VLENS_ROI_PIXELS], sharp_roi[VLENS_ROI_PIXELS];
    fill_pattern_roi(blur_roi,  10u, 8u);
    fill_pattern_roi(med_roi,   45u, 4u);
    fill_pattern_roi(sharp_roi, 100u, 2u);
    u32 s_blur  = vlens_tenengrad_score(blur_roi,  VLENS_ROI_W, VLENS_ROI_H);
    u32 s_med   = vlens_tenengrad_score(med_roi,   VLENS_ROI_W, VLENS_ROI_H);
    u32 s_sharp = vlens_tenengrad_score(sharp_roi, VLENS_ROI_W, VLENS_ROI_H);
    CHECK(s_blur < s_med && s_med < s_sharp, "Tenengrad sharpness monotonic (blur < med < sharp)");

    memcpy(g_next_roi, blur_roi, VLENS_ROI_PIXELS);
    vl_worker_step_once(&g_vlens_host_data, &g_mock_scratch);
    memcpy(g_next_roi, sharp_roi, VLENS_ROI_PIXELS);
    vl_worker_step_once(&g_vlens_host_data, &g_mock_scratch);
    CHECK(g_vlens_host_data.hud.sharp_pct == 100u && g_vlens_host_data.hud.sharp_locked == 1u,
          "sharpness peak hits 100% and locks");

    /* OffBitmap sharpness bar renderer bounds & pixel output (RGBA4444 + ABGR8888) */
    static u16 bmp4[320u * 120u];
    static u32 bmp8[320u * 120u];
    memset(bmp4, 0, sizeof(bmp4));
    memset(bmp8, 0, sizeof(bmp8));
    u32 d4 = vlens_render_sharpness_bar(bmp4, 320u, 120u, 320u, 1u, (const struct vlens_hud_telemetry *)&g_vlens_host_data.hud);
    u32 d8 = vlens_render_sharpness_bar(bmp8, 320u, 120u, 320u, 2u, (const struct vlens_hud_telemetry *)&g_vlens_host_data.hud);
    CHECK(d4 == 1600u && d8 == 1600u, "OffBitmap sharpness bar draws exact 160x10 safe-zone pixels");
    CHECK(bmp4[60u * 320u + 120u] != 0u && bmp8[60u * 320u + 120u] != 0u, "bar pixels non-zero");

    /* 6. Active Movie REC strictly blocks IBIS IPC + CRLF/Helios toast verification */
    g_rec_active = 1u;
    u32 before_ibis = g_ibis_calls;
    CHECK(vlens_commit(VLENS_ALIASES[4]) == 1u, "Row 4 Helios during active REC");
    vl_worker_step_once(&g_vlens_host_data, &g_mock_scratch);
    CHECK(g_ibis_calls == before_ibis, "Active Movie REC strictly blocks PID 0x40CA/0x40CB IPC");
    CHECK(strstr(g_last_toast, "58mm f/2") != NULL && strstr(g_last_toast, "IBIS 60mm") != NULL,
          "Helios 58mm toast shows LENS · 58mm f/2 · IBIS 60mm");
    g_rec_active = 0u;

    /* CRLF + boundary 8mm/1000mm + long name truncation resilience */
    struct vlens_profile crlf_bank[VLENS_NSLOTS];
    vlens_init_default_bank(crlf_bank);
    const char *crlf_cfg = "1,8,f/2.8,UltraWideSuperLongNameHere # trail\r\n8,1000,11,Mirror1000\r\n";
    CHECK(vlens_parse_lenses_cfg(crlf_cfg, (u32)strlen(crlf_cfg), crlf_bank) == 2u, "CRLF + boundary parse");
    CHECK(crlf_bank[0].focal_mm == 8u && crlf_bank[0].ibis_enum == 0u && strlen(crlf_bank[0].name) == 15u, "8mm + name clamp");
    CHECK(crlf_bank[7].focal_mm == 1000u && crlf_bank[7].ibis_enum == 46u && crlf_bank[7].aperture_x10 == 110u, "1000mm f/11");

    /* 7. Clean Off & L38 Put-Back restore original stock SteadyShot Auto + 50mm! */
    vlens_putback();
    CHECK(g_last_adj == VLENS_STEADY_AUTO && g_last_fl == 22u, "L38 putback restored original Auto + 50mm IBIS");
    CHECK(g_vlens_host_data.hud.active == 0u && g_vlens_host_data.shutdown == 1u, "HUD inactive & shutdown=1");
    CHECK(vl_find_pill(&g_mock_natv, NATV_SRC_VINTAGE_LENS) == -1, "L38 putback cleared NATV pill");

    /* 8. Wave 41 NATV Passive Corner Pills (Focal/Aperture Presets, SD Override, Off & L38 Clear) */
    reset_env();
    CHECK(natv_discover_bus(0ULL) == &g_mock_natv, "NATV_HOST_BUS_PTR resolves mock bus");

    struct vlens_profile def_bank[VLENS_NSLOTS];
    vlens_init_default_bank(def_bank);
    static const char *exp_pills[VLENS_NSLOTS] = {
        "28MM F2.0 IBIS", "35MM F1.4 IBIS", "50MM F1.4 IBIS", "58MM F2.0 IBIS",
        "85MM F1.8 IBIS", "135MM F2.8 IBIS", "40MM F1.2 IBIS", "200MM F4.0 IBIS",
    };
    char pbuf[NATV_PILL_TEXT_CAP];
    for (u32 i = 0u; i < VLENS_NSLOTS; i++) {
        vlens_format_natv_pill(pbuf, &def_bank[i]);
        CHECK(vl_is_pure_ascii_pill(pbuf) && strcmp(pbuf, exp_pills[i]) == 0,
              "default lens bank slot formats exact <= 19 char pure ASCII pill");
    }
    struct vlens_profile ext_p;
    vlens_set_slot(&ext_p, 1000u, 640u, "MaxExtreme", 1u);
    vlens_format_natv_pill(pbuf, &ext_p);
    CHECK(vl_is_pure_ascii_pill(pbuf) && strcmp(pbuf, "1000MM F64.0 IBIS") == 0,
          "max 1000mm f/64.0 profile stays <= 19 pure ASCII chars");

    /* Commit Row 3 (50mm f/1.4) -> passive corner pill ONLY (0 modal cards!) */
    CHECK(vlens_commit(VLENS_ALIASES[3]) == 1u, "commit Row 3 (50mm f/1.4)");
    int sl = vl_find_pill(&g_mock_natv, NATV_SRC_VINTAGE_LENS);
    CHECK(sl >= 0 && g_mock_natv.card.seq == 0u, "Row 3 publishes passive pill only (no modal card)");
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "50MM F1.4 IBIS") == 0 &&
          g_mock_natv.pills[sl].accent == NATV_ACCENT_CYAN &&
          g_mock_natv.pills[sl].flags == NATV_PF_SHOW_REC &&
          g_mock_natv.pills[sl].prog_cur == 0u && g_mock_natv.pills[sl].prog_max == 0u,
          "Row 3 pill exact CYAN + SHOW_REC + '50MM F1.4 IBIS'");

    /* Live focal/aperture updates across rows + custom SD LENSES.CFG Slot 8 override! */
    memcpy(g_cfg_file, cfg_txt, strlen(cfg_txt));
    g_cfg_len = (u32)strlen(cfg_txt);
    CHECK(vlens_commit(VLENS_ALIASES[2]) == 1u, "commit Row 2 (35mm f/1.4)");
    CHECK(strcmp(g_mock_natv.pills[sl].text, "35MM F1.4 IBIS") == 0, "Row 2 updates pill to '35MM F1.4 IBIS'");
    CHECK(vlens_commit(VLENS_ALIASES[5]) == 1u, "commit Row 5 (85mm f/1.8)");
    CHECK(strcmp(g_mock_natv.pills[sl].text, "85MM F1.8 IBIS") == 0, "Row 5 updates pill to '85MM F1.8 IBIS'");
    CHECK(vlens_commit(VLENS_ALIASES[7]) == 1u, "Row 7 press 1 -> Slot 7 (40mm f/1.2)");
    CHECK(strcmp(g_mock_natv.pills[sl].text, "40MM F1.2 IBIS") == 0, "Slot 7 pill '40MM F1.2 IBIS'");
    CHECK(vlens_commit(VLENS_ALIASES[7]) == 1u, "Row 7 press 2 -> Slot 8");
    vl_worker_step_once(&g_vlens_host_data, &g_mock_scratch);
    CHECK(strcmp(g_mock_natv.pills[sl].text, "105MM F2.5 IBIS") == 0,
          "worker SD reload updates Slot 8 pill dynamically to '105MM F2.5 IBIS'");

    /* Row 0 Off immediately clears pill & defensive card without touching peer pills */
    CHECK(natv_publish_pill(&g_mock_natv, NATV_SRC_FACE_AF, NATV_ACCENT_CYAN,
                            NATV_PF_SHOW_REC, 0u, 0u, "FACE HOLD") > 0u, "plant peer pill");
    struct natv_card syn_card;
    natv_zero_card(&syn_card);
    syn_card.src_id = NATV_SRC_VINTAGE_LENS;
    syn_card.kind   = NATV_KIND_CARD_CENTER;
    natv_copy_str(syn_card.title, NATV_TITLE_CAP, "TEST");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card");
    CHECK(vlens_commit(VLENS_ALIASES[0]) == 1u, "commit Row 0 Off");
    CHECK(vl_find_pill(&g_mock_natv, NATV_SRC_VINTAGE_LENS) == -1 && g_mock_natv.card.seq == 0u,
          "Row 0 Off clears vintage lens pill & defensive card");
    CHECK(vl_find_pill(&g_mock_natv, NATV_SRC_FACE_AF) >= 0, "Row 0 Off preserves peer pill");

    /* Re-enable Row 1 (28mm f/2.0), plant defensive card, then L38 putback clears both cleanly */
    CHECK(vlens_commit(VLENS_ALIASES[1]) == 1u, "commit Row 1 (28mm f/2.0)");
    sl = vl_find_pill(&g_mock_natv, NATV_SRC_VINTAGE_LENS);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "28MM F2.0 IBIS") == 0, "Row 1 pill '28MM F2.0 IBIS'");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card before L38");
    vlens_putback();
    CHECK(vl_find_pill(&g_mock_natv, NATV_SRC_VINTAGE_LENS) == -1 && g_mock_natv.card.seq == 0u,
          "L38 putback clears vintage lens pill & defensive card");
    CHECK(vl_find_pill(&g_mock_natv, NATV_SRC_FACE_AF) >= 0, "L38 putback preserves peer pill");

    /* Absent NATV bus (NULL) handled gracefully with 0 crashes */
    g_natv_bus_ptr = NULL;
    CHECK(vlens_commit(VLENS_ALIASES[3]) == 1u, "commit with NULL NATV bus safe");
    vlens_putback();

#if defined(__aarch64__)
    printf("TARGET=AArch64 vintage_lens_v1: %d passed, %d failed\n", g_pass, g_fail);
#else
    printf("TARGET=x86_64 vintage_lens_v1: %d passed, %d failed\n", g_pass, g_fail);
#endif
    return (g_fail == 0) ? 0 : 1;
}
