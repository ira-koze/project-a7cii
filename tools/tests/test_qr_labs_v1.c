/*
 * test_qr_labs_v1.c -- Host + Ubuntu GCC -Werror + QEMU AArch64 (cortex-a53) Test Suite
 *                      for Wave 39 Deliverable 2 (`qr_labs_c2_v1`: Optical QR Config,
 *                      Sub-Frame Timecode Sync & On-Screen Crew QR Renderer).
 *
 * Tests:
 *   1. GF(256) arithmetic & Reed-Solomon encode/decode with injected multi-byte & bit flips
 *      across V1-L (up to 3 byte errors), V2-L (up to 5), V3-L (up to 7) + uncorrectable rejection!
 *   2. BCH(15,5) format encode/decode with up to 3 injected bit flips + uncorrectable rejection!
 *   3. ISO/IEC 18004 QR V1/V2/V3 encode->decode round-trip (short, medium, max 53 B) + bit-flip RS fix!
 *   4. Optical `qrlb_scan_luma_frame()` on 320x180 luma frames:
 *      - Clean upright V1, V2, V3
 *      - Rotated 90 / 180 / 270 degrees
 *      - Tilted (~8 degrees affine rotation)
 *      - Strong illumination gradient + salt-and-pepper noise (adaptive threshold + RS!)
 *      - Blank / pure-noise rejection (fail-closed)
 *   5. Cinema Labs command parser (`!T<ms>`, `!T<sec>`, `!S<R>/<S>/<T>`, `!SA/04/02`, `!C<tag>`, chained).
 *   6. 640x480 OSD QR card renderer in BOTH RGBA4444 (fmt=1) and ABGR8888 (fmt=2) + optical re-scan!
 *   7. Full `qr_labs_block.c` state machine:
 *      - Sony Ver. 2.01 menu callback ABI (`avail==0`, lock-free `get`, `set==1`, `commit==1`, `cond==1`)
 *      - Row 1 Scan -> peer `digital_slate` update + sub-frame TC delta + confirm beep + UXMB toast + debounce
 *      - Row 2 Show Wi-Fi Gallery QR (`http://192.168.122.1:8088/?pin=482910`)
 *      - Row 3 Show Active Slate + TC QR (`!S02/04/09 TC01:23:45:12`)
 *      - Row 4 Show Camera Rig Card QR (`A7CII V2.01 35MM F1.4 1/48 ISO800 LOG`)
 *      - Row 5 Loopback Self-Test (`QR LABS | LOOPBACK OK`)
 *      - Row 0 Off & L38 `qrlb_putback()` (`worker_state == 0`, `mmap_live == 0`, `qr_visible == 0`, redraw!)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
struct natv_bus;
static struct natv_bus *g_test_natv_ptr = NULL;
#define NATV_HOST_BUS_PTR (g_test_natv_ptr)
#include "qr_labs_block.c"
static struct natv_bus g_test_natv_bus;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); g_fail++; } \
} while (0)

/* =========================================================================
 * Host Test Harness Mocks for `qr_labs_block.c`
 * ========================================================================= */
struct qrlb_hdr  g_qrlb_hdr;
struct qrlb_data g_qrlb_data;

static u32  g_mock_mono_ms     = 10000u;
static u64  g_mock_realtime_ms = 1735123456780ULL;
static u32  g_mock_slate_r     = 1u, g_mock_slate_s = 1u, g_mock_slate_t = 1u;
static int  g_mock_slate_valid = 1;
static int  g_mock_beep_calls  = 0;
static int  g_mock_liveview    = 1;
static int  g_mock_redraws     = 0;
static int  g_mock_osd_calls   = 0;
static int  g_mock_luma_ready  = 0;
static int  g_mock_ticks_left  = 0;
typedef void (*tick_hook_t)(int tick_idx);
static tick_hook_t g_mock_tick_hook = NULL;
static int  g_mock_tick_idx = 0;
static u8   g_mock_luma[QRLB_LUMA_BYTES];
static char g_mock_last_toast[48];
static char g_mock_last_cap[40];
static struct qrlb_matrix g_mock_last_qr;

static void reset_mocks(void) {
    memset(&g_qrlb_hdr,  0, sizeof(g_qrlb_hdr));
    memset(&g_qrlb_data, 0, sizeof(g_qrlb_data));
    g_qrlb_hdr.magic         = QRLB_MAGIC;
    g_qrlb_hdr.version       = QRLB_VERSION;
    g_qrlb_hdr.nrows         = QRLB_NROWS;
    g_qrlb_hdr.peer_magic    = QRLB_MAGIC;
    g_qrlb_hdr.peer_data_off = QRLB_PEER_DATA_OFF;
    g_mock_mono_ms     = 10000u;
    g_mock_realtime_ms = 1735123456780ULL;
    g_mock_slate_r     = 2u;
    g_mock_slate_s     = 4u;
    g_mock_slate_t     = 9u;
    g_mock_slate_valid = 1;
    g_mock_beep_calls  = 0;
    g_mock_liveview    = 1;
    g_mock_redraws     = 0;
    g_mock_osd_calls   = 0;
    g_mock_luma_ready  = 0;
    g_mock_ticks_left  = 0;
    g_mock_tick_hook   = NULL;
    g_mock_tick_idx    = 0;
    memset(g_mock_luma, 230, sizeof(g_mock_luma));
    memset(g_mock_last_toast, 0, sizeof(g_mock_last_toast));
    memset(g_mock_last_cap,   0, sizeof(g_mock_last_cap));
    memset(&g_mock_last_qr,   0, sizeof(g_mock_last_qr));
}

void qrlb_host_sleep_ms(u32 ms) {
    g_mock_mono_ms += ms;
    if (g_mock_tick_hook) {
        g_mock_tick_hook(g_mock_tick_idx);
    }
    g_mock_tick_idx++;
    if (g_mock_ticks_left > 0) {
        g_mock_ticks_left--;
        if (g_mock_ticks_left == 0) {
            g_qrlb_data.req_mode = QRLB_MODE_OFF;
        }
    }
}
u32 qrlb_host_mono_ms(void) { return g_mock_mono_ms; }
u64 qrlb_host_realtime_ms(void) { return g_mock_realtime_ms; }

struct qrlb_scratch *qrlb_host_alloc_scratch(volatile struct qrlb_data *d) {
    struct qrlb_scratch *sc = (struct qrlb_scratch *)calloc(1u, sizeof(*sc));
    if (sc && d) d->mmap_live++;
    return sc;
}
void qrlb_host_free_scratch(volatile struct qrlb_data *d, struct qrlb_scratch *sc) {
    if (!sc) return;
    free(sc);
    if (d && d->mmap_live > 0u) d->mmap_live--;
}
int qrlb_host_capture_luma(volatile struct qrlb_data *d, u8 out_luma[QRLB_LUMA_BYTES]) {
    (void)d;
    if (!g_mock_luma_ready) return 0;
    memcpy(out_luma, g_mock_luma, QRLB_LUMA_BYTES);
    return 1;
}
int qrlb_host_peer_slate_write(u32 roll, u32 scene, u32 take) {
    g_mock_slate_r = roll;
    g_mock_slate_s = scene;
    g_mock_slate_t = take;
    g_mock_slate_valid = 1;
    return 1;
}
int qrlb_host_peer_slate_read(u32 *roll, u32 *scene, u32 *take) {
    if (!g_mock_slate_valid) return 0;
    *roll = g_mock_slate_r; *scene = g_mock_slate_s; *take = g_mock_slate_t;
    return 1;
}
int qrlb_host_probe_wifi(char ip_out[16], u32 *port_out, char pin_out[8]) {
    strcpy(ip_out, "192.168.122.1");
    *port_out = 8088u;
    strcpy(pin_out, "482910");
    return 1;
}
void qrlb_host_read_rig_info(struct qrlb_rig_info *ri) {
    memset(ri, 0, sizeof(*ri));
    ri->focal_mm     = 35u;
    ri->aperture_x10 = 14u; /* F1.4 */
    ri->shutter_num  = 1u;
    ri->shutter_den  = 48u;
    ri->iso          = 800u;
    ri->pp           = 8u;
    ri->log_shoot    = 1u;
    ri->tc_hh = 1u; ri->tc_mm = 23u; ri->tc_ss = 45u; ri->tc_ff = 12u;
}
int qrlb_host_play_beep(void) { g_mock_beep_calls++; return 1; }
int qrlb_host_is_liveview(void) { return g_mock_liveview; }
int qrlb_host_present_osd_qr(volatile struct qrlb_data *d, const struct qrlb_matrix *m, const char *cap) {
    (void)d;
    g_mock_osd_calls++;
    g_mock_last_qr = *m;
    strncpy(g_mock_last_cap, cap ? cap : "", sizeof(g_mock_last_cap) - 1u);
    g_mock_last_cap[sizeof(g_mock_last_cap) - 1u] = '\0';
    return 1;
}
void qrlb_host_request_redraw(volatile struct qrlb_data *d) {
    g_mock_redraws++;
    if (d) d->redraw_calls++;
}
int qrlb_host_spawn_worker(void) {
    /* Execute worker synchronously in host test! */
    (void)qrlb_worker_main((void *)0);
    return 1;
}
void qrlb_host_post_toast(volatile struct qrlb_data *d, u32 prio, u32 accent, const char *msg) {
    (void)prio; (void)accent;
    if (!msg) return;
    strncpy(g_mock_last_toast, msg, sizeof(g_mock_last_toast) - 1u);
    g_mock_last_toast[sizeof(g_mock_last_toast) - 1u] = '\0';
    if (d) {
        for (u32 i = 0u; i < 48u; i++) d->last_toast[i] = g_mock_last_toast[i];
        d->toasts_posted++;
    }
}

/* =========================================================================
 * Helper: render QR into 320x180 luma with rotation/tilt/gradient/noise
 * ========================================================================= */
static void render_rotated_90_mult(const struct qrlb_matrix *m, u8 *luma, u32 rot90, u32 scale) {
    struct qrlb_matrix rm;
    memset(&rm, 0, sizeof(rm));
    rm.ver = m->ver; rm.dim = m->dim;
    u32 dim = m->dim;
    for (u32 r = 0u; r < dim; r++) {
        for (u32 c = 0u; c < dim; c++) {
            u32 nr = r, nc = c;
            if (rot90 == 1u)      { nr = c;             nc = dim - 1u - r; }
            else if (rot90 == 2u) { nr = dim - 1u - r;  nc = dim - 1u - c; }
            else if (rot90 == 3u) { nr = dim - 1u - c;  nc = r; }
            rm.mod[nr * dim + nc] = m->mod[r * dim + c];
        }
    }
    qrlb_render_matrix_to_luma(&rm, luma, QRLB_LUMA_W, QRLB_LUMA_H, scale, 22u, 232u);
}

/* Integer fixed-point Q10 affine tilt (e.g. cos=1014, sin=142 ~= 8 degrees) */
static void render_tilted_luma(const struct qrlb_matrix *m, u8 *luma, i32 cos_q10, i32 sin_q10, u32 scale) {
    u32 dim = m->dim;
    i32 cx_img = (i32)QRLB_LUMA_W / 2;
    i32 cy_img = (i32)QRLB_LUMA_H / 2;
    i32 half_px_q10 = ((i32)(dim * scale) << 9); /* (dim*scale)/2 in Q10 */
    for (u32 y = 0u; y < QRLB_LUMA_H; y++) {
        for (u32 x = 0u; x < QRLB_LUMA_W; x++) {
            i32 dx = (i32)x - cx_img;
            i32 dy = (i32)y - cy_img;
            /* Inverse rotate into QR pixel space */
            i32 qx_q10 =  dx * cos_q10 + dy * sin_q10 + half_px_q10;
            i32 qy_q10 = -dx * sin_q10 + dy * cos_q10 + half_px_q10;
            i32 qx = qx_q10 >> 10;
            i32 qy = qy_q10 >> 10;
            u8 val = 230u;
            if (qx >= 0 && qy >= 0) {
                u32 mc = (u32)qx / scale;
                u32 mr = (u32)qy / scale;
                if (mc < dim && mr < dim && m->mod[mr * dim + mc] != 0u) {
                    val = 24u;
                }
            }
            luma[y * QRLB_LUMA_W + x] = val;
        }
    }
}

/* =========================================================================
 * Test 1: GF(256) & Reed-Solomon Error Correction (V1-L, V2-L, V3-L + Fail-Closed)
 * ========================================================================= */
static void test_gf256_and_rs(void) {
    /* Exhaustive multiplicative inverse check over GF(256)* */
    int inv_ok = 1;
    for (u32 a = 1u; a < 256u; a++) {
        if (qr_gf_mul((u8)a, qr_gf_inv((u8)a)) != 1u) { inv_ok = 0; break; }
    }
    CHECK(inv_ok, "GF(256) multiplicative inverse holds for all 255 nonzero elements");

    /* Test RS encode + multi-symbol corruption recovery across V1-L(19+7), V2-L(34+10), V3-L(55+15) */
    const u32 cases[3][3] = {
        { 19u,  7u, 3u }, /* V1-L: t = 3 */
        { 34u, 10u, 5u }, /* V2-L: t = 5 */
        { 55u, 15u, 7u }, /* V3-L: t = 7 */
    };
    for (u32 ci = 0u; ci < 3u; ci++) {
        u32 dlen = cases[ci][0], elen = cases[ci][1], tmax = cases[ci][2];
        u32 tot  = dlen + elen;
        u8 orig[QRLB_MAX_CODEWORDS], cw[QRLB_MAX_CODEWORDS];
        for (u32 i = 0u; i < dlen; i++) orig[i] = (u8)((i * 37u + ci * 19u + 5u) & 0xFFu);
        qr_rs_encode(orig, dlen, orig + dlen, elen);

        /* Clean codeword -> 0 errors */
        memcpy(cw, orig, tot);
        CHECK(qr_rs_decode(cw, tot, elen) == 0, "RS clean codeword returns 0 errors");

        /* Inject max correctable errors (mix of data & ECC positions!) */
        memcpy(cw, orig, tot);
        for (u32 e = 0u; e < tmax; e++) {
            u32 pos = (e * 7u + 2u) % tot;
            cw[pos] ^= (u8)(0x5Au + e * 29u);
        }
        i32 fixed = qr_rs_decode(cw, tot, elen);
        CHECK(fixed == (i32)tmax && memcmp(cw, orig, tot) == 0,
              "RS recovers exact original codeword at max t errors");

        /* Inject tmax + 2 errors -> MUST fail-closed (< 0) */
        memcpy(cw, orig, tot);
        for (u32 e = 0u; e < tmax + 2u; e++) {
            u32 pos = (e * 3u + 1u) % tot;
            cw[pos] ^= (u8)(0xA5u ^ (e * 17u));
        }
        CHECK(qr_rs_decode(cw, tot, elen) < 0, "RS rejects uncorrectable codeword (fail-closed)");
    }
}

/* =========================================================================
 * Test 2: BCH(15,5) Format Encode/Decode + Bit-Flip Correction
 * ========================================================================= */
static void test_bch_format(void) {
    int all_clean = 1, all_3bit = 1;
    for (u32 ecl = 0u; ecl < 4u; ecl++) {
        for (u32 mask = 0u; mask < 8u; mask++) {
            u32 code = qr_format_encode(ecl, mask);
            u32 de = 99u, dm = 99u;
            if (!qr_format_decode(code, &de, &dm) || de != ecl || dm != mask) all_clean = 0;
            /* Flip 3 bits -> BCH(15,5) has d_min = 7 -> MUST recover exactly! */
            u32 noisy = code ^ ((1u << 0u) | (1u << 6u) | (1u << 13u));
            if (!qr_format_decode(noisy, &de, &dm) || de != ecl || dm != mask) all_3bit = 0;
        }
    }
    CHECK(all_clean, "BCH(15,5) encodes & decodes all 32 (ecl, mask) combinations");
    CHECK(all_3bit,  "BCH(15,5) corrects 3 bit flips on all 32 format words");
}

/* =========================================================================
 * Test 3: ISO/IEC 18004 QR V1/V2/V3 Encode/Decode + Module Bit Flips
 * ========================================================================= */
static void test_qr_codec_roundtrip(void) {
    const char *payloads[4] = {
        "!S01/04/02",                                              /* V1 (10 B) */
        "!T1735123456789!S03/12/05",                               /* V2 (25 B) */
        "http://192.168.122.1:8088/?pin=482910",                   /* V3 (37 B) */
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefg",   /* V3 max (53 B) */
    };
    const u32 exp_ver[4] = { 1u, 2u, 3u, 3u };

    for (u32 i = 0u; i < 4u; i++) {
        struct qrlb_matrix mat;
        struct qrlb_decode_result dec;
        u32 plen = (u32)strlen(payloads[i]);
        CHECK(qrlb_encode_text(payloads[i], plen, &mat) == 1 && mat.ver == exp_ver[i],
              "qrlb_encode_text selects minimal V1/V2/V3 version");
        CHECK(qrlb_decode_matrix(&mat, &dec) == 1 && dec.ok == 1u &&
              dec.rs_errors_fixed == 0u && strcmp(dec.payload, payloads[i]) == 0,
              "qrlb_decode_matrix decodes clean matrix verbatim");

        /* Flip 2 modules inside the data region & verify GF(256) RS fixes them */
        struct qrlb_matrix noisy = mat;
        u32 d = noisy.dim;
        noisy.mod[(d - 2u) * d + (d - 2u)] ^= 1u;
        noisy.mod[(d - 5u) * d + (d - 3u)] ^= 1u;
        CHECK(qrlb_decode_matrix(&noisy, &dec) == 1 && dec.ok == 1u &&
              dec.rs_errors_fixed >= 1u && strcmp(dec.payload, payloads[i]) == 0,
              "qrlb_decode_matrix recovers flipped data modules via GF(256) RS");
    }

    /* Oversized payload (> 53 B) rejected cleanly */
    struct qrlb_matrix m_bad;
    CHECK(qrlb_encode_text("012345678901234567890123456789012345678901234567890123", 54u, &m_bad) == 0,
          "qrlb_encode_text rejects > 53 byte payload");
}

/* =========================================================================
 * Test 4: Optical Finder Detector + Perspective Sampler (320x180 Luma!)
 * ========================================================================= */
static void test_optical_luma_scanner(void) {
    static u8 luma[QRLB_LUMA_BYTES];
    static u8 bin[QRLB_LUMA_BYTES];
    struct qrlb_matrix mat;
    struct qrlb_decode_result dec;

    /* 4a. Clean upright V1, V2, V3 */
    const char *p_v1 = "!S01/02/03";
    const char *p_v2 = "!T1735123456789!S01/04/02";
    const char *p_v3 = "!T1735123456789!S08/19/04!CSLOG3";

    CHECK(qrlb_encode_text(p_v1, (u32)strlen(p_v1), &mat) == 1, "encode V1 for optical scan");
    qrlb_render_matrix_to_luma(&mat, luma, QRLB_LUMA_W, QRLB_LUMA_H, 6u, 25u, 230u);
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
          strcmp(dec.payload, p_v1) == 0, "optical scan decodes clean upright V1 QR");

    CHECK(qrlb_encode_text(p_v2, (u32)strlen(p_v2), &mat) == 1, "encode V2 for optical scan");
    qrlb_render_matrix_to_luma(&mat, luma, QRLB_LUMA_W, QRLB_LUMA_H, 5u, 25u, 230u);
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
          strcmp(dec.payload, p_v2) == 0, "optical scan decodes clean upright V2 QR");

    CHECK(qrlb_encode_text(p_v3, (u32)strlen(p_v3), &mat) == 1, "encode V3 for optical scan");
    qrlb_render_matrix_to_luma(&mat, luma, QRLB_LUMA_W, QRLB_LUMA_H, 5u, 25u, 230u);
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
          strcmp(dec.payload, p_v3) == 0, "optical scan decodes clean upright V3 QR");

    /* 4b. Rotated 90, 180, 270 degrees (V2) */
    CHECK(qrlb_encode_text(p_v2, (u32)strlen(p_v2), &mat) == 1, "encode V2 for rotations");
    for (u32 rot = 1u; rot <= 3u; rot++) {
        render_rotated_90_mult(&mat, luma, rot, 5u);
        CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
              strcmp(dec.payload, p_v2) == 0, "optical scan decodes 90/180/270-rotated QR");
    }

    /* 4c. Tilted ~8 degrees (cos(8 deg) = 0.9903 -> 1014/1024, sin(8 deg) = 0.1392 -> 142/1024) */
    render_tilted_luma(&mat, luma, 1014, 142, 5u);
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
          strcmp(dec.payload, p_v2) == 0, "optical scan decodes ~8-deg tilted QR");

    /* 4d. Strong uneven illumination gradient + salt-and-pepper noise inside data area */
    qrlb_render_matrix_to_luma(&mat, luma, QRLB_LUMA_W, QRLB_LUMA_H, 5u, 40u, 195u);
    for (u32 y = 0u; y < QRLB_LUMA_H; y++) {
        for (u32 x = 0u; x < QRLB_LUMA_W; x++) {
            /* Gradient across frame (-35 on left to +45 on right) */
            i32 g = ((i32)x * 80) / (i32)QRLB_LUMA_W - 35;
            i32 v = (i32)luma[y * QRLB_LUMA_W + x] + g;
            if (v < 0) v = 0;
            if (v > 255) v = 255;
            luma[y * QRLB_LUMA_W + x] = (u8)v;
        }
    }
    /* Flip a full 5x5 data module to force RS recovery under illumination gradient! */
    u32 ox = (QRLB_LUMA_W - (u32)mat.dim * 5u) / 2u;
    u32 oy = (QRLB_LUMA_H - (u32)mat.dim * 5u) / 2u;
    for (u32 dy = 0u; dy < 5u; dy++) {
        for (u32 dx = 0u; dx < 5u; dx++) {
            u32 idx = (oy + 14u * 5u + dy) * QRLB_LUMA_W + (ox + 15u * 5u + dx);
            luma[idx] = (luma[idx] < 128u) ? 240u : 15u;
        }
    }
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
          dec.rs_errors_fixed >= 1u && strcmp(dec.payload, p_v2) == 0,
          "optical scan decodes gradient + noisy QR with RS error correction");

    /* 4e. Blank / random-noise frame MUST reject cleanly */
    u32 rng = 0x12345678u;
    for (u32 i = 0u; i < QRLB_LUMA_BYTES; i++) {
        rng = rng * 1664525u + 1013904223u;
        luma[i] = (u8)(rng >> 24u);
    }
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 0 && dec.ok == 0u,
          "optical scan rejects pure noise (fail-closed)");
}

/* =========================================================================
 * Test 5: Cinema Labs Command Parser
 * ========================================================================= */
static void test_command_parser(void) {
    struct qrlb_parsed_cmd cmd;

    CHECK(qrlb_parse_command("!T1735123456789!S01/04/02!CSLOG3", &cmd) == 1 &&
          cmd.flags == (QRLB_CMD_HAS_TC | QRLB_CMD_HAS_SLATE | QRLB_CMD_HAS_PRESET) &&
          cmd.epoch_ms == 1735123456789ULL &&
          cmd.roll == 1u && cmd.scene == 4u && cmd.take == 2u &&
          strcmp(cmd.preset, "SLOG3") == 0,
          "parses combined !T + !S + !C command");

    /* 10-digit unix seconds -> *1000 ms, letter Roll 'C' -> 3, lowercase preset -> uppercase */
    CHECK(qrlb_parse_command("!T1735123456!SC/12/07!ccine4", &cmd) == 1 &&
          cmd.epoch_ms == 1735123456000ULL &&
          cmd.roll == 3u && cmd.scene == 12u && cmd.take == 7u &&
          strcmp(cmd.preset, "CINE4") == 0,
          "parses unix seconds, letter roll, and normalizes preset uppercase");

    /* Studio Hub & cinema-standard alphanumeric slate interop regression cases */
    CHECK(qrlb_parse_command("!SA001/1A/01", &cmd) == 1 &&
          cmd.flags == QRLB_CMD_HAS_SLATE &&
          cmd.roll == 1u && cmd.scene == 1u && cmd.take == 1u,
          "parses Studio Hub default !SA001/1A/01 -> R1 S1 T1");

    CHECK(qrlb_parse_command("!SB002/12B/05", &cmd) == 1 &&
          cmd.flags == QRLB_CMD_HAS_SLATE &&
          cmd.roll == 2u && cmd.scene == 12u && cmd.take == 5u,
          "parses alphanumeric !SB002/12B/05 -> R2 S12 T5 (no take drop)");

    CHECK(qrlb_parse_command("!S01/1A/05", &cmd) == 1 &&
          cmd.flags == QRLB_CMD_HAS_SLATE &&
          cmd.roll == 1u && cmd.scene == 1u && cmd.take == 5u,
          "parses numeric roll + alphanumeric scene !S01/1A/05 -> R1 S1 T5");

    CHECK(qrlb_parse_command("!SA/02/03", &cmd) == 1 &&
          cmd.flags == QRLB_CMD_HAS_SLATE &&
          cmd.roll == 1u && cmd.scene == 2u && cmd.take == 3u,
          "parses letter-only roll !SA/02/03 -> R1 S2 T3");

    CHECK(qrlb_parse_command("!S01/02/03", &cmd) == 1 &&
          cmd.flags == QRLB_CMD_HAS_SLATE &&
          cmd.roll == 1u && cmd.scene == 2u && cmd.take == 3u,
          "parses numeric !S01/02/03 -> R1 S2 T3");

    CHECK(qrlb_parse_command("!SA001/1A/01!T1735123456789!CSLOG3", &cmd) == 1 &&
          cmd.flags == (QRLB_CMD_HAS_SLATE | QRLB_CMD_HAS_TC | QRLB_CMD_HAS_PRESET) &&
          cmd.roll == 1u && cmd.scene == 1u && cmd.take == 1u &&
          cmd.epoch_ms == 1735123456789ULL && strcmp(cmd.preset, "SLOG3") == 0,
          "parses chained Studio Hub !SA001/1A/01!T...!C...");

    /* Malformed slates rejected cleanly */
    CHECK(qrlb_parse_command("!S01/04", &cmd) == 0 && cmd.flags == 0u,
          "rejects truncated slate missing take field");
    CHECK(qrlb_parse_command("!SA000/1A/01", &cmd) == 0 && cmd.flags == 0u,
          "rejects zero roll !SA000/1A/01");

    /* Plain URL without commands returns 0 */
    CHECK(qrlb_parse_command("http://192.168.122.1:8088/?pin=482910", &cmd) == 0 && cmd.flags == 0u,
          "non-command URL returns 0");
}

/* =========================================================================
 * Test 6: 640x480 OSD QR Renderer (RGBA4444 + ABGR8888) + Optical Re-Scan!
 * ========================================================================= */
static void test_osd_renderer(void) {
    static u16 fb16[640u * 480u];
    static u32 fb32[640u * 480u];
    static u8  luma[QRLB_LUMA_BYTES];
    static u8  bin[QRLB_LUMA_BYTES];
    struct qrlb_matrix mat;
    struct qrlb_decode_result dec;
    const char *url = "http://192.168.122.1:8088/?pin=482910";

    CHECK(qrlb_encode_text(url, (u32)strlen(url), &mat) == 1, "encode Wi-Fi Gallery URL");

    memset(fb16, 0, sizeof(fb16));
    CHECK(qrlb_render_osd_qr(fb16, 640u, 480u, 640u, 1u, &mat, "192.168.122.1 PIN 482910") == 1u,
          "render OSD QR card in RGBA4444 (fmt=1)");
    /* Downsample 640x480 -> 320x180 luma (crop vertical center 360px -> 2x downsample) & optically re-scan! */
    for (u32 y = 0u; y < QRLB_LUMA_H; y++) {
        u32 sy = 60u + y * 2u;
        for (u32 x = 0u; x < QRLB_LUMA_W; x++) {
            u16 p = fb16[sy * 640u + x * 2u];
            luma[y * QRLB_LUMA_W + x] = (p == 0xFFFFu) ? 240u : 20u;
        }
    }
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
          strcmp(dec.payload, url) == 0,
          "rendered RGBA4444 OSD QR card optically re-scans back to exact URL");

    memset(fb32, 0, sizeof(fb32));
    CHECK(qrlb_render_osd_qr(fb32, 640u, 480u, 640u, 2u, &mat, "192.168.122.1 PIN 482910") == 1u,
          "render OSD QR card in ABGR8888 (fmt=2)");
    for (u32 y = 0u; y < QRLB_LUMA_H; y++) {
        u32 sy = 60u + y * 2u;
        for (u32 x = 0u; x < QRLB_LUMA_W; x++) {
            u32 p = fb32[sy * 640u + x * 2u];
            luma[y * QRLB_LUMA_W + x] = (p == 0xFFFFFFFFu) ? 240u : 20u;
        }
    }
    CHECK(qrlb_scan_luma_frame(luma, QRLB_LUMA_W, QRLB_LUMA_H, bin, &dec) == 1 &&
          strcmp(dec.payload, url) == 0,
          "rendered ABGR8888 OSD QR card optically re-scans back to exact URL");
}

/* =========================================================================
 * Test 7: Full `qr_labs_block.c` Callback ABI & State Machine (Rows 0..5 + L38)
 * ========================================================================= */
static void test_block_state_machine(void) {
    /* 7a. Sony Ver. 2.01 Callback ABI */
    reset_mocks();
    CHECK(qrlb_avail() == 0u, "qrlb_avail returns Sony ABI 0u (ENABLED)");
    CHECK(qrlb_cond()  == 1u, "qrlb_cond returns Sony ABI 1u (VISIBLE)");
    CHECK(qrlb_get()   == 0u, "qrlb_get defaults to 0 (Off)");
    CHECK(qrlb_set(2u) == 1u && qrlb_get() == 2u, "qrlb_set stages row 2 and qrlb_get reflects staged");

    /* 7b. Row 1: Optical Scan -> Sync TC (+9 ms), Update Peer Slate (R05/S11/T03), Preset, Beep, Toast! */
    reset_mocks();
    struct qrlb_matrix scan_mat;
    const char *cmd_str = "!T1735123456789!S05/11/03!CNOIR";
    CHECK(qrlb_encode_text(cmd_str, (u32)strlen(cmd_str), &scan_mat) == 1, "encode live scan test QR");
    qrlb_render_matrix_to_luma(&scan_mat, g_mock_luma, QRLB_LUMA_W, QRLB_LUMA_H, 5u, 24u, 232u);
    g_mock_luma_ready  = 1;
    g_mock_ticks_left  = 3; /* Run 3 scan frames -> debounce MUST prevent duplicate scans! */
    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_SCAN]) == 1u, "commit Row 1 Scan succeeds");
    CHECK(g_qrlb_data.frames_scanned == 3u && g_qrlb_data.scans_ok == 1u,
          "scan runs 3 frames & debounces identical QR to 1 sync");
    CHECK(g_qrlb_data.tc_offset_ms == 9 && g_qrlb_data.synced_epoch_ms == 1735123456789ULL,
          "sub-frame TC offset computed accurately (+9 ms)");
    CHECK(g_mock_slate_r == 5u && g_mock_slate_s == 11u && g_mock_slate_t == 3u && g_qrlb_data.slate_pushed == 1u,
          "peer digital_slate bus updated with R05 S11 T03");
    CHECK(g_mock_beep_calls == 1 && g_qrlb_data.beep_ok == 1u, "confirm beep fired once");
    CHECK(strstr(g_mock_last_toast, "QR SYNCED") != NULL && strstr(g_mock_last_toast, "R05 S11 T03") != NULL,
          "UXMB toast shows QR SYNCED | R05 S11 T03");
    CHECK(g_qrlb_data.mmap_live == 0u && g_qrlb_data.worker_state == QRLB_WORKER_STOPPED,
          "lazy scratch unmapped cleanly when scan stops");

    /* 7c. Row 2: Show QR: Wi-Fi Gallery */
    reset_mocks();
    g_mock_ticks_left = 2;
    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_SHOW_WIFI]) == 1u, "commit Row 2 Show Wi-Fi Gallery");
    struct qrlb_decode_result dec;
    CHECK(g_mock_osd_calls == 2 && qrlb_decode_matrix(&g_mock_last_qr, &dec) == 1 &&
          strcmp(dec.payload, "http://192.168.122.1:8088/?pin=482910") == 0,
          "Row 2 renders exact Wi-Fi Gallery URL + PIN QR onto OSD");
    CHECK(g_qrlb_data.qr_visible == 0u && g_mock_redraws >= 1 && g_qrlb_data.mmap_live == 0u,
          "Row 2 clears OSD via redraw & frees mmap on exit");

    /* 7d. Row 3: Show QR: Active Slate + TC */
    reset_mocks();
    g_mock_ticks_left = 1;
    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_SHOW_SLATE]) == 1u, "commit Row 3 Show Slate + TC");
    CHECK(g_mock_osd_calls == 1 && qrlb_decode_matrix(&g_mock_last_qr, &dec) == 1 &&
          strcmp(dec.payload, "!S02/04/09 TC01:23:45:12") == 0,
          "Row 3 renders live Active Slate + SMPTE TC QR onto OSD");

    /* 7e. Row 4: Show QR: Camera Rig Card */
    reset_mocks();
    g_mock_ticks_left = 1;
    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_SHOW_RIG]) == 1u, "commit Row 4 Show Rig Card");
    CHECK(g_mock_osd_calls == 1 && qrlb_decode_matrix(&g_mock_last_qr, &dec) == 1 &&
          strcmp(dec.payload, "A7CII V2.01 35MM F1.4 1/48 ISO800 LOG") == 0,
          "Row 4 renders exact Camera Rig Card QR onto OSD");

    /* 7f. Row 5: QR Self-Test (Loopback) */
    reset_mocks();
    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_SELFTEST]) == 1u, "commit Row 5 Loopback Self-Test");
    CHECK(g_qrlb_data.loopback_ok == 1u && g_qrlb_data.rs_fixed_total >= 1u &&
          strcmp(g_mock_last_toast, "QR LABS | LOOPBACK OK") == 0 &&
          g_qrlb_data.ui_mode == QRLB_MODE_OFF && g_qrlb_data.mmap_live == 0u,
          "Row 5 Loopback Self-Test encodes, injects noise, optically decodes+RS fixes, toasts OK, returns to Off");

    /* 7g. Row 0 Off & L38 Put-Back */
    reset_mocks();
    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_OFF]) == 1u &&
          strcmp(g_mock_last_toast, "QR LABS | OFF") == 0, "Row 0 Off posts clean toast");
    g_qrlb_data.qr_visible = 1u;
    qrlb_putback();
    CHECK(g_qrlb_data.shutdown == 1u && g_qrlb_data.req_mode == QRLB_MODE_OFF &&
          g_qrlb_data.ui_mode == QRLB_MODE_OFF && g_qrlb_data.qr_visible == 0u &&
          g_qrlb_data.worker_state == QRLB_WORKER_STOPPED && g_mock_redraws >= 1,
          "L38 qrlb_putback cleanly stops worker, clears qr_visible, and triggers redraw");
}

/* =========================================================================
 * Test 8: Wave 41 NATV Interactive QR Card Cycler & Scanner Reticle Suite
 * ========================================================================= */
static struct natv_card g_cap_cards[6];
static int g_cap_count = 0;

static void natv_cycle_tick_hook(int tick_idx) {
    if (tick_idx < 5) {
        g_cap_cards[tick_idx] = g_test_natv_bus.card;
        g_cap_count = tick_idx + 1;
    }
    if (tick_idx == 0) {
        /* Wi-Fi (2) -> RIGHT -> Recipe (3) */
        (void)natv_push_action(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_KEY_RIGHT);
    } else if (tick_idx == 1) {
        /* Recipe (3) -> RIGHT -> Timecode (0) */
        (void)natv_push_action(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_KEY_RIGHT);
    } else if (tick_idx == 2) {
        /* Timecode (0) -> RIGHT -> Slate (1) */
        (void)natv_push_action(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_KEY_RIGHT);
    } else if (tick_idx == 3) {
        /* Slate (1) -> LEFT -> Timecode (0) */
        (void)natv_push_action(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_KEY_LEFT);
    } else if (tick_idx == 4) {
        /* [MENU] hides card and exits cleanly */
        (void)natv_push_action(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_KEY_MENU);
    }
}

static struct natv_card g_scan_snap[2];
static void natv_scan_tick_hook(int tick_idx) {
    if (tick_idx < 2) g_scan_snap[tick_idx] = g_test_natv_bus.card;
    if (tick_idx == 1) {
        (void)natv_push_action(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_KEY_MENU);
    }
}

static int decode_natv_card_qr(const struct natv_card *c, struct qrlb_decode_result *out) {
    if (!c || c->qr_dim < 21u || c->qr_dim > 29u) return 0;
    struct qrlb_matrix m;
    memset(&m, 0, sizeof(m));
    m.dim = (qr_u8)c->qr_dim;
    for (u32 y = 0u; y < c->qr_dim; y++) {
        for (u32 x = 0u; x < c->qr_dim; x++) {
            m.mod[y * c->qr_dim + x] = (qr_u8)natv_qr_get_bit(c->qr_bits, c->qr_dim, x, y);
        }
    }
    return qrlb_decode_matrix(&m, out);
}

static void test_natv_cards_and_scanner(void) {
    /* 8a. Card/Display mode: NATV_KIND_CARD_QR + [L/R] live cycle across Wi-Fi / Recipe / Timecode / Slate + [MENU] hide */
    reset_mocks();
    memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
    memset(g_cap_cards, 0, sizeof(g_cap_cards));
    g_cap_count = 0;
    g_test_natv_ptr = &g_test_natv_bus;
    g_mock_ticks_left = 10;
    g_mock_tick_hook  = natv_cycle_tick_hook;

    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_SHOW_WIFI]) == 1u, "NATV Row 2 Wi-Fi card commits");
    CHECK(g_cap_count == 5, "NATV cycle hook captured 5 card states before MENU exit");

    struct qrlb_decode_result dec;
    /* Tick 0: Wi-Fi (card 3/4) */
    CHECK(g_cap_cards[0].kind == NATV_KIND_CARD_QR && g_cap_cards[0].src_id == NATV_SRC_QR_LABS &&
          (g_cap_cards[0].flags & (NATV_F_DISMISS_MENU | NATV_F_CAPTURE_LR | NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN)) ==
          (NATV_F_DISMISS_MENU | NATV_F_CAPTURE_LR | NATV_F_AUTO_HIDE_REC | NATV_F_HOLD_IN_CLEAN) &&
          strstr(g_cap_cards[0].hints, "[L/R] CYCLE CARD") != NULL &&
          g_cap_cards[0].prog_cur == 3u && g_cap_cards[0].prog_max == 4u &&
          decode_natv_card_qr(&g_cap_cards[0], &dec) == 1 &&
          strcmp(dec.payload, "http://192.168.122.1:8088/?pin=482910") == 0,
          "NATV Wi-Fi QR card packs real RS QR matrix & decodes cleanly");

    /* Tick 1: RIGHT -> Recipe / Rig (card 4/4) */
    CHECK(g_cap_cards[1].prog_cur == 4u && strstr(g_cap_cards[1].title, "RECIPE") != NULL &&
          decode_natv_card_qr(&g_cap_cards[1], &dec) == 1 &&
          strcmp(dec.payload, "A7CII V2.01 35MM F1.4 1/48 ISO800 LOG") == 0,
          "[RIGHT] cycled live to Recipe/Rig QR card with valid RS matrix");

    /* Tick 2: RIGHT -> Timecode (card 1/4) */
    CHECK(g_cap_cards[2].prog_cur == 1u && strstr(g_cap_cards[2].title, "TIMECODE") != NULL &&
          decode_natv_card_qr(&g_cap_cards[2], &dec) == 1 &&
          strncmp(dec.payload, "!T", 2) == 0,
          "[RIGHT] cycled live to Timecode QR card with valid RS matrix");

    /* Tick 3: RIGHT -> Slate (card 2/4) */
    CHECK(g_cap_cards[3].prog_cur == 2u && strstr(g_cap_cards[3].title, "SLATE") != NULL &&
          decode_natv_card_qr(&g_cap_cards[3], &dec) == 1 &&
          strcmp(dec.payload, "!S02/04/09 TC01:23:45:12") == 0,
          "[RIGHT] cycled live to Slate QR card with valid RS matrix");

    /* Tick 4: LEFT -> back to Timecode (card 1/4) */
    CHECK(g_cap_cards[4].prog_cur == 1u && strstr(g_cap_cards[4].title, "TIMECODE") != NULL,
          "[LEFT] cycled back to Timecode QR card");

    /* [MENU] hid card and exited cleanly */
    CHECK(g_test_natv_bus.card.seq == 0u && g_qrlb_data.ui_mode == QRLB_MODE_OFF &&
          g_qrlb_data.mmap_live == 0u && g_qrlb_data.worker_state == QRLB_WORKER_STOPPED,
          "[MENU] hid QR card and exited cleanly");

    /* 8b. Scanner mode: NATV_KIND_RETICLE_METER + live confidence meter_l + [MENU] exit */
    reset_mocks();
    memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
    memset(g_scan_snap, 0, sizeof(g_scan_snap));
    g_test_natv_ptr = &g_test_natv_bus;
    struct qrlb_matrix sm;
    const char *scmd = "!T1735123456789!S03/08/02";
    CHECK(qrlb_encode_text(scmd, (u32)strlen(scmd), &sm) == 1, "encode scanner NATV QR");
    qrlb_render_matrix_to_luma(&sm, g_mock_luma, QRLB_LUMA_W, QRLB_LUMA_H, 5u, 20u, 235u);
    g_mock_luma_ready = 1;
    g_mock_ticks_left = 6;
    g_mock_tick_hook  = natv_scan_tick_hook;

    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_SCAN]) == 1u, "NATV Row 1 Scanner commits");
    CHECK(g_scan_snap[0].kind == NATV_KIND_RETICLE_METER &&
          g_scan_snap[0].src_id == NATV_SRC_QR_LABS &&
          strcmp(g_scan_snap[0].title, "QR SCANNER * CENTER CODE") == 0 &&
          g_scan_snap[0].meter_l == 100u &&
          strcmp(g_scan_snap[0].hints, "[MENU] EXIT SCAN") == 0,
          "Scanner mode publishes NATV_KIND_RETICLE_METER with 100% lock meter & exit hint");
    CHECK(g_test_natv_bus.card.seq == 0u && g_qrlb_data.ui_mode == QRLB_MODE_OFF &&
          g_qrlb_data.mmap_live == 0u,
          "[MENU] exits scanner cleanly & clears NATV reticle");

    /* 8c. Row 0 Off & L38 Put-Back clear both card & pill defensively */
    reset_mocks();
    memset(&g_test_natv_bus, 0, sizeof(g_test_natv_bus));
    g_test_natv_ptr = &g_test_natv_bus;
    (void)qrlb_natv_publish_scanner(&g_qrlb_data, 50u, 0);
    (void)natv_publish_pill(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_ACCENT_CYAN, NATV_PF_SHOW_REC, 0u, 0u, "QR TEST");
    CHECK(qrlb_commit(QRLB_ALIASES[QRLB_MODE_OFF]) == 1u && g_test_natv_bus.card.seq == 0u &&
          g_test_natv_bus.pills[0].seq == 0u, "Row 0 Off clears NATV card & pill");
    (void)qrlb_natv_publish_scanner(&g_qrlb_data, 50u, 0);
    (void)natv_publish_pill(&g_test_natv_bus, NATV_SRC_QR_LABS, NATV_ACCENT_CYAN, NATV_PF_SHOW_REC, 0u, 0u, "QR TEST");
    qrlb_putback();
    CHECK(g_test_natv_bus.card.seq == 0u && g_test_natv_bus.pills[0].seq == 0u,
          "L38 qrlb_putback clears NATV card & pill");

    g_test_natv_ptr = NULL;
}

int main(void) {
    test_gf256_and_rs();
    test_bch_format();
    test_qr_codec_roundtrip();
    test_optical_luma_scanner();
    test_command_parser();
    test_osd_renderer();
    test_block_state_machine();
    test_natv_cards_and_scanner();

#if defined(__aarch64__)
    const char *target = "AArch64";
#else
    const char *target = "x86_64";
#endif
    printf("TARGET=%s qr_labs_v1: %d passed, %d failed\n", target, g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
