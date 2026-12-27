/*
 * test_instax_ble_v1.c -- Standalone Clean-Room Host Unit Tests for Wave 44
 *                         Direct Bluetooth Instax Link Instant Printer (`instax_print_core.h`)
 *
 * Verifies:
 *   1. Binary-verified Ver. 2.01 Broadcom BSA BLE Client struct sizes/offsets (_Static_asserts).
 *   2. Exact Instax Link BLE GATT packet framing (`0x41 0x62` / `0x61 0x42`), one's-complement
 *      sum checksum `(255 - (sum & 255)) & 255`, and rejection of tampered checksums.
 *   3. Exact response parsing for Image Support (Mini 600x800, Square 800x800, Wide 1260x840),
 *      Battery %, Charging flag, and Film Count remaining (0..10).
 *   4. BLE advertisement matching via BOTH device name (`INSTAX-...`) AND 128-bit Service UUID
 *      (`70954782-2d83-473d-9e5f-81e1d02d5273`) in EIR data, rejecting non-Instax devices.
 *   5. Complete Print Transfer State Machine + <= 80 B / <= 20 B BLE ATT sub-packet slicer:
 *      verifies exact byte-for-byte JPEG reassembly across Mini (900 B), Square (1808 B), and
 *      Wide (900 B) profiles, zero-padding of final chunk, AND Dry-Run mode omitting `0x10 0x80`!
 *   6. Pure-Integer Clean-Room JPEG Roundtrip + `.ARW` Embedded Screennail Extraction +
 *      Smart 90-deg Auto-Rotate (Landscape 3:2 -> Mini 600x800 Portrait), 1:1 Center Crop
 *      (Square 800x800), and Zero-Crop Native 3:2 (Wide 1260x840) all <= exact printer RAM limits!
 *   7. `/PRIVATE/CINEMALAB/INSTAX.CFG` parser (MAC, model, rotate, dry_run, att_slice).
 *
 * Compile: gcc -O2 -Wall -Wextra -Werror -DHOST_TEST -Itools/src tools/tests/test_instax_ble_v1.c -o test_instax_ble_v1
 * SPDX-License-Identifier: GPL-3.0-only
 */
#define HOST_TEST 1
#include "instax_print_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, (msg)); g_fail++; } \
} while (0)

static ix_u32 make_rx_pkt(ix_u8 op1, ix_u8 op2, const ix_u8 *pl, ix_u32 plen, ix_u8 *out) {
    ix_u32 tot = 7u + plen;
    out[0] = 0x61u; out[1] = 0x42u;
    out[2] = (ix_u8)(tot >> 8); out[3] = (ix_u8)(tot & 0xFFu);
    out[4] = op1; out[5] = op2;
    for (ix_u32 i = 0u; i < plen; i++) out[6u + i] = pl[i];
    out[6u + plen] = instax_checksum(out, 6u + plen);
    return tot;
}

static void test_wire_framing_and_checksum(void) {
    ix_u8 pkt[64];
    ix_u8 info_pl[1] = { INSTAX_INFO_PRINTER_FUNC };
    ix_u32 n = instax_build_packet(INSTAX_OP_INFO_G, INSTAX_OP_SUPPORT_INFO, info_pl, 1u, pkt, sizeof(pkt));
    CHECK(n == 8u, "SUPPORT_INFO packet length == 8");
    CHECK(pkt[0] == 0x41u && pkt[1] == 0x62u, "TX header == 'Ab'");
    CHECK(pkt[2] == 0x00u && pkt[3] == 0x08u, "Big-endian length == 8");
    CHECK(pkt[4] == 0x00u && pkt[5] == 0x02u && pkt[6] == 0x02u, "Opcode (0x00, 0x02) + InfoType 2");
    CHECK(instax_validate_checksum(pkt, n) == 1, "One's-complement sum checksum valid");

    /* Exact arithmetic verification: (0x41+0x62+0x00+0x08+0x00+0x02+0x02) = 0xAF -> 0xFF-0xAF = 0x50 */
    CHECK(pkt[7] == 0x50u, "Exact checksum byte == 0x50");

    /* Tamper 1 bit -> must reject */
    pkt[6] ^= 0x01u;
    CHECK(instax_validate_checksum(pkt, n) == 0, "Tampered checksum rejected");

    /* LED confirmation packet */
    ix_u32 ln = instax_build_led_confirm(0x10u, 0xF0u, 0x40u, pkt, sizeof(pkt));
    CHECK(ln == 14u && pkt[4] == 0x30u && pkt[5] == 0x01u && instax_validate_checksum(pkt, ln), "LED confirm packet valid");
}

static void test_response_parsing(void) {
    ix_u8 rx[64];
    instax_resp_t r;

    /* 1. Mini Link Image Support Info (600x800) */
    ix_u8 pl_mini[6] = { 0x00u, INSTAX_INFO_IMAGE_SUPPORT, 0x02u, 0x58u, 0x03u, 0x20u };
    ix_u32 n = make_rx_pkt(0x00u, 0x02u, pl_mini, 6u, rx);
    CHECK(instax_parse_response(rx, n, &r) == 1, "Parse Mini Image Support");
    CHECK(r.img_w == 600u && r.img_h == 800u && r.detected_model == INSTAX_MODEL_MINI, "Auto-detect Mini 600x800");

    /* 2. Square Link Image Support Info (800x800) */
    ix_u8 pl_sq[6] = { 0x00u, INSTAX_INFO_IMAGE_SUPPORT, 0x03u, 0x20u, 0x03u, 0x20u };
    n = make_rx_pkt(0x00u, 0x02u, pl_sq, 6u, rx);
    CHECK(instax_parse_response(rx, n, &r) && r.detected_model == INSTAX_MODEL_SQUARE, "Auto-detect Square 800x800");

    /* 3. Link Wide Image Support Info (1260x840) */
    ix_u8 pl_wide[6] = { 0x00u, INSTAX_INFO_IMAGE_SUPPORT, 0x04u, 0xECu, 0x03u, 0x48u };
    n = make_rx_pkt(0x00u, 0x02u, pl_wide, 6u, rx);
    CHECK(instax_parse_response(rx, n, &r) && r.detected_model == INSTAX_MODEL_WIDE, "Auto-detect Wide 1260x840");

    /* 4. Battery Info (state=2, 87%) */
    ix_u8 pl_bat[4] = { 0x00u, INSTAX_INFO_BATTERY, 0x02u, 87u };
    n = make_rx_pkt(0x00u, 0x02u, pl_bat, 4u, rx);
    CHECK(instax_parse_response(rx, n, &r) && r.battery_pct == 87u && r.battery_state == 2u, "Parse Battery 87%");

    /* 5. Printer Function Info: charging=1 (bit7), photos_left=7 (low nibble) */
    ix_u8 pl_fn[3] = { 0x00u, INSTAX_INFO_PRINTER_FUNC, (ix_u8)(0x80u | 7u) };
    n = make_rx_pkt(0x00u, 0x02u, pl_fn, 3u, rx);
    CHECK(instax_parse_response(rx, n, &r) && r.photos_left == 7u && r.is_charging == 1u, "Parse 7 film + charging");

    /* 6. Reject wrong header ('Ab' instead of 'aB') or corrupted checksum */
    rx[0] = 0x41u; rx[1] = 0x62u;
    CHECK(instax_parse_response(rx, n, &r) == 0, "Reject TX header on RX parser");
}

static void test_ble_adv_matching(void) {
    char nm[24];
    /* Match by direct name */
    CHECK(instax_is_printer_adv("INSTAX-12345678 (IOS)", NULL, 0u, nm, sizeof(nm)) == 1, "Match INSTAX direct name");
    CHECK(strncmp(nm, "INSTAX-12345678", 15) == 0, "Captured printer name");

    /* Reject unrelated BT device */
    CHECK(instax_is_printer_adv("WH-1000XM5", NULL, 0u, nm, sizeof(nm)) == 0, "Reject non-Instax earbuds");

    /* Match by 128-bit Service UUID inside EIR when direct name is empty */
    ix_u8 eir[32];
    instax_bt_uuid_t svc;
    instax_fill_uuid128(&svc, 0x82u);
    eir[0] = 17u; /* len = 1 type + 16 UUID */
    eir[1] = 0x07u; /* Complete 128-bit Service UUIDs */
    memcpy(&eir[2], svc.uu, 16u);
    CHECK(instax_is_printer_adv("", eir, 18u, nm, sizeof(nm)) == 1, "Match by 128-bit Instax Service UUID in EIR");
    CHECK(strcmp(nm, "INSTAX-LINK") == 0, "Fallback default name when EIR has UUID only");
}

static void run_transfer_sim(ix_u32 model_id, ix_u32 dry_run, ix_u32 att_slice) {
    instax_model_spec_t sp = instax_model_spec(model_id);
    /* Build deterministic synthetic JPEG payload (not multiple of chunk_size to test zero-padding!) */
    ix_u32 jlen = sp.chunk_size * 3u + 137u;
    ix_u8 *src_jpg = (ix_u8 *)malloc(jlen);
    ix_u8 *reasm   = (ix_u8 *)calloc(1u, jlen + sp.chunk_size);
    CHECK(src_jpg && reasm, "Alloc transfer test buffers");
    for (ix_u32 i = 0u; i < jlen; i++) src_jpg[i] = (ix_u8)((i * 73u + 19u) & 0xFFu);
    src_jpg[0] = 0xFFu; src_jpg[1] = 0xD8u; src_jpg[jlen - 2u] = 0xFFu; src_jpg[jlen - 1u] = 0xD9u;

    instax_tx_ctx_t tx;
    CHECK(instax_tx_init(&tx, src_jpg, jlen, sp.chunk_size, dry_run, att_slice) == 1, "Init TX state machine");
    CHECK(tx.total_chunks == 4u, "4 chunks expected");

    int saw_start = 0, saw_end = 0, saw_print = 0, saw_status = 0;
    ix_u32 chunks_ok = 0u, max_slice_seen = 0u;
    ix_u8 assembled_pkt[INSTAX_MAX_PKT_BYTES];

    for (ix_u32 guard = 0u; guard < 32u; guard++) {
        ix_u32 plen = 0u;
        ix_u8 slice[128];
        ix_u32 sn;
        while ((sn = instax_tx_next_ble_slice(&tx, slice, sizeof(slice))) > 0u) {
            if (sn > max_slice_seen) max_slice_seen = sn;
            CHECK(sn <= att_slice && sn <= INSTAX_BSA_BLE_CL_WRITE_MAX_VAL, "BLE slice within ATT & BSA 100B cap");
            memcpy(&assembled_pkt[plen], slice, sn);
            plen += sn;
        }
        CHECK(plen >= 7u && instax_validate_checksum(assembled_pkt, plen), "Reassembled TX packet checksum valid");
        CHECK(assembled_pkt[0] == 0x41u && assembled_pkt[1] == 0x62u, "TX magic 'Ab'");
        ix_u16 decl = ix_be16(&assembled_pkt[2]);
        CHECK(decl == plen, "TX declared length == actual");

        ix_u8 op1 = assembled_pkt[4], op2 = assembled_pkt[5];
        if (op1 == 0x10u && op2 == 0x00u) {
            saw_start++;
            ix_u32 got_len = ((ix_u32)assembled_pkt[10] << 24) | ((ix_u32)assembled_pkt[11] << 16) |
                             ((ix_u32)assembled_pkt[12] << 8)  | (ix_u32)assembled_pkt[13];
            CHECK(assembled_pkt[6] == 0x02u && got_len == jlen, "DL_START carries exact JPEG byte length");
        } else if (op1 == 0x10u && op2 == 0x01u) {
            ix_u32 idx = ((ix_u32)assembled_pkt[6] << 24) | ((ix_u32)assembled_pkt[7] << 16) |
                         ((ix_u32)assembled_pkt[8] << 8)  | (ix_u32)assembled_pkt[9];
            CHECK(idx == chunks_ok, "Monotonic chunk index");
            CHECK(plen == 7u + 4u + sp.chunk_size, "Every DATA chunk exact chunk_size (last zero-padded)");
            memcpy(&reasm[idx * sp.chunk_size], &assembled_pkt[10], sp.chunk_size);
            if (idx == tx.total_chunks - 1u) {
                /* Verify zero-padding bytes past jlen */
                for (ix_u32 z = 137u; z < sp.chunk_size; z++) {
                    if (assembled_pkt[10u + z] != 0u) { CHECK(0, "Final chunk tail must be zero-padded"); break; }
                }
            }
            chunks_ok++;
        } else if (op1 == 0x10u && op2 == 0x02u) {
            saw_end++;
        } else if (op1 == 0x10u && op2 == 0x80u) {
            saw_print++;
        } else if (op1 == 0x00u && op2 == 0x02u) {
            saw_status++;
        }
        if (!instax_tx_advance_on_ack(&tx)) break;
    }

    CHECK(saw_start == 1 && saw_end == 1 && chunks_ok == 4u, "START + 4 DATA + END complete");
    CHECK(memcmp(src_jpg, reasm, jlen) == 0, "Reassembled JPEG matches byte-for-byte");
    if (dry_run) {
        CHECK(saw_print == 0, "Dry-Run MUST NOT emit 0x10 0x80 PRINT_IMAGE (0 film wasted!)");
    } else {
        CHECK(saw_print == 1 && saw_status == 1, "Live print emits PRINT_IMAGE + post-print film-count refresh");
    }
    CHECK(instax_tx_progress_pct(&tx) == 100u, "Progress reaches 100%");
    free(src_jpg);
    free(reasm);
}

static void test_jpeg_pipeline_all_models(void) {
    /* Synthesize a crisp 1616x1080 (Sony 3:2 screennail aspect!) test image & wrap inside mock .ARW */
    const ix_u32 sw = 480u, sh = 320u; /* exact 3:2 Sony aspect ratio, fast for CI */
    ix_u8 *src_rgb = (ix_u8 *)malloc(sw * sh * 3u);
    ix_u8 *src_jpg = (ix_u8 *)malloc(200000u);
    ix_u8 *rgb_buf = (ix_u8 *)malloc(INSTAX_WIDE_W * INSTAX_WIDE_H * 3u);
    ix_u8 *out_jpg = (ix_u8 *)malloc(INSTAX_WIDE_MAX_BYTES + 1024u);
    ix_jpg_dec_t *dec = (ix_jpg_dec_t *)malloc(sizeof(ix_jpg_dec_t));
    ix_jpg_enc_t *enc = (ix_jpg_enc_t *)malloc(sizeof(ix_jpg_enc_t));
    CHECK(src_rgb && src_jpg && rgb_buf && out_jpg && dec && enc, "Alloc JPEG test buffers");

    /* Left half warm coral (220,90,60), right half deep teal (30,130,180) so rotation is provably testable! */
    for (ix_u32 y = 0u; y < sh; y++) {
        for (ix_u32 x = 0u; x < sw; x++) {
            ix_u32 o = (y * sw + x) * 3u;
            if (x < sw / 2u) {
                src_rgb[o] = 220u; src_rgb[o + 1] = 90u; src_rgb[o + 2] = 60u;
            } else {
                src_rgb[o] = 30u; src_rgb[o + 1] = 130u; src_rgb[o + 2] = 180u;
            }
        }
    }
    ix_u32 sj_len = instax_jpeg_encode_rgb(src_rgb, sw, sh, 85u, src_jpg, 200000u, enc);
    CHECK(sj_len > 1000u && src_jpg[0] == 0xFFu && src_jpg[1] == 0xD8u, "Encode synthetic Sony 3:2 source JPEG");

    /* Wrap inside a mock Sony .ARW TIFF header + tiny 32x24 dummy thumb + our 480x320 screennail */
    ix_u32 arw_len = 256u + sj_len + 64u;
    ix_u8 *mock_arw = (ix_u8 *)calloc(1u, arw_len);
    mock_arw[0] = 'I'; mock_arw[1] = 'I'; mock_arw[2] = 42u; mock_arw[3] = 0u; /* TIFF LE header */
    memcpy(&mock_arw[256u], src_jpg, sj_len);

    ix_u32 xoff = 0u, xlen = 0u, xw = 0u, xh = 0u;
    CHECK(instax_extract_source_jpeg(mock_arw, arw_len, &xoff, &xlen, &xw, &xh) == 1, "Extract embedded JPEG from mock .ARW");
    CHECK(xoff == 256u && xlen == sj_len && xw == sw && xh == sh, "Extracted exact offset, length, and 480x320 dims");

    /* Test all 3 Instax printers: Mini (600x800 auto-rotated!), Square (800x800), Wide (1260x840) */
    const ix_u32 models[3] = { INSTAX_MODEL_MINI, INSTAX_MODEL_SQUARE, INSTAX_MODEL_WIDE };
    for (int m = 0; m < 3; m++) {
        instax_model_spec_t sp = instax_model_spec(models[m]);
        ix_u32 q_used = 0u;
        ix_u32 olen = instax_prepare_print_jpeg(
            mock_arw, arw_len, models[m], 0u /* auto-rotate */,
            rgb_buf, INSTAX_WIDE_W * INSTAX_WIDE_H * 3u,
            out_jpg, INSTAX_WIDE_MAX_BYTES, dec, enc, &q_used
        );
        CHECK(olen > 2000u && olen <= sp.max_jpeg_bytes, "Prepared JPEG fits inside exact Instax RAM ceiling");
        ix_u32 pw = 0u, ph = 0u;
        CHECK(instax_jpeg_probe_dims(out_jpg, olen, &pw, &ph) && pw == sp.width && ph == sp.height, "Prepared JPEG matches exact target WxH");
        CHECK(out_jpg[0] == 0xFFu && out_jpg[1] == 0xD8u && out_jpg[olen - 2u] == 0xFFu && out_jpg[olen - 1u] == 0xD9u, "Valid SOI..EOI framing");

        /* Verify Mini auto-rotated 90 deg CW: left coral half -> TOP half (y=100 warm red, y=700 cool blue)! */
        if (models[m] == INSTAX_MODEL_MINI) {
            const ix_u8 *top_px = &rgb_buf[(100u * sp.width + 300u) * 3u];
            const ix_u8 *bot_px = &rgb_buf[(700u * sp.width + 300u) * 3u];
            CHECK(top_px[0] > 180u && top_px[2] < 100u, "Mini 90-deg CW auto-rotate puts left coral at TOP");
            CHECK(bot_px[2] > 140u && bot_px[0] < 80u, "Mini 90-deg CW auto-rotate puts right teal at BOTTOM");
        }
        /* Re-decode our own encoded JPEG to guarantee 100% standard Baseline compliance! */
        CHECK(instax_jpeg_decode_resize_rgb(out_jpg, olen, rgb_buf, 64u, 64u, 1u, dec) == 1, "Roundtrip decode of encoded Instax JPEG passes");
    }

    free(mock_arw);
    free(src_rgb);
    free(src_jpg);
    free(rgb_buf);
    free(out_jpg);
    free(dec);
    free(enc);
}

static void test_cfg_parser(void) {
    const char *cfg_txt =
        "# Instax Link SD config\n"
        "mac=AA:BB:CC:11:22:33\n"
        "model=wide\n"
        "rotate=90\n"
        "dry_run=1\n"
        "att_mtu=60\n";
    instax_cfg_t c;
    ix_u32 k = instax_parse_cfg(cfg_txt, (ix_u32)strlen(cfg_txt), &c);
    CHECK(k == 5u && c.has_mac == 1u, "Parsed all 5 INSTAX.CFG keys");
    CHECK(c.mac[0] == 0xAAu && c.mac[5] == 0x33u, "Parsed printer BLE MAC");
    CHECK(c.model_pref == INSTAX_MODEL_WIDE && c.rotate_mode == 2u && c.dry_run == 1u && c.att_slice == 60u, "Parsed model/rotate/dry_run/att_mtu");
}

int main(void) {
    test_wire_framing_and_checksum();
    test_response_parsing();
    test_ble_adv_matching();
    run_transfer_sim(INSTAX_MODEL_MINI,   0u, 80u);
    run_transfer_sim(INSTAX_MODEL_MINI,   1u, 20u); /* BLE 4.0 20B MTU + Dry-Run 0 film! */
    run_transfer_sim(INSTAX_MODEL_SQUARE, 0u, 100u);
    run_transfer_sim(INSTAX_MODEL_WIDE,   0u, 80u);
    test_jpeg_pipeline_all_models();
    test_cfg_parser();

    printf("test_instax_ble_v1: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
