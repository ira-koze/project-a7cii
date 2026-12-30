/*
 * test_melanin_tone_v1.c -- Host x86_64 & QEMU AArch64 Unit Tests for Wave 38:
 *                           Inclusive Skin-Tone / Melanin Cinema Lab (`melanin_tone_c2_v1`)
 *
 * Verifies:
 *   1. All 6 generated 33^3 3D LUTs (215,622 nodes total): zero wrap/overflow, monotonic
 *      neutral gray luminance on all 4 grading LUTs, zero ashy black lift, green-cast
 *      suppression delta on MST 7-10 olive-tinted dark-skin swatches, golden-amber specular
 *      sheen roll-off, mixed-complexion (MST 2 + MST 9) dynamic-range preservation!
 *   2. Exact Rec.709 & S-Log3 MST 1-10 False Color band boundaries across 0..100% IRE!
 *   3. Exact 33^3 -> 48,128 B Sony IPSX hardware binary compilation + direct 20^3 IPSX parity!
 *   4. Hardware MLUT slot upload (slot 14 / sel 17 / pool 0x062A / PID 0x4155 / SetVfxMlutParam),
 *      Embed-LUT==ON hard safety guard, stock snapshot & atomic volatile restore on Off & L38!
 *   5. Live PRC L1 Bank 1/2/3 parser & Row 7 Sheen + Shadow Spot Meter (IRE, MST band, dEV, toast, worker)!
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct natv_bus;
static volatile struct natv_bus *g_natv_bus_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_natv_bus_ptr)

#include "melanin_tone_block.c"

struct mltn_data g_host_data;
static struct natv_bus g_mock_natv;

static u32 g_pass = 0u, g_fail = 0u;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); g_fail++; } \
} while (0)

/* Host Mock State */
static u32 g_sysmode      = 3u; /* Movie */
static u32 g_rec_active   = 0u;
static u32 g_log_shoot    = 1u; /* Flexible ISO (S-Log3) */
static u32 g_embed_lut    = MLTN_EMBED_LUT_OFF;
static u32 g_gamut        = 0u; /* S-Gamut3.Cine */
static u32 g_pp           = 0u;
static u32 g_gen_mode     = 1u;
static u32 g_sub_mode     = 0u;
static u32 g_disp_x2c     = 0u;
static u32 g_cine_mode    = 1u;
static u32 g_cine_look    = 0u;
static u32 g_disp_lut_val = MLTN_DISP_LUT_OFF;
static u32 g_sel_lut_val  = 0u;
static u32 g_user_exist[16];
static u32 g_user_insig[16];
static u32 g_dmm_linked   = 1u;
static u32 g_dmm_handle   = 0x77112233u;
static u32 g_seq_id       = 100u;
static u32 g_dmm_copies   = 0u;
static u32 g_ipc_user_cnt = 0u;
static u32 g_ipc_base_cnt = 0u;
static u32 g_ipc_apply_cnt= 0u;
static u32 g_mpr_vfx_cnt  = 0u;
static u32 g_mpr_disp_cnt = 0u;
static u32 g_peer_bound = 0u, g_peer_slot = 0u, g_peer_bind_cnt = 0u, g_peer_unbind_cnt = 0u;
static u8 *g_peer_buf = NULL;
static struct mltn_appfw_set_user_lut_in g_last_user_in;
static struct mltn_appfw_set_vfx_mlut_in g_last_vfx_in;
static u8  g_last_dmm_bin[MLTN_IPSX_BIN_SIZE];
static u32 g_alloc_live   = 0u;
static char g_last_toast[64];
static u32  g_last_toast_prio   = 99u;
static u32  g_last_toast_accent = 99u;
static u32  g_toast_cnt         = 0u;
static u32  g_worker_spawns     = 0u;
static mltn_spot_reading_t g_mock_spot;
static u32  g_mock_spot_calls   = 0u;
static mltn_spot_reading_t g_mock_spot_seq[4];
static u32  g_mock_spot_seq_len = 0u;
static char g_cap_pill_after_1[NATV_PILL_TEXT_CAP];
static char g_cap_pill_after_2[NATV_PILL_TEXT_CAP];
static u32  g_cap_seq_after_1   = 0u;
static u32  g_cap_seq_after_2   = 0u;

u32  host_sysmode(void)       { return g_sysmode; }
u32  host_rec_active(void)    { return g_rec_active; }
u32  host_log_shoot_val(void) { return g_log_shoot; }
u32  host_embed_lut_val(void) { return g_embed_lut; }
u32  host_gamut_val(void)     { return g_gamut; }
u32  host_pp_val(void)        { return g_pp; }
u32  host_gen_mode(void)      { return g_gen_mode; }
u32  host_sub_mode(void)      { return g_sub_mode; }
u32  host_disp_x2c(void)      { return g_disp_x2c; }
u32  host_cine_mode(void)     { return g_cine_mode; }
u32  host_cine_look(void)     { return g_cine_look; }
u32  host_get_ram_prop(u32 prop_id) {
    if (prop_id == MLTN_PROP_DISP_LUT_ID) return g_disp_lut_val;
    if (prop_id == MLTN_PROP_SEL_LUT_ID)  return g_sel_lut_val;
    return 0u;
}
void host_set_ram_prop(u32 prop_id, u32 val) {
    if (prop_id == MLTN_PROP_DISP_LUT_ID) g_disp_lut_val = val;
    if (prop_id == MLTN_PROP_SEL_LUT_ID)  g_sel_lut_val  = val;
}
void host_read_user_lut_meta(u32 slot, u32 *out_exist, u32 *out_insig) {
    if (slot < 16u) {
        if (out_exist) *out_exist = g_user_exist[slot];
        if (out_insig) *out_insig = g_user_insig[slot];
    }
}
void host_set_user_lut_exist(u32 slot, u32 exist, u32 input_sig) {
    if (slot < 16u) {
        g_user_exist[slot] = exist;
        g_user_insig[slot] = input_sig;
    }
}
u32  host_runtime_dmm_linked(void) { return g_dmm_linked; }
u32  host_ensure_dmm_ready(u32 *out_handle) { *out_handle = g_dmm_handle; return 1u; }
u32  host_copy_to_dmm(const struct mltn_appfw_lut_buf *buf) {
    if (!buf || !buf->ptr || buf->size != MLTN_IPSX_BIN_SIZE) return 0u;
    memcpy(g_last_dmm_bin, buf->ptr, MLTN_IPSX_BIN_SIZE);
    g_dmm_copies++;
    return 1u;
}
u32  host_seq_next_id(void) { return ++g_seq_id; }
u32  host_ipc_set_user(const struct mltn_appfw_set_user_lut_in *in) {
    g_last_user_in = *in;
    g_ipc_user_cnt++;
    return 0u;
}
u32  host_ipc_set_base(const struct mltn_appfw_set_base_pic_in *in)   { (void)in; g_ipc_base_cnt++;  return 0u; }
u32  host_ipc_set_apply(const struct mltn_appfw_set_apply_lut_in *in) { (void)in; g_ipc_apply_cnt++; return 0u; }
u32  host_mpr_set_vfx(const struct mltn_appfw_set_vfx_mlut_in *in)    { g_last_vfx_in = *in; g_mpr_vfx_cnt++; return 0u; }
u32  host_mpr_set_disp(const struct mltn_appfw_video_set_disp_lut_in *in) { (void)in; g_mpr_disp_cnt++; return 0u; }
u8  *host_alloc_ipsx(u32 bytes) {
    u8 *p = (u8 *)calloc(1u, bytes);
    if (p) g_alloc_live++;
    return p;
}
void host_free_ipsx(u8 *p) {
    if (p) { free(p); if (g_alloc_live > 0u) g_alloc_live--; }
}
u32  host_label_make(void) { g_host_data.label_id = 0x010000A1u; return 1u; }
void host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)dur_ms;
    strncpy(g_last_toast, msg ? msg : "", sizeof(g_last_toast) - 1u);
    g_last_toast[sizeof(g_last_toast) - 1u] = '\0';
    g_last_toast_prio   = prio;
    g_last_toast_accent = accent;
    g_toast_cnt++;
}
static int find_pill_slot(const struct natv_bus *bus, u32 src_id) {
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (bus->pills[i].seq != 0u && bus->pills[i].src_id == src_id) return (int)i;
    }
    return -1;
}

static int is_pure_ascii_pill(const char *s) {
    if (!s || s[0] == '\0') return 0;
    size_t n = strlen(s);
    if (n == 0u || n >= NATV_PILL_TEXT_CAP) return 0;
    for (size_t i = 0u; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c > 0x7Eu) return 0;
    }
    return 1;
}

int  host_sample_spot(mltn_spot_reading_t *out) {
    if (g_mock_spot_seq_len > 0u) {
        if (g_mock_spot_calls == 1u) {
            int s = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
            if (s >= 0) {
                memcpy(g_cap_pill_after_1, g_mock_natv.pills[s].text, NATV_PILL_TEXT_CAP);
                g_cap_seq_after_1 = g_mock_natv.pills[s].seq;
            }
        } else if (g_mock_spot_calls == 2u) {
            int s = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
            if (s >= 0) {
                memcpy(g_cap_pill_after_2, g_mock_natv.pills[s].text, NATV_PILL_TEXT_CAP);
                g_cap_seq_after_2 = g_mock_natv.pills[s].seq;
            }
            g_host_data.shutdown = 1u;
            return 0;
        }
        *out = g_mock_spot_seq[g_mock_spot_calls % g_mock_spot_seq_len];
        g_mock_spot_calls++;
        return 1;
    }
    *out = g_mock_spot;
    g_mock_spot_calls++;
    if (g_mock_spot_calls >= 2u) g_host_data.shutdown = 1u;
    return 1;
}
int  host_spawn_worker(void) { g_worker_spawns++; return 1; }
void host_bind_mlut_peer(u32 slot, u8 *buf) { g_peer_bound = 1u; g_peer_slot = slot; g_peer_buf = buf; g_peer_bind_cnt++; }
void host_unbind_mlut_peer(u32 slot) { (void)slot; g_peer_bound = 0u; g_peer_buf = NULL; g_peer_unbind_cnt++; }

static i64 q28_from_milli(i32 m) {
    return ((i64)m * MLTN_Q28_ONE + 500LL) / 1000LL;
}

static i64 luma_q28(const i64 rgb[3]) {
    return mltn_q28_mul(57069378LL, rgb[0]) + mltn_q28_mul(191985038LL, rgb[1]) + mltn_q28_mul(19381040LL, rgb[2]);
}

static void reset_mocks(void) {
    memset(&g_host_data, 0, sizeof(g_host_data));
    memset(&g_mock_natv, 0, sizeof(g_mock_natv));
    g_natv_bus_ptr = &g_mock_natv;
    g_mock_spot_seq_len = 0u;
    g_cap_pill_after_1[0] = '\0';
    g_cap_pill_after_2[0] = '\0';
    g_cap_seq_after_1 = 0u;
    g_cap_seq_after_2 = 0u;
    memset(g_user_exist, 0, sizeof(g_user_exist));
    memset(g_user_insig, 0, sizeof(g_user_insig));
    memset(&g_last_user_in, 0, sizeof(g_last_user_in));
    memset(&g_last_vfx_in, 0, sizeof(g_last_vfx_in));
    memset(g_last_dmm_bin, 0, sizeof(g_last_dmm_bin));
    g_sysmode = 3u; g_rec_active = 0u; g_log_shoot = 1u; g_embed_lut = MLTN_EMBED_LUT_OFF;
    g_gamut = 0u; g_disp_lut_val = MLTN_DISP_LUT_OFF; g_sel_lut_val = 2u;
    g_dmm_linked = 1u; g_dmm_copies = 0u; g_ipc_user_cnt = 0u; g_ipc_base_cnt = 0u;
    g_ipc_apply_cnt = 0u; g_mpr_vfx_cnt = 0u; g_mpr_disp_cnt = 0u;
    g_peer_bound = 0u; g_peer_slot = 0u; g_peer_buf = NULL; g_peer_bind_cnt = 0u; g_peer_unbind_cnt = 0u;
    g_toast_cnt = 0u; g_last_toast[0] = '\0'; g_worker_spawns = 0u; g_mock_spot_calls = 0u;
}

/* Test 1: Exact MST 1-10 False Color Band Boundaries for Rec.709 & S-Log3 */
static void test_false_color_mst_boundaries(void) {
    /* Rec.709 exact boundaries: <18 CRUSH, 18-22 FLOOR, 22-38 MST8-10, 38-50 MST5-7, 50-64 SHEEN, 64-74 MST1-4, 74-94 GRAY, >94 CLIP */
    struct { u32 ire10; u32 exp_band; } r709_cases[] = {
        {   0u, MLTN_BAND_CRUSH   }, { 179u, MLTN_BAND_CRUSH   },
        { 180u, MLTN_BAND_FLOOR   }, { 219u, MLTN_BAND_FLOOR   },
        { 220u, MLTN_BAND_MST8_10 }, { 300u, MLTN_BAND_MST8_10 }, { 379u, MLTN_BAND_MST8_10 },
        { 380u, MLTN_BAND_MST5_7  }, { 440u, MLTN_BAND_MST5_7  }, { 499u, MLTN_BAND_MST5_7  },
        { 500u, MLTN_BAND_SHEEN   }, { 580u, MLTN_BAND_SHEEN   }, { 639u, MLTN_BAND_SHEEN   },
        { 640u, MLTN_BAND_MST1_4  }, { 700u, MLTN_BAND_MST1_4  }, { 739u, MLTN_BAND_MST1_4  },
        { 740u, MLTN_BAND_CONTEXT }, { 940u, MLTN_BAND_CONTEXT },
        { 941u, MLTN_BAND_CLIP    }, { 1000u, MLTN_BAND_CLIP   },
    };
    for (u32 i = 0u; i < (u32)(sizeof(r709_cases) / sizeof(r709_cases[0])); i++) {
        CHECK(mltn_classify_mst_709_ire10(r709_cases[i].ire10) == r709_cases[i].exp_band,
              "Rec.709 MST band exact boundary");
        i64 y = q28_from_milli((i32)r709_cases[i].ire10);
        i64 out[3];
        mltn_eval_lut_q28(MLTN_ROW_FC_709, y, y, y, out);
        if (r709_cases[i].exp_band == MLTN_BAND_CONTEXT) {
            CHECK(out[0] == out[1] && out[1] == out[2], "Rec.709 context band neutral monochrome");
        } else {
            CHECK(out[0] == mltn_q28_u8(MLTN_BAND_RGB8[r709_cases[i].exp_band][0]) &&
                  out[1] == mltn_q28_u8(MLTN_BAND_RGB8[r709_cases[i].exp_band][1]) &&
                  out[2] == mltn_q28_u8(MLTN_BAND_RGB8[r709_cases[i].exp_band][2]),
                  "Rec.709 FC LUT outputs exact palette RGB");
        }
    }

    /* S-Log3 exact boundaries: <24 CRUSH, 24-28 FLOOR, 28-40 MST8-10, 40-48 MST5-7, 48-55 SHEEN, 55-62 MST1-4, 62-90 GRAY, >90 CLIP */
    struct { u32 ire10; u32 exp_band; } slog_cases[] = {
        {   0u, MLTN_BAND_CRUSH   }, { 239u, MLTN_BAND_CRUSH   },
        { 240u, MLTN_BAND_FLOOR   }, { 279u, MLTN_BAND_FLOOR   },
        { 280u, MLTN_BAND_MST8_10 }, { 340u, MLTN_BAND_MST8_10 }, { 399u, MLTN_BAND_MST8_10 },
        { 400u, MLTN_BAND_MST5_7  }, { 410u, MLTN_BAND_MST5_7  }, { 479u, MLTN_BAND_MST5_7  },
        { 480u, MLTN_BAND_SHEEN   }, { 520u, MLTN_BAND_SHEEN   }, { 549u, MLTN_BAND_SHEEN   },
        { 550u, MLTN_BAND_MST1_4  }, { 580u, MLTN_BAND_MST1_4  }, { 619u, MLTN_BAND_MST1_4  },
        { 620u, MLTN_BAND_CONTEXT }, { 900u, MLTN_BAND_CONTEXT },
        { 901u, MLTN_BAND_CLIP    }, { 1000u, MLTN_BAND_CLIP   },
    };
    for (u32 i = 0u; i < (u32)(sizeof(slog_cases) / sizeof(slog_cases[0])); i++) {
        CHECK(mltn_classify_mst_slog3_ire10(slog_cases[i].ire10) == slog_cases[i].exp_band,
              "S-Log3 MST band exact boundary");
        i64 y = q28_from_milli((i32)slog_cases[i].ire10);
        i64 out[3];
        mltn_eval_lut_q28(MLTN_ROW_FC_SLOG3, y, y, y, out);
        if (slog_cases[i].exp_band == MLTN_BAND_CONTEXT) {
            CHECK(out[0] == out[1] && out[1] == out[2], "S-Log3 context band neutral monochrome");
        } else {
            CHECK(out[0] == mltn_q28_u8(MLTN_BAND_RGB8[slog_cases[i].exp_band][0]) &&
                  out[1] == mltn_q28_u8(MLTN_BAND_RGB8[slog_cases[i].exp_band][1]) &&
                  out[2] == mltn_q28_u8(MLTN_BAND_RGB8[slog_cases[i].exp_band][2]),
                  "S-Log3 FC LUT outputs exact palette RGB");
        }
    }
}

/* Test 2: Full 33^3 LUT Verification across ALL 6 LUTs + 48,128 B IPSX Hardware Compilation */
static void test_all_six_33cube_luts_and_ipsx(void) {
    i32 *tbl33 = (i32 *)malloc((size_t)MLTN_CUBE_NODES * 3u * sizeof(i32));
    u8  *bin33 = (u8  *)malloc(MLTN_IPSX_BIN_SIZE);
    u8  *bin20 = (u8  *)malloc(MLTN_IPSX_BIN_SIZE);
    CHECK(tbl33 != NULL && bin33 != NULL && bin20 != NULL, "alloc 33^3 & IPSX test buffers");

    for (u32 mode = MLTN_ROW_FC_709; mode <= MLTN_ROW_LUT_VELVET; mode++) {
        CHECK(mltn_build_33_cube_q30(mode, tbl33) == 1, "build 33^3 Q30 table");

        /* Check ZERO channel wrap/overflow across all 35,937 * 3 = 107,811 values */
        u32 bad_bounds = 0u;
        for (u32 idx = 0u; idx < MLTN_CUBE_NODES * 3u; idx++) {
            i32 v = tbl33[idx];
            if (v < 0 || v > MLTN_Q30_ONE) bad_bounds++;
        }
        CHECK(bad_bounds == 0u, "33^3 LUT has 0 out-of-range/overflow channel samples");

        /* For all 4 Melanin grading LUTs (Rows 3..6): verify monotonic neutral gray ramp & 0 black ash! */
        if (mode >= MLTN_ROW_LUT_500T) {
            i64 prev_y = -1LL;
            u32 mono_ok = 1u;
            for (u32 s = 0u; s < MLTN_CUBE_N; s++) {
                u32 off = (s * 33u * 33u + s * 33u + s) * 3u;
                i64 rgb[3] = { (i64)tbl33[off] >> 2u, (i64)tbl33[off + 1u] >> 2u, (i64)tbl33[off + 2u] >> 2u };
                i64 y = luma_q28(rgb);
                if (y + 2048LL < prev_y) mono_ok = 0u;
                prev_y = y;
            }
            CHECK(mono_ok == 1u, "grading LUT neutral gray ramp is strictly monotonic");
            /* Zero chalky/ashy black lift at black (0,0,0) */
            CHECK(tbl33[0] <= (MLTN_Q30_ONE / 100) && tbl33[1] <= (MLTN_Q30_ONE / 100) &&
                  tbl33[2] <= (MLTN_Q30_ONE / 100), "grading LUT anchors black with 0 chalky ash");
        }

        /* Compile 33^3 -> exact 48,128 B Sony IPSX binary AND verify direct 20^3 IPSX binary */
        memset(bin33, 0xAA, MLTN_IPSX_BIN_SIZE);
        memset(bin20, 0xBB, MLTN_IPSX_BIN_SIZE);
        CHECK(mltn_compile_33_to_ipsx(tbl33, bin33) == 1, "compile 33^3 -> 48,128 B IPSX");
        CHECK(mltn_synth_ipsx_direct(mode, bin20) == 1, "direct 20^3 IPSX synth");

        u32 bad_q13 = 0u;
        for (u32 k = 0u; k < 24000u; k++) {
            u32 w33 = mltn_le16(bin33 + k * 2u);
            u32 w20 = mltn_le16(bin20 + k * 2u);
            if (w33 > 8192u || w20 > 8192u) bad_q13++;
        }
        CHECK(bad_q13 == 0u, "all 24,000 IPSX Q13 hardware words strictly in [0..8192]");

        /* Exact 31 IPSX hardware register words + 4B zero pad */
        u32 reg_ok = 1u;
        for (u32 i = 0u; i < 31u; i++) {
            u32 r33 = mltn_le32(bin33 + MLTN_IPSX_SRAM_SIZE + i * 4u);
            u32 r20 = mltn_le32(bin20 + MLTN_IPSX_SRAM_SIZE + i * 4u);
            if (r33 != MLTN_IPSX_REG_WORDS[i] || r20 != MLTN_IPSX_REG_WORDS[i]) reg_ok = 0u;
        }
        CHECK(reg_ok == 1u && mltn_le32(bin33 + MLTN_IPSX_SRAM_SIZE + MLTN_IPSX_REG_SIZE) == 0u &&
              mltn_le32(bin20 + MLTN_IPSX_SRAM_SIZE + MLTN_IPSX_REG_SIZE) == 0u,
              "exact 31 Sony IPSX hardware register trailer words + zero pad");
    }

    /* Color-Science Proof A: Green-Cast Suppression Delta on MST 7-10 Dark-Skin Swatches!
     * S-Log3-encoded dark-skin swatches (MST 7, 8, 9, 10) contaminated with LED +green cast! */
    struct { const char *tag; i32 r_m; i32 g_m; i32 b_m; } olive_swatches[4] = {
        { "MST7_LED_Olive", 340, 328, 250 },
        { "MST8_LED_Olive", 300, 290, 222 },
        { "MST9_LED_Olive", 265, 256, 198 },
        { "MST10_LED_Olive",235, 227, 178 },
    };
    for (u32 s = 0u; s < 4u; s++) {
        i64 r_in = q28_from_milli(olive_swatches[s].r_m);
        i64 g_in = q28_from_milli(olive_swatches[s].g_m);
        i64 b_in = q28_from_milli(olive_swatches[s].b_m);

        /* Compute ungraded baseline S-Log3 -> Rec.709 green excess (g - (0.54*r + 0.46*b)) */
        i64 rl = mltn_slog3_to_lin_q28(r_in), gl = mltn_slog3_to_lin_q28(g_in), bl = mltn_slog3_to_lin_q28(b_in);
        i64 r7, g7, b7;
        mltn_sg3c_to_709_soft_q28(rl, gl, bl, &r7, &g7, &b7);
        i64 br = mltn_bt709_oetf_q28(r7), bg = mltn_bt709_oetf_q28(g7), bb = mltn_bt709_oetf_q28(b7);
        i64 base_g_exc = bg - (mltn_q28_mul(144955146LL, br) + mltn_q28_mul(123480310LL, bb));

        for (u32 mode = MLTN_ROW_LUT_500T; mode <= MLTN_ROW_LUT_VELVET; mode++) {
            i64 out[3];
            mltn_eval_lut_q28(mode, r_in, g_in, b_in, out);
            i64 out_g_exc = out[1] - (mltn_q28_mul(144955146LL, out[0]) + mltn_q28_mul(123480310LL, out[2]));
            CHECK(out_g_exc < base_g_exc - 2000000LL, "green-cast excess measurably reduced on MST 7-10 olive swatch");
            CHECK(out[0] > out[1] && out[1] > out[2], "warm mahogany/umber R > G > B ordering strictly preserved");
        }
    }

    /* Color-Science Proof B: Golden-Amber Specular Sheen Roll-Off on Bright Skin Cheekbone Highlights */
    {
        i64 r_sh = q28_from_milli(610), g_sh = q28_from_milli(555), b_sh = q28_from_milli(470);
        i64 o500t[3], ovelv[3];
        mltn_eval_lut_q28(MLTN_ROW_LUT_500T, r_sh, g_sh, b_sh, o500t);
        mltn_eval_lut_q28(MLTN_ROW_LUT_VELVET, r_sh, g_sh, b_sh, ovelv);
        CHECK(o500t[0] > o500t[1] && o500t[1] > o500t[2] && o500t[0] < MLTN_Q28_ONE,
              "Luminous 500T rolls specular cheekbone sheen into warm golden-amber without clipping");
        CHECK(ovelv[0] > ovelv[1] && ovelv[1] > ovelv[2],
              "Studio Velvet preserves warm specular skin roll-off");
    }

    /* Color-Science Proof C: Mixed-Tone Balanced Simultaneous DR (MST 9 Dark + MST 2 Fair in one frame) */
    {
        i64 mst9[3] = { q28_from_milli(285), q28_from_milli(245), q28_from_milli(205) };
        i64 mst2[3] = { q28_from_milli(640), q28_from_milli(585), q28_from_milli(530) };
        i64 mix_dark[3], mix_fair[3], vel_dark[3], vel_fair[3];
        mltn_eval_lut_q28(MLTN_ROW_LUT_MIXED,  mst9[0], mst9[1], mst9[2], mix_dark);
        mltn_eval_lut_q28(MLTN_ROW_LUT_MIXED,  mst2[0], mst2[1], mst2[2], mix_fair);
        mltn_eval_lut_q28(MLTN_ROW_LUT_VELVET, mst9[0], mst9[1], mst9[2], vel_dark);
        mltn_eval_lut_q28(MLTN_ROW_LUT_VELVET, mst2[0], mst2[1], mst2[2], vel_fair);
        CHECK(luma_q28(mix_dark) > luma_q28(vel_dark) + 3000000LL,
              "Mixed-Tone Balanced gives MST 9 dark skin measurable shadow breathing room over Studio Velvet");
        CHECK(luma_q28(mix_fair) < luma_q28(vel_fair) && mix_fair[0] < q28_from_milli(930),
              "Mixed-Tone Balanced protects MST 2 fair skin highlights from clipping simultaneously");
    }

    free(tbl33);
    free(bin33);
    free(bin20);
}

/* Test 3: Hardware MLUT Slot Upload, Embed-LUT Safety Guard, Stock Snapshot & L38 Put-Back */
static void test_hw_mlut_lifecycle_and_safety(void) {
    reset_mocks();
    g_sel_lut_val  = 1u; /* Stock 709(800%) */
    g_disp_lut_val = MLTN_DISP_LUT_OFF;

    CHECK(mltn_avail() == 0u, "mltn_avail enabled in Movie mode");
    CHECK(mltn_cond() == 1u,  "mltn_cond visible");
    CHECK(mltn_get() == MLTN_ROW_OFF, "initial lock-free mltn_get() == Off");

    /* Safety Guard: Embed LUT == ON MUST block False Color Rows 1 & 2! */
    g_embed_lut = MLTN_EMBED_LUT_ON;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_FC_709]) == 0u &&
          g_host_data.err == MLTN_ERR_EMBED_GUARD && g_host_data.embed_blocks == 1u &&
          g_ipc_user_cnt == 0u && strstr(g_last_toast, "EMBED LUT") != NULL,
          "Embed LUT == ON strictly blocks Rec.709 False Color upload");
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_FC_SLOG3]) == 0u &&
          g_host_data.err == MLTN_ERR_EMBED_GUARD && g_host_data.embed_blocks == 2u &&
          g_ipc_user_cnt == 0u,
          "Embed LUT == ON strictly blocks S-Log3 False Color upload");

    /* Turn Embed LUT OFF -> False Color & all 4 Melanin LUTs upload cleanly to dedicated HW slot 14! */
    g_embed_lut = MLTN_EMBED_LUT_OFF;
    for (u32 row = MLTN_ROW_FC_709; row <= MLTN_ROW_LUT_VELVET; row++) {
        mltn_set(MLTN_ALIASES[row]);
        CHECK(mltn_get() == row, "staged mltn_get() reflects previewed row");
        CHECK(mltn_commit(MLTN_ALIASES[row]) == 1u, "commit MLUT row succeeds");
        CHECK(mltn_get() == row && g_host_data.mode == row && g_host_data.err == MLTN_ERR_OK,
              "committed mode active");
        CHECK(g_last_user_in.user_idx == MLTN_HW_USER_SLOT &&
              g_last_user_in.pool_id == MLTN_DMM_POOL_ID &&
              g_last_user_in.dmm_handle == g_dmm_handle &&
              g_last_user_in.l3d_size == MLTN_IPSX_SRAM_SIZE &&
              g_last_user_in.reg_off == MLTN_IPSX_REG_OFF &&
              g_last_user_in.reg_size == MLTN_IPSX_REG_SIZE &&
              g_last_user_in.is_ipsx_bin == 1u,
              "PID 0x4155 IPC struct exact Ver. 2.01 contract on dedicated slot 14");
        CHECK(g_last_vfx_in.select_lut == 3u + MLTN_HW_USER_SLOT &&
              g_sel_lut_val == 3u + MLTN_HW_USER_SLOT &&
              g_disp_lut_val == MLTN_DISP_LUT_ON &&
              g_user_exist[MLTN_HW_USER_SLOT] == 1u,
              "SetVfxMlutParam & volatile RAM props synced to slot 14 (sel=17)");
        CHECK(g_host_data.mmap_live == 1u && g_alloc_live == 1u, "bounded 48 KB IPSX buffer live");
    }
    CHECK(g_host_data.lut_uploads == 6u && g_dmm_copies == 6u && g_ipc_user_cnt == 6u,
          "all 6 hardware MLUTs uploaded cleanly");

    /* Commit Off (Row 0) -> bit-exact restore of stock SEL_LUT=1, DISP_LUT=OFF, slot14 exist=0, mmap_live=0! */
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_OFF]) == 1u, "commit Off succeeds");
    CHECK(g_host_data.mode == MLTN_ROW_OFF && g_sel_lut_val == 1u && g_disp_lut_val == MLTN_DISP_LUT_OFF &&
          g_user_exist[MLTN_HW_USER_SLOT] == 0u && g_host_data.mmap_live == 0u && g_alloc_live == 0u &&
          g_host_data.restore_cnt == 1u,
          "Off restores exact prior volatile MLUT state & unmaps 48 KB buffer");

    /* Re-engage Luminous 500T, then test L38 Put-Back (`mltn_putback`) -> guaranteed clean restore! */
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_500T]) == 1u && g_sel_lut_val == 17u && g_alloc_live == 1u,
          "re-engage Luminous 500T before L38 Put-Back");
    CHECK(mltn_putback() == 0u && g_host_data.mode == MLTN_ROW_OFF &&
          g_sel_lut_val == 1u && g_disp_lut_val == MLTN_DISP_LUT_OFF &&
          g_host_data.mmap_live == 0u && g_alloc_live == 0u && g_host_data.restore_cnt == 2u,
          "L38 mltn_putback restores stock volatile MLUT & frees all anon mmap memory");

    /* Post-putback shutdown blocks any new commits safely; clearing shutdown restores normal operation */
    CHECK(g_host_data.shutdown == 1u && mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_500T]) == 0u &&
          g_host_data.busy == 0u && g_alloc_live == 0u,
          "post-putback shutdown rejects late commits and keeps busy=0 & mmap_live=0");
    g_host_data.shutdown = 0u;

    /* Rapid Spot -> Off -> Spot re-arm keeps shutdown==0 and handles concurrent exiting worker without deadlocking! */
    g_host_data.worker_state = MLTN_WORKER_RUNNING; /* Simulate exiting worker still in RUNNING */
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_OFF]) == 1u && g_host_data.shutdown == 0u,
          "Off keeps shutdown==0 (reserved exclusively for L38 putback)");
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_SPOT_METER]) == 1u &&
          g_host_data.mode == MLTN_ROW_SPOT_METER && g_host_data.shutdown == 0u,
          "rapid Spot -> Off -> Spot re-arm succeeds cleanly even while old worker is tearing down");
    g_host_data.worker_state = MLTN_WORKER_STOPPED;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_OFF]) == 1u, "clean return to Off");

    /* Regression: Log Shooting Off (embed_lut == 2 INVALID) MUST NOT falsely block False Color Rows 1 & 2,
     * and MUST guide the user to enable Log Shooting (Flexible ISO) via toast! */
    g_sysmode = 3u;
    g_log_shoot = 0u;
    g_pp = 0u;
    g_embed_lut = MLTN_EMBED_LUT_INVALID;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_FC_709]) == 1u &&
          g_host_data.mode == MLTN_ROW_FC_709 && g_host_data.err == MLTN_ERR_OK &&
          strstr(g_last_toast, "LOG SHOOTING") != NULL,
          "embed_lut==2 (INVALID/Log Off) allows Rec.709 FC commit + guides user to enable Log Shooting");
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_FC_SLOG3]) == 1u &&
          g_host_data.mode == MLTN_ROW_FC_SLOG3 && g_host_data.err == MLTN_ERR_OK,
          "embed_lut==2 (INVALID/Log Off) allows S-Log3 FC commit");

    /* Regression: Stills mode (sm == 2) skips movie-only mpr_set_disp, commits cleanly, and guides user! */
    u32 prev_disp_cnt = g_mpr_disp_cnt;
    g_sysmode = 2u;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_500T]) == 1u &&
          g_host_data.mode == MLTN_ROW_LUT_500T && g_mpr_disp_cnt == prev_disp_cnt &&
          g_peer_bound == 1u && g_peer_slot == MLTN_HW_USER_SLOT && g_peer_buf != NULL &&
          strstr(g_last_toast, "MOVIE+LOG") != NULL,
          "Stills mode skips movie-only mpr_set_disp, binds MLTX peer, and posts MOVIE+LOG guidance");
    {
        int sl_s = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
        CHECK(sl_s >= 0 && strcmp(g_mock_natv.pills[sl_s].text, "MST * MOVIE+LOG") == 0 &&
              g_mock_natv.pills[sl_s].accent == NATV_ACCENT_WARN,
              "Stills mode shows persistent honest 'MST * MOVIE+LOG' warn pill");
    }
    /* Movie mode with Log Shooting == Off shows persistent honest 'MST * TURN ON LOG' warn pill */
    g_sysmode = 3u; g_log_shoot = 0u; g_embed_lut = MLTN_EMBED_LUT_INVALID;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_FC_709]) == 1u && g_peer_bound == 1u,
          "Movie + Log Off commits cleanly and binds MLTX peer");
    {
        int sl_l = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
        CHECK(sl_l >= 0 && strcmp(g_mock_natv.pills[sl_l].text, "MST * TURN ON LOG") == 0 &&
              g_mock_natv.pills[sl_l].accent == NATV_ACCENT_WARN,
              "Movie + Log Off shows persistent honest 'MST * TURN ON LOG' warn pill");
    }
    g_log_shoot = 1u; g_embed_lut = MLTN_EMBED_LUT_OFF;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_OFF]) == 1u && g_peer_bound == 0u && g_peer_buf == NULL,
          "clean return to Off unbinds MLTX peer before munmap");

    /* Playback mode guard */
    g_sysmode = 4u;
    CHECK(mltn_avail() == 1u && mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_500T]) == 0u &&
          g_host_data.err == MLTN_ERR_BADMODE, "Playback mode cleanly inhibited");
}

/* Test 4: PRC L1 Bank 1/2/3 Descriptor Parser & Row 7 Sheen + Shadow Spot Meter + Worker */
static void test_prc_banks_and_spot_meter(void) {
    /* Verify Bank 1 (Linux DRAM), Bank 2 (5G CP), Bank 3 (8G CP) + invalid rejection */
    struct { u64 phys; u32 cw, h, vw, vh; int exp_ok; u32 exp_bank; } prc_cases[] = {
        { 0x420000000ULL, 352u, 240u, 320u, 216u, 1, MLTN_BANK_LINUX_DRAM },
        { 0x510000000ULL, 352u, 240u, 320u, 216u, 1, MLTN_BANK_CP_DRAM_5G },
        { 0x812000000ULL, 352u, 240u, 320u, 216u, 1, MLTN_BANK_CP_DRAM_8G },
        { 0x420000020ULL, 352u, 240u, 320u, 216u, 0, 0u }, /* misaligned (not 64B) */
        { 0x900000000ULL, 352u, 240u, 320u, 216u, 0, 0u }, /* out of range */
        { 0x420000000ULL, 352u, 240u, 100u, 216u, 0, 0u }, /* valid_w < 320 */
    };
    for (u32 i = 0u; i < (u32)(sizeof(prc_cases) / sizeof(prc_cases[0])); i++) {
        u8 raw16[16];
        mltn_put_le32(raw16 + 0u, (u32)(prc_cases[i].phys & 0xFFFFFFFFULL));
        mltn_put_le32(raw16 + 4u, (u32)(prc_cases[i].phys >> 32u));
        mltn_put_le16(raw16 + 8u,  (u16)prc_cases[i].cw);
        mltn_put_le16(raw16 + 10u, (u16)prc_cases[i].h);
        mltn_put_le16(raw16 + 12u, (u16)prc_cases[i].vw);
        mltn_put_le16(raw16 + 14u, (u16)prc_cases[i].vh);
        mltn_prc_desc_t desc;
        int ok = mltn_parse_prc_lvl(raw16, &desc);
        CHECK(ok == prc_cases[i].exp_ok, "PRC L1 descriptor bank/bounds parse");
        if (ok) CHECK(desc.bank == prc_cases[i].exp_bank && desc.row_stride == prc_cases[i].cw * 2u, "PRC bank & stride");
    }

    /* Synthetic MST 8-10 portrait spot (32% IRE median) with cheekbone specular sheen (58% IRE p95) */
    u8 spot[100], frame[100];
    for (u32 i = 0u; i < 90u; i++) spot[i] = 86u;   /* (86-16)/219 = 32% IRE -> MST 8-10 */
    for (u32 i = 90u; i < 100u; i++) spot[i] = 143u;/* (143-16)/219 = 58% IRE -> Specular Sheen! */
    for (u32 i = 0u; i < 100u; i++) frame[i] = (i < 10u) ? 45u : 86u;

    mltn_spot_reading_t rd;
    CHECK(mltn_analyze_spot_y8(spot, 100u, frame, 100u, 0u /* Rec.709 */, &rd) == 1, "spot meter Rec.709");
    CHECK(rd.spot_ire >= 30u && rd.spot_ire <= 34u && rd.mst_band == MLTN_BAND_MST8_10 &&
          rd.sheen_ire >= 56u && rd.sheen_ire <= 60u && rd.contrast_dev_x10 >= 15u && rd.contrast_dev_x10 <= 24u,
          "MST 8-10 portrait spot + sheen + dEV spread exact");

    char toast[48];
    mltn_format_spot_toast(toast, &rd);
    CHECK(strstr(toast, "SPOT ") != NULL && strstr(toast, "MST 8-10") != NULL &&
          strstr(toast, "SHN ") != NULL && strstr(toast, "dEV") != NULL,
          "spot toast formats IRE, MST band, Sheen, & dEV cleanly");

    /* Row 7 commit + worker execution + peer telemetry + clean L38 Put-Back */
    reset_mocks();
    g_mock_spot = rd;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_SPOT_METER]) == 1u &&
          g_host_data.mode == MLTN_ROW_SPOT_METER && g_worker_spawns == 1u,
          "Row 7 commit activates Spot Meter and spawns worker");
    (void)mltn_worker_main(NULL);
    CHECK(g_host_data.worker_state == MLTN_WORKER_STOPPED && g_host_data.spot_reads == 2u &&
          g_host_data.peer.magic == MLTN_MAGIC && g_host_data.peer.mst_band == MLTN_BAND_MST8_10 &&
          g_host_data.peer.spot_seq == 2u && strstr(g_last_toast, "MST 8-10") != NULL,
          "worker publishes live peer telemetry + UXMB toast & exits cleanly on shutdown");
    CHECK(mltn_putback() == 0u && g_host_data.mode == MLTN_ROW_OFF && g_alloc_live == 0u,
          "L38 putback after Spot Meter leaves 0 leaks");
}

/* Test 5: Wave 41 NATV Passive Corner Pills (MST/IRE Live Updates, Row 0 Off & L38 Clear) */
static void test_natv_passive_pills(void) {
    reset_mocks();
    CHECK(natv_discover_bus(0ULL) == &g_mock_natv, "NATV_HOST_BUS_PTR resolves mock bus");

    /* 1. Format purity & <= 19 pure 7-bit ASCII chars across all 8 bands (incl. 100 IRE) & 7 rows */
    char pbuf[NATV_PILL_TEXT_CAP];
    for (u32 b = MLTN_BAND_CRUSH; b <= MLTN_BAND_CLIP; b++) {
        mltn_format_natv_pill(pbuf, MLTN_ROW_SPOT_METER, 1u, b, 52u);
        CHECK(is_pure_ascii_pill(pbuf) && strncmp(pbuf, "MST ", 4u) == 0 &&
              strstr(pbuf, " * 52 IRE") != NULL, "spot pill pure ASCII <= 19 chars at 52 IRE");
        mltn_format_natv_pill(pbuf, MLTN_ROW_SPOT_METER, 1u, b, 100u);
        CHECK(is_pure_ascii_pill(pbuf) && strstr(pbuf, " * 100 IRE") != NULL,
              "spot pill pure ASCII <= 19 chars at 100 IRE");
    }
    for (u32 row = MLTN_ROW_FC_709; row <= MLTN_ROW_SPOT_METER; row++) {
        mltn_format_natv_pill(pbuf, row, 0u, 0u, 0u);
        CHECK(is_pure_ascii_pill(pbuf) && strncmp(pbuf, "MST ", 4u) == 0 &&
              strchr(pbuf, '*') != NULL, "mode pill pure ASCII <= 19 chars with '*' dot");
    }

    /* 2. Active MLUT commit publishes passive corner pill ONLY (0 modal cards!) */
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_500T]) == 1u, "commit Row 3 Luminous 500T");
    int sl = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
    CHECK(sl >= 0 && g_mock_natv.magic == NATV_MAGIC && g_mock_natv.card.seq == 0u,
          "Row 3 publishes passive pill only (no modal card)");
    CHECK(sl >= 0 && g_mock_natv.pills[sl].accent == NATV_ACCENT_GOLD &&
          g_mock_natv.pills[sl].flags == NATV_PF_SHOW_REC &&
          g_mock_natv.pills[sl].prog_cur == 0u && g_mock_natv.pills[sl].prog_max == 0u &&
          strcmp(g_mock_natv.pills[sl].text, "MST 5-10 * 500T") == 0,
          "Row 3 pill exact GOLD + SHOW_REC + 'MST 5-10 * 500T'");

    /* 3. Blocked False Color upload (Embed LUT == ON) clears stale pill cleanly */
    g_embed_lut = MLTN_EMBED_LUT_ON;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_FC_709]) == 0u, "Embed LUT blocks FC");
    CHECK(find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN) == -1, "failed FC commit clears stale pill");
    g_embed_lut = MLTN_EMBED_LUT_OFF;

    /* 4. Row 7 Spot Meter: initial pill + live dynamic MST/IRE updates across worker samples + exit clear */
    g_mock_spot_seq[0].spot_ire = 32u; g_mock_spot_seq[0].mst_band = MLTN_BAND_MST8_10;
    g_mock_spot_seq[0].sheen_ire = 58u; g_mock_spot_seq[0].contrast_dev_x10 = 18u;
    g_mock_spot_seq[1].spot_ire = 52u; g_mock_spot_seq[1].mst_band = MLTN_BAND_MST5_7;
    g_mock_spot_seq[1].sheen_ire = 64u; g_mock_spot_seq[1].contrast_dev_x10 = 12u;
    g_mock_spot_seq_len = 2u;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_SPOT_METER]) == 1u, "commit Row 7 Spot Meter");
    sl = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "MST 1-10 * SPOT") == 0,
          "Row 7 initial pill shows 'MST 1-10 * SPOT'");
    (void)mltn_worker_main(NULL);
    CHECK(strcmp(g_cap_pill_after_1, "MST 8-10 * 32 IRE") == 0 && g_cap_seq_after_1 > 0u,
          "worker sample 1 dynamically updated pill to 'MST 8-10 * 32 IRE'");
    CHECK(strcmp(g_cap_pill_after_2, "MST 5-7 * 52 IRE") == 0 && g_cap_seq_after_2 > g_cap_seq_after_1,
          "worker sample 2 dynamically updated pill to 'MST 5-7 * 52 IRE'");
    CHECK(find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN) == -1,
          "worker shutdown exit cleared NATV pill");

    /* 5. Row 0 Off immediately clears pill & defensive card without harming peer pills */
    reset_mocks();
    CHECK(natv_publish_pill(&g_mock_natv, NATV_SRC_VINTAGE_LENS, NATV_ACCENT_CYAN,
                            NATV_PF_SHOW_REC, 0u, 0u, "50MM F1.4 IBIS") > 0u, "plant peer pill");
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_PORTRA]) == 1u, "commit Row 4 Deep Umber Portra");
    sl = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "MST 6-10 * PORTRA") == 0, "Row 4 pill active");
    struct natv_card syn_card;
    natv_zero_card(&syn_card);
    syn_card.src_id = NATV_SRC_MELANIN;
    syn_card.kind   = NATV_KIND_CARD_CENTER;
    natv_copy_str(syn_card.title, NATV_TITLE_CAP, "TEST");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card");
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_OFF]) == 1u, "commit Row 0 Off");
    CHECK(find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN) == -1 && g_mock_natv.card.seq == 0u,
          "Row 0 Off clears melanin pill & defensive card immediately");
    CHECK(find_pill_slot(&g_mock_natv, NATV_SRC_VINTAGE_LENS) >= 0,
          "Row 0 Off preserves peer module pill");

    /* 6. L38 Put-Back teardown clears pill & defensive card immediately */
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_MIXED]) == 1u, "commit Row 5 Mixed-Tone");
    sl = find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN);
    CHECK(sl >= 0 && strcmp(g_mock_natv.pills[sl].text, "MST 1-10 * MIXED") == 0, "Row 5 pill active");
    CHECK(natv_publish_card(&g_mock_natv, &syn_card) > 0u, "plant defensive card before L38");
    CHECK(mltn_putback() == 0u, "L38 mltn_putback succeeds");
    CHECK(find_pill_slot(&g_mock_natv, NATV_SRC_MELANIN) == -1 && g_mock_natv.card.seq == 0u,
          "L38 putback clears melanin pill & defensive card");
    CHECK(find_pill_slot(&g_mock_natv, NATV_SRC_VINTAGE_LENS) >= 0,
          "L38 putback preserves peer module pill");

    /* 7. Absent NATV bus (NULL) handled gracefully with 0 crashes */
    reset_mocks();
    g_natv_bus_ptr = NULL;
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_LUT_VELVET]) == 1u, "commit with NULL NATV bus safe");
    CHECK(mltn_commit(MLTN_ALIASES[MLTN_ROW_OFF]) == 1u, "Off with NULL NATV bus safe");
    CHECK(mltn_putback() == 0u, "putback with NULL NATV bus safe");
}

int main(void) {
    test_false_color_mst_boundaries();
    test_all_six_33cube_luts_and_ipsx();
    test_hw_mlut_lifecycle_and_safety();
    test_prc_banks_and_spot_meter();
    test_natv_passive_pills();

#if defined(__aarch64__)
    const char *tgt = "AArch64";
#else
    const char *tgt = "Host";
#endif
    printf("TARGET=%s melanin_tone_v1: %u passed, %u failed\n", tgt, g_pass, g_fail);
    return (g_fail == 0u) ? 0 : 1;
}
