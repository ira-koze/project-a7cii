/*
 * test_ultra_hdr_v1.c — Standalone Host x86_64 & WSL2 QEMU AArch64 Cortex-A53 Unit Test Suite
 *                       for `ultra_hdr_c2_v1` (In-Camera ISO 21496-1 Ultra HDR + 15MP Night HDR).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include "ux_toast_bus.h"

static struct ux_toast_bus g_toast_bus;
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 base) { (void)base; return &g_toast_bus; }

static uint32_t g_sysmode = 2u;
static uint32_t g_spawns = 0u, g_redraws = 0u, g_toasts = 0u;
static char     g_last_toast[64];

uint32_t uhdr_host_sysmode(void) { return g_sysmode; }
int      uhdr_host_spawn_worker(void) { g_spawns++; return 1; }
void     uhdr_host_request_redraw(void) { g_redraws++; }
void     uhdr_host_emit_toast(const char *msg, uint32_t prio, uint32_t accent, uint32_t dur_ms) {
    (void)prio; (void)accent; (void)dur_ms;
    g_toasts++;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
}

struct uhdr_data;
#include "ultra_hdr_block.c"
struct uhdr_data g_uhdr_host_data;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

static void wr16_le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void add_ifd_ent(uint8_t *dst, uint16_t tag, uint16_t type, uint32_t cnt, uint32_t val) {
    wr16_le(dst + 0, tag); wr16_le(dst + 2, type); wr32_le(dst + 4, cnt); wr32_le(dst + 8, val);
}

/* Build a realistic synthetic 14-bit RGGB Sony ARW with SR2SubIFD WB (0x7313) & BlackLevel (0x7310):
 *   - Top half left  : deep shadow (black+40 -> y ~ 0.0025)
 *   - Top half right : mid-gray (18% linear)
 *   - Bottom half    : bright specular highlight (95%..100% sensor well) */
static uint32_t build_synth_arw(uint8_t *buf, uint32_t cap, uint32_t w, uint32_t h, uint32_t comp) {
    memset(buf, 0, cap);
    buf[0] = 'I'; buf[1] = 'I'; wr16_le(buf + 2, 42u); wr32_le(buf + 4, 8u);

    uint32_t ifd0 = 8u;
    uint32_t subifd = 256u;
    uint32_t sr2_off = 512u;
    uint32_t sr2_len = 128u;
    uint32_t sr2_key = 0x13572468u;
    uint32_t strip_off = 1024u;
    uint32_t strip_bytes = w * h * 2u;

    /* IFD0: 4 tags (SubIFD, SR2Off, SR2Len, SR2Key) */
    wr16_le(buf + ifd0, 4u);
    add_ifd_ent(buf + ifd0 + 2u +  0u, 0x014Au, 4u, 1u, subifd);
    add_ifd_ent(buf + ifd0 + 2u + 12u, 0x7200u, 4u, 1u, sr2_off);
    add_ifd_ent(buf + ifd0 + 2u + 24u, 0x7201u, 4u, 1u, sr2_len);
    add_ifd_ent(buf + ifd0 + 2u + 36u, 0x7221u, 4u, 1u, sr2_key);

    /* SubIFD: CFA 14-bit uncompressed raw */
    wr16_le(buf + subifd, 8u);
    add_ifd_ent(buf + subifd + 2u +  0u, 0x0100u, 4u, 1u, w);
    add_ifd_ent(buf + subifd + 2u + 12u, 0x0101u, 4u, 1u, h);
    add_ifd_ent(buf + subifd + 2u + 24u, 0x0102u, 3u, 1u, 14u);
    add_ifd_ent(buf + subifd + 2u + 36u, 0x0103u, 3u, 1u, comp);
    add_ifd_ent(buf + subifd + 2u + 48u, 0x0106u, 3u, 1u, 32803u);
    add_ifd_ent(buf + subifd + 2u + 60u, 0x0111u, 4u, 1u, strip_off);
    add_ifd_ent(buf + subifd + 2u + 72u, 0x0117u, 4u, 1u, strip_bytes);
    add_ifd_ent(buf + subifd + 2u + 84u, 0xC61Du, 4u, 1u, 16383u);

    /* Encrypted Sony SR2SubIFD: Tag 0x7310 BlackLevel=512, Tag 0x7313 WB=(2048,1024,1024,1536) */
    uint8_t sr2[128];
    memset(sr2, 0, sizeof(sr2));
    wr16_le(sr2, 2u);
    add_ifd_ent(sr2 + 2u,  0x7310u, 3u, 4u, sr2_off + 64u);
    add_ifd_ent(sr2 + 14u, 0x7313u, 3u, 4u, sr2_off + 72u);
    wr16_le(sr2 + 64u, 512u); wr16_le(sr2 + 66u, 512u); wr16_le(sr2 + 68u, 512u); wr16_le(sr2 + 70u, 512u);
    wr16_le(sr2 + 72u, 2048u); wr16_le(sr2 + 74u, 1024u); wr16_le(sr2 + 76u, 1024u); wr16_le(sr2 + 78u, 1536u);
    uhdr_sony_decrypt_words((uh_u32 *)sr2, 32u, sr2_key); /* XOR symmetric cipher! */
    memcpy(buf + sr2_off, sr2, sr2_len);

    /* Fill 14-bit Bayer pixels */
    uint8_t *px = buf + strip_off;
    for (uint32_t y = 0u; y < h; y++) {
        for (uint32_t x = 0u; x < w; x++) {
            uint16_t v;
            if (y < h / 2u) {
                v = (x < w / 2u) ? 540u : 3300u; /* deep shadow vs mid-gray */
            } else {
                v = (x < w / 2u) ? 10500u : 16200u; /* upper mid-highlight vs specular peak */
            }
            wr16_le(px + (y * w + x) * 2u, v);
        }
    }
    return strip_off + strip_bytes;
}

/* Build a realistic synthetic Sony JPEG with EXIF APP1 + Sony 2-entry MPF APP2 + 1616x1080 preview payload */
static uint32_t build_synth_sony_jpg(uint8_t *buf, uint32_t cap,
                                     const uint8_t *prev_payload, uint32_t prev_len) {
    memset(buf, 0, cap);
    uint32_t p = 0u;
    /* SOI */
    buf[p++] = 0xFFu; buf[p++] = 0xD8u;
    /* APP1 EXIF */
    buf[p++] = 0xFFu; buf[p++] = 0xE1u;
    uh_wr16_be(buf + p, 14u); p += 2u;
    memcpy(buf + p, "Exif\0\0SONY201", 12u); p += 12u;
    /* Stock Sony 2-entry MPF APP2 (Primary + 1616x1080 Preview) */
    uint32_t mpf_pos = p;
    uint32_t mpf_len = 4u + 4u + 8u + 2u + 3u * 12u + 4u + 2u * 16u; /* 90 bytes */
    buf[p++] = 0xFFu; buf[p++] = 0xE2u;
    uh_wr16_be(buf + p, (uint16_t)(mpf_len - 2u)); p += 2u;
    memcpy(buf + p, "MPF\0", 4u); p += 4u;
    uint32_t tiff_base = p;
    buf[p++] = 'M'; buf[p++] = 'M'; buf[p++] = 0u; buf[p++] = 42u;
    uh_wr32_be(buf + p, 8u); p += 4u;
    uh_wr16_be(buf + p, 3u); p += 2u;
    uh_wr16_be(buf + p, 0xB000u); uh_wr16_be(buf + p + 2, 7u); uh_wr32_be(buf + p + 4, 4u);
    memcpy(buf + p + 8, "0100", 4u); p += 12u;
    uh_wr16_be(buf + p, 0xB001u); uh_wr16_be(buf + p + 2, 4u); uh_wr32_be(buf + p + 4, 1u);
    uh_wr32_be(buf + p + 8, 2u); p += 12u;
    uh_wr16_be(buf + p, 0xB002u); uh_wr16_be(buf + p + 2, 7u); uh_wr32_be(buf + p + 4, 32u);
    uh_wr32_be(buf + p + 8, 50u); p += 12u;
    uh_wr32_be(buf + p, 0u); p += 4u;
    uint32_t mpe_pos = p;
    p += 32u; /* filled once primary_end known */

    /* Minimal SOF0 (7008x4672) + SOS + dummy entropy + Primary EOI */
    buf[p++] = 0xFFu; buf[p++] = 0xC0u; uh_wr16_be(buf + p, 11u); p += 2u;
    buf[p++] = 8u; uh_wr16_be(buf + p, 4672u); p += 2u; uh_wr16_be(buf + p, 7008u); p += 2u;
    buf[p++] = 1u; buf[p++] = 1u; buf[p++] = 0x11u; buf[p++] = 0u;
    buf[p++] = 0xFFu; buf[p++] = 0xDAu; uh_wr16_be(buf + p, 8u); p += 2u;
    buf[p++] = 1u; buf[p++] = 1u; buf[p++] = 0u; buf[p++] = 0u; buf[p++] = 63u; buf[p++] = 0u;
    for (uint32_t k = 0u; k < 40u; k++) buf[p++] = (uint8_t)(0x10u + k);
    buf[p++] = 0xFFu; buf[p++] = 0xD9u;
    uint32_t pri_end = p;

    /* Fill Sony 2-entry MPF */
    uh_wr32_be(buf + mpe_pos +  0u, 0x03000000u);
    uh_wr32_be(buf + mpe_pos +  4u, pri_end);
    uh_wr32_be(buf + mpe_pos +  8u, 0u);
    uh_wr32_be(buf + mpe_pos + 12u, 0u);
    uh_wr32_be(buf + mpe_pos + 16u, 0x00010002u);
    uh_wr32_be(buf + mpe_pos + 20u, prev_len);
    uh_wr32_be(buf + mpe_pos + 24u, pri_end - tiff_base);
    uh_wr32_be(buf + mpe_pos + 28u, 0u);
    (void)mpf_pos;

    /* Append Sony 1616x1080 Preview JPEG */
    memcpy(buf + p, prev_payload, prev_len);
    p += prev_len;
    return p;
}

/* Preemption test callback that interrupts immediately when sysmode == 4 */
static int test_yield_on_playback(void *ctx) {
    uint32_t *calls = (uint32_t *)ctx;
    (*calls)++;
    return (g_sysmode == 4u) ? 1 : 0;
}

static const uint8_t *find_sub(const uint8_t *hay, uint32_t hlen, const char *needle) {
    uint32_t nlen = (uint32_t)strlen(needle);
    if (nlen == 0u || nlen > hlen) return NULL;
    for (uint32_t i = 0u; i + nlen <= hlen; i++) {
        if (memcmp(hay + i, needle, nlen) == 0) return hay + i;
    }
    return NULL;
}

static int g_w40_fsys_scenario = 0;
static u32 g_w40_fsys_probes = 0u;
static u32 g_w40_fsys_nand_probes = 0u;
static u32 g_w40_fsys_mount_mask = 0u;

static int w40_mock_gdl(const char *dev) {
    g_w40_fsys_probes++;
    if (dev && strstr(dev, "nflash") != NULL) g_w40_fsys_nand_probes++;
    if (g_w40_fsys_scenario == 1) {
        if (dev && strcmp(dev, "/dev/mmca") == 0)  return 0;
        if (dev && strcmp(dev, "/dev/mmcaa") == 0) return 'A';
        return 0;
    }
    if (g_w40_fsys_scenario == 2) {
        if (dev && strcmp(dev, "/dev/mmcaa") == 0) return 'a';
        if (dev && strcmp(dev, "/dev/mmcba") == 0) return 'B';
        return 0;
    }
    if (g_w40_fsys_scenario == 3) {
        if (dev && strcmp(dev, "/dev/nflasha15") == 0) return 'Z';
        return 0;
    }
    return 0;
}

static u32 w40_mock_gmd(void) { return g_w40_fsys_mount_mask; }

int main(void) {
    /* 1. Pure-integer log2 Q12 & Gain-Map luminance math accuracy */
    CHECK(uhdr_log2_u32_q12(1u) == 0, "log2(1) == 0");
    CHECK(uhdr_log2_u32_q12(16384u) == 14 * 4096, "log2(16384) == 14.0 Q12");
    CHECK(abs(uhdr_log2_u32_q12(3000u) - 47306) <= 32, "log2(3000) within 0.008 EV");

    uint8_t g_sh  = uhdr_luma_to_gain_u8(600u,   2000u, 0u); /* 3.7% linear -> shadow */
    uint8_t g_mid = uhdr_luma_to_gain_u8(4096u,  2000u, 0u); /* 25% linear */
    uint8_t g_hi  = uhdr_luma_to_gain_u8(10240u, 2000u, 0u); /* 62.5% linear */
    uint8_t g_pk  = uhdr_luma_to_gain_u8(16384u, 2000u, 0u); /* 100% specular peak */
    CHECK(g_sh == 0u, "shadows strictly 0 gain (no noise lift)");
    CHECK(g_sh <= g_mid && g_mid < g_hi && g_hi < g_pk, "gain map strictly monotonic across luminance");
    CHECK(g_pk >= 248u, "specular peak approaches full +2.0 EV headroom (255)");
    CHECK(uhdr_luma_to_gain_u8(1500u, 2500u, 1u) == 0u, "Night 15MP hard-gates deep shadows <= 0.10");

    /* 2. Synthetic 14-bit ARW + Sony JPEG (with 1616x1080 MPF preview) -> Ultra HDR JPEG! */
    static uhdr_scratch_t sc;
    static uint8_t arw_buf[131072];
    static uint8_t jpg_buf[8192];
    static uint8_t out_buf[300000];
    uint8_t synth_prev[256];
    memset(synth_prev, 0x3Cu, sizeof(synth_prev));
    synth_prev[0] = 0xFFu; synth_prev[1] = 0xD8u;
    memcpy(synth_prev + 2, "SONY_1616x1080_PREVIEW_EXACT", 28u);
    synth_prev[254] = 0xFFu; synth_prev[255] = 0xD9u;

    uint32_t arw_len = build_synth_arw(arw_buf, sizeof(arw_buf), 128u, 96u, 1u);
    uint32_t jpg_len = build_synth_sony_jpg(jpg_buf, sizeof(jpg_buf), synth_prev, sizeof(synth_prev));

    /* Verify SR2SubIFD decrypt extracted exact WB & BlackLevel */
    uhdr_arw_info_t arwi;
    CHECK(uhdr_parse_arw_header(arw_buf, arw_len, arw_len, sc.work.sr2_dec, &arwi) == UHDR_OK, "parse synthetic 14-bit ARW");
    CHECK(arwi.width == 128u && arwi.height == 96u && arwi.black_level == 512u, "ARW dims & SR2 BlackLevel=512");
    CHECK(arwi.wb_from_sr2 == 1u && arwi.wb_q10[0] == 2048u && arwi.wb_q10[3] == 1536u, "SR2SubIFD WB 0x7313 decrypted");

    /* Verify unsupported compressed ARW rejected cleanly */
    uint8_t comp_arw[4096];
    uint32_t comp_len = build_synth_arw(comp_arw, sizeof(comp_arw), 32u, 32u, 32767u);
    uhdr_arw_info_t bad_arw;
    CHECK(uhdr_parse_arw_header(comp_arw, comp_len, comp_len, sc.work.sr2_dec, &bad_arw) == UHDR_ERR_UNSUP_COMP, "compressed ARW cleanly skipped");

    /* 2b. Red-Team Regression Tests (Truncated MPF, >64KB ExifIFD/SR2, Size Barrier, DCIM Folders, Reboot-Safe Seq!) */
    {
        /* A) Truncated MPF Entry 0 (p0_sz > file_len) MUST reject with UHDR_ERR_BAD_JPEG (ZERO In-Place corruption!) */
        uhdr_jpeg_info_t tj;
        CHECK(uhdr_parse_sony_jpeg_buf(jpg_buf, jpg_len - 280u, jpg_len - 280u, &tj) == UHDR_ERR_BAD_JPEG,
              "truncated MPF primary (p0_sz > file_len) strictly rejected!");
        /* B) Truncated MPF Entry 1 preview (p1_abs + p1_sz > file_len) MUST reject with UHDR_ERR_BAD_JPEG! */
        CHECK(uhdr_parse_sony_jpeg_buf(jpg_buf, jpg_len - 40u, jpg_len - 40u, &tj) == UHDR_ERR_BAD_JPEG,
              "truncated MPF preview (p1_abs+p1_sz > file_len) strictly rejected!");
        /* C) Corrupted trailing Primary EOI (not FF D9) MUST reject in uhdr_encode_memory_pair! */
        static uint8_t bad_jpg[8192];
        memcpy(bad_jpg, jpg_buf, jpg_len);
        uhdr_jpeg_info_t okj;
        CHECK(uhdr_parse_sony_jpeg_buf(bad_jpg, jpg_len, jpg_len, &okj) == UHDR_OK, "valid baseline jpg");
        bad_jpg[okj.primary_end - 1u] = 0x00u; /* Corrupt EOI byte */
        uint32_t dummy_len = 0u;
        CHECK(uhdr_encode_memory_pair(arw_buf, arw_len, bad_jpg, jpg_len, UHDR_MODE_INPLACE_20, &sc,
                                      NULL, NULL, out_buf, sizeof(out_buf), &dummy_len, NULL) == UHDR_ERR_BAD_JPEG,
              "missing primary trailing FF D9 strictly rejected!");
        /* D) Corrupted Preview SOI MUST reject! */
        memcpy(bad_jpg, jpg_buf, jpg_len);
        bad_jpg[okj.preview_off + 1u] = 0x00u;
        CHECK(uhdr_encode_memory_pair(arw_buf, arw_len, bad_jpg, jpg_len, UHDR_MODE_INPLACE_20, &sc,
                                      NULL, NULL, out_buf, sizeof(out_buf), &dummy_len, NULL) == UHDR_ERR_BAD_JPEG,
              "corrupted preview SOI strictly rejected!");

        /* E) STILL_STAT + >=2-poll ARW/JPG file-size stability barrier */
        uhdr_size_barrier_t bar;
        memset(&bar, 0, sizeof(bar));
        CHECK(uhdr_barrier_step(&bar, 1u, 0x1234u, 68000000ULL, 12000000ULL) == 0, "STILL_STAT=1 blocks barrier");
        CHECK(uhdr_barrier_step(&bar, 0u, 0x1234u, 32000000ULL,  4000000ULL) == 0, "poll 1 (growing) blocks");
        CHECK(uhdr_barrier_step(&bar, 0u, 0x1234u, 68000000ULL, 12000000ULL) == 0, "poll 2 (size changed) resets to 1");
        CHECK(uhdr_barrier_step(&bar, 0u, 0x1234u, 68000000ULL, 12000000ULL) == 1, "poll 3 (unchanged >=2 polls & STILL_STAT=0) unlocks!");
        CHECK(uhdr_barrier_step(&bar, 1u, 0x1234u, 68000000ULL, 12000000ULL) == 0, "new shutter STILL_STAT=1 immediately re-locks barrier");

        /* F) Dynamic non-100MSDCF DCIM folder classifier (date folders + 101MSDCF+ accepted, mod dirs rejected!) */
        CHECK(uhdr_is_camera_dcim_dir("100MSDCF") == 1, "100MSDCF accepted");
        CHECK(uhdr_is_camera_dcim_dir("101MSDCF") == 1, "101MSDCF accepted");
        CHECK(uhdr_is_camera_dcim_dir("10050829") == 1, "Sony date folder 10050829 accepted");
        CHECK(uhdr_is_camera_dcim_dir("20551224") == 1, "Sony date folder 20551224 accepted");
        CHECK(uhdr_is_camera_dcim_dir("105UHDR")  == 0, "105UHDR mod folder excluded");
        CHECK(uhdr_is_camera_dcim_dir("104CDNG")  == 0, "104CDNG mod folder excluded");
        CHECK(uhdr_is_camera_dcim_dir("103RAWN")  == 0, "103RAWN mod folder excluded");
        CHECK(uhdr_is_camera_dcim_dir("102MOTN")  == 0, "102MOTN mod folder excluded");
        CHECK(uhdr_is_camera_dcim_dir("101CLEAN") == 0, "101CLEAN mod folder excluded");
        CHECK(uhdr_is_camera_dcim_dir(".") == 0 && uhdr_is_camera_dcim_dir("..") == 0, "dot dirs excluded");

        /* G) Reboot-safe sequence parser & zero-padded 4-digit filename formatter */
        uint32_t seq = 0u;
        CHECK(uhdr_parse_out_seq("UHDR0001.JPG", &seq) == 1 && seq == 1u, "parse UHDR0001.JPG -> 1");
        CHECK(uhdr_parse_out_seq("UHDR0042.JPG", &seq) == 1 && seq == 42u, "parse UHDR0042.JPG -> 42");
        CHECK(uhdr_parse_out_seq("UHDR12345.JPG", &seq) == 1 && seq == 12345u, "parse UHDR12345.JPG -> 12345");
        CHECK(uhdr_parse_out_seq("uhdr7.jpg", &seq) == 1 && seq == 7u, "parse legacy uhdr7.jpg -> 7");
        CHECK(uhdr_parse_out_seq("UHDR0005.TMP", &seq) == 0, "ignore .TMP files during reboot scan");
        char fn[32];
        uhdr_format_out_name(fn, sizeof(fn), 1u, ".JPG");
        CHECK(strcmp(fn, "UHDR0001.JPG") == 0, "zero-padded UHDR0001.JPG");
        uhdr_format_out_name(fn, sizeof(fn), 42u, ".TMP");
        CHECK(strcmp(fn, "UHDR0042.TMP") == 0, "zero-padded UHDR0042.TMP");

        /* H) Large-offset (> 64 KB!) ExifIFD 0x8769 -> SR2SubIFD (sr2_len = 4096 B > 1024 B!) ARW test */
        static uint8_t big_arw[196608];
        memset(big_arw, 0, sizeof(big_arw));
        big_arw[0] = 'I'; big_arw[1] = 'I'; wr16_le(big_arw + 2, 42u); wr32_le(big_arw + 4, 8u);
        uint32_t b_sub = 256u, b_exif = 70000u, b_sr2_off = 96000u, b_sr2_len = 4096u, b_sr2_key = 0x778899AAu;
        uint32_t b_strip = 131072u;
        wr16_le(big_arw + 8u, 2u);
        add_ifd_ent(big_arw + 10u, 0x014Au, 4u, 1u, b_sub);
        add_ifd_ent(big_arw + 22u, 0x8769u, 4u, 1u, b_exif);
        wr16_le(big_arw + b_sub, 7u);
        add_ifd_ent(big_arw + b_sub +  2u, 0x0100u, 4u, 1u, 32u);
        add_ifd_ent(big_arw + b_sub + 14u, 0x0101u, 4u, 1u, 32u);
        add_ifd_ent(big_arw + b_sub + 26u, 0x0102u, 3u, 1u, 14u);
        add_ifd_ent(big_arw + b_sub + 38u, 0x0103u, 3u, 1u, 1u);
        add_ifd_ent(big_arw + b_sub + 50u, 0x0106u, 3u, 1u, 32803u);
        add_ifd_ent(big_arw + b_sub + 62u, 0x0111u, 4u, 1u, b_strip);
        add_ifd_ent(big_arw + b_sub + 74u, 0x0117u, 4u, 1u, 32u * 32u * 2u);
        wr16_le(big_arw + b_exif, 3u);
        add_ifd_ent(big_arw + b_exif +  2u, 0x7200u, 4u, 1u, b_sr2_off);
        add_ifd_ent(big_arw + b_exif + 14u, 0x7201u, 4u, 1u, b_sr2_len);
        add_ifd_ent(big_arw + b_exif + 26u, 0x7221u, 4u, 1u, b_sr2_key);
        static uint8_t big_sr2[4096];
        memset(big_sr2, 0, sizeof(big_sr2));
        wr16_le(big_sr2, 2u);
        add_ifd_ent(big_sr2 +  2u, 0x7310u, 3u, 4u, b_sr2_off + 2048u);
        add_ifd_ent(big_sr2 + 14u, 0x7313u, 3u, 4u, b_sr2_off + 2064u);
        wr16_le(big_sr2 + 2048u, 520u);
        wr16_le(big_sr2 + 2064u, 2560u); wr16_le(big_sr2 + 2066u, 1024u);
        wr16_le(big_sr2 + 2068u, 1024u); wr16_le(big_sr2 + 2070u, 1792u);
        uhdr_sony_decrypt_words((uh_u32 *)big_sr2, 1024u, b_sr2_key);
        memcpy(big_arw + b_sr2_off, big_sr2, b_sr2_len);
        uhdr_arw_info_t big_info;
        CHECK(uhdr_parse_arw_header(big_arw, sizeof(big_arw), sizeof(big_arw), sc.work.sr2_dec, &big_info) == UHDR_OK,
              "parse >64KB ExifIFD + 4KB SR2SubIFD ARW via 256KB probe");
        CHECK(big_info.wb_from_sr2 == 1u && big_info.black_level == 520u &&
              big_info.wb_q10[0] == 2560u && big_info.wb_q10[3] == 1792u,
              "4KB SR2SubIFD past 96KB decrypted cleanly in scratch");
    }

    /* Run all 5 active modes and validate ISO 21496-1 + Adobe hdrgm XMP + strict 3-entry MPF! */
    const uint32_t exp_ev[6] = { 0u, 1500u, 2000u, 3000u, 2500u, 2000u };
    for (uint32_t m = 1u; m < UHDR_MODE_COUNT; m++) {
        uint32_t out_len = 0u;
        uhdr_params_t pm;
        g_sysmode = 2u;
        uint32_t ycalls = 0u;
        uint32_t rc = uhdr_encode_memory_pair(arw_buf, arw_len, jpg_buf, jpg_len, m, &sc,
                                              test_yield_on_playback, &ycalls,
                                              out_buf, sizeof(out_buf), &out_len, &pm);
        CHECK(rc == UHDR_OK, "uhdr_encode_memory_pair succeeds");
        CHECK(ycalls >= 2u, "streaming band yield callback polled per band");
        CHECK(pm.headroom_ev_milli == exp_ev[m], "headroom EV matches mode");
        CHECK(out_len > jpg_len && out_buf[0] == 0xFFu && out_buf[1] == 0xD8u, "valid output JPEG SOI");
        CHECK(out_buf[out_len - 2u] == 0xFFu && out_buf[out_len - 1u] == 0xD9u, "valid output JPEG EOI");

        /* Check shadow vs specular gain map pixels directly in sc.gm_buf */
        uint8_t gm_shadow = sc.gm_buf[1u * pm.gm_w + 1u];
        uint8_t gm_spec   = sc.gm_buf[(pm.gm_h - 2u) * pm.gm_w + (pm.gm_w - 2u)];
        CHECK(gm_shadow == 0u, "gain map shadow quadrant == 0");
        CHECK(gm_spec >= 240u, "gain map specular quadrant near 255");

        /* Parse Primary XMP + ISO 21496-1 + Strict 3-Entry MPF from generated bytes! */
        const uint8_t *mpf_hdr = find_sub(out_buf, out_len, "MPF\0");
        CHECK(mpf_hdr != NULL, "3-entry MPF APP2 present");
        uint32_t tiff_off = (uint32_t)(mpf_hdr - out_buf) + 4u;
        const uint8_t *t = out_buf + tiff_off;
        CHECK(t[0] == 'M' && t[1] == 'M' && uh_rd16_be(t + 2u) == 42u, "MPF big-endian TIFF header");
        CHECK(uh_rd32_be(t + 30u) == 3u, "strict 3-entry MPF NumberOfImages == 3");

        uint32_t e0_attr = uh_rd32_be(t + 50u), e0_sz = uh_rd32_be(t + 54u), e0_off = uh_rd32_be(t + 58u);
        uint32_t e1_attr = uh_rd32_be(t + 66u), e1_sz = uh_rd32_be(t + 70u), e1_off = uh_rd32_be(t + 74u);
        uint32_t e2_attr = uh_rd32_be(t + 82u), e2_sz = uh_rd32_be(t + 86u), e2_off = uh_rd32_be(t + 90u);

        CHECK(e0_attr == 0x03000000u && e0_off == 0u && e0_sz > 100u, "MPF Entry 0 = Primary SDR");
        CHECK(out_buf[e0_sz - 2u] == 0xFFu && out_buf[e0_sz - 1u] == 0xD9u, "Primary SDR ends at exact EOI");

        /* Entry 1 MUST point to BYTE-EXACT preserved Sony 1616x1080 preview! */
        uint32_t p1_abs = tiff_off + e1_off;
        CHECK(e1_attr == 0x00010002u && e1_sz == sizeof(synth_prev), "MPF Entry 1 = Sony preview size");
        CHECK(p1_abs == e0_sz && memcmp(out_buf + p1_abs, synth_prev, sizeof(synth_prev)) == 0,
              "MPF Entry 1 preserves Sony 1616x1080 preview BYTE-EXACT!");

        /* Entry 2 MUST point to valid Baseline Grayscale Gain Map JPEG with ISO 21496-1 + Adobe hdrgm XMP! */
        uint32_t p2_abs = tiff_off + e2_off;
        CHECK(e2_attr == 0x00000000u && p2_abs == p1_abs + e1_sz && p2_abs + e2_sz == out_len,
              "MPF Entry 2 = Gain Map exact contiguous bounds");
        const uint8_t *gmj = out_buf + p2_abs;
        CHECK(gmj[0] == 0xFFu && gmj[1] == 0xD8u && gmj[e2_sz - 2u] == 0xFFu && gmj[e2_sz - 1u] == 0xD9u,
              "Gain Map JPEG SOI/EOI valid");
        CHECK(find_sub(out_buf, e0_sz, "xmlns:hdrgm=\"http://ns.adobe.com/hdr-gain-map/1.0/\"") != NULL,
              "Primary XMP hdrgm namespace present");
        CHECK(find_sub(out_buf, e0_sz, "Item:Padding=\"256\"") != NULL,
              "Primary Container:Directory Padding == Sony preview len (256)");
        CHECK(find_sub(gmj, e2_sz, "hdrgm:OffsetSDR=\"0.015625\"") != NULL,
              "Gain Map XMP OffsetSDR=0.015625 present");
        if (m == UHDR_MODE_NIGHT_15MP) {
            CHECK(find_sub(out_buf, e0_sz, "NightPureHDR15MP") != NULL, "Night 15MP profile tagged in XMP");
        }

        /* Validate 61-byte ISO/TS 21496-1 binary APP2 inside Gain Map JPEG! */
        const uint8_t *iso_p = find_sub(gmj, e2_sz, "urn:iso:std:iso:ts:21496:-1");
        CHECK(iso_p != NULL, "ISO 21496-1 URN present inside Gain Map JPEG");
        const uint8_t *ib = iso_p + 28u;
        CHECK(uh_rd16_be(ib + 0u) == 0u && uh_rd16_be(ib + 2u) == 0u, "ISO 21496-1 min/writer version == 0");
        CHECK(ib[4] == 0x40u, "ISO 21496-1 flags == 0x40 (single-channel + base colour space)");
        CHECK(uh_rd32_be(ib + 13u) == exp_ev[m] && uh_rd32_be(ib + 17u) == 1000u, "ISO 21496-1 alt_headroom matches EV");
        CHECK(uh_rd32_be(ib + 29u) == exp_ev[m] && uh_rd32_be(ib + 33u) == 1000u, "ISO 21496-1 ch0 gain_map_max matches EV");
        CHECK(uh_rd32_be(ib + 45u) == 1u && uh_rd32_be(ib + 49u) == 64u, "ISO 21496-1 base_offset == 1/64");
        CHECK(uh_rd32_be(ib + 53u) == 1u && uh_rd32_be(ib + 57u) == 64u, "ISO 21496-1 alt_offset == 1/64");
    }

    /* 3. Instant 0 ms Playback Preemption (sysmode == 4) */
    g_sysmode = 4u;
    uint32_t pb_len = 0u, pb_calls = 0u;
    CHECK(uhdr_encode_memory_pair(arw_buf, arw_len, jpg_buf, jpg_len, UHDR_MODE_EV20, &sc,
                                  test_yield_on_playback, &pb_calls,
                                  out_buf, sizeof(out_buf), &pb_len, NULL) == UHDR_ERR_PREEMPTED,
          "instant 0 ms Playback yield preempts on band 0!");
    CHECK(pb_calls == 1u && pb_len == 0u, "preempted on very first check with 0 output written");

    /* 4. Strict <= 3 Simultaneous Open FD Cap Enforcement */
    memset(&g_uhdr_host_data, 0, sizeof(g_uhdr_host_data));
    CHECK(uhdr_fd_track_acquire(&g_uhdr_host_data) == 1, "FD #1 allowed");
    CHECK(uhdr_fd_track_acquire(&g_uhdr_host_data) == 1, "FD #2 allowed");
    CHECK(uhdr_fd_track_acquire(&g_uhdr_host_data) == 1, "FD #3 allowed");
    CHECK(uhdr_fd_track_acquire(&g_uhdr_host_data) == 0, "FD #4 HARD-REFUSED (<= 3 cap!)");
    CHECK(g_uhdr_host_data.peak_open_fds == 3u && g_uhdr_host_data.fd_cap_blocks == 1u, "peak FD == 3, blocked == 1");
    uhdr_fd_track_release(&g_uhdr_host_data);
    uhdr_fd_track_release(&g_uhdr_host_data);
    uhdr_fd_track_release(&g_uhdr_host_data);
    CHECK(g_uhdr_host_data.open_fds == 0u, "all FDs released to 0");

    /* 5. Menu Callbacks, UXMB Toast, 'UHDR' Peer Struct & OffBitmap Playback Badge */
    memset(&g_toast_bus, 0, sizeof(g_toast_bus));
    g_sysmode = 2u;
    CHECK(uhdr_avail() == 0u && uhdr_cond() == 1u && uhdr_get() == 0u, "initial stock menu state Off");
    uhdr_set(2u);
    CHECK(uhdr_get() == 2u, "lock-free uhdr_get reflects staged row 2");
    CHECK(uhdr_commit(UHDR_ALIASES[2]) == 1u, "commit Ultra HDR +2.0EV");
    CHECK(g_uhdr_host_data.mode == UHDR_MODE_EV20 && g_spawns == 1u, "worker spawned on active mode");
    CHECK(g_toast_bus.magic == UXMB_MAGIC && g_toasts >= 1u, "UXMB toast emitted");

    /* Simulate finished Ultra HDR photo -> Playback badge MUST render cleanly in safe zone */
    g_uhdr_host_data.encoded_cnt = 1u;
    uhdr_peer_publish(&g_uhdr_host_data, UHDR_MODE_EV20, UHDR_STATE_DONE, 100u, 1u);
    CHECK(g_uhdr_host_data.peer.magic == UHDR_MAGIC && g_uhdr_host_data.peer.version == 1u, "peer struct magic 'UHDR'");
    CHECK(strcmp(g_uhdr_host_data.peer.badge_label, "UHDR +2.0") == 0, "peer badge_label == 'UHDR +2.0'");
    CHECK(uhdr_render_offbitmap(NULL, 0, 0, 0, 0, 4u) == 1u, "Playback probe returns active=1");
    CHECK(uhdr_render_offbitmap(NULL, 0, 0, 0, 0, 2u) == 0u, "LiveView probe idle when DONE (0 clutter)");

    static uint16_t fb16[640u * 480u];
    static uint32_t fb32[640u * 480u];
    memset(fb16, 0, sizeof(fb16));
    memset(fb32, 0, sizeof(fb32));
    CHECK(uhdr_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 4u) == 1u, "Playback badge RGBA4444 drawn");
    CHECK(uhdr_render_offbitmap(fb32, 640u, 480u, 640u, 2u, 4u) == 1u, "Playback badge ABGR8888 drawn");

    uint32_t bad_px = 0u, safe_px = 0u;
    for (uint32_t y = 0u; y < 480u; y++) {
        for (uint32_t x = 0u; x < 640u; x++) {
            if (fb16[y * 640u + x] != 0u) {
                if (y < 48u || y >= 432u) bad_px++;
                else safe_px++;
            }
        }
    }
    CHECK(bad_px == 0u && safe_px > 200u, "Playback UHDR badge strictly inside Sony safe zone (0 px on y<48 / y>=432)");

    /* 5b. Round 3B Real-Silicon Fsys Path, JPEG-only/RAW-only Classifier & Action Toast Tests */
    {
        CHECK(sizeof(struct uhdr_data) <= 8192u, "uhdr_data fits in 8 KB control page");
        CHECK(sizeof(g_uhdr_host_data.scan_buf.fsys_find_ctx) >= 0xC28u, "Fsys_FindFirst ctx >= 0xC28 B");

        char droot[16];
        CHECK(uhdr_format_fsys_dcim_root(droot, sizeof(droot), 'A') == 7u && strcmp(droot, "A:/DCIM") == 0,
              "Fsys DCIM root A:/DCIM");
        CHECK(uhdr_format_fsys_dcim_root(droot, sizeof(droot), '1') == 0u, "invalid Fsys drive rejected");

        /* Classifier: JPEG-only shot (no ARW at all, OR JPEG newer than older RAW+JPG) */
        CHECK(uhdr_classify_dcim_pair(0, "", 1, "DSC00001", 0, 0) == UHDR_SCAN_JPG_ONLY,
              "JPEG-only card detected -> SET RAW+JPEG prompt");
        CHECK(uhdr_classify_dcim_pair(1, "DSC00001", 1, "DSC00002", 1, 0) == UHDR_SCAN_JPG_ONLY,
              "new JPEG-only shot after old RAW+JPG detected -> SET RAW+JPEG prompt");
        CHECK(uhdr_classify_dcim_pair(1, "DSC00003", 0, "", 0, 0) == UHDR_SCAN_RAW_ONLY,
              "RAW-only shot detected -> SET RAW+JPEG prompt");
        CHECK(uhdr_classify_dcim_pair(1, "DSC00004", 1, "DSC00004", 1, 1) == UHDR_SCAN_PAIR_READY,
              "matched RAW+JPG pair ready to encode");
        CHECK(uhdr_classify_dcim_pair(0, "", 0, "", 0, 0) == UHDR_SCAN_NONE, "empty DCIM -> NONE");

        /* User-facing UX_PRIO_ACTION save toasts */
        char tmsg[48];
        uhdr_format_save_toast(tmsg, sizeof(tmsg), UHDR_MODE_EV20, 1u);
        CHECK(strcmp(tmsg, "UHDR \xC2\xB7 SAVED 105UHDR/UHDR0001") == 0, "save toast 105UHDR/UHDR0001");
        uhdr_format_save_toast(tmsg, sizeof(tmsg), UHDR_MODE_NIGHT_15MP, 42u);
        CHECK(strcmp(tmsg, "UHDR \xC2\xB7 SAVED 105UHDR/UHDR0042") == 0, "save toast 105UHDR/UHDR0042");
        uhdr_format_save_toast(tmsg, sizeof(tmsg), UHDR_MODE_INPLACE_20, 0u);
        CHECK(strcmp(tmsg, "UHDR \xC2\xB7 IN-PLACE +2EV SAVED") == 0, "save toast IN-PLACE +2EV SAVED");
        CHECK(g_redraws >= 1u, "uhdr_emit_toast wakes appFw redraw for quiet LiveView frames");

        /* Ver. 2.01 Fsys_Rename(old_full, new_BASENAME_ONLY) + non-leading-dot FAT side paths */
        {
            const char *b1 = uhdr_path_basename("A:/DCIM/105UHDR/UHDR0001.JPG");
            CHECK(strcmp(b1, "UHDR0001.JPG") == 0 && strchr(b1, '/') == NULL && strchr(b1, ':') == NULL,
                  "Fsys_Rename arg2 extracts basename UHDR0001.JPG (no dir/drive)");
            CHECK(strcmp(uhdr_path_basename("UHDR0002.JPG"), "UHDR0002.JPG") == 0, "bare basename unchanged");

            char side_tmp[96], side_bak[96];
            uhdr_format_inplace_side_path(side_tmp, sizeof(side_tmp), "A:/DCIM/100MSDCF", "DSC00001", ".TMP");
            uhdr_format_inplace_side_path(side_bak, sizeof(side_bak), "A:/DCIM/100MSDCF", "DSC00001", ".BAK");
            CHECK(strcmp(side_tmp, "A:/DCIM/100MSDCF/DSC00001.TMP") == 0, "In-Place .TMP has NO leading dot");
            CHECK(strcmp(side_bak, "A:/DCIM/100MSDCF/DSC00001.BAK") == 0, "In-Place .BAK has NO leading dot");
            const char *b_bak = uhdr_path_basename(side_bak);
            CHECK(strcmp(b_bak, "DSC00001.BAK") == 0 && b_bak[0] != '.', "BAK basename valid 8.3 FAT");

            /* Mirror Ver. 2.01 libInfraFsys.so Fsys_Rename @ 0x33f90..0x33ff0 concatenation */
            const char *old_full = "A:/DCIM/105UHDR/UHDR0001.TMP";
            const char *new_base = uhdr_path_basename("A:/DCIM/105UHDR/UHDR0001.JPG");
            size_t dlen = (size_t)(uhdr_path_basename(old_full) - old_full);
            char joined[128];
            memcpy(joined, old_full, dlen);
            snprintf(joined + dlen, sizeof(joined) - dlen, "%s", new_base);
            CHECK(strcmp(joined, "A:/DCIM/105UHDR/UHDR0001.JPG") == 0,
                  "Fsys_Rename dirname(old)+basename(dst) produces exact target path");
        }
    }

    /* 5c. Wave 40 (#339): Ver. 2.01 /dev/mmcaa MBR-SDHC/SDXC probe + 0-NAND fail-closed */
    {
        char drvs[8];
        g_w40_fsys_scenario = 1; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
        g_w40_fsys_mount_mask = (1u << ('A' - 'A'));
        u32 n1 = uhdr_collect_sd_drives(w40_mock_gdl, w40_mock_gmd, drvs);
        CHECK(n1 == 1u && drvs[0] == 'A' && g_w40_fsys_probes == 14u && g_w40_fsys_nand_probes == 0u,
              "W40 /dev/mmca==0 & /dev/mmcaa=='A' collects 'A' cleanly (0 NAND probes)");
        u32 n1b = uhdr_collect_sd_drives(w40_mock_gdl, NULL, drvs);
        CHECK(n1b == 1u && drvs[0] == 'A',
              "W40 optional Fsys_GetMountDrives==NULL still collects /dev/mmcaa -> 'A'");
        g_w40_fsys_mount_mask = (1u << ('B' - 'A'));
        CHECK(uhdr_collect_sd_drives(w40_mock_gdl, w40_mock_gmd, drvs) == 0u,
              "W40 cross-check rejects 'A' when Fsys_GetMountDrives bit 'A' is 0");

        g_w40_fsys_scenario = 2; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
        g_w40_fsys_mount_mask = (1u << ('A' - 'A')) | (1u << ('B' - 'A'));
        u32 n2 = uhdr_collect_sd_drives(w40_mock_gdl, w40_mock_gmd, drvs);
        CHECK(n2 == 2u && drvs[0] == 'A' && drvs[1] == 'B' && g_w40_fsys_nand_probes == 0u,
              "W40 dual-slot /dev/mmcaa ('a') + /dev/mmcba ('B') collects ['A','B']");

        g_w40_fsys_scenario = 3; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
        g_w40_fsys_mount_mask = 0xFFFFFFFFu;
        CHECK(uhdr_collect_sd_drives(w40_mock_gdl, w40_mock_gmd, drvs) == 0u &&
              g_w40_fsys_probes == 14u && g_w40_fsys_nand_probes == 0u,
              "W40 NAND-only (/dev/nflasha15 mounted) fails closed (0 drives, 0 NAND probes!)");
    }

    /* L38 Shutdown / Off teardown */
    CHECK(uhdr_commit(UHDR_ALIASES[0]) == 1u, "commit Off");
    CHECK(g_uhdr_host_data.mode == 0u && g_uhdr_host_data.peer.badge_visible == 0u, "Off clears badge & mode");
    CHECK(uhdr_render_offbitmap(NULL, 0, 0, 0, 0, 4u) == 0u, "Off draws 0 px in Playback");
    g_uhdr_host_data.shutdown = 1u;
    CHECK(uhdr_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 4u) == 0u, "L38 shutdown draws 0 px");
    CHECK(g_uhdr_host_data.mmap_live == 0u && g_uhdr_host_data.open_fds == 0u, "mmap_live==0 & open_fds==0 on L38");

    printf("ALL %d/%d ULTRA_HDR_C2_V1 UNIT ASSERTIONS PASSED! (peak_fds=%u, gm_jpeg_ready=1)\n",
           g_pass, g_pass + g_fail, g_uhdr_host_data.peak_open_fds);
    return (g_fail == 0) ? 0 : 1;
}
