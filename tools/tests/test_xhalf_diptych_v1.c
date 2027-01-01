/*
 * test_xhalf_diptych_v1.c — Exhaustive Host x86_64, WSL2 GCC & WSL2 QEMU AArch64 Unit Suite
 *                           for Wave 54: Fujifilm X-Half "2-in-1 Diptych" & Analog Film Roll
 *                           (`xhalf_diptych_c2_v1`, Levels 36/37/38)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Verifies:
 *   1. Production 1920x1280 Diptych Canvas Layout (exact 3:4 halves 924x1232, 24 px borders & divider)
 *      and compact layout validation.
 *   2. Real 2-JPEG -> Side-by-Side 1920x1280 Diptych JPEG Stitch (White AND Matte-Black borders!):
 *        - Synthesizes vivid distinct Frame A (crimson red) & Frame B (cobalt blue) baseline JPEGs
 *        - Stitches both via `xhalf_compose_diptych_mem()` -> valid decodable Baseline 4:2:0 JPEG
 *        - Decodes stitched JPEGs back and checks outer borders, center divider & 2 px film hairline,
 *          left half-frame color fidelity, and right half-frame color fidelity!
 *        - Optionally dumps `diptych_white_1920x1280.jpg` & `diptych_black_1920x1280.jpg` for Python
 *          SOF0 + PIL verification!
 *   3. Sony 4:2:2 Baseline JPEG + DRI Restart Markers (`FF D0..D7`) + EXIF Orientation 6 (II) & 8 (MM):
 *        - Crafts genuine 4:2:2 (`0x21`) baseline JPEGs with DRI markers & EXIF APP1 II/MM segments
 *        - Verifies EXIF orientation probe, 4:2:2 decode, and 90/270 deg portrait transposition!
 *   4. Sony MPF APP2 Embedded Screennail Probe (both Little-Endian II & Big-Endian MM + corrupt rejection).
 *   5. Instant 0 ms Preemption Yield (`yield_cb` -> `XHALF_ERR_PREEMPTED` in decode & encode!).
 *   6. Analog Film Roll (24-exp & 36-exp) + Combined Diptych+24-exp Roll FSM + Incremental ROLL_###.TXT
 *      Manifest Generation + Manual Finish/Reset Roll (Row 6).
 *   7. DCIM Directory Filter (`105DIPT` excluded), `DIPT_####.JPG` & `ROLL_###.TXT` Parsers,
 *      SD Flush Stability Barrier & UXMB Toast Strings (all <= 47 B).
 *   8. Full `xhalf_diptych_block.c` Runtime State Machine (`-DHOST_TEST`):
 *        - All 7 menu rows (784..790), lazy worker spawn (0 threads & 0 mmap when Off!),
 *          Playback/REC 0 ms yield, atomic FD cap (<= 3), `mmap_live == 0`, & L38 `xhalf_putback()`.
 */
#ifndef HOST_TEST
#define HOST_TEST 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "xhalf_diptych_core.h"

/* =========================================================================
 * Test Accounting
 * ========================================================================= */
static unsigned g_checks = 0u;
static unsigned g_fails  = 0u;

#define CHK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

#define CHKEQ(a, b) do { \
    unsigned long long _va = (unsigned long long)(a); \
    unsigned long long _vb = (unsigned long long)(b); \
    g_checks++; \
    if (_va != _vb) { \
        fprintf(stderr, "FAIL [%s:%d]: %s (%llu / 0x%llx) != %s (%llu / 0x%llx)\n", \
                __FILE__, __LINE__, #a, _va, _va, #b, _vb, _vb); \
        g_fails++; \
    } \
} while (0)

/* =========================================================================
 * Host Stubs for `xhalf_diptych_block.c` Runtime State-Machine Testing
 * ========================================================================= */
struct xhalf_data g_host_xhalf_data;

static xh_u32 g_h_sysmode    = 2u; /* Stills */
static xh_u32 g_h_rec_status = 0u;
static xh_u32 g_h_still_stat = 0u;
static xh_u32 g_h_sleeps     = 0u;
static xh_u32 g_h_spawns     = 0u;
static xh_u32 g_h_toast_cnt  = 0u;
static xh_u32 g_h_toast_acc  = 0u;
static xh_u32 g_h_toast_ms   = 0u;
static char   g_h_last_toast[64];
static int    g_h_poll_events = 0;

xh_u32 host_xh_sysmode(void)    { return g_h_sysmode; }
xh_u32 host_xh_rec_status(void) { return g_h_rec_status; }
xh_u32 host_xh_still_stat(void) { return g_h_still_stat; }
void   host_xh_sleep_ms(xh_u32 ms) { (void)ms; g_h_sleeps++; }
xh_u32 host_xh_label_make(void) { g_host_xhalf_data.label_id = 0x01000701u; return 1u; }
int    host_xh_spawn_worker(void *(*fn)(void *)) {
    (void)fn;
    g_h_spawns++;
    __atomic_store_n(&g_host_xhalf_data.worker_state, XHALF_WORKER_STOPPED, __ATOMIC_RELEASE);
    return 0;
}
void   host_xh_emit_toast(xh_u32 prio, xh_u32 accent, xh_u32 dur_ms, const char *msg) {
    (void)prio;
    g_h_toast_cnt++;
    g_h_toast_acc = accent;
    g_h_toast_ms  = dur_ms;
    xh_copy_cstr(g_h_last_toast, (xh_u32)sizeof(g_h_last_toast), msg ? msg : "");
}
void  *host_xh_alloc_scratch(void) { return calloc(1u, sizeof(struct xhalf_scratch)); }
void   host_xh_free_scratch(void *p) { free(p); }

/* Pull the exact production runtime C unit under HOST_TEST! */
#include "xhalf_diptych_block.c"

int host_xh_poll_and_process(volatile struct xhalf_data *d, xh_u32 mode) {
    (void)mode;
    if (g_h_poll_events > 0) {
        g_h_poll_events--;
        struct xhalf_scratch *sc = xh_alloc_scratch(d);
        CHK(sc != NULL);
        CHKEQ(d->mmap_live, 1u);
        CHK(xh_fd_acquire(d) == 1);
        CHK(xh_fd_acquire(d) == 1);
        CHK(xh_fd_acquire(d) == 1);
        /* 4th concurrent handle MUST be rejected by atomic FD cap (<= 3)! */
        CHK(xh_fd_acquire(d) == 0);
        CHKEQ(d->open_fds, 3u);
        CHKEQ(d->peak_open_fds, 3u);
        CHKEQ(d->fd_cap_blocks, 1u);
        xh_fd_release(d);
        xh_fd_release(d);
        xh_fd_release(d);
        xh_free_scratch(d, sc);
        CHKEQ(d->mmap_live, 0u);
        CHKEQ(d->open_fds, 0u);
        d->diptychs_saved++;
        return 1;
    }
    return 0;
}

/* =========================================================================
 * Synthetic Helpers: Vivid RGB Patterns, EXIF APP1 Injector, 4:2:2+DRI JPEG,
 *                    and Sony MPF APP2 Generator
 * ========================================================================= */
static void fill_solid_pattern(xh_u8 *rgb, xh_u32 w, xh_u32 h,
                               xh_u8 r0, xh_u8 g0, xh_u8 b0,
                               xh_u8 r1, xh_u8 g1, xh_u8 b1, int split_horiz) {
    for (xh_u32 y = 0u; y < h; y++) {
        for (xh_u32 x = 0u; x < w; x++) {
            int second = split_horiz ? (x >= w / 2u) : (y >= h / 2u);
            xh_u8 *p = &rgb[(y * w + x) * 3u];
            p[0] = second ? r1 : r0;
            p[1] = second ? g1 : g0;
            p[2] = second ? b1 : b0;
        }
    }
}

/* Inject EXIF APP1 (Orientation tag 0x0112, II little-endian or MM big-endian) right after SOI */
static xh_u32 inject_exif_orientation(const xh_u8 *src, xh_u32 src_len,
                                      xh_u16 ori, int big_endian,
                                      xh_u8 *dst, xh_u32 dst_cap) {
    static const xh_u8 app1_le[36] = {
        0xFF,0xE1, 0x00,0x22, 'E','x','i','f', 0x00,0x00,
        'I','I', 0x2A,0x00, 0x08,0x00,0x00,0x00,
        0x01,0x00,
        0x12,0x01, 0x03,0x00, 0x01,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00
    };
    static const xh_u8 app1_be[36] = {
        0xFF,0xE1, 0x00,0x22, 'E','x','i','f', 0x00,0x00,
        'M','M', 0x00,0x2A, 0x00,0x00,0x00,0x08,
        0x00,0x01,
        0x01,0x12, 0x00,0x03, 0x00,0x00,0x00,0x01, 0x00,0x01,0x00,0x00,
        0x00,0x00,0x00,0x00
    };
    if (src_len < 2u || src_len + 36u > dst_cap) return 0u;
    dst[0] = src[0];
    dst[1] = src[1];
    memcpy(dst + 2u, big_endian ? app1_be : app1_le, 36u);
    if (big_endian) {
        dst[2u + 28u] = (xh_u8)(ori >> 8u);
        dst[2u + 29u] = (xh_u8)(ori & 0xFFu);
    } else {
        dst[2u + 28u] = (xh_u8)(ori & 0xFFu);
        dst[2u + 29u] = (xh_u8)(ori >> 8u);
    }
    memcpy(dst + 38u, src + 2u, src_len - 2u);
    return src_len + 36u;
}

/* Minimal 4:2:2 Baseline JPEG Encoder WITH DRI Restart Markers (to prove Sony 4:2:2 + DRI decode!) */
static xh_u32 encode_422_dri_jpeg(const xh_u8 *rgb, xh_u32 w, xh_u32 h, xh_u16 dri_interval,
                                  xh_u8 *out_jpg, xh_u32 out_cap, xh_jpg_enc_t *e) {
    xh_zero(e, (xh_u32)sizeof(*e));
    e->out = out_jpg; e->cap = out_cap;
    for (xh_u32 k = 0u; k < 64u; k++) {
        xh_u32 ql = ((xh_u32)XH_Q_LUMA[XH_ZZ[k]] * 20u + 50u) / 100u;
        xh_u32 qc = ((xh_u32)XH_Q_CHROMA[XH_ZZ[k]] * 20u + 50u) / 100u;
        e->qluma[k]   = (xh_u8)(ql < 1u ? 1u : ql);
        e->qchroma[k] = (xh_u8)(qc < 1u ? 1u : qc);
    }
    xh_huff_enc_build(XH_DC_Y_BITS, XH_DC_Y_VALS, &e->hdc_y);
    xh_huff_enc_build(XH_DC_C_BITS, XH_DC_C_VALS, &e->hdc_c);
    xh_huff_enc_build(XH_AC_Y_BITS, XH_AC_Y_VALS, &e->hac_y);
    xh_huff_enc_build(XH_AC_C_BITS, XH_AC_C_VALS, &e->hac_c);

    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xD8u);
    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xDBu); xh_enc_put_be16(e, 67u);
    xh_enc_put_byte(e, 0x00u);
    for (xh_u32 k = 0u; k < 64u; k++) xh_enc_put_byte(e, e->qluma[k]);
    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xDBu); xh_enc_put_be16(e, 67u);
    xh_enc_put_byte(e, 0x01u);
    for (xh_u32 k = 0u; k < 64u; k++) xh_enc_put_byte(e, e->qchroma[k]);

    /* SOF0: Y=2x1 (0x21), Cb=1x1 (0x11), Cr=1x1 (0x11) -> 4:2:2! */
    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xC0u); xh_enc_put_be16(e, 17u);
    xh_enc_put_byte(e, 8u);
    xh_enc_put_be16(e, (xh_u16)h);
    xh_enc_put_be16(e, (xh_u16)w);
    xh_enc_put_byte(e, 3u);
    xh_enc_put_byte(e, 1u); xh_enc_put_byte(e, 0x21u); xh_enc_put_byte(e, 0u);
    xh_enc_put_byte(e, 2u); xh_enc_put_byte(e, 0x11u); xh_enc_put_byte(e, 1u);
    xh_enc_put_byte(e, 3u); xh_enc_put_byte(e, 0x11u); xh_enc_put_byte(e, 1u);

    if (dri_interval > 0u) {
        xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xDDu);
        xh_enc_put_be16(e, 4u);
        xh_enc_put_be16(e, dri_interval);
    }

    xh_enc_write_dht(e, 0x00u, XH_DC_Y_BITS, XH_DC_Y_VALS, 12u);
    xh_enc_write_dht(e, 0x10u, XH_AC_Y_BITS, XH_AC_Y_VALS, 162u);
    xh_enc_write_dht(e, 0x01u, XH_DC_C_BITS, XH_DC_C_VALS, 12u);
    xh_enc_write_dht(e, 0x11u, XH_AC_C_BITS, XH_AC_C_VALS, 162u);

    static const xh_u8 sos_hdr[14] = {
        0xFF,0xDA, 0x00,0x0C, 0x03,
        0x01,0x00, 0x02,0x11, 0x03,0x11,
        0x00,0x3F,0x00
    };
    for (xh_u32 i = 0u; i < 14u; i++) xh_enc_put_byte(e, sos_hdr[i]);

    xh_i32 dc_y = 0, dc_cb = 0, dc_cr = 0;
    xh_i32 yb[2][64], cbb[64], crb[64];
    xh_u32 mcus_w = (w + 15u) / 16u;
    xh_u32 mcus_h = (h + 7u) / 8u;
    xh_u32 total_mcus = mcus_w * mcus_h;
    xh_u32 mcu_idx = 0u, rst_idx = 0u;

    for (xh_u32 my = 0u; my < h; my += 8u) {
        for (xh_u32 mx = 0u; mx < w; mx += 16u) {
            for (xh_u32 i = 0u; i < 64u; i++) { cbb[i] = 0; crb[i] = 0; }
            for (xh_u32 py = 0u; py < 8u; py++) {
                xh_u32 sy = (my + py < h) ? (my + py) : (h - 1u);
                for (xh_u32 px = 0u; px < 16u; px++) {
                    xh_u32 sx = (mx + px < w) ? (mx + px) : (w - 1u);
                    const xh_u8 *p = &rgb[(sy * w + sx) * 3u];
                    xh_i32 R = (xh_i32)p[0], G = (xh_i32)p[1], B = (xh_i32)p[2];
                    xh_i32 Y  = ((306 * R + 601 * G + 117 * B + 512) >> 10) - 128;
                    xh_i32 Cb = ((-173 * R - 339 * G + 512 * B + 512) >> 10);
                    xh_i32 Cr = ((512 * R - 429 * G - 83 * B + 512) >> 10);
                    yb[px >> 3u][py * 8u + (px & 7u)] = Y;
                    xh_u32 ci = py * 8u + (px >> 1u);
                    cbb[ci] += Cb;
                    crb[ci] += Cr;
                }
            }
            for (xh_u32 i = 0u; i < 64u; i++) {
                cbb[i] = (cbb[i] >= 0) ? ((cbb[i] + 1) >> 1) : -(((-cbb[i]) + 1) >> 1);
                crb[i] = (crb[i] >= 0) ? ((crb[i] + 1) >> 1) : -(((-crb[i]) + 1) >> 1);
            }
            xh_enc_block(e, yb[0], e->qluma, &e->hdc_y, &e->hac_y, &dc_y);
            xh_enc_block(e, yb[1], e->qluma, &e->hdc_y, &e->hac_y, &dc_y);
            xh_enc_block(e, cbb, e->qchroma, &e->hdc_c, &e->hac_c, &dc_cb);
            xh_enc_block(e, crb, e->qchroma, &e->hdc_c, &e->hac_c, &dc_cr);

            mcu_idx++;
            if (dri_interval > 0u && mcu_idx < total_mcus && (mcu_idx % dri_interval) == 0u) {
                xh_enc_flush_bits(e);
                xh_enc_put_byte(e, 0xFFu);
                xh_enc_put_byte(e, (xh_u8)(0xD0u + (rst_idx & 7u)));
                rst_idx++;
                dc_y = 0; dc_cb = 0; dc_cr = 0;
            }
        }
    }
    xh_enc_flush_bits(e);
    xh_enc_put_byte(e, 0xFFu); xh_enc_put_byte(e, 0xD9u);
    return e->overflow ? 0u : e->pos;
}

/* Yield counter helper for instant preemption tests */
typedef struct {
    xh_u32 calls;
    xh_u32 abort_at;
} test_yield_ctx_t;

static int test_yield_cb(void *vctx) {
    test_yield_ctx_t *c = (test_yield_ctx_t *)vctx;
    c->calls++;
    return (c->abort_at > 0u && c->calls >= c->abort_at) ? 1 : 0;
}

/* =========================================================================
 * Test 1: Layout Geometry
 * ========================================================================= */
static void test_layouts(void) {
    xhalf_layout_t lay;
    CHK(xhalf_make_layout(XHALF_CANVAS_W, XHALF_CANVAS_H, XHALF_BORDER_PX, XHALF_DIVIDER_PX, &lay) == 1);
    CHKEQ(lay.canvas_w, 1920u);
    CHKEQ(lay.canvas_h, 1280u);
    CHKEQ(lay.half_w, 924u);
    CHKEQ(lay.half_h, 1232u);
    CHKEQ(lay.half_w * 4u, lay.half_h * 3u); /* Exact 3:4 portrait half-frame! */
    CHKEQ(lay.left_x, 24u);
    CHKEQ(lay.left_y, 24u);
    CHKEQ(lay.right_x, 972u);
    CHKEQ(lay.right_y, 24u);

    CHK(xhalf_make_layout(640u, 432u, 16u, 16u, &lay) == 1);
    CHKEQ(lay.half_w, 296u);
    CHKEQ(lay.half_h, 400u);

    CHK(xhalf_make_layout(64u, 64u, 40u, 40u, &lay) == 0);
    CHK(xhalf_make_layout(0u, 480u, 16u, 16u, &lay) == 0);
}

/* =========================================================================
 * Test 2: Full Production 1920x1280 Diptych Stitch (White & Matte-Black!)
 * ========================================================================= */
static void test_production_1920x1280_diptych(const char *dump_dir) {
    const xh_u32 sw = 480u, sh = 320u;
    xh_u8 *src_a_rgb = (xh_u8 *)malloc(sw * sh * 3u);
    xh_u8 *src_b_rgb = (xh_u8 *)malloc(sw * sh * 3u);
    xh_u8 *jpg_a     = (xh_u8 *)malloc(262144u);
    xh_u8 *jpg_b     = (xh_u8 *)malloc(262144u);
    struct xhalf_scratch *sc = (struct xhalf_scratch *)calloc(1u, sizeof(struct xhalf_scratch));
    xh_u8 *verify_rgb = (xh_u8 *)malloc(XHALF_CANVAS_W * XHALF_CANVAS_H * 3u);
    CHK(src_a_rgb && src_b_rgb && jpg_a && jpg_b && sc && verify_rgb);
    if (!src_a_rgb || !src_b_rgb || !jpg_a || !jpg_b || !sc || !verify_rgb) return;

    /* Frame A: Vivid Crimson Red (220, 35, 45) on top / Warm Coral (230, 70, 50) on bottom */
    fill_solid_pattern(src_a_rgb, sw, sh, 220u, 35u, 45u, 230u, 70u, 50u, 0);
    /* Frame B: Vivid Cobalt Blue (30, 75, 225) on top / Deep Teal (25, 130, 215) on bottom */
    fill_solid_pattern(src_b_rgb, sw, sh, 30u, 75u, 225u, 25u, 130u, 215u, 0);

    xh_u32 len_a = 0u, len_b = 0u;
    CHKEQ(xhalf_jpeg_encode_rgb(src_a_rgb, sw, sh, 92u, jpg_a, 262144u, &len_a, &sc->enc, NULL, NULL), XHALF_OK);
    CHKEQ(xhalf_jpeg_encode_rgb(src_b_rgb, sw, sh, 92u, jpg_b, 262144u, &len_b, &sc->enc, NULL, NULL), XHALF_OK);
    CHK(len_a > 500u && jpg_a[0] == 0xFFu && jpg_a[1] == 0xD8u && jpg_a[len_a - 2u] == 0xFFu && jpg_a[len_a - 1u] == 0xD9u);
    CHK(len_b > 500u && jpg_b[0] == 0xFFu && jpg_b[1] == 0xD8u && jpg_b[len_b - 2u] == 0xFFu && jpg_b[len_b - 1u] == 0xD9u);

    for (xh_u32 theme = 0u; theme <= 1u; theme++) {
        xh_u32 out_len = 0u;
        xhalf_err_t er = xhalf_compose_diptych_mem(
            jpg_a, len_a, 1u,
            jpg_b, len_b, 1u,
            theme, XHALF_JPEG_QUALITY, NULL,
            sc->rgb_canvas, (xh_u32)sizeof(sc->rgb_canvas),
            sc->out_jpg, (xh_u32)sizeof(sc->out_jpg), &out_len,
            &sc->dec, &sc->enc, NULL, NULL);
        CHKEQ(er, XHALF_OK);
        CHK(out_len > 2000u && out_len < XHALF_MAX_OUT_JPG_BYTES);
        CHKEQ(sc->out_jpg[0], 0xFFu);
        CHKEQ(sc->out_jpg[1], 0xD8u);
        CHKEQ(sc->out_jpg[out_len - 2u], 0xFFu);
        CHKEQ(sc->out_jpg[out_len - 1u], 0xD9u);

        /* Decode stitched 1920x1280 JPEG back and verify borders + divider + both halves! */
        memset(verify_rgb, 0x80, XHALF_CANVAS_W * XHALF_CANVAS_H * 3u);
        er = xhalf_jpeg_decode_into_rect(
            sc->out_jpg, out_len, 1u,
            verify_rgb, XHALF_CANVAS_W, XHALF_CANVAS_H,
            0u, 0u, XHALF_CANVAS_W, XHALF_CANVAS_H,
            &sc->dec, NULL, NULL);
        CHKEQ(er, XHALF_OK);

        /* Check 4 outer border regions */
        const xh_u32 bpts[4][2] = { { 10u, 10u }, { 1910u, 10u }, { 10u, 1270u }, { 1910u, 1270u } };
        for (xh_u32 k = 0u; k < 4u; k++) {
            const xh_u8 *bp = &verify_rgb[(bpts[k][1] * XHALF_CANVAS_W + bpts[k][0]) * 3u];
            if (theme == XHALF_THEME_WHITE) {
                CHK(bp[0] >= 235u && bp[1] >= 235u && bp[2] >= 235u);
            } else {
                CHK(bp[0] <= 25u && bp[1] <= 25u && bp[2] <= 25u);
            }
        }
        /* Check center divider matte & subtle 2 px hairline (x = 959..960) */
        const xh_u8 *dm = &verify_rgb[(640u * XHALF_CANVAS_W + 952u) * 3u];
        const xh_u8 *hl = &verify_rgb[(640u * XHALF_CANVAS_W + 959u) * 3u];
        if (theme == XHALF_THEME_WHITE) {
            CHK(dm[0] >= 235u && dm[1] >= 235u && dm[2] >= 235u);
            CHK(hl[0] <= dm[0]); /* subtle darker silver hairline inside white divider */
        } else {
            CHK(dm[0] <= 25u && dm[1] <= 25u && dm[2] <= 25u);
            CHK(hl[0] >= dm[0]); /* subtle lighter graphite hairline inside black divider */
        }

        /* Left half interior (Frame A = Crimson Red) */
        const xh_u8 *la = &verify_rgb[(400u * XHALF_CANVAS_W + 480u) * 3u];
        CHK(la[0] >= 185u && la[1] <= 75u && la[2] <= 80u);

        /* Right half interior (Frame B = Cobalt Blue) */
        const xh_u8 *rb = &verify_rgb[(400u * XHALF_CANVAS_W + 1440u) * 3u];
        CHK(rb[2] >= 185u && rb[0] <= 70u && rb[1] <= 110u);

        if (dump_dir && dump_dir[0] != '\0') {
            char fpath[512];
            snprintf(fpath, sizeof(fpath), "%s/%s", dump_dir,
                     (theme == XHALF_THEME_WHITE) ? "diptych_white_1920x1280.jpg"
                                                  : "diptych_black_1920x1280.jpg");
            FILE *fp = fopen(fpath, "wb");
            CHK(fp != NULL);
            if (fp) {
                CHKEQ(fwrite(sc->out_jpg, 1u, out_len, fp), out_len);
                fclose(fp);
            }
        }
    }

    free(verify_rgb);
    free(sc);
    free(jpg_b);
    free(jpg_a);
    free(src_b_rgb);
    free(src_a_rgb);
}

/* =========================================================================
 * Test 3: 4:2:2 + DRI Restart Markers + EXIF Orientation (II=6 & MM=8)
 * ========================================================================= */
static void test_422_dri_exif_orientation(void) {
    const xh_u32 sw = 160u, sh = 120u;
    xh_u8 *rgb_a   = (xh_u8 *)malloc(sw * sh * 3u);
    xh_u8 *rgb_b   = (xh_u8 *)malloc(sw * sh * 3u);
    xh_u8 *raw_a   = (xh_u8 *)malloc(65536u);
    xh_u8 *raw_b   = (xh_u8 *)malloc(65536u);
    xh_u8 *exif_a  = (xh_u8 *)malloc(65536u);
    xh_u8 *exif_b  = (xh_u8 *)malloc(65536u);
    xh_u8 *canvas  = (xh_u8 *)malloc(640u * 432u * 3u);
    xh_u8 *out_jpg = (xh_u8 *)malloc(262144u);
    xh_u8 *dec_rgb = (xh_u8 *)malloc(640u * 432u * 3u);
    xh_jpg_dec_t *dec = (xh_jpg_dec_t *)calloc(1u, sizeof(xh_jpg_dec_t));
    xh_jpg_enc_t *enc = (xh_jpg_enc_t *)calloc(1u, sizeof(xh_jpg_enc_t));
    CHK(rgb_a && rgb_b && raw_a && raw_b && exif_a && exif_b && canvas && out_jpg && dec_rgb && dec && enc);
    if (!rgb_a || !rgb_b || !raw_a || !raw_b || !exif_a || !exif_b || !canvas || !out_jpg || !dec_rgb || !dec || !enc) return;

    /* Top half = Emerald Green (30,210,60), Bottom half = Vivid Magenta (220,30,200) */
    fill_solid_pattern(rgb_a, sw, sh, 30u, 210u, 60u, 220u, 30u, 200u, 0);
    /* Top half = Vivid Gold (240,190,25), Bottom half = Deep Cyan (20,180,220) */
    fill_solid_pattern(rgb_b, sw, sh, 240u, 190u, 25u, 20u, 180u, 220u, 0);

    xh_u32 la = encode_422_dri_jpeg(rgb_a, sw, sh, 3u, raw_a, 65536u, enc);
    xh_u32 lb = encode_422_dri_jpeg(rgb_b, sw, sh, 4u, raw_b, 65536u, enc);
    CHK(la > 300u && lb > 300u);

    /* Attach EXIF Orientation=6 (90 deg CW, Little-Endian II) on A & Orientation=8 (270 deg CW, Big-Endian MM) on B */
    xh_u32 ea = inject_exif_orientation(raw_a, la, 6u, 0, exif_a, 65536u);
    xh_u32 eb = inject_exif_orientation(raw_b, lb, 8u, 1, exif_b, 65536u);
    CHKEQ(xhalf_probe_exif_orientation(exif_a, ea), 6u);
    CHKEQ(xhalf_probe_exif_orientation(exif_b, eb), 8u);
    CHKEQ(xhalf_probe_exif_orientation(raw_a, la), 1u);

    xhalf_layout_t lay;
    CHK(xhalf_make_layout(640u, 432u, 16u, 16u, &lay) == 1);
    xh_u32 out_len = 0u;
    /* Pass ori=0 so compose_diptych_mem auto-probes EXIF orientation! */
    CHKEQ(xhalf_compose_diptych_mem(
        exif_a, ea, 0u,
        exif_b, eb, 0u,
        XHALF_THEME_WHITE, 92u, &lay,
        canvas, 640u * 432u * 3u,
        out_jpg, 262144u, &out_len,
        dec, enc, NULL, NULL), XHALF_OK);
    CHK(out_len > 800u);

    CHKEQ(xhalf_jpeg_decode_into_rect(out_jpg, out_len, 1u, dec_rgb, 640u, 432u, 0u, 0u, 640u, 432u, dec, NULL, NULL), XHALF_OK);

    /* For Orientation 6 (90 CW): original TOP (Emerald) becomes RIGHT side of left half; BOTTOM (Magenta) becomes LEFT side! */
    const xh_u8 *a_left_side  = &dec_rgb[(216u * 640u + (lay.left_x + 40u)) * 3u];
    const xh_u8 *a_right_side = &dec_rgb[(216u * 640u + (lay.left_x + lay.half_w - 40u)) * 3u];
    CHK(a_left_side[0] > 160u && a_left_side[2] > 150u && a_left_side[1] < 90u);   /* Magenta */
    CHK(a_right_side[1] > 160u && a_right_side[0] < 90u && a_right_side[2] < 110u); /* Emerald */

    /* For Orientation 8 (270 CW): original TOP (Gold) becomes LEFT side of right half; BOTTOM (Cyan) becomes RIGHT side! */
    const xh_u8 *b_left_side  = &dec_rgb[(216u * 640u + (lay.right_x + 40u)) * 3u];
    const xh_u8 *b_right_side = &dec_rgb[(216u * 640u + (lay.right_x + lay.half_w - 40u)) * 3u];
    CHK(b_left_side[0] > 180u && b_left_side[1] > 140u && b_left_side[2] < 80u);  /* Gold */
    CHK(b_right_side[1] > 130u && b_right_side[2] > 170u && b_right_side[0] < 80u); /* Cyan */

    /* Verify 0 ms preemption yield works inside both decode AND encode! */
    test_yield_ctx_t yc = { 0u, 2u };
    CHKEQ(xhalf_compose_diptych_mem(
        exif_a, ea, 6u, exif_b, eb, 8u,
        XHALF_THEME_BLACK, 90u, &lay,
        canvas, 640u * 432u * 3u,
        out_jpg, 262144u, &out_len,
        dec, enc, test_yield_cb, &yc), XHALF_ERR_PREEMPTED);
    CHK(yc.calls == 2u);

    yc.calls = 0u; yc.abort_at = 3u;
    CHKEQ(xhalf_jpeg_encode_rgb(canvas, 640u, 432u, 90u, out_jpg, 262144u, &out_len, enc, test_yield_cb, &yc), XHALF_ERR_PREEMPTED);
    CHK(yc.calls == 3u);

    free(enc); free(dec); free(dec_rgb); free(out_jpg); free(canvas);
    free(exif_b); free(exif_a); free(raw_b); free(raw_a); free(rgb_b); free(rgb_a);
}

/* =========================================================================
 * Test 4: Sony MPF Embedded Screennail Probe (II & MM)
 * ========================================================================= */
static void test_mpf_probe(void) {
    /* Synthetic SOI + APP2 "MPF\0" with 2 MP entries (Entry 1 @ rel offset 0x18000, size 123456) */
    xh_u8 hdr_le[128];
    memset(hdr_le, 0, sizeof(hdr_le));
    hdr_le[0] = 0xFFu; hdr_le[1] = 0xD8u;
    hdr_le[2] = 0xFFu; hdr_le[3] = 0xE2u;
    hdr_le[4] = 0x00u; hdr_le[5] = 0x62u; /* seg len = 98 */
    hdr_le[6] = 'M'; hdr_le[7] = 'P'; hdr_le[8] = 'F'; hdr_le[9] = 0x00u;
    /* TIFF base is at file offset 10 (0x0A) */
    xh_u8 *t = &hdr_le[10];
    t[0] = 'I'; t[1] = 'I'; t[2] = 0x2Au; t[3] = 0x00u;
    t[4] = 0x08u; /* IFD0 @ +8 */
    t[8] = 0x02u; /* 2 entries */
    /* Entry 0: tag 0xB001 (NumberOfImages) = 2 */
    t[10] = 0x01u; t[11] = 0xB0u; t[12] = 0x04u; t[14] = 0x01u; t[18] = 0x02u;
    /* Entry 1: tag 0xB002 (MPEntry) @ offset 38 (0x26) */
    t[22] = 0x02u; t[23] = 0xB0u; t[24] = 0x07u; t[26] = 0x20u; t[30] = 0x26u;
    /* MPEntry[1] @ t + 38 + 16 = t + 54: size = 123456 (0x0001E240), off = 0x00018000 */
    t[58] = 0x40u; t[59] = 0xE2u; t[60] = 0x01u; t[61] = 0x00u;
    t[62] = 0x00u; t[63] = 0x80u; t[64] = 0x01u; t[65] = 0x00u;

    xh_u32 poff = 0u, psz = 0u;
    CHK(xhalf_probe_mpf_preview(hdr_le, sizeof(hdr_le), 12000000ULL, &poff, &psz) == 1);
    CHKEQ(poff, 10u + 0x18000u);
    CHKEQ(psz, 123456u);
    /* Reject if preview extends past actual file_len */
    CHK(xhalf_probe_mpf_preview(hdr_le, sizeof(hdr_le), 50000ULL, &poff, &psz) == 0);

    /* Big-endian MM variant */
    xh_u8 hdr_be[128];
    memset(hdr_be, 0, sizeof(hdr_be));
    hdr_be[0] = 0xFFu; hdr_be[1] = 0xD8u;
    hdr_be[2] = 0xFFu; hdr_be[3] = 0xE2u;
    hdr_be[4] = 0x00u; hdr_be[5] = 0x62u;
    hdr_be[6] = 'M'; hdr_be[7] = 'P'; hdr_be[8] = 'F'; hdr_be[9] = 0x00u;
    t = &hdr_be[10];
    t[0] = 'M'; t[1] = 'M'; t[2] = 0x00u; t[3] = 0x2Au;
    t[7] = 0x08u;
    t[9] = 0x02u;
    t[10] = 0xB0u; t[11] = 0x01u; t[13] = 0x04u; t[17] = 0x01u; t[21] = 0x02u;
    t[22] = 0xB0u; t[23] = 0x02u; t[25] = 0x07u; t[29] = 0x20u; t[33] = 0x26u;
    /* MPEntry[1] @ t + 54: size = 65536 (0x00010000), off = 0x00020000 */
    t[59] = 0x01u; t[60] = 0x00u; t[61] = 0x00u;
    t[63] = 0x02u; t[64] = 0x00u; t[65] = 0x00u;
    CHK(xhalf_probe_mpf_preview(hdr_be, sizeof(hdr_be), 12000000ULL, &poff, &psz) == 1);
    CHKEQ(poff, 10u + 0x20000u);
    CHKEQ(psz, 65536u);
}

/* =========================================================================
 * Test 5: Analog Film Roll (24 / 36 exp) & Combined Diptych+24-exp FSM + Manifest
 * ========================================================================= */
static void test_analog_roll_and_diptych_fsm(void) {
    xhalf_fsm_t f;
    xhalf_fsm_init(&f);

    /* 5A. 24-exp Analog Film Roll */
    xhalf_fsm_select_mode(&f, XHALF_MODE_ROLL_24);
    CHKEQ(f.active_mode, XHALF_MODE_ROLL_24);
    CHKEQ(f.roll_target, 24u);

    char man_a[2048], man_b[2048];
    man_a[0] = '\0';
    xh_u32 man_len = 0u;
    for (xh_u32 s = 1u; s <= 24u; s++) {
        xh_u32 exp_c = 0u, tgt = 0u, rid = 0u;
        xh_u32 ev = xhalf_fsm_on_still(&f, 0x1000u + s, &exp_c, &tgt, &rid);
        CHKEQ(exp_c, s);
        CHKEQ(tgt, 24u);
        CHKEQ(rid, 1u);
        CHK((ev & XHALF_EV_ROLL_STEP) != 0u);
        CHK((ev & (XHALF_EV_FRAME_A | XHALF_EV_STITCH_READY)) == 0u);
        if (s < 24u) {
            CHK((ev & XHALF_EV_ROLL_COMPLETE) == 0u);
        } else {
            CHK((ev & XHALF_EV_ROLL_COMPLETE) != 0u);
        }
        char rel[32];
        snprintf(rel, sizeof(rel), "100MSDCF/DSC0%04u.JPG", s);
        man_len = xhalf_build_roll_manifest(
            man_a, man_len, rid, exp_c, tgt,
            (s == 24u) ? "COMPLETE" : "ACTIVE",
            XHALF_MODE_ROLL_24, rel, man_b, (xh_u32)sizeof(man_b));
        CHK(man_len > 60u);
        memcpy(man_a, man_b, man_len + 1u);
    }
    CHKEQ(f.rolls_completed, 1u);
    CHKEQ(f.roll_exp, 0u);
    CHKEQ(f.roll_id, 2u);
    CHK(strstr(man_a, "ROLL=001\n") != NULL);
    CHK(strstr(man_a, "TARGET=24\n") != NULL);
    CHK(strstr(man_a, "EXPOSURES=24\n") != NULL);
    CHK(strstr(man_a, "STATUS=COMPLETE\n") != NULL);
    CHK(strstr(man_a, "01 100MSDCF/DSC00001.JPG\n") != NULL);
    CHK(strstr(man_a, "24 100MSDCF/DSC00024.JPG\n") != NULL);

    /* 5B. 36-exp Analog Film Roll */
    xhalf_fsm_select_mode(&f, XHALF_MODE_ROLL_36);
    CHKEQ(f.roll_target, 36u);
    for (xh_u32 s = 1u; s <= 36u; s++) {
        xh_u32 exp_c = 0u, tgt = 0u, rid = 0u;
        xh_u32 ev = xhalf_fsm_on_still(&f, 0x2000u + s, &exp_c, &tgt, &rid);
        CHKEQ(exp_c, s);
        CHKEQ(tgt, 36u);
        CHKEQ(rid, 2u);
        if (s == 36u) CHK((ev & XHALF_EV_ROLL_COMPLETE) != 0u);
        else          CHK((ev & XHALF_EV_ROLL_COMPLETE) == 0u);
    }
    CHKEQ(f.rolls_completed, 2u);
    CHKEQ(f.roll_exp, 0u);
    CHKEQ(f.roll_id, 3u);

    /* 5C. Combined Diptych + 24-exp Roll: 12 Frame-A + 12 Stitch-Ready + 1 Roll Complete! */
    xhalf_fsm_select_mode(&f, XHALF_MODE_DIPTYCH_ROLL24);
    xh_u32 n_fa = 0u, n_st = 0u, n_rc = 0u;
    for (xh_u32 s = 1u; s <= 24u; s++) {
        xh_u32 exp_c = 0u, tgt = 0u, rid = 0u;
        xh_u32 ev = xhalf_fsm_on_still(&f, 0x3000u + s, &exp_c, &tgt, &rid);
        if (ev & XHALF_EV_FRAME_A)      n_fa++;
        if (ev & XHALF_EV_STITCH_READY) n_st++;
        if (ev & XHALF_EV_ROLL_COMPLETE) n_rc++;
    }
    CHKEQ(n_fa, 12u);
    CHKEQ(n_st, 12u);
    CHKEQ(n_rc, 1u);
    CHKEQ(f.diptychs_saved, 12u);
    CHKEQ(f.rolls_completed, 3u);
    CHKEQ(f.has_frame_a, 0u);

    /* 5D. Manual Finish / Reset Roll mid-roll after 5 shots (with pending Frame A!) */
    for (xh_u32 s = 1u; s <= 5u; s++) {
        (void)xhalf_fsm_on_still(&f, 0x4000u + s, NULL, NULL, NULL);
    }
    CHKEQ(f.roll_exp, 5u);
    CHKEQ(f.has_frame_a, 1u);
    xhalf_fsm_select_mode(&f, XHALF_MODE_FINISH_RESET);
    CHKEQ(f.rolls_completed, 4u);
    CHKEQ(f.roll_exp, 0u);
    CHKEQ(f.has_frame_a, 0u);
    CHKEQ(f.roll_id, 5u);
}

/* =========================================================================
 * Test 6: DCIM Filter, Sequence Parsers, Stability Barrier & UXMB Toasts
 * ========================================================================= */
static void test_dcim_parsers_and_toasts(void) {
    CHK(xhalf_is_camera_dcim_dir("100MSDCF") == 1);
    CHK(xhalf_is_camera_dcim_dir("101MSDCF") == 1);
    CHK(xhalf_is_camera_dcim_dir("10050829") == 1);
    CHK(xhalf_is_camera_dcim_dir("105DIPT")  == 0);
    CHK(xhalf_is_camera_dcim_dir("104CROP")  == 0);
    CHK(xhalf_is_camera_dcim_dir("105UHDR")  == 0);
    CHK(xhalf_is_camera_dcim_dir("102MOTN")  == 0);
    CHK(xhalf_is_camera_dcim_dir(".")        == 0);
    CHK(xhalf_is_camera_dcim_dir("100")      == 0);

    xh_u32 seq = 0u;
    CHK(xhalf_parse_dipt_seq("DIPT_0042.JPG", &seq) == 1); CHKEQ(seq, 42u);
    CHK(xhalf_parse_dipt_seq("dipt_0001.jpg", &seq) == 1); CHKEQ(seq, 1u);
    CHK(xhalf_parse_dipt_seq("DIPT_0042.TMP", &seq) == 0);
    CHK(xhalf_parse_roll_seq("ROLL_007.TXT", &seq) == 1);  CHKEQ(seq, 7u);
    CHK(xhalf_parse_roll_seq("ROLL_007.TMP", &seq) == 0);

    char nm[32];
    (void)xhalf_format_dipt_name(nm, sizeof(nm), 12u, ".JPG");
    CHK(strcmp(nm, "DIPT_0012.JPG") == 0);
    (void)xhalf_format_roll_name(nm, sizeof(nm), 3u, ".TXT");
    CHK(strcmp(nm, "ROLL_003.TXT") == 0);

    xhalf_size_barrier_t b;
    memset(&b, 0, sizeof(b));
    CHK(xhalf_barrier_step(&b, 1u, 0xABCDu, 50000ULL) == 0); /* still writing */
    CHK(xhalf_barrier_step(&b, 0u, 0xABCDu, 50000ULL) == 0); /* poll 1 */
    CHK(xhalf_barrier_step(&b, 0u, 0xABCDu, 60000ULL) == 0); /* size changed -> reset */
    CHK(xhalf_barrier_step(&b, 0u, 0xABCDu, 60000ULL) == 1); /* poll 2 stable! */

    /* Exact UXMB toasts (all <= 47 B!) */
    char t[48];
    for (xh_u32 m = 0u; m < XHALF_MODE_COUNT; m++) {
        xh_u32 l = xhalf_format_mode_toast(t, m);
        CHK(l > 0u && l <= 47u);
    }
    CHK(xhalf_format_frame1_toast(t, 0u, 0u) <= 47u);
    CHK(strcmp(t, "X-HALF \xC2\xB7 FRAME 1/2 CAPTURED") == 0);
    CHK(xhalf_format_dipt_saved_toast(t, 1u) <= 47u);
    CHK(strcmp(t, "X-HALF \xC2\xB7 DIPT_0001.JPG SAVED") == 0);
    CHK(xhalf_format_roll_exp_toast(t, 7u, 24u) <= 47u);
    CHK(strcmp(t, "X-HALF \xC2\xB7 ROLL 07/24") == 0);
    CHK(xhalf_format_roll_complete_toast(t, 24u) <= 47u);
    CHK(strcmp(t, "ROLL COMPLETE \xC2\xB7 24/24") == 0);
}

/* =========================================================================
 * Test 7: Full `xhalf_diptych_block.c` Runtime Lifecycle (`HOST_TEST`)
 * ========================================================================= */
static void test_runtime_block_lifecycle(void) {
    memset(&g_host_xhalf_data, 0, sizeof(g_host_xhalf_data));
    g_h_sysmode = 2u; g_h_rec_status = 0u; g_h_still_stat = 0u;
    g_h_sleeps = 0u; g_h_spawns = 0u; g_h_toast_cnt = 0u; g_h_poll_events = 0;

    CHKEQ(xhalf_avail(), 0u); /* Ver. 2.01: 0 = ENABLED */
    CHKEQ(xhalf_cond(),  1u); /* Ver. 2.01: 1 = VISIBLE */
    CHKEQ(g_host_xhalf_data.label, 1u);
    CHKEQ(xhalf_get(), 0u);
    CHKEQ(g_h_spawns, 0u);    /* Strictly 0 threads when Off! */
    CHKEQ(g_host_xhalf_data.mmap_live, 0u);

    /* Stage & commit Row 0 (Off): still 0 spawns! */
    CHKEQ(xhalf_set(0u), 1u);
    CHKEQ(xhalf_get(), 0u);
    CHKEQ(xhalf_commit(784u), 1u);
    CHKEQ(g_h_spawns, 0u);
    CHKEQ(g_host_xhalf_data.mode, (xh_u32)XHALF_MODE_OFF);

    /* Commit Row 1 (2-in-1 Diptych White, alias 785): spawns lazy worker once! */
    CHKEQ(xhalf_set(1u), 1u);
    CHKEQ(xhalf_get(), 1u);
    CHKEQ(xhalf_commit(785u), 1u);
    CHKEQ(g_host_xhalf_data.mode, (xh_u32)XHALF_MODE_DIPTYCH_WHITE);
    CHKEQ(g_h_spawns, 1u);
    CHK(strstr(g_h_last_toast, "WHITE") != NULL);

    /* Worker step in Playback (sysmode==4): 0 ms yield! */
    g_h_sysmode = 4u;
    g_h_poll_events = 1;
    CHKEQ(xh_worker_step(&g_host_xhalf_data), 1);
    CHKEQ(g_host_xhalf_data.playback_yields, 1u);
    CHKEQ(g_h_poll_events, 1); /* Did NOT touch SD in Playback! */

    /* Worker step in Movie REC (rec_status==1): yields! */
    g_h_sysmode = 2u; g_h_rec_status = 1u;
    CHKEQ(xh_worker_step(&g_host_xhalf_data), 1);
    CHKEQ(g_h_poll_events, 1);

    /* Worker step in Stills idle: processes event, verifies mmap_live==0 & FD cap <= 3! */
    g_h_rec_status = 0u;
    CHKEQ(xh_worker_step(&g_host_xhalf_data), 1);
    CHKEQ(g_h_poll_events, 0);
    CHKEQ(g_host_xhalf_data.diptychs_saved, 1u);
    CHKEQ(g_host_xhalf_data.mmap_live, 0u);
    CHKEQ(g_host_xhalf_data.open_fds, 0u);

    /* Commit Row 5 (Diptych + 24-exp Roll, alias 789) & Row 6 (Finish / Reset Roll, alias 790) */
    CHKEQ(xhalf_commit(789u), 1u);
    CHKEQ(g_host_xhalf_data.mode, (xh_u32)XHALF_MODE_DIPTYCH_ROLL24);
    CHKEQ(g_host_xhalf_data.roll_target, 24u);
    g_host_xhalf_data.roll_exp    = 6u;
    g_host_xhalf_data.has_frame_a = 1u;
    CHKEQ(xhalf_commit(790u), 1u);
    CHKEQ(g_host_xhalf_data.roll_exp, 0u);
    CHKEQ(g_host_xhalf_data.has_frame_a, 0u);
    CHKEQ(g_host_xhalf_data.rolls_completed, 1u);
    CHKEQ(xhalf_get(), (xh_u32)XHALF_MODE_FINISH_RESET);   /* menu row 6 committed cleanly! */
    CHKEQ(g_host_xhalf_data.mode, (xh_u32)XHALF_MODE_DIPTYCH_ROLL24); /* active shooting mode preserved! */

    /* Level 38 Put-Back clean shutdown */
    xhalf_putback();
    CHKEQ(g_host_xhalf_data.mode, (xh_u32)XHALF_MODE_OFF);
    CHKEQ(g_host_xhalf_data.shutdown, 1u);
    CHKEQ(g_host_xhalf_data.worker_state, XHALF_WORKER_STOPPED);
    CHKEQ(g_host_xhalf_data.mmap_live, 0u);
    CHKEQ(g_host_xhalf_data.open_fds, 0u);
    CHKEQ(xh_worker_step(&g_host_xhalf_data), 0); /* worker exits immediately! */
}

int main(int argc, char **argv) {
    const char *dump_dir = (argc > 1) ? argv[1] : NULL;
#ifdef __aarch64__
    printf("TARGET=AArch64\n");
#else
    printf("TARGET=Host\n");
#endif
    test_layouts();
    test_production_1920x1280_diptych(dump_dir);
    test_422_dri_exif_orientation();
    test_mpf_probe();
    test_analog_roll_and_diptych_fsm();
    test_dcim_parsers_and_toasts();
    test_runtime_block_lifecycle();

    if (g_fails != 0u) {
        fprintf(stderr, "FAILED %u / %u XHALF_DIPTYCH ASSERTIONS\n", g_fails, g_checks);
        return 1;
    }
    printf("ALL %u XHALF_DIPTYCH UNIT ASSERTIONS PASSED\n", g_checks);
    return 0;
}
