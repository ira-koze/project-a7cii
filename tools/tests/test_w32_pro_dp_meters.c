/*
 * test_w32_pro_dp_meters.c — Comprehensive Host x86_64 + WSL2 QEMU AArch64 Pure-C Test Suite
 *                            for Wave 32 Pioneer #2:
 *                              1. dp_light_meter_core.{h,c}  (Dual-Spot Key/Fill Ratio + 123-deg Skin Tint)
 *                              2. ref_storyboard_core.{h,c}  ('.CLGR' Streaming Loader + Sobel Cyan Ghost)
 *                              3. vfx_metadata_core.{h,c}    (Cooke /i + ARRI LDS-2 VFX Sidecar Core)
 *
 * Compiles cleanly under GCC & Clang `-O2 -Wall -Wextra -Werror` on x86_64 and AArch64!
 */
#define HOST_TEST 1

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dp_light_meter_core.h"
#include "ref_storyboard_core.h"
#include "vfx_metadata_core.h"

static uint32_t g_pass = 0u;
static uint32_t g_fail = 0u;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        g_fail++; \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
    } \
} while (0)

static int i32_abs(int32_t v) { return (v < 0) ? -v : v; }

static void fill_uyvy_frame(uint8_t *buf, uint32_t w, uint32_t h, uint32_t stride,
                            uint8_t y, uint8_t cb, uint8_t cr) {
    for (uint32_t r = 0u; r < h; ++r) {
        uint8_t *row = buf + r * stride;
        for (uint32_t x = 0u; x < w; x += 2u) {
            row[x * 2u + 0u] = cb;
            row[x * 2u + 1u] = y;
            row[x * 2u + 2u] = cr;
            row[x * 2u + 3u] = y;
        }
    }
}

/* =========================================================================
 * Suite 1: DP Light Meter — S-Log3 / Rec.709 IRE, EV, Dual-Spot Ratios
 * ========================================================================= */
static void test_dp_light_meter_math(void) {
    /* 1. Exact IRE conversion */
    CHECK(dp_y8_q8_to_ire_x10(0u) == 0u, "Y=0 -> 0.0% IRE");
    CHECK(dp_y8_q8_to_ire_x10(16u * 256u) == 0u, "Y=16 -> 0.0% IRE");
    CHECK(dp_y8_q8_to_ire_x10(235u * 256u) == 1000u, "Y=235 -> 100.0% IRE");
    CHECK(dp_y8_q8_to_ire_x10(255u * 256u) == 1090u, "Y=255 -> 109.0% IRE");
    CHECK(i32_abs((int32_t)dp_y8_q8_to_ire_x10(106u * 256u) - 411) <= 1, "Y=106 -> ~41.1% IRE");

    /* 2. Exact 18% middle gray anchors: S-Log3 41.0% IRE == 0.00 EV, Rec.709 45.0% IRE == 0.00 EV */
    int32_t slog3_mid = dp_ire_x10_to_ev_q16(410u, DP_GAMMA_SLOG3);
    int32_t r709_mid  = dp_ire_x10_to_ev_q16(450u, DP_GAMMA_REC709);
    CHECK(i32_abs(slog3_mid) <= 655, "S-Log3 41.0% IRE within 0.01 EV of 0.0 EV");
    CHECK(i32_abs(r709_mid)  <= 655, "Rec.709 45.0% IRE within 0.01 EV of 0.0 EV");

    /* 3. Monotonicity across full 0..255 luma range for both transfer curves */
    for (uint32_t y = 0u; y < 255u; ++y) {
        CHECK(dp_y8_q8_to_ev_q16(y << 8u, DP_GAMMA_SLOG3) <=
              dp_y8_q8_to_ev_q16((y + 1u) << 8u, DP_GAMMA_SLOG3), "S-Log3 EV monotonic");
        CHECK(dp_y8_q8_to_ev_q16(y << 8u, DP_GAMMA_REC709) <=
              dp_y8_q8_to_ev_q16((y + 1u) << 8u, DP_GAMMA_REC709), "Rec.709 EV monotonic");
    }

    /* 4. Exact pow2 fixed-point precision (1.0:1, 2.0:1, 4.0:1, 8.0:1, 16.0:1, half stops) */
    CHECK(dp_pow2_q16(0) == 65536u, "2^0 == 1.0000");
    CHECK(dp_pow2_q16(65536) == 131072u, "2^1 == 2.0000");
    CHECK(dp_pow2_q16(2 * 65536) == 262144u, "2^2 == 4.0000");
    CHECK(dp_pow2_q16(3 * 65536) == 524288u, "2^3 == 8.0000");
    CHECK(dp_pow2_q16(4 * 65536) == 1048576u, "2^4 == 16.0000");
    CHECK(dp_pow2_q16(-65536) == 32768u, "2^-1 == 0.5000");
    /* 2^0.5 = 1.4142135 -> 92682 in Q16 */
    CHECK(i32_abs((int32_t)dp_pow2_q16(32768) - 92682) <= 2, "2^0.5 within 2 Q16 LSBs");

    /* 5. UYVY8 16x16 Dual-Spot A/B sampling: 2.0:1, 4.0:1, 8.0:1 in S-Log3 + outlier median test */
    static uint8_t uyvy[320u * 180u * 2u];
    const uint32_t stride = 320u * 2u;
    dp_spot_sample_t spot_fill, spot_key;
    dp_ratio_result_t ratio;

    /* Fill = S-Log3 41% IRE (Y=106), Key = +1 EV (Y=125), +2 EV (Y=144), +3 EV (Y=164) */
    fill_uyvy_frame(uyvy, 320u, 180u, stride, 106u, 128u, 128u);
    /* Inject 6 bright specular glint outliers inside center 16x16 to prove median rejects them! */
    for (uint32_t k = 0u; k < 6u; ++k) {
        uyvy[(82u + k) * stride + (152u + k * 2u) * 2u + 1u] = 250u;
    }
    CHECK(dp_meter_sample_uyvy_patch(uyvy, 320u, 180u, stride, 160u, 90u, DP_GAMMA_SLOG3, 1u, &spot_fill) == 1,
          "Sample Fill patch (median)");
    CHECK(spot_fill.median_y_q8 == 106u * 256u, "Median rejects 6 specular glint outliers cleanly");
    CHECK(spot_fill.ire_pct == 41u, "Fill S-Log3 middle gray == 41% IRE");
    CHECK(spot_fill.ev_x10 == 0, "Fill S-Log3 middle gray == 0.0 EV");
    CHECK(spot_fill.clip == 1u, "Peak specular glint Y=250 flags peak clip");

    /* Clean Fill (no glints) */
    fill_uyvy_frame(uyvy, 320u, 180u, stride, 106u, 128u, 128u);
    CHECK(dp_meter_sample_uyvy_patch(uyvy, 320u, 180u, stride, 160u, 90u, DP_GAMMA_SLOG3, 1u, &spot_fill) == 1,
          "Sample clean Fill patch");
    CHECK(spot_fill.clip == 0u, "Clean Fill not clipping");

    /* +1.0 EV -> 2.0:1 */
    fill_uyvy_frame(uyvy, 320u, 180u, stride, 125u, 128u, 128u);
    CHECK(dp_meter_sample_uyvy_patch(uyvy, 320u, 180u, stride, 160u, 90u, DP_GAMMA_SLOG3, 1u, &spot_key) == 1,
          "Sample +1 EV Key patch");
    CHECK(dp_meter_compute_ratio(&spot_key, &spot_fill, &ratio) == 1, "Compute 2:1 ratio");
    CHECK(i32_abs(ratio.delta_ev_x10 - 10) <= 1, "+1.0 EV delta check");
    CHECK(i32_abs((int32_t)ratio.ratio_x10 - 20) <= 1, "2.0:1 ratio check");

    /* +2.0 EV -> 4.0:1 */
    fill_uyvy_frame(uyvy, 320u, 180u, stride, 144u, 128u, 128u);
    CHECK(dp_meter_sample_uyvy_patch(uyvy, 320u, 180u, stride, 160u, 90u, DP_GAMMA_SLOG3, 1u, &spot_key) == 1,
          "Sample +2 EV Key patch");
    CHECK(dp_meter_compute_ratio(&spot_key, &spot_fill, &ratio) == 1, "Compute 4:1 ratio");
    CHECK(ratio.delta_ev_x10 == 20, "+2.0 EV exact delta check");
    CHECK(ratio.ratio_x10 == 40u, "4.0:1 exact ratio check");
    CHECK(strstr(ratio.hud_text, "4.0:1 (+2.0 EV)") != NULL, "HUD string contains 4.0:1 (+2.0 EV)");

    /* +3.0 EV -> 8.0:1 */
    fill_uyvy_frame(uyvy, 320u, 180u, stride, 164u, 128u, 128u);
    CHECK(dp_meter_sample_uyvy_patch(uyvy, 320u, 180u, stride, 160u, 90u, DP_GAMMA_SLOG3, 1u, &spot_key) == 1,
          "Sample +3 EV Key patch");
    CHECK(dp_meter_compute_ratio(&spot_key, &spot_fill, &ratio) == 1, "Compute 8:1 ratio");
    CHECK(i32_abs(ratio.delta_ev_x10 - 30) <= 1, "+3.0 EV delta check");
    CHECK(i32_abs((int32_t)ratio.ratio_x10 - 80) <= 2, "8.0:1 ratio check");

    /* Reversed polarity (Fill brighter than Key -> negative EV, positive contrast ratio) */
    CHECK(dp_meter_compute_ratio(&spot_fill, &spot_key, &ratio) == 1, "Compute reversed ratio");
    CHECK(ratio.key_is_a == 0u && ratio.delta_ev_x10 < 0 && ratio.ratio_x10 >= 78u,
          "Reversed ratio preserves positive contrast magnitude & negative EV");
}

/* =========================================================================
 * Suite 2: 123-deg Skin-Tone & LED Green/Magenta Tint Meter
 * ========================================================================= */
static void test_skin_tone_tint_meter(void) {
    /* 1. Quadrant checks on integer atan2 */
    CHECK(dp_atan2_deg_x10(0, 1000) == 0, "atan2(0, +) == 0.0 deg");
    CHECK(dp_atan2_deg_x10(1000, 1000) == 450, "atan2(+, +) == 45.0 deg");
    CHECK(dp_atan2_deg_x10(1000, 0) == 900, "atan2(+, 0) == 90.0 deg");
    CHECK(dp_atan2_deg_x10(1000, -1000) == 1350, "atan2(+, -) == 135.0 deg");
    CHECK(dp_atan2_deg_x10(0, -1000) == 1800, "atan2(0, -) == 180.0 deg");
    CHECK(dp_atan2_deg_x10(-1000, 1000) == -450, "atan2(-, +) == -45.0 deg");
    CHECK(dp_atan2_deg_x10(-1000, -1000) == -1350, "atan2(-, -) == -135.0 deg");
    CHECK(i32_abs(dp_atan2_deg_x10(27482, -17847) - 1230) <= 1, "atan2(sin123, cos123) == 123.0 deg");

    dp_skin_tint_t sk;

    /* 2. Exact 123.0-deg skin tone (radius = 25 codes: u = -13.616, v = +20.967) */
    dp_meter_analyze_skin_tint((128 * 256) - 3486, (128 * 256) + 5368, &sk);
    CHECK(sk.tint_class == (uint32_t)DP_TINT_SKIN_OK, "Exact 123 deg -> SKIN OK");
    CHECK(i32_abs(sk.angle_err_x10) <= 1, "Exact 123 deg error <= 0.1 deg");
    CHECK(strstr(sk.hud_text, "SKIN OK") != NULL, "HUD says SKIN OK");

    /* 3. Skin tone at 123.4 deg (+0.4 deg subtle warm/green edge -> still SKIN OK (+0.4`)) */
    /* cos(123.4) = -0.55048 * 25 * 256 = -3523; sin(123.4) = +0.83485 * 25 * 256 = +5343 */
    dp_meter_analyze_skin_tint((128 * 256) - 3523, (128 * 256) + 5343, &sk);
    CHECK(sk.tint_class == (uint32_t)DP_TINT_SKIN_OK, "+0.4 deg -> SKIN OK");
    CHECK(sk.angle_err_x10 == 4, "Exact +0.4 deg angle_err_x10 == 4");
    CHECK(strcmp(sk.hud_text, "SKIN OK (+0.4`)") == 0, "Exact SKIN OK (+0.4`) text");

    /* 4. Cheap LED green spike (+10.0 deg -> 133.0 deg): cos(133) = -0.6820, sin(133) = +0.7314 */
    dp_meter_analyze_skin_tint((128 * 256) - 4365, (128 * 256) + 4681, &sk);
    CHECK(sk.tint_class == (uint32_t)DP_TINT_SHIFT_GREEN, "+10 deg LED green spike detected");
    CHECK(i32_abs(sk.angle_err_x10 - 100) <= 2, "+10.0 deg angle error accurate");
    CHECK(sk.gm_steps == 2u, "+10 deg -> +2M step");
    CHECK(strcmp(sk.hud_text, "SHIFT GREEN -> +2M") == 0, "Exact SHIFT GREEN -> +2M text");

    /* 5. Magenta LED cast (-10.0 deg -> 113.0 deg): cos(113) = -0.3907, sin(113) = +0.9205 */
    dp_meter_analyze_skin_tint((128 * 256) - 2501, (128 * 256) + 5891, &sk);
    CHECK(sk.tint_class == (uint32_t)DP_TINT_SHIFT_MAGENTA, "-10 deg magenta cast detected");
    CHECK(i32_abs(sk.angle_err_x10 - (-100)) <= 2, "-10.0 deg angle error accurate");
    CHECK(sk.gm_steps == 2u, "-10 deg -> +2G step");
    CHECK(strcmp(sk.hud_text, "SHIFT MAGENTA -> +2G") == 0, "Exact SHIFT MAGENTA -> +2G text");

    /* 6. Neutral gray card -> LOW SAT (NEUTRAL) */
    dp_meter_analyze_skin_tint(128 * 256 + 120, 128 * 256 - 90, &sk);
    CHECK(sk.tint_class == (uint32_t)DP_TINT_LOW_SAT, "Neutral gray -> LOW SAT");
    CHECK(strcmp(sk.hud_text, "LOW SAT (NEUTRAL)") == 0, "Exact LOW SAT (NEUTRAL) text");
}

/* =========================================================================
 * Suite 3: Storyboard '.CLGR' Loader, CRC-32 Rejection & Compositor
 * ========================================================================= */
static void test_ref_storyboard_core(void) {
    /* 1. Standard IEEE 802.3 CRC-32 test vector ("123456789" -> 0xCBF43926) */
    static const uint8_t tv[9] = { '1','2','3','4','5','6','7','8','9' };
    CHECK(ref_crc32(tv, 9u) == 0xCBF43926u, "IEEE 802.3 CRC-32 check vector 0xCBF43926");

    /* 2. Filename & path traversal validation */
    char path[128];
    CHECK(ref_format_slot_path(1u, "/mnt/sd", path) == REF_ERR_OK, "Slot 1 valid");
    CHECK(strcmp(path, "/mnt/sd/PRIVATE/CINEMALAB/REF_01.CLG") == 0, "Exact REF_01.CLG path");
    CHECK(ref_format_slot_path(4u, "/mnt/sd/", path) == REF_ERR_OK, "Slot 4 trailing slash normalized");
    CHECK(strcmp(path, "/mnt/sd/PRIVATE/CINEMALAB/REF_04.CLG") == 0, "Exact REF_04.CLG path");
    CHECK(ref_format_slot_path(0u, "/mnt/sd", path) == REF_ERR_BAD_SLOT, "Slot 0 rejected");
    CHECK(ref_format_slot_path(5u, "/mnt/sd", path) == REF_ERR_BAD_SLOT, "Slot 5 rejected");
    CHECK(ref_format_slot_path(1u, "/mnt/sd/../etc", path) == REF_ERR_BAD_PATH, "Traversal '..' rejected");
    CHECK(ref_format_slot_path(1u, "C:\\evil", path) == REF_ERR_BAD_PATH, "Backslash root rejected");

    CHECK(ref_validate_rel_filename("REF_01.CLG") == 1, "REF_01.CLG valid");
    CHECK(ref_validate_rel_filename("../REF_01.CLG") == 0, "../ traversal rejected");
    CHECK(ref_validate_rel_filename("a/REF_01.CLG") == 0, "slash in filename rejected");
    CHECK(ref_validate_rel_filename("REF_01.EXE") == 0, "non-.CLG extension rejected");
    CHECK(ref_validate_rel_filename(".CLG") == 0, "leading dot rejected");

    /* 3. Build a synthetic 320x180 RGBA4444 .CLGR in memory and stream-load in odd chunks */
    static uint8_t clg_buf[REF_CLGR_HDR_BYTES + 320u * 180u * 2u + 16u];
    const uint32_t pay_len = 320u * 180u * 2u;
    uint8_t *pay = clg_buf + REF_CLGR_HDR_BYTES;
    for (uint32_t y = 0u; y < 180u; ++y) {
        for (uint32_t x = 0u; x < 320u; ++x) {
            /* High-contrast geometric box in center so Sobel detects strong edges */
            int in_box = (x >= 100u && x <= 220u && y >= 40u && y <= 140u);
            uint16_t px = in_box ? 0xEEEFu : 0x112Fu;
            uint32_t o = (y * 320u + x) * 2u;
            pay[o]     = (uint8_t)(px & 0xFFu);
            pay[o + 1] = (uint8_t)((px >> 8u) & 0xFFu);
        }
    }

    ref_clgr_hdr_t h;
    memset(&h, 0, sizeof(h));
    h.magic         = REF_CLGR_MAGIC;
    h.version       = REF_CLGR_VERSION;
    h.format        = (uint16_t)REF_FMT_RGBA4444_320x180;
    h.width         = 320u;
    h.height        = 180u;
    h.payload_bytes = pay_len;
    h.payload_crc32 = ref_crc32(pay, pay_len);
    memcpy(h.title, "SCENE04", 7u);
    CHECK(ref_pack_header(&h, clg_buf) == REF_ERR_OK, "Pack valid RGBA4444 header");

    static ref_storyboard_ctx_t ctx;
    ref_stream_init(&ctx);
    uint32_t total = REF_CLGR_HDR_BYTES + pay_len;
    static const uint32_t chunks[6] = { 1u, 7u, 13u, 31u, 509u, 2048u };
    uint32_t pos = 0u, ci = 0u;
    ref_err_t err = REF_ERR_OK;
    while (pos < total) {
        uint32_t n = chunks[ci % 6u];
        if (pos + n > total) n = total - pos;
        err = ref_stream_feed(&ctx, clg_buf + pos, n);
        if (err != REF_ERR_OK) break;
        pos += n;
        ci++;
    }
    CHECK(err == REF_ERR_OK, "Streaming feed odd chunks OK");
    CHECK(ref_stream_finish(&ctx) == REF_ERR_OK, "Streaming finish CRC-32 PASS");
    CHECK(ctx.loaded == 1u && strcmp(ctx.hdr.title, "SCENE04") == 0, "Context loaded with title SCENE04");

    /* 4. Reject EVERY corruption / tamper / oversize / truncation attack cleanly */
    clg_buf[0] ^= 0x01u;
    CHECK(ref_load_buffer(&ctx, clg_buf, total) == REF_ERR_BAD_MAGIC, "Corrupt magic rejected");
    clg_buf[0] ^= 0x01u;

    clg_buf[4] = 99u;
    CHECK(ref_load_buffer(&ctx, clg_buf, total) == REF_ERR_BAD_VERSION, "Bad version rejected");
    clg_buf[4] = 1u;

    clg_buf[6] = 9u;
    CHECK(ref_load_buffer(&ctx, clg_buf, total) == REF_ERR_BAD_FORMAT, "Bad format rejected");
    clg_buf[6] = 0u;

    clg_buf[8] = 0x41u; /* width=321 invalid */
    CHECK(ref_load_buffer(&ctx, clg_buf, total) == REF_ERR_BAD_DIMS, "Bad dims rejected");
    clg_buf[8] = 0x40u;

    clg_buf[24] ^= 0x01u; /* flip 1 bit in title -> header CRC mismatch */
    CHECK(ref_load_buffer(&ctx, clg_buf, total) == REF_ERR_HEADER_CRC, "Header CRC mismatch rejected");
    clg_buf[24] ^= 0x01u;

    pay[12345] ^= 0x80u; /* flip 1 bit in payload -> payload CRC mismatch */
    CHECK(ref_load_buffer(&ctx, clg_buf, total) == REF_ERR_PAYLOAD_CRC, "Payload CRC mismatch rejected");
    pay[12345] ^= 0x80u;

    CHECK(ref_load_buffer(&ctx, clg_buf, total - 1u) == REF_ERR_TRUNCATED, "Truncated payload rejected");
    CHECK(ref_load_buffer(&ctx, clg_buf, 16u) == REF_ERR_TRUNCATED, "Truncated header rejected");
    CHECK(ref_load_buffer(&ctx, clg_buf, total + 1u) == REF_ERR_OVERSIZED, "Trailing extra byte rejected");
    CHECK(ref_load_buffer(&ctx, clg_buf, REF_CLGR_MAX_FILE_BYTES + 1u) == REF_ERR_OVERSIZED,
          "File > 120 KiB rejected");

    /* Re-load valid buffer & test all 4 compositing modes + Porter-Duff UNDER + 0 px bar overlap! */
    CHECK(ref_load_buffer(&ctx, clg_buf, total) == REF_ERR_OK, "Reload valid buffer");
    ctx.slot = 1u;

    static uint16_t fb16[640u * 480u];
    static uint32_t fb32[640u * 480u];
    ref_render_stats_t rstats;

    /* Pre-populate simulated opaque Sony HUD pixels inside safe zone & top/bottom bars */
    memset(fb16, 0, sizeof(fb16));
    fb16[10u * 640u + 100u]  = 0xFFFFu; /* Sony top bar */
    fb16[450u * 640u + 100u] = 0xFFFFu; /* Sony bottom bar */
    fb16[200u * 640u + 200u] = 0xF00Fu; /* Opaque Sony reticle inside active area */

    ref_storyboard_render_offbmp(fb16, 640u, 480u, 640u, 1u, &ctx, REF_MODE_SPLIT_WIPE_50, 0u, 0u, &rstats);
    CHECK(rstats.top_bar_px == 0u && rstats.bot_bar_px == 0u, "Split-Wipe 0 px Sony bar overlap");
    CHECK(fb16[200u * 640u + 200u] == 0xF00Fu, "Porter-Duff UNDER preserves opaque Sony HUD pixel");
    CHECK(fb16[200u * 640u + 319u] == REF_DIVIDER_RGBA4444 &&
          fb16[200u * 640u + 320u] == REF_DIVIDER_RGBA4444, "Split-Wipe 2 px gold hairline exact");
    CHECK(fb16[200u * 640u + 400u] == 0x0000u, "Split-Wipe right half 100% transparent");

    /* Sobel Cyan Edge-Contour on RGBA4444 & ABGR8888 */
    memset(fb16, 0, sizeof(fb16));
    memset(fb32, 0, sizeof(fb32));
    fb32[200u * 640u + 200u] = 0xFF0000FFu; /* Opaque red ABGR8888 HUD pixel */
    ref_storyboard_render_offbmp(fb16, 640u, 480u, 640u, 1u, &ctx, REF_MODE_SOBEL_CYAN, 0u, 1u, &rstats);
    CHECK(rstats.edge_px > 200u, "Sobel Cyan detects box contour edges");
    CHECK(rstats.top_bar_px == 0u && rstats.bot_bar_px == 0u, "Sobel Cyan 0 px Sony bar overlap");
    /* Verify directly on raw framebuffer that y < 48 and y >= 432 are 100% zero! */
    uint32_t leak_top = 0u, leak_bot = 0u;
    for (uint32_t y = 0u; y < 48u; ++y)
        for (uint32_t x = 0u; x < 640u; ++x)
            if (fb16[y * 640u + x] != 0u) leak_top++;
    for (uint32_t y = 432u; y < 480u; ++y)
        for (uint32_t x = 0u; x < 640u; ++x)
            if (fb16[y * 640u + x] != 0u) leak_bot++;
    CHECK(leak_top == 0u && leak_bot == 0u, "Raw RGBA4444 scan confirms 0 px on Sony bars");

    ref_storyboard_render_offbmp(fb32, 640u, 480u, 640u, 2u, &ctx, REF_MODE_ONION_25, 0u, 0u, &rstats);
    CHECK(fb32[200u * 640u + 200u] == 0xFF0000FFu, "ABGR8888 Porter-Duff UNDER preserves opaque HUD");
    CHECK(rstats.drawn_px == 640u * 360u, "Onion-25 covers exact 640x360 active 16:9 frame");
}

/* =========================================================================
 * Suite 4: Cooke /i + ARRI LDS-2 Style VFX Sidecar Core
 * ========================================================================= */
static void test_vfx_metadata_core(void) {
    /* 1. Sanitization & safe path building */
    char stem[VFX_CLIP_STEM_MAX];
    char path[VFX_PATH_MAX];
    vfx_sanitize_clip_stem("../../PRIVATE/M4ROOT/CLIP/C0042.MP4", stem);
    CHECK(strcmp(stem, "C0042") == 0, "Sanitize clip stem strips dirs & ext");
    vfx_sanitize_clip_stem("../../..///", stem);
    CHECK(strcmp(stem, "CLIP_0001") == 0, "Invalid stem falls back cleanly to CLIP_0001");
    CHECK(vfx_format_sd_path("/mnt/sd", "C0042", 0, path) == 1, "Format JSON SD path");
    CHECK(strcmp(path, "/mnt/sd/PRIVATE/CINEMALAB/C0042_VFX.JSON") == 0, "Exact CINEMALAB JSON path");
    CHECK(vfx_format_sd_path("/mnt/sd", "C0042", 1, path) == 1, "Format CSV SD path");
    CHECK(strcmp(path, "/mnt/sd/PRIVATE/CINEMALAB/C0042_VFX.CSV") == 0, "Exact CINEMALAB CSV path");
    CHECK(vfx_format_sd_path("/mnt/sd/../etc", "C0042", 0, path) == 0, "Traversal SD root rejected");

    /* 2. Shutter angle integer math & IMX710 gate dimensions */
    CHECK(vfx_shutter_to_deg_x10(1u, 48u, 24000u) == 1800u, "1/48 @ 24p == 180.0 deg");
    CHECK(vfx_shutter_to_deg_x10(1u, 96u, 24000u) == 900u,  "1/96 @ 24p == 90.0 deg");
    CHECK(vfx_shutter_to_deg_x10(1u, 50u, 25000u) == 1800u, "1/50 @ 25p == 180.0 deg");
    CHECK(vfx_shutter_to_deg_x10(1u, 48u, 23976u) == 1798u, "1/48 @ 23.976p == 179.8 deg");

    uint32_t sw = 0u, sh = 0u;
    vfx_og_sensor_dims_x10((uint8_t)VFX_OG_3_2, &sw, &sh);
    CHECK(sw == 356u && sh == 238u, "IMX710 3:2 Open Gate == 35.6 x 23.8 mm");

    /* 3. SMPTE TC advance (24p & 29.97 drop-frame minute skip!) */
    uint8_t hh = 0u, mm = 0u, ss = 59u, ff = 29u;
    vfx_tc_advance(&hh, &mm, &ss, &ff, 30u, 1u);
    CHECK(hh == 0u && mm == 1u && ss == 0u && ff == 2u, "29.97 DF skips 00:01:00;00..01 -> ;02");
    hh = 0u; mm = 9u; ss = 59u; ff = 29u;
    vfx_tc_advance(&hh, &mm, &ss, &ff, 30u, 1u);
    CHECK(hh == 0u && mm == 10u && ss == 0u && ff == 0u, "29.97 DF keeps 10th minute 00:10:00;00");

    /* 4. Circular ring wraparound & overflow drop counter */
    static vfx_ring_t ring;
    vfx_ring_init(&ring, "C0042", 23976u, (uint8_t)VFX_OG_3_2, 133u);
    for (uint32_t i = 0u; i < 300u; ++i) {
        vfx_frame_t f;
        memset(&f, 0, sizeof(f));
        f.frame_idx       = i;
        f.focal_mm_x10    = 500u;
        f.focus_mm        = 1500u + i * 10u;
        f.fstop_x10       = 28u;
        f.pitch_deg_x10   = -24;
        f.roll_deg_x10    = 3;
        f.shutter_deg_x10 = 1800u;
        f.og_mode         = (uint8_t)VFX_OG_3_2;
        f.dsq_ratio_x100  = 133u;
        vfx_ring_push(&ring, &f);
    }
    CHECK(ring.count == VFX_RING_CAP, "Ring saturates cleanly at VFX_RING_CAP=256");
    CHECK(ring.dropped == 44u && ring.total_pushed == 300u, "Ring tracks 44 dropped / 300 total");
    vfx_frame_t oldest;
    CHECK(vfx_ring_peek(&ring, 0u, &oldest) == 1 && oldest.frame_idx == 44u, "Oldest retained frame == 44");

    /* 5. JSON & CSV formatting check */
    vfx_ring_init(&ring, "C0042", 23976u, (uint8_t)VFX_OG_3_2, 133u);
    hh = 1u; mm = 0u; ss = 0u; ff = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        vfx_frame_t f;
        memset(&f, 0, sizeof(f));
        f.frame_idx       = i;
        f.focal_mm_x10    = 500u;
        f.focus_mm        = 1850u + i * 125u;
        f.fstop_x10       = 28u;
        f.pitch_deg_x10   = (int16_t)(-24 + (int32_t)i * 2);
        f.roll_deg_x10    = (int16_t)(3 - (int32_t)i);
        f.shutter_deg_x10 = 1800u;
        f.og_mode         = (uint8_t)VFX_OG_3_2;
        f.dsq_ratio_x100  = 133u;
        f.tc_hh = hh; f.tc_mm = mm; f.tc_ss = ss; f.tc_ff = ff; f.tc_drop = 0u;
        vfx_ring_push(&ring, &f);
        vfx_tc_advance(&hh, &mm, &ss, &ff, 24u, 0u);
    }

    static char jbuf[4096];
    static char cbuf[2048];
    uint32_t jlen = vfx_format_json_doc(jbuf, sizeof(jbuf), &ring);
    uint32_t clen = vfx_format_csv_doc(cbuf, sizeof(cbuf), &ring);
    CHECK(jlen > 200u && strstr(jbuf, "\"schema\": \"a7cii.vfx.v1\"") != NULL, "Valid a7cii.vfx.v1 JSON header");
    CHECK(strstr(jbuf, "\"privacy_redacted\": true") != NULL, "JSON privacy_redacted true");
    CHECK(strstr(jbuf, "\"focus_m\": 1.850") != NULL && strstr(jbuf, "\"focus_mm\": 1850") != NULL,
          "JSON emits both decimal focus_m & integer focus_mm");
    CHECK(strstr(jbuf, "\"smpte_tc\": \"01:00:00:03\"") != NULL, "JSON frame 3 TC exact");
    CHECK(clen > 100u && strstr(cbuf, VFX_CSV_HEADER) == cbuf, "Valid 10-column VFX CSV header");
}

/* =========================================================================
 * Artifact Dump Mode (--dump-artifacts <dir> [--clg-in <path>])
 * Produces real ARM64 640x480 RGBA4444 framebuffers, oracle tables, & VFX sidecars!
 * ========================================================================= */
static int write_bin_file(const char *dir, const char *name, const void *buf, size_t len) {
    char full[512];
    snprintf(full, sizeof(full), "%s/%s", dir, name);
    FILE *fp = fopen(full, "wb");
    if (!fp) return 0;
    size_t w = fwrite(buf, 1u, len, fp);
    fclose(fp);
    return (w == len) ? 1 : 0;
}

static void dump_verification_artifacts(const char *dump_dir, const char *clg_in_path) {
    /* 1. Dump exact C fixed-point oracle arrays so Python IEEE-64 judge verifies precision */
    static char oracle_buf[65536];
    size_t op = 0u;
    op += (size_t)snprintf(oracle_buf + op, sizeof(oracle_buf) - op, "{\n  \"slog3_ev_q16\": [");
    for (uint32_t y = 0u; y < 256u; ++y) {
        op += (size_t)snprintf(oracle_buf + op, sizeof(oracle_buf) - op, "%s%d",
                               y ? "," : "", (int)dp_y8_q8_to_ev_q16(y << 8u, DP_GAMMA_SLOG3));
    }
    op += (size_t)snprintf(oracle_buf + op, sizeof(oracle_buf) - op, "],\n  \"rec709_ev_q16\": [");
    for (uint32_t y = 0u; y < 256u; ++y) {
        op += (size_t)snprintf(oracle_buf + op, sizeof(oracle_buf) - op, "%s%d",
                               y ? "," : "", (int)dp_y8_q8_to_ev_q16(y << 8u, DP_GAMMA_REC709));
    }
    op += (size_t)snprintf(oracle_buf + op, sizeof(oracle_buf) - op, "],\n  \"pow2_samples\": [");
    for (int32_t k = 0; k <= 40; ++k) {
        int32_t ev_q16 = (k * 65536) / 10; /* 0.0 .. 4.0 EV in 0.1 EV steps */
        op += (size_t)snprintf(oracle_buf + op, sizeof(oracle_buf) - op, "%s[%d,%u]",
                               k ? "," : "", (int)ev_q16, (unsigned)dp_pow2_q16(ev_q16));
    }
    op += (size_t)snprintf(oracle_buf + op, sizeof(oracle_buf) - op, "]\n}\n");
    CHECK(write_bin_file(dump_dir, "dp_oracle_dump.json", oracle_buf, op) == 1, "Write dp_oracle_dump.json");

    /* 2. Render Real ARM64 640x480 RGBA4444 Proof #1: DP Light Meter HUD (4.0:1 +2.0 EV & SKIN OK +0.4`) */
    static uint8_t uyvy[320u * 180u * 2u];
    const uint32_t stride = 320u * 2u;
    dp_meter_state_t st;
    memset(&st, 0, sizeof(st));
    st.curve = (uint32_t)DP_GAMMA_SLOG3;
    st.show_vector = 1u;

    /* Lock Spot A (Key = 58% IRE / +2.0 EV) */
    fill_uyvy_frame(uyvy, 320u, 180u, stride, 144u, 114u, 149u);
    CHECK(dp_meter_update_live(&st, uyvy, 320u, 180u, stride, 1u) == 1, "Update live Key");
    dp_meter_lock_spot_a(&st);

    /* Lock Spot B (Fill = 41% IRE / 0.0 EV) */
    fill_uyvy_frame(uyvy, 320u, 180u, stride, 106u, 114u, 149u);
    CHECK(dp_meter_update_live(&st, uyvy, 320u, 180u, stride, 1u) == 1, "Update live Fill");
    dp_meter_lock_spot_b(&st);

    /* Live skin reading aligned at 123.4 deg (+0.4 deg -> SKIN OK (+0.4`)) */
    dp_meter_analyze_skin_tint((128 * 256) - 3523, (128 * 256) + 5343, &st.skin);
    CHECK(st.ratio.valid == 1u && st.ratio.ratio_x10 == 40u && st.ratio.delta_ev_x10 == 20,
          "Render proof #1 has exact 4.0:1 (+2.0 EV)");
    CHECK(strcmp(st.skin.hud_text, "SKIN OK (+0.4`)") == 0, "Render proof #1 has SKIN OK (+0.4`)");

    static uint16_t fb_dp[640u * 480u];
    memset(fb_dp, 0, sizeof(fb_dp));
    dp_meter_draw_hud_offbmp(fb_dp, 640u, 480u, 640u, 1u, &st);
    CHECK(write_bin_file(dump_dir, "dp_light_meter_hud_640x480.rgba4444", fb_dp, sizeof(fb_dp)) == 1,
          "Write dp_light_meter_hud_640x480.rgba4444");

    /* 3. Render Real ARM64 640x480 RGBA4444 Proof #2: Imported External Storyboard Sobel Cyan Edge-Contour */
    static ref_storyboard_ctx_t sb_ctx;
    if (clg_in_path && clg_in_path[0] != '\0') {
        FILE *fp = fopen(clg_in_path, "rb");
        CHECK(fp != NULL, "Open external .CLG prepared by prep_storyboard_ref.py");
        if (fp) {
            static uint8_t fbuf[REF_CLGR_MAX_FILE_BYTES + 16u];
            size_t rd = fread(fbuf, 1u, sizeof(fbuf), fp);
            fclose(fp);
            CHECK(rd > REF_CLGR_HDR_BYTES && rd <= REF_CLGR_MAX_FILE_BYTES, "External .CLG <= 120 KiB");
            CHECK(ref_load_buffer(&sb_ctx, fbuf, (uint32_t)rd) == REF_ERR_OK,
                  "Pure-C loader validates external Python-generated .CLG CRC32 + header");
            sb_ctx.slot = 1u;
        }
    }
    static uint16_t fb_sb[640u * 480u];
    memset(fb_sb, 0, sizeof(fb_sb));
    ref_render_stats_t sb_stats;
    ref_storyboard_render_offbmp(fb_sb, 640u, 480u, 640u, 1u, &sb_ctx, REF_MODE_SOBEL_CYAN, 4u, 1u, &sb_stats);
    CHECK(sb_stats.edge_px >= 1000u, "External storyboard Sobel Cyan rendered >= 1000 contour px");
    CHECK(sb_stats.top_bar_px == 0u && sb_stats.bot_bar_px == 0u, "Storyboard Sobel 0 px Sony bar overlap");
    CHECK(write_bin_file(dump_dir, "storyboard_edge_ghost_640x480.rgba4444", fb_sb, sizeof(fb_sb)) == 1,
          "Write storyboard_edge_ghost_640x480.rgba4444");

    /* 4. Dump real ARM64-formatted VFX Sidecar JSON & CSV */
    static vfx_ring_t ring;
    vfx_ring_init(&ring, "C0042", 23976u, (uint8_t)VFX_OG_3_2, 133u);
    uint8_t hh = 1u, mm = 14u, ss = 22u, ff = 0u;
    for (uint32_t i = 0u; i < 24u; ++i) {
        vfx_frame_t f;
        memset(&f, 0, sizeof(f));
        f.frame_idx       = i;
        f.focal_mm_x10    = 500u;
        f.focus_mm        = 1200u + i * 75u; /* Smooth focus pull 1.200m -> 2.925m */
        f.fstop_x10       = 28u;
        f.pitch_deg_x10   = (int16_t)(-30 + (int32_t)i * 2);
        f.roll_deg_x10    = (int16_t)(4 - (int32_t)(i / 4u));
        f.shutter_deg_x10 = vfx_shutter_to_deg_x10(1u, 48u, 23976u);
        f.og_mode         = (uint8_t)VFX_OG_3_2;
        f.dsq_ratio_x100  = 133u;
        f.tc_hh = hh; f.tc_mm = mm; f.tc_ss = ss; f.tc_ff = ff; f.tc_drop = 0u;
        vfx_ring_push(&ring, &f);
        vfx_tc_advance(&hh, &mm, &ss, &ff, 24u, 0u);
    }
    static char vfx_json[16384];
    static char vfx_csv[4096];
    uint32_t vjlen = vfx_format_json_doc(vfx_json, sizeof(vfx_json), &ring);
    uint32_t vclen = vfx_format_csv_doc(vfx_csv, sizeof(vfx_csv), &ring);
    CHECK(vjlen > 500u && write_bin_file(dump_dir, "C0042_VFX.JSON", vfx_json, vjlen) == 1,
          "Write C0042_VFX.JSON");
    CHECK(vclen > 200u && write_bin_file(dump_dir, "C0042_VFX.CSV", vfx_csv, vclen) == 1,
          "Write C0042_VFX.CSV");
}

int main(int argc, char **argv) {
    const char *dump_dir = NULL;
    const char *clg_in   = NULL;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--dump-artifacts") == 0 && i + 1 < argc) {
            dump_dir = argv[++i];
        } else if (strcmp(argv[i], "--clg-in") == 0 && i + 1 < argc) {
            clg_in = argv[++i];
        }
    }

    test_dp_light_meter_math();
    test_skin_tone_tint_meter();
    test_ref_storyboard_core();
    test_vfx_metadata_core();
    if (dump_dir) {
        dump_verification_artifacts(dump_dir, clg_in);
    }

    if (g_fail != 0u) {
        fprintf(stderr, "FAILED: %u failed / %u passed\n", (unsigned)g_fail, (unsigned)g_pass);
        return 1;
    }
    printf("ALL %u UNIT ASSERTIONS PASSED (0 FAILURES)\n", (unsigned)g_pass);
    return 0;
}
